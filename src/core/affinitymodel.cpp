#include "affinitymodel.h"

#include "color.h"
#include "layer.h"
#include "parallel.h"
#include "translate.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>
#include <set>

namespace img::affinity {

namespace {

constexpr int kMaxTreeDepth = 128;     // calques imbriqués
constexpr int kMaxEmbedDepth = 4;      // documents incorporés l'un dans l'autre
constexpr size_t kMaxNameChars = 1024;
constexpr size_t kMaxStoryChars = size_t(1) << 20;
constexpr size_t kMaxParagraphs = size_t(1) << 17; // d'un texte ; les suivants gardent la mise en forme du dernier
constexpr size_t kMaxFontName = 256;
constexpr size_t kMaxStops = 1024, kMaxDashes = 64;
constexpr size_t kRunCost = 16;        // travail compté pour chaque plage de texte gardée
constexpr size_t kLayerPixels = size_t(64) << 20;
constexpr uint32_t kTile = 256;
constexpr size_t kTileBytes = size_t(kTile) * kTile;

Box boxOf(const std::array<double, 4>& v) { return {v[0], v[1], v[2], v[3]}; }
bool isAdjustmentLayer(Tag t) { return (t & 0xFFFF) == (tag("..RA") & 0xFFFF); }
bool isContainerLayer(Tag t) { return t == tag("Scop") || t == tag("Grup"); }

// Le nom d'une sorte de calque dans les avertissements
const char* describe(Tag t)
{
    switch (t) {
    case tag("PCrv"): return "courbe";
    case tag("ShpN"):
    case tag("SNEN"):
    case tag("SNRR"):
    case tag("ShRN"): return "forme";
    case tag("Comp"): return "forme composée";
    case tag("Rstr"): return "pixels";
    case tag("ImgN"): return "image";
    case tag("EmbN"): return "document incorporé";
    case tag("MPIN"): return "page maîtresse";
    case tag("FRst"): return "remplissage";
    case tag("MRst"): return "masque";
    case tag("Slic"):
    case tag("SlcP"): return "tranche";
    case tag("3DLA"): return "3D";
    case tag("CPTx"): return "texte sur un tracé";
    case tag("FlRN"): return "filtre dynamique";
    default: return isAdjustmentLayer(t) ? "réglage" : "sorte inconnue";
    }
}

struct Bounds {
    std::optional<Box> box;
    void add(Point p)
    {
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) return;
        const Box one{p.x, p.y, p.x, p.y};
        if (box) box->add(one);
        else box = one;
    }
    void add(const Box& b, const Matrix& m)
    {
        for (const Point& p : b.corners()) add(m.apply(p));
    }
};

// Ce que dessine un calque lui-même, sans ses enfants
void addOwn(const Node& n, Bounds& out)
{
    switch (n.kind) {
    case Node::Kind::Shape:
    case Node::Kind::Artboard:
        for (const Contour& c : n.outline.contours) {
            out.add(c.start);
            for (const auto& s : c.segments)
                for (const Point& p : s) out.add(p);
        }
        break;
    case Node::Kind::Image: out.add({0, 0, double(n.picture.width), double(n.picture.height)}, n.picture.transform); break;
    case Node::Kind::Text:
        if (n.text.frame) out.add(*n.text.frame, n.text.transform);
        else out.add(n.text.transform.apply(n.text.anchor));
        break;
    default: break;
    }
}

void addVisible(const std::vector<Node>& nodes, Bounds& out)
{
    for (const Node& n : nodes)
        if (n.visible) {
            addOwn(n, out);
            addVisible(n.children, out);
        }
}

// Le cadre sur lequel lire le masque de pixels d'un calque, contours compris ; faux : tout le masque, il contient un texte
// artistique dont seule la mise en page dirait la place
bool addMasked(const Node& n, Bounds& out)
{
    if (n.kind == Node::Kind::Text && !n.text.frame) return false;
    Bounds own;
    addOwn(n, own);
    if (own.box && n.stroke)
        if (const double reach = n.stroke->width * std::clamp(n.stroke->miterLimit, 1.0, 10.0); std::isfinite(reach))
            own.box = Box{own.box->x0 - reach, own.box->y0 - reach, own.box->x1 + reach, own.box->y1 + reach};
    if (own.box) out.add(*own.box, {});
    return std::all_of(n.children.begin(), n.children.end(), [&](const Node& c) { return !c.visible || addMasked(c, out); });
}

std::optional<Blend> blendOf(Value::Enum e)
{
    using B = Blend;
    // Les couples (numéro, version) relevés dans un document dont chaque calque porte le nom de son mode
    if (e.version == 1) {
        if (e.id == 2) return B::DarkerColor;
        if (e.id == 6) return B::LighterColor;
        if (e.id == 15) return B::LinearLight;
    }
    if (e.id == 0) return B::Normal;
    static constexpr std::array<B, 26> kModes{B::Normal,     B::Darken,    B::Multiply,   B::ColorBurn, B::Lighten,    B::Screen,     B::ColorDodge, B::Add,     B::Overlay,
                                              B::SoftLight,  B::HardLight, B::VividLight, B::PinLight,  B::HardMix,    B::Difference, B::Exclusion,  B::Subtract, B::Hue,
                                              B::Saturation, B::Luminosity, B::Color,     B::Average,   B::Negation,   B::Reflect,    B::Glow,       B::Erase};
    return e.version == 0 && e.id < kModes.size() ? std::optional(kModes[e.id]) : std::nullopt;
}

std::array<double, 3> hslToRgb(double h, double s, double l)
{
    const double c = (1 - std::abs(2 * l - 1)) * s;
    double hp = std::fmod(h, 1.0);
    hp = (hp < 0 ? hp + 1 : hp) * 6;
    const double x = c * (1 - std::abs(std::fmod(hp, 2.0) - 1)), m = l - c / 2;
    const std::array<std::array<double, 3>, 6> k{{{c, x, 0}, {x, c, 0}, {0, c, x}, {0, x, c}, {x, 0, c}, {c, 0, x}}};
    const auto& v = k[static_cast<size_t>(std::clamp(hp, 0.0, 5.0))];
    return {v[0] + m, v[1] + m, v[2] + m};
}

// Les n premières composantes d'un vecteur, ou d'une fiche de nombres en 32 bits
std::vector<double> components(const Value* v, size_t n)
{
    if (!v) return {};
    if (const auto* f = v->as<Value::Floats>()) return {f->begin(), f->begin() + static_cast<std::ptrdiff_t>(std::min(n, f->size()))};
    std::vector<double> out;
    if (const auto* b = v->as<Value::Raw>(); b && b->size() % 4 == 0) {
        Cursor c{{b->data(), b->size()}};
        while (out.size() < n && c.left()) out.push_back(static_cast<double>(c.f32()));
    }
    return out;
}

constexpr char32_t kPageNumber = 0x110000, kCellBreak = 0x110001; // au-delà d'Unicode : la place d'un numéro de page, la fin d'une case
constexpr char kCellEnd = '\x1F';                                    // la même, dans le texte d'un tableau
constexpr size_t kMaxProfile = 16 << 20;
constexpr size_t kMaxTableLines = 4096, kMaxTableCells = 1 << 16, kMaxTableLooks = 256;

class ModelReader : public Reader {
public:
    ModelReader(const Stream& stream, Archive& archive, Budget& left, const SourceDecoder& decode, const Matrix& base, int depth)
        : Reader(stream, left), archive_(archive), decode_(decode), base_(base), depth_(depth)
    {
    }

    Document document()
    {
        const ObjId root = s.root;
        Document out;
        if (const auto units = s.object(root, tag("UVCn")))
            if (const auto dpi = s.number(*units, tag("UPPI")); dpi && *dpi > 0 && *dpi < 100'000) out.dpi = *dpi;
        dpi_ = out.dpi;
        const auto format = s.choice(root, tag("DDRF"));
        if (format) out.format = static_cast<uint16_t>(format->id);
        linear_ = out.format == 9;
        if (const auto inks = s.object(root, tag("CMYP")))
            if (const auto* b = s.raw(*inks, tag("Data")); b && b->size() >= 128 && b->size() <= kMaxProfile && std::memcmp(b->data() + 16, "CMYK", 4) == 0) out.cmykProfile = *b;
        const auto doc = s.object(root, tag("DocR"));
        if (!doc) malformed("le document n'a pas de racine");
        for (const ObjId m : s.list(*doc, tag("MpCh")))
            if (s.is(m, tag("Sprd"))) masters_.insert(m);
        for (const ObjId sp : s.list(*doc, tag("Chld"))) {
            if (s.is(sp, tag("Sprd"))) out.spreads.push_back(spread(*doc, sp));
            else warn("une page d'une sorte inconnue");
        }
        if (out.spreads.empty()) malformed("le document n'a pas de pages");
        for (const auto& [text, n] : warnings) out.warnings.push_back(n > 1 ? arg(arg(tr("%1 (%2 fois)"), text), std::to_string(n)) : text);
        return out;
    }

private:
    struct MaskRef {
        ObjId id;
        Matrix at;
    };
    struct Children {
        std::vector<Node> nodes;
        std::vector<MaskRef> masks; // le calque de masque qui masque leur parent
    };

    Archive& archive_;
    const SourceDecoder& decode_;
    Matrix base_; // où vont les pages : l'identité, ou la place d'un document incorporé
    int depth_;
    double dpi_ = 72;
    size_t firstPage_ = 0;    // le numéro de la première page de la planche lue, à partir de 1
    std::vector<Box> pages_;  // les siennes
    bool cells_ = false;      // le texte lu est celui d'un tableau
    std::optional<std::optional<Stroke>> textStroke_; // le contour de la première plage du texte lu
    bool mixedStrokes_ = false, strokedText_ = false;
    size_t pageNumber_ = 0;   // celui de la page où se trouve le texte lu
    bool linear_ = false; // document en 32 bits : ses couleurs RVB sont en lumière linéaire
    std::set<ObjId> masters_, active_;
    std::optional<std::vector<Node>> embedded_; // le contenu d'un document incorporé, en attente de son calque
    std::vector<Node> parts_; // les autres fonds et contours de la forme qui vient d'être lue

    void spend(size_t n)
    {
        if (!budget.spend(n)) limited("trop de géométrie ou de pages partagées");
    }
    // Un exemplaire de symbole ou de page maîtresse ne garde que ce qui lui est propre : le reste est chez son modèle
    ObjId source(ObjId id, Tag field, Tag master) const
    {
        ObjId at = id;
        for (int i = 0; i < 16 && !s.field(at, field); ++i) {
            const auto next = s.object(at, master);
            if (!next) return id;
            at = *next;
        }
        return at;
    }
    bool visible(ObjId id) const { return s.boolean(source(id, tag("Visi"), tag("VisM")), tag("Visi")).value_or(true); }
    Matrix placed(ObjId id) const
    {
        const auto x = s.numbers<6>(id, tag("Xfrm"));
        return x ? matrixOf(*x) : Matrix{};
    }

    // ------------------------------------------------------------ pages

    std::vector<Box> pagesOf(ObjId sp)
    {
        std::vector<Box> out;
        if (const auto md = s.object(sp, tag("SpMd"))) {
            spend(s.arraySize(*md, tag("PagR")));
            for (const ObjId p : s.list(*md, tag("PagR")))
                if (const auto r = s.numbers<4>(p, tag("rctp")); r && (*r)[2] > (*r)[0] && (*r)[3] > (*r)[1]) out.push_back(boxOf(*r));
        }
        if (!out.empty()) return out;
        // Publisher 1 : des pages en regard, à parts égales
        const auto b = s.numbers<4>(sp, tag("SprB"));
        const auto n = s.integer(sp, tag("PagC"));
        if (b && n && *n >= 2 && *n <= 16)
            for (int64_t i = 0; i < *n; ++i) {
                Box r = boxOf(*b);
                const double w = (r.x1 - r.x0) / static_cast<double>(*n), x = r.x0;
                r.x0 = x + w * static_cast<double>(i);
                r.x1 = x + w * static_cast<double>(i + 1);
                out.push_back(r);
            }
        return out;
    }

    Spread spread(ObjId doc, ObjId sp)
    {
        Spread out;
        out.pages = pagesOf(sp);
        spend(out.pages.size() + 1);
        firstPage_ += std::max<size_t>(1, pages_.size());
        pages_ = out.pages;
        if (const auto b = s.numbers<4>(sp, tag("SprB"))) {
            out.bounds = boxOf(*b);
        } else if (!out.pages.empty()) {
            out.bounds = out.pages.front();
            for (const Box& p : out.pages) out.bounds.add(p);
        } else if (const auto size = s.numbers<2>(doc, tag("DfSz")); size && (*size)[0] > 0 && (*size)[1] > 0) {
            out.bounds = {0, 0, (*size)[0], (*size)[1]};
        }
        out.transparent = s.boolean(sp, tag("SprT")).value_or(false);
        Children c = children(sp, base_, 0);
        if (!c.masks.empty()) warn("calques de masque posés directement sur une page (importés sans eux)");
        out.nodes = std::move(c.nodes);
        return out;
    }

    Children children(ObjId parent, const Matrix& world, int depth)
    {
        Children out;
        spend(s.arraySize(parent, tag("Chld")));
        for (const ObjId c : s.list(parent, tag("Chld"))) {
            if (s.is(c, tag("MRst"))) {
                if (!visible(c)) continue;
                out.masks.push_back({c, placed(c).then(world)});
                continue;
            }
            if (auto n = node(c, world, depth + 1)) out.nodes.push_back(std::move(*n));
        }
        return out;
    }

    std::optional<Node> node(ObjId id, const Matrix& parent, int depth)
    {
        cancellationPoint();
        if (depth > kMaxTreeDepth) {
            warn("calques imbriqués sur plus de 128 niveaux");
            return std::nullopt;
        }
        if (!budget.nodes) limited("trop de calques");
        --budget.nodes;
        if (!active_.insert(id).second) {
            warn("un calque qui se contient lui-même");
            return std::nullopt;
        }
        Node n;
        n.type = s.type(id);
        const Matrix world = placed(id).then(parent);
        if (const std::string* name = s.text(source(id, tag("Desc"), tag("DsMa")), tag("Desc"))) n.name = shortName(*name);
        n.visible = visible(id);
        n.locked = s.boolean(source(id, tag("Edtb"), tag("EdMa")), tag("Edtb")) == false;
        n.opacity = std::clamp(s.number(source(id, tag("Opac"), tag("BlMM")), tag("Opac")).value_or(1), 0.0, 1.0);
        if (const auto b = s.choice(source(id, tag("Blnd"), tag("BlMM")), tag("Blnd"))) {
            const auto mode = blendOf(*b);
            if (!mode) warn("un mode de fusion inconnu (importé en mode Normal)");
            n.blend = mode.value_or(Blend::Normal);
        } else if (isContainerLayer(n.type) && s.boolean(source(id, tag("PasT"), tag("BlMM")), tag("PasT")) != false) {
            n.blend = Blend::PassThrough;
        }
        if (world.finite()) read(n, id, world, parent);
        else warn("un calque dont la transformation n'est pas valide");
        auto inner = std::exchange(embedded_, std::nullopt); // avant que ses enfants ne lisent le leur
        std::vector<Node> looks = std::exchange(parts_, {});
        std::vector<MaskRef> own;
        if (n.type != tag("Comp")) { // les éléments d'un composé sont déjà dans son contour
            Children c = children(id, world, depth);
            n.children = std::move(c.nodes);
            own = std::move(c.masks);
        }
        if (!looks.empty()) {
            if (n.kind == Node::Kind::Artboard) warn("plusieurs fonds ou contours sur un plan de travail (le premier fond est importé)");
            else n.children.insert(n.children.begin(), std::make_move_iterator(looks.begin()), std::make_move_iterator(looks.end()));
        }
        if (inner) std::move(inner->begin(), inner->end(), std::back_inserter(n.children));
        // Un masque peut couvrir toute une page à la résolution d'impression : il n'est lu que sur ce qu'il masque
        Bounds over;
        if (!addMasked(n, over) || n.kind == Node::Kind::Adjustment || n.kind == Node::Kind::Filter) over.box.reset();
        attached(n, id, world, over.box, depth);
        for (const MaskRef& m : own) addPixelMask(n, m.id, m.at, over.box);
        effects(n, id, world);
        // Un réglage ou un filtre s'arrête à son groupe, même quand les modes de fusion de celui-ci le traversent
        if (n.blend == Blend::PassThrough && std::any_of(n.children.begin(), n.children.end(), [](const Node& c) { return c.kind == Node::Kind::Adjustment || c.kind == Node::Kind::Filter; }))
            n.blend = Blend::Normal;
        active_.erase(id);
        return n;
    }

    std::string shortName(const std::string& name)
    {
        size_t end = 0, chars = 0;
        const size_t most = std::min(kMaxNameChars, budget.nameChars);
        while (end < name.size()) {
            size_t next = end + 1;
            while (next < name.size() && (static_cast<uint8_t>(name[next]) & 0xC0) == 0x80) ++next;
            if (chars == most) break;
            ++chars;
            end = next;
        }
        budget.nameChars -= chars;
        return name.substr(0, end);
    }

    // ------------------------------------------------------------ sortes de calques

    void read(Node& n, ObjId id, const Matrix& world, const Matrix& parent)
    {
        using K = Node::Kind;
        const std::string what = tr(describe(n.type));
        switch (n.type) {
        case tag("Scop"): n.kind = K::Layer; return;
        case tag("Grup"): n.kind = K::Group; return;
        case tag("PCrv"):
        case tag("ShpN"):
        case tag("Comp"):
        case tag("SNEN"):
        case tag("SNRR"):
        case tag("ShRN"): {
            // Affinity 3 marque un plan de travail par un objet « aprp » dans « phrp », les versions d'avant par « ABEn »
            const auto properties = s.object(id, tag("phrp"));
            if (s.boolean(id, tag("ABEn")) == true || (properties && s.is(*properties, tag("aprp")))) return artboard(n, id, world);
            auto o = outline(id, n.type, world);
            if (!o) {
                warn(arg(tr("un calque (%1) dont le contour ne se lit pas"), what));
                return;
            }
            spend(o->work());
            o->transform(world);
            n.outline = std::move(*o);
            nodePaint(n, id, world);
            n.kind = K::Shape;
            return;
        }
        case tag("TxtT"): {
            auto parts = table(id, world);
            if (!parts) {
                warn("tableaux qui ne se lisent pas");
                return;
            }
            n.kind = K::Table;
            embedded_ = std::move(*parts);
            return;
        }
        case tag("TxtA"):
        case tag("TxtF"):
        case tag("TxtC"):
        case tag("TxtS"):
        case tag("CPTx"):
            if (auto t = text(id, world)) {
                n.text = std::move(*t);
                n.kind = K::Text;
                if (strokedText_ && mixedStrokes_) {
                    warn("contours d'une partie du texte (laissés de côté)");
                } else if (strokedText_) {
                    // Un contour de calque, posé comme lui sur le bord des lettres
                    const Stroke& line = **textStroke_;
                    Effect e;
                    e.kind = Effect::Kind::Outline;
                    e.paint = line.paint;
                    e.radius = line.width * n.text.typeScale;
                    e.style = line.align == Stroke::Align::Center ? 1 : line.align == Stroke::Align::Inside ? 2 : 0;
                    if (!line.dashes.empty()) warn("tirets du contour d'un texte (importé plein)");
                    n.effects.push_back(std::move(e));
                }
            } else {
                warn("textes dont le contenu ne se lit pas (texte d'une page maîtresse, ou disposition inconnue)");
            }
            return;
        case tag("ImgN"):
        case tag("Rstr"):
            if (auto p = nodePicture(id, world)) {
                n.picture = std::move(*p);
                n.kind = K::Image;
            }
            return;
        case tag("MPIN"): {
            n.kind = K::Master;
            if (s.arraySize(id, tag("Chld"))) return; // une copie par page, dont chaque élément renvoie à son modèle
            const auto link = s.object(id, tag("SLnk"));
            const std::vector<ObjId> linked = link ? list(*link, tag("ILOb")) : std::vector<ObjId>{};
            const auto master = std::find_if(linked.begin(), linked.end(), [&](ObjId o) { return masters_.contains(o); });
            if (master == linked.end()) {
                n.kind = K::Unsupported;
                warn("copies d'une page maîtresse sans leur modèle");
                return;
            }
            // Sans copie : le contenu du modèle, d'une de ses pages à celle où il est montré
            if (!active_.insert(*master).second) {
                warn("un calque qui se contient lui-même");
                return;
            }
            const std::vector<Box> from = pagesOf(*master);
            const auto corner = [&](const std::vector<Box>& pages, Tag field) {
                const auto i = s.integer(id, field).value_or(0);
                return i >= 0 && static_cast<uint64_t>(i) < pages.size() ? Point{pages[static_cast<size_t>(i)].x0, pages[static_cast<size_t>(i)].y0} : Point{};
            };
            const Point a = corner(from, tag("MPOf")), b = corner(pages_, tag("PgOf"));
            Children c = children(*master, Matrix{1, 0, 0, 1, b.x - a.x, b.y - a.y}.then(world), 1);
            if (!c.masks.empty()) warn("calques de masque posés directement sur une page (importés sans eux)");
            embedded_ = std::move(c.nodes);
            active_.erase(*master);
            return;
        }
        case tag("EmbN"):
            if (auto nodes = embeddedDocument(id, world)) {
                embedded_ = std::move(nodes);
                n.kind = K::Group;
            } else if (auto p = embeddedPicture(id, world)) {
                warn("documents incorporés et symboles (importés comme leur image)");
                n.picture = std::move(*p);
                n.kind = K::Image;
            } else {
                warn("documents incorporés et symboles sans image en cache");
            }
            return;
        case tag("FRst"): {
            // Un calque de remplissage peint toute l'aire de son bitmap ; son dégradé est dans l'espace de la page
            const auto b = s.object(id, tag("Bitm"));
            const int64_t w = b ? s.integer(*b, tag("BmpW")).value_or(0) : 0, h = b ? s.integer(*b, tag("BmpH")).value_or(0) : 0;
            if (w <= 0 || h <= 0) {
                warn("calques de remplissage sans étendue");
                return;
            }
            n.outline.contours = {rectangle(0, 0, static_cast<double>(w), static_cast<double>(h))};
            n.outline.transform(world);
            n.fill = fillOf(id, parent).first;
            n.kind = K::Shape;
            return;
        }
        case tag("FlRN"):
            if (const auto f = liveFilter(id)) {
                n.filter = *f;
                n.kind = K::Filter;
            } else {
                warn("filtres dynamiques autres que le flou gaussien et le bruit (laissés de côté)");
            }
            return;
        default:
            if (isAdjustmentLayer(n.type) && (n.adjustment = adjustment(id, n.type))) {
                const auto space = s.choice(id, tag("Spac"));
                if (space && space->id != 2) warn("réglages calculés dans un autre espace que le RVB (importés en RVB)");
                n.kind = K::Adjustment;
                if (auto m = maskPixels(id, world, std::nullopt); m && !allWhite(*m)) n.pixelMasks.push_back(std::move(*m));
                return;
            }
            warn(arg(tr("calques d'une sorte qui n'est pas importée : %1"), what));
        }
    }

    static bool allWhite(const Picture& p)
    {
        if (p.encoded) return false;
        for (size_t i = 0; i + 3 < p.bytes.size(); i += 4)
            if (p.bytes[i] != 255 || p.bytes[i + 3] != 255) return false;
        return true;
    }

    void artboard(Node& n, ObjId id, const Matrix& world)
    {
        const auto v = s.numbers<4>(id, tag("ShpB"));
        if (!v || (*v)[2] <= (*v)[0] || (*v)[3] <= (*v)[1]) {
            warn("un plan de travail sans dimensions valides (son contenu est gardé sans être rogné)");
            return;
        }
        const Box b = boxOf(*v);
        if (std::abs(world.b) > 1e-9 || std::abs(world.c) > 1e-9 || world.a <= 0 || world.d <= 0)
            warn("un plan de travail tourné ou retourné (importé avec le rectangle qui le contient)");
        Bounds all;
        bool finite = true;
        for (const Point& p : b.corners()) {
            const Point q = world.apply(p);
            finite &= std::isfinite(q.x) && std::isfinite(q.y);
            all.add(q);
        }
        if (!finite || !all.box || all.box->x1 <= all.box->x0 || all.box->y1 <= all.box->y0) {
            warn("un plan de travail d'une taille qui n'est pas valide (son contenu est gardé sans être rogné)");
            return;
        }
        n.board = *all.box;
        // Le contour ne sert qu'à savoir ce que son contenu couvre : le plan est importé avec son rectangle
        n.outline.contours = {rectangle(b.x0, b.y0, b.x1, b.y1)};
        n.outline.transform(world);
        nodePaint(n, id, world);
        n.kind = Node::Kind::Artboard;
    }

    // ------------------------------------------------------------ effets de calque

    double fraction(ObjId id, Tag t, double fallback) const
    {
        const double v = s.number(id, t).value_or(fallback);
        return std::isfinite(v) ? std::clamp(v, 0.0, 1.0) : fallback;
    }
    double value(ObjId id, Tag t, double fallback, double most) const
    {
        const double v = s.number(id, t).value_or(fallback);
        return std::isfinite(v) ? std::clamp(v, -most, most) : fallback;
    }
    Blend mode(ObjId id, Tag t, Blend fallback)
    {
        const auto e = s.choice(id, t);
        if (!e) return fallback;
        const auto b = blendOf(*e);
        if (!b) warn("un mode de fusion inconnu (importé en mode Normal)");
        return b.value_or(Blend::Normal);
    }

    void effects(Node& n, ObjId id, const Matrix& world)
    {
        using K = Effect::Kind;
        const std::vector<ObjId> all = list(source(id, tag("FiEf"), tag("FiEM")), tag("FiEf"));
        if (all.empty() || !world.finite()) return;
        // Un réglage n'a pas de forme à cerner
        if (n.kind == Node::Kind::Adjustment || n.kind == Node::Kind::Filter || n.kind == Node::Kind::Unsupported) return;
        double blur = 0;
        for (const ObjId e : all) {
            if (s.boolean(e, tag("Enab")) == false) continue;
            const Tag t = s.type(e);
            Effect x;
            x.radius = std::max(value(e, tag("Radi"), 0, 1e6), 0.0);
            if (t == tag("Gaus")) {
                if (x.radius > 0 && s.boolean(e, tag("PrAl")) == true) warn("flous gaussiens qui préservent l'alpha (importés comme des flous ordinaires)");
                blur = std::max(blur, x.radius);
                continue;
            }
            x.blend = mode(e, tag("BlnM"), Blend::Normal);
            x.opacity = fraction(e, tag("Opac"), 1);
            x.offset = value(e, tag("Offs"), 0, 1e6);
            x.angle = value(e, tag("Angl"), 0, 1e6);
            x.intensity = fraction(e, tag("Comp"), 1);
            x.depth = value(e, tag("Dept"), 0, 1e6);
            x.soften = std::max(value(e, tag("Sftn"), 0, 1e6), 0.0);
            const auto ink = [&](Tag field) {
                const auto o = s.object(e, field);
                return o ? color(*o) : std::nullopt;
            };
            if (const auto c = ink(tag("Colr"))) x.paint = *c;
            switch (t) {
            case tag("Shad"):
                x.kind = K::Shadow;
                x.knockout = s.boolean(e, tag("Knck")).value_or(true);
                break;
            case tag("InnS"): x.kind = K::InnerShadow; break;
            case tag("OutG"): x.kind = K::OuterGlow; break;
            case tag("InnG"):
                x.kind = K::InnerGlow;
                x.center = s.boolean(e, tag("Cntr")).value_or(false);
                break;
            case tag("Strk"): {
                x.kind = K::Outline;
                const auto side = s.choice(e, tag("Alig")), fill = s.choice(e, tag("Ftyp"));
                x.style = side ? static_cast<int>(side->id) : 0;
                if (fill && fill->id != 0)
                    if (const auto g = s.object(e, tag("GrFl"))) x.paint = paint(*g, {});
                if (!(x.radius > 0)) continue;
                break;
            }
            case tag("ColO"): x.kind = K::ColorOverlay; break;
            case tag("GrdO"):
                x.kind = K::GradientOverlay;
                if (const auto g = s.object(e, tag("GrFl"))) x.paint = paint(*g, {});
                break;
            case tag("BevE"):
            case tag("EmbE"): {
                if (!(x.radius > 0)) continue;
                x.kind = K::Bevel;
                const auto style = s.choice(e, tag("Beve"));
                x.style = style ? static_cast<int>(style->id) : t == tag("EmbE") ? 2 : 1;
                x.angle = value(e, tag("Azim"), 0, 1e6);
                x.elevation = value(e, tag("Elev"), 0, 1e6);
                x.invert = s.boolean(e, tag("Invt")).value_or(false);
                x.shadowBlend = mode(e, tag("ShBM"), Blend::Multiply);
                x.shadowOpacity = fraction(e, tag("ShOp"), 1);
                x.shadowColor = ink(tag("ShCl"));
                if (const auto c = ink(tag("HiCl"))) x.paint = *c;
                if (s.object(e, tag("Prof"))) warn("profils de biseau (importés comme un profil droit)");
                break;
            }
            case tag("PhgB"): {
                if (!(x.radius > 0)) continue;
                x.kind = K::Relief;
                x.style = 1;
                const auto lights = s.object(e, tag("Lits"));
                const std::vector<ObjId> each = lights ? list(*lights, tag("PLis")) : std::vector<ObjId>{};
                if (each.empty()) continue;
                x.angle = value(each.front(), tag("Alph"), 0, 1e6);
                x.elevation = value(each.front(), tag("Beta"), 0, 1e6);
                warn("effets 3D (importés en biseaux)");
                break;
            }
            default: warn("effets de calque d'une sorte inconnue (laissés de côté)"); continue;
            }
            if (std::holds_alternative<std::monostate>(x.paint) && x.kind != K::Bevel && x.kind != K::Relief) continue;
            n.effects.push_back(std::move(x));
        }
        // Le flou s'applique au calque et à ses enfants
        if (blur > 0) n.children.push_back(filterNode({Filter::Kind::GaussianBlur, blur}));
    }

    static Node filterNode(Filter f)
    {
        Node n;
        n.kind = Node::Kind::Filter;
        n.type = tag("FlRN");
        n.filter = f;
        return n;
    }

    // ------------------------------------------------------------ réglages et filtres

    std::array<double, 5> five(ObjId id, Tag t, double fallback) const
    {
        std::array<double, 5> out;
        out.fill(fallback);
        const Value* v = s.field(id, t);
        for (size_t i = 0; i < out.size(); ++i) out[i] = slotNumber(v, i).value_or(fallback);
        return out;
    }

    // Une fonction de 0..1 en table de 256 niveaux, comme une courbe dessinée au crayon
    template <class F> static CurvePoints table(const F& f)
    {
        CurvePoints out;
        for (int i = 0; i < 256; ++i) {
            const double y = f(i / 255.0);
            out.emplace_back(static_cast<float>(i / 255.0), static_cast<float>(std::isfinite(y) ? std::clamp(y, 0.0, 1.0) : 0));
        }
        return out;
    }

    std::optional<CurvePoints> spline(ObjId holder, Tag t)
    {
        const auto o = s.object(holder, t);
        if (!o) return std::nullopt;
        const int64_t n = s.integer(*o, tag("Cnt ")).value_or(0);
        const Value* v = s.field(*o, tag("Vals"));
        if (n < 2 || n > 64) return std::nullopt;
        CurvePoints out;
        for (size_t i = 0; i < static_cast<size_t>(n); ++i) {
            const auto x = slotNumber(v, i), y = slotNumber(v, static_cast<size_t>(n) + i);
            if (!x || !y || !std::isfinite(*x) || !std::isfinite(*y)) return std::nullopt;
            const auto in = [](double d) { return static_cast<float>(std::clamp(d, 0.0, 1.0)); };
            if (!out.empty() && in(*x) <= out.back().first) return std::nullopt;
            out.emplace_back(in(*x), in(*y));
        }
        if (out == CurvePoints{{0.f, 0.f}, {1.f, 1.f}}) out.clear();
        return out;
    }

    std::shared_ptr<const Adjustment> adjustment(ObjId id, Tag type)
    {
        Adjustment a;
        using K = Adjustment::Kind;
        if (type == tag("InRA")) {
            a.kind = K::Invert;
            return std::make_shared<const Adjustment>(a);
        }
        const auto p = s.object(id, tag("AdjP"));
        if (!p) return nullptr;
        const auto exact = [&](Tag t, double fallback, double most) { return value(*p, t, fallback, most); };
        const auto f = [&](Tag t, double fallback, double most) { return static_cast<float>(exact(t, fallback, most)); };
        switch (type) {
        case tag("LeRA"): {
            struct Line {
                double black, white, gamma, low, high;
                bool plain() const { return black == 0 && white == 1 && gamma == 1 && low == 0 && high == 1; }
                // Hors de l'entrée, Affinity va au noir ou au blanc sans tenir compte des niveaux de sortie
                bool jumps() const { return (black > 0 && low != 0) || (white < 1 && high != 1); }
                double operator()(double x) const
                {
                    if (x < black - 1e-6) return 0;
                    if (x > white + 1e-6) return 1;
                    const double t = white > black ? (x - black) / (white - black) : 1;
                    return low + (high - low) * std::pow(std::clamp(t, 0.0, 1.0), gamma);
                }
            };
            const auto line = [](double b, double w, double g, double lo, double hi) {
                const auto in = [](double v, double other) { return std::isfinite(v) ? std::clamp(v, 0.0, 1.0) : other; };
                return Line{in(b, 0), in(w, 1), std::isfinite(g) ? std::clamp(g, 0.01, 100.0) : 1, in(lo, 0), in(hi, 1)};
            };
            const Line master = line(exact(tag("Blac"), 0, 1), exact(tag("Whit"), 1, 1), exact(tag("Gamm"), 1, 100), exact(tag("OutB"), 0, 1), exact(tag("OutW"), 1, 1));
            const auto b = five(*p, tag("BlkC"), 0), w = five(*p, tag("WhtC"), 1), g = five(*p, tag("GamC"), 1), lo = five(*p, tag("OBlC"), 0), hi = five(*p, tag("OWhC"), 1);
            std::array<Line, 3> each{};
            bool jumps = master.jumps();
            for (size_t c = 0; c < 3; ++c) {
                each[c] = line(b[c], w[c], g[c], lo[c], hi[c]);
                jumps |= each[c].jumps();
            }
            if (jumps) {
                a.kind = K::Curves;
                a.curvePencil = true;
                if (!master.plain()) a.curveMaster = table(master);
                for (size_t c = 0; c < 3; ++c)
                    if (!each[c].plain()) a.curveChannels[c] = table(each[c]);
                break;
            }
            a.kind = K::Levels;
            const auto put = [](const Line& l) {
                return LevelsChannel{static_cast<float>(l.black), static_cast<float>(l.white), static_cast<float>(std::clamp(1 / l.gamma, 0.01, 9.99)), static_cast<float>(l.low), static_cast<float>(l.high)};
            };
            a.levelsMaster = put(master);
            for (size_t c = 0; c < 3; ++c) a.levelsChannels[c] = put(each[c]);
            break;
        }
        case tag("CrRA"): {
            a.kind = K::Curves;
            const auto master = spline(*p, tag("Mast"));
            bool read = master.has_value();
            if (master) a.curveMaster = *master;
            const std::array<Tag, 3> names{tag("C1Sp"), tag("C2Sp"), tag("C3Sp")};
            for (size_t c = 0; c < 3; ++c) {
                const auto line = spline(*p, names[c]);
                read &= line.has_value();
                if (line) a.curveChannels[c] = *line;
            }
            if (!read) warn("courbes d'un réglage qui ne se lisent pas (laissées droites)");
            break;
        }
        case tag("HsRA"): {
            a.kind = K::HueSaturation;
            if (s.boolean(*p, tag("HSV ")) == true) warn("réglages TSL en mode TSV (importés en TSL)");
            // La teinte compte en tours, dans l'autre sens de ce qu'écrit le panneau d'Affinity ; monter la luminosité ternit
            // autant la couleur, ce que Photoshop ne fait pas
            const auto shift = [](double h) { return static_cast<float>(std::remainder(h, 1.0) * 360); };
            const auto dull = [](double sat, double lum) { return static_cast<float>(std::clamp(((1 + sat) * (1 - std::max(lum, 0.0)) - 1) * 100, -100.0, 100.0)); };
            const double lum = f(tag("LumA"), 0, 1);
            a.hue = shift(f(tag("HueA"), 0, 10));
            a.saturation = dull(f(tag("SatA"), 0, 1), lum);
            a.lightness = static_cast<float>(lum * 100);
            const Value *h = s.field(*p, tag("HueC")), *sat = s.field(*p, tag("SatC")), *l = s.field(*p, tag("LumC")), *r = s.field(*p, tag("RngC"));
            const auto one = [](const Value* v, size_t i, double most) {
                const double d = slotNumber(v, i).value_or(0);
                return std::isfinite(d) ? std::clamp(d, -most, most) : 0;
            };
            for (size_t i = 0; i < 6; ++i) {
                HueRange& range = a.ranges[i];
                range.hue = shift(one(h, i, 10));
                range.saturation = static_cast<float>(one(sat, i, 1) * 100);
                range.lightness = static_cast<float>(one(l, i, 1) * 100);
                std::array<float, 4> bounds{};
                bool ok = true;
                for (size_t k = 0; k < 4; ++k) {
                    const auto d = slotNumber(r, 4 * i + k);
                    ok &= d && std::isfinite(*d) && std::abs(*d) <= 1080;
                    if (ok) bounds[k] = static_cast<float>(*d);
                }
                if (ok) range.bounds = canonicalHueBounds(bounds);
            }
            break;
        }
        case tag("BCRA"): {
            // Relevé sur un rendu d'Affinity, à quatre niveaux près : le contraste, puis la luminosité
            a.kind = K::Curves;
            const double b = f(tag("Brig"), 0, 1), c = std::max(f(tag("Ctrs"), 1, 10), 0.01f);
            const auto shown = [&](double x) {
                const double up = std::pow(x, c), down = std::pow(1 - x, c), u = up / (up + down);
                return std::clamp(u + 2 * b * u * (1 - u), 0.0, 1.0);
            };
            if (b == 0 && c == 1) break;
            for (int i = 0; i <= 8; ++i) a.curveMaster.emplace_back(static_cast<float>(i / 8.0), static_cast<float>(shown(i / 8.0)));
            warn("réglages Luminosité et contraste (importés en Courbes, à très peu près)");
            break;
        }
        case tag("BWRA"): {
            a.kind = K::BlackWhite;
            const std::array<Tag, 6> names{tag("RedC"), tag("Yell"), tag("Gree"), tag("Cyan"), tag("Blue"), tag("Mage")};
            for (size_t i = 0; i < names.size(); ++i) a.bwWeights[i] = f(names[i], 1, 3) * 100;
            break;
        }
        case tag("RcRA"): {
            a.kind = K::HueSaturation;
            a.colorize = true;
            const double h = std::fmod(f(tag("RecH"), 0, 10), 1.0);
            a.hue = static_cast<float>((h < 0 ? h + 1 : h) * 360);
            a.saturation = std::max(f(tag("RecS"), 0.5, 1), 0.f) * 100;
            a.lightness = f(tag("RecL"), 0, 1) * 100;
            a.hueHidden = std::array<float, 3>{0, 0, 0};
            break;
        }
        case tag("SCRA"): {
            a.kind = K::SelectiveColor;
            const Value* w = s.field(*p, tag("Weig"));
            for (size_t i = 0; i < 9; ++i)
                for (size_t k = 0; k < 4; ++k) {
                    const double d = slotNumber(w, 4 * i + k).value_or(0);
                    a.selective[i][k] = static_cast<float>(std::isfinite(d) ? std::clamp(d, -1.0, 1.0) * 100 : 0);
                }
            a.relative = s.boolean(*p, tag("Rela")).value_or(true);
            break;
        }
        default: return nullptr;
        }
        return std::make_shared<const Adjustment>(std::move(a));
    }

    // Un filtre dynamique : seuls le flou gaussien et le bruit
    std::optional<Filter> liveFilter(ObjId id)
    {
        const auto f = s.object(id, tag("Filt"));
        if (!f) return std::nullopt;
        if (s.is(*f, tag("RGBC"))) return Filter{Filter::Kind::GaussianBlur, std::max(value(*f, tag("Radi"), 0, 1e6), 0.0)};
        if (s.is(*f, tag("RANC")))
            return Filter{Filter::Kind::Noise, fraction(*f, tag("Inte"), 0), s.boolean(*f, tag("Gaus")).value_or(false), s.boolean(*f, tag("Mono")).value_or(false)};
        return std::nullopt;
    }

    void addPixelMask(Node& n, ObjId id, const Matrix& at, const std::optional<Box>& over)
    {
        if (n.pixelMasks.size() >= size_t(LayerMask::kMaxCount)) return warn("plus de 64 masques de pixels sur un calque (les suivants sont laissés de côté)");
        if (auto m = maskPixels(id, at, over)) n.pixelMasks.push_back(std::move(*m));
    }

    // Ce qui est posé sur un calque : ses masques, et les réglages et filtres qui n'agissent que sur lui
    void attached(Node& n, ObjId id, const Matrix& world, const std::optional<Box>& over, int depth)
    {
        spend(s.arraySize(id, tag("AdCh")));
        for (const ObjId a : s.list(id, tag("AdCh"))) {
            if (!visible(a)) continue;
            const Tag type = s.type(a);
            const Matrix at = placed(a).then(world);
            if (type == tag("PCrv") || type == tag("ShpN") || type == tag("Comp")) {
                if (auto o = outline(a, type, at)) {
                    spend(o->work());
                    o->transform(at);
                    if (!n.mask) n.mask.emplace();
                    std::move(o->contours.begin(), o->contours.end(), std::back_inserter(n.mask->contours));
                }
            } else if (type == tag("MRst")) {
                addPixelMask(n, a, at, over);
            } else if (type == tag("FlRN") || isAdjustmentLayer(type)) {
                if (auto on = node(a, world, depth + 1); on && (on->kind == Node::Kind::Adjustment || on->kind == Node::Kind::Filter))
                    n.children.push_back(std::move(*on));
            } else {
                warn(arg(tr("calques attachés à d'autres calques (importés sans eux) : %1"), tr(describe(type))));
            }
        }
    }

    // ------------------------------------------------------------ couleurs, fonds et contours

    std::optional<Color> color(ObjId id, int chain = 0)
    {
        const auto numbers = [&](size_t n) {
            std::vector<double> v = components(s.field(id, tag("_col")), n);
            if (v.size() < n || !std::all_of(v.begin(), v.end(), [](double d) { return std::isfinite(d); })) v.clear();
            return v;
        };
        const auto alpha = [](double a) { return std::clamp(a, 0.0, 1.0); };
        switch (s.type(id)) {
        case tag("RGBA"):
            if (const auto v = numbers(4); !v.empty()) {
                const auto shown = [&](double c) { return linear_ ? linearToSrgb(static_cast<float>(c)) : c; };
                return Color{Color::Model::Rgb, {shown(v[0]), shown(v[1]), shown(v[2])}, alpha(v[3])};
            }
            return std::nullopt;
        case tag("HSLA"):
            if (const auto v = numbers(4); !v.empty()) {
                const auto c = hslToRgb(v[0], v[1], v[2]);
                return Color{Color::Model::Rgb, {c[0], c[1], c[2]}, alpha(v[3])};
            }
            return std::nullopt;
        case tag("CMYK"):
            if (const auto v = numbers(5); !v.empty()) return Color{Color::Model::Cmyk, {v[0], v[1], v[2], v[3]}, alpha(v[4])};
            return std::nullopt;
        case tag("GRAY"):
            if (const auto v = numbers(2); !v.empty()) return Color{Color::Model::Gray, {v[0]}, alpha(v[1])};
            return std::nullopt;
        case tag("LABA"): {
            const auto* b = s.raw(id, tag("_col"));
            if (!b || b->size() < 8) return std::nullopt;
            const auto u = [&](size_t i) { return ((*b)[2 * i] | (*b)[2 * i + 1] << 8) / 65535.0; };
            return Color{Color::Model::Lab, {100 * u(0), 255 * u(1) - 128, 255 * u(2) - 128}, u(3)};
        }
        case tag("Pant"):
            warn("tons directs (importés comme leur équivalent RVB)");
            if (chain >= 8) return std::nullopt; // un ton qui se remplace lui-même s'arrête là
            for (const Tag t : {tag("srgb"), tag("base")})
                if (const auto o = s.object(id, t))
                    if (const auto c = color(*o, chain + 1)) return c;
            return std::nullopt;
        case tag("RegC"): return Color{Color::Model::Cmyk, {1, 1, 1, 1}, 1};
        default: warn("couleurs d'un modèle inconnu"); return std::nullopt;
        }
    }

    // Une description de fond (« FDsc ») ou, dans Affinity 1, le fond lui-même ; local : de l'espace du calque au document
    Paint paint(ObjId id, const Matrix& local)
    {
        Matrix unit;
        if (s.is(id, tag("FDsc"))) {
            if (const auto x = s.numbers<6>(id, tag("FDeX"))) unit = matrixOf(*x);
            const auto f = s.object(id, tag("FDeF"));
            if (!f) return {};
            id = *f;
        }
        switch (s.type(id)) {
        case tag("FilN"): return {};
        case tag("FilS"): {
            const auto c = s.object(id, tag("Colr"));
            const auto v = c ? color(*c) : std::nullopt;
            return v ? Paint(*v) : Paint();
        }
        case tag("FilG"): {
            Gradient g;
            if (const auto k = s.choice(id, tag("Type"))) {
                if (k->id == 1 || k->id == 2) g.kind = Gradient::Kind::Radial;
                else if (k->id == 3) g.kind = Gradient::Kind::Conical;
                else if (k->id != 0) warn("dégradés d'une sorte inconnue (importés comme linéaires)");
            }
            const auto grad = s.object(id, tag("Grad"));
            if (!grad) return {};
            const std::vector<ObjId> colors = list(*grad, tag("Cols"));
            const Value* positions = s.field(*grad, tag("Posn"));
            const auto* at = positions ? positions->as<Value::Array>() : nullptr;
            const auto part = [](const std::vector<double>& p, size_t i, double fallback) { return i < p.size() && std::isfinite(p[i]) ? std::clamp(p[i], 0.0, 1.0) : fallback; };
            for (size_t i = 0; at && i < std::min({colors.size(), at->size(), kMaxStops}); ++i) {
                const std::vector<double> p = components(&(*at)[i], 2);
                const auto c = color(colors[i]);
                if (!c) return {};
                g.stops.push_back({part(p, 0, 0), *c, part(p, 1, 0.5)});
            }
            if (g.stops.empty()) return {};
            spend(g.stops.size());
            g.transform = unit.then(local);
            return g;
        }
        case tag("FilB"): {
            const auto b = s.object(id, tag("Bitm"));
            const auto [w, h] = b ? sizeOf(*b) : std::pair<uint32_t, uint32_t>{};
            if (!w || !h) {
                warn("fonds d'image qui ne se lisent pas (laissés vides)");
                return {};
            }
            // L'image va de −1 à 1 dans l'espace unité
            auto p = nodePicture(id, Matrix{2.0 / w, 0, 0, 2.0 / h, -1, -1}.then(unit).then(local));
            return p ? Paint(std::make_shared<const Picture>(std::move(*p))) : Paint();
        }
        default: warn("fonds d'une sorte inconnue (laissés vides)"); return {};
        }
    }

    // L'entrée en vigueur d'une liste (la première à défaut) et leur nombre
    std::pair<std::optional<ObjId>, size_t> current(ObjId id, Tag items, Tag index)
    {
        const std::vector<ObjId> all = list(id, items);
        if (all.empty()) return {std::nullopt, 0};
        const int64_t i = s.integer(id, index).value_or(0);
        return {all[i >= 0 && static_cast<uint64_t>(i) < all.size() ? static_cast<size_t>(i) : 0], all.size()};
    }

    std::pair<Paint, size_t> fillOf(ObjId id, const Matrix& local)
    {
        id = source(id, tag("BFFl"), tag("VBFM"));
        auto [d, count] = current(id, tag("BFFl"), tag("BFCr"));
        if (!d) d = s.object(id, tag("BFil"));
        return {d ? paint(*d, local) : Paint(), count};
    }

    void nodePaint(Node& n, ObjId id, const Matrix& local)
    {
        n.fillOpacity = fraction(source(id, tag("FOpc"), tag("BlMM")), tag("FOpc"), 1);
        if (const auto t = s.object(source(id, tag("Trns"), tag("VTrM")), tag("Trns"))) {
            const Paint p = paint(*t, local);
            if (const auto* g = std::get_if<Gradient>(&p)) n.transparency = *g;
            else if (const auto* c = std::get_if<Color>(&p)) n.opacity *= c->alpha;
        }
        const ObjId inside = source(id, tag("BFFl"), tag("VBFM")), lines = source(id, tag("LIFl"), tag("VLSM"));
        std::vector<ObjId> fills = list(inside, tag("BFFl")), pens = list(lines, tag("LIFl")), styles = list(lines, tag("LILn"));
        if (fills.empty())
            if (const auto f = s.object(inside, tag("BFil"))) fills.push_back(*f);
        if (pens.empty() && !s.field(lines, tag("LIFl"))) { // Affinity 1
            const auto pen = s.object(id, tag("PFil")), style = s.object(id, tag("LSty"));
            if (pen && style) pens = {*pen}, styles = {*style};
        }
        // Du bas vers le haut : 0 un fond, 1 un contour, 2 et 3 les mêmes masqués ; ce que la liste ne nomme pas vient ensuite
        struct Item {
            bool line, shown;
        };
        std::vector<Item> order;
        size_t fillsNamed = 0, pensNamed = 0;
        const Value* v = s.field(id, tag("DrwO"));
        if (const auto* a = v ? v->as<Value::Array>() : nullptr)
            for (const Value& e : *a) {
                const auto* k = e.as<Value::Enum>();
                if (!k || k->version != 0 || k->id > 3) continue;
                const bool line = k->id & 1;
                if ((line ? pensNamed : fillsNamed) >= (line ? pens : fills).size()) continue;
                ++(line ? pensNamed : fillsNamed);
                order.push_back({line, k->id < 2});
            }
        for (; fillsNamed < fills.size(); ++fillsNamed) order.push_back({false, true});
        for (; pensNamed < pens.size(); ++pensNamed) order.push_back({true, true});
        constexpr size_t kMaxParts = 64;
        if (order.size() > kMaxParts) {
            warn("plus de 64 fonds et contours sur un objet (les suivants sont laissés de côté)");
            order.resize(kMaxParts);
        }
        // Un calque tient un fond et le contour posé dessus
        std::vector<std::pair<Paint, std::optional<Stroke>>> looks;
        size_t f = 0, l = 0;
        for (const Item& i : order) {
            const size_t at = i.line ? l++ : f++;
            if (!i.shown) continue;
            if (!i.line) {
                Paint p = paint(fills[at], local);
                if (!std::holds_alternative<std::monostate>(p)) looks.push_back({std::move(p), std::nullopt});
            } else if (at < styles.size()) {
                auto line = stroke(pens[at], styles[at], local, n.outline);
                if (!line) continue;
                if (looks.empty() || looks.back().second) looks.emplace_back();
                looks.back().second = std::move(line);
            }
        }
        if (looks.empty()) return;
        n.fill = std::move(looks.front().first);
        n.stroke = std::move(looks.front().second);
        for (size_t i = 1; i < looks.size(); ++i) {
            if (!budget.nodes) limited("trop de calques");
            --budget.nodes;
            spend(n.outline.work());
            Node more;
            more.kind = Node::Kind::Shape;
            more.type = n.type;
            more.part = true;
            more.outline = n.outline;
            more.fillOpacity = n.fillOpacity;
            more.fill = std::move(looks[i].first);
            more.stroke = std::move(looks[i].second);
            parts_.push_back(std::move(more));
        }
    }

    std::optional<Stroke> stroke(ObjId pen, ObjId style, const Matrix& local, const Outline& shape)
    {
        Stroke out;
        out.paint = paint(pen, local);
        if (std::holds_alternative<std::monostate>(out.paint)) return std::nullopt;
        ObjId line = style;
        if (s.is(style, tag("LDsc"))) {
            const auto l = s.object(style, tag("LDeL"));
            if (!l) return std::nullopt;
            line = *l;
        }
        const double weight = s.number(line, tag("Wght")).value_or(0);
        if (!(weight > 0 && weight < 1e7)) return std::nullopt;
        // « Adapter à l'objet » : l'épaisseur suit la transformation du calque
        out.width = s.boolean(style, tag("LDSc")).value_or(true) ? weight * local.scale() : weight;
        static const std::vector<uint8_t> none;
        const auto* raw = s.raw(line, tag("Data"));
        const std::vector<uint8_t>& data = raw ? *raw : none;
        const auto at = [&](size_t i) { return i < data.size() ? int(data[i]) : -1; };
        // Octet 10 : 0 sans contour (toute forme en garde un, noir, d'un pixel), 1 plein, 2 en tirets, 3 pinceau
        if (at(10) == 0) return std::nullopt;
        if (data.size() >= 8)
            if (const double m = Cursor{{data.data(), 8}}.f64(); std::isfinite(m) && m >= 1) out.miterLimit = m;
        const int cap = at(8), join = at(9);
        out.join = cap == 0 && join == 0 ? Stroke::Join::Miter : Stroke::Join::Round;
        out.cap = cap == 0 && join >= 0 ? Stroke::Cap::Butt : cap == 2 && join == 2 && at(10) != 3 ? Stroke::Cap::Square : Stroke::Cap::Round;
        const int64_t side = s.integer(style, tag("LDSa")).value_or(0);
        out.align = side == 1 ? Stroke::Align::Inside : side == 2 ? Stroke::Align::Outside : Stroke::Align::Center;
        const Value* pattern = s.field(line, tag("Patn"));
        if (const auto* a = pattern ? pattern->as<Value::Array>() : nullptr) {
            if (a->size() > kMaxDashes) {
                warn("tirets de plus de 64 longueurs (importés comme des traits pleins)");
            } else if (at(10) < 0 ? !a->empty() : at(10) == 2) { // un trait plein garde aussi parfois un motif
                std::vector<double>& v = out.dashes;
                for (const Value& e : *a)
                    if (const double* d = e.as<double>()) v.push_back(*d);
                while (v.size() >= 2 && v[v.size() - 1] == 0 && v[v.size() - 2] == 0) v.resize(v.size() - 2);
                const bool valid = std::all_of(v.begin(), v.end(), [](double d) { return std::isfinite(d) && d >= 0; }) && std::any_of(v.begin(), v.end(), [](double d) { return d > 0; });
                if (valid) out.dashOffset = s.number(line, tag("Phse")).value_or(0);
                else v.clear();
            }
        }
        // Des tirets sans motif : celui de départ d'Affinity, une épaisseur pleine puis une vide
        else if (!pattern && at(10) == 2) {
            out.dashes = {1, 1};
        }
        if (!out.dashes.empty() && s.boolean(line, tag("DBal")).value_or(false)) balance(out, shape);
        if (s.object(line, tag("Brus"))) warn("contours au pinceau (importés comme des contours simples)");
        if (const auto p = s.object(style, tag("LDeP")); p && !fullPressure(*p)) warn("contours à la pression variable (importés avec une épaisseur constante)");
        return out;
    }

    // Tirets équilibrés : un tiret centré sur chaque coin, et un nombre entier de motifs d'un coin à l'autre.
    // Un seul motif sert pour tout le tracé ; il tombe juste sur les coins quand les côtés sont égaux.
    void balance(Stroke& out, const Outline& shape)
    {
        double period = 0;
        for (const double d : out.dashes) period += d * (out.dashes.size() % 2 ? 2 : 1);
        period *= out.width;
        if (!(period > 0)) return;
        double length = 0, count = 0;
        for (const Contour& c : shape.contours) {
            Point from = c.start;
            const auto side = [&](double l) {
                if (!(std::isfinite(l) && l > 0)) return;
                length += l;
                count += std::max(1.0, std::round(l / period));
            };
            for (const auto& g : c.segments) {
                double l = 0;
                Point last = from;
                constexpr int kSteps = 16;
                for (int i = 1; i <= kSteps; ++i) {
                    const double t = double(i) / kSteps, u = 1 - t;
                    const auto at = [&](double a, double b, double d, double e) { return u * u * u * a + 3 * u * u * t * b + 3 * u * t * t * d + t * t * t * e; };
                    const Point p{at(from.x, g[0].x, g[1].x, g[2].x), at(from.y, g[0].y, g[1].y, g[2].y)};
                    l += std::hypot(p.x - last.x, p.y - last.y);
                    last = p;
                }
                side(l);
                from = g[2];
            }
            if (c.closed) side(std::hypot(c.start.x - from.x, c.start.y - from.y));
        }
        out.dashOffset = out.dashes[0] / 2;
        if (!(count > 0)) return;
        const double fit = length / count / period;
        if (!(fit > 0.5 && fit < 2)) return;
        for (double& d : out.dashes) d *= fit;
        out.dashOffset *= fit;
    }

    // Une courbe de pression qui reste à pleine épaisseur est un contour simple
    bool fullPressure(ObjId curve)
    {
        const auto data = s.object(curve, tag("Data"));
        if (!data) return false;
        for (const auto& [t, v] : s.objects[*data].fields)
            if (const auto* records = v.as<Value::Array>()) {
                if (!budget.spend(records->size())) return false;
                return !records->empty() && std::all_of(records->begin(), records->end(), [](const Value& r) {
                    const auto* b = r.as<Value::Raw>();
                    return b && b->size() == 18 && Cursor{{b->data(), 18}, 8}.f64() >= 1 - 1e-9;
                });
            }
        return false;
    }

    // ------------------------------------------------------------ texte

    // Ce que grossissent les caractères d'un cadre
    double frameScale(ObjId id)
    {
        // Ni la transformation du cadre ni celle de ses groupes ne grossit les caractères : seulement « FTxS »
        const auto x = s.numbers<6>(source(id, tag("FTxS"), tag("TxFM")), tag("FTxS"));
        const Matrix type = x ? matrixOf(*x) : Matrix{};
        const bool valid = type.finite() && type.scale() > 1e-9;
        if (!valid) warn("cadres de texte dont l'échelle du texte n'est pas valide (importés sans elle)");
        return (valid ? type.scale() : 1) * base_.scale();
    }

    // Le numéro de la page où se trouve le milieu d'un cadre
    size_t pageOf(const Box& b, const Matrix& world) const
    {
        const Point middle = base_.inverted().value_or(Matrix{}).apply(world.apply({(b.x0 + b.x1) / 2, (b.y0 + b.y1) / 2}));
        for (size_t i = 1; i < pages_.size(); ++i)
            if (middle.x >= pages_[i].x0 && middle.x < pages_[i].x1) return firstPage_ + i;
        return firstPage_;
    }

    std::optional<Text> text(ObjId id, const Matrix& world)
    {
        // Un texte de page maîtresse ou de symbole garde le sien chez son modèle
        const auto story = s.object(source(id, tag("StSt"), tag("StMa")), tag("StSt")), frame = s.object(source(id, tag("TxtH"), tag("StMa")), tag("TxtH"));
        const auto b = frame ? s.numbers<4>(*frame, tag("FrmB")) : std::nullopt;
        if (!story || !b) return std::nullopt;
        const bool artistic = s.is(*frame, tag("ArFr"));
        const Box bounds = boxOf(*b);
        Text t;
        pageNumber_ = pageOf(bounds, world);
        readStory(*story, t);
        t.anchor = {t.align == Text::Align::Center ? (bounds.x0 + bounds.x1) / 2 : t.align == Text::Align::Right ? bounds.x1 : bounds.x0,
                    bounds.y0 + s.number(*frame, tag("ArtV")).value_or(0)};
        t.transform = world;
        t.typeScale = world.scale();
        if (!artistic) {
            if (s.arraySize(*frame, tag("ColW")) > 1) warn("cadres de texte à plusieurs colonnes (importés en une colonne)");
            t.frame = bounds;
            if (const auto v = s.choice(*frame, tag("Algn"))) {
                if (v->id == 1 || v->id == 2) t.fromTop = v->id / 2.0;
                else if (v->id != 0) warn("texte réparti sur la hauteur de son cadre (importé en haut)");
            }
            t.typeScale = frameScale(id);
        }
        const bool path = s.is(id, tag("CPTx"));
        if (path || s.is(id, tag("TxtC")) || s.is(id, tag("TxtS"))) {
            auto o = outline(id, s.is(id, tag("TxtS")) ? tag("ShpN") : tag("PCrv"), world);
            if (!o || o->contours.empty()) {
                warn(path ? "textes sur un tracé qui ne se lit pas (importés droits)" : "cadres de texte au contour qui ne se lit pas (importés comme des rectangles)");
                return t;
            }
            spend(o->work());
            o->transform(world);
            t.shape = std::move(*o);
            t.onPath = path;
            if (path) {
                // Deux textes au plus, un de chaque côté : le premier seul
                const auto unit = [&](Tag f, double none) { return std::clamp(slotNumber(s.field(*frame, f), 0).value_or(none), 0.0, 1.0); };
                t.start = unit(tag("Strt"), 0), t.end = unit(tag("Ends"), 1);
                const bool* back = slot<bool>(s.field(*frame, tag("Revr")), 0);
                t.flip = back && *back;
                t.frame.reset();
                t.typeScale = world.scale();
            }
        }
        return t;
    }

    // Un tableau (« TxtT ») : un cadre de texte par case remplie et les filets, une forme par sorte (craft-libs
    // crates/affinity/src/text.rs, MIT). Le texte de toutes les cases se suit, ligne par ligne, chacune finie par une fin de case.
    std::optional<std::vector<Node>> table(ObjId id, const Matrix& world)
    {
        const auto story = s.object(source(id, tag("StSt"), tag("StMa")), tag("StSt")), holder = s.object(source(id, tag("TxtH"), tag("StMa")), tag("TxtH"));
        const auto grid = holder ? s.object(*holder, tag("Tabl")) : std::nullopt;
        if (!story || !grid) return std::nullopt;
        const auto bounds = [&](Tag axis) {
            std::vector<double> out;
            const auto o = s.object(*grid, axis);
            const Value* v = o ? s.field(*o, tag("Posn")) : nullptr;
            const auto* a = v ? v->as<Value::Array>() : nullptr;
            if (!a || a->size() < 2 || a->size() > kMaxTableLines + 1 || !budget.spend(a->size())) return out;
            for (size_t i = 0; i < a->size(); ++i) {
                const auto x = slotNumber(v, i);
                if (!x || (!out.empty() && *x < out.back())) return std::vector<double>{};
                out.push_back(*x);
            }
            return out;
        };
        const std::vector<double> xs = bounds(tag("CPos")), ys = bounds(tag("RPos"));
        if (xs.empty() || ys.empty()) return std::nullopt;
        const size_t columns = xs.size() - 1, rows = ys.size() - 1, count = columns * rows;
        if (count > kMaxTableCells) {
            warn("tableaux de plus de 65 536 cases (laissés de côté)");
            return std::vector<Node>{};
        }
        spend(count);
        const auto within = [&](Tag holderTag, Tag type) {
            const auto o = s.object(*grid, holderTag);
            return o ? list(*o, type) : std::vector<ObjId>{};
        };
        std::vector<ObjId> cells = within(tag("Cell"), tag("Cell"));
        if (cells.size() != count) {
            warn("tableaux dont les cases ne suivent pas la grille (mise en forme des cases laissée de côté)");
            cells.clear();
        }
        const auto merged = [&](size_t i) { return i < cells.size() && i % columns != 0 && s.boolean(cells[i], tag("BrLf")) == true; }; // à la case de gauche

        Text all;
        pageNumber_ = pageOf({xs.front(), ys.front(), xs.back(), ys.back()}, world);
        cells_ = true;
        readStory(*story, all);
        cells_ = false;
        if (strokedText_) warn("contours du texte d'un tableau (laissés de côté)");
        const double scale = frameScale(id);
        std::vector<Node> out;
        size_t run = 0, at = 0, paragraph = 0; // où commence le texte de la case suivante
        for (size_t i = 0; i < count && run < all.runs.size(); ++i) {
            if (merged(i)) continue;
            cancellationPoint();
            Text t;
            size_t lines = 1;
            for (bool ended = false; !ended && run < all.runs.size();) {
                const Run& from = all.runs[run];
                const size_t stop = from.text.find(kCellEnd, at), last = std::min(stop, from.text.size());
                if (last > at) {
                    if (!budget.spend(kRunCost)) limited("trop de texte dans un tableau");
                    Run piece = from;
                    piece.text = from.text.substr(at, last - at);
                    for (size_t k = 0; k < piece.text.size(); ++k)
                        if (piece.text[k] == '\n' || piece.text[k] == '\r' || piece.text.compare(k, 3, "\u2029") == 0) ++lines;
                    t.runs.push_back(std::move(piece));
                }
                ended = stop != std::string::npos;
                at = ended ? stop + 1 : 0;
                if (!ended || at >= from.text.size()) ++run, at = 0;
            }
            for (size_t k = 0; k < lines && paragraph < all.paragraphs.size(); ++k) t.paragraphs.push_back(all.paragraphs[paragraph++]);
            if (t.runs.empty()) continue;
            if (!budget.nodes) limited("trop de calques");
            --budget.nodes;
            size_t right = i % columns + 1;
            while (right < columns && merged(i - i % columns + right)) ++right;
            Box b{xs[i % columns], ys[i / columns], xs[right], ys[i / columns + 1]};
            if (i < cells.size()) {
                if (const auto in = s.numbers<4>(cells[i], tag("Inse")); in && std::all_of(in->begin(), in->end(), [](double v) { return std::isfinite(v) && v >= 0; }))
                    b = {b.x0 + (*in)[0], b.y0 + (*in)[1], std::max(b.x0 + (*in)[0], b.x1 - (*in)[2]), std::max(b.y0 + (*in)[1], b.y1 - (*in)[3])};
                if (const auto v = s.choice(cells[i], tag("AliY")); v && (v->id == 1 || v->id == 2)) t.fromTop = v->id / 2.0;
            }
            t.align = t.paragraphs.empty() ? Text::Align::Left : t.paragraphs.front().align;
            t.frame = b;
            t.transform = world;
            t.typeScale = scale;
            Node cell;
            cell.kind = Node::Kind::Text;
            cell.text = std::move(t);
            out.push_back(std::move(cell));
        }
        if (run < all.runs.size()) warn("texte d'un tableau au-delà de sa dernière case (laissé de côté)");

        // Les filets par-dessus : ceux de même aspect font une seule forme
        const size_t first = out.size();
        const auto edges = [&](Tag which, bool vertical) {
            const std::vector<ObjId> found = within(which, tag("Edge"));
            const size_t across = vertical ? columns + 1 : columns;
            if (found.size() != across * (vertical ? rows : rows + 1)) {
                warn("tableaux dont les filets ne suivent pas la grille (laissés de côté)");
                return;
            }
            for (size_t i = 0; i < found.size(); ++i) {
                const size_t c = i % across, l = i / across;
                if (vertical && c < columns && merged(l * columns + c)) continue; // au milieu d'une case fusionnée
                const auto pen = s.object(found[i], tag("Fill")), line = s.object(found[i], tag("Line"));
                if (!pen || !line) continue;
                Contour edge;
                edge.start = world.apply({xs[c], ys[l]});
                const Point end = world.apply(vertical ? Point{xs[c], ys[l + 1]} : Point{xs[c + 1], ys[l]});
                edge.segments.push_back({edge.start, end, end});
                Outline o;
                o.contours.push_back(edge);
                spend(o.work());
                const auto look = stroke(*pen, *line, world, o);
                if (!look) continue;
                const auto same = std::find_if(out.begin() + static_cast<std::ptrdiff_t>(first), out.end(), [&](const Node& n) {
                    const Color *a = std::get_if<Color>(&n.stroke->paint), *b = std::get_if<Color>(&look->paint);
                    return a && b && *a == *b && n.stroke->width == look->width && n.stroke->cap == look->cap && n.stroke->dashes == look->dashes && n.stroke->dashOffset == look->dashOffset;
                });
                if (same != out.end()) {
                    // La suite du filet d'avant le prolonge
                    Contour& before = same->outline.contours.back();
                    Point& tip = before.segments.back()[2];
                    const Point d{tip.x - before.start.x, tip.y - before.start.y}, e{end.x - edge.start.x, end.y - edge.start.y};
                    if (!vertical && tip.x == edge.start.x && tip.y == edge.start.y && std::abs(d.x * e.y - d.y * e.x) < 1e-9) before.segments.back()[1] = tip = end;
                    else same->outline.contours.push_back(std::move(edge));
                    continue;
                }
                if (out.size() - first >= kMaxTableLooks) {
                    warn("filets de tableau de trop d'aspects différents (les derniers sont laissés de côté)");
                    return;
                }
                Node n;
                n.kind = Node::Kind::Shape;
                n.name = tr("Filets");
                n.outline = std::move(o);
                n.stroke = *look;
                out.push_back(std::move(n));
            }
        };
        edges(tag("CEdg"), true);
        edges(tag("REdg"), false);
        if (const auto format = s.object(*grid, tag("TFmt")))
            for (const ObjId c : list(*format, tag("Clls"))) {
                const auto fill = s.object(c, tag("Fill"));
                const auto paint = fill ? s.object(*fill, tag("FDeF")) : std::nullopt;
                if (paint && !s.is(*paint, tag("FilN"))) {
                    warn("fonds des cases d'un tableau (laissés de côté)");
                    break;
                }
            }
        return out;
    }

    void readStory(ObjId story, Text& out)
    {
        textStroke_.reset();
        mixedStrokes_ = strokedText_ = false;
        size_t total = 0;
        bool opening = true; // le caractère suivant ouvre un paragraphe
        for (const ObjId block : list(story, tag("Blok"))) {
            const auto paragraphs = s.object(block, tag("PAtt")), attributes = s.object(block, tag("GAtt"));
            const auto slots = [&](std::optional<ObjId> o) { return o ? s.arraySize(*o, tag("Runs")) : size_t(0); };
            if (!budget.spend(1 + slots(paragraphs) + slots(attributes))) {
                warn("texte au-delà du travail permis pour un document (coupé)");
                break;
            }
            const auto glyphs = s.object(block, tag("Glyp"));
            const size_t room = std::min(kMaxStoryChars, budget.chars) - total;
            std::u32string chars;
            if (!glyphs || !characters(*glyphs, room, chars)) {
                warn("un bloc de texte sans caractères lisibles (laissé de côté)");
                continue;
            }
            const bool cut = chars.size() > room;
            if (cut) {
                chars.resize(room);
                warn("texte trop long (coupé)");
            }
            total += chars.size();
            // Les mises en forme, par fins croissantes ; sans fin, celle du reste du bloc
            std::vector<std::pair<size_t, Paragraph>> formats;
            if (paragraphs)
                for (const ObjId run : s.list(*paragraphs, tag("Runs")))
                    if (const auto item = s.object(run, tag("Item"))) {
                        const auto index = s.integer(run, tag("Indx"));
                        formats.emplace_back(index && *index >= 0 ? static_cast<size_t>(*index) : SIZE_MAX, paragraph(*item));
                    }
            std::stable_sort(formats.begin(), formats.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            for (size_t i = 0, f = 0; i < chars.size(); ++i) {
                if (opening) {
                    while (f < formats.size() && formats[f].first <= i) ++f;
                    if (out.paragraphs.size() < kMaxParagraphs) out.paragraphs.push_back(f < formats.size() ? formats[f].second : Paragraph{});
                }
                opening = chars[i] == U'\n' || chars[i] == U'\r' || chars[i] == U'\u2029' || chars[i] == kCellBreak;
            }
            size_t start = 0;
            if (attributes)
                for (const ObjId run : s.list(*attributes, tag("Runs"))) {
                    const auto index = s.integer(run, tag("Indx"));
                    const size_t end = index && *index >= 0 ? static_cast<size_t>(std::min<uint64_t>(static_cast<uint64_t>(*index), chars.size())) : 0;
                    if (!index || *index < 0 || static_cast<uint64_t>(*index) > chars.size() || end < start)
                        warn("plage d'attributs de texte qui n'est pas valide (ramenée au texte)");
                    if (end <= start) continue;
                    addRun(out.runs, s.object(run, tag("Item")), chars, start, end);
                    start = end;
                }
            if (start < chars.size()) addRun(out.runs, std::nullopt, chars, start, chars.size());
            if (cut) break;
        }
        budget.chars -= std::min(budget.chars, total);
        if (!out.paragraphs.empty()) out.align = out.paragraphs.front().align;
    }

    // Les caractères d'un bloc, un de plus que room au besoin ; un objet en ligne (numéro de page…) en prend un
    bool characters(ObjId glyphs, size_t room, std::u32string& out)
    {
        const auto add = [&](const std::string& t) {
            for (size_t i = 0; i < t.size() && out.size() <= room;) {
                const auto c = static_cast<uint8_t>(t[i]);
                const size_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4; // UTF-8 valide (cleanUtf8)
                char32_t v = n == 1 ? c : c & (0x7F >> n);
                for (size_t k = 1; k < n; ++k) v = v << 6 | (static_cast<uint8_t>(t[i + k]) & 0x3F);
                out.push_back(v);
                i += n;
            }
        };
        if (const std::string* t = s.text(glyphs, tag("Utf8"))) {
            add(*t);
            return true;
        }
        const std::vector<ObjId> segments = list(glyphs, tag("Mixd"));
        for (const ObjId seg : segments) {
            for (const ObjId inline_ : list(seg, tag("Glys"))) {
                if (out.size() > room) break;
                if (s.is(inline_, tag("PgNG")) && s.integer(inline_, tag("Type")).value_or(0) == 0 && s.integer(inline_, tag("PgNm")).value_or(0) == 0) {
                    out.push_back(kPageNumber);
                    continue;
                }
                out.push_back(0xFFFC);
                const auto kind = s.is(inline_, tag("BrGl")) ? s.choice(inline_, tag("HdBk")) : std::nullopt;
                if (kind && kind->id == 4 && cells_) out.back() = kCellBreak;
                if (!kind || kind->id != 4) warn("champs de texte, comme le nom du fichier (retirés du texte)");
            }
            if (const std::string* t = s.text(seg, tag("Utf8"))) add(*t);
            if (out.size() > room) break;
        }
        return !segments.empty();
    }

    void addRun(std::vector<Run>& runs, std::optional<ObjId> attributes, const std::u32string& chars, size_t from, size_t to)
    {
        std::string text;
        for (size_t i = from; i < to; ++i) {
            const char32_t c = chars[i];
            if (c == 0 || c == 0xFFFC) continue;
            if (c == kCellBreak) {
                text += kCellEnd;
                continue;
            }
            if (c == kPageNumber) {
                text += std::to_string(pageNumber_);
                continue;
            }
            if (c < 0x80) text += static_cast<char>(c);
            else if (c < 0x800) text += {static_cast<char>(0xC0 | c >> 6), static_cast<char>(0x80 | (c & 0x3F))};
            else if (c < 0x10000) text += {static_cast<char>(0xE0 | c >> 12), static_cast<char>(0x80 | (c >> 6 & 0x3F)), static_cast<char>(0x80 | (c & 0x3F))};
            else text += {static_cast<char>(0xF0 | c >> 18), static_cast<char>(0x80 | (c >> 12 & 0x3F)), static_cast<char>(0x80 | (c >> 6 & 0x3F)), static_cast<char>(0x80 | (c & 0x3F))};
        }
        if (text.empty()) return;
        Run run;
        run.size = 12 * dpi_ / 72;
        if (!attributes) warn("texte sans attributs de caractère (importé avec ceux par défaut)");
        else if (budget.spend(kRunCost)) readAttributes(*attributes, run);
        else warn("texte au-delà du travail permis pour un document (attributs par défaut)");
        if (!runs.empty() && runs.back().sameStyle(run)) {
            runs.back().text += text;
            return;
        }
        run.text = std::move(text);
        runs.push_back(std::move(run));
    }

    template <class T> static const T* slot(const Value* v, size_t i)
    {
        const auto* a = v ? v->as<Value::Array>() : nullptr;
        return a && i < a->size() ? (*a)[i].as<T>() : nullptr;
    }
    static std::optional<double> slotNumber(const Value* v, size_t i)
    {
        const double* d = slot<double>(v, i);
        return d && std::isfinite(*d) ? std::optional(*d) : std::nullopt;
    }
    static std::optional<int64_t> slotInteger(const Value* v, size_t i)
    {
        if (const auto* n = slot<int64_t>(v, i)) return *n;
        const auto* u = slot<uint64_t>(v, i);
        return u && *u <= INT64_MAX ? std::optional(static_cast<int64_t>(*u)) : std::nullopt;
    }

    void readAttributes(ObjId id, Run& run)
    {
        const Value *numbers = s.field(id, tag("Doub")), *ints = s.field(id, tag("Ints")), *objects = s.field(id, tag("Objs"));
        const auto object = [&](size_t i) {
            const auto* r = slot<Value::Ref>(objects, i);
            return r ? r->id : std::nullopt;
        };
        if (const auto v = slotNumber(numbers, 0); v && *v > 0 && *v < 1e6) run.size = *v;
        if (const auto v = slotNumber(numbers, 4); v && std::abs(*v) < 1e3) run.tracking = *v;
        if (slotInteger(ints, 4) == 1)
            if (const auto v = slotNumber(numbers, 13); v && *v > 0 && *v < 1e6) run.leading = v;
        readTextColor(object(0), run);
        // Tout le texte a le même contour, ou il est laissé de côté
        const auto line = object(1) && object(2) ? stroke(*object(1), *object(2), {}, {}) : std::nullopt;
        const auto same = [](const std::optional<Stroke>& a, const std::optional<Stroke>& b) {
            if (!a || !b) return !a && !b;
            const Color *p = std::get_if<Color>(&a->paint), *q = std::get_if<Color>(&b->paint);
            return p && q && *p == *q && a->width == b->width && a->align == b->align;
        };
        if (!textStroke_) textStroke_ = line;
        else if (!same(*textStroke_, line)) mixedStrokes_ = true;
        strokedText_ |= line.has_value();
        const auto asked = s.object(id, tag("DFnt")), found = s.object(id, tag("RFnt"));
        const auto word = [&](std::optional<ObjId> f, Tag t) {
            const std::string* v = f ? s.text(*f, t) : nullptr;
            return v ? *v : std::string();
        };
        // La police trouvée par Affinity (celle des emoji, par exemple), quand elle est inscrite
        const bool resolved = found && (!word(found, tag("Famy")).empty() || !word(found, tag("Post")).empty());
        const std::optional<ObjId> font = resolved ? found : asked;
        if (resolved && (word(found, tag("Famy")) != word(asked, tag("Famy")) || word(found, tag("Post")) != word(asked, tag("Post"))))
            warn("texte dans une police de remplacement choisie par Affinity (importé avec elle)");
        run.family = word(font, tag("Famy"));
        run.postscript = word(font, tag("Post"));
        for (std::string* name : {&run.family, &run.postscript})
            if (name->size() > kMaxFontName) {
                warn("noms de police de plus de 256 octets (police par défaut)");
                name->clear();
            }
        if (font) {
            const int64_t weight = s.integer(*font, tag("Wegt")).value_or(400);
            if (weight >= 1 && weight <= 1000) run.weight = static_cast<int>(weight);
            else warn("graisse de police qui n'est pas valide (importée comme normale)");
            run.italic = s.boolean(*font, tag("Ital")).value_or(false);
        }
        const auto decoration = [&](size_t i) {
            const int64_t v = slotInteger(ints, i).value_or(0);
            if (v != 0 && v != 1) warn("soulignement ou texte barré d'une sorte inconnue (laissé de côté)");
            return v == 1;
        };
        run.underline = decoration(0), run.strikethrough = decoration(1);
        if (const double h = slotNumber(numbers, 10).value_or(1); h > 0 && h < 100) run.across = h;
        if (const auto features = object(7)) {
            size_t n = 0;
            for (const ObjId f : s.list(*features, tag("Setn"))) {
                const auto name = s.integer(f, tag("Feat")), value = s.integer(f, tag("Valu"));
                std::string word;
                if (name && *name > 0 && *name <= UINT32_MAX)
                    for (int k = 24; k >= 0; k -= 8) word += static_cast<char>(*name >> k & 0xFF);
                const bool simple = value && (*value == 0 || *value == 1);
                if (simple && word == "CAP\x01") run.capitals = *value == 1;
                else if (simple && word.size() == 4 && ++n <= 64 && std::all_of(word.begin(), word.end(), [](unsigned char c) { return c < 128 && std::isalnum(c); }))
                    run.features.push_back(*value ? word : "-" + word);
                else warn("fonctions OpenType du texte à plusieurs choix (laissées de côté)");
            }
        }
    }

    void readTextColor(std::optional<ObjId> id, Run& run)
    {
        std::optional<ObjId> fill = id;
        if (id && s.is(*id, tag("FDsc"))) fill = s.object(*id, tag("FDeF"));
        if (fill && s.is(*fill, tag("FilS"))) {
            const auto c = s.object(*fill, tag("Colr"));
            if (const auto v = c ? color(*c) : std::nullopt) {
                run.color = *v;
                return;
            }
        }
        if (fill && (s.is(*fill, tag("FilG")) || s.is(*fill, tag("FilB")))) warn("texte rempli d'un dégradé ou d'une image (importé en noir)");
        else if (fill && s.is(*fill, tag("FilN"))) warn("texte sans fond (importé en noir)");
        else warn("texte dont la couleur ne se lit pas (importé en noir)");
    }

    // « Doub » : 0 le multiple de l'interlignage automatique, 1 l'interlignage fixe, 2 le retrait gauche, 3 le droit, 4 celui de la
    // première ligne, 5 et 6 les espaces avant et après (craft-libs crates/affinity/src/text.rs, MIT). « Ints » : 0 l'alignement,
    // 1 l'interlignage : 0 la hauteur de ligne de la police, 1 le corps (mesurés sur affinity-samples 11-text), 2 fixe.
    Paragraph paragraph(ObjId id)
    {
        const Value *numbers = s.field(id, tag("Doub")), *ints = s.field(id, tag("Ints"));
        const auto at = [&](size_t i) {
            const double v = slotNumber(numbers, i).value_or(0);
            return std::abs(v) < 1e6 ? v : 0;
        };
        Paragraph p;
        const int64_t a = slotInteger(ints, 0).value_or(0);
        if (a < 0 || a > 3) warn("alignement de paragraphe inconnu (importé à gauche)");
        p.align = a == 1 ? Text::Align::Center : a == 2 ? Text::Align::Right : a == 3 ? Text::Align::Justify : Text::Align::Left;
        p.left = at(2), p.right = at(3), p.first = at(4), p.before = std::max(at(5), 0.0), p.after = std::max(at(6), 0.0);
        const int64_t kind = slotInteger(ints, 1).value_or(0);
        if (kind == 2 && at(1) > 0) p.leading = at(1);
        else if (kind < 0 || kind > 2) warn("interlignage de paragraphe d'une sorte inconnue (importé en automatique)");
        p.ofSize = kind == 1;
        if (const double m = at(0); m > 0 && m < 100) p.autoLeading = m;
        return p;
    }

    // ------------------------------------------------------------ images

    std::pair<uint32_t, uint32_t> sizeOf(ObjId bitmap) const
    {
        const auto side = [&](Tag t) {
            const int64_t v = s.integer(bitmap, t).value_or(0);
            return v > 0 && v <= INT32_MAX ? static_cast<uint32_t>(v) : 0u;
        };
        return {side(tag("BmpW")), side(tag("BmpH"))};
    }
    static Tag channelTag(const char (&prefix)[4], size_t c) { return tag({prefix[0], prefix[1], prefix[2], static_cast<char>('0' + c), 0}); }

    struct Crop {
        uint32_t x0, y0, x1, y1;
    };

    std::optional<Picture> nodePicture(ObjId id, const Matrix& world)
    {
        const auto bitmap = s.object(id, tag("Bitm"));
        if (!bitmap || !s.is(*bitmap, tag("DyBm"))) {
            warn(bitmap ? "calques de pixels rangés d'une façon inconnue" : "calques de pixels sans pixels");
            return std::nullopt;
        }
        const auto [w, h] = sizeOf(*bitmap);
        if (!w || !h) return std::nullopt;
        // Une image importée : le fichier d'origine, tel quel
        const bool tiled = s.field(*bitmap, tag("Sta1")) != nullptr, placedImage = s.is(id, tag("ImgN"));
        const std::string* source = s.entry(*bitmap, tag("Bckg"));
        if (source && !source->empty() && (placedImage || !tiled)) {
            try {
                std::vector<uint8_t> file = original(*source);
                // Un HEIC ou un AVIF ne se décode pas ici : ses pixels rangés en tuiles servent, s'il y en a
                if (!isHeif(file) || !tiled) return Picture{w, h, true, std::move(file), world};
            } catch (const Error& e) {
                if (e.kind == Error::Kind::Limit) throw;
                warn("une image incorporée qui ne se lit pas (ses pixels en cache ont servi)");
            }
        }
        // Le cadre de son contenu : un calque presque vide de la taille du document reste petit
        Crop crop{0, 0, w, h};
        const Value* used = s.field(id, tag("BitR"));
        if (const auto* v = used ? used->as<Value::Ints>() : nullptr; v && v->size() == 4 && (*v)[0] > INT32_MIN + 1) {
            const auto in = [](int32_t x, uint32_t most) { return static_cast<uint32_t>(std::clamp<int64_t>(x, 0, most)); };
            crop = {in((*v)[0], w), in((*v)[1], h), in((*v)[2], w), in((*v)[3], h)};
        }
        if (s.field(*bitmap, tag("Bckg")) && tiled && !placedImage && !allFromSource(*bitmap)) warn("images importées puis retouchées (leurs pixels enregistrés ont servi)");
        return decode(*bitmap, crop, world);
    }

    bool allFromSource(ObjId bitmap) const
    {
        for (size_t c = 1; c <= 4; ++c) {
            const Value* v = s.field(bitmap, channelTag("Sta", c));
            const auto* a = v ? v->as<Value::Array>() : nullptr;
            if (!a || a->empty() || !std::all_of(a->begin(), a->end(), [](const Value& e) { return isState(e, 5); })) return false;
        }
        return true;
    }
    static bool isState(const Value& v, uint64_t state)
    {
        const auto* u = v.as<uint64_t>();
        return u && *u == state;
    }

    static bool isHeif(const std::vector<uint8_t>& b)
    {
        if (b.size() < 12 || std::memcmp(b.data() + 4, "ftyp", 4) != 0) return false;
        for (const char* brand : {"heic", "heix", "hevc", "hevx", "heim", "heis", "mif1", "msf1", "avif", "avis"})
            if (std::memcmp(b.data() + 8, brand, 4) == 0) return true;
        return false;
    }

    // L'entrée « c/N » est un flux dont la racine garde le fichier dans « Data »
    std::vector<uint8_t> original(const std::string& name)
    {
        const std::vector<uint8_t> bytes = archive_.read(name);
        Stream inner = parseStream({bytes.data(), bytes.size()});
        const Value* v = inner.field(inner.root, tag("Data"));
        const auto* data = v ? v->as<Value::Raw>() : nullptr;
        if (!data || data->empty()) malformed("image incorporée sans données");
        return *data;
    }

    // Un calque de masque : une couche de gris, lue sur over ; hors de ses pixels, il cache tout
    std::optional<Picture> maskPixels(ObjId id, const Matrix& world, const std::optional<Box>& over)
    {
        const auto bitmap = s.object(id, tag("Bitm"));
        if (!bitmap) return std::nullopt;
        const auto [w, h] = sizeOf(*bitmap);
        const auto format = s.choice(*bitmap, tag("Frmt"));
        if (!w || !h || !format || (format->id != 6 && format->id != 7)) {
            warn("masques de pixels d'un format inconnu (importés sans eux)");
            return std::nullopt;
        }
        Crop crop{0, 0, w, h};
        if (over) {
            const auto c = cropTo(*over, world, w, h);
            // Ce qu'il masque est tout à fait en dehors : tout est caché, ce que dit aussi un pixel noir
            if (!c) return Picture{1, 1, false, {0, 0, 0, 255}, world};
            crop = *c;
        }
        return decode(*bitmap, crop, world);
    }

    static std::optional<Crop> cropTo(const Box& over, const Matrix& world, uint32_t w, uint32_t h)
    {
        const auto inverse = world.inverted();
        if (!inverse) return std::nullopt;
        Bounds b;
        for (const Point& p : over.corners()) {
            const Point q = inverse->apply(p);
            if (!std::isfinite(q.x) || !std::isfinite(q.y)) return Crop{0, 0, w, h};
            b.add(q);
        }
        const auto in = [](double v, uint32_t most) { return static_cast<uint32_t>(std::clamp(v, 0.0, double(most))); };
        const Crop c{in(std::floor(b.box->x0) - 1, w), in(std::floor(b.box->y0) - 1, h), in(std::ceil(b.box->x1) + 1, w), in(std::ceil(b.box->y1) + 1, h)};
        return c.x1 > c.x0 && c.y1 > c.y0 ? std::optional(c) : std::nullopt;
    }

    // L'image qu'Affinity garde d'un document incorporé ou d'un symbole
    std::optional<Picture> embeddedPicture(ObjId id, const Matrix& world)
    {
        const auto e = s.object(id, tag("Bitm"));
        const auto cache = e ? s.object(*e, tag("Cach")) : std::nullopt;
        const auto box = e ? s.numbers<4>(*e, tag("ChBB")) : std::nullopt;
        if (!cache || !box) return std::nullopt;
        const auto [w, h] = sizeOf(*cache);
        if (!w || !h) return std::nullopt;
        const auto& [x0, y0, x1, y1] = *box;
        // Son origine est le centre de son contenu
        const Matrix place{(x1 - x0) / w, 0, 0, (y1 - y0) / h, x0 - (x0 + x1) / 2, y0 - (y0 + y1) / 2};
        return decode(*cache, {0, 0, w, h}, place.then(world));
    }

    // Les tuiles d'un bitmap dans crop, en RVBA 8 bits ; chacune : 256 octets sur 256 rangées d'une seule couche
    std::optional<Picture> decode(ObjId bitmap, const Crop& crop, const Matrix& world)
    {
        if (crop.x1 <= crop.x0 || crop.y1 <= crop.y0) return std::nullopt;
        const uint64_t w = crop.x1 - crop.x0, h = crop.y1 - crop.y0;
        // Un très grand calque (un masque de toute une page, le plus souvent) est lu un pixel sur 2, 4…
        uint32_t step = 1;
        const auto shrunk = [&](uint64_t n) { return (n + step - 1) / step; };
        while (shrunk(w) * shrunk(h) > kLayerPixels) {
            step *= 2;
            if (step > 1u << 12) {
                warn("calques de pixels trop grands pour être lus (laissés de côté)");
                return std::nullopt;
            }
        }
        const auto outW = static_cast<uint32_t>(shrunk(w)), outH = static_cast<uint32_t>(shrunk(h));
        const size_t pixels = size_t(outW) * outH;
        if (pixels > budget.pixels) {
            warn("calques de pixels au-delà de ce qu'un document peut contenir (laissés de côté)");
            return std::nullopt;
        }
        budget.pixels -= pixels;
        const auto format = s.choice(bitmap, tag("Frmt"));
        size_t channels = 0, depth = 1;
        switch (format ? format->id : 0xFFFF) {
        case 0: channels = 4; break;
        case 1: channels = 4, depth = 2; break;
        case 4: channels = 5; break;
        case 6: channels = 1; break;
        case 7: channels = 1, depth = 2; break;
        default: warn("calques de pixels en gris, en Lab ou en 32 bits"); return std::nullopt;
        }

        std::vector<Grid> grids;
        bool needsSource = false;
        for (size_t c = 1; c <= channels; ++c) {
            grids.push_back(grid(bitmap, c, depth));
            needsSource |= std::find(grids.back().states.begin(), grids.back().states.end(), 5) != grids.back().states.end();
        }
        std::vector<uint8_t> source;
        uint32_t sourceWidth = 0;
        const std::string* name = s.entry(bitmap, tag("Bckg"));
        if (needsSource && format->id == 0 && name && s.integer(bitmap, tag("LInf")) == 0 && s.integer(bitmap, tag("TInf")) == 0) {
            const auto [bw, bh] = sizeOf(bitmap);
            const uint64_t all = uint64_t(bw) * bh; // l'image entière est décodée pour chaque calque qui la lit
            if (all > budget.pixels || all > kLayerPixels) limited("pixels d'une image incorporée");
            budget.pixels -= static_cast<size_t>(all);
            sourceWidth = bw;
            try {
                const std::vector<uint8_t> file = original(*name);
                if (decode_) source = decode_(file, bw, bh);
            } catch (const Error& e) {
                if (e.kind == Error::Kind::Limit) throw;
            }
            if (source.size() != all * 4) source.clear();
        }
        // Une couleur restée dans un original illisible sortirait en blanc opaque si l'alpha, lui, est enregistré
        if (needsSource && source.empty() && channels > 1)
            for (size_t c = 0; c + 1 < channels; ++c)
                for (size_t i = 0; i < grids[c].states.size(); ++i)
                    if (grids[c].states[i] == 5 && (i >= grids.back().states.size() || grids.back().states[i] != 5)) {
                        warn("images dont les pixels ne sont que dans un original qui ne se décode pas, comme les photos HEIC (laissées de côté)");
                        return std::nullopt;
                    }

        const size_t stride = channels == 5 ? 5 : 4;
        std::vector<uint8_t> out(pixels * stride);
        const uint32_t across = kTile / static_cast<uint32_t>(depth); // pixels d'une rangée de tuile
        const auto put = [&](size_t channel, uint32_t ox, uint32_t oy, const auto& value) {
            const uint32_t y1 = std::min(oy + kTile, crop.y1), x1 = std::min(ox + across, crop.x1);
            const auto firstOf = [&](uint32_t from, uint32_t origin) { // le premier pixel gardé
                return from <= origin ? origin : origin + (from - origin + step - 1) / step * step;
            };
            for (uint32_t y = firstOf(oy, crop.y0); y < y1; y += step) {
                uint8_t* row = &out[size_t((y - crop.y0) / step) * outW * stride];
                for (uint32_t x = firstOf(ox, crop.x0); x < x1; x += step) row[size_t((x - crop.x0) / step) * stride + channel] = value(x - ox, y - oy);
            }
        };
        struct Place {
            size_t channel;
            uint32_t ox, oy;
        };
        std::vector<std::pair<std::string, std::vector<Place>>> stored; // chaque tuile une fois, même partagée par des couches
        std::unordered_map<std::string, size_t> rank;
        for (size_t c = 0; c < channels; ++c) {
            const Grid& g = grids[c];
            const std::vector<ObjId> tiles = list(bitmap, channelTag("Idx", c + 1));
            size_t next = 0;
            for (size_t t = 0; t < g.states.size(); ++t) {
                const uint64_t ox = uint64_t(t % g.across) * across, oy = uint64_t(t / g.across) * kTile;
                const bool inside = ox < crop.x1 && ox + across > crop.x0 && oy < crop.y1 && oy + kTile > crop.y0;
                const uint8_t state = g.states[t];
                const auto at = Place{c, static_cast<uint32_t>(ox), static_cast<uint32_t>(oy)};
                if (state == 4) {
                    if (next >= tiles.size()) malformed("une tuile de pixels manque");
                    const ObjId block = tiles[next++];
                    if (!inside) continue;
                    const std::string* entry = s.entry(block, tag("Data"));
                    if (!entry) malformed("tuile de pixels sans données");
                    const auto [it, fresh] = rank.emplace(*entry, stored.size());
                    if (fresh) stored.push_back({*entry, {}});
                    stored[it->second].second.push_back(at);
                } else if (state > 5) {
                    malformed("état inconnu d'une tuile de pixels");
                } else if (state == 3) {
                    warn("calques de pixels en 32 bits");
                } else if (state == 5 && source.empty()) {
                    warn("calques de pixels dessinés d'après une image incorporée (laissés vides)");
                } else if (!inside) {
                    continue;
                } else if (state == 2) {
                    put(c, at.ox, at.oy, [](uint32_t, uint32_t) { return uint8_t(255); });
                } else if (state == 5) {
                    put(c, at.ox, at.oy, [&](uint32_t x, uint32_t y) {
                        const size_t i = (size_t(at.oy + y) * sourceWidth + at.ox + x) * 4 + c;
                        return i < source.size() ? source[i] : uint8_t(0);
                    });
                }
            }
        }
        if (step > 1) {
            if (stored.size() > archive_.left() / kTileBytes) {
                warn("calques de pixels trop grands pour être lus (laissés de côté)");
                return std::nullopt;
            }
            warn("calques de pixels de plus de 64 mégapixels (lus à une résolution réduite)");
        }
        for (const auto& [entry, places] : stored) {
            std::vector<uint8_t> tile = archive_.read(entry);
            // Les anciens fichiers rangent une tuile dans un flux d'un seul champ
            if (tile.size() == kTileBytes + 22 && std::memcmp(tile.data(), "\x00\xFFKS", 4) == 0) {
                tile.erase(tile.begin(), tile.begin() + 21);
                tile.pop_back();
            }
            if (tile.size() != kTileBytes) malformed("taille d'une tuile de pixels");
            for (const Place& p : places) {
                if (depth == 1) put(p.channel, p.ox, p.oy, [&](uint32_t x, uint32_t y) { return tile[size_t(y) * kTile + x]; });
                else put(p.channel, p.ox, p.oy, [&](uint32_t x, uint32_t y) {
                    const size_t i = size_t(y) * kTile + size_t(x) * 2;
                    return static_cast<uint8_t>(((tile[i] | tile[i + 1] << 8) + 128) / 257);
                });
            }
        }
        Picture p{outW, outH, false, {}, Matrix{double(step), 0, 0, double(step), double(crop.x0), double(crop.y0)}.then(world)};
        if (channels == 1) {
            for (size_t i = 0; i < pixels; ++i) out[4 * i + 1] = out[4 * i + 2] = out[4 * i], out[4 * i + 3] = 255;
        } else if (channels == 5) { // sans gestion des couleurs, comme PhotoCraft : (1 - encre) × (1 - noir)
            for (size_t i = 0; i < pixels; ++i) {
                const uint8_t* q = &out[5 * i];
                const std::array<uint8_t, 5> k{q[0], q[1], q[2], q[3], q[4]};
                for (size_t c = 0; c < 3; ++c) out[4 * i + c] = static_cast<uint8_t>(((255 - k[c]) * (255 - k[3]) + 127) / 255);
                out[4 * i + 3] = k[4];
            }
            out.resize(pixels * 4);
        }
        p.bytes = std::move(out);
        return p;
    }

    struct Grid {
        size_t across = 1; // tuiles d'une rangée
        std::vector<uint8_t> states;
    };
    Grid grid(ObjId bitmap, size_t c, size_t depth) const
    {
        const auto [w, h] = sizeOf(bitmap);
        const size_t tw = (size_t(w) * depth + kTile - 1) / kTile, th = (size_t(h) + kTile - 1) / kTile;
        const auto count = [&](Tag t, size_t fallback) {
            const int64_t v = s.integer(bitmap, t).value_or(-1);
            return v < 0 ? fallback : static_cast<size_t>(std::min<int64_t>(v, INT32_MAX));
        };
        const size_t across = count(channelTag("TWi", c), tw), down = count(channelTag("THi", c), th);
        Grid g;
        g.across = std::max<size_t>(across, 1);
        const Value* v = s.field(bitmap, channelTag("Sta", c));
        if (const auto* a = v ? v->as<Value::Array>() : nullptr) {
            // Une grille plus grande que le bitmap a des tuiles qu'aucun cadre n'atteint
            const size_t n = std::min({a->size(), tw * th, across * down});
            for (size_t i = 0; i < n; ++i) {
                const auto* u = (*a)[i].as<uint64_t>();
                g.states.push_back(u && *u < 255 ? static_cast<uint8_t>(*u) : uint8_t(255));
            }
        }
        return g;
    }

    // ------------------------------------------------------------ documents incorporés

    // L'entrée « EmbC » : « EmDc », quatre octets et un document Affinity entier ; sa première page, dont le centre (celui de
    // la page, du premier plan de travail ou du contenu) est l'origine du calque
    std::optional<std::vector<Node>> embeddedDocument(ObjId id, const Matrix& world)
    {
        const auto e = s.object(id, tag("Bitm"));
        const auto content = e ? s.object(*e, tag("EmCn")) : std::nullopt;
        const std::string* entry = content ? s.entry(*content, tag("EmbC")) : nullptr;
        if (!entry || entry->empty()) return std::nullopt;
        if (depth_ >= kMaxEmbedDepth) {
            warn("documents incorporés l'un dans l'autre sur plus de quatre niveaux");
            return std::nullopt;
        }
        std::vector<uint8_t> data;
        try {
            data = archive_.read(*entry);
        } catch (const Error&) {
            return std::nullopt;
        }
        if (data.size() < 12 || std::memcmp(data.data(), "EmDc", 4) != 0) return std::nullopt;
        const Bytes inner{data.data() + 8, data.size() - 8};
        if (!isContainer(inner)) return std::nullopt;
        // Une première lecture trouve sa page, la seconde le place ; les deux comptent, même manquées
        const auto readAt = [&](const Matrix& base) -> std::optional<Document> {
            Limits limits = archive_.limits();
            limits.total = archive_.left();
            size_t extracted = 0;
            std::optional<Document> doc;
            try {
                Archive a(inner, limits);
                try {
                    doc = readFrom(a, budget, decode_, base, depth_ + 1);
                } catch (const Error&) {
                    extracted = a.extracted();
                    throw;
                }
                extracted = a.extracted();
            } catch (const Error& why) {
                warn(arg(tr("documents incorporés qui ne se lisent pas (%1)"), why.what()));
            }
            archive_.charge(extracted); // au plus ce qui restait
            return doc;
        };
        Box page;
        {
            const auto probe = readAt({});
            if (!probe) return std::nullopt;
            const Spread& sp = probe->spreads.front();
            const auto bounds = s.choice(*e, tag("PBBx")); // 2 : le cadre du contenu, comme pour une image en cache
            const auto board = std::find_if(sp.nodes.begin(), sp.nodes.end(), [](const Node& n) { return n.kind == Node::Kind::Artboard; });
            Bounds drawn;
            addVisible(sp.nodes, drawn);
            if (bounds && bounds->id == 2) page = drawn.box.value_or(sp.bounds);
            else if (!sp.pages.empty()) page = sp.pages.front();
            else if (board != sp.nodes.end()) page = board->board;
            else page = drawn.box.value_or(sp.bounds);
        }
        const Matrix base = Matrix{1, 0, 0, 1, -(page.x0 + page.x1) / 2, -(page.y0 + page.y1) / 2}.then(world);
        if (!base.finite()) {
            warn("documents incorporés dont la place n'est pas valide");
            return std::nullopt;
        }
        auto doc = readAt(base);
        if (!doc) return std::nullopt;
        for (const std::string& w : doc->warnings) warn(arg(tr("%1 [dans des documents incorporés]"), w));
        if (doc->spreads.size() > 1) warn("documents incorporés de plusieurs pages (la première est importée)");
        return std::move(doc->spreads.front().nodes);
    }

public:
    static Document readFrom(Archive& archive, Budget& budget, const SourceDecoder& decode, const Matrix& base, int depth)
    {
        const Stream stream = [&] {
            const std::vector<uint8_t> doc = archive.read("doc.dat");
            return parseStream({doc.data(), doc.size()});
        }();
        return ModelReader(stream, archive, budget, decode, base, depth).document();
    }
};

} // namespace

void Box::add(const Box& b)
{
    x0 = std::min(x0, b.x0);
    y0 = std::min(y0, b.y0);
    x1 = std::max(x1, b.x1);
    y1 = std::max(y1, b.y1);
}

Matrix Matrix::then(const Matrix& o) const
{
    return {o.a * a + o.c * b, o.b * a + o.d * b, o.a * c + o.c * d, o.b * c + o.d * d, o.a * e + o.c * f + o.e, o.b * e + o.d * f + o.f};
}

double Matrix::scale() const { return std::sqrt(std::abs(a * d - b * c)); }

bool Matrix::finite() const
{
    return std::isfinite(a) && std::isfinite(b) && std::isfinite(c) && std::isfinite(d) && std::isfinite(e) && std::isfinite(f);
}

std::optional<Matrix> Matrix::inverted() const
{
    const double det = a * d - b * c;
    if (!std::isfinite(det) || std::abs(det) <= 1e-12) return std::nullopt;
    Matrix m{d / det, -b / det, -c / det, a / det, 0, 0};
    m.e = -(m.a * e + m.c * f);
    m.f = -(m.b * e + m.d * f);
    return m;
}

Matrix matrixOf(const std::array<double, 6>& m) { return {m[0], m[3], m[1], m[4], m[2], m[5]}; }

size_t Outline::work() const
{
    size_t n = contours.size();
    for (const Contour& c : contours) n += c.segments.size();
    return n;
}

void Outline::transform(const Matrix& m)
{
    for (Contour& c : contours) {
        c.start = m.apply(c.start);
        for (auto& s : c.segments)
            for (Point& p : s) p = m.apply(p);
    }
}

double Gradient::Stop::middle() const
{
    // La courbe du biais, ajustée sur les rendus d'Affinity : t^k, ou son symétrique
    const double h = std::pow(0.5, 1 / (1 + 8 * std::abs(bias - 0.5)));
    return bias >= 0.5 ? h : 1 - h;
}

bool Run::sameStyle(const Run& o) const
{
    return postscript == o.postscript && family == o.family && weight == o.weight && italic == o.italic && size == o.size && tracking == o.tracking &&
           leading == o.leading && color == o.color && across == o.across && underline == o.underline && strikethrough == o.strikethrough &&
           capitals == o.capitals && features == o.features;
}

bool Budget::spend(size_t n)
{
    if (n > work) return false;
    work -= n;
    return true;
}

void Reader::warn(const char* text) { warn(tr(text)); }

std::vector<ObjId> Reader::list(ObjId id, Tag t)
{
    if (budget.spend(s.arraySize(id, t))) return s.list(id, t);
    warn("listes au-delà du travail permis pour un document (laissées de côté)");
    return {};
}

Document readDocument(Bytes b, const Limits& limits, const SourceDecoder& decode)
{
    Archive archive(b, limits);
    Budget budget;
    budget.pixels = limits.pixels;
    return ModelReader::readFrom(archive, budget, decode, {}, 0);
}

} // namespace img::affinity

#include "psdmap.h"
#include "psdpixels.h"
#include "psdplanes.h"
#include "vogk.h"

#include "../adjust.h"
#include "../artboard.h"
#include "../parallel.h"
#include "../smartobject.h"
#include "../translate.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <new>
#include <unordered_set>

namespace img::psd {

std::string layerNote(const std::string& layer, const std::string& message)
{
    return arg(translate("core", "Calque « %1 »"), layer) + " : " + message;
}

namespace {

constexpr int kMaxGroupDepth = 100;

// Réécrits d'après le calque à chaque enregistrement : inutile de les garder.
constexpr std::string_view kRegenerated[] = {"luni", "lyid", "lsct", "lsdk", "iOpa", "lspf", "lclr"};
// Ce qui accompagne un calque sans en être le contenu : un bloc hors de cette liste, sur un calque sans pixels, est un
// réglage que nous ne connaissons pas.
constexpr std::string_view kLayerInfo[] = {"luni", "lyid", "lnsr", "lsct", "lsdk", "lspf", "lclr", "iOpa", "clbl", "infx", "knko", "tsly", "lmgm",
                                           "vmgm", "brst", "shmd", "fxrp", "lfx2", "lfxs", "lmfx", "lrFX", "lyvr", "sn2P", "cust", "CgEd", "vmsk",
                                           "vsms", "vogk", "vowv", "vstk", "vscg", "frgb", "artb", "artd", "abdd", "FMsk", "PxSc", "PxSD", "cinf", "ffxi",
                                           "shpa", "anFX", "SoCo", "GdFl", "PtFl", "TySh", "tySh", "SoLd", "SoLE", "PlLd", "plLd", kMethodKey};

template <class List> bool holds(const List& list, std::string_view key) { return std::find(std::begin(list), std::end(list), key) != std::end(list); }

const Block* firstOf(const LayerRecord& r, std::initializer_list<const char*> keys)
{
    for (const char* k : keys)
        if (const Block* b = r.block(k)) return b;
    return nullptr;
}

std::optional<ColorMode> modeOf(Mode m)
{
    switch (m) {
    case Mode::Bitmap: return ColorMode::Bitmap;
    case Mode::Gray: return ColorMode::Grayscale;
    case Mode::Indexed: return ColorMode::Indexed;
    case Mode::Rgb: return ColorMode::Rgb;
    case Mode::Cmyk: return ColorMode::Cmyk;
    case Mode::Multichannel: return ColorMode::Multichannel;
    case Mode::Duotone: return ColorMode::Duotone;
    case Mode::Lab: return ColorMode::Lab;
    }
    return std::nullopt;
}

// Les calques gardent leur format : les autres modes n'ont qu'une image fusionnée.
bool layeredMode(const Header& h)
{
    return h.depth != 1 && (h.mode == Mode::Gray || h.mode == Mode::Rgb || h.mode == Mode::Cmyk || h.mode == Mode::Lab);
}

bool mergedNeeded(const File& f)
{
    return !layeredMode(f.header) || f.layers.empty() || f.header.channels > f.header.colorChannels() + (mergedHasAlpha(f) ? 1 : 0);
}

bool zipped(uint16_t compression) { return compression == static_cast<uint16_t>(Compression::Zip) || compression == static_cast<uint16_t>(Compression::ZipPrediction); }

} // namespace

// Mémoire des pixels, d'après les seuls en-têtes : un petit fichier peut annoncer des calques immenses (PhotoCraft,
// psd_budget). Les motifs ont leur propre plafond (parsePatterns).
uint64_t pixelMemory(const File& f)
{
    const Header& h = f.header;
    const uint64_t sample = static_cast<uint64_t>(h.depth + 7) / 8;
    uint64_t kept = 0, work = 0;
    const auto tiles = [](const Rect& r) {
        return static_cast<uint64_t>((r.w + kTile - 1) / kTile) * static_cast<uint64_t>((r.h + kTile - 1) / kTile) * kTile * kTile;
    };
    const auto colors = static_cast<uint64_t>(std::max(h.colorChannels(), 1));
    // Les pixels se décodent une rangée de tuiles à la fois ; seuls une image fusionnée en ZIP et les modes sans calque le
    // sont en entier.
    const auto band = [](int height) { return static_cast<uint64_t>(std::min(height, kTile)); };
    // Une tuile garde son image affichable (4 octets) et, hors du RVB 8 bits, ses valeurs exactes.
    const uint64_t exact = h.mode == Mode::Rgb && h.depth == 8 ? 0 : (colors + 1) * sample;
    if (layeredMode(h))
        for (const LayerRecord& r : f.layers) {
            if (!r.channels.empty()) {
                kept += tiles(r.rect) * (4 + exact);
                work = std::max(work, static_cast<uint64_t>(r.rect.w) * band(r.rect.h) * (colors + 1) * sample);
            }
            if (r.mask) {
                kept += tiles(r.mask->rect) * 4;
                if (r.mask->real) kept += tiles(r.mask->real->rect) * 4;
            }
        }
    if (mergedNeeded(f)) {
        const Rect canvas{0, 0, h.width, h.height};
        const uint64_t channels = static_cast<uint64_t>(h.channels);
        const uint64_t extra = channels > colors ? channels - colors : 0;
        kept += tiles(canvas) * (4 + exact + extra * 4);
        const bool whole = !layeredMode(h) || zipped(f.mergedCompression);
        work = std::max(work, h.rowBytes(h.width) * (whole ? static_cast<uint64_t>(h.height) : band(h.height)) * channels);
    }
    return kept + work;
}

namespace {

class Reading {
public:
    Reading(Import& in) : in_(in), h_(in.file.header) {}

    void layers();
    void merged(ReadMode mode = ReadMode::Document);
    void keepMerged();

private:
    Layer layer(const LayerRecord& r);
    Layer group(const LayerRecord& r);
    void common(Layer& l, const LayerRecord& r, const std::string& blend);
    bool pixels(Layer& l, const LayerRecord& r); // faux : couches illisibles ou absentes
    void pixelMask(Layer& l, const LayerRecord& r);
    void vectorMask(Layer& l, const LayerRecord& r);
    void freeze(Layer& l, SmartSource source = SmartSource::None);
    void mergedPixels(ReadMode mode);
    void extraChannels(PlaneReader& planes, int first);
    void flatPixels(PlaneReader& planes);
    void note(const Layer& l, const char* message) { in_.warn(layerNote(l.name, message)); }
    void noteNoise(const Layer& l, std::string_view key, View data)
    {
        if (key != "GdFl") return;
        if (const auto d = versionedPrefix(data); d && variableNoise(*d))
            note(l, translate("core", "dégradé de bruit montré du noir au blanc ; il est enregistré tel quel tant que le remplissage ne change pas").c_str());
    }

    Import& in_;
    const Header& h_;
    bool unreadable_ = false;
};

bool Reading::pixels(Layer& l, const LayerRecord& r)
{
    l.x = r.rect.x;
    l.y = r.rect.y;
    if (r.rect.empty()) return true;
    const int colors = h_.colorChannels();
    const auto count = static_cast<size_t>(colors) + 1;
    std::vector<std::unique_ptr<PlaneReader>> readers(count);
    std::vector<size_t> sequential, others; // en ZIP, une couche se lit d'un seul fil : les couches vont donc de front
    TileBuffer made;
    try {
        for (size_t c = 0; c < count; ++c) {
            const Channel* ch = r.channel(c + 1 == count ? -1 : static_cast<int>(c));
            if (!ch) continue;
            readers[c] = std::make_unique<PlaneReader>(ch->compression, ch->packed(), r.rect.w, r.rect.h, 1, h_.depth, h_.big, true);
            (readers[c]->sequential() ? sequential : others).push_back(c);
        }
        if (sequential.empty() && others.empty()) {
            unreadable_ = true;
            note(l, translate("core", "ses pixels manquent dans le fichier ; le calque est vide").c_str());
            return false;
        }
        std::vector<Bytes> planes(count);
        FlatTiles flat;
        for (int y = 0; y < r.rect.h; y += kTile) {
            const int rows = std::min(kTile, r.rect.h - y);
            const auto read = [&](size_t c) {
                planes[c].resize(readers[c]->rowBytes() * static_cast<size_t>(rows));
                readers[c]->rows(static_cast<size_t>(y), static_cast<size_t>(rows), planes[c].data());
            };
            for (const size_t c : others) read(c);
            std::atomic<bool> bad{false}, full{false}; // une exception ne sort pas d'un autre fil
            parallelFor(sequential.size(), [&](size_t k) {
                try {
                    read(sequential[k]);
                } catch (const PsdError&) {
                    bad = true;
                } catch (const std::bad_alloc&) {
                    full = true;
                }
            });
            if (full) throw std::bad_alloc();
            if (bad) throw PsdError(translate("core", "données compressées invalides"));
            const std::vector<View> views(planes.begin(), planes.end());
            fillTiles(made, in_.doc.color, r.rect.w, rows, views, false, y, &flat);
        }
    } catch (const PsdError&) {
        unreadable_ = true;
        note(l, translate("core", "une couche de ses pixels est illisible ; le calque est vide").c_str());
        return false;
    }
    l.pixels = std::move(made);
    // Ne signaler la récupération que si toutes les couches du calque sont lisibles.
    for (size_t c = 0; c < count; ++c)
        if (const size_t clipped = readers[c] ? readers[c]->clipped() : 0) {
            const int id = c + 1 == count ? -1 : static_cast<int>(c);
            const auto message = translate("core", "couche %1, nombre de rangées RLE ramenées à leur largeur prévue : %2");
            in_.warn(layerNote(l.name, arg(arg(message, std::to_string(id)), std::to_string(clipped))));
        }
    return true;
}

// Un plan de gris lu par bandes ; from : sa première rangée dans planes
void readMask(TileBuffer& out, PlaneReader& planes, size_t from, int width, int height, int depth, bool invert = false)
{
    Bytes band;
    for (int y = 0; y < height; y += kTile) {
        const int rows = std::min(kTile, height - y);
        band.resize(planes.rowBytes() * static_cast<size_t>(rows));
        planes.rows(from + static_cast<size_t>(y), static_cast<size_t>(rows), band.data());
        fillMask(out, width, rows, band, depth, invert, true, y);
    }
}

void Reading::pixelMask(Layer& l, const LayerRecord& r)
{
    if (!r.mask) return;
    const Channel* own = r.channel(-3);
    const bool real = r.mask->real && own;
    const Channel* ch = real ? own : r.channel(-2);
    if (!ch) return;
    const Rect rect = real ? r.mask->real->rect : r.mask->rect;
    const uint8_t flags = real ? r.mask->real->flags : r.mask->flags;
    LayerMask m(real ? r.mask->real->background : r.mask->background);
    m.x = rect.x;
    m.y = rect.y;
    m.enabled = !(flags & maskflag::Disabled);
    m.linked = !(flags & maskflag::NotLinked);
    if (r.mask->userDensity) m.density = *r.mask->userDensity / 255.f;
    if (r.mask->userFeather && std::isfinite(*r.mask->userFeather)) m.feather = std::clamp(static_cast<float>(*r.mask->userFeather), 0.f, 1000.f);
    if (!rect.empty()) {
        try {
            PlaneReader plane(ch->compression, ch->packed(), rect.w, rect.h, 1, h_.depth, h_.big);
            TileBuffer made = m.pixels; // un masque illisible reste vide
            readMask(made, plane, 0, rect.w, rect.h, h_.depth);
            m.pixels = std::move(made);
        } catch (const PsdError&) {
            unreadable_ = true;
            note(l, translate("core", "son masque de fusion est illisible").c_str());
        }
    }
    l.mask = std::move(m);
}

void Reading::vectorMask(Layer& l, const LayerRecord& r)
{
    const Block* b = firstOf(r, {"vsms", "vmsk"});
    if (!b) return;
    auto m = parseVectorMask(*b->data, h_.width, h_.height);
    if (!m) return;
    if (r.mask) {
        if (r.mask->vectorDensity) m->density = *r.mask->vectorDensity / 255.f;
        if (r.mask->vectorFeather && std::isfinite(*r.mask->vectorFeather)) m->feather = std::clamp(static_cast<float>(*r.mask->vectorFeather), 0.f, 1000.f);
    }
    l.vmask = std::move(m);
}

// Le verrou d’imbrication vaut 0x08 dans Photoshop et 0x10 dans d’anciens fichiers de PhotoCraft.
uint8_t locksFrom(uint32_t v)
{
    return static_cast<uint8_t>((v & 1 ? LockTransparency : 0) | (v & 2 ? LockPixels : 0) | (v & 4 ? LockPosition : 0) |
                                (v & 0x18 ? LockAutoNest : 0) | (v & 0x80000000u ? LockAll : 0));
}

uint32_t wordOf(const Block* b, uint32_t fallback = 0)
{
    if (!b || b->data->size() < 4) return fallback;
    Reader r(*b->data);
    return r.u32();
}

void Reading::common(Layer& l, const LayerRecord& r, const std::string& blend)
{
    l.visible = !(r.flags & layerflag::Hidden);
    l.opacity = r.opacity;
    if (const Block* b = r.block("iOpa"); b && !b->data->empty()) l.fillOpacity = b->data->front();
    l.clipped = r.clipping != 0;
    bool known = true;
    l.blend = blendFromKey(blend, &known);
    if (!known) note(l, translate("core", "mode de fusion inconnu, remplacé par Normal").c_str());
    if (l.blend == BlendMode::PassThrough && !l.group) l.blend = BlendMode::Normal;
    l.locks = locksFrom(wordOf(r.block("lspf")));
    if (r.flags & layerflag::TransparencyLocked) l.locks |= LockTransparency;
    // Étiquettes : l'ordre de Photoshop, puis le nôtre
    constexpr uint8_t kColors[] = {0, 1, 2, 3, 4, 6, 10, 11, 5, 7, 8, 9};
    if (const Block* b = r.block("lclr"); b && b->data->size() >= 2) {
        const int c = (*b->data)[0] << 8 | (*b->data)[1];
        l.color = c < 12 ? kColors[c] : 0;
    }
    // Options de fusion avancées : un octet par bloc
    const auto flag = [&](const char* key, bool& to) {
        if (const Block* b = r.block(key); b && !b->data->empty()) to = b->data->front() != 0;
    };
    if (const Block* b = r.block("knko"); b && !b->data->empty()) l.advanced.knockout = std::min<uint8_t>(b->data->front(), 2);
    flag("infx", l.advanced.blendInterior);
    flag("clbl", l.advanced.blendClipped);
    flag("tsly", l.advanced.transparencyShapes);
    flag("lmgm", l.advanced.maskHidesEffects);
    flag("vmgm", l.advanced.vmaskHidesEffects);
    if (const Block* b = r.block("brst")) {
        Reader q(*b->data);
        while (q.remaining() >= 4)
            if (const uint32_t c = q.u32(); c < 4) l.advanced.excluded |= static_cast<uint8_t>(1 << c);
    }
    for (size_t i = 0; i < l.advanced.blendIf.size() && (i + 1) * 8 <= r.ranges.size(); ++i)
        for (size_t k = 0; k < 2; ++k) {
            const uint8_t* p = r.ranges.data() + i * 8 + k * 4;
            BlendRange& b = l.advanced.blendIf[i][k];
            b.black[0] = std::min(p[0], p[1]), b.black[1] = std::max(p[0], p[1]);
            b.white[0] = std::min(p[2], p[3]), b.white[1] = std::max(p[2], p[3]);
        }
    if (const Block* fx = firstOf(r, {"lmfx", "lfx2", "lfxs"})) {
        if (auto s = parseEffects(*fx->data, in_.ctx); s && !s->items.empty()) l.style = std::make_shared<const LayerStyle>(std::move(*s));
    } else if (const Block* old = r.block("lrFX"); old && !l.group) {
        if (auto s = parseLegacyEffects(*old->data); s && !s->items.empty()) l.style = std::make_shared<const LayerStyle>(std::move(*s));
    }
    auto data = std::make_shared<LayerData>();
    data->id = wordOf(r.block("lyid"));
    for (const Block& b : r.blocks)
        if (!holds(kRegenerated, b.key)) data->blocks.push_back(b);
    data->ranges = r.ranges;
    data->rect = r.rect;
    l.psd = std::move(data);
    pixelMask(l, r);
}

void Reading::freeze(Layer& l, SmartSource source)
{
    auto d = std::make_shared<LayerData>(*l.psd);
    d->frozen = true;
    d->source = source;
    d->smart = l.smart;
    d->live = l.smart || l.text;
    d->revision = l.pixels.revision();
    d->x = l.x;
    d->y = l.y;
    l.psd = std::move(d);
}

Layer Reading::layer(const LayerRecord& r)
{
    Layer l;
    l.name = r.unicodeName();
    common(l, r, r.blend);
    // Le masque de pixels peut n'être que le rendu du masque vectoriel : il ne compte pas.
    const bool rendered = r.mask && (r.mask->flags & maskflag::FromVector) && !(r.mask->real && r.channel(-3));
    const Block* vector = firstOf(r, {"vsms", "vmsk"});
    const Block* fill = firstOf(r, {"SoCo", "GdFl", "PtFl"});
    const Block* adjustment = nullptr;
    for (const std::string_view k : kAdjustmentKeys)
        if (!adjustment) adjustment = r.block(k);

    if (adjustment) {
        const Block* cged = r.block("CgEd");
        if (auto a = parseAdjustment(adjustment->key, *adjustment->data, cged ? cged->data.get() : nullptr, in_.ctx)) {
            l.adjustment = std::make_shared<const Adjustment>(std::move(*a));
        } else {
            note(l, translate("core", "réglage illisible ou inconnu ; le calque est gardé tel quel, sans effet").c_str());
            freeze(l);
        }
        vectorMask(l, r);
        if (rendered && l.vmask) l.mask.reset();
        return l;
    }
    if (const Block* type = r.block("TySh")) {
        l.text = readText(in_, *type->data, l.name);
        pixels(l, r);
        if (!l.text) note(l, translate("core", "texte illisible ; gardé comme des pixels").c_str());
        else if (l.text->dynamic && !l.text->drawsBlock() && l.text->text.find_first_not_of(" \t\n\r") != std::string::npos)
            note(l, contentBounds(l).empty() ? translate("core", "disposition du texte dynamique conservée, mais pas composée ; le fichier n'a pas ses pixels, le texte est dessiné comme un texte ordinaire").c_str()
                                             : translate("core", "disposition du texte dynamique conservée, mais pas composée ; le texte montre les pixels du fichier jusqu'à sa modification").c_str());
        freeze(l);
        if (rendered) l.mask.reset();
        vectorMask(l, r);
        return l;
    }
    if (firstOf(r, {"SoLd", "SoLE", "PlLd"})) {
        pixels(l, r);
        SmartSource source = SmartSource::None;
        l.smart = readSmart(in_, r, l, source);
        freeze(l, source);
        if (rendered) l.mask.reset();
        vectorMask(l, r);
        return l;
    }
    const Block* content = r.block("vscg");
    const Block* stroke = r.block("vstk");
    const bool shape = (vector && (fill || stroke)) || content;
    if (shape) {
        std::optional<FillContent> f;
        if (content && content->data->size() > 4) {
            const std::string key(content->data->begin(), content->data->begin() + 4);
            f = parseFill(key, View(*content->data).subspan(4), in_.ctx);
            if (f) noteNoise(l, key, View(*content->data).subspan(4));
        }
        if (!f && fill && (f = parseFill(fill->key, *fill->data, in_.ctx))) noteNoise(l, fill->key, *fill->data);
        std::optional<StrokeInfo> s;
        if (stroke) s = parseStroke(*stroke->data, in_.ctx);
        vectorMask(l, r);
        if (rendered) l.mask.reset();
        if (s && !s->fillEnabled) {
            if (!f) f.emplace();
            l.fillOpacity = 0;
            l.noFill = true;
        }
        if (f && l.vmask) {
            l.shape = true;
            if (const auto* aligned = r.block("sn2P"); aligned && aligned->data->size() == 4)
                l.alignEdges = Reader(*aligned->data).u32() != 0;
            // Forme dynamique de Photoshop (vogk), gardée telle que lue avec le tracé du fichier
            if (const Block* origin = r.block("vogk"))
                if (auto live = liveFromVogk(*origin->data)) {
                    l.vmask->live = std::move(live);
                    l.vmask->liveStamp = l.vmask->path;
                }
            l.fill = std::make_shared<const FillContent>(std::move(*f));
            if (s) l.stroke = std::move(s->stroke);
            return l;
        }
        // Tracé ou remplissage illisible, conserver le rendu fourni.
        const auto path = std::move(l.vmask);
        l.vmask.reset();
        pixels(l, r);
        freeze(l);
        note(l, translate("core", "forme illisible, conservée sous forme de pixels").c_str());
        return l;
    }
    if (fill) {
        if (auto f = parseFill(fill->key, *fill->data, in_.ctx)) {
            // Un dégradé de bruit garde les pixels de Photoshop ; sans eux, un avertissement
            Layer shown;
            shown.name = l.name;
            const auto noise = fill->key == "GdFl" ? versionedPrefix(*fill->data) : std::nullopt;
            const bool kept = noise && variableNoise(*noise) && !r.rect.empty() && pixels(shown, r);
            l.fill = std::make_shared<const FillContent>(std::move(*f));
            if (!in_.doc.color.format.plainRgb8()) shown.pixels.setColor(std::make_shared<const DocumentColor>(in_.doc.color));
            if (kept) l.fillRendering = std::make_shared<const Layer::FillRendering>(Layer::FillRendering{l.fill, static_cast<Plane&>(shown)});
            else noteNoise(l, fill->key, *fill->data);
        } else {
            note(l, translate("core", "remplissage illisible ; gardé comme des pixels").c_str());
            pixels(l, r);
            freeze(l);
        }
        vectorMask(l, r);
        if (rendered && l.vmask) l.mask.reset();
        // Le fichier mesure la phase d'un motif sans le masque de fusion, le calque depuis son coin (PhotoCraft #19990)
        if (const auto phase = maskPhaseShift(l, in_.doc.bounds()); phase[0] != 0 || phase[1] != 0) {
            FillContent moved = *l.fill;
            moved.patternX -= phase[0], moved.patternY -= phase[1];
            l.fill = std::make_shared<const FillContent>(std::move(moved));
        }
        return l;
    }
    vectorMask(l, r);
    if (rendered && l.vmask) l.mask.reset();
    // Marqué comme un réglage, sans pixels, avec un seul bloc qui ne dit rien d'autre : un réglage plus récent que nous.
    constexpr uint8_t marked = layerflag::Bit4Useful | layerflag::PixelsIrrelevant;
    if ((r.flags & marked) == marked && r.rect.empty()) {
        const auto read = std::count_if(r.blocks.begin(), r.blocks.end(), [](const Block& b) { return !holds(kLayerInfo, b.key); });
        const auto aside = std::count_if(r.aside.begin(), r.aside.end(), [](const std::string& k) { return k.size() == 4 && !holds(kLayerInfo, k); });
        if (read + aside == 1) {
            note(l, (read ? translate("core", "réglage illisible ou inconnu ; le calque est gardé tel quel, sans effet")
                          : translate("core", "réglage inconnu ; le calque est gardé, mais sans effet")).c_str());
            freeze(l);
            return l;
        }
    }
    pixels(l, r);
    return l;
}

Layer Reading::group(const LayerRecord& r)
{
    Layer l;
    l.name = r.unicodeName();
    l.group = true;
    l.expanded = r.section() != 2;
    std::string blend = r.blend;
    if (const Block* b = firstOf(r, {"lsct", "lsdk"}); b && b->data->size() >= 12) blend.assign(b->data->begin() + 8, b->data->begin() + 12);
    common(l, r, blend);
    vectorMask(l, r);
    const bool rendered = r.mask && (r.mask->flags & maskflag::FromVector) && !(r.mask->real && r.channel(-3));
    if (rendered && l.vmask) l.mask.reset();
    if (const Block* b = firstOf(r, {"artb", "artd", "abdd"})) l.artboard = readArtboard(*b->data, in_.ctx);
    return l;
}

// Les séparateurs de groupe et les calques auxiliaires des cadres n’ont pas de ligne dans
// Imagine. Une ressource absente ou tronquée laisse la cible indiquée par 1024, sinon le sommet.
static int layerSelection(const File& file, const std::vector<int>& rows, std::vector<Layer>& layers)
{
    int active = static_cast<int>(layers.size()) - 1;
    if (const auto* state = file.resource(1024); state && state->data->size() == 2) {
        const auto index = Reader(*state->data).u16();
        if (index < rows.size() && rows[index] >= 0) active = rows[index];
    }
    const auto* selection = file.resource(1069);
    if (!selection || selection->data->size() < 2) return active;
    Reader r(*selection->data);
    const auto count = r.u16();
    if (r.remaining() != size_t(count) * 4) return active;
    if (count == 0) return -1;
    std::unordered_set<uint32_t> ids;
    for (int i = 0; i < count; ++i) ids.insert(r.u32());
    int last = -1;
    for (size_t i = 0; i < layers.size(); ++i) {
        auto& l = layers[i];
        if (!l.psd || !l.psd->id || !ids.erase(l.psd->id)) continue;
        l.selected = true;
        last = static_cast<int>(i);
    }
    if (last >= 0 && !layers[static_cast<size_t>(active)].selected) active = last;
    layers[static_cast<size_t>(active)].selected = false; // déjà sélectionné comme calque actif
    return active;
}

void Reading::layers()
{
    const std::vector<LayerRecord>& records = in_.file.layers;
    // Un séparateur que rien ne referme n'ouvre pas de groupe.
    std::vector<bool> closed(records.size(), false), skip(records.size(), false);
    std::vector<size_t> start(records.size(), records.size());
    std::vector<size_t> open;
    int deepest = 0;
    for (size_t i = 0; i < records.size(); ++i) {
        const int s = records[i].section();
        if (s == 3) {
            open.push_back(i);
            deepest = std::max(deepest, static_cast<int>(open.size()));
        } else if ((s == 1 || s == 2) && !open.empty()) {
            closed[open.back()] = true;
            start[i] = open.back();
            open.pop_back();
        }
    }
    if (deepest > kMaxGroupDepth) throw PsdError(translate("core", "groupes trop imbriqués"));

    // Ne jamais déduire un cadre du nom d'un groupe masqué. Les balises de PhotoCraft
    // identifient les deux groupes et le contour. Si une autre application a intercalé
    // un calque, garder la pile entière plutôt que de perdre cet ajout.
    struct FrameGroup {
        size_t clip;
        FrameInfo info;
    };
    std::unordered_map<size_t, FrameGroup> frames;
    for (size_t i = 0; i < records.size(); ++i) {
        const auto* tag = records[i].block("pcFr");
        if (!tag || start[i] >= i || i < 2) continue;
        auto info = readFrame(*tag->data);
        if (!info) continue;
        const size_t clip = i - (info->stroke ? 2 : 1);
        if (start[clip] != start[i] + 1 || !records[clip].block("pcFc")) continue;
        if (info->stroke && (records[i - 1].section() != 0 || !records[i - 1].block("pcFs"))) continue;
        // Les couleurs du marqueur pcFr sont unies. Le contour PSD décrit aussi les motifs et dégradés.
        if (info->stroke)
            if (const auto* b = records[i - 1].block("vstk"))
                if (auto parsed = parseStroke(*b->data, in_.ctx); parsed && parsed->stroke && parsed->stroke->paint)
                    info->stroke->paint = parsed->stroke->paint;
        skip[start[clip]] = skip[clip] = true;
        if (info->stroke) skip[i - 1] = true;
        frames.emplace(i, FrameGroup{clip, std::move(*info)});
    }

    std::vector<Layer> out;
    std::vector<int> rows(records.size(), -1);
    const Resource* links = in_.file.resource(1026);
    int depth = 0;
    for (size_t i = 0; i < records.size(); ++i) {
        if (skip[i]) continue;
        const LayerRecord& r = records[i];
        const int s = r.section();
        if (s == 3) {
            depth += closed[i];
            continue;
        }
        Layer l = s == 1 || s == 2 ? group(r) : layer(r);
        if (auto frame = frames.find(i); frame != frames.end()) {
            auto& [clip, info] = frame->second;
            Layer image = group(records[clip]);
            l.frame = true;
            l.expanded = false;
            l.mask = std::move(image.mask);
            l.vmask = std::move(image.vmask);
            if (!l.vmask) l.vmask.emplace();
            // Le tracé JSON évite la quantification des coordonnées du masque PSD.
            l.vmask->path = std::move(info.path);
            l.vmask->inverted = info.inverted;
            l.stroke = std::move(info.stroke);
        } else if (l.group && l.vmask && !l.artboard && start[i] < i && i - start[i] <= 2 && !l.vmask->path.empty()) {
            // Cadre natif, vide ou avec une image. Le rectangle frgb n'est que
            // l'encombrement : même après rotation, le tracé vsms fait foi.
            if (const auto* tag = r.block("frgb"); tag && readPhotoshopFrame(*tag->data)) {
                l.frame = true;
                l.expanded = false;
                if (const auto* b = r.block("vstk"))
                    if (auto parsed = parseStroke(*b->data, in_.ctx)) l.stroke = std::move(parsed->stroke);
                // Le bloc PhotoCraft des nouveaux cadres garde les coordonnées
                // précises. Une retouche externe du masque reste prioritaire.
                if (const auto* b = r.block("pcFr")) {
                    if (auto info = readFrame(*b->data); info && info->inverted == l.vmask->inverted) {
                        VectorMask exact = *l.vmask;
                        exact.path = std::move(info->path);
                        if (writeVectorMask(exact, h_.width, h_.height) == writeVectorMask(*l.vmask, h_.width, h_.height))
                            l.vmask->path = std::move(exact.path);
                    }
                }
            }
        }
        if (l.group && depth > 0) --depth;
        l.depth = depth;
        if (l.artboard && depth > 0) l.artboard.reset(); // toujours au premier niveau
        if (links && links->data->size() >= i * 2 + 2) l.link = static_cast<uint32_t>((*links->data)[i * 2] << 8 | (*links->data)[i * 2 + 1]);
        rows[i] = static_cast<int>(out.size());
        out.push_back(std::move(l));
    }
    // L'arrière-plan : le calque du bas, sans couche de transparence.
    if (!out.empty() && !records.empty()) {
        const LayerRecord& r = records.front();
        Layer& l = out.front();
        const bool opaque = !r.channels.empty() && std::all_of(r.channels.begin(), r.channels.end(), [](const Channel& c) { return c.id >= 0; });
        const bool plain = !l.group && l.hasPixels() && !l.text && !l.smart && !l.clipped && !l.mask && !l.vmask && !l.style;
        if (opaque && plain && l.depth == 0 && rows.front() == 0 && r.rect == Rect{0, 0, h_.width, h_.height} && !l.pixels.tiles().empty()) {
            l.background = true;
            l.blend = BlendMode::Normal;
            l.opacity = l.fillOpacity = 255;
            l.locks = 0;
        } else if (opaque && plain) {
            l.locks |= LockTransparency | LockPosition;
        }
    }
    if (out.empty()) return;
    const int active = layerSelection(in_.file, rows, out);
    in_.doc.restore(std::move(out), active);
    in_.doc.refreshGroupLocks();
    readLayerExtras(in_);
}

// Image d'un document sans calque : 1 bit, couleurs indexées, bichromie, multicouche
void Reading::flatPixels(PlaneReader& all)
{
    Document& doc = in_.doc;
    const size_t n = static_cast<size_t>(h_.width) * static_cast<size_t>(h_.height);
    std::vector<Bytes> planes;
    if (h_.mode == Mode::Multichannel) { // l'image est dans ses couches : un arrière-plan vide
        Layer l;
        l.name = translate("core", "Arrière-plan");
        l.background = true;
        std::vector<Layer> one;
        one.push_back(std::move(l));
        return doc.restore(std::move(one), 0);
    }
    Bytes first(all.rowBytes() * static_cast<size_t>(h_.height));
    all.rows(0, static_cast<size_t>(h_.height), first.data());
    if (h_.mode == Mode::Indexed) {
        const ColorTable& t = *doc.color.table;
        planes.assign(4, Bytes(n));
        for (size_t i = 0; i < n; ++i) {
            const uint8_t v = first[i];
            for (size_t c = 0; c < 3; ++c) planes[c][i] = v < t.colors.size() ? t.colors[v][c] : 0;
            planes[3][i] = v == t.transparent ? 0 : 255;
        }
    } else {
        planes.emplace_back(n);
        TileBuffer gray;
        fillMask(gray, h_.width, h_.height, first, h_.depth);
        planes[0] = takeMask(gray, {0, 0, h_.width, h_.height}, 8);
    }
    Layer l;
    l.name = translate("core", "Arrière-plan");
    const std::vector<View> views(planes.begin(), planes.end());
    fillTiles(l.pixels, doc.color, h_.width, h_.height, views);
    l.background = !(h_.mode == Mode::Indexed && doc.color.table->transparent >= 0);
    if (h_.mode == Mode::Indexed) doc.color.indices = std::make_shared<const Mask>(Mask::fromBytes(h_.width, h_.height, first.data(), h_.width));
    std::vector<Layer> one;
    one.push_back(std::move(l));
    doc.restore(std::move(one), 0);
}

void Reading::extraChannels(PlaneReader& all, int first)
{
    const File& f = in_.file;
    std::vector<std::string> names = channelNames(f);
    const bool transparency = first > h_.colorChannels();
    size_t skip = transparency && static_cast<int>(names.size()) == h_.channels - h_.colorChannels() ? 1 : 0;
    if (h_.mode == Mode::Multichannel) skip = 0;
    const Resource* quick = f.resource(1022);
    const int quickAt = quick && quick->data->size() >= 2 ? (*quick->data)[0] << 8 | (*quick->data)[1] : -1;
    // Options de chaque couche : 13 octets (espace, couleur, opacité, sorte) ; l'ancienne forme n'a pas de version
    const Resource* info = f.resource(1077);
    const size_t head = info ? 4 : 0, size = info ? 13 : 14;
    if (!info) info = f.resource(1007);
    const Resource *inks = f.resource(1067), *ids = f.resource(1053);
    const auto alternateInk = [&](int c) -> std::optional<Rgb> {
        const size_t at = (static_cast<size_t>(c - first) + (transparency ? 1 : 0)) * 4;
        if (!inks || !ids || inks->data->size() < 4 || ids->data->size() < at + 4) return std::nullopt;
        Reader id(View(*ids->data).subspan(at)), r(*inks->data);
        const uint32_t wanted = id.u32();
        r.u16();
        const size_t count = std::min<size_t>(r.u16(), (inks->data->size() - 4) / 14);
        for (size_t i = 0; i < count; ++i) {
            const uint32_t which = r.u32();
            const int space = r.u16();
            std::array<uint16_t, 4> v;
            for (uint16_t& x : v) x = r.u16();
            if (which == wanted)
                if (const auto rgb = legacyColor(space, v, in_.ctx.cmyk.get())) return rgb;
        }
        return std::nullopt;
    };
    for (int c = first; c < h_.channels; ++c) {
        const size_t k = static_cast<size_t>(c - first) + skip;
        AlphaChannel ch;
        ch.name = k < names.size() && !names[k].empty() ? names[k] : arg(translate("core", "Alpha %1"), std::to_string(c - first + 1));
        ch.spot = h_.mode == Mode::Multichannel;
        if (ch.spot) ch.color = {0, 0, 0}, ch.opacity = 0;
        if (info && info->data->size() >= head + (k + 1) * size) {
            Reader r(View(*info->data).subspan(head + k * size));
            const int space = r.u16();
            std::array<uint16_t, 4> v;
            for (uint16_t& x : v) x = r.u16();
            const int opacity = r.u16(), kind = r.u8();
            const auto rgb = legacyColor(space, v, in_.ctx.cmyk.get());
            ch.color = rgb ? *rgb : Rgb{v[0] / 65535.f, v[1] / 65535.f, v[2] / 65535.f};
            for (float& x : ch.color) x = std::clamp(x, 0.f, 1.f);
            ch.opacity = static_cast<float>(std::min(opacity, 100)) / 100;
            ch.spot = kind == 2;
            ch.selectedAreas = kind == 0;
            // Un espace de couleur que Photoshop ne documente pas : la vraie encre est dans la ressource 1067
            if (!rgb && ch.spot)
                if (const auto ink = alternateInk(c)) ch.color = *ink;
        }
        ch.visible = ch.spot; // une encre s'imprime
        ch.quickMask = c == quickAt;
        // Une encre est rangée à l'envers : zéro là où elle couvre tout.
        readMask(ch.plane.pixels, all, static_cast<size_t>(c) * static_cast<size_t>(h_.height), h_.width, h_.height, h_.depth, ch.spot);
        in_.doc.channels.push_back(std::move(ch));
    }
}

void Reading::merged(ReadMode mode)
{
    if (!mergedNeeded(in_.file)) return;
    const size_t channels = in_.doc.channels.size();
    try {
        mergedPixels(mode);
    } catch (const PsdError&) {
        if (!in_.doc.layerCount()) throw;
        in_.doc.channels.resize(channels);
        unreadable_ = true;
        in_.warn(translate("core", "L'image fusionnée est illisible : les couches alpha n'ont pas pu être lues."));
    }
}

void Reading::mergedPixels(ReadMode mode)
{
    const File& f = in_.file;
    const bool layered = layeredMode(h_);
    const bool haveLayers = in_.doc.layerCount() > 0;
    // Les plans se suivent dans une même suite ZIP : elle se décode d'un bloc. Autrement, chaque bande se lit à sa place.
    Bytes unzipped;
    if (zipped(f.mergedCompression)) {
        Bytes hold;
        const Extent packed = f.mergedPacked();
        unzipped = decodePlanes(f.mergedCompression, packed.bytes(0, packed.size(), hold), h_.width, h_.height, h_.channels, h_.depth, h_.big);
    }
    PlaneReader all(unzipped.empty() ? f.mergedCompression : static_cast<uint16_t>(Compression::Raw), unzipped.empty() ? f.mergedPacked() : Extent(View(unzipped)),
                    h_.width, h_.height, h_.channels, h_.depth, h_.big);
    const int colors = h_.colorChannels();
    const int first = colors + (layered && mergedHasAlpha(f) ? 1 : 0);
    if (mode == ReadMode::Document || h_.mode == Mode::Multichannel) extraChannels(all, std::min(first, h_.channels));
    if (haveLayers) return;
    if (!layered) return flatPixels(all);
    const bool alpha = first > colors;
    Layer l;
    l.name = translate("core", "Arrière-plan");
    std::vector<Bytes> planes(static_cast<size_t>(first));
    FlatTiles flat;
    for (int y = 0; y < h_.height; y += kTile) {
        const int rows = std::min(kTile, h_.height - y);
        for (int c = 0; c < std::min(first, h_.channels); ++c) {
            Bytes& p = planes[static_cast<size_t>(c)];
            p.resize(all.rowBytes() * static_cast<size_t>(rows));
            all.rows(static_cast<size_t>(c) * static_cast<size_t>(h_.height) + static_cast<size_t>(y), static_cast<size_t>(rows), p.data());
        }
        const std::vector<View> views(planes.begin(), planes.end());
        fillTiles(l.pixels, in_.doc.color, h_.width, rows, views, alpha, y, &flat);
    }
    l.background = !alpha;
    if (alpha) l.name = translate("core", "Calque 0");
    std::vector<Layer> one;
    one.push_back(std::move(l));
    in_.doc.restore(std::move(one), 0);
}

void Reading::keepMerged()
{
    const File& f = in_.file;
    Document& d = in_.doc;
    // Une image de remplacement blanche ou sans déclaration de compatibilité n'est pas une référence.
    const Resource* version = f.resource(1057);
    if (!in_.options.keepMerged || in_.options.depth || unreadable_ || !layeredMode(h_) || f.layers.empty() || !f.layerError.empty() ||
        !version || version->data->size() < 5 || Reader(*version->data).u32() != 1 || (*version->data)[4] != 1 ||
        f.mergedCompression > static_cast<uint16_t>(Compression::ZipPrediction) || !f.mergedPacked().size() ||
        f.mergedPacked().size() > std::min<uint64_t>(in_.budget, 256ULL << 20))
        return;
    try {
        auto source = std::make_shared<MergedSource>();
        source->header = h_;
        source->compression = f.mergedCompression;
        source->alpha = mergedHasAlpha(f);
        source->data = f.mergedPacked().copy();
        if (in_.options.unchanged && !in_.options.unchanged()) return;
        source->color = d.color;
        source->light = d.light;
        source->layers = d.layers();
        source->channels = d.channels;
        auto data = std::make_shared<DocumentData>(*d.psd);
        data->merged = std::move(source);
        d.psd = std::move(data);
    } catch (const PsdError&) {
        // Le fichier ne répond plus : même chose.
    } catch (const std::bad_alloc&) {
        // Cette copie est facultative : le document est déjà ouvert et pourra être recomposé.
    }
}

// Mode, profondeur, profil, palette et encres
void readColor(Import& in)
{
    const Header& h = in.file.header;
    DocumentColor& color = in.doc.color;
    const auto mode = modeOf(h.mode);
    if (!mode) throw PsdError(translate("core", "mode de couleur inconnu"));
    const bool layered = layeredMode(h);
    color.format.mode = *mode;
    color.format.sample = !layered && *mode != ColorMode::Multichannel ? SampleType::U8 : h.depth == 32 ? SampleType::F32 : h.depth == 16 ? SampleType::U16 : SampleType::U8;
    if (h.depth == 1 && *mode != ColorMode::Bitmap) color.format.mode = ColorMode::Grayscale;
    if (const Resource* icc = in.file.resource(1039)) {
        if (auto p = IccProfile::parse(*icc->data)) color.setProfile(std::move(p));
        else in.warn(translate("core", "Le profil ICC du fichier est illisible."));
    }
    if (*mode == ColorMode::Indexed) {
        const Bytes& m = in.file.colorModeData;
        if (m.size() < 768) throw PsdError(translate("core", "palette absente"));
        const auto word = [&](uint16_t id) {
            const Resource* r = in.file.resource(id);
            return r && r->data->size() >= 2 ? (*r->data)[0] << 8 | (*r->data)[1] : -1;
        };
        const int given = word(1046), count = given < 0 ? 256 : std::clamp(given, 1, 256);
        auto t = std::make_shared<ColorTable>();
        for (size_t i = 0; i < static_cast<size_t>(count); ++i) t->colors.push_back({m[i], m[256 + i], m[512 + i]});
        if (const int i = word(1047); i >= 0 && i < count) t->transparent = i;
        color.table = std::move(t);
    } else if (*mode == ColorMode::Duotone) {
        bool unknown = false;
        color.duotone = readDuotone(in.file, in.doc.color.cmyk.get(), unknown);
        if (unknown) in.warn(translate("core", "Les encres de la bichromie sont illisibles : l'image s'affiche en niveaux de gris."));
    }
    if (!layered && !in.file.layers.empty())
        in.warn(translate("core", "Ce mode de couleur n'a pas de calques : seule l'image fusionnée est ouverte."));
}

} // namespace

// Blocs dans l'autre ordre d'octets, venus d'un TIFF en ordre Intel : écartés à la lecture, donc absents du prochain enregistrement
static void noteAside(Import& in)
{
    const auto keys = [](const std::vector<std::string>& aside) {
        constexpr size_t most = 8;
        std::vector<std::string> shown;
        for (std::string k : aside) {
            for (char& c : k)
                if (c < ' ' || c > '~') c = '?';
            while (k.ends_with(' ')) k.pop_back();
            if (std::ranges::find(shown, k) != shown.end()) continue;
            shown.push_back(shown.size() < most ? k : "…");
            if (shown.size() > most) break;
        }
        std::string out;
        for (const std::string& k : shown) out += (out.empty() ? "" : ", ") + k;
        return out;
    };
    for (const LayerRecord& r : in.file.layers)
        if (!r.aside.empty())
            in.warn(layerNote(r.unicodeName(), arg(translate("core", "des données en ordre Intel n'ont pas pu être lues et ne seront pas enregistrées (%1)"), keys(r.aside))));
    if (!in.file.aside.empty())
        in.warn(arg(translate("core", "Des données du document en ordre Intel n'ont pas pu être lues et ne seront pas enregistrées (%1)."), keys(in.file.aside)));
}

uint64_t pixelsNeeded(View data) { return pixelMemory(parseFile(data)); }

bool mergedHasAlpha(const File& f)
{
    const int colors = f.header.colorChannels();
    if (f.header.mode == Mode::Multichannel || f.header.channels <= colors) return false;
    const bool marked = std::any_of(f.blocks.begin(), f.blocks.end(),
                                    [](const Block& b) { return b.key == "Mtrn" || b.key == "MTrn" || b.key == "Mt16" || b.key == "Mt32"; });
    const std::vector<std::string> names = channelNames(f);
    const bool all = static_cast<int>(names.size()) == f.header.channels - colors;
    const bool named = !names.empty() && names.front() == "Transparency";
    if (f.hasLayers) return f.mergedAlpha || marked || (f.header.depth > 8 && all && named);
    // Sans calque : une image RVBA ordinaire ne nomme pas ses couches.
    return marked || !all || named;
}

std::string keptAdjustment(const Layer& l)
{
    if (l.group || l.text || l.smart || l.fill || l.adjustment || !originalPixels(l) || !l.pixels.tiles().empty()) return {};
    constexpr std::string_view kContent[] = {"TySh", "tySh", "SoLd", "SoLE", "PlLd", "plLd", "SoCo", "GdFl", "PtFl", "vscg"};
    std::string key;
    for (const Block& b : l.psd->blocks) {
        if (holds(kContent, b.key)) return {};
        if (key.empty() && !holds(kLayerInfo, b.key)) key = b.key;
    }
    return key;
}

} // namespace img::psd

namespace img {

bool isPsd(std::span<const uint8_t> data) { return psd::isPsd(data); }

bool psdPreviewFits(std::span<const uint8_t> header, uint64_t fileSize)
{
    // Limites de PhotoCraft (home_recent_ui), avant toute allocation de pixels.
    constexpr uint64_t budget = 64ULL << 20;
    if (fileSize > budget || fileSize < 26) return false;
    try {
        psd::Reader reader(header);
        const psd::Header h = psd::parseHeader(reader);
        if (h.width > 2048 || h.height > 2048 || h.channels < h.colorChannels()) return false;
        if (h.depth == 1 && h.mode != psd::Mode::Bitmap) return false;
        const uint64_t pixels = static_cast<uint64_t>(h.width) * h.height;
        return pixels * h.channels * ((h.depth + 7) / 8) <= budget;
    } catch (const psd::PsdError&) {
        return false;
    }
}

std::optional<Document> readPsdPreview(std::span<const uint8_t> data)
{
    using namespace psd;
    if (!psdPreviewFits(data, data.size())) return std::nullopt;
    try {
        const File file = parseFile(data, ReadMode::MergedOnly);
        // Sans compatibilité maximale, la dernière section peut n'être qu'un fond blanc.
        const Resource* version = file.resource(1057);
        if (version && version->data->size() >= 5 && Reader(*version->data).u32() == 1 && !(*version->data)[4]) return std::nullopt;
        if (file.merged.empty()) return std::nullopt;
        Document doc(file.header.width, file.header.height);
        const PsdReadOptions options;
        std::vector<std::string> notes;
        Import in{file, doc, {}, options, notes, 0, {}, false, {}};
        readColor(in);
        Reading(in).merged(ReadMode::MergedOnly);
        return doc;
    } catch (const PsdError&) {
        return std::nullopt;
    } catch (const std::bad_alloc&) {
        return std::nullopt;
    } catch (const std::length_error&) {
        return std::nullopt;
    }
}

std::string psdXmp(const Document& doc) { return doc.psd ? doc.psd->xmp : std::string(); }

std::span<const uint8_t> psdExif(const Document& doc)
{
    if (!doc.psd) return {};
    for (const auto& r : doc.psd->resources)
        if (r.id == 1058 && r.data) return *r.data;
    return {};
}

GpsRows psdGps(const Document& doc) { return doc.psd ? readGps(psdExif(doc), doc.psd->xmp) : GpsRows{}; }

CameraRows psdCamera(const Document& doc) { return doc.psd ? readCamera(psdExif(doc), doc.psd->xmp) : CameraRows{}; }

template <class Data> static bool readDocument(const Data& data, Document& doc, std::string& error, std::vector<std::string>* warnings, const PsdReadOptions& options)
{
    using namespace psd;
    std::vector<std::string> notes;
    try {
        const File file = parseFile(data);
        const uint64_t need = pixelMemory(file);
        if (need > options.pixelBudget) throw PsdError(translate("core", "les pixels du fichier demandent trop de mémoire"));
        Document d(file.header.width, file.header.height);
        Import in{file, d, {}, options, notes, options.pixelBudget - need, {}, false, {}};
        readColor(in);
        in.ctx.width = file.header.width;
        in.ctx.height = file.header.height;
        in.ctx.mode = d.color.format.mode;
        in.ctx.cmyk = d.color.cmyk;
        in.ctx.profile = d.color.profile;
        in.ctx.warnings = &notes;
        readDocumentExtras(in);
        noteAside(in);
        Reading reading(in);
        if (!file.layerError.empty())
            notes.push_back(translate("core", "Les calques du fichier sont illisibles : seule l'image fusionnée est ouverte."));
        if (layeredMode(file.header)) reading.layers();
        reading.merged();
        if (d.layerCount() == 0) throw PsdError(translate("core", "le fichier n'a ni calque ni image lisible"));
        readTimeline(in);
        reading.keepMerged();
        // Un fichier sans calque n'a que son image fusionnée, quoi qu'en dise sa déclaration ; un PSB suit la préférence (PhotoCraft #28449)
        if (const Resource* version = file.resource(1057); !file.header.big && version && version->data->size() >= 5)
            d.psdMerged = (*version->data)[4] != 0 || file.layers.empty();
        doc = std::move(d);
        if (warnings) {
            for (std::string& s : notes)
                if (std::find(warnings->begin(), warnings->end(), s) == warnings->end()) warnings->push_back(std::move(s));
        }
        return true;
    } catch (const PsdError& e) {
        error = arg(translate("core", "Fichier PSD illisible : %1."), translate("core", e.what()));
    } catch (const std::bad_alloc&) {
        error = translate("core", "Pas assez de mémoire pour ouvrir ce fichier PSD.");
    } catch (const std::length_error&) {
        error = translate("core", "Pas assez de mémoire pour ouvrir ce fichier PSD.");
    }
    return false;
}

bool readPsd(std::span<const uint8_t> data, Document& doc, std::string& error, std::vector<std::string>* warnings, const PsdReadOptions& options)
{
    return readDocument(data, doc, error, warnings, options);
}

bool readPsdFile(const PsdSource& source, Document& doc, std::string& error, std::vector<std::string>* warnings, const PsdReadOptions& options)
{
    return readDocument(source, doc, error, warnings, options);
}

} // namespace img

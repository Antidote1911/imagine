// Objets dynamiques : SoLd, SoLE et PlLd (le placement), lnk2 et les siens (les contenus), FEid (les pixels d'avant les
// filtres et le masque filtrant), d'après PhotoCraft (crates/io : smart_map, linked, psd_export_smart). Le placement et le
// contenu d'origine sont réécrits tels quels tant que l'objet n'a pas changé.
#include "psdmap.h"
#include "psdpixels.h"

#include "../geometry.h"
#include "../translate.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <set>

namespace img::psd {

bool originalPixels(const Layer& l)
{
    if (l.psd && l.psd->live && !l.smart && !l.text) return false;
    return l.psd && l.psd->frozen && l.pixels.revision() == l.psd->revision && l.x == l.psd->x && l.y == l.psd->y;
}

SmartSource cachedSmartSource(const Layer& l)
{
    return !l.smart && originalPixels(l) ? l.psd->source : SmartSource::None;
}

namespace {

constexpr int kMaxNesting = 8;
constexpr size_t kMaxPatches = 64; // carreaux d'une déformation, par côté (PhotoCraft #6913) ; Photoshop en propose 50
constexpr uint32_t kMaxSlots = 64;
constexpr std::string_view kLinkKeys[] = {"lnk2", "lnk3", "lnkD", "lnkE"};
constexpr std::string_view kEffectKeys[] = {"FEid", "FXid"};
constexpr std::string_view kWarps[] = {"warpNone", "warpCustom", "warpArc", "warpArcLower", "warpArcUpper", "warpArch", "warpBulge", "warpShellLower", "warpShellUpper",
                                       "warpFlag", "warpWave", "warpFish", "warpRise", "warpFisheye", "warpInflate", "warpSqueeze", "warpTwist", "warpCylinder"};

template <class List> bool holds(const List& list, std::string_view key) { return std::find(std::begin(list), std::end(list), key) != std::end(list); }

// ---------------------------------------------------------------- contenus incorporés

// Un enregistrement de lnk2 : ses octets complets (longueur et remplissage compris) ; uuid vide s'il est illisible
struct LinkedRecord {
    std::string uuid, name;
    View raw, data;
    SmartSource source = SmartSource::None;
    bool legacyCopy = false;
};

std::vector<LinkedRecord> linkedRecords(View block)
{
    std::vector<LinkedRecord> out;
    Reader r(block);
    while (!r.atEnd()) {
        LinkedRecord rec;
        const View rest = r.rest();
        try {
            const View item = r.bytes(r.u64());
            r.skip(std::min<size_t>((4 - item.size() % 4) % 4, r.remaining()));
            rec.raw = rest.first(rest.size() - r.remaining());
            Reader q(item);
            try {
                const std::string kind = q.tag();
                const uint32_t version = q.u32();
                const View id = q.bytes(q.u8());
                const std::string uuid(id.begin(), id.end());
                rec.name = readUnicode(q);
                const auto type = q.tag(), creator = q.tag();
                const uint64_t size = q.u64();
                const auto open = q.u8();
                if (open) readVersioned(q);
                if (kind == "liFD") {
                    rec.data = q.bytes(size);
                    rec.source = SmartSource::Embedded;
                } else if (kind == "liFE" || kind == "liFA") {
                    rec.source = SmartSource::Linked;
                    // Une bibliothèque est identifiée par la référence de son élément dans le
                    // descripteur externe, jamais par le nom du fichier ni par le seul type liFE.
                    if (kind == "liFE") {
                        try {
                            View copy;
                            const auto desc = readVersionedWithData(q, "imagineLinkedContents", copy);
                            const auto ref = desc.text("elementReference");
                            if (ref && !ref->empty()) rec.source = SmartSource::Library;
                            else if (version == 2) {
                                rec.data = q.bytes(q.u64());
                                // Ne mettre à niveau que les anciens liens d'Imagine, sans option externe.
                                rec.legacyCopy = !open && !size && q.atEnd() && isPsd(rec.data) && creator == "8BIM" &&
                                    (type == "8BPB" || type == "8BPS") && desc.classId == "ExternalFileLink" &&
                                    desc.items.size() == 5 && desc.number("descVersion") == 2 && desc.text("Nm  ") == rec.name &&
                                    desc.text("relPath") == rec.name && desc.text("fullPath") == "" && desc.text("originalPath") == "";
                            } else if (isPsd(copy)) rec.data = copy;
                        } catch (const PsdError&) { // lien ancien ou incomplet, garder le bloc d'origine
                        }
                    }
                }
                rec.uuid = uuid;
            } catch (const PsdError&) { // gardé sans être compris
            }
        } catch (const PsdError&) {
            rec.raw = rest; // fin abîmée : gardée telle quelle
            r.seek(block.size());
        }
        out.push_back(std::move(rec));
    }
    return out;
}

Bytes linkedRecord(const std::string& uuid, const std::string& name, View data, bool linked)
{
    Writer w;
    const size_t start = w.begin(true);
    w.tag(linked ? "liFE" : "liFD");
    w.u32(7);
    w.u8(static_cast<uint8_t>(uuid.size()));
    w.tag(uuid);
    writeUnicode(w, name, true);
    w.tag(data.size() > 5 && data[5] == 2 ? "8BPB" : "8BPS");
    w.tag("8BIM");
    w.u64(linked ? 0 : data.size());
    w.u8(0);
    if (linked) {
        // Photoshop refuse de réenregistrer l'ancien lien v2 avec sa copie à la fin.
        // Le lien v7 conserve la copie dans le descripteur, sans publier de chemin absolu.
        writeVersionedWithData(w, Descriptor("ExternalFileLink")
                             .with("descVersion", Value::integer(2))
                             .with("Nm  ", Value::str(name))
                             .with("fullPath", Value::str(""))
                             .with("originalPath", Value::str(""))
                             .with("relPath", Value::str(name)), "imagineLinkedContents", data);
        w.u32(0); // date de la source inconnue
        w.u32(0);
        w.f64(0);
        w.u64(data.size());
    } else w.bytes(data);
    w.u32(0); // document enfant
    w.f64(0); // date
    w.u8(0);  // verrou
    w.end(start, true);
    w.pad(4);
    return std::move(w.out);
}

// Identifiant en forme d'UUID tiré des octets : le même contenu donne le même fichier
std::string uuidFrom(uint64_t salt, View data)
{
    std::array<uint64_t, 2> h{0xcbf29ce484222325u ^ salt, 0x9e3779b97f4a7c15u + salt};
    for (const uint8_t b : data) {
        h[0] = (h[0] ^ b) * 0x100000001b3u;
        h[1] = (h[1] + b) * 0xff51afd7ed558ccdu;
        h[1] ^= h[1] >> 29;
    }
    static constexpr char digits[] = "0123456789abcdef";
    std::string s;
    for (int i = 0; i < 32; ++i) {
        if (i == 8 || i == 12 || i == 16 || i == 20) s += '-';
        s += digits[h[static_cast<size_t>(i / 16)] >> (4 * (i % 16)) & 15];
    }
    return s;
}

// ---------------------------------------------------------------- FEid

struct Plane8 {
    uint16_t compression = 0;
    View data;
    Bytes own;
};

struct EffectItem {
    std::string id;
    Rect rect;
    uint32_t depth = 8;
    std::vector<std::optional<Plane8>> slots;
    std::optional<std::pair<Rect, Plane8>> mask;
    View raw; // sa section entière, sans la longueur
};

Rect readRect(Reader& r)
{
    const int64_t top = r.i32(), left = r.i32(), bottom = r.i32(), right = r.i32();
    if (bottom < top || right < left || bottom - top > kMaxSide || right - left > kMaxSide) throw PsdError(translate("core", "rectangle impossible"));
    return {static_cast<int>(left), static_cast<int>(top), static_cast<int>(right - left), static_cast<int>(bottom - top)};
}

void writeRect(Writer& w, const Rect& r)
{
    for (const int v : {r.y, r.x, r.bottom(), r.right()}) w.i32(v);
}

Plane8 readPlane(Reader& r)
{
    Reader q(r.bytes(r.u64()));
    Plane8 p;
    p.compression = q.u16();
    p.data = q.rest();
    return p;
}

void writePlane(Writer& w, const Plane8& p)
{
    w.u64(p.data.size() + 2);
    w.u16(p.compression);
    w.bytes(p.data);
}

// Illisible : PsdError
std::vector<EffectItem> effectItems(View block)
{
    std::vector<EffectItem> out;
    Reader r(block);
    if (const uint32_t version = r.u32(); version < 1 || version > 3) throw PsdError(translate("core", "version inconnue"));
    while (r.remaining() >= 8) {
        const View section = r.bytes(r.u64());
        r.skip(std::min<size_t>((4 - section.size() % 4) % 4, r.remaining()));
        Reader s(section);
        while (!s.atEnd()) {
            const View from = s.rest();
            EffectItem e;
            const View id = s.bytes(s.u8());
            e.id.assign(id.begin(), id.end());
            s.skip(4);
            Reader q(s.bytes(s.u64()));
            e.rect = readRect(q);
            e.depth = q.u32();
            const uint32_t channels = q.u32();
            if (channels > kMaxSlots) throw PsdError(translate("core", "trop de couches"));
            for (uint32_t i = 0; i < channels + 2; ++i) {
                e.slots.emplace_back();
                if (q.u32()) e.slots.back() = readPlane(q);
            }
            if (!s.atEnd() && s.u8()) {
                const Rect m = readRect(s);
                e.mask = std::pair(m, readPlane(s));
            }
            e.raw = from.first(from.size() - s.remaining());
            out.push_back(std::move(e));
        }
    }
    return out;
}

Bytes effectSection(const EffectItem& e)
{
    Writer w;
    w.u8(static_cast<uint8_t>(std::min<size_t>(e.id.size(), 255)));
    w.tag(std::string_view(e.id).substr(0, 255));
    w.u32(1);
    const size_t start = w.begin(true);
    writeRect(w, e.rect);
    w.u32(e.depth);
    w.u32(static_cast<uint32_t>(e.slots.size()) - 2);
    for (const auto& s : e.slots) {
        w.u32(s ? 1 : 0);
        if (s) writePlane(w, *s);
    }
    w.end(start, true);
    w.u8(e.mask ? 1 : 0);
    if (e.mask) {
        writeRect(w, e.mask->first);
        writePlane(w, e.mask->second);
    }
    return std::move(w.out);
}

Plane8 encodePlane(View raw, Rect r, int depth)
{
    const Compression c = depth == 32 ? Compression::ZipPrediction : Compression::Rle;
    Plane8 p;
    p.compression = static_cast<uint16_t>(c);
    p.own = encodePlanes(c, raw, r.w, r.h, 1, depth, true);
    p.data = p.own;
    return p;
}

// Couleurs puis alpha, dans la forme du fichier, sur le rectangle e.rect ; vide si illisible
std::vector<Bytes> unfiltered(const EffectItem& e, const DocumentColor& color)
{
    const int colors = color.format.colors(), depth = sampleDepth(color.format.sample);
    if (e.depth != static_cast<uint32_t>(depth) || e.rect.empty() || e.slots.size() < static_cast<size_t>(colors) + 1) return {};
    std::vector<Bytes> out;
    try {
        for (int c = 0; c <= colors; ++c) {
            const auto& s = c == colors ? e.slots.back() : e.slots[static_cast<size_t>(c)];
            if (!s) {
                if (c < colors) return {};
                out.emplace_back(static_cast<size_t>(e.rect.w) * static_cast<size_t>(e.rect.h) * static_cast<size_t>(depth / 8), uint8_t{255});
                if (depth == 32) {
                    Writer one;
                    for (int64_t i = 0; i < int64_t{e.rect.w} * e.rect.h; ++i) one.f32(1);
                    out.back() = std::move(one.out);
                }
                continue;
            }
            out.push_back(decodePlanes(s->compression, s->data, e.rect.w, e.rect.h, 1, depth, true));
        }
    } catch (const PsdError&) {
        return {};
    }
    return out;
}

double sample(const uint8_t* p, int depth)
{
    if (depth == 8) return *p / 255.0;
    if (depth == 16) return (p[0] << 8 | p[1]) / 65535.0;
    return Reader(View(p, 4)).f32();
}

void setSample(uint8_t* p, int depth, double v)
{
    if (depth == 8) *p = static_cast<uint8_t>(std::lround(std::clamp(v, 0.0, 1.0) * 255));
    else if (depth == 16) {
        const long x = std::lround(std::clamp(v, 0.0, 1.0) * 65535);
        p[0] = static_cast<uint8_t>(x >> 8), p[1] = static_cast<uint8_t>(x);
    } else {
        const uint32_t x = std::bit_cast<uint32_t>(static_cast<float>(v));
        for (int i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(x >> (24 - 8 * i));
    }
}

// Photoshop garde les pixels filtrés partout, et ne mêle ceux d'avant les filtres (base) qu'à l'affichage, d'après le
// masque ; notre calque garde le mélange. undo : l'opération inverse. Les deux listes couvrent le rectangle area.
void mixPlanes(std::vector<Bytes>& px, const std::vector<Bytes>& base, const LayerMask& mask, Rect area, int depth, bool undo)
{
    const size_t step = static_cast<size_t>(depth) / 8, colors = px.size() - 1;
    const bool bounded = depth != 32;
    std::vector<float> row(static_cast<size_t>(area.w));
    for (int y = 0; y < area.h; ++y) {
        readMaskRow(mask, area.x, area.y + y, area.w, row.data());
        for (int x = 0; x < area.w; ++x) {
            const double k = row[static_cast<size_t>(x)];
            if (k == 1) continue;
            const size_t i = (static_cast<size_t>(y) * static_cast<size_t>(area.w) + static_cast<size_t>(x)) * step;
            const double f = undo ? 1 / std::max(k, 1.0 / 1024) : k;
            const bool hidden = undo && k < 1.0 / 1024; // rien ne dit ce que le filtre y donnait
            const double ab = sample(base[colors].data() + i, depth), ap = sample(px[colors].data() + i, depth);
            double a = hidden ? ab : ab + (ap - ab) * f;
            if (bounded) a = std::clamp(a, 0.0, 1.0);
            for (size_t c = 0; c < colors; ++c) {
                const double b = sample(base[c].data() + i, depth), p = sample(px[c].data() + i, depth);
                const double v = hidden ? b : a > 0 ? (b * ab + (p * ap - b * ab) * f) / a : p;
                setSample(px[c].data() + i, depth, v);
            }
            setSample(px[colors].data() + i, depth, a);
        }
    }
}

// Les plans p du rectangle from, étendus au rectangle to
std::vector<Bytes> widened(const std::vector<Bytes>& p, Rect from, Rect to, int depth)
{
    if (from == to) return p;
    const size_t step = static_cast<size_t>(depth) / 8;
    std::vector<Bytes> out(p.size(), Bytes(static_cast<size_t>(to.w) * static_cast<size_t>(to.h) * step));
    const Rect in = from.intersected(to);
    for (size_t c = 0; c < p.size(); ++c)
        for (int y = in.y; y < in.bottom(); ++y)
            std::copy_n(p[c].data() + (static_cast<size_t>(y - from.y) * static_cast<size_t>(from.w) + static_cast<size_t>(in.x - from.x)) * step, static_cast<size_t>(in.w) * step,
                        out[c].data() + (static_cast<size_t>(y - to.y) * static_cast<size_t>(to.w) + static_cast<size_t>(in.x - to.x)) * step);
    return out;
}

// ---------------------------------------------------------------- placement

using Corners = std::array<double, 8>; // haut gauche, haut droit, bas droit, bas gauche

std::optional<std::vector<double>> numbersOf(const Value* v)
{
    if (!v) return std::nullopt;
    if (v->type == Value::Type::Units) return v->numbers;
    if (v->type != Value::Type::List) return std::nullopt;
    std::vector<double> out;
    for (const Value& x : v->list) {
        if (!x.isNumber()) return std::nullopt;
        out.push_back(x.type == Value::Type::Large ? static_cast<double>(x.large) : x.number);
    }
    return out;
}

std::optional<Corners> cornersOf(const Value* v)
{
    const auto n = numbersOf(v);
    if (!n || n->size() != 8 || !std::all_of(n->begin(), n->end(), [](double x) { return std::isfinite(x) && std::abs(x) < 1e9; })) return std::nullopt;
    Corners c;
    std::copy(n->begin(), n->end(), c.begin());
    return c;
}

// Fractionnements d'une déformation, ramenés à 0..1
std::optional<std::vector<double>> knotsOf(const Descriptor& envelope, const char* key, size_t patches)
{
    const Value* v = envelope.get(key);
    if (v && v->type == Value::Type::ObjectArray) v = v->object.empty() ? nullptr : v->object.front().get(key);
    auto n = numbersOf(v);
    if (!n || n->size() != patches + 1) return std::nullopt;
    const double first = n->front(), span = n->back() - first;
    if (!std::isfinite(span) || span <= 0) return std::nullopt;
    for (size_t i = 1; i < n->size(); ++i)
        if (!((*n)[i] > (*n)[i - 1])) return std::nullopt;
    for (double& x : *n) x = (x - first) / span;
    n->front() = 0, n->back() = 1;
    return n;
}

// readable faux : une déformation qu'imagine ne sait pas refaire (cylindre vertical ou distordu, grille abîmée) ;
// rien : pas de déformation
std::optional<Warp> warpOf(const Descriptor& d, bool& readable)
{
    readable = false;
    const std::string name = d.enumValue("warpStyle");
    const auto at = std::find(std::begin(kWarps), std::end(kWarps), name);
    if (at == std::end(kWarps)) return std::nullopt;
    Warp w;
    w.style = static_cast<WarpStyle>(at - std::begin(kWarps));
    if (w.style == WarpStyle::None) return readable = true, std::nullopt;
    const Descriptor* b = d.obj("bounds");
    if (!b) return std::nullopt;
    const char* sides[] = {"Left", "Top ", "Rght", "Btom"};
    for (size_t i = 0; i < 4; ++i) {
        const auto v = b->number(sides[i]);
        if (!v || !std::isfinite(*v)) return std::nullopt;
        w.bounds[i] = *v;
    }
    if (w.bounds[2] <= w.bounds[0] || w.bounds[3] <= w.bounds[1]) return std::nullopt;
    const auto percent = [&d](const char* key) {
        const double v = d.number(key, 0);
        return std::isfinite(v) ? std::clamp(v, -100.0, 100.0) : 0;
    };
    w.bend = percent("warpValue");
    w.hDistort = percent("warpPerspective");
    w.vDistort = percent("warpPerspectiveOther");
    w.vertical = d.enumValue("warpRotate") == "Vrtc";
    // Photoshop conserve l'orientation et les deux perspectives, mais seules les sept warpValues façonnent le cylindre.
    if (w.style == WarpStyle::Cylinder) {
        auto values = numbersOf(d.get("warpValues"));
        if (!values || !w.setCylinder(std::move(*values), w.bounds)) return std::nullopt;
        readable = true;
        return w;
    }
    if (w.style == WarpStyle::Custom) {
        const Descriptor* e = d.obj("customEnvelopeWarp");
        const Value* points = e ? e->get("meshPoints") : nullptr;
        if (!points || points->type != Value::Type::ObjectArray || points->object.empty()) return std::nullopt;
        const auto xs = numbersOf(points->object.front().get("Hrzn")), ys = numbersOf(points->object.front().get("Vrtc"));
        if (!xs || !ys || xs->size() != ys->size()) return std::nullopt;
        BezierMesh m;
        if (xs->size() == 16 && !e->get("quiltSliceX")) {
            m.us = m.vs = {0, 1};
        } else {
            const auto side = [&d](const char* key) -> size_t {
                const double n = d.number(key, 0);
                return n >= 4 && n <= static_cast<double>(3 * kMaxPatches + 1) && std::fmod(n - 1, 3) == 0 ? static_cast<size_t>(n) : 0;
            };
            const size_t cols = side("deformNumCols"), rows = side("deformNumRows");
            if (!cols || !rows || xs->size() != cols * rows) return std::nullopt;
            const auto us = knotsOf(*e, "quiltSliceX", (cols - 1) / 3), vs = knotsOf(*e, "quiltSliceY", (rows - 1) / 3);
            if (!us || !vs) return std::nullopt;
            m.us = *us, m.vs = *vs;
        }
        for (size_t i = 0; i < xs->size(); ++i) m.points.push_back({(*xs)[i], (*ys)[i]});
        if (!m.valid()) return std::nullopt;
        w.mesh = std::move(m);
    }
    readable = true;
    if (w.isIdentity()) return std::nullopt;
    return w;
}

// Le rectangle du contenu dont Trnf donne les coins : la boîte de la grille d'une déformation personnalisée ou d'un
// cylindre, en perspective aussi (PhotoCraft #16445)
Box frameOf(const Warp* w, double width, double height)
{
    const Box whole{0, 0, width, height};
    if (!w || (w->style != WarpStyle::Custom && w->style != WarpStyle::Cylinder) || !w->mesh || !w->mesh->valid()) return whole;
    const Box b = w->mesh->controlBounds();
    return b[2] - b[0] > 1e-9 && b[3] - b[1] > 1e-9 ? b : whole;
}

struct Pose {
    Homography h;
    std::optional<Warp> warp; // appliquée avant h
};

bool affine(const Homography& h) { return std::abs(h.m[6]) < 1e-12 && std::abs(h.m[7]) < 1e-12; }

std::optional<Homography> homographyFrom(const Corners& c, const Warp* w, double width, double height)
{
    const double size = 1 + std::abs(*std::max_element(c.begin(), c.end(), [](double a, double b) { return std::abs(a) < std::abs(b); }));
    const bool flat = std::abs(c[0] + c[4] - c[2] - c[6]) <= 1e-6 * size && std::abs(c[1] + c[5] - c[3] - c[7]) <= 1e-6 * size;
    if (!flat) {
        const Quad q{{{c[0], c[1]}, {c[2], c[3]}, {c[4], c[5]}, {c[6], c[7]}}};
        return Homography::rectToQuad(frameOf(w, width, height), q);
    }
    const Box f = frameOf(w, width, height);
    const double bw = f[2] - f[0], bh = f[3] - f[1];
    const double a = (c[2] - c[0]) / bw, b = (c[3] - c[1]) / bw, d = (c[6] - c[0]) / bh, e = (c[7] - c[1]) / bh;
    if (std::abs(a * e - b * d) < 1e-12) return std::nullopt;
    Homography h;
    h.m = {a, d, c[0] - a * f[0] - d * f[1], b, e, c[1] - b * f[0] - e * f[1], 0, 0, 1};
    return h;
}

struct Placed {
    std::string uuid, placed; // placed : l'identifiant de cet exemplaire, celui de FEid
    std::optional<Descriptor> desc;
    std::optional<Corners> corners;
    std::optional<std::pair<double, double>> size; // Sz
    std::optional<Warp> warp;
    bool warpReadable = true;
};

const Block* placedBlock(const std::vector<Block>& blocks)
{
    for (const char* k : {"SoLd", "SoLE", "PlLd"})
        if (const Block* b = findBlock(blocks, k)) return b;
    return nullptr;
}

std::optional<Placed> parsePlaced(const Block& b)
{
    Placed p;
    const View data(*b.data);
    if (b.key != "PlLd") {
        if (data.size() < 8 || std::string_view(reinterpret_cast<const char*>(data.data()), 4) != "soLD") return std::nullopt;
        p.desc = versionedPrefix(data.subspan(8));
        if (!p.desc) return std::nullopt;
        p.uuid = p.desc->text("Idnt").value_or(std::string());
        p.placed = p.desc->text("placed").value_or(std::string());
        p.corners = cornersOf(p.desc->get("nonAffineTransform"));
        if (!p.corners) p.corners = cornersOf(p.desc->get("Trnf"));
        if (const Descriptor* s = p.desc->obj("Sz  "))
            if (const double w = s->number("Wdth", 0), h = s->number("Hght", 0); w > 0 && h > 0 && w < 1e9 && h < 1e9) p.size = std::pair(w, h);
        const Descriptor* w = p.desc->obj("quiltWarp");
        if (!w) w = p.desc->obj("warp");
        if (w) p.warp = warpOf(*w, p.warpReadable);
        return p;
    }
    try {
        Reader r(data);
        if (r.tag() != "plcL") return std::nullopt;
        r.skip(4);
        const View id = r.bytes(r.u8());
        p.uuid.assign(id.begin(), id.end());
        r.skip(16);
        Corners c;
        for (double& v : c) {
            v = r.f64();
            if (!std::isfinite(v) || std::abs(v) > 1e9) return std::nullopt;
        }
        p.corners = c;
        const View rest = r.rest();
        if (std::any_of(rest.begin(), rest.end(), [](uint8_t v) { return v != 0; })) {
            const auto d = rest.size() > 4 ? versionedPrefix(rest.subspan(4)) : std::nullopt;
            p.warpReadable = false;
            if (d) p.warp = warpOf(*d, p.warpReadable);
        }
        return p;
    } catch (const PsdError&) {
        return std::nullopt;
    }
}

Value cornersValue(const Pose& p, double width, double height)
{
    const Box f = frameOf(p.warp ? &*p.warp : nullptr, width, height);
    std::vector<Value> out;
    for (const auto& [x, y] : {std::pair(f[0], f[1]), std::pair(f[2], f[1]), std::pair(f[2], f[3]), std::pair(f[0], f[3])}) {
        const auto [u, v] = p.h.apply(x, y);
        out.push_back(Value::dbl(u));
        out.push_back(Value::dbl(v));
    }
    return Value::listOf(std::move(out));
}

Descriptor warpHead(const char* cls, const Warp& w)
{
    Descriptor d(cls);
    d.with("warpStyle", Value::enumeration("warpStyle", kWarps[static_cast<size_t>(w.style)]))
        .with("warpValue", Value::dbl(w.bend));
    if (w.style == WarpStyle::Cylinder) { // le cylindre s'écrit par ses sept valeurs (PhotoCraft, #4112)
        std::vector<Value> values;
        for (const double v : w.values) values.push_back(Value::dbl(v));
        d.with("warpValues", Value::listOf(std::move(values)));
    }
    d.with("warpPerspective", Value::dbl(w.hDistort))
        .with("warpPerspectiveOther", Value::dbl(w.vDistort))
        .with("warpRotate", Value::enumeration("Ornt", w.vertical ? "Vrtc" : "Hrzn"))
        .with("bounds", Value::obj(Descriptor("classFloatRect")
                                       .with("Top ", Value::dbl(w.bounds[1]))
                                       .with("Left", Value::dbl(w.bounds[0]))
                                       .with("Btom", Value::dbl(w.bounds[3]))
                                       .with("Rght", Value::dbl(w.bounds[2]))))
        .with("uOrder", Value::integer(4))
        .with("vOrder", Value::integer(4));
    return d;
}

Value meshValue(const BezierMesh& m)
{
    std::vector<double> x, y;
    for (const P2& p : m.points) x.push_back(p[0]), y.push_back(p[1]);
    return Value::array(Descriptor("rationalPoint").with("Hrzn", Value::units("#Pxl", std::move(x))).with("Vrtc", Value::units("#Pxl", std::move(y))), static_cast<uint32_t>(m.points.size()));
}

bool split(const std::optional<Warp>& w) { return w && w->style == WarpStyle::Custom && w->mesh && w->mesh->points.size() != 16; }

// « warp » : la déformation d'un seul carreau ; une grille fractionnée n'est que dans « quiltWarp »
Value warpValue(const std::optional<Warp>& w, double width, double height)
{
    Warp none;
    none.style = WarpStyle::None;
    none.bounds = {0, 0, width, height};
    const Warp& used = w && !split(w) ? *w : none;
    Descriptor d = warpHead("warp", used);
    if (used.style == WarpStyle::Custom && used.mesh) d.with("customEnvelopeWarp", Value::obj(Descriptor("customEnvelopeWarp").with("meshPoints", meshValue(*used.mesh))));
    return Value::obj(std::move(d));
}

Value quiltValue(const Warp& w)
{
    const auto slices = [](const char* key, const std::vector<double>& knots, double lo, double hi) {
        std::vector<double> v;
        for (const double k : knots) v.push_back(lo + k * (hi - lo));
        const auto n = static_cast<uint32_t>(v.size());
        return Value::array(Descriptor("UntF").with(key, Value::units("#Pxl", std::move(v))), n);
    };
    const BezierMesh& m = *w.mesh;
    return Value::obj(warpHead("quiltWarp", w)
                          .with("deformNumRows", Value::integer(static_cast<int32_t>(m.ny())))
                          .with("deformNumCols", Value::integer(static_cast<int32_t>(m.nx())))
                          .with("customEnvelopeWarp", Value::obj(Descriptor("customEnvelopeWarp")
                                                                     .with("quiltSliceX", slices("quiltSliceX", m.us, w.bounds[0], w.bounds[2]))
                                                                     .with("quiltSliceY", slices("quiltSliceY", m.vs, w.bounds[1], w.bounds[3]))
                                                                     .with("meshPoints", meshValue(m)))));
}

// Les transformations d'imagine, dans l'ordre, dites comme Photoshop : une déformation du contenu, puis une
// homographie. Plusieurs déformations, ou une après une rotation, sont réajustées en une grille de 4 × 4 carreaux.
std::optional<Pose> poseOf(const std::vector<std::variant<Homography, Warp>>& steps, double width, double height)
{
    const auto normal = [](Homography h) {
        for (double& v : h.m) v /= h.m[8];
        for (double& v : h.m)
            if (std::abs(v - std::round(v)) < 1e-9) v = std::round(v);
        return h;
    };
    Pose p;
    Homography before;
    int warps = 0;
    for (const auto& s : steps) {
        if (const auto* h = std::get_if<Homography>(&s)) {
            p.h = normal(*h * p.h);
            continue;
        }
        ++warps;
        before = p.h;
        p.warp = std::get<Warp>(s);
    }
    if (!warps) return p;
    const auto& b = before.m;
    // Une grille de plus de carreaux ne se relirait pas : elle est réajustée
    const auto& grid = p.warp->mesh;
    const bool fits = !grid || std::max(grid->us.size(), grid->vs.size()) <= kMaxPatches + 1;
    if (fits && warps == 1 && affine(before) && b[1] == 0 && b[3] == 0 && b[0] > 0 && b[4] > 0) {
        Warp& w = *p.warp;
        if (w.style == WarpStyle::Cylinder && w.values.size() == 7) { // un cylindre le reste : ses valeurs ramenées au contenu
            std::vector<double> v = w.values;
            const double k = b[0] / b[4]; // profondeurs en demi-axes : elles suivent le changement de proportions
            v[0] = (v[0] - b[2]) / b[0], v[2] = (v[2] - b[2]) / b[0];
            v[1] = (v[1] - b[5]) / b[4], v[3] = (v[3] - b[5]) / b[4];
            v[4] *= k, v[5] *= k;
            const Box box{(w.bounds[0] - b[2]) / b[0], (w.bounds[1] - b[5]) / b[4], (w.bounds[2] - b[2]) / b[0], (w.bounds[3] - b[5]) / b[4]};
            if (w.setCylinder(std::move(v), box)) return p;
        }
        if (std::abs(b[0] - b[4]) > 1e-9 && w.style != WarpStyle::Custom) { // un style dépend des proportions : sa grille
            w.mesh = w.toMesh();
            w.style = WarpStyle::Custom;
            w.bend = w.hDistort = w.vDistort = 0;
            w.vertical = false;
        }
        const auto back = [&b](double& x, double& y) { x = (x - b[2]) / b[0], y = (y - b[5]) / b[4]; };
        back(w.bounds[0], w.bounds[1]);
        back(w.bounds[2], w.bounds[3]);
        if (w.mesh)
            for (P2& q : w.mesh->points) back(q[0], q[1]);
        return p;
    }
    const auto inverse = p.h.inverted();
    if (!inverse) return std::nullopt;
    const auto all = [&](double s, double t) -> P2 {
        std::pair<double, double> q{s * width, t * height};
        for (const auto& step : steps) q = std::visit([&q](const auto& x) {
            if constexpr (std::is_same_v<std::decay_t<decltype(x)>, Warp>) return x.map(q.first, q.second);
            else return x.apply(q.first, q.second);
        }, step);
        const auto [x, y] = inverse->apply(q.first, q.second);
        return {x, y};
    };
    Warp w;
    w.bounds = {0, 0, width, height};
    // Raffiner les déformations composées si la grille s’écarte de plus d'un huitième de pixel.
    for (size_t n = 4; n <= kMaxPatches; n *= 2) {
        std::vector<double> knots(n + 1);
        for (size_t i = 0; i <= n; ++i) knots[i] = double(i) / n;
        w.mesh = BezierMesh::fit(all, knots, knots);
        if (!w.mesh->valid()) return std::nullopt;
        double error = 0;
        for (size_t y = 0; y < n * 2 && error < 0.125; ++y)
            for (size_t x = 0; x < n * 2; ++x) {
                const double u = (x + 0.5) / (n * 2), v = (y + 0.5) / (n * 2);
                const auto a = all(u, v), b = w.mesh->eval(u, v);
                error = std::max(error, std::hypot(a[0] - b[0], a[1] - b[1]));
            }
        if (error < 0.125) break;
    }
    p.warp = std::move(w);
    return p;
}

Bytes soldBytes(const Descriptor& d)
{
    Writer w;
    w.tag("soLD");
    w.u32(4);
    writeVersioned(w, d);
    w.pad(4);
    return std::move(w.out);
}

Bytes plldBytes(const std::string& uuid, Pose p, double width, double height)
{
    if (split(p.warp)) p.warp.reset(); // l'ancien bloc ne sait pas la dire
    Writer w;
    w.tag("plcL");
    w.u32(3);
    w.u8(static_cast<uint8_t>(std::min<size_t>(uuid.size(), 255)));
    w.tag(std::string_view(uuid).substr(0, 255));
    for (const uint32_t v : {1u, 1u, 16u, 2u}) w.u32(v);
    for (const Value& v : cornersValue(p, width, height).list) w.f64(v.number);
    w.u32(0);
    writeVersioned(w, warpValue(p.warp, width, height).object.front());
    w.pad(4);
    return std::move(w.out);
}

bool sameSteps(const std::vector<std::variant<Homography, Warp>>& a, const std::vector<std::variant<Homography, Warp>>& b)
{
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const auto& x, const auto& y) {
        if (x.index() != y.index()) return false;
        if (const auto* h = std::get_if<Homography>(&x)) return h->m == std::get<Homography>(y).m;
        return std::get<Warp>(x) == std::get<Warp>(y);
    });
}

bool sameMask(const std::optional<LayerMask>& a, const std::optional<LayerMask>& b)
{
    return a.has_value() == b.has_value() && (!a || (a->pixels.revision() == b->pixels.revision() && a->x == b->x && a->y == b->y && a->enabled == b->enabled && a->linked == b->linked));
}

bool sameFilters(const SmartObject& a, const SmartObject& b)
{
    return a.filtersEnabled == b.filtersEnabled && sameMask(a.filterMask, b.filterMask) &&
           std::equal(a.filters.begin(), a.filters.end(), b.filters.begin(), b.filters.end(), [](const SmartFilter& x, const SmartFilter& y) {
               return x.command == y.command && x.values == y.values && x.displacement == y.displacement &&
                      x.blend == y.blend && x.opacity == y.opacity && x.visible == y.visible;
           });
}

bool masked(const SmartObject& sm)
{
    return sm.filtersEnabled && sm.filterMask && sm.filterMask->enabled && std::any_of(sm.filters.begin(), sm.filters.end(), [](const SmartFilter& f) { return f.visible; });
}

// L'objet du calque, avec le déplacement fait depuis son dernier rendu
SmartObject currentSmart(const Layer& l)
{
    SmartObject sm = *l.smart;
    if (const int dx = l.x - sm.originX, dy = l.y - sm.originY; dx || dy) {
        sm.steps.emplace_back(homographyOf(Affine::translation(dx, dy)));
        if (sm.filterMask) sm.filterMask->x += dx, sm.filterMask->y += dy;
        for (size_t i = 0; i < sm.filters.size(); ++i) // les plans et les épingles l'ont suivi
            if (followsMoves(sm.filters[i])) sm.filters[i].values = smartFilterValues(l, static_cast<int>(i));
        sm.originX = l.x, sm.originY = l.y;
    }
    return sm;
}

} // namespace

// Résoudre les fonctions de calcul et les noms traduits dans l'interface peut avoir copié l'objet.
bool originalSmart(const Layer& layer)
{
    if (!layer.psd || !layer.psd->smart || !layer.smart) return false;
    if (layer.psd->smart == layer.smart) return true;
    const SmartObject& was = *layer.psd->smart;
    const SmartObject& sm = *layer.smart;
    return was.contents == sm.contents && was.contentsId == sm.contentsId && was.raw == sm.raw &&
           was.linkedPath == sm.linkedPath && was.pendingLink == sm.pendingLink && was.method == sm.method && was.drawn == sm.drawn &&
           was.originX == sm.originX && was.originY == sm.originY && was.stackMode == sm.stackMode &&
           sameSteps(was.steps, sm.steps) && sameFilters(was, sm);
}

// ---------------------------------------------------------------- lecture

// À l'ouverture et à la réédition d'un lien, le même placement restitue la transformation,
// la pile de filtres et son masque. Le nom indiqué dans le fichier ne sert jamais à ouvrir la source.
static std::shared_ptr<SmartObject> fromPlacement(const Placed& p, const LinkedFile& file, Layer& l, const Document& doc,
                                                   const std::vector<Block>& blocks, uint64_t budget, std::vector<std::string>& warnings)
{
    const auto give = [&](const char* message) {
        warnings.push_back(layerNote(l.name, message));
        return nullptr;
    };
    const auto& contents = file.contents;
    if (!contents && file.source == SmartSource::Linked)
        return give(translate("core", "seul l’aperçu du fichier lié est disponible. Utilisez Rééditer le lien au fichier pour choisir la source.").c_str());
    if (!contents) return give(translate("core", "le contenu de cet objet dynamique ne s'ouvre pas ; gardé comme des pixels").c_str());
    if (!p.corners) return give(translate("core", "objet dynamique illisible ; gardé comme des pixels").c_str());
    if (!p.warpReadable) return give(translate("core", "déformation inconnue de cet objet dynamique ; gardé comme des pixels").c_str());

    const double cw = contents->width(), ch = contents->height();
    const auto [w, h] = p.size.value_or(std::pair(cw, ch));
    const auto placement = homographyFrom(*p.corners, p.warp ? &*p.warp : nullptr, w, h);
    if (!placement) return give(translate("core", "objet dynamique illisible ; gardé comme des pixels").c_str());
    auto sm = std::make_shared<SmartObject>();
    sm->contents = contents;
    sm->contentsId = file.id;
    sm->fileName = file.name;
    sm->pendingLink = file.source == SmartSource::Linked;
    if (sm->pendingLink) warnings.push_back(layerNote(l.name, translate("core", "copie du fichier lié ouverte. Rééditez le lien pour suivre les modifications du fichier source")));
    if (p.desc) {
        const auto* stat = p.desc->get("imagineStackMode");
        if (stat && stat->type == Value::Type::Integer && stat->number >= 0 && stat->number <= static_cast<int>(StackStat::Variance))
            sm->stackMode = static_cast<StackStat>(int(stat->number));
    }
    Homography scale;
    scale.m = {w / cw, 0, 0, 0, h / ch, 0, 0, 0, 1};
    const bool scaled = std::abs(w - cw) > 1e-6 || std::abs(h - ch) > 1e-6;
    if (p.warp) {
        if (scaled) sm->steps.emplace_back(scale);
        sm->steps.emplace_back(*p.warp);
        sm->steps.emplace_back(*placement);
    } else {
        sm->steps.emplace_back(scaled ? *placement * scale : *placement);
    }
    sm->filterCanvas = doc.bounds();
    sm->originX = l.x;
    sm->originY = l.y;

    if (const Descriptor* fx = p.desc ? p.desc->obj("filterFX") : nullptr) {
        sm->filtersEnabled = fx->flag("enab", true);
        if (const auto* list = fx->list("filterFXList"))
            for (const Value& v : *list)
                if (const Descriptor* d = v.desc()) sm->filters.push_back(filterFromItem(*d));
        for (SmartFilter& f : sm->filters) keepPuppetMesh(f, p.corners);
        for (const SmartFilter& f : sm->filters) {
            if (f.name.empty()) continue;
            const auto message = pendingGallery(f)
                ? translate("core", "le filtre « %1 » utilise une texture externe. Double-cliquez sur le filtre pour en incorporer une copie.")
                : translate("core", "le filtre dynamique « %1 » n'est pas refait ; il reste dans le fichier");
            warnings.push_back(layerNote(l.name, arg(message, f.name)));
        }
        // Le masque filtrant et les pixels d'avant les filtres
        std::vector<EffectItem> items;
        if (!sm->filters.empty())
            for (const Block& b : blocks)
                if (holds(kEffectKeys, b.key)) try {
                        for (EffectItem& e : effectItems(*b.data))
                            if (e.id == p.placed) items.push_back(std::move(e));
                    } catch (const PsdError&) {
                        warnings.push_back(layerNote(l.name, translate("core", "son masque filtrant est illisible")));
                    }
        const DocumentColor& color = doc.color;
        const int depth = sampleDepth(color.format.sample);
        const bool enabled = fx->flag("filterMaskEnable", true), linked = fx->flag("filterMaskLinked", false);
        LayerMask mask(255);
        mask.enabled = enabled;
        mask.linked = linked;
        mask.pixels.setColor(coverageColor(color.format.sample));
        if (!items.empty() && items.front().mask && items.front().depth == static_cast<uint32_t>(depth)) {
            const auto& [r, plane] = *items.front().mask;
            if (!r.empty()) try {
                    fillMask(mask.pixels, r.w, r.h, decodePlanes(plane.compression, plane.data, r.w, r.h, 1, depth, true), depth, false, true);
                    mask.x = r.x, mask.y = r.y;
                } catch (const PsdError&) {
                    warnings.push_back(layerNote(l.name, translate("core", "son masque filtrant est illisible")));
                }
        }
        const bool white = mask.pixels.tiles().empty();
        if (!sm->filters.empty() && !(white && enabled && !linked)) sm->filterMask = std::move(mask);
        if (masked(*sm) && !white && !items.empty()) {
            if (auto base = unfiltered(items.front(), color); !base.empty()) {
                const Rect from = contentBounds(l), all = from.empty() ? items.front().rect : from.united(items.front().rect);
                if (static_cast<uint64_t>(all.w) * static_cast<uint64_t>(all.h) * 16 <= budget) {
                    std::vector<Bytes> px = takePlanes(l.pixels, color, all.translated(-l.x, -l.y));
                    mixPlanes(px, widened(base, items.front().rect, all, depth), *sm->filterMask, all, depth, false);
                    l.pixels = TileBuffer();
                    const std::vector<View> views(px.begin(), px.end());
                    fillTiles(l.pixels, color, all.w, all.h, views);
                    l.x = sm->originX = all.x;
                    l.y = sm->originY = all.y;
                }
            }
        }
    }
    return sm;
}

// Le bloc privé de PhotoCraft (smart_map.rs) : version 1, la méthode à partir de 1, deux zéros
static std::optional<Resample> readMethod(View data)
{
    if (data.size() != 4 || data[0] != 1 || data[1] < 1 || data[1] > 6 || data[2] || data[3]) return std::nullopt;
    return static_cast<Resample>(data[1] - 1);
}

void writeMethod(const SmartObject* sm, std::vector<Block>& raw)
{
    const std::optional<Resample> method = sm ? (sm->method ? sm->method : sm->drawn) : std::nullopt;
    // Une donnée d'une version plus récente reste sur un objet sans méthode
    if (method) putBlock(raw, kMethodKey, Bytes{1, static_cast<uint8_t>(1 + static_cast<int>(*method)), 0, 0});
    else std::erase_if(raw, [&](const Block& b) { return b.key == kMethodKey && (!sm || readMethod(*b.data)); });
}

std::shared_ptr<const SmartObject> readSmart(Import& in, const LayerRecord& rec, Layer& l, SmartSource& source)
{
    const Block* block = placedBlock(rec.blocks);
    const auto p = block ? parsePlaced(*block) : std::nullopt;
    if (!p || !p->corners) {
        in.warn(layerNote(l.name, translate("core", "objet dynamique illisible ; gardé comme des pixels")));
        return {};
    }
    auto found = in.contents.find(p->uuid);
    if (found == in.contents.end()) {
        LinkedFile file;
        for (const Block& b : in.file.blocks) {
            if (!holds(kLinkKeys, b.key) || file.contents) continue;
            for (const LinkedRecord& r : linkedRecords(*b.data)) {
                if (r.uuid != p->uuid || r.uuid.empty()) continue;
                file.name = r.name;
                file.source = r.source;
                if (r.data.empty()) break;
                Document d(1, 1);
                if (isPsd(r.data)) {
                    // Autant de niveaux que writeSmart en écrit (PhotoCraft #22746 : huit, pas sept)
                    if (in.options.depth >= kMaxNesting) break;
                    PsdReadOptions o = in.options;
                    o.depth = in.options.depth + 1;
                    o.pixelBudget = in.budget;
                    std::string error;
                    uint64_t need = 0;
                    try {
                        need = pixelsNeeded(r.data);
                    } catch (const PsdError&) {
                        break;
                    }
                    if (!readPsd(r.data, d, error, nullptr, o)) break;
                    in.budget -= std::min(in.budget, need);
                    file.contents = std::make_shared<const Document>(std::move(d));
                } else if (in.options.openContents) {
                    if (auto other = in.options.openContents(r.name, Bytes(r.data.begin(), r.data.end()))) {
                        const uint64_t need = static_cast<uint64_t>(other->width()) * static_cast<uint64_t>(other->height()) * 4;
                        if (need > in.budget) break;
                        in.budget -= need;
                        file.contents = std::make_shared<const Document>(std::move(*other));
                    }
                }
                break;
            }
        }
        found = in.contents.emplace(p->uuid, std::move(file)).first;
    }
    const LinkedFile& file = found->second;
    source = file.source;
    auto sm = fromPlacement(*p, file, l, in.doc, in.file.blocks, in.budget, in.warnings);
    if (sm)
        for (const Block& b : rec.blocks)
            if (b.key == kMethodKey && !sm->drawn) sm->drawn = readMethod(*b.data);
    return sm;
}

bool relinkCachedObjects(Document& doc, std::shared_ptr<const Document> contents, const std::string& path, const std::string& name, LinkedFileStamp stamp)
{
    const Layer* active = doc.activeLayer();
    if (!active || cachedSmartSource(*active) != SmartSource::Linked || !doc.psd || !contents || path.empty()) return false;
    const auto placement = [](const Layer& l) {
        const auto* block = placedBlock(l.psd->blocks);
        return block ? parsePlaced(*block) : std::nullopt;
    };
    const auto selected = placement(*active);
    if (!selected || selected->uuid.empty()) return false;
    LinkedFile file;
    file.name = name;
    file.contents = std::move(contents);
    std::vector<Layer> layers = doc.layers();
    std::vector<std::string> warnings;
    for (Layer& l : layers) {
        if (cachedSmartSource(l) != SmartSource::Linked) continue;
        const auto p = placement(l);
        if (!p || p->uuid != selected->uuid) continue;
        auto sm = fromPlacement(*p, file, l, doc, doc.psd->blocks, PsdReadOptions{}.pixelBudget, warnings);
        // Une occurrence illisible ou un filtre inconnu doit conserver son rendu d'origine.
        // On remplace toutes les occurrences ensemble, ou aucune.
        if (!sm || !warnings.empty()) return false;
        sm->linkedPath = path;
        sm->linkedStamp = stamp;
        l.smart = std::move(sm);
        renderSmartObject(doc.tagged(l));
    }
    doc.restore(std::move(layers), doc.activeOrNone(), doc.selection(), false);
    return true;
}

// ---------------------------------------------------------------- écriture

struct SmartState {
    std::map<uint64_t, std::string> embedded; // contentsId → identifiant du contenu ajouté
    std::set<std::string> known, used, placedUsed, keptEffects;
    bool prune = true; // faux : un placement illisible, dont on ne sait ce qu'il montre
    Bytes records, links; // contenus incorporés et liens à ajouter
    std::vector<EffectItem> items;
    Bytes effects; // sections nouvelles de FEid
    std::map<uint64_t, std::tuple<TileBuffer, int, int>> plain; // calque → pixels filtrés sans le masque
    std::map<std::string, uint64_t> owners;                     // identifiant de placement → premier calque qui le porte

    explicit SmartState(const Export& out)
    {
        for (const Block& b : out.globals) {
            if (holds(kLinkKeys, b.key))
                for (const LinkedRecord& r : linkedRecords(*b.data))
                    if (!r.uuid.empty()) known.insert(r.uuid);
            if (holds(kEffectKeys, b.key)) try {
                    for (EffectItem& e : effectItems(*b.data)) items.push_back(std::move(e));
                } catch (const PsdError&) {
                }
        }
        for (const Layer& l : out.doc.layers()) {
            const Block* b = l.psd ? placedBlock(l.psd->blocks) : nullptr;
            if (!b || (!l.smart && !l.psd->frozen)) continue;
            const auto p = parsePlaced(*b);
            if (!p) {
                prune = false;
                continue;
            }
            if (!p->placed.empty()) owners.emplace(p->placed, l.uid);
            if (!l.smart) used.insert(p->uuid), keptEffects.insert(p->placed); // gardé comme des pixels, ses blocs avec
        }
    }
    const EffectItem* item(const std::string& placed) const
    {
        const auto at = std::find_if(items.begin(), items.end(), [&](const EffectItem& e) { return e.id == placed; });
        return at == items.end() || placed.empty() ? nullptr : &*at;
    }
};

namespace {

// Les pixels de l, masque filtrant défait, d'après ceux d'avant les filtres
void keepPlain(Export& out, SmartState& state, const Layer& l, const SmartObject& sm, const std::vector<Bytes>& base, Rect rect)
{
    if (!masked(sm) || base.empty()) return;
    const DocumentColor& color = out.doc.color;
    const int depth = sampleDepth(color.format.sample);
    const Rect from = contentBounds(l), all = from.empty() ? rect : from.united(rect);
    std::vector<Bytes> px = takePlanes(l.pixels, color, all.translated(-l.x, -l.y));
    mixPlanes(px, widened(base, rect, all, depth), *sm.filterMask, all, depth, true);
    TileBuffer tiles;
    const std::vector<View> views(px.begin(), px.end());
    fillTiles(tiles, color, all.w, all.h, views);
    state.plain.insert_or_assign(l.uid, std::tuple(std::move(tiles), all.x, all.y));
}

} // namespace

bool writeSmart(Export& out, const Layer& l, std::vector<Block>& raw)
{
    if (!out.smart) out.smart = std::make_shared<SmartState>(out);
    SmartState& state = *out.smart;
    const SmartObject sm = currentSmart(l);
    if (!sm.contents || out.options.depth >= kMaxNesting) return false;
    const Block* block = placedBlock(raw);
    const auto old = block ? parsePlaced(*block) : std::nullopt;
    const SmartObject* was = old && l.psd ? l.psd->smart.get() : nullptr;
    // Le même contenu que dans le fichier d'origine : il y est encore
    const bool sameSource = was && was->contents == sm.contents && was->contentsId == sm.contentsId && was->linkedPath == sm.linkedPath && was->pendingLink == sm.pendingLink && state.known.contains(old->uuid);
    const double cw = sm.contents->width(), ch = sm.contents->height();
    std::string uuid;
    if (sameSource) {
        uuid = old->uuid;
    } else if (const auto at = state.embedded.find(sm.contentsId); at != state.embedded.end()) {
        uuid = at->second;
    } else {
        PsdWriteOptions o;
        o.big = true;
        o.depth = out.options.depth + 1;
        std::string error;
        std::vector<std::string> notes;
        const Bytes bytes = writePsd(*sm.contents, error, &notes, o);
        if (bytes.empty()) return false;
        std::string name = sm.fileName.empty() ? l.name : sm.fileName;
        if (const size_t dot = name.rfind('.'); dot != std::string::npos && dot > 0) name.resize(dot);
        for (const std::string& s : notes) out.warn(arg(translate("core", "Objet dynamique « %1 »"), name) + " : " + s);
        uuid = uuidFrom(sm.contentsId, bytes);
        // Une conversion lié ↔ incorporé peut garder le même contenu binaire.
        for (uint64_t salt = sm.contentsId; state.known.contains(uuid);) uuid = uuidFrom(++salt, bytes);
        state.known.insert(uuid);
        std::string filename = sm.linkedPath.empty() ? sm.fileName : sm.linkedPath;
        filename.erase(0, filename.find_last_of("/\\") + 1);
        if (!sm.linked() || filename.empty() || filename == "." || filename == "..") filename = name + ".psb";
        const Bytes record = linkedRecord(uuid, filename, bytes, sm.linked());
        auto& records = sm.linked() ? state.links : state.records;
        records.insert(records.end(), record.begin(), record.end());
        state.embedded.emplace(sm.contentsId, uuid);
        if (sm.raw) out.warn(layerNote(l.name, translate("core", "le rendu développé est incorporé sans la source RAW. Conservez un fichier Imagine pour modifier le développement")));
        if (sm.linked()) out.warn(layerNote(l.name, translate("core", "lien enregistré avec le nom du fichier et une copie du contenu. Placez la source à côté du PSD ou rééditez le lien")));
    }
    if (sm.stackMode) out.warn(layerNote(l.name, translate("core", "le mode d’empilement reste modifiable dans Imagine uniquement")));
    state.used.insert(uuid);

    // Identifiant de l'exemplaire : unique dans le fichier
    const bool unchanged = sameSource && was->stackMode == sm.stackMode && was->sampling() == sm.sampling() && sameSteps(was->steps, sm.steps) && sameFilters(*was, sm);
    std::string placed;
    if (sameSource && old->placed.empty() && unchanged && sm.filters.empty()) return true; // ancien bloc PlLd seul
    if (sameSource && !old->placed.empty() && state.owners[old->placed] == l.uid && state.placedUsed.insert(old->placed).second) {
        placed = old->placed;
    } else {
        const Bytes seed(uuid.begin(), uuid.end());
        for (uint64_t n = out.ids.at(l.uid);; n += 0x100000000u) {
            placed = uuidFrom(n, seed);
            if (!state.owners.contains(placed) && state.placedUsed.insert(placed).second) break;
        }
    }
    const DocumentColor& color = out.doc.color;
    if (unchanged && placed == old->placed) {
        if (!sm.filters.empty()) {
            state.keptEffects.insert(placed);
            if (const EffectItem* e = state.item(placed); e && masked(sm)) keepPlain(out, state, l, sm, unfiltered(*e, color), e->rect);
        }
        return true;
    }

    // Un contenu de la même taille, copié ou modifié, garde la taille écrite : rapportée à une autre, même arrondie, un style
    // de déformation deviendrait une grille (PhotoCraft #27064)
    const bool sameSize = sameSource || (was && was->contents && was->contents->width() == cw && was->contents->height() == ch);
    const auto [w, h] = sameSize && old->size ? *old->size : std::pair(cw, ch);
    auto steps = sm.steps;
    if (std::abs(w - cw) > 1e-6 || std::abs(h - ch) > 1e-6) {
        Homography back;
        back.m = {cw / w, 0, 0, 0, ch / h, 0, 0, 0, 1};
        steps.insert(steps.begin(), back);
    }
    const auto pose = poseOf(steps, w, h);
    if (!pose) return false;
    std::optional<Descriptor> fx;
    if (!sm.filters.empty()) {
        const Descriptor* same = sameSource && old->desc && sameFilters(*was, sm) ? old->desc->obj("filterFX") : nullptr;
        if (same) {
            fx = *same;
        } else {
            std::vector<Value> list;
            for (const SmartFilter& f : sm.filters) {
                if (auto d = filterToItem(f)) list.push_back(Value::obj(std::move(*d)));
                else out.warn(layerNote(l.name, arg(translate("core", "le filtre dynamique « %1 » ne s'enregistre pas en PSD"), f.name)));
            }
            fx = Descriptor("filterFXStyle");
            fx->with("enab", Value::boolean(sm.filtersEnabled))
                .with("validAtPosition", Value::boolean(true))
                .with("filterMaskEnable", Value::boolean(!sm.filterMask || sm.filterMask->enabled))
                .with("filterMaskLinked", Value::boolean(sm.filterMask && sm.filterMask->linked))
                .with("filterMaskExtendWithWhite", Value::boolean(true))
                .with("filterFXList", Value::listOf(std::move(list)));
        }
    }
    const Value corners = cornersValue(*pose, w, h);
    Descriptor d;
    if (sameSource && old->desc) {
        d = *old->desc;
        d.set("placed", Value::str(placed));
        d.set("Trnf", corners);
        d.set("nonAffineTransform", corners);
        d.erase("quiltWarp");
    } else {
        const auto ratio = [] { return Value::obj(Descriptor().with("numerator", Value::integer(0)).with("denominator", Value::integer(600))); };
        d.with("Idnt", Value::str(uuid))
            .with("placed", Value::str(placed))
            .with("PgNm", Value::integer(1))
            .with("totalPages", Value::integer(1))
            .with("Crop", Value::integer(1))
            .with("frameStep", ratio())
            .with("duration", ratio())
            .with("frameCount", Value::integer(1))
            .with("Annt", Value::integer(16))
            .with("Type", Value::integer(2))
            .with("Trnf", corners)
            .with("nonAffineTransform", corners)
            .with("warp", Value::boolean(false)) // remplacée ci-dessous
            .with("Sz  ", Value::obj(Descriptor("Pnt ").with("Wdth", Value::dbl(w)).with("Hght", Value::dbl(h))))
            .with("Rslt", Value::unit("#Rsl", sm.contents->resolution));
        if (fx) d.with("filterFX", Value::obj(*fx));
        d.with("comp", Value::integer(-1)).with("compInfo", Value::obj(Descriptor().with("compID", Value::integer(-1)).with("originalCompID", Value::integer(-1))));
    }
    if (sm.stackMode) d.set("imagineStackMode", Value::integer(static_cast<int>(*sm.stackMode)));
    else d.erase("imagineStackMode");
    d.set("warp", warpValue(pose->warp, w, h));
    if (split(pose->warp)) {
        const auto at = std::find_if(d.items.begin(), d.items.end(), [](const auto& i) { return i.first == "warp"; });
        d.items.emplace(at, "quiltWarp", quiltValue(*pose->warp));
    }
    if (fx) d.set("filterFX", Value::obj(*fx));
    else d.erase("filterFX");
    putBlock(raw, "PlLd", plldBytes(uuid, *pose, w, h));
    const bool external = sm.linked() || (sameSource && findBlock(raw, "SoLE") && !findBlock(raw, "SoLd"));
    if (external) std::erase_if(raw, [](const Block& b) { return b.key == "SoLd"; });
    if (!external) std::erase_if(raw, [](const Block& b) { return b.key == "SoLE"; });
    putBlock(raw, external ? "SoLE" : "SoLd", soldBytes(d));

    if (sm.filters.empty()) return true;
    // Les pixels placés, sans les filtres, et le masque filtrant
    Layer bare = l;
    auto without = std::make_shared<SmartObject>(sm);
    without->filters.clear();
    bare.smart = std::move(without);
    renderSmartObject(bare);
    const int depth = sampleDepth(color.format.sample);
    const Rect content = contentBounds(bare);
    if (content.empty() && !sm.filterMask) return true; // un masque se garde sans pixel à filtrer, même d'une seule valeur
    EffectItem e;
    e.id = placed;
    e.depth = static_cast<uint32_t>(depth);
    e.rect = content.united(out.doc.bounds());
    const std::vector<Bytes> planes = takePlanes(bare.pixels, color, e.rect.translated(-bare.x, -bare.y));
    e.slots.resize(26);
    for (size_t c = 0; c < planes.size(); ++c) {
        const size_t slot = c + 1 == planes.size() ? 25 : c;
        if (slot < e.slots.size()) e.slots[slot] = encodePlane(planes[c], e.rect, depth);
    }
    LayerMask white(255);
    const LayerMask& mask = sm.filterMask ? *sm.filterMask : white;
    Rect area = maskBounds(mask.pixels).translated(mask.x, mask.y);
    area = area.empty() ? out.doc.bounds() : area.united(out.doc.bounds());
    e.mask = std::pair(area, encodePlane(takeMask(mask.pixels, area.translated(-mask.x, -mask.y), depth), area, depth));
    Writer section;
    const Bytes body = effectSection(e);
    section.u64(body.size());
    section.bytes(body);
    section.pad(4);
    state.effects.insert(state.effects.end(), section.out.begin(), section.out.end());
    keepPlain(out, state, l, sm, planes, e.rect);
    return true;
}

const TileBuffer* smartPixels(const Export& out, const Layer& l, int& x, int& y)
{
    if (!out.smart) return nullptr;
    const auto at = out.smart->plain.find(l.uid);
    if (at == out.smart->plain.end()) return nullptr;
    x = std::get<1>(at->second), y = std::get<2>(at->second);
    return &std::get<0>(at->second);
}

void finishSmart(Export& out)
{
    if (!out.smart) out.smart = std::make_shared<SmartState>(out);
    SmartState& state = *out.smart;
    bool placed = false;
    std::vector<Block> blocks;
    for (Block& b : out.globals) {
        if (holds(kLinkKeys, b.key)) {
            // Les contenus que plus rien ne montre s'en vont ; ce qui est illisible reste
            Bytes kept;
            for (const LinkedRecord& r : linkedRecords(*b.data)) {
                if (state.prune && !r.uuid.empty() && !state.used.contains(r.uuid)) continue;
                if (b.key == "lnkE" && r.legacyCopy) {
                    const auto current = linkedRecord(r.uuid, r.name, r.data, true);
                    kept.insert(kept.end(), current.begin(), current.end());
                } else kept.insert(kept.end(), r.raw.begin(), r.raw.end());
            }
            if (b.key == "lnkE" && !state.links.empty()) {
                kept.insert(kept.end(), state.links.begin(), state.links.end());
                state.links.clear();
            }
            if (b.key == "lnk2" && !state.records.empty()) {
                kept.insert(kept.end(), state.records.begin(), state.records.end());
                state.records.clear();
            }
            if (kept == *b.data) blocks.push_back(std::move(b));
            else if (!kept.empty()) blocks.push_back({b.sig, b.key, share(std::move(kept))});
            continue;
        }
        if (holds(kEffectKeys, b.key)) {
            std::vector<EffectItem> items;
            try {
                items = effectItems(*b.data);
            } catch (const PsdError&) {
                blocks.push_back(std::move(b));
                continue;
            }
            const bool all = !state.prune || std::all_of(items.begin(), items.end(), [&](const EffectItem& e) { return state.keptEffects.contains(e.id); });
            if (all && state.effects.empty()) {
                blocks.push_back(std::move(b));
                continue;
            }
            Writer w;
            w.u32(3);
            for (const EffectItem& e : items) {
                if (state.prune && !state.keptEffects.contains(e.id)) continue;
                w.u64(e.raw.size());
                w.bytes(e.raw);
                w.pad(4);
            }
            if (!placed) w.bytes(state.effects), state.effects.clear();
            placed = true;
            if (w.out.size() > 4) blocks.push_back({b.sig, b.key, share(std::move(w.out))});
            continue;
        }
        blocks.push_back(std::move(b));
    }
    if (!state.links.empty()) blocks.push_back({"8BIM", "lnkE", share(std::move(state.links))});
    if (!state.records.empty()) blocks.push_back({"8BIM", "lnk2", share(std::move(state.records))});
    if (!state.effects.empty()) {
        Writer w;
        w.u32(3);
        w.bytes(state.effects);
        blocks.push_back({"8BIM", "FEid", share(std::move(w.out))});
        if (!findBlock(blocks, "FMsk")) blocks.push_back({"8BIM", "FMsk", share(Bytes{0, 0, 255, 255, 0, 0, 0, 0, 0, 0, 0, 50})});
    }
    out.globals = std::move(blocks);
}

} // namespace img::psd

namespace img {

namespace {
bool nestedPast(const Document& doc, int depth, std::set<std::pair<const Document*, int>>& seen)
{
    for (const Layer& l : doc.layers()) {
        if (!l.smart || !l.smart->contents || l.smart->linked()) continue;
        if (depth >= psd::kMaxNesting) return true; // writeSmart le refuse à cette profondeur
        // Les instances partagent leur contenu : il n'est regardé qu'une fois par profondeur
        if (seen.emplace(l.smart->contents.get(), depth).second && nestedPast(*l.smart->contents, depth + 1, seen)) return true;
    }
    return false;
}
} // namespace

bool psdFlattensNested(const Document& doc)
{
    std::set<std::pair<const Document*, int>> seen;
    return nestedPast(doc, 0, seen);
}

bool holdsVideo(const Document& doc) { return std::ranges::any_of(doc.layers(), isVideo); }

static bool videoInside(const Document& doc, int depth, std::set<std::pair<const Document*, int>>& seen)
{
    return depth < psd::kMaxNesting && std::ranges::any_of(doc.layers(), [&](const Layer& l) {
        return l.smart && l.smart->contents && !l.smart->linked() && seen.emplace(l.smart->contents.get(), depth).second &&
               (holdsVideo(*l.smart->contents) || videoInside(*l.smart->contents, depth + 1, seen));
    });
}
bool contentsHoldVideo(const Document& doc)
{
    std::set<std::pair<const Document*, int>> seen;
    return videoInside(doc, 0, seen);
}

} // namespace img

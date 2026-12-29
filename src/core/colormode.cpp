#include "colormode.h"

#include "colormanage.h"
#include "effects.h"
#include "dynamicmask.h"
#include "layermask.h"
#include "parallel.h"

#include <vector>
#include <span>
#include <numeric>
#include <array>
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <utility>

namespace img {

namespace {
using Vec3 = std::array<float, 3>;
float unit(float v) { return v > 0.f ? (v < 1.f ? v : 1.f) : 0.f; }
uint8_t to8(float v) { return static_cast<uint8_t>(unit(v) * 255.f + 0.5f); }

ColorMode modeOf(IccSpace s) { return s == IccSpace::Gray ? ColorMode::Grayscale : s == IccSpace::Cmyk ? ColorMode::Cmyk : s == IccSpace::Lab ? ColorMode::Lab : ColorMode::Rgb; }

// Une couleur d'un modèle à l'autre, encres exactes comprises : celles qu'elle a sont converties telles quelles, et un
// document CMJN en donne à chacune (PhotoCraft convert_color)
struct Converted {
    Vec3 color{};
    std::optional<ExactInks::Cmyk> inks;
};
using ColorMap = std::function<Converted(const Vec3&, const ExactInks::Cmyk* held)>;

Converted convertInk(const Vec3& color, const ExactInks::Cmyk* held, const DocumentColor& from, const DocumentColor& to, const PixelMap& map)
{
    if (!held && to.format.mode != ColorMode::Cmyk) return {convertColor(color, from, to, map), {}};
    float in[5] = {}, out[5] = {}; // quatre encres et l'opacité
    if (held && from.format.mode == ColorMode::Cmyk) std::copy(held->begin(), held->end(), in);
    else {
        std::array<float, 4> v{color[0], color[1], color[2], 1.f};
        if (linearLight(from.format))
            for (size_t i = 0; i < 3; ++i) v[i] = srgbToLinear(v[i]);
        pixelFromRgba(from.format, v, in, from.cmyk.get());
    }
    map(in, out);
    out[to.format.colors()] = 1.f;
    const auto v = pixelToRgba(to.format, out, to.cmyk.get());
    Converted c;
    for (size_t i = 0; i < 3; ++i) c.color[i] = unit(linearLight(to.format) ? linearToSrgb(unit(v[i])) : v[i]);
    if (to.format.mode == ColorMode::Cmyk) c.inks = {unit(out[0]), unit(out[1]), unit(out[2]), unit(out[3])};
    return c;
}
// Des couleurs qui partagent leur liste d'encres : elle est refaite avec elles
void mapInked(std::initializer_list<Vec3*> colors, std::vector<std::pair<float, Vec3>>* stops, ExactInks& inks, const ColorMap& m)
{
    ExactInks next;
    const auto change = [&](Vec3& c) {
        const Converted to = m(c, inks.find(c));
        c = to.inks ? next.add(to.color, *to.inks) : to.color;
    };
    for (Vec3* c : colors) change(*c);
    if (stops)
        for (auto& s : *stops) change(s.second);
    inks = std::move(next);
}
void mapFill(FillContent& f, const ColorMap& m) { mapInked({&f.color}, &f.stops, f.inks, m); }
using TextMap = std::function<void(CharStyle&)>;
void mapText(TextContent& t, const TextMap& m)
{
    m(t);
    for (CharRun& r : t.runs) m(r.style);
}
void mapLayer(Layer& l, const ColorMap& m, const TextMap& text)
{
    if (l.fill) {
        auto f = std::make_shared<FillContent>(*l.fill);
        mapFill(*f, m);
        l.fill = std::move(f);
    }
    if (l.stroke) mapInked({&l.stroke->color}, nullptr, l.stroke->inks, m);
    if (l.text) {
        auto t = std::make_shared<TextContent>(*l.text);
        mapText(*t, text);
        l.text = std::move(t);
    }
    if (l.style) {
        auto s = std::make_shared<LayerStyle>(*l.style);
        for (Effect& e : s->items) {
            mapInked({&e.color, &e.shadowColor}, nullptr, e.inks, m);
            mapFill(e.gradient, m);
        }
        l.style = std::move(s);
    }
}
void mapColors(Document& doc, const DocumentColor& to, const PixelMap& map)
{
    const DocumentColor from = doc.color;
    const ColorMap m = [&](const Vec3& c, const ExactInks::Cmyk* held) { return convertInk(c, held, from, to, map); };
    const TextMap text = [&](CharStyle& c) {
        const Converted k = m(c.color, c.exactInks());
        c.color = k.color;
        c.inks.reset();
        if (k.inks) c.setInks(*k.inks);
    };
    // Un plan de travail et un comptage ne gardent leurs valeurs au-delà du blanc que dans un document RVB 32 bits
    if (!linearLight(to.format) || to.format.mode != ColorMode::Rgb) {
        for (int i = 0; i < doc.layerCount(); ++i)
            if (auto& board = doc.layer(i).artboard) board->color.light.reset();
        for (CountGroup& g : doc.countGroups) g.color.light.reset();
    }
    for (int i = 0; i < doc.layerCount(); ++i) mapLayer(doc.layer(i), m, text);
    for (auto* list : {&doc.textStyles.character, &doc.textStyles.paragraph})
        for (TextStyle& s : *list)
            if (s.chars.fields & CharPatch::Color) text(s.chars.value);
    if (doc.textStyles.basic.chars.fields & CharPatch::Color) text(doc.textStyles.basic.chars.value);
}

// Masques et couches alpha à la profondeur du document
void fitMasks(Document& doc)
{
    const bool gray = grayOnly(doc.color); // plus de teinte à lire
    for (int i = 0; i < doc.layerCount(); ++i)
    {
        Layer& l = doc.layer(i);
        if (l.mask) l.mask->each([&](LayerMask& m) {
            fitCoverage(m.pixels, doc.color.format.sample);
            if (gray && m.dynamic && m.dynamic->kind == DynamicMask::Kind::Hue) paintedMask(m);
        });
        fitFilterMask(l, doc.color.format.sample);
    }
    for (AlphaChannel& c : doc.channels) fitCoverage(c.plane.pixels, doc.color.format.sample);
}

// Pixels et couleurs de tous les calques, d'un format à l'autre ; le document prend to
// Les images des calques vidéo suivent le document (PhotoCraft for_each_surface)
void videoFrames(Document& doc, const std::function<void(Plane&)>& change)
{
    if (std::none_of(doc.layers().begin(), doc.layers().end(), [](const Layer& l) { return l.video != nullptr; })) return;
    std::vector<Layer> layers = doc.layers();
    mapVideoFrames(layers, doc.color, change);
    for (int i = 0; i < doc.layerCount(); ++i) doc.layer(i).video = layers[static_cast<size_t>(i)].video;
}

void convertAll(Document& doc, const DocumentColor& to, const PixelMap& map)
{
    const DocumentColor from = doc.color;
    freezeChannelCurves(doc, to.format.mode);
    for (int i = 0; i < doc.layerCount(); ++i)
        if (Layer& l = doc.layer(i); l.hasPixels()) convertNative(l.pixels, from, to, map);
    videoFrames(doc, [&](Plane& p) { convertNative(p.pixels, from, to, map); });
    std::vector<std::pair<int, Plane>> renderings; // pixels rendus d'un remplissage : ils suivent, avec ses nouvelles couleurs
    for (int i = 0; i < doc.layerCount(); ++i)
        if (const Layer& l = doc.layer(i); l.showsFillRendering()) {
            renderings.emplace_back(i, l.fillRendering->pixels);
            TileBuffer& pixels = renderings.back().second.pixels;
            convertNative(pixels, from, to, map);
            pixels.setColor(to.format.plainRgb8() ? nullptr : std::make_shared<const DocumentColor>(to));
        }
    mapColors(doc, to, map);
    for (auto& [i, pixels] : renderings)
        doc.layer(i).fillRendering = std::make_shared<const Layer::FillRendering>(Layer::FillRendering{doc.layer(i).fill, std::move(pixels)});
    doc.color = to;
    fitMasks(doc);
}

// Un document d'un seul calque dont les pixels sont l'image même : ses valeurs exactes servent
const Layer* plainLayer(const Document& doc)
{
    if (doc.layerCount() != 1 || doc.color.format.mode == ColorMode::Multichannel) return nullptr;
    const Layer& l = doc.layer(0);
    const bool plain = l.hasPixels() && l.visible && l.opacity == 255 && l.fillOpacity == 255 && l.blend == BlendMode::Normal && !l.mask && !l.vmask &&
                       !l.stroke && !(l.style && l.style->active()) && l.advanced.isDefault();
    return plain ? &l : nullptr;
}

// Valeurs du document aplati sur blanc, dans son format (sans alpha)
std::vector<float> flatNative(const Document& doc)
{
    const DocumentColor& c = doc.color;
    const auto n = static_cast<size_t>(c.format.colors()), count = static_cast<size_t>(doc.width()) * static_cast<size_t>(doc.height());
    std::vector<float> out(count * n);
    float white[5] = {};
    nativePixel(c, {255, 255, 255, 255}, white);
    if (const Layer* l = plainLayer(doc)) {
        std::vector<float> px(count * (n + 1));
        readNative(l->pixels, c, doc.bounds().translated(-l->x, -l->y), px.data());
        for (size_t i = 0; i < count; ++i) {
            const float* p = &px[i * (n + 1)];
            for (size_t k = 0; k < n; ++k) out[i * n + k] = p[k] * p[n] + white[k] * (1.f - p[n]);
        }
        return out;
    }
    std::vector<uint8_t> px(count * 4);
    doc.composite(doc.bounds(), px.data(), static_cast<std::ptrdiff_t>(doc.width()) * 4);
    for (size_t i = 0; i < count; ++i) {
        const uint8_t* p = &px[i * 4];
        const auto over = [p](int k) { return static_cast<uint8_t>(p[k] + 255 - p[3]); };
        float v[5];
        nativePixel(c, {over(0), over(1), over(2), 255}, v);
        std::copy_n(v, n, &out[i * n]);
    }
    return out;
}

// Remplace la pile par un calque 8 bits de ces pixels (droits), dans le mode mode ; les masques du document d'avant partent
void singleLayer(Document& doc, ColorMode mode, const std::vector<RgbaF>& px, const std::string& name, bool background)
{
    Layer l;
    l.name = name;
    l.background = background;
    doc.color.format = {mode, SampleType::U8};
    doc.color.table.reset();
    doc.color.indices.reset();
    doc.color.duotone.reset();
    std::vector<uint8_t> row(static_cast<size_t>(doc.width()) * 4);
    for (int y = 0; y < doc.height(); ++y) {
        if (y % 64 == 0) cancellationPoint();
        for (size_t x = 0; x < static_cast<size_t>(doc.width()); ++x) {
            const RgbaF& p = px[static_cast<size_t>(y) * static_cast<size_t>(doc.width()) + x];
            const uint8_t a = to8(p[3]);
            for (size_t k = 0; k < 3; ++k) row[x * 4 + k] = static_cast<uint8_t>((to8(p[k]) * a + 127) / 255);
            row[x * 4 + 3] = a;
        }
        l.pixels.writeRect({0, y, doc.width(), 1}, row.data(), static_cast<std::ptrdiff_t>(row.size()));
    }
    settle(l.pixels, nullptr, doc.color);
    std::vector<Layer> stack;
    stack.push_back(std::move(l));
    doc.restore(std::move(stack), 0, doc.selection());
    std::erase_if(doc.channels, [](const AlphaChannel& c) { return c.quickMask; });
}

// Une pile d'un arrière-plan aux valeurs du format to (sans alpha), opaque
void singleNative(Document& doc, const DocumentColor& to, const std::vector<float>& values, const std::string& name)
{
    const auto n = static_cast<size_t>(to.format.colors()), w = static_cast<size_t>(doc.width());
    Layer l;
    l.name = name;
    l.background = true;
    std::vector<float> rows;
    for (int y = 0; y < doc.height(); y += kTile) {
        const int h = std::min(kTile, doc.height() - y);
        rows.resize(w * static_cast<size_t>(h) * (n + 1));
        for (size_t i = 0; i < w * static_cast<size_t>(h); ++i) {
            std::copy_n(&values[(static_cast<size_t>(y) * w + i) * n], n, &rows[i * (n + 1)]);
            rows[i * (n + 1) + n] = 1.f;
        }
        writeNative(l.pixels, to, {0, y, doc.width(), h}, rows.data());
    }
    if (to.format.plainRgb8()) { // les pixels 8 bits suffisent
        std::vector<std::pair<uint64_t, std::shared_ptr<Tile>>> tiles;
        for (const auto& [key, t] : l.pixels.tiles()) {
            auto copy = std::make_shared<Tile>();
            copy->px = openTile(t)->px;
            tiles.emplace_back(key, std::move(copy));
        }
        for (auto& [key, t] : tiles) l.pixels.setTile(tileKeyX(key), tileKeyY(key), std::move(t));
    }
    doc.color = to;
    std::vector<Layer> stack;
    stack.push_back(std::move(l));
    doc.restore(std::move(stack), 0, doc.selection());
    std::erase_if(doc.channels, [](const AlphaChannel& c) { return c.quickMask; });
    fitMasks(doc);
}

// kind : fonction de la sorte de réglage et de « dans un groupe »
template <class F> bool anyAdjustment(const Document& doc, const F& kind)
{
    for (const Layer& l : doc.layers())
        if (l.adjustment && kind(l.adjustment->kind, l.depth > 0)) return true;
    return false;
}
template <class F> void removeAdjustments(Document& doc, const F& kind)
{
    for (int i = doc.layerCount() - 1; i >= 0; --i) {
        if (const Layer& l = doc.layer(i); !l.adjustment || !kind(l.adjustment->kind, l.depth > 0)) continue;
        if (doc.layerCount() == 1) doc.addLayer(doc.layer(i).name); // la pile garde un calque
        doc.removeLayer(i);
    }
}
// Les sortes que Photoshop jette en passant à ce mode, y compris certaines qu'on peut y créer ensuite (PhotoCraft #28454)
bool discards(LossyMode to, Adjustment::Kind k)
{
    using K = Adjustment::Kind;
    const bool gray = to == LossyMode::Grayscale, cmyk = to == LossyMode::Cmyk, lab = to == LossyMode::Lab, bits32 = to == LossyMode::Bits32;
    switch (k) {
    case K::Vibrance:
    case K::ClarityDehaze: return true;
    case K::HueSaturation:
    case K::BlackWhite:
    case K::ChannelMixer:
    case K::ColorLookup: return !bits32;
    case K::ColorBalance:
    case K::SelectiveColor: return gray || lab;
    case K::Levels:
    case K::Curves:
    case K::Exposure: return cmyk || lab;
    case K::PhotoFilter: return gray;
    case K::Invert:
    case K::Posterize:
    case K::Threshold:
    case K::GradientMap: return bits32;
    default: return false;
    }
}
auto discardedBy(LossyMode to)
{
    return [to](Adjustment::Kind k, bool grouped) { return grouped ? k == Adjustment::Kind::Vibrance : discards(to, k); };
}
bool isColorAdjustment(Adjustment::Kind k, bool)
{
    using K = Adjustment::Kind;
    return k == K::HueSaturation || k == K::ColorBalance || k == K::Vibrance || k == K::BlackWhite;
}

// Le calque actif supprimé n'en rend aucun autre actif, que le Pinceau de réglage peindrait : le groupe qui le contenait,
// ou rien (PhotoCraft #28451)
template <class F> void discardAdjustments(Document& doc, const F& kind)
{
    const Layer* active = doc.activeLayer();
    const uint64_t uid = active ? active->uid : 0;
    const int parent = active ? doc.parentOf(doc.active()) : -1;
    const uint64_t group = parent >= 0 ? doc.layer(parent).uid : 0;
    const auto at = [&](uint64_t wanted) {
        for (int i = 0; i < doc.layerCount(); ++i)
            if (doc.layer(i).uid == wanted) return i;
        return -1;
    };
    removeAdjustments(doc, kind);
    if (!uid) return doc.deselectLayers();
    if (const int i = at(uid); i >= 0) doc.setActive(i);
    else if (const int g = group ? at(group) : -1; g >= 0) doc.setActive(g);
    else doc.deselectLayers();
}

// Passage en 32 bits sans aplatir (PhotoCraft) : ce que change un réglage visible que ce mode ne garde pas est fusionné avec
// lui, dans le calque du bas s'il est de pixels, sinon dans un calque merged
void mergeForFloat(Document& doc, const std::string& merged)
{
    const auto lost = discardedBy(LossyMode::Bits32);
    int top = -1;
    for (int i = 0; i < doc.layerCount(); ++i)
        if (const Layer& l = doc.layer(i); l.adjustment && lost(l.adjustment->kind, l.depth > 0) && doc.shown(i)) top = i;
    if (top < 0) return;
    while (doc.parentOf(top) >= 0) top = doc.parentOf(top); // son groupe part avec lui
    while (top + 1 < doc.layerCount() && doc.layer(top + 1).clipped) ++top;
    Document under = doc;
    std::vector<Layer> below(doc.layers().begin(), doc.layers().begin() + top + 1), above(doc.layers().begin() + top + 1, doc.layers().end());
    under.restore(below, 0);
    Layer flat;
    flat.name = merged;
    if (const Layer& b = below.front(); b.visible && b.hasPixels()) {
        flat.uid = b.uid;
        flat.name = b.name;
        flat.locks = b.locks;
        flat.color = b.color;
        flat.link = b.link;
        flat.background = b.background;
    }
    std::vector<uint8_t> px(static_cast<size_t>(doc.width()) * kTile * 4);
    for (int y = 0; y < doc.height(); y += kTile) {
        const Rect r{0, y, doc.width(), std::min(kTile, doc.height() - y)};
        under.composite(r, px.data(), static_cast<std::ptrdiff_t>(doc.width()) * 4);
        flat.pixels.writeRect(r, px.data(), static_cast<std::ptrdiff_t>(doc.width()) * 4);
    }
    std::vector<Layer> stack;
    for (Layer& l : below)
        if (!l.visible && l.depth == 0 && l.hasPixels()) stack.push_back(std::move(l)); // les calques masqués restent
    stack.insert(stack.begin() + (!stack.empty() && stack.front().background ? 1 : 0), std::move(flat));
    const int at = static_cast<int>(stack.size()) - 1;
    const int active = doc.active() > top ? at + doc.active() - top : at;
    for (Layer& l : above) stack.push_back(std::move(l));
    doc.restore(std::move(stack), active, doc.selection());
}

ColorMode targetMode(ColorMode m) { return m == ColorMode::Grayscale || m == ColorMode::Cmyk || m == ColorMode::Lab ? m : ColorMode::Rgb; }
// L'entrée notée d'un pixel vide : jamais l'entrée transparente, qui est celle d'un pixel que la table seule cache
uint8_t noEntry(int transparent) { return transparent == 0 ? 1 : 0; }

} // namespace

// ---------------------------------------------------------------- aplatissement

std::vector<RgbaF> flattenedPixels(const Document& doc)
{
    const DocumentColor& c = doc.color;
    const size_t count = static_cast<size_t>(doc.width()) * static_cast<size_t>(doc.height());
    std::vector<RgbaF> out(count);
    if (const Layer* l = plainLayer(doc); l && !c.format.plainRgb8()) {
        const auto n = static_cast<size_t>(c.format.channels());
        std::vector<float> px(count * n);
        readNative(l->pixels, c, doc.bounds().translated(-l->x, -l->y), px.data());
        for (size_t i = 0; i < count; ++i) {
            out[i] = pixelToRgba(c.format, &px[i * n], c.cmyk.get());
            if (linearLight(c.format))
                for (size_t k = 0; k < 3; ++k) out[i][k] = linearToSrgb(unit(out[i][k]));
        }
    } else {
        std::vector<uint8_t> px(count * 4);
        doc.composite(doc.bounds(), px.data(), static_cast<std::ptrdiff_t>(doc.width()) * 4);
        for (size_t i = 0; i < count; ++i) {
            const uint8_t* p = &px[i * 4];
            const int a = p[3];
            for (size_t k = 0; k < 3; ++k) out[i][k] = a ? static_cast<float>(std::min(255, (p[k] * 255 + a / 2) / a)) / 255.f : 0.f;
            out[i][3] = static_cast<float>(a) / 255.f;
        }
    }
    if (c.format.mode == ColorMode::Duotone && c.duotone && !c.duotone->inks.empty()) // l'image aplatie porte les encres
        for (RgbaF& p : out) {
            const Vec3 v = c.duotone->render(p[0]);
            p = {v[0], v[1], v[2], p[3]};
        }
    return out;
}

void flattenNative(Document& doc, const std::string& background)
{
    if (doc.color.format.plainRgb8()) {
        doc.flatten(background);
        return;
    }
    singleNative(doc, doc.color, flatNative(doc), background);
}

// ---------------------------------------------------------------- mode et profil

namespace {
constexpr uint8_t kIndexLocks = LockTransparency | LockPosition | LockAutoNest;
} // namespace

bool isIndexLayer(const Document& doc, int layer)
{
    return doc.color.format.mode == ColorMode::Indexed && doc.color.table && doc.color.table->transparent >= 0 && layer >= 0 && layer < doc.layerCount() &&
           (doc.layer(layer).locks & kIndexLocks) == kIndexLocks;
}

// Hors des Couleurs indexées, il redevient un calque ordinaire
static void freeIndexLayer(Document& doc)
{
    for (int i = 0; i < doc.layerCount(); ++i)
        if (isIndexLayer(doc, i)) doc.layer(i).locks &= static_cast<uint8_t>(~kIndexLocks);
}

bool convertToProfile(Document& doc, const IccProfilePtr& profile, const ConvertOptions& o)
{
    if (!profile || !profile->isOutputCapable() || profile->space() == IccSpace::Other) return false;
    const DocumentColor from = doc.color;
    DocumentColor to;
    to.format = {modeOf(profile->space()), from.format.sample};
    // Les documents 32 bits RVB et gris sont en lumière linéaire : leur profil aussi
    const IccProfilePtr dst = linearLight(to.format) ? linearVariant(profile) : profile;
    if (!dst) return false;
    to.setProfile(dst);

    const bool inks = from.format.mode == ColorMode::Duotone && from.duotone && !from.duotone->inks.empty() && (o.printed || to.format.mode != ColorMode::Grayscale);
    const ColorTransformPtr t = ColorTransform::make(inks ? IccProfile::builtin("srgb") : documentProfile(from), dst, o.intent, o.blackPoint);
    if (!t) return false;
    const bool exact = from.format.sample == SampleType::F32; // sans borne : les tons au-dessus du blanc restent
    freeIndexLayer(doc);
    const auto run = [t, exact](const float* in, float* out) { exact ? t->exact(in, out) : t->fast(in, out); };
    if (inks) {
        // La bichromie devient d'abord les couleurs sRVB de ses encres, à la profondeur du document
        convertAll(doc, to, [d = from.duotone, s = from.format.sample, run](const float* in, float* out) {
            const Vec3 c = d->render(in[0]);
            uint8_t bytes[12];
            float v[3];
            for (int k = 0; k < 3; ++k) {
                writeSample(bytes, s, k, c[static_cast<size_t>(k)]);
                v[k] = readSample(bytes, s, k);
            }
            run(v, out);
        });
    } else if (o.dither && from.format.sample == SampleType::U8 && !(from.profile && from.profile->bytes() == dst->bytes()) && from.format.mode != ColorMode::Duotone) {
        freezeChannelCurves(doc, to.format.mode);
        for (int i = 0; i < doc.layerCount(); ++i)
            if (Layer& l = doc.layer(i); l.hasPixels()) convertDithered(l.pixels, from, to, *t, l.x, l.y);
        videoFrames(doc, [&](Plane& p) { convertDithered(p.pixels, from, to, *t, p.x, p.y); });
        mapColors(doc, to, run);
        doc.color = to;
    } else convertAll(doc, to, run);
    return true;
}

bool convertLayers(std::vector<Layer>& layers, std::pair<int, int> size, const DocumentColor& from, const DocumentColor& to)
{
    const auto layered = [](const DocumentColor& c) {
        const ColorMode m = c.format.mode;
        return m == ColorMode::Rgb || m == ColorMode::Grayscale || m == ColorMode::Cmyk || m == ColorMode::Lab;
    };
    if (!layered(from) || !layered(to)) return false;
    const IccProfilePtr wanted = documentProfile(to);
    if (from.format == to.format && sameColors(documentProfile(from), wanted)) return true;
    Document work(size.first, size.second);
    work.color = from;
    work.restore(layers, static_cast<int>(layers.size()) - 1, {}, false);
    const auto depth = [&] {
        if (work.color.format.sample != to.format.sample) convertDepth(work, to.format.sample, false, "", layers.back().name);
    };
    // Vers une profondeur plus grande, et depuis les 32 bits (en lumière linéaire), la profondeur change d'abord : le profil se
    // convertit à la précision la plus fine
    const bool first = from.format.sample == SampleType::F32 || sampleBytes(to.format.sample) > sampleBytes(from.format.sample);
    if (first) depth();
    if (work.color.format.mode != to.format.mode || !sameColors(documentProfile(work.color), wanted))
        if (!convertToProfile(work, wanted, {colorSettings().intent, colorSettings().blackPoint, false})) return false;
    if (!first) depth();
    layers = work.layers();
    return true;
}

bool hasColorAdjustments(const Document& doc) { return anyAdjustment(doc, isColorAdjustment); }
void discardColorAdjustments(Document& doc) { removeAdjustments(doc, isColorAdjustment); }

bool losesAdjustments(const Document& doc, LossyMode to)
{
    return doc.color.format == PixelFormat{ColorMode::Rgb, SampleType::U8} && anyAdjustment(doc, discardedBy(to));
}

bool convertMode(Document& doc, ColorMode wanted, bool flatten, const std::string& background, bool dither)
{
    const ColorMode mode = targetMode(wanted), from = doc.color.format.mode;
    if (from == mode) {
        if (mode == ColorMode::Rgb || !flatten) return false;
        flattenNative(doc, background);
        return true;
    }
    if (from == ColorMode::Multichannel) {
        std::vector<AlphaChannel> inks, others;
        for (AlphaChannel& c : doc.channels) (c.spot ? inks : others).push_back(c);
        DocumentColor to;
        to.format = {mode, doc.color.format.sample};
        const auto n = static_cast<size_t>(to.format.colors());
        // Autant d'encres que de couches : elles redeviennent les couches de couleur ; sinon, l'image imprimée
        const bool channels = inks.size() == n;
        std::vector<float> v(static_cast<size_t>(doc.width()) * static_cast<size_t>(doc.height()) * n);
        if (channels) {
            std::vector<float> row(static_cast<size_t>(doc.width()));
            for (size_t k = 0; k < n; ++k)
                for (int y = 0; y < doc.height(); ++y) {
                    readMaskRow(inks[k].plane, 0, y, doc.width(), row.data());
                    for (size_t x = 0; x < row.size(); ++x) {
                        const float d = row[x];
                        v[(static_cast<size_t>(y) * row.size() + x) * n + k] = mode == ColorMode::Cmyk ? d : 1.f - d;
                    }
                }
        } else {
            doc.channels = inks; // les encres seules impriment
            const std::vector<RgbaF> px = flattenedPixels(doc);
            for (size_t i = 0; i < px.size(); ++i) {
                float o[5];
                pixelFromRgba(to.format, {px[i][0], px[i][1], px[i][2], 1.f}, o);
                std::copy_n(o, n, &v[i * n]);
            }
        }
        doc.channels = others;
        singleNative(doc, to, v, background);
        return true;
    }
    if (from == ColorMode::Indexed && mode == ColorMode::Rgb && (!doc.color.profile || embeddedProfile(doc.color))) {
        freeIndexLayer(doc);
        doc.color.format.mode = ColorMode::Rgb; // les pixels sont déjà en RVB : rien ne change
        doc.color.table.reset();
        doc.color.indices.reset();
        return true;
    }
    Document work = doc;
    if (mode != ColorMode::Rgb) { // un passage en RVB n'aplatit ni ne jette rien
        const LossyMode to = mode == ColorMode::Grayscale ? LossyMode::Grayscale : mode == ColorMode::Cmyk ? LossyMode::Cmyk : LossyMode::Lab;
        if (flatten) flattenNative(work, background);
        else if (losesAdjustments(work, to)) discardAdjustments(work, discardedBy(to));
    }
    // Image › Mode › Niveaux de gris prend les couleurs imprimées d'une bichromie (PhotoCraft #29017) ; Convertir en profil et
    // l'ouverture d'un fichier gardent le gris sous les encres
    if (!convertToProfile(work, workingProfile(mode), {colorSettings().intent, colorSettings().blackPoint, dither && from == ColorMode::Rgb && mode == ColorMode::Grayscale, true})) return false;
    doc = std::move(work);
    return true;
}

bool convertDepth(Document& doc, SampleType depth, bool flatten, const std::string& background, const std::string& merged, bool discard)
{
    if (doc.color.format.sample == depth) return false;
    if (depth == SampleType::F32 && losesAdjustments(doc, LossyMode::Bits32)) {
        const auto lost = discardedBy(LossyMode::Bits32);
        if (flatten) flattenNative(doc, background);
        else if (discard) discardAdjustments(doc, [&](Adjustment::Kind k, bool grouped) { return !grouped && lost(k, grouped); });
        // Sans choix, tous ; après OK, la seule Vibrance d'un groupe, pas mesurée
        if (losesAdjustments(doc, LossyMode::Bits32)) {
            mergeForFloat(doc, merged);
            removeAdjustments(doc, lost);
        }
    }
    const DocumentColor from = doc.color;
    DocumentColor to = from;
    to.format.sample = depth;
    const int n = from.format.colors();
    const bool gray = n == 1;
    const bool toLinear = !linearLight(from.format) && linearLight(to.format), fromLinear = linearLight(from.format) && !linearLight(to.format);
    PixelMap map = [n](const float* in, float* out) { std::copy_n(in, n, out); };
    const IccProfilePtr own = embeddedProfile(from), srgb = IccProfile::builtin("srgb"), linear = IccProfile::builtin("linear-srgb");
    if (toLinear) { // PhotoCraft : les documents 32 bits RVB et gris sont en lumière linéaire, leur profil aussi
        const auto decode = [](const float* in, float* out) {
            for (int k = 0; k < 3; ++k) out[k] = srgbToLinear(in[k]);
        };
        const auto through = [](const ColorTransformPtr& t) { return [t](const float* in, float* out) { t->fast(in, out); }; };
        if (gray) {
            static const IccProfilePtr named = withCurve(linearGray(), true, "Linear Grayscale Profile"); // nom de Photoshop
            to.setProfile(named);
            if (!own) map = [](const float* in, float* out) { out[0] = std::pow(std::max(in[0], 0.f), 1.732f); };
            else if (!own->linear()) map = [own](const float* in, float* out) { out[0] = own->decode(0, std::max(in[0], 0.f)); };
            else to.profile = own;
        } else if (!own || sameColors(own, srgb)) {
            map = decode;
            static const IccProfilePtr named = withCurve(srgb, true, srgb->description() + " (Linear RGB Profile)");
            to.setProfile(named);
        } else if (own->matrixShaper() && own->linear()) {
        } else if (own->matrixShaper()) {
            to.setProfile(withCurve(own, true, own->description() + " (Linear RGB Profile)"));
            if (own->sameCurves())
                map = [own](const float* in, float* out) {
                    for (int k = 0; k < 3; ++k) out[k] = own->decode(0, std::max(in[k], 0.f));
                };
            else if (const auto t = ColorTransform::make(own, to.profile, RenderingIntent::RelativeColorimetric, false)) map = through(t);
            else map = decode;
        } else {
            to.setProfile(linear);
            const auto t = ColorTransform::make(own, linear, RenderingIntent::RelativeColorimetric, false);
            map = t ? PixelMap(through(t)) : PixelMap(decode);
        }
    } else if (fromLinear) {
        map = [n, gray](const float* in, float* out) {
            for (int k = 0; k < n; ++k) out[k] = unit(gray ? std::pow(std::max(in[k], 0.f), 1.f / 1.732f) : linearToSrgb(std::max(in[k], 0.f)));
        };
        if (gray) {
            // Le gris de travail et sa courbe ; sans courbe (profil à tables), celle de Dot Gain 20 % (PhotoCraft #16585)
            const IccProfilePtr dotGain = IccProfile::builtin("dot-gain-20-compat"), working = workingProfile(ColorMode::Grayscale);
            if (own && own->linear()) {
                const bool curve = working && working->space() == IccSpace::Gray && working->matrixShaper();
                to.setProfile(curve ? working : dotGain);
                if (curve && !sameColors(working, dotGain))
                    if (const auto t = ColorTransform::make(own, working, RenderingIntent::RelativeColorimetric, false))
                        map = [t](const float* in, float* out) {
                            t->exact(in, out);
                            out[0] = unit(out[0]);
                        };
            }
        } else if (own && sameColors(own, linear)) to.setProfile(srgb);
        else if (own && own->matrixShaper() && own->linear()) {
            std::string name = own->description();
            for (const std::string suffix : {" (Linear)", " (Linear RGB Profile)"})
                if (name.ends_with(suffix)) {
                    name.resize(name.size() - suffix.size());
                    break;
                }
            const IccProfilePtr encoded = withCurve(own, false, name + " (sRGB-encoded)"), p3 = IccProfile::builtin("display-p3");
            // Display P3 revient à lui-même ; tout autre RVB linéaire est converti dans l'espace de travail (PhotoCraft #16585)
            const IccProfilePtr working = workingProfile(ColorMode::Rgb);
            const auto t = sameColors(encoded, p3) ? nullptr : ColorTransform::make(own, working, RenderingIntent::RelativeColorimetric, false);
            if (t)
                map = [t](const float* in, float* out) {
                    t->exact(in, out);
                    for (int k = 0; k < 3; ++k) out[k] = unit(out[k]);
                };
            to.setProfile(t ? working : sameColors(encoded, p3) ? p3 : encoded);
        }
    }
    convertAll(doc, to, map);
    return true;
}

// ---------------------------------------------------------------- couleurs indexées

// Range les couleurs (toutes différentes) du blanc au noir, le rouge d'abord ; chaque pixel garde la sienne
static void whiteFirst(std::span<Rgb8> colors, std::vector<uint8_t>& entries)
{
    std::vector<size_t> order(colors.size());
    std::iota(order.begin(), order.end(), size_t{0});
    std::ranges::sort(order, [&](size_t a, size_t b) { return colors[a] > colors[b]; });
    std::array<uint8_t, 256> moved;
    std::iota(moved.begin(), moved.end(), uint8_t{0});
    const std::vector<Rgb8> before(colors.begin(), colors.end());
    for (size_t i = 0; i < order.size(); ++i) {
        colors[i] = before[order[i]];
        moved[order[i]] = static_cast<uint8_t>(i);
    }
    for (uint8_t& e : entries) e = moved[e];
}

bool convertToIndexed(Document& doc, const IndexedOptions& o, const std::string& index, const std::string& background, std::string* error)
{
    std::vector<RgbaF> px = flattenedPixels(doc);
    // En gris par défaut, la valeur du pixel passe dans l'espace RVB de travail, sinon l'image s'éclaircit (PhotoCraft #30433)
    IccProfilePtr rgb;
    std::optional<std::array<float, 3>> matte = o.matte;
    if (doc.color.format.mode == ColorMode::Grayscale) {
        const IccProfilePtr usual = IccProfile::builtin("dot-gain-20-compat"), own = documentProfile(doc.color), working = workingProfile(ColorMode::Grayscale);
        const bool measured = own && working && sameColors(working, usual) && sameColors(own, usual);
        if (const ColorTransformPtr t = measured ? ColorTransform::make(own, workingProfile(ColorMode::Rgb), colorSettings().intent, colorSettings().blackPoint) : nullptr) {
            const auto convert = [&t](auto& p) {
                const std::array<float, 3> gray{p[0], p[0], p[0]};
                std::array<float, 4> to{};
                t->exact(gray.data(), to.data());
                for (size_t k = 0; k < 3; ++k) p[k] = unit(to[k]);
            };
            for (RgbaF& p : px) convert(p);
            if (matte && o.documentMatte) convert(*matte);
            if (embeddedProfile(doc.color)) rgb = workingProfile(ColorMode::Rgb);
        }
    }
    bool clear = false;
    for (RgbaF& p : px) {
        const float a = p[3];
        if (matte && a < 1.f && (a > 0.f || !o.transparency)) {
            for (size_t k = 0; k < 3; ++k) p[k] = p[k] * a + (*matte)[k] * (1.f - a);
            p[3] = 1.f;
        } else if (!matte && !o.transparency) {
            // Sans cache, rien ne se mélange : à moitié opaque ou plus, un pixel garde sa couleur, sinon il est blanc (PhotoCraft #29061)
            if (a < 0.5f) p[0] = p[1] = p[2] = 1.f;
            p[3] = 1.f;
        }
        clear = clear || p[3] < 0.5f;
    }
    clear = clear && o.transparency;
    // Sans pixel transparent, il n'y a pas d'entrée transparente et tous les pixels sont pleins, comme ils le seraient à côté
    // d'un pixel transparent (PhotoCraft #29062, mesuré en 8 bits seulement)
    if (o.transparency && !clear && doc.color.format.sample == SampleType::U8)
        for (RgbaF& p : px) p[3] = 1.f;
    std::vector<Rgb8> pal = buildPalette(px, o.palette, clear ? std::max(o.colors - 1, 2) : o.colors, o.forced, error);
    if (pal.empty()) return false;
    if (o.palette == PaletteKind::Exact && clear && pal.size() >= 256) { // l'entrée transparente prend une place
        if (error) *error = "257";
        return false;
    }
    const int transparent = clear && pal.size() < 256 ? static_cast<int>(pal.size()) : -1;
    std::vector<uint8_t> entries = quantize(px, doc.width(), pal, o.dither, o.amount, transparent);
    // Du blanc au noir, une fois les couleurs choisies : à égale distance de deux entrées, un pixel prend la première de la liste
    // d'avant (PhotoCraft #27172). Uniforme garde son ordre là où il n'a pas été mesuré
    if (o.palette == PaletteKind::Web || (o.palette == PaletteKind::Uniform && o.colors >= 8 && !clear))
        whiteFirst(std::span(pal).first(pal.size()), entries);
    // Les couleurs imposées ouvrent la table d'une palette calculée, du blanc au noir elles aussi (PhotoCraft #29055)
    const bool computed = o.palette == PaletteKind::Exact || o.palette == PaletteKind::Perceptual || o.palette == PaletteKind::Selective || o.palette == PaletteKind::Adaptive;
    if (computed && (o.forced == ForcedColors::Primaries || o.forced == ForcedColors::Web))
        if (const size_t head = o.forced == ForcedColors::Web ? 216 : 8; pal.size() >= head) whiteFirst(std::span(pal).first(head), entries);
    if (transparent >= 0) {
        // L'entrée transparente s'ajoute après le choix des entrées : aucun pixel opaque ne la prend. Sa couleur est celle du cache,
        // blanche sans cache ; elle se voit partout où la transparence est ignorée (PhotoCraft #29063)
        const auto level = [&](size_t k) { return matte ? static_cast<uint8_t>(std::lround(unit((*matte)[k]) * 255.f)) : uint8_t{255}; };
        pal.push_back({level(0), level(1), level(2)});
    }
    singleLayer(doc, ColorMode::Indexed, px, transparent >= 0 ? index : background, transparent < 0);
    if (rgb) doc.color.setProfile(rgb);
    if (transparent >= 0 && o.palette == PaletteKind::Exact) doc.layer(0).locks = kIndexLocks;
    doc.color.table = std::make_shared<const ColorTable>(ColorTable{std::move(pal), transparent});
    if (transparent >= 0) std::ranges::replace(entries, static_cast<uint8_t>(transparent), noEntry(transparent)); // ces pixels étaient vides avant la table
    doc.color.indices = std::make_shared<const Mask>(Mask::fromBytes(doc.width(), doc.height(), entries.data(), doc.width()));
    return true;
}

namespace {

// Au-delà de la table : noir
Rgb8 shownEntry(const ColorTable& t, size_t i) { return i < t.colors.size() ? t.colors[i] : Rgb8{0, 0, 0}; }

// L'entrée la plus proche d'un pixel opaque, la première à égalité ; jamais l'entrée transparente, sauf si elle est seule (PhotoCraft #29063)
uint8_t nearestEntry(const ColorTable& t, const Rgb8& c)
{
    size_t entry = 0;
    int best = 1 << 30;
    for (size_t k = 0; k < t.colors.size(); ++k) {
        if (static_cast<int>(k) == t.transparent && t.colors.size() > 1) continue;
        int d = 0;
        for (size_t j = 0; j < 3; ++j) d += (t.colors[k][j] - c[j]) * (t.colors[k][j] - c[j]);
        if (d < best) best = d, entry = k;
    }
    return static_cast<uint8_t>(entry);
}

} // namespace

std::optional<Rgb8> opaqueEntry(const ColorTable& table, const Rgb8& c)
{
    if (table.colors.empty() || (table.colors.size() == 1 && table.transparent == 0)) return std::nullopt;
    return table.colors[nearestEntry(table, c)];
}

namespace {

Rgb8 straightRgb(const Rgba8& p)
{
    const auto v = [&](uint8_t c) { return static_cast<uint8_t>(std::min(255, (c * 255 + p.a / 2) / p.a)); };
    return p.a ? Rgb8{v(p.r), v(p.g), v(p.b)} : Rgb8{0, 0, 0};
}

uint32_t rgbKey(const Rgb8& c) { return static_cast<uint32_t>(c[0] << 16 | c[1] << 8 | c[2]); }

} // namespace

std::optional<int> knownEntry(const DocumentColor& color, int x, int y, const Rgb8& c)
{
    if (!color.table || !color.indices || !color.indices->extent().contains(x, y)) return std::nullopt;
    const uint8_t i = color.indices->at(x, y);
    return shownEntry(*color.table, i) == c ? std::optional<int>(i) : std::nullopt;
}

std::optional<int> entryAt(const Document& doc, int x, int y)
{
    if (doc.color.format.mode != ColorMode::Indexed || !doc.color.table || doc.color.table->colors.empty() || !doc.bounds().contains(x, y)) return std::nullopt;
    const auto layer = std::ranges::find_if(doc.layers(), [](const Layer& l) { return l.hasPixels(); }); // il n'y en a qu'un
    if (layer == doc.layers().end()) return std::nullopt;
    const Rgba8 p = layer->pixelAt(x, y);
    if (!p.a) return doc.color.table->transparent >= 0 ? std::optional<int>(doc.color.table->transparent) : std::nullopt;
    const Rgb8 c = straightRgb(p);
    const auto known = knownEntry(doc.color, x, y, c);
    return known ? *known : nearestEntry(*doc.color.table, c);
}

IndexedSource::IndexedSource(Plane layer, const DocumentColor& from, std::shared_ptr<const ColorTable> to)
    : layer_(std::move(layer)), from_(from.table), to_(std::move(to)), known_(from.indices)
{
}

std::optional<int> IndexedSource::entry(int x, int y) const
{
    const Rgba8 p = layer_.pixelAt(x, y);
    if (p.a < 128 || !from_) return std::nullopt;
    const Rgb8 c = straightRgb(p);
    const auto near = [&c](std::unordered_map<uint32_t, uint8_t>& found, const ColorTable& table) {
        const auto [it, fresh] = found.try_emplace(rgbKey(c), uint8_t{0});
        if (fresh) it->second = nearestEntry(table, c);
        return static_cast<int>(it->second);
    };
    std::optional<int> i;
    if (known_ && known_->extent().contains(x, y) && shownEntry(*from_, known_->at(x, y)) == c) i = known_->at(x, y);
    if (!i) i = near(nearest_, *from_);
    // Un pixel opaque ne prend pas l'entrée transparente de la table du document peint
    return to_ && *i == to_->transparent ? near(replaced_, *to_) : *i;
}

Rgba8 IndexedSource::at(int x, int y) const
{
    const Rgba8 p = layer_.pixelAt(x, y);
    if (!to_) return p;
    const auto i = entry(x, y);
    if (!i) return p;
    const Rgb8 c = shownEntry(*to_, static_cast<size_t>(*i));
    return {static_cast<uint8_t>(mul255(c[0], p.a)), static_cast<uint8_t>(mul255(c[1], p.a)), static_cast<uint8_t>(mul255(c[2], p.a)), p.a};
}

void recordPaintedIndices(DocumentColor& color, Rect document, const Plane& layer, const Plane& before, const IndexedSource& source,
                          const std::function<bool(int x, int y)>& covered, Rect r)
{
    if (!color.table || document.empty()) return;
    const bool known = color.indices && color.indices->extent() == document;
    const auto blank = [&] {
        const std::vector<uint8_t> none(static_cast<size_t>(document.w) * static_cast<size_t>(document.h), noEntry(color.table->transparent));
        return Mask::fromBytes(document.w, document.h, none.data(), document.w);
    };
    auto map = std::make_shared<Mask>(known ? *color.indices : color.table->transparent == 0 ? blank() : Mask(document.w, document.h));
    r = r.intersected(document); // ailleurs, une entrée qui n'a pas la couleur du pixel ne compte pas (knownEntry)
    if (r.empty()) return;
    std::unordered_map<uint32_t, uint8_t> nearest;
    for (int ty = floorDiv(r.y, kTile); ty <= floorDiv(r.bottom() - 1, kTile); ++ty)
        for (int tx = floorDiv(r.x, kTile); tx <= floorDiv(r.right() - 1, kTile); ++tx) {
            const Rect part = r.intersected({tx * kTile, ty * kTile, kTile, kTile});
            const MaskTile* old = map->tile(tx, ty);
            auto tile = old ? std::make_shared<MaskTile>(*old) : std::make_shared<MaskTile>();
            bool changed = false;
            for (int y = part.y; y < part.bottom(); ++y)
                for (int x = part.x; x < part.right(); ++x) {
                    const Rgba8 now = layer.pixelAt(x, y);
                    if (!now.a) continue; // un pixel transparent n'a pas d'entrée
                    const Rgb8 c = straightRgb(now);
                    const bool same = now == before.pixelAt(x, y);
                    std::optional<int> entry;
                    if (!same || covered(x, y))
                        if (source.at(x, y) == now) entry = source.entry(x, y);
                    // L'entrée d'une source gardée telle quelle peut avoir une autre couleur dans la table d'aujourd'hui
                    if (entry && shownEntry(*color.table, static_cast<size_t>(*entry)) != c) entry.reset();
                    if (entry && *entry == color.table->transparent) entry.reset(); // un pixel opaque ne la prend pas
                    if (!entry && same) entry = knownEntry(color, x, y, c);
                    if (!entry) {
                        const auto [it, fresh] = nearest.try_emplace(rgbKey(c), uint8_t{0});
                        if (fresh) it->second = nearestEntry(*color.table, c);
                        entry = it->second;
                    }
                    uint8_t& to = tile->v[static_cast<size_t>(y - ty * kTile) * kTile + static_cast<size_t>(x - tx * kTile)];
                    changed = changed || to != *entry;
                    to = static_cast<uint8_t>(*entry);
                }
            if (changed) map->setTile(tx, ty, std::move(tile));
        }
    map->normalize();
    color.indices = std::move(map);
}

bool setColorTable(Document& doc, const ColorTable& wanted)
{
    if (!doc.color.table || wanted.colors.empty() || wanted.colors.size() > 256) return false;
    const ColorTable old = *doc.color.table;
    ColorTable table = wanted;
    if (table.transparent >= static_cast<int>(table.colors.size())) table.transparent = -1; // une table réduite perd son entrée transparente
    if (table == old) return false;
    const auto w = static_cast<size_t>(doc.width()), count = w * static_cast<size_t>(doc.height());
    const std::shared_ptr<const Mask> known = doc.color.indices && doc.color.indices->extent() == doc.bounds() ? doc.color.indices : nullptr;
    bool recorded = false;
    for (int i = 0; i < doc.layerCount(); ++i) {
        Layer& l = doc.layer(i);
        if (!l.hasPixels()) continue;
        std::vector<uint8_t> written(count, uint8_t{0}), row(w * 4), entries(w);
        std::unordered_map<uint32_t, uint8_t> nearest;
        for (int y = 0; y < doc.height(); ++y) {
            const Rect r{-l.x, y - l.y, doc.width(), 1};
            l.pixels.readRect(r, row.data(), static_cast<std::ptrdiff_t>(row.size()));
            if (known) known->readRow(y, 0, doc.width(), entries.data());
            for (size_t x = 0; x < w; ++x) {
                uint8_t* p = &row[x * 4];
                const size_t at = static_cast<size_t>(y) * w + x;
                // Un pixel caché par l'ancienne entrée transparente revient avec elle ; un pixel vide le reste (PhotoCraft #3080)
                const bool hidden = !p[3] && known && !recorded && old.transparent >= 0 && entries[x] == old.transparent;
                if (!p[3] && !hidden) {
                    written[at] = noEntry(table.transparent);
                    continue;
                }
                const int a = hidden ? 255 : p[3];
                const Rgb8 c = straightRgb({p[0], p[1], p[2], p[3]});
                size_t entry;
                if (hidden) entry = static_cast<size_t>(old.transparent);
                else if (known && !recorded && shownEntry(old, entries[x]) == c) entry = entries[x];
                else {
                    const auto [it, fresh] = nearest.try_emplace(rgbKey(c), uint8_t{0});
                    if (fresh) it->second = nearestEntry(old, c);
                    entry = it->second;
                }
                written[at] = static_cast<uint8_t>(entry);
                const int alpha = table.transparent == static_cast<int>(entry) ? 0 : a;
                const Rgb8 to = shownEntry(table, entry);
                for (size_t k = 0; k < 3; ++k) p[k] = static_cast<uint8_t>((to[k] * alpha + 127) / 255);
                p[3] = static_cast<uint8_t>(alpha);
            }
            l.pixels.writeRect(r, row.data(), static_cast<std::ptrdiff_t>(row.size()));
        }
        if (!recorded) { // presque toujours les entrées d'avant : la carte reste partagée avec l'état précédent
            Mask map = Mask::fromBytes(doc.width(), doc.height(), written.data(), static_cast<std::ptrdiff_t>(w));
            if (!known || !(map == *known)) doc.color.indices = std::make_shared<const Mask>(std::move(map));
        }
        recorded = true;
    }
    doc.color.table = std::make_shared<const ColorTable>(std::move(table));
    return true;
}

std::vector<Rgb8> presetTable(TablePreset p)
{
    if (p == TablePreset::SystemMac) return macPalette();
    if (p == TablePreset::SystemWindows) return windowsPalette();
    if (p == TablePreset::Web) return webPalette();
    std::vector<Rgb8> v;
    for (int i = 0; i < 256; ++i) {
        const float t = static_cast<float>(i) / 255.f;
        Vec3 c{t, t, t};
        if (p == TablePreset::BlackBody) c = {std::min(t * 3.f, 1.f), unit(t * 3.f - 1.f), unit(t * 3.f - 2.f)}; // noir, rouge, jaune, blanc
        if (p == TablePreset::Spectrum) {                                                                       // du magenta au rouge
            const float h = (1.f - t) * 300.f / 60.f, x = 1.f - std::abs(std::fmod(h, 2.f) - 1.f);
            switch (static_cast<int>(h)) {
            case 0: c = {1, x, 0}; break;
            case 1: c = {x, 1, 0}; break;
            case 2: c = {0, 1, x}; break;
            case 3: c = {0, x, 1}; break;
            default: c = {x, 0, 1};
            }
        }
        const auto round8 = [](float f) { return static_cast<uint8_t>(std::round(unit(f) * 255.f)); };
        v.push_back({round8(c[0]), round8(c[1]), round8(c[2])});
    }
    return v;
}

// ---------------------------------------------------------------- bitmap, bichromie, multicouche

void convertToBitmap(Document& doc, const BitmapScreen& screen, const std::string& background)
{
    std::vector<RgbaF> px = flattenedPixels(doc);
    std::vector<float> gray(px.size());
    for (size_t i = 0; i < px.size(); ++i) {
        const float a = px[i][3];
        gray[i] = rgbToGray({px[i][0] * a + (1.f - a), px[i][1] * a + (1.f - a), px[i][2] * a + (1.f - a)});
    }
    toBitmap(gray, doc.width(), screen);
    for (size_t i = 0; i < px.size(); ++i) px[i] = {gray[i], gray[i], gray[i], 1.f};
    singleLayer(doc, ColorMode::Bitmap, px, background, true);
    doc.clearSelection(); // l'image entière est convertie, et la sélection s'en va avec cette étape (PhotoCraft #29000)
}

std::vector<DuotoneInk> defaultInks(int count)
{
    const std::array<DuotoneInk, 4> all{DuotoneInk{"Black", {0, 0, 0}}, DuotoneInk{"Warm Brown", {0.62f, 0.38f, 0.18f}}, DuotoneInk{"Gold", {0.86f, 0.68f, 0.18f}},
                                        DuotoneInk{"Slate Blue", {0.27f, 0.38f, 0.58f}}};
    return {all.begin(), all.begin() + std::clamp(count, 1, 4)};
}

bool setDuotone(Document& doc, std::vector<DuotoneInk> inks)
{
    if (inks.empty() || inks.size() > 4) return false;
    doc.color.format.mode = ColorMode::Duotone;
    // Les valeurs des tuiles sont les mêmes (une couche de gris) : seul leur format change de nom
    const auto relabel = [&doc](TileBuffer& pixels) {
        std::vector<uint64_t> keys;
        for (const auto& e : pixels.tiles()) keys.push_back(e.first);
        for (const uint64_t key : keys) {
            const Tile* t = pixels.tile(tileKeyX(key), tileKeyY(key));
            if (!t->native || t->native->format == doc.color.format) continue;
            auto copy = std::make_shared<Tile>(*t);
            auto n = std::make_shared<NativePixels>(*t->native);
            n->format = doc.color.format;
            copy->native = std::move(n);
            pixels.setTile(tileKeyX(key), tileKeyY(key), std::move(copy));
        }
    };
    for (int i = 0; i < doc.layerCount(); ++i)
        if (Layer& l = doc.layer(i); l.hasPixels()) relabel(l.pixels);
    videoFrames(doc, [&](Plane& p) { relabel(p.pixels); });
    doc.color.table.reset();
    doc.color.duotone = std::make_shared<const Duotone>(Duotone{std::move(inks), {}});
    return true;
}

void convertToMultichannel(Document& doc, const InkNames& names, const std::string& background)
{
    constexpr Vec3 kCyan = kProcessInks[0], kMagenta = kProcessInks[1], kYellow = kProcessInks[2], kBlack = kProcessInks[3];
    const std::vector<float> v = flatNative(doc);
    const ColorMode mode = doc.color.format.mode;
    const auto n = static_cast<size_t>(doc.color.format.colors());
    const bool inks = mode == ColorMode::Duotone && doc.color.duotone && !doc.color.duotone->inks.empty();
    const bool linear = linearLight(doc.color.format);
    struct Ink {
        std::string name;
        Vec3 color;
        size_t plane;
        const DuotoneInk* curve = nullptr;
    };
    std::vector<Ink> list;
    if (inks)
        for (const DuotoneInk& i : doc.color.duotone->inks) list.push_back({i.name, i.color, 0, &i});
    else if (mode == ColorMode::Cmyk) list = {{names.cyan, kCyan, 0}, {names.magenta, kMagenta, 1}, {names.yellow, kYellow, 2}, {names.black, kBlack, 3}};
    else if (mode == ColorMode::Lab)
        for (size_t k = 0; k < 3; ++k) list.push_back({names.alpha + " " + std::to_string(k + 1), {0, 0, 0}, k});
    else if (n == 1) list = {{names.black, {0, 0, 0}, 0}};
    else list = {{names.cyan, kCyan, 0}, {names.magenta, kMagenta, 1}, {names.yellow, kYellow, 2}};
    std::vector<AlphaChannel> channels;
    std::vector<float> density(static_cast<size_t>(doc.width()) * static_cast<size_t>(doc.height()));
    for (const Ink& ink : list) {
        cancellationPoint();
        AlphaChannel c;
        c.name = ink.name;
        c.color = ink.color;
        c.opacity = 0; // encre transparente
        c.spot = c.visible = true;
        for (size_t i = 0; i < density.size(); ++i) {
            float p = v[i * n + ink.plane];
            if (linear) p = linearToSrgb(unit(p));
            density[i] = ink.curve ? ink.curve->density(1.f - p) : mode == ColorMode::Cmyk ? p : 1.f - p;
        }
        writeCoverage(c.plane.pixels, doc.color.format.sample, doc.bounds(), density.data());
        channels.push_back(std::move(c));
    }
    for (AlphaChannel& c : doc.channels)
        if (!c.quickMask) channels.push_back(std::move(c));
    doc.channels = std::move(channels);
    doc.color = DocumentColor{{ColorMode::Multichannel, doc.color.format.sample}, {}, {}, {}, {}, {}};
    Layer l; // l'image est dans ses couches : un arrière-plan vide
    l.name = background;
    l.background = true;
    std::vector<Layer> stack;
    stack.push_back(std::move(l));
    doc.restore(std::move(stack), 0, doc.selection());
}

// ---------------------------------------------------------------- attribuer un profil

IccProfilePtr linearVariant(const IccProfilePtr& p)
{
    if (!p || (p->space() != IccSpace::Rgb && p->space() != IccSpace::Gray)) return p;
    if (p->matrixShaper() && p->linear()) return p;
    return withCurve(p, true, p->description() + (p->space() == IccSpace::Gray ? " (Linear Grayscale Profile)" : " (Linear RGB Profile)"));
}

bool assignProfile(Document& doc, const IccProfilePtr& profile)
{
    IccProfilePtr p = profile;
    if (p) {
        if (p->space() != spaceOf(doc.color.format.mode)) return false;
        if (linearLight(doc.color.format)) p = linearVariant(p);
        if (!p) return false;
    }
    const DocumentColor from = doc.color;
    doc.color.setProfile(p);
    // L'image affichable d'un document CMJN dépend de son profil : ses valeurs restent, elle est refaite
    if (from.format.mode == ColorMode::Cmyk && !sameColors(documentProfile(from), documentProfile(doc.color))) {
        const DocumentColor to = doc.color;
        doc.color = from;
        convertAll(doc, to, [](const float* in, float* out) { std::copy_n(in, 4, out); });
    }
    return true;
}

} // namespace img

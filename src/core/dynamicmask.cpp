#include "dynamicmask.h"

#include "clarity.h"
#include "displacelink.h"
#include "filter.h"
#include "layermask.h"
#include "parallel.h"
#include "smartobject.h"
#include "translate.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cmath>
#include <tuple>
#include <utility>

namespace img {

namespace {

using Kind = DynamicMask::Kind;
using Source = DynamicMask::Source;

// Un calque de réglage, de filtre ou de remplissage ne montre rien seul
Source sourceOf(const Layer& l, const DynamicMask& d) { return showsOwnImage(l) ? d.source : Source::Below; }

// Un document avec les seuls calques de la source ; reuse : celui d'avant, dont les calques gardent leur identifiant
std::shared_ptr<const Document> sourceImage(const Document& doc, int i, Source source, const Document* reuse)
{
    std::vector<Layer> layers;
    const auto add = [&](const Layer& from) -> Layer& {
        Layer l = from;
        l.uid = 0;
        l.name.clear();
        l.selected = false;
        l.color = 0;
        l.link = 0;
        l.shared = {};
        l.locks = 0;
        l.groupLocks = 0;
        l.background = false;
        l.video.reset();
        l.psd.reset();
        if (l.smart) { // ses pixels suffisent
            static const auto rendered = std::make_shared<const SmartObject>();
            l.smart = rendered;
        }
        if (l.mask) l.mask->each([](LayerMask& m) { m.dynamic.reset(); });
        layers.push_back(std::move(l));
        return layers.back();
    };
    const int start = doc.subtreeStart(i);
    if (source == Source::Own) {
        const int base = doc.depth(i);
        for (int k = start; k <= i; ++k) add(doc.layer(k)).depth -= base;
        Layer& top = layers.back();
        top.visible = true;
        top.opacity = 255;
        if (!top.unfilled()) top.fillOpacity = 255;
        top.blend = BlendMode::Normal;
        top.clipped = false;
        top.mask.reset();
        if (!top.shape) top.vmask.reset();
        top.style.reset();
        top.advanced = {};
    } else {
        for (int k = 0; k < start; ++k) add(doc.layer(k));
        // Les groupes du calque, ouverts autour de ce qu'ils ont dessous ; seul un plan de travail garde son rectangle et son fond
        for (int g = doc.parentOf(i); g >= 0; g = doc.parentOf(g)) {
            Layer l;
            l.group = true;
            l.blend = BlendMode::PassThrough;
            l.depth = doc.depth(g);
            l.artboard = doc.layer(g).artboard;
            add(l);
        }
    }
    for (size_t k = 0; k < layers.size(); ++k)
        layers[k].uid = reuse && reuse->layerCount() == static_cast<int>(layers.size()) ? reuse->layer(static_cast<int>(k)).uid : newLayerUid();
    auto seen = std::make_shared<Document>(doc.width(), doc.height());
    seen->color = doc.color;
    seen->light = doc.light;
    if (!layers.empty()) {
        const int last = static_cast<int>(layers.size()) - 1;
        seen->restore(std::move(layers), last);
    }
    return seen;
}

// Rien sous le calque, ou une boucle : le masque garde ses valeurs
bool frozen(const Document& doc, int i, Source source)
{
    const int start = doc.subtreeStart(i);
    return source == Source::Below ? start == 0 || layersDependOn(doc, 0, start, i) : layersDependOn(doc, start, i, i);
}

// La zone à refaire de ce masque, alignée sur les tuiles ; vide : il est à jour
Rect staleArea(const Document& doc, const LayerMask& m, const Document& now)
{
    const DynamicMask& d = *m.dynamic;
    const Rect all = doc.bounds();
    if (d.pending || !d.seen || d.revision != m.pixels.revision() || m.x != d.x || m.y != d.y || m.pixels.color() != coverageColor(doc.color.format.sample)) return all;
    const auto changed = seenChange(*d.seen, now);
    if (!changed || (!changed->empty() && (m.x || m.y))) return all;
    if (changed->empty()) return {};
    const int halo = d.kind == Kind::Band ? 3 * (static_cast<int>(std::ceil(d.coarse)) + 1) : 0;
    const Rect r = Rect{changed->x - halo, changed->y - halo, changed->w + 2 * halo, changed->h + 2 * halo}.intersected(all);
    if (r.empty()) return {};
    const int x0 = r.x / kTile * kTile, y0 = r.y / kTile * kTile;
    return Rect{x0, y0, (r.right() - x0 + kTile - 1) / kTile * kTile, (r.bottom() - y0 + kTile - 1) / kTile * kTile}.intersected(all);
}

int64_t areaOf(const Rect& r) { return static_cast<int64_t>(r.w) * r.h; }

float clamp01(float v) { return v > 0.f ? (v < 1.f ? v : 1.f) : 0.f; } // NaN : 0

// Les composantes d'un pixel telles qu'on les voit, de 0 à 1
struct Reader {
    bool linear = false;
    float code(float v) const { return linear ? linearToSrgb(v) : v; }
    float luminosity(const float* p) const { return .30f * code(clamp01(p[0])) + .59f * code(clamp01(p[1])) + .11f * code(clamp01(p[2])); }
    // Teinte en degrés et écart des composantes ; au-delà du blanc, la couleur est ramenée à 1 et garde sa teinte
    std::pair<float, float> hue(const float* p) const
    {
        std::array<float, 3> c;
        const float over = std::max({p[0], p[1], p[2], 1.f});
        for (size_t k = 0; k < 3; ++k) c[k] = code(clamp01(p[k] / over));
        const float hi = std::max({c[0], c[1], c[2]}), lo = std::min({c[0], c[1], c[2]}), s = hi - lo;
        if (!(s > 0.f)) return {0.f, 0.f};
        float h = hi == c[0] ? (c[1] - c[2]) / s : hi == c[1] ? 2 + (c[2] - c[0]) / s : 4 + (c[0] - c[1]) / s;
        if (h < 0) h += 6;
        return {h * 60, s};
    }
};

// Composer par bandes : l'image entière en flottants prendrait seize octets par pixel. fn(bande, RVBA droits)
template <class F> void byStrips(const Document& seen, Rect r, F&& fn)
{
    const int rows = std::max(1, (1 << 22) / std::max(r.w, 1) / kTile) * kTile;
    FloatImage px;
    for (int y = r.y; y < r.bottom();) {
        const int end = std::min((y / rows + 1) * rows, r.bottom());
        const Rect strip{r.x, y, r.w, end - y};
        px.resize(static_cast<size_t>(strip.w) * static_cast<size_t>(strip.h) * 4);
        cancellationPoint();
        seen.compositeNative(strip, px.data());
        fn(strip, px.data());
        y = end;
    }
}

template <class F> void eachRow(int rows, F&& fn)
{
    parallelFor(static_cast<size_t>(rows), [&](size_t y) { fn(y); });
}

void bandValues(const Document& seen, const DynamicMask& d, Rect r, float* out)
{
    const int halo = 3 * (static_cast<int>(std::ceil(std::max(d.fine, d.coarse))) + 1);
    const Reader read{linearLight(seen.color.format)};
    const int most = std::max(2 * kTile, 2 * halo); // la mémoire de travail reste bornée
    for (int top = r.y; top < r.bottom(); top += most) {
        const Rect part{r.x, top, r.w, std::min(most, r.bottom() - top)};
        const Rect wide = Rect{part.x - halo, part.y - halo, part.w + 2 * halo, part.h + 2 * halo}.intersected(seen.bounds());
        const auto w = static_cast<size_t>(wide.w), h = static_cast<size_t>(wide.h);
        std::vector<float> light(w * h), alpha(w * h);
        std::atomic<bool> solid = true;
        byStrips(seen, wide, [&](Rect s, const float* px) {
            eachRow(s.h, [&](size_t y) {
                const size_t to = (static_cast<size_t>(s.y - wide.y) + y) * w;
                const float* p = px + y * w * 4;
                bool all = true;
                for (size_t x = 0; x < w; ++x, p += 4) {
                    const float a = clamp01(p[3]);
                    all &= a >= 1.f;
                    alpha[to + x] = a;
                    light[to + x] = a > 0.f ? read.luminosity(p) * a : 0.f; // un pixel transparent ne pèse pas dans la moyenne
                }
                if (!all) solid = false;
            });
        });
        const auto blurred = [&](const std::vector<float>& v, float radius) {
            std::vector<float> b = v;
            featherPlane(b, wide.w, wide.h, radius);
            return b;
        };
        const std::vector<float> fine = blurred(light, d.fine), coarse = blurred(light, d.coarse);
        std::vector<float> fineAlpha, coarseAlpha;
        if (!solid) fineAlpha = blurred(alpha, d.fine), coarseAlpha = blurred(alpha, d.coarse);
        eachRow(part.h, [&](size_t y) {
            const size_t from = (static_cast<size_t>(part.y - wide.y) + y) * w + static_cast<size_t>(part.x - wide.x);
            float* to = out + (static_cast<size_t>(part.y - r.y) + y) * static_cast<size_t>(r.w);
            for (size_t x = 0; x < static_cast<size_t>(part.w); ++x) {
                const size_t i = from + x;
                if (alpha[i] <= 0.f) {
                    to[x] = 0.f;
                    continue;
                }
                float a = fine[i], b = coarse[i];
                if (!solid) a /= std::max(fineAlpha[i], 1e-6f), b /= std::max(coarseAlpha[i], 1e-6f);
                to[x] = clamp01(d.gain * std::abs(a - b));
            }
        });
    }
}

// Ce que vaut un pixel dans un masque de luminosité ou de teintes, d'après ses quatre composantes droites
class PixelValue {
public:
    PixelValue(const DynamicMask& d, bool linear) : d_(d), read_{linear}, lut_(curveSamples(d.curve)) {}
    float operator()(const float* p) const { return p[3] <= 0.f ? 0.f : d_.kind == Kind::Hue ? choose(p) : curve(read_.luminosity(p)); }

private:
    float curve(float v) const
    {
        const float at = v * 255.f;
        const int i = std::min(static_cast<int>(at), 254);
        return clamp01(lut_[static_cast<size_t>(i)] + (lut_[static_cast<size_t>(i) + 1] - lut_[static_cast<size_t>(i)]) * (at - static_cast<float>(i)));
    }
    float choose(const float* p) const
    {
        const auto [h, s] = read_.hue(p);
        if (s <= 0.f) return 0.f;
        const float half = d_.saturation / 2, rich = d_.saturation > 0 ? clamp01((s - half) / half) : 1.f;
        const float turn = std::abs(h - d_.hue), away = std::min(turn, std::abs(360.f - turn)) - d_.width / 2;
        return rich * (away <= 0.f ? 1.f : d_.softness > 0 ? clamp01(1.f - away / d_.softness) : 0.f);
    }
    const DynamicMask& d_;
    Reader read_;
    std::array<float, 256> lut_;
};

// Pour un document RVB 8 bits vu en réduction : une rangée sur step, d'après l'image de 8 bits, bien plus vite composée
void reducedValues(const Document& seen, const DynamicMask& d, Rect r, int step, float* out)
{
    const PixelValue value(d, false);
    const int across = (r.w + kTile - 1) / kTile, down = (r.h + kTile - 1) / kTile; // r commence sur une tuile
    parallelFor(static_cast<size_t>(across) * static_cast<size_t>(down), [&](size_t k) {
        const Rect tile = Rect{r.x + static_cast<int>(k) % across * kTile, r.y + static_cast<int>(k) / across * kTile, kTile, kTile}.intersected(r);
        const auto w = static_cast<size_t>(tile.w);
        std::vector<uint8_t> px(w * static_cast<size_t>(tile.h) * 4);
        seen.composite(tile, px.data(), static_cast<std::ptrdiff_t>(w) * 4);
        const auto row = [&](int y) { return out + static_cast<size_t>(tile.y - r.y + y) * static_cast<size_t>(r.w) + static_cast<size_t>(tile.x - r.x); };
        for (int y = 0; y < tile.h; y += step) {
            const int end = std::min(y + step, tile.h);
            const uint8_t* p = &px[static_cast<size_t>(y + (end - y) / 2) * w * 4];
            float* const to = row(y);
            for (size_t x = 0; x < w; ++x, p += 4) {
                const float a = p[3], v[4] = {a > 0 ? p[0] / a : 0, a > 0 ? p[1] / a : 0, a > 0 ? p[2] / a : 0, a / 255};
                to[x] = value(v);
            }
            for (int same = y + 1; same < end; ++same) std::copy_n(to, w, row(same));
        }
    });
}

// Une tuile de masque au repos, à la profondeur du document ; nulle si elle est vide partout
std::shared_ptr<Tile> grayTileOf(SampleType s, const Rect& tile, const Rect& r, const float* v)
{
    const int bytes = s == SampleType::U8 ? 1 : s == SampleType::U16 ? 2 : 4;
    auto g = std::make_shared<GrayTile>();
    g->bytes = bytes;
    g->v.assign(static_cast<size_t>(kTile) * kTile * static_cast<size_t>(bytes), 0);
    const Rect in = tile.intersected(r);
    bool any = false;
    for (int y = in.y; y < in.bottom(); ++y) {
        const float* from = v + static_cast<size_t>(y - r.y) * static_cast<size_t>(r.w) + static_cast<size_t>(in.x - r.x);
        const int at = (y - tile.y) * kTile + in.x - tile.x;
        for (int x = 0; x < in.w; ++x) {
            if (bytes == 1) g->v[static_cast<size_t>(at + x)] = static_cast<uint8_t>(from[x] * 255.f + .5f);
            else writeSample(g->v.data(), s, at + x, from[x]);
            any |= from[x] > 0.f;
        }
    }
    return any ? std::make_shared<Tile>(std::shared_ptr<const GrayTile>(std::move(g))) : nullptr;
}

// Calcule area (alignée sur les tuiles) dans les pixels du masque ; rend ce qui a vraiment changé, à une tuile près
Rect render(LayerMask& m, const Document& seen, const DynamicMask& d, Rect area, const Rect& within, int step)
{
    if (d.kind == Kind::Band || seen.filterMargin() >= 0 || !seen.color.format.plainRgb8()) step = 1;
    const SampleType s = seen.color.format.sample;
    if (m.x || m.y || m.outside() != 0 || m.pixels.color() != coverageColor(s)) {
        m.pixels = TileBuffer();
        m.pixels.setFillValue({0, 0, 0, 255});
        m.pixels.setColor(coverageColor(s));
        m.x = m.y = 0;
        area = within;
    }
    Rect changed;
    if (area == seen.bounds()) // des tuiles hors de la zone de travail, d'avant un recadrage
        for (const auto& [key, t] : TileBuffer::Map(m.pixels.tiles()))
            if (Rect{tileKeyX(key) * kTile, tileKeyY(key) * kTile, kTile, kTile}.intersected(area).empty()) m.pixels.setTile(tileKeyX(key), tileKeyY(key), nullptr);
    std::vector<float> v;
    // Une bande de fréquences se calcule d'un bloc plus haut : ses rayons débordent sur les voisines
    const int rows = std::max(1, (1 << 24) / std::max(area.w, 1) / kTile) * kTile;
    for (int y = area.y; y < area.bottom(); y += rows) {
        const Rect part = Rect{area.x, y, area.w, rows}.intersected(area);
        v.resize(static_cast<size_t>(part.w) * static_cast<size_t>(part.h));
        if (step == 1) dynamicMaskValues(seen, d, part, v.data());
        else reducedValues(seen, d, part, step, v.data());
        std::vector<Rect> tiles;
        for (int ty = part.y / kTile; ty * kTile < part.bottom(); ++ty)
            for (int tx = part.x / kTile; tx * kTile < part.right(); ++tx) tiles.push_back({tx * kTile, ty * kTile, kTile, kTile});
        std::vector<std::shared_ptr<Tile>> made(tiles.size());
        std::vector<char> same(tiles.size(), 0);
        parallelFor(tiles.size(), [&](size_t i) {
            made[i] = grayTileOf(s, tiles[i], part, v.data());
            const Tile* old = m.pixels.tile(tiles[i].x / kTile, tiles[i].y / kTile);
            same[i] = !made[i] ? !old : old && old->gray && old->gray->bytes == made[i]->gray->bytes && old->gray->v == made[i]->gray->v;
        });
        for (size_t i = 0; i < tiles.size(); ++i) {
            if (same[i]) continue; // la tuile partagée avec l'historique reste
            m.pixels.setTile(tiles[i].x / kTile, tiles[i].y / kTile, std::move(made[i]));
            changed = changed.united(tiles[i]);
        }
    }
    return changed.intersected(seen.bounds());
}

template <class F> void eachDynamic(const Document& doc, F&& fn)
{
    for (int i = 0; i < doc.layerCount(); ++i)
        if (hasDynamicMask(doc.layer(i)))
            for (int k = 0; k < doc.layer(i).mask->count(); ++k)
                if (doc.layer(i).mask->at(k).dynamic) fn(i, k);
}

} // namespace

bool DynamicMask::valid() const
{
    const auto in = [](float v, float lo, float hi) { return v >= lo && v <= hi; }; // faux pour une valeur non finie
    return kind <= Kind::Band && source <= Source::Below && curve.size() != 1 && curve.size() <= kMaxPoints &&
           std::ranges::all_of(curve, [&](const auto& p) { return in(p.first, 0, 1) && in(p.second, 0, 1); }) && in(hue, 0, 360) && in(width, 0, 360) &&
           in(softness, 0, 180) && in(saturation, 0, 1) && in(fine, 0, kMaxRadius) && in(coarse, 0, kMaxRadius) && fine <= coarse && in(gain, 0, kMaxGain);
}

bool DynamicMask::sameSettings(const DynamicMask& o) const
{
    const auto all = [](const DynamicMask& d) { return std::tie(d.kind, d.source, d.curve, d.hue, d.width, d.softness, d.saturation, d.fine, d.coarse, d.gain); };
    return all(*this) == all(o);
}

bool grayOnly(const DocumentColor& c)
{
    return c.format.mode == ColorMode::Grayscale || c.format.mode == ColorMode::Duotone || c.format.mode == ColorMode::Bitmap;
}

bool showsOwnImage(const Layer& l) { return !l.adjustment && !l.filterLayer && (!l.fill || l.shape); }

std::string dynamicMaskRefusal(const Document& doc, int i, const DynamicMask& d)
{
    if (i < 0 || i >= doc.layerCount() || !d.valid()) return translate("core", "Ces réglages de masque dynamique ne sont pas valides.");
    if (d.kind == Kind::Hue && grayOnly(doc.color)) return translate("core", "Une image en niveaux de gris n'a pas de teinte : ce masque n'y choisirait rien.");
    if (doc.color.format.mode == ColorMode::Multichannel) return translate("core", "Un document multicouche n'a pas de couleurs à lire pour un masque dynamique.");
    const Layer& l = doc.layer(i);
    if (sourceOf(l, d) != Source::Below) return {};
    const int start = doc.subtreeStart(i);
    if (start == 0) return arg(translate("core", "Rien ne se trouve sous « %1 » : le masque n'aurait rien à lire."), l.name);
    if (layersDependOn(doc, 0, start, i)) return arg(translate("core", "Ce qui se trouve sous « %1 » dépend déjà de lui : son masque dépendrait de lui-même."), l.name);
    return {};
}

void setDynamicMask(LayerMask& m, const DynamicMask& d)
{
    auto next = std::make_shared<DynamicMask>(d);
    next->seen.reset();
    next->pending = true;
    m.dynamic = std::move(next);
}

std::string writeDynamicSettings(const DynamicMask& d)
{
    std::string out = std::to_string(static_cast<int>(d.kind)) + ' ' + std::to_string(static_cast<int>(d.source));
    const auto put = [&out](float v) {
        std::array<char, 32> text;
        const auto end = std::to_chars(text.data(), text.data() + text.size(), v).ptr;
        out += ' ';
        out.append(text.data(), end);
    };
    for (const float v : {d.hue, d.width, d.softness, d.saturation, d.fine, d.coarse, d.gain}) put(v);
    for (const auto& [in, to] : d.curve) put(in), put(to);
    return out;
}

std::optional<DynamicMask> readDynamicSettings(std::string_view text)
{
    std::vector<float> v;
    const char *at = text.data(), *end = at + text.size();
    while (at != end) {
        float f = 0;
        const auto [next, error] = std::from_chars(at, end, f);
        if (error != std::errc() || (next != end && *next != ' ') || v.size() > 9 + 2 * DynamicMask::kMaxPoints) return std::nullopt;
        v.push_back(f);
        at = next == end ? end : next + 1;
    }
    if (v.size() < 9 || v.size() % 2 == 0 || !(v[0] >= 0 && v[0] <= 2) || !(v[1] >= 0 && v[1] <= 1)) return std::nullopt;
    DynamicMask d;
    d.kind = static_cast<Kind>(static_cast<int>(v[0]));
    d.source = static_cast<Source>(static_cast<int>(v[1]));
    size_t k = 2;
    for (float* f : {&d.hue, &d.width, &d.softness, &d.saturation, &d.fine, &d.coarse, &d.gain}) *f = v[k++];
    for (; k < v.size(); k += 2) d.curve.emplace_back(v[k], v[k + 1]);
    if (!d.valid()) return std::nullopt;
    return d;
}

void paintedMask(LayerMask& m) { m.dynamic.reset(); }

bool hasDynamicMask(const Layer& l)
{
    return l.mask && l.mask->any([](const LayerMask& m) { return m.dynamic != nullptr; });
}

bool hasDynamicMasks(const Document& doc) { return std::ranges::any_of(doc.layers(), hasDynamicMask); }

StaleMasks staleDynamicMasks(const Document& doc)
{
    StaleMasks out;
    eachDynamic(doc, [&](int i, int k) {
        const Layer& l = doc.layer(i);
        const LayerMask& m = l.mask->at(k);
        const Source source = sourceOf(l, *m.dynamic);
        if (frozen(doc, i, source)) return;
        const Rect r = staleArea(doc, m, *sourceImage(doc, i, source, m.dynamic->seen.get()));
        if (r.empty()) return;
        out.which.emplace_back(i, k);
        out.work += areaOf(r) * (m.dynamic->kind == Kind::Band ? 10 : 1);
    });
    return out;
}

Rect refreshDynamicMasks(Document& doc) { return refreshDynamicMasks(doc, doc.bounds()); }

Rect refreshDynamicMasks(Document& doc, const Rect& within, int step)
{
    Rect dirty;
    // De bas en haut : une source est toujours sous le calque, ou en lui. Plusieurs masques d'un calque ont souvent la même
    int last = -1;
    std::array<std::shared_ptr<const Document>, 2> sources;
    eachDynamic(doc, [&](int i, int k) {
        const Layer& l = std::as_const(doc).layer(i);
        const LayerMask& m = l.mask->at(k);
        const Source source = sourceOf(l, *m.dynamic);
        if (i != std::exchange(last, i)) sources = {};
        if (frozen(doc, i, source)) return;
        auto& now = sources[static_cast<size_t>(source)];
        if (!now) now = sourceImage(doc, i, source, m.dynamic->seen.get());
        const Rect area = staleArea(doc, m, *now).intersected(within);
        if (area.empty()) return;
        auto next = std::make_shared<DynamicMask>(*m.dynamic);
        Layer& at = doc.layer(i);
        LayerMask& to = at.mask->at(k);
        Rect changed = render(to, *now, *next, area, within, step);
        next->seen = now;
        next->pending = false;
        next->revision = to.pixels.revision();
        next->x = to.x;
        next->y = to.y;
        to.dynamic = std::move(next);
        // Un contour progressif et le cadre d'un remplissage portent plus loin que les tuiles changées
        if (!changed.empty()) dirty = dirty.united(to.feather > 0 || at.fill ? doc.bounds() : changed);
    });
    return dirty;
}

Rect refreshFollowers(Document& doc)
{
    Rect dirty;
    for (int pass = 0; pass < 16; ++pass) {
        const Rect masks = refreshDynamicMasks(doc), maps = refreshDisplaceLinks(doc);
        dirty = dirty.united(masks).united(maps);
        if (maps.empty() || !hasDynamicMasks(doc)) break; // une carte refaite peut changer ce que lit un masque
    }
    return dirty;
}

Rect takeRefreshedMasks(std::vector<Layer>& layers, const Document& before, const Document& made)
{
    Rect dirty;
    for (int i = 0; i < std::min(before.layerCount(), made.layerCount()); ++i) {
        const Layer &was = before.layer(i), &now = made.layer(i);
        if (!hasDynamicMask(was) || !now.mask || now.mask->count() != was.mask->count()) continue;
        for (int k = 0; k < was.mask->count(); ++k) {
            const LayerMask &a = was.mask->at(k), &b = now.mask->at(k);
            if (!a.dynamic || a.dynamic == b.dynamic) continue;
            for (Layer& l : layers) {
                const int at = l.uid == was.uid && l.mask ? l.mask->indexOf(a.id) : -1;
                if (at < 0) continue;
                LayerMask& m = l.mask->at(at);
                if (m.dynamic != a.dynamic || m.pixels.revision() != a.pixels.revision() || m.x != a.x || m.y != a.y) continue;
                m.pixels = b.pixels;
                m.x = b.x;
                m.y = b.y;
                m.dynamic = b.dynamic;
                if (a.pixels.revision() != b.pixels.revision()) dirty = made.bounds();
            }
        }
    }
    return dirty;
}

std::optional<std::pair<float, float>> dynamicMaskHueAt(const Document& doc, int i, const DynamicMask& d, int x, int y, int size)
{
    if (!dynamicMaskRefusal(doc, i, d).empty() || !doc.bounds().contains(x, y)) return std::nullopt;
    const auto seen = sourceImage(doc, i, sourceOf(doc.layer(i), d), nullptr);
    const int side = std::max(size, 1);
    const Rect r = Rect{x - side / 2, y - side / 2, side, side}.intersected(doc.bounds());
    std::vector<float> px(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * 4);
    seen->compositeNative(r, px.data());
    std::array<double, 3> sum{};
    double weight = 0;
    for (size_t k = 0; k < px.size(); k += 4) {
        const double a = clamp01(px[k + 3]);
        if (a <= 0) continue;
        for (size_t c = 0; c < 3; ++c) sum[c] += a * px[k + c];
        weight += a;
    }
    if (!(weight > 0)) return std::nullopt;
    const std::array<float, 3> mean{static_cast<float>(sum[0] / weight), static_cast<float>(sum[1] / weight), static_cast<float>(sum[2] / weight)};
    const auto found = Reader{linearLight(seen->color.format)}.hue(mean.data());
    if (!(found.second > 1e-4f)) return std::nullopt; // l'arrondi d'un gris
    return found;
}

std::array<int, 256> dynamicMaskHistogram(const Document& doc, int i, const DynamicMask& d)
{
    std::array<int, 256> out{};
    if (!dynamicMaskRefusal(doc, i, d).empty()) return out;
    const auto seen = sourceImage(doc, i, sourceOf(doc.layer(i), d), nullptr);
    const Reader read{linearLight(seen->color.format)};
    const auto add = [&](const float* px, size_t count) {
        for (size_t k = 0; k < count; ++k, px += 4)
            if (px[3] > 0.f) ++out[static_cast<size_t>(std::lround(read.luminosity(px) * 255.f))];
    };
    constexpr int kSide = 1024;
    if (areaOf(doc.bounds()) <= static_cast<int64_t>(kSide) * kSide) {
        byStrips(*seen, doc.bounds(), [&](Rect s, const float* px) { add(px, static_cast<size_t>(areaOf(s))); });
        return out;
    }
    // Un filtre lit ses voisins : moins de carrés, plus grands
    const int cells = seen->filterMargin() >= 0 ? 4 : 16, side = kSide / cells;
    const auto starts = [&](int length) {
        const int n = std::clamp(length / side, 1, cells);
        std::vector<int> at;
        for (int k = 0; k < n; ++k) at.push_back(static_cast<int>((2 * int64_t{k} + 1) * length / (2 * n)) - side / 2);
        return at;
    };
    std::vector<float> px(static_cast<size_t>(side) * static_cast<size_t>(side) * 4);
    for (const int y : starts(doc.height()))
        for (const int x : starts(doc.width())) {
            const Rect r = Rect{x, y, side, side}.intersected(doc.bounds());
            seen->compositeNative(r, px.data());
            add(px.data(), static_cast<size_t>(areaOf(r)));
        }
    return out;
}

void adoptDynamicMasks(Document& doc)
{
    eachDynamic(doc, [&](int i, int k) {
        const Layer& l = std::as_const(doc).layer(i);
        const LayerMask& m = l.mask->at(k);
        if (m.dynamic->seen || m.dynamic->pending) return;
        auto next = std::make_shared<DynamicMask>(*m.dynamic);
        next->seen = sourceImage(doc, i, sourceOf(l, *next), nullptr);
        next->revision = m.pixels.revision();
        next->x = m.x;
        next->y = m.y;
        LayerMask& to = doc.layer(i).mask->at(k);
        to.pixels.setColor(coverageColor(doc.color.format.sample));
        to.dynamic = std::move(next);
    });
}

void scaleDynamicMasks(Document& doc, double sx, double sy)
{
    const auto k = static_cast<float>(std::sqrt(sx * sy));
    if (!(k > 0) || k == 1.f) return;
    eachDynamic(doc, [&](int i, int n) {
        LayerMask& m = doc.layer(i).mask->at(n);
        DynamicMask d = *m.dynamic;
        d.fine = std::min(d.fine * k, DynamicMask::kMaxRadius);
        d.coarse = std::min(d.coarse * k, DynamicMask::kMaxRadius);
        setDynamicMask(m, d);
    });
}

void paintHueMasks(std::vector<Layer>& layers)
{
    for (Layer& l : layers)
        if (l.mask) l.mask->each([](LayerMask& m) {
            if (m.dynamic && m.dynamic->kind == Kind::Hue) paintedMask(m);
        });
}

void dynamicMaskValues(const Document& seen, const DynamicMask& d, Rect r, float* out)
{
    if (r.empty()) return;
    if (d.kind == Kind::Band) return bandValues(seen, d, r, out);
    const PixelValue value(d, linearLight(seen.color.format));
    byStrips(seen, r, [&](Rect s, const float* px) {
        eachRow(s.h, [&](size_t y) {
            const float* p = px + y * static_cast<size_t>(s.w) * 4;
            float* to = out + (static_cast<size_t>(s.y - r.y) + y) * static_cast<size_t>(r.w);
            for (int x = 0; x < s.w; ++x, p += 4) to[x] = value(p);
        });
    });
}

std::optional<Rect> seenChange(const Document& old, const Document& now)
{
    if (old.width() != now.width() || old.height() != now.height() || old.layerCount() != now.layerCount()) return std::nullopt;
    if (old.light.angle != now.light.angle || old.light.altitude != now.light.altitude || !(old.color == now.color)) return std::nullopt;
    Rect area;
    const auto grow = [](const Rect& r, int by) { return r.empty() ? r : Rect{r.x - by, r.y - by, r.w + 2 * by, r.h + 2 * by}; };
    // Les tuiles changées d'une image ; déplacée, tout ce qu'elle couvrait et couvre. Faux : elle change aussi ailleurs
    const auto compare = [&](const Plane& p, const Plane& q, int halo) {
        if (p.pixels.fillValue() != q.pixels.fillValue()) return false;
        if (p.x != q.x || p.y != q.y) {
            area = area.united(grow(p.bounds().united(q.bounds()), halo));
            return true;
        }
        if (p.pixels.revision() == q.pixels.revision()) return true;
        const auto missing = [&](const TileBuffer& from, const TileBuffer& in) {
            for (const auto& [key, tile] : from.tiles())
                if (in.tile(tileKeyX(key), tileKeyY(key)) != tile.get())
                    area = area.united(grow(Rect{tileKeyX(key) * kTile, tileKeyY(key) * kTile, kTile, kTile}.translated(p.x, p.y), halo));
        };
        missing(p.pixels, q.pixels);
        missing(q.pixels, p.pixels);
        return true;
    };
    for (int i = 0; i < now.layerCount(); ++i) {
        const Layer &p = old.layer(i), &q = now.layer(i);
        const bool moved = p.x != q.x || p.y != q.y;
        // Un contenu calculé depuis la place du calque, sans pixels à comparer, change partout avec elle
        if (!sameSeenSettings(p, q) || (moved && !q.hasPixels() && !q.group) || !compare(p, q, 0) || p.mask.has_value() != q.mask.has_value()) return std::nullopt;
        if (!p.mask) continue;
        if (p.mask->count() != q.mask->count()) return std::nullopt;
        for (int k = 0; k < p.mask->count(); ++k) {
            const LayerMask &m = p.mask->at(k), &n = q.mask->at(k);
            if (m.enabled != n.enabled || m.density != n.density || m.feather != n.feather || m.inverted != n.inverted || m.op != n.op) return std::nullopt;
            const bool other = m.x != n.x || m.y != n.y || m.pixels.revision() != n.pixels.revision();
            if (other && q.fill) return std::nullopt; // le cadre d'un dégradé suit son masque
            if (!compare(m, n, n.feather > 0 ? 3 * (static_cast<int>(std::ceil(featherSigma(n.feather))) + 1) : 0)) return std::nullopt;
        }
    }
    area = area.intersected(grow(now.bounds(), std::max(now.width(), now.height())));
    if (area.empty()) return Rect{};
    // Ce que les réglages, les filtres et les styles portent plus loin
    for (int i = 0; i < now.layerCount(); ++i)
        if (const Layer& l = now.layer(i); l.adjustment && l.opacity && now.shown(i) &&
                                           (l.adjustment->needsFullFrame() || (l.adjustment->kind == Adjustment::Kind::ClarityDehaze && dehazeReadsImage(l.adjustment->dehaze))))
            return std::nullopt;
    if (old.effectFrames() != now.effectFrames()) return std::nullopt;
    return grow(area, std::max(0, now.filterMargin(-1, true)) + now.styleMargin()).intersected(now.bounds());
}

} // namespace img

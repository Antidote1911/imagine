#include "autoalign.h"

#include "colormode.h"
#include "direct.h"
#include "fileformat.h"
#include "fill.h"
#include "focusstack.h"
#include "geometry.h"
#include "inpaint.h"
#include "layermask.h"
#include "nativepixels.h"
#include "parallel.h"
#include "projection.h"
#include "transform.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numeric>

namespace img {

namespace {

using pano::Layout;
using pano::Placement;
using pano::Region;

constexpr int kRegisterSide = 1200; // côté des images où l'on cherche les points
constexpr int kDirectSide = 2048;   // … où l'on compare les intensités
constexpr int kVignetteSide = 1024; // … où l'on estime le vignetage
constexpr int64_t kMaxBlendBytes = int64_t{4} << 30;

// ---------------------------------------------------------------- pixels

PixelFormat formatOf(const Plane& p) { return p.pixels.color() ? p.pixels.color()->format : PixelFormat{}; }

// Valeurs du document sur le rectangle r, alpha droit en dernier (format.channels() par pixel)
void readValues(const Plane& p, Rect r, float* out)
{
    const Rect local = r.translated(-p.x, -p.y);
    if (const auto& c = p.pixels.color()) readNative(p.pixels, *c, local, out);
    else readRgba(p.pixels, nullptr, local, out);
}
void writeValues(Plane& p, Rect r, const float* in)
{
    const Rect local = r.translated(-p.x, -p.y);
    if (const auto& c = p.pixels.color()) writeNative(p.pixels, *c, local, in);
    else writeRgba(p.pixels, nullptr, local, in);
}

float clampSample(float v, PixelFormat f) { return f.sample == SampleType::F32 ? v : std::clamp(v, 0.f, 1.f); }
// Valeur éclaircie du facteur f : en CMJN, la lumière et non l'encre
float scaleSample(float v, float f, PixelFormat fmt) { return clampSample(fmt.mode == ColorMode::Cmyk ? 1 - (1 - v) * f : v * f, fmt); }

// Luminance et couverture de la zone, moyennées par blocs de k × k pixels
pano::Gray grayOf(const Plane& p, Rect area, int k)
{
    pano::Gray g;
    g.w = std::max(1, (area.w + k - 1) / k);
    g.h = std::max(1, (area.h + k - 1) / k);
    const auto cells = static_cast<size_t>(g.w) * static_cast<size_t>(g.h);
    g.luma.resize(cells);
    std::vector<uint8_t> valid(cells);
    parallelFor(static_cast<size_t>(g.h), [&](size_t cy) {
        const Rect band = Rect{area.x, area.y + static_cast<int>(cy) * k, area.w, k}.intersected(area);
        std::vector<float> px(static_cast<size_t>(band.w) * static_cast<size_t>(band.h) * 4), sum(static_cast<size_t>(g.w)), a(sum), n(sum);
        readRgba(p.pixels, p.pixels.color().get(), band.translated(-p.x, -p.y), px.data());
        for (int y = 0; y < band.h; ++y)
            for (int x = 0; x < band.w; ++x) {
                const float* q = px.data() + (static_cast<size_t>(y) * static_cast<size_t>(band.w) + static_cast<size_t>(x)) * 4;
                const auto c = static_cast<size_t>(x / k);
                sum[c] += (0.2126f * q[0] + 0.7152f * q[1] + 0.0722f * q[2]) * q[3];
                a[c] += q[3];
                n[c] += 1;
            }
        for (size_t c = 0; c < sum.size(); ++c) {
            const size_t i = cy * sum.size() + c;
            g.luma[i] = a[c] > 0 ? sum[c] / a[c] : 0;
            valid[i] = a[c] > 0.5f * n[c];
        }
    });
    if (std::find(valid.begin(), valid.end(), uint8_t{0}) != valid.end()) g.valid = std::move(valid);
    return g;
}

// ---------------------------------------------------------------- recalage

// Par points : pour des images prises de plusieurs vues. Rien si elles n'ont pas assez de détails communs.
std::optional<pano::Alignment> registerFeatures(const std::vector<std::pair<const Plane*, Rect>>& images, Layout layout, std::optional<size_t> reference,
                                                bool geometric, std::optional<double> focal35)
{
    int side = 1;
    for (const auto& [p, r] : images) side = std::max({side, r.w, r.h});
    const int k = std::max(1, (side + kRegisterSide - 1) / kRegisterSide);
    std::vector<pano::Features> feats;
    for (const auto& [p, r] : images) feats.push_back(pano::detect(grayOf(*p, r, k), 800));
    pano::AlignOptions o;
    o.layout = layout;
    o.reference = reference;
    o.geometric = geometric;
    if (focal35 && *focal35 > 0) o.focal = *focal35 / 36 * side / k;
    auto a = pano::align(feats, pano::matchPairs(feats), o);
    if (!a) return std::nullopt;
    for (auto& p : a->placements)
        if (p) p = p->scaled(k);
    a->focal *= k;
    a->rms *= k;
    return a;
}

// Par intensité : des calques de même taille qui se superposent presque, de proche en proche depuis la référence
std::optional<pano::Alignment> registerIntensity(const std::vector<std::pair<const Plane*, Rect>>& images, Layout layout, size_t reference)
{
    pano::Motion motion = pano::Motion::Similarity;
    switch (layout) {
    case Layout::Reposition: motion = pano::Motion::Translation; break;
    case Layout::Auto:
    case Layout::Collage: layout = Layout::Collage; break;
    case Layout::Perspective: motion = pano::Motion::Homography; break;
    default: return std::nullopt;
    }
    const Rect area = images[reference].second;
    const int k = std::max(1, (std::max(area.w, area.h) + kDirectSide - 1) / kDirectSide);
    std::vector<pano::Gray> planes;
    for (const auto& [p, r] : images) planes.push_back(grayOf(*p, r, k));
    const double cells = static_cast<double>(planes[0].w) * planes[0].h;
    const Homography toCenter{{1, 0, area.w / 2.0, 0, 1, area.h / 2.0, 0, 0, 1}};
    pano::Alignment out;
    out.layout = layout;
    out.reference = reference;
    out.placements.resize(images.size());
    const auto place = [&](size_t i, const Homography& h) {
        Placement p;
        p.focal = std::max(area.w, area.h);
        p.center = {area.w / 2.0, area.h / 2.0};
        p.h = h * toCenter;
        out.placements[i] = p;
    };
    place(reference, {});
    for (const int dir : {1, -1}) {
        pano::Gray previous = planes[reference];
        pano::Pose pose;
        for (int i = static_cast<int>(reference) + dir; i >= 0 && i < static_cast<int>(images.size()); i += dir) {
            const auto at = static_cast<size_t>(i);
            const pano::Registration r = pano::registerDirect(previous, planes[at], motion, pose);
            // Trop peu en commun, ou deux vues sans rapport
            if (static_cast<double>(r.overlap) < 0.25 * cells || r.correlation < 0.5) return std::nullopt;
            pose = r.pose;
            previous = pano::warpGray(planes[at], pose);
            place(at, pose.matrix(area.w, area.h));
        }
    }
    return out;
}

// Les pixels du calque amenés à leur place
Plane warpPlaced(const Layer& source, const Placement& p)
{
    if (const auto m = p.matrix()) return projectPixels(source, *m, Resample::Bicubic);
    const Rect b = contentBounds(source);
    return forwardWarpedLayer(source, {double(b.x), double(b.y), double(b.right()), double(b.bottom())}, [&](double x, double y) { return p.forward(x, y); },
                              Resample::Bicubic);
}
void warpMask(LayerMask& mask, const Placement& p)
{
    if (const auto m = p.matrix()) {
        projectMask(mask, *m, Resample::Bilinear);
        return;
    }
    const Layer diff = maskAsLayer(mask);
    const Rect b = contentBounds(diff);
    if (b.empty()) return;
    setMaskFromLayer(mask, forwardWarpedLayer(diff, {double(b.x), double(b.y), double(b.right()), double(b.bottom())},
                                              [&](double x, double y) { return p.forward(x, y); }, Resample::Bilinear));
}

// ---------------------------------------------------------------- vignetage

float labCurve(float t)
{
    constexpr float e = 6.f / 29;
    return t > e * e * e ? std::cbrt(t) : t / (3 * e * e) + 4.f / 29;
}
float labCurveInverse(float f)
{
    constexpr float e = 6.f / 29;
    return f > e ? f * f * f : 3 * e * e * (f - 4.f / 29);
}

// La lumière du calque et sa couverture, moyennées par blocs de k × k sur une grille calée à l'origine : celle que
// laissent passer les encres en CMJN, la clarté en Lab
Region lightOf(const Plane& p, int k)
{
    Region out;
    const PixelFormat f = formatOf(p);
    const auto n = static_cast<size_t>(f.channels());
    const size_t ch = f.mode == ColorMode::Cmyk ? 3 : f.mode == ColorMode::Lab ? 1 : n - 1;
    out.ch = static_cast<int>(ch);
    const Rect b = contentBounds(p);
    if (b.empty()) return out;
    out.x0 = floorDiv(b.x, k), out.y0 = floorDiv(b.y, k);
    out.w = floorDiv(b.right() - 1, k) + 1 - out.x0, out.h = floorDiv(b.bottom() - 1, k) + 1 - out.y0;
    out.px.resize(out.count() * ch);
    out.alpha.resize(out.count());
    parallelFor(static_cast<size_t>(out.h), [&](size_t cy) {
        const Rect band{out.x0 * k, (out.y0 + static_cast<int>(cy)) * k, out.w * k, k};
        std::vector<float> px(static_cast<size_t>(band.w) * static_cast<size_t>(k) * n);
        readValues(p, band, px.data());
        for (size_t i = 0; i * n < px.size(); ++i) {
            const float* q = px.data() + i * n;
            const size_t cell = cy * static_cast<size_t>(out.w) + i % static_cast<size_t>(band.w) / static_cast<size_t>(k);
            out.alpha[cell] += q[n - 1];
            for (size_t c = 0; c < ch; ++c) {
                const float light = f.mode == ColorMode::Cmyk ? (1 - q[c]) * (1 - q[3])
                                    : f.mode == ColorMode::Lab ? linearToSrgb(std::max(labCurveInverse((q[0] * 100 + 16) / 116), 0.f))
                                                               : q[c];
                out.px[cell * ch + c] += light * q[n - 1];
            }
        }
        for (size_t cell = cy * static_cast<size_t>(out.w); cell < (cy + 1) * static_cast<size_t>(out.w); ++cell) {
            for (size_t c = 0; c < ch; ++c) out.px[cell * ch + c] = out.alpha[cell] > 0 ? out.px[cell * ch + c] / out.alpha[cell] : 0;
            out.alpha[cell] /= static_cast<float>(k * k);
        }
    });
    return out;
}

// Vignetage commun aux calques déjà posés, d'après leurs recouvrements ; size : la taille des photos
std::array<double, 2> estimateVignette(const std::vector<std::pair<const Plane*, Placement>>& layers, std::pair<int, int> size)
{
    Rect area;
    for (const auto& [p, pl] : layers) area = area.united(contentBounds(*p));
    if (area.empty()) return {0, 0};
    const int k = std::max(1, (std::max(area.w, area.h) + kVignetteSide - 1) / kVignetteSide);
    std::vector<Region> regions;
    pano::Geometry geometry;
    for (const auto& [p, pl] : layers) {
        regions.push_back(lightOf(*p, k));
        Placement small = pl;
        small.h = Homography{{1.0 / k, 0, 0, 0, 1.0 / k, 0, 0, 0, 1}} * pl.h;
        geometry.placements.push_back(small);
        geometry.sizes.push_back(size);
    }
    return pano::photometric(regions, &geometry, true, true).vignette;
}

void brighten(float* q, float f, PixelFormat fmt)
{
    const auto colors = static_cast<size_t>(fmt.colors());
    if (fmt.mode == ColorMode::Cmyk) {
        // Les encres s'éclaircissent tant qu'elles le peuvent ; le noir, autant que la lumière la plus vive le demande
        std::array<float, 3> light;
        for (size_t c = 0; c < 3; ++c) light[c] = clampSample((1 - q[c]) * (1 - q[3]) * f, fmt);
        const float k = std::max(std::min(q[3], 1 - std::max({light[0], light[1], light[2], 0.f})), 0.f);
        if (k >= 1) return;
        for (size_t c = 0; c < 3; ++c) q[c] = clampSample(1 - light[c] / (1 - k), fmt);
        q[3] = k;
        return;
    }
    if (fmt.mode == ColorMode::Lab) {
        const float fy = (q[0] * 100 + 16) / 116, a = q[1] * 255 - 128, b = q[2] * 255 - 128;
        const std::array<float, 3> xyz{labCurveInverse(fy + a / 500), labCurveInverse(fy), labCurveInverse(fy - b / 200)};
        if (xyz[1] <= 0) return;
        const float grow = srgbToLinear(scaleSample(linearToSrgb(xyz[1]), f, fmt)) / xyz[1];
        const float nx = labCurve(xyz[0] * grow), ny = labCurve(xyz[1] * grow), nz = labCurve(xyz[2] * grow);
        q[0] = clampSample((116 * ny - 16) / 100, fmt);
        q[1] = clampSample((500 * (nx - ny) + 128) / 255, fmt);
        q[2] = clampSample((200 * (ny - nz) + 128) / 255, fmt);
        return;
    }
    for (size_t c = 0; c < colors; ++c) q[c] = scaleSample(q[c], f, fmt);
}

void removeVignette(Plane& p, const Placement& placement, std::pair<int, int> size, std::array<double, 2> vignette)
{
    const PixelFormat f = formatOf(p);
    const auto n = static_cast<size_t>(f.channels());
    const Rect b = contentBounds(p);
    const pano::Inverse inverse(placement);
    const pano::Photometric photo{{{1.f}}, vignette};
    std::vector<float> px;
    for (int y0 = b.y; y0 < b.bottom(); y0 += kTile) {
        const Rect band = Rect{b.x, y0, b.w, kTile}.intersected(b);
        const size_t stride = static_cast<size_t>(band.w) * n;
        px.resize(stride * static_cast<size_t>(band.h));
        readValues(p, band, px.data());
        parallelFor(static_cast<size_t>(band.h), [&](size_t y) {
            for (int x = 0; x < band.w; ++x) {
                float* q = px.data() + y * stride + static_cast<size_t>(x) * n;
                if (q[n - 1] > 0) brighten(q, photo.factor(0, 0, pano::sourceRadius2(inverse, size, band.x + x + 0.5, band.y + static_cast<double>(y) + 0.5)), f);
            }
        });
        writeValues(p, band, px.data());
    }
}
// Moins de 1 % jusque dans les coins : ce que laissent des calques qui se superposent presque
bool negligible(std::array<double, 2> v)
{
    for (int i = 0; i <= 10; ++i)
        if (const double r2 = i / 10.0; std::abs(v[0] * r2 + v[1] * r2 * r2) >= 0.01) return false;
    return true;
}

// ---------------------------------------------------------------- fusion

Region regionOf(const Plane& p, Rect canvas)
{
    Region r;
    const auto n = static_cast<size_t>(formatOf(p).channels()), ch = n - 1;
    r.ch = static_cast<int>(ch);
    const Rect b = contentBounds(p).intersected(canvas);
    if (b.empty()) return r;
    r.x0 = b.x - canvas.x, r.y0 = b.y - canvas.y, r.w = b.w, r.h = b.h;
    r.px.resize(r.count() * ch);
    r.alpha.resize(r.count());
    parallelFor(static_cast<size_t>(b.h), [&](size_t y) {
        std::vector<float> row(static_cast<size_t>(b.w) * n);
        readValues(p, {b.x, b.y + static_cast<int>(y), b.w, 1}, row.data());
        for (size_t x = 0; x < static_cast<size_t>(b.w); ++x) {
            const size_t i = y * static_cast<size_t>(b.w) + x;
            std::copy_n(row.data() + x * n, ch, r.px.data() + i * ch);
            r.alpha[i] = row[x * n + ch];
        }
    });
    return r;
}

// Ordre des raccords : la référence, puis les autres par distance de leur centre au sien
std::vector<size_t> seamOrder(const std::vector<Region>& regions, size_t reference)
{
    const auto distance = [&](size_t i) {
        const Region &a = regions[i], &b = regions[reference];
        return std::hypot(a.x0 + a.w / 2.0 - b.x0 - b.w / 2.0, a.y0 + a.h / 2.0 - b.y0 - b.h / 2.0);
    };
    std::vector<size_t> order(regions.size());
    std::iota(order.begin(), order.end(), size_t{0});
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        if ((a == reference) != (b == reference)) return a == reference;
        return distance(a) < distance(b);
    });
    return order;
}

// Poids de chaque image sur sa région : 1 dans la part que lui donnent les raccords, 0 ailleurs
std::vector<std::vector<float>> seamWeights(const std::vector<Region>& regions, int w, int h, const std::vector<size_t>& order)
{
    const int s = std::max(1, (std::max(w, h) + 999) / 1000), gw = (w + s - 1) / s, gh = (h + s - 1) / s;
    const size_t cells = static_cast<size_t>(gw) * static_cast<size_t>(gh), n = regions.size();
    std::vector<std::vector<float>> luma(n, std::vector<float>(cells));
    std::vector<std::vector<uint8_t>> cover(n, std::vector<uint8_t>(cells));
    parallelFor(n, [&](size_t i) {
        const Region& r = regions[i];
        const auto ch = static_cast<size_t>(r.ch);
        std::vector<float> sum(cells), a(cells), count(cells);
        for (int y = 0; y < r.h; ++y)
            for (int x = 0; x < r.w; ++x) {
                const size_t g = static_cast<size_t>((r.y0 + y) / s) * static_cast<size_t>(gw) + static_cast<size_t>((r.x0 + x) / s);
                const size_t k = static_cast<size_t>(y) * static_cast<size_t>(r.w) + static_cast<size_t>(x);
                sum[g] += std::accumulate(r.px.begin() + static_cast<std::ptrdiff_t>(k * ch), r.px.begin() + static_cast<std::ptrdiff_t>((k + 1) * ch), 0.f) / static_cast<float>(ch);
                a[g] += r.alpha[k];
                count[g] += 1;
            }
        for (size_t g = 0; g < cells; ++g) {
            if (!(count[g] > 0)) continue;
            luma[i][g] = sum[g] / count[g];
            cover[i][g] = a[g] / static_cast<float>(s * s) > 0.98f;
        }
    });
    const std::vector<int> labels = pano::seamLabels(gw, gh, luma, cover, order);
    const auto covers = [&](size_t j, int x, int y) {
        const Region& r = regions[j];
        const int lx = x - r.x0, ly = y - r.y0;
        return lx >= 0 && ly >= 0 && lx < r.w && ly < r.h && r.alpha[static_cast<size_t>(ly) * static_cast<size_t>(r.w) + static_cast<size_t>(lx)] >= 0.5f;
    };
    std::vector<std::vector<float>> out(n);
    for (size_t i = 0; i < n; ++i) {
        const Region& r = regions[i];
        out[i].resize(r.count());
        parallelFor(static_cast<size_t>(r.h), [&](size_t ly) {
            const int y = r.y0 + static_cast<int>(ly);
            for (int lx = 0; lx < r.w; ++lx) {
                const int x = r.x0 + lx;
                if (!covers(i, x, y)) continue;
                const int label = labels[static_cast<size_t>(y / s) * static_cast<size_t>(gw) + static_cast<size_t>(x / s)];
                bool mine = label == static_cast<int>(i);
                // L'image de la case ne couvre pas ce pixel : la première qui le couvre, dans l'ordre des raccords
                if (!mine && (label < 0 || !covers(static_cast<size_t>(label), x, y)))
                    mine = *std::find_if(order.begin(), order.end(), [&](size_t j) { return covers(j, x, y); }) == i;
                out[i][ly * static_cast<size_t>(r.w) + static_cast<size_t>(lx)] = mine ? 1.f : 0.f;
            }
        });
    }
    return out;
}

struct Blend {
    std::vector<std::vector<float>> weights;
    std::vector<float> colour, cover; // image fusionnée de la zone
};
// Gains, vignetage, raccords et fusion ; les régions gardent leurs couleurs corrigées
Blend seamBlend(std::vector<Region>& regions, Rect canvas, size_t reference, bool seamless, const pano::Geometry* geometry, PixelFormat fmt)
{
    const pano::Photometric photo = pano::photometric(regions, geometry, seamless, geometry != nullptr);
    const bool falloff = photo.vignette != std::array<double, 2>{0, 0};
    for (size_t i = 0; i < regions.size(); ++i) {
        Region& r = regions[i];
        const auto ch = static_cast<size_t>(r.ch);
        if (!falloff && std::ranges::all_of(photo.gains[i], [](float g) { return std::abs(g - 1) < 1e-6f; })) continue;
        std::optional<pano::Inverse> inverse;
        if (geometry) inverse.emplace(geometry->placements[i]);
        parallelFor(static_cast<size_t>(r.h), [&](size_t y) {
            for (int x = 0; x < r.w; ++x) {
                const double r2 = falloff ? pano::sourceRadius2(*inverse, geometry->sizes[i], r.x0 + x + 0.5, r.y0 + static_cast<double>(y) + 0.5) : 0;
                float* q = r.px.data() + (y * static_cast<size_t>(r.w) + static_cast<size_t>(x)) * ch;
                for (size_t c = 0; c < ch; ++c) q[c] = scaleSample(q[c], photo.factor(i, c, r2), fmt);
            }
        });
    }
    Blend out;
    out.weights = seamWeights(regions, canvas.w, canvas.h, seamOrder(regions, reference));
    if (!seamless) return out;
    std::tie(out.colour, out.cover) = pano::multiband(canvas.w, canvas.h, regions, out.weights, pano::blendLevels(canvas.w, canvas.h));
    for (float& v : out.colour) v = clampSample(v, fmt);
    return out;
}

// Pixels d'un calque : colour (ch par pixel) et alpha sur le rectangle r
void writeLayer(Plane& p, Rect r, size_t ch, const std::vector<float>& colour, const std::vector<float>& alpha)
{
    std::vector<float> px;
    for (int y0 = 0; y0 < r.h; y0 += kTile) {
        const int rows = std::min(kTile, r.h - y0);
        const size_t first = static_cast<size_t>(y0) * static_cast<size_t>(r.w), count = static_cast<size_t>(rows) * static_cast<size_t>(r.w);
        px.assign(count * (ch + 1), 0.f);
        for (size_t i = 0; i < count; ++i)
            if (const float a = alpha[first + i]; a > 0) {
                std::copy_n(colour.data() + (first + i) * ch, ch, px.data() + i * (ch + 1));
                px[i * (ch + 1) + ch] = a;
            }
        writeValues(p, {r.x, r.y + y0, r.w, rows}, px.data());
    }
    p.pixels.pruneEmpty();
}

// Masque qui cache tout sauf les poids donnés sur le rectangle r
LayerMask maskOf(Rect r, const std::vector<float>& weights, SampleType depth)
{
    LayerMask m(0);
    writeCoverage(m.pixels, depth, r, weights.data());
    return m;
}

// L'image fusionnée du document, avec sa transparence
TileBuffer compositePixels(const Document& doc)
{
    if (!doc.color.format.plainRgb8()) return doc.nativePixels(doc.bounds(), false);
    TileBuffer out;
    std::vector<uint8_t> px;
    for (int y = 0; y < doc.height(); y += kTile) {
        const Rect band = Rect{0, y, doc.width(), kTile}.intersected(doc.bounds());
        px.assign(static_cast<size_t>(band.w) * static_cast<size_t>(band.h) * 4, 0);
        doc.composite(band, px.data(), static_cast<std::ptrdiff_t>(band.w) * 4);
        out.writeRect(band, px.data(), static_cast<std::ptrdiff_t>(band.w) * 4);
    }
    out.pruneEmpty();
    return out;
}

void unlock(Layer& l, const std::string& name)
{
    if (!l.background) return;
    l.background = false;
    l.name = name;
}

// Pose un nouveau calque juste au-dessus de l'entrée top (un calque ou un groupe entier) ; il devient le calque actif
int insertAbove(Document& doc, int top, const std::string& name)
{
    if (!doc.isGroup(top)) {
        doc.setActive(top);
        return doc.addLayer(name);
    }
    std::vector<Layer> layers = doc.layers();
    for (Layer& l : layers) l.selected = false;
    Layer l;
    l.name = name;
    l.depth = doc.depth(top);
    layers.insert(layers.begin() + top + 1, std::move(l));
    doc.restore(std::move(layers), top + 1, doc.selection());
    return top + 1;
}

// « base 1 », « base 2 »… : le premier nom libre
std::string freeName(const Document& doc, const std::string& base)
{
    for (int n = 1;; ++n)
        if (const std::string name = base + " " + std::to_string(n); std::ranges::none_of(doc.layers(), [&](const Layer& l) { return l.name == name; })) return name;
}

bool plainPixels(const Layer& l) { return l.hasPixels() && !l.text && !l.smart && !l.shape; }
// Un verrou empêche-t-il de déplacer le calque ? La position verrouillée de l'arrière-plan ne compte pas : il devient un
// calque ordinaire
bool pinned(const Layer& l) { return l.allLocks() & (LockAll | LockPixels | LockPosition); }
bool onlyPosition(const Layer& l) { return (l.allLocks() & (LockAll | LockPixels | LockPosition)) == LockPosition; }

// Le cadre où arrivent les coins de r, à 0,05 pixel près ; vide si un coin passe l'horizon
Rect mappedCorners(Rect r, const Homography& h)
{
    if (r.empty()) return {};
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    for (const auto& [x, y] : {std::pair{r.x, r.y}, {r.right(), r.y}, {r.x, r.bottom()}, {r.right(), r.bottom()}}) {
        if (!(h.m[6] * x + h.m[7] * y + h.m[8] > 1e-9)) return {};
        const auto [u, v] = h.apply(x, y);
        if (!(std::abs(u) < 1e9 && std::abs(v) < 1e9)) return {};
        x0 = std::min(x0, u), y0 = std::min(y0, v), x1 = std::max(x1, u), y1 = std::max(y1, v);
    }
    const int ix = static_cast<int>(std::floor(x0 + 0.05)), iy = static_cast<int>(std::floor(y0 + 0.05));
    return {ix, iy, static_cast<int>(std::ceil(x1 - 0.05)) - ix, static_cast<int>(std::ceil(y1 - 0.05)) - iy};
}

} // namespace

// ---------------------------------------------------------------- Alignement automatique des calques

std::vector<int> alignableLayers(const Document& doc)
{
    std::vector<int> out;
    if (doc.layerCount() == 0) return out;
    for (int i : doc.selectedLayers())
        if (plainPixels(doc.layer(i))) out.push_back(i);
    return out;
}

AutoAlignResult autoAlignLayers(Document& doc, const AutoAlignOptions& options, const std::string& background)
{
    AutoAlignResult out;
    using Error = AutoAlignResult::Error;
    const std::vector<int> ids = alignableLayers(doc);
    if (ids.size() < 2) {
        out.error = Error::TooFew;
        return out;
    }
    const bool vignette = options.vignette && options.layout != Layout::Collage && options.layout != Layout::Reposition;
    // La référence : l'arrière-plan sélectionné (sauf si un autre calque est verrouillé autrement qu'en position), sinon un
    // calque verrouillé, sinon le plus bas
    const auto named = std::find(ids.begin(), ids.end(), options.reference);
    const auto bg = std::find_if(ids.begin(), ids.end(), [&](int i) { return doc.layer(i).background; });
    const bool autoBackground = named == ids.end() && bg != ids.end() &&
                                std::ranges::all_of(ids, [&](int i) { return !pinned(doc.layer(i)) || onlyPosition(doc.layer(i)); });
    auto chosen = named != ids.end() ? named : autoBackground ? bg : std::find_if(ids.begin(), ids.end(), [&](int i) { return pinned(doc.layer(i)); });
    if (chosen == ids.end()) chosen = ids.begin();
    const auto ref = static_cast<size_t>(chosen - ids.begin());

    const Rect area = doc.bounds();
    std::vector<std::pair<const Plane*, Rect>> images;
    for (int i : ids) images.emplace_back(&doc.layer(i), area);
    // Par points d'abord (un panorama) ; des calques presque superposés n'en ont pas assez, et se recalent par intensité
    auto al = registerFeatures(images, options.layout, ref, options.geometric, options.focal35);
    if (!al) al = registerIntensity(images, options.layout, ref);
    const bool planar = al && al->layout != Layout::Cylindrical && al->layout != Layout::Spherical;
    // En projection plane la référence reste en place ; sinon tous les calques sont reprojetés
    std::vector<size_t> moves;
    for (size_t k = 0; al && k < ids.size(); ++k) {
        if (!al->placements[k]) ++out.unplaced;
        else if (k != ref || !planar) moves.push_back(k);
    }
    if (moves.empty()) {
        out.error = Error::NoDetail;
        return out;
    }
    for (size_t k : moves)
        if (const Layer& l = doc.layer(ids[k]); pinned(l) && !(autoBackground && onlyPosition(l))) {
            out.error = Error::Locked;
            out.layer = l.name;
            return out;
        }
    std::vector<Plane> pixels(ids.size());
    std::vector<uint8_t> moved(ids.size());
    for (size_t k : moves) pixels[k] = warpPlaced(doc.layer(ids[k]), *al->placements[k]), moved[k] = 1;

    const std::pair<int, int> size{area.w, area.h};
    const bool still = !moved[ref] && al->placements[ref];
    bool brightReference = false;
    if (vignette) {
        std::vector<std::pair<const Plane*, Placement>> layers;
        for (size_t k : moves) layers.emplace_back(&pixels[k], *al->placements[k]);
        Plane reference;
        if (still) {
            // La référence garde ses pixels, mais l'estimation la lit à sa place, distorsion comprise
            reference = doc.layer(ids[ref]);
            if (al->placements[ref]->k1 != 0) reference = warpPlaced(doc.layer(ids[ref]), *al->placements[ref]);
            layers.emplace_back(&reference, *al->placements[ref]);
        }
        const auto v = estimateVignette(layers, size);
        if (negligible(v)) {
            out.noVignette = true;
        } else {
            for (size_t k : moves) removeVignette(pixels[k], *al->placements[k], size, v);
            if (still && !doc.layer(ids[ref]).pixelsLocked()) {
                brightReference = true;
                pixels[ref] = doc.layer(ids[ref]);
                Placement flat = *al->placements[ref];
                flat.k1 = 0;
                removeVignette(pixels[ref], flat, size, v);
            }
        }
    }
    // La boîte des calques alignés ; en projection plane, sans la frange du rééchantillonnage
    Rect box;
    for (size_t k = 0; k < ids.size(); ++k) {
        if (!al->placements[k]) continue;
        const Rect own = contentBounds(doc.layer(ids[k]));
        Rect b = own;
        if (moved[k]) {
            b = contentBounds(pixels[k]);
            if (const auto m = al->placements[k]->matrix())
                if (const Rect t = b.intersected(mappedCorners(own, *m)); !t.empty()) b = t;
        }
        box = box.united(b);
    }
    // Elle arrive en (0, 0) et la zone de travail s'agrandit pour la contenir ; une référence verrouillée ne bouge pas
    Rect canvas = area;
    int shiftX = 0, shiftY = 0;
    if (!box.empty()) {
        if (pinned(doc.layer(ids[ref]))) {
            canvas.w = std::max(area.w, box.right()), canvas.h = std::max(area.h, box.bottom());
        } else {
            shiftX = -box.x, shiftY = -box.y;
            canvas.w = std::max(area.w, box.w), canvas.h = std::max(area.h, box.h);
            canvas.x = -std::clamp(shiftX, 0, canvas.w - area.w), canvas.y = -std::clamp(shiftY, 0, canvas.h - area.h);
        }
    }
    if (canvas.w > kMaxDocumentSide || canvas.h > kMaxDocumentSide) {
        out.error = Error::TooLarge;
        out.width = canvas.w, out.height = canvas.h;
        return out;
    }
    for (size_t k = 0; k < ids.size(); ++k) {
        Layer& l = doc.layer(ids[k]);
        if (moved[k]) unlock(l, background);
        if (moved[k] && l.mask) l.mask->each([&](LayerMask& m) { warpMask(m, *al->placements[k]); });
        if (moved[k] || (brightReference && k == ref)) static_cast<Plane&>(l) = std::move(pixels[k]);
    }
    const bool grew = canvas.w != area.w || canvas.h != area.h;
    if (!grew && shiftX == 0 && shiftY == 0) return out;
    // Tout le document suit l'origine de la zone de travail, les calques alignés un peu plus
    out.dx = -canvas.x, out.dy = -canvas.y;
    if (canvas != area) cropDocument(doc, canvas, false);
    const int ex = shiftX - out.dx, ey = shiftY - out.dy;
    for (size_t k = 0; k < ids.size(); ++k) {
        Layer& l = doc.layer(ids[k]);
        const bool placed = al->placements[k].has_value();
        if (placed && (ex || ey)) {
            l.x += ex, l.y += ey;
            mapVideoFrames(l, [&](Plane& p) { p.x += ex, p.y += ey; });
            if (l.mask) l.mask->each([&](LayerMask& m) { m.x += ex, m.y += ey; });
            if (l.vmask) translateVectorMask(*l.vmask, ex, ey);
        }
        if (grew || (placed ? shiftX || shiftY : out.dx || out.dy)) unlock(l, background);
    }
    if (grew && doc.hasBackground()) fillBehind(doc.layer(0), doc.bounds(), {255, 255, 255, 255});
    // Les calques de pixels qui n'étaient pas sélectionnés sont coupés à la zone de travail
    for (int i = 0; i < doc.layerCount(); ++i)
        if (Layer& l = doc.layer(i); plainPixels(l) && std::find(ids.begin(), ids.end(), i) == ids.end()) {
            l.pixels.clip(doc.bounds().translated(-l.x, -l.y));
            mapVideoFrames(l, [&](Plane& p) { p.pixels.clip(doc.bounds().translated(-p.x, -p.y)); });
        }
    return out;
}

// ---------------------------------------------------------------- Fusion automatique des calques

BlendSources blendSources(const Document& doc)
{
    BlendSources out;
    if (doc.layerCount() == 0) return out;
    const std::vector<int> selected = doc.selectedLayers();
    // Un seul groupe, simple, visible, au premier niveau, avec un seul calque de pixels visible
    int group = -1, child = -1, groups = 0;
    for (int i : selected)
        if (doc.isGroup(i)) group = i, ++groups;
    if (groups == 1) {
        const Layer& g = doc.layer(group);
        const std::vector<int> children = doc.childrenOf(group);
        if (g.depth == 0 && g.visible && !g.clipped && !g.frame && !g.mask && !g.vmask && !g.artboard && children.size() == 1 && doc.layer(children[0]).visible &&
            plainPixels(doc.layer(children[0])))
            child = children[0];
    }
    for (int i : selected) {
        if (i == child) continue;
        if (i == group && child >= 0) out.layers.push_back(child), out.entries.push_back(i);
        else if (plainPixels(doc.layer(i))) out.layers.push_back(i), out.entries.push_back(i);
    }
    return out;
}

bool canAutoBlend(const Document& doc)
{
    if (doc.layerCount() == 0) return false;
    for (int i : doc.selectedLayers())
        if (doc.layer(i).text || doc.layer(i).smart) return false;
    return blendSources(doc).layers.size() >= 2;
}

AutoBlendResult autoBlendLayers(Document& doc, const AutoBlendOptions& options, const std::string& background, const std::string& blended)
{
    AutoBlendResult out;
    using Error = AutoBlendResult::Error;
    if (!canAutoBlend(doc)) {
        out.error = Error::Unavailable;
        return out;
    }
    const BlendSources from = blendSources(doc);
    const auto& ids = from.layers;
    const PixelFormat fmt = doc.color.format;
    const auto ch = static_cast<size_t>(fmt.colors()), n = ch + 1;
    const auto pixels = [](Rect r) { return static_cast<int64_t>(r.w) * r.h; };
    // Les calques entiers, au-delà de la zone de travail aussi ; s'ils sont trop dispersés, la zone de travail seule
    Rect area;
    int64_t content = 0;
    for (int i : ids) {
        const Rect b = contentBounds(doc.layer(i));
        area = area.united(b);
        content += pixels(b);
    }
    const auto layers = static_cast<int64_t>(ids.size()), c64 = static_cast<int64_t>(n);
    const int64_t bytes = (layers * (c64 + 3) + c64 * 2 + (options.stack && options.seamless ? ((c64 * 2 + 7) * 4 + 2) / 3 : 0)) * 4;
    if (!(pixels(area) <= kMaxBlendBytes / bytes && pixels(area) <= std::max(content, pixels(doc.bounds())) * 2)) area = area.intersected(doc.bounds());
    if (area.empty()) out.error = Error::Empty;
    else if (pixels(area) > kMaxBlendBytes / bytes) out.error = Error::TooLarge;
    if (!out.ok()) return out;

    const size_t count = static_cast<size_t>(area.w) * static_cast<size_t>(area.h);
    const bool keepBackground = !options.stack && ids.size() == 2;
    std::vector<std::vector<float>> weights;
    std::vector<float> colour, cover, backgroundAlpha;
    if (options.stack) {
        std::vector<std::vector<float>> images, luma, alpha;
        for (int i : ids) {
            const Layer& l = doc.layer(i);
            images.emplace_back(count * n);
            readValues(l, area, images.back().data());
            std::vector<float> rgba(count * 4), lum(count), a(count);
            readRgba(l.pixels, l.pixels.color().get(), area.translated(-l.x, -l.y), rgba.data());
            for (size_t k = 0; k < count; ++k) {
                lum[k] = 0.2126f * rgba[k * 4] + 0.7152f * rgba[k * 4 + 1] + 0.0722f * rgba[k * 4 + 2];
                a[k] = rgba[k * 4 + 3];
            }
            luma.push_back(std::move(lum));
            alpha.push_back(std::move(a));
        }
        weights = stackWeights(area.w, area.h, luma, alpha);
        if (options.seamless) {
            const std::vector<float> fused = fuseStack(area.w, area.h, static_cast<int>(n), images, luma, alpha);
            colour.resize(count * ch);
            cover.resize(count);
            for (size_t k = 0; k < count; ++k) {
                std::copy_n(fused.data() + k * n, ch, colour.data() + k * ch);
                cover[k] = fused[k * n + ch];
            }
        }
    } else {
        std::vector<Region> regions;
        for (int i : ids) regions.push_back(regionOf(doc.layer(i), area));
        Blend b = seamBlend(regions, area, 0, options.seamless, nullptr, fmt);
        // Sur toute la zone
        const auto spread = [&](const Region& r, const std::vector<float>& v) {
            std::vector<float> all(count);
            for (int y = 0; y < r.h; ++y)
                std::copy_n(v.data() + static_cast<size_t>(y) * static_cast<size_t>(r.w), r.w,
                            all.data() + static_cast<size_t>(r.y0 + y) * static_cast<size_t>(area.w) + static_cast<size_t>(r.x0));
            return all;
        };
        for (size_t k = 0; k < ids.size(); ++k) {
            weights.push_back(spread(regions[k], b.weights[k]));
            if (keepBackground && doc.layer(ids[k]).background) backgroundAlpha = spread(regions[k], regions[k].alpha);
        }
        colour = std::move(b.colour);
        cover = std::move(b.cover);
    }
    // Un panorama de deux calques laisse l'arrière-plan tel quel : l'autre ne se voit que là où il n'a pas de pixels
    if (!backgroundAlpha.empty())
        for (size_t k = 0; k < ids.size(); ++k)
            if (!doc.layer(ids[k]).background)
                for (size_t i = 0; i < count; ++i) weights[k][i] *= 1 - backgroundAlpha[i];
    // Deux images empilées sans fondu : celle du dessous reste visible partout
    const bool revealBottom = options.stack && !options.seamless && ids.size() == 2 && std::ranges::none_of(ids, [&](int i) { return doc.layer(i).mask.has_value(); });
    for (size_t k = 0; k < ids.size(); ++k) {
        Layer& l = doc.layer(ids[k]);
        if (l.background && keepBackground) continue;
        unlock(l, background);
        l.mask = revealBottom && k == 0 ? LayerMask(255) : maskOf(area, weights[k], doc.color.format.sample);
    }
    if (options.seamless) {
        const int at = insertAbove(doc, from.entries.back(), freeName(doc, blended));
        writeLayer(doc.layer(at), area, ch, colour, cover);
    }
    return out;
}

int stampEntries(Document& doc, const std::vector<int>& entries, const std::string& name)
{
    // Les entrées visibles, seules dans un document de même taille
    Document solo(doc.width(), doc.height());
    solo.color = doc.color;
    solo.light = doc.light;
    solo.resolution = doc.resolution;
    std::vector<Layer> layers;
    for (int e : entries) {
        if (!doc.layer(e).visible) continue;
        for (int i = doc.subtreeStart(e); i <= e; ++i) {
            layers.push_back(doc.layer(i));
            layers.back().depth -= doc.depth(e);
        }
    }
    if (layers.empty()) return -1;
    solo.restore(std::move(layers), 0);
    const int at = insertAbove(doc, entries.back(), name);
    doc.layer(at).pixels = compositePixels(solo);
    return at;
}

// ---------------------------------------------------------------- Photomerge

namespace {

// L'image aplatie d'un document, dans un calque au format commun (le raccord se calcule en RVB ou en gris)
Document flattened(const Document& d, const std::string& name, const DocumentColor* common)
{
    Document out(d.width(), d.height());
    out.color = d.color;
    out.resolution = d.resolution;
    out.addLayer(name);
    out.layer(0).pixels = compositePixels(d);
    if (d.color.format.mode == ColorMode::Multichannel) out.channels = d.channels;
    ColorMode mode = common ? common->format.mode : d.color.format.mode;
    if (mode == ColorMode::Cmyk || mode == ColorMode::Lab || mode == ColorMode::Multichannel || mode == ColorMode::Indexed) mode = ColorMode::Rgb;
    if (mode == ColorMode::Bitmap || mode == ColorMode::Duotone) mode = ColorMode::Grayscale;
    convertMode(out, mode, false, name);
    if (common) convertDepth(out, common->format.sample, false, name, name);
    out.channels.clear();
    Layer& l = out.layer(0);
    l.name = name;
    l.background = false;
    if (common) out.color = *common;
    return out;
}

// Remplit les pixels transparents de l'image fusionnée d'après son contenu, en petit pour un grand panorama
std::vector<float> filledColour(int w, int h, size_t ch, const std::vector<float>& colour, const std::vector<float>& cover)
{
    const auto k = static_cast<int>(std::max(1.0, std::ceil(std::sqrt(static_cast<double>(w) * h / 1.5e6))));
    const int sw = (w + k - 1) / k, sh = (h + k - 1) / k;
    const auto cells = static_cast<size_t>(sw) * static_cast<size_t>(sh), width = static_cast<size_t>(w);
    std::vector<float> small(cells * ch), a(cells), n(cells);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * width + static_cast<size_t>(x), s = static_cast<size_t>(y / k) * static_cast<size_t>(sw) + static_cast<size_t>(x / k);
            for (size_t c = 0; c < ch; ++c) small[s * ch + c] += colour[i * ch + c] * cover[i];
            a[s] += cover[i];
            n[s] += 1;
        }
    std::vector<uint8_t> hole(cells);
    for (size_t s = 0; s < cells; ++s) {
        for (size_t c = 0; c < ch; ++c) small[s * ch + c] = a[s] > 0 ? small[s * ch + c] / a[s] : 0;
        hole[s] = a[s] / n[s] < 0.99f;
    }
    const std::vector<float> filled = fillFromContent(sw, sh, static_cast<int>(ch), small, hole, ColorFit::standard(), 1);
    std::vector<float> out(colour.size());
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        const float fy = std::clamp((static_cast<float>(y) + 0.5f) / static_cast<float>(k) - 0.5f, 0.f, static_cast<float>(sh - 1));
        const auto y0 = static_cast<size_t>(fy), y1 = std::min(y0 + 1, static_cast<size_t>(sh - 1));
        const float ty = fy - static_cast<float>(y0);
        for (size_t x = 0; x < width; ++x) {
            const float fx = std::clamp((static_cast<float>(x) + 0.5f) / static_cast<float>(k) - 0.5f, 0.f, static_cast<float>(sw - 1));
            const auto x0 = static_cast<size_t>(fx), x1 = std::min(x0 + 1, static_cast<size_t>(sw - 1));
            const float tx = fx - static_cast<float>(x0), al = cover[y * width + x];
            for (size_t c = 0; c < ch; ++c) {
                const auto at = [&](size_t xx, size_t yy) { return filled[(yy * static_cast<size_t>(sw) + xx) * ch + c]; };
                const float v = (at(x0, y0) * (1 - tx) + at(x1, y0) * tx) * (1 - ty) + (at(x0, y1) * (1 - tx) + at(x1, y1) * tx) * ty;
                out[(y * width + x) * ch + c] = colour[(y * width + x) * ch + c] * al + v * (1 - al);
            }
        }
    });
    return out;
}

// Sans point commun, les images restent chacune à l’origine du panorama. Un masque
// révèle les images du dessous là où elles sont opaques (PhotoCraft #16709).
void blendUnaligned(Document& doc, const std::vector<MergeSource>& sources)
{
    const size_t n = sources.size();
    int width = 0;
    for (const auto& source : sources) width = std::max(width, source.doc.width());
    for (int i = 0; i < doc.layerCount(); ++i) doc.layer(i).mask.emplace(0);
    // Une bande à la fois, sans créer d’image pleine taille pour chaque masque.
    std::vector<uint8_t> covered(static_cast<size_t>(width) * kTile);
    std::vector<float> mask(covered.size()), rgba(covered.size() * 4);
    for (int y = 0; y < doc.height(); y += kTile) {
        std::fill(covered.begin(), covered.end(), 0);
        for (size_t i = 0; i < n; ++i) {
            const Document& source = sources[n - 1 - i].doc;
            if (source.height() <= y) continue;
            const Rect band{0, y, source.width(), std::min(kTile, source.height() - y)};
            Layer& l = doc.layer(static_cast<int>(i));
            readRgba(l.pixels, l.pixels.color().get(), band, rgba.data());
            bool visible = false;
            for (int row = 0; row < band.h; ++row)
                for (int x = 0; x < band.w; ++x) {
                    const size_t pos = static_cast<size_t>(row) * band.w + x;
                    auto& opaque = covered[static_cast<size_t>(row) * width + x];
                    mask[pos] = opaque ? 0.f : 1.f;
                    visible |= !opaque;
                    if (rgba[4 * pos + 3] >= 1) opaque = 1;
                }
            if (visible) writeCoverage(l.mask->pixels, doc.color.format.sample, band, mask.data());
        }
    }
}

bool panoramaFits(double w, double h) { return w > 0 && h > 0 && w <= 30000 && h <= 30000 && w * h <= 6e8; }

// La mémoire que demande un panorama de canvas pixels, dont les images posées en couvrent placed : la plus grande de ses étapes
// (PhotoCraft, estimate_photomerge_memory)
uint64_t panoramaMemory(double sources, double placed, double canvas, const PixelFormat& format, const PhotomergeOptions& options)
{
    const double pixel = 4 + (format.plainRgb8() ? 0 : format.pixelBytes()), ch = format.colors();
    const double layers = placed * (pixel + 1);
    if (!options.blend) return static_cast<uint64_t>(sources * pixel + layers);
    const double regions = placed * (ch + 2) * 4, bands = canvas * (ch + 1) * 4 * 4 / 3; // couleurs, opacité et poids ; pyramides
    const double drawn = canvas * (ch + 1) * 4 + layers + canvas * pixel * (options.fill ? 2 : 1);
    return static_cast<uint64_t>(std::max({sources * pixel + layers, regions + layers, regions + bands + canvas * ch * 4, regions + drawn}));
}

} // namespace

PhotomergeResult photomerge(std::vector<MergeSource> sources, const PhotomergeOptions& options, const std::string& merged)
{
    PhotomergeResult out;
    const size_t n = sources.size();
    if (n < 2) return out;
    for (size_t i = 0; i < n; ++i) sources[i].doc = flattened(sources[i].doc, sources[i].name, i ? &sources[0].doc.color : nullptr);
    const DocumentColor color = sources[0].doc.color;
    std::vector<std::pair<const Plane*, Rect>> images;
    for (MergeSource& s : sources) images.emplace_back(&s.doc.layer(0), s.doc.bounds());
    const auto al = registerFeatures(images, options.layout, std::nullopt, options.geometric, options.focal35);
    const auto create = [&](int w, int h) {
        out.doc.emplace(w, h);
        out.doc->color = color;
        out.doc->resolution = sources[0].doc.resolution;
    };
    if (!al) {
        // Aucune image ne s'aligne : côte à côte sur la zone de travail, 10 pixels entre elles, un calque chacune en (0, 0)
        out.aligned = false;
        out.unplaced = static_cast<int>(n);
        out.width = 10 * static_cast<int>(n - 1);
        for (const MergeSource& s : sources) out.width += s.doc.width(), out.height = std::max(out.height, s.doc.height());
        if (!panoramaFits(out.width, out.height)) return out;
        create(out.width, out.height);
        std::vector<Layer> layers;
        for (size_t i = n; i-- > 0;) layers.push_back(sources[i].doc.layer(0));
        out.doc->restore(std::move(layers), options.blend ? static_cast<int>(n) - 1 : 0);
        if (options.blend) {
            out.before = *out.doc;
            blendUnaligned(*out.doc, sources);
        }
        return out;
    }
    std::vector<size_t> placed;
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    for (size_t i = 0; i < n; ++i) {
        if (!al->placements[i]) {
            ++out.unplaced;
            continue;
        }
        placed.push_back(i);
        const auto b = al->placements[i]->bounds(sources[i].doc.width(), sources[i].doc.height());
        x0 = std::min(x0, b[0]), y0 = std::min(y0, b[1]), x1 = std::max(x1, b[2]), y1 = std::max(y1, b[3]);
    }
    const double cw = std::ceil(x1 - x0), chh = std::ceil(y1 - y0);
    out.width = static_cast<int>(std::clamp(cw, 0.0, 1e9)), out.height = static_cast<int>(std::clamp(chh, 0.0, 1e9));
    if (!panoramaFits(cw, chh)) return out;
    if (options.room) {
        double given = 0, covered = 0;
        for (const size_t i : placed) {
            const double w = sources[i].doc.width(), h = sources[i].doc.height();
            const auto b = al->placements[i]->bounds(w, h);
            given += w * h, covered += (b[2] - b[0]) * (b[3] - b[1]);
        }
        if (const uint64_t needed = panoramaMemory(given, covered, cw * chh, color.format, options); needed > options.room) {
            out.needed = needed;
            return out;
        }
    }
    create(out.width, out.height);
    const Rect canvas = out.doc->bounds();
    pano::Geometry geometry;
    for (size_t i : placed) {
        Layer& l = sources[i].doc.layer(0);
        geometry.placements.push_back(al->placements[i]->translated(-std::floor(x0), -std::floor(y0)));
        geometry.sizes.emplace_back(sources[i].doc.width(), sources[i].doc.height());
        static_cast<Plane&>(l) = warpPlaced(l, geometry.placements.back());
        l.pixels.clip(canvas.translated(-l.x, -l.y)); // rien ne dépasse d'un panorama
    }
    // Le premier fichier en haut
    std::vector<Layer> aligned;
    for (size_t i = n; i-- > 0;) aligned.push_back(sources[i].doc.layer(0));
    if (!options.blend) {
        out.doc->restore(std::move(aligned), 0);
        return out;
    }
    const auto ch = static_cast<size_t>(color.format.colors());
    std::vector<Region> regions;
    for (size_t i : placed) regions.push_back(regionOf(sources[i].doc.layer(0), canvas));
    const auto reference = static_cast<size_t>(std::find(placed.begin(), placed.end(), al->reference) - placed.begin());
    const Blend b = seamBlend(regions, canvas, reference, true, options.vignette ? &geometry : nullptr, color.format);
    std::vector<Layer> layers = aligned;
    for (size_t k = 0; k < placed.size(); ++k) {
        Region& r = regions[k];
        Layer& l = layers[n - 1 - placed[k]];
        // Les pixels fusionnés dans la part de l'image, les siens (exposition corrigée) ailleurs
        parallelFor(static_cast<size_t>(r.h), [&](size_t y) {
            for (size_t x = 0; x < static_cast<size_t>(r.w); ++x)
                if (const size_t i = y * static_cast<size_t>(r.w) + x; b.weights[k][i] > 0.5f)
                    std::copy_n(b.colour.data() + ((static_cast<size_t>(r.y0) + y) * static_cast<size_t>(canvas.w) + static_cast<size_t>(r.x0) + x) * ch, ch, r.px.data() + i * ch);
        });
        l.pixels.clear();
        l.x = l.y = 0;
        const Rect at{r.x0, r.y0, r.w, r.h};
        if (!at.empty()) writeLayer(l, at, ch, r.px, r.alpha);
        l.mask = maskOf(at, b.weights[k], out.doc->color.format.sample);
    }
    out.doc->restore(std::move(layers), static_cast<int>(n) - 1);
    if (!options.fill) {
        out.before = *out.doc;
        out.before->restore(std::move(aligned), static_cast<int>(n) - 1);
    } else {
        // Un calque rempli au-dessus ; ce qu'il a fallu remplir reste sélectionné
        const int top = insertAbove(*out.doc, static_cast<int>(n) - 1, merged);
        writeLayer(out.doc->layer(top), canvas, ch, filledColour(canvas.w, canvas.h, ch, b.colour, b.cover), std::vector<float>(b.cover.size(), 1.f));
        std::vector<uint8_t> hole(b.cover.size());
        for (size_t i = 0; i < hole.size(); ++i) hole[i] = b.cover[i] > 0 ? 0 : 255;
        if (Mask m = Mask::fromBytes(canvas.w, canvas.h, hole.data(), canvas.w); !m.empty()) out.doc->setSelection(std::move(m));
    }
    return out;
}

} // namespace img

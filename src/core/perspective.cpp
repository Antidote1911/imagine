#include "perspective.h"

#include "smartobject.h"

#include "layermask.h"
#include "parallel.h"
#include "projection.h"
#include "transform.h"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace img {

namespace {

constexpr double kMinForeshortening = 0.002; // variation de profondeur sous laquelle deux côtés sont parallèles
constexpr double kMaxEstimateRatio = 4.0;    // écart permis entre l'estimation et le plus long côté

std::optional<Homography> squareToQuad(const Quad& q)
{
    const auto [x0, y0] = q[0];
    const auto [x1, y1] = q[1];
    const auto [x2, y2] = q[2];
    const auto [x3, y3] = q[3];
    const double sx = x0 - x1 + x2 - x3, sy = y0 - y1 + y2 - y3;
    if (std::abs(sx) < 1e-12 && std::abs(sy) < 1e-12) return Homography{{x1 - x0, x3 - x0, x0, y1 - y0, y3 - y0, y0, 0, 0, 1}};
    const double dx1 = x1 - x2, dx2 = x3 - x2, dy1 = y1 - y2, dy2 = y3 - y2;
    const double den = dx1 * dy2 - dx2 * dy1;
    if (std::abs(den) < 1e-12) return std::nullopt;
    const double g = (sx * dy2 - dx2 * sy) / den, h = (dx1 * sy - sx * dy1) / den;
    return Homography{{x1 - x0 + g * x1, x3 - x0 + h * x3, x0, y1 - y0 + g * y1, y3 - y0 + h * y3, y0, g, h, 1}};
}

// Rectangle montré par le quadrilatère (Zhang et He, « Whiteboard scanning and image enhancement », 2007) : width
// garde assez d'échantillons dans les deux axes à chaque coin, horizontal ne regarde que l'axe horizontal
struct Estimate {
    double width, horizontal, aspect;
};
std::optional<Estimate> estimate(const Quad& q, std::array<double, 2> c)
{
    const auto hm = Homography::rectToQuad({0, 0, 1, 1}, q);
    if (!hm) return std::nullopt;
    const auto& [a, b, unused1, d, e, unused2, g, h, unused3] = hm->m;
    if (std::min(std::abs(g), std::abs(h)) < kMinForeshortening) return std::nullopt;
    const double ux = a - g * c[0], uy = d - g * c[1], vx = b - h * c[0], vy = e - h * c[1];
    const double focal2 = -(ux * vx + uy * vy) / (g * h);
    if (!std::isfinite(focal2) || focal2 <= 0) return std::nullopt;
    const double focal = std::sqrt(focal2);
    Estimate r{0, 0, std::hypot(std::hypot(ux, uy), g * focal) / std::hypot(std::hypot(vx, vy), h * focal)};
    for (const auto& [s, t, p] : {std::tuple{0, 0, q[0]}, {1, 0, q[1]}, {1, 1, q[2]}, {0, 1, q[3]}}) {
        const double depth = 1 + g * s + h * t;
        const double horizontal = std::hypot(a - p[0] * g, d - p[1] * g) / depth, vertical = std::hypot(b - p[0] * h, e - p[1] * h) / depth;
        r.horizontal = std::max(r.horizontal, horizontal);
        r.width = std::max({r.width, horizontal, vertical * r.aspect});
    }
    return r;
}

} // namespace

Homography Homography::operator*(const Homography& o) const
{
    Homography r;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
            double s = 0;
            for (int k = 0; k < 3; ++k) s += m[static_cast<size_t>(i * 3 + k)] * o.m[static_cast<size_t>(k * 3 + j)];
            r.m[static_cast<size_t>(i * 3 + j)] = s;
        }
    return r;
}

std::optional<Homography> Homography::inverted() const
{
    const std::array<double, 9> c{m[4] * m[8] - m[5] * m[7], m[2] * m[7] - m[1] * m[8], m[1] * m[5] - m[2] * m[4],
                                  m[5] * m[6] - m[3] * m[8], m[0] * m[8] - m[2] * m[6], m[2] * m[3] - m[0] * m[5],
                                  m[3] * m[7] - m[4] * m[6], m[1] * m[6] - m[0] * m[7], m[0] * m[4] - m[1] * m[3]};
    const double det = m[0] * c[0] + m[1] * c[3] + m[2] * c[6];
    if (std::abs(det) < 1e-12 || !std::isfinite(det)) return std::nullopt;
    Homography r;
    for (size_t i = 0; i < 9; ++i) r.m[i] = c[i] / det;
    return r;
}

std::optional<Homography> Homography::rectToQuad(std::array<double, 4> r, const Quad& q)
{
    const double w = r[2] - r[0], h = r[3] - r[1];
    if (w <= 0 || h <= 0) return std::nullopt;
    const auto sq = squareToQuad(q);
    if (!sq) return std::nullopt;
    return *sq * Homography{{1 / w, 0, -r[0] / w, 0, 1 / h, -r[1] / h, 0, 0, 1}};
}

bool convexQuad(const Quad& q)
{
    for (const auto& p : q)
        if (!std::isfinite(p[0]) || !std::isfinite(p[1])) return false;
    double area2 = 0;
    for (size_t i = 0; i < 4; ++i) {
        const auto &a = q[i], &b = q[(i + 1) % 4], &c = q[(i + 2) % 4];
        const double e1x = b[0] - a[0], e1y = b[1] - a[1], e2x = c[0] - b[0], e2y = c[1] - b[1];
        const double cross = e1x * e2y - e1y * e2x;
        if (std::isnan(cross) || cross <= 1e-3 * std::hypot(e1x, e1y) * std::hypot(e2x, e2y)) return false;
        area2 += a[0] * b[1] - b[0] * a[1];
    }
    return std::isfinite(area2) && area2 >= 2;
}

bool convexQuadAnyWinding(const Quad& q)
{
    return convexQuad(q) || convexQuad({q[0], q[3], q[2], q[1]});
}

std::pair<double, double> quadFreeSize(const Quad& q, std::array<double, 2> center)
{
    const auto len = [](std::array<double, 2> a, std::array<double, 2> b) { return std::hypot(b[0] - a[0], b[1] - a[1]); };
    const double edgeW = std::max(len(q[0], q[1]), len(q[3], q[2])), edgeH = std::max(len(q[0], q[3]), len(q[1], q[2]));
    const auto near = [](double v, double edge) { return std::isfinite(v) && v >= edge / kMaxEstimateRatio && v <= edge * kMaxEstimateRatio; };
    // Au-delà de quatre fois les plus longs côtés, la taille est ramenée à cette limite, proportions gardées
    if (const auto s = estimate(q, center); s && near(s->horizontal, edgeW) && near(s->horizontal / s->aspect, edgeH)) {
        const double width = std::min({s->width, edgeW * kMaxEstimateRatio, edgeH * kMaxEstimateRatio * s->aspect});
        return {width, width / s->aspect};
    }
    return {edgeW, edgeH};
}

// Un rectangle, tourné ou non : son redressement est affine, les formes, les remplissages et les textes le suivent tels quels
static bool isRectangle(const Quad& q)
{
    const double ux = q[1][0] - q[0][0], uy = q[1][1] - q[0][1], vx = q[3][0] - q[0][0], vy = q[3][1] - q[0][1];
    const double scale = std::max(std::hypot(ux, uy) * std::hypot(vx, vy), 1e-9);
    return std::abs(q[0][0] + q[2][0] - q[1][0] - q[3][0]) < 1e-6 && std::abs(q[0][1] + q[2][1] - q[1][1] - q[3][1]) < 1e-6 && std::abs((ux * vx + uy * vy) / scale) < 1e-9;
}

bool perspectiveCrop(Document& doc, const Quad& q, int width, int height, std::optional<Resample> method)
{
    if (!convexQuadAnyWinding(q) || width < 1 || height < 1) return false;
    // Arrivée → source : le pixel (i, j) du résultat est pris au point H(i + 0,5, j + 0,5) du document
    const auto h = Homography::rectToQuad({0, 0, static_cast<double>(width), static_cast<double>(height)}, q);
    if (!h) return false;
    const auto forward = h->inverted();
    if (!forward) return false;
    // Bicubique automatique (la préférence d'origine de Photoshop) : plus lisse quand l'image grandit, plus nette
    // sinon ; le document entier à sa taille reste tel quel
    ProjectionOptions options;
    options.crop = true;
    options.clip = Rect{0, 0, width, height};
    const Rect canvas = doc.bounds();
    const double cw = canvas.w, ch = canvas.h;
    const Resample asked = method.value_or(Resample::BicubicAutomatic);
    const bool variant = asked == Resample::BicubicAutomatic || asked == Resample::BicubicSmoother || asked == Resample::BicubicSharper;
    if (variant && doc.color.format.sample == SampleType::U8 && !(q == Quad{{{0, 0}, {cw, 0}, {cw, ch}, {0, ch}}} && width == canvas.w && height == canvas.h)) {
        double area2 = 0;
        for (size_t i = 0; i < 4; ++i) {
            const auto &a = q[i], &b = q[(i + 1) % 4];
            area2 += (a[0] - q[0][0]) * (b[1] - q[0][1]) - (b[0] - q[0][0]) * (a[1] - q[0][1]);
        }
        const bool smoother = asked == Resample::BicubicAutomatic ? static_cast<double>(width) * height > std::abs(area2) / 2 : asked == Resample::BicubicSmoother;
        options.keys = smoother ? ProjectionOptions::Keys::Smoother : ProjectionOptions::Keys::Sharper;
    }
    const auto project = [&](const Layer& l) {
        ProjectionOptions o = options;
        const Rect b = contentBounds(l);
        if (b.intersected(canvas) == b) o.canvas = canvas; // rien ne dépasse : le bord de la zone de travail se répète
        return projectPixels(l, *forward, withoutVariants(asked), o);
    };
    const bool straight = isRectangle(q);
    // Le contour d'une forme gardée suit la moyenne des deux échelles, comme dans Taille de l'image (PhotoCraft #11855)
    const double strokeScale = straight ? (width / std::hypot(q[1][0] - q[0][0], q[1][1] - q[0][1]) + height / std::hypot(q[3][0] - q[0][0], q[3][1] - q[0][1])) / 2 : 1;
    std::vector<Layer> layers = doc.layers();
    for (Layer& l : layers) {
        if (l.group) {
            l.x = l.y = 0;
            continue;
        }
        // Hors d'un rectangle, une forme, un remplissage ou un texte devient des pixels : rien de modifiable ne suit la perspective
        // (PhotoCraft #11800)
        if (!straight && (l.fill || l.shape || l.text)) {
            l.text.reset();
            const bool shape = l.shape;
            rasterizeFill(l, canvas);
            if (shape) rasterizeShapeStroke(l, canvas);
        }
        std::optional<LayerMask> mask = std::move(l.mask);
        l.fillRendering.reset();
        if (l.smart) {
            mapFilterMask(l, [&](LayerMask& m) { setMaskFromLayer(m, project(maskAsLayer(m))); });
            transformSmartObject(l, *forward);
        } else {
            l = project(l);
        }
        if (l.shape && l.stroke) l.stroke->width = static_cast<float>(l.stroke->width * strokeScale);
        if (mask) mask->each([&](LayerMask& m) { setMaskFromLayer(m, project(maskAsLayer(m))); });
        l.mask = std::move(mask);
    }
    mapVideoFrames(layers, doc.color, [&](Plane& p) {
        Layer l;
        static_cast<Plane&>(l) = std::move(p);
        p = static_cast<Plane&&>(project(l));
    });
    for (AlphaChannel& c : doc.channels) setMaskFromLayer(c.plane, project(maskAsLayer(c.plane)));
    // La sélection suit, échantillonnée en bilinéaire
    Mask selection;
    if (doc.hasSelection()) {
        const Mask& old = doc.selection();
        std::vector<uint8_t> out(static_cast<size_t>(width) * static_cast<size_t>(height));
        parallelFor(static_cast<size_t>(height), [&](size_t row) {
            const int j = static_cast<int>(row);
            for (int i = 0; i < width; ++i) {
                const auto [sx, sy] = h->apply(i + 0.5, j + 0.5);
                const double fx = sx - 0.5, fy = sy - 0.5;
                const int ix = static_cast<int>(std::floor(fx)), iy = static_cast<int>(std::floor(fy));
                const double tx = fx - ix, ty = fy - iy;
                const double v = old.at(ix, iy) * (1 - tx) * (1 - ty) + old.at(ix + 1, iy) * tx * (1 - ty) + old.at(ix, iy + 1) * (1 - tx) * ty +
                                 old.at(ix + 1, iy + 1) * tx * ty;
                out[row * static_cast<size_t>(width) + static_cast<size_t>(i)] = static_cast<uint8_t>(std::lround(std::clamp(v, 0.0, 255.0)));
            }
        });
        selection = Mask::fromBytes(width, height, out.data(), width);
    }
    doc.setSize(width, height);
    doc.restore(std::move(layers), doc.activeOrNone(), std::move(selection));
    mapDocumentPoints(doc, [&](double x, double y) { return forward->apply(x, y); }, forward->m);
    // Les échantillons sont attachés au centre des pixels. Un point peut sortir du cadre
    // ou se trouver sur l’horizon de la projection. Vérifier les bornes avant l’arrondi.
    size_t kept = 0;
    for (const auto& sampler : doc.samplers) {
        const auto [x, y] = forward->apply(sampler[0] + .5, sampler[1] + .5);
        if (x >= 0 && x < width && y >= 0 && y < height)
            doc.samplers[kept++] = {static_cast<int>(x), static_cast<int>(y), sampler[2]};
    }
    doc.samplers.resize(kept);
    return true;
}

Layer projectedLayer(const Layer& source, const Homography& forward, Resample method)
{
    return projectPixels(source, forward, method);
}

Mask projectedMask(const Mask& mask, const Homography& forward, Resample method, int width, int height)
{
    if (mask.empty() || width <= 0 || height <= 0) return {};
    // Le masque passe par un calque blanc dont il est l'alpha (comme transformedMask)
    const Rect b = mask.bounds();
    Layer l;
    std::vector<uint8_t> row(static_cast<size_t>(b.w)), px(static_cast<size_t>(b.w) * 4);
    for (int y = 0; y < b.h; ++y) {
        mask.readRow(b.y + y, b.x, b.w, row.data());
        for (int x = 0; x < b.w; ++x) std::fill_n(px.data() + static_cast<size_t>(x) * 4, 4, row[static_cast<size_t>(x)]);
        l.pixels.writeRect({b.x, b.y + y, b.w, 1}, px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
    }
    const Layer t = projectedLayer(l, forward, method);
    std::vector<uint8_t> out(static_cast<size_t>(width) * static_cast<size_t>(height));
    std::vector<uint8_t> line(static_cast<size_t>(width) * 4);
    for (int y = 0; y < height; ++y) {
        t.pixels.readRect({-t.x, y - t.y, width, 1}, line.data(), static_cast<std::ptrdiff_t>(width) * 4);
        for (int x = 0; x < width; ++x) out[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)] = line[static_cast<size_t>(x) * 4 + 3];
    }
    return Mask::fromBytes(width, height, out.data(), width);
}

void projectMask(LayerMask& mask, const Homography& forward, Resample method)
{
    setMaskFromLayer(mask, projectedLayer(maskAsLayer(mask), forward, method));
}

} // namespace img

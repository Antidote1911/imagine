#include "perspective.h"

#include "smartobject.h"

#include "layermask.h"
#include "parallel.h"
#include "transform.h"

#include <algorithm>
#include <cmath>

namespace img {

namespace {

constexpr double kMinForeshortening = 0.005; // variation de profondeur sous laquelle deux côtés sont parallèles
constexpr double kMaxEstimateRatio = 4.0;    // écart permis entre l'estimation et le plus long côté
constexpr double kMaxAspectSwing = 0.1;      // variation des proportions permise pour un pixel d'erreur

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

// Largeur et proportions du rectangle montré (Zhang et He, « Whiteboard scanning and image enhancement », 2007)
std::optional<std::pair<double, double>> estimate(const Quad& q, std::array<double, 2> c)
{
    const auto hm = Homography::rectToQuad({0, 0, 1, 1}, q);
    if (!hm) return std::nullopt;
    const auto& [a, b, unused1, d, e, unused2, g, h, unused3] = hm->m;
    if (std::min(std::abs(g), std::abs(h)) < kMinForeshortening) return std::nullopt;
    const double ux = a - g * c[0], uy = d - g * c[1], vx = b - h * c[0], vy = e - h * c[1];
    const double focal2 = -(ux * vx + uy * vy) / (g * h);
    if (!std::isfinite(focal2) || focal2 <= 0) return std::nullopt;
    const double focal = std::sqrt(focal2);
    const double aspect = std::hypot(std::hypot(ux, uy), g * focal) / std::hypot(std::hypot(vx, vy), h * focal);
    const auto scaleAt = [&](double s, double t, std::array<double, 2> p) { return std::hypot(a - p[0] * g, d - p[1] * g) / (1 + g * s + h * t); };
    const double width = std::max({scaleAt(0, 0, q[0]), scaleAt(1, 0, q[1]), scaleAt(1, 1, q[2]), scaleAt(0, 1, q[3]), 0.0});
    return std::pair{width, aspect};
}

// L'estimation, si elle résiste au déplacement d'un pixel de chaque coin
std::optional<std::pair<double, double>> perspectiveSize(const Quad& q, std::array<double, 2> c)
{
    const auto base = estimate(q, c);
    if (!base) return std::nullopt;
    const auto [width, aspect] = *base;
    for (int corner = 0; corner < 4; ++corner)
        for (int axis = 0; axis < 2; ++axis)
            for (const double step : {-1.0, 1.0}) {
                Quad n = q;
                n[static_cast<size_t>(corner)][static_cast<size_t>(axis)] += step;
                const auto other = estimate(n, c);
                if (!other || std::abs(other->second / aspect - 1) > kMaxAspectSwing) return std::nullopt;
            }
    return std::pair{width, width / aspect};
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
    if (const auto s = perspectiveSize(q, center); s && near(s->first, edgeW) && near(s->second, edgeH)) return *s;
    return {edgeW, edgeH};
}

bool perspectiveCrop(Document& doc, const Quad& q, int width, int height, Resample method)
{
    if (!convexQuadAnyWinding(q) || width < 1 || height < 1) return false;
    // Arrivée → source : le pixel (i, j) du résultat est pris au point H(i + 0,5, j + 0,5) du document
    const auto h = Homography::rectToQuad({0, 0, static_cast<double>(width), static_cast<double>(height)}, q);
    if (!h) return false;
    const auto inverse = [&](double x, double y) { return h->apply(x, y); };
    const Rect dst{0, 0, width, height};
    std::vector<Layer> layers = doc.layers();
    for (Layer& l : layers) {
        if (l.group) {
            l.x = l.y = 0;
            continue;
        }
        std::optional<LayerMask> mask = std::move(l.mask);
        if (l.smart) {
            if (const auto forward = h->inverted()) transformSmartObject(l, *forward);
        } else {
            l = warpedLayer(l, dst, inverse, method);
        }
        if (mask) setMaskFromLayer(*mask, warpedLayer(maskAsLayer(*mask), dst, inverse, method));
        l.mask = std::move(mask);
    }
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
    doc.restore(std::move(layers), doc.active(), std::move(selection));
    if (const auto forward = h->inverted()) mapDocumentPoints(doc, [&](double x, double y) { return forward->apply(x, y); });
    return true;
}

Layer projectedLayer(const Layer& source, const Homography& forward, Resample method)
{
    const Rect b = contentBounds(source);
    const auto inverse = forward.inverted();
    if (b.empty() || !inverse) {
        Layer out = source;
        out.mask.reset();
        out.pixels.clear();
        out.x = out.y = 0;
        return out;
    }
    // Zone d'arrivée : le cadre des quatre coins, élargi d'un pixel pour le bord adouci
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    for (const auto& [cx, cy] : {std::pair{b.x, b.y}, std::pair{b.right(), b.y}, std::pair{b.right(), b.bottom()}, std::pair{b.x, b.bottom()}}) {
        const auto [px, py] = forward.apply(cx, cy);
        x0 = std::min(x0, px);
        y0 = std::min(y0, py);
        x1 = std::max(x1, px);
        y1 = std::max(y1, py);
    }
    // Garde-fou : un quadrilatère dégénéré ne doit pas réclamer une zone démesurée
    constexpr double kLimit = 1 << 15;
    x0 = std::clamp(x0, -kLimit, kLimit), x1 = std::clamp(x1, -kLimit, kLimit);
    y0 = std::clamp(y0, -kLimit, kLimit), y1 = std::clamp(y1, -kLimit, kLimit);
    const Rect dst{static_cast<int>(std::floor(x0)) - 1, static_cast<int>(std::floor(y0)) - 1, static_cast<int>(std::ceil(x1) - std::floor(x0)) + 2,
                   static_cast<int>(std::ceil(y1) - std::floor(y0)) + 2};
    const Homography inv = *inverse;
    return warpedLayer(source, dst, [inv](double x, double y) { return inv.apply(x, y); }, method);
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

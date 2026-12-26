// Portage de PhotoCraft : crates/algo/src/matting.rs (refine_buffer_with, refine_surface, decontaminate_surface),
// matting/brush.rs, matting/morphology.rs, engine-core/src/select_mask_edits.rs.
#include "refineedge.h"

#include "geometry.h"
#include "layermask.h"
#include "nativepixels.h"
#include "objectselect.h"
#include "parallel.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <limits>
#include <memory>
#include <utility>

namespace img {

namespace {

constexpr float kMaxFeather = 1000.0f;
constexpr float kEps = 1e-4f; // régularisation du filtre guidé (guide en couleur, valeurs de 0 à 1)
// Contour progressif (px) → σ de la gaussienne (px), ajusté pour qu'un bord droit 8 bits reproduise la couverture
// mesurée dans l'application de référence (PhotoCraft #16715) ; interpolé linéairement entre les points
constexpr std::array<std::pair<float, float>, 5> kFeatherSigmas{{{0.0f, 0.0f}, {0.5f, 0.7f}, {1.0f, 1.07f}, {2.0f, 1.79f}, {4.0f, 4.07f}}};
constexpr float kBrushMin = 1.0f, kBrushMax = 5000.0f;

size_t idx(int x, int y, int w) { return static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x); }

Rect inflated(Rect r, int d) { return {r.x - d, r.y - d, r.w + 2 * d, r.h + 2 * d}; }

// Maximum (ou minimum) glissant sur une fenêtre de rayon r, bords coupés (van Herk / Gil–Werman)
void runningExtreme(const float* src, float* out, int n, int r, bool max, std::vector<float>& g, std::vector<float>& hb)
{
    const int k = 2 * r + 1;
    const auto f = [max](float a, float b) { return max ? std::max(a, b) : std::min(a, b); };
    const float pad = max ? -std::numeric_limits<float>::infinity() : std::numeric_limits<float>::infinity();
    const int m = (n + 2 * r + k - 1) / k * k;
    g.assign(static_cast<size_t>(m), pad);
    hb.assign(static_cast<size_t>(m), pad);
    const auto p = [&](int j) { return j >= r && j < r + n ? src[j - r] : pad; };
    for (int j = 0; j < m; ++j) g[static_cast<size_t>(j)] = j % k == 0 ? p(j) : f(g[static_cast<size_t>(j - 1)], p(j));
    for (int j = m - 1; j >= 0; --j)
        hb[static_cast<size_t>(j)] = j % k == k - 1 || j == m - 1 ? p(j) : f(hb[static_cast<size_t>(j + 1)], p(j));
    for (int i = 0; i < n; ++i) out[i] = f(hb[static_cast<size_t>(i)], g[static_cast<size_t>(i + 2 * r)]);
}

// Maximum (ou minimum) glissant sur un carré de rayon r, séparable
std::vector<float> maxSquare(const std::vector<float>& src, int w, int h, int r, bool max)
{
    std::vector<float> g, hb, tmp(src.size()), out(src.size()), col(static_cast<size_t>(h)), res(static_cast<size_t>(h));
    for (int y = 0; y < h; ++y) runningExtreme(src.data() + idx(0, y, w), tmp.data() + idx(0, y, w), w, std::min(r, w - 1), max, g, hb);
    for (int x = 0; x < w; ++x) {
        for (int y = 0; y < h; ++y) col[static_cast<size_t>(y)] = tmp[idx(x, y, w)];
        runningExtreme(col.data(), res.data(), h, std::min(r, h - 1), max, g, hb);
        for (int y = 0; y < h; ++y) out[idx(x, y, w)] = res[static_cast<size_t>(y)];
    }
    return out;
}

// Boule de Manhattan de rayon d autour de chaque pixel, en cinq points (centres coupés au bord)
void cross(const std::vector<float>& src, std::vector<float>& dst, int w, int h, int d, bool grow)
{
    const auto pick = [grow](float a, float b) { return grow ? std::max(a, b) : std::min(a, b); };
    for (int y = 0; y < h; ++y) {
        const float* a = src.data() + idx(0, y, w);
        const float* up = src.data() + idx(0, std::max(y - d, 0), w);
        const float* down = src.data() + idx(0, std::min(y + d, h - 1), w);
        float* out = dst.data() + idx(0, y, w);
        for (int x = 0; x < w; ++x)
            out[x] = pick(pick(pick(pick(a[x], a[std::max(x - d, 0)]), a[std::min(x + d, w - 1)]), up[x]), down[x]);
    }
}

// Une passe de la morphologie d'origine : carré et croix alternés
void repeatedStep(const std::vector<float>& cur, std::vector<float>& nxt, int w, int h, int step, bool grow)
{
    const bool square = step % 2 == 0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float v = cur[idx(x, y, w)];
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    if ((dx != 0 && dy != 0 && !square) || (dx == 0 && dy == 0)) continue;
                    const int nx = x + dx, ny = y + dy;
                    if (nx >= 0 && ny >= 0 && nx < w && ny < h) v = grow ? std::max(v, cur[idx(nx, ny, w)]) : std::min(v, cur[idx(nx, ny, w)]);
                }
            nxt[idx(x, y, w)] = v;
        }
}

float shiftCoverage(float v, float k)
{
    v = std::clamp(v, 0.0f, 1.0f);
    if (v <= 0 || v >= 1) return v;
    const float shifted = k * v / (k * v + (1 - v));
    return std::isfinite(shifted) ? std::clamp(shifted, 0.0f, 1.0f) : v;
}

// Couleur estimée par le pinceau qui ajoute : moyennes proches de l'objet (couverture ≥ 0,98) et du fond (≤ 0,02),
// hors des traits ; la couverture est la projection du pixel sur le segment fond → objet
std::vector<float> estimate(const std::vector<std::array<float, 3>>& img, const std::vector<float>& m, const std::vector<float>& brush, int w, int h,
                            int window)
{
    const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
    const auto known = [&](bool fg) {
        std::vector<float> out(n);
        for (size_t i = 0; i < n; ++i) out[i] = brush[i] <= 0 && (fg ? m[i] >= 0.98f : m[i] <= 0.02f) ? 1.0f : 0.0f;
        return out;
    };
    struct Means {
        std::vector<float> den;
        std::array<std::vector<float>, 3> sums;
    };
    const auto means = [&](const std::vector<float>& wt, int r) {
        Means out{boxMean(wt, w, h, r), {}};
        for (size_t c = 0; c < 3; ++c) {
            std::vector<float> v(n);
            for (size_t i = 0; i < n; ++i) v[i] = img[i][c] * wt[i];
            out.sums[c] = boxMean(v, w, h, r);
        }
        return out;
    };
    const std::vector<float> wf = known(true), wb = known(false);
    const std::array<Means, 2> nearM{means(wf, window), means(wb, window)}, farM{means(wf, window * 4), means(wb, window * 4)};
    const auto mean = [&](size_t k, size_t i) -> std::optional<std::array<float, 3>> {
        for (const Means* mm : {&nearM[k], &farM[k]}) {
            const float d = mm->den[i];
            if (d >= 1e-4f) return std::array<float, 3>{mm->sums[0][i] / d, mm->sums[1][i] / d, mm->sums[2][i] / d};
        }
        return std::nullopt;
    };
    std::vector<float> out = m;
    for (size_t i = 0; i < n; ++i) {
        if (brush[i] <= 0) continue;
        const auto fm = mean(0, i), bm = mean(1, i);
        if (!fm || !bm) continue;
        float num = 0, den = 0;
        for (size_t c = 0; c < 3; ++c) {
            num += (img[i][c] - (*bm)[c]) * ((*fm)[c] - (*bm)[c]);
            den += ((*fm)[c] - (*bm)[c]) * ((*fm)[c] - (*bm)[c]);
        }
        if (den > 1e-4f) out[i] = std::clamp(num / den, 0.0f, 1.0f);
    }
    return out;
}

// --- Pinceau (matting/brush.rs) ---

float segmentDistance(PointF p, PointF a, PointF b)
{
    const float dx = b.x - a.x, dy = b.y - a.y, len2 = dx * dx + dy * dy;
    const float t = len2 > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / len2, 0.0f, 1.0f) : 0.0f;
    const float cx = a.x + t * dx, cy = a.y + t * dy;
    return std::sqrt((p.x - cx) * (p.x - cx) + (p.y - cy) * (p.y - cy));
}

float softCoverage(float d, float r, float core)
{
    const float ramp = r + 0.5f - core;
    const float t = std::clamp((r + 0.5f - d) / std::max(ramp, 1.0f), 0.0f, 1.0f);
    return ramp > 1 ? t * t * (3 - 2 * t) : t;
}

Rect dabBounds(PointF p, float r)
{
    const int x0 = static_cast<int>(std::floor(p.x - r - 1)), y0 = static_cast<int>(std::floor(p.y - r - 1));
    const int x1 = static_cast<int>(std::ceil(p.x + r + 1)), y1 = static_cast<int>(std::ceil(p.y + r + 1));
    return {x0, y0, x1 - x0, y1 - y0};
}

// Segments du trait : points trop proches retirés (moins d'un quart du rayon), segments coupés en pièces d'au plus un rayon
std::vector<std::pair<PointF, PointF>> segments(const std::vector<PointF>& points, float r)
{
    const float minStep = std::max(r / 4, 0.5f), maxStep = std::max(r, 2.0f);
    std::vector<PointF> kept;
    for (const PointF& p : points)
        if (kept.empty() || std::hypot(p.x - kept.back().x, p.y - kept.back().y) >= minStep) kept.push_back(p);
    if (!kept.empty() && !points.empty() && (kept.back().x != points.back().x || kept.back().y != points.back().y)) kept.push_back(points.back());
    std::vector<std::pair<PointF, PointF>> out;
    if (kept.size() == 1) out.push_back({kept[0], kept[0]});
    for (size_t i = 1; i < kept.size(); ++i) {
        const PointF a = kept[i - 1], b = kept[i];
        const int pieces = static_cast<int>(std::clamp(std::ceil(std::hypot(b.x - a.x, b.y - a.y) / maxStep), 1.0f, 1e6f));
        const auto at = [&](int k) {
            const float t = static_cast<float>(k) / static_cast<float>(pieces);
            return PointF{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
        };
        for (int k = 0; k < pieces; ++k) out.push_back({at(k), at(k + 1)});
    }
    return out;
}

using TileKey = std::pair<int, int>; // (ty, tx), dans l'ordre des lignes

// Couverture d'un trait par tuile (0 à 255), le maximum des segments
template <class Cov> std::map<TileKey, std::vector<uint8_t>> paintTiles(const std::vector<PointF>& points, float size, Rect canvas, Cov cov)
{
    const float r = std::clamp(size, kBrushMin, kBrushMax) / 2;
    std::map<TileKey, std::vector<uint8_t>> tiles;
    for (const auto& [a, b] : segments(points, r)) {
        const Rect seg = dabBounds(a, r).united(dabBounds(b, r)).intersected(canvas);
        if (seg.empty()) continue;
        for (int ty = floorDiv(seg.y, kTile); ty <= floorDiv(seg.bottom() - 1, kTile); ++ty)
            for (int tx = floorDiv(seg.x, kTile); tx <= floorDiv(seg.right() - 1, kTile); ++tx) {
                const Rect o{tx * kTile, ty * kTile, kTile, kTile};
                const Rect tr = o.intersected(seg);
                auto& buf = tiles[{ty, tx}];
                if (buf.empty()) buf.assign(static_cast<size_t>(kTile) * kTile, 0);
                for (int y = tr.y; y < tr.bottom(); ++y)
                    for (int x = tr.x; x < tr.right(); ++x) {
                        const auto c = static_cast<uint8_t>(std::lround(std::clamp(cov(PointF{x + 0.5f, y + 0.5f}, a, b), 0.0f, 1.0f) * 255));
                        uint8_t& slot = buf[idx(x - o.x, y - o.y, kTile)];
                        if (c > slot) slot = c;
                    }
            }
    }
    std::erase_if(tiles, [](const auto& t) { return std::ranges::all_of(t.second, [](uint8_t v) { return v == 0; }); });
    return tiles;
}

// Pixels lus en flottants sur r (hors du masque : 0)
std::vector<float> maskValues(const Mask& m, Rect r)
{
    std::vector<float> out(static_cast<size_t>(r.w) * static_cast<size_t>(r.h));
    std::vector<uint8_t> row(static_cast<size_t>(r.w));
    for (int y = 0; y < r.h; ++y) {
        m.readRow(r.y + y, r.x, r.w, row.data());
        for (int x = 0; x < r.w; ++x) out[idx(x, y, r.w)] = row[static_cast<size_t>(x)] / 255.0f;
    }
    return out;
}

// Masque de la taille du document à partir de tuiles calculées (nullptr : vide)
Mask assemble(int width, int height, std::vector<std::shared_ptr<MaskTile>>& tiles)
{
    Mask out(width, height);
    for (int ty = 0; ty < out.tilesY(); ++ty)
        for (int tx = 0; tx < out.tilesX(); ++tx)
            if (auto& t = tiles[static_cast<size_t>(ty) * out.tilesX() + tx]) out.setTile(tx, ty, std::move(t));
    out.normalize();
    return out;
}

Mask regionMask(const QuickRegion& region, int w, int h)
{
    Mask out(w, h);
    std::vector<std::shared_ptr<MaskTile>> tiles(static_cast<size_t>(out.tilesX()) * out.tilesY());
    for (int y = 0; y < region.bounds.h; ++y)
        for (int x = 0; x < region.bounds.w; ++x) {
            const uint8_t v = region.coverage[idx(x, y, region.bounds.w)];
            const int dx = region.bounds.x + x, dy = region.bounds.y + y;
            if (!v || dx < 0 || dy < 0 || dx >= w || dy >= h) continue;
            auto& t = tiles[static_cast<size_t>(dy / kTile) * out.tilesX() + dx / kTile];
            if (!t) t = std::make_shared<MaskTile>();
            t->v[idx(dx % kTile, dy % kTile, kTile)] = v;
        }
    return assemble(w, h, tiles);
}

// Pinceau et Lasso : une forme ajoutée (maximum) ou retirée (différence bornée à 0)
Mask paint(const Mask& base, const Mask& shape, bool add, int w, int h)
{
    if (shape.empty()) return base;
    if (base.empty()) return add ? shape : Mask(w, h);
    Mask out = base;
    std::vector<std::shared_ptr<MaskTile>> tiles(static_cast<size_t>(out.tilesX()) * out.tilesY());
    for (int ty = 0; ty < out.tilesY(); ++ty)
        for (int tx = 0; tx < out.tilesX(); ++tx) {
            const MaskTile* a = base.tile(tx, ty);
            const MaskTile* b = shape.tile(tx, ty);
            std::shared_ptr<MaskTile> t;
            if (!b) {
                if (a) t = std::make_shared<MaskTile>(*a);
            } else if (add) {
                t = std::make_shared<MaskTile>(*b);
                if (a)
                    for (size_t i = 0; i < t->v.size(); ++i) t->v[i] = std::max(a->v[i], b->v[i]);
            } else if (a) {
                t = std::make_shared<MaskTile>(*a);
                for (size_t i = 0; i < t->v.size(); ++i) t->v[i] = static_cast<uint8_t>(std::max(0, a->v[i] - b->v[i]));
            }
            tiles[static_cast<size_t>(ty) * out.tilesX() + tx] = std::move(t);
        }
    return assemble(w, h, tiles);
}

} // namespace

// --- Réglages ---

int RefineParams::gfRadius() const { return static_cast<int>(std::clamp(std::ceil(radius), 1.0f, 64.0f)); }

float RefineParams::smoothSigma() const { return std::clamp(smooth, 0.0f, 100.0f) / 100.0f * 4.0f; }

float RefineParams::featherSigma() const
{
    const float f = std::isnan(feather) ? 0.0f : std::clamp(feather, 0.0f, kMaxFeather);
    const auto [lastF, lastSigma] = kFeatherSigmas.back();
    // Au-delà des mesures : la croissance d'un demi par pixel, depuis le dernier point
    if (f >= lastF) return lastSigma + (f - lastF) / 2;
    size_t i = 1;
    while (kFeatherSigmas[i].first <= f) ++i;
    const auto [f0, s0] = kFeatherSigmas[i - 1];
    const auto [f1, s1] = kFeatherSigmas[i];
    return s0 + (s1 - s0) * (f - f0) / (f1 - f0);
}

float RefineParams::shiftOdds() const
{
    const float s = std::clamp(shiftEdge, -100.0f, 100.0f) / 100.0f;
    return std::isfinite(s) ? std::pow(49.0f, s) : 1.0f;
}

int RefineParams::halo() const
{
    int edge = 0;
    if (usesImage()) {
        const int g = gfRadius();
        edge = std::max(static_cast<int>(std::ceil(radius)), 2 * g + (smartRadius ? g + 1 : 0));
    }
    return edge + static_cast<int>(std::ceil(3 * smoothSigma())) + static_cast<int>(std::ceil(3 * featherSigma())) + 2;
}

int RefineParams::spread() const
{
    return (usesImage() ? static_cast<int>(std::ceil(radius)) : 0) + static_cast<int>(std::ceil(3 * smoothSigma())) +
           static_cast<int>(std::ceil(3 * featherSigma())) + 1;
}

// --- Filtres ---

std::vector<float> boxMean(const std::vector<float>& src, int w, int h, int r)
{
    std::vector<float> tmp(src.size()), out(src.size());
    std::vector<double> pre(static_cast<size_t>(std::max(w, h)) + 1);
    for (int y = 0; y < h; ++y) {
        const float* row = src.data() + idx(0, y, w);
        for (int x = 0; x < w; ++x) pre[static_cast<size_t>(x + 1)] = pre[static_cast<size_t>(x)] + row[x];
        for (int x = 0; x < w; ++x) {
            const int lo = std::max(x - r, 0), hi = std::min(x + r + 1, w);
            tmp[idx(x, y, w)] = static_cast<float>((pre[static_cast<size_t>(hi)] - pre[static_cast<size_t>(lo)]) / (hi - lo));
        }
    }
    std::vector<double> col((static_cast<size_t>(h) + 1) * static_cast<size_t>(w));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) col[idx(x, y + 1, w)] = col[idx(x, y, w)] + tmp[idx(x, y, w)];
    for (int y = 0; y < h; ++y) {
        const int lo = std::max(y - r, 0), hi = std::min(y + r + 1, h);
        const double n = hi - lo;
        for (int x = 0; x < w; ++x) out[idx(x, y, w)] = static_cast<float>((col[idx(x, hi, w)] - col[idx(x, lo, w)]) / n);
    }
    return out;
}

std::vector<float> guidedFilterColor(const std::vector<std::array<float, 3>>& guide, const std::vector<float>& p, int w, int h, int r, float eps)
{
    const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
    std::array<std::vector<float>, 3> chans;
    for (size_t c = 0; c < 3; ++c) {
        chans[c].resize(n);
        for (size_t i = 0; i < n; ++i) chans[c][i] = guide[i][c];
    }
    std::array<std::vector<float>, 3> m, mip;
    const std::vector<float> mp = boxMean(p, w, h, r);
    std::vector<float> tmp(n);
    for (size_t c = 0; c < 3; ++c) {
        m[c] = boxMean(chans[c], w, h, r);
        for (size_t i = 0; i < n; ++i) tmp[i] = chans[c][i] * p[i];
        mip[c] = boxMean(tmp, w, h, r);
    }
    constexpr std::array<std::pair<size_t, size_t>, 6> pairs{{{0, 0}, {0, 1}, {0, 2}, {1, 1}, {1, 2}, {2, 2}}};
    std::array<std::vector<float>, 6> mii;
    for (size_t k = 0; k < 6; ++k) {
        for (size_t i = 0; i < n; ++i) tmp[i] = chans[pairs[k].first][i] * chans[pairs[k].second][i];
        mii[k] = boxMean(tmp, w, h, r);
    }
    std::array<std::vector<float>, 3> av{std::vector<float>(n), std::vector<float>(n), std::vector<float>(n)};
    std::vector<float> bv(n);
    const double e = eps;
    for (size_t i = 0; i < n; ++i) {
        const double mu[3] = {m[0][i], m[1][i], m[2][i]};
        const auto s = [&](size_t k, size_t a, size_t b) { return static_cast<double>(mii[k][i]) - mu[a] * mu[b]; };
        const double rr = s(0, 0, 0) + e, rg = s(1, 0, 1), rb = s(2, 0, 2), gg = s(3, 1, 1) + e, gb = s(4, 1, 2), bb = s(5, 2, 2) + e;
        const double cov[3] = {mip[0][i] - mu[0] * mp[i], mip[1][i] - mu[1] * mp[i], mip[2][i] - mu[2] * mp[i]};
        // Inverse de la matrice symétrique 3 × 3
        const double i00 = gg * bb - gb * gb, i01 = gb * rb - rg * bb, i02 = rg * gb - gg * rb;
        const double i11 = rr * bb - rb * rb, i12 = rb * rg - rr * gb, i22 = rr * gg - rg * rg;
        const double det = rr * i00 + rg * i01 + rb * i02;
        double a0 = 0, a1 = 0, a2 = 0;
        if (std::abs(det) >= 1e-30) {
            a0 = (i00 * cov[0] + i01 * cov[1] + i02 * cov[2]) / det;
            a1 = (i01 * cov[0] + i11 * cov[1] + i12 * cov[2]) / det;
            a2 = (i02 * cov[0] + i12 * cov[1] + i22 * cov[2]) / det;
        }
        av[0][i] = static_cast<float>(a0);
        av[1][i] = static_cast<float>(a1);
        av[2][i] = static_cast<float>(a2);
        bv[i] = static_cast<float>(mp[i] - a0 * mu[0] - a1 * mu[1] - a2 * mu[2]);
    }
    std::array<std::vector<float>, 3> ma;
    for (size_t c = 0; c < 3; ++c) ma[c] = boxMean(av[c], w, h, r);
    const std::vector<float> mb = boxMean(bv, w, h, r);
    std::vector<float> out(n);
    for (size_t i = 0; i < n; ++i) out[i] = ma[0][i] * chans[0][i] + ma[1][i] * chans[1][i] + ma[2][i] * chans[2][i] + mb[i];
    return out;
}

std::vector<float> gaussianBlur(const std::vector<float>& src, int w, int h, float sigma)
{
    if (sigma < 0.1f || w <= 0 || h <= 0) return src;
    const int r = static_cast<int>(std::ceil(sigma * 3));
    std::vector<float> k;
    for (int i = -r; i <= r; ++i) k.push_back(std::exp(-static_cast<float>(i * i) / (2 * sigma * sigma)));
    float s = 0;
    for (const float v : k) s += v;
    for (float& v : k) v /= s;
    std::vector<float> tmp(src.size(), 0.0f), out(src.size(), 0.0f), padded(static_cast<size_t>(w + 2 * r));
    for (int y = 0; y < h; ++y) {
        const float* row = src.data() + idx(0, y, w);
        std::fill_n(padded.begin(), r, row[0]);
        std::copy_n(row, w, padded.begin() + r);
        std::fill(padded.begin() + r + w, padded.end(), row[w - 1]);
        float* dst = tmp.data() + idx(0, y, w);
        for (size_t tap = 0; tap < k.size(); ++tap)
            for (int x = 0; x < w; ++x) dst[x] += padded[tap + static_cast<size_t>(x)] * k[tap];
    }
    for (int y = 0; y < h; ++y) {
        float* dst = out.data() + idx(0, y, w);
        for (size_t tap = 0; tap < k.size(); ++tap) {
            const int yy = std::clamp(y + static_cast<int>(tap) - r, 0, h - 1);
            const float* row = tmp.data() + idx(0, yy, w);
            for (int x = 0; x < w; ++x) dst[x] += row[x] * k[tap];
        }
    }
    return out;
}

std::vector<float> morph(const std::vector<float>& src, int w, int h, int r, bool grow)
{
    if (w <= 0 || h <= 0 || r <= 0) return src;
    if (r <= 2) {
        std::vector<float> cur = src, nxt = src;
        for (int step = 0; step < r; ++step) {
            repeatedStep(cur, nxt, w, h, step, grow);
            std::swap(cur, nxt);
        }
        return cur;
    }
    // ⌈r/2⌉ carrés unité puis ⌊r/2⌋ croix unité, bornés à l'étendue de l'image
    const int square = std::min(r / 2 + r % 2, std::max(w, h) - 1);
    const int diamond = std::min(r / 2, std::max(w + h - 2, 0));
    std::vector<float> cur = maxSquare(src, w, h, square, grow);
    if (diamond > 0) {
        std::vector<float> next(src.size());
        int built = 0;
        int bits = 0;
        while ((diamond >> bits) > 0) ++bits;
        for (int bit = bits - 1; bit >= 0; --bit) {
            if (built > 0) {
                cross(cur, next, w, h, built, grow);
                std::swap(cur, next);
                built *= 2;
            }
            if ((diamond >> bit) & 1) {
                cross(cur, next, w, h, 1, grow);
                std::swap(cur, next);
                built += 1;
            }
        }
    }
    return cur;
}

std::vector<float> edgeWidth(const std::vector<std::array<float, 3>>& img, int w, int h, int r)
{
    const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
    std::vector<float> lum(n), g(n);
    for (size_t i = 0; i < n; ++i) lum[i] = 0.299f * img[i][0] + 0.587f * img[i][1] + 0.114f * img[i][2];
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const float gx = (lum[idx(std::min(x + 1, w - 1), y, w)] - lum[idx(std::max(x - 1, 0), y, w)]) / 2;
            const float gy = (lum[idx(x, std::min(y + 1, h - 1), w)] - lum[idx(x, std::max(y - 1, 0), w)]) / 2;
            g[idx(x, y, w)] = std::sqrt(gx * gx + gy * gy);
        }
    const std::vector<float> gm = maxSquare(g, w, h, r, true), hi = maxSquare(lum, w, h, r, true), lo = maxSquare(lum, w, h, r, false);
    std::vector<float> out(n);
    for (size_t i = 0; i < n; ++i) out[i] = (hi[i] - lo[i]) / std::max(gm[i], 1e-4f);
    return out;
}

// --- Amélioration ---

std::vector<float> refineBuffer(const std::vector<std::array<float, 3>>* img, const std::vector<float>& m, int w, int h, const RefineParams& p,
                                const std::vector<float>* brush, int window)
{
    const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
    std::vector<float> a = m;
    if (p.usesImage() && img) {
        std::vector<bool> boundary(n);
        bool any = false;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const size_t i = idx(x, y, w);
                const bool v = m[i] >= 0.5f;
                const bool diff = (x > 0 && (m[i - 1] >= 0.5f) != v) || (x + 1 < w && (m[i + 1] >= 0.5f) != v) ||
                                  (y > 0 && (m[i - static_cast<size_t>(w)] >= 0.5f) != v) || (y + 1 < h && (m[i + static_cast<size_t>(w)] >= 0.5f) != v);
                boundary[i] = diff;
                any = any || diff;
            }
        if (any) {
            const std::vector<float> dist = distanceTransform(boundary, w, h);
            const int r = p.gfRadius();
            const std::vector<float> q = guidedFilterColor(*img, m, w, h, r, kEps);
            std::vector<float> widths;
            if (p.smartRadius) widths = edgeWidth(*img, w, h, r);
            for (size_t i = 0; i < n; ++i) {
                const float reff = p.smartRadius ? std::clamp(widths[i], 1.5f, std::max(p.radius, 1.5f)) : p.radius;
                float wgt = std::clamp(reff + 1 - dist[i], 0.0f, 1.0f);
                // Rendu par le pinceau : le bord d'origine
                if (brush && (*brush)[i] < 0) wgt *= 1 + (*brush)[i];
                if (wgt > 0) a[i] = m[i] + (std::clamp(q[i], 0.0f, 1.0f) - m[i]) * wgt;
            }
        }
    }
    // Ajouté par le pinceau : la couverture estimée d'après l'image
    if (brush && img && std::ranges::any_of(*brush, [](float v) { return v > 0; })) {
        const std::vector<float> est = estimate(*img, m, *brush, w, h, window);
        for (size_t i = 0; i < n; ++i)
            if ((*brush)[i] > 0) a[i] += (est[i] - a[i]) * (*brush)[i];
    }
    const float ss = p.smoothSigma();
    if (ss >= 0.3f) {
        a = gaussianBlur(a, w, h, ss);
        const float gain = 1 + ss;
        for (float& v : a) v = std::clamp((v - 0.5f) * gain + 0.5f, 0.0f, 1.0f);
    }
    a = gaussianBlur(a, w, h, p.featherSigma());
    const bool contrastOnly = p.radius == 0 && !p.smartRadius && p.smooth == 0 && p.feather == 0 && p.shiftEdge == 0;
    if (contrastOnly && p.contrast > 0 && p.contrast < 100) {
        // La courbe mesurée à 50 %, les autres réglages à 0, élève les chances à la puissance cinq (PhotoCraft #16716)
        const float strength = p.contrast / 100;
        const float power = std::min(1 + 4 * strength / (1 - strength), 100.0f);
        for (float& v : a) {
            const float c = std::clamp(v, 0.0f, 1.0f);
            v = c > 0 && c < 1 ? 1 / (1 + std::pow((1 - c) / c, power)) : c;
        }
    } else if (p.contrast > 0) {
        const float gain = 1 / (1 - 0.99f * std::clamp(p.contrast, 0.0f, 100.0f) / 100);
        for (float& v : a) v = std::clamp((v - 0.5f) * gain + 0.5f, 0.0f, 1.0f);
    }
    if (const float k = p.shiftOdds(); std::abs(k - 1) >= 1e-6f)
        for (float& v : a) v = shiftCoverage(v, k);
    return a;
}

std::vector<std::array<float, 3>> guideImage(const QuickSampler& sampler, Rect r)
{
    std::vector<std::array<float, 4>> px;
    sampler(r, px);
    std::vector<std::array<float, 3>> out(px.size());
    for (size_t i = 0; i < px.size(); ++i) {
        const float a = std::clamp(px[i][3], 0.0f, 1.0f);
        for (size_t c = 0; c < 3; ++c) out[i][c] = std::clamp(px[i][c], 0.0f, 1.0f) * a + 0.5f * (1 - a);
    }
    return out;
}

Mask refineMask(const QuickSampler& sampler, const Mask& sel, const RefineParams& p, const EdgeBrush* brush)
{
    const int W = sel.width(), H = sel.height();
    const Rect canvas{0, 0, W, H};
    const Rect content = sel.bounds().intersected(canvas);
    if (content.empty()) return Mask(W, H);
    const Rect bbox = inflated(content, p.spread()).united(brush ? brush->addedBounds() : Rect{}).intersected(canvas);
    if (bbox.empty()) return Mask(W, H);
    const int halo = p.halo() + (brush ? brush->window() * 4 : 0);
    Mask probe(W, H);
    const int tx0 = bbox.x / kTile, ty0 = bbox.y / kTile, tx1 = (bbox.right() - 1) / kTile, ty1 = (bbox.bottom() - 1) / kTile;
    std::vector<std::pair<int, int>> blocks;
    for (int ty = ty0; ty <= ty1; ++ty)
        for (int tx = tx0; tx <= tx1; ++tx) blocks.push_back({tx, ty});
    std::vector<std::shared_ptr<MaskTile>> tiles(static_cast<size_t>(probe.tilesX()) * probe.tilesY());
    parallelFor(blocks.size(), [&](size_t b) {
        const auto [tx, ty] = blocks[b];
        const Rect t = Rect{tx * kTile, ty * kTile, kTile, kTile}.intersected(bbox);
        if (t.empty()) return;
        const Rect r = inflated(t, halo).intersected(canvas);
        const std::vector<float> m = maskValues(sel, r);
        std::vector<float> painted;
        if (brush && brush->touches(r)) painted = brush->read(r);
        const bool adds = std::ranges::any_of(painted, [](float v) { return v > 0; });
        auto tile = std::make_shared<MaskTile>();
        const float first = m.empty() ? 0.0f : m[0];
        if (!adds && (first == 0 || first == 1) && std::ranges::all_of(m, [first](float v) { return v == first; })) {
            if (first == 0) return;
            for (int y = t.y; y < t.bottom(); ++y)
                for (int x = t.x; x < t.right(); ++x) tile->v[idx(x - tx * kTile, y - ty * kTile, kTile)] = 255;
        } else {
            std::vector<std::array<float, 3>> img;
            if (p.usesImage() || adds) img = guideImage(sampler, r);
            const std::vector<float> out = refineBuffer(img.empty() ? nullptr : &img, m, r.w, r.h, p, painted.empty() ? nullptr : &painted,
                                                        brush ? brush->window() : 4);
            bool any = false;
            for (int y = t.y; y < t.bottom(); ++y)
                for (int x = t.x; x < t.right(); ++x) {
                    const auto v = static_cast<uint8_t>(std::lround(std::clamp(out[idx(x - r.x, y - r.y, r.w)], 0.0f, 1.0f) * 255));
                    tile->v[idx(x - tx * kTile, y - ty * kTile, kTile)] = v;
                    any = any || v;
                }
            if (!any) return;
        }
        tiles[static_cast<size_t>(ty) * probe.tilesX() + tx] = std::move(tile);
    });
    return assemble(W, H, tiles);
}

Mask enhanceQuickSelection(const QuickSampler& sampler, const Mask& sel)
{
    // PhotoCraft (smartselect_cmds::ENHANCE et enhance_rim). La retouche finale retire au plus 1 %
    // de la couverture, au prorata du voisinage extérieur. Rien ne déborde au-delà de la coupe.
    constexpr RefineParams params{.radius = 4, .smartRadius = true, .smooth = 10, .contrast = 25};
    constexpr int halo = 3 * static_cast<int>(params.radius) + 1;
    const Mask cut = refineMask(sampler, sel, params);
    Mask out = cut;
    const Rect canvas = cut.extent();
    for (int ty = 0; ty < cut.tilesY(); ++ty)
        for (int tx = 0; tx < cut.tilesX(); ++tx) {
            const auto* src = cut.tile(tx, ty);
            if (!src) continue;
            const Rect tile = Rect{tx * kTile, ty * kTile, kTile, kTile}.intersected(canvas);
            const Rect read = inflated(tile, halo).intersected(canvas);
            const auto cover = maskValues(cut, read);
            Rect inside, outside;
            for (int y = 0; y < read.h; ++y)
                for (int x = 0; x < read.w; ++x) {
                    const float v = cover[idx(x, y, read.w)];
                    const Rect pixel{read.x + x, read.y + y, 1, 1};
                    if (v > 0) inside = inside.united(pixel);
                    if (v < 1) outside = outside.united(pixel);
                }
            if (inside.empty() || outside.empty()) continue;
            // Une tuile uniforme n'a rien à faire. Près d'un bord, ne flouter que la bande utile.
            const Rect band = inflated(outside, halo).intersected(inside).intersected(tile);
            if (band.empty()) continue;
            const Rect win = inflated(band, halo).intersected(read);
            const auto near = gaussianBlur(maskValues(cut, win), win.w, win.h, params.radius);
            auto dst = std::make_shared<MaskTile>(*src);
            for (int y = band.y; y < band.bottom(); ++y)
                for (int x = band.x; x < band.right(); ++x) {
                    auto& v = dst->v[idx(x - tile.x, y - tile.y, kTile)];
                    const float fraction = near[idx(x - win.x, y - win.y, win.w)];
                    v = static_cast<uint8_t>(std::lround(v * (1 - 0.01f * (1 - fraction))));
                }
            out.setTile(tx, ty, std::move(dst));
        }
    return out;
}

Mask edgeBand(const Mask& sel, int r, const EdgeBrush* brush)
{
    const int W = sel.width(), H = sel.height();
    const Rect canvas{0, 0, W, H};
    const Rect content = sel.bounds().intersected(canvas);
    Mask out(W, H);
    if (content.empty()) return out; // rien de sélectionné : le pinceau n'est pas montré non plus
    const int reach = r + 1;
    const Rect area = inflated(content, reach).intersected(canvas);
    std::vector<std::shared_ptr<MaskTile>> tiles(static_cast<size_t>(out.tilesX()) * out.tilesY());
    std::vector<std::pair<int, int>> blocks;
    for (int ty = area.y / kTile; ty <= (area.bottom() - 1) / kTile; ++ty)
        for (int tx = area.x / kTile; tx <= (area.right() - 1) / kTile; ++tx) blocks.push_back({tx, ty});
    parallelFor(blocks.size(), [&](size_t b) {
        const auto [tx, ty] = blocks[b];
        const Rect core = Rect{tx * kTile, ty * kTile, kTile, kTile}.intersected(area);
        if (core.empty()) return;
        const Rect input = inflated(core, reach).intersected(area);
        const std::vector<float> values = maskValues(sel, input);
        const std::vector<float> grown = morph(values, input.w, input.h, r, true), shrunk = morph(values, input.w, input.h, r, false);
        auto tile = std::make_shared<MaskTile>();
        bool any = false;
        for (int y = core.y; y < core.bottom(); ++y)
            for (int x = core.x; x < core.right(); ++x) {
                const size_t i = idx(x - input.x, y - input.y, input.w);
                const float v = std::clamp(grown[i] - shrunk[i], 0.0f, 1.0f);
                const auto q = static_cast<uint8_t>(std::lround(v * 255));
                tile->v[idx(x - tx * kTile, y - ty * kTile, kTile)] = q;
                any = any || q;
            }
        if (any) tiles[static_cast<size_t>(ty) * out.tilesX() + tx] = std::move(tile);
    });
    if (brush) {
        const Rect br = brush->bounds().intersected(canvas);
        for (int y = br.y; y < br.bottom(); ++y)
            for (int x = br.x; x < br.right(); ++x) {
                const float bv = brush->at(x, y);
                if (bv == 0) continue;
                auto& t = tiles[static_cast<size_t>(y / kTile) * out.tilesX() + x / kTile];
                if (!t) t = std::make_shared<MaskTile>();
                uint8_t& slot = t->v[idx(x % kTile, y % kTile, kTile)];
                const float v = slot / 255.0f;
                slot = static_cast<uint8_t>(std::lround(std::clamp(bv >= 0 ? std::max(v, bv) : v * (1 + bv), 0.0f, 1.0f) * 255));
            }
    }
    return assemble(W, H, tiles);
}

// --- Pinceau d'amélioration du contour ---

std::optional<EdgeBrush> EdgeBrush::make(const std::vector<EdgeStroke>& strokes, Rect canvas)
{
    Rect bbox;
    std::vector<const EdgeStroke*> usable;
    for (const EdgeStroke& s : strokes) {
        if (!std::isfinite(s.size) || s.points.empty() ||
            std::ranges::any_of(s.points, [](const PointF& p) { return !std::isfinite(p.x) || !std::isfinite(p.y); }))
            continue;
        usable.push_back(&s);
        const float r = std::clamp(s.size, kBrushMin, kBrushMax) / 2;
        for (const PointF& p : s.points) bbox = bbox.united(dabBounds(p, r).intersected(canvas));
    }
    if (bbox.empty()) return std::nullopt;
    std::map<TileKey, std::vector<int8_t>> tiles;
    float maxAdd = 0;
    for (const EdgeStroke* s : usable) {
        const float r = std::clamp(s->size, kBrushMin, kBrushMax) / 2;
        if (s->add) maxAdd = std::max(maxAdd, 2 * r);
        const auto cov = paintTiles(s->points, s->size, canvas, [r](PointF p, PointF a, PointF b) { return std::clamp(r + 0.5f - segmentDistance(p, a, b), 0.0f, 1.0f); });
        const float target = s->add ? 1.0f : -1.0f;
        for (const auto& [key, c] : cov) {
            auto& v = tiles[key];
            if (v.empty()) v.assign(static_cast<size_t>(kTile) * kTile, 0);
            for (size_t i = 0; i < v.size(); ++i)
                if (c[i] > 0) {
                    const float cur = v[i] / 127.0f, cc = c[i] / 255.0f;
                    v[i] = static_cast<int8_t>(std::clamp(std::round((cur + (target - cur) * cc) * 127), -127.0f, 127.0f));
                }
        }
    }
    std::erase_if(tiles, [](const auto& t) { return std::ranges::all_of(t.second, [](int8_t c) { return c == 0; }); });
    if (tiles.empty()) return std::nullopt;
    EdgeBrush out;
    out.bounds_ = bbox;
    for (auto& [key, v] : tiles) {
        const auto [ty, tx] = key;
        for (int row = 0; row < kTile; ++row) {
            int first = -1, last = -1;
            for (int x = 0; x < kTile; ++x)
                if (v[idx(x, row, kTile)] > 0) {
                    if (first < 0) first = x;
                    last = x;
                }
            if (first >= 0) out.added_ = out.added_.united({tx * kTile + first, ty * kTile + row, last - first + 1, 1});
        }
        out.tiles_.push_back({{ty, tx}, std::move(v)});
    }
    out.window_ = static_cast<int>(std::clamp(std::ceil(maxAdd), 4.0f, 64.0f));
    return out;
}

const std::vector<int8_t>* EdgeBrush::tileAt(int tx, int ty) const
{
    const auto it = std::ranges::lower_bound(tiles_, std::pair{ty, tx}, {}, &std::pair<std::pair<int, int>, std::vector<int8_t>>::first);
    return it != tiles_.end() && it->first == std::pair{ty, tx} ? &it->second : nullptr;
}

float EdgeBrush::at(int x, int y) const
{
    const std::vector<int8_t>* v = tileAt(floorDiv(x, kTile), floorDiv(y, kTile));
    return v ? (*v)[idx(x - floorDiv(x, kTile) * kTile, y - floorDiv(y, kTile) * kTile, kTile)] / 127.0f : 0.0f;
}

bool EdgeBrush::touches(Rect r) const
{
    for (const auto& [key, v] : tiles_)
        if (!Rect{key.second * kTile, key.first * kTile, kTile, kTile}.intersected(r).empty()) return true;
    return false;
}

std::vector<float> EdgeBrush::read(Rect r) const
{
    std::vector<float> out(static_cast<size_t>(r.w) * static_cast<size_t>(r.h));
    for (const auto& [key, v] : tiles_) {
        const Rect o{key.second * kTile, key.first * kTile, kTile, kTile};
        const Rect tr = o.intersected(r);
        for (int y = tr.y; y < tr.bottom(); ++y)
            for (int x = tr.x; x < tr.right(); ++x) out[idx(x - r.x, y - r.y, r.w)] = v[idx(x - o.x, y - o.y, kTile)] / 127.0f;
    }
    return out;
}

// --- Décontamination ---

namespace {

// Coordonnées du tampon, même si le calque dépasse du document. La sélection, elle, est en coordonnées
// du document. Sans sélection fournie, c'est l'alpha du calque qui désigne la frange (Calque › Cache).
Rect decontaminateTiles(Plane& plane, const Mask* selection, float radius, float amount)
{
    if (!(amount > 0) || !std::isfinite(radius)) return {};
    const int rad = static_cast<int>(std::ceil(std::clamp(radius, 3.0f, 250.0f)));
    const float strength = std::min(amount, 100.0f) / 100;
    const auto& color = plane.pixels.color();
    const int nc = color ? color->format.colors() : 3;
    const auto channels = static_cast<size_t>(nc + 1);
    struct Block {
        int tx, ty;
        const Tile* source;
        std::shared_ptr<Tile> result;
        Rect changed;
    };
    std::vector<Block> blocks;
    const Rect bounds = selection ? selection->bounds().translated(-plane.x, -plane.y) : plane.pixels.bounds();
    for (const auto& [key, tile] : plane.pixels.tiles()) {
        const int tx = tileKeyX(key), ty = tileKeyY(key);
        if (!bounds.intersected({tx * kTile, ty * kTile, kTile, kTile}).empty())
            blocks.push_back({tx, ty, tile.get(), {}, {}});
    }
    const auto run = [&](size_t b) {
        Block& block = blocks[b];
        const Rect tile{block.tx * kTile, block.ty * kTile, kTile, kTile};
        const Rect area = tile.intersected(bounds);
        struct Fringe {
            int x, y;
            float k;
        };
        std::vector<Fringe> fringe;
        std::array<uint8_t, kTile> row;
        for (int y = area.y; y < area.bottom(); ++y) {
            if (selection) selection->readRow(y + plane.y, area.x + plane.x, area.w, row.data());
            for (int x = area.x; x < area.right(); ++x) {
                const float a = (selection ? row[static_cast<size_t>(x - area.x)] : block.source->at(x - tile.x, y - tile.y)[3]) / 255.0f;
                if (a > 0.02f && a < 0.98f) fringe.push_back({x, y, strength * std::clamp((1 - a) * 4, 0.0f, 1.0f)});
            }
        }
        if (fringe.empty()) return;
        std::shared_ptr<NativePixels> native;
        // La deuxième recherche, quatre fois plus large, ne concerne que les pixels restés sans voisin opaque.
        for (int window : {rad, rad * 4}) {
            if (fringe.empty()) break;
            Rect core;
            for (const auto& f : fringe) core = core.united({f.x, f.y, 1, 1});
            const Rect r = inflated(core, window);
            const size_t n = static_cast<size_t>(r.w) * static_cast<size_t>(r.h);
            std::vector<float> px(n * channels);
            if (color) readNative(plane.pixels, *color, r, px.data());
            else readRgba(plane.pixels, nullptr, r, px.data());
            // La couverture est sur huit bits, le poids et les couleurs gardent la précision du calque.
            std::vector<float> weights = selection ? maskValues(*selection, r.translated(plane.x, plane.y)) : std::vector<float>(n);
            for (size_t i = 0; i < n; ++i) {
                const float a = px[(i + 1) * channels - 1];
                const float coverage = selection ? weights[i] : std::round(a * 255) / 255;
                weights[i] = coverage >= 0.98f ? a : 0.0f;
            }
            const auto den = boxMean(weights, r.w, r.h, window);
            const auto index = [&](const Fringe& f) { return idx(f.x - r.x, f.y - r.y, r.w); };
            const auto found = [&](const Fringe& f) { return den[index(f)] > 1e-4f; };
            if (std::ranges::none_of(fringe, found)) continue;
            // Une composante à la fois, sans convertir les encres CMJN, le Lab ou la lumière linéaire en RVB écran.
            std::vector<float> values(n);
            for (int c = 0; c < nc; ++c) {
                const auto channel = static_cast<size_t>(c);
                for (size_t i = 0; i < n; ++i) values[i] = weights[i] * px[i * channels + channel];
                const auto num = boxMean(values, r.w, r.h, window);
                for (const auto& f : fringe) {
                    if (!found(f)) continue;
                    const size_t i = index(f);
                    const float old = px[i * channels + channel];
                    const float v = old + (num[i] / den[i] - old) * f.k;
                    const int x = f.x - tile.x, y = f.y - tile.y;
                    if (color) {
                        if (v == old) continue;
                        if (!native) native = std::make_shared<NativePixels>(*nativeOf(block.source, *color));
                        uint8_t* out = native->at(x, y);
                        writeSample(out, color->format.sample, c, v);
                        if (readSample(out, color->format.sample, c) == old) continue;
                    } else {
                        const uint8_t* src = block.source->at(x, y);
                        const auto value = static_cast<uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * src[3]));
                        if (value == src[c]) continue;
                        if (!block.result) block.result = std::make_shared<Tile>(*block.source);
                        block.result->at(x, y)[c] = value;
                    }
                    block.changed = block.changed.united({f.x, f.y, 1, 1});
                }
            }
            std::erase_if(fringe, found);
        }
        if (native && !block.changed.empty()) block.result = tileFromNative(std::move(native), *color);
    };
    // Les grands rayons nécessitent jusqu'à 1000 pixels de marge de chaque côté de la tuile.
    if (rad > 32) {
        for (size_t b = 0; b < blocks.size(); ++b) run(b);
    } else {
        parallelFor(blocks.size(), run);
    }
    Rect changed;
    for (auto& block : blocks)
        if (block.result) {
            plane.pixels.setTile(block.tx, block.ty, std::move(block.result));
            changed = changed.united(block.changed);
        }
    return changed.empty() ? Rect{} : changed.translated(plane.x, plane.y);
}

} // namespace

void decontaminate(Plane& plane, const Mask& alpha, float radius, float amount)
{
    decontaminateTiles(plane, &alpha, radius, amount);
}

// Marque chaque pixel de area avec le pixel le plus proche que le masque montre en entier : d'abord le plus proche de sa
// colonne, puis le plus proche de ceux-là le long de sa ligne (Felzenszwalb et Huttenlocher). Faux si rien n'est montré en
// entier, ou rien en partie (un bord franc n'a pas été mesuré).
static bool nearestRevealed(const std::vector<uint8_t>& mask, Rect area, std::vector<std::array<int, 2>>& near)
{
    constexpr std::array<int, 2> none{std::numeric_limits<int>::max(), std::numeric_limits<int>::max()};
    const int w = area.w, h = area.h;
    bool full = false, partly = false;
    near.resize(mask.size());
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const uint8_t v = mask[idx(x, y, w)];
            near[idx(x, y, w)] = v == 255 ? std::array{x, y} : none;
            full = full || v == 255;
            partly = partly || (v > 0 && v < 255);
        }
    if (!full || !partly) return false;
    for (int y = 1; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (near[idx(x, y, w)] == none) near[idx(x, y, w)] = near[idx(x, y - 1, w)];
    for (int y = h - 2; y >= 0; --y)
        for (int x = 0; x < w; ++x) {
            const auto down = near[idx(x, y + 1, w)];
            auto& slot = near[idx(x, y, w)];
            if (down != none && (slot == none || std::abs(down[1] - y) < std::abs(slot[1] - y))) slot = down;
        }
    parallelFor(static_cast<size_t>(h), [&](size_t line) {
        const int y = static_cast<int>(line);
        // Le premier x de la ligne plus proche de b que de a, d'une colonne avant lui
        const auto firstNearer = [&](const std::array<int, 2>& a, const std::array<int, 2>& b) {
            const int64_t ax = a[0], bx = b[0], ay = a[1] - y, by = b[1] - y;
            const int64_t num = bx * bx - ax * ax + by * by - ay * ay, den = 2 * (bx - ax);
            return (num >= 0 ? num / den : -((-num + den - 1) / den)) + 1;
        };
        std::vector<std::pair<std::array<int, 2>, int64_t>> kept; // les sources qui sont quelque part les plus proches
        auto* row = near.data() + line * static_cast<size_t>(w);
        for (int x = 0; x < w; ++x) {
            if (row[x] == none) continue;
            int64_t from = 0;
            while (!kept.empty()) {
                from = firstNearer(kept.back().first, row[x]);
                if (from > kept.back().second) break;
                kept.pop_back();
                from = 0;
            }
            kept.emplace_back(row[x], from);
        }
        size_t k = 0;
        for (int x = 0; x < w; ++x) {
            while (k + 1 < kept.size() && kept[k + 1].second <= x) ++k;
            row[x] = kept[k].first;
        }
    });
    return true;
}

// Les couleurs montrées en entier par le masque s'étendent aux autres pixels de area (coordonnées du tampon)
static Rect spreadRevealed(Plane& plane, const LayerMask& mask, Rect area, int rad, float strength)
{
    const int w = area.w, h = area.h;
    std::vector<uint8_t> levels(static_cast<size_t>(w) * static_cast<size_t>(h));
    for (int y = 0; y < h; ++y) readMaskRow(mask, area.x + plane.x, area.y + plane.y + y, w, levels.data() + idx(0, y, w));
    std::vector<std::array<int, 2>> near;
    if (!nearestRevealed(levels, area, near)) return {};
    const auto& color = plane.pixels.color();
    const int nc = color ? color->format.colors() : 3;
    const auto channels = static_cast<size_t>(nc + 1);
    const auto read = [&](const TileBuffer& b, Rect r) {
        std::vector<float> px(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * channels);
        if (color) readNative(b, *color, r, px.data());
        else readRgba(b, nullptr, r, px.data());
        return px;
    };
    // Par tuile de pixels à changer : les tuiles d'où viennent leurs couleurs
    const TileBuffer before = plane.pixels;
    const int cols = (w - 1) / kTile + 1, rows = (h - 1) / kTile + 1;
    const auto block = [&](int k) { return Rect{k % cols * kTile, k / cols * kTile, kTile, kTile}.intersected({0, 0, w, h}); };
    std::vector<std::vector<int>> takers(static_cast<size_t>(cols) * static_cast<size_t>(rows));
    for (int k = 0; k < cols * rows; ++k) {
        const Rect t = block(k);
        for (int y = t.y; y < t.bottom(); ++y)
            for (int x = t.x; x < t.right(); ++x)
                if (const auto [sx, sy] = near[idx(x, y, w)]; sx != x || sy != y) {
                    auto& list = takers[static_cast<size_t>(sy / kTile * cols + sx / kTile)];
                    if (list.empty() || list.back() != k) list.push_back(k);
                }
    }
    for (int s = 0; s < cols * rows; ++s) {
        if (takers[static_cast<size_t>(s)].empty()) continue;
        const Rect r = inflated(block(s), rad).intersected({0, 0, w, h});
        const std::vector<float> px = read(before, r.translated(area.x, area.y));
        const size_t n = static_cast<size_t>(r.w) * static_cast<size_t>(r.h);
        std::vector<float> weights(n), values(n);
        for (size_t i = 0; i < n; ++i)
            weights[i] = levels[idx(r.x + static_cast<int>(i % static_cast<size_t>(r.w)), r.y + static_cast<int>(i / static_cast<size_t>(r.w)), w)] == 255 ? 1.0f : 0.0f;
        const auto den = boxMean(weights, r.w, r.h, rad);
        std::vector<std::vector<float>> nums;
        for (int c = 0; c < nc; ++c) {
            for (size_t i = 0; i < n; ++i) values[i] = weights[i] * px[i * channels + static_cast<size_t>(c)];
            nums.push_back(boxMean(values, r.w, r.h, rad));
        }
        for (const int k : takers[static_cast<size_t>(s)]) {
            const Rect t = block(k), at = t.translated(area.x, area.y);
            std::vector<float> old = read(plane.pixels, at), now = old;
            for (int y = t.y; y < t.bottom(); ++y)
                for (int x = t.x; x < t.right(); ++x) {
                    const auto [sx, sy] = near[idx(x, y, w)];
                    if ((sx == x && sy == y) || sy / kTile * cols + sx / kTile != s) continue;
                    const size_t i = idx(sx - r.x, sy - r.y, r.w);
                    float* p = now.data() + idx(x - t.x, y - t.y, t.w) * channels;
                    for (int c = 0; c < nc; ++c) p[c] += (nums[static_cast<size_t>(c)][i] / den[i] - p[c]) * strength;
                }
            if (color) writeNative(plane.pixels, *color, at, now.data());
            else writeRgba(plane.pixels, nullptr, at, now.data(), old.data());
        }
    }
    return area.translated(plane.x, plane.y);
}

Rect colorDecontaminate(Plane& layer, float radius, float amount, const LayerMask* mask, Rect canvas)
{
    radius = std::clamp(radius, 1.0f, 100.0f);
    if (mask && mask->shown() && amount > 0 && !mask->any([](const LayerMask& m) { return m.enabled && (m.feather > 0 || m.density < 1.f); })) {
        const Rect content = contentBounds(layer);
        bool opaque = !content.empty();
        const auto& color = layer.pixels.color();
        const auto channels = static_cast<size_t>(color ? color->format.channels() : 4);
        std::vector<float> row(static_cast<size_t>(std::max(content.w, 0)) * channels);
        for (int y = content.y; opaque && y < content.bottom(); ++y) { // à sa profondeur : presque opaque en 16 bits ne l'est pas
            const Rect line = Rect{content.x, y, content.w, 1}.translated(-layer.x, -layer.y);
            if (color) readNative(layer.pixels, *color, line, row.data());
            else readRgba(layer.pixels, nullptr, line, row.data());
            for (size_t i = channels - 1; opaque && i < row.size(); i += channels) opaque = row[i] >= 1.0f;
        }
        if (opaque) {
            const LayerMask whole = mask->composed() || mask->inverted ? mergedMask(*mask, canvas) : *mask;
            Rect area = content;
            if (whole.outside() == 0) { // un masque qui cache le reste : le cadre de ce qu'il ne cache pas tout à fait
                area = {};
                const Rect in = whole.bounds().intersected(content);
                std::vector<uint8_t> values(static_cast<size_t>(std::max(in.w, 0)));
                for (int y = in.y; y < in.bottom(); ++y) {
                    readMaskRow(whole, in.x, y, in.w, values.data());
                    const auto first = std::ranges::find_if(values, [](uint8_t v) { return v > 0; });
                    if (first == values.end()) continue;
                    int last = in.w;
                    while (values[static_cast<size_t>(last - 1)] == 0) --last;
                    const int from = static_cast<int>(first - values.begin());
                    area = area.united({in.x + from, y, last - from, 1});
                }
            }
            if (area.empty()) return {};
            return spreadRevealed(layer, whole, area.translated(-layer.x, -layer.y), static_cast<int>(std::ceil(std::max(radius, 3.0f))), std::min(amount, 100.0f) / 100);
        }
    }
    return decontaminateTiles(layer, nullptr, radius, amount);
}

// --- Outils de l'espace de travail ---

Mask brushMask(const std::vector<PointF>& points, float size, float hardness, int width, int height)
{
    if (points.empty() || !std::isfinite(size) || !std::isfinite(hardness) ||
        std::ranges::any_of(points, [](const PointF& p) { return !std::isfinite(p.x) || !std::isfinite(p.y); }))
        return Mask(width, height);
    const float r = std::clamp(size, kBrushMin, kBrushMax) / 2;
    const float core = r * std::clamp(hardness, 0.0f, 100.0f) / 100;
    const auto cov = paintTiles(points, size, {0, 0, width, height}, [r, core](PointF p, PointF a, PointF b) { return softCoverage(segmentDistance(p, a, b), r, core); });
    Mask out(width, height);
    std::vector<std::shared_ptr<MaskTile>> tiles(static_cast<size_t>(out.tilesX()) * out.tilesY());
    for (const auto& [key, c] : cov) {
        auto t = std::make_shared<MaskTile>();
        std::copy(c.begin(), c.end(), t->v.begin());
        tiles[static_cast<size_t>(key.first) * out.tilesX() + key.second] = std::move(t);
    }
    return assemble(width, height, tiles);
}

namespace {

Mask applyOne(const Mask& base, const SelectionEdit& e, int w, int h, const std::function<QuickSampler(bool)>& samplerFor)
{
    using T = SelectionEdit::Tool;
    const auto combine = [&](const std::optional<QuickRegion>& region, Mask::Op op) {
        if (!region) return base;
        Mask out = base;
        out.combine(regionMask(*region, w, h), op);
        return out;
    };
    const Mask::Op op = e.add ? Mask::Op::Add : Mask::Op::Subtract;
    switch (e.tool) {
    case T::Quick: {
        std::vector<std::pair<float, float>> pts;
        for (const PointF& p : e.points) pts.push_back({p.x, p.y});
        return combine(quickSelect(samplerFor(e.sampleAllLayers), w, h, pts, e.size), op);
    }
    case T::Brush: return paint(base, brushMask(e.points, e.size, e.hardness, w, h), e.add, w, h);
    case T::Lasso: return paint(base, Mask::polygon(w, h, e.points, true, Mask::Rule::Lasso), e.add, w, h);
    case T::Object: {
        const QuickSampler sampler = samplerFor(e.sampleAllLayers);
        if (e.objectRect) {
            const Rect r = e.rect.intersected({0, 0, w, h});
            return combine(r.w < 1 || r.h < 1 ? std::nullopt : objectSelect(sampler, w, h, r), op);
        }
        return e.points.empty() ? base : combine(objectAt(sampler, w, h, e.points[0].x, e.points[0].y), op);
    }
    case T::Subject: {
        const Mask::Op sop = e.subjectMode == SelectionEdit::SubjectMode::Add        ? Mask::Op::Add
                             : e.subjectMode == SelectionEdit::SubjectMode::Subtract ? Mask::Op::Subtract
                                                                                     : Mask::Op::Replace;
        return combine(selectSubject(samplerFor(e.sampleAllLayers), w, h), sop);
    }
    case T::Clear: return Mask(w, h);
    case T::Invert: {
        Mask out = base;
        out.invert();
        return out;
    }
    }
    return base;
}

} // namespace

Mask applyEdits(const Mask& base, const std::vector<SelectionEdit>& edits, int width, int height, const std::function<QuickSampler(bool)>& samplerFor)
{
    Mask sel = base.width() == width && base.height() == height ? base : Mask(width, height);
    bool invert = false;
    SelectionEdit inv;
    inv.tool = SelectionEdit::Tool::Invert;
    for (const SelectionEdit& e : edits) {
        if (e.tool == SelectionEdit::Tool::Invert) {
            invert = !invert;
            continue;
        }
        if (std::exchange(invert, false)) sel = applyOne(sel, inv, width, height, samplerFor);
        sel = applyOne(sel, e, width, height, samplerFor);
    }
    if (invert) sel = applyOne(sel, inv, width, height, samplerFor);
    return sel;
}

Mask reduceMask(const Mask& m, int k)
{
    if (k <= 1) return m;
    const int w = (m.width() + k - 1) / k, h = (m.height() + k - 1) / k;
    std::vector<uint8_t> out(static_cast<size_t>(w) * static_cast<size_t>(h));
    std::vector<uint8_t> row(static_cast<size_t>(m.width()));
    for (int ty = 0; ty < m.tilesY(); ++ty)
        for (int tx = 0; tx < m.tilesX(); ++tx) {
            const MaskTile* t = m.tile(tx, ty);
            if (!t) continue;
            const int x0 = tx * kTile, y0 = ty * kTile;
            for (int y = y0; y < std::min(y0 + kTile, m.height()); ++y)
                for (int x = x0; x < std::min(x0 + kTile, m.width()); ++x) {
                    uint8_t& o = out[idx(x / k, y / k, w)];
                    o = std::max(o, t->v[idx(x - x0, y - y0, kTile)]);
                }
        }
    return Mask::fromBytes(w, h, out.data(), w);
}

} // namespace img

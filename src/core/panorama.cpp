#include "panorama.h"

#include "parallel.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>

namespace img::pano {

namespace {

constexpr size_t kNone = std::numeric_limits<size_t>::max();

// fn(y, ligne) sur les lignes de stride valeurs, en parallèle
template <class F> void rows(std::vector<float>& buf, size_t stride, F fn)
{
    if (stride == 0) return;
    parallelFor(buf.size() / stride, [&](size_t y) { fn(y, buf.data() + y * stride); });
}

Homography homography(double a, double b, double c, double d, double e, double f, double g = 0, double h = 0, double i = 1)
{
    return Homography{{a, b, c, d, e, f, g, h, i}};
}

// ---------------------------------------------------------------- coins et descripteurs

constexpr int kPatch = 15; // rayon du voisinage décrit

// Moyenne sur une boîte de rayon r, bords répétés : somme glissante par lignes puis par colonnes
std::vector<float> boxBlur(size_t w, size_t h, const std::vector<float>& v, int r)
{
    const auto den = static_cast<float>(2 * r + 1);
    const auto clampTo = [](int k, size_t n) { return static_cast<size_t>(std::clamp(k, 0, static_cast<int>(n) - 1)); };
    std::vector<float> tmp(w * h), out(w * h);
    rows(tmp, w, [&](size_t y, float* dst) {
        const float* src = v.data() + y * w;
        float acc = 0;
        for (int k = -r; k <= r; ++k) acc += src[clampTo(k, w)];
        for (int k = 0; k < static_cast<int>(w); ++k) {
            dst[k] = acc / den;
            acc += src[clampTo(k + r + 1, w)] - src[clampTo(k - r, w)];
        }
    });
    constexpr size_t kBand = 64; // colonnes traitées ensemble
    parallelFor((w + kBand - 1) / kBand, [&](size_t band) {
        const size_t x0 = band * kBand, n = std::min(kBand, w - x0);
        std::vector<float> acc(n, 0.f);
        const auto row = [&](int k) { return tmp.data() + clampTo(k, h) * w + x0; };
        for (int k = -r; k <= r; ++k)
            for (size_t i = 0; i < n; ++i) acc[i] += row(k)[i];
        for (int k = 0; k < static_cast<int>(h); ++k) {
            float* o = out.data() + static_cast<size_t>(k) * w + x0;
            const float *add = row(k + r + 1), *sub = row(k - r);
            for (size_t i = 0; i < n; ++i) {
                o[i] = acc[i] / den;
                acc[i] += add[i] - sub[i];
            }
        }
    });
    return out;
}

struct Corner {
    float x, y, score;
};

// Coins de Harris, les plus forts d'abord, espacés d'au moins minDist pixels
std::vector<Corner> harris(const Gray& g, size_t max, float minDist)
{
    if (g.w < 2 * kPatch + 3 || g.h < 2 * kPatch + 3) return {};
    const auto w = static_cast<size_t>(g.w), h = static_cast<size_t>(g.h);
    std::vector<float> xx(w * h), yy(w * h), xy(w * h);
    parallelFor(h - 2, [&](size_t row) {
        const size_t y = row + 1;
        const float *up = g.luma.data() + (y - 1) * w, *mid = up + w, *down = mid + w;
        for (size_t x = 1; x + 1 < w; ++x) {
            const float gx = (up[x + 1] + 2 * mid[x + 1] + down[x + 1]) - (up[x - 1] + 2 * mid[x - 1] + down[x - 1]);
            const float gy = (down[x - 1] + 2 * down[x] + down[x + 1]) - (up[x - 1] + 2 * up[x] + up[x + 1]);
            xx[y * w + x] = gx * gx;
            yy[y * w + x] = gy * gy;
            xy[y * w + x] = gx * gy;
        }
    });
    // Deux passes de boîte tiennent lieu de fenêtre gaussienne
    for (auto* p : {&xx, &yy, &xy}) *p = boxBlur(w, h, boxBlur(w, h, *p, 1), 1);
    std::vector<float> r(w * h);
    for (size_t i = 0; i < r.size(); ++i) {
        const float trace = xx[i] + yy[i];
        r[i] = xx[i] * yy[i] - xy[i] * xy[i] - 0.04f * (trace * trace);
    }
    const float peak = std::max(0.f, *std::max_element(r.begin(), r.end()));
    if (peak <= 0) return {};
    const int m = kPatch + 1;
    std::vector<std::vector<Corner>> found(static_cast<size_t>(std::max(0, g.h - 2 * m)));
    parallelFor(found.size(), [&](size_t row) {
        const int y = m + static_cast<int>(row);
        const auto at = [&](int px, int py) { return r[static_cast<size_t>(py) * w + static_cast<size_t>(px)]; };
        for (int x = m; x < g.w - m; ++x) {
            const float v = at(x, y);
            if (v < peak * 0.01f) continue;
            bool top = true;
            for (int dy = -1; dy <= 1 && top; ++dy)
                for (int dx = -1; dx <= 1 && top; ++dx) top = (dx == 0 && dy == 0) || at(x + dx, y + dy) <= v;
            if (top && !g.valid.empty())
                for (int py = y - kPatch; py <= y + kPatch && top; py += 5)
                    for (int px = x - kPatch; px <= x + kPatch && top; px += 5) top = g.valid[static_cast<size_t>(py) * w + static_cast<size_t>(px)] != 0;
            if (top) found[row].push_back({static_cast<float>(x), static_cast<float>(y), v});
        }
    });
    std::vector<Corner> cand;
    for (const auto& f : found) cand.insert(cand.end(), f.begin(), f.end());
    std::sort(cand.begin(), cand.end(), [](const Corner& a, const Corner& b) { return a.score != b.score ? a.score > b.score : a.y != b.y ? a.y < b.y : a.x < b.x; });
    // Espacement par une grille d'occupation
    const float cell = std::max(minDist, 1.f);
    const int gw = static_cast<int>(std::ceil(static_cast<float>(g.w) / cell)) + 1, gh = static_cast<int>(std::ceil(static_cast<float>(g.h) / cell)) + 1;
    std::vector<std::vector<Corner>> grid(static_cast<size_t>(gw) * static_cast<size_t>(gh));
    std::vector<Corner> out;
    for (const Corner& c : cand) {
        const int gx = static_cast<int>(c.x / cell), gy = static_cast<int>(c.y / cell);
        bool near = false;
        for (int cy = std::max(0, gy - 1); cy <= std::min(gh - 1, gy + 1) && !near; ++cy)
            for (int cx = std::max(0, gx - 1); cx <= std::min(gw - 1, gx + 1) && !near; ++cx)
                for (const Corner& o : grid[static_cast<size_t>(cy) * static_cast<size_t>(gw) + static_cast<size_t>(cx)])
                    near = near || std::hypot(o.x - c.x, o.y - c.y) < minDist;
        if (near) continue;
        grid[static_cast<size_t>(gy) * static_cast<size_t>(gw) + static_cast<size_t>(gx)].push_back(c);
        out.push_back(c);
        if (out.size() >= max) break;
    }
    return out;
}

// Les 256 paires de points comparées, tirées d'une gaussienne autour du centre (toujours les mêmes)
const std::array<std::array<float, 4>, 256>& briefPairs()
{
    static const auto pairs = [] {
        Random rng{0x0B21EF00};
        const auto unit = [&] { return static_cast<double>(rng.next() >> 11) / static_cast<double>(uint64_t{1} << 53); };
        std::array<std::array<float, 4>, 256> p{};
        for (auto& q : p)
            for (float& c : q) {
                const double u = std::max(unit(), 1e-12), v = unit();
                c = static_cast<float>(std::clamp(std::sqrt(-2 * std::log(u)) * std::cos(2 * std::numbers::pi * v) * 31.0 / 5.0, -13.0, 13.0));
            }
        return p;
    }();
    return pairs;
}

std::vector<std::array<uint64_t, 4>> describe(const Gray& g, const std::vector<Corner>& corners)
{
    const std::vector<float> smooth = boxBlur(static_cast<size_t>(g.w), static_cast<size_t>(g.h), g.luma, 2);
    const auto at = [&](float x, float y) {
        const int xi = std::clamp(static_cast<int>(std::round(x)), 0, g.w - 1), yi = std::clamp(static_cast<int>(std::round(y)), 0, g.h - 1);
        return smooth[static_cast<size_t>(yi) * static_cast<size_t>(g.w) + static_cast<size_t>(xi)];
    };
    const auto& pairs = briefPairs();
    std::vector<std::array<uint64_t, 4>> out(corners.size());
    parallelFor(corners.size(), [&](size_t i) {
        const Corner& c = corners[i];
        // Orientation : le centre de gravité des intensités du voisinage
        float m10 = 0, m01 = 0;
        for (int dy = -kPatch; dy <= kPatch; ++dy)
            for (int dx = -kPatch; dx <= kPatch; ++dx)
                if (dx * dx + dy * dy <= kPatch * kPatch) {
                    const float v = at(c.x + static_cast<float>(dx), c.y + static_cast<float>(dy));
                    m10 += static_cast<float>(dx) * v;
                    m01 += static_cast<float>(dy) * v;
                }
        const float angle = std::atan2(m01, m10), s = std::sin(angle), co = std::cos(angle);
        for (size_t k = 0; k < pairs.size(); ++k) {
            const auto& p = pairs[k];
            const float a = at(c.x + p[0] * co - p[1] * s, c.y + p[0] * s + p[1] * co), b = at(c.x + p[2] * co - p[3] * s, c.y + p[2] * s + p[3] * co);
            if (a < b) out[i][k / 64] |= uint64_t{1} << (k % 64);
        }
    });
    return out;
}

int hamming(const std::array<uint64_t, 4>& a, const std::array<uint64_t, 4>& b)
{
    int n = 0;
    for (size_t i = 0; i < 4; ++i) n += std::popcount(a[i] ^ b[i]);
    return n;
}

// Paires (indice dans a, indice dans b) nettement meilleures que la suivante, et réciproques
std::vector<std::pair<size_t, size_t>> matchDescriptors(const std::vector<std::array<uint64_t, 4>>& a, const std::vector<std::array<uint64_t, 4>>& b, float ratio)
{
    struct Best {
        size_t at = kNone;
        int first = std::numeric_limits<int>::max(), second = std::numeric_limits<int>::max();
    };
    const auto best = [](const std::array<uint64_t, 4>& d, const std::vector<std::array<uint64_t, 4>>& set) {
        Best r;
        for (size_t j = 0; j < set.size(); ++j) {
            const int h = hamming(d, set[j]);
            if (h < r.first) r.second = r.first, r.first = h, r.at = j;
            else if (h < r.second) r.second = h;
        }
        return r;
    };
    std::vector<size_t> to(a.size(), kNone);
    parallelFor(a.size(), [&](size_t i) {
        const Best m = best(a[i], b);
        if (m.at == kNone || m.first > 80) return;
        if (m.second != std::numeric_limits<int>::max() && static_cast<float>(m.first) > ratio * static_cast<float>(m.second)) return;
        if (best(b[m.at], a).at == i) to[i] = m.at;
    });
    std::vector<std::pair<size_t, size_t>> out;
    for (size_t i = 0; i < to.size(); ++i)
        if (to[i] != kNone) out.emplace_back(i, to[i]);
    return out;
}

// ---------------------------------------------------------------- mouvements

// Équations normales d'un problème de moindres carrés à n inconnues
struct Normal {
    size_t n;
    std::vector<double> ata, atb;
    explicit Normal(size_t count) : n(count), ata(count * count), atb(count) {}
    void add(std::initializer_list<std::pair<size_t, double>> row, double rhs, double weight = 1)
    {
        const double w2 = weight * weight;
        for (const auto& [i, a] : row) {
            atb[i] += w2 * a * rhs;
            for (const auto& [j, b] : row) ata[i * n + j] += w2 * a * b;
        }
    }
    std::vector<double> solve() const { return solveDense(n, ata, atb); }
};

// Normalisation de Hartley : le centre à l'origine, la distance moyenne à racine de 2
Homography normaliser(const std::vector<Point>& pts)
{
    const double n = static_cast<double>(std::max<size_t>(pts.size(), 1));
    double cx = 0, cy = 0, d = 0;
    for (const Point& p : pts) cx += p[0], cy += p[1];
    cx /= n, cy /= n;
    for (const Point& p : pts) d += std::hypot(p[0] - cx, p[1] - cy);
    d /= n;
    const double s = d > 1e-12 ? std::numbers::sqrt2 / d : 1;
    return homography(s, 0, -s * cx, 0, s, -s * cy);
}

size_t minPoints(Motion m) { return m == Motion::Translation ? 1 : m == Motion::Homography ? 4 : 2; }
size_t paramCount(Motion m) { return m == Motion::Translation ? 2 : m == Motion::Euclidean ? 3 : m == Motion::Similarity ? 4 : 8; }

void toParams(Motion motion, const Homography& h, std::vector<double>& out)
{
    std::array<double, 9> m = h.m;
    for (double& v : m) v /= h.m[8];
    switch (motion) {
    case Motion::Translation: out.insert(out.end(), {m[2], m[5]}); break;
    case Motion::Euclidean: out.insert(out.end(), {std::atan2(m[3], m[0]), m[2], m[5]}); break;
    case Motion::Similarity: out.insert(out.end(), {m[0], m[3], m[2], m[5]}); break;
    case Motion::Homography: out.insert(out.end(), m.begin(), m.begin() + 8); break;
    }
}
Homography fromParams(Motion motion, const double* p)
{
    switch (motion) {
    case Motion::Translation: return homography(1, 0, p[0], 0, 1, p[1]);
    case Motion::Euclidean: return homography(std::cos(p[0]), -std::sin(p[0]), p[1], std::sin(p[0]), std::cos(p[0]), p[2]);
    case Motion::Similarity: return homography(p[0], -p[1], p[2], p[1], p[0], p[3]);
    case Motion::Homography: break;
    }
    return homography(p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7]);
}

std::vector<Point> pick(const std::vector<Point>& pts, const std::vector<size_t>& at)
{
    std::vector<Point> out;
    out.reserve(at.size());
    for (size_t i : at) out.push_back(pts[i]);
    return out;
}

// RANSAC : le mouvement qui s'accorde au plus de paires, refait sur elles, et leurs indices
std::optional<std::pair<Homography, std::vector<size_t>>> ransac(Motion motion, const std::vector<Point>& src, const std::vector<Point>& dst, int iterations,
                                                                 double threshold, uint64_t seed)
{
    const size_t k = minPoints(motion), n = src.size();
    if (n < k) return std::nullopt;
    Random rng{seed ^ 0x5EED0FA1};
    const auto inliers = [&](const Homography& h) {
        std::vector<size_t> in;
        for (size_t i = 0; i < n; ++i)
            if (const auto [x, y] = h.apply(src[i][0], src[i][1]); std::isfinite(x) && std::hypot(x - dst[i][0], y - dst[i][1]) <= threshold) in.push_back(i);
        return in;
    };
    std::optional<std::pair<Homography, std::vector<size_t>>> best;
    for (int it = 0; it < iterations; ++it) {
        std::vector<size_t> idx;
        if (n == k) {
            idx.resize(k);
            std::iota(idx.begin(), idx.end(), size_t{0});
        }
        while (idx.size() < k)
            if (const size_t i = rng.below(n); std::find(idx.begin(), idx.end(), i) == idx.end()) idx.push_back(i);
        const auto h = fitMotion(motion, pick(src, idx), pick(dst, idx));
        if (!h) continue;
        if (auto in = inliers(*h); !best || in.size() > best->second.size()) best = {*h, std::move(in)};
    }
    if (!best || best->second.size() < k) return std::nullopt;
    const Homography again = fitMotion(motion, pick(src, best->second), pick(dst, best->second)).value_or(best->first);
    if (auto in = inliers(again); in.size() >= best->second.size()) best = {again, std::move(in)};
    return best;
}

Projection projectionOf(Layout l) { return l == Layout::Cylindrical ? Projection::Cylinder : l == Layout::Spherical ? Projection::Sphere : Projection::Plane; }
Motion motionOf(Layout l)
{
    switch (l) {
    case Layout::Cylindrical:
    case Layout::Spherical: return Motion::Euclidean;
    case Layout::Collage: return Motion::Similarity;
    case Layout::Reposition: return Motion::Translation;
    default: return Motion::Homography;
    }
}

Placement basePlacement(const Features& f, Projection projection, double focal, double k1)
{
    Placement p;
    p.projection = projection;
    p.focal = focal;
    p.center = {f.w / 2.0, f.h / 2.0};
    p.k1 = k1;
    return p;
}

} // namespace

uint64_t Random::next()
{
    state += 0x9E3779B97F4A7C15;
    uint64_t z = state;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EB;
    return z ^ (z >> 31);
}

std::vector<double> solveDense(size_t n, std::vector<double> a, std::vector<double> b)
{
    for (size_t c = 0; c < n; ++c) {
        size_t p = c;
        for (size_t r = c + 1; r < n; ++r)
            if (std::abs(a[r * n + c]) >= std::abs(a[p * n + c])) p = r;
        if (!(std::abs(a[p * n + c]) >= 1e-14)) return {};
        if (p != c) {
            for (size_t k = 0; k < n; ++k) std::swap(a[c * n + k], a[p * n + k]);
            std::swap(b[c], b[p]);
        }
        for (size_t r = c + 1; r < n; ++r) {
            const double f = a[r * n + c] / a[c * n + c];
            if (f == 0) continue;
            for (size_t k = c; k < n; ++k) a[r * n + k] -= f * a[c * n + k];
            b[r] -= f * b[c];
        }
    }
    std::vector<double> x(n);
    for (size_t r = n; r-- > 0;) {
        double s = 0;
        for (size_t k = r + 1; k < n; ++k) s += a[r * n + k] * x[k];
        x[r] = (b[r] - s) / a[r * n + r];
        if (!std::isfinite(x[r])) return {};
    }
    return x;
}

std::optional<Homography> fitMotion(Motion motion, const std::vector<Point>& src, const std::vector<Point>& dst)
{
    const size_t n = src.size();
    if (n < minPoints(motion)) return std::nullopt;
    const double nf = static_cast<double>(n);
    switch (motion) {
    case Motion::Translation: {
        double tx = 0, ty = 0;
        for (size_t i = 0; i < n; ++i) tx += dst[i][0] - src[i][0], ty += dst[i][1] - src[i][1];
        return homography(1, 0, tx / nf, 0, 1, ty / nf);
    }
    case Motion::Euclidean: {
        Point cs{0, 0}, cd{0, 0};
        for (size_t i = 0; i < n; ++i)
            for (size_t k = 0; k < 2; ++k) cs[k] += src[i][k] / nf, cd[k] += dst[i][k] / nf;
        double sxx = 0, sxy = 0;
        for (size_t i = 0; i < n; ++i) {
            const double ax = src[i][0] - cs[0], ay = src[i][1] - cs[1], bx = dst[i][0] - cd[0], by = dst[i][1] - cd[1];
            sxx += ax * bx + ay * by;
            sxy += ax * by - ay * bx;
        }
        const double t = std::atan2(sxy, sxx), s = std::sin(t), c = std::cos(t);
        return homography(c, -s, cd[0] - (c * cs[0] - s * cs[1]), s, c, cd[1] - (s * cs[0] + c * cs[1]));
    }
    case Motion::Similarity: {
        Normal ne(4);
        for (size_t i = 0; i < n; ++i) {
            ne.add({{0, src[i][0]}, {1, -src[i][1]}, {2, 1.0}}, dst[i][0]);
            ne.add({{0, src[i][1]}, {1, src[i][0]}, {3, 1.0}}, dst[i][1]);
        }
        const std::vector<double> v = ne.solve();
        if (v.empty()) return std::nullopt;
        return homography(v[0], -v[1], v[2], v[1], v[0], v[3]);
    }
    case Motion::Homography: break;
    }
    const Homography ts = normaliser(src), td = normaliser(dst);
    Normal ne(8);
    for (size_t i = 0; i < n; ++i) {
        const auto [x, y] = ts.apply(src[i][0], src[i][1]);
        const auto [u, v] = td.apply(dst[i][0], dst[i][1]);
        ne.add({{0, x}, {1, y}, {2, 1.0}, {6, -u * x}, {7, -u * y}}, u);
        ne.add({{3, x}, {4, y}, {5, 1.0}, {6, -v * x}, {7, -v * y}}, v);
    }
    const std::vector<double> h = ne.solve();
    const auto back = td.inverted();
    if (h.empty() || !back) return std::nullopt;
    Homography m = *back * homography(h[0], h[1], h[2], h[3], h[4], h[5], h[6], h[7]) * ts;
    if (!(std::abs(m.m[8]) > 1e-12)) return std::nullopt;
    const double k = m.m[8];
    for (double& v : m.m) v /= k;
    return m;
}

// ---------------------------------------------------------------- placements

Point Placement::project(double x, double y) const
{
    double dx = x - center[0], dy = y - center[1];
    if (k1 != 0) {
        const double s = 1 + k1 * (dx * dx + dy * dy) / (focal * focal);
        dx *= s, dy *= s;
    }
    switch (projection) {
    case Projection::Cylinder: return {focal * std::atan2(dx, focal), focal * dy / std::hypot(dx, focal)};
    case Projection::Sphere: return {focal * std::atan2(dx, focal), focal * std::atan2(dy, std::hypot(dx, focal))};
    case Projection::Plane: break;
    }
    return {dx, dy};
}

std::optional<Point> Placement::unproject(double a, double b) const
{
    constexpr double kLimit = 1.55; // un peu moins qu'un quart de tour
    double dx = a, dy = b;
    if (projection != Projection::Plane) {
        const double th = a / focal, ph = b / focal;
        if (std::abs(th) >= kLimit || (projection == Projection::Sphere && std::abs(ph) >= kLimit)) return std::nullopt;
        dx = focal * std::tan(th);
        dy = projection == Projection::Sphere ? focal * std::tan(ph) / std::cos(th) : b / std::cos(th);
    }
    if (const double ru = std::hypot(dx, dy); k1 != 0 && ru > 1e-9) {
        // Inverse de r_u = r_d (1 + k1 r_d² / f²), par la méthode de Newton
        double rd = ru;
        for (int i = 0; i < 8; ++i) {
            const double q = k1 * rd * rd / (focal * focal), dg = 1 + 3 * q;
            if (std::abs(dg) < 1e-9) break;
            rd -= (rd * (1 + q) - ru) / dg;
        }
        if (!std::isfinite(rd) || rd <= 0) return std::nullopt;
        dx *= rd / ru, dy *= rd / ru;
    }
    return Point{dx + center[0], dy + center[1]};
}

std::pair<double, double> Placement::forward(double x, double y) const
{
    const Point p = project(x, y);
    return h.apply(p[0], p[1]);
}

Placement Placement::scaled(double k) const
{
    Placement p = *this;
    p.focal *= k;
    p.center = {center[0] * k, center[1] * k};
    p.h = homography(k, 0, 0, 0, k, 0) * h * homography(1 / k, 0, 0, 0, 1 / k, 0);
    return p;
}

Placement Placement::translated(double dx, double dy) const
{
    Placement p = *this;
    p.h = homography(1, 0, dx, 0, 1, dy) * h;
    return p;
}

std::array<double, 4> Placement::bounds(double w, double height) const
{
    std::array<double, 4> b{1e300, 1e300, -1e300, -1e300};
    for (int i = 0; i <= 32; ++i) {
        const double t = i / 32.0;
        for (const auto& [x, y] : {std::pair{t * w, 0.0}, {t * w, height}, {0.0, t * height}, {w, t * height}})
            if (const auto [u, v] = forward(x, y); std::isfinite(u) && std::isfinite(v))
                b = {std::min(b[0], u), std::min(b[1], v), std::max(b[2], u), std::max(b[3], v)};
    }
    return b;
}

std::optional<Homography> Placement::matrix() const
{
    if (projection != Projection::Plane || k1 != 0) return std::nullopt;
    return h * homography(1, 0, -center[0], 0, 1, -center[1]);
}

std::optional<Point> Inverse::operator()(double u, double v) const
{
    if (!inv_) return std::nullopt;
    const auto& m = inv_->m;
    if (m[6] * u + m[7] * v + m[8] <= 1e-12) return std::nullopt; // derrière l'horizon
    const auto [a, b] = inv_->apply(u, v);
    return p_.unproject(a, b);
}

// ---------------------------------------------------------------- recalage

Features detect(const Gray& g, size_t max)
{
    Features f;
    f.w = g.w, f.h = g.h;
    const std::vector<Corner> corners = harris(g, max, std::clamp(static_cast<float>(std::max(g.w, g.h)) / 70.f, 3.f, 20.f));
    f.desc = describe(g, corners);
    for (const Corner& c : corners) f.points.push_back({c.x, c.y});
    return f;
}

std::vector<PairMatch> matchPairs(const std::vector<Features>& feats)
{
    std::vector<std::pair<size_t, size_t>> pairs;
    for (size_t a = 0; a < feats.size(); ++a)
        for (size_t b = a + 1; b < feats.size(); ++b) pairs.emplace_back(a, b);
    std::vector<std::optional<PairMatch>> found(pairs.size());
    parallelFor(pairs.size(), [&](size_t k) {
        const auto [a, b] = pairs[k];
        const Features &fa = feats[a], &fb = feats[b];
        if (fa.points.size() < 6 || fb.points.size() < 6) return;
        const auto m = matchDescriptors(fb.desc, fa.desc, 0.8f);
        if (m.size() < 8) return;
        std::vector<Point> src, dst;
        for (const auto& [i, j] : m) src.push_back(fb.points[i]), dst.push_back(fa.points[j]);
        const double threshold = std::clamp(std::max(fa.w, fa.h) / 300.0, 1.5, 4.0);
        const auto r = ransac(Motion::Homography, src, dst, 1200, threshold, a * 131 + b);
        // Vérification de Brown et Lowe : assez de paires d'accord pour que ce ne soit pas un hasard
        if (!r || static_cast<double>(r->second.size()) < 8 + 0.3 * static_cast<double>(m.size()) || r->second.size() < 10) return;
        found[k] = PairMatch{a, b, pick(dst, r->second), pick(src, r->second), r->first};
    });
    std::vector<PairMatch> out;
    for (auto& f : found)
        if (f) out.push_back(std::move(*f));
    return out;
}

std::optional<double> focalFromHomography(const Homography& h, Point ca, Point cb)
{
    const auto m = (homography(1, 0, -ca[0], 0, 1, -ca[1]) * h * homography(1, 0, cb[0], 0, 1, cb[1])).m;
    // Deux expressions de f² (numérateur, dénominateur) : la mieux conditionnée
    const auto choose = [](double n1, double d1, double n2, double d2) -> std::optional<double> {
        const bool ok1 = std::abs(d1) > 1e-12 && n1 / d1 > 0, ok2 = std::abs(d2) > 1e-12 && n2 / d2 > 0;
        if (ok1 && (!ok2 || std::abs(d1) >= std::abs(d2))) return n1 / d1;
        if (ok2) return n2 / d2;
        return std::nullopt;
    };
    const auto f1 = choose(-(m[0] * m[1] + m[3] * m[4]), m[6] * m[7], m[1] * m[1] + m[4] * m[4] - m[0] * m[0] - m[3] * m[3], m[6] * m[6] - m[7] * m[7]);
    const auto f0 = choose(-(m[2] * m[5]), m[0] * m[3] + m[1] * m[4], m[5] * m[5] - m[2] * m[2], m[0] * m[0] + m[1] * m[1] - m[3] * m[3] - m[4] * m[4]);
    if (f0 && f1) return std::sqrt(std::sqrt(*f0 * *f1));
    if (f0 || f1) return std::sqrt(f0 ? *f0 : *f1);
    return std::nullopt;
}

namespace {

struct Edge {
    size_t a, b, inliers;
    Homography toA;
};
struct PairData {
    size_t a, b;
    std::vector<Point> pa, pb;
};

std::optional<Alignment> alignLayout(const std::vector<Features>& feats, const std::vector<PairMatch>& matches, const AlignOptions& options, Layout layout,
                                     double focal)
{
    const size_t n = feats.size();
    const Projection projection = projectionOf(layout);
    const Motion motion = motionOf(layout);
    // Mouvement de chaque paire dans l'espace projeté
    std::vector<PairData> pairs;
    std::vector<Edge> edges;
    for (const PairMatch& m : matches) {
        const Placement pa = basePlacement(feats[m.a], projection, focal, 0), pb = basePlacement(feats[m.b], projection, focal, 0);
        std::vector<Point> qa, qb;
        for (const Point& p : m.ptsA) qa.push_back(pa.project(p[0], p[1]));
        for (const Point& p : m.ptsB) qb.push_back(pb.project(p[0], p[1]));
        const double threshold = std::clamp(std::max(feats[m.a].w, feats[m.a].h) / 250.0, 2.0, 5.0);
        const auto r = ransac(motion, qb, qa, 600, threshold, m.a * 977 + m.b);
        if (!r || r->second.size() < 8 || static_cast<double>(r->second.size()) < 0.5 * static_cast<double>(m.ptsA.size())) continue;
        edges.push_back({m.a, m.b, r->second.size(), r->first});
        // L'ajustement prend au plus 80 paires de points, réparties
        std::vector<size_t> sel;
        for (size_t i = 0, step = std::max<size_t>((r->second.size() + 79) / 80, 1); i < r->second.size(); i += step) sel.push_back(r->second[i]);
        pairs.push_back({m.a, m.b, pick(m.ptsA, sel), pick(m.ptsB, sel)});
    }
    if (edges.empty()) return std::nullopt;
    std::vector<size_t> degree(n);
    for (const Edge& e : edges) degree[e.a] += e.inliers, degree[e.b] += e.inliers;
    size_t reference = 0;
    if (options.reference && *options.reference < n) {
        reference = *options.reference;
    } else {
        // La mieux reliée ; à égalité, celle du milieu
        const auto off = [&](size_t i) { return std::abs(static_cast<long>(i) - static_cast<long>(n / 2)); };
        for (size_t i = 1; i < n; ++i)
            if (degree[i] != degree[reference] ? degree[i] > degree[reference] : off(i) <= off(reference)) reference = i;
    }
    // Arbre couvrant de poids maximal depuis la référence
    std::vector<std::optional<Homography>> tf(n);
    tf[reference] = homography(1, 0, feats[reference].w / 2.0, 0, 1, feats[reference].h / 2.0);
    for (;;) {
        size_t node = kNone, weight = 0;
        Homography t;
        for (const Edge& e : edges) {
            if (node != kNone && e.inliers <= weight) continue;
            if (tf[e.a] && !tf[e.b]) {
                node = e.b, t = *tf[e.a] * e.toA, weight = e.inliers;
            } else if (!tf[e.a] && tf[e.b]) {
                if (const auto inv = e.toA.inverted()) node = e.a, t = *tf[e.b] * *inv, weight = e.inliers;
            }
        }
        if (node == kNone) break;
        tf[node] = t;
    }
    std::vector<size_t> movable, slot(n, kNone);
    for (size_t i = 0; i < n; ++i)
        if (tf[i] && i != reference) slot[i] = movable.size(), movable.push_back(i);
    if (movable.empty()) return std::nullopt;

    // Ajustement de faisceaux : Levenberg-Marquardt, dérivées numériques
    const size_t mp = paramCount(motion);
    const bool refineFocal = projection != Projection::Plane;
    std::vector<double> params;
    for (size_t i : movable) toParams(motion, *tf[i], params);
    const size_t geo = params.size();
    if (options.geometric) params.push_back(0);
    if (refineFocal) params.push_back(std::log(focal));
    const size_t count = params.size();
    const auto decode = [&](const std::vector<double>& p) {
        const double k1 = options.geometric ? p[geo] : 0, f = refineFocal ? std::exp(p[count - 1]) : focal;
        std::vector<std::optional<Placement>> out(n);
        for (size_t i = 0; i < n; ++i) {
            if (!tf[i]) continue;
            out[i] = basePlacement(feats[i], projection, f, k1);
            out[i]->h = i == reference ? *tf[i] : fromParams(motion, p.data() + slot[i] * mp);
        }
        return out;
    };
    const auto residuals = [&](const std::vector<double>& p) {
        const auto pl = decode(p);
        std::vector<double> r;
        for (const PairData& d : pairs) {
            if (!pl[d.a] || !pl[d.b]) continue;
            for (size_t i = 0; i < d.pa.size(); ++i) {
                const auto [ua, va] = pl[d.a]->forward(d.pa[i][0], d.pa[i][1]);
                const auto [ub, vb] = pl[d.b]->forward(d.pb[i][0], d.pb[i][1]);
                r.push_back(ua - ub);
                r.push_back(va - vb);
            }
        }
        // Les termes communs restent raisonnables quand peu de paires les fixent
        if (options.geometric) r.push_back(p[geo] * 20);
        if (refineFocal) r.push_back((p[count - 1] - std::log(focal)) * 2);
        return r;
    };
    const auto cost = [](const std::vector<double>& r) {
        double s = 0;
        for (double v : r) s += v * v;
        return s;
    };
    std::vector<double> cur = residuals(params);
    double lambda = 1e-3;
    for (int it = 0; it < 40; ++it) {
        std::vector<std::vector<double>> cols(count);
        parallelFor(count, [&](size_t j) {
            const double step = 1e-6 * (1 + std::abs(params[j]));
            std::vector<double> pp = params;
            pp[j] += step;
            cols[j] = residuals(pp);
            pp[j] -= 2 * step;
            const std::vector<double> minus = residuals(pp);
            for (size_t i = 0; i < cols[j].size(); ++i) cols[j][i] = (cols[j][i] - minus[i]) / (2 * step);
        });
        std::vector<double> jtj(count * count), jtr(count);
        for (size_t a = 0; a < count; ++a) {
            jtr[a] = -std::inner_product(cols[a].begin(), cols[a].end(), cur.begin(), 0.0);
            for (size_t b = a; b < count; ++b) jtj[a * count + b] = jtj[b * count + a] = std::inner_product(cols[a].begin(), cols[a].end(), cols[b].begin(), 0.0);
        }
        bool improved = false;
        for (int t = 0; t < 8; ++t) {
            std::vector<double> a = jtj;
            for (size_t d = 0; d < count; ++d) a[d * count + d] += lambda * (jtj[d * count + d] + 1e-9);
            const std::vector<double> delta = solveDense(count, std::move(a), jtr);
            if (!delta.empty()) {
                std::vector<double> trial = params;
                for (size_t d = 0; d < count; ++d) trial[d] += delta[d];
                std::vector<double> rt = residuals(trial);
                if (const double was = cost(cur), now = cost(rt); now < was) {
                    params = std::move(trial);
                    cur = std::move(rt);
                    lambda = std::max(lambda * 0.3, 1e-9);
                    improved = was - now > 1e-10 * std::max(now, 1e-12);
                    break;
                }
            }
            lambda *= 10;
        }
        if (!improved) break;
    }
    Alignment out;
    out.layout = layout;
    out.reference = reference;
    out.placements = decode(params);
    size_t points = 0;
    for (const PairData& d : pairs) points += d.pa.size();
    cur.resize(cur.size() - (options.geometric ? 1 : 0) - (refineFocal ? 1 : 0));
    out.rms = std::sqrt(cost(cur) / static_cast<double>(std::max<size_t>(points, 1)));
    out.k1 = options.geometric ? params[geo] : 0;
    out.focal = refineFocal ? std::exp(params[count - 1]) : focal;
    return out;
}

// Un panorama en perspective est trop étiré quand une image grandit ou rétrécit beaucoup, se retourne, ou quand le
// champ dépasse environ 110°
bool tooStretched(const std::vector<Features>& feats, const Alignment& a)
{
    double x0 = 1e300, x1 = -1e300;
    for (size_t i = 0; i < feats.size(); ++i) {
        if (!a.placements[i]) continue;
        const Placement& p = *a.placements[i];
        const double w = feats[i].w, h = feats[i].h;
        const std::array<Point, 4> corners{{{0, 0}, {w, 0}, {w, h}, {0, h}}};
        std::array<std::pair<double, double>, 4> c;
        for (size_t k = 0; k < 4; ++k) c[k] = p.forward(corners[k][0], corners[k][1]);
        double area = 0;
        for (size_t k = 0; k < 4; ++k) area += c[k].first * c[(k + 1) % 4].second - c[(k + 1) % 4].first * c[k].second;
        if (const double ratio = area / 2 / (w * h); !std::isfinite(ratio) || ratio < 0.3 || ratio > 3) return true;
        for (size_t k = 0; k < 4; ++k) {
            const Point q = p.project(corners[k][0], corners[k][1]);
            if (p.h.m[6] * q[0] + p.h.m[7] * q[1] + p.h.m[8] <= 0) return true;
            x0 = std::min(x0, c[k].first), x1 = std::max(x1, c[k].first);
        }
    }
    return 2 * std::atan((x1 - x0) / 2 / a.focal) > 110 * std::numbers::pi / 180;
}

} // namespace

std::optional<Alignment> align(const std::vector<Features>& feats, const std::vector<PairMatch>& matches, const AlignOptions& options)
{
    if (feats.size() < 2 || matches.empty()) return std::nullopt;
    double focal = options.focal.value_or(0);
    if (!(focal > 1)) {
        double side = 1;
        for (const Features& f : feats) side = std::max<double>(side, std::max(f.w, f.h));
        std::vector<double> fs;
        for (const PairMatch& m : matches) {
            const Features &fa = feats[m.a], &fb = feats[m.b];
            if (const auto f = focalFromHomography(m.homography, {fa.w / 2.0, fa.h / 2.0}, {fb.w / 2.0, fb.h / 2.0}); f && *f > side * 0.2 && *f < side * 20)
                fs.push_back(*f);
        }
        std::sort(fs.begin(), fs.end());
        focal = fs.empty() ? side : fs[fs.size() / 2];
    }
    if (options.layout != Layout::Auto) return alignLayout(feats, matches, options, options.layout, focal);
    // Auto : en perspective, sauf si elle étire trop ; alors cylindrique, ou sphérique si le panorama est haut aussi
    if (auto a = alignLayout(feats, matches, options, Layout::Perspective, focal); a && !tooStretched(feats, *a)) return a;
    auto cyl = alignLayout(feats, matches, options, Layout::Cylindrical, focal);
    if (!cyl) return std::nullopt;
    double y0 = 1e300, y1 = -1e300;
    for (size_t i = 0; i < feats.size(); ++i)
        if (cyl->placements[i]) {
            const auto b = cyl->placements[i]->bounds(feats[i].w, feats[i].h);
            y0 = std::min(y0, b[1]), y1 = std::max(y1, b[3]);
        }
    if ((y1 - y0) / cyl->focal > 1.4) return alignLayout(feats, matches, options, Layout::Spherical, cyl->focal);
    return cyl;
}

// ---------------------------------------------------------------- exposition et vignetage

float Photometric::factor(size_t image, size_t channel, double r2) const
{
    const double v = std::exp(vignette[0] * r2 + vignette[1] * r2 * r2);
    return static_cast<float>(1 / (static_cast<double>(gains[image][channel]) * v));
}

double sourceRadius2(const Inverse& inverse, std::pair<int, int> size, double u, double v)
{
    const auto p = inverse(u, v);
    if (!p) return 0;
    const double w = size.first, h = size.second, dx = (*p)[0] - w / 2, dy = (*p)[1] - h / 2;
    return (dx * dx + dy * dy) / (w * w / 4 + h * h / 4);
}

Photometric photometric(const std::vector<Region>& images, const Geometry* geometry, bool gain, bool vignette)
{
    vignette = vignette && geometry;
    const size_t n = images.size(), ch = n ? static_cast<size_t>(images[0].ch) : 1;
    Photometric out;
    out.gains.assign(n, std::vector<float>(ch, 1.f));
    if (n == 0 || (!gain && !vignette)) return out;
    // Échantillons des recouvrements, sur une grille
    int x0 = std::numeric_limits<int>::max(), y0 = x0, x1 = std::numeric_limits<int>::min(), y1 = x1;
    for (const Region& im : images) x0 = std::min(x0, im.x0), y0 = std::min(y0, im.y0), x1 = std::max(x1, im.x0 + im.w), y1 = std::max(y1, im.y0 + im.h);
    const int step = static_cast<int>(
        std::ceil(std::sqrt(static_cast<double>(std::max<int64_t>((static_cast<int64_t>(x1) - x0) * (static_cast<int64_t>(y1) - y0) / 40000, 1)))));
    struct Sample {
        size_t a, b;
        const float *ca, *cb;
        double ra, rb;
    };
    std::vector<Inverse> inverses;
    if (geometry)
        for (const Placement& p : geometry->placements) inverses.emplace_back(p);
    const auto radius = [&](size_t i, int u, int v) -> std::optional<double> {
        if (!geometry) return 0.0;
        if (!inverses[i](u + 0.5, v + 0.5)) return std::nullopt;
        return sourceRadius2(inverses[i], geometry->sizes[i], u + 0.5, v + 0.5);
    };
    std::vector<Sample> samples;
    std::vector<std::pair<size_t, size_t>> cover;
    for (int y = y0; y < y1; y += step)
        for (int x = x0; x < x1; x += step) {
            cover.clear();
            for (size_t i = 0; i < n; ++i) {
                const Region& im = images[i];
                const int lx = x - im.x0, ly = y - im.y0;
                if (lx < 0 || ly < 0 || lx >= im.w || ly >= im.h) continue;
                if (const size_t k = static_cast<size_t>(ly) * static_cast<size_t>(im.w) + static_cast<size_t>(lx); im.alpha[k] > 0.999f) cover.emplace_back(i, k);
            }
            for (size_t p = 0; p < cover.size(); ++p)
                for (size_t q = p + 1; q < cover.size(); ++q) {
                    const auto [a, ka] = cover[p];
                    const auto [b, kb] = cover[q];
                    const float *ca = images[a].px.data() + ka * ch, *cb = images[b].px.data() + kb * ch;
                    bool ok = true;
                    for (size_t c = 0; c < ch && ok; ++c) ok = ca[c] >= 0.02f && ca[c] <= 0.98f && cb[c] >= 0.02f && cb[c] <= 0.98f;
                    // Un contenu différent (parallaxe, objet qui bouge) ne dit rien de l'exposition
                    for (size_t c = 0; c < ch && ok; ++c) ok = std::abs(std::log(ca[c] / cb[c])) <= 1;
                    if (!ok) continue;
                    const auto ra = radius(a, x, y), rb = radius(b, x, y);
                    if (ra && rb) samples.push_back({a, b, ca, cb, *ra, *rb});
                }
        }
    if (samples.size() < 20) return out;
    constexpr double kNoise = 1 / 0.05;
    const double prior = 1 / (gain ? 0.15 : 1e-4);
    // Le vignetage se règle sur la moyenne des couches, puis les gains par couche avec lui
    if (vignette) {
        Normal ne(n + 2);
        for (const Sample& s : samples) {
            double la = 0, lb = 0;
            for (size_t c = 0; c < ch; ++c) la += std::log(static_cast<double>(s.ca[c])), lb += std::log(static_cast<double>(s.cb[c]));
            ne.add({{s.a, 1.0}, {s.b, -1.0}, {n, s.ra - s.rb}, {n + 1, s.ra * s.ra - s.rb * s.rb}}, (la - lb) / static_cast<double>(ch), kNoise);
        }
        for (size_t i = 0; i < n; ++i) ne.add({{i, 1.0}}, 0, prior);
        ne.add({{n, 1.0}}, 0, 0.5);
        ne.add({{n + 1, 1.0}}, 0, 0.5);
        const std::vector<double> sol = ne.solve();
        if (sol.empty()) return out;
        out.vignette = {std::clamp(sol[n], -2.0, 0.5), std::clamp(sol[n + 1], -2.0, 2.0)};
    }
    for (size_t c = 0; c < ch && gain; ++c) {
        Normal ne(n);
        for (const Sample& s : samples) {
            const double va = out.vignette[0] * s.ra + out.vignette[1] * s.ra * s.ra, vb = out.vignette[0] * s.rb + out.vignette[1] * s.rb * s.rb;
            ne.add({{s.a, 1.0}, {s.b, -1.0}}, (std::log(static_cast<double>(s.ca[c])) - va) - (std::log(static_cast<double>(s.cb[c])) - vb), kNoise);
        }
        for (size_t i = 0; i < n; ++i) ne.add({{i, 1.0}}, 0, prior);
        if (const std::vector<double> g = ne.solve(); !g.empty())
            for (size_t i = 0; i < n; ++i) out.gains[i][c] = static_cast<float>(std::clamp(std::exp(g[i]), 0.2, 5.0));
    }
    return out;
}

// ---------------------------------------------------------------- raccords

std::vector<int> seamLabels(int gw, int gh, const std::vector<std::vector<float>>& luma, const std::vector<std::vector<uint8_t>>& cover,
                            const std::vector<size_t>& order)
{
    const auto w = static_cast<size_t>(gw), h = static_cast<size_t>(gh);
    constexpr float kInf = std::numeric_limits<float>::infinity();
    std::vector<int> label(w * h, -1);
    for (const size_t image : order) {
        const std::vector<uint8_t>& cov = cover[image];
        std::vector<uint8_t> overlap(w * h);
        double sx = 0, sy = 0, nx = 0, ny = 0;
        size_t no = 0, nn = 0;
        for (size_t i = 0; i < w * h; ++i) {
            if (!cov[i]) continue;
            const auto x = static_cast<double>(i % w), y = static_cast<double>(i / w);
            nx += x, ny += y, ++nn;
            if (label[i] >= 0) overlap[i] = 1, sx += x, sy += y, ++no;
            else label[i] = static_cast<int>(image);
        }
        if (no == 0) continue;
        const double cx = nx / static_cast<double>(nn), cy = ny / static_cast<double>(nn);
        const bool contained = nn == no;
        double ox = sx / static_cast<double>(no), oy = sy / static_cast<double>(no);
        if (contained) {
            // Une image tout entière dans le panorama garde le côté où elle se trouve par rapport au centre de celui-ci ;
            // au milieu, elle n'a pas de côté et les images d'avant gardent tout
            double px = 0, py = 0;
            size_t pn = 0;
            for (size_t i = 0; i < label.size(); ++i)
                if (label[i] >= 0) px += static_cast<double>(i % w), py += static_cast<double>(i / w), ++pn;
            ox = px / static_cast<double>(pn), oy = py / static_cast<double>(pn);
            if (std::abs(cx - ox) < 0.5 && std::abs(cy - oy) < 0.5) continue;
        }
        const bool vertical = std::abs(cx - ox) >= std::abs(cy - oy), positive = vertical ? cx > ox : cy > oy;
        const bool high = contained && !positive; // à coût égal, le raccord s'éloigne du côté de l'image contenue
        const size_t lines = vertical ? h : w, len = vertical ? w : h;
        const auto idx = [&](size_t line, size_t k) { return vertical ? line * w + k : k * w + line; };
        // Programmation dynamique ligne par ligne, dans le recouvrement
        std::vector<float> acc(w * h, kInf);
        std::vector<size_t> from(w * h, kNone);
        size_t previous = kNone;
        for (size_t line = 0; line < lines; ++line) {
            bool any = false;
            for (size_t k = 0; k < len; ++k) {
                const size_t i = idx(line, k);
                if (!overlap[i]) continue;
                any = true;
                float best = 0;
                size_t at = kNone;
                if (previous != kNone && previous + 1 == line) {
                    best = kInf;
                    for (const int dk : high ? std::array{1, 0, -1} : std::array{-1, 0, 1}) {
                        if ((dk < 0 && k == 0) || (dk > 0 && k + 1 == len)) continue;
                        const size_t kk = k + static_cast<size_t>(dk);
                        if (const float v = acc[idx(previous, kk)]; v < best) best = v, at = kk;
                    }
                    if (at == kNone) best = 0;
                }
                acc[i] = best + 0.002f + std::abs(luma[image][i] - luma[static_cast<size_t>(label[i])][i]);
                from[i] = at;
            }
            if (any) previous = line;
        }
        // Retour depuis la fin la moins chère ; une ligne non atteinte garde sa meilleure case
        std::vector<size_t> seam(lines, kNone);
        for (size_t line = lines; line-- > 0;) {
            if (seam[line] != kNone) continue;
            size_t k = kNone;
            for (size_t c = 0; c < len; ++c) {
                if (!overlap[idx(line, c)]) continue;
                if (k == kNone || (high ? acc[idx(line, c)] <= acc[idx(line, k)] : acc[idx(line, c)] < acc[idx(line, k)])) k = c;
            }
            if (k == kNone) continue;
            for (size_t l = line;;) {
                seam[l] = k;
                const size_t f = from[idx(l, k)];
                if (f == kNone || l == 0 || seam[l - 1] != kNone) break;
                --l;
                k = f;
            }
        }
        for (size_t line = 0; line < lines; ++line) {
            const size_t s = seam[line];
            if (s == kNone) continue;
            const auto side = [&](size_t k) { return positive ? k > s : k < s; };
            bool own = false;
            for (size_t k = 0; k < len && !own; ++k) own = overlap[idx(line, k)] && side(k);
            const bool take = contained && !own;
            for (size_t k = 0; k < len; ++k)
                if (const size_t i = idx(line, k); overlap[i] && (side(k) || (take && k == s))) label[i] = static_cast<int>(image);
        }
    }
    return label;
}

// ---------------------------------------------------------------- fusion multibande

int blendLevels(int w, int h)
{
    int s = std::min(w, h), n = 1;
    while (s > 16 && n < 7) s /= 2, ++n;
    return n;
}

namespace {

struct Level {
    size_t w = 0, h = 0;
    std::vector<float> px;
};

// Filtre binomial à cinq points, puis un pixel sur deux
Level reduce(const Level& s, size_t ch)
{
    constexpr float k[5] = {1, 4, 6, 4, 1};
    Level out{(s.w + 1) / 2, (s.h + 1) / 2, {}};
    const auto at = [](size_t x, size_t t, size_t n) { return std::min(x * 2 + t < 2 ? size_t{0} : x * 2 + t - 2, n - 1); };
    std::vector<float> tmp(out.w * s.h * ch);
    rows(tmp, out.w * ch, [&](size_t y, float* row) {
        const float* line = s.px.data() + y * s.w * ch;
        for (size_t x = 0; x < out.w; ++x)
            for (size_t c = 0; c < ch; ++c) {
                float v = 0;
                for (size_t t = 0; t < 5; ++t) v += k[t] * line[at(x, t, s.w) * ch + c];
                row[x * ch + c] = v / 16;
            }
    });
    const size_t stride = out.w * ch;
    out.px.resize(stride * out.h);
    rows(out.px, stride, [&](size_t y, float* row) {
        for (size_t t = 0; t < 5; ++t) {
            const float* line = tmp.data() + at(y, t, s.h) * stride;
            for (size_t i = 0; i < stride; ++i) row[i] += k[t] * line[i];
        }
        for (size_t i = 0; i < stride; ++i) row[i] /= 16;
    });
    return out;
}

// Agrandissement bilinéaire vers w × h, ajouté (sign 1) ou retiré (sign −1) des valeurs de to
void expandInto(const Level& s, size_t ch, std::vector<float>& to, size_t w, float sign)
{
    const auto place = [](size_t x, size_t n) {
        const float f = std::clamp((static_cast<float>(x) + 0.5f) / 2 - 0.5f, 0.f, static_cast<float>(n - 1));
        const auto i = static_cast<size_t>(f);
        return std::tuple{i, std::min(i + 1, n - 1), f - static_cast<float>(i)};
    };
    std::vector<std::tuple<size_t, size_t, float>> cols(w);
    for (size_t x = 0; x < w; ++x) cols[x] = place(x, s.w);
    rows(to, w * ch, [&](size_t y, float* row) {
        const auto [y0, y1, ty] = place(y, s.h);
        const float *r0 = s.px.data() + y0 * s.w * ch, *r1 = s.px.data() + y1 * s.w * ch;
        for (size_t x = 0; x < w; ++x) {
            const auto& [x0, x1, tx] = cols[x];
            for (size_t c = 0; c < ch; ++c) {
                const float top = r0[x0 * ch + c] + (r0[x1 * ch + c] - r0[x0 * ch + c]) * tx, bottom = r1[x0 * ch + c] + (r1[x1 * ch + c] - r1[x0 * ch + c]) * tx;
                row[x * ch + c] += sign * (top + (bottom - top) * ty);
            }
        }
    });
}

// Les pixels de poids nul prennent la couleur des alentours : les niveaux de la pyramide n'y tirent pas de noir
void pushPull(size_t w, size_t h, size_t ch, std::vector<float>& px, const std::vector<float>& wt)
{
    if (w <= 1 && h <= 1) return;
    const size_t nw = (w + 1) / 2, nh = (h + 1) / 2;
    std::vector<float> cpx(nw * nh * ch), cw(nw * nh);
    parallelFor(nh, [&](size_t cy) {
        for (size_t y = 2 * cy; y < std::min(2 * cy + 2, h); ++y)
            for (size_t x = 0; x < w; ++x) {
                const float a = wt[y * w + x];
                const size_t j = cy * nw + x / 2;
                cw[j] += a;
                for (size_t c = 0; c < ch; ++c) cpx[j * ch + c] += a * px[(y * w + x) * ch + c];
            }
        for (size_t j = cy * nw; j < (cy + 1) * nw; ++j) {
            if (!(cw[j] > 0)) continue;
            for (size_t c = 0; c < ch; ++c) cpx[j * ch + c] /= cw[j];
            cw[j] = 1;
        }
    });
    const auto filled = std::count(cw.begin(), cw.end(), 1.f);
    if (filled > 0 && filled < static_cast<std::ptrdiff_t>(cw.size())) pushPull(nw, nh, ch, cpx, cw);
    parallelFor(h, [&](size_t y) {
        for (size_t x = 0; x < w; ++x) {
            const float a = wt[y * w + x];
            if (a >= 1) continue;
            for (size_t c = 0; c < ch; ++c) {
                float& v = px[(y * w + x) * ch + c];
                v = a * v + (1 - a) * cpx[((y / 2) * nw + x / 2) * ch + c];
            }
        }
    });
}

} // namespace

std::pair<std::vector<float>, std::vector<float>> multiband(int width, int height, const std::vector<Region>& images, const std::vector<std::vector<float>>& weights,
                                                            int levelCount)
{
    const auto w = static_cast<size_t>(width), h = static_cast<size_t>(height);
    const size_t ch = images.empty() ? 1 : static_cast<size_t>(images[0].ch), levels = static_cast<size_t>(std::clamp(levelCount, 1, 16));
    std::vector<Level> acc(levels), sum(levels);
    for (size_t l = 0, lw = w, lh = h; l < levels; ++l, lw = (lw + 1) / 2, lh = (lh + 1) / 2) {
        acc[l] = {lw, lh, std::vector<float>(lw * lh * ch)};
        sum[l] = {lw, lh, std::vector<float>(lw * lh)};
    }
    // Les images une à une : la mémoire ne dépend pas de leur nombre
    for (size_t k = 0; k < images.size(); ++k) {
        const Region& im = images[k];
        // Grille de l'image : une marge autour d'elle, calée sur celle du niveau le plus grossier
        const int align = 1 << (levels - 1), margin = align * 4;
        const int gx0 = std::max(im.x0 - margin, 0) / align * align, gy0 = std::max(im.y0 - margin, 0) / align * align;
        const auto gw = static_cast<size_t>(std::max(std::min(im.x0 + im.w + margin, width) - gx0, 1));
        const auto gh = static_cast<size_t>(std::max(std::min(im.y0 + im.h + margin, height) - gy0, 1));
        Level colour{gw, gh, std::vector<float>(gw * gh * ch)}, weight{gw, gh, std::vector<float>(gw * gh)};
        {
            std::vector<float> bin(gw * gh);
            parallelFor(gh, [&](size_t gy) {
                const int y = static_cast<int>(gy) + gy0 - im.y0;
                if (y < 0 || y >= im.h) return;
                for (size_t gx = 0; gx < gw; ++gx) {
                    const int x = static_cast<int>(gx) + gx0 - im.x0;
                    if (x < 0 || x >= im.w) continue;
                    const size_t i = static_cast<size_t>(y) * static_cast<size_t>(im.w) + static_cast<size_t>(x), g = gy * gw + gx;
                    std::copy_n(im.px.data() + i * ch, ch, colour.px.data() + g * ch);
                    weight.px[g] = weights[k][i] * std::min(im.alpha[i], 1.f);
                    bin[g] = im.alpha[i] > 0.5f ? 1.f : 0.f;
                }
            });
            pushPull(gw, gh, ch, colour.px, bin);
        }
        // Laplacien des couleurs, gaussienne des poids, ajoutés niveau par niveau
        for (size_t l = 0; l < levels; ++l) {
            Level nextColour, nextWeight;
            if (l + 1 < levels) {
                nextColour = reduce(colour, ch);
                expandInto(nextColour, ch, colour.px, colour.w, -1);
                nextWeight = reduce(weight, 1);
            }
            const size_t ox = static_cast<size_t>(gx0) >> l, oy = static_cast<size_t>(gy0) >> l, pw = acc[l].w, ph = acc[l].h;
            parallelFor(std::min(colour.h, ph > oy ? ph - oy : 0), [&](size_t y) {
                const float *g = weight.px.data() + y * weight.w, *c0 = colour.px.data() + y * colour.w * ch;
                float *o = acc[l].px.data() + ((y + oy) * pw + ox) * ch, *s = sum[l].px.data() + (y + oy) * pw + ox;
                for (size_t x = 0; x < colour.w && ox + x < pw; ++x) {
                    if (g[x] <= 0) continue;
                    s[x] += g[x];
                    for (size_t c = 0; c < ch; ++c) o[x * ch + c] += g[x] * c0[x * ch + c];
                }
            });
            colour = std::move(nextColour);
            weight = std::move(nextWeight);
        }
    }
    for (size_t l = 0; l < levels; ++l)
        rows(acc[l].px, acc[l].w * ch, [&](size_t y, float* row) {
            const float* s = sum[l].px.data() + y * acc[l].w;
            for (size_t x = 0; x < acc[l].w; ++x)
                for (size_t c = 0; c < ch; ++c) row[x * ch + c] = s[x] > 1e-8f ? row[x * ch + c] / s[x] : 0;
        });
    for (size_t l = levels - 1; l-- > 0;) expandInto(acc[l + 1], ch, acc[l].px, acc[l].w, 1);
    std::vector<float> cov(w * h);
    for (const Region& im : images)
        for (int y = std::max(0, -im.y0); y < im.h && im.y0 + y < height; ++y)
            for (int x = std::max(0, -im.x0); x < im.w && im.x0 + x < width; ++x) {
                float& v = cov[static_cast<size_t>(im.y0 + y) * w + static_cast<size_t>(im.x0 + x)];
                v = std::max(v, im.alpha[static_cast<size_t>(y) * static_cast<size_t>(im.w) + static_cast<size_t>(x)]);
            }
    return {std::move(acc[0].px), std::move(cov)};
}

} // namespace img::pano

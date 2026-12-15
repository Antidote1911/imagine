#include "direct.h"

#include "parallel.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <numeric>

namespace img::pano {

namespace {

constexpr size_t kParams = 8;
constexpr std::array<float, 5> kBinomial{1 / 16.f, 4 / 16.f, 6 / 16.f, 4 / 16.f, 1 / 16.f};
// Demi-largeur de la recherche : 10 % de décalage et d'échelle, 5° de rotation, 5 % du reste
constexpr std::array<double, kParams> kSpan{0.10, 0.10, 0.10, 0.08726646259971647, 0.05, 0.05, 0.05, 0.05};

std::vector<size_t> freeParams(Motion m)
{
    switch (m) {
    case Motion::Translation: return {0, 1};
    case Motion::Euclidean: return {0, 1, 3};
    case Motion::Similarity: return {0, 1, 2, 3};
    case Motion::Homography: break;
    }
    return {0, 1, 2, 3, 4, 5, 6, 7};
}

std::vector<float> halved(const std::vector<float>& src, size_t sw, size_t sh, size_t w, size_t h)
{
    const auto at = [](size_t x, size_t k, size_t n) { return std::min(2 * x + k < 2 ? size_t{0} : 2 * x + k - 2, n - 1); };
    std::vector<float> tmp(w * sh), out(w * h);
    parallelFor(sh, [&](size_t y) {
        for (size_t x = 0; x < w; ++x)
            for (size_t k = 0; k < 5; ++k) tmp[y * w + x] += kBinomial[k] * src[y * sw + at(x, k, sw)];
    });
    parallelFor(h, [&](size_t y) {
        for (size_t k = 0; k < 5; ++k) {
            const float* line = tmp.data() + at(y, k, sh) * w;
            for (size_t x = 0; x < w; ++x) out[y * w + x] += kBinomial[k] * line[x];
        }
    });
    return out;
}

std::vector<Gray> pyramid(const Gray& g)
{
    std::vector<Gray> out{g};
    while (out.back().h > 64 && out.back().w > 8) {
        const Gray& l = out.back();
        const auto sw = static_cast<size_t>(l.w), sh = static_cast<size_t>(l.h), w = (sw + 1) / 2, h = (sh + 1) / 2;
        Gray n;
        n.w = static_cast<int>(w), n.h = static_cast<int>(h);
        n.luma = halved(l.luma, sw, sh, w, h);
        if (!l.valid.empty()) {
            const std::vector<float> c = halved(std::vector<float>(l.valid.begin(), l.valid.end()), sw, sh, w, h);
            n.valid.resize(c.size());
            for (size_t i = 0; i < c.size(); ++i) n.valid[i] = c[i] > 0.5f;
        }
        out.push_back(std::move(n));
    }
    return out;
}

// Cubique à quatre points (PhotoCraft)
std::array<double, 4> spline(double t)
{
    return {((-1.0 / 3 * t + 0.8) * t - 0.46666667) * t, ((t - 1.8) * t - 0.2) * t + 1, ((1.2 - t) * t + 0.8) * t, ((1.0 / 3 * t - 0.2) * t - 0.13333334) * t};
}

float sampleAt(const Gray& g, double sx, double sy)
{
    const double fx = std::floor(sx), fy = std::floor(sy);
    const auto wx = spline(sx - fx), wy = spline(sy - fy);
    const int x0 = static_cast<int>(fx), y0 = static_cast<int>(fy);
    double acc = 0;
    for (int j = 0; j < 4; ++j) {
        const float* line = g.luma.data() + static_cast<size_t>(std::clamp(y0 + j - 1, 0, g.h - 1)) * static_cast<size_t>(g.w);
        double r = 0;
        for (int i = 0; i < 4; ++i) r += wx[static_cast<size_t>(i)] * static_cast<double>(line[std::clamp(x0 + i - 1, 0, g.w - 1)]);
        acc += wy[static_cast<size_t>(j)] * r;
    }
    return static_cast<float>(acc);
}

// Le point (sx, sy) tombe-t-il dans g, sur un pixel couvert ?
bool covered(const Gray& g, double sx, double sy)
{
    if (!(sx >= 0 && sy >= 0 && sx <= g.w - 1 && sy <= g.h - 1)) return false;
    return g.valid.empty() || g.valid[static_cast<size_t>(sy + 0.5) * static_cast<size_t>(g.w) + static_cast<size_t>(sx + 0.5)];
}

struct Cost {
    double rms = 1e9;
    size_t count = 0;
    double correlation = 0;
};
Cost costOf(const Gray& ref, const Gray& target, const Pose& pose)
{
    const auto inv = pose.matrix(target.w, target.h).inverted();
    if (!inv) return {};
    struct Row {
        double r = 0, t = 0, rr = 0, tt = 0, rt = 0;
        size_t n = 0;
    };
    std::vector<Row> lines(static_cast<size_t>(ref.h));
    parallelFor(lines.size(), [&](size_t y) {
        Row s;
        const size_t line = y * static_cast<size_t>(ref.w);
        for (size_t x = 0; x < static_cast<size_t>(ref.w); ++x) {
            if (!ref.valid.empty() && !ref.valid[line + x]) continue;
            const auto [sx, sy] = inv->apply(static_cast<double>(x), static_cast<double>(y));
            if (!covered(target, sx, sy)) continue;
            const double r = ref.luma[line + x], t = sampleAt(target, sx, sy);
            s.r += r, s.t += t, s.rr += r * r, s.tt += t * t, s.rt += r * t, ++s.n;
        }
        lines[y] = s;
    });
    Row s;
    for (const Row& l : lines) s.r += l.r, s.t += l.t, s.rr += l.rr, s.tt += l.tt, s.rt += l.rt, s.n += l.n;
    if (s.n < 16) return {1e9, s.n, 0};
    const double n = static_cast<double>(s.n);
    const double vr = std::max(s.rr - s.r * s.r / n, 0.0), vt = std::max(s.tt - s.t * s.t / n, 0.0), cov = s.rt - s.r * s.t / n;
    return {std::sqrt(std::max((vr + vt - 2 * cov) / n, 0.0)), s.n, vr > 0 && vt > 0 ? std::clamp(cov / std::sqrt(vr * vt), -1.0, 1.0) : 0.0};
}

using Vertex = std::vector<double>;

// Nelder et Mead dans la boîte [lo, hi], depuis x0 avec un premier pas step, jusqu'à la précision tol (200 pas au plus)
Vertex minimize(const std::function<double(const Vertex&)>& f, const Vertex& x0, const Vertex& lo, const Vertex& hi, const Vertex& step, const Vertex& tol)
{
    const size_t n = x0.size();
    const auto make = [&](auto value) {
        Vertex v(n);
        for (size_t k = 0; k < n; ++k) v[k] = std::clamp<double>(value(k), lo[k], hi[k]);
        return v;
    };
    std::vector<std::pair<double, Vertex>> s{{0, x0}};
    for (size_t j = 0; j < n; ++j) s.emplace_back(0, make([&](size_t k) { return x0[k] + (k == j ? step[k] : 0); }));
    for (auto& [value, v] : s) value = f(v);
    const auto less = [](const auto& a, const auto& b) { return a.first < b.first; };
    for (int it = 0; it < 200; ++it) {
        std::stable_sort(s.begin(), s.end(), less);
        bool done = std::abs(s[n].first - s[0].first) <= 1e-4 * (1 + std::abs(s[0].first));
        for (size_t j = 1; j <= n && done; ++j)
            for (size_t k = 0; k < n && done; ++k) done = std::abs(s[j].second[k] - s[0].second[k]) <= tol[k];
        if (done) break;
        Vertex c(n);
        for (size_t j = 0; j < n; ++j)
            for (size_t k = 0; k < n; ++k) c[k] += s[j].second[k] / static_cast<double>(n);
        const Vertex worst = s[n].second;
        const Vertex xr = make([&](size_t k) { return c[k] + (c[k] - worst[k]); });
        const double fr = f(xr);
        if (fr < s[0].first) {
            const Vertex xe = make([&](size_t k) { return c[k] + 2 * (xr[k] - c[k]); });
            const double fe = f(xe);
            s[n] = fe < fr ? std::pair{fe, xe} : std::pair{fr, xr};
        } else if (fr < s[n - 1].first) {
            s[n] = {fr, xr};
        } else {
            const Vertex xc = make([&](size_t k) { return c[k] + 0.5 * (worst[k] - c[k]); });
            if (const double fc = f(xc); fc < s[n].first) {
                s[n] = {fc, xc};
            } else {
                const Vertex best = s[0].second;
                for (size_t j = 1; j <= n; ++j) {
                    s[j].second = make([&](size_t k) { return best[k] + 0.5 * (s[j].second[k] - best[k]); });
                    s[j].first = f(s[j].second);
                }
            }
        }
    }
    return std::min_element(s.begin(), s.end(), less)->second;
}

} // namespace

Homography Pose::matrix(int width, int height) const
{
    const double w = width, h = height, cx = w / 2, cy = h / 2, c = std::cos(v[3]), s = std::sin(v[3]), sc = v[2];
    const double gx = v[6] / w, gy = v[7] / h;
    const double a = sc * c + cx * gx, b = sc * (c * v[5] - s * v[4]) + cx * gy, d = sc * s + cy * gx, e = sc * (s * v[5] + c * v[4]) + cy * gy;
    return Homography{{a, b, cx + v[0] * w - (a * cx + b * cy), d, e, cy + v[1] * h - (d * cx + e * cy), gx, gy, 1 - gx * cx - gy * cy}};
}

Registration registerDirect(const Gray& reference, const Gray& target, Motion motion, const Pose& init)
{
    const std::vector<Gray> refs = pyramid(reference), targets = pyramid(target);
    const std::vector<size_t> free = freeParams(motion);
    const double w = target.w, h = target.h, r = std::max(w, h) / 2;
    // Pixels dont bouge le bord du calque pour une unité de chaque paramètre
    const std::array<double, kParams> gain{w, h, r, r, h / 2, h / 2, w / 4, h / 4};
    Vertex lo, hi;
    for (size_t k : free) lo.push_back(init.v[k] - kSpan[k]), hi.push_back(init.v[k] + kSpan[k]);
    Registration out;
    out.pose = init;
    for (size_t level = std::min(refs.size(), targets.size()); level-- > 0;) {
        const double px = static_cast<double>(uint64_t{1} << level); // un pixel de ce niveau
        const auto with = [&](const Vertex& x) {
            Pose p = out.pose;
            for (size_t k = 0; k < free.size(); ++k) p.v[free[k]] = x[k];
            return p;
        };
        Vertex x0, step, tol;
        for (size_t k : free) x0.push_back(out.pose.v[k]), step.push_back(px / gain[k]), tol.push_back(0.1 * px / gain[k]);
        out.pose = with(minimize([&](const Vertex& x) { return costOf(refs[level], targets[level], with(x)).rms; }, x0, lo, hi, step, tol));
        const Cost c = costOf(refs[level], targets[level], out.pose);
        out.rms = c.rms, out.overlap = c.count, out.correlation = c.correlation;
    }
    return out;
}

Gray warpGray(const Gray& target, const Pose& pose)
{
    Gray out;
    out.w = target.w, out.h = target.h;
    const auto w = static_cast<size_t>(target.w), h = static_cast<size_t>(target.h);
    out.luma.resize(w * h);
    out.valid.resize(w * h);
    const auto inv = pose.matrix(target.w, target.h).inverted();
    if (!inv) return out;
    parallelFor(h, [&](size_t y) {
        for (size_t x = 0; x < w; ++x) {
            const auto [sx, sy] = inv->apply(static_cast<double>(x), static_cast<double>(y));
            if (!(sx >= 0 && sy >= 0 && sx <= target.w - 1 && sy <= target.h - 1)) continue;
            out.luma[y * w + x] = sampleAt(target, sx, sy);
            out.valid[y * w + x] = covered(target, sx, sy);
        }
    });
    return out;
}

} // namespace img::pano

// Sélection → tracé (« Créer un tracé de travail »), d'après PhotoCraft (crates/vector/src/trace.rs) :
// 1. carrés marchants au niveau 0,5 entre les centres des pixels (contours fermés sans croisement) ;
// 2. sommets là où la direction tourne de plus de 60° sur ±1,5 px ;
// 3. chaque morceau entre deux sommets est ajusté par des courbes de Bézier (P. J. Schneider, « An Algorithm for
//    Automatically Fitting Digitized Curves », Graphics Gems, 1990), coupé au pire point jusqu'à la tolérance.
// Le premier contour combine, les suivants excluent : c'est l'aire pair-impair des contours emboîtés.
#include "path.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

namespace img {

namespace {

using P = std::pair<double, double>;
P sub(P a, P b) { return {a.first - b.first, a.second - b.second}; }
P add(P a, P b) { return {a.first + b.first, a.second + b.second}; }
P mul(P a, double k) { return {a.first * k, a.second * k}; }
double dot(P a, P b) { return a.first * b.first + a.second * b.second; }
double len(P a) { return std::hypot(a.first, a.second); }
P norm(P a)
{
    const double l = len(a);
    return l > 1e-12 ? P{a.first / l, a.second / l} : P{0, 0};
}

constexpr double kCornerTurn = 60.0;

using EdgeId = std::tuple<int, int, int>; // (x, y, 0 : bord horizontal, 1 : vertical)

std::vector<std::vector<P>> contours(const Mask& m, int w, int h)
{
    const auto get = [&](int x, int y) -> float { return x < 0 || y < 0 || x >= w || y >= h ? 0.0f : m.at(x, y) / 255.0f; };
    const float lvl = 0.5f;
    const auto point = [&](std::pair<int, int> a, std::pair<int, int> b) -> P {
        const float va = get(a.first, a.second), vb = get(b.first, b.second);
        double t = std::abs(vb - va) > 1e-9f ? static_cast<double>((lvl - va) / (vb - va)) : 0.5;
        t = std::isfinite(t) ? std::clamp(t, 0.0, 1.0) : 0.5;
        const double ax = a.first + 0.5, ay = a.second + 0.5, bx = b.first + 0.5, by = b.second + 0.5;
        return {ax + (bx - ax) * t, ay + (by - ay) * t};
    };
    std::map<EdgeId, EdgeId> next;
    for (int cy = -1; cy < h; ++cy)
        for (int cx = -1; cx < w; ++cx) {
            const bool tl = get(cx, cy) >= lvl, tr = get(cx + 1, cy) >= lvl, br = get(cx + 1, cy + 1) >= lvl, bl = get(cx, cy + 1) >= lvl;
            const int idx = int(tl) | int(tr) << 1 | int(br) << 2 | int(bl) << 3;
            if (idx == 0 || idx == 15) continue;
            const EdgeId top{cx, cy, 0}, bottom{cx, cy + 1, 0}, left{cx, cy, 1}, right{cx + 1, cy, 1};
            const auto seg = [&](EdgeId a, EdgeId b) { next[a] = b; };
            const float centre = (get(cx, cy) + get(cx + 1, cy) + get(cx + 1, cy + 1) + get(cx, cy + 1)) / 4;
            switch (idx) {
            case 1: seg(left, top); break;
            case 2: seg(top, right); break;
            case 3: seg(left, right); break;
            case 4: seg(right, bottom); break;
            case 5:
                if (centre >= lvl) seg(left, bottom), seg(right, top);
                else seg(left, top), seg(right, bottom);
                break;
            case 6: seg(top, bottom); break;
            case 7: seg(left, bottom); break;
            case 8: seg(bottom, left); break;
            case 9: seg(bottom, top); break;
            case 10:
                if (centre >= lvl) seg(top, left), seg(bottom, right);
                else seg(top, right), seg(bottom, left);
                break;
            case 11: seg(bottom, right); break;
            case 12: seg(right, left); break;
            case 13: seg(right, top); break;
            case 14: seg(top, left); break;
            default: break;
            }
        }
    const auto edgePoint = [&](EdgeId e) {
        const auto [x, y, v] = e;
        return v == 0 ? point({x, y}, {x + 1, y}) : point({x, y}, {x, y + 1});
    };
    std::vector<EdgeId> keys;
    keys.reserve(next.size());
    for (const auto& [k, v] : next) keys.push_back(k);
    std::sort(keys.begin(), keys.end(), [](const EdgeId& a, const EdgeId& b) {
        return std::tie(std::get<1>(a), std::get<0>(a), std::get<2>(a)) < std::tie(std::get<1>(b), std::get<0>(b), std::get<2>(b));
    });
    std::vector<std::vector<P>> out;
    for (const EdgeId& start : keys) {
        if (!next.count(start)) continue;
        std::vector<P> lp;
        EdgeId cur = start;
        for (auto it = next.find(cur); it != next.end(); it = next.find(cur)) {
            lp.push_back(edgePoint(cur));
            const EdgeId n = it->second;
            next.erase(it);
            cur = n;
            if (cur == start) break;
        }
        lp.erase(std::unique(lp.begin(), lp.end(), [](P a, P b) { return std::abs(a.first - b.first) < 1e-9 && std::abs(a.second - b.second) < 1e-9; }),
                 lp.end());
        if (lp.size() >= 3) out.push_back(std::move(lp));
    }
    return out;
}

P walk(const std::vector<P>& lp, size_t i, double window, bool fwd, bool closed = true)
{
    const size_t n = lp.size();
    double acc = 0;
    size_t cur = i;
    for (size_t step = 0; step < std::min<size_t>(n, 256); ++step) {
        if (!closed && (fwd ? cur + 1 >= n : cur == 0)) break; // un tracé ouvert s'arrête à ses bouts
        const size_t nx = fwd ? (cur + 1) % n : (cur + n - 1) % n;
        const double d = len(sub(lp[nx], lp[cur]));
        if (acc + d >= window) return add(lp[cur], mul(sub(lp[nx], lp[cur]), (window - acc) / std::max(d, 1e-12)));
        acc += d;
        cur = nx;
    }
    return lp[cur];
}

std::vector<size_t> corners(const std::vector<P>& lp, double window)
{
    const size_t n = lp.size();
    std::vector<size_t> out;
    if (n < 3) return out;
    const double cosThresh = std::cos(kCornerTurn * 3.14159265358979323846 / 180);
    std::vector<double> turn(n);
    for (size_t i = 0; i < n; ++i) turn[i] = dot(norm(sub(lp[i], walk(lp, i, window, false))), norm(sub(walk(lp, i, window, true), lp[i])));
    for (size_t i = 0; i < n; ++i) {
        if (turn[i] >= cosThresh) continue;
        // Minimum local du cosinus sur ±window (à égalité : le premier)
        bool isMin = true;
        double acc = 0;
        size_t j = i;
        for (size_t s = 0; acc < window && s < std::min<size_t>(n, 256); ++s) {
            const size_t nx = (j + 1) % n;
            acc += len(sub(lp[nx], lp[j]));
            j = nx;
            if (j == i) break;
            if (turn[j] < turn[i]) {
                isMin = false;
                break;
            }
        }
        acc = 0;
        j = i;
        for (size_t s = 0; isMin && acc < window && s < std::min<size_t>(n, 256); ++s) {
            const size_t pv = (j + n - 1) % n;
            acc += len(sub(lp[j], lp[pv]));
            j = pv;
            if (j == i) break;
            if (turn[j] <= turn[i]) isMin = false;
        }
        if (isMin) out.push_back(i);
    }
    return out;
}

using Bez = std::array<P, 4>;
P bezier(const Bez& b, double t)
{
    const double u = 1 - t;
    return add(add(mul(b[0], u * u * u), mul(b[1], 3 * u * u * t)), add(mul(b[2], 3 * u * t * t), mul(b[3], t * t * t)));
}
P bezierD1(const Bez& b, double t)
{
    const double u = 1 - t;
    return add(add(mul(sub(b[1], b[0]), 3 * u * u), mul(sub(b[2], b[1]), 6 * u * t)), mul(sub(b[3], b[2]), 3 * t * t));
}
P bezierD2(const Bez& b, double t)
{
    return add(mul(add(sub(b[2], mul(b[1], 2)), b[0]), 6 * (1 - t)), mul(add(sub(b[3], mul(b[2], 2)), b[1]), 6 * t));
}

std::vector<double> chordParams(const std::vector<P>& pts)
{
    std::vector<double> u(pts.size(), 0.0);
    for (size_t i = 1; i < pts.size(); ++i) u[i] = u[i - 1] + len(sub(pts[i], pts[i - 1]));
    if (const double total = u.back(); total > 0)
        for (double& v : u) v /= total;
    return u;
}

Bez generate(const std::vector<P>& pts, const std::vector<double>& u, P t1, P t2)
{
    const P p0 = pts.front(), p3 = pts.back();
    double c00 = 0, c01 = 0, c11 = 0, x0 = 0, x1 = 0;
    for (size_t i = 0; i < u.size(); ++i) {
        const double t = u[i], mt = 1 - t, b1 = 3 * mt * mt * t, b2 = 3 * mt * t * t;
        const P a1 = mul(t1, b1), a2 = mul(t2, b2);
        c00 += dot(a1, a1);
        c01 += dot(a1, a2);
        c11 += dot(a2, a2);
        const P tmp = sub(pts[i], add(mul(p0, mt * mt * mt + b1), mul(p3, b2 + t * t * t)));
        x0 += dot(a1, tmp);
        x1 += dot(a2, tmp);
    }
    const double det = c00 * c11 - c01 * c01;
    double al = 0, ar = 0;
    if (std::abs(det) > 1e-12) {
        al = (x0 * c11 - x1 * c01) / det;
        ar = (c00 * x1 - c01 * x0) / det;
    }
    const double seg = len(sub(p3, p0));
    if (al < 1e-6 * seg || ar < 1e-6 * seg) al = ar = seg / 3;
    return {p0, add(p0, mul(t1, al)), add(p3, mul(t2, ar)), p3};
}

std::pair<double, size_t> maxError(const std::vector<P>& pts, const Bez& b, const std::vector<double>& u)
{
    std::pair<double, size_t> best{0.0, pts.size() / 2};
    for (size_t i = 1; i + 1 < pts.size(); ++i) {
        const P d = sub(bezier(b, u[i]), pts[i]);
        if (const double e = dot(d, d); e >= best.first) best = {e, i};
    }
    return best;
}

std::vector<double> reparam(const std::vector<P>& pts, const std::vector<double>& u, const Bez& b)
{
    std::vector<double> out(u.size());
    for (size_t i = 0; i < u.size(); ++i) {
        const double t = u[i];
        const P q = bezier(b, t), d1 = bezierD1(b, t), d2 = bezierD2(b, t);
        const double num = dot(sub(q, pts[i]), d1), den = dot(d1, d1) + dot(sub(q, pts[i]), d2);
        out[i] = std::abs(den) < 1e-12 ? t : std::clamp(t - num / den, 0.0, 1.0);
    }
    return out;
}

void fitCubic(const std::vector<P>& pts, P t1, P t2, double err2, std::vector<Bez>& out, int depth)
{
    const size_t n = pts.size();
    if (n == 2 || depth > 40) {
        const double d = len(sub(pts.back(), pts.front())) / 3;
        out.push_back({pts.front(), add(pts.front(), mul(t1, d)), add(pts.back(), mul(t2, d)), pts.back()});
        return;
    }
    std::vector<double> u = chordParams(pts);
    Bez b = generate(pts, u, t1, t2);
    auto [e, split] = maxError(pts, b, u);
    if (e < err2) {
        out.push_back(b);
        return;
    }
    if (e < err2 * 16) {
        for (int k = 0; k < 6; ++k) {
            u = reparam(pts, u, b);
            b = generate(pts, u, t1, t2);
            std::tie(e, split) = maxError(pts, b, u);
            if (e < err2) {
                out.push_back(b);
                return;
            }
        }
    }
    split = std::clamp<size_t>(split, 1, n - 2);
    P tc = norm(sub(pts[split - 1], pts[split + 1]));
    if (len(tc) < 0.5) tc = norm(sub(pts[split - 1], pts[split]));
    fitCubic(std::vector<P>(pts.begin(), pts.begin() + static_cast<std::ptrdiff_t>(split) + 1), t1, tc, err2, out, depth + 1);
    fitCubic(std::vector<P>(pts.begin() + static_cast<std::ptrdiff_t>(split), pts.end()), mul(tc, -1), t2, err2, out, depth + 1);
}

Subpath fitClosed(const std::vector<P>& lp, double tol, double window)
{
    Subpath s;
    s.closed = true;
    const size_t n = lp.size();
    if (n < 3) return s;
    const std::vector<size_t> cs = corners(lp, window);
    std::vector<Bez> segs;
    std::vector<bool> cornerAtStart;
    if (cs.empty()) {
        std::vector<P> pts = lp;
        pts.push_back(lp[0]);
        const P t = norm(sub(lp[1 % n], lp[n - 1]));
        fitCubic(pts, t, mul(t, -1), tol * tol, segs, 0);
        cornerAtStart.assign(segs.size(), false);
    } else {
        for (size_t k = 0; k < cs.size(); ++k) {
            const size_t c = cs[k], end = cs[(k + 1) % cs.size()];
            std::vector<P> pts{lp[c]};
            size_t j = c;
            do {
                j = (j + 1) % n;
                pts.push_back(lp[j]);
            } while (j != end);
            const size_t m = pts.size();
            const P t1 = norm(sub(pts[std::min<size_t>(1, m - 1)], pts[0])), t2 = norm(sub(pts[m >= 2 ? m - 2 : 0], pts[m - 1]));
            const size_t before = segs.size();
            fitCubic(pts, t1, t2, tol * tol, segs, 0);
            for (size_t q = before; q < segs.size(); ++q) cornerAtStart.push_back(q == before);
        }
    }
    const auto pt = [](P p) { return PathPoint{p.first, p.second}; };
    for (size_t i = 0; i < segs.size(); ++i) s.knots.push_back({pt(segs[i][0]), pt(segs[i][0]), pt(segs[i][1]), !cornerAtStart[i]});
    for (size_t i = 0; i < segs.size(); ++i) s.knots[(i + 1) % segs.size()].in = pt(segs[i][2]);
    return s;
}

} // namespace

Subpath fitFreehand(const std::vector<PathPoint>& points, double tolerance, bool closed)
{
    Subpath s;
    s.closed = closed;
    std::vector<P> lp;
    for (const PathPoint& p : points)
        if (std::isfinite(p.x) && std::isfinite(p.y) && (lp.empty() || len(sub(P{p.x, p.y}, lp.back())) > 1e-6)) lp.emplace_back(p.x, p.y);
    if (lp.size() < 2) return s;
    tolerance = std::clamp(std::isfinite(tolerance) ? tolerance : 2.0, 0.1, 100.0);
    // Sommets : virages de plus de 80° sur ±2 × tolérance (les bouts d'un tracé ouvert sont toujours des sommets)
    const double window = std::max(2 * tolerance, 1.5);
    const double cosThresh = std::cos(80.0 * 3.14159265358979323846 / 180);
    const size_t n = lp.size();
    std::vector<size_t> cuts{0};
    for (size_t i = 1; i + 1 < n; ++i) {
        const P a = norm(sub(lp[i], walk(lp, i, window, false, false))), b = norm(sub(walk(lp, i, window, true, false), lp[i]));
        if (dot(a, b) < cosThresh && i - cuts.back() > 2) cuts.push_back(i);
    }
    cuts.push_back(n - 1);
    std::vector<Bez> segs;
    std::vector<bool> cornerAtStart;
    for (size_t k = 0; k + 1 < cuts.size(); ++k) {
        std::vector<P> pts(lp.begin() + static_cast<std::ptrdiff_t>(cuts[k]), lp.begin() + static_cast<std::ptrdiff_t>(cuts[k + 1]) + 1);
        if (pts.size() < 2) continue;
        const size_t m = pts.size();
        const P t1 = norm(sub(pts[1], pts[0])), t2 = norm(sub(pts[m - 2], pts[m - 1]));
        const size_t before = segs.size();
        fitCubic(pts, t1, t2, tolerance * tolerance, segs, 0);
        for (size_t q = before; q < segs.size(); ++q) cornerAtStart.push_back(q == before);
    }
    const auto pt = [](P p) { return PathPoint{p.first, p.second}; };
    for (size_t i = 0; i < segs.size(); ++i) s.knots.push_back({pt(segs[i][0]), pt(segs[i][0]), pt(segs[i][1]), !cornerAtStart[i]});
    if (!segs.empty()) {
        const P end = segs.back()[3];
        if (closed && len(sub(end, segs.front()[0])) < 1e-6) {
            s.knots.front().in = pt(segs.back()[2]);
        } else {
            s.knots.push_back({pt(end), pt(segs.back()[2]), pt(end), false});
        }
        for (size_t i = 0; i + 1 < segs.size(); ++i) s.knots[i + 1].in = pt(segs[i][2]);
    }
    return s;
}

Path traceSelection(const Mask& selection, double tolerance)
{
    Path p;
    if (selection.empty()) return p;
    const int w = selection.width(), h = selection.height();
    const auto loops = contours(selection, w, h);
    for (size_t i = 0; i < loops.size(); ++i) {
        Subpath s = fitClosed(loops[i], std::max(tolerance * 0.5, 0.05), 1.5);
        s.op = i == 0 ? PathOp::Combine : PathOp::Exclude;
        if (!s.knots.empty()) p.subpaths.push_back(std::move(s));
    }
    return p;
}

} // namespace img

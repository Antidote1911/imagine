// Sélection → tracé (« Créer un tracé de travail »), d'après PhotoCraft (crates/vector/src/trace.rs) :
// 1. carrés marchants au niveau 0,5 entre les centres des pixels (contours fermés sans croisement) ;
// 2. sommets là où la direction tourne de plus de 60° sur ±1,5 px ;
// 3. chaque morceau entre deux sommets est ajusté par des courbes de Bézier (P. J. Schneider, « An Algorithm for
//    Automatically Fitting Digitized Curves », Graphics Gems, 1990), coupé au pire point jusqu'à la tolérance.
// Un tracé de travail (traceOutline) a peu de points d'ancrage, sur des pixels entiers, et des côtés droits (#29302).
// Le premier contour combine, les suivants excluent : c'est l'aire pair-impair des contours emboîtés.
#include "path.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <map>
#include <numbers>
#include <optional>
#include <span>
#include <tuple>
#include <utility>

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

constexpr double kMaskTurn = 60.0, kFreehandTurn = 80.0;
// Contour d'une sélection : portée la plus courte où se voit un sommet, angle d'un sommet vu de plus loin (une marche d'un pixel
// y tourne moins), rotation la plus grande d'un segment
constexpr double kMaskWindow = 1.5, kOutlineTurn = 40.0, kOutlineSegmentTurn = 100.0;

using EdgeId = std::tuple<int, int, int>; // (x, y, 0 : bord horizontal, 1 : vertical)

// Numéro de la région (pixels liés par un côté) de chaque pixel intérieur d'une grille w × h, 0 dehors
template <class F> std::vector<int> labelAreas(int w, int h, F inside)
{
    std::vector<int> label(static_cast<size_t>(w) * static_cast<size_t>(h), 0);
    std::deque<std::pair<int, int>> queue; // en largeur : la file ne garde que le front
    int count = 0;
    const auto visit = [&](int x, int y) {
        if (x < 0 || y < 0 || x >= w || y >= h || !inside(x, y)) return;
        int& l = label[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)];
        if (l) return;
        l = count;
        queue.emplace_back(x, y);
    };
    for (int sy = 0; sy < h; ++sy)
        for (int sx = 0; sx < w; ++sx) {
            ++count;
            visit(sx, sy);
            while (!queue.empty()) {
                const auto [x, y] = queue.front();
                queue.pop_front();
                visit(x - 1, y), visit(x + 1, y), visit(x, y - 1), visit(x, y + 1);
            }
        }
    return label;
}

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
    // Deux pixels intérieurs en diagonale : la moyenne des quatre décide si le bord est adouci. À bord franc elle ne
    // dit rien : ils ne sont joints que s'ils sont déjà de la même région (#29322).
    std::vector<int> areas;
    const auto joined = [&](int cx, int cy, std::pair<int, int> a, std::pair<int, int> b) {
        const std::array cell{get(cx, cy), get(cx + 1, cy), get(cx + 1, cy + 1), get(cx, cy + 1)};
        if (std::any_of(cell.begin(), cell.end(), [](float v) { return v > 0 && v < 1; })) return (cell[0] + cell[1] + cell[2] + cell[3]) / 4 >= lvl;
        if (areas.empty()) areas = labelAreas(w, h, [&](int x, int y) { return get(x, y) >= lvl; });
        const auto at = [&](std::pair<int, int> p) { return areas[static_cast<size_t>(p.second) * static_cast<size_t>(w) + static_cast<size_t>(p.first)]; };
        return at(a) == at(b);
    };
    for (int cy = -1; cy < h; ++cy)
        for (int cx = -1; cx < w; ++cx) {
            const bool tl = get(cx, cy) >= lvl, tr = get(cx + 1, cy) >= lvl, br = get(cx + 1, cy + 1) >= lvl, bl = get(cx, cy + 1) >= lvl;
            const int idx = int(tl) | int(tr) << 1 | int(br) << 2 | int(bl) << 3;
            if (idx == 0 || idx == 15) continue;
            const EdgeId top{cx, cy, 0}, bottom{cx, cy + 1, 0}, left{cx, cy, 1}, right{cx + 1, cy, 1};
            const auto seg = [&](EdgeId a, EdgeId b) { next[a] = b; };
            switch (idx) {
            case 1: seg(left, top); break;
            case 2: seg(top, right); break;
            case 3: seg(left, right); break;
            case 4: seg(right, bottom); break;
            case 5:
                if (joined(cx, cy, {cx, cy}, {cx + 1, cy + 1})) seg(left, bottom), seg(right, top);
                else seg(left, top), seg(right, bottom);
                break;
            case 6: seg(top, bottom); break;
            case 7: seg(left, bottom); break;
            case 8: seg(bottom, left); break;
            case 9: seg(bottom, top); break;
            case 10:
                if (joined(cx, cy, {cx + 1, cy}, {cx, cy + 1})) seg(top, left), seg(bottom, right);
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

std::vector<size_t> corners(const std::vector<P>& lp, double window, bool closed, double degrees)
{
    const size_t n = lp.size();
    std::vector<size_t> out;
    if (n < 3) return out;
    const double cosThresh = std::cos(degrees * std::numbers::pi / 180);
    std::vector<double> turn(n, 1);
    for (size_t i = closed ? 0 : 1; i < (closed ? n : n - 1); ++i)
        turn[i] = dot(norm(sub(lp[i], walk(lp, i, window, false, closed))), norm(sub(walk(lp, i, window, true, closed), lp[i])));
    size_t budget = std::max<size_t>(1024, n * 64);
    for (size_t i = 0; i < n; ++i) {
        if (turn[i] >= cosThresh) continue;
        if (!budget) break;
        // Minimum local du cosinus sur ±window (à égalité : le premier)
        bool isMin = true;
        double acc = 0;
        size_t j = i;
        for (size_t s = 0; acc < window && budget && s < std::min<size_t>(n, 256); ++s) {
            if (!closed && j + 1 == n) break;
            --budget;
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
        for (size_t s = 0; isMin && acc < window && budget && s < std::min<size_t>(n, 256); ++s) {
            if (!closed && j == 0) break;
            --budget;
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

std::vector<double> chordParams(std::span<const P> pts)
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

std::pair<double, size_t> maxError(std::span<const P> pts, const Bez& b, const std::vector<double>& u)
{
    std::pair<double, size_t> best{0.0, pts.size() / 2};
    for (size_t i = 1; i + 1 < pts.size(); ++i) {
        const P d = sub(bezier(b, u[i]), pts[i]);
        if (const double e = dot(d, d); e >= best.first) best = {e, i};
    }
    return best;
}

std::vector<double> reparam(std::span<const P> pts, const std::vector<double>& u, const Bez& b)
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
    const std::vector<size_t> cs = corners(lp, window, true, kMaskTurn);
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

// Plume libre (PhotoCraft, vector/trace.rs, fit_trace). Le premier segment ajuste les deux
// poignées. Les suivants gardent la direction de sortie du précédent au raccord.
Bez thirds(P a, P b, std::optional<P> tangent)
{
    const P chord = sub(b, a), dir = norm(chord);
    const double d = len(chord) / 3;
    return {a, add(a, mul(tangent.value_or(dir), d)), sub(b, mul(dir, d)), b};
}

Bez freeHandles(std::span<const P> pts, const std::vector<double>& u, std::optional<P> tangent)
{
    const P a = pts.front(), b = pts.back();
    const double length = len(sub(b, a));
    // Des poignées plus longues que la corde créeraient des boucles parasites.
    const auto bounded = [&](P left, P right) -> Bez {
        if (len(sub(left, a)) <= length && len(sub(right, b)) <= length) return {a, left, right, b};
        return thirds(a, b, tangent);
    };
    if (pts.size() == 3 && !tangent) {
        const double t = u[1], v = 1 - t, k = 2 * t * v;
        if (k <= 1e-9) return thirds(a, b, tangent);
        const P c = mul(sub(pts[1], add(mul(a, v * v), mul(b, t * t))), 1 / k);
        return bounded(add(a, mul(sub(c, a), 2.0 / 3)), add(b, mul(sub(c, b), 2.0 / 3)));
    }
    // Moindres carrés sur les coefficients de Bernstein des deux poignées.
    double aa = 0, ab = 0, bb = 0;
    P r{}, s{};
    for (size_t i = 0; i < pts.size(); ++i) {
        const double t = u[i], v = 1 - t, x = 3 * v * v * t, y = 3 * v * t * t;
        const P residual = sub(pts[i], add(mul(a, v * v * v), mul(b, t * t * t)));
        aa += x * x;
        ab += x * y;
        bb += y * y;
        r = add(r, mul(residual, x));
        s = add(s, mul(residual, y));
    }
    const double det = aa * bb - ab * ab;
    if (!std::isfinite(det) || det <= 1e-12 * aa * bb) return thirds(a, b, tangent);
    if (!tangent) return bounded(mul(sub(mul(r, bb), mul(s, ab)), 1 / det), mul(sub(mul(s, aa), mul(r, ab)), 1 / det));
    r = sub(r, mul(a, aa));
    s = sub(s, mul(a, ab));
    const double alpha = std::max((dot(*tangent, r) * bb - ab * dot(*tangent, s)) / det, 1e-3 * length);
    return bounded(add(a, mul(*tangent, alpha)), mul(sub(s, mul(*tangent, ab * alpha)), 1 / bb));
}

std::optional<Bez> fitPiece(std::span<const P> points, std::optional<P> tangent, double tolerance, double maxTurn)
{
    if (points.size() == 2) return thirds(points.front(), points.back(), tangent);
    auto u = chordParams(points);
    Bez curve;
    for (int step = 0; ; ++step) {
        curve = freeHandles(points, u, tangent);
        if (maxError(points, curve, u).first <= tolerance * tolerance) break;
        if (step == 6) return std::nullopt;
        u = reparam(points, u, curve);
    }
    // Une cubique qui tourne trop doit être scindée même si elle reste dans la tolérance.
    double turn = 0;
    std::optional<P> prev;
    for (int i = 0; i <= 32; ++i) {
        const P d = bezierD1(curve, i / 32.0);
        if (len(d) < 1e-9) continue;
        if (prev) turn += std::abs(std::atan2(prev->first * d.second - prev->second * d.first, dot(*prev, d)));
        prev = d;
    }
    if (turn * 180 / std::numbers::pi > maxTurn) return std::nullopt;
    return curve;
}

// Les maxima et minima suffisamment marqués sur chaque axe sont des ancrages possibles.
std::vector<size_t> turningPoints(std::span<const P> pts, double tolerance)
{
    std::vector<size_t> result;
    for (int axis : {0, 1}) {
        const auto value = [&](size_t i) { return axis == 0 ? pts[i].first : pts[i].second; };
        int direction = 0;
        size_t hi = 0, lo = 0;
        for (size_t i = 1; i < pts.size(); ++i) {
            if (value(i) >= value(hi)) hi = i;
            if (value(i) <= value(lo)) lo = i;
            if (direction >= 0 && value(i) < value(hi) - tolerance) {
                if (direction > 0) result.push_back(hi);
                direction = -1;
                lo = i;
            } else if (direction <= 0 && value(i) > value(lo) + tolerance) {
                if (direction < 0) result.push_back(lo);
                direction = 1;
                hi = i;
            }
        }
    }
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

double segmentDistance(P p, P from, P to)
{
    const P delta = sub(to, from);
    const double squared = dot(delta, delta), t = squared > 1e-18 ? std::clamp(dot(sub(p, from), delta) / squared, 0.0, 1.0) : 0;
    return len(sub(p, add(from, mul(delta, t))));
}

bool straight(std::span<const P> points, P from, P to, double tolerance)
{
    return std::all_of(points.begin(), points.end(), [&](P p) { return segmentDistance(p, from, to) <= tolerance; });
}

void fitRun(std::span<const P> points, double tolerance, double window, double maxTurn, std::vector<Bez>& curves)
{
    const size_t n = points.size();
    if (n < 2) return;
    const auto turns = turningPoints(points, tolerance);
    std::vector<double> arc(n);
    for (size_t i = 1; i < n; ++i) arc[i] = arc[i - 1] + len(sub(points[i], points[i - 1]));
    std::optional<P> tangent;
    for (size_t a = 0; a + 1 < n;) {
        const auto fit = [&](size_t b) { return fitPiece(points.subspan(a, b - a + 1), tangent, tolerance, maxTurn); };
        // Chercher la plus longue portion admissible par pas doublés puis par dichotomie.
        size_t good = a + 1, bad = n;
        for (size_t step = 2; good + 1 < n; step *= 2) {
            const size_t b = std::min(a + step, n - 1), ahead = std::min(a + 2 * step, n - 1);
            if (fit(b)) good = b;
            else if (ahead > b && fit(ahead)) {
                good = ahead;
                step *= 2;
            } else {
                bad = b;
                break;
            }
        }
        while (bad < n && bad - good > 1) {
            const size_t mid = good + (bad - good) / 2;
            if (fit(mid)) good = mid;
            else bad = mid;
        }
        size_t end = good;
        if (good + 1 < n) {
            // Le premier extremum accessible, ou la moitié du chemin vers le suivant.
            int tried = 0;
            for (auto it = std::upper_bound(turns.begin(), turns.end(), a); it != turns.end(); ++it) {
                const size_t t = *it;
                if (arc[t] - arc[a] < 3 * window) continue;
                if (t <= good) {
                    if (tried++ < 4 && fit(t)) {
                        end = t;
                        break;
                    }
                } else {
                    if (arc[t] - arc[a] <= 2 * (arc[good] - arc[a])) {
                        const auto half = std::lower_bound(arc.begin(), arc.end(), (arc[a] + arc[t]) / 2);
                        const size_t mid = std::clamp(static_cast<size_t>(half - arc.begin()), a + 1, good);
                        if (fit(mid)) end = mid;
                    }
                    break;
                }
            }
        }
        const Bez curve = fit(end).value_or(thirds(points[a], points[end], tangent));
        curves.push_back(curve);
        const P incoming = sub(curve[3], curve[2]);
        tangent = norm(len(incoming) > 1e-12 ? incoming : sub(curve[3], curve[0]));
        a = end;
    }
}

// Sélection → tracé de travail (PhotoCraft fit_outline, #29302)

P whole(P p) { return {std::round(p.first), std::round(p.second)}; }

// Sommets du contour vus sur `window` px de chaque côté, sans les courbures d'une petite forme ronde : elles tournent moitié
// moins sur moitié moins de chemin, un sommet autant
std::vector<size_t> outlineCorners(const std::vector<P>& lp, double window)
{
    if (window <= kMaskWindow) return corners(lp, window, true, kMaskTurn);
    const auto turn = [&](size_t i, double w) {
        const P before = sub(lp[i], walk(lp, i, w, false)), after = sub(walk(lp, i, w, true), lp[i]);
        return std::acos(std::clamp(dot(norm(before), norm(after)), -1.0, 1.0));
    };
    std::vector<size_t> found = corners(lp, window, true, kOutlineTurn);
    std::erase_if(found, [&](size_t i) { return turn(i, window * 0.5) < 0.7 * turn(i, window); });
    return found;
}

// Le milieu du premier morceau du contour aussi haut que possible ; la boucle peut commencer au milieu de ce morceau
size_t topmost(const std::vector<P>& lp)
{
    const size_t n = lp.size();
    double top = lp[0].second;
    for (const P& p : lp) top = std::min(top, p.second);
    const auto level = [&](size_t i) { return lp[i].second <= top + 1e-6; };
    size_t start = 0, after = 0, before = 0;
    while (start < n && !level(start)) ++start;
    while (start + after < n && level(start + after)) ++after;
    if (start == 0)
        while (before < n && level(n - 1 - before)) ++before;
    return (start + n - before + (before + after) / 2) % n;
}

// Deux fois l'aire signée
double polygonArea(const std::vector<P>& lp)
{
    double sum = 0;
    for (size_t i = 0; i < lp.size(); ++i) {
        const P a = lp[i], b = lp[(i + 1) % lp.size()];
        sum += a.first * b.second - b.first * a.second;
    }
    return sum;
}

double segmentsArea(const std::vector<Bez>& segs)
{
    std::vector<P> points;
    for (const Bez& s : segs)
        for (int i = 0; i < 8; ++i) points.push_back(bezier(s, i / 8.0));
    return polygonArea(points);
}

PathPoint toPoint(P p) { return {p.first, p.second}; }

// Le contour des pixels eux-mêmes, angle par angle
Subpath pixelPolygon(std::vector<P> grid)
{
    // Plusieurs pas autour d'un même angle le répètent, aussi de la fin au début (une valeur d'exactement un demi)
    grid.erase(std::unique(grid.begin(), grid.end()), grid.end());
    while (grid.size() > 1 && grid.front() == grid.back()) grid.pop_back();
    Subpath s;
    s.closed = true;
    const size_t n = grid.size();
    for (size_t i = 0; i < n; ++i) {
        const P a = sub(grid[i], grid[(i + n - 1) % n]), b = sub(grid[(i + 1) % n], grid[i]);
        if (a.first * b.second != a.second * b.first || dot(a, b) < 0) s.knots.push_back(Knot::corner(grid[i].first, grid[i].second));
    }
    return s;
}

// Donne une même direction au raccord d'un contour lisse. Si la courbe devait y bouger de plus de `most` px, c'est un angle
// obtus : il reste, et la réponse est fausse.
bool smoothSeam(std::vector<Bez>& segs, double most)
{
    if (segs.empty()) return true;
    const P leave = sub(segs.front()[1], segs.front()[0]), arrive = sub(segs.back()[3], segs.back()[2]);
    const P along = norm(add(norm(leave), norm(arrive)));
    if (len(along) <= 0) return true;
    const auto moved = [&](P handle) { return len(sub(mul(along, len(handle)), handle)) * 4 / 9; }; // au plus 4/9 du chemin d'une poignée
    if (std::max(moved(leave), moved(arrive)) > most) return false;
    segs.front()[1] = add(segs.front()[0], mul(along, len(leave)));
    segs.back()[2] = sub(segs.back()[3], mul(along, len(arrive)));
    return true;
}

// Le sous-tracé fermé des segments. Un segment que les pixels entiers laissent sans longueur s'en va, et donne son sommet au suivant.
Subpath closedSubpath(const std::vector<Bez>& segs, const std::vector<bool>& cornerAtStart)
{
    std::vector<std::pair<const Bez*, bool>> kept;
    bool dropped = false;
    for (size_t i = 0; i < segs.size(); ++i) {
        if (segs[i][0] == segs[i][3]) dropped = dropped || cornerAtStart[i];
        else kept.emplace_back(&segs[i], std::exchange(dropped, false) || cornerAtStart[i]);
    }
    if (!kept.empty()) kept.front().second = kept.front().second || dropped;
    Subpath s;
    s.closed = true;
    for (size_t i = 0; i < kept.size(); ++i) {
        const Bez &seg = *kept[i].first, &last = *kept[(i + kept.size() - 1) % kept.size()].first;
        s.knots.push_back({toPoint(seg[0]), toPoint(last[2]), toPoint(seg[1]), !kept[i].second});
    }
    return s;
}

// Les sommets cherchés sur `window` px ; rien quand l'aire change de plus d'un quart. `grid` : l'angle de pixel de chaque pas.
std::optional<Subpath> fitOutlineWindow(const std::vector<P>& lp, const std::vector<P>& grid, double tol, double window)
{
    const size_t n = lp.size();
    const std::vector<size_t> found = outlineCorners(lp, window);
    std::vector<std::pair<size_t, P>> ends;
    for (const size_t i : found) {
        // L'angle de pixel voisin qui dépasse le plus
        const P a = walk(lp, i, window, false), b = walk(lp, i, window, true), before = grid[(i + n - 1) % n], after = grid[i];
        const auto reach = [&](P v) { return len(sub(v, a)) + len(sub(v, b)); };
        ends.emplace_back(i, reach(after) > reach(before) ? after : before);
    }
    if (ends.empty()) {
        const size_t top = topmost(lp);
        ends.emplace_back(top, whole(lp[top]));
    }
    // Autour de pixels à bord franc, la boucle passe jusqu'à un demi-pixel à côté du contour qu'ils représentent
    const auto onHalf = [](double v) { return v * 2 == std::trunc(v * 2); };
    const bool hard = std::all_of(lp.begin(), lp.end(), [&](P p) { return onHalf(p.first) && onHalf(p.second); });
    const double fitTol = std::max(tol * 0.5, hard ? 0.6 : 0.05);
    std::vector<Bez> segs;
    std::vector<bool> cornerAtStart;
    std::vector<P> pts;
    for (size_t k = 0; k < ends.size(); ++k) {
        const P a = ends[k].second, b = ends[(k + 1) % ends.size()].second;
        const size_t start = ends[k].first, steps = (ends[(k + 1) % ends.size()].first + n - start - 1) % n + 1, before = segs.size();
        pts.clear();
        for (size_t j = 0; j <= steps; ++j) pts.push_back(lp[(start + j) % n]);
        if (!found.empty() && straight(pts, a, b, std::max(tol * 0.5, 0.75))) {
            segs.push_back({a, a, b, b});
        } else {
            fitRun(pts, fitTol, kMaskWindow, kOutlineSegmentTurn, segs);
            for (size_t i = before; i < segs.size(); ++i) { // les points d'ancrage sur des pixels entiers, avec leurs poignées
                Bez& s = segs[i];
                const P from = i == before ? a : whole(s[0]), to = i + 1 == segs.size() ? b : whole(s[3]);
                s = {from, add(s[1], sub(from, s[0])), add(s[2], sub(to, s[3])), to};
            }
        }
        for (size_t i = before; i < segs.size(); ++i) cornerAtStart.push_back(i == before && !found.empty());
    }
    if (found.empty() && !cornerAtStart.empty()) cornerAtStart.front() = !smoothSeam(segs, std::max(tol * 0.5, 0.5));
    const double kept = segmentsArea(segs), area = polygonArea(grid);
    Subpath fit = closedSubpath(segs, cornerAtStart);
    if (!(std::abs(kept - area) <= std::abs(area) * 0.25) || fit.knots.size() < 2) return std::nullopt;
    return fit;
}

// Une recherche large des sommets passe les marches d'un bord franc mais manque ceux d'une partie plus étroite qu'elle : de plus
// étroites sont essayées aussi, et le moins de points d'ancrage l'emporte. Une forme trop mince garde le contour de ses pixels.
Subpath fitOutline(const std::vector<P>& lp, double tol)
{
    const size_t n = lp.size();
    std::vector<P> grid(n);
    double round = 0;
    for (size_t i = 0; i < n; ++i) {
        const P next = lp[(i + 1) % n], middle = mul(add(lp[i], next), 0.5);
        grid[i] = {std::floor(middle.first + 0.5), std::floor(middle.second + 0.5)};
        round += len(sub(next, lp[i]));
    }
    std::optional<Subpath> best;
    for (double window = std::max(std::min(2 * tol, round / 8), kMaskWindow);; window = std::max(window * 0.5, kMaskWindow)) {
        if (auto fit = fitOutlineWindow(lp, grid, tol, window); fit && (!best || fit->knots.size() < best->knots.size())) best = std::move(fit);
        if (window <= kMaskWindow) break;
    }
    Subpath pixels = pixelPolygon(std::move(grid));
    return best && best->knots.size() <= pixels.knots.size() ? std::move(*best) : pixels;
}

} // namespace

Subpath fitFreehand(const std::vector<PathPoint>& points, double tolerance, bool closed)
{
    tolerance = std::clamp(std::isfinite(tolerance) ? tolerance : 2.0, 0.1, 100.0);
    const double window = std::max(2 * tolerance, 1.5), minStep = std::min(0.25 * tolerance, 0.5);
    // Garder le point de relâchement même avec une tablette à très haute fréquence.
    constexpr size_t limit = 4096;
    const size_t stride = points.empty() ? 1 : (points.size() - 1) / limit + 1;
    std::vector<P> lp;
    lp.reserve(std::min(points.size(), limit + 1));
    for (size_t i = 0; i < points.size(); ++i) {
        const auto [x, y] = points[i];
        const bool last = i + 1 == points.size();
        if ((!last && i % stride) || !(std::abs(x) < 1e9 && std::abs(y) < 1e9)) continue;
        const P q{x, y};
        if (!lp.empty() && len(sub(q, lp.back())) < minStep) {
            if (last && lp.size() > 1) lp.back() = q;
        } else lp.push_back(q);
    }
    if (closed)
        while (lp.size() > 3 && len(sub(lp.back(), lp.front())) < minStep) lp.pop_back();
    if (lp.size() < (closed ? 3u : 2u)) return {};
    auto cuts = corners(lp, window, false, kFreehandTurn);
    cuts.push_back(lp.size() - 1);
    Subpath s;
    s.closed = closed;
    const auto pt = [](P p) { return PathPoint{p.first, p.second}; };
    const auto pair = [](PathPoint p) { return P{p.x, p.y}; };
    size_t start = 0;
    std::vector<Bez> curves;
    for (size_t end : cuts) {
        curves.clear();
        const auto run = std::span<const P>(lp).subspan(start, end - start + 1);
        if (straight(run, run.front(), run.back(), tolerance)) curves.push_back(thirds(run.front(), run.back(), std::nullopt));
        else fitRun(run, tolerance, window, std::min(75 * tolerance, 150.0), curves);
        for (size_t i = 0; i < curves.size(); ++i) {
            const Bez& curve = curves[i];
            if (s.knots.empty()) s.knots.push_back(Knot::corner(curve[0].first, curve[0].second));
            s.knots.back().out = pt(curve[1]);
            s.knots.back().smooth = i != 0;
            s.knots.push_back({pt(curve[3]), pt(curve[2]), pt(curve[3]), false});
        }
        start = end;
    }
    if (closed && s.knots.size() >= 2) {
        const auto seam = corners(lp, window, true, kFreehandTurn);
        const bool corner = !seam.empty() && (seam.front() == 0 || seam.back() == lp.size() - 1);
        auto& first = s.knots.front();
        auto& last = s.knots.back();
        const P a = pair(first.anchor), b = pair(last.anchor);
        const double third = len(sub(a, b)) / 3;
        P arrive = norm(sub(b, pair(last.in))), leave = norm(sub(pair(first.out), a));
        if (corner) arrive = leave = norm(sub(a, b));
        else {
            if (len(arrive) == 0) arrive = norm(sub(b, lp[lp.size() - 2]));
            if (len(leave) == 0) leave = norm(sub(lp[1], a));
        }
        last.out = pt(add(b, mul(arrive, third)));
        first.in = pt(sub(a, mul(leave, third)));
        first.smooth = last.smooth = !corner;
    }
    return s;
}

template <class F> static Path traceLoops(const Mask& selection, F fit)
{
    Path p;
    if (selection.empty()) return p;
    const int w = selection.width(), h = selection.height();
    const auto loops = contours(selection, w, h);
    for (size_t i = 0; i < loops.size(); ++i) {
        Subpath s = fit(loops[i]);
        s.op = i == 0 ? PathOp::Combine : PathOp::Exclude;
        if (!s.knots.empty()) p.subpaths.push_back(std::move(s));
    }
    return p;
}

Path traceSelection(const Mask& selection, double tolerance)
{
    return traceLoops(selection, [&](const std::vector<P>& lp) { return fitClosed(lp, std::max(tolerance * 0.5, 0.05), kMaskWindow); });
}

// Un seul rectangle, tout à fait sélectionné ; ses rangées et ses colonnes du bord peuvent l'être en partie (bords lissés)
static bool isOneRectangle(const Mask& selection)
{
    const Rect b = selection.bounds();
    if (b.empty()) return false;
    const size_t w = static_cast<size_t>(b.w), h = static_cast<size_t>(b.h);
    std::vector<uint8_t> px(w * h), columns(w), rows(h);
    for (size_t y = 0; y < h; ++y) {
        uint8_t* row = &px[y * w];
        selection.readRow(b.y + static_cast<int>(y), b.x, b.w, row);
        for (size_t x = 0; x < w; ++x) rows[y] = std::max(rows[y], row[x]), columns[x] = std::max(columns[x], row[x]);
    }
    const auto span = [](const std::vector<uint8_t>& p) {
        const auto full = [](uint8_t v) { return v == 255; };
        return std::ranges::any_of(p, full) && (p.size() < 3 || std::all_of(p.begin() + 1, p.end() - 1, full));
    };
    if (!span(columns) || !span(rows)) return false;
    for (size_t i = 0; i < px.size(); ++i)
        if (std::abs(px[i] - rows[i / w] * columns[i % w] / 255.0) > 2) return false;
    return true;
}

Path traceOutline(const Mask& selection, double tolerance)
{
    tolerance = std::isfinite(tolerance) ? std::clamp(tolerance, 0.1, 100.0) : 2.0;
    Path p = traceLoops(selection, [&](const std::vector<P>& lp) { return fitOutline(lp, tolerance); });
    if (!p.empty() && !isOneRectangle(selection)) p.subpaths.front().op = PathOp::Exclude;
    return p;
}

} // namespace img

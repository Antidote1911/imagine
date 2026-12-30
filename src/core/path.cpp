#include "path.h"
#include "pathoutline.h"

#include "parallel.h"
#include "selectioncoverage.h"
#include "selectmodify.h"
#include "translate.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace img {

namespace {

// Sous-lignes d'échantillonnage par rangée de pixels ; la couverture le long d'une sous-ligne est exacte
constexpr int kSubRows = 16;

struct PathEdge {
    double x0, y0, x1, y1; // y0 < y1
    int dir;               // +1 vers le bas, -1 vers le haut
    int comp;              // composante (sous-tracé)
};

void flattenCubic(std::vector<PathPoint>& out, PathPoint p0, PathPoint c1, PathPoint c2, PathPoint p1, double tol)
{
    // Nombre de pas d'après la distance des tangentes à la corde (borne de Wang)
    const double ddx = std::max(std::abs(p0.x - 2 * c1.x + c2.x), std::abs(c1.x - 2 * c2.x + p1.x));
    const double ddy = std::max(std::abs(p0.y - 2 * c1.y + c2.y), std::abs(c1.y - 2 * c2.y + p1.y));
    const double dd = std::hypot(ddx, ddy);
    int n = dd <= 0 ? 1 : static_cast<int>(std::ceil(std::sqrt(3 * dd / (4 * std::max(tol, 1e-4)))));
    n = std::clamp(n, 1, 4096);
    for (int i = 1; i <= n; ++i) {
        const double t = static_cast<double>(i) / n, u = 1 - t;
        const double a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t;
        out.push_back({a * p0.x + b * c1.x + c * c2.x + d * p1.x, a * p0.y + b * c1.y + c * c2.y + d * p1.y});
    }
}

// Dans un masque 8 bits, 17 colonnes et 15 rangées donnent 255 points
// par pixel. La série 35 mesure le décalage sur des obliques très longues.
constexpr int maskCols = 17, maskRows = 15;
constexpr double maskOffset = 1.0 / 32;

void flattenMaskCubic(std::vector<PathPoint>& out, PathPoint a, PathPoint b, PathPoint c, PathPoint d, int depth)
{
    // Évaluer la courbure sur la grille, tout en gardant les coordonnées
    // d'origine pour subdiviser la courbe et couper les lignes de balayage.
    const auto grid = [](PathPoint p) {
        return PathPoint{std::floor(p.x * maskCols + maskOffset), std::floor(p.y * maskRows + maskOffset)};
    };
    const PathPoint p = grid(a), q = grid(d);
    const double dx = q.x - p.x, dy = q.y - p.y;
    const double limit = std::max(std::abs(dx), std::abs(dy)) + 0.5 * std::min(std::abs(dx), std::abs(dy));
    const auto close = [&](PathPoint control) {
        const auto v = grid(control);
        if (limit == 0) return v == p;
        return std::abs((v.x - p.x) * dy - (v.y - p.y) * dx) <= limit;
    };
    if (depth == 0 || !std::isfinite(limit) || (close(b) && close(c))) {
        out.push_back(d);
        return;
    }
    const auto mid = [](PathPoint u, PathPoint v) { return PathPoint{(u.x + v.x) * 0.5, (u.y + v.y) * 0.5}; };
    const auto ab = mid(a, b), bc = mid(b, c), cd = mid(c, d);
    const auto left = mid(ab, bc), right = mid(bc, cd), split = mid(left, right);
    flattenMaskCubic(out, a, ab, left, split, depth - 1);
    flattenMaskCubic(out, split, right, cd, d, depth - 1);
}

} // namespace

bool Path::empty() const
{
    return std::all_of(subpaths.begin(), subpaths.end(), [](const Subpath& s) { return s.knots.empty(); });
}

std::vector<std::pair<size_t, size_t>> Path::components() const
{
    std::vector<std::pair<size_t, size_t>> out;
    for (size_t i = 0; i < subpaths.size(); ++i) {
        if (i > 0 && subpaths[i].op == PathOp::Join) out.back().second = i + 1;
        else out.emplace_back(i, i + 1);
    }
    return out;
}

std::pair<size_t, size_t> Path::componentOf(size_t sub) const
{
    size_t first = sub, last = sub + 1;
    while (first > 0 && first < subpaths.size() && subpaths[first].op == PathOp::Join) --first;
    while (last < subpaths.size() && subpaths[last].op == PathOp::Join) ++last;
    return {first, last};
}

std::optional<std::pair<size_t, size_t>> componentInside(const Path& path, PathPoint p, bool openToo)
{
    const auto parts = path.components();
    for (auto part = parts.rbegin(); part != parts.rend(); ++part) {
        int crossings = 0, winding = 0;
        for (size_t si = part->first; si < part->second; ++si) {
            const Subpath& s = path.subpaths[si];
            if (!s.closed && !openToo) continue;
            const std::vector<PathPoint> pts = flatten(s, 0.25);
            for (size_t i = 0; i < pts.size(); ++i) {
                const PathPoint a = pts[i], b = pts[(i + 1) % pts.size()];
                if ((a.y > p.y) == (b.y > p.y) || p.x >= (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) continue;
                ++crossings;
                winding += b.y > a.y ? 1 : -1;
            }
        }
        if (path.rule == FillRule::NonZero ? winding != 0 : crossings % 2 == 1) return *part;
    }
    return std::nullopt;
}

std::optional<std::array<double, 4>> Path::controlBounds() const
{
    std::optional<std::array<double, 4>> b;
    for (const Subpath& s : subpaths)
        for (const Knot& k : s.knots)
            for (const PathPoint& p : {k.anchor, k.in, k.out}) {
                if (!b) b = std::array<double, 4>{p.x, p.y, p.x, p.y};
                else *b = {std::min((*b)[0], p.x), std::min((*b)[1], p.y), std::max((*b)[2], p.x), std::max((*b)[3], p.y)};
            }
    return b;
}

std::optional<std::array<double, 4>> Path::curveBounds() const
{
    std::optional<std::array<double, 4>> b;
    const auto add = [&](double x, double y) {
        if (!b) b = std::array<double, 4>{x, y, x, y};
        else *b = {std::min((*b)[0], x), std::min((*b)[1], y), std::max((*b)[2], x), std::max((*b)[3], y)};
    };
    for (const Subpath& s : subpaths) {
        const size_t n = s.knots.size();
        for (const Knot& k : s.knots) add(k.anchor.x, k.anchor.y);
        for (size_t i = 0; n > 1 && i < (s.closed ? n : n - 1); ++i) { // un seul point : son ancre
            const Knot &from = s.knots[i], &to = s.knots[(i + 1) % n];
            // Là où la dérivée s'annule sur chaque axe : a t² + b t + c, à un facteur 3 près
            for (const auto axis : {&PathPoint::x, &PathPoint::y}) {
                const double p0 = from.anchor.*axis, p1 = from.out.*axis, p2 = to.in.*axis, p3 = to.anchor.*axis;
                const double qa = p3 - 3 * p2 + 3 * p1 - p0, qb = 2 * (p2 - 2 * p1 + p0), qc = p1 - p0;
                const auto at = [&](double t) {
                    if (!(t > 0 && t < 1)) return;
                    const PathPoint q = segmentPoint(s, i, t);
                    add(q.x, q.y);
                };
                if (std::abs(qa) < 1e-12) {
                    if (qb != 0) at(-qc / qb);
                } else if (const double d = qb * qb - 4 * qa * qc; d >= 0) {
                    at((-qb + std::sqrt(d)) / (2 * qa));
                    at((-qb - std::sqrt(d)) / (2 * qa));
                }
            }
        }
    }
    return b;
}

namespace {

// Edge : le centre des pixels aussi, comme Créer une sélection de Photoshop sans lissage. Un centre posé sur un bord n'est pris
// que par celui de droite et celui du bas, et les courbes sont suivies au plus près (PhotoCraft #29291)
enum class Sampling { Center, Edge, Smooth, Mask8 };

std::vector<PathPoint> flattenPath(const Subpath& s, double tol, Sampling mode)
{
    std::vector<PathPoint> out;
    const size_t n = s.knots.size();
    if (n == 0) return out;
    out.push_back(s.knots[0].anchor);
    const size_t segments = s.closed ? n : n - 1;
    for (size_t i = 0; i < segments; ++i) {
        const Knot& a = s.knots[i];
        const Knot& b = s.knots[(i + 1) % n];
        if (a.out == a.anchor && b.in == b.anchor) out.push_back(b.anchor); // segment droit
        else if (mode == Sampling::Mask8) {
            // Même plafond de 4 096 segments par courbe que flattenCubic.
            if (std::isfinite(a.out.x + a.out.y + b.in.x + b.in.y))
                flattenMaskCubic(out, a.anchor, a.out, b.in, b.anchor, 12);
            else out.push_back(b.anchor);
        } else flattenCubic(out, a.anchor, a.out, b.in, b.anchor, tol);
    }
    return out;
}

void appendEdges(std::vector<PathEdge>& edges, const std::vector<PathPoint>& pts, int comp, Rect r)
{
    for (size_t i = 0; i < pts.size(); ++i) {
        const PathPoint a = pts[i], b = pts[(i + 1) % pts.size()]; // fermé implicitement
        if (a.y == b.y || !std::isfinite(a.x + a.y + b.x + b.y)) continue;
        if (std::max(a.y, b.y) <= r.y || std::min(a.y, b.y) >= r.bottom()) continue;
        edges.push_back(a.y < b.y ? PathEdge{a.x, a.y, b.x, b.y, 1, comp} : PathEdge{b.x, b.y, a.x, a.y, -1, comp});
    }
}

// Pour le contour, les polygones partagent un même nombre d'enroulements.
// Pour le remplissage, chaque sous-tracé a le sien ; pathInterior les réunit par composant.
std::vector<float> rasterizeEdges(std::vector<PathEdge>& edges, const Path* path, Rect r, Sampling mode)
{
    std::vector<float> out(static_cast<size_t>(r.w) * static_cast<size_t>(r.h), 0.0f);
    const size_t comps = path ? path->subpaths.size() : 1;
    if (edges.empty()) return out;
    std::sort(edges.begin(), edges.end(), [](const PathEdge& a, const PathEdge& b) { return a.y0 < b.y0; });
    const int subRows = mode == Sampling::Mask8 ? maskRows : mode == Sampling::Smooth ? kSubRows : 1;
    const double start = mode == Sampling::Mask8 ? 0.5 - maskOffset : 0.5;
    const bool edge = mode == Sampling::Edge;
    const auto fillRow = [&](size_t row) {
        const int py = r.y + static_cast<int>(row);
        float* line = out.data() + row * static_cast<size_t>(r.w);
        std::vector<std::pair<double, const PathEdge*>> xs;
        std::vector<int> wind(comps);
        const double inv = 1.0 / subRows;
        for (int sr = 0; sr < subRows; ++sr) {
            const double sy = py + (sr + start) * inv;
            xs.clear();
            for (const PathEdge& e : edges) {
                if (edge ? e.y0 >= sy : e.y0 > sy) break;
                if (edge ? sy > e.y1 : sy >= e.y1) continue;
                double x = edge && e.y1 - sy < sy - e.y0 ? e.x1 + (e.x1 - e.x0) * (sy - e.y1) / (e.y1 - e.y0) // depuis le bout le plus proche
                                                         : e.x0 + (sy - e.y0) * (e.x1 - e.x0) / (e.y1 - e.y0);
                if (mode == Sampling::Mask8) x = std::floor(x * maskCols + 0.5) / maskCols;
                xs.emplace_back(x, &e);
            }
            if (xs.empty()) continue;
            std::sort(xs.begin(), xs.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            std::fill(wind.begin(), wind.end(), 0);
            for (size_t i = 0; i + 1 < xs.size(); ++i) {
                wind[static_cast<size_t>(xs[i].second->comp)] += xs[i].second->dir;
                if (path ? !pathInterior(*path, wind) : !wind[0]) continue;
                double a = xs[i].first - r.x, b = xs[i + 1].first - r.x;
                if (edge) {
                    const auto first = [&](double v) { return static_cast<int>(std::clamp(std::floor(v - 0.5) + 1, 0.0, double(r.w))); };
                    std::fill(line + first(a), line + std::max(first(a), first(b)), 1.0f);
                    continue;
                }
                if (mode == Sampling::Center) {
                    // Pixels dont le centre est dans l'intervalle
                    const int i0 = std::max(0, static_cast<int>(std::ceil(a - 0.5))), i1 = std::min(r.w, static_cast<int>(std::ceil(b - 0.5)));
                    for (int x = i0; x < i1; ++x) line[x] = 1;
                    continue;
                }
                a = std::clamp(a, 0.0, static_cast<double>(r.w));
                b = std::clamp(b, 0.0, static_cast<double>(r.w));
                if (b <= a) continue;
                const int ia = static_cast<int>(std::floor(a)), ib = static_cast<int>(std::floor(b));
                const float w = static_cast<float>(inv);
                if (ia == ib) {
                    if (ia < r.w) line[ia] += static_cast<float>((b - a) * inv);
                    continue;
                }
                line[ia] += static_cast<float>((ia + 1 - a) * inv);
                for (int x = ia + 1; x < ib; ++x) line[x] += w;
                if (ib < r.w) line[ib] += static_cast<float>((b - ib) * inv);
            }
        }
        for (int x = 0; x < r.w; ++x) line[x] = std::min(line[x], 1.0f);
    };
    // Une tuile ne vaut pas le lancement des fils, surtout quand d'autres tuiles en occupent déjà
    if (out.size() <= size_t{1} << 18) {
        for (size_t row = 0; row < static_cast<size_t>(r.h); ++row) fillRow(row);
        cancellationPoint();
    } else {
        parallelFor(static_cast<size_t>(r.h), fillRow);
    }
    return out;
}

std::vector<float> rasterizePath(const Path& p, Rect r, Sampling mode)
{
    if (r.empty()) return {};
    std::vector<PathEdge> edges;
    for (size_t i = 0; i < p.subpaths.size(); ++i)
        appendEdges(edges, flattenPath(p.subpaths[i], mode == Sampling::Edge ? 1e-4 : 0.05, mode), static_cast<int>(i), r);
    return rasterizeEdges(edges, &p, r, mode);
}

} // namespace

std::vector<PathPoint> flattenMask8(const Subpath& sub)
{
    return flattenPath(sub, 0.05, Sampling::Mask8);
}

std::vector<float> strokePolygons(const std::vector<std::vector<PathPoint>>& polys, Rect r, bool eightBit)
{
    if (r.empty()) return {};
    std::vector<PathEdge> edges;
    for (const auto& poly : polys) appendEdges(edges, poly, 0, r);
    return rasterizeEdges(edges, nullptr, r, eightBit ? Sampling::Mask8 : Sampling::Smooth);
}

std::vector<PathPoint> flatten(const Subpath& s, double tol)
{
    return flattenPath(s, tol, Sampling::Smooth);
}

std::vector<float> pathCoverage(const Path& p, Rect r, bool antialias)
{
    return rasterizePath(p, r, antialias ? Sampling::Smooth : Sampling::Center);
}

std::vector<float> maskPathCoverage8(const Path& p, Rect r)
{
    return rasterizePath(p, r, Sampling::Mask8);
}

PathPoint segmentPoint(const Subpath& s, size_t seg, double t)
{
    const size_t n = s.knots.size();
    const Knot& a = s.knots[seg % n];
    const Knot& b = s.knots[(seg + 1) % n];
    const double u = 1 - t, k0 = u * u * u, k1 = 3 * u * u * t, k2 = 3 * u * t * t, k3 = t * t * t;
    return {k0 * a.anchor.x + k1 * a.out.x + k2 * b.in.x + k3 * b.anchor.x, k0 * a.anchor.y + k1 * a.out.y + k2 * b.in.y + k3 * b.anchor.y};
}

bool dragSegment(Subpath& s, size_t seg, double t, double dx, double dy, bool constrained)
{
    const size_t n = s.knots.size();
    if (n < 2 || seg >= n || (!s.closed && seg + 1 >= n)) return false;
    Knot a = s.knots[seg], b = s.knots[(seg + 1) % n];
    const auto dist = [](PathPoint p, PathPoint q) { return std::hypot(p.x - q.x, p.y - q.y); };
    if (dist(a.out, a.anchor) <= 1e-9 && dist(b.in, b.anchor) <= 1e-9) {
        for (Knot* k : {&a, &b})
            for (PathPoint* p : {&k->anchor, &k->in, &k->out}) *p = {p->x + dx, p->y + dy};
    } else if (constrained) {
        const auto unit = [&](PathPoint h, PathPoint o) {
            const double l = dist(h, o);
            return l < 1e-9 ? PathPoint{0, 0} : PathPoint{(h.x - o.x) / l, (h.y - o.y) / l};
        };
        const auto cross = [](PathPoint p, PathPoint q) { return p.x * q.y - p.y * q.x; };
        const PathPoint va = unit(a.out, a.anchor), vb = unit(b.in, b.anchor);
        const double det = cross(va, vb);
        if (std::abs(det) < 0.35) {
            // Presque parallèles, ou l'une rentrée : la longueur qu'aurait la tangente si son bout suivait la souris
            const auto along = [&](PathPoint& h, PathPoint o, PathPoint v) {
                const double x = h.x - o.x + dx, y = h.y - o.y + dy, l = std::copysign(std::hypot(x, y), x * v.x + y * v.y);
                h = {o.x + v.x * l, o.y + v.y * l};
            };
            along(a.out, a.anchor, va);
            along(b.in, b.anchor, vb);
        } else {
            const PathPoint d{dx * 8 / 3, dy * 8 / 3}; // le milieu de la courbe suit
            const double da = cross(d, vb) / det, db = cross(va, d) / det;
            a.out = {a.out.x + va.x * da, a.out.y + va.y * da};
            b.in = {b.in.x + vb.x * db, b.in.y + vb.y * db};
        }
    } else {
        t = std::isfinite(t) ? std::clamp(t, 0.05, 0.95) : 0.5; // près d'un ancrage, la course serait sans borne
        const double u = 1 - t, k = 1 / (3 * t * u * (u * u + t * t));
        a.out = {a.out.x + dx * u * k, a.out.y + dy * u * k};
        b.in = {b.in.x + dx * t * k, b.in.y + dy * t * k};
        // Un point lisse garde ses tangentes alignées ; l'autre garde sa longueur
        const auto align = [&](PathPoint o, PathPoint moved, PathPoint& other) {
            const double l = dist(other, o), m = dist(moved, o);
            if (l > 1e-9 && m > 1e-9) other = {o.x - (moved.x - o.x) / m * l, o.y - (moved.y - o.y) / m * l};
        };
        if (a.smooth) align(a.anchor, a.out, a.in);
        if (b.smooth) align(b.anchor, b.in, b.out);
    }
    for (const Knot& k : {a, b})
        for (const PathPoint& p : {k.anchor, k.in, k.out})
            if (!std::isfinite(p.x) || !std::isfinite(p.y)) return false;
    s.knots[seg] = a;
    s.knots[(seg + 1) % n] = b;
    return true;
}

PathPoint lockHandle(PathPoint anchor, PathPoint p)
{
    const double dx = p.x - anchor.x, dy = p.y - anchor.y, ax = std::abs(dx), ay = std::abs(dy), band = std::numbers::sqrt2 - 1;
    if (ay <= ax * band) return {p.x, anchor.y};
    if (ax <= ay * band) return {anchor.x, p.y};
    return {p.x, anchor.y + std::copysign(ax, dy)};
}

// Le x du pointeur reste, sur l'horizontale ou la diagonale, la plus proche des deux ; près de la verticale, rien n'est retenu
// (PhotoCraft #12739, handle_step_keep_x)
PathPoint lockPulledHandle(PathPoint anchor, PathPoint p)
{
    const double dx = p.x - anchor.x, dy = p.y - anchor.y, ax = std::abs(dx), ay = std::abs(dy);
    if (2 * ay <= ax) return {p.x, anchor.y};
    if (2 * ax <= ay) return p;
    return {p.x, anchor.y + std::copysign(ax, dy)};
}

std::optional<std::pair<size_t, double>> hitSegment(const Subpath& s, PathPoint p, double tol)
{
    const size_t n = s.knots.size();
    if (n < 2) return std::nullopt;
    const size_t segments = s.closed ? n : n - 1;
    std::optional<std::pair<size_t, double>> best;
    double bestD = tol;
    for (size_t seg = 0; seg < segments; ++seg) {
        // Échantillons serrés, puis le meilleur affiné par dichotomie
        constexpr int kSteps = 64;
        double bt = 0, bd = 1e300;
        for (int i = 0; i <= kSteps; ++i) {
            const double t = static_cast<double>(i) / kSteps;
            const PathPoint q = segmentPoint(s, seg, t);
            if (const double d = std::hypot(q.x - p.x, q.y - p.y); d < bd) bd = d, bt = t;
        }
        double lo = std::max(0.0, bt - 1.0 / kSteps), hi = std::min(1.0, bt + 1.0 / kSteps);
        for (int k = 0; k < 30; ++k) {
            const double m1 = lo + (hi - lo) / 3, m2 = hi - (hi - lo) / 3;
            const PathPoint q1 = segmentPoint(s, seg, m1), q2 = segmentPoint(s, seg, m2);
            if (std::hypot(q1.x - p.x, q1.y - p.y) < std::hypot(q2.x - p.x, q2.y - p.y)) hi = m2;
            else lo = m1;
        }
        bt = (lo + hi) / 2;
        const PathPoint q = segmentPoint(s, seg, bt);
        if (const double d = std::hypot(q.x - p.x, q.y - p.y); d <= bestD) {
            bestD = d;
            best = std::pair{seg, bt};
        }
    }
    return best;
}

std::optional<std::pair<size_t, double>> splitBesideAnchor(const Subpath& s, size_t k, PathPoint p, double gap)
{
    constexpr int kSamples = 64, kRefine = 40;
    const size_t n = s.knots.size();
    if (k >= n) return std::nullopt;
    const PathPoint anchor = s.knots[k].anchor;
    const auto dist = [](PathPoint a, PathPoint b) { return std::hypot(a.x - b.x, a.y - b.y); };
    struct Beside { double near; size_t from; double t; };
    const auto beside = [&](size_t from, bool arriving) -> std::optional<Beside> {
        if (from + 1 >= n && !s.closed) return std::nullopt;
        const auto off = [&](double t) { return dist(segmentPoint(s, from, t), p); };
        // Le point du segment le plus proche de p
        double best = 0, least = std::numeric_limits<double>::infinity();
        for (int i = 0; i <= kSamples; ++i)
            if (const double d = off(double(i) / kSamples); d < least) least = d, best = double(i) / kSamples;
        double lo = std::max(best - 1.0 / kSamples, 0.0), hi = std::min(best + 1.0 / kSamples, 1.0);
        for (int i = 0; i < kRefine; ++i) {
            const double a = lo + (hi - lo) / 3, b = hi - (hi - lo) / 3;
            if (off(a) <= off(b)) hi = b;
            else lo = a;
        }
        if (off((lo + hi) / 2) < off(best)) best = (lo + hi) / 2;
        const double near = off(best);
        if (!std::isfinite(near)) return std::nullopt; // une coordonnée qui n'est pas un nombre
        // u : le paramètre compté depuis l'ancrage
        const auto tAt = [arriving](double u) { return arriving ? 1 - u : u; };
        const auto clear = [&](double u) { return dist(segmentPoint(s, from, tAt(u)), anchor) >= gap; };
        double u = tAt(best);
        if (!clear(u)) { // s'en éloigner jusqu'au premier point à gap de lui
            int first = 1;
            while (first <= kSamples && !clear(double(first) / kSamples)) ++first;
            if (first > kSamples) return std::nullopt;
            double inside = double(first - 1) / kSamples, outside = double(first) / kSamples;
            for (int i = 0; i < kRefine; ++i) {
                const double mid = (inside + outside) / 2;
                (clear(mid) ? outside : inside) = mid;
            }
            u = outside;
        }
        const double t = tAt(u);
        return t > 0 && t < 1 ? std::optional(Beside{near, from, t}) : std::nullopt;
    };
    const auto arriving = k > 0 ? beside(k - 1, true) : s.closed ? beside(n - 1, true) : std::nullopt;
    const auto leaving = beside(k, false);
    if (!arriving && !leaving) return std::nullopt;
    // Aussi proches à l'arrondi près : le segment qui arrive
    const Beside& b = arriving && !(leaving && leaving->near + gap * 1e-3 < arriving->near) ? *arriving : *leaving;
    return std::pair{b.from, b.t};
}

size_t insertKnot(Subpath& s, size_t seg, double t)
{
    const size_t n = s.knots.size();
    Knot& a = s.knots[seg % n];
    Knot& b = s.knots[(seg + 1) % n];
    const auto lerp = [](PathPoint p, PathPoint q, double u) { return PathPoint{p.x + (q.x - p.x) * u, p.y + (q.y - p.y) * u}; };
    const PathPoint p01 = lerp(a.anchor, a.out, t), p12 = lerp(a.out, b.in, t), p23 = lerp(b.in, b.anchor, t);
    const PathPoint p012 = lerp(p01, p12, t), p123 = lerp(p12, p23, t), mid = lerp(p012, p123, t);
    // Un segment droit se coupe de même : point lisse avec ses tangentes, celles des voisins restent rentrées (PhotoCraft #12706)
    const Knot k{mid, p012, p123, true};
    a.out = p01;
    b.in = p23;
    const size_t at = seg + 1;
    s.knots.insert(s.knots.begin() + static_cast<std::ptrdiff_t>(at), k);
    return at;
}

namespace {
// Jusqu'à ce sin² de leur angle (environ 20°, ou 20° de l'opposé), deux tangentes comptent comme parallèles (PhotoCraft #33144)
constexpr double kParallelSin2 = 0.12;

// Ajuste le segment de a à b, qui remplace les deux qui se rejoignaient au point retiré d, pour garder à peu près leur forme
// (PhotoCraft #33144) : la tangente qui part de a et celle qui arrive à b changent de longueur dans leur propre direction, ou
// se retournent. De directions différentes, elles prennent les longueurs qui font passer le milieu du segment par d ;
// (presque) parallèles, celle de la tangente déplacée de l'écart entre l'ancien milieu et d. Une tangente rentrée le reste ;
// rien ne change si l'une sortait des ±1 000 000 px
void fitJoin(Knot& a, PathPoint d, Knot& b)
{
    const auto dot = [](PathPoint p, PathPoint q) { return p.x * q.x + p.y * q.y; };
    const auto cross = [](PathPoint p, PathPoint q) { return p.x * q.y - p.y * q.x; };
    const auto arm = [](PathPoint h, PathPoint k) {
        const PathPoint v{h.x - k.x, h.y - k.y};
        return std::hypot(v.x, v.y) < 1e-9 ? PathPoint{0, 0} : v;
    };
    const PathPoint u = arm(a.out, a.anchor), v = arm(b.in, b.anchor);
    const auto middle = [](double p, double q, double r, double s) { return (p + 3 * q + 3 * r + s) / 8; };
    const PathPoint gap{d.x - middle(a.anchor.x, a.out.x, b.in.x, b.anchor.x), d.y - middle(a.anchor.y, a.out.y, b.in.y, b.anchor.y)};
    const double det = cross(u, v);
    double gu = 0, gv = 0; // ce que chaque tangente gagne, en fois sa longueur
    if (det * det > kParallelSin2 * dot(u, u) * dot(v, v)) {
        gu = cross(gap, v) / (0.375 * det); // 3/8 : le poids de chaque tangente au milieu
        gv = cross(u, gap) / (0.375 * det);
    } else {
        const auto grow = [&](PathPoint h) {
            const PathPoint moved{h.x + gap.x, h.y + gap.y};
            const double len = std::hypot(h.x, h.y), scale = len > 0 ? std::hypot(moved.x, moved.y) / len : 1;
            return (dot(moved, h) < 0 ? -scale : scale) - 1;
        };
        gu = grow(u);
        gv = grow(v);
    }
    const auto fitted = [](PathPoint k, PathPoint h, double g) {
        const PathPoint by{(1 + g) * h.x, (1 + g) * h.y};
        return std::hypot(by.x, by.y) < 1e-9 ? k : PathPoint{k.x + by.x, k.y + by.y};
    };
    const PathPoint out = fitted(a.anchor, u, gu), in = fitted(b.anchor, v, gv);
    for (const double c : {out.x, out.y, in.x, in.y})
        if (!(std::abs(c) <= 1e6)) return;
    a.out = out;
    b.in = in;
}
} // namespace

void deleteKnot(Subpath& s, size_t i)
{
    const size_t n = s.knots.size();
    if (i >= n) return;
    // Au bout d'un tracé ouvert il n'y a qu'un voisin, et d'un tracé fermé de deux points le même des deux côtés
    if (n > 2 && (s.closed || (i > 0 && i + 1 < n))) fitJoin(s.knots[(i + n - 1) % n], s.knots[i].anchor, s.knots[(i + 1) % n]);
    s.knots.erase(s.knots.begin() + static_cast<std::ptrdiff_t>(i));
    if (s.knots.size() < 2) s.closed = false;
}

std::vector<int> deleteKnotsAndSegments(Path& p, const std::set<std::pair<int, int>>& knots)
{
    std::vector<char> touched(p.subpaths.size());
    // Du dernier au premier : seuls les points qui restent à retirer dans un sous-tracé qui vient de s'ouvrir changent de rang
    int opened = -1;
    size_t shift = 0;
    for (auto it = knots.rbegin(); it != knots.rend(); ++it) {
        const auto [si, ki] = *it;
        if (si < 0 || ki < 0 || static_cast<size_t>(si) >= p.subpaths.size()) continue;
        Subpath& s = p.subpaths[static_cast<size_t>(si)];
        const size_t k = static_cast<size_t>(ki) + (opened == si ? shift : 0);
        if (k >= s.knots.size()) continue;
        const auto at = s.knots.begin() + static_cast<std::ptrdiff_t>(k);
        touched[static_cast<size_t>(si)] = 1;
        if (s.closed) {
            opened = si;
            shift = s.knots.size() - 1 - k;
            std::rotate(s.knots.begin(), at, s.knots.end());
            s.knots.erase(s.knots.begin());
            s.closed = false;
        } else if (k == 0 || k + 1 == s.knots.size()) {
            s.knots.erase(at);
        } else {
            Subpath rest;
            rest.op = p.appliedOp(static_cast<size_t>(si));
            rest.knots.assign(at + 1, s.knots.end());
            s.knots.erase(at, s.knots.end());
            p.subpaths.insert(p.subpaths.begin() + si + 1, std::move(rest));
            touched.insert(touched.begin() + si + 1, 1);
        }
    }
    std::vector<int> left;
    int kept = 0;
    for (size_t i = 0; i < p.subpaths.size(); ++i) {
        if (p.subpaths[i].knots.empty()) continue;
        if (touched[i]) left.push_back(kept);
        ++kept;
    }
    dropEmptySubpaths(p);
    return left;
}

namespace {
// Le cadre des points (ancrages et tangentes) ; rien sans point ou avec une coordonnée infinie
std::optional<std::array<double, 4>> knotsBox(std::vector<Knot>::const_iterator from, std::vector<Knot>::const_iterator to)
{
    std::optional<std::array<double, 4>> b;
    for (auto it = from; it != to; ++it)
        for (const PathPoint& q : {it->anchor, it->in, it->out}) {
            if (!std::isfinite(q.x) || !std::isfinite(q.y)) return std::nullopt;
            if (!b) b = std::array<double, 4>{q.x, q.y, q.x, q.y};
            else *b = {std::min((*b)[0], q.x), std::min((*b)[1], q.y), std::max((*b)[2], q.x), std::max((*b)[3], q.y)};
        }
    return b;
}
} // namespace

bool deleteSegment(Path& p, size_t sub, size_t k, std::string* why)
{
    const auto fail = [why](const char* text) {
        if (why) *why = translate("core", text);
        return false;
    };
    if (sub >= p.subpaths.size()) return fail("Aucun segment à cet endroit.");
    Subpath& sp = p.subpaths[sub];
    const size_t n = sp.knots.size();
    size_t end = 0;
    if (k < n && k + 1 < n) end = k + 1;
    else if (k < n && sp.closed && n > 1) end = 0;
    else return fail("Aucun segment à cet endroit.");
    if (sp.closed) {
        // end vaut k + 1, ou 0 quand c'est le segment de fermeture qui s'en va
        std::rotate(sp.knots.begin(), sp.knots.begin() + static_cast<std::ptrdiff_t>(end), sp.knots.end());
        sp.closed = false;
        return true;
    }
    const auto cut = [&] {
        Subpath rest;
        rest.op = p.appliedOp(sub);
        rest.knots.assign(sp.knots.begin() + static_cast<std::ptrdiff_t>(end), sp.knots.end());
        sp.knots.erase(sp.knots.begin() + static_cast<std::ptrdiff_t>(end), sp.knots.end());
        p.subpaths.insert(p.subpaths.begin() + static_cast<std::ptrdiff_t>(sub) + 1, std::move(rest));
        return true;
    };
    if (sub > 0 && sp.op == PathOp::Join) return cut(); // les deux moitiés restent dans le composant
    if (p.appliedOp(sub) != PathOp::Combine || (sub + 1 < p.subpaths.size() && p.subpaths[sub + 1].op == PathOp::Join))
        return fail("Supprimer ce segment couperait un composant qui soustrait, coupe ou exclut d'autres sous-tracés ; ce n'est pas encore possible.");
    const auto a = knotsBox(sp.knots.begin(), sp.knots.begin() + static_cast<std::ptrdiff_t>(end));
    const auto b = knotsBox(sp.knots.begin() + static_cast<std::ptrdiff_t>(end), sp.knots.end());
    if (!a || !b) return fail("Supprimer ce segment couperait le sous-tracé là où il n'a pas de point à garder.");
    const bool apart = (*a)[2] < (*b)[0] || (*b)[2] < (*a)[0] || (*a)[3] < (*b)[1] || (*b)[3] < (*a)[1];
    if (!apart)
        return fail("Supprimer ce segment couperait le sous-tracé en deux moitiés qui se chevauchent et changerait le remplissage ; ce n'est pas encore possible.");
    return cut();
}

void eraseSubpaths(Path& p, const std::function<bool(size_t)>& drop)
{
    std::vector<Subpath> kept;
    std::optional<PathOp> lost; // opération du premier sous-tracé retiré de ce composant
    for (size_t i = 0; i < p.subpaths.size(); ++i) {
        Subpath& s = p.subpaths[i];
        const bool head = i == 0 || s.op != PathOp::Join;
        if (head) lost.reset();
        if (drop(i)) {
            if (head) lost = s.op;
            continue;
        }
        if (lost) s.op = std::exchange(lost, std::nullopt).value();
        if (kept.empty() && s.op == PathOp::Join) s.op = PathOp::Combine;
        kept.push_back(std::move(s));
    }
    p.subpaths = std::move(kept);
}

void dropEmptySubpaths(Path& p)
{
    eraseSubpaths(p, [&](size_t i) { return p.subpaths[i].knots.empty(); });
}

std::vector<size_t> duplicateSubpaths(Path& p, std::vector<size_t> subs)
{
    std::erase_if(subs, [&](size_t i) { return i >= p.subpaths.size(); });
    std::vector<size_t> at;
    for (size_t n = 0; n < subs.size(); ++n) {
        Subpath copy = p.subpaths[subs[n]];
        if (copy.op == PathOp::Join) {
            // Les sous-tracés joints vides ne séparent pas les copies
            bool follows = n > 0;
            for (size_t i = n > 0 ? subs[n - 1] + 1 : 0; follows && i < subs[n]; ++i)
                follows = p.subpaths[i].op == PathOp::Join && p.subpaths[i].knots.empty();
            if (!follows) copy.op = p.subpaths[p.componentOf(subs[n]).first].op;
            if (!follows && copy.op == PathOp::Join) copy.op = PathOp::Combine;
        }
        at.push_back(p.subpaths.size());
        p.subpaths.push_back(std::move(copy));
    }
    return at;
}

std::optional<Path> asOneComponent(const Path& outline, FillRule rule)
{
    if (outline.subpaths.size() < 2) return std::nullopt;
    const auto clockwise = [](const Subpath& s) {
        const auto pts = flatten(s, 0.25);
        double twice = 0;
        for (size_t i = 0; i < pts.size(); ++i) {
            const PathPoint &a = pts[i], &b = pts[(i + 1) % pts.size()];
            twice += a.x * b.y - b.x * a.y;
        }
        return twice > 0;
    };
    Path joined = outline;
    joined.rule = rule;
    const bool outer = clockwise(joined.subpaths.front());
    for (size_t i = 1; i < joined.subpaths.size(); ++i) {
        Subpath& s = joined.subpaths[i];
        if (s.op == PathOp::Join) continue;
        if (s.op != PathOp::Combine && s.op != PathOp::Subtract) return std::nullopt;
        if (clockwise(s) != (outer == (s.op == PathOp::Combine))) {
            std::reverse(s.knots.begin(), s.knots.end());
            for (Knot& k : s.knots) std::swap(k.in, k.out);
        }
        s.op = PathOp::Join;
    }
    // Les deux surfaces se comparent à une petite taille fixe
    const auto b = outline.controlBounds();
    if (!b) return std::nullopt;
    constexpr int side = 128;
    const double w = std::max((*b)[2] - (*b)[0], 1e-9), h = std::max((*b)[3] - (*b)[1], 1e-9), k = side / std::max(w, h);
    const auto cover = [&](Path p) {
        mapPath(p, [&](double x, double y) { return std::pair{(x - (*b)[0]) * k + (side - w * k) / 2, (y - (*b)[1]) * k + (side - h * k) / 2}; });
        return pathCoverage(p, {0, 0, side, side});
    };
    const auto before = cover(outline), after = cover(joined);
    // Aucun pixel ne change de côté, et l'écart total reste sous un millième : une bande fine compte aussi (#13469)
    double gap = 0;
    for (size_t i = 0; i < before.size(); ++i) {
        const float d = std::abs(before[i] - after[i]);
        if (d > 0.5f) return std::nullopt;
        gap += d;
    }
    if (gap > side * side / 1000.0) return std::nullopt;
    return joined;
}

static Mask maskOf(const std::vector<float>& cov, int width, int height)
{
    std::vector<uint8_t> bytes(cov.size());
    for (size_t i = 0; i < cov.size(); ++i) bytes[i] = static_cast<uint8_t>(std::lround(std::clamp(cov[i], 0.0f, 1.0f) * 255));
    return Mask::fromBytes(width, height, bytes.data(), width);
}

Mask pathMask(const Path& p, int width, int height, bool antialias)
{
    if (width <= 0 || height <= 0) return {};
    return maskOf(pathCoverage(p, {0, 0, width, height}, antialias), width, height);
}

Mask featheredPathMask(const Path& p, int width, int height, float feather, bool antialias)
{
    const auto maskFor = [antialias](const Path& path, int w, int h) {
        return antialias || w <= 0 || h <= 0 ? pathMask(path, w, h) : maskOf(rasterizePath(path, {0, 0, w, h}, Sampling::Edge), w, h);
    };
    const Mask inside = maskFor(p, width, height);
    if (inside.empty() || feather <= 0) return inside;
    const auto box = p.controlBounds();
    if (!box || ((*box)[0] >= 0 && (*box)[1] >= 0 && (*box)[2] <= width && (*box)[3] <= height)) return featherSelection(inside, feather, false);
    const int pad = featherSelectionReach(feather), w = width + 2 * pad, h = height + 2 * pad;
    Path moved = p;
    mapPath(moved, [&](double x, double y) { return std::pair{x + pad, y + pad}; });
    const Mask wide = featherSelection(maskFor(moved, w, h), feather, false);
    std::vector<uint8_t> bytes(static_cast<size_t>(width) * static_cast<size_t>(height));
    for (int y = 0; y < height; ++y) wide.readRow(y + pad, pad, width, bytes.data() + static_cast<size_t>(y) * static_cast<size_t>(width));
    return Mask::fromBytes(width, height, bytes.data(), width);
}

Path pickKnots(const Path& p, const std::vector<std::pair<int, int>>& knots)
{
    Path out;
    for (const auto& [sub, knot] : knots) {
        Subpath one;
        one.knots = {p.subpaths.at(static_cast<size_t>(sub)).knots.at(static_cast<size_t>(knot))};
        out.subpaths.push_back(std::move(one));
    }
    return out;
}

void putKnots(Path& p, const std::vector<std::pair<int, int>>& knots, const Path& moved)
{
    for (size_t i = 0; i < knots.size(); ++i)
        p.subpaths.at(static_cast<size_t>(knots[i].first)).knots.at(static_cast<size_t>(knots[i].second)) = moved.subpaths.at(i).knots.front();
}

void mapPath(Path& p, const std::function<std::pair<double, double>(double, double)>& f)
{
    for (Subpath& s : p.subpaths)
        for (Knot& k : s.knots)
            for (PathPoint* pt : {&k.anchor, &k.in, &k.out}) {
                const auto [x, y] = f(pt->x, pt->y);
                *pt = {x, y};
            }
}

namespace {
using Cubic = std::array<PathPoint, 4>;
using PointMap = std::function<PathPoint(PathPoint)>;

PathPoint between(PathPoint a, PathPoint b, double t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t}; }
double apart(PathPoint a, PathPoint b) { return std::hypot(a.x - b.x, a.y - b.y); }

PathPoint cubicAt(const Cubic& s, double t)
{
    const PathPoint ab = between(s[0], s[1], t), bc = between(s[1], s[2], t), cd = between(s[2], s[3], t);
    return between(between(ab, bc, t), between(bc, cd, t), t);
}

// Distance de p au segment [a, b], ses bouts compris : un pli qui dépasse un bout compte
double offSegment(PathPoint p, PathPoint a, PathPoint b)
{
    const double len = apart(a, b);
    if (len < 1e-12) return apart(p, a);
    const double ux = (b.x - a.x) / len, uy = (b.y - a.y) / len, along = (p.x - a.x) * ux + (p.y - a.y) * uy;
    return along < 0 ? apart(p, a) : along > len ? apart(p, b) : std::abs((p.x - a.x) * uy - (p.y - a.y) * ux);
}

void bendCubic(const Cubic& s, const PointMap& f, double tol, int depth, std::vector<Cubic>& out)
{
    const Cubic m{f(s[0]), f(s[1]), f(s[2]), f(s[3])};
    const auto near = [&](double t) { return apart(f(cubicAt(s, t)), cubicAt(m, t)) <= tol; };
    if (depth == 0 || (near(0.25) && near(0.5) && near(0.75))) {
        out.push_back(m);
        return;
    }
    const PathPoint ab = between(s[0], s[1], 0.5), bc = between(s[1], s[2], 0.5), cd = between(s[2], s[3], 0.5);
    const PathPoint abc = between(ab, bc, 0.5), bcd = between(bc, cd, 0.5), mid = between(abc, bcd, 0.5);
    bendCubic({s[0], ab, abc, mid}, f, tol, depth - 1, out);
    bendCubic({mid, bcd, cd, s[3]}, f, tol, depth - 1, out);
}
} // namespace

void bendPath(Path& p, const std::function<std::pair<double, double>(double, double)>& map, double tol)
{
    const PointMap f = [&map](PathPoint q) {
        const auto [x, y] = map(q.x, q.y);
        return PathPoint{x, y};
    };
    size_t total = 0;
    for (const Subpath& s : p.subpaths) total += s.knots.size();
    int depth = 6;
    while (depth > 0 && (total << depth) > (size_t{1} << 20)) --depth; // la taille du résultat reste bornée
    for (Subpath& s : p.subpaths) {
        const size_t n = s.knots.size(), segments = n < 2 ? 0 : s.closed ? n : n - 1;
        if (segments == 0) {
            for (Knot& k : s.knots) k.anchor = f(k.anchor), k.in = f(k.in), k.out = f(k.out);
            continue;
        }
        std::vector<std::vector<Cubic>> pieces(segments);
        for (size_t i = 0; i < segments; ++i) {
            const Knot &a = s.knots[i], &b = s.knots[(i + 1) % n];
            Cubic c{a.anchor, a.out, b.in, b.anchor};
            if (a.out == a.anchor && b.in == b.anchor) {
                const PathPoint from = f(a.anchor), to = f(b.anchor);
                const auto straight = [&](double t) { return offSegment(f(between(a.anchor, b.anchor, t)), from, to) <= tol; };
                if (straight(0.25) && straight(0.5) && straight(0.75)) {
                    pieces[i] = {{from, from, to, to}};
                    continue;
                }
                c = {a.anchor, between(a.anchor, b.anchor, 1.0 / 3), between(a.anchor, b.anchor, 2.0 / 3), b.anchor};
            }
            bendCubic(c, f, tol, depth, pieces[i]);
        }
        std::vector<Knot> knots;
        for (size_t i = 0; i < n; ++i) {
            const Knot& k = s.knots[i];
            const std::vector<Cubic>* in = i > 0 ? &pieces[i - 1] : s.closed ? &pieces[n - 1] : nullptr;
            const std::vector<Cubic>* out = i < segments ? &pieces[i] : nullptr;
            knots.push_back({f(k.anchor), in ? in->back()[2] : f(k.in), out ? out->front()[1] : f(k.out), k.smooth});
            for (size_t j = 1; out && j < out->size(); ++j) knots.push_back({(*out)[j][0], (*out)[j - 1][2], (*out)[j][1], true});
        }
        s.knots = std::move(knots);
    }
}

void translatePath(Path& p, double dx, double dy)
{
    mapPath(p, [&](double x, double y) { return std::pair{x + dx, y + dy}; });
}

std::array<double, 4> subpathBounds(const Subpath& s)
{
    std::array<double, 4> b{1e300, 1e300, -1e300, -1e300};
    for (const PathPoint& q : flatten(s, 0.05)) {
        b[0] = std::min(b[0], q.x);
        b[1] = std::min(b[1], q.y);
        b[2] = std::max(b[2], q.x);
        b[3] = std::max(b[3], q.y);
    }
    if (b[0] > b[2]) return {0, 0, 0, 0};
    return b;
}

void moveSubpath(Subpath& s, double dx, double dy)
{
    for (Knot& k : s.knots)
        for (PathPoint* q : {&k.anchor, &k.in, &k.out}) {
            q->x += dx;
            q->y += dy;
        }
}

namespace {

// La position de l'axe choisi dans un cadre : bord ou centre
double edgeOf(const std::array<double, 4>& b, PathAlign how)
{
    switch (how) {
    case PathAlign::Left: return b[0];
    case PathAlign::HCenter: return (b[0] + b[2]) / 2;
    case PathAlign::Right: return b[2];
    case PathAlign::Top: return b[1];
    case PathAlign::VCenter: return (b[1] + b[3]) / 2;
    case PathAlign::Bottom: return b[3];
    }
    return 0;
}

bool horizontalAxis(PathAlign how) { return how == PathAlign::Left || how == PathAlign::HCenter || how == PathAlign::Right; }

// Les composants des sous-tracés choisis, chacun une fois
using Component = std::pair<size_t, size_t>;
std::vector<Component> validSubs(const Path& p, const std::vector<size_t>& subs)
{
    std::vector<Component> out;
    for (size_t i : subs) {
        if (i >= p.subpaths.size() || p.subpaths[i].knots.empty()) continue;
        const Component c = p.componentOf(i);
        if (std::find(out.begin(), out.end(), c) == out.end()) out.push_back(c);
    }
    return out;
}

std::array<double, 4> componentBounds(const Path& p, Component c)
{
    std::array<double, 4> b{1e300, 1e300, -1e300, -1e300};
    for (size_t i = c.first; i < c.second; ++i) {
        if (p.subpaths[i].knots.empty()) continue;
        const auto s = subpathBounds(p.subpaths[i]);
        b = {std::min(b[0], s[0]), std::min(b[1], s[1]), std::max(b[2], s[2]), std::max(b[3], s[3])};
    }
    return b;
}

void moveComponent(Path& p, Component c, double dx, double dy)
{
    for (size_t i = c.first; i < c.second; ++i) moveSubpath(p.subpaths[i], dx, dy);
}

} // namespace

bool alignSubpaths(Path& p, const std::vector<size_t>& subs, PathAlign how, const std::array<double, 4>* frame)
{
    const std::vector<Component> ids = validSubs(p, subs);
    if (ids.empty() || (!frame && ids.size() < 2)) return false;
    std::array<double, 4> f{1e300, 1e300, -1e300, -1e300};
    if (frame) f = *frame;
    else
        for (const Component& i : ids) {
            const auto b = componentBounds(p, i);
            f = {std::min(f[0], b[0]), std::min(f[1], b[1]), std::max(f[2], b[2]), std::max(f[3], b[3])};
        }
    const double target = edgeOf(f, how);
    bool moved = false;
    for (const Component& i : ids) {
        const double d = target - edgeOf(componentBounds(p, i), how);
        if (std::abs(d) < 1e-9) continue;
        if (horizontalAxis(how)) moveComponent(p, i, d, 0);
        else moveComponent(p, i, 0, d);
        moved = true;
    }
    return moved;
}

bool distributeSubpaths(Path& p, const std::vector<size_t>& subs, PathAlign how)
{
    std::vector<Component> ids = validSubs(p, subs);
    if (ids.size() < 3) return false;
    std::vector<std::pair<double, Component>> order;
    for (const Component& i : ids) order.emplace_back(edgeOf(componentBounds(p, i), how), i);
    std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    const double first = order.front().first, last = order.back().first, step = (last - first) / static_cast<double>(order.size() - 1);
    bool moved = false;
    for (size_t n = 1; n + 1 < order.size(); ++n) {
        const double d = first + step * static_cast<double>(n) - order[n].first;
        if (std::abs(d) < 1e-9) continue;
        if (horizontalAxis(how)) moveComponent(p, order[n].second, d, 0);
        else moveComponent(p, order[n].second, 0, d);
        moved = true;
    }
    return moved;
}

bool distributeSpacing(Path& p, const std::vector<size_t>& subs, bool horizontal)
{
    std::vector<Component> ids = validSubs(p, subs);
    if (ids.size() < 3) return false;
    const int lo = horizontal ? 0 : 1, hi = horizontal ? 2 : 3;
    std::vector<std::pair<std::array<double, 4>, Component>> order;
    for (const Component& i : ids) order.emplace_back(componentBounds(p, i), i);
    std::stable_sort(order.begin(), order.end(), [&](const auto& a, const auto& b) { return a.first[lo] < b.first[lo]; });
    double total = 0;
    for (const auto& [b, i] : order) total += b[hi] - b[lo];
    const double span = order.back().first[hi] - order.front().first[lo];
    const double gap = (span - total) / static_cast<double>(order.size() - 1);
    double at = order.front().first[hi] + gap;
    bool moved = false;
    for (size_t n = 1; n + 1 < order.size(); ++n) {
        const double d = at - order[n].first[lo];
        if (std::abs(d) > 1e-9) {
            if (horizontal) moveComponent(p, order[n].second, d, 0);
            else moveComponent(p, order[n].second, 0, d);
            moved = true;
        }
        at += order[n].first[hi] - order[n].first[lo] + gap;
    }
    return moved;
}

std::vector<size_t> arrangeSubpaths(Path& p, const std::vector<size_t>& subs, int how)
{
    const auto parts = p.components();
    const size_t n = parts.size();
    std::vector<bool> chosen(n, false);
    for (size_t i : subs)
        for (size_t c = 0; c < n; ++c)
            if (i >= parts[c].first && i < parts[c].second) chosen[c] = true;
    // L'ordre des indices : on déplace des indices, puis on refait la liste
    std::vector<size_t> order(n);
    for (size_t i = 0; i < n; ++i) order[i] = i;
    if (how == 0 || how == 3) {
        std::vector<size_t> picked, rest;
        for (size_t i : order) (chosen[i] ? picked : rest).push_back(i);
        order = how == 0 ? rest : picked;
        order.insert(order.end(), (how == 0 ? picked : rest).begin(), (how == 0 ? picked : rest).end());
    } else if (how == 1) {
        // Avancer : chaque composant choisi passe après le suivant non choisi
        for (size_t k = n; k-- > 1;)
            if (chosen[order[k - 1]] && !chosen[order[k]]) std::swap(order[k - 1], order[k]);
    } else if (how == 2) {
        for (size_t k = 1; k < n; ++k)
            if (chosen[order[k]] && !chosen[order[k - 1]]) std::swap(order[k - 1], order[k]);
    }
    std::vector<Subpath> next;
    next.reserve(p.subpaths.size());
    std::vector<size_t> where(p.subpaths.size());
    for (size_t c : order)
        for (size_t i = parts[c].first; i < parts[c].second; ++i) {
            where[i] = next.size();
            next.push_back(p.subpaths[i]);
            if (i == 0 && next.back().op == PathOp::Join) next.back().op = PathOp::Combine;
        }
    p.subpaths = std::move(next);
    std::vector<size_t> out;
    for (size_t i : subs)
        if (i < where.size()) out.push_back(where[i]);
    return out;
}

bool canBakePath(const Path& path)
{
    return std::ranges::all_of(path.subpaths, [](const Subpath& s) { return s.closed || s.knots.empty(); });
}

Path bakePath(const Path& path, double tolerance)
{
    if (auto result = pathOutline(path, false)) return std::move(*result);
    if (auto result = cutCurves(path)) return std::move(*result);
    constexpr double k = 4;
    const auto b = path.controlBounds();
    if (!b) return {};
    const double x0 = std::floor((*b)[0]) - 2, y0 = std::floor((*b)[1]) - 2;
    const int w = static_cast<int>(std::ceil(((*b)[2] - x0 + 2) * k)), h = static_cast<int>(std::ceil(((*b)[3] - y0 + 2) * k));
    if (w <= 0 || h <= 0 || static_cast<double>(w) * h > 4e8) return path;
    Path up = path;
    mapPath(up, [&](double x, double y) { return std::pair{(x - x0) * k, (y - y0) * k}; });
    Path out = traceSelection(pathMask(up, w, h, true), tolerance * k);
    mapPath(out, [&](double x, double y) { return std::pair{x / k + x0, y / k + y0}; });
    out.rule = FillRule::NonZero;
    return out;
}

} // namespace img

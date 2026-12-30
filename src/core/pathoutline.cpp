// Contours d'une opération sur des sous-tracés. Découper aux intersections puis
// garder uniquement les segments qui séparent l'intérieur de l'extérieur.
#include "pathoutline.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <set>

namespace img {
namespace {

using P = PathPoint;
P delta(P a, P b) { return {a.x - b.x, a.y - b.y}; }
double cross(P a, P b) { return a.x * b.y - a.y * b.x; }
double dot(P a, P b) { return a.x * b.x + a.y * b.y; }

struct Segment {
    P a, b;
    size_t sub;
    std::vector<double> cuts{0, 1};

    P at(double t) const { return {std::lerp(a.x, b.x, t), std::lerp(a.y, b.y, t)}; }
    void cut(double t)
    {
        if (t > 0 && t < 1) cuts.push_back(t);
    }
};

void split(Segment& s, Segment& t)
{
    if (std::min(s.a.x, s.b.x) > std::max(t.a.x, t.b.x) || std::min(t.a.x, t.b.x) > std::max(s.a.x, s.b.x) ||
        std::min(s.a.y, s.b.y) > std::max(t.a.y, t.b.y) || std::min(t.a.y, t.b.y) > std::max(s.a.y, s.b.y)) return;
    const P u = delta(s.b, s.a), v = delta(t.b, t.a), d = delta(t.a, s.a);
    const double det = cross(u, v);
    if (std::abs(det) > 1.e-12 * std::sqrt(dot(u, u) * dot(v, v))) {
        const double a = cross(d, v) / det, b = cross(d, u) / det;
        if (a >= -1.e-12 && a <= 1 + 1.e-12 && b >= -1.e-12 && b <= 1 + 1.e-12) {
            s.cut(a);
            t.cut(b);
        }
    } else if (std::abs(cross(d, u)) < 1.e-8 * std::sqrt(dot(u, u))) {
        // Les côtés colinéaires se découpent aussi aux extrémités communes.
        s.cut(dot(d, u) / dot(u, u));
        s.cut(dot(delta(t.b, s.a), u) / dot(u, u));
        t.cut(-dot(d, v) / dot(v, v));
        t.cut(dot(delta(s.b, t.a), v) / dot(v, v));
    }
}

// Les deux calculs d'une intersection peuvent différer de quelques unités
// d'arrondi. Rapprocher les clefs, en conservant les coordonnées du sommet.
using Key = std::pair<int64_t, int64_t>;
Key key(P p) { return {std::llround(p.x * 1.e7), std::llround(p.y * 1.e7)}; }

struct Vertex {
    P point;
    std::set<Key> next;
};

using Graph = std::map<Key, Vertex>;

std::optional<Path> contours(Graph& graph)
{
    std::vector<std::pair<double, Subpath>> rings;
    for (auto& [first, start] : graph) {
        while (!start.next.empty()) {
            Subpath ring;
            ring.closed = true;
            double twiceArea = 0;
            Key current = first;
            P previous{};
            do {
                auto& v = graph.at(current);
                if (v.next.empty()) return {};
                // À un sommet partagé, suivre le bord qui garde la même face
                // à gauche, en partant du segment d'arrivée parcouru à l'envers.
                auto n = v.next.begin();
                if (v.next.size() > 1 && current != first) {
                    const P back = delta(previous, v.point);
                    const auto angle = [&](Key k) {
                        const P out = delta(graph.at(k).point, v.point);
                        const double turn = std::atan2(cross(out, back), dot(out, back));
                        return turn < 0 ? turn + 2 * std::numbers::pi : turn;
                    };
                    n = std::min_element(v.next.begin(), v.next.end(), [&](Key a, Key b) { return angle(a) < angle(b); });
                }
                current = *n;
                v.next.erase(n);
                previous = v.point;
                twiceArea += cross(delta(v.point, start.point), delta(graph.at(current).point, start.point));
                ring.knots.push_back(Knot::corner(v.point.x, v.point.y));
            } while (current != first);
            if (ring.knots.size() < 3 || twiceArea == 0) return {};
            ring.op = twiceArea < 0 ? PathOp::Subtract : PathOp::Combine;
            rings.emplace_back(std::abs(twiceArea), std::move(ring));
        }
    }
    // Un trou après son enveloppe, puis les îlots éventuels dans le trou.
    std::stable_sort(rings.begin(), rings.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    Path result;
    for (auto& ring : rings) result.subpaths.push_back(std::move(ring.second));
    return result;
}

} // namespace

std::optional<Path> pathOutline(const Path& path, bool forStroke)
{
    // Borne aussi le nombre de comparaisons entre segments dans le rendu par tuile.
    constexpr size_t maxEdges = 1536, maxCuts = 8192;
    if (path.subpaths.size() < 2 || path.subpaths.size() > 256) return {};
    for (const auto& sub : path.subpaths) {
        if (!sub.closed || sub.knots.size() > maxEdges) return {};
        for (const Knot& k : sub.knots) {
            for (const auto p : {k.anchor, k.in, k.out})
                if (!(std::abs(p.x) <= 1.e8 && std::abs(p.y) <= 1.e8)) return {};
            if (!forStroke && (k.in != k.anchor || k.out != k.anchor)) return {};
        }
    }
    if (forStroke && path.subpaths.size() == 2) {
        const auto op = path.subpaths[1].op;
        if (op == PathOp::Exclude) return {}; // le contour suit les deux tracés
        if (op == PathOp::Combine || op == PathOp::Join) {
            // Si les formes sont seulement juxtaposées, Photoshop garde leur séparation.
            const auto a = subpathBounds(path.subpaths[0]), b = subpathBounds(path.subpaths[1]);
            if (a[2] <= b[0] || b[2] <= a[0] || a[3] <= b[1] || b[3] <= a[1]) return {};
        }
    }
    std::vector<Segment> edges;
    for (size_t i = 0; i < path.subpaths.size(); ++i) {
        const auto& sub = path.subpaths[i];
        const auto points = flatten(sub, 0.05);
        if (points.size() > maxEdges + 1) return {};
        for (size_t j = 1; j < points.size(); ++j) {
            const P a = points[j - 1], b = points[j];
            if (key(a) != key(b)) edges.push_back({a, b, i});
        }
        if (edges.size() > maxEdges) return {};
    }
    size_t cuts = 0;
    for (size_t i = 0; i < edges.size(); ++i) {
        auto& e = edges[i];
        for (size_t j = i + 1; j < edges.size(); ++j) split(e, edges[j]);
        cuts += e.cuts.size();
        if (cuts > maxCuts) return {};
    }
    std::vector<int> winding(path.subpaths.size());
    const auto inside = [&](P p) {
        std::fill(winding.begin(), winding.end(), 0);
        for (const Segment& e : edges) {
            if ((e.a.y > p.y) == (e.b.y > p.y)) continue;
            const double x = e.a.x + (p.y - e.a.y) * (e.b.x - e.a.x) / (e.b.y - e.a.y);
            if (x > p.x) winding[e.sub] += e.a.y < e.b.y ? 1 : -1;
        }
        return pathInterior(path, winding);
    };
    Graph graph;
    for (auto& e : edges) {
        std::sort(e.cuts.begin(), e.cuts.end());
        for (size_t i = 1; i < e.cuts.size(); ++i) {
            const P a = e.at(e.cuts[i - 1]), b = e.at(e.cuts[i]);
            const Key ka = key(a), kb = key(b);
            if (ka == kb) continue;
            const P u = delta(b, a), mid{(a.x + b.x) / 2, (a.y + b.y) / 2};
            const double step = std::min(0.001, 1.e-6 / std::sqrt(dot(u, u)));
            const bool left = inside({mid.x - u.y * step, mid.y + u.x * step});
            if (left == inside({mid.x + u.y * step, mid.y - u.x * step})) continue;
            auto& start = graph.try_emplace(ka, Vertex{a, {}}).first->second;
            auto& end = graph.try_emplace(kb, Vertex{b, {}}).first->second;
            if (left) start.next.insert(kb);
            else end.next.insert(ka);
        }
    }
    auto result = contours(graph);
    if (!result || !forStroke) return result;
    // Un sous-tracé que rien ne coupe garde ses courbes et son point de départ : le bord du trait reste aussi lisse que celui d'une
    // forme seule, et ses tirets commencent au même endroit
    std::vector<std::set<Key>> points(path.subpaths.size());
    for (const Segment& e : edges) points[e.sub].insert(key(e.a));
    for (auto& ring : result->subpaths)
        for (size_t i = 0; i < points.size(); ++i) {
            if (points[i].size() != ring.knots.size()) continue;
            if (!std::ranges::all_of(ring.knots, [&](const Knot& k) { return points[i].contains(key(k.anchor)); })) continue;
            const auto op = ring.op;
            ring = path.subpaths[i];
            ring.op = op;
            break;
        }
    return result;
}

} // namespace img

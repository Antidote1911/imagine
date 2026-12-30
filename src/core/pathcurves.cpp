// Fusion exacte des composants d'un tracé (Calque › Combiner les formes) : les courbes de Bézier se coupent là où elles se
// rencontrent, et seuls les morceaux qui séparent l'intérieur de l'extérieur restent. PhotoCraft ajuste un contour d'après
// la couverture ; ici les morceaux gardés sont ceux des courbes de départ, avec leurs points.
// 1. Chaque segment se divise en morceaux qui ne changent pas de sens en x ni en y (ils ne peuvent pas se recouper).
// 2. Entre deux morceaux : bouts posés sur l'autre, parties confondues, puis croisements par division (enveloppe orientée ;
//    deux morceaux sans direction commune se croisent au plus une fois, et Newton donne ce point).
// 3. Les points à eps près forment un sommet. Les fragments confondus forment une seule arête.
// 4. Les enroulements de part et d'autre d'une arête se comptent sur un rayon qui part de son milieu.
// Tout ce qui n'est pas sûr (sommet où les arêtes ne se suivent pas, milieu trop près d'une autre courbe, rendu différent)
// ne rend rien : l'appelant garde le contour ajusté.
#include "pathoutline.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>

namespace img {
namespace {

using P = PathPoint;
using Cubic = std::array<P, 4>;

P operator+(P a, P b) { return {a.x + b.x, a.y + b.y}; }
P operator-(P a, P b) { return {a.x - b.x, a.y - b.y}; }
P operator*(P a, double k) { return {a.x * k, a.y * k}; }
double cross(P a, P b) { return a.x * b.y - a.y * b.x; }
double dot(P a, P b) { return a.x * b.x + a.y * b.y; }
double len(P a) { return std::hypot(a.x, a.y); }
P mix(P a, P b, double t) { return {std::lerp(a.x, b.x, t), std::lerp(a.y, b.y, t)}; }

P at(const Cubic& c, double t)
{
    const double u = 1 - t, k0 = u * u * u, k1 = 3 * u * u * t, k2 = 3 * u * t * t, k3 = t * t * t;
    return {k0 * c[0].x + k1 * c[1].x + k2 * c[2].x + k3 * c[3].x, k0 * c[0].y + k1 * c[1].y + k2 * c[2].y + k3 * c[3].y};
}

P slope(const Cubic& c, double t)
{
    const double u = 1 - t;
    return ((c[1] - c[0]) * (u * u) + (c[2] - c[1]) * (2 * u * t) + (c[3] - c[2]) * (t * t)) * 3;
}

std::pair<Cubic, Cubic> halves(const Cubic& c, double t)
{
    const P ab = mix(c[0], c[1], t), bc = mix(c[1], c[2], t), cd = mix(c[2], c[3], t);
    const P abc = mix(ab, bc, t), bcd = mix(bc, cd, t), m = mix(abc, bcd, t);
    return {{c[0], ab, abc, m}, {m, bcd, cd, c[3]}};
}

// La partie [t0, t1] ; ses bouts sont exactement ceux que donne at()
Cubic part(const Cubic& c, double t0, double t1)
{
    Cubic r = c;
    if (t1 < 1) r = halves(r, t1).first;
    if (t0 > 0) r = halves(r, t0 / t1).second;
    r[0] = at(c, t0);
    r[3] = at(c, t1);
    return r;
}

struct Box {
    double x0, y0, x1, y1;
    bool apart(const Box& b, double m) const { return x0 > b.x1 + m || b.x0 > x1 + m || y0 > b.y1 + m || b.y0 > y1 + m; }
};

Box boxOf(const Cubic& c)
{
    const auto [x0, x1] = std::minmax({c[0].x, c[1].x, c[2].x, c[3].x});
    const auto [y0, y1] = std::minmax({c[0].y, c[1].y, c[2].y, c[3].y});
    return {x0, y0, x1, y1};
}

struct Segment {
    Cubic c;
    bool line;
    size_t sub, from, to;                    // sous-tracé, nœuds des deux bouts
    std::vector<std::pair<double, size_t>> cuts; // paramètre, point
};

struct Piece {
    size_t seg;
    double t0, t1;
    Cubic c;
    Box box;
    double param(double t) const { return t <= 0 ? t0 : t >= 1 ? t1 : std::lerp(t0, t1, t); }
};

// Paramètre où un morceau sans retour atteint la valeur v sur un axe
double reach(const Cubic& c, double P::*axis, double v)
{
    const double a = c[0].*axis, b = c[3].*axis;
    const bool up = b > a;
    if (up ? v <= a : v >= a) return 0;
    if (up ? v >= b : v <= b) return 1;
    double lo = 0, hi = 1, t = (v - a) / (b - a);
    for (int i = 0; i < 80 && hi - lo > 1e-16; ++i) {
        const double d = at(c, t).*axis - v;
        if (d == 0) return t;
        (up == (d < 0) ? lo : hi) = t;
        const double s = slope(c, t).*axis, next = s != 0 ? t - d / s : -1;
        if (next > lo && next < hi) {
            if (std::abs(next - t) < 1e-16) return next;
            // Un pas de Newton, puis une dichotomie de temps en temps pour borner le nombre de tours
            t = i % 4 == 3 ? (lo + hi) / 2 : next;
        } else t = (lo + hi) / 2;
    }
    return t;
}

// Point d'un morceau sans retour le plus proche de p : il est entre celui de même x et celui de même y
std::pair<double, double> nearest(const Cubic& c, P p)
{
    double lo = reach(c, &P::x, p.x), hi = reach(c, &P::y, p.y);
    if (lo > hi) std::swap(lo, hi);
    const auto off = [&](double t) { return len(at(c, t) - p); };
    std::pair<double, double> best{lo, off(lo)};
    const auto keep = [&](double t) {
        if (const double d = off(t); d < best.second) best = {t, d};
    };
    keep(hi);
    for (int i = 0; i < 60 && hi - lo > 1e-13; ++i) {
        const double a = lo + (hi - lo) / 3, b = hi - (hi - lo) / 3;
        if (off(a) <= off(b)) hi = b;
        else lo = a;
    }
    keep((lo + hi) / 2);
    return best;
}

// Directions d'un morceau : angle de la corde et écarts extrêmes ; rien s'il tourne trop
std::optional<std::array<double, 3>> directions(const Cubic& c)
{
    const P chord = c[3] - c[0];
    if (chord == P{}) return std::nullopt;
    double lo = 0, hi = 0;
    for (int i = 0; i < 3; ++i) {
        const P d = c[i + 1] - c[i];
        if (d == P{}) continue;
        const double a = std::atan2(cross(chord, d), dot(chord, d));
        lo = std::min(lo, a);
        hi = std::max(hi, a);
    }
    if (hi - lo > 1.5) return std::nullopt;
    return std::array{std::atan2(chord.y, chord.x), lo, hi};
}

bool noCommonDirection(const Cubic& a, const Cubic& b)
{
    const auto u = directions(a), v = directions(b);
    if (!u || !v) return false;
    constexpr double pi = std::numbers::pi, gap = 1e-7;
    const double turn = std::remainder((*v)[0] - (*u)[0], pi);
    for (int k = -2; k <= 2; ++k) {
        const double d = turn + k * pi;
        if (d + (*v)[1] <= (*u)[2] + gap && d + (*v)[2] >= (*u)[1] - gap) return false;
    }
    return true;
}

// Vrai si b est entièrement d'un côté de la bande qui contient a
bool besideBand(const Cubic& a, const Cubic& b, double m)
{
    const P chord = a[3] - a[0];
    const double l = len(chord);
    if (l == 0) return false;
    const auto off = [&](P p) { return cross(chord, p - a[0]) / l; };
    const auto [a0, a1] = std::minmax({0.0, off(a[1]), off(a[2])});
    const auto [b0, b1] = std::minmax({off(b[0]), off(b[1]), off(b[2]), off(b[3])});
    return b0 > a1 + m || b1 < a0 - m;
}

struct Contact {
    double a, b; // paramètres dans les deux morceaux
    P point;
    int kind; // 0 : bout posé sur l'autre, 1 : croisement, 2 : frôlement
    double off;
};

struct Finder {
    double eps, margin;
    size_t steps = 0;
    static constexpr size_t maxSteps = 4'000'000;
    std::vector<Contact> found;

    void meet(const Cubic& a, double a0, double a1, const Cubic& b, double b0, double b1)
    {
        if (++steps > maxSteps) return;
        if (boxOf(a).apart(boxOf(b), margin) || besideBand(a, b, margin) || besideBand(b, a, margin)) return;
        const P u = a[3] - a[0], v = b[3] - b[0];
        if (noCommonDirection(a, b)) {
            const double det = cross(u, v);
            double s = cross(b[0] - a[0], v) / det, t = cross(b[0] - a[0], u) / det;
            for (int i = 0; i < 12 && s > -0.5 && s < 1.5 && t > -0.5 && t < 1.5; ++i) {
                const P d = at(b, t) - at(a, s), du = slope(a, s), dv = slope(b, t);
                if (len(d) > margin) { // au bout d'une courbe sans tangente, un pas de plus partirait n'importe où
                    const double k = cross(du, dv);
                    if (k == 0) break;
                    const double ds = cross(d, dv) / k, dt = cross(d, du) / k;
                    s += ds;
                    t += dt;
                    if (std::abs(ds) + std::abs(dt) > 1e-13) continue;
                }
                constexpr double over = 1e-10;
                if (s < -over || s > 1 + over || t < -over || t > 1 + over) break;
                s = std::clamp(s, 0.0, 1.0);
                t = std::clamp(t, 0.0, 1.0);
                const P p = at(a, s);
                if (len(p - at(b, t)) > eps) break;
                found.push_back({std::lerp(a0, a1, s), std::lerp(b0, b1, t), p, 1, len(p - at(b, t))});
                return;
            }
        }
        const auto size = [](const Cubic& c) {
            const Box x = boxOf(c);
            return std::max(x.x1 - x.x0, x.y1 - x.y0);
        };
        const double sa = size(a), sb = size(b);
        if (std::max(sa, sb) <= eps) {
            const auto [t, off] = nearest(b, at(a, 0.5));
            if (off <= 2 * eps) found.push_back({(a0 + a1) / 2, std::lerp(b0, b1, t), at(a, 0.5), 2, off});
            return;
        }
        if (sa >= sb) {
            const auto [l, r] = halves(a, 0.5);
            const double m = (a0 + a1) / 2;
            meet(l, a0, m, b, b0, b1);
            meet(r, m, a1, b, b0, b1);
        } else {
            const auto [l, r] = halves(b, 0.5);
            const double m = (b0 + b1) / 2;
            meet(a, a0, a1, l, b0, m);
            meet(a, a0, a1, r, m, b1);
        }
    }
};

struct Fragment {
    size_t seg;
    double t0, t1;
};

struct Member {
    Fragment f;
    bool reversed; // par rapport à l'arête
};

struct Edge {
    size_t from, to; // sommets
    std::vector<Member> members;
};

// Aire balayée par une courbe vue de l'origine, exacte (trois points de Gauss : polynôme de degré 5)
double sweptTwice(const Cubic& c, P origin)
{
    static const double g = std::sqrt(0.6) / 2;
    double sum = 0;
    for (const auto& [t, w] : {std::pair{0.5 - g, 5.0 / 18}, std::pair{0.5, 8.0 / 18}, std::pair{0.5 + g, 5.0 / 18}})
        sum += w * cross(at(c, t) - origin, slope(c, t));
    return sum;
}

class Cutter {
public:
    Cutter(const Path& path, double scale) : path_(path), scale_(scale) {}
    std::optional<Path> run();

private:
    bool load();
    bool meetAll();
    void meetPair(const Piece& a, const Piece& b);
    void cut(const Piece& a, double s, const Piece& b, double t, P p);
    void joinPoints();
    size_t root(size_t i);
    void unite(size_t a, size_t b);
    void buildEdges();
    bool sameCourse(const Fragment& a, const Fragment& b) const;
    std::optional<int> keptSide(const Edge& e);
    std::optional<Path> trace();
    bool sameFill(const Path& out) const;

    Cubic curve(const Fragment& f) const { return part(segs_[f.seg].c, f.t0, f.t1); }

    const Path& path_;
    double scale_; // de la distance sous laquelle deux points n'en font qu'un
    double eps_ = 0, margin_ = 0;
    std::vector<P> points_; // les nœuds d'abord, puis les rencontres
    std::vector<std::pair<size_t, size_t>> knots_;
    std::vector<size_t> parent_;
    std::vector<Segment> segs_;
    std::vector<Piece> pieces_;
    std::vector<Edge> edges_;
    Finder finder_;
    std::vector<int> winding_;
};

bool Cutter::load()
{
    constexpr size_t maxSegments = 20'000;
    const auto b = path_.controlBounds();
    if (!b) return false;
    double most = 0;
    for (double v : *b) {
        if (!(std::abs(v) <= 1e8)) return false; // aussi les valeurs qui ne sont pas des nombres
        most = std::max(most, std::abs(v));
    }
    const double extent = std::max((*b)[2] - (*b)[0], (*b)[3] - (*b)[1]);
    // Les PSD arrondissent les points à 2^-24 du document : deux points communs s'y écartent d'autant
    eps_ = scale_ * std::min(2e-7 * most, 1e-5 * extent);
    margin_ = 4e-15 * most;
    if (!(eps_ > 100 * margin_)) return false;
    for (size_t i = 0; i < path_.subpaths.size(); ++i) {
        const Subpath& s = path_.subpaths[i];
        if (s.knots.empty()) continue;
        if (!s.closed) return false;
        const size_t n = s.knots.size(), first = points_.size();
        if (segs_.size() + n > maxSegments) return false;
        for (size_t k = 0; k < n; ++k) {
            for (P p : {s.knots[k].anchor, s.knots[k].in, s.knots[k].out})
                if (!std::isfinite(p.x + p.y)) return false;
            points_.push_back(s.knots[k].anchor);
            knots_.emplace_back(i, k);
        }
        for (size_t k = 0; k < n; ++k) {
            const Knot &a = s.knots[k], &z = s.knots[(k + 1) % n];
            const bool line = a.out == a.anchor && z.in == z.anchor;
            if (line && a.anchor == z.anchor) {
                segs_.push_back({{a.anchor, a.anchor, a.anchor, a.anchor}, true, i, first + k, first + (k + 1) % n, {}});
                continue;
            }
            Cubic c{a.anchor, a.out, z.in, z.anchor};
            if (line) c = {a.anchor, mix(a.anchor, z.anchor, 1.0 / 3), mix(a.anchor, z.anchor, 2.0 / 3), z.anchor};
            segs_.push_back({c, line, i, first + k, first + (k + 1) % n, {}});
        }
    }
    parent_.resize(points_.size());
    std::iota(parent_.begin(), parent_.end(), size_t{0});
    for (size_t i = 0; i < segs_.size(); ++i) {
        Segment& s = segs_[i];
        s.cuts = {{0.0, s.from}, {1.0, s.to}};
        std::vector<double> ts{0, 1};
        if (!s.line)
            for (double P::*axis : {&P::x, &P::y}) {
                const double d0 = s.c[1].*axis - s.c[0].*axis, d1 = s.c[2].*axis - s.c[1].*axis, d2 = s.c[3].*axis - s.c[2].*axis;
                const double a = d0 - 2 * d1 + d2, h = d1 - d0; // a t² + 2 h t + d0
                const double disc = h * h - a * d0;
                if (disc < 0) continue;
                const double q = -(h + std::copysign(std::sqrt(disc), h));
                for (double t : {a != 0 ? q / a : -1, q != 0 ? d0 / q : -1})
                    if (t > 1e-9 && t < 1 - 1e-9) ts.push_back(t);
            }
        std::sort(ts.begin(), ts.end());
        ts.erase(std::unique(ts.begin(), ts.end(), [](double a, double b) { return b - a < 1e-9; }), ts.end());
        ts.back() = 1;
        for (size_t k = 1; k < ts.size(); ++k) {
            const Cubic c = part(s.c, ts[k - 1], ts[k]);
            pieces_.push_back({i, ts[k - 1], ts[k], c, boxOf(c)});
        }
    }
    return true;
}

size_t Cutter::root(size_t i)
{
    while (parent_[i] != i) i = parent_[i] = parent_[parent_[i]];
    return i;
}

// Le représentant est le premier point : un nœud d'origine s'il y en a un
void Cutter::unite(size_t a, size_t b)
{
    a = root(a);
    b = root(b);
    if (a != b) parent_[std::max(a, b)] = std::min(a, b);
}

void Cutter::cut(const Piece& a, double s, const Piece& b, double t, P p)
{
    const size_t id = points_.size();
    points_.push_back(p);
    parent_.push_back(id);
    segs_[a.seg].cuts.emplace_back(a.param(s), id);
    segs_[b.seg].cuts.emplace_back(b.param(t), id);
}

void Cutter::meetPair(const Piece& a, const Piece& b)
{
    // Bouts d'un morceau posés sur l'autre
    std::vector<Contact> ends;
    const auto touch = [&](const Piece& on, P p, double fixed, bool first) {
        if (p.x < on.box.x0 - eps_ || p.x > on.box.x1 + eps_ || p.y < on.box.y0 - eps_ || p.y > on.box.y1 + eps_) return;
        const auto [t, off] = nearest(on.c, p);
        if (off <= eps_) ends.push_back(first ? Contact{fixed, t, p, 0, off} : Contact{t, fixed, p, 0, off});
    };
    touch(b, a.c[0], 0, true);
    touch(b, a.c[3], 1, true);
    touch(a, b.c[0], 0, false);
    touch(a, b.c[3], 1, false);
    std::sort(ends.begin(), ends.end(), [](const Contact& x, const Contact& y) { return x.a < y.a; });
    // Partie confondue : entre les deux bouts extrêmes, les deux morceaux se suivent
    std::vector<double> sa{0, 1}, sb{0, 1};
    std::optional<std::array<double, 4>> shared;
    if (ends.size() > 1 && len(ends.front().point - ends.back().point) > 4 * eps_) {
        const Contact &x = ends.front(), &y = ends.back();
        bool along = true;
        for (int i = 1; i < 16 && along; ++i) along = nearest(b.c, at(a.c, std::lerp(x.a, y.a, i / 16.0))).second <= eps_;
        if (along) {
            shared = {x.a, y.a, std::min(x.b, y.b), std::max(x.b, y.b)};
            sa = {0, x.a, y.a, 1};
            sb = {0, (*shared)[2], (*shared)[3], 1};
            cut(a, x.a, b, x.b, x.point);
            cut(a, y.a, b, y.b, y.point);
        }
    }
    finder_.found.clear();
    for (size_t i = 1; i < sa.size(); ++i)
        for (size_t j = 1; j < sb.size(); ++j) {
            if (sa[i] <= sa[i - 1] || sb[j] <= sb[j - 1] || (shared && i == 2 && j == 2)) continue;
            finder_.meet(part(a.c, sa[i - 1], sa[i]), sa[i - 1], sa[i], part(b.c, sb[j - 1], sb[j]), sb[j - 1], sb[j]);
        }
    // Les rencontres voisines n'en font qu'une : un bout posé d'abord, sinon la plus proche des deux courbes
    auto& all = finder_.found;
    if (all.size() > 200'000) finder_.steps = Finder::maxSteps + 1;
    std::vector<P> kept;
    const double near = 16 * eps_;
    const auto keep = [&](const Contact& c) {
        // Deux morceaux d'un même segment se suivent en ce point : rien à couper
        if (a.seg == b.seg && std::abs(a.param(c.a) - b.param(c.b)) < 1e-6) return;
        cut(a, c.a, b, c.b, c.point);
    };
    for (const Contact& c : ends) {
        kept.push_back(c.point);
        keep(c);
    }
    std::sort(all.begin(), all.end(), [](const Contact& x, const Contact& y) { return x.a < y.a; });
    for (size_t i = 0; i < all.size();) {
        size_t end = i + 1, best = i;
        while (end < all.size() && len(all[end].point - all[end - 1].point) <= near) {
            if (std::pair{all[end].kind, all[end].off} < std::pair{all[best].kind, all[best].off}) best = end;
            ++end;
        }
        const bool taken = std::any_of(all.begin() + static_cast<std::ptrdiff_t>(i), all.begin() + static_cast<std::ptrdiff_t>(end), [&](const Contact& c) {
            return std::any_of(kept.begin(), kept.end(), [&](P p) { return len(p - c.point) <= near; });
        });
        if (!taken) keep(all[best]);
        i = end;
    }
}

bool Cutter::meetAll()
{
    finder_.eps = eps_;
    finder_.margin = margin_;
    std::vector<size_t> order(pieces_.size());
    std::iota(order.begin(), order.end(), size_t{0});
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return pieces_[a].box.x0 < pieces_[b].box.x0; });
    for (size_t i = 0; i < order.size(); ++i)
        for (size_t j = i + 1; j < order.size() && pieces_[order[j]].box.x0 <= pieces_[order[i]].box.x1 + eps_; ++j) {
            if (pieces_[order[i]].box.apart(pieces_[order[j]].box, eps_)) continue;
            meetPair(pieces_[order[i]], pieces_[order[j]]);
            if (finder_.steps > Finder::maxSteps || points_.size() > 200'000) return false;
        }
    return true;
}

void Cutter::joinPoints()
{
    std::vector<size_t> order(points_.size());
    std::iota(order.begin(), order.end(), size_t{0});
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return points_[a].x < points_[b].x; });
    const double near = 2 * eps_;
    for (size_t i = 0; i < order.size(); ++i)
        for (size_t j = i + 1; j < order.size() && points_[order[j]].x - points_[order[i]].x <= near; ++j)
            if (len(points_[order[j]] - points_[order[i]]) <= near) unite(order[i], order[j]);
}

bool Cutter::sameCourse(const Fragment& a, const Fragment& b) const
{
    const Cubic u = curve(a), v = curve(b);
    for (double t : {0.5, 0.25, 0.75}) {
        const P p = at(u, t);
        double best = 1e300, bt = 0;
        constexpr int samples = 32;
        for (int i = 0; i <= samples; ++i)
            if (const double d = len(at(v, double(i) / samples) - p); d < best) best = d, bt = double(i) / samples;
        double lo = std::max(0.0, bt - 1.0 / samples), hi = std::min(1.0, bt + 1.0 / samples);
        for (int i = 0; i < 50; ++i) {
            const double x = lo + (hi - lo) / 3, y = hi - (hi - lo) / 3;
            if (len(at(v, x) - p) <= len(at(v, y) - p)) hi = y;
            else lo = x;
        }
        if (len(at(v, (lo + hi) / 2) - p) > 4 * eps_) return false;
    }
    return true;
}

void Cutter::buildEdges()
{
    std::map<std::pair<size_t, size_t>, std::vector<size_t>> between;
    for (size_t i = 0; i < segs_.size(); ++i) {
        Segment& s = segs_[i];
        std::sort(s.cuts.begin(), s.cuts.end());
        size_t last = 0;
        for (size_t k = 1; k < s.cuts.size(); ++k) {
            const auto [t0, p0] = s.cuts[last];
            const auto [t1, p1] = s.cuts[k];
            const size_t a = root(p0), b = root(p1);
            const Fragment f{i, t0, t1};
            if (t1 <= t0) {
                last = k;
                continue;
            }
            if (a == b) { // un sommet élargi, ou une vraie boucle
                const Cubic c = curve(f);
                if (std::all_of(c.begin(), c.end(), [&](P p) { return len(p - points_[a]) <= 8 * eps_; })) {
                    last = k;
                    continue;
                }
            }
            last = k;
            auto& same = between[std::minmax(a, b)];
            const auto twin = std::find_if(same.begin(), same.end(), [&](size_t e) { return sameCourse(f, edges_[e].members.front().f); });
            if (twin == same.end()) {
                same.push_back(edges_.size());
                edges_.push_back({a, b, {{f, false}}});
                continue;
            }
            Edge& e = edges_[*twin];
            // Même sens que l'arête ? Une boucle se juge à son départ
            const bool reversed = a != b ? e.from != a
                : dot(at(curve(f), 0.25) - at(curve(f), 0.75), at(curve(e.members.front().f), 0.25) - at(curve(e.members.front().f), 0.75)) < 0;
            e.members.push_back({f, reversed});
        }
    }
}

// 1 : l'intérieur est à gauche (sens de pathOutline), -1 : à droite, 0 : l'arête ne sépare rien
std::optional<int> Cutter::keptSide(const Edge& e)
{
    const Fragment& own = e.members.front().f;
    const Cubic& c = segs_[own.seg].c;
    const double still = 1e-6 * (len(c[1] - c[0]) + len(c[2] - c[1]) + len(c[3] - c[2]));
    for (double u : {0.5, 0.37, 0.71, 0.13}) {
        const double tm = std::lerp(own.t0, own.t1, u);
        const P m = at(c, tm), d = slope(c, tm);
        if (len(d) <= still) continue; // un rebroussement : pas de direction
        // Le rayon part vers les x (ou les y) croissants, en travers de l'arête
        const bool swap = std::abs(d.x) > std::abs(d.y);
        double P::*along = swap ? &P::y : &P::x;
        double P::*across = swap ? &P::x : &P::y;
        std::fill(winding_.begin(), winding_.end(), 0);
        bool sure = true;
        for (const Piece& q : pieces_) {
            const double y0 = q.c[0].*across, y1 = q.c[3].*across;
            if ((y0 > m.*across) == (y1 > m.*across)) continue;
            const double lo = std::min(q.c[0].*along, q.c[3].*along), hi = std::max(q.c[0].*along, q.c[3].*along);
            if (hi < m.*along - 8 * eps_) continue;
            const int dir = y1 > y0 ? 1 : -1;
            if (lo <= m.*along + 8 * eps_) {
                const double t = reach(q.c, across, m.*across), x = at(q.c, t).*along, ts = q.param(t);
                if (std::abs(x - m.*along) <= 8 * eps_ && std::any_of(e.members.begin(), e.members.end(), [&](const Member& f) {
                        if (f.f.seg != q.seg || ts < f.f.t0 - 1e-9 || ts > f.f.t1 + 1e-9) return false;
                        // Près d'un rebroussement, l'autre branche de la même courbe est voisine, mais compte
                        return &f != &e.members.front() || std::abs(ts - tm) < 1e-7;
                    })) continue; // l'arête elle-même
                if (std::abs(x - m.*along) <= 64 * margin_) {
                    sure = false;
                    break;
                }
                if (x < m.*along) continue;
            }
            winding_[segs_[q.seg].sub] += dir;
        }
        if (!sure) continue;
        const bool beyond = pathInterior(path_, winding_);
        const int dir = d.*across > 0 ? 1 : -1;
        for (const Member& f : e.members) winding_[segs_[f.f.seg].sub] += f.reversed ? -dir : dir;
        const bool before = pathInterior(path_, winding_);
        if (beyond == before) return 0;
        // En allant vers les y croissants, la gauche est du côté des x décroissants ; l'inverse quand les axes sont échangés
        const bool leftIsBefore = (dir > 0) != swap;
        return (leftIsBefore ? before : beyond) ? 1 : -1;
    }
    return std::nullopt;
}

std::optional<Path> Cutter::trace()
{
    // Une arête gardée, parcourue avec l'intérieur à gauche
    struct Way {
        size_t from, to;
        const Edge* edge;
        bool reversed;
        bool used = false;
    };
    std::vector<Way> ways;
    winding_.assign(path_.subpaths.size(), 0);
    for (const Edge& e : edges_) {
        const auto side = keptSide(e);
        if (!side) return std::nullopt;
        if (*side == 0) continue;
        if (*side > 0) ways.push_back({e.from, e.to, &e, false});
        else ways.push_back({e.to, e.from, &e, true});
    }
    std::map<size_t, std::pair<std::vector<size_t>, std::vector<size_t>>> stars; // départs, arrivées
    for (size_t i = 0; i < ways.size(); ++i) {
        stars[ways[i].from].first.push_back(i);
        stars[ways[i].to].second.push_back(i);
    }
    const auto shape = [&](const Way& w, bool fromEnd) {
        Cubic c = curve(w.edge->members.front().f);
        if (w.reversed != fromEnd) std::reverse(c.begin(), c.end());
        return c;
    };
    std::vector<size_t> next(ways.size());
    for (const auto& [v, star] : stars) {
        const auto& [outs, ins] = star;
        if (outs.size() != ins.size()) return std::nullopt;
        if (outs.size() == 1) {
            next[ins[0]] = outs[0];
            continue;
        }
        // Les directions se comparent à une même distance du sommet : deux courbes tangentes n'y sont plus confondues
        std::vector<Cubic> arms;
        for (size_t i : outs) arms.push_back(shape(ways[i], false));
        for (size_t i : ins) arms.push_back(shape(ways[i], true));
        double radius = std::numeric_limits<double>::infinity();
        for (const Cubic& c : arms) {
            double far = 0;
            for (int i = 1; i <= 16; ++i) far = std::max(far, len(at(c, i / 16.0) - points_[v]));
            radius = std::min(radius, far * 0.3);
        }
        std::vector<double> angle;
        for (const Cubic& c : arms) {
            double lo = 0, hi = 1;
            for (int i = 1; i <= 64; ++i)
                if (len(at(c, i / 64.0) - points_[v]) >= radius) {
                    hi = i / 64.0;
                    lo = (i - 1) / 64.0;
                    break;
                }
            for (int i = 0; i < 50; ++i) {
                const double m = (lo + hi) / 2;
                (len(at(c, m) - points_[v]) >= radius ? hi : lo) = m;
            }
            const P d = at(c, hi) - points_[v];
            angle.push_back(std::atan2(d.y, d.x));
        }
        // Autour du sommet, une arrivée et son départ entourent un secteur intérieur : départs et arrivées alternent
        std::vector<size_t> turn(arms.size());
        std::iota(turn.begin(), turn.end(), size_t{0});
        std::sort(turn.begin(), turn.end(), [&](size_t a, size_t b) { return angle[a] < angle[b]; });
        for (size_t i = 0; i < turn.size(); ++i) {
            const size_t a = turn[i], b = turn[(i + 1) % turn.size()];
            if ((a < outs.size()) == (b < outs.size())) return std::nullopt;
            if (b >= outs.size()) next[ins[b - outs.size()]] = outs[a];
        }
    }

    struct Run {
        Fragment f;
        bool reversed;
        size_t from, to;
    };
    std::vector<std::pair<double, Subpath>> rings;
    const size_t knotCount = knots_.size();
    for (size_t first = 0; first < ways.size(); ++first) {
        if (ways[first].used) continue;
        std::vector<size_t> loop;
        for (size_t i = first; !ways[i].used; i = next[i]) {
            ways[i].used = true;
            loop.push_back(i);
        }
        if (next[loop.back()] != first) return std::nullopt;
        // Aux points de passage d'une autre courbe, le segment d'origine reprend d'un seul tenant
        const auto follows = [&](const Run& r, const Member& m, bool reversed) {
            return m.f.seg == r.f.seg && reversed == r.reversed && (reversed ? m.f.t1 == r.f.t0 : m.f.t0 == r.f.t1);
        };
        const auto runOf = [&](size_t i, const Member& m) { return Run{m.f, m.reversed != ways[i].reversed, ways[i].from, ways[i].to}; };
        std::vector<Run> runs;
        for (size_t i : loop) {
            const auto& members = ways[i].edge->members;
            const auto on = runs.empty() ? members.end() : std::find_if(members.begin(), members.end(), [&](const Member& m) {
                return follows(runs.back(), m, m.reversed != ways[i].reversed);
            });
            if (on == members.end()) {
                runs.push_back(runOf(i, members.front()));
                continue;
            }
            (runs.back().reversed ? runs.back().f.t0 : runs.back().f.t1) = runs.back().reversed ? on->f.t0 : on->f.t1;
            runs.back().to = ways[i].to;
        }
        if (runs.size() > 1) {
            const Run z = runs.back();
            Run& a = runs.front();
            if (follows(z, {a.f, false}, a.reversed)) {
                (a.reversed ? a.f.t1 : a.f.t0) = z.reversed ? z.f.t1 : z.f.t0;
                a.from = z.from;
                runs.pop_back();
            }
        }
        double twice = 0, length = 0;
        for (const Run& r : runs) {
            const Cubic c = curve(r.f);
            twice += (r.reversed ? -1 : 1) * sweptTwice(c, points_[ways[first].from]);
            length += len(c[1] - c[0]) + len(c[2] - c[1]) + len(c[3] - c[2]);
        }
        if (std::abs(twice) <= 4 * eps_ * length) continue; // une lamelle plus fine qu'un sommet
        // Le contour garde le sens d'origine s'il a été parcouru en entier à l'envers, et commence au premier nœud d'origine
        if (std::all_of(runs.begin(), runs.end(), [](const Run& r) { return r.reversed; })) {
            std::reverse(runs.begin(), runs.end());
            for (Run& r : runs) {
                r.reversed = false;
                std::swap(r.from, r.to);
            }
        }
        std::rotate(runs.begin(), std::min_element(runs.begin(), runs.end(), [](const Run& a, const Run& b) { return a.from < b.from; }), runs.end());
        Subpath ring;
        ring.closed = true;
        ring.op = twice < 0 ? PathOp::Subtract : PathOp::Combine;
        const size_t n = runs.size();
        for (const Run& r : runs) {
            const P p = points_[r.from];
            ring.knots.push_back(Knot::corner(p.x, p.y));
        }
        for (size_t i = 0; i < n; ++i) {
            const Run& r = runs[i];
            const Segment& s = segs_[r.f.seg];
            Knot &a = ring.knots[i], &z = ring.knots[(i + 1) % n];
            if (!s.line) {
                Cubic c = curve(r.f);
                if (r.f.t0 == 0 && r.f.t1 == 1) c = s.c;
                if (r.reversed) std::reverse(c.begin(), c.end());
                const auto handle = [](P h, P end, P anchor) { return end == anchor ? h : h + (anchor - end); };
                a.out = handle(c[1], c[0], a.anchor);
                z.in = handle(c[2], c[3], z.anchor);
            }
            // Point lisse d'origine, entre ses deux segments d'origine
            const Run& before = runs[(i + n - 1) % n];
            const Segment& arriving = segs_[before.f.seg];
            const size_t end = before.reversed ? arriving.from : arriving.to, start = r.reversed ? s.to : s.from;
            const bool whole = (before.reversed ? before.f.t0 == 0 : before.f.t1 == 1) && (r.reversed ? r.f.t1 == 1 : r.f.t0 == 0);
            if (whole && end == start && start < knotCount) a.smooth = path_.subpaths[knots_[start].first].knots[knots_[start].second].smooth;
        }
        rings.emplace_back(std::abs(twice), std::move(ring));
    }
    // Un trou après son enveloppe, puis les îlots dans le trou
    std::stable_sort(rings.begin(), rings.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    Path out;
    for (auto& ring : rings) out.subpaths.push_back(std::move(ring.second));
    return out;
}

// Contrôle du résultat : même remplissage que le tracé de départ, à une taille fixe
bool Cutter::sameFill(const Path& out) const
{
    const auto b = path_.controlBounds();
    constexpr int side = 384;
    const double k = side / std::max((*b)[2] - (*b)[0], (*b)[3] - (*b)[1]);
    const Rect r{0, 0, std::max(1, static_cast<int>(std::ceil(((*b)[2] - (*b)[0]) * k))), std::max(1, static_cast<int>(std::ceil(((*b)[3] - (*b)[1]) * k)))};
    const auto cover = [&](Path p) {
        mapPath(p, [&](double x, double y) { return std::pair{(x - (*b)[0]) * k, (y - (*b)[1]) * k}; });
        return pathCoverage(p, r);
    };
    const auto before = cover(path_), after = cover(out);
    for (size_t i = 0; i < before.size(); ++i)
        if (std::abs(before[i] - after[i]) > 0.3f) return false;
    return true;
}

std::optional<Path> Cutter::run()
{
    if (!load() || !meetAll()) return std::nullopt;
    joinPoints();
    buildEdges();
    auto out = trace();
    if (out && !sameFill(*out)) return std::nullopt;
    return out;
}

} // namespace

std::optional<Path> cutCurves(const Path& path)
{
    // Des courbes presque confondues peuvent tomber à la limite : une autre distance les sépare ou les réunit. La plus
    // grande reste sous un cent-millième du tracé quand il est au bord du document
    for (double scale : {1.0, 1.0 / 16, 8.0, 1.0 / 2, 4.0, 12.0, 32.0})
        if (auto out = Cutter(path, scale).run()) return out;
    return std::nullopt;
}

} // namespace img

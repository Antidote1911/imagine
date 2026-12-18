#include "pathcorners.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>
#include <tuple>

namespace img {
namespace {

// PhotoCraft, vector/corners.rs : conserver les courbes de Bézier de part et d'autre du raccord.
using P = PathPoint;
using Cubic = std::array<P, 4>;
constexpr double pi = std::numbers::pi;
constexpr int samples = 32;

P operator+(P a, P b) { return {a.x + b.x, a.y + b.y}; }
P operator-(P a, P b) { return {a.x - b.x, a.y - b.y}; }
P operator*(P a, double s) { return {a.x * s, a.y * s}; }
double norm(P a) { return std::hypot(a.x, a.y); }
double cross(P a, P b) { return a.x * b.y - a.y * b.x; }
double angle(P a, P b) { return std::acos(std::clamp(a.x * b.x + a.y * b.y, -1., 1.)); }
P lerp(P a, P b, double t) { return a + (b - a) * t; }
Cubic reverse(const Cubic& c) { return {c[3], c[2], c[1], c[0]}; }
bool straight(const Cubic& c) { return c[0] == c[1] && c[2] == c[3]; }

std::optional<P> direction(const Cubic& c)
{
    for (size_t i = 1; i < c.size(); ++i) {
        const P d = c[i] - c[0];
        const double n = norm(d);
        if (n > 1e-9 && std::isfinite(n)) return d * (1 / n);
    }
    return {};
}

std::pair<Cubic, Cubic> split(const Cubic& c, double t)
{
    const P a = lerp(c[0], c[1], t), b = lerp(c[1], c[2], t), e = lerp(c[2], c[3], t);
    const P d = lerp(a, b, t), f = lerp(b, e, t), m = lerp(d, f, t);
    return {{c[0], a, d, m}, {m, f, e, c[3]}};
}

Cubic trim(const Cubic& c, double start, double end)
{
    if (straight(c)) {
        const P p = start > 0 ? lerp(c[0], c[3], start) : c[0], q = end < 1 ? lerp(c[0], c[3], end) : c[3];
        return {p, p, q, q};
    }
    const Cubic rest = start > 0 ? split(c, start).second : c;
    if (end >= 1 || 1 - start <= 1e-12) return rest;
    return split(rest, std::clamp((end - start) / (1 - start), 0., 1.)).first;
}

P at(const Cubic& c, double t)
{
    return straight(c) ? lerp(c[0], c[3], t) : split(c, t).first[3];
}

// Même mesure par cordes pour la longueur et pour le paramètre à une distance donnée.
struct Measure {
    double length = 0;
    std::array<double, samples + 1> distances{};
    bool line;
    explicit Measure(const Cubic& c) : line(straight(c))
    {
        if (line) {
            length = norm(c[3] - c[0]);
            return;
        }
        P last = c[0];
        for (int i = 1; i <= samples; ++i) {
            const P p = at(c, double(i) / samples);
            length += norm(p - last);
            distances[i] = length;
            last = p;
        }
    }
    double parameter(double d) const
    {
        if (line) return std::clamp(d / length, 0., 1.);
        for (int i = 1; i <= samples; ++i)
            if (distances[i] >= d) {
                const double step = distances[i] - distances[i - 1];
                return (i - 1 + (step > 0 ? (d - distances[i - 1]) / step : 0)) / samples;
            }
        return 1.;
    }
};

struct Cut {
    double back, ahead; // paramètres en partant du sommet, de chaque côté
    P centre{};
    double turn = 0; // ±1 si un cercle tangent a été trouvé
};

// Pour une courbe, les deux normales intérieures, prolongées du rayon, doivent arriver au même centre.
// Résoudre les deux paramètres par la méthode de Newton, en partant des tangentes au sommet.
std::optional<Cut> solve(const Cubic& back, const Cubic& ahead, double radius, double turn, Cut start)
{
    const auto centre = [](const Cubic& c, double t, double offset) -> std::optional<P> {
        const auto [head, tail] = split(c, std::clamp(t, 0., 1.));
        auto dir = direction(tail);
        if (!dir) {
            dir = direction(reverse(head));
            if (!dir) return {};
            offset = -offset;
        }
        return at(c, t) + P{-dir->y, dir->x} * offset;
    };
    const auto gap = [&](double u, double v) -> std::optional<P> {
        const auto p = centre(back, u, -turn * radius), q = centre(ahead, v, turn * radius);
        if (!p || !q) return {};
        return *p - *q;
    };
    double u = start.back, v = start.ahead;
    constexpr double h = 1e-7;
    for (int i = 0; i < 40; ++i) {
        const auto f = gap(u, v);
        if (!f) break;
        if (norm(*f) < h * std::max(radius, 1.)) {
            if (!(u > 0 && u < 1 && v > 0 && v < 1)) break;
            return Cut{u, v, *centre(ahead, v, turn * radius), turn};
        }
        const auto fu = gap(u + h, v), fv = gap(u, v + h);
        if (!fu || !fv) break;
        const P x = (*fu - *f) * (1 / h), y = (*fv - *f) * (1 / h);
        const double det = cross(x, y);
        if (!std::isfinite(det) || std::abs(det) < 1e-12) break;
        u = std::clamp(u - cross(*f, y) / det, 1e-9, 1 - 1e-9);
        v = std::clamp(v - cross(x, *f) / det, 1e-9, 1 - 1e-9);
    }
    return {};
}

std::optional<Cut> corner(const Cubic& back, const Cubic& ahead, double radius)
{
    const auto u = direction(back), v = direction(ahead);
    if (!u || !v) return {};
    const double half = angle(*u, *v) / 2;
    if (!(half >= 1e-6 && half <= pi / 2 - 1e-6)) return {};
    const Measure a(back), b(ahead);
    // Chaque angle prend au plus la moitié de chaque côté, même si les deux sommets sont arrondis.
    const double cap = std::min(a.length, b.length) * .5 * std::tan(half);
    const double distance = std::min(radius, cap) / std::tan(half);
    if (!(distance > 1e-9 && std::isfinite(distance))) return {};
    const Cut initial{a.parameter(distance), b.parameter(distance)};
    if ((a.line && b.line) || cap < radius * (1 - 1e-9)) return initial;
    const auto arc = solve(back, ahead, radius, cross(*u, *v) < 0 ? 1 : -1, initial);
    if (arc && Measure(trim(back, 0, arc->back)).length <= a.length / 2 + 1e-9 &&
        Measure(trim(ahead, 0, arc->ahead)).length <= b.length / 2 + 1e-9)
        return arc;
    return initial;
}

// Les tangentes se coupent à des distances s et q des extrémités. À un angle symétrique, les
// deux poignées mesurent 4/3 tan(balayage/4) fois le rayon.
std::pair<P, P> handles(P a, P b, P back, P ahead)
{
    const P da = back * -1, db = ahead * -1, chord = b - a;
    const double det = cross(da, db), sweep = angle(da, ahead);
    double ha = norm(chord) / 3, hb = ha;
    if (std::abs(det) > 1e-12 && sweep > 1e-9 && sweep < pi - 1e-9) {
        const double s = cross(chord, db) / det, q = cross(chord, da) / det;
        if (s > 0 && q > 0) {
            const double k = 4. / 3 * std::tan(sweep / 4) / std::tan(sweep / 2);
            ha = s * k;
            hb = q * k;
        }
    }
    return {a + da * ha, b + db * hb};
}

// Au-delà d'un demi-tour, tracer le cercle par arcs d'un quart de tour au plus.
bool majorArc(const Cut& cut, Knot& from, Knot& to, std::vector<Knot>& knots)
{
    if (!cut.turn) return false;
    const P a = from.anchor - cut.centre, b = to.anchor - cut.centre;
    const double radius = norm(a), start = std::atan2(a.y, a.x);
    double sweep = (std::atan2(b.y, b.x) - start) * cut.turn;
    if (sweep < 0) sweep += 2 * pi;
    if (!(sweep >= pi - 1e-9 && radius > 1e-9 && std::isfinite(radius))) return false;
    const int count = static_cast<int>(std::ceil(sweep / (pi / 2)));
    const double step = cut.turn * sweep / count, handle = 4. / 3 * std::tan(step / 4) * radius;
    const auto dir = [](double t) -> P { return {-std::sin(t), std::cos(t)}; };
    from.out = from.anchor + dir(start) * handle;
    knots.push_back(from);
    for (int j = 1; j < count; ++j) {
        const double t = start + step * j;
        const P anchor = cut.centre + P{std::cos(t), std::sin(t)} * radius, h = dir(t) * handle;
        knots.push_back({anchor, anchor - h, anchor + h, true});
    }
    to.in = to.anchor - dir(start + step * count) * handle;
    return true;
}

size_t roundSubpath(Subpath& sp, double radius)
{
    const size_t n = sp.knots.size();
    if (n < 2 || (!sp.closed && n < 3)) return 0;
    const size_t m = sp.closed ? n : n - 1;
    std::vector<Cubic> segments(m);
    for (size_t i = 0; i < m; ++i) {
        const Knot& a = sp.knots[i];
        const Knot& b = sp.knots[(i + 1) % n];
        segments[i] = {a.anchor, a.out, b.in, b.anchor};
    }
    std::vector<std::optional<Cut>> cuts(n);
    size_t count = 0;
    for (size_t i = sp.closed ? 0 : 1; i < m; ++i) {
        if (sp.knots[i].smooth) continue;
        cuts[i] = corner(reverse(segments[(i + m - 1) % m]), segments[i], radius);
        count += cuts[i].has_value();
    }
    if (!count) return 0;
    std::vector<Cubic> kept(m);
    std::vector<bool> collapsed(m);
    for (size_t i = 0; i < m; ++i) {
        const auto& left = cuts[i];
        const auto& right = cuts[(i + 1) % n];
        const double start = left ? left->ahead : 0, end = right ? 1 - right->back : 1;
        kept[i] = trim(segments[i], start, std::max(start, end));
        // Une boucle dont seuls les deux bouts coïncident doit rester entière.
        collapsed[i] = left && right && std::ranges::all_of(kept[i], [&](P p) { return norm(p - kept[i][0]) < 1e-6; });
    }
    std::vector<Knot> knots;
    knots.reserve(n + count);
    for (size_t i = 0; i < n; ++i) {
        const size_t prev = (i + m - 1) % m;
        if (!cuts[i]) {
            Knot k = sp.knots[i];
            if (sp.closed || i) k.in = kept[prev][2];
            if (i < m) k.out = kept[i][1];
            knots.push_back(k);
            continue;
        }
        const Cut& cut = *cuts[i];
        const Cubic& inc = kept[prev];
        const Cubic& out = kept[i];
        Knot from{inc[3], inc[2], inc[3]}, to{out[0], out[0], out[1]};
        const auto back = direction(reverse(trim(segments[prev], 0, std::max(1 - cut.back, cuts[prev] ? cuts[prev]->ahead : 0.))));
        const auto ahead = direction(trim(segments[i], cut.ahead, 1));
        if (back && ahead) std::tie(from.out, to.in) = handles(from.anchor, to.anchor, *back, *ahead);
        const size_t start = knots.size();
        if (!majorArc(cut, from, to, knots)) knots.push_back(from);
        if (i && collapsed[prev]) {
            knots[start - 1].out = knots[start].out;
            knots.erase(knots.begin() + static_cast<std::ptrdiff_t>(start));
        }
        knots.push_back(to);
    }
    if (sp.closed && collapsed.back() && knots.size() > 1) {
        knots.front().in = knots.back().in;
        knots.pop_back();
    }
    sp.knots = std::move(knots);
    return count;
}

} // namespace

size_t roundPathCorners(Path& path, double radius)
{
    if (!(radius > 0)) return 0;
    size_t count = 0;
    for (auto& sp : path.subpaths) count += roundSubpath(sp, radius);
    return count;
}

} // namespace img

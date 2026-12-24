// Contours des courbes, des composés et des formes paramétriques d'Affinity (craft-libs crates/affinity : geometry.rs, shapes.rs).
// Le fichier garde les paramètres et le cadre d'une forme, jamais son contour. Les formules des rectangles, polygones, étoiles,
// secteurs, triangles et trapèzes sont celles de craft-libs, ajustées sur les vignettes de documents publics ; celles du nuage,
// du cœur, de l'engrenage, des bulles, de la flèche, de l'étoile double, de la goutte, du croissant, du segment, de l'étoile
// carrée et des coins de courbe sont ajustées sur les exports d'Affinity 3.1 des documents satoshoe-dev/affinity-samples (CC0).
#include "affinitymodel.h"

#include "translate.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace img::affinity {

namespace {

constexpr double kPi = std::numbers::pi, kTau = 2 * kPi, kHalfPi = kPi / 2;
constexpr double kKappa = 0.5522847498307934; // tangente d'un quart de cercle de rayon 1
constexpr size_t kMaxCurveNodes = 4'000'000;
constexpr size_t kMaxOutlineDepth = 128, kMaxOutlineVisits = 100'000;
constexpr double kMaxSides = 10'000;

using Segment = std::array<Point, 3>;

Segment line(Point p) { return {p, p, p}; }
double floorMod(double v, double m)
{
    const double r = std::fmod(v, m);
    return r < 0 ? r + m : r;
}

Contour polygon(const std::vector<Point>& pts)
{
    Contour c;
    c.closed = true;
    if (pts.empty()) return c;
    c.start = pts.front();
    for (size_t i = 1; i < pts.size(); ++i) c.segments.push_back(line(pts[i]));
    return c;
}

Contour ellipse(double cx, double cy, double rx, double ry)
{
    const double kx = kKappa * rx, ky = kKappa * ry;
    return {{cx + rx, cy},
            {{Point{cx + rx, cy + ky}, {cx + kx, cy + ry}, {cx, cy + ry}},
             {Point{cx - kx, cy + ry}, {cx - rx, cy + ky}, {cx - rx, cy}},
             {Point{cx - rx, cy - ky}, {cx - kx, cy - ry}, {cx, cy - ry}},
             {Point{cx + kx, cy - ry}, {cx + rx, cy - ky}, {cx + rx, cy}}},
            true};
}

// Arc d'ellipse de a0 à a1 (radians, y vers le haut comme les angles d'Affinity), par quarts de tour au plus
void arc(double cx, double cy, double rx, double ry, double a0, double a1, std::vector<Segment>& out)
{
    const int n = static_cast<int>(std::clamp(std::ceil(std::abs(a1 - a0) / kHalfPi), 1.0, 8.0));
    const double step = (a1 - a0) / n, k = 4.0 / 3 * std::tan(step / 4);
    for (int i = 0; i < n; ++i) {
        const double s = a0 + step * i, e = a0 + step * (i + 1);
        const Point ps{cx + rx * std::cos(s), cy - ry * std::sin(s)}, pe{cx + rx * std::cos(e), cy - ry * std::sin(e)};
        const Point ds{-rx * std::sin(s), -ry * std::cos(s)}, de{-rx * std::sin(e), -ry * std::cos(e)};
        out.push_back({Point{ps.x + k * ds.x, ps.y + k * ds.y}, {pe.x - k * de.x, pe.y - k * de.y}, pe});
    }
}

struct Corner {
    double rx = 0, ry = 0;
    bool straight = false;
};

// Rectangle aux coins arrondis ou coupés (haut gauche, haut droit, bas droit, bas gauche) ; deux rayons qui ne tiennent
// pas le long d'un côté rétrécissent ensemble
Contour corneredRect(const Box& b, const std::array<Corner, 4>& c)
{
    const auto fit = [](double r, double pair, double side) { return pair > side ? side * (r / pair) : r; };
    const double w = b.x1 - b.x0, h = b.y1 - b.y0;
    const std::array<double, 4> rx{fit(c[0].rx, c[0].rx + c[1].rx, w), fit(c[1].rx, c[0].rx + c[1].rx, w), fit(c[2].rx, c[3].rx + c[2].rx, w), fit(c[3].rx, c[3].rx + c[2].rx, w)},
        ry{fit(c[0].ry, c[0].ry + c[3].ry, h), fit(c[1].ry, c[1].ry + c[2].ry, h), fit(c[2].ry, c[1].ry + c[2].ry, h), fit(c[3].ry, c[0].ry + c[3].ry, h)};
    const auto k = [](double r) { return (1 - kKappa) * r; };
    const std::array<std::array<Point, 4>, 4> arcs{{{Point{b.x1 - rx[1], b.y0}, {b.x1 - k(rx[1]), b.y0}, {b.x1, b.y0 + k(ry[1])}, {b.x1, b.y0 + ry[1]}},
                                                    {Point{b.x1, b.y1 - ry[2]}, {b.x1, b.y1 - k(ry[2])}, {b.x1 - k(rx[2]), b.y1}, {b.x1 - rx[2], b.y1}},
                                                    {Point{b.x0 + rx[3], b.y1}, {b.x0 + k(rx[3]), b.y1}, {b.x0, b.y1 - k(ry[3])}, {b.x0, b.y1 - ry[3]}},
                                                    {Point{b.x0, b.y0 + ry[0]}, {b.x0, b.y0 + k(ry[0])}, {b.x0 + k(rx[0]), b.y0}, {b.x0 + rx[0], b.y0}}}};
    Contour out{{b.x0 + rx[0], b.y0}, {}, true};
    for (size_t i = 0; i < 4; ++i) {
        const auto& [s, c1, c2, e] = arcs[i];
        out.segments.push_back(line(s));
        if (s != e) out.segments.push_back(c[(i + 1) % 4].straight ? line(e) : Segment{c1, c2, e});
    }
    return out;
}

// Les paramètres d'une forme : le dernier champ de chaque étiquette
struct Params {
    const Stream& s;
    ObjId id;
    std::optional<double> number(Tag t) const
    {
        const Value* v = s.lastField(id, t);
        if (!v) return std::nullopt;
        if (const auto* d = v->as<double>()) return std::isfinite(*d) ? std::optional(*d) : std::nullopt;
        if (const auto* u = v->as<uint64_t>()) return static_cast<double>(*u);
        if (const auto* i = v->as<int64_t>()) return static_cast<double>(*i);
        return std::nullopt;
    }
    double operator()(Tag t, double fallback) const { return number(t).value_or(fallback); }
    double in(Tag t, double fallback, double lo, double hi) const { return std::clamp((*this)(t, fallback), lo, hi); }
    int sides(Tag t, double fallback) const { return static_cast<int>(std::clamp(std::round((*this)(t, fallback)), 3.0, kMaxSides)); }
    std::optional<int> choice(Tag t) const
    {
        const Value* v = s.lastField(id, t);
        const auto* e = v ? v->as<Value::Enum>() : nullptr;
        return e ? std::optional<int>(e->id) : std::nullopt;
    }
    std::optional<bool> flag(Tag t) const
    {
        const Value* v = s.lastField(id, t);
        const bool* b = v ? v->as<bool>() : nullptr;
        return b ? std::optional(*b) : std::nullopt;
    }
};

Contour roundedRect(Reader& r, const Params& p, const Box& b, const Matrix& world, bool plain)
{
    // Les coins suivent le premier (haut gauche), sauf déverrouillés : chacun a alors son rayon et sa sorte.
    // Sans sortes de coins, un rectangle (plain) est à angles droits et une bulle a des coins ronds
    const Value* types = r.s.lastField(p.id, tag("CTyp"));
    const Value* radii = r.s.lastField(p.id, tag("ShCR"));
    const auto* t = types ? types->as<Value::Array>() : nullptr;
    const auto* f = radii ? radii->as<Value::Floats>() : nullptr;
    const bool locked = p.flag(tag("Lock")) != false;
    std::array<double, 4> size{};
    std::array<int, 4> kind{-1, -1, -1, -1};
    bool any = false, odd = false;
    for (size_t i = 0; i < 4; ++i) {
        const size_t from = locked ? 0 : i;
        if (f && from < f->size() && std::isfinite((*f)[from]) && (*f)[from] > 0) size[i] = (*f)[from];
        if (t && from < t->size())
            if (const auto* e = (*t)[from].as<Value::Enum>()) kind[i] = e->id;
        any |= size[i] != 0;
        odd |= size[i] > 0 && kind[i] > 0 && kind[i] != 1 && kind[i] != 4;
    }
    if (((!t || t->empty()) && plain) || !any) return rectangle(b.x0, b.y0, b.x1, b.y1);
    if (odd) r.warn("rectangles aux coins concaves ou d'une autre sorte (importés avec des coins arrondis)");
    const bool absolute = p.flag(tag("AbSz")) == true;
    const double sx = std::hypot(world.a, world.b), sy = std::hypot(world.c, world.d), side = std::min(b.x1 - b.x0, b.y1 - b.y0);
    std::array<Corner, 4> corners;
    for (size_t i = 0; i < 4; ++i) {
        corners[i].straight = kind[i] == 1;
        // Un rayon absolu est en pixels du document, quelle que soit l'échelle du calque
        if (!absolute) corners[i].rx = corners[i].ry = size[i] * side;
        else if (sx > 0 && sy > 0) corners[i].rx = size[i] / sx, corners[i].ry = size[i] / sy;
    }
    return corneredRect(b, corners);
}

Contour pie(double cx, double cy, double rx, double ry, double a0, double a1, double inner)
{
    Contour c{{cx + rx * std::cos(a0), cy - ry * std::sin(a0)}, {}, true};
    arc(cx, cy, rx, ry, a0, a1, c.segments);
    if (inner > 0) {
        c.segments.push_back(line({cx + inner * rx * std::cos(a1), cy - inner * ry * std::sin(a1)}));
        arc(cx, cy, inner * rx, inner * ry, a1, a0, c.segments);
    } else {
        c.segments.push_back(line({cx, cy}));
    }
    return c;
}

// Des bulles en demi-ellipses, posées sur une ellipse de rayon « IRad »
Contour cloud(double cx, double cy, double rx, double ry, int bubbles, double inner)
{
    const double half = kPi / bubbles, side = inner * std::sin(half), foot = inner * std::cos(half), rise = 1 - foot;
    const auto at = [&](double a, double u, double v) {
        const double c = std::cos(a), s = std::sin(a);
        return Point{cx + rx * (u * c - v * s), cy + ry * (u * s + v * c)};
    };
    Contour out{at(-kHalfPi, foot, -side), {}, true};
    for (int i = 0; i < bubbles; ++i) {
        const double a = -kHalfPi + kTau * i / bubbles;
        out.segments.push_back({at(a, foot + kKappa * rise, -side), at(a, 1, -kKappa * side), at(a, 1, 0)});
        out.segments.push_back({at(a, 1, kKappa * side), at(a, foot + kKappa * rise, side), at(a, foot, side)});
    }
    return out;
}

Contour heart(const Box& b, double dip)
{
    const auto p = [&](double x, double y) { return Point{b.x0 + x * (b.x1 - b.x0), b.y0 + y * (b.y1 - b.y0)}; };
    const Point top = p(0.5, dip), low = p(0.5, 1);
    return {top,
            {{p(0.63, dip - 0.26), p(1, 0), p(1, 0.31)}, {p(1, 0.626), p(0.743, 0.845), low}, {p(0.257, 0.845), p(0, 0.626), p(0, 0.31)}, {p(0, 0), p(0.37, dip - 0.26), top}},
            true};
}

// Des dents plus larges à la base qu'au bout ; « Curv » bombe leurs flancs
void cogOutline(const Params& p, double cx, double cy, double rx, double ry, Outline& out)
{
    const int teeth = p.sides(tag("Teth"), 12);
    const double root = p.in(tag("IRad"), 0.8, 0.05, 1), step = kTau / teeth;
    const double tip = p.in(tag("TtSz"), 0.3, 0, 1) * step / 2, base = std::max(tip, (1 - p.in(tag("NtSz"), 0.45, 0, 1)) * step / 2);
    const double curve = p.in(tag("Curv"), 0.5, 0, 1), middle = (tip + base) / 2, flank = root + (1 - root) * (0.5 + 0.2 * curve);
    const auto on = [&](double a, double f) { return Point{cx + f * rx * std::cos(a), cy + f * ry * std::sin(a)}; };
    const auto side = [&](Point from, Point control, Point to) {
        const auto third = [](Point a, Point c) { return Point{a.x + (c.x - a.x) * 2 / 3, a.y + (c.y - a.y) * 2 / 3}; };
        return Segment{third(from, control), third(to, control), to};
    };
    Contour c{on(-kHalfPi - base, root), {}, true};
    for (int i = 0; i < teeth; ++i) {
        const double a = -kHalfPi + step * i;
        c.segments.push_back(side(on(a - base, root), on(a - middle, flank), on(a - tip, 1)));
        arc(cx, cy, rx, ry, tip - a, -tip - a, c.segments);
        c.segments.push_back(side(on(a + tip, 1), on(a + middle, flank), on(a + base, root)));
        arc(cx, cy, root * rx, root * ry, -a - base, -a - step + base, c.segments);
    }
    out.contours.push_back(std::move(c));
    if (const double hole = p.in(tag("Hole"), 0.3, 0, 0.9); hole > 0) out.contours.push_back(ellipse(cx, cy, rx * hole, ry * hole));
    out.evenOdd = true;
}

// Une bulle : le corps, puis une queue dont la base est centrée en « TlRP » et le bout en « TlEP »
Contour calloutRect(Reader& r, const Params& p, const Box& b, const Matrix& world)
{
    const double w = b.x1 - b.x0, h = b.y1 - b.y0, bottom = b.y1 - p.in(tag("TlHg"), 0.2, 0, 1) * h, half = p.in(tag("TlWd"), 0.1, 0, 1) * w / 2;
    Contour c = roundedRect(r, p, {b.x0, b.y0, b.x1, bottom}, world, false);
    const double middle = b.x0 + p.in(tag("TlRP"), 0.5, 0, 1) * w, tip = b.x0 + p.in(tag("TlEP"), 0.4, 0, 1) * w;
    // La queue s'insère dans le bord du bas, entre ses deux coins
    Point from = c.start;
    for (size_t i = 0; i < c.segments.size(); ++i) {
        const Point to = c.segments[i][2];
        if (from.y == bottom && to.y == bottom && from.x != to.x) {
            const double left = std::min(from.x, to.x), right = std::max(from.x, to.x);
            const double right_ = std::clamp(middle + half, left, right), left_ = std::clamp(middle - half, left, right);
            const bool leftward = to.x < from.x;
            const std::array<Segment, 3> tail{line({leftward ? right_ : left_, bottom}), line({tip, b.y1}), line({leftward ? left_ : right_, bottom})};
            c.segments.insert(c.segments.begin() + static_cast<std::ptrdiff_t>(i), tail.begin(), tail.end());
            break;
        }
        from = to;
    }
    return c;
}

Contour calloutEllipse(const Params& p, const Box& b)
{
    const double w = b.x1 - b.x0, h = b.y1 - b.y0, bottom = b.y1 - p.in(tag("TlHg"), 0.25, 0, 0.95) * h, half = std::clamp(p(tag("TlAn"), 0.26), 0.0, kPi) / 2;
    const double cx = b.x0 + w / 2, cy = (b.y0 + bottom) / 2, rx = w / 2, ry = (bottom - b.y0) / 2;
    const Point tip{b.x0 + p.in(tag("TlEP"), 0.2, 0, 1) * w, b.y1};
    // La queue sort vers son bout, vu du centre dans le cercle unité (y vers le haut)
    const double a = rx != 0 && ry != 0 ? std::atan2(-(tip.y - cy) / ry, (tip.x - cx) / rx) : -kHalfPi;
    Contour c{{cx + rx * std::cos(a + half), cy - ry * std::sin(a + half)}, {}, true};
    arc(cx, cy, rx, ry, a + half, a + kTau - half, c.segments);
    c.segments.push_back(line(tip));
    return c;
}

// Un bout de flèche, du côté droit : la pointe en x1, le fût de demi-épaisseur t autour de cy
std::vector<Point> arrowHead(Reader& r, int style, double p1, double p2, double x, double y0, double y1, double cy, double t, double inward)
{
    const double h = y1 - y0, length = p1 * h;
    switch (style) {
    case 0: return {{x, cy - t}, {x, cy + t}};
    case 8: return {{x + inward * length, cy - t}, {x + inward * length, y0}, {x, y0}, {x, y1}, {x + inward * length, y1}, {x + inward * length, cy + t}}; // barre
    case 10: { // pointe échancrée : ses ailes reculent de p2
        const double wing = p2 * h, joint = x + inward * (wing + (h != 0 ? length * 2 * t / h : 0));
        return {{joint, cy - t}, {x + inward * (length + wing), y0}, {x + inward * length, y0}, {x, cy}, {x + inward * length, y1}, {x + inward * (length + wing), y1}, {joint, cy + t}};
    }
    default:
        r.warn("bouts de flèche d'une autre sorte (importés comme un triangle)");
        return {{x + inward * length, cy - t}, {x + inward * length, y0}, {x, cy}, {x + inward * length, y1}, {x + inward * length, cy + t}};
    }
}

Contour arrow(Reader& r, const Params& p, const Box& b)
{
    const double h = b.y1 - b.y0, cy = (b.y0 + b.y1) / 2, t = p.in(tag("Thck"), 0.35, 0, 1) * h / 2;
    std::vector<Point> right = arrowHead(r, p.choice(tag("RSty")).value_or(1), p.in(tag("RPr1"), 0.6, 0, 100), p.in(tag("RPr2"), 0.4, 0, 100), b.x1, b.y0, b.y1, cy, t, -1);
    const std::vector<Point> left = arrowHead(r, p.choice(tag("LSty")).value_or(0), p.in(tag("LPr1"), 0.6, 0, 100), p.in(tag("LPr2"), 0.4, 0, 100), b.x0, b.y0, b.y1, cy, t, 1);
    right.insert(right.end(), left.rbegin(), left.rend());
    return polygon(right);
}

Contour tear(const Params& p, const Box& b)
{
    const double w = b.x1 - b.x0, h = b.y1 - b.y0, cx = (b.x0 + b.x1) / 2, r = w / 2, ry = std::min(std::abs(r), std::abs(h) / 2) * (h < 0 ? -1 : 1), cy = b.y1 - ry;
    const Point tip{cx + p.in(tag("Bend"), 0, -1, 1) * r, b.y0};
    Contour c{tip, {{Point{tip.x + w * 0.25, b.y0 + h * 0.25}, {cx + r, cy - h * 0.136}, {cx + r, cy}}}, true};
    arc(cx, cy, r, ry, 0, -kPi, c.segments);
    c.segments.push_back({Point{cx - r, cy - h * 0.136}, {tip.x - w * 0.25, b.y0 + h * 0.25}, tip});
    return c;
}

// Deux arcs de cercle (dans le cercle unité) entre le haut et le bas, de flèches « ArcL » et « ArcR »
Contour crescent(const Params& p, double cx, double cy, double rx, double ry)
{
    const Point top{cx, cy - ry}, bottom{cx, cy + ry};
    Contour c{top, {}, true};
    const auto bow = [&](double sagitta, bool down) {
        if (std::abs(sagitta) < 1e-6) return c.segments.push_back(line(down ? bottom : top));
        // Le cercle passe par les deux pointes et par (sagitta, 0)
        const double s = std::abs(sagitta), radius = (1 + s * s) / (2 * s), half = std::asin(std::min(1.0, 1 / radius)), sign = sagitta < 0 ? -1 : 1;
        const double ox = cx + rx * sign * (s - radius), from = down ? half : -half;
        arc(ox, cy, rx * sign * radius, ry * radius, from, -from, c.segments);
    };
    bow(p.in(tag("ArcL"), -1, -1, 1), true);
    bow(p.in(tag("ArcR"), -0.3, -1, 1), false);
    return c;
}

// Ce que l'ellipse garde entre deux cordes, le long de la direction « Angl » (y vers le haut)
Contour segmentShape(const Params& p, double cx, double cy, double rx, double ry)
{
    const double angle = floorMod(p(tag("Angl"), 0), kTau);
    double lo = p.in(tag("Pos0"), 0.25, 0, 1), hi = p.in(tag("Pos1"), 1, 0, 1);
    if (lo > hi) std::swap(lo, hi);
    const double wide = std::acos(2 * lo - 1), narrow = std::acos(2 * hi - 1); // demi-ouvertures des deux cordes
    const auto on = [&](double a) { return Point{cx + rx * std::cos(a), cy - ry * std::sin(a)}; };
    Contour c{on(angle - wide), {}, true};
    arc(cx, cy, rx, ry, angle - wide, angle - narrow, c.segments);
    if (narrow > 1e-9) c.segments.push_back(line(on(angle + narrow)));
    arc(cx, cy, rx, ry, angle + narrow, angle + wide, c.segments);
    return c;
}

// ---------------------------------------------------------------- courbes

struct Anchor {
    Point p;
    std::optional<Point> in, out;
    size_t record; // rang de sa fiche : les coins vivants y renvoient
};

// Fiches de 18 octets : x, y, une sorte et un rôle (0 ancrage, 1 tangente de sortie du précédent, 2 d'entrée du suivant)
std::optional<std::vector<Anchor>> anchorsOf(const Value::Array& records)
{
    std::vector<Anchor> out;
    std::optional<Point> in;
    for (size_t i = 0; i < records.size(); ++i) {
        const auto* b = records[i].as<Value::Raw>();
        if (!b || b->size() != 18) return std::nullopt;
        Cursor c{{b->data(), b->size()}};
        const Point p{c.f64(), c.f64()};
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) return std::nullopt;
        switch ((*b)[17]) {
        case 0: out.push_back({p, std::exchange(in, std::nullopt), std::nullopt, i}); break;
        case 1:
            if (!out.empty()) out.back().out = p;
            break;
        case 2: in = p; break;
        default: return std::nullopt;
        }
    }
    return out;
}

std::optional<Contour> contourOf(const std::vector<Anchor>& anchors, bool closed, const std::map<size_t, Rounding>& radii)
{
    if (anchors.empty()) return std::nullopt;
    const auto flat = [](const Anchor& a) { return (!a.in || *a.in == a.p) && (!a.out || *a.out == a.p); };
    if (!radii.empty() && std::all_of(anchors.begin(), anchors.end(), flat)) {
        std::vector<std::pair<Point, Rounding>> pts;
        for (const Anchor& a : anchors) {
            const auto r = radii.find(a.record);
            pts.emplace_back(a.p, r == radii.end() ? Rounding{} : r->second);
        }
        // Un contour fermé répète son premier ancrage ; son rayon est sur l'un ou sur l'autre
        if (closed && pts.size() > 1 && pts.front().first == pts.back().first) {
            if (pts.back().second.radius > pts.front().second.radius) pts.front().second = pts.back().second;
            pts.pop_back();
        }
        return fillet(pts, closed);
    }
    Contour c{anchors.front().p, {}, closed};
    for (size_t i = 1; i < anchors.size(); ++i) {
        const Anchor &a = anchors[i - 1], &b = anchors[i];
        c.segments.push_back({a.out.value_or(a.p), b.in.value_or(b.p), b.p});
    }
    return c;
}

// Un graphe de composés peut se déplier sans fin : chaque visite et chaque segment comptent pour tout le contour
class OutlineReader {
public:
    explicit OutlineReader(Reader& reader) : r(reader) {}

    std::optional<Outline> read(ObjId id, Tag type, const Matrix& world)
    {
        if (std::find(active_.begin(), active_.end(), id) != active_.end()) return fail("un contour composé qui se contient lui-même");
        if (active_.size() >= kMaxOutlineDepth) return fail("contours composés imbriqués sur plus de 128 niveaux");
        if (!visits_) return fail("contours composés de trop d'éléments");
        --visits_;
        active_.push_back(id);
        auto out = inner(id, type, world);
        active_.pop_back();
        return out;
    }

private:
    Reader& r;
    std::vector<ObjId> active_;
    size_t visits_ = kMaxOutlineVisits, work_ = kMaxCurveNodes;
    bool failed_ = false;
    static constexpr const char* kTooMuch = "contours composés qui dépassent la limite de travail";

    std::nullopt_t fail(const char* warning)
    {
        if (!std::exchange(failed_, true)) r.warn(warning);
        return std::nullopt;
    }
    bool spend(size_t n)
    {
        if (n > work_) {
            fail(kTooMuch);
            return false;
        }
        work_ -= n;
        return true;
    }

    std::optional<Outline> inner(ObjId id, Tag type, const Matrix& world)
    {
        const Stream& s = r.s;
        if (type == tag("PCrv") || type == tag("TxtC")) {
            auto curves = s.object(id, tag("Crvs"));
            if (const auto master = s.object(id, tag("MCrM")); !curves && master) curves = s.object(*master, tag("Crvs"));
            if (!curves) return std::nullopt;
            auto out = curvesOf(*curves);
            if (!out || !spend(out->work())) return std::nullopt;
            out->evenOdd = out->contours.size() > 1;
            return out;
        }
        if (type == tag("Comp")) return compound(id, world);
        // Une copie (page maîtresse, symbole) prend la forme de son modèle
        ObjId owner = id;
        auto shape = s.object(id, tag("Shpe"));
        if (!shape) {
            const auto master = s.object(id, tag("ShpM"));
            if (!master || !(shape = s.object(*master, tag("Shpe")))) return std::nullopt;
            owner = *master;
        }
        const auto b = s.numbers<4>(owner, tag("ShpB"));
        if (!b) return std::nullopt;
        auto out = shapeOutline(r, *shape, {(*b)[0], (*b)[1], (*b)[2], (*b)[3]}, world);
        if (!out || !spend(out->work())) return std::nullopt;
        return out;
    }

    // Tous les contours des éléments en un seul tracé pair-impair : juste pour ajouter et soustraire sans recouvrement
    std::optional<Outline> compound(ObjId id, const Matrix& world)
    {
        const Stream& s = r.s;
        if (!r.budget.spend(s.arraySize(id, tag("Chld")))) return fail(kTooMuch);
        Outline out;
        out.evenOdd = true;
        for (const ObjId c : s.list(id, tag("Chld"))) {
            const auto x = s.numbers<6>(c, tag("Xfrm"));
            const Matrix local = x ? matrixOf(*x) : Matrix{};
            if (const auto op = s.choice(c, tag("ComO")); op && op->id != 0 && op->id != 2) r.warn("formes composées qui coupent ou excluent (importées comme ajoutées)");
            const Matrix childWorld = local.then(world);
            if (!childWorld.finite()) return fail("un élément d'un composé dont la transformation n'est pas valide");
            if (auto p = read(c, s.type(c), childWorld)) {
                if (!spend(p->work())) return std::nullopt;
                p->transform(local);
                std::move(p->contours.begin(), p->contours.end(), std::back_inserter(out.contours));
            } else if (failed_) {
                return std::nullopt; // jamais un composé incomplet
            }
        }
        return out;
    }

    // « PCvD.Data » : par position, un octet, le nombre de contours, puis pour chacun s'il est fermé et ses fiches
    std::optional<Outline> curvesOf(ObjId curves)
    {
        const Stream& s = r.s;
        const auto data = s.object(curves, tag("Data"));
        if (!data) return std::nullopt;
        const auto& f = s.objects[*data].fields;
        const auto* count = f.size() > 1 ? f[1].second.as<uint64_t>() : nullptr;
        if (!count || !spend(static_cast<size_t>(std::min<uint64_t>(*count, SIZE_MAX)))) return std::nullopt;
        const std::map<size_t, Rounding> corners = cornersOf(curves);
        if (failed_) return std::nullopt;
        Outline out;
        size_t seen = 0;
        for (uint64_t i = 0; i < *count; ++i) {
            const size_t at = 2 + 2 * static_cast<size_t>(i);
            const bool* closed = at + 1 < f.size() ? f[at].second.as<bool>() : nullptr;
            const auto* records = closed ? f[at + 1].second.as<Value::Array>() : nullptr;
            if (!records) return std::nullopt;
            seen += records->size();
            if (seen > kMaxCurveNodes) return fail("courbes de plus de quatre millions de points");
            if (!spend(records->size())) return std::nullopt;
            const auto anchors = anchorsOf(*records);
            if (!anchors) return std::nullopt;
            if (auto c = contourOf(*anchors, *closed, i == 0 ? corners : std::map<size_t, Rounding>{})) out.contours.push_back(std::move(*c));
        }
        if (!corners.empty() && *count > 1) r.warn("coins arrondis d'une courbe à plusieurs contours (seul le premier est arrondi)");
        return out;
    }

    // « CnrD » : par position, un octet, les rangs des fiches, leurs rayons et leurs sortes
    std::map<size_t, Rounding> cornersOf(ObjId curves)
    {
        std::map<size_t, Rounding> out;
        const auto id = r.s.object(curves, tag("CnrD"));
        if (!id) return out;
        const auto& f = r.s.objects[*id].fields;
        const auto* at = f.size() > 1 ? f[1].second.as<Value::Array>() : nullptr;
        const auto* radii = f.size() > 2 ? f[2].second.as<Value::Array>() : nullptr;
        const auto* kinds = f.size() > 3 ? f[3].second.as<Value::Array>() : nullptr;
        if (!r.budget.spend((at ? at->size() : 0) + (radii ? radii->size() : 0))) {
            fail(kTooMuch);
            return out;
        }
        for (size_t i = 0; at && radii && i < std::min(at->size(), radii->size()); ++i) {
            const auto* k = (*at)[i].as<int64_t>();
            const auto* v = (*radii)[i].as<double>();
            if (!k || !v || *k < 0 || !std::isfinite(*v) || *v <= 0) continue;
            const auto* kind = kinds && i < kinds->size() ? (*kinds)[i].as<uint64_t>() : nullptr;
            Rounding& best = out[static_cast<size_t>(*k)];
            if (*v > best.radius) best = {*v, kind && *kind >= 2 && *kind <= 4 ? static_cast<Rounding::Kind>(*kind) : Rounding::Kind::Round};
        }
        return out;
    }
};

} // namespace

Contour rectangle(double x0, double y0, double x1, double y1) { return polygon({{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}); }

std::optional<Outline> Reader::outline(ObjId id, Tag type, const Matrix& world) { return OutlineReader(*this).read(id, type, world); }

std::optional<Outline> shapeOutline(Reader& r, ObjId shape, const Box& b, const Matrix& world)
{
    const Params p{r.s, shape};
    const double w = b.x1 - b.x0, h = b.y1 - b.y0, cx = (b.x0 + b.x1) / 2, cy = (b.y0 + b.y1) / 2, rx = w / 2, ry = h / 2;
    const auto on = [&](double a, double f) { return Point{cx + f * rx * std::cos(a), cy + f * ry * std::sin(a)}; };
    const Tag type = r.s.type(shape);
    Outline out;
    const auto add = [&out](Contour c) { out.contours.push_back(std::move(c)); };
    std::vector<Point> pts;
    switch (type) {
    case tag("ShNR"):
    case tag("ShRR"): add(roundedRect(r, p, b, world, true)); break;
    case tag("ShpE"): add(ellipse(cx, cy, rx, ry)); break;
    case tag("ShPy"): {
        const int n = p.sides(tag("Side"), 5);
        const auto a = [&](int i) { return -kHalfPi + kTau * i / n; };
        if (p.flag(tag("Smth")) == true) {
            // Lissé : des tangentes le long de l'ellipse
            const double k = p(tag("Curv"), 0) * 4 / 3 * std::tan(kPi / (2.0 * n));
            const auto t = [&](int i) { return Point{-rx * std::sin(a(i)), ry * std::cos(a(i))}; };
            Contour c{on(a(0), 1), {}, true};
            for (int i = 0; i < n; ++i) {
                const Point u = on(a(i), 1), v = on(a(i + 1), 1), tu = t(i), tv = t(i + 1);
                c.segments.push_back({Point{u.x + k * tu.x, u.y + k * tu.y}, {v.x - k * tv.x, v.y - k * tv.y}, v});
            }
            add(std::move(c));
            break;
        }
        for (int i = 0; i < n; ++i) pts.push_back(on(a(i), 1));
        add(polygon(pts));
        break;
    }
    case tag("ShSt"): {
        const int n = p.sides(tag("Pnts"), 5);
        const double q = p.in(tag("IRad"), 0.382, 0, 1);
        for (const Tag t : {tag("CrcI"), tag("CrcO"), tag("CrvL"), tag("CrvR")})
            if (std::abs(p(t, 0)) > 1e-9) {
                r.warn("étoiles aux pointes arrondies ou courbes (importées avec des pointes nettes)");
                break;
            }
        for (int i = 0; i < 2 * n; ++i) pts.push_back(on(-kHalfPi + kPi * i / n, i % 2 ? q : 1));
        add(polygon(pts));
        break;
    }
    case tag("ShSS"): {
        const int n = p.sides(tag("Side"), 5);
        const double ri = 1 - p.in(tag("COut"), 0.5, 0, 1), step = kPi / n, l = std::cos(step), hw = ri * std::sin(step), inner = ri * std::cos(step);
        for (int k = 0; k < n; ++k) {
            const double phi = -kHalfPi + step + kTau * k / n, c = std::cos(phi), s = std::sin(phi);
            for (const auto& [u, v] : {Point{inner, -hw}, {l, -hw}, {l, hw}, {inner, hw}}) pts.push_back({cx + rx * (u * c - v * s), cy + ry * (u * s + v * c)});
        }
        add(polygon(pts));
        break;
    }
    case tag("ShPi"): {
        const double from = p(tag("AngS"), 0), to = p(tag("AngE"), kTau), start = floorMod(from, kTau), delta = to - from;
        if (delta == 0) { // refermé : l'ellipse entière, ou l'anneau
            const double hole = p.in(tag("IRad"), 0, 0, 1);
            add(ellipse(cx, cy, rx, ry));
            if (hole > 0) add(ellipse(cx, cy, rx * hole, ry * hole));
            out.evenOdd = true;
            break;
        }
        const double sweep = to >= from ? std::min(delta, kTau) : std::isfinite(delta) ? floorMod(delta, kTau) : floorMod(floorMod(to, kTau) - start, kTau);
        add(pie(cx, cy, rx, ry, start, start + sweep, p.in(tag("IRad"), 0, 0, 1)));
        break;
    }
    case tag("ShpT"): add(polygon({{b.x0 + p(tag("Pos "), 0.5) * w, b.y0}, {b.x1, b.y1}, {b.x0, b.y1}})); break;
    case tag("ShTz"): add(polygon({{b.x0 + p(tag("PosL"), 0.25) * w, b.y0}, {b.x0 + p(tag("PosR"), 0.75) * w, b.y0}, {b.x1, b.y1}, {b.x0, b.y1}})); break;
    case tag("ShCl"): add(cloud(cx, cy, rx, ry, p.sides(tag("Bubl"), 12), p.in(tag("IRad"), 0.8, 0.05, 1))); break;
    case tag("ShHt"): add(heart(b, p.in(tag("Sprd"), 0.2, 0, 1))); break;
    case tag("ShCg"): cogOutline(p, cx, cy, rx, ry, out); break;
    case tag("ShCR"): add(calloutRect(r, p, b, world)); break;
    case tag("ShCE"): add(calloutEllipse(p, b)); break;
    case tag("ShDA"): add(arrow(r, p, b)); break;
    case tag("ShDS"): {
        const int n = p.sides(tag("Pnts"), 5) * 2; // les pointes des deux étoiles alternent
        const double inner = p.in(tag("IRad"), 0.6, 0, 1), second = p.in(tag("PRad"), 0.9, 0, 1);
        for (int i = 0; i < 2 * n; ++i) pts.push_back(on(-kHalfPi + kPi * i / n, i % 2 ? inner : i % 4 ? second : 1));
        add(polygon(pts));
        break;
    }
    case tag("ShTr"): add(tear(p, b)); break;
    case tag("ShCr"): add(crescent(p, cx, cy, rx, ry)); break;
    case tag("ShpD"): add(polygon({{cx, b.y0}, {b.x1, cy}, {cx, b.y1}, {b.x0, cy}})); break;
    case tag("ShSg"): add(segmentShape(p, cx, cy, rx, ry)); break;
    default:
        r.warn("une forme paramétrique inconnue (importée comme l'ellipse de son cadre)");
        add(ellipse(cx, cy, rx, ry));
    }
    // Un cadre démesuré donne des points infinis : ses coins, eux, sont finis
    const auto finite = [](const Point& q) { return std::isfinite(q.x) && std::isfinite(q.y); };
    for (const Contour& c : out.contours)
        if (!finite(c.start) || !std::all_of(c.segments.begin(), c.segments.end(), [&](const Segment& g) { return std::all_of(g.begin(), g.end(), finite); })) {
            r.warn("une forme paramétrique trop grande pour être calculée (importée comme son cadre)");
            return Outline{{rectangle(b.x0, b.y0, b.x1, b.y1)}, false};
        }
    return out;
}

Contour fillet(const std::vector<std::pair<Point, Rounding>>& pts, bool closed)
{
    if (pts.empty()) return {{}, {}, closed};
    const size_t n = pts.size();
    struct Rounded {
        Point s, c1, c2, e;
        std::optional<Point> notch = std::nullopt; // le fond d'une encoche
    };
    const auto unit = [](Point from, Point to) {
        const double dx = to.x - from.x, dy = to.y - from.y, l = std::hypot(dx, dy);
        return l > 0 ? std::pair(Point{dx / l, dy / l}, l) : std::pair(Point{}, 0.0);
    };
    std::vector<Rounded> corners;
    corners.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        const Point p = pts[i].first;
        const auto [radius, kind] = pts[i].second;
        const Rounded sharp{p, p, p, p};
        if (!closed && (i == 0 || i + 1 == n)) {
            corners.push_back(sharp);
            continue;
        }
        const auto [u1, l1] = unit(p, pts[(i + n - 1) % n].first);
        const auto [u2, l2] = unit(p, pts[(i + 1) % n].first);
        const double phi = std::acos(std::clamp(u1.x * u2.x + u1.y * u2.y, -1.0, 1.0));
        if (radius <= 0 || phi < 1e-6 || kPi - phi < 1e-6) {
            corners.push_back(sharp);
            continue;
        }
        const double t = std::min({radius / std::tan(phi / 2), l1 / 2, l2 / 2}), k = 4.0 / 3 * std::tan((kPi - phi) / 4) * t * std::tan(phi / 2);
        const Point s{p.x + u1.x * t, p.y + u1.y * t}, e{p.x + u2.x * t, p.y + u2.y * t};
        switch (kind) {
        case Rounding::Kind::Round: corners.push_back({s, {s.x - u1.x * k, s.y - u1.y * k}, {e.x - u2.x * k, e.y - u2.y * k}, e}); break;
        case Rounding::Kind::Straight: corners.push_back({s, s, e, e}); break;
        case Rounding::Kind::Concave: { // un arc centré sur le coin
            const double c = 4.0 / 3 * std::tan(phi / 4) * t, sine = std::sin(phi), cosine = std::cos(phi);
            const auto aside = [&](Point from, Point u, Point v) { return Point{from.x + c * (v.x - u.x * cosine) / sine, from.y + c * (v.y - u.y * cosine) / sine}; };
            corners.push_back({s, aside(s, u1, u2), aside(e, u2, u1), e});
            break;
        }
        case Rounding::Kind::Cutout: corners.push_back({s, s, e, e, Point{s.x + u2.x * t, s.y + u2.y * t}}); break;
        }
    }
    Contour out{corners.front().s, {}, closed};
    Point at = out.start;
    for (size_t i = 0; i < n; ++i) {
        const Rounded& c = corners[i];
        if (i > 0) out.segments.push_back({at, c.s, c.s});
        if (c.notch) {
            out.segments.push_back(line(*c.notch));
            out.segments.push_back(line(c.e));
        } else if (c.s != c.e) out.segments.push_back({c.c1, c.c2, c.e});
        at = c.e;
    }
    if (closed && at != out.start) out.segments.push_back({at, out.start, out.start});
    return out;
}

} // namespace img::affinity

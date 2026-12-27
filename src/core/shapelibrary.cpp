#include "shapelibrary.h"
#include "pathoutline.h"

#include <limits>
#include <algorithm>
#include <charconv>

#include "shapes.h"
#include "translate.h"

#include <cmath>
#include <cstdio>
#include <numbers>
#include <sstream>

namespace img {

namespace {

Subpath circle(double cx, double cy, double r)
{
    Path p = ellipseShape(cx - r, cy - r, 2 * r, 2 * r);
    return p.subpaths[0];
}

// Deux nombres séparés et suivis d'une espace, avec precision décimales et un point décimal quelle que soit la
// langue du programme (snprintf mettrait une virgule en français, que la lecture prendrait pour un séparateur)
std::string fmt(int precision, double a, double b)
{
    std::string out;
    for (double v : {a, b}) {
        char buf[64];
        const auto r = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::fixed, precision);
        out.append(buf, r.ptr);
        out += ' ';
    }
    return out;
}

// Lecture d'un nombre entier du jeton, indépendante de la langue ; vide si le jeton n'est pas un nombre
std::optional<double> number(const std::string& t)
{
    const char* b = t.data();
    const char* e = b + t.size();
    if (b != e && *b == '+') ++b;
    double v = 0;
    const auto r = std::from_chars(b, e, v);
    if (r.ec != std::errc() || r.ptr != e) return std::nullopt;
    return v;
}

// Étoile ou éclat de n pointes dans le carré de 100 (ratio : rayon intérieur sur rayon extérieur)
std::string star(int n, double ratio, double rot)
{
    std::string s;
    for (int k = 0; k < 2 * n; ++k) {
        const double r = k % 2 == 0 ? 50.0 : 50.0 * ratio;
        const double a = rot + std::numbers::pi * k / n - std::numbers::pi / 2;
        s += (k == 0 ? "M " : "L ") + fmt(3, 50 + r * std::cos(a), 50 + r * std::sin(a));
    }
    return s + "Z";
}

std::string sun()
{
    std::string s = "O 50 50 22 ";
    for (int k = 0; k < 12; ++k) {
        const double a = 2 * std::numbers::pi * k / 12;
        const auto p = [&](double r, double da) { return std::pair{50 + r * std::cos(a + da), 50 + r * std::sin(a + da)}; };
        const auto b1 = p(28, -0.12), b2 = p(28, 0.12), tip = p(50, 0);
        s += "M " + fmt(3, b1.first, b1.second) + "L " + fmt(3, tip.first, tip.second) + "L " +
             fmt(3, b2.first, b2.second) + "Z ";
    }
    return s;
}

std::string flower()
{
    std::string s;
    for (int k = 0; k < 6; ++k) {
        const double a = 2 * std::numbers::pi * k / 6 - std::numbers::pi / 2;
        s += "O " + fmt(3, 50 + 30 * std::cos(a), 50 + 30 * std::sin(a)) + "18 ";
    }
    return s + "O 50 50 20 ! O 50 50 9";
}

std::string shout()
{
    // Un éclat étiré en bulle, avec sa pointe
    std::string s;
    const int n = 14;
    for (int k = 0; k < 2 * n; ++k) {
        const double r = k % 2 == 0 ? 1.0 : 0.78;
        const double a = std::numbers::pi * k / n;
        s += (k == 0 ? "M " : "L ") + fmt(3, 50 + 50 * r * std::cos(a), 40 + 40 * r * std::sin(a));
    }
    return s + "Z M 30 70 L 14 100 L 46 74 Z";
}

} // namespace

std::optional<Path> parseShape(const std::string& source)
{
    std::string src = source;
    for (char& c : src)
        if (c == ',') c = ' ';
    std::string spaced;
    for (char c : src) {
        if (c == '!' || c == '&' || c == '^') spaced += std::string{' ', c, ' '};
        else spaced += c;
    }
    std::istringstream in(spaced);
    std::vector<std::string> toks;
    for (std::string t; in >> t;) toks.push_back(t);
    size_t i = 0;
    const auto isNum = [&](size_t k) { return k < toks.size() && number(toks[k]).has_value(); };
    bool ok = true;
    const auto num = [&]() {
        if (!isNum(i)) {
            ok = false;
            return 0.0;
        }
        return *number(toks[i++]);
    };
    std::vector<Subpath> subs;
    std::optional<Subpath> cur;
    PathOp op = PathOp::Combine;
    const auto finish = [&]() {
        if (!cur) return;
        Subpath s = std::move(*cur);
        cur.reset();
        s.closed = true;
        if (s.knots.size() > 1) {
            const PathPoint f = s.knots.front().anchor, l = s.knots.back().anchor;
            if (std::abs(f.x - l.x) < 1e-9 && std::abs(f.y - l.y) < 1e-9) {
                s.knots.front().in = s.knots.back().in;
                s.knots.pop_back();
            }
        }
        if (!s.knots.empty()) subs.push_back(std::move(s));
    };
    while (i < toks.size() && ok) {
        const std::string t = toks[i++];
        if (t == "!" || t == "&" || t == "^" || t == "+") {
            op = t == "!" ? PathOp::Subtract : t == "&" ? PathOp::Intersect : t == "^" ? PathOp::Exclude : PathOp::Join;
        } else if (t == "M") {
            finish();
            const double x = num(), y = num();
            cur = Subpath{true, {Knot::corner(x, y)}, op};
            op = PathOp::Combine;
        } else if (t == "L") {
            if (!cur) return std::nullopt;
            while (isNum(i)) {
                const double x = num(), y = num();
                cur->knots.push_back(Knot::corner(x, y));
            }
        } else if (t == "C" || t == "Q") {
            if (!cur) return std::nullopt;
            while (isNum(i)) {
                const PathPoint last = cur->knots.back().anchor;
                PathPoint c1, c2, p;
                if (t == "C") {
                    c1 = {num(), num()};
                    c2 = {num(), num()};
                    p = {num(), num()};
                } else {
                    const PathPoint q{num(), num()};
                    p = {num(), num()};
                    c1 = {last.x + (q.x - last.x) * 2 / 3, last.y + (q.y - last.y) * 2 / 3};
                    c2 = {p.x + (q.x - p.x) * 2 / 3, p.y + (q.y - p.y) * 2 / 3};
                }
                cur->knots.back().out = c1;
                cur->knots.push_back({p, c2, p, false});
            }
        } else if (t == "Z") {
            finish();
        } else if (t == "O") {
            finish();
            const double cx = num(), cy = num(), r = num();
            Subpath c = circle(cx, cy, r);
            c.op = op;
            op = PathOp::Combine;
            subs.push_back(std::move(c));
        } else {
            return std::nullopt;
        }
    }
    if (!ok) return std::nullopt;
    finish();
    if (subs.empty()) return std::nullopt;
    Path p;
    p.subpaths = std::move(subs);
    return p;
}

std::string shapeToText(const Path& path)
{
    std::string s;
    const auto pt = [](PathPoint p) { return fmt(4, p.x, p.y); };
    for (const Subpath& sub : path.subpaths) {
        if (sub.knots.empty()) continue;
        constexpr const char* marks[] = {"", "! ", "& ", "^ ", "+ "};
        s += marks[static_cast<size_t>(sub.op)];
        s += "M " + pt(sub.knots[0].anchor);
        const size_t n = sub.knots.size();
        const size_t segs = sub.closed ? n : n - 1;
        for (size_t k = 0; k < segs; ++k) {
            const Knot& a = sub.knots[k];
            const Knot& b = sub.knots[(k + 1) % n];
            if (k + 1 == n) {
                // Segment de fermeture : retour au premier point, écrit comme un point final confondu
                s += "C " + pt(a.out) + pt(b.in) + pt(b.anchor);
            } else if (a.out == a.anchor && b.in == b.anchor) {
                s += "L " + pt(b.anchor);
            } else {
                s += "C " + pt(a.out) + pt(b.in) + pt(b.anchor);
            }
        }
        s += "Z ";
    }
    return s;
}

std::vector<ShapeGroup> builtinShapes()
{
    const auto mk = [](std::vector<std::pair<std::string, std::string>> list) {
        std::vector<ShapePreset> out;
        for (auto& [n, src] : list)
            if (auto p = parseShape(src)) out.push_back({std::move(n), std::move(*p)});
        return out;
    };
    return {
        {img::translate("core", "Symboles"),
         mk({{img::translate("core", "Cœur"), "M 50 92 C 20 70 0 52 0 30 C 0 12 14 0 28 0 C 40 0 47 8 50 16 C 53 8 60 0 72 0 C 86 0 100 12 100 30 C 100 52 80 70 50 92 Z"},
             {img::translate("core", "Étoile"), star(5, 0.4, 0)},
             {img::translate("core", "Étoile à six branches"), star(6, 0.55, 0)},
             {img::translate("core", "Éclat"), star(16, 0.72, 0)},
             {img::translate("core", "Coche"), "M 5 55 L 20 40 L 38 58 L 82 12 L 97 27 L 38 88 Z"},
             {img::translate("core", "Croix"), "M 20 5 L 50 35 L 80 5 L 95 20 L 65 50 L 95 80 L 80 95 L 50 65 L 20 95 L 5 80 L 35 50 L 5 20 Z"},
             {img::translate("core", "Plus"), "M 38 0 L 62 0 L 62 38 L 100 38 L 100 62 L 62 62 L 62 100 L 38 100 L 38 62 L 0 62 L 0 38 L 38 38 Z"},
             {img::translate("core", "Anneau"), "O 50 50 50 ! O 50 50 32"},
             {img::translate("core", "Éclair"), "M 58 0 L 18 56 L 44 56 L 34 100 L 82 38 L 55 38 L 70 0 Z"},
             {img::translate("core", "Losange"), "M 50 0 L 90 50 L 50 100 L 10 50 Z"}})},
        {img::translate("core", "Flèches"),
         mk({{img::translate("core", "Flèche droite"), "M 0 35 L 55 35 L 55 15 L 100 50 L 55 85 L 55 65 L 0 65 Z"},
             {img::translate("core", "Flèche gauche"), "M 100 35 L 45 35 L 45 15 L 0 50 L 45 85 L 45 65 L 100 65 Z"},
             {img::translate("core", "Flèche haut"), "M 35 100 L 35 45 L 15 45 L 50 0 L 85 45 L 65 45 L 65 100 Z"},
             {img::translate("core", "Flèche bas"), "M 35 0 L 35 55 L 15 55 L 50 100 L 85 55 L 65 55 L 65 0 Z"},
             {img::translate("core", "Double flèche"), "M 0 50 L 25 20 L 25 38 L 75 38 L 75 20 L 100 50 L 75 80 L 75 62 L 25 62 L 25 80 Z"},
             {img::translate("core", "Chevron"), "M 10 0 L 45 0 L 95 50 L 45 100 L 10 100 L 60 50 Z"},
             {img::translate("core", "Flèche courbe"), "M 8 92 C 8 45 35 22 68 22 L 68 4 L 98 34 L 68 64 L 68 44 C 48 44 30 58 30 92 Z"}})},
        {img::translate("core", "Bulles"),
         mk({{img::translate("core", "Bulle"), "M 15 5 L 85 5 C 93 5 100 12 100 20 L 100 60 C 100 68 93 75 85 75 L 45 75 L 20 98 L 25 75 L 15 75 C 7 75 0 68 0 60 L 0 20 C 0 12 7 5 15 5 Z"},
             {img::translate("core", "Bulle ronde"), "M 50 5 C 78 5 100 22 100 42 C 100 62 78 79 50 79 C 44 79 38 78 33 77 L 12 95 L 18 72 C 7 65 0 54 0 42 C 0 22 22 5 50 5 Z"},
             {img::translate("core", "Bulle de pensée"), "M 50 5 C 78 5 100 20 100 38 C 100 56 78 71 50 71 C 22 71 0 56 0 38 C 0 20 22 5 50 5 Z O 22 82 8 O 9 95 5"},
             {img::translate("core", "Bulle de cri"), shout()}})},
        {img::translate("core", "Nature"),
         mk({{img::translate("core", "Feuille"), "M 50 0 C 80 20 95 50 80 75 C 72 88 60 92 53 92 L 53 100 L 47 100 L 47 92 C 40 92 28 88 20 75 C 5 50 20 20 50 0 Z ! M 48.5 22 L 51.5 22 "
                         "L 51.5 88 L 48.5 88 Z"},
             {img::translate("core", "Soleil"), sun()},
             {img::translate("core", "Croissant de lune"), "M 83.110 73.930 C 74.877 87.042 60.482 95 45 95 C 20.147 95 0 74.853 0 50 "
                                                  "C 0 25.147 20.147 5 45 5 C 46.819 5 48.637 5.110 50.443 5.330 C 36.787 11.458 28 25.032 28 40 C 28 60.987 45.013 78 66 78 C 71.943 78 77.803 76.606 83.110 73.930 Z"},
             {img::translate("core", "Nuage"), "M 25 80 C 10 80 0 70 0 58 C 0 46 10 37 22 37 C 24 20 38 10 54 10 C 70 10 82 20 85 34 C 95 35 100 45 100 57 C 100 70 90 80 78 80 Z"},
             {img::translate("core", "Goutte"), "M 50 0 C 60 25 85 45 85 68 C 85 87 69 100 50 100 C 31 100 15 87 15 68 C 15 45 40 25 50 0 Z"},
             {img::translate("core", "Fleur"), flower()},
             {img::translate("core", "Arbre"), "M 50 0 L 85 45 L 68 45 L 92 75 L 56 75 L 56 100 L 44 100 L 44 75 L 8 75 L 32 45 L 15 45 Z"}})},
        {img::translate("core", "Animaux"),
         mk({{img::translate("core", "Poisson"), "M 0 50 C 15 25 45 15 70 32 L 96 12 L 88 50 L 96 88 L 70 68 C 45 85 15 75 0 50 Z ! O 20 45 4"},
             {img::translate("core", "Chat"), "M 15 10 L 35 30 C 45 27 55 27 65 30 L 85 10 L 88 50 C 92 75 72 95 50 95 C 28 95 8 75 12 50 Z ! O 36 58 6 ! O 64 58 6"},
             {img::translate("core", "Oiseau"), "M 0 40 C 15 30 35 32 50 50 C 65 32 85 30 100 40 C 85 40 65 48 50 70 C 35 48 15 40 0 40 Z"},
             {img::translate("core", "Papillon"), "M 50 30 C 40 5 5 0 5 25 C 5 45 30 50 45 50 C 25 55 10 75 25 90 C 38 100 48 80 50 65 C 52 80 62 100 75 90 C 90 75 75 55 55 50 C 70 50 95 "
                          "45 95 25 C 95 0 60 5 50 30 Z"},
             {img::translate("core", "Empreinte"), "M 50 50 C 68 50 82 66 82 80 C 82 92 70 96 60 94 C 55 93 52 91 50 91 C 48 91 45 93 40 94 C 30 96 18 92 18 80 C 18 66 32 50 50 50 Z O 18 "
                           "42 10 O 37 22 11 O 63 22 11 O 82 42 10"},
             {img::translate("core", "Lapin"), "O 50 72 26 M 34 52 C 22 30 24 2 34 2 C 44 2 46 30 44 50 Z M 66 52 C 78 30 76 2 66 2 C 56 2 54 30 56 50 Z"}})},
    };
}

Path fitPath(const Path& path, double x, double y, double w, double h, bool keep)
{
    const auto b = path.controlBounds();
    if (!b) return path;
    const double bw = std::max((*b)[2] - (*b)[0], 1e-9), bh = std::max((*b)[3] - (*b)[1], 1e-9);
    double sx = w / bw, sy = h / bh, ox = x, oy = y;
    if (keep) {
        const double k = std::min(sx, sy);
        ox += (w - bw * k) / 2;
        oy += (h - bh * k) / 2;
        sx = sy = k;
    }
    Path out = path;
    const double x0 = (*b)[0], y0 = (*b)[1];
    mapPath(out, [&](double px, double py) { return std::pair{ox + (px - x0) * sx, oy + (py - y0) * sy}; });
    return out;
}

Path plainOutlines(const Path& path)
{
    auto plain = pathOutline(path, false);
    if (!plain || plain->empty()) return path;
    for (Subpath& s : plain->subpaths) {
        // Les points d'une arête droite, laissés par la découpe, s'en vont
        const auto same = [](double v, double scale) { return std::abs(v) <= 1e-7 * scale; };
        for (size_t i = 0; s.knots.size() > 3 && i < s.knots.size();) {
            const size_t n = s.knots.size();
            const PathPoint a = s.knots[(i + n - 1) % n].anchor, b = s.knots[i].anchor, c = s.knots[(i + 1) % n].anchor;
            const double ux = b.x - a.x, uy = b.y - a.y, vx = c.x - b.x, vy = c.y - b.y;
            if (same(ux * vy - uy * vx, std::hypot(ux, uy) * std::hypot(vx, vy)) && ux * vx + uy * vy > 0) s.knots.erase(s.knots.begin() + static_cast<std::ptrdiff_t>(i));
            else ++i;
        }
        s.op = &s == &plain->subpaths.front() ? PathOp::Combine : PathOp::Join;
    }
    return *plain;
}

std::optional<Path> withLayerPath(const Path& layer, const Path& targeted)
{
    // Les opérations se suivent : le tracé qui découpe passe d'abord, celui qui ne fait qu'ajouter ensuite
    const auto adds = [](const Path& p) {
        return std::all_of(p.subpaths.begin() + (p.subpaths.empty() ? 0 : 1), p.subpaths.end(),
                           [](const Subpath& s) { return s.op == PathOp::Combine || s.op == PathOp::Join; });
    };
    if (layer.rule != targeted.rule || (!adds(layer) && !adds(targeted))) return std::nullopt;
    Path out = adds(targeted) ? layer : targeted;
    const Path& rest = adds(targeted) ? targeted : layer;
    const size_t first = out.subpaths.size();
    out.subpaths.insert(out.subpaths.end(), rest.subpaths.begin(), rest.subpaths.end());
    if (first < out.subpaths.size()) out.subpaths[first].op = PathOp::Combine;
    for (Subpath& s : out.subpaths) s.closed = true;
    return out;
}

ShapeRefusal shapeRefusal(const Path& path)
{
    const std::vector<Subpath>& subs = path.subpaths;
    if (subs.empty()) return ShapeRefusal::Empty;
    const auto all = [&](auto test) { return std::all_of(subs.begin(), subs.end(), test); };
    if (all([](const Subpath& s) { return s.op == PathOp::Subtract; })) return ShapeRefusal::SubtractOnly;
    if (all([](const Subpath& s) { return s.closed && s.knots.size() == 2; }) || all([](const Subpath& s) { return s.op == PathOp::Intersect; }))
        return ShapeRefusal::None;
    // Chaque sous-tracé à part : ancrages et tangentes de ses segments sur une même droite, il n'enclôt rien. Le tracé
    // est refusé quand aucun n'a de surface : deux droites parallèles ou un X de deux segments n'ont rien à remplir,
    // même si leurs points pris ensemble ne sont pas alignés (PhotoCraft #23968). Un point non fini refuse tout.
    bool hostile = false, encloses = false;
    for (const Subpath& s : subs) {
        std::vector<PathPoint> pts;
        const size_t n = s.knots.size(), segments = s.closed ? n : n - std::min<size_t>(n, 1);
        for (const Knot& k : s.knots) pts.push_back(k.anchor);
        for (size_t i = 0; i < segments; ++i) {
            pts.push_back(s.knots[i].out);
            pts.push_back(s.knots[(i + 1) % n].in);
        }
        if (pts.empty()) continue;
        const PathPoint a = pts[0];
        PathPoint far = a;
        double len = 0, magnitude = 0, off = 0;
        bool finite = true;
        for (const PathPoint& p : pts) {
            if (!std::isfinite(p.x) || !std::isfinite(p.y)) {
                finite = false;
                break;
            }
            magnitude = std::max({magnitude, std::abs(p.x), std::abs(p.y)});
            if (const double d = std::hypot(p.x - a.x, p.y - a.y); d > len) len = d, far = p;
        }
        if (!finite) {
            hostile = true;
            continue;
        }
        if (len > 1e-9)
            for (const PathPoint& p : pts) off = std::max(off, std::abs((p.x - a.x) * (far.y - a.y) - (p.y - a.y) * (far.x - a.x)) / len);
        encloses = encloses || off > 64 * std::numeric_limits<double>::epsilon() * (1 + magnitude);
    }
    return hostile || !encloses ? ShapeRefusal::Empty : ShapeRefusal::None;
}

} // namespace img

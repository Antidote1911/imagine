#include "shapes.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <tuple>

namespace img {

Subpath polygonSubpath(const std::vector<PathPoint>& points)
{
    Subpath s;
    s.closed = true;
    for (const PathPoint& p : points) s.knots.push_back(Knot::corner(p.x, p.y));
    return s;
}

Path rectShape(double x, double y, double w, double h)
{
    Path p;
    p.subpaths.push_back(polygonSubpath({{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}}));
    return p;
}

namespace {

std::array<double, 4> clampRadii(double w, double h, std::array<double, 4> radii)
{
    for (double& v : radii) v = std::max(v, 0.0);
    double f = 1;
    const double sides[4] = {w, h, w, h};
    for (int i = 0; i < 4; ++i) {
        const double a = radii[static_cast<size_t>(i)], b = radii[static_cast<size_t>((i + 1) % 4)];
        if (a + b > sides[i] && a + b > 0) f = std::min(f, sides[i] / (a + b));
    }
    for (double& v : radii) v *= f;
    return radii;
}

} // namespace

Path roundedRectShape(double x, double y, double w, double h, std::array<double, 4> radii)
{
    if (w < 0) {
        x += w;
        w = -w;
    }
    if (h < 0) {
        y += h;
        h = -h;
    }
    const auto [tl, tr, br, bl] = clampRadii(w, h, radii);
    if (tl <= 0 && tr <= 0 && br <= 0 && bl <= 0) return rectShape(x, y, w, h);
    const double x1 = x + w, y1 = y + h;
    std::vector<Knot> k;
    const auto arc = [&](PathPoint start, PathPoint end, PathPoint cStart, PathPoint cEnd, double r) {
        if (r <= 0) {
            k.push_back(Knot::corner(start.x, start.y));
            return;
        }
        k.push_back({start, start, cStart, false});
        k.push_back({end, cEnd, end, false});
    };
    // Chaque arc de coin, de la fin d'un côté au début du suivant (sens des aiguilles d'une montre)
    arc({x1 - tr, y}, {x1, y + tr}, {x1 - tr + kKappa * tr, y}, {x1, y + tr - kKappa * tr}, tr);
    arc({x1, y1 - br}, {x1 - br, y1}, {x1, y1 - br + kKappa * br}, {x1 - br + kKappa * br, y1}, br);
    arc({x + bl, y1}, {x, y1 - bl}, {x + bl - kKappa * bl, y1}, {x, y1 - bl + kKappa * bl}, bl);
    arc({x, y + tl}, {x + tl, y}, {x, y + tl - kKappa * tl}, {x + tl - kKappa * tl, y}, tl);
    // Premier point sur le côté du haut
    std::rotate(k.begin(), k.end() - 1, k.end());
    // Ancrages consécutifs confondus (côté droit de longueur nulle) : un seul point
    std::vector<Knot> out;
    for (const Knot& kn : k) {
        if (!out.empty() && std::abs(out.back().anchor.x - kn.anchor.x) < 1e-12 && std::abs(out.back().anchor.y - kn.anchor.y) < 1e-12) {
            out.back().out = kn.out;
            continue;
        }
        out.push_back(kn);
    }
    if (out.size() > 1 && std::abs(out.front().anchor.x - out.back().anchor.x) < 1e-12 && std::abs(out.front().anchor.y - out.back().anchor.y) < 1e-12) {
        out.front().in = out.back().in;
        out.pop_back();
    }
    Path p;
    p.subpaths.push_back({true, std::move(out), PathOp::Combine});
    return p;
}

Path ellipseShape(double x, double y, double w, double h)
{
    const double rx = w / 2, ry = h / 2, cx = x + rx, cy = y + ry, kx = rx * kKappa, ky = ry * kKappa;
    Subpath s;
    s.closed = true;
    s.knots = {{{cx, cy - ry}, {cx - kx, cy - ry}, {cx + kx, cy - ry}, true},
               {{cx + rx, cy}, {cx + rx, cy - ky}, {cx + rx, cy + ky}, true},
               {{cx, cy + ry}, {cx + kx, cy + ry}, {cx - kx, cy + ry}, true},
               {{cx - rx, cy}, {cx - rx, cy + ky}, {cx - rx, cy - ky}, true}};
    Path p;
    p.subpaths.push_back(std::move(s));
    return p;
}

namespace {

bool isStar(double ratio) { return ratio > 0 && ratio < 1; }

} // namespace

Path polygonShape(double x, double y, double w, double h, int sides, double starRatio)
{
    sides = std::clamp(sides, 3, 100);
    const double rx = w / 2, ry = h / 2, cx = x + rx, cy = y + ry;
    const bool star = isStar(starRatio);
    const int count = star ? sides * 2 : sides;
    std::vector<PathPoint> pts;
    for (int i = 0; i < count; ++i) {
        const double a = -std::numbers::pi / 2 + 2 * std::numbers::pi * i / count;
        const double k = star && i % 2 == 1 ? starRatio : 1.0;
        pts.push_back({cx + rx * k * std::cos(a), cy + ry * k * std::sin(a)});
    }
    Path p;
    p.subpaths.push_back(polygonSubpath(pts));
    return p;
}

Path polygonInBox(double x, double y, double w, double h, int sides, double starRatio)
{
    if (w < 0) {
        x += w;
        w = -w;
    }
    if (h < 0) {
        y += h;
        h = -h;
    }
    sides = std::clamp(sides, 3, 100);
    const bool star = isStar(starRatio);
    const int count = star ? sides * 2 : sides;
    const double start = -std::numbers::pi / 2 + (sides % 2 == 0 ? std::numbers::pi / sides : 0);
    std::vector<PathPoint> pts;
    double x0 = 2, y0 = 2, x1 = -2, y1 = -2; // cadre de tous les sommets sur le cercle unité, intérieurs compris
    for (int i = 0; i < count; ++i) {
        const double a = start + 2 * std::numbers::pi * i / count;
        const double k = star && i % 2 == 1 ? starRatio : 1.0;
        const PathPoint p{k * std::cos(a), k * std::sin(a)};
        x0 = std::min(x0, p.x), x1 = std::max(x1, p.x), y0 = std::min(y0, p.y), y1 = std::max(y1, p.y);
        pts.push_back(p);
    }
    for (PathPoint& p : pts) p = {x + (p.x - x0) * (w / (x1 - x0)), y + (p.y - y0) * (h / (y1 - y0))};
    Path p;
    p.subpaths.push_back(polygonSubpath(pts));
    return p;
}

Path triangleShape(double x, double y, double w, double h)
{
    if (w < 0) {
        x += w;
        w = -w;
    }
    if (h < 0) {
        y += h;
        h = -h;
    }
    Path p;
    p.subpaths.push_back(polygonSubpath({{x + w / 2, y}, {x + w, y + h}, {x, y + h}}));
    return p;
}

Path smoothIndents(Path p, const std::vector<PathPoint>& indents)
{
    if (indents.empty()) return p;
    const auto indent = [&](const PathPoint& a) {
        return std::ranges::any_of(indents, [&](const PathPoint& b) { return std::abs(a.x - b.x) < 1e-9 && std::abs(a.y - b.y) < 1e-9; });
    };
    const auto handle = [](PathPoint tip, PathPoint control) { return PathPoint{tip.x + (control.x - tip.x) * 2 / 3, tip.y + (control.y - tip.y) * 2 / 3}; };
    for (Subpath& sp : p.subpaths) {
        std::vector<Knot> out;
        std::optional<PathPoint> control;
        for (Knot k : sp.knots) {
            if (indent(k.anchor)) {
                if (!out.empty()) out.back().out = handle(out.back().anchor, k.anchor);
                control = k.anchor;
                continue;
            }
            if (control) k.in = handle(k.anchor, *control);
            control.reset();
            out.push_back(k);
        }
        if (control && !out.empty()) out.front().in = handle(out.front().anchor, *control);
        sp.knots = std::move(out);
    }
    return p;
}

Path roundCorners(Path p, double r, const std::function<bool(size_t)>& rounds)
{
    if (std::isnan(r) || r <= 0) return p;
    for (Subpath& sp : p.subpaths) {
        const size_t n = sp.knots.size();
        if (n < 3 || !sp.closed) continue;
        const auto pt = [&](size_t i) { return sp.knots[i % n].anchor; };
        std::vector<Knot> knots;
        for (size_t i = 0; i < n; ++i) {
            const PathPoint prev = pt(i + n - 1), v = pt(i), next = pt(i + 1);
            const auto unit = [](PathPoint a, PathPoint b, double& len) {
                const double dx = b.x - a.x, dy = b.y - a.y;
                len = std::hypot(dx, dy);
                return len > 1e-9 ? PathPoint{dx / len, dy / len} : PathPoint{0, 0};
            };
            double l1 = 0, l2 = 0;
            const PathPoint u1 = unit(v, prev, l1), u2 = unit(v, next, l2);
            bool done = false;
            if ((!rounds || rounds(i)) && l1 > 1e-9 && l2 > 1e-9) {
                const double cosA = std::clamp(u1.x * u2.x + u1.y * u2.y, -1.0, 1.0);
                const double half = std::acos(cosA) / 2;
                const double bx = u1.x + u2.x, by = u1.y + u2.y;
                if (half >= 1e-6 && half <= std::numbers::pi / 2 - 1e-6 && std::hypot(bx, by) >= 1e-9) {
                    const double radius = std::min(r, std::min(l1, l2) / 2 * std::tan(half));
                    const double t = radius / std::tan(half);
                    const PathPoint from{v.x + u1.x * t, v.y + u1.y * t}, to{v.x + u2.x * t, v.y + u2.y * t};
                    // L'arc en une courbe : tangentes de 4/3 tan(balayage/4) r vers le sommet
                    const double sweep = std::numbers::pi - 2 * half;
                    const double hl = 4.0 / 3.0 * std::tan(sweep / 4) * radius;
                    const auto toward = [&](PathPoint a) {
                        const double dx = v.x - a.x, dy = v.y - a.y, l = std::max(std::hypot(dx, dy), 1e-12);
                        return PathPoint{a.x + dx / l * hl, a.y + dy / l * hl};
                    };
                    knots.push_back({from, from, toward(from), false});
                    knots.push_back({to, toward(to), to, false});
                    done = true;
                }
            }
            if (!done) knots.push_back(Knot::corner(v.x, v.y));
        }
        sp.knots = std::move(knots);
    }
    return p;
}

Path lineShape(PathPoint a, PathPoint b, double weight, bool startArrow, bool endArrow, double width, double length, double concavity)
{
    const double dx = b.x - a.x, dy = b.y - a.y, distance = std::hypot(dx, dy);
    Path p;
    if (!std::isfinite(distance) || !std::isfinite(weight)) return p;
    if (!startArrow && !endArrow) {
        const double hw = std::max(weight, 0.0) / 2;
        const double nx = distance > 0 ? -dy / distance * hw : 0, ny = distance > 0 ? dx / distance * hw : hw;
        p.subpaths.push_back(polygonSubpath({{a.x + nx, a.y + ny}, {b.x + nx, b.y + ny}, {b.x - nx, b.y - ny}, {a.x - nx, a.y - ny}}));
        return p;
    }
    if (distance < 1 - 1e-9) return p; // une taille au minimum peut tomber juste dessous après une échelle
    const double ux = dx / distance, uy = dy / distance, vx = -uy, vy = ux;
    const double size = std::min(std::isfinite(length) ? std::max(length, 0.1) : 1.0, distance * (startArrow && endArrow ? 0.49 : 0.9));
    const double half = (std::isfinite(width) ? std::max(width, 0.1) : 1.0) / 2;
    const double notch = std::isfinite(concavity) ? std::clamp(concavity, -50.0, 50.0) / 100 : 0;
    const double hw = std::max(weight, 0.0) / 2;
    const double reach = size * (1 - notch * (1 - std::min(hw / half, 1.0))), cap = startArrow && endArrow ? distance / 2 : distance;
    const double inner = std::min(reach, cap);
    const PathPoint shaftA = startArrow ? PathPoint{a.x + ux * inner, a.y + uy * inner} : a;
    const PathPoint shaftB = endArrow ? PathPoint{b.x - ux * inner, b.y - uy * inner} : b;
    const auto side = [&](PathPoint q, double d) { return PathPoint{q.x + vx * d, q.y + vy * d}; };
    using Head = std::array<PathPoint, 4>;
    const auto head = [&](PathPoint tip, double sign) {
        const PathPoint base{tip.x + ux * sign * size, tip.y + uy * sign * size};
        const PathPoint rear{base.x - ux * sign * size * notch, base.y - uy * sign * size * notch};
        return Head{tip, side(base, half), rear, side(base, -half)};
    };
    // Un seul contour fermé, sans arête à la base des têtes : le contour d'un trait ne suit que l'extérieur. Il faut
    // que les têtes ne se chevauchent pas et que leur creux reste entre a et b.
    if (reach <= cap && size * (1 - notch) <= distance) {
        std::vector<PathPoint> o;
        const auto add = [&](PathPoint q) { // tête aussi large que le trait : un seul point au raccord
            if (o.empty() || std::abs(o.back().x - q.x) > 1e-9 || std::abs(o.back().y - q.y) > 1e-9) o.push_back(q);
        };
        add(side(shaftA, hw));
        if (startArrow) {
            const Head h = head(a, 1);
            for (size_t i : {1, 0, 3}) add(h[i]);
        }
        add(side(shaftA, -hw));
        add(side(shaftB, -hw));
        if (endArrow) {
            const Head h = head(b, -1);
            for (size_t i : {3, 0, 1}) add(h[i]);
        }
        add(side(shaftB, hw));
        if (std::abs(o.back().x - o.front().x) <= 1e-9 && std::abs(o.back().y - o.front().y) <= 1e-9) o.pop_back();
        for (PathPoint q : o)
            if (!std::isfinite(q.x) || !std::isfinite(q.y)) return p;
        p.subpaths.push_back(polygonSubpath(o));
        return p;
    }
    // Une base creusée vers la pointe laisse un coin entre le bout du trait et la tête : le trait le remplit
    const auto wedge = [&](const Head& h, size_t from, size_t to) {
        std::vector<PathPoint> w;
        if (notch <= 0) return w;
        const bool corners = hw > half;
        if (corners) w.push_back(h[from]);
        w.push_back(h[2]);
        if (corners) w.push_back(h[to]);
        return w;
    };
    std::vector<PathPoint> shaft{side(shaftA, hw), side(shaftB, hw)};
    if (endArrow)
        for (PathPoint q : wedge(head(b, -1), 1, 3)) shaft.push_back(q);
    shaft.push_back(side(shaftB, -hw));
    shaft.push_back(side(shaftA, -hw));
    if (startArrow)
        for (PathPoint q : wedge(head(a, 1), 3, 1)) shaft.push_back(q);
    p.subpaths.push_back(polygonSubpath(shaft));
    for (const auto& [on, tip, sign] : {std::tuple{startArrow, a, 1.0}, std::tuple{endArrow, b, -1.0}})
        if (on) {
            const Head h = head(tip, sign);
            p.subpaths.push_back(polygonSubpath({h.begin(), h.end()}));
        }
    for (const Subpath& s : p.subpaths)
        for (const Knot& k : s.knots)
            if (!std::isfinite(k.anchor.x) || !std::isfinite(k.anchor.y)) return {};
    return p;
}

} // namespace img

#include "pathsymmetry.h"

#include "document.h"

#include <algorithm>
#include <cmath>

namespace img {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kLimit = 1'000'000; // pixels du document

double degrees(double rad) { return rad * 180 / kPi; }

double positive(double v, double period)
{
    v = std::fmod(v, period);
    return v < 0 ? v + period : v;
}

double startAngle(SymmetryMode mode)
{
    switch (mode) {
    case SymmetryMode::Horizontal: return 0;
    case SymmetryMode::Diagonal: return 45;
    case SymmetryMode::Radial: return 270;
    default: return 90;
    }
}

std::optional<Symmetry> presetOfPath(const NamedPath& named)
{
    if (!named.symmetry || !named.symmetry->preset || *named.symmetry->preset == SymmetryMode::Path) return std::nullopt;
    if (named.path.subpaths.empty() || named.path.subpaths.front().knots.empty()) return std::nullopt;
    const auto& knots = named.path.subpaths.front().knots;
    const PathPoint a = knots.front().anchor, b = knots.back().anchor;
    if (a == b) return std::nullopt;
    Symmetry s;
    s.mode = *named.symmetry->preset;
    s.cx = s.mode == SymmetryMode::Radial ? a.x : (a.x + b.x) / 2;
    s.cy = s.mode == SymmetryMode::Radial ? a.y : (a.y + b.y) / 2;
    s.rotation = degrees(std::atan2(b.y - a.y, b.x - a.x)) - startAngle(s.mode);
    s.axes = Symmetry::defaultAxes(s.mode);
    for (const double v : {s.cx, s.cy, s.rotation})
        if (!std::isfinite(v) || std::abs(v) > kLimit) return std::nullopt;
    if (const auto [lo, hi] = Symmetry::axesRange(s.mode); hi > lo) {
        const std::optional<int> stored = named.symmetry->count;
        if (stored && s.mode == SymmetryMode::Radial) s.axes = std::clamp(*stored, lo, hi);
        else if (stored && *stored >= lo && *stored <= hi) s.axes = *stored;
        else s.axes = static_cast<int>(std::min<size_t>(named.path.subpaths.size(), 1000));
        if (s.axes < lo || s.axes > hi) return std::nullopt;
    }
    s.source = named.name;
    return s;
}

} // namespace

std::optional<Symmetry> symmetryOfPath(const NamedPath& path, std::string* why)
{
    if (auto preset = presetOfPath(path)) return preset;
    auto s = Symmetry::fromPath(path.path, path.name, why);
    if (s && path.symmetry) s->curve = path.symmetry->curve;
    return s;
}

int activeSymmetryPath(const Document& doc)
{
    for (size_t i = 0; i < doc.paths.size(); ++i)
        if (doc.paths[i].symmetry && doc.paths[i].symmetry->active) return static_cast<int>(i);
    return -1;
}

std::optional<Symmetry> activeSymmetry(const Document& doc)
{
    if (const int i = activeSymmetryPath(doc); i >= 0) return symmetryOfPath(doc.paths[static_cast<size_t>(i)]);
    if (!doc.symmetryLayer) return std::nullopt;
    for (const Layer& l : doc.layers())
        if (l.uid == doc.symmetryLayer && l.vmask) {
            auto axis = Symmetry::fromPath(l.vmask->path, l.name);
            if (axis) axis->layer = l.uid;
            return axis;
        }
    return std::nullopt;
}

void deactivateSymmetry(Document& doc)
{
    for (NamedPath& p : doc.paths)
        if (p.symmetry) p.symmetry->active = false;
    doc.symmetryLayer = 0;
}

void dropLostSymmetry(Document& doc)
{
    if ((doc.symmetryLayer || activeSymmetryPath(doc) >= 0) && !activeSymmetry(doc)) deactivateSymmetry(doc);
}

Path presetPath(const Symmetry& s, int width, int height)
{
    const double w = width * 0.75, h = height * 0.75, ox = s.cx - w / 2, oy = s.cy - h / 2;
    Symmetry local = s;
    local.cx = w / 2;
    local.cy = h / 2;
    Path out;
    for (const auto& sg : local.segments(w, h))
        out.subpaths.push_back({false, {Knot::corner(sg[0] + ox, sg[1] + oy), Knot::corner(sg[2] + ox, sg[3] + oy)}});
    return out;
}

Path curvePath(SymmetryCurve curve, int width, int height)
{
    const double cx = width / 2.0, cy = height / 2.0, w = width * 0.75, h = height * 0.75, side = std::min(w, h);
    if (!(side > 0)) return {};
    // Une courbe paramétrée, un nœud par pas : ses poignées suivent la dérivée (Hermite)
    const auto drawn = [&](int steps, bool closed, auto point, auto slope) {
        Subpath sub;
        sub.closed = closed;
        for (int i = 0; i < steps + !closed; ++i) {
            const double t = static_cast<double>(i) / steps;
            const auto [x, y] = point(t);
            const auto [dx, dy] = slope(t);
            Knot k = Knot::corner(cx + x, cy + y);
            const double third = 1.0 / (3 * steps);
            if (i > 0 || closed) k.in = {cx + x - dx * third, cy + y - dy * third};
            if (i < steps || closed) k.out = {cx + x + dx * third, cy + y + dy * third};
            k.smooth = true;
            sub.knots.push_back(k);
        }
        return Path{.subpaths = {std::move(sub)}};
    };
    using P = std::pair<double, double>;
    switch (curve) {
    case SymmetryCurve::Wavy: {
        const double turn = 4 * kPi, wide = side / 8; // deux ondes
        return drawn(16, false, [=](double t) { return P{wide * std::sin(turn * t), (t - 0.5) * h}; },
                     [=](double t) { return P{wide * turn * std::cos(turn * t), h}; });
    }
    case SymmetryCurve::Circle: {
        const double r = side / 2, turn = 2 * kPi;
        return drawn(8, true, [=](double t) { return P{r * std::sin(turn * t), -r * std::cos(turn * t)}; },
                     [=](double t) { return P{r * turn * std::cos(turn * t), r * turn * std::sin(turn * t)}; });
    }
    case SymmetryCurve::Spiral: {
        const double r = side / 2, turn = 6 * kPi;
        return drawn(36, false, [=](double t) { return P{r * t * std::cos(turn * t), r * t * std::sin(turn * t)}; },
                     [=](double t) { return P{r * (std::cos(turn * t) - turn * t * std::sin(turn * t)), r * (std::sin(turn * t) + turn * t * std::cos(turn * t))}; });
    }
    case SymmetryCurve::Parallel: break;
    }
    Path out;
    for (const double x : {cx - w / 6, cx + w / 6}) out.subpaths.push_back({false, {Knot::corner(x, cy - h / 2), Knot::corner(x, cy + h / 2)}});
    return out;
}

bool drawsSymmetry(const Symmetry& s, const NamedPath& path)
{
    const auto drawn = presetOfPath(path);
    if (!drawn || drawn->mode != s.mode || drawn->axes != s.axes) return false;
    const auto close = [](double a, double b) { return std::abs(a - b) <= 1e-6 * std::max({std::abs(a), std::abs(b), 1.0}); };
    // Les axes sont des droites : un demi-tour les redonne. Les rayons du radial demandent un tour entier.
    const double period = s.mode == SymmetryMode::Radial ? 360 : 180;
    const auto same = [period](double a, double b) {
        const double off = positive(a - b, period);
        return off < 1e-6 || period - off < 1e-6;
    };
    if (!close(s.cx, drawn->cx) || !close(s.cy, drawn->cy) || !same(s.rotation, drawn->rotation)) return false;
    // Une échelle non proportionnelle écarte les autres axes de leur pas régulier alors que le premier reste juste
    std::vector<double> lines, axes;
    for (const Subpath& sp : path.path.subpaths) {
        if (sp.knots.empty()) return false;
        const PathPoint a = sp.knots.front().anchor, b = sp.knots.back().anchor;
        lines.push_back(degrees(std::atan2(b.y - a.y, b.x - a.x)));
    }
    for (const auto& d : s.directions()) axes.push_back(degrees(std::atan2(d[1], d[0])));
    const auto covers = [&](const std::vector<double>& from, const std::vector<double>& to) {
        return std::ranges::all_of(from, [&](double a) { return std::ranges::any_of(to, [&](double b) { return same(a, b); }); });
    };
    return lines.size() == axes.size() && covers(lines, axes) && covers(axes, lines);
}

std::optional<Symmetry> transformedSymmetry(const Symmetry& s, const Affine& m)
{
    const auto directions = s.directions();
    if (s.mode == SymmetryMode::Path || directions.empty()) return std::nullopt;
    const auto turned = [&m](const std::array<double, 2>& d) { return std::array<double, 2>{m.a * d[0] + m.c * d[1], m.b * d[0] + m.d * d[1]}; };
    for (const auto& d : directions)
        if (const auto t = turned(d); !(std::hypot(t[0], t[1]) > 1e-9)) return std::nullopt;
    const auto angle = [&](const std::array<double, 2>& d) {
        const auto t = turned(d);
        return std::atan2(t[1], t[0]);
    };
    double axis = angle(directions[0]);
    if (s.mode == SymmetryMode::Dual) {
        double off = positive(angle(directions[1]) - axis - kPi / 2, kPi);
        if (off > kPi / 2) off -= kPi;
        axis += off / 2;
    }
    Symmetry out = s;
    out.rotation = positive(s.rotation + degrees(axis - std::atan2(directions[0][1], directions[0][0])), 360);
    out.cx = m.a * s.cx + m.c * s.cy + m.tx;
    out.cy = m.b * s.cx + m.d * s.cy + m.ty;
    for (const double v : {out.cx, out.cy, out.rotation})
        if (!std::isfinite(v) || std::abs(v) > kLimit) return std::nullopt;
    return out;
}

std::optional<SymmetryMode> straightPreset(const Path& path)
{
    std::vector<std::array<double, 4>> lines;
    for (const Subpath& s : path.subpaths) {
        if (s.closed || s.knots.size() != 2) return std::nullopt;
        const Knot &a = s.knots[0], &b = s.knots[1];
        if (!(a.out == a.anchor) || !(b.in == b.anchor) || a.anchor == b.anchor) return std::nullopt;
        lines.push_back({a.anchor.x, a.anchor.y, b.anchor.x, b.anchor.y});
    }
    const auto close = [](double a, double b, double scale) { return std::abs(a - b) <= 1e-6 * std::max(scale, 1.0); };
    if (lines.size() == 1) {
        const auto [x0, y0, x1, y1] = lines[0];
        const double scale = std::max(std::abs(x1 - x0), std::abs(y1 - y0));
        return close(x0, x1, scale) ? SymmetryMode::Vertical : close(y0, y1, scale) ? SymmetryMode::Horizontal : SymmetryMode::Diagonal;
    }
    if (lines.size() != 2) return std::nullopt;
    const auto &a = lines[0], &b = lines[1];
    const double adx = a[2] - a[0], ady = a[3] - a[1], bdx = b[2] - b[0], bdy = b[3] - b[1];
    const double la = std::hypot(adx, ady), lb = std::hypot(bdx, bdy), span = std::max(la, lb);
    const bool square = std::abs(adx * bdx + ady * bdy) <= 1e-6 * std::max(la * lb, 1.0);
    const bool middle = close((a[0] + a[2]) / 2, (b[0] + b[2]) / 2, span) && close((a[1] + a[3]) / 2, (b[1] + b[3]) / 2, span);
    return square && middle ? std::optional(SymmetryMode::Dual) : std::nullopt;
}

Affine affineAt(const std::function<std::pair<double, double>(double, double)>& f, double x, double y)
{
    constexpr double h = 1.0 / 64;
    const auto [ox, oy] = f(x, y);
    const auto [rx, ry] = f(x + h, y);
    const auto [lx, ly] = f(x - h, y);
    const auto [bx, by] = f(x, y + h);
    const auto [tx, ty] = f(x, y - h);
    Affine m{(rx - lx) / (2 * h), (ry - ly) / (2 * h), (bx - tx) / (2 * h), (by - ty) / (2 * h), 0, 0};
    m.tx = ox - m.a * x - m.c * y;
    m.ty = oy - m.b * x - m.d * y;
    return m;
}

void redrawSymmetryPath(Document& doc, const std::optional<Symmetry>& before,
                        const std::function<std::pair<double, double>(double, double)>& f, int width, int height)
{
    const int i = activeSymmetryPath(doc);
    if (i < 0 || !before || before->mode == SymmetryMode::Path) return;
    const auto after = transformedSymmetry(*before, affineAt(f, before->cx, before->cy));
    NamedPath& named = doc.paths[static_cast<size_t>(i)];
    if (!after || drawsSymmetry(*after, named)) return;
    if (Path redrawn = presetPath(*after, width, height); !redrawn.subpaths.empty()) named.path = std::move(redrawn);
}

} // namespace img

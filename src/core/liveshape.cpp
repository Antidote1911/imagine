#include "liveshape.h"

#include "layer.h"
#include "shapes.h"

#include <algorithm>
#include <cmath>

namespace img {

bool liveShapeHolds(const LiveShape& s, double x, double y)
{
    const auto [left, top, w, h] = s.rect;
    if (w <= 0 || h <= 0) return false;
    const double l = x - left, r = left + w - x, t = y - top, b = top + h - y;
    if (s.kind == LiveShape::Kind::Ellipse) return std::hypot((l - r) / w, (t - b) / h) <= 1;
    if (s.kind != LiveShape::Kind::Rect || l < 0 || r < 0 || t < 0 || b < 0) return false;
    const auto radii = clampRadii(w, h, s.radii);
    const double dx[4] = {l, r, r, l}, dy[4] = {t, t, b, b};
    for (size_t i = 0; i < 4; ++i)
        if (dx[i] < radii[i] && dy[i] < radii[i] && std::hypot(radii[i] - dx[i], radii[i] - dy[i]) > radii[i]) return false;
    return true;
}

Path livePath(const LiveShape& s)
{
    const auto [x, y, w, h] = s.rect;
    switch (s.kind) {
    case LiveShape::Kind::Ellipse: return ellipseShape(x, y, w, h);
    case LiveShape::Kind::Triangle: return roundCorners(triangleShape(x, y, w, h), s.cornerRadius);
    case LiveShape::Kind::Polygon: {
        // Une étoile n'arrondit que ses pointes (règle de PhotoCraft)
        const bool star = s.starRatio < 1;
        const Path p = s.fillsBox ? polygonInBox(x, y, w, h, s.sides, s.starRatio) : polygonShape(x, y, w, h, s.sides, s.starRatio);
        return roundCorners(p, s.cornerRadius, [star](size_t i) { return !star || i % 2 == 0; });
    }
    case LiveShape::Kind::Line:
        return lineShape({s.from[0], s.from[1]}, {s.to[0], s.to[1]}, s.weight, s.arrowStart, s.arrowEnd, s.arrowWidth, s.arrowLength, s.arrowConcavity);
    case LiveShape::Kind::Rect: break;
    }
    return roundedRectShape(x, y, w, h, s.radii);
}

namespace {

std::array<double, 4> box(double x, double y, double w, double h) { return {std::min(x, x + w), std::min(y, y + h), std::abs(w), std::abs(h)}; }

bool samePath(const Path& made, const Path& path, double tol)
{
    if (made.subpaths.size() != path.subpaths.size() || made.rule != path.rule) return false;
    const auto near = [tol](const PathPoint& a, const PathPoint& b) { return std::abs(a.x - b.x) <= tol && std::abs(a.y - b.y) <= tol; };
    for (size_t i = 0; i < made.subpaths.size(); ++i) {
        const Subpath &m = made.subpaths[i], &p = path.subpaths[i];
        if (m.closed != p.closed || (m.op != p.op && !(m.op == PathOp::Combine && p.op == PathOp::Join)) || m.knots.size() != p.knots.size()) return false;
        for (size_t k = 0; k < m.knots.size(); ++k)
            if (!near(m.knots[k].anchor, p.knots[k].anchor) || !near(m.knots[k].in, p.knots[k].in) || !near(m.knots[k].out, p.knots[k].out)) return false;
    }
    return true;
}

// Échelles le long du trait et en travers, si la transformation garde leur angle droit (arrow_axis_scales)
std::optional<std::pair<double, double>> arrowAxisScales(const std::array<double, 6>& m, const LiveShape& s)
{
    const double dx = s.to[0] - s.from[0], dy = s.to[1] - s.from[1], len = std::hypot(dx, dy);
    if (!std::isfinite(len) || len <= 1e-12) return std::nullopt;
    const double ux = dx / len, uy = dy / len;
    const double ax = m[0] * ux + m[2] * uy, ay = m[1] * ux + m[3] * uy;
    const double px = -m[0] * uy + m[2] * ux, py = -m[1] * uy + m[3] * ux;
    const double axial = std::hypot(ax, ay), perpendicular = std::hypot(px, py);
    if (!std::isfinite(axial) || !std::isfinite(perpendicular) || axial <= 1e-12 || perpendicular <= 1e-12) return std::nullopt;
    if (std::abs(ax * px + ay * py) > 1e-10 * axial * perpendicular) return std::nullopt;
    return std::pair{axial, perpendicular};
}

} // namespace

LiveShape liveRect(double x, double y, double w, double h, std::array<double, 4> radii)
{
    LiveShape s{.kind = LiveShape::Kind::Rect, .rect = box(x, y, w, h)};
    s.radii = radii;
    return s;
}

LiveShape liveEllipse(double x, double y, double w, double h) { return {.kind = LiveShape::Kind::Ellipse, .rect = box(x, y, w, h)}; }

LiveShape liveTriangle(double x, double y, double w, double h, double cornerRadius)
{
    LiveShape s{.kind = LiveShape::Kind::Triangle, .rect = box(x, y, w, h)};
    s.cornerRadius = cornerRadius;
    return s;
}

LiveShape livePolygon(double x, double y, double w, double h, int sides, double starRatio, double cornerRadius, bool fillsBox)
{
    LiveShape s{.kind = LiveShape::Kind::Polygon, .rect = box(x, y, w, h)};
    s.sides = sides;
    s.starRatio = starRatio;
    s.cornerRadius = cornerRadius;
    s.fillsBox = fillsBox;
    return s;
}

LiveShape liveLine(std::array<double, 2> from, std::array<double, 2> to, double weight, bool arrowStart, bool arrowEnd, double arrowWidth,
                   double arrowLength, double arrowConcavity)
{
    LiveShape s{.kind = LiveShape::Kind::Line};
    s.from = from;
    s.to = to;
    s.weight = weight;
    s.arrowStart = arrowStart;
    s.arrowEnd = arrowEnd;
    s.arrowWidth = arrowWidth;
    s.arrowLength = arrowLength;
    s.arrowConcavity = arrowConcavity;
    return s;
}

std::optional<LiveShape> liveIfMatches(const LiveShape& s, const Path& path, double tol)
{
    if (s.kind != LiveShape::Kind::Line && !(s.rect[2] > 0 && s.rect[3] > 0)) return std::nullopt;
    return samePath(livePath(s), path, tol) ? std::optional(s) : std::nullopt;
}

std::optional<LiveShape> liveFromPath(LiveShape::Kind kind, const Path& path, std::array<double, 4> radii, double tol)
{
    const auto b = path.controlBounds();
    if (!b || (kind != LiveShape::Kind::Rect && kind != LiveShape::Kind::Ellipse)) return std::nullopt;
    const auto [x0, y0, x1, y1] = *b;
    const LiveShape s = kind == LiveShape::Kind::Rect ? liveRect(x0, y0, x1 - x0, y1 - y0, radii) : liveEllipse(x0, y0, x1 - x0, y1 - y0);
    return samePath(livePath(s), path, tol) ? std::optional(s) : std::nullopt;
}

namespace {

// Une taille égale au minimum peut tomber à un cheveu dessous après l'échelle (PhotoCraft MIN_TOL)
constexpr double kMinTol = 1e-9;

std::optional<LiveShape> transformLiveRaw(const LiveShape& s, const std::array<double, 6>& m);

} // namespace

std::optional<LiveShape> transformLive(const LiveShape& s, const std::array<double, 6>& m)
{
    // Des pointes devenues plus petites que leurs limites ne se referaient pas pareil : le trait devient un tracé
    auto out = transformLiveRaw(s, m);
    if (out && out->arrows()) {
        const double len = std::hypot(out->to[0] - out->from[0], out->to[1] - out->from[1]);
        if (!(out->weight >= 0) || !(out->arrowWidth >= 0.1 * (1 - kMinTol)) || !(out->arrowLength >= 0.1 * (1 - kMinTol)) || !(len >= 1 - kMinTol))
            return std::nullopt;
    }
    return out;
}

namespace {

std::optional<LiveShape> transformLiveRaw(const LiveShape& s, const std::array<double, 6>& m)
{
    const auto [m0, m1, m2, m3, tx, ty] = m;
    if (!std::all_of(m.begin(), m.end(), [](double v) { return std::isfinite(v); })) return std::nullopt;
    const bool line = s.kind == LiveShape::Kind::Line;
    const double dx = s.to[0] - s.from[0], dy = s.to[1] - s.from[1], len = std::hypot(dx, dy);
    // Un trait à flèches aux réglages hors limites ne se referait pas pareil
    if (s.arrows() && (!(s.weight >= 0) || !(s.arrowWidth >= 0.1 * (1 - kMinTol)) || !(s.arrowLength >= 0.1 * (1 - kMinTol)) || !(len >= 1 - kMinTol)))
        return std::nullopt;
    if (s.arrows() && len > 1e-12 && !arrowAxisScales(m, s)) return std::nullopt;
    const auto pt = [&](const std::array<double, 2>& p) { return std::array<double, 2>{m0 * p[0] + m2 * p[1] + tx, m1 * p[0] + m3 * p[1] + ty}; };
    LiveShape out = s;
    if (std::abs(m1) < 1e-12 && std::abs(m2) < 1e-12 && m0 > 0 && m3 > 0) {
        const auto [x, y, w, h] = s.rect;
        out.rect = {x * m0 + tx, y * m3 + ty, w * m0, h * m3};
        const double k = std::min(m0, m3);
        for (double& r : out.radii) r *= k;
        out.cornerRadius *= k;
        if (line) {
            // L'épaisseur suit l'échelle en travers du trait, la longueur des pointes celle le long du trait
            const double newLen = std::hypot(dx * m0, dy * m3);
            const double across = len > 0 && newLen > 0 ? m0 * m3 * len / newLen : k;
            out.from = pt(s.from);
            out.to = pt(s.to);
            out.weight *= across;
            out.arrowWidth *= across;
            out.arrowLength *= len > 0 ? newLen / len : k;
        }
        return out;
    }
    // Symétries et quarts de tour : le nouveau cadre est l'image de l'ancien ; polygones et triangles changeraient
    // d'orientation, ils deviennent des tracés
    if ((std::abs(m1) < 1e-12 && std::abs(m2) < 1e-12) || (std::abs(m0) < 1e-12 && std::abs(m3) < 1e-12)) {
        const double k = std::min(std::abs(m0) + std::abs(m1), std::abs(m2) + std::abs(m3));
        switch (s.kind) {
        case LiveShape::Kind::Rect:
            if (!std::all_of(s.radii.begin(), s.radii.end(), [&](double r) { return std::abs(r - s.radii[0]) < 1e-9; })) return std::nullopt;
            [[fallthrough]];
        case LiveShape::Kind::Ellipse: {
            const auto [x, y, w, h] = s.rect;
            const auto p = pt({x, y}), q = pt({x + w, y + h});
            out.rect = {std::min(p[0], q[0]), std::min(p[1], q[1]), std::abs(q[0] - p[0]), std::abs(q[1] - p[1])};
            for (double& r : out.radii) r *= k;
            return out;
        }
        case LiveShape::Kind::Line: {
            out.from = pt(s.from);
            out.to = pt(s.to);
            const auto [axial, across] = s.arrows() ? arrowAxisScales(m, s).value_or(std::pair{k, k}) : std::pair{k, k};
            out.weight *= across;
            out.arrowWidth *= across;
            out.arrowLength *= axial;
            return out;
        }
        default: return std::nullopt;
        }
    }
    // Rotation quelconque, ou échelle le long du trait et en travers (L et H d'un trait en biais) : seul le trait
    // reste dynamique, tant que ses deux directions restent perpendiculaires
    if (line) {
        const auto scales = arrowAxisScales(m, s);
        if (!scales) return std::nullopt;
        out.from = pt(s.from);
        out.to = pt(s.to);
        out.weight *= scales->second;
        out.arrowWidth *= scales->second;
        out.arrowLength *= scales->first;
        return out;
    }
    return std::nullopt;
}

} // namespace

namespace {

struct LineFrame {
    std::array<double, 2> from, u, n;
    double length, thickness;
};

std::optional<LineFrame> lineFrame(const LiveShape& s)
{
    if (s.kind != LiveShape::Kind::Line) return std::nullopt;
    const double thickness = s.arrows() ? std::max(s.weight, s.arrowWidth) : s.weight;
    const double dx = s.to[0] - s.from[0], dy = s.to[1] - s.from[1], length = std::hypot(dx, dy);
    if (!std::isfinite(length) || length <= 1e-12 || !std::isfinite(thickness) || !std::isfinite(s.from[0]) || !std::isfinite(s.from[1]))
        return std::nullopt;
    const std::array<double, 2> u{dx / length, dy / length};
    return LineFrame{s.from, u, {-u[1], u[0]}, length, thickness};
}

} // namespace

std::optional<std::pair<double, double>> lineFrameSize(const LiveShape& s)
{
    const auto f = lineFrame(s);
    if (!f) return std::nullopt;
    return std::pair{f->length, f->thickness};
}

std::optional<std::array<double, 6>> lineFrameScale(const LiveShape& s, double length, double thickness)
{
    if (!std::isfinite(length) || !std::isfinite(thickness) || length <= 0 || thickness <= 0) return std::nullopt;
    const auto f = lineFrame(s);
    if (!f || f->thickness <= 1e-12) return std::nullopt;
    const double sa = length / f->length, sp = thickness / f->thickness;
    if (!std::isfinite(sa) || !std::isfinite(sp)) return std::nullopt;
    // M = I + (sa - 1) u uᵀ + (sp - 1) n nᵀ autour du pivot P : x' = M x + (P - M P)
    const auto [u, n] = std::pair{f->u, f->n};
    const double ka = sa - 1, kp = sp - 1;
    const double a = 1 + ka * u[0] * u[0] + kp * n[0] * n[0];
    const double b = ka * u[0] * u[1] + kp * n[0] * n[1];
    const double d = 1 + ka * u[1] * u[1] + kp * n[1] * n[1];
    const double px = f->from[0] - f->thickness / 2 * n[0], py = f->from[1] - f->thickness / 2 * n[1];
    const std::array<double, 6> m{a, b, b, d, px - (a * px + b * py), py - (b * px + d * py)};
    if (!std::all_of(m.begin(), m.end(), [](double v) { return std::isfinite(v); })) return std::nullopt;
    // Trop petit pour ses pointes, le trait perdrait ses réglages : pas de modification (#23414)
    if (!transformLive(s, m) && transformLive(s, {1, 0, 0, 1, 0, 0})) return std::nullopt;
    return m;
}

std::optional<std::pair<double, double>> lineFrameMinSize(const LiveShape& s)
{
    const auto f = lineFrame(s);
    if (!f) return std::nullopt;
    if (!s.arrows()) return std::pair{0.0, 0.0};
    return std::pair{f->length * std::max(1 / f->length, 0.1 / s.arrowLength), f->thickness * (0.1 / s.arrowWidth)};
}

std::optional<LiveShape> lineEndDragged(const LiveShape& s, bool end, std::array<double, 2> at, bool centred)
{
    const auto f = lineFrame(s);
    if (!f) return std::nullopt;
    const double along = (at[0] - f->from[0]) * f->u[0] + (at[1] - f->from[1]) * f->u[1];
    const double reach = end ? along : f->length - along; // distance à l'extrémité qui reste
    const double wanted = centred ? 2 * reach - f->length : reach;
    if (!std::isfinite(wanted)) return std::nullopt;
    // 1 pixel ou le minimum des pointes ; un trait déjà plus court ne raccourcit plus
    const double shortest = std::min(std::max(lineFrameMinSize(s)->first, 1.0), f->length);
    const double length = std::max(wanted, shortest), scale = length / f->length;
    if (std::abs(scale - 1) < 1e-9) return std::nullopt;
    const double first = centred ? (f->length - length) / 2 : end ? 0 : f->length - length;
    const auto point = [&](double d) { return std::array<double, 2>{f->from[0] + f->u[0] * d, f->from[1] + f->u[1] * d}; };
    LiveShape line = s;
    line.from = point(first);
    line.to = point(first + length);
    if (s.arrows()) line.arrowLength = std::clamp(s.arrowLength * scale, 0.1, 50000.0);
    return line;
}

std::optional<std::array<std::array<double, 2>, 2>> lineSides(const LiveShape& s)
{
    const auto f = lineFrame(s);
    if (!f || f->thickness <= 1e-12) return std::nullopt;
    const auto at = [&](double across) {
        return std::array<double, 2>{f->from[0] + f->u[0] * f->length / 2 + f->n[0] * across, f->from[1] + f->u[1] * f->length / 2 + f->n[1] * across};
    };
    return std::array{at(-f->thickness / 2), at(f->thickness / 2)};
}

std::optional<SideDrag> lineSideDragged(const LiveShape& s, bool right, std::array<double, 2> at, bool centred)
{
    constexpr double kThinnest = 0.1; // comme une pointe
    const auto f = lineFrame(s);
    if (!f || f->thickness <= 1e-12) return std::nullopt;
    const double old = f->thickness;
    const double across = (at[0] - f->from[0]) * f->n[0] + (at[1] - f->from[1]) * f->n[1];
    const double reach = right ? across : -across; // distance du côté tiré à l'axe
    double factor = centred ? 2 * reach / old : reach / old + 0.5;
    if (!std::isfinite(factor)) return std::nullopt;
    if (std::abs(factor) < 1e-9) factor = 0; // sur ce qui reste en place : pas au-delà
    factor = std::copysign(std::max(std::abs(factor), std::min(kThinnest, old) / old), factor < 0 ? -1.0 : 1.0);
    if (std::abs(factor - 1) < 1e-9) return std::nullopt;
    const double by = centred ? 0 : (right ? factor - 1 : 1 - factor) * old / 2;
    const auto scaled = [&](double size) { return std::max(size * std::abs(factor), std::min(size, kThinnest)); };
    SideDrag out{s, factor, factor < 0 && !centred}; // autour de son axe, le trait est le même des deux façons
    for (int k = 0; k < 2; ++k) out.line.from[k] += f->n[k] * by, out.line.to[k] += f->n[k] * by;
    out.line.weight = scaled(s.weight);
    if (s.arrows()) out.line.arrowWidth = scaled(s.arrowWidth);
    if (out.line == s || !lineFrame(out.line)) return std::nullopt;
    return out;
}

std::optional<std::array<double, 6>> lineResizeMap(const LiveShape& from, const LiveShape& to, bool turned)
{
    const auto a = lineFrame(from), b = lineFrame(to);
    if (!a || !b) return std::nullopt;
    const double along = b->length / a->length;
    const double across = (a->thickness > 1e-12 ? b->thickness / a->thickness : 1) * (turned ? -1 : 1);
    const auto part = [&](int i, int j) { return along * a->u[i] * a->u[j] + across * a->n[i] * a->n[j]; };
    const double xx = part(0, 0), xy = part(0, 1), yy = part(1, 1);
    const std::array<double, 6> m{xx, xy, xy, yy, b->from[0] - xx * a->from[0] - xy * a->from[1], b->from[1] - xy * a->from[0] - yy * a->from[1]};
    if (!std::ranges::all_of(m, [](double v) { return std::isfinite(v); })) return std::nullopt;
    return m;
}

namespace {

struct CornerAngle {
    PathPoint bisector;
    double half, side; // demi-angle intérieur, plus petit côté
};

std::optional<CornerAngle> cornerAngle(const ShapeCorner& c)
{
    const double l1 = std::hypot(c.prev.x - c.vertex.x, c.prev.y - c.vertex.y), l2 = std::hypot(c.next.x - c.vertex.x, c.next.y - c.vertex.y);
    if (!(l1 > 1e-9) || !(l2 > 1e-9)) return std::nullopt;
    const PathPoint u1{(c.prev.x - c.vertex.x) / l1, (c.prev.y - c.vertex.y) / l1}, u2{(c.next.x - c.vertex.x) / l2, (c.next.y - c.vertex.y) / l2};
    const double half = std::acos(std::clamp(u1.x * u2.x + u1.y * u2.y, -1.0, 1.0)) / 2;
    const double bx = u1.x + u2.x, by = u1.y + u2.y, len = std::hypot(bx, by);
    if (!(half >= 1e-6 && half <= std::acos(0.0) - 1e-6) || len < 1e-9) return std::nullopt;
    return CornerAngle{{bx / len, by / len}, half, std::min(l1, l2)};
}

// Les sommets vifs de la forme, et ceux que son rayon arrondit
std::vector<ShapeCorner> roundedVertices(const LiveShape& s)
{
    LiveShape sharp = s;
    sharp.radii = {};
    sharp.cornerRadius = 0;
    const Path p = livePath(sharp);
    std::vector<ShapeCorner> out;
    if (p.subpaths.empty()) return out;
    const auto& k = p.subpaths[0].knots;
    const bool star = s.kind == LiveShape::Kind::Polygon && s.starRatio < 1;
    for (size_t i = 0, n = k.size(); i < n; i += star ? 2 : 1)
        out.push_back({k[i].anchor, k[(i + n - 1) % n].anchor, k[(i + 1) % n].anchor, std::max(s.cornerRadius, 0.0)});
    return out;
}

} // namespace

PathPoint ShapeCorner::step() const
{
    const auto a = cornerAngle(*this);
    if (!a) return {0, 0};
    return {a->bisector.x / std::sin(a->half), a->bisector.y / std::sin(a->half)};
}

double ShapeCorner::maxRadius() const
{
    const auto a = cornerAngle(*this);
    return a ? a->side / 2 * std::tan(a->half) : 0;
}

std::optional<ShapeCorners> shapeCorners(const LiveShape& s)
{
    if (s.kind == LiveShape::Kind::Ellipse || s.kind == LiveShape::Kind::Line || !(s.rect[2] > 0 && s.rect[3] > 0)) return std::nullopt;
    ShapeCorners out;
    if (s.kind == LiveShape::Kind::Rect) {
        const auto [x, y, w, h] = s.rect;
        const PathPoint v[4] = {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}};
        for (size_t i = 0; i < 4; ++i) out.corners.push_back({v[i], v[(i + 3) % 4], v[(i + 1) % 4], s.radii[i]});
        out.individual = true;
        return out;
    }
    out.corners = roundedVertices(s);
    if (s.kind == LiveShape::Kind::Polygon && s.starRatio >= 1 && out.corners.size() > 1) out.corners.resize(1);
    return out;
}

double sharedCornerRadius(const LiveShape& s, double radius)
{
    if (s.kind != LiveShape::Kind::Polygon && s.kind != LiveShape::Kind::Triangle) return radius;
    for (const ShapeCorner& c : roundedVertices(s))
        if (const double m = c.maxRadius(); m > 0) radius = std::min(radius, m);
    return radius;
}

double lineAngle(const LiveShape& s)
{
    return std::atan2(s.to[1] - s.from[1], s.to[0] - s.from[0]) * 180 / 3.14159265358979323846;
}

const LiveShape* liveShape(const VectorMask& m)
{
    return m.live && m.path == m.liveStamp ? &*m.live : nullptr;
}

void setLiveShape(VectorMask& m, const LiveShape& s)
{
    m.path = livePath(s);
    m.live = s;
    m.liveStamp = m.path;
}

void mapVectorMask(VectorMask& m, const std::function<std::pair<double, double>(double, double)>& f)
{
    const LiveShape* live = liveShape(m);
    std::optional<LiveShape> next;
    if (live) {
        // L'affinité tirée de trois coins du cadre du tracé, vérifiée sur le quatrième et le centre (une déformation n'en
        // est pas une)
        const auto cb = m.path.controlBounds();
        const double x = cb ? (*cb)[0] : 0, y = cb ? (*cb)[1] : 0, w = cb ? (*cb)[2] - x : 0, h = cb ? (*cb)[3] - y : 0;
        if (w > 0 && h > 0) {
            const auto [ax, ay] = f(x, y);
            const auto [bx, by] = f(x + w, y);
            const auto [cx, cy] = f(x, y + h);
            const double a = (bx - ax) / w, b = (by - ay) / w, c = (cx - ax) / h, d = (cy - ay) / h;
            const std::array<double, 6> t{a, b, c, d, ax - a * x - c * y, ay - b * x - d * y};
            const auto affine = [&](double px, double py) {
                const auto [qx, qy] = f(px, py);
                const double ex = t[0] * px + t[2] * py + t[4], ey = t[1] * px + t[3] * py + t[5];
                return std::abs(qx - ex) <= 1e-6 * (1 + std::abs(ex)) && std::abs(qy - ey) <= 1e-6 * (1 + std::abs(ey));
            };
            if (affine(x + w, y + h) && affine(x + w / 2, y + h / 2)) next = transformLive(*live, t);
        }
    }
    mapPath(m.path, f);
    m.live = next;
    m.liveStamp = next ? m.path : Path{};
}

void followLiveShape(VectorMask& m)
{
    if (!m.live || m.path == m.liveStamp) return;
    // Le tracé déplacé d'un bloc : la forme suit le déplacement de son premier point
    const Path made = livePath(*m.live);
    std::optional<LiveShape> n;
    if (!made.subpaths.empty() && !made.subpaths[0].knots.empty() && !m.path.subpaths.empty() && !m.path.subpaths[0].knots.empty()) {
        const PathPoint a = made.subpaths[0].knots[0].anchor, b = m.path.subpaths[0].knots[0].anchor;
        if (auto moved = transformLive(*m.live, {1, 0, 0, 1, b.x - a.x, b.y - a.y})) n = liveIfMatches(*moved, m.path);
    }
    if (n) {
        m.live = n;
        m.liveStamp = m.path;
    } else {
        m.live.reset();
        m.liveStamp = {};
    }
}

void translateVectorMask(VectorMask& m, double dx, double dy)
{
    mapVectorMask(m, [dx, dy](double x, double y) { return std::pair{x + dx, y + dy}; });
}

} // namespace img

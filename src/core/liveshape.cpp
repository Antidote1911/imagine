#include "liveshape.h"

#include "layer.h"
#include "shapes.h"

#include <algorithm>
#include <cmath>

namespace img {

Path livePath(const LiveShape& s)
{
    const auto [x, y, w, h] = s.rect;
    switch (s.kind) {
    case LiveShape::Kind::Ellipse: return ellipseShape(x, y, w, h);
    case LiveShape::Kind::Rect: break;
    }
    return roundedRectShape(x, y, w, h, s.radii);
}

LiveShape liveRect(double x, double y, double w, double h, std::array<double, 4> radii)
{
    return {LiveShape::Kind::Rect, {std::min(x, x + w), std::min(y, y + h), std::abs(w), std::abs(h)}, radii};
}

LiveShape liveEllipse(double x, double y, double w, double h)
{
    return {LiveShape::Kind::Ellipse, {std::min(x, x + w), std::min(y, y + h), std::abs(w), std::abs(h)}, {}};
}

std::optional<LiveShape> liveFromPath(LiveShape::Kind kind, const Path& path, std::array<double, 4> radii, double tol)
{
    const auto b = path.controlBounds();
    if (!b) return std::nullopt;
    const auto [x0, y0, x1, y1] = *b;
    const LiveShape s = kind == LiveShape::Kind::Rect ? liveRect(x0, y0, x1 - x0, y1 - y0, radii) : liveEllipse(x0, y0, x1 - x0, y1 - y0);
    const Path made = livePath(s);
    if (made.subpaths.size() != path.subpaths.size() || made.rule != path.rule) return std::nullopt;
    const auto near = [tol](const PathPoint& a, const PathPoint& b) { return std::abs(a.x - b.x) <= tol && std::abs(a.y - b.y) <= tol; };
    for (size_t i = 0; i < made.subpaths.size(); ++i) {
        const Subpath &m = made.subpaths[i], &p = path.subpaths[i];
        if (m.closed != p.closed || m.op != p.op || m.knots.size() != p.knots.size()) return std::nullopt;
        for (size_t k = 0; k < m.knots.size(); ++k)
            if (!near(m.knots[k].anchor, p.knots[k].anchor) || !near(m.knots[k].in, p.knots[k].in) || !near(m.knots[k].out, p.knots[k].out)) return std::nullopt;
    }
    return s;
}

std::optional<LiveShape> transformLive(const LiveShape& s, const std::array<double, 6>& m)
{
    const auto [m0, m1, m2, m3, tx, ty] = m;
    if (!std::all_of(m.begin(), m.end(), [](double v) { return std::isfinite(v); })) return std::nullopt;
    LiveShape out = s;
    if (std::abs(m1) < 1e-12 && std::abs(m2) < 1e-12 && m0 > 0 && m3 > 0) {
        const auto [x, y, w, h] = s.rect;
        out.rect = {x * m0 + tx, y * m3 + ty, w * m0, h * m3};
        const double k = std::min(m0, m3);
        for (double& r : out.radii) r *= k;
        return out;
    }
    // Symétries et quarts de tour : le nouveau cadre est l'image de l'ancien
    if ((std::abs(m1) < 1e-12 && std::abs(m2) < 1e-12) || (std::abs(m0) < 1e-12 && std::abs(m3) < 1e-12)) {
        if (s.kind == LiveShape::Kind::Rect && !std::all_of(s.radii.begin(), s.radii.end(), [&](double r) { return std::abs(r - s.radii[0]) < 1e-9; }))
            return std::nullopt;
        const auto pt = [&](double px, double py) { return std::pair{m0 * px + m2 * py + tx, m1 * px + m3 * py + ty}; };
        const auto [x, y, w, h] = s.rect;
        const auto [px, py] = pt(x, y);
        const auto [qx, qy] = pt(x + w, y + h);
        out.rect = {std::min(px, qx), std::min(py, qy), std::abs(qx - px), std::abs(qy - py)};
        const double k = std::min(std::abs(m0) + std::abs(m1), std::abs(m2) + std::abs(m3));
        for (double& r : out.radii) r *= k;
        return out;
    }
    return std::nullopt;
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
        // L'affinité tirée de trois coins du cadre, vérifiée sur le quatrième et le centre (une déformation n'en est pas une)
        const auto [x, y, w, h] = live->rect;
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
    if (auto n = liveFromPath(m.live->kind, m.path, m.live->radii, 1e-6)) {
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

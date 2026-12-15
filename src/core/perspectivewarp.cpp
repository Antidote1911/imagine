#include "perspectivewarp.h"

#include "document.h"
#include "geometry.h"
#include "layermask.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace img {

namespace {

constexpr double kLinkEps = 0.5;

bool near(const std::array<double, 2>& a, const std::array<double, 2>& b) { return std::abs(a[0] - b[0]) <= kLinkEps && std::abs(a[1] - b[1]) <= kLinkEps; }

std::optional<Homography> unitToQuad(const Quad& q) { return Homography::rectToQuad({0, 0, 1, 1}, q); }

// L'arête k va du coin k au coin k + 1 : (point de l'arête en coordonnées du plan, poids de sa correction)
std::pair<std::array<double, 2>, double> edgeUv(int k, double u, double v)
{
    switch (k) {
    case 0: return {{u, 0}, 1 - v};
    case 1: return {{1, v}, u};
    case 2: return {{u, 1}, v};
    default: return {{0, v}, 1 - u};
    }
}

double distToQuad(const Quad& q, double x, double y)
{
    double best = std::numeric_limits<double>::max();
    for (int k = 0; k < 4; ++k) {
        const auto& a = q[static_cast<size_t>(k)];
        const auto& b = q[static_cast<size_t>((k + 1) % 4)];
        const double dx = b[0] - a[0], dy = b[1] - a[1], l2 = dx * dx + dy * dy;
        const double t = l2 > 0 ? std::clamp(((x - a[0]) * dx + (y - a[1]) * dy) / l2, 0.0, 1.0) : 0.0;
        best = std::min(best, std::hypot(a[0] + t * dx - x, a[1] + t * dy - y));
    }
    return best;
}

} // namespace

std::vector<std::vector<std::pair<int, int>>> linkedCorners(const std::vector<PerspectivePlane>& planes)
{
    std::vector<std::vector<std::pair<int, int>>> groups;
    for (size_t pi = 0; pi < planes.size(); ++pi)
        for (int ci = 0; ci < 4; ++ci) {
            const auto& c = planes[pi].src[static_cast<size_t>(ci)];
            auto g = std::find_if(groups.begin(), groups.end(), [&](const auto& gr) {
                return near(planes[static_cast<size_t>(gr[0].first)].src[static_cast<size_t>(gr[0].second)], c);
            });
            if (g != groups.end()) g->emplace_back(static_cast<int>(pi), ci);
            else groups.push_back({{static_cast<int>(pi), ci}});
        }
    return groups;
}

void unifyPlanes(std::vector<PerspectivePlane>& planes)
{
    for (const auto& g : linkedCorners(planes)) {
        if (g.size() < 2) continue;
        const double n = static_cast<double>(g.size());
        std::array<double, 2> s{0, 0}, d{0, 0};
        for (const auto& [p, c] : g) {
            const auto& pl = planes[static_cast<size_t>(p)];
            s = {s[0] + pl.src[static_cast<size_t>(c)][0] / n, s[1] + pl.src[static_cast<size_t>(c)][1] / n};
            d = {d[0] + pl.dst[static_cast<size_t>(c)][0] / n, d[1] + pl.dst[static_cast<size_t>(c)][1] / n};
        }
        for (const auto& [p, c] : g) {
            planes[static_cast<size_t>(p)].src[static_cast<size_t>(c)] = s;
            planes[static_cast<size_t>(p)].dst[static_cast<size_t>(c)] = d;
        }
    }
}

void straightenPlanes(std::vector<PerspectivePlane>& planes, Straighten how)
{
    unifyPlanes(planes);
    const auto groups = linkedCorners(planes);
    const auto groupOf = [&](int p, int c) {
        for (size_t g = 0; g < groups.size(); ++g)
            if (std::find(groups[g].begin(), groups[g].end(), std::pair{p, c}) != groups[g].end()) return g;
        return size_t(0);
    };
    std::vector<std::array<double, 2>> pos;
    for (const auto& g : groups) pos.push_back(planes[static_cast<size_t>(g[0].first)].dst[static_cast<size_t>(g[0].second)]);
    for (size_t p = 0; p < planes.size(); ++p)
        for (int k = 0; k < 4; ++k) {
            const size_t a = groupOf(static_cast<int>(p), k), b = groupOf(static_cast<int>(p), (k + 1) % 4);
            const auto pa = pos[a], pb = pos[b];
            const double dx = std::abs(pb[0] - pa[0]), dy = std::abs(pb[1] - pa[1]);
            if (dy <= dx && (how == Straighten::Horizontal || how == Straighten::Auto)) {
                const double y = (pa[1] + pb[1]) / 2;
                pos[a][1] = pos[b][1] = y;
            } else if (dx < dy && (how == Straighten::Vertical || how == Straighten::Auto)) {
                const double x = (pa[0] + pb[0]) / 2;
                pos[a][0] = pos[b][0] = x;
            }
        }
    for (size_t g = 0; g < groups.size(); ++g)
        for (const auto& [p, c] : groups[g]) planes[static_cast<size_t>(p)].dst[static_cast<size_t>(c)] = pos[g];
}

bool perspectiveIdentity(const std::vector<PerspectivePlane>& planes)
{
    for (const auto& p : planes)
        for (size_t c = 0; c < 4; ++c)
            if (std::abs(p.src[c][0] - p.dst[c][0]) >= 1e-9 || std::abs(p.src[c][1] - p.dst[c][1]) >= 1e-9) return false;
    return true;
}

std::array<double, 2> planePoint(const PerspectivePlane& p, double u, double v, bool dst)
{
    const Quad& q = dst ? p.dst : p.src;
    const auto h = unitToQuad(q);
    if (!h) return q[0];
    const auto [x, y] = h->apply(u, v);
    return {x, y};
}

std::optional<PerspectiveMap> PerspectiveMap::make(const std::vector<PerspectivePlane>& input)
{
    if (input.empty()) return std::nullopt;
    std::vector<PerspectivePlane> planes = input;
    unifyPlanes(planes);
    PerspectiveMap m;
    for (size_t i = 0; i < planes.size(); ++i) {
        const PerspectivePlane& p = planes[i];
        const auto src = unitToQuad(p.src);
        const auto dst = unitToQuad(p.dst);
        if (!src || !dst) return std::nullopt;
        const auto inv = src->inverted();
        if (!inv) return std::nullopt;
        Plane pm{*src, *inv, *dst, p.src, {-1, -1, -1, -1}};
        for (int k = 0; k < 4; ++k) {
            const auto& a = p.src[static_cast<size_t>(k)];
            const auto& b = p.src[static_cast<size_t>((k + 1) % 4)];
            for (size_t j = 0; j < planes.size() && pm.shared[static_cast<size_t>(k)] < 0; ++j) {
                if (j == i) continue;
                for (int e = 0; e < 4; ++e) {
                    const auto& c = planes[j].src[static_cast<size_t>(e)];
                    const auto& d = planes[j].src[static_cast<size_t>((e + 1) % 4)];
                    if ((near(a, c) && near(b, d)) || (near(a, d) && near(b, c))) {
                        pm.shared[static_cast<size_t>(k)] = static_cast<int>(j);
                        break;
                    }
                }
            }
        }
        m.planes_.push_back(pm);
    }
    return m;
}

std::pair<double, double> PerspectiveMap::map(double x, double y) const
{
    // Le plan qui contient le point, sinon le plus proche
    size_t i = 0;
    double u = 0, v = 0, best = std::numeric_limits<double>::max();
    bool inside = false;
    for (size_t k = 0; k < planes_.size() && !inside; ++k) {
        const auto [pu, pv] = planes_[k].srcInv.apply(x, y);
        if (pu >= -1e-9 && pu <= 1 + 1e-9 && pv >= -1e-9 && pv <= 1 + 1e-9) {
            i = k, u = pu, v = pv, inside = true;
            break;
        }
        if (const double d = distToQuad(planes_[k].quad, x, y); d < best) best = d, i = k, u = pu, v = pv;
    }
    const Plane& pm = planes_[i];
    auto [ox, oy] = pm.dst.apply(u, v);
    if (!std::isfinite(ox) || !std::isfinite(oy)) return {x, y};
    const double cu = std::clamp(u, 0.0, 1.0), cv = std::clamp(v, 0.0, 1.0);
    for (int k = 0; k < 4; ++k) {
        const int j = pm.shared[static_cast<size_t>(k)];
        if (j < 0) continue;
        const auto [e, w] = edgeUv(k, cu, cv);
        if (w <= 0) continue;
        const auto mine = pm.dst.apply(e[0], e[1]);
        const auto [qx, qy] = pm.src.apply(e[0], e[1]);
        const Plane& other = planes_[static_cast<size_t>(j)];
        const auto [ou, ov] = other.srcInv.apply(qx, qy);
        const auto theirs = other.dst.apply(ou, ov);
        ox += w * ((mine.first + theirs.first) / 2 - mine.first);
        oy += w * ((mine.second + theirs.second) / 2 - mine.second);
    }
    return {ox, oy};
}

Layer perspectiveWarpedLayer(const Layer& source, const PerspectiveMap& map, Resample method)
{
    const Rect b = contentBounds(source);
    if (b.empty()) return source;
    return forwardWarpedLayer(source, {double(b.x), double(b.y), double(b.right()), double(b.bottom())}, [&map](double x, double y) { return map.map(x, y); }, method);
}

void perspectiveWarpLayerMask(LayerMask& mask, const PerspectiveMap& map, Resample method)
{
    setMaskFromLayer(mask, perspectiveWarpedLayer(maskAsLayer(mask), map, method));
}

} // namespace img

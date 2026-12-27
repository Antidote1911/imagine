#include "vanishing.h"

#include "layer.h"
#include "mask.h"


#include <algorithm>
#include <cmath>
#include <numbers>

namespace img {

namespace {

using V3 = std::array<double, 3>;
using P2 = std::array<double, 2>;

V3 sub(V3 a, V3 b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
V3 add(V3 a, V3 b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
V3 mul(V3 a, double k) { return {a[0] * k, a[1] * k, a[2] * k}; }
double dot(V3 a, V3 b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V3 cross(V3 a, V3 b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
V3 norm(V3 a) { return mul(a, 1 / std::max(std::sqrt(dot(a, a)), 1e-300)); }

// Intersection des droites (a, b) et (c, d) en coordonnées homogènes
V3 meet(P2 a, P2 b, P2 c, P2 d) { return cross(cross({a[0], a[1], 1}, {b[0], b[1], 1}), cross({c[0], c[1], 1}, {d[0], d[1], 1})); }

// Le virage de chaque coin (sinus de l'angle entre côtés consécutifs, positif dans le sens horaire à l'écran) ; vide si un
// côté fait moins d'un pixel ou si un coin n'est pas fini
std::optional<std::array<double, 4>> turns(const Quad& q)
{
    for (const auto& p : q)
        for (double v : p)
            if (!std::isfinite(v) || std::abs(v) > 1e9) return std::nullopt;
    const auto e = [&](int i) { return P2{q[(i + 1) % 4][0] - q[i][0], q[(i + 1) % 4][1] - q[i][1]}; };
    std::array<double, 4> out{};
    for (int i = 0; i < 4; ++i) {
        const P2 a = e(i), b = e((i + 1) % 4);
        const double la = std::hypot(a[0], a[1]), lb = std::hypot(b[0], b[1]);
        if (la < 1 || lb < 1) return std::nullopt;
        out[i] = (a[0] * b[1] - a[1] * b[0]) / (la * lb);
    }
    return out;
}

bool finiteVp(V3 v) { return std::abs(v[2]) > 1e-9 * std::max(std::abs(v[0]) + std::abs(v[1]), 1.0); }

P2 metric(const Homography& inv, std::pair<double, double> l, P2 p)
{
    const auto [u, v] = inv.apply(p[0], p[1]);
    return {u * l.first, v * l.second};
}

// Le cadre fixe d'un tracé du tampon : plans source et destination, décalage réel de la source et rayon, fixés à l'ancre
struct CloneFrame {
    Homography hs, hd, hdInv;
    std::pair<double, double> ls, ld;
    P2 offset{};
    double rM = 1;

    static std::optional<CloneFrame> make(const VpScene& scene, P2 source, P2 anchor, double size)
    {
        const auto ps = scene.planeAt(source), pd = scene.planeAt(anchor);
        if (!ps || !pd) return std::nullopt;
        const auto fs = scene.frame(*ps), fd = scene.frame(*pd);
        if (!fs || !fd) return std::nullopt;
        CloneFrame f;
        f.hs = std::get<0>(*fs);
        f.ls = {std::get<1>(*fs), std::get<2>(*fs)};
        f.hd = std::get<0>(*fd);
        f.ld = {std::get<1>(*fd), std::get<2>(*fd)};
        const auto hsInv = f.hs.inverted(), hdInv = f.hd.inverted();
        if (!hsInv || !hdInv) return std::nullopt;
        f.hdInv = *hdInv;
        const P2 ms = metric(*hsInv, f.ls, source), md0 = metric(f.hdInv, f.ld, anchor);
        // Le rayon en mesures réelles, d'après la taille dans l'image à l'ancre
        const P2 probe = metric(f.hdInv, f.ld, {anchor[0] + size / 2, anchor[1]});
        f.rM = std::max(std::hypot(probe[0] - md0[0], probe[1] - md0[1]), 1e-9);
        f.offset = {ms[0] - md0[0], ms[1] - md0[1]};
        if (!(std::isfinite(f.offset[0]) && std::isfinite(f.offset[1]) && std::isfinite(f.rM))) return std::nullopt;
        return f;
    }
    P2 sourceOf(P2 p) const
    {
        const P2 m = metric(hdInv, ld, p);
        const auto [x, y] = hs.apply((m[0] + offset[0]) / ls.first, (m[1] + offset[1]) / ls.second);
        return {x, y};
    }
};

} // namespace

std::optional<std::array<double, 2>> VpLifted::project(std::array<double, 3> x) const
{
    if (x[2] <= 1e-9) return std::nullopt;
    return P2{center[0] + focal * x[0] / x[2], center[1] + focal * x[1] / x[2]};
}

std::pair<double, double> VpLifted::lengths() const
{
    const auto l = [](V3 a, V3 b) { return std::sqrt(dot(sub(a, b), sub(a, b))); };
    return {(l(pts[0], pts[1]) + l(pts[3], pts[2])) / 2, (l(pts[0], pts[3]) + l(pts[1], pts[2])) / 2};
}

std::optional<Homography> VpPlane::homography() const { return Homography::rectToQuad({0, 0, 1, 1}, corners); }

std::optional<double> VpPlane::focal(std::array<double, 2> c) const
{
    const Quad& q = corners;
    const V3 v1 = meet(q[0], q[1], q[3], q[2]), v2 = meet(q[0], q[3], q[1], q[2]);
    if (std::abs(v1[2]) < 1e-9 || std::abs(v2[2]) < 1e-9) return std::nullopt;
    const P2 a{v1[0] / v1[2] - c[0], v1[1] / v1[2] - c[1]}, b{v2[0] / v2[2] - c[0], v2[1] / v2[2] - c[1]};
    const double f2 = -(a[0] * b[0] + a[1] * b[1]);
    if (!(f2 > 1)) return std::nullopt;
    return std::sqrt(f2);
}

VpLifted VpPlane::lift(double f, std::array<double, 2> c) const
{
    const auto ray = [&](P2 p) { return V3{(p[0] - c[0]) / f, (p[1] - c[1]) / f, 1}; };
    const Quad& q = corners;
    // Directions de fuite (ou des côtés quand ils sont parallèles dans l'image)
    const auto dir = [&](P2 a, P2 b, P2 cc, P2 d) {
        const V3 v = meet(a, b, cc, d);
        if (std::abs(v[2]) < 1e-9 * std::max(std::abs(v[0]) + std::abs(v[1]), 1.0)) return norm({v[0], v[1], 0});
        return norm(ray({v[0] / v[2], v[1] / v[2]}));
    };
    const V3 d1 = dir(q[0], q[1], q[3], q[2]), d2 = dir(q[0], q[3], q[1], q[2]);
    V3 n = norm(cross(d1, d2));
    if (n[2] < 0) n = mul(n, -1);
    VpLifted out;
    out.focal = f;
    out.center = c;
    for (int i = 0; i < 4; ++i) {
        const V3 r = ray(q[i]);
        out.pts[i] = mul(r, 1 / std::max(std::abs(dot(n, r)), 1e-9));
    }
    return out;
}

VpCheck VpPlane::check(std::array<double, 2> center) const
{
    const auto t = turns(corners);
    if (!t) return VpCheck::Invalid;
    const bool sameSign = std::ranges::all_of(*t, [](double v) { return v > 0; }) || std::ranges::all_of(*t, [](double v) { return v < 0; });
    double minTurn = 1e300;
    for (double v : *t) minTurn = std::min(minTurn, std::abs(v));
    if (!sameSign || minTurn < std::sin(std::numbers::pi / 180) || !homography()) return VpCheck::Invalid;
    if (minTurn < std::sin(10 * std::numbers::pi / 180)) return VpCheck::Questionable;
    // Deux points de fuite finis, mais aucune focale réelle ne leur convient
    const Quad& q = corners;
    if (finiteVp(meet(q[0], q[1], q[3], q[2])) && finiteVp(meet(q[0], q[3], q[1], q[2])) && !focal(center)) return VpCheck::Questionable;
    return VpCheck::Valid;
}

VpPlane VpPlane::normalized() const
{
    Quad q = corners;
    if (const auto t = turns(q); t && (*t)[0] + (*t)[1] + (*t)[2] + (*t)[3] < 0) q = {q[0], q[3], q[2], q[1]};
    int first = 0;
    for (int i = 1; i < 4; ++i)
        if (q[i][0] + q[i][1] < q[first][0] + q[first][1]) first = i;
    return {{q[first], q[(first + 1) % 4], q[(first + 2) % 4], q[(first + 3) % 4]}};
}

VpScene VpScene::make(const VpPlane& first, std::array<double, 2> center, std::optional<double> focal, double fallback)
{
    VpScene s;
    s.center = center;
    if (focal && *focal > 1) s.focal = *focal;
    else s.focal = first.focal(center).value_or(fallback);
    s.planes.push_back(first);
    return s;
}

std::optional<size_t> VpScene::tearOff(size_t from, VpEdge edge, double angle, double depth)
{
    if (from >= planes.size()) return std::nullopt;
    const VpLifted lf = lifted(from);
    const auto& p = lf.pts;
    // Extrémités du bord (a → b, sens horaire) et direction vers l'intérieur du parent
    int ia = 0, ib = 1, ic = 3;
    switch (edge) {
    case VpEdge::Top: ia = 0, ib = 1, ic = 3; break;
    case VpEdge::Right: ia = 1, ib = 2, ic = 0; break;
    case VpEdge::Bottom: ia = 2, ib = 3, ic = 1; break;
    case VpEdge::Left: ia = 3, ib = 0, ic = 2; break;
    }
    const V3 a = p[ia], b = p[ib];
    const V3 axis = norm(sub(b, a));
    const V3 inward = sub(p[ic], p[ia]);
    const double len = std::sqrt(dot(inward, inward)) * std::max(depth, 0.05);
    // Le nouveau plan prolonge vers l'extérieur, tourné autour du bord de 180° − angle ; des deux sens, celui qui fait face
    // à l'appareil avec le parent devant lui (un coin de pièce, comme Photoshop)
    const V3 out = mul(norm(inward), -1);
    const double th = (180 - angle) * std::numbers::pi / 180;
    std::optional<std::pair<double, std::array<P2, 4>>> best;
    for (double sgn : {1.0, -1.0}) {
        const double s = std::sin(sgn * th), c = std::cos(sgn * th);
        const V3 rot = add(add(mul(out, c), mul(cross(axis, out), s)), mul(axis, dot(axis, out) * (1 - c)));
        const V3 a2 = add(a, mul(rot, len)), b2 = add(b, mul(rot, len));
        const auto pa = lf.project(a), pb = lf.project(b), pa2 = lf.project(a2), pb2 = lf.project(b2);
        if (!pa || !pb || !pa2 || !pb2) continue;
        V3 n2 = norm(cross(sub(b, a), sub(a2, a)));
        if (dot(n2, a) > 0) n2 = mul(n2, -1);
        const double score = dot(n2, inward);
        if (!best || score > best->first) best = std::pair{score, std::array<P2, 4>{*pa, *pb, *pa2, *pb2}};
    }
    if (!best) return std::nullopt;
    const auto [pa, pb, pa2, pb2] = best->second;
    // Coins dans le sens horaire depuis le haut gauche du nouveau plan
    Quad corners;
    switch (edge) {
    case VpEdge::Top: corners = {pa2, pb2, pb, pa}; break;
    case VpEdge::Right: corners = {pa, pa2, pb2, pb}; break;
    case VpEdge::Bottom: corners = {pb, pa, pa2, pb2}; break;
    case VpEdge::Left: corners = {pb2, pb, pa, pa2}; break;
    }
    planes.push_back({corners});
    return planes.size() - 1;
}

std::optional<std::tuple<Homography, double, double>> VpScene::frame(size_t i) const
{
    const auto h = planes[i].homography();
    if (!h) return std::nullopt;
    const auto [lu, lv] = lifted(i).lengths();
    return std::tuple{*h, lu, lv};
}

std::optional<size_t> VpScene::planeAt(std::array<double, 2> p) const
{
    for (size_t i = planes.size(); i-- > 0;) {
        const auto h = planes[i].homography();
        if (!h) continue;
        const auto inv = h->inverted();
        if (!inv) continue;
        const auto [u, v] = inv->apply(p[0], p[1]);
        if (u >= 0 && u <= 1 && v >= 0 && v <= 1) return i;
    }
    return std::nullopt;
}

std::optional<VpScene> vpScene(const std::vector<VpPlaneSpec>& planes, Rect canvas, std::optional<double> focal, std::string* error)
{
    const auto fail = [&](std::string why) -> std::optional<VpScene> {
        if (error) *error = std::move(why);
        return std::nullopt;
    };
    if (planes.empty() || !planes[0].corners) return fail("first");
    if (planes.size() > 64) return fail("count");
    const P2 center{canvas.x + canvas.w / 2.0, canvas.y + canvas.h / 2.0};
    // Un plan tracé doit être convexe (le plan rouge de Photoshop)
    if (VpPlane{*planes[0].corners}.check(center) == VpCheck::Invalid) return fail("convex:0");
    VpScene s = VpScene::make({*planes[0].corners}, center, focal, std::max(canvas.w, canvas.h));
    for (size_t i = 1; i < planes.size(); ++i) {
        const VpPlaneSpec& p = planes[i];
        if (p.corners) {
            if (VpPlane{*p.corners}.check(center) == VpCheck::Invalid) return fail("convex:" + std::to_string(i));
            s.planes.push_back({*p.corners});
            continue;
        }
        if (p.from >= s.planes.size() || !std::isfinite(p.angle) || p.angle < 0 || p.angle > 360 || !(p.depth > 0 && p.depth <= 1000))
            return fail("torn:" + std::to_string(i));
        if (!s.tearOff(p.from, p.edge, p.angle, p.depth)) return fail("behind:" + std::to_string(i));
    }
    for (const VpPlane& p : s.planes)
        if (!p.homography()) return fail("degenerate");
    return s;
}

std::optional<Layer> vpPaste(const VpScene& scene, size_t i, const Layer& source, Rect srcRect, std::array<double, 2> at, double width)
{
    const auto f = scene.frame(i);
    if (!f || srcRect.empty()) return std::nullopt;
    const auto& [h, lu, lv] = *f;
    const auto hInv = h.inverted();
    if (!hInv) return std::nullopt;
    // Pixels source → plan (u, v) : u couvre width, v garde les proportions réelles
    const double sw = srcRect.w, su = width / sw, sv = width * lu / lv / sw;
    if (!(std::isfinite(su) && std::isfinite(sv) && su > 0 && sv > 0)) return std::nullopt;
    // La boîte du plan dans l'image
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    for (const auto& c : scene.planes[i].corners) x0 = std::min(x0, c[0]), y0 = std::min(y0, c[1]), x1 = std::max(x1, c[0]), y1 = std::max(y1, c[1]);
    const Rect box{static_cast<int>(std::floor(x0)), static_cast<int>(std::floor(y0)), static_cast<int>(std::ceil(x1) - std::floor(x0)) + 1,
                   static_cast<int>(std::ceil(y1) - std::floor(y0)) + 1};
    if (box.empty() || static_cast<double>(box.w) * box.h > 4e8) return std::nullopt;
    // Source en flottants prémultipliés
    std::vector<uint8_t> raw(static_cast<size_t>(srcRect.w) * srcRect.h * 4);
    source.pixels.readRect(srcRect.translated(-source.x, -source.y), raw.data(), static_cast<std::ptrdiff_t>(srcRect.w) * 4);
    const auto cubic = [](double t) {
        t = std::abs(t);
        if (t < 1) return 1.5 * t * t * t - 2.5 * t * t + 1;
        if (t < 2) return -0.5 * t * t * t + 2.5 * t * t - 4 * t + 2;
        return 0.0;
    };
    Layer out;
    std::vector<uint8_t> row(static_cast<size_t>(box.w) * 4);
    for (int y = 0; y < box.h; ++y) {
        std::fill(row.begin(), row.end(), 0);
        bool any = false;
        for (int x = 0; x < box.w; ++x) {
            const double px = box.x + x + 0.5, py = box.y + y + 0.5;
            const auto [u, v] = hInv->apply(px, py);
            if (!(u >= 0 && u <= 1 && v >= 0 && v <= 1)) continue; // découpé au plan
            // Point source (pixels de la source, relatifs à srcRect)
            const double sx = (u - at[0]) / su, sy = (v - at[1]) / sv;
            if (!(sx >= 0 && sy >= 0 && sx <= srcRect.w && sy <= srcRect.h)) continue;
            const double fx = sx - 0.5, fy = sy - 0.5;
            const int ix = static_cast<int>(std::floor(fx)), iy = static_cast<int>(std::floor(fy));
            double acc[4] = {0, 0, 0, 0};
            for (int j = -1; j <= 2; ++j) {
                const double wy = cubic(fy - (iy + j));
                const int yy = std::clamp(iy + j, 0, srcRect.h - 1);
                for (int k = -1; k <= 2; ++k) {
                    const double wgt = wy * cubic(fx - (ix + k));
                    const uint8_t* q = &raw[(static_cast<size_t>(yy) * srcRect.w + std::clamp(ix + k, 0, srcRect.w - 1)) * 4];
                    for (int c = 0; c < 4; ++c) acc[c] += wgt * q[c];
                }
            }
            const double a = std::clamp(acc[3], 0.0, 255.0);
            for (int c = 0; c < 3; ++c) row[static_cast<size_t>(x) * 4 + c] = static_cast<uint8_t>(std::lround(std::clamp(acc[c], 0.0, a)));
            row[static_cast<size_t>(x) * 4 + 3] = static_cast<uint8_t>(std::lround(a));
            any = any || a > 0;
        }
        if (any) out.pixels.writeRect({box.x, box.y + y, box.w, 1}, row.data(), static_cast<std::ptrdiff_t>(box.w) * 4);
    }
    return out;
}

std::optional<std::array<double, 2>> vpCloneSource(const VpScene& scene, std::array<double, 2> source, std::array<double, 2> anchor, std::array<double, 2> p)
{
    const auto f = CloneFrame::make(scene, source, anchor, 1);
    if (!f) return std::nullopt;
    const P2 s = f->sourceOf(p);
    if (!std::isfinite(s[0]) || !std::isfinite(s[1])) return std::nullopt;
    return s;
}

Rect vpCloneDabs(const VpScene& scene, std::vector<float>& px, const std::vector<float>& src, Rect area, const VpClone& stroke,
                 std::array<double, 2> anchor, Rect clip)
{
    const auto f = CloneFrame::make(scene, stroke.source, anchor, stroke.size);
    if (!f || area.empty()) return {};
    const CloneFrame& fr = *f;
    const auto sample = [&](double x, double y, float* out) {
        // Bilinéaire, hors de la zone : transparent
        out[0] = out[1] = out[2] = out[3] = 0;
        if (!std::isfinite(x) || !std::isfinite(y)) return;
        const double fx = x - area.x, fy = y - area.y;
        const int x0 = static_cast<int>(std::floor(fx)), y0 = static_cast<int>(std::floor(fy));
        const float tx = static_cast<float>(fx - x0), ty = static_cast<float>(fy - y0);
        const auto at = [&](int xx, int yy, int c) -> float {
            if (xx < 0 || yy < 0 || xx >= area.w || yy >= area.h) return 0;
            return src[(static_cast<size_t>(yy) * area.w + xx) * 4 + c];
        };
        for (int c = 0; c < 4; ++c)
            out[c] = (at(x0, y0, c) * (1 - tx) + at(x0 + 1, y0, c) * tx) * (1 - ty) + (at(x0, y0 + 1, c) * (1 - tx) + at(x0 + 1, y0 + 1, c) * tx) * ty;
    };
    const Rect allowed = clip.intersected(area);
    Rect changed;
    const double hard = std::clamp(stroke.hardness, 0.0, 0.99);
    for (const P2& p : stroke.points) {
        const P2 mc = metric(fr.hdInv, fr.ld, p);
        // L'empreinte dans l'image : les points qui bornent un cercle réel
        double bb[4] = {1e300, 1e300, -1e300, -1e300};
        for (int k = 0; k < 16; ++k) {
            const double a = k / 16.0 * 2 * std::numbers::pi;
            const auto [x, y] = fr.hd.apply((mc[0] + fr.rM * std::cos(a)) / fr.ld.first, (mc[1] + fr.rM * std::sin(a)) / fr.ld.second);
            bb[0] = std::min(bb[0], x), bb[1] = std::min(bb[1], y), bb[2] = std::max(bb[2], x), bb[3] = std::max(bb[3], y);
        }
        if (!(std::isfinite(bb[0]) && std::isfinite(bb[1]) && std::isfinite(bb[2]) && std::isfinite(bb[3]))) continue;
        Rect r{static_cast<int>(std::floor(bb[0])), static_cast<int>(std::floor(bb[1])), static_cast<int>(std::ceil(bb[2]) - std::floor(bb[0])) + 1,
               static_cast<int>(std::ceil(bb[3]) - std::floor(bb[1])) + 1};
        if (r.empty() || r.w > 4096 || r.h > 4096) continue;
        r = r.intersected(allowed);
        if (r.empty()) continue;
        bool any = false;
        for (int y = r.y; y < r.bottom(); ++y)
            for (int x = r.x; x < r.right(); ++x) {
                const P2 m = metric(fr.hdInv, fr.ld, {x + 0.5, y + 0.5});
                const double d = std::hypot(m[0] - mc[0], m[1] - mc[1]) / fr.rM;
                if (!(d < 1)) continue;
                const double fall = d <= hard ? 1 : 1 - (d - hard) / (1 - hard);
                const float k = static_cast<float>(fall * fall * (3 - 2 * fall) * stroke.opacity);
                // Le pixel source au même décalage réel
                const auto [sx, sy] = fr.hs.apply((m[0] + fr.offset[0]) / fr.ls.first, (m[1] + fr.offset[1]) / fr.ls.second);
                float s[4];
                sample(sx - 0.5, sy - 0.5, s);
                float* o = &px[(static_cast<size_t>(y - area.y) * area.w + (x - area.x)) * 4];
                for (int c = 0; c < 4; ++c) o[c] += (s[c] - o[c]) * k;
                any = true;
            }
        if (any) changed = changed.united(r);
    }
    return changed;
}

void vpApply(std::vector<float>& px, int w, int h, const VpScene& scene, const std::vector<VpPasteSpec>& pastes,
             const std::vector<VpClone>& clones, const std::vector<float>* visible, const Mask* selection)
{
    if (selection && selection->empty()) selection = nullptr;
    std::vector<uint8_t> chosen;
    const Rect canvas{0, 0, w, h};
    const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
    if (n == 0 || px.size() < n * 4) return;
    // En prémultiplié pour les mélanges
    for (size_t i = 0; i < n; ++i)
        for (int c = 0; c < 3; ++c) px[i * 4 + c] *= px[i * 4 + 3];
    std::vector<uint8_t> row;
    for (const VpPasteSpec& p : pastes) {
        if (!p.image || p.plane >= scene.planes.size()) continue;
        const auto out = vpPaste(scene, p.plane, *p.image, p.rect, p.at, p.width);
        if (!out) continue;
        const Rect r = out->bounds().translated(0, 0).intersected(canvas);
        if (r.empty()) continue;
        row.resize(static_cast<size_t>(r.w) * 4);
        for (int y = r.y; y < r.bottom(); ++y) {
            out->pixels.readRect({r.x - out->x, y - out->y, r.w, 1}, row.data(), static_cast<std::ptrdiff_t>(r.w) * 4);
            if (selection) {
                chosen.resize(static_cast<size_t>(r.w));
                selection->readRow(y, r.x, r.w, chosen.data());
            }
            for (int x = 0; x < r.w; ++x) {
                const float a = row[static_cast<size_t>(x) * 4 + 3] / 255.0f, k = selection ? chosen[static_cast<size_t>(x)] / 255.0f : 1.0f;
                if (a <= 0 || k <= 0) continue;
                float* o = &px[(static_cast<size_t>(y) * w + (r.x + x)) * 4];
                for (int c = 0; c < 4; ++c) o[c] = row[static_cast<size_t>(x) * 4 + c] / 255.0f * k + o[c] * (1 - a * k);
            }
        }
    }
    std::vector<float> work;
    if (visible && visible->size() >= n * 4 && !clones.empty()) {
        // L'image visible, le calque (et ses collages) par-dessus
        work.resize(n * 4);
        for (size_t i = 0; i < n; ++i) {
            const float a = px[i * 4 + 3];
            for (int c = 0; c < 4; ++c) work[i * 4 + c] = px[i * 4 + c] + (*visible)[i * 4 + c] * (1 - a);
        }
    }
    for (const VpClone& stroke : clones) {
        if (stroke.points.empty()) continue;
        std::vector<float>& on = work.empty() ? px : work;
        const std::vector<float> before = on; // la source d'un tracé : l'image avant lui
        const Rect r = vpCloneDabs(scene, on, before, canvas, stroke, stroke.points.front(), canvas);
        if (r.empty()) continue;
        if (selection) {
            chosen.resize(static_cast<size_t>(r.w));
            for (int y = r.y; y < r.bottom(); ++y) {
                selection->readRow(y, r.x, r.w, chosen.data());
                for (int x = 0; x < r.w; ++x) {
                    if (chosen[static_cast<size_t>(x)] == 255) continue;
                    const size_t i = (static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(r.x + x)) * 4;
                    const float k = chosen[static_cast<size_t>(x)] / 255.0f;
                    for (size_t c = i; c < i + 4; ++c) on[c] = before[c] + (on[c] - before[c]) * k;
                }
            }
        }
        if (work.empty()) continue;
        // Seuls les pixels changés vont sur le calque
        for (int y = r.y; y < r.bottom(); ++y)
            for (int x = r.x; x < r.right(); ++x) {
                const size_t i = (static_cast<size_t>(y) * w + x) * 4;
                if (!std::equal(&work[i], &work[i] + 4, &before[i])) std::copy(&work[i], &work[i] + 4, &px[i]);
            }
    }
    for (size_t i = 0; i < n; ++i) {
        float& a = px[i * 4 + 3];
        a = std::clamp(a, 0.0f, 1.0f);
        for (int c = 0; c < 3; ++c) px[i * 4 + c] = a > 0 ? std::clamp(px[i * 4 + c] / a, 0.0f, 1.0f) : 0;
    }
}

} // namespace img

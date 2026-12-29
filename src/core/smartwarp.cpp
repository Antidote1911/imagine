#include "smartwarp.h"

#include "geometry.h"
#include "psd/psdmap.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <span>

namespace img {

namespace {

using V2 = std::array<double, 2>;

constexpr std::string_view kPuppetText = "l:puppet1", kPlanesText = "l:planes1";
constexpr double kFar = 1 << 28;
constexpr size_t kMaxPins = 10000, kMaxPlanes = 256;
constexpr double kMaxWarpPixels = 1 << 30; // la plus grande image qu'une déformation peut rendre (PhotoCraft #1019)
constexpr double kMaxCoverage = 16;        // et combien de fois un maillage lu peut la recouvrir

void put(std::string& out, double v)
{
    char b[32];
    out += ' ';
    out.append(b, std::to_chars(b, b + sizeof b, v).ptr);
}

std::optional<std::vector<double>> numbers(const std::vector<std::string>& values, std::string_view head)
{
    if (values.empty() || !values.front().starts_with(head)) return {};
    const std::string& s = values.front();
    std::vector<double> out;
    const char *at = s.data() + head.size(), *end = s.data() + s.size();
    while (at != end) {
        if (*at++ != ' ') return {};
        double v = 0;
        const auto r = std::from_chars(at, end, v);
        if (r.ec != std::errc() || !std::isfinite(v) || std::abs(v) > kFar || out.size() > 7 * kMaxPins + 4) return {};
        out.push_back(v);
        at = r.ptr;
    }
    return out;
}

std::optional<int> choice(double v, int last)
{
    return v == std::floor(v) && v >= 0 && v <= last ? std::optional(static_cast<int>(v)) : std::nullopt;
}

std::optional<Resample> methodOf(double v)
{
    const auto k = choice(v, static_cast<int>(Resample::Automatic));
    return k ? std::optional(static_cast<Resample>(*k)) : std::nullopt;
}

// Réglages sans le déplacement de l'objet
std::optional<SavedPuppet> puppetIn(const std::vector<std::string>& values)
{
    const auto n = numbers(values, kPuppetText);
    if (!n || n->size() < 4 || (n->size() - 4) % 7 != 0 || (n->size() - 4) / 7 > kMaxPins) return {};
    const auto mode = choice((*n)[0], 2), density = choice((*n)[1], 2);
    const auto method = methodOf((*n)[3]);
    if (!mode || !density || !method || std::abs((*n)[2]) > 200) return {};
    SavedPuppet out;
    out.warp = {.pins = {}, .mode = static_cast<PuppetMode>(*mode), .density = static_cast<PuppetDensity>(*density), .expansion = (*n)[2]};
    out.method = *method;
    for (size_t i = 4; i < n->size(); i += 7) {
        const double* v = n->data() + i;
        out.warp.pins.push_back({{v[0], v[1]}, {v[2], v[3]}, v[4] != 0 ? std::optional(v[5]) : std::nullopt, static_cast<int>(v[6])});
    }
    return out;
}

std::optional<SavedPerspective> planesIn(const std::vector<std::string>& values)
{
    const auto n = numbers(values, kPlanesText);
    if (!n || n->empty() || (n->size() - 1) % 16 != 0 || (n->size() - 1) / 16 > kMaxPlanes) return {};
    const auto method = methodOf(n->front());
    if (!method) return {};
    SavedPerspective out{.planes = std::vector<PerspectivePlane>((n->size() - 1) / 16), .method = *method};
    for (size_t i = 0; i + 1 < n->size(); ++i) {
        PerspectivePlane& p = out.planes[i / 16];
        (i % 16 < 8 ? p.src : p.dst)[i % 8 / 2][i % 2] = (*n)[i + 1];
    }
    if (!out.planes.empty() && !PerspectiveMap::make(out.planes)) return {};
    return out;
}

template <class F> void eachPoint(SavedPuppet& s, const F& f)
{
    for (PuppetPin& p : s.warp.pins) f(p.src), f(p.dst);
}
template <class F> void eachPoint(SavedPerspective& s, const F& f)
{
    for (PerspectivePlane& p : s.planes)
        for (Quad* q : {&p.src, &p.dst})
            for (V2& c : *q) f(c);
}

template <class S> std::optional<S> moved(std::optional<S> s, const std::vector<std::string>& values)
{
    const auto [dx, dy] = filterMove(values);
    if (s && (dx || dy)) eachPoint(*s, [dx = dx, dy = dy](V2& p) { p = {p[0] + dx, p[1] + dy}; });
    return s;
}

// Une épingle lâchée à l'infini, ou un fichier abîmé, ne remplit pas la mémoire : l'objet reste alors tel quel
bool drawable(std::span<const V2> points)
{
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    for (const V2& p : points) {
        if (!std::isfinite(p[0]) || !std::isfinite(p[1])) return false;
        x0 = std::min(x0, p[0]), y0 = std::min(y0, p[1]), x1 = std::max(x1, p[0]), y1 = std::max(y1, p[1]);
    }
    return !points.empty() && (x1 - x0 + 1) * (y1 - y0 + 1) <= kMaxWarpPixels;
}

Layer layerOf(const Plane& p)
{
    Layer l;
    static_cast<Plane&>(l) = p;
    return l;
}

Rect take(Plane& p, const Layer& out)
{
    const Rect before = p.bounds();
    p = static_cast<const Plane&>(out);
    return before.united(p.bounds());
}

Rect puppetFilter(Plane& p, const SavedPuppet& s, const psd::PuppetMeshData* stored)
{
    const Layer source = layerOf(p);
    if (contentBounds(source).empty()) return p.bounds();
    if (stored) {
        double covered = 0;
        for (const auto& t : stored->mesh.tris) {
            const V2 a = stored->deformed[size_t(t[0])], b = stored->deformed[size_t(t[1])], c = stored->deformed[size_t(t[2])];
            covered += std::abs((b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1])) / 2;
        }
        double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
        for (const V2& v : stored->deformed) x0 = std::min(x0, v[0]), y0 = std::min(y0, v[1]), x1 = std::max(x1, v[0]), y1 = std::max(y1, v[1]);
        if (drawable(stored->deformed) && covered <= kMaxCoverage * (x1 - x0 + 1) * (y1 - y0 + 1))
            return take(p, meshWarpedLayer(source, puppetVertices(stored->mesh, stored->deformed), stored->mesh.tris, s.method));
    }
    if (s.warp.isIdentity()) return p.bounds();
    const PuppetSolution d = solvePuppet(source, s.warp);
    if (d.mesh.tris.empty() || !drawable(d.deformed)) return p.bounds();
    return take(p, meshWarpedLayer(source, puppetVertices(d.mesh, d.deformed), puppetTriangles(d.mesh, d.order), s.method));
}

Rect perspectiveFilter(Plane& p, const SavedPerspective& s, const PerspectiveMap& map)
{
    const Layer source = layerOf(p);
    const Rect b = contentBounds(source);
    if (b.empty() || perspectiveIdentity(s.planes)) return p.bounds();
    std::vector<V2> reach;
    constexpr int n = 32;
    for (int j = 0; j <= n; ++j)
        for (int i = 0; i <= n; ++i) {
            const auto [x, y] = map.map(b.x + double(b.w) * i / n, b.y + double(b.h) * j / n);
            reach.push_back({x, y});
        }
    if (!drawable(reach)) return p.bounds();
    return take(p, perspectiveWarpedLayer(source, map, s.method));
}

} // namespace

std::string puppetValue(const SavedPuppet& p)
{
    std::string out(kPuppetText);
    for (double v : {double(p.warp.mode), double(p.warp.density), p.warp.expansion, double(p.method)}) put(out, v);
    for (const PuppetPin& k : p.warp.pins)
        for (double v : {k.src[0], k.src[1], k.dst[0], k.dst[1], double(k.rotate.has_value()), k.rotate.value_or(0), double(k.depth)}) put(out, v);
    return out;
}

std::string perspectiveValue(const SavedPerspective& p)
{
    std::string out(kPlanesText);
    put(out, double(p.method));
    for (const PerspectivePlane& k : p.planes)
        for (const Quad* q : {&k.src, &k.dst})
            for (const V2& c : *q) put(out, c[0]), put(out, c[1]);
    return out;
}

std::optional<SavedPuppet> savedPuppet(const std::vector<std::string>& values) { return moved(puppetIn(values), values); }
std::optional<SavedPerspective> savedPerspective(const std::vector<std::string>& values) { return moved(planesIn(values), values); }

bool isWarpFilter(const SmartFilter& f) { return f.command == kPuppetFilter || f.command == kPerspectiveFilter; }

PlaneFilter recordedWarpFilter(const SmartFilter& f)
{
    // À la place du réglage : l'objet y ramène l'image avant de l'appliquer (filteredContents)
    if (f.command == kPuppetFilter) {
        const auto s = puppetIn(f.values);
        if (!s) return {};
        const auto stored = psd::storedPuppetMesh(f);
        return [s = *s, stored](Plane& p, const FilterArea&, const Mask&) { return puppetFilter(p, s, stored.get()); };
    }
    if (f.command == kPerspectiveFilter) {
        const auto s = planesIn(f.values);
        if (!s) return {};
        const auto map = PerspectiveMap::make(s->planes);
        if (!map) return [](Plane& p, const FilterArea&, const Mask&) { return p.bounds(); }; // plus aucun plan
        return [s = *s, map = *map](Plane& p, const FilterArea&, const Mask&) { return perspectiveFilter(p, s, map); };
    }
    return {};
}

bool placeWarpFilter(SmartFilter& f, const Homography& h)
{
    const auto carry = [&h](V2& p) {
        const auto [x, y] = h.apply(p[0], p[1]);
        p = {x, y};
    };
    const auto keep = [&f](std::string value, auto read) {
        std::vector<std::string> next{std::move(value)};
        if (!read(next)) return false; // un point parti à l'infini : le filtre reste où il est
        if (f.command == kPerspectiveFilter) // l'élément du PSD reprendra les nouveaux plans
            for (const std::string& v : f.values)
                if (v.starts_with("x:psd=")) next.push_back(v);
        f.values = std::move(next);
        f.fn = recordedWarpFilter(f);
        return true;
    };
    if (f.command == kPuppetFilter) {
        auto s = savedPuppet(f.values);
        if (!s) return false;
        // La rotation d'une épingle est celle du maillage autour d'elle : un reflet l'inverse. L'extension suit l'échelle
        V2 o{0, 0}, u{1, 0}, v{0, 1};
        if (!s->warp.pins.empty()) o = s->warp.pins.front().src, u = {o[0] + 1, o[1]}, v = {o[0], o[1] + 1};
        carry(o), carry(u), carry(v);
        const double det = (u[0] - o[0]) * (v[1] - o[1]) - (u[1] - o[1]) * (v[0] - o[0]);
        if (!std::isfinite(det) || det == 0) return false;
        eachPoint(*s, carry);
        for (PuppetPin& p : s->warp.pins)
            if (p.rotate && det < 0) p.rotate = -*p.rotate;
        s->warp.expansion = std::clamp(s->warp.expansion * std::sqrt(std::abs(det)), -200.0, 200.0);
        return keep(puppetValue(*s), puppetIn);
    }
    if (f.command == kPerspectiveFilter) {
        auto s = savedPerspective(f.values);
        if (!s) return false;
        eachPoint(*s, carry);
        return keep(perspectiveValue(*s), planesIn);
    }
    return false;
}

} // namespace img

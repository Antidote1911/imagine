#include "dngopcodes.h"
#include "parallel.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <optional>

namespace img
{
namespace
{
// Toujours gros-boutiste, quel que soit l'ordre du fichier
struct Reader {
    std::span<const uint8_t> data;
    size_t pos = 0;
    bool ok = true;

    size_t left() const { return data.size() - pos; }
    uint64_t bytes(size_t n)
    {
        if (left() < n) {
            ok = false;
            return 0;
        }
        uint64_t v = 0;
        for (size_t i = 0; i < n; ++i) v = v << 8 | data[pos++];
        return v;
    }
    uint32_t u32() { return static_cast<uint32_t>(bytes(4)); }
    double real()
    {
        const double v = std::bit_cast<double>(bytes(8));
        ok = ok && std::isfinite(v);
        return v;
    }
    float small()
    {
        const float v = std::bit_cast<float>(u32());
        ok = ok && std::isfinite(v);
        return v;
    }
    DngArea area()
    {
        DngArea a;
        for (size_t* v : {&a.top, &a.left, &a.bottom, &a.right, &a.plane, &a.planes, &a.rowPitch, &a.colPitch}) *v = u32();
        a.rowPitch = std::max<size_t>(a.rowPitch, 1);
        a.colPitch = std::max<size_t>(a.colPitch, 1);
        return a;
    }
};

std::optional<DngWarp> readWarp(Reader r)
{
    DngWarp w;
    const size_t planes = r.u32();
    if (!r.ok || planes == 0 || planes > 4) return std::nullopt;
    w.planes.resize(planes);
    for (auto& set : w.planes)
        for (double& k : set) k = r.real();
    for (double& c : w.center) c = r.real();
    return r.ok ? std::optional(std::move(w)) : std::nullopt;
}

std::optional<DngPolynomial> readPolynomial(Reader r)
{
    DngPolynomial p;
    p.area = r.area();
    const size_t degree = r.u32();
    if (!r.ok || degree > 8) return std::nullopt;
    p.coefficients.resize(degree + 1);
    for (double& c : p.coefficients) c = r.real();
    return r.ok ? std::optional(std::move(p)) : std::nullopt;
}

std::optional<DngGainMap> readGains(Reader r)
{
    DngGainMap m;
    m.area = r.area();
    m.pointsV = r.u32();
    m.pointsH = r.u32();
    for (double& v : m.spacing) v = r.real();
    for (double& v : m.origin) v = r.real();
    m.mapPlanes = r.u32();
    const size_t room = r.left() / 4;
    if (!r.ok || !m.pointsV || !m.pointsH || !m.mapPlanes || m.pointsV > room / m.pointsH || m.pointsV * m.pointsH > room / m.mapPlanes) return std::nullopt;
    if ((m.pointsV > 1 && m.spacing[0] <= 0) || (m.pointsH > 1 && m.spacing[1] <= 0)) return std::nullopt;
    m.gains.resize(m.pointsV * m.pointsH * m.mapPlanes);
    for (float& g : m.gains) g = r.small();
    return r.ok ? std::optional(std::move(m)) : std::nullopt;
}
} // namespace

float DngGainMap::at(double v, double h, size_t plane) const
{
    plane = std::min(plane, mapPlanes - 1);
    const auto place = [](double at, double origin, double spacing, size_t points) {
        const double f = points > 1 ? std::clamp((at - origin) / spacing, 0.0, static_cast<double>(points - 1)) : 0.0;
        const auto i = std::min(static_cast<size_t>(f), points - 1);
        return std::tuple{i, std::min(i + 1, points - 1), static_cast<float>(f - static_cast<double>(i))};
    };
    const auto [i0, i1, tv] = place(v, origin[0], spacing[0], pointsV);
    const auto [j0, j1, th] = place(h, origin[1], spacing[1], pointsH);
    const auto g = [&](size_t i, size_t j) { return gains[(i * pointsH + j) * mapPlanes + plane]; };
    const float top = g(i0, j0) + (g(i0, j1) - g(i0, j0)) * th, bottom = g(i1, j0) + (g(i1, j1) - g(i1, j0)) * th;
    return top + (bottom - top) * tv;
}

double DngPolynomial::at(double x) const
{
    x = std::clamp(x, 0.0, 1.0);
    double y = 0;
    for (size_t i = coefficients.size(); i-- > 0;) y = y * x + coefficients[i];
    return std::isfinite(y) ? std::clamp(y, 0.0, 1.0) : 0.0;
}

void readDngOpcodes(std::span<const uint8_t> list, bool third, DngCorrections& out)
{
    Reader r{list};
    for (uint32_t left = r.u32(); r.ok && left > 0; --left) {
        const uint32_t id = r.u32();
        r.u32(); // version
        r.u32(); // drapeaux
        const size_t size = r.u32();
        if (!r.ok || size > r.left()) return;
        const Reader params{list.subspan(r.pos, size)};
        r.pos += size;
        if (id == 1 && third && out.warps.size() < kMaxDngWarps) {
            if (auto w = readWarp(params)) out.warps.push_back(std::move(*w));
        } else if (id == 8 && out.polynomials.size() < kMaxDngLevels) {
            if (auto p = readPolynomial(params)) out.polynomials.push_back(std::move(*p));
        } else if (id == 9 && out.gains.size() < kMaxDngLevels) {
            if (auto m = readGains(params)) out.gains.push_back(std::move(*m));
        }
    }
}

float dngLevel(const DngCorrections& corrections, float value, size_t x, size_t y, size_t c, size_t w, size_t h)
{
    for (const auto& p : corrections.polynomials)
        if (p.area.covers(x, y, c)) value = static_cast<float>(p.at(value));
    for (const auto& m : corrections.gains)
        if (m.area.covers(x, y, c)) {
            const float lit = value * m.at((static_cast<double>(y) + 0.5) / static_cast<double>(h), (static_cast<double>(x) + 0.5) / static_cast<double>(w), c - m.area.plane);
            if (std::isfinite(lit)) value = lit; // des gains démesurés débordent
        }
    return value;
}

bool warpDng(const DngWarp& warp, std::vector<std::array<uint16_t, 4>>& pixels, size_t w, size_t h, size_t colors)
{
    if (!w || !h || !colors || colors > 4 || warp.planes.empty() || pixels.size() < w * h) return false;
    const double x1 = static_cast<double>(w - 1), y1 = static_cast<double>(h - 1);
    const double cx = warp.center[0] * x1, cy = warp.center[1] * y1;
    // Les distances se comptent sur celle du coin le plus loin du centre
    const double m = std::hypot(std::max(std::abs(cx), std::abs(x1 - cx)), std::max(std::abs(cy), std::abs(y1 - cy)));
    if (!std::isfinite(m) || m <= 0) return false;
    std::vector<std::array<uint16_t, 4>> out(w * h);
    parallelFor(h, [&](size_t row) {
        for (size_t col = 0; col < w; ++col) {
            const double x = static_cast<double>(col), y = static_cast<double>(row), dx = (x - cx) / m, dy = (y - cy) / m, r2 = dx * dx + dy * dy;
            auto& to = out[row * w + col];
            to = pixels[row * w + col];
            double fx = x, fy = y;
            for (size_t c = 0; c < colors; ++c) {
                if (c == 0 || warp.planes.size() > 1) {
                    const auto& [kr0, kr1, kr2, kr3, kt0, kt1] = warp.planes[c < warp.planes.size() ? c : 0];
                    const double f = kr0 + r2 * (kr1 + r2 * (kr2 + r2 * kr3));
                    fx = cx + m * (f * dx + kt0 * 2 * dx * dy + kt1 * (r2 + 2 * dx * dx));
                    fy = cy + m * (f * dy + kt1 * 2 * dx * dy + kt0 * (r2 + 2 * dy * dy));
                    if (!std::isfinite(fx) || !std::isfinite(fy)) fx = x, fy = y;
                    fx = std::clamp(fx, 0.0, x1); // hors de l'image : son bord
                    fy = std::clamp(fy, 0.0, y1);
                }
                const auto xa = static_cast<size_t>(fx), ya = static_cast<size_t>(fy);
                const size_t xb = std::min(xa + 1, w - 1), yb = std::min(ya + 1, h - 1);
                const auto tx = static_cast<float>(fx - static_cast<double>(xa)), ty = static_cast<float>(fy - static_cast<double>(ya));
                const auto at = [&](size_t px, size_t py) { return static_cast<float>(pixels[py * w + px][c]); };
                const float top = at(xa, ya) + (at(xb, ya) - at(xa, ya)) * tx, bottom = at(xa, yb) + (at(xb, yb) - at(xa, yb)) * tx;
                to[c] = static_cast<uint16_t>(top + (bottom - top) * ty + 0.5f);
            }
        }
    });
    pixels = std::move(out);
    return true;
}
} // namespace img

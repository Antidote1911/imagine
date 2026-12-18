#include "symmetry.h"

#include "path.h"
#include "translate.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace img {

namespace {
constexpr double kPi = 3.14159265358979323846;
double radians(double deg) { return deg * kPi / 180.0; }
} // namespace

int Symmetry::defaultAxes(SymmetryMode mode)
{
    switch (mode) {
    case SymmetryMode::Dual: return 2;
    case SymmetryMode::Mandala: return 3;
    case SymmetryMode::Radial: return 5;
    default: return 1;
    }
}

std::array<int, 2> Symmetry::axesRange(SymmetryMode mode)
{
    switch (mode) {
    case SymmetryMode::Mandala: return {3, 10};
    case SymmetryMode::Radial: return {2, 12};
    default: return {1, 1};
    }
}

Symmetry Symmetry::forDocument(SymmetryMode mode, int width, int height)
{
    Symmetry s;
    s.mode = mode;
    s.cx = width / 2.0;
    s.cy = height / 2.0;
    s.axes = defaultAxes(mode);
    // Le diagonal part sur la diagonale du document (45° sur un carré seulement)
    if (mode == SymmetryMode::Diagonal && width > 0 && height > 0) s.rotation = std::atan2(static_cast<double>(height), width) * 180 / kPi - 45;
    return s;
}

std::vector<std::array<double, 2>> Symmetry::directions() const
{
    double initial = 90;
    if (mode == SymmetryMode::Horizontal) initial = 0;
    else if (mode == SymmetryMode::Diagonal) initial = 45;
    else if (mode == SymmetryMode::Radial) initial = 270;
    const double a = radians(initial + rotation);
    const std::array<double, 2> first{std::cos(a), std::sin(a)};
    if (mode == SymmetryMode::Dual) return {first, {-first[1], first[0]}};
    if (mode == SymmetryMode::Mandala || mode == SymmetryMode::Radial) {
        const double turn = mode == SymmetryMode::Radial ? 360 : 180;
        const int n = std::max(1, axes);
        std::vector<std::array<double, 2>> out;
        for (int k = 0; k < n; ++k) {
            const double ak = radians(initial + rotation + turn / n * k);
            out.push_back({std::cos(ak), std::sin(ak)});
        }
        return out;
    }
    return {first};
}

std::vector<Mirror> Symmetry::mirrors() const
{
    std::vector<Mirror> out;
    if (mode == SymmetryMode::Path) return out;
    // Réflexion par rapport à la droite passant par le centre, de direction (ux, uy)
    const auto reflect = [this](double ux, double uy) {
        Mirror m{2 * ux * ux - 1, 2 * ux * uy, 2 * ux * uy, 2 * uy * uy - 1, 0, 0};
        m.tx = cx - m.a * cx - m.b * cy;
        m.ty = cy - m.c * cx - m.d * cy;
        return m;
    };
    const auto rotate = [this](double t) {
        const double c = std::cos(t), s = std::sin(t);
        Mirror m{c, -s, s, c, 0, 0};
        m.tx = cx - c * cx + s * cy;
        m.ty = cy - s * cx - c * cy;
        return m;
    };
    if (mode != SymmetryMode::Radial)
        for (const auto& d : directions()) out.push_back(reflect(d[0], d[1]));
    if (mode == SymmetryMode::Dual) out.push_back(rotate(kPi)); // les deux réflexions composées : un demi-tour
    if (mode == SymmetryMode::Radial || mode == SymmetryMode::Mandala) {
        const int n = std::max(1, axes);
        for (int k = 1; k < n; ++k) out.push_back(rotate(2 * kPi * k / n));
    }
    return out;
}

std::optional<Symmetry> Symmetry::fromPath(const Path& path, const std::string& source, std::string* why)
{
    constexpr size_t kMaxSegments = 1024;
    constexpr int kSamplesPerCurve = 12;
    constexpr double kLimit = 1'000'000;
    const auto fail = [why](const char* text) -> std::optional<Symmetry> {
        if (why) *why = translate("core", text);
        return std::nullopt;
    };
    Symmetry s;
    s.mode = SymmetryMode::Path;
    s.source = source;
    for (const Subpath& sp : path.subpaths) {
        const size_t n = sp.knots.size();
        const size_t count = n < 2 ? 0 : sp.closed ? n : n - 1;
        for (size_t i = 0; i < count; ++i) {
            const Knot& k0 = sp.knots[i];
            const Knot& k1 = sp.knots[(i + 1) % n];
            const PathPoint a = k0.anchor, b = k0.out, c = k1.in, d = k1.anchor;
            const int samples = a == b && c == d ? 1 : kSamplesPerCurve;
            std::array<double, 2> previous{a.x, a.y};
            for (int step = 1; step <= samples; ++step) {
                if (s.axis.size() >= kMaxSegments) return fail("Le tracé de symétrie est trop complexe.");
                const double t = static_cast<double>(step) / samples, u = 1 - t;
                const std::array<double, 2> next{u * u * u * a.x + 3 * u * u * t * b.x + 3 * u * t * t * c.x + t * t * t * d.x,
                                                 u * u * u * a.y + 3 * u * u * t * b.y + 3 * u * t * t * c.y + t * t * t * d.y};
                for (const double v : {previous[0], previous[1], next[0], next[1]})
                    if (!std::isfinite(v) || std::abs(v) > kLimit) return fail("Les coordonnées du tracé de symétrie sont hors limites.");
                if (previous != next) s.axis.push_back({previous[0], previous[1], next[0], next[1]});
                previous = next;
            }
        }
    }
    if (s.axis.empty()) return fail("Le tracé de symétrie n'a aucun segment de longueur non nulle.");
    return s;
}

std::optional<Mirror> Symmetry::localMirror(double x, double y) const
{
    std::optional<std::array<double, 4>> best; // q (le point le plus proche), tangente
    double bestDist = std::numeric_limits<double>::infinity();
    for (const auto& sg : axis) {
        const double vx = sg[2] - sg[0], vy = sg[3] - sg[1], len2 = vx * vx + vy * vy;
        if (len2 <= std::numeric_limits<double>::epsilon()) continue;
        const double t = std::clamp(((x - sg[0]) * vx + (y - sg[1]) * vy) / len2, 0.0, 1.0);
        const double qx = sg[0] + vx * t, qy = sg[1] + vy * t;
        const double dist = (x - qx) * (x - qx) + (y - qy) * (y - qy);
        if (dist < bestDist) {
            bestDist = dist;
            best = std::array<double, 4>{qx, qy, vx, vy};
        }
    }
    if (!best) return std::nullopt;
    // Réflexion par rapport à la droite passant par q, de direction la tangente du segment
    const auto [qx, qy, vx, vy] = *best;
    const double len = std::hypot(vx, vy), ux = vx / len, uy = vy / len;
    Mirror m{2 * ux * ux - 1, 2 * ux * uy, 2 * ux * uy, 2 * uy * uy - 1, 0, 0};
    m.tx = qx - m.a * qx - m.b * qy;
    m.ty = qy - m.c * qx - m.d * qy;
    return m;
}

std::vector<std::array<double, 4>> Symmetry::segments(double width, double height) const
{
    if (mode == SymmetryMode::Path) return axis;
    std::vector<std::array<double, 4>> out;
    const double size[2] = {width, height}, origin[2] = {cx, cy};
    for (const auto& d : directions()) {
        double lo = -std::numeric_limits<double>::infinity(), hi = std::numeric_limits<double>::infinity();
        bool ok = true;
        for (int i = 0; i < 2; ++i) {
            if (std::abs(d[i]) < 1e-12) {
                if (origin[i] < 0 || origin[i] > size[i]) ok = false;
            } else {
                const double a = -origin[i] / d[i], b = (size[i] - origin[i]) / d[i];
                lo = std::max(lo, std::min(a, b));
                hi = std::min(hi, std::max(a, b));
            }
        }
        if (mode == SymmetryMode::Radial) lo = std::max(lo, 0.0);
        if (!ok || !std::isfinite(lo) || !std::isfinite(hi) || hi < lo) continue;
        out.push_back({cx + lo * d[0], cy + lo * d[1], cx + hi * d[0], cy + hi * d[1]});
    }
    return out;
}

} // namespace img

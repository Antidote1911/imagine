#include "symmetry.h"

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

std::vector<std::array<double, 4>> Symmetry::segments(double width, double height) const
{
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

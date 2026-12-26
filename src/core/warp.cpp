// Portage de PhotoCraft (crates/geom/src/warp.rs, crates/engine-core/src/cmd/warp_cmds.rs).
#include "warp.h"

#include "layer.h"
#include "layermask.h"
#include "mask.h"
#include "transform.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <numbers>
#include <tuple>

namespace img {

namespace {

constexpr double kPi = std::numbers::pi;
using Grid = std::array<std::array<P2, 4>, 4>; // [rangée][colonne], en unités de la boîte

// Inverse de la matrice d'interpolation de Bernstein aux tiers (valeurs rationnelles exactes)
constexpr double kBernInv[4][4] = {{1, 0, 0, 0}, {-5.0 / 6.0, 3, -1.5, 1.0 / 3.0}, {1.0 / 3.0, -1.5, 3, -5.0 / 6.0}, {0, 0, 0, 1}};

std::array<double, 4> bernstein(double t)
{
    const double s = 1 - t;
    return {s * s * s, 3 * s * s * t, 3 * s * t * t, t * t * t};
}

P2 lerp(P2 a, P2 b, double t) { return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t}; }

std::array<P2, 7> splitCubic(const std::array<P2, 4>& p, double t)
{
    const P2 a = lerp(p[0], p[1], t), b = lerp(p[1], p[2], t), c = lerp(p[2], p[3], t);
    const P2 d = lerp(a, b, t), e = lerp(b, c, t), f = lerp(d, e, t);
    return {p[0], a, d, f, e, c, p[3]};
}

// v de longueur 1 ; rien s'il n'en a pas
std::optional<P2> direction(P2 v)
{
    const double largest = std::max(std::abs(v[0]), std::abs(v[1]));
    if (!(largest > 1e-12)) return std::nullopt;
    v = {v[0] / largest, v[1] / largest};
    const double length = std::hypot(v[0], v[1]);
    return P2{v[0] / length, v[1] / length};
}

// Carreau et paramètre local de s ; hors de 0..1, le paramètre déborde du carreau du bord (prolongement)
std::pair<size_t, double> locate(const std::vector<double>& knots, double s, bool clamp = true)
{
    if (knots.size() < 2) return {0, 0};
    const size_t n = knots.size() - 1;
    if (!std::isfinite(s)) s = 0;
    if (clamp) s = std::clamp(s, 0.0, 1.0);
    const size_t i = static_cast<size_t>(std::partition_point(knots.begin() + 1, knots.begin() + static_cast<std::ptrdiff_t>(n), [&](double k) { return k < s; }) -
                                         (knots.begin() + 1));
    const double w = knots[i + 1] - knots[i];
    return {i, w > 0 ? (s - knots[i]) / w : 0};
}

Grid restGrid()
{
    Grid g;
    for (size_t j = 0; j < 4; ++j)
        for (size_t i = 0; i < 4; ++i) g[j][i] = {i / 3.0, j / 3.0};
    return g;
}

std::array<P2, 4> edgeArc(double y, double b, bool up, double h)
{
    if (std::abs(b) < 1e-9) return {P2{0, y}, P2{1 / 3.0, y}, P2{2 / 3.0, y}, P2{1, y}};
    const double th = std::abs(b) * kPi;
    const double k = 4.0 / 3.0 * std::tan(th / 4) * 0.5 / std::sin(th / 2);
    const double s = (b > 0) == up ? -1 : 1;
    const double c = std::cos(th / 2), n = std::sin(th / 2);
    const double dy = s * k * n / h;
    return {P2{0, y}, P2{k * c, y + dy}, P2{1 - k * c, y + dy}, P2{1, y}};
}

Grid arcGrid(double b, double h)
{
    if (std::abs(b) < 1e-9) return restGrid();
    const bool up = b > 0;
    const double th = std::abs(b) * kPi;
    const double r = 0.5 / std::sin(th / 2);
    const double k = 4.0 / 3.0 * std::tan(th / 4);
    const double s = up ? -1 : 1;
    const double cy = up ? h + r * std::cos(th / 2) : -r * std::cos(th / 2);
    Grid g;
    for (size_t j = 0; j < 4; ++j) {
        const double v = j / 3.0;
        const double big = r + h * (up ? 1 - v : v);
        const auto at = [&](double a) { return P2{0.5 + big * std::sin(a), cy + s * big * std::cos(a)}; };
        const auto tangent = [&](double a) { return P2{std::cos(a), -s * std::sin(a)}; };
        const P2 p0 = at(-th / 2), p3 = at(th / 2), t0 = tangent(-th / 2), t1 = tangent(th / 2);
        const double l = k * big;
        const std::array<P2, 4> pts{p0, P2{p0[0] + l * t0[0], p0[1] + l * t0[1]}, P2{p3[0] - l * t1[0], p3[1] - l * t1[1]}, p3};
        for (size_t i = 0; i < 4; ++i) g[j][i] = {pts[i][0], pts[i][1] / h};
    }
    return g;
}

Grid blendRows(const std::array<P2, 4>& top, const std::array<P2, 4>& bottom)
{
    Grid g;
    for (size_t j = 0; j < 4; ++j)
        for (size_t i = 0; i < 4; ++i) g[j][i] = lerp(top[i], bottom[i], j / 3.0);
    return g;
}

// Les styles de Photoshop en grilles de contrôle de Bézier, mesurés par PhotoCraft sur Photoshop 27.11
Grid presetGrid(WarpStyle style, double b, double hd, double vd, bool vertical, double aspect)
{
    const double h = vertical ? 1 / aspect : aspect;
    if (vertical) std::swap(hd, vd);
    Grid g = restGrid();
    switch (style) {
    case WarpStyle::Arc: g = arcGrid(b, h); break;
    case WarpStyle::Arch:
        for (size_t j = 0; j < 4; ++j) g[j] = edgeArc(j / 3.0, b, true, h);
        break;
    case WarpStyle::Bulge: g = blendRows(edgeArc(0, b, true, h), edgeArc(1, b, false, h)); break;
    case WarpStyle::ArcLower: g = blendRows(g[0], edgeArc(1, b, false, h)); break;
    case WarpStyle::ArcUpper: g = blendRows(edgeArc(0, b, true, h), g[3]); break;
    case WarpStyle::ShellLower: {
        const Grid a = arcGrid(-b, h);
        g[3] = a[3];
        g[2][0] = a[2][0];
        g[2][3] = a[2][3];
        break;
    }
    case WarpStyle::ShellUpper: {
        const Grid a = arcGrid(b, h);
        g[0] = a[0];
        g[1][0] = a[1][0];
        g[1][3] = a[1][3];
        break;
    }
    case WarpStyle::Flag:
        for (auto& row : g) row[1][1] -= 2 * b, row[2][1] += 2 * b;
        break;
    case WarpStyle::Wave:
        for (size_t j = 1; j < 3; ++j) g[j][1][1] += 4.0 / 3.0 * b, g[j][2][1] -= 4.0 / 3.0 * b;
        break;
    case WarpStyle::Fish: {
        const double f[4] = {-2, -2.0 / 3.0, 2.0 / 3.0, 2};
        for (size_t j = 0; j < 4; ++j) g[j][1][1] += f[j] * b, g[j][2][1] -= f[j] * b;
        break;
    }
    case WarpStyle::Rise:
        for (auto& row : g) row[0][1] += 2 * b, row[1][1] += 2 * b;
        break;
    case WarpStyle::Fisheye:
        for (const auto& [j, i, dx, dy] : {std::tuple{1, 1, -1.0, -1.0}, std::tuple{1, 2, 1.0, -1.0}, std::tuple{2, 1, -1.0, 1.0}, std::tuple{2, 2, 1.0, 1.0}}) {
            g[static_cast<size_t>(j)][static_cast<size_t>(i)][0] += dx * 2.0 / 3.0 * b;
            g[static_cast<size_t>(j)][static_cast<size_t>(i)][1] += dy * 2.0 / 3.0 * b;
        }
        break;
    case WarpStyle::Inflate:
    case WarpStyle::Squeeze: {
        const double s = style == WarpStyle::Inflate ? 1 : -1;
        for (size_t i = 1; i < 3; ++i) g[0][i][1] -= b / 3, g[3][i][1] += b / 3;
        for (size_t j = 1; j < 3; ++j) g[j][0][0] -= s * b / 3, g[j][3][0] += s * b / 3;
        for (const auto& [j, i, dx, dy] : {std::tuple{1, 1, -1.0, -1.0}, std::tuple{1, 2, 1.0, -1.0}, std::tuple{2, 1, -1.0, 1.0}, std::tuple{2, 2, 1.0, 1.0}}) {
            g[static_cast<size_t>(j)][static_cast<size_t>(i)][0] += s * dx * b / 9;
            g[static_cast<size_t>(j)][static_cast<size_t>(i)][1] += dy * b / 9;
        }
        break;
    }
    case WarpStyle::Twist: {
        const double a = std::abs(b);
        if (b >= 0) {
            g[1][1][0] += a, g[1][2][1] += a, g[2][1][1] -= a, g[2][2][0] -= a;
        } else {
            g[1][1][1] += a, g[1][2][0] -= a, g[2][1][0] += a, g[2][2][1] -= a;
        }
        break;
    }
    case WarpStyle::None:
    case WarpStyle::Custom:
    case WarpStyle::Cylinder: break;
    }
    // Distorsion verticale : les rangées du haut et du bas changent d'échelle autour du milieu de leurs bouts
    if (vd != 0) {
        const auto moved = [](const std::array<P2, 4>& row, double s) {
            const P2 m{(row[0][0] + row[3][0]) / 2, (row[0][1] + row[3][1]) / 2};
            std::array<P2, 4> d;
            for (size_t i = 0; i < 4; ++i) d[i] = {m[0] + (row[i][0] - m[0]) * s - row[i][0], m[1] + (row[i][1] - m[1]) * s - row[i][1]};
            return d;
        };
        const auto d0 = moved(g[0], 1 - vd), d3 = moved(g[3], 1 + vd);
        for (size_t j = 0; j < 4; ++j) {
            const double t = j / 3.0;
            for (size_t i = 0; i < 4; ++i) g[j][i][0] += d0[i][0] + (d3[i][0] - d0[i][0]) * t, g[j][i][1] += d0[i][1] + (d3[i][1] - d0[i][1]) * t;
        }
    }
    // Distorsion horizontale : chaque colonne change d'échelle de 1 + hd·(2i/3 − 1)
    if (hd != 0)
        for (size_t i = 0; i < 4; ++i) {
            const double s = 1 + hd * (2.0 * i / 3 - 1);
            const P2 m{(g[0][i][0] + g[3][i][0]) / 2, (g[0][i][1] + g[3][i][1]) / 2};
            for (auto& row : g) row[i] = {m[0] + (row[i][0] - m[0]) * s, m[1] + (row[i][1] - m[1]) * s};
        }
    if (vertical) {
        Grid t;
        for (size_t j = 0; j < 4; ++j)
            for (size_t i = 0; i < 4; ++i) t[j][i] = {g[i][j][1], g[i][j][0]};
        g = t;
    }
    return g;
}

bool isPreset(WarpStyle s) { return s != WarpStyle::None && s != WarpStyle::Custom && s != WarpStyle::Cylinder; }

// Une grille propre : personnalisée ou cylindre
bool meshStyle(WarpStyle s) { return s == WarpStyle::Custom || s == WarpStyle::Cylinder; }

// Rangées de cylinderShape pour g = 0, 0,025 … 1, mesurées sur les rendus de Photoshop (PhotoCraft, #4112) : aucune
// forme close n'a été trouvée
constexpr double kCylinderShape[41][4] = {
    {0.166169, 0.655404, 0.382374, 1.003104}, {0.157304, 0.650228, 0.388326, 1.002685}, {0.148438, 0.645374, 0.394211, 1.007918},
    {0.140060, 0.639652, 0.401415, 1.006938}, {0.131885, 0.634064, 0.408465, 1.006069}, {0.123875, 0.628845, 0.414586, 1.005743},
    {0.116162, 0.623565, 0.421033, 1.005233}, {0.108674, 0.618563, 0.426905, 1.004990}, {0.101198, 0.614439, 0.431943, 1.010787},
    {0.094322, 0.609611, 0.437749, 1.010560}, {0.087757, 0.604929, 0.443406, 1.010361}, {0.081514, 0.600390, 0.448907, 1.010190},
    {0.075599, 0.596012, 0.454288, 1.010019}, {0.069994, 0.591836, 0.459420, 1.009888}, {0.064709, 0.587844, 0.464361, 1.009768},
    {0.059740, 0.584026, 0.469109, 1.009669}, {0.055072, 0.580427, 0.473609, 1.009588}, {0.050712, 0.576990, 0.477904, 1.009528},
    {0.046635, 0.573760, 0.481968, 1.009477}, {0.042824, 0.570758, 0.485764, 1.009440}, {0.039295, 0.567910, 0.489377, 1.009411},
    {0.036023, 0.565229, 0.492800, 1.009382}, {0.032681, 0.563478, 0.495519, 1.015285}, {0.029877, 0.561152, 0.498513, 1.015270},
    {0.027282, 0.559012, 0.501313, 1.015245}, {0.024894, 0.557004, 0.503913, 1.015241}, {0.022693, 0.555163, 0.506331, 1.015225},
    {0.020668, 0.553463, 0.508575, 1.015213}, {0.018816, 0.551877, 0.510651, 1.015217}, {0.017106, 0.550434, 0.512556, 1.015214},
    {0.015542, 0.549100, 0.514319, 1.015213}, {0.014115, 0.547868, 0.515936, 1.015223}, {0.012806, 0.546743, 0.517432, 1.015223},
    {0.011600, 0.545730, 0.518775, 1.015228}, {0.010506, 0.544788, 0.520034, 1.015230}, {0.009510, 0.543920, 0.521179, 1.015238},
    {0.008600, 0.543134, 0.522224, 1.015244}, {0.007763, 0.542420, 0.523173, 1.015251}, {0.007006, 0.541757, 0.524065, 1.015252},
    {0.006315, 0.541164, 0.524867, 1.015252}, {0.005686, 0.540608, 0.525602, 1.015261},
};

// Poignées du Cylindre (craft-libs) : profondeur de départ des deux arcs (en demi-axes), place de départ de la poignée
// d'enroulement sur sa course (10 %, enroulement 0,9 : sur une boîte de 400 px, elle est 20 px à droite du centre),
// écart minimal entre silhouettes et entre bords, profondeur limite
constexpr double kCylinderDepth = 0.5, kCylinderWrapPos = 0.1, kCylinderMinSide = 1, kCylinderDepthLimit = 1;

// Place de la poignée d'enroulement sur sa course (0 au centre, 1 à la silhouette droite) : l'enroulement inversé
double posOfWrap(double g) { return 1 - std::clamp(g, 0.0, 1.0); }
double wrapOfPos(double p) { return 1 - std::clamp(p, 0.0, 1.0); }

// Une profondeur déplacée ou mise à l'échelle reste dans le demi-axe, ou dans sa propre portée si elle le dépasse déjà
double depthDragged(double d0, double step)
{
    const double limit = std::max(kCylinderDepthLimit, std::abs(d0));
    return std::clamp(d0 + step, -limit, limit);
}
double depthScaled(double d0, double k)
{
    const double limit = std::max(kCylinderDepthLimit, std::abs(d0));
    return std::clamp(d0 * k, -limit, limit);
}

// Le style préparé pour la boîte : sa grille et la boîte ; rien si nul
std::optional<std::pair<Grid, Box>> styleGrid(const Warp& w)
{
    if (!isPreset(w.style)) return std::nullopt;
    const double hw = (w.bounds[2] - w.bounds[0]) / 2, hh = (w.bounds[3] - w.bounds[1]) / 2;
    if (!(hw > 0 && hh > 0)) return std::nullopt;
    const auto pct = [](double v) { return std::isfinite(v) ? std::clamp(v / 100, -1.0, 1.0) : 0.0; };
    const double b = pct(w.bend), hd = pct(w.hDistort), vd = pct(w.vDistort);
    if (b == 0 && hd == 0 && vd == 0) return std::nullopt;
    return std::pair{presetGrid(w.style, b, hd, vd, w.vertical, hh / hw), w.bounds};
}

P2 applyGrid(const Grid& g, const Box& b, double x, double y)
{
    const double sw = b[2] - b[0], sh = b[3] - b[1];
    const auto bu = bernstein((x - b[0]) / sw), bv = bernstein((y - b[1]) / sh);
    double px = 0, py = 0;
    for (size_t j = 0; j < 4; ++j)
        for (size_t i = 0; i < 4; ++i) px += bu[i] * bv[j] * g[j][i][0], py += bu[i] * bv[j] * g[j][i][1];
    return {b[0] + px * sw, b[1] + py * sh};
}

std::optional<std::pair<double, double>> bendHandleOf(WarpStyle s)
{
    switch (s) {
    case WarpStyle::Arc:
    case WarpStyle::ArcUpper:
    case WarpStyle::Arch:
    case WarpStyle::Bulge:
    case WarpStyle::ShellUpper:
    case WarpStyle::Inflate:
    case WarpStyle::Squeeze: return std::pair{0.5, 0.0};
    case WarpStyle::ArcLower:
    case WarpStyle::ShellLower: return std::pair{0.5, 1.0};
    case WarpStyle::Flag:
    case WarpStyle::Fish: return std::pair{0.25, 0.0};
    case WarpStyle::Wave: return std::pair{0.25, 0.5};
    case WarpStyle::Rise: return std::pair{0.0, 0.0};
    case WarpStyle::Fisheye: return std::pair{0.5, 1.0 / 3.0};
    case WarpStyle::Twist: return std::pair{1.0 / 3.0, 0.5};
    default: return std::nullopt;
    }
}

void moveControlPoints(std::vector<P2>& points, size_t nx, size_t ny, size_t cols, size_t rows, const std::vector<double>& shares, P2 d)
{
    for (size_t j = 0; j < ny; ++j)
        for (size_t i = 0; i < nx; ++i) {
            const size_t ai = std::min((i + 1) / 3, cols), aj = std::min((j + 1) / 3, rows);
            const double share = shares[aj * (cols + 1) + ai];
            points[j * nx + i][0] += d[0] * share;
            points[j * nx + i][1] += d[1] * share;
        }
}

bool removeSplit(BezierMesh& m, double s, double t, std::optional<size_t> picked)
{
    // L'ancre choisie désigne ses lignes par ses nœuds : retrouver (s, t) dans une grille déformée peut tomber dans un
    // autre carreau (PhotoCraft)
    if (picked && *picked < m.points.size()) {
        const size_t nx = m.nx(), ny = m.ny();
        const size_t x = *picked % nx, y = *picked / nx;
        if (x % 3 == 0 && y % 3 == 0) {
            const bool vertical = x > 0 && x < nx - 1;
            const bool horizontal = y > 0 && y < ny - 1;
            // Un croisement désigne ses deux lignes, où qu'elles soient par rapport au centre (PhotoCraft #27818)
            if (vertical && horizontal) return m.removeSplitU(x / 3) && m.removeSplitV(y / 3);
            if (vertical) return m.removeSplitU(x / 3);
            if (horizontal) return m.removeSplitV(y / 3);
        }
    }
    std::optional<size_t> iu, iv;
    double du = std::numeric_limits<double>::max(), dv = du;
    for (size_t i = 1; i + 1 < m.us.size(); ++i)
        if (std::abs(m.us[i] - s) < du) du = std::abs(m.us[i] - s), iu = i;
    for (size_t i = 1; i + 1 < m.vs.size(); ++i)
        if (std::abs(m.vs[i] - t) < dv) dv = std::abs(m.vs[i] - t), iv = i;
    if (iu && du <= dv) return m.removeSplitU(*iu);
    if (iv) return m.removeSplitV(*iv);
    if (iu) return m.removeSplitU(*iu);
    return false;
}

} // namespace

// ---------------------------------------------------------------- grille

BezierMesh BezierMesh::identity(Box b, size_t cols, size_t rows)
{
    cols = std::clamp<size_t>(cols, 1, 64), rows = std::clamp<size_t>(rows, 1, 64);
    std::vector<double> us, vs;
    for (size_t i = 0; i <= cols; ++i) us.push_back(static_cast<double>(i) / static_cast<double>(cols));
    for (size_t i = 0; i <= rows; ++i) vs.push_back(static_cast<double>(i) / static_cast<double>(rows));
    return fit([b](double s, double t) { return P2{b[0] + s * (b[2] - b[0]), b[1] + t * (b[3] - b[1])}; }, us, vs);
}

BezierMesh BezierMesh::fit(const std::function<P2(double, double)>& f, std::vector<double> us, std::vector<double> vs)
{
    const size_t pc = us.size() - 1, pr = vs.size() - 1;
    const size_t nx = 3 * pc + 1, ny = 3 * pr + 1;
    std::vector<P2> points(nx * ny);
    for (size_t pj = 0; pj < pr; ++pj)
        for (size_t pi = 0; pi < pc; ++pi) {
            P2 s[4][4];
            for (size_t j = 0; j < 4; ++j)
                for (size_t i = 0; i < 4; ++i) s[j][i] = f(us[pi] + (us[pi + 1] - us[pi]) * i / 3.0, vs[pj] + (vs[pj + 1] - vs[pj]) * j / 3.0);
            for (size_t j = 0; j < 4; ++j)
                for (size_t i = 0; i < 4; ++i) {
                    P2 acc{0, 0};
                    for (size_t a = 0; a < 4; ++a)
                        for (size_t b = 0; b < 4; ++b) {
                            const double k = kBernInv[j][a] * kBernInv[i][b];
                            acc[0] += k * s[a][b][0], acc[1] += k * s[a][b][1];
                        }
                    points[(3 * pj + j) * nx + 3 * pi + i] = acc;
                }
        }
    return {std::move(us), std::move(vs), std::move(points)};
}

std::optional<BezierMesh> BezierMesh::fittedTo(const std::vector<std::pair<P2, P2>>& samples) const
{
    if (!valid() || samples.empty()) return std::nullopt;
    const size_t n = points.size(), wide = nx();
    const auto local = [](const std::vector<double>& k, double s) {
        const size_t i = static_cast<size_t>(std::lower_bound(k.begin() + 1, k.end() - 1, s) - (k.begin() + 1));
        const double a = (s - k[i]) / (k[i + 1] - k[i]), b = 1 - a;
        return std::pair{i, std::array{b * b * b, 3 * a * b * b, 3 * a * a * b, a * a * a}};
    };
    // Les équations normales du déplacement de chaque point ; la petite diagonale tient ceux qu'aucun échantillon n'atteint
    std::vector<double> m(n * n, 0.0);
    std::vector<P2> d(n, P2{0, 0});
    for (size_t k = 0; k < n; ++k) m[k * n + k] = 1e-7 * static_cast<double>(samples.size());
    for (const auto& [at, to] : samples) {
        const auto [pi, wu] = local(us, std::clamp(at[0], 0.0, 1.0));
        const auto [pj, wv] = local(vs, std::clamp(at[1], 0.0, 1.0));
        std::array<std::pair<size_t, double>, 16> reach;
        for (size_t k = 0; k < 16; ++k) reach[k] = {(3 * pj + k / 4) * wide + 3 * pi + k % 4, wv[k / 4] * wu[k % 4]};
        const P2 now = eval(at[0], at[1]);
        for (const auto& [r, wr] : reach) {
            d[r][0] += wr * (to[0] - now[0]);
            d[r][1] += wr * (to[1] - now[1]);
            for (const auto& [c, wc] : reach) m[r * n + c] += wr * wc;
        }
    }
    // Cholesky : m devient son facteur inférieur, puis deux descentes triangulaires
    for (size_t j = 0; j < n; ++j)
        for (size_t i = j; i < n; ++i) {
            double v = m[i * n + j];
            for (size_t k = 0; k < j; ++k) v -= m[i * n + k] * m[j * n + k];
            if (i == j && !(v > 0)) return std::nullopt;
            m[i * n + j] = i == j ? std::sqrt(v) : v / m[j * n + j];
        }
    BezierMesh out = *this;
    for (size_t axis = 0; axis < 2; ++axis) {
        for (size_t i = 0; i < n; ++i) {
            for (size_t k = 0; k < i; ++k) d[i][axis] -= m[i * n + k] * d[k][axis];
            d[i][axis] /= m[i * n + i];
        }
        for (size_t i = n; i-- > 0;) {
            for (size_t k = i + 1; k < n; ++k) d[i][axis] -= m[k * n + i] * d[k][axis];
            d[i][axis] /= m[i * n + i];
        }
        for (size_t i = 0; i < n; ++i) out.points[i][axis] += d[i][axis];
    }
    return out.valid() ? std::optional(std::move(out)) : std::nullopt;
}

bool BezierMesh::valid() const
{
    const auto knotsOk = [](const std::vector<double>& k) {
        if (k.size() < 2 || k.size() > 65 || k.front() != 0 || k.back() != 1) return false;
        for (size_t i = 1; i < k.size(); ++i)
            if (!(k[i] > k[i - 1])) return false;
        return true;
    };
    if (!knotsOk(us) || !knotsOk(vs) || points.size() != nx() * ny()) return false;
    return std::all_of(points.begin(), points.end(), [](const P2& p) { return std::isfinite(p[0]) && std::isfinite(p[1]); });
}

P2 BezierMesh::eval(double s, double t) const
{
    if (us.size() < 2 || vs.size() < 2) return {0, 0};
    // Hors de 0..1, la surface est prolongée par le carreau du bord (bord adouci du rendu)
    const auto [pi, a] = locate(us, s, false);
    const auto [pj, b] = locate(vs, t, false);
    const auto ba = bernstein(a), bb = bernstein(b);
    const size_t n = nx();
    P2 out{0, 0};
    for (size_t j = 0; j < 4; ++j)
        for (size_t i = 0; i < 4; ++i) {
            const P2& p = points[(3 * pj + j) * n + 3 * pi + i];
            const double k = ba[i] * bb[j];
            out[0] += p[0] * k, out[1] += p[1] * k;
        }
    return out;
}

bool BezierMesh::splitU(double s)
{
    const auto [pi, a] = locate(us, s);
    if (!(a >= 0.01 && a <= 0.99)) return false;
    const size_t n = nx(), m = ny();
    std::vector<P2> pts;
    pts.reserve((n + 3) * m);
    for (size_t j = 0; j < m; ++j) {
        const P2* row = points.data() + j * n;
        pts.insert(pts.end(), row, row + 3 * pi);
        const auto seg = splitCubic({row[3 * pi], row[3 * pi + 1], row[3 * pi + 2], row[3 * pi + 3]}, a);
        pts.insert(pts.end(), seg.begin(), seg.end());
        pts.insert(pts.end(), row + 3 * pi + 4, row + n);
    }
    points = std::move(pts);
    us.insert(us.begin() + static_cast<std::ptrdiff_t>(pi + 1), std::clamp(s, 0.0, 1.0));
    return true;
}

bool BezierMesh::splitV(double t)
{
    transpose();
    const bool ok = splitU(t);
    transpose();
    return ok;
}

bool BezierMesh::removeSplitU(size_t k)
{
    if (k == 0 || k + 1 >= us.size()) return false;
    const double a = (us[k] - us[k - 1]) / (us[k + 1] - us[k - 1]);
    const size_t n = nx(), m = ny();
    std::vector<P2> pts;
    pts.reserve((n - 3) * m);
    const size_t c0 = 3 * (k - 1);
    for (size_t j = 0; j < m; ++j) {
        const P2* row = points.data() + j * n;
        const P2 p0 = row[c0], q1 = row[c0 + 1], r2 = row[c0 + 5], p3 = row[c0 + 6];
        // de Casteljau à l'envers : q1 = lerp(p0, p1, a), r2 = lerp(p2, p3, a)
        const P2 p1{(q1[0] - (1 - a) * p0[0]) / a, (q1[1] - (1 - a) * p0[1]) / a};
        const P2 p2{(r2[0] - a * p3[0]) / (1 - a), (r2[1] - a * p3[1]) / (1 - a)};
        pts.insert(pts.end(), row, row + c0);
        pts.insert(pts.end(), {p0, p1, p2, p3});
        pts.insert(pts.end(), row + c0 + 7, row + n);
    }
    points = std::move(pts);
    us.erase(us.begin() + static_cast<std::ptrdiff_t>(k));
    return true;
}

bool BezierMesh::removeSplitV(size_t k)
{
    transpose();
    const bool ok = removeSplitU(k);
    transpose();
    return ok;
}

void BezierMesh::transpose()
{
    const size_t n = nx(), m = ny();
    std::vector<P2> pts(n * m);
    for (size_t j = 0; j < m; ++j)
        for (size_t i = 0; i < n; ++i) pts[i * m + j] = points[j * n + i];
    points = std::move(pts);
    std::swap(us, vs);
}

std::pair<double, double> BezierMesh::paramAt(P2 p) const
{
    constexpr int n = 48;
    double bs = 0.5, bt = 0.5, bd = std::numeric_limits<double>::max();
    for (int j = 0; j <= n; ++j)
        for (int i = 0; i <= n; ++i) {
            const double s = static_cast<double>(i) / n, t = static_cast<double>(j) / n;
            const P2 q = eval(s, t);
            const double d = (q[0] - p[0]) * (q[0] - p[0]) + (q[1] - p[1]) * (q[1] - p[1]);
            if (d < bd) bs = s, bt = t, bd = d;
        }
    double s = bs, t = bt;
    for (int k = 0; k < 12; ++k) {
        constexpr double h = 1e-5;
        const P2 q = eval(s, t), qs = eval(s + h, t), qt = eval(s, t + h);
        const double a = (qs[0] - q[0]) / h, b = (qt[0] - q[0]) / h, c = (qs[1] - q[1]) / h, d = (qt[1] - q[1]) / h;
        const double det = a * d - b * c;
        if (std::abs(det) < 1e-12) break;
        const double ex = p[0] - q[0], ey = p[1] - q[1];
        s = std::clamp(s + (d * ex - b * ey) / det, 0.0, 1.0);
        t = std::clamp(t + (a * ey - c * ex) / det, 0.0, 1.0);
    }
    return {s, t};
}

void BezierMesh::pull(const std::vector<P2>& base, double s, double t, P2 d)
{
    constexpr double kBorderZone = 0.12, kReach = 1.8;
    if (base.size() != points.size() || !std::isfinite(d[0]) || !std::isfinite(d[1])) return;
    points = base;
    const size_t cols = us.size() - 1, rows = vs.size() - 1;
    const auto [pi, a] = locate(us, s);
    const auto [pj, b] = locate(vs, t);
    const auto ba = bernstein(a), bb = bernstein(b);
    const size_t n = nx();
    const auto anchor = [&](size_t ai, size_t aj) { return 3 * aj * n + 3 * ai < base.size() ? base[3 * aj * n + 3 * ai] : P2{0, 0}; };
    const P2 at0 = eval(s, t);
    const P2 target{at0[0] + d[0], at0[1] + d[1]};
    double size = 1;
    for (size_t k = 0; k < 2; ++k) {
        const double vals[4] = {anchor(pi, pj)[k], anchor(pi + 1, pj)[k], anchor(pi, pj + 1)[k], anchor(pi + 1, pj + 1)[k]};
        size = std::max(size, *std::max_element(vals, vals + 4) - *std::min_element(vals, vals + 4));
    }
    const double radius = kReach * size;
    const double innerW = (ba[1] + ba[2]) * (bb[1] + bb[2]);
    const double interior = std::clamp(innerW / 0.5625, 0.0, 1.0);
    const double toBorder = std::min({s, 1 - s, t, 1 - t});
    const double nearBorder = std::clamp(1 - toBorder / kBorderZone, 0.0, 1.0);
    const auto meshCorner = [&](size_t ai, size_t aj) { return (ai == 0 || ai == cols) && (aj == 0 || aj == rows); };
    const auto reach = [&](size_t ai, size_t aj, double wa, double wb) {
        const bool border = ai == 0 || ai == cols || aj == 0 || aj == rows;
        return meshCorner(ai, aj) ? 0.0 : wa * wb * (border ? nearBorder : 1.0);
    };
    const std::array<std::tuple<size_t, size_t, double>, 4> corner{
        std::tuple{pi, pj, reach(pi, pj, ba[0] + ba[1], bb[0] + bb[1])}, std::tuple{pi + 1, pj, reach(pi + 1, pj, ba[2] + ba[3], bb[0] + bb[1])},
        std::tuple{pi, pj + 1, reach(pi, pj + 1, ba[0] + ba[1], bb[2] + bb[3])}, std::tuple{pi + 1, pj + 1, reach(pi + 1, pj + 1, ba[2] + ba[3], bb[2] + bb[3])}};
    std::vector<double> share((cols + 1) * (rows + 1), 0);
    for (size_t aj = 0; aj <= rows; ++aj)
        for (size_t ai = 0; ai <= cols; ++ai) {
            const P2 p = anchor(ai, aj);
            const double x = std::clamp(std::hypot(p[0] - at0[0], p[1] - at0[1]) / radius, 0.0, 1.0);
            const double fall = 0.5 * (1 + std::cos(kPi * x));
            const bool border = ai == 0 || ai == cols || aj == 0 || aj == rows;
            const double edge = meshCorner(ai, aj) ? 0 : border ? nearBorder : 1;
            share[aj * (cols + 1) + ai] = fall * edge;
        }
    for (const auto& [ai, aj, w] : corner) {
        double& f = share[aj * (cols + 1) + ai];
        f = std::max(f, (1 - interior) * w);
    }
    const size_t m = ny();
    moveControlPoints(points, n, m, cols, rows, share, d);
    double norm = 0;
    for (size_t j : {1, 2})
        for (size_t i : {1, 2}) norm += std::pow(ba[i] * bb[j], 2);
    double cornerNorm = 0;
    for (const auto& c : corner) cornerNorm += std::get<2>(c) * std::get<2>(c);
    const double innerPart = cornerNorm > 1e-12 ? std::min(innerW / 0.15, 1.0) : 1.0;
    std::vector<std::pair<size_t, double>> edge;
    for (size_t k : {1, 2}) {
        if (pi == 0) edge.emplace_back((3 * pj + k) * n + 3 * pi, ba[0] * bb[k]);
        if (pi + 1 == cols) edge.emplace_back((3 * pj + k) * n + 3 * pi + 3, ba[3] * bb[k]);
        if (pj == 0) edge.emplace_back(3 * pj * n + 3 * pi + k, ba[k] * bb[0]);
        if (pj + 1 == rows) edge.emplace_back((3 * pj + 3) * n + 3 * pi + k, ba[k] * bb[3]);
    }
    double edgeNorm = 0;
    for (const auto& e : edge) edgeNorm += e.second * e.second;
    const double edgePart = edgeNorm > 1e-12 ? nearBorder : 0;
    const double innerShare = (1 - edgePart) * innerPart, cornerShare = (1 - edgePart) * (1 - innerPart);
    for (int it = 0; it < 60; ++it) {
        const P2 now = eval(s, t);
        const P2 rem{target[0] - now[0], target[1] - now[1]};
        if (std::hypot(rem[0], rem[1]) < 1e-9) break;
        if (innerShare > 0 && norm > 0)
            for (size_t j : {1, 2})
                for (size_t i : {1, 2}) {
                    const double k = ba[i] * bb[j] / norm * innerShare;
                    P2& p = points[(3 * pj + j) * n + 3 * pi + i];
                    p[0] += rem[0] * k, p[1] += rem[1] * k;
                }
        if (edgePart > 0)
            for (const auto& [idx, w] : edge)
                if (idx < points.size()) {
                    const double k = w / edgeNorm * edgePart;
                    points[idx][0] += rem[0] * k, points[idx][1] += rem[1] * k;
                }
        if (cornerShare > 0 && cornerNorm > 0)
            for (const auto& [ai, aj, w] : corner) {
                const double k = w / cornerNorm * cornerShare;
                for (int dj = -1; dj <= 1; ++dj)
                    for (int di = -1; di <= 1; ++di) {
                        const auto i = static_cast<std::ptrdiff_t>(3 * ai) + di, j = static_cast<std::ptrdiff_t>(3 * aj) + dj;
                        if (i >= 0 && j >= 0 && static_cast<size_t>(i) < n && static_cast<size_t>(j) < m) {
                            P2& p = points[static_cast<size_t>(j) * n + static_cast<size_t>(i)];
                            p[0] += rem[0] * k, p[1] += rem[1] * k;
                        }
                    }
            }
        for (int k = 0; k < 3; ++k) smoothLines(3 * pi >= 3 ? 3 * pi - 3 : 0, 3 * pi + 7, 3 * pj >= 3 ? 3 * pj - 3 : 0, 3 * pj + 7);
    }
}

void BezierMesh::smoothLines(size_t i0, size_t i1, size_t j0, size_t j1)
{
    const size_t n = nx();
    i1 = std::min(i1, n), j1 = std::min(j1, ny());
    struct Triple {
        size_t l, c, r;
        double hl, hr;
    };
    std::vector<Triple> triples;
    for (size_t a = 1; a + 1 < us.size(); ++a)
        if (3 * a >= i0 && 3 * a < i1)
            for (size_t j = j0; j < j1; ++j) triples.push_back({j * n + 3 * a - 1, j * n + 3 * a, j * n + 3 * a + 1, us[a] - us[a - 1], us[a + 1] - us[a]});
    for (size_t b = 1; b + 1 < vs.size(); ++b)
        if (3 * b >= j0 && 3 * b < j1)
            for (size_t i = i0; i < i1; ++i) triples.push_back({(3 * b - 1) * n + i, 3 * b * n + i, (3 * b + 1) * n + i, vs[b] - vs[b - 1], vs[b + 1] - vs[b]});
    for (const Triple& t : triples) {
        const P2 pl = points[t.l], pc = points[t.c], pr = points[t.r];
        const P2 tan{((pc[0] - pl[0]) / t.hl + (pr[0] - pc[0]) / t.hr) / 2, ((pc[1] - pl[1]) / t.hl + (pr[1] - pc[1]) / t.hr) / 2};
        points[t.l] = {pc[0] - tan[0] * t.hl, pc[1] - tan[1] * t.hl};
        points[t.r] = {pc[0] + tan[0] * t.hr, pc[1] + tan[1] * t.hr};
    }
}

bool BezierMesh::isSplitPoint(size_t index) const
{
    const size_t i = index % nx(), j = index / nx();
    return index < points.size() && i % 3 == 0 && j % 3 == 0 && ((i > 0 && i + 1 < nx()) || (j > 0 && j + 1 < ny()));
}

std::optional<std::pair<size_t, size_t>> BezierMesh::handlePair(size_t index) const
{
    if (index >= points.size()) return std::nullopt;
    const size_t n = nx(), i = index % n, j = index / n;
    const auto pair = [](size_t k, size_t count) -> std::optional<std::pair<size_t, size_t>> {
        const size_t a = (k + 1) / 3 * 3;
        if (a == 0 || a + 1 >= count) return std::nullopt;
        return std::pair{a, 2 * a - k};
    };
    if (i % 3 != 0 && j % 3 == 0) {
        if (const auto p = pair(i, n)) return std::pair{j * n + p->first, j * n + p->second};
    } else if (i % 3 == 0 && j % 3 != 0) {
        if (const auto p = pair(j, ny())) return std::pair{p->first * n + i, p->second * n + i};
    }
    return std::nullopt;
}

void BezierMesh::shiftHandle(size_t index, P2 d)
{
    const size_t n = nx(), i = index % n, j = index / n;
    const auto shift = [&](size_t k) { points[k][0] += d[0], points[k][1] += d[1]; };
    shift(index);
    if (j % 3 == 0) {
        if (j > 0) shift(index - n);
        if (j + 1 < ny()) shift(index + n);
    } else {
        if (i > 0) shift(index - 1);
        if (i + 1 < n) shift(index + 1);
    }
}

void BezierMesh::alignHandles(size_t index)
{
    for (const size_t step : {size_t(1), nx()}) {
        // Demandé à la poignée qui suit le point : seule une ligne qui continue en a une avant lui aussi
        const auto pair = handlePair(index + step);
        if (!pair || pair->first != index) continue;
        const size_t before = pair->second;
        const auto from = [&](size_t k) { return P2{points[k][0] - points[index][0], points[k][1] - points[index][1]}; };
        const P2 l = from(before), r = from(index + step);
        P2 line{r[0] - l[0], r[1] - l[1]};
        if (std::hypot(line[0], line[1]) <= 1e-12) line = r; // les deux au même endroit : la droite va du point à lui
        const double length = std::hypot(line[0], line[1]);
        if (length <= 1e-12) continue;
        const P2 u{line[0] / length, line[1] / length};
        for (const auto& [at, h, side] : {std::tuple{before, l, -1.0}, std::tuple{index + step, r, 1.0}}) {
            // Repliée sur l'autre, une poignée garde sa longueur au lieu de passer de l'autre côté
            const double on = side * (h[0] * u[0] + h[1] * u[1]);
            const double k = side * (on > 0 ? on : std::hypot(h[0], h[1]));
            const P2 d{u[0] * k - h[0], u[1] * k - h[1]};
            if (std::hypot(d[0], d[1]) > 1e-9 * length) shiftHandle(at, d); // sinon elle est déjà sur la droite
        }
    }
}

void BezierMesh::dragPoint(const std::vector<P2>& base, size_t index, P2 d, bool corner)
{
    if (base.size() != points.size() || index >= base.size() || !std::isfinite(d[0]) || !std::isfinite(d[1])) return;
    points = base;
    const size_t n = nx(), m = ny();
    const size_t i = index % n, j = index / n;
    const auto shift = [&](std::ptrdiff_t ii, std::ptrdiff_t jj, P2 dd) {
        if (ii >= 0 && jj >= 0 && static_cast<size_t>(ii) < n && static_cast<size_t>(jj) < m) {
            P2& p = points[static_cast<size_t>(jj) * n + static_cast<size_t>(ii)];
            p[0] += dd[0], p[1] += dd[1];
        }
    };
    const auto ii = static_cast<std::ptrdiff_t>(i), jj = static_cast<std::ptrdiff_t>(j);
    if (i % 3 == 0 && j % 3 == 0) {
        for (int dj = -1; dj <= 1; ++dj)
            for (int di = -1; di <= 1; ++di) shift(ii + di, jj + dj, d);
    } else if (const auto pair = handlePair(index)) {
        const auto [anchor, other] = *pair;
        const auto from = [&](size_t k) { return P2{base[k][0] - base[anchor][0], base[k][1] - base[anchor][1]}; };
        const P2 old = from(index);
        shiftHandle(index, d);
        // Une poignée ramenée sur son point n'a plus de direction : les autres restent
        const auto to = direction({old[0] + d[0], old[1] + d[1]});
        if (corner || !to) return;
        double cos = 0, sin = 0;
        if (const auto was = direction(old)) {
            cos = (*was)[0] * (*to)[0] + (*was)[1] * (*to)[1], sin = (*was)[0] * (*to)[1] - (*was)[1] * (*to)[0];
        } else {
            // Partie de son point, elle n'a pas d'angle : celle d'en face va à l'opposé
            const P2 h = from(other);
            const double length = std::hypot(h[0], h[1]);
            shiftHandle(other, {-(*to)[0] * length - h[0], -(*to)[1] * length - h[1]});
            return;
        }
        const auto turn = [&](size_t k) {
            const P2 h = from(k);
            shiftHandle(k, {h[0] * cos - h[1] * sin - h[0], h[0] * sin + h[1] * cos - h[1]});
        };
        turn(other);
        const size_t across = (index > anchor ? index - anchor : anchor - index) == 1 ? n : 1;
        if (const auto crossing = handlePair(anchor + across); crossing && crossing->first == anchor) turn(crossing->second), turn(anchor + across);
    } else if (i % 3 == 0 || j % 3 == 0) {
        shiftHandle(index, d);
    } else {
        shift(ii, jj, d);
    }
}

void BezierMesh::dragPoints(const std::vector<P2>& base, const std::vector<size_t>& anchors, size_t index, P2 d)
{
    if (anchors.size() < 2) {
        dragPoint(base, index, d);
        return;
    }
    if (base.size() != points.size() || !std::isfinite(d[0]) || !std::isfinite(d[1])) return;
    std::vector<P2> moved = base;
    for (const size_t a : anchors) {
        if (a >= base.size()) continue;
        BezierMesh one = *this;
        one.dragPoint(base, a, d);
        for (size_t k = 0; k < moved.size(); ++k) moved[k][0] += one.points[k][0] - base[k][0], moved[k][1] += one.points[k][1] - base[k][1];
    }
    points = std::move(moved);
}

Box BezierMesh::controlBounds() const
{
    Box b{std::numeric_limits<double>::max(), std::numeric_limits<double>::max(), std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest()};
    for (const P2& p : points) b = {std::min(b[0], p[0]), std::min(b[1], p[1]), std::max(b[2], p[0]), std::max(b[3], p[1])};
    return b;
}

// ---------------------------------------------------------------- déformation

void Warp::keepCorners(const std::vector<P2>& kept)
{
    std::vector<P2> out;
    if (style == WarpStyle::Custom && mesh) {
        // Une édition copie les nœuds qu'elle garde : la comparaison est exacte (PhotoCraft)
        const auto knot = [](const std::vector<double>& knots, double v) { return static_cast<size_t>(std::find(knots.begin(), knots.end(), v) - knots.begin()); };
        for (const P2& c : kept) {
            const size_t i = knot(mesh->us, c[0]), j = knot(mesh->vs, c[1]);
            if (i < mesh->us.size() && j < mesh->vs.size() && mesh->isSplitPoint(3 * j * mesh->nx() + 3 * i) && std::find(out.begin(), out.end(), c) == out.end())
                out.push_back(c);
        }
    }
    corners = std::move(out);
}

bool Warp::isCorner(size_t index) const
{
    if (style != WarpStyle::Custom || !mesh || !mesh->isSplitPoint(index)) return false;
    return std::find(corners.begin(), corners.end(), P2{mesh->us[index % mesh->nx() / 3], mesh->vs[index / mesh->nx() / 3]}) != corners.end();
}

bool Warp::convertAnchor(size_t index)
{
    if (style != WarpStyle::Custom || !mesh || !mesh->isSplitPoint(index)) return false;
    const P2 at{mesh->us[index % mesh->nx() / 3], mesh->vs[index / mesh->nx() / 3]};
    if (isCorner(index)) {
        std::erase(corners, at);
        mesh->alignHandles(index);
    } else {
        corners.push_back(at);
    }
    return true;
}

void Warp::dragPoint(const std::vector<P2>& base, size_t index, P2 d)
{
    if (!mesh) return;
    const auto pair = mesh->handlePair(index);
    mesh->dragPoint(base, index, d, pair && isCorner(pair->first));
}

std::pair<double, double> Warp::map(double x, double y) const
{
    if (meshStyle(style)) {
        if (!mesh) return {x, y};
        const double w = bounds[2] - bounds[0], h = bounds[3] - bounds[1];
        if (w <= 0 || h <= 0) return {x, y};
        const P2 p = mesh->eval((x - bounds[0]) / w, (y - bounds[1]) / h);
        return {p[0], p[1]};
    }
    if (const auto g = styleGrid(*this)) {
        const P2 p = applyGrid(g->first, g->second, x, y);
        return {p[0] + moved[0], p[1] + moved[1]};
    }
    return {x + moved[0], y + moved[1]};
}

namespace {

struct Reach {
    double s = 0.5, t = 0.5, d = std::numeric_limits<double>::max(); // point du carré unité et carré de sa distance à la cible
};

// Gauss-Newton amorti sur le carré de la distance de at(s, t) à la cible, gardé dans le carré unité : une coordonnée sur
// un bord que la pente pousse dehors y reste (PhotoCraft, StyleWarp::refine_unapply)
Reach refineReach(Reach from, P2 target, const std::function<P2(double, double)>& at)
{
    const auto cost = [&](double s, double t) {
        const P2 q = at(s, t);
        return (q[0] - target[0]) * (q[0] - target[0]) + (q[1] - target[1]) * (q[1] - target[1]);
    };
    auto [s, t, c] = from;
    double lambda = 1e-3;
    for (int turn = 0; turn < 60 && c >= 1e-24; ++turn) {
        constexpr double h = 1e-6;
        const double hs = s + h <= 1 ? h : -h, ht = t + h <= 1 ? h : -h;
        const P2 q = at(s, t), qs = at(s + hs, t), qt = at(s, t + ht);
        const double a = (qs[0] - q[0]) / hs, b = (qt[0] - q[0]) / ht, e = (qs[1] - q[1]) / hs, f = (qt[1] - q[1]) / ht;
        const double rx = q[0] - target[0], ry = q[1] - target[1];
        const double gs = a * rx + e * ry, gt = b * rx + f * ry;
        const bool freeS = !((s <= 0 && gs > 0) || (s >= 1 && gs < 0)), freeT = !((t <= 0 && gt > 0) || (t >= 1 && gt < 0));
        if (!freeS && !freeT) break;
        const double ss = a * a + e * e, st = a * b + e * f, tt = b * b + f * f;
        bool moved = false;
        for (int k = 0; k < 12; ++k) { // plus d'amorti jusqu'à ce qu'un pas rapproche
            const double m = ss * (1 + lambda) + 1e-12, n = tt * (1 + lambda) + 1e-12;
            double ds = 0, dt = 0;
            if (freeS && freeT) {
                const double det = m * n - st * st;
                if (std::abs(det) >= 1e-300) ds = -(n * gs - st * gt) / det, dt = -(m * gt - st * gs) / det;
            } else if (freeS) {
                ds = -gs / m;
            } else {
                dt = -gt / n;
            }
            const double ns = std::clamp(s + ds, 0.0, 1.0), nt = std::clamp(t + dt, 0.0, 1.0), nc = cost(ns, nt);
            if (nc < c) {
                moved = c - nc > 1e-18;
                s = ns, t = nt, c = nc;
                lambda = std::max(lambda / 3, 1e-9);
                break;
            }
            lambda *= 4;
        }
        if (!moved) break;
    }
    return {s, t, c};
}

} // namespace

std::optional<std::pair<double, double>> Warp::unmap(double x, double y) const
{
    const double w = bounds[2] - bounds[0], h = bounds[3] - bounds[1];
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(w) || !std::isfinite(h) || w <= 0 || h <= 0) return std::nullopt;
    const auto style = styleGrid(*this); // préparée une fois
    const auto at = [&](double s, double t) -> P2 {
        const double px = bounds[0] + s * w, py = bounds[1] + t * h;
        if (style) {
            const P2 p = applyGrid(style->first, style->second, px, py);
            return {p[0] + moved[0], p[1] + moved[1]};
        }
        const auto [qx, qy] = map(px, py);
        return {qx, qy};
    };
    constexpr int n = 32;
    constexpr size_t starts = 6;
    std::vector<Reach> grid;
    grid.reserve((n + 1) * (n + 1));
    for (int j = 0; j <= n; ++j)
        for (int i = 0; i <= n; ++i) {
            const P2 q = at(double(i) / n, double(j) / n);
            const double d = (q[0] - x) * (q[0] - x) + (q[1] - y) * (q[1] - y);
            if (!std::isfinite(d)) return std::nullopt;
            grid.push_back({double(i) / n, double(j) / n, d});
        }
    std::stable_sort(grid.begin(), grid.end(), [](const Reach& a, const Reach& b) { return a.d < b.d; });
    // Départs écartés les uns des autres : une déformation qui se replie a plusieurs creux
    std::vector<Reach> from;
    for (const Reach& g : grid) {
        if (std::any_of(from.begin(), from.end(), [&](const Reach& o) { return std::max(std::abs(o.s - g.s), std::abs(o.t - g.t)) <= 0.2; })) continue;
        from.push_back(g);
        if (from.size() == starts) break;
    }
    Reach best;
    for (const Reach& f : from)
        if (const Reach r = refineReach(f, {x, y}, at); r.d < best.d) best = r;
    return std::pair{bounds[0] + best.s * w, bounds[1] + best.t * h};
}

bool Warp::isIdentity() const
{
    if (style == WarpStyle::None) return true;
    // Des flèches opposées s'annulent, au bruit des flottants près dans une vue tournée
    if (!meshStyle(style)) return !styleGrid(*this) && std::hypot(moved[0], moved[1]) < 1e-9;
    if (!mesh) return true;
    if (!mesh->valid()) return false;
    const size_t pc = mesh->us.size() - 1, pr = mesh->vs.size() - 1, n = mesh->nx();
    for (size_t pj = 0; pj < pr; ++pj)
        for (size_t j = 0; j < 4; ++j) {
            const double v = mesh->vs[pj] + (mesh->vs[pj + 1] - mesh->vs[pj]) * j / 3.0;
            for (size_t pi = 0; pi < pc; ++pi)
                for (size_t i = 0; i < 4; ++i) {
                    const double u = mesh->us[pi] + (mesh->us[pi + 1] - mesh->us[pi]) * i / 3.0;
                    const P2 e{bounds[0] + u * (bounds[2] - bounds[0]), bounds[1] + v * (bounds[3] - bounds[1])};
                    const P2& a = mesh->points[(3 * pj + j) * n + 3 * pi + i];
                    const auto tol = [](double x) { return std::min(1e-9 * std::max(std::abs(x), 1.0), 1e-6); };
                    if (std::abs(a[0] - e[0]) >= tol(e[0]) || std::abs(a[1] - e[1]) >= tol(e[1])) return false;
                }
        }
    return true;
}

BezierMesh Warp::toMesh(size_t cols, size_t rows) const
{
    if (meshStyle(style) && mesh) return *mesh;
    cols = std::clamp<size_t>(cols, 1, 64), rows = std::clamp<size_t>(rows, 1, 64);
    if (const auto g = styleGrid(*this)) {
        BezierMesh m;
        m.us = {0, 1}, m.vs = {0, 1};
        const Box& b = g->second;
        for (const auto& row : g->first)
            for (const P2& p : row) m.points.push_back({b[0] + p[0] * (b[2] - b[0]) + moved[0], b[1] + p[1] * (b[3] - b[1]) + moved[1]});
        for (size_t i = 1; i < cols; ++i) m.splitU(static_cast<double>(i) / static_cast<double>(cols));
        for (size_t j = 1; j < rows; ++j) m.splitV(static_cast<double>(j) / static_cast<double>(rows));
        return m;
    }
    return BezierMesh::identity({bounds[0] + moved[0], bounds[1] + moved[1], bounds[2] + moved[0], bounds[3] + moved[1]}, cols, rows);
}

Warp Warp::settled() const
{
    Warp out = *this;
    out.moved = {0, 0};
    if (meshStyle(style) || std::hypot(moved[0], moved[1]) < 1e-9) return out;
    out.mesh = toMesh();
    out.style = WarpStyle::Custom;
    out.bend = out.hDistort = out.vDistort = 0;
    out.vertical = false;
    return out;
}

void Warp::moveBy(double dx, double dy)
{
    if (style == WarpStyle::Cylinder && values.size() == 7) {
        setCylinder(CylinderValues::fromValues(values).moved(CylinderHandle::Surface, {dx, dy}).values(), bounds);
    } else if (meshStyle(style)) {
        if (!mesh) mesh = toMesh();
        for (P2& p : mesh->points) p[0] += dx, p[1] += dy;
    } else {
        moved = {moved[0] + dx, moved[1] + dy};
    }
}

std::optional<P2> Warp::bendHandle() const
{
    auto h = bendHandleOf(style);
    if (!h) return std::nullopt;
    auto [across, down] = *h;
    if (vertical) std::swap(across, down);
    const auto [x, y] = map(bounds[0] + across * (bounds[2] - bounds[0]), bounds[1] + down * (bounds[3] - bounds[1]));
    if (!std::isfinite(x) || !std::isfinite(y)) return std::nullopt;
    return P2{x, y};
}

double Warp::bendForHandle(P2 target) const
{
    const auto distance = [&](double b) {
        Warp w = *this;
        w.bend = b;
        const auto h = w.bendHandle();
        return h ? std::hypot((*h)[0] - target[0], (*h)[1] - target[1]) : std::numeric_limits<double>::infinity();
    };
    if (!bendHandleOf(style) || !std::isfinite(target[0]) || !std::isfinite(target[1])) return bend;
    constexpr double kStep = 0.5, kNearer = 1e-9;
    const double current = std::clamp(bend, -100.0, 100.0);
    double best = current, bestD = distance(current);
    for (int i = 0; i <= 400; ++i) {
        const double b = -100 + kStep * i;
        const double d = distance(b);
        if (d < bestD - kNearer) best = b, bestD = d;
    }
    double lo = std::max(best - kStep, -100.0), hi = std::min(best + kStep, 100.0);
    for (int i = 0; i < 60; ++i) {
        const double a = lo + (hi - lo) / 3, b = hi - (hi - lo) / 3;
        if (distance(a) <= distance(b)) hi = b;
        else lo = a;
    }
    const double refined = (lo + hi) / 2;
    return distance(refined) < bestD - kNearer ? refined : best;
}

bool sameWarp(const Warp& a, const Warp& b)
{
    const auto near = [](double x, double y) { return std::abs(x - y) <= 1e-9 * std::max({1.0, std::abs(x), std::abs(y)}); };
    if (a.mesh.has_value() != b.mesh.has_value() || a.values.size() != b.values.size()) return false;
    Warp c = a;
    if (near(a.moved[0], b.moved[0]) && near(a.moved[1], b.moved[1])) c.moved = b.moved;
    for (size_t i = 0; i < c.values.size(); ++i)
        if (near(c.values[i], b.values[i])) c.values[i] = b.values[i];
    if (c.mesh && c.mesh->points.size() == b.mesh->points.size())
        for (size_t i = 0; i < c.mesh->points.size(); ++i)
            for (size_t k = 0; k < 2; ++k)
                if (near(c.mesh->points[i][k], b.mesh->points[i][k])) c.mesh->points[i][k] = b.mesh->points[i][k];
    return c == b;
}

std::optional<Warp> splitWarp(const Warp& w, std::optional<P2> at, WarpSplit how, std::optional<size_t> picked)
{
    // Les tiers de la grille par défaut sont des repères de son seul carreau, pas des sections : un fractionnement n'ajoute que
    // sa propre ligne (PhotoCraft #27820)
    BezierMesh mesh = w.toMesh(1, 1);
    auto [s, t] = at ? mesh.paramAt(*at) : std::pair{0.5, 0.5};
    if (!at) {
        const auto mid = [](const std::vector<double>& k, double v) {
            size_t i = k.size() - 2;
            for (size_t j = 0; j + 1 < k.size(); ++j)
                if (v <= k[j + 1]) {
                    i = j;
                    break;
                }
            return (k[i] + k[i + 1]) / 2;
        };
        s = mid(mesh.us, s), t = mid(mesh.vs, t);
    }
    bool ok = false;
    switch (how) {
    case WarpSplit::Crosswise: {
        const bool a = mesh.splitU(s);
        const bool b = mesh.splitV(t);
        ok = a || b;
        break;
    }
    case WarpSplit::Horizontal: ok = mesh.splitV(t); break;
    case WarpSplit::Vertical: ok = mesh.splitU(s); break;
    case WarpSplit::Remove: ok = removeSplit(mesh, s, t, w.style == WarpStyle::Custom ? picked : std::nullopt); break;
    }
    if (!ok) return std::nullopt;
    Warp out;
    out.style = WarpStyle::Custom;
    out.bounds = w.bounds;
    out.mesh = std::move(mesh);
    out.keepCorners(w.corners);
    return out;
}

Warp resizeWarp(const Warp& w, size_t n) { return resizeWarp(w, n, n); }

Warp resizeWarp(const Warp& w, size_t columns, size_t rows)
{
    const BezierMesh mesh = w.toMesh(1, 1);
    const auto knots = [](size_t n) {
        n = std::clamp<size_t>(n, 1, 64);
        std::vector<double> k;
        for (size_t i = 0; i <= n; ++i) k.push_back(static_cast<double>(i) / static_cast<double>(n));
        return k;
    };
    Warp out;
    out.style = WarpStyle::Custom;
    out.bounds = w.bounds;
    out.mesh = BezierMesh::fit([&mesh](double s, double t) { return mesh.eval(s, t); }, knots(columns), knots(rows));
    out.keepCorners(w.corners);
    return out;
}

// ---------------------------------------------------------------- cylindre

std::array<double, 4> cylinderShape(double g)
{
    constexpr size_t n = std::size(kCylinderShape) - 1;
    const double x = std::isfinite(g) ? std::clamp(g, 0.0, 1.0) * static_cast<double>(n) : 0.0;
    const size_t i = std::min(static_cast<size_t>(std::floor(x)), n - 1);
    const double t = x - static_cast<double>(i);
    std::array<double, 4> out{};
    for (size_t k = 0; k < 4; ++k) out[k] = kCylinderShape[i][k] + (kCylinderShape[i + 1][k] - kCylinderShape[i][k]) * t;
    return out;
}

// Les rangées de contrôle vont en ligne droite du bord haut au bord bas ; chaque colonne suit l'ellipse (s, e)
std::optional<BezierMesh> cylinderMesh(const std::vector<double>& v)
{
    if (v.size() != 7 || !std::all_of(v.begin(), v.end(), [](double x) { return std::isfinite(x); }) || v[2] <= v[0]) return std::nullopt;
    const double a = (v[2] - v[0]) / 2, cx = (v[0] + v[2]) / 2;
    const auto [ul, kx, ky, my] = cylinderShape(v[6]);
    const double s[13] = {-1, -1, -1, -1, -1, -kx, 0, kx, 1, 1, 1, 1, 1};
    const double e[13] = {0, 0, 0, 0, ky, my, 1, my, ky, 0, 0, 0, 0};
    BezierMesh m;
    m.us = {0, ul, 0.5, 1 - ul, 1};
    m.vs = {0, 1};
    for (int r = 0; r < 4; ++r) {
        const double t = r / 3.0;
        for (size_t k = 0; k < 13; ++k) {
            const double top = v[3] + v[4] * a * e[k], bottom = v[1] + v[5] * a * e[k];
            m.points.push_back({cx + a * s[k], top + (bottom - top) * t});
        }
    }
    if (!m.valid()) return std::nullopt;
    return m;
}

std::optional<std::vector<double>> cylinderValuesOf(const BezierMesh& m)
{
    if (m.us.size() != 5 || m.vs.size() != 2 || m.points.size() != 52) return std::nullopt;
    const P2 tl = m.points[0], tr = m.points[12], bl = m.points[39], top = m.points[6], bottom = m.points[45];
    const double a = (tr[0] - tl[0]) / 2;
    if (!(a > 0)) return std::nullopt;
    // L'enroulement : la première colonne mesurée décroît, uL donne g par interpolation inverse
    const double ul = m.us[1];
    constexpr size_t n = std::size(kCylinderShape) - 1;
    double g = ul >= kCylinderShape[0][0] ? 0 : 1;
    for (size_t i = 0; i < n; ++i)
        if (ul <= kCylinderShape[i][0] && ul >= kCylinderShape[i + 1][0]) {
            g = (static_cast<double>(i) + (kCylinderShape[i][0] - ul) / (kCylinderShape[i][0] - kCylinderShape[i + 1][0])) / static_cast<double>(n);
            break;
        }
    std::vector<double> v{tl[0], bl[1], tr[0], tl[1], (top[1] - tl[1]) / a, (bottom[1] - bl[1]) / a, g};
    const auto back = cylinderMesh(v);
    if (!back || back->us.size() != m.us.size()) return std::nullopt;
    for (size_t k = 0; k < m.points.size(); ++k)
        if (std::abs(back->points[k][0] - m.points[k][0]) > 1e-6 * (1 + std::abs(m.points[k][0])) ||
            std::abs(back->points[k][1] - m.points[k][1]) > 1e-6 * (1 + std::abs(m.points[k][1])))
            return std::nullopt;
    return v;
}

bool Warp::setCylinder(std::vector<double> parameters, Box box)
{
    auto grid = cylinderMesh(parameters);
    if (!grid) return false;
    style = WarpStyle::Cylinder;
    bounds = box;
    mesh = std::move(grid);
    values = std::move(parameters);
    return true;
}

std::optional<Warp> Warp::cylinder(const std::vector<double>& values, Box bounds)
{
    Warp w;
    if (!w.setCylinder(values, bounds)) return std::nullopt;
    return w;
}

std::optional<Warp> Warp::cylinderFor(Box b)
{
    if (!(b[2] > b[0] && b[3] > b[1])) return std::nullopt;
    return cylinder(CylinderValues::forBox(b).values(), b);
}

CylinderValues CylinderValues::forBox(Box b)
{
    return {b[0], b[3], b[2], b[1], kCylinderDepth, kCylinderDepth, wrapOfPos(kCylinderWrapPos)};
}

CylinderValues CylinderValues::fromValues(const std::vector<double>& v)
{
    if (v.size() != 7) return {};
    return {v[0], v[1], v[2], v[3], v[4], v[5], v[6]};
}

std::vector<double> CylinderValues::values() const { return {left, bottom, right, top, topDepth, bottomDepth, wrap}; }

std::array<P2, 5> CylinderValues::handlePoints() const
{
    const double a = (right - left) / 2, cx = (left + right) / 2;
    const double topFront = top + topDepth * a, bottomFront = bottom + bottomDepth * a;
    return {P2{right, top}, P2{left, bottom}, P2{cx, topFront}, P2{cx, bottomFront}, P2{cx + posOfWrap(wrap) * a, (topFront + bottomFront) / 2}};
}

// Un coin emmène sa silhouette et son bord (le coin opposé reste) et garde la profondeur des deux arcs en pixels ;
// Inflexion déplace les deux profondeurs d'autant ; Bas, la profondeur de l'arc du bas seule ; l'enroulement suit le
// pointeur sur sa course ; la surface déplace tout le cylindre. Silhouettes et bords gardent leur ordre (à 1 pixel)
CylinderValues CylinderValues::moved(CylinderHandle handle, P2 by) const
{
    CylinderValues v = *this;
    const double a = std::max((right - left) / 2, kCylinderMinSide / 2);
    switch (handle) {
    case CylinderHandle::TopRight: v.right += by[0], v.top += by[1]; break;
    case CylinderHandle::BottomLeft: v.left += by[0], v.bottom += by[1]; break;
    case CylinderHandle::Bend: {
        const double step = by[1] / a;
        v.topDepth = depthDragged(topDepth, step);
        v.bottomDepth = depthDragged(bottomDepth, step);
        break;
    }
    // +40 px sur un cylindre de 400 px mènent la profondeur basse de 0,5 à environ 0,7 (PhotoCraft, #12513)
    case CylinderHandle::Bottom: v.bottomDepth = depthDragged(bottomDepth, by[1] / a); break;
    case CylinderHandle::Wrap: v.wrap = wrapOfPos(posOfWrap(wrap) + by[0] / a); break;
    case CylinderHandle::Surface:
        v.left += by[0], v.right += by[0], v.bottom += by[1], v.top += by[1];
        return v;
    }
    if (v.right - v.left < kCylinderMinSide) {
        if (handle == CylinderHandle::TopRight) v.right = v.left + kCylinderMinSide;
        else v.left = v.right - kCylinderMinSide;
    }
    if (v.bottom - v.top < kCylinderMinSide) {
        if (handle == CylinderHandle::TopRight) v.top = v.bottom - kCylinderMinSide;
        else v.bottom = v.top + kCylinderMinSide;
    }
    // Un coin garde la profondeur des arcs en pixels : en demi-axes, elle grandit quand le demi-axe rétrécit
    // (200 → 189,75 px mènent 0,5 à 0,527)
    if (handle == CylinderHandle::TopRight || handle == CylinderHandle::BottomLeft) {
        const double k = a / std::max((v.right - v.left) / 2, kCylinderMinSide / 2);
        v.topDepth = depthScaled(topDepth, k);
        v.bottomDepth = depthScaled(bottomDepth, k);
    }
    return v;
}

Layer warpedLayerMesh(const Layer& source, const Warp& w, Resample method, bool hard)
{
    // La Déformation de Photoshop n'a qu'un filtre lisse, sans halo au bord des formes : les choix bicubiques donnent
    // le bilinéaire (mesures de PhotoCraft, en RVB 8 et 16 bits ; ailleurs, le choix est gardé)
    const DocumentColor* c = source.pixels.color().get();
    const bool measured = !c || (c->format.mode == ColorMode::Rgb && c->format.sample != SampleType::F32);
    return forwardWarpedLayer(source, w.bounds, [&w](double x, double y) { return w.map(x, y); },
                              method == Resample::Nearest || !measured ? method : Resample::Bilinear, 4, hard && measured && method != Resample::Nearest);
}

Mask warpedMask(const Mask& mask, const Warp& w, Resample method, int width, int height)
{
    if (mask.empty() || width <= 0 || height <= 0) return {};
    const Rect b = mask.bounds();
    Layer l;
    std::vector<uint8_t> row(static_cast<size_t>(b.w)), px(static_cast<size_t>(b.w) * 4);
    for (int y = 0; y < b.h; ++y) {
        mask.readRow(b.y + y, b.x, b.w, row.data());
        for (int x = 0; x < b.w; ++x) std::fill_n(px.data() + static_cast<size_t>(x) * 4, 4, row[static_cast<size_t>(x)]);
        l.pixels.writeRect({b.x, b.y + y, b.w, 1}, px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
    }
    const Layer t = warpedLayerMesh(l, w, method);
    std::vector<uint8_t> out(static_cast<size_t>(width) * static_cast<size_t>(height));
    std::vector<uint8_t> line(static_cast<size_t>(width) * 4);
    for (int y = 0; y < height; ++y) {
        t.pixels.readRect({-t.x, y - t.y, width, 1}, line.data(), static_cast<std::ptrdiff_t>(width) * 4);
        for (int x = 0; x < width; ++x) out[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)] = line[static_cast<size_t>(x) * 4 + 3];
    }
    return Mask::fromBytes(width, height, out.data(), width);
}

void warpLayerMask(LayerMask& mask, const Warp& w, Resample method)
{
    setMaskFromLayer(mask, warpedLayerMesh(maskAsLayer(mask), w, method));
}

} // namespace img

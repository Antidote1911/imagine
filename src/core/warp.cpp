// Portage de PhotoCraft (crates/geom/src/warp.rs, crates/engine-core/src/cmd/warp_cmds.rs).
#include "warp.h"

#include "layer.h"
#include "layermask.h"
#include "mask.h"
#include "transform.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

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
    case WarpStyle::Custom: break;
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

bool isPreset(WarpStyle s) { return s != WarpStyle::None && s != WarpStyle::Custom; }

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

bool isDefaultThirds(const std::vector<double>& k)
{
    static constexpr double thirds[4] = {0, 1.0 / 3.0, 2.0 / 3.0, 1};
    if (k.size() != 4) return false;
    for (size_t i = 0; i < 4; ++i)
        if (std::abs(k[i] - thirds[i]) > 1e-9) return false;
    return true;
}

void commitDefaultSections(BezierMesh& m, WarpSplit how)
{
    if (how != WarpSplit::Vertical) m.splitU(1.0 / 3.0), m.splitU(2.0 / 3.0);
    if (how != WarpSplit::Horizontal) m.splitV(1.0 / 3.0), m.splitV(2.0 / 3.0);
}

void restoreDefaultGrid(BezierMesh& m)
{
    const bool columns = isDefaultThirds(m.us) && m.vs == std::vector<double>{0, 1};
    const bool rows = isDefaultThirds(m.vs) && m.us == std::vector<double>{0, 1};
    if (!columns && !rows) return;
    BezierMesh merged = m;
    const bool removed = columns ? (merged.removeSplitU(2) && merged.removeSplitU(1)) : (merged.removeSplitV(2) && merged.removeSplitV(1));
    if (!removed) return;
    BezierMesh again = merged;
    const bool split = columns ? (again.splitU(1.0 / 3.0) && again.splitU(2.0 / 3.0)) : (again.splitV(1.0 / 3.0) && again.splitV(2.0 / 3.0));
    if (!split || again.points.size() != m.points.size()) return;
    for (size_t i = 0; i < m.points.size(); ++i)
        if (std::abs(again.points[i][0] - m.points[i][0]) >= 1e-6 || std::abs(again.points[i][1] - m.points[i][1]) >= 1e-6) return;
    m = merged;
}

bool removeSplit(BezierMesh& m, double s, double t)
{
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

void BezierMesh::dragPoint(const std::vector<P2>& base, size_t index, P2 d)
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
    // Écarts de part et d'autre de la borne intérieure k
    const auto span = [](const std::vector<double>& knots, size_t k) -> std::optional<std::pair<double, double>> {
        if (k > 0 && k + 1 < knots.size()) return std::pair{knots[k] - knots[k - 1], knots[k + 1] - knots[k]};
        return std::nullopt;
    };
    if (i % 3 == 0 && j % 3 == 0) {
        for (int dj = -1; dj <= 1; ++dj)
            for (int di = -1; di <= 1; ++di) shift(ii + di, jj + dj, d);
    } else if (i % 3 == 0) {
        // Une poignée le long d'une ligne verticale emmène les deux points voisins de part et d'autre
        const size_t r = j % 3;
        for (int di = -1; di <= 1; ++di) shift(ii + di, jj, d);
        if (const auto sp = span(vs, j / 3 + (r == 2 ? 1 : 0))) {
            const auto [hl, hr] = *sp;
            const std::ptrdiff_t other = r == 1 ? jj - 2 : jj + 2;
            const double k = r == 1 ? hl / hr : hr / hl;
            for (int di = -1; di <= 1; ++di) shift(ii + di, other, {-d[0] * k, -d[1] * k});
        }
    } else if (j % 3 == 0) {
        const size_t r = i % 3;
        for (int dj = -1; dj <= 1; ++dj) shift(ii, jj + dj, d);
        if (const auto sp = span(us, i / 3 + (r == 2 ? 1 : 0))) {
            const auto [hl, hr] = *sp;
            const std::ptrdiff_t other = r == 1 ? ii - 2 : ii + 2;
            const double k = r == 1 ? hl / hr : hr / hl;
            for (int dj = -1; dj <= 1; ++dj) shift(other, jj + dj, {-d[0] * k, -d[1] * k});
        }
    } else {
        shift(ii, jj, d);
    }
}

Box BezierMesh::controlBounds() const
{
    Box b{std::numeric_limits<double>::max(), std::numeric_limits<double>::max(), std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest()};
    for (const P2& p : points) b = {std::min(b[0], p[0]), std::min(b[1], p[1]), std::max(b[2], p[0]), std::max(b[3], p[1])};
    return b;
}

// ---------------------------------------------------------------- déformation

std::pair<double, double> Warp::map(double x, double y) const
{
    if (style == WarpStyle::Custom) {
        if (!mesh) return {x, y};
        const double w = bounds[2] - bounds[0], h = bounds[3] - bounds[1];
        if (w <= 0 || h <= 0) return {x, y};
        const P2 p = mesh->eval((x - bounds[0]) / w, (y - bounds[1]) / h);
        return {p[0], p[1]};
    }
    if (const auto g = styleGrid(*this)) {
        const P2 p = applyGrid(g->first, g->second, x, y);
        return {p[0], p[1]};
    }
    return {x, y};
}

bool Warp::isIdentity() const
{
    if (style == WarpStyle::None) return true;
    if (style != WarpStyle::Custom) return !styleGrid(*this);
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
    if (style == WarpStyle::Custom && mesh) return *mesh;
    cols = std::clamp<size_t>(cols, 1, 64), rows = std::clamp<size_t>(rows, 1, 64);
    if (const auto g = styleGrid(*this)) {
        BezierMesh m;
        m.us = {0, 1}, m.vs = {0, 1};
        const Box& b = g->second;
        for (const auto& row : g->first)
            for (const P2& p : row) m.points.push_back({b[0] + p[0] * (b[2] - b[0]), b[1] + p[1] * (b[3] - b[1])});
        for (size_t i = 1; i < cols; ++i) m.splitU(static_cast<double>(i) / static_cast<double>(cols));
        for (size_t j = 1; j < rows; ++j) m.splitV(static_cast<double>(j) / static_cast<double>(rows));
        return m;
    }
    return BezierMesh::identity(bounds, cols, rows);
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

std::optional<Warp> splitWarp(const Warp& w, std::optional<P2> at, WarpSplit how)
{
    BezierMesh mesh = w.toMesh(1, 1);
    if (how != WarpSplit::Remove && w.style == WarpStyle::Custom && mesh.us.size() == 2 && mesh.vs.size() == 2) commitDefaultSections(mesh, how);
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
    case WarpSplit::Remove: ok = removeSplit(mesh, s, t); break;
    }
    if (!ok) return std::nullopt;
    if (how == WarpSplit::Remove) restoreDefaultGrid(mesh);
    Warp out;
    out.style = WarpStyle::Custom;
    out.bounds = w.bounds;
    out.mesh = std::move(mesh);
    return out;
}

Warp resizeWarp(const Warp& w, size_t n)
{
    n = std::clamp<size_t>(n, 1, 64);
    const BezierMesh mesh = w.toMesh(1, 1);
    std::vector<double> knots;
    for (size_t i = 0; i <= n; ++i) knots.push_back(static_cast<double>(i) / static_cast<double>(n));
    Warp out;
    out.style = WarpStyle::Custom;
    out.bounds = w.bounds;
    out.mesh = BezierMesh::fit([&mesh](double s, double t) { return mesh.eval(s, t); }, knots, knots);
    return out;
}

Layer warpedLayerMesh(const Layer& source, const Warp& w, Resample method)
{
    // La Déformation de Photoshop n'a qu'un filtre lisse, sans halo au bord des formes : les choix bicubiques donnent
    // le bilinéaire (mesures de PhotoCraft, en RVB 8 et 16 bits ; ailleurs, le choix est gardé)
    const DocumentColor* c = source.pixels.color().get();
    const bool measured = !c || (c->format.mode == ColorMode::Rgb && c->format.sample != SampleType::F32);
    return forwardWarpedLayer(source, w.bounds, [&w](double x, double y) { return w.map(x, y); },
                              method == Resample::Nearest || !measured ? method : Resample::Bilinear);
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

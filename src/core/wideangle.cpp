#include "wideangle.h"

#include "document.h"
#include "panorama.h"
#include "parallel.h"
#include "transform.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace img {

namespace {

using V3 = std::array<double, 3>;
using P2 = std::array<double, 2>;

double dot(V3 a, V3 b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V3 norm(V3 v)
{
    const double l = std::max(std::sqrt(dot(v, v)), 1e-300);
    return {v[0] / l, v[1] / l, v[2] / l};
}

constexpr double kLineWeight = 10;    // poids des rangées de ligne (au carré dans les équations normales)
constexpr double kAnchorWeight = 0.02; // faible ancrage à la source : fixe la similitude globale
constexpr size_t kMaxUpdateRows = 256; // au-delà, gradients conjugués

using Row = std::vector<std::pair<size_t, double>>;

// La grille de la déformation ; les inconnues sont les positions d'arrivée des sommets, entrelacées [x0, y0, x1, y1…]
struct Grid {
    Rect frame;
    int nx = 2, ny = 2, w1 = 3;
    double cw = 1, ch = 1;
    size_t nv = 0;
    std::vector<P2> src;

    Grid(Rect f, double cells) : frame(f)
    {
        const double fw = std::max(f.w, 1), fh = std::max(f.h, 1);
        const double cell = std::max(fw, fh) / cells;
        nx = std::clamp(static_cast<int>(std::lround(fw / cell)), 2, 96);
        ny = std::clamp(static_cast<int>(std::lround(fh / cell)), 2, 96);
        cw = fw / nx;
        ch = fh / ny;
        w1 = nx + 1;
        nv = static_cast<size_t>(w1) * (ny + 1);
        src.resize(nv);
        for (size_t k = 0; k < nv; ++k) src[k] = {f.x + static_cast<double>(k % w1) * cw, f.y + static_cast<double>(k / w1) * ch};
    }
    // Poids bilinéaires d'un point source
    std::array<std::pair<size_t, double>, 4> weights(P2 q) const
    {
        const double gx = std::clamp((q[0] - frame.x) / cw, 0.0, nx - 1e-9), gy = std::clamp((q[1] - frame.y) / ch, 0.0, ny - 1e-9);
        const int i = static_cast<int>(std::floor(std::isfinite(gx) ? gx : 0)), j = static_cast<int>(std::floor(std::isfinite(gy) ? gy : 0));
        const double tx = std::isfinite(gx) ? gx - i : 0, ty = std::isfinite(gy) ? gy - j : 0;
        const size_t a = static_cast<size_t>(j) * w1 + i;
        return {{{a, (1 - tx) * (1 - ty)}, {a + 1, tx * (1 - ty)}, {a + w1, (1 - tx) * ty}, {a + w1 + 1, tx * ty}}};
    }
};

// Les deux rangées de forme (x puis y) qui placent le sommet i0 en v1 + u (v2 − v1) + v R90 (v2 − v1), (u, v) pris
// sur les positions source
std::array<std::array<std::pair<size_t, double>, 5>, 2> shapeRows(std::array<size_t, 3> i, std::array<P2, 3> p)
{
    const P2 e{p[2][0] - p[1][0], p[2][1] - p[1][1]}, d{p[0][0] - p[1][0], p[0][1] - p[1][1]};
    const double l2 = e[0] * e[0] + e[1] * e[1];
    const double u = (d[0] * e[0] + d[1] * e[1]) / l2, v = (d[0] * -e[1] + d[1] * e[0]) / l2;
    const auto [i0, i1, i2] = i;
    return {{{{{2 * i0, 1.0}, {2 * i1, -1.0 + u}, {2 * i2, -u}, {2 * i2 + 1, v}, {2 * i1 + 1, -v}}},
             {{{2 * i0 + 1, 1.0}, {2 * i1 + 1, -1.0 + u}, {2 * i2 + 1, -u}, {2 * i2, -v}, {2 * i1, v}}}}};
}

// Les quatre triangles d'une cellule (les deux diagonales, pour un terme de forme symétrique)
constexpr std::array<std::array<int, 3>, 4> kCellTris{{{0, 1, 3}, {0, 3, 2}, {0, 1, 2}, {1, 3, 2}}};

// Matrice symétrique bande (stockage de la partie basse : ligne i, colonnes i − p … i) et sa factorisation de Cholesky
struct Band {
    size_t n = 0, p = 0;
    std::vector<double> a; // a[i * (p + 1) + (j + p − i)]
    double& at(size_t i, size_t j) { return a[i * (p + 1) + (j + p - i)]; }
    double get(size_t i, size_t j) const
    {
        if (j > i) std::swap(i, j);
        return i - j > p ? 0 : a[i * (p + 1) + (j + p - i)];
    }
    void mul(const std::vector<double>& v, std::vector<double>& out) const
    {
        out.assign(n, 0);
        for (size_t i = 0; i < n; ++i) {
            const size_t lo = i >= p ? i - p : 0;
            for (size_t j = lo; j <= i; ++j) {
                const double m = a[i * (p + 1) + (j + p - i)];
                out[i] += m * v[j];
                if (j != i) out[j] += m * v[i];
            }
        }
    }
    bool factor() // en place : L
    {
        const size_t w = p + 1;
        for (size_t i = 0; i < n; ++i) {
            const size_t lo = i >= p ? i - p : 0;
            for (size_t j = lo; j <= i; ++j) {
                const size_t jlo = std::max(j >= p ? j - p : 0, lo);
                double s = a[i * w + (j + p - i)];
                for (size_t k = jlo; k < j; ++k) s -= a[i * w + (k + p - i)] * a[j * w + (k + p - j)];
                if (i == j) {
                    if (s <= 0 || !std::isfinite(s)) return false;
                    a[i * w + p] = std::sqrt(s);
                } else {
                    a[i * w + (j + p - i)] = s / a[j * w + p];
                }
            }
        }
        return true;
    }
    void solve(const std::vector<double>& b, std::vector<double>& x) const // après factor()
    {
        const size_t w = p + 1;
        x = b;
        for (size_t i = 0; i < n; ++i) {
            double s = x[i];
            for (size_t k = i >= p ? i - p : 0; k < i; ++k) s -= a[i * w + (k + p - i)] * x[k];
            x[i] = s / a[i * w + p];
        }
        for (size_t i = n; i-- > 0;) {
            double s = x[i];
            for (size_t k = i + 1; k <= std::min(n - 1, i + p); ++k) s -= a[k * w + (i + p - k)] * x[k];
            x[i] = s / a[i * w + p];
        }
    }
};

// La partie des équations normales qui ne dépend pas des contraintes : K = Σ rᵀr + ancrage² · I, factorisée une fois
struct StaticSystem {
    Band k, chol;
    bool factored = false;
    std::vector<double> rhs, base; // base = K⁻¹ · rhs

    explicit StaticSystem(const Grid& g)
    {
        const size_t n = 2 * g.nv;
        k.n = n;
        k.p = 2 * static_cast<size_t>(g.w1 + 1) + 1;
        k.a.assign(n * (k.p + 1), 0);
        for (int j = 0; j < g.ny; ++j)
            for (int i = 0; i < g.nx; ++i) {
                const size_t a = static_cast<size_t>(j) * g.w1 + i;
                const std::array<size_t, 4> corner{a, a + 1, a + g.w1, a + g.w1 + 1};
                for (const auto& t : kCellTris)
                    for (int rot = 0; rot < 3; ++rot) {
                        const std::array<size_t, 3> ids{corner[t[rot]], corner[t[(rot + 1) % 3]], corner[t[(rot + 2) % 3]]};
                        for (const auto& row : shapeRows(ids, {g.src[ids[0]], g.src[ids[1]], g.src[ids[2]]}))
                            for (const auto& [si, ca] : row)
                                for (const auto& [sj, cb] : row)
                                    if (sj <= si) k.at(si, sj) += ca * cb;
                    }
            }
        for (size_t d = 0; d < n; ++d) k.at(d, d) += kAnchorWeight * kAnchorWeight;
        rhs.resize(n);
        for (size_t v = 0; v < g.nv; ++v)
            for (int c = 0; c < 2; ++c) rhs[2 * v + c] = kAnchorWeight * kAnchorWeight * g.src[v][c];
        chol = k;
        factored = n * (k.p + 1) <= 40'000'000 && chol.factor();
        if (factored) chol.solve(rhs, base);
    }

    static double dotRow(const Row& row, const std::vector<double>& v)
    {
        double s = 0;
        for (const auto& [i, c] : row) s += c * (i < v.size() ? v[i] : 0);
        return s;
    }

    // (K + LᵀL) x = rhs : mise à jour de faible rang exacte x = K⁻¹b − K⁻¹Lᵀ (I + L K⁻¹ Lᵀ)⁻¹ L K⁻¹b, sinon gradients
    // conjugués partis de x. Un calcul qui donne des valeurs non finies laisse x tel quel
    void solve(const std::vector<Row>& lines, std::vector<double>& x) const
    {
        const size_t n = rhs.size();
        std::vector<double> solved;
        if (factored && lines.size() <= kMaxUpdateRows) {
            const size_t m = lines.size();
            if (m == 0) solved = base;
            else {
                std::vector<std::vector<double>> cols(m);
                parallelFor(m, [&](size_t j) {
                    std::vector<double> dense(n, 0);
                    for (const auto& [i, c] : lines[j])
                        if (i < n) dense[i] += c;
                    chol.solve(dense, cols[j]);
                });
                std::vector<double> s(m * m), t(m);
                for (size_t a = 0; a < m; ++a) {
                    for (size_t b = 0; b < m; ++b) s[a * m + b] = dotRow(lines[a], cols[b]) + (a == b ? 1 : 0);
                    t[a] = dotRow(lines[a], base);
                }
                const std::vector<double> z = pano::solveDense(m, std::move(s), std::move(t));
                if (z.size() == m) {
                    solved = base;
                    for (size_t j = 0; j < m; ++j)
                        for (size_t i = 0; i < n; ++i) solved[i] -= z[j] * cols[j][i];
                }
            }
        }
        if (solved.empty()) {
            solved = x;
            solveCg(lines, solved);
        }
        if (solved.size() == n && std::ranges::all_of(solved, [](double v) { return std::isfinite(v); })) x = std::move(solved);
    }

    void solveCg(const std::vector<Row>& lines, std::vector<double>& x) const
    {
        const size_t n = rhs.size();
        const auto op = [&](const std::vector<double>& v, std::vector<double>& out) {
            k.mul(v, out);
            for (const Row& row : lines) {
                const double t = dotRow(row, v);
                for (const auto& [i, c] : row)
                    if (i < n) out[i] += c * t;
            }
        };
        const auto precond = [&](const std::vector<double>& r, std::vector<double>& z) {
            if (factored) chol.solve(r, z);
            else {
                z.resize(n);
                for (size_t i = 0; i < n; ++i) z[i] = r[i] / k.get(i, i);
            }
        };
        const int maxIter = factored ? 500 : 4000;
        const auto dotv = [](const std::vector<double>& u, const std::vector<double>& v) {
            double s = 0;
            for (size_t i = 0; i < u.size(); ++i) s += u[i] * v[i];
            return s;
        };
        std::vector<double> r, z, ap;
        op(x, r);
        for (size_t i = 0; i < n; ++i) r[i] = rhs[i] - r[i];
        const double stop = 1e-8 * std::max(std::sqrt(dotv(rhs, rhs)), 1e-30);
        precond(r, z);
        std::vector<double> p = z;
        double rz = dotv(r, z);
        for (int it = 0; it < maxIter; ++it) {
            if (std::sqrt(dotv(r, r)) <= stop || rz <= 1e-300 || !std::isfinite(rz)) return;
            op(p, ap);
            const double pap = dotv(p, ap);
            if (pap <= 1e-300 || !std::isfinite(pap)) return;
            const double alpha = rz / pap;
            for (size_t i = 0; i < n; ++i) {
                x[i] += alpha * p[i];
                r[i] -= alpha * ap[i];
            }
            precond(r, z);
            const double rz2 = dotv(r, z), beta = rz2 / rz;
            rz = rz2;
            for (size_t i = 0; i < n; ++i) p[i] = z[i] + beta * p[i];
        }
    }
};

// Les rangées de ligne (déjà multipliées par le poids) : chaque point d'une courbe lié au premier selon la normale
std::vector<Row> lineRows(const Grid& g, const std::vector<std::vector<P2>>& curves, const std::vector<size_t>& active, const std::vector<P2>& normals,
                          const WideAngle& p)
{
    std::vector<Row> rows;
    for (size_t ci = 0; ci < active.size(); ++ci) {
        const size_t k = active[ci];
        const auto& c = curves[k];
        P2 n = normals[ci];
        if (p.constraints[k].orientation == WideOrientation::Horizontal) n = {0, 1};
        else if (p.constraints[k].orientation == WideOrientation::Vertical) n = {1, 0};
        const auto w0 = g.weights(c.front());
        for (size_t s = 1; s < c.size(); ++s) {
            Row row;
            row.reserve(16);
            for (const auto& [i, w] : g.weights(c[s])) {
                row.emplace_back(2 * i, kLineWeight * n[0] * w);
                row.emplace_back(2 * i + 1, kLineWeight * n[1] * w);
            }
            for (const auto& [i, w] : w0) {
                row.emplace_back(2 * i, -kLineWeight * n[0] * w);
                row.emplace_back(2 * i + 1, -kLineWeight * n[1] * w);
            }
            rows.push_back(std::move(row));
        }
    }
    return rows;
}

} // namespace

WideConstraint wideConstraintFromDrag(std::array<double, 2> a, std::array<double, 2> b, bool shift)
{
    WideConstraint c{a, b, WideOrientation::Free};
    if (shift) c.orientation = std::abs(b[0] - a[0]) >= std::abs(b[1] - a[1]) ? WideOrientation::Horizontal : WideOrientation::Vertical;
    return c;
}

WideCamera::WideCamera(const WideAngle& p, Rect frame)
{
    const double w = std::max(frame.w, 1), h = std::max(frame.h, 1);
    double f35 = p.focalLength * std::max(p.cropFactor, 0.1);
    model = p.model;
    if (model == WideModel::Auto) model = std::abs(w / h - 2) < 0.01 ? WideModel::FullSpherical : f35 > 0 && f35 < 17 ? WideModel::Fisheye : WideModel::Perspective;
    if (f35 <= 0) f35 = model == WideModel::Fisheye ? 12 : 24;
    f = f35 / 36 * std::max(w, h);
    c = {frame.x + frame.w / 2.0, frame.y + frame.h / 2.0};
    size = {w, h};
}

std::array<double, 3> WideCamera::ray(double x, double y) const
{
    const double dx = x - c[0], dy = y - c[1];
    switch (model) {
    case WideModel::FullSpherical: {
        const double lon = dx / size[0] * 2 * std::numbers::pi, lat = dy / size[1] * std::numbers::pi;
        return norm({std::sin(lon) * std::cos(lat), std::sin(lat), std::cos(lon) * std::cos(lat)});
    }
    case WideModel::Fisheye: {
        const double r = std::hypot(dx, dy), th = r / f;
        if (r < 1e-12) return {0, 0, 1};
        return norm({std::sin(th) * dx / r, std::sin(th) * dy / r, std::cos(th)});
    }
    default: return norm({dx, dy, f});
    }
}

std::optional<std::array<double, 2>> WideCamera::pixel(std::array<double, 3> d) const
{
    switch (model) {
    case WideModel::FullSpherical: {
        const double lon = std::atan2(d[0], d[2]), lat = std::asin(std::clamp(d[1], -1.0, 1.0));
        return P2{c[0] + lon / (2 * std::numbers::pi) * size[0], c[1] + lat / std::numbers::pi * size[1]};
    }
    case WideModel::Fisheye: {
        const double th = std::acos(std::clamp(d[2], -1.0, 1.0)), s = std::hypot(d[0], d[1]);
        if (s < 1e-12) return c;
        return P2{c[0] + f * th * d[0] / s, c[1] + f * th * d[1] / s};
    }
    default:
        if (d[2] <= 1e-6) return std::nullopt;
        return P2{c[0] + f * d[0] / d[2], c[1] + f * d[1] / d[2]};
    }
}

std::vector<std::array<double, 2>> WideCamera::arc(std::array<double, 2> a, std::array<double, 2> b, int n) const
{
    const V3 da = ray(a[0], a[1]), db = ray(b[0], b[1]);
    const double omega = std::acos(std::clamp(dot(da, db), -1.0, 1.0));
    std::vector<P2> out;
    for (int k = 0; k <= n; ++k) {
        const double t = static_cast<double>(k) / n;
        V3 d = da;
        if (omega >= 1e-9) {
            const double sa = std::sin((1 - t) * omega) / std::sin(omega), sb = std::sin(t * omega) / std::sin(omega);
            d = norm({sa * da[0] + sb * db[0], sa * da[1] + sb * db[1], sa * da[2] + sb * db[2]});
        }
        if (const auto q = pixel(d)) out.push_back(*q);
    }
    return out;
}

std::vector<std::array<int, 3>> WideMesh::triangles() const
{
    const int w1 = nx + 1;
    std::vector<std::array<int, 3>> t;
    t.reserve(static_cast<size_t>(nx) * ny * 2);
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            const int a = j * w1 + i;
            t.push_back({a, a + 1, a + w1 + 1});
            t.push_back({a, a + w1 + 1, a + w1});
        }
    return t;
}

std::array<double, 2> WideMesh::map(Rect frame, std::array<double, 2> p) const
{
    const double cw = static_cast<double>(frame.w) / nx, ch = static_cast<double>(frame.h) / ny;
    // Une valeur non finie compte pour 0 (comme la conversion saturante de PhotoCraft)
    const auto grid = [](double v, int n) { return std::isfinite(v) ? std::clamp(v, 0.0, n - 1e-9) : 0.0; };
    const double gx = grid((p[0] - frame.x) / cw, nx), gy = grid((p[1] - frame.y) / ch, ny);
    const int i = static_cast<int>(std::floor(gx)), j = static_cast<int>(std::floor(gy));
    const double tx = gx - i, ty = gy - j;
    const int w1 = nx + 1;
    const auto v = [&](int ii, int jj) { return verts[static_cast<size_t>(jj) * w1 + ii]; };
    const auto a = v(i, j), b = v(i + 1, j), c = v(i, j + 1), d = v(i + 1, j + 1);
    return {(a[2] * (1 - tx) + b[2] * tx) * (1 - ty) + (c[2] * (1 - tx) + d[2] * tx) * ty,
            (a[3] * (1 - tx) + b[3] * tx) * (1 - ty) + (c[3] * (1 - tx) + d[3] * tx) * ty};
}

WideAngle wideAngleWithCamera(WideAngle p, double focal, double focal35)
{
    p.scale = std::clamp(std::isfinite(p.scale) ? p.scale : 100, 50.0, 150.0);
    p.cropFactor = std::clamp(std::isfinite(p.cropFactor) ? p.cropFactor : 1, 0.1, 10.0);
    if (!(p.focalLength > 0)) {
        if (focal > 0) {
            p.focalLength = focal;
            if (focal35 > 0) p.cropFactor = std::clamp(focal35 / focal, 0.1, 10.0);
        } else if (focal35 > 0) {
            p.focalLength = focal35;
            p.cropFactor = 1;
        }
    }
    return p;
}

WideMesh solveWideAngle(const WideAngle& p, Rect frame, double cells)
{
    const WideCamera cam(p, frame);
    const Grid g(frame, cells);
    WideMesh mesh;
    mesh.nx = g.nx;
    mesh.ny = g.ny;
    for (const WideConstraint& c : p.constraints) mesh.curves.push_back(cam.arc(c.a, c.b, 24));
    std::vector<double> x(2 * g.nv);
    for (size_t k = 0; k < g.nv; ++k) x[2 * k] = g.src[k][0], x[2 * k + 1] = g.src[k][1];
    std::vector<size_t> active;
    for (size_t k = 0; k < mesh.curves.size(); ++k) {
        const auto& cv = mesh.curves[k];
        if (cv.size() >= 3 && std::ranges::all_of(cv, [](const P2& q) { return std::isfinite(q[0]) && std::isfinite(q[1]); })) active.push_back(k);
    }
    if (!active.empty()) {
        const StaticSystem system(g);
        std::vector<P2> normals(active.size(), P2{0, 1});
        for (int round = 0; round < 4; ++round) {
            system.solve(lineRows(g, mesh.curves, active, normals, p), x);
            // Les normales libres réestimées d'après les extrémités actuelles
            const auto pos = [&](P2 q) {
                P2 r{0, 0};
                for (const auto& [i, w] : g.weights(q)) r[0] += w * x[2 * i], r[1] += w * x[2 * i + 1];
                return r;
            };
            bool changed = false;
            for (size_t ci = 0; ci < active.size(); ++ci) {
                const auto& c = mesh.curves[active[ci]];
                const P2 a = pos(c.front()), b = pos(c.back());
                const P2 d{b[0] - a[0], b[1] - a[1]};
                const double l = std::max(std::hypot(d[0], d[1]), 1e-9);
                const P2 nn{-d[1] / l, d[0] / l};
                if (std::abs(nn[0] - normals[ci][0]) + std::abs(nn[1] - normals[ci][1]) > 1e-3) changed = true;
                normals[ci] = nn;
            }
            if (round == 0 && std::ranges::all_of(active, [&](size_t k) { return p.constraints[k].orientation != WideOrientation::Free; })) break;
            if (round > 0 && !changed) break;
        }
    }
    // Mise à l'échelle autour du centre
    const double s = std::clamp(p.scale / 100, 0.1, 10.0);
    mesh.verts.resize(g.nv);
    for (size_t k = 0; k < g.nv; ++k)
        mesh.verts[k] = {g.src[k][0], g.src[k][1], cam.c[0] + (x[2 * k] - cam.c[0]) * s, cam.c[1] + (x[2 * k + 1] - cam.c[1]) * s};
    // Écart à la droite : distance des points des courbes à la corde de leurs extrémités déformées
    double worst = 0;
    for (const auto& cv : mesh.curves) {
        if (cv.size() < 3) continue;
        std::vector<P2> pts;
        for (const P2& q : cv) pts.push_back(mesh.map(frame, q));
        const P2 a = pts.front(), b = pts.back(), d{b[0] - a[0], b[1] - a[1]};
        const double l = std::max(std::hypot(d[0], d[1]), 1e-9);
        for (const P2& q : pts) worst = std::max(worst, std::abs((q[0] - a[0]) * d[1] - (q[1] - a[1]) * d[0]) / l);
    }
    mesh.residual = std::isfinite(worst) ? worst : 0;
    return mesh;
}

void wideAngleStraight(std::vector<float>& px, int w, int h, const WideAngle& p, bool unbounded)
{
    if (w <= 0 || h <= 0) return;
    wideAngleStraight(px, w, h, solveWideAngle(p, Rect{0, 0, w, h}), unbounded);
}

void wideAngleStraight(std::vector<float>& px, int w, int h, const WideMesh& mesh, bool unbounded)
{
    const size_t n = static_cast<size_t>(w) * h;
    if (px.size() < n * 4 || mesh.verts.empty()) return;
    // Source prémultipliée
    std::vector<float> in(n * 4);
    for (size_t i = 0; i < n; ++i) {
        const float a = px[i * 4 + 3];
        for (size_t c = 0; c < 3; ++c) in[i * 4 + c] = px[i * 4 + c] * a;
        in[i * 4 + 3] = a;
    }
    // Bicubique (a = −0,5), bords prolongés ; hors de l'image : transparent
    const auto cubic = [](double t) {
        t = std::abs(t);
        if (t < 1) return 1.5 * t * t * t - 2.5 * t * t + 1;
        if (t < 2) return -0.5 * t * t * t + 2.5 * t * t - 4 * t + 2;
        return 0.0;
    };
    const auto sample = [&](double sx, double sy, float* out) {
        out[0] = out[1] = out[2] = out[3] = 0;
        if (!(sx >= 0 && sy >= 0 && sx <= w && sy <= h)) return;
        const double fx = sx - 0.5, fy = sy - 0.5;
        const int ix = static_cast<int>(std::floor(fx)), iy = static_cast<int>(std::floor(fy));
        double acc[4] = {0, 0, 0, 0};
        for (int j = -1; j <= 2; ++j) {
            const double wy = cubic(fy - (iy + j));
            const int yy = std::clamp(iy + j, 0, h - 1);
            for (int i = -1; i <= 2; ++i) {
                const double wgt = wy * cubic(fx - (ix + i));
                const float* q = &in[(static_cast<size_t>(yy) * w + std::clamp(ix + i, 0, w - 1)) * 4];
                for (int c = 0; c < 4; ++c) acc[c] += wgt * q[c];
            }
        }
        const float a = static_cast<float>(std::clamp(acc[3], 0.0, 1.0));
        out[3] = a;
        for (int c = 0; c < 3; ++c) {
            const float v = a > 1e-6f ? static_cast<float>(acc[c]) / a : 0;
            out[c] = unbounded ? v : std::clamp(v, 0.0f, 1.0f);
        }
    };
    // Les triangles rangés par ligne d'arrivée
    const auto tris = mesh.triangles();
    std::vector<std::vector<int>> byRow(static_cast<size_t>(h));
    for (size_t t = 0; t < tris.size(); ++t) {
        double y0 = 1e300, y1 = -1e300;
        for (int k : tris[t]) y0 = std::min(y0, mesh.verts[k][3]), y1 = std::max(y1, mesh.verts[k][3]);
        if (!(std::isfinite(y0) && std::isfinite(y1))) continue;
        const int r0 = std::max(0, static_cast<int>(std::floor(y0 - 0.5))), r1 = std::min(h - 1, static_cast<int>(std::ceil(y1)));
        for (int r = r0; r <= r1; ++r) byRow[r].push_back(static_cast<int>(t));
    }
    std::vector<float> out(n * 4, 0);
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        const double py = y + 0.5;
        for (int t : byRow[y]) {
            const auto& v0 = mesh.verts[tris[t][0]];
            const auto& v1 = mesh.verts[tris[t][1]];
            const auto& v2 = mesh.verts[tris[t][2]];
            const double det = (v1[2] - v0[2]) * (v2[3] - v0[3]) - (v2[2] - v0[2]) * (v1[3] - v0[3]);
            if (std::abs(det) < 1e-12) continue;
            const double xmin = std::min({v0[2], v1[2], v2[2]}), xmax = std::max({v0[2], v1[2], v2[2]});
            const int x0 = std::max(0, static_cast<int>(std::floor(xmin - 0.5))), x1 = std::min(w - 1, static_cast<int>(std::ceil(xmax)));
            for (int x = x0; x <= x1; ++x) {
                const double pxx = x + 0.5;
                const double l1 = ((pxx - v0[2]) * (v2[3] - v0[3]) - (v2[2] - v0[2]) * (py - v0[3])) / det;
                const double l2 = ((v1[2] - v0[2]) * (py - v0[3]) - (pxx - v0[2]) * (v1[3] - v0[3])) / det;
                const double l0 = 1 - l1 - l2;
                constexpr double kEps = -1e-9;
                if (l0 < kEps || l1 < kEps || l2 < kEps) continue;
                const double sx = l0 * v0[0] + l1 * v1[0] + l2 * v2[0], sy = l0 * v0[1] + l1 * v1[1] + l2 * v2[1];
                sample(sx, sy, &out[(y * w + x) * 4]);
            }
        }
    });
    px = std::move(out);
}

Layer wideAngleLayer(const Layer& source, Rect frame, const WideAngle& p, Resample method)
{
    const WideMesh mesh = solveWideAngle(p, frame);
    return meshWarpedLayer(source, mesh.verts, mesh.triangles(), method);
}

} // namespace img

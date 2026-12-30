#include "cameralook.h"
#include "color.h"
#include "parallel.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace img
{
namespace
{
using Knots = std::vector<std::pair<double, double>>;
constexpr Matrix3 kIdentity{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
constexpr Matrix3 kSrgbToProPhoto{{{0.529317, 0.330092, 0.140588}, {0.098368, 0.873465, 0.028169}, {0.016879, 0.117663, 0.865457}}};
constexpr Matrix3 kProPhotoToXyz{{{0.7976749, 0.1351917, 0.0313534}, {0.2880402, 0.7118741, 0.0000857}, {0, 0, 0.8252100}}};

Rgb3 times(const Matrix3& m, const Rgb3& v)
{
    Rgb3 out{};
    for (size_t i = 0; i < 3; ++i) out[i] = m[i][0] * v[0] + m[i][1] * v[1] + m[i][2] * v[2];
    return out;
}
double luminance(const Rgb3& v) { return times(kProPhotoToXyz, v)[1]; }
double determinant(const Matrix3& m)
{
    return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
           m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
}
// a · x = b, par les déterminants ; rien si a est singulière
std::optional<Rgb3> solve(const Matrix3& a, const Rgb3& b)
{
    const double d = determinant(a);
    if (!std::isfinite(d) || std::abs(d) < 1e-30) return std::nullopt;
    Rgb3 x{};
    for (size_t k = 0; k < 3; ++k) {
        Matrix3 m = a;
        for (size_t i = 0; i < 3; ++i) m[i][k] = b[i];
        x[k] = determinant(m) / d;
        if (!std::isfinite(x[k])) return std::nullopt;
    }
    return x;
}

double curve(const Knots& k, double x)
{
    const double t = std::isnan(x) ? 0 : std::sqrt(std::clamp(x, 0., 1.));
    const auto at = std::clamp<ptrdiff_t>(std::ranges::partition_point(k, [&](const auto& p) { return p.first < t; }) - k.begin(), 1, ptrdiff_t(k.size()) - 1);
    const auto &a = k[size_t(at - 1)], &b = k[size_t(at)];
    const double d = b.first - a.first, s = d <= 0 ? a.second : a.second + (b.second - a.second) * std::clamp((t - a.first) / d, 0., 1.);
    return s * s;
}
// L'entrée qui donne y, et la pente de la courbe à cet endroit
std::pair<double, double> uncurve(const Knots& k, double y)
{
    const double t = std::sqrt(std::clamp(y, 0., 1.));
    const auto at = std::clamp<ptrdiff_t>(std::ranges::partition_point(k, [&](const auto& p) { return p.second < t; }) - k.begin(), 1, ptrdiff_t(k.size()) - 1);
    const auto &a = k[size_t(at - 1)], &b = k[size_t(at)];
    const double dx = b.first - a.first, dy = b.second - a.second;
    if (dy <= 0 || dx <= 0) return {a.first * a.first, 0};
    const double sx = a.first + dx * std::clamp((t - a.second) / dy, 0., 1.), slope = dy / dx;
    return {sx * sx, sx > 1e-9 ? slope * t / sx : slope * slope};
}

struct Cell {
    Rgb3 photo{}, shown{};
    bool clipped = true;
    double lum = 0, shownClipped = 0, edge = 0; // edge : le poids, moindre sur un contour
};
struct Sample {
    Rgb3 photo, shown;
    double lum, weight;
    double perceptual() const { return 116. / 3 * std::pow(std::max(lum, 0.) + .008, -2. / 3); } // vers des unités de L*
};

double correlation(const std::vector<std::pair<double, double>>& p)
{
    double ma = 0, mb = 0, ab = 0, aa = 0, bb = 0;
    for (const auto& [a, b] : p) ma += a / double(p.size()), mb += b / double(p.size());
    for (const auto& [a, b] : p) ab += (a - ma) * (b - mb), aa += (a - ma) * (a - ma), bb += (b - mb) * (b - mb);
    return ab / std::sqrt(aa * bb);
}

struct Grid {
    int w = 0, h = 0;
    std::vector<Cell> cells;
    static bool heldOut(int x, int y) { return (x + 2 * y) % 3 == 0; }
    std::pair<Rgb3, bool> scaled(int x, int y, double scale) const
    {
        const auto place = [scale](int i, int n) { return std::clamp((i + .5 - n / 2.) * scale + n / 2. - .5, 0., n - 1.); };
        const double sx = place(x, w), sy = place(y, h);
        const int x0 = int(sx), y0 = int(sy);
        const double fx = sx - x0, fy = sy - y0;
        std::pair<Rgb3, bool> out{{}, false};
        for (int k = 0; k < 4; ++k) {
            const double weight = (k & 1 ? fx : 1 - fx) * (k & 2 ? fy : 1 - fy);
            if (weight <= 0) continue;
            const Cell& c = cells[size_t(std::min(y0 + (k >> 1), h - 1)) * size_t(w) + size_t(std::min(x0 + (k & 1), w - 1))];
            out.second |= c.clipped;
            for (size_t i = 0; i < 3; ++i) out.first[i] += weight * c.photo[i];
        }
        return out;
    }
    double match(double scale) const
    {
        std::vector<std::pair<double, double>> pairs;
        const int step = std::max(1, w / 64);
        for (int y = 0; y < h; y += step)
            for (int x = 0; x < w; x += step) {
                if (heldOut(x, y)) continue;
                const Cell& c = cells[size_t(y) * size_t(w) + size_t(x)];
                const auto [photo, clipped] = scaled(x, y, scale);
                if (clipped || c.shownClipped >= .01 || c.lum <= .002 || c.edge <= .05 || std::ranges::any_of(photo, [](double v) { return !(v > 1e-4); })) continue;
                pairs.emplace_back(std::sqrt(std::max(luminance(photo), 0.)), std::sqrt(c.lum));
            }
        return pairs.size() < 100 ? std::numeric_limits<double>::quiet_NaN() : correlation(pairs);
    }
    // Le JPEG peut montrer un cadre un peu plus serré (correction de l'objectif) : seule la grille s'y aligne, de 10 % au plus
    void align()
    {
        const double original = match(1);
        if (!std::isfinite(original)) return;
        double best = original, scale = 1;
        const auto attempt = [&](double s) {
            if (const double r = match(s); r > best) best = r, scale = s;
        };
        for (int i = 0; i < 5; ++i) attempt(.9 + .02 * i);
        if (scale < 1)
            for (int i = -7; i <= 7; ++i) attempt(std::clamp(scale + .0025 * i, .9, 1.));
        if (best < .9 || best < original + .05 || scale >= 1) return;
        std::vector<std::pair<Rgb3, bool>> moved(cells.size());
        for (size_t i = 0; i < cells.size(); ++i) moved[i] = scaled(int(i) % w, int(i) / w, scale);
        for (size_t i = 0; i < cells.size(); ++i) std::tie(cells[i].photo, cells[i].clipped) = moved[i];
    }
};

Rgb3 lab(const Rgb3& rgb)
{
    static const Rgb3 white = times(kProPhotoToXyz, {1, 1, 1});
    Rgb3 f = times(kProPhotoToXyz, rgb);
    for (size_t i = 0; i < 3; ++i) {
        const double t = f[i] / white[i];
        f[i] = t > 216. / 24389 ? std::cbrt(t) : (24389. / 27 * t + 16) / 116;
    }
    return {116 * f[1] - 16, 500 * (f[0] - f[1]), 200 * (f[1] - f[2])};
}
double meanError(const std::vector<Sample>& samples, const CameraLook* look)
{
    if (samples.empty()) return std::numeric_limits<double>::infinity();
    double sum = 0;
    for (const Sample& s : samples) {
        Rgb3 c = s.photo;
        if (look) c = look->apply(c);
        else for (double& v : c) v = std::clamp(v, 0., 1.);
        const Rgb3 a = lab(c), b = lab(s.shown);
        sum += std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
    }
    return sum / double(samples.size());
}

// La courbe : la moyenne de 32 tranches de tons, en racine carrée, rendue croissante
std::optional<Knots> fitCurve(const std::vector<Sample>& samples, const std::vector<double>& robust, const Matrix3& m)
{
    constexpr int kBins = 32;
    struct Bin { double w = 0, x = 0, y = 0; };
    std::array<Bin, kBins> bins;
    double total = 0;
    for (size_t i = 0; i < samples.size(); ++i) {
        const Rgb3 x = times(m, samples[i].photo);
        const double w = samples[i].weight * robust[i];
        if (w <= 0) continue;
        for (size_t c = 0; c < 3; ++c) {
            if (!(x[c] > 1e-5 && x[c] < 1)) continue;
            const double sx = std::sqrt(x[c]);
            Bin& b = bins[size_t(std::min(int(sx * kBins), kBins - 1))];
            b.w += w, b.x += w * sx, b.y += w * std::sqrt(std::clamp(samples[i].shown[c], 0., 1.));
            total += w;
        }
    }
    if (!(total > 0)) return std::nullopt;
    std::vector<Bin> points;
    for (const Bin& b : bins)
        if (b.w > total * 2e-4) points.push_back({b.w, b.x / b.w, b.y / b.w});
    if (points.size() < 4) return std::nullopt;
    struct Block { double w, y; size_t n; };
    std::vector<Block> blocks;
    for (const Bin& p : points) {
        blocks.push_back({p.w, p.y, 1});
        while (blocks.size() >= 2 && blocks[blocks.size() - 2].y > blocks.back().y) {
            const Block b = blocks.back();
            blocks.pop_back();
            Block& a = blocks.back();
            a = {a.w + b.w, (a.w * a.y + b.w * b.y) / (a.w + b.w), a.n + b.n};
        }
    }
    Knots out{{0, 0}};
    size_t i = 0;
    for (const Block& b : blocks)
        for (size_t n = 0; n < b.n; ++n, ++i)
            if (const double x = points[i].x; x * x > out.back().first * out.back().first + 1e-6 && x * x < 1 - 1e-6) out.emplace_back(x, std::max(std::clamp(b.y, 0., 1.), out.back().second));
    out.emplace_back(1, 1);
    return out;
}

// La matrice, par moindres carrés pesés sur la courbe inverse, retenue vers l'identité ; le blanc garde sa luminance
Matrix3 fitMatrix(const std::vector<Sample>& samples, const std::vector<double>& robust, const Knots& tone, double ridge)
{
    Matrix3 out = kIdentity;
    for (size_t row = 0; row < 3; ++row) {
        Matrix3 a{};
        Rgb3 b{};
        double level = 0;
        for (size_t i = 0; i < samples.size(); ++i) {
            const Sample& s = samples[i];
            if (!(s.shown[row] > 0 && s.shown[row] < .995)) continue;
            const auto [target, slope] = uncurve(tone, s.shown[row]);
            const double q = slope * s.perceptual(), w = s.weight * robust[i] * q * q;
            if (!(std::isfinite(w) && w > 0)) continue;
            const double mean = (s.photo[0] + s.photo[1] + s.photo[2]) / 3;
            level += w * mean * mean;
            for (size_t j = 0; j < 3; ++j) {
                for (size_t k = 0; k < 3; ++k) a[j][k] += w * s.photo[j] * s.photo[k];
                b[j] += w * s.photo[j] * target;
            }
        }
        const double pull = ridge * ridge * level + 1e-12;
        for (size_t j = 0; j < 3; ++j) a[j][j] += pull, b[j] += pull * kIdentity[row][j];
        if (const auto x = solve(a, b)) out[row] = *x;
    }
    const double white = luminance(times(out, {1, 1, 1}));
    if (!(std::isfinite(white) && white > 1e-6)) return kIdentity;
    for (Rgb3& r : out)
        for (double& v : r) v /= white;
    return out;
}

// Les cellules qui suivent mal le modèle pèsent moins, puis plus rien
void reweigh(const std::vector<Sample>& samples, std::vector<double>& robust, const CameraLook& look)
{
    std::vector<double> off(samples.size());
    for (size_t i = 0; i < samples.size(); ++i) {
        const Rgb3 o = look.apply(samples[i].photo);
        off[i] = std::hypot(o[0] - samples[i].shown[0], o[1] - samples[i].shown[1], o[2] - samples[i].shown[2]) * samples[i].perceptual();
    }
    std::vector<double> sorted = off;
    std::ranges::nth_element(sorted, sorted.begin() + ptrdiff_t(sorted.size() / 2));
    const double limit = 4.685 * std::max(1.4826 * sorted[sorted.size() / 2], .5);
    for (size_t i = 0; i < off.size(); ++i) {
        const double u = off[i] / limit;
        robust[i] = u < 1 ? (1 - u * u) * (1 - u * u) : 0;
    }
}

bool plausible(const Matrix3& m)
{
    for (size_t i = 0; i < 3; ++i) {
        double sum = 0;
        for (size_t j = 0; j < 3; ++j) {
            sum += m[i][j];
            if (i == j ? !(m[i][j] >= .2 && m[i][j] <= 3) : !(std::abs(m[i][j]) <= 2)) return false;
        }
        if (!(sum >= .6 && sum <= 1.6)) return false;
    }
    return determinant(m) > .05;
}

std::optional<Grid> grid(int w, int h, const std::function<Rgb3(int, int)>& photo, const CameraReference& r)
{
    if (w < 1 || h < 1 || r.w < 32 || r.h < 32 || r.rgb.size() != size_t(r.w) * size_t(r.h) * 3) return std::nullopt;
    if (std::abs(std::log(double(r.w) / r.h / (double(w) / h))) > .03) return std::nullopt; // un autre cadre
    const int edge = std::min({256, std::max(w, h) / 4, std::max(r.w, r.h) / 2});
    Grid g;
    g.w = int((int64_t(w) * edge + std::max(w, h) - 1) / std::max(w, h));
    g.h = int((int64_t(h) * edge + std::max(w, h) - 1) / std::max(w, h));
    if (g.w < 16 || g.h < 16) return std::nullopt;
    g.cells.resize(size_t(g.w) * size_t(g.h));
    std::array<double, 256> linear;
    for (size_t i = 0; i < 256; ++i) linear[i] = srgbToLinear(float(i) / 255.f);
    parallelFor(size_t(g.h), [&](size_t row) {
        const int j = int(row);
        const auto from = [](int i, int size, int count) { return int(int64_t(i) * size / count); };
        for (int i = 0; i < g.w; ++i) {
            Cell& c = g.cells[row * size_t(g.w) + size_t(i)];
            int x0 = from(i, w, g.w), x1 = from(i + 1, w, g.w), y0 = from(j, h, g.h), y1 = from(j + 1, h, g.h), n = 0;
            c.clipped = false;
            for (int y = y0; y < y1; y += std::max(1, (y1 - y0 + 15) / 16))
                for (int x = x0; x < x1; x += std::max(1, (x1 - x0 + 15) / 16), ++n) {
                    const Rgb3 p = photo(x, y);
                    for (size_t k = 0; k < 3; ++k) c.photo[k] += std::clamp(p[k], 0., 1.), c.clipped |= p[k] >= .98;
                }
            for (double& v : c.photo) v /= std::max(n, 1);
            x0 = from(i, r.w, g.w), x1 = std::max(from(i + 1, r.w, g.w), x0 + 1), y0 = from(j, r.h, g.h), y1 = std::max(from(j + 1, r.h, g.h), y0 + 1);
            Rgb3 sum{};
            double l1 = 0, l2 = 0, high = 0;
            n = 0;
            for (int y = y0; y < y1; ++y)
                for (int x = x0; x < x1; ++x, ++n) {
                    const uint8_t* p = r.rgb.data() + (size_t(y) * size_t(r.w) + size_t(x)) * 3;
                    const Rgb3 v{linear[p[0]], linear[p[1]], linear[p[2]]};
                    for (size_t k = 0; k < 3; ++k) sum[k] += v[k];
                    const double l = .2126 * v[0] + .7152 * v[1] + .0722 * v[2];
                    l1 += l, l2 += l * l;
                    high += p[0] >= 250 || p[1] >= 250 || p[2] >= 250;
                }
            for (double& v : sum) v /= n;
            const double mean = l1 / n, spread = std::sqrt(std::max(l2 / n - mean * mean, 0.)) / (mean + .01) / .15;
            c.shown = times(kSrgbToProPhoto, sum);
            c.lum = luminance(c.shown);
            c.shownClipped = high / n;
            c.edge = 1 / (1 + spread * spread);
        }
    });
    return g;
}
} // namespace

double toneCurve(const ToneKnots& knots, double linear) { return knots.size() < 2 ? std::clamp(linear, 0., 1.) : curve(knots, linear); }
double toneCurveInverse(const ToneKnots& knots, double linear) { return knots.size() < 2 ? std::clamp(linear, 0., 1.) : uncurve(knots, linear).first; }

Rgb3 CameraLook::apply(const Rgb3& linear) const
{
    Rgb3 out = times(matrix, linear);
    for (double& v : out) v = knots.size() < 2 ? std::clamp(v, 0., 1.) : curve(knots, v);
    return out;
}

std::optional<CameraLook> fitCameraLook(int w, int h, const std::function<Rgb3(int, int)>& photo, const CameraReference& reference)
{
    auto g = grid(w, h, photo, reference);
    if (!g) return std::nullopt;
    g->align();
    // Une cellule sur trois est gardée pour juger le résultat
    std::vector<Sample> train, test, all;
    for (size_t i = 0; i < g->cells.size(); ++i) {
        const Cell& c = g->cells[i];
        const Sample s{c.photo, c.shown, c.lum, c.edge};
        all.push_back(s);
        if (c.clipped || c.shownClipped >= .01 || c.lum <= .002 || c.edge <= .05 || std::ranges::any_of(c.photo, [](double v) { return !(v > 1e-4); })) continue;
        (Grid::heldOut(int(i) % g->w, int(i) / g->w) ? test : train).push_back(s);
    }
    if (train.size() < 300 || test.size() < 100) return std::nullopt;
    std::vector<std::pair<double, double>> pairs;
    size_t coloured = 0;
    for (const auto* list : {&train, &test})
        for (const Sample& s : *list) {
            pairs.emplace_back(std::sqrt(std::max(luminance(s.photo), 0.)), std::sqrt(std::max(s.lum, 0.)));
            const Rgb3 l = lab(s.shown);
            coloured += std::hypot(l[1], l[2]) > 4;
        }
    if (!(correlation(pairs) >= .7) || coloured * 50 < pairs.size()) return std::nullopt; // une autre image, ou du noir et blanc
    const double factory = meanError(test, nullptr);
    for (const double ridge : {.01, .05, .15}) {
        CameraLook look;
        std::vector<double> robust(train.size(), 1);
        auto tone = fitCurve(train, robust, look.matrix);
        for (int i = 0; tone && i < 6; ++i) {
            look.matrix = fitMatrix(train, robust, *tone, ridge);
            if (!(tone = fitCurve(train, robust, look.matrix))) break;
            look.knots = *tone;
            reweigh(train, robust, look);
        }
        if (!tone) return std::nullopt;
        if (!plausible(look.matrix) || !(meanError(test, &look) <= .85 * factory)) continue;
        look.error = meanError(all, &look);
        look.factoryError = meanError(all, nullptr);
        return look;
    }
    return std::nullopt;
}
} // namespace img

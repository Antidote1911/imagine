// Filtre › Filtre Camera Raw… : portage du développement de PhotoCraft (craft-libs crates/develop/src/camera_raw : mod.rs,
// spatial.rs, local_tone.rs, whites_blacks.rs, per_pixel.rs, types.rs, util.rs ; la courbe monotone de
// crates/color-transform/src/curve.rs ; les courbes sRVB de crates/color). Mêmes étapes, même ordre, mêmes constantes et
// mêmes calculs en flottants simple précision (doubles là où PhotoCraft fait ses sommes en f64), pour que l'image entière
// sorte comme de develop(). Les chemins par régions, par tuiles, interruptibles et de la carte graphique ne sont pas
// repris : seul compte le développement de l'image entière.
#include "cameraraw.h"
#include "rawtone.h"

#include "parallel.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <numbers>
#include <optional>

namespace img {

std::array<std::array<float, 256>, 3> CrHistogram::curves() const
{
    std::array<std::array<float, 256>, 3> out{};
    float inner = 0, edge = 0;
    for (size_t c = 0; c < 3; ++c) {
        const auto at = [&](int i) { return static_cast<float>(bins[c][static_cast<size_t>(std::clamp(i, 1, 254))]); };
        out[c][0] = static_cast<float>(bins[c][0]);
        out[c][255] = static_cast<float>(bins[c][255]);
        edge = std::max({edge, out[c][0], out[c][255]});
        for (int i = 1; i < 255; ++i) {
            const float v = (at(i - 2) + 4 * at(i - 1) + 6 * at(i) + 4 * at(i + 1) + at(i + 2)) / 16;
            out[c][static_cast<size_t>(i)] = v;
            inner = std::max(inner, v);
        }
    }
    const float peak = inner > 0 ? inner : edge;
    float scale = peak > 0 ? peak * 1.1f : 1;
    std::array<float, 254> columns;
    for (size_t i = 0; i < columns.size(); ++i) columns[i] = std::max({out[0][i + 1], out[1][i + 1], out[2][i + 1]});
    std::ranges::sort(columns);
    if (const float usual = columns[columns.size() * 95 / 100]; usual > 0) scale = std::min(scale, usual * 1.5f);
    for (auto& channel : out)
        for (float& v : channel) v = std::min(v / scale, 1.f);
    return out;
}

uint8_t crClipping(const float* p)
{
    if (!(p[3] > 0) || !std::isfinite(p[3])) return 0;
    unsigned bits = 0;
    for (int c = 0; c < 3; ++c) {
        if (!std::isfinite(p[c])) return 0;
        if (p[c] <= 0) bits |= 1u << c;
        if (p[c] >= 1) bits |= 8u << c;
    }
    return static_cast<uint8_t>(bits);
}

void CrHistogram::count(const std::vector<float>& pixels)
{
    *this = {};
    for (size_t i = 0; i + 3 < pixels.size(); i += 4) {
        const float* p = &pixels[i];
        if (!(p[3] > 0) || !std::all_of(p, p + 4, [](float x) { return std::isfinite(x); })) continue;
        clipped |= crClipping(p);
        for (int c = 0; c < 3; ++c) ++bins[c][size_t(std::clamp(p[c], 0.f, 1.f) * 255.f + .5f)];
    }
}

int crVectorBin(float r, float g, float b)
{
    const float hi = std::max({r, g, b}), delta = hi - std::min({r, g, b});
    if (delta <= 0 || hi <= 0 || !std::isfinite(delta)) return 0; // presque noire, une couleur garde sa teinte (PhotoCraft)
    float h = (hi == r ? (g - b) / delta : hi == g ? 2 + (b - r) / delta : 4 + (r - g) / delta) / 6;
    h -= std::floor(h);
    return std::min(127, int(h * 128)) * 64 + int(std::round(std::clamp(delta / hi, 0.f, 1.f) * 63));
}

namespace {

// ---------------------------------------------------------------------------------------------------------------------
// Petits outils aux règles de Rust (f32::max et f32::min ignorent NaN, clamp le garde, rem_euclid, total_cmp,
// conversions saturées)

inline float fmaxR(float a, float b) { return std::fmax(a, b); }
inline float fminR(float a, float b) { return std::fmin(a, b); }
inline float clampR(float v, float lo, float hi)
{
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    return v;
}
inline float remEuclid(float a, float b)
{
    const float r = std::fmod(a, b);
    return r < 0.0f ? r + std::fabs(b) : r;
}
inline int32_t totalKey(float v)
{
    int32_t k;
    std::memcpy(&k, &v, 4);
    return k ^ static_cast<int32_t>(static_cast<uint32_t>(k >> 31) >> 1);
}
inline bool totalLess(float a, float b) { return totalKey(a) < totalKey(b); }
inline int64_t totalKey64(double v)
{
    int64_t k;
    std::memcpy(&k, &v, 8);
    return k ^ static_cast<int64_t>(static_cast<uint64_t>(k >> 63) >> 1);
}
// « as usize » d'un flottant : NaN et négatifs à 0, saturé en haut
inline size_t toSize(float v)
{
    if (!(v > 0.0f)) return 0;
    if (v >= 18446744073709551616.0f) return std::numeric_limits<size_t>::max();
    return static_cast<size_t>(v);
}
// « as i64 » d'un flottant
inline int64_t toI64(float v)
{
    if (std::isnan(v)) return 0;
    if (v <= -9223372036854775808.0f) return std::numeric_limits<int64_t>::min();
    if (v >= 9223372036854775808.0f) return std::numeric_limits<int64_t>::max();
    return static_cast<int64_t>(v);
}
inline size_t divCeil(size_t a, size_t b) { return (a + b - 1) / b; }
inline size_t satSub(size_t a, size_t b) { return a > b ? a - b : 0; }

// Courbe du sRVB (craft_color)
inline float srgbToLinear(float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); }
inline float linearToSrgb(float v) { return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f; }

using C3 = std::array<float, 3>;

inline float luma(const C3& c) { return 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2]; }
inline float luma(const float* q) { return 0.2126f * q[0] + 0.7152f * q[1] + 0.0722f * q[2]; }

inline float smoothstep(float e0, float e1, float x)
{
    const float t = clampR((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Rangées traitées en parallèle quand le travail le mérite (PhotoCraft : rayon, ou un seul fil sous 1 << 15 valeurs)
template <class F> void forRows(size_t rows, size_t work, F fn)
{
    if (work < (size_t{1} << 15)) {
        for (size_t y = 0; y < rows; ++y) fn(y);
    } else {
        parallelFor(rows, fn);
    }
}

// Les mêmes, dans un rectangle : fn(rangée, première colonne, colonne de fin)
template <class F> void forShown(Rect r, F fn)
{
    if (r.empty()) return;
    const auto x = static_cast<size_t>(r.x), y = static_cast<size_t>(r.y), w = static_cast<size_t>(r.w), h = static_cast<size_t>(r.h);
    forRows(h, w * h, [&](size_t row) { fn(y + row, x, x + w); });
}

// L'encodage des valeurs : la courbe du sRVB (gamma 0) ou une loi de puissance
struct Encoding {
    float g = 0;
    static Encoding of(float gamma) { return {std::isfinite(gamma) && gamma > 0.0f ? clampR(gamma, 0.5f, 4.0f) : 0.0f}; }
    float decode(float v) const { return g > 0.0f ? std::pow(fmaxR(v, 0.0f), g) : srgbToLinear(v); }
    float encode(float v) const { return g > 0.0f ? std::pow(fmaxR(v, 0.0f), 1.0f / g) : linearToSrgb(v); }
};

uint64_t mulW(uint64_t a, uint64_t b) { return a * b; }

float hash01(int64_t x, int64_t y, uint64_t seed)
{
    uint64_t z = mulW(static_cast<uint64_t>(x), 0x9E3779B97F4A7C15ull) ^ mulW(static_cast<uint64_t>(y), 0xC2B2AE3D27D4EB4Full)
                 ^ mulW(seed, 0x165667B19E3779F9ull);
    z = mulW(z ^ (z >> 30), 0xBF58476D1CE4E5B9ull);
    z = mulW(z ^ (z >> 27), 0x94D049BB133111EBull);
    z ^= z >> 31;
    return static_cast<float>(z >> 40) / static_cast<float>(uint64_t{1} << 24);
}

// Lecture bilinéaire d'un plan, bornée aux bords
float bilinear(const std::vector<float>& buf, size_t w, size_t h, float x, float y)
{
    x = clampR(x, 0.0f, static_cast<float>(w - 1));
    y = clampR(y, 0.0f, static_cast<float>(h - 1));
    const size_t x0 = toSize(std::floor(x)), y0 = toSize(std::floor(y));
    const size_t x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
    const float tx = x - static_cast<float>(x0), ty = y - static_cast<float>(y0);
    const auto p = [&](size_t xx, size_t yy) { return buf[yy * w + xx]; };
    const float top = p(x0, y0) + (p(x1, y0) - p(x0, y0)) * tx;
    const float bot = p(x0, y1) + (p(x1, y1) - p(x0, y1)) * tx;
    return top + (bot - top) * ty;
}

// Les rayons des trois passes de boîte d'une gaussienne (fxutil::gauss_box_radii)
std::array<size_t, 3> gaussBoxRadii(float sigma)
{
    const float n = 3.0f;
    const float wIdeal = std::sqrt(12.0f * sigma * sigma / n + 1.0f);
    int64_t wl = toI64(std::floor(wIdeal));
    if (wl % 2 == 0) wl -= 1;
    wl = std::clamp<int64_t>(wl, 1, std::numeric_limits<int64_t>::max() - 2);
    const int64_t wu = wl + 2;
    const float widthSquared = static_cast<float>(static_cast<double>(wl) * static_cast<double>(wl));
    const float wlf = static_cast<float>(wl);
    const float mf = clampR(std::round((12.0f * sigma * sigma - n * widthSquared - 4.0f * n * wlf - 3.0f * n) / (-4.0f * wlf - 4.0f)), 0.0f, n);
    const size_t m = toSize(mf);
    std::array<size_t, 3> radii{};
    for (size_t i = 0; i < 3; ++i)
        radii[i] = i < m ? static_cast<size_t>(wl - 1) / 2 : static_cast<size_t>(wu - 1) / 2;
    if (radii[0] == 0 && radii[1] == 0 && radii[2] == 0) radii[0] = 1;
    return radii;
}

std::vector<size_t> gaussRadii(float sigma)
{
    if (sigma < 0.3f) return {};
    const auto r = gaussBoxRadii(sigma);
    return {r.begin(), r.end()};
}

// L'indice du quantile q parmi len valeurs triées
size_t quantileRank(size_t len, float q)
{
    const size_t last = len == 0 ? 0 : len - 1;
    return std::min(toSize(std::round(static_cast<float>(last) * q)), last);
}

// ---------------------------------------------------------------------------------------------------------------------
// Moyennes par boîtes et filtre guidé

constexpr size_t kBoxRestart = 64;

// Moyenne d'un plan sur une boîte de rayon r (bords répétés), sommes courantes en double. Avec grid, les sommes
// repartent de zéro tous les 64 pixels du cadre (PhotoCraft le fait pour le cadre entier comme pour une région, origine
// (0, 0) ici)
std::vector<float> boxMean(const std::vector<float>& v, size_t w, size_t h, size_t r, bool grid)
{
    if (r == 0 || w == 0 || h == 0) return v;
    const double n = static_cast<double>(2 * r + 1);
    std::vector<float> tmp(w * h);
    if (w == 1) {
        tmp = v;
    } else {
        forRows(h, w * h, [&](size_t y) {
            const float* src = &v[y * w];
            float* row = &tmp[y * w];
            const auto at = [&](int64_t k) { return static_cast<double>(src[std::clamp<int64_t>(k, 0, static_cast<int64_t>(w) - 1)]); };
            const auto sumAt = [&](int64_t x) {
                double s = -0.0;
                for (int64_t k = x - static_cast<int64_t>(r); k <= x + static_cast<int64_t>(r); ++k) s += at(k);
                return s;
            };
            double acc = sumAt(0);
            for (size_t x = 0; x < w; ++x) {
                if (x != 0 && grid && x % kBoxRestart == 0) acc = sumAt(static_cast<int64_t>(x));
                row[x] = static_cast<float>(acc / n);
                acc += at(static_cast<int64_t>(x + r + 1)) - at(static_cast<int64_t>(x) - static_cast<int64_t>(r));
            }
        });
    }
    if (h == 1) return tmp;
    constexpr size_t band = 256;
    std::vector<float> out(w * h);
    const size_t bands = divCeil(w, band);
    const auto runBand = [&](size_t b) {
        const size_t x0 = b * band, x1 = std::min((b + 1) * band, w), bw = x1 - x0;
        const auto row = [&](int64_t y) { return &tmp[static_cast<size_t>(std::clamp<int64_t>(y, 0, static_cast<int64_t>(h) - 1)) * w + x0]; };
        std::vector<double> acc(bw);
        const auto sumAt = [&](int64_t y) {
            std::fill(acc.begin(), acc.end(), 0.0);
            for (int64_t yy = y - static_cast<int64_t>(r); yy <= y + static_cast<int64_t>(r); ++yy) {
                const float* s = row(yy);
                for (size_t i = 0; i < bw; ++i) acc[i] += static_cast<double>(s[i]);
            }
        };
        sumAt(0);
        for (size_t y = 0; y < h; ++y) {
            if (y != 0 && grid && y % kBoxRestart == 0) sumAt(static_cast<int64_t>(y));
            float* o = &out[y * w + x0];
            for (size_t i = 0; i < bw; ++i) o[i] = static_cast<float>(acc[i] / n);
            const float* add = row(static_cast<int64_t>(y + r + 1));
            const float* sub = row(static_cast<int64_t>(y) - static_cast<int64_t>(r));
            for (size_t i = 0; i < bw; ++i) acc[i] += static_cast<double>(add[i]) - static_cast<double>(sub[i]);
        }
    };
    if (w * h < (size_t{1} << 15)) {
        for (size_t b = 0; b < bands; ++b) runBand(b);
    } else {
        parallelFor(bands, runBand);
    }
    return out;
}

std::vector<float> boxMeans(const std::vector<float>& v, size_t w, size_t h, const std::vector<size_t>& radii, bool grid)
{
    std::vector<float> out = v;
    for (size_t r : radii) out = boxMean(out, w, h, r, grid);
    return out;
}

// Filtre guidé de p par i (He, Sun et Tang 2010)
std::vector<float> guided(const std::vector<float>& i, const std::vector<float>& p, size_t w, size_t h, size_t r, float eps, bool grid)
{
    const size_t n = w * h;
    const auto mean = [&](const std::vector<float>& values) { return boxMean(values, w, h, r, grid); };
    const std::vector<float> mi = mean(i), mp = mean(p);
    std::vector<float> ip(n), ii(n);
    for (size_t k = 0; k < n; ++k) {
        ip[k] = i[k] * p[k];
        ii[k] = i[k] * i[k];
    }
    const std::vector<float> mip = mean(ip), mii = mean(ii);
    std::vector<float> a(n), b(n);
    for (size_t k = 0; k < n; ++k) {
        a[k] = (mip[k] - mi[k] * mp[k]) / (fmaxR(mii[k] - mi[k] * mi[k], 0.0f) + eps);
        b[k] = mp[k] - a[k] * mi[k];
    }
    const std::vector<float> ma = mean(a), mb = mean(b);
    std::vector<float> out(n);
    for (size_t k = 0; k < n; ++k) out[k] = ma[k] * i[k] + mb[k];
    return out;
}

// La subdivision du filtre guidé rapide et son rayon sur la copie réduite
std::pair<size_t, size_t> fastGuidedSteps(size_t r)
{
    const size_t s = std::clamp<size_t>(r / 8, 1, 8);
    return {s, s == 1 ? r : std::max<size_t>(r / s, 1)};
}

std::tuple<size_t, size_t, float> guideAxis(size_t at, size_t step, size_t length)
{
    const float sample = clampR((static_cast<float>(at) + 0.5f) / static_cast<float>(step) - 0.5f, 0.0f, static_cast<float>(length - 1));
    const size_t a = std::min(toSize(std::floor(sample)), length - 1);
    return {a, std::min(a + 1, length - 1), sample - static_cast<float>(a)};
}

// Filtre guidé rapide (He et Sun 2015) : coefficients sur des moyennes de blocs s × s, ramenés par interpolation
// bilinéaire ; sur le cadre entier
std::vector<float> guidedFast(const std::vector<float>& i, const std::vector<float>& p, size_t w, size_t h, size_t r, float eps)
{
    const auto [s, rs] = fastGuidedSteps(r);
    if (s == 1) return guided(i, p, w, h, r, eps, true);
    const size_t sw = divCeil(w, s), sh = divCeil(h, s), n = sw * sh;
    const auto mean = [&](const std::vector<float>& values) { return boxMean(values, sw, sh, rs, true); };
    const auto down = [&](const std::vector<float>& v) {
        std::vector<float> o(n, 0.0f), c(n, 0.0f);
        for (size_t y = 0; y < h; ++y)
            for (size_t x = 0; x < w; ++x) {
                const size_t k = (y / s) * sw + x / s;
                o[k] += v[y * w + x];
                c[k] += 1.0f;
            }
        for (size_t k = 0; k < n; ++k) o[k] = o[k] / fmaxR(c[k], 1.0f);
        return o;
    };
    const std::vector<float> si = down(i), sp = down(p);
    const std::vector<float> mi = mean(si), mp = mean(sp);
    std::vector<float> ip(n), ii(n);
    for (size_t k = 0; k < n; ++k) {
        ip[k] = si[k] * sp[k];
        ii[k] = si[k] * si[k];
    }
    const std::vector<float> mip = mean(ip), mii = mean(ii);
    std::vector<float> a(n), b(n);
    for (size_t k = 0; k < n; ++k) {
        a[k] = (mip[k] - mi[k] * mp[k]) / (fmaxR(mii[k] - mi[k] * mi[k], 0.0f) + eps);
        b[k] = mp[k] - a[k] * mi[k];
    }
    const std::vector<float> slope = mean(a), offset = mean(b);
    std::vector<float> out(w * h);
    forRows(h, w * h, [&](size_t y) {
        auto [y0, y1, ty] = guideAxis(y, s, sh);
        y0 = std::min(y0, sh - 1);
        y1 = std::min(y1, sh - 1);
        for (size_t x = 0; x < w; ++x) {
            auto [x0, x1, tx] = guideAxis(x, s, sw);
            x0 = std::min(x0, sw - 1);
            x1 = std::min(x1, sw - 1);
            const auto sample = [&](const std::vector<float>& v) {
                const float a0 = v[y0 * sw + x0] + (v[y0 * sw + x1] - v[y0 * sw + x0]) * tx;
                const float b0 = v[y1 * sw + x0] + (v[y1 * sw + x1] - v[y1 * sw + x0]) * tx;
                return a0 + (b0 - a0) * ty;
            };
            out[y * w + x] = sample(slope) * i[y * w + x] + sample(offset);
        }
    });
    return out;
}

// ---------------------------------------------------------------------------------------------------------------------
// Courbes : spline cubique monotone (Fritsch et Carlson 1980), courbe paramétrique

struct MonotoneCurve {
    std::vector<double> xs, ys, ms;

    explicit MonotoneCurve(std::vector<std::pair<double, double>> points)
    {
        const auto ok = [](double v) { return std::isfinite(v) && std::fabs(v) <= 1e6; };
        std::vector<std::pair<double, double>> p;
        for (size_t k = 0; k < points.size() && k < 1024; ++k)
            if (ok(points[k].first) && ok(points[k].second)) p.push_back(points[k]);
        std::stable_sort(p.begin(), p.end(), [](const auto& a, const auto& b) { return totalKey64(a.first) < totalKey64(b.first); });
        std::vector<std::pair<double, double>> kept;
        for (const auto& q : p)
            if (kept.empty() || !(std::fabs(q.first - kept.back().first) < 1e-9)) kept.push_back(q);
        if (kept.size() < 2) kept = {{0.0, 0.0}, {1.0, 1.0}};
        const size_t n = kept.size();
        for (const auto& q : kept) {
            xs.push_back(q.first);
            ys.push_back(q.second);
        }
        std::vector<double> d(n - 1);
        for (size_t i = 0; i + 1 < n; ++i) d[i] = (ys[i + 1] - ys[i]) / (xs[i + 1] - xs[i]);
        ms.assign(n, 0.0);
        ms[0] = d[0];
        ms[n - 1] = d[n - 2];
        for (size_t i = 1; i + 1 < n; ++i) ms[i] = d[i - 1] * d[i] <= 0.0 ? 0.0 : (d[i - 1] + d[i]) / 2.0;
        for (size_t i = 0; i + 1 < n; ++i) {
            if (d[i] == 0.0) {
                ms[i] = 0.0;
                ms[i + 1] = 0.0;
                continue;
            }
            const double r = std::hypot(ms[i], ms[i + 1]);
            const double limit = 3.0 * std::fabs(d[i]);
            if (r > limit) {
                ms[i] = ms[i] / r * limit;
                ms[i + 1] = ms[i + 1] / r * limit;
            }
        }
    }

    double segment(size_t i, double x) const
    {
        const double x0 = xs[i], y0 = ys[i], m0 = ms[i], x1 = xs[i + 1], y1 = ys[i + 1], m1 = ms[i + 1];
        const double hh = x1 - x0;
        const double t = (x - x0) / hh;
        const double t2 = t * t, t3 = t * t * t;
        return (2.0 * t3 - 3.0 * t2 + 1.0) * y0 + (t3 - 2.0 * t2 + t) * hh * m0 + (-2.0 * t3 + 3.0 * t2) * y1 + (t3 - t2) * hh * m1;
    }

    std::vector<float> toLut(size_t n) const
    {
        n = std::clamp<size_t>(n, 2, size_t{1} << 16);
        const size_t last = xs.size() - 1;
        size_t next = 1;
        std::vector<float> v;
        v.reserve(n);
        for (size_t i = 0; i < n; ++i) {
            const double x = static_cast<double>(i) / static_cast<double>(n - 1);
            double y;
            if (x <= xs[0]) {
                y = ys[0];
            } else if (x >= xs[last]) {
                y = ys[last];
            } else {
                for (;;) {
                    const int64_t a = totalKey64(xs[next]), b = totalKey64(x);
                    if (a < b) {
                        ++next;
                    } else if (a == b) {
                        y = ys[next];
                        break;
                    } else {
                        y = segment(next - 1, x);
                        break;
                    }
                }
            }
            v.push_back(static_cast<float>(y));
        }
        return v;
    }
};

std::vector<float> curveLut(const std::vector<std::array<float, 2>>& pts, size_t n)
{
    std::vector<std::array<float, 2>> p;
    for (const auto& q : pts) p.push_back({q[0] / 255.0f, q[1] / 255.0f});
    std::stable_sort(p.begin(), p.end(), [](const auto& a, const auto& b) { return totalLess(a[0], b[0]); });
    std::vector<std::array<float, 2>> kept;
    for (const auto& q : p)
        if (kept.empty() || !(std::fabs(q[0] - kept.back()[0]) < 1e-6f)) kept.push_back(q);
    if (kept.size() < 2 || n < 2) {
        std::vector<float> ramp(n);
        for (size_t k = 0; k < n; ++k) ramp[k] = n <= 1 ? 0.0f : static_cast<float>(k) / static_cast<float>(n - 1);
        return ramp;
    }
    std::vector<std::pair<double, double>> d;
    for (const auto& q : kept) d.emplace_back(static_cast<double>(q[0]), static_cast<double>(q[1]));
    std::vector<float> lut = MonotoneCurve(std::move(d)).toLut(n);
    for (float& v : lut) v = clampR(v, 0.0f, 1.0f);
    return lut;
}

float lutEval(const std::vector<float>& lut, float v)
{
    if (!(v >= 0.0f && v <= 1.0f)) {
        // Prolongée en ligne droite hors de 0 … 1 (documents flottants)
        return v < 0.0f ? v + lut[0] : lut[lut.size() - 1] + (v - 1.0f);
    }
    const float x = v * static_cast<float>(lut.size() - 1);
    const size_t i = std::min(toSize(x), lut.size() - 2);
    const float t = x - static_cast<float>(i);
    return lut[i] + (lut[i + 1] - lut[i]) * t;
}

bool isLinear(const std::vector<std::array<float, 2>>& c)
{
    if (c.size() < 2) return true;
    for (const auto& p : c)
        if (!(std::fabs(p[0] - p[1]) < 1e-3f)) return false;
    return true;
}

// Courbe paramétrique : régions séparées aux curveSplits, chaque curseur ±100 déplace la sienne d'au plus un quart
std::vector<float> parametricLut(const CameraRaw& p, size_t n)
{
    std::array<float, 3> s;
    for (int k = 0; k < 3; ++k) s[k] = clampR(p.curveSplits[k], 5.0f, 95.0f) / 100.0f;
    const std::array<float, 4> centres{s[0] / 2.0f, (s[0] + s[1]) / 2.0f, (s[1] + s[2]) / 2.0f, (s[2] + 1.0f) / 2.0f};
    const std::array<float, 4> amounts{p.curveShadows, p.curveDarks, p.curveLights, p.curveHighlights};
    const std::array<float, 4> widths{fmaxR(s[0], 0.1f), fmaxR(s[1] - s[0], 0.1f), fmaxR(s[2] - s[1], 0.1f), fmaxR(1.0f - s[2], 0.1f)};
    std::vector<float> lut(n);
    for (size_t i = 0; i < n; ++i) {
        const float x = static_cast<float>(i) / static_cast<float>(n - 1);
        float y = x;
        for (int k = 0; k < 4; ++k) {
            const float d = (x - centres[k]) / (widths[k] * 1.2f);
            const float bump = std::exp(-d * d * 2.0f) * x * (1.0f - x) * 4.0f;
            y += amounts[k] / 100.0f * 0.25f * bump;
        }
        lut[i] = clampR(y, 0.0f, 1.0f);
    }
    for (size_t i = 1; i < n; ++i) lut[i] = fmaxR(lut[i], lut[i - 1]);
    return lut;
}

// ---------------------------------------------------------------------------------------------------------------------
// Couleur

C3 rgbToHsv(const C3& c)
{
    const float mx = fmaxR(fmaxR(c[0], c[1]), c[2]), mn = fminR(fminR(c[0], c[1]), c[2]);
    const float d = mx - mn;
    float h;
    if (d <= 1e-9f) h = 0.0f;
    else if (mx == c[0]) h = 60.0f * remEuclid((c[1] - c[2]) / d, 6.0f);
    else if (mx == c[1]) h = 60.0f * ((c[2] - c[0]) / d + 2.0f);
    else h = 60.0f * ((c[0] - c[1]) / d + 4.0f);
    return {h, mx > 1e-9f ? d / mx : 0.0f, mx};
}

C3 hsvToRgb(float h, float s, float v)
{
    h = remEuclid(h, 360.0f) / 60.0f;
    const float c = v * s;
    const float x = c * (1.0f - std::fabs(std::fmod(h, 2.0f) - 1.0f));
    float r, g, b;
    switch (static_cast<uint32_t>(toSize(h))) {
    case 0: r = c, g = x, b = 0.0f; break;
    case 1: r = x, g = c, b = 0.0f; break;
    case 2: r = 0.0f, g = c, b = x; break;
    case 3: r = 0.0f, g = x, b = c; break;
    case 4: r = x, g = 0.0f, b = c; break;
    default: r = c, g = 0.0f, b = x; break;
    }
    const float m = v - c;
    return {r + m, g + m, b + m};
}

constexpr std::array<float, 8> kHslBands{0.0f, 30.0f, 60.0f, 120.0f, 180.0f, 240.0f, 270.0f, 300.0f};

std::array<float, 8> bandWeights(float h)
{
    std::array<float, 8> w{};
    for (size_t k = 0; k < 8; ++k) {
        const float c = kHslBands[k], prev = kHslBands[(k + 7) % 8], next = kHslBands[(k + 1) % 8];
        const float diff = remEuclid(h - c + 540.0f, 360.0f) - 180.0f;
        const float span = diff >= 0.0f ? remEuclid(next - c, 360.0f) : remEuclid(c - prev, 360.0f);
        w[k] = fmaxR(1.0f - std::fabs(diff) / fmaxR(span, 1e-3f), 0.0f);
    }
    return w;
}

constexpr float kCalibrationTurn = 30.0f;

C3 calibrationWeights(float hue)
{
    const float h = remEuclid(hue, 360.0f);
    C3 w{};
    const C3 centres{0.0f, 120.0f, 240.0f};
    for (size_t i = 0; i < 3; ++i) {
        const float d = fminR(std::fabs(h - centres[i]), 360.0f - std::fabs(h - centres[i]));
        w[i] = fmaxR(1.0f - d / 120.0f, 0.0f);
    }
    const float sum = w[0] + w[1] + w[2];
    if (sum > 1e-6f) return {w[0] / sum, w[1] / sum, w[2] / sum};
    return {1.0f, 0.0f, 0.0f};
}

// Les primaires du panneau Calibrage sur un pixel en lumière linéaire
C3 calibrate(const C3& c, const C3& hue, const C3& sat)
{
    const C3 hsv = rgbToHsv({fmaxR(c[0], 0.0f), fmaxR(c[1], 0.0f), fmaxR(c[2], 0.0f)});
    const float h = hsv[0], s = hsv[1], v = hsv[2];
    if (s <= 1e-5f || v <= 1e-6f) return c;
    const C3 w = calibrationWeights(h);
    float dh = 0.0f, ds = 0.0f;
    for (size_t i = 0; i < 3; ++i) {
        dh += w[i] * clampR(hue[i], -100.0f, 100.0f);
        ds += w[i] * clampR(sat[i], -100.0f, 100.0f);
    }
    const float nh = h + dh / 100.0f * kCalibrationTurn;
    const float ns = clampR(s * (1.0f + ds / 100.0f), 0.0f, 1.0f);
    C3 out = hsvToRgb(nh, ns, v);
    const float l0 = luma(c), l1 = luma(out);
    if (l1 > 1e-6f)
        for (float& x : out) x = x * l0 / l1;
    return out;
}

// Ombres › Teinte sur un pixel en lumière linéaire (-1 vert … 1 magenta), luminance gardée
C3 shadowTintPixel(const C3& c, float tint)
{
    const float l = fmaxR(luma(c), 0.0f);
    const float a = 1.0f - fminR(std::sqrt(l / 0.18f), 1.0f);
    const float b = 1.0f - fminR(l, 1.0f);
    const float b2 = b * b;
    const float weight = a * a * 0.5f + b2 * b2 * 0.5f;
    const float k = tint * 0.12f * weight * (l + 0.02f);
    C3 o{fmaxR(c[0] + k, 0.0f), fmaxR(c[1] - k, 0.0f), fmaxR(c[2] + k, 0.0f)};
    const float l2 = luma(o);
    if (l2 > 1e-6f)
        for (float& v : o) v = v * l / l2;
    return o;
}

bool hslNeutral(const CameraRaw& p)
{
    for (int k = 0; k < 8; ++k)
        if (p.hslHue[k] != 0.0f || p.hslSat[k] != 0.0f || p.hslLum[k] != 0.0f) return false;
    return true;
}
bool gradeNeutral(const CameraRaw& p)
{
    for (const CrWheel* w : {&p.gradeShadows, &p.gradeMidtones, &p.gradeHighlights, &p.gradeGlobal})
        if (w->sat != 0.0f || w->lum != 0.0f) return false;
    return true;
}
bool calibrationNeutral(const CameraRaw& p)
{
    if (p.shadowTint != 0.0f) return false;
    for (int k = 0; k < 3; ++k)
        if (p.calibrationHue[k] != 0.0f || p.calibrationSat[k] != 0.0f) return false;
    return true;
}
bool curvesNeutral(const CameraRaw& p)
{
    return p.curveHighlights == 0.0f && p.curveLights == 0.0f && p.curveDarks == 0.0f && p.curveShadows == 0.0f && isLinear(p.pointCurve)
           && isLinear(p.pointCurveRed) && isLinear(p.pointCurveGreen) && isLinear(p.pointCurveBlue);
}

// Balance des blancs et exposition : gains en lumière linéaire, quand l'étape est active
std::optional<C3> gains(const CameraRaw& p)
{
    if (p.temperature == 0.0f && p.tint == 0.0f && p.exposure == 0.0f) return std::nullopt;
    const std::array<float, 3> g = cameraRawWhiteBalanceGains(p.temperature, p.tint);
    const float norm = luma(g);
    const float e = std::pow(2.0f, p.exposure);
    return C3{g[0] / norm * e, g[1] / norm * e, g[2] / norm * e};
}

inline void balance(float* q, const C3& g)
{
    for (int c = 0; c < 3; ++c) q[c] = linearToSrgb(fmaxR(srgbToLinear(q[c]) * g[c], 0.0f));
}

// Calibrage des primaires et teinte des ombres en lumière linéaire (étape 1b)
struct Calibration {
    bool primaries = false;
    C3 hue{}, sat{};
    float tint = 0;

    static std::optional<Calibration> make(const CameraRaw& p)
    {
        if (calibrationNeutral(p)) return std::nullopt;
        Calibration c;
        for (int k = 0; k < 3; ++k)
            if (p.calibrationHue[k] != 0.0f || p.calibrationSat[k] != 0.0f) c.primaries = true;
        c.hue = p.calibrationHue;
        c.sat = p.calibrationSat;
        c.tint = clampR(p.shadowTint, -100.0f, 100.0f) / 100.0f;
        return c;
    }

    void apply(float* q) const
    {
        const C3 c{srgbToLinear(q[0]), srgbToLinear(q[1]), srgbToLinear(q[2])};
        C3 o = primaries ? calibrate(c, hue, sat) : c;
        if (tint != 0.0f) o = shadowTintPixel(o, tint);
        for (int k = 0; k < 3; ++k) q[k] = linearToSrgb(fmaxR(o[k], 0.0f));
    }
};

// ---------------------------------------------------------------------------------------------------------------------
// Les étapes spatiales résolues pour un cadre (spatial.rs)

constexpr size_t kDehazeSide = 768;
constexpr size_t kDehazeRadiusDivisor = 60;
constexpr size_t kDehazeMinRadius = 2;
constexpr size_t kDehazeAirFraction = 1000;
constexpr float kDehazeAirFloor = 0.2f;
constexpr float kDehazeOmega = 0.95f;
constexpr float kDehazeEps = 1e-3f;
constexpr float kDehazeTFloor = 0.1f;
constexpr float kClarityEps = 0.005f;
constexpr float kTextureLimit = 0.1f;
constexpr float kMinWeight = 0.01f;
constexpr float kSmallestBoxVariance = 2.0f / 3.0f;

float scaleOf(const CrInputs& in)
{
    const float ps = in.pixelScale;
    return std::isfinite(ps) ? clampR(ps, 0.01f, 1.0f) : 1.0f;
}

float boxVariance(const std::vector<size_t>& radii)
{
    float s = -0.0f;
    for (size_t r : radii) s += static_cast<float>(static_cast<double>(r) * (static_cast<double>(r) + 1.0)) / 3.0f;
    return s;
}

// La gaussienne de sigmaFull (pixels de la pleine taille) sur un cadre à l'échelle ps, et le poids de son effet
std::pair<std::vector<size_t>, float> scaledBlur(float sigmaFull, float ps)
{
    std::vector<size_t> full = gaussRadii(sigmaFull);
    if (ps >= 1.0f || full.empty()) return {full, 1.0f};
    const float variance = boxVariance(full) * ps * ps;
    if (variance >= kSmallestBoxVariance) return {gaussRadii(std::sqrt(variance)), 1.0f};
    return {{1}, variance / kSmallestBoxVariance};
}

// Un rayon de boîte de rFull pixels de la pleine taille sur un cadre à l'échelle ps
std::pair<size_t, float> scaledBoxRadius(size_t rFull, float ps)
{
    if (ps >= 1.0f) return {rFull, 1.0f};
    const float variance = boxVariance({rFull}) * ps * ps;
    if (variance >= kSmallestBoxVariance)
        return {std::max<size_t>(toSize(std::round((std::sqrt(1.0f + 12.0f * variance) - 1.0f) / 2.0f)), 1), 1.0f};
    return {1, variance / kSmallestBoxVariance};
}

struct Dehaze {
    float amount;
    size_t factor;
    size_t sw, sh;
    size_t radius, guideRadius, top;

    static std::optional<Dehaze> make(const CameraRaw& p, size_t w, size_t h)
    {
        if (p.dehaze == 0.0f) return std::nullopt;
        const size_t factor = std::max<size_t>(divCeil(std::max(w, h), kDehazeSide), 1);
        const size_t sw = divCeil(w, factor), sh = divCeil(h, factor);
        const size_t radius = std::max(std::max(sw, sh) / kDehazeRadiusDivisor, kDehazeMinRadius);
        return Dehaze{p.dehaze / 100.0f, factor, sw, sh, radius, radius * 2, std::max<size_t>(sw * sh / kDehazeAirFraction, 1)};
    }
};

struct Clarity {
    float amount;
    size_t radius;

    static std::optional<Clarity> make(const CameraRaw& p, const CrInputs& in, size_t w, size_t h)
    {
        if (p.clarity == 0.0f) return std::nullopt;
        const float ps = scaleOf(in);
        const float fullLong = std::round(static_cast<float>(std::max(w, h)) / ps);
        const auto [radius, weight] = scaledBoxRadius(std::max<size_t>(toSize(fullLong * 0.02f), 3), ps);
        return Clarity{p.clarity / 100.0f * 0.8f * weight, radius};
    }
};

struct Texture {
    float amount;
    std::vector<size_t> radii;

    static std::optional<Texture> make(const CameraRaw& p, const CrInputs& in, size_t w, size_t h)
    {
        if (p.texture == 0.0f) return std::nullopt;
        const float ps = scaleOf(in);
        const float sigma = fmaxR(static_cast<float>(std::max(w, h)) * 0.002f, 1.5f * ps);
        return Texture{p.texture / 100.0f * 0.9f, gaussRadii(sigma)};
    }
};

float sharpeningDetail(float detail)
{
    const float d = std::isnan(detail) ? CameraRaw{}.sharpenDetail : clampR(detail, 0.0f, 100.0f);
    return d / 100.0f;
}

struct LuminanceNoise {
    size_t radius;
    float eps, keep;
};
struct ColorNoise {
    std::vector<size_t> radii;
    float keep;
};
struct Sharpen {
    std::vector<size_t> radii;
    float amount = 0, limit = 0, scale = 0;
    bool masked = false;
    std::vector<size_t> maskRadii;
    float maskEdges[2] = {0, 0};
};

// Détail : réduction du bruit puis netteté, sur la luminance BT.709 et la chrominance B − Y, R − Y
struct Detail {
    std::optional<LuminanceNoise> luminance;
    std::optional<ColorNoise> color;
    std::optional<Sharpen> sharpen;

    static std::optional<Detail> make(const CameraRaw& p, const CrInputs& in)
    {
        const float ps = scaleOf(in);
        const float nl = clampR(p.noiseLuminance, 0.0f, 100.0f), nld = clampR(p.noiseLuminanceDetail, 0.0f, 100.0f);
        const float nc = clampR(p.noiseColor, 0.0f, 100.0f), ncd = clampR(p.noiseColorDetail, 0.0f, 100.0f);
        const auto fade = [](float keep, float weight) { return 1.0f - weight * (1.0f - keep); };
        Detail d;
        if (nl > 0.0f) {
            const float n = nl / 100.0f;
            const auto [radius, weight] = scaledBoxRadius(std::max<size_t>(toSize(std::round(1.0f + 3.0f * n)), 1), ps);
            if (weight >= kMinWeight) {
                const float e = n * 0.06f;
                d.luminance = LuminanceNoise{radius, (e * e + 1e-6f) * ps * ps, fade(nld / 100.0f * 0.5f, weight)};
            }
        }
        if (nc > 0.0f) {
            auto [radii, weight] = scaledBlur(fmaxR(nc / 100.0f * 6.0f, 0.3f), ps);
            if (weight >= kMinWeight) d.color = ColorNoise{std::move(radii), fade(ncd / 100.0f * 0.3f, weight)};
        }
        if (p.sharpenAmount > 0.0f) {
            const float det = sharpeningDetail(p.sharpenDetail);
            auto [radii, weight] = scaledBlur(clampR(p.sharpenRadius, 0.5f, 3.0f), ps);
            if (weight >= kMinWeight) {
                Sharpen s;
                s.radii = std::move(radii);
                s.amount = p.sharpenAmount / 100.0f * 1.2f * weight;
                s.limit = 0.03f + det * 0.3f;
                s.scale = 0.5f + 0.5f * det;
                if (p.sharpenMasking > 0.0f) {
                    const float t = p.sharpenMasking / 100.0f * 0.08f;
                    s.masked = true;
                    s.maskRadii = gaussRadii(ps);
                    s.maskEdges[0] = t * 0.5f;
                    s.maskEdges[1] = t + 1e-4f;
                }
                d.sharpen = std::move(s);
            }
        }
        if (!d.luminance && !d.color && !d.sharpen) return std::nullopt;
        return d;
    }
};

// ---------------------------------------------------------------------------------------------------------------------
// Correction du voile : canal sombre (He, Sun et Tang 2009) sur une copie d'au plus 768 pixels de côté

void dehazeStage(std::vector<float>& px, size_t w, size_t h, const Dehaze& d)
{
    const size_t k = d.factor, sw = d.sw, sh = d.sh, r = d.radius, n = sw * sh;
    // La copie : moyennes de blocs k × k, chaque valeur bornée à 0 … 1, sommées dans l'ordre des rangées
    std::vector<C3> small(n);
    for (size_t sy = 0; sy < sh; ++sy) {
        std::vector<C3> sum(sw, C3{0.0f, 0.0f, 0.0f});
        std::vector<float> cnt(sw, 0.0f);
        for (size_t y = sy * k; y < std::min((sy + 1) * k, h); ++y)
            for (size_t x = 0; x < w; ++x) {
                const float* q = &px[(y * w + x) * 4];
                const size_t i = x / k;
                for (int c = 0; c < 3; ++c) sum[i][c] += clampR(q[c], 0.0f, 1.0f);
                cnt[i] += 1.0f;
            }
        for (size_t i = 0; i < sw; ++i)
            for (int c = 0; c < 3; ++c) small[sy * sw + i][c] = sum[i][c] / fmaxR(cnt[i], 1.0f);
    }
    // Le minimum (ou le maximum) sur chaque fenêtre (2r + 1)²
    const auto rankFilter = [&](const std::vector<float>& v, float start, bool takeMin) {
        const auto pick = [takeMin](float a, float b) { return takeMin ? fminR(a, b) : fmaxR(a, b); };
        std::vector<float> a(n), b(n);
        for (size_t y = 0; y < sh; ++y)
            for (size_t x = 0; x < sw; ++x) {
                float acc = start;
                for (size_t xx = satSub(x, r); xx <= std::min(x + r, sw - 1); ++xx) acc = pick(acc, v[y * sw + xx]);
                a[y * sw + x] = acc;
            }
        for (size_t y = 0; y < sh; ++y)
            for (size_t x = 0; x < sw; ++x) {
                float acc = start;
                for (size_t yy = satSub(y, r); yy <= std::min(y + r, sh - 1); ++yy) acc = pick(acc, a[yy * sw + x]);
                b[y * sw + x] = acc;
            }
        return b;
    };
    std::vector<float> dc(n);
    for (size_t i = 0; i < n; ++i) dc[i] = fminR(fminR(small[i][0], small[i][1]), small[i][2]);
    const std::vector<float> dark = rankFilter(dc, std::numeric_limits<float>::max(), true);
    // Lumière de l'atmosphère : couleur moyenne du millième le plus clair du canal sombre
    std::vector<size_t> idx(n);
    for (size_t i = 0; i < n; ++i) idx[i] = i;
    std::stable_sort(idx.begin(), idx.end(), [&](size_t a, size_t b) { return totalLess(dark[b], dark[a]); });
    C3 air{0.0f, 0.0f, 0.0f};
    for (size_t t = 0; t < d.top; ++t)
        for (int c = 0; c < 3; ++c) air[c] += small[idx[t]][c] / static_cast<float>(d.top);
    for (float& v : air) v = fmaxR(v, kDehazeAirFloor);
    for (size_t i = 0; i < n; ++i) dc[i] = fminR(fminR(small[i][0] / air[0], small[i][1] / air[1]), small[i][2] / air[2]);
    const std::vector<float> normDark = rankFilter(dc, std::numeric_limits<float>::max(), true);
    // Ouverture (un maximum de même rayon après le minimum) : pas de halo clair à côté d'un objet sombre
    const std::vector<float> opened = rankFilter(normDark, std::numeric_limits<float>::lowest(), false);
    const auto mean = [](const std::vector<float>& v) {
        double s = -0.0;
        for (float x : v) s += static_cast<double>(x);
        return static_cast<float>(s / static_cast<double>(std::max<size_t>(v.size(), 1)));
    };
    const float weight = kDehazeOmega * mean(normDark) / fmaxR(mean(opened), 1e-6f);
    std::vector<float> tRaw(n), guide(n);
    for (size_t i = 0; i < n; ++i) {
        tRaw[i] = 1.0f - weight * opened[i];
        guide[i] = luma(small[i]);
    }
    const std::vector<float> transmission = guided(guide, tRaw, sw, sh, d.guideRadius, kDehazeEps, false);
    const float ks = static_cast<float>(d.factor), amount = d.amount;
    forRows(h, w * h, [&](size_t y) {
        for (size_t x = 0; x < w; ++x) {
            float* q = &px[(y * w + x) * 4];
            const float tv = clampR(bilinear(transmission, sw, sh, (static_cast<float>(x) + 0.5f) / ks - 0.5f, (static_cast<float>(y) + 0.5f) / ks - 0.5f),
                                    kDehazeTFloor, 1.0f);
            for (int c = 0; c < 3; ++c) {
                const float i = q[c], a = air[c];
                const float j = (i - a) / tv + a;
                q[c] = amount >= 0.0f ? i + (j - i) * amount : i + (a - i) * (-amount) * 0.5f * (1.0f - tv * 0.5f);
            }
        }
    });
}

// ---------------------------------------------------------------------------------------------------------------------
// Tons clairs et Ombres : filtre laplacien local (Paris, Hasinoff et Kautz 2011, forme rapide d'Aubry et al. 2014) sur le
// log2 de la luminance (local_tone.rs)

constexpr float kRefStep = 0.125f;
constexpr size_t kMaxRefs = 96;
constexpr float kRefLowQuantile = 0.001f;
constexpr float kLogFloor = 1.0f / 65536.0f;
constexpr size_t kWorkSide = 1600;
constexpr size_t kRangeSide = 256;
constexpr size_t kKnots = 5;
constexpr std::array<float, 5> kTaps{1.0f / 16.0f, 4.0f / 16.0f, 6.0f / 16.0f, 4.0f / 16.0f, 1.0f / 16.0f};

using Knots = std::array<float, kKnots>;
constexpr Knots kShadowsOwn{-0.017f, 0.466f, 0.886f, 1.221f, -0.081f};
constexpr Knots kShadowsAround{4.566f, 4.067f, 1.088f, 0.149f, 0.878f};
constexpr float kShadowsSigma = 0.571f, kShadowsDown = 0.808f;
constexpr Knots kHighlightsPull{0.179f, 0.141f, 0.196f, 0.629f, 2.07f};
constexpr Knots kHighlightsPush{0.156f, 0.08f, 0.175f, 0.049f, 1.261f};
constexpr float kHighlightsSigma = 0.05f;

struct Plane {
    size_t w = 0, h = 0;
    std::vector<float> v;
};

size_t mirror(ptrdiff_t i, size_t n)
{
    const auto nn = static_cast<ptrdiff_t>(n);
    if (nn == 1) return 0;
    const ptrdiff_t p = 2 * (nn - 1);
    const ptrdiff_t m = ((i % p) + p) % p;
    return static_cast<size_t>(m >= nn ? p - m : m);
}

// Le flou binomial à 5 coefficients, échantillonné tous les step pixels depuis 0
Plane blurStep(const Plane& p, size_t step)
{
    const size_t w2 = divCeil(p.w, step), h2 = divCeil(p.h, step);
    std::vector<float> tmp(p.w * h2);
    forRows(h2, p.w * h2, [&](size_t y2) {
        const auto y = static_cast<ptrdiff_t>(y2 * step);
        const float* src[5];
        for (int k = 0; k < 5; ++k) src[k] = &p.v[mirror(y + k - 2, p.h) * p.w];
        float* row = &tmp[y2 * p.w];
        for (size_t x = 0; x < p.w; ++x) {
            float s = -0.0f;
            for (int k = 0; k < 5; ++k) s += kTaps[k] * src[k][x];
            row[x] = s;
        }
    });
    Plane out{w2, h2, std::vector<float>(w2 * h2)};
    forRows(h2, w2 * h2, [&](size_t y2) {
        const float* src = &tmp[y2 * p.w];
        float* row = &out.v[y2 * w2];
        for (size_t x2 = 0; x2 < w2; ++x2) {
            const auto x = static_cast<ptrdiff_t>(x2 * step);
            float s = -0.0f;
            if (x >= 2 && static_cast<size_t>(x) + 2 < p.w) // loin des bords, sans le reflet
                for (int k = 0; k < 5; ++k) s += kTaps[k] * src[x + k - 2];
            else
                for (int k = 0; k < 5; ++k) s += kTaps[k] * src[mirror(x + k - 2, p.w)];
            row[x2] = s;
        }
    });
    return out;
}

// p ramené à w × h : des zéros entre les échantillons, puis le flou fois quatre (les coefficients nuls sont sautés)
Plane up(const Plane& p, size_t w, size_t h)
{
    const size_t lh = std::min(p.h, divCeil(h, 2)), lw = std::min(p.w, divCeil(w, 2));
    const auto src = [](ptrdiff_t i, size_t n, size_t lim) -> ptrdiff_t {
        const size_t m = mirror(i, n);
        return m % 2 == 0 && m / 2 < lim ? static_cast<ptrdiff_t>(m / 2) : -1;
    };
    std::vector<float> tmp(lw * h);
    if (lw > 0) {
        forRows(h, lw * h, [&](size_t y) {
            ptrdiff_t taps[5];
            for (int k = 0; k < 5; ++k) taps[k] = src(static_cast<ptrdiff_t>(y) + k - 2, h, lh);
            float* row = &tmp[y * lw];
            for (size_t j = 0; j < lw; ++j) {
                float s = -0.0f;
                for (int k = 0; k < 5; ++k)
                    if (taps[k] >= 0) s += kTaps[k] * (p.v[static_cast<size_t>(taps[k]) * p.w + j] * 4.0f);
                row[j] = s;
            }
        });
    }
    Plane out{w, h, std::vector<float>(w * h)};
    forRows(h, w * h, [&](size_t y) {
        const float* t = &tmp[y * lw];
        float* row = &out.v[y * w];
        const auto edge = [&](size_t x) {
            float s = -0.0f;
            for (int k = 0; k < 5; ++k) {
                const ptrdiff_t j = src(static_cast<ptrdiff_t>(x) + k - 2, w, lw);
                if (j >= 0) s += kTaps[k] * t[j];
            }
            row[x] = s;
        };
        // Loin des bords, sans le reflet : trois échantillons pour un pixel pair, deux pour un impair
        size_t x = 0;
        for (; x < std::min<size_t>(w, 2); ++x) edge(x);
        for (; x + 3 < w && x / 2 + 1 < lw; x += 2) {
            const float* c = t + x / 2;
            row[x] = kTaps[0] * c[-1] + kTaps[2] * c[0] + kTaps[4] * c[1];
            row[x + 1] = kTaps[1] * c[0] + kTaps[3] * c[1];
        }
        for (; x < w; ++x) edge(x);
    });
    return out;
}

size_t depth(size_t w, size_t h)
{
    size_t s = std::min(w, h), n = 1;
    while (s > 2) {
        s = divCeil(s, 2);
        ++n;
    }
    return n;
}

std::vector<Plane> gaussianPyramid(Plane p, size_t n)
{
    std::vector<Plane> g;
    g.push_back(std::move(p));
    for (size_t l = 1; l < n; ++l) g.push_back(blurStep(g.back(), 2));
    return g;
}

float quantile(const std::vector<float>& v, float q)
{
    std::vector<float> s = v;
    const size_t i = quantileRank(s.size(), q);
    std::nth_element(s.begin(), s.begin() + static_cast<ptrdiff_t>(i), s.end(), totalLess);
    return s[i];
}

// Le filtre laplacien local de u avec remap(valeur, référence) ; le niveau le plus grossier est gardé
template <class R> Plane llf(const Plane& u, const R& remap)
{
    const size_t n = depth(u.w, u.h);
    const std::vector<Plane> g = gaussianPyramid(u, n);
    float hi = -std::numeric_limits<float>::infinity();
    for (float v : u.v) hi = fmaxR(hi, v);
    const float lo = fminR(quantile(u.v, kRefLowQuantile), hi);
    if (hi - lo <= 1e-6f || std::isnan(hi - lo)) return u;
    const size_t refs = std::clamp<size_t>(toSize(std::ceil((hi - lo) / kRefStep)) + 1, 2, kMaxRefs);
    const float step = (hi - lo) / static_cast<float>(refs - 1);
    std::vector<std::vector<float>> lap;
    for (size_t l = 0; l + 1 < n; ++l) lap.emplace_back(g[l].v.size(), 0.0f);
    // Plusieurs références à la fois, chacune dans son fil ; leurs parts s'ajoutent ensuite dans l'ordre
    const size_t most = std::max<size_t>((size_t{256} << 20) / (u.v.size() * sizeof(float) * 3 / 2 + 1), 1);
    const size_t batch = std::min({threadCount(), most, refs});
    const auto reference = [&](size_t k) { return lo + step * static_cast<float>(k); };
    std::vector<std::vector<Plane>> parts(batch); // par niveau, l'image filtrée moins le niveau suivant agrandi
    for (size_t from = 0; from < refs; from += batch) {
        const size_t count = std::min(batch, refs - from);
        const auto part = [&](size_t j) {
            const float r = reference(from + j);
            Plane m{u.w, u.h, std::vector<float>(u.v.size())};
            forRows(u.h, u.v.size(), [&](size_t y) {
                for (size_t i = y * u.w; i < (y + 1) * u.w; ++i) m.v[i] = remap(u.v[i], r);
            });
            std::vector<Plane> gr = gaussianPyramid(std::move(m), n);
            for (size_t l = 0; l + 1 < n; ++l) {
                const Plane coarse = up(gr[l + 1], g[l].w, g[l].h);
                for (size_t i = 0; i < coarse.v.size(); ++i) gr[l].v[i] -= coarse.v[i];
            }
            parts[j] = std::move(gr);
        };
        if (count < 4) { // trop peu pour occuper les cœurs : chaque référence répartit ses rangées
            for (size_t j = 0; j < count; ++j) part(j);
        } else {
            parallelFor(count, [&](size_t j) {
                const SerialScope alone;
                part(j);
            });
        }
        for (size_t l = 0; l + 1 < n; ++l) {
            const std::vector<float>& gl = g[l].v;
            const size_t lw = g[l].w;
            std::vector<float>& lp = lap[l];
            forRows(g[l].h, gl.size() * count, [&](size_t y) {
                for (size_t j = 0; j < count; ++j) {
                    const float r = reference(from + j);
                    const std::vector<float>& d = parts[j][l].v;
                    for (size_t i = y * lw; i < (y + 1) * lw; ++i) {
                        const float wgt = fmaxR(1.0f - std::fabs(clampR(gl[i], lo, hi) - r) / step, 0.0f);
                        if (wgt > 0.0f) lp[i] += wgt * d[i];
                    }
                }
            });
        }
    }
    Plane o = g[n - 1];
    for (size_t l = n - 1; l-- > 0;) {
        Plane next = up(o, g[l].w, g[l].h);
        for (size_t i = 0; i < next.v.size(); ++i) next.v[i] += lap[l][i];
        o = std::move(next);
    }
    return o;
}

// La plage de l'image : les quantiles 1 % et 99 % du log de la luminance sur une copie d'au plus 256 pixels de côté
std::pair<float, float> toneRange(const Plane& u)
{
    const size_t f = std::max<size_t>(divCeil(std::max(u.w, u.h), kRangeSide), 1);
    const size_t sw = divCeil(u.w, f), sh = divCeil(u.h, f);
    std::vector<std::pair<double, uint32_t>> sum(sw * sh, {0.0, 0});
    for (size_t y = 0; y < u.h; ++y)
        for (size_t x = 0; x < u.w; ++x) {
            auto& c = sum[(y / f) * sw + x / f];
            c.first += static_cast<double>(u.v[y * u.w + x]);
            c.second += 1;
        }
    std::vector<float> cells;
    for (const auto& c : sum)
        if (c.second > 0) cells.push_back(static_cast<float>(c.first / static_cast<double>(c.second)));
    return {quantile(cells, 0.01f), quantile(cells, 0.99f)};
}

float knot(float t, const Knots& k)
{
    const float x = clampR(t, 0.0f, 1.0f) * static_cast<float>(kKnots - 1);
    const size_t i = std::min(toSize(x), kKnots - 2);
    return k[i] + (k[i + 1] - k[i]) * (x - static_cast<float>(i));
}

float excess(float d, float sigma) { return d - sigma * std::tanh(d / sigma); }

struct TonePass {
    bool highlights;
    float amount;
    Knots k0, k1;
    float sigma, keep;

    float remap(float x, float g, float lo, float span) const
    {
        if (highlights) return x + knot((g - lo) / span, k0) * amount * excess(fmaxR(x - g, 0.0f), sigma);
        const float below = clampR((g - x) / sigma, 0.0f, 1.0f);
        if (below == 0.0f) return x;
        const float w = below * below * (3.0f - 2.0f * below);
        return x + amount * knot((x - lo) / span, k0) * knot((g - lo) / span, k1) * w;
    }

    Plane run(const Plane& u) const
    {
        const auto [lo, hi] = toneRange(u);
        const float span = fmaxR(hi - lo, 1.0f);
        Plane o = llf(u, [&](float x, float g) { return remap(x, g, lo, span); });
        const float shift = quantile(u.v, keep) - quantile(o.v, keep);
        for (float& v : o.v) v = v + shift;
        return o;
    }
};

std::vector<TonePass> tonePasses(float shadows, float highlights)
{
    std::vector<TonePass> passes;
    if (highlights != 0.0f) {
        const float amount = clampR(highlights, -100.0f, 100.0f) / 100.0f;
        passes.push_back({true, amount, amount < 0.0f ? kHighlightsPull : kHighlightsPush, Knots{}, kHighlightsSigma, 0.01f});
    }
    if (shadows != 0.0f) {
        const float amount = clampR(shadows, -100.0f, 100.0f) / 100.0f;
        const float k = amount > 0.0f ? amount : amount * kShadowsDown;
        passes.push_back({false, k, kShadowsOwn, kShadowsAround, kShadowsSigma, 0.99f});
    }
    return passes;
}

float logLuma(const float* q, Encoding enc)
{
    const C3 lin{enc.decode(q[0]), enc.decode(q[1]), enc.decode(q[2])};
    return std::log2(fmaxR(luma(lin), 0.0f) + kLogFloor);
}

// shown : là seulement se pose le changement, mesuré sur toute l'image
void localToneStage(std::vector<float>& px, size_t w, size_t h, float shadows, float highlights, Encoding enc, Rect shown)
{
    const std::vector<TonePass> passes = tonePasses(shadows, highlights);
    if (passes.empty() || w < 2 || h < 2) return;
    Plane full{w, h, std::vector<float>(w * h)};
    forRows(h, w * h, [&](size_t y) {
        for (size_t i = y * w; i < (y + 1) * w; ++i) full.v[i] = logLuma(&px[i * 4], enc);
    });
    const size_t factor = divCeil(std::max(w, h), kWorkSide);
    Plane small;
    if (factor != 1) {
        // Moyennes de blocs factor × factor alignés sur le cadre
        const size_t sw = divCeil(w, factor), sh = divCeil(h, factor);
        small = Plane{sw, sh, std::vector<float>(sw * sh)};
        forRows(sh, w * h, [&](size_t y) {
            for (size_t x = 0; x < sw; ++x) {
                const size_t x0 = x * factor, y0 = y * factor, x1 = std::min(x0 + factor, w), y1 = std::min(y0 + factor, h);
                double s = 0.0;
                for (size_t yy = y0; yy < y1; ++yy)
                    for (size_t xx = x0; xx < x1; ++xx) s += static_cast<double>(full.v[yy * w + xx]);
                small.v[y * sw + x] = static_cast<float>(s / static_cast<double>((x1 - x0) * (y1 - y0)));
            }
        });
    }
    const Plane& working = factor == 1 ? full : small;
    Plane o = working;
    for (const TonePass& pass : passes) o = pass.run(o);
    for (size_t i = 0; i < o.v.size(); ++i) o.v[i] -= working.v[i];
    if (factor == 1) {
        forShown(shown, [&](size_t y, size_t from, size_t to) {
            for (size_t x = from; x < to; ++x) {
                float* q = &px[(y * w + x) * 4];
                const float gain = std::exp2(o.v[y * w + x]);
                for (int c = 0; c < 3; ++c) q[c] = enc.encode(enc.decode(q[c]) * gain);
            }
        });
        return;
    }
    // Le changement ramené à la pleine taille par un filtre guidé rapide sur le log de la luminance
    const size_t sw = working.w, sh = working.h, n = sw * sh;
    const auto mean = [&](const std::vector<float>& v) { return boxMean(v, sw, sh, 2, false); };
    std::vector<float> ud(n), uu(n);
    for (size_t i = 0; i < n; ++i) {
        ud[i] = working.v[i] * o.v[i];
        uu[i] = working.v[i] * working.v[i];
    }
    const std::vector<float> mu = mean(working.v), md = mean(o.v), mud = mean(ud), muu = mean(uu);
    std::vector<float> a(n), b(n);
    for (size_t i = 0; i < n; ++i) {
        a[i] = (mud[i] - mu[i] * md[i]) / (muu[i] - mu[i] * mu[i] + 0.01f);
        b[i] = md[i] - a[i] * mu[i];
    }
    const std::vector<float> slope = mean(a), offset = mean(b);
    const float scaleX = static_cast<float>(sw) / static_cast<float>(w), scaleY = static_cast<float>(sh) / static_cast<float>(h);
    forShown(shown, [&](size_t y, size_t from, size_t to) {
        for (size_t x = from; x < to; ++x) {
            float* q = &px[(y * w + x) * 4];
            const float sx = (static_cast<float>(x) + 0.5f) * scaleX - 0.5f;
            const float sy = (static_cast<float>(y) + 0.5f) * scaleY - 0.5f;
            const float change = bilinear(slope, sw, sh, sx, sy) * full.v[y * w + x] + bilinear(offset, sw, sh, sx, sy);
            const float gain = std::exp2(change);
            for (int c = 0; c < 3; ++c) q[c] = enc.encode(enc.decode(q[c]) * gain);
        }
    });
}

// ---------------------------------------------------------------------------------------------------------------------
// Blancs et Noirs : courbes globales mesurées sur le Filtre Camera Raw de Photoshop 25.4 (whites_blacks.rs)

constexpr size_t kSteps = 33;
constexpr float kWhitesFrom = -100.0f, kBlacksFrom = -100.0f, kRowStep = 10.0f;
constexpr size_t kPointsSide = 256;
constexpr float kPointQuantiles[2] = {0.03f, 0.995f};
constexpr float kWhitesRange[2] = {-100.0f, 270.0f};
constexpr float kBlacksRange[2] = {-100.0f, 100.0f};
constexpr float kPhotoBlacks = 1.2f;
constexpr float kBps[9] = {0.0000f, 0.0200f, 0.0500f, 0.1000f, 0.2000f, 0.3000f, 0.4500f, 0.6000f, 0.8000f};
constexpr float kWps[8] = {0.1000f, 0.2000f, 0.3000f, 0.4500f, 0.6000f, 0.8000f, 0.9000f, 1.0000f};

// Niveaux mesurés
constexpr float kWhites[38][33] = {
    {0.0000f, 0.0298f, 0.0621f, 0.0926f, 0.1226f, 0.1523f, 0.1817f, 0.2107f, 0.2391f, 0.2671f, 0.2946f, 0.3215f, 0.3480f, 0.3738f, 0.3995f, 0.4256f, 0.4517f, 0.4774f, 0.5028f, 0.5278f, 0.5524f, 0.5768f, 0.6008f, 0.6245f, 0.6482f, 0.6717f, 0.6957f, 0.7207f, 0.7483f, 0.7814f, 0.8263f, 0.8949f, 0.9999f},
    {0.0000f, 0.0298f, 0.0621f, 0.0926f, 0.1226f, 0.1523f, 0.1817f, 0.2107f, 0.2392f, 0.2672f, 0.2947f, 0.3217f, 0.3482f, 0.3742f, 0.4000f, 0.4263f, 0.4526f, 0.4785f, 0.5042f, 0.5296f, 0.5548f, 0.5797f, 0.6044f, 0.6291f, 0.6539f, 0.6789f, 0.7046f, 0.7317f, 0.7617f, 0.7969f, 0.8425f, 0.9074f, 0.9999f},
    {0.0000f, 0.0298f, 0.0621f, 0.0926f, 0.1226f, 0.1524f, 0.1818f, 0.2108f, 0.2393f, 0.2673f, 0.2950f, 0.3221f, 0.3487f, 0.3748f, 0.4008f, 0.4274f, 0.4540f, 0.4803f, 0.5064f, 0.5323f, 0.5580f, 0.5837f, 0.6093f, 0.6350f, 0.6610f, 0.6875f, 0.7149f, 0.7438f, 0.7756f, 0.8122f, 0.8576f, 0.9184f, 0.9999f},
    {0.0000f, 0.0298f, 0.0621f, 0.0926f, 0.1226f, 0.1524f, 0.1818f, 0.2109f, 0.2395f, 0.2677f, 0.2954f, 0.3227f, 0.3495f, 0.3759f, 0.4022f, 0.4291f, 0.4561f, 0.4828f, 0.5094f, 0.5360f, 0.5624f, 0.5888f, 0.6154f, 0.6423f, 0.6695f, 0.6973f, 0.7261f, 0.7566f, 0.7897f, 0.8271f, 0.8716f, 0.9280f, 0.9999f},
    {0.0000f, 0.0298f, 0.0621f, 0.0926f, 0.1226f, 0.1525f, 0.1820f, 0.2111f, 0.2398f, 0.2682f, 0.2961f, 0.3237f, 0.3508f, 0.3775f, 0.4042f, 0.4317f, 0.4591f, 0.4864f, 0.5136f, 0.5408f, 0.5680f, 0.5953f, 0.6229f, 0.6508f, 0.6791f, 0.7082f, 0.7382f, 0.7698f, 0.8037f, 0.8412f, 0.8843f, 0.9365f, 0.9999f},
    {0.0000f, 0.0298f, 0.0621f, 0.0927f, 0.1227f, 0.1527f, 0.1822f, 0.2116f, 0.2404f, 0.2690f, 0.2972f, 0.3251f, 0.3527f, 0.3799f, 0.4071f, 0.4351f, 0.4630f, 0.4910f, 0.5189f, 0.5469f, 0.5749f, 0.6031f, 0.6316f, 0.6605f, 0.6899f, 0.7199f, 0.7509f, 0.7832f, 0.8174f, 0.8544f, 0.8958f, 0.9439f, 0.9999f},
    {0.0000f, 0.0298f, 0.0621f, 0.0927f, 0.1229f, 0.1529f, 0.1827f, 0.2122f, 0.2414f, 0.2702f, 0.2989f, 0.3272f, 0.3553f, 0.3831f, 0.4110f, 0.4396f, 0.4682f, 0.4968f, 0.5254f, 0.5542f, 0.5830f, 0.6121f, 0.6414f, 0.6712f, 0.7014f, 0.7322f, 0.7637f, 0.7964f, 0.8305f, 0.8668f, 0.9062f, 0.9503f, 0.9999f},
    {0.0000f, 0.0298f, 0.0622f, 0.0928f, 0.1231f, 0.1534f, 0.1834f, 0.2132f, 0.2427f, 0.2720f, 0.3011f, 0.3300f, 0.3587f, 0.3872f, 0.4160f, 0.4452f, 0.4745f, 0.5038f, 0.5332f, 0.5627f, 0.5923f, 0.6221f, 0.6522f, 0.6826f, 0.7134f, 0.7447f, 0.7765f, 0.8092f, 0.8429f, 0.8781f, 0.9155f, 0.9559f, 1.0000f},
    {0.0000f, 0.0298f, 0.0623f, 0.0930f, 0.1236f, 0.1541f, 0.1844f, 0.2145f, 0.2445f, 0.2744f, 0.3041f, 0.3337f, 0.3632f, 0.3925f, 0.4221f, 0.4520f, 0.4820f, 0.5120f, 0.5421f, 0.5723f, 0.6026f, 0.6330f, 0.6636f, 0.6946f, 0.7257f, 0.7572f, 0.7890f, 0.8214f, 0.8545f, 0.8885f, 0.9237f, 0.9608f, 1.0000f},
    {0.0000f, 0.0298f, 0.0624f, 0.0934f, 0.1242f, 0.1551f, 0.1858f, 0.2164f, 0.2470f, 0.2775f, 0.3080f, 0.3383f, 0.3687f, 0.3989f, 0.4293f, 0.4600f, 0.4906f, 0.5213f, 0.5520f, 0.5827f, 0.6136f, 0.6445f, 0.6755f, 0.7067f, 0.7380f, 0.7694f, 0.8011f, 0.8330f, 0.8652f, 0.8978f, 0.9310f, 0.9651f, 1.0000f},
    {0.0000f, 0.0312f, 0.0625f, 0.0938f, 0.1250f, 0.1562f, 0.1875f, 0.2188f, 0.2500f, 0.2812f, 0.3125f, 0.3438f, 0.3750f, 0.4062f, 0.4375f, 0.4688f, 0.5000f, 0.5312f, 0.5625f, 0.5938f, 0.6250f, 0.6562f, 0.6875f, 0.7188f, 0.7500f, 0.7812f, 0.8125f, 0.8438f, 0.8750f, 0.9062f, 0.9375f, 0.9688f, 1.0000f},
    {0.0000f, 0.0299f, 0.0626f, 0.0940f, 0.1253f, 0.1567f, 0.1881f, 0.2195f, 0.2510f, 0.2825f, 0.3140f, 0.3456f, 0.3772f, 0.4089f, 0.4405f, 0.4720f, 0.5036f, 0.5351f, 0.5667f, 0.5983f, 0.6298f, 0.6613f, 0.6929f, 0.7244f, 0.7559f, 0.7874f, 0.8189f, 0.8503f, 0.8816f, 0.9128f, 0.9438f, 0.9742f, 1.0000f},
    {0.0000f, 0.0299f, 0.0627f, 0.0941f, 0.1257f, 0.1573f, 0.1890f, 0.2208f, 0.2526f, 0.2846f, 0.3167f, 0.3488f, 0.3811f, 0.4134f, 0.4456f, 0.4777f, 0.5098f, 0.5419f, 0.5741f, 0.6062f, 0.6383f, 0.6704f, 0.7025f, 0.7345f, 0.7664f, 0.7983f, 0.8301f, 0.8617f, 0.8931f, 0.9241f, 0.9543f, 0.9829f, 1.0000f},
    {0.0000f, 0.0299f, 0.0628f, 0.0944f, 0.1262f, 0.1582f, 0.1903f, 0.2225f, 0.2550f, 0.2876f, 0.3204f, 0.3534f, 0.3867f, 0.4200f, 0.4529f, 0.4858f, 0.5186f, 0.5516f, 0.5845f, 0.6174f, 0.6502f, 0.6830f, 0.7157f, 0.7482f, 0.7807f, 0.8131f, 0.8451f, 0.8769f, 0.9082f, 0.9385f, 0.9673f, 0.9928f, 1.0000f},
    {0.0000f, 0.0299f, 0.0629f, 0.0948f, 0.1269f, 0.1594f, 0.1920f, 0.2249f, 0.2582f, 0.2917f, 0.3256f, 0.3597f, 0.3942f, 0.4289f, 0.4628f, 0.4966f, 0.5305f, 0.5644f, 0.5983f, 0.6321f, 0.6658f, 0.6994f, 0.7327f, 0.7660f, 0.7989f, 0.8316f, 0.8639f, 0.8956f, 0.9263f, 0.9553f, 0.9815f, 1.0000f, 1.0000f},
    {0.0000f, 0.0299f, 0.0631f, 0.0953f, 0.1280f, 0.1610f, 0.1944f, 0.2282f, 0.2625f, 0.2973f, 0.3325f, 0.3683f, 0.4045f, 0.4407f, 0.4758f, 0.5109f, 0.5460f, 0.5811f, 0.6161f, 0.6510f, 0.6857f, 0.7201f, 0.7541f, 0.7879f, 0.8213f, 0.8543f, 0.8864f, 0.9175f, 0.9468f, 0.9733f, 0.9950f, 1.0000f, 1.0000f},
    {0.0000f, 0.0299f, 0.0633f, 0.0961f, 0.1293f, 0.1632f, 0.1976f, 0.2327f, 0.2684f, 0.3048f, 0.3419f, 0.3798f, 0.4183f, 0.4562f, 0.4928f, 0.5294f, 0.5660f, 0.6024f, 0.6387f, 0.6748f, 0.7104f, 0.7456f, 0.7803f, 0.8145f, 0.8480f, 0.8807f, 0.9121f, 0.9417f, 0.9684f, 0.9907f, 1.0000f, 1.0000f, 1.0000f},
    {0.0000f, 0.0300f, 0.0637f, 0.0971f, 0.1313f, 0.1663f, 0.2020f, 0.2387f, 0.2763f, 0.3149f, 0.3546f, 0.3952f, 0.4365f, 0.4763f, 0.5149f, 0.5532f, 0.5914f, 0.6294f, 0.6670f, 0.7041f, 0.7406f, 0.7763f, 0.8113f, 0.8456f, 0.8788f, 0.9104f, 0.9401f, 0.9667f, 0.9888f, 1.0000f, 1.0000f, 1.0000f, 1.0000f},
    {0.0000f, 0.0300f, 0.0641f, 0.0984f, 0.1338f, 0.1703f, 0.2079f, 0.2468f, 0.2870f, 0.3286f, 0.3717f, 0.4161f, 0.4602f, 0.5024f, 0.5430f, 0.5833f, 0.6232f, 0.6627f, 0.7015f, 0.7394f, 0.7764f, 0.8123f, 0.8472f, 0.8808f, 0.9126f, 0.9420f, 0.9681f, 0.9896f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f},
    {0.0000f, 0.0302f, 0.0647f, 0.1003f, 0.1374f, 0.1760f, 0.2160f, 0.2579f, 0.3016f, 0.3472f, 0.3949f, 0.4436f, 0.4908f, 0.5355f, 0.5784f, 0.6207f, 0.6622f, 0.7029f, 0.7424f, 0.7806f, 0.8176f, 0.8530f, 0.8868f, 0.9185f, 0.9474f, 0.9726f, 0.9926f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f},
    {0.0000f, 0.0304f, 0.0656f, 0.1029f, 0.1423f, 0.1837f, 0.2271f, 0.2731f, 0.3215f, 0.3726f, 0.4262f, 0.4791f, 0.5294f, 0.5769f, 0.6220f, 0.6660f, 0.7086f, 0.7498f, 0.7893f, 0.8272f, 0.8631f, 0.8969f, 0.9281f, 0.9560f, 0.9795f, 0.9967f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f},
    {0.0000f, 0.0305f, 0.0679f, 0.1094f, 0.1509f, 0.1968f, 0.2459f, 0.2956f, 0.3510f, 0.4094f, 0.4680f, 0.5248f, 0.5781f, 0.6278f, 0.6742f, 0.7195f, 0.7624f, 0.8031f, 0.8417f, 0.8779f, 0.9113f, 0.9414f, 0.9675f, 0.9886f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f},
    {0.0000f, 0.0306f, 0.0702f, 0.1160f, 0.1623f, 0.2144f, 0.2709f, 0.3243f, 0.3885f, 0.4556f, 0.5199f, 0.5807f, 0.6369f, 0.6884f, 0.7355f, 0.7799f, 0.8217f, 0.8606f, 0.8964f, 0.9288f, 0.9570f, 0.9803f, 0.9958f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f},
    {0.0000f, 0.0308f, 0.0725f, 0.1225f, 0.1737f, 0.2320f, 0.2960f, 0.3641f, 0.4393f, 0.5133f, 0.5825f, 0.6460f, 0.7032f, 0.7544f, 0.8003f, 0.8426f, 0.8817f, 0.9168f, 0.9475f, 0.9733f, 0.9924f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f},
    {0.0000f, 0.0322f, 0.0751f, 0.1303f, 0.1918f, 0.2594f, 0.3348f, 0.4189f, 0.5044f, 0.5841f, 0.6565f, 0.7208f, 0.7771f, 0.8262f, 0.8692f, 0.9074f, 0.9408f, 0.9686f, 0.9900f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f},
    {0.0000f, 0.0331f, 0.0818f, 0.1482f, 0.2171f, 0.2977f, 0.3892f, 0.4865f, 0.5779f, 0.6602f, 0.7322f, 0.7943f, 0.8470f, 0.8915f, 0.9286f, 0.9600f, 0.9844f, 0.9996f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f},
    {0.0000f, 0.0340f, 0.0884f, 0.1661f, 0.2544f, 0.3540f, 0.4658f, 0.5729f, 0.6681f, 0.7496f, 0.8183f, 0.8748f, 0.9208f, 0.9568f, 0.9832f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f},
    {0.0000f, 0.3356f, 0.5799f, 0.6166f, 0.6166f, 0.6166f, 0.6166f, 0.6624f, 0.7556f, 0.8321f, 0.8935f, 0.9411f, 0.9755f, 0.9970f, 0.9998f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f},
    {0.0000f, 0.5007f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f},
    {0.0000f, 0.1655f, 0.1655f, 0.2972f, 0.4728f, 0.6327f, 0.7616f, 0.8598f, 0.9317f, 0.9790f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f},
    {0.0000f, 0.0457f, 0.1830f, 0.3836f, 0.5790f, 0.7379f, 0.8549f, 0.9360f, 0.9869f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f},
    {0.0000f, 0.0520f, 0.2329f, 0.4864f, 0.6989f, 0.8449f, 0.9403f, 0.9884f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f},
    {0.0000f, 0.0773f, 0.3027f, 0.6040f, 0.8058f, 0.9302f, 0.9930f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f},
    {0.0000f, 0.1454f, 0.4738f, 0.7615f, 0.9074f, 0.9908f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f},
    {0.0000f, 0.0964f, 0.5416f, 0.8589f, 0.9897f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f},
    {0.1538f, 0.1538f, 0.7080f, 0.9596f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f},
    {0.8439f, 0.8439f, 0.8439f, 0.9993f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f},
    {0.9228f, 0.9228f, 0.9228f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f, 1.0000f},
};
constexpr float kBlacks[21][33] = {
    {0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0290f, 0.0572f, 0.0879f, 0.1222f, 0.1580f, 0.1935f, 0.2287f, 0.2636f, 0.2988f, 0.3355f, 0.3741f, 0.4151f, 0.4571f, 0.4990f, 0.5406f, 0.5818f, 0.6226f, 0.6631f, 0.7031f, 0.7424f, 0.7811f, 0.8192f, 0.8568f, 0.8937f, 0.9300f, 0.9655f, 1.0000f},
    {0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0015f, 0.0363f, 0.0640f, 0.0956f, 0.1300f, 0.1651f, 0.2000f, 0.2345f, 0.2686f, 0.3026f, 0.3369f, 0.3727f, 0.4105f, 0.4495f, 0.4885f, 0.5272f, 0.5657f, 0.6039f, 0.6419f, 0.6796f, 0.7169f, 0.7538f, 0.7903f, 0.8264f, 0.8621f, 0.8974f, 0.9322f, 0.9664f, 1.0000f},
    {0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0346f, 0.0625f, 0.0934f, 0.1271f, 0.1616f, 0.1959f, 0.2298f, 0.2635f, 0.2969f, 0.3301f, 0.3638f, 0.3990f, 0.4357f, 0.4727f, 0.5094f, 0.5460f, 0.5824f, 0.6187f, 0.6547f, 0.6906f, 0.7262f, 0.7615f, 0.7965f, 0.8313f, 0.8657f, 0.8998f, 0.9336f, 0.9671f, 1.0000f},
    {0.0000f, 0.0000f, 0.0000f, 0.0235f, 0.0554f, 0.0850f, 0.1175f, 0.1514f, 0.1852f, 0.2187f, 0.2519f, 0.2849f, 0.3178f, 0.3505f, 0.3837f, 0.4183f, 0.4537f, 0.4891f, 0.5243f, 0.5594f, 0.5944f, 0.6292f, 0.6639f, 0.6985f, 0.7329f, 0.7671f, 0.8010f, 0.8347f, 0.8683f, 0.9016f, 0.9347f, 0.9676f, 1.0000f},
    {0.0000f, 0.0000f, 0.0020f, 0.0438f, 0.0724f, 0.1035f, 0.1365f, 0.1699f, 0.2030f, 0.2359f, 0.2686f, 0.3011f, 0.3336f, 0.3659f, 0.3986f, 0.4327f, 0.4669f, 0.5011f, 0.5352f, 0.5692f, 0.6031f, 0.6369f, 0.6706f, 0.7043f, 0.7378f, 0.7711f, 0.8043f, 0.8373f, 0.8702f, 0.9029f, 0.9355f, 0.9679f, 1.0000f},
    {0.0000f, 0.0000f, 0.0230f, 0.0567f, 0.0865f, 0.1182f, 0.1510f, 0.1839f, 0.2164f, 0.2489f, 0.2812f, 0.3133f, 0.3455f, 0.3775f, 0.4100f, 0.4433f, 0.4767f, 0.5100f, 0.5433f, 0.5765f, 0.6096f, 0.6426f, 0.6756f, 0.7086f, 0.7414f, 0.7741f, 0.8067f, 0.8392f, 0.8716f, 0.9039f, 0.9361f, 0.9682f, 1.0000f},
    {0.0000f, 0.0000f, 0.0368f, 0.0670f, 0.0976f, 0.1294f, 0.1619f, 0.1943f, 0.2265f, 0.2586f, 0.2906f, 0.3225f, 0.3544f, 0.3862f, 0.4184f, 0.4512f, 0.4839f, 0.5166f, 0.5492f, 0.5818f, 0.6144f, 0.6469f, 0.6793f, 0.7117f, 0.7441f, 0.7763f, 0.8085f, 0.8406f, 0.8727f, 0.9046f, 0.9365f, 0.9683f, 1.0000f},
    {0.0000f, 0.0000f, 0.0444f, 0.0749f, 0.1058f, 0.1377f, 0.1699f, 0.2020f, 0.2339f, 0.2657f, 0.2975f, 0.3292f, 0.3609f, 0.3926f, 0.4245f, 0.4568f, 0.4891f, 0.5213f, 0.5535f, 0.5857f, 0.6179f, 0.6499f, 0.6820f, 0.7140f, 0.7460f, 0.7779f, 0.8098f, 0.8416f, 0.8734f, 0.9052f, 0.9368f, 0.9685f, 1.0000f},
    {0.0000f, 0.0086f, 0.0511f, 0.0817f, 0.1128f, 0.1445f, 0.1763f, 0.2080f, 0.2397f, 0.2713f, 0.3029f, 0.3344f, 0.3660f, 0.3975f, 0.4292f, 0.4611f, 0.4930f, 0.5249f, 0.5567f, 0.5886f, 0.6204f, 0.6522f, 0.6839f, 0.7157f, 0.7475f, 0.7791f, 0.8108f, 0.8424f, 0.8740f, 0.9056f, 0.9371f, 0.9686f, 1.0000f},
    {0.0000f, 0.0198f, 0.0564f, 0.0874f, 0.1186f, 0.1501f, 0.1817f, 0.2133f, 0.2447f, 0.2762f, 0.3076f, 0.3390f, 0.3705f, 0.4018f, 0.4333f, 0.4649f, 0.4965f, 0.5281f, 0.5597f, 0.5912f, 0.6227f, 0.6543f, 0.6858f, 0.7173f, 0.7488f, 0.7802f, 0.8117f, 0.8431f, 0.8745f, 0.9059f, 0.9373f, 0.9686f, 1.0000f},
    {0.0000f, 0.0312f, 0.0625f, 0.0938f, 0.1250f, 0.1562f, 0.1875f, 0.2188f, 0.2500f, 0.2812f, 0.3125f, 0.3438f, 0.3750f, 0.4062f, 0.4375f, 0.4688f, 0.5000f, 0.5312f, 0.5625f, 0.5938f, 0.6250f, 0.6562f, 0.6875f, 0.7188f, 0.7500f, 0.7812f, 0.8125f, 0.8438f, 0.8750f, 0.9062f, 0.9375f, 0.9688f, 1.0000f},
    {0.0000f, 0.0313f, 0.0650f, 0.0979f, 0.1303f, 0.1624f, 0.1942f, 0.2260f, 0.2576f, 0.2891f, 0.3206f, 0.3520f, 0.3833f, 0.4146f, 0.4455f, 0.4763f, 0.5070f, 0.5378f, 0.5684f, 0.5991f, 0.6298f, 0.6605f, 0.6912f, 0.7219f, 0.7526f, 0.7833f, 0.8141f, 0.8450f, 0.8758f, 0.9067f, 0.9377f, 0.9688f, 1.0000f},
    {0.0000f, 0.0326f, 0.0677f, 0.1022f, 0.1357f, 0.1686f, 0.2010f, 0.2332f, 0.2652f, 0.2969f, 0.3286f, 0.3601f, 0.3915f, 0.4227f, 0.4532f, 0.4835f, 0.5138f, 0.5440f, 0.5741f, 0.6042f, 0.6344f, 0.6645f, 0.6946f, 0.7248f, 0.7550f, 0.7853f, 0.8156f, 0.8461f, 0.8766f, 0.9072f, 0.9380f, 0.9689f, 1.0000f},
    {0.0000f, 0.0341f, 0.0706f, 0.1066f, 0.1413f, 0.1749f, 0.2079f, 0.2405f, 0.2728f, 0.3048f, 0.3366f, 0.3682f, 0.3996f, 0.4307f, 0.4608f, 0.4906f, 0.5203f, 0.5500f, 0.5796f, 0.6092f, 0.6387f, 0.6683f, 0.6979f, 0.7276f, 0.7573f, 0.7871f, 0.8170f, 0.8472f, 0.8773f, 0.9077f, 0.9382f, 0.9690f, 1.0000f},
    {0.0000f, 0.0354f, 0.0736f, 0.1113f, 0.1472f, 0.1814f, 0.2149f, 0.2479f, 0.2805f, 0.3127f, 0.3446f, 0.3763f, 0.4077f, 0.4385f, 0.4681f, 0.4974f, 0.5267f, 0.5558f, 0.5849f, 0.6139f, 0.6429f, 0.6720f, 0.7011f, 0.7303f, 0.7595f, 0.7889f, 0.8184f, 0.8481f, 0.8780f, 0.9081f, 0.9384f, 0.9690f, 1.0000f},
    {0.0000f, 0.0368f, 0.0768f, 0.1162f, 0.1531f, 0.1881f, 0.2221f, 0.2554f, 0.2882f, 0.3206f, 0.3527f, 0.3843f, 0.4158f, 0.4461f, 0.4753f, 0.5041f, 0.5328f, 0.5615f, 0.5900f, 0.6185f, 0.6470f, 0.6755f, 0.7041f, 0.7328f, 0.7616f, 0.7906f, 0.8197f, 0.8491f, 0.8787f, 0.9085f, 0.9386f, 0.9691f, 1.0000f},
    {0.0000f, 0.0381f, 0.0802f, 0.1214f, 0.1593f, 0.1949f, 0.2293f, 0.2630f, 0.2961f, 0.3286f, 0.3607f, 0.3924f, 0.4236f, 0.4536f, 0.4823f, 0.5106f, 0.5388f, 0.5669f, 0.5949f, 0.6229f, 0.6509f, 0.6789f, 0.7070f, 0.7352f, 0.7636f, 0.7922f, 0.8209f, 0.8500f, 0.8793f, 0.9089f, 0.9388f, 0.9691f, 1.0000f},
    {0.0000f, 0.0394f, 0.0837f, 0.1267f, 0.1656f, 0.2018f, 0.2367f, 0.2707f, 0.3039f, 0.3365f, 0.3686f, 0.4003f, 0.4314f, 0.4608f, 0.4890f, 0.5168f, 0.5445f, 0.5721f, 0.5996f, 0.6271f, 0.6546f, 0.6822f, 0.7098f, 0.7375f, 0.7655f, 0.7937f, 0.8221f, 0.8509f, 0.8799f, 0.9092f, 0.9390f, 0.9692f, 1.0000f},
    {0.0000f, 0.0407f, 0.0875f, 0.1322f, 0.1720f, 0.2088f, 0.2441f, 0.2784f, 0.3118f, 0.3444f, 0.3765f, 0.4082f, 0.4389f, 0.4679f, 0.4955f, 0.5229f, 0.5501f, 0.5771f, 0.6042f, 0.6312f, 0.6582f, 0.6853f, 0.7124f, 0.7398f, 0.7673f, 0.7952f, 0.8233f, 0.8517f, 0.8804f, 0.9096f, 0.9391f, 0.9692f, 1.0000f},
    {0.0000f, 0.0421f, 0.0915f, 0.1379f, 0.1786f, 0.2160f, 0.2516f, 0.2861f, 0.3196f, 0.3523f, 0.3844f, 0.4159f, 0.4462f, 0.4747f, 0.5019f, 0.5287f, 0.5554f, 0.5820f, 0.6085f, 0.6351f, 0.6616f, 0.6882f, 0.7149f, 0.7419f, 0.7690f, 0.7965f, 0.8243f, 0.8524f, 0.8810f, 0.9099f, 0.9393f, 0.9693f, 1.0000f},
    {0.0000f, 0.0436f, 0.0957f, 0.1438f, 0.1853f, 0.2232f, 0.2592f, 0.2938f, 0.3274f, 0.3601f, 0.3922f, 0.4235f, 0.4533f, 0.4813f, 0.5080f, 0.5343f, 0.5605f, 0.5866f, 0.6127f, 0.6387f, 0.6648f, 0.6910f, 0.7173f, 0.7439f, 0.7707f, 0.7978f, 0.8253f, 0.8532f, 0.8815f, 0.9102f, 0.9394f, 0.9693f, 1.0000f},
};
constexpr float kAdaptWhites[9][8] = {
    {1.7750f, 2.3875f, 2.4000f, 2.1625f, 1.9438f, 1.6125f, 1.3875f, 1.0000f},
    {1.8125f, 2.5250f, 2.3937f, 2.1688f, 1.9375f, 1.6062f, 1.3938f, 0.9875f},
    {2.7000f, 2.4688f, 2.2750f, 2.0688f, 1.8875f, 1.6000f, 1.3875f, 0.9938f},
    {2.3250f, 2.3250f, 2.1875f, 1.9750f, 1.7937f, 1.5188f, 1.3250f, 1.0437f},
    {2.0187f, 2.0187f, 2.0187f, 1.8625f, 1.7063f, 1.4062f, 1.2250f, 0.9250f},
    {1.7500f, 1.7500f, 1.7500f, 1.7500f, 1.6438f, 1.3562f, 1.1687f, 0.8625f},
    {1.4937f, 1.4937f, 1.4937f, 1.4937f, 1.4937f, 1.2875f, 1.1000f, 0.7875f},
    {1.1687f, 1.1687f, 1.1687f, 1.1687f, 1.1687f, 1.1687f, 1.0375f, 0.7562f},
    {0.8250f, 0.8250f, 0.8250f, 0.8250f, 0.8250f, 0.8250f, 0.8250f, 0.7562f},
};
constexpr float kAdaptBlacks[9][8] = {
    {0.9938f, 0.9812f, 1.0000f, 1.0125f, 0.9563f, 0.9688f, 1.0437f, 1.0000f},
    {1.0437f, 1.0250f, 1.0125f, 1.0000f, 1.0000f, 1.0375f, 1.0000f, 0.9938f},
    {1.2312f, 1.2063f, 1.1875f, 1.1625f, 1.1438f, 1.1438f, 1.1375f, 1.1250f},
    {1.2500f, 1.2500f, 1.2312f, 1.2125f, 1.2125f, 1.2375f, 1.2375f, 1.2375f},
    {1.1750f, 1.1750f, 1.1750f, 1.1750f, 1.2063f, 1.2688f, 1.3125f, 1.3375f},
    {1.1812f, 1.1812f, 1.1812f, 1.1812f, 1.2125f, 1.2812f, 1.3313f, 1.4125f},
    {1.2375f, 1.2375f, 1.2375f, 1.2375f, 1.2375f, 1.3062f, 1.3562f, 1.4375f},
    {1.3250f, 1.3250f, 1.3250f, 1.3250f, 1.3250f, 1.3250f, 1.3687f, 1.4500f},
    {1.3938f, 1.3938f, 1.3938f, 1.3938f, 1.3938f, 1.3938f, 1.3938f, 1.4312f},
};

// Une courbe à une quantité interne fractionnaire x, au niveau de gris v (interpolées toutes deux)
template <size_t Rows> float wbCurve(const float (&rows)[Rows][kSteps], float from, float x, float v)
{
    if (v >= 1.0f) return 1.0f;
    const float r = clampR((x - from) / kRowStep, 0.0f, static_cast<float>(Rows - 1));
    const size_t i = std::min(toSize(r), Rows - 2);
    const float t = r - static_cast<float>(i);
    const auto at = [&](const float (&row)[kSteps]) {
        const float p = fmaxR(v, 0.0f) * static_cast<float>(kSteps - 1);
        const size_t j = std::min(toSize(p), kSteps - 2);
        const float s = p - static_cast<float>(j);
        return row[j] + (row[j + 1] - row[j]) * s;
    };
    return at(rows[i]) * (1.0f - t) + at(rows[i + 1]) * t;
}

float whitesCurve(float v, float x) { return wbCurve(kWhites, kWhitesFrom, x, v); }
float blacksCurve(float v, float x) { return wbCurve(kBlacks, kBlacksFrom, x, v); }

float adapt(const float (&table)[9][8], float bp, float wp)
{
    const auto idx = [](const float* grid, size_t len, float v) {
        v = clampR(v, grid[0], grid[len - 1]);
        size_t i = len - 2;
        for (size_t k = 0; k + 1 < len; ++k)
            if (v <= grid[k + 1]) {
                i = k;
                break;
            }
        return std::pair<size_t, float>{i, (v - grid[i]) / (grid[i + 1] - grid[i])};
    };
    const auto [i, s] = idx(kBps, 9, bp);
    const auto [j, t] = idx(kWps, 8, wp);
    const auto row = [&](size_t r) { return table[r][j] * (1.0f - t) + table[r][j + 1] * t; };
    return row(i) * (1.0f - s) + row(i + 1) * s;
}

std::pair<float, float> wbAmounts(float whites, float blacks, float bp, float wp)
{
    const float w = whites > 0.0f ? whites * adapt(kAdaptWhites, bp, wp) : whites;
    const float b = blacks < 0.0f ? blacks * fmaxR(adapt(kAdaptBlacks, bp, wp), kPhotoBlacks) : blacks;
    return {clampR(w, kWhitesRange[0], kWhitesRange[1]), clampR(b, kBlacksRange[0], kBlacksRange[1])};
}

void whitesBlacksStage(std::vector<float>& px, size_t width, Rect shown, float w, float b, Encoding enc)
{
    if (w == 0.0f && b == 0.0f) return;
    const auto grey = [&](float v) {
        v = w != 0.0f ? whitesCurve(v, w) : v;
        return b != 0.0f ? blacksCurve(v, b) : v;
    };
    const bool perChannel = w > 0.0f || b < 0.0f;
    forShown(shown, [&](size_t y, size_t from, size_t to) {
        for (size_t x = from; x < to; ++x) {
            float* q = &px[(y * width + x) * 4];
            const C3 lin{enc.decode(q[0]), enc.decode(q[1]), enc.decode(q[2])};
            if (perChannel) {
                for (int c = 0; c < 3; ++c) {
                    const float over = fmaxR(lin[c] - 1.0f, 0.0f);
                    q[c] = enc.encode(srgbToLinear(grey(linearToSrgb(fminR(lin[c], 1.0f)))) + over);
                }
            } else {
                const float yl = fmaxR(luma(lin), 0.0f);
                if (yl <= 1e-7f) continue;
                const float y2 = srgbToLinear(grey(linearToSrgb(fminR(yl, 1.0f)))) + fmaxR(yl - 1.0f, 0.0f);
                const float k = y2 / yl;
                for (int c = 0; c < 3; ++c) q[c] = enc.encode(lin[c] * k);
            }
        }
    });
}

// Les points noir et blanc de l'image en niveaux sRVB : 3e centile de la luminance et 99,5e du canal le plus clair, sur
// une copie d'au plus 256 pixels de côté
std::pair<float, float> luminancePoints(const std::vector<float>& px, size_t w, size_t h, Encoding enc)
{
    const size_t f = std::max<size_t>(divCeil(std::max(w, h), kPointsSide), 1);
    const size_t sw = divCeil(w, f), sh = divCeil(h, f);
    std::vector<std::array<double, 4>> sum(sw * sh, std::array<double, 4>{0.0, 0.0, 0.0, 0.0});
    for (size_t y = 0; y < h; ++y)
        for (size_t x = 0; x < w; ++x) {
            const float* q = &px[(y * w + x) * 4];
            auto& s = sum[(y / f) * sw + x / f];
            for (int c = 0; c < 3; ++c) s[c] += static_cast<double>(clampR(enc.decode(q[c]), 0.0f, 1.0f));
            s[3] += 1.0;
        }
    std::vector<float> lum, bright;
    for (const auto& s : sum) {
        if (!(s[3] > 0.0)) continue;
        const C3 c{static_cast<float>(s[0] / s[3]), static_cast<float>(s[1] / s[3]), static_cast<float>(s[2] / s[3])};
        lum.push_back(luma(c));
        bright.push_back(fmaxR(fmaxR(c[0], c[1]), c[2]));
    }
    if (lum.empty()) return {0.0f, 1.0f};
    const auto pct = [](std::vector<float> v, float q) {
        std::stable_sort(v.begin(), v.end(), totalLess);
        return v[quantileRank(v.size(), q)];
    };
    return {linearToSrgb(pct(lum, kPointQuantiles[0])), linearToSrgb(pct(bright, kPointQuantiles[1]))};
}

// ---------------------------------------------------------------------------------------------------------------------
// Tons : Clarté, Texture et Contraste sur la luminance, la couleur gardée

void tonePixel(float* q, float l0, float lc, float lv, float kCon)
{
    if (kCon != 0.0f) {
        const float tau = 2.0f * std::numbers::pi_v<float>;
        const float xx = clampR(lv, 0.0f, 1.0f);
        lv += -kCon * std::sin(tau * xx) / tau;
    }
    lv = fmaxR(lv, 0.0f) + (l0 - lc);
    const float ratio = l0 > 1e-5f ? lv / l0 : 1.0f;
    for (int c = 0; c < 3; ++c) q[c] = l0 > 1e-5f ? q[c] * ratio : q[c] + (lv - l0);
}

void midtonesStage(std::vector<float>& px, size_t w, size_t h, const CameraRaw& p, const CrInputs& in)
{
    if (p.contrast == 0.0f && p.texture == 0.0f && p.clarity == 0.0f) return;
    const size_t n = w * h;
    std::vector<float> l(n), lc(n);
    for (size_t i = 0; i < n; ++i) {
        l[i] = fmaxR(luma(&px[i * 4]), 0.0f);
        lc[i] = fminR(l[i], 1.0f);
    }
    const std::optional<Clarity> clarity = Clarity::make(p, in, w, h);
    const std::optional<Texture> texture = Texture::make(p, in, w, h);
    std::vector<float> clar, tex;
    if (clarity) clar = guidedFast(lc, lc, w, h, clarity->radius, kClarityEps);
    if (texture) tex = boxMeans(lc, w, h, texture->radii, true);
    const float kCon = p.contrast / 100.0f * 0.6f;
    forRows(h, n, [&](size_t y) {
        for (size_t x = 0; x < w; ++x) {
            const size_t i = y * w + x;
            float lv = lc[i];
            if (clarity) {
                const float t = 2.0f * clampR(lv, 0.0f, 1.0f) - 1.0f;
                const float mw = 1.0f - t * t;
                lv += clarity->amount * (lc[i] - clar[i]) * mw;
            }
            if (texture) lv += texture->amount * clampR(lc[i] - tex[i], -kTextureLimit, kTextureLimit);
            tonePixel(&px[i * 4], l[i], lc[i], lv, kCon);
        }
    });
}

// ---------------------------------------------------------------------------------------------------------------------
// Détail

void detailStage(std::vector<float>& px, size_t w, size_t h, const Detail& d)
{
    const size_t n = w * h;
    std::vector<float> y(n), cb(n), cr(n);
    for (size_t i = 0; i < n; ++i) y[i] = luma(&px[i * 4]);
    std::vector<float> smooth;
    if (d.luminance) smooth = guided(y, y, w, h, d.luminance->radius, d.luminance->eps, true);
    for (size_t i = 0; i < n; ++i) {
        cb[i] = px[i * 4 + 2] - y[i];
        cr[i] = px[i * 4] - y[i];
    }
    if (d.luminance) {
        const float keep = d.luminance->keep;
        for (size_t i = 0; i < n; ++i) y[i] = smooth[i] + (y[i] - smooth[i]) * keep;
    }
    if (d.color) {
        const std::vector<float> bcb = boxMeans(cb, w, h, d.color->radii, true), bcr = boxMeans(cr, w, h, d.color->radii, true);
        for (size_t i = 0; i < n; ++i) {
            cb[i] = bcb[i] + (cb[i] - bcb[i]) * d.color->keep;
            cr[i] = bcr[i] + (cr[i] - bcr[i]) * d.color->keep;
        }
    }
    if (d.sharpen) {
        const Sharpen& s = *d.sharpen;
        const std::vector<float> blur = boxMeans(y, w, h, s.radii, true);
        // Masquage : un masque des contours d'après le gradient d'une luminance lissée
        std::vector<float> mask;
        if (s.masked) {
            const std::vector<float> sm = boxMeans(y, w, h, s.maskRadii, true);
            mask.resize(n);
            for (size_t i = 0; i < n; ++i) {
                const size_t x = i % w, yy = i / w;
                const float gx = sm[yy * w + std::min(x + 1, w - 1)] - sm[yy * w + satSub(x, 1)];
                const float gy = sm[std::min(yy + 1, h - 1) * w + x] - sm[satSub(yy, 1) * w + x];
                mask[i] = smoothstep(s.maskEdges[0], s.maskEdges[1], std::hypot(gx, gy));
            }
        }
        for (size_t i = 0; i < n; ++i) {
            // Un Détail faible amortit les grandes différences (celles qui font des halos)
            const float hp = clampR(y[i] - blur[i], -s.limit, s.limit) * s.scale;
            const float m = s.masked ? mask[i] : 1.0f;
            y[i] += s.amount * hp * m;
        }
    }
    for (size_t i = 0; i < n; ++i) {
        const float l = y[i], b = cb[i], r = cr[i];
        const float rr = r + l, bb = b + l;
        const float g = (l - 0.2126f * rr - 0.0722f * bb) / 0.7152f;
        px[i * 4] = rr;
        px[i * 4 + 1] = g;
        px[i * 4 + 2] = bb;
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Effets : vignetage après recadrage et grain

void vignetteStage(std::vector<float>& px, size_t w, size_t h, const CameraRaw& p)
{
    const float mid = clampR(p.vignetteMidpoint, 0.0f, 100.0f) / 100.0f;
    const float feather = clampR(p.vignetteFeather, 0.0f, 100.0f) / 100.0f;
    const float round = clampR(p.vignetteRoundness, -100.0f, 100.0f) / 100.0f;
    const float cx = static_cast<float>(w) / 2.0f, cy = static_cast<float>(h) / 2.0f;
    // Rondeur : 0 suit les proportions du cadre, +1 un cercle, -1 un rectangle arrondi
    float ax = cx, ay = cy;
    if (round >= 0.0f) {
        const float r = fminR(cx, cy) + (fmaxR(cx, cy) - fminR(cx, cy)) * (1.0f - round);
        ax = cx >= cy ? r : cx;
        ay = cy > cx ? r : cy;
    }
    const float inner = 1.0f - mid * 0.8f;
    const float amt = p.vignetteAmount / 100.0f;
    const float hl = clampR(p.vignetteHighlights, 0.0f, 100.0f) / 100.0f;
    const CrVignetteStyle style = p.vignetteStyle;
    const float pw = 2.0f + fmaxR(-round, 0.0f) * 6.0f;
    const float edge0 = inner - feather * 0.5f * inner, edge1 = inner + feather * 0.5f * (1.4f - inner) + 0.02f;
    forRows(h, w * h, [&](size_t y) {
        for (size_t x = 0; x < w; ++x) {
            float* q = &px[(y * w + x) * 4];
            const float dx = std::fabs((static_cast<float>(x) + 0.5f - cx) / ax), dy = std::fabs((static_cast<float>(y) + 0.5f - cy) / ay);
            const float r = std::pow(std::pow(dx, pw) + std::pow(dy, pw), 1.0f / pw);
            const float m = smoothstep(edge0, edge1, r);
            if (m <= 0.0f) continue;
            const float l = clampR(luma(q), 0.0f, 1.0f);
            if (style == CrVignetteStyle::PaintOverlay) {
                const float target = amt < 0.0f ? 0.0f : 1.0f;
                const float k = m * std::fabs(amt);
                for (int c = 0; c < 3; ++c) q[c] += (target - q[c]) * k;
            } else {
                float k = std::pow(2.0f, amt * 2.0f * m);
                if (amt < 0.0f && hl > 0.0f) {
                    // Tons clairs : les zones claires percent un vignetage qui assombrit
                    const float protect = smoothstep(0.6f, 1.0f, l) * hl;
                    k += (1.0f - k) * protect;
                }
                if (style == CrVignetteStyle::ColorPriority) {
                    const float nl = l * k;
                    for (int c = 0; c < 3; ++c) q[c] += nl - l;
                } else {
                    for (int c = 0; c < 3; ++c) q[c] *= k;
                }
            }
        }
    });
}

constexpr float kGrainFineOctave = 2.3f;

struct Grain {
    float cell, roughness, amount;
    uint64_t seed;
    float scale;
    float coordinate(int64_t at) const { return static_cast<float>(at) * scale / cell; }
};

float valueNoise(float x, float y, uint64_t seed)
{
    const float xi = std::floor(x), yi = std::floor(y);
    const float tx = x - xi, ty = y - yi;
    const float sx = tx * tx * (3.0f - 2.0f * tx), sy = ty * ty * (3.0f - 2.0f * ty);
    const int64_t ix = toI64(xi), iy = toI64(yi);
    const auto hh = [&](int64_t dx, int64_t dy) {
        return hash01(static_cast<int64_t>(static_cast<uint64_t>(ix) + static_cast<uint64_t>(dx)),
                      static_cast<int64_t>(static_cast<uint64_t>(iy) + static_cast<uint64_t>(dy)), seed);
    };
    const float top = hh(0, 0) + (hh(1, 0) - hh(0, 0)) * sx;
    const float bot = hh(0, 1) + (hh(1, 1) - hh(0, 1)) * sx;
    return top + (bot - top) * sy;
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------------
// Les réglages

std::string crValidateCurve(const std::vector<std::array<float, 2>>& points)
{
    if (points.size() == 1) return "une courbe non vide demande au moins deux points";
    if (points.size() > 16) return "au plus 16 points de courbe";
    for (const auto& p : points)
        for (float v : p)
            if (!std::isfinite(v) || v < 0.0f || v > 255.0f) return "les coordonnées de la courbe doivent être finies et de 0 à 255";
    for (size_t i = 1; i < points.size(); ++i)
        if (points[i][0] - points[i - 1][0] < 1.0f) return "les entrées de la courbe doivent croître d'au moins un niveau";
    return {};
}

std::string CameraRaw::validate() const
{
    const std::pair<const char*, const std::vector<std::array<float, 2>>*> curves[] = {
        {"pointCurve", &pointCurve}, {"pointCurveRed", &pointCurveRed}, {"pointCurveGreen", &pointCurveGreen}, {"pointCurveBlue", &pointCurveBlue}};
    for (const auto& [name, curve] : curves) {
        const std::string e = crValidateCurve(*curve);
        if (!e.empty()) return std::string(name) + " : " + e;
    }
    return {};
}

bool CameraRaw::isIdentity() const
{
    const bool wb = temperature == 0 && tint == 0 && exposure == 0;
    const bool tone = contrast == 0 && highlights == 0 && shadows == 0 && texture == 0 && clarity == 0 && whites == 0 && blacks == 0;
    return wb && calibrationNeutral(*this) && tone && dehaze == 0 && vibrance == 0 && saturation == 0 && curvesNeutral(*this)
           && hslNeutral(*this) && gradeNeutral(*this) && sharpenAmount == 0 && noiseLuminance == 0 && noiseColor == 0 && grainAmount == 0
           && vignetteAmount == 0;
}

std::array<float, 3> cameraRawWhiteBalanceGains(float temperature, float tint)
{
    const float t = temperature / 100.0f, tn = tint / 100.0f;
    return {1.0f + 0.35f * t, 1.0f - 0.25f * tn, 1.0f - 0.35f * t};
}

void cameraRawAutoTone(const std::vector<float>& px, CameraRaw& p)
{
    const size_t count = px.size() / 4;
    if (count == 0) return;
    std::vector<float> lum(count);
    for (size_t i = 0; i < count; ++i) lum[i] = clampR(luma(&px[i * 4]), 0.0f, 1.0f);
    std::stable_sort(lum.begin(), lum.end(), totalLess);
    const auto at = [&](float f) { return lum[toSize(std::round(static_cast<float>(lum.size() - 1) * f))]; };
    const float black = at(0.001f), shadow = at(0.1f), median = at(0.5f), light = at(0.9f), white = at(0.999f);
    // Exposition : la médiane vers le gris moyen, amortie pour ne pas y forcer les scènes plates
    const float medianLin = fmaxR(srgbToLinear(median), 1e-4f);
    p.exposure = clampR(0.6f * std::log2(0.18f / medianLin), -2.0f, 2.0f);
    // Noirs et Blancs amènent les extrémités aux bords
    p.blacks = clampR((0.04f - black) * 400.0f, -40.0f, 40.0f);
    p.whites = clampR((0.96f - white) * 300.0f, -40.0f, 40.0f);
    p.shadows = clampR((0.25f - shadow) * 200.0f, 0.0f, 50.0f);
    p.highlights = clampR((light - 0.85f) * -300.0f, -50.0f, 0.0f);
    const float spread = fmaxR(light - shadow, 0.0f);
    p.contrast = clampR((0.6f - spread) * 60.0f, 0.0f, 25.0f);
    // Affichés comme Camera Raw : l'exposition au centième, les autres entiers
    p.exposure = std::round(p.exposure * 100.0f) / 100.0f;
    for (float* v : {&p.blacks, &p.whites, &p.shadows, &p.highlights, &p.contrast}) *v = std::round(*v);
}

std::pair<CameraRaw, CameraRaw> cameraRawSplit(const CameraRaw& p)
{
    CameraRaw tone, rest = p;
    const auto move = [&](auto... field) { (std::swap(tone.*field, rest.*field), ...); };
    move(&CameraRaw::temperature, &CameraRaw::tint, &CameraRaw::exposure, &CameraRaw::shadowTint, &CameraRaw::calibrationHue, &CameraRaw::calibrationSat,
         &CameraRaw::dehaze, &CameraRaw::highlights, &CameraRaw::shadows, &CameraRaw::contrast, &CameraRaw::texture, &CameraRaw::clarity,
         &CameraRaw::whites, &CameraRaw::blacks);
    return {tone, rest};
}

void cameraRawDevelop(std::vector<float>& px, int width, int height, const CameraRaw& p, const CrInputs& in, bool floatDoc)
{
    if (width <= 0 || height <= 0) return;
    const auto w = static_cast<size_t>(width), h = static_cast<size_t>(height);
    if (px.size() < w * h * 4 || p.isIdentity()) return;
    if (in.raw && hasRawTone(p)) {
        rawTone(px, width, height, p, in.rawCurve.get());
        CrInputs rest = in;
        rest.raw = false;
        return cameraRawDevelop(px, width, height, withoutRawTone(p), rest, floatDoc);
    }
    std::optional<Grain> grain;
    if (p.grainAmount > 0.0f) {
        grain = Grain{1.0f + p.grainSize / 25.0f, p.grainRoughness / 100.0f, p.grainAmount / 100.0f * 0.12f, uint64_t{in.seed},
                      1.0f / clampR(in.pixelScale, 0.01f, 1.0f)};
        // L'octave fine va le plus loin de zéro : ses coordonnées doivent tenir dans un i64
        for (size_t end : {w, h}) {
            const float far = grain->coordinate(end - 1) * kGrainFineOctave;
            if (!(far >= -9223372036854775808.0f && far < 9223372036854775808.0f)) return;
        }
    }
    const Encoding enc = Encoding::of(in.encodingGamma);
    // 1. Balance des blancs et exposition en lumière linéaire
    if (const auto g = gains(p)) forRows(h, w * h, [&](size_t y) {
            for (size_t x = 0; x < w; ++x) balance(&px[(y * w + x) * 4], *g);
        });
    // 1b. Calibrage : primaires tournées et plus pures ou plus grises, ombres teintées, en lumière linéaire
    if (const auto cal = Calibration::make(p)) forRows(h, w * h, [&](size_t y) {
            for (size_t x = 0; x < w; ++x) cal->apply(&px[(y * w + x) * 4]);
        });
    // 2. Correction du voile
    if (const auto d = Dehaze::make(p, w, h)) dehazeStage(px, w, h, *d);
    // Le Détail, à la fin, lit autour de chaque pixel ; les tons mesurés après Tons clairs et Ombres veulent toute l'image
    const Rect all{0, 0, width, height}, shown = in.shown.empty() || Detail::make(p, in) ? all : in.shown.intersected(all);
    const bool measured = p.whites != 0.0f || p.blacks != 0.0f || p.clarity != 0.0f || p.texture != 0.0f;
    // 3. Tons clairs et Ombres (filtre laplacien local), puis Clarté, Texture et Contraste
    if (p.highlights != 0.0f || p.shadows != 0.0f) localToneStage(px, w, h, p.shadows, p.highlights, enc, measured ? all : shown);
    midtonesStage(px, w, h, p, in);
    // 3b. Blancs et Noirs : courbes globales adaptées aux points noir et blanc de l'image
    if (p.whites != 0.0f || p.blacks != 0.0f) {
        const auto [bp, wp] = luminancePoints(px, w, h, enc);
        const auto [xw, xb] = wbAmounts(clampR(p.whites, -100.0f, 100.0f), clampR(p.blacks, -100.0f, 100.0f), bp, wp);
        whitesBlacksStage(px, w, shown, xw, xb, enc);
    }
    // 4 à 7 : étapes de couleur par pixel
    const bool hsl = !hslNeutral(p), grade = !gradeNeutral(p);
    if (p.vibrance != 0.0f || p.saturation != 0.0f || !curvesNeutral(p) || hsl || grade) {
        std::vector<float> par;
        if (!(p.curveHighlights == 0.0f && p.curveLights == 0.0f && p.curveDarks == 0.0f && p.curveShadows == 0.0f)) par = parametricLut(p, 1024);
        const auto pts = [](const std::vector<std::array<float, 2>>& c) { return isLinear(c) ? std::vector<float>{} : curveLut(c, 1024); };
        const std::vector<float> master = pts(p.pointCurve);
        const std::array<std::vector<float>, 3> chan{pts(p.pointCurveRed), pts(p.pointCurveGreen), pts(p.pointCurveBlue)};
        // L'étalonnage résolu
        std::array<C3, 4> tints;
        const CrWheel* wheels[4] = {&p.gradeShadows, &p.gradeMidtones, &p.gradeHighlights, &p.gradeGlobal};
        std::array<float, 4> lums;
        for (int k = 0; k < 4; ++k) {
            const C3 c = hsvToRgb(wheels[k]->hue, 1.0f, 1.0f);
            const float l = luma(c);
            for (int ch = 0; ch < 3; ++ch) tints[k][ch] = (c[ch] - l) * wheels[k]->sat / 100.0f * 0.3f;
            lums[k] = wheels[k]->lum;
        }
        const float blend = 0.15f + clampR(p.gradeBlending, 0.0f, 100.0f) / 100.0f * 0.35f;
        const float bal = clampR(p.gradeBalance, -100.0f, 100.0f) / 100.0f * 0.25f;
        forRows(h, w * h, [&](size_t y) {
            for (size_t x = 0; x < w; ++x) {
                float* q = &px[(y * w + x) * 4];
                C3 c{q[0], q[1], q[2]};
                if (p.vibrance != 0.0f || p.saturation != 0.0f) {
                    const float l = luma(c);
                    const float mx = fmaxR(fmaxR(c[0], c[1]), c[2]), mn = fminR(fminR(c[0], c[1]), c[2]);
                    const float sat = mx > 1e-6f ? (mx - mn) / mx : 0.0f;
                    // La Vibrance ménage un peu les teintes de la peau (les orangés), comme Camera Raw
                    const float hue = rgbToHsv(c)[0];
                    const float skin = clampR(1.0f - std::fabs(hue - 25.0f) / 25.0f, 0.0f, 1.0f) * 0.5f;
                    const float k = 1.0f + p.saturation / 100.0f + p.vibrance / 100.0f * (1.0f - sat) * (1.0f - skin);
                    for (float& v : c) v = l + (v - l) * fmaxR(k, 0.0f);
                }
                if (!par.empty())
                    for (float& v : c) v = lutEval(par, v);
                if (!master.empty())
                    for (float& v : c) v = lutEval(master, v);
                for (int ch = 0; ch < 3; ++ch)
                    if (!chan[ch].empty()) c[ch] = lutEval(chan[ch], c[ch]);
                if (hsl) {
                    const C3 hsv = rgbToHsv({fmaxR(c[0], 0.0f), fmaxR(c[1], 0.0f), fmaxR(c[2], 0.0f)});
                    const float s = hsv[1];
                    if (s > 1e-4f) {
                        const std::array<float, 8> wts = bandWeights(hsv[0]);
                        float dh = 0.0f, ds = 0.0f, dl = 0.0f;
                        for (int k = 0; k < 8; ++k) {
                            dh += wts[k] * p.hslHue[k];
                            ds += wts[k] * p.hslSat[k];
                            dl += wts[k] * p.hslLum[k];
                        }
                        const float nh = hsv[0] + dh / 100.0f * 30.0f;
                        const float ns = clampR(s * (1.0f + ds / 100.0f), 0.0f, 1.0f);
                        C3 out = hsvToRgb(nh, ns, hsv[2]);
                        // La luminance gardée, puis son déplacement pondéré par la saturation
                        const float l0 = luma(c), l1 = luma(out);
                        if (l1 > 1e-6f)
                            for (float& v : out) v = v * l0 / l1;
                        const float k = std::pow(2.0f, dl / 100.0f * 1.0f * s);
                        for (int ch = 0; ch < 3; ++ch) c[ch] = out[ch] * k;
                    }
                }
                if (grade) {
                    const float l = clampR(luma(c), 0.0f, 1.0f);
                    const float sh = 1.0f - smoothstep(0.0f, 0.5f + bal + blend, l);
                    const float hi = smoothstep(0.5f + bal - blend, 1.0f, l);
                    const float midm = fmaxR(1.0f - sh - hi, 0.0f);
                    const std::array<float, 4> masks{sh, midm, hi, 1.0f};
                    for (int k = 0; k < 4; ++k) {
                        for (int ch = 0; ch < 3; ++ch) c[ch] += masks[k] * tints[k][ch];
                        if (lums[k] != 0.0f) {
                            const float f = std::pow(2.0f, masks[k] * lums[k] / 100.0f * 0.6f);
                            for (float& v : c) v = v * f;
                        }
                    }
                }
                q[0] = c[0];
                q[1] = c[1];
                q[2] = c[2];
            }
        });
    }
    // 8. Détail
    if (const auto d = Detail::make(p, in)) detailStage(px, w, h, *d);
    // 9. Effets
    if (p.vignetteAmount != 0.0f) vignetteStage(px, w, h, p);
    if (grain) {
        const Grain g = *grain;
        forRows(h, w * h, [&](size_t y) {
            for (size_t x = 0; x < w; ++x) {
                float* q = &px[(y * w + x) * 4];
                // Échantillonné en coordonnées de la pleine taille, pour qu'un aperçu ressemble au résultat
                const float fx = g.coordinate(int64_t(x) + in.originX), fy = g.coordinate(int64_t(y) + in.originY);
                const float n = valueNoise(fx, fy, g.seed) * (1.0f - g.roughness)
                                + valueNoise(fx * kGrainFineOctave, fy * kGrainFineOctave, g.seed + 7) * g.roughness;
                const float l = clampR(luma(q), 0.0f, 1.0f);
                const float gr = (n - 0.5f) * 2.0f * g.amount * (0.4f + 2.4f * l * (1.0f - l));
                for (int c = 0; c < 3; ++c) q[c] += gr;
            }
        });
    }
    if (!floatDoc)
        for (size_t i = 0; i < w * h; ++i)
            for (int c = 0; c < 3; ++c) px[i * 4 + c] = clampR(px[i * 4 + c], 0.0f, 1.0f);
}

// ---------------------------------------------------------------------------------------------------------------------
// Détails exposés pour les tests

std::vector<float> crCurveLut(const std::vector<std::array<float, 2>>& points, size_t n) { return curveLut(points, n); }
std::array<float, 8> crBandWeights(float hue) { return bandWeights(hue); }
std::array<float, 3> crCalibrationWeights(float hue) { return calibrationWeights(hue); }
std::vector<size_t> crGaussRadii(float sigma) { return gaussRadii(sigma); }
float crHash01(int64_t x, int64_t y, uint64_t seed) { return hash01(x, y, seed); }
float crWhitesCurve(float level, float amount) { return whitesCurve(level, amount); }
float crBlacksCurve(float level, float amount) { return blacksCurve(level, amount); }
std::pair<float, float> crWhitesBlacksAmounts(float whites, float blacks, float bp, float wp) { return wbAmounts(whites, blacks, bp, wp); }

} // namespace img

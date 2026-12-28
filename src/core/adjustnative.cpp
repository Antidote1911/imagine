#include "adjustnative.h"
#include "core/vibrancetables.h"

#include "blendnative.h"
#include "geometry.h"
#include "layer.h"
#include "parallel.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <mutex>

namespace img {

namespace {

using Rgb = std::array<float, 3>;
using Depth = std::optional<SampleType>; // vide : courbe continue, sans arrondi
constexpr int kLut = 4096;
constexpr float kInf = std::numeric_limits<float>::infinity();
constexpr float kNeutral = 128.f / 255.f; // a et b d'un gris Lab, normalisés
constexpr float kSrgbToXyz[3][3] = {{0.436074f, 0.385064f, 0.143080f}, {0.222504f, 0.716878f, 0.060618f}, {0.013932f, 0.097104f, 0.714173f}};
constexpr float kXyzToSrgb[3][3] = {{3.133856f, -1.616867f, -0.490615f}, {-0.978768f, 1.916142f, 0.033454f}, {0.071945f, -0.228991f, 1.405243f}};
constexpr float kD50[3] = {0.96422f, 1.f, 0.82521f};

float clamp01(float v) { return std::clamp(v, 0.f, 1.f); }
float lum(const Rgb& c) { return 0.3f * c[0] + 0.59f * c[1] + 0.11f * c[2]; }
float wrap(float v, float m)
{
    const float r = std::fmod(v, m);
    return r < 0 ? r + m : r;
}
template <class F> Rgb each(const Rgb& c, F f) { return {f(c[0]), f(c[1]), f(c[2])}; }

float step(int k, int n) { return static_cast<float>(k) / static_cast<float>(n - 1); }

float lookup(const std::vector<float>& t, float v)
{
    const float x = clamp01(std::isnan(v) ? 0.f : v) * static_cast<float>(t.size() - 1);
    const auto i = static_cast<size_t>(x);
    const size_t j = std::min(i + 1, t.size() - 1);
    const float f = x - static_cast<float>(i);
    return t[i] * (1.f - f) + t[j] * f;
}

// Hors de 0 à 1, la table continue selon sa pente aux extrémités (Courbes d'un document RVB 32 bits)
float lookupExtended(const std::vector<float>& t, float v)
{
    const size_t n = t.size();
    if (!std::isfinite(v) || (v >= 0.f && v <= 1.f)) return lookup(t, v);
    constexpr size_t k = 16;
    const float unit = static_cast<float>(n - 1) / static_cast<float>(k);
    return v < 0.f ? t[0] + v * (t[k] - t[0]) * unit : t[n - 1] + (v - 1.f) * (t[n - 1] - t[n - 1 - k]) * unit;
}

// Niveaux d'une couche, arrondis à q niveaux (0 : continus)
float levels(const LevelsChannel& c, float v, float q)
{
    const float inBlack = levelsBlackPoint(c, q > 0 ? q : 255.f), range = std::max(c.inWhite - inBlack, 1e-6f);
    const auto whole = [q](float x) { return q > 0 ? std::floor(x * q + 0.5f) / q : x; };
    float u;
    if (q > 0) u = std::floor(clamp01((std::round(v * q) / q - inBlack) / range) * q + 0.5f + 1e-3f) / q;
    else u = clamp01((v - inBlack) / range);
    return whole(c.outBlack + whole(levelsGamma(u, std::max(c.gamma, 0.01f))) * (c.outWhite - c.outBlack));
}

// Sans borne (32 bits)
float levelsFloat(const LevelsChannel& c, float v)
{
    const float range = c.inWhite - c.inBlack;
    if (!(range > 1e-6f)) return v > c.inBlack ? c.outWhite : c.outBlack; // plage vide ou inversée : un seuil
    float t = (v - c.inBlack) / range;
    if (c.gamma != 1.f) t = std::copysign(std::pow(std::abs(t), 1.f / std::max(c.gamma, 0.01f)), t);
    return c.outBlack + t * (c.outWhite - c.outBlack);
}

bool identityCurve(const CurvePoints& c)
{
    return std::all_of(c.begin(), c.end(), [](const auto& p) { return std::abs(p.first - p.second) < 1e-6f; });
}

// Une courbe sur n valeurs : spline naturelle, ou segments d'une courbe au crayon
std::vector<float> curveTable(const CurvePoints& points, bool pencil, int n)
{
    CurvePoints pts;
    for (const auto& p : points)
        if (std::isfinite(p.first) && std::isfinite(p.second)) pts.push_back(p);
    std::sort(pts.begin(), pts.end());
    pts.erase(std::unique(pts.begin(), pts.end(), [](const auto& a, const auto& b) { return std::abs(a.first - b.first) < 1e-6f; }), pts.end());
    std::vector<float> out(static_cast<size_t>(n));
    if (pts.size() < 2) {
        for (int k = 0; k < n; ++k) out[static_cast<size_t>(k)] = step(k, n);
        return out;
    }
    const size_t m = pts.size();
    std::vector<double> m2(m, 0.0), c(m, 0.0), d(m, 0.0);
    if (!pencil) {
        for (size_t i = 1; i + 1 < m; ++i) {
            const double h0 = double(pts[i].first) - pts[i - 1].first, h1 = double(pts[i + 1].first) - pts[i].first;
            const double a = h0 / 6, b = (h0 + h1) / 3;
            const double r = (double(pts[i + 1].second) - pts[i].second) / h1 - (double(pts[i].second) - pts[i - 1].second) / h0;
            const double denom = b - a * c[i - 1];
            c[i] = h1 / 6 / denom;
            d[i] = (r - a * d[i - 1]) / denom;
        }
        for (size_t i = m - 2; i >= 1; --i) m2[i] = d[i] - c[i] * m2[i + 1];
    }
    size_t i = 0;
    for (int k = 0; k < n; ++k) {
        const float x = step(k, n);
        float y;
        if (x <= pts.front().first) y = pts.front().second;
        else if (x >= pts.back().first) y = pts.back().second;
        else {
            while (i + 2 < m && x > pts[i + 1].first) ++i;
            if (pencil) {
                const float t = (x - pts[i].first) / (pts[i + 1].first - pts[i].first);
                y = pts[i].second + (pts[i + 1].second - pts[i].second) * t;
            } else {
                const double x0 = pts[i].first, x1 = pts[i + 1].first, h = x1 - x0, a = (x1 - x) / h, b = (x - x0) / h;
                y = static_cast<float>(a * pts[i].second + b * pts[i + 1].second + ((a * a * a - a) * m2[i] + (b * b * b - b) * m2[i + 1]) * h * h / 6);
            }
        }
        out[static_cast<size_t>(k)] = clamp01(y);
    }
    return out;
}

// Luminosité/Contraste moderne, en table (la baisse est l'inverse de la hausse, trouvée sur une table quatre fois plus fine)
std::vector<float> modernTable(float brightness, float contrast)
{
    std::vector<float> t(kLut);
    if (brightness == 0.f || !std::isfinite(brightness)) {
        for (int k = 0; k < kLut; ++k) t[static_cast<size_t>(k)] = step(k, kLut);
    } else if (brightness > 0) {
        for (int k = 0; k < kLut; ++k) t[static_cast<size_t>(k)] = modernBrightness(step(k, kLut), brightness);
    } else {
        constexpr int fine = 4 * kLut;
        std::vector<float> ys(fine);
        for (int j = 0; j < fine; ++j) ys[static_cast<size_t>(j)] = modernBrightness(step(j, fine), -brightness);
        int j = 0;
        for (int k = 0; k < kLut; ++k) {
            const float y = step(k, kLut);
            while (j + 2 < fine && ys[static_cast<size_t>(j) + 1] < y) ++j;
            const float y0 = ys[static_cast<size_t>(j)], y1 = ys[static_cast<size_t>(j) + 1];
            const float f = y1 > y0 ? clamp01((y - y0) / (y1 - y0)) : 0.f;
            t[static_cast<size_t>(k)] = clamp01(step(j, fine) + f / static_cast<float>(fine - 1));
        }
    }
    for (float& v : t) v = clamp01(modernContrast(v, contrast));
    return t;
}

// Ancienne version : contraste autour d'un pivot
std::function<float(float)> legacyBrightness(const std::array<float, 4>& line, bool bounded = true)
{
    return [=](float v) {
        const float o = (v + line[0] - line[2]) * line[1] + line[2] + line[3];
        return bounded ? clamp01(o) : o;
    };
}

float posterize(float v, int levels, Depth depth)
{
    if (depth != SampleType::U16) {
        const float n = static_cast<float>(std::clamp(levels, 2, 255)), x = std::round(clamp01(v) * 255.f);
        const float bin = std::min(std::floor(x * n / 256.f), n - 1.f);
        return std::floor(bin * 255.f / (n - 1.f)) / 255.f;
    }
    const double n = std::clamp(levels, 2, 255), x = std::round(double(clamp01(v)) * 32768.0);
    const double bin = std::min(std::floor(x * n / 32768.0), n - 1.0), s = std::floor(bin * 32768.0 / (n - 1.0));
    return static_cast<float>(std::floor((s * 255.0 + 16384.0) / 32768.0) / 255.0);
}

bool thresholdWhite(const Rgb& c, int t, Depth depth)
{
    const auto sum = [&](float q, float r, float g, float b) {
        return r * std::round(clamp01(c[0]) * q) + g * std::round(clamp01(c[1]) * q) + b * std::round(clamp01(c[2]) * q);
    };
    if (depth == SampleType::U16) return sum(32768.f, 30, 59, 11) >= 100.f * std::round(t * 32768.f / 255.f);
    if (depth == SampleType::F32) return lum(c) * 255.f >= static_cast<float>(t);
    return sum(255.f, 4915, 9667, 1802) >= 16384.f * t - 8192.f; // poids sur 14 bits (PhotoCraft #26664)
}

// ---------------------------------------------------------------- transfert des tons vers la lumière

struct Transfer {
    float gamma = 0; // 0 : courbe sRVB
    // Un document en niveaux de gris au profil incorporé Gray Gamma 2.2 (à l'arrondi du profil près) suit cette courbe ; les
    // autres profils gris, Bichromie et Bitmap gardent celle d'un engraissement de 20 % (PhotoCraft #14633)
    static bool grayGamma22(const DocumentColor& c)
    {
        return c.format.mode == ColorMode::Grayscale && !c.format.coverage && c.format.sample != SampleType::F32 && c.profile &&
               std::abs(c.profile->grayGamma() - 2.2f) <= 0.5f / 256;
    }
    static Transfer of(PixelFormat f, const DocumentColor& c)
    {
        if (f.sample == SampleType::F32) return {1.f};
        if (f.mode == ColorMode::Grayscale && grayGamma22(c)) return {2.2f};
        return {f.colors() == 1 ? 1.732f : 0.f};
    }
    float decode(float v) const
    {
        v = std::max(v, 0.f);
        return gamma == 1.f ? v : gamma == 0.f ? srgbToLinear(v) : std::pow(v, gamma);
    }
    float encode(float v) const
    {
        v = std::max(v, 0.f);
        return gamma == 1.f ? v : gamma == 0.f ? linearToSrgb(v) : std::pow(v, 1.f / gamma);
    }
};

// ---------------------------------------------------------------- Teinte/Saturation

std::array<float, 3> toHsl(const Rgb& c)
{
    const float mx = std::max({c[0], c[1], c[2]}), mn = std::min({c[0], c[1], c[2]}), l = (mx + mn) / 2;
    if (std::abs(mx - mn) < 1e-7f) return {0, 0, l};
    const float d = mx - mn, s = l > 0.5f ? d / (2 - mx - mn) : d / (mx + mn);
    const float h = mx == c[0] ? wrap((c[1] - c[2]) / d, 6.f) : mx == c[1] ? (c[2] - c[0]) / d + 2 : (c[0] - c[1]) / d + 4;
    return {h / 6, s, l};
}

Rgb hueToRgb(float h, float p, float q)
{
    const auto f = [p, q](float t) {
        t = wrap(t, 1.f);
        if (t < 1.f / 6) return p + (q - p) * 6 * t;
        if (t < 0.5f) return q;
        if (t < 2.f / 3) return p + (q - p) * (2.f / 3 - t) * 6;
        return p;
    };
    return {f(h + 1.f / 3), f(h), f(h - 1.f / 3)};
}

Rgb fromHsl(float h, float s, float l)
{
    if (s <= 0) return {l, l, l};
    const float q = l < 0.5f ? l * (1 + s) : l + s - l * s;
    return hueToRgb(h, 2 * l - q, q);
}

// Facteur de saturation en 32 bits : par pas, comme Photoshop
float hdrSaturation(float s)
{
    s = std::clamp(s, -1.f, 1.f);
    if (s <= 0) return 1.f - std::floor(-s * 256.f + 1e-4f) / 256.f;
    const int steps = static_cast<int>(std::floor(s * 254.f + 1e-4f));
    return static_cast<float>(std::min(65280 / std::max(255 - steps, 1), 32767)) / 256.f;
}

struct HueSat {
    float hue, sat, light;
    bool colorize, hdr;
    std::optional<std::array<std::vector<float>, 3>> ranges;

    HueSat(const Adjustment& a, Depth depth, bool lab = false) : hue(a.hue), sat(a.saturation / 100.f), light(a.lightness / 100.f), colorize(a.colorize), hdr(depth == SampleType::F32)
    {
        if (a.kind == Adjustment::Kind::Desaturate) hue = light = 0, sat = -1, colorize = false;
        else if (!colorize && std::any_of(a.ranges.begin(), a.ranges.end(), [](const HueRange& r) { return !r.isNeutral(); })) ranges = hueRangeTables(a.ranges, lab ? std::nullopt : depth);
    }

    Rgb operator()(const Rgb& c) const
    {
        float dh = 0, ds = 0, dl = 0;
        if (ranges) {
            const float h = toHsl(c)[0];
            dh = lookup((*ranges)[0], h);
            ds = lookup((*ranges)[1], h);
            dl = lookup((*ranges)[2], h);
        }
        float s = std::clamp(sat, -1.f, 1.f);
        if (colorize && hdr) s *= 1.f - std::min(std::abs(light), 1.f);
        return shift(c, hue + dh, s, std::clamp(ds, -1.f, 1.f), std::clamp(dl, -1.f, 1.f), std::clamp(light, -1.f, 1.f));
    }

    Rgb shift(const Rgb& c, float h, float s, float rangeS, float rangeL, float l) const
    {
        const auto lighten = [l](float v) { return l > 0 ? v + (1 - v) * l : v * (1 + l); };
        if (colorize) return fromHsl(wrap(h, 360.f) / 360.f, std::min(std::abs(s), 1.f), lighten(toHsl(c)[2]));
        Rgb lc = each(c, lighten);
        // La luminosité de la plage, avant la teinte et la saturation : vers la couche la plus claire ou la plus sombre
        const float target = rangeL > 0 ? std::max({lc[0], lc[1], lc[2]}) : std::min({lc[0], lc[1], lc[2]});
        for (float& v : lc) v += (target - v) * std::abs(rangeL);
        const auto [h0, s0, l0] = toHsl(lc);
        const float hh = wrap(h0 + h / 360.f, 1.f);
        if (hdr) {
            const float d = (std::max({lc[0], lc[1], lc[2]}) - std::min({lc[0], lc[1], lc[2]})) * (hdrSaturation(s) * hdrSaturation(rangeS));
            return hueToRgb(hh, l0 - d / 2, l0 + d / 2);
        }
        const auto scale = [](float v, float by) { return by > 0 ? v / std::max(1 - by, 1.f / 512) : v * (1 + by); };
        return fromHsl(hh, clamp01(scale(scale(s0, s), rangeS)), l0);
    }
};

// Teinte/Saturation sur L, a, b : la teinte tourne sur le carré du plan a, b
struct LabHueSat {
    HueSat hs;

    static std::pair<float, float> square(float a, float b)
    {
        const float r = std::max(std::abs(a), std::abs(b));
        if (!(r > 0) || !std::isfinite(r)) return {0.f, 0.f};
        const float u = a >= r && b > -r ? b / r : b >= r ? 2 - a / r : a <= -r ? 4 - b / r : 6 + a / r;
        return {wrap(u / 8, 1.f), r};
    }
    static float rangeHue(float sq)
    {
        // Où tombent les six plages de teintes sur ce carré (mesures de PhotoCraft)
        constexpr float anchors[7] = {0.1081f, 0.2710f, 0.3725f, 0.5366f, 0.8263f, 0.9226f, 1.1081f};
        const float t = wrap(sq - anchors[0], 1.f);
        int i = 5;
        while (i > 0 && t < anchors[i] - anchors[0]) --i;
        const float lo = anchors[i] - anchors[0], hi = anchors[i + 1] - anchors[0];
        return (static_cast<float>(i) + (t - lo) / (hi - lo)) / 6.f;
    }

    void operator()(float* ch) const
    {
        const float a = ch[1] * 255.f - 128.f, b = ch[2] * 255.f - 128.f;
        const auto [h0, r0] = square(a, b);
        float dh = 0, ds = 0, dl = 0;
        if (hs.ranges && r0 > 0.01f) {
            const float h = rangeHue(h0);
            dh = lookup((*hs.ranges)[0], h);
            ds = lookup((*hs.ranges)[1], h);
            dl = lookup((*hs.ranges)[2], h);
        }
        const auto lighten = [](float v, float l) {
            l = std::clamp(l, -1.f, 1.f);
            return l > 0 ? std::max(v, v + (1 - v) * l) : v * (1 + l);
        };
        const auto scale = [](float v, float by) {
            by = std::clamp(by, -1.f, 1.f);
            return by > 0 ? v / std::max(1 - by, 1.f / 512) : v * (1 + by);
        };
        ch[0] = lighten(lighten(ch[0], hs.light), dl);
        if (hs.hue + dh == 0 && hs.sat == 0 && ds == 0) return;
        const float r = std::min(scale(scale(r0, hs.sat), ds), 128.f);
        const float u = wrap(wrap(h0 + (hs.hue + dh) / 360.f, 1.f) * 8 + 1, 8.f) - 1;
        const std::pair<float, float> p = u < 1 ? std::pair{r, u * r} : u < 3 ? std::pair{(2 - u) * r, r} : u < 5 ? std::pair{-r, (4 - u) * r} : std::pair{(u - 6) * r, -r};
        ch[1] = (std::clamp(p.first, -128.f, 127.f) + 128.f) / 255.f;
        ch[2] = (std::clamp(p.second, -128.f, 127.f) + 128.f) / 255.f;
    }
};

// ---------------------------------------------------------------- Vibrance

Rgb vibrance(const Rgb& c, float v)
{
    const float mx = std::max({c[0], c[1], c[2]}), mn = std::min({c[0], c[1], c[2]});
    if (mx <= 0 || mx - mn <= 1e-9f) return c;
    const float t = 1 - mn / mx, shape = t * (1 - t) * (2 - t + t * t) * mx * std::max(1 - mx, 0.f);
    float t2, v2;
    if (v < 0) {
        const float a = -v;
        t2 = vibranceReduced(v, t, mx);
        v2 = mx - a * shape;
    } else {
        const float d = mx - mn;
        const float h = 60 * (mx == c[0] ? wrap((c[1] - c[2]) / d, 6.f) : mx == c[1] ? (c[2] - c[0]) / d + 2 : (c[0] - c[1]) / d + 4);
        const float w = h <= 30 ? 1.f : h < 45 ? (45 - h) / 15 : h < 300 ? 0.f : (h - 300) / 60; // les tons chair bougent moins
        t2 = vibranceBoost(v, t, mx, w);
        v2 = mx + v / 4 * shape;
    }
    const float m2 = v2 * (1 - t2), k = (v2 - m2) / (mx - mn);
    return each(c, [&](float x) { return m2 + (x - mn) * k; });
}

// ---------------------------------------------------------------- Lab

Rgb labOf(const Rgb& c)
{
    const Rgb l = srgbToLab(c);
    return {l[0] / 100.f, (l[1] + 128.f) / 255.f, (l[2] + 128.f) / 255.f};
}
Rgb rgbOf(const Rgb& n) { return labToSrgb({n[0] * 100.f, n[1] * 255.f - 128.f, n[2] * 255.f - 128.f}); }
// Sans borne (32 bits)
Rgb rgbOfUnclipped(const Rgb& n)
{
    const float fy = (n[0] * 100.f + 16) / 116, fx = fy + (n[1] * 255.f - 128.f) / 500, fz = fy - (n[2] * 255.f - 128.f) / 200;
    const auto inv = [](float t) {
        constexpr float d = 6.f / 29;
        return t > d ? t * t * t : 3 * d * d * (t - 4.f / 29);
    };
    const float x = inv(fx) * kD50[0], y = inv(fy) * kD50[1], z = inv(fz) * kD50[2];
    Rgb o;
    for (size_t r = 0; r < 3; ++r) o[r] = linearToSrgb(kXyzToSrgb[r][0] * x + kXyzToSrgb[r][1] * y + kXyzToSrgb[r][2] * z);
    return o;
}

Rgb gradientAt(const std::vector<std::pair<float, Rgb>>& stops, float t)
{
    if (stops.empty()) return {t, t, t};
    if (stops.size() == 1 || t <= stops.front().first) return stops.front().second;
    for (size_t i = 0; i + 1 < stops.size(); ++i)
        if (t <= stops[i + 1].first) {
            const float span = stops[i + 1].first - stops[i].first, k = span > 0 ? (t - stops[i].first) / span : 0.f;
            Rgb o;
            for (size_t c = 0; c < 3; ++c) o[c] = stops[i].second[c] + (stops[i + 1].second[c] - stops[i].second[c]) * k;
            return o;
        }
    return stops.back().second;
}

// Tramage de « Simuler » : matrice de Bayer 4 × 4, ± un demi-niveau de 8 bits
Rgb dithered(const Rgb& c, int x, int y)
{
    static constexpr float bayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    const float d = ((bayer[(y & 3) * 4 + (x & 3)] + 0.5f) / 16 - 0.5f) / 255;
    return each(c, [d](float v) { return clamp01(v + d); });
}

Rgb replaceColor(const Adjustment& a, Rgb c)
{
    float d = 0;
    for (size_t i = 0; i < 3; ++i) d = std::max(d, std::abs(c[i] - a.replaceColor[i]) * 255);
    const float k = clamp01(1 - d / (std::max(a.fuzziness, 0.f) + 1));
    if (k <= 0) return c;
    return shiftColor(c, k, a.hue, a.saturation, a.lightness);
}

} // namespace

Rgb shiftColor(const Rgb& c, float k, float hue, float saturation, float lightness)
{
    // Le même calcul que Teinte/Saturation : la luminosité sur les couches, puis la teinte et la saturation (PhotoCraft #26043)
    const float light = lightness / 100, by = saturation / 100;
    const auto [h, s, l] = toHsl(each(c, [light](float v) { return v = clamp01(v), light > 0 ? v + (1 - v) * light : v * (1 + light); }));
    const Rgb o = fromHsl(wrap(h + hue / 360, 1.f), clamp01(by > 0 ? s / std::max(1 - by, 1.f / 512) : s * (1 + by)), l);
    return {c[0] + (o[0] - c[0]) * k, c[1] + (o[1] - c[1]) * k, c[2] + (o[2] - c[2]) * k};
}

bool colorLookupUnapplied(const PixelFormat& f)
{
    return f.sample == SampleType::U8 && (f.mode == ColorMode::Cmyk || f.mode == ColorMode::Lab);
}

NativeAdjustment::~NativeAdjustment() = default;

NativeAdjustment::NativeAdjustment(const Adjustment& source, const DocumentColor& c, Use use)
{
    using K = Adjustment::Kind;
    const auto adj = std::make_shared<const Adjustment>(source);
    const Adjustment& a = *adj;
    const bool planes = use == Use::InkPlanes;
    PixelFormat f = planes ? PixelFormat{ColorMode::Rgb, c.format.sample} : c.format;
    if (f.coverage) f.sample = SampleType::U16; // un masque 32 bits va de 0 à 1 comme un autre : pas de règle de la lumière
    const bool hdr = f.sample == SampleType::F32;
    const bool lab = f.mode == ColorMode::Lab, cmyk = f.mode == ColorMode::Cmyk;
    // Une commande garde ses courbes continues ; en 16 bits, seuls Isohélie et Seuil suivent la règle du calque
    Depth depth = f.sample;
    if (use == Use::Command && !hdr && !(f.sample == SampleType::U16 && (a.kind == K::Posterize || a.kind == K::Threshold))) depth.reset();
    const Depth stored = f.sample;
    const float quantum = !depth || hdr ? 0.f : *depth == SampleType::U8 ? 255.f : 32768.f;
    const std::shared_ptr<const CmykSpace> space = c.cmyk;
    const bool hueSat = a.kind == K::HueSaturation || a.kind == K::Desaturate;

    if (a.toneSpace != Adjustment::ToneSpace::Rgb && (a.kind == K::Levels || a.kind == K::Curves || a.kind == K::ChannelMixer)) {
        const bool ink = a.toneSpace == Adjustment::ToneSpace::Cmyk;
        const size_t count = ink ? 4 : 3;
        std::function<void(float*)> op;
        if (a.kind == K::ChannelMixer) {
            op = [adj, ink, count](float* v) {
                std::array<float, 4> result{};
                for (size_t i = 0; i < (adj->monochrome ? 1 : count); ++i) {
                    const auto* row = ink ? adj->inkMixer[i].data() : adj->mixer[i].data();
                    float x = row[count];
                    for (size_t j = 0; j < count; ++j) x += v[j] * row[j];
                    result[i] = clamp01(x);
                }
                if (adj->monochrome) {
                    if (ink) result = {0, 0, 0, result[0]};
                    else result[1] = result[2] = 128.f / 255.f;
                }
                std::copy_n(result.begin(), count, v);
            };
        } else {
            // Les courbes CMJN mesurent la lumière du papier. En Lab les trois axes sont indépendants : un calque ignore
            // la composite, une commande l'applique aux composantes choisies (PhotoCraft tone_adjustment)
            const bool whole = ink || use == Use::Command;
            std::array<std::vector<float>, 4> tables;
            const auto master = curveTable(a.curveMaster, a.curvePencil, kLut);
            for (size_t i = 0; i < count; ++i) {
                auto& t = tables[i];
                if (a.kind == K::Levels) {
                    const auto& c = i == 3 ? a.levelsBlack : a.levelsChannels[i];
                    if (c.isIdentity() && (!whole || a.levelsMaster.isIdentity())) continue;
                    t.resize(kLut);
                    for (int j = 0; j < kLut; ++j) {
                        const float x = levels(c, step(j, kLut), quantum);
                        t[static_cast<size_t>(j)] = whole ? levels(a.levelsMaster, x, quantum) : x;
                    }
                } else {
                    const auto& c = i == 3 ? a.curveBlack : a.curveChannels[i];
                    if (identityCurve(c) && (!whole || identityCurve(a.curveMaster))) continue;
                    t = curveTable(c, a.curvePencil, kLut);
                    if (whole)
                        for (float& x : t) x = lookup(master, x);
                }
            }
            op = [tables = std::move(tables), ink, count](float* v) {
                for (size_t i = 0; i < count; ++i)
                    if (!tables[i].empty()) v[i] = ink ? 1 - lookup(tables[i], 1 - v[i]) : lookup(tables[i], v[i]);
            };
        }
        if (ink ? cmyk : lab) channel_ = op;
        pixel_ = [op = std::move(op), ink, space, hdr](const Rgb& v, int, int) {
            Rgb before, after;
            if (ink) {
                auto color = rgbToCmyk(v, space.get());
                before = cmykToRgb(color, space.get());
                op(color.data());
                after = cmykToRgb(color, space.get());
            } else {
                auto color = labOf(v);
                before = rgbOf(color);
                op(color.data());
                after = rgbOf(color);
            }
            Rgb out = v;
            for (size_t i = 0; i < 3; ++i) {
                out[i] += after[i] - before[i];
                if (!hdr) out[i] = clamp01(out[i]);
            }
            return out;
        };
        return;
    }

    // ------------------------------------------------ sur le RVB des tampons
    std::function<Rgb(const Rgb&)> fn;
    switch (a.kind) {
    case K::Invert: fn = [](const Rgb& v) { return Rgb{1 - v[0], 1 - v[1], 1 - v[2]}; }; break;
    case K::Threshold:
        fn = [adj, depth](const Rgb& v) {
            const float w = thresholdWhite(v, adj->threshold, depth) ? 1.f : 0.f;
            return Rgb{w, w, w};
        };
        break;
    case K::Posterize: fn = [adj, depth](const Rgb& v) { return each(v, [&](float x) { return posterize(x, adj->levels, depth); }); }; break;
    case K::BrightnessContrast:
        if (a.legacy) {
            // Luminosité des encres : le contraste n'y est pas en niveaux entiers
            const auto curve = legacyBrightness(legacyBrightnessLine(a.brightness, a.contrast, depth, !planes), depth != SampleType::F32);
            fn = [curve](const Rgb& v) { return each(v, curve); };
        } else {
            fn = [t = modernTable(a.brightness, a.contrast)](const Rgb& v) { return each(v, [&](float x) { return lookup(t, x); }); };
        }
        break;
    case K::Exposure: {
        const float m = std::exp2(a.exposure), g = std::max(a.gamma, 0.01f), offset = a.offset;
        if (hdr) {
            fn = [=](const Rgb& v) {
                return each(v, [=](float x) {
                    const float lin = x * m + offset;
                    return g == 1.f ? lin : std::copysign(std::pow(std::abs(lin), 1.f / g), lin);
                });
            };
            break;
        }
        if (m == 1.f && offset == 0.f && g == 1.f) break;
        Transfer t = Transfer::of(f, c);
        if (t.gamma == 0.f) t.gamma = 2.2f;
        const bool toe = t.gamma == 2.2f; // pied linéaire des tons les plus foncés
        fn = [=](const Rgb& v) {
            return each(v, [=](float x) {
                float lin = std::max(t.decode(x) * m + offset, 0.f);
                if (g != 1.f) lin = std::pow(lin, 1.f / g);
                const float o = !toe ? t.encode(lin) : lin < 2.44e-4f ? std::max(lin, 0.f) * 93.4f : std::pow(lin, 1.f / 2.2f);
                return clamp01(o);
            });
        };
        break;
    }
    case K::Levels:
        if (hdr) {
            fn = [adj](const Rgb& v) {
                Rgb o = v;
                for (size_t i = 0; i < 3; ++i) {
                    if (!adj->levelsChannels[i].isIdentity()) o[i] = levelsFloat(adj->levelsChannels[i], o[i]);
                    if (!adj->levelsMaster.isIdentity()) o[i] = levelsFloat(adj->levelsMaster, o[i]);
                }
                return o;
            };
            break;
        }
        {
            std::array<std::vector<float>, 3> t;
            for (size_t i = 0; i < 3; ++i) {
                t[i].resize(kLut);
                for (int k = 0; k < kLut; ++k) t[i][static_cast<size_t>(k)] = levels(a.levelsMaster, levels(a.levelsChannels[i], step(k, kLut), quantum), quantum);
            }
            fn = [t = std::move(t)](const Rgb& v) { return Rgb{lookup(t[0], v[0]), lookup(t[1], v[1]), lookup(t[2], v[2])}; };
        }
        break;
    case K::Curves: {
        std::array<bool, 3> same{};
        std::array<std::vector<float>, 3> t;
        const std::vector<float> master = curveTable(a.curveMaster, a.curvePencil, kLut);
        const std::vector<float> master8 = curveTable(a.curveMaster, a.curvePencil, 256);
        for (size_t i = 0; i < 3; ++i) {
            same[i] = hdr && identityCurve(a.curveMaster) && identityCurve(a.curveChannels[i]);
            if (quantum == 255.f && !planes) {
                // 8 bits : la courbe de la couche tombe sur un niveau entier, puis la courbe composite
                const std::vector<float> ch = curveTable(a.curveChannels[i], a.curvePencil, 256);
                const auto level = [](float v) { return static_cast<size_t>(std::clamp(std::round(std::floor(v * 255.f + 0.5f)), 0.f, 255.f)); };
                t[i].resize(kLut);
                for (int k = 0; k < kLut; ++k) t[i][static_cast<size_t>(k)] = master8[level(ch[level(step(k, kLut))])];
            } else {
                t[i] = curveTable(a.curveChannels[i], a.curvePencil, kLut);
                for (float& v : t[i]) v = lookup(master, v);
            }
        }
        const bool extend = hdr && f.mode == ColorMode::Rgb;
        fn = [t = std::move(t), same, extend](const Rgb& v) {
            Rgb o;
            for (size_t i = 0; i < 3; ++i) o[i] = same[i] ? v[i] : extend ? lookupExtended(t[i], v[i]) : lookup(t[i], v[i]);
            return o;
        };
        break;
    }
    case K::Desaturate:
    case K::HueSaturation: fn = [hs = HueSat(a, depth)](const Rgb& v) { return hs(v); }; break;
    case K::Vibrance: {
        const Transfer t = Transfer::of(f, c);
        const float v = a.vibrance / 100, s = a.vibranceSaturation / 100, hi = hdr ? kInf : 1.f;
        // Mesuré en RVB 8 et 16 bits seulement ; Image › Réglages garde l'ancienne méthode
        const vibrancetable::Plan plan = f.mode == ColorMode::Rgb && !hdr ? vibrancetable::plan(a, use == Use::Command) : vibrancetable::Plan{};
        if (plan.whole) {
            fn = [table = plan.table](const Rgb& in) { return vibrancetable::sample(*table, in); };
            break;
        }
        if (!plan.table && v == 0 && s == 0) break;
        fn = [=, table = plan.table](const Rgb& in) {
            Rgb l = each(table ? vibrancetable::sample(*table, in) : in, [&](float x) { return t.decode(x); });
            if (v != 0) l = vibrance(l, v);
            if (s != 0) {
                const float g = 0.288f * l[0] + 0.712f * l[1];
                l = each(l, [&](float x) { return std::clamp(g + (1 + s) * (x - g), 0.f, hi); });
            }
            return each(l, [&](float x) { return t.encode(std::clamp(x, 0.f, hi)); });
        };
        break;
    }
    case K::ChannelMixer: {
        std::array<std::array<float, 4>, 3> m = a.mixer;
        if (hdr)
            for (auto& row : m) {
                for (size_t i = 0; i < 3; ++i) row[i] = std::trunc(row[i] * 1024.f) / 1024.f;
                row[3] = row[3] * 255.f / 512.f;
            }
        fn = [m, hdr, mono = a.monochrome](const Rgb& v) {
            const auto mix = [&](const std::array<float, 4>& r) {
                const float o = r[0] * v[0] + r[1] * v[1] + r[2] * v[2] + r[3];
                return hdr ? o : clamp01(o);
            };
            const float first = mix(m[0]);
            return mono ? Rgb{first, first, first} : Rgb{first, mix(m[1]), mix(m[2])};
        };
        break;
    }
    case K::PhotoFilter: {
        const float d = std::isfinite(a.density) ? clamp01(a.density) : 0.f;
        float s[3], m[3][3];
        const Rgb lin = each(a.filterColor, [](float v) { return srgbToLinear(clamp01(v)); });
        for (int i = 0; i < 3; ++i) s[i] = 1 - d + d * (kSrgbToXyz[i][0] * lin[0] + kSrgbToXyz[i][1] * lin[1] + kSrgbToXyz[i][2] * lin[2]) / kD50[i];
        if (a.preserveLuminosity && hdr && s[1] > 1e-6f) {
            const float y = s[1];
            for (float& v : s) v /= y;
        }
        for (int r = 0; r < 3; ++r)
            for (int k = 0; k < 3; ++k) {
                m[r][k] = 0;
                for (int j = 0; j < 3; ++j) m[r][k] += kXyzToSrgb[r][j] * s[j] * kSrgbToXyz[j][k];
            }
        const std::array<Rgb, 3> mm{Rgb{m[0][0], m[0][1], m[0][2]}, Rgb{m[1][0], m[1][1], m[1][2]}, Rgb{m[2][0], m[2][1], m[2][2]}};
        const Transfer t = Transfer::of(f, c);
        fn = [mm, t, hdr, keep = a.preserveLuminosity](const Rgb& v) {
            const auto apply = [&](const Rgb& c) {
                Rgb o;
                for (size_t r = 0; r < 3; ++r) o[r] = mm[r][0] * c[0] + mm[r][1] * c[1] + mm[r][2] * c[2];
                return o;
            };
            if (hdr) return apply(v);
            Rgb o = each(apply(each(v, [&](float x) { return t.decode(x); })), [&](float x) { return t.encode(x); });
            if (keep) o = setLuminosity(o, lum(v));
            return each(o, clamp01);
        };
        break;
    }
    case K::BlackWhite:
        fn = [adj, hdr](const Rgb& v) {
            const float g = std::clamp(blackWhiteGray(v.data(), adj->bwWeights), 0.f, hdr ? 16.f : 1.f);
            if (!adj->bwTint) return Rgb{g, g, g};
            const Rgb o = setLuminosity(adj->tintColor, g, hdr ? std::numeric_limits<float>::max() : 1.f);
            return hdr ? o : each(o, clamp01);
        };
        break;
    case K::ColorBalance:
        fn = [adj](const Rgb& v) {
            Rgb o;
            for (int i = 0; i < 3; ++i) o[static_cast<size_t>(i)] = colorBalanceChannel(adj->balance, adj->preserveLuminosity, i, v[static_cast<size_t>(i)]);
            return o;
        };
        break;
    case K::SelectiveColor:
        fn = [adj](const Rgb& v) {
            Rgb o = v;
            selectiveColor(o.data(), adj->relative, adj->selective);
            return o;
        };
        break;
    case K::Light:
    case K::ClarityDehaze:
    case K::Grain: return; // NativeCompositor traite le rectangle en une seule passe.
    case K::ReplaceColor: fn = [adj](const Rgb& v) { return replaceColor(*adj, v); }; break;
    case K::GradientMap: {
        auto stops = bakeGradientColors(a.gradientStops, a.gradientMidpoints, a.gradientSmoothness, a.gradientMethod);
        const bool gray = f.colors() == 1 && !hdr; // un gris prend la clarté de la couleur du dégradé
        const bool noise = stored == SampleType::U8 && !gray && !lab; // les autres gardent le tramage ordonné (PhotoCraft #14700)
        pixel_ = [stops = std::move(stops), gray, lab, noise, reverse = a.reverse, dither = a.dither](const Rgb& v, int x, int y) {
            float t = lab ? clamp01(labOf(v)[0]) : lum(v);
            if (reverse) t = 1 - t;
            Rgb o = gradientAt(stops, t);
            if (dither && noise) {
                const float lo = std::max(t - 1.f / 255, 0.f), hi = std::min(t + 1.f / 255, 1.f), span = std::max(hi - lo, 1e-6f);
                const Rgb a = gradientAt(stops, lo), b = gradientAt(stops, hi);
                float slope = 0;
                for (size_t i = 0; i < 3; ++i) slope = std::max(slope, std::abs(b[i] - a[i]) / span);
                const float d = gradientMapNoise(x, y) * gradientMapNoiseAmplitude(slope) / 255;
                return each(o, [d](float v) { return clamp01(v + d); });
            }
            if (gray) {
                const float g = labToSrgb({srgbToLab(o)[0], 0, 0})[0];
                o = {g, g, g};
            }
            return dither ? dithered(o, x, y) : o;
        };
        return;
    }
    case K::ColorLookup: {
        const size_t n = a.lutSize > 1 ? static_cast<size_t>(a.lutSize) : 0;
        if (!a.lut || n == 0 || a.lut->size() < n * n * n * 3) return;
        if (colorLookupUnapplied(f)) return;
        pixel_ = [adj](const Rgb& v, int x, int y) {
            Rgb o;
            sampleColorLookup(*adj, v.data(), o.data());
            return adj->dither ? dithered(o, x, y) : o;
        };
        return;
    }
    }

    // ------------------------------------------------ sur les couches du document
    if (lab) {
        switch (a.kind) {
        case K::Invert: {
            // a et b se renversent autour du neutre ; hors du 8 bits, leur axe est à 256/255
            const float mirror = stored == SampleType::U8 ? 1.f : 256.f / 255.f;
            channel_ = [mirror](float* v) {
                v[0] = 1 - clamp01(v[0]);
                for (int i = 1; i < 3; ++i) v[i] = mirror - clamp01(v[i]);
            };
            break;
        }
        case K::Posterize:
            channel_ = [adj, stored](float* v) {
                for (int i = 0; i < 3; ++i) v[i] = posterize(v[i], adj->levels, stored);
            };
            break;
        case K::Threshold:
            channel_ = [adj](float* v) {
                v[0] = std::round(clamp01(v[0]) * 255.f) >= static_cast<float>(adj->threshold) ? 1.f : 0.f;
                v[1] = v[2] = kNeutral;
            };
            break;
        case K::BrightnessContrast: {
            std::function<float(float)> curve;
            // Le Lab 32 bits n'est pas mesuré et garde le pivot de la commande
            if (a.legacy) curve = legacyBrightness(legacyBrightnessLine(a.brightness, a.contrast, hdr ? std::nullopt : depth, false));
            else curve = [adj](float v) { return clamp01(modernContrast(modernBrightness(v, adj->brightness), adj->contrast)); };
            channel_ = [curve](float* v) { v[0] = curve(v[0]); };
            break;
        }
        case K::Desaturate:
        case K::HueSaturation:
            if (!a.colorize || a.kind == K::Desaturate) channel_ = [op = LabHueSat{HueSat(a, stored, true)}](float* v) { op(v); };
            break;
        default: break;
        }
        if (channel_) {
            // Sur le RVB d'un mélange : la différence que fait le réglage, pour ne rien perdre de ce qui sort du Lab
            auto op = channel_;
            if (a.kind == K::BrightnessContrast && !a.legacy) op = [t = modernTable(a.brightness, a.contrast)](float* v) { v[0] = lookup(t, v[0]); };
            fn = [op = std::move(op), hdr = hdr && hueSat, neutral = a.kind == K::Threshold, whole = !hueSat && a.kind != K::BrightnessContrast](const Rgb& v) {
                const Rgb n = labOf(v);
                Rgb m = n;
                op(m.data());
                if (neutral) return Rgb{m[0], m[0], m[0]}; // Seuil : noir ou blanc exacts
                if (whole) return rgbOf(m);
                if (m == n) return v;
                const Rgb before = hdr ? rgbOfUnclipped(n) : rgbOf(n), after = hdr ? rgbOfUnclipped(m) : rgbOf(m);
                Rgb o;
                for (size_t i = 0; i < 3; ++i) {
                    o[i] = v[i] + after[i] - before[i];
                    if (!hdr) o[i] = clamp01(o[i]);
                }
                return o;
            };
        }
    } else if (cmyk) {
        switch (a.kind) {
        case K::Invert:
            channel_ = [](float* v) {
                for (int i = 0; i < 4; ++i) v[i] = 1 - clamp01(v[i]);
            };
            break;
        case K::Posterize:
            channel_ = [adj, stored](float* v) {
                for (int i = 0; i < 4; ++i) v[i] = 1 - posterize(1 - v[i], adj->levels, stored);
            };
            break;
        case K::Threshold:
            channel_ = [adj](float* v) {
                const float paper = 1 - clamp01(v[3]);
                const float l = rgbToGray({(1 - clamp01(v[0])) * paper, (1 - clamp01(v[1])) * paper, (1 - clamp01(v[2])) * paper});
                const bool black = std::round(l * 255.f) < static_cast<float>(adj->threshold);
                v[0] = v[1] = v[2] = 0;
                v[3] = black ? 1.f : 0.f;
            };
            break;
        case K::BrightnessContrast: {
            std::vector<float> t;
            if (a.legacy && depth) { // calque : sans table, qui mêlerait les deux côtés de la coupure du Contraste 100
                channel_ = [curve = legacyBrightness(legacyBrightnessLine(a.brightness, a.contrast, depth, false))](float* v) {
                    for (int i = 0; i < 4; ++i) v[i] = 1 - curve(1 - v[i]);
                };
                break;
            }
            if (a.legacy) { // la commande pivote sur 128 en encre, donc 127 de luminosité
                std::array<float, 4> line = legacyBrightnessLine(a.brightness, a.contrast, {});
                line[2] = 1.f - kNeutral;
                const auto curve = legacyBrightness(line);
                t.resize(kLut);
                for (int k = 0; k < kLut; ++k) t[static_cast<size_t>(k)] = curve(step(k, kLut));
            } else {
                t = modernTable(a.brightness, a.contrast);
            }
            channel_ = [t = std::move(t)](float* v) {
                for (int i = 0; i < 4; ++i) v[i] = 1 - lookup(t, 1 - v[i]);
            };
            break;
        }
        case K::Desaturate:
        case K::HueSaturation:
        case K::ColorBalance: {
            // Sur le cyan, le magenta et le jaune ; le noir reste
            if (a.kind == K::HueSaturation && a.colorize) break;
            std::function<Rgb(const Rgb&)> rgb = fn;
            if (hueSat) rgb = [hs = HueSat(a, std::nullopt)](const Rgb& v) { return hs(v); };
            channel_ = [rgb](float* v) {
                const Rgb o = rgb({1 - v[0], 1 - v[1], 1 - v[2]});
                for (size_t i = 0; i < 3; ++i) v[i] = clamp01(1 - o[i]);
            };
            break;
        }
        default: break;
        }
        if (channel_)
            fn = [op = channel_, space](const Rgb& v) {
                std::array<float, 4> ink = rgbToCmyk(v, space.get());
                op(ink.data());
                return cmykToRgb(ink, space.get());
            };
    }
    if (fn) pixel_ = [fn = std::move(fn)](const Rgb& v, int, int) { return fn(v); };
}

void NativeAdjustment::rgba(float* px, int n, int x, int y) const
{
    if (!pixel_) return;
    for (int i = 0; i < n; ++i, px += 4) {
        if (px[3] <= 0.f) continue;
        const Rgb o = pixel_({px[0], px[1], px[2]}, x + i, y);
        std::copy_n(o.data(), 3, px);
    }
}

std::shared_ptr<const NativeAdjustment> preparedAdjustment(const std::shared_ptr<const Adjustment>& a, const DocumentColor& c, NativeAdjustment::Use use)
{
    struct Entry {
        std::shared_ptr<const Adjustment> source;
        PixelFormat format;
        const CmykSpace* cmyk;
        bool gamma22;
        NativeAdjustment::Use use;
        std::shared_ptr<const NativeAdjustment> made;
    };
    static std::mutex lock;
    static std::vector<Entry> cache;
    const bool gamma22 = Transfer::grayGamma22(c);
    const std::lock_guard g(lock);
    for (const Entry& e : cache)
        if (e.source == a && e.format == c.format && e.cmyk == c.cmyk.get() && e.gamma22 == gamma22 && e.use == use) return e.made;
    if (cache.size() >= 32) cache.erase(cache.begin());
    cache.push_back({a, c.format, c.cmyk.get(), gamma22, use, std::make_shared<const NativeAdjustment>(*a, c, use)});
    return cache.back().made;
}

// ---------------------------------------------------------------- sur les pixels d'un calque

Rect mapRgbaRows(Plane& layer, const Rect& docBounds, const Mask& selection, const std::function<void(float*, int, int, int)>& fn)
{
    const std::shared_ptr<const DocumentColor> c = layer.pixels.color();
    Rect area = layer.pixels.bounds();
    const bool masked = !selection.empty();
    if (masked) area = area.intersected(selection.bounds().translated(-layer.x, -layer.y));
    if (area.empty()) return {};
    std::vector<uint64_t> keys;
    for (const auto& [key, t] : layer.pixels.tiles()) keys.push_back(key);
    std::vector<TileBuffer> done(keys.size());
    parallelFor(keys.size(), [&](size_t i) {
        const int tx = tileKeyX(keys[i]), ty = tileKeyY(keys[i]);
        const Rect part = area.intersected({tx * kTile, ty * kTile, kTile, kTile});
        if (part.empty()) return;
        std::vector<float> before(static_cast<size_t>(part.w) * static_cast<size_t>(part.h) * 4), after;
        readRgba(layer.pixels, c.get(), part, before.data());
        after = before;
        std::vector<uint8_t> cover(static_cast<size_t>(part.w));
        for (int y = 0; y < part.h; ++y) {
            float* o = after.data() + static_cast<size_t>(y) * static_cast<size_t>(part.w) * 4;
            const float* b = before.data() + (o - after.data());
            fn(o, part.w, part.x + layer.x, part.y + y + layer.y);
            if (!masked) continue;
            selection.readRow(part.y + y + layer.y, part.x + layer.x, part.w, cover.data());
            for (int x = 0; x < part.w; ++x) {
                if (cover[static_cast<size_t>(x)] == 255) continue;
                const float k = cover[static_cast<size_t>(x)] / 255.f;
                for (int n = 0; n < 4; ++n) o[x * 4 + n] = k <= 0 ? b[x * 4 + n] : b[x * 4 + n] * (1 - k) + o[x * 4 + n] * k;
            }
        }
        // La tuile seule, dans un tampon à part : la table des tuiles n'est changée qu'à la fin
        done[i].setTile(tx, ty, layer.pixels.tiles().at(keys[i]));
        writeRgba(done[i], c.get(), part, after.data(), before.data());
    });
    for (size_t i = 0; i < keys.size(); ++i)
        if (!done[i].tiles().empty()) layer.pixels.setTile(tileKeyX(keys[i]), tileKeyY(keys[i]), done[i].tiles().begin()->second);
    return area.translated(layer.x, layer.y).intersected(docBounds);
}

Rect mapRgbaArea(Plane& layer, const Rect& docBounds, const Mask& selection, const std::function<void(std::vector<std::array<float, 4>>&, Rect)>& fn,
                 std::optional<Rect> only)
{
    const std::shared_ptr<const DocumentColor> c = layer.pixels.color();
    // Le contenu seul, comme PhotoCraft : le vide autour fausserait le voisinage
    const Rect area = only.value_or(contentBounds(layer).translated(-layer.x, -layer.y));
    if (area.empty()) return {};
    std::vector<std::array<float, 4>> px(static_cast<size_t>(area.w) * static_cast<size_t>(area.h));
    readRgba(layer.pixels, c.get(), area, px.front().data());
    const std::vector<std::array<float, 4>> before = px;
    fn(px, area);
    if (!selection.empty()) {
        std::vector<uint8_t> cover(static_cast<size_t>(area.w));
        for (int y = 0; y < area.h; ++y) {
            selection.readRow(area.y + y + layer.y, area.x + layer.x, area.w, cover.data());
            for (int x = 0; x < area.w; ++x) {
                const size_t i = static_cast<size_t>(y) * static_cast<size_t>(area.w) + static_cast<size_t>(x);
                const float k = cover[static_cast<size_t>(x)] / 255.f;
                if (k < 1)
                    for (size_t n = 0; n < 4; ++n) px[i][n] = k <= 0 ? before[i][n] : before[i][n] * (1 - k) + px[i][n] * k;
            }
        }
    }
    writeRgba(layer.pixels, c.get(), area, px.front().data(), before.front().data());
    return area.translated(layer.x, layer.y).intersected(docBounds);
}

Rect applyNativeAdjustment(Plane& layer, const Rect& docBounds, const Adjustment& adj, const Mask& selection)
{
    const std::shared_ptr<const DocumentColor> c = layer.pixels.color();
    const NativeAdjustment made(adj, *c, NativeAdjustment::Use::Command);
    if (c->format.coverage && adj.kind == Adjustment::Kind::Invert) {
        // Les tuiles absentes d'un masque valent son fond. Sans sélection, inverser le fond
        // et les tuiles stockées suffit, même pour un masque blanc couvrant un grand document.
        if (selection.empty()) {
            mapNativeRows(layer.pixels, *c, layer.pixels.bounds(), [](float* px, int n, int, int) {
                for (int i = 0; i < n; ++i) px[2 * i] = 1.f - clamp01(px[2 * i]);
                return true;
            });
            const auto v = static_cast<uint8_t>(255 - layer.pixels.fillValue().r);
            layer.pixels.setFillValue({v, v, v, 255});
            return docBounds;
        }
        // Une sélection ne change pas le fond. Matérialiser les seules tuiles qu'elle touche,
        // en tenant compte du décalage d'un masque non lié.
        for (int y = 0; y < selection.tilesY(); ++y)
            for (int x = 0; x < selection.tilesX(); ++x) {
                if (!selection.tile(x, y)) continue;
                const Rect part = docBounds.intersected({x * kTile, y * kTile, kTile, kTile}).translated(-layer.x, -layer.y);
                if (part.empty()) continue;
                for (int ty = floorDiv(part.y, kTile); ty <= floorDiv(part.bottom() - 1, kTile); ++ty)
                    for (int tx = floorDiv(part.x, kTile); tx <= floorDiv(part.right() - 1, kTile); ++tx)
                        if (!layer.pixels.tile(tx, ty)) layer.pixels.writable(tx, ty);
            }
    }
    if (!made.onChannels()) return mapRgbaRows(layer, docBounds, selection, [&made](float* px, int n, int x, int y) { made.rgba(px, n, x, y); });
    Rect area = layer.pixels.bounds();
    if (!selection.empty()) area = area.intersected(selection.bounds().translated(-layer.x, -layer.y));
    if (area.empty()) return {};
    const size_t channels = static_cast<size_t>(c->format.channels()), colors = channels - 1;
    mapNativeRows(layer.pixels, *c, area, [&](float* px, int n, int x, int y) {
        std::vector<uint8_t> cover(static_cast<size_t>(n), 255);
        if (!selection.empty()) selection.readRow(y + layer.y, x + layer.x, n, cover.data());
        bool changed = false;
        for (size_t i = 0; i < static_cast<size_t>(n); ++i, px += channels) {
            if (!cover[i]) continue;
            float o[4] = {0, 0, 0, 0};
            std::copy_n(px, colors, o);
            made.channels(o);
            const float k = cover[i] / 255.f;
            for (size_t v = 0; v < colors; ++v) px[v] = px[v] * (1 - k) + o[v] * k;
            changed = true;
        }
        return changed;
    });
    return area.translated(layer.x, layer.y).intersected(docBounds);
}

namespace {

// Bruit uniforme dans [0, 1) d'un nœud de la grille, sur 24 bits pour rester exact en float
float grainHash(int i, int j, uint32_t seed)
{
    uint32_t v = static_cast<uint32_t>(i) * 0x8da6b343u ^ static_cast<uint32_t>(j) * 0xd8163841u ^ seed * 0xcb1ab31fu;
    v ^= v >> 13;
    v *= 0x5bd1e995u;
    v ^= v >> 15;
    return static_cast<float>(v >> 8) / 16777216.f;
}

// Bruit de valeur centré sur 0. La division garde la même dispersion au centre et aux coins d'une cellule.
float grainValue(float x, float y, uint32_t seed)
{
    const float x0 = std::floor(x), y0 = std::floor(y), tx = x - x0, ty = y - y0;
    const float sx = tx * tx * (3.f - 2.f * tx), sy = ty * ty * (3.f - 2.f * ty);
    const int i = static_cast<int>(x0), j = static_cast<int>(y0);
    const float a = grainHash(i, j, seed), b = grainHash(i, j + 1, seed);
    const float top = a + (grainHash(i + 1, j, seed) - a) * sx, bottom = b + (grainHash(i + 1, j + 1, seed) - b) * sx;
    const auto axis = [](float s) { return (1.f - s) * (1.f - s) + s * s; };
    return (top + (bottom - top) * sy - 0.5f) / std::sqrt(axis(sx) * axis(sy));
}

// Cellule d'un pixel : la position reste entière, sans passer par un float
float grainOctave(int x, int y, float invCell, uint32_t seed)
{
    return invCell == 1.f ? grainHash(x, y, seed) - 0.5f : grainValue(static_cast<float>(x) * invCell, static_cast<float>(y) * invCell, seed);
}

} // namespace

GrainNoise::GrainNoise(const Adjustment& a, const Rect& canvas)
{
    const auto percent = [](float v) { return std::isfinite(v) ? std::clamp(v, 0.f, 100.f) / 100.f : 0.f; };
    const float scale = percent(a.grainSize) * static_cast<float>(std::min(canvas.w, canvas.h)) * static_cast<float>(1 << a.reduced), growth = scale / 1900.f;
    amount_ = percent(a.grainAmount) * 0.557f / (1.f + std::max(scale - 300.f, 0.f) / 600.f);
    invCell_ = 1.f / (1.f + growth);
    invFineCell_ = 1.f / (1.f + growth / 2.3f);
    roughness_ = percent(a.grainRoughness);
    seed_ = static_cast<uint32_t>(a.grainSeed);
    reduced_ = a.reduced;
}

void GrainNoise::rgba(float* px, int n, int x, int y, bool hdr) const
{
    if (amount_ <= 0.f) return;
    const auto power = [](float v, float e) { return std::copysign(std::pow(std::abs(v), e), v); };
    for (int i = 0; i < n; ++i, px += 4) {
        const Rgb c{px[0], px[1], px[2]};
        if (px[3] <= 0.f || c == Rgb{0, 0, 0} || c == Rgb{1, 1, 1}) continue;
        const Rgb enc = hdr ? each(c, [&](float v) { return power(v, 1.f / 2.2f); }) : c;
        const float l = lum(enc), tone = clamp01(21.f * std::min(std::abs(l), std::abs(1.f - l)));
        const auto noise = [this](int u, int v) {
            const float coarse = grainOctave(u, v, invCell_, seed_) * 2.f, fine = grainOctave(u, v, invFineCell_, seed_ + 7u);
            return coarse + (fine - coarse) * roughness_;
        };
        float grain = 0;
        if (reduced_ == 0) grain = noise(x + i, y);
        else {
            const int side = 1 << reduced_;
            for (int v = 0; v < side; ++v)
                for (int u = 0; u < side; ++u) grain += noise((x + i) * side + u, y * side + v);
            grain /= static_cast<float>(side * side);
        }
        const float delta = grain * amount_ * tone;
        for (int k = 0; k < 3; ++k) px[k] = hdr ? power(enc[k] + delta, 2.2f) : clamp01(enc[k] + delta);
    }
}

} // namespace img

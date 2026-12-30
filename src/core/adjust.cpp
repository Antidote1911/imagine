#include "adjust.h"
#include "core/vibrancetables.h"

#include "adjustnative.h"

#include "camerasettings.h"
#include "developlayer.h"
#include "layer.h"
#include "parallel.h"
#include "translate.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <format>
#include <limits>
#include <random>
#include <tuple>
#include <type_traits>
#include <vector>

namespace img {

namespace {

constexpr float kBrightnessKnee = 126.0f / 255.0f;
constexpr float kBrightnessEaseFrom = 109.5f;

float wrap(float v, float m)
{
    const float r = std::fmod(v, m);
    return r < 0 ? r + m : r;
}

// ------------------------------------------------------------------ Luminosité (PhotoCraft, tone.rs)

// Courbe de Luminosité à +150, ajustée sur la rampe 8 bits de Photoshop
float brightness150(float x)
{
    constexpr float S = 2.585f, C = 0.131f, D = 0.4f / 255.0f, X1 = 52.0f / 255.0f, X2 = 168.0f / 255.0f;
    const auto tail = [](float v) { return 1.0f - D * (std::exp((1.0f - v) / C) - 1.0f); };
    x = std::clamp(x, 0.0f, 1.0f);
    if (x <= X1) return S * x;
    if (x >= X2) return std::min(tail(x), 1.0f);
    const float y1 = S * X1, y2 = tail(X2), m2 = D / C * std::exp((1.0f - X2) / C);
    const float h = X2 - X1, t = (x - X1) / h, t2 = t * t, t3 = t2 * t;
    return (2 * t3 - 3 * t2 + 1) * y1 + (t3 - 2 * t2 + t) * h * S + (-2 * t3 + 3 * t2) * y2 + (t3 - t2) * h * m2;
}

// La courbe relevée : une droite de pente s = 1,375^(b/50) jusqu'au genou (sortie 126), puis un raccord
// d'Hermite (ou une puissance au-delà de +110) jusqu'au blanc, fondue vers brightness150 après +109,5
struct Brightness {
    float s, e, x0, alpha, toward150;
    bool hermite;
    explicit Brightness(float b)
    {
        s = std::pow(1.375f, b / 50.0f);
        e = 1.0f / (1.0f + 0.084f * b);
        x0 = std::min(kBrightnessKnee / s, 1.0f);
        const float secant = (1.0f - kBrightnessKnee) / std::max(1.0f - x0, 1e-6f);
        alpha = s / secant;
        const float beta = e / secant;
        hermite = alpha * alpha + beta * beta <= 9.0f;
        toward150 = std::clamp((b - kBrightnessEaseFrom) / (150.0f - kBrightnessEaseFrom), 0.0f, 1.0f);
    }
    float roll(float x) const
    {
        const float y0 = kBrightnessKnee;
        if (x <= x0) return std::min(y0, s * x);
        const float h = std::max(1.0f - x0, 1e-6f), t = std::clamp((x - x0) / h, 0.0f, 1.0f);
        float y;
        if (hermite) {
            const float t2 = t * t, t3 = t2 * t;
            y = (2 * t3 - 3 * t2 + 1) * y0 + (t3 - 2 * t2 + t) * h * s + (-2 * t3 + 3 * t2) + (t3 - t2) * h * e;
        } else {
            y = 1.0f - (1.0f - y0) * std::pow(1.0f - t, alpha);
        }
        return std::clamp(y, 0.0f, 1.0f);
    }
    float raised(float x) const
    {
        const float y = roll(x);
        if (toward150 <= 0) return y;
        const float target = brightness150(x), held = std::min(y, target);
        return std::clamp(held + toward150 * (target - held), 0.0f, 1.0f);
    }
};

// Table de Luminosité/Contraste moderne sur 256 niveaux : luminosité, puis contraste
std::array<uint8_t, 256> brightnessContrastLut(float brightness, float contrast, bool legacy, bool layer)
{
    const auto [pre, k, pivot, post] = legacyBrightnessLine(brightness, contrast, layer ? std::optional(SampleType::U8) : std::nullopt);
    std::array<uint8_t, 256> lut{};
    for (int i = 0; i < 256; ++i) {
        const float v = i / 255.0f;
        float out;
        if (legacy) {
            out = std::clamp((v + pre - pivot) * k + pivot + post, 0.0f, 1.0f);
        } else {
            out = modernContrast(modernBrightness(v, brightness), contrast);
        }
        lut[i] = static_cast<uint8_t>(std::lround(std::clamp(out, 0.0f, 1.0f) * 255.0f));
    }
    return lut;
}

// ------------------------------------------------------------------ TSL (PhotoCraft, color.rs)

void rgbToHsl(const float c[3], float& h, float& s, float& l)
{
    const float mx = std::max({c[0], c[1], c[2]}), mn = std::min({c[0], c[1], c[2]});
    l = (mx + mn) / 2;
    if (std::abs(mx - mn) < 1e-7f) {
        h = s = 0;
        return;
    }
    const float d = mx - mn;
    s = l > 0.5f ? d / (2 - mx - mn) : d / (mx + mn);
    if (mx == c[0]) h = wrap((c[1] - c[2]) / d, 6.0f);
    else if (mx == c[1]) h = (c[2] - c[0]) / d + 2;
    else h = (c[0] - c[1]) / d + 4;
    h /= 6;
}

void hueRgb(float h, float p, float q, float out[3])
{
    const auto f = [p, q](float t) {
        t = wrap(t, 1.0f);
        if (t < 1.0f / 6) return p + (q - p) * 6 * t;
        if (t < 0.5f) return q;
        if (t < 2.0f / 3) return p + (q - p) * (2.0f / 3 - t) * 6;
        return p;
    };
    out[0] = f(h + 1.0f / 3);
    out[1] = f(h);
    out[2] = f(h - 1.0f / 3);
}

void hslToRgb(float h, float s, float l, float out[3])
{
    if (s <= 0) {
        out[0] = out[1] = out[2] = l;
        return;
    }
    const float q = l < 0.5f ? l * (1 + s) : l + s - l * s;
    hueRgb(h, 2 * l - q, q, out);
}

// La luminosité d'une plage, après le global : vers la couche la plus claire (relevée) ou la plus sombre
void rangeLightness(float c[3], float l)
{
    l = std::clamp(l, -1.0f, 1.0f);
    const float target = l > 0 ? std::max({c[0], c[1], c[2]}) : std::min({c[0], c[1], c[2]});
    for (int i = 0; i < 3; ++i) c[i] += (target - c[i]) * std::abs(l);
}

// Teinte/Saturation : luminosité d'abord, puis rotation de la teinte et échelle de la saturation ; la
// saturation d'une plage multiplie celle du global ; « Redéfinir » construit la couleur à la luminosité
// éclaircie ou assombrie
void hueSaturation(float c[3], float hue, float s, float rangeS, float rangeL, float l, bool colorize)
{
    const auto lighten = [l](float v) { return l > 0 ? v + (1 - v) * l : v * (1 + l); };
    float hh, ss, ll;
    if (colorize) {
        rgbToHsl(c, hh, ss, ll);
        hslToRgb(wrap(hue, 360.0f) / 360.0f, std::min(std::abs(s), 1.0f), lighten(ll), c);
        return;
    }
    float lc[3] = {lighten(c[0]), lighten(c[1]), lighten(c[2])};
    rangeLightness(lc, rangeL); // avant la teinte et la saturation, comme Photoshop
    rgbToHsl(lc, hh, ss, ll);
    hh = wrap(hh + hue / 360.0f, 1.0f);
    const auto scale = [](float v, float by) { return by > 0 ? v / std::max(1 - by, 1.0f / 512) : v * (1 + by); };
    ss = std::clamp(scale(scale(ss, s), rangeS), 0.0f, 1.0f);
    hslToRgb(hh, ss, ll, c);
}

// ------------------------------------------------------------------ couleur (PhotoCraft, mesuré sur Photoshop)

float srgbToLinear(float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); }
float linearToSrgb(float v) { return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1 / 2.4f) - 0.055f; }

constexpr float kSrgbToXyz[3][3] = {{0.436074f, 0.385064f, 0.143080f}, {0.222504f, 0.716878f, 0.060618f}, {0.013932f, 0.097104f, 0.714173f}};
constexpr float kXyzToSrgb[3][3] = {{3.133856f, -1.616867f, -0.490615f}, {-0.978768f, 1.916142f, 0.033454f}, {0.071945f, -0.228991f, 1.405243f}};
constexpr float kD50[3] = {0.96422f, 1.0f, 0.82521f};

float lum3(const float c[3]) { return 0.3f * c[0] + 0.59f * c[1] + 0.11f * c[2]; }

// SetLum + ClipColor du W3C (comme le mode de fusion Luminosité)
void setLum3(float c[3], float l)
{
    const float d = l - lum3(c);
    for (int i = 0; i < 3; ++i) c[i] += d;
    const float L = lum3(c), n = std::min({c[0], c[1], c[2]}), x = std::max({c[0], c[1], c[2]});
    for (int i = 0; i < 3; ++i) {
        if (n < 0 && L - n > 1e-9f) c[i] = L + (c[i] - L) * L / (L - n);
        if (x > 1 && x - L > 1e-9f) c[i] = L + (c[i] - L) * (1 - L) / (x - L);
    }
}

float bwGray(const float c[3], const std::array<float, 6>& weights)
{
    // Part grise (plus petite couche), part secondaire (moyenne − plus petite) et primaire (plus grande −
    // moyenne) ; les curseurs pèsent les deux parts colorées
    const float r = c[0], g = c[1], b = c[2];
    const float mx = std::max({r, g, b}), mn = std::min({r, g, b}), mid = r + g + b - mx - mn;
    const int primary = (r >= g && r >= b) ? 0 : (g >= b ? 2 : 4);
    const int secondary = (b <= r && b <= g) ? 1 : (r <= g ? 3 : 5);
    return mn + (mid - mn) * weights[secondary] / 100 + (mx - mid) * weights[primary] / 100;
}

float balanceChannel(const std::array<std::array<float, 3>, 3>& tonesIn, bool preserve, int ch, float v)
{
    // Les trois plages se ramènent à des Niveaux par couche : point noir, point blanc, gamma des tons moyens
    std::array<std::array<float, 3>, 3> t{};
    for (int i = 0; i < 3; ++i)
        for (int k = 0; k < 3; ++k) t[i][k] = std::isfinite(tonesIn[i][k]) ? std::clamp(tonesIn[i][k], -100.0f, 100.0f) : 0.0f;
    const auto mx = [](const std::array<float, 3>& a) { return std::max({a[0], a[1], a[2]}); };
    const auto mn = [](const std::array<float, 3>& a) { return std::min({a[0], a[1], a[2]}); };
    const auto& sh = t[0];
    const auto& mi = t[1];
    const auto& hi = t[2];
    float black, white, m;
    if (preserve) {
        black = mx(sh) - sh[ch];
        white = hi[ch] - mn(hi);
        m = mi[ch] - (mx(mi) + mn(mi)) / 2;
    } else {
        black = std::max(-sh[ch], 0.0f);
        white = std::max(hi[ch], 0.0f);
        m = mi[ch] + (sh[ch] + hi[ch]) / 2;
    }
    const float gamma = std::pow(2.0f, m / 100), e = 1 / std::max(gamma, 0.01f);
    const float b = black / 255, w = 1 - white / 255;
    v = std::isfinite(v) ? std::clamp(v, 0.0f, 1.0f) : 0.0f;
    if (v >= w) return 1;
    if (v <= b) return 0;
    const float u = (v - b) / (w - b);
    if (gamma > 1) {
        // Un gamma > 1 part avec la pente 2^gamma et rejoint la courbe par une jonction d'Hermite
        const float s0 = std::pow(2.0f, gamma);
        const float u0 = std::min(2 * std::pow(s0, 1 / (e - 1)), 1.0f);
        if (!std::isnan(u0) && u0 > 0 && u < u0) {
            const float p = std::pow(u0, e), d = e * std::pow(u0, e - 1);
            const float x = u / u0, x2 = x * x, x3 = x2 * x;
            return std::clamp((x3 - 2 * x2 + x) * u0 * s0 + (3 * x2 - 2 * x3) * p + (x3 - x2) * u0 * d, 0.0f, 1.0f);
        }
    }
    return std::pow(u, e);
}

// Correction sélective : chaque gamme déplace les encres cyan, magenta, jaune (1 − R, V, B) de son pourcentage, plus
// son noir (encre + noir + encre × noir), selon l'appartenance de la couleur à la gamme. Relative : proportionnel à
// l'encre présente. Une gamme ne retire pas plus d'encre qu'il n'y en a et n'en ajoute pas plus que la place restante.
void selective(float c[3], bool relative, const std::array<std::array<float, 4>, 9>& adj)
{
    const float mx = std::max({c[0], c[1], c[2]}), mn = std::min({c[0], c[1], c[2]}), mid = c[0] + c[1] + c[2] - mx - mn;
    const auto top = [&](int i) { return c[i] >= mx ? mx - mid : 0.0f; };
    const auto bottom = [&](int i) { return c[i] <= mn ? mid - mn : 0.0f; };
    const float w[9] = {top(0),
                        bottom(2),
                        top(1),
                        bottom(0),
                        top(2),
                        bottom(1),
                        std::max((mn - 0.5f) * 2, 0.0f),
                        std::clamp(1 - std::abs(mx - 0.5f) - std::abs(mn - 0.5f), 0.0f, 1.0f),
                        std::max((0.5f - mx) * 2, 0.0f)};
    float delta[3] = {0, 0, 0};
    for (int r = 0; r < 9; ++r) {
        if (w[r] <= 0) continue;
        for (int i = 0; i < 3; ++i) {
            const float ink = 1 - c[i];
            const float a = adj[r][i] / 100, k = adj[r][3] / 100;
            const float d = (a + k + a * k) * (relative ? ink : 1.0f);
            delta[i] += std::min(std::max(d, std::min(-ink, 0.0f)), std::max(1 - ink, 0.0f)) * w[r];
        }
    }
    for (int i = 0; i < 3; ++i) c[i] = std::clamp(c[i] - delta[i], 0.0f, 1.0f);
}

// Couleur d'une table 3D en c (0..1), tétraédrique ou trilinéaire
void sampleLut(const std::vector<float>& lut, int n, const float c[3], bool tetra, float out[3])
{
    if (n < 2 || lut.size() < static_cast<size_t>(n) * n * n * 3) {
        for (int i = 0; i < 3; ++i) out[i] = c[i];
        return;
    }
    const float m = static_cast<float>(n - 1);
    float pos[3], f[3];
    int i0[3];
    for (int k = 0; k < 3; ++k) {
        pos[k] = std::clamp(c[k], 0.0f, 1.0f) * m;
        i0[k] = std::min(static_cast<int>(std::floor(pos[k])), n - 2);
        f[k] = pos[k] - i0[k];
    }
    const auto at = [&](int dr, int dg, int db, int k) {
        return lut[((static_cast<size_t>(i0[2] + db) * n + i0[1] + dg) * n + i0[0] + dr) * 3 + k];
    };
    const float fr = f[0], fg = f[1], fb = f[2];
    for (int k = 0; k < 3; ++k) {
        if (tetra) {
            const float c000 = at(0, 0, 0, k), c111 = at(1, 1, 1, k);
            float v;
            if (fr > fg) {
                if (fg > fb) v = (1 - fr) * c000 + (fr - fg) * at(1, 0, 0, k) + (fg - fb) * at(1, 1, 0, k) + fb * c111;
                else if (fr > fb) v = (1 - fr) * c000 + (fr - fb) * at(1, 0, 0, k) + (fb - fg) * at(1, 0, 1, k) + fg * c111;
                else v = (1 - fb) * c000 + (fb - fr) * at(0, 0, 1, k) + (fr - fg) * at(1, 0, 1, k) + fg * c111;
            } else if (fb > fg) {
                v = (1 - fb) * c000 + (fb - fg) * at(0, 0, 1, k) + (fg - fr) * at(0, 1, 1, k) + fr * c111;
            } else if (fb > fr) {
                v = (1 - fg) * c000 + (fg - fb) * at(0, 1, 0, k) + (fb - fr) * at(0, 1, 1, k) + fr * c111;
            } else {
                v = (1 - fg) * c000 + (fg - fr) * at(0, 1, 0, k) + (fr - fb) * at(1, 1, 0, k) + fb * c111;
            }
            out[k] = v;
        } else {
            const auto lerp = [](float a, float b, float t) { return a + (b - a) * t; };
            const float c00 = lerp(at(0, 0, 0, k), at(1, 0, 0, k), fr), c10 = lerp(at(0, 1, 0, k), at(1, 1, 0, k), fr);
            const float c01 = lerp(at(0, 0, 1, k), at(1, 0, 1, k), fr), c11 = lerp(at(0, 1, 1, k), at(1, 1, 1, k), fr);
            out[k] = lerp(lerp(c00, c10, fg), lerp(c01, c11, fg), fb);
        }
    }
}

std::array<float, 3> toLab(const float c[3])
{
    float lin[3], xyz[3];
    for (int i = 0; i < 3; ++i) lin[i] = srgbToLinear(c[i]);
    for (int i = 0; i < 3; ++i) xyz[i] = kSrgbToXyz[i][0] * lin[0] + kSrgbToXyz[i][1] * lin[1] + kSrgbToXyz[i][2] * lin[2];
    constexpr float e = 6.0f / 29;
    const auto f = [e](float t) { return t > e * e * e ? std::cbrt(t) : t / (3 * e * e) + 4.0f / 29; };
    const float fx = f(xyz[0] / kD50[0]), fy = f(xyz[1] / kD50[1]), fz = f(xyz[2] / kD50[2]);
    return {116 * fy - 16, 500 * (fx - fy), 200 * (fy - fz)};
}

std::array<float, 3> fromLab(const float lab[3])
{
    const float fy = (lab[0] + 16) / 116, fx = fy + lab[1] / 500, fz = fy - lab[2] / 200;
    constexpr float e = 6.0f / 29;
    const auto finv = [e](float t) { return t > e ? t * t * t : 3 * e * e * (t - 4.0f / 29); };
    const float xyz[3] = {finv(fx) * kD50[0], finv(fy) * kD50[1], finv(fz) * kD50[2]};
    std::array<float, 3> out{};
    for (int i = 0; i < 3; ++i)
        out[i] = linearToSrgb(std::clamp(kXyzToSrgb[i][0] * xyz[0] + kXyzToSrgb[i][1] * xyz[1] + kXyzToSrgb[i][2] * xyz[2], 0.0f, 1.0f));
    return out;
}

// Vibrance en lumière linéaire (TSV) : garde la teinte, renforce les couleurs peu saturées, épargne les tons chair
float hsvHue(const float c[3], float mx, float mn)
{
    const float d = mx - mn;
    float h;
    if (mx == c[0]) {
        h = std::fmod((c[1] - c[2]) / d, 6.0f);
        if (h < 0) h += 6;
    } else if (mx == c[1]) {
        h = (c[2] - c[0]) / d + 2;
    } else {
        h = (c[0] - c[1]) / d + 4;
    }
    return h * 60;
}

float vibranceSkin(float h)
{
    if (h <= 30) return 1;
    if (h < 45) return (45 - h) / 15;
    if (h < 300) return 0;
    return (h - 300) / 60;
}

} // namespace

// Vibrance positive, d'après les relevés de PhotoCraft #26731 : le gain s'annule sur les gris et à pleine saturation,
// avec une courbe plus douce pour les tons chair (chair : part de 0 à 1)
float vibranceBoost(float v, float t, float mx, float skinShare)
{
    const float x = 1 - t, z = std::max(1 - mx, 0.0f);
    const float ordinary = 0.85f * t + x * (0.14f + z * (0.17f + v * (1.87f - 1.59f * t + 0.42f * z)));
    const float skin = 0.83f * t + x * (t * (1.459f * v - 1.826f) + z * (0.626f * v + 0.299f * t));
    return std::min(t + v * t * x * std::max(ordinary + skinShare * (skin - ordinary), 0.0f), 1.0f);
}

// Vibrance négative : la saturation qui reste s'éteint dans les ombres les plus profondes (maximum sous 1/16)
float vibranceReduced(float v, float t, float mx)
{
    const float a = -v, shadow = std::max(1 - mx * 16, 0.0f);
    return t * (1 - a / 4) * (1 - a + a * t * (1 + t) / 2) * (1 + v * shadow * shadow);
}

float gradientMapNoise(int x, int y)
{
    uint32_t h = static_cast<uint32_t>(x) * 0x8da6b343u ^ static_cast<uint32_t>(y) * 0xd8163841u ^ 0x9e3779b9u;
    h ^= h >> 15;
    h *= 0x2c1b3c6du;
    h ^= h >> 12;
    const float a = static_cast<float>(h & 0xffff) / 65536 - 0.5f, b = static_cast<float>(h >> 16) / 65536 - 0.5f;
    return a + 0.38f * b;
}

float gradientMapNoiseAmplitude(float slope)
{
    // Droites entre des points relevés : deux pixels voisins de part et d'autre d'un point ont le même grain
    static constexpr float kKnots[8][2] = {{0, 0.50f}, {0.50f, 1.425f}, {1, 2.12f}, {1.45f, 2.39f}, {1.75f, 3.60f}, {2.20f, 3.70f}, {2.454f, 3.70f}, {4.05f, 8.29f}};
    const float s = std::max(slope, 0.f);
    for (int i = 0; i < 7; ++i)
        if (s < kKnots[i + 1][0])
            return kKnots[i][1] + (kKnots[i + 1][1] - kKnots[i][1]) * (s - kKnots[i][0]) / (kKnots[i + 1][0] - kKnots[i][0]);
    return kKnots[7][1];
}

namespace {

void vibranceLinear(float c[3], float v)
{
    const float mx = std::max({c[0], c[1], c[2]}), mn = std::min({c[0], c[1], c[2]});
    if (mx <= 0 || mx - mn <= 1e-9f) return;
    const float t = 1 - mn / mx;
    const float shape = t * (1 - t) * (2 - t + t * t) * mx * std::max(1 - mx, 0.0f);
    float t2, v2;
    if (v < 0) {
        const float a = -v;
        t2 = vibranceReduced(v, t, mx);
        v2 = mx - a * shape;
    } else {
        t2 = vibranceBoost(v, t, mx, vibranceSkin(hsvHue(c, mx, mn)));
        v2 = mx + v / 4 * shape;
    }
    const float m2 = v2 * (1 - t2), k = (v2 - m2) / (mx - mn);
    for (int i = 0; i < 3; ++i) c[i] = m2 + (c[i] - mn) * k;
}

// ------------------------------------------------------------------ application

uint8_t toByte(float v)
{
    return static_cast<uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
}

// Le déplacement de Remplacement de couleur (teinte ±180, saturation et luminosité ±100), dosé par k
void replaceShift(float c[3], float k, float hueShift, float saturation, float lightness)
{
    // Le même calcul que Teinte/Saturation : un gris reste gris (PhotoCraft #26043)
    float o[3] = {std::clamp(c[0], 0.0f, 1.0f), std::clamp(c[1], 0.0f, 1.0f), std::clamp(c[2], 0.0f, 1.0f)};
    hueSaturation(o, hueShift, saturation / 100, 0, 0, lightness / 100, false);
    for (int i = 0; i < 3; ++i) c[i] = std::clamp(c[i] + (o[i] - c[i]) * k, 0.0f, 1.0f);
}

std::array<float, 3> vibranceThenSaturation(const std::array<float, 3>& c, float vibrance, float saturation)
{
    // En lumière linéaire : Vibrance, puis Saturation vers le gris 0,288 R + 0,712 G
    float l[3] = {srgbToLinear(c[0]), srgbToLinear(c[1]), srgbToLinear(c[2])};
    const float v = std::clamp(vibrance / 100, -1.0f, 1.0f), sat = std::clamp(saturation / 100, -1.0f, 1.0f);
    if (v != 0) vibranceLinear(l, v);
    if (sat != 0) {
        const float g = 0.288f * l[0] + 0.712f * l[1];
        for (float& x : l) x = std::clamp(g + (1 + sat) * (x - g), 0.0f, 1.0f);
    }
    return {linearToSrgb(std::clamp(l[0], 0.0f, 1.0f)), linearToSrgb(std::clamp(l[1], 0.0f, 1.0f)), linearToSrgb(std::clamp(l[2], 0.0f, 1.0f))};
}

// Le réglage préparé : une table par couche quand il agit couche par couche, sinon une fonction par pixel
struct Prepared {
    bool perChannel = false;
    std::array<uint8_t, 256> lut{};
    std::array<std::array<uint8_t, 256>, 3> luts{}; // une table par couche (Niveaux, Courbes)
    bool threeLuts = false;
    const Adjustment* adj = nullptr;
    std::array<std::vector<float>, 3> ranges; // plages de teintes, vides sans réglage
    float filter[3][3]{}; // Filtre photo : matrice en lumière linéaire
    vibrancetable::Plan measured; // Vibrance : table mesurée d'un document RVB
    std::array<std::array<float, 3>, 256> map{}; // Courbe de transfert de dégradé : couleur par niveau de luminosité
    std::array<float, 256> mapNoise{}; // et l'amplitude du bruit de « Simuler », selon la pente à ce niveau

    // layer : pour un calque de réglage, et non une commande
    explicit Prepared(const Adjustment& a, bool layer = false) : adj(&a)
    {
        using K = Adjustment::Kind;
        switch (a.kind) {
        case K::Vibrance: measured = vibrancetable::plan(a, !layer); break; // la commande garde l'ancienne méthode
        case K::Invert:
            perChannel = true;
            for (int i = 0; i < 256; ++i) lut[i] = static_cast<uint8_t>(255 - i);
            break;
        case K::Posterize:
            perChannel = true;
            for (int i = 0; i < 256; ++i) lut[i] = static_cast<uint8_t>(posterizeLevel(i, a.levels));
            break;
        case K::BrightnessContrast:
            perChannel = true;
            lut = brightnessContrastLut(a.brightness, a.contrast, a.legacy, layer);
            break;
        case K::Exposure: {
            // En lumière linéaire (gamma 2,2, comme Photoshop pour l'exposition d'un document RVB) :
            // (lin × 2^exposition + décalage)^(1/gamma) ; retour en gamma 2,2 avec un pied linéaire dans les tons
            // les plus foncés (mesuré par PhotoCraft dans Photoshop)
            perChannel = true;
            const float m = std::pow(2.0f, a.exposure), g = std::max(a.gamma, 0.01f);
            for (int i = 0; i < 256; ++i) {
                if (m == 1 && a.offset == 0 && g == 1) {
                    lut[i] = static_cast<uint8_t>(i);
                    continue;
                }
                float lin = std::max(std::pow(i / 255.0f, 2.2f) * m + a.offset, 0.0f);
                if (g != 1) lin = std::pow(lin, 1.0f / g);
                lut[i] = toByte(lin < 2.44e-4f ? lin * 93.4f : std::pow(lin, 1.0f / 2.2f));
            }
            break;
        }
        case K::Levels:
            threeLuts = true;
            for (int c = 0; c < 3; ++c)
                for (int i = 0; i < 256; ++i)
                    luts[c][i] = static_cast<uint8_t>(levelsLevel(a.levelsMaster, levelsLevel(a.levelsChannels[c], i)));
            break;
        case K::Curves: {
            // La courbe de la couche, posée sur un niveau entier, puis le composite (PhotoCraft, mesuré)
            threeLuts = true;
            const std::array<float, 256> master = curveOutputs(a.curveMaster, a.curvePencil);
            const auto level = [](float v) { return std::clamp(static_cast<int>(std::lround(v * 255)), 0, 255); };
            for (int c = 0; c < 3; ++c) {
                const std::array<float, 256> channel = curveOutputs(a.curveChannels[c], a.curvePencil);
                for (int i = 0; i < 256; ++i) luts[c][i] = static_cast<uint8_t>(level(master[level(channel[i])]));
            }
            break;
        }
        case K::ColorBalance:
            threeLuts = true;
            for (int c = 0; c < 3; ++c)
                for (int i = 0; i < 256; ++i) luts[c][i] = toByte(balanceChannel(a.balance, a.preserveLuminosity, c, i / 255.0f));
            break;
        case K::PhotoFilter: {
            // Le XYZ D50 du pixel, relatif au blanc, multiplié par celui du filtre (mêlé selon la densité)
            const float d = std::clamp(a.density, 0.0f, 1.0f);
            float lin[3], xyz[3], k[3];
            for (int i = 0; i < 3; ++i) lin[i] = srgbToLinear(std::clamp(a.filterColor[i], 0.0f, 1.0f));
            for (int i = 0; i < 3; ++i) xyz[i] = kSrgbToXyz[i][0] * lin[0] + kSrgbToXyz[i][1] * lin[1] + kSrgbToXyz[i][2] * lin[2];
            for (int i = 0; i < 3; ++i) k[i] = 1 - d + d * xyz[i] / kD50[i];
            for (int r = 0; r < 3; ++r)
                for (int c = 0; c < 3; ++c) {
                    float sum = 0;
                    for (int j = 0; j < 3; ++j) sum += kXyzToSrgb[r][j] * k[j] * kSrgbToXyz[j][c];
                    filter[r][c] = sum;
                }
            break;
        }
        case K::GradientMap: {
            // Le dégradé (cuit selon sa méthode, son lissage et ses milieux), interpolé entre ses arrêts, lu à la
            // luminosité 0,3 R + 0,59 V + 0,11 B
            const auto st = bakeGradientColors(a.gradientStops, a.gradientMidpoints, a.gradientSmoothness, a.gradientMethod);
            for (int i = 0; i < 256; ++i) {
                float t = i / 255.0f;
                if (a.reverse) t = 1 - t;
                std::array<float, 3> o{t, t, t};
                if (st.size() == 1) o = st[0].second;
                else if (st.size() > 1) {
                    o = t <= st.front().first ? st.front().second : st.back().second;
                    for (size_t k = 0; k + 1 < st.size(); ++k)
                        if (t > st[k].first && t <= st[k + 1].first) {
                            const float span = st[k + 1].first - st[k].first, f = span > 0 ? (t - st[k].first) / span : 0;
                            for (int c = 0; c < 3; ++c) o[c] = st[k].second[c] + (st[k + 1].second[c] - st[k].second[c]) * f;
                            break;
                        }
                }
                map[i] = o;
            }
            for (int i = 0; i < 256; ++i) {
                const int lo = std::max(i - 1, 0), hi = std::min(i + 1, 255);
                float slope = 0;
                for (int c = 0; c < 3; ++c) slope = std::max(slope, std::abs(map[hi][c] - map[lo][c]) * 255 / static_cast<float>(hi - lo));
                mapNoise[i] = gradientMapNoiseAmplitude(slope) / 255;
            }
            break;
        }
        case K::HueSaturation:
            if (!a.colorize && std::any_of(a.ranges.begin(), a.ranges.end(), [](const HueRange& r) { return !r.isNeutral(); }))
                ranges = hueRangeTables(a.ranges, SampleType::U8);
            break;
        default: break;
        }
    }

    // Avec la position dans le document : le tramage de « Simuler », en bruit dosé par la pente pour la Courbe de transfert
    // de dégradé, en matrice de Bayer 4 × 4 (±0,5 niveau) pour la Correspondance de couleurs
    Rgba8 operator()(Rgba8 p, int x, int y) const
    {
        const bool dithered = adj->dither && (adj->kind == Adjustment::Kind::GradientMap || adj->kind == Adjustment::Kind::ColorLookup);
        if (!dithered) return (*this)(p);
        if (adj->kind == Adjustment::Kind::ColorLookup) {
            if (!adj->lut) return p;
            static constexpr float kBayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
            const float d = ((kBayer[(y & 3) * 4 + (x & 3)] + 0.5f) / 16 - 0.5f) / 255;
            const float c[3] = {p.r / 255.0f, p.g / 255.0f, p.b / 255.0f};
            float o[3];
            sampleColorLookup(*adj, c, o);
            return {toByte(o[0] + d), toByte(o[1] + d), toByte(o[2] + d), p.a};
        }
        const int l = std::clamp(static_cast<int>(std::lround(0.3f * p.r + 0.59f * p.g + 0.11f * p.b)), 0, 255);
        const auto& o = map[l];
        const float d = gradientMapNoise(x, y) * mapNoise[l];
        return {toByte(o[0] + d), toByte(o[1] + d), toByte(o[2] + d), p.a};
    }

    Rgba8 operator()(Rgba8 p) const
    {
        if (perChannel) return {lut[p.r], lut[p.g], lut[p.b], p.a};
        if (threeLuts) return {luts[0][p.r], luts[1][p.g], luts[2][p.b], p.a};
        const Adjustment& a = *adj;
        using K = Adjustment::Kind;
        switch (a.kind) {
        case K::Threshold: {
            // Blanc quand la luminosité, arrondie au niveau avec des poids sur 14 bits, atteint le seuil (PhotoCraft #26664)
            const bool white = (4915 * p.r + 9667 * p.g + 1802 * p.b + 8192) >> 14 >= a.threshold;
            const uint8_t v = white ? 255 : 0;
            return {v, v, v, p.a};
        }
        case K::Desaturate: {
            // La luminosité TSL ; une valeur juste entre deux niveaux descend, contrairement à Teinte/Saturation (PhotoCraft #30390)
            const auto v = static_cast<uint8_t>((std::min({p.r, p.g, p.b}) + std::max({p.r, p.g, p.b})) / 2);
            return {v, v, v, p.a};
        }
        case K::HueSaturation: {
            float c[3] = {p.r / 255.0f, p.g / 255.0f, p.b / 255.0f};
            float dh = 0, ds = 0, dl = 0;
            if (!ranges[0].empty()) {
                float h0, s0, l0;
                rgbToHsl(c, h0, s0, l0);
                const float x = std::clamp(h0, 0.0f, 1.0f) * static_cast<float>(ranges[0].size() - 1), f = x - std::floor(x);
                const auto i = static_cast<size_t>(x), j = std::min(i + 1, ranges[0].size() - 1);
                dh = ranges[0][i] * (1 - f) + ranges[0][j] * f;
                ds = ranges[1][i] * (1 - f) + ranges[1][j] * f;
                dl = ranges[2][i] * (1 - f) + ranges[2][j] * f;
            }
            hueSaturation(c, a.hue + dh, std::clamp(a.saturation / 100.0f, -1.0f, 1.0f), std::clamp(ds, -1.0f, 1.0f), dl,
                          std::clamp(a.lightness / 100.0f, -1.0f, 1.0f), a.colorize);
            return {toByte(c[0]), toByte(c[1]), toByte(c[2]), p.a};
        }
        case K::Vibrance: {
            std::array<float, 3> c{p.r / 255.0f, p.g / 255.0f, p.b / 255.0f};
            if (measured.table) c = vibrancetable::sample(*measured.table, c);
            if (!measured.whole) c = vibranceThenSaturation(c, a.vibrance, a.vibranceSaturation);
            return {toByte(c[0]), toByte(c[1]), toByte(c[2]), p.a};
        }
        case K::BlackWhite: {
            const float c[3] = {p.r / 255.0f, p.g / 255.0f, p.b / 255.0f};
            const float g = std::clamp(bwGray(c, a.bwWeights), 0.0f, 1.0f);
            if (!a.bwTint) return {toByte(g), toByte(g), toByte(g), p.a};
            // La teinte comme le mode Couleur : sa teinte et sa saturation à la luminosité du gris
            float t[3] = {a.tintColor[0], a.tintColor[1], a.tintColor[2]};
            setLum3(t, g);
            return {toByte(t[0]), toByte(t[1]), toByte(t[2]), p.a};
        }
        case K::PhotoFilter: {
            const float c[3] = {p.r / 255.0f, p.g / 255.0f, p.b / 255.0f};
            const float lin[3] = {srgbToLinear(c[0]), srgbToLinear(c[1]), srgbToLinear(c[2])};
            float f[3];
            for (int r = 0; r < 3; ++r)
                f[r] = linearToSrgb(std::max(filter[r][0] * lin[0] + filter[r][1] * lin[1] + filter[r][2] * lin[2], 0.0f));
            if (a.preserveLuminosity) setLum3(f, lum3(c)); // la luminosité d'avant, comme le mode Luminosité
            return {toByte(f[0]), toByte(f[1]), toByte(f[2]), p.a};
        }
        case K::GradientMap: {
            const int l = std::clamp(static_cast<int>(std::lround(0.3f * p.r + 0.59f * p.g + 0.11f * p.b)), 0, 255);
            const auto& o = map[l];
            return {toByte(o[0]), toByte(o[1]), toByte(o[2]), p.a};
        }
        case K::ColorLookup: {
            if (!a.lut) return p;
            const float c[3] = {p.r / 255.0f, p.g / 255.0f, p.b / 255.0f};
            float o[3];
            sampleColorLookup(a, c, o);
            return {toByte(o[0]), toByte(o[1]), toByte(o[2]), p.a};
        }
        case K::Light:
        case K::ClarityDehaze:
        case K::Grain: return p; // calcul sur le composite, dans NativeCompositor::adjust
        case K::ReplaceColor: {
            // Plage de couleurs autour de la couleur choisie (tolérance en niveaux), puis le déplacement TSL dosé
            float c[3] = {p.r / 255.0f, p.g / 255.0f, p.b / 255.0f};
            float d = 0;
            for (int i = 0; i < 3; ++i) d = std::max(d, std::abs(c[i] - a.replaceColor[i]) * 255);
            const float k = std::clamp(1 - d / (std::max(a.fuzziness, 0.0f) + 1), 0.0f, 1.0f);
            if (k <= 0) return p;
            replaceShift(c, k, a.hue, a.saturation, a.lightness);
            return {toByte(c[0]), toByte(c[1]), toByte(c[2]), p.a};
        }
        case K::SelectiveColor: {
            float c[3] = {p.r / 255.0f, p.g / 255.0f, p.b / 255.0f};
            selective(c, a.relative, a.selective);
            return {toByte(c[0]), toByte(c[1]), toByte(c[2]), p.a};
        }
        case K::ChannelMixer: {
            const float c[3] = {p.r / 255.0f, p.g / 255.0f, p.b / 255.0f};
            const auto mix = [&c](const std::array<float, 4>& row) { return toByte(row[0] * c[0] + row[1] * c[1] + row[2] * c[2] + row[3]); };
            if (a.monochrome) {
                const uint8_t g = mix(a.mixer[0]);
                return {g, g, g, p.a};
            }
            return {mix(a.mixer[0]), mix(a.mixer[1]), mix(a.mixer[2]), p.a};
        }
        default: return p;
        }
    }
};

Rgba8 unpremultiply(Rgba8 p)
{
    if (p.a == 0 || p.a == 255) return p;
    const auto u = [&p](uint8_t c) { return static_cast<uint8_t>(std::min(255, (c * 255 + p.a / 2) / p.a)); };
    return {u(p.r), u(p.g), u(p.b), p.a};
}

Rgba8 premultiply(Rgba8 p)
{
    if (p.a == 255) return p;
    return {mul255(p.r, p.a), mul255(p.g, p.a), mul255(p.b, p.a), p.a};
}

// Passe fn (couleur non prémultipliée → couleur) sur tous les pixels du calque, dosée par la sélection
template <class F> Rect mapPixels(Plane& layer, const Rect& docBounds, const Mask& selection, const F& fn)
{
    const bool masked = !selection.empty();
    const Rgba8 fill = layer.pixels.fillValue();
    // Zone à parcourir, dans le calque : ses tuiles, plus le document pour un fond non transparent (masque)
    Rect area = layer.pixels.bounds();
    if (fill.a > 0) area = area.united(docBounds.translated(-layer.x, -layer.y));
    if (masked) area = area.intersected(selection.bounds().translated(-layer.x, -layer.y));
    if (area.empty()) return {};

    std::vector<std::pair<Tile*, Rect>> work; // tuiles à modifier, avec leur part de la zone (dans le calque)
    for (int ty = floorDiv(area.y, kTile); ty <= floorDiv(area.bottom() - 1, kTile); ++ty)
        for (int tx = floorDiv(area.x, kTile); tx <= floorDiv(area.right() - 1, kTile); ++tx) {
            const Rect part = area.intersected({tx * kTile, ty * kTile, kTile, kTile});
            if (part.empty()) continue;
            // Une tuile absente vaut le fond : sans sélection, changer le fond suffit (sauf pour un calcul qui dépend
            // de la position, où chaque tuile du fond devient concrète)
            constexpr bool uniform = std::is_invocable_v<F, Rgba8>;
            if (!layer.pixels.tile(tx, ty) && (fill.a == 0 || (!masked && uniform))) continue;
            work.emplace_back(&layer.pixels.writable(tx, ty), part);
        }

    parallelFor(work.size(), [&](size_t i) {
        Tile& t = *work[i].first;
        const Rect part = work[i].second;
        const int ox = floorDiv(part.x, kTile) * kTile, oy = floorDiv(part.y, kTile) * kTile;
        std::vector<uint8_t> cover(part.w, 255);
        for (int y = part.y; y < part.bottom(); ++y) {
            if (masked) selection.readRow(y + layer.y, part.x + layer.x, part.w, cover.data());
            uint8_t* px = t.at(part.x - ox, y - oy);
            for (int x = 0; x < part.w; ++x, px += 4) {
                const unsigned k = cover[x];
                if (k == 0 || px[3] == 0) continue;
                const Rgba8 before{px[0], px[1], px[2], px[3]};
                Rgba8 after;
                if constexpr (std::is_invocable_v<F, Rgba8, int, int>)
                    after = premultiply(fn(unpremultiply(before), part.x + x + layer.x, y + layer.y));
                else
                    after = premultiply(fn(unpremultiply(before)));
                if (k == 255) {
                    px[0] = after.r;
                    px[1] = after.g;
                    px[2] = after.b;
                } else {
                    const auto mix = [k](int a, int b) { return static_cast<uint8_t>(a + ((b - a) * static_cast<int>(k) + (b > a ? 127 : -127)) / 255); };
                    px[0] = mix(before.r, after.r);
                    px[1] = mix(before.g, after.g);
                    px[2] = mix(before.b, after.b);
                }
            }
        }
    });
    if constexpr (std::is_invocable_v<F, Rgba8>)
        if (!masked && fill.a > 0) layer.pixels.setFillValue(premultiply(fn(unpremultiply(fill))));
    return area.translated(layer.x, layer.y).intersected(docBounds);
}

} // namespace

HueRange HueRange::neutral(int i)
{
    const float c = 60.0f * static_cast<float>(i);
    HueRange r;
    r.bounds = {c - 45, c - 15, c + 15, c + 45};
    return r;
}

// Teinte ramenée dans un tour et bornes rangées : les rouges passent par zéro.
std::array<float, 4> canonicalHueBounds(const std::array<float, 4>& b)
{
    const auto turn = [](float v) { return v - 360 * std::floor(v / 360); };
    std::array<float, 4> out{b[0], b[0], b[0], b[0]};
    for (size_t k = 1; k < 4; ++k) out[k] = std::min(out[k - 1] + turn(b[k] - out[k - 1]), out[0] + 359);
    const float centre = (out[1] + out[2]) / 2, shift = turn(centre + 30) - 30 - centre;
    for (float& v : out) v += shift;
    return out;
}

void HueRange::slide(int handle, float delta)
{
    if (!std::isfinite(delta) || handle < -1 || handle > 5) return;
    auto b = canonicalHueBounds(bounds);
    if (handle == -1) {
        for (auto& v : b) v += std::fmod(delta, 360.f);
    } else if (handle > 3) { // le fondu garde sa largeur, sans croiser l'autre côté ni dépasser un tour (PhotoCraft #9252)
        const int k = handle == 4 ? 0 : 2;
        const float d = k ? std::clamp(delta, b[1] - b[2], b[0] + 359 - b[3]) : std::clamp(delta, b[3] - 359 - b[0], b[2] - b[1]);
        b[k] += d;
        b[k + 1] += d;
    } else {
        const float lo = handle ? b[handle - 1] : b[3] - 359;
        const float hi = handle < 3 ? b[handle + 1] : b[0] + 359;
        b[handle] = std::clamp(b[handle] + delta, lo, hi);
    }
    bounds = canonicalHueBounds(b);
}

void HueRange::sample(float degrees, Pick mode)
{
    if (!std::isfinite(degrees)) return;
    auto b = canonicalHueBounds(bounds);
    const float centre = (b[1] + b[2]) / 2;
    const float delta = wrap(degrees - centre + 180, 360.f) - 180;
    if (mode == Pick::Center) return slide(-1, delta);
    if (mode == Pick::Add) {
        // Étendre la pleine prise par le chemin le plus court, en conservant la largeur du fondu.
        const float h = centre + delta;
        if (h < b[1]) {
            b[3] = std::min(b[3], h + 359);
            b[0] = std::max(b[3] - 359, b[0] + h - b[1]);
            b[1] = h;
        } else if (h > b[2]) {
            b[0] = std::max(b[0], h - 359);
            b[3] = std::min(b[0] + 359, b[3] + h - b[2]);
            b[2] = h;
        }
    } else {
        // Ramener le bord extérieur du côté prélevé jusqu'à la couleur à exclure.
        const float h = b[0] + wrap(degrees - b[0], 360.f);
        if (h > b[3]) return;
        if (h <= centre) {
            b[1] = std::min(b[2], h + std::max(1.f, b[1] - b[0]));
            b[0] = h;
        } else {
            b[2] = std::max(b[1], h - std::max(1.f, b[3] - b[2]));
            b[3] = h;
        }
    }
    bounds = canonicalHueBounds(b);
}

float HueRange::weight(float deg) const
{
    const float a = bounds[0];
    const auto rel = [a](float x) { return std::isfinite(x) ? wrap(x - a, 360.0f) : 0.0f; };
    const float b = rel(bounds[1]), c = std::max(rel(bounds[2]), b), d = std::max(rel(bounds[3]), c);
    const float h = rel(deg);
    if (h <= b) return b <= 0 ? 1.0f : h / b;
    if (h <= c) return 1.0f;
    if (h <= d) return d <= c ? 1.0f : (d - h) / (d - c);
    return 0.0f;
}

// En 8 bits, le fondu d'entrée commence 0,85° et celui de sortie 0,08° après les curseurs (mesuré, PhotoCraft #14744)
constexpr float kFadeInLag = 0.85f, kFadeOutLag = 0.08f;

float HueRange::weight8(float deg) const
{
    const float a = bounds[0];
    const auto rel = [a](float x) { return std::isfinite(x) ? wrap(x - a, 360.0f) : 0.0f; };
    const float b = rel(bounds[1]), c = std::max(rel(bounds[2]), b), d = std::max(rel(bounds[3]), c);
    if (d < kFadeInLag - kFadeOutLag) return weight(deg); // plus étroite que l'écart, elle ne prendrait plus rien
    const float up = rel(deg - kFadeInLag), down = rel(deg - kFadeOutLag);
    const float rise = up > d ? 0.0f : up >= b ? 1.0f : up / b;
    const float fall = down <= c ? 1.0f : down <= d ? (d - down) / (d - c) : 0.0f;
    return std::min(rise, fall);
}

namespace {

constexpr size_t kHueSteps = 4096;

// La prise d'une plage pour une ligne de la table 8 bits. Un bord net prend la ligne juste dehors au poids juste dedans, pour
// que l'interpolation n'adoucisse pas les teintes du dedans
float hueRowWeight(const HueRange& r, float deg)
{
    constexpr float step = 360.0f / static_cast<float>(kHueSteps - 1);
    const auto& [a, b, c, d] = r.bounds;
    const auto across = [&](float toward) {
        float outside = deg, inside = deg + toward;
        for (int i = 0; i < 24; ++i) {
            const float mid = (outside + inside) / 2;
            (r.weight8(mid) > 0 ? inside : outside) = mid;
        }
        return r.weight8(inside);
    };
    const float w = r.weight8(deg);
    if (w == 0) {
        if (a == b && r.weight8(deg + step) > 0) return across(step);
        if (c == d && r.weight8(deg - step) > 0) return across(-step);
    }
    // Entre deux bords nets plus proches qu'une ligne, les deux lignes voisines prennent la plage
    const float width = wrap(d - a, 360.0f);
    if (a != b || c != d || width == 0) return w;
    const float middle = a + width / 2 + (width < kFadeInLag - kFadeOutLag ? 0.0f : (kFadeInLag + kFadeOutLag) / 2);
    return std::abs(wrap(middle - deg + 180, 360.0f) - 180) < step ? 1.0f : w;
}

} // namespace

std::array<std::vector<float>, 3> hueRangeTables(const std::array<HueRange, 6>& ranges, std::optional<SampleType> depth)
{
    constexpr size_t n = kHueSteps;
    // Ce qu'une plage ajoute au facteur de saturation là où elle couvre une teinte pour w. +100 compte 128 fois dans le
    // fondu, et la limite rejoint 512 (celle du global) entre 90 et 100 % de prise.
    const auto change = [](double s, double w) {
        if (!(s > 0)) return w * s;
        const auto factor = [s](double max) { return 1 / std::max(1 - s, 1 / max); };
        return w * (factor(128) - 1) + std::max((w - 0.9) / 0.1, 0.0) * (factor(512) - factor(128));
    };
    std::array<std::vector<float>, 3> t;
    for (auto& v : t) v.assign(n, 0.f);
    for (size_t k = 0; k < n; ++k) {
        const float deg = static_cast<float>(k) / static_cast<float>(n - 1) * 360.f;
        double factor = 1;
        float alone = 0, sum = 0;
        int saturating = 0;
        for (const HueRange& r : ranges) {
            const float w = r.isNeutral() ? 0.f : depth == SampleType::U8 ? hueRowWeight(r, deg) : r.weight(deg);
            if (!(w > 0)) continue;
            t[0][k] += w * r.hue;
            t[2][k] += w * r.lightness / 100.f;
            if (r.saturation == 0) continue; // une plage qui ne change que la teinte ou la luminosité ne compte pas ici
            const float s = std::clamp(r.saturation / 100.f, -1.f, 1.f);
            factor += change(s, w);
            sum += w * r.saturation / 100.f;
            alone = w >= 1 && !saturating ? s : 0;
            ++saturating;
        }
        if (depth == SampleType::F32) t[1][k] = sum;
        else if (saturating == 1 && alone != 0) t[1][k] = alone; // seule et entière : exactement la valeur du global
        else t[1][k] = static_cast<float>(factor > 1 ? 1 - 1 / factor : factor - 1);
    }
    return t;
}

float modernBrightness(float v, float brightness)
{
    if (brightness == 0 || !std::isfinite(brightness)) return v;
    const Brightness curve(std::abs(brightness));
    v = std::clamp(v, 0.0f, 1.0f);
    if (brightness > 0) return curve.raised(v);
    if (v <= 0 || v >= 1) return v;
    // Baissée : l'inverse de la courbe relevée d'autant, par dichotomie
    float lo = 0, hi = 1;
    for (int i = 0; i < 32; ++i) {
        const float mid = 0.5f * (lo + hi);
        (curve.raised(mid) < v ? lo : hi) = mid;
    }
    return 0.5f * (lo + hi);
}

float modernContrast(float v, float contrast)
{
    if (contrast == 0) return v;
    // Courbe en S d'Hermite autour de 0,5 : pente 1 - c/128 aux bouts, 1 + c/128 au centre
    const float k = contrast / 128.0f, end = 1 - k, mid = 1 + k;
    const auto half = [end, mid](float t) {
        return end * 0.5f * (t * t * t - 2 * t * t + t) + (-2 * t * t * t + 3 * t * t) * 0.5f + mid * 0.5f * (t * t * t - t * t);
    };
    v = std::clamp(v, 0.0f, 1.0f);
    return v <= 0.5f ? half(v / 0.5f) : 1 - half((1 - v) / 0.5f);
}

int posterizeLevel(int v, int levels)
{
    // n intervalles égaux sur 0..255, sorties ⌊k × 255 / (n − 1)⌋
    const int n = std::clamp(levels, 2, 255);
    const int bin = std::min(v * n / 256, n - 1);
    return bin * 255 / (n - 1);
}

float levelsGamma(float u, float g)
{
    // u^(1/g), sauf au-dessus de 1 où Photoshop part d'un pied a·u − b·u^q de pente a = 2^g qui rejoint la
    // courbe (q = 2,2, ajusté par PhotoCraft sur les mesures de Photoshop)
    const float c = 1.0f / g;
    if (g <= 1) return std::pow(u, c);
    const float a = std::pow(2.0f, g), q = 2.2f;
    const float u1 = std::pow((1.0f - c / q) / (a * (1.0f - 1.0f / q)), 1.0f / (1.0f - c));
    if (u >= u1 || u1 <= 0) return std::pow(u, c);
    const float b = (a * u1 - std::pow(u1, c)) / std::pow(u1, q);
    if (!std::isfinite(b)) return std::pow(u, c);
    return a * u - b * std::pow(u, q);
}

float levelsBlackPoint(const LevelsChannel& c, float q)
{
    if (c.inWhite - c.inBlack > 1e-6f) return c.inBlack;
    return (std::floor(c.inBlack * q + 1e-3f) + 0.5f) / q; // la petite marge garde un niveau entier stocké un cheveu trop bas
}

int levelsLevel(const LevelsChannel& ch, int v)
{
    // Trois étapes, chacune arrondie au niveau entier : étirement de l'entrée, gamma, plage de sortie
    if (ch.isIdentity()) return v;
    const float q = 255.0f, inBlack = levelsBlackPoint(ch, q), range = std::max(ch.inWhite - inBlack, 1e-6f);
    const auto whole = [q](float x) { return std::floor(x * q + 0.5f) / q; };
    const float u = std::floor(std::clamp((v / q - inBlack) / range, 0.0f, 1.0f) * q + 0.5f + 1e-3f) / q;
    const float t = whole(levelsGamma(u, std::max(ch.gamma, 0.01f)));
    const float out = whole(ch.outBlack + t * (ch.outWhite - ch.outBlack));
    return std::clamp(static_cast<int>(std::lround(out * q)), 0, 255);
}

namespace {

float rec709(const std::array<float, 3>& c) { return c[0] * 0.2126f + c[1] * 0.7152f + c[2] * 0.0722f; }

constexpr float kLevelsMinRange = 2.0f / 255.0f; // deux niveaux au moins entre le noir et le blanc d'entrée

void setLevelsInput(LevelsChannel& c, float sample, bool black)
{
    if (black) {
        c.inBlack = std::clamp(sample, 0.0f, 1.0f - kLevelsMinRange);
        c.inWhite = std::min(std::max(c.inWhite, c.inBlack + kLevelsMinRange), 1.0f);
    } else {
        c.inWhite = std::clamp(sample, kLevelsMinRange, 1.0f);
        c.inBlack = std::max(std::min(c.inBlack, c.inWhite - kLevelsMinRange), 0.0f);
    }
}

// Le gamma qui mène sample sur target (bissection sur la courbe des Niveaux, croissante avec le gamma) ; hors
// de portée du gamma, la couche ne change pas
void setLevelsGamma(LevelsChannel& c, float sample, float target)
{
    const float u = (sample - c.inBlack) / std::max(c.inWhite - c.inBlack, 1e-6f);
    const float span = c.outWhite - c.outBlack;
    const float t = (target - c.outBlack) / span;
    if (!(u > 0 && u < 1) || std::abs(span) < 1e-6f || !(t > 0 && t < 1)) return;
    float lo = std::log(0.01f), hi = std::log(9.99f);
    for (int i = 0; i < 40; ++i) {
        const float mid = (lo + hi) / 2;
        if (levelsGamma(u, std::exp(mid)) < t) lo = mid;
        else hi = mid;
    }
    c.gamma = std::clamp(std::exp((lo + hi) / 2), 0.01f, 9.99f);
}

CurvePoints orIdentity(const CurvePoints& c) { return c.size() < 2 ? CurvePoints{{0.0f, 0.0f}, {1.0f, 1.0f}} : c; }

void moveCurveEndpoint(CurvePoints& points, float sample, bool black)
{
    sample = std::clamp(sample, 0.0f, 1.0f);
    points = orIdentity(points);
    std::sort(points.begin(), points.end());
    // L'autre extrémité reste où elle est : noir puis blanc donne les deux références (PhotoCraft #14377). Un prélèvement au-delà
    // d'elle replierait la courbe : tous les points vont alors vers lui, comme avec des extrémités à 0 et 255
    const float first = points.front().first, last = points.back().first;
    for (const auto& [other, old] : {black ? std::pair{last, first} : std::pair{first, last}, black ? std::pair{1.0f, 0.0f} : std::pair{0.0f, 1.0f}}) {
        const float ratio = (sample - other) / (old - other);
        if (!std::isfinite(ratio) || ratio <= 0) continue;
        for (auto& p : points) p.first = other + (p.first - other) * ratio;
        break;
    }
    (black ? points.front() : points.back()) = {sample, black ? 0.0f : 1.0f};
}

void anchorCurve(CurvePoints& points, float input, float output)
{
    input = std::clamp(input, 0.0f, 1.0f);
    output = std::clamp(output, 0.0f, 1.0f);
    points = orIdentity(points);
    constexpr float kDuplicate = 0.5f / 255.0f;
    constexpr size_t kMaxPoints = 16;
    auto near = std::find_if(points.begin(), points.end(), [&](const auto& p) { return std::abs(p.first - input) < kDuplicate; });
    if (near != points.end()) *near = {input, output};
    else if (points.size() < kMaxPoints) points.emplace_back(input, output);
    else {
        // Courbe pleine : le point intérieur le plus proche vient sur le prélèvement
        size_t best = 1;
        for (size_t i = 1; i + 1 < points.size(); ++i)
            if (std::abs(points[i].first - input) < std::abs(points[best].first - input)) best = i;
        points[best] = {input, output};
    }
    std::sort(points.begin(), points.end());
}

// L'entrée de la courbe composite dont la sortie est la plus proche de target : les courbes des couches passent
// avant la composite, qu'elles doivent donc viser à l'envers
float inverseMaster(const CurvePoints& master, float target)
{
    if (master.size() < 2) return target;
    const std::array<float, 256> lut = curveSamples(master);
    float best = target, error = std::numeric_limits<float>::infinity();
    for (int i = 0; i < 256; ++i)
        if (const float e = std::abs(lut[static_cast<size_t>(i)] - target); e < error) {
            error = e;
            best = i / 255.0f;
        }
    return best;
}

} // namespace

void levelsEyedropper(Adjustment& a, PointPicker picker, const std::array<float, 3>& raw)
{
    std::array<float, 3> sample{};
    for (int c = 0; c < 3; ++c) sample[static_cast<size_t>(c)] = std::clamp(raw[static_cast<size_t>(c)], 0.0f, 1.0f);
    const bool lab = a.toneSpace == Adjustment::ToneSpace::Lab;
    if (picker == PointPicker::Gray) {
        if (lab) return;
        const float target = rec709(sample);
        for (int c = 0; c < 3; ++c) setLevelsGamma(a.levelsChannels[static_cast<size_t>(c)], sample[static_cast<size_t>(c)], target);
        return;
    }
    for (size_t c = 0; c < (lab ? 1u : 3u); ++c) {
        setLevelsInput(a.levelsChannels[c], sample[c], picker == PointPicker::Black);
        if (picker == PointPicker::White) a.levelsChannels[c].gamma = 1; // un nouveau point blanc efface les gammas des couches
    }
}

void curvesEyedropper(Adjustment& a, PointPicker picker, const std::array<float, 3>& raw)
{
    // Les pipettes posent des points : une courbe au crayon repasse d'abord en points (PhotoCraft)
    setCurvesPencil(a, false);
    std::array<float, 3> sample{};
    for (int c = 0; c < 3; ++c) sample[static_cast<size_t>(c)] = std::clamp(raw[static_cast<size_t>(c)], 0.0f, 1.0f);
    if (picker == PointPicker::Gray) {
        const float target = inverseMaster(a.curveMaster, rec709(sample));
        for (int c = 0; c < 3; ++c) anchorCurve(a.curveChannels[static_cast<size_t>(c)], sample[static_cast<size_t>(c)], target);
        return;
    }
    const bool black = picker == PointPicker::Black;
    for (int c = 0; c < 3; ++c) moveCurveEndpoint(a.curveChannels[static_cast<size_t>(c)], sample[static_cast<size_t>(c)], black);
    // La composite garde ses points, son extrémité va au noir ou au blanc
    if (a.curveMaster.size() >= 2) {
        std::sort(a.curveMaster.begin(), a.curveMaster.end());
        (black ? a.curveMaster.front() : a.curveMaster.back()).second = black ? 0.0f : 1.0f;
    }
}

std::array<float, 256> curveMapSamples(const CurvePoints& input)
{
    std::array<float, 256> out{};
    CurvePoints pts;
    for (const auto& p : input)
        if (std::isfinite(p.first) && std::isfinite(p.second)) pts.push_back(p);
    std::sort(pts.begin(), pts.end());
    for (int k = 0; k < 256; ++k) {
        const float x = k / 255.0f;
        float y = x;
        if (pts.size() >= 2) {
            if (x <= pts.front().first) {
                y = pts.front().second;
            } else if (x >= pts.back().first) {
                y = pts.back().second;
            } else {
                const auto it = std::lower_bound(pts.begin(), pts.end(), x, [](const auto& p, float v) { return p.first < v; });
                const auto& p1 = *it;
                const auto& p0 = *(it - 1);
                y = p1.first > p0.first ? p0.second + (p1.second - p0.second) * (x - p0.first) / (p1.first - p0.first) : p1.second;
            }
        }
        out[static_cast<size_t>(k)] = std::clamp(y, 0.0f, 1.0f);
    }
    return out;
}

std::array<float, 256> curveOutputs(const CurvePoints& c, bool pencil)
{
    return pencil ? curveMapSamples(c) : curveSamples(c);
}

CurvePoints curveToMap(const CurvePoints& points)
{
    if (points.size() < 2) return {};
    const std::array<float, 256> s = curveSamples(points);
    CurvePoints map(256);
    for (int k = 0; k < 256; ++k) map[static_cast<size_t>(k)] = {k / 255.0f, s[static_cast<size_t>(k)]};
    return map;
}

CurvePoints mapToCurve(const CurvePoints& map)
{
    const std::array<float, 256> target = curveMapSamples(map);
    const auto at = [&](int k) { return std::pair<float, float>{k / 255.0f, target[static_cast<size_t>(k)]}; };
    CurvePoints pts{at(0), at(255)};
    while (pts.size() < 16) {
        const std::array<float, 256> lut = curveSamples(pts);
        int worst = -1;
        float error = 1.0f / 255.0f;
        for (int k = 0; k < 256; ++k)
            if (const float e = std::abs(lut[static_cast<size_t>(k)] - target[static_cast<size_t>(k)]); e > error) {
                error = e;
                worst = k;
            }
        if (worst < 0) break;
        const auto p = at(worst);
        if (std::any_of(pts.begin(), pts.end(), [&](const auto& q) { return std::abs(q.first - p.first) < 0.5f / 255.0f; })) break;
        pts.push_back(p);
        std::sort(pts.begin(), pts.end());
    }
    // Une courbe neutre n'a pas de points
    const bool identity = pts.size() == 2 && pts[0] == std::pair<float, float>{0, 0} && pts[1] == std::pair<float, float>{1, 1};
    return identity ? CurvePoints{} : pts;
}

void smoothCurveMap(CurvePoints& map)
{
    if (map.size() < 3) return;
    std::sort(map.begin(), map.end());
    const CurvePoints src = map;
    const size_t n = src.size();
    for (size_t k = 0; k < n; ++k) {
        const size_t r = std::min({size_t{3}, k, n - k - 1});
        if (r == 0) continue;
        float sum = 0;
        for (size_t j = k - r; j <= k + r; ++j) sum += src[j].second;
        map[k].second = sum / static_cast<float>(2 * r + 1);
    }
}

void setCurvesPencil(Adjustment& a, bool pencil)
{
    if (a.curvePencil == pencil) return;
    const auto convert = [&](CurvePoints& c) { c = pencil ? curveToMap(c) : (c.empty() ? CurvePoints{} : mapToCurve(c)); };
    convert(a.curveMaster);
    for (auto& c : a.curveChannels) convert(c);
    if (a.toneSpace == Adjustment::ToneSpace::Cmyk) convert(a.curveBlack);
    a.curvePencil = pencil;
}

std::array<float, 256> curveSamples(const CurvePoints& input)
{
    std::array<float, 256> out{};
    CurvePoints pts = input;
    std::sort(pts.begin(), pts.end());
    pts.erase(std::unique(pts.begin(), pts.end(), [](const auto& a, const auto& b) { return std::abs(a.first - b.first) < 1e-6f; }), pts.end());
    if (pts.size() < 2) {
        for (int i = 0; i < 256; ++i) out[i] = i / 255.0f;
        return out;
    }
    const size_t n = pts.size();
    // Dérivées secondes de la spline naturelle (système tridiagonal)
    std::vector<double> m2(n, 0.0), c(n, 0.0), d(n, 0.0);
    for (size_t i = 1; i + 1 < n; ++i) {
        const double h0 = pts[i].first - pts[i - 1].first, h1 = pts[i + 1].first - pts[i].first;
        const double a = h0 / 6, b = (h0 + h1) / 3, cc = h1 / 6;
        const double r = (pts[i + 1].second - pts[i].second) / h1 - (pts[i].second - pts[i - 1].second) / h0;
        const double denom = b - a * c[i - 1];
        c[i] = cc / denom;
        d[i] = (r - a * d[i - 1]) / denom;
    }
    for (size_t i = n - 2; i >= 1; --i) {
        m2[i] = d[i] - c[i] * m2[i + 1];
        if (i == 1) break;
    }
    for (int k = 0; k < 256; ++k) {
        const double x = k / 255.0;
        if (x <= pts[0].first) {
            out[k] = std::clamp(pts[0].second, 0.0f, 1.0f);
            continue;
        }
        if (x >= pts[n - 1].first) {
            out[k] = std::clamp(pts[n - 1].second, 0.0f, 1.0f);
            continue;
        }
        size_t i = 0;
        while (i + 2 < n && x > pts[i + 1].first) ++i;
        const double x0 = pts[i].first, y0 = pts[i].second, x1 = pts[i + 1].first, y1 = pts[i + 1].second, h = x1 - x0;
        const double a = (x1 - x) / h, b = (x - x0) / h;
        const double y = a * y0 + b * y1 + ((a * a * a - a) * m2[i] + (b * b * b - b) * m2[i + 1]) * h * h / 6;
        out[k] = static_cast<float>(std::clamp(y, 0.0, 1.0));
    }
    return out;
}

std::array<float, 256> hdrCurveSamples(const CurvePoints& points, const std::vector<uint8_t>& corners)
{
    if (points.size() < 3 || corners.size() != points.size()) return curveSamples(points);
    // Chaque sommet ferme une spline et en commence une autre au même niveau.
    std::array<float, 256> result{};
    size_t first = 0;
    int start = 0;
    for (size_t last = 1; last < points.size(); ++last) {
        const bool end = last + 1 == points.size();
        if (!end && !corners[last]) continue;
        const auto values = curveSamples(CurvePoints(points.begin() + static_cast<std::ptrdiff_t>(first),
                                                     points.begin() + static_cast<std::ptrdiff_t>(last + 1)));
        const int stop = end ? 256 : std::clamp(static_cast<int>(std::lround(points[last].first * 255)), start, 255);
        std::copy(values.begin() + start, values.begin() + stop, result.begin() + start);
        first = last;
        start = stop;
    }
    return result;
}

std::array<float, 4> legacyBrightnessLine(float brightness, float contrast, std::optional<SampleType> layer, bool wholeLevels)
{
    float pivot = 128.0f / 255.0f, b = brightness / 255.0f;
    if (layer) {
        pivot = 127.0f / 255.0f;
        if (contrast >= 100 && layer != SampleType::F32) {
            // Le bord tombe entre deux valeurs, pour qu'un arrondi ne fasse pas changer un pixel de côté
            if (layer == SampleType::U8) return {std::round(brightness) / 255.0f, 1e9f, pivot - 0.5f / 255.0f, 0};
            return {b, 1e9f, pivot - 1e-6f, 0};
        }
        if (wholeLevels && layer == SampleType::U8) contrast = std::copysign(std::floor(std::abs(std::max(contrast, -100.0f)) * 255 / 100) * 100 / 255, contrast);
    }
    // La luminosité s'ajoute avant un contraste relevé et après un contraste baissé
    const float c = std::clamp(contrast, -100.0f, 99.0f), k = c >= 0 ? 1.0f / (1.0f - c / 100.0f) : 1.0f + c / 100.0f;
    return {c >= 0 ? b : 0.0f, k, pivot, c >= 0 ? 0.0f : b};
}

std::array<float, 3> legacyVibrance(const std::array<float, 3>& c, float vibrance, float saturation) { return vibranceThenSaturation(c, vibrance, saturation); }

Rgba8 adjustColor(const Adjustment& adj, Rgba8 straight)
{
    return Prepared(adj)(straight);
}

Rect applyAdjustment(Plane& layer, const Rect& docBounds, const Adjustment& adj, const Mask& selection)
{
    if (layer.pixels.color()) return applyNativeAdjustment(layer, docBounds, adj, selection);
    const Prepared prepared(adj);
    return mapPixels(layer, docBounds, selection, prepared);
}

Rect replaceColorRange(Plane& layer, const Rect& docBounds, const Mask& selection, const ColorRangeOptions& range, float hue, float saturation,
                       float lightness)
{
    if (layer.pixels.color())
        return mapRgbaRows(layer, docBounds, selection, [&](float* px, int n, int x, int y) {
            for (int i = 0; i < n; ++i, px += 4) {
                if (px[3] <= 0) continue;
                const std::array<float, 3> c{px[0], px[1], px[2]};
                const float k = sampledCoverage(c, static_cast<float>(x + i), static_cast<float>(y), range);
                if (k > 0) std::ranges::copy(shiftColor(c, k, hue, saturation, lightness), px);
            }
        });
    return mapPixels(layer, docBounds, selection, [&](Rgba8 p, int x, int y) {
        float c[3] = {p.r / 255.0f, p.g / 255.0f, p.b / 255.0f};
        const float k = sampledCoverage({c[0], c[1], c[2]}, static_cast<float>(x), static_cast<float>(y), range);
        if (k <= 0) return p;
        replaceShift(c, k, hue, saturation, lightness);
        return Rgba8{toByte(c[0]), toByte(c[1]), toByte(c[2]), p.a};
    });
}

std::array<float, 3> replaceColorShift(const std::array<float, 3>& from, const std::array<float, 3>& to)
{
    float fh, fs, fl, th, ts, tl;
    rgbToHsl(from.data(), fh, fs, fl);
    rgbToHsl(to.data(), th, ts, tl);
    // La teinte tourne par le plus court ; une cible grise garde la teinte où elle est
    float hue = 0;
    if (ts > 0) {
        float d = std::fmod(th - fh + 0.5f, 1.0f);
        if (d < 0) d += 1;
        hue = (d - 0.5f) * 360;
    }
    // Luminosité : la simple différence des luminosités TSL (PhotoCraft #26051). Saturation : l'inverse du déplacement, mesuré sur la
    // couleur déjà éclaircie ou assombrie (PhotoCraft #26043)
    const float light = std::clamp(tl - fl, -1.0f, 1.0f);
    float lit[3];
    for (int i = 0; i < 3; ++i) lit[i] = light > 0 ? from[static_cast<size_t>(i)] + (1 - from[static_cast<size_t>(i)]) * light : from[static_cast<size_t>(i)] * (1 + light);
    rgbToHsl(lit, fh, fs, fl);
    const float amount = fs <= 0 ? 0.0f : ts > fs ? 1 - fs / ts : ts / fs - 1;
    return {std::clamp(hue, -180.0f, 180.0f), std::clamp(amount * 100, -100.0f, 100.0f), light * 100};
}

namespace {
std::pair<float, float> clipPoints(const std::array<uint64_t, 256>& h, double clip)
{
    uint64_t total = 0;
    for (uint64_t v : h) total += v;
    if (total == 0) return {0.0f, 1.0f};
    const auto limit = static_cast<uint64_t>(static_cast<double>(total) * clip);
    int lo = 0, hi = 255;
    for (uint64_t acc = 0; lo < 254 && acc + h[static_cast<size_t>(lo)] <= limit; ++lo) acc += h[static_cast<size_t>(lo)];
    for (uint64_t acc = 0; hi > lo + 1 && acc + h[static_cast<size_t>(hi)] <= limit; --hi) acc += h[static_cast<size_t>(hi)];
    return {lo / 255.0f, hi / 255.0f};
}

float medianOf(const std::array<uint64_t, 256>& h)
{
    uint64_t total = 0, acc = 0;
    for (uint64_t v : h) total += v;
    for (int i = 0; i < 256; ++i) {
        acc += h[static_cast<size_t>(i)];
        if (acc * 2 >= total) return i / 255.0f;
    }
    return 0.5f;
}
} // namespace

void ChannelHistograms::add(uint8_t r, uint8_t g, uint8_t b)
{
    const std::array<uint8_t, 3> c{r, g, b};
    Luma& l = lumas[(299u * r + 587u * g + 114u * b + 500) / 1000];
    ++l.count;
    for (size_t k = 0; k < 3; ++k) {
        ++(*this)[k][c[k]];
        l.sums[k] += c[k];
    }
}

ChannelHistograms layerHistograms(const Plane& layer, const Rect& area)
{
    // Histogramme des couleurs non prémultipliées ; les pixels transparents ne comptent pas
    ChannelHistograms h{};
    if (const auto& color = layer.pixels.color()) {
        std::vector<float> line(static_cast<size_t>(std::max(0, area.w)) * 4);
        for (int y = area.y; y < area.bottom(); ++y) {
            readRgba(layer.pixels, color.get(), {area.x - layer.x, y - layer.y, area.w, 1}, line.data());
            for (size_t i = 0; i < line.size(); i += 4)
                if (line[i + 3] > 0) h.add(toByte(line[i]), toByte(line[i + 1]), toByte(line[i + 2]));
        }
        return h;
    }
    std::vector<uint8_t> row(static_cast<size_t>(std::max(0, area.w)) * 4);
    for (int y = area.y; y < area.y + area.h; ++y) {
        layer.pixels.readRect({area.x - layer.x, y - layer.y, area.w, 1}, row.data(), static_cast<std::ptrdiff_t>(row.size()));
        for (int x = 0; x < area.w; ++x) {
            const uint8_t* p = row.data() + static_cast<size_t>(x) * 4;
            if (!p[3]) continue;
            const auto straight = [p](int c) { return static_cast<uint8_t>(std::min(255, (p[c] * 255 + p[3] / 2) / p[3])); };
            h.add(straight(0), straight(1), straight(2));
        }
    }
    return h;
}

LevelsChannel autoBrightnessContrast(const ChannelHistograms& h)
{
    std::array<uint64_t, 256> all{};
    for (const auto& c : h)
        for (size_t i = 0; i < 256; ++i) all[i] += c[i];
    // Le noir et le blanc rentrent de la même marge, autant que l'image le permet et de 25,5 niveaux au plus
    const auto [low, high] = clipPoints(all, 0.001);
    const bool any = std::any_of(all.begin(), all.end(), [](uint64_t n) { return n > 0; });
    const float margin = any ? std::min({std::round(low * 255), 255 - std::round(high * 255), 25.5f}) : 0;
    const double black = std::floor(margin), white = std::floor(255 - margin);
    // Le gamma amène la moyenne à mi-chemin (en logarithme) du gris moyen ; ce qui est aux bornes ou au-delà ne compte pas
    constexpr double luma[3] = {0.299, 0.587, 0.114};
    double weighted = 0, weights = 0;
    for (size_t c = 0; c < 3; ++c) {
        double sum = 0, samples = 0;
        for (size_t i = 0; i < 256; ++i)
            if (static_cast<double>(i) > black && static_cast<double>(i) < white) {
                sum += static_cast<double>(i) * static_cast<double>(h[c][i]);
                samples += static_cast<double>(h[c][i]);
            }
        if (samples > 0) weighted += luma[c] * sum / samples, weights += luma[c];
    }
    LevelsChannel row;
    row.inBlack = static_cast<float>(black / 255);
    row.inWhite = static_cast<float>(white / 255);
    if (weights > 0) {
        const double mean = (weighted / weights - black) / (white - black);
        if (mean > 0 && mean < 1) row.gamma = static_cast<float>(std::round(std::clamp(std::log(mean) / std::log(std::sqrt(mean / 2)), 0.1, 9.99) * 100) / 100);
    }
    return row;
}

// Les entrées de chaque couche pour DarkLight. La couleur la plus foncée et la plus claire sont les moyennes du niveau de
// luminance le plus bas et du plus haut, écrêtage fait. Les bouts de chaque couche sont sur la droite qui les joint, allongée d'un
// même facteur pour les trois jusqu'à contenir toutes leurs valeurs. Une couche sans une telle droite, ou presque plate, garde
// ses propres bouts (PhotoCraft dark_light, #28043)
static std::array<std::pair<float, float>, 3> darkLightEnds(const ChannelHistograms& h, double shadowClip, double highlightClip)
{
    using Bins = std::optional<std::pair<int, int>>;
    const auto bins = [&](const std::array<uint64_t, 256>& c) -> Bins {
        uint64_t total = 0;
        for (const uint64_t v : c) total += v;
        const auto low = static_cast<uint64_t>(static_cast<double>(total) * shadowClip), high = static_cast<uint64_t>(static_cast<double>(total) * highlightClip);
        int lo = 0, hi = 255;
        for (uint64_t acc = 0; lo < 255 && acc + c[static_cast<size_t>(lo)] <= low; ++lo) acc += c[static_cast<size_t>(lo)];
        for (uint64_t acc = 0; hi > 0 && acc + c[static_cast<size_t>(hi)] <= high; --hi) acc += c[static_cast<size_t>(hi)];
        return total > 0 && lo < hi ? Bins({lo, hi}) : std::nullopt;
    };
    // Niveaux garde deux niveaux entre le noir et le blanc
    const auto apart = [](float black, float white) {
        white = std::min(std::max(white, black + 2 / 255.f), 1.f);
        return std::pair(std::min(black, white - 2 / 255.f), white);
    };
    std::array<Bins, 3> own;
    std::array<std::pair<float, float>, 3> ends;
    for (size_t c = 0; c < 3; ++c) {
        own[c] = bins(h[c]);
        ends[c] = own[c] ? apart(static_cast<float>(own[c]->first) / 255, static_cast<float>(own[c]->second) / 255) : std::pair(0.f, 1.f);
    }
    std::array<uint64_t, 256> luma{};
    for (size_t i = 0; i < 256; ++i) luma[i] = h.lumas[i].count;
    const Bins reach = bins(luma);
    if (!reach) return ends;
    const auto &dark = h.lumas[static_cast<size_t>(reach->first)], &light = h.lumas[static_cast<size_t>(reach->second)];
    if (!dark.count || !light.count) return ends;
    const auto mean = [](const ChannelHistograms::Luma& l, size_t c) { return static_cast<float>(l.sums[c]) / static_cast<float>(l.count); };
    constexpr float kMaxFactor = 4;
    float below = 1, above = 1;
    std::array<bool, 3> follows{};
    for (size_t c = 0; c < 3; ++c) {
        const float d = mean(dark, c), l = mean(light, c), gap = l - d;
        if (!own[c] || gap <= 0) continue;
        const float down = (l - static_cast<float>(own[c]->first)) / gap, up = (static_cast<float>(own[c]->second) - d) / gap;
        follows[c] = std::max(down, up) <= kMaxFactor;
        if (follows[c]) below = std::max(below, down), above = std::max(above, up);
    }
    const auto level = [](float v) { return std::clamp(std::round(v), 0.f, 255.f) / 255; };
    for (size_t c = 0; c < 3; ++c)
        if (follows[c]) {
            const float d = mean(dark, c), l = mean(light, c);
            ends[c] = apart(level(l - below * (l - d)), level(d + above * (l - d)));
        }
    return ends;
}

Adjustment autoLevels(const ChannelHistograms& h, const AutoOptions& o)
{
    const double shadowClip = std::clamp(o.shadowClip, 0.0f, 9.99f) / 100.0, highlightClip = std::clamp(o.highlightClip, 0.0f, 9.99f) / 100.0;
    const auto points = [&](const std::array<uint64_t, 256>& c) {
        // Écrêtages distincts : le noir d'après l'écrêtage des ombres, le blanc d'après celui des tons clairs
        return std::pair(clipPoints(c, shadowClip).first, clipPoints(c, highlightClip).second);
    };
    Adjustment adj{.kind = Adjustment::Kind::Levels};
    if (o.algorithm == AutoLevels::BrightnessContrast) {
        adj.levelsMaster = autoBrightnessContrast(h);
        return adj;
    }
    if (o.algorithm == AutoLevels::Contrast) {
        std::array<uint64_t, 256> all{};
        for (const auto& c : h)
            for (size_t i = 0; i < 256; ++i) all[i] += c[i];
        const auto [lo, hi] = points(all);
        for (LevelsChannel& p : adj.levelsChannels) p.inBlack = lo, p.inWhite = hi;
    } else if (o.algorithm == AutoLevels::DarkLight) {
        const auto ends = darkLightEnds(h, shadowClip, highlightClip);
        for (size_t c = 0; c < 3; ++c) std::tie(adj.levelsChannels[c].inBlack, adj.levelsChannels[c].inWhite) = ends[c];
    } else {
        for (size_t c = 0; c < 3; ++c) std::tie(adj.levelsChannels[c].inBlack, adj.levelsChannels[c].inWhite) = points(h[c]);
    }
    // Couleurs cibles : les sorties noire et blanche de chaque couche
    for (size_t c = 0; c < 3; ++c) {
        adj.levelsChannels[c].outBlack = std::clamp(o.shadow[c], 0.0f, 1.0f);
        adj.levelsChannels[c].outWhite = std::clamp(o.highlight[c], 0.0f, 1.0f);
    }
    if (o.snapNeutral) {
        // Tons moyens neutres : la médiane de chaque couche vient sur la médiane moyenne (sortie = t^(1/g)), décalée
        // vers la couleur cible des tons moyens (gris 128 : pas de décalage)
        const float med[3] = {medianOf(h[0]), medianOf(h[1]), medianOf(h[2])};
        const float average = (med[0] + med[1] + med[2]) / 3;
        for (size_t c = 0; c < 3; ++c) {
            LevelsChannel& p = adj.levelsChannels[c];
            const float span = std::max(p.inWhite - p.inBlack, 1e-3f);
            const float target = average + (std::clamp(o.midtone[c], 0.0f, 1.0f) - 0.5f);
            const float t = std::clamp((med[c] - p.inBlack) / span, 0.02f, 0.98f);
            const float want = std::clamp((target - p.inBlack) / span, 0.02f, 0.98f);
            p.gamma = std::clamp(std::log(t) / std::log(want), 0.1f, 9.99f);
        }
    }
    return adj;
}

Adjustment autoLevels(const Plane& layer, const Rect& area, AutoLevels kind)
{
    // Image › Ton, Contraste et Couleur automatiques : écrêtage de 0,1 %, couleurs cibles noir, gris, blanc
    return autoLevels(layerHistograms(layer, area), AutoOptions{.algorithm = kind, .snapNeutral = kind == AutoLevels::Color});
}

LevelsChannel autoLevelsChannel(LevelsChannel c, const std::array<int, 256>& histogram)
{
    int64_t total = 0;
    for (const int n : histogram) total += n;
    if (total <= 0) return c;
    const int64_t clip = total / 1000;
    size_t lo = 0, hi = 255;
    for (int64_t sum = 0; lo < 253 && sum + histogram[lo] <= clip; ++lo) sum += histogram[lo];
    for (int64_t sum = 0; hi > lo + 2 && sum + histogram[hi] <= clip; --hi) sum += histogram[hi];
    c.inBlack = float(lo) / 255;
    c.inWhite = float(hi) / 255;
    c.gamma = 1;
    return c;
}

int nextGrainSeed()
{
    static std::atomic<uint32_t> last{std::random_device{}()};
    return static_cast<int>(last++ % 0x7fffffffu) + 1;
}

void assignGrainSeed(Adjustment& a)
{
    if (a.needsGrainSeed() && a.grainSeed == 0) a.grainSeed = nextGrainSeed();
}

bool Adjustment::needsGrainSeed() const
{
    return kind == Kind::Grain ? grainAmount > 0 : kind == Kind::CameraRaw && develop && develop->grainAmount > 0;
}

bool Adjustment::developNeedsFrame() const { return develop && img::developNeedsFrame(*develop); }

Adjustment adjustmentBrushStart(Adjustment::Kind kind)
{
    using K = Adjustment::Kind;
    Adjustment a{.kind = kind};
    switch (kind) {
    case K::Levels: a.levelsMaster = {20 / 255.0f, 220 / 255.0f, 1, 0, 1}; break;
    case K::Curves: a.curveMaster = {{0.0f, 0.0f}, {127 / 255.0f, 191 / 255.0f}, {1.0f, 1.0f}}; break;
    case K::Light:
    case K::Exposure: a.exposure = 1; break;
    case K::BrightnessContrast: a.brightness = a.contrast = 50; break; // l'entrée Lumière hors du RVB 8 et 16 bits
    case K::Vibrance: a.vibrance = 100; break;
    case K::ClarityDehaze: a.clarity = a.dehaze = 50; break;
    case K::Grain: a.grainAmount = 50; break; // taille 25, rugosité 50
    case K::HueSaturation: a.saturation = 30; break;
    case K::ColorBalance: a.balance[1] = {20, -15, 15}; break; // tons moyens
    case K::ChannelMixer: a.mixer[0] = {0.8f, 0.1f, 0.1f, 0.05f}; break;
    case K::SelectiveColor: a.selective[0] = {-20, 100, -60, 40}; break; // Rouges, méthode relative
    case K::GradientMap: // noir vers blanc, Lisse à 100 % : les gris changent (PhotoCraft #31688)
        a.gradientSmoothness = 1;
        a.gradientMethod = GradientMethod::Smooth;
        break;
    default: break; // Noir et blanc, Filtre photo (Réchauffement 85, 25 %), Isohélie (4), Seuil (128), Négatif : les
                    // valeurs par défaut
    }
    return a;
}

Adjustment levelsToCurves(const Adjustment& levels)
{
    Adjustment a{.kind = Adjustment::Kind::Curves};
    const auto curve = [](const LevelsChannel& c) -> CurvePoints {
        if (c.isIdentity()) return {};
        CurvePoints pts{{c.inBlack, c.outBlack}};
        if (std::abs(c.gamma - 1) > 1e-3f) {
            const float x = c.inBlack + 0.5f * (c.inWhite - c.inBlack);
            pts.emplace_back(x, c.outBlack + std::pow(0.5f, 1 / c.gamma) * (c.outWhite - c.outBlack));
        }
        pts.emplace_back(c.inWhite, c.outWhite);
        return pts;
    };
    for (size_t c = 0; c < 3; ++c) a.curveChannels[c] = curve(levels.levelsChannels[c]);
    a.toneSpace = levels.toneSpace;
    a.curveBlack = curve(levels.levelsBlack);
    a.curveMaster = curve(levels.levelsMaster);
    return a;
}

Rect equalize(Plane& layer, const Rect& docBounds, const Mask& selection, bool wholeLayer)
{
    // Histogramme des trois couches des pixels visibles, pondéré par la sélection
    const bool masked = !selection.empty();
    std::array<double, 256> hist{};
    const Rect area = layer.bounds().intersected(docBounds);
    const auto color = layer.pixels.color();
    std::vector<uint8_t> row(static_cast<size_t>(std::max(area.w, 0)) * 4), cover(std::max(area.w, 0), 255);
    std::vector<float> line(color ? row.size() : 0);
    for (int y = area.y; y < area.bottom(); ++y) {
        if (color) {
            readRgba(layer.pixels, color.get(), {area.x - layer.x, y - layer.y, area.w, 1}, line.data());
            if (masked) selection.readRow(y, area.x, area.w, cover.data());
            for (size_t i = 0; i < line.size(); i += 4)
                for (size_t c = 0; line[i + 3] > 0 && cover[i / 4] && c < 3; ++c) hist[toByte(line[i + c])] += 1;
            continue;
        }
        layer.pixels.readRect({area.x - layer.x, y - layer.y, area.w, 1}, row.data(), static_cast<std::ptrdiff_t>(row.size()));
        if (masked) selection.readRow(y, area.x, area.w, cover.data());
        for (int x = 0; x < area.w; ++x) {
            const Rgba8 p = unpremultiply({row[x * 4], row[x * 4 + 1], row[x * 4 + 2], row[x * 4 + 3]});
            if (p.a == 0 || cover[x] == 0) continue;
            hist[p.r] += 1;
            hist[p.g] += 1;
            hist[p.b] += 1;
        }
    }
    double total = 0, first = 0, last = 0;
    for (double h : hist) {
        if (first == 0 && h > 0) first = h;
        if (h > 0) last = h;
        total += h;
    }
    if (total == 0) return {};
    std::array<uint8_t, 256> lut{};
    std::array<float, 256> exact{};
    double acc = 0;
    for (int i = 0; i < 256; ++i) {
        acc += hist[i];
        const double v = total > first ? std::clamp((acc - first) / (total - first), 0.0, 1.0) : i / 255.0;
        exact[i] = static_cast<float>(v);
        // En 8 bits, une classe prend le milieu de sa marche, du centre de la première à celui de la dernière (PhotoCraft #30380)
        const double span = total - (first + last) / 2;
        const double middle = total > first ? std::clamp((acc - hist[i] / 2 - first / 2) / span, 0.0, 1.0) : i / 255.0;
        lut[i] = static_cast<uint8_t>(std::lround(middle * 255));
    }
    if (color) // les mêmes 256 classes à toutes les profondeurs, comme Photoshop
        return mapRgbaRows(layer, docBounds, wholeLayer ? Mask() : selection, [&exact](float* px, int n, int, int) {
            for (int i = 0; i < n; ++i, px += 4)
                for (int c = 0; px[3] > 0 && c < 3; ++c) px[c] = exact[toByte(px[c])];
        });
    const auto fn = [&lut](Rgba8 p) { return Rgba8{lut[p.r], lut[p.g], lut[p.b], p.a}; };
    return mapPixels(layer, docBounds, wholeLayer ? Mask() : selection, fn);
}

float colorBalanceChannel(const std::array<std::array<float, 3>, 3>& tones, bool preserveLuminosity, int channel, float v)
{
    return balanceChannel(tones, preserveLuminosity, channel, v);
}

float blackWhiteGray(const float c[3], const std::array<float, 6>& weights)
{
    return bwGray(c, weights);
}

std::array<float, 6> autoBlackWhite(const std::vector<std::array<float, 3>>& pixels)
{
    // Chaque poids parcourt 0..150 % par pas de 10 vers la valeur qui augmente le plus l'entropie des gris
    // (32 niveaux), moins un rappel vers les poids par défaut, jusqu'à ce qu'un passage ne change plus rien
    const std::array<float, 6> defaults = Adjustment{}.bwWeights;
    constexpr int kBins = 32;
    const auto score = [&](const std::array<float, 6>& w) {
        if (pixels.empty()) return 0.0f;
        std::array<uint32_t, kBins> bins{};
        for (const auto& c : pixels) {
            const float g = std::clamp(blackWhiteGray(c.data(), w), 0.0f, 1.0f);
            ++bins[static_cast<size_t>(std::min(static_cast<int>(g * kBins), kBins - 1))];
        }
        const float n = static_cast<float>(pixels.size());
        float entropy = 0;
        for (uint32_t k : bins)
            if (k) {
                const float q = static_cast<float>(k) / n;
                entropy -= q * std::log2(q);
            }
        float pull = 0;
        for (size_t k = 0; k < 6; ++k) pull += std::abs(w[k] - defaults[k]);
        return entropy - 0.05f * pull / 100;
    };
    std::array<float, 6> w = defaults;
    float best = score(w);
    for (int pass = 0; pass < 4; ++pass) {
        bool changed = false;
        for (size_t k = 0; k < 6; ++k)
            for (int step = 0; step <= 15; ++step) {
                std::array<float, 6> t = w;
                t[k] = static_cast<float>(step) * 10;
                if (const float sc = score(t); sc > best + 1e-6f) {
                    best = sc;
                    w = t;
                    changed = true;
                }
            }
        if (!changed) break;
    }
    return w;
}

std::vector<std::array<float, 3>> autoBlackWhiteSample(size_t count, const std::function<std::array<float, 3>(size_t)>& at)
{
    constexpr size_t kSamples = size_t{1} << 16;
    const size_t stride = std::max<size_t>(1, (count + kSamples - 1) / kSamples);
    std::vector<std::array<float, 3>> out;
    out.reserve(std::min(count, kSamples));
    for (size_t run = 0; run * stride < count; ++run) {
        // Hachage de Fibonacci du numéro de la série
        const size_t pick = static_cast<size_t>((static_cast<uint64_t>(run) * 0x9E3779B97F4A7C15ull) >> 32) % stride;
        if (const size_t i = run * stride + pick; i < count) out.push_back(at(i));
    }
    return out;
}

void selectiveColor(float c[3], bool relative, const std::array<std::array<float, 4>, 9>& adjustments)
{
    selective(c, relative, adjustments);
}

// ------------------------------------------------------------------ Tons foncés/Tons clairs (PhotoCraft)

namespace {

constexpr float kLuma[3] = {0.299f, 0.587f, 0.114f};
float luma601(const float* c) { return kLuma[0] * c[0] + kLuma[1] * c[1] + kLuma[2] * c[2]; }

// Rayons des trois flous par boîte qui approchent une gaussienne de sigma (Kovesi)
std::array<int, 3> boxRadii(float sigma)
{
    const float n = 3, ideal = std::sqrt(12 * sigma * sigma / n + 1);
    int wl = static_cast<int>(std::floor(ideal));
    if (wl % 2 == 0) --wl;
    wl = std::max(wl, 1);
    const int wu = wl + 2;
    const int m = static_cast<int>(std::clamp(std::round((12 * sigma * sigma - n * wl * wl - 4 * n * wl - 3 * n) / (-4.0f * wl - 4)), 0.0f, n));
    std::array<int, 3> r{};
    for (int i = 0; i < 3; ++i) r[i] = i < m ? (wl - 1) / 2 : (wu - 1) / 2;
    if (r[0] == 0 && r[1] == 0 && r[2] == 0) r[0] = 1;
    return r;
}

// Moyenne glissante de rayon r sur une ligne de n couches entrelacées, bords prolongés
void boxLine(float* line, int count, int stride, int n, int r, std::vector<float>& scratch)
{
    scratch.resize(static_cast<size_t>(count) * n);
    for (int x = 0; x < count; ++x)
        for (int c = 0; c < n; ++c) scratch[static_cast<size_t>(x) * n + c] = line[static_cast<size_t>(x) * stride + c];
    const double norm = 1.0 / (2 * r + 1);
    for (int c = 0; c < n; ++c) {
        const auto at = [&](int x) { return static_cast<double>(scratch[static_cast<size_t>(std::clamp(x, 0, count - 1)) * n + c]); };
        double acc = 0;
        for (int k = -r; k <= r; ++k) acc += at(k);
        for (int x = 0; x < count; ++x) {
            line[static_cast<size_t>(x) * stride + c] = static_cast<float>(acc * norm);
            acc += at(x + r + 1) - at(x - r);
        }
    }
}

// Flou gaussien approché (trois passes de boîte) d'un tampon w × h à n couches entrelacées
void gaussBlurImpl(std::vector<float>& buf, int w, int h, int n, float sigma)
{
    if (sigma < 0.3f || w <= 0 || h <= 0) return;
    const std::array<int, 3> radii = boxRadii(sigma);
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        std::vector<float> scratch;
        for (int r : radii) boxLine(&buf[y * static_cast<size_t>(w) * n], w, n, n, r, scratch);
    });
    parallelFor(static_cast<size_t>(w), [&](size_t x) {
        std::vector<float> scratch;
        for (int r : radii) boxLine(&buf[x * n], h, w * n, n, r, scratch);
    });
}

// Un axe de l'image, divisé en cases de la grille réduite
struct GridAxis {
    struct Between {
        size_t from, to;
        float share; // de la seconde
    };
    std::vector<size_t> ends;     // le pixel après le dernier de chaque case
    std::vector<Between> between; // par pixel, les deux cases entre lesquelles sa valeur s'interpole

    // Des cases de d pixels
    static GridAxis even(size_t n, size_t d)
    {
        GridAxis axis;
        const size_t cells = (n + d - 1) / d;
        for (size_t k = 1; k <= cells; ++k) axis.ends.push_back(std::min(k * d, n));
        axis.between.reserve(n);
        for (size_t x = 0; x < n; ++x) {
            const float f = std::clamp((static_cast<float>(x) + 0.5f) / static_cast<float>(d) - 0.5f, 0.0f, static_cast<float>(cells - 1)), whole = std::floor(f);
            const auto k = static_cast<size_t>(whole);
            axis.between.push_back({k, std::min(k + 1, cells - 1), f - whole});
        }
        return axis;
    }

    // Pour une gaussienne qui déborde largement de l'image : le premier et le dernier pixel ont chacun leur case, car ils valent
    // pour tout ce qui est au-dehors
    static GridAxis withBorders(size_t n, float sigma)
    {
        GridAxis axis;
        const size_t d = std::clamp<size_t>(static_cast<size_t>(sigma) / 4, 1, std::max<size_t>(n / 32, 1));
        axis.ends.push_back(1);
        for (size_t x = 1; x + 1 < n; x += d) axis.ends.push_back(std::min(x + d, n - 1));
        if (n > 1) axis.ends.push_back(n);
        const std::vector<size_t> centres = axis.doubledCentres();
        const size_t last = centres.size() - 1;
        axis.between.reserve(n);
        for (size_t x = 0, k = 0; x < n; ++x) {
            while (k < last && centres[k + 1] <= 2 * x) ++k;
            const size_t next = std::min(k + 1, last);
            axis.between.push_back({k, next, next > k ? static_cast<float>(2 * x - centres[k]) / static_cast<float>(centres[next] - centres[k]) : 0.0f});
        }
        return axis;
    }

    // Deux fois le centre de chaque case : un nombre entier de pixels
    std::vector<size_t> doubledCentres() const
    {
        std::vector<size_t> out;
        size_t start = 0;
        for (const size_t end : ends) out.push_back(start + end - 1), start = end;
        return out;
    }

    struct Kernel {
        size_t first; // la première case qu'atteint la gaussienne autour de celle-ci
        std::vector<float> weights;
    };
    // Les cases du bord comptent aussi pour les pixels au-delà d'elles, qui répètent le bord
    std::vector<Kernel> kernels(float sigma) const
    {
        const std::vector<size_t> centres = doubledCentres();
        const size_t last = centres.size() - 1;
        const auto reach = static_cast<size_t>(std::ceil(8 * sigma)); // 4 σ, en demi-pixels
        std::vector<double> gauss(centres[last] + reach + 3);
        for (size_t i = 0; i < gauss.size(); ++i) {
            const double u = static_cast<double>(i) / static_cast<double>(sigma);
            gauss[i] = std::exp(-0.125 * u * u);
        }
        std::vector<double> tail = gauss; // la somme de gauss depuis chaque rang, d'un pixel entier à l'autre
        for (size_t i = tail.size() - 2; i-- > 0;) tail[i] += tail[i + 2];
        std::vector<Kernel> out;
        out.reserve(centres.size());
        for (const size_t o : centres) {
            Kernel k{0, {}};
            while (centres[k.first] + reach < o) ++k.first;
            for (size_t i = k.first; i <= last && centres[i] <= o + reach; ++i) {
                double w = gauss[o > centres[i] ? o - centres[i] : centres[i] - o];
                if (i == 0) w += tail[o + 2];
                if (i == last) w += tail[centres[last] - o + 2];
                k.weights.push_back(static_cast<float>(w));
            }
            out.push_back(std::move(k));
        }
        return out;
    }
};

// Floute la grille des couples (luminosité pondérée, poids) par les noyaux de ses colonnes, puis de ses lignes
void blurWithBorders(std::vector<float>& grid, const std::vector<GridAxis::Kernel>& columns, const std::vector<GridAxis::Kernel>& rows)
{
    const size_t w = columns.size(), h = rows.size();
    std::vector<float> across(grid.size(), 0.0f);
    for (size_t y = 0; y < h; ++y)
        for (size_t x = 0; x < w; ++x) {
            float sum = 0, weight = 0;
            const float* cell = &grid[2 * (y * w + columns[x].first)];
            for (const float k : columns[x].weights) sum += cell[0] * k, weight += cell[1] * k, cell += 2;
            across[2 * (y * w + x)] = sum;
            across[2 * (y * w + x) + 1] = weight;
        }
    std::fill(grid.begin(), grid.end(), 0.0f);
    for (size_t y = 0; y < h; ++y) {
        float* const out = &grid[2 * y * w];
        const float* from = &across[2 * rows[y].first * w];
        for (const float k : rows[y].weights) {
            for (size_t i = 0; i < 2 * w; ++i) out[i] += from[i] * k;
            from += 2 * w;
        }
    }
}

// La moyenne de lum sous une gaussienne de sigma, pondérée par la ressemblance à guide (filtre bilatéral par niveaux, Durand et
// Dorsey). borders : poids exacts, et cases à part pour le bord, pour une gaussienne à peu près aussi large que l'image
std::vector<float> edgeAwareAverage(const std::vector<float>& lum, const std::vector<float>& guide, int w, int h, float sigma, bool borders)
{
    constexpr int kLevels = 17;
    const int d = std::max(static_cast<int>(std::floor(sigma / 4)), 1);
    const auto axis = [&](int n) { return borders ? GridAxis::withBorders(static_cast<size_t>(n), sigma) : GridAxis::even(static_cast<size_t>(n), static_cast<size_t>(d)); };
    const GridAxis columns = axis(w), rows = axis(h);
    std::vector<GridAxis::Kernel> across, down;
    if (borders) across = columns.kernels(sigma), down = rows.kernels(sigma);
    const size_t width = static_cast<size_t>(w), rw = columns.ends.size(), rh = rows.ends.size(), cells = rw * rh;
    const float step = 1.0f / (kLevels - 1);
    std::vector<float> avg(kLevels * cells);
    parallelFor(kLevels, [&](size_t k) {
        const float g = static_cast<float>(k) * step; // un voisin ne compte plus à un écart de 1
        std::vector<float> buf(2 * cells, 0.0f);
        const float* l = lum.data();
        for (size_t cy = 0, y = 0; cy < rh; ++cy)
            for (; y < rows.ends[cy]; ++y) {
                float* c = &buf[2 * cy * rw];
                for (size_t cx = 0, x = 0; cx < rw; ++cx, c += 2)
                    for (; x < columns.ends[cx]; ++x, ++l) {
                        const float wgt = std::max(1 - std::abs(*l - g), 0.0f);
                        c[0] += wgt * *l;
                        c[1] += wgt;
                    }
            }
        if (borders) blurWithBorders(buf, across, down);
        else gaussBlurImpl(buf, static_cast<int>(rw), static_cast<int>(rh), 2, sigma / static_cast<float>(d));
        for (size_t i = 0; i < cells; ++i) avg[k * cells + i] = buf[2 * i + 1] > 1e-6f ? buf[2 * i] / buf[2 * i + 1] : g;
    });
    std::vector<float> out(lum.size());
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        const GridAxis::Between& v = rows.between[y];
        for (size_t x = 0; x < width; ++x) {
            const GridAxis::Between& u = columns.between[x];
            const auto at = [&](size_t k) {
                const float* a = &avg[k * cells];
                const float top = a[v.from * rw + u.from] + (a[v.from * rw + u.to] - a[v.from * rw + u.from]) * u.share;
                const float bot = a[v.to * rw + u.from] + (a[v.to * rw + u.to] - a[v.to * rw + u.from]) * u.share;
                return top + (bot - top) * v.share;
            };
            const float t = std::min(std::clamp(guide[y * width + x], 0.0f, 1.0f) / step, kLevels - 1 - 1e-4f);
            const auto k = static_cast<size_t>(std::floor(t));
            const float f = t - static_cast<float>(k);
            out[y * width + x] = at(k) * (1 - f) + at(k + 1) * f;
        }
    });
    return out;
}

// Luminosité de voisinage qui respecte les bords
std::vector<float> neighbourhood(const std::vector<float>& lum, int w, int h, float radius)
{
    constexpr float kSpatial = 1.1424f, kGuide = 1.3559f;
    std::vector<float> guide = lum;
    gaussBlurImpl(guide, w, h, 1, kGuide);
    const float sigma = kSpatial * radius;
    if (sigma < 0.3f) return guide;
    // Au-delà de l'image, ses pixels du bord se répètent. Une gaussienne à peu près aussi large que l'image voit surtout ceux-là :
    // il leur faut des cases à eux et des poids exacts, sinon le résultat glisse vers la simple moyenne (PhotoCraft #26557). Du
    // quart à la moitié du petit côté, un calcul passe à l'autre peu à peu, sans saut d'un Rayon au suivant
    const float wide = std::clamp(4 * sigma / static_cast<float>(std::min(w, h)) - 1, 0.0f, 1.0f);
    std::vector<float> out = edgeAwareAverage(lum, guide, w, h, sigma, wide == 1);
    if (wide > 0 && wide < 1) {
        const std::vector<float> exact = edgeAwareAverage(lum, guide, w, h, sigma, true);
        for (size_t i = 0; i < out.size(); ++i) out[i] += (exact[i] - out[i]) * wide;
    }
    return out;
}

// Masque tonal pour Ton (0..100) aux 256 niveaux : 1 − fonction de répartition d'une loi Bêta ajustée
std::array<float, 256> tonalMask(float tone)
{
    static constexpr float kBeta[20][2] = {{1.9468f, 22.9366f}, {1.7770f, 18.3471f}, {1.6403f, 14.7559f}, {1.5270f, 11.9346f}, {1.4269f, 9.6467f},
                                           {1.3470f, 7.8430f},  {1.2807f, 6.4038f},  {1.2240f, 5.2384f},  {1.1772f, 4.2967f},  {1.1373f, 3.5350f},
                                           {1.1021f, 2.9109f},  {1.0755f, 2.4186f},  {1.0508f, 2.0189f},  {1.0307f, 1.7034f},  {1.0140f, 1.4583f},
                                           {1.0015f, 1.2758f},  {1.0f, 1.1403f},     {1.0f, 1.0510f},     {1.0f, 1.0002f},     {1.0f, 1.0f}};
    const float t = std::clamp(tone, 0.0f, 95.0f) / 5;
    const int i = std::min(static_cast<int>(std::floor(t)), 18);
    const float f = t - i;
    const double a = kBeta[i][0] + (kBeta[i + 1][0] - kBeta[i][0]) * f, b = kBeta[i][1] + (kBeta[i + 1][1] - kBeta[i][1]) * f;
    constexpr int kSub = 16;
    const int n = 255 * kSub;
    std::array<double, 256> cum{};
    double acc = 0;
    for (int j = 0; j < n; ++j) {
        const double x = (j + 0.5) / n;
        acc += std::exp((a - 1) * std::log(x) + (b - 1) * std::log(1 - x));
        if ((j + 1) % kSub == 0) cum[(j + 1) / kSub] = acc;
    }
    const double total = std::max(acc, 1e-300);
    std::array<float, 256> m{};
    for (int k = 0; k < 256; ++k) m[k] = static_cast<float>(1 - cum[k] / total);
    return m;
}

// Force de la courbe selon Quantité : 0 à 0, 1 vers 15, 2 à 50, 3 à 100
float shStrength(float amount)
{
    const float u = std::pow(std::clamp(amount, 0.0f, 100.0f) / 100, 0.6216f);
    return u <= 0.3f ? u / 0.3f : (1 + 20 * u) / 7;
}

// 1 − (1 − v)^q, entre q = 2^⌊s⌋ et 2^(⌊s⌋+1)
float shLift(float s, float v)
{
    const int n = std::clamp(static_cast<int>(std::floor(s)), 0, 2);
    const float t = std::clamp(s - n, 0.0f, 1.0f), c = std::clamp(1 - v, 0.0f, 1.0f);
    float lo = 1;
    for (int i = 0; i < (1 << n); ++i) lo *= c;
    return 1 - ((1 - t) * lo + t * lo * lo);
}

float interpTable(const std::pair<float, float>* table, int count, float x)
{
    if (x <= table[0].first) return table[0].second;
    for (int i = 0; i + 1 < count; ++i)
        if (x <= table[i + 1].first)
            return table[i].second + (table[i + 1].second - table[i].second) * (x - table[i].first) / (table[i + 1].first - table[i].first);
    return table[count - 1].second;
}

float shMidtone(float m, float y)
{
    if (m == 0) return y;
    static constexpr float kRows[11][3] = {{-100, -0.6955f, 2.267f}, {-75, -0.5873f, 2.362f}, {-50, -0.4429f, 2.492f}, {-25, -0.2514f, 2.667f},
                                           {-10, -0.1088f, 2.803f},  {0, 0, 2.9f},           {10, 0.1206f, 3.016f},    {25, 0.3262f, 3.216f},
                                           {50, 0.7423f, 3.625f},    {75, 1.2635f, 4.160f},  {100, 1.9032f, 4.850f}};
    std::pair<float, float> ks[11], ps[11];
    for (int i = 0; i < 11; ++i) {
        ks[i] = {kRows[i][0], kRows[i][1]};
        ps[i] = {kRows[i][0], kRows[i][2]};
    }
    const float k = interpTable(ks, 11, m), p = interpTable(ps, 11, m);
    return std::clamp(y + k * (y - 0.5f) * std::pow(std::max(4 * y * (1 - y), 0.0f), p), 0.0f, 1.0f);
}

// Écrêtage du noir et du blanc : étire la nouvelle luminosité pour que black % et white % des pixels atteignent 0 et 1
void clipLevels(std::vector<float>& y2, const std::vector<std::array<float, 4>>& px, float black, float white)
{
    if (black <= 0 && white <= 0) return;
    std::vector<uint32_t> hist(4096, 0);
    uint32_t n = 0;
    for (size_t i = 0; i < y2.size(); ++i)
        if (px[i][3] > 0) {
            ++hist[static_cast<size_t>(std::lround(std::clamp(y2[i], 0.0f, 1.0f) * 4095))];
            ++n;
        }
    if (n == 0) return;
    const auto find = [&](float pct, bool rev) {
        const auto target = static_cast<uint32_t>(std::clamp(pct, 0.0f, 50.0f) / 100 * n);
        uint32_t acc = 0;
        for (int k = 0; k < 4096; ++k) {
            const int i = rev ? 4095 - k : k;
            acc += hist[i];
            if (acc > target) return i / 4095.0f;
        }
        return rev ? 0.0f : 1.0f;
    };
    const float lo = black > 0 ? find(black, false) : 0, hi = white > 0 ? find(white, true) : 1;
    if (hi - lo < 1e-3f) return;
    for (float& y : y2) y = std::clamp((y - lo) / (hi - lo), 0.0f, 1.0f);
}

} // namespace

void gaussBlur(std::vector<float>& buf, int w, int h, int n, float sigma) { gaussBlurImpl(buf, w, h, n, sigma); }

ToneFadeMask toneFadeMask(int fade, int width)
{
    ToneFadeMask mask{tonalMask(static_cast<float>(width)), {}};
    // Sur une transition forte, l'estompage monte plus lentement que sur
    // les variations faibles. Interpoler les puissances successives comme
    // pour Tons foncés/Tons clairs, en partant d'un effet nul.
    const float s = shStrength(static_cast<float>(fade));
    for (size_t i = 0; i < mask.contrast.size(); ++i) {
        const float d = static_cast<float>(i) / 255, d2 = d * d;
        const float k = s < 1 ? s * (1 - d) : s < 2 ? std::lerp(1 - d, 1 - d2, s - 1) : std::lerp(1 - d2, 1 - d2 * d2, s - 2);
        mask.contrast[i] = k;
    }
    return mask;
}

void shadowsHighlightsPixels(std::vector<std::array<float, 4>>& px, int w, int h, const ShadowsHighlights& p)
{
    if (px.empty() || px.size() != static_cast<size_t>(w) * h) return;
    // Écrêtages et Couleur n'agissent qu'avec une quantité de Tons foncés ou de Tons clairs. Sans elle, seul
    // Tons moyens change l'image (PhotoCraft #26552).
    const bool amounts = p.shadowAmount > 0 || p.highlightAmount > 0;
    if (!amounts && p.midtone == 0) return;
    const float color = amounts ? p.color : 0;
    std::vector<float> lum(px.size());
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        for (size_t i = y * static_cast<size_t>(w), end = i + static_cast<size_t>(w); i < end; ++i) lum[i] = (std::max({px[i][0], px[i][1], px[i][2]}) + luma601(px[i].data())) / 2;
    });
    std::vector<float> ls, lh;
    if (p.shadowAmount > 0) ls = neighbourhood(lum, w, h, p.shadowRadius);
    if (p.highlightAmount > 0) lh = !ls.empty() && std::abs(p.highlightRadius - p.shadowRadius) < 1e-3f ? ls : neighbourhood(lum, w, h, p.highlightRadius);
    const std::array<float, 256> ms = tonalMask(p.shadowTone), mh = tonalMask(p.highlightTone);
    const float ss = shStrength(p.shadowAmount), hs = shStrength(p.highlightAmount);
    const auto level = [](float v) { return static_cast<size_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255)); };
    std::vector<float> y2(px.size());
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        for (int x = 0; x < w; ++x) {
            const size_t i = y * w + x;
            const auto& q = px[i];
            float adj[3] = {q[0], q[1], q[2]};
            if (!ls.empty()) {
                const float m = ms[level(ls[i])];
                for (float& v : adj) v += m * (shLift(ss, v) - v);
            }
            if (!lh.empty()) {
                const float m = mh[255 - level(lh[i])];
                for (int c = 0; c < 3; ++c) adj[c] -= m * (shLift(hs, 1 - q[c]) - (1 - q[c]));
            }
            y2[i] = shMidtone(p.midtone, std::clamp(luma601(adj), 0.0f, 1.0f));
        }
    });
    if (amounts) clipLevels(y2, px, p.blackClip, p.whiteClip);
    // Au-delà de 40, le gain et sa puissance sont relevés à 40, 60, 75 et 100 (PhotoCraft #26558) : petites et grandes
    // corrections saturent de plus en plus pareil
    static constexpr std::pair<float, float> kUp[] = {{0, 0},         {1, 0.1566f},  {2, 0.2271f},  {5, 0.3776f},  {10, 0.5653f},
                                                      {20, 0.8669f},  {40, 1.315f},  {60, 1.578f},  {75, 1.747f},  {100, 1.965f}};
    static constexpr std::pair<float, float> kUpPower[] = {{20, 1}, {40, 0.99f}, {60, 0.94f}, {75, 0.905f}, {100, 0.87f}};
    static constexpr std::pair<float, float> kDown[] = {{0, 0}, {25, 0.494f}, {50, 0.813f}, {75, 1.027f}, {100, 1.212f}};
    const float gain = color >= 0 ? interpTable(kUp, std::size(kUp), color) : interpTable(kDown, std::size(kDown), -color);
    const float power = color >= 0 ? interpTable(kUpPower, std::size(kUpPower), color) : 1.26f;
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        for (int x = 0; x < w; ++x) {
            auto& q = px[y * w + x];
            if (q[3] <= 0) continue;
            const float y1 = luma601(q.data()), yn = y2[y * w + x];
            const float f = std::abs(yn - y1) / std::max({yn, y1, 1e-6f});
            const float change = gain * std::pow(f, power), g = color >= 0 ? std::exp(change) : std::max(0.0f, 1 - change);
            const float d[3] = {(q[0] - y1) * g, (q[1] - y1) * g, (q[2] - y1) * g};
            // La différence de couleur raccourcie là où elle sortirait de 0..1
            float k = 1;
            for (float v : d) {
                if (v > 1e-9f) k = std::min(k, (1 - yn) / v);
                else if (v < -1e-9f) k = std::min(k, yn / -v);
            }
            k = std::clamp(k, 0.0f, 1.0f);
            for (int c = 0; c < 3; ++c) q[c] = std::clamp(yn + k * d[c], 0.0f, 1.0f);
        }
    });
}

Rect shadowsHighlights(Plane& layer, const Rect& docBounds, const ShadowsHighlights& p, const Mask& selection)
{
    if (layer.pixels.color())
        return mapRgbaArea(layer, docBounds, selection, [&p](std::vector<std::array<float, 4>>& px, Rect r) { shadowsHighlightsPixels(px, r.w, r.h, p); });
    // Toute l'image du calque (le voisinage dépasse la sélection), puis le résultat dosé par la sélection
    Rect area = layer.pixels.bounds();
    if (layer.pixels.fillValue().a > 0) area = area.united(docBounds.translated(-layer.x, -layer.y));
    if (area.empty()) return {};
    std::vector<uint8_t> raw(static_cast<size_t>(area.w) * area.h * 4);
    layer.pixels.readRect(area, raw.data(), static_cast<std::ptrdiff_t>(area.w) * 4);
    std::vector<std::array<float, 4>> px(static_cast<size_t>(area.w) * area.h);
    parallelFor(static_cast<size_t>(area.h), [&](size_t y) {
        for (size_t i = y * static_cast<size_t>(area.w), end = i + static_cast<size_t>(area.w); i < end; ++i) {
            const Rgba8 s = unpremultiply({raw[i * 4], raw[i * 4 + 1], raw[i * 4 + 2], raw[i * 4 + 3]});
            px[i] = {s.r / 255.0f, s.g / 255.0f, s.b / 255.0f, s.a / 255.0f};
        }
    });
    shadowsHighlightsPixels(px, area.w, area.h, p);
    const int ox = area.x + layer.x, oy = area.y + layer.y;
    const auto fn = [&](Rgba8 c, int x, int y) -> Rgba8 {
        const int lx = x - ox, ly = y - oy;
        if (lx < 0 || ly < 0 || lx >= area.w || ly >= area.h) return c;
        const auto& q = px[static_cast<size_t>(ly) * area.w + lx];
        return {toByte(q[0]), toByte(q[1]), toByte(q[2]), c.a};
    };
    return mapPixels(layer, docBounds, selection, fn);
}

// ------------------------------------------------------------------ Correspondance de couleurs, Correspondance de la couleur

std::optional<Lut3d> parseCube(const std::string& text, std::string* error)
{
    auto lut = parseCubeLut(decodeLutText(text), error);
    if (!lut) return std::nullopt;
    if (!lut->domainIsDefault()) {
        if (error) *error = translate("core", "domaine autre que 0..1");
        return std::nullopt;
    }
    return Lut3d{lut->size, std::move(lut->data)};
}

bool loadColorLookup(Adjustment& a, const std::string& fileName, const std::string& bytes, std::string* error, std::optional<LutFormat> format,
                     const IccProfile* space)
{
    const LutFormat f = format ? *format : detectLutFormat(fileName, bytes);
    const auto profile = isLookupProfile(f) ? openLookupProfile(f, bytes, space, error) : nullptr;
    if (isLookupProfile(f) && !profile) return false;
    auto lut = profile ? profile->fallback() : parseLutAs(f, bytes, error);
    if (!lut) return false;
    const std::string base = fileName.substr(fileName.find_last_of("/\\") == std::string::npos ? 0 : fileName.find_last_of("/\\") + 1);
    if (!lut->domainIsDefault()) {
        if (error) {
            const auto three = [](const std::array<float, 3>& v) { return std::format("[{}, {}, {}]", v[0], v[1], v[2]); };
            *error = arg(arg(arg(translate("core", "« %1 » déclare DOMAIN_MIN %2 / DOMAIN_MAX %3 : la Correspondance de couleurs applique le "
                                                   "domaine 0..1, le look serait décalé ; un autre domaine n'est pas encore pris en charge"),
                                 base),
                             three(lut->domainMin)),
                         three(lut->domainMax));
        }
        return false;
    }
    a.lutSize = lut->size;
    a.lut = std::make_shared<const std::vector<float>>(std::move(lut->data));
    a.lutName = base;
    a.lutSource = std::make_shared<const std::vector<uint8_t>>(bytes.begin(), bytes.end());
    a.lutFormat = f;
    a.lutProfile = profile;
    a.lutDataBgr = a.lutTableRgb = false;
    return true;
}

Adjustment lookupInSpace(const Adjustment& a, const IccProfile* space)
{
    if (a.kind != Adjustment::Kind::ColorLookup || !isLookupProfile(a.lutFormat) || !a.lutSource) return a;
    Adjustment out = a;
    return loadColorLookup(out, a.lutName, std::string(a.lutSource->begin(), a.lutSource->end()), nullptr, a.lutFormat, space) ? out : a;
}

bool canOrderColorLookup(const Adjustment& a)
{
    if (!a.lut || !a.lutSource || a.lutSource->empty() || a.lutFormat != LutFormat::Cube) return false;
    const auto& bytes = *a.lutSource;
    return is3dCube(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
}

bool setColorLookupOrder(Adjustment& a, bool bgrData, bool rgbTable)
{
    if (bgrData == a.lutDataBgr && rgbTable == a.lutTableRgb) return true;
    if (!canOrderColorLookup(a) || a.lutSize < 2 || a.lutSize > kLutMaxSize) return false;
    const auto n = static_cast<size_t>(a.lutSize);
    if (a.lut->size() != n * n * n * 3) return false;
    // Les deux permutations sont indépendantes et chacune est sa propre inverse.
    // Ne jamais modifier les triplets partagés avec un autre calque ou l'historique.
    auto data = std::make_shared<std::vector<float>>(*a.lut);
    if (rgbTable != a.lutTableRgb) {
        for (size_t b = 0; b < n; ++b)
            for (size_t g = 0; g < n; ++g)
                for (size_t r = 0; r < b; ++r) {
                    const auto i = 3 * ((b * n + g) * n + r), j = 3 * ((r * n + g) * n + b);
                    for (size_t k = 0; k < 3; ++k) std::swap((*data)[i + k], (*data)[j + k]);
                }
    }
    if (bgrData != a.lutDataBgr)
        for (size_t i = 0; i < data->size(); i += 3) std::swap((*data)[i], (*data)[i + 2]);
    a.lut = std::move(data);
    a.lutDataBgr = bgrData;
    a.lutTableRgb = rgbTable;
    return true;
}

bool setColorLookupLook(Adjustment& a, std::string_view id)
{
    if (id.empty() || id == "none") {
        a.lut.reset();
        a.lutSize = 0;
        a.lutName.clear();
        a.lutSource.reset();
        a.lutProfile.reset();
        a.lutFormat = LutFormat::Cube;
        a.lutDataBgr = a.lutTableRgb = false;
        return true;
    }
    auto lut = builtinLook(id);
    if (!lut) return false;
    a.lutSize = lut->size;
    a.lut = std::make_shared<const std::vector<float>>(std::move(lut->data));
    a.lutName = lut->title;
    a.lutSource.reset();
    a.lutProfile.reset();
    a.lutFormat = LutFormat::Cube;
    a.lutDataBgr = a.lutTableRgb = false;
    return true;
}

void sampleColorLookup(const Adjustment& a, const float c[3], float out[3])
{
    if (a.lutProfile) a.lutProfile->apply(c, out);
    else sampleLut(*a.lut, a.lutSize, c, a.tetrahedral, out);
}

void lut3dSample(const std::vector<float>& lut, int n, const float c[3], bool tetrahedral, float out[3])
{
    sampleLut(lut, n, c, tetrahedral, out);
}

std::array<float, 3> srgbToLab(const float c[3]) { return toLab(c); }
std::array<float, 3> labToSrgb(const float lab[3]) { return fromLab(lab); }

namespace {

// Les logarithmes des réponses des cônes (Hunt-Pointer-Estevez, XYZ divisé par son blanc : un gris y donne trois réponses
// égales) d'une couleur sRVB, tournés vers un axe achromatique et deux axes opposés, jaune-bleu et rouge-vert, comme dans
// « Color Transfer between Images » de Reinhard et autres (2001). Le plancher donne un logarithme au noir ; PhotoCraft l'a
// ajusté sur les résultats de Photoshop (#25763)
constexpr float kConeFloor = 1.1e-5f;
constexpr float kOpponentD50[3] = {0.96422f, 1.0f, 0.82521f};
constexpr float kSrgbToXyzD50[3][3] = {{0.436074f, 0.385064f, 0.143080f}, {0.222504f, 0.716878f, 0.060618f}, {0.013932f, 0.097104f, 0.714173f}};
constexpr float kXyzToCone[3][3] = {{0.38971f, 0.68898f, -0.07868f}, {-0.22981f, 1.18340f, 0.04641f}, {0, 0, 1}};
constexpr float kConeToXyz[3][3] = {{1.9101968f, -1.1121239f, 0.201908f}, {0.3709501f, 0.6290543f, -0.0000081f}, {0, 0, 1}};
constexpr float kXyzD50ToSrgb[3][3] = {{3.133856f, -1.616867f, -0.490615f}, {-0.978768f, 1.916142f, 0.033454f}, {0.071945f, -0.228991f, 1.405243f}};

std::array<float, 3> times(const float (&m)[3][3], const std::array<float, 3>& v)
{
    std::array<float, 3> out{};
    for (size_t i = 0; i < 3; ++i) out[i] = m[i][0] * v[0] + m[i][1] * v[1] + m[i][2] * v[2];
    return out;
}

std::array<float, 3> toCones(const std::array<float, 3>& rgb)
{
    std::array<float, 3> v = times(kSrgbToXyzD50, {srgbToLinear(rgb[0]), srgbToLinear(rgb[1]), srgbToLinear(rgb[2])});
    for (size_t i = 0; i < 3; ++i) v[i] /= kOpponentD50[i];
    return times(kXyzToCone, v);
}

// L'inverse. Une couleur hors gamme est coupée au point blanc en XYZ, puis aux bornes du sRVB, comme dans Photoshop
std::array<float, 3> fromCones(const std::array<float, 3>& cones)
{
    std::array<float, 3> c = times(kConeToXyz, cones);
    for (size_t i = 0; i < 3; ++i) c[i] = std::clamp(c[i] * kOpponentD50[i], 0.0f, kOpponentD50[i]);
    c = times(kXyzD50ToSrgb, c);
    for (float& x : c) x = linearToSrgb(std::clamp(x, 0.0f, 1.0f));
    return c;
}

std::array<float, 3> toOpponent(const std::array<float, 3>& cones)
{
    std::array<float, 3> v = cones;
    for (float& c : v) c = std::log(std::max(c, 0.0f) + kConeFloor);
    return {(v[0] + v[1] + v[2]) / std::sqrt(3.0f), (v[0] + v[1] - 2 * v[2]) / std::sqrt(6.0f), (v[0] - v[1]) / std::sqrt(2.0f)};
}

std::array<float, 3> fromOpponent(const std::array<float, 3>& v)
{
    constexpr float kMaxLog = 16; // au-delà de toute couleur : les exponentielles restent finies
    const float l = v[0] / std::sqrt(3.0f), a = v[1] / std::sqrt(6.0f), b = v[2] / std::sqrt(2.0f);
    std::array<float, 3> c{l + a + b, l + a - b, l - 2 * a};
    for (float& x : c) x = std::exp(std::min(x, kMaxLog)) - kConeFloor;
    return fromCones(c);
}

// La teinte d'une couleur pour l'Intensité (PhotoCraft #25759) : le logarithme de ses trois cônes moins leur moyenne, light
std::array<float, 3> coneTint(const std::array<float, 3>& cones, float* light = nullptr)
{
    constexpr float floor = 1e-6f; // un logarithme pour le noir, ajusté à part de kConeFloor
    std::array<float, 3> v{};
    for (size_t i = 0; i < 3; ++i) v[i] = std::log(std::max(cones[i], floor));
    const float mean = (v[0] + v[1] + v[2]) / 3;
    for (float& c : v) c -= mean;
    if (light) *light = mean;
    return v;
}

// Le contraste des couleurs que laisse l'Intensité, d'après celui à 100 : son logarithme s'ajoute, et à 0 tout prend la même teinte
float intensityGain(float at100, float intensity) { return std::max(at100 + std::log(std::max(intensity / 100, std::numeric_limits<float>::min())), 0.0f); }

} // namespace

std::optional<LabStats> labStats(const Plane& layer, const Rect& docBounds, const Mask* selection)
{
    const Rect area = layer.bounds().intersected(docBounds);
    if (area.empty()) return std::nullopt;
    double origin[9]{}, sum[9]{}, sq[9]{}, wsum = 0;
    const auto& color = layer.pixels.color();
    std::vector<uint8_t> row(static_cast<size_t>(area.w) * 4), cover(area.w, 255);
    std::vector<float> line(color ? row.size() : 0);
    const bool exact8 = !color || color->format.sample == SampleType::U8;
    const int values = exact8 ? 9 : 3;
    std::array<float, 9> v{};
    Rgba8 last{};
    bool known = false; // v est celle de last
    for (int y = area.y; y < area.bottom(); ++y) {
        const Rect from{area.x - layer.x, y - layer.y, area.w, 1};
        if (color) readRgba(layer.pixels, color.get(), from, line.data());
        else layer.pixels.readRect(from, row.data(), static_cast<std::ptrdiff_t>(row.size()));
        if (selection && !selection->empty()) selection->readRow(y, area.x, area.w, cover.data());
        for (int x = 0; x < area.w; ++x) {
            const float* q = color ? line.data() + static_cast<size_t>(x) * 4 : nullptr;
            const Rgba8 s = color ? Rgba8{} : unpremultiply({row[x * 4], row[x * 4 + 1], row[x * 4 + 2], row[x * 4 + 3]});
            const double w = (color ? static_cast<double>(q[3]) : s.a / 255.0) * cover[x] / 255.0;
            if (w <= 0) continue;
            const float c[3] = {color ? q[0] : s.r / 255.0f, color ? q[1] : s.g / 255.0f, color ? q[2] : s.b / 255.0f};
            if (const Rgba8 key{s.r, s.g, s.b, 255}; color || !known || !(key == last)) {
                const std::array<float, 3> lab = toLab(c);
                std::copy(lab.begin(), lab.end(), v.begin());
                if (exact8) {
                    const std::array<float, 3> cones = toCones({c[0], c[1], c[2]}), o = toOpponent(cones), tint = coneTint(cones);
                    std::copy(o.begin(), o.end(), v.begin() + 3);
                    std::copy(tint.begin(), tint.end(), v.begin() + 6);
                    last = key;
                    known = true;
                }
            }
            for (int k = 0; k < values; ++k) {
                // Centrer les sommes sur le premier pixel garde la variance d’un aplat exactement nulle.
                if (wsum == 0) origin[k] = v[static_cast<size_t>(k)];
                const double delta = v[static_cast<size_t>(k)] - origin[k];
                sum[k] += w * delta;
                sq[k] += w * delta * delta;
            }
            wsum += w;
        }
    }
    if (wsum <= 0) return std::nullopt;
    LabStats st;
    st.exact8 = exact8;
    st.rgb8 = !color || (exact8 && color->format.mode == ColorMode::Rgb);
    for (int k = 0; k < values; ++k) {
        const size_t i = static_cast<size_t>(k % 3);
        (k < 3 ? st.mean : k < 6 ? st.opponentMean : st.tint)[i] = static_cast<float>(origin[k] + sum[k] / wsum);
        if (k < 6) (k < 3 ? st.std : st.opponentStd)[i] = static_cast<float>(std::sqrt(std::max(sq[k] / wsum - (sum[k] / wsum) * (sum[k] / wsum), 0.0)));
    }
    return st;
}

Rect matchColor(Plane& layer, const Rect& docBounds, const LabStats& target, const std::optional<LabStats>& source, const MatchColor& o,
                const Mask& selection)
{
    // Transfert de Reinhard dans Lab : chaque couche décalée et mise à l'échelle vers les statistiques de la source
    const LabStats src = source.value_or(target);
    const float lum = o.luminance / 100, inten = o.intensity / 100, fade = source ? std::clamp(o.fade / 100, 0.0f, 1.0f) : 0;
    if (fade == 1) return {};
    // Les pixels du calque par match(couleur RVB)
    const auto& color = layer.pixels.color();
    const auto map = [&](const auto& match) -> Rect {
        if (color)
            return mapRgbaRows(layer, docBounds, selection, [&match](float* px, int n, int, int) {
                for (int i = 0; i < n; ++i, px += 4)
                    if (px[3] > 0) std::ranges::transform(match(px), px, [](float v) { return std::clamp(v, 0.0f, 1.0f); });
            });
        return mapPixels(layer, docBounds, selection, [&match](Rgba8 p) -> Rgba8 {
            const float c[3] = {p.r / 255.0f, p.g / 255.0f, p.b / 255.0f};
            const std::array<float, 3> o = match(c);
            return {toByte(o[0]), toByte(o[1]), toByte(o[2]), p.a};
        });
    };
    if (source && target.exact8 && source->exact8 && o.intensity == 100 && !o.neutralize) {
        // Vers la moyenne et l'écart de la source sur les axes opposés (PhotoCraft #25763). La Luminance s'ajoute à l'axe
        // achromatique, un logarithme ; le Fondu mélange dans ce même espace, pas en RVB
        const float lift = std::log(std::max(lum, 0.01f));
        if (target.opponentMean == src.opponentMean && target.opponentStd == src.opponentStd && lift == 0) return {};
        // Une source d'une seule couleur n'a pas d'écart à donner : la cible garde le sien, sauf entre rouge et vert. Une
        // source grise n'en a que sur l'axe achromatique, et rend la cible grise
        constexpr float kLowSpread = 1e-4f, kOneColour[3] = {1, 1, 0};
        const bool oneColour = std::ranges::all_of(src.opponentStd, [](float s) { return s < kLowSpread; });
        std::array<float, 3> ratio{};
        for (size_t k = 0; k < 3; ++k)
            ratio[k] = target.opponentStd[k] <= kLowSpread ? 1 : oneColour ? kOneColour[k] : src.opponentStd[k] / target.opponentStd[k];
        return map([=](const float c[3]) -> std::array<float, 3> {
            const std::array<float, 3> from = toOpponent(toCones({c[0], c[1], c[2]}));
            std::array<float, 3> to{};
            for (size_t k = 0; k < 3; ++k) {
                to[k] = (from[k] - target.opponentMean[k]) * ratio[k] + src.opponentMean[k] + (k == 0 ? lift : 0);
                to[k] += (from[k] - to[k]) * fade;
            }
            return fromOpponent(to);
        });
    }
    // La Luminance seule, en RVB 8 bits : le même décalage de l'axe achromatique, sur la couleur du pixel (PhotoCraft #25758)
    if (!source && target.rgb8 && o.intensity == 100 && !o.neutralize && o.luminance != 100) {
        const float lift = std::log(std::max(lum, 0.01f));
        return map([lift](const float c[3]) -> std::array<float, 3> {
            std::array<float, 3> v = toOpponent(toCones({c[0], c[1], c[2]}));
            v[0] += lift;
            return fromOpponent(v);
        });
    }
    // Une source uniforme déplace la moyenne sans écraser les écarts de la cible (#25755).
    const auto spread = [](float own, float wanted) {
        constexpr float lowSpread = 1e-4f;
        if (own <= lowSpread) return 1.0f;
        const float ratio = wanted / own;
        return wanted >= lowSpread ? ratio : std::lerp(1.f, ratio, std::clamp(wanted / lowSpread, 0.f, 1.f));
    };
    const bool rgb8 = target.rgb8 && src.rgb8 && o.luminance == 100 && fade == 0;
    if (rgb8 && o.neutralize && o.intensity == 100) {
        // Le même transfert sur les axes opposés, moins la dominante moyenne du résultat : en entier au noir, plus du tout au
        // blanc, qui garde sa couleur (PhotoCraft #25762)
        std::array<float, 3> ratio{};
        for (size_t k = 0; k < 3; ++k) ratio[k] = spread(target.opponentStd[k], src.opponentStd[k]);
        const float white = toOpponent(toCones({1, 1, 1}))[0];
        return map([=](const float c[3]) -> std::array<float, 3> {
            const std::array<float, 3> from = toOpponent(toCones({c[0], c[1], c[2]}));
            const float cast = 1 - std::min(std::exp(from[0] - white), 1.0f);
            std::array<float, 3> to{};
            for (size_t k = 0; k < 3; ++k) to[k] = (from[k] - target.opponentMean[k]) * ratio[k] + src.opponentMean[k] * (k == 0 ? 1 : 1 - cast);
            return fromOpponent(to);
        });
    }
    // L'Intensité seule (PhotoCraft #25759) : sans source, chaque couleur s'approche ou s'éloigne de la teinte moyenne du calque,
    // sa clarté gardée ; avec une source, elle s'ajoute au contraste pris à la source
    const bool measured = rgb8 && !o.neutralize && !o.partial;
    if (measured && !source) {
        if (o.intensity == 100) return {};
        const float gain = intensityGain(1, o.intensity);
        return map([gain, centre = target.tint](const float c[3]) -> std::array<float, 3> {
            float light = 0;
            std::array<float, 3> v = coneTint(toCones({c[0], c[1], c[2]}), &light);
            for (size_t k = 0; k < 3; ++k) v[k] = std::exp(light + centre[k] + (v[k] - centre[k]) * gain);
            return fromCones(v);
        });
    }
    float scale[3], dst[3] = {src.mean[0], src.mean[1], src.mean[2]};
    for (size_t k = 0; k < 3; ++k) {
        scale[k] = spread(target.std[k], src.std[k]);
        if (k > 0) scale[k] = measured ? intensityGain(scale[k], o.intensity) : scale[k];
    }
    if (o.neutralize) dst[1] = dst[2] = 0;
    const float colours = measured ? 1 : inten;
    return map([=](const float c[3]) -> std::array<float, 3> {
        const std::array<float, 3> lab = toLab(c);
        const float out[3] = {std::clamp(((lab[0] - target.mean[0]) * scale[0] + dst[0]) * lum, 0.0f, 100.0f),
                              ((lab[1] - target.mean[1]) * scale[1] + dst[1]) * colours, ((lab[2] - target.mean[2]) * scale[2] + dst[2]) * colours};
        const std::array<float, 3> rgb = fromLab(out);
        return {rgb[0] + (c[0] - rgb[0]) * fade, rgb[1] + (c[1] - rgb[1]) * fade, rgb[2] + (c[2] - rgb[2]) * fade};
    });
}

// ------------------------------------------------------------------ Virage HDR (PhotoCraft, tone.rs)

namespace {

// Les trois méthodes sans voisinage (PhotoCraft, hdr.rs, ajustées sur des mesures de Photoshop)
void hdrGlobalTone(std::vector<std::array<float, 4>>& px, const HdrToning& p)
{
    using Method = HdrToning::Method;
    const auto linear = [](const std::array<float, 4>& q) {
        return std::array<float, 3>{srgbToLinear(q[0]), srgbToLinear(q[1]), srgbToLinear(q[2])};
    };
    // Par blocs de pixels
    const auto each = [&px](const auto& fn) {
        constexpr size_t kChunk = 4096;
        parallelFor((px.size() + kChunk - 1) / kChunk, [&](size_t k) {
            for (size_t i = k * kChunk; i < std::min(px.size(), (k + 1) * kChunk); ++i)
                if (px[i][3] > 0) fn(px[i]);
        });
    };
    const auto luma709 = [](const std::array<float, 3>& c) { return 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2]; };
    if (p.method == Method::ExposureGamma || p.method == Method::HighlightCompression) {
        // Exposition et gamma : (lin × 2^exposition)^gamma par couche ; Compression des tons clairs : lin / (1 + Y)
        const bool compress = p.method == Method::HighlightCompression;
        const float k = std::pow(2.0f, p.exposure), g = std::clamp(p.gamma, 0.01f, 9.99f);
        each([&](std::array<float, 4>& q) {
            const auto c = linear(q);
            const float y = luma709(c);
            for (size_t n = 0; n < 3; ++n) q[n] = linearToSrgb(compress ? c[n] / (1 + y) : std::pow(std::clamp(c[n] * k, 0.0f, 1.0f), g));
        });
        return;
    }
    // Égaliser l'histogramme : la luminance logarithmique étalée, chaque classe plafonnée au quart du compte moyen
    constexpr int kBins = 272;
    constexpr float kFloor = 0.003f; // tout ce qui est plus foncé est noir
    const auto logLuma = [&](const std::array<float, 4>& q) { return std::log(std::max(luma709(linear(q)), kFloor)); };
    float lo = std::numeric_limits<float>::max(), hi = std::numeric_limits<float>::lowest();
    for (const auto& q : px) {
        if (q[3] <= 0) continue;
        const float v = logLuma(q);
        lo = std::min(lo, v);
        hi = std::max(hi, v);
    }
    if (hi - lo <= 1e-6f) return; // un seul ton, ou rien de visible
    const auto bin = [&](float v) { return static_cast<size_t>(std::min(static_cast<int>(std::clamp((v - lo) / (hi - lo), 0.0f, 1.0f) * (kBins - 1)), kBins - 1)); };
    std::array<double, kBins> table{};
    double total = 0;
    for (const auto& q : px)
        if (q[3] > 0) {
            ++table[bin(logLuma(q))];
            ++total;
        }
    double acc = 0;
    for (double& n : table) {
        acc += std::min(n, total / kBins / 4);
        n = acc;
    }
    const double first = table[0], range = acc - first;
    if (range <= 0) return;
    each([&](std::array<float, 4>& q) {
        const float target = srgbToLinear(static_cast<float>(std::clamp((table[bin(logLuma(q))] - first) / range, 0.0, 1.0)));
        const auto c = linear(q);
        const float y = luma709(c);
        for (size_t n = 0; n < 3; ++n) q[n] = linearToSrgb(y > 1e-7f ? std::clamp(c[n] / y * target, 0.0f, 1.0f) : target);
    });
}

} // namespace

void hdrToningPixels(std::vector<std::array<float, 4>>& px, int w, int h, const HdrToning& p)
{
    if (px.empty() || px.size() != static_cast<size_t>(w) * h) return;
    if (p.method != HdrToning::Method::LocalAdaptation) {
        hdrGlobalTone(px, p);
        return;
    }
    hdrLocalAdaptation(px, w, h, p, false);
}

void hdrLocalAdaptation(std::vector<std::array<float, 4>>& px, int w, int h, const HdrToning& p, bool meanAnchor)
{
    if (px.empty() || px.size() != static_cast<size_t>(w) * h) return;
    constexpr float kEps = 1e-4f;
    std::vector<float> logl(px.size());
    for (size_t i = 0; i < px.size(); ++i) logl[i] = std::log(std::max(luma601(px[i].data()), 0.0f) + kEps);
    std::vector<float> base = logl;
    const float sigma = std::max(p.radius, 1.0f) / 2;
    gaussBlur(base, w, h, 1, sigma);
    if (p.smoothEdges) {
        // Filtre guidé par la log-luminance elle-même. La variance distingue les
        // aplats des bords contrastés, où le flou seul ferait apparaître un halo.
        std::vector<float> slope(px.size());
        for (size_t i = 0; i < px.size(); ++i) slope[i] = logl[i] * logl[i];
        gaussBlur(slope, w, h, 1, sigma);
        constexpr float noise = .2f;
        for (size_t i = 0; i < px.size(); ++i) {
            const float variance = std::max(0.f, slope[i] - base[i] * base[i]);
            slope[i] = variance / (variance + noise * noise);
            base[i] *= 1.f - slope[i];
        }
        gaussBlur(slope, w, h, 1, sigma);
        gaussBlur(base, w, h, 1, sigma);
        for (size_t i = 0; i < px.size(); ++i) base[i] += slope[i] * logl[i];
    }
    // La base visible la plus claire devient le blanc ; la force compresse l'étendue de la base. Fusion HDR Pro : la base
    // est ramenée vers sa moyenne, qui ne bouge pas (PhotoCraft hdr_toning_mean_anchored)
    float anchor = -std::numeric_limits<float>::infinity();
    if (meanAnchor) {
        double sum = 0;
        size_t n = 0;
        for (size_t i = 0; i < px.size(); ++i)
            if (px[i][3] > 0) sum += base[i], ++n;
        anchor = static_cast<float>(sum / static_cast<double>(std::max<size_t>(n, 1)));
    } else {
        for (size_t i = 0; i < px.size(); ++i)
            if (px[i][3] > 0) anchor = std::max(anchor, base[i]);
    }
    if (!std::isfinite(anchor)) return;
    const float compress = meanAnchor ? 1 / (1 + std::max(p.strength, 0.0f)) : 1 / (1 + 3 * std::max(p.strength, 0.0f));
    const double hiC = p.highlight < 0 ? p.highlight / 300.0 : p.highlight / 200.0;
    const double hiKnee = hiC < 0 ? std::sqrt(-1 / (3 * hiC)) : std::numeric_limits<double>::infinity();
    const float detail = 1 + p.detail / 100, exposure = std::pow(2.0f, p.exposure), gamma = std::clamp(p.gamma, 0.01f, 9.99f);
    const bool curved = p.curve.size() >= 2;
    const std::array<float, 256> curve = hdrCurveSamples(p.curve, p.corners);
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        for (int x = 0; x < w; ++x) {
            const size_t i = y * w + x;
            auto& q = px[i];
            if (q[3] <= 0) continue;
            const float l0 = std::max(luma601(q.data()), 0.0f) + kEps;
            const float newLog = meanAnchor ? anchor + (base[i] - anchor) * compress + (logl[i] - base[i]) * detail
                                            : ((base[i] - anchor) + (logl[i] - base[i]) * detail) * compress;
            float l1 = std::pow(std::max(std::exp(newLog) * exposure, 0.0f), 1 / gamma);
            // Tons clairs : l + c·l³ sur la luminance (PhotoCraft #14724) ; −100 assombrit les tons clairs sans inverser
            // l'ordre des tons (c = −1/3, valeur tenue au-delà du coude 1/√(−3c)), +100 les éclaircit (c = 0,5). Tons
            // foncés : sans effet, comme sur les documents mesurés dans Photoshop
            if (hiC != 0 && !std::isnan(l1)) {
                const double l = std::min(static_cast<double>(l1), hiKnee);
                l1 = static_cast<float>(l + hiC * l * l * l);
            }
            l1 = std::clamp(l1, 0.0f, 1.0f);
            if (curved) {
                // Courbe de tonalité : interpolée entre ses 256 niveaux
                const float t = l1 * 255;
                const int k = std::min(static_cast<int>(t), 254);
                l1 = curve[k] + (curve[k + 1] - curve[k]) * (t - k);
            }
            const float ratio = l1 / l0;
            float out[3] = {q[0] * ratio, q[1] * ratio, q[2] * ratio};
            // Saturation puis vibrance (les couleurs peu saturées bougent plus), autour de la nouvelle luminance
            const float ll = luma601(out);
            const float mx = std::max({out[0], out[1], out[2]}), mn = std::min({out[0], out[1], out[2]});
            const float satNow = mx > 0 ? (mx - mn) / mx : 0;
            const float k = std::max(1 + p.saturation / 100 + p.vibrance / 100 * (1 - satNow), 0.0f);
            for (int c = 0; c < 3; ++c) q[c] = std::clamp(ll + (out[c] - ll) * k, 0.0f, 1.0f);
        }
    });
}

Rect hdrToning(Plane& layer, const Rect& docBounds, const HdrToning& p)
{
    const Rect area = docBounds.translated(-layer.x, -layer.y);
    if (area.empty()) return {};
    if (layer.pixels.color())
        return mapRgbaArea(layer, docBounds, Mask(), [&p](std::vector<std::array<float, 4>>& px, Rect r) { hdrToningPixels(px, r.w, r.h, p); }, area);
    std::vector<uint8_t> raw(static_cast<size_t>(area.w) * area.h * 4);
    layer.pixels.readRect(area, raw.data(), static_cast<std::ptrdiff_t>(area.w) * 4);
    std::vector<std::array<float, 4>> px(static_cast<size_t>(area.w) * area.h);
    for (size_t i = 0; i < px.size(); ++i) {
        const Rgba8 s = unpremultiply({raw[i * 4], raw[i * 4 + 1], raw[i * 4 + 2], raw[i * 4 + 3]});
        px[i] = {s.r / 255.0f, s.g / 255.0f, s.b / 255.0f, s.a / 255.0f};
    }
    hdrToningPixels(px, area.w, area.h, p);
    const int ox = area.x + layer.x, oy = area.y + layer.y;
    const auto fn = [&](Rgba8 c, int x, int y) -> Rgba8 {
        const int lx = x - ox, ly = y - oy;
        if (lx < 0 || ly < 0 || lx >= area.w || ly >= area.h) return c;
        const auto& q = px[static_cast<size_t>(ly) * area.w + lx];
        return {toByte(q[0]), toByte(q[1]), toByte(q[2]), c.a};
    };
    return mapPixels(layer, docBounds, Mask(), fn);
}

// ------------------------------------------------------------------ calques de réglage

struct PreparedAdjustment : Prepared {
    using Prepared::Prepared;
};

AdjustmentRows::AdjustmentRows(const Adjustment& adj) : adj_(adj), prepared_(std::make_unique<PreparedAdjustment>(adj_, true)) {}
AdjustmentRows::~AdjustmentRows() = default;

void AdjustmentRows::apply(uint8_t* px, int count, int docX, int docY) const
{
    for (int x = 0; x < count; ++x, px += 4) {
        if (px[3] == 0) continue;
        const Rgba8 after = premultiply((*prepared_)(unpremultiply({px[0], px[1], px[2], px[3]}), docX + x, docY));
        px[0] = after.r;
        px[1] = after.g;
        px[2] = after.b;
    }
}

namespace {

// Écriture et lecture en petit-boutiste, version en tête
struct Bytes {
    std::vector<uint8_t> out;
    void u32(uint32_t v)
    {
        for (int k = 0; k < 4; ++k) out.push_back(static_cast<uint8_t>(v >> (8 * k)));
    }
    void f(float v)
    {
        uint32_t bits;
        std::memcpy(&bits, &v, 4);
        u32(bits);
    }
    void b(bool v) { out.push_back(v ? 1 : 0); }
};

struct Unbytes {
    const uint8_t *p, *end;
    bool ok = true;
    uint32_t u32()
    {
        if (end - p < 4) {
            ok = false;
            return 0;
        }
        const uint32_t v = static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 | static_cast<uint32_t>(p[3]) << 24;
        p += 4;
        return v;
    }
    float f()
    {
        const uint32_t bits = u32();
        float v;
        std::memcpy(&v, &bits, 4);
        return std::isfinite(v) ? v : (ok = false, 0.0f);
    }
    bool b()
    {
        if (p >= end) {
            ok = false;
            return false;
        }
        return *p++ != 0;
    }
};

// Les champs dans un ordre fixe : une même fonction pour écrire et lire
template <class IO, class A> void fields(IO& io, A& a)
{
    io.num(a.levels);
    io.num(a.threshold);
    io.num(a.brightness);
    io.num(a.contrast);
    io.flag(a.legacy);
    io.num(a.exposure);
    io.num(a.offset);
    io.num(a.gamma);
    io.num(a.hue);
    io.num(a.saturation);
    io.num(a.lightness);
    io.flag(a.colorize);
    for (auto& r : a.ranges) {
        io.num(r.hue);
        io.num(r.saturation);
        io.num(r.lightness);
        for (auto& v : r.bounds) io.num(v);
    }
    const auto levels = [&io](auto& c) {
        io.num(c.inBlack);
        io.num(c.inWhite);
        io.num(c.gamma);
        io.num(c.outBlack);
        io.num(c.outWhite);
    };
    levels(a.levelsMaster);
    for (auto& c : a.levelsChannels) levels(c);
    io.points(a.curveMaster);
    for (auto& c : a.curveChannels) io.points(c);
    io.num(a.vibrance);
    io.num(a.vibranceSaturation);
    for (auto& t : a.balance)
        for (auto& v : t) io.num(v);
    io.flag(a.preserveLuminosity);
    for (auto& v : a.bwWeights) io.num(v);
    io.flag(a.bwTint);
    for (auto& v : a.tintColor) io.num(v);
    for (auto& v : a.filterColor) io.num(v);
    io.num(a.density);
    for (auto& r : a.mixer)
        for (auto& v : r) io.num(v);
    io.flag(a.monochrome);
    io.stops(a.gradientStops);
    io.flag(a.reverse);
    io.flag(a.dither);
    for (auto& r : a.selective)
        for (auto& v : r) io.num(v);
    io.flag(a.relative);
    io.lut(a.lut, a.lutSize);
    io.flag(a.tetrahedral);
    for (auto& v : a.replaceColor) io.num(v);
    io.num(a.fuzziness);
    if (a.kind == Adjustment::Kind::ClarityDehaze) {
        io.num(a.clarity);
        io.num(a.dehaze);
    } else if (a.kind == Adjustment::Kind::Grain) {
        io.num(a.grainAmount);
        io.num(a.grainSize);
        io.num(a.grainRoughness);
        io.num(a.grainSeed);
    } else if (a.kind == Adjustment::Kind::Light) {
        io.num(a.highlights);
        io.num(a.shadows);
        io.num(a.whites);
        io.num(a.blacks);
    } else if (a.kind == Adjustment::Kind::CameraRaw) {
        io.num(a.grainSeed);
        io.develop(a.develop);
    }
}

template <class IO, class A>
void blackFields(IO& io, A& a)
{
    if (a.kind == Adjustment::Kind::Levels) {
        io.num(a.levelsBlack.inBlack);
        io.num(a.levelsBlack.inWhite);
        io.num(a.levelsBlack.gamma);
        io.num(a.levelsBlack.outBlack);
        io.num(a.levelsBlack.outWhite);
    } else if (a.kind == Adjustment::Kind::Curves) {
        io.points(a.curveBlack);
    } else {
        for (auto& row : a.inkMixer)
            for (auto& v : row) io.num(v);
    }
}

struct Out {
    Bytes w;
    void num(int v) { w.u32(static_cast<uint32_t>(v)); }
    void num(float v) { w.f(v); }
    void flag(bool v) { w.b(v); }
    void points(const CurvePoints& c)
    {
        w.u32(static_cast<uint32_t>(c.size()));
        for (const auto& [x, y] : c) {
            w.f(x);
            w.f(y);
        }
    }
    void stops(const std::vector<std::pair<float, std::array<float, 3>>>& s)
    {
        w.u32(static_cast<uint32_t>(s.size()));
        for (const auto& [pos, c] : s) {
            w.f(pos);
            for (float v : c) w.f(v);
        }
    }
    void lut(const std::shared_ptr<const std::vector<float>>& l, int size)
    {
        w.u32(l ? static_cast<uint32_t>(size) : 0);
        if (l)
            for (float v : *l) w.f(v);
    }
    // Le texte des filtres dynamiques, précédé de sa longueur
    void develop(const std::shared_ptr<const CameraRaw>& p)
    {
        const std::string text = p ? crEncode(*p) : std::string();
        w.u32(static_cast<uint32_t>(text.size()));
        w.out.insert(w.out.end(), text.begin(), text.end());
    }
};

struct In {
    Unbytes r;
    void num(int& v) { v = static_cast<int32_t>(r.u32()); }
    void num(float& v) { v = r.f(); }
    void flag(bool& v) { v = r.b(); }
    void points(CurvePoints& c)
    {
        const uint32_t n = r.u32();
        if (n > 4096) {
            r.ok = false;
            return;
        }
        c.clear();
        for (uint32_t i = 0; i < n && r.ok; ++i) {
            const float x = r.f(), y = r.f();
            c.emplace_back(x, y);
        }
    }
    void develop(std::shared_ptr<const CameraRaw>& p)
    {
        const uint32_t n = r.u32();
        if (!r.ok || n > static_cast<size_t>(r.end - r.p)) {
            r.ok = false;
            return;
        }
        const auto read = crDecode({reinterpret_cast<const char*>(r.p), n});
        r.p += n;
        if (!read) r.ok = false;
        else p = std::make_shared<const CameraRaw>(boundedDevelop(*read)); // hors bornes, comme les autres outils le gardent : le plus proche
    }
    void stops(std::vector<std::pair<float, std::array<float, 3>>>& s)
    {
        const uint32_t n = r.u32();
        if (n > 4096) {
            r.ok = false;
            return;
        }
        s.clear();
        for (uint32_t i = 0; i < n && r.ok; ++i) {
            const float pos = r.f();
            std::array<float, 3> c{};
            for (float& v : c) v = r.f();
            s.emplace_back(pos, c);
        }
    }
    void lut(std::shared_ptr<const std::vector<float>>& l, int& size)
    {
        const uint32_t n = r.u32();
        if (n == 0) {
            l.reset();
            size = 0;
            return;
        }
        if (n < 2 || n > 256 || static_cast<size_t>(r.end - r.p) < static_cast<size_t>(n) * n * n * 3 * 4) {
            r.ok = false;
            return;
        }
        auto data = std::make_shared<std::vector<float>>(static_cast<size_t>(n) * n * n * 3);
        for (float& v : *data) v = r.f();
        l = std::move(data);
        size = static_cast<int>(n);
    }
};

constexpr uint32_t kAdjustmentVersion = 1;
constexpr uint32_t kModernVibrance = 0x564D4F44; // VMOD

} // namespace

void setGradientMapColors(Adjustment& a, std::array<float, 3> from, std::array<float, 3> to)
{
    a.gradientStops = {{0.f, from}, {1.f, to}};
    a.gradientMidpoints = {0.5f};
    a.gradientSmoothness = 1;
    a.gradientMethod = GradientMethod::Classic;
}

void setColorize(Adjustment& a, bool on)
{
    if (a.colorize == on) return;
    const std::array<float, 3> shown = {a.hue, a.saturation, a.lightness};
    std::array<float, 3> next{};
    if (a.hueHidden) next = *a.hueHidden;
    else if (on) next = {a.hue < 0 ? a.hue + 360 : a.hue, std::max(a.saturation, 25.0f), a.lightness};
    a.hue = next[0];
    a.saturation = next[1];
    a.lightness = next[2];
    a.colorize = on;
    // Un global resté neutre vaut « aucun »
    if (on && shown == std::array<float, 3>{}) a.hueHidden.reset();
    else a.hueHidden = shown;
}

std::vector<uint8_t> encodeAdjustment(const Adjustment& adj)
{
    Out o;
    o.w.u32(kAdjustmentVersion);
    o.w.u32(static_cast<uint32_t>(adj.kind));
    fields(o, adj);
    // Ajouté après coup, à la fin : une version plus ancienne l'ignore
    o.w.u32(static_cast<uint32_t>(adj.lutName.size()));
    o.w.out.insert(o.w.out.end(), adj.lutName.begin(), adj.lutName.end());
    // Puis l'éditeur de dégradé : méthode, lissage, milieux
    o.w.u32(static_cast<uint32_t>(adj.gradientMethod));
    o.w.f(adj.gradientSmoothness);
    o.w.u32(static_cast<uint32_t>(adj.gradientMidpoints.size()));
    for (float m : adj.gradientMidpoints) o.w.f(m);
    // Puis les courbes au crayon
    o.w.u32(adj.curvePencil ? 1 : 0);
    // Puis le jeu caché de Teinte/Saturation
    o.w.u32(adj.hueHidden ? 1 : 0);
    if (adj.hueHidden)
        for (float v : *adj.hueHidden) o.w.f(v);
    if (adj.toneSpace != Adjustment::ToneSpace::Rgb) {
        o.w.u32(0x544F4E45); // TONE
        o.w.u32(static_cast<uint32_t>(adj.toneSpace));
        if (adj.toneSpace == Adjustment::ToneSpace::Cmyk) blackFields(o, adj);
    }
    // Extension facultative de Vibrance. Les anciennes versions ne lisent que les deux curseurs historiques.
    if (adj.kind == Adjustment::Kind::Vibrance && (adj.temperature != 0 || adj.tint != 0)) {
        o.w.u32(0x5742414C); // WBAL
        o.w.f(adj.temperature);
        o.w.f(adj.tint);
    }
    // La méthode actuelle est marquée : un calque écrit avant elle, sans cette marque, garde l'ancienne et son aspect
    if (adj.kind == Adjustment::Kind::Vibrance && !adj.legacy) o.w.u32(kModernVibrance);
    // Puis le fichier de la table de Correspondance de couleurs, tel qu'il a été chargé (marque « LUTF »)
    if (adj.lutSource) {
        o.w.u32(0x4C555446);
        o.w.u32(static_cast<uint32_t>(adj.lutFormat));
        o.w.u32(static_cast<uint32_t>(adj.lutSource->size()));
        o.w.out.insert(o.w.out.end(), adj.lutSource->begin(), adj.lutSource->end());
        if (adj.lutProfile && adj.lutProfile->space) {
            const auto& rgb = adj.lutProfile->space->bytes();
            o.w.u32(0x4C555453); // LUTS : espace RVB du profil abstrait
            o.w.u32(static_cast<uint32_t>(rgb.size()));
            o.w.out.insert(o.w.out.end(), rgb.begin(), rgb.end());
        } else if (adj.lutDataBgr || adj.lutTableRgb) {
            o.w.u32(0x4C55544F); // LUTO : la table sérialisée est déjà dans cet ordre
            o.w.u32((adj.lutDataBgr ? 1u : 0u) | (adj.lutTableRgb ? 2u : 0u));
        }
    }
    return std::move(o.w.out);
}

std::optional<Adjustment> decodeAdjustment(const uint8_t* data, size_t size)
{
    In in{Unbytes{data, data + size}};
    if (in.r.u32() != kAdjustmentVersion) return std::nullopt;
    const uint32_t kind = in.r.u32();
    if (kind > static_cast<uint32_t>(Adjustment::Kind::CameraRaw)) return std::nullopt;
    Adjustment a;
    a.kind = static_cast<Adjustment::Kind>(kind);
    fields(in, a);
    if (a.kind == Adjustment::Kind::Vibrance) a.legacy = true;
    if (!in.r.ok || !(std::abs(a.clarity) <= 100 && std::abs(a.dehaze) <= 100)) return std::nullopt;
    if (a.kind == Adjustment::Kind::Light) {
        if (!(std::abs(a.exposure) <= 5)) return std::nullopt;
        for (float v : {a.contrast, a.highlights, a.shadows, a.whites, a.blacks})
            if (!(std::abs(v) <= 100)) return std::nullopt;
    }
    for (float v : {a.grainAmount, a.grainSize, a.grainRoughness})
        if (!(v >= 0 && v <= 100)) return std::nullopt;
    if (in.r.end - in.r.p >= 4) {
        const uint32_t n = in.r.u32();
        if (n <= 4096 && static_cast<size_t>(in.r.end - in.r.p) >= n) {
            a.lutName.assign(reinterpret_cast<const char*>(in.r.p), n);
            in.r.p += n;
        }
    }
    if (in.r.end - in.r.p >= 12) {
        Unbytes r = in.r;
        const uint32_t method = r.u32();
        const float smoothness = r.f();
        const uint32_t n = r.u32();
        if (r.ok && method <= static_cast<uint32_t>(GradientMethod::Smooth) && n <= 1024 && static_cast<size_t>(r.end - r.p) >= size_t{n} * 4) {
            std::vector<float> mids(n);
            for (float& m : mids) m = std::clamp(r.f(), 0.05f, 0.95f);
            if (r.ok) {
                a.gradientMethod = static_cast<GradientMethod>(method);
                a.gradientSmoothness = std::clamp(smoothness, 0.0f, 1.0f);
                a.gradientMidpoints = std::move(mids);
                in.r = r;
                if (in.r.end - in.r.p >= 4) a.curvePencil = in.r.u32() == 1;
                if (in.r.end - in.r.p >= 4 && in.r.u32() == 1) {
                    if (in.r.end - in.r.p < 12) return std::nullopt;
                    const float h = in.r.f(), s = in.r.f(), l = in.r.f();
                    if (in.r.ok) a.hueHidden = std::array<float, 3>{h, s, l};
                }
                const auto tag = in.r.ok && in.r.end - in.r.p >= 4 ? in.r.u32() : 0;
                if (tag == 0x544F4E45) {
                    if (a.kind != Adjustment::Kind::Curves && a.kind != Adjustment::Kind::Levels && a.kind != Adjustment::Kind::ChannelMixer) return std::nullopt;
                    const uint32_t mode = in.r.u32();
                    if (mode != 1 && mode != 2) return std::nullopt;
                    a.toneSpace = static_cast<Adjustment::ToneSpace>(mode);
                    if (a.toneSpace == Adjustment::ToneSpace::Cmyk) blackFields(in, a);
                    if (!in.r.ok) return std::nullopt;
                } else if (tag == 0x5742414C && a.kind == Adjustment::Kind::Vibrance) {
                    a.temperature = in.r.f();
                    a.tint = in.r.f();
                    if (!in.r.ok || !(std::abs(a.temperature) <= 100 && std::abs(a.tint) <= 100)) return std::nullopt;
                    if (in.r.p != in.r.end) {
                        if (in.r.u32() != kModernVibrance || !in.r.ok) return std::nullopt;
                        a.legacy = false;
                    }
                } else if (tag == kModernVibrance && a.kind == Adjustment::Kind::Vibrance) {
                    a.legacy = false;
                } else if (tag == 0x4C555446 && in.r.end - in.r.p >= 8) {
                    const uint32_t format = in.r.u32(), n = in.r.u32();
                    if (in.r.ok && format <= static_cast<uint32_t>(LutFormat::DeviceLink) && static_cast<size_t>(in.r.end - in.r.p) >= n) {
                        a.lutFormat = static_cast<LutFormat>(format);
                        a.lutSource = std::make_shared<const std::vector<uint8_t>>(in.r.p, in.r.p + n);
                        in.r.p += n;
                        const auto extra = in.r.end - in.r.p >= 4 ? in.r.u32() : 0;
                        if (isLookupProfile(a.lutFormat)) {
                            if (!n || !a.lut || a.kind != Adjustment::Kind::ColorLookup) return std::nullopt;
                            IccProfilePtr space;
                            if (extra == 0x4C555453) {
                                const auto len = in.r.u32();
                                if (!in.r.ok || len > kLookupProfileLimit || static_cast<size_t>(in.r.end - in.r.p) < len) return std::nullopt;
                                space = IccProfile::parse(std::vector<uint8_t>(in.r.p, in.r.p + len));
                                if (!space || space->space() != IccSpace::Rgb) return std::nullopt;
                                in.r.p += len;
                            }
                            const std::string_view source(reinterpret_cast<const char*>(a.lutSource->data()), n);
                            a.lutProfile = openLookupProfile(a.lutFormat, source, space.get(), nullptr);
                            if (!a.lutProfile) return std::nullopt;
                        } else if (extra == 0x4C55544F) {
                            const auto flags = in.r.u32();
                            if (!in.r.ok || flags > 3 || !canOrderColorLookup(a)) return std::nullopt;
                            a.lutDataBgr = (flags & 1) != 0;
                            a.lutTableRgb = (flags & 2) != 0;
                        }
                    }
                }
            }
        }
    }
    return a;
}

} // namespace img

#include "gradientbake.h"

#include <algorithm>
#include <cmath>

namespace img {
namespace {

using Rgb = std::array<float, 3>;

float lin(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }

float enc(float c)
{
    c = std::clamp(c, 0.0f, 1.0f);
    return c <= 0.0031308f ? 12.92f * c : 1.055f * std::pow(c, 1 / 2.4f) - 0.055f;
}

Rgb toOklab(const Rgb& rgb)
{
    const float r = lin(rgb[0]), g = lin(rgb[1]), b = lin(rgb[2]);
    const float l = std::cbrt(0.41222146f * r + 0.53633255f * g + 0.051445995f * b);
    const float m = std::cbrt(0.2119035f * r + 0.6806995f * g + 0.10739696f * b);
    const float s = std::cbrt(0.08830246f * r + 0.28171885f * g + 0.6299787f * b);
    return {0.21045426f * l + 0.7936178f * m - 0.004072047f * s, 1.9779985f * l - 2.4285922f * m + 0.4505937f * s,
            0.025904037f * l + 0.78277177f * m - 0.80867577f * s};
}

Rgb fromOklab(const Rgb& p)
{
    const float l = std::pow(p[0] + 0.39633778f * p[1] + 0.21580376f * p[2], 3.0f);
    const float m = std::pow(p[0] - 0.105561346f * p[1] - 0.06385417f * p[2], 3.0f);
    const float s = std::pow(p[0] - 0.08948418f * p[1] - 1.2914855f * p[2], 3.0f);
    return {enc(4.0767417f * l - 3.3077116f * m + 0.23096994f * s), enc(-1.268438f * l + 2.6097574f * m - 0.34131938f * s),
            enc(-0.0041960863f * l - 0.7034186f * m + 1.7076147f * s)};
}

Rgb intoSpace(GradientMethod m, const Rgb& c)
{
    switch (m) {
    case GradientMethod::Classic:
    case GradientMethod::Stripes: return c;
    case GradientMethod::Linear: return {lin(c[0]), lin(c[1]), lin(c[2])};
    default: return toOklab(c);
    }
}

Rgb outOfSpace(GradientMethod m, const Rgb& p)
{
    switch (m) {
    case GradientMethod::Classic:
    case GradientMethod::Stripes: return {std::clamp(p[0], 0.0f, 1.0f), std::clamp(p[1], 0.0f, 1.0f), std::clamp(p[2], 0.0f, 1.0f)};
    case GradientMethod::Linear: return {enc(p[0]), enc(p[1]), enc(p[2])};
    default: return fromOklab(p);
    }
}

// Avancée de Lisse dans un segment, à u = 0, 1/16, …, 1 (Photoshop 27.11, mesurée par PhotoCraft)
constexpr float kSmoothEase[17] = {0.0f,   0.0438f, 0.099f,  0.1644f, 0.2303f, 0.2988f, 0.3667f, 0.433f, 0.4974f,
                                   0.5642f, 0.6302f, 0.6985f, 0.7656f, 0.8333f, 0.8945f, 0.9517f, 1.0f};

float smoothEase(float u)
{
    const float x = std::clamp(u, 0.0f, 1.0f) * 16;
    const int i = std::min(static_cast<int>(std::floor(x)), 15);
    return kSmoothEase[i] + (kSmoothEase[i + 1] - kSmoothEase[i]) * (x - static_cast<float>(i));
}

// La couleur à t pour des arrêts triés, dans l'espace de la méthode
Rgb eval(const std::vector<std::pair<float, Rgb>>& stops, const std::vector<float>& mids, float smooth, float t, GradientMethod m)
{
    const size_t n = stops.size();
    if (n == 0) return {};
    if (t <= stops.front().first || n < 2) return stops.front().second;
    if (t >= stops.back().first) return stops.back().second;
    size_t i = 0;
    for (size_t k = 0; k + 1 < n; ++k)
        if (t >= stops[k].first && t <= stops[k + 1].first) {
            i = k;
            break;
        }
    const float t0 = stops[i].first, t1 = stops[i + 1].first;
    const float h = std::max(t1 - t0, 1e-6f);
    float u = (t - t0) / h;
    // Milieu : là où le segment atteint 50 %
    const float mid = std::clamp(i < mids.size() ? mids[i] : 0.5f, 0.05f, 0.95f);
    u = u <= mid ? 0.5f * u / mid : 0.5f + 0.5f * (u - mid) / (1 - mid);
    const Rgb& p0 = stops[i].second;
    const Rgb& p1 = stops[i + 1].second;
    if (m == GradientMethod::Smooth) {
        const float e = smoothEase(u);
        return {p0[0] + (p1[0] - p0[0]) * e, p0[1] + (p1[1] - p0[1]) * e, p0[2] + (p1[2] - p0[2]) * e};
    }
    // Tangentes de Catmull-Rom par unité de t ; aux bouts, la moitié de la pente de la corde
    const auto tangent = [&](size_t k) {
        size_t a = k - 1, b = k + 1;
        if (k == 0) a = 0, b = 1;
        else if (k == n - 1) a = n - 2, b = n - 1;
        const float d = std::max(stops[b].first - stops[a].first, 1e-6f);
        const float half = k == 0 || k == n - 1 ? 0.5f : 1.0f;
        Rgb r;
        for (size_t c = 0; c < 3; ++c) r[c] = (stops[b].second[c] - stops[a].second[c]) / d * half;
        return r;
    };
    const Rgb m0 = tangent(i), m1 = tangent(i + 1);
    const float u2 = u * u, u3 = u2 * u;
    const float h00 = 2 * u3 - 3 * u2 + 1, h10 = u3 - 2 * u2 + u, h01 = -2 * u3 + 3 * u2, h11 = u3 - u2;
    Rgb out;
    for (size_t c = 0; c < 3; ++c) {
        const float linear = p0[c] + (p1[c] - p0[c]) * u;
        const float spline = h00 * p0[c] + h10 * h * m0[c] + h01 * p1[c] + h11 * h * m1[c];
        const float value = linear + (spline - linear) * smooth;
        // Pas de couleur hors de celles du segment
        out[c] = std::clamp(value, std::min(p0[c], p1[c]), std::max(p0[c], p1[c]));
    }
    return out;
}

bool plain(const std::vector<float>& mids)
{
    return std::all_of(mids.begin(), mids.end(), [](float m) { return std::abs(m - 0.5f) < 1e-3f; });
}

constexpr int kSamples = 96;


} // namespace

std::vector<std::pair<float, std::array<float, 3>>> bakeGradientColors(std::vector<std::pair<float, std::array<float, 3>>> stops,
                                                                      const std::vector<float>& midpoints, float smoothness,
                                                                      GradientMethod method)
{
    if (method == GradientMethod::Stripes) return stripeStops(std::move(stops));
    smoothness = std::isfinite(smoothness) ? std::clamp(smoothness, 0.0f, 1.0f) : 0.0f;
    if (stops.size() < 2 || (smoothness <= 0 && method == GradientMethod::Classic && plain(midpoints))) return stops;
    std::stable_sort(stops.begin(), stops.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<std::pair<float, Rgb>> pts;
    pts.reserve(stops.size());
    for (const auto& [t, c] : stops) pts.emplace_back(t, intoSpace(method, c));
    std::vector<std::pair<float, Rgb>> out;
    out.reserve(kSamples + 1);
    for (int k = 0; k <= kSamples; ++k) {
        const float t = static_cast<float>(k) / kSamples;
        out.emplace_back(t, outOfSpace(method, eval(pts, midpoints, smoothness, t, method)));
    }
    return out;
}

std::vector<std::pair<float, float>> bakeGradientOpacity(std::vector<std::pair<float, float>> stops, const std::vector<float>& midpoints,
                                                        float smoothness, GradientMethod method)
{
    if (method == GradientMethod::Stripes) return stripeStops(std::move(stops));
    // Lisse garde ici la courbe de Classique (PhotoCraft ne l'a mesurée que dans l'outil Dégradé)
    if (method == GradientMethod::Smooth) method = GradientMethod::Classic;
    smoothness = std::isfinite(smoothness) ? std::clamp(smoothness, 0.0f, 1.0f) : 0.0f;
    if (stops.size() < 2 || (smoothness <= 0 && method == GradientMethod::Classic && plain(midpoints))) return stops;
    // Perceptive et Linéaire : l'opacité entre dans l'espace de la méthode comme un gris sRVB, et sort en y^0,65
    // (exposant ajusté par PhotoCraft sur Photoshop)
    constexpr float kResponse = 0.65f;
    const auto into = [method](float o) {
        o = std::isfinite(o) ? std::clamp(o, 0.0f, 1.0f) : 1.0f;
        if (method == GradientMethod::Linear) return lin(o);
        if (method == GradientMethod::Perceptual) return std::cbrt(lin(o));
        return o;
    };
    const auto out = [method](float v) {
        if (!std::isfinite(v)) v = 1;
        float y;
        if (method == GradientMethod::Linear) y = v;
        else if (method == GradientMethod::Perceptual) y = std::pow(std::max(v, 0.0f), 3.0f);
        else return std::clamp(v, 0.0f, 1.0f);
        return std::pow(std::clamp(y, 0.0f, 1.0f), kResponse);
    };
    std::stable_sort(stops.begin(), stops.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<std::pair<float, Rgb>> pts;
    for (const auto& [t, o] : stops) pts.emplace_back(t, Rgb{into(o), into(o), into(o)});
    std::vector<std::pair<float, float>> baked;
    for (int k = 0; k <= kSamples; ++k) {
        const float t = static_cast<float>(k) / kSamples;
        baked.emplace_back(t, out(eval(pts, midpoints, smoothness, t, GradientMethod::Classic)[0]));
    }
    return baked;
}

} // namespace img

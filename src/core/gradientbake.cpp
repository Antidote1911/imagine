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

Rgb linearToOklab(const Rgb& rgb)
{
    const auto [r, g, b] = rgb;
    const float l = std::cbrt(0.41222146f * r + 0.53633255f * g + 0.051445995f * b);
    const float m = std::cbrt(0.2119035f * r + 0.6806995f * g + 0.10739696f * b);
    const float s = std::cbrt(0.08830246f * r + 0.28171885f * g + 0.6299787f * b);
    return {0.21045426f * l + 0.7936178f * m - 0.004072047f * s, 1.9779985f * l - 2.4285922f * m + 0.4505937f * s,
            0.025904037f * l + 0.78277177f * m - 0.80867577f * s};
}

Rgb toOklab(const Rgb& rgb) { return linearToOklab({lin(rgb[0]), lin(rgb[1]), lin(rgb[2])}); }

// sRVB linéaire, hors de 0 à 1 quand le sRVB ne montre pas la couleur
Rgb oklabToLinear(const Rgb& p)
{
    const float l = std::pow(p[0] + 0.39633778f * p[1] + 0.21580376f * p[2], 3.0f);
    const float m = std::pow(p[0] - 0.105561346f * p[1] - 0.06385417f * p[2], 3.0f);
    const float s = std::pow(p[0] - 0.08948418f * p[1] - 1.2914855f * p[2], 3.0f);
    return {4.0767417f * l - 3.3077116f * m + 0.23096994f * s, -1.268438f * l + 2.6097574f * m - 0.34131938f * s,
            -0.0041960863f * l - 0.7034186f * m + 1.7076147f * s};
}

Rgb fromOklab(const Rgb& p)
{
    const Rgb v = oklabToLinear(p);
    return {enc(v[0]), enc(v[1]), enc(v[2])};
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

// La même sur un masque 16 ou 32 bits, première moitié à u = 0, 1/40, … 1/2 ; la seconde en est le miroir (#19361)
constexpr float kDeepMaskEase[21] = {0.0000f, 0.0165f, 0.0356f, 0.0565f, 0.0791f, 0.1027f, 0.1271f, 0.1527f, 0.1785f, 0.2051f, 0.2319f,
                                     0.2589f, 0.2863f, 0.3136f, 0.3411f, 0.3682f, 0.3953f, 0.4223f, 0.4486f, 0.4748f, 0.5000f};

float deepMaskEase(float u)
{
    u = std::clamp(u, 0.0f, 1.0f);
    const float x = std::min(u, 1 - u) * 40;
    const int i = std::min(static_cast<int>(x), 19);
    const float e = kDeepMaskEase[i] + (kDeepMaskEase[i + 1] - kDeepMaskEase[i]) * (x - static_cast<float>(i));
    return u <= 0.5f ? e : 1 - e;
}

// Position dans le segment i une fois son milieu déplacé : 50 % tombe sur le milieu
float warped(const std::vector<float>& mids, size_t i, float u)
{
    const float mid = std::clamp(i < mids.size() ? mids[i] : 0.5f, 0.05f, 0.95f);
    return u <= mid ? 0.5f * u / mid : 0.5f + 0.5f * (u - mid) / (1 - mid);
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
    const float u = warped(mids, i, (t - t0) / h);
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

std::vector<std::pair<float, float>> bakeSmoothToolOpacity(std::vector<std::pair<float, float>> stops, const std::vector<float>& midpoints, bool mask)
{
    // Chaque opacité entre comme une clarté : (o^2,2)^(1/3) sur des pixels, o^(1/1,75) sur un masque
    constexpr float kGamma = 2.2f, kMaskPower = 1.75f;
    for (auto& s : stops) s.second = std::isfinite(s.second) ? std::clamp(s.second, 0.0f, 1.0f) : 1.0f;
    if (std::adjacent_find(stops.begin(), stops.end(), [](const auto& a, const auto& b) { return a.second != b.second; }) == stops.end()) return stops;
    std::stable_sort(stops.begin(), stops.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<std::pair<float, Rgb>> pts;
    for (const auto& [t, o] : stops) {
        const float l = mask ? std::pow(o, 1 / kMaskPower) : std::cbrt(std::pow(o, kGamma));
        pts.emplace_back(t, Rgb{l, l, l});
    }
    std::vector<std::pair<float, float>> baked;
    for (int k = 0; k <= kSamples; ++k) {
        const float t = static_cast<float>(k) / kSamples;
        const float l = std::clamp(eval(pts, midpoints, 0, t, GradientMethod::Smooth)[0], 0.0f, 1.0f);
        baked.emplace_back(t, mask ? std::pow(l, kMaskPower) : std::pow(l * l * l, 1 / kGamma));
    }
    return baked;
}

std::vector<std::pair<float, float>> bakeFillOpacity(std::vector<std::pair<float, float>> stops, const std::vector<float>& midpoints,
                                                    float smoothness, GradientMethod method)
{
    // Un fichier garde les milieux en pour cent entiers
    if (method != GradientMethod::Smooth || std::ranges::any_of(midpoints, [](float m) { return std::round(m * 100) != 50; }))
        return bakeGradientOpacity(std::move(stops), midpoints, smoothness, method);
    for (auto& [t, o] : stops) {
        t = std::isfinite(t) ? std::clamp(t, 0.0f, 1.0f) : 0.0f;
        o = std::isfinite(o) ? std::clamp(o, 0.0f, 1.0f) : 0.0f;
    }
    std::ranges::stable_sort(stops, {}, &std::pair<float, float>::first);
    const auto samples = bakeSmoothToolOpacity(stops, {}, false);
    if (std::ranges::all_of(stops, [&](const auto& s) { return s.second == stops.front().second; })) return samples;
    constexpr float kStep = 1.0f / 4095.0f; // plus près d'un arrêt, l'échantillon lui laisse la place
    std::vector<std::pair<float, float>> out;
    out.reserve(samples.size() + stops.size());
    size_t next = 0;
    for (const auto& sample : samples) {
        bool gone = false;
        while (next < stops.size() && stops[next].first - sample.first < kStep) {
            size_t last = next; // les arrêts confondus : le premier et le dernier
            while (last + 1 < stops.size() && stops[last + 1].first == stops[next].first) ++last;
            gone |= sample.first - stops[next].first < kStep;
            out.push_back(stops[next]);
            if (stops[last].second != stops[next].second) out.push_back(stops[last]);
            next = last + 1;
        }
        if (!gone) out.push_back(sample);
    }
    return out;
}

std::vector<std::pair<float, float>> bakeDeepMaskLuminance(std::vector<std::pair<float, std::array<float, 3>>> stops, const std::vector<float>& midpoints,
                                                          float smoothness, GradientMethod method)
{
    // Échantillons du dégradé entier, partagés selon la longueur des segments ; un segment court garde aussi sa courbe
    constexpr float kSteps = 96, kMinSteps = 8;
    const auto luminance = [](const Rgb& c) { return std::clamp(0.2225f * c[0] + 0.7169f * c[1] + 0.0606f * c[2], 0.0f, 1.0f); };
    smoothness = std::isfinite(smoothness) ? std::clamp(smoothness, 0.0f, 1.0f) : 0.0f;
    for (auto& [t, c] : stops) {
        t = std::isfinite(t) ? std::clamp(t, 0.0f, 1.0f) : 0.0f;
        for (float& v : c) v = std::isfinite(v) ? std::clamp(v, -4.0f, 4.0f) : 0.0f;
    }
    std::stable_sort(stops.begin(), stops.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    const bool oklab = method == GradientMethod::Smooth || method == GradientMethod::Perceptual;
    std::vector<std::pair<float, Rgb>> points = stops;
    if (oklab)
        for (auto& p : points) p.second = linearToOklab(p.second);
    int curved = 0; // des arrêts confondus n'ont pas de courbe
    for (size_t i = 1; i < points.size(); ++i) curved += points[i].first > points[i - 1].first;
    const float least = std::clamp(std::floor(kSteps / static_cast<float>(std::max(curved, 1))), 2.0f, kMinSteps);
    std::vector<std::pair<float, float>> out;
    for (size_t i = 0; i + 1 < points.size(); ++i) {
        const auto& [t0, p0] = points[i];
        const auto& [t1, p1] = points[i + 1];
        out.emplace_back(t0, luminance(stops[i].second)); // l'arrêt lui-même : deux arrêts confondus restent une marche
        const int steps = t1 > t0 ? static_cast<int>(std::max(std::ceil((t1 - t0) * kSteps), least)) : 0;
        float at = t0;
        for (int k = 1; k < steps; ++k) {
            const float u = static_cast<float>(k) / static_cast<float>(steps), t = t0 + (t1 - t0) * u;
            if (t <= at || t >= t1) continue; // une position arrondie sur un arrêt est cet arrêt
            at = t;
            Rgb p;
            if (method == GradientMethod::Smooth) {
                const float e = deepMaskEase(warped(midpoints, i, u));
                for (size_t c = 0; c < 3; ++c) p[c] = p0[c] + (p1[c] - p0[c]) * e;
            } else
                p = eval(points, midpoints, smoothness, t, method);
            out.emplace_back(t, luminance(oklab ? oklabToLinear(p) : p));
        }
    }
    if (!stops.empty()) out.emplace_back(stops.back().first, luminance(stops.back().second));
    return out;
}

} // namespace img

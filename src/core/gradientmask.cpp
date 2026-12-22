#include "gradientmask.h"

#include "colormanage.h"

#include <algorithm>
#include <cmath>

namespace img {

namespace {

// Y d'un noir vers blanc Lisse et Perceptive sur le masque d'un document en niveaux de gris 32 bits, à t = 0, 1/20… 1
// (mesures de PhotoCraft, #18672)
constexpr float kGray32SmoothY[21] = {0.0000f, 0.0000f, 0.0005f, 0.0021f, 0.0057f, 0.0125f, 0.0235f, 0.0397f, 0.0618f, 0.0903f, 0.1250f,
                                      0.1676f, 0.2211f, 0.2860f, 0.3635f, 0.4532f, 0.5543f, 0.6650f, 0.7810f, 0.8968f, 1.0000f};
constexpr float kGray32PerceptualY[21] = {0.0000f, 0.0000f, 0.0002f, 0.0012f, 0.0035f, 0.0083f, 0.0172f, 0.0315f, 0.0531f, 0.0838f, 0.1250f,
                                          0.1779f, 0.2431f, 0.3200f, 0.4085f, 0.5061f, 0.6098f, 0.7163f, 0.8199f, 0.9163f, 1.0000f};

// Fondu de l'opacité d'un dégradé Lisse (de 0 à 1 vers l'extrémité transparente) sur ce masque (#18672)
constexpr float kGray32SmoothFade[21] = {0.000000f, 0.103300f, 0.219300f, 0.335400f, 0.446100f, 0.547300f, 0.637000f,
                                         0.714500f, 0.779400f, 0.832900f, 0.875500f, 0.909691f, 0.938223f, 0.960297f,
                                         0.976527f, 0.987532f, 0.994308f, 0.997944f, 0.999505f, 0.999955f, 1.000000f};

float tableAt(const float* table, float t)
{
    const float x = std::clamp(t, 0.0f, 1.0f) * 20;
    const int i = std::min(static_cast<int>(x), 19);
    const float f = x - static_cast<float>(i);
    return table[i] * (1 - f) + table[i + 1] * f;
}

// Y (D50) du sRVB linéarisé
float stopY(const std::array<float, 3>& rgb)
{
    return 0.2225f * srgbToLinear(rgb[0]) + 0.7169f * srgbToLinear(rgb[1]) + 0.0606f * srgbToLinear(rgb[2]);
}

std::array<float, 3> colorOf(const GradientPreset::ColorStop& c, const std::array<float, 3>& foreground, const std::array<float, 3>& background)
{
    return c.source == GradientPreset::Source::Foreground ? foreground : c.source == GradientPreset::Source::Background ? background : c.rgb;
}

// Lisse ou Perceptive sur un masque 32 bits en gris : le Y de chaque arrêt, avancé dans chaque segment selon la table ;
// l'opacité va d'un arrêt au suivant selon fade (nullptr : en ligne droite)
GradientStops gray32Eased(const GradientPreset& g, const std::array<float, 3>& foreground, const std::array<float, 3>& background, const float* table,
                          const float* fade)
{
    std::vector<std::pair<float, float>> ys;
    for (const auto& c : g.colors) ys.emplace_back(std::clamp(c.location, 0.0f, 1.0f), stopY(colorOf(c, foreground, background)));
    std::stable_sort(ys.begin(), ys.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    const auto yAt = [&](float u) {
        if (ys.empty()) return 0.0f;
        if (ys.size() < 2 || u <= ys.front().first) return ys.front().second;
        if (u >= ys.back().first) return ys.back().second; // la dernière couleur tient, même après des arrêts confondus
        for (size_t i = 1; i < ys.size(); ++i) {
            const auto [t0, a] = ys[i - 1];
            const auto [t1, b] = ys[i];
            if (t0 < t1 && u <= t1) {
                const float e = std::cbrt(std::max(tableAt(table, (u - t0) / (t1 - t0)), 0.0f));
                const float ca = std::cbrt(std::max(a, 0.0f)), cb = std::cbrt(std::max(b, 0.0f));
                return std::pow(ca + (cb - ca) * e, 3.0f);
            }
        }
        return ys.back().second;
    };
    std::vector<std::pair<float, float>> opacity;
    for (const auto& [t, a] : g.opacity) opacity.emplace_back(std::clamp(t, 0.0f, 1.0f), std::clamp(a, 0.0f, 1.0f));
    std::stable_sort(opacity.begin(), opacity.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    const auto opacityAt = [&](float u) {
        if (opacity.empty()) return 1.0f;
        if (u <= opacity.front().first) return opacity.front().second;
        for (size_t i = 1; i < opacity.size(); ++i) {
            const auto [t0, a] = opacity[i - 1];
            const auto [t1, b] = opacity[i];
            if (t0 < t1 && u <= t1) {
                const float local = (u - t0) / (t1 - t0);
                return a + (b - a) * (fade ? tableAt(fade, local) : local);
            }
        }
        return opacity.back().second;
    };
    constexpr int kSteps = 600;
    GradientStops out;
    for (int i = 0; i <= kSteps; ++i) {
        const float t = static_cast<float>(i) / kSteps, y = std::clamp(yAt(t), 0.0f, 1.0f);
        out.push_back({t, {y, y, y, opacityAt(t)}});
    }
    return out;
}

} // namespace

std::optional<GradientStops> maskToolGradient(const GradientPreset& preset, std::array<float, 3> foreground, std::array<float, 3> background,
                                              GradientMethod method, bool classic, bool normal, const DocumentColor& document)
{
    const PixelFormat& f = document.format;
    if (method == GradientMethod::Stripes) return std::nullopt;
    if (f.sample == SampleType::F32) {
        // Mesuré pour le Dégradé classique en mode Normal seulement ; le mode Dégradé garde la règle commune
        if (f.mode != ColorMode::Grayscale || !classic || !normal) return std::nullopt;
        if (method == GradientMethod::Smooth && preset.smoothness >= 1) return gray32Eased(preset, foreground, background, kGray32SmoothY, kGray32SmoothFade);
        if (method == GradientMethod::Perceptual && preset.smoothness >= 1) return gray32Eased(preset, foreground, background, kGray32PerceptualY, nullptr);
        if (method == GradientMethod::Linear) return resolveGradient(preset, foreground, background, GradientMethod::Classic);
        return std::nullopt;
    }
    if (f.sample != SampleType::U8 && f.sample != SampleType::U16) return std::nullopt;
    const IccProfilePtr gray = workingProfile(ColorMode::Grayscale);
    IccProfilePtr rgb;
    if (f.mode == ColorMode::Rgb) rgb = documentProfile(document);
    else if (f.mode == ColorMode::Grayscale && sameColors(documentProfile(document), gray)) rgb = workingProfile(ColorMode::Rgb); // #18673
    else return std::nullopt;
    classic = classic || f.mode == ColorMode::Grayscale;
    const bool ramp = colorSettings().gray == "dot-gain-20-compat" && f.sample == SampleType::U8 &&
                      (method == GradientMethod::Smooth || method == GradientMethod::Perceptual || method == GradientMethod::Linear);
    if (!ramp && !classic) return std::nullopt;
    const auto toGray = ColorTransform::make(rgb, gray, RenderingIntent::RelativeColorimetric, true);
    const auto fromGray = ramp && !classic ? ColorTransform::make(gray, rgb, RenderingIntent::RelativeColorimetric, true) : nullptr;
    if (!toGray || (ramp && !classic && !fromGray)) return std::nullopt;
    // Une couleur en son gris de travail ; une conversion qui échoue garde la luminance
    const auto grey = [&](const std::array<float, 3>& c) {
        float out[4] = {};
        toGray->exact(c.data(), out);
        const float g = std::isfinite(out[0]) ? std::clamp(out[0], 0.0f, 1.0f) : std::clamp(rgbToGray(c), 0.0f, 1.0f);
        return std::array<float, 3>{g, g, g};
    };
    // Un arrêt tel que la cuisson le prend
    const auto pre = [&](const std::array<float, 3>& c) -> std::array<float, 3> {
        if (fromGray) { // mode Dégradé : la luminance de l'arrêt en ton de gris, en RVB pour la rampe de la méthode
            const float luma = std::clamp(rgbToGray(c), 0.0f, 1.0f);
            float out[4] = {};
            fromGray->exact(&luma, out);
            if (std::isfinite(out[0]) && std::isfinite(out[1]) && std::isfinite(out[2]))
                return {std::clamp(out[0], 0.0f, 1.0f), std::clamp(out[1], 0.0f, 1.0f), std::clamp(out[2], 0.0f, 1.0f)};
            return {luma, luma, luma};
        }
        return ramp ? c : grey(c); // rampe : cuite en couleur, convertie après ; sinon le gris de l'arrêt, interpolé tel quel
    };
    GradientPreset g = preset;
    for (auto& c : g.colors) c = {c.location, GradientPreset::Source::Rgb, pre(colorOf(c, foreground, background))};
    GradientStops stops = resolveGradient(g, foreground, background, method);
    if (ramp)
        for (auto& [t, c] : stops) {
            const auto v = grey({c[0], c[1], c[2]});
            c = {v[0], v[1], v[2], c[3]};
        }
    return stops;
}

} // namespace img

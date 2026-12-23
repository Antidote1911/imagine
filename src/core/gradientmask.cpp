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

// Niveau du masque pour une clarté Y^(1/3) = 0, 1/40, … 1 avec le Gris Dot Gain 20 %, mesuré sur des rampes noir vers blanc
constexpr float kDotGainLevel[41] = {
    0.0000f, 0.0003f, 0.0020f, 0.0068f, 0.0161f, 0.0276f, 0.0377f, 0.0492f, 0.0621f, 0.0760f, 0.0912f, 0.1076f, 0.1250f, 0.1435f,
    0.1631f, 0.1838f, 0.2054f, 0.2281f, 0.2518f, 0.2764f, 0.3021f, 0.3286f, 0.3561f, 0.3845f, 0.4139f, 0.4441f, 0.4752f, 0.5072f,
    0.5401f, 0.5738f, 0.6084f, 0.6439f, 0.6802f, 0.7173f, 0.7552f, 0.7940f, 0.8336f, 0.8740f, 0.9152f, 0.9572f, 1.0000f};

// La luminance et le niveau de l'espace de travail Gris qu'un masque en garde
class Levels {
public:
    Levels() : table_(colorSettings().gray == "dot-gain-20-compat")
    {
        if (!table_) toGray_ = ColorTransform::make(IccProfile::builtin("linear-srgb"), workingProfile(ColorMode::Grayscale), RenderingIntent::RelativeColorimetric, true);
    }
    bool dotGain() const { return table_; }
    bool ok() const { return table_ || toGray_; }
    float level(float y) const
    {
        y = std::clamp(y, 0.0f, 1.0f);
        if (table_) {
            const float x = std::cbrt(y) * 40;
            const int i = std::min(static_cast<int>(x), 39);
            return kDotGainLevel[i] + (kDotGainLevel[i + 1] - kDotGainLevel[i]) * (x - static_cast<float>(i));
        }
        const float in[3] = {y, y, y};
        float out[4] = {};
        toGray_->exact(in, out);
        return std::isfinite(out[0]) ? std::clamp(out[0], 0.0f, 1.0f) : y;
    }
    // La luminance qui donne ce niveau : level ne fait que monter
    float luminance(float wanted) const
    {
        if (wanted <= 0) return 0;
        if (wanted >= 1) return 1;
        float low = 0, high = 1;
        for (int i = 0; i < 24; ++i) {
            const float mid = (low + high) / 2;
            (level(mid) < wanted ? low : high) = mid;
        }
        return (low + high) / 2;
    }

private:
    bool table_;
    std::shared_ptr<const ColorTransform> toGray_;
};

bool isGrey(const std::array<float, 3>& c) { return std::fabs(c[0] - c[1]) <= 1e-5f && std::fabs(c[1] - c[2]) <= 1e-5f; }
float lightness(const std::array<float, 3>& c) { return (std::max({c[0], c[1], c[2]}) + std::min({c[0], c[1], c[2]})) / 2; }
std::array<float, 3> unit(std::array<float, 3> c)
{
    for (float& v : c) v = std::isfinite(v) ? std::clamp(v, 0.0f, 1.0f) : 0.0f;
    return c;
}

// La peinture cherche parmi les arrêts pour chaque pixel : au plus max, ceux qui s'écartent le plus de la ligne droite entre
// leurs voisins gardés. Une marche (deux arrêts confondus) s'en écarte assez pour rester
GradientStops thinned(GradientStops stops, size_t max)
{
    if (stops.size() <= max) return stops;
    struct Span { size_t lo, hi, at; float off; };
    std::vector<Span> spans;
    const auto add = [&](size_t lo, size_t hi) {
        const auto &a = stops[lo], &b = stops[hi];
        Span worst{lo, hi, 0, -1};
        for (size_t m = lo + 1; m < hi; ++m) {
            const float k = b.first > a.first ? (stops[m].first - a.first) / (b.first - a.first) : 0.0f;
            float d = 0;
            for (const size_t c : {size_t{0}, size_t{3}}) d = std::max(d, std::fabs(stops[m].second[c] - (a.second[c] + (b.second[c] - a.second[c]) * k)));
            if (d >= worst.off) worst.at = m, worst.off = d;
        }
        if (worst.at) spans.push_back(worst);
    };
    std::vector<char> keep(stops.size());
    keep.front() = keep.back() = 1;
    add(0, stops.size() - 1);
    for (size_t kept = 2; kept < max && !spans.empty(); ++kept) {
        const auto it = std::max_element(spans.begin(), spans.end(), [](const Span& a, const Span& b) { return a.off < b.off; });
        const Span s = *it;
        if (s.off <= 0) break; // le reste est sur ses lignes
        *it = spans.back();
        spans.pop_back();
        keep[s.at] = 1;
        add(s.lo, s.at);
        add(s.at, s.hi);
    }
    GradientStops out;
    for (size_t i = 0; i < stops.size(); ++i)
        if (keep[i]) out.push_back(stops[i]);
    return out;
}

// Une rampe de luminances (positions triées) et l'opacité du dégradé, en arrêts du masque
GradientStops withOpacity(std::vector<std::pair<float, float>> ramp, const GradientPreset& g, GradientMethod method, bool deep, const Levels& levels)
{
    std::vector<std::pair<float, float>> fade;
    for (const auto& [t, o] : g.opacity)
        if (std::isfinite(t)) fade.emplace_back(std::clamp(t, 0.0f, 1.0f), std::isfinite(o) ? std::clamp(o, 0.0f, 1.0f) : 1.0f);
    std::stable_sort(fade.begin(), fade.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    const bool varies = std::adjacent_find(fade.begin(), fade.end(), [](const auto& a, const auto& b) { return a.second != b.second; }) != fade.end();
    const auto byPlace = [](const auto& a, const auto& b) { return a.first < b.first; };
    if (varies && (method == GradientMethod::Smooth || !g.opacityMidpoints.empty())) {
        // La courbe passe par ses arrêts : l'un d'eux, entre deux échantillons, serait perdu
        auto curve = method == GradientMethod::Smooth && g.smoothness >= 1 ? bakeSmoothToolOpacity(fade, g.opacityMidpoints, deep)
                                                                          : bakeGradientOpacity(fade, g.opacityMidpoints, 0, GradientMethod::Classic);
        std::erase_if(curve, [&](const auto& c) { return std::any_of(fade.begin(), fade.end(), [&](const auto& s) { return s.first == c.first; }); });
        curve.insert(curve.end(), fade.begin(), fade.end());
        std::stable_sort(curve.begin(), curve.end(), byPlace);
        fade = std::move(curve);
    }
    const auto lower = [](const auto& v, float t) { return static_cast<size_t>(std::partition_point(v.begin(), v.end(), [t](const auto& s) { return s.first < t; }) - v.begin()); };
    const auto upper = [](const auto& v, float t) { return static_cast<size_t>(std::partition_point(v.begin(), v.end(), [t](const auto& s) { return s.first <= t; }) - v.begin()); };
    // L'opacité a ses propres positions, aussi hors des arrêts de couleur ; une marche demande deux entrées à sa position
    if (varies) {
        std::vector<std::pair<float, float>> between;
        for (size_t i = 0; i < fade.size(); ++i) {
            const float t = fade[i].first;
            if (i && fade[i - 1].first == t) continue;
            const size_t first = lower(ramp, t), end = upper(ramp, t), wanted = std::min<size_t>(upper(fade, t) - lower(fade, t), 2);
            float y;
            if (end > first) y = ramp[end - 1].second;
            else if (!first) y = ramp.front().second;
            else if (first == ramp.size()) y = ramp.back().second;
            else {
                const auto &a = ramp[first - 1], &b = ramp[first];
                y = a.second + (b.second - a.second) * (t - a.first) / (b.first - a.first);
            }
            for (size_t k = end - first; k < wanted; ++k) between.emplace_back(t, y);
        }
        ramp.insert(ramp.end(), between.begin(), between.end());
        std::stable_sort(ramp.begin(), ramp.end(), byPlace);
    }
    // La première entrée d'une position prend l'opacité d'avant, les autres celle d'après
    const auto opacityAt = [&](float t, bool after) {
        if (fade.empty()) return 1.0f;
        const size_t end = after ? upper(fade, t) : lower(fade, t);
        if (after) return fade[end ? end - 1 : 0].second;
        if (!end) return fade.front().second;
        if (end == fade.size()) return fade.back().second;
        const auto &a = fade[end - 1], &b = fade[end];
        return a.second + (b.second - a.second) * (t - a.first) / (b.first - a.first);
    };
    GradientStops out;
    for (size_t i = 0; i < ramp.size(); ++i) {
        const float l = levels.level(ramp[i].second);
        out.push_back({ramp[i].first, {l, l, l, opacityAt(ramp[i].first, i && ramp[i - 1].first == ramp[i].first)}});
    }
    return thinned(std::move(out), 256);
}

// Masque 16 ou 32 bits d'un document RVB (#18671, #19361)
std::optional<GradientStops> rgbDeepMask(GradientPreset g, const std::array<float, 3>& foreground, const std::array<float, 3>& background, GradientMethod method,
                                         bool classic, const DocumentColor& document)
{
    const bool exact = document.format.sample == SampleType::F32;
    const Levels levels;
    if (method != GradientMethod::Smooth && method != GradientMethod::Perceptual && method != GradientMethod::Linear) {
        // 32 bits, Classique et Bandes : le niveau de chaque arrêt, interpolé tel quel
        for (auto& c : g.colors) {
            const std::array<float, 3> rgb = unit(colorOf(c, foreground, background));
            const float v = !classic && !isGrey(rgb) ? lightness(rgb)
                            : levels.dotGain()       ? levels.level(0.2225f * rgb[0] + 0.7169f * rgb[1] + 0.0606f * rgb[2])
                                                     : std::clamp(rgbToGray(rgb), 0.0f, 1.0f);
            c = {c.location, GradientPreset::Source::Rgb, {v, v, v}};
        }
        return resolveGradient(g, foreground, background, method, GradientFade::ToolMask);
    }
    if (!levels.ok() || g.colors.empty()) return std::nullopt;
    const auto toLight = exact || !classic ? nullptr : ColorTransform::make(documentProfile(document), IccProfile::builtin("linear-srgb"), RenderingIntent::RelativeColorimetric, true);
    // Un arrêt en lumière linéaire ; en mode Dégradé, la lumière grise qui donne son niveau fixe
    const auto light = [&](const std::array<float, 3>& rgb) -> std::array<float, 3> {
        if (exact && (classic || isGrey(rgb))) return rgb;
        if (!classic) {
            const float y = levels.luminance(exact ? lightness(rgb) : rgbToGray(rgb));
            return {y, y, y};
        }
        float out[4] = {};
        if (toLight) toLight->exact(rgb.data(), out);
        if (toLight && std::isfinite(out[0]) && std::isfinite(out[1]) && std::isfinite(out[2])) return {out[0], out[1], out[2]};
        return {srgbToLinear(rgb[0]), srgbToLinear(rgb[1]), srgbToLinear(rgb[2])};
    };
    std::vector<std::pair<float, std::array<float, 3>>> stops;
    for (const auto& c : g.colors) stops.emplace_back(c.location, light(unit(colorOf(c, foreground, background))));
    return withOpacity(bakeDeepMaskLuminance(std::move(stops), g.colorMidpoints, g.smoothness, method), g, method, !exact, levels);
}

} // namespace

std::optional<GradientStops> maskToolGradient(const GradientPreset& preset, std::array<float, 3> foreground, std::array<float, 3> background,
                                              GradientMethod method, bool classic, bool normal, const DocumentColor& document)
{
    const PixelFormat& f = document.format;
    if (f.mode == ColorMode::Rgb && f.sample == SampleType::F32) return normal ? rgbDeepMask(preset, foreground, background, method, classic, document) : std::nullopt;
    if (method == GradientMethod::Stripes) return std::nullopt;
    if (f.mode == ColorMode::Rgb && f.sample == SampleType::U16 && method != GradientMethod::Classic)
        return rgbDeepMask(preset, foreground, background, method, classic, document);
    if (f.sample == SampleType::F32) {
        // Mesuré pour le Dégradé classique en mode Normal seulement ; le mode Dégradé garde la règle commune
        if (f.mode != ColorMode::Grayscale || !classic || !normal) return std::nullopt;
        if (method == GradientMethod::Smooth && preset.smoothness >= 1) return gray32Eased(preset, foreground, background, kGray32SmoothY, kGray32SmoothFade);
        if (method == GradientMethod::Perceptual && preset.smoothness >= 1) return gray32Eased(preset, foreground, background, kGray32PerceptualY, nullptr);
        if (method == GradientMethod::Linear) return resolveGradient(preset, foreground, background, GradientMethod::Classic);
        return std::nullopt;
    }
    if (f.sample != SampleType::U8 && f.sample != SampleType::U16) return std::nullopt;
    // La règle commune, avec le fondu propre aux masques quand l'opacité de Lisse change
    const auto common = [&]() -> std::optional<GradientStops> {
        if (method != GradientMethod::Smooth || std::all_of(preset.opacity.begin(), preset.opacity.end(), [](const auto& o) { return o.second >= 1; })) return std::nullopt;
        return resolveGradient(preset, foreground, background, method, GradientFade::ToolMask);
    };
    const IccProfilePtr gray = workingProfile(ColorMode::Grayscale);
    IccProfilePtr rgb;
    if (f.mode == ColorMode::Rgb) rgb = documentProfile(document);
    else if (f.mode == ColorMode::Grayscale && sameColors(documentProfile(document), gray)) rgb = workingProfile(ColorMode::Rgb); // #18673
    else return common();
    classic = classic || f.mode == ColorMode::Grayscale;
    const bool ramp = colorSettings().gray == "dot-gain-20-compat" && f.sample == SampleType::U8 &&
                      (method == GradientMethod::Smooth || method == GradientMethod::Perceptual || method == GradientMethod::Linear);
    if (!ramp && !classic) return common();
    const auto toGray = ColorTransform::make(rgb, gray, RenderingIntent::RelativeColorimetric, true);
    const auto fromGray = ramp && !classic ? ColorTransform::make(gray, rgb, RenderingIntent::RelativeColorimetric, true) : nullptr;
    if (!toGray || (ramp && !classic && !fromGray)) return common();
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
    GradientStops stops = resolveGradient(g, foreground, background, method, GradientFade::ToolMask);
    if (ramp)
        for (auto& [t, c] : stops) {
            const auto v = grey({c[0], c[1], c[2]});
            c = {v[0], v[1], v[2], c[3]};
        }
    return stops;
}

} // namespace img

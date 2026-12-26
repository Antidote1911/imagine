#include "gradientpresets.h"

#include "color.h"
#include "colormanage.h"
#include "translate.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

namespace img {

namespace {

std::array<float, 3> hex(const char* s)
{
    if (*s == '#') ++s;
    unsigned v = 0;
    std::sscanf(s, "%6x", &v);
    return {static_cast<float>((v >> 16) & 0xff) / 255.0f, static_cast<float>((v >> 8) & 0xff) / 255.0f, static_cast<float>(v & 0xff) / 255.0f};
}

// HSL vers sRGB de 0 à 1 ; h en degrés
std::array<float, 3> hsl(float h, float s, float l)
{
    h = std::fmod(std::fmod(h, 360.0f) + 360.0f, 360.0f) / 360.0f;
    s = std::clamp(s, 0.0f, 1.0f);
    l = std::clamp(l, 0.0f, 1.0f);
    if (s < 1e-6f) return {l, l, l};
    const float q = l < 0.5f ? l * (1 + s) : l + s - l * s;
    const float p = 2 * l - q;
    const auto t = [p, q](float t) {
        if (t < 0) t += 1;
        else if (t > 1) t -= 1;
        if (t < 1.0f / 6) return p + (q - p) * 6 * t;
        if (t < 0.5f) return q;
        if (t < 2.0f / 3) return p + (q - p) * (2.0f / 3 - t) * 6;
        return p;
    };
    return {t(h + 1.0f / 3), t(h), t(h - 1.0f / 3)};
}

GradientPreset fromRgbs(std::string name, const std::vector<std::array<float, 3>>& colors)
{
    GradientPreset g;
    g.name = std::move(name);
    const size_t n = std::max<size_t>(colors.size(), 2) - 1;
    for (size_t i = 0; i < colors.size(); ++i)
        g.colors.push_back({static_cast<float>(i) / static_cast<float>(n), GradientPreset::Source::Rgb, colors[i]});
    return g;
}

GradientPreset fromHex(std::string name, std::initializer_list<const char*> colors)
{
    std::vector<std::array<float, 3>> rgbs;
    for (const char* c : colors) rgbs.push_back(hex(c));
    return fromRgbs(std::move(name), rgbs);
}

std::string numbered(const std::string& prefix, size_t i)
{
    const std::string n = std::to_string(i + 1);
    return prefix + "_" + (n.size() < 2 ? "0" + n : n);
}

using Seed = std::vector<std::vector<const char*>>;

GradientPreset seeded(const std::string& name, const std::vector<const char*>& colors)
{
    std::vector<std::array<float, 3>> rgbs;
    for (const char* c : colors) rgbs.push_back(hex(c));
    return fromRgbs(name, rgbs);
}

// Une famille de count dégradés : les premiers écrits à la main, les autres répartis dans la plage de teintes
std::vector<GradientPreset> family(const std::string& prefix, size_t count, float hue0, float hue1, const Seed& seed)
{
    std::vector<GradientPreset> out;
    for (size_t i = 0; i < seed.size(); ++i) out.push_back(seeded(numbered(prefix, i), seed[i]));
    for (size_t i = out.size(); i < count; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(std::max<size_t>(count - 1, 1));
        const float h = hue0 + (hue1 - hue0) * t;
        const float sat = 0.42f + 0.48f * (static_cast<float>((i * 5) % 7) / 6.0f);
        std::vector<std::array<float, 3>> stops;
        switch (i % 5) {
        case 0: stops = {hsl(h, sat, 0.22f + 0.2f * t), hsl(h + 8, sat * 0.85f, 0.72f - 0.15f * t)}; break;
        case 1: stops = {hsl(h - 6, sat, 0.18f), hsl(h, sat * 0.9f, 0.48f), hsl(h + 10, sat * 0.7f, 0.82f)}; break;
        case 2: stops = {hsl(h, sat * 0.95f, 0.55f), hsl(h + 12, sat * 0.55f, 0.92f)}; break;
        case 3: stops = {hsl(h - 10, sat, 0.15f), hsl(h, sat, 0.38f), hsl(h + 6, sat * 0.8f, 0.62f), hsl(h + 14, sat * 0.5f, 0.88f)}; break;
        default:
            stops = {hsl(h, sat, 0.12f), hsl(h + 4, sat * 0.95f, 0.32f), hsl(h + 8, sat * 0.85f, 0.52f), hsl(h + 12, sat * 0.7f, 0.72f),
                     hsl(h + 16, sat * 0.55f, 0.90f)};
        }
        out.push_back(fromRgbs(numbered(prefix, i), stops));
    }
    return out;
}

std::vector<GradientPreset> grayFamily(size_t count, const Seed& seed)
{
    std::vector<GradientPreset> out;
    for (size_t i = 0; i < seed.size(); ++i) out.push_back(seeded(numbered(img::translate("core", "Gris"), i), seed[i]));
    for (size_t i = out.size(); i < count; ++i) {
        const float a = std::clamp(0.05f + 0.35f * (static_cast<float>(i % 6) / 5.0f), 0.0f, 1.0f);
        const float b = std::clamp(0.55f + 0.4f * (static_cast<float>((i * 3) % 5) / 4.0f), 0.0f, 1.0f);
        const std::array<float, 3> A{a, a, a}, B{b, b, b}, M{(a + b) / 2, (a + b) / 2, (a + b) / 2};
        std::vector<std::array<float, 3>> stops;
        switch (i % 3) {
        case 0: stops = {A, B}; break;
        case 1: stops = {A, M, B}; break;
        default: stops = {B, A, B};
        }
        out.push_back(fromRgbs(numbered(img::translate("core", "Gris"), i), stops));
    }
    return out;
}

std::vector<GradientPreset> cloudFamily(size_t count)
{
    std::vector<GradientPreset> out;
    for (size_t i = 0; i < count; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(std::max<size_t>(count - 1, 1));
        std::vector<std::array<float, 3>> stops;
        switch (i % 4) {
        case 0: stops = {hsl(205, 0.25f + 0.2f * t, 0.55f), hsl(210, 0.15f, 0.95f)}; break;
        case 1: stops = {hsl(200, 0.35f, 0.40f + 0.1f * t), hsl(215, 0.2f, 0.78f), hsl(220, 0.1f, 0.96f)}; break;
        case 2: stops = {hsl(195, 0.2f, 0.70f), hsl(205, 0.35f, 0.55f), hsl(215, 0.15f, 0.92f)}; break;
        default: stops = {hsl(210, 0.4f, 0.30f + 0.15f * t), hsl(200, 0.25f, 0.65f), hsl(190, 0.1f, 0.88f), hsl(220, 0.05f, 0.98f)};
        }
        out.push_back(fromRgbs(numbered(img::translate("core", "Nuage"), i), stops));
    }
    return out;
}

std::vector<GradientPreset> iridescentFamily(size_t count)
{
    std::vector<GradientPreset> out;
    for (size_t i = 0; i < count; ++i) {
        const float shift = static_cast<float>(i) * 17.0f;
        const float sat = 0.55f + 0.35f * (static_cast<float>(i % 4) / 3.0f);
        const float light = 0.35f + 0.25f * (static_cast<float>((i * 2) % 5) / 4.0f);
        std::vector<std::array<float, 3>> stops;
        switch (i % 5) {
        case 0: stops = {hsl(shift, sat, light), hsl(shift + 60, sat, light + 0.2f), hsl(shift + 140, sat * 0.9f, light)}; break;
        case 1: stops = {hsl(shift + 20, sat, 0.25f), hsl(shift + 80, sat, 0.5f), hsl(shift + 160, sat, 0.55f), hsl(shift + 240, sat * 0.8f, 0.4f)}; break;
        case 2: stops = {hsl(shift + 40, sat * 0.7f, 0.7f), hsl(shift + 120, sat, 0.45f), hsl(shift + 200, sat * 0.8f, 0.65f)}; break;
        case 3:
            stops = {hsl(shift, sat, 0.2f), hsl(shift + 50, sat, 0.4f), hsl(shift + 100, sat, 0.55f), hsl(shift + 160, sat, 0.45f),
                     hsl(shift + 220, sat * 0.7f, 0.3f)};
            break;
        default: stops = {hsl(shift + 30, sat, 0.55f), hsl(shift + 180, sat * 0.85f, 0.4f)};
        }
        out.push_back(fromRgbs(numbered(img::translate("core", "Irisé"), i), stops));
    }
    return out;
}

std::vector<GradientPreset> pastelsFamily(size_t count)
{
    std::vector<GradientPreset> out;
    for (size_t i = 0; i < count; ++i) {
        const float h = 20.0f + static_cast<float>(i) * 35.0f;
        std::vector<std::array<float, 3>> stops;
        switch (i % 3) {
        case 0: stops = {hsl(h, 0.35f, 0.82f), hsl(h + 25, 0.3f, 0.92f)}; break;
        case 1: stops = {hsl(h, 0.4f, 0.75f), hsl(h + 40, 0.35f, 0.85f), hsl(h + 70, 0.25f, 0.93f)}; break;
        default: stops = {hsl(h + 10, 0.28f, 0.88f), hsl(h + 55, 0.32f, 0.78f), hsl(h + 100, 0.22f, 0.94f)};
        }
        out.push_back(fromRgbs(numbered(img::translate("core", "Pastel"), i), stops));
    }
    return out;
}

} // namespace

std::vector<GradientGroup> builtinGradients()
{
    using S = GradientPreset::Source;
    GradientPreset fgBg{img::translate("core", "Premier plan vers arrière-plan"), {{0, S::Foreground, {}}, {1, S::Background, {}}}, {}};
    GradientPreset fgTransparent{img::translate("core", "Premier plan vers transparent"), {{0, S::Foreground, {}}, {1, S::Foreground, {}}}, {{0.0f, 1.0f}, {1.0f, 0.0f}}};
    return {
        {img::translate("core", "Basiques"), {fgBg, fgTransparent, fromHex(img::translate("core", "Noir, Blanc"), {"#000000", "#ffffff"})}},
        {img::translate("core", "Bleus"), family(img::translate("core", "Bleu"), 32, 195, 250,
                         {{"#0b3d91", "#4fa3e0"}, {"#1c2a5a", "#3f6fd8", "#a8d4ff"}, {"#00b4d8", "#03045e"}, {"#5ec8f2", "#e6f6ff"},
                          {"#253b80", "#20b2aa"}, {"#89c2ff", "#1d4ed8", "#0a1a40"}})},
        {img::translate("core", "Violets"), family(img::translate("core", "Violet"), 23, 265, 310,
                           {{"#3c096c", "#c77dff"}, {"#5a189a", "#e0aaff"}, {"#240046", "#7b2cbf", "#f3d9ff"}, {"#9d4edd", "#4361ee"},
                            {"#6a0572", "#ab83a1"}, {"#2d0b59", "#ff6fd8"}})},
        {img::translate("core", "Roses"), family(img::translate("core", "Rose"), 17, 320, 350,
                         {{"#ff4d8d", "#ffd1e1"}, {"#c9184a", "#ff8fab"}, {"#ff70a6", "#ffd670"}, {"#8e2c5a", "#f7a1c4", "#fff0f5"},
                          {"#ff5fa2", "#a855f7"}, {"#ffc2d6", "#ff2e63"}})},
        {img::translate("core", "Rouges"), family(img::translate("core", "Rouge"), 7, 0, 18,
                          {{"#7f0000", "#ff3b30"}, {"#d00000", "#ffba08"}, {"#370617", "#9d0208", "#f48c06"}, {"#e5383b", "#f5f3f4"},
                           {"#a4161a", "#0b090a"}, {"#ff595e", "#ffca3a"}})},
        {img::translate("core", "Oranges"), family(img::translate("core", "Orange"), 13, 20, 42,
                           {{"#ff6d00", "#ffd60a"}, {"#e85d04", "#ffba08"}, {"#9c3d0b", "#ff9e40", "#fff1d6"}, {"#ff7b00", "#ff0054"},
                            {"#fb8500", "#023047"}, {"#ffb703", "#fb5607"}})},
        {img::translate("core", "Verts"), family(img::translate("core", "Vert"), 31, 95, 160,
                         {{"#004b23", "#70e000"}, {"#2d6a4f", "#b7e4c7"}, {"#1b4332", "#40916c", "#d8f3dc"}, {"#38b000", "#ccff33"},
                          {"#0b6e4f", "#08a0a8"}, {"#606c38", "#dda15e"}})},
        {img::translate("core", "Gris"), grayFamily(14, {{"#212529", "#f8f9fa"}, {"#495057", "#dee2e6"}, {"#000000", "#6c757d", "#ffffff"}, {"#343a40", "#adb5bd", "#343a40"},
                                 {"#8d99ae", "#2b2d42"}, {"#e9ecef", "#ced4da", "#868e96"}})},
        {img::translate("core", "Nuages"), cloudFamily(8)},
        {img::translate("core", "Irisés"), iridescentFamily(22)},
        {img::translate("core", "Pastels"), pastelsFamily(9)},
        {img::translate("core", "Neutres"), {fromHex(numbered(img::translate("core", "Blanc cassé"), 0), {"#f7f4ef", "#e8e2d6"}), fromHex(numbered(img::translate("core", "Blanc cassé"), 1), {"#f2efe8", "#d9d2c5", "#faf8f4"}),
                     fromHex(numbered(img::translate("core", "Sable"), 0), {"#c4a882", "#e8d5b7"}), fromHex(numbered(img::translate("core", "Sable"), 1), {"#a89070", "#d4c4a8", "#f0e6d2"})}},
    };
}

GradientStops resolveGradient(const GradientPreset& g, std::array<float, 3> foreground, std::array<float, 3> background, GradientMethod method,
                              GradientFade fade)
{
    // Bandes : les arrêts tels quels (sans milieux), puis en marches ; couleur et opacité ensemble
    if (method == GradientMethod::Stripes) {
        GradientPreset plain = g;
        plain.smoothness = 0;
        plain.colorMidpoints.clear();
        plain.opacityMidpoints.clear();
        return stripeStops(resolveGradient(plain, foreground, background, GradientMethod::Classic));
    }
    const auto colorOf = [&](const GradientPreset::ColorStop& c) {
        return c.source == GradientPreset::Source::Foreground ? foreground : c.source == GradientPreset::Source::Background ? background : c.rgb;
    };
    // Couleurs et opacités cuites chacune selon la méthode, le lissage et leurs milieux (telles quelles en
    // Classique sans lissage ni milieux)
    std::vector<std::pair<float, std::array<float, 3>>> colors;
    for (const auto& c : g.colors) colors.emplace_back(std::clamp(c.location, 0.0f, 1.0f), colorOf(c));
    std::vector<std::pair<float, float>> opacity;
    for (const auto& o : g.opacity) opacity.emplace_back(std::clamp(o.first, 0.0f, 1.0f), o.second);
    colors = bakeGradientColors(std::move(colors), g.colorMidpoints, g.smoothness, method);
    if (opacity.empty()) {
    } else if (fade == GradientFade::Layer)
        opacity = bakeGradientOpacity(std::move(opacity), g.opacityMidpoints, g.smoothness, method);
    else if (method == GradientMethod::Smooth && g.smoothness >= 1)
        opacity = bakeSmoothToolOpacity(std::move(opacity), g.opacityMidpoints, fade == GradientFade::ToolMask);
    else
        opacity = bakeGradientOpacity(std::move(opacity), g.opacityMidpoints, 0, GradientMethod::Classic);
    // Positions : celles des arrêts de couleur et d'opacité ; à chacune, la couleur et l'opacité interpolées
    std::set<float> at;
    for (const auto& c : colors) at.insert(c.first);
    for (const auto& o : opacity) at.insert(o.first);
    const auto colorAt = [&](float t) {
        if (colors.empty()) return std::array<float, 3>{0, 0, 0};
        if (t <= colors.front().first) return colors.front().second;
        for (size_t i = 1; i < colors.size(); ++i) {
            const auto &a = colors[i - 1], &b = colors[i];
            if (t <= b.first) {
                const float u = b.first > a.first ? (t - a.first) / (b.first - a.first) : 1.0f;
                return std::array<float, 3>{a.second[0] + (b.second[0] - a.second[0]) * u, a.second[1] + (b.second[1] - a.second[1]) * u,
                                            a.second[2] + (b.second[2] - a.second[2]) * u};
            }
        }
        return colors.back().second;
    };
    const auto opacityAt = [&](float t) {
        if (opacity.empty()) return 1.0f;
        if (t <= opacity.front().first) return opacity.front().second;
        for (size_t i = 1; i < opacity.size(); ++i) {
            const auto &a = opacity[i - 1], &b = opacity[i];
            if (t <= b.first) {
                const float u = b.first > a.first ? (t - a.first) / (b.first - a.first) : 1.0f;
                return a.second + (b.second - a.second) * u;
            }
        }
        return opacity.back().second;
    };
    GradientStops out;
    for (float t : at) {
        const auto c = colorAt(t);
        out.push_back({t, {c[0], c[1], c[2], opacityAt(t)}});
    }
    return out;
}

GradientStops grayToolGradient(const GradientPreset& g, std::array<float, 3> foreground, std::array<float, 3> background, GradientMethod method,
                               const ColorTransform* tones)
{
    GradientPreset grey = g;
    for (auto& c : grey.colors) {
        const std::array<float, 3> rgb = c.source == GradientPreset::Source::Foreground ? foreground : c.source == GradientPreset::Source::Background ? background : c.rgb;
        const float v = tones ? grayTone(*tones, rgb)[0] : rgbToGray(rgb);
        c = {c.location, GradientPreset::Source::Rgb, {v, v, v}};
    }
    if (method != GradientMethod::Smooth && method != GradientMethod::Perceptual) {
        grey.smoothness = 1;
        return resolveGradient(grey, foreground, background, method);
    }
    // Encre de Gris (%) de Photoshop à t = 0 ; 0,1 ; … 1 d'un noir vers blanc, Lisse et Perceptive à Lissage 100 % ; chaque
    // segment avance en clarté (racine cubique de la lumière linéaire) selon cette courbe, linéaire entre les dixièmes
    static constexpr float kSmoothInk[11] = {100.0f, 96.9f, 90.6f, 82.0f, 71.8f, 61.2f, 49.8f, 36.9f, 23.5f, 10.6f, 0.0f};
    static constexpr float kPerceptualInk[11] = {100.0f, 97.7f, 92.6f, 84.3f, 73.7f, 61.2f, 47.5f, 33.3f, 20.0f, 8.6f, 0.0f};
    const float* ink = method == GradientMethod::Perceptual ? kPerceptualInk : kSmoothInk;
    const auto light = [](float v) { return std::cbrt(srgbToLinear(std::clamp(v, 0.0f, 1.0f))); };
    float knots[11];
    for (int i = 0; i < 11; ++i) knots[i] = light(1 - ink[i] / 100);
    const auto ease = [&](float u) {
        const float at = std::min(std::clamp(u, 0.0f, 1.0f) * 10, 9.999f);
        const int i = static_cast<int>(at);
        return knots[i] + (knots[i + 1] - knots[i]) * (at - static_cast<float>(i));
    };
    grey.smoothness = 0;
    grey.colorMidpoints.clear();
    grey.opacityMidpoints.clear();
    const GradientStops stops = resolveGradient(grey, foreground, background, GradientMethod::Classic);
    constexpr int kSteps = 40;
    GradientStops out;
    for (size_t i = 0; i + 1 < stops.size(); ++i) {
        const auto& [t0, a] = stops[i];
        const auto& [t1, b] = stops[i + 1];
        const float l0 = light(a[0]), l1 = light(b[0]);
        const int steps = t1 > t0 ? kSteps : 1;
        for (int k = 0; k < steps; ++k) {
            const float u = static_cast<float>(k) / steps;
            const float l = l0 + (l1 - l0) * ease(u);
            const float v = std::clamp(linearToSrgb(l * l * l), 0.0f, 1.0f);
            out.push_back({t0 + (t1 - t0) * u, {v, v, v, a[3]}});
        }
    }
    if (!stops.empty()) out.push_back(stops.back());
    return out;
}

GradientStops tonedToolGradient(const GradientPreset& g, std::array<float, 3> foreground, std::array<float, 3> background, GradientMethod method,
                                const ColorTransform& tones, bool grayChannel)
{
    GradientPreset p = g;
    bool colored = false;
    for (auto& c : p.colors) {
        c.rgb = c.source == GradientPreset::Source::Foreground ? foreground : c.source == GradientPreset::Source::Background ? background : c.rgb;
        c.source = GradientPreset::Source::Rgb;
        colored = colored || c.rgb[0] != c.rgb[1] || c.rgb[1] != c.rgb[2];
    }
    const bool blendsColors = colored && method != GradientMethod::Classic && method != GradientMethod::Stripes;
    if (grayChannel && !blendsColors && method != GradientMethod::Stripes) return grayToolGradient(p, foreground, background, method, &tones);
    if (!blendsColors)
        for (auto& c : p.colors) c.rgb = grayTone(tones, c.rgb);
    GradientStops stops = resolveGradient(p, foreground, background, method, GradientFade::Tool);
    if (blendsColors)
        for (auto& [t, c] : stops) {
            const std::array<float, 3> v = grayTone(tones, {c[0], c[1], c[2]});
            c = {v[0], v[1], v[2], c[3]};
        }
    return stops;
}

std::array<float, 4> sampleGradient(const GradientStops& stops, float t)
{
    if (stops.empty()) return {0, 0, 0, 0};
    if (t <= stops.front().first) return stops.front().second;
    for (size_t i = 1; i < stops.size(); ++i) {
        const auto &a = stops[i - 1], &b = stops[i];
        if (t <= b.first) {
            const float u = b.first > a.first ? (t - a.first) / (b.first - a.first) : 1.0f;
            std::array<float, 4> c;
            for (int k = 0; k < 4; ++k) c[k] = a.second[k] + (b.second[k] - a.second[k]) * u;
            return c;
        }
    }
    return stops.back().second;
}

} // namespace img

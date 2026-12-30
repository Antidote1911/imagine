#include "colormanage.h"

#include "cameraraw.h"

#include "colormode.h"
#include "document.h"
#include "exif.h"
#include "parallel.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>

namespace img {

namespace {
using Vec3 = std::array<float, 3>;
float unit(float v) { return v > 0.f ? (v < 1.f ? v : 1.f) : 0.f; }
uint8_t to8(float v) { return static_cast<uint8_t>(unit(v) * 255.f + 0.5f); }

struct Preset {
    const char *name, *rgb, *cmyk, *gray;
    float spot;
    ColorPolicy policies[3]; // RVB, CMJN, gris
    bool ask[3];             // profil différent, collage, profil manquant
    RenderingIntent intent;
};
const std::vector<Preset>& presetTable()
{
    using enum ColorPolicy;
    constexpr auto REL = RenderingIntent::RelativeColorimetric, PER = RenderingIntent::Perceptual;
    constexpr ColorPolicy P = Preserve, C = Convert;
    constexpr const char *S = "srgb", *W = "adobe-rgb-compat", *F = "coated-fogra39", *K = "coated-cmyk", *D = "dot-gain-20-compat", *G = "gray-gamma-2.2";
    static const std::vector<Preset> t{
        {"Europe General Purpose 3", S, F, D, 15, {P, P, P}, {false, false, false}, REL},
        {"Europe Prepress 3", W, F, D, 15, {P, P, P}, {true, true, true}, REL},
        {"Europe Web/Internet 2", S, F, G, 15, {C, P, P}, {true, true, false}, REL},
        {"Monitor Color", nullptr, K, G, 20, {Off, Off, Off}, {true, false, false}, REL}, // RVB : le profil de l'écran
        {"Japan Color for Newspaper", W, K, D, 25, {P, P, P}, {true, true, true}, PER},
        {"Japan General Purpose 2", S, K, D, 15, {P, P, P}, {false, false, false}, PER},
        {"Japan Magazine Advertisement Color", W, K, D, 15, {P, P, P}, {true, true, true}, PER},
        {"Japan Prepress 2", W, K, D, 15, {P, P, P}, {true, true, true}, PER},
        {"Japan Web/Internet", S, K, G, 15, {C, P, P}, {true, true, false}, PER},
        {"North America General Purpose 2", S, K, D, 20, {P, P, P}, {false, false, false}, REL},
        {"North America Newspaper", W, K, D, 25, {P, P, P}, {true, true, true}, PER},
        {"North America Prepress 2", W, K, D, 20, {P, P, P}, {true, true, true}, REL},
        {"North America Web/Internet", S, K, G, 20, {C, P, P}, {true, true, false}, REL},
    };
    return t;
}

IccProfilePtr defaultProfile(IccSpace s)
{
    return IccProfile::builtin(s == IccSpace::Gray ? "dot-gain-20-compat" : s == IccSpace::Cmyk ? "coated-cmyk" : s == IccSpace::Lab ? "lab-d50" : "srgb");
}

// Le profil est-il celui que Attribuer un profil donne à un document 32 bits dans l'espace de travail ?
bool linearHdr(const DocumentColor& c, const IccProfilePtr& embedded, const IccProfilePtr& working)
{
    return c.format.sample == SampleType::F32 &&
           (sameColors(embedded, IccProfile::builtin("linear-srgb")) || sameColors(embedded, linearGray()) || sameColors(embedded, linearVariant(working)));
}

Vec3 eval(const ColorTransform& t, const Vec3& v) // un profil de gris prend la première valeur
{
    float out[4] = {};
    t.exact(v.data(), out);
    if (t.outputs() == 1) return {out[0], out[0], out[0]};
    return {out[0], out[1], out[2]};
}

// Profil des valeurs de l'image affichable du document
IccProfilePtr proxyProfile(const DocumentColor& c)
{
    const IccSpace s = spaceOf(c.format.mode);
    const bool linear = linearLight(c.format);
    if (c.format.mode == ColorMode::Multichannel || (c.duotone && !c.duotone->inks.empty()) || (s != IccSpace::Rgb && s != IccSpace::Gray)) return IccProfile::builtin("srgb");
    if (s == IccSpace::Gray) return linear ? IccProfile::builtin("sgray") : documentProfile(c);
    const IccProfilePtr p = documentProfile(c);
    if (!linear) return p;
    if (sameColors(p, IccProfile::builtin("linear-srgb"))) return IccProfile::builtin("srgb");
    const IccProfilePtr encoded = withCurve(p, false, p->description() + " (sRGB-encoded)");
    return encoded ? encoded : p;
}

using ColorFn = std::function<Vec3(const Vec3&)>;

// Couleur affichable (0 à 1, droite) vers l'écran : l'épreuve ou la simple conversion ; vide si un profil manque
// mac : document 8 bits sur un écran sRVB, où les primaires de l'écran Macintosh sont mesurées (PhotoCraft #32405)
ColorFn screenColor(const IccProfilePtr& src, const ViewColor& view, const IccProfilePtr& mon, bool mac)
{
    constexpr auto REL = RenderingIntent::RelativeColorimetric;
    if (!view.proof) {
        const auto t = ColorTransform::make(src, mon, REL, true);
        return t ? ColorFn([t](const Vec3& v) { return eval(*t, v); }) : ColorFn();
    }
    const ProofSetup& p = view.setup;
    const IccProfilePtr srgb = IccProfile::builtin("srgb");
    switch (p.kind) {
    case ProofKind::LegacyMacRgb: {
        const auto t = ColorTransform::make(srgb, mon, REL, true);
        return t ? ColorFn([t, mac](const Vec3& v) { return eval(*t, mac ? appleRgb(v) : legacyMac(v)); }) : ColorFn();
    }
    case ProofKind::Protanopia:
    case ProofKind::Deuteranopia: {
        const auto in = ColorTransform::make(src, srgb, REL, true), out = ColorTransform::make(srgb, mon, REL, true);
        if (!in || !out) return {};
        return [in, out, protan = p.kind == ProofKind::Protanopia](const Vec3& v) { return eval(*out, dichromat(eval(*in, v), protan)); };
    }
    case ProofKind::WorkingCmyk:
    case ProofKind::InternetSrgb:
    case ProofKind::MonitorRgb:
    case ProofKind::Custom: {
        IccProfilePtr device = p.kind == ProofKind::Custom ? resolveProfile(p.profile) : p.kind == ProofKind::WorkingCmyk ? workingProfile(ColorMode::Cmyk) : srgb;
        if (!device) device = workingProfile(ColorMode::Cmyk);
        const auto in = ColorTransform::make(src, device, p.intent, p.blackPoint);
        const auto out = ColorTransform::make(device, mon, p.paper ? RenderingIntent::AbsoluteColorimetric : REL, !p.paper);
        if (!in || !out) return {};
        return [in, out](const Vec3& v) {
            float ink[4] = {}, shown[4] = {};
            in->exact(v.data(), ink);
            for (float& i : ink) i = unit(i);
            out->exact(ink, shown);
            return Vec3{shown[0], shown[1], shown[2]};
        };
    }
    default: { // plaques
        const IccProfilePtr device = workingProfile(ColorMode::Cmyk);
        const int plate = static_cast<int>(p.kind) - static_cast<int>(ProofKind::CyanPlate); // 4 : cyan, magenta et jaune
        const auto in = ColorTransform::make(src, device, p.intent, p.blackPoint), out = ColorTransform::make(plate == 4 ? device : srgb, mon, REL, true);
        if (!in || !out) return {};
        return [in, out, plate](const Vec3& v) {
            float ink[4] = {}, shown[4] = {};
            in->exact(v.data(), ink);
            // Une encre seule : son gris, du blanc du papier au noir (PhotoCraft #32402)
            const float gray = plate == 4 ? 0.f : 1 - unit(ink[plate]);
            const float printed[4] = {plate == 4 ? unit(ink[0]) : gray, plate == 4 ? unit(ink[1]) : gray, plate == 4 ? unit(ink[2]) : gray, 0.f};
            out->exact(printed, shown);
            return Vec3{shown[0], shown[1], shown[2]};
        };
    }
    }
}

// Applique f(r, v, b) aux pixels, une fois par couleur qui se suit
template <class F> void mapPixels(uint8_t* rgba, int w, int h, std::ptrdiff_t stride, const F& f)
{
    for (int y = 0; y < h; ++y) {
        uint8_t* p = rgba + y * stride;
        uint32_t seen = 0;
        std::array<uint8_t, 4> shown{};
        for (int x = 0; x < w; ++x, p += 4) {
            uint32_t key;
            std::memcpy(&key, p, 4);
            if (!p[3]) continue;
            if (key != seen) {
                const unsigned a = p[3];
                const auto straight = [a](uint8_t v) { return static_cast<uint8_t>(std::min(255u, (v * 255u + a / 2) / a)); };
                const std::array<uint8_t, 3> c = f(straight(p[0]), straight(p[1]), straight(p[2]));
                for (size_t i = 0; i < 3; ++i) shown[i] = static_cast<uint8_t>((c[i] * a + 127) / 255);
                shown[3] = p[3];
                seen = key;
            }
            std::memcpy(p, shown.data(), 4);
        }
    }
}

struct Cube { // 33³ couleurs de l'écran et part de la couleur d'avertissement
    static constexpr int n = 33;
    std::vector<std::array<float, 4>> v;
    Cube(const ColorFn& color, const std::function<float(const Vec3&)>& delta) : v(static_cast<size_t>(n) * n * n)
    {
        parallelFor(static_cast<size_t>(n) * n, [&](size_t row) {
            for (int k = 0; k < n; ++k) {
                const Vec3 c{static_cast<float>(k) / (n - 1), static_cast<float>(row % n) / (n - 1), static_cast<float>(row / n) / (n - 1)};
                const Vec3 o = color(c);
                v[row * n + static_cast<size_t>(k)] = {unit(o[0]), unit(o[1]), unit(o[2]), delta && delta(c) > kGamutThreshold ? 1.f : 0.f};
            }
        });
    }
    std::array<float, 4> at(uint8_t r, uint8_t g, uint8_t b) const
    {
        const uint8_t in[3] = {r, g, b};
        size_t base = 0, step[3];
        float f[3];
        for (size_t i = 0, stride = 1; i < 3; ++i, stride *= n) {
            const int p = in[i] * (n - 1), k = std::min(p / 255, n - 2);
            f[i] = static_cast<float>(p - k * 255) / 255.f;
            base += static_cast<size_t>(k) * stride;
            step[i] = stride;
        }
        std::array<float, 4> o{};
        for (int c = 0; c < 8; ++c) {
            float w = 1;
            size_t at = base;
            for (size_t i = 0; i < 3; ++i) {
                w *= (c >> i) & 1 ? f[i] : 1.f - f[i];
                at += (c >> i) & 1 ? step[i] : 0;
            }
            for (size_t i = 0; i < 4; ++i) o[i] += w * v[at][i];
        }
        return o;
    }
};

// La couleur d'avertissement posée sur une couleur non imprimable. light : mélangée en lumière linéaire
std::array<uint8_t, 3> warned(const std::array<float, 4>& c, const ViewColor& view, bool light = false)
{
    std::array<uint8_t, 3> o;
    const float a = c[3] * view.gamutOpacity;
    for (size_t i = 0; i < 3; ++i) {
        const float over = static_cast<float>(view.gamutColor[i]) / 255.f;
        if (light && a > 0) o[i] = to8(linearToSrgb(srgbToLinear(c[i]) + (srgbToLinear(over) - srgbToLinear(c[i])) * a));
        else o[i] = to8(c[i] + (over - c[i]) * a);
    }
    return o;
}

// L'écran montre les valeurs sRVB telles quelles, à un demi-niveau près
bool monitorIsSrgb(const IccProfilePtr& mon)
{
    const auto t = ColorTransform::make(IccProfile::builtin("srgb"), mon, RenderingIntent::RelativeColorimetric, true);
    constexpr int n = 9;
    for (int i = 0; t && i < n * n * n; ++i) {
        const float v[3] = {static_cast<float>(i % n) / (n - 1), static_cast<float>(i / n % n) / (n - 1), static_cast<float>(i / n / n) / (n - 1)};
        float o[4];
        t->fast(v, o);
        for (int k = 0; k < 3; ++k)
            if (std::abs(o[k] - v[k]) > 0.5f / 255) return false;
    }
    return true;
}

// L'écart au gris de même luminance, réduit de amount (PhotoCraft #14244)
Vec3 desaturated(const Vec3& v, float amount)
{
    const float y = 0.2126f * v[0] + 0.7152f * v[1] + 0.0722f * v[2];
    return {v[0] + (y - v[0]) * amount, v[1] + (y - v[1]) * amount, v[2] + (y - v[2]) * amount};
}

float monitorDesaturation()
{
    const ColorSettings& s = colorSettings();
    return s.desaturateOn ? static_cast<float>(std::clamp(s.desaturate, 0, 100)) / 100 : 0;
}

DisplayFilter makeFilter(const DocumentColor& c, const ViewColor& view)
{
    const IccProfilePtr mon = monitorProfile(), src = proxyProfile(c);
    const bool inks = c.duotone && !c.duotone->inks.empty() && c.format.mode == ColorMode::Duotone;
    const bool gray = src && src->space() == IccSpace::Gray;
    const bool hdr = c.format.sample == SampleType::F32 && !view.hdr.identity();
    const ColorFn screen = screenColor(src, view, mon, c.format.sample == SampleType::U8 && sameColors(mon, IccProfile::builtin("srgb")));
    if (!screen) return {};
    ColorFn color = !hdr ? screen : [screen, gain = std::exp2(view.hdr.exposure), g = 1.f / view.hdr.gamma](const Vec3& v) {
        Vec3 o;
        for (size_t i = 0; i < 3; ++i) o[i] = linearToSrgb(std::min(std::pow(std::max(srgbToLinear(v[i]) * gain, 0.f), g), 1.f));
        return screen(o);
    };
    std::function<float(const Vec3&)> delta;
    if (view.gamutWarning) delta = gamutDelta(c, view.setup);
    // Sous l'avertissement, dont la couleur ne bouge pas ; sans lui, displayFilter la pose sur le résultat
    if (const float amount = monitorDesaturation(); view.gamutWarning && amount > 0)
        color = [color, amount](const Vec3& v) { return desaturated(color(v), amount); };

    if (gray || inks) { // 256 gris ; une couleur posée sur l'image (masque) suit la même courbe, couche par couche
        struct Tables {
            std::array<std::array<uint8_t, 3>, 256> neutral;
        };
        auto t = std::make_shared<Tables>();
        bool same = !inks;
        for (int i = 0; i < 256; ++i) {
            const float g = static_cast<float>(i) / 255.f;
            const Vec3 v = inks ? c.duotone->render(g) : Vec3{g, g, g}, o = color(v);
            same = same && std::abs(o[0] - g) <= 0.5f / 255 && std::abs(o[1] - g) <= 0.5f / 255 && std::abs(o[2] - g) <= 0.5f / 255;
            t->neutral[static_cast<size_t>(i)] = warned({unit(o[0]), unit(o[1]), unit(o[2]), delta && delta(v) > kGamutThreshold ? 1.f : 0.f}, view);
        }
        if (same && !view.gamutWarning) return {};
        return [t, inks](uint8_t* px, int w, int h, std::ptrdiff_t stride) {
            mapPixels(px, w, h, stride, [&](uint8_t r, uint8_t g, uint8_t b) -> std::array<uint8_t, 3> {
                if (r == g && g == b) return t->neutral[r];
                if (inks) return {r, g, b};
                return {t->neutral[r][0], t->neutral[g][1], t->neutral[b][2]};
            });
        };
    }
    if (!view.proof && !view.gamutWarning && !hdr) {
        constexpr int n = 9;
        bool same = true;
        for (int i = 0; i < n * n * n && same; ++i) {
            const Vec3 v{static_cast<float>(i % n) / (n - 1), static_cast<float>(i / n % n) / (n - 1), static_cast<float>(i / n / n) / (n - 1)}, o = color(v);
            for (size_t k = 0; k < 3; ++k) same = same && std::abs(o[k] - v[k]) <= 0.5f / 255;
        }
        if (same) return {};
        const auto t = ColorTransform::make(src, mon, RenderingIntent::RelativeColorimetric, true);
        return [t](uint8_t* px, int w, int h, std::ptrdiff_t stride) {
            mapPixels(px, w, h, stride, [&](uint8_t r, uint8_t g, uint8_t b) -> std::array<uint8_t, 3> {
                const float in[3] = {static_cast<float>(r) / 255.f, static_cast<float>(g) / 255.f, static_cast<float>(b) / 255.f};
                float o[4];
                t->fast(in, o);
                return {to8(o[0]), to8(o[1]), to8(o[2])};
            });
        };
    }
    const auto cube = std::make_shared<const Cube>(color, delta);
    // Sous 100 %, l'avertissement se mélange en lumière linéaire en RVB 8 bits sur un écran sRVB, seul cas mesuré (PhotoCraft #26000)
    const bool light = view.gamutWarning && view.gamutOpacity < 1 && c.format.mode == ColorMode::Rgb && c.format.sample == SampleType::U8 && monitorIsSrgb(mon);
    return [cube, view, light](uint8_t* px, int w, int h, std::ptrdiff_t stride) {
        mapPixels(px, w, h, stride, [&](uint8_t r, uint8_t g, uint8_t b) { return warned(cube->at(r, g, b), view, light); });
    };
}
} // namespace

ColorSettings& colorSettings()
{
    static ColorSettings s;
    if (detail::frozenColors) return const_cast<ColorSettings&>(*detail::frozenColors); // personne n'y écrit d'un calcul de fond
    return s;
}

float textBlendGamma()
{
    const ColorSettings& s = colorSettings();
    if (!s.textGammaOn) return 1;
    return std::isfinite(s.textGamma) ? std::clamp(s.textGamma, 1.f, kMaxTextGamma) : kTextGamma;
}

float textGamma(const Layer& layer) { return layer.text ? textBlendGamma() : 1.f; }

const std::vector<std::string>& colorPresets()
{
    static const std::vector<std::string> names = [] {
        std::vector<std::string> v;
        for (const Preset& p : presetTable()) v.emplace_back(p.name);
        return v;
    }();
    return names;
}

ColorSettings colorPreset(const ColorSettings& from, const std::string& name)
{
    for (const Preset& p : presetTable()) {
        if (name != p.name) continue;
        ColorSettings s;
        s.rgb = p.rgb ? p.rgb : from.monitor.empty() || from.monitor == "auto" ? "srgb" : from.monitor;
        s.cmyk = p.cmyk;
        s.gray = p.gray;
        s.spotDotGain = p.spot;
        s.policyRgb = p.policies[0], s.policyCmyk = p.policies[1], s.policyGray = p.policies[2];
        s.askMismatch = p.ask[0], s.askPaste = p.ask[1], s.askMissing = p.ask[2];
        s.intent = p.intent;
        s.monitor = from.monitor;
        s.textGamma = from.textGamma, s.textGammaOn = from.textGammaOn; // la boîte les laisse (PhotoCraft KEPT)
        return s;
    }
    return from;
}

std::string colorPresetOf(const ColorSettings& s)
{
    for (const std::string& n : colorPresets())
        if (colorPreset(s, n) == s) return n;
    return "Custom";
}

IccSpace spaceOf(ColorMode m)
{
    switch (m) {
    case ColorMode::Bitmap:
    case ColorMode::Grayscale:
    case ColorMode::Duotone: return IccSpace::Gray;
    case ColorMode::Cmyk: return IccSpace::Cmyk;
    case ColorMode::Lab: return IccSpace::Lab;
    default: return IccSpace::Rgb;
    }
}

IccProfilePtr resolveProfile(const std::string& spec)
{
    if (IccProfilePtr p = IccProfile::builtin(spec)) return p;
    static std::mutex lock;
    static std::map<std::string, IccProfilePtr> files;
    {
        const std::lock_guard guard(lock);
        if (const auto it = files.find(spec); it != files.end()) return it->second;
    }
    std::ifstream f(spec, std::ios::binary);
    if (!f) return nullptr;
    const IccProfilePtr p = IccProfile::parse({std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()});
    const std::lock_guard guard(lock);
    return files[spec] = p;
}

IccProfilePtr workingProfile(ColorMode m)
{
    const IccSpace s = spaceOf(m);
    const ColorSettings& c = colorSettings();
    if (s != IccSpace::Lab)
        if (IccProfilePtr p = resolveProfile(s == IccSpace::Cmyk ? c.cmyk : s == IccSpace::Gray ? c.gray : c.rgb);
            p && p->space() == s && (s != IccSpace::Rgb || p->isOutputCapable()))
            return p;
    return defaultProfile(s);
}

IccProfilePtr embeddedProfile(const DocumentColor& c) { return c.profile && c.profile->space() == spaceOf(c.format.mode) ? c.profile : nullptr; }

IccProfilePtr documentProfile(const DocumentColor& c)
{
    if (IccProfilePtr p = embeddedProfile(c)) return p;
    // Sans profil, un document RVB ou en gris est pris dans l'espace de travail
    if (c.format.mode == ColorMode::Rgb || c.format.mode == ColorMode::Grayscale) return workingProfile(c.format.mode);
    return defaultProfile(spaceOf(c.format.mode));
}

IccProfilePtr compositeProfile(const DocumentColor& c) { return proxyProfile(c); }

bool differsFromWorking(const DocumentColor& c)
{
    const IccProfilePtr p = embeddedProfile(c);
    return p && !sameColors(p, workingProfile(c.format.mode));
}

std::array<float, 3> fromSrgb(const DocumentColor& c, const std::array<float, 3>& rgb)
{
    if (c.format.mode != ColorMode::Rgb || !c.profile) return rgb;
    const IccProfilePtr own = proxyProfile(c), srgb = IccProfile::builtin("srgb");
    if (sameColors(own, srgb)) return rgb;
    const auto t = ColorTransform::make(srgb, own);
    if (!t) return rgb;
    const Vec3 v = eval(*t, rgb);
    return {unit(v[0]), unit(v[1]), unit(v[2])};
}

std::optional<float> swatchGray(const std::array<float, 3>& srgb, bool channel)
{
    // L'engraissement de 20 % se prend par sa définition (50 % d'encre s'impriment comme 70 %) sur la lumière linéaire :
    // la courbe ajustée du profil intégré, un peu plus claire, arrondit le rouge à 130 au lieu de 129
    IccProfilePtr gray = workingProfile(ColorMode::Grayscale);
    const IccProfilePtr dotGain = IccProfile::builtin("dot-gain-20-compat"), rgb = IccProfile::builtin("srgb");
    double gamma = 1;
    if (!gray || (dotGain && (gray == dotGain || gray->bytes() == dotGain->bytes()))) {
        gray = linearGray();
        gamma = std::log(0.3) / std::log(0.5);
    }
    double level = 0;
    if (channel) {
        level = 0.30 * static_cast<double>(srgb[0]) + 0.59 * static_cast<double>(srgb[1]) + 0.11 * static_cast<double>(srgb[2]);
    } else {
        const auto to = ColorTransform::make(rgb, gray);
        if (!to) return {};
        float g[4] = {};
        to->exact(srgb.data(), g);
        level = std::pow(std::clamp(static_cast<double>(g[0]), 0.0, 1.0), 1 / gamma);
    }
    level = std::nearbyint(level * 255) / 255;
    const auto back = ColorTransform::make(gray, rgb);
    if (!back) return {};
    const float value = static_cast<float>(std::pow(std::clamp(level, 0.0, 1.0), gamma));
    float out[4] = {};
    back->exact(&value, out);
    if (!std::isfinite(out[0])) return {};
    return std::clamp(out[0], 0.f, 1.f);
}

std::optional<std::array<float, 3>> swatchInks(const DocumentColor& c, const std::array<float, 3>& srgb)
{
    if (c.format.mode != ColorMode::Duotone || !c.duotone || c.duotone->inks.empty()) return {};
    const auto to = ColorTransform::make(IccProfile::builtin("srgb"), documentProfile(c));
    if (!to || to->outputs() != 1) return {};
    float g[4] = {};
    to->exact(srgb.data(), g);
    if (!std::isfinite(g[0])) return {};
    return c.duotone->render(std::round(std::clamp(g[0], 0.f, 1.f) * 255.f) / 255.f);
}

std::shared_ptr<const ColorTransform> patternGrayTransform(const DocumentColor& c)
{
    if (c.format.mode != ColorMode::Grayscale || c.format.coverage || c.format.sample == SampleType::F32 || colorSettings().gray != "dot-gain-20-compat" ||
        !sameColors(documentProfile(c), IccProfile::builtin("dot-gain-20-compat")))
        return nullptr;
    return ColorTransform::make(IccProfile::builtin("srgb"), IccProfile::builtin("sgray"));
}

std::array<float, 3> grayTone(const ColorTransform& t, const std::array<float, 3>& rgb)
{
    if (rgb[0] == rgb[1] && rgb[1] == rgb[2]) return rgb;
    float out[4] = {};
    t.exact(rgb.data(), out);
    if (!std::isfinite(out[0])) return rgb;
    const float g = std::clamp(out[0], 0.f, 1.f);
    return {g, g, g};
}

static std::optional<float> grayIn(const IccProfilePtr& to, Rgba8 color)
{
    const auto t = ColorTransform::make(IccProfile::builtin("srgb"), to);
    if (!t) return {};
    const float v[3] = {static_cast<float>(color.r) / 255.f, static_cast<float>(color.g) / 255.f, static_cast<float>(color.b) / 255.f};
    float out[4] = {};
    t->exact(v, out);
    return std::isfinite(out[0]) ? std::optional(std::clamp(out[0], 0.f, 1.f)) : std::nullopt;
}

std::optional<Rgba8> eraserSwatch(const DocumentColor& c, Rgba8 color)
{
    const bool inks = c.format.mode == ColorMode::Duotone && c.duotone && (c.duotone->inks.size() == 1 || c.duotone->inks.size() == 2);
    if (c.format.sample != SampleType::U8 || (c.format.mode != ColorMode::Grayscale && !inks)) return {};
    const auto gray = grayIn(documentProfile(c), color);
    if (!gray) return {};
    float px[5] = {*gray, 1};
    Rgba8 o = proxyPixel(c, px);
    keepInk(c, o, px);
    o.a = color.a;
    return o;
}

std::optional<float> eraserMaskGray(const DocumentColor& c, Rgba8 color)
{
    using enum ColorMode;
    if (c.format.sample != SampleType::U8 || (c.format.mode != Grayscale && c.format.mode != Duotone && c.format.mode != Cmyk && c.format.mode != Lab)) return {};
    const IccProfilePtr working = workingProfile(Grayscale);
    if (c.format.mode == Grayscale && (sameColors(working, IccProfile::builtin("dot-gain-20-compat")) || !sameColors(working, documentProfile(c)))) return {};
    return grayIn(working, color);
}

std::optional<float> inkFillGray(Rgba8 color) { return grayIn(workingProfile(ColorMode::Grayscale), color); }

std::optional<float> spotTone(const DocumentColor& c, const ToolColor& color)
{
    using enum ColorMode;
    const SampleType sample = c.format.sample;
    const std::array<float, 3> v = codedRgb(color);
    if (c.format.mode == Rgb || c.format.mode == Indexed) {
        if (sample == SampleType::U8) return static_cast<float>(maskGray(color).r) / 255.f;
        if (v[0] == v[1] && v[1] == v[2]) return v[0];
        return std::clamp(static_cast<float>(0.30 * v[0] + 0.59 * v[1] + 0.11 * v[2]), 0.f, 1.f);
    }
    const bool deep = c.format.mode == Grayscale || c.format.mode == Multichannel;
    if (deep ? sample == SampleType::F32 : (c.format.mode != Cmyk && c.format.mode != Lab) || sample != SampleType::U8) return {};
    const auto t = ColorTransform::make(IccProfile::builtin("srgb"), workingProfile(Grayscale));
    if (!t) return {};
    float out[4] = {};
    t->exact(v.data(), out);
    return std::isfinite(out[0]) ? std::optional(std::clamp(out[0], 0.f, 1.f)) : std::nullopt;
}

float quickMaskGray16(const std::array<float, 3>& srgb)
{
    const auto level = [](float v) { return static_cast<uint32_t>(std::lround(std::clamp(v, 0.f, 1.f) * 32768.f)); };
    const uint32_t w = (30 * level(srgb[0]) + 59 * level(srgb[1]) + 11 * level(srgb[2]) + 50) / 100;
    return static_cast<float>((w * 65535 + 16384) / 32768) / 65535.f; // en entiers : le gris 128 est tout près d'un demi-niveau
}

std::optional<float> quickMaskFillGray(const DocumentColor& c, const ToolColor& color)
{
    using enum ColorMode;
    if (c.format.sample == SampleType::F32 || (c.format.mode != Grayscale && c.format.mode != Cmyk && c.format.mode != Lab)) return {};
    if (colorSettings().gray != "dot-gain-20-compat") return {};
    if (c.format.mode == Grayscale && !sameColors(documentProfile(c), IccProfile::builtin("dot-gain-20-compat"))) return {};
    const auto t = ColorTransform::make(IccProfile::builtin("srgb"), IccProfile::builtin("sgray"));
    if (!t) return {};
    return grayTone(*t, codedRgb(color))[0];
}

std::optional<float> pencilMaskGray(const DocumentColor& c, const ToolColor& color)
{
    const std::array<float, 3> v = codedRgb(color);
    switch (c.format.mode) {
    case ColorMode::Rgb:
        if (c.format.sample == SampleType::U8) return static_cast<float>(maskGray(color).r) / 255.f;
        if (v[0] == v[1] && v[1] == v[2]) return v[0];
        return std::clamp(static_cast<float>(0.30 * v[0] + 0.59 * v[1] + 0.11 * v[2]), 0.f, 1.f);
    case ColorMode::Cmyk:
    case ColorMode::Lab:
        if (c.format.sample == SampleType::F32) return {};
        break;
    case ColorMode::Grayscale: break;
    default: return {};
    }
    const bool gray = c.format.mode == ColorMode::Grayscale;
    const IccProfilePtr to = gray && c.format.sample == SampleType::F32 ? linearGray() : gray ? documentProfile(c) : workingProfile(ColorMode::Grayscale);
    const auto t = ColorTransform::make(IccProfile::builtin("srgb"), to);
    if (!t) return {};
    float out[4] = {};
    t->exact(v.data(), out);
    return std::isfinite(out[0]) ? std::optional(std::clamp(out[0], 0.f, 1.f)) : std::nullopt;
}

std::optional<float> brushQuickMaskGray(const DocumentColor& c, Rgba8 color)
{
    if (c.format.mode != ColorMode::Multichannel || c.format.sample != SampleType::U8) return {};
    const std::optional<float> gray = grayIn(workingProfile(ColorMode::Grayscale), color);
    return gray ? std::optional(std::round(*gray * 255) / 255) : std::nullopt;
}

std::optional<float> pencilDocumentGray(const DocumentColor& c, const ToolColor& color)
{
    const bool mono = c.format.mode == ColorMode::Duotone && c.format.sample == SampleType::U8 && c.duotone && c.duotone->inks.size() == 1;
    if (c.format.mode != ColorMode::Grayscale && !mono) return {};
    const IccProfilePtr dot = IccProfile::builtin("dot-gain-20-compat");
    if (!sameColors(workingProfile(ColorMode::Grayscale), dot) || !sameColors(documentProfile(c), dot)) return {};
    const auto t = ColorTransform::make(IccProfile::builtin("srgb"), c.format.sample == SampleType::F32 ? linearGray() : dot);
    if (!t) return {};
    float out[4] = {};
    t->exact(codedRgb(color).data(), out);
    return std::isfinite(out[0]) ? std::optional(std::clamp(out[0], 0.f, 1.f)) : std::nullopt;
}

std::optional<float> pencilComponentLevel(const DocumentColor& c, const ToolColor& color, int component, bool factor)
{
    if (c.format.sample == SampleType::F32) return {};
    if (c.format.mode == ColorMode::Cmyk) {
        const std::optional<float> gray = pencilMaskGray(c, color);
        return gray ? std::optional(1 - std::round(*gray * 255) / 255) : std::nullopt;
    }
    if (c.format.mode != ColorMode::Lab) return {};
    DocumentColor rgb;
    rgb.format = {ColorMode::Rgb, c.format.sample};
    const std::optional<float> luma = pencilMaskGray(rgb, color);
    if (!luma || component == 0 || factor || c.format.sample == SampleType::U8) return luma;
    return std::min(*luma * (65535.f / 65280.f), 1.f);
}

// Un document Bitmap ne contient que du noir et du blanc : noir à partir de 50 % d'encre dans l'espace de gris par défaut ;
// en « Dot Gain 20 % », une clarté linéaire de 30 % au plus. 148 est noir, 149 est blanc (PhotoCraft #17601, #17679, #17702)
static bool bitmapWhite(Rgba8 color)
{
    const float r = color.r / 255.f, g = color.g / 255.f, b = color.b / 255.f;
    if (colorSettings().gray == "dot-gain-20-compat")
        return .2225f * srgbToLinear(r) + .7169f * srgbToLinear(g) + .0606f * srgbToLinear(b) > .3f;
    return grayIn(workingProfile(ColorMode::Grayscale), color).value_or(rgbToGray({r, g, b})) > .5f;
}

Rgba8 swatchInDocument(const DocumentColor& c, Rgba8 color)
{
    if (c.format.plainRgb8() || inkKept(c, color)) return color; // déjà passée dans le document : elle ne bouge plus
    const uint8_t a = color.a;
    color.a = 255;
    // Un document en gris prend le gris de la couleur à la courbe du sRVB (PhotoCraft), dans l'espace de gris par défaut ;
    // un document monochrome 8 bits, à la courbe de gamma 2,2
    const bool mono = c.format.mode == ColorMode::Duotone && c.format.sample == SampleType::U8 && c.duotone && c.duotone->inks.size() == 1;
    if ((c.format.mode == ColorMode::Grayscale || mono) && colorSettings().gray == "dot-gain-20-compat" &&
        sameColors(documentProfile(c), IccProfile::builtin("dot-gain-20-compat")))
        if (const auto t = ColorTransform::make(IccProfile::builtin("srgb"), IccProfile::builtin(mono ? "gray-gamma-2.2" : "sgray"))) {
            const Vec3 g = eval(*t, {static_cast<float>(color.r) / 255.f, static_cast<float>(color.g) / 255.f, static_cast<float>(color.b) / 255.f});
            color.r = color.g = color.b = to8(g[0]);
        }
    float px[5] = {};
    nativePixel(c, color, px);
    if (c.format.mode == ColorMode::Bitmap) px[0] = bitmapWhite(color) ? 1.f : 0.f;
    Rgba8 o = proxyPixel(c, px);
    keepInk(c, o, px);
    o.a = a;
    return o;
}

Rgba8 inksInDocument(const DocumentColor& c, const std::array<float, 4>& inks, uint8_t alpha)
{
    const float px[5] = {inks[0], inks[1], inks[2], inks[3], 1};
    Rgba8 o = proxyPixel(c, px);
    if (keptInk(c, o) != inks) keepInk(c, o, px);
    o.a = alpha;
    return o;
}

// ---------------------------------------------------------------- ouverture

std::optional<OpenQuestion> openQuestion(const DocumentColor& c)
{
    const IccSpace s = spaceOf(c.format.mode);
    if (s == IccSpace::Lab) return {};
    const ColorSettings& set = colorSettings();
    const IccProfilePtr working = workingProfile(c.format.mode), own = embeddedProfile(c);
    if (!own) {
        if (!set.askMissing) return {};
        return OpenQuestion{true, {}, working->description(), OpenAction::Preserve};
    }
    if (!set.askMismatch || sameColors(own, working) || linearHdr(c, own, working)) return {};
    const ColorPolicy p = s == IccSpace::Cmyk ? set.policyCmyk : s == IccSpace::Gray ? set.policyGray : set.policyRgb;
    return OpenQuestion{false, own->description(), working->description(),
                        p == ColorPolicy::Preserve  ? OpenAction::Preserve
                        : p == ColorPolicy::Convert ? OpenAction::Convert
                                                    : OpenAction::Discard};
}

void resolveOpen(Document& doc, OpenAction a)
{
    const IccProfilePtr working = workingProfile(doc.color.format.mode);
    if (a == OpenAction::Convert) convertToProfile(doc, working, {colorSettings().intent, colorSettings().blackPoint, false});
    if (a == OpenAction::Discard) doc.color.setProfile(nullptr);
    if (a == OpenAction::AssignWorking) doc.color.setProfile(working);
}

bool tagExifSrgb(Document& doc)
{
    if (spaceOf(doc.color.format.mode) != IccSpace::Rgb || doc.color.profile || !doc.exif || !exifSaysSrgb(*doc.exif)) return false;
    doc.color.setProfile(IccProfile::builtin("srgb"));
    return true;
}

void applyOpenPolicy(Document& doc)
{
    const IccSpace s = spaceOf(doc.color.format.mode);
    if (s == IccSpace::Lab) return;
    const ColorSettings& set = colorSettings();
    const ColorPolicy p = s == IccSpace::Cmyk ? set.policyCmyk : s == IccSpace::Gray ? set.policyGray : set.policyRgb;
    const IccProfilePtr working = workingProfile(doc.color.format.mode), own = embeddedProfile(doc.color);
    if (!own) { // un espace de travail qui n'est pas celui par défaut est marqué, pour garder l'aspect
        if (p != ColorPolicy::Off && working != defaultProfile(s)) doc.color.setProfile(working);
        return;
    }
    if (sameColors(own, working) || linearHdr(doc.color, own, working)) return;
    if (p == ColorPolicy::Off) resolveOpen(doc, OpenAction::Discard);
    else if (p == ColorPolicy::Convert || !own->isOutputCapable()) resolveOpen(doc, OpenAction::Convert); // un profil d'entrée seul ne peut pas rester
}

// ---------------------------------------------------------------- affichage

namespace {
std::mutex screenLock; // les vignettes se calculent dans d'autres fils
IccProfilePtr screenIcc;
} // namespace

bool setScreenProfile(IccProfilePtr profile)
{
    if (profile && (profile->space() != IccSpace::Rgb || !profile->isOutputCapable())) profile.reset();
    const std::lock_guard guard(screenLock);
    if (profile == screenIcc || (profile && screenIcc && sameColors(profile, screenIcc))) return false;
    screenIcc = std::move(profile);
    return true;
}

IccProfilePtr screenProfile()
{
    const std::lock_guard guard(screenLock);
    return screenIcc;
}

IccProfilePtr monitorProfile()
{
    const std::string& m = colorSettings().monitor;
    if (!m.empty() && m != "auto")
        if (IccProfilePtr p = resolveProfile(m); p && p->space() == IccSpace::Rgb && p->isOutputCapable()) return p;
    if (m.empty() || m == "auto")
        if (IccProfilePtr p = screenProfile()) return p;
    return IccProfile::builtin("srgb");
}

std::shared_ptr<const ColorTransform> compositeToLab(const DocumentColor& c)
{
    return ColorTransform::make(proxyProfile(c), IccProfile::builtin("lab-d50"));
}

std::function<float(const std::array<float, 3>&)> gamutDelta(const DocumentColor& c, const ProofSetup& setup)
{
    constexpr auto REL = RenderingIntent::RelativeColorimetric;
    const IccProfilePtr src = proxyProfile(c), lab = IccProfile::builtin("lab-d50");
    IccProfilePtr device = setup.kind == ProofKind::Custom ? resolveProfile(setup.profile)
                           : setup.kind == ProofKind::InternetSrgb || setup.kind == ProofKind::MonitorRgb ? IccProfile::builtin("srgb")
                                                                                                          : workingProfile(ColorMode::Cmyk);
    if (!device) device = workingProfile(ColorMode::Cmyk);
    // Un document CMJN éprouvé dans son propre profil n'a que des encres imprimables (PhotoCraft #30836)
    if (c.format.mode == ColorMode::Cmyk && sameColors(documentProfile(c), device)) return [](const Vec3&) { return 0.f; };
    const auto direct = ColorTransform::make(src, lab, REL, false), in = ColorTransform::make(src, device, REL, false),
               out = ColorTransform::make(device, lab, REL, false);
    if (!direct || !in || !out) return {};
    return [direct, in, out](const Vec3& v) {
        float ink[4] = {}, a[3], b[3];
        direct->exact(v.data(), a);
        in->exact(v.data(), ink);
        for (float& i : ink) i = unit(i);
        out->exact(ink, b);
        const float l = (a[0] - b[0]) * 100.f, x = (a[1] - b[1]) * 255.f, y = (a[2] - b[2]) * 255.f;
        return std::sqrt(l * l + x * x + y * y);
    };
}

void compositeExposed(const Document& doc, const HdrPreview& hdr, Rect r, uint8_t* out, std::ptrdiff_t stride)
{
    if (r.empty()) return;
    std::vector<float> px(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * 4);
    doc.compositeNative(r, px.data());
    const bool linear = linearLight(doc.color.format);
    const float gain = std::exp2(hdr.exposure), g = 1.f / hdr.gamma;
    const float* p = px.data();
    for (int y = 0; y < r.h; ++y) {
        uint8_t* o = out + y * stride;
        for (int x = 0; x < r.w; ++x, p += 4, o += 4) {
            const int a = to8(p[3]);
            for (int k = 0; k < 3; ++k) {
                const float v = linear ? p[k] : srgbToLinear(p[k]);
                o[k] = static_cast<uint8_t>((to8(linearToSrgb(std::min(std::pow(std::max(v * gain, 0.f), g), 1.f))) * a + 127) / 255);
            }
            o[3] = static_cast<uint8_t>(a);
        }
    }
}

void compositeClipping(const Document& doc, ClippingPreview mode, Rect r, uint8_t* out, std::ptrdiff_t stride)
{
    if (r.empty()) return;
    // Les niveaux qui se confondent avec le noir ou le blanc à l'écran peuvent encore
    // être distincts dans une image 16 ou 32 bits. Tester les composantes avant l'arrondi.
    std::vector<float> pixels(size_t(r.w) * size_t(r.h) * 4);
    doc.compositeNative(r, pixels.data());
    const float* p = pixels.data();
    for (int y = 0; y < r.h; ++y) {
        uint8_t* o = out + y * stride;
        for (int x = 0; x < r.w; ++x, p += 4, o += 4) {
            o[3] = to8(p[3]);
            for (int k = 0; k < 3; ++k) {
                const bool lit = mode == ClippingPreview::Highlights ? p[k] >= 1.f : p[k] > 0.f;
                o[k] = lit ? o[3] : 0;
            }
        }
    }
}

DisplayFilter displayFilter(const DocumentColor& c, const ViewColor& view)
{
    // Cas courant, sans rien calculer : ni profil, ni simulation, écran et espace de travail en sRVB
    const ColorSettings& set = colorSettings();
    const float desaturation = view.gamutWarning ? 0 : monitorDesaturation();
    const bool plain = !view.proof && !view.gamutWarning && desaturation <= 0;
    if (plain && c.format.plainRgb8() && !c.profile && set.rgb == "srgb" && (((set.monitor.empty() || set.monitor == "auto") && !screenProfile()) || set.monitor == "srgb")) return {};
    struct Entry {
        DocumentColor color;
        ViewColor view;
        ColorSettings settings;
        IccProfilePtr screen;
        DisplayFilter filter;
    };
    const IccProfilePtr screen = screenProfile();
    static std::mutex lock;
    static std::vector<Entry> recent; // les vues et vignettes d'un document redemandent le même
    const std::lock_guard guard(lock);
    DocumentColor key = c;
    key.indices.reset();
    key.table.reset();
    for (const Entry& e : recent)
        if (e.color == key && e.view == view && e.settings == set && e.screen == screen) return e.filter;
    if (recent.size() >= 12) recent.erase(recent.begin());
    DisplayFilter filter = makeFilter(c, view);
    if (desaturation > 0)
        filter = [shown = std::move(filter), desaturation](uint8_t* px, int w, int h, std::ptrdiff_t stride) {
            if (shown) shown(px, w, h, stride);
            mapPixels(px, w, h, stride, [&](uint8_t r, uint8_t g, uint8_t b) -> std::array<uint8_t, 3> {
                const Vec3 o = desaturated({static_cast<float>(r) / 255, static_cast<float>(g) / 255, static_cast<float>(b) / 255}, desaturation);
                return {to8(o[0]), to8(o[1]), to8(o[2])};
            });
        };
    recent.push_back({key, view, set, screen, std::move(filter)});
    return recent.back().filter;
}

float cameraRawGamma(const IccProfilePtr& profile)
{
    if (!profile || profile->space() != IccSpace::Rgb) return 0;
    for (const auto& [id, gamma] : {std::pair{"prophoto-compat", 1.8f}, {"adobe-rgb-compat", 563.f / 256}, {"linear-srgb", 1.f}})
        if (sameColors(profile, IccProfile::builtin(id))) return gamma;
    return 0;
}

} // namespace img

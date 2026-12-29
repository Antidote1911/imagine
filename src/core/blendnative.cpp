#include "blendnative.h"
#include "paintnetblend.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace img {

namespace {

using Rgb = std::array<float, 3>;
constexpr float kEdge = 1e-4f; // des bords « presque » 0 ou 1 valent 0 ou 1
constexpr float kMax = std::numeric_limits<float>::max();

float colorBurn(float cb, float cs)
{
    if (cb >= 1.f - kEdge) return 1.f;
    if (cs <= 0.f) return 0.f;
    return 1.f - std::min((1.f - cb) / cs, 1.f);
}

float colorDodge(float cb, float cs)
{
    if (cb <= kEdge) return 0.f;
    if (cs >= 1.f) return 1.f;
    return std::min(cb / (1.f - cs), 1.f);
}

// Lumière vive : les extrêmes de la source l'emportent
float vividLight(float cb, float cs)
{
    if (cs <= 0.5f) return cs <= 0.f ? 0.f : 1.f - std::min((1.f - cb) / (2.f * cs), 1.f);
    return cs >= 1.f ? 1.f : std::min(cb / (2.f * (1.f - cs)), 1.f);
}

float hardMix(float cb, float cs)
{
    float v;
    if (cs <= 0.5f) v = cb >= 1.f - kEdge ? 1.f : cs <= 0.f ? 0.f : 1.f - std::min((1.f - cb) / (2.f * cs), 1.f);
    else v = cb <= kEdge ? 0.f : cs >= 1.f ? 1.f : std::min(cb / (2.f * (1.f - cs)), 1.f);
    return v >= 0.5f - 1e-6f ? 1.f : 0.f;
}

template <class T> T hardLight(T cb, T cs)
{
    if (cs <= T(0.5)) return cb * T(2) * cs;
    const T s = T(2) * cs - T(1);
    return cb + s - cb * s;
}

// Un mode séparable ; hi : borne haute d'Additionner et de Diviser. En double pour reprendre un calcul 32 bits qui déborde
template <class T> T channel(BlendMode m, T cb, T cs, T hi)
{
    switch (m) {
    case BlendMode::Multiply: return std::clamp(cb * cs, -T(kMax), T(kMax));
    case BlendMode::Screen: return cb + cs - cb * cs;
    case BlendMode::Overlay: return hardLight(cs, cb);
    case BlendMode::HardLight: return hardLight(cb, cs);
    case BlendMode::Darken: return std::min(cb, cs);
    case BlendMode::Lighten: return std::max(cb, cs);
    case BlendMode::SoftLight: {
        if (cs <= T(0.5)) return T(2) * cb * cs + cb * cb * (T(1) - T(2) * cs);
        const T b = std::max(cb, T(0));
        const T d = b <= T(0.25) ? ((T(16) * b - T(12)) * b + T(4)) * b : std::sqrt(b);
        return T(2) * cb * (T(1) - cs) + d * (T(2) * cs - T(1));
    }
    case BlendMode::Difference: return std::abs(cb - cs);
    case BlendMode::Exclusion: return cb + cs - T(2) * cb * cs;
    case BlendMode::Add: return std::min(cb + cs, hi);
    case BlendMode::LinearBurn: return std::max(cb + cs - T(1), T(0));
    case BlendMode::LinearLight: return std::clamp(cb + T(2) * cs - T(1), T(0), T(1));
    case BlendMode::PinLight: return cs <= T(0.5) ? std::min(cb, T(2) * cs) : std::max(cb, T(2) * cs - T(1));
    case BlendMode::Subtract: return std::max(cb - cs, T(0));
    case BlendMode::Divide:
        if (cs <= T(0)) return cb <= T(0) ? T(0) : T(1);
        return std::min(cb / cs, hi);
    default: return paintNetChannel(m, cb, cs);
    }
}

float separable(BlendMode m, float cb, float cs, const BlendSpace& s)
{
    switch (m) {
    case BlendMode::ColorBurn: return colorBurn(cb, cs);
    case BlendMode::ColorDodge: return colorDodge(cb, cs);
    case BlendMode::VividLight: return vividLight(cb, cs);
    case BlendMode::HardMix: return hardMix(cb, cs);
    default: break;
    }
    if (!s.hdr) return channel(m, cb, cs, 1.f);
    const float v = channel(m, cb, cs, kMax);
    if (std::isfinite(v) || !std::isfinite(cb) || !std::isfinite(cs)) return v;
    return static_cast<float>(std::clamp(channel(m, double(cb), double(cs), std::numeric_limits<double>::max()), -double(kMax), double(kMax)));
}

float lum(const Rgb& c) { return 0.3f * c[0] + 0.59f * c[1] + 0.11f * c[2]; }
float sat(const Rgb& c) { return std::max({c[0], c[1], c[2]}) - std::min({c[0], c[1], c[2]}); }

Rgb setSat(const Rgb& c, float s)
{
    size_t lo = 0, mid = 1, hi = 2;
    if (c[mid] < c[lo]) std::swap(lo, mid);
    if (c[hi] < c[mid]) std::swap(mid, hi);
    if (c[mid] < c[lo]) std::swap(lo, mid);
    Rgb o{0, 0, 0};
    if (c[hi] > c[lo]) {
        o[mid] = (c[mid] - c[lo]) * s / (c[hi] - c[lo]);
        o[hi] = s;
    }
    return o;
}

Rgb straight(const PxF& p) { return {p[0], p[1], p[2]}; }

} // namespace

Rgb setLuminosity(const Rgb& c, float target, float top)
{
    const float d = target - lum(c);
    Rgb o{c[0] + d, c[1] + d, c[2] + d};
    const float l = lum(o), n = std::min({o[0], o[1], o[2]}), x = std::max({o[0], o[1], o[2]});
    if (n < 0.f)
        for (float& v : o) v = l > 0.f && l - n > 0.f ? l + (v - l) * l / (l - n) : l;
    if (x > top)
        for (float& v : o) v = l < top && x - l > 0.f ? l + (v - l) * (top - l) / (x - l) : l;
    return o;
}

Rgb blendExact(BlendMode m, const Rgb& cb, const Rgb& cs, const BlendSpace& s)
{
    const float top = s.hdr ? kMax : 1.f;
    switch (m) {
    case BlendMode::Hue: return setLuminosity(setSat(cs, sat(cb)), lum(cb), top);
    case BlendMode::Saturation: return setLuminosity(setSat(cb, sat(cs)), lum(cb), top);
    case BlendMode::Color: return setLuminosity(cs, lum(cb), top);
    case BlendMode::Luminosity: return setLuminosity(cb, lum(cs), top);
    case BlendMode::DarkerColor:
        if (s.bytes) return blendColors(m, cb, cs);
        return lum(cs) < lum(cb) ? cs : cb;
    case BlendMode::LighterColor:
        if (s.bytes) return blendColors(m, cb, cs);
        return lum(cs) > lum(cb) ? cs : cb;
    case BlendMode::Normal:
    case BlendMode::PassThrough:
    case BlendMode::Dissolve: return cs;
    default: return {separable(m, cb[0], cs[0], s), separable(m, cb[1], cs[1], s), separable(m, cb[2], cs[2], s)};
    }
}

Rgb blendExactFill(BlendMode m, const Rgb& cb, const Rgb& cs, float fill, const BlendSpace& s)
{
    const float f = std::clamp(fill, 0.f, 1.f);
    if (f >= 1.f || !fillIsSpecial(m)) return blendExact(m, cb, cs, s);
    const auto toward = [&](float neutral) { return Rgb{neutral + (cs[0] - neutral) * f, neutral + (cs[1] - neutral) * f, neutral + (cs[2] - neutral) * f}; };
    switch (m) {
    case BlendMode::HardMix: {
        Rgb o;
        for (size_t i = 0; i < 3; ++i) o[i] = std::clamp((cb[i] - f * (1.f - cs[i])) / (1.f - f), 0.f, 1.f);
        return o;
    }
    case BlendMode::ColorBurn:
    case BlendMode::LinearBurn: return blendExact(m, cb, toward(1.f), s);
    case BlendMode::VividLight:
    case BlendMode::LinearLight: return blendExact(m, cb, toward(0.5f), s);
    default: return blendExact(m, cb, toward(0.f), s);
    }
}

PxF compositeExact(BlendMode m, const PxF& b, const PxF& s, float opacity, const BlendSpace& sp)
{
    const float ab = b[3], as = s[3] * opacity;
    if (as <= 0.f) return b;
    const float ao = as + ab * (1.f - as);
    if (ao <= 0.f) return {};
    PxF o;
    o[3] = ao;
    if (sp.gamma != 1.f) {
        const bool normal = m == BlendMode::Normal || m == BlendMode::PassThrough;
        const Rgb mixed = normal ? straight(s) : blendExact(m, straight(b), straight(s), sp);
        const float wb = (1.f - as) * ab / ao, ws = (1.f - ab) * as / ao, wbs = as * ab / ao;
        for (size_t i = 0; i < 3; ++i) {
            // Un pixel couvert, ou une couche égale des deux côtés, garde sa valeur : l'aller-retour ne ferait que l'arrondir
            // (un texte en noir seul prendrait une trace de CMJ)
            if (normal && (wb <= 0.f || b[i] == s[i])) o[i] = s[i];
            else o[i] = textDecode(wb * textEncode(b[i], sp.gamma) + ws * textEncode(s[i], sp.gamma) + wbs * textEncode(mixed[i], sp.gamma), sp.gamma);
        }
        return o;
    }
    if (m == BlendMode::Normal || m == BlendMode::PassThrough) {
        if (sp.lab && ab > 0.f && m == BlendMode::Normal) { // un groupe isolé en « Transférer » se mélange en RVB (PhotoCraft)
            const Rgb lb = srgbToLab(straight(b)), ls = srgbToLab(straight(s));
            const float kb = ab * (1.f - as) / ao, k = as / ao;
            const Rgb r = labToSrgb({lb[0] * kb + ls[0] * k, lb[1] * kb + ls[1] * k, lb[2] * kb + ls[2] * k});
            return {r[0], r[1], r[2], ao};
        }
        const float kb = ab * (1.f - as), inv = 1.f / ao;
        for (size_t i = 0; i < 3; ++i) o[i] = (kb * b[i] + as * s[i]) * inv;
        return o;
    }
    const Rgb mixed = blendExact(m, straight(b), straight(s), sp);
    for (size_t i = 0; i < 3; ++i) o[i] = ((1.f - as) * ab * b[i] + (1.f - ab) * as * s[i] + as * ab * mixed[i]) / ao;
    return o;
}

PxF compositeExactFill(BlendMode m, const PxF& b, const PxF& s, float opacity, float fill, const BlendSpace& sp)
{
    const float f = std::clamp(fill, 0.f, 1.f);
    if (f >= 1.f || !fillIsSpecial(m)) return compositeExact(m, b, s, opacity * f, sp);
    const float ab = b[3], over = s[3] * opacity, alone = over * f;
    if (over <= 0.f) return b;
    const float ao = ab + (1.f - ab) * alone;
    if (ao <= 0.f) return {};
    const Rgb mixed = blendExactFill(m, straight(b), straight(s), f, sp);
    const float wb = ab * (1.f - over) / ao, wbs = ab * over / ao, ws = (1.f - ab) * alone / ao;
    PxF o;
    for (size_t i = 0; i < 3; ++i)
        o[i] = sp.gamma == 1.f ? wb * b[i] + wbs * mixed[i] + ws * s[i]
                               : textDecode(wb * textEncode(b[i], sp.gamma) + wbs * textEncode(mixed[i], sp.gamma) + ws * textEncode(s[i], sp.gamma), sp.gamma);
    o[3] = ao;
    return o;
}

void compositeRow(PxF* dst, const PxF* src, int n, BlendMode m, float opacity, float fill, const BlendSpace& sp, int x, int y)
{
    const bool special = fill < 1.f && fillIsSpecial(m);
    if (special && fill <= 0.f) return; // un Fond nul laisse le dessous tel quel, sans aller-retour (PhotoCraft #10985)
    const float op = special ? opacity : opacity * fill;
    if (m == BlendMode::Dissolve) {
        // Chaque pixel est entièrement le calque ou entièrement le dessous
        for (int i = 0; i < n; ++i)
            if (src[i][3] > 0.f && dissolveNoise(x + i, y) < src[i][3] * op) dst[i] = {src[i][0], src[i][1], src[i][2], 1.f};
        return;
    }
    if (sp.gamma == 1.f && (m == BlendMode::PassThrough || (m == BlendMode::Normal && !sp.lab))) {
        for (int i = 0; i < n; ++i) {
            const float as = src[i][3] * op;
            if (as <= 0.f) continue;
            if (as >= 1.f) { // couvre tout
                dst[i] = {src[i][0], src[i][1], src[i][2], 1.f};
                continue;
            }
            const float kb = dst[i][3] * (1.f - as), ao = as + kb, inv = 1.f / ao;
            for (size_t k = 0; k < 3; ++k) dst[i][k] = (kb * dst[i][k] + as * src[i][k]) * inv;
            dst[i][3] = ao;
        }
        return;
    }
    for (int i = 0; i < n; ++i)
        if (src[i][3] > 0.f) dst[i] = special ? compositeExactFill(m, dst[i], src[i], opacity, fill, sp) : compositeExact(m, dst[i], src[i], op, sp);
}

PxF mixExact(const PxF& a, const PxF& b, float k)
{
    const float alpha = a[3] + (b[3] - a[3]) * k;
    if (alpha <= 0.f) return {};
    PxF o;
    for (size_t c = 0; c < 3; ++c) o[c] = (a[c] * a[3] + (b[c] * b[3] - a[c] * a[3]) * k) / alpha;
    o[3] = alpha;
    return o;
}

PxF mixExactGamma(const PxF& a, const PxF& b, float k, float gamma)
{
    if (gamma == 1.f) return mixExact(a, b, k);
    const float alpha = a[3] + (b[3] - a[3]) * k;
    if (alpha <= 0.f) return {};
    const float wa = (1.f - k) * a[3] / alpha, wb = k * b[3] / alpha;
    PxF o;
    for (size_t c = 0; c < 3; ++c) o[c] = wa <= 0.f || a[c] == b[c] ? b[c] : textDecode(wa * textEncode(a[c], gamma) + wb * textEncode(b[c], gamma), gamma);
    o[3] = alpha;
    return o;
}

namespace {

using enum BlendMode;
const std::vector<BlendMode> kColorModes{DarkerColor, LighterColor, Hue, Saturation, Color, Luminosity};
const std::vector<BlendMode> kLabModes{Darken, ColorBurn, Lighten, ColorDodge, Difference, Exclusion, Subtract, Divide};
const std::vector<BlendMode> kFloatModes{ColorBurn, LinearBurn, Screen, ColorDodge, Overlay, SoftLight, HardLight, VividLight, LinearLight, PinLight, HardMix, Exclusion};

std::vector<BlendMode> allBut(std::initializer_list<BlendMode> kept)
{
    std::vector<BlendMode> out;
    for (const BlendMode m : {Normal, Dissolve, Darken, Multiply, ColorBurn, LinearBurn, DarkerColor, Lighten, Screen, ColorDodge, Add, LighterColor, Overlay, SoftLight,
                              HardLight, VividLight, LinearLight, PinLight, HardMix, Difference, Exclusion, Subtract, Divide, Hue, Saturation, Color, Luminosity})
        if (std::find(kept.begin(), kept.end(), m) == kept.end()) out.push_back(m);
    return out;
}

std::vector<BlendMode> grayFloatModes()
{
    std::vector<BlendMode> out = kColorModes;
    out.insert(out.end(), kFloatModes.begin(), kFloatModes.end());
    return out;
}

} // namespace

std::vector<BlendMode> greyedModes(PixelFormat f)
{
    const bool byte = f.sample == SampleType::U8;
    switch (f.mode) {
    case ColorMode::Indexed: return allBut({Normal, Dissolve});
    case ColorMode::Bitmap: return allBut({Normal, Dissolve, Darken, Lighten});
    case ColorMode::Grayscale:
    case ColorMode::Duotone:
    case ColorMode::Multichannel: return byte ? kColorModes : std::vector<BlendMode>{};
    case ColorMode::Lab: return byte ? kLabModes : std::vector<BlendMode>{};
    case ColorMode::Rgb: return f.sample == SampleType::F32 ? kFloatModes : std::vector<BlendMode>{};
    default: return {};
    }
}

std::vector<BlendMode> greyedLayerModes(PixelFormat f)
{
    const bool real = f.sample == SampleType::F32;
    if (f.mode == ColorMode::Grayscale) return real ? grayFloatModes() : kColorModes;
    if (f.mode == ColorMode::Lab) return kLabModes;
    return f.mode == ColorMode::Rgb && real ? kFloatModes : std::vector<BlendMode>{};
}

std::vector<BlendMode> greyedGroupModes(PixelFormat f)
{
    if (f.mode == ColorMode::Grayscale && f.sample != SampleType::U16) return f.sample == SampleType::F32 ? grayFloatModes() : kColorModes;
    if (f.mode == ColorMode::Lab && f.sample != SampleType::F32) return kLabModes; // 8 bits aussi, et RVB 32 bits (PhotoCraft #25804)
    if (f.mode == ColorMode::Rgb && f.sample == SampleType::F32) return kFloatModes;
    return {};
}

} // namespace img

#include "blend.h"
#include "color.h"
#include "paintnetblend.h"
#include "translate.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>

namespace img {

std::string paintNetBlendName(BlendMode mode)
{
    switch (mode) {
    case BlendMode::Reflect: return img::translate("core", "Réflexion");
    case BlendMode::Glow: return img::translate("core", "Lueur");
    case BlendMode::Negation: return img::translate("core", "Négation");
    case BlendMode::Xor: return img::translate("core", "Ou exclusif");
    case BlendMode::PaintNetColorBurn: return img::translate("core", "Densité couleur + (Paint.NET)");
    case BlendMode::PaintNetColorDodge: return img::translate("core", "Densité couleur − (Paint.NET)");
    default: return {};
    }
}

namespace {

inline float colorBurn(float cb, float cs)
{
    if (cb >= 1) return 1;
    if (cs <= 0) return 0;
    return 1 - std::min(1.0f, (1 - cb) / cs);
}

inline float colorDodge(float cb, float cs)
{
    if (cb <= 0) return 0;
    if (cs >= 1) return 1;
    return std::min(1.0f, cb / (1 - cs));
}

// Lumière vive telle que la seuille « Mélange maximal » (bords tolérants, comme PhotoCraft)
inline float vividForHardMix(float cb, float cs)
{
    constexpr float edge = 1e-4f;
    if (cs <= 0.5f) {
        if (cb >= 1 - edge) return 1;
        if (cs <= 0) return 0;
        return 1 - std::min(1.0f, (1 - cb) / (2 * cs));
    }
    if (cb <= edge) return 0;
    if (cs >= 1) return 1;
    return std::min(1.0f, cb / (2 * (1 - cs)));
}

// Fonction de mélange séparable B(cb, cs) sur des couleurs non prémultipliées dans [0, 1].
inline float mix(BlendMode m, float cb, float cs)
{
    switch (m) {
    case BlendMode::Multiply: return cb * cs;
    case BlendMode::Screen: return cb + cs - cb * cs;
    case BlendMode::Overlay: return cb <= 0.5f ? 2 * cb * cs : 1 - 2 * (1 - cb) * (1 - cs);
    case BlendMode::Darken: return std::min(cb, cs);
    case BlendMode::Lighten: return std::max(cb, cs);
    case BlendMode::ColorDodge: return colorDodge(cb, cs);
    case BlendMode::ColorBurn: return colorBurn(cb, cs);
    case BlendMode::HardLight: return cs <= 0.5f ? 2 * cb * cs : 1 - 2 * (1 - cb) * (1 - cs);
    case BlendMode::SoftLight: {
        if (cs <= 0.5f) return cb - (1 - 2 * cs) * cb * (1 - cb);
        const float d = cb <= 0.25f ? ((16 * cb - 12) * cb + 4) * cb : std::sqrt(cb);
        return cb + (2 * cs - 1) * (d - cb);
    }
    case BlendMode::Difference: return std::fabs(cb - cs);
    case BlendMode::Exclusion: return cb + cs - 2 * cb * cs;
    case BlendMode::Add: return std::min(1.0f, cb + cs);
    case BlendMode::LinearBurn: return std::max(0.0f, cb + cs - 1);
    case BlendMode::VividLight:
        if (cs <= 0) return 0;
        if (cs >= 1) return 1;
        return cs <= 0.5f ? colorBurn(cb, 2 * cs) : colorDodge(cb, 2 * (cs - 0.5f));
    case BlendMode::LinearLight: return std::clamp(cb + 2 * cs - 1, 0.0f, 1.0f);
    case BlendMode::PinLight: return cs <= 0.5f ? std::min(cb, 2 * cs) : std::max(cb, 2 * cs - 1);
    case BlendMode::HardMix: return vividForHardMix(cb, cs) >= 0.5f - 1e-6f ? 1.0f : 0.0f;
    case BlendMode::Subtract: return std::max(0.0f, cb - cs);
    case BlendMode::Divide:
        if (cs <= 0) return cb <= 0 ? 0.0f : 1.0f;
        return std::min(1.0f, cb / cs);
    default: return paintNetChannel(m, cb, cs);
    }
}

// Modes non séparables (W3C Compositing : Lum, ClipColor, SetLum, Sat, SetSat)
using Rgb = std::array<float, 3>;

inline float lum(const Rgb& c) { return 0.3f * c[0] + 0.59f * c[1] + 0.11f * c[2]; }

Rgb clipColor(Rgb c)
{
    const float l = lum(c);
    const float n = std::min({c[0], c[1], c[2]}), x = std::max({c[0], c[1], c[2]});
    if (n < 0) {
        const float d = l - n;
        for (float& v : c) v = (l > 0 && d > 0) ? l + (v - l) * l / d : l;
    }
    if (x > 1) {
        const float d = x - l;
        for (float& v : c) v = (l < 1 && d > 0) ? l + (v - l) * (1 - l) / d : l;
    }
    return c;
}

Rgb setLum(const Rgb& c, float l)
{
    const float d = l - lum(c);
    return clipColor({c[0] + d, c[1] + d, c[2] + d});
}

inline float sat(const Rgb& c) { return std::max({c[0], c[1], c[2]}) - std::min({c[0], c[1], c[2]}); }

Rgb setSat(const Rgb& c, float s)
{
    int lo = 0, mid = 1, hi = 2;
    if (c[lo] > c[mid]) std::swap(lo, mid);
    if (c[mid] > c[hi]) std::swap(mid, hi);
    if (c[lo] > c[mid]) std::swap(lo, mid);
    Rgb out{0, 0, 0};
    if (c[hi] > c[lo]) {
        out[mid] = (c[mid] - c[lo]) * s / (c[hi] - c[lo]);
        out[hi] = s;
    }
    return out;
}

// Luminosité en niveaux entiers (un demi-niveau exact descend), que comparent Couleur plus sombre et Couleur plus
// claire : à égalité la base reste (mesuré par PhotoCraft dans Photoshop)
int levelLum(const Rgb& c, bool bytes)
{
    double v[3];
    for (size_t i = 0; i < 3; ++i) {
        v[i] = std::clamp(c[i], 0.0f, 1.0f) * 255.0;
        if (bytes) v[i] = std::floor(v[i] + 0.5); // la source est faite de pixels 8 bits
    }
    const int s = static_cast<int>(std::floor((30 * v[0] + 59 * v[1] + 11 * v[2]) * 16 + 0.5));
    return (s + 50 * 16 - 1) / (100 * 16);
}

Rgb mixRgb(BlendMode m, const Rgb& cb, const Rgb& cs)
{
    switch (m) {
    case BlendMode::Hue: return setLum(setSat(cs, sat(cb)), lum(cb));
    case BlendMode::Saturation: return setLum(setSat(cb, sat(cs)), lum(cb));
    case BlendMode::Color: return setLum(cs, lum(cb));
    case BlendMode::Luminosity: return setLum(cb, lum(cs));
    case BlendMode::DarkerColor: return levelLum(cs, true) < levelLum(cb, false) ? cs : cb;
    case BlendMode::LighterColor: return levelLum(cs, true) > levelLum(cb, false) ? cs : cb;
    default: return {mix(m, cb[0], cs[0]), mix(m, cb[1], cs[1]), mix(m, cb[2], cs[2])};
    }
}

// Luminosité arrondie à un niveau entier de 8 bits (un demi-niveau vers le bas), comptée en seizièmes de niveau
int levelLum(const Rgb& c)
{
    const auto level = [](float v) { return static_cast<double>(std::clamp(v, 0.0f, 1.0f)) * 255; };
    const double l = 30 * level(c[0]) + 59 * level(c[1]) + 11 * level(c[2]);
    return (static_cast<int>(std::floor(l * 16 + 0.5)) + 50 * 16 - 1) / (100 * 16);
}

// Pixels de 8 bits : Couleur plus foncée et plus claire comparent des luminosités entières et gardent la base à égalité ; la
// source compte comme le pixel de 8 bits le plus proche (règle de PhotoCraft, mesurée sur Photoshop)
Rgb mixRgb8(BlendMode m, const Rgb& cb, const Rgb& cs)
{
    if (m != BlendMode::DarkerColor && m != BlendMode::LighterColor) return mixRgb(m, cb, cs);
    Rgb near;
    for (int c = 0; c < 3; ++c) near[c] = std::round(std::clamp(cs[c], 0.0f, 1.0f) * 255) / 255;
    const int s = levelLum(near), b = levelLum(cb);
    return (m == BlendMode::DarkerColor ? s < b : s > b) ? cs : cb;
}

} // namespace

std::array<float, 3> blendColors(BlendMode m, const std::array<float, 3>& cb, const std::array<float, 3>& cs)
{
    return mixRgb(m, cb, cs);
}

namespace {

inline uint8_t toByte(float v)
{
    return static_cast<uint8_t>(std::clamp(v * 255.0f + 0.5f, 0.0f, 255.0f));
}

} // namespace

bool needsColorOrTransparency(BlendMode mode)
{
    switch (mode) {
    case BlendMode::Behind:
    case BlendMode::Clear:
    case BlendMode::DarkerColor:
    case BlendMode::LighterColor:
    case BlendMode::Hue:
    case BlendMode::Saturation:
    case BlendMode::Color:
    case BlendMode::Luminosity: return true;
    default: return false;
    }
}

float dissolveNoise(int x, int y)
{
    uint32_t h = static_cast<uint32_t>(x) * 0x8da6b343u ^ static_cast<uint32_t>(y) * 0xd8163841u ^ 0x9e3779b9u;
    h ^= h >> 15;
    h *= 0x2c1b3c6du;
    h ^= h >> 12;
    return static_cast<float>(h & 0xffff) / 65536.0f;
}

void blendRow(uint8_t* d, const uint8_t* s, int n, uint8_t opacity, BlendMode mode, int x0, int y)
{
    if (opacity == 0) return;

    if (mode == BlendMode::Behind) {
        // Le calque par-dessus la source : seule la transparence du calque laisse voir la peinture
        for (int i = 0; i < n; ++i, d += 4, s += 4) {
            if (s[3] == 0 || d[3] == 255) continue;
            const unsigned inv = 255 - d[3];
            for (int c = 0; c < 4; ++c) d[c] = static_cast<uint8_t>(d[c] + mul255(mul255(s[c], opacity), inv));
        }
        return;
    }
    if (mode == BlendMode::Clear) {
        // La couverture de la source retire le calque, quelle que soit sa couleur
        for (int i = 0; i < n; ++i, d += 4, s += 4) {
            const unsigned k = 255 - mul255(s[3], opacity);
            for (int c = 0; c < 4; ++c) d[c] = mul255(d[c], k);
        }
        return;
    }
    if (mode == BlendMode::Dissolve) {
        // Chaque pixel est entièrement le calque ou entièrement le dessous, selon le bruit et la couverture
        for (int i = 0; i < n; ++i, d += 4, s += 4) {
            if (s[3] == 0) continue;
            if (dissolveNoise(x0 + i, y) >= s[3] / 255.0f * (opacity / 255.0f)) continue;
            for (int c = 0; c < 3; ++c) d[c] = static_cast<uint8_t>(std::min(255u, (s[c] * 255u + s[3] / 2) / s[3]));
            d[3] = 255;
        }
        return;
    }

    if (mode == BlendMode::Normal || mode == BlendMode::PassThrough) {
        for (int i = 0; i < n; ++i, d += 4, s += 4) {
            if (s[3] == 0) continue;
            if (opacity == 255 && s[3] == 255) {
                std::memcpy(d, s, 4);
                continue;
            }
            const unsigned sa = mul255(s[3], opacity), inv = 255 - sa;
            d[0] = static_cast<uint8_t>(mul255(s[0], opacity) + mul255(d[0], inv));
            d[1] = static_cast<uint8_t>(mul255(s[1], opacity) + mul255(d[1], inv));
            d[2] = static_cast<uint8_t>(mul255(s[2], opacity) + mul255(d[2], inv));
            d[3] = static_cast<uint8_t>(sa + mul255(d[3], inv));
        }
        return;
    }

    const float op = opacity / 255.0f;
    for (int i = 0; i < n; ++i, d += 4, s += 4) {
        if (s[3] == 0) continue;
        const float as = s[3] / 255.0f * op, ab = d[3] / 255.0f;
        Rgb Cs, Cb, cs, cb; // prémultipliées, puis non prémultipliées
        for (int c = 0; c < 3; ++c) {
            Cs[c] = s[c] / 255.0f * op;
            Cb[c] = d[c] / 255.0f;
            cs[c] = Cs[c] / as;
            cb[c] = ab > 0 ? Cb[c] / ab : 0;
        }
        const Rgb b = mixRgb8(mode, cb, cs);
        for (int c = 0; c < 3; ++c) d[c] = toByte(Cs[c] * (1 - ab) + Cb[c] * (1 - as) + as * ab * b[c]);
        d[3] = toByte(as + ab - as * ab);
    }
}

void blendRowKeep(uint8_t* d, const uint8_t* s, int n, uint8_t opacity, BlendMode mode, int x0, int y)
{
    if (mode == BlendMode::Behind || mode == BlendMode::Clear) return;
    for (int i = 0; i < n; ++i, d += 4, s += 4) {
        const unsigned a = d[3];
        if (a == 0 || s[3] == 0) continue;
        if (a == 255) {
            blendRow(d, s, 1, opacity, mode, x0 + i, y);
            continue;
        }
        uint8_t px[4] = {0, 0, 0, 255};
        for (int c = 0; c < 3; ++c) px[c] = static_cast<uint8_t>(std::min(255u, (d[c] * 255u + a / 2) / a));
        uint8_t was[4];
        std::memcpy(was, px, 4);
        blendRow(px, s, 1, opacity, mode, x0 + i, y);
        if (std::memcmp(was, px, 4) == 0) continue; // sans effet : l'arrondi du pixel reste le sien
        for (int c = 0; c < 3; ++c) d[c] = mul255(px[c], a);
    }
}

bool fillIsSpecial(BlendMode m)
{
    switch (m) {
    case BlendMode::ColorBurn:
    case BlendMode::LinearBurn:
    case BlendMode::ColorDodge:
    case BlendMode::Add:
    case BlendMode::VividLight:
    case BlendMode::LinearLight:
    case BlendMode::HardMix:
    case BlendMode::Difference: return true;
    default: return false;
    }
}

namespace {

// Le mélange au fond f : la source rapprochée de la couleur neutre du mode ; mélange maximal à part
Rgb mixFill(BlendMode mode, const Rgb& cb, const Rgb& cs, float f)
{
    Rgb b;
    if (mode == BlendMode::HardMix) {
        for (int c = 0; c < 3; ++c) b[c] = std::clamp((cb[c] - f * (1 - cs[c])) / (1 - f), 0.0f, 1.0f);
        return b;
    }
    const float neutral = mode == BlendMode::ColorBurn || mode == BlendMode::LinearBurn       ? 1.0f
                          : mode == BlendMode::VividLight || mode == BlendMode::LinearLight ? 0.5f
                                                                                            : 0.0f;
    Rgb toward;
    for (int c = 0; c < 3; ++c) toward[c] = neutral + (cs[c] - neutral) * f;
    return mixRgb(mode, cb, toward);
}

} // namespace

float textEncode(float v, float gamma) { return std::pow(srgbToLinear(std::max(v, 0.f)), 1 / gamma); }
float textDecode(float v, float gamma) { return linearToSrgb(std::pow(std::max(v, 0.f), gamma)); }

void blendTextRow(uint8_t* d, const uint8_t* s, int n, uint8_t opacity, uint8_t fill, BlendMode mode, int x0, int y, float gamma, const uint8_t* cover)
{
    if (gamma == 1.f && !cover) {
        blendRowFill(d, s, n, opacity, fill, mode, x0, y);
        return;
    }
    const bool other = mode == BlendMode::Dissolve || mode == BlendMode::Behind || mode == BlendMode::Clear, normal = mode == BlendMode::Normal || mode == BlendMode::PassThrough;
    const bool special = fill < 255 && fillIsSpecial(mode);
    if (special && fill == 0) return; // un Fond nul laisse le dessous tel quel (PhotoCraft #10985)
    const float f = special ? fill / 255.f : 1.f, op = opacity / 255.f * (special ? 1.f : fill / 255.f);
    // Les niveaux de 8 bits dans l'espace du mélange : un texte et un fond opaque n'en ont pas d'autres
    thread_local std::array<float, 256> table;
    // Le retour, sans puissance : limit[k], la première valeur du mélange qui s'arrondit au niveau k + 1, et guess le niveau
    // du début de chacune de ses tranches
    thread_local std::array<float, 256> limit;
    thread_local std::array<uint8_t, 4096> guess;
    thread_local float tableGamma = 0;
    if (tableGamma != gamma) {
        for (size_t i = 0; i < table.size(); ++i) table[i] = textEncode(static_cast<float>(i) / 255.f, gamma);
        for (size_t i = 0; i < 255; ++i) limit[i] = textEncode((static_cast<float>(i) + 0.5f) / 255.f, gamma);
        limit[255] = std::numeric_limits<float>::max();
        for (size_t i = 0, k = 0; i < guess.size(); ++i) {
            while (static_cast<float>(i) / static_cast<float>(guess.size()) >= limit[k]) ++k;
            guess[i] = static_cast<uint8_t>(k);
        }
        tableGamma = gamma;
    }
    const auto byteOf = [](float v) {
        uint8_t k = guess[static_cast<size_t>(std::clamp(v, 0.f, 0.9999f) * static_cast<float>(guess.size()))];
        while (v >= limit[k]) ++k;
        return k;
    };
    for (int i = 0; i < n; ++i, d += 4, s += 4) {
        const unsigned a = s[3], m = cover ? cover[i] : 255u;
        if (!a || !m) continue;
        if (normal && a == 255 && m == 255 && op >= 1.f) { // le cœur des lettres
            std::memcpy(d, s, 4);
            continue;
        }
        const float over = static_cast<float>(a * m) / 65025.f * op;
        if (over <= 0) continue;
        // Rien dessous, ou un pixel qui couvre tout : la couleur du texte, sans l'aller-retour
        if (gamma == 1.f || other || d[3] == 0 || (normal && over >= 1.f)) {
            uint8_t px[4];
            for (int c = 0; c < 4; ++c) px[c] = mul255(s[c], m);
            blendRowFill(d, px, 1, opacity, fill, mode, x0 + i, y);
            continue;
        }
        const float ab = d[3] / 255.f, alone = over * f, ao = ab + (1 - ab) * alone;
        const float wb = ab * (1 - over) / ao, wbs = ab * over / ao, ws = (1 - ab) * alone / ao;
        std::array<size_t, 3> level;
        Rgb cs, cb, mixed;
        for (size_t c = 0; c < 3; ++c) {
            level[c] = std::min(255u, (s[c] * 255u + a / 2) / a);
            cs[c] = static_cast<float>(level[c]) / 255.f;
            cb[c] = std::min(1.f, static_cast<float>(d[c]) / static_cast<float>(d[3]));
        }
        if (!normal) mixed = f < 1 ? mixFill(mode, cb, cs, f) : mixRgb8(mode, cb, cs);
        for (size_t c = 0; c < 3; ++c) {
            const float under = d[3] == 255 ? table[d[c]] : textEncode(cb[c], gamma), text = table[level[c]];
            const float v = wb * under + ws * text + wbs * (normal ? text : textEncode(mixed[c], gamma));
            d[c] = d[3] == 255 ? byteOf(v) : toByte(std::min(textDecode(v, gamma), 1.f) * ao);
        }
        d[3] = toByte(ao);
    }
}

void blendRowFill(uint8_t* d, const uint8_t* s, int n, uint8_t opacity, uint8_t fill, BlendMode mode, int x0, int y)
{
    if (fill == 255 || !fillIsSpecial(mode)) {
        blendRow(d, s, n, mul255(opacity, fill), mode, x0, y);
        return;
    }
    if (fill == 0) return; // le dessous tel quel (PhotoCraft #10985)
    const float f = fill / 255.0f, op = opacity / 255.0f;
    for (int i = 0; i < n; ++i, d += 4, s += 4) {
        if (s[3] == 0) continue;
        const float ab = d[3] / 255.0f, sa = s[3] / 255.0f;
        const float over = sa * op, alone = over * f;
        const float ao = ab + (1 - ab) * alone;
        if (ao <= 0) continue;
        Rgb cb, cs;
        for (int c = 0; c < 3; ++c) {
            cb[c] = ab > 0 ? d[c] / 255.0f / ab : 0;
            cs[c] = s[c] / 255.0f / sa;
        }
        const Rgb b = mixFill(mode, cb, cs, f);
        const float wb = ab * (1 - over) / ao, wbs = ab * over / ao, ws = (1 - ab) * alone / ao;
        for (int c = 0; c < 3; ++c) d[c] = toByte((wb * cb[c] + wbs * b[c] + ws * cs[c]) * ao);
        d[3] = toByte(ao);
    }
}

void blendPixelFill(uint8_t* d, const uint8_t* s, float fill, BlendMode mode, bool keepAlpha)
{
    if (s[3] == 0 || fill <= 0 || (keepAlpha && d[3] == 0)) return;
    const float ab = d[3] / 255.0f, over = s[3] / 255.0f;
    Rgb cb, cs;
    for (int c = 0; c < 3; ++c) {
        cb[c] = ab > 0 ? d[c] / 255.0f / ab : 0;
        cs[c] = s[c] / 255.0f / over;
    }
    const Rgb b = mixFill(mode, cb, cs, fill);
    if (keepAlpha) { // la couleur que prend un pixel opaque, sous l'alpha d'origine
        for (int c = 0; c < 3; ++c) d[c] = toByte(((1 - over) * cb[c] + over * b[c]) * ab);
        return;
    }
    const float alone = over * fill, ao = ab + (1 - ab) * alone;
    if (ao <= 0) return;
    const float wb = ab * (1 - over) / ao, wbs = ab * over / ao, ws = (1 - ab) * alone / ao;
    for (int c = 0; c < 3; ++c) d[c] = toByte((wb * cb[c] + wbs * b[c] + ws * cs[c]) * ao);
    d[3] = toByte(ao);
}

} // namespace img

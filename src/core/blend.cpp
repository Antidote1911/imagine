#include "blend.h"

#include <cmath>
#include <cstring>

namespace img {

namespace {

// Fonction de mélange B(cb, cs) sur des couleurs non prémultipliées dans [0, 1].
inline float mix(BlendMode m, float cb, float cs)
{
    switch (m) {
    case BlendMode::Multiply: return cb * cs;
    case BlendMode::Screen: return cb + cs - cb * cs;
    case BlendMode::Overlay: return cb <= 0.5f ? 2 * cb * cs : 1 - 2 * (1 - cb) * (1 - cs);
    case BlendMode::Darken: return std::min(cb, cs);
    case BlendMode::Lighten: return std::max(cb, cs);
    case BlendMode::ColorDodge: return cb <= 0 ? 0 : (cs >= 1 ? 1 : std::min(1.0f, cb / (1 - cs)));
    case BlendMode::ColorBurn: return cb >= 1 ? 1 : (cs <= 0 ? 0 : 1 - std::min(1.0f, (1 - cb) / cs));
    case BlendMode::HardLight: return cs <= 0.5f ? 2 * cb * cs : 1 - 2 * (1 - cb) * (1 - cs);
    case BlendMode::SoftLight: {
        if (cs <= 0.5f) return cb - (1 - 2 * cs) * cb * (1 - cb);
        const float d = cb <= 0.25f ? ((16 * cb - 12) * cb + 4) * cb : std::sqrt(cb);
        return cb + (2 * cs - 1) * (d - cb);
    }
    case BlendMode::Difference: return std::fabs(cb - cs);
    case BlendMode::Exclusion: return cb + cs - 2 * cb * cs;
    case BlendMode::Add: return std::min(1.0f, cb + cs);
    default: return cs;
    }
}

inline uint8_t toByte(float v)
{
    return static_cast<uint8_t>(std::clamp(v * 255.0f + 0.5f, 0.0f, 255.0f));
}

} // namespace

void blendRow(uint8_t* d, const uint8_t* s, int n, uint8_t opacity, BlendMode mode)
{
    if (opacity == 0) return;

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
        for (int c = 0; c < 3; ++c) {
            const float Cs = s[c] / 255.0f * op, Cb = d[c] / 255.0f; // prémultipliées
            const float cs = Cs / as, cb = ab > 0 ? Cb / ab : 0;
            d[c] = toByte(Cs * (1 - ab) + Cb * (1 - as) + as * ab * mix(mode, cb, cs));
        }
        d[3] = toByte(as + ab - as * ab);
    }
}

} // namespace img

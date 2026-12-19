#include "colorrange.h"

#include "adjust.h"
#include "colormanage.h"

#include <algorithm>
#include <cmath>

namespace img {

LabRange LabRange::grow(const std::array<float, 3>& lab) const
{
    LabRange r = *this;
    for (size_t k = 0; k < 3; ++k) {
        r.lo[k] = std::min(r.lo[k], lab[k]);
        r.hi[k] = std::max(r.hi[k], lab[k]);
    }
    return r;
}

LabRange LabRange::subtract(const std::array<float, 3>& lab, float fuzziness) const
{
    const float fz = std::isfinite(fuzziness) ? std::max(fuzziness, 0.0f) : 0.0f;
    LabRange r = *this;
    for (size_t k = 0; k < 3; ++k) {
        const float m = lab[k];
        const float w = k == 0 ? fz / 2.55f : fz * 256.0f / 255.0f / 3.0f;
        const float lo = r.lo[k], hi = r.hi[k];
        if (!std::isfinite(m)) continue;
        if (m > lo && m < hi) { // dedans : le bord le plus proche vient sur la valeur (le haut à égalité)
            if (m - lo < hi - m) r.lo[k] = m;
            else r.hi[k] = m;
            continue;
        }
        const float q = w / 5;
        if (q <= 0) continue;
        const float d = m <= lo ? lo - m : m - hi;
        const float n = std::floor(d / q) + 1;
        if (n > 5) continue;
        if (m <= lo) r.lo[k] = std::min(m + n * q, hi);
        else r.hi[k] = std::max(m - n * q, lo);
    }
    return r;
}

std::array<float, 3> quantizeLab8(const std::array<float, 3>& lab)
{
    return {std::round(lab[0] * 2.55f) / 2.55f, std::round(lab[1]), std::round(lab[2])};
}

float labRangeCoverage8(const std::array<float, 3>& lab, const LabRange& range, float fuzziness)
{
    const auto outside = [](float v, float lo, float hi) { return std::max({lo - v, v - hi, 0.0f}); };
    if (std::isnan(fuzziness) || fuzziness <= 0) {
        const float d = std::max({outside(lab[0], range.lo[0], range.hi[0]) * 2.55f, outside(lab[1], range.lo[1], range.hi[1]),
                                  outside(lab[2], range.lo[2], range.hi[2])});
        return d < 0.5f ? 1.0f : 0.0f;
    }
    // Grille Lab 8 bits : un pas au-dessus de la boîte compte un demi-point de plus, un pas au-dessous un de moins
    const auto ab = [](float v, float lo, float hi) { return v > hi ? v - hi + 0.5f : v < lo ? std::max(lo - v - 0.5f, 0.0f) : 0.0f; };
    const float dl = outside(lab[0], range.lo[0], range.hi[0]) * 2.55f;
    const float da = 3 * ab(lab[1], range.lo[1], range.hi[1]);
    const float db = 3 * ab(lab[2], range.lo[2], range.hi[2]);
    const float t = std::max({dl, da, db}) / (fuzziness * 256.0f / 255.0f);
    const float v = t <= 0.5f ? 1 - 2 * t * t : t < 1 ? 2 * (1 - t) * (1 - t) : 0.0f;
    return std::clamp(std::floor(v * 256), 0.0f, 255.0f) / 255.0f;
}

namespace {

float hueRange(const std::array<float, 3>& rgb, float center)
{
    const float mx = std::max({rgb[0], rgb[1], rgb[2]}), mn = std::min({rgb[0], rgb[1], rgb[2]});
    const float d = mx - mn;
    if (d <= 0) return 0;
    float h;
    if (mx == rgb[0]) h = std::fmod((rgb[1] - rgb[2]) / d + 6.0f, 6.0f);
    else if (mx == rgb[1]) h = (rgb[2] - rgb[0]) / d + 2;
    else h = (rgb[0] - rgb[1]) / d + 4;
    float dh = std::fmod(h * 60 - center + 720.0f, 360.0f);
    dh = std::min(dh, 360 - dh);
    return std::clamp(std::clamp(1 - dh / 60, 0.0f, 1.0f) * d * (2 - mx), 0.0f, 1.0f);
}

float skinTones(const std::array<float, 3>& c, float fuzziness)
{
    constexpr float CB = 104, CR = 158, ALONG = 22, ACROSS = 14;
    const float angle = -40.0f * 3.14159265f / 180.0f, sn = std::sin(angle), cs = std::cos(angle);
    const float ramp = std::max(fuzziness / 100.0f, 1e-3f);
    const float r = c[0] * 255, g = c[1] * 255, b = c[2] * 255;
    const float y = 0.299f * r + 0.587f * g + 0.114f * b;
    const float cb = 128 - 0.168736f * r - 0.331264f * g + 0.5f * b - CB;
    const float cr = 128 + 0.5f * r - 0.418688f * g - 0.081312f * b - CR;
    const float d = std::hypot((cs * cb + sn * cr) / ALONG, (cs * cr - sn * cb) / ACROSS);
    const float chroma = std::clamp(1 - (d - 1) / ramp, 0.0f, 1.0f);
    const float dark = std::clamp((y - 25) / 30, 0.0f, 1.0f);
    const float bright = std::clamp((250 - y) / 20, 0.0f, 1.0f);
    return chroma * dark * bright;
}

float toneRange(const std::array<float, 3>& c, float lo, float hi, float falloff)
{
    const float l = std::clamp(0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2], 0.0f, 1.0f) * 255;
    const float out = l < lo ? lo - l : l > hi ? l - hi : 0;
    return std::clamp(1 - out / std::max(falloff, 1e-3f), 0.0f, 1.0f);
}

} // namespace

float sampledCoverage(const std::array<float, 3>& rgb, float x, float y, const ColorRangeOptions& o)
{
    const float cf[3] = {rgb[0], rgb[1], rgb[2]};
    // La boîte des échantillons sur la grille Lab 8 bits, comme les pixels
    const LabRange range{quantizeLab8(o.range.lo), quantizeLab8(o.range.hi)};
    float k = labRangeCoverage8(quantizeLab8(srgbToLab(cf)), range, o.fuzziness);
    if (o.localized && k > 0 && !o.at.empty()) {
        float near = 0;
        for (const auto& s : o.at)
            near = std::max(near, std::clamp(1 - std::hypot(x - s[0], y - s[1]) / std::max(*o.localized, 1.0f), 0.0f, 1.0f));
        k *= near;
    }
    return k;
}

std::vector<uint8_t> colorRange(const uint8_t* rgba, int width, int height, std::ptrdiff_t stride, const ColorRangeOptions& o)
{
    std::vector<uint8_t> out(static_cast<size_t>(width) * static_cast<size_t>(height));
    const auto& t = o.tones;
    const auto [low, high] = std::minmax(t.midLow, t.midHigh);
    const float falloff = std::clamp(t.fuzziness, 0, 100) / 100.0f * 255;
    // Sur un aplat, une seule conversion aller-retour par le profil d'épreuve suffit.
    std::array<float, 3> previous{-1, -1, -1};
    float outside = 0;
    for (int y = 0; y < height; ++y) {
        const uint8_t* row = rgba + y * stride;
        for (int x = 0; x < width; ++x) {
            const uint8_t* p = row + static_cast<size_t>(x) * 4;
            float k = 0;
            if (p[3]) {
                const std::array<float, 3> c{p[0] / static_cast<float>(p[3]), p[1] / static_cast<float>(p[3]), p[2] / static_cast<float>(p[3])};
                switch (o.select) {
                case RangeSelect::Sampled: k = sampledCoverage(c, static_cast<float>(x), static_cast<float>(y), o); break;
                case RangeSelect::Reds: k = hueRange(c, 0); break;
                case RangeSelect::Yellows: k = hueRange(c, 60); break;
                case RangeSelect::Greens: k = hueRange(c, 120); break;
                case RangeSelect::Cyans: k = hueRange(c, 180); break;
                case RangeSelect::Blues: k = hueRange(c, 240); break;
                case RangeSelect::Magentas: k = hueRange(c, 300); break;
                case RangeSelect::Highlights: k = toneRange(c, t.highlights, 255, falloff); break;
                case RangeSelect::Midtones: k = toneRange(c, low, high, falloff); break;
                case RangeSelect::Shadows: k = toneRange(c, 0, t.shadows, falloff); break;
                case RangeSelect::OutOfGamut:
                    if (c != previous) {
                        outside = o.gamutDelta && o.gamutDelta(c) > kGamutThreshold ? 1.f : 0.f;
                        previous = c;
                    }
                    k = outside;
                    break;
                case RangeSelect::SkinTones: k = skinTones(c, std::min(o.fuzziness, 200.0f)); break;
                }
            }
            if (o.invert) k = 1 - k;
            out[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)] = static_cast<uint8_t>(std::lround(std::clamp(k, 0.0f, 1.0f) * 255));
        }
    }
    return out;
}

} // namespace img

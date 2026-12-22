#include "brushtexture.h"

#include "brush.h"
#include "pattern.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <numbers>

namespace img {

float maskCombine(MaskMode mode, float v, float t, float d)
{
    if (!(v > 0)) return 0;
    const auto toward = [&](float b) { return v + (b - v) * d; };
    float r = v;
    switch (mode) {
    case MaskMode::Multiply: r = v * (1 - d + d * t); break;
    case MaskMode::Subtract: r = std::max(v - d * (1 - t), 0.0f); break;
    case MaskMode::Darken: r = std::min(v, 1 - d + d * t); break;
    case MaskMode::Overlay: r = toward(v < 0.5f ? 2 * v * t : 1 - 2 * (1 - v) * (1 - t)); break;
    case MaskMode::ColorDodge: r = toward(std::min(v / std::max(1 - t, 1e-3f), 1.0f)); break;
    case MaskMode::ColorBurn: r = toward(1 - std::min((1 - v) / std::max(t, 1e-3f), 1.0f)); break;
    case MaskMode::LinearBurn: r = toward(std::max(v + t - 1, 0.0f)); break;
    case MaskMode::HardMix: r = toward(v + t > 1 ? 1.0f : 0.0f); break;
    case MaskMode::LinearHeight: r = v * std::clamp((t - (1 - d * v)) * 4 + 0.5f, 0.0f, 1.0f); break;
    case MaskMode::Height: r = t >= 1 - d * v ? v : 0.0f; break;
    }
    return std::clamp(r, 0.0f, 1.0f);
}

float dualCombine(MaskMode mode, float v, float t)
{
    if (!(v > 0)) return 0;
    // Un pixel plein de la pointe principale reste plein, même où la seconde manque
    if (mode == MaskMode::HardMix) return v + t >= 1 ? 1.0f : 0.0f;
    if (mode == MaskMode::LinearHeight) return std::clamp(std::min(2 * v, 1.0f) - t * (1 - t) * std::sqrt(std::max(1 - v, 0.0f)), 0.0f, 1.0f);
    return maskCombine(mode, v, t, 1);
}

float textureCombine(MaskMode mode, float v, float t, float d, bool plainTip)
{
    if (!(v > 0)) return 0;
    // Hauteurs : la peinture s'enfonce dans le relief du motif de 12 fois la profondeur, par pas d'un 255e
    const auto reach = [&] { return 12 * std::round(d * 255) / 255 * v; };
    float r = v;
    switch (mode) {
    case MaskMode::Subtract: r = v - d * t; break;
    case MaskMode::ColorDodge: r = v / std::max(1 - d * (plainTip ? t : t * (1 - (1 - v) / 32)), 1e-3f); break;
    case MaskMode::ColorBurn: r = 1 - (1 - v) / std::max(1 - d + d * t, 1e-3f); break;
    case MaskMode::Height: r = reach() - t; break;
    case MaskMode::LinearHeight: {
        const float h = reach();
        r = h < 1 ? h * (1 - t) : h - t;
        break;
    }
    case MaskMode::HardMix: {
        constexpr float kNearBlack = 1 / 255.0f, kDarkestMeasured = 64 / 255.0f;
        if (plainTip || v >= 1 || t <= kNearBlack) return maskCombine(mode, v, t, d);
        // Pente mesurée ; elle se resserre autour du seuil quand le motif approche du noir
        const float mixed = t < kDarkestMeasured ? 1 - t + 4 * (v - (1 - t)) / ((t - kNearBlack) / (kDarkestMeasured - kNearBlack)) : 4 * v - 3 * (1 - t);
        r = v + (std::clamp(mixed, 0.0f, 1.0f) - v) * d;
        break;
    }
    default: return maskCombine(mode, v, t, d);
    }
    return std::isfinite(r) ? std::clamp(r, 0.0f, 1.0f) : 0.0f;
}

float textureLevel(float v, float brightness, float contrast, bool invert)
{
    const float b = std::isfinite(brightness) ? std::clamp(brightness, -1.0f, 1.0f) * (150.0f / 255) : 0.0f;
    const float c = std::isfinite(contrast) ? std::clamp(contrast, -1.0f, 1.0f) : 0.0f;
    float x = c >= 0 ? (v + b - 0.5f) / std::max(1 - c, 1e-4f) + 0.5f : (v - 0.5f) * (1 + c / 2) + 0.5f + b;
    x = std::isfinite(x) ? std::clamp(x, 0.0f, 1.0f) : 0.5f;
    return invert ? 1 - x : x;
}

namespace {

float smooth(float t) { return t * t * (3 - 2 * t); }

// Bruit de valeurs, périodique sur period mailles
float valueNoise(float x, float y, int period, uint64_t salt)
{
    const float x0 = std::floor(x), y0 = std::floor(y), tx = smooth(x - x0), ty = smooth(y - y0);
    const int xi = static_cast<int>(x0), yi = static_cast<int>(y0);
    const auto h = [&](int i, int j) { return brushNoise(((i % period) + period) % period, ((j % period) + period) % period, salt); };
    const float a = h(xi, yi) + (h(xi + 1, yi) - h(xi, yi)) * tx;
    const float b = h(xi, yi + 1) + (h(xi + 1, yi + 1) - h(xi, yi + 1)) * tx;
    return a + (b - a) * ty;
}

float fractal(float x, float y, float size, int cells, int octaves, uint64_t salt)
{
    float sum = 0, amp = 1, norm = 0;
    for (int o = 0; o < octaves; ++o, cells *= 2, amp *= 0.5f) {
        const auto c = static_cast<float>(cells);
        sum += valueNoise(x / size * c, y / size * c, cells, salt + static_cast<uint64_t>(o) * 7919) * amp;
        norm += amp;
    }
    return sum / norm;
}

} // namespace

std::vector<float> proceduralPattern(BrushPatternStyle style, int size, uint32_t seed)
{
    const int n = std::clamp(size, 8, 1024);
    const auto s = static_cast<float>(n);
    const uint64_t salt = static_cast<uint64_t>(seed) * 0x0100000001B3ull + 17;
    const auto fract = [](float v) { return v - std::trunc(v); };
    const auto unit = [](float v) { return std::clamp(v, 0.0f, 1.0f); };
    std::vector<float> out(static_cast<size_t>(n) * static_cast<size_t>(n));
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            const float fx = static_cast<float>(x) + 0.5f, fy = static_cast<float>(y) + 0.5f;
            float v = 0;
            switch (style) {
            case BrushPatternStyle::Noise: v = fractal(fx, fy, s, 8, 4, salt); break;
            case BrushPatternStyle::Paper:
                v = unit((fractal(fx, fy, s, 16, 4, salt) - 0.5f) * 2.2f + 0.5f + (brushNoise(x, y, salt ^ 0x55) - 0.5f) * 0.35f);
                break;
            case BrushPatternStyle::Canvas: {
                // Tissage : des fils tous les 8 pixels, dessus et dessous en alternance
                constexpr float kPeriod = 8;
                const int cx = static_cast<int>(std::floor(fx / kPeriod)), cy = static_cast<int>(std::floor(fy / kPeriod));
                const float along = (cx + cy) % 2 == 0 ? fract(fx / kPeriod) : fract(fy / kPeriod);
                v = unit(0.25f + 0.65f * std::sin(std::numbers::pi_v<float> * along) + (brushNoise(x, y, salt) - 0.5f) * 0.15f);
                break;
            }
            case BrushPatternStyle::Dots: {
                const float u = fract(fx / 8) - 0.5f, w = fract(fy / 8) - 0.5f;
                v = 1 - smooth(unit((0.35f - std::sqrt(u * u + w * w)) / 0.1f + 0.5f));
                break;
            }
            case BrushPatternStyle::Wash: {
                // Flaques, auréoles au bord plus foncé, grain du papier et granulation
                const float pool = fractal(fx, fy, s, 6, 3, salt) - 0.5f;
                const float g1 = fractal(fx + 0.37f * s, fy + 0.61f * s, s, 8, 4, salt ^ 0x5A);
                const float g2 = fractal(fx + 0.71f * s, fy + 0.23f * s, s, 20, 3, salt ^ 0xA5);
                const float big = smooth(unit((g1 - 0.5f) / 0.16f)), bigRim = unit(1 - std::abs((g1 - 0.5f) / 0.03f));
                const float little = smooth(unit((g2 - 0.55f) / 0.12f)), littleRim = unit(1 - std::abs((g2 - 0.55f) / 0.03f));
                const float tooth = fractal(fx, fy, s, 48, 2, salt ^ 0x33) - 0.5f, grain = brushNoise(x, y, salt ^ 0x55) - 0.5f;
                const float speck = brushNoise(x, y, salt ^ 0x77) < 0.05f ? 0.15f : 0.0f;
                v = unit(0.74f + pool * 0.16f - big * 0.18f + bigRim * 0.06f - little * 0.12f + littleRim * 0.05f + tooth * 0.12f + grain * 0.1f + speck);
                break;
            }
            }
            out[static_cast<size_t>(y) * static_cast<size_t>(n) + static_cast<size_t>(x)] = v;
        }
    return out;
}

namespace {

// Les derniers motifs calculés, gardés d'un trait à l'autre : 16 Mio au plus
std::shared_ptr<const std::vector<float>> cachedPattern(BrushPatternStyle style, int size, uint32_t seed)
{
    struct Entry {
        BrushPatternStyle style;
        int size;
        uint32_t seed;
        std::shared_ptr<const std::vector<float>> values;
    };
    static std::mutex lock;
    static std::vector<Entry> entries; // le plus ancien usage d'abord
    size = std::clamp(size, 8, 1024);
    {
        const std::lock_guard hold(lock);
        for (auto it = entries.begin(); it != entries.end(); ++it)
            if (it->style == style && it->size == size && it->seed == seed) {
                std::rotate(it, it + 1, entries.end());
                return entries.back().values;
            }
    }
    auto values = std::make_shared<const std::vector<float>>(proceduralPattern(style, size, seed));
    const std::lock_guard hold(lock);
    entries.push_back({style, size, seed, values});
    if (entries.size() > 4) entries.erase(entries.begin());
    return values;
}

} // namespace

BrushPattern brushPatternFrom(const Pattern& pattern)
{
    BrushPattern out;
    if (!pattern.valid()) return out;
    constexpr float kSide = 256;
    const float step = std::max(static_cast<float>(std::max(pattern.width, pattern.height)) / kSide, 1.0f);
    auto tile = std::make_shared<BrushTip>();
    tile->width = std::max(1, static_cast<int>(static_cast<float>(pattern.width) / step));
    tile->height = std::max(1, static_cast<int>(static_cast<float>(pattern.height) / step));
    tile->data.reserve(static_cast<size_t>(tile->width) * static_cast<size_t>(tile->height));
    for (int y = 0; y < tile->height; ++y)
        for (int x = 0; x < tile->width; ++x) {
            const int sx = std::min(static_cast<int>(static_cast<float>(x) * step), pattern.width - 1), sy = std::min(static_cast<int>(static_cast<float>(y) * step), pattern.height - 1);
            const Rgba8 p = pattern.at(sx, sy);
            // Alpha droit : un pixel transparent garde le noir
            const float luminance = p.a ? (0.2126f * p.r + 0.7152f * p.g + 0.0722f * p.b) / p.a : 0.0f;
            tile->data.push_back(static_cast<uint16_t>(std::clamp(luminance, 0.0f, 1.0f) * 65535 + 0.5f));
        }
    out.tile = std::move(tile);
    out.id = pattern.id;
    out.name = pattern.name;
    return out;
}

TextureImage::TextureImage(const BrushPattern& pattern, float scale, float brightness, float contrast, bool invert) : scale_(std::max(scale, 0.01f))
{
    if (pattern.tile) {
        if (!pattern.tile->valid()) return;
        w_ = pattern.tile->width;
        h_ = pattern.tile->height;
        data_.resize(pattern.tile->data.size());
        std::transform(pattern.tile->data.begin(), pattern.tile->data.end(), data_.begin(), [](uint16_t v) { return static_cast<float>(v) / 65535; });
    } else {
        w_ = h_ = std::clamp(pattern.size, 8, 1024);
        data_ = *cachedPattern(pattern.style, w_, pattern.seed);
    }
    for (float& v : data_) v = textureLevel(v, brightness, contrast, invert);
}

} // namespace img

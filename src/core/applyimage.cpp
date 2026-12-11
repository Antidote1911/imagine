#include "applyimage.h"

#include <algorithm>
#include <cmath>

namespace img {

std::array<float, 3> applyBlend(const ApplyBlend& b, const std::array<float, 3>& base, const std::array<float, 3>& top)
{
    std::array<float, 3> out{};
    if (b.kind == ApplyBlend::Kind::Mode) {
        out = blendColors(b.mode, base, top);
    } else {
        const float sign = b.kind == ApplyBlend::Kind::Add ? 1.0f : -1.0f;
        for (size_t c = 0; c < 3; ++c) out[c] = (base[c] + sign * top[c]) / std::clamp(b.scale, 1.0f, 2.0f) + std::clamp(b.offset, -255.0f, 255.0f) / 255.0f;
    }
    for (float& v : out) v = std::clamp(v, 0.0f, 1.0f);
    return out;
}

float grayOf(const std::array<float, 3>& rgb)
{
    const auto lin = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    const float y = 0.2225f * lin(rgb[0]) + 0.7169f * lin(rgb[1]) + 0.0606f * lin(rgb[2]);
    return std::clamp(std::pow(std::max(y, 0.0f), 1 / 2.2f), 0.0f, 1.0f);
}

std::vector<float> calculations(const std::vector<float>& s1, const std::vector<float>& s2, const ApplyBlend& b, float opacity)
{
    std::vector<float> out(s2.size());
    for (size_t i = 0; i < out.size() && i < s1.size(); ++i) {
        // Une seule couche : Couleur plus foncée et plus claire valent Obscurcir et Eclaircir
        ApplyBlend one = b;
        if (one.kind == ApplyBlend::Kind::Mode && one.mode == BlendMode::DarkerColor) one.mode = BlendMode::Darken;
        if (one.kind == ApplyBlend::Kind::Mode && one.mode == BlendMode::LighterColor) one.mode = BlendMode::Lighten;
        const float base = s2[i], top = s1[i];
        const float mixed = applyBlend(one, {base, base, base}, {top, top, top})[0];
        out[i] = std::clamp(base + (mixed - base) * opacity, 0.0f, 1.0f);
    }
    return out;
}

Rect applyImage(Plane& layer, const Rect& area, const Mask& selection, const std::vector<std::array<float, 3>>& source, int width,
                const ApplyBlend& b, float opacity, bool preserve)
{
    if (area.empty() || width <= 0) return {};
    const bool masked = !selection.empty();
    std::vector<uint8_t> row(static_cast<size_t>(area.w) * 4);
    for (int y = area.y; y < area.y + area.h; ++y) {
        layer.pixels.readRect({area.x - layer.x, y - layer.y, area.w, 1}, row.data(), static_cast<std::ptrdiff_t>(row.size()));
        for (int x = 0; x < area.w; ++x) {
            const int dx = area.x + x;
            const float w = opacity * (masked ? selection.at(dx, y) / 255.0f : 1.0f);
            uint8_t* p = row.data() + static_cast<size_t>(x) * 4;
            const float baseA = p[3] / 255.0f;
            if (w <= 0 || (preserve && baseA <= 0)) continue;
            const std::array<float, 3> top = source[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(dx)];
            std::array<float, 3> base{};
            for (size_t c = 0; c < 3; ++c) base[c] = baseA > 0 ? p[c] / 255.0f / baseA : 0;
            const std::array<float, 3> mixed = applyBlend(b, base, top);
            const float outA = preserve ? baseA : w + baseA * (1 - w);
            for (size_t c = 0; c < 3; ++c) {
                float v;
                if (preserve) {
                    v = base[c] + (mixed[c] - base[c]) * w;
                } else {
                    const float blended = top[c] + (mixed[c] - top[c]) * baseA;
                    v = outA > 0 ? (w * blended + baseA * (1 - w) * base[c]) / outA : 0;
                }
                p[c] = static_cast<uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * outA * 255.0f));
            }
            p[3] = static_cast<uint8_t>(std::lround(outA * 255.0f));
        }
        layer.pixels.writeRect({area.x - layer.x, y - layer.y, area.w, 1}, row.data(), static_cast<std::ptrdiff_t>(row.size()));
    }
    return area;
}

} // namespace img

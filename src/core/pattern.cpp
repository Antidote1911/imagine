#include "pattern.h"

#include "layermask.h"
#include "translate.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace img {

Rgba8 Pattern::at(int x, int y) const
{
    if (!valid()) return {};
    const int px = ((x % width) + width) % width, py = ((y % height) + height) % height;
    const uint8_t* p = &rgba[(static_cast<size_t>(py) * width + px) * 4];
    return {p[0], p[1], p[2], p[3]};
}

namespace {

float hash01(uint32_t x, uint32_t y, uint32_t seed)
{
    uint32_t h = x * 0x8da6b343u ^ y * 0xd8163841u ^ seed * 0xcb1ab31fu;
    h ^= h >> 13;
    h *= 0x5bd1e995u;
    h ^= h >> 15;
    return static_cast<float>(h & 0xffff) / 65535.0f;
}

Pattern procedural(std::string name, int w, int h, const std::function<std::array<float, 3>(uint32_t, uint32_t)>& f)
{
    Pattern p{std::move(name), w, h, std::vector<uint8_t>(static_cast<size_t>(w) * h * 4)};
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const auto c = f(static_cast<uint32_t>(x), static_cast<uint32_t>(y));
            uint8_t* o = &p.rgba[(static_cast<size_t>(y) * w + x) * 4];
            for (int k = 0; k < 3; ++k) o[k] = static_cast<uint8_t>(std::lround(std::clamp(c[static_cast<size_t>(k)], 0.0f, 1.0f) * 255.0f));
            o[3] = 255;
        }
    return p;
}

std::array<float, 3> g(float v) { return {v, v, v}; }

} // namespace

std::vector<PatternGroup> builtinPatterns()
{
    std::vector<Pattern> geometric = {
        procedural(img::translate("core", "Damier"), 16, 16, [](uint32_t x, uint32_t y) { return g((x / 8 + y / 8) % 2 == 0 ? 0.8f : 1.0f); }),
        procedural(img::translate("core", "Lignes diagonales"), 8, 8, [](uint32_t x, uint32_t y) { return g((x + y) % 8 < 2 ? 0.2f : 1.0f); }),
        procedural(img::translate("core", "Points"), 12, 12, [](uint32_t x, uint32_t y) {
            const float dx = static_cast<float>(x) + 0.5f - 6, dy = static_cast<float>(y) + 0.5f - 6;
            return g(std::clamp(std::sqrt(dx * dx + dy * dy) - 3.0f, 0.0f, 1.0f));
        }),
        procedural(img::translate("core", "Grille"), 16, 16, [](uint32_t x, uint32_t y) { return g(x == 0 || y == 0 ? 0.55f : 1.0f); }),
    };
    std::vector<Pattern> textures = {
        procedural(img::translate("core", "Briques"), 32, 16, [](uint32_t x, uint32_t y) -> std::array<float, 3> {
            const uint32_t row = y / 8;
            const uint32_t xo = (x + (row % 2 == 1 ? 8 : 0)) % 16;
            const bool mortar = y % 8 == 7 || xo == 15;
            const float n = hash01(x, y, 7) * 0.08f;
            if (mortar) return {0.78f + n, 0.76f + n, 0.72f + n};
            return {0.62f + n, 0.27f + n * 0.5f, 0.2f};
        }),
        procedural(img::translate("core", "Tissage"), 16, 16, [](uint32_t x, uint32_t y) -> std::array<float, 3> {
            const bool over = ((x / 4) + (y / 4)) % 2 == 0;
            const float t = over ? static_cast<float>(y % 4) / 3.0f : static_cast<float>(x % 4) / 3.0f;
            const float v = 0.55f + 0.35f * (1.0f - std::abs(2.0f * t - 1.0f));
            return {v, v * 0.92f, v * 0.8f};
        }),
        procedural(img::translate("core", "Grain de papier"), 64, 64, [](uint32_t x, uint32_t y) {
            // Deux octaves de bruit de valeurs lissé (se raccorde à 64 px)
            const auto oct = [x, y](uint32_t cell, uint32_t seed) {
                const uint32_t cx = x / cell, cy = y / cell, n = 64 / cell;
                const float fx = static_cast<float>(x % cell) / static_cast<float>(cell), fy = static_cast<float>(y % cell) / static_cast<float>(cell);
                const auto v = [n, seed](uint32_t i, uint32_t j) { return hash01(i % n, j % n, seed); };
                const auto s = [](float t) { return t * t * (3 - 2 * t); };
                const float sx = s(fx), sy = s(fy);
                const float a = v(cx, cy) + (v(cx + 1, cy) - v(cx, cy)) * sx;
                const float b = v(cx, cy + 1) + (v(cx + 1, cy + 1) - v(cx, cy + 1)) * sx;
                return a + (b - a) * sy;
            };
            return g(0.78f + 0.14f * oct(8, 1) + 0.08f * oct(2, 2));
        }),
    };
    return {{img::translate("core", "Géométriques"), std::move(geometric)}, {img::translate("core", "Textures"), std::move(textures)}};
}

Rect fillPattern(Plane& layer, Rect area, const Pattern& pattern, const Mask& selection, const FillOptions& options, bool gray)
{
    if (!pattern.valid()) return {};
    return paintRows(layer, area, selection, options, [&](int y, int x, int n, uint8_t* out) {
        for (int i = 0; i < n; ++i, out += 4) {
            Rgba8 c = pattern.at(x + i, y);
            if (gray) {
                // Masque : gris de la couleur droite, opaque
                const auto un = [&c](uint8_t v) { return c.a ? static_cast<uint8_t>(std::min(255, (v * 255 + c.a / 2) / c.a)) : uint8_t(0); };
                c = maskGray({un(c.r), un(c.g), un(c.b), 255});
            }
            out[0] = c.r;
            out[1] = c.g;
            out[2] = c.b;
            out[3] = c.a;
        }
    });
}

} // namespace img

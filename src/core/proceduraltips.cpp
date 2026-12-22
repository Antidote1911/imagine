#include "proceduraltips.h"

#include "brush.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace img::tips {

namespace {

constexpr float kPi = std::numbers::pi_v<float>;

float unit(float v) { return std::clamp(v, 0.0f, 1.0f); }

// f(x, y) : quantité de peinture au pixel (x, y)
template<class F> Tip draw(int n, F f)
{
    auto tip = std::make_shared<BrushTip>();
    tip->width = tip->height = n;
    tip->data.reserve(static_cast<size_t>(n) * static_cast<size_t>(n));
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) tip->data.push_back(static_cast<uint16_t>(unit(f(x, y)) * 65535 + 0.5f));
    return tip;
}

// f(dx, dy) : écart du milieu du pixel au centre
template<class F> Tip drawCentred(int n, F f)
{
    const float c = static_cast<float>(n) / 2;
    return draw(n, [&](int x, int y) { return f(static_cast<float>(x) + 0.5f - c, static_cast<float>(y) + 0.5f - c); });
}

struct Drop {
    float x, y, r;
};

float farthest(const std::vector<Drop>& drops, int x, int y)
{
    float best = 0;
    for (const Drop& d : drops) best = std::max(best, unit(d.r + 0.5f - std::hypot(static_cast<float>(x) + 0.5f - d.x, static_cast<float>(y) + 0.5f - d.y)));
    return best;
}

} // namespace

Tip chalk(int n, uint32_t seed)
{
    const uint64_t salt = uint64_t{seed} + 101;
    const float c = static_cast<float>(n) / 2;
    return draw(n, [&](int x, int y) {
        const float dx = static_cast<float>(x) + 0.5f - c, dy = static_cast<float>(y) + 0.5f - c;
        const float edge = 0.8f + 0.15f * valueNoise((std::atan2(dy, dx) + kPi) * 3, 0.5f, 19, salt);
        const float grain = brushNoise(x, y, salt);
        return unit((edge - std::hypot(dx, dy) / c) * 8) * (grain < 0.2f ? 0.2f : 0.7f + 0.3f * grain);
    });
}

Tip spatter(int n, uint32_t seed, int drops)
{
    const uint64_t salt = uint64_t{seed} + 202;
    const auto s = static_cast<float>(n);
    std::vector<Drop> blobs;
    for (int i = 0; i < drops; ++i) {
        const float a = brushNoise(i, 0, salt) * 2 * kPi, d = std::sqrt(brushNoise(i, 1, salt)) * 0.38f * s, r = brushNoise(i, 2, salt);
        blobs.push_back({s / 2 + std::cos(a) * d, s / 2 + std::sin(a) * d, (0.03f + 0.09f * r * r) * s});
    }
    return draw(n, [&](int x, int y) { return farthest(blobs, x, y); });
}

Tip wetBlot(int n, uint32_t seed, float band)
{
    const uint64_t salt = uint64_t{seed} + 1111;
    const float c = static_cast<float>(n) / 2;
    return drawCentred(n, [&](float dx, float dy) {
        const float a = (std::atan2(dy, dx) + kPi) / (2 * kPi);
        const float edge = 0.9f + 0.03f * valueNoise(a * 4, 0.5f, 4, salt) + 0.03f * valueNoise(a * 53, 0.5f, 53, salt ^ 0x3C);
        const float inside = (edge - std::hypot(dx, dy) / c) * c;
        return unit(inside + 0.5f) * (inside < band * c ? 0.2f : 0.6f);
    });
}

Tip raggedDisc(int n, uint32_t seed)
{
    const uint64_t salt = uint64_t{seed} + 1313;
    const float c = static_cast<float>(n) / 2;
    return drawCentred(n, [&](float dx, float dy) {
        const float a = (std::atan2(dy, dx) + kPi) / (2 * kPi);
        const float edge = 0.76f + 0.16f * valueNoise(a * 3, 0.5f, 3, salt) + 0.06f * valueNoise(a * 41, 0.5f, 41, salt ^ 0x3C);
        return (edge - std::hypot(dx, dy) / c) * c + 0.5f;
    });
}

Tip salt(int n, uint32_t seed, int grains)
{
    const uint64_t salt = uint64_t{seed} + 909;
    const auto s = static_cast<float>(n);
    struct Crystal {
        float x, y, r, cs, sn, strength, length;
    };
    std::vector<Crystal> crystals;
    for (int i = 0; i < grains; ++i) {
        const float a = brushNoise(i, 0, salt) * 2 * kPi, d = std::sqrt(brushNoise(i, 1, salt)) * 0.42f * s, r = brushNoise(i, 2, salt);
        const float turn = brushNoise(i, 3, salt) * kPi;
        crystals.push_back({s / 2 + std::cos(a) * d, s / 2 + std::sin(a) * d, (0.012f + 0.05f * r * r * r) * s, std::cos(turn), std::sin(turn),
                            0.4f + 0.6f * brushNoise(i, 4, salt), 1 + 0.5f * brushNoise(i, 5, salt)});
    }
    return draw(n, [&](int x, int y) {
        float best = 0;
        for (const Crystal& k : crystals) {
            const float dx = static_cast<float>(x) + 0.5f - k.x, dy = static_cast<float>(y) + 0.5f - k.y;
            const float u = (dx * k.cs + dy * k.sn) / k.length, v = dy * k.cs - dx * k.sn, round = std::hypot(u, v);
            // Entre un disque et un carré tourné, dans une auréole légère
            const float d = std::max(std::abs(u), std::abs(v)) * 0.5f + round * 0.5f;
            best = std::max({best, k.strength * unit(k.r + 0.5f - d), 0.08f * k.strength * unit(1 - round / (k.r * 2 + 1.5f))});
        }
        return best;
    });
}

Tip bristle(int n, uint32_t seed)
{
    const uint64_t salt = uint64_t{seed} + 303;
    const float c = static_cast<float>(n) / 2;
    return draw(n, [&](int x, int y) {
        const float dx = (static_cast<float>(x) + 0.5f - c) / c, dy = (static_cast<float>(y) + 0.5f - c) / c;
        const float r2 = dx * dx + dy * dy * 1.8f * 1.8f;
        if (r2 > 1) return 0.0f;
        const float hair = brushNoise(0, static_cast<int>(static_cast<float>(y) / 1.5f), salt);
        return (hair < 0.25f ? 0.0f : 0.5f + 0.5f * hair) * (1 - r2 * r2);
    });
}

Tip charcoal(int n, uint32_t seed)
{
    const uint64_t salt = uint64_t{seed} + 404;
    const float c = static_cast<float>(n) / 2;
    return draw(n, [&](int x, int y) {
        const auto px = static_cast<float>(x), py = static_cast<float>(y);
        const float dx = (px + 0.5f - c) / c, dy = (py + 0.5f - c) / c, r = std::hypot(dx, dy * 1.6f);
        const float edge = 0.85f + 0.15f * valueNoise(dx * 6 + 9, dy * 6 + 9, 64, salt);
        // Traînées : la densité de chaque ligne varie en largeur, avec du grain
        const float row = brushNoise(0, y, salt), along = valueNoise(px / 6, py / 1.5f, 1 << 12, salt ^ 0x77);
        const float grit = brushNoise(x, y, salt ^ 0x13) < 0.15f ? 0.2f : 1.0f;
        return (0.35f + 0.65f * row) * (0.4f + 0.6f * along) * grit * unit((edge - r) * 6);
    });
}

Tip leaf(int n)
{
    const float c = static_cast<float>(n) / 2;
    return drawCentred(n, [&](float dx, float dy) {
        const float u = dx / c, v = std::abs(dy) / c, t = unit((u + 1) / 2);
        const float half = 0.42f * std::sin(kPi * t) * (1 - 0.25f * t); // demi-largeur de la feuille
        const float rib = 1 - 0.45f * (1 - unit(v * c / 1.2f));
        const float vein = u * 7 - v * 5;
        const float veins = 1 - 0.2f * (1 - unit(std::abs(vein - std::trunc(vein) - 0.5f) * 8));
        return std::max(unit((half - v) * c) * rib * veins, u < -0.75f && v * c < 0.9f ? 1.0f : 0.0f);
    });
}

Tip grass(int n, uint32_t seed, int count)
{
    const uint64_t salt = uint64_t{seed} + 505;
    const auto s = static_cast<float>(n);
    struct Blade {
        float base, height, lean, width;
    };
    std::vector<Blade> blades;
    for (int i = 0; i < count; ++i)
        blades.push_back({(0.3f + 0.4f * brushNoise(i, 0, salt)) * s, (0.55f + 0.42f * brushNoise(i, 1, salt)) * s, (brushNoise(i, 2, salt) - 0.5f) * 0.9f,
                          (0.025f + 0.025f * brushNoise(i, 3, salt)) * s});
    return draw(n, [&](int x, int y) {
        const float px = static_cast<float>(x) + 0.5f, up = s - static_cast<float>(y) - 0.5f;
        float best = 0;
        for (const Blade& b : blades) {
            if (up > b.height) continue;
            const float t = up / b.height;
            best = std::max(best, unit(b.width * (1 - t) + 0.3f - std::abs(px - b.base - b.lean * b.height * t * t)));
        }
        return best;
    });
}

Tip sponge(int n, uint32_t seed)
{
    const uint64_t salt = uint64_t{seed} + 606;
    const float c = static_cast<float>(n) / 2;
    return draw(n, [&](int x, int y) {
        const float dx = static_cast<float>(x) + 0.5f - c, dy = static_cast<float>(y) + 0.5f - c;
        const float edge = 0.78f + 0.2f * valueNoise((std::atan2(dy, dx) + kPi) * 2.5f, 0.5f, 16, salt);
        const float pores = fractalNoise(static_cast<float>(x), static_cast<float>(y), static_cast<float>(n), 6, 3, salt);
        return unit((edge - std::hypot(dx, dy) / c) * 6) * unit((pores - 0.42f) * 6);
    });
}

Tip star(int n)
{
    const float c = static_cast<float>(n) / 2;
    return drawCentred(n, [&](float dx, float dy) {
        const float u = std::abs(dx) / c, v = std::abs(dy) / c;
        const auto ray = [](float a, float b) { return std::max((1 - a) * (1 - std::min(b / (0.08f * (1 - a) + 0.005f), 1.0f)), 0.0f); };
        const float glow = std::max(1 - std::hypot(u, v) * 2.5f, 0.0f);
        return std::max({ray(u, v), ray(v, u), glow * glow});
    });
}

Tip rake(int n, uint32_t seed, int bristles)
{
    const uint64_t salt = uint64_t{seed} + 707;
    const float s = static_cast<float>(n), step = s / static_cast<float>(bristles);
    std::vector<Drop> dots;
    for (int i = 0; i < bristles; ++i)
        dots.push_back({step * (static_cast<float>(i) + 0.5f), s / 2 + (brushNoise(i, 0, salt) - 0.5f) * s * 0.08f, step * (0.22f + 0.18f * brushNoise(i, 1, salt))});
    return draw(n, [&](int x, int y) { return farthest(dots, x, y) * 0.9f; });
}

} // namespace img::tips

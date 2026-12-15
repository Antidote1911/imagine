#include "pattern.h"

#include "layermask.h"
#include "translate.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <functional>
#include <numbers>

namespace img {

Rgba8 Pattern::at(int x, int y) const
{
    if (!valid()) return {};
    const int px = ((x % width) + width) % width, py = ((y % height) + height) % height;
    const uint8_t* p = &rgba[(static_cast<size_t>(py) * width + px) * 4];
    return {p[0], p[1], p[2], p[3]};
}

double patternStrokeOrigin(double first, int edge)
{
    if (edge <= 0) return 0;
    const double m = std::fmod(edge / 2 + 1 - first, static_cast<double>(edge));
    return m < 0 ? m + edge : m;
}

PatternSampler::PatternSampler(Pattern pattern, const PatternPlacement& place)
    : pattern_(std::move(pattern)), tile_(pattern_.rgba, pattern_.width, pattern_.height, pattern_.valid() ? place.scale : 1, place.angle), place_(place)
{
    exact_ = place_.angle == 0 && place_.scale == 1 && place_.x == std::floor(place_.x) && place_.y == std::floor(place_.y);
}

Rgba8 PatternSampler::at(int x, int y) const
{
    if (!pattern_.valid()) return {};
    if (exact_) return pattern_.at(x - static_cast<int>(place_.x), y - static_cast<int>(place_.y));
    const auto c = tile_.at(x + 0.5 - place_.x, y + 0.5 - place_.y);
    const auto to8 = [](float v) { return static_cast<uint8_t>(std::clamp(v * 255 + 0.5f, 0.0f, 255.0f)); };
    return {to8(c[0]), to8(c[1]), to8(c[2]), to8(c[3])};
}

Rgba8 PatternSampler::dabColor(float cx, float cy) const
{
    if (!pattern_.valid()) return {};
    const auto [u, v] = tile_.map(std::floor(cx) - 0.5 - place_.x, std::floor(cy) - 0.5 - place_.y);
    return pattern_.at(static_cast<int>(std::floor(u)), static_cast<int>(std::floor(v)));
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

// Moyenne de la ligne périodique line (n valeurs RVBA) sur k valeurs centrées, les deux bouts pour moitié
std::vector<float> periodicBox(const std::vector<float>& line, int k)
{
    const int n = static_cast<int>(line.size() / 4);
    std::vector<float> out(line.size());
    std::vector<double> sums(static_cast<size_t>(n) + 1);
    const auto mod = [n](int i) { return static_cast<size_t>(((i % n) + n) % n); };
    for (size_t c = 0; c < 4; ++c) {
        for (size_t i = 0; i < static_cast<size_t>(n); ++i) sums[i + 1] = sums[i] + line[i * 4 + c];
        const auto upTo = [&](int i) { return static_cast<double>((i - static_cast<int>(mod(i))) / n) * sums.back() + sums[mod(i)]; };
        for (int i = 0; i < n; ++i) {
            const double ends = line[mod(i - k / 2) * 4 + c] + line[mod(i + k / 2) * 4 + c];
            out[static_cast<size_t>(i) * 4 + c] = static_cast<float>((upTo(i + k / 2 + 1) - upTo(i - k / 2) - ends / 2) / k);
        }
    }
    return out;
}

// Le motif flouté par un carré de k pixels, qui se raccorde ; les dernières copies servent aux lignes et aux tuiles
// suivantes
std::shared_ptr<const std::vector<float>> blurredPattern(const std::vector<uint8_t>& rgba, int w, int h, int k)
{
    struct Entry {
        std::vector<uint8_t> rgba;
        int w, k;
        std::shared_ptr<const std::vector<float>> blurred;
    };
    static std::mutex lock;
    static std::vector<Entry> cache;
    const std::lock_guard guard(lock);
    for (const Entry& e : cache)
        if (e.w == w && e.k == k && e.rgba == rgba) return e.blurred;
    auto out = std::make_shared<std::vector<float>>(rgba.size());
    const size_t rows = static_cast<size_t>(h), cols = static_cast<size_t>(w);
    std::vector<float> line(cols * 4);
    for (size_t y = 0; y < rows; ++y) {
        for (size_t i = 0; i < cols * 4; ++i) line[i] = rgba[y * cols * 4 + i] / 255.0f;
        const std::vector<float> b = periodicBox(line, k);
        std::copy(b.begin(), b.end(), out->begin() + static_cast<std::ptrdiff_t>(y * cols * 4));
    }
    line.resize(rows * 4);
    for (size_t x = 0; x < cols; ++x) {
        for (size_t y = 0; y < rows; ++y) std::copy_n(&(*out)[(y * cols + x) * 4], 4, &line[y * 4]);
        const std::vector<float> b = periodicBox(line, k);
        for (size_t y = 0; y < rows; ++y) std::copy_n(&b[y * 4], 4, &(*out)[(y * cols + x) * 4]);
    }
    if (cache.size() >= 4) cache.erase(cache.begin());
    cache.push_back({rgba, w, k, out});
    return out;
}

} // namespace

PatternTile::PatternTile(const std::vector<uint8_t>& rgba, int width, int height, double scale, double angle)
    : rgba_(rgba), w_(width), h_(height), inverse_(std::isfinite(scale) && scale > 0 ? 1 / std::max(scale, 1e-6) : 1)
{
    constexpr int kMaxTaps = 8;
    cos_ = std::cos(angle * std::numbers::pi / 180);
    sin_ = std::sin(angle * std::numbers::pi / 180);
    if (inverse_ <= 1 + 1e-7) return;
    taps_ = static_cast<int>(std::min(std::ceil(inverse_), static_cast<double>(kMaxTaps)));
    if (const double spacing = inverse_ / kMaxTaps; spacing > 1) {
        int k = 2;
        while (k < spacing) k *= 2;
        blurred_ = blurredPattern(rgba, width, height, k);
    }
}

std::pair<double, double> PatternTile::map(double x, double y) const
{
    return {(x * cos_ - y * sin_) * inverse_, (x * sin_ + y * cos_) * inverse_}; // y descend : la rotation est défaite dans l'autre sens
}

std::array<float, 4> PatternTile::tap(double x, double y) const
{
    auto [u, v] = map(x, y);
    u -= 0.5;
    v -= 0.5;
    const double x0 = std::floor(u), y0 = std::floor(v);
    const float fx = static_cast<float>(u - x0), fy = static_cast<float>(v - y0);
    const auto mod = [](double i, int n) {
        const double m = std::fmod(i, n);
        return static_cast<size_t>(m < 0 ? m + n : m);
    };
    std::array<float, 4> out{};
    for (int j = 0; j < 2; ++j)
        for (int i = 0; i < 2; ++i) {
            const float k = (i ? fx : 1 - fx) * (j ? fy : 1 - fy);
            if (k == 0) continue;
            const size_t at = (mod(y0 + j, h_) * static_cast<size_t>(w_) + mod(x0 + i, w_)) * 4;
            for (size_t c = 0; c < 4; ++c) out[c] += k * (blurred_ ? (*blurred_)[at + c] : rgba_[at + c] / 255.0f);
        }
    return out;
}

std::array<float, 4> PatternTile::at(double x, double y) const
{
    if (taps_ == 1) return tap(x, y);
    std::array<float, 4> sum{};
    for (int j = 0; j < taps_; ++j)
        for (int i = 0; i < taps_; ++i) {
            const auto q = tap(x + (i + 0.5) / taps_ - 0.5, y + (j + 0.5) / taps_ - 0.5);
            for (size_t c = 0; c < 4; ++c) sum[c] += q[c];
        }
    for (float& c : sum) c /= static_cast<float>(taps_ * taps_);
    return sum;
}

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

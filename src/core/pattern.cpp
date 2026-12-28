#include "pattern.h"

#include "colormanage.h"
#include "layermask.h"
#include "paintnative.h"
#include "parallel.h"
#include "pixelsource.h"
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

PatternSampler::PatternSampler(Pattern pattern, const PatternPlacement& place, const DocumentColor* c)
    : pattern_(std::move(pattern)), tile_(pattern_.rgba, pattern_.width, pattern_.height, pattern_.valid() ? place.scale : 1, place.angle), place_(place)
{
    exact_ = place_.angle == 0 && place_.scale == 1 && place_.x == std::floor(place_.x) && place_.y == std::floor(place_.y);
    if (!c || !pattern_.valid()) return;
    ch_ = c->format.channels();
    const auto n = static_cast<size_t>(ch_);
    // Un motif en couleur dans un document en gris : le gris de son profil
    const bool gray = patternGrayTransform(*c) && !(pattern_.exact && pattern_.exact->plane.pixels.color()->format.mode == c->format.mode);
    const auto grays = gray ? patternColors(pattern_.rgba, pattern_.exact, pattern_.width, pattern_.height, c) : nullptr;
    const PixelSource from = pattern_.exact ? PixelSource::of(pattern_.exact->plane) : PixelSource([this](int x, int y) { return pattern_.at(x, y); });
    const int ox = pattern_.exact ? pattern_.exact->plane.x : 0, oy = pattern_.exact ? pattern_.exact->plane.y : 0;
    auto px = std::make_shared<std::vector<float>>(static_cast<size_t>(pattern_.width) * static_cast<size_t>(pattern_.height) * n);
    float* o = px->data();
    for (int y = 0; y < pattern_.height; ++y)
        for (int x = 0; x < pattern_.width; ++x, o += n) {
            if (grays) {
                const float* g = &(*grays)[(static_cast<size_t>(y) * static_cast<size_t>(pattern_.width) + static_cast<size_t>(x)) * 4];
                o[0] = g[0];
                o[1] = g[3];
                continue;
            }
            from.read(*c, ox + x, oy + y, o);
            for (size_t k = 0; k + 1 < n; ++k) o[k] *= o[n - 1];
        }
    deep_ = std::move(px);
    deepTile_.emplace(deep_, ch_, pattern_.width, pattern_.height, place.scale, place.angle);
}

void PatternSampler::pixel(int x, int y, float* px) const
{
    const auto wrap = [](int v, int n) { return static_cast<size_t>(((v % n) + n) % n); };
    std::copy_n(&(*deep_)[(wrap(y, pattern_.height) * static_cast<size_t>(pattern_.width) + wrap(x, pattern_.width)) * static_cast<size_t>(ch_)], ch_, px);
}

static void unpremultiply(float* px, int ch)
{
    const float a = px[ch - 1];
    for (int k = 0; k + 1 < ch; ++k) px[k] = a > 0 ? px[k] / a : 0.f;
}

void PatternSampler::read(int x, int y, float* px) const
{
    if (exact_) pixel(x - static_cast<int>(place_.x), y - static_cast<int>(place_.y), px);
    else deepTile_->sample(x + 0.5 - place_.x, y + 0.5 - place_.y, px);
    unpremultiply(px, ch_);
}

void PatternSampler::dabRead(float cx, float cy, float* px) const
{
    const auto [u, v] = tile_.map(std::floor(cx) - 0.5 - place_.x, std::floor(cy) - 0.5 - place_.y);
    pixel(static_cast<int>(std::floor(u)), static_cast<int>(std::floor(v)), px);
    unpremultiply(px, ch_);
}

// Sur un masque : le gris de la couleur droite, opaque
static Rgba8 patternGray(Rgba8 c)
{
    if (c.a == 0) return c;
    const auto un = [&c](uint8_t v) { return static_cast<uint8_t>(std::min(255, (v * 255 + c.a / 2) / c.a)); };
    return maskGray({un(c.r), un(c.g), un(c.b), 255});
}

PixelSource patternSource(const Pattern& pattern, const PatternPlacement& place, const std::shared_ptr<const DocumentColor>& c, bool gray)
{
    const auto sampler = std::make_shared<const PatternSampler>(pattern, place, c.get());
    PixelSource::Rgba rgba = [sampler, gray](int x, int y) { return gray ? patternGray(sampler->at(x, y)) : sampler->at(x, y); };
    if (!c || !pattern.valid()) return std::move(PixelSource(std::move(rgba)).setConcurrent(true).setPattern(true));
    PixelSource::Exact exact = [sampler, gray](const DocumentColor& to, int x, int y, float* px) {
        sampler->read(x, y, px);
        if (float& a = px[to.format.colors()]; gray && a > 0) a = 1;
    };
    return std::move(PixelSource(std::move(rgba), std::move(exact)).setConcurrent(true).setPattern(true));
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

// Moyenne de la ligne périodique line (n pixels de ch couches) sur k valeurs centrées, les deux bouts pour moitié
std::vector<float> periodicBox(const std::vector<float>& line, int k, size_t ch)
{
    const int n = static_cast<int>(line.size() / ch);
    std::vector<float> out(line.size());
    std::vector<double> sums(static_cast<size_t>(n) + 1);
    const auto mod = [n](int i) { return static_cast<size_t>(((i % n) + n) % n); };
    for (size_t c = 0; c < ch; ++c) {
        for (size_t i = 0; i < static_cast<size_t>(n); ++i) sums[i + 1] = sums[i] + line[i * ch + c];
        const auto upTo = [&](int i) { return static_cast<double>((i - static_cast<int>(mod(i))) / n) * sums.back() + sums[mod(i)]; };
        for (int i = 0; i < n; ++i) {
            const double ends = line[mod(i - k / 2) * ch + c] + line[mod(i + k / 2) * ch + c];
            out[static_cast<size_t>(i) * ch + c] = static_cast<float>((upTo(i + k / 2 + 1) - upTo(i - k / 2) - ends / 2) / k);
        }
    }
    return out;
}

// Le motif flouté par un carré de k pixels, qui se raccorde
std::shared_ptr<const std::vector<float>> blurPeriodic(const std::vector<float>& px, int w, int h, size_t ch, int k)
{
    auto out = std::make_shared<std::vector<float>>(px.size());
    const size_t rows = static_cast<size_t>(h), cols = static_cast<size_t>(w);
    std::vector<float> line(cols * ch);
    for (size_t y = 0; y < rows; ++y) {
        std::copy_n(&px[y * cols * ch], cols * ch, line.data());
        const std::vector<float> b = periodicBox(line, k, ch);
        std::copy(b.begin(), b.end(), out->begin() + static_cast<std::ptrdiff_t>(y * cols * ch));
    }
    line.resize(rows * ch);
    for (size_t x = 0; x < cols; ++x) {
        for (size_t y = 0; y < rows; ++y) std::copy_n(&(*out)[(y * cols + x) * ch], ch, &line[y * ch]);
        const std::vector<float> b = periodicBox(line, k, ch);
        for (size_t y = 0; y < rows; ++y) std::copy_n(&b[y * ch], ch, &(*out)[(y * cols + x) * ch]);
    }
    return out;
}

// La même chose pour un motif 8 bits ; les dernières copies servent aux lignes et aux tuiles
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
    std::vector<float> px(rgba.size());
    for (size_t i = 0; i < px.size(); ++i) px[i] = rgba[i] / 255.0f;
    const auto out = blurPeriodic(px, w, h, 4, k);
    if (cache.size() >= 4) cache.erase(cache.begin());
    cache.push_back({rgba, w, k, out});
    return out;
}

std::shared_ptr<const std::vector<float>> blurredPattern(const std::shared_ptr<const std::vector<float>>& px, int w, int h, size_t ch, int k)
{
    struct Entry {
        std::weak_ptr<const std::vector<float>> px;
        int k;
        std::shared_ptr<const std::vector<float>> blurred;
    };
    static std::mutex lock;
    static std::vector<Entry> cache;
    const std::lock_guard guard(lock);
    std::erase_if(cache, [](const Entry& e) { return e.px.expired(); });
    for (const Entry& e : cache)
        if (e.k == k && e.px.lock() == px) return e.blurred;
    const auto out = blurPeriodic(*px, w, h, ch, k);
    if (cache.size() >= 4) cache.erase(cache.begin());
    cache.push_back({px, k, out});
    return out;
}

} // namespace

PatternTile::PatternTile(const std::vector<uint8_t>& rgba, int width, int height, double scale, double angle) : rgba_(&rgba), w_(width), h_(height)
{
    if (const int k = prepare(scale, angle)) blurred_ = blurredPattern(rgba, width, height, k);
}

PatternTile::PatternTile(std::shared_ptr<const std::vector<float>> px, int ch, int width, int height, double scale, double angle)
    : deep_(std::move(px)), ch_(ch), w_(width), h_(height)
{
    if (const int k = prepare(scale, angle)) blurred_ = blurredPattern(deep_, width, height, static_cast<size_t>(ch), k);
}

PatternTile PatternTile::in(const DocumentColor* to, const std::vector<uint8_t>& rgba, const std::shared_ptr<const PixelClip>& exact, int width, int height, double scale,
                            double angle)
{
    // Un motif 8 bits ne change de couleurs qu'en CMJN et en gris
    if (!exact && !(to && (to->format.mode == ColorMode::Cmyk || patternGrayTransform(*to)))) return {rgba, width, height, scale, angle};
    return {patternColors(rgba, exact, width, height, to), 4, width, height, scale, angle};
}

std::shared_ptr<const std::vector<float>> patternColors(const std::vector<uint8_t>& rgba, const std::shared_ptr<const PixelClip>& exact, int width, int height,
                                                        const DocumentColor* to)
{
    struct Entry {
        std::weak_ptr<const PixelClip> exact;
        std::vector<uint8_t> rgba; // motif sans valeurs exactes
        int width;
        PixelFormat format;
        std::shared_ptr<const CmykSpace> cmyk;
        std::shared_ptr<const ColorTransform> gray;
        std::shared_ptr<const std::vector<float>> colors;
    };
    static std::mutex lock;
    static std::vector<Entry> cache;
    constexpr size_t kMaxValues = size_t{96} << 20; // 384 Mio ; la dernière est toujours gardée
    const PixelFormat format = to ? to->format : PixelFormat{};
    const std::shared_ptr<const CmykSpace> cmyk = to && format.mode == ColorMode::Cmyk ? to->cmyk : nullptr;
    const std::shared_ptr<const ColorTransform> gray = to ? patternGrayTransform(*to) : nullptr;
    const std::lock_guard guard(lock);
    std::erase_if(cache, [](const Entry& e) { return e.rgba.empty() && e.exact.expired(); });
    for (const Entry& e : cache)
        if (e.width == width && e.format == format && e.cmyk == cmyk && e.gray == gray && (exact ? e.exact.lock() == exact : !e.rgba.empty() && e.rgba == rgba)) return e.colors;

    const auto own = exact ? exact->plane.pixels.color() : nullptr;
    const bool was = own && linearLight(own->format), now = linearLight(format);
    const bool convert = to && !(own && own->format.mode == format.mode);
    auto colors = std::make_shared<std::vector<float>>(static_cast<size_t>(width) * static_cast<size_t>(height) * 4, 0.f);
    const std::vector<uint8_t> native = exact ? clipBytes(*exact) : std::vector<uint8_t>{};
    parallelFor(static_cast<size_t>(height), [&](size_t y) {
        std::array<float, 4> last{-1, -1, -1, -1}, lastOut{}; // des pixels voisins se ressemblent
        for (size_t x = 0; x < static_cast<size_t>(width); ++x) {
            const size_t i = y * static_cast<size_t>(width) + x;
            std::array<float, 4> v;
            if (own) {
                float px[5] = {};
                const uint8_t* p = native.data() + i * static_cast<size_t>(own->format.pixelBytes());
                for (int k = 0; k < own->format.channels(); ++k) px[k] = readSample(p, own->format.sample, k);
                v = pixelToRgba(own->format, px, own->cmyk.get());
            } else {
                const uint8_t* p = rgba.data() + i * 4;
                const float a = p[3];
                v = {a > 0 ? std::min(p[0] / a, 1.f) : 0, a > 0 ? std::min(p[1] / a, 1.f) : 0, a > 0 ? std::min(p[2] / a, 1.f) : 0, a / 255.f};
            }
            if (v[3] <= 0) continue;
            if (v != last) {
                last = v;
                std::array<float, 3> c{v[0], v[1], v[2]};
                if (was && !(now && !convert))
                    for (float& f : c) f = linearToSrgb(std::max(f, 0.f));
                if (convert && gray) {
                    float g = 0;
                    gray->exact(c.data(), &g);
                    c[0] = c[1] = c[2] = std::clamp(g, 0.f, 1.f);
                } else if (convert && format.mode == ColorMode::Cmyk) {
                    c = cmykToRgb(rgbToCmyk(c, cmyk.get()), cmyk.get());
                } else if (convert) {
                    c = documentRgb(to, c);
                } else if (now && !was) {
                    for (float& f : c) f = srgbToLinear(f);
                }
                lastOut = {c[0] * v[3], c[1] * v[3], c[2] * v[3], v[3]};
            }
            std::copy_n(lastOut.begin(), 4, &(*colors)[i * 4]);
        }
    });
    size_t total = colors->size();
    for (const Entry& e : cache) total += e.colors->size();
    while (!cache.empty() && (total > kMaxValues || cache.size() >= 16)) {
        total -= cache.front().colors->size();
        cache.erase(cache.begin());
    }
    cache.push_back({exact, exact ? std::vector<uint8_t>{} : rgba, width, format, cmyk, gray, colors});
    return colors;
}

int PatternTile::prepare(double scale, double angle)
{
    constexpr int kMaxTaps = 8;
    inverse_ = std::isfinite(scale) && scale > 0 ? 1 / std::max(scale, 1e-6) : 1;
    turn(angle);
    if (inverse_ <= 1 + 1e-7) return 0;
    taps_ = static_cast<int>(std::min(std::ceil(inverse_), static_cast<double>(kMaxTaps)));
    const double spacing = inverse_ / kMaxTaps;
    if (spacing <= 1) return 0;
    int k = 2;
    while (k < spacing) k *= 2;
    return k;
}

void PatternTile::turn(double angle)
{
    cos_ = std::cos(angle * std::numbers::pi / 180);
    sin_ = std::sin(angle * std::numbers::pi / 180);
}

std::pair<double, double> PatternTile::map(double x, double y) const
{
    return {(x * cos_ - y * sin_) * inverse_, (x * sin_ + y * cos_) * inverse_}; // y descend : la rotation est défaite dans l'autre sens
}

// Ajoute à out la lecture bilinéaire au point (x, y)
void PatternTile::tap(double x, double y, float* out) const
{
    const std::vector<float>* px = blurred_ ? blurred_.get() : deep_.get();
    const auto ch = static_cast<size_t>(ch_);
    auto [u, v] = map(x, y);
    u -= 0.5;
    v -= 0.5;
    const double x0 = std::floor(u), y0 = std::floor(v);
    const float fx = static_cast<float>(u - x0), fy = static_cast<float>(v - y0);
    const auto mod = [](double i, int n) {
        const double m = std::fmod(i, n);
        return static_cast<size_t>(m < 0 ? m + n : m);
    };
    for (int j = 0; j < 2; ++j)
        for (int i = 0; i < 2; ++i) {
            const float k = (i ? fx : 1 - fx) * (j ? fy : 1 - fy);
            if (k == 0) continue;
            const size_t at = (mod(y0 + j, h_) * static_cast<size_t>(w_) + mod(x0 + i, w_)) * ch;
            for (size_t c = 0; c < ch; ++c) out[c] += k * (px ? (*px)[at + c] : (*rgba_)[at + c] / 255.0f);
        }
}

void PatternTile::sample(double x, double y, float* out) const
{
    std::fill_n(out, ch_, 0.0f);
    if (taps_ == 1) return tap(x, y, out);
    for (int j = 0; j < taps_; ++j)
        for (int i = 0; i < taps_; ++i) tap(x + (i + 0.5) / taps_ - 0.5, y + (j + 0.5) / taps_ - 0.5, out);
    for (int c = 0; c < ch_; ++c) out[c] /= static_cast<float>(taps_ * taps_);
}

std::array<float, 4> PatternTile::at(double x, double y) const
{
    std::array<float, 4> out;
    sample(x, y, out.data());
    return out;
}

std::array<float, 4> PatternTile::texel(int u, int v) const
{
    const auto wrap = [](int i, int n) { return static_cast<size_t>(((i % n) + n) % n); };
    const size_t at = (wrap(v, h_) * static_cast<size_t>(w_) + wrap(u, w_)) * static_cast<size_t>(ch_);
    std::array<float, 4> out{};
    for (size_t c = 0; c < std::min<size_t>(4, static_cast<size_t>(ch_)); ++c) out[c] = deep_ ? (*deep_)[at + c] : (*rgba_)[at + c] / 255.0f;
    return out;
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
    if (const std::shared_ptr<const DocumentColor> c = layer.pixels.color(); c && (pattern.exact || patternGrayTransform(*c))) {
        const PatternSampler sampler(pattern, {}, c.get());
        return paintRowsExact(layer, area, selection, options, PaintMix::Fill, [&](int y, int x, int n, PaintColor* out) {
            for (int i = 0; i < n; ++i, ++out) {
                sampler.read(x + i, y, out->native.data());
                if (gray) out->native[static_cast<size_t>(c->format.colors())] = 1;
                out->rgba = pixelToRgba(c->format, out->native.data(), c->cmyk.get());
            }
        });
    }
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

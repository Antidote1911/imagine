#include "paintnative.h"

#include "blendnative.h"

#include <atomic>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace img {

namespace {

using Rgb = std::array<float, 3>;

float lum(const Rgb& c) { return 0.3f * c[0] + 0.59f * c[1] + 0.11f * c[2]; }

// Dégradé sur un document RVB 32 bits : les formules des modes sur les valeurs telles quelles, sans borne (PhotoCraft,
// blend_unclamped). faux : mode sans règle propre
bool blendUnclamped(BlendMode m, const Rgb& cb, const Rgb& cs, Rgb& out)
{
    const auto setLum = [](const Rgb& c, float l) {
        const float d = l - lum(c);
        return Rgb{c[0] + d, c[1] + d, c[2] + d};
    };
    const auto sat = [](const Rgb& c) { return std::max({c[0], c[1], c[2]}) - std::min({c[0], c[1], c[2]}); };
    const auto setSat = [](const Rgb& c, float s) {
        std::array<size_t, 3> i{0, 1, 2};
        std::stable_sort(i.begin(), i.end(), [&c](size_t a, size_t b) { return c[a] < c[b]; });
        Rgb o{0, 0, 0};
        if (c[i[2]] > c[i[0]]) {
            o[i[1]] = (c[i[1]] - c[i[0]]) * s / (c[i[2]] - c[i[0]]);
            o[i[2]] = s;
        }
        return o;
    };
    const auto each = [&](auto f) {
        for (size_t i = 0; i < 3; ++i) out[i] = f(cb[i], cs[i]);
    };
    switch (m) {
    case BlendMode::Darken: each([](float b, float s) { return std::min(b, s); }); break;
    case BlendMode::Lighten: each([](float b, float s) { return std::max(b, s); }); break;
    case BlendMode::Multiply: each([](float b, float s) { return b * s; }); break;
    case BlendMode::Difference: each([](float b, float s) { return std::abs(b - s); }); break;
    case BlendMode::Add: each([](float b, float s) { return b + s; }); break;
    case BlendMode::Subtract: each([](float b, float s) { return b - s; }); break;
    case BlendMode::Divide: each([](float b, float s) { return s != 0.f ? b / s : b == 0.f ? 0.f : b * 549755813888.f; }); break; // 2^39
    case BlendMode::Hue: out = setLum(setSat(cs, sat(cb)), lum(cb)); break;
    case BlendMode::Saturation: out = setLum(setSat(cb, sat(cs)), lum(cb)); break;
    case BlendMode::Color: out = setLum(cs, lum(cb)); break;
    case BlendMode::Luminosity: out = setLum(cb, lum(cs)); break;
    default: return false;
    }
    constexpr float most = std::numeric_limits<float>::max(); // un infini deviendrait NaN au dégradé suivant
    for (float& v : out) v = std::clamp(v, -most, most);
    return true;
}

void paintInks(const DocumentColor& c, float* px, const float* src, float k, BlendMode m, bool keepAlpha)
{
    const float as = src[4] * k, ab = px[4], levels = c.format.sample == SampleType::U8 ? 255.f : 65535.f;
    if (as <= 0.f) return;
    std::array<float, 4> cb, cs;
    for (size_t i = 0; i < 4; ++i) {
        cb[i] = 1.f - px[i];
        cs[i] = 1.f - std::round(std::clamp(src[i], 0.f, 1.f) * levels) / levels;
    }
    const std::array<float, 4> b = blendInks(m, cb, cs);
    const float ao = keepAlpha ? ab : as + ab * (1.f - as);
    for (size_t i = 0; i < 4; ++i) {
        const float v = keepAlpha ? (1.f - as) * cb[i] + as * b[i] : ((1.f - as) * ab * cb[i] + (1.f - ab) * as * cs[i] + as * ab * b[i]) / ao;
        px[i] = std::clamp(1.f - v, 0.f, 1.f);
    }
    px[4] = ao;
}

} // namespace

std::array<float, 4> blendInks(BlendMode m, const std::array<float, 4>& cb, const std::array<float, 4>& cs)
{
    const Rgb b{cb[0], cb[1], cb[2]}, s{cs[0], cs[1], cs[2]};
    std::array<float, 4> o{};
    const auto cmy = [&](float k) {
        const Rgb v = blendExact(m, b, s, {});
        o = {v[0], v[1], v[2], k};
    };
    switch (m) {
    case BlendMode::Hue:
    case BlendMode::Saturation:
    case BlendMode::Color: cmy(cb[3]); break;
    case BlendMode::Luminosity: cmy(cs[3]); break;
    case BlendMode::DarkerColor:
    case BlendMode::LighterColor: {
        const float lb = lum(b) * cb[3], ls = lum(s) * cs[3];
        o = (m == BlendMode::DarkerColor ? ls < lb : ls > lb) ? cs : cb;
        break;
    }
    case BlendMode::HardMix:
        for (size_t i = 0; i < 4; ++i) o[i] = cb[i] + cs[i] > 1.f + 1e-6f ? 1.f : 0.f;
        break;
    default: cmy(blendExact(m, {cb[3], cb[3], cb[3]}, {cs[3], cs[3], cs[3]}, {})[0]);
    }
    for (float& v : o) v = std::clamp(v, 0.f, 1.f);
    return o;
}

std::array<float, 3> codedRgb(const ToolColor& c)
{
    if (c.light) return {linearToSrgb((*c.light)[0]), linearToSrgb((*c.light)[1]), linearToSrgb((*c.light)[2])};
    return {static_cast<float>(c.r) / 255.f, static_cast<float>(c.g) / 255.f, static_cast<float>(c.b) / 255.f};
}

PaintColor PaintColor::of(const DocumentColor& c, const std::array<float, 4>& v)
{
    PaintColor o;
    o.rgba = v;
    pixelFromRgba(c.format, v, o.native.data(), c.cmyk.get());
    if (c.format.colors() == 1 && v[0] == v[1] && v[1] == v[2]) o.native[0] = v[0]; // un gris reste exactement ce gris
    return o;
}

PaintColor PaintColor::fromSrgb(const DocumentColor& c, const std::array<float, 4>& srgb)
{
    const std::array<float, 3> v = documentRgb(&c, {srgb[0], srgb[1], srgb[2]});
    PaintColor o = of(c, {v[0], v[1], v[2], srgb[3]});
    const auto byte = [](float x) { return static_cast<uint8_t>(std::clamp(x, 0.f, 1.f) * 255.f + 0.5f); };
    if (const auto ink = keptInk(c, {byte(srgb[0]), byte(srgb[1]), byte(srgb[2]), 255})) {
        std::copy(ink->begin(), ink->end(), o.native.begin());
        o.picked = true;
    }
    return o;
}

PaintColor PaintColor::fromTool(const DocumentColor& c, const ToolColor& t)
{
    const float a = static_cast<float>(t.a) / 255.f;
    if (t.light && linearLight(c.format)) return of(c, {(*t.light)[0], (*t.light)[1], (*t.light)[2], a});
    return fromSrgb(c, {static_cast<float>(t.r) / 255.f, static_cast<float>(t.g) / 255.f, static_cast<float>(t.b) / 255.f, a});
}

PaintColor PaintColor::fromProxy(const DocumentColor& c, Rgba8 p)
{
    if (!p.a) return {};
    const auto straight = [&p](uint8_t v) { return static_cast<float>(std::min(255, (v * 255 + p.a / 2) / p.a)) / 255.f; };
    return fromSrgb(c, {straight(p.r), straight(p.g), straight(p.b), static_cast<float>(p.a) / 255.f});
}

// Les valeurs de 0 à 32 768 d'une couleur Lab : L × 327,68, puis (a + 128) × 128
static std::array<uint32_t, 3> lab15(const PaintColor& color)
{
    const auto v = [](float x, float scale) { return static_cast<uint32_t>(std::clamp(x, 0.f, 1.f) * scale + 0.5f); };
    return {v(color.native[0], 32768.f), v(color.native[1], 255.f * 128.f), v(color.native[2], 255.f * 128.f)};
}
static uint32_t lab15Nearest(uint32_t v) { return std::min((v * 255 + 16384) / 32768, 255u); }

void lab8Levels(const DocumentColor& c, PaintColor& color)
{
    if (c.format.mode != ColorMode::Lab || c.format.sample != SampleType::U8 || c.format.coverage || color.rgba[3] < 1) return;
    color.covered.emplace();
    const std::array<uint32_t, 3> v = lab15(color);
    for (size_t i = 0; i < 3; ++i) (*color.covered)[i] = static_cast<float>(v[i] >= 16384 ? std::min(v[i] / 128, 255u) : lab15Nearest(v[i])) / 255.f;
}

std::array<uint8_t, 3> lab8Nearest(const PaintColor& color)
{
    const std::array<uint32_t, 3> v = lab15(color);
    const auto ab = [](uint32_t x) { return static_cast<uint8_t>(std::min((x + 64) / 128, 255u)); };
    return {static_cast<uint8_t>(lab15Nearest(v[0])), ab(v[1]), ab(v[2])};
}

bool lab8Matches(SampleType sample, const float* px, const std::array<uint8_t, 3>& levels)
{
    for (size_t i = 0; i < 3; ++i) {
        // Les pas de 15 bits d'une valeur pleine : L × 327,68 et (a + 128) × 128
        const float level = sample == SampleType::U16 ? std::round(std::round(px[i] * (i == 0 ? 32768.f : 32640.f)) * 255.f / 32768.f) : std::round(px[i] * 255.f);
        if (level != static_cast<float>(levels[i])) return false;
    }
    return true;
}

bool componentsMatch(const DocumentColor& c, const float* px, const PaintColor& color, unsigned components)
{
    for (int i = 0; i < c.format.colors(); ++i) {
        if (!(components >> i & 1)) continue;
        alignas(4) uint8_t kept[4] = {};
        writeSample(kept, c.format.sample, 0, color.native[static_cast<size_t>(i)]);
        if (std::abs(px[i] - readSample(kept, c.format.sample, 0)) >= 1e-5f) return false;
    }
    return true;
}

void mixPixel(const DocumentColor& c, float* px, const float* to, float k)
{
    const auto a = static_cast<size_t>(c.format.colors());
    const float ab = px[a], at = to[a], ao = ab + (at - ab) * k;
    for (size_t i = 0; i < a; ++i) px[i] = ao > 1e-9f ? (px[i] * ab + (to[i] * at - px[i] * ab) * k) / ao : 0.f;
    px[a] = ao > 1e-9f ? ao : 0.f;
}

void paintPixel(const DocumentColor& c, float* px, const PaintColor& color, float k, BlendMode mode, bool keepAlpha, PaintMix mix)
{
    const auto a = static_cast<size_t>(c.format.colors());
    const float* src = color.native.data();
    if (k <= 0.f) return;
    if (mode == BlendMode::Clear) {
        if (keepAlpha) return;
        px[a] *= 1.f - std::min(src[a] * k, 1.f);
        if (px[a] <= 0.f) std::fill_n(px, a + 1, 0.f);
        return;
    }
    const float as = src[a] * k, ab = px[a];
    if (as <= 0.f) return;
    if (keepAlpha && ab <= 0.f) return; // la couleur cachée d'un pixel transparent ne compte pas
    if (mode == BlendMode::Behind) {
        if (keepAlpha || ab >= 1.f) return;
        const float under = as * (1.f - ab), all = ab + under;
        if (mix == PaintMix::Brush || ab <= 0.f) {
            for (size_t i = 0; i < a; ++i) px[i] = (px[i] * ab + src[i] * under) / all;
        } else {
            PxF d = pixelToRgba(c.format, px, c.cmyk.get());
            for (size_t i = 0; i < 3; ++i) d[i] = (d[i] * ab + color.rgba[i] * under) / all;
            const PaintColor mixed = PaintColor::of(c, d);
            std::copy_n(mixed.native.begin(), a, px);
        }
        px[a] = all;
        return;
    }
    const bool normal = mode == BlendMode::Normal || mode == BlendMode::Dissolve || mode == BlendMode::PassThrough;
    if (normal && as >= 1.f) { // couvre tout : la couleur même, encres comprises
        std::copy_n(src, a, px);
        if (color.covered) std::copy_n(color.covered->begin(), 3, px);
        if (!keepAlpha) px[a] = 1.f;
        return;
    }
    if (normal && mix == PaintMix::Gradient && color.picked && ab <= 0.f) { // dégradé en encres : telles quelles sur un pixel vide
        std::copy_n(src, a, px);
        px[a] = as;
        return;
    }
    // Lab : Normal se mélange sur L, a et b, comme les calques (PhotoCraft #27909)
    if (normal && (mix == PaintMix::Brush || (mix == PaintMix::Fill && c.format.mode == ColorMode::Lab) || (color.picked && mix == PaintMix::Fill) || c.format.mode == ColorMode::Rgb || a == 1)) {
        const float all = keepAlpha ? 1.f : as + ab * (1.f - as), under = keepAlpha ? 1.f - as : ab * (1.f - as);
        for (size_t i = 0; i < a; ++i) px[i] = (src[i] * as + px[i] * under) / all;
        if (!keepAlpha) px[a] = all;
        return;
    }
    if (mix == PaintMix::Gradient && !normal && c.format.mode == ColorMode::Cmyk && c.format.sample != SampleType::F32) {
        paintInks(c, px, src, k, mode, keepAlpha);
        return;
    }
    const PxF d = pixelToRgba(c.format, px, c.cmyk.get()), s = mix == PaintMix::Brush ? pixelToRgba(c.format, src, c.cmyk.get()) : color.rgba;
    const Rgb cb{d[0], d[1], d[2]}, cs{s[0], s[1], s[2]};
    Rgb b;
    if (!(mix == PaintMix::Gradient && c.format.mode == ColorMode::Rgb && c.format.sample == SampleType::F32 && blendUnclamped(mode, cb, cs, b)))
        b = normal ? cs : blendExact(mode, cb, cs, {});
    PxF o{0, 0, 0, keepAlpha ? ab : as + ab * (1.f - as)};
    for (size_t i = 0; i < 3; ++i)
        o[i] = keepAlpha ? (1.f - as) * cb[i] + as * b[i] : ((1.f - as) * ab * cb[i] + (1.f - ab) * as * cs[i] + as * ab * b[i]) / o[3];
    const PaintColor mixed = PaintColor::of(c, o);
    std::copy_n(mixed.native.begin(), a, px);
    px[a] = o[3];
}

void paintPixelMultiply(const DocumentColor& c, float* px, const PaintColor& color, float k, bool keepAlpha, bool one)
{
    if (keepAlpha && px[c.format.colors()] <= 0.f) return;
    if (c.format.mode == ColorMode::Cmyk) return paintInks(c, px, color.native.data(), k, BlendMode::Multiply, keepAlpha);
    const float as = color.native[3] * k, ab = px[3];
    if (as <= 0.f) return;
    const float ao = keepAlpha ? ab : as + ab * (1.f - as);
    // a et b, neutres à 128/255, s'incrustent à l'échelle où le neutre vaut juste un demi : une couleur neutre les garde
    constexpr float kNeutral = 255.f / 256.f;
    const auto overlay = [](float d, float s) { return std::min((d <= 0.5f ? 2 * d * s : 1.f - 2 * (1.f - d) * (1.f - s)) / kNeutral, 1.f); };
    for (size_t i = 0; i < 3; ++i) { // L est le simple produit
        const float d = px[i], s = color.native[i], b = i == 0 || one ? d * s : overlay(d * kNeutral, s * kNeutral);
        px[i] = std::clamp(keepAlpha ? (1.f - as) * d + as * b : ((1.f - as) * ab * d + (1.f - ab) * as * s + as * ab * b) / ao, 0.f, 1.f);
    }
    px[3] = ao;
}

void paintPixelFill(const DocumentColor& c, float* px, const PaintColor& color, float fill, BlendMode mode, bool keepAlpha, PaintMix mix)
{
    const auto a = static_cast<size_t>(c.format.colors());
    const float over = color.native[a], ab = px[a];
    if (fill <= 0.f || over <= 0.f || (keepAlpha && ab <= 0.f)) return;
    const PxF d = pixelToRgba(c.format, px, c.cmyk.get()), s = mix == PaintMix::Brush ? pixelToRgba(c.format, color.native.data(), c.cmyk.get()) : color.rgba;
    const Rgb cb{d[0], d[1], d[2]}, cs{s[0], s[1], s[2]};
    const Rgb b = blendExactFill(mode, cb, cs, fill, {});
    PxF o{0, 0, 0, ab};
    if (keepAlpha) { // la couleur que prend un pixel opaque, sous l'alpha d'origine
        for (size_t i = 0; i < 3; ++i) o[i] = (1.f - over) * cb[i] + over * b[i];
    } else {
        const float alone = over * fill;
        o[3] = ab + (1.f - ab) * alone;
        if (o[3] <= 0.f) return;
        const float wb = ab * (1.f - over) / o[3], wbs = ab * over / o[3], ws = (1.f - ab) * alone / o[3];
        for (size_t i = 0; i < 3; ++i) o[i] = wb * cb[i] + wbs * b[i] + ws * cs[i];
    }
    const PaintColor mixed = PaintColor::of(c, o);
    std::copy_n(mixed.native.begin(), a, px);
    px[a] = o[3];
}

NativeTileWriter::NativeTileWriter(TileBuffer& b, const DocumentColor& c, int tx, int ty, std::mutex* lock) : c_(c)
{
    std::shared_ptr<const NativePixels> now;
    std::shared_ptr<Tile>* place;
    {
        const auto held = lock ? std::unique_lock(*lock) : std::unique_lock<std::mutex>();
        place = &b.slot(tx, ty);
    }
    std::shared_ptr<Tile>& slot = *place;
    if (slot && slot->gray && slot->gray->bytes == sampleBytes(c.format.sample) && c.format.coverage) {
        slot = std::const_pointer_cast<Tile>(openTile(slot)); // masque au repos : une copie à nous seuls
        tile_ = slot.get();
    } else {
        now = slot ? nativeOf(slot.get(), c) : filledNative(b.fillValue(), c);
        tile_ = &b.open(slot, false);
        tile_->nativeProxy.reset();
        if (now != tile_->native) tile_->native = std::move(now);
    }
    now.reset();
    // Des valeurs que l'historique partage sont copiées avant d'être changées
    if (!tile_->native) tile_->native = std::make_shared<NativePixels>(c.format);
    else if (tile_->native.use_count() > 1) tile_->native = std::make_shared<NativePixels>(*tile_->native);
    else std::atomic_thread_fence(std::memory_order_acquire); // un autre fil a pu les copier avant de les rendre
    native_ = const_cast<NativePixels*>(tile_->native.get());
}

void NativeTileWriter::set(int x, int y, const float* px)
{
    uint8_t* o = native_->at(x, y);
    float stored[5];
    for (int i = 0; i < c_.format.channels(); ++i) {
        writeSample(o, c_.format.sample, i, px[i]);
        stored[i] = readSample(o, c_.format.sample, i);
    }
    const Rgba8 v = proxyPixel(c_, stored);
    uint8_t* p = tile_->at(x, y);
    p[0] = v.r, p[1] = v.g, p[2] = v.b, p[3] = v.a;
}

void NativeTileWriter::setRow(int x, int y, int n, const float* px)
{
    if (c_.format.sample != SampleType::U16 || c_.format.mode != ColorMode::Rgb) {
        for (int i = 0; i < n; ++i, px += c_.format.channels()) set(x + i, y, px);
        return;
    }
    // Le cas courant : writeSample, readSample et proxyPixel, sur plusieurs valeurs à la fois
    constexpr int kSome = 32;
    for (int done = 0; done < n; done += kSome) {
        const int count = std::min(n - done, kSome) * 4;
        std::array<uint16_t, kSome * 4> stored, shown, alpha;
        const float* const from = px + static_cast<size_t>(done) * 4;
        for (int i = 0; i < count; ++i) {
            const float v = from[i] > 0.f ? (from[i] < 1.f ? from[i] : 1.f) : 0.f;
            const int q = static_cast<int>(v * 65535.f + 0.5f);
            stored[static_cast<size_t>(i)] = static_cast<uint16_t>(q);
            shown[static_cast<size_t>(i)] = static_cast<uint16_t>(static_cast<int>(static_cast<float>(q) / 65535.f * 255.f + 0.5f));
        }
        for (size_t i = 0; i < static_cast<size_t>(count); i += 4) {
            alpha[i] = alpha[i + 1] = alpha[i + 2] = shown[i + 3];
            alpha[i + 3] = 255; // l'alpha se montre tel quel
        }
        std::memcpy(native_->at(x + done, y), stored.data(), static_cast<size_t>(count) * 2);
        uint8_t* const p = tile_->at(x + done, y);
        for (size_t i = 0; i < static_cast<size_t>(count); ++i) { // (v × alpha + 127) / 255, sans division
            const auto t = static_cast<uint16_t>(shown[i] * alpha[i] + 128);
            p[i] = static_cast<uint8_t>(static_cast<uint16_t>(t + ((t - 1) >> 8)) >> 8);
        }
    }
}

} // namespace img

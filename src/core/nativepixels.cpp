#include "nativepixels.h"

#include "document.h"
#include "eachtile.h"
#include "parallel.h"
#include "quantize.h"
#include "smartobject.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <unordered_map>

namespace img {

namespace {
constexpr size_t kPixels = static_cast<size_t>(kTile) * kTile;
constexpr int kMaxChannels = 5;

float clamp01(float v) { return v > 0.f ? (v < 1.f ? v : 1.f) : 0.f; } // NaN : 0

uint8_t encode8(float v) { return static_cast<uint8_t>(clamp01(v) * 255.f + 0.5f); }

// encode8(linearToSrgb(clamp01(v))), sans puissance : la plus petite lumière qui donne chaque valeur, et la valeur au début de
// chaque 4096e. Vérifié pour tous les nombres de 0 à 1
struct LightSteps {
    static constexpr int kParts = 4096;
    std::array<float, 257> from;
    std::array<uint8_t, kParts + 1> first;
    LightSteps()
    {
        const auto shown = [](float v) { return encode8(linearToSrgb(v)); };
        from[0] = 0;
        from[256] = std::numeric_limits<float>::infinity();
        for (uint32_t k = 1; k < 256; ++k) {
            uint32_t lo = 0, hi = std::bit_cast<uint32_t>(1.f); // l'ordre des nombres positifs est celui de leurs bits
            while (hi - lo > 1) {
                const uint32_t mid = lo + (hi - lo) / 2;
                (shown(std::bit_cast<float>(mid)) >= k ? hi : lo) = mid;
            }
            from[k] = std::bit_cast<float>(hi);
        }
        for (size_t i = 0; i < first.size(); ++i) first[i] = shown(static_cast<float>(i) / kParts);
    }
    uint8_t operator()(float light) const
    {
        const float v = clamp01(light);
        size_t k = first[static_cast<size_t>(v * kParts)];
        while (v >= from[k + 1]) ++k;
        return static_cast<uint8_t>(k);
    }
};

uint32_t word(const uint8_t* p)
{
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

// Lit un pixel normalisé
void load(const uint8_t* in, PixelFormat f, float* px)
{
    for (int i = 0; i < f.channels(); ++i) px[i] = readSample(in, f.sample, i);
}
void store(uint8_t* out, PixelFormat f, const float* px)
{
    for (int i = 0; i < f.channels(); ++i) writeSample(out, f.sample, i, px[i]);
}

// px d'une tuile entière d'après ses valeurs exactes
void fillProxy(Tile& t, const NativePixels& n, const DocumentColor& c)
{
    const int bytes = n.format.pixelBytes();
    const uint8_t* in = n.px.data();
    const uint8_t* last = nullptr;
    Rgba8 value{};
    for (size_t i = 0; i < kPixels; ++i, in += bytes) {
        if (!last || std::memcmp(in, last, static_cast<size_t>(bytes)) != 0) {
            float px[kMaxChannels];
            load(in, n.format, px);
            value = proxyPixel(c, px);
            last = in;
        }
        uint8_t* o = t.px.data() + i * 4;
        o[0] = value.r;
        o[1] = value.g;
        o[2] = value.b;
        o[3] = value.a;
    }
}

// Dernières couleurs d'outil posées dans un document CMJN (keepInk) : beaucoup d'encres montrent la même couleur d'écran,
// et la reconvertir n'y ramène pas
struct Ink {
    DocumentColor color;
    Rgba8 shown;
    std::array<float, 4> v;
};
using Inks = std::vector<Ink>;
std::atomic<std::shared_ptr<const Inks>> keptInks;

const Ink* inkOf(const Inks* list, const DocumentColor& c, const uint8_t* p)
{
    if (!list || !p[3]) return nullptr;
    const int a = p[3], slack = a == 255 ? 0 : (127 + a) / a; // couleur droite d'un bord doux : arrondie par l'alpha
    const auto near = [&](int i, uint8_t v) { return std::abs((p[i] * 255 + a / 2) / a - v) <= slack; };
    for (const Ink& k : *list)
        if (near(0, k.shown.r) && near(1, k.shown.g) && near(2, k.shown.b) && k.color.profile == c.profile) return &k;
    return nullptr;
}

// Valeurs de la tuile : celles de old là où px vaut proxy, recalculées ailleurs. settled (s'il est donné) reçoit px
// tel que ces valeurs le montrent
std::shared_ptr<NativePixels> derive(const Tile& t, const NativePixels* old, const uint8_t* proxy, const DocumentColor& c, Tile* settled)
{
    auto n = old ? std::make_shared<NativePixels>(*old) : std::make_shared<NativePixels>(c.format);
    const auto bytes = static_cast<size_t>(c.format.pixelBytes());
    uint32_t seen = 0;
    uint8_t encoded[kMaxChannels * 4];
    Rgba8 shown{};
    bool have = false;
    const std::shared_ptr<const Inks> inks = c.format.mode == ColorMode::Cmyk ? keptInks.load() : nullptr;
    for (size_t i = 0; i < kPixels; ++i) {
        const uint8_t* p = t.px.data() + i * 4;
        if (proxy ? word(p) == word(proxy + i * 4) : word(p) == 0) continue; // inchangé, ou transparent dans une tuile neuve
        if (!have || word(p) != seen) {
            float px[kMaxChannels] = {};
            nativePixel(c, {p[0], p[1], p[2], p[3]}, px);
            if (const Ink* k = inkOf(inks.get(), c, p)) std::copy(k->v.begin(), k->v.end(), px);
            store(encoded, c.format, px);
            load(encoded, c.format, px);
            shown = proxyPixel(c, px);
            seen = word(p);
            have = true;
        }
        std::memcpy(n->px.data() + i * bytes, encoded, bytes);
        if (settled) {
            uint8_t* o = settled->px.data() + i * 4;
            o[0] = shown.r;
            o[1] = shown.g;
            o[2] = shown.b;
            o[3] = shown.a;
        }
    }
    return n;
}

bool settledIn(const Tile& t, PixelFormat f)
{
    if (t.gray) return f.coverage && t.gray->bytes == sampleBytes(f.sample);
    return t.native && t.native->format == f && !t.nativeProxy;
}
} // namespace

// ---------------------------------------------------------------- bichromie

float DuotoneInk::density(float d) const
{
    d = clamp01(d);
    if (curve.empty()) return d;
    if (curve.size() == 1 || d <= curve.front()[0]) return clamp01(curve.front()[1]);
    for (size_t i = 1; i < curve.size(); ++i)
        if (d <= curve[i][0]) {
            const auto &a = curve[i - 1], &b = curve[i];
            return clamp01(a[1] + (b[1] - a[1]) * (d - a[0]) / std::max(b[0] - a[0], 1e-6f));
        }
    return clamp01(curve.back()[1]);
}

std::array<float, 3> Duotone::render(float gray) const
{
    std::array<float, 3> out{1, 1, 1};
    for (const DuotoneInk& ink : inks) {
        const float d = ink.density(1.f - clamp01(gray));
        for (size_t i = 0; i < 3; ++i) out[i] *= 1.f - d * (1.f - ink.color[i]);
    }
    return out;
}

// ---------------------------------------------------------------- un pixel

Rgba8 proxyPixel(const DocumentColor& c, const float* px)
{
    const uint8_t a = encode8(px[c.format.colors()]);
    if (!a) return {};
    std::array<float, 4> v = pixelToRgba(c.format, px, c.cmyk.get());
    if (linearLight(c.format)) {
        static const LightSteps steps;
        const auto lit = [a](float x) { return static_cast<uint8_t>((steps(x) * a + 127) / 255); };
        return {lit(v[0]), lit(v[1]), lit(v[2]), a};
    }
    const auto pm = [a](float x) { return static_cast<uint8_t>((encode8(x) * a + 127) / 255); };
    return {pm(v[0]), pm(v[1]), pm(v[2]), a};
}

void nativePixel(const DocumentColor& c, Rgba8 p, float* px)
{
    if (!p.a) {
        std::fill_n(px, c.format.channels(), 0.f);
        return;
    }
    // Les mêmes couleurs droites que le reste du logiciel (arrondies à 8 bits)
    const auto straight = [&](uint8_t v) { return static_cast<float>(std::min(255, (v * 255 + p.a / 2) / p.a)) / 255.f; };
    std::array<float, 4> v{straight(p.r), straight(p.g), straight(p.b), static_cast<float>(p.a) / 255.f};
    if (linearLight(c.format))
        for (size_t i = 0; i < 3; ++i) v[i] = srgbToLinear(v[i]);
    pixelFromRgba(c.format, v, px, c.cmyk.get());
    if (c.format.colors() == 1) { // un gris reste exactement ce gris
        if (p.r == p.g && p.g == p.b) px[0] = v[0];
    }
}

std::optional<std::array<float, 4>> keptInk(const DocumentColor& c, Rgba8 shown)
{
    const uint8_t p[4] = {shown.r, shown.g, shown.b, 255};
    const std::shared_ptr<const Inks> inks = c.format.mode == ColorMode::Cmyk ? keptInks.load() : nullptr;
    const Ink* k = inkOf(inks.get(), c, p);
    return k ? std::optional(k->v) : std::nullopt;
}

bool inkKept(const DocumentColor& c, Rgba8 shown) { return keptInk(c, shown).has_value(); }

void keepInk(const DocumentColor& c, Rgba8 shown, const float* px)
{
    if (c.format.mode != ColorMode::Cmyk) return;
    const std::shared_ptr<const Inks> old = keptInks.load();
    auto list = std::make_shared<Inks>();
    list->push_back({c, shown, {px[0], px[1], px[2], px[3]}});
    if (old)
        for (const Ink& k : *old)
            if (list->size() < 8 && !(k.shown == shown && k.color.profile == c.profile)) list->push_back(k);
    keptInks.store(std::move(list));
}

// ---------------------------------------------------------------- tuiles

std::shared_ptr<Tile> tileFromNative(std::shared_ptr<const NativePixels> native, const DocumentColor& c)
{
    auto t = std::make_shared<Tile>();
    fillProxy(*t, *native, c);
    t->native = std::move(native);
    return t;
}

std::shared_ptr<const NativePixels> nativeOf(const Tile* t, const DocumentColor& c)
{
    if (!t) return nullptr;
    if (t->gray) {
        if (settledIn(*t, c.format)) return grayNative(*t->gray);
        return nativeOf(&t->gray->opened(), c);
    }
    if (settledIn(*t, c.format)) return t->native;
    const bool usable = t->native && t->native->format == c.format;
    return derive(*t, usable ? t->native.get() : nullptr, usable ? t->nativeProxy->data() : nullptr, c, nullptr);
}

std::shared_ptr<const NativePixels> grayNative(const GrayTile& g)
{
    if (g.bytes == 1) return nullptr;
    const SampleType s = g.bytes == 2 ? SampleType::U16 : SampleType::F32;
    auto n = std::make_shared<NativePixels>(coverageColor(s)->format);
    const auto spread = [&]<class T>(T full) {
        T v;
        for (size_t i = 0; i < kPixels; ++i) {
            std::memcpy(&v, g.v.data() + i * sizeof(T), sizeof(T));
            const T pair[2] = {v, full};
            std::memcpy(n->px.data() + i * sizeof(pair), pair, sizeof(pair));
        }
    };
    if (g.bytes == 2) spread(uint16_t(65535));
    else spread(1.f);
    return n;
}

std::shared_ptr<Tile> grayTile(const NativePixels& n)
{
    auto g = std::make_shared<GrayTile>();
    g->bytes = sampleBytes(n.format.sample);
    g->v.resize(kPixels * static_cast<size_t>(g->bytes));
    const auto take = [&]<class T>(T full) {
        bool solid = true;
        for (size_t i = 0; i < kPixels; ++i) {
            T pair[2];
            std::memcpy(pair, n.px.data() + i * sizeof(pair), sizeof(pair));
            std::memcpy(g->v.data() + i * sizeof(T), pair, sizeof(T));
            solid &= pair[1] == full;
        }
        return solid;
    };
    const bool solid = g->bytes == 2 ? take(uint16_t(65535)) : g->bytes == 4 && take(1.f);
    return solid ? std::make_shared<Tile>(std::move(g)) : nullptr;
}

std::shared_ptr<const NativePixels> nativeOf(const TileBuffer& b, int tx, int ty, const DocumentColor& c)
{
    const Tile* t = b.tile(tx, ty);
    return t ? nativeOf(t, c) : filledNative(b.fillValue(), c);
}

std::shared_ptr<const NativePixels> filledNative(Rgba8 fill, const DocumentColor& c)
{
    if (!fill.a) return nullptr;
    float px[kMaxChannels] = {};
    nativePixel(c, fill, px);
    auto n = std::make_shared<NativePixels>(c.format);
    const auto bytes = static_cast<size_t>(c.format.pixelBytes());
    store(n->px.data(), c.format, px);
    for (size_t i = 1; i < kPixels; ++i) std::memcpy(n->px.data() + i * bytes, n->px.data(), bytes);
    return n;
}

void readNativeRow(const NativePixels& t, int x, int y, int n, float* out)
{
    const uint8_t* const in = t.at(x, y);
    const int count = n * t.format.channels();
    const auto read = [&](SampleType s) { // une boucle par profondeur
        for (int i = 0; i < count; ++i) out[i] = readSample(in, s, i);
    };
    if (t.format.sample == SampleType::U8) read(SampleType::U8);
    else if (t.format.sample == SampleType::U16) read(SampleType::U16);
    else read(SampleType::F32);
}

// Ce que r prend dans une tuile, à sa place dans out
static void readNativeTile(const TileBuffer& b, const DocumentColor& c, Rect r, int tx, int ty, float* out)
{
    const auto n = static_cast<size_t>(c.format.channels());
    const Rect part = r.intersected({tx * kTile, ty * kTile, kTile, kTile});
    const size_t count = static_cast<size_t>(part.w) * n;
    const std::shared_ptr<const NativePixels> t = nativeOf(b, tx, ty, c);
    for (int y = part.y; y < part.bottom(); ++y) {
        float* o = out + (static_cast<size_t>(y - r.y) * static_cast<size_t>(r.w) + static_cast<size_t>(part.x - r.x)) * n;
        if (!t) {
            std::fill_n(o, count, 0.f);
            continue;
        }
        readNativeRow(*t, part.x - tx * kTile, y - ty * kTile, part.w, o);
    }
}

void readNativeBands(const TileBuffer& b, const DocumentColor& c, Rect r, float* out)
{
    if (r.empty()) return;
    const int tx0 = floorDiv(r.x, kTile), ty0 = floorDiv(r.y, kTile), across = floorDiv(r.right() - 1, kTile) - tx0 + 1;
    const auto tiles = static_cast<size_t>(across) * static_cast<size_t>(floorDiv(r.bottom() - 1, kTile) - ty0 + 1);
    const auto one = [&](size_t i) { readNativeTile(b, c, r, tx0 + static_cast<int>(i) % across, ty0 + static_cast<int>(i) / across, out); };
    if (static_cast<int64_t>(r.w) * r.h >= 40000) parallelFor(tiles, one);
    else
        for (size_t i = 0; i < tiles; ++i) one(i);
}

std::shared_ptr<Tile> PlainTiles::shared(std::shared_ptr<Tile> t)
{
    if (!t || t->px.empty() || t->nativeProxy) return t;
    const size_t unit = t->native ? static_cast<size_t>(t->native->format.pixelBytes()) : 0;
    if (std::memcmp(t->px.data(), t->px.data() + 4, t->px.size() - 4) != 0 ||
        (unit && std::memcmp(t->native->px.data(), t->native->px.data() + unit, t->native->px.size() - unit) != 0)) return t;
    std::vector<uint8_t> key(t->px.begin(), t->px.begin() + 4);
    if (unit) key.insert(key.end(), t->native->px.begin(), t->native->px.begin() + static_cast<std::ptrdiff_t>(unit));
    return known_.try_emplace(std::move(key), std::move(t)).first->second;
}

void readNative(const TileBuffer& b, const DocumentColor& c, Rect r, float* out)
{
    if (r.empty()) return;
    eachTile(r, [&](int tx, int ty, size_t) { readNativeTile(b, c, r, tx, ty, out); });
}

void writeNative(TileBuffer& b, const DocumentColor& c, Rect r, const float* in)
{
    if (r.empty()) return;
    const int n = c.format.channels();
    const int tx0 = floorDiv(r.x, kTile), ty0 = floorDiv(r.y, kTile), nx = floorDiv(r.right() - 1, kTile) - tx0 + 1;
    std::vector<std::shared_ptr<Tile>> made(static_cast<size_t>(nx) * static_cast<size_t>(floorDiv(r.bottom() - 1, kTile) - ty0 + 1));
    eachTile(r, [&](int tx, int ty, size_t at) {
        const Rect part = r.intersected({tx * kTile, ty * kTile, kTile, kTile});
        const std::shared_ptr<const NativePixels> old = nativeOf(b, tx, ty, c);
        auto t = old ? std::make_shared<NativePixels>(*old) : std::make_shared<NativePixels>(c.format);
        for (int y = part.y; y < part.bottom(); ++y) {
            uint8_t* o = t->at(part.x - tx * kTile, y - ty * kTile);
            const float* s = in + (static_cast<size_t>(y - r.y) * static_cast<size_t>(r.w) + static_cast<size_t>(part.x - r.x)) * static_cast<size_t>(n);
            for (int i = 0; i < part.w * n; ++i) writeSample(o, c.format.sample, i, s[i]);
        }
        made[at] = tileFromNative(std::move(t), c);
    });
    for (size_t i = 0; i < made.size(); ++i) b.setTile(tx0 + static_cast<int>(i % static_cast<size_t>(nx)), ty0 + static_cast<int>(i / static_cast<size_t>(nx)), std::move(made[i]));
}

void readRgba(const TileBuffer& b, const DocumentColor* c, Rect r, float* out)
{
    if (r.empty()) return;
    const auto w = static_cast<size_t>(r.w);
    if (!c) {
        std::vector<uint8_t> row(w * 4);
        for (int y = 0; y < r.h; ++y) {
            b.readRect({r.x, r.y + y, r.w, 1}, row.data(), static_cast<std::ptrdiff_t>(row.size()));
            float* o = out + static_cast<size_t>(y) * w * 4;
            for (size_t x = 0; x < w; ++x, o += 4) {
                const uint8_t* p = row.data() + x * 4;
                const float a = p[3];
                for (int k = 0; k < 3; ++k) o[k] = p[3] ? std::min(p[k] / a, 1.f) : 0.f;
                o[3] = a / 255.f;
            }
        }
        return;
    }
    const auto n = static_cast<size_t>(c->format.channels());
    std::fill_n(out, w * static_cast<size_t>(r.h) * 4, 0.f);
    for (int ty = floorDiv(r.y, kTile); ty <= floorDiv(r.bottom() - 1, kTile); ++ty)
        for (int tx = floorDiv(r.x, kTile); tx <= floorDiv(r.right() - 1, kTile); ++tx) {
            const std::shared_ptr<const NativePixels> t = nativeOf(b, tx, ty, *c);
            if (!t) continue;
            const Rect part = r.intersected({tx * kTile, ty * kTile, kTile, kTile});
            const auto bytes = static_cast<size_t>(c->format.pixelBytes());
            for (int y = part.y; y < part.bottom(); ++y) {
                const uint8_t* in = t->at(part.x - tx * kTile, y - ty * kTile);
                float* o = out + (static_cast<size_t>(y - r.y) * w + static_cast<size_t>(part.x - r.x)) * 4;
                const uint8_t* last = nullptr;
                for (int x = 0; x < part.w; ++x, in += bytes, o += 4) {
                    // Deux pixels voisins égaux (aplats) : une seule conversion d'encres ou de Lab
                    if (last && std::memcmp(in, last, bytes) == 0) {
                        std::copy_n(o - 4, 4, o);
                        continue;
                    }
                    last = in;
                    float px[kMaxChannels];
                    load(in, c->format, px);
                    if (px[n - 1] == 0.f) continue; // transparent
                    const std::array<float, 4> v = pixelToRgba(c->format, px, c->cmyk.get());
                    std::copy_n(v.data(), 4, o);
                }
            }
        }
}

void writeRgba(TileBuffer& b, const DocumentColor* c, Rect r, const float* in, const float* before)
{
    if (r.empty()) return;
    const auto w = static_cast<size_t>(r.w);
    for (int ty = floorDiv(r.y, kTile); ty <= floorDiv(r.bottom() - 1, kTile); ++ty)
        for (int tx = floorDiv(r.x, kTile); tx <= floorDiv(r.right() - 1, kTile); ++tx) {
            const Rect part = r.intersected({tx * kTile, ty * kTile, kTile, kTile});
            const auto at = [&](const float* from, int y) { return from + (static_cast<size_t>(y - r.y) * w + static_cast<size_t>(part.x - r.x)) * 4; };
            const auto count = static_cast<size_t>(part.w) * 4;
            bool same = before != nullptr;
            for (int y = part.y; y < part.bottom() && same; ++y) same = std::equal(at(in, y), at(in, y) + count, at(before, y));
            if (same) continue;
            if (!b.tile(tx, ty)) { // rien à poser sur du vide
                bool clear = true;
                for (int y = part.y; y < part.bottom() && clear; ++y)
                    for (size_t x = 3; x < count && clear; x += 4) clear = !(at(in, y)[x] > 0.f);
                if (clear && b.fillValue().a == 0) continue;
            }
            if (!c) {
                Tile& t = b.writable(tx, ty);
                for (int y = part.y; y < part.bottom(); ++y) {
                    uint8_t* o = t.at(part.x - tx * kTile, y - ty * kTile);
                    const float* s = at(in, y);
                    const float* p = before ? at(before, y) : nullptr;
                    for (int x = 0; x < part.w; ++x, o += 4, s += 4) {
                        if (p && std::equal(s, s + 4, p + x * 4)) continue;
                        const uint8_t a = encode8(s[3]);
                        for (int k = 0; k < 3; ++k) o[k] = mul255(encode8(s[k]), a);
                        o[3] = a;
                    }
                }
                continue;
            }
            const auto n = static_cast<size_t>(c->format.channels());
            const auto bytes = static_cast<size_t>(c->format.pixelBytes());
            const std::shared_ptr<const NativePixels> old = nativeOf(b, tx, ty, *c);
            auto t = old ? std::make_shared<NativePixels>(*old) : std::make_shared<NativePixels>(c->format);
            for (int y = part.y; y < part.bottom(); ++y) {
                uint8_t* o = t->at(part.x - tx * kTile, y - ty * kTile);
                const float* s = at(in, y);
                const float* p = before ? at(before, y) : nullptr;
                const float* last = nullptr;
                for (int x = 0; x < part.w; ++x, o += bytes, s += 4) {
                    if (p && std::equal(s, s + 4, p + x * 4)) continue;
                    if (!(s[3] > 0.f)) { // transparent : le pixel par défaut
                        std::fill_n(o, bytes, uint8_t(0));
                        continue;
                    }
                    if (last == s - 4 && std::equal(s, s + 4, last)) {
                        std::memcpy(o, o - bytes, bytes);
                        last = s;
                        continue;
                    }
                    float px[kMaxChannels] = {};
                    pixelFromRgba(c->format, {s[0], s[1], s[2], s[3]}, px, c->cmyk.get());
                    if (n == 2 && s[0] == s[1] && s[1] == s[2]) px[0] = s[0]; // un gris reste exactement ce gris
                    store(o, c->format, px);
                    last = s;
                }
            }
            b.setTile(tx, ty, tileFromNative(std::move(t), *c));
        }
}

std::array<float, 3> documentRgb(const DocumentColor* c, const std::array<float, 3>& srgb)
{
    if (!c) return srgb;
    std::array<float, 3> v = srgb;
    if (c->format.colors() == 1 && !(v[0] == v[1] && v[1] == v[2])) v[0] = v[1] = v[2] = rgbToGray(srgb);
    if (linearLight(c->format))
        for (float& x : v) x = srgbToLinear(x);
    else
        for (float& x : v) x = clamp01(x); // au-delà du blanc : seulement en 32 bits
    return v;
}

void mapNativeRows(TileBuffer& b, const DocumentColor& c, Rect area, const std::function<bool(float*, int, int, int)>& fn)
{
    std::vector<uint64_t> keys;
    for (const auto& [key, t] : b.tiles())
        if (!area.intersected({tileKeyX(key) * kTile, tileKeyY(key) * kTile, kTile, kTile}).empty()) keys.push_back(key);
    std::vector<std::shared_ptr<Tile>> made(keys.size());
    const int n = c.format.channels();
    parallelFor(keys.size(), [&](size_t i) {
        const int tx = tileKeyX(keys[i]), ty = tileKeyY(keys[i]);
        const Rect part = area.intersected({tx * kTile, ty * kTile, kTile, kTile});
        auto t = std::make_shared<NativePixels>(*nativeOf(b.tile(tx, ty), c));
        std::vector<float> row(static_cast<size_t>(part.w * n)), was;
        bool any = false;
        for (int y = part.y; y < part.bottom(); ++y) {
            uint8_t* p = t->at(part.x - tx * kTile, y - ty * kTile);
            for (int k = 0; k < part.w * n; ++k) row[static_cast<size_t>(k)] = readSample(p, c.format.sample, k);
            was = row;
            if (!fn(row.data(), part.w, part.x, y)) continue;
            for (int k = 0; k < part.w * n; ++k)
                if (row[static_cast<size_t>(k)] != was[static_cast<size_t>(k)]) {
                    writeSample(p, c.format.sample, k, row[static_cast<size_t>(k)]);
                    any = true;
                }
        }
        if (any) made[i] = tileFromNative(std::move(t), c);
    });
    for (size_t i = 0; i < keys.size(); ++i)
        if (made[i]) b.setTile(tileKeyX(keys[i]), tileKeyY(keys[i]), made[i]);
}

Rect settle(TileBuffer& now, const TileBuffer* before, const DocumentColor& c)
{
    Rect changed;
    if (c.format.plainRgb8()) return changed;
    std::vector<uint64_t> todo;
    for (const auto& [key, t] : now.tiles())
        if (!settledIn(*t, c.format)) todo.push_back(key);
    if (todo.empty()) return changed;
    // Une tuile posée à plusieurs places (aplat) n'est calculée qu'une fois et reste partagée
    std::unordered_map<const Tile*, size_t> first;
    std::vector<size_t> source(todo.size());
    for (size_t i = 0; i < todo.size(); ++i) source[i] = first.emplace(now.tiles().at(todo[i]).get(), i).first->second;
    std::vector<std::shared_ptr<Tile>> made(todo.size());
    parallelFor(todo.size(), [&](size_t i) {
        if (source[i] != i) return;
        const std::shared_ptr<const Tile> open = openTile(now.tiles().at(todo[i])); // un masque 8 bits au repos
        const Tile& t = *open;
        std::shared_ptr<const Tile> was;
        const NativePixels* old = t.native && t.native->format == c.format ? t.native.get() : nullptr;
        const uint8_t* proxy = old ? t.nativeProxy->data() : nullptr;
        if (!old && before)
            if (const Tile* b = before->tile(tileKeyX(todo[i]), tileKeyY(todo[i])); b && settledIn(*b, c.format)) {
                was = openTile(before->tiles().at(todo[i]));
                old = was->native.get();
                proxy = was->px.data();
            }
        auto out = std::make_shared<Tile>();
        out->px = t.px;
        out->native = derive(t, old, proxy, c, out.get());
        made[i] = std::move(out);
    });
    for (size_t i = 0; i < todo.size(); ++i) {
        const int tx = tileKeyX(todo[i]), ty = tileKeyY(todo[i]);
        const std::shared_ptr<Tile>& t = made[source[i]];
        if (now.tile(tx, ty)->gray || t->px != now.tile(tx, ty)->px) changed = changed.united({tx * kTile, ty * kTile, kTile, kTile});
        now.setTile(tx, ty, t);
    }
    return changed;
}

Rect settle(Document& doc, const std::vector<Layer>* before, const std::vector<AlphaChannel>* channels)
{
    Rect changed;
    const SampleType depth = doc.color.format.sample;
    for (int i = 0; i < doc.layerCount(); ++i) {
        Layer& l = doc.layer(i);
        fitFilterMask(l, depth);
        if (!l.mask) continue;
        const Layer* was = nullptr;
        if (before)
            for (const Layer& b : *before)
                if (b.uid == l.uid && b.mask) was = &b;
        for (int k = 0; k < l.mask->count(); ++k) {
            LayerMask& m = l.mask->at(k);
            const int old = !was ? -1 : was->mask->indexOf(m.id) >= 0 ? was->mask->indexOf(m.id) : k == 0 ? 0 : -1;
            fitCoverage(m.pixels, depth, old >= 0 ? &was->mask->at(old).pixels : nullptr);
        }
    }
    for (size_t k = 0; k < doc.channels.size(); ++k) {
        AlphaChannel& a = doc.channels[k];
        fitCoverage(a.plane.pixels, depth, channels && k < channels->size() && (*channels)[k].name == a.name ? &(*channels)[k].plane.pixels : nullptr);
    }
    if (doc.color.format.plainRgb8()) return changed;
    for (int i = 0; i < doc.layerCount(); ++i) {
        Layer& l = doc.layer(i);
        if (!l.hasPixels()) continue;
        const Layer* was = nullptr;
        if (before)
            for (const Layer& b : *before)
                if (b.uid == l.uid) was = &b;
        changed = changed.united(settle(l.pixels, was ? &was->pixels : nullptr, doc.color).translated(l.x, l.y));
    }
    return changed;
}

const std::shared_ptr<const DocumentColor>& coverageColor(SampleType s)
{
    const auto make = [](SampleType t) {
        DocumentColor c;
        c.format = {ColorMode::Grayscale, t, true};
        return std::make_shared<const DocumentColor>(c);
    };
    static const std::shared_ptr<const DocumentColor> none, deep = make(SampleType::U16), real = make(SampleType::F32);
    return s == SampleType::U16 ? deep : s == SampleType::F32 ? real : none;
}

void fitCoverage(TileBuffer& b, SampleType to, const TileBuffer* before)
{
    const std::shared_ptr<const DocumentColor>& c = coverageColor(to);
    std::vector<uint64_t> keys; // tuiles d'une autre profondeur
    for (const auto& [key, t] : b.tiles())
        if (t->gray ? t->gray->bytes != 1 && t->gray->bytes != sampleBytes(to) : t->native && (!c || t->native->format != c->format)) keys.push_back(key);
    std::unordered_map<const Tile*, std::shared_ptr<Tile>> made;
    for (const uint64_t key : keys) {
        const std::shared_ptr<Tile>& stored = b.tiles().at(key);
        std::shared_ptr<Tile>& out = made[stored.get()];
        if (out) {
            b.setTile(tileKeyX(key), tileKeyY(key), out);
            continue;
        }
        const std::shared_ptr<const Tile> t = openTile(stored);
        const std::shared_ptr<const DocumentColor>& from = coverageColor(t->native->format.sample);
        if (c && from && t->native->format == from->format) {
            const std::shared_ptr<const NativePixels> in = nativeOf(t.get(), *from);
            auto n = std::make_shared<NativePixels>(c->format);
            for (int i = 0; i < static_cast<int>(kPixels) * 2; ++i) writeSample(n->px.data(), to, i, clamp01(readSample(in->px.data(), from->format.sample, i)));
            out = tileFromNative(std::move(n), *c);
        } else { // en 8 bits, l'image suffit
            out = std::make_shared<Tile>();
            out->px = t->px;
        }
        b.setTile(tileKeyX(key), tileKeyY(key), out);
    }
    if (b.color() != c) b.setColor(c);
    if (c) settle(b, before, *c);
    b.packGray();
}

void fitFilterMask(Layer& l, SampleType to)
{
    if (!l.smart || !l.smart->filterMask || l.smart->filterMask->pixels.color() == coverageColor(to)) return;
    SmartObject sm = *l.smart;
    fitCoverage(sm.filterMask->pixels, to);
    l.smart = std::make_shared<const SmartObject>(std::move(sm));
}

void readCoverage(const TileBuffer& b, int x, int y, int n, float* out)
{
    const int ty = floorDiv(y, kTile), row = y - ty * kTile;
    for (int i = 0; i < n;) {
        const int tx = floorDiv(x + i, kTile), at = x + i - tx * kTile, count = std::min(n - i, kTile - at);
        const Tile* t = b.tile(tx, ty);
        if (!t) std::fill_n(out + i, count, b.fillValue().r / 255.f);
        else if (t->gray) t->gray->read(at, row, count, out + i);
        else {
            const uint8_t* p = t->at(at, row);
            const NativePixels* exact = t->native && t->native->format.coverage ? t->native.get() : nullptr;
            const uint8_t* proxy = exact && t->nativeProxy ? t->nativeProxy->data() + (p - t->px.data()) : nullptr;
            const uint8_t* v = exact ? exact->at(at, row) : nullptr;
            for (int k = 0; k < count; ++k) // un pixel changé depuis n'a que sa valeur 8 bits
                out[i + k] = v && (!proxy || word(p + k * 4) == word(proxy + k * 4)) ? clamp01(readSample(v, exact->format.sample, k * 2)) : p[k * 4] / 255.f;
        }
        i += count;
    }
}

void readCoverage(const TileBuffer& b, int x, int y, int n, uint8_t* out)
{
    const int ty = floorDiv(y, kTile), row = y - ty * kTile;
    for (int i = 0; i < n;) {
        const int tx = floorDiv(x + i, kTile), at = x + i - tx * kTile, count = std::min(n - i, kTile - at);
        const Tile* t = b.tile(tx, ty);
        if (!t) std::fill_n(out + i, count, b.fillValue().r);
        else if (t->gray) t->gray->read8(at, row, count, out + i);
        else
            for (int k = 0; k < count; ++k) out[i + k] = t->at(at, row)[k * 4];
        i += count;
    }
}

void writeCoverage(TileBuffer& b, SampleType to, Rect r, const float* in)
{
    if (r.empty()) return;
    const auto w = static_cast<size_t>(r.w);
    if (const std::shared_ptr<const DocumentColor>& c = coverageColor(to)) {
        b.setColor(c);
        std::vector<float> px(w * kTile * 2, 1.f);
        for (int y = 0; y < r.h; y += kTile) {
            const int h = std::min(kTile, r.h - y);
            for (size_t i = 0; i < w * static_cast<size_t>(h); ++i) px[i * 2] = clamp01(in[static_cast<size_t>(y) * w + i]);
            writeNative(b, *c, {r.x, r.y + y, r.w, h}, px.data());
        }
    } else {
        std::vector<uint8_t> row(w * 4, 255);
        for (int y = 0; y < r.h; ++y) {
            for (size_t x = 0; x < w; ++x) std::fill_n(&row[x * 4], 3, encode8(in[static_cast<size_t>(y) * w + x]));
            b.writeRect({r.x, r.y + y, r.w, 1}, row.data(), static_cast<std::ptrdiff_t>(row.size()));
        }
    }
    b.pruneEmpty();
    b.packGray();
}

namespace {
// Refait chaque tuile (une tuile partagée reste partagée si share) : pixel(x, y, entrée, sortie) convertit un pixel
// opaque ou non, jamais transparent ; x, y : sa place dans le tampon
template <class F> void remake(TileBuffer& b, const DocumentColor& from, const DocumentColor& to, bool share, const F& pixel)
{
    std::unordered_map<const Tile*, size_t> first;
    std::vector<uint64_t> keys;
    for (const auto& e : b.tiles()) keys.push_back(e.first);
    std::vector<size_t> source(keys.size());
    for (size_t i = 0; i < keys.size(); ++i) source[i] = share ? first.emplace(b.tiles().at(keys[i]).get(), i).first->second : i;
    std::vector<std::shared_ptr<Tile>> made(keys.size());
    const PixelFormat f = from.format, g = to.format;
    parallelFor(keys.size(), [&](size_t i) {
        if (source[i] != i) return;
        // Un document 8 bits RVB n'a que son image prémultipliée : nativeOf en tire ses couleurs droites
        const std::shared_ptr<const NativePixels> in = nativeOf(b.tiles().at(keys[i]).get(), from);
        auto out = std::make_shared<NativePixels>(g);
        const auto fb = static_cast<size_t>(f.pixelBytes()), gb = static_cast<size_t>(g.pixelBytes());
        const uint8_t* last = nullptr;
        for (size_t p = 0; p < kPixels; ++p) {
            const uint8_t* s = in->px.data() + p * fb;
            uint8_t* o = out->px.data() + p * gb;
            if (share && last && std::memcmp(s, last, fb) == 0) {
                std::memcpy(o, o - gb, gb);
                last = s;
                continue;
            }
            last = s;
            float px[kMaxChannels] = {}, q[kMaxChannels] = {};
            load(s, f, px);
            const float alpha = px[f.colors()];
            if (alpha == 0.f) continue; // transparent : le pixel par défaut
            pixel(tileKeyX(keys[i]) * kTile + static_cast<int>(p % kTile), tileKeyY(keys[i]) * kTile + static_cast<int>(p / kTile), px, q);
            q[g.colors()] = alpha;
            store(o, g, q);
        }
        made[i] = tileFromNative(std::move(out), to);
        if (g.plainRgb8()) made[i]->native.reset(); // les pixels 8 bits suffisent
    });
    for (size_t i = 0; i < keys.size(); ++i) b.setTile(tileKeyX(keys[i]), tileKeyY(keys[i]), made[source[i]]);
}
} // namespace

void convertNative(TileBuffer& b, const DocumentColor& from, const DocumentColor& to, const PixelMap& map)
{
    remake(b, from, to, true, [&map](int, int, const float* in, float* out) { map(in, out); });
}

void convertNative(TileBuffer& b, const DocumentColor& from, const DocumentColor& to, const ColorTransform* t)
{
    if (t) return convertNative(b, from, to, [t](const float* in, float* out) { t->fast(in, out); });
    const PixelFormat f = from.format, g = to.format;
    const bool linearIn = linearLight(f), linearOut = linearLight(g);
    const bool sameModel = colorChannels(f.mode) == colorChannels(g.mode) && (f.mode == ColorMode::Lab) == (g.mode == ColorMode::Lab);
    const auto cross = [=](float* v, int n) {
        if (linearIn != linearOut)
            for (int k = 0; k < n; ++k) v[k] = linearOut ? srgbToLinear(v[k]) : linearToSrgb(std::max(0.f, v[k]));
    };
    convertNative(b, from, to, [&, sameModel, cross](const float* in, float* out) {
        if (sameModel) {
            std::copy_n(in, f.colors(), out);
            cross(out, g.colors());
            return;
        }
        std::array<float, 4> v = pixelToRgba(f, in, from.cmyk.get());
        cross(v.data(), 3);
        pixelFromRgba(g, v, out, to.cmyk.get());
    });
}

void convertDithered(TileBuffer& b, const DocumentColor& from, const DocumentColor& to, const ColorTransform& t, int x0, int y0)
{
    remake(b, from, to, false, [&](int x, int y, const float* in, float* out) {
        t.fast(in, out);
        // Le bruit, recentré dans ]0, 1[ : une valeur entière ne change pas
        const double threshold = (static_cast<double>(ditherNoise(x0 + x, y0 + y)) * 65536.0 + 0.5) / 65536.0;
        for (int k = 0; k < to.format.colors(); ++k) {
            const double v = clamp01(out[k]) * 255.f, low = std::floor(v);
            out[k] = static_cast<float>((low + (v - low > threshold ? 1 : 0)) / 255.0);
        }
    });
}

std::array<float, 3> convertColor(const std::array<float, 3>& c, const DocumentColor& from, const DocumentColor& to, const PixelMap& map)
{
    std::array<float, 4> v{c[0], c[1], c[2], 1.f};
    float in[kMaxChannels] = {}, out[kMaxChannels] = {};
    if (linearLight(from.format))
        for (size_t i = 0; i < 3; ++i) v[i] = srgbToLinear(v[i]);
    pixelFromRgba(from.format, v, in, from.cmyk.get());
    map(in, out);
    out[to.format.colors()] = 1.f;
    v = pixelToRgba(to.format, out, to.cmyk.get());
    for (size_t i = 0; i < 3; ++i) v[i] = clamp01(linearLight(to.format) ? linearToSrgb(clamp01(v[i])) : v[i]);
    return {v[0], v[1], v[2]};
}

} // namespace img

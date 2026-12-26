#include "psdpixels.h"

#include "../geometry.h"
#include "../nativepixels.h"
#include "../parallel.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <new>

namespace img::psd {
namespace {

// Lab 16 bits : le fichier range a et b sur 0 … 65280 (256 pas par unité), nous sur toute l'étendue.
constexpr double kLabChroma = 65280;

struct TileSpot {
    int tx, ty;
    Rect in; // zone commune, coordonnées du tampon
};

// parallelFor, sans laisser une allocation refusée arrêter le programme depuis un autre fil
template <class F> void eachTile(size_t n, F fn)
{
    std::atomic<bool> failed{false};
    parallelFor(n, [&](size_t k) {
        try {
            if (!failed) fn(k);
        } catch (const std::bad_alloc&) {
            failed = true;
        }
    });
    if (failed) throw std::bad_alloc();
}

std::vector<TileSpot> tilesOf(int width, int height)
{
    std::vector<TileSpot> out;
    for (int ty = 0; ty * kTile < height; ++ty)
        for (int tx = 0; tx * kTile < width; ++tx)
            out.push_back({tx, ty, Rect{tx * kTile, ty * kTile, std::min(kTile, width - tx * kTile), std::min(kTile, height - ty * kTile)}});
    return out;
}

Rgba8 straight(const uint8_t* p)
{
    const int a = p[3];
    if (a == 0 || a == 255) return {p[0], p[1], p[2], p[3]};
    const auto u = [a](int c) { return static_cast<uint8_t>(std::min(255, (c * 255 + a / 2) / a)); };
    return {u(p[0]), u(p[1]), u(p[2]), p[3]};
}

uint16_t be16(const uint8_t* p) { return static_cast<uint16_t>(p[0] << 8 | p[1]); }
void put16(uint8_t* p, uint16_t v)
{
    p[0] = static_cast<uint8_t>(v >> 8);
    p[1] = static_cast<uint8_t>(v);
}
float beF32(const uint8_t* p)
{
    const uint32_t v = uint32_t{p[0]} << 24 | uint32_t{p[1]} << 16 | uint32_t{p[2]} << 8 | p[3];
    const float f = std::bit_cast<float>(v);
    return std::isfinite(f) ? f : 0.f;
}
void putF32(uint8_t* p, float f)
{
    const uint32_t v = std::bit_cast<uint32_t>(f);
    for (int i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(v >> (24 - 8 * i));
}

// Ce que vaut le blanc dans une couche de couleur, pour retirer le fond blanc d'une image fusionnée.
float whiteOf(ColorMode m, int channel)
{
    if (m == ColorMode::Cmyk) return 0;
    return m == ColorMode::Lab && channel > 0 ? 128.f / 255 : 1.f;
}

void unmattePixel(float* px, int colors, ColorMode m)
{
    const float a = px[colors];
    for (int c = 0; c < colors; ++c) {
        const float white = whiteOf(m, c);
        px[c] = a <= 0 ? 0 : (px[c] - white * (1 - a)) / a;
    }
}

uint8_t maskByte(const uint8_t* plane, size_t i, size_t row, size_t x, int depth)
{
    switch (depth) {
    case 1: return plane[row + x / 8] >> (7 - x % 8) & 1 ? 0 : 255; // bitmap : 1 est noir
    case 16: return static_cast<uint8_t>((be16(plane + i * 2) * 255u + 32767) / 65535);
    case 32: return static_cast<uint8_t>(std::lround(std::clamp(beF32(plane + i * 4), 0.f, 1.f) * 255));
    default: return plane[i];
    }
}

} // namespace

int sampleDepth(SampleType s) { return sampleBytes(s) * 8; }

void fillTiles(TileBuffer& out, const DocumentColor& color, int width, int height, std::span<const View> planes, bool unmatte, int top, FlatTiles* flat)
{
    const PixelFormat fmt = color.format;
    const auto colors = static_cast<size_t>(fmt.colors());
    const bool plain = fmt.plainRgb8(), ink = fmt.mode == ColorMode::Cmyk, lab16 = fmt.mode == ColorMode::Lab && fmt.sample == SampleType::U16;
    const auto bytes = static_cast<size_t>(sampleBytes(fmt.sample));
    const std::vector<TileSpot> spots = tilesOf(width, height);
    std::vector<std::shared_ptr<Tile>> made(spots.size());
    const auto plane = [&](size_t c) { return c < planes.size() && !planes[c].empty() ? planes[c].data() : nullptr; };
    // Tuile pleine d'une seule valeur : ces échantillons, pour n'en faire qu'une par couleur
    FlatTiles own;
    FlatTiles& known = flat ? *flat : own;
    std::vector<Bytes> plainColor(spots.size());
    const auto uniform = [&](const Rect& r) {
        Bytes value;
        if (r.w != kTile || r.h != kTile) return value;
        const auto step = static_cast<size_t>(width) * bytes, n = static_cast<size_t>(kTile) * bytes;
        for (size_t c = 0; c <= colors; ++c) {
            const uint8_t* src = plane(c);
            if (!src) { // couche absente : la même partout
                value.push_back(0);
                continue;
            }
            src += (static_cast<size_t>(r.y) * static_cast<size_t>(width) + static_cast<size_t>(r.x)) * bytes;
            if (std::memcmp(src, src + bytes, n - bytes) != 0) return Bytes();
            for (size_t y = 1; y < static_cast<size_t>(kTile); ++y)
                if (std::memcmp(src, src + y * step, n) != 0) return Bytes();
            value.push_back(1);
            value.insert(value.end(), src, src + bytes);
        }
        return value;
    };
    eachTile(spots.size(), [&](size_t k) { plainColor[k] = uniform(spots[k].in); });
    std::vector<size_t> twin(spots.size()); // la première tuile de la même couleur
    std::map<Bytes, size_t> first;
    for (size_t k = 0; k < spots.size(); ++k) {
        twin[k] = k;
        if (plainColor[k].empty()) continue;
        if (const auto it = known.find(plainColor[k]); it != known.end()) made[k] = it->second;
        else twin[k] = first.emplace(plainColor[k], k).first->second;
    }
    eachTile(spots.size(), [&](size_t k) {
        if (made[k] || twin[k] != k) return;
        const Rect r = spots[k].in;
        const auto at = [&](int x, int y) { return static_cast<size_t>(r.y + y) * static_cast<size_t>(width) + static_cast<size_t>(r.x + x); };
        // Une tuile transparente partout n'existe pas.
        const uint8_t* alpha = plane(colors);
        if (alpha) {
            bool seen = false;
            for (int y = 0; y < r.h && !seen; ++y) {
                const uint8_t* row = alpha + at(0, y) * bytes;
                seen = std::any_of(row, row + static_cast<size_t>(r.w) * bytes, [](uint8_t v) { return v != 0; });
            }
            if (!seen) return;
        }
        if (plain) {
            auto tile = std::make_shared<Tile>();
            for (int y = 0; y < r.h; ++y)
                for (int x = 0; x < r.w; ++x) {
                    const size_t i = at(x, y);
                    const int a = alpha ? alpha[i] : 255;
                    if (!a) continue;
                    uint8_t* p = tile->at(x, y);
                    for (size_t c = 0; c < 3; ++c) {
                        const uint8_t* src = plane(c);
                        const int v = src ? src[i] : 0;
                        // Sur fond blanc : la part de blanc est retirée, la couleur reste prémultipliée.
                        p[c] = static_cast<uint8_t>(unmatte ? std::clamp(v - (255 - a), 0, a) : (v * a + 127) / 255);
                    }
                    p[3] = static_cast<uint8_t>(a);
                }
            made[k] = std::move(tile);
            return;
        }
        auto native = std::make_shared<NativePixels>(fmt);
        for (size_t c = 0; c <= colors; ++c) {
            const uint8_t* src = plane(c);
            const bool invert = ink && c < colors, chroma = lab16 && (c == 1 || c == 2);
            for (int y = 0; y < r.h; ++y) {
                uint8_t* dst = native->at(0, y) + c * bytes;
                const size_t row = at(0, y);
                for (int x = 0; x < r.w; ++x, dst += fmt.pixelBytes()) {
                    const size_t i = row + static_cast<size_t>(x);
                    switch (fmt.sample) {
                    case SampleType::U8: {
                        const uint8_t v = src ? src[i] : c == colors ? 255 : 0;
                        *dst = invert ? 255 - v : v;
                        break;
                    }
                    case SampleType::U16: {
                        uint16_t v = src ? be16(src + i * 2) : c == colors ? 65535 : 0;
                        if (invert) v = static_cast<uint16_t>(65535 - v);
                        if (chroma) v = static_cast<uint16_t>(std::min(std::lround(v * (65535 / kLabChroma)), 65535L));
                        std::memcpy(dst, &v, 2);
                        break;
                    }
                    case SampleType::F32: {
                        float v = src ? beF32(src + i * 4) : c == colors ? 1.f : 0.f;
                        if (invert) v = 1 - v;
                        std::memcpy(dst, &v, 4);
                        break;
                    }
                    }
                }
            }
        }
        if (unmatte && alpha)
            for (int y = 0; y < r.h; ++y)
                for (int x = 0; x < r.w; ++x) {
                    float px[5];
                    for (int c = 0; c < fmt.channels(); ++c) px[c] = readSample(native->at(x, y), fmt.sample, c);
                    unmattePixel(px, fmt.colors(), fmt.mode);
                    for (int c = 0; c < fmt.channels(); ++c) writeSample(native->at(x, y), fmt.sample, c, px[c]);
                }
        made[k] = tileFromNative(std::move(native), color);
    });
    for (const auto& [value, k] : first)
        if (made[k]) known.emplace(value, made[k]);
    for (size_t k = 0; k < spots.size(); ++k)
        if (const auto& t = made[twin[k]]) out.setTile(spots[k].tx, spots[k].ty + top / kTile, t);
}

std::vector<Bytes> takePlanes(const TileBuffer& in, const DocumentColor& color, Rect r)
{
    const PixelFormat fmt = color.format;
    const auto colors = static_cast<size_t>(fmt.colors());
    const auto bytes = static_cast<size_t>(sampleBytes(fmt.sample));
    const bool plain = fmt.plainRgb8(), ink = fmt.mode == ColorMode::Cmyk, lab16 = fmt.mode == ColorMode::Lab && fmt.sample == SampleType::U16;
    std::vector<Bytes> out(colors + 1);
    const size_t n = static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * bytes;
    for (size_t c = 0; c <= colors; ++c) {
        // Transparent : zéro partout, sauf l'encre, rangée à l'envers.
        out[c].assign(n, ink && c < colors && fmt.sample != SampleType::F32 ? 255 : 0);
        if (ink && c < colors && fmt.sample == SampleType::F32)
            for (size_t i = 0; i < n; i += 4) putF32(out[c].data() + i, 1.f);
    }
    std::vector<std::pair<uint64_t, const Tile*>> tiles;
    for (const auto& [key, t] : in.tiles()) tiles.emplace_back(key, t.get());
    eachTile(tiles.size(), [&](size_t k) {
        const Rect tile{tileKeyX(tiles[k].first) * kTile, tileKeyY(tiles[k].first) * kTile, kTile, kTile};
        const Rect part = tile.intersected(r);
        if (part.empty()) return;
        const std::shared_ptr<const NativePixels> native = plain ? nullptr : nativeOf(tiles[k].second, color);
        for (int y = part.y; y < part.bottom(); ++y)
            for (int x = part.x; x < part.right(); ++x) {
                const size_t i = (static_cast<size_t>(y - r.y) * static_cast<size_t>(r.w) + static_cast<size_t>(x - r.x)) * bytes;
                if (plain) {
                    const uint8_t* p = tiles[k].second->at(x - tile.x, y - tile.y);
                    const Rgba8 s = straight(p);
                    out[0][i] = s.r, out[1][i] = s.g, out[2][i] = s.b, out[3][i] = s.a;
                    continue;
                }
                const uint8_t* p = native->at(x - tile.x, y - tile.y);
                for (size_t c = 0; c <= colors; ++c, p += bytes) {
                    const bool invert = ink && c < colors;
                    if (fmt.sample == SampleType::U8) {
                        out[c][i] = invert ? 255 - *p : *p;
                    } else if (fmt.sample == SampleType::U16) {
                        uint16_t v;
                        std::memcpy(&v, p, 2);
                        if (invert) v = static_cast<uint16_t>(65535 - v);
                        if (lab16 && (c == 1 || c == 2)) v = static_cast<uint16_t>(std::lround(v * (kLabChroma / 65535)));
                        put16(out[c].data() + i, v);
                    } else {
                        float v;
                        std::memcpy(&v, p, 4);
                        putF32(out[c].data() + i, invert ? 1 - v : v);
                    }
                }
            }
    });
    return out;
}

void takePlane(const TileBuffer& in, const DocumentColor& color, Rect r, int channel, uint8_t* out)
{
    const PixelFormat fmt = color.format;
    const auto c = static_cast<size_t>(channel), bytes = static_cast<size_t>(sampleBytes(fmt.sample));
    const bool plain = fmt.plainRgb8(), alpha = channel == fmt.colors(), invert = fmt.mode == ColorMode::Cmyk && !alpha;
    const bool chroma = fmt.mode == ColorMode::Lab && fmt.sample == SampleType::U16 && (channel == 1 || channel == 2);
    const size_t row = static_cast<size_t>(r.w) * bytes;
    // Transparent : zéro partout, sauf l'encre, rangée à l'envers.
    std::memset(out, invert && fmt.sample != SampleType::F32 ? 255 : 0, row * static_cast<size_t>(r.h));
    if (invert && fmt.sample == SampleType::F32)
        for (size_t i = 0; i < row * static_cast<size_t>(r.h); i += 4) putF32(out + i, 1.f);
    if (r.empty()) return;
    std::vector<std::pair<Rect, const Tile*>> tiles;
    for (int ty = floorDiv(r.y, kTile); ty <= floorDiv(r.bottom() - 1, kTile); ++ty)
        for (int tx = floorDiv(r.x, kTile); tx <= floorDiv(r.right() - 1, kTile); ++tx)
            if (const Tile* t = in.tile(tx, ty)) tiles.emplace_back(Rect{tx * kTile, ty * kTile, kTile, kTile}, t);
    eachTile(tiles.size(), [&](size_t k) {
        const auto& [tile, t] = tiles[k];
        const Rect part = tile.intersected(r);
        const std::shared_ptr<const NativePixels> native = plain ? nullptr : nativeOf(t, color);
        for (int y = part.y; y < part.bottom(); ++y) {
            uint8_t* to = out + static_cast<size_t>(y - r.y) * row + static_cast<size_t>(part.x - r.x) * bytes;
            if (plain) {
                const uint8_t* p = t->at(part.x - tile.x, y - tile.y);
                for (int x = 0; x < part.w; ++x, p += 4) {
                    const int a = p[3];
                    to[x] = alpha ? p[3] : a == 0 || a == 255 ? p[c] : static_cast<uint8_t>(std::min(255, (p[c] * 255 + a / 2) / a));
                }
                continue;
            }
            const auto step = static_cast<size_t>(fmt.pixelBytes());
            const uint8_t* p = native->at(part.x - tile.x, y - tile.y) + c * bytes;
            for (int x = 0; x < part.w; ++x, p += step, to += bytes) {
                if (fmt.sample == SampleType::U8) {
                    *to = invert ? 255 - *p : *p;
                } else if (fmt.sample == SampleType::U16) {
                    uint16_t v;
                    std::memcpy(&v, p, 2);
                    if (invert) v = static_cast<uint16_t>(65535 - v);
                    if (chroma) v = static_cast<uint16_t>(std::lround(v * (kLabChroma / 65535)));
                    put16(to, v);
                } else {
                    float v;
                    std::memcpy(&v, p, 4);
                    putF32(to, invert ? 1 - v : v);
                }
            }
        }
    });
}

bool opaque(const TileBuffer& in, const DocumentColor& color, Rect r)
{
    const SampleType s = color.format.sample;
    Bytes band;
    for (int y = r.y; y < r.bottom(); y += kTile) {
        const Rect part{r.x, y, r.w, std::min(kTile, r.bottom() - y)};
        band.resize(static_cast<size_t>(part.w) * static_cast<size_t>(part.h) * static_cast<size_t>(sampleBytes(s)));
        takePlane(in, color, part, color.format.colors(), band.data());
        if (!opaquePlane(band, s)) return false;
    }
    return true;
}

bool opaquePlane(View alpha, SampleType s)
{
    if (s != SampleType::F32) return std::all_of(alpha.begin(), alpha.end(), [](uint8_t v) { return v == 255; });
    Reader r(alpha);
    while (!r.atEnd())
        if (r.f32() < 1) return false;
    return true;
}

void fillMask(TileBuffer& out, int width, int height, View plane, int depth, bool invert, bool exact, int top)
{
    if (exact && (depth == 16 || depth == 32)) {
        std::vector<float> band(static_cast<size_t>(width) * kTile);
        for (int y = 0; y < height; y += kTile) {
            const int h = std::min(kTile, height - y);
            for (size_t i = 0; i < static_cast<size_t>(width) * static_cast<size_t>(h); ++i) {
                const size_t at = static_cast<size_t>(y) * static_cast<size_t>(width) + i;
                const float v = depth == 16 ? static_cast<float>(be16(plane.data() + at * 2)) / 65535.f : std::clamp(beF32(plane.data() + at * 4), 0.f, 1.f);
                band[i] = invert ? 1.f - v : v;
            }
            // À part : writeCoverage relit toutes les tuiles du tampon
            TileBuffer part;
            part.setFillValue(out.fillValue());
            writeCoverage(part, depth == 16 ? SampleType::U16 : SampleType::F32, {0, 0, width, h}, band.data());
            out.setColor(part.color());
            for (const auto& [key, t] : part.tiles()) out.setTile(tileKeyX(key), (top + y) / kTile, t);
        }
        return;
    }
    const std::vector<TileSpot> spots = tilesOf(width, height);
    std::vector<std::shared_ptr<Tile>> made(spots.size());
    const uint8_t outside = out.fillValue().r;
    const size_t rowBytes = (static_cast<size_t>(width) * static_cast<size_t>(depth) + 7) / 8;
    eachTile(spots.size(), [&](size_t k) {
        const Rect r = spots[k].in;
        auto tile = std::make_shared<Tile>();
        const bool whole = r.w == kTile && r.h == kTile;
        if (!whole) // hors du rectangle : la valeur de remplissage
            for (size_t i = 0; i < tile->px.size(); ++i) tile->px[i] = (i & 3) == 3 ? 255 : outside;
        bool other = false;
        for (int y = 0; y < r.h; ++y) {
            const size_t line = static_cast<size_t>(r.y + y);
            for (int x = 0; x < r.w; ++x) {
                const size_t col = static_cast<size_t>(r.x + x);
                uint8_t v = maskByte(plane.data(), line * static_cast<size_t>(width) + col, line * rowBytes, col, depth);
                if (invert) v = 255 - v;
                other |= v != outside;
                uint8_t* p = tile->at(x, y);
                p[0] = p[1] = p[2] = v;
                p[3] = 255;
            }
        }
        if (other) made[k] = std::move(tile);
    });
    for (size_t k = 0; k < spots.size(); ++k)
        if (made[k]) out.setTile(spots[k].tx, spots[k].ty + top / kTile, std::move(made[k]));
    out.packGray();
}

Bytes takeMask(const TileBuffer& in, Rect r, int depth, bool invert)
{
    Bytes out(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * (static_cast<size_t>(depth) / 8));
    takeMask(in, r, depth, invert, out.data());
    return out;
}

void takeMask(const TileBuffer& in, Rect r, int depth, bool invert, uint8_t* out)
{
    const size_t w = static_cast<size_t>(r.w), bytes = static_cast<size_t>(depth) / 8;
    parallelRows(r.h, w * static_cast<size_t>(std::max(r.h, 0)), [&](int y) {
        thread_local std::vector<float> row;
        row.resize(w);
        readCoverage(in, r.x, r.y + y, r.w, row.data());
        uint8_t* p = out + static_cast<size_t>(y) * w * bytes;
        for (size_t x = 0; x < w; ++x, p += bytes) {
            const float v = invert ? 1.f - row[x] : row[x];
            if (depth == 8) *p = static_cast<uint8_t>(std::lround(v * 255.f));
            else if (depth == 16) put16(p, static_cast<uint16_t>(std::lround(v * 65535.f)));
            else putF32(p, v);
        }
    });
}

Rect maskBounds(const TileBuffer& in)
{
    const float outside = in.fillValue().r / 255.f;
    Rect all;
    std::array<float, kTile> row;
    for (const auto& [key, t] : in.tiles()) {
        int x0 = kTile, y0 = kTile, x1 = 0, y1 = 0;
        for (int y = 0; y < kTile; ++y) {
            readCoverage(in, tileKeyX(key) * kTile, tileKeyY(key) * kTile + y, kTile, row.data());
            for (int x = 0; x < kTile; ++x)
                if (row[static_cast<size_t>(x)] != outside) {
                    x0 = std::min(x0, x), x1 = std::max(x1, x + 1);
                    y0 = std::min(y0, y), y1 = std::max(y1, y + 1);
                }
        }
        if (x1 > x0) all = all.united({tileKeyX(key) * kTile + x0, tileKeyY(key) * kTile + y0, x1 - x0, y1 - y0});
    }
    return all;
}

} // namespace img::psd

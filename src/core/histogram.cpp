#include "histogram.h"

#include "document.h"
#include "imagefile.h"
#include "parallel.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace img {

HistSource resolveHistSource(const Document& doc, HistSource requested)
{
    const Layer* active = doc.activeLayer();
    if (doc.layerCount() < 2 || !active) return HistSource::EntireImage;
    if (requested == HistSource::AdjustmentComposite && !active->isAdjustment()) return HistSource::EntireImage;
    return requested;
}

int histogramCacheLevel(const Document& doc, int maxLevel)
{
    // PhotoCraft, tone::cache_level. Le plafond fixe un maximum et non une réduction obligatoire.
    const int k = std::max(doc.width(), doc.height()) / 768;
    if (maxLevel <= 1 || k < 2 || doc.hasSelection() || int64_t(doc.width()) * doc.height() <= (16LL << 20)) return 1;
    for (int i = 0; i < doc.layerCount(); ++i) {
        const Layer& layer = doc.layer(i);
        if (!doc.shown(i)) continue;
        if ((layer.style && layer.style->active()) || layer.filterLayer ||
            (layer.vmask && layer.vmask->enabled && !layer.vmask->path.empty())) return 1;
    }
    return std::min({maxLevel, kMaxHistogramLevel, 1 + int(std::bit_width(unsigned(k - 1)))});
}

namespace {
// Les deux bords d'une plage semi-ouverte s'arrondissent vers le haut, y compris à gauche du canevas.
int reducedEdge(int64_t x, int k)
{
    return static_cast<int>(x / k + (x % k > 0));
}

// Un échantillon en (x, y) vient exactement de (kx, ky) dans le document. Moyenner les
// couleurs ajouterait des niveaux inexistants. Ne parcourir que les tuiles présentes.
void reducePlane(Plane& plane, int k, Rect area)
{
    const TileBuffer& src = plane.pixels;
    TileBuffer out;
    out.setFillValue(src.fillValue());
    out.setColor(src.color());
    const auto& color = src.color();
    std::unordered_map<uint64_t, std::shared_ptr<NativePixels>> native;
    for (const auto& [key, tile] : src.tiles()) {
        const int64_t x0 = int64_t(tileKeyX(key)) * kTile + plane.x;
        const int64_t y0 = int64_t(tileKeyY(key)) * kTile + plane.y;
        const int left = std::max(0, reducedEdge(x0, k)), top = std::max(0, reducedEdge(y0, k));
        const int right = std::min(area.w, reducedEdge(x0 + kTile, k)), bottom = std::min(area.h, reducedEdge(y0 + kTile, k));
        if (right <= left || bottom <= top) continue;
        const auto exact = color ? nativeOf(tile.get(), *color) : nullptr;
        for (int ty = top / kTile; ty <= (bottom - 1) / kTile; ++ty) {
            for (int tx = left / kTile; tx <= (right - 1) / kTile; ++tx) {
                Tile* rgba = nullptr;
                NativePixels* values = nullptr;
                if (exact) {
                    auto& dst = native[tileKey(tx, ty)];
                    if (!dst) {
                        const auto fill = nativeOf(out, tx, ty, *color);
                        dst = fill ? std::make_shared<NativePixels>(*fill) : std::make_shared<NativePixels>(color->format);
                    }
                    values = dst.get();
                } else rgba = &out.writable(tx, ty);
                for (int y = std::max(top, ty * kTile); y < std::min(bottom, (ty + 1) * kTile); ++y) {
                    const int sy = static_cast<int>(y * k - y0);
                    for (int x = std::max(left, tx * kTile); x < std::min(right, (tx + 1) * kTile); ++x) {
                        const int sx = static_cast<int>(x * k - x0);
                        if (values) std::memcpy(values->at(x % kTile, y % kTile), exact->at(sx, sy), color->format.pixelBytes());
                        else if (uint8_t* o = rgba->at(x % kTile, y % kTile); tile->gray) {
                            tile->gray->read8(sx, sy, 1, o);
                            o[1] = o[2] = o[0];
                            o[3] = 255;
                        } else std::memcpy(o, tile->at(sx, sy), 4);
                    }
                }
            }
        }
    }
    for (auto& [key, values] : native) out.setTile(tileKeyX(key), tileKeyY(key), tileFromNative(std::move(values), *color));
    plane.pixels = std::move(out);
    plane.x = plane.y = 0;
}

void reduceDocument(Document& doc, int level)
{
    const int k = std::min(std::max(doc.width(), doc.height()) / 768, 1 << (level - 1));
    doc.setSize(reducedEdge(doc.width(), k), reducedEdge(doc.height(), k));
    for (int i = 0; i < doc.layerCount(); ++i) {
        if (!doc.shown(i)) continue;
        Layer& layer = doc.layer(i);
        if (layer.hasPixels()) reducePlane(layer, k, doc.bounds());
        if (layer.mask)
            layer.mask->each([&](LayerMask& m) {
                if (m.enabled) reducePlane(m, k, doc.bounds());
            });
        if (layer.artboard) {
            Rect& r = layer.artboard->rect;
            const int x = reducedEdge(r.x, k), y = reducedEdge(r.y, k);
            r = {x, y, reducedEdge(r.right(), k) - x, reducedEdge(r.bottom(), k) - y};
        }
    }
    if (doc.color.format.mode == ColorMode::Multichannel)
        for (auto& channel : doc.channels) reducePlane(channel.plane, k, doc.bounds());
}

Histogram countHistogram(const Document& doc)
{
    const bool masked = doc.hasSelection();
    const Rect area = masked ? doc.selection().bounds().intersected(doc.bounds()) : doc.bounds();
    if (area.empty()) return {};
    const bool plain = doc.color.format.plainRgb8();
    const auto channels = static_cast<size_t>(doc.color.format.channels());
    // Compter les bandes en parallèle, dans le format du document, puis réunir les résultats.
    constexpr int band = 64;
    std::vector<Histogram> parts(static_cast<size_t>((area.h + band - 1) / band));
    parallelFor(parts.size(), [&](size_t k) {
        const int y0 = area.y + static_cast<int>(k) * band;
        const Rect r{area.x, y0, area.w, std::min(band, area.bottom() - y0)};
        const auto w = static_cast<size_t>(r.w);
        std::vector<uint8_t> cover(masked ? w : 0);
        std::vector<uint8_t> rgba(plain ? w * r.h * 4 : 0);
        std::vector<float> native(plain ? 0 : w * r.h * channels);
        if (plain) doc.composite(r, rgba.data(), r.w * 4);
        else mergedNative(doc, r, native.data());
        for (int y = 0; y < r.h; ++y) {
            if (masked) doc.selection().readRow(y0 + y, r.x, r.w, cover.data());
            const auto* mask = masked ? cover.data() : nullptr;
            if (plain) addToHistogram(parts[k], rgba.data() + y * w * 4, r.w, mask);
            else addToHistogram(parts[k], doc.color, native.data() + y * w * channels, r.w, mask);
        }
    });
    Histogram result;
    for (const Histogram& part : parts) {
        for (size_t c = 0; c < part.bins.size(); ++c)
            for (size_t b = 0; b < part.bins[c].size(); ++b) result.bins[c][b] += part.bins[c][b];
        result.pixels += part.pixels;
    }
    return result;
}
} // namespace

Histogram computeHistogram(const Document& doc, HistSource source, int maxLevel)
{
    source = resolveHistSource(doc, source);
    if (source == HistSource::EntireImage && histogramCacheLevel(doc, maxLevel) == 1) return countHistogram(doc);
    // Comme dans PhotoCraft (tone::composite_bins), seule la copie change de visibilité.
    Document input = doc;
    if (source == HistSource::SelectedLayer) input.isolateLayer(doc.active());
    else if (source == HistSource::AdjustmentComposite) input.hideLayersAbove(doc.active());
    const int level = histogramCacheLevel(input, maxLevel);
    if (level > 1) reduceDocument(input, level);
    auto result = countHistogram(input);
    result.cacheLevel = level;
    return result;
}

void addToHistogram(Histogram& h, const uint8_t* rgba, int n, const uint8_t* cover)
{
    for (int i = 0; i < n; ++i) {
        if (cover && cover[i] < 128) continue;
        ++h.pixels;
        const uint8_t* p = rgba + static_cast<size_t>(i) * 4;
        if (p[3] == 0) continue; // seuls les pixels visibles sont dans les couches
        const auto u = [p](int c) { return p[3] == 255 ? c : std::min(255, (c * 255 + p[3] / 2) / p[3]); };
        const int r = u(p[0]), g = u(p[1]), b = u(p[2]);
        ++h.bins[1][r];
        ++h.bins[2][g];
        ++h.bins[3][b];
        ++h.bins[0][(r + g + b) / 3];
        ++h.bins[4][std::clamp(static_cast<int>(std::lround(0.30 * r + 0.59 * g + 0.11 * b)), 0, 255)];
    }
}

void addToHistogram(Histogram& h, const DocumentColor& c, const float* px, int n, const uint8_t* cover)
{
    const auto bin = [](float v) { return static_cast<size_t>(std::lround((v > 0.f ? std::min(v, 1.f) : 0.f) * 255.f)); };
    const auto channels = static_cast<size_t>(c.format.channels()), colors = channels - 1;
    const CmykSpace* space = c.cmyk.get();
    const bool light = linearLight(c.format), lab = c.format.mode == ColorMode::Lab, cmyk = c.format.mode == ColorMode::Cmyk;
    const float* last = nullptr;
    size_t level[6] = {};
    for (int i = 0; i < n; ++i) {
        if (cover && cover[i] < 128) continue;
        ++h.pixels;
        const float* p = px + static_cast<size_t>(i) * channels;
        if (!(p[colors] > 0)) continue;
        if (!last || !std::equal(p, p + colors, last)) { // même couleur que le pixel d'avant : mêmes niveaux
            last = p;
            auto rgba = pixelToRgba(c.format, p, space);
            if (light)
                for (size_t k = 0; k < 3; ++k) rgba[k] = linearToSrgb(rgba[k]);
            const auto u = [](float v) { return v > 0.f ? std::min(v, 1.f) : 0.f; };
            level[4] = bin(0.30f * u(rgba[0]) + 0.59f * u(rgba[1]) + 0.11f * u(rgba[2]));
            if (cmyk) {
                for (size_t k = 0; k < 4; ++k) level[k == 3 ? 5 : k + 1] = bin(1.f - p[k]);
                level[0] = bin(1.f - (p[0] + p[1] + p[2] + p[3]) / 4.f);
            } else if (lab) {
                for (size_t k = 0; k < 3; ++k) level[k] = bin(p[k]);
            } else {
                for (size_t k = 0; k < 3; ++k) level[k + 1] = bin(rgba[k]);
                level[0] = (level[1] + level[2] + level[3]) / 3;
            }
        }
        for (size_t k = 0; k < 6; ++k)
            if (cmyk || (k != 5 && !(lab && k == 3))) ++h.bins[k][level[k]];
    }
}

HistogramStats histogramStats(const std::array<uint32_t, 256>& bins, int lo, int hi)
{
    HistogramStats s;
    if (lo > hi) std::swap(lo, hi);
    lo = std::clamp(lo, 0, 255);
    hi = std::clamp(hi, 0, 255);
    uint64_t total = 0;
    double sum = 0, sq = 0;
    for (int i = 0; i < 256; ++i) {
        total += bins[i];
        sum += static_cast<double>(bins[i]) * i;
        sq += static_cast<double>(bins[i]) * i * i;
    }
    if (total == 0) return s;
    s.mean = sum / static_cast<double>(total);
    s.stdDev = std::sqrt(std::max(0.0, sq / static_cast<double>(total) - s.mean * s.mean));
    uint64_t acc = 0;
    const uint64_t half = (total + 1) / 2;
    for (int i = 0; i < 256; ++i) {
        acc += bins[i];
        if (acc >= half) {
            s.median = i;
            break;
        }
    }
    uint64_t upTo = 0;
    for (int i = 0; i <= hi; ++i) {
        upTo += bins[i];
        if (i >= lo) s.count += bins[i];
    }
    s.percentile = 100.0 * static_cast<double>(upTo) / static_cast<double>(total);
    return s;
}

} // namespace img

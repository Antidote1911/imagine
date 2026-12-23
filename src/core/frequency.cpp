#include "frequency.h"

#include "nativepixels.h"
#include "parallel.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace img {

namespace {

float lightness(const float* p) { return std::clamp(0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2], 0.f, 1.f); }

// Une ligne de pixels en valeurs du format, alpha non prémultiplié en dernier
void readRow(const TileBuffer& b, const DocumentColor& c, int x, int y, int count, float* out)
{
    if (c.format.plainRgb8()) readRgba(b, nullptr, {x, y, count, 1}, out);
    else readNative(b, c, {x, y, count, 1}, out);
}

// mapNativeRows, sans laisser de valeurs natives dans un document RVB 8 bits, qui n'en a pas
void mapRows(TileBuffer& b, const DocumentColor& c, Rect area, const std::function<bool(float*, int, int, int)>& fn)
{
    if (!c.format.plainRgb8()) return mapNativeRows(b, c, area, fn);
    const size_t w = static_cast<size_t>(area.w);
    std::vector<uint8_t> bytes;
    for (int top = area.y; top < area.bottom(); top += kTile) {
        const Rect band{area.x, top, area.w, std::min(kTile, area.bottom() - top)};
        bytes.resize(w * static_cast<size_t>(band.h) * 4);
        parallelFor(static_cast<size_t>(band.h), [&](size_t row) {
            std::vector<float> px(w * 4);
            const int y = band.y + static_cast<int>(row);
            readRow(b, c, band.x, y, band.w, px.data());
            fn(px.data(), band.w, band.x, y);
            uint8_t* o = &bytes[row * w * 4];
            for (size_t i = 0; i < w * 4; i += 4) {
                const float a = px[i + 3];
                for (size_t k = 0; k < 3; ++k) o[i + k] = static_cast<uint8_t>(std::lround(std::clamp(px[i + k], 0.f, 1.f) * a * 255));
                o[i + 3] = static_cast<uint8_t>(std::lround(a * 255));
            }
        });
        b.writeRect(band, bytes.data(), static_cast<std::ptrdiff_t>(w) * 4);
    }
    b.pruneEmpty();
}

} // namespace

void bilateralBlur(FloatImage& px, int w, int h, float radius, float tolerance)
{
    if (w <= 0 || h <= 0) return;
    const float t = std::max(tolerance, 0.01f);
    const size_t width = static_cast<size_t>(w);
    std::vector<float> guide(width * static_cast<size_t>(h));
    std::vector<float> rowLow(static_cast<size_t>(h), 1), rowHigh(static_cast<size_t>(h), 0);
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        for (size_t i = y * width; i < (y + 1) * width; ++i) {
            if (px[i * 4 + 3] <= 0) continue;
            guide[i] = lightness(&px[i * 4]);
            rowLow[y] = std::min(rowLow[y], guide[i]);
            rowHigh[y] = std::max(rowHigh[y], guide[i]);
        }
    });
    const float lo = *std::ranges::min_element(rowLow), hi = *std::ranges::max_element(rowHigh);
    if (hi < lo) return; // tout est transparent
    // Un flou par niveau de clarté ; chaque pixel prend l'interpolation des deux niveaux qui encadrent la sienne
    const int steps = std::max(1, static_cast<int>(std::ceil((hi - lo) / (t * 0.75f))));
    const float gap = std::max((hi - lo) / static_cast<float>(steps), 1e-6f);
    FloatImage out(px.size()), work(px.size());
    std::vector<float> total(guide.size());
    for (int k = 0; k <= steps; ++k) {
        const float level = lo + gap * static_cast<float>(k);
        parallelFor(static_cast<size_t>(h), [&](size_t y) {
            for (size_t i = y * width; i < (y + 1) * width; ++i) {
                const float d = (guide[i] - level) / t;
                // Poids dans l'alpha : gaussianBlur prémultiplie, floute, puis divise par la somme des poids
                for (size_t c = 0; c < 3; ++c) work[i * 4 + c] = px[i * 4 + c];
                work[i * 4 + 3] = px[i * 4 + 3] * std::exp(-0.5f * d * d);
            }
        });
        gaussianBlur(work, w, h, radius);
        parallelFor(static_cast<size_t>(h), [&](size_t y) {
            for (size_t i = y * width; i < (y + 1) * width; ++i) {
                const float share = 1 - std::abs(guide[i] - level) / gap;
                if (share <= 0 || work[i * 4 + 3] <= 1e-7f) continue;
                for (size_t c = 0; c < 3; ++c) out[i * 4 + c] += work[i * 4 + c] * share;
                total[i] += share;
            }
        });
    }
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        for (size_t i = y * width; i < (y + 1) * width; ++i)
            if (px[i * 4 + 3] > 0 && total[i] > 0)
                for (size_t c = 0; c < 3; ++c) px[i * 4 + c] = out[i * 4 + c] / total[i];
    });
}

void lowFrequency(FloatImage& px, int w, int h, const FrequencySplit& split, bool exact)
{
    std::vector<float> alpha(px.size() / 4);
    for (size_t i = 0; i < alpha.size(); ++i) alpha[i] = px[i * 4 + 3];
    switch (split.method) {
    case FrequencySplit::Method::Gaussian: gaussianBlur(px, w, h, split.radius); break;
    case FrequencySplit::Method::Median: median(px, w, h, std::max(1, static_cast<int>(std::lround(split.radius))), -1, exact); break;
    case FrequencySplit::Method::Bilateral: bilateralBlur(px, w, h, split.radius, split.tolerance / 100); break;
    }
    for (size_t i = 0; i < alpha.size(); ++i) px[i * 4 + 3] = alpha[i];
}

void highFrequency(FloatImage& px, const FloatImage& low)
{
    for (size_t i = 0; i < px.size(); ++i)
        if (i % 4 != 3) px[i] = (px[i] - low[i]) / 2 + 0.5f;
}

int frequencyReach(const FrequencySplit& split)
{
    return split.method == FrequencySplit::Method::Median ? static_cast<int>(std::lround(split.radius)) + 1 : static_cast<int>(std::ceil(split.radius * 3)) + 2;
}

bool canSeparateFrequencies(const Document& doc)
{
    const Layer* l = doc.activeLayer();
    const ColorMode mode = doc.color.format.mode;
    return l && (mode == ColorMode::Rgb || mode == ColorMode::Grayscale) && l->hasPixels() && !l->text && !l->smart && !l->video && !l->shape && !l->bounds().empty();
}

bool separateFrequencies(Document& doc, const FrequencySplit& split, const FrequencyNames& names)
{
    if (!canSeparateFrequencies(doc)) return false;
    const Layer& source = *doc.activeLayer();
    const DocumentColor& color = doc.color;
    const bool bytes = color.format.sample == SampleType::U8;
    const size_t n = static_cast<size_t>(color.format.channels()), colors = n - 1;

    Layer low, high, group;
    low.name = names.low;
    high.name = names.high;
    group.name = names.group;
    for (Layer* l : {&low, &high}) {
        l->x = source.x;
        l->y = source.y;
        l->pixels = source.pixels;
        l->depth = 1;
    }
    high.blend = BlendMode::LinearLight;
    group.group = true;
    group.blend = BlendMode::PassThrough;
    applyFilter(low, doc.bounds(), Mask(), true, [&](FloatImage& px, int w, int h, int, int) { lowFrequency(px, w, h, split, !bytes); }, false,
                FilterReach::Layer, FilterExact{FilterSamples::Channels, {}, {}});

    // Le groupe est écrêté au calque quand celui-ci ne couvre pas tout (transparence, masque, opacité, mode, style) : l'image
    // reste la même. Il l'est aussi quand le calque l'est déjà, ou porte des calques écrêtés, dont il ne doit pas devenir la base.
    const int at = doc.active(), parent = doc.parentOf(at);
    const std::vector<int> siblings = doc.childrenOf(parent);
    const auto here = std::ranges::find(siblings, at);
    const bool base = here != siblings.end() && here + 1 != siblings.end() && doc.layer(*(here + 1)).clipped;
    bool covers = !source.mask && !source.vmask && !source.style && source.opacity == 255 && source.fillOpacity == 255 && source.blend == BlendMode::Normal;
    if (covers && !source.background) {
        const Rect all = doc.bounds();
        std::vector<uint8_t> row(static_cast<size_t>(all.w) * 4);
        for (int y = 0; covers && y < all.h; ++y) {
            source.pixels.readRect({all.x - source.x, all.y - source.y + y, all.w, 1}, row.data(), static_cast<std::ptrdiff_t>(row.size()));
            for (size_t i = 3; covers && i < row.size(); i += 4) covers = row[i] == 255;
        }
    }
    group.clipped = source.clipped || base || !covers;

    // Écrêtés à lui, les deux calques sont opaques là où il a des pixels : sa transparence ne compte qu'une fois
    const bool solid = !covers && !source.clipped;

    const Rect area = source.pixels.bounds();
    // 8 bits : le détail est exact quand l'écart est impair, (d + 255) / 2 étant alors entier. Sinon la basse change d'un
    // niveau, en damier : la somme redonne l'image au niveau près, sans l'éclaircir.
    if (bytes || solid)
        mapRows(low.pixels, color, area, [&](float* px, int count, int x, int y) {
            std::vector<float> from(static_cast<size_t>(count) * n);
            readRow(source.pixels, color, x, y, count, from.data());
            for (size_t i = 0; i < static_cast<size_t>(count); ++i) {
                if (px[i * n + colors] <= 0) continue;
                if (solid) px[i * n + colors] = 1;
                for (size_t c = 0; bytes && c < colors; ++c) {
                    const long a = std::lround(from[i * n + c] * 255);
                    long b = std::lround(px[i * n + c] * 255);
                    if (((a - b) & 1) == 0) b += b == 0 ? 1 : b == 255 ? -1 : ((x + static_cast<int>(i) + y) & 1) ? 1 : -1;
                    px[i * n + c] = static_cast<float>(b) / 255;
                }
            }
            return true;
        });
    mapRows(high.pixels, color, area, [&](float* px, int count, int x, int y) {
        std::vector<float> under(static_cast<size_t>(count) * n);
        readRow(low.pixels, color, x, y, count, under.data());
        for (size_t i = 0; i < static_cast<size_t>(count); ++i) {
            if (px[i * n + colors] <= 0) continue;
            for (size_t c = 0; c < colors; ++c) px[i * n + c] = (px[i * n + c] - under[i * n + c]) / 2 + 0.5f;
            if (solid) px[i * n + colors] = 1;
        }
        return true;
    });

    std::vector<Layer> made;
    made.push_back(std::move(low));
    made.push_back(std::move(high));
    made.push_back(std::move(group));
    if (!doc.insertLayers(std::move(made))) return false;
    const int top = doc.active();
    doc.setLayerSelected(top, false);
    doc.setActive(top - 2);
    return true;
}

int otherFrequency(const Document& doc)
{
    const Layer* active = doc.activeLayer();
    if (!active) return -1;
    const int at = doc.active(), group = active->group ? at : doc.parentOf(at);
    if (group < 0) return -1;
    // Reconnue à sa structure, pas aux noms, que l'on peut changer : un calque de pixels Normal en bas du groupe, et plus haut
    // un calque de pixels en Lumière linéaire
    const std::vector<int> inside = doc.childrenOf(group);
    if (inside.size() < 2 || !doc.layer(inside.front()).hasPixels() || doc.layer(inside.front()).blend != BlendMode::Normal) return -1;
    const auto high = std::find_if(inside.rbegin(), inside.rend(), [&](int i) { return doc.layer(i).hasPixels() && doc.layer(i).blend == BlendMode::LinearLight; });
    if (high == inside.rend()) return -1;
    return active->group || at == *high ? inside.front() : *high;
}

} // namespace img

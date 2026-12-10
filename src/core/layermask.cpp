#include "layermask.h"

#include <algorithm>
#include <vector>

namespace img {

namespace {

// Pose les valeurs v (une par pixel) d'un rectangle du document dans le masque.
void writeValues(LayerMask& m, Rect r, const uint8_t* v, std::ptrdiff_t stride)
{
    std::vector<uint8_t> row(static_cast<size_t>(r.w) * 4);
    for (int y = 0; y < r.h; ++y) {
        const uint8_t* in = v + y * stride;
        for (int x = 0; x < r.w; ++x) {
            uint8_t* p = row.data() + static_cast<size_t>(x) * 4;
            p[0] = p[1] = p[2] = in[x];
            p[3] = 255;
        }
        m.pixels.writeRect({r.x - m.x, r.y + y - m.y, r.w, 1}, row.data(), static_cast<std::ptrdiff_t>(r.w) * 4);
    }
    m.pixels.pruneEmpty();
}

} // namespace

LayerMask maskFromSelection(const Mask& selection, bool reveal)
{
    LayerMask m(reveal ? 0 : 255);
    const Rect b = selection.bounds();
    if (b.empty()) return m;
    std::vector<uint8_t> v(static_cast<size_t>(b.w) * b.h);
    for (int y = 0; y < b.h; ++y) {
        uint8_t* row = v.data() + static_cast<size_t>(y) * b.w;
        selection.readRow(b.y + y, b.x, b.w, row);
        if (!reveal)
            for (int x = 0; x < b.w; ++x) row[x] = static_cast<uint8_t>(255 - row[x]);
    }
    writeValues(m, b, v.data(), b.w);
    return m;
}

LayerMask maskFromTransparency(Layer& layer)
{
    LayerMask m(0);
    m.x = layer.x;
    m.y = layer.y;
    for (const auto& [key, t] : layer.pixels.tiles()) {
        const int tx = tileKeyX(key), ty = tileKeyY(key);
        auto gray = std::make_shared<Tile>();
        Tile& px = layer.pixels.writable(tx, ty);
        for (size_t i = 0; i < px.px.size(); i += 4) {
            const unsigned a = px.px[i + 3];
            gray->px[i] = gray->px[i + 1] = gray->px[i + 2] = static_cast<uint8_t>(a);
            gray->px[i + 3] = 255;
            if (a == 0 || a == 255) continue;
            // Les couleurs perdent leur prémultiplication : le pixel devient opaque
            for (int k = 0; k < 3; ++k) px.px[i + k] = static_cast<uint8_t>(std::min(255u, (px.px[i + k] * 255u + a / 2) / a));
            px.px[i + 3] = 255;
        }
        m.pixels.setTile(tx, ty, std::move(gray));
    }
    m.pixels.pruneEmpty();
    return m;
}

void readMaskRow(const LayerMask& mask, int x, int y, int n, uint8_t* out)
{
    std::vector<uint8_t> row(static_cast<size_t>(n) * 4);
    mask.pixels.readRect({x - mask.x, y - mask.y, n, 1}, row.data(), static_cast<std::ptrdiff_t>(n) * 4);
    for (int i = 0; i < n; ++i) out[i] = row[static_cast<size_t>(i) * 4];
}

void applyLayerMask(Layer& layer)
{
    if (!layer.mask) return;
    const LayerMask m = std::move(*layer.mask);
    layer.mask.reset();
    if (!m.enabled) return;
    std::vector<uint8_t> v(kTile);
    std::vector<uint64_t> emptied;
    for (const auto& [key, t] : layer.pixels.tiles()) {
        const int tx = tileKeyX(key), ty = tileKeyY(key);
        Tile& px = layer.pixels.writable(tx, ty);
        for (int y = 0; y < kTile; ++y) {
            readMaskRow(m, layer.x + tx * kTile, layer.y + ty * kTile + y, kTile, v.data());
            uint8_t* p = px.at(0, y);
            for (int x = 0; x < kTile; ++x, p += 4)
                if (v[static_cast<size_t>(x)] != 255)
                    for (int k = 0; k < 4; ++k) p[k] = mul255(p[k], v[static_cast<size_t>(x)]);
        }
    }
    layer.pixels.pruneEmpty();
}

Mask selectionFromMask(const LayerMask& mask, int width, int height)
{
    if (width <= 0 || height <= 0) return {};
    std::vector<uint8_t> v(static_cast<size_t>(width) * height);
    for (int y = 0; y < height; ++y) readMaskRow(mask, 0, y, width, v.data() + static_cast<size_t>(y) * width);
    return Mask::fromBytes(width, height, v.data(), width);
}

Mask selectionFromLayer(const Layer& layer, int width, int height)
{
    if (width <= 0 || height <= 0) return {};
    std::vector<uint8_t> v(static_cast<size_t>(width) * height), row(static_cast<size_t>(width) * 4);
    for (int y = 0; y < height; ++y) {
        layer.pixels.readRect({-layer.x, y - layer.y, width, 1}, row.data(), static_cast<std::ptrdiff_t>(width) * 4);
        for (int x = 0; x < width; ++x) v[static_cast<size_t>(y) * width + x] = row[static_cast<size_t>(x) * 4 + 3];
    }
    return Mask::fromBytes(width, height, v.data(), width);
}

Layer maskAsLayer(const LayerMask& mask)
{
    Layer d;
    d.x = mask.x;
    d.y = mask.y;
    const uint8_t out = mask.outside();
    for (const auto& [key, t] : mask.pixels.tiles()) {
        auto diff = std::make_shared<Tile>();
        for (size_t i = 0; i < t->px.size(); i += 4) diff->px[i + 3] = static_cast<uint8_t>(out == 255 ? 255 - t->px[i] : t->px[i]);
        d.pixels.setTile(tileKeyX(key), tileKeyY(key), std::move(diff));
    }
    d.pixels.pruneEmpty();
    return d;
}

void setMaskFromLayer(LayerMask& mask, const Layer& diff)
{
    const uint8_t out = mask.outside();
    mask.pixels.clear();
    mask.x = diff.x;
    mask.y = diff.y;
    for (const auto& [key, t] : diff.pixels.tiles()) {
        auto gray = std::make_shared<Tile>();
        for (size_t i = 0; i < t->px.size(); i += 4) {
            const uint8_t a = t->px[i + 3];
            gray->px[i] = gray->px[i + 1] = gray->px[i + 2] = static_cast<uint8_t>(out == 255 ? 255 - a : a);
            gray->px[i + 3] = 255;
        }
        mask.pixels.setTile(tileKeyX(key), tileKeyY(key), std::move(gray));
    }
    mask.pixels.pruneEmpty();
}

Rgba8 maskGray(Rgba8 c)
{
    // Luminosité (Rec. 601), le gris que Photoshop prend pour une couleur peinte sur un masque
    const unsigned g = (299u * c.r + 587u * c.g + 114u * c.b + 500u) / 1000u;
    return {static_cast<uint8_t>(g), static_cast<uint8_t>(g), static_cast<uint8_t>(g), 255};
}

} // namespace img

#include "pixelsource.h"

#include "document.h"
#include "paintnative.h"

#include <algorithm>

namespace img {

void convertPixel(const DocumentColor& from, const float* px, const DocumentColor& to, float* out)
{
    std::array<float, 4> v = pixelToRgba(from.format, px, from.cmyk.get());
    const bool was = linearLight(from.format), now = linearLight(to.format);
    if (was != now)
        for (size_t i = 0; i < 3; ++i) v[i] = was ? linearToSrgb(std::max(v[i], 0.f)) : srgbToLinear(v[i]);
    const PaintColor p = PaintColor::of(to, v);
    std::copy_n(p.native.begin(), to.format.channels(), out);
}

Plane mergedPlane(const Document& doc)
{
    Plane image;
    const Rect b = doc.bounds();
    if (!doc.color.format.plainRgb8()) {
        image.pixels = doc.nativePixels(b, false);
        return image;
    }
    std::vector<uint8_t> px(static_cast<size_t>(b.w) * static_cast<size_t>(b.h) * 4);
    doc.composite(b, px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
    image.pixels.writeRect(b, px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
    return image;
}

PixelSource PixelSource::of(Plane plane)
{
    const auto image = std::make_shared<const Plane>(std::move(plane));
    Rgba rgba = [image](int x, int y) { return image->pixelAt(x, y); };
    const std::shared_ptr<const DocumentColor> own = image->pixels.color();
    if (!own) return PixelSource(std::move(rgba));
    // Les pixels demandés se suivent : la dernière tuile lue et la dernière comparaison des formats sont gardées
    struct Last {
        uint64_t key = 0;
        bool known = false;
        std::shared_ptr<const NativePixels> tile;
        const DocumentColor* color = nullptr;
        bool same = false;
    };
    const auto last = std::make_shared<Last>();
    Exact exact = [image, own, last](const DocumentColor& c, int x, int y, float* px) {
        const int lx = x - image->x, ly = y - image->y, tx = floorDiv(lx, kTile), ty = floorDiv(ly, kTile);
        const uint64_t key = tileKey(tx, ty);
        if (!last->known || last->key != key) {
            last->tile = nativeOf(image->pixels, tx, ty, *own);
            last->key = key;
            last->known = true;
        }
        if (last->color != &c) {
            last->color = &c;
            last->same = &c == own.get() || c == *own;
        }
        std::fill_n(px, c.format.channels(), 0.f);
        if (!last->tile) return;
        const uint8_t* in = last->tile->at(lx - tx * kTile, ly - ty * kTile);
        float v[5] = {};
        const int n = own->format.channels();
        for (int i = 0; i < n; ++i) v[i] = readSample(in, own->format.sample, i);
        if (last->same) std::copy_n(v, n, px);
        else if (v[n - 1] > 0.f) convertPixel(*own, v, c, px);
    };
    return {std::move(rgba), std::move(exact)};
}

void PixelSource::read(const DocumentColor& c, int x, int y, float* px) const
{
    if (exact_) return exact_(c, x, y, px);
    const Rgba8 p = rgba_(x, y);
    std::fill_n(px, c.format.channels(), 0.f);
    if (!p.a) return;
    if (lastFor_ != &c || last_ != p) {
        lastPx_ = PaintColor::fromProxy(c, p).native;
        lastFor_ = &c;
        last_ = p;
    }
    std::copy_n(lastPx_.begin(), c.format.channels(), px);
}

} // namespace img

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

PixelClip copyPixels(const Plane& image, Rect r, const Mask& selection)
{
    PixelClip clip;
    const std::shared_ptr<const DocumentColor> c = image.pixels.color();
    if (!c || r.empty()) return clip;
    const auto n = static_cast<size_t>(c->format.channels());
    std::vector<float> px(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * n);
    readNative(image.pixels, *c, r.translated(-image.x, -image.y), px.data());
    for (int y = 0; y < r.h && !selection.empty(); ++y)
        for (int x = 0; x < r.w; ++x) {
            float* p = &px[(static_cast<size_t>(y) * static_cast<size_t>(r.w) + static_cast<size_t>(x)) * n];
            p[n - 1] *= static_cast<float>(selection.at(r.x + x, r.y + y)) / 255.f;
            if (p[n - 1] <= 0.f) std::fill_n(p, n, 0.f);
        }
    clip.plane.x = r.x;
    clip.plane.y = r.y;
    clip.plane.pixels.setColor(c);
    writeNative(clip.plane.pixels, *c, {0, 0, r.w, r.h}, px.data());
    clip.size = {0, 0, r.w, r.h};
    return clip;
}

void pastePixels(Plane& layer, const DocumentColor& c, const PixelClip& clip)
{
    const PixelSource from = PixelSource::of(clip.plane);
    const auto n = static_cast<size_t>(c.format.channels());
    std::vector<float> px(static_cast<size_t>(clip.size.w) * static_cast<size_t>(clip.size.h) * n);
    for (int y = 0; y < clip.size.h; ++y)
        for (int x = 0; x < clip.size.w; ++x)
            from.read(c, clip.plane.x + x, clip.plane.y + y, &px[(static_cast<size_t>(y) * static_cast<size_t>(clip.size.w) + static_cast<size_t>(x)) * n]);
    writeNative(layer.pixels, c, clip.size, px.data());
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
            last->same = c.format == own->format; // deux documents du même format : les encres mêmes, quel que soit leur profil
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

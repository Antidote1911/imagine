#include "movepixels.h"

#include "fill.h"

#include <algorithm>
#include <vector>

namespace img {

LiftedPixels liftSelection(const Plane& layer, const Mask& selection, bool duplicate, std::optional<Rgba8> hole, Rect docBounds)
{
    LiftedPixels l;
    l.rest.x = layer.x;
    l.rest.y = layer.y;
    l.rest.pixels = layer.pixels;
    l.selection = selection;
    l.bounds = selection.bounds().intersected(layer.bounds());
    if (l.bounds.empty()) return l;
    const Rect b = l.bounds;
    std::vector<uint8_t> px(static_cast<size_t>(b.w) * b.h * 4);
    layer.pixels.readRect(b.translated(-layer.x, -layer.y), px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
    maskPixels(px.data(), b, static_cast<std::ptrdiff_t>(b.w) * 4, selection);
    l.lifted.pixels.writeRect(b, px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
    l.lifted.pixels.pruneEmpty();
    l.bounds = l.lifted.bounds().intersected(b);
    if (!duplicate) {
        if (hole) fillColor(l.rest, docBounds, *hole, selection, {});
        else clearPixels(l.rest, b, selection);
    }
    return l;
}

Rect placeLifted(Plane& out, const LiftedPixels& l, int dx, int dy)
{
    out.x = l.rest.x;
    out.y = l.rest.y;
    out.pixels = l.rest.pixels;
    if (l.bounds.empty()) return {};
    const Rect src = l.bounds, dst = src.translated(dx, dy);
    std::vector<uint8_t> top(static_cast<size_t>(src.w) * src.h * 4), under(top.size());
    l.lifted.pixels.readRect(src, top.data(), static_cast<std::ptrdiff_t>(src.w) * 4);
    const Rect local = dst.translated(-out.x, -out.y);
    out.pixels.readRect(local, under.data(), static_cast<std::ptrdiff_t>(src.w) * 4);
    // Les pixels soulevés par-dessus (Normal, prémultiplié)
    for (size_t i = 0; i < top.size(); i += 4) {
        const int a = top[i + 3];
        if (!a) continue;
        for (int k = 0; k < 4; ++k) under[i + k] = static_cast<uint8_t>(top[i + k] + (under[i + k] * (255 - a) + 127) / 255);
    }
    out.pixels.writeRect(local, under.data(), static_cast<std::ptrdiff_t>(src.w) * 4);
    out.pixels.pruneEmpty();
    return src.united(dst);
}

Mask translateMask(const Mask& m, int dx, int dy)
{
    const int w = m.width(), h = m.height();
    if (m.empty() || (dx == 0 && dy == 0)) return m;
    const Rect b = m.bounds();
    const Rect to = b.translated(dx, dy).intersected({0, 0, w, h});
    if (to.empty()) return Mask(w, h);
    std::vector<uint8_t> v(static_cast<size_t>(w) * h, 0);
    for (int y = to.y; y < to.y + to.h; ++y) m.readRow(y - dy, to.x - dx, to.w, v.data() + static_cast<size_t>(y) * w + to.x);
    return Mask::fromBytes(w, h, v.data(), w);
}

} // namespace img

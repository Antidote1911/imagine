#include "movepixels.h"

#include "fill.h"
#include "nativepixels.h"
#include "transform.h"

#include <algorithm>
#include <vector>

namespace img {

Plane selectedPixels(const Plane& layer, const Mask& selection, Rect b, bool coverage)
{
    Plane out;
    if (b.empty()) return out;
    if (const auto& color = layer.pixels.color()) {
        // Valeurs exactes : la sélection ne dose que l'alpha
        out.pixels.setColor(color);
        const auto n = static_cast<size_t>(color->format.channels());
        std::vector<float> px(static_cast<size_t>(b.w) * static_cast<size_t>(b.h) * n);
        readNative(layer.pixels, *color, b.translated(-layer.x, -layer.y), px.data());
        std::vector<uint8_t> cover(static_cast<size_t>(b.w));
        for (int y = 0; y < b.h; ++y) {
            if (selection.empty()) std::ranges::fill(cover, uint8_t(255));
            else selection.readRow(b.y + y, b.x, b.w, cover.data());
            float* o = px.data() + static_cast<size_t>(y) * static_cast<size_t>(b.w) * n;
            for (size_t x = 0; x < cover.size(); ++x, o += n) {
                if (cover[x]) o[n - 1] = coverage ? std::min(o[n - 1], cover[x] / 255.f) : o[n - 1] * (cover[x] / 255.f);
                else std::fill_n(o, n, 0.f);
            }
        }
        writeNative(out.pixels, *color, b, px.data());
    } else {
        std::vector<uint8_t> px(static_cast<size_t>(b.w) * b.h * 4);
        layer.pixels.readRect(b.translated(-layer.x, -layer.y), px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
        maskPixels(px.data(), b, static_cast<std::ptrdiff_t>(b.w) * 4, selection, coverage);
        out.pixels.writeRect(b, px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
    }
    out.pixels.pruneEmpty();
    return out;
}

LiftedPixels liftSelection(const Plane& layer, const Mask& selection, bool duplicate, std::optional<Rgba8> hole, Rect docBounds)
{
    LiftedPixels l;
    l.rest.x = layer.x;
    l.rest.y = layer.y;
    l.rest.pixels = layer.pixels;
    l.selection = selection;
    // Un masque ou une couche a une valeur partout : la sélection en soulève aussi la valeur par défaut
    l.bounds = layer.pixels.fillValue().a ? selection.bounds() : selection.bounds().intersected(layer.bounds());
    if (l.bounds.empty()) return l;
    const Rect b = l.bounds;
    l.lifted = selectedPixels(layer, selection, b);
    l.bounds = l.lifted.bounds().intersected(b);
    if (!duplicate) {
        if (hole) fillColor(l.rest, docBounds, *hole, selection, {});
        else clearPixels(l.rest, b, selection, true);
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
    if (out.pixels.color()) {
        Plane moved = l.lifted;
        moved.x += dx;
        moved.y += dy;
        compositeOver(out, moved);
        return src.united(dst);
    }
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

// Le reste de v par n, de 0 à n - 1
static int within(int v, int n) { return (v % n + n) % n; }

Rect placeLiftedWrapped(Plane& out, const LiftedPixels& l, int dx, int dy, Rect canvas)
{
    dx = within(dx, canvas.w);
    dy = within(dy, canvas.h);
    LiftedPixels piece;
    piece.rest = l.rest;
    out.x = l.rest.x;
    out.y = l.rest.y;
    out.pixels = l.rest.pixels;
    for (const int sy : {dy, dy - canvas.h})
        for (const int sx : {dx, dx - canvas.w}) {
            // La part des pixels qui tombe dans l'image à ce pas
            piece.bounds = l.bounds.translated(sx, sy).intersected(canvas).translated(-sx, -sy);
            if (piece.bounds.empty()) continue;
            piece.lifted = selectedPixels(l.lifted, {}, piece.bounds);
            placeLifted(out, piece, sx, sy);
            piece.rest.pixels = out.pixels;
        }
    return l.bounds.empty() ? Rect{} : canvas;
}

Mask wrapMask(const Mask& m, int dx, int dy)
{
    if (m.empty()) return m;
    const int w = m.width(), h = m.height();
    dx = within(dx, w);
    dy = within(dy, h);
    if (dx == 0 && dy == 0) return m;
    std::vector<uint8_t> v(static_cast<size_t>(w) * static_cast<size_t>(h), 0);
    const Rect b = m.bounds();
    for (int y = b.y; y < b.bottom(); ++y) {
        uint8_t* row = v.data() + static_cast<size_t>((y + dy) % h) * static_cast<size_t>(w);
        m.readRow(y, w - dx, dx, row);
        m.readRow(y, 0, w - dx, row + dx);
    }
    return Mask::fromBytes(w, h, v.data(), w);
}

Mask translateMask(const Mask& m, int dx, int dy)
{
    return m.empty() || (dx == 0 && dy == 0) ? m : placeMask(m, dx, dy, m.width(), m.height());
}

Mask placeMask(const Mask& m, int dx, int dy, int w, int h)
{
    const Rect b = m.bounds();
    const Rect to = b.translated(dx, dy).intersected({0, 0, w, h});
    if (to.empty()) return Mask(w, h);
    std::vector<uint8_t> v(static_cast<size_t>(w) * h, 0);
    for (int y = to.y; y < to.y + to.h; ++y) m.readRow(y - dy, to.x - dx, to.w, v.data() + static_cast<size_t>(y) * w + to.x);
    return Mask::fromBytes(w, h, v.data(), w);
}

} // namespace img

#include "outlinefill.h"

#include "document.h"
#include "readout.h"
#include "selectmodify.h"

#include <algorithm>
#include <cmath>

namespace img {

namespace {

// Garder assez de marge au-delà du document pour ne pas tracer le long du bord de la toile.
Rect outlineWindow(Rect canvas, const std::vector<PointF>& points, int margin)
{
    float l = points.front().x, r = l, t = points.front().y, b = t;
    for (const PointF& p : points) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) return {};
        l = std::min(l, p.x);
        r = std::max(r, p.x);
        t = std::min(t, p.y);
        b = std::max(b, p.y);
    }
    const auto bound = [margin](double x, int length) { return static_cast<int>(std::clamp(x, -double(margin), double(length + margin))); };
    const int x0 = bound(std::floor(l) - margin, canvas.w), y0 = bound(std::floor(t) - margin, canvas.h);
    const int x1 = bound(std::ceil(r) + margin, canvas.w), y1 = bound(std::ceil(b) + margin, canvas.h);
    return {x0, y0, x1 - x0, y1 - y0};
}

// Un bord net doit rester net aux angles, y compris si la distance au pixel le plus proche
// n'est pas entière. La moitié impaire d'une largeur centrée se trouve à l'intérieur.
Mask outlineBand(const Mask& inside, int width, int location)
{
    const int out = location == 0 ? 0 : location == 2 ? width : width / 2;
    const int in = width - out;
    bool hard = true;
    for (int y = 0; hard && y < inside.tilesY(); ++y)
        for (int x = 0; hard && x < inside.tilesX(); ++x)
            if (const auto* t = inside.tile(x, y))
                hard = std::none_of(t->v.begin(), t->v.end(), [](uint8_t v) { return v && v < 255; });
    const Mask outer = out ? expandRound(inside, out, true) : inside;
    const Mask inner = in ? contractRound(inside, in, true) : inside;
    const int w = inside.width(), h = inside.height();
    std::vector<uint8_t> v(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int a = outer.at(x, y), b = inner.at(x, y);
            v[static_cast<size_t>(y) * w + x] = hard ? (a > 0 && b < 128 ? 255 : 0) : static_cast<uint8_t>(std::max(0, a - b));
        }
    return Mask::fromBytes(w, h, v.data(), w);
}

// Appliquer la sélection à la couverture par multiplication. En mode Fondu la décision porte sur cette
// couverture et l'opacité ensemble, dans les coordonnées du document, y compris pour un calque décalé.
Mask clipped(const Mask& local, Rect window, const Document& doc, const FillOptions& paint)
{
    const Rect r = local.bounds().translated(window.x, window.y).intersected(doc.bounds());
    if (r.empty()) return {};
    Mask mask(doc.width(), doc.height());
    for (int ty = r.y / kTile; ty <= (r.bottom() - 1) / kTile; ++ty)
        for (int tx = r.x / kTile; tx <= (r.right() - 1) / kTile; ++tx) {
            const Rect part = r.intersected({tx * kTile, ty * kTile, kTile, kTile});
            auto tile = std::make_shared<MaskTile>();
            for (int y = part.y; y < part.bottom(); ++y)
                for (int x = part.x; x < part.right(); ++x) {
                    const uint8_t m = local.at(x - window.x, y - window.y);
                    if (!m) continue;
                    const uint8_t s = doc.hasSelection() ? doc.selection().at(x, y) : 255;
                    uint8_t v = mul255(m, s);
                    if (paint.mode == BlendMode::Dissolve) {
                        const float level = std::floor(paint.opacity * m * s / 255.f + 0.5001f);
                        v = std::floor((fillDither(x, y) + 0.5f) * 255) + 1 <= level ? 255 : 0;
                    }
                    tile->v[static_cast<size_t>(y % kTile) * kTile + x % kTile] = v;
                }
            mask.setTile(tx, ty, std::move(tile));
        }
    mask.normalize();
    return mask;
}

// Comme la pipette, pondérer par l'alpha et arrondir à la précision du document. La moyenne porte sur
// l'intérieur avant le contour progressif, même si le trait le recouvre ensuite.
std::optional<Readout> averageInside(const Document& doc, const Mask& inside, Rect window, bool all)
{
    const Rect r = inside.bounds().translated(window.x, window.y).intersected(doc.bounds());
    if (r.empty() || (!all && !doc.activeLayer())) return {};
    DocumentColor c = doc.color;
    // Le CMJN se lit en RVB pour éviter un aller-retour par le profil. En Lab la moyenne porte
    // sur les trois composantes Lab, comme dans la pipette.
    if (c.format.mode != ColorMode::Lab) c.format.mode = ColorMode::Rgb;
    const size_t n = static_cast<size_t>(r.w) * r.h;
    std::vector<float> px(4 * n);
    if (all) doc.compositeNative(r, px.data());
    else doc.layerNative(doc.active(), r, px.data());
    if (c.format.mode == ColorMode::Lab)
        for (size_t j = 0; j < px.size(); j += 4)
            pixelFromRgba(c.format, {px[j], px[j + 1], px[j + 2], px[j + 3]}, px.data() + j);
    size_t i = 3;
    for (int y = r.y; y < r.bottom(); ++y)
        for (int x = r.x; x < r.right(); ++x, i += 4) {
            const int s = doc.hasSelection() ? doc.selection().at(x, y) : 255;
            px[i] *= static_cast<float>(inside.at(x - window.x, y - window.y) * s) / (255.f * 255.f);
        }
    return averageReadout(c, px.data(), n);
}

bool canPaintBehind(const Plane& target, const Mask& mask)
{
    const Rect r = mask.bounds();
    std::vector<float> row(static_cast<size_t>(r.w) * 4);
    for (int y = r.y; y < r.bottom(); ++y) {
        readRgba(target.pixels, target.pixels.color().get(), {r.x - target.x, y - target.y, r.w, 1}, row.data());
        for (int x = 0; x < r.w; ++x)
            if (row[static_cast<size_t>(x) * 4 + 3] < 1.f && mask.at(r.x + x, y)) return true;
    }
    return false;
}

} // namespace

OutlineResult outlineFill(Plane& target, const Document& doc, const std::vector<PointF>& points, Rgba8 foreground,
                          Rgba8 background, const OutlineFillOptions& o)
{
    if (points.size() < 3 || !(o.paint.opacity > 0) || !std::isfinite(o.feather)) return {};
    const bool fill = o.style != OutlineFillOptions::Style::Stroke, stroke = o.style != OutlineFillOptions::Style::Fill;
    const bool average = fill && o.average && o.paint.mode != BlendMode::Clear;
    const int width = stroke ? std::clamp(o.width, 1, 250) : 0;
    const float feather = std::clamp(o.feather, 0.f, 250.f);
    const int reach = static_cast<int>(std::ceil(3 * std::max(feather, 1.f)));
    const Rect window = outlineWindow(doc.bounds(), points, width + reach + 2);
    if (window.intersected(doc.bounds()).empty()) return {};
    // La sélection est en tuiles mais les distances et le flou ont des tampons denses. Compter aussi
    // leurs halos et le nombre d'arêtes parcourues sur chaque ligne avant toute allocation.
    const uint64_t halo = std::max(width + 1, feather > 0 ? 2 * reach + 1 : 0);
    const uint64_t samples = uint64_t(window.w + 2 * halo) * (window.h + 2 * halo);
    const uint64_t bytes = 6 + (stroke ? 20 : 0) + (feather > 0 ? 8 : 0) + (average ? 32 : 0);
    constexpr uint64_t limit = sizeof(size_t) >= 8 ? 8ull << 30 : 2ull << 30;
    if (samples > limit / bytes || points.size() > (1ull << 28) / window.h / (o.antialias ? 4 : 1))
        return {{}, OutlineResult::TooLarge};
    std::vector<PointF> path;
    path.reserve(points.size());
    for (const PointF& p : points) path.push_back({p.x - float(window.x), p.y - float(window.y)});
    const Mask inside = Mask::polygon(window.w, window.h, path, o.antialias, Mask::Rule::Lasso);
    if (inside.empty()) return {};
    const auto region = [&](const Mask& shape) {
        return clipped(feather > 0 ? featherSelection(shape, feather, true) : shape, window, doc, o.paint);
    };
    const Mask body = fill ? region(inside) : Mask{};
    const Mask band = stroke ? region(outlineBand(inside, width, o.location)) : Mask{};
    if (body.empty() && band.empty()) return {};
    std::optional<Readout> mean;
    if (average) {
        mean = averageInside(doc, inside, window, o.allLayers);
        if (!mean) return {{}, OutlineResult::NoSample};
    }
    FillOptions paint = o.paint;
    if (paint.mode == BlendMode::Dissolve) {
        paint.mode = BlendMode::Normal;
        paint.opacity = 1;
    }
    const auto apply = [&](const Mask& mask, Rgba8 color, bool useMean) -> Rect {
        if (mask.empty() || (!useMean && !color.a)) return {};
        if (paint.mode == BlendMode::Behind && (paint.preserveTransparency || !canPaintBehind(target, mask))) return {};
        if (useMean) {
            if (auto c = target.pixels.color()) {
                const auto& v = linearLight(c->format) ? mean->linear : mean->rgb;
                const PaintColor ink = PaintColor::of(*c, {v[0], v[1], v[2], 1});
                return paintRowsExact(target, mask.bounds(), mask, paint, PaintMix::Fill,
                                      [&](int, int, int n, PaintColor* out) { std::fill_n(out, n, ink); }, &ink);
            }
            const auto byte = [&](int i) { return static_cast<uint8_t>(std::lround(mean->rgb[i] * 255)); };
            color = {byte(0), byte(1), byte(2), 255};
        }
        return fillColor(target, mask.bounds(), color, mask, paint);
    };
    const Rect changed = apply(body, foreground, average);
    return {changed.united(apply(band, fill ? background : foreground, false))};
}

} // namespace img

#include "selectbrush.h"

#include "brush.h"
#include "layer.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace img {

bool selectionBrushCloses(const std::vector<PointF>& points, float size)
{
    if (points.size() < 3) return false;
    double x0 = std::numeric_limits<double>::max(), y0 = x0, x1 = std::numeric_limits<double>::lowest(), y1 = x1;
    for (const PointF& p : points) {
        x0 = std::min<double>(x0, p.x);
        y0 = std::min<double>(y0, p.y);
        x1 = std::max<double>(x1, p.x);
        y1 = std::max<double>(y1, p.y);
    }
    const double radius = ((x1 - x0) + (y1 - y0)) / 4.0;
    const double limit = 0.5 * radius + 0.7 * size - 6.0;
    return std::hypot(points.back().x - points.front().x, points.back().y - points.front().y) <= limit;
}

namespace {
BrushSettings selectionTip(float size, float hardness)
{
    BrushSettings b;
    b.size = std::max(size, 1.0f);
    b.hardness = std::clamp(hardness, 0.0f, 1.0f);
    b.opacity = b.flow = 1;
    b.spacing = 0.1f;
    b.pressureSize = b.pressureFlow = false;
    return b;
}
} // namespace

SelectionBrushStroke::SelectionBrushStroke(const Mask& old, int width, int height, float size, float hardness, float opacity, bool subtract)
    : base_(old), shown_(old.empty() ? Mask(width, height) : old), opacity_(std::clamp(opacity, 0.0f, 1.0f)), subtract_(subtract),
      stroke_(cover_, selectionTip(size, hardness), {255, 255, 255, 255}, false, {0, 0, width, height})
{
}

// Toujours composer sur la sélection du début. La couverture accumule les tampons, l'opacité
// ne s'applique qu'une fois, même lorsque le trait repasse plusieurs fois sur le même pixel.
void SelectionBrushStroke::compose(Rect area, const Mask* inside)
{
    area = area.intersected(shown_.extent());
    if (area.empty()) return;
    std::array<uint8_t, kTile * 4> row;
    for (int ty = area.y / kTile; ty <= (area.bottom() - 1) / kTile; ++ty)
        for (int tx = area.x / kTile; tx <= (area.right() - 1) / kTile; ++tx) {
            const int ox = tx * kTile, oy = ty * kTile;
            const Rect r = area.intersected({ox, oy, kTile, kTile});
            const auto* previous = shown_.tile(tx, ty);
            const auto* base = base_.empty() ? nullptr : base_.tile(tx, ty);
            if (subtract_ && !base) continue;
            auto next = previous ? std::make_shared<MaskTile>(*previous) : std::make_shared<MaskTile>();
            bool changed = false;
            for (int y = r.y; y < r.bottom(); ++y) {
                cover_.pixels.readRect({r.x, y, r.w, 1}, row.data(), kTile * 4);
                for (int x = r.x; x < r.right(); ++x) {
                    const size_t i = static_cast<size_t>(y - oy) * kTile + x - ox;
                    uint8_t c = row[static_cast<size_t>(x - r.x) * 4 + 3];
                    if (inside) c = std::max(c, inside->at(x, y));
                    const float a = base ? base->v[i] / 255.0f : 0.0f;
                    const float k = opacity_ * c / 255.0f;
                    const float v = subtract_ ? a * (1 - k) : a + k * (1 - a);
                    const auto byte = static_cast<uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255));
                    changed = changed || next->v[i] != byte;
                    next->v[i] = byte;
                }
            }
            if (changed) {
                if (subtract_ && std::ranges::all_of(next->v, [](uint8_t v) { return !v; })) next.reset();
                shown_.setTile(tx, ty, std::move(next));
            }
        }
}

Rect SelectionBrushStroke::add(PointF p, bool includeEndpoint)
{
    Rect changed = points_.empty() ? stroke_.begin(p.x, p.y, 1) : stroke_.lineTo(p.x, p.y, 1);
    points_.push_back(p);
    if (includeEndpoint && points_.size() == 2) changed = changed.united(endpoint());
    compose(changed);
    return changed;
}

Rect SelectionBrushStroke::endpoint()
{
    // Maj + clic termine la ligne sous le pointeur même si le dernier tampon s'arrête avant.
    const auto& b = stroke_.settings();
    const auto a = points_.front(), p = points_.back();
    const double step = std::max(0.1 * b.size, 0.5), rest = std::fmod(std::hypot(p.x - a.x, p.y - a.y), step);
    if (rest <= 1.0 / 256 || step - rest <= 1.0 / 256) return {};
    endpointAdded_ = true;
    return BrushStroke(cover_, b, {255, 255, 255, 255}, false, shown_.extent()).begin(p.x, p.y, 1);
}

Mask SelectionBrushStroke::finish()
{
    if (!subtract_ && selectionBrushCloses(points_, stroke_.settings().size)) {
        // Le remplissage de la boucle n'apparaît qu'au relâchement (PhotoCraft #20340).
        const auto first = points_.front();
        const Rect line = stroke_.lineTo(first.x, first.y, 1);
        const Mask inside = Mask::polygon(shown_.width(), shown_.height(), points_, true);
        compose(line.united(inside.bounds()), &inside);
    } else if (points_.size() == 2 && !endpointAdded_) compose(endpoint());
    shown_.normalize();
    return std::move(shown_);
}

Mask selectionBrushStroke(const Mask& old, int width, int height, const std::vector<PointF>& points, float size, float hardness, float opacity,
                          bool subtract)
{
    if (points.empty() || width <= 0 || height <= 0) return old;
    SelectionBrushStroke stroke(old, width, height, size, hardness, opacity, subtract);
    for (const auto& p : points) stroke.add(p);
    return stroke.finish();
}

} // namespace img

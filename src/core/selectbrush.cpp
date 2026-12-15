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

Mask selectionBrushStroke(const Mask& old, int width, int height, const std::vector<PointF>& points, float size, float hardness, float opacity,
                          bool subtract)
{
    if (points.empty() || width <= 0 || height <= 0) return old;
    const Rect canvas{0, 0, width, height};
    // Couverture : un trait blanc de la forme ronde (tampons tous les 10 %, ni lissage ni pression) sur un plan vide
    BrushSettings b;
    b.size = std::max(size, 1.0f);
    b.hardness = std::clamp(hardness, 0.0f, 1.0f);
    b.opacity = 1;
    b.flow = 1;
    b.spacing = 0.1f;
    b.pressureSize = b.pressureFlow = false;
    Plane cover;
    std::vector<PointF> pts = points;
    const bool closed = !subtract && selectionBrushCloses(points, size);
    if (closed) pts.push_back(points.front()); // l'écart se ferme par un trait droit jusqu'au départ
    {
        BrushStroke stroke(cover, b, Rgba8{255, 255, 255, 255}, false, canvas);
        stroke.begin(pts[0].x, pts[0].y, 1);
        for (size_t k = 1; k < pts.size(); ++k) stroke.lineTo(pts[k].x, pts[k].y, 1);
    }
    if (pts.size() == 2) {
        // Maj + clic : la ligne finit sous le pointeur, même quand le pas des tampons s'arrête avant
        const double step = std::max(0.1 * b.size, 0.5), rest = std::fmod(std::hypot(pts[1].x - pts[0].x, pts[1].y - pts[0].y), step);
        if (rest > 1.0 / 256 && step - rest > 1.0 / 256) BrushStroke(cover, b, Rgba8{255, 255, 255, 255}, false, canvas).begin(pts[1].x, pts[1].y, 1);
    }
    std::vector<uint8_t> c(static_cast<size_t>(width) * static_cast<size_t>(height), 0);
    {
        std::vector<uint8_t> row(static_cast<size_t>(width) * 4);
        for (int y = 0; y < height; ++y) {
            cover.pixels.readRect({-cover.x, y - cover.y, width, 1}, row.data(), static_cast<std::ptrdiff_t>(width) * 4);
            for (int x = 0; x < width; ++x) c[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)] = row[static_cast<size_t>(x) * 4 + 3];
        }
    }
    if (closed) {
        // L'intérieur de la ligne du trait (pair-impair), refermée jusqu'au départ
        const Mask inside = Mask::polygon(width, height, points, true);
        const Rect r = inside.bounds();
        for (int y = r.y; y < r.bottom(); ++y)
            for (int x = r.x; x < r.right(); ++x) {
                uint8_t& v = c[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)];
                v = std::max(v, inside.at(x, y));
            }
    }
    const float o = std::clamp(opacity, 0.0f, 1.0f);
    std::vector<uint8_t> out(c.size());
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const size_t i = static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x);
            const float a = old.empty() ? 0.0f : old.at(x, y) / 255.0f;
            const float k = o * c[i] / 255.0f;
            const float v = subtract ? a * (1 - k) : a + k * (1 - a);
            out[i] = static_cast<uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255));
        }
    return Mask::fromBytes(width, height, out.data(), width);
}

} // namespace img

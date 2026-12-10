#include "brush.h"

#include <cmath>

namespace img {

BrushStroke::BrushStroke(Layer& layer, const BrushSettings& settings, Rgba8 color, bool erase)
    : layer_(layer), base_(layer.pixels), s_(settings), color_(color), erase_(erase),
      cov_(static_cast<size_t>(layer.pixels.tilesX()) * layer.pixels.tilesY())
{
}

float BrushStroke::radiusFor(float pressure) const
{
    const float r = s_.size * 0.5f * (s_.pressureSize ? pressure : 1.0f);
    return std::max(r, 0.5f);
}

float BrushStroke::stepFor(float pressure) const
{
    return std::max(0.5f, 2 * radiusFor(pressure) * s_.spacing);
}

Rect BrushStroke::begin(float x, float y, float pressure)
{
    x_ = x;
    y_ = y;
    p_ = pressure;
    next_ = stepFor(pressure);
    return dab(x, y, pressure);
}

Rect BrushStroke::lineTo(float x, float y, float pressure)
{
    const float dx = x - x_, dy = y - y_;
    const float dist = std::hypot(dx, dy);
    Rect dirty;
    if (dist > 0) {
        float pos = next_;
        while (pos <= dist) {
            const float t = pos / dist;
            const float p = p_ + (pressure - p_) * t;
            dirty = dirty.united(dab(x_ + dx * t, y_ + dy * t, p));
            pos += stepFor(p);
        }
        next_ = pos - dist;
    }
    x_ = x;
    y_ = y;
    p_ = pressure;
    return dirty;
}

Rect BrushStroke::dab(float cx, float cy, float pressure)
{
    const float r = radiusFor(pressure);
    const float flow = std::clamp(s_.flow * (s_.pressureFlow ? pressure : 1.0f), 0.0f, 1.0f);
    const float inner = r * std::clamp(s_.hardness, 0.0f, 1.0f); // en deçà : pleine couverture
    const unsigned opacity = static_cast<unsigned>(std::clamp(s_.opacity, 0.0f, 1.0f) * 255.0f + 0.5f);

    const Rect box = Rect{static_cast<int>(std::floor(cx - r - 1)), static_cast<int>(std::floor(cy - r - 1)),
                          static_cast<int>(std::ceil(2 * r + 3)), static_cast<int>(std::ceil(2 * r + 3))}
                         .intersected(layer_.pixels.bounds());
    if (box.empty() || flow <= 0 || opacity == 0) return {};

    const int tilesX = layer_.pixels.tilesX();
    for (int ty = box.y / kTile; ty <= (box.bottom() - 1) / kTile; ++ty) {
        for (int tx = box.x / kTile; tx <= (box.right() - 1) / kTile; ++tx) {
            const Rect part = box.intersected({tx * kTile, ty * kTile, kTile, kTile});
            std::unique_ptr<Coverage>& cov = cov_[static_cast<size_t>(ty) * tilesX + tx];
            const Tile* base = base_.tile(tx, ty);
            Tile* out = nullptr; // demandée à la première écriture seulement

            for (int y = part.y; y < part.bottom(); ++y) {
                const float fy = y + 0.5f - cy;
                for (int x = part.x; x < part.right(); ++x) {
                    const float fx = x + 0.5f - cx;
                    const float d = std::sqrt(fx * fx + fy * fy);
                    float a = std::clamp(r + 0.5f - d, 0.0f, 1.0f); // bord lissé
                    if (a <= 0) continue;
                    if (d > inner && r > inner) {
                        const float t = 1 - (d - inner) / (r - inner);
                        if (t <= 0) continue;
                        a *= t * t * (3 - 2 * t);
                    }

                    if (!cov) cov = std::make_unique<Coverage>(Coverage{});
                    const int lx = x - tx * kTile, ly = y - ty * kTile;
                    uint16_t& c = (*cov)[static_cast<size_t>(ly) * kTile + lx];
                    const auto nc = static_cast<uint16_t>(c + (65535 - c) * a * flow + 0.5f);
                    if (nc == c) continue;
                    c = nc;

                    if (!out) out = &layer_.pixels.writable(tx, ty);
                    uint8_t* px = out->at(lx, ly);
                    static constexpr uint8_t kEmpty[4] = {0, 0, 0, 0};
                    const uint8_t* bp = base ? base->at(lx, ly) : kEmpty;
                    const unsigned k = mul255(c >> 8, opacity);
                    if (erase_) {
                        const unsigned inv = 255 - k;
                        px[0] = mul255(bp[0], inv);
                        px[1] = mul255(bp[1], inv);
                        px[2] = mul255(bp[2], inv);
                        px[3] = mul255(bp[3], inv);
                    } else {
                        const unsigned sa = mul255(color_.a, k), inv = 255 - sa;
                        px[0] = static_cast<uint8_t>(mul255(color_.r, sa) + mul255(bp[0], inv));
                        px[1] = static_cast<uint8_t>(mul255(color_.g, sa) + mul255(bp[1], inv));
                        px[2] = static_cast<uint8_t>(mul255(color_.b, sa) + mul255(bp[2], inv));
                        px[3] = static_cast<uint8_t>(sa + mul255(bp[3], inv));
                    }
                }
            }
        }
    }
    return box;
}

} // namespace img

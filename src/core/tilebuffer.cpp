#include "tilebuffer.h"

#include <cstring>

namespace img {

TileBuffer::TileBuffer(int width, int height)
    : w_(std::max(width, 0)), h_(std::max(height, 0)), tx_((w_ + kTile - 1) / kTile), ty_((h_ + kTile - 1) / kTile),
      tiles_(static_cast<size_t>(tx_) * ty_)
{
}

Tile& TileBuffer::writable(int tx, int ty)
{
    std::shared_ptr<Tile>& t = tiles_[index(tx, ty)];
    if (!t) t = std::make_shared<Tile>();
    else if (t.use_count() > 1) t = std::make_shared<Tile>(*t);
    return *t;
}

Rgba8 TileBuffer::pixel(int x, int y) const
{
    if (x < 0 || y < 0 || x >= w_ || y >= h_) return {};
    const Tile* t = tile(x / kTile, y / kTile);
    if (!t) return {};
    const uint8_t* p = t->at(x % kTile, y % kTile);
    return {p[0], p[1], p[2], p[3]};
}

void TileBuffer::fill(Rgba8 c)
{
    if (c.a == 0) {
        clear();
        return;
    }
    // Une seule tuile partagée par toutes les cases : la copie à l'écriture fera le reste.
    auto t = std::make_shared<Tile>();
    for (size_t i = 0; i < t->px.size(); i += 4) {
        t->px[i] = c.r;
        t->px[i + 1] = c.g;
        t->px[i + 2] = c.b;
        t->px[i + 3] = c.a;
    }
    for (auto& slot : tiles_) slot = t;
}

void TileBuffer::clear()
{
    for (auto& slot : tiles_) slot.reset();
}

void TileBuffer::readRect(Rect r, uint8_t* dst, std::ptrdiff_t stride) const
{
    r = r.intersected(bounds());
    if (r.empty()) return;
    for (int ty = r.y / kTile; ty <= (r.bottom() - 1) / kTile; ++ty) {
        for (int tx = r.x / kTile; tx <= (r.right() - 1) / kTile; ++tx) {
            const Rect part = r.intersected({tx * kTile, ty * kTile, kTile, kTile});
            const Tile* t = tile(tx, ty);
            for (int y = part.y; y < part.bottom(); ++y) {
                uint8_t* out = dst + (y - r.y) * stride + static_cast<std::ptrdiff_t>(part.x - r.x) * 4;
                if (t) std::memcpy(out, t->at(part.x - tx * kTile, y - ty * kTile), static_cast<size_t>(part.w) * 4);
                else std::memset(out, 0, static_cast<size_t>(part.w) * 4);
            }
        }
    }
}

void TileBuffer::writeRect(Rect r, const uint8_t* src, std::ptrdiff_t stride)
{
    const Rect full = r;
    r = r.intersected(bounds());
    if (r.empty()) return;
    for (int ty = r.y / kTile; ty <= (r.bottom() - 1) / kTile; ++ty) {
        for (int tx = r.x / kTile; tx <= (r.right() - 1) / kTile; ++tx) {
            const Rect part = r.intersected({tx * kTile, ty * kTile, kTile, kTile});
            Tile& t = writable(tx, ty);
            for (int y = part.y; y < part.bottom(); ++y) {
                const uint8_t* in = src + (y - full.y) * stride + static_cast<std::ptrdiff_t>(part.x - full.x) * 4;
                std::memcpy(t.at(part.x - tx * kTile, y - ty * kTile), in, static_cast<size_t>(part.w) * 4);
            }
        }
    }
}

size_t TileBuffer::allocatedTiles() const
{
    size_t n = 0;
    for (const auto& t : tiles_) n += t ? 1 : 0;
    return n;
}

} // namespace img

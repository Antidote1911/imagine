#include "tilebuffer.h"

#include "nativepixels.h"

#include <atomic>
#include <cstring>
#include <iterator>
#include <vector>

namespace img {

namespace {
Rect tileRect(int tx, int ty)
{
    return {tx * kTile, ty * kTile, kTile, kTile};
}

void setPixels(uint8_t* p, size_t n, Rgba8 c)
{
    if (c == Rgba8{}) {
        std::memset(p, 0, n * 4);
        return;
    }
    for (size_t i = 0; i < n; ++i, p += 4) {
        p[0] = c.r;
        p[1] = c.g;
        p[2] = c.b;
        p[3] = c.a;
    }
}
} // namespace

void TileBuffer::touch()
{
    static std::atomic<uint64_t> next{0};
    rev_ = ++next;
}

Tile& TileBuffer::writable(int tx, int ty)
{
    touch();
    std::shared_ptr<Tile>& t = tiles_[tileKey(tx, ty)];
    if (!t) {
        t = std::make_shared<Tile>();
        if (fill_ != Rgba8{}) setPixels(t->px.data(), static_cast<size_t>(kTile) * kTile, fill_);
    } else if (t.use_count() > 1) t = std::make_shared<Tile>(*t);
    // L'appelant va changer px : retenir l'image à laquelle les valeurs exactes correspondent
    if (t->native && !t->nativeProxy) t->nativeProxy = std::make_shared<const std::array<uint8_t, kTile * kTile * 4>>(t->px);
    return *t;
}

void TileBuffer::setTile(int tx, int ty, std::shared_ptr<Tile> tile)
{
    touch();
    if (tile) tiles_[tileKey(tx, ty)] = std::move(tile);
    else tiles_.erase(tileKey(tx, ty));
}

Rgba8 TileBuffer::pixel(int x, int y) const
{
    const int tx = floorDiv(x, kTile), ty = floorDiv(y, kTile);
    const Tile* t = tile(tx, ty);
    if (!t) return fill_;
    const uint8_t* p = t->at(x - tx * kTile, y - ty * kTile);
    return {p[0], p[1], p[2], p[3]};
}

void TileBuffer::fillRect(Rect r, Rgba8 c)
{
    if (r.empty()) return;
    touch();
    std::shared_ptr<Tile> solid; // partagée par toutes les tuiles entièrement couvertes
    for (int ty = floorDiv(r.y, kTile); ty <= floorDiv(r.bottom() - 1, kTile); ++ty) {
        for (int tx = floorDiv(r.x, kTile); tx <= floorDiv(r.right() - 1, kTile); ++tx) {
            const Rect part = r.intersected(tileRect(tx, ty));
            if (part.w == kTile && part.h == kTile) {
                if (c == fill_) {
                    tiles_.erase(tileKey(tx, ty));
                    continue;
                }
                if (!solid) {
                    solid = std::make_shared<Tile>();
                    setPixels(solid->px.data(), static_cast<size_t>(kTile) * kTile, c);
                }
                tiles_[tileKey(tx, ty)] = solid;
                continue;
            }
            if (c == fill_ && !tile(tx, ty)) continue;
            Tile& t = writable(tx, ty);
            for (int y = part.y; y < part.bottom(); ++y) {
                uint8_t* p = t.at(part.x - tx * kTile, y - ty * kTile);
                for (int x = 0; x < part.w; ++x, p += 4) {
                    p[0] = c.r;
                    p[1] = c.g;
                    p[2] = c.b;
                    p[3] = c.a;
                }
            }
        }
    }
}

void TileBuffer::readRect(Rect r, uint8_t* dst, std::ptrdiff_t stride) const
{
    if (r.empty()) return;
    for (int ty = floorDiv(r.y, kTile); ty <= floorDiv(r.bottom() - 1, kTile); ++ty) {
        for (int tx = floorDiv(r.x, kTile); tx <= floorDiv(r.right() - 1, kTile); ++tx) {
            const Rect part = r.intersected(tileRect(tx, ty));
            const Tile* t = tile(tx, ty);
            for (int y = part.y; y < part.bottom(); ++y) {
                uint8_t* out = dst + (y - r.y) * stride + static_cast<std::ptrdiff_t>(part.x - r.x) * 4;
                if (t) std::memcpy(out, t->at(part.x - tx * kTile, y - ty * kTile), static_cast<size_t>(part.w) * 4);
                else setPixels(out, static_cast<size_t>(part.w), fill_);
            }
        }
    }
}

void TileBuffer::writeRect(Rect r, const uint8_t* src, std::ptrdiff_t stride)
{
    if (r.empty()) return;
    for (int ty = floorDiv(r.y, kTile); ty <= floorDiv(r.bottom() - 1, kTile); ++ty) {
        for (int tx = floorDiv(r.x, kTile); tx <= floorDiv(r.right() - 1, kTile); ++tx) {
            const Rect part = r.intersected(tileRect(tx, ty));
            Tile& t = writable(tx, ty);
            for (int y = part.y; y < part.bottom(); ++y) {
                const uint8_t* in = src + (y - r.y) * stride + static_cast<std::ptrdiff_t>(part.x - r.x) * 4;
                std::memcpy(t.at(part.x - tx * kTile, y - ty * kTile), in, static_cast<size_t>(part.w) * 4);
            }
        }
    }
}

void TileBuffer::clip(Rect r)
{
    touch();
    std::vector<uint64_t> partial, outside;
    for (const auto& [key, t] : tiles_) {
        const Rect in = tileRect(tileKeyX(key), tileKeyY(key)).intersected(r);
        if (in.empty()) outside.push_back(key);
        else if (in.w < kTile || in.h < kTile) partial.push_back(key);
    }
    for (uint64_t key : outside) tiles_.erase(key);
    for (uint64_t key : partial) {
        const int tx = tileKeyX(key), ty = tileKeyY(key);
        const Rect in = tileRect(tx, ty).intersected(r).translated(-tx * kTile, -ty * kTile);
        Tile& t = writable(tx, ty);
        for (int y = 0; y < kTile; ++y) {
            if (y < in.y || y >= in.bottom()) {
                setPixels(t.at(0, y), kTile, fill_);
                continue;
            }
            setPixels(t.at(0, y), static_cast<size_t>(in.x), fill_);
            if (in.right() < kTile) setPixels(t.at(in.right(), y), static_cast<size_t>(kTile - in.right()), fill_);
        }
    }
}

void TileBuffer::pruneEmpty()
{
    for (auto it = tiles_.begin(); it != tiles_.end();) {
        bool empty = true;
        const uint8_t f[4] = {fill_.r, fill_.g, fill_.b, fill_.a};
        const auto& px = it->second->px;
        if (fill_ == Rgba8{})
            for (size_t i = 3; i < px.size() && empty; i += 4) empty = px[i] == 0;
        else
            for (size_t i = 0; i < px.size() && empty; ++i) empty = px[i] == f[i & 3];
        if (const NativePixels* n = it->second->native.get(); empty && n && !it->second->nativeProxy) {
            if (n->format.coverage) // masque : une valeur trop proche du noir ou du blanc pour 8 bits
                for (int i = 0; i < kTile * kTile && empty; ++i) empty = readSample(n->px.data(), n->format.sample, i * 2) == fill_.r / 255.f;
            else // alpha trop faible pour 8 bits
                for (int i = 0, a = n->format.colors(); i < kTile * kTile && empty; ++i) empty = readSample(n->at(i % kTile, i / kTile), n->format.sample, a) == 0.f;
        }
        it = empty ? tiles_.erase(it) : std::next(it);
    }
}

Rect TileBuffer::bounds() const
{
    Rect b;
    for (const auto& [key, t] : tiles_) b = b.united(tileRect(tileKeyX(key), tileKeyY(key)));
    return b;
}

} // namespace img

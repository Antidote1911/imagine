#include "tilebuffer.h"

#include "eachtile.h"
#include "nativepixels.h"
#include "parallel.h"

#include <array>
#include <atomic>
#include <cstring>
#include <iterator>
#include <limits>
#include <type_traits>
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

constexpr size_t kPixels = static_cast<size_t>(kTile) * kTile;
SampleType sampleOf(const GrayTile& g) { return g.bytes == 1 ? SampleType::U8 : g.bytes == 2 ? SampleType::U16 : SampleType::F32; }

std::shared_ptr<Tile> opened(const GrayTile& g)
{
    auto t = std::make_shared<Tile>();
    t->native = grayNative(g);
    std::vector<uint8_t> row(kTile);
    uint8_t* p = t->px.data();
    for (int y = 0; y < kTile; ++y) {
        g.read8(0, y, kTile, row.data());
        for (int x = 0; x < kTile; ++x, p += 4) {
            p[0] = p[1] = p[2] = row[static_cast<size_t>(x)];
            p[3] = 255;
        }
    }
    return t;
}

// La tuile au repos, ou nullptr si elle ne s'y prête pas : couleurs, transparence, valeurs exactes pas encore refaites
std::shared_ptr<Tile> packed(const Tile& t)
{
    if (t.nativeProxy || (t.native && !t.native->format.coverage)) return nullptr;
    const uint8_t* p = t.px.data();
    std::vector<uint8_t> values(kPixels);
    const Rgba8 mark{0, 0, 0, 255}, ones{1, 1, 1, 0};
    uint32_t opaque, gray, other = 0;
    std::memcpy(&opaque, &mark, 4);
    std::memcpy(&gray, &ones, 4);
    for (size_t i = 0; i < kPixels; ++i) { // par mots : la boucle est vectorisée
        uint32_t w;
        std::memcpy(&w, p + i * 4, 4);
        values[i] = p[i * 4];
        other |= w ^ (values[i] * gray | opaque);
    }
    if (other) return nullptr;
    if (!t.native) {
        auto g = std::make_shared<GrayTile>();
        g->v = std::move(values);
        return std::make_shared<Tile>(std::move(g));
    }
    const std::shared_ptr<Tile> made = grayTile(*t.native);
    if (!made) return nullptr;
    // L'image 8 bits est refaite d'après ces valeurs : elle doit être la même
    std::array<uint8_t, kTile> row;
    bool same = true;
    for (int y = 0; y < kTile && same; ++y) {
        made->gray->read8(0, y, kTile, row.data());
        same = std::memcmp(row.data(), values.data() + static_cast<size_t>(y) * kTile, kTile) == 0;
    }
    return same ? made : nullptr;
}

// Les mêmes valeurs que readSample, bornées de 0 à 1 ; écrites sans appel de fonction, donc vectorisées
template <class T, class F> void eachSample(const uint8_t* p, int n, const F& put)
{
    for (int i = 0; i < n; ++i) {
        T v;
        std::memcpy(&v, p + static_cast<size_t>(i) * sizeof(T), sizeof(T));
        if constexpr (std::is_same_v<T, float>) put(i, v > 0.f ? (v < 1.f ? v : 1.f) : 0.f);
        else put(i, static_cast<float>(v) / static_cast<float>(std::numeric_limits<T>::max()));
    }
}
template <class F> void eachSample(const GrayTile& g, int x, int y, int n, const F& put)
{
    const uint8_t* p = g.v.data() + (static_cast<size_t>(y) * kTile + static_cast<size_t>(x)) * static_cast<size_t>(g.bytes);
    if (g.bytes == 1) eachSample<uint8_t>(p, n, put);
    else if (g.bytes == 2) eachSample<uint16_t>(p, n, put);
    else eachSample<float>(p, n, put);
}
} // namespace

void GrayTile::read8(int x, int y, int n, uint8_t* out) const
{
    if (bytes == 1) std::memcpy(out, v.data() + static_cast<size_t>(y) * kTile + static_cast<size_t>(x), static_cast<size_t>(n));
    else eachSample(*this, x, y, n, [out](int i, float f) { out[i] = static_cast<uint8_t>(f * 255.f + 0.5f); });
}

void GrayTile::read(int x, int y, int n, float* out) const
{
    eachSample(*this, x, y, n, [out](int i, float f) { out[i] = f; });
}

const Tile& GrayTile::opened() const
{
    std::shared_ptr<const Tile> t = open_.load();
    if (!t) {
        std::shared_ptr<const Tile> made = img::opened(*this);
        if (open_.compare_exchange_strong(t, made)) t = std::move(made);
    }
    return *t; // gardée par open_, qui ne change plus
}

std::shared_ptr<const Tile> openTile(const std::shared_ptr<const Tile>& t) { return t && t->gray ? opened(*t->gray) : t; }

void TileBuffer::touch()
{
    static std::atomic<uint64_t> next{0};
    rev_ = ++next;
}

Tile& TileBuffer::writable(int tx, int ty) { return open(slot(tx, ty)); }

Tile& TileBuffer::open(std::shared_ptr<Tile>& t, bool proxy) const
{
    if (!t) {
        t = std::make_shared<Tile>();
        if (fill_ != Rgba8{}) setPixels(t->px.data(), static_cast<size_t>(kTile) * kTile, fill_);
    } else if (t->gray) t = opened(*t->gray);
    else if (t.use_count() > 1) t = std::make_shared<Tile>(*t);
    else takenBack(t); // un autre fil a pu la copier avant de la rendre
    // L'appelant va changer px : retenir l'image à laquelle les valeurs exactes correspondent
    if (proxy && t->native && !t->nativeProxy) t->nativeProxy = std::make_shared<const std::vector<uint8_t>>(t->px);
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
    if (t->gray) {
        uint8_t v = 0;
        t->gray->read8(x - tx * kTile, y - ty * kTile, 1, &v);
        return {v, v, v, 255};
    }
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
    eachTile(r, [&](int tx, int ty, size_t) {
        const Rect part = r.intersected(tileRect(tx, ty));
        const Tile* t = tile(tx, ty);
        for (int y = part.y; y < part.bottom(); ++y) {
            uint8_t* out = dst + (y - r.y) * stride + static_cast<std::ptrdiff_t>(part.x - r.x) * 4;
            if (t && t->gray) {
                std::array<uint8_t, kTile> row;
                t->gray->read8(part.x - tx * kTile, y - ty * kTile, part.w, row.data());
                for (int x = 0; x < part.w; ++x, out += 4) {
                    out[0] = out[1] = out[2] = row[static_cast<size_t>(x)];
                    out[3] = 255;
                }
            } else if (t) std::memcpy(out, t->at(part.x - tx * kTile, y - ty * kTile), static_cast<size_t>(part.w) * 4);
            else setPixels(out, static_cast<size_t>(part.w), fill_);
        }
    });
}

void TileBuffer::writeRect(Rect r, const uint8_t* src, std::ptrdiff_t stride)
{
    if (r.empty()) return;
    // Les places d'abord, dans ce fil : elles ne bougent plus quand la table grandit
    std::vector<std::shared_ptr<Tile>*> slots;
    for (int ty = floorDiv(r.y, kTile); ty <= floorDiv(r.bottom() - 1, kTile); ++ty)
        for (int tx = floorDiv(r.x, kTile); tx <= floorDiv(r.right() - 1, kTile); ++tx) slots.push_back(&slot(tx, ty));
    eachTile(r, [&](int tx, int ty, size_t i) {
        const Rect part = r.intersected(tileRect(tx, ty));
        Tile& t = open(*slots[i]);
        for (int y = part.y; y < part.bottom(); ++y) {
            const uint8_t* in = src + (y - r.y) * stride + static_cast<std::ptrdiff_t>(part.x - r.x) * 4;
            std::memcpy(t.at(part.x - tx * kTile, y - ty * kTile), in, static_cast<size_t>(part.w) * 4);
        }
    });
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
    const auto blank = [this](const Tile& t) {
        if (const GrayTile* g = t.gray.get()) {
            bool same = fill_ == Rgba8{fill_.r, fill_.r, fill_.r, 255};
            std::array<float, kTile> row;
            for (int y = 0; y < kTile && same; ++y) {
                g->read(0, y, kTile, row.data());
                for (const float v : row) same &= v == static_cast<float>(fill_.r) / 255.f;
            }
            return same;
        }
        bool empty = true;
        const uint8_t f[4] = {fill_.r, fill_.g, fill_.b, fill_.a};
        const auto& px = t.px;
        if (fill_ == Rgba8{})
            for (size_t i = 3; i < px.size() && empty; i += 4) empty = px[i] == 0;
        else
            for (size_t i = 0; i < px.size() && empty; ++i) empty = px[i] == f[i & 3];
        if (const NativePixels* n = t.native.get(); empty && n && !t.nativeProxy) {
            if (n->format.coverage) // masque : une valeur trop proche du noir ou du blanc pour 8 bits
                for (int i = 0; i < kTile * kTile && empty; ++i) empty = readSample(n->px.data(), n->format.sample, i * 2) == fill_.r / 255.f;
            else // alpha trop faible pour 8 bits
                for (int i = 0, a = n->format.colors(); i < kTile * kTile && empty; ++i) empty = readSample(n->at(i % kTile, i / kTile), n->format.sample, a) == 0.f;
        }
        return empty;
    };
    if (tiles_.size() < 32) {
        std::erase_if(tiles_, [&](const auto& at) { return blank(*at.second); });
        return;
    }
    std::vector<std::pair<uint64_t, const Tile*>> all;
    all.reserve(tiles_.size());
    for (const auto& [key, t] : tiles_) all.emplace_back(key, t.get());
    {
        const CancelScope none(nullptr);
        parallelFor(all.size(), [&](size_t i) {
            if (!blank(*all[i].second)) all[i].second = nullptr;
        });
    }
    for (const auto& [key, empty] : all)
        if (empty) tiles_.erase(key);
}

Rect TileBuffer::keepEqualTiles(const TileBuffer& was)
{
    if (fill_ != was.fill_) return bounds().united(was.bounds());
    const auto equal = [](const Tile& a, const Tile& b) {
        if (a.gray || b.gray || a.away || b.away || a.nativeProxy || b.nativeProxy || !a.native != !b.native) return false;
        return a.px == b.px && (!a.native || (a.native->format == b.native->format && a.native->px == b.native->px));
    };
    std::vector<std::pair<uint64_t, std::shared_ptr<Tile>>> mine;
    for (const auto& [key, t] : tiles_) mine.emplace_back(key, was.tile(tileKeyX(key), tileKeyY(key)) ? t : nullptr);
    parallelFor(mine.size(), [&](size_t i) {
        auto& [key, t] = mine[i];
        if (!t) return;
        const std::shared_ptr<Tile>& before = was.tiles_.find(key)->second;
        t = t == before || equal(*t, *before) ? before : nullptr;
    });
    Rect changed;
    for (auto& [key, same] : mine) {
        if (same) tiles_[key] = std::move(same);
        else changed = changed.united(tileRect(tileKeyX(key), tileKeyY(key)));
    }
    for (const auto& [key, t] : was.tiles_)
        if (!tiles_.contains(key)) changed = changed.united(tileRect(tileKeyX(key), tileKeyY(key)));
    return changed;
}

void TileBuffer::packGray()
{
    std::vector<std::shared_ptr<Tile>*> todo;
    for (auto& [key, t] : tiles_)
        if (!t->gray) todo.push_back(&t);
    if (todo.empty()) return;
    std::unordered_map<const Tile*, size_t> first;
    std::vector<size_t> source(todo.size());
    for (size_t i = 0; i < todo.size(); ++i) source[i] = first.emplace(todo[i]->get(), i).first->second;
    std::vector<std::shared_ptr<Tile>> made(todo.size());
    parallelFor(todo.size(), [&](size_t i) {
        if (source[i] == i) made[i] = packed(**todo[i]);
    });
    for (size_t i = 0; i < todo.size(); ++i)
        if (made[source[i]]) *todo[i] = made[source[i]];
}

Rect TileBuffer::bounds() const
{
    Rect b;
    for (const auto& [key, t] : tiles_) b = b.united(tileRect(tileKeyX(key), tileKeyY(key)));
    return b;
}

} // namespace img

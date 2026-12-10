#include "document.h"

#include <cstring>
#include <utility>

namespace img {

void Document::setActive(int i)
{
    if (!layers_.empty()) active_ = std::clamp(i, 0, layerCount() - 1);
}

int Document::addLayer(std::string name)
{
    Layer l;
    l.name = std::move(name);
    l.pixels = TileBuffer(w_, h_);
    const int at = layers_.empty() ? 0 : active_ + 1;
    layers_.insert(layers_.begin() + at, std::move(l));
    active_ = at;
    return at;
}

bool Document::removeLayer(int i)
{
    if (layerCount() <= 1 || i < 0 || i >= layerCount()) return false;
    layers_.erase(layers_.begin() + i);
    if (active_ > i || active_ >= layerCount()) --active_;
    active_ = std::max(active_, 0);
    return true;
}

int Document::duplicateLayer(int i)
{
    if (i < 0 || i >= layerCount()) return -1;
    Layer copy = layers_[static_cast<size_t>(i)];
    layers_.insert(layers_.begin() + i + 1, std::move(copy));
    active_ = i + 1;
    return active_;
}

bool Document::moveLayer(int from, int to)
{
    if (from < 0 || from >= layerCount() || to < 0 || to >= layerCount() || from == to) return false;
    Layer l = std::move(layers_[static_cast<size_t>(from)]);
    layers_.erase(layers_.begin() + from);
    layers_.insert(layers_.begin() + to, std::move(l));
    active_ = to;
    return true;
}

bool Document::mergeDown(int i)
{
    if (i <= 0 || i >= layerCount()) return false;
    const Layer& up = layers_[static_cast<size_t>(i)];
    Layer& down = layers_[static_cast<size_t>(i - 1)];
    if (up.visible) {
        for (int ty = 0; ty < up.pixels.tilesY(); ++ty) {
            for (int tx = 0; tx < up.pixels.tilesX(); ++tx) {
                const Tile* src = up.pixels.tile(tx, ty);
                if (!src) continue;
                Tile& dst = down.pixels.writable(tx, ty);
                blendRow(dst.px.data(), src->px.data(), kTile * kTile, up.opacity, up.blend);
            }
        }
    }
    layers_.erase(layers_.begin() + i);
    active_ = i - 1;
    return true;
}

void Document::flatten(std::string name)
{
    Layer flat;
    flat.name = std::move(name);
    flat.pixels = TileBuffer(w_, h_);
    for (int ty = 0; ty < flat.pixels.tilesY(); ++ty) {
        for (int tx = 0; tx < flat.pixels.tilesX(); ++tx) {
            Tile* dst = nullptr;
            for (const Layer& l : layers_) {
                const Tile* src = l.visible ? l.pixels.tile(tx, ty) : nullptr;
                if (!src) continue;
                if (!dst) dst = &flat.pixels.writable(tx, ty);
                blendRow(dst->px.data(), src->px.data(), kTile * kTile, l.opacity, l.blend);
            }
        }
    }
    layers_.clear();
    layers_.push_back(std::move(flat));
    active_ = 0;
}

void Document::composite(Rect r, uint8_t* out, std::ptrdiff_t stride) const
{
    const Rect full = r;
    r = r.intersected(bounds());
    if (r.empty()) return;
    for (int ty = r.y / kTile; ty <= (r.bottom() - 1) / kTile; ++ty) {
        for (int tx = r.x / kTile; tx <= (r.right() - 1) / kTile; ++tx) {
            const Rect part = r.intersected({tx * kTile, ty * kTile, kTile, kTile});
            const auto row = [&](int y) {
                return out + (y - full.y) * stride + static_cast<std::ptrdiff_t>(part.x - full.x) * 4;
            };
            for (int y = part.y; y < part.bottom(); ++y) std::memset(row(y), 0, static_cast<size_t>(part.w) * 4);
            for (const Layer& l : layers_) {
                if (!l.visible || l.opacity == 0) continue;
                const Tile* t = l.pixels.tile(tx, ty);
                if (!t) continue; // tuile vide : rien à fusionner
                for (int y = part.y; y < part.bottom(); ++y)
                    blendRow(row(y), t->at(part.x - tx * kTile, y - ty * kTile), part.w, l.opacity, l.blend);
            }
        }
    }
}

void Document::restore(std::vector<Layer> layers, int active)
{
    layers_ = std::move(layers);
    active_ = layers_.empty() ? 0 : std::clamp(active, 0, layerCount() - 1);
}

} // namespace img

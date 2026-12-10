#include "document.h"

#include "fill.h"

#include "layermask.h"

#include <cstring>
#include <algorithm>
#include <utility>
#include <vector>

namespace img {

void Document::setSize(int width, int height)
{
    w_ = std::max(width, 0);
    h_ = std::max(height, 0);
    selection_ = Mask();
}

void Document::setActive(int i, bool keepSelection)
{
    if (layers_.empty()) return;
    if (!keepSelection) clearSelected();
    active_ = std::clamp(i, 0, layerCount() - 1);
}

void Document::clearSelected()
{
    for (Layer& l : layers_) l.selected = false;
}

std::vector<int> Document::selectedLayers() const
{
    std::vector<int> out;
    for (int i = 0; i < layerCount(); ++i)
        if (isSelected(i)) out.push_back(i);
    return out;
}

std::vector<int> Document::selectedBlocks() const
{
    std::vector<int> out;
    for (int i : selectedLayers()) {
        bool inside = false; // dans un groupe déjà sélectionné
        for (int p = parentOf(i); p >= 0 && !inside; p = parentOf(p)) inside = isSelected(p);
        if (!inside) out.push_back(i);
    }
    return out;
}

int Document::groupSelected(std::string name)
{
    if (selectedBlocks().empty()) return -1;
    const std::vector<Layer> before = layers_;
    const int beforeActive = active_;
    // Le calque actif garde sa marque pendant que les blocs bougent
    layers_[static_cast<size_t>(active_)].selected = true;
    const auto restore = [&] {
        layers_ = before;
        active_ = beforeActive;
        return -1;
    };
    // Du haut vers le bas, chaque bloc vient se placer juste sous le précédent, à la profondeur du plus haut
    for (;;) {
        const std::vector<int> b = selectedBlocks();
        const int d = depth(b.back());
        int k = static_cast<int>(b.size()) - 2;
        while (k >= 0 && depth(b[static_cast<size_t>(k)]) == d && b[static_cast<size_t>(k)] == subtreeStart(b[static_cast<size_t>(k + 1)]) - 1) --k;
        if (k < 0) break;
        const int i = b[static_cast<size_t>(k)], count = i - subtreeStart(i) + 1;
        if (moveSubtree(i, subtreeStart(b[static_cast<size_t>(k + 1)]) - count, d) < 0) return restore();
    }
    const std::vector<int> b = selectedBlocks();
    const int g = groupLayers(subtreeStart(b.front()), b.back(), std::move(name));
    if (g < 0) return restore();
    clearSelected();
    active_ = g;
    return g;
}

namespace {
// Place d'un nouveau calque : au-dessus du calque actif, ou en haut du groupe actif s'il est ouvert.
std::pair<int, int> insertionPoint(const std::vector<Layer>& layers, int active)
{
    if (layers.empty()) return {0, 0};
    const Layer& a = layers[static_cast<size_t>(active)];
    if (a.group && a.expanded) return {active, a.depth + 1};
    return {active + 1, a.depth};
}
} // namespace

int Document::addLayer(std::string name)
{
    Layer l;
    l.name = std::move(name);
    const auto [at, depth] = insertionPoint(layers_, active_);
    l.depth = depth;
    clearSelected();
    layers_.insert(layers_.begin() + at, std::move(l));
    active_ = at;
    return at;
}

int Document::addGroup(std::string name)
{
    const int at = addLayer(std::move(name));
    Layer& g = layers_[static_cast<size_t>(at)];
    g.group = true;
    g.blend = BlendMode::PassThrough;
    return at;
}

bool Document::removeLayer(int i)
{
    if (i < 0 || i >= layerCount()) return false;
    const int s = subtreeStart(i);
    if (i - s + 1 >= layerCount()) return false; // il reste toujours un calque
    layers_.erase(layers_.begin() + s, layers_.begin() + i + 1);
    // Le calque qui était au-dessus du bloc devient actif (ou le plus haut s'il n'y en avait pas)
    active_ = std::clamp(s, 0, layerCount() - 1);
    clearSelected();
    return true;
}

int Document::duplicateLayer(int i)
{
    if (i < 0 || i >= layerCount()) return -1;
    const int s = subtreeStart(i);
    clearSelected();
    std::vector<Layer> copy(layers_.begin() + s, layers_.begin() + i + 1);
    for (Layer& l : copy) l.background = false; // la copie de l'arrière-plan est un calque ordinaire
    layers_.insert(layers_.begin() + i + 1, copy.begin(), copy.end());
    active_ = i + 1 + (i - s);
    return active_;
}

bool Document::moveLayer(int from, int to)
{
    if (from < 0 || from >= layerCount() || to < 0 || to >= layerCount() || from == to) return false;
    const int count = from - subtreeStart(from) + 1;
    return moveSubtree(from, std::min(to, layerCount() - count), depth(from)) >= 0;
}

int Document::moveSubtree(int i, int at, int newDepth)
{
    if (i < 0 || i >= layerCount() || newDepth < 0) return -1;
    const int s = subtreeStart(i), count = i - s + 1;
    if (at < 0 || at > layerCount() - count) return -1;
    if (at == s && newDepth == depth(i)) return -1; // rien ne change
    std::vector<Layer> before = layers_;
    std::vector<Layer> block(std::make_move_iterator(layers_.begin() + s), std::make_move_iterator(layers_.begin() + i + 1));
    layers_.erase(layers_.begin() + s, layers_.begin() + i + 1);
    const int shift = newDepth - block.back().depth;
    for (Layer& l : block) l.depth += shift;
    layers_.insert(layers_.begin() + at, std::make_move_iterator(block.begin()), std::make_move_iterator(block.end()));
    if (!validTree()) {
        layers_ = std::move(before);
        return -1;
    }
    active_ = at + count - 1;
    return active_;
}

bool Document::stepLayer(int i, int delta)
{
    if (i < 0 || i >= layerCount() || delta == 0) return false;
    const int s = subtreeStart(i), count = i - s + 1, d = depth(i), n = layerCount();
    if (delta > 0) {
        if (i + 1 >= n) return false;
        if (depth(i + 1) < d) { // en haut de son groupe : il en sort, juste au-dessus du groupe
            const int parent = parentOf(i);
            return moveSubtree(i, parent - count + 1, d - 1) >= 0;
        }
        // Frère du dessus : son sommet est la première entrée de profondeur d au-dessus de i
        int k = i + 1;
        while (k < n && depth(k) > d) ++k;
        return moveSubtree(i, k - count + 1, d) >= 0;
    }
    if (s == 0) return false;
    if (depth(s - 1) < d) { // en bas de son groupe : il en sort, juste sous le groupe et son contenu
        const int parent = parentOf(i);
        return moveSubtree(i, subtreeStart(parent), d - 1) >= 0;
    }
    return moveSubtree(i, subtreeStart(s - 1), d) >= 0;
}

bool Document::moveLayerToEdge(int i, bool top)
{
    if (i < 0 || i >= layerCount()) return false;
    const int s = subtreeStart(i), count = i - s + 1, parent = parentOf(i);
    if (top) {
        const int highest = parent >= 0 ? parent - 1 : layerCount() - 1; // sommet du frère le plus haut
        return highest != i && moveSubtree(i, highest - count + 1, depth(i)) >= 0;
    }
    const int lowest = parent >= 0 ? subtreeStart(parent) : 0; // bas du frère le plus bas
    return lowest != s && moveSubtree(i, lowest, depth(i)) >= 0;
}

int Document::parentOf(int i) const
{
    const int d = depth(i);
    if (d == 0) return -1;
    for (int k = i + 1; k < layerCount(); ++k)
        if (depth(k) < d) return k;
    return -1;
}

int Document::subtreeStart(int i) const
{
    if (!isGroup(i)) return i;
    int k = i - 1;
    while (k >= 0 && depth(k) > depth(i)) --k;
    return k + 1;
}

std::vector<int> Document::childrenOf(int group) const
{
    std::vector<int> kids;
    if (group < 0) {
        for (int k = 0; k < layerCount(); ++k)
            if (depth(k) == 0) kids.push_back(k);
        return kids;
    }
    const int d = depth(group);
    for (int k = group - 1; k >= 0 && depth(k) > d; --k)
        if (depth(k) == d + 1) kids.push_back(k);
    std::reverse(kids.begin(), kids.end());
    return kids;
}

bool Document::shown(int i) const
{
    for (int k = i; k >= 0; k = parentOf(k))
        if (!layers_[static_cast<size_t>(k)].visible) return false;
    return true;
}

int Document::groupLayers(int lo, int hi, std::string name)
{
    if (lo < 0 || hi >= layerCount() || lo > hi) return -1;
    // [lo, hi] doit être une suite de blocs frères entiers : on les parcourt du haut vers le bas
    const int d = depth(hi);
    int k = hi;
    while (k >= lo) {
        if (depth(k) != d) return -1;
        k = subtreeStart(k) - 1;
    }
    if (k != lo - 1) return -1; // le bloc du bas est coupé
    Layer g;
    g.name = std::move(name);
    g.group = true;
    g.blend = BlendMode::PassThrough;
    g.depth = d;
    for (int k = lo; k <= hi; ++k) ++layers_[static_cast<size_t>(k)].depth;
    layers_.insert(layers_.begin() + hi + 1, std::move(g));
    if (!validTree()) { // ne devrait pas arriver : on revient en arrière
        layers_.erase(layers_.begin() + hi + 1);
        for (int k = lo; k <= hi; ++k) --layers_[static_cast<size_t>(k)].depth;
        return -1;
    }
    active_ = hi + 1;
    return active_;
}

bool Document::ungroup(int g)
{
    if (g < 0 || g >= layerCount() || !isGroup(g)) return false;
    const int s = subtreeStart(g);
    for (int k = s; k < g; ++k) --layers_[static_cast<size_t>(k)].depth;
    layers_.erase(layers_.begin() + g);
    if (layers_.empty()) { // groupe vide, seul dans la pile : il laisse la place à un calque vide
        Layer l;
        l.name = "Calque 1";
        layers_.push_back(std::move(l));
    }
    active_ = std::clamp(g - 1, 0, layerCount() - 1);
    return true;
}

bool Document::validTree() const
{
    for (int i = 0; i < layerCount(); ++i) {
        const Layer& l = layers_[static_cast<size_t>(i)];
        if (l.background && (i != 0 || l.depth != 0 || l.group)) return false;
        const int d = depth(i);
        if (d < 0) return false;
        if (d == 0) continue;
        const int p = parentOf(i);
        if (p < 0 || !isGroup(p) || depth(p) != d - 1) return false;
    }
    return true;
}

bool Document::canMergeDown(int i) const
{
    if (i < 0 || i >= layerCount()) return false;
    if (isGroup(i)) return true; // « Fusionner le groupe »
    return i > 0 && !isGroup(i - 1) && depth(i - 1) == depth(i);
}

bool Document::mergeDown(int i)
{
    if (!canMergeDown(i)) return false;
    if (isGroup(i)) {
        // Le groupe devient un calque : son contenu fusionné (comme un groupe isolé), avec son masque
        const int s = subtreeStart(i);
        const Layer& g = layers_[static_cast<size_t>(i)];
        Layer merged;
        merged.name = g.name;
        merged.depth = g.depth;
        merged.visible = g.visible;
        merged.opacity = g.opacity;
        merged.blend = g.blend == BlendMode::PassThrough ? BlendMode::Normal : g.blend;
        merged.mask = g.mask;
        Rect area;
        for (int k = s; k < i; ++k)
            if (!isGroup(k)) area = area.united(layers_[static_cast<size_t>(k)].bounds());
        std::vector<uint8_t> buf(static_cast<size_t>(kTile) * kTile * 4);
        for (int y = area.y; y < area.bottom(); y += kTile)
            for (int x = area.x; x < area.right(); x += kTile) {
                const Rect part = Rect{x, y, kTile, kTile}.intersected(area);
                std::fill(buf.begin(), buf.end(), 0);
                compositeInto(i, part, buf.data(), kTile * 4);
                merged.pixels.writeRect(part, buf.data(), kTile * 4);
            }
        merged.pixels.pruneEmpty();
        layers_.erase(layers_.begin() + s, layers_.begin() + i + 1);
        layers_.insert(layers_.begin() + s, std::move(merged));
        active_ = s;
        return true;
    }
    // Les masques des deux calques sont appliqués avant la fusion (un masque désactivé est abandonné)
    Layer up = layers_[static_cast<size_t>(i)];
    Layer& down = layers_[static_cast<size_t>(i - 1)];
    applyLayerMask(up);
    applyLayerMask(down);
    if (up.visible) {
        // Chaque tuile du calque du haut, ligne par ligne, dans les tuiles du calque du bas (les deux
        // calques n'ont pas forcément la même position).
        const int dx = up.x - down.x, dy = up.y - down.y;
        for (const auto& [key, src] : up.pixels.tiles()) {
            const int left = tileKeyX(key) * kTile + dx, top = tileKeyY(key) * kTile + dy; // dans le calque du bas
            for (int tx = floorDiv(left, kTile); tx <= floorDiv(left + kTile - 1, kTile); ++tx) {
                for (int ty = floorDiv(top, kTile); ty <= floorDiv(top + kTile - 1, kTile); ++ty) {
                    const Rect part = Rect{left, top, kTile, kTile}.intersected({tx * kTile, ty * kTile, kTile, kTile});
                    if (part.empty()) continue;
                    Tile& dst = down.pixels.writable(tx, ty);
                    for (int y = part.y; y < part.bottom(); ++y)
                        blendRow(dst.at(part.x - tx * kTile, y - ty * kTile), src->at(part.x - left, y - top), part.w, up.opacity, up.blend);
                }
            }
        }
    }
    layers_.erase(layers_.begin() + i);
    active_ = i - 1;
    return true;
}

void Document::flatten(std::string name)
{
    // Ce qui dépasse du document est perdu, comme dans Photoshop.
    Layer flat;
    flat.name = std::move(name);
    std::vector<uint8_t> buf(static_cast<size_t>(kTile) * kTile * 4);
    for (int ty = 0; ty * kTile < h_; ++ty) {
        for (int tx = 0; tx * kTile < w_; ++tx) {
            const Rect part = Rect{tx * kTile, ty * kTile, kTile, kTile}.intersected(bounds());
            composite(part, buf.data(), kTile * 4);
            bool any = false;
            for (int y = 0; y < part.h && !any; ++y)
                for (int x = 0; x < part.w * 4; ++x)
                    if (buf[static_cast<size_t>(y) * kTile * 4 + x]) {
                        any = true;
                        break;
                    }
            if (any) flat.pixels.writeRect(part, buf.data(), kTile * 4);
        }
    }
    fillBehind(flat, bounds(), {255, 255, 255, 255});
    flat.background = true;
    layers_.clear();
    layers_.push_back(std::move(flat));
    active_ = 0;
}

void Document::moveLayerBy(int i, int dx, int dy)
{
    if (i < 0 || i >= layerCount()) return;
    // Un groupe déplace tout son contenu
    for (int k = subtreeStart(i); k <= i; ++k) {
        Layer& l = layers_[static_cast<size_t>(k)];
        l.x += dx;
        l.y += dy;
        if (l.mask && l.mask->linked) {
            l.mask->x += dx;
            l.mask->y += dy;
        }
    }
}

void Document::moveMaskBy(int i, int dx, int dy)
{
    if (i < 0 || i >= layerCount() || !layers_[static_cast<size_t>(i)].mask) return;
    layers_[static_cast<size_t>(i)].mask->x += dx;
    layers_[static_cast<size_t>(i)].mask->y += dy;
}

void Document::setSelection(Mask mask)
{
    if (mask.width() != w_ || mask.height() != h_) mask = Mask();
    selection_ = std::move(mask);
}

bool Document::hasContent(Rect r) const
{
    r = r.intersected(bounds());
    if (r.empty()) return false;
    for (const Layer& l : layers_) {
        if (!l.visible || l.opacity == 0 || l.group) continue;
        const Rect local = r.translated(-l.x, -l.y);
        for (int ty = floorDiv(local.y, kTile); ty <= floorDiv(local.bottom() - 1, kTile); ++ty)
            for (int tx = floorDiv(local.x, kTile); tx <= floorDiv(local.right() - 1, kTile); ++tx)
                if (l.pixels.tile(tx, ty)) return true;
    }
    return false;
}

void Document::composite(Rect r, uint8_t* out, std::ptrdiff_t stride) const
{
    const Rect full = r;
    r = r.intersected(bounds());
    if (r.empty()) return;
    uint8_t* origin = out + (r.y - full.y) * stride + static_cast<std::ptrdiff_t>(r.x - full.x) * 4;
    for (int y = 0; y < r.h; ++y) std::memset(origin + y * stride, 0, static_cast<size_t>(r.w) * 4);
    compositeInto(-1, r, origin, stride);
}

// Fusionne dans out (le rectangle r du document, déjà initialisé) les enfants du groupe parent, du bas vers
// le haut. Un groupe en passe-transmission fusionne ses enfants directement sur ce qui est dessous ; un
// groupe dans un autre mode les fusionne à part, puis se fusionne comme un calque.
void Document::compositeInto(int parent, Rect r, uint8_t* out, std::ptrdiff_t stride) const
{
    const auto row = [&](uint8_t* base, std::ptrdiff_t st, int x, int y) { return base + (y - r.y) * st + static_cast<std::ptrdiff_t>(x - r.x) * 4; };
    std::vector<uint8_t> masked(static_cast<size_t>(std::max(r.w, kTile)) * 4), values(static_cast<size_t>(std::max(r.w, kTile)));
    for (int i : childrenOf(parent)) {
        const Layer& l = layers_[static_cast<size_t>(i)];
        if (!l.visible || l.opacity == 0) continue;
        const LayerMask* m = l.mask && l.mask->enabled ? &*l.mask : nullptr;

        if (l.group) {
            const std::ptrdiff_t ts = static_cast<std::ptrdiff_t>(r.w) * 4;
            if (l.blend == BlendMode::PassThrough && l.opacity == 255 && !m) {
                compositeInto(i, r, out, stride);
                continue;
            }
            std::vector<uint8_t> tmp(static_cast<size_t>(r.w) * r.h * 4, 0);
            const bool pass = l.blend == BlendMode::PassThrough;
            if (pass) // passe-transmission : les enfants sur une copie de ce qui est dessous
                for (int y = 0; y < r.h; ++y) std::memcpy(tmp.data() + y * ts, out + y * stride, static_cast<size_t>(ts));
            compositeInto(i, r, tmp.data(), ts);
            for (int y = 0; y < r.h; ++y) {
                uint8_t* t = tmp.data() + y * ts;
                uint8_t* o = out + y * stride;
                if (m) readMaskRow(*m, r.x, r.y + y, r.w, values.data());
                if (pass) {
                    // Mélange de ce qui était dessous et du résultat, selon l'opacité et le masque du groupe
                    for (int x = 0; x < r.w; ++x) {
                        const unsigned f = mul255(l.opacity, m ? values[static_cast<size_t>(x)] : 255u), inv = 255 - f;
                        for (int k = 0; k < 4; ++k) o[x * 4 + k] = static_cast<uint8_t>(mul255(t[x * 4 + k], f) + mul255(o[x * 4 + k], inv));
                    }
                } else {
                    if (m)
                        for (int x = 0; x < r.w; ++x)
                            for (int k = 0; k < 4; ++k) t[x * 4 + k] = mul255(t[x * 4 + k], values[static_cast<size_t>(x)]);
                    blendRow(o, t, r.w, l.opacity, l.blend);
                }
            }
            continue;
        }

        const Rect local = r.translated(-l.x, -l.y); // le rectangle dans le calque
        for (int ty = floorDiv(local.y, kTile); ty <= floorDiv(local.bottom() - 1, kTile); ++ty) {
            for (int tx = floorDiv(local.x, kTile); tx <= floorDiv(local.right() - 1, kTile); ++tx) {
                const Tile* t = l.pixels.tile(tx, ty);
                if (!t) continue; // tuile vide : rien à fusionner
                const Rect part = local.intersected({tx * kTile, ty * kTile, kTile, kTile});
                for (int y = part.y; y < part.bottom(); ++y) {
                    const uint8_t* src = t->at(part.x - tx * kTile, y - ty * kTile);
                    if (m) {
                        readMaskRow(*m, part.x + l.x, y + l.y, part.w, values.data());
                        for (int x = 0; x < part.w; ++x)
                            for (int k = 0; k < 4; ++k) masked[static_cast<size_t>(x) * 4 + k] = mul255(src[x * 4 + k], values[static_cast<size_t>(x)]);
                        src = masked.data();
                    }
                    blendRow(row(out, stride, part.x + l.x, y + l.y), src, part.w, l.opacity, l.blend);
                }
            }
        }
    }
}

void Document::restore(std::vector<Layer> layers, int active, Mask selection, bool repair)
{
    layers_ = std::move(layers);
    active_ = layers_.empty() ? 0 : std::clamp(active, 0, layerCount() - 1);
    if (repair && !validTree())
        for (Layer& l : layers_) l.depth = 0;
    setSelection(std::move(selection));
}

} // namespace img

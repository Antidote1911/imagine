#include "pyramid.h"

#include "geometry.h"
#include "parallel.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <deque>
#include <map>
#include <utility>

namespace img {

void Pyramid::reset(int docWidth, int docHeight)
{
    w_ = std::max(docWidth, 0);
    h_ = std::max(docHeight, 0);
    ++looks_;
    // Des niveaux jusqu'à ce que le document tienne dans une tuile
    int n = 1;
    while ((std::max(w_, h_) + (1 << (n - 1)) - 1) >> (n - 1) > kTile) ++n;
    levels_.assign(static_cast<size_t>(n), {});
}

Rect Pyramid::extent(int level) const
{
    const int round = (1 << level) - 1;
    return {0, 0, (w_ + round) >> level, (h_ + round) >> level};
}

int Pyramid::levelFor(double zoom) const
{
    if (zoom >= 1 || levels_.empty()) return 0;
    const int level = static_cast<int>(std::floor(std::log2(1.0 / zoom) + 1e-9));
    return std::clamp(level, 0, levels() - 1);
}

void Pyramid::setSampled(bool on)
{
    if (on == sampled_) return;
    sampled_ = on;
    ++looks_;
    for (size_t i = 1; i < levels_.size(); ++i) levels_[i].clear(); // le niveau 0 ne change pas
}

void Pyramid::setDisplayFilter(DisplayFilter filter, Source source)
{
    source_ = std::move(source);
    filter_ = std::move(filter);
    ++looks_;
    invalidate({0, 0, w_, h_});
}

void Pyramid::setReady(std::shared_ptr<const TileBuffer> pixels, std::vector<Rect> covered)
{
    ready_ = std::move(pixels);
    covered_ = std::move(covered);
}

bool Pyramid::dropReady()
{
    covered_.clear();
    return std::exchange(ready_, nullptr) != nullptr;
}

void Pyramid::invalidate(Rect r)
{
    r = r.intersected({0, 0, w_, h_});
    if (r.empty()) return;
    for (int level = 0; level < levels(); ++level) {
        auto& map = levels_[static_cast<size_t>(level)];
        if (map.empty()) continue;
        const int tx0 = (r.x >> level) / kTile, tx1 = ((r.right() - 1) >> level) / kTile;
        const int ty0 = (r.y >> level) / kTile, ty1 = ((r.bottom() - 1) >> level) / kTile;
        const size_t count = static_cast<size_t>(tx1 - tx0 + 1) * static_cast<size_t>(ty1 - ty0 + 1);
        if (count > map.size()) { // grande zone : on parcourt les tuiles qui existent
            for (auto& [key, slot] : map) {
                const int tx = tileKeyX(key), ty = tileKeyY(key);
                if (tx >= tx0 && tx <= tx1 && ty >= ty0 && ty <= ty1) slot.valid = false;
            }
            continue;
        }
        for (int ty = ty0; ty <= ty1; ++ty) {
            for (int tx = tx0; tx <= tx1; ++tx) {
                const auto it = map.find(tileKey(tx, ty));
                if (it != map.end()) it->second.valid = false;
            }
        }
    }
}

const Pyramid::Slot* Pyramid::slot(int level, int tx, int ty) const
{
    if (level < 0 || level >= levels()) return nullptr;
    const auto& map = levels_[static_cast<size_t>(level)];
    const auto it = map.find(tileKey(tx, ty));
    return it != map.end() && it->second.valid ? &it->second : nullptr;
}

size_t Pyramid::allocatedTiles() const
{
    size_t n = 0;
    for (const auto& map : levels_)
        for (const auto& [key, slot] : map) n += slot.tile ? 1 : 0;
    return n;
}

void Pyramid::prepare(const Document& doc, int level, Rect r)
{
    if (level < 0 || level >= levels()) return;
    r = r.intersected(extent(level));
    if (r.empty()) return;
    std::vector<uint64_t> keys;
    for (int ty = r.y / kTile; ty <= (r.bottom() - 1) / kTile; ++ty)
        for (int tx = r.x / kTile; tx <= (r.right() - 1) / kTile; ++tx) keys.push_back(tileKey(tx, ty));
    const auto hold = doc.spatialHold();
    prepareTiles(doc, level, keys);
}

// Une tuile réduite a besoin de quatre tuiles du niveau précédent. Descendre par petits lots, pour ne jamais construire le niveau
// entier à la première vue d'ensemble : 256 tuiles à taille réelle au plus. Un lot ne lance ses fils qu'une fois, celui qui finit la
// dernière des quatre tuiles d'une autre la calcule aussitôt.
void Pyramid::prepareTiles(const Document& doc, int level, const std::vector<uint64_t>& keys)
{
    struct Job {
        int level, tx, ty;
        Entry* slot;
        size_t parent;
        std::atomic<int> waits = 0; // tuiles du niveau précédent à calculer avant elle
        Job(int l, uint64_t key, Entry* e, size_t p) : level(l), tx(tileKeyX(key)), ty(tileKeyY(key)), slot(e), parent(p) {}
    };
    constexpr size_t kNone = static_cast<size_t>(-1);
    std::vector<std::pair<int, uint64_t>> touched; // protégées jusqu'à la fin
    const auto need = [&](int l, uint64_t key) -> Entry& {
        Entry& entry = levels_[static_cast<size_t>(l)][key];
        entry.needed = true;
        touched.emplace_back(l, key);
        return entry;
    };
    const auto release = [&](size_t from) {
        for (size_t i = from; i < touched.size(); ++i) {
            Entry& entry = levels_[static_cast<size_t>(touched[i].first)].at(touched[i].second);
            entry.needed = false;
            entry.use = ++clock_;
        }
        touched.resize(from);
    };
    std::vector<std::pair<uint64_t, Entry*>> stale;
    for (const uint64_t key : keys) { // protéger aussi les tuiles déjà prêtes pendant la descente
        Entry& entry = need(level, key);
        if (!entry.valid) stale.emplace_back(key, &entry);
    }
    const size_t own = touched.size();
    const size_t batch = level > 4 ? 1 : level == 0 ? std::max<size_t>(stale.size(), 1) : size_t(256) >> (2 * level);
    for (size_t first = 0; first < stale.size(); first += batch) {
        const size_t n = std::min(batch, stale.size() - first);
        std::deque<Job> jobs;
        for (size_t i = first; i < first + n; ++i) jobs.emplace_back(level, stale[i].first, stale[i].second, kNone);
        for (size_t i = 0; i < jobs.size() && jobs[i].level > 0; ++i) {
            const int l = jobs[i].level - 1, x = jobs[i].tx * 2, y = jobs[i].ty * 2;
            const Rect below = extent(l);
            std::vector<uint64_t> children;
            for (int ty = y; ty < y + 2 && ty * kTile < below.h; ++ty)
                for (int tx = x; tx < x + 2 && tx * kTile < below.w; ++tx) children.push_back(tileKey(tx, ty));
            if (level > 4) { // un lot par tuile
                prepareTiles(doc, l, children);
                for (const uint64_t key : children) need(l, key);
                continue;
            }
            for (const uint64_t key : children)
                if (Entry& entry = need(l, key); !entry.valid) {
                    jobs.emplace_back(l, key, &entry, i);
                    ++jobs[i].waits;
                }
        }
        std::vector<Job*> ready;
        for (Job& job : jobs)
            if (job.waits == 0) ready.push_back(&job);
        parallelFor(ready.size(), [&](size_t i) {
            for (Job* job = ready[i]; job; job = job->parent != kNone && --jobs[job->parent].waits == 0 ? &jobs[job->parent] : nullptr)
                compute(doc, job->level, job->tx, job->ty, *job->slot);
        });
        for (size_t i = jobs.size(); i-- > 0;) { // du bas vers le haut
            jobs[i].slot->version = ++counter_;
            jobs[i].slot->valid = true;
        }
        release(own);
        trim();
    }
    trim();
    release(0);
}

void Pyramid::take(Pyramid& made, const std::function<bool(const Rect&)>& stale)
{
    if (made.w_ != w_ || made.h_ != h_) return;
    for (size_t level = 0; level < levels_.size(); ++level)
        for (auto& [key, from] : made.levels_[level]) {
            if (!from.valid) continue;
            const int side = kTile << level;
            if (const auto at = levels_[level].find(key); (at != levels_[level].end() && at->second.valid) || stale({tileKeyX(key) * side, tileKeyY(key) * side, side, side})) continue;
            Entry& entry = levels_[level][key];
            std::swap(entry.tile, from.tile);
            entry.valid = true;
            entry.version = ++counter_;
            entry.use = ++clock_;
        }
    trim();
}

void Pyramid::trim()
{
    size_t count = 0;
    for (const auto& map : levels_) count += map.size();
    if (count <= maxTiles_) return;

    // Les niveaux réduits qui tiennent ensemble dans les cinq huitièmes du budget partent en dernier : refaire une de leurs
    // tuiles demande d'en recomposer jusqu'à 4^niveau à taille réelle, à chaque retouche d'un très grand document vu en entier.
    size_t reduced = levels_.size(), total = 0;
    while (reduced > 0) {
        const Rect e = extent(static_cast<int>(reduced) - 1);
        total += static_cast<size_t>((e.w + kTile - 1) / kTile) * static_cast<size_t>((e.h + kTile - 1) / kTile);
        if (total > maxTiles_ * 5 / 8) break;
        --reduced;
    }
    // Écarter en priorité les tuiles périmées, puis les moins récemment demandées. Compter aussi les entrées transparentes,
    // sans pixels.
    struct Candidate {
        size_t level;
        uint64_t key, use;
        bool last;
    };
    std::vector<Candidate> old;
    for (size_t i = 0; i < levels_.size(); ++i)
        for (const auto& [key, entry] : levels_[i])
            if (!entry.needed) old.push_back({i, key, entry.valid ? entry.use : 0, entry.valid && i >= reduced});
    const size_t remove = std::min(count - maxTiles_, old.size());
    if (remove < old.size())
        std::nth_element(old.begin(), old.begin() + static_cast<std::ptrdiff_t>(remove), old.end(),
                         [](const Candidate& a, const Candidate& b) { return std::pair(a.last, a.use) < std::pair(b.last, b.use); });
    for (size_t i = 0; i < remove; ++i) levels_[old[i].level].erase(old[i].key);
}

void Pyramid::compute(const Document& doc, int level, int tx, int ty, Slot& slot) const
{
    const Rect part = Rect{tx * kTile, ty * kTile, kTile, kTile}.intersected(extent(level));
    // Une tuile déjà allouée et que personne d'autre ne tient est réutilisée
    const auto fresh = [&slot] {
        if (!slot.tile || slot.tile.use_count() > 1) slot.tile = std::make_shared<Tile>();
        return slot.tile.get();
    };

    if (level == 0) {
        if (ready_ && !source_ && std::any_of(covered_.begin(), covered_.end(), [&](const Rect& r) { return r.intersected(part) == part; })) {
            // Sans filtre d'affichage, la tuile elle-même, sans la recopier : fresh ne touche pas à une tuile partagée
            if (const auto it = ready_->tiles().find(tileKey(tx, ty)); !filter_ && it != ready_->tiles().end() && it->second && !it->second->px.empty() && !it->second->native) {
                slot.tile = it->second;
                return;
            }
            Tile* t = fresh();
            ready_->readRect(part, t->px.data(), kTile * 4);
            if (filter_) filter_(t->px.data(), part.w, part.h, kTile * 4);
            return;
        }
        if (viewIsPlain(doc) && !doc.hasContent(part)) { // couches montrées autrement : rien n'est vide
            slot.tile.reset();
            return;
        }
        Tile* t = fresh();
        if (source_ && viewIsPlain(doc)) source_(doc, part, t->px.data(), kTile * 4);
        else compositeView(doc, part, t->px.data(), kTile * 4); // affichage : couches montrées (panneau Couches)
        if (filter_) filter_(t->px.data(), part.w, part.h, kTile * 4);
        return;
    }

    // Moyenne de 2 × 2 pixels du niveau précédent ; chaque quart de la tuile vient d'une tuile de ce niveau
    const auto& below = levels_[static_cast<size_t>(level - 1)];
    const Tile* child[2][2];
    bool any = false;
    for (int qy = 0; qy < 2; ++qy) {
        for (int qx = 0; qx < 2; ++qx) {
            const auto it = below.find(tileKey(tx * 2 + qx, ty * 2 + qy));
            child[qy][qx] = it != below.end() ? it->second.tile.get() : nullptr;
            any = any || child[qy][qx];
        }
    }
    if (!any) {
        slot.tile.reset();
        return;
    }
    Tile* out = fresh();
    const Rect src = extent(level - 1); // au bord, le pixel manquant est remplacé par son voisin
    constexpr int half = kTile / 2;
    for (int y = 0; y < part.h; ++y) {
        const Tile* rowChild[2] = {child[y / half][0], child[y / half][1]};
        const int sy0 = (y % half) * 2;
        const int sy1 = (part.y + y) * 2 + 1 < src.h ? sy0 + 1 : sy0;
        uint8_t* dst = out->at(0, y);
        for (int x = 0; x < part.w; ++x, dst += 4) {
            const Tile* c = rowChild[x / half];
            if (!c) {
                dst[0] = dst[1] = dst[2] = dst[3] = 0;
                continue;
            }
            const int sx0 = (x % half) * 2;
            const int sx1 = (part.x + x) * 2 + 1 < src.w ? sx0 + 1 : sx0;
            if (sampled_) {
                std::copy_n(c->at(sx0, sy0), 4, dst);
                continue;
            }
            const uint8_t *a = c->at(sx0, sy0), *b = c->at(sx1, sy0), *d = c->at(sx0, sy1), *e = c->at(sx1, sy1);
            for (int k = 0; k < 4; ++k) dst[k] = static_cast<uint8_t>((a[k] + b[k] + d[k] + e[k] + 2) >> 2);
        }
    }
}

std::shared_ptr<const TileBuffer> composeTiles(const Document& doc, const std::vector<Rect>& wanted)
{
    std::map<std::pair<int, int>, std::shared_ptr<Tile>> tiles;
    for (const Rect& w : wanted) {
        const Rect r = w.intersected(doc.bounds());
        for (int ty = r.y / kTile; ty * kTile < r.bottom(); ++ty)
            for (int tx = r.x / kTile; tx * kTile < r.right(); ++tx) tiles.try_emplace({tx, ty});
    }
    std::vector<decltype(tiles)::value_type*> list;
    for (auto& t : tiles) list.push_back(&t);
    const auto hold = doc.spatialHold();
    parallelFor(list.size(), [&](size_t i) {
        auto& [at, tile] = *list[i];
        tile = std::make_shared<Tile>();
        compositeView(doc, Rect{at.first * kTile, at.second * kTile, kTile, kTile}.intersected(doc.bounds()), tile->px.data(), kTile * 4);
    });
    auto pixels = std::make_shared<TileBuffer>();
    for (auto& [at, tile] : tiles) pixels->setTile(at.first, at.second, std::move(tile));
    return pixels;
}

std::shared_ptr<const TileBuffer> draftTiles(const Document& doc, const std::vector<Rect>& wanted, int level)
{
    if (level <= 0) return composeTiles(doc, wanted);
    const Document small = reducedForPreview(doc, level);
    std::vector<Rect> parts;
    for (const Rect& w : wanted) {
        const Rect r = w.intersected(doc.bounds());
        if (r.empty()) continue;
        const int x = r.x >> level, y = r.y >> level;
        parts.push_back({x, y, ((r.right() - 1) >> level) + 1 - x, ((r.bottom() - 1) >> level) + 1 - y});
    }
    const auto from = composeTiles(small, parts);
    std::map<std::pair<int, int>, std::shared_ptr<Tile>> tiles;
    for (const Rect& w : wanted) {
        const Rect r = w.intersected(doc.bounds());
        for (int ty = r.y / kTile; ty * kTile < r.bottom(); ++ty)
            for (int tx = r.x / kTile; tx * kTile < r.right(); ++tx) tiles.try_emplace({tx, ty});
    }
    std::vector<decltype(tiles)::value_type*> list;
    for (auto& t : tiles) list.push_back(&t);
    parallelFor(list.size(), [&](size_t i) {
        auto& [at, tile] = *list[i];
        tile = std::make_shared<Tile>();
        const Rect part = Rect{at.first * kTile, at.second * kTile, kTile, kTile}.intersected(doc.bounds());
        const int x = part.x >> level, w = ((part.right() - 1) >> level) + 1 - x;
        std::vector<uint8_t> row(static_cast<size_t>(w) * 4);
        for (int v = 0; v < part.h; ++v) {
            uint8_t* const out = tile->at(0, v);
            if (const int y = (part.y + v) >> level; v > 0 && y == (part.y + v - 1) >> level) {
                std::copy_n(tile->at(0, v - 1), static_cast<size_t>(part.w) * 4, out);
                continue;
            } else {
                from->readRect({x, y, w, 1}, row.data(), w * 4);
            }
            for (int u = 0; u < part.w; ++u) std::copy_n(&row[static_cast<size_t>(((part.x + u) >> level) - x) * 4], 4, out + static_cast<size_t>(u) * 4);
        }
    });
    auto pixels = std::make_shared<TileBuffer>();
    for (auto& [at, tile] : tiles) pixels->setTile(at.first, at.second, std::move(tile));
    return pixels;
}

void composeLevel(const Document& doc, const Pyramid::Look& look, int level, Rect r, uint8_t* out, std::ptrdiff_t stride)
{
    const auto sizeAt = [&look](int l) { return std::pair((look.width + (1 << l) - 1) >> l, (look.height + (1 << l) - 1) >> l); };
    const auto [w, h] = sizeAt(level);
    r = r.intersected({0, 0, w, h});
    if (r.empty()) return;
    // Taille réelle : par tuiles, comme la pyramide
    Rect at = Rect{r.x << level, r.y << level, r.w << level, r.h << level}.intersected({0, 0, look.width, look.height});
    std::vector<uint8_t> px(level > 0 ? static_cast<size_t>(at.w) * static_cast<size_t>(at.h) * 4 : 0);
    uint8_t* const base = level > 0 ? px.data() : out;
    const std::ptrdiff_t baseStride = level > 0 ? static_cast<std::ptrdiff_t>(at.w) * 4 : stride;
    const int tx0 = at.x / kTile, ty0 = at.y / kTile, columns = (at.right() - 1) / kTile - tx0 + 1, rows = (at.bottom() - 1) / kTile - ty0 + 1;
    const auto hold = doc.spatialHold();
    const bool sourced = look.source && viewIsPlain(doc);
    parallelFor(static_cast<size_t>(columns) * static_cast<size_t>(rows), [&](size_t i) {
        const int tx = tx0 + static_cast<int>(i) % columns, ty = ty0 + static_cast<int>(i) / columns;
        const Rect part = Rect{tx * kTile, ty * kTile, kTile, kTile}.intersected(at);
        uint8_t* const to = base + (part.y - at.y) * baseStride + static_cast<std::ptrdiff_t>(part.x - at.x) * 4;
        if (sourced) look.source(doc, part, to, baseStride);
        else compositeView(doc, part, to, baseStride);
        if (look.filter) look.filter(to, part.w, part.h, baseStride);
    });
    // Puis les moyennes de Pyramid::compute, d'un niveau au suivant
    for (int l = 1; l <= level; ++l) {
        const Rect from = at;
        const auto [lw, lh] = sizeAt(l);
        const int k = level - l;
        at = Rect{r.x << k, r.y << k, r.w << k, r.h << k}.intersected({0, 0, lw, lh});
        std::vector<uint8_t> half(l < level ? static_cast<size_t>(at.w) * static_cast<size_t>(at.h) * 4 : 0);
        uint8_t* const to = l < level ? half.data() : out;
        const std::ptrdiff_t toStride = l < level ? static_cast<std::ptrdiff_t>(at.w) * 4 : stride;
        parallelFor(static_cast<size_t>(at.h), [&](size_t row) {
            const int y = static_cast<int>(row);
            const uint8_t* const upper = px.data() + static_cast<size_t>(y) * 2 * static_cast<size_t>(from.w) * 4;
            const uint8_t* const lower = y * 2 + 1 < from.h ? upper + static_cast<size_t>(from.w) * 4 : upper; // au bord, le pixel manquant est son voisin
            uint8_t* dst = to + y * toStride;
            for (int x = 0; x < at.w; ++x, dst += 4) {
                const size_t left = static_cast<size_t>(x) * 8, right = x * 2 + 1 < from.w ? left + 4 : left;
                if (look.sampled) {
                    std::copy_n(upper + left, 4, dst);
                    continue;
                }
                for (size_t c = 0; c < 4; ++c) dst[c] = static_cast<uint8_t>((upper[left + c] + upper[right + c] + lower[left + c] + lower[right + c] + 2) >> 2);
            }
        });
        px = std::move(half);
    }
}

} // namespace img

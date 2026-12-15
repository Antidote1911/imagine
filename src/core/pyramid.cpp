#include "pyramid.h"

#include "parallel.h"

#include <cmath>

namespace img {

void Pyramid::reset(int docWidth, int docHeight)
{
    w_ = std::max(docWidth, 0);
    h_ = std::max(docHeight, 0);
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

void Pyramid::setDisplayFilter(DisplayFilter filter, Source source)
{
    source_ = std::move(source);
    filter_ = std::move(filter);
    invalidate({0, 0, w_, h_});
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
    auto& map = levels_[static_cast<size_t>(level)];
    struct Job {
        int tx, ty;
        Slot* slot;
    };
    std::vector<Job> jobs;
    Rect needed; // en pixels de ce niveau
    for (int ty = r.y / kTile; ty <= (r.bottom() - 1) / kTile; ++ty) {
        for (int tx = r.x / kTile; tx <= (r.right() - 1) / kTile; ++tx) {
            Slot& s = map[tileKey(tx, ty)]; // créée ici : la table ne change plus pendant le calcul en parallèle
            if (s.valid) continue;
            jobs.push_back({tx, ty, &s});
            needed = needed.united({tx * kTile, ty * kTile, kTile, kTile});
        }
    }
    if (jobs.empty()) return;
    // Un niveau réduit se calcule à partir du niveau précédent, qui doit être prêt
    if (level > 0) prepare(doc, level - 1, {needed.x * 2, needed.y * 2, needed.w * 2, needed.h * 2});

    parallelFor(jobs.size(), [&](size_t i) { compute(doc, level, jobs[i].tx, jobs[i].ty, *jobs[i].slot); });
    for (const Job& j : jobs) {
        j.slot->version = ++counter_;
        j.slot->valid = true;
    }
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
            const uint8_t *a = c->at(sx0, sy0), *b = c->at(sx1, sy0), *d = c->at(sx0, sy1), *e = c->at(sx1, sy1);
            for (int k = 0; k < 4; ++k) dst[k] = static_cast<uint8_t>((a[k] + b[k] + d[k] + e[k] + 2) >> 2);
        }
    }
}

} // namespace img

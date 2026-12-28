#include "slices.h"

#include "document.h"
#include "geometry.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <optional>
#include <set>
#include <tuple>

namespace img {

namespace {

// Réunit vers le bas les bandes (données de haut en bas) de mêmes colonnes
std::vector<Rect> mergeDown(const std::vector<Rect>& runs)
{
    std::vector<Rect> out;
    std::map<std::tuple<int, int, int>, size_t> open; // (gauche, droite, bas) → tranche qui continue
    for (const Rect& r : runs) {
        const auto it = open.find({r.x, r.x + r.w, r.y});
        if (it != open.end()) {
            const size_t i = it->second;
            open.erase(it);
            out[i].h = r.y + r.h - out[i].y;
            open[{r.x, r.x + r.w, r.y + r.h}] = i;
        } else {
            open[{r.x, r.x + r.w, r.y + r.h}] = out.size();
            out.push_back(r);
        }
    }
    return out;
}

// Partage canvas entre rects (les derniers au-dessus) : morceaux visibles de chacun, et morceaux libres
std::pair<std::vector<std::vector<Rect>>, std::vector<Rect>> partition(Rect canvas, const std::vector<Rect>& rects)
{
    std::vector<std::vector<Rect>> owned(rects.size());
    std::vector<Rect> freeRuns;
    if (canvas.empty()) return {owned, freeRuns};
    std::vector<Rect> clipped;
    std::vector<int> xs{canvas.x, canvas.x + canvas.w}, ys{canvas.y, canvas.y + canvas.h};
    for (const Rect& r : rects) {
        clipped.push_back(r.intersected(canvas));
        if (clipped.back().empty()) continue;
        xs.insert(xs.end(), {clipped.back().x, clipped.back().x + clipped.back().w});
        ys.insert(ys.end(), {clipped.back().y, clipped.back().y + clipped.back().h});
    }
    std::sort(xs.begin(), xs.end());
    xs.erase(std::unique(xs.begin(), xs.end()), xs.end());
    std::sort(ys.begin(), ys.end());
    ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
    const auto xIndex = [&](int x) { return static_cast<size_t>(std::lower_bound(xs.begin(), xs.end(), x) - xs.begin()); };
    const size_t cells = xs.size() - 1;
    std::vector<std::vector<Rect>> ownedRuns(rects.size());
    std::vector<size_t> owner(cells);
    for (size_t b = 0; b + 1 < ys.size(); ++b) {
        const int y0 = ys[b], y1 = ys[b + 1];
        std::fill(owner.begin(), owner.end(), SIZE_MAX);
        // De la tranche la plus haute à la plus basse : chaque case prend la première qui la couvre
        for (size_t i = rects.size(); i-- > 0;) {
            const Rect& r = clipped[i];
            if (r.empty() || r.y > y0 || r.y + r.h < y1) continue;
            for (size_t c = xIndex(r.x); c < xIndex(r.x + r.w); ++c)
                if (owner[c] == SIZE_MAX) owner[c] = i;
        }
        for (size_t c = 0; c < cells;) {
            size_t e = c + 1;
            while (e < cells && owner[e] == owner[c]) ++e;
            const Rect run{xs[c], y0, xs[e] - xs[c], y1 - y0};
            (owner[c] == SIZE_MAX ? freeRuns : ownedRuns[owner[c]]).push_back(run);
            c = e;
        }
    }
    for (size_t i = 0; i < rects.size(); ++i) owned[i] = mergeDown(ownedRuns[i]);
    return {owned, mergeDown(freeRuns)};
}

} // namespace

std::vector<Rect> autoSlices(Rect canvas, const std::vector<Rect>& taken)
{
    return partition(canvas, taken).second;
}

namespace {

// Tranches utilisateur ou d'après un calque, disjointes à l'intérieur de l'image (PhotoCraft #26594, #30834) : les colonnes
// automatiques des côtés continuent sous une tranche ; seule une tranche plus basse qui entre dans une colonne y met fin.
// Rien pour une tranche au bord de l'image ou qui en chevauche une autre : le partage général s'applique.
std::optional<std::vector<Rect>> userAutoSlices(Rect canvas, const std::vector<Slice>& list)
{
    if (list.empty()) return std::nullopt;
    std::vector<Rect> taken;
    for (const Slice& s : list) {
        const Rect r = s.rect;
        if ((s.origin != Slice::Origin::User && s.origin != Slice::Origin::Layer) || r.empty() || r.x <= canvas.x || r.y <= canvas.y || r.right() >= canvas.right() || r.bottom() >= canvas.bottom())
            return std::nullopt;
        taken.push_back(r);
    }
    std::sort(taken.begin(), taken.end(), [](const Rect& a, const Rect& b) { return std::pair{a.y, a.x} < std::pair{b.y, b.x}; });
    // Les colonnes ouvertes couvrent toute la largeur sans trou, chacune de sa première ligne libre jusqu'en bas
    const auto column = [&](int x0, int y0, int x1) { return Rect{x0, y0, x1 - x0, canvas.bottom() - y0}; };
    std::map<int, Rect> open{{canvas.x, canvas}};
    std::vector<Rect> freeRects;
    for (const Rect& r : taken) {
        const int left = std::prev(open.upper_bound(r.x))->first;
        int right = left;
        while (right < r.right()) {
            const auto it = open.find(right);
            if (it == open.end() || it->second.y > r.y) return std::nullopt; // une tranche plus haute occupe encore la colonne
            const Rect c = it->second;
            open.erase(it);
            if (c.y < r.y) freeRects.push_back({c.x, c.y, c.w, r.y - c.y});
            right = c.right();
        }
        for (const Rect& c : {column(left, r.y, r.x), column(r.x, r.bottom(), r.right()), column(r.right(), r.y, right)})
            if (!c.empty()) open[c.x] = c;
    }
    for (const auto& [x, c] : open) freeRects.push_back(c);
    return freeRects;
}

} // namespace

std::vector<ResolvedSlice> resolveSlices(Rect canvas, const std::vector<Slice>& list, const std::string& base)
{
    std::vector<std::vector<Rect>> owned;
    std::vector<Rect> freeRects;
    if (auto columns = userAutoSlices(canvas, list)) {
        for (const Slice& s : list) owned.push_back({s.rect});
        freeRects = std::move(*columns);
    } else {
        std::vector<Rect> rects;
        for (const Slice& s : list) rects.push_back(s.rect);
        std::tie(owned, freeRects) = partition(canvas, rects);
    }
    std::vector<std::pair<std::optional<size_t>, Rect>> all;
    for (size_t i = 0; i < owned.size(); ++i)
        for (const Rect& r : owned[i]) all.emplace_back(i, r);
    for (const Rect& r : freeRects) all.emplace_back(std::nullopt, r);
    std::stable_sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return std::pair{a.second.y, a.second.x} < std::pair{b.second.y, b.second.x}; });
    const bool single = all.size() == 1;
    std::vector<bool> named(list.size());
    std::vector<ResolvedSlice> out;
    for (size_t n = 0; n < all.size(); ++n) {
        const auto& [i, rect] = all[n];
        ResolvedSlice r;
        r.number = static_cast<int>(n) + 1;
        r.rect = rect;
        char num[16];
        std::snprintf(num, sizeof num, "%02d", r.number);
        if (i) {
            const Slice& s = list[*i];
            r.id = s.id;
            r.origin = s.origin;
            const bool first = !named[*i];
            named[*i] = true;
            if (!s.name.empty()) r.name = first ? s.name : s.name + "-" + num;
            else r.name = base + "_" + num;
        } else {
            r.name = single ? base : base + "_" + num;
        }
        out.push_back(std::move(r));
    }
    return out;
}

std::vector<int> evenCuts(int len, int n)
{
    std::vector<int> out;
    for (int i = 1; i < n && n <= len; ++i) out.push_back(static_cast<int>((2 * static_cast<int64_t>(len) * i + n - 1) / (2 * static_cast<int64_t>(n))));
    return out;
}

std::vector<int> pixelCuts(int len, int px)
{
    std::vector<int> out;
    if (px <= 0) return out;
    for (int at = px; at < len; at += px) out.push_back(at);
    return out;
}

void updateLayerSlices(Document& doc)
{
    for (Slice& s : doc.slices) {
        if (s.origin != Slice::Origin::Layer) continue;
        for (const Layer& l : doc.layers())
            if (l.uid == s.layerUid) {
                const Rect b = contentBounds(l);
                if (!b.empty()) s.rect = b;
            }
    }
}

} // namespace img

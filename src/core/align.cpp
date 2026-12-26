#include "align.h"

#include "document.h"
#include "geometry.h"
#include "translate.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <tuple>

namespace img {

namespace {

bool vertical(AlignEdge e)
{
    return e == AlignEdge::Top || e == AlignEdge::VCenter || e == AlignEdge::Bottom;
}

// La coordonnée du repère, doublée pour que les centres restent entiers
long value2(AlignEdge e, const Rect& r)
{
    const long a = vertical(e) ? r.y : r.x, b = vertical(e) ? r.y + r.h : r.x + r.w;
    switch (e) {
    case AlignEdge::Top:
    case AlignEdge::Left: return 2 * a;
    case AlignEdge::Bottom:
    case AlignEdge::Right: return 2 * b;
    default: return a + b;
    }
}

// Rectangle du contenu d'un calque (d'un groupe : de ses calques), dans la zone de travail
Rect layerBounds(const Document& doc, int i)
{
    Rect out;
    for (int k = doc.subtreeStart(i); k <= i; ++k) {
        const Layer& l = doc.layer(k);
        if (l.group) continue;
        const Rect b = contentBounds(l).intersected(doc.bounds());
        if (b.empty()) continue;
        out = out.empty() ? b : out.united(b);
    }
    return out;
}

// Les calques choisis sans ceux qui sont dans un groupe lui-même choisi, avec leur rectangle (s'ils en ont un)
std::vector<std::pair<int, Rect>> items(const Document& doc, const std::vector<int>& layers)
{
    std::vector<std::pair<int, Rect>> out;
    for (int i : layers) {
        bool nested = false;
        for (int g : layers)
            if (g != i && doc.layer(g).group && i >= doc.subtreeStart(g) && i < g) nested = true;
        if (nested) continue;
        const Rect b = layerBounds(doc, i);
        if (!b.empty()) out.emplace_back(i, b);
    }
    return out;
}

// Refus : un calque choisi à la position verrouillée (l'arrière-plan participe), sauf avec une sélection
std::optional<std::string> positionLocked(const Document& doc, const std::vector<int>& layers)
{
    if (doc.hasSelection()) return std::nullopt;
    for (int i : layers) {
        const Layer& l = doc.layer(i);
        if ((l.allLocks() & (LockPosition | LockAll)) && !l.background) return img::arg(img::translate("core", "Le calque « %1 » est verrouillé."), l.name);
    }
    return std::nullopt;
}

// Déplace ; refuse si un calque verrouillé (ou l'arrière-plan) devrait bouger
AlignResult applyMoves(Document& doc, const std::vector<std::tuple<int, int, int>>& moves)
{
    for (const auto& [i, dx, dy] : moves)
        if ((dx || dy) && ((doc.layer(i).allLocks() & (LockPosition | LockAll)) || doc.layer(i).background))
            return {false, img::arg(img::translate("core", "Le calque « %1 » est verrouillé."), doc.layer(i).name), 0};
    AlignResult r{true, {}, 0};
    for (const auto& [i, dx, dy] : moves)
        if (dx || dy) {
            doc.moveLayerBy(i, dx, dy);
            ++r.moved;
        }
    return r;
}

// La sélection occupe-t-elle entièrement son rectangle ?
bool plainRectangle(const Mask& m, const Rect& b)
{
    for (int y = b.y; y < b.y + b.h; ++y)
        for (int x = b.x; x < b.x + b.w; ++x)
            if (m.at(x, y) < 255) return false;
    return true;
}

} // namespace

AlignResult alignLayers(Document& doc, const std::vector<int>& layers, AlignEdge edge)
{
    if (const auto refusal = positionLocked(doc, layers)) return {false, *refusal, 0};
    const auto list = items(doc, layers);
    if (list.empty()) return {false, img::translate("core", "Les calques choisis n'ont pas de contenu à aligner."), 0};
    Rect target;
    bool fromSelection = false;
    if (doc.hasSelection() && !doc.selection().bounds().empty()) {
        target = doc.selection().bounds();
        fromSelection = true;
    } else if (list.size() == 1) {
        target = doc.bounds();
    } else {
        for (const auto& [i, b] : list) target = target.empty() ? b : target.united(b);
    }
    const long t2 = value2(edge, target);
    // Un centre sur un demi-pixel s'arrondit vers +x / +y ; sur une sélection qui n'est pas un simple rectangle,
    // dans l'autre sens (mesures de PhotoCraft)
    bool half = false;
    for (const auto& [i, b] : list) half = half || (t2 - value2(edge, b)) % 2 != 0;
    const long up = (half && fromSelection && !plainRectangle(doc.selection(), target)) ? 0 : 1;
    std::vector<std::tuple<int, int, int>> moves;
    for (const auto& [i, b] : list) {
        const long n = t2 - value2(edge, b) + up;
        const int d = static_cast<int>(n >= 0 ? n / 2 : -((-n + 1) / 2));
        moves.emplace_back(i, vertical(edge) ? 0 : d, vertical(edge) ? d : 0);
    }
    return applyMoves(doc, moves);
}

AlignResult distributeLayers(Document& doc, const std::vector<int>& layers, int kind)
{
    if (const auto refusal = positionLocked(doc, layers)) return {false, *refusal, 0};
    auto list = items(doc, layers);
    if (list.size() < 3) return {false, img::translate("core", "La répartition demande au moins trois calques avec un contenu."), 0};
    const size_t n = list.size();
    std::vector<std::tuple<int, int, int>> moves;
    if (kind >= 6) {
        // Espaces égaux entre voisins ; les calques extrêmes restent en place
        const bool v = kind == 7;
        const auto lo = [v](const Rect& r) { return static_cast<long>(v ? r.y : r.x); };
        const auto hi = [v](const Rect& r) { return static_cast<long>(v ? r.y + r.h : r.x + r.w); };
        // L'ordre est celui des bords de tête ; à égalité, celui des calques (mesures de PhotoCraft)
        std::stable_sort(list.begin(), list.end(), [&](const auto& a, const auto& b) { return lo(a.second) < lo(b.second); });
        const long span = hi(list.back().second) - lo(list.front().second);
        long total = 0;
        for (const auto& [i, r] : list) total += hi(r) - lo(r);
        const double gap = static_cast<double>(span - total) / static_cast<double>(n - 1);
        double cursor = static_cast<double>(lo(list.front().second));
        for (const auto& [i, r] : list) {
            const int d = static_cast<int>(std::floor(cursor - static_cast<double>(lo(r)) + 0.5)) /* un demi-pixel va vers la droite ou le bas */;
            moves.emplace_back(i, v ? 0 : d, v ? d : 0);
            cursor += static_cast<double>(hi(r) - lo(r)) + gap;
        }
    } else {
        const AlignEdge edge = static_cast<AlignEdge>(kind);
        std::stable_sort(list.begin(), list.end(), [&](const auto& a, const auto& b) { return value2(edge, a.second) < value2(edge, b.second); });
        const double first = static_cast<double>(value2(edge, list.front().second)), last = static_cast<double>(value2(edge, list.back().second));
        for (size_t k = 0; k < n; ++k) {
            const double want = first + (last - first) * static_cast<double>(k) / static_cast<double>(n - 1);
            const int d = static_cast<int>(std::floor((want - static_cast<double>(value2(edge, list[k].second))) / 2.0 + 0.5));
            moves.emplace_back(list[k].first, vertical(edge) ? 0 : d, vertical(edge) ? d : 0);
        }
    }
    return applyMoves(doc, moves);
}

} // namespace img

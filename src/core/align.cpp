#include "align.h"

#include "artboard.h"
#include "document.h"
#include "geometry.h"
#include "translate.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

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

// Rectangle du contenu d'un calque (d'un groupe : de ses calques), même hors de la zone de travail : le mesurer coupé
// par elle le déplaçait de trop peu, un peu plus à chaque clic (PhotoCraft #8660)
Rect layerBounds(const Document& doc, int i)
{
    Rect out;
    for (int k = doc.subtreeStart(i); k <= i; ++k) {
        const Layer& l = doc.layer(k);
        if (l.group) continue;
        Rect b = contentBounds(l);
        // Les pixels d'une forme s'arrêtent au bord de la zone de travail : son cadre, lui, va jusqu'au bout
        const Rect canvas = doc.bounds();
        if (l.shape && (b.x <= canvas.x || b.y <= canvas.y || b.right() >= canvas.right() || b.bottom() >= canvas.bottom()))
            if (const Rect frame = shapeFrame(l, doc.color.format.sample, canvas); !frame.empty()) b = frame;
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
std::optional<std::string> positionLocked(const Document& doc, const std::vector<int>& layers, int locks = LockPosition | LockAll)
{
    if (doc.hasSelection()) return std::nullopt;
    for (int i : layers) {
        const Layer& l = doc.layer(i);
        if ((l.allLocks() & locks) && !l.background) return img::arg(img::translate("core", "Le calque « %1 » est verrouillé."), l.name);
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

// Un calque lié participe comme un calque choisi, sauf avec une sélection de pixels, un lien dans un groupe ou un
// groupe lié autour d'un calque choisi. Dans ces cas le premier déplacement du lien entraîne les autres (#30479).
struct Distribution {
    std::vector<int> layers;
    std::unordered_map<uint32_t, std::vector<int>> links;
    bool join = false;
};

Distribution distribution(const Document& doc, const std::vector<int>& chosen, bool align = false)
{
    Distribution d{chosen, {}, !doc.hasSelection()};
    for (int i : chosen)
        if (const auto link = doc.layer(i).link) d.links.try_emplace(link);
    if (d.links.empty()) return d;
    const std::unordered_set<int> picked(chosen.begin(), chosen.end());
    for (int i = 0; i < doc.layerCount(); ++i) {
        const auto group = d.links.find(doc.layer(i).link);
        if (group == d.links.end()) continue;
        group->second.push_back(i);
        if (doc.depth(i) != 0) d.join = false;
        if (doc.layer(i).group && !align)
            for (int j = doc.subtreeStart(i); j < i; ++j)
                if (picked.contains(j)) d.join = false;
    }
    if (d.join) {
        for (const auto& [link, members] : d.links)
            for (int i : members)
                if (!picked.contains(i)) d.layers.push_back(i);
        std::ranges::sort(d.layers); // à égalité, l'ordre de la pile
    }
    return d;
}

// Sans les calques d'un groupe lui aussi choisi, qui les emporte (PhotoCraft #30481)
std::vector<int> outermost(const Document& doc, const std::vector<int>& layers)
{
    const std::unordered_set<int> all(layers.begin(), layers.end());
    std::vector<int> out;
    for (int i : layers) {
        int g = doc.parentOf(i);
        while (g >= 0 && !all.contains(g)) g = doc.parentOf(g);
        if (g < 0) out.push_back(i);
    }
    return out;
}

using Move = std::tuple<int, int, int>;

std::vector<Move> withLinkedMoves(const Document& doc, const Distribution& d, const std::vector<Move>& moves)
{
    if (d.links.empty()) return moves;
    // Un partenaire sans contenu n'a pas sa place dans la rangée mais son masque le suit.
    std::unordered_set<int> own, moved;
    std::unordered_set<uint32_t> carried;
    if (d.join)
        for (const auto& [i, dx, dy] : moves) own.insert(i);
    std::vector<Move> out;
    for (const auto& [i, dx, dy] : moves) {
        if (moved.insert(i).second) out.emplace_back(i, dx, dy);
        const auto group = d.links.find(doc.layer(i).link);
        if (group == d.links.end() || !carried.insert(group->first).second) continue;
        for (int j : group->second)
            if (!own.contains(j) && moved.insert(j).second) out.emplace_back(j, dx, dy);
    }
    // Un descendant du groupe déplacé se déplace déjà avec lui.
    std::erase_if(out, [&](const Move& move) {
        for (int g = doc.parentOf(std::get<0>(move)); g >= 0; g = doc.parentOf(g))
            if (moved.contains(g)) return true;
        return false;
    });
    return out;
}

// Le cadre d'un calque aligné seul : son plan de travail, ou la zone de travail pour un plan lui-même
std::optional<Rect> alignmentBoard(const Document& doc, int layer)
{
    const int board = artboardOf(doc, layer);
    if (board < 0) return std::nullopt;
    return board == layer ? doc.bounds() : doc.layer(board).artboard->rect;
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

AlignResult alignLayers(Document& doc, const std::vector<int>& layers, AlignEdge edge, bool toCanvas)
{
    // Un calque lié à un calque choisi s'aligne comme s'il était choisi, et compte dans le cadre (PhotoCraft #18445)
    Distribution d = distribution(doc, layers, true);
    if (toCanvas) {
        d.layers = layers;
        d.join = false;
    }
    const bool partners = d.layers.size() > layers.size();
    if (const auto refusal = positionLocked(doc, d.layers)) return {false, *refusal, 0};
    if (outermost(doc, layers).size() != layers.size())
        return {false, img::translate("core", "un groupe ne s'aligne pas avec l'un de ses propres calques."), 0};
    const auto chosen = items(doc, layers);
    const auto list = partners ? items(doc, d.layers) : chosen;
    if (chosen.empty()) return {false, img::translate("core", "Les calques choisis n'ont pas de contenu à aligner."), 0};
    Rect target;
    bool fromSelection = false;
    if (toCanvas) {
        target = doc.bounds();
    } else if (doc.hasSelection() && !doc.selection().bounds().empty()) {
        target = doc.selection().bounds();
        fromSelection = true;
    } else if (layers.size() == 1) {
        // Un calque seul : son partenaire lié vient à lui ; sinon il s'aligne sur son plan de travail, et un plan sur la zone de
        // travail ; ailleurs, il faut deux calques ou une sélection (#7945, #18442)
        const auto board = alignmentBoard(doc, layers.front());
        if (!partners && !board) return {false, img::translate("core", "choisissez au moins deux calques, ou faites une sélection."), 0};
        target = partners ? chosen.front().second : *board;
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
    // Sans partenaire qui s'aligne lui-même, les calques liés suivent le leur
    return applyMoves(doc, partners ? moves : withLinkedMoves(doc, d, moves));
}

bool canAlignLayers(const Document& doc, const std::vector<int>& layers, bool toCanvas)
{
    if (layers.empty()) return false;
    if (toCanvas) return !positionLocked(doc, layers); // un calque seul aussi, et « Tout verrouiller » grise
    const Distribution d = distribution(doc, layers, true);
    // « Tout verrouiller » laisse le menu actif, la commande signale le refus.
    if (positionLocked(doc, d.layers, LockPosition)) return false;
    return d.layers.size() >= 2 || (doc.hasSelection() && !doc.selection().bounds().empty()) || alignmentBoard(doc, layers.front());
}

bool canDistributeLayers(const Document& doc, const std::vector<int>& layers)
{
    const Distribution d = distribution(doc, layers);
    if (d.layers.size() < 3) return false;
    if (std::ranges::any_of(d.layers, [&](int i) { return doc.layer(i).background; })) return false;
    // « Tout verrouiller » laisse le menu actif, la commande signale le refus.
    return !positionLocked(doc, outermost(doc, d.layers), LockPosition);
}

AlignResult distributeLayers(Document& doc, const std::vector<int>& layers, int kind)
{
    const Distribution d = distribution(doc, layers);
    if (const auto refusal = positionLocked(doc, outermost(doc, d.layers))) return {false, *refusal, 0};
    auto list = items(doc, d.layers);
    // Deux calques qui ont un contenu sont déjà à leur place ; un troisième, vide ou de réglage, suffit à compter l'étape (PhotoCraft #30488)
    if (list.size() == 2 && outermost(doc, d.layers).size() >= 3) return {true, {}, 0};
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
    return applyMoves(doc, withLinkedMoves(doc, d, moves));
}

} // namespace img

#include "artboard.h"

#include "document.h"
#include "geometry.h"
#include "fileformat.h"
#include "translate.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string_view>

namespace img {

const std::vector<ArtboardPreset>& artboardPresets()
{
    static const std::vector<ArtboardPreset> presets = {
        {"iPhone 8/7/6", 750, 1334},   {"iPhone 14", 390, 844},     {"iPhone 14 Pro Max", 430, 932}, {"Android 1080p", 360, 640},
        {"iPad Pro 12.9", 1024, 1366}, {"Web 1280", 1280, 800},     {"Web 1366", 1366, 768},         {"Web 1920", 1920, 1080},
        {"Instagram Post", 1080, 1080}, {"Letter", 612, 792},        {"A4", 595, 842},
    };
    return presets;
}

int makeArtboard(Document& doc, Rect rect, Artboard board, std::string name, bool takeBackground, bool bySteps)
{
    board.rect = rect;
    bool first = true;
    for (const Layer& l : doc.layers()) first = first && !l.artboard;
    std::vector<Layer> layers = doc.layers();
    Layer g;
    g.name = std::move(name);
    g.group = true;
    g.blend = BlendMode::PassThrough; // comme les groupes ; le plan est fusionné à part (document.cpp)
    g.artboard = board;
    // Le premier plan de travail prend l'Arrière-plan, devenu calque ordinaire, s'il le touche (PhotoCraft)
    if (takeBackground && first && !layers.empty() && layers.front().background) {
        Layer bg = layers.front();
        bg.background = false;
        bg.name = translate("core", "Calque 0"); // comme Calque › Nouveau › Calque d'après l'arrière-plan
        if (!rect.intersected(doc.bounds()).empty()) {
            layers.erase(layers.begin());
            bg.depth = 1;
            layers.push_back(std::move(bg));
        } else {
            layers.front() = std::move(bg);
        }
    }
    int at = static_cast<int>(layers.size());
    // La commande le pose juste au-dessus du calque actif s'il est au premier niveau, ou du plan qui le contient ; ailleurs, en
    // haut de la pile (PhotoCraft #25786)
    if (bySteps && doc.hasActive()) {
        int root = doc.active();
        while (doc.parentOf(root) >= 0) root = doc.parentOf(root);
        if (root == doc.active() || doc.layer(root).artboard)
            for (at = root + 1; at < static_cast<int>(layers.size()) && layers[static_cast<size_t>(at)].clipped;) ++at; // sans couper un écrêtage
    }
    layers.insert(layers.begin() + at, std::move(g));
    for (Layer& l : layers) l.selected = false;
    doc.restore(std::move(layers), at, doc.selection());
    if (bySteps) growCanvasBySteps(doc);
    else fitCanvasToArtboards(doc);
    return at;
}

int addArtboardBeside(Document& doc, int index, ArtboardSide side, bool copy, std::string name)
{
    if (index < 0 || index >= doc.layerCount() || !doc.layer(index).artboard) return -1;
    const Artboard source = *doc.layer(index).artboard;
    const Rect r = source.rect;
    if (r.empty()) return -1;
    // Sur l'axe du bouton, dans le sens du déplacement. Ne sauter que les plans qui
    // recouvrent le nouvel emplacement, avec les mêmes 100 px d'écart des quatre côtés.
    const bool horizontal = side == ArtboardSide::Left || side == ArtboardSide::Right;
    const bool reverse = side == ArtboardSide::Left || side == ArtboardSide::Top;
    const auto interval = [](Rect b, bool alongX) {
        const int64_t start = alongX ? b.x : b.y;
        return std::pair{start, start + (alongX ? b.w : b.h)};
    };
    const auto axis = [&](Rect b) {
        const auto [start, end] = interval(b, horizontal);
        return reverse ? std::pair{-end, -start} : std::pair{start, end};
    };
    const auto [lo, hi] = interval(r, !horizontal);
    std::vector<std::pair<int64_t, int64_t>> obstacles;
    for (const Layer& l : doc.layers()) {
        if (!l.artboard) continue;
        const auto [a, b] = interval(l.artboard->rect, !horizontal);
        if (a < hi && b > lo) obstacles.push_back(axis(l.artboard->rect));
    }
    std::sort(obstacles.begin(), obstacles.end());
    const int64_t length = horizontal ? r.w : r.h;
    int64_t pos = axis(r).second + 100;
    for (const auto& [start, end] : obstacles) {
        if (start >= pos + length) break;
        if (end > pos) pos = end + 100;
    }
    if (reverse) pos = -pos - length;
    const int64_t x = horizontal ? pos : r.x, y = horizontal ? r.y : pos;
    const auto extent = [](int64_t start, int64_t length, int64_t canvas) {
        return std::max(canvas, start + length) - std::min<int64_t>(0, start);
    };
    if (extent(x, r.w, doc.width()) > kMaxDocumentSide || extent(y, r.h, doc.height()) > kMaxDocumentSide) return -1;

    // insertLayers renouvelle les identifiants et recrée les liens internes de la copie.
    std::vector<Layer> layers;
    if (copy) {
        layers.assign(doc.layers().begin() + doc.subtreeStart(index), doc.layers().begin() + index + 1);
    } else {
        Layer& board = layers.emplace_back();
        board.group = true;
        board.blend = BlendMode::PassThrough;
        board.artboard = source;
    }
    layers.back().name = std::move(name);
    Document next = doc;
    next.setActive(index);
    if (!next.insertLayers(std::move(layers))) return -1;
    const int added = next.active();
    const int dx = static_cast<int>(x - r.x), dy = static_cast<int>(y - r.y);
    moveArtboard(next, added, dx, dy);
    fitCanvasToArtboards(next);
    doc = std::move(next);
    return added;
}

void moveArtboard(Document& doc, int i, int dx, int dy)
{
    doc.moveLayerBy(i, dx, dy);
    // Un masque délié reste délié mais vient avec le contenu du plan dupliqué.
    for (int k = doc.subtreeStart(i); k <= i; ++k) {
        Layer& l = doc.layer(k);
        if (l.mask)
            l.mask->each([&](LayerMask& m) {
                if (!m.linked) m.x += dx, m.y += dy;
            });
        if (l.vmask && !l.vmask->linked) translateVectorMask(*l.vmask, dx, dy);
    }
}

namespace {
// Les pixels que dessine une forme, contour compris, même hors du canevas où elle paraîtra s'il grandit
Rect shapeExtent(const Document& doc, int i)
{
    constexpr int64_t kMaxPixels = int64_t{64} << 20; // au-delà, le cadre du tracé
    const Layer& l = doc.layer(i);
    if (l.vmask && (l.vmask->inverted || l.vmask->density < 1)) return doc.bounds();
    const Rect b = shownBounds(doc, i);
    if (b.empty() || static_cast<int64_t>(b.w) * b.h > kMaxPixels) return b;
    Layer shown = l;
    shown.mask.reset();
    rasterizeFill(shown, {b.x - 1, b.y - 1, b.w + 2, b.h + 2});
    rasterizeShapeStroke(shown, b);
    return contentBounds(shown);
}

// Les calques qui se voient dans la pile parent (-1 : le premier niveau) : ni masqués, ni écrêtés à un calque du dessous,
// dont l'étendue les couvre déjà ; écrêtés à un remplissage ou à un réglage, sans étendue, ils comptent pour eux-mêmes
std::vector<int> visibleChildren(const Document& doc, int parent)
{
    std::vector<int> children = doc.childrenOf(parent), out;
    std::ranges::sort(children);
    int base = -1;
    for (const int c : children) {
        const Layer& l = doc.layer(c);
        const bool clipped = l.clipped && base >= 0;
        if (l.visible && (!clipped || (doc.layer(base).visible && (doc.layer(base).adjustment || (doc.layer(base).fill && !doc.layer(base).shape))))) out.push_back(c);
        if (!l.clipped) base = c;
    }
    return out;
}

// Ce que montre un calque libre à côté des plans
Rect besideExtent(const Document& doc, int i)
{
    const Layer& l = doc.layer(i);
    if (l.group) {
        Rect r;
        for (const int c : visibleChildren(doc, i)) r = r.united(besideExtent(doc, c));
        return r;
    }
    if (l.adjustment || l.filterLayer || (l.fill && !l.shape)) return {};
    return l.shape ? shapeExtent(doc, i) : contentBounds(l);
}
} // namespace

namespace {
// Une étendue en 64 bits : deux plans aux deux bouts du plan ne tiendraient pas dans un Rect
struct Span {
    int64_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    bool empty() const { return x1 <= x0 || y1 <= y0; }
    void add(const Rect& r)
    {
        if (r.empty()) return;
        const Span s{r.x, r.y, int64_t{r.x} + r.w, int64_t{r.y} + r.h};
        *this = empty() ? s : Span{std::min(x0, s.x0), std::min(y0, s.y0), std::max(x1, s.x1), std::max(y1, s.y1)};
    }
};

// La zone de travail et tous les plans, masqués compris
Span boardSpan(const Document& doc)
{
    Span s;
    s.add(doc.bounds());
    for (const Layer& l : doc.layers())
        if (l.artboard) s.add(l.artboard->rect);
    return s;
}

// Le canevas prend ce cadre, plus grand ; les échantillonnages de couleur restent sur leur pixel (PhotoCraft #9302)
std::pair<int, int> regrow(Document& doc, const Rect& to)
{
    cropDocument(doc, to, false);
    for (auto& p : doc.samplers) p[0] -= to.x, p[1] -= to.y;
    return {-to.x, -to.y};
}
} // namespace

std::optional<std::vector<std::pair<int, int>>> duplicatedBoardShifts(const Document& dest, const std::vector<Rect>& boards)
{
    constexpr int64_t kGap = 100, kFar = INT32_MAX / 2; // au-delà, un calque ne se déplace plus
    std::vector<std::pair<int, int>> out;
    const auto add = [&](const Rect& r, int64_t dx, int64_t dy) {
        const auto inside = [](int64_t v) { return v >= -kFar && v <= kFar; };
        if (!inside(r.x + dx) || !inside(int64_t{r.x} + r.w + dx) || !inside(r.y + dy) || !inside(int64_t{r.y} + r.h + dy)) return false;
        out.emplace_back(static_cast<int>(dx), static_cast<int>(dy));
        return true;
    };
    Span there;
    for (const Layer& l : dest.layers())
        if (l.artboard) there.add(l.artboard->rect);
    if (there.empty()) {
        for (const Rect& r : boards)
            if (!add(r, r.w + kGap, 0)) return std::nullopt;
        return out;
    }
    for (const int i : visibleChildren(dest, -1))
        if (!dest.layer(i).artboard && !dest.layer(i).background) there.add(besideExtent(dest, i));
    Span all;
    for (const Rect& r : boards) all.add(r);
    const int64_t dx = there.x1 + kGap - all.x0, dy = (there.y0 + there.y1 - all.y0 - all.y1) >> 1; // le demi-pixel vers le haut
    for (const Rect& r : boards)
        if (!add(r, dx, dy)) return std::nullopt;
    return out;
}

std::pair<int, int> fitCanvasToArtboards(Document& doc)
{
    Span all = boardSpan(doc);
    // Un côté plus long que le plus grand canevas reste à sa place : le plan dépasse (PhotoCraft)
    const auto keep = [](int64_t& a, int64_t& b) {
        if (b - a > kMaxDocumentSide) a = 0, b = std::clamp<int64_t>(b, 1, kMaxDocumentSide);
    };
    keep(all.x0, all.x1);
    keep(all.y0, all.y1);
    const Rect grown{static_cast<int>(all.x0), static_cast<int>(all.y0), static_cast<int>(all.x1 - all.x0), static_cast<int>(all.y1 - all.y0)};
    if (grown == doc.bounds()) return {0, 0};
    return regrow(doc, grown);
}

Rect artboardArea(const Document& doc)
{
    Rect all;
    for (const Layer& l : doc.layers())
        if (l.artboard) all = all.united(l.artboard->rect);
    all = all.intersected(doc.bounds());
    return all.empty() || all == doc.bounds() ? Rect{} : all;
}

std::pair<int, int> fitCanvasToDuplicatedBoards(Document& doc)
{
    const Span all = boardSpan(doc);
    const auto growth = [](int64_t over, int64_t side) { return over <= 0 ? 0 : (over / side + 1) * side; };
    const int64_t w = doc.width(), h = doc.height();
    const int64_t left = growth(-all.x0, w), right = growth(all.x1 - w, w);
    const int64_t top = growth(-all.y0, h), bottom = growth(all.y1 - h, h);
    if (left + right + top + bottom == 0) return {0, 0};
    if (left + w + right > kMaxDocumentSide || top + h + bottom > kMaxDocumentSide) return fitCanvasToArtboards(doc); // au plus juste
    return regrow(doc, {static_cast<int>(-left), static_cast<int>(-top), static_cast<int>(left + w + right), static_cast<int>(top + h + bottom)});
}

std::pair<int, int> growCanvasBySteps(Document& doc, const std::vector<Rect>& layers)
{
    Rect all = doc.bounds();
    for (const Layer& l : doc.layers())
        if (l.artboard) all = all.united(l.artboard->rect);
    for (const Rect& r : layers) all = all.united(r);
    const int w = doc.width(), h = doc.height();
    const int left = all.x < 0 ? std::max(w, -all.x) : 0, right = all.right() > w ? std::max(w, all.right() - w) : 0;
    const int top = all.y < 0 ? std::max(h, -all.y) : 0, bottom = all.bottom() > h ? std::max(h, all.bottom() - h) : 0;
    // Au-delà du plus grand canevas, l'étendue exacte
    if (static_cast<int64_t>(left) + w + right <= 300000 && static_cast<int64_t>(top) + h + bottom <= 300000)
        all = {-left, -top, left + w + right, top + h + bottom};
    if (all == doc.bounds()) return {0, 0};
    return regrow(doc, all);
}

bool canMakeArtboardFromGroup(const Document& doc)
{
    const Layer* a = doc.activeLayer();
    if (!a || !a->group || a->artboard || a->frame) return false;
    const std::vector<int> chosen = doc.selectedLayers();
    return std::count_if(chosen.begin(), chosen.end(), [&](int i) { return doc.layer(i).group && !doc.layer(i).frame; }) <= 1;
}

bool canMakeArtboardFromLayers(const Document& doc)
{
    int board = -1;
    const std::vector<int> blocks = doc.selectedBlocks();
    for (int b : blocks) {
        if (doc.layer(b).artboard || doc.layer(b).background) return false;
        const int in = artboardOf(doc, b);
        if (in >= 0 && board >= 0 && in != board) return false;
        if (in >= 0) board = in;
    }
    return !blocks.empty();
}

int artboardAt(const Document& doc, double x, double y)
{
    const int px = static_cast<int>(std::floor(x)), py = static_cast<int>(std::floor(y));
    for (int i = doc.layerCount() - 1; i >= 0; --i)
        if (doc.layer(i).artboard && doc.layer(i).artboard->rect.contains(px, py)) return i;
    return -1;
}

int artboardOf(const Document& doc, int i)
{
    for (int k = i; k >= 0 && k < doc.layerCount(); k = doc.parentOf(k))
        if (doc.layer(k).artboard) return k;
    return -1;
}

Rect shownBounds(const Document& doc, int i)
{
    const Layer& l = doc.layer(i);
    if (l.group) {
        Rect r;
        for (int c : doc.childrenOf(i))
            if (doc.layer(c).visible) r = r.united(shownBounds(doc, c));
        return r;
    }
    if (l.adjustment || l.filterLayer) return {};
    if (l.vmask)
        if (const auto cb = l.vmask->path.controlBounds()) {
            const int x0 = static_cast<int>(std::floor((*cb)[0])), y0 = static_cast<int>(std::floor((*cb)[1]));
            return {x0, y0, std::max(1, static_cast<int>(std::ceil((*cb)[2])) - x0), std::max(1, static_cast<int>(std::ceil((*cb)[3])) - y0)};
        }
    if (l.fill) return doc.bounds();
    return contentBounds(l);
}

Rect newArtboardRect(const Document& doc, int w, int h)
{
    bool any = false;
    int right = 0, top = 0;
    for (const Layer& l : doc.layers())
        if (l.artboard) {
            right = any ? std::max(right, l.artboard->rect.right()) : l.artboard->rect.right();
            top = any ? std::min(top, l.artboard->rect.y) : l.artboard->rect.y;
            any = true;
        }
    return any ? Rect{right + 100, top, w, h} : Rect{0, 0, w, h};
}

namespace {
// Les calques moved vont changer de place : un calque écrêté et sa base qui ne partent pas ensemble se séparent
// (masques d'écrêtage de PhotoCraft)
void releaseSplitClips(Document& doc, const std::vector<int>& moved)
{
    const auto moves = [&](int i) { return std::find(moved.begin(), moved.end(), i) != moved.end(); };
    std::vector<int> parents{-1};
    for (int i = 0; i < doc.layerCount(); ++i)
        if (doc.layer(i).group) parents.push_back(i);
    for (int p : parents) {
        int base = -1;
        for (int k : doc.childrenOf(p)) {
            if (!doc.layer(k).clipped) base = k;
            else if (base >= 0 && moves(k) != moves(base)) doc.layer(k).clipped = false;
        }
    }
}

// Les autres calques que prend Plan de travail d'après un groupe, du bas vers le haut : ceux de premier niveau
// sélectionnés avec lui, sauf l'Arrière-plan ; aucun si le groupe est masqué ou si un autre groupe est choisi
std::vector<int> selectedWithGroup(const Document& doc, int g)
{
    std::vector<int> others;
    if (!doc.layer(g).visible) return others;
    for (int i : doc.selectedLayers()) {
        if (i == g) continue;
        if (doc.layer(i).group) return {};
        if (doc.depth(i) == 0 && !doc.layer(i).background) others.push_back(i);
    }
    return others;
}
} // namespace

int artboardFromGroup(Document& doc, int g, Artboard board)
{
    if (g < 0 || g >= doc.layerCount() || !doc.layer(g).group || doc.layer(g).artboard || doc.layer(g).frame) return -1;
    const bool chosen = g == doc.activeOrNone() || doc.isSelected(g);
    std::vector<uint64_t> others;
    if (chosen)
        for (int i : selectedWithGroup(doc, g)) others.push_back(doc.layer(i).uid);
    // Un groupe imbriqué sort au premier niveau, juste au-dessus de son ancêtre de premier niveau
    if (doc.depth(g) > 0) {
        int top = g;
        while (doc.parentOf(top) >= 0) top = doc.parentOf(top);
        const int count = g - doc.subtreeStart(g) + 1;
        const int at = top + 1 - count;
        if ((g = doc.moveSubtree(g, at, 0)) < 0) return -1;
    }
    Rect rect;
    if (doc.layer(g).visible) rect = shownBounds(doc, g);
    const auto taken = [&](const Layer& l) { return std::find(others.begin(), others.end(), l.uid) != others.end(); };
    std::vector<int> moved;
    for (int i = 0; i < doc.layerCount(); ++i)
        if (taken(doc.layer(i))) {
            moved.push_back(i);
            if (doc.layer(i).visible) rect = rect.united(shownBounds(doc, i));
        }
    if (rect.empty()) {
        // Sans contenu : le canevas, ou la place à droite du plan le plus haut
        rect = doc.bounds();
        for (int k = doc.layerCount() - 1; k >= 0; --k)
            if (k != g && doc.layer(k).artboard) {
                const Rect& b = doc.layer(k).artboard->rect;
                rect = {b.right() + 100, b.y, b.w, b.h};
                break;
            }
    }
    if (!moved.empty()) {
        releaseSplitClips(doc, moved);
        // Ceux d'au-dessous du groupe sous ses calques, ceux d'au-dessus par-dessus, dans leur ordre
        const int start = doc.subtreeStart(g);
        std::vector<Layer> under, below, inside, above, rest;
        for (int i = 0; i < doc.layerCount(); ++i) {
            Layer l = doc.layer(i);
            if (taken(l)) {
                l.depth = 1;
                l.selected = false;
                (i < g ? below : above).push_back(std::move(l));
            } else {
                (i < start ? under : i < g ? inside : rest).push_back(std::move(l));
            }
        }
        for (std::vector<Layer>* part : {&below, &inside, &above, &rest})
            under.insert(under.end(), std::make_move_iterator(part->begin()), std::make_move_iterator(part->end()));
        const uint64_t uid = doc.layer(g).uid;
        g = static_cast<int>(std::find_if(under.begin(), under.end(), [uid](const Layer& l) { return l.uid == uid; }) - under.begin());
        doc.restore(std::move(under), g, doc.selection());
    }
    Layer& l = doc.layer(g);
    board.rect = rect;
    l.artboard = board;
    l.expanded = true;
    l.blend = BlendMode::PassThrough;
    l.opacity = 255;
    doc.setActive(g);
    growCanvasBySteps(doc);
    return doc.active();
}

int artboardFromLayers(Document& doc, std::string name, int w, int h, Artboard board)
{
    if (!canMakeArtboardFromLayers(doc)) return -1;
    const std::vector<int> blocks = doc.selectedBlocks();
    Rect bounds;
    bool nested = false;
    for (int b : blocks) {
        bounds = bounds.united(shownBounds(doc, b));
        nested = nested || artboardOf(doc, b) >= 0;
    }
    if (bounds.empty()) bounds = doc.bounds();
    // Une taille choisie est centrée sur les calques, la demi-pixel arrondie à droite et en bas (PhotoCraft)
    const auto centred = [](int start, int span, int len) { return static_cast<int>(std::floor((2.0 * start + span - len + 1) / 2)); };
    const int bw = w > 0 ? w : bounds.w, bh = h > 0 ? h : bounds.h;
    board.rect = {centred(bounds.x, bounds.w, bw), centred(bounds.y, bounds.h, bh), bw, bh};
    std::vector<Layer> before = doc.layers();
    const int active = doc.active();
    releaseSplitClips(doc, blocks);
    int g = doc.groupSelected(std::move(name));
    // Un plan de travail est toujours au premier niveau : en haut de la pile, ou à la place du calque le plus haut
    // choisi (au-dessus du plan qu'il quitte) quand des calques sortent d'un plan de travail (PhotoCraft)
    if (g >= 0) {
        int top = g;
        while (doc.parentOf(top) >= 0) top = doc.parentOf(top);
        if (!nested) top = doc.layerCount() - 1;
        while (top + 1 < doc.layerCount() && doc.layer(top + 1).clipped) ++top;
        if (top != g) g = doc.moveSubtree(g, top + 1 - (g - doc.subtreeStart(g) + 1), 0);
    }
    if (g < 0) {
        doc.restore(std::move(before), active, doc.selection());
        return -1;
    }
    Layer& l = doc.layer(g);
    l.artboard = board;
    l.expanded = true;
    doc.setActive(g);
    fitCanvasToArtboards(doc);
    return doc.active();
}

namespace {

// Un réglage hors d'un écrêtage, seul ou dans un groupe Transfert, change tout ce qui est dessous
bool reachesBelow(const Document& doc, int i)
{
    const Layer& l = doc.layer(i);
    if (l.adjustment || l.filterLayer) return true;
    if (!l.group || l.blend != BlendMode::PassThrough) return false;
    const std::vector<int> inside = doc.childrenOf(i);
    return std::ranges::any_of(inside, [&](int k) { return doc.layer(k).visible && !(doc.layer(k).clipped && k != inside.front()) && reachesBelow(doc, k); });
}

// Ce calque de premier niveau, montré, peut-il changer un pixel de rect ?
bool changes(const Document& doc, int i, Rect rect)
{
    if (reachesBelow(doc, i)) return true;
    int64_t reach = 0;
    for (int k = doc.subtreeStart(i); k <= i; ++k) {
        const Layer& l = doc.layer(k);
        if (l.vmask && l.vmask->enabled && l.vmask->inverted) return true;
        if (l.style && l.style->active()) reach += effectsMargin(*l.style);
        if (l.stroke) reach += static_cast<int64_t>(std::ceil(std::max(0.f, l.stroke->width)));
    }
    const int more = static_cast<int>(std::min<int64_t>(reach, 100000));
    const Rect shown = shownBounds(doc, i);
    return !shown.empty() && !Rect{shown.x - more, shown.y - more, shown.w + 2 * more, shown.h + 2 * more}.intersected(rect).empty();
}

// Les calques de premier niveau hors de tout plan, au-dessus du plan b, qui le changent sur le canevas ; un calque écrêté sur
// une base laissée de côté l'est aussi (PhotoCraft #22400)
std::vector<int> looseAbove(const Document& doc, int b)
{
    std::vector<int> out;
    bool base = true; // au départ, le plan lui-même
    for (int k : doc.childrenOf(-1)) {
        if (k <= b) continue;
        const Layer& l = doc.layer(k);
        if (l.artboard) {
            base = false; // un groupe ordinaire sur son fond : l'écrêtage prendrait plus que ses calques
            continue;
        }
        if (!l.clipped) base = l.visible && changes(doc, k, doc.layer(b).artboard->rect);
        if (base && l.visible) out.push_back(k);
    }
    return out;
}

using Renderings = std::vector<std::pair<uint64_t, std::shared_ptr<const Layer::FillRendering>>>;

// Un dégradé ou un motif hors des plans garde sur board le cadre du canevas, avec ce qu'il faut aux effets autour ; ses
// pixels sont ceux qu'il montre ici. layers[i] et son contenu (rangs de layers)
void keepFillLayouts(std::vector<Layer>& layers, int from, int to, Rect canvas, Rect board, Renderings& kept)
{
    int reach = 0;
    for (int k = from; k <= to; ++k)
        if (const Layer& l = layers[static_cast<size_t>(k)]; l.style && l.style->active()) reach += 2 * effectsMargin(*l.style);
    // Au bord du canevas le remplissage s'arrête aussi pour ses effets : une ombre interne l'y borde comme sur le canevas
    const Rect area = Rect{board.x - reach, board.y - reach, board.w + 2 * reach, board.h + 2 * reach}.intersected(canvas);
    for (int k = from; k <= to; ++k) {
        Layer& l = layers[static_cast<size_t>(k)];
        if (!l.fill || l.fill->kind == FillContent::Kind::Solid || area.empty()) continue;
        if (!l.showsFillRendering()) {
            Layer shown = l;
            rasterizeFill(shown, canvas, area);
            Plane pixels = shown;
            pixels.x -= l.x;
            pixels.y -= l.y;
            l.fillRendering = std::make_shared<const Layer::FillRendering>(Layer::FillRendering{l.fill, std::move(pixels)});
        }
        kept.emplace_back(l.uid, l.fillRendering);
    }
}

// Un plan qui sort du canevas l'agrandit, ce qui oublie les pixels des remplissages : ceux-ci les gardent
void cropKeeping(Document& doc, Rect r, const Renderings& kept)
{
    cropDocument(doc, r, false);
    for (const auto& [uid, rendering] : kept)
        for (int i = 0; i < doc.layerCount(); ++i)
            if (doc.layer(i).uid == uid) doc.layer(i).fillRendering = rendering;
}

// Les pixels d'un calque hors des plans, coupés au plan ; avec des effets, ce qui dépasse peut y porter une ombre
void cutPixels(std::vector<Layer>& layers, int from, int to, Rect keep)
{
    if (std::any_of(layers.begin() + from, layers.begin() + to + 1, [](const Layer& l) { return l.style && l.style->active(); })) return;
    for (int k = from; k <= to; ++k)
        if (Layer& l = layers[static_cast<size_t>(k)]; l.hasPixels() && !l.smart && !l.text && !l.video && !l.background) l.pixels.clip(keep.translated(-l.x, -l.y));
}

} // namespace

std::pair<Document, Rect> artboardAlone(const Document& doc, int b, bool overlapping, bool background)
{
    const Rect rect = doc.layer(b).artboard->rect;
    Document one = doc;
    const std::vector<int> loose = overlapping ? looseAbove(doc, b) : std::vector<int>();
    // Au premier niveau, seuls restent le plan (et, avec les chevauchements, les plans et les calques visibles au-dessus de lui)
    for (int k : one.childrenOf(-1)) {
        Layer& l = one.layer(k);
        const bool keep = k == b || (overlapping && k > b && l.artboard && l.visible) || std::ranges::binary_search(loose, k);
        if (!keep) l.visible = false;
        if (k == b) l.visible = true;
        if (keep && !background && l.artboard && l.artboard->background == Artboard::Background::White)
            l.artboard->background = Artboard::Background::Transparent;
    }
    // Une partie du plan peut sortir du canevas : le document est rendu sur le rectangle du plan, agrandi au besoin
    if (rect.intersected(one.bounds()) == rect) return {std::move(one), rect};
    const Rect all = one.bounds().united(rect);
    std::vector<Layer> layers = one.layers();
    Renderings kept;
    for (int k : loose) keepFillLayouts(layers, one.subtreeStart(k), k, one.bounds(), rect, kept);
    if (!kept.empty()) one.restore(std::move(layers), one.activeOrNone(), one.selection());
    cropKeeping(one, all, kept);
    return {std::move(one), rect.translated(-all.x, -all.y)};
}

std::vector<uint8_t> renderArtboard(const Document& doc, int b, bool overlapping, bool background)
{
    if (b < 0 || b >= doc.layerCount() || !doc.layer(b).artboard) return {};
    const auto [one, rect] = artboardAlone(doc, b, overlapping, background);
    std::vector<uint8_t> out(static_cast<std::size_t>(rect.w) * rect.h * 4);
    one.composite(rect, out.data(), static_cast<std::ptrdiff_t>(rect.w) * 4);
    return out;
}

Document artboardDocument(const Document& doc, int b, bool overlapping, const std::string& backgroundName)
{
    const Rect rect = doc.layer(b).artboard->rect;
    std::vector<Layer> out;
    for (int i = doc.subtreeStart(b); i <= b; ++i) out.push_back(doc.layer(i));
    out.back().visible = true;
    const std::vector<int> loose = overlapping ? looseAbove(doc, b) : std::vector<int>();
    Renderings kept;
    for (int k : doc.childrenOf(-1)) {
        const Layer& above = doc.layer(k);
        if (std::ranges::binary_search(loose, k)) {
            const int from = static_cast<int>(out.size());
            for (int i = doc.subtreeStart(k); i <= k; ++i) out.push_back(doc.layer(i));
            const int to = static_cast<int>(out.size()) - 1;
            cutPixels(out, from, to, rect);
            keepFillLayouts(out, from, to, doc.bounds(), rect, kept);
            continue;
        }
        if (!overlapping || k <= b || !above.artboard || !above.visible) continue;
        const Artboard board = *above.artboard;
        const Rect overlap = board.rect.intersected(rect);
        if (overlap.empty()) continue;
        Layer group = above;
        group.artboard.reset();
        // Un groupe qui a ses propres réglages les garde, dans un groupe ordinaire : le fond n'en dépend pas
        const bool plain = group.blend == BlendMode::PassThrough && group.opacity == 255 && group.fillOpacity == 255 && !group.mask && !group.vmask && !group.style;
        if (board.background != Artboard::Background::Transparent) {
            Layer fill;
            fill.name = backgroundName;
            if (const size_t at = fill.name.find("%1"); at != std::string::npos) fill.name.replace(at, 2, above.name);
            fill.depth = 1;
            fill.pixels.fillRect(overlap, board.fill());
            out.push_back(std::move(fill));
        }
        for (int i = doc.subtreeStart(k); i < k; ++i) {
            out.push_back(doc.layer(i));
            out.back().depth += plain ? 0 : 1;
        }
        Layer outer = group;
        if (!plain) {
            group.depth = 1;
            group.clipped = false;
            out.push_back(std::move(group));
            outer = Layer();
            outer.name = above.name;
            outer.group = true;
            outer.blend = BlendMode::PassThrough;
        }
        outer.mask.emplace(uint8_t{0}); // ce qui dépasse du plan reste caché
        outer.mask->pixels.fillRect(board.rect, {255, 255, 255, 255});
        out.push_back(std::move(outer));
    }
    Document one = doc;
    one.channels.clear();
    one.comps = {};
    one.restore(std::move(out), b - doc.subtreeStart(b));
    cropKeeping(one, rect, kept);
    return one;
}

std::vector<std::string> artboardFileNames(const Document& doc, const std::vector<int>& boards, const std::string& prefix, bool spaceToDash)
{
    std::vector<std::string> names;
    std::vector<std::string> taken; // en minuscules
    const auto lower = [](std::string t) {
        for (char& c : t) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return t;
    };
    for (int b : boards) {
        std::string name = prefix + doc.layer(b).name;
        for (char& c : name) {
            if (c == ' ' && spaceToDash) c = '-';
            else if (std::string_view("/\\:*?\"<>|").find(c) != std::string_view::npos || static_cast<unsigned char>(c) < 32) c = '_';
        }
        if (name.empty()) name = "_";
        std::string unique = name;
        for (int k = 2; std::find(taken.begin(), taken.end(), lower(unique)) != taken.end(); ++k) unique = name + "-" + std::to_string(k);
        taken.push_back(lower(unique));
        names.push_back(unique);
    }
    return names;
}

namespace {
bool guideIn(const Guide& g, const Rect& r)
{
    return g.vertical ? g.position > r.x && g.position < r.x + r.w : g.position > r.y && g.position < r.y + r.h;
}
} // namespace

bool autoNest(Document& doc, const std::vector<int>& moved)
{
    struct Board {
        int at;
        Rect rect;
    };
    std::vector<Board> boards; // visibles, du haut vers le bas
    for (int i = doc.layerCount() - 1; i >= 0; --i)
        if (const Layer& l = doc.layer(i); l.artboard && l.visible) boards.push_back({i, l.artboard->rect});
    if (std::none_of(doc.layers().begin(), doc.layers().end(), [](const Layer& l) { return l.artboard.has_value(); })) return false;
    const auto isMoved = [&](int i) { return std::find(moved.begin(), moved.end(), i) != moved.end(); };
    // Un plan verrouillé ne capture pas de calque. Un calque verrouillé, ou un groupe qui l’entoure,
    // garde son parent même s’il est déplacé entièrement hors du plan.
    const auto closed = [&](int b) { return (doc.layer(b).locks & (LockAutoNest | LockAll)) != 0; };
    const auto area = [](const Rect& r) { return r.empty() ? int64_t{0} : static_cast<int64_t>(r.w) * r.h; };
    const auto byArea = [&](const std::vector<Board>& among, const Rect& b) {
        int best = -1;
        int64_t most = 0;
        for (const Board& x : among)
            if (const int64_t on = area(x.rect.intersected(b)); on * 10 > area(b) && on > most) best = x.at, most = on;
        return best;
    };
    std::vector<Board> takers; // plans déplacés, qui prennent les calques libres
    for (const Board& b : boards)
        if (isMoved(b.at) && !closed(b.at)) takers.push_back(b);
    const auto stays = [&](int i) {
        for (int k = i; k >= 0; k = doc.parentOf(k))
            if (closed(k)) return true;
        return false;
    };
    std::vector<std::pair<uint64_t, int>> plan; // calque (uid), plan qui le prend (rang, ou −1)
    for (int i = 0; i < doc.layerCount(); ++i) {
        const Layer& l = doc.layer(i);
        const bool own = isMoved(i);
        if (l.artboard || l.background || (!own && (l.depth > 0 || takers.empty()))) continue;
        if (own && std::any_of(moved.begin(), moved.end(), [&](int k) { return k > i && doc.subtreeStart(k) <= i; })) continue; // son groupe le porte
        // Un calque écrêté va où va sa base
        if (l.clipped) {
            int base = i - 1;
            while (base >= 0 && doc.layer(base).depth >= l.depth && (doc.layer(base).depth > l.depth || doc.layer(base).clipped)) --base;
            if (base >= 0 && doc.layer(base).depth == l.depth) continue;
        }
        const Rect b = shownBounds(doc, i);
        if (b.empty()) continue;
        const int from = artboardOf(doc, i);
        int to = -1;
        if (own) {
            const bool touches = from >= 0 && !doc.layer(from).artboard->rect.intersected(b).empty();
            if (touches && !doc.layer(from).visible) continue;
            const int cx = b.x + b.w / 2, cy = b.y + b.h / 2;
            const auto under = std::find_if(boards.begin(), boards.end(), [&](const Board& x) { return x.rect.contains(cx, cy); });
            to = under != boards.end() ? under->at : touches ? from : byArea(boards, b);
            if (to >= 0 && closed(to)) to = touches ? from : -1;
        } else {
            to = byArea(takers, b);
        }
        if (to == from) continue;
        std::vector<int> group{i};
        for (int k = i + 1; !l.clipped && k < doc.layerCount() && doc.layer(k).depth >= l.depth; ++k) {
            if (doc.layer(k).depth > l.depth) continue; // l'intérieur d'un groupe écrêté
            if (!doc.layer(k).clipped) break;
            group.push_back(k);
        }
        if (std::any_of(group.begin(), group.end(), stays)) continue;
        for (int k : group) plan.emplace_back(doc.layer(k).uid, to >= 0 ? to : -1);
    }
    if (plan.empty()) return false;
    const uint64_t active = doc.activeLayer()->uid;
    std::vector<std::pair<uint64_t, uint64_t>> byUid;
    for (const auto& [uid, to] : plan) byUid.emplace_back(uid, to >= 0 ? doc.layer(to).uid : 0);
    std::vector<Layer> layers = doc.layers();
    const auto find = [&](uint64_t uid) { return std::find_if(layers.begin(), layers.end(), [&](const Layer& l) { return l.uid == uid; }); };
    for (const auto& [uid, to] : byUid) {
        const auto last = find(uid);
        auto first = last;
        while (first != layers.begin() && std::prev(first)->depth > last->depth) --first;
        std::vector<Layer> block(std::make_move_iterator(first), std::make_move_iterator(std::next(last)));
        layers.erase(first, std::next(last));
        const auto board = to ? find(to) : layers.end();
        const int shift = (to ? board->depth + 1 : 0) - block.back().depth;
        for (Layer& l : block) l.depth += shift;
        layers.insert(board, std::make_move_iterator(block.begin()), std::make_move_iterator(block.end()));
    }
    const int at = static_cast<int>(find(active) - layers.begin());
    doc.restore(std::move(layers), at, doc.selection());
    return true;
}

int nestFilled(Document& doc, int at, const Rect& filled)
{
    const Layer& l = doc.layer(at);
    if (l.depth > 0 || l.clipped || l.group) return at;
    int board = doc.layerCount() - 1;
    while (board >= 0 && !(doc.layer(board).artboard && !doc.layer(board).artboard->rect.intersected(filled).empty())) --board;
    if (board < 0 || (doc.layer(board).locks & (LockAutoNest | LockAll))) return at;
    std::vector<Layer> layers = doc.layers();
    Layer moved = std::move(layers[static_cast<size_t>(at)]);
    moved.depth = layers[static_cast<size_t>(board)].depth + 1;
    layers.erase(layers.begin() + at);
    const int to = at < board ? board - 1 : board; // sous la ligne du plan
    layers.insert(layers.begin() + to, std::move(moved));
    doc.restore(std::move(layers), to, doc.selection());
    return to;
}

int settleContent(Document& doc, int at, const Rect& ink, int with)
{
    with = std::max(with, at);
    const int from = artboardOf(doc, at);
    if (from < 0 || from == at || doc.layer(at).clipped) return at;
    Rect b = shownBounds(doc, at);
    if (b.empty()) b = ink;
    if (b.empty()) return at;
    const int cx = static_cast<int>(std::floor((2.0 * b.x + b.w) / 2)), cy = static_cast<int>(std::floor((2.0 * b.y + b.h) / 2));
    if (doc.layer(from).artboard->rect.contains(cx, cy)) return at;
    int above = from;
    bool inside = false;
    for (int i = doc.layerCount() - 1; i > from && above == from; --i)
        if (const Layer& l = doc.layer(i); l.artboard && l.visible && l.artboard->rect.contains(cx, cy)) {
            above = i;
            inside = !(l.locks & (LockTransparency | LockPixels | LockPosition | LockAll));
        }
    const uint64_t uid = doc.layer(at).uid, active = doc.activeLayer()->uid;
    std::vector<Layer> layers = doc.layers();
    const int first = doc.subtreeStart(at);
    std::vector<Layer> block(std::make_move_iterator(layers.begin() + first), std::make_move_iterator(layers.begin() + with + 1));
    layers.erase(layers.begin() + first, layers.begin() + with + 1);
    above -= with + 1 - first;
    int to = inside ? above : above + 1;
    while (!inside && to < static_cast<int>(layers.size()) && (layers[static_cast<size_t>(to)].depth > 0 || layers[static_cast<size_t>(to)].clipped)) {
        // au-dessus de ce qui est écrêté au plan
        int root = to;
        while (root + 1 < static_cast<int>(layers.size()) && layers[static_cast<size_t>(root)].depth > 0) ++root;
        if (!layers[static_cast<size_t>(root)].clipped) break;
        to = root + 1;
    }
    const int shift = (inside ? layers[static_cast<size_t>(above)].depth + 1 : 0) - block.back().depth;
    for (Layer& l : block) l.depth += shift;
    layers.insert(layers.begin() + to, std::make_move_iterator(block.begin()), std::make_move_iterator(block.end()));
    const auto rank = [&](uint64_t id) { return static_cast<int>(std::ranges::find(layers, id, &Layer::uid) - layers.begin()); };
    const int now = rank(uid), front = rank(active);
    doc.restore(std::move(layers), front, doc.selection());
    return now;
}

void settleContents(Document& doc, const std::vector<int>& blocks)
{
    std::vector<uint64_t> uids;
    for (int i : blocks) uids.push_back(doc.layer(i).uid);
    for (const uint64_t uid : uids) settleContent(doc, doc.indexOfUid(uid), {}, doc.indexOfUid(uids.back()));
}

bool isArtboardGuide(const Document& doc, const Guide& g)
{
    for (const Layer& l : doc.layers())
        if (l.artboard && guideIn(g, l.artboard->rect)) return true;
    return false;
}

std::vector<Guide> withoutArtboardGuides(const Document& doc, int b)
{
    std::vector<Guide> kept;
    const bool board = b >= 0 && b < doc.layerCount() && doc.layer(b).artboard;
    for (const Guide& g : doc.guides)
        if (!board || !guideIn(g, doc.layer(b).artboard->rect)) kept.push_back(g);
    return kept;
}

std::string nextArtboardName(const Document& doc, const std::string& base)
{
    // Le plus grand numéro déjà pris, plus un. Un nom peut porter plus de chiffres qu'un entier : le compte se fait sur le texte.
    std::string highest;
    const std::string prefix = base + " ";
    for (const Layer& l : doc.layers()) {
        if (!l.artboard || !l.name.starts_with(prefix)) continue;
        std::string digits = l.name.substr(prefix.size());
        if (digits.empty() || !std::ranges::all_of(digits, [](char c) { return c >= '0' && c <= '9'; })) continue;
        digits.erase(0, std::min(digits.find_first_not_of('0'), digits.size()));
        if (digits.size() != highest.size() ? digits.size() > highest.size() : digits > highest) highest = digits;
    }
    size_t i = highest.size();
    while (i > 0 && highest[i - 1] == '9') highest[--i] = '0';
    if (i > 0) ++highest[i - 1];
    else highest.insert(highest.begin(), '1');
    return prefix + highest;
}

} // namespace img

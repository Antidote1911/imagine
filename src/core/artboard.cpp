#include "artboard.h"

#include "document.h"
#include "geometry.h"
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

int makeArtboard(Document& doc, Rect rect, Artboard board, std::string name, bool takeBackground)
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
    layers.push_back(std::move(g));
    for (Layer& l : layers) l.selected = false;
    const int at = static_cast<int>(layers.size()) - 1;
    doc.restore(std::move(layers), at, doc.selection());
    fitCanvasToArtboards(doc);
    return at;
}

std::pair<int, int> fitCanvasToArtboards(Document& doc)
{
    Rect all = doc.bounds();
    for (const Layer& l : doc.layers())
        if (l.artboard) all = all.united(l.artboard->rect);
    if (all == doc.bounds()) return {0, 0};
    cropDocument(doc, all, false);
    return {-all.x, -all.y};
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
    if (l.adjustment) return {};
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

int artboardFromGroup(Document& doc, int g, Artboard board)
{
    if (g < 0 || g >= doc.layerCount() || !doc.layer(g).group || doc.layer(g).artboard || doc.layer(g).frame) return -1;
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
    Layer& l = doc.layer(g);
    board.rect = rect;
    l.artboard = board;
    l.expanded = true;
    l.blend = BlendMode::PassThrough;
    l.opacity = 255;
    doc.setActive(g);
    fitCanvasToArtboards(doc);
    return doc.active();
}

int artboardFromLayers(Document& doc, std::string name, int w, int h, Artboard board)
{
    const std::vector<int> blocks = doc.selectedBlocks();
    if (blocks.empty()) return -1;
    Rect bounds;
    for (int b : blocks) {
        if (artboardOf(doc, b) >= 0 || doc.layer(b).background) return -1;
        bounds = bounds.united(shownBounds(doc, b));
    }
    if (bounds.empty()) bounds = doc.bounds();
    // Une taille choisie est centrée sur les calques, la demi-pixel arrondie à droite et en bas (PhotoCraft)
    const auto centred = [](int start, int span, int len) { return static_cast<int>(std::floor((2.0 * start + span - len + 1) / 2)); };
    const int bw = w > 0 ? w : bounds.w, bh = h > 0 ? h : bounds.h;
    board.rect = {centred(bounds.x, bounds.w, bw), centred(bounds.y, bounds.h, bh), bw, bh};
    std::vector<Layer> before = doc.layers();
    const int active = doc.active();
    int g = doc.groupSelected(std::move(name));
    if (g < 0) return -1;
    // Un plan de travail est toujours au premier niveau
    if (doc.depth(g) > 0) {
        int top = g;
        while (doc.parentOf(top) >= 0) top = doc.parentOf(top);
        g = doc.moveSubtree(g, top + 1 - (g - doc.subtreeStart(g) + 1), 0);
        if (g < 0) {
            doc.restore(std::move(before), active, doc.selection());
            return -1;
        }
    }
    Layer& l = doc.layer(g);
    l.artboard = board;
    l.expanded = true;
    doc.setActive(g);
    fitCanvasToArtboards(doc);
    return doc.active();
}

std::vector<uint8_t> renderArtboard(const Document& doc, int b, bool overlapping, bool background)
{
    if (b < 0 || b >= doc.layerCount() || !doc.layer(b).artboard) return {};
    const Rect rect = doc.layer(b).artboard->rect;
    Document one = doc;
    // Au premier niveau, seuls restent le plan (et, avec les chevauchements, les plans visibles au-dessus de lui)
    for (int k : one.childrenOf(-1)) {
        Layer& l = one.layer(k);
        const bool keep = k == b || (overlapping && k > b && l.artboard && l.visible);
        if (!keep) l.visible = false;
        if (k == b) l.visible = true;
        if (keep && !background && l.artboard && l.artboard->background == Artboard::Background::White)
            l.artboard->background = Artboard::Background::Transparent;
    }
    std::vector<uint8_t> out(static_cast<std::size_t>(rect.w) * rect.h * 4);
    // Une partie du plan peut sortir du canevas : le document est rendu sur le rectangle du plan, agrandi au besoin
    const Rect inDoc = rect.intersected(one.bounds());
    if (inDoc == rect) {
        one.composite(rect, out.data(), static_cast<std::ptrdiff_t>(rect.w) * 4);
        return out;
    }
    Rect all = one.bounds().united(rect);
    cropDocument(one, all, false);
    one.composite(rect.translated(-all.x, -all.y), out.data(), static_cast<std::ptrdiff_t>(rect.w) * 4);
    return out;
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
    for (int n = 1;; ++n) {
        const std::string name = base + " " + std::to_string(n);
        bool used = false;
        for (const Layer& l : doc.layers()) used = used || (l.artboard && l.name == name);
        if (!used) return name;
    }
}

} // namespace img

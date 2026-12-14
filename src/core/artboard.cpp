#include "artboard.h"

#include "document.h"
#include "geometry.h"
#include "translate.h"

#include <algorithm>
#include <cmath>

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

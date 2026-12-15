#include "frame.h"

#include "artboard.h"
#include "document.h"
#include "geometry.h"
#include "shapes.h"
#include "smartobject.h"
#include "translate.h"

#include <array>

#include <algorithm>
#include <cmath>

namespace img {

int makeFrame(Document& doc, Path outline, std::optional<ShapeStroke> stroke, std::string name, int content)
{
    Layer f;
    f.name = std::move(name);
    f.group = true;
    f.frame = true;
    f.expanded = false; // une seule ligne dans le panneau Calques, comme Photoshop
    f.blend = BlendMode::Normal;
    f.vmask = VectorMask{};
    f.vmask->path = std::move(outline);
    f.vmask->linked = true;
    f.stroke = std::move(stroke);
    if (content >= 0 && content < doc.layerCount() && !doc.layer(content).smart && !doc.layer(content).group) {
        // Le calque encadré devient un objet dynamique (règle de PhotoCraft) ; un calque vide reste tel quel
        const int active = doc.active();
        doc.setActive(content);
        if (convertToSmartObject(doc)) content = doc.active();
        else doc.setActive(active);
    }
    std::vector<Layer> layers = doc.layers();
    int at = 0;
    if (content >= 0 && content < doc.layerCount()) {
        // L'image entre dans le cadre, qui prend sa place dans la pile
        Layer& c = layers[static_cast<size_t>(content)];
        f.depth = c.depth;
        for (int k = doc.subtreeStart(content); k <= content; ++k) ++layers[static_cast<size_t>(k)].depth; // un groupe avec ses enfants
        c.visible = true;
        at = content + 1;
    } else {
        // Au-dessus du calque actif ; un calque pris dans un cadre compte pour son cadre
        int a = doc.active();
        if (const int fr = frameOf(doc, a); fr >= 0) a = fr;
        if (a >= 0 && a < doc.layerCount()) {
            const Layer& l = layers[static_cast<size_t>(a)];
            if (l.group && l.expanded && !l.frame) {
                at = a;
                f.depth = l.depth + 1;
            } else {
                at = a + 1;
                f.depth = l.depth;
            }
        }
    }
    layers.insert(layers.begin() + at, std::move(f));
    for (Layer& l : layers) l.selected = false;
    doc.restore(std::move(layers), at, doc.selection());
    return at;
}

namespace {
// Rectangle de x0, y0, w0 × h0 mis à w × h autour de son centre (w ou h nul : inchangé)
std::array<double, 4> resized(double x0, double y0, double w0, double h0, double w, double h)
{
    const double nw = w > 0 ? w : w0, nh = h > 0 ? h : h0;
    return {x0 + (w0 - nw) / 2, y0 + (h0 - nh) / 2, nw, nh};
}
} // namespace

int frameFromLayers(Document& doc, std::string name, double w, double h)
{
    const std::vector<int> blocks = doc.selectedBlocks();
    if (blocks.empty()) return -1;
    for (int b : blocks)
        if (frameOf(doc, b) >= 0) return -1;
    Rect bounds;
    int content = blocks.back();
    if (blocks.size() == 1) {
        Layer& l = doc.layer(content);
        if (l.background) {
            // L'Arrière-plan seul : calque ordinaire, cadre à la taille du canevas
            l.background = false;
            l.name = translate("core", "Calque 0");
            bounds = doc.bounds();
        } else {
            bounds = shownBounds(doc, content);
            if (bounds.empty() && !l.group) bounds = {0, 0, 1920, 1080}; // un calque vide (PhotoCraft)
        }
    } else {
        for (int b : blocks) bounds = bounds.united(shownBounds(doc, b));
    }
    // L'image du cadre est un objet dynamique qui prend le nom du calque le plus haut (règle de PhotoCraft). Quand
    // tous les calques pris sont masqués, ils sont montrés : un cadre montre ce qu'il encadre.
    if (std::none_of(blocks.begin(), blocks.end(), [&](int b) { return doc.layer(b).visible; }))
        for (int b : blocks) doc.layer(b).visible = true;
    if (convertToSmartObject(doc)) {
        content = doc.active();
        doc.layer(content).visible = true;
    } else if (blocks.size() > 1) {
        // Rien à montrer (calques vides) : un groupe qui prend le nom du plus haut
        content = doc.groupSelected(doc.layer(blocks.back()).name);
        if (content < 0) return -1;
    }
    if (bounds.empty()) bounds = doc.bounds();
    const auto r = resized(bounds.x, bounds.y, bounds.w, bounds.h, w, h);
    return makeFrame(doc, rectShape(r[0], r[1], r[2], r[3]), std::nullopt, std::move(name), content);
}

int convertToFrame(Document& doc, int i, std::string name, double w, double h)
{
    if (i < 0 || i >= doc.layerCount()) return -1;
    Layer& l = doc.layer(i);
    Path outline;
    if (l.shape && l.vmask) {
        outline = l.vmask->path;
    } else if (l.text) {
        const Rect b = contentBounds(l);
        if (b.empty()) return -1;
        outline = rectShape(b.x, b.y, b.w, b.h);
    } else {
        return -1;
    }
    const auto cb = outline.controlBounds();
    if (!cb || (*cb)[2] <= (*cb)[0] || (*cb)[3] <= (*cb)[1]) return -1;
    // La forme mise à la taille demandée autour de son centre
    const double w0 = (*cb)[2] - (*cb)[0], h0 = (*cb)[3] - (*cb)[1];
    const auto r = resized((*cb)[0], (*cb)[1], w0, h0, w, h);
    mapPath(outline, [&](double x, double y) { return std::pair{r[0] + (x - (*cb)[0]) * r[2] / w0, r[1] + (y - (*cb)[1]) * r[3] / h0}; });
    Layer f;
    f.uid = l.uid;
    f.name = std::move(name);
    f.visible = l.visible;
    f.opacity = l.opacity;
    f.locks = l.locks;
    f.depth = l.depth;
    f.color = l.color;
    f.group = true;
    f.frame = true;
    f.expanded = false;
    f.blend = BlendMode::Normal;
    f.vmask = VectorMask{};
    f.vmask->path = std::move(outline);
    f.vmask->linked = true;
    l = std::move(f);
    doc.setActive(i);
    return i;
}

int frameContent(const Document& doc, int frame)
{
    if (frame < 0 || frame >= doc.layerCount() || !doc.layer(frame).frame) return -1;
    const std::vector<int> kids = doc.childrenOf(frame);
    return kids.empty() ? -1 : kids.back();
}

int frameOf(const Document& doc, int i)
{
    for (int k = i; k >= 0 && k < doc.layerCount(); k = doc.parentOf(k))
        if (doc.layer(k).frame) return k;
    return -1;
}

int frameAt(const Document& doc, double x, double y)
{
    const Rect px{static_cast<int>(std::floor(x)), static_cast<int>(std::floor(y)), 1, 1};
    for (int i = doc.layerCount() - 1; i >= 0; --i) {
        const Layer& l = doc.layer(i);
        if (!l.frame || !l.vmask || !doc.shown(i)) continue;
        const std::vector<float> cov = pathCoverage(l.vmask->path, px, false);
        if (!cov.empty() && cov[0] > 0) return i;
    }
    return -1;
}

} // namespace img

#include "frame.h"

#include "document.h"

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
    std::vector<Layer> layers = doc.layers();
    int at = 0;
    if (content >= 0 && content < doc.layerCount()) {
        // L'image entre dans le cadre, qui prend sa place dans la pile
        Layer& c = layers[static_cast<size_t>(content)];
        f.depth = c.depth;
        ++c.depth;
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

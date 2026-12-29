#include "frame.h"

#include "artboard.h"
#include "blend.h"
#include "document.h"
#include "effects.h"
#include "geometry.h"
#include "perspective.h"
#include "shapes.h"
#include "smartobject.h"
#include "transform.h"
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
        const bool pixels = doc.layer(content).hasPixels();
        if (convertToSmartObject(doc)) {
            content = doc.active();
            if (pixels) doc.layer(content).locks = 0; // un calque de pixels perd ses verrous, un objet dynamique les garde (PhotoCraft #33938)
        } else doc.setActive(active);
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
        // Sans calque actif, en haut de la pile (PhotoCraft)
        int a = doc.activeOrNone();
        if (a < 0) at = doc.layerCount();
        if (const int fr = a < 0 ? -1 : frameOf(doc, a); fr >= 0) a = fr;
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
    // Une image seule garde son mode de fusion, que le cadre applique sur ce qui est dessous (PhotoCraft #30564)
    const Layer& only = doc.layer(blocks.front());
    // Des effets se fondent à part, et un mode spécial fond aussi le Fond : le cadre ne porte ni l'un ni l'autre, il reste Normal
    const bool effects = only.style && only.style->enabled && std::ranges::any_of(only.style->items, &Effect::enabled);
    const bool carried = !effects && (!fillIsSpecial(only.blend) || (only.fillOpacity == 255 && only.advanced.transparencyShapes));
    const BlendMode blend = blocks.size() == 1 && !only.group && only.blend != BlendMode::PassThrough && carried ? only.blend : BlendMode::Normal;
    if (convertToSmartObject(doc, "Calque 0", false, blocks.size() == 1 && !only.group)) {
        content = doc.active();
        doc.layer(content).visible = true;
        doc.layer(content).blend = blend;
    } else if (blocks.size() > 1) {
        // Rien à montrer (calques vides) : un groupe qui prend le nom du plus haut
        content = doc.groupSelected(doc.layer(blocks.back()).name);
        if (content < 0) return -1;
    }
    if (bounds.empty()) bounds = doc.bounds();
    auto r = resized(bounds.x, bounds.y, bounds.w, bounds.h, w, h);
    // Une taille entière reste sur les pixels, le demi-pixel de centrage arrondi (PhotoCraft)
    if (r[2] == std::floor(r[2])) r[0] = bounds.x + std::round((bounds.w - r[2]) / 2);
    if (r[3] == std::floor(r[3])) r[1] = bounds.y + std::round((bounds.h - r[3]) / 2);
    const int frame = makeFrame(doc, rectShape(r[0], r[1], r[2], r[3]), std::nullopt, std::move(name), content);
    if (frame >= 0) doc.layer(frame).blend = blend;
    return frame;
}

namespace {
// Le contour d'un calque de forme, celui des lettres d'un texte ; vide pour les autres
Path convertOutline(const Layer& l, const Path& letters)
{
    if (l.shape && l.vmask) return l.vmask->path;
    return l.text ? letters : Path{};
}
} // namespace

std::optional<std::array<double, 2>> convertSize(const Layer& layer, const Path& letters)
{
    const auto cb = convertOutline(layer, letters).controlBounds();
    if (!cb || (*cb)[2] <= (*cb)[0] || (*cb)[3] <= (*cb)[1]) return std::nullopt;
    return std::array{(*cb)[2] - (*cb)[0], (*cb)[3] - (*cb)[1]};
}

int convertToFrame(Document& doc, int i, std::string name, double w, double h, const Path& letters)
{
    if (i < 0 || i >= doc.layerCount() || !convertSize(doc.layer(i), letters)) return -1;
    Layer& l = doc.layer(i);
    Path outline = convertOutline(l, letters);
    const auto cb = outline.controlBounds();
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

// Portée de cinq pixels dans la vue. Une précision d'un dixième de cette portée suffit
// pour le survol, sans recherche itérative du paramètre de chaque courbe.
static bool onFrameBorder(const Path& path, double x, double y, double reach)
{
    for (const Subpath& sub : path.subpaths) {
        const auto points = flatten(sub, reach / 10);
        if (points.size() < 2) continue;
        PathPoint a = points.back();
        for (const PathPoint b : points) {
            const double dx = b.x - a.x, dy = b.y - a.y, length2 = dx * dx + dy * dy;
            const double t = length2 > 0 ? std::clamp(((x - a.x) * dx + (y - a.y) * dy) / length2, 0.0, 1.0) : 0;
            const double u = x - a.x - t * dx, v = y - a.y - t * dy;
            if (u * u + v * v <= reach * reach) return true;
            a = b;
        }
    }
    return false;
}

int frameAt(const Document& doc, double x, double y, double reach, bool* border)
{
    if (border) *border = false;
    if (!std::isfinite(x) || !std::isfinite(y) || std::abs(x) > 600000 || std::abs(y) > 600000) return -1;
    const Rect px{static_cast<int>(std::floor(x)), static_cast<int>(std::floor(y)), 1, 1};
    for (int i = doc.layerCount() - 1; i >= 0; --i) {
        const Layer& l = doc.layer(i);
        if (!l.frame || !l.vmask || !doc.shown(i)) continue;
        const Path& path = l.vmask->path;
        const auto bounds = path.controlBounds();
        const double margin = std::max(reach, 1.0);
        if (!bounds || x < (*bounds)[0] - margin || x > (*bounds)[2] + margin ||
            y < (*bounds)[1] - margin || y > (*bounds)[3] + margin) continue;
        if (reach > 0 && onFrameBorder(path, x, y, reach)) {
            if (border) *border = true;
            return i;
        }
        const std::vector<float> cov = pathCoverage(path, px);
        if (!cov.empty() && cov[0] > 0) return i;
    }
    return -1;
}

int shapeAboveFrame(const Document& doc, int frame, double x, double y)
{
    if (frame < 0 || frameContent(doc, frame) >= 0) return -1;
    const Rect px{static_cast<int>(std::floor(x)), static_cast<int>(std::floor(y)), 1, 1};
    for (int i = doc.layerCount() - 1; i > frame; --i) {
        const Layer& l = doc.layer(i);
        if (!l.shape || !l.vmask || !l.fill || !doc.shown(i) || l.positionLocked()) continue;
        const std::vector<float> cov = pathCoverage(l.vmask->path, px, false);
        if (!cov.empty() && cov[0] > 0) return i;
    }
    return -1;
}

bool frameTakesLayer(const Document& doc, int i, Rect box)
{
    const Rect b = shownBounds(doc, i);
    return !b.empty() && !box.intersected(b).empty() && box.w * int64_t{3} >= b.w && box.h * int64_t{3} >= b.h;
}

int frameContentUnder(const Document& doc, Rect box)
{
    for (int i = doc.layerCount() - 1; i >= 0; --i) {
        const Layer& l = doc.layer(i);
        if (l.background || l.group || l.adjustment || l.filterLayer || l.text || l.shape || l.fill || !(l.smart || l.hasPixels())) continue;
        // Seuls « Tout verrouiller » et un groupe à la position verrouillée le laissent dehors (PhotoCraft #33938)
        if (!doc.shown(i) || (l.allLocks() & LockAll) || (l.groupLocks & LockPosition) || frameOf(doc, i) >= 0 || !frameTakesLayer(doc, i, box)) continue;
        if (!l.smart) {
            Rect seen = contentBounds(l);
            if (l.mask && l.mask->enabled && l.mask->count() == 1 && l.mask->density >= 1.f) { // ce que le masque cache tout entier ne se prend pas
                const uint8_t hidden = l.mask->inverted ? 255 : 0;
                bool any = false;
                for (int y = seen.y; y < seen.bottom() && !any; ++y)
                    for (int x = seen.x; x < seen.right() && !any; ++x) any = l.mask->value(x, y) != hidden;
                if (!any) continue;
            }
            if (doc.hasSelection()) seen = seen.intersected(doc.selection().bounds());
            if (seen.intersected(box).empty()) continue;
        }
        return i;
    }
    return -1;
}

bool frameLocked(const Document& doc, int frame)
{
    for (int k = frame; k >= 0; k = doc.parentOf(k))
        if (doc.layer(k).locks & (LockPosition | LockAll)) return true;
    return false;
}

bool setFrameRect(Document& doc, int frame, std::array<double, 4> r)
{
    Layer& f = doc.layer(frame);
    const auto cb = f.vmask ? f.vmask->path.controlBounds() : std::nullopt;
    if (!cb) return false;
    const auto [x0, y0, x1, y1] = *cb;
    if (x1 <= x0 || y1 <= y0 || r[2] <= r[0] || r[3] <= r[1] || *cb == r) return false;
    const double sx = (r[2] - r[0]) / (x1 - x0), sy = (r[3] - r[1]) / (y1 - y0);
    mapPath(f.vmask->path, [&](double x, double y) { return std::pair{r[0] + (x - x0) * sx, r[1] + (y - y0) * sy}; });
    return true;
}

bool fitFrame(Document& doc, int frame, FrameFit how, Resample method)
{
    const int at = frameContent(doc, frame);
    const auto cb = at >= 0 && doc.layer(frame).vmask ? doc.layer(frame).vmask->path.controlBounds() : std::nullopt;
    if (!cb) return false;
    const auto [x0, y0, x1, y1] = *cb;
    const double fw = x1 - x0, fh = y1 - y0;
    if (fw <= 0 || fh <= 0) return false;
    Layer& child = doc.layer(at);
    // Un objet dynamique compte par la zone de travail de son contenu, marges transparentes comprises
    const std::optional<Homography> pose = smartPose(child);
    double bx0 = 0, by0 = 0, bx1 = 0, by1 = 0; // étendue de l'image dans le document
    if (pose && child.smart->contents) {
        const double cw = child.smart->contents->width(), ch = child.smart->contents->height();
        bx0 = by0 = 1e300;
        bx1 = by1 = -1e300;
        for (const auto [u, v] : {std::pair{0.0, 0.0}, {cw, 0.0}, {cw, ch}, {0.0, ch}}) {
            const auto [x, y] = pose->apply(u, v);
            bx0 = std::min(bx0, x), by0 = std::min(by0, y), bx1 = std::max(bx1, x), by1 = std::max(by1, y);
        }
    } else {
        const Rect b = child.group ? shownBounds(doc, at) : shownThroughMask(child, contentBounds(child));
        bx0 = b.x, by0 = b.y, bx1 = b.right(), by1 = b.bottom();
    }
    if (bx1 <= bx0 || by1 <= by0) return false;
    if (how == FrameFit::FrameToContent) return setFrameRect(doc, frame, {bx0, by0, bx1, by1});
    const double cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
    if (how == FrameFit::Fill && pose && child.smart->contents) {
        // Le contenu à l'endroit, à l'échelle qui couvre le cadre
        const double cw = child.smart->contents->width(), ch = child.smart->contents->height(), k = std::max(fw / cw, fh / ch);
        const Affine to{k, 0, 0, k, cx - cw * k / 2, cy - ch * k / 2};
        const auto back = pose->inverted();
        return back && transformSmartObject(child, homographyOf(to) * *back);
    }
    const double k = how == FrameFit::Fill ? std::max(fw / (bx1 - bx0), fh / (by1 - by0)) : 1.0;
    Affine m{k, 0, 0, k, cx - (bx0 + bx1) / 2 * k, cy - (by0 + by1) / 2 * k};
    if (how == FrameFit::Center) m.tx = std::round(m.tx), m.ty = std::round(m.ty); // au pixel, sans rééchantillonner
    if (m.isIdentity()) return false;
    for (int i = doc.subtreeStart(at); i <= at; ++i) {
        Layer& l = doc.layer(i);
        if (l.group) continue;
        if (l.smart) {
            transformSmartObject(l, homographyOf(m));
        } else if (l.shape) {
            transformVectorMask(l, m);
            continue;
        } else if (how == FrameFit::Center) {
            l.x += static_cast<int>(m.tx), l.y += static_cast<int>(m.ty);
        } else {
            const Layer moved = transformedLayer(l, m, freeTransformMethod(l.pixels, method));
            l.pixels = moved.pixels;
            l.x = moved.x;
            l.y = moved.y;
        }
        if (l.mask) l.mask->eachLinked([&](LayerMask& one) { transformMask(one, m, freeTransformMaskMethod(doc, method)); });
        if (l.vmask && l.vmask->linked) transformVectorMask(l, m);
    }
    return true;
}

Affine frameImagePlacement(const Document& doc, int frame, int width, int height, bool linked, bool resize)
{
    const auto& mask = doc.layer(frame).vmask;
    const auto box = mask ? mask->path.controlBounds() : std::nullopt;
    if (!box || width <= 0 || height <= 0) return {};
    const auto [x0, y0, x1, y1] = *box;
    const double w = x1 - x0, h = y1 - y0;
    if (w <= 0 || h <= 0) return {};
    const bool cover = resize && (linked || width > w || height > h);
    const double k = cover ? std::max(w / width, h / height) : 1.0;
    return {k, 0, 0, k, x0 + std::round((w - width * k) / 2), y0 + std::round((h - height * k) / 2)};
}

int putInFrame(Document& doc, int frame, Layer content)
{
    std::vector<Layer> layers = doc.layers();
    const int from = doc.subtreeStart(frame);
    content.depth = layers[static_cast<size_t>(frame)].depth + 1;
    layers.erase(layers.begin() + from, layers.begin() + frame);
    layers.insert(layers.begin() + from, std::move(content));
    for (Layer& l : layers) l.selected = false;
    doc.restore(std::move(layers), from + 1, doc.selection());
    return from;
}

} // namespace img

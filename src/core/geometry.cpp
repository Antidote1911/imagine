#include "geometry.h"

#include "smartobject.h"

#include "fill.h"
#include "layermask.h"
#include "parallel.h"

#include <cmath>
#include <cstring>

namespace img {

namespace {

// Image contiguë de c composantes par pixel.
struct Buffer {
    int w = 0, h = 0, c = 4;
    std::vector<uint8_t> px;
    Buffer() = default;
    Buffer(int width, int height, int channels) : w(width), h(height), c(channels), px(static_cast<size_t>(width) * height * channels) {}
    uint8_t* at(int x, int y) { return px.data() + (static_cast<size_t>(y) * w + x) * c; }
    const uint8_t* at(int x, int y) const { return px.data() + (static_cast<size_t>(y) * w + x) * c; }
};

Buffer readLayer(const Plane& l, Rect docRect)
{
    Buffer b(docRect.w, docRect.h, 4);
    l.pixels.readRect(docRect.translated(-l.x, -l.y), b.px.data(), static_cast<std::ptrdiff_t>(docRect.w) * 4);
    return b;
}

// Remplace le contenu du calque par l'image, posée en (x, y) dans le document.
void writeLayer(Plane& l, const Buffer& b, int x, int y)
{
    l.pixels.clear();
    l.x = x;
    l.y = y;
    l.pixels.writeRect({0, 0, b.w, b.h}, b.px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
    l.pixels.pruneEmpty();
}

Buffer readMask(const Mask& m)
{
    Buffer b(m.width(), m.height(), 1);
    for (int y = 0; y < b.h; ++y) m.readRow(y, 0, b.w, b.at(0, y));
    return b;
}

Buffer turned(const Buffer& s, Turn turn)
{
    const bool quarter = turn == Turn::Rotate90Cw || turn == Turn::Rotate90Ccw;
    Buffer d(quarter ? s.h : s.w, quarter ? s.w : s.h, s.c);
    const size_t c = static_cast<size_t>(s.c);
    parallelFor(static_cast<size_t>(d.h), [&](size_t row) {
        const int v = static_cast<int>(row);
        for (int u = 0; u < d.w; ++u) {
            int x = u, y = v;
            switch (turn) {
            case Turn::Rotate180: x = s.w - 1 - u, y = s.h - 1 - v; break;
            case Turn::Rotate90Cw: x = v, y = s.h - 1 - u; break;
            case Turn::Rotate90Ccw: x = s.w - 1 - v, y = u; break;
            case Turn::FlipHorizontal: x = s.w - 1 - u; break;
            case Turn::FlipVertical: y = s.h - 1 - v; break;
            }
            std::memcpy(d.at(u, v), s.at(x, y), c);
        }
    });
    return d;
}

// Où arrive le rectangle r quand la transformation envoie le rectangle b sur le rectangle o.
Rect turnedAbout(Rect r, Rect b, Rect o, Turn turn)
{
    switch (turn) {
    case Turn::Rotate180: return {o.x + b.right() - r.right(), o.y + b.bottom() - r.bottom(), r.w, r.h};
    case Turn::Rotate90Cw: return {o.x + b.bottom() - r.bottom(), o.y + r.x - b.x, r.h, r.w};
    case Turn::Rotate90Ccw: return {o.x + r.y - b.y, o.y + b.right() - r.right(), r.h, r.w};
    case Turn::FlipHorizontal: return {o.x + b.right() - r.right(), o.y + r.y - b.y, r.w, r.h};
    case Turn::FlipVertical: return {o.x + r.x - b.x, o.y + b.bottom() - r.bottom(), r.w, r.h};
    }
    return r;
}

// Applique f au masque du calque, passé par son calque d'écart.
template <class F> void throughMask(Layer& l, F f)
{
    if (!l.mask) return;
    Layer d = maskAsLayer(*l.mask);
    f(d);
    setMaskFromLayer(*l.mask, d);
}

// ---------------------------------------------------------------- rééchantillonnage

float kernel(Resample method, float x)
{
    x = std::fabs(x);
    switch (method) {
    case Resample::Nearest: return x <= 0.5f ? 1.0f : 0.0f;
    case Resample::Bilinear: return x < 1 ? 1 - x : 0.0f;
    case Resample::Bicubic: // Catmull-Rom
        if (x < 1) return (1.5f * x - 2.5f) * x * x + 1;
        if (x < 2) return ((-0.5f * x + 2.5f) * x - 4) * x + 2;
        return 0;
    }
    return 0;
}

// Pour chaque pixel d'arrivée : le premier pixel source et les poids des suivants.
struct Taps {
    std::vector<int> first, count;
    std::vector<float> weights; // maxCount poids par pixel d'arrivée
    int maxCount = 0;
};

// srcOrigin et dstOrigin : position des deux images dans leur document ; scale : taille d'arrivée / de départ.
Taps makeTaps(Resample method, int srcN, int srcOrigin, int dstN, int dstOrigin, double scale)
{
    Taps t;
    // En réduction, le noyau s'élargit pour moyenner tous les pixels couverts (sauf « au plus proche »)
    const double stretch = method == Resample::Nearest ? 1.0 : std::max(1.0, 1.0 / scale);
    const double support = (method == Resample::Bicubic ? 2.0 : method == Resample::Bilinear ? 1.0 : 0.5) * stretch;
    t.maxCount = static_cast<int>(std::ceil(support * 2)) + 2;
    t.first.resize(static_cast<size_t>(dstN));
    t.count.resize(static_cast<size_t>(dstN));
    t.weights.assign(static_cast<size_t>(dstN) * t.maxCount, 0.0f);
    for (int i = 0; i < dstN; ++i) {
        const double center = (dstOrigin + i + 0.5) / scale - srcOrigin; // dans l'image de départ
        float* w = t.weights.data() + static_cast<size_t>(i) * t.maxCount;
        if (method == Resample::Nearest) {
            t.first[static_cast<size_t>(i)] = std::clamp(static_cast<int>(std::floor(center)), 0, srcN - 1);
            t.count[static_cast<size_t>(i)] = 1;
            w[0] = 1;
            continue;
        }
        const int lo = static_cast<int>(std::floor(center - support)), hi = static_cast<int>(std::ceil(center + support));
        // Au bord, le pixel du bord est répété : ses poids s'ajoutent
        const int first = std::clamp(lo, 0, srcN - 1), last = std::clamp(hi, 0, srcN - 1);
        float sum = 0;
        for (int j = lo; j <= hi; ++j) {
            const float k = kernel(method, static_cast<float>((j + 0.5 - center) / stretch));
            w[std::clamp(j, first, last) - first] += k;
            sum += k;
        }
        if (sum != 0)
            for (int j = 0; j <= last - first; ++j) w[j] /= sum;
        t.first[static_cast<size_t>(i)] = first;
        t.count[static_cast<size_t>(i)] = last - first + 1;
    }
    return t;
}

Buffer resampled(const Buffer& s, Resample method, int srcX, int srcY, Rect dst, double sx, double sy)
{
    const int c = s.c;
    const Taps tx = makeTaps(method, s.w, srcX, dst.w, dst.x, sx), ty = makeTaps(method, s.h, srcY, dst.h, dst.y, sy);
    const auto toByte = [](float v) { return static_cast<uint8_t>(std::clamp(v + 0.5f, 0.0f, 255.0f)); };

    Buffer mid(dst.w, s.h, c); // largeur d'arrivée, hauteur de départ
    parallelFor(static_cast<size_t>(s.h), [&](size_t row) {
        const int y = static_cast<int>(row);
        for (int x = 0; x < dst.w; ++x) {
            const float* w = tx.weights.data() + static_cast<size_t>(x) * tx.maxCount;
            const uint8_t* p = s.at(tx.first[static_cast<size_t>(x)], y);
            float acc[4] = {0, 0, 0, 0};
            for (int j = 0; j < tx.count[static_cast<size_t>(x)]; ++j, p += c)
                for (int k = 0; k < c; ++k) acc[k] += w[j] * static_cast<float>(p[k]);
            uint8_t* o = mid.at(x, y);
            for (int k = 0; k < c; ++k) o[k] = toByte(acc[k]);
        }
    });

    Buffer out(dst.w, dst.h, c);
    parallelFor(static_cast<size_t>(dst.h), [&](size_t row) {
        const int y = static_cast<int>(row);
        const float* w = ty.weights.data() + static_cast<size_t>(y) * ty.maxCount;
        const int first = ty.first[static_cast<size_t>(y)], count = ty.count[static_cast<size_t>(y)];
        for (int x = 0; x < dst.w; ++x) {
            float acc[4] = {0, 0, 0, 0};
            for (int j = 0; j < count; ++j) {
                const uint8_t* p = mid.at(x, first + j);
                for (int k = 0; k < c; ++k) acc[k] += w[j] * static_cast<float>(p[k]);
            }
            uint8_t* o = out.at(x, y);
            for (int k = 0; k < c; ++k) o[k] = toByte(acc[k]);
            // Alpha prémultiplié : une couleur ne dépasse jamais l'alpha (le bicubique peut déborder)
            if (c == 4)
                for (int k = 0; k < 3; ++k) o[k] = std::min(o[k], o[3]);
        }
    });
    return out;
}

} // namespace

Rect contentBounds(const Layer& layer)
{
    int x0 = 0, y0 = 0, x1 = -1, y1 = -1;
    bool any = false;
    for (const auto& [key, t] : layer.pixels.tiles()) {
        const int ox = tileKeyX(key) * kTile, oy = tileKeyY(key) * kTile;
        for (int y = 0; y < kTile; ++y) {
            const uint8_t* row = t->at(0, y);
            int a = 0, b = kTile - 1;
            while (a < kTile && row[a * 4 + 3] == 0) ++a;
            if (a == kTile) continue;
            while (row[b * 4 + 3] == 0) --b;
            if (!any) {
                x0 = ox + a, x1 = ox + b, y0 = y1 = oy + y;
                any = true;
                continue;
            }
            x0 = std::min(x0, ox + a);
            x1 = std::max(x1, ox + b);
            y0 = std::min(y0, oy + y);
            y1 = std::max(y1, oy + y);
        }
    }
    if (!any) return {};
    return {x0 + layer.x, y0 + layer.y, x1 - x0 + 1, y1 - y0 + 1};
}

void cropDocument(Document& doc, Rect r, bool deletePixels)
{
    if (r.empty()) return;
    std::vector<Layer> layers = doc.layers();
    for (Layer& l : layers) {
        for (Plane* p : {static_cast<Plane*>(&l), l.mask ? static_cast<Plane*>(&*l.mask) : nullptr}) {
            if (!p) continue;
            if (deletePixels) p->pixels.clip(r.translated(-p->x, -p->y)); // un masque reprend sa valeur hors masque
            p->x -= r.x;
            p->y -= r.y;
        }
    }
    Mask selection;
    if (doc.hasSelection()) {
        Buffer m(r.w, r.h, 1);
        for (int y = 0; y < r.h; ++y) doc.selection().readRow(r.y + y, r.x, r.w, m.at(0, y));
        selection = Mask::fromBytes(r.w, r.h, m.px.data(), r.w);
    }
    doc.setSize(r.w, r.h);
    doc.restore(std::move(layers), doc.active(), std::move(selection));
    mapDocumentPoints(doc, [&](double x, double y) { return std::pair{x - r.x, y - r.y}; });
}

std::pair<int, int> fitSize(int width, int height, int boxW, int boxH, bool enlarge)
{
    if (width <= 0 || height <= 0) return {width, height};
    const double k = std::min(double(boxW) / width, double(boxH) / height);
    if (k > 1.0 && !enlarge) return {width, height};
    return {std::max(1, int(std::lround(width * k))), std::max(1, int(std::lround(height * k)))};
}

void resizeDocument(Document& doc, int width, int height, Resample method)
{
    if (width <= 0 || height <= 0 || (width == doc.width() && height == doc.height())) return;
    const double sx = static_cast<double>(width) / doc.width(), sy = static_cast<double>(height) / doc.height();
    std::vector<Layer> layers = doc.layers();
    const auto resize = [&](Layer& l) {
        // Un objet dynamique est refait depuis son contenu à la nouvelle échelle
        if (transformSmartObject(l, homographyOf(Affine{sx, 0, 0, sy, 0, 0}))) return;
        const Rect b = contentBounds(l);
        if (b.empty()) {
            l.x = l.y = 0;
            return;
        }
        // Zone d'arrivée : tous les pixels que le contenu touche à la nouvelle échelle
        const int x0 = static_cast<int>(std::floor(b.x * sx)), y0 = static_cast<int>(std::floor(b.y * sy));
        const int x1 = static_cast<int>(std::ceil(b.right() * sx)), y1 = static_cast<int>(std::ceil(b.bottom() * sy));
        const Rect dst{x0, y0, std::max(x1 - x0, 1), std::max(y1 - y0, 1)};
        writeLayer(l, resampled(readLayer(l, b), method, b.x, b.y, dst, sx, sy), dst.x, dst.y);
    };
    for (Layer& l : layers) {
        resize(l);
        throughMask(l, resize);
    }
    Mask selection;
    if (doc.hasSelection()) {
        const Buffer m = resampled(readMask(doc.selection()), method == Resample::Nearest ? Resample::Nearest : Resample::Bilinear, 0, 0,
                                   {0, 0, width, height}, sx, sy);
        selection = Mask::fromBytes(width, height, m.px.data(), width);
    }
    doc.setSize(width, height);
    doc.restore(std::move(layers), doc.active(), std::move(selection));
    mapDocumentPoints(doc, [&](double x, double y) { return std::pair{x * sx, y * sy}; });
}

void turnDocument(Document& doc, Turn turn)
{
    const int w = doc.width(), h = doc.height();
    const bool quarter = turn == Turn::Rotate90Cw || turn == Turn::Rotate90Ccw;
    const int nw = quarter ? h : w, nh = quarter ? w : h;
    std::vector<Layer> layers = doc.layers();
    const auto apply = [&](Layer& l) {
        if (l.smart) { // un objet dynamique tourne par son placement
            Affine m;
            switch (turn) {
            case Turn::Rotate180: m = {-1, 0, 0, -1, double(w), double(h)}; break;
            case Turn::Rotate90Cw: m = {0, 1, -1, 0, double(h), 0}; break;
            case Turn::Rotate90Ccw: m = {0, -1, 1, 0, 0, double(w)}; break;
            case Turn::FlipHorizontal: m = {-1, 0, 0, 1, double(w), 0}; break;
            case Turn::FlipVertical: m = {1, 0, 0, -1, 0, double(h)}; break;
            }
            transformSmartObject(l, homographyOf(m));
            return;
        }
        const Rect b = contentBounds(l);
        if (b.empty()) return;
        const Rect to = turnedAbout(b, {0, 0, w, h}, {0, 0, nw, nh}, turn);
        writeLayer(l, turned(readLayer(l, b), turn), to.x, to.y);
    };
    for (Layer& l : layers) {
        apply(l);
        throughMask(l, apply);
    }
    Mask selection;
    if (doc.hasSelection()) {
        const Buffer m = turned(readMask(doc.selection()), turn);
        selection = Mask::fromBytes(nw, nh, m.px.data(), nw);
    }
    doc.setSize(nw, nh);
    doc.restore(std::move(layers), doc.active(), std::move(selection));
    mapDocumentPoints(doc, [&](double x, double y) {
        switch (turn) {
        case Turn::Rotate180: return std::pair{w - x, h - y};
        case Turn::Rotate90Cw: return std::pair{h - y, x};
        case Turn::Rotate90Ccw: return std::pair{y, w - x};
        case Turn::FlipHorizontal: return std::pair{w - x, y};
        case Turn::FlipVertical: return std::pair{x, h - y};
        }
        return std::pair{x, y};
    });
}

Rect layerFrame(const Layer& layer)
{
    if (layer.group) return {};
    Rect b = contentBounds(layer);
    if (b.empty() && layer.vmask && layer.vmask->linked)
        if (const auto cb = layer.vmask->path.controlBounds()) {
            const int x0 = static_cast<int>(std::floor((*cb)[0])), y0 = static_cast<int>(std::floor((*cb)[1]));
            b = {x0, y0, std::max(1, static_cast<int>(std::ceil((*cb)[2])) - x0), std::max(1, static_cast<int>(std::ceil((*cb)[3])) - y0)};
        }
    if (b.empty() && layer.adjustment && layer.mask) b = contentBounds(maskAsLayer(*layer.mask));
    return b;
}

void turnLayer(Layer& layer, Turn turn, const Rect* about)
{
    const bool quarterTurn = turn == Turn::Rotate90Cw || turn == Turn::Rotate90Ccw;
    if (layer.adjustment && layer.mask) {
        // Calque de réglage : son masque tourne autour du centre de son contenu (PhotoCraft prend le cadre du
        // masque d'un calque sans pixels), ou du cadre commun
        throughMask(layer, [&](Layer& d) {
            const Rect mb = contentBounds(d);
            if (mb.empty()) return;
            const Buffer out = turned(readLayer(d, mb), turn);
            if (about) {
                const int ow = quarterTurn ? about->h : about->w, oh = quarterTurn ? about->w : about->h;
                const Rect o{about->x + floorDiv(about->w - ow, 2), about->y + floorDiv(about->h - oh, 2), ow, oh};
                const Rect to = turnedAbout(mb, *about, o, turn);
                writeLayer(d, out, to.x, to.y);
                return;
            }
            writeLayer(d, out, mb.x + floorDiv(mb.w - out.w, 2), mb.y + floorDiv(mb.h - out.h, 2));
        });
        return;
    }
    Rect b = about ? *about : contentBounds(layer);
    if (b.empty() && !about && layer.vmask && layer.vmask->linked) {
        // Calque de forme : le cadre de son tracé
        if (const auto cb = layer.vmask->path.controlBounds()) {
            const int x0 = static_cast<int>(std::floor((*cb)[0])), y0 = static_cast<int>(std::floor((*cb)[1]));
            b = {x0, y0, std::max(1, static_cast<int>(std::ceil((*cb)[2])) - x0), std::max(1, static_cast<int>(std::ceil((*cb)[3])) - y0)};
        }
    }
    if (b.empty()) return;
    const bool quarter = turn == Turn::Rotate90Cw || turn == Turn::Rotate90Ccw;
    {
        const int ow = quarter ? b.h : b.w, oh = quarter ? b.w : b.h;
        const double ox = b.x + floorDiv(b.w - ow, 2), oy = b.y + floorDiv(b.h - oh, 2);
        const auto f = [&](double x, double y) {
            const double u = x - b.x, v = y - b.y;
            switch (turn) {
            case Turn::Rotate180: return std::pair{ox + b.w - u, oy + b.h - v};
            case Turn::Rotate90Cw: return std::pair{ox + b.h - v, oy + u};
            case Turn::Rotate90Ccw: return std::pair{ox + v, oy + b.w - u};
            case Turn::FlipHorizontal: return std::pair{ox + b.w - u, oy + v};
            case Turn::FlipVertical: return std::pair{ox + u, oy + b.h - v};
            }
            return std::pair{x, y};
        };
        if (layer.vmask && layer.vmask->linked) mapPath(layer.vmask->path, f);
        if (layer.text) {
            // Le texte reste modifiable : sa matrice tourne avec le calque
            const auto [x0, y0] = f(0, 0);
            const auto [x1, y1] = f(1, 0);
            const auto [x2, y2] = f(0, 1);
            TextContent t = *layer.text;
            t.transform({x1 - x0, y1 - y0, x2 - x0, y2 - y0, x0, y0});
            layer.text = std::make_shared<const TextContent>(std::move(t));
        }
    }
    if (!layer.hasPixels()) return;
    if (layer.smart) {
        // Objet dynamique : la même application, ajoutée à son placement
        const int ow = quarter ? b.h : b.w, oh = quarter ? b.w : b.h;
        const double ox = b.x + floorDiv(b.w - ow, 2), oy = b.y + floorDiv(b.h - oh, 2);
        const auto g = [&](double x, double y) {
            const double u = x - b.x, v = y - b.y;
            switch (turn) {
            case Turn::Rotate180: return std::pair{ox + b.w - u, oy + b.h - v};
            case Turn::Rotate90Cw: return std::pair{ox + b.h - v, oy + u};
            case Turn::Rotate90Ccw: return std::pair{ox + v, oy + b.w - u};
            case Turn::FlipHorizontal: return std::pair{ox + b.w - u, oy + v};
            case Turn::FlipVertical: return std::pair{ox + u, oy + b.h - v};
            }
            return std::pair{x, y};
        };
        const auto [x0, y0] = g(0, 0);
        const auto [x1, y1] = g(1, 0);
        const auto [x2, y2] = g(0, 1);
        transformSmartObject(layer, homographyOf(Affine{x1 - x0, y1 - y0, x2 - x0, y2 - y0, x0, y0}));
        const Rect o{static_cast<int>(ox), static_cast<int>(oy), ow, oh};
        if (layer.mask && layer.mask->linked)
            throughMask(layer, [&](Layer& d) {
                const Rect mb = contentBounds(d);
                if (mb.empty()) return;
                const Rect to = turnedAbout(mb, b, o, turn);
                writeLayer(d, turned(readLayer(d, mb), turn), to.x, to.y);
            });
        return;
    }
    const Buffer out = turned(readLayer(layer, b), turn);
    // Même centre : un quart de tour échange largeur et hauteur autour de lui
    const Rect o{b.x + floorDiv(b.w - out.w, 2), b.y + floorDiv(b.h - out.h, 2), out.w, out.h};
    writeLayer(layer, out, o.x, o.y);
    // Le masque lié tourne de la même façon, autour du même centre
    if (layer.mask && layer.mask->linked)
        throughMask(layer, [&](Layer& d) {
            const Rect mb = contentBounds(d);
            if (mb.empty()) return;
            const Rect to = turnedAbout(mb, b, o, turn);
            writeLayer(d, turned(readLayer(d, mb), turn), to.x, to.y);
        });
}

Rect trimBounds(const Document& doc, TrimBasis basis, TrimSides sides)
{
    const int w = doc.width(), h = doc.height();
    if (w <= 0 || h <= 0) return {};
    uint8_t ref[4] = {0, 0, 0, 0};
    if (basis == TrimBasis::TopLeftColor) doc.composite({0, 0, 1, 1}, ref, 4);
    else if (basis == TrimBasis::BottomRightColor) doc.composite({w - 1, h - 1, 1, 1}, ref, 4);

    // Lignes et colonnes entièrement de la couleur de référence, calculées par bandes de l'image fusionnée
    std::vector<uint8_t> rowSame(static_cast<size_t>(h), 1), colSame(static_cast<size_t>(w), 1);
    std::vector<uint8_t> band(static_cast<size_t>(w) * kTile * 4);
    for (int y0 = 0; y0 < h; y0 += kTile) {
        const int rows = std::min(kTile, h - y0);
        doc.composite({0, y0, w, rows}, band.data(), static_cast<std::ptrdiff_t>(w) * 4);
        for (int y = 0; y < rows; ++y) {
            const uint8_t* p = band.data() + static_cast<size_t>(y) * w * 4;
            for (int x = 0; x < w; ++x, p += 4) {
                const bool same = basis == TrimBasis::Transparent ? p[3] == 0 : std::memcmp(p, ref, 4) == 0;
                if (!same) rowSame[static_cast<size_t>(y0 + y)] = colSame[static_cast<size_t>(x)] = 0;
            }
        }
    }
    int top = 0, bottom = h, left = 0, right = w;
    while (top < h && rowSame[static_cast<size_t>(top)]) ++top;
    if (top == h) return {}; // image uniforme : rien à garder
    while (rowSame[static_cast<size_t>(bottom - 1)]) --bottom;
    while (colSame[static_cast<size_t>(left)]) ++left;
    while (colSame[static_cast<size_t>(right - 1)]) --right;
    if (!sides.top) top = 0;
    if (!sides.bottom) bottom = h;
    if (!sides.left) left = 0;
    if (!sides.right) right = w;
    return {left, top, right - left, bottom - top};
}

Rect revealAllBounds(const Document& doc)
{
    Rect r = doc.bounds();
    for (const Layer& l : doc.layers()) r = r.united(contentBounds(l));
    return r;
}

bool makeBackground(Document& doc, int i, Rgba8 color)
{
    if (doc.hasBackground() || i < 0 || i >= doc.layerCount() || doc.isGroup(i)) return false;
    if (doc.moveSubtree(i, 0, 0) < 0 && (i != 0 || doc.depth(0) != 0)) return false;
    Layer& l = doc.layer(0);
    if (l.mask) applyLayerMask(l, doc.bounds());
    l.mask.reset();
    applyVectorMask(l);
    l.blend = BlendMode::Normal;
    l.opacity = 255;
    l.locks = 0;
    fillBehind(l, doc.bounds(), color);
    l.background = true;
    doc.setActive(0);
    return true;
}

} // namespace img

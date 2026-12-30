#include "geometry.h"

#include "artboard.h"
#include "depthlink.h"
#include "displacelink.h"
#include "dynamicmask.h"
#include "smartobject.h"

#include "fill.h"
#include "filter.h"
#include "layermask.h"
#include "parallel.h"
#include "pixelkinds.h"
#include "pixelsource.h"

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <numbers>
#include <span>
#include <type_traits>

namespace img {

namespace {

// Image contiguë de c composantes par pixel.
template <class T> struct Image {
    int w = 0, h = 0, c = 4;
    std::vector<T> px;
    Image() = default;
    Image(int width, int height, int channels) : w(width), h(height), c(channels), px(static_cast<size_t>(width) * height * channels) {}
    T* at(int x, int y) { return px.data() + (static_cast<size_t>(y) * w + x) * c; }
    const T* at(int x, int y) const { return px.data() + (static_cast<size_t>(y) * w + x) * c; }
};
using Buffer = Image<uint8_t>;

Buffer readMask(const Mask& m)
{
    Buffer b(m.width(), m.height(), 1);
    for (int y = 0; y < b.h; ++y) m.readRow(y, 0, b.w, b.at(0, y));
    return b;
}

// La case de s (w × h) qui vient en (u, v)
std::pair<int, int> turnedFrom(int w, int h, Turn turn, int u, int v)
{
    switch (turn) {
    case Turn::Rotate180: return {w - 1 - u, h - 1 - v};
    case Turn::Rotate90Cw: return {v, h - 1 - u};
    case Turn::Rotate90Ccw: return {w - 1 - v, u};
    case Turn::FlipHorizontal: return {w - 1 - u, v};
    case Turn::FlipVertical: return {u, h - 1 - v};
    }
    return {u, v};
}

template <class T> Image<T> turned(const Image<T>& s, Turn turn)
{
    const bool quarter = turn == Turn::Rotate90Cw || turn == Turn::Rotate90Ccw;
    Image<T> d(quarter ? s.h : s.w, quarter ? s.w : s.h, s.c);
    const size_t c = static_cast<size_t>(s.c) * sizeof(T);
    parallelFor(static_cast<size_t>(d.h), [&](size_t row) {
        const int v = static_cast<int>(row);
        for (int u = 0; u < d.w; ++u) {
            const auto [x, y] = turnedFrom(s.w, s.h, turn, u, v);
            std::memcpy(d.at(u, v), s.at(x, y), c);
        }
    });
    return d;
}

// Tourne la partie `from` du calque (dans le document) et en fait tout son contenu, posé en (x, y)
void turnContent(Plane& l, Rect from, Turn turn, int x, int y)
{
    withPixelKind(l.pixels, [&](auto kind) {
        Image<typename decltype(kind)::T> b(from.w, from.h, kind.n);
        kind.copyFrom(l.pixels, from.translated(-l.x, -l.y), b.px.data());
        b = turned(b, turn);
        l.pixels.clear();
        l.x = x;
        l.y = y;
        kind.copyTo(l.pixels, {0, 0, b.w, b.h}, b.px.data());
    });
    l.pixels.pruneEmpty();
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

// Applique f à chaque masque du calque, passé par son calque d'écart ; linked : seulement à ceux qui lui sont liés.
template <class F> void throughMask(Layer& l, F f, bool linked = false)
{
    if (!l.mask) return;
    l.mask->each([&](LayerMask& m) {
        if (linked && !m.linked) return;
        Layer d = maskAsLayer(m);
        f(d);
        setMaskFromLayer(m, d);
    });
}

// Cadre commun de ce qui s'écarte, dans chaque masque (ou chaque masque lié), de sa valeur hors masque
Rect maskContent(const LayerMask& mask, bool linked = false)
{
    Rect b;
    mask.each([&](const LayerMask& m) {
        if (m.linked || !linked) b = b.united(contentBounds(maskAsLayer(m)));
    });
    return b;
}

// Le plus grand contour progressif des masques actifs
float widestFeather(const LayerMask& mask)
{
    float f = 0;
    mask.each([&](const LayerMask& m) {
        if (m.enabled) f = std::max(f, m.feather);
    });
    return f;
}

// f sur les pixels rendus d'un remplissage, comme sur ceux d'un calque ; le remplissage lui-même n'a pas de position
template <class F> void throughRendering(Layer& l, F f)
{
    if (!l.fillRendering) return;
    if (!l.showsFillRendering()) {
        l.fillRendering.reset();
        return;
    }
    Layer d;
    const Layer shown = renderedFillLayer(l);
    static_cast<Plane&>(d) = static_cast<const Plane&>(shown);
    f(d);
    l.x = l.y = 0;
    l.fillRendering = std::make_shared<const Layer::FillRendering>(Layer::FillRendering{l.fill, static_cast<const Plane&>(d)});
}

// ---------------------------------------------------------------- rééchantillonnage

// Filtres de Photoshop, mesurés par PhotoCraft (crates/algo/src/resample.rs) : cubiques de Keys de paramètre a, élargis de
// stretch pixels de départ ; bilinéaire jamais élargi, remplacé par une moyenne sous la moitié de la taille.
struct Filter {
    enum Kind : uint8_t { Nearest, Bilinear, Keys, Lanczos } kind = Nearest;
    double a = 0, stretch = 1;
};

Filter keysFilter(Resample method, double scale)
{
    const double s = std::clamp(scale, 0.25, 1.0);
    if (method == Resample::BicubicSmoother) return {Filter::Keys, -0.625 - 0.5 * (1 - s), 1.15 / s};
    if (method == Resample::BicubicSharper) return {Filter::Keys, -1.0 - 1.6 * (1 - s), 1.05 / s};
    return {Filter::Keys, -0.75, 1 / s};
}

double keysWeight(double x, double a)
{
    x = std::fabs(x);
    if (x < 1) return (a + 2) * x * x * x - (a + 3) * x * x + 1;
    if (x < 2) return a * (x * x * x - 5 * x * x + 8 * x - 4);
    return 0;
}

double lanczosWeight(double x)
{
    x = std::fabs(x);
    if (x < 1e-9) return 1;
    if (x >= 3) return 0;
    const double px = std::numbers::pi * x;
    return 3 * std::sin(px) * std::sin(px / 3) / (px * px);
}

// Pixels de départ [premier, dernier] d'un axe
struct Span {
    int first = 0, last = 0;
    int clamp(int v) const { return std::clamp(v, first, std::max(first, last)); }
};

// Les pixels de départ d'un pixel d'arrivée : le premier et les poids des suivants
struct Taps {
    int first = 0;
    std::vector<double> weights;
};

// Pixels de départ [a, b) couverts par le pixel d'arrivée o
std::pair<int, int> covered(int o, double scale)
{
    const int a = static_cast<int>(std::floor(o / scale + 1e-9));
    return {a, std::max(a + 1, static_cast<int>(std::floor((o + 1) / scale + 1e-9)))};
}

// Cubique autour du pixel o : le centre reste sur les pixels de `centers` et se pose au 1/128 de pixel
Taps cubicTaps(int o, double scale, const Filter& f, Span centers)
{
    double u = std::clamp((o + 0.5) / scale - 0.5, double(centers.first), double(std::max(centers.first, centers.last)));
    u = std::floor(u) + std::round((u - std::floor(u)) * 128) / 128;
    Taps t;
    t.first = static_cast<int>(std::floor(u - 2 * f.stretch));
    const int hi = static_cast<int>(std::ceil(u + 2 * f.stretch));
    double sum = 0;
    for (int k = t.first; k <= hi; ++k) sum += t.weights.emplace_back(keysWeight((u - k) / f.stretch, f.a));
    for (double& w : t.weights) w /= sum;
    return t;
}

// Les poids du pixel d'arrivée o, repliés sur les bords de `edge` (le bord se répète). `edge` contient le contenu et la zone
// de travail ; ce qui tombe entre les deux est transparent. `centers` : voir resampled()
Taps tapsFor(int o, double scale, const Filter& f, Span edge, Span centers)
{
    Taps out;
    const auto add = [&](int at, double w) { // at est dans edge
        if (out.weights.empty()) out.first = at;
        if (at < out.first) {
            out.weights.insert(out.weights.begin(), static_cast<size_t>(out.first - at), 0.0);
            out.first = at;
        }
        const size_t k = static_cast<size_t>(at - out.first);
        if (k >= out.weights.size()) out.weights.resize(k + 1, 0.0);
        out.weights[k] += w;
    };
    // v partagé entre les pixels [a, b), ceux d'au-delà du bord comptant pour le bord
    const auto spread = [&](int a, int b, double v) {
        const double each = v / std::max(1, b - a);
        const int lo = std::max(a, edge.first), hi = std::min(b, edge.last + 1);
        if (a < edge.first) add(edge.first, each * (std::min(b, edge.first) - a));
        for (int k = lo; k < hi; ++k) add(k, each);
        if (b > edge.last + 1) add(edge.clamp(edge.last), each * (b - std::max(a, edge.last + 1)));
    };
    if (scale == 1.0) {
        add(edge.clamp(o), 1);
    } else if (f.kind == Filter::Nearest) {
        // Un centre pile entre deux pixels prend le second, même quand le quotient tombe un rien en dessous (PhotoCraft #28980)
        add(edge.clamp(static_cast<int>(std::floor((o + 0.5) / scale + 1e-9))), 1);
    } else if (f.kind == Filter::Bilinear && scale < 0.5) {
        const auto [a, b] = covered(o, scale);
        spread(a, b, 1);
    } else if (f.kind == Filter::Bilinear) {
        double u = std::clamp((o + 0.5) / scale - 0.5, double(edge.first), double(std::max(edge.first, edge.last)));
        u = std::floor(u) + std::round((u - std::floor(u)) * 128) / 128;
        const int j = static_cast<int>(std::floor(u));
        add(edge.clamp(j), 1 - (u - j));
        add(edge.clamp(j + 1), u - j);
    } else if (f.kind == Filter::Lanczos) {
        const double stretch = scale < 1 ? 1 / scale : 1;
        const double u = std::clamp((o + 0.5) / scale - 0.5, double(edge.first), double(std::max(edge.first, edge.last)));
        const int lo = static_cast<int>(std::ceil(u - 3 * stretch)), hi = static_cast<int>(std::floor(u + 3 * stretch));
        double sum = 0;
        for (int i = lo; i <= hi; ++i) sum += lanczosWeight((i - u) / stretch);
        for (int i = lo; i <= hi; ++i) add(edge.clamp(i), lanczosWeight((i - u) / stretch) / sum);
    } else if (scale < 0.25) {
        // D'abord moyennée à quatre fois la taille d'arrivée, puis filtrée
        const double inner = 4 * scale;
        const Span small{static_cast<int>(std::ceil(edge.first * inner - 1e-9)), static_cast<int>(std::ceil((edge.last + 1.0) * inner - 1e-9)) - 1};
        const Taps t = cubicTaps(o, 0.25, f, small);
        for (size_t k = 0; k < t.weights.size(); ++k) {
            const auto [a, b] = covered(small.clamp(t.first + static_cast<int>(k)), inner);
            spread(a, b, t.weights[k]);
        }
    } else {
        const Taps t = cubicTaps(o, scale, f, centers);
        for (size_t k = 0; k < t.weights.size(); ++k) add(edge.clamp(t.first + static_cast<int>(k)), t.weights[k]);
    }
    return out;
}

Rect scaledRect(Rect r, double sx, double sy)
{
    if (r.empty()) return {};
    const int x0 = static_cast<int>(std::floor(r.x * sx)), y0 = static_cast<int>(std::floor(r.y * sy));
    const int x1 = static_cast<int>(std::ceil(r.right() * sx)), y1 = static_cast<int>(std::ceil(r.bottom() * sy));
    return {x0, y0, std::max(x1 - x0, 1), std::max(y1 - y0, 1)};
}

Rect padded(Rect r, int margin)
{
    return {r.x - margin, r.y - margin, r.w + 2 * margin, r.h + 2 * margin};
}

struct Pass {
    double sx, sy;
    Filter f;

    // Les centres des échantillons sont croissants. Les deux extrêmes suffisent pour
    // retrouver le rectangle à produire au passage précédent, marge du filtre comprise.
    Rect input(Rect dst, Rect at, Rect canvas, bool onLayer) const
    {
        const auto span = [&](int start, int end, double scale, int lo, int hi, int a, int b) {
            const Span edge{std::min(lo, a), std::max(hi, b) - 1};
            const Span centers = onLayer && a < lo && hi < b ? Span{lo, hi - 1} : edge;
            const int first = tapsFor(start, scale, f, edge, centers).first;
            const Taps last = tapsFor(end - 1, scale, f, edge, centers);
            return std::pair{first, last.first + static_cast<int>(last.weights.size()) - first};
        };
        const auto [x, w] = span(dst.x, dst.right(), sx, at.x, at.right(), canvas.x, canvas.right());
        const auto [y, h] = span(dst.y, dst.bottom(), sy, at.y, at.bottom(), canvas.y, canvas.bottom());
        return Rect{x, y, w, h}.intersected(at);
    }
};

// Le premier passage de l’aperçu lit les lignes directement dans les tuiles. Même une
// réduction à quelques pixels ne demande pas une copie contiguë de toute la photo.
template <class K>
Image<typename K::T> resizePass(const K& kind, const Image<typename K::T>& s, Rect at, Rect canvas, const Pass& pass, bool onLayer,
                                Rect dst, const Plane* source, const std::atomic_bool* cancel)
{
    constexpr int c = K::n;
    const auto& [sx, sy, f] = pass;
    const Rect edge = at.united(canvas);
    const Span ex{edge.x, edge.right() - 1}, ey{edge.y, edge.bottom() - 1};
    const bool insideX = onLayer && canvas.x < at.x && at.right() < canvas.right(), insideY = onLayer && canvas.y < at.y && at.bottom() < canvas.bottom();
    const Span cx = insideX ? Span{at.x, at.right() - 1} : ex, cy = insideY ? Span{at.y, at.bottom() - 1} : ey;
    // Les poids des pixels hors de l'image (transparents) tombent
    const auto table = [](int from, int n, double scale, const Filter& f, Span edge, Span centers, int origin, int size) {
        std::vector<Taps> out(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i) {
            Taps t = tapsFor(from + i, scale, f, edge, centers);
            const int lo = std::max(t.first, origin), hi = std::min(t.first + static_cast<int>(t.weights.size()), origin + size);
            Taps& o = out[static_cast<size_t>(i)];
            o.first = lo - origin;
            if (lo < hi) o.weights.assign(t.weights.begin() + (lo - t.first), t.weights.begin() + (hi - t.first));
        }
        return out;
    };
    const std::vector<Taps> tx = table(dst.x, dst.w, sx, f, ex, cx, at.x, at.w), ty = table(dst.y, dst.h, sy, f, ey, cy, at.y, at.h);

    int x0 = at.w, x1 = 0;
    for (const Taps& t : tx) {
        if (t.weights.empty()) continue;
        x0 = std::min(x0, t.first);
        x1 = std::max(x1, t.first + static_cast<int>(t.weights.size()));
    }
    Image<typename K::T> out(dst.w, dst.h, c);
    if (x1 <= x0) return out;
    parallelFor(static_cast<size_t>(dst.h), [&](size_t row) {
        if (cancel && cancel->load(std::memory_order_relaxed)) return;
        const int y = static_cast<int>(row);
        std::vector<float> line(static_cast<size_t>(x1 - x0) * c, 0.0f);
        std::vector<typename K::T> samples(source ? line.size() : 0);
        const Taps& v = ty[row];
        for (size_t j = 0; j < v.weights.size(); ++j) {
            const int iy = v.first + static_cast<int>(j);
            if (source) {
                if (cancel && cancel->load(std::memory_order_relaxed)) return;
                kind.read(source->pixels, {at.x + x0 - source->x, at.y + iy - source->y, x1 - x0, 1}, samples.data());
            }
            const auto* p = source ? samples.data() : s.at(x0, iy);
            const float w = static_cast<float>(v.weights[j]);
            for (size_t k = 0; k < line.size(); ++k) line[k] += w * static_cast<float>(p[k]);
        }
        for (int x = 0; x < dst.w; ++x) {
            const Taps& h = tx[static_cast<size_t>(x)];
            float acc[K::n] = {};
            if (h.weights.empty()) continue;
            const float* p = line.data() + static_cast<size_t>(h.first - x0) * c;
            for (const double weight : h.weights)
                for (int k = 0; k < c; ++k) acc[k] += static_cast<float>(weight) * *p++;
            typename K::T* o = out.at(x, y);
            if constexpr (!std::is_same_v<typename K::T, uint8_t>) {
                kind.store(acc, 1, o);
                continue;
            }
            for (int k = 0; k < c; ++k) o[k] = static_cast<uint8_t>(std::clamp(acc[k] + 0.5f, 0.0f, 255.0f));
            // Alpha prémultiplié : une couleur ne dépasse jamais l'alpha (le bicubique peut déborder)
            if (c == 4)
                for (int k = 0; k < 3; ++k) o[k] = std::min(o[k], o[3]);
        }
    });
    return out;
}

// Coupe les bords transparents de l'image posée en at
template <class T> Image<T> trimmed(Image<T> b, Rect& at)
{
    const int alpha = b.c - 1;
    int x0 = b.w, x1 = -1, y0 = b.h, y1 = -1;
    for (int y = 0; y < b.h; ++y)
        for (int x = 0; x < b.w; ++x)
            if (b.at(x, y)[alpha] > 0) x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
    if (x1 < 0 || (x0 == 0 && y0 == 0 && x1 == b.w - 1 && y1 == b.h - 1)) return b;
    Image<T> o(x1 - x0 + 1, y1 - y0 + 1, b.c);
    for (int y = 0; y < o.h; ++y) std::memcpy(o.at(0, y), b.at(x0, y0 + y), static_cast<size_t>(o.w) * static_cast<size_t>(b.c) * sizeof(T));
    at = {at.x + x0, at.y + y0, o.w, o.h};
    return o;
}

// Accentuation des couches mêmes du document (droites, puis l'alpha), par groupes de trois comme PhotoCraft
void unsharpChannels(FloatImage& px, int w, int h, PixelFormat format, float amount, float radius)
{
    const size_t n = static_cast<size_t>(format.channels()), colors = n - 1, count = px.size() / n;
    FloatImage part(count * 4);
    for (size_t from = 0; from < colors; from += 3) {
        for (size_t i = 0; i < count; ++i) {
            for (size_t k = 0; k < 3; ++k) part[i * 4 + k] = px[i * n + std::min(from + k, colors - 1)];
            part[i * 4 + 3] = px[i * n + colors];
        }
        unsharpMask(part, w, h, amount, radius, 0, format.sample == SampleType::F32);
        for (size_t i = 0; i < count; ++i)
            for (size_t k = 0; from + k < colors && k < 3; ++k) px[i * n + from + k] = part[i * 4 + k];
    }
}

// Garde chaque composante (non prémultipliée) de out, posée en `at`, entre celles des quatre pixels de src autour de sa place
// de départ : une arête agrandie ne « sonne » pas. Les couleurs des pixels transparents ne comptent pas.
template <class K> void dering(FloatImage& out, Rect at, const Image<typename K::T>& src, Rect srcAt, Rect canvas, double sx, double sy)
{
    constexpr int n = K::n;
    constexpr float full = std::is_same_v<typename K::T, uint8_t> ? 255.0f : 1.0f;
    const Rect area = srcAt.united(canvas);
    const auto pair = [](int o, double scale, int lo, int hi) {
        const int u = static_cast<int>(std::floor((o + 0.5) / scale - 0.5));
        return std::pair{std::clamp(u, lo, hi), std::clamp(u + 1, lo, hi)};
    };
    parallelFor(static_cast<size_t>(at.h), [&](size_t row) {
        const auto [y0, y1] = pair(at.y + static_cast<int>(row), sy, area.y, area.bottom() - 1);
        for (int x = 0; x < at.w; ++x) {
            const auto [x0, x1] = pair(at.x + x, sx, area.x, area.right() - 1);
            float lo[n], hi[n];
            std::fill_n(lo, n, std::numeric_limits<float>::infinity());
            std::fill_n(hi, n, -std::numeric_limits<float>::infinity());
            for (const auto& [u, v] : {std::pair{x0, y0}, std::pair{x1, y0}, std::pair{x0, y1}, std::pair{x1, y1}}) {
                const bool inside = srcAt.contains(u, v);
                const typename K::T* p = inside ? src.at(u - srcAt.x, v - srcAt.y) : nullptr;
                const float a = p ? p[n - 1] / full : 0;
                lo[n - 1] = std::min(lo[n - 1], a), hi[n - 1] = std::max(hi[n - 1], a);
                for (int k = 0; a > 0 && k < n - 1; ++k) {
                    const float c = static_cast<float>(p[k]) / static_cast<float>(p[n - 1]);
                    lo[k] = std::min(lo[k], c), hi[k] = std::max(hi[k], c);
                }
            }
            float* o = &out[(row * static_cast<size_t>(at.w) + static_cast<size_t>(x)) * n];
            for (int k = 0; k < n; ++k)
                if (lo[k] <= hi[k]) o[k] = std::clamp(o[k], lo[k], hi[k]);
        }
    });
}

// Conserver les détails : l'accentuation d'un agrandissement. À exactement deux fois la taille, mesurée sur Photoshop, elle est
// forte et sans halo ; ailleurs, légère (PhotoCraft, #14794)
template <class K>
void preserveDetails(const K& kind, Image<typename K::T>& b, Rect at, const Image<typename K::T>& src, Rect srcAt, Rect canvas, double sx, double sy)
{
    constexpr size_t n = K::n;
    constexpr bool bytes = std::is_same_v<typename K::T, uint8_t>;
    FloatImage px(b.px.size());
    for (size_t i = 0; i < px.size(); i += n) {
        const float a = b.px[i + n - 1];
        px[i + n - 1] = bytes ? a / 255 : a;
        for (size_t k = 0; k < n - 1; ++k) px[i + k] = a > 0 ? static_cast<float>(b.px[i + k]) / a : 0;
    }
    bool measured = sx == 2 && sy == 2; // mesurée en 8 bits seulement
    if constexpr (!bytes) measured = measured && kind.c->format.sample == SampleType::U8;
    if (measured) dering<K>(px, at, src, srcAt, canvas, sx, sy);
    const float amount = measured ? 127 : 30, radius = static_cast<float>(0.6 * std::max(sx, sy));
    if constexpr (bytes) unsharpMask(px, b.w, b.h, amount, radius, 0);
    else unsharpChannels(px, b.w, b.h, kind.c->format, amount, radius);
    if (measured) dering<K>(px, at, src, srcAt, canvas, sx, sy);
    for (size_t i = 0; i < px.size(); i += n) {
        if constexpr (bytes) {
            b.px[i + 3] = static_cast<uint8_t>(std::lround(px[i + 3] * 255));
            for (size_t k = 0; k < 3; ++k) b.px[i + k] = static_cast<uint8_t>(std::lround(px[i + k] * b.px[i + 3]));
        } else {
            float acc[n];
            for (size_t k = 0; k < n - 1; ++k) acc[k] = px[i + k] * px[i + n - 1];
            acc[n - 1] = px[i + n - 1];
            kind.store(acc, 1, b.px.data() + i);
        }
    }
}

// Réduire le bruit d'un agrandissement (PhotoCraft, resize_noise.rs) : une part de la moyenne 3 × 3 des voisins, pesée par leur
// alpha, qui ne change pas. Les bords de area se répètent ; hors de l'image, tout est transparent.
template <class K> void smoothNoise(const K& kind, Image<typename K::T>& b, Rect at, Rect area, int amount)
{
    constexpr int n = K::n;
    const float mix = static_cast<float>(amount) / 100;
    const std::vector<typename K::T> from = b.px;
    const auto pixel = [&](int x, int y) -> const typename K::T* {
        x = std::clamp(x + at.x, area.x, area.right() - 1) - at.x;
        y = std::clamp(y + at.y, area.y, area.bottom() - 1) - at.y;
        if (x < 0 || y < 0 || x >= b.w || y >= b.h) return nullptr;
        return &from[(static_cast<size_t>(y) * static_cast<size_t>(b.w) + static_cast<size_t>(x)) * static_cast<size_t>(n)];
    };
    parallelFor(static_cast<size_t>(b.h), [&](size_t row) {
        const int y = static_cast<int>(row);
        for (int x = 0; x < b.w; ++x) {
            const typename K::T* c = pixel(x, y);
            const float a = c[n - 1];
            if (!(a > 0) || !std::isfinite(a)) continue;
            float sum[n]{};
            bool finite = true;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    if (const typename K::T* p = pixel(x + dx, y + dy)) {
                        const float w = static_cast<float>((2 - std::abs(dx)) * (2 - std::abs(dy)));
                        for (int k = 0; k < n; ++k) sum[k] += static_cast<float>(p[k]) * w;
                    }
            for (const float v : sum) finite = finite && std::isfinite(v);
            if (!finite || sum[n - 1] <= 0) continue;
            float acc[n];
            for (int k = 0; k < n - 1; ++k) acc[k] = static_cast<float>(c[k]) * (1 - mix) + sum[k] / sum[n - 1] * a * mix;
            acc[n - 1] = a;
            kind.store(acc, 1, b.px.data() + (row * static_cast<size_t>(b.w) + static_cast<size_t>(x)) * static_cast<size_t>(n));
        }
    });
}

// L'image s, posée en `at` dans un document de rectangle canvas, à l'échelle (sx, sy) ; at devient sa place d'arrivée. Autour
// de s, tout est transparent jusqu'au bord de la zone de travail, qui se répète. Un filtre bicubique est réglé sur l'échelle de
// la hauteur et sert aux deux axes, le plus réduit d'abord, l'image étant arrondie entre les deux passages.
// layer : pixels d'un calque ; à exactement la moitié en Bicubique, les échantillons restent alors centrés sur les pixels du
// calque, qui garde la couverture de ses bords (PhotoCraft 697fcd42df, ce4f47d9c3)
template <class K>
Image<typename K::T> resampled(const K& kind, const Plane& source, Rect& at, Rect canvas, Resample method, double sx, double sy,
                               bool layer, std::optional<Rect> clip, const std::atomic_bool* cancel, int noise = 0)
{
    const bool grows = sx > 1 || sy > 1;
    if (method != Resample::PreserveDetails || !grows) noise = 0;
    const Rect whole = scaledRect(at.united(canvas), sx, sy);
    if (method == Resample::Automatic) method = grows ? Resample::PreserveDetails : Resample::BicubicSharper;
    if (method == Resample::PreserveDetails && !grows) method = Resample::BicubicSharper;
    std::vector<Pass> passes;
    if (method == Resample::PreserveDetails) {
        passes = {{sx, sy, {Filter::Lanczos, 0, 1}}};
    } else if (method == Resample::Nearest || method == Resample::Bilinear) {
        passes = {{sx, sy, {method == Resample::Nearest ? Filter::Nearest : Filter::Bilinear, 0, 1}}};
    } else if (method == Resample::BicubicAutomatic && (sx < 1) != (sy < 1) && sx != 1 && sy != 1) {
        // Un axe grandit, l'autre rétrécit : le second d'abord (plus net), puis le premier (plus lisse)
        const Filter sharper = keysFilter(Resample::BicubicSharper, std::min(sx, sy)), smoother = keysFilter(Resample::BicubicSmoother, 1);
        if (sx < 1) passes = {{sx, 1, sharper}, {1, sy, smoother}};
        else passes = {{1, sy, sharper}, {sx, 1, smoother}};
    } else {
        if (method == Resample::BicubicAutomatic) method = sx <= 1 && sy <= 1 ? Resample::BicubicSharper : Resample::BicubicSmoother;
        const Filter f = keysFilter(method, sy != 1 ? sy : sx);
        if (sx == 1 || sy == 1) passes = {{sx, sy, f}};
        else if (sy < sx) passes = {{1, sy, f}, {sx, 1, f}};
        else passes = {{sx, 1, f}, {1, sy, f}};
    }
    bool onLayer = std::is_same_v<K, BytePixels> && layer && method == Resample::Bicubic && sx == 0.5 && sy == 0.5 && canvas.x < at.x && at.right() < canvas.right() &&
                   canvas.y < at.y && at.bottom() < canvas.bottom();
    const Rect from = at, area = canvas;
    const double scale = std::max(sx, sy);
    // À un grossissement extrême, le rayon dépasserait la fenêtre d’aperçu elle-même.
    const bool sharpen = method == Resample::PreserveDetails && (!clip || scale <= 64);
    // Le noyau d’accentuation porte à trois fois le rayon (0,6 × échelle).
    if (clip && sharpen) clip = padded(*clip, static_cast<int>(std::ceil(1.8 * scale)) + 1);
    Image<typename K::T> cur, original;
    if (!clip) {
        cur = Image<typename K::T>(at.w, at.h, K::n);
        kind.read(source.pixels, at.translated(-source.x, -source.y), cur.px.data());
        if (sharpen && sx == 2 && sy == 2) original = cur;
    }
    for (const Pass& p : passes) {
        const Rect full = scaledRect(at, p.sx, p.sy);
        Rect dst = full;
        if (clip) {
            if (&p == &passes.back()) dst = dst.intersected(*clip);
            else {
                const Pass& next = passes.back();
                const Rect wanted = scaledRect(dst, next.sx, next.sy).intersected(*clip);
                if (wanted.empty()) return {};
                dst = next.input(wanted, dst, scaledRect(canvas, p.sx, p.sy), onLayer);
            }
            if (dst.empty()) return {};
        }
        const bool direct = clip && &p == &passes.front();
        cur = resizePass(kind, cur, at, canvas, p, onLayer, dst, direct ? &source : nullptr, cancel);
        if (cancel && cancel->load(std::memory_order_relaxed)) return {};
        at = dst;
        canvas = scaledRect(canvas, p.sx, p.sy);
        // Une ligne transparente sur la seule portion affichée peut se prolonger
        // ailleurs dans le calque. La couper ici déplacerait le bord du second filtre.
        if (dst == full || &p == &passes.back()) cur = trimmed(std::move(cur), at);
    }
    if (sharpen) {
        Rect detail = from;
        if (clip && sx == 2 && sy == 2) {
            // Le doublement exact borne chaque couleur par ses quatre voisins d’origine.
            detail = padded(scaledRect(at, .5, .5), 1).intersected(from);
            original = Image<typename K::T>(detail.w, detail.h, K::n);
            kind.read(source.pixels, detail.translated(-source.x, -source.y), original.px.data());
        }
        preserveDetails(kind, cur, at, original, detail, area, sx, sy);
        cur = trimmed(std::move(cur), at);
    }
    if (noise > 0 && !cur.px.empty()) smoothNoise(kind, cur, at, whole, noise);
    return cur;
}

} // namespace

namespace {

// Les bords de r jusqu'aux pixels peints : des bandes de plus en plus épaisses depuis chaque bord (PhotoCraft trim_to_painted)
Rect trimToPainted(Rect r, const std::function<std::vector<uint8_t>(Rect)>& painted)
{
    for (int side = 0; side < 4; ++side)
        for (int t = 1; !r.empty(); t *= 2) {
            Rect s = r;
            if (side == 0) s.h = std::min(t, r.h);
            else if (side == 1) s.h = std::min(t, r.h), s.y = r.bottom() - s.h;
            else if (side == 2) s.w = std::min(t, r.w);
            else s.w = std::min(t, r.w), s.x = r.right() - s.w;
            const std::vector<uint8_t> on = painted(s);
            int x0 = s.w, y0 = s.h, x1 = -1, y1 = -1;
            for (int y = 0; y < s.h; ++y)
                for (int x = 0; x < s.w; ++x)
                    if (on[static_cast<size_t>(y) * static_cast<size_t>(s.w) + static_cast<size_t>(x)])
                        x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
            const bool found = x1 >= 0;
            const int right = r.right(), bottom = r.bottom();
            if (side == 0) r.y = found ? s.y + y0 : s.bottom(), r.h = bottom - r.y;
            else if (side == 1) r.h = (found ? s.y + y1 + 1 : s.y) - r.y;
            else if (side == 2) r.x = found ? s.x + x0 : s.right(), r.w = right - r.x;
            else r.w = (found ? s.x + x1 + 1 : s.x) - r.x;
            if (found) break;
        }
    return r.empty() ? Rect{} : r;
}

Rect vectorFrame(const Path& path, const ShapeStroke* stroke, bool fill, SampleType sample, Rect canvas)
{
    const auto b = path.controlBounds();
    if (!b) return {};
    const double reach = stroke ? strokeReach(*stroke) : 0;
    const auto at = [](double v) { return static_cast<int>(std::clamp(v, -1e8, 1e8)); };
    const int x0 = at(std::floor((*b)[0] - reach)) - 1, y0 = at(std::floor((*b)[1] - reach)) - 1;
    const Rect r = Rect{x0, y0, at(std::ceil((*b)[2] + reach)) + 1 - x0, at(std::ceil((*b)[3] + reach)) + 1 - y0}.intersected(canvas);
    VectorMask mask;
    mask.path = path;
    const float least = sample == SampleType::U8 ? 0.5f / 255 : sample == SampleType::U16 ? 0.5f / 65535 : 0.f;
    return trimToPainted(r, [&](Rect strip) {
        std::vector<uint8_t> on(static_cast<size_t>(strip.w) * static_cast<size_t>(strip.h));
        if (fill && sample == SampleType::U8) on = vectorMaskCoverage(mask, strip);
        else if (fill) {
            const std::vector<float> cov = vectorMaskCoverageExact(mask, strip);
            for (size_t i = 0; i < on.size(); ++i) on[i] = cov[i] > 0 && cov[i] >= least;
        }
        if (stroke) {
            const std::vector<float> cov = sample == SampleType::U8 ? strokeCoverage8(path, *stroke, strip) : strokeCoverage(path, *stroke, strip);
            for (size_t i = 0; i < on.size(); ++i) on[i] = on[i] || (cov[i] * stroke->opacity > 0 && cov[i] * stroke->opacity >= least);
        }
        return on;
    });
}

// Tous les points et tangentes sur une même droite : le fond n'a pas de surface
bool isStraight(const Subpath& sp)
{
    if (sp.knots.empty()) return true;
    const PathPoint start = sp.knots.front().anchor;
    PathPoint far{0, 0};
    const auto each = [&](const auto& f) {
        for (const Knot& k : sp.knots)
            for (const PathPoint& p : {k.anchor, k.in, k.out}) f(p.x - start.x, p.y - start.y);
    };
    each([&](double x, double y) {
        if (std::hypot(x, y) > std::hypot(far.x, far.y)) far = {x, y};
    });
    const double length = std::hypot(far.x, far.y);
    bool straight = true;
    each([&](double x, double y) { straight = straight && std::abs(x * far.y - y * far.x) <= 1e-6 * length; }); // au millionième de pixel
    return straight;
}

const ShapeStroke* visibleStroke(const Layer& l)
{
    return l.stroke && l.stroke->width > 0 && l.stroke->opacity > 0 ? &*l.stroke : nullptr;
}

} // namespace

Rect shapeFrame(const Layer& layer, SampleType sample, Rect canvas)
{
    if (!layer.shape || !layer.vmask) return {};
    const VectorMask& mask = *layer.vmask;
    // Un tracé inversé couvre toute la zone, sauf adouci : son cadre est alors celui de son propre tracé
    if (layer.fill && (!mask.enabled || (mask.inverted && mask.density >= 1 && mask.feather <= 0))) return canvas;
    const auto aligned = alignedShapeMask(layer);
    return vectorFrame(aligned ? aligned->path : mask.path, visibleStroke(layer), layer.fill != nullptr, sample, canvas);
}

std::optional<Rect> strokedPathFrame(const Layer& layer, SampleType sample, Rect canvas)
{
    if (!layer.shape || !layer.vmask || !visibleStroke(layer) || layer.vmask->inverted || !layer.vmask->enabled) return std::nullopt;
    if (std::all_of(layer.vmask->path.subpaths.begin(), layer.vmask->path.subpaths.end(), isStraight)) return std::nullopt;
    const auto aligned = alignedShapeMask(layer);
    const Rect r = vectorFrame(aligned ? aligned->path : layer.vmask->path, nullptr, true, sample, canvas);
    return r.empty() ? std::nullopt : std::optional(r);
}

// Celles de quelques tuiles
static Rect boundsOf(std::span<const std::pair<uint64_t, const Tile*>> tiles, const DocumentColor* color)
{
    int x0 = INT_MAX, y0 = INT_MAX, x1 = INT_MIN, y1 = INT_MIN; // dernier pixel compris
    for (const auto& [key, t] : tiles) {
        const int ox = tileKeyX(key) * kTile, oy = tileKeyY(key) * kTile;
        const auto extend = [&](int a, int b, int y) {
            x0 = std::min(x0, ox + a);
            x1 = std::max(x1, ox + b);
            y0 = std::min(y0, oy + y);
            y1 = std::max(y1, oy + y);
        };
        if (t->gray) { // un masque est opaque partout
            extend(0, kTile - 1, 0);
            extend(0, kTile - 1, kTile - 1);
            continue;
        }
        std::shared_ptr<const NativePixels> exact; // lues une fois par tuile, et seulement s'il le faut
        for (int y = 0; y < kTile; ++y) {
            // Sur une ligne déjà dans le cadre, seuls les pixels à gauche et à droite de lui peuvent l'agrandir
            const bool known = oy + y >= y0 && oy + y <= y1;
            const int left = known ? std::clamp(x0 - ox, 0, kTile) : kTile, right = known ? std::clamp(x1 - ox + 1, 0, kTile) : 0;
            if (left == 0 && right == kTile) continue;
            const auto look = [&](auto painted) {
                int a = 0, b = kTile;
                while (a < left && !painted(a)) ++a;
                const int stop = known ? right : a; // une ligne vide n'est lue qu'une fois
                while (b > stop && !painted(b - 1)) --b;
                if (a < left) extend(a, a, y);
                if (b > right && b > stop) extend(b - 1, b - 1, y);
            };
            const uint8_t* row = t->at(0, y);
            if (color && (row[3] == 0 || row[kTile * 4 - 1] == 0)) { // un alpha exact peut être trop faible pour 8 bits
                if (!exact) exact = nativeOf(t, *color);
                const uint8_t* in = exact->at(0, y);
                const int n = color->format.channels();
                look([&](int x) { return readSample(in, color->format.sample, x * n + n - 1) > 0; });
            } else look([&](int x) { return row[x * 4 + 3] != 0; });
        }
    }
    if (x1 < x0) return {};
    return {x0, y0, x1 - x0 + 1, y1 - y0 + 1};
}

Rect contentBounds(const Plane& layer)
{
    std::vector<std::pair<uint64_t, const Tile*>> tiles;
    tiles.reserve(layer.pixels.tiles().size());
    for (const auto& [key, t] : layer.pixels.tiles()) tiles.emplace_back(key, t.get());
    const DocumentColor* color = layer.pixels.color().get();
    constexpr size_t kPart = 24;
    Rect all;
    if (tiles.size() < 4 * kPart) all = boundsOf(tiles, color);
    else {
        std::vector<Rect> parts((tiles.size() + kPart - 1) / kPart);
        const CancelScope none(nullptr);
        parallelFor(parts.size(), [&](size_t i) { parts[i] = boundsOf(std::span(tiles).subspan(i * kPart, std::min(kPart, tiles.size() - i * kPart)), color); });
        for (const Rect& r : parts) all = all.united(r);
    }
    return all.empty() ? Rect{} : all.translated(layer.x, layer.y);
}

static bool contentIn(const Plane& layer, const Rect* area)
{
    const DocumentColor* color = layer.pixels.color().get();
    return std::ranges::any_of(layer.pixels.tiles(), [&](const auto& entry) {
        const auto& [key, t] = entry;
        const Rect tile{tileKeyX(key) * kTile, tileKeyY(key) * kTile, kTile, kTile};
        const Rect part = area ? tile.intersected(area->translated(-layer.x, -layer.y)) : tile;
        if (part.empty()) return false;
        if (t->gray) return true;
        for (int y = part.y; y < part.bottom(); ++y) {
            const uint8_t* const row = t->at(part.x - tile.x, y - tile.y);
            for (int x = 0; x < part.w; ++x)
                if (row[x * 4 + 3]) return true;
        }
        if (!color) return false;
        const std::shared_ptr<const NativePixels> exact = nativeOf(t.get(), *color); // un alpha trop faible pour 8 bits
        const int n = color->format.channels();
        for (int y = part.y; y < part.bottom(); ++y)
            for (int x = part.x; x < part.right(); ++x)
                if (readSample(exact->at(0, y - tile.y), color->format.sample, (x - tile.x) * n + n - 1) > 0) return true;
        return false;
    });
}
bool hasContent(const Plane& layer, Rect area) { return contentIn(layer, &area); }
bool hasContent(const Plane& layer) { return contentIn(layer, nullptr); }

Rect coverageBounds(const Plane& mask)
{
    const float fill = mask.pixels.fillValue().r / 255.f;
    int x0 = INT_MAX, y0 = INT_MAX, x1 = INT_MIN, y1 = INT_MIN;
    std::array<float, kTile> row;
    for (const auto& [key, t] : mask.pixels.tiles()) {
        const int ox = tileKeyX(key) * kTile, oy = tileKeyY(key) * kTile;
        for (int y = 0; y < kTile; ++y) {
            readCoverage(mask.pixels, ox, oy + y, kTile, row.data());
            const auto differs = [fill](float v) { return v != fill; };
            const auto a = std::find_if(row.begin(), row.end(), differs);
            if (a == row.end()) continue;
            const auto b = std::find_if(row.rbegin(), row.rend(), differs);
            x0 = std::min(x0, ox + static_cast<int>(a - row.begin()));
            x1 = std::max(x1, ox + kTile - static_cast<int>(b - row.rbegin()));
            y0 = std::min(y0, oy + y);
            y1 = std::max(y1, oy + y + 1);
        }
    }
    if (x1 <= x0) return {};
    return {x0 + mask.x, y0 + mask.y, x1 - x0, y1 - y0};
}

Document layerAlone(const Document& doc, int i)
{
    std::vector<Layer> block;
    for (int k = doc.subtreeStart(i); k <= i; ++k) block.push_back(doc.layer(k));
    const int base = block.back().depth;
    for (Layer& l : block) l.depth -= base;
    block.back().clipped = false;
    const Rect content = block.back().hasPixels() ? contentBounds(block.back()) : Rect{};
    Document alone(doc.width(), doc.height());
    alone.color = doc.color;
    alone.insertLayers(std::move(block));
    if (!content.empty()) cropDocument(alone, content, true);
    return alone;
}

void cropDocument(Document& doc, Rect r, bool deletePixels)
{
    if (r.empty()) return;
    doc.color.indices.reset(); // Couleurs indexées : les pixels changent de place
    std::vector<Layer> layers = doc.layers();
    const bool grows = r.intersected(doc.bounds()) != r;
    for (Layer& l : layers) {
        // Le remplissage couvre aussi ce qui s'ajoute, pas ses pixels d'avant (PhotoCraft #7362)
        if (grows) l.fillRendering.reset();
        else if (deletePixels) throughRendering(l, [&](Layer& d) { d.pixels.clip(r.translated(-d.x, -d.y)); });
        const auto crop = [&](Plane& p) {
            if (deletePixels) p.pixels.clip(r.translated(-p.x, -p.y)); // un masque reprend sa valeur hors masque
            p.x -= r.x;
            p.y -= r.y;
        };
        crop(l);
        if (l.mask) l.mask->each(crop);
    }
    mapVideoFrames(layers, doc.color, [&](Plane& p) {
        if (deletePixels) p.pixels.clip(r.translated(-p.x, -p.y));
        p.x -= r.x;
        p.y -= r.y;
    });
    Mask selection;
    if (doc.hasSelection()) {
        Buffer m(r.w, r.h, 1);
        for (int y = 0; y < r.h; ++y) doc.selection().readRow(r.y + y, r.x, r.w, m.at(0, y));
        selection = Mask::fromBytes(r.w, r.h, m.px.data(), r.w);
    }
    // Les couches alpha et le mode Masque suivent, avec leurs pixels hors du cadre : seuls ceux des calques et des masques
    // se suppriment (PhotoCraft translate_doc)
    for (AlphaChannel& c : doc.channels) {
        c.plane.x -= r.x;
        c.plane.y -= r.y;
    }
    doc.setSize(r.w, r.h);
    doc.restore(std::move(layers), doc.activeOrNone(), std::move(selection));
    mapDocumentPoints(doc, [&](double x, double y) { return std::pair{x - r.x, y - r.y}; });
}

void resizeCanvas(Document& doc, Rect r)
{
    if (r.empty()) return;
    const bool shrinks = r.w < doc.width() || r.h < doc.height();
    cropDocument(doc, r, false);
    const bool boards = std::any_of(doc.layers().begin(), doc.layers().end(), [](const Layer& l) { return l.artboard.has_value(); });
    if (Layer* l = shrinks && !boards && doc.hasBackground() ? &doc.layer(0) : nullptr) l->pixels.clip(doc.bounds().translated(-l->x, -l->y));
}

std::pair<int, int> fitSize(int width, int height, int boxW, int boxH, bool enlarge)
{
    if (width <= 0 || height <= 0) return {width, height};
    // Un côté à 0 ne contraint pas : il vaut celui de l'image (PhotoCraft #6766)
    if (boxW <= 0) boxW = width;
    if (boxH <= 0) boxH = height;
    const double k = std::min(double(boxW) / width, double(boxH) / height);
    if (k > 1.0 && !enlarge) return {width, height};
    return {std::max(1, int(std::lround(width * k))), std::max(1, int(std::lround(height * k)))};
}

namespace {

// Une passe globale utilise plusieurs tampons flottants, en plus de la photo ouverte.
constexpr int64_t previewPixelBudget = 4'000'000;

// Le motif d'un remplissage, d'une forme ou de son contour suit la taille de l'image : son échelle reste de 1 à 1000 %
// et sa phase, en pixels, suit chaque axe (PhotoCraft 8ccefb9731).
void resizePattern(std::shared_ptr<const FillContent>& fill, double sx, double sy)
{
    if (!fill || fill->kind != FillContent::Kind::Pattern) return;
    auto f = std::make_shared<FillContent>(*fill);
    const float scale = f->scale * static_cast<float>((sx + sy) / 2);
    if (!std::isnan(scale)) f->scale = std::clamp(scale, 0.01f, 10.f);
    f->patternX = static_cast<float>(f->patternX * sx);
    f->patternY = static_cast<float>(f->patternY * sy);
    fill = std::move(f);
}

void resizeLayers(Document& doc, int width, int height, Resample method, bool scaleStyles, std::optional<Rect> clip, const std::atomic_bool* cancel, int noise = 0)
{
    if (width <= 0 || height <= 0 || (width == doc.width() && height == doc.height())) return;
    const double sx = static_cast<double>(width) / doc.width(), sy = static_cast<double>(height) / doc.height();
    const float k = static_cast<float>((sx + sy) / 2);
    const Rect canvas = doc.bounds();
    scaleDisplaceLinks(doc, sx, sy);
    scaleDynamicMasks(doc, sx, sy);
    scaleMockups(doc, sx, sy); // la Dispersion d'une maquette suit l'échelle (PhotoCraft scale_calibration)
    std::vector<Layer> layers = doc.layers();
    const auto resize = [&](Layer& l, Resample how, bool pixels) {
        // Refaire l’objet à la nouvelle échelle, sauf si le filtre exige un trop grand
        // rendu intégral ou l’accès au cache de la fenêtre depuis le fil d’aperçu.
        if (l.smart) {
            const bool useRendered = clip && !l.smart->filters.empty() &&
                (static_cast<int64_t>(width) * height > previewPixelBudget ||
                 std::ranges::any_of(l.smart->filters, [](const SmartFilter& f) { return f.visible && !f.fn && !f.mockup && !f.displacement; }));
            if (!useRendered && transformSmartObject(l, homographyOf(Affine{sx, 0, 0, sy, 0, 0}), clip)) return;
        }
        Rect at = contentBounds(l);
        if (at.empty()) {
            l.x = l.y = 0;
            return;
        }
        withPixelKind(l.pixels, [&](auto kind) {
            const auto out = resampled(kind, l, at, canvas, how, sx, sy, pixels, clip, cancel, l.shape ? 0 : noise);
            l.pixels.clear();
            if (out.px.empty()) return;
            l.x = at.x;
            l.y = at.y;
            kind.write(l.pixels, {0, 0, out.w, out.h}, out.px.data());
        });
        l.pixels.pruneEmpty();
    };
    for (Layer& l : layers) {
        if (cancel && cancel->load(std::memory_order_relaxed)) return;
        if (clip && !l.visible) continue;
        throughRendering(l, [&](Layer& d) { resize(d, method, true); });
        resizePattern(l.fill, sx, sy);
        if (l.stroke) resizePattern(l.stroke->paint, sx, sy);
        if (sx != sy) turnGradients(l, sx, 0, 0, sy);
        // Le contour d'une forme fait partie de l'image, pas de son style : il suit toujours (PhotoCraft #8341)
        if (l.shape && l.stroke) l.stroke->width *= k;
        if (scaleStyles && l.style) l.style = std::make_shared<const LayerStyle>(scaleStyle(*l.style, k));
        // Le contour progressif se dessine en pixels du document : il suit l'échelle, dans la plage du panneau (PhotoCraft #33667)
        const auto soften = [k](float& feather) { feather = std::clamp(feather * k, 0.f, 1000.f); };
        mapFilterMask(l, [&](LayerMask& m) {
            Layer d = maskAsLayer(m);
            resize(d, Resample::Bilinear, false);
            setMaskFromLayer(m, d);
            soften(m.feather);
        });
        resize(l, method, true);
        if (l.mask) l.mask->each([&](LayerMask& m) { soften(m.feather); });
        if (l.vmask) soften(l.vmask->feather);
        if (cancel && cancel->load(std::memory_order_relaxed)) return;
        throughMask(l, [&](Layer& d) { resize(d, Resample::Bilinear, false); }); // un masque, toujours en bilinéaire
    }
    if (!clip) // un aperçu ne montre que l'image courante
        mapVideoFrames(layers, doc.color, [&](Plane& p) {
            Layer l;
            static_cast<Plane&>(l) = std::move(p);
            resize(l, method, true);
            p = std::move(static_cast<Plane&>(l));
        });
    for (AlphaChannel& c : doc.channels) {
        if (clip && !c.visible && !c.spot) continue; // un aperçu ne montre que celles-ci
        Layer d = maskAsLayer(c.plane);
        resize(d, Resample::Bilinear, false);
        setMaskFromLayer(c.plane, d);
    }
    if (cancel && cancel->load(std::memory_order_relaxed)) return;
    doc.setSize(width, height);
    doc.restore(std::move(layers), doc.activeOrNone(), Mask{}); // la sélection tombe, comme dans Photoshop (PhotoCraft d6475da125)
    mapDocumentPoints(doc, [&](double x, double y) { return std::pair{x * sx, y * sy}; });
}

} // namespace

void resizeDocument(Document& doc, int width, int height, Resample method, bool scaleStyles, int noise)
{
    doc.color.indices.reset(); // Couleurs indexées : les pixels changent de place
    if (doc.fromOpened && doc.width() > 0 && doc.height() > 0) {
        const auto& m = *doc.fromOpened;
        const double kx = double(width) / doc.width(), ky = double(height) / doc.height();
        const double level = std::abs(m[0]) + std::abs(m[4]), turned = std::abs(m[1]) + std::abs(m[3]);
        Document::OpenedSize& size = doc.openedSize;
        // Une image penchée ou en perspective est seulement étirée : la taille n'y suit pas ses axes
        if (m[6] == 0 && m[7] == 0 && std::min(level, turned) < 1e-9 * std::max(level, turned))
            size = {size.x * (level > turned ? kx : ky), size.y * (level > turned ? ky : kx), static_cast<uint8_t>(method), scaleStyles && size.scaleStyles, noise};
    }
    resizeLayers(doc, width, height, method, scaleStyles, {}, nullptr, noise);
}

Document reducedForPreview(const Document& doc, int level)
{
    std::vector<Layer> layers = doc.layers();
    for (int i = 0; i < doc.layerCount(); ++i) {
        Layer& l = layers[static_cast<size_t>(i)];
        l.uid = newLayerUid(); // les calculs gardés par calque (cadres, effets) restent ceux de la pleine taille
        l.text.reset();
        l.smart.reset();
        l.video.reset();
        l.psd.reset();
        if (!l.visible) l.pixels.clear();
        if (l.filterLayer) l.filterLayer = std::make_shared<const FilterLayer>(l.filterLayer->reduced(1.0 / (1 << level)));
        if (l.adjustment && l.adjustment->spatial()) {
            Adjustment a = *l.adjustment;
            a.reduced += level;
            l.adjustment = std::make_shared<const Adjustment>(std::move(a));
        }
    }
    Document out = doc;
    out.channels.clear();
    out.restore(std::move(layers), doc.activeOrNone());
    const auto up = [level](int v) { return (v + (1 << level) - 1) >> level; };
    resizeDocument(out, up(doc.width()), up(doc.height()), Resample::Bilinear);
    return out;
}

bool previewImageSize(Document doc, int width, int height, Resample method, Rect area, uint8_t* out, std::ptrdiff_t stride,
                      const std::atomic_bool* cancel, bool scaleStyles, int noise)
{
    const Rect target{0, 0, width, height};
    const auto stopped = [&] { return cancel && cancel->load(std::memory_order_relaxed); };
    if (stopped() || !out || area.empty() || area.intersected(target) != area || doc.bounds().empty()) return false;
    if (target != doc.bounds()) {
        // Les réglages spatiaux, effets et contours progressifs lisent aussi les voisins.
        int margin = doc.styleMargin();
        if (scaleStyles) margin = static_cast<int>(std::ceil(margin * std::max(1.0, (double(width) / doc.width() + double(height) / doc.height()) / 2)));
        const float k = static_cast<float>((double(width) / doc.width() + double(height) / doc.height()) / 2);
        for (const Layer& l : doc.layers())
            if (l.mask)
                l.mask->each([&](const LayerMask& m) {
                    if (m.enabled && m.feather > 0) margin = std::max(margin, 3 * (1 + static_cast<int>(std::ceil(featherSigma(std::min(m.feather * k, 1000.f))))));
                });
        const int reach = doc.filterMargin(-1, true);
        margin += reach >= std::max(doc.width(), doc.height()) ? std::max(width, height) : std::max(0, reach);
        Rect clip = padded(area, margin);
        // Certains réglages analysent toute la photo. Si cette passe serait démesurée,
        // rééchantillonner le composite natif d’origine, toujours sans vignette.
        const Rect work = clip.intersected(target);
        if (static_cast<int64_t>(work.w) * work.h > previewPixelBudget) {
            std::vector<Layer> merged(1);
            static_cast<Plane&>(merged.front()) = mergedPlane(doc);
            doc.restore(std::move(merged), 0);
            clip = area;
        }
        resizeLayers(doc, width, height, method, scaleStyles, clip, cancel, noise);
    }
    if (stopped()) return false;
    doc.composite(area, out, stride);
    return !stopped();
}

void turnDocument(Document& doc, Turn turn)
{
    doc.color.indices.reset(); // Couleurs indexées : les pixels changent de place
    const int w = doc.width(), h = doc.height();
    const bool quarter = turn == Turn::Rotate90Cw || turn == Turn::Rotate90Ccw;
    const int nw = quarter ? h : w, nh = quarter ? w : h;
    std::vector<Layer> layers = doc.layers();
    const Affine m = [&]() -> Affine {
        switch (turn) {
        case Turn::Rotate180: return {-1, 0, 0, -1, double(w), double(h)};
        case Turn::Rotate90Cw: return {0, 1, -1, 0, double(h), 0};
        case Turn::Rotate90Ccw: return {0, -1, 1, 0, 0, double(w)};
        case Turn::FlipHorizontal: return {-1, 0, 0, 1, double(w), 0};
        case Turn::FlipVertical: return {1, 0, 0, -1, 0, double(h)};
        }
        return {};
    }();
    const auto apply = [&](Layer& l) {
        if (l.smart) { // un objet dynamique tourne par son placement
            transformSmartObject(l, homographyOf(m));
            return;
        }
        const Rect b = contentBounds(l);
        if (b.empty()) return;
        const Rect to = turnedAbout(b, {0, 0, w, h}, {0, 0, nw, nh}, turn);
        turnContent(l, b, turn, to.x, to.y);
    };
    // Les ombres portées à angle propre tournent avec l'image ; l'éclairage global et les autres effets restent (PhotoCraft #30409)
    const auto turnedAngle = [turn](float a) {
        double out = a;
        switch (turn) {
        case Turn::Rotate180: out = a + 180.0; break;
        case Turn::Rotate90Cw: out = a - 90.0; break;
        case Turn::Rotate90Ccw: out = a + 90.0; break;
        case Turn::FlipHorizontal: out = 180.0 - a; break;
        case Turn::FlipVertical: out = -static_cast<double>(a); break;
        }
        out = std::remainder(out, 360.0);
        return static_cast<float>(out <= -180 ? out + 360 : out); // de −180° (exclu) à 180°
    };
    for (Layer& l : layers) {
        throughRendering(l, apply);
        turnGradients(l, m.a, m.b, m.c, m.d);
        mapFilterMask(l, [&](LayerMask& mask) {
            Layer d = maskAsLayer(mask);
            apply(d);
            setMaskFromLayer(mask, d);
        });
        apply(l);
        throughMask(l, apply);
        if (l.style && std::ranges::any_of(l.style->items, [](const Effect& e) { return e.kind == FxKind::DropShadow && !e.globalLight; })) {
            auto style = std::make_shared<LayerStyle>(*l.style);
            for (Effect& e : style->items)
                if (e.kind == FxKind::DropShadow && !e.globalLight) e.angle = turnedAngle(e.angle);
            l.style = std::move(style);
        }
    }
    mapVideoFrames(layers, doc.color, [&](Plane& p) {
        Layer l;
        static_cast<Plane&>(l) = std::move(p);
        apply(l);
        p = std::move(static_cast<Plane&>(l));
    });
    turnDepthLinks(doc, layers, [&](LayerMask& m) {
        Layer l = maskAsLayer(m);
        apply(l);
        setMaskFromLayer(m, l);
    });
    for (AlphaChannel& c : doc.channels) {
        Layer l = maskAsLayer(c.plane);
        apply(l);
        setMaskFromLayer(c.plane, l);
    }
    Mask selection;
    if (doc.hasSelection()) {
        const Buffer m = turned(readMask(doc.selection()), turn);
        selection = Mask::fromBytes(nw, nh, m.px.data(), nw);
    }
    doc.setSize(nw, nh);
    doc.restore(std::move(layers), doc.activeOrNone(), std::move(selection));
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

Rect shownThroughMask(const Layer& layer, Rect bounds)
{
    if (bounds.empty() || layer.smart || !layer.mask || !layer.mask->shown() || layer.mask->loose()) return bounds;
    const bool plain = !layer.mask->composed() && !layer.mask->inverted;
    if (plain && layer.mask->density < 1.f) return bounds;
    // Un contour progressif montre le calque jusqu'à la portée du flou
    const float sigma = plain ? featherSigma(layer.mask->feather) : 0; // sinon les valeurs lues comprennent déjà le flou
    const int m = sigma > 0 ? static_cast<int>(std::ceil(sigma * 3)) + 2 : 0;
    const auto grow = [m](Rect r) { return Rect{r.x - m, r.y - m, r.w + 2 * m, r.h + 2 * m}; };
    const Rect area = grow(bounds);
    int x0 = area.right(), x1 = area.x, y0 = area.bottom(), y1 = area.y;
    std::vector<uint8_t> row(static_cast<size_t>(area.w) * 4), values;
    for (int y = area.y; y < area.bottom(); ++y) {
        if (plain) {
            layer.mask->pixels.readRect(Rect{area.x, y, area.w, 1}.translated(-layer.mask->x, -layer.mask->y), row.data(), static_cast<std::ptrdiff_t>(row.size()));
        } else {
            values.resize(static_cast<size_t>(area.w));
            readEffectiveMaskRow(*layer.mask, {}, area.x, y, area.w, values.data());
            for (size_t x = 0; x < values.size(); ++x) row[x * 4] = values[x];
        }
        int a = 0, b = area.w - 1;
        while (a < area.w && row[static_cast<size_t>(a) * 4] == 0) ++a;
        if (a == area.w) continue;
        while (row[static_cast<size_t>(b) * 4] == 0) --b;
        x0 = std::min(x0, area.x + a), x1 = std::max(x1, area.x + b + 1);
        y0 = std::min(y0, y), y1 = y + 1;
    }
    if (x1 <= x0) return bounds;
    const Rect shown = grow({x0, y0, x1 - x0, y1 - y0}).intersected(bounds);
    return shown.empty() ? bounds : shown;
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
    if (b.empty() && (layer.adjustment || layer.filterLayer) && layer.mask) b = maskContent(*layer.mask);
    return b;
}

void turnLayer(Layer& layer, Turn turn, const Rect* about, std::optional<Resample> preference)
{
    const bool quarterTurn = turn == Turn::Rotate90Cw || turn == Turn::Rotate90Ccw;
    layer.fillRendering.reset(); // le remplissage se recalcule dans son nouveau cadre (PhotoCraft)
    if ((layer.adjustment || layer.filterLayer) && layer.mask) {
        // Calque de réglage ou de filtre : son masque tourne autour du centre de son contenu (PhotoCraft prend le cadre du
        // masque d'un calque sans pixels), ou du cadre commun
        // Ceux qui sont liés, ou tous si aucun ne l'est (LayerMask::eachCarried)
        const bool linked = layer.mask->follows();
        const std::optional<Rect> common = !about && !layer.mask->more.empty() ? std::optional(maskContent(*layer.mask, linked)) : std::nullopt;
        throughMask(layer, [&](Layer& d) {
            const Rect mb = contentBounds(d);
            if (mb.empty()) return;
            if (about) {
                const int ow = quarterTurn ? about->h : about->w, oh = quarterTurn ? about->w : about->h;
                const Rect o{about->x + floorDiv(about->w - ow, 2), about->y + floorDiv(about->h - oh, 2), ow, oh};
                const Rect to = turnedAbout(mb, *about, o, turn);
                turnContent(d, mb, turn, to.x, to.y);
                return;
            }
            if (common) { // plusieurs masques : autour du centre de leur cadre commun, pour rester en place entre eux
                const int cw = quarterTurn ? common->h : common->w, ch = quarterTurn ? common->w : common->h;
                const Rect to = turnedAbout(mb, *common, {common->x + floorDiv(common->w - cw, 2), common->y + floorDiv(common->h - ch, 2), cw, ch}, turn);
                turnContent(d, mb, turn, to.x, to.y);
                return;
            }
            const int w = quarterTurn ? mb.h : mb.w, h = quarterTurn ? mb.w : mb.h;
            turnContent(d, mb, turn, mb.x + floorDiv(mb.w - w, 2), mb.y + floorDiv(mb.h - h, 2));
        }, linked);
        if (about && layer.vmask && layer.vmask->linked) { // son masque vectoriel lié reste aligné sur lui
            Layer path;
            path.vmask = layer.vmask;
            turnLayer(path, turn, about);
            layer.vmask = std::move(path.vmask);
        }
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
        if (layer.vmask && layer.vmask->linked) mapVectorMask(*layer.vmask, f);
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
    if (!layer.hasPixels() && !(layer.mask && layer.mask->follows())) return;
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
        const Affine turned{x1 - x0, y1 - y0, x2 - x0, y2 - y0, x0, y0};
        mapFilterMask(layer, [&](LayerMask& m) { transformMask(m, turned, Resample::Nearest); });
        transformSmartObject(layer, homographyOf(turned), {}, preference);
        const Rect o{static_cast<int>(ox), static_cast<int>(oy), ow, oh};
        throughMask(layer, [&](Layer& d) {
            const Rect mb = contentBounds(d);
            if (mb.empty()) return;
            const Rect to = turnedAbout(mb, b, o, turn);
            turnContent(d, mb, turn, to.x, to.y);
        }, true);
        return;
    }
    // Même centre : un quart de tour échange largeur et hauteur autour de lui
    const int outW = quarter ? b.h : b.w, outH = quarter ? b.w : b.h;
    const Rect o{b.x + floorDiv(b.w - outW, 2), b.y + floorDiv(b.h - outH, 2), outW, outH};
    // Le cadre de référence donne le centre, même quand les pixels d'un calque lié
    // se trouvent entièrement en dehors de lui. Ne lire que le contenu de ce calque.
    const Rect pixels = about ? contentBounds(layer) : b;
    if (layer.hasPixels() && !pixels.empty()) {
        const Rect to = turnedAbout(pixels, b, o, turn);
        turnContent(layer, pixels, turn, to.x, to.y);
    }
    // Les masques liés tournent de la même façon, autour du même centre
    throughMask(layer, [&](Layer& d) {
        const Rect mb = contentBounds(d);
        if (mb.empty()) return;
        const Rect to = turnedAbout(mb, b, o, turn);
        turnContent(d, mb, turn, to.x, to.y);
    }, true);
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
    // La transparence se juge à la profondeur du document : sous un demi-pas, l'alpha est nul (PhotoCraft #9299)
    const SampleType sample = doc.color.format.sample;
    const bool deep = basis == TrimBasis::Transparent && sample != SampleType::U8;
    std::vector<float> exact(deep ? static_cast<size_t>(w) * kTile * 4 : 0);
    for (int y0 = 0; y0 < h; y0 += kTile) {
        const int rows = std::min(kTile, h - y0);
        if (deep) {
            doc.compositeNative({0, y0, w, rows}, exact.data());
            for (size_t i = 0; i < static_cast<size_t>(w) * static_cast<size_t>(rows); ++i) {
                const float a = exact[i * 4 + 3];
                if (sample == SampleType::U16 ? a >= 0.5f / 65535 : a > 0) rowSame[static_cast<size_t>(y0) + i / static_cast<size_t>(w)] = colSame[i % static_cast<size_t>(w)] = 0;
            }
            continue;
        }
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

namespace {
enum class CopyPlace {
    None,       // rien à voir
    Stationary, // un masque non lié ne suivrait pas : tout reste en place
    Unbounded,  // un remplissage ou un réglage qu'aucun masque ne limite, à côté du rectangle donné (peut-être vide)
    Bounds,
};

// Les calques d'un groupe, du bas vers le haut, et s'ils peuvent en décider la place : un calque masqué ou écrêté à un
// calque du dessous ne fait que suivre ; le plus bas n'a rien à quoi s'écrêter (PhotoCraft #27850)
std::vector<std::pair<int, bool>> placedChildren(const Document& doc, int group)
{
    std::vector<int> children = doc.childrenOf(group);
    std::sort(children.begin(), children.end());
    std::vector<std::pair<int, bool>> out;
    bool base = false;
    for (const int c : children) {
        const Layer& l = doc.layer(c);
        out.emplace_back(c, l.visible && !(l.clipped && base));
        base = base || !l.clipped;
    }
    return out;
}

// Un réglage ou un filtre copié avec d'autres calques ne fait que les suivre, comme un groupe masqué. Un calque masqué
// compte quand il est copié lui-même
bool countsForPlace(const Document& doc, int i)
{
    const Layer& l = doc.layer(i);
    if (!l.group) return !l.adjustment && !l.filterLayer;
    if (!l.visible) return false;
    const auto children = placedChildren(doc, i);
    return l.frame || std::any_of(children.begin(), children.end(), [&](const auto& c) { return c.second && countsForPlace(doc, c.first); });
}

// Ce que les masques d'un calque de pixels en montrent, sans ses effets. Un masque non lié resterait en place : il ne
// limite rien ; une forme qui sort du canevas garde aussi son cadre entier
Rect placedPixels(const Document& doc, int i, Rect bounds)
{
    const Layer& l = doc.layer(i);
    const bool pixelMask = l.mask && l.mask->shown(), vectorMask = !l.shape && l.vmask && l.vmask->enabled;
    if ((!pixelMask && !vectorMask) || (pixelMask && l.mask->loose()) || (vectorMask && !l.vmask->linked)) return bounds;
    if (l.shape && bounds.intersected(doc.bounds()) != bounds) return bounds;
    Layer shown = l;
    if (l.shape) {
        rasterizeFill(shown, doc.bounds());
        rasterizeShapeStroke(shown, doc.bounds());
    }
    applyLayerMask(shown, doc.bounds());
    applyVectorMask(shown);
    return contentBounds(shown);
}

Rect feathered(Rect r, float feather)
{
    if (r.empty() || !(feather > 0)) return r;
    const int m = static_cast<int>(std::ceil(featherSigma(feather) * 3)) + 2;
    return {r.x - m, r.y - m, r.w + 2 * m, r.h + 2 * m};
}

Rect pathArea(const VectorMask& m, int margin)
{
    const auto b = m.path.controlBounds();
    if (!b) return {};
    const int x0 = static_cast<int>(std::floor((*b)[0])) - margin, y0 = static_cast<int>(std::floor((*b)[1])) - margin;
    return feathered({x0, y0, static_cast<int>(std::ceil((*b)[2])) + margin - x0, static_cast<int>(std::ceil((*b)[3])) + margin - y0}, m.feather);
}

// follows : le calque ne fait que suivre les autres, seuls ses masques non liés comptent
std::pair<CopyPlace, Rect> copyPlace(const Document& doc, int i, Rect target, bool follows)
{
    const Layer& l = doc.layer(i);
    Rect content;
    bool unbounded = false;
    if (l.group) {
        for (const auto& [c, shows] : placedChildren(doc, i)) {
            if (doc.layer(c).adjustment || doc.layer(c).filterLayer) continue;
            const bool counts = shows && countsForPlace(doc, c);
            const auto [place, r] = copyPlace(doc, c, target, follows || !counts);
            // Même dans un calque qui ne fait que suivre : la copie laisserait son masque derrière elle
            if (place == CopyPlace::Stationary) return {place, {}};
            if (!counts) continue;
            unbounded = unbounded || place == CopyPlace::Unbounded;
            content = content.united(r);
        }
        unbounded = unbounded || (l.frame && content.empty()); // un cadre vide a la place de sa forme
    } else if (l.adjustment || l.filterLayer || (l.fill && !l.shape)) {
        unbounded = true;
    } else {
        Rect r = l.shape ? shownBounds(doc, i) : contentBounds(l);
        if (!follows && !r.empty()) r = placedPixels(doc, i, r);
        return {r.empty() ? CopyPlace::None : CopyPlace::Bounds, r};
    }
    if (content.empty() && !unbounded) return {CopyPlace::None, {}};
    // Un masque non lié garde sa place : il couperait le contenu déplacé, s'il touche la destination
    const auto meets = [&](Rect r) { return !r.intersected(target).empty(); };
    for (int k = 0; l.mask && k < l.mask->count(); ++k) {
        const LayerMask& m = l.mask->at(k);
        // Loin de ses tuiles, un masque ne change rien s'il y montre tout (seul ou croisé), ou s'il n'y ajoute ni ne retire rien
        const bool keeps = m.op == MaskOp::Intersect || (k == 0 && m.op != MaskOp::Subtract);
        if (m.enabled && !m.linked && m.density > 0 &&
            (m.outside() != (keeps != m.inverted ? 255 : 0) || meets(feathered(coverageBounds(m), m.feather))))
            return {CopyPlace::Stationary, {}};
    }
    if (l.vmask && l.vmask->enabled && !l.vmask->linked && l.vmask->density > 0) {
        const bool drawn = !l.vmask->path.empty();
        if (l.vmask->inverted && drawn ? meets(pathArea(*l.vmask, 2)) : l.vmask->inverted || drawn) return {CopyPlace::Stationary, {}};
    }
    // Un masque lié suit le calque et limite ce qui s'en voit
    std::optional<Rect> limit;
    if (l.mask && !l.mask->composed() && !l.mask->inverted) {
        if (l.mask->enabled && l.mask->linked && l.mask->density >= 1 && l.mask->outside() == 0) limit = feathered(coverageBounds(*l.mask), l.mask->feather);
    } else if (l.mask && l.mask->shown() && !l.mask->loose() && !l.mask->any([](const LayerMask& m) { return m.enabled && m.density < 1; })) {
        if (const auto shown = maskShapeBounds(*l.mask)) limit = feathered(*shown, widestFeather(*l.mask));
    }
    if (l.vmask && l.vmask->enabled && l.vmask->linked && l.vmask->density >= 1 && !l.vmask->inverted && l.vmask->path.controlBounds()) {
        const Rect r = pathArea(*l.vmask, 0);
        limit = limit ? limit->intersected(r) : r;
    }
    if (!limit) return {unbounded ? CopyPlace::Unbounded : CopyPlace::Bounds, content};
    const Rect r = unbounded ? *limit : limit->intersected(content);
    return {r.empty() ? CopyPlace::None : CopyPlace::Bounds, r};
}
} // namespace

Rect copiedBounds(const Document& doc, const std::vector<int>& blocks, bool orCanvas)
{
    // Les masques viennent avec la copie, liés ou non : ils limitent tous ce qui s'en voit
    Document linked = doc;
    for (const int b : blocks)
        for (int k = linked.subtreeStart(b); k <= b; ++k) {
            Layer& l = linked.layer(k);
            if (l.mask) l.mask->each([](LayerMask& m) { m.linked = true; });
            if (l.vmask) l.vmask->linked = true;
        }
    Rect all;
    for (const int i : blocks)
        if (!linked.layer(i).filterLayer)
            if (const auto [place, r] = copyPlace(linked, i, linked.bounds(), false); place != CopyPlace::Stationary) all = all.united(r);
    return all.empty() && orCanvas ? doc.bounds() : all;
}

int artboardTaking(const Document& doc, const Rect& bounds)
{
    const auto takes = [](int64_t a, int64_t size, int64_t b, int64_t length) { return 10 * (std::min(a + size, b + length) - std::max(a, b)) > size; };
    for (int i = doc.layerCount() - 1; i >= 0; --i) {
        const Layer& l = doc.layer(i);
        if (!l.artboard || doc.parentOf(i) >= 0 || !l.visible) continue;
        const Rect& r = l.artboard->rect;
        if (!takes(bounds.x, bounds.w, r.x, r.w) || !takes(bounds.y, bounds.h, r.y, r.h)) continue;
        return l.locks & (LockTransparency | LockPixels | LockPosition | LockAll | LockAutoNest) ? -1 : i;
    }
    return -1;
}

std::pair<int, int> sharedArtboardOrigin(const Document& doc, const std::vector<int>& blocks)
{
    int board = -1;
    for (size_t k = 0; k < blocks.size(); ++k) {
        const int own = doc.layer(blocks[k]).artboard ? -1 : artboardOf(doc, blocks[k]);
        if (own < 0 || (k && own != board)) return {0, 0};
        board = own;
    }
    if (board < 0) return {0, 0};
    const Rect r = doc.layer(board).artboard->rect;
    return {r.x, r.y};
}

bool canShift(const Document& doc, int i, int64_t dx, int64_t dy)
{
    const auto fits = [](int64_t v) { return v >= std::numeric_limits<int>::min() && v <= std::numeric_limits<int>::max(); };
    const auto moved = [&](const Rect& r) { return r.empty() || (fits(r.x + dx) && fits(int64_t(r.x) + r.w + dx) && fits(r.y + dy) && fits(int64_t(r.y) + r.h + dy)); };
    if (!fits(dx) || !fits(dy)) return false;
    for (int k = doc.subtreeStart(i); k <= i; ++k) {
        const Layer& l = doc.layer(k);
        if (!moved(contentBounds(l)) || (l.mask && l.mask->any([&](const LayerMask& m) { return !moved(coverageBounds(m)); }))) return false;
        if (l.vmask)
            if (const auto b = l.vmask->path.controlBounds();
                b && !(fits(std::llround((*b)[0]) + dx) && fits(std::llround((*b)[2]) + dx) && fits(std::llround((*b)[1]) + dy) && fits(std::llround((*b)[3]) + dy)))
                return false;
    }
    return true;
}

std::optional<std::pair<int, int>> boardCopyOffset(const Document& doc, int i, int board)
{
    // Les masques viennent avec la copie, liés ou non : la mesure les tient pour liés
    Document linked = doc;
    Layer& l = linked.layer(i);
    if (l.mask) l.mask->each([](LayerMask& m) { m.linked = true; });
    if (l.vmask) l.vmask->linked = true;
    const Rect to = doc.layer(board).artboard->rect;
    const auto [ox, oy] = sharedArtboardOrigin(doc, {i});
    const Rect r = l.filterLayer ? Rect{} : copyPlace(linked, i, to, false).second;
    // Ce qui n'a pas de place (un réglage sans masque, un calque vide) garde la sienne. Sur 64 bits : un plan peut être à
    // un bout des coordonnées
    const auto beside = [](int64_t p, int64_t size, int64_t from, int64_t length) { return p + size <= from || p >= from + length; };
    const bool off = !r.empty() && (beside(r.x, r.w, ox, to.w) || beside(r.y, r.h, oy, to.h));
    const auto shift = [&](int64_t p, int64_t size, int64_t at, int64_t length, int64_t from) -> int64_t {
        if (!off) return at - from;
        // Vers la droite ou le bas, la copie finit sur le dernier pixel entier avant le centre ; vers la gauche ou le haut,
        // sur le centre, un demi vers le bas. Un pixel seul reste sur un plan large d'un pixel
        const int64_t twice = 2 * at + length - 2 * p - size;
        return twice > 0 ? std::max((twice - 1) / 2, at - (p + size) + 1) : -((-twice + 1) / 2);
    };
    const int64_t dx = shift(r.x, r.w, to.x, to.w, ox), dy = shift(r.y, r.h, to.y, to.h, oy);
    if (!canShift(doc, i, dx, dy)) return std::nullopt;
    return std::pair{static_cast<int>(dx), static_cast<int>(dy)};
}

std::pair<int, int> copyOffset(const Document& doc, const std::vector<int>& blocks, Rect target, std::pair<int, int> origin, bool chosen, std::pair<int, int> from)
{
    // Vus depuis l'origine du plan d'où viennent les calques, où leur place se compte
    const Rect seen = target.translated(from.first, from.second), fixed = doc.bounds().translated(from.first, from.second);
    Rect all;
    bool shows = false, meets = false;
    const auto take = [&](int i, bool counts) {
        auto [place, r] = copyPlace(doc, i, seen, !counts);
        if (place == CopyPlace::Stationary) r = fixed;
        else if (!counts || place == CopyPlace::None) return;
        shows = true;
        if (r.empty()) return;
        meets = meets || !r.intersected(seen).empty();
        all = all.united(r);
    };
    for (const int i : blocks)
        if (!doc.layer(i).adjustment && !doc.layer(i).filterLayer) take(i, countsForPlace(doc, i));
    // Des réglages copiés seuls, ou avec des calques dont rien ne se voit, prennent la place de leurs masques
    if (!shows)
        for (const int i : blocks)
            if (doc.layer(i).adjustment) take(i, true);
    if (meets || all.empty()) {
        const auto less = [](int a, int b) { return static_cast<int>(std::clamp<int64_t>(int64_t(a) - b, INT_MIN, INT_MAX)); };
        return {less(origin.first, from.first), less(origin.second, from.second)};
    }
    // Vers la gauche ou le haut, la copie finit sur le centre (un demi vers le bas) ; vers la droite ou le bas, sur le
    // dernier pixel entier avant lui. L'écart compte l'origine du plan (PhotoCraft #27139)
    const auto move = [&](double delta, int from) {
        if (chosen) return static_cast<int>(std::floor(delta)) + from;
        delta += from;
        return static_cast<int>(delta > 0 ? std::ceil(delta) - 1 : std::floor(delta));
    };
    std::pair<int, int> by{move(target.x + target.w / 2.0 - (all.x + all.w / 2.0), origin.first), move(target.y + target.h / 2.0 - (all.y + all.h / 2.0), origin.second)};
    if (!chosen) { // un seul pixel s'arrêterait juste avant un plan d'un pixel : il doit le toucher (PhotoCraft #34352)
        by.first = static_cast<int>(std::max<int64_t>(by.first, int64_t(origin.first) + target.x - all.x - all.w + 1));
        by.second = static_cast<int>(std::max<int64_t>(by.second, int64_t(origin.second) + target.y - all.y - all.h + 1));
    }
    return by;
}

} // namespace img

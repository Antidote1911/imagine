#include "transform.h"

#include "depthlink.h"
#include "smartobject.h"

#include "fill.h"
#include "layermask.h"
#include "memory.h"
#include "movepixels.h"
#include "parallel.h"
#include "pixelkinds.h"
#include "projection.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <type_traits>
#include <vector>

namespace img {

bool Affine::invertible() const
{
    if (!(std::fabs(determinant()) > 1e-12) || !std::isfinite(determinant())) return false;
    const Affine back = inverted(); // une translation démesurée peut déborder (PhotoCraft #8651)
    return std::ranges::all_of(std::array{back.a, back.b, back.c, back.d, back.tx, back.ty}, [](double v) { return std::isfinite(v); });
}

Affine Affine::inverted() const
{
    const double det = determinant();
    Affine r;
    r.a = d / det;
    r.b = -b / det;
    r.c = -c / det;
    r.d = a / det;
    r.tx = -(r.a * tx + r.c * ty);
    r.ty = -(r.b * tx + r.d * ty);
    return r;
}

bool Affine::isIdentity() const
{
    constexpr double e = 1e-9;
    return std::fabs(a - 1) < e && std::fabs(b) < e && std::fabs(c) < e && std::fabs(d - 1) < e && std::fabs(tx) < e && std::fabs(ty) < e;
}

Affine Affine::operator*(const Affine& o) const
{
    return {a * o.a + c * o.b, b * o.a + d * o.b, a * o.c + c * o.d, b * o.c + d * o.d, a * o.tx + c * o.ty + tx, b * o.tx + d * o.ty + ty};
}

Rect mappedBounds(Rect r, const Affine& m)
{
    if (r.empty()) return {};
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    for (const auto& [x, y] : {std::pair{r.x, r.y}, {r.right(), r.y}, {r.x, r.bottom()}, {r.right(), r.bottom()}}) {
        const double px = m.a * x + m.c * y + m.tx, py = m.b * x + m.d * y + m.ty;
        x0 = std::min(x0, px), y0 = std::min(y0, py), x1 = std::max(x1, px), y1 = std::max(y1, py);
    }
    // Un bord qui tombe à un millionième d'un entier n'ajoute pas une rangée de pixels
    constexpr double e = 1e-6;
    const auto lo = [](double v) { return static_cast<int>(std::floor(v + e)); };
    const auto hi = [](double v) { return static_cast<int>(std::ceil(v - e)); };
    const double limit = 1 << 28;
    x0 = std::clamp(x0, -limit, limit), x1 = std::clamp(x1, -limit, limit);
    y0 = std::clamp(y0, -limit, limit), y1 = std::clamp(y1, -limit, limit);
    return {lo(x0), lo(y0), std::max(hi(x1) - lo(x0), 0), std::max(hi(y1) - lo(y0), 0)};
}

namespace {

// Image source contiguë (prémultipliée), transparente hors de ses bords.
template <class K> struct Source {
    using T = typename K::T;
    K kind;
    int x = 0, y = 0, w = 0, h = 0; // position dans le document
    std::vector<T> px;
    Source(K k, const Layer& l, Rect b) : kind(k), x(b.x), y(b.y), w(b.w), h(b.h), px(static_cast<size_t>(b.w) * static_cast<size_t>(b.h) * K::n)
    {
        kind.read(l.pixels, b.translated(-l.x, -l.y), px.data());
    }
    const T* at(int i, int j) const
    {
        static const T none[K::n] = {};
        if (i < 0 || j < 0 || i >= w || j >= h) return none;
        return px.data() + (static_cast<size_t>(j) * w + i) * K::n;
    }
};

// La même image dont les bords se répètent au-delà de la boîte : un échantillon du contour n'y prend pas de transparence
template <class K> struct HeldSource : Source<K> {
    int x0, y0, x1, y1; // la boîte, dans l'image
    HeldSource(K k, const Layer& l, Rect b, const std::array<double, 4>& box)
        : Source<K>(k, l, b), x0(static_cast<int>(std::floor(box[0])) - b.x), y0(static_cast<int>(std::floor(box[1])) - b.y),
          x1(static_cast<int>(std::ceil(box[2])) - b.x - 1), y1(static_cast<int>(std::ceil(box[3])) - b.y - 1)
    {
    }
    const typename K::T* at(int i, int j) const { return Source<K>::at(std::clamp(i, x0, x1), std::clamp(j, y0, y1)); }
};

// Cubique de Keys à a = −0,75, le bicubique de Photoshop (mesures de PhotoCraft)
float cubic(float t)
{
    t = std::fabs(t);
    if (t < 1) return (1.25f * t - 2.25f) * t * t + 1;
    if (t < 2) return (((t - 5) * t + 8) * t - 4) * -0.75f;
    return 0;
}

// Échantillon au point (sx, sy) de l'image source, en coordonnées de pixels (centre du pixel i : i + 0,5).
template <class S> void sample(const S& s, Resample method, double sx, double sy, typename S::T* out)
{
    using K = decltype(s.kind);
    using T = typename K::T;
    constexpr int n = K::n;
    const double fx = sx - s.x - 0.5, fy = sy - s.y - 0.5;
    if (method == Resample::Nearest) {
        const T* p = s.at(static_cast<int>(std::floor(fx + 0.5)), static_cast<int>(std::floor(fy + 0.5)));
        std::copy(p, p + n, out);
        return;
    }
    const int ix = static_cast<int>(std::floor(fx)), iy = static_cast<int>(std::floor(fy));
    const float tx = static_cast<float>(fx - ix), ty = static_cast<float>(fy - iy);
    float acc[n] = {};
    if (method == Resample::Bilinear) {
        const float wx[2] = {1 - tx, tx}, wy[2] = {1 - ty, ty};
        for (int j = 0; j < 2; ++j)
            for (int i = 0; i < 2; ++i) {
                const T* p = s.at(ix + i, iy + j);
                const float w = wx[i] * wy[j];
                for (int k = 0; k < n; ++k) acc[k] += w * p[k];
            }
    } else {
        float wx[4], wy[4];
        for (int i = 0; i < 4; ++i) {
            wx[i] = cubic(tx - static_cast<float>(i - 1));
            wy[i] = cubic(ty - static_cast<float>(i - 1));
        }
        for (int j = 0; j < 4; ++j)
            for (int i = 0; i < 4; ++i) {
                const T* p = s.at(ix + i - 1, iy + j - 1);
                const float w = wx[i] * wy[j];
                for (int k = 0; k < n; ++k) acc[k] += w * p[k];
            }
    }
    if constexpr (std::is_same_v<T, uint8_t>) {
        const auto toByte = [](float v) { return static_cast<uint8_t>(std::clamp(v + 0.5f, 0.0f, 255.0f)); };
        out[3] = toByte(acc[3]);
        // La couleur garde l'alpha d'avant l'écrêtage : un dépassement du bicubique ne l'éclaircit pas
        const float f = acc[3] > 255 ? 255 / acc[3] : 1;
        for (int k = 0; k < 3; ++k) out[k] = std::min(toByte(acc[k] * f), out[3]);
    } else {
        s.kind.store(acc, 1, out);
    }
}

// En RVB (PhotoCraft #17880) et en niveaux de gris 32 bits (#28958), toute méthode lisse est bilinéaire
bool smoothIsBilinear(const PixelFormat& f) { return (f.mode == ColorMode::Rgb || f.mode == ColorMode::Grayscale) && f.sample == SampleType::F32; }

} // namespace

Resample freeTransformMethod(const TileBuffer& pixels, Resample method)
{
    const DocumentColor* c = pixels.color().get();
    return c && smoothIsBilinear(c->format) && method != Resample::Nearest ? Resample::Bilinear : method;
}

bool limitsTransformMethods(const Document& doc)
{
    if (!smoothIsBilinear(doc.color.format)) return false;
    const Layer* l = doc.activeLayer();
    return !l || !(l->text || l->shape || l->smart);
}

Resample offeredTransformMethod(const Document& doc, Resample method)
{
    const bool greyed = method == Resample::Bicubic || method == Resample::BicubicSmoother || method == Resample::BicubicSharper;
    return greyed && limitsTransformMethods(doc) ? Resample::Bilinear : method;
}

Resample freeTransformMaskMethod(const Document& doc, Resample method)
{
    return smoothIsBilinear(doc.color.format) && method != Resample::Nearest ? Resample::Bilinear : method;
}

Resample withoutVariants(Resample method)
{
    return method == Resample::Nearest || method == Resample::Bilinear ? method : Resample::Bicubic;
}

Resample drawnWith(Resample preference)
{
    const bool variant = preference == Resample::BicubicSmoother || preference == Resample::BicubicSharper || preference == Resample::BicubicAutomatic;
    return variant ? preference : withoutVariants(preference);
}

Layer transformedLayer(const Layer& source, const Affine& m, Resample method, const Rect& canvas)
{
    ProjectionOptions options;
    if (!canvas.empty()) options.source = options.canvas = canvas;
    return projectPixels(source, homographyOf(m), method, options);
}

namespace {

// Remplit le triangle (a, p, c) de buf (zone dst) : coordonnées source [0], [1], d'arrivée [2], [3]. Où la source
// rétrécit, chaque pixel moyenne des échantillons bilinéaires sur son étendue dans la source (un par pixel source, 8 au
// plus par axe) : les traits fins ne crénellent pas (règle de PhotoCraft, crates/algo/src/warp.rs).
// within : les pixels dont le centre vient de cette boîte seulement. rows : les rangées de dst à remplir, toutes si nul.
template <class S>
void fillTriangle(const S& s, Resample method, const Rect& dst, std::vector<typename S::T>& buf, const std::array<double, 4>& a,
                  const std::array<double, 4>& p, const std::array<double, 4>& c, const std::array<double, 4>* within = nullptr,
                  const std::pair<int, int>* rows = nullptr)
{
    using K = decltype(s.kind);
    using T = typename K::T;
    constexpr int n = K::n;
    const double den = (p[3] - c[3]) * (a[2] - c[2]) + (c[2] - p[2]) * (a[3] - c[3]);
    if (std::abs(den) < 1e-12) return;
    const int tx0 = std::max(dst.x, static_cast<int>(std::floor(std::min({a[2], p[2], c[2]})))),
              tx1 = std::min(dst.right() - 1, static_cast<int>(std::ceil(std::max({a[2], p[2], c[2]}))));
    const int ty0 = std::max(rows ? rows->first : dst.y, static_cast<int>(std::floor(std::min({a[3], p[3], c[3]})))),
              ty1 = std::min((rows ? rows->second : dst.bottom()) - 1, static_cast<int>(std::ceil(std::max({a[3], p[3], c[3]}))));
    if (tx0 > tx1 || ty0 > ty1) return;
    // Pas dans la source d'un pixel d'arrivée vers la droite (jx) et vers le bas (jy)
    constexpr double kMaxSamples = 8;
    const auto step = [&](double wa, double wp, std::array<double, 2>& j) {
        for (size_t k = 0; k < 2; ++k) j[k] = (wa * (a[k] - c[k]) + wp * (p[k] - c[k])) / den;
        const double l = std::hypot(j[0], j[1]);
        if (l > kMaxSamples) j = {j[0] * kMaxSamples / l, j[1] * kMaxSamples / l};
        return method == Resample::Nearest ? 1 : static_cast<int>(std::clamp(std::round(l), 1.0, kMaxSamples));
    };
    std::array<double, 2> jx{}, jy{};
    const int nx = step(p[3] - c[3], c[3] - a[3], jx), ny = step(c[2] - p[2], a[2] - c[2], jy);
    for (int y = ty0; y <= ty1; ++y)
        for (int x = tx0; x <= tx1; ++x) {
            const double px = x + 0.5, py = y + 0.5;
            const double l0 = ((p[3] - c[3]) * (px - c[2]) + (c[2] - p[2]) * (py - c[3])) / den;
            const double l1 = ((c[3] - a[3]) * (px - c[2]) + (a[2] - c[2]) * (py - c[3])) / den;
            const double l2 = 1 - l0 - l1;
            constexpr double e = -1e-9;
            if (l0 < e || l1 < e || l2 < e) continue;
            T* o = buf.data() + (static_cast<size_t>(y - dst.y) * static_cast<size_t>(dst.w) + static_cast<size_t>(x - dst.x)) * n;
            const double sx = l0 * a[0] + l1 * p[0] + l2 * c[0], sy = l0 * a[1] + l1 * p[1] + l2 * c[1];
            if (within && !(sx >= (*within)[0] && sy >= (*within)[1] && sx <= (*within)[2] && sy <= (*within)[3])) continue;
            if (nx * ny == 1) {
                sample(s, method, sx, sy, o);
                continue;
            }
            typename K::Sum acc[n] = {};
            for (int v = 0; v < ny; ++v)
                for (int u = 0; u < nx; ++u) {
                    const double f = (u + 0.5) / nx - 0.5, g = (v + 0.5) / ny - 0.5;
                    T one[n];
                    sample(s, Resample::Bilinear, sx + f * jx[0] + g * jy[0], sy + f * jx[1] + g * jy[1], one);
                    for (int k = 0; k < n; ++k) acc[k] += one[k];
                }
            for (int k = 0; k < n; ++k) o[k] = K::mean(acc[k], nx * ny);
        }
}

// Les sommets de forwardWarpedLayer
struct WarpGrid {
    std::vector<std::array<double, 4>> v; // source x, y, arrivée x, y
    int nx = 0, ny = 0;
    const std::array<double, 4>& at(int i, int j) const { return v[static_cast<size_t>(j) * static_cast<size_t>(nx + 1) + static_cast<size_t>(i)]; }
    // Où arrivent les carreaux qui peuvent lire content : un échantillon prend jusqu'à 12 pixels autour de lui
    std::array<double, 4> reach(const Rect& content) const
    {
        constexpr double kReads = 12;
        std::array<double, 4> out{1e300, 1e300, -1e300, -1e300};
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i) {
                const auto &p = at(i, j), &q = at(i + 1, j + 1);
                if (q[0] < content.x - kReads || q[1] < content.y - kReads || p[0] > content.right() + kReads || p[1] > content.bottom() + kReads) continue;
                for (const auto* c : {&p, &at(i + 1, j), &q, &at(i, j + 1)})
                    out = {std::min(out[0], (*c)[2]), std::min(out[1], (*c)[3]), std::max(out[2], (*c)[2]), std::max(out[3], (*c)[3])};
            }
        return out;
    }
};

WarpGrid warpGrid(const std::array<double, 4>& box, const std::function<std::pair<double, double>(double, double)>& f, double cell)
{
    // Grille des sommets : la boîte agrandie d'un pixel, assez fine pour suivre les courbes
    const double x0 = box[0] - 1, y0 = box[1] - 1, x1 = box[2] + 1, y1 = box[3] + 1;
    // Seule la variation du déplacement justifie de subdiviser davantage. Une simple
    // translation de toute la grille doit garder les mêmes triangles et le même lissage.
    const auto [anchorX, anchorY] = f(box[0], box[1]);
    const double tx = anchorX - box[0], ty = anchorY - box[1];
    double extent = 0;
    for (const auto& [cx, cy] : {std::pair{x0, y0}, std::pair{x1, y0}, std::pair{x1, y1}, std::pair{x0, y1}, std::pair{(x0 + x1) / 2, (y0 + y1) / 2}}) {
        const auto [px, py] = f(cx, cy);
        extent = std::max({extent, std::abs(px - cx - tx), std::abs(py - cy - ty)});
    }
    const auto count = [&](double len) { return static_cast<int>(std::clamp(std::ceil((len + extent) / std::max(cell, 1.0)), 4.0, 512.0)); };
    const int nx = count(x1 - x0), ny = count(y1 - y0);
    std::vector<std::array<double, 4>> v(static_cast<size_t>(nx + 1) * static_cast<size_t>(ny + 1));
    for (int j = 0; j <= ny; ++j)
        for (int i = 0; i <= nx; ++i) {
            const double sx = x0 + (x1 - x0) * i / nx, sy = y0 + (y1 - y0) * j / ny;
            auto [dx, dy] = f(sx, sy);
            if (!std::isfinite(dx) || !std::isfinite(dy)) dx = sx, dy = sy;
            v[static_cast<size_t>(j) * static_cast<size_t>(nx + 1) + static_cast<size_t>(i)] = {sx, sy, dx, dy};
        }
    return {std::move(v), nx, ny};
}

} // namespace

std::array<double, 4> forwardWarpReach(const Rect& content, std::array<double, 4> box, const std::function<std::pair<double, double>(double, double)>& f, double cell)
{
    if (content.empty() || !(box[2] > box[0]) || !(box[3] > box[1])) return {1e300, 1e300, -1e300, -1e300};
    return warpGrid(box, f, cell).reach(content);
}

Layer forwardWarpedLayer(const Layer& source, std::array<double, 4> box, const std::function<std::pair<double, double>(double, double)>& f,
                         Resample method, double cell, bool hard)
{
    Layer out = source;
    out.mask.reset();
    out.pixels.clear();
    out.x = out.y = 0;
    const Rect b = contentBounds(source);
    if (b.empty() || !(box[2] > box[0]) || !(box[3] > box[1])) return out;
    const WarpGrid grid = warpGrid(box, f, cell);
    const auto [ox0, oy0, ox1, oy1] = grid.reach(b);
    if (!(ox1 >= ox0) || !(oy1 >= oy0)) return out;
    // Un résultat que la mémoire ne tient pas s'arrête à 32 768 pixels de l'origine
    const auto cut = [&, x0 = ox0, y0 = oy0, x1 = ox1, y1 = oy1](double limit) {
        const auto low = [&](double v) { return static_cast<int>(std::floor(std::clamp(v, -limit, limit))); };
        const auto high = [&](double v) { return static_cast<int>(std::ceil(std::clamp(v, -limit, limit))); };
        return Rect{low(x0), low(y0), high(x1) - low(x0) + 1, high(y1) - low(y0) + 1};
    };
    Rect dst = cut(1 << 20);
    const DocumentColor* color = source.pixels.color().get();
    if (const double bytes = double(dst.w) * dst.h * (color ? color->format.pixelBytes() : 4); bytes > 1e9 && bytes > double(rasterBudget(measureMemory()))) dst = cut(1 << 15);
    if (dst.empty()) return out;
    withPixelKind(source.pixels, [&](auto kind) {
        using K = decltype(kind);
        std::vector<typename K::T> buf(static_cast<size_t>(dst.w) * static_cast<size_t>(dst.h) * K::n);
        const auto fillAll = [&](const auto& s, const std::array<double, 4>* within) {
            // Par bandes, chacune dans l'ordre des rangées : une rangée qui en recouvre une autre passe dessus
            const int bands = std::clamp(dst.h / 64, 1, 64);
            std::vector<std::pair<double, double>> spans; // les hauteurs que chaque rangée de carreaux atteint
            for (int j = 0; j < grid.ny; ++j) {
                std::pair<double, double> y{1e300, -1e300};
                for (int i = 0; i <= grid.nx; ++i)
                    for (const double v : {grid.at(i, j)[3], grid.at(i, j + 1)[3]}) y = {std::min(y.first, v), std::max(y.second, v)};
                spans.push_back(y);
            }
            parallelFor(static_cast<size_t>(bands), [&](size_t k) {
                const std::pair rows{dst.y + static_cast<int>(int64_t(dst.h) * int64_t(k) / bands), dst.y + static_cast<int>(int64_t(dst.h) * int64_t(k + 1) / bands)};
                const auto fill = [&](const std::array<double, 4>& a, const std::array<double, 4>& p, const std::array<double, 4>& c) { fillTriangle(s, method, dst, buf, a, p, c, within, &rows); };
                for (int j = 0; j < grid.ny; ++j) {
                    if (const auto& [low, high] = spans[static_cast<size_t>(j)]; high < rows.first - 1 || low > rows.second + 1) continue;
                    for (int i = 0; i < grid.nx; ++i) {
                        fill(grid.at(i, j), grid.at(i + 1, j), grid.at(i + 1, j + 1));
                        fill(grid.at(i, j), grid.at(i + 1, j + 1), grid.at(i, j + 1));
                    }
                }
            });
        };
        if (hard) fillAll(HeldSource<K>(kind, source, b, box), &box);
        else fillAll(Source<K>(kind, source, b), nullptr);
        kind.write(out.pixels, dst, buf.data());
    });
    out.pixels.pruneEmpty();
    return out;
}

Layer meshWarpedLayer(const Layer& source, const std::vector<std::array<double, 4>>& verts, const std::vector<std::array<int, 3>>& tris,
                      Resample method)
{
    Layer out = source;
    out.mask.reset();
    out.pixels.clear();
    out.x = out.y = 0;
    const Rect b = contentBounds(source);
    if (b.empty() || verts.empty() || tris.empty()) return out;
    double ox0 = 1e300, oy0 = 1e300, ox1 = -1e300, oy1 = -1e300;
    for (const auto& v : verts) {
        if (!std::isfinite(v[2]) || !std::isfinite(v[3])) return out;
        ox0 = std::min(ox0, v[2]), oy0 = std::min(oy0, v[3]), ox1 = std::max(ox1, v[2]), oy1 = std::max(oy1, v[3]);
    }
    constexpr double kLimit = 1 << 15;
    const Rect dst{static_cast<int>(std::floor(std::clamp(ox0, -kLimit, kLimit))), static_cast<int>(std::floor(std::clamp(oy0, -kLimit, kLimit))),
                   static_cast<int>(std::ceil(std::clamp(ox1, -kLimit, kLimit)) - std::floor(std::clamp(ox0, -kLimit, kLimit))) + 1,
                   static_cast<int>(std::ceil(std::clamp(oy1, -kLimit, kLimit)) - std::floor(std::clamp(oy0, -kLimit, kLimit))) + 1};
    if (dst.empty()) return out;
    withPixelKind(source.pixels, [&](auto kind) {
        using K = decltype(kind);
        const Source<K> s(kind, source, b);
        std::vector<typename K::T> buf(static_cast<size_t>(dst.w) * static_cast<size_t>(dst.h) * K::n);
        for (const auto& t : tris) {
            if (t[0] < 0 || t[1] < 0 || t[2] < 0 || std::max({t[0], t[1], t[2]}) >= static_cast<int>(verts.size())) continue;
            fillTriangle(s, method, dst, buf, verts[static_cast<size_t>(t[0])], verts[static_cast<size_t>(t[1])], verts[static_cast<size_t>(t[2])]);
        }
        kind.write(out.pixels, dst, buf.data());
    });
    out.pixels.pruneEmpty();
    return out;
}

Layer warpedLayer(const Layer& source, Rect dst, const std::function<std::pair<double, double>(double, double)>& inverse, Resample method)
{
    Layer out = source;
    out.mask.reset();
    out.pixels.clear();
    out.x = out.y = 0;
    const Rect b = contentBounds(source);
    if (b.empty() || dst.empty()) return out;
    withPixelKind(source.pixels, [&](auto kind) {
        using T = typename decltype(kind)::T;
        constexpr int n = decltype(kind)::n;
        const Source<decltype(kind)> s(kind, source, b);
        std::vector<T> band(static_cast<size_t>(dst.w) * kTile * n);
        for (int y0 = 0; y0 < dst.h; y0 += kTile) {
            const int rows = std::min(kTile, dst.h - y0);
            parallelFor(static_cast<size_t>(rows), [&](size_t row) {
                const int y = dst.y + y0 + static_cast<int>(row);
                T* o = band.data() + row * static_cast<size_t>(dst.w) * n;
                for (int i = 0; i < dst.w; ++i, o += n) {
                    const auto [sx, sy] = inverse(dst.x + i + 0.5, y + 0.5);
                    if (!std::isfinite(sx) || !std::isfinite(sy)) {
                        std::fill_n(o, n, T{});
                        continue;
                    }
                    sample(s, method, sx, sy, o);
                }
            });
            kind.write(out.pixels, {dst.x, dst.y + y0, dst.w, rows}, band.data());
        }
    });
    out.pixels.pruneEmpty();
    return out;
}

Mask transformedMask(const Mask& mask, const Affine& m, Resample method, int width, int height)
{
    if (mask.empty() || width <= 0 || height <= 0) return {};
    // Le masque passe par un calque blanc dont il est l'alpha
    const Rect b = mask.bounds();
    Layer l;
    std::vector<uint8_t> row(static_cast<size_t>(b.w)), px(static_cast<size_t>(b.w) * 4);
    for (int y = 0; y < b.h; ++y) {
        mask.readRow(b.y + y, b.x, b.w, row.data());
        for (int x = 0; x < b.w; ++x) std::fill_n(px.data() + static_cast<size_t>(x) * 4, 4, row[static_cast<size_t>(x)]);
        l.pixels.writeRect({b.x, b.y + y, b.w, 1}, px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
    }
    const Layer t = transformedLayer(l, m, method);
    std::vector<uint8_t> out(static_cast<size_t>(width) * height);
    std::vector<uint8_t> line(static_cast<size_t>(width) * 4);
    for (int y = 0; y < height; ++y) {
        t.pixels.readRect({-t.x, y - t.y, width, 1}, line.data(), static_cast<std::ptrdiff_t>(width) * 4);
        for (int x = 0; x < width; ++x) out[static_cast<size_t>(y) * width + x] = line[static_cast<size_t>(x) * 4 + 3];
    }
    return Mask::fromBytes(width, height, out.data(), width);
}

void transformMask(LayerMask& mask, const Affine& m, Resample method, const Rect& canvas)
{
    setMaskFromLayer(mask, transformedLayer(maskAsLayer(mask), m, method, canvas));
}

Layer maskPartAsLayer(const LayerMask& mask, const Mask& selection)
{
    const Layer diff = maskAsLayer(mask);
    Layer part;
    const Rect b = selection.bounds().intersected(diff.bounds());
    if (b.empty()) return part;
    if (diff.pixels.color()) {
        part = diff;
        part.pixels.clip(b.translated(-diff.x, -diff.y));
        settle(part.pixels, &diff.pixels, *diff.pixels.color()); // clip écrit l'image : les valeurs reviennent de diff
        mapNativeRows(part.pixels, *diff.pixels.color(), b.translated(-diff.x, -diff.y), [&](float* px, int n, int x, int y) {
            std::vector<uint8_t> s(static_cast<size_t>(n));
            selection.readRow(y + diff.y, x + diff.x, n, s.data());
            for (int i = 0; i < n; ++i) px[i * 2 + 1] *= static_cast<float>(s[static_cast<size_t>(i)]) / 255.f;
            return true;
        });
        part.pixels.pruneEmpty();
        return part;
    }
    std::vector<uint8_t> px(static_cast<size_t>(b.w) * b.h * 4);
    diff.pixels.readRect(b.translated(-diff.x, -diff.y), px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
    maskPixels(px.data(), b, static_cast<std::ptrdiff_t>(b.w) * 4, selection);
    part.pixels.writeRect(b, px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
    part.pixels.pruneEmpty();
    return part;
}

void transformMaskPart(LayerMask& mask, const Mask& selection, const Affine& m, Resample method)
{
    if (selection.empty()) transformMask(mask, m, method);
    else moveMaskPart(mask, selection, [&](const Layer& l) { return transformedLayer(l, m, method); });
}

void moveMaskPart(LayerMask& mask, const Mask& selection, const std::function<Layer(const Layer&)>& map)
{
    if (selection.empty()) {
        setMaskFromLayer(mask, map(maskAsLayer(mask)));
        return;
    }
    Layer lifted;
    static_cast<Plane&>(lifted) = selectedPixels(mask, selection, selection.bounds());
    Layer rest = maskAsLayer(mask);
    clearPixels(rest, selection.bounds().intersected(rest.bounds()), selection);
    setMaskFromLayer(mask, rest);
    compositeOver(mask, map(lifted));
    mask.pixels.pruneEmpty();
    mask.pixels.packGray();
}

void compositeOver(Plane& dest, const Plane& source)
{
    const Rect b = source.bounds();
    if (b.empty()) return;
    if (const std::shared_ptr<const DocumentColor> c = dest.pixels.color()) {
        // Sur les couches mêmes du document ; ce que rien ne recouvre garde ses valeurs
        const auto n = static_cast<size_t>(c->format.channels());
        std::vector<float> s(static_cast<size_t>(b.w) * kTile * n), d(s.size());
        for (int y = b.y; y < b.bottom(); y += kTile) {
            const Rect band{b.x, y, b.w, std::min(kTile, b.bottom() - y)};
            readNative(source.pixels, *c, band.translated(-source.x, -source.y), s.data());
            readNative(dest.pixels, *c, band.translated(-dest.x, -dest.y), d.data());
            const size_t count = static_cast<size_t>(band.w) * static_cast<size_t>(band.h) * n;
            for (size_t i = 0; i < count; i += n) {
                const float a = s[i + n - 1];
                if (!(a > 0)) continue;
                const float under = d[i + n - 1] * (1 - a), all = a + under;
                for (size_t k = i; k < i + n - 1; ++k) d[k] = a >= 1 ? s[k] : (s[k] * a + d[k] * under) / all;
                d[i + n - 1] = all;
            }
            writeNative(dest.pixels, *c, band.translated(-dest.x, -dest.y), d.data());
        }
        dest.pixels.pruneEmpty();
        return;
    }
    std::vector<uint8_t> s(static_cast<size_t>(b.w) * 4), d(static_cast<size_t>(b.w) * 4);
    for (int y = b.y; y < b.bottom(); ++y) {
        source.pixels.readRect({b.x - source.x, y - source.y, b.w, 1}, s.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
        bool any = false;
        for (size_t i = 3; i < s.size() && !any; i += 4) any = s[i] != 0;
        if (!any) continue;
        dest.pixels.readRect({b.x - dest.x, y - dest.y, b.w, 1}, d.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
        for (size_t i = 0; i < d.size(); i += 4) {
            const uint32_t inv = 255u - s[i + 3];
            for (int k = 0; k < 4; ++k) d[i + k] = static_cast<uint8_t>(s[i + k] + (d[i + k] * inv + 127) / 255);
        }
        dest.pixels.writeRect({b.x - dest.x, y - dest.y, b.w, 1}, d.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
    }
}

// En 32 bits, une rotation bicubique garde chaque couleur entre celles des quatre pixels de la source autour de l'échantillon :
// rien n'y borne le dépassement du noyau à l'écriture, et un bord vif sortirait négatif ou plus clair que ses deux côtés
// (PhotoCraft #17681). Un pixel transparent de la source ne compte pas.
static void holdFloatTones(const Layer& before, Layer& after, const Affine& m)
{
    const std::shared_ptr<const DocumentColor> c = after.pixels.color();
    if (!c || c->format.sample != SampleType::F32 || !before.hasPixels()) return;
    const int n = c->format.channels();
    const Affine back = m.inverted();
    const Rect all = before.bounds();
    const auto pixel = [n](std::vector<float>& px, const Rect& r, int x, int y) {
        return px.data() + (static_cast<size_t>(y - r.y) * static_cast<size_t>(r.w) + static_cast<size_t>(x - r.x)) * static_cast<size_t>(n);
    };
    const auto room = [n](const Rect& r) { return static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * static_cast<size_t>(n); };
    const Rect whole = after.bounds();
    std::vector<float> from, to;
    for (int top = whole.y; top < whole.bottom(); top += kTile)
        for (int left = whole.x; left < whole.right(); left += kTile) {
            const Rect area = Rect{left, top, kTile, kTile}.intersected(whole);
            const Rect foot = mappedBounds(area, back), wide = Rect{foot.x - 2, foot.y - 2, foot.w + 4, foot.h + 4}.intersected(all);
            if (wide.empty()) continue;
            from.resize(room(wide));
            to.resize(room(area));
            readNative(before.pixels, *c, wide.translated(-before.x, -before.y), from.data());
            readNative(after.pixels, *c, area.translated(-after.x, -after.y), to.data());
            bool changed = false;
            for (int y = area.y; y < area.bottom(); ++y)
                for (int x = area.x; x < area.right(); ++x) {
                    float* o = pixel(to, area, x, y);
                    if (o[n - 1] <= 0) continue;
                    const double u = back.a * (x + 0.5) + back.c * (y + 0.5) + back.tx, v = back.b * (x + 0.5) + back.d * (y + 0.5) + back.ty;
                    const int ix = static_cast<int>(std::floor(u - 0.5)), iy = static_cast<int>(std::floor(v - 0.5));
                    const float* near[4];
                    int count = 0;
                    for (const auto& [sx, sy] : {std::pair{ix, iy}, {ix + 1, iy}, {ix, iy + 1}, {ix + 1, iy + 1}})
                        if (wide.contains(sx, sy))
                            if (const float* s = pixel(from, wide, sx, sy); s[n - 1] > 0) near[count++] = s;
                    if (!count) continue;
                    for (int k = 0; k + 1 < n; ++k) {
                        float lo = near[0][k], hi = lo;
                        for (int i = 1; i < count; ++i) lo = std::min(lo, near[i][k]), hi = std::max(hi, near[i][k]);
                        const float held = o[k] < lo ? lo : o[k] > hi ? hi : o[k];
                        changed = changed || held != o[k];
                        o[k] = held;
                    }
                }
            if (changed) writeNative(after.pixels, *c, area.translated(-after.x, -after.y), to.data());
        }
}

void rotateDocument(Document& doc, double degrees, Resample method, bool flush)
{
    doc.color.indices.reset(); // Couleurs indexées : les pixels changent de place
    const double r = degrees * 3.14159265358979323846 / 180, cs = std::cos(r), sn = std::sin(r);
    const double cx = doc.width() / 2.0, cy = doc.height() / 2.0;
    // Rotation autour du centre du document (y vers le bas : angle positif = sens horaire)
    Affine m{cs, sn, -sn, cs, 0, 0};
    m = Affine::translation(cx, cy) * m * Affine::translation(-cx, -cy);
    if (flush) {
        const double w = doc.width() * std::abs(cs) + doc.height() * std::abs(sn), h = doc.width() * std::abs(sn) + doc.height() * std::abs(cs);
        m = Affine::translation(w / 2 - cx, h / 2 - cy) * m;
    }
    const Rect b = mappedBounds(doc.bounds(), m); // aux angles droits, la marge d'arrondi de mappedBounds garde la taille exacte
    m = Affine::translation(-b.x, -b.y) * m;
    std::vector<Layer> layers = doc.layers();
    for (Layer& l : layers) {
        std::optional<LayerMask> mask = std::move(l.mask);
        l.fillRendering.reset();
        turnGradients(l, m.a, m.b, m.c, m.d);
        mapFilterMask(l, [&](LayerMask& one) { transformMask(one, m, method); });
        if (!transformSmartObject(l, homographyOf(m))) { // un objet dynamique : depuis son contenu
            Layer turned = transformedLayer(l, m, method);
            if (method != Resample::Nearest && method != Resample::Bilinear) holdFloatTones(l, turned, m);
            l = std::move(turned);
        }
        if (mask) mask->each([&](LayerMask& one) { transformMask(one, m, method); });
        l.mask = std::move(mask);
    }
    mapVideoFrames(layers, doc.color, [&](Plane& p) {
        Layer l;
        static_cast<Plane&>(l) = std::move(p);
        p = static_cast<Plane&&>(transformedLayer(l, m, method));
    });
    turnDepthLinks(doc, layers, [&](LayerMask& one) { transformMask(one, m, method); });
    for (AlphaChannel& c : doc.channels) transformMask(c.plane, m, method);
    Mask selection;
    if (doc.hasSelection()) selection = transformedMask(doc.selection(), m, Resample::Bilinear, b.w, b.h);
    doc.setSize(b.w, b.h);
    doc.restore(std::move(layers), doc.activeOrNone(), std::move(selection));
    mapDocumentPoints(doc, [&](double x, double y) { return std::pair{m.a * x + m.c * y + m.tx, m.b * x + m.d * y + m.ty}; });
}

void transformVectorMask(Layer& layer, const Affine& m)
{
    layer.fillRendering.reset(); // le remplissage transformé se recalcule (PhotoCraft)
    if (!layer.vmask || !layer.vmask->linked) return;
    mapVectorMask(*layer.vmask, [&](double x, double y) { return std::pair{m.a * x + m.c * y + m.tx, m.b * x + m.d * y + m.ty}; });
}

void transformText(Layer& layer, const Affine& m)
{
    if (!layer.text) return;
    TextContent t = *layer.text;
    t.transform({m.a, m.b, m.c, m.d, m.tx, m.ty});
    layer.text = std::make_shared<const TextContent>(std::move(t));
}

} // namespace img

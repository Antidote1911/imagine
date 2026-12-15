#include "transform.h"

#include "smartobject.h"

#include "fill.h"
#include "layermask.h"
#include "parallel.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace img {

bool Affine::invertible() const
{
    return std::fabs(determinant()) > 1e-12 && std::isfinite(determinant());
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

// Image source contiguë (RGBA prémultiplié), transparente hors de ses bords.
struct Source {
    int x = 0, y = 0, w = 0, h = 0; // position dans le document
    std::vector<uint8_t> px;
    bool clampEdges = false; // hors des bords : le pixel du bord (règle de PhotoCraft), sinon transparent
    const uint8_t* at(int i, int j) const
    {
        static const uint8_t none[4] = {0, 0, 0, 0};
        if (clampEdges && w > 0 && h > 0) {
            i = std::clamp(i, 0, w - 1);
            j = std::clamp(j, 0, h - 1);
        }
        if (i < 0 || j < 0 || i >= w || j >= h) return none;
        return px.data() + (static_cast<size_t>(j) * w + i) * 4;
    }
};

float cubic(float t)
{
    t = std::fabs(t);
    if (t < 1) return (1.5f * t - 2.5f) * t * t + 1;
    if (t < 2) return ((-0.5f * t + 2.5f) * t - 4) * t + 2;
    return 0;
}

// Échantillon au point (sx, sy) de l'image source, en coordonnées de pixels (centre du pixel i : i + 0,5).
void sample(const Source& s, Resample method, double sx, double sy, uint8_t out[4])
{
    const double fx = sx - s.x - 0.5, fy = sy - s.y - 0.5;
    if (method == Resample::Nearest) {
        const uint8_t* p = s.at(static_cast<int>(std::floor(fx + 0.5)), static_cast<int>(std::floor(fy + 0.5)));
        std::copy(p, p + 4, out);
        return;
    }
    const int ix = static_cast<int>(std::floor(fx)), iy = static_cast<int>(std::floor(fy));
    const float tx = static_cast<float>(fx - ix), ty = static_cast<float>(fy - iy);
    float acc[4] = {0, 0, 0, 0};
    if (method == Resample::Bilinear) {
        const float wx[2] = {1 - tx, tx}, wy[2] = {1 - ty, ty};
        for (int j = 0; j < 2; ++j)
            for (int i = 0; i < 2; ++i) {
                const uint8_t* p = s.at(ix + i, iy + j);
                const float w = wx[i] * wy[j];
                for (int k = 0; k < 4; ++k) acc[k] += w * p[k];
            }
    } else {
        float wx[4], wy[4];
        for (int i = 0; i < 4; ++i) {
            wx[i] = cubic(tx - static_cast<float>(i - 1));
            wy[i] = cubic(ty - static_cast<float>(i - 1));
        }
        for (int j = 0; j < 4; ++j)
            for (int i = 0; i < 4; ++i) {
                const uint8_t* p = s.at(ix + i - 1, iy + j - 1);
                const float w = wx[i] * wy[j];
                for (int k = 0; k < 4; ++k) acc[k] += w * p[k];
            }
    }
    const auto toByte = [](float v) { return static_cast<uint8_t>(std::clamp(v + 0.5f, 0.0f, 255.0f)); };
    out[3] = toByte(acc[3]);
    for (int k = 0; k < 3; ++k) out[k] = std::min(toByte(acc[k]), out[3]); // une couleur ne dépasse pas l'alpha
}

// Réduction forte : la source est d'abord ramenée à une taille proche de l'arrivée, sinon l'échantillonnage
// sauterait des pixels (moirage). Renvoie la transformation qui reste à appliquer.
Affine prescale(Source& s, const Affine& m, Resample method)
{
    if (method == Resample::Nearest) return m;
    const double scaleX = std::hypot(m.a, m.b), scaleY = std::hypot(m.c, m.d);
    const int fx = scaleX < 0.5 ? static_cast<int>(std::floor(1 / scaleX)) : 1;
    const int fy = scaleY < 0.5 ? static_cast<int>(std::floor(1 / scaleY)) : 1;
    if (fx == 1 && fy == 1) return m;
    // Moyenne de blocs de fx × fy pixels
    const int w = (s.w + fx - 1) / fx, h = (s.h + fy - 1) / fy;
    std::vector<uint8_t> px(static_cast<size_t>(w) * h * 4);
    parallelFor(static_cast<size_t>(h), [&](size_t row) {
        const int j = static_cast<int>(row);
        for (int i = 0; i < w; ++i) {
            uint32_t acc[4] = {0, 0, 0, 0};
            for (int v = 0; v < fy; ++v)
                for (int u = 0; u < fx; ++u) {
                    const uint8_t* p = s.at(i * fx + u, j * fy + v);
                    for (int k = 0; k < 4; ++k) acc[k] += p[k];
                }
            uint8_t* o = px.data() + (static_cast<size_t>(j) * w + i) * 4;
            const uint32_t n = static_cast<uint32_t>(fx * fy);
            for (int k = 0; k < 4; ++k) o[k] = static_cast<uint8_t>((acc[k] + n / 2) / n);
        }
    });
    // Le pixel (i, j) réduit couvre [x + i fx, x + (i + 1) fx] : r ramène les coordonnées réduites à l'origine
    const Affine r{static_cast<double>(fx), 0, 0, static_cast<double>(fy), static_cast<double>(s.x), static_cast<double>(s.y)};
    s.px = std::move(px);
    s.w = w, s.h = h, s.x = 0, s.y = 0;
    return m * r;
}

} // namespace

Layer transformedLayer(const Layer& source, const Affine& m, Resample method)
{
    Layer out = source;
    out.mask.reset(); // le masque se transforme à part (transformMask)
    out.pixels.clear();
    out.x = out.y = 0;
    const Rect b = contentBounds(source);
    if (b.empty() || !m.invertible()) return out;

    Source s;
    s.x = b.x, s.y = b.y, s.w = b.w, s.h = b.h;
    s.px.resize(static_cast<size_t>(b.w) * b.h * 4);
    source.pixels.readRect(b.translated(-source.x, -source.y), s.px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
    const Affine fit = prescale(s, m, method);
    const Affine inv = fit.inverted();
    // Bilinéaire et bicubique (règle de PhotoCraft) : les échantillons hors de la source répètent son bord, et le bord
    // est adouci par la couverture du pixel d'arrivée (son étendue dans la source : footU × footV), si bien que rien
    // ne déborde du quadrilatère transformé
    const bool smooth = method != Resample::Nearest;
    s.clampEdges = smooth;
    const auto extent = [](double e) { return std::isfinite(e) && e > 1e-12 ? e : 1.0; };
    const double footU = extent(std::abs(inv.a) + std::abs(inv.c)), footV = extent(std::abs(inv.b) + std::abs(inv.d));

    // Zone d'arrivée, élargie d'un pixel pour le bord adouci
    Rect dst = mappedBounds({s.x, s.y, s.w, s.h}, fit);
    if (smooth) dst = {dst.x - 1, dst.y - 1, dst.w + 2, dst.h + 2};
    // Bandes de la hauteur d'une tuile : la mémoire reste bornée pour les très grandes images
    std::vector<uint8_t> band(static_cast<size_t>(dst.w) * kTile * 4);
    for (int y0 = 0; y0 < dst.h; y0 += kTile) {
        const int rows = std::min(kTile, dst.h - y0);
        parallelFor(static_cast<size_t>(rows), [&](size_t row) {
            const int y = dst.y + y0 + static_cast<int>(row);
            uint8_t* o = band.data() + row * static_cast<size_t>(dst.w) * 4;
            for (int i = 0; i < dst.w; ++i, o += 4) {
                const double cx = dst.x + i + 0.5, cy = y + 0.5;
                const double sx = inv.a * cx + inv.c * cy + inv.tx, sy = inv.b * cx + inv.d * cy + inv.ty;
                if (smooth) {
                    const double cu = std::clamp(std::min(sx - s.x, s.x + s.w - sx) / footU + 0.5, 0.0, 1.0);
                    const double cv = std::clamp(std::min(sy - s.y, s.y + s.h - sy) / footV + 0.5, 0.0, 1.0);
                    const double c = cu * cv;
                    if (c <= 0) {
                        std::fill(o, o + 4, uint8_t(0));
                        continue;
                    }
                    sample(s, method, sx, sy, o);
                    if (c < 1)
                        for (int k = 0; k < 4; ++k) o[k] = static_cast<uint8_t>(o[k] * c + 0.5);
                    continue;
                }
                sample(s, method, sx, sy, o);
            }
        });
        out.pixels.writeRect({dst.x, dst.y + y0, dst.w, rows}, band.data(), static_cast<std::ptrdiff_t>(dst.w) * 4);
    }
    out.pixels.pruneEmpty();
    return out;
}

namespace {

// Remplit le triangle (a, p, c) de buf (zone dst) : coordonnées source [0], [1], d'arrivée [2], [3]
void fillTriangle(const Source& s, Resample method, const Rect& dst, std::vector<uint8_t>& buf, const std::array<double, 4>& a,
                  const std::array<double, 4>& p, const std::array<double, 4>& c)
{
    const double den = (p[3] - c[3]) * (a[2] - c[2]) + (c[2] - p[2]) * (a[3] - c[3]);
    if (std::abs(den) < 1e-12) return;
    const int tx0 = std::max(dst.x, static_cast<int>(std::floor(std::min({a[2], p[2], c[2]})))),
              tx1 = std::min(dst.right() - 1, static_cast<int>(std::ceil(std::max({a[2], p[2], c[2]}))));
    const int ty0 = std::max(dst.y, static_cast<int>(std::floor(std::min({a[3], p[3], c[3]})))),
              ty1 = std::min(dst.bottom() - 1, static_cast<int>(std::ceil(std::max({a[3], p[3], c[3]}))));
    for (int y = ty0; y <= ty1; ++y)
        for (int x = tx0; x <= tx1; ++x) {
            const double px = x + 0.5, py = y + 0.5;
            const double l0 = ((p[3] - c[3]) * (px - c[2]) + (c[2] - p[2]) * (py - c[3])) / den;
            const double l1 = ((c[3] - a[3]) * (px - c[2]) + (a[2] - c[2]) * (py - c[3])) / den;
            const double l2 = 1 - l0 - l1;
            constexpr double e = -1e-9;
            if (l0 < e || l1 < e || l2 < e) continue;
            uint8_t* o = buf.data() + (static_cast<size_t>(y - dst.y) * static_cast<size_t>(dst.w) + static_cast<size_t>(x - dst.x)) * 4;
            sample(s, method, l0 * a[0] + l1 * p[0] + l2 * c[0], l0 * a[1] + l1 * p[1] + l2 * c[1], o);
        }
}

} // namespace

Layer forwardWarpedLayer(const Layer& source, std::array<double, 4> box, const std::function<std::pair<double, double>(double, double)>& f,
                         Resample method, double cell)
{
    Layer out = source;
    out.mask.reset();
    out.pixels.clear();
    out.x = out.y = 0;
    const Rect b = contentBounds(source);
    if (b.empty() || !(box[2] > box[0]) || !(box[3] > box[1])) return out;
    Source s;
    s.x = b.x, s.y = b.y, s.w = b.w, s.h = b.h;
    s.px.resize(static_cast<size_t>(b.w) * b.h * 4);
    source.pixels.readRect(b.translated(-source.x, -source.y), s.px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
    // Grille des sommets : la boîte agrandie d'un pixel, assez fine pour suivre les courbes
    const double x0 = box[0] - 1, y0 = box[1] - 1, x1 = box[2] + 1, y1 = box[3] + 1;
    double extent = 0;
    for (const auto& [cx, cy] : {std::pair{x0, y0}, std::pair{x1, y0}, std::pair{x1, y1}, std::pair{x0, y1}, std::pair{(x0 + x1) / 2, (y0 + y1) / 2}}) {
        const auto [px, py] = f(cx, cy);
        extent = std::max({extent, std::abs(px - cx), std::abs(py - cy)});
    }
    const auto count = [&](double len) { return std::clamp(static_cast<int>(std::ceil((len + extent) / std::max(cell, 1.0))), 4, 512); };
    const int nx = count(x1 - x0), ny = count(y1 - y0);
    std::vector<std::array<double, 4>> v(static_cast<size_t>(nx + 1) * static_cast<size_t>(ny + 1)); // source x, y, arrivée x, y
    double ox0 = 1e300, oy0 = 1e300, ox1 = -1e300, oy1 = -1e300;
    for (int j = 0; j <= ny; ++j)
        for (int i = 0; i <= nx; ++i) {
            const double sx = x0 + (x1 - x0) * i / nx, sy = y0 + (y1 - y0) * j / ny;
            auto [dx, dy] = f(sx, sy);
            if (!std::isfinite(dx) || !std::isfinite(dy)) dx = sx, dy = sy;
            v[static_cast<size_t>(j) * static_cast<size_t>(nx + 1) + static_cast<size_t>(i)] = {sx, sy, dx, dy};
            ox0 = std::min(ox0, dx), oy0 = std::min(oy0, dy), ox1 = std::max(ox1, dx), oy1 = std::max(oy1, dy);
        }
    constexpr double kLimit = 1 << 15;
    const Rect dst{static_cast<int>(std::floor(std::clamp(ox0, -kLimit, kLimit))), static_cast<int>(std::floor(std::clamp(oy0, -kLimit, kLimit))),
                   static_cast<int>(std::ceil(std::clamp(ox1, -kLimit, kLimit)) - std::floor(std::clamp(ox0, -kLimit, kLimit))) + 1,
                   static_cast<int>(std::ceil(std::clamp(oy1, -kLimit, kLimit)) - std::floor(std::clamp(oy0, -kLimit, kLimit))) + 1};
    if (dst.empty()) return out;
    std::vector<uint8_t> buf(static_cast<size_t>(dst.w) * static_cast<size_t>(dst.h) * 4, 0);
    const auto fill = [&](const std::array<double, 4>& a, const std::array<double, 4>& p, const std::array<double, 4>& c) { fillTriangle(s, method, dst, buf, a, p, c); };
    // Rangée par rangée, dans l'ordre : une rangée qui en recouvre une autre passe dessus
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            const auto at = [&](int ii, int jj) -> const std::array<double, 4>& { return v[static_cast<size_t>(jj) * static_cast<size_t>(nx + 1) + static_cast<size_t>(ii)]; };
            fill(at(i, j), at(i + 1, j), at(i + 1, j + 1));
            fill(at(i, j), at(i + 1, j + 1), at(i, j + 1));
        }
    out.pixels.writeRect(dst, buf.data(), static_cast<std::ptrdiff_t>(dst.w) * 4);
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
    Source s;
    s.x = b.x, s.y = b.y, s.w = b.w, s.h = b.h;
    s.px.resize(static_cast<size_t>(b.w) * b.h * 4);
    source.pixels.readRect(b.translated(-source.x, -source.y), s.px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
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
    std::vector<uint8_t> buf(static_cast<size_t>(dst.w) * static_cast<size_t>(dst.h) * 4, 0);
    for (const auto& t : tris) {
        if (t[0] < 0 || t[1] < 0 || t[2] < 0 || std::max({t[0], t[1], t[2]}) >= static_cast<int>(verts.size())) continue;
        fillTriangle(s, method, dst, buf, verts[static_cast<size_t>(t[0])], verts[static_cast<size_t>(t[1])], verts[static_cast<size_t>(t[2])]);
    }
    out.pixels.writeRect(dst, buf.data(), static_cast<std::ptrdiff_t>(dst.w) * 4);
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
    Source s;
    s.x = b.x, s.y = b.y, s.w = b.w, s.h = b.h;
    s.px.resize(static_cast<size_t>(b.w) * b.h * 4);
    source.pixels.readRect(b.translated(-source.x, -source.y), s.px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
    std::vector<uint8_t> band(static_cast<size_t>(dst.w) * kTile * 4);
    for (int y0 = 0; y0 < dst.h; y0 += kTile) {
        const int rows = std::min(kTile, dst.h - y0);
        parallelFor(static_cast<size_t>(rows), [&](size_t row) {
            const int y = dst.y + y0 + static_cast<int>(row);
            uint8_t* o = band.data() + row * static_cast<size_t>(dst.w) * 4;
            for (int i = 0; i < dst.w; ++i, o += 4) {
                const auto [sx, sy] = inverse(dst.x + i + 0.5, y + 0.5);
                if (!std::isfinite(sx) || !std::isfinite(sy)) {
                    std::fill_n(o, 4, uint8_t{0});
                    continue;
                }
                sample(s, method, sx, sy, o);
            }
        });
        out.pixels.writeRect({dst.x, dst.y + y0, dst.w, rows}, band.data(), static_cast<std::ptrdiff_t>(dst.w) * 4);
    }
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

void transformMask(LayerMask& mask, const Affine& m, Resample method)
{
    setMaskFromLayer(mask, transformedLayer(maskAsLayer(mask), m, method));
}

Layer maskPartAsLayer(const LayerMask& mask, const Mask& selection)
{
    const Layer diff = maskAsLayer(mask);
    Layer part;
    const Rect b = selection.bounds().intersected(diff.bounds());
    if (b.empty()) return part;
    std::vector<uint8_t> px(static_cast<size_t>(b.w) * b.h * 4);
    diff.pixels.readRect(b.translated(-diff.x, -diff.y), px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
    maskPixels(px.data(), b, static_cast<std::ptrdiff_t>(b.w) * 4, selection);
    part.pixels.writeRect(b, px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
    part.pixels.pruneEmpty();
    return part;
}

void transformMaskPart(LayerMask& mask, const Mask& selection, const Affine& m, Resample method)
{
    if (selection.empty()) {
        transformMask(mask, m, method);
        return;
    }
    Layer diff = maskAsLayer(mask);
    const Layer part = maskPartAsLayer(mask, selection);
    clearPixels(diff, selection.bounds().intersected(diff.bounds()), selection);
    compositeOver(diff, transformedLayer(part, m, method));
    diff.pixels.pruneEmpty();
    setMaskFromLayer(mask, diff);
}

void compositeOver(Layer& dest, const Layer& source)
{
    const Rect b = source.bounds();
    if (b.empty()) return;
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

void rotateDocument(Document& doc, double degrees, Resample method)
{
    const double r = degrees * 3.14159265358979323846 / 180, cs = std::cos(r), sn = std::sin(r);
    const double cx = doc.width() / 2.0, cy = doc.height() / 2.0;
    // Rotation autour du centre du document (y vers le bas : angle positif = sens horaire)
    Affine m{cs, sn, -sn, cs, 0, 0};
    m = Affine::translation(cx, cy) * m * Affine::translation(-cx, -cy);
    const Rect b = mappedBounds(doc.bounds(), m); // aux angles droits, la marge d'arrondi de mappedBounds garde la taille exacte
    m = Affine::translation(-b.x, -b.y) * m;
    std::vector<Layer> layers = doc.layers();
    for (Layer& l : layers) {
        std::optional<LayerMask> mask = std::move(l.mask);
        if (!transformSmartObject(l, homographyOf(m))) l = transformedLayer(l, m, method); // un objet dynamique : depuis son contenu
        if (mask) transformMask(*mask, m, method);
        l.mask = std::move(mask);
    }
    Mask selection;
    if (doc.hasSelection()) selection = transformedMask(doc.selection(), m, method == Resample::Nearest ? method : Resample::Bilinear, b.w, b.h);
    doc.setSize(b.w, b.h);
    doc.restore(std::move(layers), doc.active(), std::move(selection));
    mapDocumentPoints(doc, [&](double x, double y) { return std::pair{m.a * x + m.c * y + m.tx, m.b * x + m.d * y + m.ty}; });
}

void transformVectorMask(Layer& layer, const Affine& m)
{
    if (!layer.vmask || !layer.vmask->linked) return;
    mapPath(layer.vmask->path, [&](double x, double y) { return std::pair{m.a * x + m.c * y + m.tx, m.b * x + m.d * y + m.ty}; });
}

void transformText(Layer& layer, const Affine& m)
{
    if (!layer.text) return;
    TextContent t = *layer.text;
    t.transform({m.a, m.b, m.c, m.d, m.tx, m.ty});
    layer.text = std::make_shared<const TextContent>(std::move(t));
}

} // namespace img

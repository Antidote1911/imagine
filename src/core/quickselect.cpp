#include "quickselect.h"

#include "maxflow.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace img {

namespace {

// Constantes ajustées par PhotoCraft sur les masques de Photoshop
constexpr float kArea = 0.004079f, kDist = 0.002651f, kPow = 0.98885f;
constexpr float kFloor = 0.018847f, kSigma = 0.048450f, kK = 1.98549f;
constexpr float kGrow = 1.69371f, kGrowFrac = 0.103003f;
constexpr size_t kDirectPx = 300000;
constexpr float kBand = 3.0f;
constexpr float kClickMargin = 1.0f;
constexpr float kTransparent = -2.0f; // un pixel transparent : une couleur loin de toutes, donc un bord

enum : uint8_t { kFree = 0, kHardFg = 1, kHardBg = 2 };

struct RgbImage {
    int w = 0, h = 0;
    std::vector<std::array<float, 3>> px;
};

float d2(const std::array<float, 3>& a, const std::array<float, 3>& b)
{
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return x * x + y * y + z * z;
}

RgbImage downsample(const RgbImage& in, int step)
{
    RgbImage out{(in.w + step - 1) / step, (in.h + step - 1) / step, {}};
    out.px.resize(static_cast<size_t>(out.w) * out.h);
    for (int oy = 0; oy < out.h; ++oy)
        for (int ox = 0; ox < out.w; ++ox) {
            std::array<float, 3> acc{};
            float n = 0;
            for (int y = oy * step; y < std::min((oy + 1) * step, in.h); ++y)
                for (int x = ox * step; x < std::min((ox + 1) * step, in.w); ++x) {
                    const auto& p = in.px[static_cast<size_t>(y) * in.w + x];
                    for (int c = 0; c < 3; ++c) acc[static_cast<size_t>(c)] += p[static_cast<size_t>(c)];
                    n += 1;
                }
            for (float& v : acc) v /= n;
            out.px[static_cast<size_t>(oy) * out.w + ox] = acc;
        }
    return out;
}

// Les pixels coupés : la couleur, la transparence lue comme une couleur lointaine ; réduits d'un facteur step
RgbImage cutImage(const QuickSampler& sampler, Rect r, int step, bool layerAlpha)
{
    std::vector<std::array<float, 4>> rgba;
    sampler(r, rgba);
    RgbImage full{r.w, r.h, std::vector<std::array<float, 3>>(static_cast<size_t>(r.w) * r.h)};
    for (size_t i = 0; i < full.px.size() && i < rgba.size(); ++i) {
        const float a = std::isfinite(rgba[i][3]) ? std::clamp(rgba[i][3], 0.0f, 1.0f) : 0.0f;
        for (size_t c = 0; c < 3; ++c) full.px[i][c] = std::clamp(rgba[i][c], 0.0f, 1.0f) * a + (layerAlpha ? kTransparent : 0.5f) * (1 - a);
    }
    return step > 1 ? downsample(full, step) : full;
}

// Coupe minimale sur la grille à 8 voisins : seuls les pixels libres sont des nœuds
std::vector<bool> gridCut(const RgbImage& img, const std::vector<float>& costFg, const std::vector<uint8_t>& fixed, float scale)
{
    const int w = img.w, h = img.h;
    const size_t n = static_cast<size_t>(w) * h;
    std::vector<uint32_t> idx(n, UINT32_MAX);
    uint32_t count = 0;
    for (size_t i = 0; i < n; ++i)
        if (fixed[i] == kFree) idx[i] = count++;
    std::vector<bool> out(n);
    for (size_t i = 0; i < n; ++i) out[i] = fixed[i] == kHardFg;
    if (count == 0) return out;
    MaxFlowGraph g(count, static_cast<size_t>(count) * 4);
    for (size_t i = 0; i < n; ++i)
        if (idx[i] != UINT32_MAX) g.addTerminal(idx[i], 0, costFg[i]);
    const auto weight = [scale](float dd) { return scale * (kFloor + 1.0f / (1.0f + std::pow(std::sqrt(dd) / kSigma, kK))); };
    const auto fixedLink = [&g](uint32_t node, uint8_t f, float wt) {
        if (f == kHardFg) g.addTerminal(node, wt, 0); // le mettre en arrière-plan coupe le lien
        else g.addTerminal(node, 0, wt);
    };
    static constexpr struct {
        int dx, dy;
        float len;
    } kNb[4] = {{1, 0, 1.0f}, {0, 1, 1.0f}, {1, 1, 1.41421356f}, {-1, 1, 1.41421356f}};
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * w + x;
            for (const auto& nb : kNb) {
                const int nx = x + nb.dx, ny = y + nb.dy;
                if (nx < 0 || nx >= w || ny >= h) continue;
                const size_t j = static_cast<size_t>(ny) * w + nx;
                const bool fi = idx[i] != UINT32_MAX, fj = idx[j] != UINT32_MAX;
                if (!fi && !fj) continue;
                const float wt = weight(d2(img.px[i], img.px[j])) / nb.len;
                if (fi && fj) g.addEdge(idx[i], idx[j], wt, wt);
                else if (fi) fixedLink(idx[i], fixed[j], wt);
                else fixedLink(idx[j], fixed[i], wt);
            }
        }
    g.maxflow();
    for (size_t i = 0; i < n; ++i)
        if (idx[i] != UINT32_MAX) out[i] = g.inSource(idx[i]);
    return out;
}

// Grandes fenêtres : coupe à demi-taille, puis à pleine taille dans une bande autour du bord trouvé (Lombaert et al.)
std::vector<bool> cutLevels(const RgbImage& img, const std::vector<uint8_t>& fixed, const std::vector<float>& costFg, float scale)
{
    const int w = img.w, h = img.h;
    const size_t n = static_cast<size_t>(w) * h;
    if (n <= kDirectPx || w < 8 || h < 8) return gridCut(img, costFg, fixed, scale);
    const int cw = (w + 1) / 2, ch = (h + 1) / 2;
    const RgbImage coarseImg = downsample(img, 2);
    std::vector<uint8_t> cfix(static_cast<size_t>(cw) * ch, kFree);
    std::vector<float> ccost(static_cast<size_t>(cw) * ch, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t c = static_cast<size_t>(y / 2) * cw + x / 2;
            ccost[c] += costFg[static_cast<size_t>(y) * w + x];
            if (fixed[static_cast<size_t>(y) * w + x] == kHardFg) cfix[c] = kHardFg;
        }
    const std::vector<bool> coarse = cutLevels(coarseImg, cfix, ccost, scale * 2);
    std::vector<bool> proj(n), edge(n);
    for (size_t i = 0; i < n; ++i) proj[i] = coarse[(i / static_cast<size_t>(w) / 2) * cw + (i % static_cast<size_t>(w)) / 2];
    bool any = false;
    for (size_t i = 0; i < n; ++i) {
        const size_t x = i % static_cast<size_t>(w), y = i / static_cast<size_t>(w);
        const bool v = proj[i];
        edge[i] = (x > 0 && proj[i - 1] != v) || (x + 1 < static_cast<size_t>(w) && proj[i + 1] != v) || (y > 0 && proj[i - w] != v) ||
                  (y + 1 < static_cast<size_t>(h) && proj[i + w] != v);
        any = any || edge[i];
    }
    if (!any) {
        std::vector<bool> out(n);
        for (size_t i = 0; i < n; ++i) out[i] = proj[i] || fixed[i] == kHardFg;
        return out;
    }
    const std::vector<float> near = distanceTransform(edge, w, h);
    std::vector<uint8_t> banded(n);
    for (size_t i = 0; i < n; ++i)
        banded[i] = fixed[i] == kHardFg ? kHardFg : near[i] <= kBand ? kFree : proj[i] ? kHardFg : kHardBg;
    return gridCut(img, costFg, banded, scale);
}

// Le pourtour grossi de la trace traverse-t-il un bord de l'image ? (sinon un clic se ramène à sa forme)
bool footprintHoldsAnEdge(const RgbImage& img, const std::vector<bool>& seeds, const std::vector<float>& d, float grow)
{
    std::array<float, 3> mean{};
    size_t count = 0;
    for (size_t i = 0; i < img.px.size(); ++i)
        if (seeds[i]) {
            for (size_t c = 0; c < 3; ++c) mean[c] += img.px[i][c];
            ++count;
        }
    if (count == 0) return false;
    for (float& m : mean) m /= static_cast<float>(count);
    for (size_t i = 0; i < d.size(); ++i)
        if (d[i] <= grow + 1 && !seeds[i] && d2(img.px[i], mean) > kSigma * kSigma) return true;
    return false;
}

// La sélection à la résolution de travail ; trimmed : un clic ramené à sa propre forme
std::vector<bool> selectWorking(const RgbImage& img, const std::vector<bool>& seeds, float radius, bool click, bool& trimmed)
{
    const std::vector<float> d = distanceTransform(seeds, img.w, img.h);
    const float grow = std::max(0.0f, kGrow + kGrowFrac * radius);
    std::vector<float> cost(d.size());
    std::vector<uint8_t> fixed(d.size());
    for (size_t i = 0; i < d.size(); ++i) {
        cost[i] = kArea * (1 + kDist * std::pow(std::max(d[i] - grow, 0.0f), kPow));
        fixed[i] = d[i] <= grow ? kHardFg : kFree;
    }
    std::vector<bool> lab = cutLevels(img, fixed, cost, 1);
    trimmed = false;
    if (click) {
        bool inside = true;
        for (size_t i = 0; i < lab.size() && inside; ++i) inside = !lab[i] || d[i] <= grow;
        if (inside && !footprintHoldsAnEdge(img, seeds, d, grow)) {
            lab = seeds;
            trimmed = true;
        }
    }
    return lab;
}

std::vector<bool> strokeMask(const std::vector<std::pair<float, float>>& pts, float radius, int w, int h)
{
    std::vector<bool> m(static_cast<size_t>(w) * h);
    std::vector<std::pair<std::pair<float, float>, std::pair<float, float>>> segs;
    if (pts.size() == 1) segs.push_back({pts[0], pts[0]});
    for (size_t i = 1; i < pts.size(); ++i) segs.push_back({pts[i - 1], pts[i]});
    for (const auto& [a, b] : segs) {
        const int x0 = static_cast<int>(std::max(0.0f, std::floor(std::min(a.first, b.first) - radius)));
        const int y0 = static_cast<int>(std::max(0.0f, std::floor(std::min(a.second, b.second) - radius)));
        const int x1 = std::min(w, static_cast<int>(std::max(0.0f, std::ceil(std::max(a.first, b.first) + radius))));
        const int y1 = std::min(h, static_cast<int>(std::max(0.0f, std::ceil(std::max(a.second, b.second) + radius))));
        const float dx = b.first - a.first, dy = b.second - a.second, len2 = dx * dx + dy * dy;
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) {
                const float px = static_cast<float>(x) + 0.5f, py = static_cast<float>(y) + 0.5f;
                const float t = len2 > 0 ? std::clamp(((px - a.first) * dx + (py - a.second) * dy) / len2, 0.0f, 1.0f) : 0.0f;
                const float qx = a.first + t * dx - px, qy = a.second + t * dy - py;
                if (qx * qx + qy * qy <= radius * radius) m[static_cast<size_t>(y) * w + x] = true;
            }
    }
    for (const auto& [x, y] : pts)
        if (x >= 0 && y >= 0 && x < static_cast<float>(w) && y < static_cast<float>(h)) m[static_cast<size_t>(y) * w + static_cast<size_t>(x)] = true;
    return m;
}

// Un clic ramené à sa forme, à la résolution du document : le disque, plus une marge d'un pixel (128 à 254)
std::vector<uint8_t> clickDisc(Rect window, std::pair<float, float> at, float r)
{
    std::vector<uint8_t> mask(static_cast<size_t>(window.w) * window.h);
    const float outer = r + kClickMargin;
    const int x0 = std::max(window.x, static_cast<int>(at.first - outer - 1)), y0 = std::max(window.y, static_cast<int>(at.second - outer - 1));
    const int x1 = std::min(window.right(), static_cast<int>(at.first + outer + 2)), y1 = std::min(window.bottom(), static_cast<int>(at.second + outer + 2));
    for (int y = y0; y < y1; ++y) {
        const float dy = static_cast<float>(y) + 0.5f - at.second;
        const float fy = std::max(std::abs(static_cast<float>(y) - at.second), static_cast<float>(y) + 1 - at.second);
        for (int x = x0; x < x1; ++x) {
            const float dx = static_cast<float>(x) + 0.5f - at.first;
            const float centre = std::sqrt(dx * dx + dy * dy);
            if (centre > outer) continue;
            const float fx = std::max(std::abs(static_cast<float>(x) - at.first), static_cast<float>(x) + 1 - at.first);
            const float v = fx * fx + fy * fy <= r * r ? 255.0f : 128.0f + 126.0f * std::clamp((outer - centre) / kClickMargin, 0.0f, 1.0f);
            mask[static_cast<size_t>(y - window.y) * window.w + (x - window.x)] = static_cast<uint8_t>(v);
        }
    }
    return mask;
}

// Agrandissement bilinéaire à l'intérieur des pixels de travail sélectionnés seulement (bord à 75 % dedans)
std::vector<uint8_t> upsample(const std::vector<bool>& low, int lw, int lh, int step, int w, int h)
{
    std::vector<uint8_t> out(static_cast<size_t>(w) * h);
    if (step == 1) {
        for (size_t i = 0; i < out.size(); ++i) out[i] = low[i] ? 255 : 0;
        return out;
    }
    const auto at = [&](int x, int y) { return low[static_cast<size_t>(std::clamp(y, 0, lh - 1)) * lw + std::clamp(x, 0, lw - 1)] ? 1.0f : 0.0f; };
    const auto s = static_cast<float>(step);
    for (int y = 0; y < h; ++y) {
        const float fy = (static_cast<float>(y) + 0.5f) / s - 0.5f;
        const int iy = static_cast<int>(std::floor(fy));
        const float ty = fy - std::floor(fy);
        for (int x = 0; x < w; ++x) {
            if (!low[static_cast<size_t>(std::min(y / step, lh - 1)) * lw + std::min(x / step, lw - 1)]) continue;
            const float fx = (static_cast<float>(x) + 0.5f) / s - 0.5f;
            const int ix = static_cast<int>(std::floor(fx));
            const float tx = fx - std::floor(fx);
            const float v = (at(ix, iy) * (1 - tx) + at(ix + 1, iy) * tx) * (1 - ty) + (at(ix, iy + 1) * (1 - tx) + at(ix + 1, iy + 1) * tx) * ty;
            out[static_cast<size_t>(y) * w + x] = static_cast<uint8_t>(std::lround(v * 255));
        }
    }
    return out;
}

std::optional<QuickRegion> trim(QuickRegion r)
{
    const int w = r.bounds.w, h = r.bounds.h;
    int x0 = w, y0 = h, x1 = 0, y1 = 0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (r.coverage[static_cast<size_t>(y) * w + x]) {
                x0 = std::min(x0, x);
                x1 = std::max(x1, x + 1);
                y0 = std::min(y0, y);
                y1 = y + 1;
            }
    if (x0 >= x1) return std::nullopt;
    if (x0 == 0 && y0 == 0 && x1 == w && y1 == h) return r;
    QuickRegion out{{r.bounds.x + x0, r.bounds.y + y0, x1 - x0, y1 - y0}, {}};
    out.coverage.reserve(static_cast<size_t>(out.bounds.w) * out.bounds.h);
    for (int y = y0; y < y1; ++y)
        out.coverage.insert(out.coverage.end(), r.coverage.begin() + static_cast<std::ptrdiff_t>(y) * w + x0,
                            r.coverage.begin() + static_cast<std::ptrdiff_t>(y) * w + x1);
    return out;
}

// Transformée de distance 1D au carré (Felzenszwalb et Huttenlocher)
void edt1d(const std::vector<float>& f, std::vector<float>& d, int n, std::vector<int>& v, std::vector<float>& z)
{
    int k = 0;
    v[0] = 0;
    z[0] = -std::numeric_limits<float>::infinity();
    z[1] = std::numeric_limits<float>::infinity();
    for (int q = 1; q < n; ++q) {
        float s;
        for (;;) {
            const int p = v[static_cast<size_t>(k)];
            s = ((f[static_cast<size_t>(q)] + static_cast<float>(q) * static_cast<float>(q)) - (f[static_cast<size_t>(p)] + static_cast<float>(p) * static_cast<float>(p))) /
                (2.0f * static_cast<float>(q - p));
            if (s <= z[static_cast<size_t>(k)] && k > 0) --k;
            else break;
        }
        ++k;
        v[static_cast<size_t>(k)] = q;
        z[static_cast<size_t>(k)] = s;
        z[static_cast<size_t>(k) + 1] = std::numeric_limits<float>::infinity();
    }
    k = 0;
    for (int q = 0; q < n; ++q) {
        while (z[static_cast<size_t>(k) + 1] < static_cast<float>(q)) ++k;
        const int p = v[static_cast<size_t>(k)];
        d[static_cast<size_t>(q)] = static_cast<float>((q - p) * (q - p)) + f[static_cast<size_t>(p)];
    }
}

} // namespace

std::vector<float> distanceTransform(const std::vector<bool>& seeds, int w, int h)
{
    const size_t n = static_cast<size_t>(w) * h;
    constexpr float kFar = 1e20f;
    std::vector<float> grid(n);
    for (size_t i = 0; i < n; ++i) grid[i] = seeds[i] ? 0.0f : kFar;
    const int m = std::max(w, h);
    std::vector<float> f(static_cast<size_t>(m)), d(static_cast<size_t>(m)), z(static_cast<size_t>(m) + 1);
    std::vector<int> v(static_cast<size_t>(m));
    for (int x = 0; x < w; ++x) {
        for (int y = 0; y < h; ++y) f[static_cast<size_t>(y)] = grid[static_cast<size_t>(y) * w + x];
        edt1d(f, d, h, v, z);
        for (int y = 0; y < h; ++y) grid[static_cast<size_t>(y) * w + x] = d[static_cast<size_t>(y)];
    }
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) f[static_cast<size_t>(x)] = grid[static_cast<size_t>(y) * w + x];
        edt1d(f, d, w, v, z);
        for (int x = 0; x < w; ++x) grid[static_cast<size_t>(y) * w + x] = std::sqrt(d[static_cast<size_t>(x)]);
    }
    return grid;
}

std::optional<QuickRegion> quickSelect(const QuickSampler& sampler, int width, int height, const std::vector<std::pair<float, float>>& points,
                                       float size, bool layerAlpha)
{
    const Rect canvas{0, 0, width, height};
    if (points.empty() || canvas.empty()) return std::nullopt;
    const float r = std::max(size, 1.0f) / 2;
    float x0 = std::numeric_limits<float>::max(), y0 = x0, x1 = std::numeric_limits<float>::lowest(), y1 = x1;
    for (const auto& [x, y] : points) {
        x0 = std::min(x0, x - r);
        y0 = std::min(y0, y - r);
        x1 = std::max(x1, x + r);
        y1 = std::max(y1, y + r);
    }
    const auto ci = [](float v) { return static_cast<int>(std::clamp(v, -1e9f, 1e9f)); };
    const int bx0 = ci(std::floor(x0)), by0 = ci(std::floor(y0));
    const Rect bbox = Rect{bx0, by0, ci(std::ceil(x1)) + 1 - bx0, ci(std::ceil(y1)) + 1 - by0}.intersected(canvas);
    if (bbox.empty()) return std::nullopt;
    // Photoshop travaille sur tout le document jusqu'à 512 × 512 pixels, à demi-résolution au-delà
    const int step = static_cast<long long>(width) * height <= 512 * 512 ? 1 : 2;
    const float rw = r / static_cast<float>(step);
    const auto snap = [step](int v) { return v >= 0 ? v / step * step : -((-v + step - 1) / step) * step; };
    // Fenêtre autour de la trace, agrandie tant que la sélection touche un de ses côtés intérieurs au document
    for (int margin = static_cast<int>(std::max(48.0f, 2 * rw)) * step;; margin *= 2) {
        const Rect grown = Rect{bbox.x - margin, bbox.y - margin, bbox.w + 2 * margin, bbox.h + 2 * margin}.intersected(canvas);
        const int wx = snap(grown.x), wy = snap(grown.y);
        const Rect window{wx, wy, grown.right() - wx, grown.bottom() - wy};
        const RgbImage img = cutImage(sampler, window, step, layerAlpha);
        const auto s = static_cast<float>(step);
        std::vector<std::pair<float, float>> pts;
        for (const auto& [x, y] : points) pts.emplace_back((x - static_cast<float>(window.x)) / s, (y - static_cast<float>(window.y)) / s);
        const std::vector<bool> seeds = strokeMask(pts, std::max(rw, 0.5f), img.w, img.h);
        if (std::none_of(seeds.begin(), seeds.end(), [](bool b) { return b; })) return std::nullopt;
        bool trimmed = false;
        const std::vector<bool> low = selectWorking(img, seeds, rw, points.size() == 1, trimmed);
        const int lw = img.w, lh = img.h;
        const bool inner[4] = {window.x > canvas.x, window.y > canvas.y, window.right() < canvas.right(), window.bottom() < canvas.bottom()};
        const auto touches = [&](int side) {
            if (side == 0) {
                for (int y = 0; y < lh; ++y)
                    if (low[static_cast<size_t>(y) * lw]) return true;
            } else if (side == 1) {
                for (int x = 0; x < lw; ++x)
                    if (low[static_cast<size_t>(x)]) return true;
            } else if (side == 2) {
                for (int y = 0; y < lh; ++y)
                    if (low[static_cast<size_t>(y) * lw + lw - 1]) return true;
            } else {
                for (int x = 0; x < lw; ++x)
                    if (low[static_cast<size_t>(lh - 1) * lw + x]) return true;
            }
            return false;
        };
        bool again = false;
        for (int k = 0; k < 4; ++k) again = again || (inner[k] && touches(k));
        if (again && window != canvas) continue;
        QuickRegion region{window, trimmed ? clickDisc(window, points[0], r) : upsample(low, lw, lh, step, window.w, window.h)};
        return trim(std::move(region));
    }
}

namespace {
using Coverage = std::function<double(int, int)>;

// Le bord proche de (x, y) avance-t-il d'un pixel d'une ligne à la suivante ? Un bord droit autour du pixel ne compte pas.
bool slopedEdge(const Coverage& at, int x, int y)
{
    bool grid[7][7];
    for (int r = 0; r < 7; ++r)
        for (int c = 0; c < 7; ++c) grid[r][c] = at(x + c - 3, y + r - 3) >= 0.5;
    const auto cell = [&](bool columns, int line, int k) { return columns ? grid[k][line] : grid[line][k]; };
    for (const bool columns : {false, true}) {
        bool varies = false, same = true;
        for (int k = 1; k <= 4; ++k) {
            varies = varies || cell(columns, 1, k) != cell(columns, 1, 1);
            for (int line = 2; line <= 4; ++line) same = same && cell(columns, line, k) == cell(columns, 1, k);
        }
        if (varies && same) return false;
    }
    for (const bool columns : {false, true}) {
        int previous = -1;
        bool side = false;
        for (int line = 0; line < 7; ++line) {
            const bool first = cell(columns, line, 0);
            int edge = 0;
            while (edge < 7 && cell(columns, line, edge) == first) ++edge;
            for (int k = edge; k < 7; ++k)
                if (cell(columns, line, k) == first) edge = 7; // plusieurs passages : un trou ou une bande étroite
            if (edge < 7 && previous >= 0 && side == first && std::abs(previous - edge) == 1) return true;
            previous = edge < 7 ? edge : -1;
            side = first;
        }
    }
    return false;
}

// Part (0 à 1) de la rampe large : entière à côté d'une marche, décroissante entre deux marches d'une pente douce
double slopeWeight(const Coverage& at, int x, int y)
{
    constexpr int reach = 16;
    if (slopedEdge(at, x, y)) return 1;
    int best = reach + 1;
    for (const bool along : {true, false}) { // le bord suit une ligne, ou une colonne
        const int dx = along ? 1 : 0, dy = along ? 0 : 1;
        const bool first = at(x - 3 * dy, y - 3 * dx) >= 0.5;
        bool crosses = false;
        for (int k = -2; k <= 3; ++k) crosses = crosses || (at(x + k * dy, y + k * dx) >= 0.5) != first;
        if (!crosses) continue;
        const auto nearest = [&](int sign) {
            for (int k = 1; k <= reach; ++k)
                if (slopedEdge(at, x + sign * k * dx, y + sign * k * dy)) return k;
            return 0;
        };
        const int after = nearest(1), before = after ? nearest(-1) : 0;
        if (after && before) best = std::min(best, std::min(after, before));
    }
    return double(reach + 1 - best) / reach;
}
} // namespace

QuickRegion softenObjectEdge(const QuickRegion& region, int width, int height)
{
    constexpr double kAcross[4] = {30 / 256.0, 6 / 256.0, 118 / 256.0, 102 / 256.0}, kDown[4] = {29 / 256.0, 11 / 256.0, 99 / 256.0, 117 / 256.0};
    constexpr double kLow = 0.10, kHigh = 0.55, kSlopeLow = 1 / 1024.0, kSlopeHigh = 0.70;
    const Rect src = region.bounds;
    const Rect box = Rect{src.x - 1, src.y - 1, src.w + 3, src.h + 3}.intersected({0, 0, width, height});
    if (src.empty() || box.empty()) return region;
    const Coverage at = [&](int x, int y) {
        x = std::clamp(x, 0, width - 1) - src.x, y = std::clamp(y, 0, height - 1) - src.y;
        return x < 0 || y < 0 || x >= src.w || y >= src.h ? 0.0 : region.coverage[static_cast<size_t>(y) * src.w + x] / 255.0;
    };
    // Passe horizontale, de deux lignes au-dessus de la boîte à une au-dessous
    std::vector<double> rows(static_cast<size_t>(box.w) * (box.h + 3));
    for (int y = 0; y < box.h + 3; ++y)
        for (int x = 0; x < box.w; ++x)
            for (int k = 0; k < 4; ++k) rows[static_cast<size_t>(y) * box.w + x] += kAcross[k] * at(box.x + x + k - 2, box.y + y - 2);
    QuickRegion out{box, std::vector<uint8_t>(static_cast<size_t>(box.w) * box.h)};
    Rect used;
    for (int y = 0; y < box.h; ++y)
        for (int x = 0; x < box.w; ++x) {
            double v = 0;
            for (int k = 0; k < 4; ++k) v += kDown[k] * rows[static_cast<size_t>(y + k) * box.w + x];
            double c = std::clamp((v - kLow) / (kHigh - kLow), 0.0, 1.0);
            if (v > kSlopeLow && v < kSlopeHigh) c += slopeWeight(at, box.x + x, box.y + y) * (std::sqrt((v - kSlopeLow) / (kSlopeHigh - kSlopeLow)) - c);
            const auto byte = static_cast<uint8_t>(std::lround(c * 255));
            out.coverage[static_cast<size_t>(y) * box.w + x] = byte;
            if (byte) used = used.united({x, y, 1, 1});
        }
    QuickRegion cut{{box.x + used.x, box.y + used.y, used.w, used.h}, {}};
    for (int y = used.y; y < used.bottom(); ++y) {
        const auto row = out.coverage.begin() + static_cast<std::ptrdiff_t>(y) * box.w + used.x;
        cut.coverage.insert(cut.coverage.end(), row, row + used.w);
    }
    return cut;
}

} // namespace img

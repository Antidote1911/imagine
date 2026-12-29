#include "objectselect.h"

#include "adjust.h"
#include "layer.h"
#include "maxflow.h"
#include "nativepixels.h"
#include "parallel.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <mutex>
#include <numbers>
#include <tuple>

namespace img {

namespace {

using Rgb = std::array<float, 3>;

constexpr int kComponents = 5;
constexpr float kGamma = 50;
constexpr size_t kMaxSamples = 40000;
constexpr int kObjectSelectIters = 30;
constexpr size_t kObjectSelectWork = 160000, kObjectAtWork = 60000;
constexpr uint8_t BG = 0, FG = 1, PR_BG = 2, PR_FG = 3;
constexpr uint8_t FREE = 0, HARD_FG = 1, HARD_BG = 2;

bool isFg(uint8_t t) { return t == FG || t == PR_FG; }

float d2(const Rgb& a, const Rgb& b)
{
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return x * x + y * y + z * z;
}

// Générateur déterministe (xorshift), comme celui de PhotoCraft : même résultat d'une fois sur l'autre
struct Rng {
    uint64_t s;
    explicit Rng(uint64_t seed) : s(seed ? seed : 0x9E3779B97F4A7C15ull) {}
    uint64_t next()
    {
        s ^= s << 13;
        s ^= s >> 7;
        s ^= s << 17;
        return s;
    }
    double unit() { return static_cast<double>(next() >> 11) / static_cast<double>(1ull << 53); }
};

struct Acc {
    double n = 0;
    std::array<double, 3> s{};
    std::array<std::array<double, 3>, 3> ss{};
    void add(const Rgb& z, double w)
    {
        n += w;
        for (int i = 0; i < 3; ++i) {
            s[i] += w * z[i];
            for (int j = 0; j < 3; ++j) ss[i][j] += w * z[i] * z[j];
        }
    }
    std::optional<Gmm::Component> component(double total) const
    {
        if (n <= 0) return std::nullopt;
        std::array<double, 3> m{};
        for (int i = 0; i < 3; ++i) m[i] = s[i] / n;
        std::array<std::array<double, 3>, 3> c{};
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) c[i][j] = ss[i][j] / n - m[i] * m[j];
        for (int i = 0; i < 3; ++i) c[i][i] += 2e-5; // environ un niveau sur 255 d'écart type
        const double det = c[0][0] * (c[1][1] * c[2][2] - c[1][2] * c[2][1]) - c[0][1] * (c[1][0] * c[2][2] - c[1][2] * c[2][0]) +
                           c[0][2] * (c[1][0] * c[2][1] - c[1][1] * c[2][0]);
        const double weight = n / total;
        if (det <= 1e-30 || weight <= 0) return std::nullopt;
        Gmm::Component k;
        k.inv = {{{(c[1][1] * c[2][2] - c[1][2] * c[2][1]) / det, (c[0][2] * c[2][1] - c[0][1] * c[2][2]) / det, (c[0][1] * c[1][2] - c[0][2] * c[1][1]) / det},
                  {(c[1][2] * c[2][0] - c[1][0] * c[2][2]) / det, (c[0][0] * c[2][2] - c[0][2] * c[2][0]) / det, (c[0][2] * c[1][0] - c[0][0] * c[1][2]) / det},
                  {(c[1][0] * c[2][1] - c[1][1] * c[2][0]) / det, (c[0][1] * c[2][0] - c[0][0] * c[2][1]) / det, (c[0][0] * c[1][1] - c[0][1] * c[1][0]) / det}}};
        k.logNorm = std::log(weight) - 0.5 * std::log(det) - 1.5 * std::log(2 * std::numbers::pi);
        k.weight = static_cast<float>(weight);
        for (int i = 0; i < 3; ++i) k.mean[static_cast<size_t>(i)] = static_cast<float>(m[static_cast<size_t>(i)]);
        return k;
    }
};

int nearest(const std::vector<Rgb>& centers, const Rgb& z)
{
    int best = 0;
    float bd = 1e30f;
    for (size_t i = 0; i < centers.size(); ++i)
        if (const float d = d2(centers[i], z); d < bd) {
            bd = d;
            best = static_cast<int>(i);
        }
    return best;
}

// k-moyennes, départ k-means++ (Arthur et Vassilvitskii 2007)
std::vector<Rgb> kmeans(const std::vector<Rgb>& samples, int k, int iters)
{
    Rng rng(0x5EED + samples.size());
    std::vector<Rgb> centers{samples[rng.next() % samples.size()]};
    std::vector<float> dist(samples.size());
    for (size_t i = 0; i < samples.size(); ++i) dist[i] = d2(samples[i], centers[0]);
    while (static_cast<int>(centers.size()) < k) {
        double total = 0;
        for (float d : dist) total += d;
        if (total <= 1e-12) break;
        double t = rng.unit() * total;
        size_t pick = samples.size() - 1;
        for (size_t i = 0; i < dist.size(); ++i) {
            t -= dist[i];
            if (t <= 0) {
                pick = i;
                break;
            }
        }
        centers.push_back(samples[pick]);
        for (size_t i = 0; i < samples.size(); ++i) dist[i] = std::min(dist[i], d2(samples[i], centers.back()));
    }
    for (int it = 0; it < iters; ++it) {
        std::vector<std::array<double, 3>> sums(centers.size(), {0, 0, 0});
        std::vector<size_t> counts(centers.size(), 0);
        for (const Rgb& z : samples) {
            const int i = nearest(centers, z);
            for (int c = 0; c < 3; ++c) sums[static_cast<size_t>(i)][static_cast<size_t>(c)] += z[static_cast<size_t>(c)];
            ++counts[static_cast<size_t>(i)];
        }
        std::vector<Rgb> next;
        for (size_t i = 0; i < centers.size(); ++i)
            if (counts[i]) next.push_back({static_cast<float>(sums[i][0] / counts[i]), static_cast<float>(sums[i][1] / counts[i]), static_cast<float>(sums[i][2] / counts[i])});
        centers = std::move(next);
    }
    return centers;
}

std::optional<Gmm> fromLabels(const std::vector<Rgb>& samples, const std::vector<int>& labels, int k)
{
    std::vector<Acc> acc(static_cast<size_t>(k));
    for (size_t i = 0; i < samples.size(); ++i) acc[static_cast<size_t>(labels[i])].add(samples[i], 1);
    Gmm g;
    for (const Acc& a : acc)
        if (auto c = a.component(static_cast<double>(samples.size()))) g.comps.push_back(*c);
    if (g.comps.empty()) return std::nullopt;
    return g;
}

std::optional<Gmm> emStep(const Gmm& g, const std::vector<Rgb>& samples)
{
    const size_t k = g.comps.size();
    std::vector<Acc> acc(k);
    std::vector<double> lw(k);
    for (const Rgb& z : samples) {
        double mx = -1e300;
        for (size_t i = 0; i < k; ++i) mx = std::max(mx, lw[i] = g.comps[i].logWeighted(z));
        double sum = 0;
        for (double& l : lw) sum += l = std::exp(l - mx);
        for (size_t i = 0; i < k; ++i)
            if (const double r = lw[i] / sum; r > 1e-6) acc[i].add(z, r);
    }
    Gmm out;
    for (const Acc& a : acc)
        if (auto c = a.component(static_cast<double>(samples.size()))) out.comps.push_back(*c);
    if (out.comps.empty()) return std::nullopt;
    return out;
}

template<typename T> std::vector<T> subsample(const std::vector<T>& v, size_t max)
{
    if (v.size() <= max) return v;
    std::vector<T> out;
    out.reserve(max);
    const double step = static_cast<double>(v.size()) / static_cast<double>(max);
    for (size_t i = 0; i < max; ++i) out.push_back(v[static_cast<size_t>(i * step)]);
    return out;
}

// Image de travail : couleur droite, composée sur un gris moyen là où elle est transparente (comme PhotoCraft)
struct Work {
    int w = 0, h = 0;
    std::vector<Rgb> px;
    std::vector<float> alpha;
};

// Copie de r, réduite d'un facteur step (moyenne de chaque bloc)
Work sample(const QuickSampler& sampler, Rect r, int step)
{
    std::vector<std::array<float, 4>> src;
    Work out;
    out.w = (r.w + step - 1) / step;
    out.h = (r.h + step - 1) / step;
    out.px.assign(static_cast<size_t>(out.w) * out.h, {0, 0, 0});
    out.alpha.assign(out.px.size(), 0);
    // Au survol d'une grande image, ne déplier en flottants qu'une bande à la fois. Les bandes
    // se terminent toujours entre deux blocs, pour garder exactement les mêmes moyennes.
    const int rows = std::max(1, (1024 * 1024 / r.w) / step);
    for (int y = 0; y < out.h; ++y) {
        const int start = y / rows * rows * step;
        if (y % rows == 0) sampler({r.x, r.y + start, r.w, std::min(rows * step, r.h - start)}, src);
        for (int x = 0; x < out.w; ++x) {
            std::array<double, 4> acc{};
            int n = 0;
            for (int yy = y * step; yy < std::min(r.h, (y + 1) * step); ++yy)
                for (int xx = x * step; xx < std::min(r.w, (x + 1) * step); ++xx) {
                    const auto& p = src[static_cast<size_t>(yy - start) * r.w + xx];
                    for (int c = 0; c < 3; ++c) acc[static_cast<size_t>(c)] += p[3] * p[static_cast<size_t>(c)] + (1 - p[3]) * 0.5;
                    acc[3] += p[3];
                    ++n;
                }
            const size_t i = static_cast<size_t>(y) * out.w + x;
            for (int c = 0; c < 3; ++c) out.px[i][static_cast<size_t>(c)] = static_cast<float>(acc[static_cast<size_t>(c)] / std::max(1, n));
            out.alpha[i] = static_cast<float>(acc[3] / std::max(1, n));
        }
    }
    return out;
}

int scaleFor(Rect area, size_t maxPx)
{
    const double n = static_cast<double>(area.w) * area.h;
    return std::max(1, static_cast<int>(std::ceil(std::sqrt(n / static_cast<double>(std::max<size_t>(maxPx, 1))))));
}

// Les 4 voisins « vers l'avant » de la grille à 8 voisins, et leur distance
constexpr struct {
    int dx, dy;
    float len;
} kNb[4] = {{1, 0, 1.f}, {0, 1, 1.f}, {1, 1, std::numbers::sqrt2_v<float>}, {-1, 1, std::numbers::sqrt2_v<float>}};

// β = 1 / (2 ⟨‖z_m − z_n‖²⟩) sur les paires voisines
float contrastBeta(const Work& im)
{
    double sum = 0;
    uint64_t n = 0;
    for (int y = 0; y < im.h; ++y)
        for (int x = 0; x < im.w; ++x)
            for (const auto& nb : kNb) {
                const int nx = x + nb.dx, ny = y + nb.dy;
                if (nx < 0 || nx >= im.w || ny >= im.h) continue;
                sum += d2(im.px[static_cast<size_t>(y) * im.w + x], im.px[static_cast<size_t>(ny) * im.w + nx]);
                ++n;
            }
    return n == 0 || sum <= 1e-12 ? 0.f : static_cast<float>(static_cast<double>(n) / (2 * sum));
}

void dataCosts(const Work& im, const Gmm& fg, const Gmm& bg, std::vector<float>& cf, std::vector<float>& cb)
{
    cf.resize(im.px.size());
    cb.resize(im.px.size());
    parallelFor(static_cast<size_t>(im.h), [&](size_t y) {
        for (size_t i = y * static_cast<size_t>(im.w); i < (y + 1) * static_cast<size_t>(im.w); ++i) {
            cf[i] = fg.negLog(im.px[i]);
            cb[i] = bg.negLog(im.px[i]);
        }
    });
}

// Étiquetage par une coupe minimale (Boykov et Jolly 2001) ; seuls les pixels libres sont des nœuds. Vrai : objet
std::vector<bool> gridCut(const Work& im, const std::vector<float>& cf, const std::vector<float>& cb, const std::vector<uint8_t>& fixed, float beta)
{
    const size_t n = im.px.size();
    std::vector<uint32_t> idx(n, UINT32_MAX);
    uint32_t count = 0;
    for (size_t i = 0; i < n; ++i)
        if (fixed[i] == FREE) idx[i] = count++;
    std::vector<bool> out(n);
    for (size_t i = 0; i < n; ++i) out[i] = fixed[i] == HARD_FG;
    if (count == 0) return out;
    MaxFlowGraph g(count, static_cast<size_t>(count) * 4);
    for (size_t i = 0; i < n; ++i)
        if (fixed[i] == FREE) {
            const float m = std::min(cf[i], cb[i]);
            g.addTerminal(idx[i], cb[i] - m, cf[i] - m);
        }
    for (int y = 0; y < im.h; ++y)
        for (int x = 0; x < im.w; ++x) {
            const size_t a = static_cast<size_t>(y) * im.w + x;
            for (const auto& nb : kNb) {
                const int nx = x + nb.dx, ny = y + nb.dy;
                if (nx < 0 || nx >= im.w || ny >= im.h) continue;
                const size_t b = static_cast<size_t>(ny) * im.w + nx;
                if (fixed[a] != FREE && fixed[b] != FREE) continue;
                const float wgt = kGamma * std::exp(-beta * d2(im.px[a], im.px[b])) / nb.len;
                if (fixed[a] == FREE && fixed[b] == FREE) g.addEdge(idx[a], idx[b], wgt, wgt);
                else {
                    const size_t f = fixed[a] == FREE ? a : b, o = fixed[a] == FREE ? b : a;
                    // Séparer un pixel libre de son voisin fixé coûte le lien
                    if (fixed[o] == HARD_FG) g.addTerminal(idx[f], wgt, 0);
                    else g.addTerminal(idx[f], 0, wgt);
                }
            }
        }
    g.maxflow();
    for (size_t i = 0; i < n; ++i)
        if (fixed[i] == FREE) out[i] = g.inSource(idx[i]);
    return out;
}

// GrabCut : met à jour les étiquettes probables de trimap ; les deux modèles finaux, ou rien
std::optional<std::pair<Gmm, Gmm>> grabcut(const Work& im, std::vector<uint8_t>& trimap, int iters)
{
    const float beta = contrastBeta(im);
    std::vector<uint8_t> fixed(trimap.size());
    for (size_t i = 0; i < trimap.size(); ++i) fixed[i] = trimap[i] == FG ? HARD_FG : trimap[i] == BG ? HARD_BG : FREE;
    std::optional<std::pair<Gmm, Gmm>> models;
    std::vector<float> cf, cb;
    for (int it = 0; it < std::max(1, iters); ++it) {
        std::vector<Rgb> fs, bs;
        for (size_t i = 0; i < im.px.size(); ++i) (isFg(trimap[i]) ? fs : bs).push_back(im.px[i]);
        fs = subsample(fs, kMaxSamples);
        bs = subsample(bs, kMaxSamples);
        std::optional<Gmm> fg, bg;
        if (!models) {
            fg = Gmm::fit(fs, kComponents);
            bg = Gmm::fit(bs, kComponents);
            if (!fg || !bg) return std::nullopt;
        } else {
            fg = models->first.refit(fs);
            if (!fg) fg = models->first;
            bg = models->second.refit(bs);
            if (!bg) bg = models->second;
        }
        dataCosts(im, *fg, *bg, cf, cb);
        const std::vector<bool> cut = gridCut(im, cf, cb, fixed, beta);
        size_t changed = 0;
        for (size_t i = 0; i < trimap.size(); ++i)
            if (trimap[i] == PR_BG || trimap[i] == PR_FG) {
                const uint8_t nt = cut[i] ? PR_FG : PR_BG;
                changed += nt != trimap[i];
                trimap[i] = nt;
            }
        models = std::pair{std::move(*fg), std::move(*bg)};
        if (changed * 2000 < trimap.size()) break;
    }
    return models;
}

// Composantes connexes (8 voisins pour l'objet, 4 pour les trous) : étiquettes (0 : hors masque) et tailles
std::pair<std::vector<uint32_t>, std::vector<size_t>> components(const std::vector<bool>& mask, int w, int h, bool eight)
{
    std::vector<uint32_t> lab(mask.size(), 0);
    std::vector<size_t> sizes{0};
    std::vector<size_t> stack;
    for (size_t s = 0; s < mask.size(); ++s) {
        if (!mask[s] || lab[s]) continue;
        const uint32_t l = static_cast<uint32_t>(sizes.size());
        sizes.push_back(0);
        lab[s] = l;
        stack.push_back(s);
        while (!stack.empty()) {
            const size_t i = stack.back();
            stack.pop_back();
            ++sizes[l];
            const int x = static_cast<int>(i % static_cast<size_t>(w)), y = static_cast<int>(i / static_cast<size_t>(w));
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    if ((dx == 0 && dy == 0) || (!eight && dx != 0 && dy != 0)) continue;
                    const int nx = x + dx, ny = y + dy;
                    if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                    const size_t j = static_cast<size_t>(ny) * w + nx;
                    if (mask[j] && !lab[j]) {
                        lab[j] = l;
                        stack.push_back(j);
                    }
                }
        }
    }
    return {lab, sizes};
}

std::vector<bool> keepSeeded(const std::vector<bool>& mask, size_t seed, int w, int h)
{
    const auto [lab, sizes] = components(mask, w, h, true);
    std::vector<bool> out(mask.size());
    for (size_t i = 0; i < mask.size(); ++i) out[i] = lab[i] && lab[i] == lab[seed];
    return out;
}

// Garde les morceaux d'au moins frac du plus grand
std::vector<bool> cleanMask(const std::vector<bool>& mask, int w, int h, float frac)
{
    const auto [lab, sizes] = components(mask, w, h, true);
    size_t largest = 0;
    for (size_t i = 1; i < sizes.size(); ++i) largest = std::max(largest, sizes[i]);
    std::vector<bool> out(mask.size());
    if (!largest) return out;
    const size_t min = static_cast<size_t>(std::ceil(static_cast<float>(largest) * frac));
    for (size_t i = 0; i < mask.size(); ++i) out[i] = lab[i] && sizes[lab[i]] >= min;
    return out;
}

// Les trous fermés jusqu'à holeFrac de l'objet se bouchent quand ils ressemblent à l'objet
std::vector<bool> fillHolesByModel(const std::vector<bool>& mask, const Work& im, const Gmm& fg, const Gmm& bg, float holeFrac, float speckFrac = 0)
{
    std::vector<bool> out = mask;
    size_t area = 0;
    for (bool v : mask) area += v;
    const size_t maxHole = static_cast<size_t>(static_cast<float>(area) * holeFrac);
    const size_t maxSpeck = static_cast<size_t>(static_cast<float>(area) * speckFrac); // toujours bouchés
    std::vector<bool> inv(mask.size());
    for (size_t i = 0; i < mask.size(); ++i) inv[i] = !mask[i];
    const auto [hl, hs] = components(inv, im.w, im.h, false);
    std::vector<bool> touches(hs.size());
    for (int x = 0; x < im.w; ++x) touches[hl[static_cast<size_t>(x)]] = touches[hl[static_cast<size_t>(im.h - 1) * im.w + x]] = true;
    for (int y = 0; y < im.h; ++y) touches[hl[static_cast<size_t>(y) * im.w]] = touches[hl[static_cast<size_t>(y) * im.w + im.w - 1]] = true;
    std::vector<std::pair<double, double>> cost(hs.size(), {0, 0});
    for (size_t i = 0; i < hl.size(); ++i) {
        const uint32_t l = hl[i];
        if (!l || touches[l] || hs[l] > maxHole || hs[l] <= maxSpeck) continue;
        cost[l].first += fg.negLog(im.px[i]);
        cost[l].second += bg.negLog(im.px[i]);
    }
    for (size_t i = 0; i < hl.size(); ++i) {
        const uint32_t l = hl[i];
        if (l && !touches[l] && (hs[l] <= maxSpeck || (hs[l] <= maxHole && cost[l].first < cost[l].second))) out[i] = true;
    }
    return out;
}

std::optional<QuickRegion> trimRegion(QuickRegion full)
{
    const int width = full.bounds.w, height = full.bounds.h;
    int x0 = width, y0 = height, x1 = -1, y1 = -1;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            if (full.coverage[static_cast<size_t>(y) * width + x]) {
                x0 = std::min(x0, x);
                y0 = std::min(y0, y);
                x1 = std::max(x1, x);
                y1 = std::max(y1, y);
            }
    if (x1 < 0) return std::nullopt;
    if (x0 == 0 && y0 == 0 && x1 + 1 == width && y1 + 1 == height) return full;
    QuickRegion out;
    out.bounds = {full.bounds.x + x0, full.bounds.y + y0, x1 - x0 + 1, y1 - y0 + 1};
    out.coverage.resize(static_cast<size_t>(out.bounds.w) * out.bounds.h);
    for (int y = 0; y < out.bounds.h; ++y)
        std::copy_n(full.coverage.begin() + static_cast<std::ptrdiff_t>((y + y0) * static_cast<size_t>(width) + x0), out.bounds.w,
                    out.coverage.begin() + static_cast<std::ptrdiff_t>(static_cast<size_t>(y) * out.bounds.w));
    return out;
}

// Lissage de PhotoCraft (segment::antialias_u8). Le pixel central garde la moitié du poids,
// même au bord de l'image où il remplace aussi chaque voisin hors de la zone de travail.
void antialiasObject(QuickRegion& region)
{
    const int w = region.bounds.w, h = region.bounds.h;
    const auto src = region.coverage;
    const auto row = [&](size_t y) {
        const auto first = src.begin() + static_cast<std::ptrdiff_t>(y) * w;
        for (int x0 = 0; x0 < w; x0 += 64) {
            const int end = std::min(w, x0 + 64);
            const int top = y > 0 ? -1 : 0, bottom = y + 1 < static_cast<size_t>(h) ? 1 : 0;
            bool uniform = true;
            for (int dy = top; dy <= bottom && uniform; ++dy) {
                const auto line = first + dy * w;
                uniform = std::all_of(line + std::max(0, x0 - 1), line + std::min(w, end + 1), [&](uint8_t v) { return v == first[x0]; });
            }
            if (uniform) continue;
            for (int x = x0; x < end; ++x) {
                const int center = first[x];
                int sum = center * 9;
                for (int dy = top; dy <= bottom; ++dy)
                    for (int nx = std::max(0, x - 1); nx <= std::min(w - 1, x + 1); ++nx)
                        sum += first[dy * w + nx] - center;
                region.coverage[y * w + x] = static_cast<uint8_t>((9 * center + sum + 9) / 18);
            }
        }
    };
    if (src.size() >= 256 * 1024) parallelFor(static_cast<size_t>(h), row);
    else for (int y = 0; y < h; ++y) row(static_cast<size_t>(y));
}

// Retour à pleine résolution (PhotoCraft, segment::refine_band). Seuls les blocs à la frontière
// sont libres. Chaque tuile lit une marge de 12 pixels pour que la coupe voie ses voisines.
void refineObjectBand(const QuickSampler& sampler, Rect window, int step, const std::vector<bool>& low, int lw, int lh,
                      const Gmm& fg, const Gmm& bg, QuickRegion& out)
{
    constexpr int side = 192, halo = 12;
    const auto block = [&](int x, int y) { return static_cast<size_t>((y - window.y) / step) * lw + (x - window.x) / step; };
    std::vector<bool> band(low.size());
    for (int y = 0; y < lh; ++y)
        for (int x = 0; x < lw; ++x) {
            const size_t i = static_cast<size_t>(y) * lw + x;
            for (int ny = std::max(0, y - 1); ny <= std::min(lh - 1, y + 1); ++ny)
                for (int nx = std::max(0, x - 1); nx <= std::min(lw - 1, x + 1); ++nx)
                    if (low[static_cast<size_t>(ny) * lw + nx] != low[i]) band[i] = true;
        }
    const auto touchesBand = [&](Rect t) {
        for (int y = (t.y - window.y) / step; y <= (t.bottom() - 1 - window.y) / step; ++y)
            for (int x = (t.x - window.x) / step; x <= (t.right() - 1 - window.x) / step; ++x)
                if (band[static_cast<size_t>(y) * lw + x]) return true;
        return false;
    };
    const Rect b = out.bounds;
    std::vector<Rect> tiles;
    for (int y = window.y + (b.y - window.y) / side * side; y < b.bottom(); y += side)
        for (int x = window.x + (b.x - window.x) / side * side; x < b.right(); x += side) {
            const Rect t = Rect{x, y, side, side}.intersected(window);
            if (touchesBand(t)) tiles.push_back(t);
        }
    // Un échantillonneur peut réutiliser son tampon de lecture. Seules les coupes sont parallèles.
    std::mutex read;
    parallelFor(tiles.size(), [&](size_t index) {
        const Rect t = tiles[index];
        const Rect r = Rect{t.x - halo, t.y - halo, t.w + 2 * halo, t.h + 2 * halo}.intersected(window);
        Work im;
        {
            const std::lock_guard lock(read);
            im = sample(sampler, r, 1);
        }
        std::vector<uint8_t> fixed(im.px.size(), FREE);
        std::vector<float> cf(im.px.size()), cb(im.px.size());
        for (int y = 0; y < r.h; ++y)
            for (int x = 0; x < r.w; ++x) {
                const size_t i = static_cast<size_t>(y) * r.w + x, k = block(r.x + x, r.y + y);
                if (!band[k]) fixed[i] = low[k] ? HARD_FG : HARD_BG;
                else {
                    cf[i] = fg.negLog(im.px[i]) + (low[k] ? 0.f : 0.4f);
                    cb[i] = bg.negLog(im.px[i]) + (low[k] ? 0.4f : 0.f);
                }
            }
        const auto cut = gridCut(im, cf, cb, fixed, contrastBeta(im));
        const Rect core = t.intersected(b);
        for (int y = core.y; y < core.bottom(); ++y)
            for (int x = core.x; x < core.right(); ++x)
                out.coverage[static_cast<size_t>(y - b.y) * b.w + x - b.x] = cut[static_cast<size_t>(y - r.y) * r.w + x - r.x] ? 255 : 0;
    });
}

std::optional<QuickRegion> finish(const QuickSampler& sampler, Rect window, int step, const std::vector<bool>& low, int lw, int lh,
                                  const Gmm* fg, const Gmm* bg)
{
    // Tout le reste de la fenêtre est du fond, même après la recoupe d'un bloc et le lissage d'un pixel.
    int x0 = lw, y0 = lh, x1 = 0, y1 = 0;
    for (int y = 0; y < lh; ++y)
        for (int x = 0; x < lw; ++x)
            if (low[static_cast<size_t>(y) * lw + x]) {
                x0 = std::min(x0, x);
                y0 = std::min(y0, y);
                x1 = std::max(x1, x + 1);
                y1 = std::max(y1, y + 1);
            }
    if (x1 <= x0 || y1 <= y0) return std::nullopt;
    const int margin = step > 1 && fg && bg ? step + 1 : 1;
    const Rect r = Rect{window.x + x0 * step - margin, window.y + y0 * step - margin,
                        (x1 - x0) * step + 2 * margin, (y1 - y0) * step + 2 * margin}.intersected(window);
    QuickRegion out{r, std::vector<uint8_t>(static_cast<size_t>(r.w) * r.h)};
    for (int y = 0; y < r.h; ++y) {
        const size_t row = static_cast<size_t>((r.y + y - window.y) / step) * lw;
        for (int x = 0; x < r.w; ++x)
            out.coverage[static_cast<size_t>(y) * r.w + x] = low[row + (r.x + x - window.x) / step] ? 255 : 0;
    }
    if (step > 1 && fg && bg) refineObjectBand(sampler, window, step, low, lw, lh, *fg, *bg, out);
    antialiasObject(out);
    return trimRegion(std::move(out));
}

} // namespace

double Gmm::Component::logWeighted(const std::array<float, 3>& z) const
{
    const double d[3] = {static_cast<double>(z[0] - mean[0]), static_cast<double>(z[1] - mean[1]), static_cast<double>(z[2] - mean[2])};
    double q = 0;
    for (int i = 0; i < 3; ++i) q += d[i] * (inv[static_cast<size_t>(i)][0] * d[0] + inv[static_cast<size_t>(i)][1] * d[1] + inv[static_cast<size_t>(i)][2] * d[2]);
    return logNorm - 0.5 * q;
}

std::optional<Gmm> Gmm::fit(const std::vector<std::array<float, 3>>& samples, int k)
{
    if (samples.empty()) return std::nullopt;
    k = std::clamp(k, 1, static_cast<int>(samples.size()));
    const std::vector<Rgb> centers = kmeans(samples, k, 10);
    std::vector<int> labels(samples.size());
    for (size_t i = 0; i < samples.size(); ++i) labels[i] = nearest(centers, samples[i]);
    auto g = fromLabels(samples, labels, static_cast<int>(centers.size()));
    if (!g) return std::nullopt;
    for (int i = 0; i < 3; ++i)
        if (auto e = emStep(*g, samples)) g = std::move(e);
    return g;
}

std::optional<Gmm> Gmm::refit(const std::vector<std::array<float, 3>>& samples) const
{
    if (samples.empty()) return std::nullopt;
    std::vector<int> labels(samples.size());
    for (size_t i = 0; i < samples.size(); ++i) labels[i] = componentOf(samples[i]);
    return fromLabels(samples, labels, static_cast<int>(comps.size()));
}

int Gmm::componentOf(const std::array<float, 3>& z) const
{
    int best = 0;
    double bv = -1e300;
    for (size_t i = 0; i < comps.size(); ++i)
        if (const double v = comps[i].logWeighted(z); v > bv) {
            bv = v;
            best = static_cast<int>(i);
        }
    return best;
}

float Gmm::negLog(const std::array<float, 3>& z) const
{
    double mx = -1e300;
    double vals[16];
    const size_t n = std::min<size_t>(comps.size(), 16);
    for (size_t i = 0; i < n; ++i) mx = std::max(mx, vals[i] = comps[i].logWeighted(z));
    double s = 0;
    for (size_t i = 0; i < n; ++i) s += std::exp(vals[i] - mx);
    return static_cast<float>(std::clamp(-(mx + std::log(s)), -50.0, 200.0));
}

std::optional<QuickRegion> objectSelect(const QuickSampler& sampler, int width, int height, Rect rect, const std::vector<bool>* inside)
{
    const Rect canvas{0, 0, width, height};
    const Rect drawn = rect;
    rect = rect.intersected(canvas);
    if (rect.w < 2 || rect.h < 2) return std::nullopt;
    const int margin = std::max(8, static_cast<int>(std::ceil(std::max(rect.w, rect.h) * 0.15)));
    const Rect window = Rect{rect.x - margin, rect.y - margin, rect.w + 2 * margin, rect.h + 2 * margin}.intersected(canvas);
    const int step = scaleFor(window, kObjectSelectWork);
    const Work im = sample(sampler, window, step);
    std::vector<uint8_t> trimap(im.px.size(), BG);
    bool anyBg = false;
    for (int y = 0; y < im.h; ++y)
        for (int x = 0; x < im.w; ++x) {
            // Le centre du bloc décide : dans le rectangle (et dans le lasso) ou non
            const int cx = window.x + x * step + step / 2, cy = window.y + y * step + step / 2;
            bool in = rect.contains(cx, cy);
            if (in && inside) in = (*inside)[static_cast<size_t>(cy - drawn.y) * drawn.w + (cx - drawn.x)];
            if (in) trimap[static_cast<size_t>(y) * im.w + x] = PR_FG;
            else anyBg = true;
        }
    if (!anyBg) { // le rectangle couvre toute l'image : un mince anneau extérieur est le fond
        const int ring = std::max(1, std::min(im.w, im.h) / 50);
        for (int y = 0; y < im.h; ++y)
            for (int x = 0; x < im.w; ++x)
                if (x < ring || y < ring || x + ring >= im.w || y + ring >= im.h) trimap[static_cast<size_t>(y) * im.w + x] = BG;
    }
    const auto models = grabcut(im, trimap, kObjectSelectIters);
    if (!models) return std::nullopt;
    std::vector<bool> low(trimap.size());
    for (size_t i = 0; i < trimap.size(); ++i) low[i] = isFg(trimap[i]);
    low = cleanMask(low, im.w, im.h, 0.1f);
    low = fillHolesByModel(low, im, models->first, models->second, 0.05f);
    return finish(sampler, window, step, low, im.w, im.h, &models->first, &models->second);
}

namespace {

// Croissance (4 voisins) sur les pixels de couleur proche de la moyenne de la zone et du voisin d'où l'on vient
std::vector<bool> growSimilar(const std::vector<Rgb>& lab, int w, int h, int sx, int sy, const std::vector<bool>& opaque, float edgeStep)
{
    constexpr float kMeanDist = 32;
    const auto dist = [](const Rgb& a, const Rgb& b) { return std::sqrt(d2(a, b)); };
    std::vector<bool> out(lab.size());
    const size_t s0 = static_cast<size_t>(sy) * w + sx;
    if (!opaque[s0]) return out;
    std::array<double, 3> sum{lab[s0][0], lab[s0][1], lab[s0][2]};
    double n = 1;
    std::vector<std::pair<int, int>> stack{{sx, sy}};
    out[s0] = true;
    while (!stack.empty()) {
        const auto [x, y] = stack.back();
        stack.pop_back();
        const Rgb c = lab[static_cast<size_t>(y) * w + x];
        const Rgb mean{static_cast<float>(sum[0] / n), static_cast<float>(sum[1] / n), static_cast<float>(sum[2] / n)};
        for (const auto& [nx, ny] : {std::pair{x - 1, y}, std::pair{x + 1, y}, std::pair{x, y - 1}, std::pair{x, y + 1}}) {
            if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
            const size_t i = static_cast<size_t>(ny) * w + nx;
            if (out[i] || !opaque[i]) continue;
            const Rgb& q = lab[i];
            if (dist(q, c) <= edgeStep && dist(q, mean) <= kMeanDist) {
                out[i] = true;
                for (int k = 0; k < 3; ++k) sum[static_cast<size_t>(k)] += q[static_cast<size_t>(k)];
                n += 1;
                stack.emplace_back(nx, ny);
            }
        }
    }
    return out;
}

std::vector<Rgb> box3(const std::vector<Rgb>& px, int w, int h)
{
    std::vector<Rgb> out(px.size());
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            Rgb acc{0, 0, 0};
            float n = 0;
            for (int yy = std::max(0, y - 1); yy < std::min(h, y + 2); ++yy)
                for (int xx = std::max(0, x - 1); xx < std::min(w, x + 2); ++xx) {
                    const Rgb& p = px[static_cast<size_t>(yy) * w + xx];
                    for (int k = 0; k < 3; ++k) acc[static_cast<size_t>(k)] += p[static_cast<size_t>(k)];
                    n += 1;
                }
            for (int k = 0; k < 3; ++k) out[static_cast<size_t>(y) * w + x][static_cast<size_t>(k)] = acc[static_cast<size_t>(k)] / n;
        }
    return out;
}

// Presque toute la zone est de la couleur du point de départ
bool mostlyOneColour(const std::vector<Rgb>& lab, const std::vector<bool>& grown, const Rgb& seed)
{
    size_t n = 0, same = 0;
    for (size_t i = 0; i < lab.size(); ++i)
        if (grown[i]) {
            ++n;
            same += d2(lab[i], seed) <= 4 * 4;
        }
    return same * 10 >= n * 9;
}

// sRGB (0 à 1) vers CIELAB (D65), L de 0 à 100, comme slic.rs de PhotoCraft
Rgb rgbToLab65(const Rgb& c)
{
    const auto lin = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    const float r = lin(c[0]), g = lin(c[1]), b = lin(c[2]);
    const float x = (0.4124564f * r + 0.3575761f * g + 0.1804375f * b) / 0.95047f;
    const float y = 0.2126729f * r + 0.7151522f * g + 0.072175f * b;
    const float z = (0.0193339f * r + 0.119192f * g + 0.9503041f * b) / 1.08883f;
    const auto f = [](float t) { return t > 0.008856f ? std::cbrt(t) : 7.787f * t + 16.f / 116.f; };
    const float fx = f(x), fy = f(y), fz = f(z);
    return {116 * fy - 16, 500 * (fx - fy), 200 * (fy - fz)};
}

// fine : croissance sur la copie non lissée, avec un pas de bord plus petit, pour un objet uni à peine contrasté
// (« Choisir un objet ») ; canvas est alors une fenêtre de document
std::optional<QuickRegion> objectIn(const QuickSampler& sampler, Rect document, Rect canvas, int px, int py, int step, bool fine, const Work& im)
{
    const int w = im.w, h = im.h;
    if (w < 2 || h < 2) return std::nullopt;
    std::vector<bool> opaque(im.px.size());
    for (size_t i = 0; i < opaque.size(); ++i) opaque[i] = im.alpha[i] >= 0.5f;
    std::vector<Rgb> lab = fine ? im.px : box3(box3(im.px, w, h), w, h);
    for (Rgb& c : lab) c = rgbToLab65(c); // le blanc de PhotoCraft : les écarts entre couleurs vives en dépendent
    const int sx = std::min(w - 1, (px - canvas.x) / step), sy = std::min(h - 1, (py - canvas.y) / step);
    const size_t s0 = static_cast<size_t>(sy) * w + sx;
    if (!opaque[s0]) return std::nullopt;
    const std::vector<bool> grown = growSimilar(lab, w, h, sx, sy, opaque, fine ? 5.f : 10.f);
    if (fine && !mostlyOneColour(lab, grown, lab[s0])) return std::nullopt; // un dégradé n'est pas un objet
    size_t count = 0, boundary = 0;
    int x0 = w, y0 = h, x1 = 0, y1 = 0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            if (!grown[static_cast<size_t>(y) * w + x]) continue;
            ++count;
            if (x == 0 || x + 1 == w || y == 0 || y + 1 == h) ++boundary;
            // Coupée par le bord de la fenêtre : ce n'est pas le contour de l'objet
            if (fine && ((x == 0 && canvas.x > document.x) || (y == 0 && canvas.y > document.y) || (x + 1 == w && canvas.right() < document.right()) ||
                         (y + 1 == h && canvas.bottom() < document.bottom())))
                return std::nullopt;
            x0 = std::min(x0, x);
            y0 = std::min(y0, y);
            x1 = std::max(x1, x + 1);
            y1 = std::max(y1, y + 1);
        }
    // Le fond (la zone touche presque tout le bord) n'est pas un objet
    if (boundary * 2 >= static_cast<size_t>(2 * w + 2 * h - 4) || count < 4) return std::nullopt;
    const int pad = std::max(2, std::max(x1 - x0, y1 - y0) / 6);
    const int bx0 = std::max(0, x0 - pad), by0 = std::max(0, y0 - pad), bx1 = std::min(w, x1 + pad), by1 = std::min(h, y1 + pad);
    std::vector<uint8_t> trimap(im.px.size(), BG);
    bool anyBg = false;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * w + x;
            const bool in = x >= bx0 && x < bx1 && y >= by0 && y < by1;
            if (grown[i]) trimap[i] = PR_FG;
            else if (!opaque[i] || !in) {
                trimap[i] = BG;
                anyBg = true;
            } else trimap[i] = PR_BG;
        }
    if (!anyBg)
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if ((x == 0 || y == 0 || x + 1 == w || y + 1 == h) && !(x == sx && y == sy)) trimap[static_cast<size_t>(y) * w + x] = BG;
    trimap[s0] = FG;
    const auto models = grabcut(im, trimap, 5);
    if (!models) return std::nullopt;
    std::vector<bool> low(trimap.size());
    for (size_t i = 0; i < trimap.size(); ++i) low[i] = isFg(trimap[i]);
    low = keepSeeded(low, s0, w, h);
    low = cleanMask(low, w, h, 0.1f);
    low = fillHolesByModel(low, im, models->first, models->second, 0.05f);
    return finish(sampler, canvas, step, low, w, h, &models->first, &models->second);
}

std::optional<QuickRegion> objectAtTuned(const QuickSampler& sampler, int width, int height, float x, float y, bool fine, const Work* whole = nullptr)
{
    if (width < 4 || height < 4 || !std::isfinite(x) || !std::isfinite(y)) return std::nullopt;
    const int px = static_cast<int>(std::floor(x)), py = static_cast<int>(std::floor(y));
    const Rect canvas{0, 0, width, height};
    if (!canvas.contains(px, py)) return std::nullopt;
    {
        std::vector<std::array<float, 4>> one;
        sampler({px, py, 1, 1}, one);
        if (one.empty() || one[0][3] < 0.5f) return std::nullopt;
    }
    int step = scaleFor(canvas, kObjectAtWork);
    Work work;
    if (!whole) {
        work = sample(sampler, canvas, step);
        whole = &work;
    }
    if (auto r = objectIn(sampler, canvas, canvas, px, py, step, fine, *whole)) return r;
    // Un petit objet se perd dans la copie réduite : recherche plus fine autour du point
    const int side = static_cast<int>(std::sqrt(static_cast<double>(kObjectAtWork)));
    while (step > 1) {
        step = std::max(1, step / 4);
        const int half = side * step / 2;
        const Rect window = Rect{px - half, py - half, 2 * half, 2 * half}.intersected(canvas);
        if (window.w < 4 || window.h < 4) continue;
        if (auto r = objectIn(sampler, canvas, window, px, py, step, fine, sample(sampler, window, step))) return r;
    }
    return std::nullopt;
}

} // namespace

bool objectCovers(const QuickRegion& r, int x, int y)
{
    return r.bounds.contains(x, y) && r.coverage[static_cast<size_t>(y - r.bounds.y) * r.bounds.w + (x - r.bounds.x)] >= 128;
}

std::optional<QuickRegion> objectAt(const QuickSampler& sampler, int width, int height, float x, float y)
{
    return objectAtTuned(sampler, width, height, x, y, false);
}

QuickRegion wholeObjectArea(int width, int height)
{
    return {{0, 0, width, height}, std::vector<uint8_t>(static_cast<size_t>(width) * static_cast<size_t>(height), 254)};
}

std::optional<QuickRegion> objectAreaAt(const Plane& layer, const DocumentColor& color, int width, int height, int x, int y)
{
    const Rect canvas{0, 0, width, height};
    if (!canvas.contains(x, y)) return std::nullopt;
    // Pleine résolution et valeurs exactes : une copie réduite joindrait deux objets séparés d'un seul pixel
    const size_t n = static_cast<size_t>(color.format.channels()), w = static_cast<size_t>(width);
    std::vector<float> row(w * n), first;
    std::vector<bool> opaque(w * static_cast<size_t>(height));
    bool flat = true, any = false;
    for (int yy = 0; yy < height; ++yy) {
        readNative(layer.pixels, color, {-layer.x, yy - layer.y, width, 1}, row.data());
        if (first.empty()) first.assign(row.begin(), row.begin() + static_cast<std::ptrdiff_t>(n));
        for (size_t xx = 0; xx < w; ++xx) {
            const auto px = row.begin() + static_cast<std::ptrdiff_t>(xx * n);
            const bool on = px[static_cast<std::ptrdiff_t>(n) - 1] >= 0.5f;
            opaque[static_cast<size_t>(yy) * w + xx] = on;
            any = any || on;
            flat = flat && on && std::equal(first.begin(), first.end(), px);
        }
    }
    if (flat) return wholeObjectArea(width, height);
    if (!any || opaque[static_cast<size_t>(y) * w + static_cast<size_t>(x)] || components(opaque, width, height, true).second.size() != 2) return std::nullopt;
    QuickRegion area = wholeObjectArea(width, height);
    for (size_t i = 0; i < opaque.size(); ++i)
        if (opaque[i]) area.coverage[i] = 0;
    return area;
}

namespace {

// Superpixels SLIC (Achanta et al., PAMI 2012) : k-moyennes en Lab + xy dans une fenêtre 2S × 2S
std::vector<uint32_t> slic(const std::vector<Rgb>& lab, int w, int h, int target, float compactness, int iters, int& count)
{
    const size_t n = static_cast<size_t>(w) * h;
    const float s = std::max(1.f, std::sqrt(static_cast<float>(n) / static_cast<float>(std::max(1, target))));
    const auto at = [&](int x, int y) { return lab[static_cast<size_t>(std::min(y, h - 1)) * w + std::min(x, w - 1)]; };
    const auto grad = [&](int x, int y) { return d2(at(std::max(0, x - 1), y), at(x + 1, y)) + d2(at(x, std::max(0, y - 1)), at(x, y + 1)); };
    std::vector<std::array<float, 5>> centers;
    for (float y = s / 2; y < static_cast<float>(h); y += s)
        for (float x = s / 2; x < static_cast<float>(w); x += s) {
            const int cx = static_cast<int>(x), cy = static_cast<int>(y);
            int bx = cx, by = cy;
            float bg = 1e30f;
            for (int yy = std::max(0, cy - 1); yy <= std::min(h - 1, cy + 1); ++yy)
                for (int xx = std::max(0, cx - 1); xx <= std::min(w - 1, cx + 1); ++xx)
                    if (const float g = grad(xx, yy); g < bg) {
                        bx = xx;
                        by = yy;
                        bg = g;
                    }
            const Rgb& c = lab[static_cast<size_t>(by) * w + bx];
            centers.push_back({c[0], c[1], c[2], static_cast<float>(bx), static_cast<float>(by)});
        }
    std::vector<uint32_t> labels(n, UINT32_MAX);
    std::vector<float> dist(n);
    const float wxy = (compactness / s) * (compactness / s);
    const int r = static_cast<int>(std::ceil(s));
    for (int it = 0; it < std::max(1, iters); ++it) {
        std::fill(dist.begin(), dist.end(), 1e30f);
        for (size_t k = 0; k < centers.size(); ++k) {
            const auto& c = centers[k];
            const int cx = static_cast<int>(std::lround(c[3])), cy = static_cast<int>(std::lround(c[4]));
            for (int yy = std::max(0, cy - r); yy < std::min(h, cy + r + 1); ++yy)
                for (int xx = std::max(0, cx - r); xx < std::min(w, cx + r + 1); ++xx) {
                    const size_t i = static_cast<size_t>(yy) * w + xx;
                    const float dx = static_cast<float>(xx) - c[3], dy = static_cast<float>(yy) - c[4];
                    const float d = d2(lab[i], {c[0], c[1], c[2]}) + (dx * dx + dy * dy) * wxy;
                    if (d < dist[i]) {
                        dist[i] = d;
                        labels[i] = static_cast<uint32_t>(k);
                    }
                }
        }
        std::vector<std::array<double, 6>> sums(centers.size(), {0, 0, 0, 0, 0, 0});
        for (size_t i = 0; i < n; ++i) {
            if (labels[i] == UINT32_MAX) continue;
            auto& sm = sums[labels[i]];
            for (int k = 0; k < 3; ++k) sm[static_cast<size_t>(k)] += lab[i][static_cast<size_t>(k)];
            sm[3] += static_cast<double>(i % static_cast<size_t>(w));
            sm[4] += static_cast<double>(i / static_cast<size_t>(w));
            sm[5] += 1;
        }
        for (size_t k = 0; k < centers.size(); ++k)
            if (sums[k][5] > 0)
                for (int j = 0; j < 5; ++j) centers[k][static_cast<size_t>(j)] = static_cast<float>(sums[k][static_cast<size_t>(j)] / sums[k][5]);
    }
    for (size_t i = 0; i < n; ++i)
        if (labels[i] == UINT32_MAX) labels[i] = i > 0 ? labels[i - 1] : 0;
    // Connexité : les morceaux trop petits rejoignent le voisin déjà étiqueté
    const size_t minSize = static_cast<size_t>(s * s / 4);
    std::vector<uint32_t> out(n, UINT32_MAX);
    uint32_t next = 0;
    std::vector<size_t> comp;
    for (size_t st = 0; st < n; ++st) {
        if (out[st] != UINT32_MAX) continue;
        const size_t sx = st % static_cast<size_t>(w), sy = st / static_cast<size_t>(w);
        std::optional<uint32_t> adj;
        if (sx > 0 && out[st - 1] != UINT32_MAX) adj = out[st - 1];
        if (sy > 0 && out[st - static_cast<size_t>(w)] != UINT32_MAX) adj = out[st - static_cast<size_t>(w)];
        comp.assign(1, st);
        out[st] = next;
        for (size_t k = 0; k < comp.size(); ++k) {
            const size_t i = comp[k], x = i % static_cast<size_t>(w), y = i / static_cast<size_t>(w);
            const size_t nb[4] = {x > 0 ? i - 1 : SIZE_MAX, x + 1 < static_cast<size_t>(w) ? i + 1 : SIZE_MAX, y > 0 ? i - static_cast<size_t>(w) : SIZE_MAX,
                                  y + 1 < static_cast<size_t>(h) ? i + static_cast<size_t>(w) : SIZE_MAX};
            for (size_t j : nb)
                if (j != SIZE_MAX && out[j] == UINT32_MAX && labels[j] == labels[st]) {
                    out[j] = next;
                    comp.push_back(j);
                }
        }
        if (adj && comp.size() < minSize)
            for (size_t i : comp) out[i] = *adj;
        else ++next;
    }
    count = static_cast<int>(next);
    return out;
}

float otsu(const std::vector<float>& v);

// De 0 à 1 : combien la classe nette (au-dessus du seuil d'Otsu) tient moins au bord de l'image que la classe floue
float sharpClassIsSubject(const std::vector<float>& sharp, const std::vector<uint32_t>& labels, const std::vector<float>& wbg)
{
    const float t = otsu(sharp);
    std::array<double, 2> sum{}, n{};
    for (size_t i = 0; i < sharp.size(); ++i) {
        const size_t k = sharp[i] >= t;
        sum[k] += wbg[labels[i]];
        n[k] += 1;
    }
    if (n[0] <= 0 || n[1] <= 0) return 0;
    return std::clamp(static_cast<float>(sum[0] / n[0] - sum[1] / n[1]) / 0.25f, 0.f, 1.f);
}

// Mêle la netteté moyenne de chaque superpixel à la saillance out, pour moitié au plus, quand l'image se partage
// en une partie nette et une partie floue : un sujet net se détache d'un fond flou de mêmes couleurs
void blendSharpness(std::vector<float>& out, const Work& im, const std::vector<uint32_t>& labels, const std::vector<float>& wbg)
{
    const std::vector<float> sharp = focusSharpness(im.px, im.w, im.h, 0);
    const float split = focusSplit(sharp);
    if (split <= 0) return;
    const float share = 0.5f * split * sharpClassIsSubject(sharp, labels, wbg);
    if (share <= 0) return;
    std::vector<float> sum(wbg.size(), 0), n(wbg.size(), 0);
    for (size_t i = 0; i < out.size(); ++i) {
        sum[labels[i]] += sharp[i];
        n[labels[i]] += 1;
    }
    for (size_t i = 0; i < out.size(); ++i) {
        const size_t l = labels[i];
        out[i] = (1 - share) * out[i] + share * sum[l] / std::max(n[l], 1.f) * (1 - 0.5f * wbg[l]);
    }
}

// Saillance de chaque pixel, de 0 à 1
std::vector<float> saliency(const Work& im)
{
    constexpr float kSigmaClr = 10, kSigmaSpa = 0.25f;
    const int w = im.w, h = im.h;
    std::vector<Rgb> lab(im.px.size());
    for (size_t i = 0; i < lab.size(); ++i) lab[i] = rgbToLab65(im.px[i]);
    int n = 0;
    const std::vector<uint32_t> sp = slic(lab, w, h, std::clamp(w * h / 150, 16, 400), 10, 8, n);
    std::vector<std::array<double, 3>> mean(static_cast<size_t>(n), {0, 0, 0});
    std::vector<std::array<double, 2>> pos(static_cast<size_t>(n), {0, 0});
    std::vector<double> cnt(static_cast<size_t>(n), 0);
    std::vector<bool> onBorder(static_cast<size_t>(n));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t l = sp[static_cast<size_t>(y) * w + x];
            for (int k = 0; k < 3; ++k) mean[l][static_cast<size_t>(k)] += lab[static_cast<size_t>(y) * w + x][static_cast<size_t>(k)];
            pos[l][0] += static_cast<double>(x) / w;
            pos[l][1] += static_cast<double>(y) / h;
            cnt[l] += 1;
            if (x == 0 || y == 0 || x + 1 == w || y + 1 == h) onBorder[l] = true;
        }
    std::vector<Rgb> m(static_cast<size_t>(n));
    std::vector<std::array<float, 2>> ps(static_cast<size_t>(n));
    for (size_t l = 0; l < static_cast<size_t>(n); ++l) {
        const double c = std::max(1.0, cnt[l]);
        m[l] = {static_cast<float>(mean[l][0] / c), static_cast<float>(mean[l][1] / c), static_cast<float>(mean[l][2] / c)};
        ps[l] = {static_cast<float>(pos[l][0] / c), static_cast<float>(pos[l][1] / c)};
    }
    const auto dapp = [&](size_t a, size_t b) { return std::sqrt(d2(m[a], m[b])); };
    std::vector<std::vector<size_t>> adj(static_cast<size_t>(n));
    const auto link = [&](size_t a, size_t b) {
        if (a == b || std::find(adj[a].begin(), adj[a].end(), b) != adj[a].end()) return;
        adj[a].push_back(b);
        adj[b].push_back(a);
    };
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t l = sp[static_cast<size_t>(y) * w + x];
            if (x + 1 < w) link(l, sp[static_cast<size_t>(y) * w + x + 1]);
            if (y + 1 < h) link(l, sp[static_cast<size_t>(y + 1) * w + x]);
        }
    // Connexité au bord, par les distances géodésiques de couleur (Dijkstra depuis chaque région)
    std::vector<float> wbg(static_cast<size_t>(n)), geo(static_cast<size_t>(n));
    for (size_t p = 0; p < static_cast<size_t>(n); ++p) {
        std::fill(geo.begin(), geo.end(), std::numeric_limits<float>::infinity());
        geo[p] = 0;
        std::vector<std::pair<float, size_t>> heap{{0.f, p}};
        const auto cmp = [](const auto& a, const auto& b) { return a.first > b.first; };
        while (!heap.empty()) {
            std::pop_heap(heap.begin(), heap.end(), cmp);
            const auto [d, u] = heap.back();
            heap.pop_back();
            if (d > geo[u]) continue;
            for (size_t v : adj[u])
                if (const float nd = d + dapp(u, v); nd < geo[v]) {
                    geo[v] = nd;
                    heap.emplace_back(nd, v);
                    std::push_heap(heap.begin(), heap.end(), cmp);
                }
        }
        float area = 0, len = 0;
        for (size_t q = 0; q < static_cast<size_t>(n); ++q) {
            const float s = std::exp(-geo[q] * geo[q] / (2 * kSigmaClr * kSigmaClr));
            area += s;
            if (onBorder[q]) len += s;
        }
        const float bnd = len / std::sqrt(std::max(area, 1e-6f));
        wbg[p] = 1 - std::exp(-bnd * bnd / 2);
    }
    // Contraste pondéré par le fond
    std::vector<float> wfg(static_cast<size_t>(n));
    float mx = 1e-6f;
    for (size_t p = 0; p < static_cast<size_t>(n); ++p) {
        float s = 0;
        for (size_t q = 0; q < static_cast<size_t>(n); ++q) {
            const float dx = ps[p][0] - ps[q][0], dy = ps[p][1] - ps[q][1];
            s += dapp(p, q) * std::exp(-(dx * dx + dy * dy) / (2 * kSigmaSpa * kSigmaSpa)) * wbg[q];
        }
        wfg[p] = s;
        mx = std::max(mx, s);
    }
    for (float& v : wfg) v /= mx;
    // Optimisation de la saillance (Gauss-Seidel)
    std::vector<std::vector<float>> wij(static_cast<size_t>(n));
    for (size_t p = 0; p < static_cast<size_t>(n); ++p)
        for (size_t q : adj[p]) wij[p].push_back(std::exp(-dapp(p, q) * dapp(p, q) / (2 * kSigmaClr * kSigmaClr)) + 0.1f);
    std::vector<float> s = wfg;
    for (int it = 0; it < 200; ++it)
        for (size_t p = 0; p < static_cast<size_t>(n); ++p) {
            float num = wfg[p], den = wbg[p] + wfg[p];
            for (size_t k = 0; k < adj[p].size(); ++k) {
                num += wij[p][k] * s[adj[p][k]];
                den += wij[p][k];
            }
            s[p] = num / std::max(den, 1e-6f);
        }
    // Saillance « frequency-tuned » : écart de l'image légèrement floutée à sa couleur moyenne
    std::array<double, 3> all{0, 0, 0};
    for (const Rgb& c : lab)
        for (int k = 0; k < 3; ++k) all[static_cast<size_t>(k)] += c[static_cast<size_t>(k)];
    const Rgb meanAll{static_cast<float>(all[0] / lab.size()), static_cast<float>(all[1] / lab.size()), static_cast<float>(all[2] / lab.size())};
    std::vector<Rgb> cur = lab, tmp(lab.size());
    for (int pass = 0; pass < 2; ++pass) {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const Rgb &l = cur[static_cast<size_t>(y) * w + std::max(0, x - 1)], &c = cur[static_cast<size_t>(y) * w + x], &r = cur[static_cast<size_t>(y) * w + std::min(w - 1, x + 1)];
                for (int k = 0; k < 3; ++k) tmp[static_cast<size_t>(y) * w + x][static_cast<size_t>(k)] = (l[static_cast<size_t>(k)] + 2 * c[static_cast<size_t>(k)] + r[static_cast<size_t>(k)]) / 4;
            }
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const Rgb &u = tmp[static_cast<size_t>(std::max(0, y - 1)) * w + x], &c = tmp[static_cast<size_t>(y) * w + x], &d = tmp[static_cast<size_t>(std::min(h - 1, y + 1)) * w + x];
                for (int k = 0; k < 3; ++k) cur[static_cast<size_t>(y) * w + x][static_cast<size_t>(k)] = (u[static_cast<size_t>(k)] + 2 * c[static_cast<size_t>(k)] + d[static_cast<size_t>(k)]) / 4;
            }
    }
    std::vector<float> ft(lab.size());
    float ftmax = 1e-6f;
    for (size_t i = 0; i < lab.size(); ++i) ftmax = std::max(ftmax, ft[i] = std::sqrt(d2(cur[i], meanAll)));
    const auto [smin, smax] = std::minmax_element(s.begin(), s.end());
    const float srange = std::max(*smax - *smin, 1e-6f);
    std::vector<float> out(lab.size());
    for (size_t i = 0; i < lab.size(); ++i) out[i] = 0.75f * (s[sp[i]] - *smin) / srange + 0.25f * ft[i] / ftmax;
    blendSharpness(out, im, sp, wbg);
    const auto [lo, hi] = std::minmax_element(out.begin(), out.end());
    const float lov = *lo, range = std::max(*hi - *lo, 1e-6f);
    for (float& v : out) v = (v - lov) / range;
    return out;
}

// Seuil d'Otsu de valeurs de 0 à 1 (256 cases)
float otsu(const std::vector<float>& v)
{
    std::array<uint64_t, 256> hist{};
    for (float x : v) ++hist[static_cast<size_t>(std::lround(std::clamp(x, 0.f, 1.f) * 255))];
    const double total = static_cast<double>(v.size());
    double sum = 0;
    for (size_t i = 0; i < 256; ++i) sum += static_cast<double>(i) * static_cast<double>(hist[i]);
    double wb = 0, sb = 0, best = -1;
    size_t bt = 0;
    for (size_t t = 0; t < 256; ++t) {
        wb += static_cast<double>(hist[t]);
        if (wb == 0) continue;
        const double wf = total - wb;
        if (wf == 0) break;
        sb += static_cast<double>(t) * static_cast<double>(hist[t]);
        const double mb = sb / wb, mf = (sum - sb) / wf, between = wb * wf * (mb - mf) * (mb - mf);
        if (between > best) {
            best = between;
            bt = t;
        }
    }
    return (static_cast<float>(bt) + 0.5f) / 255;
}

// Les parties du sujet : au moins un cinquième de la plus grande, ou plus petites mais proches d'elle
std::vector<bool> keepMainAndNearby(const std::vector<bool>& mask, int w, int h)
{
    const auto [lab, sizes] = components(mask, w, h, true);
    size_t main = 0, largest = 0;
    for (size_t i = 1; i < sizes.size(); ++i)
        if (sizes[i] > largest) {
            largest = sizes[i];
            main = i;
        }
    if (!main) return std::vector<bool>(mask.size());
    std::vector<std::array<int, 4>> box(sizes.size(), {w, h, 0, 0});
    for (size_t i = 0; i < lab.size(); ++i) {
        auto& b = box[lab[i]];
        const int x = static_cast<int>(i % static_cast<size_t>(w)), y = static_cast<int>(i / static_cast<size_t>(w));
        b = {std::min(b[0], x), std::min(b[1], y), std::max(b[2], x), std::max(b[3], y)};
    }
    const auto& mb = box[main];
    const int margin = static_cast<int>(std::ceil(std::max(mb[2] - mb[0] + 1, mb[3] - mb[1] + 1) * 0.15));
    std::vector<bool> near(sizes.size());
    for (int y = std::max(0, mb[1] - margin); y <= std::min(h - 1, mb[3] + margin); ++y)
        for (int x = std::max(0, mb[0] - margin); x <= std::min(w - 1, mb[2] + margin); ++x) near[lab[static_cast<size_t>(y) * w + x]] = true;
    const size_t big = static_cast<size_t>(std::ceil(static_cast<double>(largest) * 0.2)),
                 speck = std::max<size_t>(4, static_cast<size_t>(std::ceil(static_cast<double>(largest) * 0.005)));
    std::vector<bool> keep(sizes.size());
    for (size_t l = 1; l < sizes.size(); ++l) {
        if (l == main || sizes[l] >= big) {
            keep[l] = true;
            continue;
        }
        const auto& b = box[l];
        const int bw = b[2] - b[0] + 1, bh = b[3] - b[1] + 1;
        const bool hStrip = (b[0] == 0 || b[2] + 1 == w) && bh < h * 12 / 100 && bw >= bh * 2;
        const bool vStrip = (b[1] == 0 || b[3] + 1 == h) && bw < w * 12 / 100 && bh >= bw * 2;
        keep[l] = sizes[l] >= speck && near[l] && !(hStrip || vStrip);
    }
    std::vector<bool> out(mask.size());
    for (size_t i = 0; i < lab.size(); ++i) out[i] = lab[i] && keep[lab[i]];
    return out;
}

// Rectangle de blob agrandi de 15 % de son grand côté (au moins 4) : x0, y0, x1, y1 inclus
std::optional<std::array<int, 4>> marginBox(const std::vector<bool>& blob, int w, int h)
{
    int x0 = w, y0 = h, x1 = -1, y1 = -1;
    for (size_t i = 0; i < blob.size(); ++i)
        if (blob[i]) {
            const int x = static_cast<int>(i % static_cast<size_t>(w)), y = static_cast<int>(i / static_cast<size_t>(w));
            x0 = std::min(x0, x);
            y0 = std::min(y0, y);
            x1 = std::max(x1, x);
            y1 = std::max(y1, y);
        }
    if (x1 < x0) return std::nullopt;
    const int margin = std::max(4, static_cast<int>(std::ceil(std::max(x1 - x0 + 1, y1 - y0 + 1) * 0.15)));
    return std::array<int, 4>{std::max(0, x0 - margin), std::max(0, y0 - margin), std::min(w - 1, x1 + margin), std::min(h - 1, y1 + margin)};
}

// Modèle de couleurs d'un ensemble de pixels et sa limite : 99e centile de −ln p, plus 4
std::optional<std::pair<Gmm, float>> fitBackdrop(const std::vector<Rgb>& samples)
{
    auto model = Gmm::fit(subsample(samples, kMaxSamples), kComponents);
    if (!model) return std::nullopt;
    std::vector<float> costs(samples.size());
    for (size_t i = 0; i < samples.size(); ++i) costs[i] = model->negLog(samples[i]);
    std::sort(costs.begin(), costs.end());
    const size_t k = costs.size() * 99 / 100;
    if (k >= costs.size()) return std::nullopt;
    return std::pair{std::move(*model), costs[k] + 4};
}

// Pixels du cadre qui appartiennent au sujet coupé par le bord (un buste coupé par le bas)
std::vector<bool> subjectAtEdge(const Work& im, const std::vector<bool>& blob, int frame, const std::array<int, 4>& near, const std::function<bool(size_t)>& edge)
{
    const int w = im.w, h = im.h;
    const auto on = [&](size_t i, int side) {
        const int x = static_cast<int>(i % static_cast<size_t>(w)), y = static_cast<int>(i / static_cast<size_t>(w));
        switch (side) {
        case 0: return y < frame;
        case 1: return y + frame >= h;
        case 2: return x < frame;
        default: return x + frame >= w;
        }
    };
    std::vector<Rgb> subjectSamples;
    for (size_t i = 0; i < blob.size(); ++i)
        if (blob[i]) subjectSamples.push_back(im.px[i]);
    const auto subjectModel = fitBackdrop(subjectSamples);
    std::vector<bool> odd(im.px.size());
    for (int side = 0; side < 4; ++side) {
        std::vector<Rgb> others;
        for (size_t i = 0; i < im.px.size(); ++i)
            if (edge(i) && !on(i, side)) others.push_back(im.px[i]);
        const auto model = fitBackdrop(others);
        if (!model) continue;
        for (size_t i = 0; i < odd.size(); ++i)
            if (!odd[i] && edge(i) && on(i, side) && model->first.negLog(im.px[i]) > model->second) odd[i] = true;
    }
    const auto [lab, sizes] = components(odd, w, h, true);
    const size_t min = std::max<size_t>(4, static_cast<size_t>(frame * frame / 2));
    std::vector<std::array<int, 4>> bounds(sizes.size(), {w, h, 0, 0});
    std::vector<size_t> matching(sizes.size(), 0);
    for (size_t i = 0; i < lab.size(); ++i) {
        if (!lab[i]) continue;
        auto& b = bounds[lab[i]];
        const int x = static_cast<int>(i % static_cast<size_t>(w)), y = static_cast<int>(i / static_cast<size_t>(w));
        b = {std::min(b[0], x), std::min(b[1], y), std::max(b[2], x), std::max(b[3], y)};
        if (subjectModel && subjectModel->first.negLog(im.px[i]) <= subjectModel->second) ++matching[lab[i]];
    }
    std::vector<bool> released(sizes.size());
    for (size_t l = 1; l < sizes.size(); ++l) {
        if (sizes[l] < min) continue;
        const auto& b = bounds[l];
        const bool wideH = (b[1] == 0 || b[3] + 1 == h) && b[2] - b[0] + 1 >= 2 * frame && b[0] <= near[2] && b[2] >= near[0];
        const bool wideV = (b[0] == 0 || b[2] + 1 == w) && b[3] - b[1] + 1 >= 2 * frame && b[1] <= near[3] && b[3] >= near[1];
        released[l] = wideH || wideV || matching[l] >= (sizes[l] + 1) / 2;
    }
    std::vector<bool> out(lab.size());
    for (size_t i = 0; i < lab.size(); ++i) out[i] = lab[i] && released[lab[i]];
    return out;
}

// Seconde passe : GrabCut avec un modèle du seul fond
std::optional<std::tuple<std::vector<bool>, Gmm, Gmm>> backdropPass(const Work& im, const std::vector<bool>& blob)
{
    const int w = im.w, h = im.h;
    const auto near = marginBox(blob, w, h);
    if (!near) return std::nullopt;
    const int frame = std::max(2, static_cast<int>(std::lround(std::min(w, h) * 0.06)));
    const auto edge = [&](size_t i) {
        const int x = static_cast<int>(i % static_cast<size_t>(w)), y = static_cast<int>(i / static_cast<size_t>(w));
        const bool inFrame = x < frame || y < frame || x + frame >= w || y + frame >= h;
        const bool nearBlob = x >= (*near)[0] && x <= (*near)[2] && y >= (*near)[1] && y <= (*near)[3];
        return inFrame && !nearBlob;
    };
    const std::vector<bool> released = subjectAtEdge(im, blob, frame, *near, edge);
    std::vector<Rgb> samples;
    for (size_t i = 0; i < im.px.size(); ++i)
        if (edge(i) && !released[i]) samples.push_back(im.px[i]);
    const auto backdrop = fitBackdrop(samples);
    if (!backdrop) return std::nullopt;
    std::vector<uint8_t> trimap(im.px.size());
    for (size_t i = 0; i < trimap.size(); ++i)
        trimap[i] = edge(i) && !released[i] ? BG : (blob[i] || backdrop->first.negLog(im.px[i]) > backdrop->second) ? PR_FG : PR_BG;
    auto models = grabcut(im, trimap, 4);
    if (!models) return std::nullopt;
    std::vector<bool> cut(trimap.size());
    for (size_t i = 0; i < trimap.size(); ++i) cut[i] = isFg(trimap[i]);
    // Les parties qui touchent le résultat de la première passe
    const auto [lab, sizes] = components(cut, w, h, true);
    std::vector<bool> keep(sizes.size());
    for (size_t i = 0; i < lab.size(); ++i)
        if (blob[i] && lab[i]) keep[lab[i]] = true;
    std::vector<bool> low(cut.size());
    bool any = false;
    for (size_t i = 0; i < lab.size(); ++i) any = (low[i] = lab[i] && keep[lab[i]]) || any;
    if (!any) return std::nullopt;
    return std::tuple{std::move(low), std::move(models->first), std::move(models->second)};
}

} // namespace

namespace {

// Côté droit du contour le plus court regardé, et longueur sur laquelle le contour doit continuer après ses deux bouts
constexpr int MIN_SIDE = 4;

// Morceau droit du contour d'une région, en pixels de sa boîte : entre les lignes across - 1 et across, de start à end
struct Side {
    bool horizontal;
    int across, start, end;
};

// Côtés d'au moins MIN_SIDE pixels qui finissent au bord de la boîte ou à un coin dont l'autre côté est aussi long
std::vector<Side> straightSides(const std::vector<uint8_t>& mask, int w, int h)
{
    // Contour entre un pixel et celui d'avant : 0 sans contour, sinon lequel des deux est sélectionné
    const auto step = [&](bool horizontal, int across, int along) {
        const int x = horizontal ? along : across, y = horizontal ? across : along;
        const size_t i = static_cast<size_t>(y) * w + x, before = i - static_cast<size_t>(horizontal ? w : 1);
        return int(mask[i] > 127) - int(mask[before] > 127);
    };
    std::vector<Side> sides;
    for (const bool horizontal : {true, false}) {
        const int len = horizontal ? w : h, lines = horizontal ? h : w;
        const auto corner = [&](int across, int along) {
            if (along == 0 || along == len) return true;
            const auto runs = [&](int from, int to, int first) {
                const int d = step(!horizontal, along, first);
                if (!d) return false;
                for (int c = from; c < to; ++c)
                    if (step(!horizontal, along, c) != d) return false;
                return true;
            };
            const bool after = across + MIN_SIDE <= lines && runs(across, across + MIN_SIDE, across);
            const bool before = across >= MIN_SIDE && runs(across - MIN_SIDE, across, across - 1);
            return after != before;
        };
        for (int across = 1; across < lines; ++across)
            for (int start = 0; start < len;) {
                const int d = step(horizontal, across, start);
                int end = start + 1;
                while (end < len && step(horizontal, across, end) == d) ++end;
                if (d && end - start >= MIN_SIDE && corner(across, start) && corner(across, end)) sides.push_back({horizontal, across, start, end});
                start = end;
            }
    }
    return sides;
}

// L'image change-t-elle d'un coup tout le long du côté : le pas du dernier pixel dehors au premier dedans vaut au moins
// dix fois ce que le pixel suivant ajoute de part et d'autre
bool isHardStep(const QuickSampler& sampler, Rect canvas, Rect box, const Side& s)
{
    const Rect strip = (s.horizontal ? Rect{box.x + s.start, box.y + s.across - 2, s.end - s.start, 4}
                                     : Rect{box.x + s.across - 2, box.y + s.start, 4, s.end - s.start}).intersected(canvas);
    const Work im = sample(sampler, strip, 1);
    // Au bord du document, la ligne à deux pixels répète la plus proche
    const int first = s.horizontal ? strip.y : strip.x, last = (s.horizontal ? strip.bottom() : strip.right()) - 1;
    const int at = (s.horizontal ? box.y : box.x) + s.across;
    const auto px = [&](int along, int line) {
        const int l = std::clamp(line, first, last) - first;
        return s.horizontal ? im.px[static_cast<size_t>(l) * im.w + along] : im.px[static_cast<size_t>(along) * im.w + l];
    };
    const auto diff = [](const Rgb& a, const Rgb& b) { return std::max({std::abs(a[0] - b[0]), std::abs(a[1] - b[1]), std::abs(a[2] - b[2])}); };
    for (int a = 0; a < s.end - s.start; ++a) {
        const float edge = diff(px(a, at - 1), px(a, at));
        const float beside = std::max(diff(px(a, at - 2), px(a, at - 1)), diff(px(a, at), px(a, at + 1)));
        if (edge <= 0 || beside * 10 > edge) return false;
    }
    return true;
}

// Retire le lissage d'un pixel de finish() le long des côtés droits où l'image passe d'une couleur à l'autre sans pixel
// entre les deux : la sélection finit juste à l'objet (PhotoCraft #31679). Bords doux, inclinés et courbes restent lissés
void crispStraightEdges(const QuickSampler& sampler, Rect canvas, QuickRegion& region)
{
    const int w = region.bounds.w, h = region.bounds.h;
    std::vector<uint8_t>& mask = region.coverage;
    std::vector<Side> sides = straightSides(mask, w, h);
    std::erase_if(sides, [&](const Side& s) { return !isHardStep(sampler, canvas, region.bounds, s); });
    if (sides.empty()) return;
    // Par pixel : son bord du haut (1) ou de gauche (2) est sur un de ces côtés
    std::vector<uint8_t> hard(mask.size());
    for (const Side& s : sides)
        for (int a = s.start; a < s.end; ++a) {
            if (s.horizontal) hard[static_cast<size_t>(s.across) * w + a] |= 1;
            else hard[static_cast<size_t>(a) * w + s.across] |= 2;
        }
    const auto selected = [&](int x, int y) { return mask[static_cast<size_t>(y) * w + x] > 127; };
    // Le lissage mêle un pixel à ses 3 × 3 voisins : il part là où tout le contour entre eux est sur des côtés nets
    const auto onlyHard = [&](int x, int y) {
        const int x0 = std::max(x - 1, 0), y0 = std::max(y - 1, 0), x1 = std::min(x + 1, w - 1), y1 = std::min(y + 1, h - 1);
        for (int ny = y0; ny <= y1; ++ny)
            for (int nx = x0; nx <= x1; ++nx) {
                const bool v = selected(nx, ny);
                const uint8_t e = hard[static_cast<size_t>(ny) * w + nx];
                if (ny != y0 && selected(nx, ny - 1) != v && !(e & 1)) return false;
                if (nx != x0 && selected(nx - 1, ny) != v && !(e & 2)) return false;
            }
        return true;
    };
    for (const Side& s : sides)
        for (int a = std::max(s.start - 1, 0); a < std::min(s.end + 1, s.horizontal ? w : h); ++a)
            for (const int b : {s.across - 1, s.across}) {
                const int x = s.horizontal ? a : b, y = s.horizontal ? b : a;
                // Reste de son côté du milieu : les pixels suivants voient le même contour
                if (onlyHard(x, y)) mask[static_cast<size_t>(y) * w + x] = selected(x, y) ? 255 : 0;
            }
}

} // namespace

std::optional<QuickRegion> selectSubject(const QuickSampler& sampler, int width, int height)
{
    if (width < 4 || height < 4) return std::nullopt;
    const Rect canvas{0, 0, width, height};
    const int step = scaleFor(canvas, 110000);
    const Work im = sample(sampler, canvas, step);
    const int w = im.w, h = im.h;
    const std::vector<float> sal = saliency(im);
    const float t = std::clamp(otsu(sal), 0.15f, 0.85f);
    std::vector<uint8_t> trimap(im.px.size(), PR_BG);
    bool anyFg = false;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * w + x;
            const bool border = x == 0 || y == 0 || x + 1 == w || y + 1 == h;
            if (sal[i] >= t) {
                trimap[i] = PR_FG;
                anyFg = true;
            } else if (border || sal[i] < 0.4f * t) trimap[i] = BG;
        }
    if (!anyFg) return std::nullopt;
    auto models = grabcut(im, trimap, 6);
    if (!models) return std::nullopt;
    std::vector<bool> low(trimap.size());
    for (size_t i = 0; i < trimap.size(); ++i) low[i] = isFg(trimap[i]);
    low = keepMainAndNearby(low, w, h);
    bool any = false;
    for (bool v : low) any = any || v;
    if (!any) return std::nullopt;
    Gmm fg = models->first, bg = models->second;
    if (auto second = backdropPass(im, low)) std::tie(low, fg, bg) = std::move(*second);
    low = fillHolesByModel(low, im, fg, bg, 0.05f, 0.002f);
    auto region = finish(sampler, canvas, step, low, w, h, &fg, &bg);
    if (!region) return std::nullopt;
    crispStraightEdges(sampler, canvas, *region);
    return trimRegion(std::move(*region));
}

namespace {

// Moyenne sur une fenêtre (2r + 1)², bords rognés (PhotoCraft, matting.rs)
std::vector<float> boxMean(const std::vector<float>& src, int w, int h, int r)
{
    std::vector<float> tmp(src.size()), out(src.size());
    std::vector<double> pre(static_cast<size_t>(std::max(w, h)) + 1);
    for (int y = 0; y < h; ++y) {
        pre[0] = 0;
        for (int x = 0; x < w; ++x) pre[static_cast<size_t>(x) + 1] = pre[static_cast<size_t>(x)] + src[static_cast<size_t>(y) * w + x];
        for (int x = 0; x < w; ++x) {
            const int lo = std::max(x - r, 0), hi = std::min(x + r + 1, w);
            tmp[static_cast<size_t>(y) * w + x] = static_cast<float>((pre[static_cast<size_t>(hi)] - pre[static_cast<size_t>(lo)]) / (hi - lo));
        }
    }
    std::vector<double> col(static_cast<size_t>(h + 1) * w, 0.0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            col[static_cast<size_t>(y + 1) * w + x] = col[static_cast<size_t>(y) * w + x] + tmp[static_cast<size_t>(y) * w + x];
    for (int y = 0; y < h; ++y) {
        const int lo = std::max(y - r, 0), hi = std::min(y + r + 1, h);
        for (int x = 0; x < w; ++x)
            out[static_cast<size_t>(y) * w + x] = static_cast<float>((col[static_cast<size_t>(hi) * w + x] - col[static_cast<size_t>(lo) * w + x]) / (hi - lo));
    }
    return out;
}

// Filtre guidé par une image en couleur (He, Sun et Tang) : p lissé en suivant les bords de l'image
std::vector<float> guidedFilterColor(const std::vector<Rgb>& guide, int w, int h, const std::vector<float>& p, int r, float eps)
{
    const size_t n = guide.size();
    std::array<std::vector<float>, 3> ch;
    for (int c = 0; c < 3; ++c) {
        ch[static_cast<size_t>(c)].resize(n);
        for (size_t i = 0; i < n; ++i) ch[static_cast<size_t>(c)][i] = guide[i][static_cast<size_t>(c)];
    }
    std::array<std::vector<float>, 3> m, mip;
    const std::vector<float> mp = boxMean(p, w, h, r);
    std::vector<float> tmp(n);
    for (size_t c = 0; c < 3; ++c) {
        m[c] = boxMean(ch[c], w, h, r);
        for (size_t i = 0; i < n; ++i) tmp[i] = ch[c][i] * p[i];
        mip[c] = boxMean(tmp, w, h, r);
    }
    constexpr std::pair<size_t, size_t> pairs[6] = {{0, 0}, {0, 1}, {0, 2}, {1, 1}, {1, 2}, {2, 2}};
    std::array<std::vector<float>, 6> mii;
    for (size_t k = 0; k < 6; ++k) {
        for (size_t i = 0; i < n; ++i) tmp[i] = ch[pairs[k].first][i] * ch[pairs[k].second][i];
        mii[k] = boxMean(tmp, w, h, r);
    }
    std::array<std::vector<float>, 3> av{std::vector<float>(n), std::vector<float>(n), std::vector<float>(n)};
    std::vector<float> bv(n);
    for (size_t i = 0; i < n; ++i) {
        const double mu[3] = {m[0][i], m[1][i], m[2][i]};
        const auto s = [&](size_t k, size_t a, size_t b) { return mii[k][i] - mu[a] * mu[b]; };
        const double e = eps;
        const double rr = s(0, 0, 0) + e, rg = s(1, 0, 1), rb = s(2, 0, 2), gg = s(3, 1, 1) + e, gb = s(4, 1, 2), bb = s(5, 2, 2) + e;
        const double cov[3] = {mip[0][i] - mu[0] * mp[i], mip[1][i] - mu[1] * mp[i], mip[2][i] - mu[2] * mp[i]};
        // Inverse de la matrice symétrique 3 × 3
        const double i00 = gg * bb - gb * gb, i01 = gb * rb - rg * bb, i02 = rg * gb - gg * rb;
        const double i11 = rr * bb - rb * rb, i12 = rb * rg - rr * gb, i22 = rr * gg - rg * rg;
        const double det = rr * i00 + rg * i01 + rb * i02;
        double a0 = 0, a1 = 0, a2 = 0;
        if (std::abs(det) >= 1e-30) {
            a0 = (i00 * cov[0] + i01 * cov[1] + i02 * cov[2]) / det;
            a1 = (i01 * cov[0] + i11 * cov[1] + i12 * cov[2]) / det;
            a2 = (i02 * cov[0] + i12 * cov[1] + i22 * cov[2]) / det;
        }
        av[0][i] = static_cast<float>(a0);
        av[1][i] = static_cast<float>(a1);
        av[2][i] = static_cast<float>(a2);
        bv[i] = static_cast<float>(mp[i] - a0 * mu[0] - a1 * mu[1] - a2 * mu[2]);
    }
    std::array<std::vector<float>, 3> ma{boxMean(av[0], w, h, r), boxMean(av[1], w, h, r), boxMean(av[2], w, h, r)};
    const std::vector<float> mb = boxMean(bv, w, h, r);
    std::vector<float> out(n);
    for (size_t i = 0; i < n; ++i) out[i] = ma[0][i] * ch[0][i] + ma[1][i] * ch[1][i] + ma[2][i] * ch[2][i] + mb[i];
    return out;
}

// Une région de tout le document rognée sur ce qui est couvert ; rien si rien ne l'est
// Nettoyage de PhotoCraft (clean_mask) : garde les morceaux d'au moins frac du plus grand, puis bouche les trous
// fermés (4-connexes, sans contact avec le bord) d'au plus holeFrac de la surface gardée
std::vector<bool> cleanMaskHoles(const std::vector<bool>& mask, int w, int h, float frac, float holeFrac)
{
    std::vector<bool> out = cleanMask(mask, w, h, frac);
    const size_t area = static_cast<size_t>(std::count(out.begin(), out.end(), true));
    if (!area) return out;
    const size_t maxHole = static_cast<size_t>(static_cast<float>(area) * holeFrac);
    std::vector<bool> inv(out.size());
    for (size_t i = 0; i < out.size(); ++i) inv[i] = !out[i];
    const auto [hl, hs] = components(inv, w, h, false);
    std::vector<bool> touches(hs.size(), false);
    for (int x = 0; x < w; ++x) {
        touches[hl[static_cast<size_t>(x)]] = true;
        touches[hl[static_cast<size_t>(h - 1) * w + x]] = true;
    }
    for (int y = 0; y < h; ++y) {
        touches[hl[static_cast<size_t>(y) * w]] = true;
        touches[hl[static_cast<size_t>(y) * w + w - 1]] = true;
    }
    for (size_t i = 0; i < out.size(); ++i)
        if (hl[i] && !touches[hl[i]] && hs[hl[i]] <= maxHole) out[i] = true;
    return out;
}

} // namespace

namespace {

Rgb labOf(const std::array<float, 4>& p) { return rgbToLab65({std::clamp(p[0], 0.f, 1.f), std::clamp(p[1], 0.f, 1.f), std::clamp(p[2], 0.f, 1.f)}); }

float labDist(const Rgb& a, const Rgb& b) { return std::sqrt(d2(a, b)); }

// Écart type
float spread(const std::vector<float>& v)
{
    double sum = 0, sq = 0;
    for (float x : v) sum += x;
    const double n = static_cast<double>(std::max<size_t>(v.size(), 1)), m = sum / n;
    for (float x : v) sq += (x - m) * (x - m);
    return static_cast<float>(std::sqrt(sq / n));
}

size_t coveredCount(const QuickRegion& r)
{
    return static_cast<size_t>(std::count_if(r.coverage.begin(), r.coverage.end(), [](uint8_t v) { return v >= 128; }));
}

// Sur le fond, deux couleurs qui diffèrent de deux niveaux au plus par composante valent un seul essai.
bool sameSeedColour(const std::array<float, 4>& a, const std::array<float, 4>& b)
{
    for (size_t c = 0; c < 4; ++c)
        if (std::abs(a[c] - b[c]) > 2 / 255.f) return false;
    return true;
}

bool missedColour(const std::vector<std::array<float, 4>>& misses, const std::array<float, 4>& colour)
{
    return std::ranges::any_of(misses, [&](const auto& m) { return sameSeedColour(m, colour); });
}

// PhotoCraft (smartselect_cmds::mostly_found) écarte les fins morceaux de bord et les doublons.
bool mostlyFound(const QuickRegion& r, const std::vector<QuickRegion>& found)
{
    if (found.empty()) return false;
    const size_t count = coveredCount(r);
    for (const auto& f : found) {
        const Rect b{f.bounds.x - 2, f.bounds.y - 2, f.bounds.w + 4, f.bounds.h + 4};
        if (b.intersected(r.bounds) == r.bounds && count * 10 <= coveredCount(f)) return true;
    }
    size_t inside = 0, covered = 0;
    for (int y = r.bounds.y; y < r.bounds.bottom(); y += 4)
        for (int x = r.bounds.x; x < r.bounds.right(); x += 4)
            if (objectCovers(r, x, y)) {
                ++inside;
                if (std::ranges::any_of(found, [&](const auto& f) { return objectCovers(f, x, y); })) ++covered;
            }
    return covered * 2 > inside;
}

// Les deux zones en une : la plus forte couverture de chaque pixel
QuickRegion unite(const QuickRegion& a, const QuickRegion& b)
{
    QuickRegion out;
    out.bounds = a.bounds.united(b.bounds);
    out.coverage.assign(static_cast<size_t>(out.bounds.w) * out.bounds.h, 0);
    for (const QuickRegion* r : {&a, &b})
        for (int y = 0; y < r->bounds.h; ++y)
            for (int x = 0; x < r->bounds.w; ++x) {
                uint8_t& o = out.coverage[static_cast<size_t>(r->bounds.y - out.bounds.y + y) * out.bounds.w + (r->bounds.x - out.bounds.x + x)];
                o = std::max(o, r->coverage[static_cast<size_t>(y) * r->bounds.w + x]);
            }
    return out;
}

// Trous fermés de la zone (4 voisins) : numéro du trou de chaque pixel (0 : aucun), et nombre de numéros
std::pair<std::vector<uint32_t>, size_t> regionHoles(const QuickRegion& r)
{
    const int w = r.bounds.w, h = r.bounds.h;
    std::vector<bool> inv(r.coverage.size());
    for (size_t i = 0; i < inv.size(); ++i) inv[i] = r.coverage[i] < 128;
    auto [lab, sizes] = components(inv, w, h, false);
    std::vector<bool> touches(sizes.size(), false);
    touches[0] = true;
    for (int x = 0; x < w; ++x) touches[lab[static_cast<size_t>(x)]] = touches[lab[static_cast<size_t>(h - 1) * w + x]] = true;
    for (int y = 0; y < h; ++y) touches[lab[static_cast<size_t>(y) * w]] = touches[lab[static_cast<size_t>(y) * w + w - 1]] = true;
    for (uint32_t& l : lab)
        if (touches[l]) l = 0;
    return {std::move(lab), sizes.size()};
}

QuickRegion fillAllHoles(QuickRegion r)
{
    const auto [lab, n] = regionHoles(r);
    for (size_t i = 0; i < lab.size(); ++i)
        if (lab[i]) r.coverage[i] = 255;
    return r;
}

// Bouche les trous fermés, sauf ceux qui laissent voir la couleur autour de l'objet ou qui sont transparents
QuickRegion fillHolesButBackdrop(const QuickSampler& sampler, Rect canvas, QuickRegion r)
{
    const auto [lab, n] = regionHoles(r);
    if (std::all_of(lab.begin(), lab.end(), [](uint32_t l) { return l == 0; })) return r;
    const Rect b = r.bounds;
    const int margin = std::max(4, static_cast<int>(std::ceil(std::max(b.w, b.h) * 0.05f)));
    const Rect window = Rect{b.x - margin, b.y - margin, b.w + 2 * margin, b.h + 2 * margin}.intersected(canvas);
    const int step = scaleFor(window, kObjectAtWork);
    const Work im = sample(sampler, window, step);
    // Couleur moyenne de chaque trou ; la case 0 rassemble l'extérieur de l'objet
    std::vector<std::array<double, 4>> sums(n, {0, 0, 0, 0});
    std::vector<double> clear(n, 0);
    for (int oy = 0; oy < im.h; ++oy)
        for (int ox = 0; ox < im.w; ++ox) {
            const int cx = window.x + ox * step + step / 2, cy = window.y + oy * step + step / 2;
            size_t slot = 0;
            if (b.contains(cx, cy)) {
                const size_t i = static_cast<size_t>(cy - b.y) * b.w + (cx - b.x);
                if (!lab[i] && r.coverage[i] >= 128) continue;
                slot = lab[i];
            }
            const size_t k = static_cast<size_t>(oy) * im.w + ox;
            if (im.alpha[k] < 0.5f) {
                clear[slot] += 1;
                continue;
            }
            const Rgb c = rgbToLab65(im.px[k]);
            for (size_t v = 0; v < 3; ++v) sums[slot][v] += c[v];
            sums[slot][3] += 1;
        }
    const auto mean = [&](size_t l) {
        const auto& s = sums[l];
        return Rgb{static_cast<float>(s[0] / s[3]), static_cast<float>(s[1] / s[3]), static_cast<float>(s[2] / s[3])};
    };
    std::vector<bool> fill(n, false);
    for (size_t l = 1; l < n; ++l)
        fill[l] = clear[l] < std::max(1.0, sums[l][3]) && !(sums[l][3] > 0 && sums[0][3] > 0 && labDist(mean(l), mean(0)) <= 12);
    for (size_t i = 0; i < lab.size(); ++i)
        if (fill[lab[i]]) r.coverage[i] = 255;
    return r;
}

// Un objet autour de r : cherché juste après son bord, tout droit à droite, à gauche, en bas et en haut du point ;
// il doit couvrir 90 % de r une fois ses trous bouchés (un objet voisin ou recouvert n'en fait pas partie)
std::optional<QuickRegion> enclosing(const QuickSampler& sampler, Rect canvas, int px, int py, const QuickRegion& r)
{
    const int gap = 2 * scaleFor(canvas, kObjectAtWork) + 2;
    const size_t inner = coveredCount(r);
    if (!inner) return std::nullopt;
    std::vector<QuickRegion> seen;
    std::vector<std::array<float, 4>> misses, one; // couleurs où rien n'a été trouvé : cherchées une seule fois
    for (const auto& [dx, dy] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
        int x = px, y = py;
        while (objectCovers(r, x, y) && canvas.contains(x, y)) x += dx, y += dy;
        x += dx * gap;
        y += dy * gap;
        if (!canvas.contains(x, y) || std::any_of(seen.begin(), seen.end(), [&](const QuickRegion& s) { return objectCovers(s, x, y); })) continue;
        sampler({x, y, 1, 1}, one);
        if (one.empty()) continue;
        const std::array<float, 4> colour = one[0];
        if (missedColour(misses, colour)) continue;
        std::optional<QuickRegion> g = objectAtTuned(sampler, canvas.w, canvas.h, static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f, false);
        if (!g) {
            misses.push_back(colour);
            continue;
        }
        const QuickRegion filled = fillAllHoles(*g);
        size_t inside = 0;
        for (size_t i = 0; i < r.coverage.size(); ++i)
            if (r.coverage[i] >= 128)
                inside += objectCovers(filled, r.bounds.x + static_cast<int>(i % static_cast<size_t>(r.bounds.w)), r.bounds.y + static_cast<int>(i / static_cast<size_t>(r.bounds.w)));
        if (static_cast<float>(inside) >= static_cast<float>(inner) * 0.9f && coveredCount(filled) > inner) return g;
        seen.push_back(std::move(*g));
    }
    return std::nullopt;
}

// Image unie : tous les pixels opaques et proches de la couleur moyenne (copie réduite, puis pleine résolution)
bool isFlat(const QuickSampler& sampler, Rect canvas)
{
    constexpr float kFlat = 3;
    const Work im = sample(sampler, canvas, scaleFor(canvas, kObjectAtWork));
    std::array<double, 3> sum{};
    std::vector<Rgb> lab(im.px.size());
    for (size_t i = 0; i < lab.size(); ++i) {
        if (im.alpha[i] < 0.999f) return false;
        lab[i] = rgbToLab65(im.px[i]);
        for (size_t c = 0; c < 3; ++c) sum[c] += lab[i][c];
    }
    const double n = static_cast<double>(lab.size());
    const Rgb mean{static_cast<float>(sum[0] / n), static_cast<float>(sum[1] / n), static_cast<float>(sum[2] / n)};
    for (const Rgb& l : lab)
        if (labDist(l, mean) > kFlat) return false;
    std::vector<std::array<float, 4>> strip;
    std::optional<std::array<float, 4>> last;
    for (int y = 0; y < canvas.h; y += 64) {
        sampler({canvas.x, canvas.y + y, canvas.w, std::min(64, canvas.h - y)}, strip);
        for (const auto& p : strip) {
            if (last && *last == p) continue;
            if (p[3] < 0.999f || labDist(labOf(p), mean) > kFlat) return false;
            last = p;
        }
    }
    return true;
}

// Zone de même texture autour du point : la texture d'un bloc est l'écart type de sa clarté à pleine résolution,
// celle d'un pixel la médiane des blocs voisins (un simple bord n'en est pas une) ; rien sur une zone lisse, sur le
// fond ou sur un éclat
std::optional<QuickRegion> textureAt(const QuickSampler& sampler, Rect canvas, int px, int py)
{
    constexpr float kTextured = 3, kRatio = 2, kMeanDist = 20;
    constexpr int kRadius = 2;
    const int step = std::max(3, scaleFor(canvas, kObjectAtWork));
    const int w = (canvas.w + step - 1) / step, h = (canvas.h + step - 1) / step;
    if (w < 2 * kRadius + 2 || h < 2 * kRadius + 2) return std::nullopt;
    const int sx = std::min(w - 1, (px - canvas.x) / step), sy = std::min(h - 1, (py - canvas.y) / step);
    std::vector<std::array<float, 4>> src;
    // Un regard autour du point d'abord : une zone lisse s'arrête là
    const int r = kRadius * step;
    sampler(Rect{px - r, py - r, 2 * r + step, 2 * r + step}.intersected(canvas), src);
    std::vector<float> local;
    for (const auto& p : src)
        if (p[3] >= 0.5f) local.push_back(labOf(p)[0]);
    if (local.size() < 4 || spread(local) * 1.5f < kTextured) return std::nullopt;

    const Work im = sample(sampler, canvas, step);
    std::vector<float> blocks(im.px.size(), 0);
    for (int by = 0; by < h; ++by) {
        sampler({canvas.x, canvas.y + by * step, canvas.w, std::min(step, canvas.h - by * step)}, src);
        std::vector<std::array<double, 3>> acc(static_cast<size_t>(w), {0, 0, 0});
        for (size_t i = 0; i < src.size(); ++i) {
            if (src[i][3] < 0.5f) continue;
            const double l = labOf(src[i])[0];
            auto& a = acc[i % static_cast<size_t>(canvas.w) / static_cast<size_t>(step)];
            a[0] += l;
            a[1] += l * l;
            a[2] += 1;
        }
        for (size_t x = 0; x < acc.size(); ++x) {
            const auto [s, s2, n] = acc[x];
            if (n > 0) blocks[static_cast<size_t>(by) * w + x] = static_cast<float>(std::sqrt(std::max(0.0, s2 / n - s / n * (s / n))));
        }
    }
    std::vector<float> texture(blocks.size()), near;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            near.clear();
            for (int yy = std::max(0, y - kRadius); yy < std::min(h, y + kRadius + 1); ++yy)
                for (int xx = std::max(0, x - kRadius); xx < std::min(w, x + kRadius + 1); ++xx) near.push_back(blocks[static_cast<size_t>(yy) * w + xx]);
            const auto mid = near.begin() + static_cast<std::ptrdiff_t>(near.size() / 2);
            std::nth_element(near.begin(), mid, near.end());
            texture[static_cast<size_t>(y) * w + x] = *mid;
        }
    std::vector<Rgb> lab = box3(box3(im.px, w, h), w, h);
    for (Rgb& c : lab) c = rgbToLab65(c);
    const size_t seed = static_cast<size_t>(sy) * w + sx;
    if (im.alpha[seed] < 0.5f || texture[seed] < kTextured) return std::nullopt;

    std::vector<bool> grown(lab.size());
    grown[seed] = true;
    std::array<double, 3> csum{lab[seed][0], lab[seed][1], lab[seed][2]};
    double tsum = texture[seed], n = 1;
    std::vector<size_t> stack{seed};
    while (!stack.empty()) {
        const size_t i = stack.back();
        stack.pop_back();
        const int x = static_cast<int>(i % static_cast<size_t>(w)), y = static_cast<int>(i / static_cast<size_t>(w));
        const Rgb mean{static_cast<float>(csum[0] / n), static_cast<float>(csum[1] / n), static_cast<float>(csum[2] / n)};
        const float t = static_cast<float>(tsum / n);
        for (const auto& [nx, ny] : {std::pair{x - 1, y}, std::pair{x + 1, y}, std::pair{x, y - 1}, std::pair{x, y + 1}}) {
            if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
            const size_t j = static_cast<size_t>(ny) * w + nx;
            const float tj = texture[j];
            if (grown[j] || im.alpha[j] < 0.5f || tj < kTextured || tj < t / kRatio || tj > t * kRatio || labDist(lab[j], mean) > kMeanDist) continue;
            grown[j] = true;
            for (size_t c = 0; c < 3; ++c) csum[c] += lab[j][c];
            tsum += tj;
            n += 1;
            stack.push_back(j);
        }
    }
    // Une ouverture 3 × 3 coupe les minces traînées ; seul ce qui tient au point est gardé
    const auto morph = [w, h](const std::vector<bool>& m, bool erode) {
        std::vector<bool> out(m.size());
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                bool v = erode;
                for (int yy = std::max(0, y - 1); yy < std::min(h, y + 2); ++yy)
                    for (int xx = std::max(0, x - 1); xx < std::min(w, x + 2); ++xx)
                        if (m[static_cast<size_t>(yy) * w + xx] != erode) v = !erode;
                out[static_cast<size_t>(y) * w + x] = v;
            }
        return out;
    };
    const std::vector<bool> open = morph(morph(grown, true), false);
    const auto [parts, sizes] = components(open, w, h, true);
    std::vector<bool> kept(sizes.size(), false), low(open.size());
    for (int yy = std::max(0, sy - 1); yy < std::min(h, sy + 2); ++yy)
        for (int xx = std::max(0, sx - 1); xx < std::min(w, sx + 2); ++xx) kept[parts[static_cast<size_t>(yy) * w + xx]] = true;
    for (size_t i = 0; i < low.size(); ++i) low[i] = parts[i] && kept[parts[i]];
    low = cleanMask(low, w, h, 0.1f);
    size_t count = 0, boundary = 0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (low[static_cast<size_t>(y) * w + x]) {
                ++count;
                boundary += x == 0 || y == 0 || x + 1 == w || y + 1 == h;
            }
    if (boundary * 2 >= static_cast<size_t>(2 * w + 2 * h - 4) || count < 16) return std::nullopt;
    return finish(sampler, canvas, step, low, w, h, nullptr, nullptr);
}

} // namespace

std::vector<QuickRegion> findAllObjects(const QuickSampler& sampler, int width, int height, const std::function<bool()>& cancelled)
{
    if (width < 4 || height < 4) return {};
    constexpr int grid = 12;
    const Rect canvas{0, 0, width, height};
    const float cw = static_cast<float>(width) / grid, ch = static_cast<float>(height) / grid;
    std::vector<QuickRegion> found;
    std::vector<std::array<float, 4>> misses, one;
    std::optional<Work> whole;
    for (int gy = 0; gy < grid; ++gy)
        for (int gx = 0; gx < grid; ++gx) {
            if (cancelled && cancelled()) return {};
            const float x = (gx + 0.5f) * cw, y = (gy + 0.5f) * ch;
            const int px = static_cast<int>(x), py = static_cast<int>(y);
            if (std::ranges::any_of(found, [&](const auto& f) { return objectCovers(f, px, py); })) continue;
            sampler({px, py, 1, 1}, one);
            if (one.empty() || one.front()[3] < 0.5f || missedColour(misses, one.front())) continue;
            // Une seule copie réduite pour tous les points, et aucune sur un calque vide.
            if (!whole) whole = sample(sampler, canvas, scaleFor(canvas, kObjectAtWork));
            auto object = objectAtTuned(sampler, width, height, x, y, false, &*whole);
            if (!object) {
                // Près du contour, le double lissage 3 × 3 peut faire manquer l'objet. Ne pas écarter
                // sa couleur pour le reste de la grille si le voisinage contient aussi du fond.
                std::vector<std::array<float, 4>> neighbours;
                sampler(Rect{px - 2, py - 2, 5, 5}.intersected(canvas), neighbours);
                if (std::ranges::all_of(neighbours, [&](const auto& v) { return sameSeedColour(v, one.front()); }))
                    misses.push_back(one.front());
            } else if (!mostlyFound(*object, found)) {
                found.push_back(std::move(*object));
            }
        }
    return found;
}

std::optional<QuickRegion> chooseObjectAt(const QuickSampler& sampler, int width, int height, float x, float y)
{
    if (width < 4 || height < 4 || !std::isfinite(x) || !std::isfinite(y)) return std::nullopt;
    const Rect canvas{0, 0, width, height};
    const int px = static_cast<int>(std::floor(x)), py = static_cast<int>(std::floor(y));
    if (!canvas.contains(px, py)) return std::nullopt;
    std::vector<std::array<float, 4>> src;
    sampler({px, py, 1, 1}, src);
    if (src.empty() || src[0][3] < 0.5f) return std::nullopt;
    const auto nested = [&](QuickRegion found) {
        QuickRegion r = fillHolesButBackdrop(sampler, canvas, std::move(found));
        for (int i = 0; i < 3; ++i) {
            const std::optional<QuickRegion> outer = enclosing(sampler, canvas, px, py, r);
            if (!outer) break;
            r = fillHolesButBackdrop(sampler, canvas, unite(*outer, r));
        }
        return r;
    };
    if (auto found = objectAtTuned(sampler, width, height, x, y, false)) return nested(std::move(*found));
    if (isFlat(sampler, canvas)) return QuickRegion{canvas, std::vector<uint8_t>(static_cast<size_t>(width) * height, 255)};
    if (auto r = textureAt(sampler, canvas, px, py)) return r;
    // Un objet uni à peine contrasté, dont la croissance lissée déborde : encore une fois avec tous les bords,
    // seulement sur une zone lisse
    const int half = 2 * std::max(3, scaleFor(canvas, kObjectAtWork));
    sampler(Rect{px - half, py - half, 2 * half + 1, 2 * half + 1}.intersected(canvas), src);
    std::vector<float> local;
    for (const auto& p : src)
        if (p[3] >= 0.5f) local.push_back(labOf(p)[0]);
    if (local.size() < 4 || spread(local) >= 2) return std::nullopt;
    auto found = objectAtTuned(sampler, width, height, x, y, true);
    return found ? std::optional(nested(std::move(*found))) : std::nullopt;
}

float focusSplit(const std::vector<float>& sharp)
{
    if (sharp.empty()) return 0;
    const double n = static_cast<double>(sharp.size());
    const float t = otsu(sharp);
    double hi = 0, sumHi = 0, sum = 0, sq = 0;
    for (float s : sharp) {
        const double v = std::clamp(s, 0.f, 1.f);
        sum += v;
        sq += v * v;
        if (v >= t) {
            hi += 1;
            sumHi += v;
        }
    }
    const double lo = n - hi, frac = hi / n;
    if (!(frac >= 0.12 && frac <= 0.75)) return 0; // une classe infime (le contour d'une forme unie) n'est pas un sujet
    const double mean = sum / n, meanHi = sumHi / hi, meanLo = (sum - sumHi) / lo;
    const double variance = std::max(1e-9, sq / n - mean * mean);
    const double between = (hi * (meanHi - mean) * (meanHi - mean) + lo * (meanLo - mean) * (meanLo - mean)) / n;
    return std::clamp(static_cast<float>((between / variance - 0.8) / 0.12), 0.f, 1.f);
}

std::vector<float> subjectSaliency(const std::vector<std::array<float, 3>>& px, int w, int h)
{
    return saliency({w, h, px, std::vector<float>(px.size(), 1)});
}

namespace {
// Niveau de bruit dans les parties les moins texturées. Les différences
// diagonales 2 × 2 annulent les aplats et les rampes horizontales ou verticales.
// Leur médiane absolue donne l'écart type d'un bruit gaussien (MAD).
float focusNoise(const std::vector<float>& luma, int w, int h, float p99)
{
    std::vector<float> patches;
    std::array<float, 16 * 16> values;
    for (int by = 0; by + 1 < h; by += 16) {
        for (int bx = 0; bx + 1 < w; bx += 16) {
            int n = 0;
            for (int y = by; y < std::min(h - 1, by + 16); ++y) {
                for (int x = bx; x < std::min(w - 1, bx + 16); ++x) {
                    const auto i = size_t(y) * w + x;
                    values[n++] = std::abs((luma[i] - luma[i + 1]) - (luma[i + w] - luma[i + w + 1]));
                }
            }
            if (n < 16) continue;
            std::nth_element(values.begin(), values.begin() + n / 2, values.begin() + n);
            patches.push_back(values[n / 2]);
        }
    }
    if (patches.empty()) return 0;
    const auto q = patches.begin() + std::ptrdiff_t(patches.size() / 4);
    std::nth_element(patches.begin(), q, patches.end());
    const float sigma = *q / (2 * .67448975f);
    // Chaque dérivée seconde a une variance de 6 σ². L'énergie de netteté
    // additionne leurs valeurs absolues, puis se rapporte au 99e centile.
    const float mean = 2 * std::sqrt(12.f / std::numbers::pi_v<float>) * sigma;
    return std::clamp(2 * mean / p99, 0.f, 1.f);
}

float subtractNoise(float sharpness, float noise)
{
    const float floor = .5f * std::clamp(noise, 0.f, 1.f);
    return std::max(sharpness - floor, 0.f) / (1 - floor);
}

std::vector<float> focusEnergy(const std::vector<Rgb>& px, int w, int h, float* estimatedNoise)
{
    if (w <= 0 || h <= 0 || px.size() != size_t(w) * h) return {};
    std::vector<float> y(px.size());
    for (size_t i = 0; i < px.size(); ++i) y[i] = 0.299f * px[i][0] + 0.587f * px[i][1] + 0.114f * px[i][2];
    const auto at = [&](int x, int yy) { return y[static_cast<size_t>(yy) * w + x]; };
    std::vector<float> lap(px.size());
    for (int yy = 0; yy < h; ++yy)
        for (int x = 0; x < w; ++x) {
            const float c = at(x, yy);
            lap[static_cast<size_t>(yy) * w + x] = std::abs(2 * c - at(std::max(x - 1, 0), yy) - at(std::min(x + 1, w - 1), yy)) +
                                                   std::abs(2 * c - at(x, std::max(yy - 1, 0)) - at(x, std::min(yy + 1, h - 1)));
        }
    const int r = std::max(std::min(w, h) / 60, 3);
    std::vector<float> e = boxMean(lap, w, h, r);
    std::vector<float> sorted = e;
    const size_t k = std::min(static_cast<size_t>(static_cast<float>(sorted.size()) * 0.99f), sorted.size() - 1);
    std::nth_element(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(k), sorted.end());
    const float p99 = std::max(sorted[k], 1e-6f);
    if (estimatedNoise) *estimatedNoise = focusNoise(y, w, h, p99);
    for (auto& v : e) v = std::clamp(v / p99, 0.f, 1.f);
    return e;
}
} // namespace

std::vector<float> focusSharpness(const std::vector<Rgb>& px, int w, int h, float noise)
{
    auto values = focusEnergy(px, w, h, nullptr);
    for (auto& v : values) v = subtractNoise(v, noise);
    return values;
}

FocusAnalysis::FocusAnalysis(const QuickSampler& sampler, int width, int height) : width_(width), height_(height)
{
    if (width < 4 || height < 4) return;
    const Rect canvas{0, 0, width, height};
    step_ = scaleFor(canvas, 1'000'000);
    Work img = sample(sampler, canvas, step_);
    w_ = img.w;
    h_ = img.h;
    pixels_ = std::move(img.px);
    energy_ = focusEnergy(pixels_, w_, h_, &noise_);
}

float FocusAnalysis::suggestedRange(float noise) const
{
    if (energy_.empty()) return .5f;
    std::vector<float> values = energy_;
    for (auto& v : values) v = subtractNoise(v, noise);
    // Séparer le fond du sujet par Otsu et prendre le milieu des deux moyennes.
    // Deux groupes très éloignés peuvent avoir toute une plage de seuils équivalents.
    const float split = otsu(values);
    double low = 0, high = 0;
    size_t n = 0;
    for (float v : values) {
        if (v < split) { low += v; ++n; }
        else high += v;
    }
    if (!n || n == values.size()) return .5f;
    const double midpoint = (low / double(n) + high / double(values.size() - n)) * .5;
    return 1.f - std::sqrt(std::clamp((float(midpoint) - .05f) / .9f, 0.f, 1.f));
}

std::vector<uint8_t> FocusAnalysis::coverage(float range, float noise) const
{
    if (energy_.empty()) return {};
    const int w = w_, h = h_, width = width_, height = height_;
    const float t = 0.05f + 0.9f * std::pow(1.0f - std::clamp(range, 0.0f, 1.0f), 2.0f);
    std::vector<float> bin(energy_.size());
    for (size_t i = 0; i < bin.size(); ++i) bin[i] = subtractNoise(energy_[i], noise) >= t ? 1.f : 0.f;
    const int r = std::max(std::min(w, h) / 50, 2);
    const std::vector<float> smooth = guidedFilterColor(pixels_, w, h, bin, r, 1e-2f);
    std::vector<bool> mask(smooth.size());
    for (size_t i = 0; i < smooth.size(); ++i) mask[i] = smooth[i] >= 0.5f;
    mask = cleanMaskHoles(mask, w, h, 0.05f, 0.02f);
    if (std::none_of(mask.begin(), mask.end(), [](bool v) { return v; })) return {};
    // Agrandissement doux : champ bilinéaire, raidi à environ un pixel de travail de transition
    std::vector<float> field(smooth.size());
    for (size_t i = 0; i < smooth.size(); ++i) field[i] = mask[i] ? std::clamp(smooth[i], 0.5f, 1.0f) : std::clamp(smooth[i], 0.0f, 0.5f);
    std::vector<uint8_t> out(static_cast<size_t>(width) * height);
    const float st = static_cast<float>(step_);
    parallelFor(static_cast<size_t>(height), [&](size_t yy) {
        const float fy = std::clamp((static_cast<float>(yy) + 0.5f) / st - 0.5f, 0.0f, static_cast<float>(h - 1));
        const int y0 = static_cast<int>(fy);
        const float ty = fy - static_cast<float>(y0);
        const int y1 = std::min(y0 + 1, h - 1);
        for (int xx = 0; xx < width; ++xx) {
            const float fx = std::clamp((static_cast<float>(xx) + 0.5f) / st - 0.5f, 0.0f, static_cast<float>(w - 1));
            const int x0 = static_cast<int>(fx);
            const float tx = fx - static_cast<float>(x0);
            const int x1 = std::min(x0 + 1, w - 1);
            const auto f = [&](int x, int y) { return field[static_cast<size_t>(y) * w + x]; };
            const float top = f(x0, y0) * (1 - tx) + f(x1, y0) * tx, bot = f(x0, y1) * (1 - tx) + f(x1, y1) * tx;
            const float v = top * (1 - ty) + bot * ty;
            out[yy * static_cast<size_t>(width) + static_cast<size_t>(xx)] =
                static_cast<uint8_t>(std::lround(std::clamp((v - 0.5f) * 3.0f + 0.5f, 0.0f, 1.0f) * 255.0f));
        }
    });
    return out;
}

std::optional<QuickRegion> focusArea(const QuickSampler& sampler, int width, int height, float range, float noise)
{
    auto data = FocusAnalysis(sampler, width, height).coverage(range, noise);
    if (data.empty()) return std::nullopt;
    return trimRegion({{0, 0, width, height}, std::move(data)});
}

namespace {

float smoothstep(float e0, float e1, float x)
{
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

float luma601(const Rgb& p) { return 0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2]; }

float rgbDist(const Rgb& a, const Rgb& b) { return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2])); }

// Filtre guidé par une image en niveaux de gris
std::vector<float> guidedFilterGray(const std::vector<float>& guide, const std::vector<float>& p, int w, int h, int r, float eps)
{
    const size_t n = guide.size();
    const std::vector<float> mi = boxMean(guide, w, h, r), mp = boxMean(p, w, h, r);
    std::vector<float> tmp(n);
    for (size_t i = 0; i < n; ++i) tmp[i] = guide[i] * p[i];
    const std::vector<float> mip = boxMean(tmp, w, h, r);
    for (size_t i = 0; i < n; ++i) tmp[i] = guide[i] * guide[i];
    const std::vector<float> mii = boxMean(tmp, w, h, r);
    std::vector<float> a(n), b(n);
    for (size_t i = 0; i < n; ++i) {
        const float var = mii[i] - mi[i] * mi[i], cov = mip[i] - mi[i] * mp[i];
        a[i] = cov / (var + eps);
        b[i] = mp[i] - a[i] * mi[i];
    }
    const std::vector<float> ma = boxMean(a, w, h, r), mb = boxMean(b, w, h, r);
    std::vector<float> out(n);
    for (size_t i = 0; i < n; ++i) out[i] = ma[i] * guide[i] + mb[i];
    return out;
}

std::vector<float> skyLikelihood(const Work& img)
{
    const int w = img.w, h = img.h;
    std::vector<float> y(img.px.size());
    for (size_t i = 0; i < y.size(); ++i) y[i] = luma601(img.px[i]);
    const auto at = [&](int x, int yy) { return y[static_cast<size_t>(std::clamp(yy, 0, h - 1)) * w + std::clamp(x, 0, w - 1)]; };
    std::vector<float> grad(y.size());
    for (int yy = 0; yy < h; ++yy)
        for (int x = 0; x < w; ++x) {
            const float gx = (at(x + 1, yy - 1) + 2 * at(x + 1, yy) + at(x + 1, yy + 1)) - (at(x - 1, yy - 1) + 2 * at(x - 1, yy) + at(x - 1, yy + 1));
            const float gy = (at(x - 1, yy + 1) + 2 * at(x, yy + 1) + at(x + 1, yy + 1)) - (at(x - 1, yy - 1) + 2 * at(x, yy - 1) + at(x + 1, yy - 1));
            grad[static_cast<size_t>(yy) * w + x] = std::sqrt(gx * gx + gy * gy) / 8;
        }
    const std::vector<float> tex = boxMean(grad, w, h, 2);
    std::vector<float> out(y.size());
    for (size_t i = 0; i < out.size(); ++i) out[i] = skyColourPrior(img.px[i]) * (1 - smoothstep(0.015f, 0.07f, tex[i]));
    return out;
}

// Sans ciel au bord du haut : des taches connexes d'au moins 0,5 % de l'image (et 16 pixels), dans la moitié haute,
// dont les voisins changent peu de couleur
std::vector<size_t> obstructedSkySeeds(const Work& img, const std::vector<float>& like, float threshold, float maxStep)
{
    const size_t w = static_cast<size_t>(img.w), h = static_cast<size_t>(img.h);
    const size_t area = w * h, upper = w * ((h + 1) / 2);
    const size_t minimum = std::max<size_t>((area + 199) / 200, 16);
    std::vector<bool> seen(upper, false);
    std::vector<size_t> seeds, comp;
    for (size_t start = 0; start < upper; ++start) {
        if (like[start] <= threshold || seen[start]) continue;
        comp.assign(1, start);
        seen[start] = true;
        for (size_t cursor = 0; cursor < comp.size(); ++cursor) {
            const size_t i = comp[cursor], x = i % w;
            const size_t nb[4] = {x > 0 ? i - 1 : SIZE_MAX, x + 1 < w ? i + 1 : SIZE_MAX, i >= w ? i - w : SIZE_MAX, i + w < upper ? i + w : SIZE_MAX};
            for (const size_t j : nb) {
                if (j == SIZE_MAX || seen[j] || like[j] <= threshold) continue;
                if (rgbDist(img.px[i], img.px[j]) < maxStep) {
                    seen[j] = true;
                    comp.push_back(j);
                }
            }
        }
        if (comp.size() >= minimum) seeds.insert(seeds.end(), comp.begin(), comp.end());
    }
    return seeds;
}

// Une zone neutre qui couvre presque tout le bas de l'image est un fond de studio, pas un ciel couvert
bool isBackdrop(const Work& img, const std::vector<bool>& mask, int rows)
{
    const size_t w = static_cast<size_t>(img.w), h = static_cast<size_t>(img.h);
    const size_t from = (h - std::min<size_t>(static_cast<size_t>(rows), h)) * w;
    size_t covered = 0;
    for (size_t i = from; i < h * w; ++i) covered += mask[i];
    if (covered * 10 < (h * w - from) * 6) return false;
    float sat = 0;
    size_t n = 0;
    for (size_t i = 0; i < mask.size(); ++i) {
        if (!mask[i]) continue;
        const Rgb& p = img.px[i];
        const float mx = std::max({p[0], p[1], p[2]}), mn = std::min({p[0], p[1], p[2]});
        sat += mx > 1e-4f ? (mx - mn) / mx : 0;
        ++n;
    }
    return n > 0 && sat / static_cast<float>(n) < 0.1f;
}

std::optional<std::vector<bool>> skyMaskLow(const Work& img, float threshold)
{
    const int w = img.w, h = img.h;
    if (w < 2 || h < 2) return std::nullopt;
    const std::vector<float> like = skyLikelihood(img);
    const float t = 0.12f + 0.6f * (std::clamp(threshold, 0.0f, 100.0f) / 100);
    // Germes : le ciel probable des premières lignes
    const size_t top = static_cast<size_t>(std::max(h / 40, 1));
    std::vector<bool> mask(like.size(), false);
    std::vector<size_t> stack;
    for (size_t i = 0; i < top * static_cast<size_t>(w); ++i)
        if (like[i] > t) {
            mask[i] = true;
            stack.push_back(i);
        }
    const float maxStep = 0.12f;
    if (stack.size() * 20 < top * static_cast<size_t>(w)) {
        // Un surplomb peut cacher tout le haut : on cherche des taches de ciel plus sûres et connexes plus bas
        std::fill(mask.begin(), mask.end(), false);
        stack = obstructedSkySeeds(img, like, t + 0.1f, maxStep);
        if (stack.empty()) return std::nullopt;
        for (size_t i : stack) mask[i] = true;
    }
    // Croissance, la couleur changeant peu d'un pixel à l'autre
    while (!stack.empty()) {
        const size_t i = stack.back();
        stack.pop_back();
        const size_t x = i % static_cast<size_t>(w), y = i / static_cast<size_t>(w);
        const size_t nb[4] = {x > 0 ? i - 1 : SIZE_MAX, x + 1 < static_cast<size_t>(w) ? i + 1 : SIZE_MAX, y > 0 ? i - static_cast<size_t>(w) : SIZE_MAX,
                              y + 1 < static_cast<size_t>(h) ? i + static_cast<size_t>(w) : SIZE_MAX};
        for (const size_t j : nb) {
            if (j == SIZE_MAX || mask[j] || like[j] <= t) continue;
            if (rgbDist(img.px[i], img.px[j]) < maxStep) {
                mask[j] = true;
                stack.push_back(j);
            }
        }
    }
    // Ciel vu entre les branches : le ciel probable qui ressemble aux couleurs du ciel trouvé
    std::vector<Rgb> samples;
    for (size_t i = 0; i < mask.size(); ++i)
        if (mask[i]) samples.push_back(img.px[i]);
    if (samples.size() >= 16)
        if (const auto g = Gmm::fit(subsample(samples, 4000), 3)) {
            const std::vector<Rgb> some = subsample(samples, 2000);
            std::vector<float> nl(some.size());
            for (size_t i = 0; i < some.size(); ++i) nl[i] = g->negLog(some[i]);
            std::sort(nl.begin(), nl.end());
            const float cut = nl[std::min(nl.size() * 95 / 100, nl.size() - 1)];
            for (size_t i = 0; i < mask.size(); ++i)
                if (!mask[i] && like[i] > t + 0.1f && g->negLog(img.px[i]) <= cut) mask[i] = true;
        }
    mask = cleanMaskHoles(mask, w, h, 0.002f, 0.01f);
    if (isBackdrop(img, mask, static_cast<int>(top))) return std::nullopt;
    if (std::none_of(mask.begin(), mask.end(), [](bool v) { return v; })) return std::nullopt;
    return mask;
}

} // namespace

float skyColourPrior(const std::array<float, 3>& p)
{
    const float r = p[0], g = p[1], b = p[2];
    const float y = luma601(p);
    const float mx = std::max({r, g, b}), mn = std::min({r, g, b});
    const float sat = mx > 1e-4f ? (mx - mn) / mx : 0;
    // Ciel bleu : le bleu nettement au-dessus du rouge, pas loin du vert (pas le feuillage)
    const float blue = smoothstep(0.02f, 0.12f, b - r) * smoothstep(-0.12f, 0.0f, b - g) * smoothstep(0.18f, 0.4f, y);
    // Couvert, nuages, brume : clair et presque neutre
    const float white = smoothstep(0.5f, 0.75f, y) * (1 - smoothstep(0.12f, 0.3f, sat));
    // Coucher de soleil : clair et chaud, plus faible (les murs chauds sont courants)
    const float warm = 0.6f * smoothstep(0.55f, 0.8f, y) * smoothstep(0.0f, 0.1f, r - b) * (1 - smoothstep(0.05f, 0.25f, g - b - 0.2f));
    return std::max({blue, white, warm});
}

std::optional<QuickRegion> selectSky(const QuickSampler& sampler, int width, int height, float threshold, float softness)
{
    if (width < 4 || height < 4) return std::nullopt;
    const Rect canvas{0, 0, width, height};
    const int step = scaleFor(canvas, 160'000);
    const Work img = sample(sampler, canvas, step);
    const int lw = img.w, lh = img.h;
    const auto low = skyMaskLow(img, threshold);
    if (!low) return std::nullopt;
    std::vector<float> lowf(low->size());
    for (size_t i = 0; i < lowf.size(); ++i) lowf[i] = (*low)[i] ? 1.0f : 0.0f;
    const float soft = std::clamp(softness, 0.0f, 100.0f) / 100;
    const int r = std::max(static_cast<int>(std::ceil(static_cast<float>(step) * (1 + 2 * soft))), 3);
    const float eps = 1e-4f + 4e-3f * soft;
    // Contraste après filtrage : 0 → rampe étroite, 1 → la sortie du filtre telle quelle
    const float k = 0.08f + 0.42f * soft;
    const auto coarse = [&](int x, int y) {
        const float fx = (static_cast<float>(x) + 0.5f) / static_cast<float>(step) - 0.5f, fy = (static_cast<float>(y) + 0.5f) / static_cast<float>(step) - 0.5f;
        const float x0 = std::floor(fx), y0 = std::floor(fy), ax = fx - x0, ay = fy - y0;
        const auto g = [&](float xx, float yy) {
            return lowf[static_cast<size_t>(std::clamp(yy, 0.0f, static_cast<float>(lh - 1))) * lw + static_cast<size_t>(std::clamp(xx, 0.0f, static_cast<float>(lw - 1)))];
        };
        const float top = g(x0, y0) * (1 - ax) + g(x0 + 1, y0) * ax, bot = g(x0, y0 + 1) * (1 - ax) + g(x0 + 1, y0 + 1) * ax;
        return top * (1 - ay) + bot * ay;
    };
    // Bord affiné par tuiles de 256 px, seulement là où le masque est mêlé
    constexpr int T = 256;
    std::vector<Rect> tiles;
    for (int ty = 0; ty < height; ty += T)
        for (int tx = 0; tx < width; tx += T) tiles.push_back(Rect{tx, ty, std::min(T, width - tx), std::min(T, height - ty)});
    QuickRegion out;
    out.bounds = canvas;
    out.coverage.assign(static_cast<size_t>(width) * height, 0);
    parallelFor(tiles.size(), [&](size_t ti) {
        const Rect t = tiles[ti];
        const Rect win = Rect{t.x - r, t.y - r, t.w + 2 * r, t.h + 2 * r}.intersected(canvas);
        const size_t n = static_cast<size_t>(win.w) * win.h;
        std::vector<float> pm(n);
        float lo = 1e9f, hi = -1e9f;
        for (size_t i = 0; i < n; ++i) {
            pm[i] = coarse(win.x + static_cast<int>(i % static_cast<size_t>(win.w)), win.y + static_cast<int>(i / static_cast<size_t>(win.w)));
            lo = std::min(lo, pm[i]);
            hi = std::max(hi, pm[i]);
        }
        const auto write = [&](const std::vector<float>& v) {
            for (int y = t.y; y < t.bottom(); ++y)
                for (int x = t.x; x < t.right(); ++x) {
                    const float q = v[static_cast<size_t>(y - win.y) * win.w + (x - win.x)];
                    out.coverage[static_cast<size_t>(y) * width + x] = static_cast<uint8_t>(std::lround(smoothstep(0.5f - k, 0.5f + k, q) * 255));
                }
        };
        if (hi <= 0 || lo >= 1) {
            for (int y = t.y; y < t.bottom(); ++y)
                std::fill_n(out.coverage.begin() + static_cast<std::ptrdiff_t>(static_cast<size_t>(y) * width + t.x), t.w, lo >= 1 ? 255 : 0);
            return;
        }
        const Work full = sample(sampler, win, 1);
        std::vector<float> guide(n);
        for (size_t i = 0; i < n; ++i) guide[i] = luma601(full.px[i]);
        write(guidedFilterGray(guide, pm, win.w, win.h, r, eps));
    });
    return trimRegion(std::move(out));
}

} // namespace img

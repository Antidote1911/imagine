#include "filter.h"
#include "adjust.h"
#include "geometry.h"
#include "nativepixels.h"
#include "shapelibrary.h"

#include "parallel.h"

#include <algorithm>
#include <array>
#include <bit>
#include <climits>
#include <cmath>
#include <deque>
#include <functional>
#include <limits>
#include <numbers>
#include <optional>
#include <ranges>
#include <utility>

namespace img {

namespace {

inline uint8_t toByte(float v)
{
    return static_cast<uint8_t>(std::clamp(std::lround(v * 255.0f), 0L, 255L));
}

// Appelle fn(i) pour chaque pixel i de 0 à n - 1, réparti sur les cœurs par blocs : pour un calcul où chaque pixel est seul
template <class F> void eachPixel(size_t n, const F& fn)
{
    constexpr size_t block = 1 << 14;
    parallelFor((n + block - 1) / block, [&](size_t b) {
        for (size_t i = b * block, end = std::min(n, i + block); i < end; ++i) fn(i);
    });
}

void premultiply(FloatImage& px)
{
    eachPixel(px.size() / 4, [&](size_t i) {
        for (size_t c = 0; c < 3; ++c) px[i * 4 + c] *= px[i * 4 + 3];
    });
}

void unpremultiply(FloatImage& px)
{
    eachPixel(px.size() / 4, [&](size_t i) {
        float* p = &px[i * 4];
        for (int c = 0; c < 3; ++c) p[c] = p[3] > 1e-7f ? p[c] / p[3] : 0.0f; // sans borne : 32 bits
    });
}

// Convolution séparable d'une image prémultipliée par k (horizontal puis vertical), bords prolongés
void convolveSeparable(FloatImage& px, int w, int h, const std::vector<float>& k)
{
    const int r = static_cast<int>(k.size() / 2);
    FloatImage tmp(px.size());
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int x = 0; x < w; ++x) {
            float acc[4] = {};
            for (int i = -r; i <= r; ++i) {
                const int sx = std::clamp(x + i, 0, w - 1);
                const float* s = &px[(static_cast<size_t>(y) * w + sx) * 4];
                const float kv = k[static_cast<size_t>(i + r)];
                for (int c = 0; c < 4; ++c) acc[c] += s[c] * kv;
            }
            std::copy(acc, acc + 4, &tmp[(static_cast<size_t>(y) * w + x) * 4]);
        }
    });
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int x = 0; x < w; ++x) {
            float acc[4] = {};
            for (int i = -r; i <= r; ++i) {
                const int sy = std::clamp(y + i, 0, h - 1);
                const float* s = &tmp[(static_cast<size_t>(sy) * w + x) * 4];
                const float kv = k[static_cast<size_t>(i + r)];
                for (int c = 0; c < 4; ++c) acc[c] += s[c] * kv;
            }
            std::copy(acc, acc + 4, &px[(static_cast<size_t>(y) * w + x) * 4]);
        }
    });
}

// Passes de flou par moyenne de largeurs widths le long d'une ligne de n pixels (pas stride), sur la ligne
// prolongée une seule fois de la somme des rayons (comme PhotoCraft : fenêtre agrandie puis passes successives)
void boxLine(float* line, int n, std::ptrdiff_t stride, const std::vector<int>& widths, std::vector<float>& a, std::vector<float>& b)
{
    int reach = 0;
    for (int wdt : widths) reach += wdt / 2;
    const int len = n + 2 * reach;
    a.resize(static_cast<size_t>(len) * 4);
    b.resize(static_cast<size_t>(len) * 4);
    for (int i = 0; i < len; ++i) {
        const float* s = line + std::clamp(i - reach, 0, n - 1) * stride;
        std::copy(s, s + 4, &a[static_cast<size_t>(i) * 4]);
    }
    int cur = len;
    for (int wdt : widths) {
        const int r = wdt / 2, out = cur - 2 * r;
        // Une fenêtre peut commencer en plein milieu d'une ligne (calque de filtre).
        // Accumuler en double pour que l'arrondi ne dépende pas du début de la tuile.
        const double norm = 1.0 / wdt;
        double acc[4] = {};
        for (int i = 0; i < wdt; ++i)
            for (int c = 0; c < 4; ++c) acc[c] += a[static_cast<size_t>(i) * 4 + c];
        for (int i = 0; i < out; ++i) {
            for (int c = 0; c < 4; ++c) b[static_cast<size_t>(i) * 4 + c] = static_cast<float>(acc[c] * norm);
            if (i + wdt < cur)
                for (int c = 0; c < 4; ++c) acc[c] += static_cast<double>(a[static_cast<size_t>(i + wdt) * 4 + c]) - a[static_cast<size_t>(i) * 4 + c];
        }
        std::swap(a, b);
        cur = out;
    }
    for (int i = 0; i < n; ++i) std::copy(&a[static_cast<size_t>(i) * 4], &a[static_cast<size_t>(i) * 4] + 4, line + i * stride);
}

void boxPasses(FloatImage& px, int w, int h, const std::vector<int>& widths)
{
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        std::vector<float> a, b;
        boxLine(&px[y * static_cast<size_t>(w) * 4], w, 4, widths, a, b);
    });
    parallelFor(static_cast<size_t>(w), [&](size_t x) {
        std::vector<float> a, b;
        boxLine(&px[x * 4], h, static_cast<std::ptrdiff_t>(w) * 4, widths, a, b);
    });
}

std::vector<float> gaussianKernel(float sigma)
{
    if (sigma < 0.05f) return {1.0f};
    const int r = static_cast<int>(std::ceil(sigma * 3));
    std::vector<float> k;
    float sum = 0;
    for (int i = -r; i <= r; ++i) {
        k.push_back(std::exp(-static_cast<float>(i * i) / (2 * sigma * sigma)));
        sum += k.back();
    }
    for (float& v : k) v /= sum;
    return k;
}

// Le flou de Passe-haut aux petits rayons, relevé par PhotoCraft dans l'application de référence (#30321) : pour chaque
// rayon, les poids du milieu vers le bord, sur 256. Entre deux rayons les poids changent régulièrement ; dès 3, le gaussien
std::vector<float> measuredKernel(float radius)
{
    static const std::vector<std::pair<float, std::vector<float>>> kernels = [] {
        std::vector<std::pair<float, std::vector<float>>> k{{0.1f, {256}},
                                                            {0.2f, {238, 9}},
                                                            {0.3f, {184, 36}},
                                                            {0.5f, {146, 55}},
                                                            {0.7f, {122, 60, 7}},
                                                            {1.0f, {96, 60, 18, 2}},
                                                            {1.5f, {72, 52, 28, 10, 2}},
                                                            {2.0f, {58, 43, 30, 17, 7, 2}},
                                                            {2.5f, {44.4f, 39.3f, 28.3f, 18.9f, 10.8f, 5.3f, 2.2f, 0.8f, 0.2f}}};
        const std::vector<float> wide = gaussianKernel(3);
        k.emplace_back(3.0f, std::vector<float>(wide.begin() + static_cast<std::ptrdiff_t>(wide.size() / 2), wide.end()));
        for (float& v : k.back().second) v *= 256;
        return k;
    }();
    for (size_t i = 0; i + 1 < kernels.size(); ++i) {
        const auto& [from, near] = kernels[i];
        const auto& [to, far] = kernels[i + 1];
        if (!(radius < to)) continue;
        const float share = std::max((radius - from) / (to - from), 0.0f);
        const int reach = static_cast<int>((share > 0 ? far : near).size()) - 1;
        const auto weight = [](const std::vector<float>& k, size_t at) { return at < k.size() ? k[at] / 256 : 0.0f; };
        std::vector<float> out;
        for (int j = -reach; j <= reach; ++j) {
            const size_t at = static_cast<size_t>(std::abs(j));
            out.push_back(weight(near, at) * (1 - share) + weight(far, at) * share);
        }
        return out;
    }
    return gaussianKernel(radius);
}

uint32_t hashNoise(int x, int y, uint32_t c, uint32_t seed)
{
    uint32_t h = (static_cast<uint32_t>(x) * 0x8da6b343u) ^ (static_cast<uint32_t>(y) * 0xd8163841u) ^ (c * 0xcb1ab31fu) ^ (seed * 0x9e3779b9u);
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return h;
}

inline float hash01(int x, int y, uint32_t c, uint32_t seed)
{
    return static_cast<float>(hashNoise(x, y, c, seed) >> 8) / static_cast<float>(1u << 24);
}

} // namespace

std::vector<float> gaussianBlurKernel(float radius)
{
    if (!(radius >= 0.05f && radius < 1.0f)) return gaussianKernel(radius);
    // Largeur d'échantillonnage dont la variance vaut radius², demi-largeur fixe 3 (PhotoCraft)
    constexpr int half = 3;
    const auto sampled = [](float width) {
        std::vector<float> k;
        float sum = 0;
        for (int i = -half; i <= half; ++i) {
            k.push_back(std::exp(-static_cast<float>(i * i) / (2 * width * width)));
            sum += k.back();
        }
        for (float& v : k) v /= sum;
        return k;
    };
    const auto variance = [](const std::vector<float>& k) {
        float v = 0;
        for (size_t i = 0; i < k.size(); ++i) v += k[i] * (static_cast<float>(i) - half) * (static_cast<float>(i) - half);
        return v;
    };
    const float target = radius * radius;
    float lo = radius, hi = radius + 1;
    for (int i = 0; i < 40; ++i) {
        const float mid = (lo + hi) / 2;
        (variance(sampled(mid)) < target ? lo : hi) = mid;
    }
    return sampled((lo + hi) / 2);
}

std::vector<int> boxesForGauss(float sigma, int n)
{
    const float nf = static_cast<float>(n);
    const float ideal = std::sqrt(12 * sigma * sigma / nf + 1);
    int wl = static_cast<int>(std::floor(ideal));
    if (wl % 2 == 0) --wl;
    wl = std::max(wl, 1);
    const int wu = wl + 2;
    const float mIdeal = (12 * sigma * sigma - nf * wl * wl - 4 * nf * wl - 3 * nf) / (-4.0f * wl - 4);
    const int m = static_cast<int>(std::clamp(std::round(mIdeal), 0.0f, nf));
    std::vector<int> out;
    for (int i = 0; i < n; ++i) out.push_back(i < m ? wl : wu);
    return out;
}

void gaussianBlur(FloatImage& px, int w, int h, float radius)
{
    if (w <= 0 || h <= 0 || radius < 0.05f) return;
    premultiply(px);
    // Noyau exact jusqu'au rayon 4, trois flous par moyenne au-delà (coût indépendant du rayon)
    if (radius > 4) boxPasses(px, w, h, boxesForGauss(radius, 3));
    else convolveSeparable(px, w, h, gaussianBlurKernel(radius));
    unpremultiply(px);
}

void boxBlur(FloatImage& px, int w, int h, int radius)
{
    if (w <= 0 || h <= 0 || radius < 1) return;
    premultiply(px);
    boxPasses(px, w, h, {2 * radius + 1});
    unpremultiply(px);
}

namespace {
// Une image de trois couches et d'alpha ; bytes : en nombres entiers, comme l'application de référence sur 8 bits
void basicBlurOn(FloatImage& px, int w, int h, ColorMode mode, bool bytes, bool locked)
{
    struct Tap {
        int dx, dy, w;
    };
    static constexpr Tap taps[] = {{0, -1, 1}, {-1, 0, 1}, {0, 0, 4}, {1, 0, 1}, {0, 1, 1}};
    const FloatImage src = px;
    const bool ink = mode == ColorMode::Cmyk;
    const auto eighths = [](const auto& f) {
        int sum = 4;
        for (const Tap& t : taps) sum += t.w * f(t.dx, t.dy);
        return sum >> 3; // vers le bas, même négatif
    };
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int x = 0; x < w; ++x) {
            const auto at = [&](int dx, int dy) { return &src[(static_cast<size_t>(std::clamp(y + dy, 0, h - 1)) * w + std::clamp(x + dx, 0, w - 1)) * 4]; };
            float* o = &px[(static_cast<size_t>(y) * w + x) * 4];
            if (locked && o[3] <= 0) continue;
            // Transparence verrouillée : la couleur seule est floutée, et un voisin vide compte comme le pixel même
            const auto color = [&](int dx, int dy, int c) { return (locked && at(dx, dy)[3] <= 0 ? at(0, 0) : at(dx, dy))[c]; };
            if (!bytes) {
                if (locked) {
                    for (int c = 0; c < 3; ++c) {
                        float sum = 0;
                        for (const Tap& t : taps) sum += static_cast<float>(t.w) / 8 * color(t.dx, t.dy, c);
                        o[c] = sum;
                    }
                    continue;
                }
                double alpha = 0, sums[3] = {};
                for (const Tap& t : taps) {
                    const float* p = at(t.dx, t.dy);
                    alpha += t.w / 8.0 * p[3];
                    for (int c = 0; c < 3; ++c) sums[c] += t.w / 8.0 * p[3] * p[c];
                }
                for (int c = 0; c < 3; ++c) o[c] = alpha > 0 ? static_cast<float>(sums[c] / alpha) : 0;
                o[3] = static_cast<float>(alpha);
                continue;
            }
            const auto light = [ink](int v) { return ink ? 255 - v : v; };
            const auto level = [&](int dx, int dy, int c) { return light(toByte(color(dx, dy, c))); };
            if (locked) {
                for (int c = 0; c < 3; ++c) o[c] = static_cast<float>(light(eighths([&](int dx, int dy) { return level(dx, dy, c); }))) / 255;
                continue;
            }
            const auto alphaAt = [&](int dx, int dy) { return static_cast<int>(toByte(at(dx, dy)[3])); };
            const int alpha = eighths(alphaAt);
            for (int c = 0; c < 3; ++c) {
                const int zero = mode == ColorMode::Lab && c > 0 ? 128 : 0; // a et b se pondèrent par leur écart au neutre
                const int weighted = eighths([&](int dx, int dy) {
                    const int v = (level(dx, dy, c) - zero) * alphaAt(dx, dy) + 127;
                    return v >= 0 ? v / 255 : -((254 - v) / 255);
                });
                if (alpha == 0) o[c] = 0;
                else o[c] = static_cast<float>(light(std::clamp(zero + (weighted < 0 ? -1 : 1) * ((std::abs(weighted) * 255 + alpha / 2) / alpha), 0, 255))) / 255;
            }
            o[3] = static_cast<float>(alpha) / 255;
        }
    });
}
} // namespace

void basicBlur(FloatImage& px, FloatImage* black, int w, int h, PixelFormat format, bool locked)
{
    if (w <= 0 || h <= 0) return;
    for (FloatImage* p : {&px, black})
        if (p && !p->empty()) basicBlurOn(*p, w, h, format.mode, format.sample == SampleType::U8, locked);
}

void blurMore(FloatImage& px, int w, int h)
{
    if (w <= 0 || h <= 0) return;
    static constexpr float k[3][3] = {{1, 2, 1}, {2, 2, 2}, {1, 2, 1}};
    premultiply(px);
    FloatImage out(px.size());
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int x = 0; x < w; ++x) {
            float acc[4] = {};
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    const float* s = &px[(static_cast<size_t>(std::clamp(y + dy, 0, h - 1)) * w + std::clamp(x + dx, 0, w - 1)) * 4];
                    for (int c = 0; c < 4; ++c) acc[c] += s[c] * k[dy + 1][dx + 1] / 14;
                }
            std::copy(acc, acc + 4, &out[(static_cast<size_t>(y) * w + x) * 4]);
        }
    });
    px = std::move(out);
    unpremultiply(px);
}

void averageColor(FloatImage& px, int w, int h, const std::vector<uint8_t>* weights)
{
    // Couleur moyenne des pixels au moins à moitié sélectionnés, à poids égal : le bord adouci d'une sélection dose la couleur sans la
    // choisir (PhotoCraft #30048) ; s'il n'y en a aucun, tous comptent selon leur sélection. Posée sur tous les pixels ; l'alpha ne
    // change pas et ne pèse pas (un pixel à demi transparent compte autant qu'un opaque). Un pixel transparent n'a pas de couleur ici.
    const size_t count = static_cast<size_t>(w) * static_cast<size_t>(h);
    const bool half = weights && [&] {
        for (size_t i = 0; i < count; ++i)
            if ((*weights)[i] >= 128 && px[i * 4 + 3] > 0) return true;
        return false;
    }();
    double sum[3] = {}, total = 0;
    for (size_t i = 0; i < count; ++i) {
        const double k = px[i * 4 + 3] <= 0 ? 0.0 : !weights ? 1.0 : half ? double((*weights)[i] >= 128) : (*weights)[i] / 255.0;
        for (int c = 0; c < 3; ++c) sum[c] += px[i * 4 + static_cast<size_t>(c)] * k;
        total += k;
    }
    if (total <= 0) return;
    for (size_t i = 0; i < count; ++i)
        for (size_t c = 0; c < 3; ++c) px[i * 4 + c] = static_cast<float>(sum[c] / total);
}

void unsharpMask(FloatImage& px, int w, int h, float amount, float radius, float threshold, bool unbounded)
{
    if (w <= 0 || h <= 0) return;
    FloatImage blurred = px;
    premultiply(blurred);
    convolveSeparable(blurred, w, h, gaussianKernel(radius));
    const float k = amount / 100, t = threshold / 255;
    eachPixel(px.size() / 4, [&](size_t pixel) {
        const size_t i = pixel * 4;
        if (px[i + 3] <= 0) return;
        const float a = blurred[i + 3];
        for (int c = 0; c < 3; ++c) {
            const float b = a > 1e-7f ? blurred[i + c] / a : 0;
            const float o = px[i + c], d = o - b;
            const float v = std::abs(d) + 1e-6f >= t ? o + k * d : o;
            px[i + c] = unbounded ? v : std::clamp(v, 0.0f, 1.0f);
        }
    });
}

void addNoise(FloatImage& px, int w, int h, int x0, int y0, float amount, bool gaussian, bool mono, uint32_t seed, int first, bool lightness)
{
    // La quantité est une part de l'étendue : ± la quantité (uniforme), ou l'écart type (gaussien) (PhotoCraft #27279)
    const float a = std::max(0.0f, amount) / 100;
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int x = 0; x < w; ++x) {
            float* p = &px[(static_cast<size_t>(y) * w + x) * 4];
            if (p[3] <= 0) continue;
            const int dx = x0 + x, dy = y0 + y;
            const auto value = [&](uint32_t ch) {
                if (!gaussian) return (hash01(dx, dy, ch, seed) - 0.5f) * 2 * a;
                const float u1 = std::max(hash01(dx, dy, ch * 2 + 101, seed), 1e-7f), u2 = hash01(dx, dy, ch * 2 + 102, seed);
                return std::sqrt(-2 * std::log(u1)) * std::cos(6.2831853f * u2) * a;
            };
            if (mono) {
                const float v = value(0);
                for (int c = 0; c < (lightness ? 1 : 3); ++c) p[c] += v;
            } else {
                for (int c = 0; c < 3; ++c) p[c] += value(static_cast<uint32_t>(first + c));
            }
        }
    });
}

namespace {
// Médiane à toute profondeur (PhotoCraft, median_ranked) : chaque valeur devient son rang parmi celles de sa couche, et un
// histogramme des rangs, compté aussi par blocs, glisse d'un pixel à l'autre
// seen : l'alpha des pixels qui comptent, les autres restent et ne votent pas ; nearer : d'un nombre pair de pixels, des deux du milieu, celui du côté du pixel
void medianRanked(FloatImage& px, int w, int h, int radius, const std::vector<float>& seen, bool nearer)
{
    const int count = (2 * radius + 1) * (2 * radius + 1);
    const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
    parallelFor(seen.empty() ? 4 : 3, [&](size_t c) {
        std::vector<float> levels(n);
        for (size_t i = 0; i < n; ++i) levels[i] = px[i * 4 + c];
        std::sort(levels.begin(), levels.end());
        levels.erase(std::unique(levels.begin(), levels.end()), levels.end());
        if (levels.size() == 1) return;
        std::vector<uint32_t> rank(n);
        for (size_t i = 0; i < n; ++i) rank[i] = static_cast<uint32_t>(std::lower_bound(levels.begin(), levels.end(), px[i * 4 + c]) - levels.begin());
        const size_t empty = levels.size(); // un dernier rang, pour les pixels transparents
        for (size_t i = 0; i < seen.size(); ++i)
            if (seen[i] <= 0) rank[i] = static_cast<uint32_t>(empty);
        size_t shift = 1;
        while ((size_t{1} << (2 * shift)) < levels.size()) ++shift; // blocs d'environ √n rangs
        const auto at = [&](int x, int y) { return rank[static_cast<size_t>(std::clamp(y, 0, h - 1)) * static_cast<size_t>(w) + static_cast<size_t>(std::clamp(x, 0, w - 1))]; };
        const size_t strips = static_cast<size_t>(std::min(h, 16));
        parallelFor(strips, [&](size_t s) {
            std::vector<int> hist(empty + 1), blocks((empty >> shift) + 1);
            size_t m = 0; // rang de la médiane, et nombre de valeurs de rang inférieur
            int below = 0;
            const auto move = [&](uint32_t k, int by) {
                hist[k] += by;
                blocks[k >> shift] += by;
                if (k < m) below += by;
            };
            const int first = static_cast<int>(static_cast<size_t>(h) * s / strips), last = static_cast<int>(static_cast<size_t>(h) * (s + 1) / strips);
            const size_t size = size_t{1} << shift;
            for (int y = first; y < last; ++y) {
                // En serpentin : un seul pas sépare deux pixels, la fenêtre n'est jamais refaite
                const bool right = (y - first) % 2 == 0;
                for (int step = 0; step < w; ++step) {
                    const int x = right ? step : w - 1 - step;
                    for (int d = -radius; d <= radius; ++d) {
                        if (step == 0 && y == first) {
                            for (int dx = -radius; dx <= radius; ++dx) move(at(x + dx, y + d), 1);
                        } else if (step == 0) {
                            move(at(x + d, y - 1 - radius), -1);
                            move(at(x + d, y + radius), 1);
                        } else {
                            const int dir = right ? 1 : -1;
                            move(at(x - dir - dir * radius, y + d), -1);
                            move(at(x + dir * radius, y + d), 1);
                        }
                    }
                    const size_t here = static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x);
                    if (rank[here] == empty) continue;
                    const int voters = count - hist[empty];
                    const bool pair = nearer && voters % 2 == 0;
                    const int mid = pair ? voters / 2 - 1 : voters / 2;
                    while (below > mid) {
                        if ((m & (size - 1)) == 0 && below - blocks[(m >> shift) - 1] > mid) below -= blocks[(m >> shift) - 1], m -= size;
                        else below -= hist[--m];
                    }
                    while (true) {
                        if ((m & (size - 1)) == 0 && below + blocks[m >> shift] <= mid) below += blocks[m >> shift], m += size;
                        else if (below + hist[m] <= mid) below += hist[m++];
                        else break;
                    }
                    size_t value = m;
                    if (pair && below + hist[m] == mid + 1 && rank[here] > m)
                        for (++value; hist[value] == 0;) value += (value & (size - 1)) == 0 && blocks[value >> shift] == 0 ? size : 1;
                    px[here * 4 + c] = levels[value];
                }
            }
        });
    });
}
// La médiane d'un carré de 2 r + 1 pixels de côté ; seen et nearer comme medianRanked
void medianOf(FloatImage& px, int w, int h, int radius, bool exact, const std::vector<float>& seen = {}, bool nearer = false)
{
    const int side = 2 * radius + 1, count = side * side;
    if (exact && std::any_of(px.begin(), px.end(), [](float v) { return v != toByte(v) / 255.0f; })) {
        medianRanked(px, w, h, radius, seen, nearer);
        return;
    }
    // Niveaux 8 bits de chaque couche, puis histogramme glissant le long de chaque ligne (Huang)
    constexpr uint16_t empty = 256; // un dernier niveau, pour les pixels transparents
    std::vector<uint16_t> levels(static_cast<size_t>(w) * h * 4);
    eachPixel(levels.size(), [&](size_t i) { levels[i] = seen.empty() || !(seen[i / 4] <= 0) ? toByte(px[i]) : empty; });
    const auto at = [&](int x, int y, int c) { return levels[(static_cast<size_t>(std::clamp(y, 0, h - 1)) * w + std::clamp(x, 0, w - 1)) * 4 + c]; };
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int c = 0; c < (seen.empty() ? 4 : 3); ++c) {
            std::array<int, 257> hist{};
            for (int dy = -radius; dy <= radius; ++dy)
                for (int dx = -radius; dx <= radius; ++dx) ++hist[at(dx, y + dy, c)];
            for (int x = 0; x < w; ++x) {
                if (at(x, y, c) != empty) {
                    int acc = 0, v = 0;
                    const int voters = count - hist[empty];
                    const bool pair = nearer && voters % 2 == 0;
                    const int mid = pair ? voters / 2 - 1 : voters / 2;
                    while (v < 255 && acc + hist[static_cast<size_t>(v)] <= mid) acc += hist[static_cast<size_t>(v++)];
                    if (pair && acc + hist[static_cast<size_t>(v)] == mid + 1 && at(x, y, c) > v)
                        for (++v; v < 255 && hist[static_cast<size_t>(v)] == 0;) ++v;
                    px[(static_cast<size_t>(y) * w + x) * 4 + c] = v / 255.0f;
                }
                if (x + 1 == w) break;
                for (int dy = -radius; dy <= radius; ++dy) {
                    --hist[at(x - radius, y + dy, c)];
                    ++hist[at(x + radius + 1, y + dy, c)];
                }
            }
        }
    });
}
} // namespace

void median(FloatImage& px, int w, int h, int radius, float threshold, bool exact, FloatImage* black, bool separate, bool visible)
{
    if (w <= 0 || h <= 0 || radius < 1) return;
    if (threshold < 0) {
        std::vector<float> seen(visible ? px.size() / 4 : 0);
        for (size_t i = 0; i < seen.size(); ++i) seen[i] = px[i * 4 + 3];
        medianOf(px, w, h, radius, exact, seen);
        if (black) medianOf(*black, w, h, radius, exact, seen);
        return;
    }
    // Antipoussière (PhotoCraft #29525, #29530) : dès qu'une couche de couleur s'écarte assez de sa médiane, le pixel les
    // prend toutes, sinon il les garde toutes ; en Multicouche, chaque couche décide seule. L'alpha reste, et un pixel
    // transparent ne vote pas : sa couleur cachée ne salit pas le bord (PhotoCraft #29531)
    const FloatImage old = px, oldBlack = black ? *black : FloatImage();
    std::vector<float> seen(px.size() / 4);
    for (size_t i = 0; i < seen.size(); ++i) seen[i] = px[i * 4 + 3];
    medianOf(px, w, h, radius, exact, seen, true);
    if (black) medianOf(*black, w, h, radius, exact, seen, true);
    // Une petite marge sur les fractions arrondies ; au seuil 0, la moindre différence compte
    const float t = threshold > 0 ? threshold / 255 + 1e-6f : 0;
    const auto far = [&](float o, float m) { return std::abs((exact ? o : toByte(o) / 255.0f) - m) > t; };
    eachPixel(px.size() / 4, [&](size_t i) {
        float* m = &px[i * 4];
        const float* o = &old[i * 4];
        bool any = black && !separate && far(oldBlack[i * 4], (*black)[i * 4]);
        for (size_t c = 0; c < 3 && !separate; ++c) any = any || far(o[c], m[c]);
        for (size_t c = 0; c < 3; ++c)
            if (!(separate ? far(o[c], m[c]) : any)) m[c] = o[c];
        if (black && !(separate ? far(oldBlack[i * 4], (*black)[i * 4]) : any)) std::copy_n(&oldBlack[i * 4], 4, &(*black)[i * 4]);
    });
}

namespace {

// Nombre, somme et somme des carrés des valeurs d'une fenêtre, rangées par ordre (arbre de Fenwick)
struct RankSums {
    std::vector<std::array<double, 3>> nodes;
    explicit RankSums(size_t ranks) : nodes(ranks + 1) {}
    void add(size_t rank, double sign, double v)
    {
        for (size_t i = rank + 1; i < nodes.size(); i += i & (~i + 1)) {
            nodes[i][0] += sign;
            nodes[i][1] += sign * v;
            nodes[i][2] += sign * v * v;
        }
    }
    std::array<double, 3> range(size_t start, size_t end) const
    {
        std::array<double, 3> acc{};
        for (size_t i = end; i > 0; i -= i & (~i + 1))
            for (size_t k = 0; k < 3; ++k) acc[k] += nodes[i][k];
        for (size_t i = start; i > 0; i -= i & (~i + 1))
            for (size_t k = 0; k < 3; ++k) acc[k] -= nodes[i][k];
        return acc;
    }
};

// Flou de surface sans perte (PhotoCraft, surface_ranked) : le poids 1 - |v - v0| / t est affine de chaque côté de v0,
// les sommes par rang suffisent donc, et la fenêtre glisse le long de la ligne. Par carreaux : les rangs d'un carreau
// ne portent que sur ses valeurs
void surfaceRanked(FloatImage& px, int w, int h, int radius, float t)
{
    constexpr int kSide = kSurfaceTile;
    const int across = (w + kSide - 1) / kSide, down = (h + kSide - 1) / kSide, side = 2 * radius + 1;
    const FloatImage src = px;
    parallelFor(static_cast<size_t>(across) * static_cast<size_t>(down), [&](size_t tile) {
        const int x0 = static_cast<int>(tile % static_cast<size_t>(across)) * kSide, y0 = static_cast<int>(tile / static_cast<size_t>(across)) * kSide;
        const int ow = std::min(kSide, w - x0), oh = std::min(kSide, h - y0), ww = ow + 2 * radius, wh = oh + 2 * radius;
        std::vector<float> vals(static_cast<size_t>(ww) * static_cast<size_t>(wh));
        std::vector<uint32_t> rank(vals.size());
        std::vector<uint8_t> opaque(vals.size());
        const double td = t;
        for (size_t c = 0; c < 3; ++c) {
            for (int y = 0; y < wh; ++y)
                for (int x = 0; x < ww; ++x) {
                    const float* p = &src[(static_cast<size_t>(std::clamp(y0 + y - radius, 0, h - 1)) * static_cast<size_t>(w) +
                                           static_cast<size_t>(std::clamp(x0 + x - radius, 0, w - 1))) * 4];
                    const size_t i = static_cast<size_t>(y) * static_cast<size_t>(ww) + static_cast<size_t>(x);
                    vals[i] = p[c] + 0.0f; // -0 et 0 au même rang
                    opaque[i] = p[3] > 0;
                }
            std::vector<float> levels = vals;
            std::sort(levels.begin(), levels.end());
            levels.erase(std::unique(levels.begin(), levels.end()), levels.end());
            for (size_t i = 0; i < vals.size(); ++i) rank[i] = static_cast<uint32_t>(std::lower_bound(levels.begin(), levels.end(), vals[i]) - levels.begin());
            RankSums tree(levels.size());
            for (int y = 0; y < oh; ++y) {
                const auto column = [&](int wx, double sign) {
                    for (int wy = y; wy < y + side; ++wy) {
                        const size_t i = static_cast<size_t>(wy) * static_cast<size_t>(ww) + static_cast<size_t>(wx);
                        if (opaque[i]) tree.add(rank[i], sign, vals[i]);
                    }
                };
                for (int wx = 0; wx < side; ++wx) column(wx, 1);
                for (int x = 0; x < ow; ++x) {
                    const size_t o = (static_cast<size_t>(y0 + y) * static_cast<size_t>(w) + static_cast<size_t>(x0 + x)) * 4;
                    if (src[o + 3] > 0) {
                        const float v0 = src[o + c];
                        const auto near = [&](float l) { return 1 - std::abs(l - v0) / t > 0; };
                        const auto at = [&](const auto& pred) { return static_cast<size_t>(std::partition_point(levels.begin(), levels.end(), pred) - levels.begin()); };
                        const size_t lo = at([&](float l) { return !near(l) && l < v0; }), mid = at([&](float l) { return l <= v0; });
                        const size_t hi = at([&](float l) { return l <= v0 || near(l); });
                        const auto below = tree.range(lo, mid), above = tree.range(mid, hi);
                        const double v = v0;
                        const double wsum = ((td - v) * below[0] + below[1] + (td + v) * above[0] - above[1]) / td;
                        const double acc = ((td - v) * below[1] + below[2] + (td + v) * above[1] - above[2]) / td;
                        px[o + c] = below[0] + above[0] > 0 && wsum > 0 ? static_cast<float>(acc / wsum) : v0;
                    }
                    if (x + 1 < ow) {
                        column(x, -1);
                        column(x + side, 1);
                    }
                }
                for (int wx = ow - 1; wx < ow - 1 + side; ++wx) column(wx, -1);
            }
        }
    });
}

// La même somme, directe : plus rapide aux petits rayons
void surfaceDirect(FloatImage& px, int w, int h, int radius, float t)
{
    const FloatImage src = px;
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int x = 0; x < w; ++x) {
            const float* me = &src[(static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4];
            if (me[3] <= 0) continue;
            float acc[3] = {}, sum[3] = {};
            for (int dy = -radius; dy <= radius; ++dy) {
                const float* row = &src[static_cast<size_t>(std::clamp(y + dy, 0, h - 1)) * static_cast<size_t>(w) * 4];
                for (int dx = -radius; dx <= radius; ++dx) {
                    const float* q = row + static_cast<size_t>(std::clamp(x + dx, 0, w - 1)) * 4;
                    if (q[3] <= 0) continue;
                    for (int c = 0; c < 3; ++c) {
                        const float k = std::max(0.0f, 1 - std::abs(q[c] - me[c]) / t);
                        acc[c] += q[c] * k;
                        sum[c] += k;
                    }
                }
            }
            float* o = &px[(static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4];
            for (int c = 0; c < 3; ++c)
                if (sum[c] > 0) o[c] = acc[c] / sum[c];
        }
    });
}

} // namespace

void surfaceBlur(FloatImage& px, int w, int h, int radius, float threshold, bool exact)
{
    if (w <= 0 || h <= 0 || radius < 1) return;
    const float t = std::max(threshold, 1.0f) / 255 * 2.5f;
    if (exact) return radius < 10 ? surfaceDirect(px, w, h, radius, t) : surfaceRanked(px, w, h, radius, t);
    const int reach = std::min(255, static_cast<int>(std::ceil(t * 255)));
    // Niveaux 8 bits ; 256 marque un pixel transparent, qui ne compte pas
    std::vector<uint16_t> levels(static_cast<size_t>(w) * h * 3);
    eachPixel(static_cast<size_t>(w) * static_cast<size_t>(h), [&](size_t i) {
        for (size_t c = 0; c < 3; ++c) levels[i * 3 + c] = px[i * 4 + 3] <= 0 ? 256 : toByte(px[i * 4 + c]);
    });
    const auto at = [&](int x, int y, int c) { return levels[(static_cast<size_t>(std::clamp(y, 0, h - 1)) * w + std::clamp(x, 0, w - 1)) * 3 + c]; };
    FloatImage out = px;
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int c = 0; c < 3; ++c) {
            std::array<int, 257> hist{};
            for (int dy = -radius; dy <= radius; ++dy)
                for (int dx = -radius; dx <= radius; ++dx) ++hist[at(dx, y + dy, c)];
            for (int x = 0; x < w; ++x) {
                const size_t o = (static_cast<size_t>(y) * w + x) * 4;
                if (px[o + 3] > 0) {
                    const float v0 = px[o + c];
                    const int k0 = toByte(v0);
                    double acc = 0, wsum = 0;
                    for (int k = std::max(0, k0 - reach); k <= std::min(255, k0 + reach); ++k) {
                        const int cnt = hist[static_cast<size_t>(k)];
                        if (!cnt) continue;
                        const float v = k / 255.0f, wt = std::max(0.0f, 1 - std::abs(v - v0) / t);
                        acc += static_cast<double>(v * wt) * cnt;
                        wsum += static_cast<double>(wt) * cnt;
                    }
                    out[o + c] = wsum > 0 ? static_cast<float>(acc / wsum) : v0;
                }
                if (x + 1 == w) break;
                for (int dy = -radius; dy <= radius; ++dy) {
                    --hist[at(x - radius, y + dy, c)];
                    ++hist[at(x + radius + 1, y + dy, c)];
                }
            }
        }
    });
    px = std::move(out);
}

void highPass(FloatImage& px, int w, int h, float radius, float middle)
{
    if (w <= 0 || h <= 0) return;
    FloatImage blurred = px;
    premultiply(blurred);
    // Les grands rayons prennent les trois moyennes du flou gaussien (PhotoCraft)
    if (radius >= 64) boxPasses(blurred, w, h, boxesForGauss(radius, 3));
    else convolveSeparable(blurred, w, h, measuredKernel(radius));
    eachPixel(px.size() / 4, [&](size_t pixel) {
        const size_t i = pixel * 4;
        if (px[i + 3] <= 0) return;
        const float a = blurred[i + 3];
        for (int c = 0; c < 3; ++c) px[i + c] += (c ? middle : 0.5f) - (a > 1e-7f ? blurred[i + c] / a : 0);
    });
}

namespace {

// Extrême de chaque fenêtre de k valeurs de v (van Herk / Gil-Werman) : out[i] = extrême de v[i .. i + k)
void runningExtreme(const std::vector<float>& v, int k, bool maximum, std::vector<float>& out)
{
    const int n = static_cast<int>(v.size());
    out.clear();
    if (k <= 1) {
        out = v;
        return;
    }
    if (n < k) return;
    const auto pick = [maximum](float a, float b) { return maximum ? std::max(a, b) : std::min(a, b); };
    std::vector<float> pre = v, suf = v;
    for (int i = 1; i < n; ++i)
        if (i % k) pre[static_cast<size_t>(i)] = pick(pre[static_cast<size_t>(i - 1)], v[static_cast<size_t>(i)]);
    for (int i = n - 2; i >= 0; --i)
        if ((i + 1) % k) suf[static_cast<size_t>(i)] = pick(suf[static_cast<size_t>(i + 1)], v[static_cast<size_t>(i)]);
    for (int i = 0; i + k <= n; ++i) out.push_back(pick(suf[static_cast<size_t>(i)], pre[static_cast<size_t>(i + k - 1)]));
}

} // namespace

void minMax(FloatImage& px, int w, int h, float radius, bool maximum, bool round)
{
    if (w <= 0 || h <= 0 || (round ? std::floor(radius) : std::round(radius)) < 1) return;
    // Sur un calque avec de la transparence, l'opacité va à l'envers des couleurs : Minimum agrandit l'opaque, Maximum le
    // réduit, et un pixel vide ne compte pas dans la couleur (PhotoCraft #30886, #30771)
    const size_t pixels = px.size() / 4;
    const bool transparent = std::ranges::any_of(std::views::iota(size_t{0}, pixels), [&](size_t i) { return px[i * 4 + 3] < 1; });
    FloatImage before;
    if (transparent) {
        before = px;
        const float never = maximum ? std::numeric_limits<float>::lowest() : std::numeric_limits<float>::max(); // perd contre tout autre
        eachPixel(pixels, [&](size_t i) {
            if (px[i * 4 + 3] <= 0) std::fill_n(&px[i * 4], 3, never);
            px[i * 4 + 3] = -px[i * 4 + 3];
        });
    }
    const auto pick = [maximum](float a, float b) { return maximum ? std::max(a, b) : std::min(a, b); };
    const auto at = [&](int x, int y, int c) { return px[(static_cast<size_t>(std::clamp(y, 0, h - 1)) * w + std::clamp(x, 0, w - 1)) * 4 + c]; };
    FloatImage res(px.size());
    if (!round) {
        // Carré : extrême des lignes, puis des colonnes
        const int r = static_cast<int>(std::lround(radius));
        const int k = 2 * r + 1;
        FloatImage tmp(px.size());
        parallelFor(static_cast<size_t>(h), [&](size_t yy) {
            std::vector<float> line, ext;
            const int y = static_cast<int>(yy);
            for (int c = 0; c < 4; ++c) {
                line.clear();
                for (int x = -r; x < w + r; ++x) line.push_back(at(x, y, c));
                runningExtreme(line, k, maximum, ext);
                for (int x = 0; x < w; ++x) tmp[(static_cast<size_t>(y) * w + x) * 4 + c] = ext[static_cast<size_t>(x)];
            }
        });
        parallelFor(static_cast<size_t>(w), [&](size_t xx) {
            std::vector<float> line, ext;
            const int x = static_cast<int>(xx);
            for (int c = 0; c < 4; ++c) {
                line.clear();
                for (int y = -r; y < h + r; ++y) line.push_back(tmp[(static_cast<size_t>(std::clamp(y, 0, h - 1)) * w + x) * 4 + c]);
                runningExtreme(line, k, maximum, ext);
                for (int y = 0; y < h; ++y) res[(static_cast<size_t>(y) * w + x) * 4 + c] = ext[static_cast<size_t>(y)];
            }
        });
    } else {
        // Disque de rayon r + 0,5, comme Photoshop (PhotoCraft #15156) : chaque ligne du disque est une fenêtre horizontale
        // des dx avec dx² + dy² <= r² + r (rayon 5 : demi-largeurs 5, 5, 5, 4, 3, 2)
        const int ri = static_cast<int>(std::floor(radius));
        std::fill(res.begin(), res.end(), maximum ? -1e30f : 1e30f);
        parallelFor(static_cast<size_t>(h), [&](size_t yy) {
            std::vector<float> line, ext;
            const int y = static_cast<int>(yy);
            for (int dy = -ri; dy <= ri; ++dy) {
                const int lim = ri * ri + ri - dy * dy;
                int hw = static_cast<int>(std::sqrt(static_cast<double>(lim)));
                while (hw * hw > lim) --hw;
                while ((hw + 1) * (hw + 1) <= lim) ++hw;
                for (int c = 0; c < 4; ++c) {
                    line.clear();
                    for (int x = -hw; x < w + hw; ++x) line.push_back(at(x, y + dy, c));
                    runningExtreme(line, 2 * hw + 1, maximum, ext);
                    for (int x = 0; x < w; ++x) {
                        float& o = res[(static_cast<size_t>(y) * w + x) * 4 + c];
                        o = pick(o, ext[static_cast<size_t>(x)]);
                    }
                }
            }
        });
    }
    px = std::move(res);
    if (!transparent) return;
    eachPixel(pixels, [&](size_t i) {
        px[i * 4 + 3] = -px[i * 4 + 3];
        // Vide avant et après : il garde sa couleur, peut-être qu'aucun voisin ne comptait
        if (px[i * 4 + 3] <= 0 && before[i * 4 + 3] <= 0) std::copy_n(&before[i * 4], 4, &px[i * 4]);
    });
}

void offset(FloatImage& px, int w, int h, int dx, int dy, Undefined undefined, const float fill[4])
{
    if (w <= 0 || h <= 0) return;
    FloatImage res(px.size());
    const auto map = [undefined](int p, int n) -> int {
        switch (undefined) {
        case Undefined::Wrap: return ((p % n) + n) % n;
        case Undefined::Repeat: return std::clamp(p, 0, n - 1);
        case Undefined::Fill: return p >= 0 && p < n ? p : -1;
        }
        return -1;
    };
    for (int y = 0; y < h; ++y) {
        const int sy = map(y - dy, h);
        for (int x = 0; x < w; ++x) {
            const int sx = map(x - dx, w);
            float* o = &res[(static_cast<size_t>(y) * w + x) * 4];
            if (sx < 0 || sy < 0) std::copy(fill, fill + 4, o);
            else std::copy_n(&px[(static_cast<size_t>(sy) * w + sx) * 4], 4, o);
        }
    }
    px = std::move(res);
}

void mosaic(FloatImage& px, int w, int h, int x0, int y0, int cell)
{
    if (w <= 0 || h <= 0 || cell < 1) return;
    // Cellules alignées sur le coin du document (0, 0)
    const auto floorDiv = [](int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); };
    for (int cy = floorDiv(y0, cell); cy * cell < y0 + h; ++cy)
        for (int cx = floorDiv(x0, cell); cx * cell < x0 + w; ++cx) {
            const int xa = std::max(0, cx * cell - x0), xb = std::min(w, (cx + 1) * cell - x0);
            const int ya = std::max(0, cy * cell - y0), yb = std::min(h, (cy + 1) * cell - y0);
            double sum[4] = {};
            int count = 0;
            for (int y = ya; y < yb; ++y)
                for (int x = xa; x < xb; ++x) {
                    const float* p = &px[(static_cast<size_t>(y) * w + x) * 4];
                    for (int c = 0; c < 3; ++c) sum[c] += p[c] * p[3];
                    sum[3] += p[3];
                    ++count;
                }
            if (!count) continue;
            float avg[4];
            avg[3] = static_cast<float>(sum[3] / count);
            for (int c = 0; c < 3; ++c) avg[c] = sum[3] > 1e-9 ? static_cast<float>(sum[c] / sum[3]) : 0;
            for (int y = ya; y < yb; ++y)
                for (int x = xa; x < xb; ++x) std::copy(avg, avg + 4, &px[(static_cast<size_t>(y) * w + x) * 4]);
        }
}

void emboss(FloatImage& px, int w, int h, float angle, float height, float amount)
{
    if (w <= 0 || h <= 0) return;
    // De −360 à 360 ; un tour entier vaut 180, et non 0, comme dans Photoshop (PhotoCraft #29756)
    if (std::abs(angle) >= 360) angle = 180;
    const float rad = angle * 3.14159265f / 180, hh = std::max(1.0f, height);
    const int dx = static_cast<int>(std::lround(std::cos(rad) * hh)), dy = static_cast<int>(std::lround(-std::sin(rad) * hh));
    const float k = amount / 100;
    const auto luma = [&](int x, int y) {
        const float* p = &px[(static_cast<size_t>(std::clamp(y, 0, h - 1)) * w + std::clamp(x, 0, w - 1)) * 4];
        return 0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2];
    };
    FloatImage res = px;
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int x = 0; x < w; ++x) {
            const float g = std::clamp(0.5f + k * (luma(x + dx, y + dy) - luma(x - dx, y - dy)), 0.0f, 1.0f);
            float* o = &res[(static_cast<size_t>(y) * w + x) * 4];
            o[0] = o[1] = o[2] = g;
        }
    });
    px = std::move(res);
}

void findEdges(FloatImage& px, int w, int h)
{
    if (w <= 0 || h <= 0) return;
    FloatImage res = px;
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int x = 0; x < w; ++x)
            for (int c = 0; c < 3; ++c) {
                // Un voisin vide compte pour du blanc, quelle que soit la couleur qu'il cache (PhotoCraft #30260)
                const auto g = [&](int ox, int oy) {
                    const float* p = &px[(static_cast<size_t>(std::clamp(y + oy, 0, h - 1)) * w + std::clamp(x + ox, 0, w - 1)) * 4];
                    return p[3] == 0 ? 1.0f : p[c];
                };
                const float gx = (g(1, -1) + 2 * g(1, 0) + g(1, 1)) - (g(-1, -1) + 2 * g(-1, 0) + g(-1, 1));
                const float gy = (g(-1, 1) + 2 * g(0, 1) + g(1, 1)) - (g(-1, -1) + 2 * g(0, -1) + g(1, -1));
                res[(static_cast<size_t>(y) * w + x) * 4 + c] = 1 - std::clamp(std::sqrt(gx * gx + gy * gy), 0.0f, 1.0f);
            }
    });
    px = std::move(res);
}

void solarize(FloatImage& px, int, int)
{
    for (size_t i = 0; i < px.size(); i += 4)
        for (int c = 0; c < 3; ++c)
            if (px[i + c] > 0.5f) px[i + c] = 1 - px[i + c];
}

namespace {

// Échantillon bilinéaire (centres des pixels en .5) d'une image non prémultipliée : couleur moyenne pondérée par
// l'alpha ; hors de area, bords répétés (wrap : bouclés). px commence en (left, top)
void sample(const FloatImage& px, int w, float x, float y, Rect area, bool wrap, float out[4], int left = 0, int top = 0)
{
    const float fx = x - 0.5f, fy = y - 0.5f;
    const float x0f = std::floor(fx), y0f = std::floor(fy);
    const float ax = fx - x0f, ay = fy - y0f;
    const int x0 = static_cast<int>(x0f), y0 = static_cast<int>(y0f);
    const auto clampX = [&](int v) { return wrap ? area.x + (((v - area.x) % area.w) + area.w) % area.w : std::clamp(v, area.x, area.right() - 1); };
    const auto clampY = [&](int v) { return wrap ? area.y + (((v - area.y) % area.h) + area.h) % area.h : std::clamp(v, area.y, area.bottom() - 1); };
    float acc[3] = {}, accA = 0;
    const float wts[4] = {(1 - ax) * (1 - ay), ax * (1 - ay), (1 - ax) * ay, ax * ay};
    for (int k = 0; k < 4; ++k) {
        if (wts[k] <= 0) continue;
        const float* p = &px[(static_cast<size_t>(clampY(y0 + k / 2) - top) * w + (clampX(x0 + k % 2) - left)) * 4];
        for (int c = 0; c < 3; ++c) acc[c] += p[c] * p[3] * wts[k];
        accA += p[3] * wts[k];
    }
    for (int c = 0; c < 3; ++c) out[c] = accA > 0 ? acc[c] / accA : 0;
    out[3] = accA;
}

// Chaque pixel du cadre prend l'échantillon de f(centre du pixel). (left, top) : la place de px dans l'image où f compte, dont il
// n'est qu'une partie ; les arrondis sont alors ceux de l'image entière
template <class F> void remap(FloatImage& px, int w, int h, Rect frame, bool wrap, const F& f, int left = 0, int top = 0)
{
    frame = frame.intersected({0, 0, w, h});
    if (frame.empty()) return;
    FloatImage res = px;
    parallelFor(static_cast<size_t>(frame.h), [&](size_t row) {
        const int y = frame.y + static_cast<int>(row);
        for (int x = frame.x; x < frame.right(); ++x) {
            const auto [sx, sy] = f(static_cast<float>(x + left) + 0.5f, static_cast<float>(y + top) + 0.5f);
            sample(px, w, sx, sy, frame.translated(left, top), wrap, &res[(static_cast<size_t>(y) * w + x) * 4], left, top);
        }
    });
    px = std::move(res);
}

// Centre et demi-axes de l'ellipse inscrite dans le cadre (Tourbillon, Contraction, Sphérisation)
struct Ellipse {
    float cx, cy, hx, hy;
};
Ellipse ellipseOf(Rect f)
{
    return {f.x + f.w / 2.0f, f.y + f.h / 2.0f, f.w / 2.0f, f.h / 2.0f};
}

float sphere1d(float rn, float a)
{
    const float target = a >= 0 ? std::asin(rn) * 2 / 3.14159265f : std::sin(rn * 1.5707963f);
    return rn + std::abs(a) * (target - rn);
}

} // namespace

void motionBlur(FloatImage& px, int w, int h, float angle, float distance)
{
    if (w <= 0 || h <= 0 || std::abs(distance) < 0.5f) return;
    // Échantillons le long du segment, fusionnés en un noyau de taps entiers
    const float d = std::abs(distance), rad = angle * 3.14159265f / 180;
    const float s = std::sin(rad), c = std::cos(rad);
    const int steps = static_cast<int>(std::ceil(d));
    struct Tap {
        int dx, dy;
        float w;
    };
    std::vector<Tap> taps;
    const float k = 1.0f / (steps + 1);
    for (int i = 0; i <= steps; ++i) {
        const float t = static_cast<float>(i) / steps - 0.5f;
        const float ox = c * d * t, oy = -s * d * t;
        const float x0 = std::floor(ox), y0 = std::floor(oy), ax = ox - x0, ay = oy - y0;
        const float wts[4] = {(1 - ax) * (1 - ay), ax * (1 - ay), (1 - ax) * ay, ax * ay};
        for (int q = 0; q < 4; ++q) {
            if (wts[q] <= 0) continue;
            const int tx = static_cast<int>(x0) + q % 2, ty = static_cast<int>(y0) + q / 2;
            auto it = std::find_if(taps.begin(), taps.end(), [&](const Tap& t2) { return t2.dx == tx && t2.dy == ty; });
            if (it == taps.end()) taps.push_back({tx, ty, wts[q] * k});
            else it->w += wts[q] * k;
        }
    }
    premultiply(px);
    FloatImage res(px.size());
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int x = 0; x < w; ++x) {
            float acc[4] = {};
            for (const Tap& t : taps) {
                const float* p = &px[(static_cast<size_t>(std::clamp(y + t.dy, 0, h - 1)) * w + std::clamp(x + t.dx, 0, w - 1)) * 4];
                for (int ch = 0; ch < 4; ++ch) acc[ch] += p[ch] * t.w;
            }
            std::copy(acc, acc + 4, &res[(static_cast<size_t>(y) * w + x) * 4]);
        }
    });
    px = std::move(res);
    unpremultiply(px);
}

void radialBlur(FloatImage& px, int w, int h, Rect frame, float amount, RadialMethod method, int quality, float fcx, float fcy)
{
    frame = frame.intersected({0, 0, w, h});
    if (frame.empty()) return;
    const float cx = frame.x + frame.w * fcx, cy = frame.y + frame.h * fcy;
    amount = std::clamp(amount, 0.0f, 100.0f);
    const int maxIntervals = quality == 0 ? 64 : quality == 1 ? 256 : 4096;
    const auto intervals = [maxIntervals](float len) { return std::clamp(static_cast<int>(std::ceil(len)), 1, maxIntervals); };
    FloatImage res = px;
    parallelFor(static_cast<size_t>(frame.h), [&](size_t row) {
        const int y = frame.y + static_cast<int>(row);
        float tmp[4];
        for (int x = frame.x; x < frame.right(); ++x) {
            const float dx = x + 0.5f - cx, dy = y + 0.5f - cy, r = std::sqrt(dx * dx + dy * dy);
            float acc[4] = {};
            int count = 0;
            const auto add = [&](float sx, float sy) {
                sample(px, w, sx, sy, frame, false, tmp);
                for (int c = 0; c < 3; ++c) acc[c] += tmp[c] * tmp[3];
                acc[3] += tmp[3];
                ++count;
            };
            if (method == RadialMethod::Spin) {
                const float arc = amount * 3.14159265f / 180;
                const int n = intervals(arc * r);
                for (int i = 0; i <= n; ++i) {
                    const float t = (static_cast<float>(i) / n - 0.5f) * arc, s = std::sin(t), c = std::cos(t);
                    add(cx + dx * c - dy * s, cy + dx * s + dy * c);
                }
            } else {
                // Des deux côtés du pixel, jusqu'à quantité/500 du rayon : les traînées mesurées dans Photoshop (PhotoCraft #30121)
                const float span = amount / 250;
                const int n = intervals(span * r);
                for (int i = 0; i <= n; ++i) {
                    const float k = 1 + (static_cast<float>(i) / n - 0.5f) * span;
                    add(cx + dx * k, cy + dy * k);
                }
            }
            float* o = &res[(static_cast<size_t>(y) * w + x) * 4];
            o[3] = acc[3] / count;
            for (int c = 0; c < 3; ++c) o[c] = acc[3] > 1e-9f ? acc[c] / acc[3] : 0;
        }
    });
    px = std::move(res);
}

void twirl(FloatImage& px, int w, int h, Rect frame, float angle)
{
    if (angle == 0) return; // relire chaque pixel à sa place l'arrondirait encore
    // Sens horaire pour un angle positif, tout l'angle au centre et le carré de la distance au bord ailleurs ; le centre est
    // le milieu du pixel central, celui de droite et du bas d'un côté pair (mesures de PhotoCraft, #32296)
    Ellipse e = ellipseOf(frame);
    e.cx = static_cast<float>(frame.x + frame.w / 2) + 0.5f;
    e.cy = static_cast<float>(frame.y + frame.h / 2) + 0.5f;
    const float a = angle * 3.14159265f / 180;
    remap(px, w, h, frame, false, [&](float x, float y) -> std::pair<float, float> {
        if (e.hx <= 0 || e.hy <= 0) return {x, y};
        const float u = (x - e.cx) / e.hx, v = (y - e.cy) / e.hy, r = std::sqrt(u * u + v * v);
        if (r >= 1) return {x, y};
        const float t = a * (1 - r) * (1 - r), s = std::sin(t), c = std::cos(t);
        return {e.cx + (u * c + v * s) * e.hx, e.cy + (v * c - u * s) * e.hy};
    });
}

void pinch(FloatImage& px, int w, int h, Rect frame, float amount)
{
    const Ellipse e = ellipseOf(frame);
    const float a = std::clamp(amount / 100, -1.0f, 1.0f);
    remap(px, w, h, frame, false, [&](float x, float y) -> std::pair<float, float> {
        if (e.hx <= 0 || e.hy <= 0) return {x, y};
        const float u = (x - e.cx) / e.hx, v = (y - e.cy) / e.hy, r = std::sqrt(u * u + v * v);
        if (r >= 1) return {x, y};
        const float k = 1 + a * 0.795f * std::pow(1 - r * r, 2.05f); // le profil de Photoshop, mesuré par PhotoCraft
        return {e.cx + u * k * e.hx, e.cy + v * k * e.hy};
    });
}

void spherize(FloatImage& px, int w, int h, Rect frame, float amount, SpherizeMode mode)
{
    const float a = std::clamp(amount / 100, -1.0f, 1.0f);
    if (a == 0 || frame.empty()) return;
    // Le centre est le milieu du pixel central (celui de droite et du bas d'un côté pair), l'ellipse perd un pixel sur son grand
    // axe, et le premier et le dernier pixel de chaque ligne et colonne restent (mesures de PhotoCraft, #32042)
    Ellipse e = ellipseOf(frame);
    const float k = 1 - 1 / std::max({e.hx, e.hy, 1.0f});
    e = {static_cast<float>(frame.x + frame.w / 2) + 0.5f, static_cast<float>(frame.y + frame.h / 2) + 0.5f, e.hx * k, e.hy * k};
    const auto atEnd = [](float at, int start, int end) { return at <= static_cast<float>(start) + 0.5f || at >= static_cast<float>(end) - 0.5f; };
    remap(px, w, h, frame, false, [&](float x, float y) -> std::pair<float, float> {
        const float dx = x - e.cx, dy = y - e.cy;
        const bool endX = atEnd(x, frame.x, frame.right()), endY = atEnd(y, frame.y, frame.bottom());
        switch (mode) {
        case SpherizeMode::Normal: {
            if (endX || endY) return {x, y};
            const float u = dx / e.hx, v = dy / e.hy, r = std::sqrt(u * u + v * v);
            if (r >= 1 || r <= 0) return {x, y};
            const float bend = sphere1d(r, a) / r;
            return {e.cx + u * bend * e.hx, e.cy + v * bend * e.hy};
        }
        case SpherizeMode::Horizontal:
            if (endX || std::abs(dx) >= e.hx) return {x, y};
            return {e.cx + (dx < 0 ? -1.0f : 1.0f) * e.hx * sphere1d(std::abs(dx) / e.hx, a), y};
        case SpherizeMode::Vertical:
            if (endY || std::abs(dy) >= e.hy) return {x, y};
            return {x, e.cy + (dy < 0 ? -1.0f : 1.0f) * e.hy * sphere1d(std::abs(dy) / e.hy, a)};
        }
        return {x, y};
    });
}

namespace {

// Ondulation : un motif fixe, somme d'ondes ajustée aux déplacements mesurés de chaque pixel (PhotoCraft #31797). Chaque onde
// a sa hauteur en pixels à 100 %, puis, pour le déplacement en largeur et celui en hauteur, le nombre de périodes en largeur et
// en hauteur dans kRipplePeriod pixels, et la phase
constexpr int kRipplePeriod = 99;
struct RippleTerm {
    int across, down;
    float phase;
};
struct RippleWave {
    float height;
    RippleTerm x, y;
};
constexpr RippleWave kRippleSmall[] = {
    {0.496f, {4, -4, 4.209f}, {4, -4, 5.152f}},   {0.461f, {20, -4, 3.65f}, {4, -20, 5.584f}}, {0.311f, {0, -6, 1.859f}, {6, 0, 2.805f}},
    {0.21f, {28, -4, 3.2f}, {4, -28, 5.971f}},    {0.205f, {4, -6, 3.334f}, {6, -4, 4.441f}},  {0.093f, {28, -2, 3.974f}, {2, -28, 0.5f}},
    {0.086f, {24, -8, 0.903f}, {8, -24, 1.984f}}, {0.059f, {12, -4, 4.271f}, {4, -12, 5.027f}},
};
constexpr RippleWave kRippleMedium[] = {
    {0.517f, {7, -2, 5.053f}, {2, -7, 0.374f}}, {0.496f, {1, -4, 3.449f}, {4, -1, 5.152f}}, {0.468f, {4, -6, 4.099f}, {6, -4, 3.676f}},
    {0.461f, {5, -4, 6.127f}, {4, -5, 5.583f}}, {0.347f, {2, -8, 4.966f}, {8, -2, 2.809f}}, {0.344f, {3, -2, 0.79f}, {2, -3, 1.526f}},
    {0.311f, {0, 6, 1.282f}, {6, 0, 2.806f}},   {0.21f, {7, -4, 4.153f}, {4, -7, 5.969f}},  {0.205f, {1, -6, 2.573f}, {6, -1, 4.44f}},
    {0.105f, {3, -6, 1.195f}, {6, -3, 4.232f}}, {0.086f, {6, -8, 2.62f}, {8, -6, 1.981f}},  {0.059f, {3, -4, 1.988f}, {4, -3, 5.027f}},
};
constexpr RippleWave kRippleLarge[] = {
    {2.046f, {1, -2, 2.703f}, {2, -1, 1.201f}}, {1.888f, {3, -6, 2.078f}, {6, -3, 3.349f}}, {1.806f, {2, -2, 5.977f}, {2, -2, 0.275f}},
    {0.886f, {3, -2, 2.668f}, {2, -3, 5.932f}}, {0.735f, {0, 2, 1.567f}, {2, 0, 6.263f}},
};

// Le déplacement de chaque place du motif à 100 %, ligne par ligne
template <size_t N> std::vector<std::pair<float, float>> rippleShifts(const RippleWave (&waves)[N])
{
    const auto term = [](const RippleTerm& t, int x, int y) {
        const int turn = ((t.across * x + t.down * y) % kRipplePeriod + kRipplePeriod) % kRipplePeriod;
        return std::sin(static_cast<float>(turn) / kRipplePeriod * 6.2831853f + t.phase);
    };
    std::vector<std::pair<float, float>> out;
    out.reserve(static_cast<size_t>(kRipplePeriod) * kRipplePeriod);
    for (int y = 0; y < kRipplePeriod; ++y)
        for (int x = 0; x < kRipplePeriod; ++x) {
            auto& [dx, dy] = out.emplace_back(0.0f, 0.0f);
            for (const RippleWave& wave : waves) {
                dx += wave.height * term(wave.x, x, y);
                dy += wave.height * term(wave.y, x, y);
            }
        }
    return out;
}

const std::vector<std::pair<float, float>>& ripplePattern(RippleSize size)
{
    static const auto small = rippleShifts(kRippleSmall), medium = rippleShifts(kRippleMedium), large = rippleShifts(kRippleLarge);
    return size == RippleSize::Small ? small : size == RippleSize::Medium ? medium : large;
}

} // namespace

float rippleReach(float amount, RippleSize size)
{
    float most = 0;
    for (const auto& [dx, dy] : ripplePattern(size)) most = std::max({most, std::abs(dx), std::abs(dy)});
    return std::abs(amount) / 100 * most;
}

void ripple(FloatImage& px, int w, int h, Rect frame, float amount, RippleSize size, float scale)
{
    const auto& pattern = ripplePattern(size);
    const float k = amount / 100 * scale;
    const auto place = [scale](float at, int start) {
        const int i = static_cast<int>(std::floor((at - static_cast<float>(start)) / scale)) % kRipplePeriod;
        return static_cast<size_t>(i < 0 ? i + kRipplePeriod : i);
    };
    remap(px, w, h, frame, false, [&](float x, float y) -> std::pair<float, float> {
        const auto [dx, dy] = pattern[place(y, frame.y) * kRipplePeriod + place(x, frame.x)];
        return {x + k * dx, y + k * dy};
    });
}

void wave(FloatImage& px, int w, int h, Rect frame, const WaveSpec& spec)
{
    const int n = std::clamp(spec.generators, 1, 64);
    const auto lerp = [](float a, float b, float t) { return a + std::max(0.0f, b - a) * t; };
    struct Gen {
        float len, amp, p1, p2;
    };
    std::vector<Gen> gens;
    // Une Sinusoïde s'étend sur deux longueurs d'onde et culmine à 25/32 de l'amplitude (PhotoCraft #32438)
    const bool sine = spec.type == WaveType::Sine;
    const float period = sine ? 2.0f : 1.0f, height = sine ? 25.0f / 32 : 1.0f;
    for (int i = 0; i < n; ++i) {
        const auto r = [&](int k) { return hash01(i, k, 7, spec.seed); };
        gens.push_back({std::max(1.0f, lerp(spec.wavelengthMin, spec.wavelengthMax, r(1))) * period, lerp(spec.amplitudeMin, spec.amplitudeMax, r(2)) * height,
                        r(3) * 6.2831853f, r(4) * 6.2831853f});
    }
    // Triangle et Carré partent du coin du premier pixel, sans hasard, et vont moins loin que la Sinusoïde (PhotoCraft #32439)
    const auto shape = [&](float position, float length, float phase) {
        const float turns = (position - 0.5f) / length, p = turns - std::floor(turns);
        switch (spec.type) {
        case WaveType::Sine: return std::sin(6.2831853f * position / length + phase);
        case WaveType::Triangle: return 25.0f / 64 * (1 - 4 * std::abs(p - 0.5f));
        case WaveType::Square: return p < 0.5f ? 25.0f / 32 : -25.0f / 32;
        }
        return 0.0f;
    };
    const auto visible = frame.intersected({0, 0, w, h});
    if (visible.empty()) return;
    // Le déplacement horizontal est constant sur une ligne, le vertical sur
    // une colonne. Calculer chaque somme une seule fois, avant le rééchantillonnage.
    const auto offsets = [&](int start, int count, int origin, float Gen::*phase, int percent) {
        const float scale = std::clamp(percent, 1, 100) / 100.f;
        std::vector<float> result(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i) {
            const float pos = (start + i + .5f) - origin;
            float sum = 0;
            for (const Gen& g : gens) sum += g.amp * shape(pos, g.len, g.*phase);
            result[i] = sum * scale; // les générateurs s'ajoutent (PhotoCraft #32440)
        }
        return result;
    };
    const auto dx = offsets(visible.y, visible.h, frame.y, &Gen::p1, spec.scaleH);
    const auto dy = offsets(visible.x, visible.w, frame.x, &Gen::p2, spec.scaleV);
    // Reboucler : la position revient d'abord dans l'image, puis le dernier pixel se répète sur la couture (PhotoCraft #32443)
    const auto inside = [&spec](float position, int start, int length) {
        const float first = static_cast<float>(start) + 0.5f, offset = position - first;
        if (!spec.wrap || (offset >= 0 && offset < static_cast<float>(length))) return position;
        // Un arrondi juste avant le premier centre ne saute pas au dernier pixel
        if (offset < 0 && -offset <= std::numeric_limits<float>::epsilon() * std::max(std::abs(first), 1.0f)) return first;
        const float n = static_cast<float>(std::max(length, 1)), rest = std::fmod(offset, n);
        return first + (rest < 0 ? rest + n : rest);
    };
    remap(px, w, h, visible, false, [&](float x, float y) -> std::pair<float, float> {
        return {inside(x + dx[static_cast<int>(y) - visible.y], visible.x, visible.w), inside(y + dy[static_cast<int>(x) - visible.x], visible.y, visible.h)};
    });
}

void polarCoordinates(FloatImage& px, int w, int h, Rect frame, bool toPolar)
{
    const float fw = std::max(1, frame.w), fh = std::max(1, frame.h);
    const float cx = frame.x + fw / 2, cy = frame.y + fh / 2, hx = fw / 2, hy = fh / 2;
    // Le côté polaire est l'ellipse inscrite dans l'image, un cercle seulement quand elle est carrée (PhotoCraft #31638)
    // Photoshop : angle compté depuis midi dans le sens inverse des aiguilles ; carte évaluée aux coins des pixels
    remap(px, w, h, frame, false, [&](float xc, float yc) -> std::pair<float, float> {
        const float x = xc - 0.5f, y = yc - 0.5f;
        float sx, sy;
        if (toPolar) {
            const float dx = x - cx, dy = (y - cy) * (hx / hy);
            float theta = std::atan2(-dx, -dy);
            if (theta <= 0) theta += 6.2831853f;
            const float r = std::sqrt(dx * dx + dy * dy);
            sx = frame.x + theta / 6.2831853f * fw;
            sy = frame.y + r / hx * fh;
        } else {
            const float theta = (x + 1 - frame.x) / fw * 6.2831853f, r = (y - frame.y) / fh;
            sx = cx - r * hx * std::sin(theta);
            sy = cy - r * hy * std::cos(theta);
        }
        return {sx + 0.5f, sy + 0.5f};
    });
}

namespace {

float cloudHash(int x, int y, uint32_t seed)
{
    uint32_t hv = (static_cast<uint32_t>(x) * 0x8da6b343u) ^ (static_cast<uint32_t>(y) * 0xd8163841u) ^ (seed * 0xcb1ab31fu);
    hv ^= hv >> 13;
    hv *= 0x5bd1e995u;
    hv ^= hv >> 15;
    return static_cast<float>(hv & 0x00ffffffu) / static_cast<float>(0x00ffffffu);
}

// La trame des Nuages le long d'un axe : ses cases par pixel, et où chaque octave boucle (0 : nulle part). Un côté multiple
// de 128 pixels ou puissance de deux boucle, chaque côté pour lui-même (PhotoCraft #8999, #30230) ; quand les cases d'un
// multiple de 128 ne tombent pas juste, elles s'ajustent à lui, deux au moins
struct CloudAxis {
    float freq;
    std::array<int, 8> wraps{};

    CloudAxis(int length, uint32_t scale) : freq(4.0f / static_cast<float>(scale))
    {
        const bool blocks = length >= 128 && length % 128 == 0;
        if (length < 2 || (!blocks && (length & (length - 1)))) return;
        const uint64_t size = static_cast<uint64_t>(length);
        if (blocks && size * 4 % scale) {
            const uint64_t cells = std::max<uint64_t>((size * 8 + scale) / (uint64_t{scale} * 2), 2);
            freq = static_cast<float>(cells) / static_cast<float>(length);
            for (size_t o = 0; o < wraps.size(); ++o) wraps[o] = static_cast<int>(cells << o);
            return;
        }
        for (size_t o = 0; o < wraps.size(); ++o)
            if (const uint64_t span = (size * 4) << o; span % scale == 0) wraps[o] = static_cast<int>(span / scale);
    }
};

// Bruit de valeur lissé sur 8 octaves, entre 0 et 1, étiré autour du gris moyen (PhotoCraft, clouds_at)
float cloudsValue(float x, float y, uint32_t seed, const CloudAxis& across, const CloudAxis& down)
{
    float sum = 0, amp = 1, freqX = across.freq, freqY = down.freq, norm = 0;
    for (uint32_t o = 0; o < 8; ++o) {
        const float fx = x * freqX, fy = y * freqY;
        const int ix = static_cast<int>(std::floor(fx)), iy = static_cast<int>(std::floor(fy));
        const float tx = fx - ix, ty = fy - iy;
        const float sx = tx * tx * (3 - 2 * tx), sy = ty * ty * (3 - 2 * ty);
        const uint32_t s = seed + o * 7919u;
        const auto lines = [](int i, int n) -> std::pair<int, int> {
            if (n <= 0) return {i, i + 1};
            const int a = ((i % n) + n) % n;
            return {a, a + 1 == n ? 0 : a + 1};
        };
        const auto [x0, x1] = lines(ix, across.wraps[o]);
        const auto [y0, y1] = lines(iy, down.wraps[o]);
        const float top = cloudHash(x0, y0, s) + (cloudHash(x1, y0, s) - cloudHash(x0, y0, s)) * sx;
        const float bot = cloudHash(x0, y1, s) + (cloudHash(x1, y1, s) - cloudHash(x0, y1, s)) * sx;
        sum += (top + (bot - top) * sy) * amp;
        norm += amp;
        amp *= 0.5f;
        freqX *= 2;
        freqY *= 2;
    }
    constexpr float contrast = 2.2f;
    const float hh = std::sqrt(contrast * contrast - 1);
    const float d = (sum / norm - 0.5f) * 2 * hh;
    return std::clamp(0.5f + 0.5f * contrast / hh * d / std::sqrt(1 + d * d), 0.0f, 1.0f);
}

inline float lumaOf(const float* p)
{
    return 0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2];
}

} // namespace

void clouds(FloatImage& px, int w, int h, uint32_t seed, bool difference, const float fg[3], const float bg[3], Rect frame)
{
    if (w <= 0 || h <= 0) return;
    if (frame.empty()) frame = {0, 0, w, h};
    const uint32_t scale = std::clamp(static_cast<uint32_t>(std::max(frame.w, frame.h)), 64u, 2048u);
    const CloudAxis across(frame.w, scale), down(frame.h, scale);
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int x = 0; x < w; ++x) {
            const float t = cloudsValue(static_cast<float>(x - frame.x), static_cast<float>(y - frame.y), seed, across, down);
            float* p = &px[(static_cast<size_t>(y) * w + x) * 4];
            for (int c = 0; c < 3; ++c) {
                const float v = fg[c] + (bg[c] - fg[c]) * t;
                p[c] = difference ? std::abs(p[c] - v) : v;
            }
            if (!difference) p[3] = 1;
        }
    });
}

std::vector<float> filterLuma(const FloatImage& px)
{
    std::vector<float> l(px.size() / 4);
    for (size_t i = 0; i < l.size(); ++i) l[i] = lumaOf(&px[i * 4]);
    return l;
}

std::vector<float> filterLuma(const FloatImage& px, const FloatImage& black, const DocumentColor& c)
{
    if (!black.empty()) {
        std::vector<float> l(px.size() / 4);
        parallelFor(l.size() / 4096 + 1, [&](size_t part) {
            for (size_t i = part * 4096, end = std::min(l.size(), i + 4096); i < end; ++i) {
                const float ink[5] = {px[i * 4], px[i * 4 + 1], px[i * 4 + 2], black[i * 4], 1};
                l[i] = lumaOf(pixelToRgba(c.format, ink, c.cmyk.get()).data());
            }
        });
        return l;
    }
    if (c.format.mode == ColorMode::Rgb) return filterLuma(px);
    std::vector<float> l(px.size() / 4); // gris, et L du Lab
    for (size_t i = 0; i < l.size(); ++i) l[i] = px[i * 4];
    return l;
}

void facet(FloatImage& px, const std::vector<float>& luma, int w, int h)
{
    if (w <= 0 || h <= 0) return;
    FloatImage res = px;
    const auto at = [&](int x, int y) { return static_cast<size_t>(std::clamp(y, 0, h - 1)) * w + std::clamp(x, 0, w - 1); };
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int x = 0; x < w; ++x) {
            float bestVar = 1e30f, best[4] = {};
            for (const auto [qx, qy] : {std::pair{-2, -2}, std::pair{0, -2}, std::pair{-2, 0}, std::pair{0, 0}}) {
                float sum[4] = {}, s = 0, s2 = 0;
                for (int dy = 0; dy <= 2; ++dy)
                    for (int dx = 0; dx <= 2; ++dx) {
                        const size_t i = at(x + qx + dx, y + qy + dy);
                        for (size_t c = 0; c < 4; ++c) sum[c] += px[i * 4 + c];
                        const float l = luma[i];
                        s += l;
                        s2 += l * l;
                    }
                const float var = s2 / 9 - (s / 9) * (s / 9);
                if (var < bestVar) {
                    bestVar = var;
                    for (int c = 0; c < 4; ++c) best[c] = sum[c] / 9;
                }
            }
            std::copy(best, best + 4, &res[(static_cast<size_t>(y) * w + x) * 4]);
        }
    });
    px = std::move(res);
}

void fragment(FloatImage& px, int w, int h)
{
    if (w <= 0 || h <= 0) return;
    premultiply(px);
    FloatImage res(px.size());
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float* o = &res[(static_cast<size_t>(y) * w + x) * 4];
            // Les quatre copies en diagonale, comme la référence de PhotoCraft (6d1e6e360b)
            for (const auto [dx, dy] : {std::pair{-4, -4}, std::pair{4, -4}, std::pair{-4, 4}, std::pair{4, 4}}) {
                const float* p = &px[(static_cast<size_t>(std::clamp(y + dy, 0, h - 1)) * w + std::clamp(x + dx, 0, w - 1)) * 4];
                for (int c = 0; c < 4; ++c) o[c] += p[c] * 0.25f;
            }
        }
    px = std::move(res);
    unpremultiply(px);
}

void diffuse(FloatImage& px, const std::vector<float>& luma, int w, int h, int x0, int y0, DiffuseMode mode, uint32_t seed, bool byChannel)
{
    if (w <= 0 || h <= 0) return;
    FloatImage res = px;
    const auto at = [&](int x, int y) { return &px[(static_cast<size_t>(std::clamp(y, 0, h - 1)) * w + std::clamp(x, 0, w - 1)) * 4]; };
    const auto light = [&](int x, int y) { return luma[static_cast<size_t>(std::clamp(y, 0, h - 1)) * w + std::clamp(x, 0, w - 1)]; };
    static constexpr int ring[8][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float* o = &res[(static_cast<size_t>(y) * w + x) * 4];
            const float* me = at(x, y);
            const int dxDoc = x0 + x, dyDoc = y0 + y;
            if (mode == DiffuseMode::Anisotropic) {
                float best = 1e30f;
                int bx = 0, by = 0;
                const int start = static_cast<int>(hash01(dxDoc, dyDoc, 3, seed) * 8);
                for (int k = 0; k < 8; ++k) {
                    const int* d = ring[(start + k) % 8];
                    const float dist = std::abs(light(x + d[0], y + d[1]) - light(x, y));
                    if (dist < best) {
                        best = dist;
                        bx = d[0];
                        by = d[1];
                    }
                }
                const float* nb = at(x + bx, y + by);
                for (int c = 0; c < 4; ++c) o[c] = 0.5f * (me[c] + nb[c]);
                continue;
            }
            const auto [dx, dy] = ring[static_cast<int>(hash01(dxDoc, dyDoc, 1, seed) * 8) % 8]; // jamais le pixel même (PhotoCraft #29467)
            const float* nb = at(x + dx, y + dy);
            const auto partly = [](const float* p) { return p[3] > 0 && p[3] < 1; };
            if (byChannel && mode != DiffuseMode::Normal && !partly(me) && !partly(nb)) {
                const bool darken = mode == DiffuseMode::DarkenOnly;
                if (me[3] > 0 && nb[3] > 0) {
                    for (int c = 0; c < 4; ++c) o[c] = darken ? std::min(me[c], nb[c]) : std::max(me[c], nb[c]);
                } else if (me[3] > 0) {
                    if (darken) o[3] = 0; // sa couleur reste, pour un calque à transparence verrouillée
                } else if (nb[3] > 0 && !darken) {
                    std::copy(nb, nb + 4, o); // la couleur cachée d'un pixel transparent ne compte pas
                }
                continue;
            }
            if (nb[3] <= 0 && me[3] > 0 && mode != DiffuseMode::Normal) continue;
            const bool take = mode == DiffuseMode::DarkenOnly ? light(x + dx, y + dy) < light(x, y) : mode == DiffuseMode::LightenOnly ? light(x + dx, y + dy) > light(x, y) : true;
            if (take) std::copy(nb, nb + 4, o);
        }
    px = std::move(res);
}

void traceContour(FloatImage& px, int w, int h, float level, bool upper, SampleType sample, int channels, bool ink)
{
    if (w <= 0 || h <= 0) return;
    // Une valeur peut manquer le niveau d'un arrondi : un peu plus d'un pas de 16 bits. Les valeurs flottantes sont exactes, sauf
    // la clarté d'une encre, tirée d'une soustraction
    const float rounding = sample != SampleType::F32 ? 2e-5f : ink ? 1e-6f : 0.0f;
    const float t = std::clamp(level, 0.0f, 255.0f) / 255;
    const auto at = [&](int x, int y) { return &px[(static_cast<size_t>(std::clamp(y, 0, h - 1)) * w + std::clamp(x, 0, w - 1)) * 4]; };
    FloatImage res = px;
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int x = 0; x < w; ++x) {
            const float* const own = at(x, y);
            const std::array<const float*, 4> near{at(x + 1, y), at(x - 1, y), at(x, y + 1), at(x, y - 1)};
            for (int c = 0; c < channels; ++c) {
                // Un voisin transparent ne compte pas (#32266)
                const auto beside = [&](auto test) { return std::ranges::any_of(near, [&](const float* p) { return p[3] > 0 && test(p[c]); }); };
                const auto touchesLower = [&](float limit) { return own[c] >= limit && beside([limit](float v) { return v < limit; }); };
                bool line;
                if (upper) {
                    const float limit = t + rounding;
                    line = (own[c] <= limit && beside([limit](float v) { return v > limit; })) || (sample == SampleType::U8 && touchesLower(1 - rounding));
                } else {
                    line = touchesLower(t - rounding);
                }
                res[(static_cast<size_t>(y) * w + x) * 4 + c] = line ? 0.0f : 1.0f;
            }
        }
    });
    px = std::move(res);
}

void traceContour(FloatImage& px, FloatImage& black, const DocumentColor& c, int w, int h, float level, bool upper)
{
    const bool ink = !black.empty();
    const auto flip = [](FloatImage& p) {
        for (size_t i = 0; i < p.size(); i += 4)
            for (size_t k = 0; k < 3; ++k) p[i + k] = 1 - p[i + k];
    };
    if (ink) flip(px), flip(black);
    traceContour(px, w, h, level, upper, c.format.sample, c.format.mode == ColorMode::Lab ? 1 : 3, ink); // en Lab, la clarté seule (#32264)
    if (!ink) return;
    traceContour(black, w, h, level, upper, c.format.sample, 3, true);
    flip(px), flip(black);
}

namespace {

void windStreaks(FloatImage& px, const std::vector<float>& luma, int w, int h, int x0, int y0, bool blast, bool fromRight, uint32_t seed, bool rgb)
{
    if (w <= 0 || h <= 0) return;
    const int lmax = blast ? 50 : 16, d = fromRight ? -1 : 1; // les traînées vont dans le sens du vent
    const auto light = [&](int x, int y) { return luma[static_cast<size_t>(y) * w + std::clamp(x, 0, w - 1)]; };
    const auto at = [&](int x, int y) { return &px[(static_cast<size_t>(y) * w + std::clamp(x, 0, w - 1)) * 4]; };
    // Une traînée ne part que là où l'image s'assombrit sous le vent (#32455). En RVB, une baisse de deux niveaux de luminance
    // (un pour Bourrasque) donne une traînée entière, à un demi-niveau d'arrondi près ; ailleurs, elle croît avec le contraste
    const auto edgeAt = [&](float bright, float next) {
        const float drop = bright - next;
        if (rgb) return drop * 255 >= (blast ? 0.5f : 1.5f) ? 1.0f : 0.0f;
        return drop > 0 ? std::min(1.0f, drop * (blast ? 8.0f : 4.0f)) : 0.0f;
    };
    FloatImage res = px;
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy), docY = y0 + y;
        for (int x = 0; x < w; ++x) {
            const float target = light(x, y);
            float most = 0, weight = 0; // la traînée qui éclaircit le plus ce pixel ; aucune ne l'assombrit
            int from = x;
            for (int k = 1; k <= lmax; ++k) {
                const int sx = x - d * k;
                const float bright = light(sx, y), edge = edgeAt(bright, light(sx + d, y));
                if (edge <= 0 || bright <= target) continue;
                // Bourrasque : des traînées unies de 10, 20, 30, 40 ou 50 pixels, trois bords sur huit n'en ayant aucune ; Vent s'estompe
                // (PhotoCraft #32457)
                const float hv = hash01(x0 + sx, docY, 44, seed);
                const int step = static_cast<int>(hv * 8);
                const float len = !blast ? std::max(1.0f, hv * hv * static_cast<float>(lmax)) : step >= 1 && step <= 5 ? static_cast<float>(step * 10) : 0;
                if (static_cast<float>(k) > len) continue;
                const float wgt = blast ? edge : edge * (1 - static_cast<float>(k) / (len + 1)), gain = wgt * (bright - target);
                if (gain > most) {
                    most = gain;
                    weight = wgt;
                    from = sx;
                }
            }
            if (most <= 0) continue;
            float* o = &res[(static_cast<size_t>(y) * w + x) * 4];
            const float* s = at(from, y);
            for (int c = 0; c < 4; ++c) o[c] = weight == 1 ? s[c] : o[c] + (s[c] - o[c]) * weight;
        }
    });
    px = std::move(res);
}

// Décalage (PhotoCraft #32458) : la ligne se lit sous le vent. Quand une plage de même clarté est plus sombre que le pixel
// d'avant, la ligne, de son début à la fin de cette plage, tourne de 0,55 à 0,72 fois la longueur de la plage : ce qui sort au
// bout rentre au début. Les plages suivantes font tourner encore ce qui l'a déjà été ; une plage plus claire ne fait rien.
// sum : la somme des couches de chaque pixel, en RVB. Seul le cadre change
void stagger(FloatImage& px, FloatImage* black, const std::vector<float>& sum, int w, int h, int y0, Rect frame, bool fromRight, uint32_t seed)
{
    const Rect b = (frame.empty() ? Rect{0, 0, w, h} : frame).intersected({0, 0, w, h});
    if (b.empty()) return;
    const FloatImage src = px, srcBlack = black ? *black : FloatImage();
    parallelFor(static_cast<size_t>(b.h), [&](size_t row) {
        const int y = b.y + static_cast<int>(row), docY = y0 + y;
        const size_t line = static_cast<size_t>(y) * static_cast<size_t>(w), width = static_cast<size_t>(b.w);
        const auto column = [&](size_t i) { return line + static_cast<size_t>(fromRight ? b.right() - 1 - static_cast<int>(i) : b.x + static_cast<int>(i)); };
        // La transparence mêle la couleur au blanc et compte aussi : un pixel vide est plus sombre que le blanc opaque, et plus
        // clair qu'un gris moyen. En pas entiers de 16 bits : la même somme reste égale quel que soit l'ordre des couches
        const auto brightness = [&](size_t i) {
            const double alpha = std::clamp(src[i * 4 + 3], 0.0f, 1.0f), color = std::round(static_cast<double>(sum[i]) * 65535);
            return static_cast<int64_t>(std::round(color * alpha + 65535 * (3 * (1 - alpha) + alpha)));
        };
        std::vector<int64_t> light(width);
        for (size_t i = 0; i < width; ++i) light[i] = brightness(column(i));
        // order : la colonne d'où vient chaque place. Tourner le début revient à reculer la tête d'un anneau de la même longueur
        std::deque<size_t> order;
        for (size_t start = 0, end = 0; start < width; start = end) {
            for (end = start; end < width && light[end] == light[start]; ++end) order.push_back(end);
            if (start == 0 || light[start] >= light[start - 1]) continue;
            const int at = static_cast<int>(start);
            const float share = 0.55f + 0.085f * (hash01(at, docY, 41, seed) + hash01(at, docY, 42, seed));
            // Le reste se tire au sort : une plage d'un pixel tourne de 0 ou 1
            const size_t turn = std::min(end - start, static_cast<size_t>(share * static_cast<float>(end - start) + hash01(at, docY, 43, seed)));
            for (size_t i = 0; i < turn; ++i) {
                order.push_front(order.back());
                order.pop_back();
            }
        }
        for (size_t i = 0; i < width; ++i) {
            const size_t to = column(i) * 4, from = column(order[i]) * 4;
            std::copy_n(&src[from], 4, &px[to]);
            if (black) std::copy_n(&srcBlack[from], 4, &(*black)[to]);
        }
    });
}

} // namespace

void wind(FloatImage& px, int w, int h, int x0, int y0, WindMethod method, bool fromRight, uint32_t seed, Rect frame)
{
    if (method != WindMethod::Stagger) return windStreaks(px, filterLuma(px), w, h, x0, y0, method == WindMethod::Blast, fromRight, seed, true);
    std::vector<float> sum(px.size() / 4);
    for (size_t i = 0; i < sum.size(); ++i) sum[i] = static_cast<float>(static_cast<double>(px[i * 4]) + px[i * 4 + 1] + px[i * 4 + 2]); // la même dans tout ordre des couches (#32458)
    stagger(px, nullptr, sum, w, h, y0, frame, fromRight, seed);
}

void wind(FloatImage& px, FloatImage& black, const DocumentColor& c, int w, int h, int x0, int y0, WindMethod method, bool fromRight, uint32_t seed, Rect frame)
{
    if (method != WindMethod::Stagger) {
        const std::vector<float> luma = filterLuma(px, black, c);
        const bool blast = method == WindMethod::Blast, rgb = c.format.mode == ColorMode::Rgb;
        windStreaks(px, luma, w, h, x0, y0, blast, fromRight, seed, rgb);
        if (!black.empty()) windStreaks(black, luma, w, h, x0, y0, blast, fromRight, seed, rgb);
        return;
    }
    std::vector<float> sum(px.size() / 4);
    const bool lab = c.format.mode == ColorMode::Lab;
    eachPixel(sum.size(), [&](size_t i) {
        const float* p = &px[i * 4];
        if (black.empty()) {
            sum[i] = lab ? 3 * p[0] : p[0] + p[1] + p[2];
            return;
        }
        const float ink[5] = {p[0], p[1], p[2], black[i * 4], 1};
        const auto v = pixelToRgba(c.format, ink, c.cmyk.get());
        sum[i] = v[0] + v[1] + v[2];
    });
    stagger(px, black.empty() ? nullptr : &black, sum, w, h, y0, frame, fromRight, seed);
}

// Interpolation en 8 et 16 bits (#27976) : une ligne supprimée vient des quatre lignes gardées les plus proches et la dernière
// ligne est toujours recalculée, en niveaux entiers (0 à 255, ou 0 à 32 768), dont dépend l'arrondi mesuré.
static void interpolateField(FloatImage& px, int w, Rect b, bool eliminateEven, SampleType sample)
{
    const int64_t stored = sample == SampleType::U8 ? 255 : 65535, max = sample == SampleType::U8 ? 255 : 32768;
    const auto divide = [](int64_t a, int64_t by) { // arrondi au plus proche, la moitié vers le haut
        const int64_t n = 2 * a + by, d = 2 * by;
        return n >= 0 ? n / d : -((-n + d - 1) / d);
    };
    const FloatImage src = px;
    const int first = eliminateEven ? 0 : 1, last = b.h - 1 - (b.h - 1 - first) % 2;
    const auto at = [&](int x, int row) { return (static_cast<size_t>(b.y + row) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4; };
    const auto level = [&](int x, int row, size_t c) {
        return divide(static_cast<int64_t>(std::round(static_cast<double>(src[at(x, row) + c]) * static_cast<double>(stored))) * max, stored);
    };
    parallelFor(static_cast<size_t>(b.h), [&](size_t yy) {
        const int row = static_cast<int>(yy);
        const bool removed = (row - first) % 2 != 0;
        if (!removed && row != b.h - 1) return;
        // Les lignes qui comptent et leurs poids, les plus proches d'abord ; sous la dernière gardée, celle-ci se répète
        struct Tap {
            int row, weight;
        };
        std::array<Tap, 4> taps{};
        if (!removed) taps = {{{row, 11}, {row, 0}, {row - 2, -1}, {0, 0}}};
        else if (row >= 3) taps = {{{row - 1, 6}, {std::min(row + 1, last), 6}, {row - 3, -1}, {std::min(row + 3, last), -1}}};
        else if (row > 0) taps = {{{row - 1, 1}, {row + 1 < b.h ? row + 1 : row, 1}, {0, 0}, {0, 0}}};
        int64_t total = 0;
        for (const Tap& t : taps) total += t.weight;
        const auto back = [&](int64_t v) {
            return static_cast<float>(divide(std::clamp<int64_t>(v, 0, max) * stored, max)) / static_cast<float>(stored);
        };
        for (int x = b.x; x < b.right(); ++x) {
            float* o = &px[at(x, row)];
            if (row == 0) {
                std::copy_n(&src[at(x, 1)], 4, o);
                continue;
            }
            // Une ligne retranchée ne compte pas pour plus d'alpha que la moyenne des deux plus proches : la couleur ne déborde pas
            const int64_t inner = (level(x, taps[0].row, 3) + level(x, taps[1].row, 3)) / 2;
            std::array<int64_t, 4> weight{};
            int64_t weights = 0, alpha = 0;
            for (size_t k = 0; k < 4; ++k) {
                if (!taps[k].weight) continue;
                const int64_t a = level(x, taps[k].row, 3);
                alpha += taps[k].weight * a;
                weights += weight[k] = taps[k].weight * (taps[k].weight < 0 ? std::min(a, inner) : a);
            }
            for (size_t c = 0; c < 3; ++c) {
                int64_t sum = 0;
                for (size_t k = 0; k < 4; ++k)
                    if (weight[k]) sum += weight[k] * level(x, taps[k].row, c);
                if (weights > 0) o[c] = back(divide(sum, weights));
                else if (removed) o[c] = 0;
            }
            o[3] = back(divide(alpha, total));
        }
    });
}

void deinterlace(FloatImage& px, int w, int h, bool eliminateEven, bool interpolate, Rect bounds, SampleType sample)
{
    if (w <= 0 || h <= 0) return;
    // Les lignes se comptent depuis le haut de la sélection, reconstruite comme une image à part
    const Rect b = bounds.empty() ? Rect{0, 0, w, h} : bounds.intersected({0, 0, w, h});
    if (b.empty()) return;
    if (interpolate && b.h >= 3 && sample != SampleType::F32) {
        interpolateField(px, w, b, eliminateEven, sample);
        return;
    }
    const FloatImage src = px;
    for (int y = b.y; y < b.bottom(); ++y) {
        const bool oddLine = (y - b.y) % 2 == 0;
        if (oddLine == eliminateEven) continue;
        const int above = y > b.y ? y - 1 : -1, below = y + 1 < b.bottom() ? y + 1 : -1;
        int rows[2];
        int cnt = 0;
        if (interpolate && above >= 0 && below >= 0) {
            rows[0] = above;
            rows[1] = below;
            cnt = 2;
        } else if (!interpolate && oddLine) {
            // Par duplication, une ligne impaire prend celle du dessous ; la dernière, sans suivante, reste (PhotoCraft #27966)
            if (below < 0) continue;
            rows[0] = below;
            cnt = 1;
        } else if (above >= 0) {
            rows[0] = above;
            cnt = 1;
        } else if (below >= 0) {
            rows[0] = below;
            cnt = 1;
        } else {
            continue;
        }
        for (int x = b.x; x < b.right(); ++x) {
            float acc[4] = {};
            for (int k = 0; k < cnt; ++k) {
                const float* p = &src[(static_cast<size_t>(rows[k]) * w + x) * 4];
                for (int c = 0; c < 3; ++c) acc[c] += p[c] * p[3] / cnt;
                acc[3] += p[3] / cnt;
            }
            float* o = &px[(static_cast<size_t>(y) * w + x) * 4];
            for (int c = 0; c < 3; ++c) o[c] = acc[3] > 1e-7f ? acc[c] / acc[3] : 0;
            o[3] = acc[3];
        }
    }
}

void ntscColors(FloatImage& px, int, int)
{
    // Relevé par PhotoCraft dans l'application de référence (#30254) : une couleur dont la chrominance, mesurée sur le signal
    // codé en gamma 2,2, passe la limite est assombrie vers le noir ; ses trois couches gardent leurs proportions
    constexpr float limit = 0.54136f, target = 0.54104f, power = 2.2123f;
    const auto encode = [](float v) { return std::copysign(std::pow(std::abs(v), 1 / 2.2f), v); };
    eachPixel(px.size() / 4, [&](size_t i) {
        float* p = &px[i * 4];
        const float r = encode(p[0]), g = encode(p[1]), b = encode(p[2]);
        const float ii = 0.5959f * r - 0.2746f * g - 0.3213f * b, qq = 0.2115f * r - 0.5227f * g + 0.3112f * b;
        const float chroma = std::hypot(ii, qq);
        if (!(chroma > limit && std::isfinite(chroma))) return;
        const float k = std::pow(target / chroma, power);
        for (int c = 0; c < 3; ++c) p[c] *= k;
    });
}

namespace {
// Le voisin lu par le filtre Autre ; entièrement transparent, il n'a pas de couleur et le pixel du centre la donne (PhotoCraft #27887)
size_t customSource(const FloatImage& px, int w, int h, int x, int y, int dx, int dy)
{
    const size_t at = (static_cast<size_t>(std::clamp(y + dy, 0, h - 1)) * w + std::clamp(x + dx, 0, w - 1)) * 4;
    return px[at + 3] <= 0 ? (static_cast<size_t>(y) * w + x) * 4 : at;
}

// En RVB 8 bits, l'application de référence divise en nombres entiers (PhotoCraft #27886) : par 2^bits / échelle, arrondi
// vers le bas ; bits diminue quand les poids grandissent, le produit tenant sur 32 bits. Faux pour ce qui n'est pas entier
bool customWhole(FloatImage& px, int w, int h, const std::array<float, 25>& kernel, float scale, float offset)
{
    const auto integral = [](float v) { return std::trunc(v) == v && std::abs(v) <= 9999; };
    if (!integral(scale) || scale <= 0 || !integral(offset) || !std::all_of(kernel.begin(), kernel.end(), integral)) return false;
    struct Tap {
        int dx, dy;
        int64_t w;
    };
    std::vector<Tap> taps;
    int64_t positive = 0, negative = 0;
    for (int i = 0; i < 25; ++i)
        if (const auto v = static_cast<int64_t>(kernel[static_cast<size_t>(i)])) {
            taps.push_back({i % 5 - 2, i / 5 - 2, v});
            (v > 0 ? positive : negative) += v;
        }
    if (taps.empty()) return false;
    const auto largest = static_cast<uint64_t>(255 * std::max(positive, -negative));
    const int bits = std::clamp(31 - static_cast<int>(std::bit_width(largest)), 0, 16);
    const auto div = static_cast<int64_t>(scale), factor = (int64_t{1} << bits) / div, add = static_cast<int64_t>(offset);
    std::vector<uint8_t> src(px.size());
    eachPixel(src.size(), [&](size_t i) { src[i] = toByte(px[i]); });
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int x = 0; x < w; ++x)
            for (int c = 0; c < 3; ++c) {
                int64_t sum = div / 2;
                for (const Tap& t : taps) sum += t.w * src[customSource(px, w, h, x, y, t.dx, t.dy) + c];
                px[(static_cast<size_t>(y) * w + x) * 4 + c] = static_cast<float>(std::clamp<int64_t>(((sum * factor) >> bits) + add, 0, 255)) / 255;
            }
    });
    return true;
}
} // namespace

void customKernel(FloatImage& px, int w, int h, const std::array<float, 25>& kernel, float scale, float offset, bool whole)
{
    if (w <= 0 || h <= 0) return;
    if (whole && customWhole(px, w, h, kernel, scale, offset)) return;
    struct Tap {
        int dx, dy;
        float w;
    };
    std::vector<Tap> taps;
    for (int i = 0; i < 25; ++i)
        if (kernel[static_cast<size_t>(i)] != 0) taps.push_back({i % 5 - 2, i / 5 - 2, kernel[static_cast<size_t>(i)]});
    // Une grille de zéros garde le décalage : l'image devient unie (#27884)
    const float s = scale == 0 ? 1 : scale, off = offset / 255;
    FloatImage res = px;
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int x = 0; x < w; ++x)
            for (int c = 0; c < 3; ++c) {
                float sum = 0;
                for (const Tap& t : taps) sum += px[customSource(px, w, h, x, y, t.dx, t.dy) + c] * t.w;
                res[(static_cast<size_t>(y) * w + x) * 4 + c] = sum / s + off;
            }
    });
    px = std::move(res);
}

namespace {

float hueOf(const float c[3], float mx, float d)
{
    if (d <= 0) return 0;
    float hv;
    if (mx == c[0]) hv = std::fmod(std::fmod((c[1] - c[2]) / d, 6.0f) + 6.0f, 6.0f);
    else if (mx == c[1]) hv = (c[2] - c[0]) / d + 2;
    else hv = (c[0] - c[1]) / d + 4;
    return hv / 6;
}

void fromHcm(float hv, float chroma, float m, float out[3])
{
    const float hp = std::fmod(std::fmod(hv, 1.0f) + 1.0f, 1.0f) * 6;
    const float x = chroma * (1 - std::abs(std::fmod(hp, 2.0f) - 1));
    float r = 0, g = 0, b = 0;
    switch (static_cast<int>(hp)) {
    case 0: r = chroma, g = x; break;
    case 1: r = x, g = chroma; break;
    case 2: g = chroma, b = x; break;
    case 3: g = x, b = chroma; break;
    case 4: r = x, b = chroma; break;
    default: r = chroma, b = x; break;
    }
    out[0] = r + m;
    out[1] = g + m;
    out[2] = b + m;
}

} // namespace

void colorToAlpha(FloatImage& px, const std::array<float, 3>& key, float transparency, float opacity)
{
    parallelFor(px.size() / 4, [&](size_t i) {
        float* p = &px[i * 4];
        float a = 0;
        for (size_t c = 0; c < 3; ++c) {
            // La place qui reste entre la couleur retirée et le bord de la couche : au-delà, aucune couleur ne donne ce mélange
            const float d = std::abs(p[c] - key[c]), room = p[c] > key[c] ? 1 - key[c] : key[c];
            if (!std::isfinite(d)) {
                if (std::isinf(d) && room <= 0) a = 1;
                continue;
            }
            const float full = std::min(opacity, room);
            a = std::max(a, d <= transparency ? 0.f : d >= full ? 1.f : (d - transparency) / (full - transparency));
        }
        if (a >= 1) return;
        for (size_t c = 0; c < 3; ++c) p[c] = a <= 0 ? key[c] : std::clamp(key[c] + (p[c] - key[c]) / a, 0.f, 1.f);
        p[3] *= a;
    });
}

void relight(FloatImage& px, int w, int h, const RelightSpec& spec, int side)
{
    if (w <= 0 || h <= 0 || spec.intensity == 0) return;
    const float sigma = std::clamp(spec.softness / 100 * 0.08f * static_cast<float>(std::max(side, 1)), 2.f, 96.f);
    const int step = static_cast<int>(std::clamp(std::round(sigma), 1.f, 32.f)); // la pente se mesure à l'échelle du flou
    // L'ombrage, et le poids de chaque pixel : un pixel transparent n'y entre pas. Les bords sont prolongés de la pente
    const int fw = w + 2 * step, fh = h + 2 * step;
    FloatImage field(static_cast<size_t>(fw) * static_cast<size_t>(fh) * 4);
    parallelFor(static_cast<size_t>(fh), [&](size_t y) {
        const size_t from = static_cast<size_t>(std::clamp(static_cast<int>(y) - step, 0, h - 1)) * static_cast<size_t>(w);
        for (int x = 0; x < fw; ++x) {
            const float* p = &px[(from + static_cast<size_t>(std::clamp(x - step, 0, w - 1))) * 4];
            const float v = 0.2126f * p[0] + 0.7152f * p[1] + 0.0722f * p[2];
            if (!(p[3] > 0) || !std::isfinite(v)) continue;
            float* f = &field[(y * static_cast<size_t>(fw) + static_cast<size_t>(x)) * 4];
            f[0] = v;
            f[1] = 1;
        }
    });
    boxPasses(field, fw, fh, boxesForGauss(sigma, 3));
    const auto shadeAt = [&](int x, int y) {
        const float* f = &field[(static_cast<size_t>(y + step) * static_cast<size_t>(fw) + static_cast<size_t>(x + step)) * 4];
        return f[1] > 1e-6f ? f[0] / f[1] : 0.5f;
    };
    constexpr float rad = std::numbers::pi_v<float> / 180;
    const float up = std::clamp(spec.elevation, 0.f, 90.f) * rad;
    const float lx = std::cos(spec.angle * rad) * std::cos(up), ly = -std::sin(spec.angle * rad) * std::cos(up), lz = std::sin(up);
    const float warm = std::clamp(spec.warmth, -100.f, 100.f) / 100, cold = -warm;
    const std::array<float, 3> lamp = warm >= 0 ? std::array{1 + 0.15f * warm, 1 - 0.05f * warm, 1 - 0.25f * warm}
                                                : std::array{1 - 0.2f * cold, 1 - 0.1f * cold, 1 + 0.15f * cold};
    const float ambient = std::clamp(spec.ambient, 0.f, 100.f) / 100, power = std::clamp(spec.intensity, 0.f, 100.f) / 100;
    parallelFor(static_cast<size_t>(h), [&](size_t row) {
        const int y = static_cast<int>(row);
        for (int x = 0; x < w; ++x) {
            float* p = &px[(row * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4];
            if (!(p[3] > 0) || !std::isfinite(p[0] + p[1] + p[2])) continue;
            constexpr float relief = 2;
            const float nx = (shadeAt(x - step, y) - shadeAt(x + step, y)) * relief, ny = (shadeAt(x, y - step) - shadeAt(x, y + step)) * relief;
            const float facing = std::max((nx * lx + ny * ly + lz) / std::sqrt(nx * nx + ny * ny + 1), 0.f);
            const float light = (ambient + power * facing) / std::max(shadeAt(x, y), 0.04f);
            for (size_t c = 0; c < 3; ++c) p[c] *= light * lamp[c];
        }
    });
}

void hsbHsl(FloatImage& px, int, int, HsbModel input, HsbModel output, bool byteHue)
{
    if (input == output) return;
    for (size_t i = 0; i < px.size(); i += 4) {
        float* p = &px[i];
        float c[3] = {std::clamp(p[0], 0.0f, 1.0f), std::clamp(p[1], 0.0f, 1.0f), std::clamp(p[2], 0.0f, 1.0f)};
        float rgb[3];
        if (input == HsbModel::Rgb) std::copy(c, c + 3, rgb);
        else if (input == HsbModel::Hsb) fromHcm(c[0], c[2] * c[1], c[2] - c[2] * c[1], rgb);
        else {
            const float chroma = (1 - std::abs(2 * c[2] - 1)) * c[1];
            fromHcm(c[0], chroma, c[2] - chroma / 2, rgb);
        }
        const float mx = std::max({rgb[0], rgb[1], rgb[2]}), mn = std::min({rgb[0], rgb[1], rgb[2]}), d = mx - mn;
        if (output == HsbModel::Rgb) std::copy(rgb, rgb + 3, p);
        else if (output == HsbModel::Hsb) {
            p[0] = hueOf(rgb, mx, d);
            p[1] = mx > 0 ? d / mx : 0;
            p[2] = mx;
        } else {
            const float l = (mx + mn) / 2;
            p[0] = hueOf(rgb, mx, d);
            p[1] = d <= 0 ? 0 : std::clamp(d / std::max(1e-7f, 1 - std::abs(2 * l - 1)), 0.0f, 1.0f);
            p[2] = l;
        }
        // Un tour entier revient au rouge
        if (byteHue && input == HsbModel::Rgb) p[0] = std::fmod(std::round(p[0] * 256), 256.0f) / 255;
        for (int k = 0; k < 3; ++k) p[k] = std::clamp(p[k], 0.0f, 1.0f);
    }
}

namespace {

// Point tiré de la cellule (cx, cy), dans le document (PhotoCraft, cell_point)
std::pair<float, float> cellPoint(int cx, int cy, float cell, uint32_t seed)
{
    return {(cx + 0.1f + 0.8f * hash01(cx, cy, 11, seed)) * cell, (cy + 0.1f + 0.8f * hash01(cx, cy, 12, seed)) * cell};
}

int floorDivF(float v, float cell)
{
    return static_cast<int>(std::floor(v / cell));
}

} // namespace

void crystallize(FloatImage& px, int w, int h, int x0, int y0, float cell, uint32_t seed)
{
    if (w <= 0 || h <= 0) return;
    // Un point par carré de la taille demandée ferait des cellules bien plus grandes qu'elle (PhotoCraft #27670)
    cell = std::max(cell * 0.7f, 2.0f);
    // Les points de toutes les cellules voisines d'un pixel de l'image, tirés une fois pour toutes
    const int left = floorDivF(x0 + 0.5f, cell) - 1, top = floorDivF(y0 + 0.5f, cell) - 1;
    const int columns = floorDivF(x0 + w - 1 + 0.5f, cell) + 2 - left, rows = floorDivF(y0 + h - 1 + 0.5f, cell) + 2 - top;
    struct Cell {
        float x, y;
        size_t from; // le pixel sous le point ; hors de l'image, le plus proche du bord (PhotoCraft #27669)
    };
    std::vector<Cell> cells(static_cast<size_t>(columns) * static_cast<size_t>(rows));
    for (int cy = 0; cy < rows; ++cy)
        for (int cx = 0; cx < columns; ++cx) {
            const auto [x, y] = cellPoint(left + cx, top + cy, cell, seed);
            const int sx = std::clamp(static_cast<int>(std::floor(x)) - x0, 0, w - 1), sy = std::clamp(static_cast<int>(std::floor(y)) - y0, 0, h - 1);
            cells[static_cast<size_t>(cy) * static_cast<size_t>(columns) + static_cast<size_t>(cx)] = {x, y, static_cast<size_t>(sy) * static_cast<size_t>(w) + static_cast<size_t>(sx)};
        }
    const FloatImage src = px;
    // Cellule de chaque pixel : le point le plus proche parmi les 9 cellules voisines
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const float fy = y0 + static_cast<int>(yy) + 0.5f;
        const int cy = floorDivF(fy, cell) - top;
        for (int x = 0; x < w; ++x) {
            const float fx = x0 + x + 0.5f;
            const int cx = floorDivF(fx, cell) - left;
            const size_t at = static_cast<size_t>(cy) * static_cast<size_t>(columns) + static_cast<size_t>(cx);
            float best = 1e30f;
            size_t o = at;
            size_t row = at - static_cast<size_t>(columns) - 1;
            for (int dy = 0; dy < 3; ++dy, row += static_cast<size_t>(columns))
                for (size_t dx = 0; dx < 3; ++dx) {
                    const Cell& p = cells[row + dx];
                    const float d = (p.x - fx) * (p.x - fx) + (p.y - fy) * (p.y - fy);
                    if (d < best) {
                        best = d;
                        o = row + dx;
                    }
                }
            std::copy_n(&src[cells[o].from * 4], 4, &px[(yy * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4]);
        }
    });
}

void pointillize(FloatImage& px, int w, int h, int x0, int y0, float cell, uint32_t seed, const float background[3], bool ink)
{
    if (w <= 0 || h <= 0) return;
    cell = std::max(cell, 2.0f);
    const FloatImage src = px;
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int x = 0; x < w; ++x) {
            const float fx = x0 + x + 0.5f, fy = y0 + y + 0.5f;
            const int cx = floorDivF(fx, cell), cy = floorDivF(fy, cell);
            // Le point dont le bord contient le plus profondément le pixel l'emporte
            bool found = false;
            float bestDepth = 0, bx = 0, by = 0;
            int gx = 0, gy = 0;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    const auto [ppx, ppy] = cellPoint(cx + dx, cy + dy, cell, seed);
                    const float rad = cell * (0.45f + 0.35f * hash01(cx + dx, cy + dy, 13, seed));
                    const float depth = rad - std::sqrt((ppx - fx) * (ppx - fx) + (ppy - fy) * (ppy - fy));
                    if (depth > -0.5f && (!found || depth > bestDepth)) {
                        found = true;
                        bestDepth = depth;
                        bx = ppx;
                        by = ppy;
                        gx = cx + dx;
                        gy = cy + dy;
                    }
                }
            float* o = &px[(static_cast<size_t>(y) * w + x) * 4];
            float canvas[4] = {background[0], background[1], background[2], std::max(o[3], 1.0f)};
            if (found) {
                const int sx = std::clamp(static_cast<int>(std::floor(bx)) - x0, 0, w - 1), sy = std::clamp(static_cast<int>(std::floor(by)) - y0, 0, h - 1);
                const float* d = &src[(static_cast<size_t>(sy) * w + sx) * 4];
                const float j = (hash01(gx, gy, 17, seed) - 0.5f) * (ink ? -0.08f : 0.08f); // plus d'encre assombrit
                const float k = std::clamp(bestDepth + 0.5f, 0.0f, 1.0f);
                for (int c = 0; c < 3; ++c) canvas[c] += (std::clamp(d[c] + j, 0.0f, 1.0f) - canvas[c]) * k;
                canvas[3] += (d[3] - canvas[3]) * k;
            }
            std::copy(canvas, canvas + 4, o);
        }
    });
}

void mezzotint(FloatImage& px, int w, int h, int x0, int y0, MezzotintType type, uint32_t seed, int first)
{
    const auto fdiv = [](int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); };
    const auto threshold = [&](int x, int y, uint32_t c) {
        const auto lines = [&](int len) {
            const int phase = static_cast<int>(hash01(0, y, c + 40, seed) * len);
            return hash01(fdiv(x + phase, len), y, c, seed);
        };
        const auto strokes = [&](int len) {
            const int d = x - y;
            const int phase = static_cast<int>(hash01(d, 0, c + 50, seed) * len);
            return hash01(fdiv(x + y + phase, len), d, c + 60, seed);
        };
        switch (type) {
        case MezzotintType::FineDots: return hash01(x, y, c, seed);
        case MezzotintType::MediumDots: return hash01(fdiv(x, 2), fdiv(y, 2), c, seed);
        case MezzotintType::GrainyDots: return 0.5f * hash01(x, y, c, seed) + 0.5f * hash01(fdiv(x, 3), fdiv(y, 3), c + 7, seed);
        case MezzotintType::CoarseDots: return hash01(fdiv(x, 3), fdiv(y, 3), c, seed);
        case MezzotintType::ShortLines: return lines(6);
        case MezzotintType::MediumLines: return lines(14);
        case MezzotintType::LongLines: return lines(32);
        case MezzotintType::ShortStrokes: return strokes(5);
        case MezzotintType::MediumStrokes: return strokes(10);
        case MezzotintType::LongStrokes: return strokes(20);
        }
        return 0.5f;
    };
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float* p = &px[(static_cast<size_t>(y) * w + x) * 4];
            for (int c = 0; c < 3; ++c) p[c] = p[c] > threshold(x0 + x, y0 + y, static_cast<uint32_t>(first + c)) ? 1.0f : 0.0f;
        }
}

void colorHalftone(FloatImage& px, PixelFormat format, int w, int h, float maxRadius, const std::array<float, 4>& angles, int x0, int y0)
{
    if (w <= 0 || h <= 0) return;
    const size_t count = static_cast<size_t>(w) * h;
    const int colors = format.colors(), channels = format.coverage && px.size() == count ? 1 : format.channels();
    if (channels < colors || px.size() != count * channels) return;
    const bool ink = format.mode == ColorMode::Cmyk;
    const float rmax = std::max(1.0f, maxRadius), cell = rmax * std::numbers::sqrt2_v<float>;
    const FloatImage src = px;
    // Un rayon par point de trame, calculé sur les cinq prélèvements de PhotoCraft.
    const auto radius = [&](float x, float y, int c) {
        const float d = cell * 0.25f;
        float acc = 0;
        for (const auto [dx, dy] : {std::pair{0.0f, 0.0f}, std::pair{-d, -d}, std::pair{d, -d}, std::pair{-d, d}, std::pair{d, d}}) {
            const int ix = std::clamp(static_cast<int>(std::floor(x + dx)) - x0, 0, w - 1);
            const int iy = std::clamp(static_cast<int>(std::floor(y + dy)) - y0, 0, h - 1);
            acc += src[(static_cast<size_t>(iy) * w + ix) * channels + c];
        }
        const float raw = std::clamp(acc / 5, 0.f, 1.f);
        const float density = ink ? raw : 1 - raw;
        constexpr float pi = std::numbers::pi_v<float>, touch = pi / 4;
        return density <= touch ? cell * std::sqrt(density / pi)
                                : cell * (0.5f + (density - touch) / (1 - touch) * (0.70710678f - 0.5f));
    };
    // Le cache reste local à un bloc, même sur une image panoramique. Les coordonnées
    // de la grille sont celles du document, indépendamment du découpage de l'image.
    constexpr int block = 128;
    const int columns = (w + block - 1) / block, rows = (h + block - 1) / block;
    const int margin = static_cast<int>(std::ceil(block * .707107f / cell)) + 2;
    const int side = 2 * margin + 1;
    parallelFor(static_cast<size_t>(columns) * rows, [&](size_t tile) {
        const int left = int(tile % columns) * block, top = int(tile / columns) * block;
        std::vector<float> cache(static_cast<size_t>(side) * side);
        for (int c = 0; c < colors; ++c) {
            const float rad = angles[c] * (std::numbers::pi_v<float> / 180.f), s = std::sin(rad), co = std::cos(rad);
            const float mx = x0 + left + block * .5f, my = y0 + top + block * .5f;
            const float u0 = std::floor((mx * co + my * s) / cell) - margin, v0 = std::floor((-mx * s + my * co) / cell) - margin;
            std::fill(cache.begin(), cache.end(), -1.f);
            for (int y = top; y < std::min(h, top + block); ++y)
                for (int x = left; x < std::min(w, left + block); ++x) {
                    const float fx = x + x0 + 0.5f, fy = y + y0 + 0.5f;
                    const float u = fx * co + fy * s, v = -fx * s + fy * co;
                    const float cu = std::floor(u / cell), cv = std::floor(v / cell);
                    float cov = 0;
                    for (int dj = -1; dj <= 1; ++dj)
                        for (int di = -1; di <= 1; ++di) {
                            const float a = cu + di, b = cv + dj;
                            const float mu = (a + 0.5f) * cell, mv = (b + 0.5f) * cell;
                            const float d = std::sqrt((u - mu) * (u - mu) + (v - mv) * (v - mv));
                            if (d >= rmax + 0.5f) continue;
                            const int i = int(a - u0), j = int(b - v0);
                            float uncached = -1.f;
                            float& r = i >= 0 && i < side && j >= 0 && j < side ? cache[static_cast<size_t>(j) * side + i] : uncached;
                            if (r < 0) r = radius(mu * co - mv * s, mu * s + mv * co, c);
                            cov = std::max(cov, std::min(std::clamp(r - d + 0.5f, 0.f, 1.f), std::numbers::pi_v<float> * r * r));
                        }
                    px[(static_cast<size_t>(y) * w + x) * channels + c] = ink ? cov : 1 - cov;
                }
        }
    });
}

void colorHalftone(FloatImage& px, int w, int h, float maxRadius, const float angles[3], int x0, int y0)
{
    colorHalftone(px, PixelFormat{}, w, h, maxRadius, {angles[0], angles[1], angles[2], 0}, x0, y0);
}

namespace {

// Dérivées secondes de la spline cubique naturelle qui passe par des points triés
std::vector<float> naturalSpline(const std::vector<std::array<float, 2>>& p)
{
    const size_t n = p.size();
    std::vector<double> m(n), c(n);
    for (size_t i = 1; i + 1 < n; ++i) {
        const double h0 = p[i][0] - p[i - 1][0], h1 = p[i + 1][0] - p[i][0];
        const double r = 6 * ((p[i + 1][1] - p[i][1]) / h1 - (p[i][1] - p[i - 1][1]) / h0), d = 2 * (h0 + h1) - h0 * c[i - 1];
        c[i] = h1 / d;
        m[i] = (r - h0 * m[i - 1]) / d;
    }
    for (size_t i = n; i-- > 1;)
        if (i + 1 < n) m[i] -= c[i] * m[i + 1];
    return {m.begin(), m.end()};
}

float naturalAt(const std::vector<std::array<float, 2>>& p, const std::vector<float>& m, float t)
{
    if (p.empty()) return 0;
    if (p.size() == 1 || t <= p.front()[0]) return p.front()[1];
    if (t >= p.back()[0]) return p.back()[1];
    size_t i = 0;
    while (i + 2 < p.size() && t > p[i + 1][0]) ++i;
    const float h = p[i + 1][0] - p[i][0], a = (p[i + 1][0] - t) / h, b = 1 - a;
    return a * p[i][1] + b * p[i + 1][1] + ((a * a * a - a) * m[i] + (b * b * b - b) * m[i + 1]) * h * h / 6;
}

// Triés, sans deux points à la même hauteur
void sortCurve(std::vector<std::array<float, 2>>& points)
{
    std::sort(points.begin(), points.end(), [](const auto& a, const auto& b) { return a[0] < b[0]; });
    points.erase(std::unique(points.begin(), points.end(), [](const auto& a, const auto& b) { return std::abs(a[0] - b[0]) < 1e-6f; }), points.end());
}

float valueNoise(float x, float y, uint32_t seed)
{
    const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
    const float tx = x - ix, ty = y - iy, sx = tx * tx * (3 - 2 * tx), sy = ty * ty * (3 - 2 * ty);
    const auto hv = [&](int a, int b) { return hash01(a, b, 0, seed); };
    const float top = hv(ix, iy) + (hv(ix + 1, iy) - hv(ix, iy)) * sx;
    const float bot = hv(ix, iy + 1) + (hv(ix + 1, iy + 1) - hv(ix, iy + 1)) * sx;
    return top + (bot - top) * sy;
}

} // namespace

void shear(FloatImage& px, int w, int h, Rect frame, std::vector<std::array<float, 2>> points, bool wrap)
{
    for (auto& p : points) {
        p[0] = std::clamp(p[0], 0.0f, 1.0f);
        p[1] = std::clamp(p[1], -1.0f, 1.0f);
    }
    sortCurve(points);
    const std::vector<float> m = naturalSpline(points);
    const double half = std::max(1, frame.h) / 2.0;
    const float last = static_cast<float>(std::max(1, frame.h - 1));
    // Des largeurs entières ne changent rien à une image qui reboucle, et les colonnes restent exactes sans elles
    const double turn = std::max(1, frame.w);
    std::vector<float> rows(static_cast<size_t>(h));
    for (int y = 0; y < h; ++y) {
        const double by = naturalAt(points, m, static_cast<float>(y - frame.y) / last) * half;
        rows[static_cast<size_t>(y)] = static_cast<float>(wrap ? std::fmod(by, turn) : by);
    }
    remap(px, w, h, frame, wrap, [&](float x, float y) -> std::pair<float, float> { return {x - rows[static_cast<size_t>(std::clamp(static_cast<int>(y), 0, h - 1))], y}; });
}

// Reboucler : entre une copie de la dernière colonne (ou ligne) et la première qui la suit, Photoshop lit la dernière seule,
// pas un mélange des deux bords (#27275) ; à moins de near pixels de la première, c'est elle.
static float wrapSeam(float at, float by, int start, int size, double near)
{
    const double p = static_cast<double>(at) + by, i = std::floor(p - 0.5);
    const auto n = static_cast<int64_t>(std::max(size, 1));
    if (((static_cast<int64_t>(i) - start) % n + n) % n != n - 1) return at + by;
    const double first = i + 1.5;
    return static_cast<float>(first - p < near ? first : i + 0.5);
}

template <class Read>
static void displaceWithMap(FloatImage& px, int w, int h, Rect frame, float scaleX, float scaleY, bool stretch, bool wrap, int mw, int mh, bool levels, float scale, Read read)
{
    const float fw = static_cast<float>(std::max(1, frame.w)), fh = static_cast<float>(std::max(1, frame.h));
    // Une carte 8 bits décale de (niveau − 128) / 128 de 128 px : le niveau 128 est le zéro, 255 fait 127 px
    const auto percent = [](float v) { return std::isfinite(v) ? std::clamp(v, -999.0f, 999.0f) / 100 : 0.0f; };
    const float sx = percent(scaleX) * scale, sy = percent(scaleY) * scale;
    // Une carte plus profonde n'a pas de niveau 128 : son zéro est la moitié
    const auto shift = [levels](float v) { return levels ? v * 255 - 128 : (std::clamp(v, 0.0f, 1.0f) - 0.5f) * 256; };
    // Lecture bilinéaire d'une couche de la carte (bords répétés)
    const auto sampleMap = [&](float u, float v, int c) {
        const float fx = u - 0.5f, fy = v - 0.5f;
        const float x0 = std::floor(fx), y0 = std::floor(fy), ax = fx - x0, ay = fy - y0;
        const auto g = [&](int x, int y) { return read(static_cast<size_t>(std::clamp(y, 0, mh - 1)) * mw + std::clamp(x, 0, mw - 1), c); };
        const int xi = static_cast<int>(x0), yi = static_cast<int>(y0);
        const float top = g(xi, yi) + (g(xi + 1, yi) - g(xi, yi)) * ax;
        const float bot = g(xi, yi + 1) + (g(xi + 1, yi + 1) - g(xi, yi + 1)) * ax;
        return top + (bot - top) * ay;
    };
    const float fmw = static_cast<float>(mw), fmh = static_cast<float>(mh);
    // Étirée, la carte aligne son premier pixel sur celui de l'image (PhotoCraft #27274). En double, le produit d'abord : un pixel
    // qui tombe sur une case ne lit qu'elle, sinon une trace de la voisine fait passer Reboucler au bord opposé
    const auto stretched = [scale](float at, float span, float size) {
        if (scale == 1 && span == size) return at;
        return static_cast<float>((static_cast<double>(at) - 0.5 * scale) * size / span + 0.5);
    };
    const auto near = [levels](float s) { return levels ? 1e-3 : 1e-3 + std::abs(s) * 128 / 65535.0; };
    const double nearX = near(sx), nearY = near(sy);
    remap(px, w, h, frame, wrap, [&](float x, float y) -> std::pair<float, float> {
        const float lx = x - static_cast<float>(frame.x), ly = y - static_cast<float>(frame.y);
        float u, v;
        if (stretch) {
            u = stretched(lx, fw, fmw);
            v = stretched(ly, fh, fmh);
        } else {
            u = std::fmod(lx / scale, fmw); // la carte juxtaposée garde ses pixels, même sur une image réduite
            v = std::fmod(ly / scale, fmh);
            if (u < 0) u += fmw;
            if (v < 0) v += fmh;
        }
        const float dx = shift(sampleMap(u, v, 0)) * sx, dy = shift(sampleMap(u, v, 1)) * sy;
        if (wrap) return {wrapSeam(x, dx, frame.x, frame.w, nearX), wrapSeam(y, dy, frame.y, frame.h, nearY)};
        return {x + dx, y + dy};
    });
}

void displace(FloatImage& px, int w, int h, Rect frame, float scaleX, float scaleY, bool stretch, bool wrap, const FloatImage& map, int mw, int mh, bool levels, float scale)
{
    if (mw <= 0 || mh <= 0 || map.size() < static_cast<size_t>(mw) * static_cast<size_t>(mh) * 4) return;
    displaceWithMap(px, w, h, frame, scaleX, scaleY, stretch, wrap, mw, mh, levels, scale,
                    [&](size_t i, int c) { return map[i * 4 + static_cast<size_t>(c)]; });
}

void displace(FloatImage& px, int w, int h, Rect frame, const Displacement& settings, float scale)
{
    if (!settings.map || !settings.map->valid() || settings.map->bits() != 8) return;
    const auto& map = *settings.map;
    displaceWithMap(px, w, h, frame, static_cast<float>(settings.horizontal), static_cast<float>(settings.vertical),
                    settings.stretch, settings.wrap, map.w, map.h, true, scale,
                    [&](size_t i, int c) { return map.planes[static_cast<size_t>(c)][i] / 255.0f; });
}

// shift(i, c) : le décalage de la case i de la carte (mw × mh), en pixels à 100 %
template <class Shift>
static void displaceAt(FloatImage& px, int w, int h, Rect extent, Rect place, int mw, int mh, float scaleX, float scaleY, bool wrap, float scale, const Shift& shift, int left = 0, int top = 0)
{
    const auto percent = [](float v) { return std::isfinite(v) ? std::clamp(v, -999.0f, 999.0f) / 100 : 0.0f; };
    const float sx = percent(scaleX) * scale, sy = percent(scaleY) * scale;
    // À la même taille, chaque pixel lit sa propre case, sans arrondi
    const float kx = place.w == mw ? 1.f : static_cast<float>(mw) / static_cast<float>(place.w);
    const float ky = place.h == mh ? 1.f : static_cast<float>(mh) / static_cast<float>(place.h);
    const auto at = [&](int x, int y, int c) {
        return shift(static_cast<size_t>(std::clamp(y, 0, mh - 1)) * static_cast<size_t>(mw) + static_cast<size_t>(std::clamp(x, 0, mw - 1)), c);
    };
    const auto read = [&](float u, float v, int c) {
        const float fx = u - 0.5f, fy = v - 0.5f, x0 = std::floor(fx), y0 = std::floor(fy), ax = fx - x0, ay = fy - y0;
        const int xi = static_cast<int>(x0), yi = static_cast<int>(y0);
        const float a = at(xi, yi, c);
        if (ax == 0 && ay == 0) return a;
        const float top = a + (at(xi + 1, yi, c) - a) * ax, d = at(xi, yi + 1, c), bottom = d + (at(xi + 1, yi + 1, c) - d) * ax;
        return top + (bottom - top) * ay;
    };
    remap(px, w, h, extent, wrap, [&](float x, float y) -> std::pair<float, float> {
        const float u = (x - static_cast<float>(place.x)) * kx, v = (y - static_cast<float>(place.y)) * ky;
        const float dx = read(u, v, 0) * sx, dy = read(u, v, 1) * sy;
        if (wrap) return {wrapSeam(x, dx, extent.x + left, extent.w, 1e-3), wrapSeam(y, dy, extent.y + top, extent.h, 1e-3)};
        return {x + dx, y + dy};
    }, left, top);
}

void displacePlaced(FloatImage& px, int w, int h, Rect extent, Rect place, const DisplaceMap& map, float scaleX, float scaleY, bool wrap, float scale, int left, int top)
{
    if (!map.valid() || place.empty()) return;
    displaceAt(px, w, h, extent, place, map.w, map.h, scaleX, scaleY, wrap, scale, [&](size_t i, int c) { return map.shift(i, c); }, left, top);
}

void displaceBySelf(FloatImage& px, int w, int h, SampleType sample, float scaleX, float scaleY, int left, int top)
{
    const size_t n = static_cast<size_t>(std::max(0, w)) * static_cast<size_t>(std::max(0, h));
    if (n == 0 || px.size() < n * 4) return;
    std::vector<float> shift(n * 2);
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        for (size_t i = y * static_cast<size_t>(w), end = i + static_cast<size_t>(w); i < end; ++i)
            for (size_t c = 0; c < 2; ++c) {
                const float v = px[i * 4 + c], a = px[i * 4 + 3];
                shift[i * 2 + c] = sample == SampleType::U8    ? static_cast<float>(mapLevel8(v, a)) - 128
                                   : sample == SampleType::U16 ? (static_cast<float>(mapLevel16(v, a)) - 32768) / 256
                                                               : (mapValue(v, a) - 0.5f) * 256;
            }
    });
    const Rect all{0, 0, w, h};
    displaceAt(px, w, h, all, all.translated(left, top), w, h, scaleX, scaleY, false, 1, [&](size_t i, int c) { return shift[i * 2 + static_cast<size_t>(c)]; }, left, top);
}

float shearCurveAt(std::vector<std::array<float, 2>> points, float t)
{
    sortCurve(points);
    return naturalAt(points, naturalSpline(points), t);
}

// Le déplacement se compte en pixels le long du grand axe : il ne dépend pas de la taille de l'image (PhotoCraft #32472).
void zigzag(FloatImage& px, int w, int h, Rect frame, float amount, float ridges, ZigZagStyle style)
{
    const float a = std::clamp(amount / 100, -1.0f, 1.0f), k = std::clamp(ridges, 0.0f, 20.0f);
    if (frame.empty() || a == 0 || k == 0) return;
    const Ellipse e = ellipseOf(frame);
    const float scale = std::max(e.hx, e.hy);
    constexpr float pi = 3.14159265f;
    remap(px, w, h, frame, false, [&](float sx, float sy) -> std::pair<float, float> {
        // La formule suit les positions entières des pixels, pas leur centre
        const float x = sx - 0.5f, y = sy - 0.5f;
        const float p = (x - e.cx) / e.hx, q = (y - e.cy) / e.hy, u = std::hypot(p, q);
        if (u >= 1 || u == 0) return {sx, sy};
        const float s = std::sin(pi * k * u), wave = a * (1 - u) * s * s;
        switch (style) {
        case ZigZagStyle::OutFromCenter: {
            const float shift = 50 * wave / (scale * u);
            return {sx - shift * e.hx * p, sy - shift * e.hy * q};
        }
        case ZigZagStyle::PondRipples: {
            const float shift = 200 * wave / scale;
            return {sx + shift * e.hx, sy + shift * e.hy};
        }
        case ZigZagStyle::AroundCenter: break;
        }
        const float turn = -200 * wave / 57, c = std::cos(turn), d = std::sin(turn);
        return {e.cx + e.hx * (p * c - q * d) + 0.5f, e.cy + e.hy * (p * d + q * c) + 0.5f};
    });
}

namespace {

void smartBlurOn(FloatImage& px, FloatImage* black, const std::array<float, 4>& white, const std::array<float, 4>& dark, int w, int h, float radius,
                 float threshold, int quality, SmartBlurMode mode)
{
    if (w <= 0 || h <= 0) return;
    const float r = std::clamp(radius, 0.1f, 100.0f), t = std::clamp(threshold, 0.1f, 100.0f) / 255;
    const int ri = static_cast<int>(std::ceil(r));
    const int target = quality == 0 ? 4 : quality == 1 ? 7 : 12;
    const int stride = std::max(1, (ri + target - 1) / target);
    // Sous le pixel, les huit voisins pèsent peu à peu : 3 niveaux à 0,5 px et 7 à 1 px sur de fines rayures (PhotoCraft #31992)
    const float mix = std::min((r - 0.1f) / 0.9f, 1.0f), beside = mix / (9 - 8 * mix);
    struct Near {
        int dx, dy;
        float weight;
    };
    std::vector<Near> offs;
    for (int dy = -ri; dy <= ri; dy += stride)
        for (int dx = -ri; dx <= ri; dx += stride)
            if (const float weight = dx == 0 && dy == 0 ? 1 : beside; weight > 0 && static_cast<float>(dx * dx + dy * dy) <= std::max(r * r + 0.5f, 2.0f))
                offs.push_back({dx, dy, weight});
    const FloatImage src = px, ink = black ? *black : FloatImage();
    // Bords de l'image répétés, comme pour les autres filtres de voisinage (sinon le bord du document serait un contour)
    const auto at = [&](int x, int y) { return (static_cast<size_t>(std::clamp(y, 0, h - 1)) * w + std::clamp(x, 0, w - 1)) * 4; };
    // Loin des bords, en Normal : un voisin à la fois pour toute une suite de pixels, sans branche. Chaque pixel ajoute les mêmes
    // valeurs dans le même ordre, l'image est donc la même, plusieurs fois plus vite (PhotoCraft #7921)
    constexpr size_t kRun = 256;
    const bool runs = mode == SmartBlurMode::Normal && !black && offs.size() >= 64 && w > 2 * ri && h > 2 * ri;
    std::array<std::vector<float>, 4> planes;
    if (runs)
        for (size_t c = 0; c < 4; ++c) {
            planes[c].resize(src.size() / 4);
            eachPixel(planes[c].size(), [&](size_t i) { planes[c][i] = src[i * 4 + c]; });
        }
    const auto quick = [&](int x0, int y, size_t n) {
        std::array<float, kRun> r1{}, g1{}, b1{}, a1{};
        const size_t here = at(x0, y) / 4;
        const float *r0 = &planes[0][here], *g0 = &planes[1][here], *b0 = &planes[2][here];
        for (const auto& [dx, dy, weight] : offs) {
            const size_t there = at(x0 + dx, y + dy) / 4;
            const float *rq = &planes[0][there], *gq = &planes[1][there], *bq = &planes[2][there], *aq = &planes[3][there];
            for (size_t i = 0; i < n; ++i) {
                const float r2 = rq[i], g2 = gq[i], b2 = bq[i], a = aq[i] * weight;
                // Le masque ôte ce que la condition écarterait : le compilateur ne fait plusieurs pixels à la fois qu'ainsi
                const uint32_t kept = (std::abs(r2 - r0[i]) > t ? 0u : ~0u) & (std::abs(g2 - g0[i]) > t ? 0u : ~0u) & (std::abs(b2 - b0[i]) > t ? 0u : ~0u);
                const auto only = [kept](float v) { return std::bit_cast<float>(std::bit_cast<uint32_t>(v) & kept); };
                r1[i] += only(r2 * a);
                g1[i] += only(g2 * a);
                b1[i] += only(b2 * a);
                a1[i] += only(a);
            }
        }
        float* o = &px[(static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x0)) * 4];
        for (size_t i = 0; i < n; ++i) {
            const bool some = a1[i] > 1e-9f;
            o[i * 4] = some ? r1[i] / a1[i] : 0;
            o[i * 4 + 1] = some ? g1[i] / a1[i] : 0;
            o[i * 4 + 2] = some ? b1[i] / a1[i] : 0;
        }
        return static_cast<int>(n);
    };
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        const bool inside = runs && y >= ri && y < h - ri;
        for (int x = 0; x < w; ++x) {
            if (inside && x >= ri && x < w - ri) {
                x += quick(x, y, std::min(kRun, static_cast<size_t>(w - ri - x))) - 1;
                continue;
            }
            float* o = &px[(static_cast<size_t>(y) * w + x) * 4];
            float* k = black ? &(*black)[(static_cast<size_t>(y) * w + x) * 4] : nullptr;
            const size_t here = at(x, y);
            const float* me = &src[here];
            const auto differs = [&](size_t i) {
                const float* q = &src[i];
                return std::abs(q[0] - me[0]) > t || std::abs(q[1] - me[1]) > t || std::abs(q[2] - me[2]) > t || (k && std::abs(ink[i] - ink[here]) > t);
            };
            const auto paint = [&](const std::array<float, 4>& c) {
                std::copy_n(c.data(), 3, o);
                if (k) k[0] = k[1] = k[2] = c[3];
            };
            // Un contour d'un pixel de large : celui dont le voisin de droite ou du dessous diffère, en blanc, sur du noir ou sur
            // l'image floutée (PhotoCraft #31986, #31987)
            if (mode != SmartBlurMode::Normal && (differs(at(x + 1, y)) || differs(at(x, y + 1)))) {
                paint(white);
                continue;
            }
            if (mode == SmartBlurMode::EdgeOnly) {
                paint(dark);
                continue;
            }
            float acc[4] = {}, accInk = 0;
            float count = 0;
            for (const auto& [dx, dy, weight] : offs) {
                const size_t i = at(x + dx, y + dy);
                if (differs(i)) continue;
                const float* q = &src[i];
                const float a = q[3] * weight;
                if (k) accInk += ink[i] * a;
                for (int c = 0; c < 3; ++c) acc[c] += q[c] * a;
                acc[3] += a;
                count += weight;
            }
            if (count > 0) { // l'alpha pèse les couleurs et reste tel quel (PhotoCraft #31988)
                for (int c = 0; c < 3; ++c) o[c] = acc[3] > 1e-9f ? acc[c] / acc[3] : 0;
                if (k) k[0] = k[1] = k[2] = acc[3] > 1e-9f ? accInk / acc[3] : 0;
            }
        }
    });
}

} // namespace

void smartBlur(FloatImage& px, int w, int h, float radius, float threshold, int quality, SmartBlurMode mode)
{
    smartBlurOn(px, nullptr, {1, 1, 1, 0}, {0, 0, 0, 0}, w, h, radius, threshold, quality, mode);
}

void smartBlur(FloatImage& px, FloatImage& black, PixelFormat format, int w, int h, float radius, float threshold, int quality, SmartBlurMode mode)
{
    // Le blanc et le noir des contours, dans les couches du document
    const auto native = [format](float v) {
        float p[5] = {};
        pixelFromRgba(format, {v, v, v, 1}, p);
        if (format.channels() == 2) p[1] = p[2] = p[0];
        return std::array<float, 4>{p[0], p[1], p[2], p[3]};
    };
    smartBlurOn(px, black.empty() ? nullptr : &black, native(1), native(0), w, h, radius, threshold, quality, mode);
}

void fibers(FloatImage& px, int w, int h, float variance, float strength, uint32_t seed, const float fg[3], const float bg[3], float scale)
{
    const float var = std::clamp(variance, 1.0f, 64.0f), st = std::clamp(strength, 1.0f, 64.0f);
    const float fx = 0.08f + var / 64 * 0.6f, fy = fx / (2 + st * 1.5f) * (0.5f + var / 32);
    // Réduite, un bruit plus fin que les pixels se rapproche de sa moyenne au lieu de scintiller
    const auto noise = [scale](float x, float y, float ax, float ay, uint32_t s) {
        const float v = valueNoise(x * ax, y * ay, s);
        const float finest = scale < 1 ? std::max(ax, ay) / scale : 0;
        return finest <= 1 ? v : 0.5f + (v - 0.5f) / finest;
    };
    const float centre = scale < 1 ? 0.5f / scale - 0.5f : 0; // au milieu des pixels remplacés
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int x = 0; x < w; ++x) {
            const float xf = static_cast<float>(x) / scale + centre, yf = static_cast<float>(y) / scale + centre;
            float sum = 0, amp = 1, norm = 0, ax = fx, ay = fy;
            for (uint32_t o = 0; o < 4; ++o) {
                sum += noise(xf, yf, ax, ay, seed + o * 977u) * amp;
                norm += amp;
                amp *= 0.55f;
                ax *= 2;
                ay *= 2;
            }
            const float grain = (scale < 1 ? noise(xf, yf, 0.9f, fy * 0.25f, seed ^ 0x5bd1u) : valueNoise(xf * 0.9f, yf * fy * 0.25f, seed ^ 0x5bd1u)) - 0.5f;
            const float t = std::clamp((sum / norm - 0.5f) * (1.6f + var / 40) + 0.5f + grain * 0.25f, 0.0f, 1.0f);
            float* p = &px[(static_cast<size_t>(y) * w + x) * 4];
            for (int c = 0; c < 3; ++c) p[c] = fg[c] + (bg[c] - fg[c]) * t;
            p[3] = 1;
        }
    });
}

namespace {

// Une même pondération pour les trois canaux. Le noir des pixels transparents
// ne doit pas faire passer un contour clair dans les tons foncés.
std::vector<float> sharpenFade(const FloatImage& px, int w, int h, const SharpenTones& tones)
{
    if (!tones[0].fade && !tones[1].fade) return {};
    const size_t count = static_cast<size_t>(w) * h;
    std::vector<float> fade(count), guide(3 * count);
    int radius = 0;
    for (size_t side = 0; side < tones.size(); ++side) {
        const auto& t = tones[side];
        if (!t.fade) continue;
        const int r = std::clamp(t.radius, 1, 100);
        if (radius != r) {
            radius = r;
            eachPixel(count, [&](size_t i) {
                const auto* p = &px[4 * i];
                const float y = std::clamp(.299f * p[0] + .587f * p[1] + .114f * p[2], 0.f, 1.f);
                guide[3 * i] = y * p[3];
                guide[3 * i + 1] = y * y * p[3];
                guide[3 * i + 2] = p[3];
            });
            gaussBlur(guide, w, h, 3, static_cast<float>(r));
        }
        const auto mask = toneFadeMask(t.fade, t.width);
        eachPixel(count, [&](size_t i) {
            const float alpha = guide[3 * i + 2];
            if (alpha <= 1e-7f) return;
            // Une forte variance signale un bord où la moyenne des deux
            // côtés décrirait mal la tonalité du pixel.
            const float mean = guide[3 * i] / alpha;
            const float variance = std::max(0.f, guide[3 * i + 1] / alpha - mean * mean);
            const auto* p = &px[4 * i];
            const float y = std::clamp(.299f * p[0] + .587f * p[1] + .114f * p[2], 0.f, 1.f);
            const auto v = toByte(mean + (y - mean) * variance / (variance + .01f));
            fade[i] += mask.level[side == 0 ? v : 255 - v] * mask.contrast[toByte(std::abs(y - mean))];
        });
    }
    return fade;
}

} // namespace

void smartSharpen(FloatImage& px, int w, int h, float amount, float radius, float reduceNoise, const SharpenTones& tones,
                  SharpenBlur remove, int angle)
{
    if (w <= 0 || h <= 0) return;
    FloatImage blurred = px;
    float gain = amount / 100;
    if (remove == SharpenBlur::Motion) {
        motionBlur(blurred, w, h, static_cast<float>(angle), std::max(radius, 1.f));
        gain *= radius / (radius + .5f);
        premultiply(blurred);
    } else if (remove == SharpenBlur::Lens) {
        LensSpec lens;
        lens.curvature = 100;
        lens.radius = std::sqrt(1.f + .64f * radius * radius);
        lensBlur(blurred, w, h, 0, 0, lens);
        gain *= std::min(1.f, radius + .25f);
        premultiply(blurred);
    } else {
        premultiply(blurred);
        convolveSeparable(blurred, w, h, gaussianKernel(radius));
    }
    const float nr = std::clamp(reduceNoise / 100, 0.0f, 1.0f);
    const auto fade = sharpenFade(px, w, h, tones);
    eachPixel(px.size() / 4, [&](size_t pixel) {
        const size_t i = pixel * 4;
        if (px[i + 3] <= 0) return;
        const float k = fade.empty() ? gain : gain * std::max(0.f, 1 - fade[i / 4]);
        const float a = blurred[i + 3];
        for (int c = 0; c < 3; ++c) {
            const float o = px[i + c], d = o - (a > 1e-7f ? blurred[i + c] / a : 0);
            const float keep = 1 - nr * std::exp(-std::abs(d) * 40); // les faibles écarts (bruit) sont épargnés
            px[i + c] = o + k * d * keep;
        }
    });
}

void tiles(FloatImage& px, int w, int h, int count, float maxOffset, TileFill fill, const float fg[3], const float bg[3], uint32_t seed)
{
    if (w <= 0 || h <= 0) return;
    const int cell = std::min(w, h) / std::clamp(count, 1, 99);
    const double limit = std::floor(double(cell) * std::clamp(maxOffset, 0.0f, 99.0f) / 100);
    const auto shift = [&](int cx, int cy, int axis) { return static_cast<int>(std::min(std::floor(double(hash01(cx, cy, axis, seed)) * (limit + 1)), limit)); };
    // Ce qu'un carreau garde de sa case, qui commence à at sur un côté de len px : deux pixels de moins que la case, ou un de
    // moins que ce qui reste d'une case coupée par le bord, s'il en reste 5
    const auto length = [cell](int at, int len) { return len - at >= cell ? cell - 2 : len - at >= 5 ? len - at - 1 : 0; };
    const FloatImage src = px;
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int x = 0; x < w; ++x) {
            float* o = &px[(yy * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4];
            if (o[3] <= 0) continue; // chaque pixel garde son opacité
            // Le dernier carreau dessiné sur ce pixel ; aucun ne va à gauche, vers le haut ni aussi loin qu'une case. Avec des
            // cases de 5 px ou moins, il n'y a que le premier
            const float* tile = nullptr;
            if (cell > 0) {
                const int gx = x / cell, gy = y / cell;
                for (const auto& [cx, cy] : {std::pair{gx, gy}, std::pair{gx - 1, gy}, std::pair{gx, gy - 1}, std::pair{gx - 1, gy - 1}}) {
                    if (cx < 0 || cy < 0 || (cell <= 5 && (cx || cy))) continue;
                    const int fx = x - shift(cx, cy, 31), fy = y - shift(cx, cy, 32), u = fx - cx * cell, v = fy - cy * cell;
                    if (u < 0 || v < 0 || u >= length(cx * cell, w) || v >= length(cy * cell, h)) continue;
                    tile = &src[(static_cast<size_t>(fy) * static_cast<size_t>(w) + static_cast<size_t>(fx)) * 4];
                    break;
                }
            }
            if (tile) {
                if (tile == &src[(yy * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4]) continue;
                // L'arrière-plan paraît là où le carreau apporte de la transparence
                for (int c = 0; c < 3; ++c) o[c] = tile[3] >= 1 ? tile[c] : bg[c] + (tile[c] - bg[c]) * tile[3];
                continue;
            }
            switch (fill) {
            case TileFill::Background: std::copy(bg, bg + 3, o); break;
            case TileFill::Foreground: std::copy(fg, fg + 3, o); break;
            case TileFill::Inverse:
                for (int c = 0; c < 3; ++c) o[c] = 1 - o[c];
                break;
            case TileFill::Unaltered: break;
            }
        }
    });
}

namespace {

// Affaiblit la part de couleur d'un changement par la force k de la sélection. Le mélange qui suit affaiblit le tout d'autant :
// le long d'un bord progressif, la luminosité suit la force et la couleur son carré (PhotoCraft #31786)
void fadeColorChange(float* after, const std::array<float, 3>& before, float k)
{
    const float change[3] = {after[0] - before[0], after[1] - before[1], after[2] - before[2]};
    const float brightness = 0.299f * change[0] + 0.587f * change[1] + 0.114f * change[2];
    for (size_t c = 0; c < 3; ++c)
        if (const float v = after[c] - (change[c] - brightness) * (1 - k); std::isfinite(v)) after[c] = v;
}

// applyFilter sur les valeurs exactes du calque (PhotoCraft, algo::apply_tiled_with) : les valeurs d'un document 32 bits
// ne sont pas bornées, et un pixel non sélectionné garde les siennes
// Faux si skipUnchanged et que rien ne change
bool applyExact(Plane& layer, const DocumentColor& c, Rect read, Rect written, const Mask& selection, bool keepAlpha,
                const std::function<void(FloatImage&, int, int, int, int)>& fn, const FilterExact& exact, bool skipUnchanged)
{
    const Rect area = read.translated(-layer.x, -layer.y), dest = written.translated(-layer.x, -layer.y);
    const bool rgb = exact.samples == FilterSamples::Rgb || exact.viaRgb == c.format.mode;
    const size_t n = static_cast<size_t>(area.w) * static_cast<size_t>(area.h), channels = rgb ? 4 : static_cast<size_t>(c.format.channels());
    const size_t colors = channels - 1;
    std::vector<float> native(n * channels);
    if (rgb) readRgba(layer.pixels, &c, area, native.data());
    else readNative(layer.pixels, c, area, native.data());
    const std::vector<float> before = rgb || skipUnchanged ? native : std::vector<float>();
    const auto group = [&](size_t first) {
        FloatImage px(n * 4);
        for (size_t i = 0; i < n; ++i) {
            const float* p = &native[i * channels];
            for (size_t k = 0; k < 3; ++k) px[i * 4 + k] = p[std::min(first + k, colors - 1)];
            px[i * 4 + 3] = p[colors];
        }
        return px;
    };
    FloatImage px, black;
    std::vector<float> all;
    if (!exact.native) px = group(0);
    if (!exact.native && colors == 4) black = group(3);
    if (exact.native) {
        all = native;
        exact.native(all, rgb ? PixelFormat{ColorMode::Rgb, c.format.sample} : c.format, area.w, area.h, read.x, read.y);
    } else if (exact.together) {
        exact.together(px, black, c, area.w, area.h, read.x, read.y);
    } else {
        fn(px, area.w, area.h, read.x, read.y);
        if (!black.empty()) fn(black, area.w, area.h, read.x, read.y);
    }
    std::vector<uint8_t> cover(static_cast<size_t>(area.w), 255);
    const bool fades = exact.fadesColor && c.format.mode == ColorMode::Rgb && !px.empty();
    for (int y = written.y - read.y; y < written.bottom() - read.y; ++y) {
        if (!selection.empty()) selection.readRow(read.y + y, read.x, area.w, cover.data());
        for (int x = written.x - read.x; x < written.right() - read.x; ++x) {
            if (!cover[static_cast<size_t>(x)]) continue;
            if (exact.wholeCover) cover[static_cast<size_t>(x)] = 255;
            const size_t i = static_cast<size_t>(y) * static_cast<size_t>(area.w) + static_cast<size_t>(x);
            float* o = &native[i * channels];
            const float k = cover[static_cast<size_t>(x)] / 255.f, oa = o[colors], fa = keepAlpha ? oa : std::clamp(all.empty() ? px[i * 4 + 3] : all[i * channels + colors], 0.f, 1.f);
            const float alpha = oa + (fa - oa) * k;
            if (fades && k < 1) fadeColorChange(&px[i * 4], {o[0], o[1], o[2]}, k);
            for (size_t ch = 0; ch < colors; ++ch) {
                const float v = !all.empty() ? all[i * channels + ch] : ch < 3 ? px[i * 4 + ch] : black[i * 4];
                if (oa == fa) o[ch] += (v - o[ch]) * k;
                else o[ch] = alpha > 0 ? (o[ch] * oa * (1 - k) + v * fa * k) / alpha : 0;
            }
            o[colors] = alpha;
        }
    }
    if (skipUnchanged && native == before) return false;
    if (rgb) writeRgba(layer.pixels, &c, area, native.data(), before.data());
    else if (area == dest) writeNative(layer.pixels, c, area, native.data());
    else {
        std::vector<float> part(static_cast<size_t>(dest.w) * static_cast<size_t>(dest.h) * channels);
        for (int y = 0; y < dest.h; ++y)
            std::copy_n(&native[(static_cast<size_t>(y + dest.y - area.y) * static_cast<size_t>(area.w) + static_cast<size_t>(dest.x - area.x)) * channels],
                        static_cast<size_t>(dest.w) * channels, &part[static_cast<size_t>(y) * static_cast<size_t>(dest.w) * channels]);
        writeNative(layer.pixels, c, dest, part.data());
    }
    layer.pixels.pruneEmpty();
    return true;
}

} // namespace

FilterExact perChannel(std::function<void(FloatImage&, int, int, int, int, int)> fn, bool light, std::optional<ColorMode> viaRgb)
{
    return {FilterSamples::Together, [fn = std::move(fn), light](FloatImage& px, FloatImage& black, const DocumentColor&, int w, int h, int x0, int y0) {
                const auto flip = [](FloatImage& p) {
                    for (size_t i = 0; i < p.size(); i += 4)
                        for (size_t c = 0; c < 3; ++c) p[i + c] = 1 - p[i + c];
                };
                const bool ink = light && !black.empty();
                if (ink) flip(px), flip(black);
                fn(px, w, h, x0, y0, 0);
                if (!black.empty()) fn(black, w, h, x0, y0, 3);
                if (ink) flip(px), flip(black);
            }, viaRgb};
}

FilterExact byLuma(std::function<void(FloatImage&, const std::vector<float>&, int, int, int, int)> fn)
{
    return {FilterSamples::Together, [fn = std::move(fn)](FloatImage& px, FloatImage& black, const DocumentColor& c, int w, int h, int x0, int y0) {
                const std::vector<float> luma = filterLuma(px, black, c);
                fn(px, luma, w, h, x0, y0);
                if (!black.empty()) fn(black, luma, w, h, x0, y0);
            }, {}};
}

std::array<float, 4> filterColor(const DocumentColor& c, const std::array<float, 3>& srgb)
{
    if (const auto ink = keptInk(c, {toByte(srgb[0]), toByte(srgb[1]), toByte(srgb[2]), 255})) return *ink;
    const std::array<float, 3> v = documentRgb(&c, srgb);
    float p[5] = {};
    pixelFromRgba(c.format, {v[0], v[1], v[2], 1}, p, c.cmyk.get());
    if (c.format.colors() == 1) p[1] = p[2] = p[0];
    return {p[0], p[1], p[2], p[3]};
}

// Ce que lit un filtre du calque ou du masque, selon reach. Au-delà de 64 Mpx (1 Go de flottants), un calque qui dépasse
// n'est filtré que dans le document.
static Rect readArea(const Plane& layer, const Rect& docBounds, FilterReach reach)
{
    if (reach == FilterReach::Canvas) return docBounds;
    const Rect all = docBounds.united(layer.pixels.fillValue().a == 0 ? contentBounds(layer) : coverageBounds(layer));
    return static_cast<int64_t>(all.w) * all.h <= std::max<int64_t>(int64_t{1} << 26, static_cast<int64_t>(docBounds.w) * docBounds.h) ? all : docBounds;
}

Rect applyCoverageFilter(Plane& mask, const Rect& docBounds, const Mask& selection,
                         const std::function<void(std::vector<float>&, PixelFormat, int, int, int, int)>& native, FilterReach reach)
{
    if (docBounds.empty()) return {};
    const Rect read = readArea(mask, docBounds, reach), written = reach == FilterReach::Layer && selection.empty() ? read : docBounds;
    const Rect area = read.translated(-mask.x, -mask.y);
    const auto w = static_cast<size_t>(area.w), h = static_cast<size_t>(area.h);
    const SampleType sample = mask.pixels.color() ? mask.pixels.color()->format.sample : SampleType::U8;
    std::vector<float> before(w * h);
    for (size_t y = 0; y < h; ++y) readCoverage(mask.pixels, area.x, area.y + static_cast<int>(y), area.w, &before[y * w]);
    std::vector<float> px = before;
    native(px, {ColorMode::Grayscale, sample, true}, area.w, area.h, read.x, read.y);
    if (!selection.empty()) {
        std::vector<uint8_t> cover(w);
        for (size_t y = 0; y < h; ++y) {
            selection.readRow(read.y + static_cast<int>(y), read.x, area.w, cover.data());
            for (size_t x = 0, i = y * w; x < w; ++x, ++i) px[i] = before[i] + (px[i] - before[i]) * (static_cast<float>(cover[x]) / 255.f);
        }
    }
    if (written != read) { // le contexte lu autour garde ses valeurs
        std::vector<float> part(static_cast<size_t>(written.w) * static_cast<size_t>(written.h));
        for (int y = 0; y < written.h; ++y)
            std::copy_n(&px[static_cast<size_t>(y + written.y - read.y) * w + static_cast<size_t>(written.x - read.x)], written.w,
                        &part[static_cast<size_t>(y) * static_cast<size_t>(written.w)]);
        px = std::move(part);
    }
    writeCoverage(mask.pixels, sample, written.translated(-mask.x, -mask.y), px.data());
    return written;
}

Rect applyFilter(Plane& layer, const Rect& docBounds, const Mask& selection, bool keepAlpha,
                 const std::function<void(FloatImage& px, int w, int h, int x0, int y0)>& fn, bool skipUnchanged, FilterReach reach, const FilterExact& exact)
{
    // Les filtres de voisinage lisent toute l'image, et ce qui en dépasse selon reach ; la sélection dose le résultat
    if (docBounds.empty()) return {};
    const Rect read = readArea(layer, docBounds, reach);
    const bool masked = !selection.empty();
    const Rect written = reach == FilterReach::Layer && !masked ? read : docBounds;
    if (const std::shared_ptr<const DocumentColor> c = layer.pixels.color(); c && exact.samples != FilterSamples::Image) {
        return applyExact(layer, *c, read, written, selection, keepAlpha, fn, exact, skipUnchanged) ? written : Rect{};
    }
    const Rect area = read.translated(-layer.x, -layer.y);
    const size_t n = static_cast<size_t>(area.w) * area.h;
    std::vector<uint8_t> raw(n * 4);
    layer.pixels.readRect(area, raw.data(), static_cast<std::ptrdiff_t>(area.w) * 4);
    FloatImage px(n * 4);
    parallelFor(static_cast<size_t>(area.h), [&](size_t y) {
        for (size_t i = y * area.w, end = i + area.w; i < end; ++i) {
            const float a = raw[i * 4 + 3] / 255.0f;
            for (int c = 0; c < 3; ++c) px[i * 4 + c] = a > 0 ? std::min(1.0f, raw[i * 4 + c] / 255.0f / a) : 0.0f;
            px[i * 4 + 3] = a;
        }
    });
    fn(px, area.w, area.h, read.x, read.y);
    std::atomic<bool> anyChange{false};
    const int firstX = written.x - read.x, endX = written.right() - read.x;
    parallelFor(static_cast<size_t>(written.h), [&](size_t row) {
        const int y = static_cast<int>(row) + written.y - read.y;
        bool changed = false;
        std::vector<uint8_t> cover(static_cast<size_t>(area.w), 255);
        if (masked) selection.readRow(read.y + y, read.x, area.w, cover.data());
        for (int x = firstX; x < endX; ++x) {
            const size_t i = static_cast<size_t>(y) * area.w + x;
            uint8_t* o = &raw[i * 4];
            if (const unsigned k = cover[static_cast<size_t>(x)]; exact.fadesColor && k && k < 255 && o[3]) {
                const auto straight = [&](size_t c) { return std::min(1.0f, static_cast<float>(o[c]) / static_cast<float>(o[3])); };
                fadeColorChange(&px[i * 4], {straight(0), straight(1), straight(2)}, static_cast<float>(k) / 255);
            }
            const float a = keepAlpha ? o[3] / 255.0f : std::clamp(px[i * 4 + 3], 0.0f, 1.0f);
            const auto color = [&](size_t c) { return toByte(std::clamp(px[i * 4 + c], 0.0f, 1.0f) * a); }; // les filtres ne bornent pas leurs valeurs
            uint8_t res[4] = {color(0), color(1), color(2), toByte(a)};
            const unsigned s = exact.wholeCover && cover[static_cast<size_t>(x)] ? 255 : cover[static_cast<size_t>(x)];
            if (s == 0) continue;
            for (int c = 0; c < 4; ++c) {
                const uint8_t value = s == 255 ? res[c] : static_cast<uint8_t>((res[c] * s + o[c] * (255 - s) + 127) / 255);
                changed |= value != o[c];
                o[c] = value;
            }
        }
        if (changed) anyChange = true;
    });
    if (skipUnchanged && !anyChange) return {};
    layer.pixels.writeRect(area, raw.data(), static_cast<std::ptrdiff_t>(area.w) * 4);
    layer.pixels.pruneEmpty();
    return written;
}

} // namespace img

namespace img {

namespace {

// Flou gaussien de sigma sur des valeurs brutes à 4 composantes (sans prémultiplication)
void blurRaw(FloatImage& px, int w, int h, float sigma)
{
    if (w <= 0 || h <= 0 || sigma < 0.05f) return;
    if (sigma > 4) boxPasses(px, w, h, boxesForGauss(sigma, 3));
    else convolveSeparable(px, w, h, gaussianBlurKernel(sigma));
}

} // namespace

namespace {

// ink : l'encre noire d'un document CMJN, dont les quatre couches font ensemble l'intensité et le relief ; lab : seule la
// clarté est éclairée
// Les poils avant l'étalement : un bruit lisse autour de 0, plus gros avec l'Échelle, qui ne règle rien d'autre dans le filtre
// (PhotoCraft #31304). Un gros bruit résiste mieux à la moyenne le long de la touche : le facteur garde un relief à peu près égal
std::vector<float> bristleNoise(int w, int h, int x0, int y0, float scale)
{
    const float cell = 1 + std::clamp(scale, 0.1f, 10.0f) * 0.4f, strength = 2.3f * std::pow(cell, -0.2f);
    const auto split = [cell](int at) {
        const double v = at / static_cast<double>(cell), whole = std::floor(v);
        const float t = static_cast<float>(v - whole);
        return std::pair{static_cast<int>(whole), t * t * (3 - 2 * t)};
    };
    std::vector<float> noise(static_cast<size_t>(w) * static_cast<size_t>(h));
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        const auto [j, t] = split(y0 + static_cast<int>(y));
        for (int x = 0; x < w; ++x) {
            const auto [i, s] = split(x0 + x);
            const auto row = [&, i = i, s = s](int k) { return hash01(i, k, 71, 0) * (1 - s) + hash01(i + 1, k, 71, 0) * s; };
            noise[y * static_cast<size_t>(w) + static_cast<size_t>(x)] = (row(j) * (1 - t) + row(j + 1) * t - 0.5f) * strength;
        }
    });
    return noise;
}

void oilPaintOn(FloatImage& src, FloatImage* ink, ColorMode mode, int w, int h, int x0, int y0, const OilSpec& spec)
{
    if (w <= 0 || h <= 0) return;
    const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
    const float cleanliness = std::clamp(spec.cleanliness, 0.0f, 10.0f);
    // 1. Couleur prémultipliée
    FloatImage p = src;
    premultiply(p);
    FloatImage pk;
    if (ink) {
        pk = *ink;
        premultiply(pk);
    }
    // 2. Intensité (moyenne des couches) pour le tenseur de structure
    std::vector<float> lum(n);
    for (size_t i = 0; i < n; ++i) lum[i] = ink ? (p[i * 4] + p[i * 4 + 1] + p[i * 4 + 2] + pk[i * 4]) / 4 : (p[i * 4] + p[i * 4 + 1] + p[i * 4 + 2]) / 3;
    // 3. Tenseur de structure lissé (E, F, G)
    FloatImage efg(n * 4, 0.0f);
    for (int y = 1; y < h - 1; ++y)
        for (int x = 1; x < w - 1; ++x) {
            const auto l = [&](int dx, int dy) { return lum[static_cast<size_t>(y + dy) * static_cast<size_t>(w) + static_cast<size_t>(x + dx)]; };
            const float gx = (l(1, -1) + 2 * l(1, 0) + l(1, 1)) - (l(-1, -1) + 2 * l(-1, 0) + l(-1, 1));
            const float gy = (l(-1, 1) + 2 * l(0, 1) + l(1, 1)) - (l(-1, -1) + 2 * l(0, -1) + l(1, -1));
            const size_t o = (static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4;
            efg[o] = gx * gx;
            efg[o + 1] = gx * gy;
            efg[o + 2] = gy * gy;
        }
    blurRaw(efg, w, h, 1.4f + cleanliness * 0.25f);
    const auto larger = [](float e, float f, float g) { return 0.5f * (e + g + std::sqrt((e - g) * (e - g) + 4 * f * f)); }; // la plus grande valeur propre
    // La Propreté ne lisse la couleur que là où des bords de directions différentes se rencontrent, dans une texture ou à un
    // coin : un bord droit et un trait fin restent nets (PhotoCraft #31303). Une place sans bord compte aussi, ce peut être une
    // texture de couleurs de même intensité
    if (cleanliness > 0) {
        const auto clean = [&](FloatImage& image) {
            FloatImage smooth = image;
            blurRaw(smooth, w, h, cleanliness * 0.4f);
            for (size_t i = 0; i < n; ++i) {
                constexpr float kFaint = 1e-4f; // bien moins que ce que donne un bord de quelques niveaux
                const float e = efg[i * 4], g = efg[i * 4 + 2], l1 = larger(e, efg[i * 4 + 1], g);
                const float k = std::clamp((e + g - l1 + kFaint) / (l1 + kFaint), 0.0f, 1.0f);
                for (size_t c = i * 4; c < i * 4 + 4; ++c) image[c] += (smooth[c] - image[c]) * k;
            }
        };
        clean(p);
        if (ink) clean(pk);
    }
    // 4. Direction des touches : le petit vecteur propre (le long des contours)
    std::vector<std::pair<float, float>> tangent(n);
    for (size_t i = 0; i < n; ++i) {
        const float e = efg[i * 4], f = efg[i * 4 + 1], g = efg[i * 4 + 2], l1 = larger(e, f, g);
        // Chaque forme du vecteur s'annule pour une direction des bords : la plus grande diagonale choisit l'autre
        const float tx = e >= g ? -f : l1 - e, ty = e >= g ? l1 - g : -f;
        const float m = std::sqrt(tx * tx + ty * ty);
        if (m < 1e-6f || (l1 - (e + g - l1)) < 1e-6f) tangent[i] = {0.70710678f, 0.70710678f}; // zones plates : touches en diagonale
        else tangent[i] = {tx / m, ty / m};
    }
    // 5. Convolution intégrale de ligne : couleur et stries de poils
    const float len = 1.5f + std::clamp(spec.stylization, 0.1f, 10.0f) * 2;
    const float step = std::max(len / 10, 1.0f);
    const int steps = static_cast<int>(std::ceil(len / step));
    FloatImage col(n * 4);
    std::vector<float> bristle(n), colInk(ink ? n : 0);
    const std::vector<float> noise = spec.lighting ? bristleNoise(w, h, x0, y0, spec.scale) : std::vector<float>();
    // La touche se compte depuis son pixel : les mêmes arrondis où que commence la zone lue, donc sans couture entre les
    // tuiles d'un calque de filtre
    const auto nearest = [](float v) { return static_cast<int>(std::floor(v + 0.5f)); };
    const auto split = [](int at, float d, int count) {
        const float whole = std::floor(d);
        const int i = at + static_cast<int>(whole);
        return i < 0 ? std::pair{0, 0.0f} : i >= count - 1 ? std::pair{count - 1, 0.0f} : std::pair{i, d - whole};
    };
    const auto sample = [&](int x, int y, float dx, float dy, float* acc, float& accInk, float k) { // rend les poils
        const auto [xa, ax] = split(x, dx, w);
        const auto [ya, ay] = split(y, dy, h);
        const int xb = std::min(xa + 1, w - 1), yb = std::min(ya + 1, h - 1);
        const float w00 = (1 - ax) * (1 - ay) * k, w10 = ax * (1 - ay) * k, w01 = (1 - ax) * ay * k, w11 = ax * ay * k;
        const auto at = [&](int xx, int yy) { return (static_cast<size_t>(yy) * static_cast<size_t>(w) + static_cast<size_t>(xx)) * 4; };
        const size_t i00 = at(xa, ya), i10 = at(xb, ya), i01 = at(xa, yb), i11 = at(xb, yb);
        for (size_t c = 0; c < 4; ++c) acc[c] += p[i00 + c] * w00 + p[i10 + c] * w10 + p[i01 + c] * w01 + p[i11 + c] * w11;
        if (ink) accInk += pk[i00] * w00 + pk[i10] * w10 + pk[i01] * w01 + pk[i11] * w11;
        return noise.empty() ? 0.0f : noise[i00 / 4] * w00 + noise[i10 / 4] * w10 + noise[i01 / 4] * w01 + noise[i11 / 4] * w11;
    };
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int x = 0; x < w; ++x) {
            float acc[4] = {}, accInk = 0;
            float wsum = 1, nsum = sample(x, y, 0, 0, acc, accInk, 1);
            for (const float dir : {1.0f, -1.0f}) {
                float qx = 0, qy = 0, px = 0, py = 0;
                for (int k = 1; k <= steps; ++k) {
                    auto [tx, ty] = tangent[static_cast<size_t>(std::clamp(y + nearest(qy), 0, h - 1)) * static_cast<size_t>(w) + static_cast<size_t>(std::clamp(x + nearest(qx), 0, w - 1))];
                    if (k == 1) {
                        tx *= dir;
                        ty *= dir;
                    } else if (tx * px + ty * py < 0) {
                        tx = -tx;
                        ty = -ty;
                    }
                    px = tx;
                    py = ty;
                    qx += tx * step;
                    qy += ty * step;
                    const float wk = 1 - static_cast<float>(k) / static_cast<float>(steps + 1);
                    nsum += sample(x, y, qx, qy, acc, accInk, wk);
                    wsum += wk;
                }
            }
            const size_t i = static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x);
            for (size_t c = 0; c < 4; ++c) col[i * 4 + c] = acc[c] / wsum;
            if (ink) colInk[i] = accInk / wsum;
            bristle[i] = nsum / wsum;
        }
    });
    // 6. Relief éclairé
    const float a = spec.angle * 3.14159265f / 180, elev = 45.0f * 3.14159265f / 180;
    const float light[3] = {std::cos(a) * std::cos(elev), -std::sin(a) * std::cos(elev), std::sin(elev)};
    float half[3] = {light[0], light[1], light[2] + 1};
    const float hm = std::sqrt(half[0] * half[0] + half[1] * half[1] + half[2] * half[2]);
    for (float& v : half) v /= hm;
    const float amp = std::clamp(spec.bristleDetail, 0.0f, 10.0f) / 10, shine = std::clamp(spec.shine, 0.0f, 10.0f) / 10;
    // En RVB, Brillance règle tout le relief, qui éclaire chaque couche d'autant ; hauteurs ajustées aux mesures de PhotoCraft (#31305)
    const bool rgb = mode == ColorMode::Rgb, lab = mode == ColorMode::Lab;
    const float colorHeight = rgb ? 4.0f : 2.0f, bristleHeight = rgb ? 7.5f + 4.5f * amp : 6 * amp;
    const auto height = [&](int x, int y) {
        const size_t i = static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x);
        const float sum = col[i * 4] + col[i * 4 + 1] + col[i * 4 + 2];
        return (ink ? 1 - (sum + colInk[i]) / 4 : sum / 3) * colorHeight + bristle[i] * bristleHeight;
    };
    const float flatSpec = std::pow(half[2], 40.0f);
    FloatImage out(n * 4);
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x);
            float v[4] = {col[i * 4], col[i * 4 + 1], col[i * 4 + 2], col[i * 4 + 3]}, k = ink ? colInk[i] : 0;
            // Couleur droite ; la peinture change la couleur, pas la couverture : l'alpha du calque reste
            const float alpha = v[3];
            for (int c = 0; c < 3; ++c) v[c] = alpha > 1e-6f ? v[c] / alpha : 0;
            k = alpha > 1e-6f ? k / alpha : 0;
            v[3] = src[i * 4 + 3];
            const auto slopes = [&] {
                return std::pair{height(std::min(x + 1, w - 1), y) - height(std::max(x - 1, 0), y), height(x, std::min(y + 1, h - 1)) - height(x, std::max(y - 1, 0))};
            };
            if (spec.lighting && rgb) {
                // La lumière croît avec la luminosité de la couleur, jusqu'au double ou au noir ; nulle sans brillance
                const auto [hx, hy] = slopes();
                const float slope = -(hx * std::cos(a) - hy * std::sin(a)) * shine;
                const float gain = (v[0] + v[1] + v[2]) / 3 * slope / std::sqrt(1 + slope * slope);
                for (int c = 0; c < 3; ++c) v[c] += gain;
            } else if (spec.lighting) {
                const auto [hx, hy] = slopes();
                const float nv[3] = {-hx * 0.5f, -hy * 0.5f, 1};
                const float m = std::sqrt(nv[0] * nv[0] + nv[1] * nv[1] + 1);
                const float ndl = (nv[0] * light[0] + nv[1] * light[1] + nv[2] * light[2]) / m;
                const float ndh = std::max((nv[0] * half[0] + nv[1] * half[1] + nv[2] * half[2]) / m, 0.0f);
                const float shade = 1 + (ndl - light[2]) * 1.2f;
                const float specV = shine * std::max(std::pow(ndh, 40.0f) - flatSpec, 0.0f) * 0.8f;
                if (ink) {
                    for (int c = 0; c < 3; ++c) v[c] = 1 - ((1 - v[c]) * shade + specV);
                    k = 1 - ((1 - k) * shade + specV);
                } else {
                    for (int c = 0; c < (lab ? 1 : 3); ++c) v[c] = v[c] * shade + specV;
                }
            }
            for (int c = 0; c < 4; ++c) out[i * 4 + static_cast<size_t>(c)] = v[c];
            if (ink) (*ink)[i * 4] = (*ink)[i * 4 + 1] = (*ink)[i * 4 + 2] = k;
        }
    });
    src = std::move(out);
}

} // namespace

void oilPaint(FloatImage& px, int w, int h, int x0, int y0, const OilSpec& spec) { oilPaintOn(px, nullptr, ColorMode::Rgb, w, h, x0, y0, spec); }

void oilPaint(FloatImage& px, FloatImage& black, const DocumentColor& c, int w, int h, int x0, int y0, const OilSpec& spec)
{
    oilPaintOn(px, black.empty() ? nullptr : &black, c.format.mode, w, h, x0, y0, spec);
}

} // namespace img

namespace img {

namespace {

// Clarté d'une face de pyramide (PhotoCraft #29799, mesuré) : 1 ± slope × hauteur jusqu'à un coude, puis vers limit sans
// l'atteindre ; les quatre faces d'une haute pyramide restent ainsi distinctes, et jamais noires
float pyramidShade(float slope, float height, float limit)
{
    const float x = slope * height, sign = limit > 1 ? 1.0f : -1.0f, knee = limit > 1 ? 0.3f : 0.4f;
    const float span = std::abs(limit - 1) - knee;
    return 1 + sign * (x <= knee ? x : knee + span * (1 - std::exp(-(x - knee) / span)));
}

// Part de son écart mesuré que garde la pointe d'une pyramide dans une case de côté cell, longest étant le plus grand des deux
// axes de l'écart : entier jusqu'à un coude, puis vers une limite à un pixel du bord (un quart de case dans les petites)
float pyramidTipScale(float longest, float cell)
{
    const float limit = std::max(cell / 2 - 1, cell / 4), knee = 0.8f * limit;
    if (longest <= knee) return 1;
    const float over = longest - knee, span = limit - knee;
    return (knee + span * over / (over + span)) / longest;
}

// La clarté au point p d'une case de coins a (haut, gauche) et b (bas, droite) dont la pointe est en tip
float pyramidFace(const std::array<float, 2>& a, const std::array<float, 2>& b, const std::array<float, 2>& tip, const std::array<float, 2>& p, float height)
{
    using V = std::array<float, 2>;
    const auto from = [&](float x, float y) { return V{x - tip[0], y - tip[1]}; };
    const auto cross = [](const V& u, const V& v) { return u[0] * v[1] - u[1] * v[0]; };
    const V tl = from(a[0], a[1]), tr = from(b[0], a[1]), br = from(b[0], b[1]), bl = from(a[0], b[1]), at = from(p[0], p[1]);
    struct Face {
        V u, v;
        float slope, limit;
    };
    float best = -std::numeric_limits<float>::infinity(), shade = 1;
    for (const Face& f : {Face{tl, tr, 0.0108f, 1.6f}, Face{bl, tl, 0.0086f, 0.3f}, Face{tr, br, 0.0134f, 0.2f}, Face{br, bl, 0.0169f, 0.1f}}) {
        if (cross(f.u, f.v) <= 0) continue;
        const float margin = std::min(cross(f.u, at), cross(at, f.v));
        if (margin <= best) continue;
        best = margin;
        shade = pyramidShade(f.slope, height, f.limit);
        if (margin >= 0) break;
    }
    return shade;
}

// ink : l'encre noire d'un document CMJN ; c : couleurs du document (nullptr : RVB)
void extrudeOn(FloatImage& src, FloatImage* ink, const DocumentColor* color, int w, int h, const ExtrudeSpec& spec)
{
    if (w <= 0 || h <= 0) return;
    // Côté d'une case ; dans une image réduite, plus forcément entier : ses bords tombent au pixel le plus proche
    const bool whole = !(spec.scale < 1);
    const int full = static_cast<int>(std::lround(std::clamp(spec.size, 2.0f, 255.0f)));
    const float size = whole ? static_cast<float>(full) : std::max(static_cast<float>(full) * spec.scale, 1.0f);
    // La grille est centrée : son premier trait tombe à la moitié de ce que les cases entières laissent, et la case coupée
    // qui le précède est la première (PhotoCraft #29792)
    struct Axis {
        int length;    // de l'image
        double origin; // début de la case 0
        int count;
    };
    const auto axis = [&](int n) {
        const int length = whole ? n : std::max(1, static_cast<int>(std::lround(n / spec.scale))), first = length % full / 2;
        Axis a{n, first ? (first - full) * (whole ? 1.0 : static_cast<double>(spec.scale)) : 0.0, 0};
        a.count = whole ? (n - 1 - static_cast<int>(a.origin)) / full + 1 : std::max(1, static_cast<int>(std::ceil((n - 0.5 - a.origin) / size)));
        return a;
    };
    const Axis across = axis(w), down = axis(h);
    const auto edge = [&](const Axis& a, int g) { return static_cast<int>(std::lround(a.origin + static_cast<double>(g) * size)); };
    const auto caseOf = [&](const Axis& a, int v) {
        int g = std::clamp(static_cast<int>((v + 0.5 - a.origin) / size), 0, a.count - 1);
        while (g > 0 && edge(a, g) > v) --g;
        while (g + 1 < a.count && edge(a, g + 1) <= v) ++g;
        return g;
    };
    const float bcx = static_cast<float>(w) / 2, bcy = static_cast<float>(h) / 2;
    const float halfDiag = std::max(std::hypot(static_cast<float>(w), static_cast<float>(h)) / 2, 1.0f);
    const float reach = std::clamp(spec.depth, 0.0f, 255.0f) * 0.25f * (whole ? 1.0f : spec.scale);
    const int gw = across.count, gh = down.count;
    const auto middle = [&](const Axis& a, int g) { return static_cast<float>(a.origin) + static_cast<float>(g) * size + size / 2; };
    const auto cut = [&](const Axis& a, int g) { return edge(a, g) < 0 || edge(a, g + 1) > a.length; };
    const auto incomplete = [&](int gx, int gy) { return cut(across, gx) || cut(down, gy); };
    // Couleur moyenne (droite) et hauteur de chaque case, échantillonnage clairsemé comme PhotoCraft
    struct Cell {
        float col[4];
        float ink, height;
    };
    std::vector<Cell> cells(static_cast<size_t>(gw) * static_cast<size_t>(gh));
    parallelFor(cells.size(), [&](size_t i) {
        const int gx = static_cast<int>(i % static_cast<size_t>(gw)), gy = static_cast<int>(i / static_cast<size_t>(gw));
        const int xa = std::max(edge(across, gx), 0), ya = std::max(edge(down, gy), 0), xb = std::min(edge(across, gx + 1), w), yb = std::min(edge(down, gy + 1), h);
        const int step = std::max(static_cast<int>(size) / 8, 1);
        float acc[4] = {}, accInk = 0;
        float count = 0;
        for (int y = ya; y < yb; y += step)
            for (int x = xa; x < xb; x += step) {
                const float* p = &src[(static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4];
                for (int c = 0; c < 3; ++c) acc[c] += p[c] * p[3];
                if (ink) accInk += (*ink)[static_cast<size_t>(p - src.data())] * p[3];
                acc[3] += p[3];
                count += 1;
            }
        Cell& cell = cells[i];
        for (int c = 0; c < 4; ++c) acc[c] = count > 0 ? acc[c] / count : 0;
        for (int c = 0; c < 3; ++c) cell.col[c] = acc[3] > 1e-6f ? acc[c] / acc[3] : 0;
        cell.col[3] = acc[3];
        cell.ink = acc[3] > 1e-6f ? accInk / count / acc[3] : 0;
        const auto light = [&] {
            if (ink) {
                const float k[5] = {cell.col[0], cell.col[1], cell.col[2], cell.ink, 1};
                return lumaOf(pixelToRgba(color->format, k, color->cmyk.get()).data());
            }
            // En RVB, la moyenne des trois couches : un rouge, un vert ou un bleu purs montent pareil (PhotoCraft)
            return color && color->format.mode != ColorMode::Rgb ? cell.col[0] : (cell.col[0] + cell.col[1] + cell.col[2]) / 3;
        };
        cell.height = spec.levelBased ? std::clamp(light(), 0.0f, 1.0f)
                                      : hash01(gx, gy, 21, spec.seed);
    });
    const auto cell = [&](int gx, int gy) -> const Cell& { return cells[static_cast<size_t>(gy) * static_cast<size_t>(gw) + static_cast<size_t>(gx)]; };
    FloatImage out = src;
    // En Lab, seule la clarté s'assombrit (PhotoCraft atténue aussi a et b, ce qui verdit les côtés)
    const bool lab = color && color->format.mode == ColorMode::Lab;
    FloatImage outInk = ink ? *ink : FloatImage();
    const auto shade = [&](float* px, const Cell& cell, float k) {
        for (int c = 0; c < 3; ++c) px[c] = std::clamp(ink ? 1 - (1 - cell.col[c]) * k : lab && c > 0 ? cell.col[c] : cell.col[c] * k, 0.0f, 1.0f);
        if (ink) outInk[static_cast<size_t>(px - out.data())] = std::clamp(1 - (1 - cell.ink) * k, 0.0f, 1.0f);
        px[3] = cell.col[3];
    };
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int x = 0; x < w; ++x) {
            float* px = &out[(static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4];
            const float fx = static_cast<float>(x) + 0.5f, fy = static_cast<float>(y) + 0.5f;
            const int gx = caseOf(across, x), gy = caseOf(down, y);
            if (spec.pyramids) {
                if (spec.maskIncomplete && incomplete(gx, gy)) continue;
                const Cell& c = cell(gx, gy);
                const float height = c.height * (std::isfinite(spec.depth) ? std::clamp(spec.depth, 0.0f, 255.0f) : 0.0f);
                const float mx = middle(across, gx), my = middle(down, gy), half = size / 2;
                // La pointe s'écarte du centre de l'image selon la hauteur, sans sortir de sa case ni changer de direction ; dans une
                // image réduite, l'écart du centre l'est déjà
                const float dx = (mx - bcx) * height / 160, dy = (my - bcy) * height / 160;
                const float kept = pyramidTipScale(std::max(std::abs(dx), std::abs(dy)), size);
                shade(px, c, pyramidFace({mx - half, my - half}, {mx + half, my + half}, {mx + dx * kept, my + dy * kept}, {fx, fy}, height));
                continue;
            }
            // Blocs candidats : la case du pixel et les voisines dont la face avant peut l'atteindre
            const int k = static_cast<int>(std::ceil(reach / size)) + 1;
            bool found = false;
            float bestH = 0;
            int bx = 0, by = 0, bface = 0;
            for (int dy = -k; dy <= k; ++dy)
                for (int dx = -k; dx <= k; ++dx) {
                    const int cx = gx + dx, cy = gy + dy;
                    if (cx < 0 || cy < 0 || cx >= gw || cy >= gh) continue;
                    if (spec.maskIncomplete && incomplete(cx, cy)) continue;
                    const float hh = cell(cx, cy).height;
                    if (found && bestH >= hh) continue;
                    const float mx = middle(across, cx), my = middle(down, cy);
                    const float off = reach * hh / halfDiag;
                    const float ox = (mx - bcx) * off, oy = (my - bcy) * off;
                    const float half = size / 2;
                    // t de 0 (base) à 1 (face avant) : le pixel est dedans si un t le met dans le carré
                    const auto interval = [half](float p, float m, float o, float& lo, float& hi) {
                        if (std::abs(o) < 1e-6f) {
                            lo = 0;
                            hi = 1;
                            return std::abs(p - m) <= half;
                        }
                        const float a = (p - m - half) / o, b = (p - m + half) / o;
                        lo = std::max(std::min(a, b), 0.0f);
                        hi = std::min(std::max(a, b), 1.0f);
                        return lo <= hi;
                    };
                    float xl, xh, yl, yh;
                    if (!interval(fx, mx, ox, xl, xh) || !interval(fy, my, oy, yl, yh)) continue;
                    const float lo = std::max(xl, yl), hi = std::min(xh, yh);
                    if (lo > hi) continue;
                    int face;
                    if (hi >= 1) face = 0;
                    else if (xh < yh) face = ox > 0 ? 1 : 2;
                    else face = oy > 0 ? 3 : 4;
                    found = true;
                    bestH = hh;
                    bx = cx;
                    by = cy;
                    bface = face;
                }
            if (!found) continue;
            const Cell& c = cell(bx, by);
            if (bface == 0) {
                if (spec.solidFront) {
                    shade(px, c, 1);
                } else {
                    // La texture de l'image, décalée avec la face
                    const float mx = middle(across, bx), my = middle(down, by);
                    const float off = reach * bestH / halfDiag;
                    const int sx = std::clamp(static_cast<int>(std::floor(fx - (mx - bcx) * off)), std::max(edge(across, bx), 0), std::min(edge(across, bx + 1), w) - 1);
                    const int sy = std::clamp(static_cast<int>(std::floor(fy - (my - bcy) * off)), std::max(edge(down, by), 0), std::min(edge(down, by + 1), h) - 1);
                    const float* s = &src[(static_cast<size_t>(sy) * static_cast<size_t>(w) + static_cast<size_t>(sx)) * 4];
                    for (int ch = 0; ch < 4; ++ch) px[ch] = s[ch];
                    if (ink) outInk[static_cast<size_t>(px - out.data())] = (*ink)[static_cast<size_t>(s - src.data())];
                }
            } else {
                // Lumière du haut à gauche : seul le côté du haut est plus clair que la face avant (relevé par PhotoCraft)
                static constexpr float sides[5] = {1, 0.9375f, 0.875f, 1.125f, 0.8125f};
                shade(px, c, sides[bface]);
            }
        }
    });
    src = std::move(out);
    if (ink) *ink = std::move(outInk);
}

} // namespace

void extrude(FloatImage& px, int w, int h, const ExtrudeSpec& spec) { extrudeOn(px, nullptr, nullptr, w, h, spec); }

void extrude(FloatImage& px, FloatImage& black, const DocumentColor& c, int w, int h, const ExtrudeSpec& spec)
{
    extrudeOn(px, black.empty() ? nullptr : &black, &c, w, h, spec);
}

} // namespace img

namespace img {

namespace {

// Moyenne sur une boîte de rayon r (bords répétés), sur n valeurs entrelacées par pixel
void boxBlurN(std::vector<float>& v, int w, int h, int n, int r)
{
    if (r <= 0 || w <= 0 || h <= 0) return;
    const float k = 1.0f / static_cast<float>(2 * r + 1);
    std::vector<float> tmp(v.size());
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const size_t row = yy * static_cast<size_t>(w);
        std::vector<double> acc(static_cast<size_t>(n), 0.0); // comme boxLine : l'arrondi ne dépend pas du début de la zone
        for (int d = -r; d <= r; ++d) {
            const size_t xi = static_cast<size_t>(std::clamp(d, 0, w - 1));
            for (int c = 0; c < n; ++c) acc[static_cast<size_t>(c)] += v[(row + xi) * static_cast<size_t>(n) + static_cast<size_t>(c)];
        }
        for (int x = 0; x < w; ++x) {
            for (int c = 0; c < n; ++c) tmp[(row + static_cast<size_t>(x)) * static_cast<size_t>(n) + static_cast<size_t>(c)] = acc[static_cast<size_t>(c)] * k;
            const size_t out = static_cast<size_t>(std::clamp(x - r, 0, w - 1)), in = static_cast<size_t>(std::clamp(x + r + 1, 0, w - 1));
            for (int c = 0; c < n; ++c)
                acc[static_cast<size_t>(c)] += v[(row + in) * static_cast<size_t>(n) + static_cast<size_t>(c)] - v[(row + out) * static_cast<size_t>(n) + static_cast<size_t>(c)];
        }
    });
    parallelFor(static_cast<size_t>(w), [&](size_t xx) {
        const auto at = [&](int y, int c) { return (static_cast<size_t>(y) * static_cast<size_t>(w) + xx) * static_cast<size_t>(n) + static_cast<size_t>(c); };
        std::vector<double> acc(static_cast<size_t>(n), 0.0); // comme boxLine : l'arrondi ne dépend pas du début de la zone
        for (int d = -r; d <= r; ++d)
            for (int c = 0; c < n; ++c) acc[static_cast<size_t>(c)] += tmp[at(std::clamp(d, 0, h - 1), c)];
        for (int y = 0; y < h; ++y) {
            for (int c = 0; c < n; ++c) v[at(y, c)] = acc[static_cast<size_t>(c)] * k;
            for (int c = 0; c < n; ++c) acc[static_cast<size_t>(c)] += tmp[at(std::clamp(y + r + 1, 0, h - 1), c)] - tmp[at(std::clamp(y - r, 0, h - 1), c)];
        }
    });
}

std::vector<float> guideMoments(const std::vector<float>& g, int w, int h, int r)
{
    std::vector<float> m(g.size() * 2);
    eachPixel(g.size(), [&](size_t i) {
        m[i * 2] = g[i];
        m[i * 2 + 1] = g[i] * g[i];
    });
    boxBlurN(m, w, h, 2, r);
    return m;
}

// Filtre guidé par le plan lui-même. Conserver les détails réduit la régularisation.
void denoisePlane(std::vector<float>& plane, int w, int h, float strength, float preserve)
{
    const float s = std::clamp(strength, 0.f, 10.f) / 10;
    if (s <= 0) return;
    const size_t len = plane.size();
    const int r = std::min(static_cast<int>(std::lround(1 + std::clamp(strength, 0.0f, 10.0f) * 0.4f)), 5);
    const float keep = std::clamp(preserve, 0.0f, 100.0f) / 100;
    const float eps = (0.004f + 0.05f * s) * (0.004f + 0.05f * s) * (1.05f - keep);
    std::vector<float> ab = guideMoments(plane, w, h, r);
    eachPixel(len, [&](size_t i) {
        const float mean = ab[i * 2], cov = ab[i * 2 + 1] - mean * mean;
        const float a = cov / (std::max(cov, 0.0f) + eps);
        ab[i * 2] = a;
        ab[i * 2 + 1] = mean - a * mean;
    });
    boxBlurN(ab, w, h, 2, r);
    const float k = std::sqrt(s);
    eachPixel(len, [&](size_t i) {
        const float d = ab[i * 2] * plane[i] + ab[i * 2 + 1];
        plane[i] += (d - plane[i]) * k;
    });
}

// Supprimer l'artefact JPEG (PhotoCraft, denoise.rs) : le pas de luminance au bord d'un bloc de 8 pixels se répartit en entier
// jusqu'à kBlockStep, et plus du tout à partir du double, où il appartient à l'image
constexpr int kBlock = 8;
constexpr float kBlockStep = 12.0f / 255;
constexpr std::array<float, 4> kBlockSpread{0.5f, 0.375f, 0.25f, 0.125f}; // la part de chaque pixel, à partir du bord
constexpr float kSameArea = 45.0f / 255; // au-delà, un voisin est de l'autre côté d'un contour

// La marge, bien en dessous d'un niveau de 16 bits, garde un pas de cette taille exacte malgré l'arrondi
bool edgeStep(float a, float b) { return std::abs(a - b) >= 2 * kBlockStep - 1e-6f; }

// Répartit le pas entre les pixels d'avant behind et ceux qui commencent là, écartés de stride ; before et after en existent.
// Seul compte ce que le pas a de plus que les pentes voisines, et chaque côté s'arrête au premier contour
void spreadStep(float* behind, std::ptrdiff_t stride, int before, int after)
{
    if (before < 2 || after < 2) return;
    const auto ahead = [&](int i) -> float& { return *(behind - (i + 1) * stride); };
    const auto from = [&](int i) -> float& { return *(behind + i * stride); };
    const float p0 = ahead(0), p1 = ahead(1), q0 = from(0), q1 = from(1), whole = q0 - p0;
    const float extra = std::clamp(whole - ((p0 - p1) + (q1 - q0)) / 2, std::min(whole, 0.0f), std::max(whole, 0.0f));
    const float step = std::copysign(std::min(std::abs(extra), std::max(2 * kBlockStep - std::abs(whole), 0.0f)), extra);
    const auto upToEdge = [](int count, const auto& at) {
        for (int i = 1; i < std::min(count, static_cast<int>(kBlockSpread.size())); ++i)
            if (edgeStep(at(i), at(i - 1))) return i;
        return count;
    };
    before = upToEdge(before, ahead);
    after = upToEdge(after, from);
    for (int i = 0; i < static_cast<int>(kBlockSpread.size()); ++i) {
        if (i < before) ahead(i) += step * kBlockSpread[static_cast<size_t>(i)];
        if (i < after) from(i) -= step * kBlockSpread[static_cast<size_t>(i)];
    }
}

// Adoucit les bords des blocs, comptés depuis le coin du document, sans toucher aux contours
void removeBlocks(std::vector<float>& luma, int w, int h, int x0, int y0)
{
    const auto inBlock = [](int at) { return (at % kBlock + kBlock) % kBlock; };
    const auto firstBorder = [&](int start) { return (kBlock - inBlock(start)) % kBlock; };
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        for (int x = firstBorder(x0); x < w; x += kBlock) spreadStep(&luma[y * static_cast<size_t>(w) + static_cast<size_t>(x)], 1, x, w - x);
    });
    parallelFor(static_cast<size_t>(w), [&](size_t x) {
        for (int y = firstBorder(y0); y < h; y += kBlock) spreadStep(&luma[static_cast<size_t>(y) * static_cast<size_t>(w) + x], w, y, h - y);
    });
    // Puis chaque pixel d'un bord va à mi-chemin de la moyenne de ses voisins de même luminance. beyond : la rangée des trois qui
    // est de l'autre côté du bord, où un voisin ne compte pas si le pas est un contour
    const std::vector<float> spread = luma;
    const auto beyond = [&](int at) { return inBlock(at) == 0 ? -1 : inBlock(at) == kBlock - 1 ? 1 : 0; };
    parallelFor(static_cast<size_t>(std::max(h - 2, 0)), [&](size_t row) {
        const int y = static_cast<int>(row) + 1, acrossRow = beyond(y0 + y);
        for (int x = 1; x < w - 1; ++x) {
            const int acrossColumn = beyond(x0 + x);
            if (!acrossRow && !acrossColumn) continue;
            const float* const own = &spread[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)];
            float sum = 0, weights = 0;
            for (int j = -1; j <= 1; ++j)
                for (int i = -1; i <= 1; ++i) {
                    const float v = own[static_cast<std::ptrdiff_t>(j) * w + i];
                    if ((acrossColumn && acrossColumn == i && edgeStep(v, own[static_cast<std::ptrdiff_t>(j) * w])) || (acrossRow && acrossRow == j && edgeStep(v, own[i]))) continue;
                    const float away = (v - *own) / kSameArea, k = std::max(1 - away * away, 0.0f);
                    sum += k * v;
                    weights += k;
                }
            luma[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] = (*own + sum / weights) / 2;
        }
    });
}

// Accentuer les détails, amount de 0 à 1 : trois passes ajoutent chacune une part de l'écart à la moyenne des quatre voisins
// (mesures de PhotoCraft, #31741). Un voisin compte selon son alpha : la couleur cachée d'un pixel vide ne dessine pas de liseré
void sharpenLuma(std::vector<float>& luma, const FloatImage& px, int w, int h, float amount)
{
    const float share = 0.95f * std::pow(amount, 2.2f);
    std::vector<float> before;
    for (int pass = 0; pass < 3; ++pass) {
        before = luma;
        parallelFor(static_cast<size_t>(h), [&](size_t yy) {
            const int y = static_cast<int>(yy);
            for (int x = 0; x < w; ++x) {
                const auto at = [&](int i, int j) { return static_cast<size_t>(std::clamp(j, 0, h - 1)) * static_cast<size_t>(w) + static_cast<size_t>(std::clamp(i, 0, w - 1)); };
                const size_t own = at(x, y);
                if (px[own * 4 + 3] <= 0) continue;
                float sum = 0, weights = 0;
                for (const size_t i : {at(x, y - 1), at(x, y + 1), at(x - 1, y), at(x + 1, y)})
                    if (const float k = px[i * 4 + 3]; k > 0) {
                        sum += k * (before[own] - before[i]);
                        weights += k;
                    }
                if (weights > 0) luma[own] += share * sum / weights;
            }
        });
    }
}

} // namespace

void reduceNoise(FloatImage& px, int w, int h, int x0, int y0, const DenoiseSpec& spec, bool lab)
{
    const size_t len = static_cast<size_t>(std::max(w, 0)) * static_cast<size_t>(std::max(h, 0));
    const float s = std::clamp(spec.strength, 0.0f, 10.0f) / 10, col = std::clamp(spec.color, 0.0f, 100.0f) / 100,
                sh = std::clamp(spec.sharpen, 0.0f, 100.0f) / 100;
    if (len == 0) return;
    if (spec.advanced && !lab) {
        std::vector<float> plane;
        for (size_t c = 0; c < spec.rgb.size(); ++c) {
            const auto channel = spec.rgb[c];
            if (channel.strength <= 0) continue;
            plane.resize(len);
            eachPixel(len, [&](size_t i) { plane[i] = px[4 * i + c]; });
            denoisePlane(plane, w, h, channel.strength, channel.preserve);
            eachPixel(len, [&](size_t i) { px[4 * i + c] = plane[i]; });
        }
    }
    if (s <= 0 && col <= 0 && sh <= 0 && !spec.jpeg) return;
    // Luminance et deux plans de chrominance (Y, B − Y, R − Y)
    std::vector<float> yv(len), c1(len), c2(len);
    eachPixel(len, [&](size_t i) {
        const float r = px[i * 4], g = px[i * 4 + 1], b = px[i * 4 + 2];
        if (lab) { // déjà séparés
            yv[i] = r, c1[i] = g, c2[i] = b;
            return;
        }
        const float l = 0.299f * r + 0.587f * g + 0.114f * b;
        yv[i] = l;
        c1[i] = b - l;
        c2[i] = r - l;
    });
    if (spec.jpeg) removeBlocks(yv, w, h, x0, y0);
    denoisePlane(yv, w, h, spec.strength, spec.preserve);
    // Chrominance : guidée par la luminance nettoyée, les bords de couleur restent en place
    if (col > 0) {
        const int r = std::min(static_cast<int>(std::lround(1 + col * 8)), 9);
        const float eps = (0.01f + 0.05f * col) * (0.01f + 0.05f * col);
        std::vector<float> stats = guideMoments(yv, w, h, r);
        eachPixel(len, [&](size_t i) { stats[i * 2 + 1] = std::max(stats[i * 2 + 1] - stats[i * 2] * stats[i * 2], 0.0f) + eps; });
        for (std::vector<float>* plane : {&c1, &c2}) {
            std::vector<float> ab(len * 2);
            eachPixel(len, [&](size_t i) {
                ab[i * 2] = (*plane)[i];
                ab[i * 2 + 1] = yv[i] * (*plane)[i];
            });
            boxBlurN(ab, w, h, 2, r);
            eachPixel(len, [&](size_t i) {
                const float mean = ab[i * 2];
                const float a = (ab[i * 2 + 1] - stats[i * 2] * mean) / stats[i * 2 + 1];
                ab[i * 2] = a;
                ab[i * 2 + 1] = mean - a * stats[i * 2];
            });
            boxBlurN(ab, w, h, 2, r);
            eachPixel(len, [&](size_t i) {
                const float filtered = ab[i * 2] * yv[i] + ab[i * 2 + 1];
                (*plane)[i] += (filtered - (*plane)[i]) * col;
            });
        }
    }
    if (sh > 0) sharpenLuma(yv, px, w, h, sh);
    eachPixel(len, [&](size_t i) {
        if (lab) {
            px[i * 4] = yv[i], px[i * 4 + 1] = c1[i], px[i * 4 + 2] = c2[i];
            return;
        }
        const float l = yv[i], b = c1[i] + l, r = c2[i] + l;
        const float g = (l - 0.299f * r - 0.114f * b) / 0.587f;
        px[i * 4] = r;
        px[i * 4 + 1] = g;
        px[i * 4 + 2] = b;
    });
}

} // namespace img

namespace img {

namespace {

struct FlareKnot {
    float d;
    float rgb[3];
};
struct FlareRadial {
    float t, perp;
    int knot, knots;
};
struct FlareStreak {
    float t, perp, angle, half, taper, width;
    float rgb[3];
};
struct FlareRay {
    float angle, r0, r1, fade;
    float rgb[3];
};
struct FlareLevel {
    float brightness;
    int radial, radials, streak, streaks, ray, rays;
};

#include "lensflaredata.inc"

float smoothstep(float e0, float e1, float x)
{
    if (e1 <= e0) return x >= e1 ? 1.0f : 0.0f;
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

// Profil d'un disque : interpolation linéaire entre nœuds, rien hors de leur étendue
bool flareProfile(const FlareRadial& e, float d, float out[3])
{
    const FlareKnot* k = kFlareKnots + e.knot;
    const int n = e.knots;
    if (n == 0 || d < k[0].d || d > k[n - 1].d) return false;
    int i = 0;
    while (i < n && k[i].d < d) ++i;
    if (i == n) {
        std::copy(k[n - 1].rgb, k[n - 1].rgb + 3, out);
        return true;
    }
    if (i == 0) {
        std::copy(k[0].rgb, k[0].rgb + 3, out);
        return true;
    }
    const float span = k[i].d - k[i - 1].d, f = span > 0 ? (d - k[i - 1].d) / span : 0;
    for (int c = 0; c < 3; ++c) out[c] = k[i - 1].rgb[c] + (k[i].rgb[c] - k[i - 1].rgb[c]) * f;
    return true;
}

struct FlareGeometry {
    float cx, cy, ax, ay, nx, ny, unit;
    int w, h, x0, y0;
    void point(float t, float perp, float& x, float& y) const
    {
        x = cx + t * ax + perp * unit * nx;
        y = cy + t * ay + perp * unit * ny;
    }
};

void addFlareLevel(const FlareLevel& level, float weight, const FlareGeometry& g, std::vector<float>& light, float scale)
{
    if (weight <= 0) return;
    const int w = g.w, h = g.h;
    for (int ri = 0; ri < level.radials; ++ri) {
        const FlareRadial& e = kFlareRadials[level.radial + ri];
        if (e.knots == 0) continue;
        const float reach = kFlareKnots[e.knot + e.knots - 1].d * g.unit;
        float px, py;
        g.point(e.t, e.perp, px, py);
        const int x0 = int(std::clamp(double(g.x0) + std::floor(px - reach), 0., double(w)));
        const int x1 = int(std::clamp(double(g.x0) + std::ceil(px + reach), 0., double(w)));
        const int y0 = int(std::clamp(double(g.y0) + std::floor(py - reach), 0., double(h)));
        const int y1 = int(std::clamp(double(g.y0) + std::ceil(py + reach), 0., double(h)));
        parallelFor(static_cast<size_t>(std::max(y1 - y0, 0)), [&](size_t yy) {
            const int y = y0 + static_cast<int>(yy);
            const float fy = static_cast<float>(y - g.y0) + 0.5f - py;
            for (int x = x0; x < x1; ++x) {
                const float fx = static_cast<float>(x - g.x0) + 0.5f - px;
                float v[3];
                if (!flareProfile(e, std::hypot(fx, fy) / g.unit, v)) continue;
                float* l = &light[(static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 3];
                for (int c = 0; c < 3; ++c) l[c] += weight * v[c];
            }
        });
    }
    for (int si = 0; si < level.streaks; ++si) {
        const FlareStreak& s = kFlareStreaks[level.streak + si];
        float px, py;
        g.point(s.t, s.perp, px, py);
        const float a = s.angle * 3.14159265f / 180, sn = std::sin(a), cs = std::cos(a);
        const float half = std::max(s.half, 1e-3f), taper = std::clamp(s.taper, 0.01f, 1.0f), width = std::max(s.width, 1e-3f);
        parallelFor(static_cast<size_t>(h), [&](size_t yy) {
            const float fy = static_cast<float>(int(yy) - g.y0) + 0.5f - py;
            for (int x = 0; x < w; ++x) {
                const float fx = static_cast<float>(x - g.x0) + 0.5f - px;
                const float across = (-fx * sn + fy * cs) / g.unit / width;
                if (std::isnan(across) || std::abs(across) > 4) continue;
                const float along = std::abs((fx * cs + fy * sn) / g.unit);
                const float k = weight * (1 - smoothstep(half * (1 - taper), half, along)) * std::exp(-across * across);
                float* l = &light[(yy * static_cast<size_t>(w) + static_cast<size_t>(x)) * 3];
                for (int c = 0; c < 3; ++c) l[c] += k * s.rgb[c];
            }
        });
    }
    // Un rayon large d'un pixel ne couvre qu'une part du pixel réduit
    for (int yi = 0; yi < level.rays; ++yi) {
        const FlareRay& r = kFlareRays[level.ray + yi];
        const float a = r.angle * 3.14159265f / 180, sn = std::sin(a), cs = std::cos(a);
        const float r0 = r.r0 * g.unit, r1 = r.r1 * g.unit, length = std::max(r1 - r0, 1e-6f), fade = std::max(r.fade, 1e-3f);
        const int steps = static_cast<int>(std::clamp(std::ceil((r1 - r0) / 0.35f), 0.0f, 1e6f));
        float lastX = NAN, lastY = NAN;
        for (int i = 0; i < steps; ++i) {
            const float rad = r0 + static_cast<float>(i) * 0.35f;
            const float px = g.x0 + std::floor(g.cx + rad * cs), py = g.y0 + std::floor(g.cy + rad * sn);
            if (px == lastX && py == lastY) continue;
            lastX = px;
            lastY = py;
            if (px < 0 || py < 0 || px >= static_cast<float>(w) || py >= static_cast<float>(h)) continue;
            const float pos = (rad - r0) / length;
            const float env = weight * scale * std::clamp(std::min(pos, 1 - pos) / fade, 0.0f, 1.0f);
            float* l = &light[(static_cast<size_t>(py) * static_cast<size_t>(w) + static_cast<size_t>(px)) * 3];
            for (int c = 0; c < 3; ++c) l[c] += env * r.rgb[c];
        }
    }
}

} // namespace

void lensFlare(FloatImage& px, int w, int h, float brightness, float centerX, float centerY, FlareLens lens, Rect canvas, float scale)
{
    if (w <= 0 || h <= 0) return;
    if (canvas.empty()) canvas = {0, 0, w, h};
    const float bw = static_cast<float>(canvas.w), bh = static_cast<float>(canvas.h);
    // Résoudre les reflets dans le repère du contenu. Ajouter l'origine entière au dernier
    // moment évite de changer les arrondis d'un halo quand on translate l'objet dynamique.
    const float cx = centerX * bw, cy = centerY * bh;
    const float ax = bw / 2 - cx, ay = bh / 2 - cy, len = std::hypot(ax, ay);
    if (!std::isfinite(cx) || !std::isfinite(cy) || !std::isfinite(len)) return;
    FlareGeometry g{cx, cy, ax, ay, len > 1e-6f ? -ay / len : 0.0f, len > 1e-6f ? ax / len : 1.0f, std::max(bw / 800, 1e-6f), w, h, canvas.x, canvas.y};
    std::vector<float> light(static_cast<size_t>(w) * static_cast<size_t>(h) * 3, 0.0f);
    // Les deux niveaux mesurés qui encadrent la luminosité, mélangés
    const int first = kFlareLens[static_cast<int>(lens)][0], count = kFlareLens[static_cast<int>(lens)][1];
    const FlareLevel* levels = kFlareLevels + first;
    const float b = std::clamp(brightness, 10.0f, 300.0f);
    if (lens != FlareLens::Movie && count >= 3 && b >= levels[count - 2].brightness && b < levels[count - 1].brightness) {
        // De 200 à 300 %, la lumière continue de croître comme avant 200 %, et de plus en plus vite : la moitié de l'image est
        // blanche bien avant 300 % (PhotoCraft #30723). Jamais moins que le mélange des deux niveaux, ni plus que le dernier ; où
        // celui-ci éclaire moins, elle baisse d'un pas égal. Le niveau d'avant ne sert qu'à mesurer la croissance : sans ses
        // rayons, qui laisseraient des traits sombres. L'objectif Film (105 mm) croît d'un pas égal.
        FlareLevel before = levels[count - 3];
        before.rays = 0;
        std::vector<float> low(light.size()), last(light.size());
        addFlareLevel(before, 1, g, low, scale);
        addFlareLevel(levels[count - 2], 1, g, light, scale);
        addFlareLevel(levels[count - 1], 1, g, last, scale);
        const float t = (b - levels[count - 2].brightness) / (levels[count - 1].brightness - levels[count - 2].brightness), steps = 2 * t + 8.2f * t * t;
        eachPixel(light.size(), [&](size_t i) {
            const float second = light[i], even = second + t * (last[i] - second);
            if (!std::isfinite(low[i]) || !std::isfinite(second) || !std::isfinite(last[i])) light[i] = 0;
            else light[i] = last[i] <= second ? even : std::min(std::max(second + steps * (second - low[i]), even), last[i]);
        });
    } else if (b <= levels[0].brightness) {
        addFlareLevel(levels[0], 1, g, light, scale);
    } else {
        int i = 0;
        while (i < count && levels[i].brightness < b) ++i;
        if (i == count) {
            addFlareLevel(levels[count - 1], 1, g, light, scale);
        } else {
            const float span = levels[i].brightness - levels[i - 1].brightness;
            const float f = span > 0 ? (b - levels[i - 1].brightness) / span : 0;
            addFlareLevel(levels[i - 1], 1 - f, g, light, scale);
            addFlareLevel(levels[i], f, g, light, scale);
        }
    }
    eachPixel(static_cast<size_t>(w) * static_cast<size_t>(h), [&](size_t i) {
        for (size_t c = 0; c < 3; ++c) {
            const float l = light[i * 3 + c];
            const float a = std::isfinite(l) ? std::clamp(l, 0.0f, 1.0f) : 0.0f;
            float& v = px[i * 4 + c];
            v += a * std::max(1 - v, 0.0f); // une valeur 32 bits au-delà du blanc reste
        }
    });
}

} // namespace img

namespace img {

namespace {

// Formes analytiques de PhotoCraft (algo/blur2.rs). Les formes de bibliothèque sont, elles,
// des tracés avec une couverture continue sur le pourtour.
bool shapeContains(BlurShape shape, float u, float v)
{
    constexpr float pi = std::numbers::pi_v<float>;
    switch (shape) {
    case BlurShape::Circle: return u * u + v * v <= 1;
    case BlurShape::Ring: {
        const float d = u * u + v * v;
        return d >= 0.36f && d <= 1;
    }
    case BlurShape::Square: return true;
    case BlurShape::Diamond: return std::abs(u) + std::abs(v) <= 1;
    case BlurShape::Triangle: return v <= 0.75f && std::abs(u) <= (v + 1) / 1.75f;
    case BlurShape::Hexagon: {
        constexpr float segment = 2 * pi / 6;
        float a = std::fmod(std::atan2(v, u), segment);
        if (a < 0) a += segment;
        return std::sqrt(u * u + v * v) <= std::cos(pi / 6) / std::cos(a - segment / 2);
    }
    case BlurShape::Star: {
        static const auto points = [] {
            std::array<std::array<float, 2>, 10> p;
            for (int i = 0; i < 10; ++i) {
                const float r = i % 2 == 0 ? 1.f : 0.42f, a = -pi / 2 + i * pi / 5;
                p[size_t(i)] = {r * std::cos(a), r * std::sin(a)};
            }
            return p;
        }();
        bool inside = false;
        size_t j = points.size() - 1;
        for (size_t i = 0; i < points.size(); j = i++) {
            const auto [xi, yi] = points[i];
            const auto [xj, yj] = points[j];
            if ((yi > v) != (yj > v) && u < (xj - xi) * (v - yi) / (yj - yi) + xi) inside = !inside;
        }
        return inside;
    }
    case BlurShape::Heart: {
        const float x = u * 1.2f, y = -v * 1.2f + 0.15f, d = x * x + y * y - 1;
        return d * d * d - x * x * y * y * y <= 0;
    }
    case BlurShape::Cross: return std::abs(u) <= 0.3f || std::abs(v) <= 0.3f;
    }
    return false;
}

int kernelRadius(float radius)
{
    return std::isfinite(radius) ? int(std::ceil(std::clamp(radius, 0.f, 1000.f))) : 0;
}

void applyShape(FloatImage& px, int w, int h, int r, const std::vector<float>& mask, bool custom)
{
    const int side = 2 * r + 1;
    if (w <= 0 || h <= 0 || px.size() != size_t(w) * h * 4 || mask.size() != size_t(side) * side) return;
    struct Span {
        int dy, x0, x1;
        double weight;
    };
    std::vector<Span> spans;
    double count = 0;
    const size_t limit = std::max<size_t>(1 << 16, size_t(side) * 64);
    for (int y = 0; y < side; ++y) {
        const auto* row = mask.data() + size_t(y) * side;
        for (int x = 0; x < side;) {
            const int start = x;
            const float weight = row[x++];
            while (x < side && row[x] == weight) ++x;
            if (!(weight > 0)) continue;
            // Une impulsion doit reproduire le tracé choisi tel quel. Les formes analytiques
            // emploient directement les décalages de leur noyau (PhotoCraft, shape_blur.rs).
            if (custom) spans.push_back({r - y, side - x, side - start, weight});
            else spans.push_back({y - r, start, x, weight});
            if (spans.size() > limit) return;
            count += (x - start) * double(weight);
        }
    }
    if (count == 0) return;
    // Sommes cumulées des lignes de la fenêtre courante. Garder les lignes communes entre
    // deux bandes dans un tampon circulaire évite une copie en doubles de toute l'image.
    premultiply(px);
    FloatImage out(px.size());
    constexpr int width = 1536, height = 128;
    const int rows = std::min(h, 2 * r + height);
    for (int left = 0; left < w; left += width) {
        const int n = std::min(w - left, width), stride = (n + 2 * r + 1) * 4;
        std::vector<double> prefix(size_t(rows) * stride);
        int next = 0;
        for (int top = 0; top < h; top += height) {
            const int end = std::min(h, top + height), stop = std::min(h, end + r);
            parallelFor(size_t(stop - next), [&](size_t i) {
                const auto y = size_t(next) + i;
                double* row = prefix.data() + (y % rows) * stride;
                for (int x = 0; x < n + 2 * r; ++x) {
                    const auto sx = size_t(std::clamp(left + x - r, 0, w - 1));
                    const float* p = &px[(y * w + sx) * 4];
                    for (int c = 0; c < 4; ++c) row[(x + 1) * 4 + c] = row[x * 4 + c] + p[c];
                }
            });
            next = stop;
            parallelFor(size_t(end - top), [&](size_t i) {
                const int y = top + int(i);
                std::vector<double> acc(size_t(n) * 4);
                for (const auto& s : spans) {
                    const size_t sy = size_t(std::clamp(y + s.dy, 0, h - 1) % rows);
                    const double* row = prefix.data() + sy * stride;
                    const double *lo = row + s.x0 * 4, *hi = row + s.x1 * 4;
                    for (int k = 0; k < n * 4; ++k) acc[size_t(k)] += (hi[k] - lo[k]) * s.weight;
                }
                float* dest = out.data() + (size_t(y) * w + left) * 4;
                for (int k = 0; k < n * 4; ++k) dest[k] = float(acc[size_t(k)] / count);
            });
        }
    }
    px = std::move(out);
    unpremultiply(px);
}

} // namespace

std::vector<float> blurShapeMask(float radius, BlurShape shape)
{
    const int r = kernelRadius(radius), side = 2 * r + 1;
    std::vector<float> mask(size_t(side) * side);
    if (!r || radius < 0.5f) {
        mask[mask.size() / 2] = 1;
        return mask;
    }
    radius = std::min(radius, 1000.f);
    for (int y = -r; y <= r; ++y)
        for (int x = -r; x <= r; ++x)
            if (shapeContains(shape, float(x) / radius, float(y) / radius)) mask[size_t(y + r) * side + size_t(x + r)] = 1;
    return mask;
}

void shapeBlur(FloatImage& px, int w, int h, float radius, BlurShape shape)
{
    applyShape(px, w, h, kernelRadius(radius), blurShapeMask(radius, shape), false);
}

void shapeBlur(FloatImage& px, int w, int h, float radius, const Path& shape)
{
    const int r = kernelRadius(radius), side = 2 * r + 1;
    const Path fitted = fitPath(shape, 0, 0, side, side, true);
    applyShape(px, w, h, r, pathCoverage(fitted, Rect{0, 0, side, side}), true);
}

} // namespace img

namespace img {

namespace {

std::array<float, 3> norm3(std::array<float, 3> v)
{
    const float m = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    return m > 0 ? std::array<float, 3>{v[0] / m, v[1] / m, v[2] / m} : v;
}

float dot3(const std::array<float, 3>& a, const std::array<float, 3>& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

} // namespace

void lightingEffects(FloatImage& px, int w, int h, const LightingSpec& spec, Rect canvas)
{
    if (w <= 0 || h <= 0) return;
    if (canvas.empty()) canvas = {0, 0, w, h};
    const float bw = static_cast<float>(canvas.w), bh = static_cast<float>(canvas.h), shortSide = std::max(std::min(bw, bh), 1.0f);
    const float hscale = std::clamp(spec.height, 0.0f, 100.0f) / 100 * 0.06f * shortSide;
    const float gloss = std::clamp(spec.gloss, -100.0f, 100.0f);
    const float shininess = std::pow(2.0f, 1 + (gloss + 100) / 200 * 7), specK = (gloss + 100) / 200 * 0.7f;
    const float metal = (std::clamp(spec.metallic, -100.0f, 100.0f) + 100) / 200;
    const float expo = std::pow(2.0f, std::clamp(spec.exposure, -100.0f, 100.0f) / 50);
    const float ambient = std::clamp(spec.ambience, -100.0f, 100.0f) / 100 * 0.5f;
    const FloatImage src = px;
    const auto tex = [&](int x, int y) {
        const float* p = &src[(static_cast<size_t>(std::clamp(y, 0, h - 1)) * static_cast<size_t>(w) + static_cast<size_t>(std::clamp(x, 0, w - 1))) * 4];
        float v = 0;
        switch (spec.texture) {
        case LightingSpec::Texture::None: v = 0; break;
        case LightingSpec::Texture::Red: v = p[0]; break;
        case LightingSpec::Texture::Green: v = p[1]; break;
        case LightingSpec::Texture::Blue: v = p[2]; break;
        case LightingSpec::Texture::Alpha: v = p[3]; break;
        case LightingSpec::Texture::Luminance: v = 0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2]; break;
        }
        return spec.whiteIsHigh ? v : 1 - v;
    };
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int x = 0; x < w; ++x) {
            const float fx = static_cast<float>(x - canvas.x) + 0.5f, fy = static_cast<float>(y - canvas.y) + 0.5f;
            std::array<float, 3> nrm{0, 0, 1};
            if (spec.texture != LightingSpec::Texture::None && hscale > 0) {
                const float hx = (tex(x + 1, y) - tex(x - 1, y)) * 0.5f * hscale, hy = (tex(x, y + 1) - tex(x, y - 1)) * 0.5f * hscale;
                nrm = norm3({-hx, -hy, 1});
            }
            float* c = &px[(static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4];
            const float base[3] = {c[0], c[1], c[2]};
            float lit[3] = {ambient * spec.ambient[0], ambient * spec.ambient[1], ambient * spec.ambient[2]}, spc[3] = {};
            for (const LightSpec& l : spec.lights) {
                const std::array<float, 3> lpos{l.x * bw, l.y * bh, l.z * shortSide};
                std::array<float, 3> ldir;
                float atten = 1;
                if (l.kind == LightSpec::Kind::Infinite) {
                    const float a = l.angle * 3.14159265f / 180, e = std::clamp(l.elevation, 0.0f, 90.0f) * 3.14159265f / 180;
                    ldir = norm3({std::cos(a) * std::cos(e), -std::sin(a) * std::cos(e), std::sin(e)});
                } else if (l.kind == LightSpec::Kind::Point) {
                    const std::array<float, 3> v{lpos[0] - fx, lpos[1] - fy, lpos[2]};
                    const float dist = std::sqrt(v[0] * v[0] + v[1] * v[1]);
                    const float reach = std::max(l.radius * shortSide, 1.0f);
                    ldir = norm3(v);
                    atten = std::clamp(1 - dist / reach, 0.0f, 1.0f);
                    atten *= atten;
                } else {
                    ldir = norm3({lpos[0] - fx, lpos[1] - fy, lpos[2]});
                    const std::array<float, 3> axis = norm3({l.targetX * bw - lpos[0], l.targetY * bh - lpos[1], -lpos[2]});
                    const float cosang = -dot3(ldir, axis);
                    const float cone = std::clamp(l.cone, 1.0f, 89.0f);
                    const float outer = std::cos(cone * 3.14159265f / 180);
                    const float inner = std::cos(cone * (std::clamp(l.hotspot, 0.0f, 100.0f) / 100) * 3.14159265f / 180);
                    atten = smoothstep(outer, std::max(inner, outer + 1e-4f), cosang);
                }
                if (atten <= 0) continue;
                const float inten = std::clamp(l.intensity, -100.0f, 100.0f) / 50 * atten;
                const float ndl = std::max(dot3(nrm, ldir), 0.0f);
                const std::array<float, 3> hv = norm3({ldir[0], ldir[1], ldir[2] + 1});
                const float s = std::pow(std::max(dot3(nrm, hv), 0.0f), shininess) * specK;
                for (int k = 0; k < 3; ++k) {
                    lit[k] += ndl * inten * l.color[k];
                    // Reflets métalliques de la couleur de la surface, plastiques de celle de la lumière
                    const float sc = l.color[k] * (1 - metal) + base[k] * metal;
                    spc[k] += s * std::max(inten, 0.0f) * sc;
                }
            }
            for (int k = 0; k < 3; ++k) c[k] = std::max((base[k] * lit[k] + spc[k]) * expo, 0.0f);
        }
    });
}

} // namespace img

namespace img {

namespace {

float gallerySigma(float blur) { return std::clamp(blur, 0.0f, 500.0f) * 0.6f; }

// Flou d'écart type sigma(x, y) ≤ smax : 7 niveaux (net, puis smax / 32 … smax) mélangés en « chapeau »
void variableBlur(FloatImage& px, int w, int h, float smax, const std::function<float(float, float)>& sigma, GalleryTrace* trace, bool snap = false)
{
    if (w <= 0 || h <= 0 || smax < 0.3f) return;
    constexpr int kLevels = 6;
    std::vector<float> lv{0.0f};
    for (int k = 0; k < kLevels; ++k) lv.push_back(smax / std::pow(2.0f, static_cast<float>(kLevels - 1 - k)));
    const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
    std::vector<float> sig(n);
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        for (int x = 0; x < w; ++x) sig[y * static_cast<size_t>(w) + static_cast<size_t>(x)] = std::clamp(sigma(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f), 0.0f, smax);
    });
    const auto share = [&](size_t k, float s) {
        const float c = lv[k];
        if (k > 0 && s >= lv[k - 1] && s <= c) return (s - lv[k - 1]) / std::max(c - lv[k - 1], 1e-6f);
        if (k + 1 < lv.size() && s >= c && s <= lv[k + 1]) return (lv[k + 1] - s) / std::max(lv[k + 1] - c, 1e-6f);
        if (k + 1 == lv.size() && s >= c) return 1.0f;
        return 0.0f;
    };
    // snap : les arrondis d'une moyenne ne font pas flouter un niveau de plus pour presque rien (PhotoCraft #22245)
    const auto weight = [&](size_t k, float s) {
        const float v = share(k, s);
        return !snap ? v : v < 1e-5f ? 0.0f : v > 1 - 1e-5f ? 1.0f : v;
    };
    if (trace) eachPixel(n, [&](size_t i) { trace->add(i, weight(0, sig[i]), sig[i]); });
    FloatImage p = px;
    premultiply(p);
    FloatImage acc(px.size(), 0.0f);
    for (size_t k = 0; k < lv.size(); ++k) {
        bool used = false;
        for (size_t i = 0; i < n && !used; ++i) used = weight(k, sig[i]) > 0;
        if (!used) continue;
        FloatImage level = p;
        if (k > 0) blurRaw(level, w, h, lv[k]);
        parallelFor(static_cast<size_t>(h), [&](size_t y) {
            for (size_t i = y * static_cast<size_t>(w); i < (y + 1) * static_cast<size_t>(w); ++i) {
                const float wk = weight(k, sig[i]);
                if (wk <= 0) continue;
                for (size_t c = 0; c < 4; ++c) acc[i * 4 + c] += level[i * 4 + c] * wk;
            }
        });
    }
    unpremultiply(acc);
    px = std::move(acc);
}

} // namespace

void tiltShift(FloatImage& px, int w, int h, float blur, float centerX, float centerY, float angle, float focus, float transition, Rect canvas, GalleryTrace* trace)
{
    if (canvas.empty()) canvas = {0, 0, w, h};
    const float ss = std::max(static_cast<float>(std::min(canvas.w, canvas.h)), 1.0f);
    const float cx = canvas.x + centerX * static_cast<float>(canvas.w), cy = canvas.y + centerY * static_cast<float>(canvas.h);
    // Normale de la bande nette (la bande suit l'angle)
    const float a = angle * 3.14159265f / 180, nx = std::sin(a), ny = std::cos(a);
    const float smax = std::max(gallerySigma(blur), 0.0f);
    const float f0 = std::max(focus, 0.0f), f1 = f0 + std::max(transition, 1e-3f);
    variableBlur(px, w, h, smax, [=](float x, float y) { return smax * smoothstep(f0, f1, std::abs((x - cx) * nx + (y - cy) * ny) / ss); }, trace);
}

void irisBlur(FloatImage& px, int w, int h, const std::vector<IrisPin>& pins, Rect canvas, GalleryTrace* trace)
{
    if (pins.empty()) return;
    float smax = 0;
    for (const IrisPin& p : pins) smax = std::max(smax, gallerySigma(p.blur));
    if (canvas.empty()) canvas = {0, 0, w, h};
    const float ss = std::max(static_cast<float>(std::min(canvas.w, canvas.h)), 1.0f);
    struct Prepared {
        float cx, cy, rx, ry, sn, cs, exponent, feather, blur;
    };
    std::vector<Prepared> prep;
    for (const IrisPin& p : pins) {
        const float a = (std::isfinite(p.angle) ? p.angle : 0.0f) * 3.14159265f / 180;
        prep.push_back({canvas.x + p.x * static_cast<float>(canvas.w), canvas.y + p.y * static_cast<float>(canvas.h), std::max(p.radiusX, 1e-3f) * ss, std::max(p.radiusY, 1e-3f) * ss,
                        std::sin(a), std::cos(a), 2 + std::clamp(p.roundness, 0.0f, 100.0f) / 100 * 6, std::clamp(p.feather, 0.0f, 0.999f),
                        gallerySigma(p.blur)});
    }
    variableBlur(px, w, h, smax, [&](float x, float y) {
        float best = std::numeric_limits<float>::max();
        for (const Prepared& p : prep) {
            const float dx = x - p.cx, dy = y - p.cy;
            const float u = (dx * p.cs + dy * p.sn) / p.rx, v = (-dx * p.sn + dy * p.cs) / p.ry;
            float e;
            if (std::abs(u) >= 1 || std::abs(v) >= 1) e = std::numeric_limits<float>::infinity();
            else if (std::abs(p.exponent - 2) < 1e-3f) e = std::sqrt(u * u + v * v);
            else e = std::pow(std::pow(std::abs(u), p.exponent) + std::pow(std::abs(v), p.exponent), 1 / p.exponent);
            if (!std::isfinite(e)) e = std::numeric_limits<float>::infinity();
            best = std::min(best, p.blur * smoothstep(p.feather, 1, e));
        }
        return best;
    }, trace);
}

void fieldBlur(FloatImage& px, int w, int h, const std::vector<FieldPin>& pins, Rect canvas, GalleryTrace* trace)
{
    if (pins.empty()) return;
    if (canvas.empty()) canvas = {0, 0, w, h};
    float smax = 0;
    std::vector<std::array<float, 3>> pts;
    for (const FieldPin& p : pins) {
        smax = std::max(smax, gallerySigma(p.blur));
        pts.push_back({canvas.x + p.x * static_cast<float>(canvas.w), canvas.y + p.y * static_cast<float>(canvas.h), gallerySigma(p.blur)});
    }
    // Entre deux épingles, le flou varie régulièrement de l'une à l'autre et reste constant au-delà (PhotoCraft #29872) ; sinon,
    // moyenne des flous pondérée par l'inverse du carré de la distance
    variableBlur(px, w, h, smax, [&](float x, float y) {
        if (pts.size() == 2) {
            const auto [ax, ay, from] = pts[0];
            const auto [bx, by, to] = pts[1];
            const float dx = bx - ax, dy = by - ay, along = ((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy);
            return from + (to - from) * (std::isfinite(along) ? std::clamp(along, 0.0f, 1.0f) : 0.5f); // au même endroit : à mi-chemin
        }
        float ws = 0, s = 0;
        for (const auto& [ax, ay, sg] : pts) {
            const float wt = 1 / ((x - ax) * (x - ax) + (y - ay) * (y - ay) + 1);
            ws += wt;
            s += wt * sg;
        }
        return s / ws;
    }, trace, true);
}

} // namespace img

namespace img {

namespace {

// Échantillon bilinéaire prémultiplié ajouté à acc (bords répétés), comme add_sample_premul de PhotoCraft
void addSamplePremul(const FloatImage& src, int w, int h, float x, float y, float acc[4])
{
    if (!std::isfinite(x) || !std::isfinite(y)) return;
    const float fx = std::clamp(x - 0.5f, 0.0f, static_cast<float>(w - 1)), fy = std::clamp(y - 0.5f, 0.0f, static_cast<float>(h - 1));
    const int x0 = static_cast<int>(fx), y0 = static_cast<int>(fy);
    const int x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
    const float ax = fx - static_cast<float>(x0), ay = fy - static_cast<float>(y0);
    // Le cas courant : quatre voisins, tous comptés
    if (const std::array<float, 4> k{(1 - ax) * (1 - ay), ax * (1 - ay), (1 - ax) * ay, ax * ay}; x1 > x0 && y1 > y0 && k[1] > 0 && k[2] > 0 && k[3] > 0) {
        const float* const top = &src[(static_cast<size_t>(y0) * static_cast<size_t>(w) + static_cast<size_t>(x0)) * 4];
        const float* const under = top + static_cast<size_t>(w) * 4;
        const float a = top[3] * k[0], b = top[7] * k[1], c = under[3] * k[2], d = under[7] * k[3], alpha = acc[3] + a + b + c + d;
        std::array<float, 4> sum; // quatre canaux d'un coup ; le dernier ne sert pas
        for (size_t n = 0; n < 4; ++n) sum[n] = acc[n] + top[n] * a + top[n + 4] * b + under[n] * c + under[n + 4] * d;
        std::copy_n(sum.data(), 3, acc);
        acc[3] = alpha;
        return;
    }
    const std::array<std::pair<size_t, float>, 4> taps{{{static_cast<size_t>(y0) * static_cast<size_t>(w) + static_cast<size_t>(x0), (1 - ax) * (1 - ay)},
                                                         {static_cast<size_t>(y0) * static_cast<size_t>(w) + static_cast<size_t>(x1), ax * (1 - ay)},
                                                         {static_cast<size_t>(y1) * static_cast<size_t>(w) + static_cast<size_t>(x0), (1 - ax) * ay},
                                                         {static_cast<size_t>(y1) * static_cast<size_t>(w) + static_cast<size_t>(x1), ax * ay}}};
    for (const auto& [i, k] : taps) {
        if (k <= 0) continue;
        const float* p = &src[i * 4];
        const float a = p[3] * k;
        for (int c = 0; c < 3; ++c) acc[c] += p[c] * a;
        acc[3] += a;
    }
}

void unpremulPx(float acc[4])
{
    for (int c = 0; c < 3; ++c) acc[c] = acc[3] > 1e-6f ? acc[c] / acc[3] : 0;
}

// Le mouvement d'un pixel, at(t) pour t de -0,5 à 0,5 : steps échantillons continus, mêlés aux flashs
template <class Sample>
void exposure(float acc[4], int steps, const Strobe& strobe, const Sample& at)
{
    const float strength = std::clamp(strobe.strength, 0.0f, 100.0f) / 100;
    if (strength < 1) {
        for (int j = 0; j < steps; ++j) at(static_cast<float>(j) / static_cast<float>(steps - 1) - 0.5f, acc);
        for (int c = 0; c < 4; ++c) acc[c] /= static_cast<float>(steps);
    }
    if (strength <= 0) return;
    const int count = static_cast<int>(std::lround(std::clamp(strobe.flashes, 1.0f, 100.0f)));
    float lit[4] = {};
    for (int i = 0; i < count; ++i) at((static_cast<float>(i) + 0.5f) / static_cast<float>(count) - 0.5f, lit);
    for (int c = 0; c < 4; ++c) acc[c] = acc[c] * (1 - strength) + lit[c] / static_cast<float>(count) * strength;
}

// Les longs arcs d'une rotation : les pixels à la même distance du centre tournent sur le même anneau, et une somme courante
// le long de cet anneau donne à chacun la moyenne de son arc, si long soit-il (PhotoCraft #32081)
struct SpinEllipse {
    float cx, cy, rx, ry, sa, ca, turnX, turnY; // rayons en pixels ; point de rotation en parts des rayons
    float longRadius() const { return std::max(rx, ry); }
    float rings() const { return 2 * longRadius(); } // deux par pixel, du centre au bord
    std::array<float, 2> place(float u, float v) const
    {
        const float lu = (u + turnX) * rx, lv = (v + turnY) * ry;
        return {cx + lu * ca - lv * sa, cy + lu * sa + lv * ca};
    }
};

struct SpinFar {
    size_t pixel;
    float direction; // depuis le point de rotation, de -pi à pi
    uint32_t ring;   // l'anneau juste en deçà
    float between;   // et la part du chemin vers le suivant
    auto part() const { return std::pair(direction < 0, ring); } // dans une moitié d'ellipse, les directions ne sautent pas
};

class SpinRing {
public:
    void walk(const FloatImage& src, int w, int h, uint32_t number, const SpinEllipse& ellipse, double turn, std::array<float, 2> range)
    {
        static constexpr double kTau = 6.283185307179586, kMost = 4096; // jamais plus d'échantillons par arc
        const double distance = number / static_cast<double>(ellipse.rings());
        // Un nombre entier sur le tour, pour que chaque carreau lise les mêmes points
        const double around = std::min(kTau * distance * ellipse.longRadius(), kMost * kTau / turn);
        density_ = std::max(std::ceil(around), 8.0) / kTau;
        arc_ = turn * density_;
        start_ = std::floor(range[0] * density_ - arc_ / 2);
        const auto count = static_cast<size_t>(std::max(std::ceil(range[1] * density_ + arc_ / 2 - start_), 1.0));
        const double stepSin = std::sin(1 / density_), stepCos = std::cos(1 / density_), first = (start_ + 0.5) / density_;
        double s = std::sin(first), c = std::cos(first);
        std::array<double, 4> sum{};
        sums_.assign(1, sum);
        sums_.reserve(count + 1);
        for (size_t i = 0; i < count; ++i) {
            const auto at = ellipse.place(static_cast<float>(distance * c), static_cast<float>(distance * s));
            float sample[4] = {};
            addSamplePremul(src, w, h, at[0], at[1], sample);
            for (size_t k = 0; k < 4; ++k) sum[k] += sample[k];
            sums_.push_back(sum);
            const double next = s * stepCos + c * stepSin;
            c = c * stepCos - s * stepSin;
            s = next;
        }
    }

    std::array<double, 4> average(float direction) const
    {
        const double from = direction * density_ - arc_ / 2 - start_;
        std::array<double, 4> before = upTo(from), all = upTo(from + arc_);
        for (size_t k = 0; k < 4; ++k) all[k] = (all[k] - before[k]) / arc_;
        return all;
    }

private:
    std::array<double, 4> upTo(double count) const // la somme des count premiers échantillons, le dernier en partie
    {
        const size_t whole = std::min(static_cast<size_t>(std::max(count, 0.0)), sums_.size() - 2);
        const double part = count - static_cast<double>(whole);
        std::array<double, 4> sum = sums_[whole];
        for (size_t k = 0; k < 4; ++k) sum[k] += (sums_[whole + 1][k] - sum[k]) * part;
        return sum;
    }

    double density_ = 0, start_ = 0, arc_ = 0; // échantillons par radian ; où commence le premier ; l'arc d'un pixel, en échantillons
    std::vector<std::array<double, 4>> sums_;
};

// La moyenne prémultipliée de chaque pixel de far le long d'un arc de turn radians, dans out[pixel]
void spinAverages(const FloatImage& src, int w, int h, std::vector<SpinFar>& far, const SpinEllipse& ellipse, float turn, std::vector<std::array<float, 4>>& out)
{
    std::ranges::sort(far, [](const SpinFar& a, const SpinFar& b) { return a.part() < b.part(); });
    const auto endOf = [&](size_t from) {
        size_t to = from;
        while (to < far.size() && far[to].part() == far[from].part()) ++to;
        return to;
    };
    const auto widen = [&](std::array<float, 2> range, size_t from, size_t to) {
        for (size_t i = from; i < to; ++i) range = {std::min(range[0], far[i].direction), std::max(range[1], far[i].direction)};
        return range;
    };
    static constexpr std::array<float, 2> kNone{std::numeric_limits<float>::max(), std::numeric_limits<float>::lowest()};
    SpinRing inner, outer;
    std::optional<std::pair<bool, uint32_t>> ready;
    for (size_t from = 0, to = 0; from < far.size(); from = to) {
        to = endOf(from);
        const auto part = far[from].part();
        std::array<float, 2> range = widen(kNone, from, to);
        if (ready == part) std::swap(inner, outer);
        else inner.walk(src, w, h, part.second, ellipse, turn, range);
        ready = std::pair(part.first, part.second + 1);
        if (to < far.size() && far[to].part() == *ready) range = widen(range, to, endOf(to)); // les suivants lisent aussi cet anneau
        outer.walk(src, w, h, part.second + 1, ellipse, turn, range);
        for (size_t i = from; i < to; ++i) {
            const std::array<double, 4> in = inner.average(far[i].direction), beyond = outer.average(far[i].direction);
            for (size_t k = 0; k < 4; ++k) out[far[i].pixel][k] = static_cast<float>(in[k] + (beyond[k] - in[k]) * far[i].between);
        }
    }
}

} // namespace

void spinBlur(FloatImage& px, int w, int h, const std::vector<SpinPin>& pins, Rect canvas, GalleryTrace* trace, const Strobe& strobe)
{
    if (w <= 0 || h <= 0 || pins.empty()) return;
    if (canvas.empty()) canvas = {0, 0, w, h};
    const float ss = static_cast<float>(std::min(canvas.w, canvas.h));
    const float strength = std::clamp(strobe.strength, 0.0f, 100.0f) / 100, flashes = std::clamp(strobe.flashes, 1.0f, 100.0f);
    const int count = static_cast<int>(std::lround(flashes)), mostPer = std::max(2, 64 / static_cast<int>(flashes));
    // Les instants d'un pixel ne dépendent que de son nombre d'échantillons : leurs rotations se calculent une fois par nombre
    using Turns = std::vector<std::array<float, 2>>; // cosinus, sinus
    struct Prepared {
        float cx, cy, sa, ca, theta, flash;
        std::vector<Turns> steady, lit;
    };
    struct Located {
        size_t pin;
        float tu, tv, rpx, e; // depuis le point de rotation, en parts des rayons ; ce rayon en pixels ; place dans l'ellipse
    };
    static constexpr int kMostSteps = 64;
    std::vector<Prepared> prep;
    for (const SpinPin& p : pins) {
        const float a = (std::isfinite(p.angle) ? p.angle : 0.0f) * 3.14159265f / 180, theta = std::clamp(p.blurAngle, 0.0f, 360.0f) * 3.14159265f / 180;
        Prepared q{canvas.x + p.x * static_cast<float>(canvas.w), canvas.y + p.y * static_cast<float>(canvas.h), std::sin(a), std::cos(a), theta,
                   std::min(std::clamp(strobe.duration, 0.0f, 360.0f) * 3.14159265f / 180, theta), {}, {}};
        const auto turn = [theta](Turns& to, float t) {
            const float phi = theta * t;
            to.push_back({std::cos(phi), std::sin(phi)});
        };
        q.steady.resize(kMostSteps + 1);
        if (strength < 1)
            for (int m = 2; m <= kMostSteps; ++m)
                for (int j = 0; j < m; ++j) turn(q.steady[static_cast<size_t>(m)], (static_cast<float>(j) + 0.5f) / static_cast<float>(m) - 0.5f);
        q.lit.resize(static_cast<size_t>(mostPer) + 1);
        const float part = theta > 0 ? q.flash / theta : 0; // la part du mouvement que dure chaque flash
        if (strength > 0)
            for (int per = 1; per <= mostPer; ++per)
                for (int i = 0; i < count; ++i) {
                    const float middle = (static_cast<float>(i) + 0.5f) / static_cast<float>(count) - 0.5f;
                    for (int j = 0; j < per; ++j)
                        turn(q.lit[static_cast<size_t>(per)], middle + (per > 1 ? part * (static_cast<float>(j) / static_cast<float>(per - 1) - 0.5f) : 0));
                }
        prep.push_back(std::move(q));
    }
    const FloatImage src = px;
    std::vector<SpinEllipse> ellipses;
    for (size_t n = 0; n < pins.size(); ++n)
        ellipses.push_back({prep[n].cx, prep[n].cy, std::max(pins[n].radiusX, 1e-3f) * ss, std::max(pins[n].radiusY, 1e-3f) * ss, prep[n].sa, prep[n].ca, pins[n].turnX, pins[n].turnY});
    static constexpr float kLongArc = 32; // pixels, au-delà desquels 64 échantillons laisseraient des trous
    // Un pixel lit des points éloignés les uns des autres, ses voisins presque les mêmes : un carré de pixels avance d'un
    // échantillon à la fois, et les lectures se suivent en mémoire
    struct Moving {
        size_t pixel, pin;
        float tu, tv, rpx, keep;
        size_t steps, per;
        float acc[4], lit[4];
    };
    const auto locate = [&](int x, int y) -> std::optional<Located> {
        const float fx = static_cast<float>(x) + 0.5f, fy = static_cast<float>(y) + 0.5f;
        for (size_t n = 0; n < pins.size(); ++n) {
            const SpinPin& p = pins[n];
            const Prepared& q = prep[n];
            const float dx = fx - q.cx, dy = fy - q.cy;
            const float u = (dx * q.ca + dy * q.sa) / ellipses[n].rx, v = (-dx * q.sa + dy * q.ca) / ellipses[n].ry;
            const float e = std::sqrt(u * u + v * v);
            if (!std::isfinite(e) || e >= 1) continue;
            const float tu = u - p.turnX, tv = v - p.turnY;
            return Located{n, tu, tv, std::max(std::sqrt(tu * tu + tv * tv) * std::max(p.radiusX, p.radiusY) * ss, 0.0f), e};
        }
        return std::nullopt;
    };
    const auto isLong = [&](const Located& at) {
        return strength < 1 && prep[at.pin].theta * at.rpx > kLongArc && ellipses[at.pin].longRadius() < 2 * static_cast<float>(w + h);
    };
    static constexpr int kTile = 32, kBlock = 256;
    using Arcs = std::vector<std::array<float, 4>>; // la moyenne des longs arcs d'un bloc
    const auto inBlock = [](int x, int y) { return static_cast<size_t>(y % kBlock) * kBlock + static_cast<size_t>(x % kBlock); };
    const auto square = [&](int left, int top, std::vector<Moving>& moving, const Arcs& arcs) {
        moving.clear();
        size_t steps = 0, lights = 0;
        for (int y = top; y < std::min(top + kTile, h); ++y)
            for (int x = left; x < std::min(left + kTile, w); ++x) {
                const auto at = locate(x, y);
                if (!at) continue;
                const Prepared& q = prep[at->pin];
                // Au plus un demi-pixel entre échantillons le long de l'arc ; un long arc a déjà sa moyenne
                const bool isFar = isLong(*at);
                const int m = isFar ? 0 : std::clamp(static_cast<int>(std::ceil(std::min(q.theta * at->rpx, kLongArc) * 2)), 2, kMostSteps);
                const int per = std::clamp(static_cast<int>(std::ceil(q.flash * at->rpx / 2)) + 1, 1, mostPer);
                moving.push_back({static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x), at->pin, at->tu, at->tv, at->rpx, 1 - smoothstep(0.85f, 1, at->e),
                                  static_cast<size_t>(m), static_cast<size_t>(per), {}, {}});
                if (isFar) std::ranges::copy(arcs[inBlock(x, y)], moving.back().acc);
                if (strength < 1) steps = std::max(steps, static_cast<size_t>(m));
                if (strength > 0) lights = std::max(lights, static_cast<size_t>(per) * static_cast<size_t>(count));
            }
        // Rangés par longueur d'arc, les pixels d'un même nombre d'échantillons se suivent et tournent ensemble
        std::ranges::sort(moving, [](const Moving& a, const Moving& b) { return a.pin != b.pin ? a.pin < b.pin : a.rpx != b.rpx ? a.rpx < b.rpx : a.pixel < b.pixel; });
        std::array<float, static_cast<size_t>(kTile * kTile)> tu, tv, sx, sy;
        for (size_t k = 0; k < moving.size(); ++k) tu[k] = moving[k].tu, tv[k] = moving[k].tv;
        const auto advance = [&](size_t most, auto turnsOf, float (Moving::*sum)[4]) {
            for (size_t j = 0; j < most; ++j)
                for (size_t from = 0, to = 0; from < moving.size(); from = to) {
                    const size_t pin = moving[from].pin;
                    const Turns& turns = turnsOf(moving[from]);
                    for (to = from + 1; to < moving.size() && moving[to].pin == pin && &turnsOf(moving[to]) == &turns;) ++to;
                    if (j >= turns.size()) continue;
                    const float cp = turns[j][0], sp = turns[j][1], turnX = pins[pin].turnX, turnY = pins[pin].turnY, rx = pins[pin].radiusX, ry = pins[pin].radiusY;
                    const float cx = prep[pin].cx, cy = prep[pin].cy, sa = prep[pin].sa, ca = prep[pin].ca, size = ss;
                    for (size_t k = from; k < to; ++k) {
                        const float ru = turnX + (tu[k] * cp - tv[k] * sp), rv = turnY + (tu[k] * sp + tv[k] * cp);
                        const float lu = ru * rx * size, lv = rv * ry * size;
                        sx[k] = cx + lu * ca - lv * sa;
                        sy[k] = cy + lu * sa + lv * ca;
                    }
                    for (size_t k = from; k < to; ++k) addSamplePremul(src, w, h, sx[k], sy[k], moving[k].*sum);
                }
        };
        advance(steps, [&](const Moving& o) -> const Turns& { return prep[o.pin].steady[o.steps]; }, &Moving::acc);
        advance(lights, [&](const Moving& o) -> const Turns& { return prep[o.pin].lit[o.per]; }, &Moving::lit);
        for (Moving& o : moving) {
            if (strength < 1 && o.steps > 0)
                for (float& c : o.acc) c /= static_cast<float>(o.steps);
            if (strength > 0)
                for (int c = 0; c < 4; ++c) o.acc[c] = o.acc[c] * (1 - strength) + o.lit[c] / static_cast<float>(prep[o.pin].lit[o.per].size()) * strength;
            unpremulPx(o.acc);
            float* const to = &px[o.pixel * 4];
            for (int c = 0; c < 4; ++c) to[c] += (o.acc[c] - to[c]) * o.keep;
            if (trace) trace->add(o.pixel, 1 - o.keep, o.keep * prep[o.pin].theta * o.rpx / 4);
        }
    };
    const int across = (w + kBlock - 1) / kBlock, down = (h + kBlock - 1) / kBlock;
    parallelFor(static_cast<size_t>(across) * static_cast<size_t>(down), [&](size_t i) {
        const int left = static_cast<int>(i % static_cast<size_t>(across)) * kBlock, top = static_cast<int>(i / static_cast<size_t>(across)) * kBlock;
        const int right = std::min(left + kBlock, w), bottom = std::min(top + kBlock, h);
        std::vector<std::vector<SpinFar>> far(pins.size());
        Arcs arcs;
        for (int y = top; y < bottom; ++y)
            for (int x = left; x < right; ++x)
                if (const auto at = locate(x, y); at && isLong(*at)) {
                    const float ring = std::sqrt(at->tu * at->tu + at->tv * at->tv) * ellipses[at->pin].rings(), whole = std::floor(ring);
                    far[at->pin].push_back({inBlock(x, y), std::atan2(at->tv, at->tu), static_cast<uint32_t>(whole), ring - whole});
                }
        for (size_t n = 0; n < far.size(); ++n) {
            if (far[n].empty()) continue;
            arcs.resize(static_cast<size_t>(kBlock) * kBlock);
            spinAverages(src, w, h, far[n], ellipses[n], prep[n].theta, arcs);
        }
        std::vector<Moving> moving;
        for (int y = top; y < bottom; y += kTile)
            for (int x = left; x < right; x += kTile) square(x, y, moving, arcs);
    });
}

namespace {

// La traînée d'un pixel (PhotoCraft #31519, #31518), comptée en pixels entiers le long de l'axe qu'elle suit le plus : un
// échantillon par pixel de cet axe, lu entre les deux pixels les plus proches en travers, donne à chacun la même lumière.
// Effilé la fait baisser vers les deux bouts. shift : où est son milieu, en part de sa longueur (Flou centré décoché).
// Faux si elle ne quitte pas son pixel
bool addStreak(const FloatImage& src, int w, int h, int x, int y, float dx, float dy, float len, float taper, float shift, float acc[4])
{
    const float length = std::hypot(dx, dy);
    const bool steep = std::abs(dy) > std::abs(dx);
    const float along = steep ? dy : dx, slope = (steep ? dx : dy) / along;
    len *= std::abs(along) / length;
    // Une demi-place de plus : les deux bouts reçoivent les trois quarts de la lumière des autres, comme mesuré
    const float half = (len + 0.5f) / 2, middle = shift * len * (along < 0 ? -1.0f : 1.0f);
    if (half <= 0.5f && middle == 0) return false;
    const float fade = 12 * taper / len;
    const auto light = [&](float from, float to) { // la lumière entre deux places, comptées depuis le milieu
        const auto up = [&](float d) { return fade > 0 ? std::copysign(-std::expm1(-fade * std::abs(d)) / fade, d) : d; };
        return up(to) - up(from);
    };
    float total = 0;
    const int first = static_cast<int>(std::ceil(middle - half - 0.5f)), last = static_cast<int>(std::floor(middle + half + 0.5f));
    for (int d = first; d <= last; ++d) {
        const float at = static_cast<float>(d) - middle, weight = light(std::max(at - 0.5f, -half), std::min(at + 0.5f, half));
        if (weight <= 0) continue;
        total += weight;
        const float aside = slope * static_cast<float>(d), near = std::floor(aside), between = aside - near;
        for (const auto& [step, part] : {std::pair{static_cast<int>(near), weight * (1 - between)}, std::pair{static_cast<int>(near) + 1, weight * between}}) {
            if (part <= 0) continue;
            const int sx = std::clamp(steep ? x + step : x + d, 0, w - 1), sy = std::clamp(steep ? y + d : y + step, 0, h - 1);
            const float* s = &src[(static_cast<size_t>(sy) * static_cast<size_t>(w) + static_cast<size_t>(sx)) * 4];
            const float k = s[3] * part;
            for (int c = 0; c < 3; ++c) acc[c] += s[c] * k;
            acc[3] += k;
        }
    }
    for (int c = 0; c < 4; ++c) acc[c] /= total;
    return true;
}

// Une traînée courbe : l'arc de corde len dans la direction (ux, uy), qui tourne de bend radians d'un bout à l'autre
struct StreakArc {
    float radius, bend, length;
    StreakArc(float len, float turn) : radius(len / (2 * std::sin(turn / 2))), bend(turn), length(radius * turn) {}
    // La place t (-0,5 à 0,5) de la traînée, depuis le pixel : shift dit où est ce pixel, comme pour addStreak
    std::array<float, 2> at(float t, float shift, float ux, float uy) const
    {
        const float a = bend * t, from = -bend * shift;
        const float along = radius * (std::sin(a) - std::sin(from)), aside = radius * (std::cos(from) - std::cos(a));
        return {along * ux - aside * uy, along * uy + aside * ux};
    }
};

void addCurvedStreak(const FloatImage& src, int w, int h, float fx, float fy, float ux, float uy, const StreakArc& arc, float taper, float shift, float acc[4])
{
    const int steps = std::max(1, static_cast<int>(std::ceil(arc.length + 0.5f)));
    float total = 0;
    for (int i = 0; i < steps; ++i) {
        const float t = (static_cast<float>(i) + 0.5f) / static_cast<float>(steps) - 0.5f, weight = std::exp(-12 * taper * std::abs(t));
        const auto o = arc.at(t, shift, ux, uy);
        float one[4] = {};
        addSamplePremul(src, w, h, fx + o[0], fy + o[1], one);
        for (int c = 0; c < 4; ++c) acc[c] += one[c] * weight;
        total += weight;
    }
    for (int c = 0; c < 4; ++c) acc[c] /= total;
}

} // namespace

void pathBlur(FloatImage& px, int w, int h, const std::vector<BlurPath>& paths, Rect canvas, GalleryTrace* trace, const Strobe& strobe)
{
    if (w <= 0 || h <= 0) return;
    if (canvas.empty()) canvas = {0, 0, w, h};
    const float bw = static_cast<float>(canvas.w), bh = static_cast<float>(canvas.h), ox = static_cast<float>(canvas.x), oy = static_cast<float>(canvas.y);
    struct Seg {
        float ax, ay, bx, by;
        size_t path;
        float t0, t1;
    };
    std::vector<Seg> segs;
    for (size_t pi = 0; pi < paths.size(); ++pi) {
        const auto& pts = paths[pi].points;
        float total = 0;
        for (size_t i = 1; i < pts.size(); ++i) total += std::hypot((pts[i][0] - pts[i - 1][0]) * bw, (pts[i][1] - pts[i - 1][1]) * bh);
        total = std::max(total, 1e-3f);
        float run = 0;
        for (size_t i = 1; i < pts.size(); ++i) {
            const float ax = ox + pts[i - 1][0] * bw, ay = oy + pts[i - 1][1] * bh, bx = ox + pts[i][0] * bw, by = oy + pts[i][1] * bh;
            const float l = std::hypot(bx - ax, by - ay);
            segs.push_back({ax, ay, bx, by, pi, run / total, (run + l) / total});
            run += l;
        }
    }
    if (segs.empty()) return;
    const FloatImage src = px;
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        for (int x = 0; x < w; ++x) {
            const float fx = static_cast<float>(x) + 0.5f, fy = static_cast<float>(yy) + 0.5f;
            float dx = 0, dy = 0, len = 0, ws = 0, ahead = 0, taper = 0, bend = 0;
            for (const Seg& s : segs) {
                const float sx = s.bx - s.ax, sy = s.by - s.ay;
                const float l2 = std::max(sx * sx + sy * sy, 1e-6f);
                const float t = std::clamp(((fx - s.ax) * sx + (fy - s.ay) * sy) / l2, 0.0f, 1.0f);
                const float ex = fx - s.ax - sx * t, ey = fy - s.ay - sy * t;
                const float wt = 1 / (ex * ex + ey * ey + 1);
                const float l = std::sqrt(l2);
                const BlurPath& p = paths[s.path];
                const float along = s.t0 + (s.t1 - s.t0) * t;
                float ux = sx, uy = sy, speed = std::abs(p.speed);
                if (p.shaped()) { // les formes de flou des deux bouts, mêlées selon la place sur le tracé
                    const float a = (p.ends[0].angle + (p.ends[1].angle - p.ends[0].angle) * along) * 3.14159265f / 180;
                    ux = sx * std::cos(a) - sy * std::sin(a);
                    uy = sx * std::sin(a) + sy * std::cos(a);
                    speed *= std::max(p.ends[0].speed + (p.ends[1].speed - p.ends[0].speed) * along, 0.0f) / 100;
                    bend += wt * (p.ends[0].bend + (p.ends[1].bend - p.ends[0].bend) * along) * 3.14159265f / 180;
                }
                dx += wt * ux / l;
                dy += wt * uy / l;
                len += wt * speed;
                taper += wt * std::clamp(p.taper, 0.0f, 100.0f) / 100;
                if (!p.centered) ahead += wt * 0.5f;
                ws += wt;
            }
            const float m = std::sqrt(dx * dx + dy * dy);
            len /= ws;
            ahead /= ws;
            taper /= ws;
            bend /= ws;
            if (m < 1e-6f || !std::isfinite(m) || !std::isfinite(len) || len <= 0) continue;
            const float ux = dx / m, uy = dy / m, strength = std::clamp(strobe.strength, 0.0f, 100.0f) / 100;
            float acc[4] = {};
            std::optional<StreakArc> arc;
            if (std::abs(bend) > 1e-3f) arc.emplace(len, bend);
            if (arc) {
                if (strength < 1) addCurvedStreak(src, w, h, fx, fy, ux, uy, *arc, taper, ahead, acc);
            } else if (strength < 1 && !addStreak(src, w, h, x, static_cast<int>(yy), dx, dy, len, taper, ahead, acc)) {
                if (strength <= 0) continue;
                addSamplePremul(src, w, h, fx, fy, acc);
            }
            if (strength > 0) { // les flashs, à part de la traînée continue
                float lit[4] = {};
                exposure(lit, 0, {100, strobe.flashes, strobe.duration}, [&](float t, float* sum) {
                    if (arc) {
                        const auto o = arc->at(t, ahead, ux, uy);
                        addSamplePremul(src, w, h, fx + o[0], fy + o[1], sum);
                        return;
                    }
                    const float o = len * (t + ahead);
                    addSamplePremul(src, w, h, fx + ux * o, fy + uy * o, sum);
                });
                for (int c = 0; c < 4; ++c) acc[c] = acc[c] * (1 - strength) + lit[c] * strength;
            }
            unpremulPx(acc);
            std::copy(acc, acc + 4, &px[(yy * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4]);
            if (trace) trace->add(yy * static_cast<size_t>(w) + static_cast<size_t>(x), 0, len / 4);
        }
    });
}

namespace {

// Bruit continu de variance 1 : des valeurs gaussiennes aux nœuds d'une grille de pas cell, mêlées entre elles
float grainAt(float x, float y, float cell, uint32_t channel)
{
    const float gx = x / cell, gy = y / cell, fx = std::floor(gx), fy = std::floor(gy);
    const float tx = smoothstep(0, 1, gx - fx), ty = smoothstep(0, 1, gy - fy);
    const int ix = static_cast<int>(fx), iy = static_cast<int>(fy);
    float sum = 0, squares = 0;
    for (int dy = 0; dy < 2; ++dy)
        for (int dx = 0; dx < 2; ++dx) {
            const float k = (dx ? tx : 1 - tx) * (dy ? ty : 1 - ty);
            if (k <= 0) continue;
            const float u = std::max(hash01(ix + dx, iy + dy, channel * 2 + 501, 0), 1e-7f), v = hash01(ix + dx, iy + dy, channel * 2 + 502, 0);
            sum += k * std::sqrt(-2 * std::log(u)) * std::cos(2 * std::numbers::pi_v<float> * v);
            squares += k * k;
        }
    return sum / std::sqrt(squares);
}

// Le bokeh : la gamme de lumières éclaircie (jusqu'à 5 fois, comme les tons clairs de Flou de l'objectif) et plus saturée
// (jusqu'à 3 fois), là où within n'est pas nul
void brighten(FloatImage& px, FloatImage& black, const DocumentColor& c, const std::vector<float>& within, const GalleryEffects& fx)
{
    const bool ink = !black.empty(), lab = c.format.mode == ColorMode::Lab;
    eachPixel(px.size() / 4, [&](size_t i) {
        const float k = within[i];
        if (k <= 0) return;
        float* p = &px[i * 4];
        const float gain = 1 + k * std::clamp(fx.light, 0.f, 100.f) / 100 * 4, vivid = 1 + k * std::clamp(fx.color, 0.f, 100.f) / 100 * 2;
        if (lab) {
            p[0] *= gain;
            for (int n = 1; n < 3; ++n) p[n] = 128 / 255.f + (p[n] - 128 / 255.f) * vivid;
            return;
        }
        const float grey = ink ? (p[0] + p[1] + p[2]) / 3 : lumaOf(p);
        for (int n = 0; n < 3; ++n) {
            const float v = grey + (p[n] - grey) * vivid;
            p[n] = ink ? 1 - (1 - v) * gain : std::max(v, 0.f) * gain;
        }
        if (ink) black[i * 4] = 1 - (1 - black[i * 4]) * gain;
    });
}

} // namespace

void blurGallery(FloatImage& px, FloatImage& black, const DocumentColor& c, int w, int h, Rect canvas, const GalleryEffects& fx, const GalleryBlur& focus,
                 const GalleryBlur& motion, float scale)
{
    if (w <= 0 || h <= 0) return;
    const auto both = [&](const GalleryBlur& blur, GalleryTrace* trace) {
        if (!blur) return;
        blur(px, trace);
        if (!black.empty()) blur(black, nullptr);
    };
    if (!fx.any()) return both(focus, nullptr), both(motion, nullptr);
    const size_t n = px.size() / 4;
    scale = std::clamp(scale, 1e-3f, 1.f);
    const bool linear = linearLight(c.format);
    const auto tones = [&] { // la clarté affichée
        std::vector<float> l = filterLuma(px, black, c);
        if (linear) eachPixel(n, [&](size_t i) { l[i] = linearToSrgb(std::max(l[i], 0.f)); });
        return l;
    };
    GalleryTrace trace{std::vector<float>(n, 1.f), std::vector<float>(n, 0.f), 2 * scale};
    if (focus && fx.bokeh()) {
        std::vector<float> within = tones();
        const float low = fx.rangeLow / 255, high = fx.rangeHigh / 255, edge = 8 / 255.f;
        eachPixel(n, [&](size_t i) {
            const float l = within[i];
            within[i] = px[i * 4 + 3] <= 0 ? 0 : (low <= 0 ? 1 : smoothstep(low - edge, low, l)) * (high >= 1 ? 1 : 1 - smoothstep(high, high + edge, l));
        });
        const FloatImage was = px, wasBlack = black;
        brighten(px, black, c, within, fx);
        FloatImage lit = px, litBlack = black;
        both(focus, &trace);
        // Les flous mêlent chacun une part de l'image nette : elle reprend ses tons d'avant
        const auto settle = [&](FloatImage& out, const FloatImage& before, const FloatImage& bright) {
            eachPixel(n, [&](size_t i) {
                const float s = trace.sharp[i];
                float* o = &out[i * 4];
                if (s >= 1) std::copy_n(&before[i * 4], 4, o);
                else if (s > 0 && within[i] > 0 && o[3] > 1e-6f)
                    for (size_t k = 0; k < 3; ++k) o[k] -= s * (bright[i * 4 + k] - before[i * 4 + k]) * before[i * 4 + 3] / o[3];
            });
        };
        settle(px, was, lit);
        if (!black.empty()) settle(black, wasBlack, litBlack);
    } else {
        both(focus, &trace);
    }
    both(motion, &trace);
    if (fx.noise <= 0) return;
    const std::vector<float> luma = tones();
    const auto part = [](float v) { return std::clamp(v, 0.f, 100.f) / 100; };
    using Noise = GalleryEffects::Noise;
    const bool film = fx.kind == Noise::Grain;
    const float rough = film ? part(fx.roughness) : 0, tint = part(fx.tint), cell = film ? 1 + part(fx.size) * 5 : 1, patches = cell * 6;
    // Un grain plus petit qu'un pixel de l'aperçu réduit s'y perd en partie
    const float strength = part(fx.noise) * 0.2f * std::min(1.f, cell * scale), norm = 1 / std::sqrt((1 - tint) * (1 - tint) + tint * tint);
    const bool ink = !black.empty(), lab = c.format.mode == ColorMode::Lab, grey = !ink && !lab && c.format.colors() == 1;
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        for (int x = 0; x < w; ++x) {
            const size_t i = yy * static_cast<size_t>(w) + static_cast<size_t>(x);
            float* p = &px[i * 4];
            if (trace.soft[i] <= 0 || p[3] <= 0) continue;
            const float gx = std::floor((static_cast<float>(x - canvas.x) + 0.5f) / scale), gy = std::floor((static_cast<float>(static_cast<int>(yy) - canvas.y) + 0.5f) / scale);
            // Rugosité : l'intensité du grain varie d'une plage à l'autre
            const float uneven = rough > 0 ? std::exp(rough * grainAt(gx, gy, patches, 9) - rough * rough) : 1;
            const float a = strength * trace.soft[i] * uneven * (1 - (1 - part(fx.highlights)) * smoothstep(0.5f, 1, luma[i]));
            // De variance 1 pour les trois types : Quantité donne la même force
            const auto noiseAt = [&](uint32_t channel) {
                if (fx.kind != Noise::Uniform) return grainAt(gx, gy, cell, channel);
                return (hash01(static_cast<int>(gx), static_cast<int>(gy), channel * 2 + 501, 0) * 2 - 1) * std::numbers::sqrt3_v<float>;
            };
            const float mono = noiseAt(0);
            const auto grain = [&](uint32_t channel) { return grey || tint <= 0 ? mono : ((1 - tint) * mono + tint * noiseAt(channel + 1)) * norm; };
            if (lab) {
                p[0] += a * mono;
                if (tint > 0)
                    for (uint32_t k = 1; k < 3; ++k) p[k] += a * 0.5f * tint * noiseAt(k + 1);
                continue;
            }
            for (uint32_t k = 0; k < 3; ++k) {
                const float d = a * grain(k);
                if (linear) p[k] = srgbToLinear(std::max(linearToSrgb(std::max(p[k], 0.f)) + d, 0.f));
                else p[k] += ink ? -d : d;
            }
            if (ink) black[i * 4] -= a * grain(3);
        }
    });
}

} // namespace img

namespace img {

namespace {

// Noyau binaire en intervalles horizontaux (dy, dx0, dx1 inclus) : la forme inside(u, v) sur un disque de rayon r
struct KernelSpans {
    std::vector<std::array<int, 3>> rows;
    double count = 1;
};

KernelSpans kernelSpans(float r, const std::function<bool(float, float)>& inside)
{
    KernelSpans k;
    if (r < 0.5f) {
        k.rows.push_back({0, 0, 0});
        return k;
    }
    const int ri = static_cast<int>(std::ceil(r));
    k.count = 0;
    for (int dy = -ri; dy <= ri; ++dy) {
        int run = INT_MIN;
        for (int dx = -ri; dx <= ri + 1; ++dx) {
            const bool hit = dx <= ri && inside(static_cast<float>(dx) / r, static_cast<float>(dy) / r);
            if (hit && run == INT_MIN) run = dx;
            if (!hit && run != INT_MIN) {
                k.rows.push_back({dy, run, dx - 1});
                k.count += dx - run;
                run = INT_MIN;
            }
        }
    }
    if (k.rows.empty()) {
        k.rows.push_back({0, 0, 0});
        k.count = 1;
    }
    return k;
}

float polygonRadius(float theta, int n, float rot)
{
    const float seg = 2 * 3.14159265f / static_cast<float>(n);
    float a = std::fmod(theta - rot, seg);
    if (a < 0) a += seg;
    a -= seg / 2;
    return std::cos(3.14159265f / static_cast<float>(n)) / std::cos(a);
}

} // namespace

namespace {

// gains : éclaircie des spéculaires de chaque pixel, déjà calculée (nullptr : d'après px, en RVB) ; ink : px est en
// encres ; channel : rang de sa première couche, pour le bruit
void lensBlurOn(FloatImage& px, int w, int h, int x0, int y0, const LensSpec& spec, const std::vector<float>* depthMap, const std::vector<float>* gains, bool ink,
                uint32_t channel, bool bounded)
{
    if (w <= 0 || h <= 0) return;
    constexpr int kLevels = 8;
    const float rmax = std::clamp(spec.radius, 0.0f, 100.0f);
    const int blades = std::clamp(spec.blades, 3, 8);
    const float curv = std::clamp(spec.curvature, 0.0f, 100.0f) / 100, rot = spec.rotation * 3.14159265f / 180;
    const auto iris = [=](float u, float v) {
        const float rho = std::sqrt(u * u + v * v);
        const float pr = polygonRadius(std::atan2(v, u), blades, rot - 3.14159265f / 2);
        return rho <= pr + (1 - pr) * curv;
    };
    std::vector<KernelSpans> levels;
    for (int k = 0; k <= kLevels; ++k) levels.push_back(kernelSpans(rmax * static_cast<float>(k) / kLevels, iris));
    const FloatImage src = px;
    FloatImage p = px;
    premultiply(p);
    // Spéculaires : éclaircies avant le flou au-dessus du seuil
    const float boost = std::clamp(spec.brightness, 0.0f, 100.0f) / 100 * 4;
    if (gains) {
        for (size_t i = 0; i < p.size(); i += 4) {
            const float k = (*gains)[i / 4], a = p[i + 3];
            for (size_t c = 0; c < 3; ++c) p[i + c] = ink ? a - (a - p[i + c]) * k : p[i + c] * k; // PhotoCraft y divise la lumière des encres : il les noircit
        }
    } else if (boost > 0) {
        const float th = std::clamp(spec.threshold, 0.0f, 255.0f) / 255;
        for (size_t i = 0; i < p.size(); i += 4) {
            const float a = p[i + 3];
            if (a <= 0) continue;
            const float l = 0.299f * p[i] / a + 0.587f * p[i + 1] / a + 0.114f * p[i + 2] / a;
            const float k = 1 + boost * smoothstep(th, th + 0.02f, l);
            for (int c = 0; c < 3; ++c) p[i + static_cast<size_t>(c)] *= k;
        }
    }
    // Sommes cumulées par ligne, bords répétés jusqu'à rmax
    const int pad = static_cast<int>(std::ceil(rmax)) + 1, pw = w + 2 * pad;
    std::vector<double> prefix(static_cast<size_t>(h) * static_cast<size_t>(pw + 1) * 4, 0.0);
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        double* row = &prefix[y * static_cast<size_t>(pw + 1) * 4];
        for (int i = 0; i < pw; ++i) {
            const float* q = &p[(y * static_cast<size_t>(w) + static_cast<size_t>(std::clamp(i - pad, 0, w - 1))) * 4];
            for (int c = 0; c < 4; ++c) row[(i + 1) * 4 + c] = row[i * 4 + c] + q[c];
        }
    });
    const auto mean = [&](const KernelSpans& k, int x, int y, double acc[4]) {
        std::fill(acc, acc + 4, 0.0);
        for (const auto& [dy, a, b] : k.rows) {
            const size_t row = static_cast<size_t>(std::clamp(y + dy, 0, h - 1)) * static_cast<size_t>(pw + 1) * 4;
            const size_t lo = row + static_cast<size_t>(x + a + pad) * 4, hi = row + static_cast<size_t>(x + b + 1 + pad) * 4;
            for (size_t c = 0; c < 4; ++c) acc[c] += prefix[hi + c] - prefix[lo + c];
        }
        for (int c = 0; c < 4; ++c) acc[c] /= k.count;
    };
    const float focal = std::clamp(spec.focal, 0.0f, 255.0f) / 255;
    const float amount = std::clamp(spec.noise, 0.0f, 100.0f) / 100 * 0.25f;
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x);
            float level = kLevels;
            float d = -1;
            if (spec.depth == LensSpec::Depth::Transparency) d = src[i * 4 + 3];
            else if (spec.depth == LensSpec::Depth::Map && depthMap && depthMap->size() == static_cast<size_t>(w) * static_cast<size_t>(h)) d = (*depthMap)[i];
            if (d >= 0) {
                if (spec.invert) d = 1 - d;
                level = std::min(std::abs(d - focal) * kLevels, static_cast<float>(kLevels));
            }
            const int lo = static_cast<int>(std::floor(level));
            const float f = level - static_cast<float>(lo);
            double acc[4], acc2[4];
            mean(levels[static_cast<size_t>(lo)], x, y, acc);
            if (f > 1e-4f && lo < kLevels) {
                mean(levels[static_cast<size_t>(lo + 1)], x, y, acc2);
                for (int c = 0; c < 4; ++c) acc[c] += (acc2[c] - acc[c]) * f;
            }
            float out[4] = {static_cast<float>(acc[0]), static_cast<float>(acc[1]), static_cast<float>(acc[2]), static_cast<float>(acc[3])};
            unpremulPx(out);
            if (amount > 0 && out[3] > 0) {
                for (int c = 0; c < 3; ++c) {
                    const uint32_t ch = spec.mono ? 0u : channel + static_cast<uint32_t>(c);
                    if (!spec.gaussian) {
                        out[c] += (hash01(x0 + x, y0 + y, ch + 200, spec.seed) - 0.5f) * 2 * amount;
                    } else {
                        const float u1 = std::max(hash01(x0 + x, y0 + y, ch * 2 + 301, spec.seed), 1e-7f), u2 = hash01(x0 + x, y0 + y, ch * 2 + 302, spec.seed);
                        out[c] += std::sqrt(-2 * std::log(u1)) * std::cos(2 * 3.14159265f * u2) * amount * 0.5f;
                    }
                }
            }
            for (int c = 0; c < 4; ++c) px[i * 4 + static_cast<size_t>(c)] = bounded ? std::clamp(out[c], 0.0f, 1.0f) : ink ? std::max(out[c], 0.0f) : out[c];
        }
    });
}

// L'aperçu rapide échantillonne une ligne et une colonne sur k comme le document réduit de
// PhotoCraft. Le noir CMJN et la profondeur suivent les mêmes coordonnées que les couleurs.
void lensProxy(FloatImage& px, FloatImage* black, PixelFormat format, int w, int h, int x0, int y0,
               LensSpec spec, const std::vector<float>* depthMap)
{
    const int k = spec.previewStep;
    const int rw = (w - 1) / k + 1, rh = (h - 1) / k + 1;
    const auto reduced = [=](const FloatImage& src, int channels) {
        FloatImage out(static_cast<size_t>(rw) * rh * channels);
        for (int y = 0; y < rh; ++y)
            for (int x = 0; x < rw; ++x) {
                const size_t from = (static_cast<size_t>(y * k) * w + x * k) * channels;
                std::copy_n(src.data() + from, channels, out.data() + (static_cast<size_t>(y) * rw + x) * channels);
            }
        return out;
    };
    FloatImage small = reduced(px, 4), ink, depth;
    if (black && !black->empty()) ink = reduced(*black, 4);
    if (depthMap && depthMap->size() == static_cast<size_t>(w) * h) depth = reduced(*depthMap, 1);
    spec.radius /= k;
    spec.previewStep = 1;
    const auto* map = depth.empty() ? nullptr : &depth;
    if (black) lensBlur(small, ink, format, rw, rh, x0 / k, y0 / k, spec, map);
    else lensBlur(small, rw, rh, x0 / k, y0 / k, spec, map);
    const auto expand = [&](FloatImage& dst, const FloatImage& src) {
        parallelFor(static_cast<size_t>(h), [&](size_t y) {
            for (int x = 0; x < w; ++x)
                std::copy_n(src.data() + (y / k * rw + x / k) * 4, 4, dst.data() + (y * w + x) * 4);
        });
    };
    expand(px, small);
    if (!ink.empty()) expand(*black, ink);
}

} // namespace

int lensPreviewStep(int width, int height, double zoom)
{
    constexpr double target = 2500000;
    const double area = static_cast<double>(width) * height;
    if (area <= 2 * target || !(zoom > 0) || zoom >= 1) return 1;
    return static_cast<int>(std::min(std::ceil(std::sqrt(area / target)), std::floor(1.0 / zoom)));
}

void lensBlur(FloatImage& px, int w, int h, int x0, int y0, const LensSpec& spec, const std::vector<float>* depthMap)
{
    if (spec.previewStep > 1 && w > 0 && h > 0) return lensProxy(px, nullptr, {}, w, h, x0, y0, spec, depthMap);
    lensBlurOn(px, w, h, x0, y0, spec, depthMap, nullptr, false, 0, true);
}

void lensBlur(FloatImage& px, FloatImage& black, PixelFormat format, int w, int h, int x0, int y0, const LensSpec& spec, const std::vector<float>* depthMap)
{
    if (spec.previewStep > 1 && w > 0 && h > 0) return lensProxy(px, &black, format, w, h, x0, y0, spec, depthMap);
    std::vector<float> gains;
    const float boost = std::clamp(spec.brightness, 0.0f, 100.0f) / 100 * 4, th = std::clamp(spec.threshold, 0.0f, 255.0f) / 255;
    if (boost > 0) {
        gains.resize(px.size() / 4);
        for (size_t i = 0; i < gains.size(); ++i) {
            const float* p = &px[i * 4];
            float l = p[0]; // gris, et L du Lab
            if (!black.empty()) {
                const float ink[5] = {p[0], p[1], p[2], black[i * 4], p[3]};
                const std::array<float, 4> c = pixelToRgba(format, ink);
                l = 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2];
            } else if (format.mode == ColorMode::Rgb) {
                l = 0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2];
            }
            gains[i] = p[3] > 0 ? 1 + boost * smoothstep(th, th + 0.02f, l) : 1;
        }
    }
    const std::vector<float>* g = boost > 0 ? &gains : nullptr;
    const std::vector<float> none(g ? 0 : px.size() / 4, 1.f);
    lensBlurOn(px, w, h, x0, y0, spec, depthMap, g ? g : &none, !black.empty(), 0, false);
    if (!black.empty()) lensBlurOn(black, w, h, x0, y0, spec, depthMap, g ? g : &none, true, 3, false);
}

} // namespace img

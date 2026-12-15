#include "focusstack.h"

#include "parallel.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace img {

namespace {

struct Level {
    size_t w = 0, h = 0;
    std::vector<float> px;
};
constexpr std::array<float, 5> kBinomial{1 / 16.f, 4 / 16.f, 6 / 16.f, 4 / 16.f, 1 / 16.f};
constexpr float kHalo = 2;       // « Contrôle du halo », réglage par défaut de PhotoCraft
constexpr size_t kGuide = 2;     // niveau qui décide des niveaux plus grossiers
constexpr float kNoEnergy = -1;  // image qui ne couvre pas le pixel

size_t clampAt(std::ptrdiff_t v, size_t n) { return static_cast<size_t>(std::clamp<std::ptrdiff_t>(v, 0, static_cast<std::ptrdiff_t>(n) - 1)); }

Level reduce(const Level& l, size_t ch)
{
    Level out{(l.w + 1) / 2, (l.h + 1) / 2, {}};
    const size_t stride = out.w * ch;
    std::vector<float> tmp(stride * l.h);
    out.px.resize(stride * out.h);
    parallelFor(l.h, [&](size_t y) {
        for (size_t x = 0; x < out.w; ++x)
            for (size_t k = 0; k < 5; ++k) {
                const float* s = l.px.data() + (y * l.w + clampAt(static_cast<std::ptrdiff_t>(2 * x + k) - 2, l.w)) * ch;
                for (size_t c = 0; c < ch; ++c) tmp[y * stride + x * ch + c] += kBinomial[k] * s[c];
            }
    });
    parallelFor(out.h, [&](size_t y) {
        float* o = out.px.data() + y * stride;
        for (size_t k = 0; k < 5; ++k) {
            const float* s = tmp.data() + clampAt(static_cast<std::ptrdiff_t>(2 * y + k) - 2, l.h) * stride;
            for (size_t i = 0; i < stride; ++i) o[i] += kBinomial[k] * s[i];
        }
    });
    return out;
}

// Agrandissement vers w × h : des zéros intercalés, puis le même filtre
std::vector<float> expand(const Level& l, size_t ch, size_t w, size_t h)
{
    const size_t stride = w * ch;
    std::vector<float> tmp(stride * l.h), out(stride * h);
    parallelFor(l.h, [&](size_t y) {
        for (size_t x = 0; x < w; ++x)
            for (size_t k = x % 2; k < 5; k += 2) {
                const float* s = l.px.data() + (y * l.w + clampAt((static_cast<std::ptrdiff_t>(x + k) - 2) / 2, l.w)) * ch;
                for (size_t c = 0; c < ch; ++c) tmp[y * stride + x * ch + c] += 2 * kBinomial[k] * s[c];
            }
    });
    parallelFor(h, [&](size_t y) {
        float* o = out.data() + y * stride;
        for (size_t k = y % 2; k < 5; k += 2) {
            const float* s = tmp.data() + clampAt((static_cast<std::ptrdiff_t>(y + k) - 2) / 2, l.h) * stride;
            for (size_t i = 0; i < stride; ++i) o[i] += 2 * kBinomial[k] * s[i];
        }
    });
    return out;
}

std::vector<Level> gaussian(size_t w, size_t h, size_t ch, const std::vector<float>& px, size_t levels)
{
    std::vector<Level> out{{w, h, px}};
    while (out.size() < levels) out.push_back(reduce(out.back(), ch));
    return out;
}

// Niveaux passe-bande, puis le résidu
std::vector<Level> laplacian(size_t w, size_t h, size_t ch, const std::vector<float>& px, size_t levels)
{
    std::vector<Level> g = gaussian(w, h, ch, px, levels);
    for (size_t i = 0; i + 1 < g.size(); ++i) {
        const std::vector<float> up = expand(g[i + 1], ch, g[i].w, g[i].h);
        parallelFor(g[i].h, [&](size_t y) {
            for (size_t k = y * g[i].w * ch; k < (y + 1) * g[i].w * ch; ++k) g[i].px[k] -= up[k];
        });
    }
    return g;
}

// Énergie d'un niveau : le carré de la luminance, pondéré sur 3 × 3
std::vector<float> energy(const Level& l, const Level& cover)
{
    constexpr std::array<float, 3> win{0.25f, 0.5f, 0.25f};
    std::vector<float> tmp(l.px.size()), out(l.px.size());
    parallelFor(l.h, [&](size_t y) {
        for (size_t x = 0; x < l.w; ++x)
            for (size_t k = 0; k < 3; ++k) {
                const float v = l.px[y * l.w + clampAt(static_cast<std::ptrdiff_t>(x + k) - 1, l.w)];
                tmp[y * l.w + x] += win[k] * v * v;
            }
    });
    parallelFor(l.h, [&](size_t y) {
        for (size_t x = 0; x < l.w; ++x) {
            float s = 0;
            for (size_t k = 0; k < 3; ++k) s += win[k] * tmp[clampAt(static_cast<std::ptrdiff_t>(y + k) - 1, l.h) * l.w + x];
            out[y * l.w + x] = cover.px[y * l.w + x] < 0.5f ? kNoEnergy : s;
        }
    });
    return out;
}

// Poids d'un niveau grossier d'après l'énergie du guide
float haloWeight(float e)
{
    if (e < 0) return 0;
    return std::exp(std::clamp(kHalo * std::log((e + 1e-8f) / 1e-4f), -60.f, 60.f));
}

std::vector<float> boxBlur(size_t w, size_t h, const std::vector<float>& v, int r)
{
    const auto line = [r](const float* s, float* o, size_t n, size_t step) {
        const auto at = [&](std::ptrdiff_t k) { return s[clampAt(k, n) * step]; };
        float sum = 0;
        for (int k = -r; k <= r; ++k) sum += at(k);
        for (size_t k = 0; k < n; ++k) {
            o[k * step] = sum / static_cast<float>(2 * r + 1);
            sum += at(static_cast<std::ptrdiff_t>(k) + r + 1) - at(static_cast<std::ptrdiff_t>(k) - r);
        }
    };
    std::vector<float> tmp(v.size()), out(v.size());
    parallelFor(h, [&](size_t y) { line(v.data() + y * w, tmp.data() + y * w, w, 1); });
    parallelFor(w, [&](size_t x) { line(tmp.data() + x, out.data() + x, h, w); });
    return out;
}

// Écart (variance) et entropie (256 niveaux) de la luminance sur 5 × 5
void deviationEntropy(size_t w, size_t h, const std::vector<float>& l, std::vector<float>& dev, std::vector<float>& ent)
{
    dev.resize(w * h);
    ent.resize(w * h);
    parallelFor(h, [&](size_t y) {
        for (size_t x = 0; x < w; ++x) {
            std::array<int, 25> level{};
            float s = 0, s2 = 0;
            for (size_t k = 0; k < 25; ++k) {
                const float v = l[clampAt(static_cast<std::ptrdiff_t>(y + k / 5) - 2, h) * w + clampAt(static_cast<std::ptrdiff_t>(x + k % 5) - 2, w)];
                s += v, s2 += v * v;
                level[k] = static_cast<int>(std::clamp(v, 0.f, 1.f) * 255 + 0.5f);
            }
            dev[y * w + x] = std::max(s2 / 25 - (s / 25) * (s / 25), 0.f);
            std::sort(level.begin(), level.end());
            float e = 0;
            for (size_t i = 0, j; i < 25; i = j) {
                for (j = i; j < 25 && level[j] == level[i];) ++j;
                const float p = static_cast<float>(j - i) / 25;
                e -= p * std::log(p);
            }
            ent[y * w + x] = e;
        }
    });
}

// Règle de Wang et Chang pour le résidu : la moyenne des images qu'aucune autre ne dépasse à la fois en écart et en entropie
std::vector<float> fuseResiduals(size_t w, size_t h, size_t ch, const std::vector<std::vector<float>>& images, const std::vector<std::vector<float>>& luma,
                                 const std::vector<std::vector<float>>& alpha)
{
    const size_t n = images.size();
    std::vector<std::vector<float>> dev(n), ent(n);
    for (size_t i = 0; i < n; ++i) deviationEntropy(w, h, luma[i], dev[i], ent[i]);
    std::vector<float> out(w * h * ch);
    for (size_t k = 0; k < w * h; ++k) {
        bool any = false;
        for (size_t i = 0; i < n; ++i) any = any || alpha[i][k] >= 0.5f;
        const auto eligible = [&](size_t i) { return !any || alpha[i][k] >= 0.5f; };
        size_t kept = 0;
        for (size_t a = 0; a < n; ++a) {
            bool keep = eligible(a);
            for (size_t b = 0; b < n && keep; ++b)
                keep = b == a || !eligible(b) || !(dev[b][k] >= dev[a][k] && ent[b][k] >= ent[a][k] && (dev[b][k] > dev[a][k] || ent[b][k] > ent[a][k]));
            if (!keep) continue;
            ++kept;
            for (size_t c = 0; c < ch; ++c) out[k * ch + c] += images[a][k * ch + c];
        }
        for (size_t c = 0; c < ch; ++c) out[k * ch + c] = std::clamp(out[k * ch + c] / static_cast<float>(std::max<size_t>(kept, 1)), 0.f, 1.f);
    }
    return out;
}

} // namespace

std::vector<std::vector<float>> stackWeights(int width, int height, const std::vector<std::vector<float>>& luma, const std::vector<std::vector<float>>& alpha)
{
    const auto w = static_cast<size_t>(width), h = static_cast<size_t>(height);
    const int radius = std::clamp(std::min(width, height) / 64, 2, 12);
    std::vector<std::vector<float>> score(luma.size()), out(luma.size(), std::vector<float>(w * h));
    for (size_t i = 0; i < luma.size(); ++i) {
        const std::vector<float>& l = luma[i];
        std::vector<float> lap(w * h);
        parallelFor(h, [&](size_t y) {
            const size_t up = y ? y - 1 : 0, down = std::min(y + 1, h - 1);
            for (size_t x = 0; x < w; ++x) {
                const size_t left = x ? x - 1 : 0, right = std::min(x + 1, w - 1);
                lap[y * w + x] = std::abs(l[y * w + left] + l[y * w + right] + l[up * w + x] + l[down * w + x] - 4 * l[y * w + x]);
            }
        });
        score[i] = boxBlur(w, h, lap, radius);
        for (size_t k = 0; k < w * h; ++k)
            if (!(alpha[i][k] > 0.5f)) score[i][k] = -1;
    }
    for (size_t k = 0; k < w * h; ++k) {
        size_t best = 0;
        for (size_t i = 1; i < score.size(); ++i)
            if (score[i][k] > score[best][k]) best = i;
        if (!out.empty()) out[best][k] = 1;
    }
    return out;
}

std::vector<float> fuseStack(int width, int height, int channels, const std::vector<std::vector<float>>& images, const std::vector<std::vector<float>>& luma,
                             const std::vector<std::vector<float>>& alpha)
{
    const auto w = static_cast<size_t>(width), h = static_cast<size_t>(height), ch = static_cast<size_t>(channels);
    if (images.empty()) return std::vector<float>(w * h * ch);
    // Autant de niveaux que le résidu garde au moins 32 pixels
    size_t levels = 1;
    for (size_t s = std::min(w, h); (s + 1) / 2 >= 32 && levels < 10; s = (s + 1) / 2) ++levels;
    const size_t bands = levels - 1;
    if (bands == 0) return fuseResiduals(w, h, ch, images, luma, alpha); // trop petit pour une pyramide
    const size_t guide = std::min(kGuide, bands - 1);
    std::vector<Level> acc;
    std::vector<std::vector<float>> best(guide + 1), sum(levels);
    for (size_t i = 0; i < images.size(); ++i) {
        const std::vector<Level> bandsOf = laplacian(w, h, ch, images[i], levels), lum = laplacian(w, h, 1, luma[i], levels), cover = gaussian(w, h, 1, alpha[i], levels);
        if (i == 0)
            for (const Level& l : bandsOf) acc.push_back({l.w, l.h, std::vector<float>(l.px.size())});
        for (size_t l = 0; l <= guide; ++l) {
            std::vector<float> e = energy(lum[l], cover[l]);
            if (l == guide) {
                // Les niveaux plus grossiers : moyenne pesée par l'énergie du guide
                Level weight{lum[l].w, lum[l].h, e};
                for (float& v : weight.px) v = haloWeight(v);
                for (size_t c = guide + 1; c < levels; ++c) {
                    weight = reduce(weight, 1);
                    sum[c].resize(weight.px.size());
                    for (size_t k = 0; k < weight.px.size(); ++k) {
                        sum[c][k] += weight.px[k];
                        for (size_t q = 0; q < ch; ++q) acc[c].px[k * ch + q] += weight.px[k] * bandsOf[c].px[k * ch + q];
                    }
                }
            }
            // À égalité, la première image l'emporte
            for (size_t k = 0; k < e.size(); ++k)
                if (i == 0 || e[k] > best[l][k]) std::copy_n(bandsOf[l].px.data() + k * ch, ch, acc[l].px.data() + k * ch);
            if (i == 0) best[l] = std::move(e);
            else
                for (size_t k = 0; k < e.size(); ++k) best[l][k] = std::max(best[l][k], e[k]);
        }
    }
    for (size_t l = guide + 1; l < levels; ++l)
        for (size_t k = 0; k < sum[l].size(); ++k)
            for (size_t q = 0; q < ch; ++q) acc[l].px[k * ch + q] = sum[l][k] > 0 ? acc[l].px[k * ch + q] / sum[l][k] : 0;
    for (size_t l = levels - 1; l-- > 0;) {
        const std::vector<float> up = expand(acc[l + 1], ch, acc[l].w, acc[l].h);
        for (size_t k = 0; k < up.size(); ++k) acc[l].px[k] += up[k];
    }
    for (float& v : acc[0].px) v = std::clamp(v, 0.f, 1.f);
    return std::move(acc[0].px);
}

} // namespace img

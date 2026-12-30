#include "rawtone.h"

#include "parallel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>

namespace img
{
namespace
{
using Plane = std::vector<float>;
using C3 = std::array<float, 3>;

constexpr int kWorkSide = 1232, kTextureSide = 2464; // le grand côté des copies où se calculent les changements
constexpr float kDarkest = 1.0f / (1 << 20);
constexpr C3 kLum{0.288071f, 0.711843f, 0.0000857f}; // la luminance du ProPhoto linéaire

// Changements mesurés dans Camera Raw, en diaphragmes, de −12 à 6 diaphragmes autour du ton de l'image, tous les quarts
constexpr std::array<float, 73> kShadowsUp{
    2.142f, 2.142f, 2.142f, 2.142f, 2.142f, 2.142f, 2.142f, 2.142f, 2.142f, 2.142f, 2.142f, 2.142f, 2.142f, 2.142f, 2.142f, 2.142f,
    2.142f, 2.142f, 2.142f, 2.142f, 2.142f, 2.142f, 2.142f, 2.142f, 2.142f, 2.142f, 2.138f, 2.117f, 2.074f, 2.01f, 1.918f, 1.797f,
    1.668f, 1.546f, 1.429f, 1.315f, 1.204f, 1.093f, 0.979f, 0.86f, 0.734f, 0.604f, 0.482f, 0.378f, 0.288f, 0.211f, 0.157f, 0.127f,
    0.104f, 0.078f, 0.056f, 0.046f, 0.044f, 0.044f, 0.044f, 0.044f, 0.044f, 0.041f, 0.03f, 0.014f, 0.003f, 0.f, 0.f, 0.f,
    0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
constexpr std::array<float, 73> kShadowsDown{
    -2.365f, -2.365f, -2.365f, -2.365f, -2.365f, -2.365f, -2.365f, -2.365f, -2.365f, -2.365f, -2.365f, -2.365f, -2.365f, -2.365f, -2.365f, -2.365f,
    -2.365f, -2.365f, -2.365f, -2.365f, -2.365f, -2.365f, -2.365f, -2.346f, -2.27f, -2.155f, -2.078f, -2.054f, -2.031f, -1.973f, -1.872f, -1.739f,
    -1.604f, -1.483f, -1.372f, -1.266f, -1.161f, -1.053f, -0.94f, -0.821f, -0.696f, -0.57f, -0.455f, -0.356f, -0.27f, -0.197f, -0.146f, -0.117f,
    -0.098f, -0.076f, -0.057f, -0.048f, -0.046f, -0.046f, -0.046f, -0.046f, -0.046f, -0.043f, -0.032f, -0.014f, -0.003f, 0.f, 0.f, 0.f,
    0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
constexpr std::array<float, 73> kHighlightsUp{
    0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f,
    0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.001f,
    0.002f, 0.003f, 0.004f, 0.008f, 0.017f, 0.03f, 0.043f, 0.055f, 0.07f, 0.085f, 0.097f, 0.106f, 0.114f, 0.12f, 0.127f, 0.142f,
    0.167f, 0.199f, 0.239f, 0.301f, 0.381f, 0.47f, 0.569f, 0.677f, 0.796f, 0.925f, 1.056f, 1.176f, 1.268f, 1.319f, 1.339f, 1.347f,
    1.351f, 1.357f, 1.364f, 1.372f, 1.38f, 1.388f, 1.396f, 1.404f, 1.412f};
constexpr std::array<float, 73> kHighlightsDown{
    0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f,
    0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, -0.004f, -0.02f,
    -0.046f, -0.068f, -0.086f, -0.104f, -0.116f, -0.118f, -0.118f, -0.118f, -0.118f, -0.118f, -0.119f, -0.12f, -0.123f, -0.127f, -0.131f, -0.144f,
    -0.169f, -0.204f, -0.245f, -0.301f, -0.375f, -0.452f, -0.537f, -0.639f, -0.753f, -0.872f, -0.997f, -1.132f, -1.294f, -1.475f, -1.637f, -1.751f,
    -1.836f, -1.936f, -2.059f, -2.191f, -2.323f, -2.454f, -2.586f, -2.718f, -2.85f};

// Clarté à pleine force : le gain de chaque bande de détail, de la plus fine à la plus large, selon le ton de sa base ; le ton de la
// base la plus large ; une constante
struct ClarityTable {
    std::array<std::array<float, 7>, 4> bands;
    std::array<float, 13> base;
    float offset;
};
constexpr ClarityTable kClarityUp{{{{0.9573f, 0.9573f, 0.9573f, 1.5534f, 1.3206f, 1.0011f, 1.1671f},
                                  {1.092f, 1.092f, 1.092f, 1.1946f, 0.9268f, 0.5702f, 1.1336f},
                                  {0.7149f, 0.7149f, 0.7149f, 0.9739f, 0.8363f, 0.5026f, 0.6025f},
                                  {0.962f, 0.962f, 0.962f, 0.5886f, 0.4937f, 0.2263f, 0.7602f}}},
                                {0.2924f, 0.2924f, 0.2924f, 0.2924f, 0.2924f, 0.2924f, 0.1063f, 0.052f, 0.2993f, 0.2779f, -0.0507f, -0.0348f, -0.2987f},
                                -0.2342f};
constexpr ClarityTable kClarityDown{{{{-0.0449f, -0.0449f, -0.0449f, 0.0021f, -0.5728f, -1.f, -0.8334f},
                                  {-0.0734f, -0.0734f, -0.0734f, -0.0653f, -0.7011f, -1.f, -0.8558f},
                                  {-0.0462f, -0.0462f, -0.0462f, -0.0394f, -0.4121f, -0.6502f, -0.5797f},
                                  {0.0527f, 0.0527f, 0.0527f, -0.0505f, 0.0206f, 0.0066f, 0.0594f}}},
                                {-0.0179f, -0.0179f, -0.0179f, -0.0179f, -0.0179f, -0.0179f, -0.0079f, -0.0138f, 0.0165f, 0.0167f, 0.0509f, 0.0485f, 0.039f},
                                0.0107f};

// Texture à pleine force : ce que devient le détail de chaque bande, sur ces nœuds (en diaphragmes)
constexpr std::array<float, 11> kTextureKnots{-2.f, -1.f, -0.5f, -0.25f, -0.1f, 0.f, 0.1f, 0.25f, 0.5f, 1.f, 2.f};
constexpr std::array<std::array<float, 11>, 6> kTextureUp{{
    {-0.1951f, -0.1951f, -0.1951f, -0.1951f, -0.0637f, -0.0122f, 0.0595f, 0.2096f, 0.2096f, 0.2096f, 0.2096f},
    {-0.0598f, -0.0598f, -0.0598f, -0.1444f, -0.0747f, -0.0089f, 0.0477f, 0.079f, 0.0494f, 0.0494f, 0.0494f},
    {-0.0648f, -0.0648f, -0.0648f, -0.1096f, -0.0822f, -0.0196f, 0.042f, 0.0509f, 0.0331f, 0.0331f, 0.0331f},
    {-0.0886f, -0.0886f, -0.0886f, -0.0958f, -0.0526f, 0.0136f, 0.0836f, 0.0817f, 0.0851f, 0.0851f, 0.0851f},
    {-0.0728f, -0.0728f, -0.0728f, -0.0525f, -0.0203f, 0.0305f, 0.0752f, 0.0759f, 0.0762f, 0.0408f, 0.0408f},
    {-0.014f, -0.014f, 0.0051f, 0.018f, 0.0141f, 0.0207f, 0.0181f, 0.0092f, 0.005f, -0.0051f, -0.0051f}}};
constexpr std::array<std::array<float, 11>, 6> kTextureDown{{
    {0.0194f, 0.0194f, 0.0194f, 0.0194f, -0.147f, -0.2059f, -0.2565f, -0.3623f, -0.3623f, -0.3623f, -0.3623f},
    {0.1957f, 0.1957f, 0.1957f, 0.2306f, 0.1984f, 0.1493f, 0.0965f, 0.0527f, 0.0333f, 0.0333f, 0.0333f},
    {0.0426f, 0.0426f, 0.0426f, 0.0942f, 0.0664f, 0.0104f, -0.0384f, -0.0452f, -0.0167f, -0.0167f, -0.0167f},
    {0.0725f, 0.0725f, 0.0725f, 0.0795f, 0.0659f, 0.005f, -0.0538f, -0.0603f, -0.0689f, -0.0689f, -0.0689f},
    {0.0771f, 0.0771f, 0.0771f, 0.0492f, 0.0319f, -0.0107f, -0.0507f, -0.0533f, -0.0512f, -0.0225f, -0.0225f},
    {0.0137f, 0.0137f, 0.0027f, -0.0062f, -0.0018f, -0.0046f, -0.0051f, 0.0038f, 0.0086f, 0.017f, 0.017f}}};

template <size_t N> float even(const std::array<float, N>& c, float lo, float step, float x)
{
    const float t = std::clamp((x - lo) / step, 0.0f, float(N - 1));
    const size_t i = std::min(size_t(t), N - 2);
    return c[i] + (c[i + 1] - c[i]) * (t - float(i));
}

float amount(float v) { return std::isfinite(v) ? std::clamp(v, -100.0f, 100.0f) / 100.0f : 0.0f; }

float knots(const std::array<float, 11>& c, float d)
{
    d = std::clamp(d, kTextureKnots.front(), kTextureKnots.back());
    size_t i = 1;
    while (i < 10 && kTextureKnots[i] <= d) ++i;
    return c[i - 1] + (c[i] - c[i - 1]) * (d - kTextureKnots[i - 1]) / (kTextureKnots[i] - kTextureKnots[i - 1]);
}

// Une copie réduite : la moyenne de carrés de k pixels
struct Small {
    int w = 0, h = 0;
    std::vector<C3> px;
};
template <class F> Small reduce(int w, int h, int side, F value)
{
    const int k = std::max((std::max(w, h) + side - 1) / side, 1);
    Small out{(w + k - 1) / k, (h + k - 1) / k, {}};
    out.px.resize(size_t(out.w) * size_t(out.h));
    parallelFor(size_t(out.h), [&](size_t sy) {
        const int y0 = int(sy) * k, y1 = std::min(y0 + k, h);
        for (int sx = 0; sx < out.w; ++sx) {
            const int x0 = sx * k, x1 = std::min(x0 + k, w);
            std::array<double, 3> sum{};
            for (int y = y0; y < y1; ++y)
                for (int x = x0; x < x1; ++x) {
                    const C3 v = value(size_t(y) * size_t(w) + size_t(x));
                    for (size_t c = 0; c < 3; ++c) sum[c] += double(std::max(v[c], 0.0f));
                }
            const double n = double(x1 - x0) * (y1 - y0);
            for (size_t c = 0; c < 3; ++c) out.px[sy * size_t(out.w) + size_t(sx)][c] = float(sum[c] / n);
        }
    });
    return out;
}

// Lecture bilinéaire d'un plan réduit, d'après la place d'un pixel de l'image
struct Grid {
    struct Tap {
        int i0, i1;
        float f;
    };
    int sw = 0;
    std::vector<Tap> cols, rows;
    Grid(int sw_, int sh, int w, int h) : sw(sw_), cols(axis(sw_, w)), rows(axis(sh, h)) {}
    static std::vector<Tap> axis(int s, int n)
    {
        std::vector<Tap> out(size_t(n), Tap{});
        for (int i = 0; i < n; ++i) {
            const float p = std::clamp((float(i) + 0.5f) * float(s) / float(n) - 0.5f, 0.0f, float(s - 1));
            const int i0 = int(p);
            out[size_t(i)] = {i0, std::min(i0 + 1, s - 1), p - float(i0)};
        }
        return out;
    }
    float at(const Plane& v, int x, int y) const
    {
        const Tap &cx = cols[size_t(x)], &cy = rows[size_t(y)];
        const auto line = [&](int row) {
            const float* r = v.data() + size_t(row) * size_t(sw);
            return r[cx.i0] * (1 - cx.f) + r[cx.i1] * cx.f;
        };
        return line(cy.i0) * (1 - cy.f) + line(cy.i1) * cy.f;
    }
};

int mirror(int i, int n)
{
    const int p = ((i % (2 * n)) + 2 * n) % (2 * n);
    return p < n ? p : 2 * n - 1 - p;
}

// Moyenne d'un carré de 2r + 1 pixels, l'image repliée à ses bords
Plane boxMean(const Plane& v, int w, int h, int r)
{
    const double k = 2 * r + 1;
    Plane across(v.size()), out(v.size());
    parallelFor(size_t(h), [&](size_t y) {
        const float* src = v.data() + y * size_t(w);
        double sum = 0;
        for (int i = -r; i <= r; ++i) sum += double(src[mirror(i, w)]);
        for (int x = 0; x < w; ++x) {
            across[y * size_t(w) + size_t(x)] = float(sum / k);
            sum += double(src[mirror(x + r + 1, w)]) - double(src[mirror(x - r, w)]);
        }
    });
    constexpr int kBlock = 64;
    parallelFor(size_t((w + kBlock - 1) / kBlock), [&](size_t b) {
        const int x0 = int(b) * kBlock, n = std::min(kBlock, w - x0);
        const auto row = [&](int y) { return across.data() + size_t(mirror(y, h)) * size_t(w) + x0; };
        std::array<double, kBlock> sum{};
        for (int i = -r; i <= r; ++i)
            for (int x = 0; x < n; ++x) sum[size_t(x)] += double(row(i)[x]);
        for (int y = 0; y < h; ++y) {
            float* o = out.data() + size_t(y) * size_t(w) + x0;
            const float *add = row(y + r + 1), *sub = row(y - r);
            for (int x = 0; x < n; ++x) {
                o[x] = float(sum[size_t(x)] / k);
                sum[size_t(x)] += double(add[x]) - double(sub[x]);
            }
        }
    });
    return out;
}

// Le filtre guidé de p par i : ses deux coefficients, moyennés
std::pair<Plane, Plane> linearFit(const Plane& i, const Plane& p, int w, int h, int r, float eps)
{
    Plane ip(i.size()), ii(i.size());
    for (size_t k = 0; k < i.size(); ++k) ip[k] = i[k] * p[k], ii[k] = i[k] * i[k];
    const Plane mi = boxMean(i, w, h, r), mp = boxMean(p, w, h, r), mip = boxMean(ip, w, h, r), mii = boxMean(ii, w, h, r);
    Plane a(i.size()), b(i.size());
    for (size_t k = 0; k < i.size(); ++k) {
        a[k] = (mip[k] - mi[k] * mp[k]) / (std::max(mii[k] - mi[k] * mi[k], 0.0f) + eps);
        b[k] = mp[k] - a[k] * mi[k];
    }
    return {boxMean(a, w, h, r), boxMean(b, w, h, r)};
}
Plane guided(const Plane& i, const Plane& p, int w, int h, int r, float eps)
{
    auto [a, b] = linearFit(i, p, w, h, r, eps);
    for (size_t k = 0; k < i.size(); ++k) a[k] = a[k] * i[k] + b[k];
    return std::move(a);
}

Plane gauss(const Plane& v, int w, int h, float sigma)
{
    if (sigma <= 0.05f) return v;
    const int r = int(std::ceil(3 * sigma));
    std::vector<float> k(size_t(2 * r + 1));
    float sum = 0;
    for (int x = -r; x <= r; ++x) sum += k[size_t(x + r)] = std::exp(-float(x * x) / (2 * sigma * sigma));
    for (float& x : k) x /= sum;
    Plane across(v.size()), out(v.size());
    parallelFor(size_t(h), [&](size_t y) {
        std::vector<float> line(size_t(w + 2 * r));
        for (int x = 0; x < w + 2 * r; ++x) line[size_t(x)] = v[y * size_t(w) + size_t(mirror(x - r, w))];
        float* o = across.data() + y * size_t(w);
        for (size_t j = 0; j < k.size(); ++j)
            for (int x = 0; x < w; ++x) o[x] += k[j] * line[size_t(x) + j];
    });
    parallelFor(size_t(h), [&](size_t y) {
        float* o = out.data() + y * size_t(w);
        for (size_t j = 0; j < k.size(); ++j) {
            const float* s = across.data() + size_t(mirror(int(y) + int(j) - r, h)) * size_t(w);
            for (int x = 0; x < w; ++x) o[x] += k[j] * s[x];
        }
    });
    return out;
}

// Le plus petit de chaque carré de 2r + 1 pixels
Plane lowest(const Plane& v, int w, int h, int r)
{
    Plane across(v.size()), out(v.size());
    parallelFor(size_t(h), [&](size_t y) {
        const float* src = v.data() + y * size_t(w);
        for (int x = 0; x < w; ++x) across[y * size_t(w) + size_t(x)] = *std::min_element(src + std::max(x - r, 0), src + std::min(x + r, w - 1) + 1);
    });
    parallelFor(size_t(h), [&](size_t y) {
        float* o = out.data() + y * size_t(w);
        std::fill_n(o, w, std::numeric_limits<float>::max());
        for (int j = std::max(int(y) - r, 0); j <= std::min(int(y) + r, h - 1); ++j)
            for (int x = 0; x < w; ++x) o[x] = std::min(o[x], across[size_t(j) * size_t(w) + size_t(x)]);
    });
    return out;
}

float darkest(Plane v) // le millième le plus sombre
{
    const auto at = v.begin() + std::ptrdiff_t(std::lround(double(v.size() - 1) * 0.001));
    std::nth_element(v.begin(), at, v.end());
    return std::max(*at, kDarkest);
}

// Le changement d'une copie réduite, porté à la taille de l'image d'après la luminance de chaque pixel
struct Change {
    Grid grid;
    Plane a, b;
    float floor;
    float at(int x, int y, float log) const { return grid.at(a, x, y) * std::max(log, floor) + grid.at(b, x, y); }
};

Change upsampled(const Plane& l, const Plane& change, int sw, int sh, int w, int h, float eps, float floor)
{
    auto [a, b] = linearFit(l, change, sw, sh, 2, eps);
    return {Grid(sw, sh, w, h), std::move(a), std::move(b), floor};
}

std::pair<Plane, float> logLuminance(const Small& s)
{
    Plane l(s.px.size());
    for (size_t i = 0; i < l.size(); ++i) l[i] = s.px[i][0];
    const float low = darkest(l);
    for (float& v : l) v = std::log2(std::max(v, low));
    return {std::move(l), std::log2(low)};
}

template <class F> Change toneChange(int w, int h, F lum, const CameraRaw& p)
{
    const Small s = reduce(w, h, kWorkSide, lum);
    const auto [l, floor] = logLuminance(s);
    const float scale = float(std::max(s.w, s.h)) / float(kWorkSide);
    const auto radius = [&](float r) { return std::max(int(std::lround(r * scale)), 1); };
    double sum = 0, power = 0;
    for (float v : l) sum += double(v), power += std::pow(double(std::exp2(v)), 1.5);
    const float mean = float(sum / double(l.size())), bright = float(std::log2(power / double(l.size())) / 1.5);
    Plane change(l.size());
    const float shadows = amount(p.shadows), highlights = amount(p.highlights), clarity = amount(p.clarity);
    if (shadows != 0 || highlights != 0) {
        const Plane base = guided(l, l, s.w, s.h, radius(32), 1);
        const auto &su = shadows > 0 ? kShadowsUp : kShadowsDown, &hi = highlights > 0 ? kHighlightsUp : kHighlightsDown;
        for (size_t i = 0; i < l.size(); ++i)
            change[i] += std::abs(shadows) * even(su, -12, 0.25f, base[i] - bright) + std::abs(highlights) * even(hi, -12, 0.25f, base[i] - mean);
    }
    if (clarity != 0) {
        const ClarityTable& t = clarity > 0 ? kClarityUp : kClarityDown;
        const float k = std::abs(clarity);
        Plane finer = l;
        for (size_t band = 0; const float r : {2.0f, 8.0f, 32.0f, 128.0f}) {
            Plane base = guided(l, l, s.w, s.h, radius(r), 1);
            for (size_t i = 0; i < l.size(); ++i) change[i] += k * (finer[i] - base[i]) * even(t.bands[band], -8, 2, base[i] - mean);
            finer = std::move(base);
            ++band;
        }
        for (size_t i = 0; i < l.size(); ++i) change[i] += k * (even(t.base, -8, 1, finer[i] - mean) + t.offset);
    }
    return upsampled(l, change, s.w, s.h, w, h, 1, floor);
}

template <class F> Change textureChange(int w, int h, F lum, float texture)
{
    const Small s = reduce(w, h, kTextureSide, lum);
    const auto [l, floor] = logLuminance(s);
    const float scale = float(std::max(s.w, s.h)) / float(kTextureSide), k = std::abs(texture);
    const auto& t = texture > 0 ? kTextureUp : kTextureDown;
    Plane change(l.size()), finer = l;
    for (size_t band = 0; const float sigma : {0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 16.0f}) {
        Plane base = gauss(l, s.w, s.h, sigma * scale);
        const float zero = knots(t[band], 0);
        for (size_t i = 0; i < l.size(); ++i) change[i] += k * (knots(t[band], finer[i] - base[i]) - zero);
        finer = std::move(base);
        ++band;
    }
    return upsampled(l, change, s.w, s.h, w, h, 1e-4f, floor);
}

// Le voile : la couche sombre de He, Sun et Tang, prise en Display P3 ; un réglage négatif pose un voile uni
struct Haze {
    std::optional<Grid> grid;
    Plane through;
    C3 air{};
    float veil = 0;
    C3 apply(int x, int y, const C3& v) const
    {
        C3 out;
        const float t = grid ? std::max(grid->at(through, x, y), 0.1f) : 1;
        for (size_t c = 0; c < 3; ++c) out[c] = grid ? std::max((v[c] - air[c]) / t + air[c], 0.0f) : v[c] * (1 - veil) + air[c] * veil;
        return out;
    }
};
C3 toP3(const C3& v)
{
    constexpr float m[3][3] = {{1.632638f, -0.379816f, -0.252821f}, {-0.153846f, 1.166859f, -0.013013f}, {0.010511f, -0.062886f, 1.052375f}};
    C3 out;
    for (size_t c = 0; c < 3; ++c) out[c] = std::max(m[c][0] * v[0] + m[c][1] * v[1] + m[c][2] * v[2], 0.0f);
    return out;
}
float luminance(const C3& v) { return kLum[0] * v[0] + kLum[1] * v[1] + kLum[2] * v[2]; }

// Les valeurs de gamma 1,8 d'une photo, sa courbe des tons comprise, et la lumière de la scène ; par tables : 45 millions de pixels
// y passent trois fois
struct Codes {
    static constexpr size_t kCodes = 65535, kRoots = 16384; // chaque valeur sur 16 bits ; la racine carrée de la lumière
    Plane toLinear = Plane(kCodes + 1), toCode = Plane(kRoots + 1);
    explicit Codes(const ToneKnots& knots)
    {
        for (size_t i = 0; i <= kCodes; ++i) toLinear[i] = float(toneCurveInverse(knots, std::pow(double(i) / kCodes, 1.8)));
        for (size_t i = 0; i <= kRoots; ++i) toCode[i] = float(std::pow(toneCurve(knots, std::pow(double(i) / kRoots, 2)), 1 / 1.8));
    }
    static float within(float v) { return v > 0 ? std::min(v, 1.0f) : 0.0f; } // NaN : 0
    static float read(const Plane& t, float at)
    {
        const size_t i = std::min(size_t(at), t.size() - 2);
        return t[i] + (t[i + 1] - t[i]) * (at - float(i));
    }
    float linear(float code) const { return read(toLinear, within(code) * float(kCodes)); }
    float encoded(float light) const { return read(toCode, std::sqrt(within(light)) * float(kRoots)); }
};

template <class F> Haze hazeOf(int w, int h, F linear, float dehaze)
{
    const Small s = reduce(w, h, kWorkSide, linear);
    std::vector<C3> p3(s.px.size());
    std::vector<size_t> order(s.px.size());
    Plane dark(s.px.size());
    for (size_t i = 0; i < p3.size(); ++i) p3[i] = toP3(s.px[i]), dark[i] = std::min({p3[i][0], p3[i][1], p3[i][2]}), order[i] = i;
    const size_t top = std::max<size_t>(dark.size() / 1000, 1);
    std::nth_element(order.begin(), order.begin() + std::ptrdiff_t(top - 1), order.end(), [&](size_t a, size_t b) { return dark[a] > dark[b]; });
    Haze out;
    for (size_t i = 0; i < top; ++i)
        for (size_t c = 0; c < 3; ++c) out.air[c] += s.px[order[i]][c] / float(top);
    for (float& v : out.air) v = std::max(v, 1e-6f);
    if (dehaze < 0) {
        out.veil = 0.22f * -dehaze;
        return out;
    }
    C3 air = toP3(out.air);
    for (float& v : air) v = std::max(v, 1e-6f);
    for (size_t i = 0; i < dark.size(); ++i) dark[i] = std::min({p3[i][0] / air[0], p3[i][1] / air[1], p3[i][2] / air[2]});
    const float scale = float(std::max(s.w, s.h)) / float(kWorkSide), airLight = std::max(luminance(out.air), 1e-6f);
    const auto radius = [&](float r) { return std::max(int(std::lround(r * scale)), 1); };
    dark = lowest(dark, s.w, s.h, radius(8));
    Plane guide(s.px.size());
    for (size_t i = 0; i < guide.size(); ++i) guide[i] = luminance(s.px[i]) / airLight;
    out.through = guided(guide, dark, s.w, s.h, radius(64), 1e-3f);
    for (float& v : out.through) v = std::max(1 - 0.8f * dehaze * v, 0.1f);
    out.grid.emplace(s.w, s.h, w, h);
    return out;
}
} // namespace

bool hasRawTone(const CameraRaw& p)
{
    return amount(p.shadows) != 0 || amount(p.highlights) != 0 || amount(p.clarity) != 0 || amount(p.texture) != 0 || amount(p.dehaze) != 0;
}

CameraRaw withoutRawTone(CameraRaw p)
{
    p.shadows = p.highlights = p.clarity = p.texture = p.dehaze = 0;
    return p;
}

void rawTone(std::vector<float>& px, int w, int h, const CameraRaw& p, const ToneKnots* knots)
{
    if (w <= 0 || h <= 0 || px.size() / 4 / size_t(w) < size_t(h) || !hasRawTone(p)) return;
    const size_t n = size_t(w) * size_t(h);
    const Codes codes(knots ? *knots : ToneKnots());
    const auto linear = [&](size_t i) {
        C3 v;
        for (size_t c = 0; c < 3; ++c) v[c] = codes.linear(px[i * 4 + c]);
        return v;
    };
    std::optional<Haze> haze;
    if (const float d = amount(p.dehaze); d != 0) haze = hazeOf(w, h, linear, d);
    Plane lum(n);
    parallelFor(size_t(h), [&](size_t y) {
        for (int x = 0; x < w; ++x) {
            const size_t i = y * size_t(w) + size_t(x);
            const C3 v = linear(i);
            lum[i] = luminance(haze ? haze->apply(x, int(y), v) : v);
        }
    });
    const auto light = [&](size_t i) { return C3{lum[i], 0, 0}; };
    std::optional<Change> tone, texture;
    if (amount(p.shadows) != 0 || amount(p.highlights) != 0 || amount(p.clarity) != 0) tone = toneChange(w, h, light, p);
    if (const float t = amount(p.texture); t != 0) texture = textureChange(w, h, light, t);
    parallelFor(size_t(h), [&](size_t y) {
        for (int x = 0; x < w; ++x) {
            const size_t i = y * size_t(w) + size_t(x);
            C3 v = linear(i);
            if (haze) v = haze->apply(x, int(y), v);
            const float log = lum[i] > 0 ? std::log2(lum[i]) : -std::numeric_limits<float>::infinity();
            const float change = (tone ? tone->at(x, int(y), log) : 0) + (texture ? texture->at(x, int(y), log) : 0);
            const float gain = std::exp2(std::clamp(change, -6.0f, 6.0f));
            for (size_t c = 0; c < 3; ++c) px[i * 4 + c] = codes.encoded(v[c] * gain);
        }
    });
}
} // namespace img

#include "retouch.h"

#include <algorithm>
#include <array>
#include <optional>
#include <limits>
#include <queue>
#include <cmath>
#include <cstring>

namespace img {

namespace {

float luma(const float c[3]) { return 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2]; }

// Ramène une couleur dans 0..1 en gardant sa luma (mélange vers le gris) au lieu d'écrêter chaque couche
void compressGamut(float c[3], float l)
{
    l = std::clamp(l, 0.0f, 1.0f);
    const float lo = std::min({c[0], c[1], c[2]}), hi = std::max({c[0], c[1], c[2]});
    float t = 1;
    if (hi > 1 && hi - l > 1e-9f) t = std::min(t, (1 - l) / (hi - l));
    if (lo < 0 && l - lo > 1e-9f) t = std::min(t, l / (l - lo));
    for (int k = 0; k < 3; ++k) c[k] = l + (c[k] - l) * t;
}

float spongeGain(float gain, float steps)
{
    if (steps == 0.5f) return std::sqrt(gain);
    if (steps == 1.0f) return gain;
    if (steps == 2.0f) return gain * gain;
    if (steps == 4.0f) return gain * gain * gain * gain;
    return std::pow(gain, steps);
}

float spongeAffineScale(float change, float steps)
{
    const float gain = 1 + change;
    if (steps == 0.5f) return 1 / (std::sqrt(gain) + 1);
    if (steps == 2.0f) return gain + 1;
    if (steps == 4.0f) return (gain + 1) * (gain * gain + 1);
    if (std::abs(change) < 0.001f) {
        const float second = (steps - 1) * (steps - 2) / 6;
        return steps * (1 + change * (0.5f * (steps - 1) + change * second));
    }
    return (std::pow(gain, steps) - 1) / change;
}

// Mélange dst ← dst + (src − dst)·k en prémultiplié (couleurs droites en entrée et en sortie)
void mixPremultiplied(float* dst, const float* src, float k)
{
    const float da = dst[3], sa = src[3];
    const float oa = da * (1 - k) + sa * k;
    for (int c = 0; c < 3; ++c) dst[c] = oa > 0 ? (dst[c] * da * (1 - k) + src[c] * sa * k) / oa : dst[c] * (1 - k) + src[c] * k;
    dst[3] = oa;
}

void toStraight(const uint8_t* p, float* o)
{
    o[3] = p[3] / 255.0f;
    for (int c = 0; c < 3; ++c) o[c] = p[3] ? std::min(1.0f, static_cast<float>(p[c]) / p[3]) : 0.0f;
}

void toPremultiplied(const float* o, uint8_t* p)
{
    const float a = std::clamp(o[3], 0.0f, 1.0f);
    p[3] = static_cast<uint8_t>(a * 255 + 0.5f);
    for (int c = 0; c < 3; ++c) p[c] = static_cast<uint8_t>(std::clamp(o[c], 0.0f, 1.0f) * a * 255 + 0.5f);
}

// Mode de la barre d'options : le résultat fusionné avec le pixel d'avant le trait, comme une couleur de peinture
void applyMode(float* px, const float* backdrop, BlendMode mode)
{
    if (mode == BlendMode::Normal || backdrop[3] <= 0) return;
    uint8_t dst[4], src[4];
    for (int c = 0; c < 3; ++c) {
        dst[c] = static_cast<uint8_t>(std::clamp(backdrop[c], 0.0f, 1.0f) * 255 + 0.5f);
        src[c] = static_cast<uint8_t>(std::clamp(px[c], 0.0f, 1.0f) * 255 + 0.5f);
    }
    dst[3] = src[3] = 255;
    blendRow(dst, src, 1, 255, mode);
    for (int c = 0; c < 3; ++c) px[c] += (dst[c] / 255.0f - px[c]) * backdrop[3];
}

// Couleur source fusionnée sur une couleur de fond (opaques) selon le mode, en RVB droit
void blendRgb(BlendMode mode, const float* backdrop, const float* source, float* out)
{
    uint8_t dst[4], src[4];
    for (int c = 0; c < 3; ++c) {
        dst[c] = static_cast<uint8_t>(std::clamp(backdrop[c], 0.0f, 1.0f) * 255 + 0.5f);
        src[c] = static_cast<uint8_t>(std::clamp(source[c], 0.0f, 1.0f) * 255 + 0.5f);
    }
    dst[3] = src[3] = 255;
    blendRow(dst, src, 1, 255, mode);
    for (int c = 0; c < 3; ++c) out[c] = dst[c] / 255.0f;
}

// Gomme d'arrière-plan (règles de PhotoCraft) : écart = plus forte hausse + plus forte baisse des composantes
float spreadDistance(const float* a, const float* b)
{
    float up = 0, down = 0;
    for (int c = 0; c < 3; ++c) {
        up = std::max(up, a[c] - b[c]);
        down = std::max(down, b[c] - a[c]);
    }
    return up + down;
}

// Poids d'un tampon : plein jusqu'à un petit plateau, puis décroissance linéaire sur toute la tolérance
float gradedWeight(float d, float tol)
{
    if (d >= tol) return d <= 0 ? 1.0f : 0.0f;
    const float d0 = std::min(tol / 20, 8.0f / 255);
    if (d <= d0) return 1;
    return std::clamp(1 - (d - d0) / (tol - d0), 0.0f, 1.0f);
}

// Garde les poids reliés (voisins à 4) au départ ; barrier : chaque poids devient la force du chemin le plus fort
// jusqu'à lui (le plus petit poids du chemin), le départ valant l'infini
void connectedWeights(std::vector<float>& w, int bw, int bh, int sx, int sy, bool barrier)
{
    const size_t n = w.size(), si = static_cast<size_t>(sy) * bw + sx;
    std::vector<float> best(n, 0.0f);
    if (w[si] > 0) {
        std::vector<uint8_t> done(n, 0);
        std::priority_queue<std::pair<float, size_t>> heap;
        best[si] = std::numeric_limits<float>::infinity();
        heap.push({best[si], si});
        while (!heap.empty()) {
            const auto [level, i] = heap.top();
            heap.pop();
            if (done[i] || level < best[i]) continue;
            done[i] = 1;
            const int x = static_cast<int>(i % bw), y = static_cast<int>(i / bw);
            const auto visit = [&](size_t j) {
                if (done[j] || w[j] <= 0) return;
                const float v = barrier ? std::min(level, w[j]) : 1.0f;
                if (v <= best[j]) return;
                best[j] = v;
                heap.push({v, j});
            };
            if (x > 0) visit(i - 1);
            if (x + 1 < bw) visit(i + 1);
            if (y > 0) visit(i - static_cast<size_t>(bw));
            if (y + 1 < bh) visit(i + static_cast<size_t>(bw));
        }
    }
    w = std::move(best);
}

constexpr float kProtectSigma = 2.5f;           // Netteté, « Protéger les détails » : flou de référence
constexpr float kProtectLimit = 6.0f / 255.0f;  // écart maximal d'un passage, approché en douceur
constexpr float kProtectSpacing = 0.25f;        // espacement des tampons mesurés de Photoshop

} // namespace

float toneCurve(float v, float e, ToneRange range, bool burn)
{
    v = std::max(v, 0.0f);
    e = std::clamp(e, 0.0f, 1.0f);
    const float m = std::min(v, 1.0f);
    switch (range) {
    case ToneRange::Midtones: {
        const float w = std::clamp(4 * v * (1 - v), 0.0f, 1.0f);
        return v + w * (std::pow(m, burn ? 1 + e : 1 / (1 + e)) - v);
    }
    case ToneRange::Shadows: return burn ? v - e * (1 - m) * (1 - m) * v : v + e * (1 - m) * (1 - m) * (1 - m);
    case ToneRange::Highlights: return burn ? v - e * m * m * v : v + e * m * m * (1 - m);
    }
    return v;
}

void dodgeBurn(float c[3], float e, ToneRange range, bool burn, bool protectTones)
{
    if (e <= 0) return;
    if (!protectTones) {
        for (int k = 0; k < 3; ++k) c[k] = toneCurve(c[k], e, range, burn);
        return;
    }
    const float l = luma(c), nl = toneCurve(l, e, range, burn);
    if (l > 1e-6f)
        for (int k = 0; k < 3; ++k) c[k] = c[k] * nl / l;
    else
        c[0] = c[1] = c[2] = nl;
    compressGamut(c, nl);
}

void spongeRgb(float c[3], float coverage, float spacing, bool saturate, bool vibrance)
{
    const float r = c[0], g = c[1], b = c[2];
    const float lo = std::min({r, g, b}), hi = std::max({r, g, b});
    const float chroma = hi - lo;
    if (coverage <= 0 || chroma <= 1e-7f) return;
    const float flow = std::min(coverage, 1.0f);
    // Le tampon mesuré couvre un quart de diamètre le long du trait
    const float steps = 4 * std::clamp(spacing, 0.01f, 1.0f);
    const float grey = luma(c);
    if (!vibrance) {
        float gain = spongeGain(saturate ? 1 + 0.4f * flow : 1 - 0.2f * flow, steps);
        if (saturate) {
            const float shadow = grey - lo, highlight = hi - grey;
            if (gain * shadow > grey) gain = grey / shadow;
            if (gain * highlight > 1 - grey) gain = (1 - grey) / highlight;
        }
        for (int k = 0; k < 3; ++k) c[k] = grey + (c[k] - grey) * gain;
        return;
    }
    const float mid = std::max(std::min(r, g), std::min(std::max(r, g), b));
    const float shadow = std::min({(std::max(lo - 0.125f, 0.0f) / 12) + (mid - lo) * 0.025f, chroma / 6, lo});
    float low, high;
    if (saturate) {
        const float highlight = std::min(0.4f * (1 - hi), 0.5f * (hi - grey));
        low = std::max(lo - flow * shadow, 0.0f);
        high = hi + flow * highlight;
    } else {
        const float weight = std::max(0.5f * lo / hi, 0.2f);
        const float highlight = std::min(0.06f * hi + 0.03f * lo, weight * (hi - grey));
        low = lo + flow * shadow;
        high = hi - flow * highlight;
    }
    if (steps != 1.0f) {
        const float change = ((high - hi) - (low - lo)) / chroma;
        const float scale = spongeAffineScale(change, steps);
        low = std::max(lo + (low - lo) * scale, 0.0f);
        high = std::min(hi + (high - hi) * scale, 1.0f);
    }
    const float gain = std::max(high - low, 0.0f) / chroma;
    for (int k = 0; k < 3; ++k) c[k] = low + (c[k] - lo) * gain;
}

float singleChannelMidtones(float v, bool burn)
{
    if (!(v > 0 && v < 1)) return v;
    return burn ? v - 0.236f * v * std::pow(1 - v, 1.15f) : v + 0.094f * std::pow(v, 0.2f) * (1 - v);
}

float spongeSingleChannel(float v, float coverage, bool saturate)
{
    constexpr float kMid = 128.0f / 255.0f;
    // Ecart mesuré (en niveaux) de chaque gris pour Saturer au flux de 50 %
    static constexpr float kGrey[12][2] = {{0, 0},    {32, -6}, {66, -7},  {96, -5},  {105, -4}, {128, 0},
                                           {159, 5},  {180, 6}, {193, 6},  {197, 6},  {224, 5},  {255, 0}};
    const float k = std::clamp(coverage, 0.0f, 1.0f);
    if (v < 0 || v > 1 || k <= 0) return v;
    if (!saturate) return kMid + (v - kMid) * (1 - 0.2f * k);
    const float x = v * 255;
    int i = 1;
    while (i < 11 && kGrey[i][0] <= x) ++i;
    const float delta = kGrey[i - 1][1] + (kGrey[i][1] - kGrey[i - 1][1]) * ((x - kGrey[i - 1][0]) / (kGrey[i][0] - kGrey[i - 1][0]));
    return std::clamp(v + delta / 255 * (k / 0.5f), 0.0f, 1.0f);
}

RetouchStroke::RetouchStroke(Plane& layer, const BrushSettings& brush, const RetouchSettings& settings, Rect clip, Mask selection, bool keepAlpha)
    : layer_(layer), base_(layer.pixels), b_(brush), s_(settings), clip_(clip), selection_(std::move(selection)), keepAlpha_(keepAlpha)
{
    carryRadius_ = static_cast<int>(std::ceil(b_.size / 2)) + 2;
}

float RetouchStroke::radiusFor(float pressure) const { return std::max(0.5f, b_.size * 0.5f * (b_.pressureSize ? pressure : 1.0f)); }
float RetouchStroke::stepFor(float pressure) const { return std::max(0.5f, 2 * radiusFor(pressure) * b_.spacing); }

Rect RetouchStroke::begin(float x, float y, float pressure)
{
    x_ = x;
    y_ = y;
    p_ = pressure;
    next_ = stepFor(pressure);
    return dab(x, y, pressure);
}

Rect RetouchStroke::lineTo(float x, float y, float pressure)
{
    const float dx = x - x_, dy = y - y_, dist = std::hypot(dx, dy);
    Rect dirty;
    if (dist > 0) {
        float pos = next_;
        while (pos <= dist) {
            const float t = pos / dist, p = p_ + (pressure - p_) * t;
            dirty = dirty.united(dab(x_ + dx * t, y_ + dy * t, p));
            pos += stepFor(p);
        }
        next_ = pos - dist;
    }
    x_ = x;
    y_ = y;
    p_ = pressure;
    return dirty;
}

Rect RetouchStroke::dab(float cx, float cy, float pressure)
{
    const float r = radiusFor(pressure);
    const float inner = r * std::clamp(b_.hardness, 0.0f, 1.0f);
    const Rect box = Rect{static_cast<int>(std::floor(cx - r - 1)), static_cast<int>(std::floor(cy - r - 1)), static_cast<int>(std::ceil(2 * r + 3)),
                          static_cast<int>(std::ceil(2 * r + 3))}
                         .intersected(clip_);
    const bool firstDab = first_;
    const float moved = std::hypot(cx - lastX_, cy - lastY_);
    first_ = false;
    lastX_ = cx;
    lastY_ = cy;
    if (box.empty()) return {};
    const int ox = layer_.x, oy = layer_.y;
    const auto readPx = [&](const TileBuffer& t, int x, int y, float* o) {
        const Rgba8 p = t.pixel(x - ox, y - oy);
        const uint8_t q[4] = {p.r, p.g, p.b, p.a};
        toStraight(q, o);
    };

    // Couverture de la forme (et du flux pour l'Eponge), dosée par la sélection
    const float flow = s_.kind == RetouchKind::Sponge ? std::clamp(b_.flow * (b_.pressureFlow ? pressure : 1.0f), 0.0f, 1.0f) : 1.0f;
    const int bw = box.w, bh = box.h;
    std::vector<float> cov(static_cast<size_t>(bw) * bh, 0.0f);
    bool any = false;
    for (int y = 0; y < bh; ++y)
        for (int x = 0; x < bw; ++x) {
            const float fx = box.x + x + 0.5f - cx, fy = box.y + y + 0.5f - cy;
            const float d = std::sqrt(fx * fx + fy * fy);
            float a = std::clamp(r + 0.5f - d, 0.0f, 1.0f);
            if (a <= 0) continue;
            if (d > inner && r > inner) {
                const float t = 1 - (d - inner) / (r - inner);
                if (t <= 0) continue;
                a *= t * t * (3 - 2 * t);
            }
            if (!selection_.empty()) a *= selection_.at(box.x + x, box.y + y) / 255.0f;
            cov[static_cast<size_t>(y) * bw + x] = a * flow;
            any = any || a > 0;
        }
    if (!any) return {};

    // Pixels de travail : le tampon et ses voisins (bords du document répétés)
    int halo = 0;
    if (s_.kind == RetouchKind::Blur) halo = 1;
    if (s_.kind == RetouchKind::Sharpen) halo = s_.protectDetail ? static_cast<int>(std::ceil(kProtectSigma * 3)) + 1 : 1;
    if (s_.kind == RetouchKind::Smudge) halo = std::max(0, carryRadius_ - static_cast<int>(r) - 1);
    const Rect area = Rect{box.x - halo, box.y - halo, box.w + 2 * halo, box.h + 2 * halo}.intersected(clip_);
    const int aw = area.w, ah = area.h;
    std::vector<float> work(static_cast<size_t>(aw) * ah * 4);
    for (int y = 0; y < ah; ++y)
        for (int x = 0; x < aw; ++x) readPx(layer_.pixels, area.x + x, area.y + y, &work[(static_cast<size_t>(y) * aw + x) * 4]);
    const auto at = [&](int x, int y) -> float* {
        x = std::clamp(x, area.x, area.right() - 1);
        y = std::clamp(y, area.y, area.bottom() - 1);
        return &work[(static_cast<size_t>(y - area.y) * aw + (x - area.x)) * 4];
    };
    std::vector<float> out(static_cast<size_t>(bw) * bh * 4);
    for (int y = 0; y < bh; ++y)
        for (int x = 0; x < bw; ++x) std::memcpy(&out[(static_cast<size_t>(y) * bw + x) * 4], at(box.x + x, box.y + y), 4 * sizeof(float));
    const auto backdrop = [&](int x, int y, float* o) { readPx(base_, x, y, o); };

    switch (s_.kind) {
    case RetouchKind::Dodge:
    case RetouchKind::Burn: {
        // Une seule fois par pixel, depuis l'original, selon la couverture accumulée du trait
        const bool burn = s_.kind == RetouchKind::Burn;
        for (int y = 0; y < bh; ++y)
            for (int x = 0; x < bw; ++x) {
                const float k = cov[static_cast<size_t>(y) * bw + x];
                if (k <= 0) continue;
                const int lx = box.x + x - ox, ly = box.y + y - oy;
                auto& cell = cov_[tileKey(floorDiv(lx, kTile), floorDiv(ly, kTile))];
                if (!cell) cell = std::make_unique<std::vector<float>>(kTile * kTile, 0.0f);
                float& prev = (*cell)[static_cast<size_t>(ly - floorDiv(ly, kTile) * kTile) * kTile + (lx - floorDiv(lx, kTile) * kTile)];
                const float nk = prev + k * (1 - prev);
                if (nk <= prev) continue;
                prev = nk;
                float o[4];
                backdrop(box.x + x, box.y + y, o);
                float t[3] = {o[0], o[1], o[2]};
                if (s_.singleChannel && s_.range == ToneRange::Midtones && s_.protectTones && std::abs(s_.exposure - 0.5f) < 1e-4f)
                    t[0] = t[1] = t[2] = singleChannelMidtones(o[0], burn);
                else
                    dodgeBurn(t, s_.exposure, s_.range, burn, s_.protectTones);
                float* px = &out[(static_cast<size_t>(y) * bw + x) * 4];
                for (int c = 0; c < 3; ++c) px[c] = o[c] + (t[c] - o[c]) * nk;
                px[3] = o[3];
            }
        break;
    }
    case RetouchKind::Sponge: {
        // Masque : réponse mesurée sur un gris ; le premier tampon s'applique en entier, les suivants pour leur
        // part d'un passage, quel que soit l'espacement
        const bool grey = s_.singleChannel && s_.vibrance && std::abs(b_.flow - 0.5f) < 1e-4f;
        for (int y = 0; y < bh; ++y)
            for (int x = 0; x < bw; ++x) {
                const float k = cov[static_cast<size_t>(y) * bw + x];
                if (k <= 0) continue;
                float* px = &out[(static_cast<size_t>(y) * bw + x) * 4];
                if (grey) {
                    const float kk = firstDab ? k : 1 - std::pow(1 - std::clamp(k, 0.0f, 1.0f), std::clamp(b_.spacing, 0.01f, 1.0f));
                    px[0] = px[1] = px[2] = spongeSingleChannel(px[0], kk, s_.saturate);
                } else {
                    spongeRgb(px, k, b_.spacing, s_.saturate, s_.vibrance);
                }
            }
        break;
    }
    case RetouchKind::Blur:
        // Flou binomial 3 x 3 en prémultiplié, chaque tampon appliqué en entier au résultat du précédent
        for (int y = 0; y < bh; ++y)
            for (int x = 0; x < bw; ++x) {
                const float k = cov[static_cast<size_t>(y) * bw + x] * s_.strength;
                if (k <= 0) continue;
                static constexpr float kW[3] = {0.25f, 0.5f, 0.25f};
                float sum[4] = {};
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        const float* p = at(box.x + x + dx, box.y + y + dy);
                        const float w = kW[dx + 1] * kW[dy + 1];
                        for (int c = 0; c < 3; ++c) sum[c] += w * p[c] * p[3];
                        sum[3] += w * p[3];
                    }
                float blurred[4] = {0, 0, 0, sum[3]};
                if (sum[3] > 1e-6f)
                    for (int c = 0; c < 3; ++c) blurred[c] = sum[c] / sum[3];
                float* px = &out[(static_cast<size_t>(y) * bw + x) * 4];
                mixPremultiplied(px, blurred, k);
            }
        break;
    case RetouchKind::Sharpen:
        if (!s_.protectDetail) {
            // v + ½·(v − moyenne des 8 voisins), alpha compris, puis écrêtage
            for (int y = 0; y < bh; ++y)
                for (int x = 0; x < bw; ++x) {
                    const float k = cov[static_cast<size_t>(y) * bw + x] * s_.strength;
                    if (k <= 0) continue;
                    float sum[4] = {};
                    for (int dy = -1; dy <= 1; ++dy)
                        for (int dx = -1; dx <= 1; ++dx) {
                            if (!dx && !dy) continue;
                            const float* p = at(box.x + x + dx, box.y + y + dy);
                            for (int c = 0; c < 3; ++c) sum[c] += p[c] * p[3];
                            sum[3] += p[3];
                        }
                    const float* own = at(box.x + x, box.y + y);
                    float s[4];
                    for (int c = 0; c < 3; ++c) s[c] = sum[3] > 1e-6f ? own[c] + 0.5f * (own[c] - sum[c] / sum[3]) : own[c];
                    s[3] = own[3] + 0.5f * (own[3] - sum[3] / 8);
                    float* px = &out[(static_cast<size_t>(y) * bw + x) * 4];
                    for (int c = 0; c < 4; ++c) px[c] = std::clamp(px[c] + (s[c] - px[c]) * k, 0.0f, 1.0f);
                }
        } else {
            // Protéger les détails : écart au flou gaussien (sigma 2,5) limité en douceur à 6 niveaux ; un
            // glissement totalise 4 tampons par point, quel que soit l'espacement
            const float share = firstDab ? 1.0f : std::clamp(moved / (2 * std::max(r, 0.5f) * kProtectSpacing), 0.0f, 1.0f);
            const int kr = static_cast<int>(std::ceil(kProtectSigma * 3));
            std::vector<float> kernel(static_cast<size_t>(2 * kr + 1));
            float ks = 0;
            for (int i = -kr; i <= kr; ++i) ks += kernel[static_cast<size_t>(i + kr)] = std::exp(-(i * i) / (2 * kProtectSigma * kProtectSigma));
            for (float& v : kernel) v /= ks;
            // Flou séparable de la zone de travail, en prémultiplié
            std::vector<float> h(static_cast<size_t>(aw) * ah * 4, 0.0f), v(h.size(), 0.0f);
            for (int y = 0; y < ah; ++y)
                for (int x = 0; x < aw; ++x) {
                    float* o = &h[(static_cast<size_t>(y) * aw + x) * 4];
                    for (int i = -kr; i <= kr; ++i) {
                        const float* p = at(area.x + x + i, area.y + y);
                        const float w = kernel[static_cast<size_t>(i + kr)];
                        for (int c = 0; c < 3; ++c) o[c] += w * p[c] * p[3];
                        o[3] += w * p[3];
                    }
                }
            for (int y = 0; y < bh; ++y)
                for (int x = 0; x < bw; ++x) {
                    const float k = cov[static_cast<size_t>(y) * bw + x] * s_.strength * share;
                    if (k <= 0) continue;
                    float bl[4] = {};
                    for (int i = -kr; i <= kr; ++i) {
                        const int sy = std::clamp(box.y + y + i, area.y, area.bottom() - 1) - area.y;
                        const float* p = &h[(static_cast<size_t>(sy) * aw + (box.x + x - area.x)) * 4];
                        const float w = kernel[static_cast<size_t>(i + kr)];
                        for (int c = 0; c < 4; ++c) bl[c] += w * p[c];
                    }
                    float* px = &out[(static_cast<size_t>(y) * bw + x) * 4];
                    for (int c = 0; c < 3; ++c) {
                        const float blurred = bl[3] > 1e-6f ? bl[c] / bl[3] : px[c];
                        float d = px[c] - blurred;
                        d = d * kProtectLimit / (kProtectLimit + std::abs(d));
                        px[c] = std::clamp(px[c] + d * k, 0.0f, 1.0f);
                    }
                }
        }
        break;
    case RetouchKind::BackgroundErase: {
        // Echantillon d'avant le trait sous le point chaud (rien sur un pixel transparent), une fois, ou la
        // couleur d'arrière-plan
        const int scx = static_cast<int>(std::floor(cx)), scy = static_cast<int>(std::floor(cy));
        std::optional<std::array<float, 3>> sampled;
        const auto hotspot = [&]() -> std::optional<std::array<float, 3>> {
            if (!clip_.contains(scx, scy)) return std::nullopt;
            float p[4];
            backdrop(scx, scy, p);
            if (p[3] <= 0) return std::nullopt;
            return std::array<float, 3>{p[0], p[1], p[2]};
        };
        if (s_.sampling == ReplaceSampling::BackgroundSwatch) {
            sampled = std::array<float, 3>{s_.swatch.r / 255.0f, s_.swatch.g / 255.0f, s_.swatch.b / 255.0f};
        } else if (s_.sampling == ReplaceSampling::Once) {
            if (!onceTaken_) {
                once_ = hotspot();
                onceTaken_ = true;
            }
            sampled = once_;
        } else {
            sampled = hotspot();
        }
        if (!sampled) break;
        float tol = std::clamp(s_.tolerance, 0.0f, 1.0f);
        if (s_.protectForeground) {
            // La tolérance se resserre jusqu'à la couleur de premier plan, qui est gardée
            const float fg[3] = {s_.finger.r / 255.0f, s_.finger.g / 255.0f, s_.finger.b / 255.0f};
            const float limit = spreadDistance(sampled->data(), fg);
            if (limit <= 0) break;
            tol = std::min(tol, limit);
        }
        // reach : d'après les pixels d'avant le trait (le remplissage traverse ce qui est déjà effacé) ;
        // weight : d'après les pixels courants, décontaminés par les tampons précédents
        std::vector<float> reach(static_cast<size_t>(bw) * bh, 0.0f), weight(reach.size(), 0.0f);
        for (int y = 0; y < bh; ++y)
            for (int x = 0; x < bw; ++x) {
                const size_t i = static_cast<size_t>(y) * bw + x;
                if (cov[i] <= 0) continue;
                float o[4];
                backdrop(box.x + x, box.y + y, o);
                if (o[3] <= 0) continue;
                reach[i] = gradedWeight(spreadDistance(o, sampled->data()), tol);
                const float* c = &out[i * 4];
                if (c[3] > 0) weight[i] = gradedWeight(spreadDistance(c, sampled->data()), tol);
            }
        if (s_.limits != ReplaceLimits::Discontiguous) {
            const int sx = std::clamp(scx - box.x, 0, bw - 1), sy = std::clamp(scy - box.y, 0, bh - 1);
            const bool barrier = s_.limits == ReplaceLimits::Contiguous;
            connectedWeights(reach, bw, bh, sx, sy, barrier);
            for (int y = 0; y < bh; ++y)
                for (int x = 0; x < bw; ++x) {
                    const size_t i = static_cast<size_t>(y) * bw + x;
                    if (reach[i] <= 0) {
                        weight[i] = 0;
                    } else if (barrier && !(x == sx && y == sy)) {
                        // Pas plus fort que le chemin le plus fort qui y mène depuis un voisin
                        float via = 0;
                        if (x > 0) via = std::max(via, reach[i - 1]);
                        if (x + 1 < bw) via = std::max(via, reach[i + 1]);
                        if (y > 0) via = std::max(via, reach[i - static_cast<size_t>(bw)]);
                        if (y + 1 < bh) via = std::max(via, reach[i + static_cast<size_t>(bw)]);
                        weight[i] = std::min(weight[i], via);
                    }
                }
        }
        for (size_t i = 0; i < weight.size(); ++i) {
            const float k = cov[i] * weight[i];
            if (k <= 0) continue;
            float* p = &out[i * 4];
            const float keep = 1 - std::min(k, 1.0f);
            p[3] *= keep;
            if (p[3] <= 0 || keep <= 0) {
                p[0] = p[1] = p[2] = p[3] = 0;
                continue;
            }
            // Décontamination : la part enlevée était la couleur échantillonnée
            for (int c = 0; c < 3; ++c) p[c] = std::clamp((p[c] - (*sampled)[c] * (1 - keep)) / keep, 0.0f, 1.0f);
        }
        break;
    }
    case RetouchKind::ColorReplace: {
        // Echantillon : sous le centre du tampon à chaque tampon, une fois au début, ou la couleur d'arrière-plan
        const int scx = std::clamp(static_cast<int>(std::floor(cx)), clip_.x, clip_.right() - 1);
        const int scy = std::clamp(static_cast<int>(std::floor(cy)), clip_.y, clip_.bottom() - 1);
        std::array<float, 3> sample{};
        if (s_.sampling == ReplaceSampling::BackgroundSwatch) {
            sample = {s_.swatch.r / 255.0f, s_.swatch.g / 255.0f, s_.swatch.b / 255.0f};
        } else if (s_.sampling == ReplaceSampling::Once && once_) {
            sample = *once_;
        } else {
            float p[4];
            backdrop(scx, scy, p);
            sample = {p[0], p[1], p[2]};
            if (s_.sampling == ReplaceSampling::Once) once_ = sample;
        }
        // Poids de correspondance d'après les pixels d'avant le trait : doux sur toute la tolérance (exposant
        // mesuré 1,15) avec Lissage, sauf « Rechercher les contours »
        const float tol = std::clamp(s_.tolerance, 0.0f, 1.0f);
        const bool soft = s_.antialias && s_.limits != ReplaceLimits::FindEdges;
        std::vector<float> weight(static_cast<size_t>(bw) * bh, 0.0f);
        for (int y = 0; y < bh; ++y)
            for (int x = 0; x < bw; ++x) {
                if (cov[static_cast<size_t>(y) * bw + x] <= 0) continue;
                float p[4];
                backdrop(box.x + x, box.y + y, p);
                if (p[3] <= 0) continue;
                const float d = std::max({std::abs(p[0] - sample[0]), std::abs(p[1] - sample[1]), std::abs(p[2] - sample[2])});
                if (d > tol) continue;
                weight[static_cast<size_t>(y) * bw + x] = soft && tol > 0 ? std::clamp(1 - std::pow(d / tol, 1.15f), 0.0f, 1.0f) : 1.0f;
            }
        if (s_.limits != ReplaceLimits::Discontiguous) {
            // Seule la zone reliée au centre (voisins à 4) est gardée
            std::vector<uint8_t> keep(weight.size(), 0);
            const int sx = std::clamp(scx - box.x, 0, bw - 1), sy = std::clamp(scy - box.y, 0, bh - 1);
            const size_t si = static_cast<size_t>(sy) * bw + sx;
            if (weight[si] > 0) {
                std::vector<size_t> stack{si};
                keep[si] = 1;
                while (!stack.empty()) {
                    const size_t i = stack.back();
                    stack.pop_back();
                    const int x = static_cast<int>(i % bw), y = static_cast<int>(i / bw);
                    const auto nb = [&](size_t j) {
                        if (!keep[j] && weight[j] > 0) {
                            keep[j] = 1;
                            stack.push_back(j);
                        }
                    };
                    if (x > 0) nb(i - 1);
                    if (x + 1 < bw) nb(i + 1);
                    if (y > 0) nb(i - static_cast<size_t>(bw));
                    if (y + 1 < bh) nb(i + static_cast<size_t>(bw));
                }
            }
            for (size_t i = 0; i < weight.size(); ++i)
                if (!keep[i]) weight[i] = 0;
        }
        const float fg[3] = {s_.finger.r / 255.0f, s_.finger.g / 255.0f, s_.finger.b / 255.0f};
        for (int y = 0; y < bh; ++y)
            for (int x = 0; x < bw; ++x) {
                const size_t i = static_cast<size_t>(y) * bw + x;
                // Sans lissage, la forme a un bord net : un pixel atteint prend toute la force du tampon
                const float k = (s_.antialias ? cov[i] : (cov[i] > 0 ? 1.0f : 0.0f)) * weight[i];
                if (k <= 0) continue;
                float* px = &out[i * 4];
                float b[3];
                blendRgb(s_.mode, px, fg, b);
                for (int c = 0; c < 3; ++c) px[c] += (b[c] - px[c]) * k;
            }
        break;
    }
    case RetouchKind::Smudge: {
        // Couleur portée centrée sur le tampon : déposée à l'intensité, puis reprise sous le tampon
        const int R = carryRadius_, side = 2 * R + 1;
        const int ccx = static_cast<int>(std::floor(cx)), ccy = static_cast<int>(std::floor(cy));
        if (carry_.empty()) {
            carry_.assign(static_cast<size_t>(side) * side * 4, 0.0f);
            for (int qy = 0; qy < side; ++qy)
                for (int qx = 0; qx < side; ++qx) {
                    float* c = &carry_[(static_cast<size_t>(qy) * side + qx) * 4];
                    if (s_.fingerPainting) {
                        const float a = s_.finger.a / 255.0f;
                        c[0] = s_.finger.r / 255.0f * a, c[1] = s_.finger.g / 255.0f * a, c[2] = s_.finger.b / 255.0f * a, c[3] = a;
                    } else {
                        float p[4];
                        readPx(layer_.pixels, std::clamp(ccx + qx - R, clip_.x, clip_.right() - 1), std::clamp(ccy + qy - R, clip_.y, clip_.bottom() - 1), p);
                        for (int k = 0; k < 3; ++k) c[k] = p[k] * p[3];
                        c[3] = p[3];
                    }
                }
        }
        for (int y = 0; y < bh; ++y)
            for (int x = 0; x < bw; ++x) {
                const float cv = cov[static_cast<size_t>(y) * bw + x];
                const int qx = box.x + x - ccx + R, qy = box.y + y - ccy + R;
                if (cv <= 0 || qx < 0 || qy < 0 || qx >= side || qy >= side) continue;
                const float* c = &carry_[(static_cast<size_t>(qy) * side + qx) * 4];
                float src[4] = {0, 0, 0, c[3]};
                for (int k = 0; k < 3; ++k) src[k] = c[3] > 1e-6f ? c[k] / c[3] : 0.0f;
                float* px = &out[(static_cast<size_t>(y) * bw + x) * 4];
                if (s_.mode == BlendMode::Normal) {
                    mixPremultiplied(px, src, cv * s_.strength);
                } else {
                    float sm[4];
                    std::memcpy(sm, px, sizeof sm);
                    mixPremultiplied(sm, src, s_.strength);
                    float bd[4];
                    backdrop(box.x + x, box.y + y, bd);
                    applyMode(sm, bd, s_.mode);
                    mixPremultiplied(px, sm, cv);
                }
            }
        // Reprise : la couleur portée garde « intensité » d'elle-même
        const float keep = s_.strength;
        for (int qy = 0; qy < side; ++qy) {
            const int y = ccy + qy - R;
            if (y < clip_.y || y >= clip_.bottom()) continue;
            for (int qx = 0; qx < side; ++qx) {
                const int x = ccx + qx - R;
                if (x < clip_.x || x >= clip_.right()) continue;
                float p[4];
                if (box.contains(x, y)) std::memcpy(p, &out[(static_cast<size_t>(y - box.y) * bw + (x - box.x)) * 4], sizeof p);
                else readPx(layer_.pixels, x, y, p);
                float* c = &carry_[(static_cast<size_t>(qy) * side + qx) * 4];
                for (int k = 0; k < 3; ++k) c[k] = c[k] * keep + p[k] * p[3] * (1 - keep);
                c[3] = c[3] * keep + p[3] * (1 - keep);
            }
        }
        break;
    }
    }

    // Mode des outils de netteté : fusion avec le pixel d'avant le trait
    if ((s_.kind == RetouchKind::Blur || s_.kind == RetouchKind::Sharpen) && s_.mode != BlendMode::Normal)
        for (int y = 0; y < bh; ++y)
            for (int x = 0; x < bw; ++x) {
                if (cov[static_cast<size_t>(y) * bw + x] <= 0) continue;
                float bd[4];
                backdrop(box.x + x, box.y + y, bd);
                applyMode(&out[(static_cast<size_t>(y) * bw + x) * 4], bd, s_.mode);
            }

    // Ecriture dans le calque (alpha d'origine gardé si les pixels transparents sont verrouillés)
    for (int y = 0; y < bh; ++y)
        for (int x = 0; x < bw; ++x) {
            if (cov[static_cast<size_t>(y) * bw + x] <= 0) continue;
            float* px = &out[(static_cast<size_t>(y) * bw + x) * 4];
            if (keepAlpha_) px[3] = at(box.x + x, box.y + y)[3];
            uint8_t q[4];
            toPremultiplied(px, q);
            const int lx = box.x + x - ox, ly = box.y + y - oy;
            const int tx = floorDiv(lx, kTile), ty = floorDiv(ly, kTile);
            const Rgba8 cur = layer_.pixels.pixel(lx, ly);
            if (cur.r == q[0] && cur.g == q[1] && cur.b == q[2] && cur.a == q[3]) continue;
            std::memcpy(layer_.pixels.writable(tx, ty).at(lx - tx * kTile, ly - ty * kTile), q, 4);
        }
    return box;
}

float gradedWeightForTest(float d, float tol)
{
    return gradedWeight(d, tol);
}

namespace {

float redEyeLuma(const float* p)
{
    return 0.2126f * p[0] + 0.7152f * p[1] + 0.0722f * p[2];
}

bool isRedEye(const float* p)
{
    const float r = p[0], g = p[1], b = p[2];
    if (r <= g + 0.15f || r <= b + 0.15f) return false;
    if (redEyeLuma(p) >= 0.92f) return false;
    return std::max({r, g, b}) - std::min({r, g, b}) >= 0.08f;
}

} // namespace

Rect redEye(Plane& layer, Rect clip, int cx, int cy, float pupilSize, float darken, const Mask& selection, bool keepClear, Rect box)
{
    const float radius = std::clamp(4 + 1.2f * std::clamp(pupilSize, 1.0f, 100.0f), 8.0f, 128.0f);
    const float amount = std::clamp(darken, 0.0f, 100.0f) / 100;
    constexpr float kSigma = 0.8f;
    const int halo = 1 + static_cast<int>(std::ceil(kSigma * 3)) + 1;
    const int ext = static_cast<int>(std::ceil(radius)) + halo;
    Rect area;
    if (!box.empty()) {
        constexpr int kMaxSide = 512;
        cx = box.x + box.w / 2;
        cy = box.y + box.h / 2;
        if (box.w > kMaxSide) box = {cx - kMaxSide / 2, box.y, kMaxSide, box.h};
        if (box.h > kMaxSide) box = {box.x, cy - kMaxSide / 2, box.w, kMaxSide};
        area = Rect{box.x - halo, box.y - halo, box.w + 2 * halo, box.h + 2 * halo}.intersected(clip);
    } else {
        area = Rect{cx - ext, cy - ext, 2 * ext + 1, 2 * ext + 1}.intersected(clip);
    }
    if (area.empty()) return {};
    const int w = area.w, h = area.h;
    const size_t n = static_cast<size_t>(w) * h;
    std::vector<float> px(n * 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const Rgba8 p = layer.pixelAt(area.x + x, area.y + y);
            const uint8_t q[4] = {p.r, p.g, p.b, p.a};
            toStraight(q, &px[(static_cast<size_t>(y) * w + x) * 4]);
        }
    const auto within = [&](int x, int y) {
        if (!box.empty()) return box.contains(area.x + x, area.y + y);
        return std::hypot(static_cast<float>(area.x + x - cx), static_cast<float>(area.y + y - cy)) <= radius;
    };
    // Pixels rouges dans le rayon, puis la zone reliée (voisins à 4) au plus proche du clic
    std::vector<uint8_t> hard(n, 0);
    long best = -1;
    size_t seed = 0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * w + x;
            if (!within(x, y) || !isRedEye(&px[i * 4])) continue;
            hard[i] = 1;
            const long dx = area.x + x - cx, dy = area.y + y - cy, d2 = dx * dx + dy * dy;
            if (best < 0 || d2 < best) {
                best = d2;
                seed = i;
            }
        }
    if (best < 0) return {};
    std::vector<uint8_t> keep(n, 0);
    std::vector<size_t> stack{seed};
    while (!stack.empty()) {
        const size_t i = stack.back();
        stack.pop_back();
        if (keep[i] || !hard[i]) continue;
        keep[i] = 1;
        const int x = static_cast<int>(i % w), y = static_cast<int>(i / w);
        if (x > 0) stack.push_back(i - 1);
        if (x + 1 < w) stack.push_back(i + 1);
        if (y > 0) stack.push_back(i - static_cast<size_t>(w));
        if (y + 1 < h) stack.push_back(i + static_cast<size_t>(w));
    }
    // Réduite d'un pixel (voisinage 3 × 3), puis flou gaussien de sigma 0,8 (bords répétés)
    std::vector<float> soft(n, 0.0f);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            bool on = true;
            for (int dy = -1; dy <= 1 && on; ++dy)
                for (int dx = -1; dx <= 1 && on; ++dx) {
                    const int xx = x + dx, yy = y + dy;
                    on = xx >= 0 && yy >= 0 && xx < w && yy < h && keep[static_cast<size_t>(yy) * w + xx];
                }
            soft[static_cast<size_t>(y) * w + x] = on ? 1.0f : 0.0f;
        }
    const int r = static_cast<int>(std::ceil(kSigma * 3));
    std::vector<float> k;
    float sum = 0;
    for (int i = -r; i <= r; ++i) {
        k.push_back(std::exp(-static_cast<float>(i * i) / (2 * kSigma * kSigma)));
        sum += k.back();
    }
    for (float& v : k) v /= sum;
    std::vector<float> tmp(n);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float a = 0;
            for (int i = -r; i <= r; ++i) a += soft[static_cast<size_t>(y) * w + std::clamp(x + i, 0, w - 1)] * k[static_cast<size_t>(i + r)];
            tmp[static_cast<size_t>(y) * w + x] = a;
        }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float a = 0;
            for (int i = -r; i <= r; ++i) a += tmp[static_cast<size_t>(std::clamp(y + i, 0, h - 1)) * w + x] * k[static_cast<size_t>(i + r)];
            soft[static_cast<size_t>(y) * w + x] = a;
        }
    // Rouge ramené vers la moyenne du vert et du bleu, puis l'ensemble assombri
    Rect changed;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * w + x;
            float* p = &px[i * 4];
            if (!within(x, y) || redEyeLuma(p) >= 0.92f) continue;
            if (keepClear && p[3] <= 0) continue;
            float t = std::clamp(soft[i], 0.0f, 1.0f) * amount;
            if (!selection.empty()) t *= selection.at(area.x + x, area.y + y) / 255.0f;
            if (t <= 1e-4f) continue;
            const float neut = (p[1] + p[2]) / 2;
            const float scale = 1 - 0.45f * t;
            const float o[4] = {(p[0] + (neut - p[0]) * t) * scale, p[1] * scale, p[2] * scale, p[3]};
            uint8_t q[4];
            toPremultiplied(o, q);
            const int lx = area.x + x - layer.x, ly = area.y + y - layer.y;
            const Rgba8 cur = layer.pixels.pixel(lx, ly);
            if (cur.r == q[0] && cur.g == q[1] && cur.b == q[2] && cur.a == q[3]) continue;
            const int tx = floorDiv(lx, kTile), ty = floorDiv(ly, kTile);
            std::memcpy(layer.pixels.writable(tx, ty).at(lx - tx * kTile, ly - ty * kTile), q, 4);
            changed = changed.united({area.x + x, area.y + y, 1, 1});
        }
    return changed;
}

} // namespace img

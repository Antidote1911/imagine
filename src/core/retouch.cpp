#include "retouch.h"

#include "parallel.h"
#include "retouchkernels.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <mutex>
#include <optional>
#include <limits>
#include <numbers>
#include <queue>
#include <utility>
#include <cmath>
#include <cstring>

namespace img {

// Une part de 0 à 1 ; une valeur qui n'est pas un nombre fini compte pour 0 (PhotoCraft)
static float share(float v) { return std::isfinite(v) ? std::clamp(v, 0.0f, 1.0f) : 0.0f; }

namespace retouch {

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

// Gomme d'arrière-plan et Remplacement de couleur (règles de PhotoCraft) : écart = plus forte hausse + plus forte baisse des composantes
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
        // Un pixel aussi fort que le pixel visité passe par une simple pile : dans un aplat, presque tous
        std::vector<size_t> stack;
        while (!heap.empty()) {
            const auto [top, first] = heap.top();
            heap.pop();
            if (done[first] || top < best[first]) continue;
            stack.push_back(first);
            while (!stack.empty()) {
                const size_t i = stack.back();
                stack.pop_back();
                if (std::exchange(done[i], uint8_t{1})) continue;
                const float level = best[i];
                const int x = static_cast<int>(i % bw), y = static_cast<int>(i / bw);
                const auto visit = [&](size_t j) {
                    if (done[j] || w[j] <= 0) return;
                    const float v = barrier ? std::min(level, w[j]) : 1.0f;
                    if (v <= best[j]) return;
                    best[j] = v;
                    if (v >= level) stack.push_back(j);
                    else heap.push({v, j});
                };
                if (x > 0) visit(i - 1);
                if (x + 1 < bw) visit(i + 1);
                if (y > 0) visit(i - static_cast<size_t>(bw));
                if (y + 1 < bh) visit(i + static_cast<size_t>(bw));
            }
        }
    }
    w = std::move(best);
}

void limitWeights(std::vector<float>& weight, std::vector<float>& reach, int bw, int bh, int sx, int sy, bool barrier)
{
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

namespace {

// Les écarts d'une couche jusqu'à cette hauteur sont du grain ou l'arrondi d'une rampe, pas une marche (mesuré par PhotoCraft)
constexpr float kGrain = 5.01f / 255;

float fullStrengthDistance(float tol) { return std::min(tol / 10, 8.0f / 255); }

// De combien la couleur change plus vite de from à son voisin to que de a à b, les deux pixels d'à côté : la plus forte hausse
// plus la plus forte baisse. Une rampe régulière donne 0, une marche au bord d'un aplat toute sa hauteur
float stepHeight(const float* a, const float* b, const float* from, const float* to)
{
    if (!a || a[3] <= 0 || b[3] <= 0) a = b = from; // un pixel absent ou transparent ne dit rien d'une rampe
    float rise = 0, drop = 0;
    for (int c = 0; c < 3; ++c) {
        const float before = b[c] - a[c], ahead = to[c] - from[c];
        const float extra = before * ahead > 0 ? std::max(std::abs(ahead) - std::abs(before), 0.0f) : std::abs(ahead);
        if (extra <= kGrain) continue;
        float& most = ahead > 0 ? rise : drop;
        most = std::max(most, extra);
    }
    return rise + drop;
}

} // namespace

float replaceStrength(float d, float tol)
{
    const float full = fullStrengthDistance(tol);
    if (d > tol) return 0;
    return d <= full ? 1.0f : std::max(1 - (d - full) / (tol - full), 0.0f);
}

void limitByEdges(std::vector<float>& weight, const std::vector<float>& px, int bw, int bh, int sx, int sy, float tol)
{
    const auto w = static_cast<size_t>(bw), h = static_cast<size_t>(bh), start = static_cast<size_t>(sy) * w + static_cast<size_t>(sx);
    const float range = tol - fullStrengthDistance(tol);
    std::vector<float> limited(weight.size(), 0.0f), left(weight.size(), 0.0f); // left : la force que chaque pixel transmet encore
    std::vector<uint8_t> done(weight.size(), 0);
    // La plus forte d'abord. Un pixel aussi fort que le pixel visité passe par une simple pile : dans un aplat, presque tous
    std::priority_queue<std::pair<float, size_t>> heap;
    std::vector<size_t> stack;
    if (weight[start] > 0) { // le pixel sous le pointeur n'est pas lui-même une barrière
        limited[start] = weight[start];
        left[start] = 1;
        heap.emplace(1.0f, start);
    }
    while (!heap.empty()) {
        stack.push_back(heap.top().second);
        heap.pop();
        while (!stack.empty()) {
            const size_t i = stack.back();
            stack.pop_back();
            if (std::exchange(done[i], uint8_t{1})) continue;
            const size_t x = i % w, y = i / w;
            // Le voisin à un pas : back pixels derrière i, ahead devant. La pente à comparer est celle des deux pixels d'avant, pour
            // compter les deux moitiés d'un contour adouci sur un pixel ; au bord du tampon, celle d'après le voisin
            const auto go = [&](size_t back, size_t ahead, size_t stride, bool forward) {
                if (ahead == 0) return;
                const auto at = [&](size_t n, bool on) { return on ? i + n * stride : i - n * stride; };
                const size_t j = at(1, forward);
                const float reached = std::min(left[i], weight[j]);
                if (reached <= 0) return;
                limited[j] = std::max(limited[j], reached); // la marche n'affaiblit que ce qui la suit
                if (done[j]) return;
                const float *a = nullptr, *b = nullptr;
                if (back >= 2) a = &px[at(2, !forward) * 4], b = &px[at(1, !forward) * 4];
                else if (ahead >= 2) a = &px[at(1, forward) * 4], b = &px[at(2, forward) * 4];
                const float step = stepHeight(a, b, &px[i * 4], &px[j * 4]);
                const float rest = step > 0 ? reached - step / range : reached;
                if (!(rest > left[j])) return;
                left[j] = rest;
                if (rest >= left[i]) stack.push_back(j);
                else heap.emplace(rest, j);
            };
            go(w - 1 - x, x, 1, false);
            go(x, w - 1 - x, 1, true);
            go(h - 1 - y, y, w, false);
            go(y, h - 1 - y, w, true);
        }
    }
    weight = std::move(limited);
}

void keepConnected(std::vector<float>& weight, int bw, int bh, int sx, int sy)
{
    std::vector<uint8_t> keep(weight.size(), 0);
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

void limitByWeakest(std::vector<float>& weight, int bw, int bh, int sx, int sy)
{
    const size_t start = static_cast<size_t>(sy) * static_cast<size_t>(bw) + static_cast<size_t>(sx);
    const float centre = weight[start];
    connectedWeights(weight, bw, bh, sx, sy, true);
    weight[start] = centre;
}

std::vector<uint8_t> nearSideOfEdges(const std::vector<float>& reach, const std::vector<float>& colors, const std::vector<float>& alpha, int nc, int bw,
                                     int bh, int sx, int sy)
{
    std::vector<uint8_t> near(reach.size(), 0);
    const auto dist = [&](size_t i, size_t j) {
        float up = 0, down = 0;
        for (int c = 0; c < nc; ++c) {
            const float d = colors[i * nc + c] - colors[j * nc + c];
            up = std::max(up, d);
            down = std::max(down, -d);
        }
        return up + down;
    };
    // Écart d'un pixel à la moyenne de ses voisins à 4 retenus (poids et alpha non nuls)
    const auto laplacian = [&](size_t j) {
        const int x = static_cast<int>(j % bw), y = static_cast<int>(j / bw);
        float mean[5] = {};
        int n = 0;
        for (const auto& [nx, ny] : {std::pair{x - 1, y}, std::pair{x + 1, y}, std::pair{x, y - 1}, std::pair{x, y + 1}}) {
            if (nx < 0 || ny < 0 || nx >= bw || ny >= bh) continue;
            const size_t k = static_cast<size_t>(ny) * bw + nx;
            if (reach[k] <= 0 || alpha[k] <= 0) continue;
            for (int c = 0; c < nc; ++c) mean[c] += colors[k * nc + c];
            ++n;
        }
        if (!n) return 0.0f;
        float up = 0, down = 0;
        for (int c = 0; c < nc; ++c) {
            const float d = colors[j * nc + c] - mean[c] / static_cast<float>(n);
            up = std::max(up, d);
            down = std::max(down, -d);
        }
        return up + down;
    };
    const size_t si = static_cast<size_t>(sy) * bw + sx;
    if (reach[si] <= 0) return near;
    constexpr float kMinJump = 4.0f / 255;
    std::vector<size_t> stack{si};
    near[si] = 1;
    while (!stack.empty()) {
        const size_t i = stack.back();
        stack.pop_back();
        const int x = static_cast<int>(i % bw), y = static_cast<int>(i / bw);
        const auto step = [&](int nx, int ny, int bx, int by) {
            if (nx < 0 || ny < 0 || nx >= bw || ny >= bh) return;
            const size_t j = static_cast<size_t>(ny) * bw + nx;
            if (near[j] || reach[j] <= 0 || alpha[j] <= 0) return;
            const float jump = dist(i, j);
            float behind = 0;
            if (bx >= 0 && by >= 0 && bx < bw && by < bh) {
                const size_t b = static_cast<size_t>(by) * bw + bx;
                if (alpha[b] > 0) behind = dist(b, i);
            }
            if (jump > kMinJump && jump > behind * 1.5f + kMinJump) return; // marche depuis un aplat
            if (jump > 0 && jump < 20.0f / 255 && laplacian(j) > 6.0f / 255) return; // bruit ; la même couleur n'en est pas (PhotoCraft #33559)
            near[j] = 1;
            stack.push_back(j);
        };
        step(x - 1, y, x + 1, y);
        step(x + 1, y, x - 1, y);
        step(x, y - 1, x, y + 1);
        step(x, y + 1, x, y - 1);
    }
    return near;
}

} // namespace retouch

using namespace retouch;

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

// Un tampon de Densité + sans « Protéger les tons » : les mesures à 50 et 100 % d'exposition, à un niveau près (PhotoCraft #12659).
// Une lumière au-delà du blanc (32 bits) reste dans les tons foncés et moyens, et s'assombrit dans les tons clairs
static float burnCurve(float v, float e, ToneRange range)
{
    v = std::max(v, 0.0f);
    const float b = 0.392f * std::clamp(e, 0.0f, 1.0f), belowWhite = 1 - std::min(v, 1.0f);
    switch (range) {
    case ToneRange::Shadows: return std::max(v - belowWhite * b / (2 - b), 0.0f);
    case ToneRange::Midtones: return v - b * v * belowWhite;
    case ToneRange::Highlights: return v * (1 - b / 2);
    }
    return v;
}

float dodgeCurve(float v, float e, ToneRange range)
{
    v = std::max(v, 0.0f);
    if (v >= 1) return v;
    const float d = 0.392f * std::clamp(e, 0.0f, 1.0f);
    float out = v;
    switch (range) {
    case ToneRange::Shadows: out = v + d / 2 * (1 - v); break; // la seule qui éclaircit le noir
    case ToneRange::Midtones: out = v + 0.612f * d * std::pow(v, 0.42f) * std::pow(1 - v, 1.12f); break;
    case ToneRange::Highlights: out = v / (1 - d / 2); break;
    }
    return std::min(out, 1.0f);
}

void retouch::boundHeldDodge(float now[3], const float start[3])
{
    float full[3] = {start[0], start[1], start[2]};
    dodgeBurn(full, 1, ToneRange::Highlights, false, true);
    for (int c = 0; c < 3; ++c) now[c] = std::clamp(now[c], std::min(start[c], full[c]), std::max(start[c], full[c] < start[c] ? full[c] : 1.0f));
}

std::optional<float> altSwapToneCurve(float v, float e, ToneRange range, bool burn)
{
    v = std::clamp(v, 0.0f, 1.0f);
    float out;
    if (burn && range == ToneRange::Midtones) out = v - e * v * (1 - v);
    else if (burn && range == ToneRange::Shadows) out = 1 - (1 - v) / (1 - e / 2);
    else if (burn) return std::nullopt;
    else if (range == ToneRange::Shadows) out = v + e / 2 * (1 - v);
    else if (range == ToneRange::Midtones) out = v + 0.596f * e * std::pow(v, 0.4f) * std::pow(1 - v, 1.09f);
    else out = v / (1 - e / 2);
    return std::clamp(out, 0.0f, 1.0f);
}

// Densité + avec « Protéger les tons » : un tampon à 50 et 100 % d'exposition, à un niveau près (PhotoCraft #12663). Le noir reste
// noir, et le blanc ne bouge que dans les tons clairs
static float burnProtectedCurve(float v, float e, ToneRange range)
{
    if (v <= 0) return v;
    const float u = std::min(v, 1.0f);
    const auto smooth = [u](float lo, float hi) {
        const float t = std::clamp((u - lo) / (hi - lo), 0.0f, 1.0f);
        return t * t * (3 - 2 * t);
    };
    const float share = range == ToneRange::Shadows    ? 0.926f * std::pow(1 - std::pow(u, 1.709f), 4.684f)
                        : range == ToneRange::Midtones ? 0.73f * std::pow(1 - u, 1.276f) * smooth(-0.075f, 0.637f)
                                                       : 0.196f * smooth(0.09f, 0.7f);
    return v - std::clamp(e, 0.0f, 1.0f) * v * share;
}

// Densité − de même (PhotoCraft #12680) ; les tons clairs peuvent dépasser le blanc
static float dodgeProtectedCurve(float v, float e, ToneRange range)
{
    if (v <= 0) return v;
    const float u = std::min(v, 1.0f);
    float share = 0;
    switch (range) {
    case ToneRange::Shadows: share = 0.459f * std::pow(1 - std::pow(u, 1.747f), 4.8f); break;
    case ToneRange::Midtones: {
        const float t = std::clamp((u + 0.065f) / 0.684f, 0.0f, 1.0f);
        share = 0.709f * std::pow(1 - u, 1.249f) * t * t * (3 - 2 * t);
        break;
    }
    case ToneRange::Highlights: {
        static const float half = std::pow(0.402f, 4.916f);
        const float k = std::pow(u, 4.916f);
        share = 0.511f * k / (k + half);
        break;
    }
    }
    return v + std::clamp(e, 0.0f, 1.0f) * v * share;
}

void dodgeBurn(float c[3], float e, ToneRange range, bool burn, bool protectTones, bool byLuma)
{
    if (e <= 0) return;
    if (protectTones && !byLuma) {
        // La plus grande et la plus petite des couches suivent la courbe ; celle du milieu garde sa place entre elles. Une
        // couleur poussée au-delà du blanc est ramenée en entier, ce qui assombrit les deux autres
        const auto curve = burn ? burnProtectedCurve : dodgeProtectedCurve;
        const auto [lo, hi] = std::minmax({c[0], c[1], c[2]});
        const float newLo = curve(lo, e, range), newHi = curve(hi, e, range), scale = hi > lo ? (newHi - newLo) / (hi - lo) : 0;
        const float white = burn ? 1 : std::max(newHi, 1.0f);
        for (int k = 0; k < 3; ++k) c[k] = (newLo + (c[k] - lo) * scale) / white;
        return;
    }
    if (!protectTones) {
        for (int k = 0; k < 3; ++k) c[k] = burn ? burnCurve(c[k], e, range) : toneCurve(c[k], e, range, false);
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

float singleChannelTone(float v, float e, ToneRange range, bool burn)
{
    if (burn || range == ToneRange::Midtones) return v + (singleChannelMidtones(v, burn) - v) * (e / 0.5f);
    if (!(v >= 0 && v < 1)) return v;
    return std::min(range == ToneRange::Shadows ? v + 0.268f * e * std::pow(1 - v, 1.28f) : v / (1 - 0.155f * e), 1.0f);
}

GreyTone greyTone(const RetouchSettings& s, bool grey, SampleType sample)
{
    if (!s.protectTones) return GreyTone::None;
    const bool u8 = sample == SampleType::U8, measured = grey && u8 && (s.toneTarget == ToneTarget::Pixels || s.toneTarget == ToneTarget::LayerMask);
    if (measured && s.kind == RetouchKind::Dodge) return GreyTone::Any; // PhotoCraft #33510
    if (s.range != ToneRange::Midtones) return GreyTone::None;
    if (measured)
        return std::abs(s.exposure - 0.5f) < 1e-4f ? GreyTone::Half : GreyTone::None;
    const bool any = s.toneTarget == ToneTarget::Alpha ? grey && u8 : s.toneTarget == ToneTarget::OneChannel ? !grey && u8 : s.toneTarget == ToneTarget::Pixels && grey && sample == SampleType::U16;
    return any ? GreyTone::Any : GreyTone::None;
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
    : layer_(layer), base_(layer.pixels), b_(brush), s_(settings), clip_(clip), selection_(std::move(selection)), keepAlpha_(keepAlpha), exact_(layer.pixels.color())
{
    if (b_.texture.enabled && b_.texture.eachTip) {
        const BrushTexture& t = b_.texture;
        texture_ = std::make_shared<const TextureImage>(t.pattern, t.scale, t.brightness, t.contrast, t.invert);
        if (texture_->empty()) texture_.reset();
    }
    if (b_.shapeDynamics.enabled || b_.scattering.enabled || texture_ || (s_.kind == RetouchKind::Sponge && b_.transfer.enabled))
        dynamics_ = std::make_unique<BrushStroke>(layer, b_, Rgba8{}, false, clip);
    if (s_.kind == RetouchKind::ColorReplace) {
        BrushSettings plain = b_;
        plain.smoothing.enabled = false; // l'outil n'a pas de Lissage du trait
        // Chaque empreinte n'a été mesurée qu'à pleine force ; un trait entier l'a été aussi plus faible ou aplati
        wetMeasured_ = plain.roundness >= 1 && plain.opacity >= 1 && plain.flow >= 1 && measuredWetEdges(plain, false);
    }
    carryRadius_ = static_cast<int>(std::ceil(std::max(b_.size / 2, TipProfile(b_.size / 2, b_.hardness).reach))) + 2;
}

float RetouchStroke::radiusFor(float pressure) const { return std::max(0.5f, b_.size * 0.5f * (b_.pressureSize ? pressure : 1.0f)); }
float RetouchStroke::stepFor(float pressure) const
{
    return dynamics_ ? dynamics_->stepFor(pressure) : std::max(onePixelTip(b_) ? 1.0f : 0.5f, 2 * radiusFor(pressure) * b_.spacing);
}

// Gomme d'arrière-plan, pression la plus légère : un trait dont aucune pointe n'atteint un demi-pixel n'efface rien ;
// la première pointe assez large rejoue les points en attente (PhotoCraft, background_eraser_stroke)
bool RetouchStroke::tooThin(float x, float y, float pressure, Rect& replayed)
{
    if (!held_) return false;
    if (b_.size * (b_.pressureSize ? pressure : 1.0f) < 0.5f) {
        thin_.push_back({x, y, pressure});
        return true;
    }
    held_ = false;
    for (size_t i = 0; i < thin_.size(); ++i) replayed = replayed.united(i == 0 ? begin(thin_[i][0], thin_[i][1], thin_[i][2], {.pen = true}) : lineTo(thin_[i][0], thin_[i][1], thin_[i][2], {.pen = true}));
    thin_.clear();
    return false;
}

Rect RetouchStroke::begin(float x, float y, float pressure, PenPose pen)
{
    applyPose(b_, pressure, pen);
    penFrom_ = pen;
    if (dynamics_) dynamics_->setPen(pen);
    const bool held = s_.kind == RetouchKind::BackgroundErase && b_.size * (b_.pressureSize ? pressure : 1.0f) < 0.5f && first_ && thin_.empty() && !held_;
    if (held) {
        held_ = true;
        thin_.push_back({x, y, pressure});
        return {};
    }
    x_ = x;
    y_ = y;
    p_ = pressure;
    next_ = s_.kind == RetouchKind::BackgroundErase && s_.limits == ReplaceLimits::Contiguous ? std::max(1.0f, b_.size * (b_.pressureSize ? pressure : 1.0f)) * b_.spacing
                                                                                             : stepFor(pressure);
    Rect dirty = dab(x, y, pressure);
    if ((s_.kind == RetouchKind::Dodge || s_.kind == RetouchKind::Burn) && b_.buildUp) dirty = dirty.united(dab(x, y, pressure));
    return dirty;
}

// Gomme d'arrière-plan, limites « Contigu » : les tampons restent sur la grille de l'espacement, mais un tampon trop
// près du précédent (moins d'une demi-pointe) est sauté (PhotoCraft, BackgroundEraserSpacing)
Rect RetouchStroke::eraserLine(float dx, float dy, float dist, float pressure)
{
    Rect dirty;
    double pos = next_;
    const double end = dist + std::max(static_cast<double>(dist) * 1e-6, 1e-5);
    while (pos <= end) {
        const float t = static_cast<float>(std::min(pos / dist, 1.0)), p = p_ + (pressure - p_) * t;
        if (dynamics_) dynamics_->setPen(penFrom_.toward(penTo_, t));
        const float x = x_ + dx * t, y = y_ + dy * t;
        if (std::hypot(x - lastX_, y - lastY_) * (1 + 1e-5f) >= lastRadius_) dirty = dirty.united(dab(x, y, p));
        pos += std::max(1e-4, static_cast<double>(std::max(1.0f, b_.size * (b_.pressureSize ? p : 1.0f))) * std::max(b_.spacing, 0.01f));
    }
    next_ = static_cast<float>(pos - dist);
    return dirty;
}

Rect RetouchStroke::lineTo(float x, float y, float pressure, PenPose pen)
{
    applyPose(b_, pressure, pen);
    penTo_ = pen;
    Rect dirty;
    if (tooThin(x, y, pressure, dirty)) return {};
    const float dx = x - x_, dy = y - y_, dist = std::hypot(dx, dy);
    if (dist > 0 && dynamics_) dynamics_->setDirection(dx, dy);
    if (dist > 0 && s_.kind == RetouchKind::BackgroundErase && s_.limits == ReplaceLimits::Contiguous) {
        dirty = dirty.united(eraserLine(dx, dy, dist, pressure));
    } else if (dist > 0 && s_.kind == RetouchKind::Smudge && !b_.spacingEnabled && speed_.segment(pen.ms, dist, [&](float t) {
                   if (dynamics_) dynamics_->setPen(penFrom_.toward(penTo_, t));
                   dirty = dirty.united(dab(x_ + dx * t, y_ + dy * t, p_ + (pressure - p_) * t));
               })) { // le Doigt suit le temps comme le Pinceau (PhotoCraft #23527)
    } else if (dist > 0) {
        constexpr float kEndSlack = 1.0f / 256; // l'espacement cumulé et l'aller-retour par l'écran décalent le bout d'autant
        const bool openEnd = s_.kind == RetouchKind::ColorReplace;
        if (due_ && std::hypot(x - due_->x, y - due_->y) > kEndSlack) dirty = dirty.united(releaseHeld(dx, dy));
        float pos = next_;
        while (pos <= dist) {
            const float t = pos / dist, p = p_ + (pressure - p_) * t;
            // Un pointeur qui tremble autour du tampon retenu peut parcourir tout un espacement
            dirty = dirty.united(releaseHeld(dx, dy));
            if (openEnd && pos > dist - kEndSlack) {
                due_ = Held{x_ + dx * t, y_ + dy * t, p, dx, dy, penFrom_.toward(penTo_, t)};
                pos += stepFor(p);
                break;
            }
            if (dynamics_) dynamics_->setPen(penFrom_.toward(penTo_, t));
            dirty = dirty.united(dab(x_ + dx * t, y_ + dy * t, p));
            pos += stepFor(p);
        }
        next_ = pos - dist;
    } else speed_.segment(pen.ms, 0, [](float) {});
    x_ = x;
    y_ = y;
    p_ = pressure;
    penFrom_ = penTo_;
    if (dynamics_) dynamics_->setPen(penFrom_);
    return dirty;
}

// Contigu et Rechercher les contours partent du pixel sous le pointeur : hors de la sélection, le tampon ne remplace rien. La
// sélection ne coupe pas la zone reliée (PhotoCraft #33306)
bool RetouchStroke::outsideSelection(int x, int y) const
{
    return s_.limits != ReplaceLimits::Discontiguous && !selection_.empty() && selection_.at(x, y) == 0;
}

// Pose le tampon retenu ; (dx, dy) : la direction du segment en cours, rendue après lui
Rect RetouchStroke::releaseHeld(float dx, float dy)
{
    const std::optional<Held> held = std::exchange(due_, std::nullopt);
    if (!held) return {};
    if (dynamics_) {
        dynamics_->setPen(held->pen);
        dynamics_->setDirection(held->dx, held->dy);
    }
    const Rect dirty = dab(held->x, held->y, held->pressure);
    if (dynamics_) dynamics_->setDirection(dx, dy);
    return dirty;
}

Rect RetouchStroke::advanceTime(double ms)
{
    const double dt = ms - time_, iv = 1000.0 / std::max(0.1, static_cast<double>(b_.buildUpRate));
    time_ = std::max(time_, ms);
    if ((s_.kind != RetouchKind::Dodge && s_.kind != RetouchKind::Burn) || !b_.buildUp || !(dt > 0) || !std::isfinite(dt)) return {};
    if (dt > iv * 512) {
        // Une longue attente ne rejoue pas tout son retard
        timeAcc_ = 0;
        return dab(x_, y_, p_, true);
    }
    Rect dirty;
    for (timeAcc_ += dt; timeAcc_ >= iv; timeAcc_ -= iv) dirty = dirty.united(dab(x_, y_, p_, true));
    return dirty;
}

Rect RetouchStroke::dab(float cx, float cy, float pressure, bool timed)
{
    if (dynamics_) {
        Rect dirty;
        for (const auto& d : dynamics_->nextDabs(cx, cy, pressure)) dirty = dirty.united(stamp(d, pressure, timed));
        return dirty;
    }
    const float angle = b_.angle * std::numbers::pi_v<float> / 180 * (!b_.tip && b_.flipX != b_.flipY ? -1.0f : 1.0f);
    const float flow = std::clamp(b_.flow * (b_.pressureFlow ? pressure : 1.0f), 0.0f, 1.0f);
    BrushStroke::Dab d{cx, cy, radiusFor(pressure), angle, std::clamp(b_.roundness, 0.01f, 1.0f), flow};
    d.flipX = b_.flipX;
    d.flipY = b_.flipY;
    return stamp(d, pressure, timed);
}

// Tous les tampons d’un même centre partagent la dose du pas. Une variation de taille ou d’angle
// peut agrandir leur emprise sans que les pixels déjà couverts reçoivent une deuxième dose.
void RetouchStroke::prepareDetail(Rect box, float moved, float radius)
{
    if (first_ || moved > 0) {
        detailShare_ = first_ ? 1.f : std::min(1.f, moved / (2 * radius * kProtectSpacing));
        detailBox_ = box;
        detailCoverage_.assign(static_cast<size_t>(box.w) * box.h, 0.f);
        return;
    }
    const Rect all = detailBox_.united(box);
    if (all == detailBox_) return;
    std::vector<float> enlarged(static_cast<size_t>(all.w) * all.h);
    for (int y = 0; y < detailBox_.h; ++y)
        std::copy_n(detailCoverage_.data() + static_cast<size_t>(y) * detailBox_.w, detailBox_.w,
                    enlarged.data() + static_cast<size_t>(y + detailBox_.y - all.y) * all.w + (detailBox_.x - all.x));
    detailCoverage_.swap(enlarged);
    detailBox_ = all;
}

Rect RetouchStroke::stamp(const BrushStroke::Dab& tipDab, float pressure, bool timed)
{
    const float cx = tipDab.x, cy = tipDab.y, r = tipDab.radius, tipAngle = tipDab.angle;
    RoundTip tip(cx, cy, r, b_.hardness, tipAngle, tipDab.roundness, false, tipDab.projection);
    if (!tipDab.tall && onePixelTip(b_)) tip.makeSquare();
    std::optional<SampledTip> bitmap;
    if (b_.tip) bitmap.emplace(*b_.tip, cx, cy, r, tipDab.roundness, TipFrame(tipAngle, tipDab.flipX, tipDab.flipY, tipDab.projection), false);
    const Rect box = (bitmap ? bitmap->box() : tip.box()).intersected(clip_);
    const auto tipAt = [&](int x, int y) {
        const float a = bitmap ? bitmap->at(x, y) : tip.at(x, y);
        return texture_ ? textureCombine(b_.texture.mode, a, texture_->at(x, y), tipDab.depth, bitmap || b_.hardness >= 1) : a;
    };
    Plane& from = seen_ ? *seen_ : layer_; // ce que les tampons lisent
    lastRadius_ = r;
    const bool firstDab = first_;
    const bool protect = s_.kind == RetouchKind::Sharpen && s_.protectDetail;
    if (protect) prepareDetail(box, std::hypot(cx - lastX_, cy - lastY_), r);
    const bool repeat = !firstDab && !timed && cx == lastX_ && cy == lastY_;
    first_ = false;
    const float fromX = std::exchange(lastX_, cx), fromY = std::exchange(lastY_, cy);
    if (box.empty()) {
        lastBox_ = {};
        return {};
    }
    const int ox = layer_.x, oy = layer_.y;
    const auto readPx = [&](const TileBuffer& t, int x, int y, float* o) {
        const Rgba8 p = t.pixel(x - from.x, y - from.y);
        const uint8_t q[4] = {p.r, p.g, p.b, p.a};
        toStraight(q, o);
    };

    // Couverture de la forme (et du flux pour l'Eponge), dosée par la sélection
    const float flow = s_.kind == RetouchKind::Sponge ? tipDab.flow : 1.0f;
    const int bw = box.w, bh = box.h;
    const size_t count = static_cast<size_t>(bw) * bh;
    // Un grand tampon se calcule sur plusieurs cœurs, ligne par ligne : aucune ne dépend d'une autre
    const auto rows = [&](auto fn) { parallelRows(bh, count, fn); };
    std::vector<float>& cov = dabCoverage_; // gardés d'un tampon au suivant : la mémoire d'un grand tampon coûte autant que son calcul
    cov.resize(count);
    // Remplacement de couleur sans Lissage : la force du tampon une fois le bord de la pointe rendu plein, où la Texture de
    // chaque pointe, les Bords humides et la sélection comptent encore
    const bool tones = s_.kind == RetouchKind::Dodge || s_.kind == RetouchKind::Burn;
    const bool replace = s_.kind == RetouchKind::ColorReplace, wet = replace && b_.wetEdges;
    std::vector<float> mods(replace && !s_.antialias ? cov.size() : 0, 0.0f);
    underTip_.assign(replace && s_.limits != ReplaceLimits::Discontiguous && !selection_.empty() ? count : 0, 0);
    const auto coverRow = [&](int y, int from, int to) { // vrai si elle n'est pas nulle
        bool any = false;
        std::fill_n(&cov[static_cast<size_t>(y) * bw + from], to - from, 0.0f);
        for (int x = from; x < to; ++x) {
            float a = tipAt(box.x + x, box.y + y);
            if (a <= 0) continue;
            if (!underTip_.empty()) underTip_[static_cast<size_t>(y) * bw + x] = 1;
            const float rn = !wet ? 0.0f : bitmap ? 1 - bitmap->at(box.x + x, box.y + y) : tip.depth(box.x + x, box.y + y);
            if (!mods.empty()) {
                float full = texture_ ? textureCombine(b_.texture.mode, 1, texture_->at(box.x + x, box.y + y), tipDab.depth, bitmap || b_.hardness >= 1) : 1.0f;
                // Sous la moitié, la courbe mesurée suivrait le bord de la pointe, ici plein : elle reste au plus fort de l'anneau
                if (wet) full = wetCoverage(wetMeasured_ ? std::clamp(a, 0.5f, 1.0f) : full, rn, wetMeasured_);
                mods[static_cast<size_t>(y) * bw + x] = full * (selection_.empty() ? 1.0f : selection_.at(box.x + x, box.y + y) / 255.0f);
            }
            if (wet) a = wetCoverage(a, rn, wetMeasured_);
            if (!selection_.empty()) {
                const uint8_t sel = selection_.at(box.x + x, box.y + y);
                a *= seen_ || tones ? static_cast<float>(sel > 0) : sel / 255.0f; // sur l'image visible et pour Densité, elle dose le dépôt final
            }
            a *= flow;
            if (protect) {
                float& done = detailCoverage_[static_cast<size_t>(box.y + y - detailBox_.y) * detailBox_.w + (box.x + x - detailBox_.x)];
                const float fresh = std::max(0.f, a - done);
                done = std::max(done, a);
                a = fresh;
            }
            cov[static_cast<size_t>(y) * bw + x] = a;
            any = any || a > 0;
        }
        return any;
    };
    if (exact_ && s_.kind == RetouchKind::Blur && !seen_)
        return blurExact(box, cov, [&](Rect part) {
            bool any = false;
            for (int y = part.y - box.y; y < part.bottom() - box.y; ++y) any |= coverRow(y, part.x - box.x, part.right() - box.x);
            return any;
        });
    std::atomic<bool> covered = false;
    rows([&](int y) {
        if (coverRow(y, 0, bw)) covered = true;
    });
    if (!covered) return {};
    if (exact_) return dabExact(box, cov, mods, {cx, cy, pressure, firstDab, timed, repeat});
    // Seulement ce que PhotoCraft a mesuré (smudge_decay_bounds) : les autres cas gardent l'ancien étalement
    const bool plainTip = !dynamics_ && !texture_ && !bitmap && !b_.pressureSize && !b_.pressureOpacity && b_.roundness >= 1 && b_.angle == 0 && !b_.square &&
                          !b_.aliased && b_.opacity >= 1 && b_.flow >= 1 && !b_.noise && !b_.wetEdges && !b_.buildUp && !b_.transfer.enabled &&
                          !b_.colorDynamics.enabled && !b_.dualBrush.enabled && !b_.pose.enabled && !onePixelTip(b_);
    if (s_.kind == RetouchKind::Smudge && !seen_ && plainTip && !s_.singleChannel && !s_.someChannels && s_.mode == BlendMode::Normal && s_.strength > 0 &&
        s_.strength < 1) {
        if (!selection_.empty()) rows([&](int y) { // la pointe seule : la sélection dose à sa place chaque pixel touché
            for (int x = 0; x < bw; ++x) cov[static_cast<size_t>(y) * bw + x] = tipAt(box.x + x, box.y + y);
        });
        const Rect before = std::exchange(lastBox_, box);
        if (const auto done = smudgeAlong(before.empty() ? box : before.united(box), cov, firstDab ? cx : fromX, firstDab ? cy : fromY, r, firstDab)) return *done;
        if (!selection_.empty()) rows([&](int y) { coverRow(y, 0, bw); });
    }

    // Pixels de travail : le tampon et ses voisins (bords du document répétés)
    int halo = 0;
    if (s_.kind == RetouchKind::Blur) halo = 1;
    if (s_.kind == RetouchKind::Sharpen) halo = s_.protectDetail ? static_cast<int>(std::ceil(kProtectSigma * 3)) + 1 : 1;
    if (s_.kind == RetouchKind::Smudge) halo = std::max(0, carryRadius_ - static_cast<int>(r) - 1);
    const Rect area = Rect{box.x - halo, box.y - halo, box.w + 2 * halo, box.h + 2 * halo}.intersected(clip_);
    const int aw = area.w, ah = area.h;
    std::vector<float>& work = working_;
    if (work.size() < static_cast<size_t>(aw) * ah * 4) work.resize(static_cast<size_t>(aw) * ah * 4);
    parallelRows(ah, static_cast<size_t>(aw) * ah, [&](int y) {
        std::vector<uint8_t> line(static_cast<size_t>(aw) * 4);
        from.pixels.readRect({area.x - from.x, area.y + y - from.y, aw, 1}, line.data(), static_cast<std::ptrdiff_t>(line.size()));
        for (int x = 0; x < aw; ++x) toStraight(&line[static_cast<size_t>(x) * 4], &work[(static_cast<size_t>(y) * aw + x) * 4]);
    });
    const auto at = [&](int x, int y) -> float* {
        x = std::clamp(x, area.x, area.right() - 1);
        y = std::clamp(y, area.y, area.bottom() - 1);
        return &work[(static_cast<size_t>(y - area.y) * aw + (x - area.x)) * 4];
    };
    std::vector<float>& out = result_;
    if (out.size() < count * 4) out.resize(count * 4);
    rows([&](int y) { std::memcpy(&out[static_cast<size_t>(y) * bw * 4], at(box.x, box.y + y), static_cast<size_t>(bw) * 4 * sizeof(float)); });
    const auto backdrop = [&](int x, int y, float* o) { readPx(base_, x, y, o); };

    switch (s_.kind) {
    case RetouchKind::Dodge:
    case RetouchKind::Burn: {
        const bool burn = s_.kind == RetouchKind::Burn, ownCurve = !s_.altSwap || s_.protectTones || s_.singleChannel;
        // Alt depuis l'autre outil : ses propres courbes, là où elles sont mesurées
        const auto swaps = [&](float e) { return !ownCurve && e > 0 && altSwapToneCurve(0.5f, e, s_.range, burn); };
        const bool swapped = swaps(s_.exposure), swappedLimit = swapped && swaps(1);
        const GreyTone grey = greyTone(s_, s_.singleChannel, SampleType::U8);
        const bool byLuma = s_.singleChannel || (s_.someChannels && !burn);
        const auto curve = [&](float* t, float e, bool swap) {
            if (swap)
                for (int c = 0; c < 3; ++c) t[c] = altSwapToneCurve(t[c], e, s_.range, burn).value_or(t[c]);
            else if (!burn && !s_.protectTones && !s_.singleChannel)
                for (int c = 0; c < 3; ++c) t[c] = dodgeCurve(t[c], e, s_.range);
            else dodgeBurn(t, e, s_.range, burn, s_.protectTones, byLuma);
        };
        const auto toned = [&](float* t) {
            if (grey == GreyTone::None) return curve(t, s_.exposure, swapped);
            for (int c = 0; c < 3; ++c) t[c] = singleChannelTone(t[c], s_.exposure, s_.range, burn);
        };
        const auto limit = [&](float* t) {
            if (grey != GreyTone::Any) return curve(t, 1, swappedLimit);
            for (int c = 0; c < 3; ++c) t[c] = singleChannelTone(t[c], 1, s_.range, burn);
        };
        const bool bounded = !burn && s_.range == ToneRange::Highlights && s_.protectTones && !byLuma;
        const retouch::ToneDab how{.repeat = repeat, .pastLimit = timed && !burn, .least = s_.protectTones && !burn && grey == GreyTone::None ? s_.exposure : 0};
        const retouch::StrokeCells cells(tones_, box.translated(-ox, -oy));
        rows([&](int y) {
            for (int x = 0; x < bw; ++x) {
                const float k = cov[static_cast<size_t>(y) * bw + x];
                if (k <= 0) continue;
                float* px = &out[(static_cast<size_t>(y) * bw + x) * 4];
                float o[3] = {px[0], px[1], px[2]};
                if (s_.ink)
                    for (float& v : o) v = 1 - v;
                retouch::TonePixel& p = cells.at(box.x + x - ox, box.y + y - oy);
                const auto held = [&](float* now) {
                    if (!bounded) return;
                    float was[4];
                    backdrop(box.x + x, box.y + y, was);
                    retouch::boundHeldDodge(now, was);
                };
                if (!retouch::buildUpTone(p, o, k, how, toned, limit, [](float*) { return false; }, held)) continue;
                for (int c = 0; c < 3; ++c) px[c] = s_.ink ? 1 - p.now[c] : p.now[c];
                if (const uint8_t sel = selection_.empty() ? 255 : selection_.at(box.x + x, box.y + y); sel < 255) {
                    float was[4];
                    backdrop(box.x + x, box.y + y, was);
                    for (int c = 0; c < 3; ++c) px[c] = was[c] + (px[c] - was[c]) * (sel / 255.0f);
                }
            }
        });
        break;
    }
    case RetouchKind::Sponge: {
        // Masque : réponse mesurée sur un gris ; le premier tampon s'applique en entier, les suivants pour leur
        // part d'un passage, quel que soit l'espacement
        const bool grey = s_.singleChannel && s_.vibrance && std::abs(b_.flow - 0.5f) < 1e-4f;
        rows([&](int y) {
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
        });
        break;
    }
    case RetouchKind::Blur:
        // Flou binomial 3 x 3 en prémultiplié, chaque tampon appliqué en entier au résultat du précédent
        rows([&](int y) {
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
                if (s_.mode == BlendMode::Normal) {
                    mixPremultiplied(px, blurred, k);
                    continue;
                }
                // Mode : la couleur floutée se combine au pixel courant comme une couleur de peinture ; l'alpha se
                // floute comme en Normal (PhotoCraft, blur_mode_pixel)
                float b[3] = {blurred[0], blurred[1], blurred[2]};
                if (px[3] > 0 && s_.mode == BlendMode::Darken) {
                    for (int c = 0; c < 3; ++c) b[c] = std::min(px[c], blurred[c]);
                } else if (px[3] > 0 && s_.mode == BlendMode::Lighten) {
                    for (int c = 0; c < 3; ++c) b[c] = std::max(px[c], blurred[c]);
                } else if (px[3] > 0) {
                    blendRgb(s_.mode, px, blurred, b);
                }
                const float da = px[3], sa = blurred[3], oa = da * (1 - k) + sa * k;
                bool same = true;
                for (int c = 0; c < 3; ++c) {
                    b[c] = b[c] * da + blurred[c] * (1 - da);
                    same = same && std::abs(b[c] - px[c]) <= 0.5f / 255; // blendRgb arrondit à 8 bits
                }
                for (int c = 0; c < 3 && !same; ++c) px[c] = oa > 0 ? (px[c] * da * (1 - k) + b[c] * sa * k) / oa : px[c] * (1 - k) + blurred[c] * k;
                px[3] = oa;
            }
        });
        break;
    case RetouchKind::Sharpen:
        if (!s_.protectDetail) {
            // v + ½·(v − moyenne des 8 voisins), alpha compris, puis écrêtage
            rows([&](int y) {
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
            });
        } else {
            // Protéger les détails : écart au flou gaussien (sigma 2,5) limité en douceur à 6 niveaux ; un
            // glissement totalise 4 tampons par point, quel que soit l'espacement
            const int kr = static_cast<int>(std::ceil(kProtectSigma * 3));
            std::vector<float> kernel(static_cast<size_t>(2 * kr + 1));
            float ks = 0;
            for (int i = -kr; i <= kr; ++i) ks += kernel[static_cast<size_t>(i + kr)] = std::exp(-(i * i) / (2 * kProtectSigma * kProtectSigma));
            for (float& v : kernel) v /= ks;
            // Flou séparable de la zone de travail, en prémultiplié
            // Une ligne entière par coefficient, dans le même ordre pour chaque pixel : le processeur en fait plusieurs à la fois
            std::vector<float>& h = detailBlur_;
            if (h.size() < static_cast<size_t>(aw) * ah * 4) h.resize(static_cast<size_t>(aw) * ah * 4);
            parallelRows(ah, static_cast<size_t>(aw) * ah, [&](int y) {
                thread_local std::vector<float> line, alpha; // les bords répétés, et l'alpha de chaque valeur (1 pour l'alpha même)
                const size_t n = static_cast<size_t>(aw) * 4;
                line.resize(n + static_cast<size_t>(8 * kr));
                alpha.resize(line.size());
                for (int x = -kr; x < aw + kr; ++x) {
                    const float* p = at(area.x + x, area.y + y);
                    float *to = &line[static_cast<size_t>(x + kr) * 4], *a = &alpha[static_cast<size_t>(x + kr) * 4];
                    std::copy_n(p, 4, to);
                    a[0] = a[1] = a[2] = p[3], a[3] = 1;
                }
                float* const o = &h[static_cast<size_t>(y) * n];
                std::fill_n(o, n, 0.0f);
                for (size_t i = 0; i < kernel.size(); ++i) {
                    const float w = kernel[i], *const p = &line[i * 4], *const a = &alpha[i * 4];
                    for (size_t j = 0; j < n; ++j) o[j] += w * p[j] * a[j];
                }
            });
            rows([&](int y) {
                const float* const covers = &cov[static_cast<size_t>(y) * bw];
                int x0 = 0, x1 = bw;
                while (x0 < x1 && !(covers[x0] > 0)) ++x0;
                while (x1 > x0 && !(covers[x1 - 1] > 0)) --x1;
                if (x0 == x1) return;
                thread_local std::vector<float> sums;
                const size_t n = static_cast<size_t>(x1 - x0) * 4;
                sums.assign(n, 0.0f);
                for (int i = -kr; i <= kr; ++i) {
                    const int sy = std::clamp(box.y + y + i, area.y, area.bottom() - 1) - area.y;
                    const float w = kernel[static_cast<size_t>(i + kr)], *const p = &h[(static_cast<size_t>(sy) * aw + (box.x + x0 - area.x)) * 4];
                    float* const o = sums.data();
                    for (size_t j = 0; j < n; ++j) o[j] += w * p[j];
                }
                for (int x = x0; x < x1; ++x) {
                    const float k = covers[x] * s_.strength * detailShare_;
                    if (k <= 0) continue;
                    const float* const bl = &sums[static_cast<size_t>(x - x0) * 4];
                    float* px = &out[(static_cast<size_t>(y) * bw + x) * 4];
                    for (int c = 0; c < 3; ++c) {
                        const float blurred = bl[3] > 1e-6f ? bl[c] / bl[3] : px[c];
                        float d = px[c] - blurred;
                        d = d * kProtectLimit / (kProtectLimit + std::abs(d));
                        px[c] = std::clamp(px[c] + d * k, 0.0f, 1.0f);
                    }
                }
            });
        }
        break;
    case RetouchKind::BackgroundErase: {
        // Echantillon d'avant le trait sous le point chaud (rien sur un pixel transparent), une fois, ou la
        // couleur d'arrière-plan
        const int scx = static_cast<int>(std::floor(cx)), scy = static_cast<int>(std::floor(cy));
        std::optional<std::array<float, 4>> sampled;
        const auto hotspot = [&]() -> std::optional<std::array<float, 4>> {
            if (!clip_.contains(scx, scy)) return std::nullopt;
            float p[4];
            backdrop(scx, scy, p);
            if (p[3] <= 0) return std::nullopt;
            return std::array<float, 4>{p[0], p[1], p[2], p[3]};
        };
        if (s_.sampling == ReplaceSampling::BackgroundSwatch) {
            sampled = std::array<float, 4>{s_.swatch.r / 255.0f, s_.swatch.g / 255.0f, s_.swatch.b / 255.0f, 1.0f};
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
        float tol = share(s_.tolerance) * (s_.pressureTolerance ? share(pressure) : 1.0f);
        // Point chaud semi-transparent : un pixel plus de deux fois plus opaque que l'échantillon s'en écarte d'autant
        const float sampleAlpha = s_.protectForeground ? 1.0f : (*sampled)[3];
        const auto matchDistance = [&](const float* c) { return std::max(spreadDistance(c, sampled->data()), c[3] - 2 * sampleAlpha); };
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
        rows([&](int y) {
            for (int x = 0; x < bw; ++x) {
                const size_t i = static_cast<size_t>(y) * bw + x;
                if (cov[i] <= 0) continue;
                float o[4];
                backdrop(box.x + x, box.y + y, o);
                if (o[3] <= 0) continue;
                reach[i] = gradedWeight(matchDistance(o), tol);
                const float* c = &out[i * 4];
                if (c[3] > 0) weight[i] = gradedWeight(matchDistance(c), tol);
            }
        });
        if (s_.limits != ReplaceLimits::Discontiguous) {
            const int sx = std::clamp(scx - box.x, 0, bw - 1), sy = std::clamp(scy - box.y, 0, bh - 1);
            limitWeights(weight, reach, bw, bh, sx, sy, s_.limits == ReplaceLimits::Contiguous);
            if (s_.limits == ReplaceLimits::FindEdges) {
                // Rechercher les contours : ce qui est derrière une marche de couleur est mieux gardé (PhotoCraft #18062)
                std::vector<float> colors(reach.size() * 3), alpha(reach.size());
                rows([&](int y) {
                    for (int x = 0; x < bw; ++x) {
                        const size_t i = static_cast<size_t>(y) * bw + x;
                        float o[4];
                        backdrop(box.x + x, box.y + y, o);
                        std::copy_n(o, 3, &colors[i * 3]);
                        alpha[i] = o[3];
                    }
                });
                const std::vector<uint8_t> near = nearSideOfEdges(reach, colors, alpha, 3, bw, bh, sx, sy);
                weakenBeyondEdges(weight, near, bw, bh, tol, [&](size_t i) { return matchDistance(&out[i * 4]); });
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
        std::array<float, 4> sample{};
        if (s_.sampling == ReplaceSampling::BackgroundSwatch) {
            sample = {s_.swatch.r / 255.0f, s_.swatch.g / 255.0f, s_.swatch.b / 255.0f, 1.0f};
        } else if (s_.sampling == ReplaceSampling::Once && once_) {
            sample = *once_;
        } else {
            float p[4];
            backdrop(scx, scy, p);
            sample = {p[0], p[1], p[2], p[3]};
            if (s_.sampling == ReplaceSampling::Once) once_ = sample;
        }
        if (outsideSelection(static_cast<int>(std::floor(cx)), static_cast<int>(std::floor(cy)))) break;
        // Poids de correspondance d'après les pixels d'avant le trait : doux sur toute la tolérance (exposant
        // mesuré 1,15) avec Lissage ; « Rechercher les contours » a sa propre courbe et compte les marches de couleur. Sans
        // Lissage, elle reste comme Contigu (non mesuré)
        const float tol = share(s_.tolerance) * (s_.pressureTolerance ? share(pressure) : 1.0f);
        const bool byEdges = s_.antialias && s_.limits == ReplaceLimits::FindEdges;
        std::vector<float> weight(static_cast<size_t>(bw) * bh, 0.0f), colors(byEdges ? weight.size() * 4 : 0);
        rows([&](int y) {
            for (int x = 0; x < bw; ++x) {
                const size_t i = static_cast<size_t>(y) * bw + x;
                const bool under = underTip_.empty() ? cov[i] > 0 : underTip_[i] != 0;
                if (!under && !byEdges) continue;
                float p[4];
                backdrop(box.x + x, box.y + y, p);
                if (byEdges) std::copy_n(p, 4, &colors[i * 4]);
                if (!under || p[3] <= 0) continue;
                const float d = spreadDistance(p, sample.data()); // les écarts opposés s'ajoutent (#33074)
                if (d > tol) continue;
                weight[i] = byEdges ? replaceStrength(d, tol) : s_.antialias && tol > 0 ? std::clamp(1 - std::pow(d / tol, 1.15f), 0.0f, 1.0f) : 1.0f;
            }
        });
        if (byEdges) limitByEdges(weight, colors, bw, bh, std::clamp(scx - box.x, 0, bw - 1), std::clamp(scy - box.y, 0, bh - 1), tol);
        else if (s_.limits == ReplaceLimits::Contiguous) limitByWeakest(weight, bw, bh, std::clamp(scx - box.x, 0, bw - 1), std::clamp(scy - box.y, 0, bh - 1));
        else if (s_.limits != ReplaceLimits::Discontiguous) {
            // Seule la zone reliée au centre (voisins à 4) est gardée
            keepConnected(weight, bw, bh, std::clamp(scx - box.x, 0, bw - 1), std::clamp(scy - box.y, 0, bh - 1));
        }
        const float fg[3] = {s_.finger.r / 255.0f, s_.finger.g / 255.0f, s_.finger.b / 255.0f};
        rows([&](int y) {
            for (int x = 0; x < bw; ++x) {
                const size_t i = static_cast<size_t>(y) * bw + x;
                float k = cov[i] * weight[i];
                if (k <= 0) continue;
                float* px = &out[i * 4];
                float b[3];
                blendRgb(s_.mode, px, fg, b);
                if (!s_.antialias) {
                    // Sans lissage, la forme a un bord net : un pixel qu'elle changerait prend toute la force du tampon
                    bool same = true;
                    for (int c = 0; c < 3; ++c) same = same && std::lround((px[c] + (b[c] - px[c]) * k) * 255) == std::lround(px[c] * 255);
                    if (same) continue;
                    k = mods[i] * weight[i];
                }
                for (int c = 0; c < 3; ++c) px[c] += (b[c] - px[c]) * k;
            }
        });
        break;
    }
    case RetouchKind::Smudge: {
        // Couleur portée centrée sur le tampon : déposée à l'intensité, puis reprise sous le tampon
        const int R = carryRadius_, side = 2 * R + 1;
        const int ccx = static_cast<int>(std::floor(cx)), ccy = static_cast<int>(std::floor(cy));
        if (carry_.empty()) {
            carry_.assign(static_cast<size_t>(side) * side * 4, 0.0f);
            parallelRows(side, static_cast<size_t>(side) * side, [&](int qy) {
                for (int qx = 0; qx < side; ++qx) {
                    float* c = &carry_[(static_cast<size_t>(qy) * side + qx) * 4];
                    if (s_.fingerPainting) {
                        const float a = s_.finger.a / 255.0f;
                        c[0] = s_.finger.r / 255.0f * a, c[1] = s_.finger.g / 255.0f * a, c[2] = s_.finger.b / 255.0f * a, c[3] = a;
                    } else {
                        float p[4];
                        readPx(from.pixels, std::clamp(ccx + qx - R, clip_.x, clip_.right() - 1), std::clamp(ccy + qy - R, clip_.y, clip_.bottom() - 1), p);
                        for (int k = 0; k < 3; ++k) c[k] = p[k] * p[3];
                        c[3] = p[3];
                    }
                }
            });
        }
        rows([&](int y) {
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
        });
        // Reprise : la couleur portée garde « intensité » d'elle-même
        const float keep = s_.strength;
        parallelRows(side, static_cast<size_t>(side) * side, [&](int qy) {
            const int y = ccy + qy - R;
            if (y < clip_.y || y >= clip_.bottom()) return;
            for (int qx = 0; qx < side; ++qx) {
                const int x = ccx + qx - R;
                if (x < clip_.x || x >= clip_.right()) continue;
                float p[4];
                if (box.contains(x, y)) std::memcpy(p, &out[(static_cast<size_t>(y - box.y) * bw + (x - box.x)) * 4], sizeof p);
                else readPx(from.pixels, x, y, p);
                float* c = &carry_[(static_cast<size_t>(qy) * side + qx) * 4];
                for (int k = 0; k < 3; ++k) c[k] = c[k] * keep + p[k] * p[3] * (1 - keep);
                c[3] = c[3] * keep + p[3] * (1 - keep);
            }
        });
        break;
    }
    }

    // Mode des outils de netteté : fusion avec le pixel d'avant le trait
    if (s_.kind == RetouchKind::Sharpen && s_.mode != BlendMode::Normal)
        rows([&](int y) {
            for (int x = 0; x < bw; ++x) {
                if (cov[static_cast<size_t>(y) * bw + x] <= 0) continue;
                float bd[4];
                backdrop(box.x + x, box.y + y, bd);
                applyMode(&out[(static_cast<size_t>(y) * bw + x) * 4], bd, s_.mode);
            }
        });

    // Ecriture dans le calque (alpha d'origine gardé si les pixels transparents sont verrouillés), tuile par tuile
    const auto writeTiles = [&](Plane& to, auto pixelOf) {
        const Rect local = box.translated(-to.x, -to.y);
        const int tx0 = floorDiv(local.x, kTile), ty0 = floorDiv(local.y, kTile), across = floorDiv(local.right() - 1, kTile) - tx0 + 1;
        const Rgba8 fill = to.pixels.fillValue();
        const uint8_t empty[4] = {fill.r, fill.g, fill.b, fill.a};
        std::mutex creation;
        const auto tile = [&](size_t n) {
            const int tx = tx0 + static_cast<int>(n) % across, ty = ty0 + static_cast<int>(n) / across;
            const Rect part = local.intersected({tx * kTile, ty * kTile, kTile, kTile});
            const Tile* now;
            {
                const std::scoped_lock held(creation); // le tampon peut gagner une tuile pendant la recherche de celle-ci
                now = to.pixels.tile(tx, ty);
            }
            Tile* writable = nullptr;
            for (int ly = part.y; ly < part.bottom(); ++ly)
                for (int lx = part.x; lx < part.right(); ++lx) {
                    const int x = lx + to.x - box.x, y = ly + to.y - box.y;
                    const size_t i = static_cast<size_t>(y) * bw + x;
                    if (cov[i] <= 0) continue;
                    uint8_t q[4];
                    pixelOf(x, y, &out[i * 4], q);
                    if (std::memcmp(q, now ? now->at(lx - tx * kTile, ly - ty * kTile) : empty, 4) == 0) continue;
                    if (!writable) {
                        std::shared_ptr<Tile>* slot;
                        {
                            const std::scoped_lock held(creation);
                            slot = &to.pixels.slot(tx, ty);
                        }
                        now = writable = &to.pixels.open(*slot);
                    }
                    std::memcpy(writable->at(lx - tx * kTile, ly - ty * kTile), q, 4);
                }
        };
        const auto tiles = static_cast<size_t>(across) * static_cast<size_t>(floorDiv(local.bottom() - 1, kTile) - ty0 + 1);
        if (count >= 40000) parallelFor(tiles, tile);
        else
            for (size_t n = 0; n < tiles; ++n) tile(n);
    };
    if (!seen_) {
        writeTiles(layer_, [&](int x, int y, float* px, uint8_t* q) {
            if (keepAlpha_) px[3] = at(box.x + x, box.y + y)[3];
            toPremultiplied(px, q);
        });
        return box;
    }
    writeTiles(from, [&](int, int, const float* px, uint8_t* q) { toPremultiplied(px, q); });
    writeTiles(layer_, [&](int x, int y, float* px, uint8_t* q) {
        const Rgba8 o = own_.pixel(box.x + x - ox, box.y + y - oy);
        const uint8_t was[4] = {o.r, o.g, o.b, o.a};
        if (keepAlpha_) px[3] = o.a / 255.0f;
        toPremultiplied(px, q);
        const float w = selection_.empty() ? 1.0f : selection_.at(box.x + x, box.y + y) / 255.0f;
        for (int c = 0; c < 4; ++c) q[c] = static_cast<uint8_t>(std::lround(was[c] + (q[c] - was[c]) * w));
    });
    return box;
}

// Doigt : la couleur se porte par pas d'un vingtième de la pointe et non d'un tampon à l'autre, et reprend chaque pixel d'avant son
// dépôt : les tampons qui se recouvrent ne la renforcent plus (PhotoCraft #12956). swept : les deux tampons ; (fromX, fromY) : le
// centre de celui d'avant ; cov : la pointe en (lastX_, lastY_), sans la sélection. Mesuré en RVB 8 bits, loin des bords de l'image
std::optional<Rect> RetouchStroke::smudgeAlong(Rect swept, const std::vector<float>& cov, float fromX, float fromY, float r, bool start)
{
    const float dx = lastX_ - fromX, dy = lastY_ - fromY, distance = std::hypot(dx, dy);
    const int R = carryRadius_, side = 2 * R + 1;
    if (!(distance <= static_cast<float>(R))) return std::nullopt;
    const auto square = [&](float x, float y) { return Rect{static_cast<int>(std::floor(x)) - R, static_cast<int>(std::floor(y)) - R, side, side}; };
    const Rect area = swept.united(square(fromX, fromY)).united(square(lastX_, lastY_));
    if (area.intersected(clip_) != area) return std::nullopt;
    const size_t aw = static_cast<size_t>(area.w), count = aw * static_cast<size_t>(area.h);
    std::vector<uint8_t> bytes(count * 4), touched(count);
    layer_.pixels.readRect(area.translated(-layer_.x, -layer_.y), bytes.data(), static_cast<std::ptrdiff_t>(aw * 4));
    std::vector<float>& work = working_;
    if (work.size() < count * 4) work.resize(count * 4);
    parallelRows(area.h, count, [&](int y) {
        for (size_t i = static_cast<size_t>(y) * aw; i < static_cast<size_t>(y + 1) * aw; ++i) toStraight(&bytes[i * 4], &work[i * 4]);
    });
    const auto index = [&](int x, int y) { return static_cast<size_t>(y - area.y) * aw + static_cast<size_t>(x - area.x); };
    if (carry_.empty()) {
        carry_.resize(static_cast<size_t>(side) * static_cast<size_t>(side) * 4);
        const Rect at = square(lastX_, lastY_);
        const float finger[4] = {s_.finger.r / 255.0f, s_.finger.g / 255.0f, s_.finger.b / 255.0f, s_.finger.a / 255.0f};
        for (int qy = 0; qy < side; ++qy)
            for (int qx = 0; qx < side; ++qx) {
                const float* p = s_.fingerPainting ? finger : &work[index(at.x + qx, at.y + qy) * 4];
                float* q = &carry_[(static_cast<size_t>(qy) * side + qx) * 4];
                for (int k = 0; k < 3; ++k) q[k] = p[k] * p[3];
                q[3] = p[3];
            }
    }
    // La pointe du tampon, lue entre ses pixels aux places d'avant
    const Rect box = lastBox_;
    const auto tip = [&](int x, int y) {
        return box.contains(x, y) ? cov[static_cast<size_t>(y - box.y) * static_cast<size_t>(box.w) + static_cast<size_t>(x - box.x)] : 0.0f;
    };
    const float unit = std::max(b_.size, 20.0f) / 20;
    const int steps = std::clamp(static_cast<int>(std::ceil(distance / unit)), 1, 8);
    const float share = distance > 0 ? distance / (static_cast<float>(steps) * unit) : 1.0f;
    const float deposit = 1 - std::pow(1 - s_.strength, share), keep = std::pow(s_.strength, share);
    const bool disc = start && s_.fingerPainting && b_.hardness >= 1; // la peinture au doigt commence pleine dans une pointe nette
    for (int step = 1; step <= steps; ++step) {
        const float t = static_cast<float>(step) / static_cast<float>(steps), ax = fromX + dx * t, ay = fromY + dy * t;
        const float ox = lastX_ - ax, oy = lastY_ - ay;
        const int ix = static_cast<int>(std::floor(ox)), iy = static_cast<int>(std::floor(oy));
        const float tx = ox - static_cast<float>(ix), ty = oy - static_cast<float>(iy);
        const Rect at = square(ax, ay);
        parallelRows(side, static_cast<size_t>(side) * static_cast<size_t>(side), [&](int qy) {
            const int y = at.y + qy;
            for (int qx = 0; qx < side; ++qx) {
                const int x = at.x + qx;
                const size_t i = index(x, y);
                float *px = &work[i * 4], *q = &carry_[(static_cast<size_t>(qy) * side + qx) * 4];
                const float before[4] = {px[0] * px[3], px[1] * px[3], px[2] * px[3], px[3]};
                float k;
                if (disc && std::hypot(static_cast<float>(x) + 0.5f - ax, static_cast<float>(y) + 0.5f - ay) <= r) k = 1;
                else if (tx == 0 && ty == 0) k = tip(x + ix, y + iy);
                else k = std::lerp(std::lerp(tip(x + ix, y + iy), tip(x + ix + 1, y + iy), tx), std::lerp(tip(x + ix, y + iy + 1), tip(x + ix + 1, y + iy + 1), tx), ty);
                if (k > 0 && !selection_.empty()) k *= selection_.at(x, y) / 255.0f;
                if (k > 0) {
                    float src[4] = {0, 0, 0, q[3]};
                    for (int c = 0; c < 3; ++c) src[c] = q[3] > 1e-6f ? q[c] / q[3] : 0.0f;
                    mixPremultiplied(px, src, k * deposit);
                    touched[i] = 1;
                }
                for (int c = 0; c < 4; ++c) q[c] = q[c] * keep + before[c] * (1 - keep);
            }
        });
    }
    std::vector<std::pair<int, int>> spans(static_cast<size_t>(area.h)); // ce que chaque ligne change, bout compris
    parallelRows(area.h, count, [&](int y) {
        int first = area.w, last = 0;
        for (int x = 0; x < area.w; ++x) {
            const size_t i = static_cast<size_t>(y) * aw + static_cast<size_t>(x);
            if (!touched[i]) continue;
            uint8_t q[4];
            if (keepAlpha_) work[i * 4 + 3] = bytes[i * 4 + 3] / 255.0f;
            toPremultiplied(&work[i * 4], q);
            if (std::memcmp(q, &bytes[i * 4], 4) == 0) continue;
            std::memcpy(&bytes[i * 4], q, 4);
            first = std::min(first, x), last = x + 1;
        }
        spans[static_cast<size_t>(y)] = {first, last};
    });
    Rect changed;
    for (int y = 0; y < area.h; ++y)
        if (const auto [first, last] = spans[static_cast<size_t>(y)]; first < last) changed = changed.united({area.x + first, area.y + y, last - first, 1});
    if (!changed.empty()) layer_.pixels.writeRect(changed.translated(-layer_.x, -layer_.y), &bytes[index(changed.x, changed.y) * 4], static_cast<std::ptrdiff_t>(aw * 4));
    return changed;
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

// Teint chaud et peu rouge, hors de la pupille ; un rouge au moins deux fois plus fort que le vert est une pupille sombre et
// saturée, gardée dans le masque (PhotoCraft #25524)
static bool isSkinTone(const float* p) { return p[1] > p[2] && p[0] - p[1] <= 0.25f && p[1] > 0.5f * p[0]; }

Rect redEye(Plane& layer, Rect clip, int cx, int cy, float pupilSize, float darken, const Mask& selection, bool keepClear, Rect box)
{
    constexpr int kContext = 64, kMaxHalf = 254;
    const float amount = std::clamp(darken, 0.0f, 100.0f) / 100, pupil = std::clamp(pupilSize, 1.0f, 100.0f) / 100;
    const int radius = std::min(std::min(clip.w, clip.h) / 8, kMaxHalf);
    const bool drawn = !box.empty();
    if (drawn) {
        cx = box.x + box.w / 2;
        cy = box.y + box.h / 2;
        if (box.w > 2 * kMaxHalf) box = {cx - kMaxHalf, box.y, 2 * kMaxHalf, box.h};
        if (box.h > 2 * kMaxHalf) box = {box.x, cy - kMaxHalf, box.w, 2 * kMaxHalf};
    } else {
        box = {cx - radius, cy - radius, 2 * radius + 1, 2 * radius + 1};
    }
    const std::shared_ptr<const DocumentColor> exact = layer.pixels.color();
    const auto seen = [&](int x, int y) {
        if (!exact) return layer.pixelAt(x, y).a > 0;
        float p[5];
        readNative(layer.pixels, *exact, {x - layer.x, y - layer.y, 1, 1}, p);
        return p[exact->format.colors()] > 0;
    };
    if (amount <= 0 || !clip.contains(cx, cy) || !seen(cx, cy)) return {};
    // La pupille est mesurée dans un carré plus large : elle peut dépasser de la zone corrigée
    const int half = std::max({kContext, (box.w + 1) / 2, (box.h + 1) / 2}) + 1;
    const Rect area = Rect{cx - half, cy - half, 2 * half + 1, 2 * half + 1}.intersected(clip);
    const int w = area.w, h = area.h;
    const size_t n = static_cast<size_t>(w) * h;
    std::vector<float> px(n * 4);
    std::vector<uint8_t> hard(n, 0);
    const auto within = [&](int x, int y) { return box.contains(area.x + x, area.y + y); };
    if (exact) readRgba(layer.pixels, exact.get(), area.translated(-layer.x, -layer.y), px.data());
    bool plainSkin = !drawn && radius >= 12 && box.intersected(clip) == box;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * w + x;
            if (!exact) {
                const Rgba8 p = layer.pixelAt(area.x + x, area.y + y);
                const uint8_t q[4] = {p.r, p.g, p.b, p.a};
                toStraight(q, &px[i * 4]);
            }
            const bool red = px[i * 4 + 3] > 0 && isRedEye(&px[i * 4]), skin = red && isSkinTone(&px[i * 4]);
            if (within(x, y) && !skin) plainSkin = false;
            if (!red || skin) continue;
            hard[i] = 1;
        }
    Rect changed;
    std::vector<float> after = exact ? px : std::vector<float>{};
    // En valeurs exactes, tout s'écrit d'un coup à la fin ; les pixels inchangés gardent les leurs
    const auto finish = [&] {
        if (exact && !changed.empty()) writeRgba(layer.pixels, exact.get(), area.translated(-layer.x, -layer.y), after.data(), px.data());
        return changed;
    };
    // Couleur d'un pixel (droite, alpha gardé), dosée par la sélection
    const auto write = [&](int x, int y, const float* c) {
        const float* p = &px[(static_cast<size_t>(y) * w + x) * 4];
        if (keepClear && p[3] <= 0) return;
        const float k = selection.empty() ? 1.0f : selection.at(area.x + x, area.y + y) / 255.0f;
        if (k <= 0) return;
        const float o[4] = {p[0] + (c[0] - p[0]) * k, p[1] + (c[1] - p[1]) * k, p[2] + (c[2] - p[2]) * k, p[3]};
        if (exact) {
            if (std::equal(o, o + 4, p)) return;
            std::copy_n(o, 4, &after[(static_cast<size_t>(y) * w + x) * 4]);
            changed = changed.united({area.x + x, area.y + y, 1, 1});
            return;
        }
        uint8_t q[4];
        toPremultiplied(o, q);
        const int lx = area.x + x - layer.x, ly = area.y + y - layer.y;
        const Rgba8 cur = layer.pixels.pixel(lx, ly);
        if (cur.r == q[0] && cur.g == q[1] && cur.b == q[2] && cur.a == q[3]) return;
        const int tx = floorDiv(lx, kTile), ty = floorDiv(ly, kTile);
        std::memcpy(layer.pixels.writable(tx, ty).at(lx - tx * kTile, ly - ty * kTile), q, 4);
        changed = changed.united({area.x + x, area.y + y, 1, 1});
    };
    if (plainSkin) {
        // Rien que de la peau autour du clic : elle est un peu désaturée, en s'éteignant vers le bord
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const float* p = &px[(static_cast<size_t>(y) * w + x) * 4];
                const float t = std::hypot(static_cast<float>(area.x + x - cx), static_cast<float>(area.y + y - cy)) / static_cast<float>(radius);
                if (t >= 1) continue;
                const float grey = luma(p), weight = std::exp(-2.5f * t * t);
                float c[3];
                for (int k = 0; k < 3; ++k) c[k] = p[k] + std::clamp((grey - p[k]) * 0.78f, -40 / 255.0f, 40 / 255.0f) * weight;
                write(x, y, c);
            }
        return finish();
    }
    // Rougeur d'un pixel : (R − max(V, B)) / R
    const auto rednessAt = [&](size_t i) {
        const float* q = &px[i * 4];
        return q[0] > 1e-6f ? std::clamp((q[0] - std::max(q[1], q[2])) / q[0], 0.0f, 1.0f) : 0.0f;
    };
    // Pixel du masque le plus proche du clic, dans la zone de recherche
    const auto nearestSeed = [&](const std::vector<uint8_t>& m) -> std::optional<size_t> {
        std::optional<size_t> seed;
        long best = -1;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const size_t i = static_cast<size_t>(y) * w + x;
                if (!m[i] || !within(x, y)) continue;
                const long dx = area.x + x - cx, dy = area.y + y - cy, d2 = dx * dx + dy * dy;
                if (best < 0 || d2 < best) {
                    best = d2;
                    seed = i;
                }
            }
        return seed;
    };
    // Ne garde du masque que la zone reliée (voisins à 4) au germe
    const auto floodKeep = [&](std::vector<uint8_t>& m, size_t seed) {
        std::vector<uint8_t> keep(n, 0);
        std::vector<size_t> stack{seed};
        while (!stack.empty()) {
            const size_t i = stack.back();
            stack.pop_back();
            if (keep[i] || !m[i]) continue;
            keep[i] = 1;
            const int x = static_cast<int>(i % w), y = static_cast<int>(i / w);
            if (x > 0) stack.push_back(i - 1);
            if (x + 1 < w) stack.push_back(i + 1);
            if (y > 0) stack.push_back(i - static_cast<size_t>(w));
            if (y + 1 < h) stack.push_back(i + static_cast<size_t>(w));
        }
        m = std::move(keep);
    };
    // Forme d'une pupille : entière (ni au bord de la mesure ni hors de la recherche), pas plus de trois fois plus
    // longue que large, et remplie au quart
    const auto pupilShaped = [&](const std::vector<uint8_t>& m) {
        size_t count = 0;
        int x0 = w, y0 = h, x1 = -1, y1 = -1;
        for (size_t i = 0; i < n; ++i) {
            if (!m[i]) continue;
            const int x = static_cast<int>(i % w), y = static_cast<int>(i / w);
            if (x == 0 || y == 0 || x + 1 == w || y + 1 == h) return false;
            if (std::max(std::abs(area.x + x - cx), std::abs(area.y + y - cy)) > half - 2) return false;
            x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
            ++count;
        }
        if (count == 0) return false;
        const double along = std::max(x1 - x0, y1 - y0) + 1, across = std::min(x1 - x0, y1 - y0) + 1;
        return along <= 3 * across && static_cast<double>(count) >= 0.25 * along * across;
    };
    const auto medianRedness = [&](const std::vector<uint8_t>& m) -> std::optional<float> {
        std::vector<float> v;
        for (size_t i = 0; i < n; ++i)
            if (m[i]) v.push_back(rednessAt(i));
        if (v.empty()) return std::nullopt;
        std::nth_element(v.begin(), v.begin() + static_cast<long>(v.size() / 2), v.end());
        return v[v.size() / 2];
    };
    // Retire de la zone resserrée la peau qu'elle garde contre la peau laissée de côté (une paupière plus rouge contre
    // la pupille) : depuis ses pixels qui touchent cette peau, ceux dont la rougeur est plus proche de la peau que de la
    // pupille, et de proche en proche. Faux si la zone n'est pas une pupille : sa rougeur médiane ne dépasse pas celle de
    // la peau de 0,05 (PhotoCraft #25049)
    const auto peelSkin = [&](std::vector<uint8_t>& region, const std::vector<uint8_t>& leaked) {
        const auto skin = medianRedness(leaked), core = medianRedness(region);
        if (!skin || !core || *core - *skin < 0.05f) return false;
        const auto nearSkin = [&](size_t i) { return std::abs(rednessAt(i) - *skin) < std::abs(rednessAt(i) - *core); };
        const auto neighbours = [&](size_t i) {
            const int x = static_cast<int>(i % w), y = static_cast<int>(i / w);
            std::array<std::optional<size_t>, 4> out;
            if (x > 0) out[0] = i - 1;
            if (x + 1 < w) out[1] = i + 1;
            if (y > 0) out[2] = i - static_cast<size_t>(w);
            if (y + 1 < h) out[3] = i + static_cast<size_t>(w);
            return out;
        };
        std::vector<size_t> stack;
        for (size_t i = 0; i < n; ++i) {
            if (!region[i] || !nearSkin(i)) continue;
            for (const auto& j : neighbours(i))
                if (j && leaked[*j]) {
                    stack.push_back(i);
                    break;
                }
        }
        while (!stack.empty()) {
            const size_t i = stack.back();
            stack.pop_back();
            if (!region[i]) continue;
            region[i] = 0;
            for (const auto& j : neighbours(i))
                if (j && region[*j] && nearSkin(*j)) stack.push_back(*j);
        }
        return true;
    };
    // La zone rouge reliée au pixel rouge le plus proche du clic, si elle a la forme d'une pupille. Une peau éclairée
    // au flash passe aussi le test du rouge : une pupille qui la touche (paupière sur la pupille) déborde dans la peau.
    // Le masque est alors resserré sur des pixels de plus en plus rouges jusqu'à la forme d'une pupille, moins la peau
    // qu'il garde (PhotoCraft #25049 ; une peau rosée au flash, 225, 160, 150, a une rougeur de 0,29 environ)
    const auto findPupil = [&]() -> std::optional<std::vector<uint8_t>> {
        std::vector<uint8_t> plain = hard;
        const auto seed = nearestSeed(plain);
        if (!seed) return std::nullopt;
        floodKeep(plain, *seed);
        if (pupilShaped(plain)) return plain;
        for (const float bar : {0.30f, 0.35f, 0.40f, 0.45f, 0.50f, 0.55f, 0.60f, 0.65f, 0.70f, 0.75f, 0.80f}) {
            std::vector<uint8_t> mask(n, 0);
            for (size_t i = 0; i < n; ++i) mask[i] = hard[i] && rednessAt(i) >= bar;
            const auto s1 = nearestSeed(mask);
            if (!s1) return std::nullopt;
            floodKeep(mask, *s1);
            if (!pupilShaped(mask)) continue;
            std::vector<uint8_t> leaked(n, 0);
            for (size_t i = 0; i < n; ++i) leaked[i] = plain[i] && !mask[i];
            if (!peelSkin(mask, leaked)) continue;
            // Le pelage peut couper la zone : seule la partie la plus proche du clic reste
            const auto s2 = nearestSeed(mask);
            if (!s2) continue;
            floodKeep(mask, *s2);
            if (pupilShaped(mask)) return mask;
        }
        return std::nullopt;
    };
    const auto found = findPupil();
    if (!found) return {};
    const std::vector<uint8_t>& keep = *found;
    size_t count = 0;
    int x0 = w, y0 = h, x1 = -1, y1 = -1;
    double sx = 0, sy = 0, redness = 0;
    for (size_t i = 0; i < n; ++i) {
        if (!keep[i]) continue;
        const int x = static_cast<int>(i % w), y = static_cast<int>(i / w);
        x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
        ++count;
        sx += x + 0.5;
        sy += y + 0.5;
        redness += rednessAt(i);
    }
    const double total = static_cast<double>(count);
    // Gris neutre, assombri vers le centre : la taille élargit le cœur sombre, la quantité le fonce
    const float radiusOf = std::max(static_cast<float>(std::sqrt(total / std::numbers::pi)), 0.5f);
    const float core = std::max(radiusOf * (0.3f + 0.95f * pupil), 0.5f);
    const float depth = 0.13f + 0.81f * (1 - (1 - amount) * (1 - amount));
    const float amp = depth * (0.75f + 0.5f * pupil) * std::clamp(static_cast<float>(redness / total) / 0.8f, 0.0f, 1.0f);
    const float mx = static_cast<float>(sx / total), my = static_cast<float>(sy / total);
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            const size_t i = static_cast<size_t>(y) * w + x;
            if (!keep[i] || !within(x, y)) continue;
            const float* p = &px[i * 4];
            const float d = std::hypot(static_cast<float>(x) + 0.5f - mx, static_cast<float>(y) + 0.5f - my) / core;
            const float level = (0.2126f * p[0] + 0.3937f * (p[1] + p[2])) * (1 - std::clamp(amp * std::exp(-d * d * d), 0.0f, 0.97f));
            const float c[3] = {level, level, level};
            write(x, y, c);
        }
    return finish();
}

} // namespace img

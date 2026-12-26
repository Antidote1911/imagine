#include "inpaint.h"

#include "heal.h"
#include "parallel.h"
#include "quickselect.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace img {

namespace {

constexpr int kEmIters = 10, kMinEmIters = 3, kPmIters = 2;
constexpr int kRefineExtent = 192;  // au-delà, un niveau fin ne fait qu'affiner

struct Rng {
    uint64_t s;
    explicit Rng(uint64_t seed) : s(seed ^ 0x9E3779B97F4A7C15ull) {}
    uint64_t next()
    {
        s += 0x9E3779B97F4A7C15ull;
        uint64_t z = s;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    int range(int lo, int hi) { return hi <= lo ? lo : lo + static_cast<int>(next() % static_cast<uint64_t>(hi - lo + 1)); }
};

struct Level {
    int w = 0, h = 0;
    std::vector<float> img;
    std::vector<uint8_t> hole;
    std::vector<uint8_t> barred; // connu mais à ne pas recopier (vide : aucun)
    std::vector<uint8_t> voids;  // pas de l'image (vide : aucun)
    bool isBarred(size_t i) const { return !barred.empty() && barred[i]; }
    bool isVoid(size_t i) const { return !voids.empty() && voids[i]; }
};

struct Box {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    int width() const { return x1 - x0; }
    int height() const { return y1 - y0; }
    bool empty() const { return x1 <= x0 || y1 <= y0; }
};

Box holeBounds(const Level& l)
{
    Box b{l.w, l.h, 0, 0};
    for (int y = 0; y < l.h; ++y)
        for (int x = 0; x < l.w; ++x)
            if (l.hole[static_cast<size_t>(y) * l.w + x]) {
                b.x0 = std::min(b.x0, x);
                b.y0 = std::min(b.y0, y);
                b.x1 = std::max(b.x1, x + 1);
                b.y1 = std::max(b.y1, y + 1);
            }
    return b;
}

// Un trou au plus quatre fois moins épais que long est mince : un fil, une corde, un cheveu, un long trait (PhotoCraft #1366)
constexpr int kThinRatio = 4;

// L'épaisseur du trou : deux fois la plus grande distance d'un de ses pixels au plus proche pixel hors du trou
int holeThickness(const Level& l, Box hb)
{
    const int w = hb.width() + 2, h = hb.height() + 2; // et un tour de pixels hors du trou
    std::vector<bool> outside(static_cast<size_t>(w) * h, true);
    for (int y = 1; y < h - 1; ++y)
        for (int x = 1; x < w - 1; ++x) outside[static_cast<size_t>(y) * w + x] = !l.hole[static_cast<size_t>(hb.y0 + y - 1) * l.w + hb.x0 + x - 1];
    float deepest = 0;
    for (float d : distanceTransform(outside, w, h)) deepest = std::max(deepest, d);
    return static_cast<int>(std::ceil(2 * deepest));
}

// Les pelures d'oignon d'un trou mince comparent chaque pixel à toutes les sources : au-delà, ce serait trop long
bool peelAffordable(const Level& l, size_t sources)
{
    const auto holes = static_cast<size_t>(std::count_if(l.hole.begin(), l.hole.end(), [](uint8_t v) { return v != 0; }));
    return sources == 0 || holes <= (size_t{1} << 28) / sources;
}

// Départ par une membrane, là où rien ne se recopie ou en travers d'un trou mince. Dans ce cas elle part d'un rayon de
// pièce plus loin, au-delà de la frange que laisse une sélection faite au plus près de l'objet
void fillWithMembrane(Level& l, int ch, int radius, bool thin)
{
    std::vector<uint8_t> unknown = l.hole;
    for (size_t i = 0; i < unknown.size(); ++i) unknown[i] = unknown[i] || l.isVoid(i);
    if (thin) {
        const std::vector<float> d = distanceTransform({l.hole.begin(), l.hole.end()}, l.w, l.h);
        for (size_t i = 0; i < unknown.size(); ++i) unknown[i] = unknown[i] || d[i] <= static_cast<float>(radius);
    }
    const std::vector<float> m = membraneFill(l.w, l.h, ch, l.img, unknown);
    for (size_t i = 0; i < l.hole.size(); ++i)
        if (l.hole[i]) std::copy_n(m.begin() + static_cast<std::ptrdiff_t>(i * ch), ch, l.img.begin() + static_cast<std::ptrdiff_t>(i * ch));
}

// Réduction de moitié : moyenne des enfants connus ; un pixel est dans le trou si l'un de ses enfants l'est
Level downsample(const Level& l, int ch)
{
    Level d;
    d.w = (l.w + 1) / 2;
    d.h = (l.h + 1) / 2;
    d.img.assign(static_cast<size_t>(d.w) * d.h * ch, 0.0f);
    d.hole.assign(static_cast<size_t>(d.w) * d.h, 0);
    if (!l.barred.empty()) d.barred.assign(d.hole.size(), 0);
    if (!l.voids.empty()) d.voids.assign(d.hole.size(), 0);
    for (int y = 0; y < d.h; ++y)
        for (int x = 0; x < d.w; ++x) {
            const size_t o = static_cast<size_t>(y) * d.w + x;
            float n = 0;
            bool hole = false, image = false;
            for (int k = 0; k < 4; ++k) {
                const int sx = x * 2 + (k & 1), sy = y * 2 + (k >> 1);
                if (sx >= l.w || sy >= l.h) continue;
                const size_t si = static_cast<size_t>(sy) * l.w + sx;
                if (l.hole[si]) {
                    hole = true;
                    continue;
                }
                if (l.isBarred(si)) d.barred[o] = 1;
                if (l.isVoid(si)) continue; // un pixel vide ne compte pas dans la moyenne
                image = true;
                for (int c = 0; c < ch; ++c) d.img[o * ch + c] += l.img[si * ch + c];
                n += 1;
            }
            if (n > 0)
                for (int c = 0; c < ch; ++c) d.img[o * ch + c] /= n;
            d.hole[o] = hole;
            if (!d.voids.empty() && !hole && !image) d.voids[o] = 1; // tous ses enfants sont vides
        }
    return d;
}

// Au-dessous de cet écart type, une pièce est plate pour fitChannel (environ 5 niveaux sur 255)
constexpr float kFlat = 0.02f;
constexpr int kMaxCh = 8;

// Gain et décalage d'un canal d'après les sommes de la cible (t, t²) et de la source (s, s²) sur n pixels
std::pair<float, float> fitChannel(const ColorFit& a, float n, float st, float stt, float ss, float sss)
{
    const float mt = st / n, ms = ss / n;
    const float vt = std::max(stt / n - mt * mt, 0.0f), vs = std::max(sss / n - ms * ms, 0.0f);
    float lo = a.gainLo, hi = a.gainHi;
    // Deux pièces presque plates de couleur voisine : on accorde d'abord les moyennes
    if (std::max(vt, vs) < kFlat * kFlat && std::abs(mt - ms) <= a.bias && ms > 1e-6f) {
        const float glo = (mt - a.bias) / ms, ghi = (mt + a.bias) / ms;
        if (std::max(glo, lo) <= std::min(ghi, hi)) {
            lo = std::max(glo, lo);
            hi = std::min(ghi, hi);
        }
    }
    const float g = std::clamp(vs > 1e-10f ? std::sqrt(vt / vs) : 1.0f, lo, hi);
    return {g, std::clamp(mt - g * ms, -a.bias, a.bias)};
}

// Solveur d'un niveau : correspondances (NNF) des centres cibles vers des centres sources
struct Solver {
    const int w, h, ch, kR, kPatch;
    const ColorFit fit;
    const int unadapted;
    const std::atomic<bool>* cancel;
    bool cancelled() const { return cancel && cancel->load(std::memory_order_relaxed); }
    std::vector<float>& img;
    const std::vector<uint8_t>& hole;
    const std::vector<uint8_t>& voids;
    Box tb;                         // centres cibles possibles (trou agrandi de kR)
    std::vector<uint8_t> valid;     // centre source : pièce entière dans l'image, sans pixel du trou
    std::vector<std::pair<int, int>> sources;
    std::vector<uint8_t> target;    // par case de tb : sa pièce touche le trou

    Solver(Level& l, int ch_, Box hb, const CompleteOptions& o)
        : w(l.w), h(l.h), ch(ch_), kR(o.radius), kPatch(2 * o.radius + 1), fit(o.fit), unadapted(o.unadapted),
          cancel(o.cancel), img(l.img), hole(l.hole), voids(l.voids)
    {
        tb = {std::max(hb.x0 - kR, 0), std::max(hb.y0 - kR, 0), std::min(hb.x1 + kR, w), std::min(hb.y1 + kR, h)};
        // Tables intégrales : le trou, et ce qui ne se recopie pas (le trou et les pixels interdits)
        const auto integral = [&](auto&& marked) {
            std::vector<uint32_t> s(static_cast<size_t>(w + 1) * (h + 1), 0);
            for (int y = 0; y < h; ++y) {
                uint32_t row = 0;
                for (int x = 0; x < w; ++x) {
                    row += marked(static_cast<size_t>(y) * w + x);
                    s[static_cast<size_t>(y + 1) * (w + 1) + x + 1] = s[static_cast<size_t>(y) * (w + 1) + x + 1] + row;
                }
            }
            return s;
        };
        const std::vector<uint32_t> holes = integral([&](size_t i) { return hole[i] ? 1u : 0u; });
        const std::vector<uint32_t> uncopied = l.barred.empty() ? holes : integral([&](size_t i) { return hole[i] || l.barred[i] ? 1u : 0u; });
        const auto count = [&](const std::vector<uint32_t>& s, int x0, int y0, int x1, int y1) {
            x0 = std::max(x0, 0), y0 = std::max(y0, 0), x1 = std::min(x1, w), y1 = std::min(y1, h);
            if (x1 <= x0 || y1 <= y0) return 0u;
            const size_t w1 = static_cast<size_t>(w) + 1;
            return s[y1 * w1 + x1] + s[y0 * w1 + x0] - s[y0 * w1 + x1] - s[y1 * w1 + x0];
        };
        valid.assign(static_cast<size_t>(w) * h, 0);
        for (int y = kR; y < h - kR; ++y)
            for (int x = kR; x < w - kR; ++x)
                if (count(uncopied, x - kR, y - kR, x + kR + 1, y + kR + 1) == 0) {
                    valid[static_cast<size_t>(y) * w + x] = 1;
                    sources.emplace_back(x, y);
                }
        target.assign(static_cast<size_t>(tb.width()) * tb.height(), 0);
        for (int y = tb.y0; y < tb.y1; ++y)
            for (int x = tb.x0; x < tb.x1; ++x)
                target[static_cast<size_t>(y - tb.y0) * tb.width() + (x - tb.x0)] = count(holes, x - kR, y - kR, x + kR + 1, y + kR + 1) > 0;
    }

    // Écart moyen entre la pièce de (tx, ty) et celle de (sx, sy), sur les pixels de la cible dans l'image ;
    // abandon dès que cutoff est dépassé
    float dist(int tx, int ty, int sx, int sy, float cutoff) const
    {
        if (!fit.none()) return distFitted(tx, ty, sx, sy);
        float e = 0;
        int n = 0;
        for (int dy = -kR; dy <= kR; ++dy) {
            const int y = ty + dy;
            if (y < 0 || y >= h) continue;
            for (int dx = -kR; dx <= kR; ++dx) {
                const int x = tx + dx;
                if (x < 0 || x >= w || isVoid(x, y)) continue;
                const float* a = &img[(static_cast<size_t>(y) * w + x) * ch];
                const float* b = &img[(static_cast<size_t>(sy + dy) * w + (sx + dx)) * ch];
                for (int c = 0; c < ch; ++c) e += (a[c] - b[c]) * (a[c] - b[c]);
                ++n;
            }
            if (n > 0 && e / static_cast<float>(kPatch * kPatch) > cutoff) return std::numeric_limits<float>::infinity();
        }
        return n > 0 ? e / static_cast<float>(n) : std::numeric_limits<float>::infinity();
    }

    // Sommes par canal [t, t², s, s², ts] des deux pièces ; rend le nombre de pixels
    int moments(int tx, int ty, int sx, int sy, float (&m)[kMaxCh][5]) const
    {
        for (auto& c : m) std::fill(std::begin(c), std::end(c), 0.0f);
        int n = 0;
        const int x0 = std::max(tx - kR, 0), x1 = std::min(tx + kR + 1, w);
        for (int y = std::max(ty - kR, 0); y < std::min(ty + kR + 1, h); ++y) {
            const float* a = &img[(static_cast<size_t>(y) * w + x0) * ch];
            const float* b = &img[(static_cast<size_t>(sy + y - ty) * w + (sx + x0 - tx)) * ch];
            for (int x = x0; x < x1; ++x, a += ch, b += ch) {
                if (isVoid(x, y)) continue;
                for (int c = 0; c < ch; ++c) {
                    m[c][0] += a[c];
                    m[c][1] += a[c] * a[c];
                    m[c][2] += b[c];
                    m[c][3] += b[c] * b[c];
                    m[c][4] += a[c] * b[c];
                }
                ++n;
            }
        }
        return n;
    }

    // Ce qui reste de la cible une fois la source accordée à elle, par échantillon
    float distFitted(int tx, int ty, int sx, int sy) const
    {
        float m[kMaxCh][5];
        const int n = moments(tx, ty, sx, sy, m);
        if (n == 0) return std::numeric_limits<float>::infinity();
        const float nf = static_cast<float>(n);
        float sum = 0;
        for (int c = 0; c < ch; ++c) {
            const auto [g, b] = fitOf(c, nf, m[c][0], m[c][1], m[c][2], m[c][3]);
            sum += m[c][1] + g * g * m[c][3] + nf * b * b - 2 * g * m[c][4] - 2 * b * m[c][0] + 2 * g * b * m[c][2];
        }
        return std::max(sum, 0.0f) / (nf * static_cast<float>(ch));
    }

    bool isVoid(int x, int y) const { return !voids.empty() && voids[static_cast<size_t>(y) * w + x]; }
    std::pair<float, float> fitOf(int c, float n, float st, float stt, float ss, float sss) const
    {
        return c == unadapted ? std::pair{1.0f, 0.0f} : fitChannel(fit, n, st, stt, ss, sss);
    }

    bool isValid(int x, int y) const { return x >= 0 && y >= 0 && x < w && y < h && valid[static_cast<size_t>(y) * w + x]; }

    void costs(const std::vector<std::pair<int, int>>& nnf, std::vector<float>& cost) const
    {
        parallelFor(static_cast<size_t>(tb.height()), [&](size_t row) {
            if (cancelled()) return;
            const int y = tb.y0 + static_cast<int>(row);
            for (int x = tb.x0; x < tb.x1; ++x) {
                const size_t k = row * tb.width() + (x - tb.x0);
                if (target[k]) cost[k] = dist(x, y, nnf[k].first, nnf[k].second, std::numeric_limits<float>::infinity());
            }
        });
    }

    // Une passe de PatchMatch : propagation depuis les voisins (sens alterné) puis recherche aléatoire. Les bandes de
    // 16 lignes sont indépendantes (chacune a sa suite aléatoire) : même résultat quel que soit le nombre de fils.
    void patchmatch(std::vector<std::pair<int, int>>& nnf, std::vector<float>& cost, int pass, uint64_t seed, int radius) const
    {
        constexpr int kBand = 16;
        const int dir = pass % 2 == 0 ? 1 : -1;
        const int tw = tb.width();
        const int first = tb.y0 / kBand, bands = (tb.y1 - 1) / kBand - first + 1;
        parallelFor(static_cast<size_t>(bands), [&](size_t bi) {
            const int band = first + static_cast<int>(bi);
            const int by0 = std::max(band * kBand, tb.y0), by1 = std::min((band + 1) * kBand, tb.y1);
            Rng rng(seed ^ (static_cast<uint64_t>(band) * 0x2545F4914F6CDD1Dull) ^ (static_cast<uint64_t>(pass) << 40));
            const int ys = dir > 0 ? by0 : by1 - 1, ye = dir > 0 ? by1 : by0 - 1;
            const int xs = dir > 0 ? tb.x0 : tb.x1 - 1, xe = dir > 0 ? tb.x1 : tb.x0 - 1;
            for (int y = ys; y != ye && !cancelled(); y += dir)
                for (int x = xs; x != xe; x += dir) {
                    const size_t k = static_cast<size_t>(y - tb.y0) * tw + (x - tb.x0);
                    if (!target[k]) continue;
                    const auto tryMatch = [&](int sx, int sy) {
                        if (!isValid(sx, sy) || (sx == nnf[k].first && sy == nnf[k].second)) return;
                        const float d = dist(x, y, sx, sy, cost[k]);
                        if (d < cost[k]) {
                            cost[k] = d;
                            nnf[k] = {sx, sy};
                        }
                    };
                    // Propagation
                    const int px = x - dir, py = y - dir;
                    if (px >= tb.x0 && px < tb.x1) {
                        const size_t kn = static_cast<size_t>(y - tb.y0) * tw + (px - tb.x0);
                        if (target[kn]) tryMatch(nnf[kn].first + dir, nnf[kn].second);
                    }
                    if (py >= by0 && py < by1) {
                        const size_t kn = static_cast<size_t>(py - tb.y0) * tw + (x - tb.x0);
                        if (target[kn]) tryMatch(nnf[kn].first, nnf[kn].second + dir);
                    }
                    // Recherche aléatoire, rayon divisé par deux à chaque essai
                    for (int rr = radius; rr >= 1; rr /= 2) {
                        const auto [bx, by] = nnf[k];
                        const int sx = bx + rng.range(-rr, rr), sy = by + rng.range(-rr, rr);
                        tryMatch(sx, sy);
                    }
                }
        });
    }

    // Vote : chaque pixel du trou devient la moyenne, pondérée par la ressemblance, des pixels que lui donnent les
    // pièces qui le couvrent
    void vote(const std::vector<std::pair<int, int>>& nnf, const std::vector<float>& cost, Box hb)
    {
        std::vector<float> cs;
        for (size_t k = 0; k < cost.size(); ++k)
            if (target[k] && std::isfinite(cost[k])) cs.push_back(cost[k]);
        float sigma2 = 1;
        if (!cs.empty()) {
            const size_t q = std::min(cs.size() * 3 / 4, cs.size() - 1);
            std::nth_element(cs.begin(), cs.begin() + static_cast<std::ptrdiff_t>(q), cs.end());
            sigma2 = std::max(cs[q], 1e-6f);
        }
        const int tw = tb.width();
        std::vector<float> wt(cost.size(), 0.0f);
        for (size_t k = 0; k < cost.size(); ++k)
            if (target[k] && std::isfinite(cost[k])) wt[k] = std::max(std::exp(-cost[k] / (2 * sigma2)), 1e-8f);
        // Gain et décalage de chaque pièce, calculés une fois
        std::vector<std::pair<float, float>> gb;
        if (!fit.none()) {
            gb.assign(cost.size() * ch, {1.0f, 0.0f});
            parallelFor(static_cast<size_t>(tb.height()), [&](size_t row) {
                if (cancelled()) return;
                for (int tx = 0; tx < tw; ++tx) {
                    const size_t k = row * tw + tx;
                    if (wt[k] <= 0) continue;
                    float m[kMaxCh][5];
                    const int n = moments(tb.x0 + tx, tb.y0 + static_cast<int>(row), nnf[k].first, nnf[k].second, m);
                    if (n == 0) continue;
                    for (int c = 0; c < ch; ++c) gb[k * ch + c] = fitOf(c, static_cast<float>(n), m[c][0], m[c][1], m[c][2], m[c][3]);
                }
            });
        }
        const int hw = hb.width(), hh = hb.height();
        std::vector<float> acc(static_cast<size_t>(hw) * hh * ch, 0.0f), wsum(static_cast<size_t>(hw) * hh, 0.0f);
        parallelFor(static_cast<size_t>(hh), [&](size_t row) {
            if (cancelled()) return;
            const int y = hb.y0 + static_cast<int>(row);
            for (int x = hb.x0; x < hb.x1; ++x) {
                if (!hole[static_cast<size_t>(y) * w + x]) continue;
                const size_t o = row * hw + (x - hb.x0);
                for (int ty = std::max(y - kR, 0); ty <= std::min(y + kR, h - 1); ++ty)
                    for (int tx = std::max(x - kR, 0); tx <= std::min(x + kR, w - 1); ++tx) {
                        const size_t k = static_cast<size_t>(ty - tb.y0) * tw + (tx - tb.x0);
                        if (wt[k] <= 0) continue;
                        const float* s = &img[(static_cast<size_t>(nnf[k].second + y - ty) * w + (nnf[k].first + x - tx)) * ch];
                        for (int c = 0; c < ch; ++c) acc[o * ch + c] += wt[k] * (gb.empty() ? s[c] : gb[k * ch + c].first * s[c] + gb[k * ch + c].second);
                        wsum[o] += wt[k];
                    }
            }
        });
        for (int y = hb.y0; y < hb.y1; ++y)
            for (int x = hb.x0; x < hb.x1; ++x) {
                const size_t o = static_cast<size_t>(y - hb.y0) * hw + (x - hb.x0);
                if (!hole[static_cast<size_t>(y) * w + x] || wsum[o] <= 0) continue;
                for (int c = 0; c < ch; ++c) img[(static_cast<size_t>(y) * w + x) * ch + c] = acc[o * ch + c] / wsum[o];
            }
    }
};

// Départ du niveau le plus grossier : le trou est rempli de son bord vers l'intérieur, chaque pixel prenant le centre
// de la pièce source la plus ressemblante sur ses pixels déjà connus (la première des meilleures)
void onionPeel(Level& l, int ch, Box hb, const Solver& solver)
{
    const auto& sources = solver.sources;
    const int kR = solver.kR;
    std::vector<uint8_t> known(l.hole.size());
    for (size_t i = 0; i < known.size(); ++i) known[i] = !l.hole[i] && !l.isVoid(i);
    for (;;) {
        std::vector<std::pair<int, int>> front;
        for (int y = hb.y0; y < hb.y1; ++y)
            for (int x = hb.x0; x < hb.x1; ++x) {
                if (known[static_cast<size_t>(y) * l.w + x]) continue;
                bool edge = false;
                for (int dy = -1; dy <= 1 && !edge; ++dy)
                    for (int dx = -1; dx <= 1 && !edge; ++dx) {
                        const int nx = x + dx, ny = y + dy;
                        edge = nx >= 0 && ny >= 0 && nx < l.w && ny < l.h && known[static_cast<size_t>(ny) * l.w + nx];
                    }
                if (edge) front.emplace_back(x, y);
            }
        if (front.empty()) break;
        std::vector<float> vals(front.size() * ch);
        parallelFor(front.size(), [&](size_t f) {
            if (solver.cancelled()) return;
            const auto [x, y] = front[f];
            // Les pixels connus autour : leur décalage et leurs valeurs, relevés une fois
            std::vector<std::ptrdiff_t> offs;
            std::vector<float> vals0;
            for (int dy = -kR; dy <= kR; ++dy)
                for (int dx = -kR; dx <= kR; ++dx) {
                    const int tx = x + dx, ty = y + dy;
                    if (tx < 0 || ty < 0 || tx >= l.w || ty >= l.h || !known[static_cast<size_t>(ty) * l.w + tx]) continue;
                    const float* a = &l.img[(static_cast<size_t>(ty) * l.w + tx) * ch];
                    offs.push_back((static_cast<std::ptrdiff_t>(dy) * l.w + dx) * ch);
                    vals0.insert(vals0.end(), a, a + ch);
                }
            float best = std::numeric_limits<float>::infinity();
            std::pair<int, int> pick = sources[0];
            for (const auto& s : sources) {
                const float* b = &l.img[(static_cast<size_t>(s.second) * l.w + s.first) * ch];
                const float* a = vals0.data();
                float e = 0;
                for (size_t q = 0; q < offs.size() && e < best; ++q, a += ch)
                    for (int c = 0; c < ch; ++c) e += (a[c] - b[offs[q] + c]) * (a[c] - b[offs[q] + c]);
                if (e < best) {
                    best = e;
                    pick = s;
                }
            }
            for (int c = 0; c < ch; ++c) vals[f * ch + c] = l.img[(static_cast<size_t>(pick.second) * l.w + pick.first) * ch + c];
        });
        if (solver.cancelled()) return;
        for (size_t f = 0; f < front.size(); ++f) {
            const size_t i = static_cast<size_t>(front[f].second) * l.w + front[f].first;
            for (int c = 0; c < ch; ++c) l.img[i * ch + c] = vals[f * ch + c];
            known[i] = 1;
        }
    }
}

} // namespace

// Correcteur localisé, un seul tampon. Une répétition entière doit tenir de chaque côté
// de la zone à corriger. Une ligne ou une colonne unie ne prouve pas qu’il y a un motif.
std::vector<float> repeatingPatch(int w, int h, int ch, const std::vector<float>& pixels, const std::vector<uint8_t>& hole, Rect bounds)
{
    const int margin = std::min(bounds.w, bounds.h) / 2;
    if (margin < 2 || std::max(bounds.w, bounds.h) + 2 * margin > kRefineExtent) return {};
    const Rect area{bounds.x - margin, bounds.y - margin, bounds.w + 2 * margin, bounds.h + 2 * margin};
    if (area != area.intersected({0, 0, w, h}) || ch < 2 || hole.size() != static_cast<size_t>(w) * h || pixels.size() != hole.size() * ch) return {};

    const auto index = [w](int x, int y) { return static_cast<size_t>(y) * w + x; };
    const auto* corner = pixels.data() + index(area.x, area.y) * ch;
    const auto period = [&](int length, int step) {
        for (int p = 1; p <= margin; ++p) {
            int i = p;
            for (; i < length; ++i) {
                const auto* current = corner + i * step;
                if (!std::equal(current, current + ch, current - p * step)) break;
            }
            if (i == length) return p;
        }
        return 0;
    };
    const int dx = period(area.w, ch);
    if (dx <= 1) return {};
    const int dy = period(area.h, w * ch);
    if (dy <= 1) return {};
    const auto tile = [&](int x, int y) {
        return corner + ((y - area.y) % dy * w + (x - area.x) % dx) * ch;
    };
    // Vérifier également les angles intacts du rectangle englobant, puis copier uniquement sous le tampon.
    for (int y = area.y; y < area.bottom(); ++y)
        for (int x = area.x; x < area.right(); ++x) {
            const size_t i = index(x, y);
            const auto* p = pixels.data() + i * ch;
            if (p[ch - 1] != 1 || !std::all_of(p, p + ch, [](float v) { return std::isfinite(v); })) return {};
            if (!hole[i] && !std::equal(p, p + ch, tile(x, y))) return {};
        }
    auto result = pixels;
    for (int y = bounds.y; y < bounds.bottom(); ++y)
        for (int x = bounds.x; x < bounds.right(); ++x) {
            const size_t i = index(x, y);
            if (hole[i]) std::copy_n(tile(x, y), ch, result.data() + i * ch);
        }
    return result;
}

std::vector<float> completeContent(int w, int h, int ch, const std::vector<float>& img, const std::vector<uint8_t>& hole, uint64_t seed)
{
    CompleteOptions options;
    options.seed = seed;
    return completeContent(w, h, ch, img, hole, options);
}

ColorFit ColorFit::amount(int color)
{
    if (color <= 0) return standard();
    const float c = static_cast<float>(std::min(color, 10));
    return {1 - 0.033f * c, 1 + 0.05f * c, 0.04f * c};
}

std::vector<float> fillFromContent(int w, int h, int ch, const std::vector<float>& img, const std::vector<uint8_t>& hole, ColorFit fit, uint64_t seed,
                                   const std::vector<uint8_t>* source, const std::atomic<bool>* cancel, int alpha)
{
    const auto cancelled = [&] { return cancel && cancel->load(std::memory_order_relaxed); };
    if (cancelled()) return {};
    CompleteOptions o;
    o.cancel = cancel;
    o.seed = seed;
    o.fit = fit;
    o.source = source;
    o.unadapted = alpha;
    bool whole = true; // toute la fenêtre hors du trou sert de source
    if (source)
        for (size_t i = 0; i < hole.size() && whole; ++i) whole = hole[i] || (*source)[i];
    const ColorFit d = ColorFit::standard();
    if (whole && fit.gainLo == d.gainLo && fit.gainHi == d.gainHi && fit.bias == d.bias) {
        o.radius = 5;
        std::vector<float> out = completeContent(w, h, ch, img, hole, o);
        if (cancelled()) return {};
        if (!out.empty()) return out;
        o.radius = 3;
    }
    std::vector<float> out = completeContent(w, h, ch, img, hole, o);
    if (cancelled()) return {};
    if (!out.empty()) return out;
    if (alpha >= 0 && source) {
        // La membrane remettrait dans le trou les pixels transparents écartés
        std::vector<double> sum(static_cast<size_t>(ch), 0.0);
        size_t count = 0;
        bool clear = false;
        for (size_t i = 0; i < hole.size(); ++i) {
            if (hole[i]) continue;
            const float* p = &img[i * static_cast<size_t>(ch)];
            const bool visible = p[alpha] > 0 && std::isfinite(p[alpha]);
            clear = clear || !visible;
            if (!visible || !(*source)[i]) continue;
            for (size_t c = 0; c < sum.size(); ++c) sum[c] += p[c];
            ++count;
        }
        if (clear && count > 0) {
            out = img;
            for (size_t i = 0; i < hole.size(); ++i)
                for (size_t c = 0; hole[i] && c < sum.size(); ++c) out[i * sum.size() + c] = static_cast<float>(sum[c] / static_cast<double>(count));
            return out;
        }
    }
    return membraneFill(w, h, ch, img, hole);
}

std::vector<float> completeContent(int w, int h, int ch, const std::vector<float>& img, const std::vector<uint8_t>& hole,
                                   const CompleteOptions& options, const FillProgress& progress)
{
    const auto cancelled = [&] { return options.cancel && options.cancel->load(std::memory_order_relaxed); };
    if (cancelled()) return {};
    if (w <= 0 || h <= 0 || ch <= 0 || ch > kMaxCh) return img;
    const uint64_t seed = options.seed;
    const int kPatch = 2 * options.radius + 1;
    std::vector<Level> levels(1);
    levels[0] = {w, h, img, hole, {}, {}};
    if (options.source || options.voids) {
        levels[0].barred.assign(hole.size(), 0);
        for (size_t i = 0; i < hole.size(); ++i)
            levels[0].barred[i] = !hole[i] && ((options.source && !(*options.source)[i]) || (options.voids && (*options.voids)[i]));
    }
    if (options.voids) levels[0].voids = *options.voids;
    Box hb0 = holeBounds(levels[0]);
    if (hb0.empty()) return img;
    // Pyramide : jusqu'à un trou d'environ quatre pièces. C'est l'épaisseur d'un trou mince qui compte, pas sa longueur : elle
    // s'arrête à deux pièces. Plus loin, l'entourage n'est qu'un flou, et ce qui lui ressemble laisse l'ombre de l'objet
    std::vector<Box> boxes{hb0};
    std::vector<int> exts{std::max(hb0.width(), hb0.height())};
    const int thickness = holeThickness(levels[0], hb0);
    const bool thin = static_cast<int64_t>(thickness) * kThinRatio <= exts[0];
    if (thin) exts[0] = thickness;
    while (exts.back() > (thin ? 2 : 4) * kPatch && levels.back().w / 2 >= 3 * kPatch && levels.back().h / 2 >= 3 * kPatch) {
        if (cancelled()) return {};
        levels.push_back(downsample(levels.back(), ch));
        boxes.push_back(holeBounds(levels.back()));
        exts.push_back((exts.back() + 1) / 2);
    }
    const int nlev = static_cast<int>(levels.size());
    // Pondérer les passes par la surface à remplir à chaque niveau de la pyramide.
    const auto iterations = [&](int li) {
        if (li == nlev - 1) return std::pair{kEmIters, kPmIters};
        if (exts[size_t(li)] > kRefineExtent) return std::pair{1, 1};
        return std::pair{std::max(kEmIters >> (nlev - 1 - li), kMinEmIters), kPmIters};
    };
    double total = 0, done = 0;
    if (progress) {
        for (int li = 0; li < nlev; ++li) {
            const auto [em, pm] = iterations(li);
            const Box b = boxes[size_t(li)];
            if (!b.empty()) total += double(b.width()) * b.height() * em * (pm + 1);
        }
    }
    std::vector<std::pair<int, int>> prevField;
    Box prevTb;
    int prevW = 0;
    for (int li = nlev - 1; li >= 0; --li) {
        if (cancelled()) return {};
        Level& l = levels[static_cast<size_t>(li)];
        const Box hb = boxes[static_cast<size_t>(li)];
        if (hb.empty()) continue;
        const auto [em, pmIters] = iterations(li);
        const auto advance = [&](int passes) {
            if (!progress || cancelled()) return;
            done += double(hb.width()) * hb.height() * passes;
            progress(int(100 * done / total));
        };
        Solver solver(l, ch, hb, options);
        if (solver.sources.empty()) {
            if (li == 0) return {};
            // Rien à recopier à ce niveau : une membrane, puis on passe au niveau plus fin
            fillWithMembrane(l, ch, options.radius, thin);
            advance(em * (pmIters + 1));
            prevField.clear();
            continue;
        }
        Rng rng(seed ^ (static_cast<uint64_t>(li) << 20));
        const bool coarsest = li == nlev - 1;
        if (coarsest) {
            if (!thin || peelAffordable(l, solver.sources.size())) onionPeel(l, ch, hb, solver);
            else fillWithMembrane(l, ch, options.radius, thin);
            if (cancelled()) return {};
        } else {
            // Pixels du niveau plus grossier
            const Level& c = levels[static_cast<size_t>(li + 1)];
            for (int y = hb.y0; y < hb.y1; ++y)
                for (int x = hb.x0; x < hb.x1; ++x)
                    if (l.hole[static_cast<size_t>(y) * l.w + x]) {
                        const int sx = std::min(x / 2, c.w - 1), sy = std::min(y / 2, c.h - 1);
                        for (int k = 0; k < ch; ++k) l.img[(static_cast<size_t>(y) * l.w + x) * ch + k] = c.img[(static_cast<size_t>(sy) * c.w + sx) * ch + k];
                    }
        }
        // Correspondances de départ : celles du niveau grossier, doublées, sinon au hasard
        const Box tb = solver.tb;
        const int tw = tb.width();
        std::vector<std::pair<int, int>> nnf(static_cast<size_t>(tw) * tb.height());
        bool upsampled = false;
        for (int y = tb.y0; y < tb.y1; ++y)
            for (int x = tb.x0; x < tb.x1; ++x) {
                const size_t k = static_cast<size_t>(y - tb.y0) * tw + (x - tb.x0);
                if (!solver.target[k]) continue; // le hasard ne sert qu'aux cibles, comme dans PhotoCraft
                bool set = false;
                if (!prevField.empty()) {
                    const int cx = x / 2, cy = y / 2;
                    if (cx >= prevTb.x0 && cx < prevTb.x1 && cy >= prevTb.y0 && cy < prevTb.y1) {
                        const auto m = prevField[static_cast<size_t>(cy - prevTb.y0) * prevW + (cx - prevTb.x0)];
                        if (m.first != std::numeric_limits<int>::min()) {
                            const int sx = m.first * 2 + (x & 1), sy = m.second * 2 + (y & 1);
                            if (solver.isValid(sx, sy)) {
                                nnf[k] = {sx, sy};
                                set = upsampled = true;
                            }
                        }
                    }
                }
                if (!set) nnf[k] = solver.sources[static_cast<size_t>(rng.next() % solver.sources.size())];
            }
        std::vector<float> cost(nnf.size(), std::numeric_limits<float>::infinity());
        if (upsampled) {
            solver.costs(nnf, cost);
            if (cancelled()) return {};
            solver.vote(nnf, cost, hb);
        }
        const bool refineOnly = !coarsest && exts[static_cast<size_t>(li)] > kRefineExtent;
        const int fullSearch = std::max(l.w, l.h);
        for (int it = 0; it < em; ++it) {
            if (cancelled()) return {};
            solver.costs(nnf, cost);
            const int radius = refineOnly ? 2 : (coarsest || it == 0) ? fullSearch : std::min(4 * kPatch, fullSearch);
            for (int pass = 0; pass < pmIters; ++pass) {
                if (cancelled()) return {};
                solver.patchmatch(nnf, cost, pass + it * pmIters, seed + static_cast<uint64_t>(li * 1000 + it), radius);
                advance(1);
            }
            if (cancelled()) return {};
            solver.vote(nnf, cost, hb);
            advance(1);
        }
        if (cancelled()) return {};
        prevField.assign(nnf.size(), {std::numeric_limits<int>::min(), 0});
        for (size_t k = 0; k < nnf.size(); ++k)
            if (solver.target[k]) prevField[k] = nnf[k];
        prevTb = tb;
        prevW = tw;
    }
    return levels[0].img;
}

} // namespace img

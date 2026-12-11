#include "inpaint.h"

#include "heal.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace img {

namespace {

constexpr int kR = 3;               // rayon des pièces (7 × 7)
constexpr int kPatch = 2 * kR + 1;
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

// Réduction de moitié : moyenne des enfants connus ; un pixel est dans le trou si l'un de ses enfants l'est
Level downsample(const Level& l, int ch)
{
    Level d;
    d.w = (l.w + 1) / 2;
    d.h = (l.h + 1) / 2;
    d.img.assign(static_cast<size_t>(d.w) * d.h * ch, 0.0f);
    d.hole.assign(static_cast<size_t>(d.w) * d.h, 0);
    for (int y = 0; y < d.h; ++y)
        for (int x = 0; x < d.w; ++x) {
            const size_t o = static_cast<size_t>(y) * d.w + x;
            float n = 0;
            bool hole = false;
            for (int k = 0; k < 4; ++k) {
                const int sx = x * 2 + (k & 1), sy = y * 2 + (k >> 1);
                if (sx >= l.w || sy >= l.h) continue;
                const size_t si = static_cast<size_t>(sy) * l.w + sx;
                if (l.hole[si]) {
                    hole = true;
                    continue;
                }
                for (int c = 0; c < ch; ++c) d.img[o * ch + c] += l.img[si * ch + c];
                n += 1;
            }
            if (n > 0)
                for (int c = 0; c < ch; ++c) d.img[o * ch + c] /= n;
            d.hole[o] = hole;
        }
    return d;
}

// Solveur d'un niveau : correspondances (NNF) des centres cibles vers des centres sources
struct Solver {
    const int w, h, ch;
    std::vector<float>& img;
    const std::vector<uint8_t>& hole;
    Box tb;                         // centres cibles possibles (trou agrandi de kR)
    std::vector<uint8_t> valid;     // centre source : pièce entière dans l'image, sans pixel du trou
    std::vector<std::pair<int, int>> sources;
    std::vector<uint8_t> target;    // par case de tb : sa pièce touche le trou

    Solver(int w_, int h_, int ch_, std::vector<float>& img_, const std::vector<uint8_t>& hole_, Box hb)
        : w(w_), h(h_), ch(ch_), img(img_), hole(hole_)
    {
        tb = {std::max(hb.x0 - kR, 0), std::max(hb.y0 - kR, 0), std::min(hb.x1 + kR, w), std::min(hb.y1 + kR, h)};
        // Table intégrale du trou
        std::vector<uint32_t> s(static_cast<size_t>(w + 1) * (h + 1), 0);
        for (int y = 0; y < h; ++y) {
            uint32_t row = 0;
            for (int x = 0; x < w; ++x) {
                row += hole[static_cast<size_t>(y) * w + x];
                s[static_cast<size_t>(y + 1) * (w + 1) + x + 1] = s[static_cast<size_t>(y) * (w + 1) + x + 1] + row;
            }
        }
        const auto count = [&](int x0, int y0, int x1, int y1) {
            x0 = std::max(x0, 0), y0 = std::max(y0, 0), x1 = std::min(x1, w), y1 = std::min(y1, h);
            if (x1 <= x0 || y1 <= y0) return 0u;
            const size_t w1 = static_cast<size_t>(w) + 1;
            return s[y1 * w1 + x1] + s[y0 * w1 + x0] - s[y0 * w1 + x1] - s[y1 * w1 + x0];
        };
        valid.assign(static_cast<size_t>(w) * h, 0);
        for (int y = kR; y < h - kR; ++y)
            for (int x = kR; x < w - kR; ++x)
                if (count(x - kR, y - kR, x + kR + 1, y + kR + 1) == 0) {
                    valid[static_cast<size_t>(y) * w + x] = 1;
                    sources.emplace_back(x, y);
                }
        target.assign(static_cast<size_t>(tb.width()) * tb.height(), 0);
        for (int y = tb.y0; y < tb.y1; ++y)
            for (int x = tb.x0; x < tb.x1; ++x)
                target[static_cast<size_t>(y - tb.y0) * tb.width() + (x - tb.x0)] = count(x - kR, y - kR, x + kR + 1, y + kR + 1) > 0;
    }

    // Écart moyen entre la pièce de (tx, ty) et celle de (sx, sy), sur les pixels de la cible dans l'image ;
    // abandon dès que cutoff est dépassé
    float dist(int tx, int ty, int sx, int sy, float cutoff) const
    {
        float e = 0;
        int n = 0;
        for (int dy = -kR; dy <= kR; ++dy) {
            const int y = ty + dy;
            if (y < 0 || y >= h) continue;
            for (int dx = -kR; dx <= kR; ++dx) {
                const int x = tx + dx;
                if (x < 0 || x >= w) continue;
                const float* a = &img[(static_cast<size_t>(y) * w + x) * ch];
                const float* b = &img[(static_cast<size_t>(sy + dy) * w + (sx + dx)) * ch];
                for (int c = 0; c < ch; ++c) e += (a[c] - b[c]) * (a[c] - b[c]);
                ++n;
            }
            if (n > 0 && e / static_cast<float>(kPatch * kPatch) > cutoff) return std::numeric_limits<float>::infinity();
        }
        return n > 0 ? e / static_cast<float>(n) : std::numeric_limits<float>::infinity();
    }

    bool isValid(int x, int y) const { return x >= 0 && y >= 0 && x < w && y < h && valid[static_cast<size_t>(y) * w + x]; }

    void costs(const std::vector<std::pair<int, int>>& nnf, std::vector<float>& cost) const
    {
        for (int y = tb.y0; y < tb.y1; ++y)
            for (int x = tb.x0; x < tb.x1; ++x) {
                const size_t k = static_cast<size_t>(y - tb.y0) * tb.width() + (x - tb.x0);
                if (target[k]) cost[k] = dist(x, y, nnf[k].first, nnf[k].second, std::numeric_limits<float>::infinity());
            }
    }

    // Une passe de PatchMatch : propagation depuis les voisins (sens alterné) puis recherche aléatoire
    void patchmatch(std::vector<std::pair<int, int>>& nnf, std::vector<float>& cost, int pass, Rng& rng, int radius) const
    {
        const bool fwd = pass % 2 == 0;
        const int dir = fwd ? 1 : -1;
        const int ys = fwd ? tb.y0 : tb.y1 - 1, ye = fwd ? tb.y1 : tb.y0 - 1;
        const int xs = fwd ? tb.x0 : tb.x1 - 1, xe = fwd ? tb.x1 : tb.x0 - 1;
        const int tw = tb.width();
        for (int y = ys; y != ye; y += dir)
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
                if (py >= tb.y0 && py < tb.y1) {
                    const size_t kn = static_cast<size_t>(py - tb.y0) * tw + (x - tb.x0);
                    if (target[kn]) tryMatch(nnf[kn].first, nnf[kn].second + dir);
                }
                // Recherche aléatoire, rayon divisé par deux à chaque essai
                for (int rr = radius; rr >= 1; rr /= 2) {
                    const int sx = nnf[k].first + rng.range(-rr, rr), sy = nnf[k].second + rng.range(-rr, rr);
                    tryMatch(sx, sy);
                }
            }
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
        const int hw = hb.width(), hh = hb.height();
        std::vector<float> acc(static_cast<size_t>(hw) * hh * ch, 0.0f), wsum(static_cast<size_t>(hw) * hh, 0.0f);
        for (int ty = tb.y0; ty < tb.y1; ++ty)
            for (int tx = tb.x0; tx < tb.x1; ++tx) {
                const size_t k = static_cast<size_t>(ty - tb.y0) * tw + (tx - tb.x0);
                if (wt[k] <= 0) continue;
                const auto [sx, sy] = nnf[k];
                for (int dy = -kR; dy <= kR; ++dy) {
                    const int y = ty + dy;
                    if (y < hb.y0 || y >= hb.y1) continue;
                    for (int dx = -kR; dx <= kR; ++dx) {
                        const int x = tx + dx;
                        if (x < hb.x0 || x >= hb.x1 || !hole[static_cast<size_t>(y) * w + x]) continue;
                        const size_t o = static_cast<size_t>(y - hb.y0) * hw + (x - hb.x0);
                        const float* s = &img[(static_cast<size_t>(sy + dy) * w + (sx + dx)) * ch];
                        for (int c = 0; c < ch; ++c) acc[o * ch + c] += wt[k] * s[c];
                        wsum[o] += wt[k];
                    }
                }
            }
        for (int y = hb.y0; y < hb.y1; ++y)
            for (int x = hb.x0; x < hb.x1; ++x) {
                const size_t o = static_cast<size_t>(y - hb.y0) * hw + (x - hb.x0);
                if (!hole[static_cast<size_t>(y) * w + x] || wsum[o] <= 0) continue;
                for (int c = 0; c < ch; ++c) img[(static_cast<size_t>(y) * w + x) * ch + c] = acc[o * ch + c] / wsum[o];
            }
    }
};

// Départ du niveau le plus grossier : le trou est rempli de son bord vers l'intérieur, chaque pixel prenant le centre
// de la pièce source la plus ressemblante sur ses pixels déjà connus
void onionPeel(Level& l, int ch, Box hb, const std::vector<std::pair<int, int>>& sources, Rng& rng)
{
    std::vector<uint8_t> known(l.hole.size());
    for (size_t i = 0; i < known.size(); ++i) known[i] = !l.hole[i];
    const size_t tries = std::min<size_t>(sources.size(), 400);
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
        for (size_t f = 0; f < front.size(); ++f) {
            const auto [x, y] = front[f];
            float best = std::numeric_limits<float>::infinity();
            std::pair<int, int> pick = sources[0];
            const auto eval = [&](std::pair<int, int> s) {
                float e = 0;
                int n = 0;
                for (int dy = -kR; dy <= kR; ++dy)
                    for (int dx = -kR; dx <= kR; ++dx) {
                        const int tx = x + dx, ty = y + dy;
                        if (tx < 0 || ty < 0 || tx >= l.w || ty >= l.h || !known[static_cast<size_t>(ty) * l.w + tx]) continue;
                        const float* a = &l.img[(static_cast<size_t>(ty) * l.w + tx) * ch];
                        const float* b = &l.img[(static_cast<size_t>(s.second + dy) * l.w + (s.first + dx)) * ch];
                        for (int c = 0; c < ch; ++c) e += (a[c] - b[c]) * (a[c] - b[c]);
                        ++n;
                    }
                if (n == 0) return;
                e /= static_cast<float>(n);
                if (e < best) {
                    best = e;
                    pick = s;
                }
            };
            if (tries == sources.size()) {
                for (const auto& s : sources) eval(s);
            } else {
                for (size_t t = 0; t < tries; ++t) eval(sources[static_cast<size_t>(rng.next() % sources.size())]);
            }
            for (int c = 0; c < ch; ++c) vals[f * ch + c] = l.img[(static_cast<size_t>(pick.second) * l.w + pick.first) * ch + c];
        }
        for (size_t f = 0; f < front.size(); ++f) {
            const size_t i = static_cast<size_t>(front[f].second) * l.w + front[f].first;
            for (int c = 0; c < ch; ++c) l.img[i * ch + c] = vals[f * ch + c];
            known[i] = 1;
        }
    }
}

} // namespace

std::vector<float> completeContent(int w, int h, int ch, const std::vector<float>& img, const std::vector<uint8_t>& hole, uint64_t seed)
{
    if (w <= 0 || h <= 0 || ch <= 0) return img;
    std::vector<Level> levels(1);
    levels[0] = {w, h, img, hole};
    Box hb0 = holeBounds(levels[0]);
    if (hb0.empty()) return img;
    // Pyramide : jusqu'à un trou d'environ quatre pièces
    std::vector<Box> boxes{hb0};
    std::vector<int> exts{std::max(hb0.width(), hb0.height())};
    while (exts.back() > 4 * kPatch && levels.back().w / 2 >= 3 * kPatch && levels.back().h / 2 >= 3 * kPatch) {
        levels.push_back(downsample(levels.back(), ch));
        boxes.push_back(holeBounds(levels.back()));
        exts.push_back((exts.back() + 1) / 2);
    }
    const int nlev = static_cast<int>(levels.size());
    std::vector<std::pair<int, int>> prevField;
    Box prevTb;
    int prevW = 0;
    for (int li = nlev - 1; li >= 0; --li) {
        Level& l = levels[static_cast<size_t>(li)];
        const Box hb = boxes[static_cast<size_t>(li)];
        if (hb.empty()) continue;
        Solver solver(l.w, l.h, ch, l.img, l.hole, hb);
        if (solver.sources.empty()) {
            if (li == 0) return {};
            // Rien à recopier à ce niveau : une membrane, puis on passe au niveau plus fin
            l.img = membraneFill(l.w, l.h, ch, l.img, l.hole);
            prevField.clear();
            continue;
        }
        Rng rng(seed ^ (static_cast<uint64_t>(li) << 20));
        const bool coarsest = li == nlev - 1;
        if (coarsest) {
            onionPeel(l, ch, hb, solver.sources, rng);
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
            solver.vote(nnf, cost, hb);
        }
        const bool refineOnly = !coarsest && exts[static_cast<size_t>(li)] > kRefineExtent;
        const int em = coarsest ? kEmIters : refineOnly ? 1 : std::max(kEmIters >> (nlev - 1 - li), kMinEmIters);
        const int pmIters = refineOnly ? 1 : kPmIters;
        const int fullSearch = std::max(l.w, l.h);
        for (int it = 0; it < em; ++it) {
            solver.costs(nnf, cost);
            const int radius = refineOnly ? 2 : (coarsest || it == 0) ? fullSearch : std::min(4 * kPatch, fullSearch);
            Rng pm(seed + static_cast<uint64_t>(li * 1000 + it));
            for (int pass = 0; pass < pmIters; ++pass) solver.patchmatch(nnf, cost, pass + it * pmIters, pm, radius);
            solver.vote(nnf, cost, hb);
        }
        prevField.assign(nnf.size(), {std::numeric_limits<int>::min(), 0});
        for (size_t k = 0; k < nnf.size(); ++k)
            if (solver.target[k]) prevField[k] = nnf[k];
        prevTb = tb;
        prevW = tw;
    }
    return levels[0].img;
}

} // namespace img

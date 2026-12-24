#include "nonlocal.h"

#include "heal.h"
#include "parallel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace img {

namespace {

constexpr int kRadius = 3, kSide = 2 * kRadius + 1; // des pièces de 7 pixels
constexpr float kLambda = 50;                       // poids des descripteurs de texture face à la couleur
constexpr int kIterations = 10, kPasses = 2;
constexpr float kTolerance = 0.1f / 255.0f;
constexpr float kNever = std::numeric_limits<float>::infinity();
constexpr size_t kParallel = 128 * 128; // en dessous, lancer des fils coûte plus que calculer

struct Rng { // SplitMix64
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

struct Cell {
    int x = 0, y = 0;
    bool operator==(const Cell&) const = default;
};

// fn(i) pour i de 0 à n - 1, par paquets, réparti si la grille est grande
template <class F> void each(size_t n, bool spread, F fn)
{
    constexpr size_t kPack = 256;
    if (!spread) {
        for (size_t i = 0; i < n; ++i) fn(i);
        return;
    }
    parallelFor((n + kPack - 1) / kPack, [&](size_t p) {
        for (size_t i = p * kPack; i < std::min(n, (p + 1) * kPack); ++i) fn(i);
    });
}

// Le trou élargi de r cases en carré
std::vector<uint8_t> grown(int w, int h, const std::vector<uint8_t>& m, int r)
{
    const auto spread = [r](int count, auto at, auto set) {
        int last = -r - 1; // dernière case pleine rencontrée
        for (int i = 0; i < std::min(r, count); ++i)
            if (at(i)) last = i;
        for (int i = 0; i < count; ++i) {
            if (i + r < count && at(i + r)) last = i + r;
            if (last >= i - r) set(i);
        }
    };
    std::vector<uint8_t> across(m.size(), 0), out(m.size(), 0);
    const auto width = static_cast<size_t>(w);
    for (int y = 0; y < h; ++y) {
        const size_t row = static_cast<size_t>(y) * width;
        spread(w, [&](int x) { return m[row + static_cast<size_t>(x)] != 0; }, [&](int x) { across[row + static_cast<size_t>(x)] = 1; });
    }
    for (size_t x = 0; x < width; ++x)
        spread(h, [&](int y) { return across[static_cast<size_t>(y) * width + x] != 0; }, [&](int y) { out[static_cast<size_t>(y) * width + x] = 1; });
    return out;
}

// Un niveau de la pyramide : cha valeurs par case, la couleur puis les deux descripteurs
struct Level {
    int w = 0, h = 0;
    std::vector<float> img;
    std::vector<uint8_t> hole;
    size_t at(int x, int y) const { return static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x); }
};

// Les centres des pièces entièrement connues
void validSources(const Level& l, std::vector<uint8_t>& valid, std::vector<Cell>& list)
{
    valid.assign(l.hole.size(), 0);
    list.clear();
    if (l.w < kSide || l.h < kSide) return;
    const auto near = grown(l.w, l.h, l.hole, kRadius);
    for (int y = kRadius; y < l.h - kRadius; ++y)
        for (int x = kRadius; x < l.w - kRadius; ++x)
            if (!near[l.at(x, y)]) {
                valid[l.at(x, y)] = 1;
                list.push_back({x, y});
            }
}

// La moyenne de |∂| de la moyenne des couches, sur une fenêtre de side cases, entre cases connues seulement. Zéro dans le trou
std::vector<float> textureFeature(int w, int h, const std::vector<float>& gray, const std::vector<uint8_t>& hole, int side, int dx, int dy)
{
    const auto width = static_cast<size_t>(w), w1 = width + 1;
    std::vector<double> sum(w1 * (static_cast<size_t>(h) + 1), 0.0);
    std::vector<uint32_t> count(sum.size(), 0);
    for (int y = 0; y < h; ++y) {
        double rowSum = 0;
        uint32_t rowCount = 0;
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * width + static_cast<size_t>(x);
            if (x + dx < w && y + dy < h) {
                const size_t j = i + static_cast<size_t>(dy) * width + static_cast<size_t>(dx);
                if (!hole[i] && !hole[j]) {
                    rowSum += std::fabs(gray[j] - gray[i]);
                    ++rowCount;
                }
            }
            const size_t o = (static_cast<size_t>(y) + 1) * w1 + static_cast<size_t>(x) + 1;
            sum[o] = sum[o - w1] + rowSum;
            count[o] = count[o - w1] + rowCount;
        }
    }
    const int half = side / 2;
    std::vector<float> out(width * static_cast<size_t>(h), 0.0f);
    parallelRows(h, out.size(), [&](int y) {
        const size_t y0 = static_cast<size_t>(std::max(0, y - half)) * w1, y1 = static_cast<size_t>(std::min(h, y + half + 1)) * w1;
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * width + static_cast<size_t>(x);
            if (hole[i]) continue;
            const auto x0 = static_cast<size_t>(std::max(0, x - half)), x1 = static_cast<size_t>(std::min(w, x + half + 1));
            const uint32_t n = count[y1 + x1] + count[y0 + x0] - count[y0 + x1] - count[y1 + x0];
            if (n) out[i] = static_cast<float>((sum[y1 + x1] + sum[y0 + x0] - sum[y0 + x1] - sum[y1 + x0]) / n);
        }
    });
    return out;
}

// Le niveau suivant : couleurs par un flou de 3 × 3 des cases connues, descripteurs d'une case sur deux (les flouter les
// effacerait), et dans le trou dès qu'une des quatre cases couvertes y est
Level reduced(const Level& l, size_t cha, size_t ch)
{
    static constexpr std::array<float, 3> kernel{0.6412f, 0.8007f, 0.6412f};
    Level out{(l.w + 1) / 2, (l.h + 1) / 2, {}, {}};
    out.hole.assign(static_cast<size_t>(out.w) * static_cast<size_t>(out.h), 0);
    out.img.assign(out.hole.size() * cha, 0.0f);
    parallelRows(out.h, l.hole.size(), [&](int y) {
        for (int x = 0; x < out.w; ++x) {
            const int fx = x * 2, fy = y * 2;
            const size_t i = out.at(x, y);
            for (int dy = 0; dy < 2; ++dy)
                for (int dx = 0; dx < 2; ++dx)
                    if (fx + dx < l.w && fy + dy < l.h && l.hole[l.at(fx + dx, fy + dy)]) out.hole[i] = 1;
            float* o = &out.img[i * cha];
            float weight = 0;
            for (int ky = 0; ky < 3; ++ky)
                for (int kx = 0; kx < 3; ++kx) {
                    const int sx = fx + kx - 1, sy = fy + ky - 1;
                    if (sx < 0 || sy < 0 || sx >= l.w || sy >= l.h || l.hole[l.at(sx, sy)]) continue;
                    const float k = kernel[static_cast<size_t>(kx)] * kernel[static_cast<size_t>(ky)];
                    const float* s = &l.img[l.at(sx, sy) * cha];
                    for (size_t c = 0; c < ch; ++c) o[c] += s[c] * k;
                    weight += k;
                }
            if (weight > 0)
                for (size_t c = 0; c < ch; ++c) o[c] /= weight;
            const float* s = &l.img[l.at(fx, fy) * cha];
            for (size_t c = ch; c < cha; ++c) o[c] = s[c];
        }
    });
    return out;
}

// ⌈log2(2 · épaisseur / côté d'une pièce)⌉ niveaux : selon l'épaisseur du trou et non son étendue, un long trait mince reste
// aux échelles fines. Le plus grossier garde au moins trois pièces de côté
int levelCount(int w, int h, const std::vector<uint8_t>& hole)
{
    const int thick = std::min(holeRadius(w, h, hole), 1 << 20);
    const int want = static_cast<int>(std::max(1.0, std::ceil(std::log2(2.0 * thick / kSide))));
    int levels = 1;
    while (levels < want && w / 2 >= 3 * kSide && h / 2 >= 3 * kSide) {
        w = (w + 1) / 2;
        h = (h + 1) / 2;
        ++levels;
    }
    return levels;
}

float upperQuartile(std::vector<float>& costs)
{
    if (costs.empty()) return 1;
    const size_t k = std::min(costs.size() * 3 / 4, costs.size() - 1);
    std::nth_element(costs.begin(), costs.begin() + static_cast<std::ptrdiff_t>(k), costs.end());
    return std::max(costs[k], 1e-6f);
}

float voteWeight(float cost, float sigma2) { return std::max(std::exp(-cost / (2 * sigma2)), 1e-8f); }

// Une case du trou, celle qu'elle copie, et l'écart de la pièce qui l'a choisie
struct Copied {
    size_t to, from;
    float cost;
};

// La recherche et la reconstruction d'un niveau
class Solver {
public:
    Solver(const Level& level, int channels)
        : l(level), cha(static_cast<size_t>(channels) + 2), ch(static_cast<size_t>(channels)), spread(level.hole.size() >= kParallel)
    {
        validSources(l, valid, sources);
        const auto wanted = grown(l.w, l.h, l.hole, kRadius);
        target = wanted;
        for (size_t i = 0; i < wanted.size(); ++i) {
            if (wanted[i]) targets.push_back(i);
            if (l.hole[i]) holes.push_back(i);
        }
    }

    bool idle() const { return sources.empty(); }
    const std::vector<float>& image() const { return l.img; }
    bool isTarget(size_t i) const { return target[i] != 0; }
    bool isValid(Cell c) const { return c.x >= 0 && c.y >= 0 && c.x < l.w && c.y < l.h && valid[l.at(c.x, c.y)]; }
    Cell randomSource(Rng& rng) const { return sources[rng.next() % sources.size()]; }

    // Une passe de PatchMatch par bandes de lignes : la propagation reste dans une bande
    void patchMatch(std::vector<Cell>& match, std::vector<float>& cost, int pass, uint64_t seed, int radius) const
    {
        static constexpr int kBand = 16;
        const bool reverse = pass % 2 == 1;
        const int step = reverse ? -1 : 1;
        const auto band = [&](size_t b) {
            Rng rng(seed ^ (static_cast<uint64_t>(b) * 0x2545F4914F6CDD1Dull) ^ (static_cast<uint64_t>(pass) << 40));
            const int top = static_cast<int>(b) * kBand, rows = std::min(kBand, l.h - top);
            for (int ry = 0; ry < rows; ++ry) {
                const int ly = reverse ? rows - 1 - ry : ry, y = top + ly;
                for (int rx = 0; rx < l.w; ++rx) {
                    const int x = reverse ? l.w - 1 - rx : rx;
                    const size_t i = l.at(x, y);
                    if (!target[i]) continue;
                    Cell best = match[i];
                    float least = cost[i];
                    const auto attempt = [&](Cell c) {
                        if (c == best || !isValid(c)) return;
                        const float d = distance({x, y}, c, least);
                        if (d < least) {
                            best = c;
                            least = d;
                        }
                    };
                    if (const int nx = x - step; nx >= 0 && nx < l.w) {
                        const Cell c = match[l.at(nx, y)];
                        attempt({c.x + step, c.y});
                    }
                    if (const int ny = ly - step; ny >= 0 && ny < rows) {
                        const Cell c = match[l.at(x, top + ny)];
                        attempt({c.x, c.y + step});
                    }
                    for (int r = radius; r >= 1; r /= 2) {
                        const int dx = rng.range(-r, r), dy = rng.range(-r, r);
                        attempt({best.x + dx, best.y + dy});
                    }
                    match[i] = best;
                    cost[i] = least;
                }
            }
        };
        const auto bands = static_cast<size_t>((l.h + kBand - 1) / kBand);
        if (spread) parallelFor(bands, band);
        else
            for (size_t b = 0; b < bands; ++b) band(b);
    }

    void refreshCosts(const std::vector<Cell>& match, std::vector<float>& cost) const
    {
        each(targets.size(), spread, [&](size_t k) {
            const size_t i = targets[k];
            cost[i] = distance(cellOf(i), match[i], kNever);
        });
    }

    // Le trou refait par le vote pondéré des pièces qui se recouvrent (uniform : poids égaux). Rend le changement moyen des couleurs
    float vote(const std::vector<Cell>& match, const std::vector<float>& cost, bool uniform)
    {
        std::vector<float> costs;
        costs.reserve(targets.size());
        for (size_t i : targets)
            if (std::isfinite(cost[i])) costs.push_back(cost[i]);
        const float sigma2 = upperQuartile(costs);
        std::vector<float> fresh(holes.size() * cha, 0.0f);
        std::vector<uint8_t> found(holes.size(), 0);
        each(holes.size(), spread, [&](size_t k) {
            float* const o = &fresh[k * cha];
            float sum = 0;
            around(holes[k], match, cost, [&](size_t s, float c) {
                const float weight = uniform ? 1.0f : voteWeight(c, sigma2);
                const float* const p = &l.img[s * cha];
                for (size_t q = 0; q < cha; ++q) o[q] += p[q] * weight;
                sum += weight;
            });
            if (sum <= 0) return;
            found[k] = 1;
            for (size_t q = 0; q < cha; ++q) o[q] /= sum;
        });
        double change = 0;
        size_t n = 0;
        for (size_t k = 0; k < holes.size(); ++k) {
            if (!found[k]) continue;
            float* const p = &l.img[holes[k] * cha];
            for (size_t c = 0; c < ch; ++c) change += std::fabs(fresh[k * cha + c] - p[c]);
            n += ch;
            std::copy_n(&fresh[k * cha], cha, p);
        }
        return n ? static_cast<float>(change / static_cast<double>(n)) : 0;
    }

    // La reconstruction finale : chaque case copie celle de la meilleure pièce qui la couvre, et garde ainsi le grain de sa source
    std::vector<Copied> copyBest(const std::vector<Cell>& match, const std::vector<float>& cost)
    {
        std::vector<Copied> all(holes.size());
        each(holes.size(), spread, [&](size_t k) {
            Copied best{holes[k], 0, kNever};
            around(holes[k], match, cost, [&](size_t s, float c) {
                if (c < best.cost) best = {holes[k], s, c};
            });
            all[k] = best;
        });
        std::erase_if(all, [](const Copied& c) { return !std::isfinite(c.cost); });
        for (const Copied& c : all) std::copy_n(&l.img[c.from * cha], cha, &l.img[c.to * cha]);
        return all;
    }

    void blendSeams(const std::vector<Copied>& copied, float textureScale);
    void fuseSeams(const std::vector<Copied>& copied, float textureScale, int iterations);
    void peel(std::vector<Cell>& match, std::vector<uint8_t>& has, uint64_t seed);

private:
    Cell cellOf(size_t i) const { return {static_cast<int>(i % static_cast<size_t>(l.w)), static_cast<int>(i / static_cast<size_t>(l.w))}; }
    bool inside(int x, int y) const { return x >= 0 && y >= 0 && x < l.w && y < l.h; }

    // La moyenne des carrés des écarts entre la pièce de t (coupée au bord de la grille) et celle de s ; infini dès qu'elle ne
    // peut plus passer sous limit
    float distance(Cell t, Cell s, float limit) const
    {
        const float most = limit * (static_cast<float>(kSide * kSide) * static_cast<float>(cha));
        const int x0 = std::max(-kRadius, -t.x), x1 = std::min(kRadius, l.w - 1 - t.x);
        const int y0 = std::max(-kRadius, -t.y), y1 = std::min(kRadius, l.h - 1 - t.y);
        const size_t run = static_cast<size_t>(x1 - x0 + 1) * cha;
        float sum = 0;
        for (int dy = y0; dy <= y1; ++dy) {
            const float* a = &l.img[l.at(t.x + x0, t.y + dy) * cha];
            const float* b = &l.img[l.at(s.x + x0, s.y + dy) * cha];
            for (size_t q = 0; q < run; ++q) {
                const float d = a[q] - b[q];
                sum += d * d;
            }
            if (sum > most) return kNever;
        }
        return sum / static_cast<float>(run * static_cast<size_t>(y1 - y0 + 1));
    }

    // Les cases que les pièces couvrant la case i lui proposent, avec l'écart de chacune
    template <class F> void around(size_t i, const std::vector<Cell>& match, const std::vector<float>& cost, F fn) const
    {
        const Cell p = cellOf(i);
        for (int dy = -kRadius; dy <= kRadius; ++dy)
            for (int dx = -kRadius; dx <= kRadius; ++dx) {
                if (!inside(p.x + dx, p.y + dy)) continue;
                const size_t t = l.at(p.x + dx, p.y + dy);
                if (!target[t] || !std::isfinite(cost[t])) continue;
                const Cell s{match[t].x - dx, match[t].y - dy};
                if (inside(s.x, s.y)) fn(l.at(s.x, s.y), cost[t]);
            }
    }

    Level l;
    size_t cha, ch;
    bool spread;
    std::vector<uint8_t> valid, target;
    std::vector<Cell> sources;
    std::vector<size_t> targets, holes;
};

// Efface l'écart de couleur au bord du trou : à chaque case connue du bord, la différence entre sa valeur et celle qu'annonce la
// source copiée (médiane le long du bord), portée dans le trou par une membrane. Seuls les écarts lents et modérés passent
void Solver::blendSeams(const std::vector<Copied>& copied, float textureScale)
{
    static constexpr int kEdgeMedian = 8;
    static constexpr float kMaxShift = 0.05f;
    if (copied.empty()) return;
    const float unscale = textureScale > 0 ? 0.5f / textureScale : 0;
    int x0 = l.w, y0 = l.h, x1 = 0, y1 = 0;
    for (const Copied& c : copied) {
        const Cell p = cellOf(c.to);
        x0 = std::min(x0, p.x);
        y0 = std::min(y0, p.y);
        x1 = std::max(x1, p.x + 1);
        y1 = std::max(y1, p.y + 1);
    }
    x0 = std::max(0, x0 - 1);
    y0 = std::max(0, y0 - 1);
    x1 = std::min(l.w, x1 + 1);
    y1 = std::min(l.h, y1 + 1);
    const int bw = x1 - x0, bh = y1 - y0;
    const auto local = [&](int x, int y) { return static_cast<size_t>(y - y0) * static_cast<size_t>(bw) + static_cast<size_t>(x - x0); };
    static constexpr std::array<std::array<int, 2>, 4> sides{{{-1, 0}, {1, 0}, {0, -1}, {0, 1}}};
    const size_t n = static_cast<size_t>(bw) * static_cast<size_t>(bh);
    std::vector<uint8_t> unknown(n);
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) unknown[local(x, y)] = l.hole[l.at(x, y)];

    std::vector<std::vector<float>> shifts;
    std::vector<uint8_t> count;
    for (size_t c = 0; c < ch; ++c) {
        cancellationPoint();
        std::vector<float> v(n, 0.0f);
        count.assign(n, 0);
        for (const Copied& k : copied) {
            const Cell p = cellOf(k.to), s = cellOf(k.from);
            for (const auto& [dx, dy] : sides) {
                if (!inside(p.x + dx, p.y + dy) || !inside(s.x + dx, s.y + dy)) continue;
                const size_t q = l.at(p.x + dx, p.y + dy);
                if (l.hole[q]) continue;
                const size_t o = local(p.x + dx, p.y + dy);
                v[o] += l.img[q * cha + c] - l.img[l.at(s.x + dx, s.y + dy) * cha + c];
                ++count[o];
            }
        }
        for (size_t o = 0; o < n; ++o)
            if (count[o]) v[o] /= count[o];
        const std::vector<float> raw = v;
        std::vector<float> near;
        std::vector<size_t> queue;
        for (int y = 0; y < bh; ++y)
            for (int x = 0; x < bw; ++x) {
                const size_t o = local(x0 + x, y0 + y);
                if (!count[o]) continue;
                near.clear();
                for (int yy = std::max(0, y - kEdgeMedian); yy < std::min(bh, y + kEdgeMedian + 1); ++yy)
                    for (int xx = std::max(0, x - kEdgeMedian); xx < std::min(bw, x + kEdgeMedian + 1); ++xx)
                        if (const size_t k = local(x0 + xx, y0 + yy); count[k]) near.push_back(raw[k]);
                const auto mid = near.begin() + static_cast<std::ptrdiff_t>(near.size() / 2);
                std::nth_element(near.begin(), mid, near.end());
                const float* const texture = &l.img[l.at(x0 + x, y0 + y) * cha + ch];
                const float most = kMaxShift + 2 * ((texture[0] + texture[1]) * unscale);
                v[o] = std::clamp(*mid, -most, most);
                queue.push_back(o);
            }
        // Les cases connues loin du bord prennent la valeur du bord le plus proche : les niveaux grossiers de la membrane, qui
        // moyennent les cases connues, y voient les écarts plutôt que des zéros
        std::vector<uint8_t> seen = count;
        for (size_t at = 0; at < queue.size(); ++at) {
            const size_t o = queue[at];
            const int x = static_cast<int>(o % static_cast<size_t>(bw)), y = static_cast<int>(o / static_cast<size_t>(bw));
            for (const auto& [dx, dy] : sides) {
                if (x + dx < 0 || y + dy < 0 || x + dx >= bw || y + dy >= bh) continue;
                const size_t k = local(x0 + x + dx, y0 + y + dy);
                if (seen[k] || unknown[k]) continue;
                seen[k] = 1;
                v[k] = v[o];
                queue.push_back(k);
            }
        }
        solveMembrane(bw, bh, unknown, v);
        shifts.push_back(std::move(v));
    }
    for (const Copied& k : copied) {
        const Cell p = cellOf(k.to);
        for (size_t c = 0; c < ch; ++c) l.img[k.to * cha + c] += shifts[c][local(p.x, p.y)];
    }
}

// Efface les raccords entre zones copiées d'endroits différents : là où le pas entre deux voisines s'écarte de celui de leurs
// sources plus que la texture n'en cache, la correction est étalée autour (sur-relaxation, à moins de 16 cases)
void Solver::fuseSeams(const std::vector<Copied>& copied, float textureScale, int iterations)
{
    static constexpr float kContrast = 3, kOmega = 1.8f;
    static constexpr int kBand = 16;
    static constexpr size_t kNone = std::numeric_limits<size_t>::max();
    const size_t n = l.hole.size();
    std::vector<size_t> from(n, kNone);
    std::vector<float> cost(n, kNever);
    for (const Copied& c : copied) {
        from[c.to] = c.from;
        cost[c.to] = c.cost;
    }
    const auto cell = [&](int x, int y) { return inside(x, y) ? l.at(x, y) : kNone; };
    const float unscale = textureScale > 0 ? 0.5f / textureScale : 0;
    std::vector<float> div(n * ch, 0.0f), e(ch);
    std::vector<uint8_t> seam(n, 0);
    bool any = false;
    for (const Copied& k : copied) {
        const Cell p = cellOf(k.to), s = cellOf(k.from);
        const float* const mine = &l.img[k.to * cha];
        const float texture = (mine[ch] + mine[ch + 1]) * unscale;
        for (int side = 0; side < 2; ++side) {
            const int dx = side == 0, dy = side == 1;
            const size_t q = cell(p.x + dx, p.y + dy);
            if (q == kNone || from[q] == kNone) continue;
            // Le pas qu'annonce la source de chaque côté
            const size_t after = cell(s.x + dx, s.y + dy);
            if (after == from[q]) continue;
            const Cell other = cellOf(from[q]);
            const size_t before = cell(other.x - dx, other.y - dy);
            if (after == kNone && before == kNone) continue;
            const bool own = after != kNone && (before == kNone || k.cost <= cost[q]);
            const size_t a = own ? k.from : before, b = own ? after : from[q];
            float total = 0;
            for (size_t c = 0; c < ch; ++c) {
                e[c] = (l.img[b * cha + c] - l.img[a * cha + c]) - (l.img[q * cha + c] - mine[c]);
                total += std::fabs(e[c]);
            }
            if (total / static_cast<float>(ch) <= kContrast * texture) continue;
            for (size_t c = 0; c < ch; ++c) {
                div[k.to * ch + c] += e[c];
                div[q * ch + c] -= e[c];
            }
            any = true;
        }
    }
    if (!any) return;
    for (size_t i = 0; i < n * ch; ++i)
        if (div[i] != 0) seam[i / ch] = 1;
    const auto band = grown(l.w, l.h, seam, kBand);
    std::array<std::vector<size_t>, 2> halves;
    for (const Copied& k : copied) {
        const Cell p = cellOf(k.to);
        if (band[k.to]) halves[static_cast<size_t>((p.x + p.y) % 2)].push_back(k.to);
    }
    // Rouge et noir : une moitié ne lit que l'autre, on peut écrire sur place
    std::vector<float> delta(n * ch, 0.0f);
    const auto width = static_cast<size_t>(l.w);
    for (int it = 0; it < iterations; ++it)
        for (const auto& cells : halves)
            each(cells.size(), cells.size() >= 8192, [&](size_t k) {
                const size_t p = cells[k];
                const Cell at = cellOf(p);
                const std::array<bool, 4> has{at.x > 0, at.x + 1 < l.w, at.y > 0, at.y + 1 < l.h};
                const std::array<size_t, 4> nb{p - 1, p + 1, p - width, p + width};
                const auto degree = static_cast<float>(std::max<std::ptrdiff_t>(1, std::ranges::count(has, true)));
                for (size_t c = 0; c < ch; ++c) {
                    float sum = 0;
                    for (size_t d = 0; d < 4; ++d)
                        if (has[d]) sum += delta[nb[d] * ch + c];
                    float& v = delta[p * ch + c];
                    v += kOmega * ((sum - div[p * ch + c]) / degree - v);
                }
            });
    for (const Copied& k : copied)
        for (size_t c = 0; c < ch; ++c) l.img[k.to * cha + c] += delta[k.to * ch + c];
}

// Départ au niveau le plus grossier, par pelures d'oignon : le trou se remplit couche après couche, d'après les pièces connues en
// partie qui la touchent. Laisse leurs correspondances dans match (has les marque)
void Solver::peel(std::vector<Cell>& match, std::vector<uint8_t>& has, uint64_t seed)
{
    static constexpr std::array<std::array<int, 2>, 4> sides{{{-1, 0}, {1, 0}, {0, -1}, {0, 1}}};
    const size_t n = l.hole.size();
    std::vector<uint8_t> known(n), centre(n, 0), seen(n, 0);
    for (size_t i = 0; i < n; ++i) known[i] = !l.hole[i];
    std::vector<size_t> layer, centres;
    for (size_t i : holes) {
        const Cell p = cellOf(i);
        if (std::ranges::any_of(sides, [&](const auto& d) { return inside(p.x + d[0], p.y + d[1]) && known[l.at(p.x + d[0], p.y + d[1])]; })) {
            seen[i] = 1;
            layer.push_back(i);
        }
    }
    const auto reach = [&](size_t i, auto fn) {
        const Cell p = cellOf(i);
        for (int y = std::max(0, p.y - kRadius); y <= std::min(l.h - 1, p.y + kRadius); ++y)
            for (int x = std::max(0, p.x - kRadius); x <= std::min(l.w - 1, p.x + kRadius); ++x) fn(l.at(x, y), x - p.x, y - p.y);
    };
    std::vector<float> layerCost(n, kNever);
    struct Found {
        Cell source;
        float cost = kNever;
    };
    for (uint64_t number = 0; !layer.empty(); ++number) {
        cancellationPoint();
        // Les centres connus dont la pièce touche la couche
        centres.clear();
        for (size_t i : layer)
            reach(i, [&](size_t c, int, int) {
                if (!known[c] || centre[c]) return;
                centre[c] = 1;
                centres.push_back(c);
            });
        for (size_t c : centres) centre[c] = 0;
        std::vector<Found> found(centres.size());
        each(centres.size(), centres.size() >= 512, [&](size_t k) {
            const size_t i = centres[k];
            const Cell t = cellOf(i);
            // Les cases connues de la pièce, et leur place par rapport au centre d'une source
            std::array<std::array<std::ptrdiff_t, 2>, kSide * kSide> samples;
            std::array<size_t, kSide> ends;
            size_t count = 0, rows = 0;
            for (int dy = -kRadius; dy <= kRadius; ++dy) {
                const size_t start = count;
                for (int dx = -kRadius; dx <= kRadius; ++dx) {
                    if (!inside(t.x + dx, t.y + dy)) continue;
                    const size_t p = l.at(t.x + dx, t.y + dy);
                    if (known[p]) samples[count++] = {static_cast<std::ptrdiff_t>(p * cha), (static_cast<std::ptrdiff_t>(dy) * l.w + dx) * static_cast<std::ptrdiff_t>(cha)};
                }
                if (count != start) ends[rows++] = count;
            }
            const auto total = static_cast<float>(count * cha);
            Rng rng(seed ^ (static_cast<uint64_t>(i) * 0x9E3779B9ull) ^ (number << 48));
            Found best;
            const auto attempt = [&](Cell c) {
                if (!isValid(c)) return;
                const auto origin = static_cast<std::ptrdiff_t>(l.at(c.x, c.y) * cha);
                float sum = 0;
                size_t at = 0;
                for (size_t r = 0; r < rows; ++r) {
                    for (; at < ends[r]; ++at) {
                        const float *a = l.img.data() + samples[at][0], *b = l.img.data() + origin + samples[at][1];
                        for (size_t q = 0; q < cha; ++q) sum += (a[q] - b[q]) * (a[q] - b[q]);
                    }
                    if (!(sum / total < best.cost)) return;
                }
                if (count) best = {c, sum / total};
            };
            if (has[i]) attempt(match[i]);
            for (const auto& [ox, oy] : sides)
                if (inside(t.x + ox, t.y + oy) && has[l.at(t.x + ox, t.y + oy)]) {
                    const Cell s = match[l.at(t.x + ox, t.y + oy)];
                    attempt({s.x - ox, s.y - oy});
                }
            for (int r = 0; r < 8; ++r) attempt(randomSource(rng));
            for (int turn = 0; turn < 2; ++turn)
                for (int r = std::max(l.w, l.h); r >= 1; r /= 2) {
                    const int dx = rng.range(-r, r), dy = rng.range(-r, r);
                    attempt({best.source.x + dx, best.source.y + dy});
                }
            found[k] = best;
        });
        std::vector<float> costs;
        for (size_t k = 0; k < centres.size(); ++k) {
            if (!std::isfinite(found[k].cost)) continue;
            match[centres[k]] = found[k].source;
            has[centres[k]] = 1;
            layerCost[centres[k]] = found[k].cost;
            costs.push_back(found[k].cost);
        }
        const float sigma2 = upperQuartile(costs);
        std::vector<float> values(layer.size() * cha, 0.0f);
        std::vector<uint8_t> filled(layer.size(), 0);
        for (size_t k = 0; k < layer.size(); ++k) {
            float* const o = &values[k * cha];
            float sum = 0;
            reach(layer[k], [&](size_t c, int dx, int dy) {
                if (!std::isfinite(layerCost[c])) return;
                const Cell s{match[c].x - dx, match[c].y - dy};
                if (!inside(s.x, s.y)) return;
                const float weight = voteWeight(layerCost[c], sigma2);
                const float* const p = &l.img[l.at(s.x, s.y) * cha];
                for (size_t q = 0; q < cha; ++q) o[q] += p[q] * weight;
                sum += weight;
            });
            if (sum <= 0) continue;
            filled[k] = 1;
            for (size_t q = 0; q < cha; ++q) o[q] /= sum;
        }
        for (size_t c : centres) layerCost[c] = kNever;
        if (std::ranges::none_of(filled, [](uint8_t f) { return f != 0; })) return; // aucune pièce connue n'atteint la couche
        for (size_t k = 0; k < layer.size(); ++k)
            if (filled[k]) {
                std::copy_n(&values[k * cha], cha, &l.img[layer[k] * cha]);
                known[layer[k]] = 1;
            }
        // La couche suivante : les voisines des cases remplies, et celles qui ne l'ont pas été
        std::vector<size_t> next;
        for (size_t i : layer) {
            if (!known[i]) {
                next.push_back(i);
                continue;
            }
            const Cell p = cellOf(i);
            for (const auto& [dx, dy] : sides) {
                if (!inside(p.x + dx, p.y + dy)) continue;
                const size_t j = l.at(p.x + dx, p.y + dy);
                if (!l.hole[j] || seen[j]) continue;
                seen[j] = 1;
                next.push_back(j);
            }
        }
        std::ranges::sort(next);
        layer = std::move(next);
    }
}

} // namespace

int holeRadius(int w, int h, const std::vector<uint8_t>& hole)
{
    static constexpr int kFar = std::numeric_limits<int>::max() - 1;
    std::vector<int> d(hole.size());
    for (size_t i = 0; i < d.size(); ++i) d[i] = hole[i] ? kFar : 0;
    const auto width = static_cast<size_t>(w);
    const auto relax = [&](size_t i, size_t j) { d[i] = std::min(d[i], std::min(d[j], kFar - 1) + 1); };
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * width + static_cast<size_t>(x);
            if (!d[i]) continue;
            if (x > 0) relax(i, i - 1);
            if (y == 0) continue;
            relax(i, i - width);
            if (x > 0) relax(i, i - width - 1);
            if (x + 1 < w) relax(i, i - width + 1);
        }
    for (int y = h - 1; y >= 0; --y)
        for (int x = w - 1; x >= 0; --x) {
            const size_t i = static_cast<size_t>(y) * width + static_cast<size_t>(x);
            if (!d[i]) continue;
            if (x + 1 < w) relax(i, i + 1);
            if (y + 1 >= h) continue;
            relax(i, i + width);
            if (x + 1 < w) relax(i, i + width + 1);
            if (x > 0) relax(i, i + width - 1);
        }
    return d.empty() ? 0 : *std::ranges::max_element(d);
}

std::vector<float> completeNonLocal(int w, int h, int channels, const std::vector<float>& img, const std::vector<uint8_t>& hole, uint64_t seed)
{
    const auto ch = static_cast<size_t>(std::max(0, channels)), n = hole.size();
    if (!ch || w <= 0 || h <= 0 || n != static_cast<size_t>(w) * static_cast<size_t>(h) || img.size() != n * ch
        || std::ranges::none_of(hole, [](uint8_t v) { return v != 0; }))
        return img;
    const int levels = levelCount(w, h, hole);
    const size_t cha = ch + 2;
    const float k = std::sqrt(kLambda);
    std::vector<Level> pyramid(1);
    {
        std::vector<float> gray(n);
        for (size_t i = 0; i < n; ++i) {
            float sum = 0;
            for (size_t c = 0; c < ch; ++c) sum += img[i * ch + c];
            gray[i] = sum / static_cast<float>(ch);
        }
        const int side = 1 << std::min(levels, 8);
        const auto tx = textureFeature(w, h, gray, hole, side, 1, 0), ty = textureFeature(w, h, gray, hole, side, 0, 1);
        Level& first = pyramid.front();
        first = {w, h, std::vector<float>(n * cha), hole};
        for (size_t i = 0; i < n; ++i) {
            float* const o = &first.img[i * cha];
            std::copy_n(&img[i * ch], ch, o);
            o[ch] = tx[i] * k;
            o[ch + 1] = ty[i] * k;
        }
    }
    std::vector<uint8_t> valid;
    std::vector<Cell> sources;
    while (static_cast<int>(pyramid.size()) < levels) {
        cancellationPoint();
        Level next = reduced(pyramid.back(), cha, ch);
        validSources(next, valid, sources);
        if (sources.empty()) break; // rien à y copier : la pyramide s'arrête au-dessus
        pyramid.push_back(std::move(next));
    }

    std::vector<Cell> before;
    int beforeWidth = 0;
    std::vector<float> out;
    for (size_t li = pyramid.size(); li-- > 0;) {
        cancellationPoint();
        const int lw = pyramid[li].w, lh = pyramid[li].h;
        const size_t cells = pyramid[li].hole.size();
        Solver s(pyramid[li], channels);
        pyramid.resize(li + 1);
        if (s.idle()) return {};
        std::vector<Cell> match(cells);
        std::vector<float> cost(cells, kNever);
        Rng rng(seed ^ (static_cast<uint64_t>(li) << 20));
        const bool coarsest = before.empty();
        if (coarsest) {
            std::vector<uint8_t> has(cells, 0);
            s.peel(match, has, seed ^ 0x0c104e00ull);
            for (size_t i = 0; i < cells; ++i)
                if (s.isTarget(i) && !has[i]) match[i] = s.randomSource(rng);
        } else {
            // Les correspondances du niveau grossier, agrandies, refont le trou à partir des sources de ce niveau
            for (int y = 0; y < lh; ++y)
                for (int x = 0; x < lw; ++x) {
                    const size_t i = static_cast<size_t>(y) * static_cast<size_t>(lw) + static_cast<size_t>(x);
                    if (!s.isTarget(i)) continue;
                    const Cell c = before[static_cast<size_t>(y / 2) * static_cast<size_t>(beforeWidth) + static_cast<size_t>(x / 2)];
                    const Cell exact{c.x * 2 + x % 2, c.y * 2 + y % 2}, even{c.x * 2, c.y * 2};
                    match[i] = s.isValid(exact) ? exact : s.isValid(even) ? even : s.randomSource(rng);
                    cost[i] = 0;
                }
            s.vote(match, cost, true);
        }
        // Une recherche large au niveau le plus grossier, où la structure se décide ; les suivants ne font qu'affiner
        const int full = std::max(lw, lh);
        for (int it = 0; it < kIterations; ++it) {
            s.refreshCosts(match, cost);
            const int radius = coarsest || it == 0 ? full : std::min(8 * kSide, full);
            for (int pass = 0; pass < kPasses; ++pass) {
                cancellationPoint();
                s.patchMatch(match, cost, pass + it * kPasses, seed + static_cast<uint64_t>(li) * 1000 + static_cast<uint64_t>(it), radius);
            }
            if (s.vote(match, cost, false) < kTolerance) break;
        }
        if (li == 0) {
            s.refreshCosts(match, cost);
            const auto copied = s.copyBest(match, cost);
            s.blendSeams(copied, k);
            s.fuseSeams(copied, k, 100);
            out = img;
            for (size_t i = 0; i < n; ++i)
                if (hole[i]) std::copy_n(&s.image()[i * cha], ch, &out[i * ch]);
        }
        before = std::move(match);
        beforeWidth = lw;
    }
    return out;
}

std::vector<float> completeRemoval(int w, int h, int channels, const std::vector<float>& img, const std::vector<uint8_t>& hole, uint64_t seed)
{
    static constexpr double kSparse = 0.25; // sous cette part de son rectangle, le trou est rempli par morceaux
    static constexpr int kMinTile = 256;
    const auto ch = static_cast<size_t>(std::max(0, channels)), n = hole.size();
    if (!ch || w <= 0 || h <= 0 || n != static_cast<size_t>(w) * static_cast<size_t>(h) || img.size() != n * ch) return img;
    const auto at = [w](int x, int y) { return static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x); };
    int bx0 = w, by0 = h, bx1 = 0, by1 = 0;
    size_t count = 0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (hole[at(x, y)]) {
                bx0 = std::min(bx0, x);
                by0 = std::min(by0, y);
                bx1 = std::max(bx1, x + 1);
                by1 = std::max(by1, y + 1);
                ++count;
            }
    if (!count) return img;
    const auto fill = [channels](int fw, int fh, const std::vector<float>& from, const std::vector<uint8_t>& missing, uint64_t s) {
        std::vector<float> out = completeNonLocal(fw, fh, channels, from, missing, s);
        return out.empty() ? membraneFill(fw, fh, channels, from, missing) : out;
    };
    const int thickness = std::min(holeRadius(w, h, hole), 1 << 20);
    const int tile = std::max(8 * thickness, kMinTile);
    if (static_cast<double>(count) >= kSparse * (static_cast<double>(bx1 - bx0) * (by1 - by0)) || std::max(bx1 - bx0, by1 - by0) <= 2 * tile)
        return fill(w, h, img, hole, seed);
    // Chaque morceau voit les précédents déjà remplis : le remplissage se poursuit d'un morceau à l'autre
    const int margin = std::max(6 * thickness, 48);
    std::vector<float> out = img;
    std::vector<uint8_t> left = hole;
    uint64_t number = 0;
    for (int ty0 = by0; ty0 < by1; ty0 += tile)
        for (int tx0 = bx0; tx0 < bx1; tx0 += tile, ++number) {
            cancellationPoint();
            const int tx1 = std::min(tx0 + tile, bx1), ty1 = std::min(ty0 + tile, by1);
            bool any = false;
            for (int y = ty0; y < ty1 && !any; ++y) any = std::any_of(&left[at(tx0, y)], &left[at(tx0, y)] + (tx1 - tx0), [](uint8_t v) { return v != 0; });
            if (!any) continue;
            const int x0 = std::max(0, tx0 - margin), y0 = std::max(0, ty0 - margin), x1 = std::min(w, tx1 + margin), y1 = std::min(h, ty1 + margin);
            const auto ww = static_cast<size_t>(x1 - x0);
            std::vector<float> part;
            std::vector<uint8_t> missing;
            part.reserve(ww * static_cast<size_t>(y1 - y0) * ch);
            missing.reserve(ww * static_cast<size_t>(y1 - y0));
            for (int y = y0; y < y1; ++y) {
                const auto row = static_cast<std::ptrdiff_t>(at(x0, y));
                part.insert(part.end(), out.begin() + row * static_cast<std::ptrdiff_t>(ch), out.begin() + (row + static_cast<std::ptrdiff_t>(ww)) * static_cast<std::ptrdiff_t>(ch));
                missing.insert(missing.end(), left.begin() + row, left.begin() + row + static_cast<std::ptrdiff_t>(ww));
            }
            const std::vector<float> filled = fill(x1 - x0, y1 - y0, part, missing, seed + number);
            for (int y = ty0; y < ty1; ++y)
                for (int x = tx0; x < tx1; ++x) {
                    const size_t i = at(x, y);
                    if (!left[i]) continue;
                    std::copy_n(&filled[(static_cast<size_t>(y - y0) * ww + static_cast<size_t>(x - x0)) * ch], ch, &out[i * ch]);
                    left[i] = 0;
                }
        }
    return out;
}

} // namespace img

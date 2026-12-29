#include "heal.h"

#include "paintnative.h"

#include "inpaint.h"
#include "nonlocal.h"
#include "parallel.h"
#include "perspective.h"
#include "pixelkinds.h"
#include "selectioncoverage.h"
#include "unwritten.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <numbers>
#include <optional>
#include <span>
#include <thread>

#if defined(__x86_64__) && defined(__GNUC__) && !defined(_WIN32)
#include <immintrin.h>
#endif

namespace img {

namespace {

// Alpha d'une ligne d'un calque, du pixel (x, y) au n-ième vers la droite ; row : tampon de travail
void readAlpha(const Plane& p, int x, int y, int n, std::vector<uint8_t>& row)
{
    row.resize(static_cast<size_t>(n) * 4);
    p.pixels.readRect({x - p.x, y - p.y, n, 1}, row.data(), static_cast<std::ptrdiff_t>(row.size()));
}

// Rectangle englobant exact des pixels non transparents d'un calque de couverture, limité à clip
Rect tightBounds(const Plane& p, Rect clip)
{
    const Rect b = p.bounds().intersected(clip);
    if (b.empty()) return {};
    std::vector<std::pair<int, int>> ends(static_cast<size_t>(b.h), {b.right(), b.x}); // première colonne couverte, et fin
    parallelRows(b.h, static_cast<size_t>(b.w) * static_cast<size_t>(b.h), [&](int y) {
        thread_local std::vector<uint8_t> row;
        readAlpha(p, b.x, b.y + y, b.w, row);
        const auto on = [&](int x) { return row[static_cast<size_t>(x) * 4 + 3] > 0; };
        int from = 0, to = b.w;
        while (from < to && !on(from)) ++from;
        while (to > from && !on(to - 1)) --to;
        if (from < to) ends[static_cast<size_t>(y)] = {b.x + from, b.x + to};
    });
    Rect r;
    for (int y = 0; y < b.h; ++y)
        if (const auto [from, to] = ends[static_cast<size_t>(y)]; from < to) r = r.united({from, b.y + y, to - from, 1});
    return r;
}

constexpr float kTol = 2e-5f;
constexpr int kFineIters = 30;
constexpr float kFineOmega = 1.7f;

// Jusqu'à quatre couches se résolvent ensemble : la valeur d'un pixel dans chacune, côte à côte
constexpr int kTogether = 4;
struct Four {
    float c[kTogether];
};
// Les couches qu'une passe a encore déplacées d'au moins tol : tous les bits, sinon aucun. Un seul « ou » par pixel, là où un
// maximum ferait attendre chaque pixel le précédent
struct Moved {
    uint32_t c[kTogether] = {};
};
using Counts = std::array<int, kTogether>;
using Lanes = std::array<bool, kTogether>;

// Une grille de la résolution : ses inconnues, par suites de chaque ligne
struct Grid {
    struct Run {
        int from, to;
    };
    int w = 0, h = 0;
    Unzeroed<uint8_t> unknown;
    std::vector<Run> runs;
    std::vector<uint32_t> first; // celles de la ligne y : de first[y] à first[y + 1]
    std::vector<size_t> before;  // les inconnues des lignes au-dessus de y
    size_t holes = 0;

    Grid(int width, int height, Unzeroed<uint8_t> u) : w(width), h(height), unknown(std::move(u))
    {
        std::vector<std::vector<Run>> found(static_cast<size_t>(h));
        parallelRows(h, unknown.size(), [&](int y) {
            const uint8_t* row = unknown.data() + static_cast<size_t>(y) * w;
            for (int x = 0; x < w;) {
                x = next(row, x, false);
                if (x == w) break;
                const int from = x;
                x = next(row, x, true);
                found[static_cast<size_t>(y)].push_back({from, x});
            }
        });
        gather(found);
    }
    size_t cells() const { return unknown.size(); }
    // La première suite de la ligne y qui finit après x
    const Run* firstRun(int y, int x) const
    {
        return std::partition_point(runs.data() + first[static_cast<size_t>(y)], runs.data() + first[static_cast<size_t>(y) + 1], [x](const Run& r) { return r.to <= x; });
    }
    // Rien à résoudre : pas d'inconnue, ou pas une valeur d'où partir
    static bool idle(size_t cells, size_t holes) { return holes == 0 || holes == cells; }
    bool idle() const { return idle(cells(), holes); }
    // Se résout en partant d'une grille plus grossière
    static bool reducible(int w, int h, size_t holes) { return !idle(static_cast<size_t>(w) * static_cast<size_t>(h), holes) && w >= 8 && h >= 8 && holes > 64; }
    // Les inconnues seules, à la suite
    void save(const Four* v, Four* packed) const
    {
        eachRun([&](size_t i, size_t n, size_t at) { std::copy_n(v + i, n, packed + at); });
    }
    void restore(const Four* packed, Four* v, int c) const
    {
        eachRun([&](size_t i, size_t n, size_t at) {
            for (size_t k = 0; k < n; ++k) v[i + k].c[c] = packed[at + k].c[c];
        });
    }
    // Grille deux fois plus grossière : une cellule est connue si l'un de ses enfants l'est
    Grid reduced() const
    {
        Grid c;
        c.w = (w + 1) / 2;
        c.h = (h + 1) / 2;
        c.unknown.resize(static_cast<size_t>(c.w) * static_cast<size_t>(c.h));
        std::vector<std::vector<Run>> found(static_cast<size_t>(c.h));
        parallelRows(c.h, unknown.size(), [&](int cy) {
            // Les inconnues communes aux deux lignes, sans les paires entamées ; la dernière colonne peut être seule
            const Run *a = runs.data() + first[static_cast<size_t>(cy) * 2], *lastA = runs.data() + first[static_cast<size_t>(cy) * 2 + 1];
            const bool two = cy * 2 + 1 < h;
            const Run *b = two ? lastA : a, *lastB = two ? runs.data() + first[static_cast<size_t>(cy) * 2 + 2] : lastA;
            uint8_t* row = c.unknown.data() + static_cast<size_t>(cy) * static_cast<size_t>(c.w);
            std::fill_n(row, c.w, uint8_t{0});
            while (a != lastA && b != lastB) {
                const int to = std::min(a->to, b->to), from = (std::max(a->from, b->from) + 1) / 2, end = to == w ? c.w : to / 2;
                if (from < end) {
                    found[static_cast<size_t>(cy)].push_back({from, end});
                    std::fill(row + from, row + end, uint8_t{1});
                }
                const bool nextA = a->to == to, nextB = b->to == to;
                a += nextA;
                b += nextB;
            }
        });
        c.gather(found);
        return c;
    }

private:
    Grid() = default;
    void gather(const std::vector<std::vector<Run>>& found)
    {
        first.reserve(static_cast<size_t>(h) + 1);
        before.reserve(static_cast<size_t>(h));
        for (const std::vector<Run>& row : found) {
            first.push_back(static_cast<uint32_t>(runs.size()));
            before.push_back(holes);
            runs.insert(runs.end(), row.begin(), row.end());
            for (const Run& run : row) holes += static_cast<size_t>(run.to - run.from);
        }
        first.push_back(static_cast<uint32_t>(runs.size()));
    }
    // La première case connue (known) ou inconnue de la ligne, à partir de x ; w s'il n'y en a plus. Huit à la fois
    int next(const uint8_t* row, int x, bool known) const
    {
        constexpr uint64_t kOnes = 0x0101010101010101u, kHighs = 0x8080808080808080u;
        for (; x + 8 <= w; x += 8) {
            uint64_t eight;
            std::memcpy(&eight, row + x, 8);
            if (known ? ((eight - kOnes) & ~eight & kHighs) != 0 : eight != 0) break;
        }
        while (x < w && (row[x] == 0) != known) ++x;
        return x;
    }
    template <class F> void eachRun(F fn) const // fn(première case, longueur, rang parmi les inconnues)
    {
        parallelRows(h, holes, [&](int y) {
            size_t at = before[static_cast<size_t>(y)];
            for (uint32_t k = first[static_cast<size_t>(y)]; k < first[static_cast<size_t>(y) + 1]; ++k) {
                const auto n = static_cast<size_t>(runs[k].to - runs[k].from);
                fn(static_cast<size_t>(y) * w + static_cast<size_t>(runs[k].from), n, at);
                at += n;
            }
        });
    }
};

// Une mise à jour du pixel (x, y), où qu'il soit : vers la moyenne de ses voisins dans la grille. Une couche d'omega nul ne
// change pas
void relaxCell(const Grid& g, int x, int y, Four* v, const Four& omega, float tol, Moved& moved)
{
    Four* const px = v + static_cast<size_t>(y) * g.w + x;
    Four s{};
    float n = 0;
    const auto add = [&](const Four& q) {
        for (int c = 0; c < kTogether; ++c) s.c[c] += q.c[c];
        n += 1;
    };
    if (x > 0) add(*(px - 1));
    if (x + 1 < g.w) add(px[1]);
    if (y > 0) add(*(px - g.w));
    if (y + 1 < g.h) add(px[g.w]);
    if (n > 0)
        for (int c = 0; c < kTogether; ++c) {
            const float d = omega.c[c] * (s.c[c] / n - px->c[c]);
            px->c[c] += d;
            moved.c[c] |= -static_cast<uint32_t>(std::abs(d) >= tol);
        }
}

// La même d'un pixel qui a ses quatre voisins ; w : une ligne plus bas
inline void relaxInner(Four* px, std::ptrdiff_t w, const Four& pull, float tol, Moved& moved)
{
    Four now;
    for (int c = 0; c < kTogether; ++c) {
        const float was = px->c[c];
        const float d = pull.c[c] * ((px[-1].c[c] + px[1].c[c] + px[-w].c[c] + px[w].c[c]) / 4 - was);
        now.c[c] = was + d;
        moved.c[c] |= -static_cast<uint32_t>(std::abs(d) >= tol);
    }
    *px = now;
}

// kLanes lignes ensemble, des pas t à end : au pas t, la ligne l en est au pixel t - l
constexpr int kLanes = 8;
void relaxLanes(Four* top, std::ptrdiff_t w, int t, int end, const Four& omega, float tol, Moved& moved)
{
    const Four pull = omega; // copies locales : rien d'autre n'y écrit
    Moved seen = moved;
    Four *a = top + t, *b = a + 4 * (w - 1);
    for (; t < end; ++t, ++a, ++b) {
        relaxInner(a, w, pull, tol, seen);
        relaxInner(a + (w - 1), w, pull, tol, seen);
        relaxInner(a + 2 * (w - 1), w, pull, tol, seen);
        relaxInner(a + 3 * (w - 1), w, pull, tol, seen);
        relaxInner(b, w, pull, tol, seen);
        relaxInner(b + (w - 1), w, pull, tol, seen);
        relaxInner(b + 2 * (w - 1), w, pull, tol, seen);
        relaxInner(b + 3 * (w - 1), w, pull, tol, seen);
    }
    moved = seen;
}

// Une passe sur les colonnes de left à right des lignes de from à to, chacune de gauche à droite. Sur une ligne, chaque pixel
// attend celui de sa gauche : plusieurs lignes avancent donc ensemble, chacune un pixel derrière celle du dessus, et chaque pixel
// lit exactement ce qu'il lirait si elles se suivaient
void relaxRows(const Grid& g, int from, int to, int left, int right, Four* v, const Four& omega, float tol, Moved& moved)
{
    const auto w = static_cast<std::ptrdiff_t>(g.w);
    for (int y = from; y < to;) {
        if (y == 0 || y + kLanes > to || y + kLanes >= g.h) {
            const Grid::Run* const last = g.runs.data() + g.first[static_cast<size_t>(y) + 1];
            for (const Grid::Run* run = g.firstRun(y, left); run != last && run->from < right; ++run)
                for (int x = std::max(run->from, left); x < std::min(run->to, right); ++x) relaxCell(g, x, y, v, omega, tol, moved);
            ++y;
            continue;
        }
        // Au pas t, la ligne l en est au pixel t - l
        Four* const top = v + static_cast<std::ptrdiff_t>(y) * w;
        const auto step = [&](int l, int t) { relaxInner(top + l * (w - 1) + t, w, omega, tol, moved); };
        std::array<const Grid::Run*, kLanes> run, last;
        bool plain = left > 0 && right < g.w && right - left >= kLanes; // rien que des inconnues : le cas courant sous un grand trait
        for (size_t l = 0; l < kLanes; ++l) {
            run[l] = g.firstRun(y + static_cast<int>(l), left);
            last[l] = g.runs.data() + g.first[static_cast<size_t>(y) + l + 1];
            plain = plain && run[l] != last[l] && run[l]->from <= left && run[l]->to >= right;
        }
        if (plain) {
            for (int t = left; t < left + kLanes - 1; ++t)
                for (int l = 0; l <= t - left; ++l) step(l, t);
            relaxLanes(top, w, left + kLanes - 1, right, omega, tol, moved);
            for (int t = right; t < right + kLanes - 1; ++t)
                for (int l = t - right + 1; l < kLanes; ++l) step(l, t);
            y += kLanes;
            continue;
        }
        // D'un bout de suite au prochain, les mêmes lignes avancent ; le premier et le dernier pixel d'une ligne vont à part
        for (int t = left;;) {
            std::array<int, kLanes> on;
            int count = 0, next = std::numeric_limits<int>::max();
            bool edge = false;
            for (int l = 0; l < kLanes; ++l) {
                const auto i = static_cast<size_t>(l);
                while (run[i] != last[i] && run[i]->to + l <= t) ++run[i];
                if (run[i] == last[i] || run[i]->from >= right || t - l >= right) continue;
                const int x = t - l, start = std::max(run[i]->from, left);
                if (x < start) {
                    next = std::min(next, start + l);
                    continue;
                }
                on[static_cast<size_t>(count++)] = l;
                const bool ends = x == 0 || x + 1 == g.w;
                edge = edge || ends;
                next = std::min(next, ends ? t + 1 : std::min({run[i]->to, g.w - 1, right}) + l);
            }
            if (next == std::numeric_limits<int>::max()) break;
            if (edge)
                for (int n = 0; n < count; ++n) relaxCell(g, t - on[static_cast<size_t>(n)], y + on[static_cast<size_t>(n)], v, omega, tol, moved);
            else if (count == kLanes)
                relaxLanes(top, w, t, next, omega, tol, moved);
            else if (count > 0)
                for (; t < next; ++t)
                    for (int n = 0; n < count; ++n) step(on[static_cast<size_t>(n)], t);
            t = next;
        }
        y += kLanes;
    }
}

// Une case de plus en x et une de moins en y : dans une grille oblique, rangée selon x + y puis y, les quatre voisins d'une
// diagonale sont dans les deux diagonales d'à côté. Rien n'y attend plus rien : n cases à la fois, avec les mêmes opérations, dans le
// même ordre, que relaxInner
void relaxDiagonal(const Four* before, Four* at, const Four* after, int n, const Four& omega, float tol, Moved& moved)
{
    const Four pull = omega;
    Moved seen = moved;
    for (int l = 0; l < n; ++l) {
        Four now;
        for (int c = 0; c < kTogether; ++c) {
            const float was = at[l].c[c];
            const float d = pull.c[c] * ((before[l].c[c] + after[l].c[c] + before[l - 1].c[c] + after[l + 1].c[c]) / 4 - was);
            now.c[c] = was + d;
            seen.c[c] |= -static_cast<uint32_t>(std::abs(d) >= tol);
        }
        at[l] = now;
    }
    moved = seen;
}

// La même, deux cases par registre, sur les processeurs qui ont AVX2. Sans multiplication-addition fusionnée, qui arrondirait
// autrement. Pas sous Windows : GCC n'y aligne pas la pile pour ces registres
#if defined(__x86_64__) && defined(__GNUC__) && !defined(_WIN32)
#define IMAGINE_HEAL_AVX2
__attribute__((target("avx2"))) void relaxDiagonalWide(const Four* before, Four* at, const Four* after, int n, const Four& omega, float tol, Moved& moved)
{
    const __m256 pull = _mm256_broadcast_ps(reinterpret_cast<const __m128*>(omega.c)), quarter = _mm256_set1_ps(0.25f), limit = _mm256_set1_ps(tol);
    const __m256 sign = _mm256_set1_ps(-0.0f);
    __m256 seen = _mm256_setzero_ps();
    int l = 0;
    for (; l + 2 <= n; l += 2) {
        const __m256 was = _mm256_loadu_ps(at[l].c);
        const __m256 across = _mm256_add_ps(_mm256_loadu_ps(before[l].c), _mm256_loadu_ps(after[l].c));
        const __m256 sum = _mm256_add_ps(_mm256_add_ps(across, _mm256_loadu_ps(before[l - 1].c)), _mm256_loadu_ps(after[l + 1].c));
        const __m256 d = _mm256_mul_ps(pull, _mm256_sub_ps(_mm256_mul_ps(sum, quarter), was));
        _mm256_storeu_ps(at[l].c, _mm256_add_ps(was, d));
        seen = _mm256_or_ps(seen, _mm256_cmp_ps(_mm256_andnot_ps(sign, d), limit, _CMP_GE_OQ));
    }
    uint32_t bits[kTogether];
    _mm_storeu_ps(reinterpret_cast<float*>(bits), _mm_or_ps(_mm256_castps256_ps128(seen), _mm256_extractf128_ps(seen, 1)));
    for (int c = 0; c < kTogether; ++c) moved.c[c] |= bits[c];
    if (l < n) relaxDiagonal(before + l, at + l, after + l, n - l, omega, tol, moved);
}
#endif

using Diagonal = void (*)(const Four*, Four*, const Four*, int, const Four&, float, Moved&);
Diagonal diagonalPass()
{
#ifdef IMAGINE_HEAL_AVX2
    static const bool wide = __builtin_cpu_supports("avx2");
    if (wide) return relaxDiagonalWide;
#endif
    return relaxDiagonal;
}

// Les passes d'un carré, l'une après l'autre, dans une copie oblique : boxes, omegas et moved en ont une chacune. Seules les cases que
// ces passes liraient sont copiées, seules les inconnues qu'elles changeraient sont rendues. Faux, sans rien faire, si une
// inconnue du bord de la grille en fait partie : elle n'a pas ses quatre voisins
bool relaxSkewed(const Grid& g, std::span<const Rect> boxes, Four* v, const Four* omegas, float tol, Moved* moved)
{
    int top = std::numeric_limits<int>::max(), bottom = 0;
    for (const Rect& b : boxes)
        if (!b.empty()) top = std::min(top, b.y), bottom = std::max(bottom, b.bottom());
    if (top >= bottom) return true;
    struct Span {
        int from = std::numeric_limits<int>::max(), to = 0;
        void add(int a, int b) { from = std::min(from, a), to = std::max(to, b); }
    };
    // Ce que chaque ligne change, puis lit : la ligne n de ces tableaux est top - 1 + n
    thread_local std::vector<Span> writes, reads;
    const int rows = bottom - top + 2;
    writes.assign(static_cast<size_t>(rows), {});
    for (const Rect& b : boxes)
        for (int y = b.y; y < b.bottom(); ++y) writes[static_cast<size_t>(y - top + 1)].add(b.x, b.right());
    reads.assign(static_cast<size_t>(rows), {});
    Span all;
    for (int n = 1; n + 1 < rows; ++n) {
        const Span s = writes[static_cast<size_t>(n)];
        if (s.from >= s.to) continue;
        const uint8_t* const row = &g.unknown[static_cast<size_t>(top - 1 + n) * static_cast<size_t>(g.w)];
        const int y = top - 1 + n;
        if ((s.from == 0 && row[0]) || (s.to == g.w && row[g.w - 1])) return false;
        if ((y == 0 || y + 1 == g.h) && std::any_of(row + s.from, row + s.to, [](uint8_t u) { return u != 0; })) return false;
        reads[static_cast<size_t>(n)].add(std::max(s.from - 1, 0), std::min(s.to + 1, g.w));
        for (const int side : {n - 1, n + 1}) reads[static_cast<size_t>(side)].add(s.from, s.to);
        all.add(s.from, s.to);
    }
    // La case (x, y) : diagonale x + y - origin, place y - top + 1
    const int origin = std::max(all.from - 1, 0) + top - 1;
    const auto stride = static_cast<size_t>(rows), diagonals = static_cast<size_t>(std::min(all.to + 1, g.w) + bottom + 1 - origin);
    thread_local Unzeroed<Four> skewed;
    thread_local std::vector<uint8_t> unknown;
    skewed.resize(std::max(skewed.size(), diagonals * stride));
    unknown.assign(diagonals * stride, 0);
    const auto place = [&](int x, int n) { return static_cast<size_t>(x + top - 1 + n - origin) * stride + static_cast<size_t>(n); };
    const auto eachUnknown = [&](auto fn) { // fn(première case, longueur, ligne) de chaque suite que ces passes changent
        for (int n = 1; n + 1 < rows; ++n) {
            const Span s = writes[static_cast<size_t>(n)];
            if (s.from >= s.to) continue;
            const int y = top - 1 + n;
            const Grid::Run* const last = g.runs.data() + g.first[static_cast<size_t>(y) + 1];
            for (const Grid::Run* run = g.firstRun(y, s.from); run != last && run->from < s.to; ++run) {
                const int from = std::max(run->from, s.from);
                fn(from, std::min(run->to, s.to) - from, n);
            }
        }
    };
    for (int n = 0; n < rows; ++n) {
        const Span s = reads[static_cast<size_t>(n)];
        const int y = top - 1 + n;
        if (s.from >= s.to || y < 0 || y >= g.h) continue;
        const Four* const row = v + static_cast<size_t>(y) * static_cast<size_t>(g.w);
        Four* to = &skewed[place(s.from, n)];
        for (int x = s.from; x < s.to; ++x, to += stride) *to = row[x];
    }
    eachUnknown([&](int x, int count, int n) {
        uint8_t* to = &unknown[place(x, n)];
        for (int i = 0; i < count; ++i, to += stride) *to = 1;
    });
    // Les suites d'inconnues de chaque diagonale
    thread_local std::vector<Grid::Run> runs;
    thread_local std::vector<uint32_t> first;
    runs.clear();
    first.clear();
    for (size_t d = 0; d < diagonals; ++d) {
        first.push_back(static_cast<uint32_t>(runs.size()));
        const auto begin = unknown.begin() + static_cast<std::ptrdiff_t>(d * stride), end = begin + static_cast<std::ptrdiff_t>(stride);
        for (auto at = std::find(begin, end, uint8_t{1}); at != end;) {
            const auto stop = std::find(at, end, uint8_t{0});
            runs.push_back({static_cast<int>(at - begin), static_cast<int>(stop - begin)});
            at = std::find(stop, end, uint8_t{1});
        }
    }
    first.push_back(static_cast<uint32_t>(runs.size()));
    static const Diagonal pass = diagonalPass();
    for (size_t k = 0; k < boxes.size(); ++k) {
        const Rect& b = boxes[k];
        if (b.empty()) continue;
        for (int d = b.x + b.y - origin; d <= b.right() + b.bottom() - 2 - origin; ++d) {
            const int from = std::max(b.y, d + origin - b.right() + 1) - top + 1, to = std::min(b.bottom(), d + origin - b.x + 1) - top + 1;
            for (uint32_t r = first[static_cast<size_t>(d)]; r < first[static_cast<size_t>(d) + 1]; ++r) {
                const int a = std::max(runs[r].from, from), z = std::min(runs[r].to, to);
                Four* const at = &skewed[static_cast<size_t>(d) * stride + static_cast<size_t>(a)];
                if (a < z) pass(at - stride, at, at + stride, z - a, omegas[k], tol, moved[k]);
            }
        }
    }
    eachUnknown([&](int x, int count, int n) {
        Four* const row = v + static_cast<size_t>(top - 1 + n) * static_cast<size_t>(g.w) + x;
        const Four* from = &skewed[place(x, n)];
        for (int i = 0; i < count; ++i, from += stride) row[i] = *from;
    });
    return true;
}

// Toutes les passes, de 0 à la plus grande limite, par lots, carré par carré : un carré mène les passes de son lot avant de céder
// la place, et reste ainsi dans le cache de son cœur. D'une passe à l'autre, il recule d'une ligne et d'une colonne : chaque pixel
// lit exactement ce qu'il lirait si les passes se suivaient, pourvu que les carrés de gauche, du dessus et du lot précédent soient
// finis. Un seul lot traverse la grille une fois ; un trait fin, dont les carrés s'attendent l'un l'autre, en demande plusieurs.
// La couche c s'arrête à la passe limit[c]. Rend, pour chaque couche, le nombre de passes jusqu'à la première dont chaque mise à
// jour est sous tol (les suivantes sont faites : la couche est alors à refaire), limit[c] + 1 s'il n'y en a pas
// start (si donné) écrit les valeurs de départ des inconnues d'un rectangle : chaque carré prépare les siennes
using Start = std::function<void(const Lanes&, Rect)>; // les couches, le rectangle
Counts relaxTogether(const Grid& g, Four* v, const Counts& limit, float omega, int threads, float tol, const Start& start = {})
{
    struct alignas(64) Done {
        std::atomic<int> tiles{0};
    };
    struct Lines { // d'un carré : celles où il a des inconnues, toutes passes comprises, et combien il en a
        int from = std::numeric_limits<int>::max(), to = 0;
        size_t cells = 0;
    };
    constexpr int kHigh = 64, kMostBatches = 5;
    const int passes = std::ranges::max(limit);
    const int wide = std::clamp(g.w / (threads + 2) / 16 * 16, 32, 256), across = (g.w + wide - 1) / wide, down = (g.h + kHigh - 1) / kHigh;
    std::vector<Lines> lines(static_cast<size_t>(across) * static_cast<size_t>(down));
    parallelRows(down, g.cells(), [&](int row) {
        Lines* const of = &lines[static_cast<size_t>(row) * static_cast<size_t>(across)];
        for (int y = std::max(row * kHigh - passes + 1, 0); y < (row + 1 == down ? g.h : (row + 1) * kHigh); ++y)
            for (uint32_t r = g.first[static_cast<size_t>(y)]; r < g.first[static_cast<size_t>(y) + 1]; ++r) {
                const auto [from, to] = g.runs[r];
                for (int i = from / wide; i <= std::min((to + passes - 2) / wide, across - 1); ++i) {
                    of[i].from = std::min(of[i].from, y);
                    of[i].to = y + 1;
                    if (y >= row * kHigh) of[i].cells += static_cast<size_t>(std::max(std::min((i + 1) * wide, to) - std::max(i * wide, from), 0));
                }
            }
    });
    // Le plus long enchaînement de carrés qui s'attendent, dans un lot ; à plusieurs lots, il se partage entre eux
    std::vector<size_t> chain(static_cast<size_t>(across));
    size_t all = 0;
    for (size_t i = 0; i < lines.size(); ++i) {
        size_t& here = chain[i % chain.size()];
        here = (i % chain.size() ? std::max(here, *(&here - 1)) : here) + lines[i].cells;
        all += lines[i].cells;
    }
    const auto useful = static_cast<int>(std::min(chain.back() * static_cast<size_t>(threads) * 2 / std::max<size_t>(all, 1) + 1, static_cast<size_t>(kMostBatches)));
    const int batch = (passes + useful - 1) / useful, batches = (passes + batch - 1) / batch;
    std::vector<Four> pull(static_cast<size_t>(passes));
    std::vector<Moved> moved(pull.size());
    for (int k = 0; k < passes; ++k)
        for (size_t c = 0; c < kTogether; ++c) pull[static_cast<size_t>(k)].c[c] = k < limit[c] ? omega : 0.0f;
    // Les rangées de carrés de chaque lot, dans un ordre où aucune n'en attend une plus loin que les suivantes
    std::vector<std::pair<int, int>> order; // lot, rangée
    order.reserve(static_cast<size_t>(batches) * static_cast<size_t>(down));
    for (int sum = 0; sum < batches + down - 1; ++sum)
        for (int b = std::max(sum - down + 1, 0); b <= std::min(sum, batches - 1); ++b) order.emplace_back(b, sum - b);
    std::vector<Done> done(order.size()); // les carrés finis de chaque rangée
    const auto doneOf = [&](int b, int row) -> std::atomic<int>& { return done[static_cast<size_t>(b) * static_cast<size_t>(down) + static_cast<size_t>(row)].tiles; };
    std::atomic<size_t> taken{0};
    std::mutex merge;
    onThreads(static_cast<int>(std::min({static_cast<size_t>(threads), static_cast<size_t>(across) * static_cast<size_t>(batches), order.size()})), [&](int) {
        std::vector<Moved> mine(pull.size());
        std::vector<Rect> boxes; // celles d'un carré, une par passe de son lot
        for (size_t t = taken++; t < order.size(); t = taken++) {
            const auto [b, row] = order[t];
            const auto waitFor = [](const std::atomic<int>& tiles, int i) {
                for (int spin = 0; tiles.load(std::memory_order_acquire) <= i; ++spin)
                    if (spin > 200) std::this_thread::yield();
            };
            for (int i = 0; i < across; ++i) {
                if (row > 0) waitFor(doneOf(b, row - 1), i);
                if (b > 0) waitFor(doneOf(b - 1, row), i);
                if (start && b == 0) { // celles que ses passes lisent à droite et en dessous comprises
                    const int x = i ? i * wide + 1 : 0, y = row ? row * kHigh + 1 : 0;
                    start({true, true, true, true}, Rect{x, y, std::min((i + 1) * wide + 1, g.w) - x, std::min((row + 1) * kHigh + 1, g.h) - y});
                }
                const Lines& in = lines[static_cast<size_t>(row) * static_cast<size_t>(across) + static_cast<size_t>(i)];
                const int begin = b * batch, end = in.from < in.to ? std::min(begin + batch, passes) : begin;
                boxes.clear();
                for (int k = begin; k < end; ++k) {
                    const int from = std::max(row * kHigh - k, in.from), to = std::min(row + 1 == down ? g.h : (row + 1) * kHigh - k, in.to);
                    const int left = std::max(i * wide - k, 0), right = i + 1 == across ? g.w : std::max((i + 1) * wide - k, 0);
                    boxes.push_back({left, from, right - left, to - from});
                }
                // Assez d'inconnues et de passes pour payer la copie
                const bool skewed = end - begin >= 4 && in.cells * 3 >= static_cast<size_t>(wide) * kHigh &&
                                    relaxSkewed(g, boxes, v, &pull[static_cast<size_t>(begin)], tol, &mine[static_cast<size_t>(begin)]);
                for (int k = begin; k < end && !skewed; ++k) {
                    const Rect& box = boxes[static_cast<size_t>(k - begin)];
                    relaxRows(g, box.y, box.bottom(), box.x, box.right(), v, pull[static_cast<size_t>(k)], tol, mine[static_cast<size_t>(k)]);
                }
                doneOf(b, row).store(i + 1, std::memory_order_release);
            }
        }
        const std::scoped_lock held(merge);
        for (size_t k = 0; k < moved.size(); ++k)
            for (size_t c = 0; c < kTogether; ++c) moved[k].c[c] |= mine[k].c[c];
    });
    Counts out;
    for (size_t c = 0; c < kTogether; ++c) {
        out[c] = 0;
        while (out[c] < limit[c] && moved[static_cast<size_t>(out[c])].c[c]) ++out[c];
        ++out[c];
    }
    return out;
}

// Passes de sur-relaxation sur les pixels inconnus des couches de moving, chacune jusqu'à ce que sa plus grande mise à
// jour passe sous kTol. start écrit leurs valeurs de départ, et de nouveau quand des passes sont à refaire ; sans elle, v les a
void sor(const Grid& g, Four* v, Lanes moving, int maxIter, float omega, int threads, const Start& start = {})
{
    threads = static_cast<int>(std::min({static_cast<size_t>(threads), static_cast<size_t>(g.h / 8), g.holes / 4000}));
    auto live = std::ranges::count(moving, true);
    if (threads < 2) {
        if (start) start({true, true, true, true}, {0, 0, g.w, g.h});
        Four pull;
        for (size_t c = 0; c < kTogether; ++c) pull.c[c] = moving[c] ? omega : 0.0f;
        for (int it = 0; it < maxIter && live > 0; ++it) {
            Moved still;
            relaxRows(g, 0, g.h, 0, g.w, v, pull, kTol, still);
            for (int c = 0; c < kTogether; ++c)
                if (pull.c[c] != 0 && !still.c[c]) pull.c[c] = 0, --live;
        }
        return;
    }
    const auto kept = std::make_unique_for_overwrite<Four[]>(start ? 0 : g.holes); // les inconnues avant ces passes
    for (int it = 0; it < maxIter && live > 0; it += kFineIters) {
        const int n = std::min(kFineIters, maxIter - it);
        if (!start) g.save(v, kept.get());
        Counts limit{}, again{};
        for (size_t c = 0; c < kTogether; ++c) limit[c] = moving[c] ? n : 0;
        const Counts stop = relaxTogether(g, v, limit, omega, threads, kTol, it == 0 ? start : Start());
        Lanes back{};
        for (size_t c = 0; c < kTogether; ++c) {
            if (!moving[c] || stop[c] > n) continue;
            // Des passes de trop ont commencé : reprise de cette couche, avec le nombre exact
            if (!start) g.restore(kept.get(), v, static_cast<int>(c));
            back[c] = true;
            again[c] = stop[c];
            moving[c] = false;
            --live;
        }
        if (start && back != Lanes{})
            parallelRows(g.h, g.holes, [&](int y) { start(back, {0, y, g.w, 1}); });
        if (const int most = std::ranges::max(again); most > 0) relaxTogether(g, v, again, omega, threads, 0);
    }
}

// Une ligne de la grille deux fois plus grossière : une cellule connue vaut la moyenne de ses enfants connus. v, unknown : les
// rows lignes (une ou deux) de width cases qu'elle couvre
void halve(const Four* v, size_t vStride, const uint8_t* unknown, size_t stride, int width, int rows, Four* out)
{
    const auto none = [&](const uint8_t* row) { return std::all_of(row, row + width, [](uint8_t u) { return u == 0; }); };
    int first = 0;
    if (rows == 2 && none(unknown) && none(unknown + stride)) // rien que des valeurs connues : le cas courant loin du trait
        for (const Four *a = v, *b = v + vStride; first + 1 < width; first += 2, a += 2, b += 2, ++out) {
            Four s;
            for (int c = 0; c < kTogether; ++c) s.c[c] = (0.0f + a[0].c[c] + a[1].c[c] + b[0].c[c] + b[1].c[c]) / 4;
            *out = s;
        }
    for (int x = first; x < width; x += 2, ++out) {
        Four s{};
        int n = 0;
        for (int y = 0; y < rows; ++y)
            for (int q = x; q < std::min(x + 2, width); ++q) {
                if (unknown[static_cast<size_t>(y) * stride + static_cast<size_t>(q)]) continue;
                const Four& kid = v[static_cast<size_t>(y) * vStride + static_cast<size_t>(q)];
                for (int c = 0; c < kTogether; ++c) s.c[c] += kid.c[c];
                ++n;
            }
        if (n)
            for (float& c : s.c) c /= static_cast<float>(n);
        *out = s;
    }
}

// La même résolution pour plusieurs couches : mêmes inconnues, donc mêmes grilles
class Membrane {
public:
    Membrane(int w, int h, Unzeroed<uint8_t> unknown)
    {
        grids_.emplace_back(w, h, std::move(unknown));
        while (grids_.size() <= 16 && Grid::reducible(grids_.back().w, grids_.back().h, grids_.back().holes)) grids_.push_back(grids_.back().reduced());
    }
    // Les couches de on ; les autres doivent être nulles partout, et le restent. half : les moyennes de v deux à deux, faites en
    // même temps que lui ; si Grid::reducible, v ne sert alors que près des inconnues, qui n'ont pas à avoir de valeur
    void solve(Four* v, const Lanes& on, std::unique_ptr<Four[]> half = {}) const { solve(0, v, on, static_cast<int>(threadCount()), std::move(half)); }
    const Unzeroed<uint8_t>& unknown() const { return grids_.front().unknown; }

private:
    void solve(size_t level, Four* v, const Lanes& on, int threads, std::unique_ptr<Four[]> cv = {}) const
    {
        const Grid& g = grids_[level];
        if (g.idle()) return;
        if (level + 1 == grids_.size()) {
            for (size_t c = 0; c < kTogether; ++c) {
                if (!on[c]) continue;
                double sum = 0;
                for (size_t i = 0; i < g.cells(); ++i)
                    if (!g.unknown[i]) sum += v[i].c[c];
                const float mean = static_cast<float>(sum / static_cast<double>(g.cells() - g.holes));
                for (size_t i = 0; i < g.cells(); ++i)
                    if (g.unknown[i]) v[i].c[c] = mean;
            }
            sor(g, v, on, 2000, 1.85f, threads);
            return;
        }
        const Grid& c = grids_[level + 1];
        const int w = g.w, h = g.h, cw = c.w, chh = c.h;
        if (!cv) {
            cv = std::make_unique_for_overwrite<Four[]>(c.cells());
            parallelRows(chh, g.cells(), [&](int cy) {
                halve(&v[static_cast<size_t>(cy) * 2 * w], static_cast<size_t>(w), &g.unknown[static_cast<size_t>(cy) * 2 * w], static_cast<size_t>(w), w, std::min(2, h - cy * 2),
                      &cv[static_cast<size_t>(cy) * cw]);
            });
        }
        solve(level + 1, cv.get(), on, threads);
        // Retour à la grille fine par interpolation bilinéaire, comme départ des passes
        struct Column {
            int x0, x1;
            float tx;
        };
        std::vector<Column> columns(static_cast<size_t>(w));
        for (int x = 0; x < w; ++x) {
            const float fx = std::clamp((x + 0.5f) / 2 - 0.5f, 0.0f, static_cast<float>(cw - 1));
            const int x0 = static_cast<int>(fx);
            columns[static_cast<size_t>(x)] = {x0, std::min(x0 + 1, cw - 1), fx - static_cast<float>(x0)};
        }
        const auto spread = [&]<bool kAll>(std::bool_constant<kAll>, const Lanes& of, Rect in) {
            for (int y = in.y; y < in.bottom(); ++y) {
                const float fy = std::clamp((y + 0.5f) / 2 - 0.5f, 0.0f, static_cast<float>(chh - 1));
                const int y0 = static_cast<int>(fy), y1 = std::min(y0 + 1, chh - 1);
                const float ty = fy - static_cast<float>(y0);
                const Four *up = &cv[static_cast<size_t>(y0) * cw], *down = &cv[static_cast<size_t>(y1) * cw];
                Four* row = v + static_cast<size_t>(y) * w;
                const Grid::Run* const last = g.runs.data() + g.first[static_cast<size_t>(y) + 1];
                for (const Grid::Run* run = g.firstRun(y, in.x); run != last && run->from < in.right(); ++run)
                    for (int x = std::max(run->from, in.x); x < std::min(run->to, in.right()); ++x) {
                        const auto [x0, x1, tx] = columns[static_cast<size_t>(x)];
                        for (size_t q = 0; q < kTogether; ++q) {
                            if (!kAll && !of[q]) continue;
                            const float a = up[x0].c[q] + (up[x1].c[q] - up[x0].c[q]) * tx;
                            const float b = down[x0].c[q] + (down[x1].c[q] - down[x0].c[q]) * tx;
                            row[x].c[q] = a + (b - a) * ty;
                        }
                    }
            }
        };
        sor(g, v, on, kFineIters, kFineOmega, threads, [&](const Lanes& of, Rect in) {
            if (of == Lanes{true, true, true, true}) spread(std::true_type(), of, in);
            else spread(std::false_type(), of, in);
        });
    }
    std::vector<Grid> grids_;
};

// Résout chaque couche : known(i, c) donne la valeur connue de la case i, put(i, c, v) reçoit la solution
template <class Known, class Put> void solveChannels(int w, int h, int ch, const std::vector<uint8_t>& unknown, Known known, Put put)
{
    const size_t n = unknown.size();
    const auto width = static_cast<size_t>(w);
    // Une couche nulle partout (l'alpha d'un calque opaque) donne zéro : rien à y résoudre
    std::vector<int> rough;
    for (int c = 0; c < ch; ++c) {
        std::atomic<bool> any = false;
        parallelRows(h, n, [&](int y) {
            const size_t end = (static_cast<size_t>(y) + 1) * width;
            for (size_t i = end - width; i < end && !any.load(std::memory_order_relaxed); ++i)
                if (!unknown[i] && known(i, c) != 0) any = true;
        });
        if (any) rough.push_back(c);
        else
            parallelRows(h, n, [&](int y) {
                const size_t end = (static_cast<size_t>(y) + 1) * width;
                for (size_t i = end - width; i < end; ++i) put(i, c, 0.0f);
            });
    }
    if (rough.empty()) return;
    const Membrane membrane(w, h, Unzeroed<uint8_t>(unknown.begin(), unknown.end()));
    const auto v = std::make_unique_for_overwrite<Four[]>(n);
    for (size_t at = 0; at < rough.size(); at += kTogether) {
        const int count = static_cast<int>(std::min(rough.size() - at, static_cast<size_t>(kTogether)));
        const int* const which = rough.data() + at;
        parallelRows(h, n, [&](int y) {
            const size_t end = (static_cast<size_t>(y) + 1) * width;
            for (size_t i = end - width; i < end; ++i) {
                Four q{};
                if (!unknown[i])
                    for (int k = 0; k < count; ++k) q.c[k] = known(i, which[k]);
                v[i] = q;
            }
        });
        Lanes on{};
        std::fill_n(on.begin(), count, true);
        membrane.solve(v.get(), on);
        parallelRows(h, n, [&](int y) {
            const size_t end = (static_cast<size_t>(y) + 1) * width;
            for (size_t i = end - width; i < end; ++i)
                for (int k = 0; k < count; ++k) put(i, which[k], v[i].c[k]);
        });
    }
}

} // namespace

void solveMembrane(int w, int h, const std::vector<uint8_t>& unknown, std::vector<float>& v)
{
    // Sans aucune valeur connue, celles d'arrivée restent
    if (std::ranges::all_of(unknown, [](uint8_t u) { return u != 0; })) return;
    solveChannels(w, h, 1, unknown, [&](size_t i, int) { return v[i]; }, [&](size_t i, int, float value) { v[i] = value; });
}

// Le raccord, sur place : seuls les pixels de mask changent dans dst
static void cloneInto(int w, int h, int ch, std::span<const float> src, std::span<float> dst, const std::vector<uint8_t>& mask)
{
    const auto n = static_cast<size_t>(ch);
    solveChannels(
        w, h, ch, mask, [&](size_t i, int c) { return dst[i * n + static_cast<size_t>(c)] - src[i * n + static_cast<size_t>(c)]; },
        [&](size_t i, int c, float v) {
            const size_t k = i * n + static_cast<size_t>(c);
            if (mask[i]) dst[k] = src[k] + v;
        });
}

std::vector<float> seamlessClone(int w, int h, int ch, const std::vector<float>& src, const std::vector<float>& dst, const std::vector<uint8_t>& mask)
{
    std::vector<float> out = dst;
    cloneInto(w, h, ch, src, out, mask);
    return out;
}

std::vector<float> seamlessCloneTrimmed(int w, int h, int ch, const std::vector<float>& src, const std::vector<float>& dst, const std::vector<uint8_t>& mask)
{
    // Un pixel du bord n'est plus cru quand son écart dépasse ce plancher et trois fois l'écart médian
    constexpr float kFloor = 0.1f, kFactor = 3.0f;
    const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h), sw = static_cast<size_t>(w), sc = static_cast<size_t>(ch);
    const auto near = [&](size_t i, const auto& each) {
        const size_t x = i % sw, y = i / sw;
        if (x > 0) each(i - 1);
        if (x + 1 < sw) each(i + 1);
        if (y > 0) each(i - sw);
        if (y + 1 < static_cast<size_t>(h)) each(i + sw);
    };
    const auto mismatch = [&](size_t i) {
        float m = 0;
        for (size_t c = 0; c < sc; ++c) m = std::max(m, std::abs(dst[i * sc + c] - src[i * sc + c]));
        return m;
    };
    std::vector<size_t> boundary, queue;
    std::vector<float> sorted;
    for (size_t i = 0; i < n; ++i) {
        if (mask[i]) continue;
        bool touches = false;
        near(i, [&](size_t j) { touches = touches || mask[j]; });
        if (touches) boundary.push_back(i), sorted.push_back(mismatch(i));
    }
    if (boundary.empty()) return seamlessClone(w, h, ch, src, dst, mask);
    std::ranges::sort(sorted);
    const float limit = std::max(sorted[sorted.size() / 2] * kFactor, kFloor);
    std::vector<uint8_t> foreign(n);
    for (size_t i : boundary)
        if (mismatch(i) > limit) foreign[i] = 1, queue.push_back(i);
    // Au-delà de la moitié du bord, rien ne distingue plus l'exception de la règle
    if (queue.empty() || queue.size() * 2 > boundary.size()) return seamlessClone(w, h, ch, src, dst, mask);
    while (!queue.empty()) { // toute la zone d'écart reliée à ces pixels
        const size_t i = queue.back();
        queue.pop_back();
        near(i, [&](size_t j) {
            if (!foreign[j] && mask[j] && mismatch(j) > limit) foreign[j] = 1, queue.push_back(j);
        });
    }
    std::vector<float> patched = src; // et un pixel de plus autour
    for (size_t i = 0; i < n; ++i) {
        if (!foreign[i]) continue;
        const int x = static_cast<int>(i % sw), y = static_cast<int>(i / sw);
        for (int j = std::max(y - 1, 0); j <= std::min(y + 1, h - 1); ++j)
            for (int k = std::max(x - 1, 0); k <= std::min(x + 1, w - 1); ++k) {
                const size_t p = (static_cast<size_t>(j) * sw + static_cast<size_t>(k)) * sc;
                std::copy_n(&dst[p], sc, &patched[p]);
            }
    }
    return seamlessClone(w, h, ch, patched, dst, mask);
}

std::vector<float> membraneFill(int w, int h, int ch, const std::vector<float>& img, const std::vector<uint8_t>& hole)
{
    const auto n = static_cast<size_t>(ch);
    std::vector<float> out(static_cast<size_t>(w) * h * n);
    solveChannels(
        w, h, ch, hole, [&](size_t i, int c) { return img[i * n + static_cast<size_t>(c)]; },
        [&](size_t i, int c, float v) { out[i * n + static_cast<size_t>(c)] = v; });
    return out;
}

namespace {

void toStraightF(Rgba8 p, float* o)
{
    const float a = p.a / 255.0f;
    o[3] = a;
    o[0] = a > 0 ? std::min(1.0f, p.r / 255.0f / a) : 0.0f;
    o[1] = a > 0 ? std::min(1.0f, p.g / 255.0f / a) : 0.0f;
    o[2] = a > 0 ? std::min(1.0f, p.b / 255.0f / a) : 0.0f;
}

// La même, de n pixels ; une ligne opaque n'a rien à diviser par son alpha
void toStraightF(const uint8_t* p, size_t n, float* o)
{
    uint8_t alpha = 255;
    for (size_t i = 0; i < n; ++i) alpha &= p[i * 4 + 3];
    if (alpha == 255)
        for (size_t i = 0; i < n * 4; ++i) o[i] = p[i] / 255.0f;
    else
        for (size_t i = 0; i < n * 4; i += 4) toStraightF({p[i], p[i + 1], p[i + 2], p[i + 3]}, o + i);
}

// Entiers : de 0 à 1 ; 32 bits : pas de lumière négative ; l'alpha toujours de 0 à 1 (PhotoCraft, clamp_samples)
void clampPixel(PixelFormat f, float* px)
{
    const bool real = f.sample == SampleType::F32;
    for (int c = 0; c < f.channels(); ++c) px[c] = real && c + 1 < f.channels() ? std::max(px[c], 0.0f) : std::clamp(px[c], 0.0f, 1.0f);
}

// Ce que les corrections lisent d'un calque : ses couches exactes, ou le RVBA droit de l'image 8 bits
class Canvas {
public:
    explicit Canvas(const Plane& layer) : color_(layer.pixels.color()) {}
    size_t channels() const { return color_ ? static_cast<size_t>(color_->format.channels()) : 4; }
    void read(const PixelSource& from, int x, int y, float* o) const
    {
        if (color_) from.read(*color_, x, y, o);
        else toStraightF(from(x, y), o);
    }
    void read(const Plane& from, Rect r, float* o) const
    {
        if (color_) return readNativeBands(from.pixels, *color_, r.translated(-from.x, -from.y), o);
        const size_t stride = static_cast<size_t>(std::max(r.w, 0)) * 4;
        parallelRows(r.h, static_cast<size_t>(std::max(r.h, 0)) * stride / 4, [&](int y) {
            thread_local std::vector<uint8_t> row;
            row.resize(stride);
            from.pixels.readRect({r.x - from.x, r.y + y - from.y, r.w, 1}, row.data(), static_cast<std::ptrdiff_t>(stride));
            toStraightF(row.data(), stride / 4, o + static_cast<size_t>(y) * stride);
        });
    }
    std::optional<Plane> image(const PixelSource& s) const { return s.image(color_.get()); }
    const DocumentColor* color() const { return color_.get(); }
    // sample, ou le calque lui-même s'il n'y en a pas
    void read(const PixelSource& sample, const Plane& layer, Rect r, float* o) const
    {
        if (!sample) return read(layer, r, o);
        if (const std::optional<Plane> image = sample.image(color_.get())) return read(*image, r, o);
        const size_t cells = sample.concurrent() ? static_cast<size_t>(std::max(r.w, 0)) * static_cast<size_t>(std::max(r.h, 0)) : 0;
        parallelRows(r.h, cells, [&](int y) {
            float* to = o + static_cast<size_t>(y) * static_cast<size_t>(r.w) * channels();
            for (int x = r.x; x < r.right(); ++x, to += channels()) read(sample, x, r.y + y, to);
        });
    }

private:
    std::shared_ptr<const DocumentColor> color_;
};

// Appelle tile(tx, ty, part) pour chaque tuile que touche local, chacune dans son fil si la zone est grande, et réunit les
// zones qu'elles rendent
template <class F> Rect eachTile(Rect local, F tile)
{
    if (local.empty()) return {};
    const int tx0 = floorDiv(local.x, kTile), ty0 = floorDiv(local.y, kTile);
    const int across = floorDiv(local.right() - 1, kTile) - tx0 + 1, down = floorDiv(local.bottom() - 1, kTile) - ty0 + 1;
    std::vector<Rect> changed(static_cast<size_t>(across) * static_cast<size_t>(down));
    const auto one = [&](size_t n) {
        const int tx = tx0 + static_cast<int>(n) % across, ty = ty0 + static_cast<int>(n) / across;
        changed[n] = tile(tx, ty, local.intersected({tx * kTile, ty * kTile, kTile, kTile}));
    };
    if (static_cast<int64_t>(local.w) * local.h >= 40000) parallelFor(changed.size(), one);
    else
        for (size_t n = 0; n < changed.size(); ++n) one(n);
    Rect all;
    for (const Rect& r : changed) all = all.united(r);
    return all;
}

// Écrit les pixels de g que fn(x, y, p) change : p, celui de before en (x, y) dans le document ; make(part) rend fn pour la part
// de g d'une tuile. Rend la zone où l'image a changé
template <class F> Rect writeTiles(Plane& layer, const DocumentColor& c, Rect g, const Plane& before, F make)
{
    const Plane from = before; // figé : ce peut être le calque même
    const auto ch = static_cast<size_t>(c.format.channels());
    const Rect local = g.translated(-layer.x, -layer.y);
    std::mutex lock;
    return eachTile(local, [&](int tx, int ty, Rect part) {
        Rect changed;
        const auto fn = make(part.translated(layer.x, layer.y));
        if constexpr (requires { fn.idle(); })
            if (fn.idle()) return changed;
        std::optional<NativeTileWriter> writer;
        thread_local std::vector<float> px;
        px.resize(static_cast<size_t>(part.w) * static_cast<size_t>(part.h) * ch);
        readNative(from.pixels, c, part.translated(layer.x - from.x, layer.y - from.y), px.data());
        float* p = px.data();
        for (int y = part.y; y < part.bottom(); ++y)
            for (int x = part.x; x < part.right(); ++x, p += ch) {
                float was[5];
                std::copy_n(p, ch, was);
                if (!fn(x + layer.x, y + layer.y, p) || std::equal(p, p + ch, was)) continue;
                if (!writer) writer.emplace(layer.pixels, c, tx, ty, &lock);
                writer->set(x - tx * kTile, y - ty * kTile, p);
                changed = changed.united({x + layer.x, y + layer.y, 1, 1});
            }
        return changed;
    });
}

// La même, fn recevant le rang du pixel dans g
template <class F> Rect writePixels(Plane& layer, const DocumentColor& c, Rect g, const Plane& before, F fn)
{
    return writeTiles(layer, c, g, before, [&](Rect) {
        return [&](int x, int y, float* p) { return fn(static_cast<size_t>(y - g.y) * static_cast<size_t>(g.w) + static_cast<size_t>(x - g.x), p); };
    });
}

// x, de 0 à 255, au plus proche (0,5 vers le haut, comme std::lround)
inline uint8_t toByte(float x)
{
    const int whole = static_cast<int>(x);
    return static_cast<uint8_t>(whole + (x - static_cast<float>(whole) >= 0.5f));
}

// n pixels RVBA droits vers l'image 8 bits prémultipliée
void toPremultiplied(const float* p, size_t n, uint8_t* o)
{
    for (size_t i = 0; i < n * 4; i += 4) {
        const float a = std::clamp(p[i + 3], 0.0f, 1.0f), times[4] = {a, a, a, 1};
        for (size_t c = 0; c < 4; ++c) o[i + c] = toByte(std::clamp(p[i + c], 0.0f, 1.0f) * times[c] * 255);
    }
}

// Ce qui se pose dans un rectangle : les couches du document, alpha droit, et la couverture ; une ligne tous les stride pixels
struct Patch {
    const float* healed;
    const float* cov;
    size_t stride;
};

// Pose sur before, selon la couverture, ce que patch(part) donne pour la part de g (document) de chaque tuile, dans layer ;
// rend la zone modifiée
template <class F> Rect applyPatches(Plane& layer, const Plane& before, Rect g, F patch, bool keepAlpha, BlendMode mode)
{
    if (const std::shared_ptr<const DocumentColor> c = layer.pixels.color()) {
        // Sur les couches du document, comme une couleur de peinture propre à chaque pixel
        const auto ch = static_cast<size_t>(c->format.channels());
        struct Pose {
            const DocumentColor& c;
            Rect part;
            Patch from;
            size_t ch;
            bool keepAlpha;
            BlendMode mode;
            // Rien à poser dans cette tuile : inutile de la lire
            bool idle() const
            {
                for (int y = 0; y < part.h; ++y) {
                    const float* const row = from.cov + static_cast<size_t>(y) * from.stride;
                    if (std::any_of(row, row + part.w, [](float k) { return k > 0; })) return false;
                }
                return true;
            }
            bool operator()(int x, int y, float* p) const
            {
                const size_t i = static_cast<size_t>(y - part.y) * from.stride + static_cast<size_t>(x - part.x);
                if (from.cov[i] <= 0) return false;
                PaintColor v;
                std::copy_n(&from.healed[i * ch], ch, v.native.begin());
                clampPixel(c.format, v.native.data());
                paintPixel(c, p, v, std::min(from.cov[i], 1.0f), mode, keepAlpha, PaintMix::Brush);
                return true;
            }
        };
        return writeTiles(layer, *c, g, before, [&](Rect part) { return Pose{*c, part, patch(part), ch, keepAlpha, mode}; });
    }
    std::mutex lock;
    return eachTile(g.translated(-layer.x, -layer.y), [&](int tx, int ty, Rect part) {
        Rect changed;
        const uint8_t* now; // la tuile telle qu'elle est ; nullptr : absente
        {
            const std::scoped_lock held(lock); // le tampon peut gagner une tuile pendant la recherche de celle-ci
            const Tile* t = layer.pixels.tile(tx, ty);
            now = t ? t->at(0, 0) : nullptr;
        }
        const Rgba8 fill = layer.pixels.fillValue();
        const uint8_t absent[4] = {fill.r, fill.g, fill.b, fill.a};
        uint8_t* to = nullptr;
        const Patch from = patch(part.translated(layer.x, layer.y));
        const auto w = static_cast<size_t>(part.w);
        thread_local std::vector<uint8_t> below, over, opacity; // une ligne
        below.resize(w * 4);
        over.resize(w * 4);
        opacity.resize(w);
        for (int ly = part.y; ly < part.bottom(); ++ly) {
            const int X = part.x + layer.x, Y = ly + layer.y;
            const size_t first = static_cast<size_t>(ly - part.y) * from.stride;
            const float* const cov = from.cov + first;
            if (std::all_of(cov, cov + w, [](float k) { return k <= 0; })) continue;
            before.pixels.readRect({X - before.x, Y - before.y, part.w, 1}, below.data(), static_cast<std::ptrdiff_t>(below.size()));
            toPremultiplied(from.healed + first * 4, w, over.data());
            for (size_t x = 0; x < w; ++x) opacity[x] = toByte(std::clamp(cov[x], 0.0f, 1.0f) * 255);
            uint8_t* const d = below.data();
            for (size_t x = 0, end; x < w; x = end) { // d'une même opacité à la fois
                for (end = x + 1; end < w && opacity[end] == opacity[x];) ++end;
                (keepAlpha ? blendRowKeep : blendRow)(d + x * 4, &over[x * 4], static_cast<int>(end - x), opacity[x], mode, X + static_cast<int>(x), Y);
            }
            const size_t row = (static_cast<size_t>(ly - ty * kTile) * kTile + static_cast<size_t>(part.x - tx * kTile)) * 4;
            size_t left = w, right = 0; // ce que la ligne change
            for (size_t x = 0; x < w; ++x) {
                if (cov[x] <= 0 || std::memcmp(now ? now + row + x * 4 : absent, d + x * 4, 4) == 0) continue;
                if (!to) {
                    std::shared_ptr<Tile>* slot;
                    {
                        const std::scoped_lock held(lock);
                        slot = &layer.pixels.slot(tx, ty);
                    }
                    now = to = layer.pixels.open(*slot).at(0, 0);
                }
                std::memcpy(to + row + x * 4, d + x * 4, 4);
                left = std::min(left, x);
                right = x + 1;
            }
            if (left < right) changed = changed.united({X + static_cast<int>(left), Y, static_cast<int>(right - left), 1});
        }
        return changed;
    });
}

// La même chose de tableaux qui couvrent g
Rect applyCoverage(Plane& layer, const Plane& before, Rect g, std::span<const float> healed, std::span<const float> cov, bool keepAlpha,
                   BlendMode mode)
{
    if (g.empty()) return {};
    const size_t ch = healed.size() / cov.size(), width = static_cast<size_t>(g.w);
    return applyPatches(
        layer, before, g,
        [&](Rect part) {
            const size_t i = static_cast<size_t>(part.y - g.y) * width + static_cast<size_t>(part.x - g.x);
            return Patch{&healed[i * ch], &cov[i], width};
        },
        keepAlpha, mode);
}

void blendPatch(int w, int h, size_t ch, std::span<const float> src, std::span<float> dst, const std::vector<uint8_t>& mask, int previewCells);

// Où la source n'a rien (hors de l'image, transparente), elle prend la couleur de l'image, alpha à part : elle y passe telle
// quelle, au lieu de tirer le raccord vers le clair (PhotoCraft #33232)
void groundSource(float* src, const float* dst, size_t pixels, size_t ch)
{
    const size_t alpha = ch - 1;
    for (const float* const end = src + pixels * ch; src < end; src += ch, dst += ch)
        if (src[alpha] <= 0) std::copy_n(dst, alpha, src);
}

// Un mode du Correcteur mélange la source à l'image avant le raccord : une zone unie reste comme elle est (PhotoCraft #33968)
void blendSource(const DocumentColor* color, float* src, const float* dst, size_t pixels, size_t ch, BlendMode mode)
{
    static const DocumentColor rgb8;
    const DocumentColor& c = color ? *color : rgb8;
    for (const float* const end = src + pixels * ch; src < end; src += ch, dst += ch) {
        if (src[ch - 1] <= 0) continue;
        PaintColor v;
        std::copy_n(src, ch, v.native.begin());
        std::copy_n(dst, ch, src);
        paintPixel(c, src, v, 1, mode, false, PaintMix::Brush);
    }
}

// Le raccord entier d'un trait, bloc par bloc : seule la correction, une valeur par couche et par pixel de g, est gardée d'un
// bout à l'autre. Les pixels se lisent en la préparant, puis en la posant. read(r, o) lit la source ; quatre couches au plus.
// before et la source ne changent pas quand layer s'écrit. ground : groundSource
template <class Read> Rect healBlocks(Plane& layer, const Plane& before, const Plane& coverage, Rect g, const Canvas& px, Read read, bool ground, bool keepAlpha, BlendMode mode)
{
    const size_t ch = px.channels(), width = static_cast<size_t>(g.w), n = width * static_cast<size_t>(g.h);
    const auto at = [&](int x, int y) { return static_cast<size_t>(y - g.y) * width + static_cast<size_t>(x - g.x); };
    // La couverture d'un bloc ; faux si elle est nulle
    const auto covers = [&](Rect r, std::vector<float>& cov) {
        thread_local std::vector<uint8_t> row;
        cov.resize(static_cast<size_t>(r.w) * static_cast<size_t>(r.h));
        bool any = false;
        for (int y = 0; y < r.h; ++y) {
            readAlpha(coverage, r.x, r.y + y, r.w, row);
            float* o = &cov[static_cast<size_t>(y) * static_cast<size_t>(r.w)];
            for (size_t x = 0; x < static_cast<size_t>(r.w); ++x) {
                o[x] = row[x * 4 + 3] / 255.0f;
                any = any || row[x * 4 + 3];
            }
        }
        return any;
    };
    // Par blocs, une bande de blocs par fil : une page de mémoire neuve n'est alors demandée que par un ou deux fils
    constexpr int kWide = 128, kHigh = 32; // pairs : les moyennes d'un bloc ne dépendent que de lui
    const int across = (g.w + kWide - 1) / kWide, down = (g.h + kHigh - 1) / kHigh, halfWidth = (g.w + 1) / 2;
    const auto blockAt = [&](int bx, int by) { return Rect{g.x + bx * kWide, g.y + by * kHigh, kWide, kHigh}.intersected(g); };
    const auto eachBand = [&](auto fn) {
        const auto band = [&](size_t by) {
            const SerialScope alone;
            for (int bx = 0; bx < across; ++bx) fn(bx, static_cast<int>(by));
        };
        if (n >= 40000) parallelFor(static_cast<size_t>(down), band);
        else
            for (int by = 0; by < down; ++by) band(static_cast<size_t>(by));
    };
    // Où le trait passe
    std::vector<uint8_t> painted(static_cast<size_t>(across) * static_cast<size_t>(down));
    eachBand([&](int bx, int by) {
        thread_local std::vector<float> cov;
        painted[static_cast<size_t>(by) * static_cast<size_t>(across) + static_cast<size_t>(bx)] = covers(blockAt(bx, by), cov);
    });
    const auto near = [&](int bx, int by) {
        for (int y = std::max(by - 1, 0); y <= std::min(by + 1, down - 1); ++y)
            for (int x = std::max(bx - 1, 0); x <= std::min(bx + 1, across - 1); ++x)
                if (painted[static_cast<size_t>(y) * static_cast<size_t>(across) + static_cast<size_t>(x)]) return true;
        return false;
    };
    // L'écart entre les deux images hors du trait, à prolonger dedans. Il s'écrit dans v près du trait ; ailleurs, seules comptent ses
    // moyennes, pour les grilles plus grossières. whole : partout
    Unzeroed<uint8_t> mask(n);
    const auto v = std::make_unique_for_overwrite<Four[]>(n);
    auto half = std::make_unique_for_overwrite<Four[]>(static_cast<size_t>(halfWidth) * static_cast<size_t>((g.h + 1) / 2));
    std::array<std::atomic<bool>, kTogether> differs{}; // une couche sans aucun écart autour du trait n'a rien à résoudre
    std::atomic<size_t> holes{0};
    const auto prepare = [&](bool whole) {
        holes = 0;
        eachBand([&](int bx, int by) {
            thread_local std::vector<float> cov, src, dst;
            const Rect r = blockAt(bx, by);
            const size_t start = at(r.x, r.y);
            const size_t cells = static_cast<size_t>(r.w) * static_cast<size_t>(r.h);
            src.resize(cells * ch);
            read(r, src.data());
            const bool crossed = painted[static_cast<size_t>(by) * static_cast<size_t>(across) + static_cast<size_t>(bx)];
            if (crossed) covers(r, cov);
            size_t inside = 0;
            for (int y = 0; y < r.h; ++y) {
                uint8_t* const row = &mask[start + static_cast<size_t>(y) * width];
                std::fill_n(row, r.w, uint8_t{0});
                if (!crossed) continue;
                const size_t i = static_cast<size_t>(y) * static_cast<size_t>(r.w);
                for (size_t x = 0; x < static_cast<size_t>(r.w); ++x) inside += row[x] = cov[i + x] > 0 && src[(i + x + 1) * ch - 1] > 0;
            }
            holes += inside;
            std::array<Four, static_cast<size_t>(kWide) * kHigh> apart;
            const bool kept = whole || near(bx, by);
            const size_t stride = kept ? width : static_cast<size_t>(kWide);
            Four* const values = kept ? &v[start] : apart.data();
            if (inside < cells || whole) {
                dst.resize(cells * ch);
                px.read(before, r, dst.data());
                if (ground) groundSource(src.data(), dst.data(), cells, ch);
                std::array<uint32_t, kTogether> found{};
                const float *s = src.data(), *d = dst.data();
                for (int y = 0; y < r.h; ++y) {
                    const uint8_t* const row = &mask[start + static_cast<size_t>(y) * width];
                    Four* const to = values + static_cast<size_t>(y) * stride;
                    if (inside == 0 && ch == kTogether) {
                        const float* const end = d + static_cast<size_t>(r.w) * ch;
                        for (float* o = to->c; d < end; o += kTogether, d += kTogether, s += kTogether)
                            for (size_t c = 0; c < kTogether; ++c) {
                                o[c] = d[c] - s[c];
                                found[c] |= o[c] != 0;
                            }
                        continue;
                    }
                    for (int x = 0; x < r.w; ++x, s += ch, d += ch) {
                        Four q{};
                        if (!row[x])
                            for (size_t c = 0; c < ch; ++c) {
                                q.c[c] = d[c] - s[c];
                                found[c] |= q.c[c] != 0;
                            }
                        to[x] = q;
                    }
                }
                for (size_t c = 0; c < ch; ++c)
                    if (found[c]) differs[c].store(true, std::memory_order_relaxed);
            }
            for (int y = 0; y < r.h; y += 2)
                halve(values + static_cast<size_t>(y) * stride, stride, &mask[start + static_cast<size_t>(y) * width], width, r.w, std::min(2, r.h - y),
                      &half[static_cast<size_t>(by * kHigh + y) / 2 * static_cast<size_t>(halfWidth) + static_cast<size_t>(bx) * kWide / 2]);
        });
    };
    prepare(false);
    if (!Grid::reducible(g.w, g.h, holes)) prepare(true); // une seule grille part de la moyenne de toutes les valeurs connues
    Lanes on;
    for (size_t c = 0; c < kTogether; ++c) on[c] = differs[c];
    const bool uneven = on != Lanes{};
    std::optional<Membrane> membrane;
    if (uneven) {
        membrane.emplace(g.w, g.h, std::move(mask));
        membrane->solve(v.get(), on, std::move(half));
    }
    const uint8_t* const healing = uneven ? membrane->unknown().data() : mask.data();
    return applyPatches(
        layer, before, g,
        [&](Rect r) {
            const SerialScope alone;
            thread_local std::vector<float> cov, healed;
            const auto stride = static_cast<size_t>(r.w);
            if (!covers(r, cov)) return Patch{nullptr, cov.data(), stride};
            healed.resize(cov.size() * ch);
            read(r, healed.data());
            float* o = healed.data();
            for (int y = r.y; y < r.bottom(); ++y)
                for (size_t i = at(r.x, y), end = i + stride; i < end; ++i, o += ch)
                    for (size_t c = 0; c < ch; ++c) o[c] = healing[i] ? o[c] + (uneven ? v[i].c[c] : 0.0f) : 0.0f; // pas de source : rien à poser
            return Patch{healed.data(), cov.data(), stride};
        },
        keepAlpha, mode);
}

} // namespace

Rect healStroke(Plane& layer, const Plane& before, const Plane& coverage, const PixelSource& source, BlendMode mode, bool replace,
                bool keepAlpha, Rect clip, int previewCells)
{
    const Rect covered = tightBounds(coverage, clip);
    if (covered.empty()) return {};
    // Deux pixels sans couverture autour : un bord de Dirichlet pour la résolution
    const Rect g = Rect{covered.x - 2, covered.y - 2, covered.w + 4, covered.h + 4}.intersected(clip);
    const int w = g.w, h = g.h;
    const size_t n = static_cast<size_t>(w) * h;
    const Canvas px(layer);
    const size_t ch = px.channels();
    const bool blends = !replace && mode != BlendMode::Normal, ground = blends || !source.pattern();
    const BlendMode chosen = std::exchange(mode, blends ? BlendMode::Normal : mode);
    if (!replace && previewCells <= 0 && ch <= kTogether) {
        const Plane kept = before; // figé : ce peut être le calque même
        const std::optional<Plane> image = source ? px.image(source) : kept;
        const auto blended = [&](Rect r, float* o) {
            if (!blends) return;
            thread_local std::vector<float> under;
            const size_t cells = static_cast<size_t>(r.w) * static_cast<size_t>(r.h);
            under.resize(cells * ch);
            px.read(kept, r, under.data());
            blendSource(px.color(), o, under.data(), cells, ch, chosen);
        };
        if (image) return healBlocks(layer, kept, coverage, g, px, [&](Rect r, float* o) { px.read(*image, r, o); blended(r, o); }, ground, keepAlpha, mode);
        if (source.concurrent()) return healBlocks(layer, kept, coverage, g, px, [&](Rect r, float* o) { px.read(source, kept, r, o); blended(r, o); }, ground, keepAlpha, mode);
    }
    Unzeroed<float> src(n * ch), dst(n * ch), cov(n);
    std::vector<uint8_t> mask(n, 0);
    px.read(before, g, dst.data());
    px.read(source, before, g, src.data());
    if (blends) parallelRows(h, n, [&](int y) { blendSource(px.color(), &src[static_cast<size_t>(y) * w * ch], &dst[static_cast<size_t>(y) * w * ch], static_cast<size_t>(w), ch, chosen); });
    parallelRows(h, n, [&](int y) {
        thread_local std::vector<uint8_t> row;
        readAlpha(coverage, g.x, g.y + y, w, row);
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * w + x;
            cov[i] = row[static_cast<size_t>(x) * 4 + 3] / 255.0f;
            mask[i] = cov[i] > 0 && src[(i + 1) * ch - 1] > 0;
        }
    });
    if (!replace) {
        if (ground) groundSource(src.data(), dst.data(), n, ch);
        blendPatch(w, h, ch, src, dst, mask, previewCells);
    }
    Unzeroed<float>& healed = replace ? src : dst;
    parallelRows(h, n, [&](int y) {
        for (size_t i = static_cast<size_t>(y) * w; i < static_cast<size_t>(y + 1) * w; ++i)
            if (!mask[i]) std::fill_n(&healed[i * ch], ch, 0.0f); // pas de source : rien à poser
    });
    return applyCoverage(layer, before, g, healed, cov, keepAlpha, mode);
}

namespace {

// Pose dans to le rectangle r de from tourné de (dx, dy) : ce qui sort de canvas y revient par le bord opposé
void copyTurned(Plane& to, const Plane& from, Rect r, Rect canvas, int dx, int dy)
{
    r = r.intersected(canvas);
    if (r.empty()) return;
    const auto in = [](int v, int n) { return (v % n + n) % n; };
    withPixelKind(to.pixels, [&](auto kind) {
        std::vector<typename decltype(kind)::T> px;
        for (int y = r.y, h = 0; y < r.bottom(); y += h) {
            const int sy = canvas.y + in(y - dy - canvas.y, canvas.h);
            h = std::min(r.bottom() - y, canvas.bottom() - sy);
            for (int x = r.x, w = 0; x < r.right(); x += w) {
                const int sx = canvas.x + in(x - dx - canvas.x, canvas.w);
                w = std::min(r.right() - x, canvas.right() - sx);
                px.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * static_cast<size_t>(kind.n));
                kind.copyFrom(from.pixels, {sx - from.x, sy - from.y, w, h}, px.data());
                kind.copyTo(to.pixels, {x - to.x, y - to.y, w, h}, px.data());
            }
        }
    });
}

} // namespace

Rect healStrokeWrapped(Plane& layer, const Plane& before, const Plane& coverage, const PixelSource& source, BlendMode mode, bool replace,
                       bool keepAlpha, Rect canvas, Rect clip, int previewCells)
{
    const Rect covered = tightBounds(coverage, clip.intersected(canvas));
    if (covered.empty()) return {};
    std::vector<uint8_t> across(static_cast<size_t>(canvas.w)), down(static_cast<size_t>(canvas.h)), row;
    for (int y = covered.y; y < covered.bottom(); ++y) {
        readAlpha(coverage, covered.x, y, covered.w, row);
        for (size_t x = 0; x < static_cast<size_t>(covered.w); ++x)
            if (row[x * 4 + 3]) across[static_cast<size_t>(covered.x - canvas.x) + x] = down[static_cast<size_t>(y - canvas.y)] = 1;
    }
    // De combien tourner l'image pour que ses bords tombent au milieu de la plus longue bande sans trait ; 0 : le trait en est
    // loin, ou passe partout. Et l'étendue du trait une fois l'image tournée
    struct Turn {
        int by = 0, from = 0, to = 0;
    };
    const auto turn = [](const std::vector<uint8_t>& used) {
        constexpr int kEdge = 2; // la bordure du raccord
        const int n = static_cast<int>(used.size());
        Turn t;
        bool near = false;
        for (int i = 0; i < std::min(n, kEdge); ++i) near = near || used[static_cast<size_t>(i)] || used[static_cast<size_t>(n - 1 - i)];
        int best = 0, end = 0, run = 0;
        for (int i = 0; near && i < 2 * n; ++i) {
            run = used[static_cast<size_t>(i % n)] ? 0 : run + 1;
            if (run > best) best = run, end = i;
        }
        if (best >= 2 * kEdge) t.by = (n - (end - best / 2 + 1) % n) % n; // ce rang devient le premier
        t.from = n;
        for (int i = 0; i < n; ++i)
            if (used[static_cast<size_t>(i)]) t.from = std::min(t.from, (i + t.by) % n), t.to = std::max(t.to, (i + t.by) % n + 1);
        return t;
    };
    const Turn tx = turn(across), ty = turn(down);
    const int dx = tx.by, dy = ty.by;
    if (dx == 0 && dy == 0) return healStroke(layer, before, coverage, source, mode, replace, keepAlpha, clip.intersected(canvas), previewCells);
    // Seul l'entourage du trait est tourné : ni la taille de l'image, ni celle de clip ne comptent
    const Rect area{canvas.x + tx.from, canvas.y + ty.from, tx.to - tx.from, ty.to - ty.from};
    const Rect window = Rect{area.x - 2, area.y - 2, area.w + 4, area.h + 4}.intersected(canvas);
    const auto turned = [&](const Plane& p) {
        Plane out;
        out.x = p.x;
        out.y = p.y;
        out.pixels.setColor(p.pixels.color());
        out.pixels.setFillValue(p.pixels.fillValue());
        copyTurned(out, p, window, canvas, dx, dy);
        return out;
    };
    Plane seen; // la couverture dans clip
    copyTurned(seen, coverage, covered, canvas, 0, 0);
    Plane healed = turned(layer);
    healStroke(healed, turned(before), turned(seen), source ? source.wrapped(canvas, dx, dy) : source, mode, replace, keepAlpha, window, previewCells);
    // Seules les tuiles que le trait touche changent : l'historique partage les autres
    for (int j = floorDiv(covered.y - layer.y, kTile); j <= floorDiv(covered.bottom() - 1 - layer.y, kTile); ++j)
        for (int i = floorDiv(covered.x - layer.x, kTile); i <= floorDiv(covered.right() - 1 - layer.x, kTile); ++i) {
            const Rect tile = Rect{layer.x + i * kTile, layer.y + j * kTile, kTile, kTile}.intersected(covered);
            if (tightBounds(coverage, tile).empty()) continue;
            for (const int left : {0, canvas.w})
                for (const int up : {0, canvas.h}) // l'étendue du trait, remise à sa place : jusqu'à quatre morceaux
                    copyTurned(layer, healed, tile.intersected(area.translated(left - dx, up - dy)), canvas, -dx, -dy);
        }
    if (previewCells <= 0) layer.pixels.pruneEmpty();
    return covered;
}

namespace {

uint64_t splitmix64(uint64_t& state)
{
    state += 0x9E3779B97F4A7C15ull;
    uint64_t z = state;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

// Table intégrale (w + 1) × (h + 1) d'un masque, et compte des cases dans une fenêtre bornée
std::vector<uint32_t> integral(int w, int h, const std::vector<uint8_t>& m)
{
    std::vector<uint32_t> s(static_cast<size_t>(w + 1) * (h + 1), 0);
    for (int y = 0; y < h; ++y) {
        uint32_t row = 0;
        for (int x = 0; x < w; ++x) {
            row += m[static_cast<size_t>(y) * w + x] ? 1 : 0;
            s[static_cast<size_t>(y + 1) * (w + 1) + x + 1] = s[static_cast<size_t>(y) * (w + 1) + x + 1] + row;
        }
    }
    return s;
}

uint32_t windowCount(const std::vector<uint32_t>& s, int gw, int gh, int x0, int y0, int x1, int y1)
{
    x0 = std::max(x0, 0);
    y0 = std::max(y0, 0);
    x1 = std::min(std::max(x1, 0), gw);
    y1 = std::min(std::max(y1, 0), gh);
    if (x1 <= x0 || y1 <= y0) return 0;
    const size_t w1 = static_cast<size_t>(gw) + 1;
    return s[y1 * w1 + x1] + s[y0 * w1 + x0] - s[y0 * w1 + x1] - s[y1 * w1 + x0];
}

bool holeBox(int w, int h, const std::vector<uint8_t>& hole, int& x0, int& y0, int& x1, int& y1)
{
    bool any = false;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (hole[static_cast<size_t>(y) * w + x]) {
                if (!any) {
                    x0 = x1 = x;
                    y0 = y1 = y;
                    any = true;
                }
                x0 = std::min(x0, x);
                y0 = std::min(y0, y);
                x1 = std::max(x1, x + 1);
                y1 = std::max(y1, y + 1);
            }
    return any;
}

// Coupe de coût minimal (programmation dynamique) : pour chaque ligne « along », la colonne « across » où passer
std::vector<int> minCut(int across, int along, const std::function<float(int, int)>& err)
{
    if (across <= 0 || along <= 0) return {};
    std::vector<float> acc(static_cast<size_t>(across) * along);
    bool allZero = true;
    for (int v = 0; v < along; ++v)
        for (int u = 0; u < across; ++u) {
            acc[static_cast<size_t>(v) * across + u] = err(u, v);
            allZero = allZero && acc[static_cast<size_t>(v) * across + u] == 0;
        }
    if (allZero) return {};
    for (int v = 1; v < along; ++v)
        for (int u = 0; u < across; ++u) {
            float m = std::numeric_limits<float>::infinity();
            for (int k = std::max(0, u - 1); k <= std::min(u + 1, across - 1); ++k) m = std::min(m, acc[static_cast<size_t>(v - 1) * across + k]);
            acc[static_cast<size_t>(v) * across + u] += m;
        }
    const auto argmin = [&](int v, int lo, int hi) {
        int best = lo;
        for (int k = lo; k <= hi; ++k)
            if (acc[static_cast<size_t>(v) * across + k] < acc[static_cast<size_t>(v) * across + best]) best = k;
        return best;
    };
    std::vector<int> cut(static_cast<size_t>(along));
    int u = argmin(along - 1, 0, across - 1);
    for (int v = along - 1; v >= 0; --v) {
        if (v + 1 < along) u = argmin(v, std::max(0, u - 1), std::min(u + 1, across - 1));
        cut[static_cast<size_t>(v)] = u;
    }
    return cut;
}

std::vector<uint8_t> dilate(int w, int h, const std::vector<uint8_t>& m, int r)
{
    std::vector<uint8_t> out(m.size(), 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            if (!m[static_cast<size_t>(y) * w + x]) continue;
            for (int dy = -r; dy <= r; ++dy)
                for (int dx = -r; dx <= r; ++dx) {
                    const int xx = x + dx, yy = y + dy;
                    if (xx >= 0 && yy >= 0 && xx < w && yy < h) out[static_cast<size_t>(yy) * w + xx] = 1;
                }
        }
    return out;
}

} // namespace

Rect samplingWindow(Rect hole, Rect canvas)
{
    hole = hole.intersected(canvas);
    if (hole.empty() || canvas.empty()) return {};
    const double w = std::max(hole.w, 50), h = std::max(hole.h, 50);
    const long long side = std::llround(4 * std::sqrt(w * h));
    const auto span = [side](long long c2, int extent, int lo, int hi, int& a0, int& a1) {
        const long long s = std::max(side, static_cast<long long>(extent));
        if (s >= hi - lo) {
            a0 = lo;
            a1 = hi;
            return;
        }
        const long long a = std::clamp((c2 - s) / 2, static_cast<long long>(lo), hi - s);
        a0 = static_cast<int>(a);
        a1 = static_cast<int>(a + s);
    };
    int x0, x1, y0, y1;
    span(static_cast<long long>(hole.x) * 2 + hole.w, hole.w, canvas.x, canvas.right(), x0, x1);
    span(static_cast<long long>(hole.y) * 2 + hole.h, hole.h, canvas.y, canvas.bottom(), y0, y1);
    return {x0, y0, x1 - x0, y1 - y0};
}

bool bestOffset(int w, int h, int ch, const std::vector<float>& img, const std::vector<uint8_t>& hole, int ring, int maxRadius, int& outDx, int& outDy)
{
    int bx0, by0, bx1, by1;
    if (!holeBox(w, h, hole, bx0, by0, bx1, by1)) return false;
    const int extent = std::max(w, h);
    maxRadius = std::min(std::max(maxRadius, 0), extent);
    if (maxRadius == 0) return false;
    ring = std::min(std::max(ring, 1), extent);
    const std::vector<uint32_t> hs = integral(w, h, hole);
    // Points de la couronne (hors du trou, à moins de ring de lui), sous-échantillonnés
    std::vector<std::pair<int, int>> pts;
    const int x0 = bx0 - ring, y0 = by0 - ring, x1 = bx1 + ring, y1 = by1 + ring;
    for (int y = std::max(y0, 0); y < std::min(y1, h); ++y)
        for (int x = std::max(x0, 0); x < std::min(x1, w); ++x) {
            if (hole[static_cast<size_t>(y) * w + x]) continue;
            if (windowCount(hs, w, h, x - ring, y - ring, x + ring + 1, y + ring + 1) > 0) pts.emplace_back(x, y);
        }
    const size_t stride = std::max<size_t>(pts.size() / 2000, 1);
    std::vector<std::pair<int, int>> sub;
    for (size_t k = 0; k < pts.size(); k += stride) sub.push_back(pts[k]);
    const auto eval = [&](int dx, int dy, float cutoff, float& out) {
        const bool inside = x0 + dx >= 0 && y0 + dy >= 0 && x1 + dx <= w && y1 + dy <= h;
        if ((dx == 0 && dy == 0) || !inside || windowCount(hs, w, h, x0 + dx, y0 + dy, x1 + dx, y1 + dy) != 0) return false;
        float e = 0;
        const float n = static_cast<float>(std::max<size_t>(sub.size(), 1));
        const float penalty = 1 + 1e-3f * (std::hypot(static_cast<float>(dx), static_cast<float>(dy)) / static_cast<float>(maxRadius));
        for (size_t i = 0; i < sub.size(); ++i) {
            const auto [x, y] = sub[i];
            const size_t a = (static_cast<size_t>(y) * w + x) * ch, b = (static_cast<size_t>(y + dy) * w + (x + dx)) * ch;
            for (int c = 0; c < ch; ++c) {
                const float d = img[a + c] - img[b + c];
                e += d * d;
            }
            if (i % 32 == 31 && std::isfinite(cutoff) && e / n * penalty >= cutoff) return false;
        }
        out = e / n * penalty;
        return true;
    };
    const int step = std::max(maxRadius / 24, 1);
    bool found = false;
    int bdx = 0, bdy = 0;
    float best = std::numeric_limits<float>::infinity();
    const auto consider = [&](int dx, int dy) {
        float e;
        if (eval(dx, dy, found ? best : std::numeric_limits<float>::infinity(), e) && (!found || e < best)) {
            found = true;
            best = e;
            bdx = dx;
            bdy = dy;
        }
    };
    for (int dy = -maxRadius; dy <= maxRadius; dy += step)
        for (int dx = -maxRadius; dx <= maxRadius; dx += step) consider(dx, dy);
    if (step > 1 && found) {
        const int cx = bdx, cy = bdy;
        for (int dy = cy - step; dy <= cy + step; ++dy)
            for (int dx = cx - step; dx <= cx + step; ++dx) consider(dx, dy);
    }
    if (!found) return false;
    outDx = bdx;
    outDy = bdy;
    return true;
}

std::vector<float> synthesize(int w, int h, int ch, const std::vector<float>& img, const std::vector<uint8_t>& hole, int block, uint64_t seed)
{
    std::vector<float> out = img;
    int bx0, by0, bx1, by1;
    if (!holeBox(w, h, hole, bx0, by0, bx1, by1)) return out;
    const int b = std::clamp(block, 4, std::max({w, h, 4}));
    const int ov = std::max(b / 3, 1);
    const std::vector<uint32_t> hs = integral(w, h, hole);
    std::vector<std::pair<int, int>> cands;
    for (int y = ov; y < h - b - ov; ++y)
        for (int x = ov; x < w - b - ov; ++x)
            if (windowCount(hs, w, h, x - ov, y - ov, x + b + ov, y + b + ov) == 0) cands.emplace_back(x, y);
    if (cands.empty()) return membraneFill(w, h, ch, img, hole);
    std::vector<uint8_t> filled(hole.size());
    for (size_t i = 0; i < hole.size(); ++i) filled[i] = !hole[i];
    uint64_t state = seed ^ 0x9E3779B97F4A7C15ull;
    for (int by = by0; by < by1; by += b)
        for (int bx = bx0; bx < bx1; bx += b) {
            if (windowCount(hs, w, h, bx, by, bx + b, by + b) == 0) continue;
            std::pair<int, int> c = cands[0];
            float bestE = std::numeric_limits<float>::infinity();
            for (int t = 0; t < 48; ++t) {
                const std::pair<int, int> cand = cands[static_cast<size_t>(splitmix64(state) % cands.size())];
                float e = 0;
                int n = 0;
                for (int y = by - ov; y < by + b + ov; ++y)
                    for (int x = bx - ov; x < bx + b + ov; ++x) {
                        if (x < 0 || y < 0 || x >= w || y >= h || !filled[static_cast<size_t>(y) * w + x]) continue;
                        const size_t a = (static_cast<size_t>(y) * w + x) * ch;
                        const size_t s = (static_cast<size_t>(y - by + cand.second) * w + (x - bx + cand.first)) * ch;
                        for (int k = 0; k < ch; ++k) {
                            const float d = out[a + k] - img[s + k];
                            e += d * d;
                        }
                        ++n;
                    }
                e = n == 0 ? 0.0f : e / static_cast<float>(n);
                if (e < bestE) {
                    bestE = e;
                    c = cand;
                }
            }
            const int x0 = std::max(bx - ov, 0), y0 = std::max(by - ov, 0);
            const int x1 = std::min(bx + b + ov, w), y1 = std::min(by + b + ov, h);
            const auto src = [&](int x, int y) { return (static_cast<size_t>(y - by + c.second) * w + (x - bx + c.first)) * ch; };
            const auto err = [&](int x, int y) {
                const size_t i = static_cast<size_t>(y) * w + x;
                if (!(hole[i] && filled[i])) return 0.0f;
                const size_t a = i * ch, s = src(x, y);
                float e = 0;
                for (int q = 0; q < ch; ++q) e += (out[a + q] - img[s + q]) * (out[a + q] - img[s + q]);
                return e;
            };
            const std::vector<int> left = minCut(std::min(bx + ov, x1) - x0, y1 - y0, [&](int u, int v) { return err(x0 + u, y0 + v); });
            const std::vector<int> top = minCut(std::min(by + ov, y1) - y0, x1 - x0, [&](int u, int v) { return err(x0 + v, y0 + u); });
            for (int y = y0; y < y1; ++y)
                for (int x = x0; x < x1; ++x) {
                    const size_t i = static_cast<size_t>(y) * w + x;
                    if (!hole[i]) continue;
                    const int u = x - x0, v = y - y0;
                    const bool keep = filled[i] && ((v < static_cast<int>(left.size()) && u < left[static_cast<size_t>(v)]) ||
                                                    (u < static_cast<int>(top.size()) && v < top[static_cast<size_t>(u)]));
                    if (!keep) {
                        const size_t a = i * ch, s = src(x, y);
                        for (int q = 0; q < ch; ++q) out[a + q] = img[s + q];
                    }
                    filled[i] = 1;
                }
        }
    return out;
}

Rect spotHeal(Plane& layer, const Plane& before, const Plane& coverage, const PixelSource& sample, SpotType type, float size,
              BlendMode mode, bool replace, bool keepAlpha, Rect canvas, bool singlePoint)
{
    const Rect bounds = tightBounds(coverage, canvas);
    if (bounds.empty()) return {};
    const Rect win = samplingWindow(bounds, canvas);
    if (win.empty()) return {};
    const int margin = std::max(win.w, win.h) / 2;
    const int w = win.w, h = win.h;
    const size_t n = static_cast<size_t>(w) * h;
    const Canvas px(layer);
    const size_t ch = px.channels();
    const int channels = static_cast<int>(ch);
    std::vector<float> img(n * ch), cov(n, 0.0f);
    px.read(sample, layer, win, img.data());
    std::vector<uint8_t> hole(n, 0);
    bool any = false;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * w + x;
            cov[i] = coverage.pixelAt(win.x + x, win.y + y).a / 255.0f;
            hole[i] = cov[i] > 0;
            any = any || hole[i];
        }
    if (!any) return {};
    // La synthèse couvre un domaine un peu plus grand que la région de Poisson : l'écart sur son bord est ce que
    // la membrane corrige
    const std::vector<uint8_t> domain = dilate(w, h, hole, 2);
    const std::vector<uint8_t> healMask = dilate(w, h, hole, 1);
    std::vector<float> filled;
    const auto contentAware = [&] {
        CompleteOptions options;
        options.cancel = detail::cancelFlag; // l'aperçu du prochain clic s'abandonne en route
        std::vector<float> c = completeContent(w, h, channels, img, domain, options);
        cancellationPoint();
        return c.empty() ? membraneFill(w, h, channels, img, domain) : c;
    };
    if (type == SpotType::ContentAware) {
        if (singlePoint) filled = repeatingPatch(w, h, channels, img, hole, bounds.translated(-win.x, -win.y));
        if (filled.empty()) filled = contentAware();
    } else if (type == SpotType::CreateTexture) {
        filled = synthesize(w, h, channels, img, domain, static_cast<int>(std::clamp(size / 4, 6.0f, 32.0f)), 0x5eed);
    } else {
        // Proximité (sans source convenable : d'après le contenu)
        const int ring = static_cast<int>(std::clamp(size / 8, 3.0f, 16.0f));
        int dx = 0, dy = 0;
        if (bestOffset(w, h, channels, img, domain, ring, margin, dx, dy)) {
            filled = img;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    const size_t i = static_cast<size_t>(y) * w + x;
                    if (!domain[i]) continue;
                    const size_t s = static_cast<size_t>(y + dy) * w + (x + dx);
                    std::copy_n(&img[s * ch], ch, &filled[i * ch]);
                }
        } else {
            filled = contentAware();
        }
    }
    // Proximité : la pièce peut déborder sur un autre fond, dont la couleur ne doit pas gagner la région (PhotoCraft #12585)
    const auto clone = type == SpotType::ProximityMatch ? seamlessCloneTrimmed : seamlessClone;
    const std::vector<float> healed = replace ? filled : clone(w, h, channels, filled, img, healMask);
    return applyCoverage(layer, before, win, healed, cov, keepAlpha, mode);
}

namespace {

// Seule la correction d'éclairage est calculée sur une grille réduite. La texture
// de la source et la couverture de la sélection restent à la résolution de l'image.
void coarsePatch(int w, int h, size_t ch, std::span<const float> src, std::span<float> dst, const std::vector<uint8_t>& mask, int step)
{
    const int cw = (w + step - 1) / step, rh = (h + step - 1) / step;
    const size_t cells = size_t(cw) * rh;
    std::vector<float> diff(cells * ch, 0);
    std::vector<int> counts(cells, 0);
    std::vector<uint8_t> hole(cells);
    parallelRows(rh, mask.size(), [&](int cy) {
        for (int y = cy * step; y < std::min((cy + 1) * step, h); ++y)
            for (int x = 0; x < w; ++x) {
                const size_t i = size_t(y) * w + x;
                if (mask[i]) continue;
                const size_t cell = size_t(cy) * cw + x / step;
                ++counts[cell];
                for (size_t c = 0; c < ch; ++c) diff[cell * ch + c] += dst[i * ch + c] - src[i * ch + c];
            }
    });
    for (size_t i = 0; i < cells; ++i) {
        hole[i] = counts[i] == 0;
        if (!hole[i])
            for (size_t c = 0; c < ch; ++c) diff[i * ch + c] /= float(counts[i]);
    }
    const auto correction = membraneFill(cw, rh, int(ch), diff, hole);
    struct Blend {
        size_t a, b;
        float t;
    };
    const auto axis = [step](int x, int length) {
        const float u = std::clamp((float(x) + .5f) / float(step) - .5f, 0.f, float(length - 1));
        return Blend{size_t(u), size_t(std::min(int(u) + 1, length - 1)), u - float(int(u))};
    };
    std::vector<Blend> columns(w);
    for (int x = 0; x < w; ++x) columns[x] = axis(x, cw);
    parallelFor(size_t(h), [&](size_t y) {
        const auto row = axis(int(y), rh);
        for (int x = 0; x < w; ++x) {
            const size_t i = y * w + x;
            if (!mask[i]) continue;
            const auto col = columns[x];
            for (size_t c = 0; c < ch; ++c) {
                const auto across = [&](size_t r) {
                    const float* p = &correction[r * cw * ch + c];
                    return p[col.a * ch] * (1 - col.t) + p[col.b * ch] * col.t;
                };
                dst[i * ch + c] = src[i * ch + c] + across(row.a) * (1 - row.t) + across(row.b) * row.t;
            }
        }
    });
}

// Raccorde src à dst dans mask, sur place ; previewCells : à peu près, sur une grille d'autant de cases au plus
void blendPatch(int w, int h, size_t ch, std::span<const float> src, std::span<float> dst, const std::vector<uint8_t>& mask, int previewCells)
{
    const size_t n = mask.size();
    const int step = previewCells > 0 ? std::clamp(int(std::ceil(std::sqrt(double(n) / previewCells))), 1, 64) : 1;
    if (step == 1) cloneInto(w, h, int(ch), src, dst, mask);
    else coarsePatch(w, h, ch, src, dst, mask, step);
}

} // namespace

Rect patchSelection(Plane& layer, const Mask& selection, Rect canvas, int dx, int dy, bool destination, bool keepAlpha, int previewCells)
{
    const Rect area = selection.bounds().intersected(canvas);
    if (area.empty() || (dx == 0 && dy == 0)) return {};
    // La pièce glissée doit rester dans la zone de travail
    if (area.translated(dx, dy).intersected(canvas) != area.translated(dx, dy)) return {};
    const int dsx = destination ? dx : 0, dsy = destination ? dy : 0;
    const int ssx = destination ? -dx : dx, ssy = destination ? -dy : dy;
    const Rect dstArea = area.translated(dsx, dsy);
    const Rect g = Rect{dstArea.x - 2, dstArea.y - 2, dstArea.w + 4, dstArea.h + 4}.intersected(canvas).intersected(canvas.translated(-ssx, -ssy));
    if (g.empty()) return {};
    const int w = g.w, h = g.h;
    const size_t n = static_cast<size_t>(w) * h;
    const Canvas px(layer);
    const size_t ch = px.channels();
    Unzeroed<float> src(n * ch), dst(n * ch), cov(n);
    std::vector<uint8_t> mask(n);
    const Plane before = layer;
    px.read(before, g, dst.data());
    px.read(before, g.translated(ssx, ssy), src.data());
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * w + x;
            const int X = g.x + x, Y = g.y + y;
            const int mx = X - dsx, my = Y - dsy;
            cov[i] = mx >= 0 && my >= 0 && mx < selection.width() && my < selection.height() ? selection.at(mx, my) / 255.0f : 0.0f;
            mask[i] = cov[i] > 0;
        }
    // Destination : la pièce posée sur un pixel transparent y reste telle quelle, alpha compris (PhotoCraft 1e0e2d6cb2)
    std::vector<size_t> bare;
    if (destination)
        for (size_t i = 0; i < n; ++i)
            if (mask[i] && dst[(i + 1) * ch - 1] <= 0 && src[(i + 1) * ch - 1] > 0) bare.push_back(i);
    blendPatch(w, h, ch, src, dst, mask, previewCells);
    for (const size_t i : bare) std::copy_n(&src[i * ch], ch, &dst[i * ch]);
    return applyCoverage(layer, before, g, dst, cov, keepAlpha, BlendMode::Normal);
}

Rect patchFromSource(Plane& layer, const Mask& selection, Rect canvas, const PixelSource& source, bool keepAlpha)
{
    const Rect area = selection.bounds().intersected(canvas);
    if (area.empty()) return {};
    const Rect g = Rect{area.x - 2, area.y - 2, area.w + 4, area.h + 4}.intersected(canvas);
    const int w = g.w, h = g.h;
    const size_t n = static_cast<size_t>(w) * h;
    const Canvas px(layer);
    const size_t ch = px.channels();
    std::vector<float> src(n * ch), dst(n * ch), cov(n);
    std::vector<uint8_t> mask(n);
    const Plane before = layer;
    px.read(before, g, dst.data());
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * w + x;
            const int X = g.x + x, Y = g.y + y;
            px.read(source, X, Y, &src[i * ch]);
            cov[i] = selection.at(X, Y) / 255.0f;
            mask[i] = cov[i] > 0;
        }
    const std::vector<float> healed = seamlessClone(w, h, static_cast<int>(ch), src, dst, mask);
    return applyCoverage(layer, before, g, healed, cov, keepAlpha, BlendMode::Normal);
}

Rect contentAwareFill(Plane& layer, const Mask& selection, Rect canvas, BlendMode mode, float opacity, bool keepAlpha, bool adapt, Rect alsoSample,
                      const Mask* unusable, bool opaque, const TurnedSources& turned)
{
    const Rect area = selection.bounds().intersected(canvas);
    if (area.empty()) return {};
    Rect win = samplingWindow(area, canvas);
    if (!alsoSample.empty()) win = win.united(alsoSample.intersected(canvas));
    const int w = win.w, h = win.h;
    const size_t n = static_cast<size_t>(w) * h;
    const Canvas px(layer);
    std::vector<float> img(n * px.channels()), cov(n);
    px.read(layer, win, img.data());
    std::vector<uint8_t> hole(n);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * w + x;
            const float s = selection.at(win.x + x, win.y + y) / 255.0f;
            hole[i] = s > 0 || (unusable && unusable->at(win.x + x, win.y + y));
            cov[i] = s * std::clamp(opacity, 0.0f, 1.0f);
        }
    const int channels = static_cast<int>(px.channels());
    std::vector<float> filled;
    if (turned.any()) { // l'image et ses copies tournées, réduites, agrandies ou retournées (PhotoCraft #2266)
        std::vector<uint8_t> source(n);
        for (size_t i = 0; i < n; ++i) source[i] = !hole[i];
        ContentFillOptions o;
        o.fit = adapt ? ColorFit::standard() : ColorFit{};
        if (turned.rotation) o.rotations = rotationLevel(RotationAdaptation::Full);
        o.scale = turned.scale;
        o.mirror = turned.mirror;
        o.alphaChannel = channels - 1;
        filled = contentFill(w, h, channels, img, hole, source, o, detail::cancelFlag);
    } else filled = fillFromContent(w, h, channels, img, hole, adapt ? ColorFit::standard() : ColorFit{}, 1, nullptr, detail::cancelFlag);
    cancellationPoint(); // le calcul arrêté en route ne rend rien d'utilisable
    if (opaque)
        for (size_t i = 0; i < n; ++i)
            if (cov[i] > 0) filled[(i + 1) * px.channels() - 1] = 1;
    const Plane before = layer;
    return applyCoverage(layer, before, win, filled, cov, keepAlpha, mode);
}

namespace {

constexpr uint64_t kMoveSeed = 0x00ca4e00;

// Ce que lit un déplacement ou une pièce autour de r : la fenêtre d'échantillonnage, à margin pixels au plus
Rect moveWindow(Rect r, Rect canvas, int margin = 512)
{
    return samplingWindow(r, canvas).intersected(Rect{r.x - margin, r.y - margin, r.w + 2 * margin, r.h + 2 * margin});
}

// Écrit data (couches du document, alpha droit) sur les pixels de mask, à la place de ceux du calque ; weight (0 à 1) : la part remplacée
Rect replacePixels(Plane& layer, Rect win, const std::vector<float>& data, const std::vector<uint8_t>& mask, bool keepAlpha,
                   const std::vector<float>* weight = nullptr)
{
    Rect changed;
    if (const std::shared_ptr<const DocumentColor> c = layer.pixels.color()) {
        const auto ch = static_cast<size_t>(c->format.channels());
        return writePixels(layer, *c, win, layer, [&](size_t i, float* p) {
            if (!mask[i] || (keepAlpha && (p[ch - 1] <= 0 || data[i * ch + ch - 1] <= 0))) return false;
            float to[5];
            std::copy_n(&data[i * ch], ch, to);
            clampPixel(c->format, to);
            if (keepAlpha) to[ch - 1] = p[ch - 1];
            if (weight && (*weight)[i] < 1) mixPixel(*c, p, to, (*weight)[i]);
            else if (to[ch - 1] > 0) std::copy_n(to, ch, p);
            else std::fill_n(p, ch, 0.0f);
            return true;
        });
    }
    for (int y = 0; y < win.h; ++y)
        for (int x = 0; x < win.w; ++x) {
            const size_t i = static_cast<size_t>(y) * win.w + x;
            if (!mask[i]) continue;
            const int X = win.x + x, Y = win.y + y;
            const Rgba8 b = layer.pixelAt(X, Y);
            // Sous le verrou, un résultat vide n'a pas de couleur à donner : le pixel reste (PhotoCraft #33323)
            if (keepAlpha && (b.a == 0 || data[i * 4 + 3] <= 0)) continue;
            const float a = keepAlpha ? b.a / 255.0f : std::clamp(data[i * 4 + 3], 0.0f, 1.0f);
            const auto at = [&](int c) { return static_cast<uint8_t>(std::lround(std::clamp(data[i * 4 + c], 0.0f, 1.0f) * a * 255)); };
            Rgba8 p{at(0), at(1), at(2), static_cast<uint8_t>(std::lround(a * 255))};
            if (weight && (*weight)[i] < 1) {
                const auto mix = [k = (*weight)[i]](uint8_t from, uint8_t to) { return static_cast<uint8_t>(std::lround(from + (to - from) * k)); };
                p = {mix(b.r, p.r), mix(b.g, p.g), mix(b.b, p.b), mix(b.a, p.a)};
            }
            if (p.r == b.r && p.g == b.g && p.b == b.b && p.a == b.a) continue;
            layer.pixels.fillRect({X - layer.x, Y - layer.y, 1, 1}, p);
            changed = changed.united({X, Y, 1, 1});
        }
    return changed;
}

// Les pixels de mask dont tout le voisinage (2r + 1)² dans la grille est marqué (le bord de la grille n'entame rien)
std::vector<uint8_t> erode(int w, int h, const std::vector<uint8_t>& mask, int r)
{
    if (r <= 0) return mask;
    const std::vector<uint32_t> s = integral(w, h, mask);
    std::vector<uint8_t> out(mask.size(), 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int x0 = std::max(x - r, 0), y0 = std::max(y - r, 0), x1 = std::min(x + r + 1, w), y1 = std::min(y + r + 1, h);
            out[static_cast<size_t>(y) * w + x] = windowCount(s, w, h, x0, y0, x1, y1) == static_cast<uint32_t>((x1 - x0) * (y1 - y0));
        }
    return out;
}

// Décalage de chaque canal du milieu posé : nul jusqu'à Couleur 5 ; au-dessus, une part de l'écart de luminosité entre
// les deux entourages (moyennes de la couronne ring). Un écart de teinte laisse le milieu tel quel.
std::array<float, 4> middleShift(size_t ch, const std::vector<float>& from, const std::vector<float>& to, const std::vector<uint8_t>& ring, int color)
{
    std::array<double, 4> d{};
    size_t n = 0;
    for (size_t i = 0; i < ring.size(); ++i) {
        if (!ring[i]) continue;
        for (size_t c = 0; c + 1 < ch; ++c) d[c] += to[i * ch + c] - from[i * ch + c];
        ++n;
    }
    if (color <= 5 || n == 0) return {};
    for (double& v : d) v /= static_cast<double>(n);
    const auto [lo, hi] = std::minmax_element(d.begin(), d.begin() + static_cast<std::ptrdiff_t>(ch - 1));
    if (*hi - *lo > 8.0 / 255) return {};
    const double weight = std::min(color - 5, 5) / 5.0;
    std::array<float, 4> shift{};
    for (size_t c = 0; c + 1 < ch; ++c) shift[c] = static_cast<float>(d[c] * weight);
    return shift;
}

} // namespace

Rect patchFromContent(Plane& layer, const Mask& selection, Rect canvas, int color, bool keepAlpha, const PixelSource& sample)
{
    const Rect area = selection.bounds().intersected(canvas);
    if (area.empty()) return {};
    const Rect win = moveWindow(area, canvas);
    const size_t n = static_cast<size_t>(win.w) * win.h;
    const Canvas px(layer);
    std::vector<float> img(n * px.channels());
    px.read(sample, layer, win, img.data());
    std::vector<uint8_t> hole(n);
    for (int y = 0; y < win.h; ++y)
        for (int x = 0; x < win.w; ++x) {
            const size_t i = static_cast<size_t>(y) * win.w + x;
            hole[i] = selection.at(win.x + x, win.y + y) > 0;
        }
    return replacePixels(layer, win, fillFromContent(win.w, win.h, static_cast<int>(px.channels()), img, hole, ColorFit::amount(color), kMoveSeed), hole, keepAlpha);
}

int contentMoveBand(int structure, int side)
{
    const float s = static_cast<float>(side);
    const float w = structure <= 1 ? std::max(s * 0.3f, 12.0f) : structure == 2 ? std::max(s * 0.18f, 9.0f) : 6.0f;
    return std::min(static_cast<int>(std::lround(w)), 128);
}

namespace {

// Ce qu'un déplacement fait, vérifié avant tout calcul (PhotoCraft : Plan)
struct MovePlan {
    Rect area;                       // la zone sélectionnée (d'où vient le contenu)
    Rect dest;                       // où tombe le contenu, sur l'image
    std::optional<Homography> map;   // Transformer en cas de dépôt : où tombe un point de la zone ; sinon un décalage
    std::optional<Homography> inv;   // l'inverse : d'où vient un point de l'arrivée
};

Homography shiftBy(double x, double y)
{
    Homography h;
    h.m = {1, 0, x, 0, 1, y, 0, 0, 1};
    return h;
}

// Échelle (%) et rotation (degrés) de Transformer en cas de dépôt : la transformation d'un point de la zone, autour du
// centre de son rectangle puis décalée ; rien quand le contenu reste tel quel (PhotoCraft : placement)
ContentMoveCheck movePlacement(const ContentMove& m, Rect area, std::optional<Homography>& map)
{
    map.reset();
    // 1 % à 10 000 % dans un sens ou dans l'autre (négatif : symétrie) : au-delà, le contenu disparaît ou déborde
    // toute sélection que le déplacement peut prendre
    const auto valid = [](double v) { return std::isfinite(v) && std::fabs(v) >= 1 && std::fabs(v) <= 10000; };
    if (!valid(m.scaleX) || !valid(m.scaleY)) return ContentMoveCheck::BadScale;
    if (!std::isfinite(m.rotate) || std::fabs(m.rotate) > 36000) return ContentMoveCheck::BadRotate;
    const double sx = m.scaleX / 100, sy = m.scaleY / 100;
    double deg = std::fmod(m.rotate, 360.0);
    if (deg < 0) deg += 360;
    if (sx == 1 && sy == 1 && deg == 0) return ContentMoveCheck::Ok;
    const double cx = (area.x + area.right()) / 2.0, cy = (area.y + area.bottom()) / 2.0;
    const double a = deg * std::numbers::pi / 180, sa = std::sin(a), ca = std::cos(a);
    Homography rot, scale;
    rot.m = {ca, -sa, 0, sa, ca, 0, 0, 0, 1};
    scale.m = {sx, 0, 0, 0, sy, 0, 0, 0, 1};
    map = shiftBy(cx + m.dx, cy + m.dy) * rot * scale * shiftBy(-cx, -cy);
    return ContentMoveCheck::Ok;
}

// Les pixels entiers que couvre r passé par h ; arrondis vers l'intérieur d'un cheveu, pour qu'une échelle exacte
// n'ajoute pas un pixel
Rect mappedPixelBounds(const Homography& h, Rect r)
{
    double x0 = std::numeric_limits<double>::infinity(), y0 = x0, x1 = -x0, y1 = -x0;
    for (const auto& [px, py] : {std::pair{r.x, r.y}, std::pair{r.right(), r.y}, std::pair{r.right(), r.bottom()}, std::pair{r.x, r.bottom()}}) {
        const auto [x, y] = h.apply(px, py);
        x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
    }
    if (!(std::isfinite(x0) && std::isfinite(y0) && std::isfinite(x1) && std::isfinite(y1))) return {};
    const auto clamp = [](double v) { return static_cast<int>(std::clamp(v, -1e8, 1e8)); };
    const int X0 = clamp(std::floor(x0 + 1e-6)), Y0 = clamp(std::floor(y0 + 1e-6)), X1 = clamp(std::ceil(x1 - 1e-6)), Y1 = clamp(std::ceil(y1 - 1e-6));
    return X1 > X0 && Y1 > Y0 ? Rect{X0, Y0, X1 - X0, Y1 - Y0} : Rect{};
}

uint64_t pixelCount(Rect r)
{
    return r.empty() ? 0 : static_cast<uint64_t>(r.w) * static_cast<uint64_t>(r.h);
}

// Le pixel de la zone d'où vient (x, y) après la transformation inv (arrivée → départ, au plus proche), s'il y en a un
std::optional<std::pair<int, int>> sourcePixel(const Homography& inv, Rect area, int x, int y)
{
    const auto [sx, sy] = inv.apply(x + 0.5, y + 0.5);
    const double fx = std::floor(sx), fy = std::floor(sy);
    if (!(fx >= area.x && fx < area.right() && fy >= area.y && fy < area.bottom())) return std::nullopt;
    return std::pair{static_cast<int>(fx), static_cast<int>(fy)};
}

// Le pixel (x, y) de l'arrivée reçoit-il du contenu sélectionné ?
bool landsAt(const MovePlan& plan, const Mask& sel, const ContentMove& m, int x, int y)
{
    if (!plan.inv) {
        const int sx = x - m.dx, sy = y - m.dy;
        return plan.area.contains(sx, sy) && sel.at(sx, sy) > 0;
    }
    const auto s = sourcePixel(*plan.inv, plan.area, x, y);
    return s && sel.at(s->first, s->second) > 0;
}

ContentMoveCheck planMove(const Mask& sel, Rect canvas, const ContentMove& m, MovePlan& plan)
{
    plan = {};
    plan.area = sel.bounds().intersected(canvas);
    if (plan.area.empty()) return ContentMoveCheck::Empty;
    if (pixelCount(plan.area) > kContentMovePixels) return ContentMoveCheck::TooLarge;
    if (const ContentMoveCheck c = movePlacement(m, plan.area, plan.map); c != ContentMoveCheck::Ok) return c;
    if (!plan.map && m.dx == 0 && m.dy == 0) return ContentMoveCheck::NoMove;
    if (!plan.map) {
        // Un simple déplacement peut dépasser du bord, comme un transformé : ce qui tombe dehors est perdu
        plan.dest = plan.area.translated(m.dx, m.dy).intersected(canvas);
    } else {
        const Rect landed = mappedPixelBounds(*plan.map, plan.area);
        if (pixelCount(landed) > kContentMovePixels) return ContentMoveCheck::TransformTooLarge;
        plan.dest = landed.intersected(canvas);
        plan.inv = plan.map->inverted();
        if (!plan.inv) return ContentMoveCheck::BadScale; // la transformation écrase la sélection
    }
    if (plan.dest.empty()) return ContentMoveCheck::OffCanvas;
    // Un pixel sélectionné au moins doit tomber sur l'image : une sélection ronde poussée vers un coin peut n'y laisser
    // que le coin de son rectangle, et une forte réduction ne toucher aucun centre de pixel
    for (int y = plan.dest.y; y < plan.dest.bottom(); ++y)
        for (int x = plan.dest.x; x < plan.dest.right(); ++x)
            if (landsAt(plan, sel, m, x, y)) return ContentMoveCheck::Ok;
    return ContentMoveCheck::OffCanvas;
}

// src (rect, ch couches) rééchantillonné en bilinéaire (bords prolongés) par inv (arrivée → départ) sur rect : le
// contenu tel qu'il tombe. alpha >= 0 : les couleurs sont pondérées par l'alpha pendant le mélange, puis divisées par
// l'alpha mélangé, pour qu'un pixel à demi transparent ne prenne rien des couleurs cachées de ses voisins transparents
std::vector<float> resampleContent(const std::vector<float>& src, Rect from, size_t ch, const Homography& inv, Rect rect, int alpha = -1)
{
    std::vector<float> out(static_cast<size_t>(rect.w) * rect.h * ch, 0.0f);
    if (from.empty() || ch == 0) return out;
    const std::vector<float>* data = &src;
    std::vector<float> weighted;
    if (alpha >= 0) {
        weighted = src;
        for (size_t i = 0; i < weighted.size(); i += ch)
            for (size_t c = 0; c < ch; ++c)
                if (c != static_cast<size_t>(alpha)) weighted[i + c] *= src[i + static_cast<size_t>(alpha)];
        data = &weighted;
    }
    const int sw = from.w, sh = from.h;
    const auto px = [&](int x, int y, size_t c) { return (*data)[(static_cast<size_t>(y) * sw + x) * ch + c]; };
    for (int row = 0; row < rect.h; ++row)
        for (int col = 0; col < rect.w; ++col) {
            const auto [sx, sy] = inv.apply(rect.x + col + 0.5, rect.y + row + 0.5);
            if (!std::isfinite(sx) || !std::isfinite(sy)) continue;
            const double fx = std::clamp(sx - 0.5 - from.x, 0.0, static_cast<double>(sw - 1));
            const double fy = std::clamp(sy - 0.5 - from.y, 0.0, static_cast<double>(sh - 1));
            const int x0 = static_cast<int>(std::floor(fx)), y0 = static_cast<int>(std::floor(fy));
            const int x1 = std::min(x0 + 1, sw - 1), y1 = std::min(y0 + 1, sh - 1);
            const auto tx = static_cast<float>(fx - x0), ty = static_cast<float>(fy - y0);
            float* d = &out[(static_cast<size_t>(row) * rect.w + col) * ch];
            for (size_t c = 0; c < ch; ++c) {
                const float top = px(x0, y0, c) * (1 - tx) + px(x1, y0, c) * tx;
                const float bottom = px(x0, y1, c) * (1 - tx) + px(x1, y1, c) * tx;
                d[c] = top * (1 - ty) + bottom * ty;
            }
            if (alpha >= 0) {
                const float k = d[alpha];
                for (size_t c = 0; c < ch; ++c)
                    if (c != static_cast<size_t>(alpha)) d[c] = k > 0 ? d[c] / k : 0.0f;
            }
        }
    return out;
}

// Les pixels transparents d'un calque et le Déplacement basé sur le contenu (PhotoCraft #33098). px : ch couches, l'alpha en dernier
bool visibleAt(const std::vector<float>& px, size_t ch, size_t i)
{
    const float a = px[(i + 1) * ch - 1];
    return a > 0 && std::isfinite(a);
}

// Combien de pixels marks marque, et combien d'entre eux sont transparents
std::pair<size_t, size_t> countClear(const std::vector<float>& px, size_t ch, const std::vector<uint8_t>& marks)
{
    size_t all = 0, clear = 0;
    for (size_t i = 0; i < marks.size(); ++i)
        if (marks[i]) ++all, clear += !visibleAt(px, ch, i);
    return {all, clear};
}

// La couronne de r pixels juste autour de shape
std::vector<uint8_t> outerRing(int w, int h, const std::vector<uint8_t>& shape, int r)
{
    std::vector<uint8_t> out(shape.size());
    for (size_t i = 0; i < out.size(); ++i) out[i] = !shape[i];
    const std::vector<uint8_t> away = erode(w, h, out, r);
    for (size_t i = 0; i < out.size(); ++i) out[i] = !shape[i] && !away[i];
    return out;
}

// La forme tient-elle dans les pixels visibles du calque : un huitième d'elle au plus et moins des trois quarts des pixels qui
// l'entourent sont transparents ? Plus loin du bord, ou autour d'un objet seul, un remplissage opaque ajouterait ce qui n'y était pas
bool withinLayer(int w, int h, const std::vector<float>& px, size_t ch, const std::vector<uint8_t>& shape)
{
    const auto [inside, insideClear] = countClear(px, ch, shape);
    const auto [around, aroundClear] = countClear(px, ch, outerRing(w, h, shape, 1));
    return insideClear * 8 <= inside && aroundClear * 4 < around * 3;
}

// Retire de source, les pixels à recopier dans hole, ceux qui sont transparents : recopiés, ils trouent le remplissage et tirent
// les autres vers la couleur cachée sous eux. Faux s'il n'y en avait aucun
bool skipTransparent(const std::vector<float>& px, size_t ch, const std::vector<uint8_t>& hole, std::vector<uint8_t>& source)
{
    bool clear = false;
    for (size_t i = 0; i < hole.size(); ++i) clear = clear || (source[i] && !hole[i] && !visibleAt(px, ch, i));
    if (clear)
        for (size_t i = 0; i < source.size(); ++i) source[i] = source[i] && visibleAt(px, ch, i);
    return clear;
}

} // namespace

ContentMoveCheck checkContentMove(const Mask& selection, Rect canvas, const ContentMove& move)
{
    MovePlan plan;
    return planMove(selection, canvas, move, plan);
}

Rect contentAwareMove(Plane& layer, const Mask& selection, Rect canvas, const ContentMove& move, bool keepAlpha,
                      const PixelSource& sample, const std::atomic<bool>* cancel)
{
    const auto stopped = [&] { return cancel && cancel->load(std::memory_order_relaxed); };
    if (stopped()) return {};
    MovePlan plan;
    if (planMove(selection, canvas, move, plan) != ContentMoveCheck::Ok) return {};
    const Rect area = plan.area;
    const auto chosen = [&](int x, int y) { return area.contains(x, y) && selection.at(x, y) > 0; };
    const auto landed = [&](int x, int y) { return landsAt(plan, selection, move, x, y); };
    const Plane before = layer;
    Plane work = layer;
    const auto finish = [&](Rect damage) {
        if (stopped()) return Rect{};
        layer.pixels = std::move(work.pixels);
        return damage;
    };
    const Canvas px(layer);
    const size_t ch = px.channels(), alpha = ch - 1;
    const PixelSource from = sample ? sample : PixelSource::of(before);
    const auto read = [&](int x, int y, float* o) {
        if (canvas.contains(x, y)) px.read(from, x, y, o);
        else std::fill_n(o, ch, 0.0f);
    };
    const std::shared_ptr<const DocumentColor> exact = layer.pixels.color();
    const float top = exact && exact->format.sample == SampleType::F32 ? std::numeric_limits<float>::max() : 1.0f;
    // Transparence verrouillée : seules les couleurs servent. Là où l'on puise dans du vide, elles se mêlent selon leur
    // alpha, sans quoi celle que cache le vide assombrirait l'objet (PhotoCraft #33323)
    const auto fill = [&](int w, int h, const std::vector<float>& img, const std::vector<uint8_t>& hole, ColorFit fit, const std::vector<uint8_t>& allowed, bool skips) {
        bool mixes = false;
        for (size_t i = 0; keepAlpha && !mixes && i < hole.size(); ++i) mixes = allowed[i] && !hole[i] && img[i * ch + alpha] <= 0;
        if (!mixes) return fillFromContent(w, h, static_cast<int>(ch), img, hole, fit, kMoveSeed, &allowed, cancel, skips ? static_cast<int>(alpha) : -1);
        std::vector<float> weighted = img;
        for (size_t i = 0; i < hole.size(); ++i)
            for (size_t c = 0; c < alpha; ++c) weighted[i * ch + c] *= img[i * ch + alpha];
        std::vector<float> out = fillFromContent(w, h, static_cast<int>(ch), weighted, hole, ColorFit{}, kMoveSeed, &allowed, cancel);
        for (size_t i = 0; i * ch < out.size(); ++i)
            if (const float a = out[i * ch + alpha]; a > 0)
                for (size_t c = 0; c < alpha; ++c) out[i * ch + c] /= a;
        return out;
    };
    Rect changed;
    // L'ancienne place, jugée avant que le contenu y retombe en partie
    const Rect leaving = Rect{area.x - 1, area.y - 1, area.w + 2, area.h + 2}.intersected(canvas);
    bool opaqueHole = false;
    if (!move.extend) {
        const size_t n = static_cast<size_t>(leaving.w) * leaving.h;
        std::vector<float> was(n * ch);
        std::vector<uint8_t> shape(n);
        for (int y = 0; y < leaving.h; ++y) {
            if (stopped()) return {};
            for (int x = 0; x < leaving.w; ++x) {
                const size_t i = static_cast<size_t>(y) * leaving.w + x;
                read(leaving.x + x, leaving.y + y, &was[i * ch]);
                shape[i] = chosen(leaving.x + x, leaving.y + y);
            }
        }
        opaqueHole = withinLayer(leaving.w, leaving.h, was, ch, shape);
    }
    // Le contenu à sa nouvelle place : son milieu est recopié, la bande du bord refaite d'après l'entourage et ce
    // milieu, sans jamais puiser dans l'ancienne place
    {
        const Rect win = moveWindow(plan.dest, canvas, move.margin);
        const int w = win.w, h = win.h;
        const size_t n = static_cast<size_t>(w) * h;
        std::vector<float> content(n * ch), img(n * ch), bandColour;
        if (plan.inv) {
            // Transformé : seuls le contenu et une couronne autour (la référence des couleurs) comptent ; la source
            // est lue un peu au-delà de la zone, puis rééchantillonnée
            const Rect margin{area.x - move.margin, area.y - move.margin, area.w + 2 * move.margin, area.h + 2 * move.margin};
            const Rect around{plan.dest.x - 8, plan.dest.y - 8, plan.dest.w + 16, plan.dest.h + 16};
            Rect src = mappedPixelBounds(*plan.inv, around).intersected(margin).intersected(canvas);
            if (src.empty()) src = area;
            std::vector<float> source(static_cast<size_t>(src.w) * src.h * ch);
            for (int y = 0; y < src.h; ++y) {
                if (stopped()) return {};
                for (int x = 0; x < src.w; ++x) read(src.x + x, src.y + y, &source[(static_cast<size_t>(y) * src.w + x) * ch]);
            }
            if (stopped()) return {};
            content = resampleContent(source, src, ch, *plan.inv, win, keepAlpha ? static_cast<int>(alpha) : -1);
            // La couleur de la bande du bord est mélangée selon l'alpha : les voisins transparents n'y mettent rien
            if (move.structure >= 3) bandColour = resampleContent(source, src, ch, *plan.inv, win, static_cast<int>(alpha));
        }
        std::vector<uint8_t> moved(n), allowed(n);
        int bx0 = w, by0 = h, bx1 = 0, by1 = 0;
        for (int y = 0; y < h; ++y) {
            if (stopped()) return {};
            for (int x = 0; x < w; ++x) {
                const size_t i = static_cast<size_t>(y) * w + x;
                const int X = win.x + x, Y = win.y + y;
                read(X, Y, &img[i * ch]);
                if (!plan.inv) read(X - move.dx, Y - move.dy, &content[i * ch]);
                allowed[i] = !chosen(X, Y);
                if (!(moved[i] = landed(X, Y))) continue;
                bx0 = std::min(bx0, x), by0 = std::min(by0, y), bx1 = std::max(bx1, x + 1), by1 = std::max(by1, y + 1);
            }
        }
        if (stopped()) return {};
        const std::vector<float>& kept = bandColour.empty() ? content : bandColour;
        const int bandWidth = contentMoveBand(move.structure, std::min(bx1 - bx0, by1 - by0));
        const std::vector<uint8_t> core = erode(w, h, moved, bandWidth);
        const std::array<float, 4> shift = middleShift(ch, content, img, outerRing(w, h, moved, 6), move.color);
        // La bande ne recopie que des pixels visibles là où le calque continue sur les 7 pixels d'une pièce ; plus près de son
        // bord, il resterait trop peu à comparer. Un contenu en partie vide se mêle encore à tout, pour que la bande n'encadre
        // pas le vide
        const auto opaqueBand = [&] {
            const auto [all, clear] = countClear(content, ch, moved);
            if (clear * 8 > all) return false;
            std::vector<uint8_t> around = outerRing(w, h, moved, 7);
            for (size_t i = 0; i < n; ++i) around[i] = around[i] && allowed[i];
            return countClear(img, ch, around).second == 0;
        }();
        std::vector<uint8_t> band(n);
        bool any = false;
        for (size_t i = 0; i < n; ++i) {
            band[i] = moved[i] && !core[i];
            any = any || band[i];
            if (!core[i]) continue;
            for (size_t c = 0; c < alpha; ++c) img[i * ch + c] = std::clamp(content[i * ch + c] + shift[c], 0.0f, top);
            img[i * ch + alpha] = content[i * ch + alpha];
        }
        if (any) {
            const bool skips = opaqueBand && skipTransparent(img, ch, band, allowed);
            const std::vector<float> filled = fill(w, h, img, band, ColorFit::amount(move.color), allowed, skips);
            if (filled.empty() || stopped()) return {};
            // Structure 3 et plus : la bande garde une part du contenu, 8 % par pixel de profondeur
            std::vector<int> depth(n, 0);
            if (move.structure >= 3)
                for (int d = 1; d <= bandWidth; ++d) {
                    const std::vector<uint8_t> e = erode(w, h, moved, d);
                    for (size_t i = 0; i < n; ++i)
                        if (e[i]) depth[i] = d;
                }
            for (size_t i = 0; i < n; ++i) {
                if (!band[i]) continue;
                const float share = std::min(0.08f * static_cast<float>(depth[i]), 1.0f) * std::clamp(content[i * ch + alpha], 0.0f, 1.0f);
                for (size_t c = 0; c < alpha; ++c) {
                    const float f = filled[i * ch + c];
                    img[i * ch + c] = std::clamp(f + share * (kept[i * ch + c] + shift[c] - f), 0.0f, top);
                }
                img[i * ch + alpha] = filled[i * ch + alpha];
            }
        }
        if (stopped()) return {};
        changed = replacePixels(work, win, img, moved, keepAlpha);
    }
    if (move.extend) return finish(changed);
    if (stopped()) return {};
    // L'ancienne place, là où le contenu n'est pas retombé : remplie sans puiser dans le contenu posé
    const Rect win = moveWindow(area, canvas, move.margin);
    const size_t n = static_cast<size_t>(win.w) * win.h;
    std::vector<float> img(n * ch), posed(n * ch);
    px.read(work, win, posed.data());
    std::vector<uint8_t> hole(n), allowed(n);
    bool any = false;
    for (int y = 0; y < win.h; ++y) {
        if (stopped()) return {};
        for (int x = 0; x < win.w; ++x) {
            const size_t i = static_cast<size_t>(y) * win.w + x;
            const int X = win.x + x, Y = win.y + y;
            const bool on = landed(X, Y);
            if (on) std::copy_n(&posed[i * ch], ch, &img[i * ch]);
            else read(X, Y, &img[i * ch]);
            hole[i] = chosen(X, Y) && !on;
            allowed[i] = !on;
            any = any || hole[i];
        }
    }
    if (!any) return finish(changed);
    const bool skips = opaqueHole && skipTransparent(img, ch, hole, allowed);
    const auto filled = fill(win.w, win.h, img, hole, ColorFit::standard(), allowed, skips);
    if (filled.empty() || stopped()) return {};
    return finish(changed.united(replacePixels(work, win, filled, hole, keepAlpha)));
}

namespace {

// Points voisins du centre d'un pixel du modèle réduit, dans le document.
struct MoveAxis {
    int a, b;
    float t;
};

MoveAxis moveAxis(int p, int extent, double scale)
{
    const double u = std::clamp((p + .5) / scale - .5, 0., double(extent - 1));
    return {int(u), std::min(int(u) + 1, extent - 1), float(u - int(u))};
}

Mask reducedMoveSelection(const Mask& selection, Rect area, Rect small, double scale)
{
    // Ne visiter que les tuiles de la sélection, même si la destination est très éloignée.
    Mask result(small.w, small.h);
    const int top = int(area.y * scale), left = int(area.x * scale);
    const int bottom = std::min(small.h, int(std::ceil(area.bottom() * scale)));
    const int right = std::min(small.w, int(std::ceil(area.right() * scale)));
    for (int ty = top / kTile; ty * kTile < bottom; ++ty) {
        for (int tx = left / kTile; tx * kTile < right; ++tx) {
            auto tile = std::make_shared<MaskTile>();
            for (int y = std::max(top, ty * kTile); y < std::min(bottom, (ty + 1) * kTile); ++y) {
                const auto row = moveAxis(y, selection.height(), scale);
                for (int x = std::max(left, tx * kTile); x < std::min(right, (tx + 1) * kTile); ++x) {
                    const auto col = moveAxis(x, selection.width(), scale);
                    const auto across = [&](int r) { return selection.at(col.a, r) * (1 - col.t) + selection.at(col.b, r) * col.t; };
                    tile->v[size_t(y % kTile) * kTile + x % kTile] = uint8_t(std::lround(across(row.a) * (1 - row.t) + across(row.b) * row.t));
                }
            }
            result.setTile(tx, ty, std::move(tile));
        }
    }
    result.normalize();
    return result;
}

} // namespace

Rect previewContentMove(Plane& layer, const Mask& selection, Rect canvas, const ContentMove& move, bool keepAlpha,
                        const PixelSource& sample, const std::atomic<bool>* cancel, uint64_t maxPixels)
{
    const auto stopped = [&] { return cancel && cancel->load(std::memory_order_relaxed); };
    MovePlan full;
    if (stopped() || !maxPixels || canvas.x || canvas.y || planMove(selection, canvas, move, full) != ContentMoveCheck::Ok) return {};
    const auto pixels = std::max(pixelCount(full.area), pixelCount(full.dest));
    if (pixels <= maxPixels) return {};
    // Au voisinage du seuil, réduire trop peu coûte parfois davantage que la
    // commande complète. Garder la première passe sous le budget mesuré.
    constexpr uint64_t draftPixels = 160 * 160;
    const double f = std::sqrt(double(std::min(maxPixels, draftPixels)) / double(pixels));
    const Rect small{0, 0, std::max(1, int(std::ceil(canvas.w * f))), std::max(1, int(std::ceil(canvas.h * f)))};
    const Mask sel = reducedMoveSelection(selection, full.area, small, f);
    ContentMove reduced = move;
    reduced.margin = 48;
    reduced.dx = int(std::lround(move.dx * f));
    reduced.dy = int(std::lround(move.dy * f));
    MovePlan plan;
    if (stopped() || planMove(sel, small, reduced, plan) != ContentMoveCheck::Ok) return {};
    const Canvas px(layer);
    const size_t ch = px.channels();
    const PixelSource source = sample ? sample : PixelSource::of(layer);
    Plane mini;
    if (layer.pixels.color()) mini.pixels.setColor(layer.pixels.color());
    // Les deux fenêtres restent indépendantes. Ne pas allouer le rectangle qui les relie.
    const auto window = [&](Rect r) { return Rect{r.x - 50, r.y - 50, r.w + 100, r.h + 100}.intersected(small); };
    for (const Rect r : {window(plan.area), window(plan.dest)}) {
        if (pixelCount(r) > kContentMovePixels) return {};
        std::vector<uint8_t> all(r.w, 1);
        std::vector<float> line(size_t(r.w) * ch);
        for (int y = r.y; y < r.bottom(); ++y) {
            if (stopped()) return {};
            const auto v = moveAxis(y, canvas.h, f);
            for (int x = r.x; x < r.right(); ++x) {
                const auto u = moveAxis(x, canvas.w, f);
                float* p = &line[size_t(x - r.x) * ch];
                std::fill_n(p, ch, 0.f);
                const auto add = [&](int sx, int sy, float weight) {
                    float color[5];
                    px.read(source, sx, sy, color);
                    const float alpha = color[ch - 1] * weight;
                    for (size_t c = 0; c + 1 < ch; ++c) p[c] += alpha * color[c];
                    p[ch - 1] += alpha;
                };
                add(u.a, v.a, (1 - u.t) * (1 - v.t));
                add(u.b, v.a, u.t * (1 - v.t));
                add(u.a, v.b, (1 - u.t) * v.t);
                add(u.b, v.b, u.t * v.t);
                if (p[ch - 1] > 0)
                    for (size_t c = 0; c + 1 < ch; ++c) p[c] /= p[ch - 1];
            }
            replacePixels(mini, {r.x, y, r.w, 1}, line, all, false);
        }
    }
    if (contentAwareMove(mini, sel, small, reduced, false, {}, cancel).empty() || stopped()) return {};

    // Revenir aux coordonnées exactes du document, y compris si l'arrondi du
    // décalage sur la grille réduite a déplacé le centre de la transformation.
    Homography shrink;
    shrink.m[0] = shrink.m[4] = f;
    const auto placed = plan.map.value_or(shiftBy(reduced.dx, reduced.dy)) * shrink * full.inv.value_or(shiftBy(-move.dx, -move.dy));
    Plane result = layer;
    Rect changed;
    const auto restore = [&](Rect bounds, Rect sampled, const Homography& map, bool destination) {
        std::vector<float> data(size_t(sampled.w) * sampled.h * ch);
        px.read(mini, sampled, data.data());
        for (int y = bounds.y; y < bounds.bottom(); y += 32) {
            if (stopped()) return;
            const Rect band{bounds.x, y, bounds.w, std::min(32, bounds.bottom() - y)};
            const auto values = resampleContent(data, sampled, ch, map, band);
            std::vector<uint8_t> mask(size_t(band.w) * band.h);
            for (int yy = band.y; yy < band.bottom(); ++yy)
                for (int x = band.x; x < band.right(); ++x) {
                    const bool landed = landsAt(full, selection, move, x, yy);
                    mask[size_t(yy - band.y) * band.w + x - band.x] = destination ? landed : !landed && selection.at(x, yy);
                }
            changed = changed.united(replacePixels(result, band, values, mask, keepAlpha));
        }
    };
    restore(full.dest, window(plan.dest), placed, true);
    if (!move.extend && !stopped()) restore(full.area, window(plan.area), shrink, false);
    if (stopped()) return {};
    layer.pixels = std::move(result.pixels);
    return changed;
}

Mask contentMoveSelection(const Mask& selection, Rect canvas, const ContentMove& move)
{
    MovePlan plan;
    if (planMove(selection, canvas, move, plan) != ContentMoveCheck::Ok || canvas.x != 0 || canvas.y != 0) return {};
    const int W = canvas.w, H = canvas.h;
    std::vector<uint8_t> m(static_cast<size_t>(W) * H, 0);
    if (!plan.map) {
        for (int y = plan.dest.y; y < plan.dest.bottom(); ++y)
            for (int x = plan.dest.x; x < plan.dest.right(); ++x)
                if (plan.area.contains(x - move.dx, y - move.dy)) m[static_cast<size_t>(y) * W + x] = selection.at(x - move.dx, y - move.dy);
    } else {
        // Transformée comme par Sélection › Transformer la sélection (bilinéaire), puis gardée là seulement où le
        // contenu est tombé : dans le rectangle d'arrivée, et sur les pixels que couvre la zone transformée
        const Mask warped = projectedMask(selection, *plan.map, Resample::Bilinear, W, H);
        if (warped.width() != W || warped.height() != H) return {};
        std::vector<uint8_t> row(static_cast<size_t>(plan.dest.w));
        for (int y = plan.dest.y; y < plan.dest.bottom(); ++y) {
            warped.readRow(y, plan.dest.x, plan.dest.w, row.data());
            for (int x = plan.dest.x; x < plan.dest.right(); ++x)
                if (sourcePixel(*plan.inv, plan.area, x, y)) m[static_cast<size_t>(y) * W + x] = row[static_cast<size_t>(x - plan.dest.x)];
        }
    }
    Mask out = Mask::fromBytes(W, H, m.data(), W);
    return out.empty() ? Mask() : out;
}

namespace {
// La zone que remplissent les traits, dans une fenêtre qui laisse de quoi échantillonner autour
struct Removal {
    Rect win;
    std::vector<uint8_t> hole;
    std::vector<float> weight; // couverture de la sélection
    bool any = false, rest = false; // des pixels à remplir ; d'autres autour
};

Removal removalOf(const std::vector<RemoveArea>& strokes, const Mask& selection, Rect canvas)
{
    Removal out;
    Rect bounds;
    for (const RemoveArea& s : strokes)
        if (!s.subtract) bounds = bounds.united(tightBounds(s.mask, canvas));
    if (bounds.empty()) return out;
    const int ext = std::max(bounds.w, bounds.h);
    const int margin = std::clamp(ext * 3 / 4, 32, 512);
    const Rect win = out.win = Rect{bounds.x - margin, bounds.y - margin, bounds.w + 2 * margin, bounds.h + 2 * margin}.intersected(canvas);
    const int w = win.w, h = win.h;
    const size_t n = static_cast<size_t>(w) * h;
    std::vector<uint8_t>& hole = out.hole;
    hole.assign(n, 0);
    const auto stamp = [&](bool subtract, uint8_t value) {
        for (const RemoveArea& s : strokes) {
            if (s.subtract != subtract) continue;
            const Rect r = tightBounds(s.mask, canvas).intersected(win);
            for (int y = r.y; y < r.bottom(); ++y)
                for (int x = r.x; x < r.right(); ++x)
                    if (s.mask.pixelAt(x, y).a > 0) hole[static_cast<size_t>(y - win.y) * w + (x - win.x)] = value;
        }
    };
    stamp(false, 1);
    // Ce qu'un trait refermé entoure part aussi : les pixels que le bord de la fenêtre n'atteint pas
    {
        std::vector<uint8_t> reached(n, 0);
        std::vector<size_t> stack;
        const auto push = [&](int x, int y) {
            const size_t i = static_cast<size_t>(y) * w + x;
            if (!hole[i] && !reached[i]) {
                reached[i] = 1;
                stack.push_back(i);
            }
        };
        for (int x = 0; x < w; ++x) push(x, 0), push(x, h - 1);
        for (int y = 0; y < h; ++y) push(0, y), push(w - 1, y);
        while (!stack.empty()) {
            const size_t i = stack.back();
            stack.pop_back();
            const int x = static_cast<int>(i % w), y = static_cast<int>(i / w);
            if (x > 0) push(x - 1, y);
            if (x + 1 < w) push(x + 1, y);
            if (y > 0) push(x, y - 1);
            if (y + 1 < h) push(x, y + 1);
        }
        for (size_t i = 0; i < n; ++i)
            if (!reached[i]) hole[i] = 1;
    }
    // La pointe seule, bord adouci compris : rien ne change au-delà (PhotoCraft #9987)
    stamp(true, 0); // les traits soustraits
    out.weight.assign(n, 1.0f);
    for (size_t i = 0; i < n; ++i) {
        if (!selection.empty()) out.weight[i] = selection.at(win.x + static_cast<int>(i % w), win.y + static_cast<int>(i / w)) / 255.0f;
        hole[i] = hole[i] && out.weight[i] > 0;
        out.any = out.any || hole[i];
        out.rest = out.rest || !hole[i];
    }
    return out;
}
} // namespace

Rect removeStrokes(Plane& layer, const std::vector<RemoveArea>& strokes, const PixelSource& sample, const Mask& selection,
                   bool keepAlpha, Rect canvas)
{
    const Removal r = removalOf(strokes, selection, canvas);
    if (!r.any || !r.rest) return {}; // rien à changer, ou rien autour pour remplir
    const Canvas px(layer);
    const int ch = static_cast<int>(px.channels());
    std::vector<float> img(r.hole.size() * px.channels());
    px.read(sample, layer, r.win, img.data());
    const std::vector<float> filled = completeRemoval(r.win.w, r.win.h, ch, img, r.hole, 0x0052e30e);
    return replacePixels(layer, r.win, filled, r.hole, keepAlpha, &r.weight);
}

bool removalSeesOwnPixels(const Plane& layer, const std::vector<RemoveArea>& strokes, const Mask& selection, Rect canvas)
{
    const Removal r = removalOf(strokes, selection, canvas);
    if (!r.any) return true;
    const Canvas px(layer);
    const size_t ch = px.channels();
    std::vector<float> img(r.hole.size() * ch);
    px.read(PixelSource::of(layer), layer, r.win, img.data());
    const std::vector<uint8_t> near = dilate(r.win.w, r.win.h, r.hole, 8);
    for (size_t i = 0; i < near.size(); ++i)
        if (near[i] && !(img[i * ch + ch - 1] > 0)) return false;
    return true;
}

const char* const kCafNothingToSample = "Rien à échantillonner : la zone d'échantillonnage n'a aucun pixel utilisable hors de la zone de remplissage.";

bool CafPlan::hasSource() const { return std::any_of(source.begin(), source.end(), [](uint8_t v) { return v != 0; }); }

namespace {

bool softLasso(const CafFillEdit& e)
{
    using Op = CafFillEdit::Op;
    return e.op != Op::Expand && e.op != Op::Contract && (e.antialias || e.feather > 0);
}

// Borner au document avant d'élargir pour le flou. Un tracé entièrement hors du document
// n'étend pas la fenêtre et n'envoie aucune couverture dans l'image.
Rect lassoExtent(const CafFillEdit& edit, Rect canvas)
{
    Rect bounds;
    for (const auto& p : edit.points) {
        const auto coord = [](double x, int lo, int hi) {
            return static_cast<int>(std::clamp(std::floor(x), static_cast<double>(lo) - 1, static_cast<double>(hi)));
        };
        bounds = bounds.united({coord(p[0], canvas.x, canvas.right()), coord(p[1], canvas.y, canvas.bottom()), 1, 1});
    }
    const Rect b = bounds.intersected(canvas);
    if (b.empty()) return {};
    const int r = featherSelectionReach(edit.feather);
    return Rect{b.x - r, b.y - r, b.w + 2 * r, b.h + 2 * r}.intersected(canvas);
}

// Une seule quantification, après le flou. Addition, soustraction et intersection se font
// ensuite sur la grille d'octets de la sélection, y compris les tracés francs d'une série mixte.
std::vector<uint8_t> lassoHits(Rect window, const CafFillEdit& edit)
{
    if (!softLasso(edit)) {
        auto hits = polygonMask(window, edit.points);
        for (auto& hit : hits) hit = hit ? 255 : 0;
        return hits;
    }
    std::vector<PointF> points;
    points.reserve(edit.points.size());
    for (const auto& p : edit.points) points.push_back({static_cast<float>(p[0]), static_cast<float>(p[1])});
    auto incoming = polygonCoverage(window, points, edit.antialias);
    if (edit.feather > 0) featherCoverage(incoming, window, edit.feather);
    std::vector<uint8_t> hits(incoming.size());
    for (size_t i = 0; i < hits.size(); ++i) hits[i] = static_cast<uint8_t>(std::clamp(incoming[i] * 255 + 0.5f, 0.f, 255.f));
    return hits;
}

void applyFillEdit(Rect window, const CafFillEdit& edit, bool soft, std::vector<uint8_t>& hole, std::vector<uint8_t>& cover)
{
    using Op = CafFillEdit::Op;
    if (edit.op == Op::Expand || edit.op == Op::Contract) {
        hole = growMask(hole, window.w, window.h, edit.op == Op::Expand ? edit.by : -edit.by);
        if (soft)
            for (size_t i = 0; i < hole.size(); ++i) cover[i] = hole[i] ? (cover[i] ? cover[i] : 255) : 0;
        return;
    }
    const auto incoming = lassoHits(window, edit);
    for (size_t i = 0; i < hole.size(); ++i) {
        uint8_t v = soft ? cover[i] : hole[i] ? 255 : 0;
        switch (edit.op) {
        case Op::New: v = incoming[i]; break;
        case Op::Add: v = std::max(v, incoming[i]); break;
        case Op::Subtract: v = static_cast<uint8_t>(std::max(0, v - incoming[i])); break;
        case Op::Intersect: v = std::min(v, incoming[i]); break;
        default: break;
        }
        hole[i] = v > 0;
        if (soft) cover[i] = v;
    }
}

} // namespace

std::optional<CafPlan> contentAwarePlan(const Plane& layer, const PixelSource& sample, const Mask& selection, Rect canvas, const CafRequest& rq,
                                        std::string* error, const std::atomic<bool>* cancel, bool withStrokes)
{
    const auto fail = [&](const char* text) -> std::optional<CafPlan> {
        if (error) *error = text;
        return std::nullopt;
    };
    const auto stopped = [&] { return cancel && cancel->load(std::memory_order_relaxed); };
    const Rect sb = selection.bounds().intersected(canvas);
    if (sb.empty()) return fail("La sélection est en dehors de la zone de travail.");
    const std::vector<SamplingStroke> none;
    const std::vector<SamplingStroke>& strokes = withStrokes ? rq.strokes : none;
    if (rq.sampling == CafSampling::Custom && std::none_of(strokes.begin(), strokes.end(), [](const SamplingStroke& t) { return t.add; }))
        return fail(kCafNothingToSample);
    // La zone de remplissage : la sélection, puis les retouches, sur un rectangle qui les contient toutes
    int grow = 0;
    Rect reach = sb;
    for (const CafFillEdit& e : rq.edits) {
        if (e.op == CafFillEdit::Op::Expand) grow += std::max(e.by, 0);
        else if (!e.points.empty()) reach = reach.united(lassoExtent(e, canvas));
    }
    const bool soft = std::any_of(rq.edits.begin(), rq.edits.end(), softLasso);
    const Rect er = Rect{reach.x - grow - 1, reach.y - grow - 1, reach.w + 2 * (grow + 1), reach.h + 2 * (grow + 1)}.intersected(canvas);
    const int ew = er.w, eh = er.h;
    std::vector<uint8_t> ecover(static_cast<size_t>(ew) * eh);
    std::vector<uint8_t> ehole(ecover.size());
    for (int y = 0; y < eh; ++y)
        for (int x = 0; x < ew; ++x) {
            const size_t i = static_cast<size_t>(y) * ew + x;
            ecover[i] = selection.at(er.x + x, er.y + y);
            ehole[i] = ecover[i] > 0;
        }
    for (const CafFillEdit& e : rq.edits) {
        if (stopped()) return std::nullopt;
        applyFillEdit(er, e, soft, ehole, ecover);
    }
    Rect hb;
    for (int y = 0; y < eh; ++y)
        for (int x = 0; x < ew; ++x)
            if (ehole[static_cast<size_t>(y) * ew + x]) hb = hb.united({er.x + x, er.y + y, 1, 1});
    if (hb.empty()) return fail("La zone de remplissage est vide.");
    // La fenêtre de Photoshop pour Automatique et Rectangulaire ; Personnalisée : la zone de remplissage et quatre pixels
    CafPlan plan;
    plan.window = rq.sampling == CafSampling::Custom ? Rect{hb.x - 4, hb.y - 4, hb.w + 8, hb.h + 8}.intersected(canvas) : samplingWindow(hb, canvas);
    plan.rect = plan.window;
    for (const SamplingStroke& t : strokes)
        if (t.add) plan.rect = plan.rect.united(t.bounds());
    plan.rect = plan.rect.intersected(canvas);
    const Rect rect = plan.rect;
    if (static_cast<long long>(rect.w) * rect.h > 400000000LL) return fail("La sélection est trop grande pour le Remplissage d'après le contenu.");
    const int w = rect.w, h = rect.h;
    const size_t n = static_cast<size_t>(w) * h;
    const Canvas px(layer);
    const int ch = static_cast<int>(px.channels());
    plan.ch = ch;
    plan.img.resize(n * static_cast<size_t>(ch));
    px.read(sample, layer, rect, plan.img.data());
    if (sample) {
        plan.layerPx.resize(plan.img.size());
        px.read(layer, rect, plan.layerPx.data());
    }
    if (stopped()) return std::nullopt;
    plan.cover.assign(n, 0.0f);
    plan.hole.assign(n, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int dx = rect.x + x, dy = rect.y + y;
            if (!er.contains(dx, dy)) continue;
            const size_t j = static_cast<size_t>(dy - er.y) * ew + (dx - er.x), i = static_cast<size_t>(y) * w + x;
            plan.hole[i] = ehole[j];
            // Sans retouche douce, les ajouts sont pleins et la sélection conserve sa couverture.
            if (ehole[j]) plan.cover[i] = ecover[j] ? ecover[j] / 255.f : 1.f;
        }
    // La zone de l'option
    plan.base.assign(n, 0);
    if (rq.sampling != CafSampling::Custom) {
        const Rect win = plan.window;
        const int ox = win.x - rect.x, oy = win.y - rect.y;
        std::vector<uint8_t> area;
        if (rq.sampling == CafSampling::Auto) {
            std::vector<float> wimg(static_cast<size_t>(win.w) * win.h * ch);
            std::vector<uint8_t> whole(static_cast<size_t>(win.w) * win.h);
            for (int y = 0; y < win.h; ++y) {
                std::copy_n(&plan.img[(static_cast<size_t>(oy + y) * w + ox) * ch], static_cast<size_t>(win.w) * ch, &wimg[static_cast<size_t>(y) * win.w * ch]);
                std::copy_n(&plan.hole[static_cast<size_t>(oy + y) * w + ox], win.w, &whole[static_cast<size_t>(y) * win.w]);
            }
            area = autoSampling(win.w, win.h, ch, wimg, whole, cancel);
            if (area.empty()) return std::nullopt;
        } else {
            area.assign(static_cast<size_t>(win.w) * win.h, 1);
        }
        for (int y = 0; y < win.h; ++y) std::copy_n(&area[static_cast<size_t>(y) * win.w], win.w, &plan.base[static_cast<size_t>(oy + y) * w + ox]);
    }
    for (size_t i = 0; i < n; ++i) plan.base[i] = plan.base[i] && !plan.hole[i];
    plan.source = plan.base;
    paintStrokes(plan.source, rect, strokes);
    // Après les traits : un trait qui ajoute ne fait pas de la transparence une source
    const int alpha = ch - 1;
    plan.opts.alphaChannel = alpha;
    for (size_t i = 0; i < n; ++i) {
        const float a = plan.img[i * ch + alpha];
        plan.source[i] = plan.source[i] && !plan.hole[i] && a > 0 && std::isfinite(a);
    }
    plan.opts.fit = colorLevel(rq.color);
    plan.opts.rotations = rotationLevel(rq.rotation);
    plan.opts.scale = rq.scale;
    plan.opts.mirror = rq.mirror;
    return plan;
}

std::vector<float> contentAwareFilled(const CafPlan& plan, const std::atomic<bool>* cancel, const FillProgress& progress)
{
    std::vector<float> filled = contentFill(plan.rect.w, plan.rect.h, plan.ch, plan.img, plan.hole, plan.source, plan.opts, cancel, progress);
    if (filled.empty()) return filled;
    // Échantillonné sur toute l'image : hors de la zone de remplissage, le calque garde ses pixels
    if (!plan.layerPx.empty())
        for (size_t i = 0; i < plan.hole.size(); ++i)
            if (!plan.hole[i]) std::copy_n(&plan.layerPx[i * plan.ch], plan.ch, &filled[i * plan.ch]);
    return filled;
}

Rect writeContentAwareFill(Plane& target, const CafPlan& plan, const std::vector<float>& filled, bool keepAlpha)
{
    if (filled.size() != plan.img.size()) return {};
    // Le remplissage remplace les pixels selon la couverture ; composé par-dessus, il rendrait plus opaque un calque translucide
    std::vector<uint8_t> mask(plan.cover.size());
    for (size_t i = 0; i < mask.size(); ++i) mask[i] = plan.cover[i] > 0;
    return replacePixels(target, plan.rect, filled, mask, keepAlpha, &plan.cover);
}

bool prepareDeleteAndFill(CafPlan& plan, std::optional<float>& alpha)
{
    alpha.reset();
    const auto ch = static_cast<size_t>(plan.ch);
    const int w = plan.rect.w, h = plan.rect.h;
    const auto alphaAt = [&](size_t i) { return plan.img[i * ch + ch - 1]; };
    for (size_t i = 0; i < plan.source.size(); ++i)
        if (alphaAt(i) == 0) plan.source[i] = 0;
    if (!plan.hasSource()) return false;
    // La couronne : les pixels utilisables à 8 px du trou, en largeur et en hauteur
    constexpr int kRing = 8;
    const std::vector<uint32_t> sums = integral(w, h, plan.hole);
    std::vector<float> ring, all;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * w + x;
            if (!plan.source[i]) continue;
            all.push_back(alphaAt(i));
            if (windowCount(sums, w, h, std::max(x - kRing, 0), std::max(y - kRing, 0), std::min(x + kRing + 1, w), std::min(y + kRing + 1, h)))
                ring.push_back(alphaAt(i));
        }
    if (ring.empty()) { // aucun voisin : l'opacité n'est gardée que si toute la source la partage
        if (std::ranges::all_of(all, [&](float a) { return a == all.front(); })) alpha = all.front();
        return true;
    }
    // Vote majoritaire : la seule valeur qui peut dépasser la moitié, donc les 7/8
    float candidate = ring.front();
    size_t votes = 0;
    for (float a : ring) {
        if (votes == 0) candidate = a;
        votes = a == candidate ? votes + 1 : votes - 1;
    }
    const auto same = static_cast<size_t>(std::ranges::count(ring, candidate));
    if (std::isfinite(candidate) && same * 8 > ring.size() * 7) alpha = candidate;
    return true;
}

void setFilledAlpha(const CafPlan& plan, std::vector<float>& filled, float alpha)
{
    const auto ch = static_cast<size_t>(plan.ch);
    for (size_t i = 0; i < plan.hole.size() && (i + 1) * ch <= filled.size(); ++i)
        if (plan.hole[i]) filled[i * ch + ch - 1] = alpha;
}

} // namespace img

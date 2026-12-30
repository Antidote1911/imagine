#include "effects.h"

#include "parallel.h"
#include "pixelsource.h"
#include "tilebuffer.h"
#include "translate.h"

#include <algorithm>
#include <atomic>
#include <deque>
#include <memory>
#include <cmath>
#include <cstring>
#include <limits>
#include <numeric>

namespace img {

namespace {

constexpr float kPi = 3.14159265358979f;
// Couverture au-dessus de laquelle un pixel est dans la forme (PhotoCraft, INSIDE_EPS)
constexpr float kInsideEps = 0.5f / 255.0f;
// Distance au-delà de laquelle un effet n'est plus calculé (PhotoCraft, MAX_REACH)
constexpr float kMaxReach = 512.0f;
constexpr float kFar = 1.0e9f;
constexpr float kChamferInf = 1e20f;
constexpr int kLutLen = 4096;

using Px = std::array<float, 4>; // couleur non prémultipliée et alpha, 0 à 1
using Rgb = std::array<float, 3>;

bool inside(float a) { return a > kInsideEps; }

// Carte à une valeur par pixel sur un rectangle

// fn(premier, fin) sur les cases de chaque ligne d'une carte ; les lignes vont ensemble
template <class F> void eachRow(int w, int h, F fn)
{
    const auto n = static_cast<size_t>(std::max(w, 0));
    parallelRows(h, n * static_cast<size_t>(std::max(h, 0)), [&](int y) { fn(static_cast<size_t>(y) * n, static_cast<size_t>(y + 1) * n); });
}

struct Map {
    int w = 0, h = 0;
    int ox = 0, oy = 0; // son coin dans la zone des cartes, quand elle n'en couvre qu'une partie (edtNearest)
    std::vector<float> v;
    Map() = default;
    Map(int w_, int h_, float fill) : w(w_), h(h_), v(static_cast<size_t>(w_) * static_cast<size_t>(h_), fill) {}
    float get(long x, long y) const { return x < 0 || y < 0 || x >= w || y >= h ? 0.f : v[static_cast<size_t>(y) * w + x]; }
    template <class F> Map mapped(F f) const
    {
        Map m(w, h, 0);
        m.ox = ox;
        m.oy = oy;
        eachRow(w, h, [&](size_t from, size_t to) {
            for (size_t i = from; i < to; ++i) m.v[i] = f(v[i]);
        });
        return m;
    }
    // Copie décalée (bilinéaire) ; ce qui vient de l'extérieur vaut outside
    Map shifted(float dx, float dy, float outside) const
    {
        const auto reach = [](float d) { return std::isfinite(d) ? std::clamp(d, -1.0e9f, 1.0e9f) : 0.f; };
        dx = reach(dx);
        dy = reach(dy);
        const float fx = std::floor(dx), fy = std::floor(dy), ax = dx - fx, ay = dy - fy;
        Map out(w, h, 0);
        out.ox = ox;
        out.oy = oy;
        const auto s = [&](long x, long y) { return x < 0 || y < 0 || x >= w || y >= h ? outside : v[static_cast<size_t>(y) * w + x]; };
        parallelRows(h, v.size(), [&](long y) {
            for (long x = 0; x < w; ++x) {
                const long sx = x - static_cast<long>(fx), sy = y - static_cast<long>(fy);
                const float top = s(sx, sy) * (1 - ax) + s(sx - 1, sy) * ax;
                const float bot = s(sx, sy - 1) * (1 - ax) + s(sx - 1, sy - 1) * ax;
                out.v[static_cast<size_t>(y) * w + x] = top * (1 - ay) + bot * ay;
            }
        });
        return out;
    }
};

// m × by, case par case
void times(Map& m, const Map& by)
{
    eachRow(m.w, m.h, [&](size_t from, size_t to) {
        for (size_t i = from; i < to; ++i) m.v[i] *= by.v[i];
    });
}

// Tampon de pixels non prémultipliés sur un rectangle
struct Buf {
    Rect rect;
    std::vector<Px> px;
    Buf(Rect r, Px fill = {0, 0, 0, 0}) : rect(r), px(static_cast<size_t>(std::max(r.w, 0)) * static_cast<size_t>(std::max(r.h, 0)), fill) {}
};

// ---------------------------------------------------------------- fusion

// Effets d'un document qui n'est pas en RVB 8 bits : ses règles de fusion, pour la durée d'une peinture
thread_local const EffectPaint* exactPaint = nullptr;
struct ExactScope {
    const EffectPaint* saved = exactPaint;
    explicit ExactScope(const EffectPaint* p) { exactPaint = p; }
    ~ExactScope() { exactPaint = saved; }
    ExactScope(const ExactScope&) = delete;
    ExactScope& operator=(const ExactScope&) = delete;
};

// La source s (alpha déjà dosé) sur b, dans ce mode (couleurs non prémultipliées, PhotoCraft psblend::composite)
Px compositePx(BlendMode mode, const Px& b, const Px& s)
{
    if (exactPaint) return compositeExact(mode, b, s, 1, exactPaint->space);
    const float as = s[3], ab = b[3];
    if (as <= 0) return b;
    const float ar = as + ab - as * ab;
    if (ar <= 0) return {0, 0, 0, 0};
    const Rgb cs{s[0], s[1], s[2]}, cb{b[0], b[1], b[2]};
    const bool plain = mode == BlendMode::Normal || mode == BlendMode::PassThrough || mode == BlendMode::Dissolve || mode == BlendMode::Behind ||
                       mode == BlendMode::Clear;
    const Rgb B = plain ? cs : blendColors(mode, cb, cs);
    Px o;
    for (int c = 0; c < 3; ++c) o[c] = std::clamp((as * (1 - ab) * cs[c] + ab * (1 - as) * cb[c] + as * ab * B[c]) / ar, 0.f, 1.f);
    o[3] = std::min(ar, 1.f);
    return o;
}

// Mélange prémultiplié de deux pixels non prémultipliés (PhotoCraft mix_premul)
Px mixPremul(const Px& a, const Px& b, float k)
{
    const float alpha = a[3] + (b[3] - a[3]) * k;
    if (alpha <= 0) return {0, 0, 0, 0};
    Px o;
    for (int c = 0; c < 3; ++c) o[c] = (a[c] * a[3] + (b[c] * b[3] - a[c] * a[3]) * k) / alpha;
    o[3] = alpha;
    return o;
}

// ---------------------------------------------------------------- flous (PhotoCraft blur.rs)

constexpr float kSizeOneTaps[3] = {0.25f, 0.5f, 0.25f};

float boxWidth(float w) { return std::isnan(w) ? 1.f : std::clamp(w, 1.f, kMaxReach); }

std::vector<float> boxWeights(float w)
{
    w = boxWidth(w);
    const float half = w / 2;
    const long r = static_cast<long>(std::max(0.f, std::ceil(half - 0.5f)));
    std::vector<float> v;
    float sum = 0;
    for (long i = -r; i <= r; ++i) {
        const float x = std::max(0.f, std::min(i + 0.5f, half) - std::max(i - 0.5f, -half));
        v.push_back(x);
        sum += x;
    }
    for (float& x : v) x /= sum;
    return v;
}

// Noyau de deux passes de boîte de largeur w (une tente) : (rayon, poids)
std::pair<int, std::vector<float>> tentKernel(float w)
{
    const std::vector<float> b = boxWeights(w);
    const size_t n = b.size() * 2 - 1;
    std::vector<float> t(n, 0);
    for (size_t i = 0; i < b.size(); ++i)
        for (size_t j = 0; j < b.size(); ++j) t[i + j] += b[i] * b[j];
    return {static_cast<int>((n - 1) / 2), t};
}

std::optional<std::pair<float, float>> boxEndTaps(float w)
{
    const std::vector<float> b = boxWeights(w);
    if (b.size() < 2) return std::nullopt;
    return std::pair{b[b.size() - 1], b[b.size() - 2]};
}

struct BoxGeom {
    long r;
    double f, norm;
};
BoxGeom boxGeom(float bw)
{
    bw = boxWidth(bw);
    const float half = bw / 2;
    const long r = static_cast<long>(std::max(0.f, std::ceil(half - 0.5f)));
    const double f = std::clamp(static_cast<double>(half - (static_cast<float>(r) - 0.5f)), 0.0, 1.0);
    return {r, f, 1.0 / bw};
}

// Une passe de boîte sur src (zéro hors de lui), évaluée de x0 à x0 + dst.size(), par somme glissante
void boxLine(const std::vector<double>& src, long x0, std::vector<double>& dst, float bw)
{
    const long n = static_cast<long>(src.size());
    const BoxGeom g = boxGeom(bw);
    const auto at = [&](long i) { return i >= 0 && i < n ? src[static_cast<size_t>(i)] : 0.0; };
    if (g.r == 0) {
        for (size_t k = 0; k < dst.size(); ++k) dst[k] = at(x0 + static_cast<long>(k));
        return;
    }
    double inner = 0;
    long lastCovered = std::numeric_limits<long>::min();
    for (long x = x0 - (g.r - 1); x <= x0 + (g.r - 1); ++x) {
        inner += at(x);
        if (at(x) != 0) lastCovered = x;
    }
    for (size_t k = 0; k < dst.size(); ++k) {
        const long x = x0 + static_cast<long>(k);
        dst[k] = (inner + g.f * (at(x - g.r) + at(x + g.r))) * g.norm;
        const double entering = at(x + g.r);
        inner += entering - at(x - g.r + 1);
        if (entering != 0) lastCovered = x + g.r;
        if (lastCovered < x - g.r + 2) inner = 0;
    }
}

void tentLine(const float* src, float* dst, size_t n, float bw)
{
    const long r = boxGeom(bw).r;
    std::vector<double> s(src, src + n), mid(n + 2 * static_cast<size_t>(r)), out(n);
    boxLine(s, -r, mid, bw);
    boxLine(mid, r, out, bw);
    for (size_t i = 0; i < n; ++i) dst[i] = static_cast<float>(out[i]);
}

void tent(Map& m, float w)
{
    if (tentKernel(w).first == 0 || m.v.empty()) return;
    // Lignes puis colonnes, réparties sur les cœurs (chaque ligne, chaque colonne est indépendante)
    std::vector<float> a(m.v.size());
    parallelFor(static_cast<size_t>(m.h), [&](size_t y) { tentLine(m.v.data() + y * m.w, a.data() + y * m.w, static_cast<size_t>(m.w), w); });
    constexpr size_t kCols = 16;
    parallelFor((static_cast<size_t>(m.w) + kCols - 1) / kCols, [&](size_t chunk) {
        std::vector<float> col(static_cast<size_t>(m.h)), res(static_cast<size_t>(m.h));
        for (size_t x = chunk * kCols; x < std::min((chunk + 1) * kCols, static_cast<size_t>(m.w)); ++x) {
            for (int y = 0; y < m.h; ++y) col[static_cast<size_t>(y)] = a[static_cast<size_t>(y) * m.w + x];
            tentLine(col.data(), res.data(), col.size(), w);
            for (int y = 0; y < m.h; ++y) m.v[static_cast<size_t>(y) * m.w + x] = res[static_cast<size_t>(y)];
        }
    });
}

void blur(Map& m, float size)
{
    if (std::isfinite(size)) tent(m, size);
}

// Noyau ¼ ½ ¼ des effets de taille 1 (mesuré sur Photoshop par PhotoCraft)
void sizeOneBlur(Map& m)
{
    if (m.w == 0 || m.h == 0) return;
    std::vector<float> a(m.v.size());
    parallelRows(m.h, a.size(), [&](long y) {
        for (long x = 0; x < m.w; ++x)
            a[static_cast<size_t>(y) * m.w + x] = kSizeOneTaps[0] * m.get(x - 1, y) + kSizeOneTaps[1] * m.get(x, y) + kSizeOneTaps[2] * m.get(x + 1, y);
    });
    const auto at = [&](long x, long y) { return x < 0 || y < 0 || x >= m.w || y >= m.h ? 0.f : a[static_cast<size_t>(y) * m.w + x]; };
    parallelRows(m.h, a.size(), [&](long y) {
        for (long x = 0; x < m.w; ++x)
            m.v[static_cast<size_t>(y) * m.w + x] = kSizeOneTaps[0] * at(x, y - 1) + kSizeOneTaps[1] * at(x, y) + kSizeOneTaps[2] * at(x, y + 1);
    });
}

// ---------------------------------------------------------------- distances (PhotoCraft distance.rs)

// Transformée de distance au carré sur une ligne (Felzenszwalb et Huttenlocher), avec l'indice du plus proche. origin : la
// place de la ligne dans une plus longue ; les positions arrondies sont alors les siennes, et le résultat aussi
struct Dt1 {
    std::vector<float> f, out;
    std::vector<uint32_t> near;
    explicit Dt1(int n, int origin = 0) : f(static_cast<size_t>(n)), out(f.size()), near(f.size()), v(f.size()), z(f.size() + 1), o(origin) {}
    void run();

private:
    std::vector<size_t> v;
    std::vector<float> z;
    long o;
};

void Dt1::run()
{
    const size_t n = f.size();
    size_t k = 0;
    v[0] = 0;
    z[0] = -std::numeric_limits<float>::infinity();
    z[1] = std::numeric_limits<float>::infinity();
    for (size_t q = 1; q < n; ++q) {
        for (;;) {
            const size_t p = v[k];
            const long at = static_cast<long>(q) + o, from = static_cast<long>(p) + o;
            const float s = ((f[q] + static_cast<float>(at * at)) - (f[p] + static_cast<float>(from * from))) / (2.f * at - 2.f * from);
            if (s <= z[k] && k > 0) {
                --k;
                continue;
            }
            if (s <= z[k]) {
                v[0] = q;
                z[0] = -std::numeric_limits<float>::infinity();
                z[1] = std::numeric_limits<float>::infinity();
                break;
            }
            ++k;
            v[k] = q;
            z[k] = s;
            z[k + 1] = std::numeric_limits<float>::infinity();
            break;
        }
    }
    k = 0;
    for (size_t q = 0; q < n; ++q) {
        while (z[k + 1] < static_cast<float>(static_cast<long>(q) + o)) ++k;
        const size_t p = v[k];
        const float d = static_cast<float>(static_cast<long>(q) + o) - static_cast<float>(static_cast<long>(p) + o);
        out[q] = d * d + f[p];
        near[q] = static_cast<uint32_t>(p);
    }
}

// Distance euclidienne exacte au plus proche pixel où in(i) est vrai, et l'indice de ce pixel. Les colonnes, puis les lignes,
// réparties sur les cœurs : chacune se calcule à part. ox, oy : voir Map
template <class In> std::pair<std::vector<float>, std::vector<uint32_t>> edtNearest(In in, int w, int h, int ox, int oy)
{
    const auto cols = static_cast<size_t>(w), total = cols * static_cast<size_t>(h);
    constexpr float INF = 1e20f;
    if (total == 0) return {};
    std::vector<float> g(total);
    std::vector<uint32_t> nearest(total);
    // Seize colonnes voisines vont ensemble : elles partagent leurs lignes de cache
    constexpr int kCols = 16;
    parallelFor((cols + kCols - 1) / kCols, [&](size_t chunk) {
        const int from = static_cast<int>(chunk) * kCols, n = std::min(kCols, w - from);
        std::vector<Dt1> lines(static_cast<size_t>(n), Dt1(h, oy));
        for (int y = 0; y < h; ++y)
            for (int c = 0; c < n; ++c) lines[static_cast<size_t>(c)].f[static_cast<size_t>(y)] = in(static_cast<size_t>(y) * cols + static_cast<size_t>(from + c)) ? 0.f : INF;
        for (Dt1& l : lines) l.run();
        for (int y = 0; y < h; ++y)
            for (int c = 0; c < n; ++c) {
                const size_t i = static_cast<size_t>(y) * cols + static_cast<size_t>(from + c);
                g[i] = lines[static_cast<size_t>(c)].out[static_cast<size_t>(y)];
                nearest[i] = lines[static_cast<size_t>(c)].near[static_cast<size_t>(y)];
            }
    });
    constexpr int kRows = 16;
    parallelFor(static_cast<size_t>((h + kRows - 1) / kRows), [&](size_t chunk) {
        Dt1 line(w, ox);
        std::vector<uint32_t> rows(cols);
        for (int y = static_cast<int>(chunk) * kRows; y < std::min((static_cast<int>(chunk) + 1) * kRows, h); ++y) {
            float* const row = &g[static_cast<size_t>(y) * cols];
            uint32_t* const near = &nearest[static_cast<size_t>(y) * cols];
            std::copy_n(row, cols, line.f.begin());
            std::copy_n(near, cols, rows.begin());
            line.run();
            for (size_t x = 0; x < cols; ++x) {
                const uint32_t px = line.near[x];
                row[x] = std::sqrt(line.out[x]);
                near[x] = rows[px] * static_cast<uint32_t>(w) + px;
            }
        }
    });
    return {std::move(g), std::move(nearest)};
}

// Une passe du chanfrein, ligne par ligne : chaque pixel lit ceux de gauche et des deux lignes d'avant, jusqu'à deux colonnes
// à droite. Les lignes vont par bandes, découpées en blocs décalés de deux colonnes par ligne ; une bande par fil, deux
// blocs au moins derrière la précédente. Chaque pixel lit ainsi exactement ce qu'il lirait à la suite.
// block(y, x0, x1) traite les colonnes x0 à x1 - 1 de la ligne y
template <class F> void chamferSweep(int w, int h, F block)
{
    constexpr int kRows = 32, kStep = 64;
    static_assert(2 * kRows <= kStep);
    const int bands = (h + kRows - 1) / kRows, steps = (w + 2 * (kRows - 1) + kStep - 1) / kStep;
    const int threads = static_cast<int>(std::min({static_cast<size_t>(threadCount()), static_cast<size_t>(bands), static_cast<size_t>(w) * static_cast<size_t>(h) / 20000}));
    if (threads < 2) {
        for (int y = 0; y < h; ++y) block(y, 0, w);
        return;
    }
    struct alignas(64) Done {
        std::atomic<int> steps{0};
    };
    std::vector<Done> done(static_cast<size_t>(bands));
    const std::atomic<bool>* const cancel = detail::cancelFlag;
    onThreads(threads, [&](int t) {
        for (int k = t; k < bands; k += threads)
            for (int s = 0; s < steps; ++s) {
                if (k > 0)
                    for (int spin = 0; done[static_cast<size_t>(k) - 1].steps.load(std::memory_order_acquire) < std::min(s + 2, steps); ++spin) {
                        if (cancel && cancel->load(std::memory_order_relaxed)) return;
                        if (spin > 200) std::this_thread::yield();
                    }
                if (cancel && cancel->load(std::memory_order_relaxed)) return;
                for (int j = 0; j < kRows && k * kRows + j < h; ++j) {
                    const int from = std::max(s * kStep - 2 * j, 0), to = std::min((s + 1) * kStep - 2 * j, w);
                    if (from < to) block(k * kRows + j, from, to);
                }
                done[static_cast<size_t>(k)].steps.store(s + 1, std::memory_order_release);
            }
    });
    cancellationPoint();
}

// Chanfrein 5 × 5 depuis des valeurs de départ (kChamferInf : pas une graine).
// Les trois pas sont les distances 1, √2, √5 ou leurs coûts entiers pour un contour.
std::vector<float> chamferFrom(std::vector<float> d, int w, int h, std::vector<uint32_t>* nearest = nullptr,
                               std::array<float, 3> costs = {1.f, 1.41421356f, 2.236068f})
{
    if (nearest) {
        nearest->resize(d.size());
        eachRow(w, h, [&](size_t from, size_t to) { std::iota(nearest->begin() + static_cast<std::ptrdiff_t>(from), nearest->begin() + static_cast<std::ptrdiff_t>(to), static_cast<uint32_t>(from)); });
    }
    const auto [S1, S2, S5] = costs;
    struct Step {
        int ox, oy;
        float wt;
    };
    const Step fwd[8] = {{-1, 0, S1}, {-1, -1, S2}, {0, -1, S1}, {1, -1, S2}, {-1, -2, S5}, {1, -2, S5}, {-2, -1, S5}, {2, -1, S5}};
    const auto relax = [&](int x, int y, int sign) {
        const size_t i = static_cast<size_t>(y) * w + x;
        float best = d[i];
        for (const Step& s : fwd) {
            const int nx = x + s.ox * sign, ny = y + s.oy * sign;
            if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
            const size_t j = static_cast<size_t>(ny) * w + nx;
            if (d[j] + s.wt < best) {
                best = d[j] + s.wt;
                if (nearest) (*nearest)[i] = (*nearest)[j];
            }
        }
        d[i] = best;
    };
    // Les colonnes x0 à x1 - 1 de la ligne y, dans le sens sign. Loin des bords, le plus court chemin par les deux lignes
    // d'avant d'abord (sans dépendance d'un pixel à l'autre), puis par le voisin ; à égalité, le premier de fwd l'emporte
    const auto span = [&](int y, int x0, int x1, int sign) {
        const int y1 = y - sign, y2 = y - 2 * sign;
        int from = std::max(x0, 2), to = std::min(x1, w - 2);
        if (y1 < 0 || y2 < 0 || y1 >= h || y2 >= h || from >= to) from = to = sign > 0 ? x1 : x0;
        const auto edge = [&](int a, int b) {
            if (sign > 0)
                for (int x = a; x < b; ++x) relax(x, y, 1);
            else
                for (int x = b - 1; x >= a; --x) relax(x, y, -1);
        };
        sign > 0 ? edge(x0, from) : edge(to, x1);
        if (from < to) {
            float* const row = d.data() + static_cast<size_t>(y) * w;
            const float* const a = d.data() + static_cast<size_t>(y1) * w;
            const float* const b = d.data() + static_cast<size_t>(y2) * w;
            constexpr int kBlock = 256;
            float best[kBlock];
            uint32_t who[kBlock];
            for (int done = 0; done < to - from;) {
                const int n = std::min(kBlock, to - from - done);
                const int at = sign > 0 ? from + done : to - done - n;
                const float *const p = a + at, *const q = b + at;
                if (nearest) {
                    const uint32_t* const np = nearest->data() + static_cast<size_t>(y1) * w + at;
                    const uint32_t* const nq = nearest->data() + static_cast<size_t>(y2) * w + at;
                    for (int i = 0; i < n; ++i) {
                        float m = p[i - sign] + S2;
                        uint32_t from1 = np[i - sign];
                        const auto offer = [&](float v, uint32_t id) {
                            from1 = v < m ? id : from1;
                            m = v < m ? v : m;
                        };
                        offer(p[i] + S1, np[i]);
                        offer(p[i + sign] + S2, np[i + sign]);
                        offer(q[i - sign] + S5, nq[i - sign]);
                        offer(q[i + sign] + S5, nq[i + sign]);
                        offer(p[i - 2 * sign] + S5, np[i - 2 * sign]);
                        offer(p[i + 2 * sign] + S5, np[i + 2 * sign]);
                        best[i] = m;
                        who[i] = from1;
                    }
                    uint32_t* const near = nearest->data() + static_cast<size_t>(y) * w + at;
                    for (int c = 0; c < n; ++c) {
                        const int i = sign > 0 ? c : n - 1 - c;
                        const float side = row[at + i - sign] + S1;
                        float v = row[at + i];
                        uint32_t id = near[i];
                        if (side < v) v = side, id = near[i - sign];
                        if (best[i] < v) v = best[i], id = who[i];
                        row[at + i] = v;
                        near[i] = id;
                    }
                } else {
                    for (int i = 0; i < n; ++i) {
                        const float diagonal = std::min(p[i - 1], p[i + 1]) + S2, knight = std::min(std::min(q[i - 1], q[i + 1]), std::min(p[i - 2], p[i + 2])) + S5;
                        best[i] = std::min(std::min(diagonal, knight), std::min(p[i] + S1, row[at + i]));
                    }
                    float left = row[sign > 0 ? at - 1 : at + n];
                    for (int c = 0; c < n; ++c) {
                        const int i = sign > 0 ? c : n - 1 - c;
                        row[at + i] = left = std::min(best[i], left + S1);
                    }
                }
                done += n;
            }
        }
        sign > 0 ? edge(to, x1) : edge(x0, from);
    };
    chamferSweep(w, h, [&](int y, int x0, int x1) { span(y, x0, x1, 1); });
    chamferSweep(w, h, [&](int y, int x0, int x1) { span(h - 1 - y, w - x1, w - x0, -1); });
    return d;
}

enum class Metric { Euclidean, Chamfer };

// Distance du centre de chaque pixel hors de la forme à son bord (le bord dans le pixel le plus proche est
// placé par sa couverture) ; -0,5 dans la forme
std::vector<float> distOutside(const Map& s, Metric m)
{
    if (m == Metric::Chamfer) {
        std::vector<float> start(s.v.size());
        eachRow(s.w, s.h, [&](size_t from, size_t to) {
            for (size_t i = from; i < to; ++i) start[i] = inside(s.v[i]) ? 1 - std::min(s.v[i], 1.f) : kChamferInf;
        });
        std::vector<float> d = chamferFrom(std::move(start), s.w, s.h);
        eachRow(s.w, s.h, [&](size_t from, size_t to) {
            for (size_t i = from; i < to; ++i) d[i] = inside(s.v[i]) ? -0.5f : d[i] - 0.5f;
        });
        return d;
    }
    auto [d, near] = edtNearest([&](size_t i) { return inside(s.v[i]); }, s.w, s.h, s.ox, s.oy);
    eachRow(s.w, s.h, [&, &d = d, &near = near](size_t from, size_t to) {
        for (size_t i = from; i < to; ++i) d[i] = inside(s.v[i]) ? -0.5f : d[i] - 0.5f + (1 - std::min(s.v[near[i]], 1.f));
    });
    return d;
}

// Distance du centre de chaque pixel de la forme à son bord ; -0,5 dehors
std::vector<float> distInside(const Map& s)
{
    std::vector<float> d = edtNearest([&](size_t i) { return !inside(s.v[i]); }, s.w, s.h, s.ox, s.oy).first;
    eachRow(s.w, s.h, [&](size_t from, size_t to) {
        for (size_t i = from; i < to; ++i) d[i] = !inside(s.v[i]) ? -0.5f : d[i] - 0.5f;
    });
    return d;
}

// Alpha rapporté au maximum de son voisinage 3 × 3 : la couverture d'un bord lissé, sans l'opacité de la forme. Vide si la forme
// n'a aucun pixel couvert en partie
std::vector<float> edgeCoverage(const Map& s)
{
    const auto partial = [](float a) { return inside(a) && a < 1 - kInsideEps; };
    std::vector<float> out(s.v.size());
    std::atomic<bool> any{false};
    parallelRows(s.h, s.v.size(), [&](int y) {
        bool found = false;
        for (int x = 0; x < s.w; ++x) {
            const size_t i = static_cast<size_t>(y) * s.w + x;
            const float a = s.v[i];
            if (!inside(a)) continue;
            float peak = a;
            if (partial(a))
                for (int v = std::max(0, y - 1); v <= std::min(s.h - 1, y + 1); ++v)
                    for (int u = std::max(0, x - 1); u <= std::min(s.w - 1, x + 1); ++u) peak = std::max(peak, s.v[static_cast<size_t>(v) * s.w + u]);
            out[i] = a / peak;
            found |= partial(out[i]);
        }
        if (found) any = true;
    });
    if (!any) out.clear();
    return out;
}

// Biseaux ciselés : un pixel de bord lissé place le bord droit qui le coupe, d'après sa couverture et sa direction, et les pixels
// voisins mesurent jusqu'à ce bord. Les facettes d'un bord oblique restent alors planes, sans suivre l'escalier des pixels
// (PhotoCraft #1926, distance.rs)
struct SharpEdge {
    float offset = 0;                // du centre du pixel au bord, positif dans la forme
    std::array<float, 2> normal{}; // vers l'intérieur ; nulle : aucune direction
    // Distance au bord depuis le pixel (dx, dy) plus loin. Le pixel voit le bord comme une droite jusqu'à la moitié de l'écart
    // entre deux pixels de bord, au-delà il n'en voit que le bout
    std::optional<float> distance(float dx, float dy, bool in) const
    {
        if (normal[0] == 0 && normal[1] == 0) return std::nullopt;
        const float across = (offset + dx * normal[0] + dy * normal[1]) * (in ? 1.f : -1.f);
        if (!(across > 0)) return std::nullopt;
        return std::hypot(across, std::max(std::abs(dy * normal[0] - dx * normal[1]) - 0.75f, 0.f));
    }
};

// Un bord droit à la distance r du centre couvre 1/2 − r/u du pixel tant qu'il coupe deux côtés opposés, et
// ((u + v)/2 − r)² / (2uv) quand il n'en prend qu'un coin
float edgeOffset(std::array<float, 2> n, float a)
{
    if (!std::isfinite(a)) return 0;
    const float u = std::max(std::abs(n[0]), std::abs(n[1])), v = std::min(std::abs(n[0]), std::abs(n[1]));
    const float c = std::clamp(a > 0.5f ? 1 - a : a, 0.f, 0.5f), corner = u > 0 ? v / (2 * u) : 0;
    const float r = c >= corner ? (0.5f - c) * u : 0.5f * (u + v) - std::sqrt(2 * u * v * c);
    return a > 0.5f ? r : -r;
}

struct SharpEdges {
    struct At {
        uint32_t i;
        float cover;
        SharpEdge edge;
    };
    int w = 0, h = 0;
    std::vector<uint32_t> slot; // 0 : aucun, k : le k-ième
    std::vector<At> pixels;
    const SharpEdge* get(size_t i) const { return !slot.empty() && slot[i] ? &pixels[slot[i] - 1].edge : nullptr; }
    const SharpEdge* at(int x, int y) const { return x < 0 || y < 0 || x >= w || y >= h ? nullptr : get(static_cast<size_t>(y) * w + x); }
};

// Les pixels couverts en partie qui touchent à la fois un pixel vide et un pixel plein ; un bord net ou très flou n'en a pas
SharpEdges sharpEdges(const Map& s)
{
    SharpEdges out{s.w, s.h, {}, {}};
    const std::vector<float> cover = edgeCoverage(s);
    if (cover.empty() || cover.size() >= UINT32_MAX) return out;
    const auto index = [&](int x, int y) { return static_cast<size_t>(y) * s.w + x; };
    const auto at = [&](int x, int y) { return cover[index(std::clamp(x, 0, s.w - 1), std::clamp(y, 0, s.h - 1))]; };
    std::vector<std::vector<SharpEdges::At>> rows(static_cast<size_t>(s.h));
    parallelRows(s.h, s.v.size(), [&](int y) {
        for (int x = 0; x < s.w; ++x) {
            const size_t i = index(x, y);
            const float c = cover[i];
            if (!inside(s.v[i]) || c >= 1 - kInsideEps) continue;
            bool empty = false, full = false;
            for (int v = std::max(0, y - 1); v <= std::min(s.h - 1, y + 1); ++v)
                for (int u = std::max(0, x - 1); u <= std::min(s.w - 1, x + 1); ++u) {
                    if (u == x && v == y) continue;
                    empty |= !inside(s.v[index(u, v)]);
                    full |= cover[index(u, v)] >= 1 - kInsideEps;
                }
            if (!empty || !full) continue;
            const float gx = at(x + 1, y - 1) + 2 * at(x + 1, y) + at(x + 1, y + 1) - (at(x - 1, y - 1) + 2 * at(x - 1, y) + at(x - 1, y + 1));
            const float gy = at(x - 1, y + 1) + 2 * at(x, y + 1) + at(x + 1, y + 1) - (at(x - 1, y - 1) + 2 * at(x, y - 1) + at(x + 1, y - 1));
            const float len = std::hypot(gx, gy);
            const std::array<float, 2> n = len > 1e-6f ? std::array{gx / len, gy / len} : std::array{0.f, 0.f};
            rows[static_cast<size_t>(y)].push_back({static_cast<uint32_t>(i), c, {edgeOffset(len > 1e-6f ? n : std::array{1.f, 0.f}, c), n}});
        }
    });
    for (const auto& row : rows) out.pixels.insert(out.pixels.end(), row.begin(), row.end());
    if (out.pixels.empty()) return out;
    out.slot.resize(s.v.size());
    for (size_t k = 0; k < out.pixels.size(); ++k) out.slot[out.pixels[k].i] = static_cast<uint32_t>(k + 1);

    // Le dégradé 3 × 3 donne la direction à un ou deux degrés près, avec une erreur régulière qui se verrait. La droite par les
    // points de bord des pixels voisins la donne bien mieux ; là où ils ne sont pas alignés (angles, courbes serrées), il reste
    const std::vector<SharpEdges::At> before = out.pixels;
    const auto point = [&](const SharpEdges::At& p) {
        return std::array{static_cast<float>(p.i % static_cast<uint32_t>(s.w)) - p.edge.offset * p.edge.normal[0], static_cast<float>(p.i / static_cast<uint32_t>(s.w)) - p.edge.offset * p.edge.normal[1]};
    };
    constexpr int kAround = 3;
    parallelRows(static_cast<int>(before.size()), before.size() * 32, [&](int k) {
        SharpEdges::At& pixel = out.pixels[static_cast<size_t>(k)];
        const SharpEdge e = pixel.edge;
        const int x = static_cast<int>(pixel.i % static_cast<uint32_t>(s.w)), y = static_cast<int>(pixel.i / static_cast<uint32_t>(s.w));
        std::array<std::array<float, 2>, (2 * kAround + 1) * (2 * kAround + 1)> near;
        size_t n = 0;
        std::array<float, 2> mean{};
        for (int dy = -kAround; dy <= kAround; ++dy)
            for (int dx = -kAround; dx <= kAround; ++dx) {
                if (dx * dx + dy * dy > kAround * kAround || x + dx < 0 || y + dy < 0 || x + dx >= s.w || y + dy >= s.h) continue;
                const uint32_t j = out.slot[index(x + dx, y + dy)];
                if (!j || before[j - 1].edge.normal[0] * e.normal[0] + before[j - 1].edge.normal[1] * e.normal[1] <= 0.9f) continue;
                near[n] = point(before[j - 1]);
                mean[0] += near[n][0], mean[1] += near[n][1];
                ++n;
            }
        if (n < 3) return;
        const float count = static_cast<float>(n);
        mean[0] /= count, mean[1] /= count;
        float sxx = 0, sxy = 0, syy = 0;
        for (size_t j = 0; j < n; ++j) {
            const float dx = near[j][0] - mean[0], dy = near[j][1] - mean[1];
            sxx += dx * dx, sxy += dx * dy, syy += dy * dy;
        }
        // L'étalement des points le long de la droite, et en travers
        const float half = 0.5f * (sxx + syy), root = std::sqrt(0.25f * (sxx - syy) * (sxx - syy) + sxy * sxy);
        if (!(std::sqrt(std::max((half + root) / count, 0.f)) > 0.7f && std::sqrt(std::max((half - root) / count, 0.f)) < 0.1f)) return;
        const float angle = 0.5f * std::atan2(2 * sxy, sxx - syy);
        std::array<float, 2> normal{-std::sin(angle), std::cos(angle)};
        if (normal[0] * e.normal[0] + normal[1] * e.normal[1] < 0) normal = {-normal[0], -normal[1]};
        pixel.edge = {edgeOffset(normal, pixel.cover), normal};
    });
    return out;
}

// Du pixel (x, y) au bord dont (qx, qy) est le pixel le plus proche : la plus petite distance aux pixels de bord autour du pied de
// la perpendiculaire, exacte pour un bord droit
std::optional<float> sharpDistance(const SharpEdges& sharp, int x, int y, int qx, int qy, bool in)
{
    const SharpEdge* e = sharp.at(qx, qy);
    if (!e) return std::nullopt;
    std::optional<float> best = e->distance(static_cast<float>(x - qx), static_cast<float>(y - qy), in);
    if (!best) return best;
    const float away = e->offset + static_cast<float>(x - qx) * e->normal[0] + static_cast<float>(y - qy) * e->normal[1];
    const int fx = static_cast<int>(std::round(static_cast<float>(x) - away * e->normal[0])), fy = static_cast<int>(std::round(static_cast<float>(y) - away * e->normal[1]));
    for (int v = fy - 2; v <= fy + 2; ++v)
        for (int u = fx - 2; u <= fx + 2; ++u)
            if (const SharpEdge* o = sharp.at(u, v))
                if (const auto d = o->distance(static_cast<float>(x - u), static_cast<float>(y - v), in)) best = std::min(*best, *d);
    return best;
}

// distInside et distOutside d'un biseau ciselé ; reach : au-delà, la rampe est finie et la distance ne s'affine pas
std::pair<std::vector<float>, std::vector<float>> bevelDistances(const Map& s, float reach)
{
    const SharpEdges sharp = sharpEdges(s);
    if (sharp.pixels.empty()) return {distInside(s), distOutside(s, Metric::Euclidean)};
    reach += 2;
    const auto split = [&](uint32_t i) { return std::pair{static_cast<int>(i % static_cast<uint32_t>(s.w)), static_cast<int>(i / static_cast<uint32_t>(s.w))}; };
    auto [din, hole] = edtNearest([&](size_t i) { return !inside(s.v[i]); }, s.w, s.h, s.ox, s.oy);
    parallelRows(s.h, s.v.size(), [&, &din = din, &hole = hole](int y) {
        for (int x = 0; x < s.w; ++x) {
            const size_t i = static_cast<size_t>(y) * s.w + x;
            const float d = din[i];
            if (!inside(s.v[i])) {
                din[i] = -0.5f;
                continue;
            }
            if (const SharpEdge* e = sharp.get(i)) {
                din[i] = e->offset;
                continue;
            }
            din[i] = d - 0.5f;
            if (d > reach) continue;
            // Le pixel de bord voisin du pixel vide le plus proche, et le plus proche de celui-ci
            const auto [ox, oy] = split(hole[i]);
            int qx = -1, qy = 0, least = std::numeric_limits<int>::max();
            for (int v = oy - 1; v <= oy + 1; ++v)
                for (int u = ox - 1; u <= ox + 1; ++u)
                    if (const int far = (u - x) * (u - x) + (v - y) * (v - y); far < least && sharp.at(u, v)) qx = u, qy = v, least = far;
            if (qx >= 0)
                if (const auto fine = sharpDistance(sharp, x, y, qx, qy, true)) din[i] = std::min(din[i], *fine);
        }
    });
    auto [dout, near] = edtNearest([&](size_t i) { return inside(s.v[i]); }, s.w, s.h, s.ox, s.oy);
    parallelRows(s.h, s.v.size(), [&, &dout = dout, &near = near](int y) {
        for (int x = 0; x < s.w; ++x) {
            const size_t i = static_cast<size_t>(y) * s.w + x;
            const float d = dout[i];
            if (const SharpEdge* e = sharp.get(i)) {
                dout[i] = -e->offset;
                continue;
            }
            if (inside(s.v[i])) {
                dout[i] = -0.5f;
                continue;
            }
            const SharpEdge* e = sharp.get(near[i]);
            dout[i] = d - (e ? e->offset : std::min(s.v[near[i]], 1.f) - 0.5f);
            if (!e || d > reach) continue;
            const auto [qx, qy] = split(near[i]);
            if (const auto fine = sharpDistance(sharp, x, y, qx, qy, false)) dout[i] = *fine;
        }
    });
    return {std::move(din), std::move(dout)};
}

// Contours intérieurs et centrés, au chanfrein. Comme Photoshop, le bord lissé d'une courbe n'est placé que par sa couverture,
// sans chercher sa direction (PhotoCraft #26184)
std::vector<float> strokeInsideDistance(const Map& s, const std::vector<float>& coverage, bool raster)
{
    std::vector<float> seeds(s.v.size());
    eachRow(s.w, s.h, [&](size_t from, size_t to) {
        for (size_t i = from; i < to; ++i) {
            const float c = coverage.empty() ? 1.f : coverage[i];
            seeds[i] = !inside(s.v[i]) ? 0.f : c < 1 - kInsideEps ? c : kChamferInf;
        }
    });
    auto d = chamferFrom(std::move(seeds), s.w, s.h);
    eachRow(s.w, s.h, [&](size_t from, size_t to) {
        for (size_t i = from; i < to; ++i) {
            // L'intérieur translucide d'un calque de pixels prend aussi le contour.
            const float a = s.v[i];
            d[i] = !inside(a) ? -0.5f : (raster && a < 1 && d[i] > 1) ? 0.f : d[i] - 0.5f;
        }
    });
    return d;
}

bool strokeOutsideExact(float outW) { return outW >= 20.f; }

// Les angles francs gardent le chanfrein 5 × 5 même pour les contours larges (mires de 1 à 70 px) ; là où le pixel de bord le
// plus proche est lissé, un contour large prend la distance exacte, l'octogone du chanfrein s'y verrait. Le choix se fait point par
// point : un calcul par morceaux (updateEffectMaps) ne voit que son voisinage
std::vector<float> strokeOutsideDistance(const Map& s, const std::vector<float>& coverage, float width)
{
    std::vector<float> d = distOutside(s, Metric::Chamfer);
    if (!strokeOutsideExact(width) || coverage.empty()) return d;
    const auto [exact, near] = edtNearest([&](size_t i) { return inside(s.v[i]); }, s.w, s.h, s.ox, s.oy);
    eachRow(s.w, s.h, [&, &exact = exact, &near = near](size_t from, size_t to) {
        for (size_t i = from; i < to; ++i)
            if (!inside(s.v[i]) && coverage[near[i]] < 1 - kInsideEps) d[i] = exact[i] - 0.5f + (1 - std::min(s.v[near[i]], 1.f));
    });
    return d;
}

// Grossit la forme de r pixels (au chanfrein), en gardant son bord adouci
Map dilate(const Map& s, float r)
{
    if (r <= 0) return s;
    const std::vector<float> d = distOutside(s, Metric::Chamfer);
    Map out(s.w, s.h, 0);
    eachRow(s.w, s.h, [&](size_t from, size_t to) {
        for (size_t i = from; i < to; ++i) out.v[i] = d[i] < 0 ? std::min(s.v[i] + r, 1.f) : std::max(s.v[i], std::clamp(r + 0.5f - d[i], 0.f, 1.f));
    });
    return out;
}

// ---------------------------------------------------------------- contours et tables (PhotoCraft paint.rs)

using Lut = std::optional<std::vector<float>>;

float lutAt(const std::vector<float>& l, float v)
{
    const float x = std::clamp(v, 0.f, 1.f) * static_cast<float>(l.size() - 1);
    const size_t i = static_cast<size_t>(std::floor(x)), j = std::min(i + 1, l.size() - 1);
    return l[i] + (l[j] - l[i]) * (x - static_cast<float>(i));
}

// Table du contour (rien : linéaire)
Lut contourLut(const FxContour& c)
{
    if (c.linear()) return std::nullopt;
    std::vector<float> l(kLutLen);
    if (c.mixed.size() == c.points.size() && !c.mixed.empty()) {
        // Chaque suite de points entre deux angles est sa propre courbe (PhotoCraft contour_curve_lut)
        std::vector<std::pair<std::pair<float, float>, uint8_t>> sorted;
        for (size_t i = 0; i < c.points.size(); ++i) sorted.push_back({c.points[i], c.mixed[i]});
        std::ranges::stable_sort(sorted, {}, [](const auto& p) { return p.first.first; });
        sorted.erase(std::unique(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return std::abs(a.first.first - b.first.first) < 1e-6f; }), sorted.end());
        CurvePoints p;
        std::vector<uint8_t> flags;
        for (const auto& [point, corner] : sorted) p.push_back(point), flags.push_back(corner);
        const std::array<float, 256> s = hdrCurveSamples(p, flags);
        const std::vector<float> sv(s.begin(), s.end());
        for (int k = 0; k < kLutLen; ++k) l[static_cast<size_t>(k)] = lutAt(sv, static_cast<float>(k) / (kLutLen - 1));
        return l;
    }
    if (c.corners) {
        CurvePoints p = c.points;
        std::sort(p.begin(), p.end());
        for (int k = 0; k < kLutLen; ++k) {
            const float x = static_cast<float>(k) / (kLutLen - 1);
            float y = p.back().second;
            if (x <= p.front().first) y = p.front().second;
            else
                for (size_t i = 1; i < p.size(); ++i)
                    if (x <= p[i].first) {
                        const float u = p[i].first > p[i - 1].first ? (x - p[i - 1].first) / (p[i].first - p[i - 1].first) : 0;
                        y = p[i - 1].second + (p[i].second - p[i - 1].second) * u;
                        break;
                    }
            l[static_cast<size_t>(k)] = std::clamp(y, 0.f, 1.f);
        }
        return l;
    }
    const std::array<float, 256> s = curveSamples(c.points);
    const std::vector<float> sv(s.begin(), s.end());
    for (int k = 0; k < kLutLen; ++k) l[static_cast<size_t>(k)] = lutAt(sv, static_cast<float>(k) / (kLutLen - 1));
    return l;
}

// Table de l'élément Contour d'un biseau, selon son Étendue (rien : pas de contour ; PhotoCraft #25685). Le contour suit un
// profil qui passe le bord du calque à mi-hauteur : un biseau externe en gravit la moitié basse, un interne la moitié haute.
// L'Étendue est la part de ce profil que couvre le contour, comptée depuis le bout du biseau : au-delà il reste plat pour un
// biseau externe, il continue à sa première pente pour un interne. Un estampage, qui couvre les deux moitiés, l'ignore.
// Le relief Lisse est ce profil ; la rampe d'un ciseau n'en est qu'une moitié, y est placée puis étirée du double. Une table
// interne part de 0 : rien ne monte hors de la forme
Lut bevelContourLut(const Effect& b)
{
    constexpr float kSteps = kLutLen - 1, kMinRange = 1.f / 255, kMaxSlope = 64;
    if (!b.bevelContour) return std::nullopt;
    const Lut base = contourLut(b.bevelContourCurve);
    std::vector<float> out(kLutLen);
    const float range = std::isfinite(b.bevelRange) ? std::clamp(b.bevelRange, kMinRange, 1.f) : 1.f;
    const bool emboss = b.style == BevelStyle::Emboss || b.style == BevelStyle::PillowEmboss, half = b.technique != BevelTechnique::Smooth;
    if (emboss || (range >= 0.999f && (!half || !base))) {
        if (base) return base;
        for (int k = 0; k < kLutLen; ++k) out[static_cast<size_t>(k)] = static_cast<float>(k) / kSteps;
        return out;
    }
    const bool outer = b.style == BevelStyle::OuterBevel;
    const float y0 = base ? (*base)[0] : 0, slope0 = base ? std::clamp(((*base)[1] - (*base)[0]) * kSteps, -kMaxSlope, kMaxSlope) : 1;
    const auto eval = [&](float v) {
        const float w = !half ? v : outer ? v / 2 : 0.5f + v / 2, u = outer ? w / range : 1 - (1 - w) / range;
        const float y = u < 0 ? y0 + slope0 * u : base ? lutAt(*base, u) : std::min(u, 1.f);
        return half ? 2 * y : y;
    };
    const float start = outer ? 0 : eval(0);
    for (int k = 0; k < kLutLen; ++k) out[static_cast<size_t>(k)] = eval(static_cast<float>(k) / kSteps) - start;
    return out;
}

Map applyLut(Map m, const Lut& l)
{
    if (!l) return m;
    eachRow(m.w, m.h, [&](size_t from, size_t to) {
        for (size_t i = from; i < to; ++i) m.v[i] = lutAt(*l, m.v[i]);
    });
    return m;
}

// Transfert du satin : le contour lu depuis sa fin, |c(1 − v) − c(1)|
Lut satinLut(const FxContour& c)
{
    Lut l = contourLut(c);
    if (!l) return l;
    const float end = l->back();
    std::vector<float> out(l->size());
    for (size_t i = 0; i < l->size(); ++i) out[i] = std::abs((*l)[l->size() - 1 - i] - end);
    return out;
}

Lut rangedLut(const FxContour& c, float range)
{
    const Lut base = contourLut(c);
    range = std::isfinite(range) ? std::clamp(range, 0.01f, 1.f) : 1.f;
    if (range >= 0.999f) return base;
    std::vector<float> l(kLutLen);
    for (int k = 0; k < kLutLen; ++k) {
        const float v = std::min(static_cast<float>(k) / (kLutLen - 1) / range, 1.f);
        l[static_cast<size_t>(k)] = base ? lutAt(*base, v) : v;
    }
    return l;
}

float softerEdgeFloor(float size)
{
    if (const auto t = boxEndTaps(size); t && t->first < 0.999f * t->second) return t->first * t->first;
    return 0;
}

std::vector<float> softerEdgeLut(float size, float range)
{
    range = std::isfinite(range) ? std::clamp(range, 0.01f, 1.f) : 1.f;
    const float levels = std::round(range * 255) / 255, floor = softerEdgeFloor(size), full = levels * (1 - floor);
    std::vector<float> l(kLutLen);
    for (int k = 0; k < kLutLen; ++k) l[static_cast<size_t>(k)] = std::clamp((static_cast<float>(k) / (kLutLen - 1) - floor) / full, 0.f, 1.f);
    return l;
}

bool sampledGlow(const Effect& g, bool inner);

Lut glowLut(const Effect& g, bool inner)
{
    const bool softerEdge = g.contour.linear() && !g.precise && !g.center && g.spread == 0;
    if (softerEdge && !inner) return softerEdgeLut(g.size, g.range);
    if (softerEdge && g.size == 10 && std::abs(g.range - 0.01f) < 1e-6f) {
        const float end = tentKernel(g.size).second.back(), full = g.range + 0.75f * end;
        std::vector<float> l(kLutLen);
        for (int k = 0; k < kLutLen; ++k) l[static_cast<size_t>(k)] = std::clamp((static_cast<float>(k) / (kLutLen - 1) - end) / full, 0.f, 1.f);
        return l;
    }
    // Comme la rampe de « Plus flou » à contour linéaire, le contour lissé prend l'Étendue en niveaux de 8 bits entiers
    return rangedLut(g.contour, sampledGlow(g, inner) ? std::round(g.range * 255) / 255 : g.range);
}

std::pair<float, float> spreadSplit(float size, float spread) { return {std::round(size * spread), size * (1 - spread)}; }

float softerFullCoverage(float bw)
{
    const auto [r, t] = tentKernel(bw);
    if (r < 1) return 0;
    return t[static_cast<size_t>(r)] * t[static_cast<size_t>(2 * r - 1)];
}

// Lueur « Plus flou » depuis le contour, sans grossissement, à contour plat (qui peint dès la couverture 0) : le bord de sa
// portée est plein à la couverture 0,12 au-delà du plancher de la tente (PhotoCraft #15006, mesuré sur un bord droit aux
// tailles 2 à 10 : taille 4 « 255, 255, 133 », taille 10 « 255 ×5, 213, 127, 64, 21 »). Rend ce genou et le plancher ; de
// la taille 1 à 3, le genou est plafonné pour que le pixel voisin d'un pixel opaque peigne en entier, puis s'ouvre
std::pair<float, float> softerFlatKnee(float size)
{
    constexpr float kFull = 0.12f;
    const float floor = softerEdgeFloor(size);
    if (size >= 1 && size < 2) return {std::min(kFull, softerFullCoverage(size) - floor), floor};
    // Au-delà de la taille 10, le genou suit les relevés aux tailles 20 et 30 (PhotoCraft #15001)
    if (size > 10) return {size <= 20 ? std::lerp(kFull, 0.128f, (size - 10) / 10) : std::lerp(0.128f, 0.1234f, std::min((size - 20) / 10, 1.f)), floor};
    if (!(size >= 2 && size < 3)) return {kFull, floor};
    const float cap = std::min(kFull, softerFullCoverage(2) - softerEdgeFloor(2)), t = size - 2;
    return {cap + (kFull - cap) * t * t, floor * (1 - t)};
}

// Le transfert d'une lueur externe à contour personnalisé, plafonné par sa portée (PhotoCraft glow_paint_lut)
Lut glowPaintLut(const Effect& g, bool inner)
{
    Lut lut = glowLut(g, inner);
    if (inner || g.contour.linear() || !lut) return lut;
    const float range = std::isfinite(g.range) ? std::clamp(g.range, 0.01f, 1.f) : 1.f;
    // Contour plat : le même niveau, au-dessus de 0, à toute couverture. Un contour qui commence haut puis varie garde
    // la portée ordinaire, sinon sa bande extérieure serait coupée.
    const auto [low, high] = std::minmax_element(lut->begin(), lut->end());
    const bool softerFlat = !g.precise && !g.center && g.spread == 0 && *low > 0 && *high - *low <= 0.001f;
    float full = 0.12f, floorCov = 0;
    if (softerFlat) std::tie(full, floorCov) = softerFlatKnee(g.size);
    else if (!g.precise) full = softerFullCoverage(spreadSplit(g.size, g.spread).second);
    const float steps = kLutLen - 1;
    const float perCoverage = steps / std::max(1.f, std::floor(full * steps));
    // Le plancher en pas entiers de la table, arrondi vers le haut (la couverture du plancher même reste à 0)
    const float fl = std::ceil(floorCov * steps);
    const int floorSteps = std::isfinite(fl) && fl > 0 && fl < steps ? static_cast<int>(fl) : 0;
    std::vector<float> out(kLutLen);
    for (int k = 0; k < kLutLen; ++k) {
        const float v = static_cast<float>(k) / steps;
        const float reached = static_cast<float>(std::max(0, k - floorSteps)) / steps; // la couverture au-delà du plancher
        const float c = lutAt(*lut, v), linear = std::min(reached / range, 1.f);
        float edge = 0;
        if (reached > 0) {
            edge = perCoverage * reached;
            edge = std::isfinite(edge) ? std::clamp(edge, 0.f, 1.f) : 1.f;
        }
        out[static_cast<size_t>(k)] = std::min(c, std::max(edge, linear));
    }
    return out;
}

enum class NoiseKind { Standard, InnerEdge, OuterGlow };

void addNoise(Map& m, float amount, int x0, int y0, NoiseKind kind = NoiseKind::Standard)
{
    if (!std::isfinite(amount) || amount <= 0) return;
    const bool innerGlow = kind == NoiseKind::InnerEdge;
    if (innerGlow) amount = std::sqrt(amount);
    if (kind == NoiseKind::OuterGlow) amount = std::min(amount, 1.f);
    parallelRows(m.h, m.v.size(), [&](int y) {
        for (int x = 0; x < m.w; ++x) {
            float& v = m.v[static_cast<size_t>(y) * m.w + x];
            if (v <= 0) continue;
            const float n = dissolveNoise(x0 + x, y0 + y);
            if (kind == NoiseKind::OuterGlow) {
                // Grain additif borné par le curseur. Vers l'extérieur, le pic à 100 % vaut
                // environ v / 0,24 (PhotoCraft #24914) pour laisser s'éteindre la lueur.
                const float delta = amount * (2 * n - 1);
                const float gain = delta > 0 ? std::min(v * (1.f / 0.24f - 1), 1.f) : 1.f;
                v = std::clamp(v + gain * delta, 0.f, 1.f);
                continue;
            }
            if (v >= 0.95f) {
                v = std::clamp(v * (1 + (n - 0.5f) * 2 * amount), 0.f, 1.f);
                continue;
            }
            const float kill = std::min(amount * (1 - v) * (0.22f + 0.024f / v), 1.f);
            v = n < kill ? 0.f : std::clamp(v * (1 + amount * (2 * n - (innerGlow ? v : 0.f))), 0.f, 1.f);
        }
    });
}

// Décalage d'un effet éclairé depuis angle à distance (l'ombre s'éloigne de la lumière), en pixels entiers
std::pair<float, float> offset(float angle, float distance)
{
    const float a = angle * kPi / 180;
    return {std::round(-std::cos(a) * distance), std::round(std::sin(a) * distance)};
}

bool antiAliasedGeometry(float size, float spread)
{
    const auto [r, bw] = spreadSplit(size, spread);
    return r <= 0 && bw > 1;
}

// Contours prédéfinis de Photoshop, dans l'ordre de son sélecteur (le nom français de contours.inc sert de repère)
struct ContourPreset {
    const char* name;
    const char* key;
    CurvePoints points;
};
const std::vector<ContourPreset>& contourPresets()
{
    static const std::vector<ContourPreset> presets = {
#include "contours.inc"
    };
    return presets;
}
constexpr size_t kGaussianContour = 5, kRingContour = 7;

// Contour prédéfini reconnu à ses points : son nom suit la langue de l'interface
bool isPreset(const FxContour& c, size_t i) { return c.points == contourPresets()[i].points; }

// Décalage d'un tiers de pixel des effets lissés au contour Gaussienne (mesuré sur Photoshop par PhotoCraft)
float aaShift(bool on, const FxContour& c, float size, float spread)
{
    return on && isPreset(c, kGaussianContour) && antiAliasedGeometry(size, spread) ? -1.f / 3 : 0.f;
}

// Lueur externe « Plus flou » lissée au contour Gaussienne : son contour se lit en quatre points par pixel
bool sampledGlow(const Effect& g, bool inner)
{
    return !inner && !g.precise && g.antiAlias && isPreset(g.contour, kGaussianContour) && antiAliasedGeometry(g.size, g.spread);
}

// La moyenne du contour au centre des quatre quarts du pixel, eux-mêmes décalés d'un tiers de pixel vers le bas et la droite. Le
// contour n'est pas droit : il s'applique avant la moyenne, non après comme quand la forme était décalée (PhotoCraft #15302)
Map sampleGlow(const Map& m, const std::vector<float>& lut)
{
    constexpr std::array<float, 2> kTaps{1.f / 3 - 0.25f, 1.f / 3 + 0.25f};
    Map out(m.w, m.h, 0);
    out.ox = m.ox;
    out.oy = m.oy;
    const auto width = static_cast<size_t>(std::max(m.w, 0));
    const std::vector<float> none(width, 0.f); // sous la dernière ligne, rien
    parallelRows(m.h, m.v.size(), [&](int y) {
        const float* here = m.v.data() + static_cast<size_t>(y) * width;
        const float* below = y + 1 < m.h ? here + width : none.data();
        float* to = out.v.data() + static_cast<size_t>(y) * width;
        for (size_t x = 0; x < width; ++x) {
            const float a = here[x], b = x + 1 < width ? here[x + 1] : 0.f, c = below[x], d = x + 1 < width ? below[x + 1] : 0.f;
            if (a == b && a == c && a == d) {
                to[x] = lutAt(lut, a);
                continue;
            }
            float sum = 0;
            for (const float t : kTaps) {
                const float left = a + (c - a) * t, right = b + (d - b) * t;
                for (const float u : kTaps) sum += lutAt(lut, left + (right - left) * u);
            }
            to[x] = sum / 4;
        }
    });
    return out;
}

float satinAaShift(bool on, const FxContour& c, float size)
{
    return on && (isPreset(c, kGaussianContour) || isPreset(c, kRingContour)) && antiAliasedGeometry(size, 0) ? -1.f / 3 : 0.f;
}

Map shadowMap(const Map& shape, const Effect& s, const GlobalLight& light, bool inner, int ox, int oy)
{
    const float angle = s.globalLight ? light.angle : s.angle;
    const auto [dx, dy] = offset(angle, s.distance);
    const float aa = aaShift(s.antiAlias, s.contour, s.size, s.spread);
    Map m = inner ? shape.mapped([](float a) { return 1 - a; }).shifted(dx + aa, dy + aa, 1.f) : shape.shifted(dx + aa, dy + aa, 0.f);
    const auto [r, bw] = spreadSplit(s.size, s.spread);
    if (r > 0) m = dilate(m, r);
    if (inner && s.size == 1 && s.spread == 0) sizeOneBlur(m);
    else blur(m, bw);
    m = applyLut(std::move(m), contourLut(s.contour));
    addNoise(m, s.noise, ox, oy);
    if (inner) times(m, shape);
    return m;
}

// Lueur externe Précise : décalage par unité d'alpha manquant dans la forme, pour les seuls réglages mesurés
float preciseAlphaScale(const Effect& g, bool inner)
{
    const bool measured = !inner && g.precise && g.size == 5 && g.spread == 0 && g.range == 0.5f && g.contour.linear() && !g.antiAlias && g.noise == 0 &&
                          g.fill == FxFill::Color && g.blend == BlendMode::Normal;
    return measured ? 1.045f : 0.f;
}

// Part de ce décalage : entière si aucun voisin n'est plus opaque, nulle dès un huitième d'alpha de plus
float glowAlphaWeight(const Map& shape, int x, int y, float alpha)
{
    float hi = alpha;
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx) hi = std::max(hi, shape.get(x + dx, y + dy));
    const float t = std::clamp((hi - alpha) / 0.125f, 0.f, 1.f);
    return 1 - t * t * (3 - 2 * t);
}

// Réglages Précis de la lueur interne qui suivent l'alpha dans une forme translucide (PhotoCraft #14928)
bool preciseInnerAlpha(const Effect& g)
{
    return g.precise && !g.center && g.size == 5 && g.spread == 0 && g.range == 0.5f && g.contour.linear() && !g.antiAlias && g.noise == 0 &&
           g.fill == FxFill::Color && g.blend == BlendMode::Normal && g.opacity == 1;
}

// Part d'un pixel translucide qui suit la valeur du plateau plutôt que la pente depuis le bord : 1 dans un voisinage
// uniforme jusqu'à 50 % d'alpha, puis de moins en moins ; 0 pour un pixel isolé
float translucentPatch(const Map& shape, int x, int y, float alpha)
{
    int covered = 0;
    float low = alpha, high = alpha;
    for (int j = std::max(y - 1, 0); j < std::min(y + 2, shape.h); ++j)
        for (int i = std::max(x - 1, 0); i < std::min(x + 2, shape.w); ++i)
            if (const float a = shape.v[static_cast<size_t>(j) * shape.w + i]; a != 0) {
                ++covered;
                low = std::min(low, a);
                high = std::max(high, a);
            }
    if (covered < 4) return 0;
    constexpr float kSlack = 2.f / 255, kLimit = 0.25f;
    const float variation = std::clamp((high - low - kSlack) / (kLimit - kSlack), 0.f, 1.f);
    const float t = std::clamp(2 * alpha - 1, 0.f, 1.f); // rejoint la pente à pleine opacité, sans couture
    return (1 - variation) * (1 - t * t * (3 - 2 * t));
}

Map preciseInnerGlowMap(const Map& shape, const Effect& g)
{
    const std::vector<float> d = distInside(shape);
    const Lut lut = glowPaintLut(g, true);
    const float soft = g.size + 1;
    Map m(shape.w, shape.h, 0);
    eachRow(m.w, m.h, [&](size_t from, size_t to) {
        for (size_t i = from; i < to; ++i) {
            const float alpha = shape.v[i], di = d[i] + 0.5f;
            if (alpha == 0) continue;
            float v = di <= 0 ? 1.f : 0.5f * std::clamp(1 - di / soft, 0.f, 1.f);
            if (alpha < 1)
                v = std::lerp(v, 0.5f * (1 - (alpha + 1.f / 32) / soft),
                              translucentPatch(shape, static_cast<int>(i % static_cast<size_t>(shape.w)), static_cast<int>(i / static_cast<size_t>(shape.w)), alpha));
            m.v[i] = (lut ? lutAt(*lut, v) : v) * alpha;
        }
    });
    return m;
}

// Lissage de la lueur interne au contour Gaussienne : la lueur intégrée sur la surface de chaque pixel, soit les poids
// [1/8, 3/4, 1/8] dans chaque sens
Map integratePixels(const Map& m)
{
    Map out(m.w, m.h, 0);
    parallelFor(static_cast<size_t>(m.h), [&](size_t row) {
        const int y = static_cast<int>(row), top = std::max(y - 1, 0), bottom = std::min(y + 1, m.h - 1);
        const auto tap = [&](int x, int j) { return m.v[static_cast<size_t>(j) * m.w + x]; };
        for (int x = 0; x < m.w; ++x) {
            const int left = std::max(x - 1, 0), right = std::min(x + 1, m.w - 1);
            const float cardinal = tap(x, top) + tap(left, y) + tap(right, y) + tap(x, bottom);
            const float diagonal = tap(left, top) + tap(right, top) + tap(left, bottom) + tap(right, bottom);
            out.v[row * m.w + x] = (36 * tap(x, y) + 6 * cardinal + diagonal) / 64;
        }
    });
    return out;
}

Map glowMap(const Map& shape, const Effect& g, bool inner, int ox, int oy)
{
    if (inner && preciseInnerAlpha(g)) return preciseInnerGlowMap(shape, g);
    const Map src = inner ? shape.mapped([](float a) { return 1 - a; }) : shape;
    Map m;
    if (!g.precise && inner && !g.center && g.size == 1 && g.spread == 0) {
        m = src;
        sizeOneBlur(m);
    } else if (g.precise) {
        const std::vector<float> d = inner ? distInside(shape) : distOutside(src, Metric::Euclidean);
        // La partie pleine est comptée en pixels entiers, comme dans spreadSplit.
        const float solid = std::round(g.size * g.spread);
        const float soft = std::max(g.size + 1 - solid, 1e-3f), alphaScale = preciseAlphaScale(g, inner);
        // Au-delà de 50 % d'Étendue, une lueur externe à contour linéaire garde sa rampe jusque dans son Grossissement au lieu d'y
        // rester pleine (PhotoCraft #26288) ; en dessous, la table la sature déjà
        const float most = !inner && g.contour.linear() && solid > 0 && g.range > 0.5f ? 1.f : 0.5f;
        m = Map(shape.w, shape.h, 0);
        eachRow(m.w, m.h, [&](size_t from, size_t to) {
            for (size_t i = from; i < to; ++i) {
                float di = d[i] + 0.5f;
                if (const float a = shape.v[i]; alphaScale > 0 && di == 0 && a > 0 && a < 1)
                    di = (1 - a) * alphaScale * glowAlphaWeight(shape, static_cast<int>(i % static_cast<size_t>(shape.w)), static_cast<int>(i / static_cast<size_t>(shape.w)), a);
                m.v[i] = di <= solid && most < 1 ? 1.f : std::clamp(0.5f * (1 - (di - solid) / soft), 0.f, most);
            }
        });
    } else {
        const auto [r, bw] = spreadSplit(g.size, g.spread);
        m = dilate(src, r);
        // Un seul pixel reste après la grosseur entière : le même dégradé qu'à la taille 1 (PhotoCraft #26289)
        if (!inner && g.size - r == 1) sizeOneBlur(m);
        else blur(m, bw);
    }
    const Lut lut = glowPaintLut(g, inner);
    m = lut && sampledGlow(g, inner) ? sampleGlow(m, *lut) : applyLut(std::move(m), lut);
    if (inner && g.antiAlias && !g.precise && isPreset(g.contour, kGaussianContour)) m = integratePixels(m);
    if (inner && g.center) m = m.mapped([](float v) { return 1 - v; });
    const auto noise = !inner ? NoiseKind::OuterGlow : !g.precise && !g.center ? NoiseKind::InnerEdge : NoiseKind::Standard;
    addNoise(m, g.noise, ox, oy, noise);
    if (inner) times(m, shape);
    return m;
}

float satinDistance(const Effect& s) { return std::max(s.distance, 1.f); }

Map satinMap(const Map& shape, const Effect& s)
{
    const auto [dx, dy] = offset(s.angle, satinDistance(s));
    const float aa = satinAaShift(s.antiAlias, s.contour, s.size);
    Map a = shape.shifted(dx + aa, dy + aa, 0), b = shape.shifted(-dx + aa, -dy + aa, 0);
    if (s.size == 1) {
        sizeOneBlur(a);
        sizeOneBlur(b);
    } else {
        tent(a, s.size);
        tent(b, s.size);
    }
    Map m(shape.w, shape.h, 0);
    eachRow(m.w, m.h, [&](size_t from, size_t to) {
        for (size_t i = from; i < to; ++i) m.v[i] = std::abs(a.v[i] - b.v[i]);
    });
    m = applyLut(std::move(m), satinLut(s.contour));
    if (s.invert) m = m.mapped([](float v) { return 1 - v; });
    times(m, shape);
    return m;
}

// ---------------------------------------------------------------- biseau (PhotoCraft bevel.rs)

enum class BevelPaint { Inner, Outer, Both, OutsideStroke };
constexpr float kBevelHEps = 1e-5f;

struct BevelGeom {
    BevelPaint paint;
    float width, depth;
    bool pillow;
    float chiselSoft;
};

BevelGeom bevelGeom(const Effect& b)
{
    const float size = std::max(b.size, 1.f);
    const bool emboss = b.style == BevelStyle::Emboss || b.style == BevelStyle::PillowEmboss;
    const BevelPaint paint = b.style == BevelStyle::OuterBevel ? BevelPaint::Outer : emboss ? BevelPaint::Both : BevelPaint::Inner;
    const float width = emboss ? std::ceil(size / 2) : size;
    const bool smooth = b.technique == BevelTechnique::Smooth;
    return {paint, width, b.depth * (smooth ? width : size / 2) * (b.up ? 1.f : -1.f), b.style == BevelStyle::PillowEmboss,
            b.technique == BevelTechnique::ChiselSoft ? std::max(size / 4, 1.f) : 0.f};
}

float bevelChiselH(BevelPaint paint, float size, float din, float dout, bool soft)
{
    const float ramp = size + 1;
    switch (paint) {
    case BevelPaint::OutsideStroke:
    case BevelPaint::Outer:
        if (!soft) {
            const float top = (size + 2) / ramp;
            return dout > 0 ? std::clamp((size + 1.5f - dout) / ramp, 0.f, top) : top;
        }
        return dout > 0 ? 1 - std::clamp((dout + 0.5f) / ramp, 0.f, 1.f) : (size + 2) / ramp;
    case BevelPaint::Both: {
        const float half = size / 2 + 0.5f;
        return din > 0 ? 0.5f + 0.5f * std::clamp(din / half, 0.f, 1.f) : 0.5f - 0.5f * std::clamp(dout / half, 0.f, 1.f);
    }
    case BevelPaint::Inner:
        if (soft) return din > 0 ? std::clamp((din + 1.5f) / ramp, 0.f, (size + 2) / ramp) : 0.f;
        return din > 0 ? std::clamp((din + 0.5f) / ramp, 0.f, 1.f) : 0.f;
    }
    return 0;
}

// Contexte des motifs : origine du motif lié au calque
struct PatternPlace {
    float ax = 0, ay = 0, scale = 1, angle = 0;
};

// Couleurs non prémultipliées d'un motif, aux points du document
struct PatternPaint {
    const Pattern& pattern;
    PatternPlace place;
    std::optional<PatternTile> sampler;
    PatternPaint(const Pattern& p, const PatternPlace& at, const DocumentColor* to = nullptr) : pattern(p), place(at)
    {
        if (p.valid()) sampler.emplace(PatternTile::in(to, p.rgba, p.exact, p.width, p.height, at.scale, at.angle));
    }
    Px at(float x, float y) const
    {
        if (!sampler) return {0, 0, 0, 0};
        const std::array<float, 4> c = sampler->at(x - place.ax, y - place.ay);
        if (c[3] <= 0) return {0, 0, 0, 0};
        return {c[0] / c[3], c[1] / c[3], c[2] / c[3], std::min(c[3], 1.f)};
    }
};

// La texture mesurée sur Photoshop (PhotoCraft #14841) : biseau interne Lisse, sans contour ni flou
bool bevelTextureMeasured(const Effect& b, const BevelGeom& g)
{
    return b.style == BevelStyle::InnerBevel && g.paint == BevelPaint::Inner && b.technique == BevelTechnique::Smooth && !b.bevelContour && b.soften < 1;
}

Map bevelHeight(const Map& shape, const Effect& b, const BevelGeom& g, Rect rect, const PatternPlace& place)
{
    const float size = std::max(b.size, 1.f);
    Map h;
    if (b.technique == BevelTechnique::Smooth) {
        h = shape;
        tent(h, g.width);
    } else {
        // Distances au bord, placé par la couverture des pixels du bord
        const auto [din, dout] = bevelDistances(shape, size);
        const bool soft = g.chiselSoft > 0;
        h = Map(shape.w, shape.h, 0);
        eachRow(h.w, h.h, [&, &din = din, &dout = dout](size_t from, size_t to) {
            for (size_t i = from; i < to; ++i) h.v[i] = bevelChiselH(g.paint, size, din[i], dout[i], soft);
        });
        if (soft && g.paint == BevelPaint::Both) tent(h, g.chiselSoft);
    }
    h = applyLut(std::move(h), bevelContourLut(b));
    if (b.texture && b.pattern.valid()) {
        // Mesurée, la texture a la pente du biseau, ses clairs en creux ; agrandie, elle est lue à l'indice entier de chaque
        // pixel, comme l'Incrustation de motif
        const bool measured = bevelTextureMeasured(b, g);
        const float shift = measured && place.scale > 1 ? 0.5f * (place.scale - 1) : 0.f;
        const float unit = measured ? -1.f : std::abs(b.depth) > 1e-6f ? std::max(std::abs(g.depth / b.depth), 1e-3f) : std::max(g.width, 1.f);
        const float k = b.textureDepth / unit;
        const PatternPaint texture(b.pattern, place);
        parallelRows(h.h, h.v.size(), [&](int y) {
            for (int x = 0; x < h.w; ++x) {
                const Px p = texture.at(rect.x + x + 0.5f + shift, rect.y + y + 0.5f + shift);
                const float l = (0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2]) * p[3];
                h.v[static_cast<size_t>(y) * h.w + x] += k * (b.textureInvert ? 1 - l : l);
            }
        });
    }
    if (b.soften >= 1) tent(h, b.soften);
    return h;
}

// Cartes des tons clairs et foncés du biseau
std::pair<std::vector<Map>, BevelPaint> bevelMaps(const Map& shape, const Effect& b, const GlobalLight& light, Rect rect, const PatternPlace& place)
{
    const BevelGeom g = bevelGeom(b);
    const Map hmap = bevelHeight(shape, b, g, rect, place);
    const float angle = b.globalLight ? light.angle : b.angle, altitude = b.globalLight ? light.altitude : b.altitude;
    const float sa = std::sin(angle * kPi / 180), ca = std::cos(angle * kPi / 180);
    const float se = std::sin(altitude * kPi / 180), ce = std::cos(altitude * kPi / 180);
    const float lv[3] = {ca * ce, -sa * ce, se};
    const bool reachPast = g.paint == BevelPaint::Both || (g.paint == BevelPaint::Outer && b.technique != BevelTechnique::Smooth);
    const auto onBevel = [&](long x, long y) {
        if (hmap.get(x, y) > kBevelHEps) return true;
        if (!reachPast) return false;
        return hmap.get(x + 1, y) > kBevelHEps || hmap.get(x - 1, y) > kBevelHEps || hmap.get(x, y + 1) > kBevelHEps || hmap.get(x, y - 1) > kBevelHEps;
    };
    // Texture mesurée : la pente se lit sur trois pixels de large, plus faible où deux bords du motif se croisent
    const bool wide = b.texture && b.pattern.valid() && bevelTextureMeasured(b, g);
    const auto across = [&](long x, long y) { return (hmap.get(x, y - 1) + hmap.get(x, y) + hmap.get(x, y + 1)) / 3; };
    const auto down = [&](long x, long y) { return (hmap.get(x - 1, y) + hmap.get(x, y) + hmap.get(x + 1, y)) / 3; };
    const Lut gloss = contourLut(b.gloss);
    const bool noShadow = g.paint == BevelPaint::Inner && se <= 1e-3f; // éclairé à l'horizon, il n'a pas d'ombre (PhotoCraft #25690)
    const auto shade = [&](float depth, bool outer) {
        Map hi(shape.w, shape.h, 0), sh(shape.w, shape.h, 0);
        parallelRows(shape.h, shape.v.size(), [&](long y) {
            for (long x = 0; x < shape.w; ++x) {
                const size_t i = static_cast<size_t>(y) * shape.w + x;
                const float gx = (wide ? across(x + 1, y) - across(x - 1, y) : hmap.get(x + 1, y) - hmap.get(x - 1, y)) * 0.5f * depth;
                const float gy = (wide ? down(x, y + 1) - down(x, y - 1) : hmap.get(x, y + 1) - hmap.get(x, y - 1)) * 0.5f * depth;
                const float len = std::sqrt(gx * gx + gy * gy + 1);
                const float s = (-gx * lv[0] - gy * lv[1] + lv[2]) / len;
                const float region = !outer ? shape.v[i] : static_cast<float>(shape.v[i] < 1 - kInsideEps && onBevel(x, y));
                const float k = (gloss ? lutAt(*gloss, s) : s) - se;
                if (k > 0) hi.v[i] = std::clamp(k / std::max(1 - se, 1e-3f), 0.f, 1.f) * region;
                else if (!noShadow) sh.v[i] = std::clamp(-k / std::max(se, 1e-3f), 0.f, 1.f) * region;
            }
        });
        return std::pair{std::move(hi), std::move(sh)};
    };
    const auto both = [](Map a, Map b) { // sans copie : ce sont de grandes cartes
        std::vector<Map> v;
        v.push_back(std::move(a));
        v.push_back(std::move(b));
        return v;
    };
    if (g.paint != BevelPaint::Both) {
        auto [hi, sh] = shade(g.depth, g.paint == BevelPaint::Outer);
        return {both(std::move(hi), std::move(sh)), g.paint};
    }
    auto [hi, sh] = shade(g.depth, false);
    auto [ho, so] = shade(g.pillow ? -g.depth : g.depth, true);
    const auto mix = [&](const Map& a, const Map& o) {
        Map m(a.w, a.h, 0);
        eachRow(m.w, m.h, [&](size_t from, size_t to) {
            for (size_t i = from; i < to; ++i) {
                const float s = shape.v[i];
                m.v[i] = (inside(s) ? a.v[i] : 0.f) + o.v[i] * (1 - std::min(s, 1.f));
            }
        });
        return m;
    };
    return {both(mix(hi, ho), mix(sh, so)), BevelPaint::Both};
}

// ---------------------------------------------------------------- peinture

// Le dégradé d'un effet tel que Photoshop l'affiche : méthode, lissage et milieux appliqués, transparence comprise
struct EffectRamp {
    std::vector<std::pair<float, Rgb>> stops;
    std::vector<std::pair<float, float>> opacity;
    explicit EffectRamp(const FillContent& f)
        : stops(bakeGradientColors(f.stops, f.midpoints, f.smoothness, f.method)), opacity(bakeGradientOpacity(f.opacity, f.opacityMidpoints, f.smoothness, f.method))
    {
    }
    Px at(float t) const
    {
        Px c{t, t, t, 1};
        if (!stops.empty()) {
            const auto [k, u] = find(stops, t);
            for (size_t i = 0; i < 3; ++i) c[i] = stops[k].second[i] + (stops[k + (u > 0)].second[i] - stops[k].second[i]) * u;
        }
        if (!opacity.empty()) {
            const auto [k, u] = find(opacity, t);
            c[3] = opacity[k].second + (opacity[k + (u > 0)].second - opacity[k].second) * u;
        }
        return c;
    }

private:
    // L'arrêt avant t, et la place de t (0 à 1) vers le suivant
    template <class T> static std::pair<size_t, float> find(const std::vector<std::pair<float, T>>& v, float t)
    {
        if (!(t > v.front().first)) return {0, 0};
        for (size_t k = 1; k < v.size(); ++k)
            if (t <= v[k].first) return {k - 1, v[k].first > v[k - 1].first ? (t - v[k - 1].first) / (v[k].first - v[k - 1].first) : 0};
        return {v.size() - 1, 0};
    }
};

// color(i) × couverture m dans dst, dans ce mode, à cette opacité
template <class F> void paint(Buf& dst, const Map& m, F color, BlendMode blend, float opacity)
{
    const int w = std::max(dst.rect.w, 1);
    for (size_t i = 0; i < dst.px.size(); ++i) {
        const float a = m.v[i] * opacity;
        if (a <= 0) continue;
        const Px c = color(i);
        if (blend == BlendMode::Dissolve) {
            if (dissolveNoise(dst.rect.x + static_cast<int>(i % w), dst.rect.y + static_cast<int>(i / w)) < c[3] * a)
                dst.px[i] = compositePx(BlendMode::Normal, dst.px[i], {c[0], c[1], c[2], 1});
            continue;
        }
        dst.px[i] = compositePx(blend, dst.px[i], {c[0], c[1], c[2], c[3] * a});
    }
}

void paintColor(Buf& dst, const Map& m, const Rgb& c, BlendMode blend, float opacity)
{
    paint(dst, m, [&](size_t) { return Px{c[0], c[1], c[2], 1}; }, blend, opacity);
}

// Remplissage d'un effet (couleur, dégradé sur le cadre frame, motif)
// Simuler : même grain pour une incrustation et les contours, y compris Forme éclatée.
// Le repère du document assure la continuité d'une tuile à l'autre.
Px ditherGradient(Px c, int x, int y)
{
    const float noise = fillDither(x, y);
    const float q = exactPaint ? exactPaint->quantum : 255.f;
    for (size_t k = 0; k < 3; ++k) {
        const float v = exactPaint ? std::clamp(c[k] + noise / 255, 0.f, 1.f) : std::clamp(c[k] * 255 + noise, 0.f, 255.f);
        c[k] = q > 0 ? std::floor((exactPaint ? v * q : v) + 0.5f) / q : v;
    }
    return c;
}

void paintFill(Buf& dst, const Map& m, const Effect& e, FxFill fill, Rect frame, const PatternPlace& place, BlendMode blend, float opacity)
{
    const int w = std::max(dst.rect.w, 1);
    const bool overlay = e.kind == FxKind::GradientOverlay;
    switch (fill) {
    case FxFill::Color: paintColor(dst, m, e.color, blend, opacity); return;
    case FxFill::Gradient: {
        const EffectRamp ramp(e.gradient);
        paint(dst, m,
              [&](size_t i) {
                  const int x = dst.rect.x + static_cast<int>(i % w), y = dst.rect.y + static_cast<int>(i / w);
                  const auto c = ramp.at(fillGradientPosition(e.gradient, frame, x + 0.5f, y + 0.5f, overlay));
                  return e.gradient.dither ? ditherGradient(c, x, y) : c;
              },
              blend, opacity);
        return;
    }
    case FxFill::Pattern: {
        const PatternPaint pattern(e.pattern, place, exactPaint ? exactPaint->document : nullptr);
        paint(dst, m,
              [&](size_t i) {
                  const Px p = pattern.at(dst.rect.x + static_cast<int>(i % w) + 0.5f, dst.rect.y + static_cast<int>(i / w) + 0.5f);
                  if (!exactPaint || p[3] <= 0 || pattern.sampler->converted()) return p;
                  const Rgb c = exactPaint->color({p[0], p[1], p[2]}, nullptr);
                  return Px{c[0], c[1], c[2], p[3]};
              },
              blend, opacity);
        return;
    }
    }
}

// Lueur : un dégradé suit la lueur (position 1 − v), opaque dès la force range² ; celui d'une lueur interne colore
// toute la forme (whole). Variation : chaque pixel déplace sa position, dans le seul cas mesuré par PhotoCraft (mode
// Normal, ni Grossi ni Bruit, contour linéaire ; pour une lueur interne, Plus flou depuis le contour, #14925). Rien ne
// bouge à la fin du dégradé : l'intérieur d'une lueur interne garde le dernier point
void paintGlow(Buf& dst, const Map& m, const Effect& g, Rect frame, const PatternPlace& place, const Map* whole = nullptr)
{
    if (g.fill != FxFill::Gradient) return paintFill(dst, m, g, g.fill, frame, place, g.blend, g.opacity);
    const float r = std::isfinite(g.range) ? std::clamp(g.range, 0.01f, 1.f) : 1.f, gain = 1 / (r * r);
    const Map strength = whole ? *whole : m.mapped([gain](float v) { return std::min(v * gain, 1.f); });
    const bool scatter = (!whole || (!g.precise && !g.center)) && g.blend == BlendMode::Normal && g.spread <= 0 && g.noise <= 0 && g.contour.linear() && std::isfinite(g.jitter);
    const float jitter = scatter ? std::clamp(g.jitter, 0.f, 1.f) : 0.f;
    const int w = std::max(dst.rect.w, 1);
    const EffectRamp ramp(g.gradient);
    paint(dst, strength,
          [&](size_t i) {
              const float t = 1 - std::clamp(m.v[i], 0.f, 1.f);
              Px c = ramp.at(t);
              if (jitter > 0 && t < 1) { // axes échangés : le grain ne suit pas celui de Fondu
                  const float n = dissolveNoise(dst.rect.y + static_cast<int>(i) / w, dst.rect.x + static_cast<int>(i) % w);
                  const Px moved = ramp.at(std::clamp(t + jitter * (2 * n - 1), 0.f, 1.f));
                  c = {moved[0], moved[1], moved[2], c[3]}; // les couleurs se dispersent, l'opacité reste (#14949)
              }
              return c;
          },
          g.blend, g.opacity);
}

// Forme éclatée : position du dégradé selon la distance au bord extérieur du contour (mesurée par PhotoCraft)
constexpr std::pair<float, float> kBurstRun[20] = {{0.5f, 0},     {1.5f, 2},     {2.5f, 6},     {3.5f, 16},    {4.5f, 27},   {5.5f, 39},   {6.5f, 53},
                                                   {7.5f, 66},    {8.5f, 79},    {9.5f, 93},    {10.5f, 106},  {11.5f, 121}, {12.5f, 136}, {13.5f, 152},
                                                   {14.5f, 168},  {15.5f, 184},  {16.5f, 200},  {17.5f, 215},  {18.5f, 230}, {19.5f, 243}};
constexpr std::pair<float, float> kBurstCenter[10] = {{0.5f, 0},  {1.5f, 1},  {2.5f, 5},  {3.5f, 14}, {4.5f, 24},
                                                      {5.5f, 36}, {6.5f, 48}, {7.5f, 60}, {8.5f, 74}, {9.5f, 86}};

float shapeBurstT(float e, float width, bool center)
{
    const std::pair<float, float>* table = center ? kBurstCenter : kBurstRun;
    const size_t n = center ? 10 : 20;
    const float at = std::max(0.f, e / std::max(width, 1e-3f) * 20);
    float t;
    size_t i = 0;
    while (i < n && table[i].first < at) ++i;
    if (i == 0) t = table[0].second;
    else if (i < n) t = table[i - 1].second + (table[i].second - table[i - 1].second) * (at - table[i - 1].first) / (table[i].first - table[i - 1].first);
    else t = table[n - 1].second + (table[n - 1].second - table[n - 2].second) * (at - table[n - 1].first) / (table[n - 1].first - table[n - 2].first);
    return std::clamp(t / 255, 0.f, 1.f);
}

std::pair<float, float> strokeWidths(const Effect& st)
{
    switch (st.position) {
    case StrokePosition::Outside: return {0.f, st.size};
    case StrokePosition::Inside: return {st.size, 0.f};
    case StrokePosition::Center: return {st.size / 2, st.size / 2};
    }
    return {0.f, 0.f};
}

bool burst(const Effect& st) { return st.fill == FxFill::Gradient && st.shapeBurst; }

// Contour 8 bits sur un bord franc (série 36). L'épaisseur fixe le
// coût de chaque pas avant propagation. Un contour centré partage la
// portée en deux, y compris pour les épaisseurs impaires.
std::vector<uint8_t> strokeBand8(const Map& shape, const Effect& st)
{
    constexpr int full = 255 * 256;
    const int sides = st.position == StrokePosition::Center ? 2 : 1;
    const int limit = full / sides;
    const double scale = double(full) / (static_cast<int>(st.size) + sides);
    const auto cost = [scale](double distance) { return static_cast<float>(std::floor(scale * distance)); };
    const std::array<float, 3> costs{cost(1), cost(std::sqrt(2.)), cost(std::sqrt(5.))};
    const int step = static_cast<int>(costs[0]);
    std::vector<uint8_t> band(shape.v.size());
    const auto paint = [&](bool inner) {
        std::vector<float> distance(shape.v.size());
        eachRow(shape.w, shape.h, [&](size_t from, size_t to) {
            for (size_t i = from; i < to; ++i) distance[i] = inside(shape.v[i]) == inner ? static_cast<float>(limit) : 0.f;
        });
        distance = chamferFrom(std::move(distance), shape.w, shape.h, nullptr, costs);
        eachRow(shape.w, shape.h, [&](size_t from, size_t to) {
            for (size_t i = from; i < to; ++i) {
                if (inside(shape.v[i]) != inner) continue;
                const int left = limit - static_cast<int>(distance[i]);
                const int alpha = std::min(255, (left * 255 + step - 1) / step);
                band[i] = static_cast<uint8_t>(alpha);
            }
        });
    };
    if (st.position != StrokePosition::Outside) paint(true);
    if (st.position != StrokePosition::Inside) paint(false);
    return band;
}

void replaceUnderStroke(Px& pixel, const Px* backdrop, const Px& paint, float coverage)
{
    if (paint[3] <= 0) return;
    const float cov = std::clamp(coverage, 0.f, 1.f);
    const float kept = pixel[3] * (1 - cov);
    // Si le dessous est déjà dans le pixel, la partie transparente du contour le révèle.
    const float bg = backdrop ? (*backdrop)[3] * std::max(0.f, cov - paint[3]) : 0;
    const float alpha = kept + bg + paint[3];
    for (int c = 0; c < 3; ++c) pixel[c] = (pixel[c] * kept + (backdrop ? (*backdrop)[c] * bg : 0) + paint[c] * paint[3]) / alpha;
    pixel[3] = std::min(alpha, 1.f);
}

float outlineShare(float cov, float l)
{
    const float outside = std::max(1 - std::clamp(cov, 0.f, 1.f), 0.f);
    if (outside <= 1e-6f) return 0;
    const float rest = 1 - std::clamp(l, 0.f, 1.f);
    return rest <= 1e-6f ? 1.f : std::min(outside / rest, 1.f);
}

Map relativeToShape(const Map& m, const Map& shape)
{
    Map o(m.w, m.h, 0);
    for (size_t i = 0; i < m.v.size(); ++i) o.v[i] = inside(shape.v[i]) ? std::min(m.v[i] / shape.v[i], 1.f) : 0.f;
    return o;
}

bool blendsInside(const LayerStyle& st)
{
    const auto blends = [](BlendMode m) { return m != BlendMode::Normal; };
    bool strokesIn = false, anyStroke = false;
    for (const Effect& e : st.items)
        if (e.enabled && e.kind == FxKind::Stroke) {
            anyStroke = true;
            strokesIn = strokeWidths(e).second <= 0;
            if (!strokesIn) break;
        }
    strokesIn = anyStroke && strokesIn;
    for (const Effect& e : st.items) {
        if (!e.enabled) continue;
        switch (e.kind) {
        case FxKind::ColorOverlay:
        case FxKind::GradientOverlay:
        case FxKind::PatternOverlay:
        case FxKind::Satin:
        case FxKind::InnerGlow:
        case FxKind::InnerShadow:
            if (blends(e.blend)) return true;
            break;
        case FxKind::Stroke:
            if (strokeWidths(e).first > 0 && blends(e.blend)) return true;
            break;
        case FxKind::BevelEmboss: {
            const bool inner = e.style == BevelStyle::StrokeEmboss ? strokesIn : bevelGeom(e).paint == BevelPaint::Inner;
            if (inner && (blends(e.blend) || blends(e.shadowBlend))) return true;
            break;
        }
        default: break;
        }
    }
    return false;
}

Px toStraight(const uint8_t* p)
{
    if (p[3] == 0) return {0, 0, 0, 0};
    const float a = p[3] / 255.f;
    return {p[0] / 255.f / a, p[1] / 255.f / a, p[2] / 255.f / a, a};
}

void toPremul(const Px& c, uint8_t* p)
{
    const float a = std::clamp(c[3], 0.f, 1.f);
    for (int k = 0; k < 3; ++k) p[k] = static_cast<uint8_t>(std::lround(std::clamp(c[k], 0.f, 1.f) * a * 255));
    p[3] = static_cast<uint8_t>(std::lround(a * 255));
}

// Les cartes des effets, calculées sur un rectangle
struct EffectFields {
    std::vector<std::vector<Map>> per;
    std::vector<BevelPaint> bevelPaint;
    std::vector<float> din, dout, doutExact;       // distances au bord des contours
    std::vector<std::vector<uint8_t>> strokeBands; // une couverture par contour à bord franc, dans l'ordre des contours
};

// Celles d'une tuile, prêtes à peindre (voir EffectMaps)
struct Maps : EffectMaps, EffectFields {
    Rect area;
    std::vector<Effect> effects; // effets actifs, dégradés cuits
    Map shape;
    std::optional<Rect> strokeBox; // rectangle de la forme, masques compris, où s'étend un contour en dégradé (tampons flottants)
    std::vector<float> cover;      // EffectShape::Line : ce que le tracé couvre de chaque pixel, sans l'opacité du trait
};

// Une carte gardée par tuiles, sur la grille du document : deux versions d'une carte partagent les tuiles que rien n'a changées
template <class T> class TiledMap {
public:
    struct Block {
        std::vector<T> v;
        // Pour une forme : ce qu'elle couvre (document), sa part au-dessus de kInsideEps, et si elle ne vaut que 0 ou 1
        Rect filled, inside;
        bool sharp = true;
    };
    TiledMap() = default;
    explicit TiledMap(T outside) : outside_(outside) {}
    bool valid() const { return valid_; }

    // values : la carte sur area ; elle vaut outside ailleurs
    static TiledMap split(const std::vector<T>& values, Rect area, T outside, bool measure = false)
    {
        return TiledMap(outside).patched(values, area, area, area, measure);
    }
    // La même, avec dans part les valeurs de values (qui couvrent window), sur les tuiles de area
    TiledMap patched(const std::vector<T>& values, Rect window, Rect part, Rect area, bool measure = false) const
    {
        TiledMap next(outside_);
        next.valid_ = true;
        next.x0_ = floorDiv(area.x, kTile);
        next.y0_ = floorDiv(area.y, kTile);
        next.nx_ = area.empty() ? 0 : floorDiv(area.right() - 1, kTile) + 1 - next.x0_;
        next.ny_ = area.empty() ? 0 : floorDiv(area.bottom() - 1, kTile) + 1 - next.y0_;
        next.blocks_.resize(static_cast<size_t>(next.nx_) * static_cast<size_t>(next.ny_));
        parallelFor(next.blocks_.size(), [&](size_t n) {
            const int bx = next.x0_ + static_cast<int>(n % static_cast<size_t>(next.nx_)), by = next.y0_ + static_cast<int>(n / static_cast<size_t>(next.nx_));
            auto& block = next.blocks_[n];
            block = at(bx, by);
            const Rect mine{bx * kTile, by * kTile, kTile, kTile}, here = mine.intersected(part);
            if (here.empty()) return;
            const auto row = [&](int y) { return values.data() + static_cast<size_t>(y - window.y) * static_cast<size_t>(window.w) + (here.x - window.x); };
            // Une tuile qui ne vaut que outside n'est pas gardée
            if (!block) {
                bool plain = true;
                for (int y = here.y; plain && y < here.bottom(); ++y) plain = std::all_of(row(y), row(y) + here.w, [this](T v) { return v == outside_; });
                if (plain) return;
            }
            auto fresh = std::make_shared<Block>();
            if (block) fresh->v = block->v;
            else fresh->v.assign(static_cast<size_t>(kTile) * kTile, outside_);
            for (int y = here.y; y < here.bottom(); ++y) std::copy_n(row(y), here.w, fresh->v.data() + static_cast<size_t>(y - mine.y) * kTile + (here.x - mine.x));
            if (measure) measured(*fresh, mine);
            block = std::move(fresh);
        });
        return next;
    }
    static TiledMap like(Rect area, T outside) // la même grille, sans rien encore
    {
        return TiledMap(outside).patched({}, area, {}, area);
    }
    size_t count() const { return blocks_.size(); }
    Rect tile(size_t n) const
    {
        const auto nx = static_cast<size_t>(nx_);
        return {(x0_ + static_cast<int>(n % nx)) * kTile, (y0_ + static_cast<int>(n / nx)) * kTile, kTile, kTile};
    }
    // Les valeurs de here, dans la tuile n, lues dans values qui couvre window ; à une tuile par fil
    void put(size_t n, Rect here, const std::vector<T>& values, Rect window)
    {
        const Rect mine = tile(n);
        auto fresh = std::make_shared<Block>();
        fresh->v.assign(static_cast<size_t>(kTile) * kTile, outside_);
        for (int y = here.y; y < here.bottom(); ++y)
            std::copy_n(values.data() + static_cast<size_t>(y - window.y) * static_cast<size_t>(window.w) + (here.x - window.x), here.w,
                        fresh->v.data() + static_cast<size_t>(y - mine.y) * kTile + (here.x - mine.x));
        blocks_[n] = std::move(fresh);
    }
    void put(size_t n, std::shared_ptr<const Block> block) { blocks_[n] = std::move(block); }
    // Pour une forme : ne vaut-elle sur r que 1 (1), que des valeurs qui ne comptent pas (0), ou autre chose (-1) ?
    int plain(Rect r, Rect area) const
    {
        const Rect known = r.intersected(area);
        int found = -2;
        for (int by = floorDiv(known.y, kTile); by * kTile < known.bottom(); ++by)
            for (int bx = floorDiv(known.x, kTile); bx * kTile < known.right(); ++bx) {
                const auto block = at(bx, by);
                const Rect here = Rect{bx * kTile, by * kTile, kTile, kTile}.intersected(known);
                const int now = !block || block->inside.intersected(here).empty() ? 0 : block->sharp && full(*block, here, {bx * kTile, by * kTile, kTile, kTile}) ? 1 : -1;
                if (now < 0 || (found >= 0 && found != now)) return -1;
                found = now;
            }
        return std::max(found, 0);
    }
    // Les valeurs sur r, ligne par ligne ; outside hors de area
    void read(Rect r, Rect area, T* out) const
    {
        const Rect known = r.intersected(area);
        if (known != r) std::fill_n(out, static_cast<size_t>(r.w) * static_cast<size_t>(r.h), outside_);
        if (known.empty()) return;
        for (int by = floorDiv(known.y, kTile); by * kTile < known.bottom(); ++by)
            for (int bx = floorDiv(known.x, kTile); bx * kTile < known.right(); ++bx) {
                const Rect mine{bx * kTile, by * kTile, kTile, kTile}, here = mine.intersected(known);
                const auto block = at(bx, by);
                for (int y = here.y; y < here.bottom(); ++y) {
                    T* const to = out + static_cast<size_t>(y - r.y) * static_cast<size_t>(r.w) + (here.x - r.x);
                    if (block) std::copy_n(block->v.data() + static_cast<size_t>(y - mine.y) * kTile + (here.x - mine.x), here.w, to);
                    else std::fill_n(to, here.w, outside_);
                }
            }
    }
    template <class F> void each(F f) const // les tuiles gardées
    {
        for (const auto& b : blocks_)
            if (b) f(*b);
    }

private:
    std::shared_ptr<const Block> at(int bx, int by) const
    {
        bx -= x0_, by -= y0_;
        return bx < 0 || by < 0 || bx >= nx_ || by >= ny_ ? nullptr : blocks_[static_cast<size_t>(by) * static_cast<size_t>(nx_) + static_cast<size_t>(bx)];
    }
    static bool full(const Block& b, Rect here, Rect mine)
    {
        if (b.inside.intersected(here) != here) return false;
        for (int y = here.y; y < here.bottom(); ++y) {
            const T* const row = b.v.data() + static_cast<size_t>(y - mine.y) * kTile + (here.x - mine.x);
            if (!std::all_of(row, row + here.w, [](T v) { return v == T{1}; })) return false;
        }
        return true;
    }
    static void measured(Block& b, Rect mine)
    {
        int x0[2] = {kTile, kTile}, y0[2] = {kTile, kTile}, x1[2] = {0, 0}, y1[2] = {0, 0};
        for (int y = 0; y < kTile; ++y) {
            const T* const row = b.v.data() + static_cast<size_t>(y) * kTile;
            for (int k = 0; k < 2; ++k) {
                const T low = k ? static_cast<T>(kInsideEps) : T{};
                const auto covered = [low](T v) { return v > low; };
                const auto first = static_cast<int>(std::find_if(row, row + kTile, covered) - row);
                if (first == kTile) continue;
                int last = kTile;
                while (!covered(row[last - 1])) --last;
                x0[k] = std::min(x0[k], first), x1[k] = std::max(x1[k], last);
                y0[k] = std::min(y0[k], y), y1[k] = y + 1;
            }
            b.sharp = b.sharp && std::all_of(row, row + kTile, [](T v) { return v == T{0} || v == T{1}; });
        }
        const auto box = [&](int k) { return x0[k] < x1[k] ? Rect{mine.x + x0[k], mine.y + y0[k], x1[k] - x0[k], y1[k] - y0[k]} : Rect{}; };
        b.filled = box(0);
        b.inside = box(1);
    }

    T outside_{};
    bool valid_ = false;
    int x0_ = 0, y0_ = 0, nx_ = 0, ny_ = 0; // en tuiles
    std::vector<std::shared_ptr<const Block>> blocks_;
};

// Hors de la zone, la distance est grande et la couverture est nulle
constexpr float kOutsideDistance = 1e9f;

// Les cartes du calque entier
struct LayerMaps : EffectMaps {
    Rect area, frame;
    GlobalLight light;
    std::vector<Effect> effects;
    bool colored = false, raster = true;
    bool whole = false;  // la forme des contours s'arrête à la zone de travail : à refaire en entier
    bool binary = false; // contours à bord franc
    std::optional<Rect> strokeBox;
    std::vector<BevelPaint> bevelPaint;
    TiledMap<float> shape;
    std::vector<std::vector<TiledMap<float>>> per;
    TiledMap<float> din, dout, doutExact;
    std::vector<TiledMap<uint8_t>> strokeBands;
};

} // namespace

// ---------------------------------------------------------------- interface

std::vector<FxContour> builtinContours()
{
    // Noms montrés, dans l'ordre de contours.inc
    const std::string names[] = {
        img::translate("core", "Linéaire"),
        img::translate("core", "Cône"),
        img::translate("core", "Cône - Inversé"),
        img::translate("core", "Creux - Profond"),
        img::translate("core", "Creux - Peu profond"),
        img::translate("core", "Gaussienne"),
        img::translate("core", "Demi-cercle"),
        img::translate("core", "Anneau"),
        img::translate("core", "Anneau - Double"),
        img::translate("core", "Pente - Descendante"),
        img::translate("core", "Paliers arrondis"),
        img::translate("core", "Dents de scie 1"),
    };
    const std::vector<ContourPreset>& presets = contourPresets();
    std::vector<FxContour> out;
    for (size_t i = 0; i < presets.size(); ++i) out.push_back({i < std::size(names) ? names[i] : presets[i].name, presets[i].points, true});
    out.front().corners = false; // Linéaire
    return out;
}

void FxContour::setCorners(const std::vector<uint8_t>& flags)
{
    corners = std::ranges::any_of(flags, [](uint8_t v) { return v != 0; });
    mixed = corners && flags.size() == points.size() && std::ranges::any_of(flags, [](uint8_t v) { return v == 0; }) ? flags : std::vector<uint8_t>{};
}

std::vector<float> contourSamples(const FxContour& c) { return contourLut(c).value_or(std::vector<float>{}); }

std::string effectName(FxKind k)
{
    switch (k) {
    case FxKind::DropShadow: return img::translate("core", "Ombre portée");
    case FxKind::InnerShadow: return img::translate("core", "Ombre interne");
    case FxKind::OuterGlow: return img::translate("core", "Lueur externe");
    case FxKind::InnerGlow: return img::translate("core", "Lueur interne");
    case FxKind::Stroke: return img::translate("core", "Contour");
    case FxKind::ColorOverlay: return img::translate("core", "Incrustation couleur");
    case FxKind::GradientOverlay: return img::translate("core", "Incrustation en dégradé");
    case FxKind::PatternOverlay: return img::translate("core", "Incrustation de motif");
    case FxKind::Satin: return img::translate("core", "Satin");
    case FxKind::BevelEmboss: return img::translate("core", "Biseautage et estampage");
    case FxKind::Count: break;
    }
    return {};
}

bool severalEffects(FxKind kind)
{
    return kind == FxKind::Stroke || kind == FxKind::InnerShadow || kind == FxKind::ColorOverlay || kind == FxKind::GradientOverlay || kind == FxKind::DropShadow;
}

bool fullOfEffects(const LayerStyle& style, FxKind kind)
{
    return (kind == FxKind::Stroke || kind == FxKind::DropShadow) && std::ranges::count(style.items, kind, &Effect::kind) >= 10;
}

bool receiveEffect(LayerStyle& style, const Effect& effect)
{
    if (fullOfEffects(style, effect.kind)) return false;
    const auto same = severalEffects(effect.kind) ? style.items.end() : std::ranges::find(style.items, effect.kind, &Effect::kind);
    if (same != style.items.end()) *same = effect;
    else style.items.push_back(effect);
    style.enabled = true;
    std::ranges::stable_sort(style.items, {}, [](const Effect& e) { return std::ranges::find(kEffectOrder, e.kind) - std::begin(kEffectOrder); });
    return true;
}

Effect defaultEffect(FxKind kind)
{
    // Valeurs de Photoshop (reprises de PhotoCraft, layer_style.rs effect_defaults)
    Effect e;
    e.kind = kind;
    if (const std::vector<PatternGroup> p = builtinPatterns(); !p.empty() && !p[0].items.empty()) e.pattern = p[0].items[0];
    switch (kind) {
    case FxKind::DropShadow:
    case FxKind::InnerShadow:
        e.blend = BlendMode::Multiply;
        e.opacity = kind == FxKind::DropShadow ? 0.35f : 0.75f;
        e.color = {0, 0, 0};
        e.distance = kind == FxKind::DropShadow ? 3 : 5;
        e.size = kind == FxKind::DropShadow ? 7 : 5;
        if (kind == FxKind::InnerShadow) e.angle = 90; // son angle propre, à part de l'éclairage global (PhotoCraft #15895)
        break;
    case FxKind::OuterGlow:
    case FxKind::InnerGlow:
        e.blend = BlendMode::Screen;
        e.opacity = 0.35f;
        e.color = {1, 1, 1}; // blanc (PhotoCraft #14917, #14944)
        e.size = 7;
        e.range = 0.5f;
        e.gradient.kind = FillContent::Kind::Gradient;
        e.gradient.stops = {{0.f, {1, 1, 190 / 255.f}}, {1.f, {1, 1, 1}}};
        break;
    case FxKind::Stroke:
        e.size = 1; // 1 px à l'intérieur, en noir (PhotoCraft #7765)
        e.position = StrokePosition::Inside;
        e.color = {0, 0, 0};
        e.gradient.kind = FillContent::Kind::Gradient;
        e.gradient.stops = {{0.f, {0, 0, 0}}, {1.f, {1, 1, 1}}};
        break;
    case FxKind::ColorOverlay: e.color = {1, 0, 0}; break;
    case FxKind::GradientOverlay:
        e.gradient.kind = FillContent::Kind::Gradient;
        e.gradient.stops = {{0.f, {215 / 255.f, 215 / 255.f, 215 / 255.f}}, {1.f, {1, 1, 1}}};
        e.gradient.angle = 90;
        break;
    case FxKind::PatternOverlay: break;
    case FxKind::Satin:
        e.blend = BlendMode::Multiply;
        e.opacity = 0.5f;
        e.color = {0, 0, 0};
        e.angle = 90;
        e.distance = 50;
        e.size = 80;
        e.antiAlias = true;
        e.invert = true;
        e.globalLight = false;
        break;
    case FxKind::BevelEmboss:
        e.blend = BlendMode::Screen;
        e.opacity = 0.5f; // PhotoCraft #25679
        e.color = {1, 1, 1};
        e.shadowBlend = BlendMode::Multiply;
        e.shadowOpacity = 0.5f;
        e.shadowColor = {0, 0, 0};
        e.size = 7;
        e.depth = 1;
        e.textureDepth = 1;
        break;
    case FxKind::Count: break;
    }
    return e;
}

bool LayerStyle::active() const
{
    return enabled && std::any_of(items.begin(), items.end(), [](const Effect& e) { return e.enabled; });
}

int effectsMargin(const LayerStyle& s)
{
    float m = 0;
    for (const Effect& e : s.items) {
        if (!e.enabled) continue;
        float r = 0;
        switch (e.kind) {
        case FxKind::DropShadow:
        case FxKind::InnerShadow: r = e.distance + e.size; break;
        case FxKind::OuterGlow:
        case FxKind::InnerGlow: r = e.size; break;
        case FxKind::Stroke: r = e.size; break;
        case FxKind::Satin: r = satinDistance(e) + e.size; break;
        case FxKind::BevelEmboss: r = e.size + e.soften; break;
        default: break;
        }
        if (std::isfinite(r)) m = std::max(m, r);
    }
    return static_cast<int>(std::ceil(std::clamp(m, 0.f, kMaxReach))) + 2;
}

std::shared_ptr<const EffectMaps> computeEffectMaps(const LayerStyle& style, const GlobalLight& light, const uint8_t* content, Rect big, Rect frame,
                                                    const uint8_t* shapeOverride, std::optional<Rect> strokesEnd)
{
    // Forme : l'alpha du contenu
    std::vector<float> shape(static_cast<size_t>(std::max(big.w, 0)) * static_cast<size_t>(std::max(big.h, 0)));
    for (size_t i = 0; i < shape.size(); ++i) shape[i] = shapeOverride ? shapeOverride[i] / 255.f : toStraight(content + i * 4)[3];
    return computeEffectMaps(style, light, std::move(shape), big, frame, {}, true, strokesEnd);
}

namespace {

// Les contours d'épaisseurs différentes ont chacun leur arrondi. Un dégradé de forme utilise aussi la distance géométrique
bool hasStrokeBand(const Effect& stroke, bool binary) { return binary && stroke.size >= 1 && stroke.size <= 250 && stroke.size == std::round(stroke.size); }

// Ce que lisent les contours : leurs distances au bord de strokeShape, et leurs bandes si elle ne vaut que 0 ou 1 (binary)
void computeStrokes(EffectFields& F, const std::vector<Effect>& effects, const Map& strokeShape, bool raster, bool binary)
{
    std::vector<const Effect*> strokes;
    for (const Effect& e : effects)
        if (e.kind == FxKind::Stroke) strokes.push_back(&e);
    if (strokes.empty()) return;
    float in = 0, chamfer = 0, exact = 0;
    F.strokeBands.resize(strokes.size());
    for (size_t k = 0; k < strokes.size(); ++k) {
        const Effect* s = strokes[k];
        if (hasStrokeBand(*s, binary)) {
            F.strokeBands[k] = strokeBand8(strokeShape, *s);
            if (!burst(*s)) continue;
        }
        const auto [iw, ow] = strokeWidths(*s);
        in = std::max(in, iw);
        float& out = strokeOutsideExact(ow) ? exact : chamfer;
        out = std::max(out, ow);
    }
    if (in <= 0 && chamfer <= 0 && exact <= 0) return;
    const std::vector<float> coverage = edgeCoverage(strokeShape);
    if (in > 0) F.din = strokeInsideDistance(strokeShape, coverage, raster);
    if (chamfer > 0) F.dout = strokeOutsideDistance(strokeShape, coverage, chamfer);
    if (exact > 0) F.doutExact = strokeOutsideDistance(strokeShape, coverage, exact);
}

// Les cartes sur big de la forme shape ; strokeShape : celle que voient les contours (vide : sans eux), binary : elle ne vaut
// que 0 ou 1
EffectFields computeFields(const std::vector<Effect>& effects, const GlobalLight& light, const Map& shape, const Map* strokeShape, Rect big, Rect frame, bool colored,
                           bool raster, bool binary)
{
    EffectFields F;
    const int w = big.w, h = big.h;
    std::vector<const Effect*> items;
    for (const Effect& e : effects) items.push_back(&e);
    const PatternPlace place{static_cast<float>(frame.x), static_cast<float>(frame.y), 1};

    // Cartes de chaque effet
    F.per.resize(items.size());
    F.bevelPaint.assign(items.size(), BevelPaint::Inner);
    auto& per = F.per;
    auto& bevelPaint = F.bevelPaint;
    for (size_t k = 0; k < items.size(); ++k) {
        const Effect& e = *items[k];
        switch (e.kind) {
        case FxKind::DropShadow: per[k].push_back(shadowMap(shape, e, light, false, big.x, big.y)); break;
        case FxKind::InnerShadow: per[k].push_back(shadowMap(shape, e, light, true, big.x, big.y)); break;
        case FxKind::OuterGlow: per[k].push_back(glowMap(shape, e, false, big.x, big.y)); break;
        case FxKind::InnerGlow: per[k].push_back(glowMap(shape, e, true, big.x, big.y)); break;
        case FxKind::Satin: per[k].push_back(satinMap(shape, e)); break;
        case FxKind::BevelEmboss: {
            PatternPlace tex = place;
            tex.scale = e.patternScale;
            if (!e.link) tex.ax = tex.ay = 0;
            tex.ax += e.phaseX;
            tex.ay += e.phaseY;
            if (e.style == BevelStyle::StrokeEmboss) {
                // Si tous les contours sont extérieurs, l'éclairage part du bord de la forme.
                // La peinture du contour limitera ce biseau à l'union des bandes (#24006).
                bool insideStroke = false, outsideStroke = false;
                for (const Effect* s : items)
                    if (s->kind == FxKind::Stroke) {
                        const auto [inW, outW] = strokeWidths(*s);
                        insideStroke |= inW > 0;
                        outsideStroke |= outW > 0;
                    }
                if (outsideStroke && !insideStroke) {
                    Effect outer = e;
                    outer.style = BevelStyle::OuterBevel;
                    per[k] = bevelMaps(shape, outer, light, big, tex).first;
                    bevelPaint[k] = BevelPaint::OutsideStroke;
                    break;
                }
                // Contours intérieurs, centrés ou mixtes : biseau interne de la forme avec ses contours.
                std::optional<Map> band;
                const std::vector<float> coverage = edgeCoverage(shape);
                for (const Effect* s : items)
                    if (s->kind == FxKind::Stroke) {
                        const auto [inW, outW] = strokeWidths(*s);
                        std::vector<float> din, dout;
                        if (inW > 0) din = strokeInsideDistance(shape, coverage, !colored);
                        if (outW > 0) dout = strokeOutsideDistance(shape, coverage, outW);
                        Map b(w, h, 0);
                        eachRow(w, h, [&](size_t from, size_t to) {
                            for (size_t i = from; i < to; ++i)
                                b.v[i] = inside(shape.v[i]) ? (din.empty() ? 0.f : std::clamp(inW + 0.5f - din[i], 0.f, 1.f))
                                                            : (dout.empty() ? 0.f : std::clamp(outW + 0.5f - dout[i], 0.f, 1.f));
                        });
                        if (!band) band = std::move(b);
                        else
                            for (size_t i = 0; i < b.v.size(); ++i) band->v[i] = std::max(band->v[i], b.v[i]);
                    }
                bevelPaint[k] = band && !outsideStroke ? BevelPaint::Inner : BevelPaint::Both;
                if (!band) {
                    per[k] = {Map(w, h, 0), Map(w, h, 0)};
                    break;
                }
                Map outline(w, h, 0);
                outline.ox = shape.ox;
                outline.oy = shape.oy;
                for (size_t i = 0; i < outline.v.size(); ++i) outline.v[i] = inside(shape.v[i]) ? shape.v[i] : std::max(shape.v[i], band->v[i]);
                Effect inner = e;
                inner.style = BevelStyle::InnerBevel;
                auto maps = bevelMaps(outline, inner, light, big, tex).first;
                for (Map& m : maps) times(m, *band);
                per[k] = std::move(maps);
            } else {
                auto [maps, paintKind] = bevelMaps(shape, e, light, big, tex);
                per[k] = std::move(maps);
                bevelPaint[k] = paintKind;
            }
            break;
        }
        default: break;
        }
    }
    if (strokeShape) computeStrokes(F, effects, *strokeShape, raster, binary);
    return F;
}

// Ce que les contours doivent savoir de toute la forme
void surveyStrokes(LayerMaps& M, const TiledMap<float>& shape)
{
    if (std::none_of(M.effects.begin(), M.effects.end(), [](const Effect& e) { return e.kind == FxKind::Stroke; })) return;
    Rect box;
    bool sharp = true;
    shape.each([&](const auto& b) {
        box = box.united(b.inside);
        sharp = sharp && b.sharp;
    });
    M.binary = !M.colored && sharp;
    if (M.colored) M.strokeBox = box.empty() ? M.area : box;
}

} // namespace

std::shared_ptr<const EffectMaps> computeEffectMaps(const LayerStyle& style, const GlobalLight& light, std::vector<float> shapeOn, Rect big, Rect frame,
                                                    const EffectColor& color, bool raster, std::optional<Rect> strokesEnd, bool cmyk)
{
    auto M = std::make_shared<LayerMaps>();
    M->area = big;
    M->frame = frame;
    M->light = light;
    M->colored = static_cast<bool>(color);
    M->raster = raster;
    const int w = big.w, h = big.h;
    if (w <= 0 || h <= 0) return M;
    // Un dégradé avec méthode, lissage ou milieux est cuit une fois ici (copie de l'effet), en arrêts serrés
    for (const Effect& e : style.items) {
        if (!e.enabled) continue;
        const FillContent& g = e.gradient;
        const bool plainMids = std::all_of(g.midpoints.begin(), g.midpoints.end(), [](float m) { return std::abs(m - 0.5f) < 1e-3f; });
        if (g.method == GradientMethod::Classic && g.smoothness <= 0 && plainMids) {
            M->effects.push_back(e);
            continue;
        }
        Effect c = e;
        if (color && cmyk && g.method == GradientMethod::Classic && g.smoothness <= 0) {
            c.gradient.stops.clear(); // les couleurs d'abord, les milieux ensuite
            M->effects.push_back(std::move(c));
            continue;
        }
        c.gradient.stops = bakeGradientColors(g.stops, g.midpoints, g.smoothness, g.method);
        c.gradient.opacity = bakeGradientOpacity(g.opacity, g.opacityMidpoints, g.smoothness, g.method);
        c.gradient.midpoints.clear();
        c.gradient.opacityMidpoints.clear();
        c.gradient.smoothness = 0;
        c.gradient.method = GradientMethod::Classic;
        M->effects.push_back(std::move(c));
    }
    if (color) {
        auto source = style.items.begin();
        for (Effect& e : M->effects) {
            while (!source->enabled) ++source;
            const FillContent& g = (source++)->gradient;
            e.color = color(e.color, &e.inks);
            e.shadowColor = color(e.shadowColor, &e.inks);
            const bool split = e.gradient.stops.empty() && !g.stops.empty();
            if (split) e.gradient.stops = g.stops;
            for (auto& stop : e.gradient.stops) stop.second = color(stop.second, &g.inks);
            if (!split) continue;
            splitMidpoints(e.gradient.stops, g.midpoints);
            e.gradient.midpoints.clear();
        }
    }
    Map shape;
    shape.w = w;
    shape.h = h;
    shape.v = std::move(shapeOn);
    M->shape = TiledMap<float>::split(shape.v, big, 0, true);
    // La forme d'un calque de remplissage, sans fin, s'arrête pour ses contours au bord de la zone de travail : un
    // contour Intérieur l'encadre (PhotoCraft #16209)
    Map ended;
    if (strokesEnd && strokesEnd->intersected(big) != big && std::any_of(M->effects.begin(), M->effects.end(), [](const Effect& e) { return e.kind == FxKind::Stroke; })) {
        M->whole = true;
        ended = shape;
        parallelRows(h, ended.v.size(), [&](int y) {
            for (int x = 0; x < w; ++x)
                if (!strokesEnd->contains(big.x + x, big.y + y)) ended.v[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] = 0;
        });
    }
    surveyStrokes(*M, M->whole ? TiledMap<float>::split(ended.v, big, 0, true) : M->shape);
    EffectFields F = computeFields(M->effects, light, shape, M->whole ? &ended : &shape, big, frame, M->colored, raster, M->binary);
    // Chaque carte rend sa mémoire une fois découpée
    M->bevelPaint = std::move(F.bevelPaint);
    const auto kept = [&]<class T>(std::vector<T>& values, T outside) {
        TiledMap<T> tiles;
        if (!values.empty()) tiles = TiledMap<T>::split(values, big, outside);
        std::vector<T>().swap(values);
        return tiles;
    };
    for (auto& list : F.per) {
        std::vector<TiledMap<float>>& out = M->per.emplace_back();
        for (Map& m : list) out.push_back(kept(m.v, 0.f));
    }
    M->din = kept(F.din, kOutsideDistance);
    M->dout = kept(F.dout, kOutsideDistance);
    M->doutExact = kept(F.doutExact, kOutsideDistance);
    for (auto& band : F.strokeBands) M->strokeBands.push_back(kept(band, uint8_t{0}));
    return M;
}

namespace {

// Jusqu'où un pixel de la forme change les cartes, compté large : le noyau de chaque flou, les distances au-delà
// desquelles rien ne se peint, et les pixels de bord que lit edgeCoverage
int mapsReach(const std::vector<Effect>& effects)
{
    float strokes = 0, most = 0;
    for (const Effect& e : effects)
        if (e.kind == FxKind::Stroke) strokes = std::max(strokes, 1.05f * e.size + 16);
    for (const Effect& e : effects) {
        const float size = std::max(e.size, 1.f);
        float r = 0;
        switch (e.kind) {
        case FxKind::DropShadow:
        case FxKind::InnerShadow: r = e.distance + size + 8; break;
        case FxKind::OuterGlow:
        case FxKind::InnerGlow: r = size + 8; break;
        case FxKind::Satin: r = satinDistance(e) + size + 8; break;
        case FxKind::Stroke: r = strokes; break;
        case FxKind::BevelEmboss: r = 1.5f * size + std::max(e.soften, 0.f) + 12 + (e.style == BevelStyle::StrokeEmboss ? strokes : 0); break;
        default: break;
        }
        if (!(std::abs(r) < 4096)) return 4096; // réglage hors norme : tout refaire
        most = std::max(most, r);
    }
    return static_cast<int>(std::ceil(most));
}

// Les cartes sont-elles nulles loin de la forme ? Un contour qui ne part pas de zéro ou une texture extérieure remplissent
// la zone : elle ne peut alors ni grandir ni rétrécir sans tout refaire
bool mapsVanish(const std::vector<Effect>& effects)
{
    const auto fromZero = [](const Lut& l) { return !l || lutAt(*l, 0) == 0; };
    return std::all_of(effects.begin(), effects.end(), [&](const Effect& e) {
        switch (e.kind) {
        case FxKind::DropShadow: return fromZero(contourLut(e.contour));
        case FxKind::OuterGlow: return fromZero(glowPaintLut(e, false));
        case FxKind::BevelEmboss: return e.style == BevelStyle::InnerBevel || (!e.texture && fromZero(bevelContourLut(e)));
        default: return true;
        }
    });
}

// Les cartes qui passent par edtNearest
bool mapsEuclidean(const std::vector<Effect>& effects)
{
    return std::any_of(effects.begin(), effects.end(), [](const Effect& e) {
        return (e.precise && (e.kind == FxKind::OuterGlow || e.kind == FxKind::InnerGlow)) || (e.kind == FxKind::BevelEmboss && e.technique != BevelTechnique::Smooth) ||
               (e.kind == FxKind::Stroke && strokeOutsideExact(strokeWidths(e).second));
    });
}

} // namespace

std::optional<int> effectMapsAround(const LayerStyle& style, Rect area)
{
    std::vector<Effect> on;
    std::copy_if(style.items.begin(), style.items.end(), std::back_inserter(on), [](const Effect& e) { return e.enabled; });
    // edtNearest arrondit les carrés des positions comptées depuis le coin d'une très grande zone (updateEffectMaps)
    if (!mapsVanish(on) || (mapsEuclidean(on) && std::max(area.w, area.h) > 3500)) return std::nullopt;
    const int reach = std::max(mapsReach(on), effectsMargin(style));
    return reach < 4096 ? std::optional(reach) : std::nullopt;
}

namespace {

Rect grown(Rect r, int by) { return {r.x - by, r.y - by, r.w + 2 * by, r.h + 2 * by}; }

// Les champs des contours de tout le calque : seules les tuiles à portée de son bord se calculent, chacune avec ce qui la
// touche. Ailleurs, aucun contour ne se peint : les distances n'y sont que grandes. Faux, rien de fait, si le calcul d'un
// bloc coûte moins
bool strokesByTile(LayerMaps& M, int reach)
{
    const size_t bands = static_cast<size_t>(std::count_if(M.effects.begin(), M.effects.end(), [](const Effect& e) { return e.kind == FxKind::Stroke; }));
    const auto distances = TiledMap<float>::like(M.area, kOutsideDistance);
    std::vector<int> kinds(distances.count(), -1);
    const auto window = [&](size_t n) { return grown(distances.tile(n).intersected(M.area), reach).intersected(M.area); };
    parallelFor(kinds.size(), [&](size_t n) { kinds[n] = M.shape.plain(window(n), M.area); });
    double cells = 0;
    for (size_t n = 0; n < kinds.size(); ++n)
        if (const Rect r = window(n); kinds[n] < 0) cells += static_cast<double>(r.w) * r.h;
    if (cells > 2.0 * M.area.w * M.area.h) return false;

    const Map none(1, 1, 0);
    EffectFields used; // lesquels servent : les mêmes pour toute forme
    computeStrokes(used, M.effects, none, M.raster, M.binary);
    const auto grid = [&](const std::vector<float>& v) { return v.empty() ? TiledMap<float>() : distances; };
    M.din = grid(used.din), M.dout = grid(used.dout), M.doutExact = grid(used.doutExact);
    M.strokeBands.clear();
    for (size_t k = 0; k < bands; ++k) M.strokeBands.push_back(used.strokeBands[k].empty() ? TiledMap<uint8_t>() : TiledMap<uint8_t>::like(M.area, 0));
    // De l'autre côté du bord, la distance vaut toujours -0,5
    auto other = std::make_shared<TiledMap<float>::Block>();
    other->v.assign(static_cast<size_t>(kTile) * kTile, -0.5f);
    const std::shared_ptr<const TiledMap<float>::Block> beyond = std::move(other);
    parallelFor(kinds.size(), [&](size_t n) {
        const Rect here = distances.tile(n).intersected(M.area), r = window(n);
        const bool cut = here != distances.tile(n);
        if (kinds[n] >= 0) {
            const auto fill = [&](TiledMap<float>& m) {
                if (!m.valid()) return;
                if (cut) m.put(n, here, std::vector<float>(static_cast<size_t>(here.w) * static_cast<size_t>(here.h), -0.5f), here);
                else m.put(n, beyond);
            };
            if (kinds[n] == 0) fill(M.din);
            else fill(M.dout), fill(M.doutExact);
            return;
        }
        const SerialScope alone; // une tuile par fil
        Map shape(r.w, r.h, 0);
        shape.ox = r.x - M.area.x;
        shape.oy = r.y - M.area.y;
        M.shape.read(r, M.area, shape.v.data());
        EffectFields F;
        computeStrokes(F, M.effects, shape, M.raster, M.binary);
        const auto keep = [&](auto& m, const auto& v) {
            if (m.valid()) m.put(n, here, v, r);
        };
        keep(M.din, F.din), keep(M.dout, F.dout), keep(M.doutExact, F.doutExact);
        for (size_t k = 0; k < bands; ++k) keep(M.strokeBands[k], F.strokeBands[k]);
    });
    return true;
}

} // namespace

std::shared_ptr<const EffectMaps> updateEffectMaps(const std::shared_ptr<const EffectMaps>& before, Rect area, Rect frame, const std::vector<Rect>& changed,
                                                   const std::vector<std::vector<float>>& values)
{
    const LayerMaps& B = static_cast<const LayerMaps&>(*before);
    if (B.whole || B.area.empty() || area.empty() || !B.shape.valid()) return nullptr;
    const bool moved = area.x != B.area.x || area.y != B.area.y;
    if (area != B.area && !mapsVanish(B.effects)) return nullptr;
    // Une texture liée au calque suit le coin de son cadre
    if ((frame.x != B.frame.x || frame.y != B.frame.y) &&
        std::any_of(B.effects.begin(), B.effects.end(), [](const Effect& e) { return e.kind == FxKind::BevelEmboss && e.texture && e.link && e.pattern.valid(); }))
        return nullptr;
    std::vector<Effect> strokes, others;
    for (const Effect& e : B.effects) (e.kind == FxKind::Stroke ? strokes : others).push_back(e);
    bool restroke = false; // tous les contours se refont, pas les autres effets
    int reach = mapsReach(B.effects), rounding = 0;
    if (mapsEuclidean(B.effects)) {
        // edtNearest compte ses positions depuis le coin de la zone. Leurs carrés, exacts jusque vers 4000 pixels, sont
        // arrondis au-delà : le même coin est alors nécessaire, et l'arrondi peut déplacer d'autant le plus proche. Les contours,
        // eux, se refont tuile par tuile depuis le nouveau coin
        const long side = std::max({area.w, area.h, B.area.w, B.area.h});
        restroke = moved && side > 3500;
        if (restroke && mapsEuclidean(others)) return nullptr;
        rounding = static_cast<int>(std::min(side * side >> 21, 4096L));
        reach += rounding;
    }

    // Le rectangle où la forme change. Hors de la nouvelle zone, elle est vide
    const Rect both = area.united(B.area);
    std::vector<Rect> differ(changed.size());
    const auto compare = [&](size_t n) {
        const Rect r = changed[n];
        if (r.empty()) return;
        std::vector<float> old(static_cast<size_t>(r.w) * static_cast<size_t>(r.h));
        B.shape.read(r, B.area, old.data());
        int x0 = r.w, x1 = 0, y0 = r.h, y1 = 0;
        for (int y = 0; y < r.h; ++y) {
            const float *a = old.data() + static_cast<size_t>(y) * static_cast<size_t>(r.w), *b = values[n].data() + static_cast<size_t>(y) * static_cast<size_t>(r.w);
            const int from = static_cast<int>(std::mismatch(a, a + r.w, b).first - a);
            if (from == r.w) continue;
            int to = r.w;
            while (a[to - 1] == b[to - 1]) --to;
            x0 = std::min(x0, from), x1 = std::max(x1, to), y0 = std::min(y0, y), y1 = y + 1;
        }
        if (x0 < x1) differ[n] = {r.x + x0, r.y + y0, x1 - x0, y1 - y0};
    };
    if (changed.size() > 2) parallelFor(changed.size(), compare);
    else
        for (size_t n = 0; n < changed.size(); ++n) compare(n);
    Rect dirty;
    for (const Rect& r : differ) dirty = dirty.united(r);
    if (area.intersected(B.area) != B.area)
        B.shape.each([&](const auto& b) {
            if (!b.filled.empty() && b.filled.intersected(area) != b.filled) dirty = dirty.united(b.filled);
        });
    // En 16 et 32 bits, des valeurs trop faibles pour compter dans le cadre peuvent l'entourer. Leurs effets passaient alors la
    // zone d'avant, qui n'en garde rien : quand elle grandit, ils sont à refaire
    if (area.intersected(B.area) != area)
        B.shape.each([&](const auto& b) {
            const Rect f = b.filled, in = f.intersected(B.frame);
            if (f.empty() || in == f) return;
            if (in.empty()) dirty = dirty.united(f);
            else
                for (const Rect& r : {Rect{f.x, f.y, f.w, in.y - f.y}, Rect{f.x, in.bottom(), f.w, f.bottom() - in.bottom()}, Rect{f.x, f.y, in.x - f.x, f.h},
                                      Rect{in.right(), f.y, f.right() - in.right(), f.h}})
                    if (!r.empty()) dirty = dirty.united(r);
        });
    if (dirty.empty() && area == B.area && frame == B.frame) return before;

    // Les cartes ne changent que dans part, et ce qu'elles y valent ne dépend que de la forme dans window
    const Rect part = dirty.empty() ? Rect{} : grown(dirty, reach).intersected(both), window = dirty.empty() ? Rect{} : grown(part, reach).intersected(both);
    const auto cells = [](Rect r) { return static_cast<double>(r.w) * r.h; };
    if (cells(window) > 0.6 * cells(area)) return nullptr;
    Map shape(window.w, window.h, 0);
    shape.ox = window.x - area.x;
    shape.oy = window.y - area.y;
    if (!window.empty()) {
        const auto overlay = [&](Rect r, const float* from, Rect kept) { // les valeurs de r, dans kept
            const Rect here = r.intersected(kept);
            for (int y = here.y; y < here.bottom(); ++y)
                std::copy_n(from + static_cast<size_t>(y - r.y) * static_cast<size_t>(r.w) + (here.x - r.x), here.w,
                            shape.v.data() + static_cast<size_t>(y - window.y) * static_cast<size_t>(window.w) + (here.x - window.x));
        };
        std::vector<float> old(shape.v.size());
        B.shape.read(window, B.area, old.data());
        const Rect kept = window.intersected(area);
        overlay(window, old.data(), kept);
        for (size_t n = 0; n < changed.size(); ++n)
            if (!changed[n].empty()) overlay(changed[n], values[n].data(), kept);
    }

    auto M = std::make_shared<LayerMaps>();
    M->area = area;
    M->frame = frame;
    M->light = B.light;
    M->effects = B.effects;
    M->colored = B.colored;
    M->raster = B.raster;
    M->bevelPaint = B.bevelPaint;
    M->shape = B.shape.patched(shape.v, window, part, area, true);
    surveyStrokes(*M, M->shape);
    // Le bord n'est plus franc, ou le redevient : tous les contours changent de calcul, pas les autres effets
    restroke = restroke || M->binary != B.binary;
    if (restroke && !strokesByTile(*M, mapsReach(strokes) + rounding)) return nullptr;
    const EffectFields F = window.empty() ? EffectFields{} : computeFields(M->effects, M->light, shape, restroke ? nullptr : &shape, window, frame, M->colored, M->raster, M->binary);
    const auto patched = [&]<class T>(const TiledMap<T>& old, const std::vector<T>* fresh) {
        return old.valid() ? old.patched(fresh ? *fresh : std::vector<T>{}, window, fresh ? part : Rect{}, area) : TiledMap<T>{};
    };
    const bool some = !window.empty();
    for (size_t k = 0; k < B.per.size(); ++k) {
        std::vector<TiledMap<float>>& out = M->per.emplace_back();
        for (size_t j = 0; j < B.per[k].size(); ++j) out.push_back(patched(B.per[k][j], some ? &F.per[k][j].v : nullptr));
    }
    if (restroke) return M;
    M->din = patched(B.din, some ? &F.din : nullptr);
    M->dout = patched(B.dout, some ? &F.dout : nullptr);
    M->doutExact = patched(B.doutExact, some ? &F.doutExact : nullptr);
    for (size_t k = 0; k < B.strokeBands.size(); ++k) M->strokeBands.push_back(patched(B.strokeBands[k], some ? &F.strokeBands[k] : nullptr));
    return M;
}

namespace {

// Le calque (contentBuf, sur la zone des cartes) et ses effets sur before (le dessous, sur r) : rend le résultat sur la zone
// des cartes, avant l'opacité du calque
Buf paintOn(const Maps& M, const LayerStyle& style, BlendMode layerBlend, float fillOpacity, const Buf& contentBuf, const Buf& before, Rect frame, Rect canvas, EffectShape from,
            bool blendInterior, std::optional<Rect> gradientBox, const float* vectorStroke, bool strokeOnCanvas, float textGamma)
{
    const Rect big = M.area, r = before.rect;
    const int w = big.w, h = big.h;
    std::vector<const Effect*> items;
    for (const Effect& e : M.effects) items.push_back(&e);
    // Les effets d'un même type : le premier de la liste est au-dessus, on peint donc depuis la fin
    const auto rev = [&](auto f) {
        for (size_t k = items.size(); k-- > 0;) f(*items[k], k);
    };
    const PatternPlace place{static_cast<float>(frame.x), static_cast<float>(frame.y), 1};
    // Hors de la zone de travail, le remplissage garde sa couleur. Seule la forme
    // qui sert aux effets s'arrête au bord (PhotoCraft #16209).
    Map visible;
    if (from != EffectShape::Path && from != EffectShape::Layer && big.intersected(canvas) != big) {
        visible = M.shape;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (!canvas.contains(big.x + x, big.y + y)) {
                    const size_t i = static_cast<size_t>(y) * w + x;
                    visible.v[i] = contentBuf.px[i][3];
                }
    }
    const Map& shape = visible.v.empty() ? M.shape : visible;
    const auto& per = M.per;
    const auto& bevelPaint = M.bevelPaint;

    // Ce qui est dessous, sur big
    Buf work(big);
    for (int y = 0; y < r.h; ++y)
        for (int x = 0; x < r.w; ++x) work.px[static_cast<size_t>(y + r.y - big.y) * w + (x + r.x - big.x)] = before.px[static_cast<size_t>(y) * r.w + x];

    // Effets extérieurs : ombres portées, puis lueurs externes
    // L'ombre masquée par le calque l'est entièrement dès que le fond est sous 100 %
    const float seeThrough = (layerBlend == BlendMode::Normal || layerBlend == BlendMode::Dissolve || layerBlend == BlendMode::PassThrough) && fillOpacity >= 1 ? 0.f : 1.f;
    rev([&](const Effect& e, size_t k) {
        if (e.kind != FxKind::DropShadow) return;
        Map m = per[k][0];
        if (e.knocksOut)
            for (size_t i = 0; i < m.v.size(); ++i) m.v[i] *= 1 - shape.v[i] * seeThrough;
        // En 8 bits, Photoshop arrondit séparément la carte de l'ombre et
        // son opacité avant de les multiplier. Garder la précision native ailleurs.
        if (!exactPaint) {
            const auto byte = [](float v) { return static_cast<unsigned>(std::lround(255 * std::clamp(v, 0.f, 1.f))); };
            const unsigned opacity = byte(e.opacity);
            for (float& v : m.v) v = mul255(byte(v), opacity) / 255.f;
        }
        paintColor(work, m, e.color, e.blend, exactPaint ? e.opacity : 1.f);
    });
    rev([&](const Effect& e, size_t k) {
        if (e.kind != FxKind::OuterGlow) return;
        Map m = per[k][0];
        for (size_t i = 0; i < m.v.size(); ++i) m.v[i] *= 1 - shape.v[i] * (1 - fillOpacity);
        paintGlow(work, m, e, frame, place);
    });

    // Le calque à l'opacité de fond (alpha rapporté à la forme), puis les effets intérieurs
    // Effets intérieurs fusionnés en groupe (opacité de fond sous 100 %) : le contenu à pleine opacité, les
    // effets intérieurs, puis l'opacité de fond sur le tout ; le calque n'est alors pas fusionné d'abord
    const bool interiorGroup = blendInterior && fillOpacity < 1;
    const bool premerge = !blendInterior && layerBlend != BlendMode::PassThrough && layerBlend != BlendMode::Dissolve &&
                          (layerBlend != BlendMode::Normal || blendsInside(style));
    // Dans les huit modes spéciaux le Fond agit dans la formule du mode, comme sans effets.
    // À 0 %, seul le corps disparaît. Le contour vectoriel conserve son mélange à pleine force.
    const bool inBlend = premerge && fillOpacity > 0 && fillOpacity < 1 && fillIsSpecial(layerBlend);
    const float contentFill = interiorGroup || inBlend ? 1.f : fillOpacity;
    BlendSpace space = exactPaint ? exactPaint->space : BlendSpace::of({});
    space.gamma = textGamma;
    const auto merge = [&](const Px& bg, const Px& src) {
        if (!inBlend && textGamma != 1) return compositeExact(layerBlend, bg, src, 1, space);
        if (!inBlend) return compositePx(layerBlend, bg, src);
        return compositeExactFill(layerBlend, bg, src, 1, fillOpacity, space);
    };
    Buf lay(big);
    for (size_t i = 0; i < lay.px.size(); ++i) {
        const Px& p = contentBuf.px[i];
        float a = inside(shape.v[i]) ? contentFill : 0.f;
        if ((from == EffectShape::Path || from == EffectShape::Layer) && a > 0) a *= std::min(p[3] / shape.v[i], 1.f); // l'alpha du contenu, comme le fond
        lay.px[i] = {p[0], p[1], p[2], a};
    }
    // Quand la transparence ne fait pas la forme, l'alpha du calque se joint au Fond dans la formule des huit modes
    // spéciaux, comme sans effets. Le masque reste une couverture (PhotoCraft #25497).
    const bool alphaAsFill = premerge && from == EffectShape::Layer && fillIsSpecial(layerBlend);
    if (premerge)
        for (size_t i = 0; i < lay.px.size(); ++i) {
            Px& p = lay.px[i];
            if (alphaAsFill && p[3] > 0)
                p = compositeExactFill(layerBlend, work.px[i], {p[0], p[1], p[2], 1}, 1, (inBlend ? fillOpacity : 1.f) * p[3], space);
            else p = merge(work.px[i], p);
        }

    Map full(w, h, 0);
    for (size_t i = 0; i < full.v.size(); ++i) full.v[i] = inside(shape.v[i]) ? 1.f : 0.f;
    rev([&](const Effect& e, size_t) {
        if (e.kind != FxKind::PatternOverlay) return;
        PatternPlace p = place;
        p.scale = e.patternScale;
        p.angle = e.patternAngle;
        if (!e.link) p.ax = p.ay = 0;
        if (!e.link && std::fmod(e.patternAngle, 360.f) == 0) {
            // Non lié et droit, comme Photoshop (PhotoCraft #14961) : la phase est arrondie au pixel, et un motif agrandi est
            // lu à l'indice entier de chaque pixel plutôt qu'en son centre (un seul pixel mélangé à chaque bord du carreau)
            p.ax += std::round(e.phaseX);
            p.ay += std::round(e.phaseY);
            if (e.patternScale > 1) {
                const float shift = 0.5f * (e.patternScale - 1);
                p.ax -= shift;
                p.ay -= shift;
            }
        } else {
            p.ax += e.phaseX;
            p.ay += e.phaseY;
        }
        paintFill(lay, full, e, FxFill::Pattern, frame, p, e.blend, e.opacity);
    });
    rev([&](const Effect& e, size_t) {
        if (e.kind == FxKind::GradientOverlay) paintFill(lay, full, e, FxFill::Gradient, e.gradient.align ? gradientBox.value_or(frame) : canvas, place, e.blend, e.opacity);
    });
    rev([&](const Effect& e, size_t) {
        if (e.kind == FxKind::ColorOverlay) paintColor(lay, full, e.color, e.blend, e.opacity);
    });
    rev([&](const Effect& e, size_t k) {
        if (e.kind == FxKind::Satin) paintColor(lay, relativeToShape(per[k][0], shape), e.color, e.blend, e.opacity);
    });
    rev([&](const Effect& e, size_t k) {
        if (e.kind == FxKind::InnerGlow) paintGlow(lay, relativeToShape(per[k][0], shape), e, frame, place, &full);
    });
    if (interiorGroup)
        for (Px& p : lay.px) p[3] *= fillOpacity;
    rev([&](const Effect& e, size_t k) {
        if (e.kind == FxKind::InnerShadow) paintColor(lay, relativeToShape(per[k][0], shape), e.color, e.blend, e.opacity);
    });
    // Le contour d'un calque de forme : par-dessus les effets intérieurs, sous l'effet Contour (Photoshop). Calque fondu
    // d'abord dans ce qui est dessous : le contour fait partie de ses pixels, il y prend son mode, puis couvre les effets
    // intérieurs selon sa couverture (PhotoCraft paint_vector_stroke, #21901). Le Fond ne dose que le fond quand il se
    // sépare du contour (split_layer_fill)
    if (vectorStroke) {
        const bool split = fillOpacity < 1 && (fillOpacity <= 0 || !fillIsSpecial(layerBlend));
        const float op = split ? 1.f : fillOpacity;
        for (size_t i = 0; i < lay.px.size(); ++i) {
            const float* s = vectorStroke + i * 4;
            if (!(s[3] > 0) || !inside(shape.v[i])) continue;
            Px rgb{s[0], s[1], s[2], 1};
            if (premerge) rgb = merge(work.px[i], rgb);
            const float k = std::min(s[3] / shape.v[i], 1.f);
            lay.px[i] = inBlend ? mixPremul(lay.px[i], rgb, k) : compositePx(BlendMode::Normal, lay.px[i], {rgb[0], rgb[1], rgb[2], op * k});
        }
    }

    // Contours (distances au bord prises dans les cartes)
    std::vector<const Effect*> strokes;
    for (const Effect* e : items)
        if (e->kind == FxKind::Stroke) strokes.push_back(e);
    const std::vector<float>&din = M.din, &dout = M.dout, &doutExact = M.doutExact;
    // Un contour en dégradé aligné sur le calque s'étend sur le cadre agrandi de sa largeur extérieure
    const auto strokeFrame = [&](const Effect& st) {
        const int grow = std::max(static_cast<int>(std::ceil(std::min(strokeWidths(st).second, kMaxReach))) - 1, 0);
        const Rect box = M.strokeBox.value_or(frame);
        return Rect{box.x - grow, box.y - grow, box.w + 2 * grow, box.h + 2 * grow};
    };
    const auto paintStroke = [&](Buf& dst, const Map& m, const Effect& st, BlendMode blend, float op, const std::vector<float>* t) {
        if (t) {
            const EffectRamp ramp(st.gradient);
            paint(dst, m,
                  [&](size_t i) {
                      const auto c = ramp.at(st.gradient.reverse ? 1 - (*t)[i] : (*t)[i]);
                      return st.gradient.dither ? ditherGradient(c, big.x + static_cast<int>(i % w), big.y + static_cast<int>(i / w)) : c;
                  },
                  blend, op);
            return;
        }
        PatternPlace p = place;
        p.scale = st.patternScale;
        // Sans alignement le dégradé suit le cadre des effets, sans l'épaisseur ajoutée par le contour.
        const Rect gradientFrame = !st.gradient.align ? frame : strokeOnCanvas ? canvas : strokeFrame(st);
        paintFill(dst, m, st, st.fill, gradientFrame, p, blend, op);
    };
    // Parties intérieures, par-dessus le calque (de la dernière à la première)
    for (size_t k = strokes.size(); k-- > 0;) {
        const Effect& st = *strokes[k];
        const float inW = strokeWidths(st).first;
        if (inW <= 0) continue;
        const float limit = inW + 0.5f;
        Map m(w, h, 0);
        const auto& band = M.strokeBands[k];
        for (size_t i = 0; i < m.v.size(); ++i)
            if (inside(M.shape.v[i])) m.v[i] = band.empty() ? std::clamp(limit - din[i], 0.f, 1.f) : band[i] / 255.f;
        std::vector<float> t;
        if (burst(st)) {
            t.resize(m.v.size());
            const bool center = st.position == StrokePosition::Center;
            for (size_t i = 0; i < t.size(); ++i) t[i] = shapeBurstT(center ? inW - din[i] : din[i], st.size, center);
        }
        if (st.blend == BlendMode::Normal) {
            Buf px(big);
            paintStroke(px, m, st, BlendMode::Normal, st.opacity, t.empty() ? nullptr : &t);
            for (size_t i = 0; i < lay.px.size(); ++i) replaceUnderStroke(lay.px[i], premerge ? &work.px[i] : nullptr, px.px[i], m.v[i]);
        } else {
            paintStroke(lay, m, st, st.blend, st.opacity, t.empty() ? nullptr : &t);
        }
    }
    // Biseau interne
    const auto paintBevel = [&](Buf& target, BevelPaint kind, bool relative) {
        rev([&](const Effect& e, size_t k) {
            if (e.kind != FxKind::BevelEmboss || bevelPaint[k] != kind) return;
            const auto map = [&](size_t j) { return relative ? relativeToShape(per[k][j], shape) : per[k][j]; };
            paintColor(target, map(0), e.color, e.blend, e.opacity);
            paintColor(target, map(1), e.shadowColor, e.shadowBlend, e.shadowOpacity);
        });
    };
    paintBevel(lay, BevelPaint::Inner, true);
    // Après une fusion préalable, la couverture dose le résultat final, déjà mélangé au dessous.
    if (!premerge)
        for (size_t i = 0; i < lay.px.size(); ++i) lay.px[i][3] *= std::min(shape.v[i], 1.f);

    // Parties extérieures des contours, sous le calque : chaque contour prend la part laissée par ceux du dessus
    if (std::any_of(strokes.begin(), strokes.end(), [](const Effect* s) { return strokeWidths(*s).second > 0; })) {
        const Buf base = work;
        Buf combined(big);
        auto& acc = combined.px;
        std::vector<float> cover(work.px.size(), 0);
        const bool emboss = std::find(bevelPaint.begin(), bevelPaint.end(), BevelPaint::OutsideStroke) != bevelPaint.end();
        std::vector<float> geometry(emboss ? cover.size() : 0, 0);
        for (size_t index = 0; index < strokes.size(); ++index) {
            const Effect& st = *strokes[index];
            const float outW = strokeWidths(st).second;
            if (outW <= 0) continue;
            const std::vector<float>& d = strokeOutsideExact(outW) ? doutExact : dout;
            const auto& pixels = M.strokeBands[index];
            std::vector<float> share(work.px.size(), 0);
            for (size_t i = 0; i < share.size(); ++i) {
                const float band = pixels.empty() ? std::clamp(outW + 0.5f - d[i], 0.f, 1.f)
                                                  : inside(shape.v[i]) ? 1.f : pixels[i] / 255.f;
                float extent = band;
                if (inside(shape.v[i])) {
                    if (premerge) extent *= M.cover.empty() ? 1.f : 0.f; // le dessous est déjà dans le calque
                    else extent *= outlineShare(M.cover.empty() ? shape.v[i] : M.cover[i], lay.px[i][3]);
                }
                if (emboss) geometry[i] = std::max(geometry[i], extent);
                float k = extent * st.opacity;
                if (st.blend == BlendMode::Dissolve)
                    k = k > 0 && dissolveNoise(big.x + static_cast<int>(i % w), big.y + static_cast<int>(i / w)) < k ? 1.f : 0.f;
                share[i] = k * (1 - cover[i]);
                cover[i] += share[i];
            }
            std::vector<float> t;
            if (burst(st)) {
                t.resize(share.size());
                const bool center = st.position == StrokePosition::Center;
                for (size_t i = 0; i < t.size(); ++i) t[i] = shapeBurstT(outW - d[i], st.size, center);
            }
            Buf blended = base;
            Map ones(w, h, 0);
            for (size_t i = 0; i < share.size(); ++i) ones.v[i] = share[i] > 0 ? 1.f : 0.f;
            paintStroke(blended, ones, st, st.blend == BlendMode::Dissolve ? BlendMode::Normal : st.blend, 1, t.empty() ? nullptr : &t);
            for (size_t i = 0; i < acc.size(); ++i)
                if (share[i] > 0) {
                    for (int c = 0; c < 3; ++c) acc[i][c] += share[i] * blended.px[i][c] * blended.px[i][3];
                    acc[i][3] += share[i] * blended.px[i][3];
                }
        }
        if (emboss) {
            // Reconstituer la couleur de la bande à couverture pleine, avec la part de fond que la
            // peinture laisse visible. Même transparent ou en Fondu, un contour garde son relief.
            for (size_t i = 0; i < acc.size(); ++i) {
                const float band = std::min(1.f, std::max(geometry[i], cover[i]));
                if (band <= 0) continue;
                const Px& bg = base.px[i];
                const float rest = bg[3] * std::max(0.f, band - cover[i]);
                Px& p = acc[i];
                const float alpha = rest + p[3];
                if (alpha > 0) {
                    for (int c = 0; c < 3; ++c) p[c] = (bg[c] * rest + p[c]) / alpha;
                    p[3] = std::min(1.f, alpha / band);
                }
                cover[i] = band;
            }
            paintBevel(combined, BevelPaint::OutsideStroke, false);
            // Retour au prémultiplié. Le lissage du bord ne s'applique qu'une fois.
            for (size_t i = 0; i < acc.size(); ++i) {
                Px& p = acc[i];
                p[3] *= cover[i];
                for (int c = 0; c < 3; ++c) p[c] *= p[3];
            }
        }
        for (size_t i = 0; i < work.px.size(); ++i) {
            if (cover[i] <= 0) continue;
            Px& p = work.px[i];
            const float k = 1 - std::min(cover[i], 1.f), alpha = p[3] * k + acc[i][3];
            if (alpha > 0)
                p = {(p[0] * p[3] * k + acc[i][0]) / alpha, (p[1] * p[3] * k + acc[i][1]) / alpha, (p[2] * p[3] * k + acc[i][2]) / alpha, std::min(alpha, 1.f)};
        }
    }
    paintBevel(work, BevelPaint::Outer, false);

    // Le calque (avec ses effets intérieurs) sur le résultat extérieur, dans son mode
    const BlendMode mode = layerBlend == BlendMode::PassThrough ? BlendMode::Normal : layerBlend;
    for (size_t i = 0; i < work.px.size(); ++i) {
        if (premerge) {
            if (shape.v[i] > 0) work.px[i] = textGamma == 1 ? mixPremul(work.px[i], lay.px[i], std::min(shape.v[i], 1.f)) : mixExactGamma(work.px[i], lay.px[i], std::min(shape.v[i], 1.f), textGamma);
        } else if (lay.px[i][3] > 0) work.px[i] = textGamma == 1 ? compositePx(mode, work.px[i], lay.px[i]) : compositeExact(mode, work.px[i], lay.px[i], 1, space);
    }
    // Estampages : ils ombrent le calque fusionné
    paintBevel(work, BevelPaint::Both, false);

    return work;
}

// Le résultat à l'opacité du calque : put(x, y, pixel) sur r
template <class F> void mixOpacity(const Buf& before, const Buf& work, BlendMode layerBlend, float layerOpacity, F put)
{
    const Rect r = before.rect, big = work.rect;
    for (int y = 0; y < r.h; ++y)
        for (int x = 0; x < r.w; ++x) {
            const Px& a = before.px[static_cast<size_t>(y) * r.w + x];
            const Px& b = work.px[static_cast<size_t>(y + r.y - big.y) * big.w + (x + r.x - big.x)];
            if (layerBlend == BlendMode::Dissolve) put(x, y, dissolveNoise(r.x + x, r.y + y) < layerOpacity ? b : a);
            else put(x, y, mixPremul(a, b, layerOpacity));
        }
}

} // namespace

void paintEffects(const EffectMaps& maps, const LayerStyle& style, BlendMode layerBlend, uint8_t opacity8, uint8_t fill8, const uint8_t* content, Rect frame,
                  Rect canvas, uint8_t* out, std::ptrdiff_t stride, Rect r, EffectShape from, bool blendInterior, std::optional<Rect> gradientBox,
                  const float* vectorStroke, bool strokeOnCanvas, float textGamma)
{
    const Maps& M = static_cast<const Maps&>(maps);
    if (M.area.w <= 0 || M.area.h <= 0 || r.empty()) return;
    const ExactScope plain(nullptr);
    Buf contentBuf(M.area), before(r);
    for (size_t i = 0; i < contentBuf.px.size(); ++i) contentBuf.px[i] = toStraight(content + i * 4);
    for (int y = 0; y < r.h; ++y)
        for (int x = 0; x < r.w; ++x) before.px[static_cast<size_t>(y) * r.w + x] = toStraight(out + y * stride + x * 4);
    const Buf work = paintOn(M, style, layerBlend, fill8 / 255.f, contentBuf, before, frame, canvas, from, blendInterior, gradientBox, vectorStroke, strokeOnCanvas, textGamma);
    mixOpacity(before, work, layerBlend, opacity8 / 255.f, [&](int x, int y, const Px& o) { toPremul(o, out + y * stride + x * 4); });
}

void paintEffects(const EffectMaps& maps, const LayerStyle& style, BlendMode layerBlend, float opacity, float fill, const PxF* content, Rect frame, Rect canvas,
                  PxF* out, Rect r, EffectShape from, bool blendInterior, std::optional<Rect> gradientBox, const EffectPaint& exact,
                  const float* vectorStroke, bool strokeOnCanvas)
{
    const Maps& M = static_cast<const Maps&>(maps);
    if (M.area.w <= 0 || M.area.h <= 0 || r.empty()) return;
    const ExactScope scope(&exact);
    Buf contentBuf(M.area), before(r);
    std::copy_n(content, contentBuf.px.size(), contentBuf.px.begin());
    std::copy_n(out, before.px.size(), before.px.begin());
    const Buf work = paintOn(M, style, layerBlend, fill, contentBuf, before, frame, canvas, from, blendInterior, gradientBox, vectorStroke, strokeOnCanvas, exact.textGamma);
    mixOpacity(before, work, layerBlend, opacity, [&](int x, int y, const Px& o) { out[static_cast<size_t>(y) * r.w + x] = o; });
}

void compositeWithEffects(const LayerStyle& style, const GlobalLight& light, BlendMode layerBlend, uint8_t opacity8, uint8_t fill8, const uint8_t* content, Rect big,
                          Rect frame, Rect canvas, uint8_t* out, std::ptrdiff_t stride, Rect r, const uint8_t* shapeOverride, bool blendInterior)
{
    if (big.w <= 0 || big.h <= 0 || r.empty()) return;
    const auto maps = computeEffectMaps(style, light, content, big, frame, shapeOverride);
    paintEffects(*cropEffectMaps(*maps, big), style, layerBlend, opacity8, fill8, content, frame, canvas, out, stride, r, shapeOverride ? EffectShape::Layer : EffectShape::Content, blendInterior);
}

std::shared_ptr<const EffectMaps> cropEffectMaps(const EffectMaps& maps, Rect r, EffectShape from, bool soft)
{
    const LayerMaps& M = static_cast<const LayerMaps&>(maps);
    auto C = std::make_shared<Maps>();
    C->area = r;
    C->effects = M.effects;
    C->bevelPaint = M.bevelPaint;
    C->strokeBox = M.strokeBox;
    const auto cropMap = [&](const TiledMap<float>& m) {
        Map o(r.w, r.h, 0);
        if (m.valid()) m.read(r, M.area, o.v.data());
        return o;
    };
    const auto cropField = [&]<class T>(const TiledMap<T>& d) {
        std::vector<T> o;
        if (!d.valid()) return o;
        o.resize(static_cast<size_t>(r.w) * static_cast<size_t>(r.h));
        d.read(r, M.area, o.data());
        return o;
    };
    C->shape = cropMap(M.shape);
    if (from == EffectShape::Line && !r.empty() && M.shape.valid()) {
        C->cover.assign(C->shape.v.size(), 1);
        Map wide(r.w + 2, r.h + 2, 0); // le bord d'un pixel se devine à ses voisins
        if (!soft) M.shape.read(grown(r, 1), M.area, wide.v.data());
        if (const std::vector<float> edge = edgeCoverage(wide); !edge.empty())
            for (int y = 0; y < r.h; ++y) std::copy_n(edge.data() + static_cast<size_t>(y + 1) * static_cast<size_t>(wide.w) + 1, r.w, C->cover.data() + static_cast<size_t>(y) * static_cast<size_t>(r.w));
    }
    for (const auto& list : M.per) {
        std::vector<Map>& out = C->per.emplace_back();
        for (const auto& m : list) out.push_back(cropMap(m));
    }
    C->din = cropField(M.din);
    C->dout = cropField(M.dout);
    C->doutExact = cropField(M.doutExact);
    for (const auto& band : M.strokeBands) C->strokeBands.push_back(cropField(band));
    return C;
}

namespace {

// Échelle du motif : de 1 à 1000 %
void scalePattern(Effect& e, float f)
{
    if (const float v = e.patternScale * f; !std::isnan(v)) e.patternScale = std::clamp(v, 0.01f, 10.f);
}

} // namespace

LayerStyle scaleStyle(LayerStyle s, float f)
{
    for (Effect& e : s.items) {
        e.distance *= f;
        e.size *= f;
        e.soften *= f;
        scalePattern(e, f);
    }
    return s;
}

double printedPercent(double from, double to)
{
    const double percent = to / from * 100;
    return std::isfinite(percent) && percent > 0 && std::abs(percent - 100) >= 0.02 ? percent : 100;
}

LayerStyle scaleStyleRounded(LayerStyle s, double percent)
{
    if (percent == 100) return s;
    const auto px = [&](float& v, double lo, double hi) { v = static_cast<float>(std::clamp(std::floor(double(v) * percent / 100 + 0.5), lo, hi)); };
    for (Effect& e : s.items) {
        px(e.distance, 0, e.kind == FxKind::Satin ? 250 : 30000);
        px(e.size, e.kind == FxKind::Stroke ? 1 : 0, 250);
        px(e.soften, 0, std::numeric_limits<float>::max());
        scalePattern(e, static_cast<float>(percent / 100));
    }
    return s;
}

// ---------------------------------------------------------------- enregistrement

namespace {

struct Writer {
    std::vector<uint8_t> o;
    void u8(uint8_t v) { o.push_back(v); }
    void u32(uint32_t v)
    {
        for (int k = 0; k < 4; ++k) o.push_back(static_cast<uint8_t>(v >> (8 * k)));
    }
    void f32(float v)
    {
        uint32_t b;
        std::memcpy(&b, &v, 4);
        u32(b);
    }
    void str(const std::string& s)
    {
        u32(static_cast<uint32_t>(s.size()));
        o.insert(o.end(), s.begin(), s.end());
    }
    void bytes(const std::vector<uint8_t>& b)
    {
        u32(static_cast<uint32_t>(b.size()));
        o.insert(o.end(), b.begin(), b.end());
    }
    void contour(const FxContour& c)
    {
        str(c.name);
        u8(c.corners ? 1 : 0);
        u32(static_cast<uint32_t>(c.points.size()));
        for (const auto& [a, b] : c.points) {
            f32(a);
            f32(b);
        }
    }
    void rgb(const std::array<float, 3>& c)
    {
        for (float v : c) f32(v);
    }
};

struct Reader {
    const uint8_t* p;
    const uint8_t* end;
    bool ok = true;
    uint8_t u8()
    {
        if (p >= end) return ok = false, 0;
        return *p++;
    }
    uint32_t u32()
    {
        if (end - p < 4) return ok = false, 0;
        uint32_t v = 0;
        for (int k = 0; k < 4; ++k) v |= static_cast<uint32_t>(p[k]) << (8 * k);
        p += 4;
        return v;
    }
    float f32()
    {
        const uint32_t b = u32();
        float v;
        std::memcpy(&v, &b, 4);
        return std::isfinite(v) ? v : 0.f;
    }
    std::vector<uint8_t> bytes()
    {
        const uint32_t n = u32();
        if (!ok || static_cast<size_t>(end - p) < n) return ok = false, std::vector<uint8_t>{};
        std::vector<uint8_t> b(p, p + n);
        p += n;
        return b;
    }
    std::string str()
    {
        const std::vector<uint8_t> b = bytes();
        return {b.begin(), b.end()};
    }
    FxContour contour()
    {
        FxContour c;
        c.name = str();
        c.corners = u8() != 0;
        const uint32_t n = u32();
        if (!ok || n > 4096) return ok = false, c;
        for (uint32_t i = 0; i < n; ++i) {
            const float a = f32(), b = f32();
            c.points.emplace_back(a, b);
        }
        return c;
    }
    std::array<float, 3> rgb()
    {
        std::array<float, 3> c{};
        for (float& v : c) v = f32();
        return c;
    }
};

BlendMode blendOf(uint8_t v) { return v < static_cast<uint8_t>(BlendMode::Count) ? static_cast<BlendMode>(v) : BlendMode::Normal; }

} // namespace

std::vector<uint8_t> encodeStyle(const LayerStyle& s, const GlobalLight*)
{
    Writer w;
    w.u32(1); // version
    w.u8(s.enabled ? 1 : 0);
    w.u32(static_cast<uint32_t>(s.items.size()));
    for (const Effect& e : s.items) {
        w.u8(static_cast<uint8_t>(e.kind));
        w.u8(static_cast<uint8_t>((e.enabled ? 1 : 0) | (e.globalLight ? 2 : 0) | (e.antiAlias ? 4 : 0) | (e.knocksOut ? 8 : 0) | (e.precise ? 16 : 0) |
                                  (e.center ? 32 : 0) | (e.link ? 64 : 0) | (e.invert ? 128 : 0)));
        w.u8(static_cast<uint8_t>((e.up ? 1 : 0) | (e.glossAntiAlias ? 2 : 0) | (e.bevelContour ? 4 : 0) | (e.texture ? 8 : 0) | (e.textureInvert ? 16 : 0) |
                                  (e.dither ? 32 : 0) | (e.shapeBurst ? 64 : 0)));
        w.u8(static_cast<uint8_t>(e.blend));
        w.f32(e.opacity);
        w.rgb(e.color);
        for (float v : {e.angle, e.altitude, e.distance, e.spread, e.size, e.noise, e.range, e.jitter, e.patternScale, e.depth, e.soften, e.shadowOpacity,
                        e.bevelRange, e.textureDepth})
            w.f32(v);
        w.contour(e.contour);
        w.u8(static_cast<uint8_t>(e.fill));
        w.bytes(encodeFill(e.gradient));
        w.str(e.pattern.name);
        w.u32(static_cast<uint32_t>(e.pattern.width));
        w.u32(static_cast<uint32_t>(e.pattern.height));
        w.bytes(e.pattern.rgba);
        w.u8(static_cast<uint8_t>(e.position));
        w.u8(static_cast<uint8_t>(e.style));
        w.u8(static_cast<uint8_t>(e.technique));
        w.contour(e.gloss);
        w.u8(static_cast<uint8_t>(e.shadowBlend));
        w.rgb(e.shadowColor);
        w.contour(e.bevelContourCurve);
    }
    // Ajout en fin de bloc, que les versions d'avant ignorent : les décalages des motifs, puis leurs angles et leurs valeurs
    // exactes, puis les encres de leurs couleurs, puis les points d'angle de leurs contours, s'il y en a
    const auto curves = [](const Effect& e) { return std::array{&e.contour, &e.gloss, &e.bevelContourCurve}; };
    const bool mixed = std::ranges::any_of(s.items, [&](const Effect& e) { return std::ranges::any_of(curves(e), [](const FxContour* c) { return !c->mixed.empty(); }); });
    const bool inks = mixed || std::any_of(s.items.begin(), s.items.end(), [](const Effect& e) { return !e.inks.all().empty(); });
    const bool exact = inks || std::any_of(s.items.begin(), s.items.end(), [](const Effect& e) { return e.pattern.exact != nullptr; });
    const bool turned = exact || std::any_of(s.items.begin(), s.items.end(), [](const Effect& e) { return e.patternAngle != 0; });
    if (turned || std::any_of(s.items.begin(), s.items.end(), [](const Effect& e) { return e.phaseX != 0 || e.phaseY != 0; }))
        for (const Effect& e : s.items) {
            w.f32(e.phaseX);
            w.f32(e.phaseY);
        }
    if (turned)
        for (const Effect& e : s.items) w.f32(e.patternAngle);
    if (exact)
        for (const Effect& e : s.items) w.bytes(e.pattern.exact ? encodeClip(*e.pattern.exact) : std::vector<uint8_t>{});
    if (inks)
        for (const Effect& e : s.items) {
            w.u8(static_cast<uint8_t>(e.inks.all().size()));
            for (const auto& [rgb, cmyk] : e.inks.all()) {
                w.rgb(rgb);
                for (float v : cmyk) w.f32(v);
            }
        }
    if (mixed)
        for (const Effect& e : s.items)
            for (const FxContour* c : curves(e)) w.bytes(c->mixed);
    return w.o;
}

std::optional<LayerStyle> decodeStyle(const uint8_t* data, size_t size)
{
    Reader r{data, data + size};
    if (r.u32() != 1) return std::nullopt;
    LayerStyle s;
    s.enabled = r.u8() != 0;
    const uint32_t n = r.u32();
    if (!r.ok || n > 1000) return std::nullopt;
    for (uint32_t i = 0; i < n && r.ok; ++i) {
        Effect e;
        const uint8_t kind = r.u8();
        if (kind >= static_cast<uint8_t>(FxKind::Count)) return std::nullopt;
        e.kind = static_cast<FxKind>(kind);
        const uint8_t a = r.u8(), b = r.u8();
        e.enabled = a & 1;
        e.globalLight = a & 2;
        e.antiAlias = a & 4;
        e.knocksOut = a & 8;
        e.precise = a & 16;
        e.center = a & 32;
        e.link = a & 64;
        e.invert = a & 128;
        e.up = b & 1;
        e.glossAntiAlias = b & 2;
        e.bevelContour = b & 4;
        e.texture = b & 8;
        e.textureInvert = b & 16;
        e.dither = b & 32;
        e.shapeBurst = b & 64;
        e.blend = blendOf(r.u8());
        e.opacity = std::clamp(r.f32(), 0.f, 1.f);
        e.color = r.rgb();
        for (float* v : {&e.angle, &e.altitude, &e.distance, &e.spread, &e.size, &e.noise, &e.range, &e.jitter, &e.patternScale, &e.depth, &e.soften,
                         &e.shadowOpacity, &e.bevelRange, &e.textureDepth})
            *v = r.f32();
        e.distance = std::clamp(e.distance, 0.f, 30000.f);
        e.size = std::clamp(e.size, 0.f, kMaxReach);
        e.soften = std::clamp(e.soften, 0.f, kMaxReach);
        e.contour = r.contour();
        e.fill = static_cast<FxFill>(std::min<uint8_t>(r.u8(), 2));
        const std::vector<uint8_t> g = r.bytes();
        if (auto f = decodeFill(g.data(), g.size())) e.gradient = std::move(*f);
        e.pattern.name = r.str();
        e.pattern.width = static_cast<int>(r.u32());
        e.pattern.height = static_cast<int>(r.u32());
        e.pattern.rgba = r.bytes();
        if (!e.pattern.valid()) e.pattern = Pattern{};
        e.position = static_cast<StrokePosition>(std::min<uint8_t>(r.u8(), 2));
        e.style = static_cast<BevelStyle>(std::min<uint8_t>(r.u8(), 4));
        e.technique = static_cast<BevelTechnique>(std::min<uint8_t>(r.u8(), 2));
        e.gloss = r.contour();
        e.shadowBlend = blendOf(r.u8());
        e.shadowColor = r.rgb();
        e.bevelContourCurve = r.contour();
        s.items.push_back(std::move(e));
    }
    if (!r.ok) return std::nullopt;
    // Fichier d'avant les décalages de motif : rien de plus
    for (Effect& e : s.items) {
        const float x = r.f32(), y = r.f32();
        if (!r.ok) break;
        if (std::isfinite(x) && std::isfinite(y)) e.phaseX = std::clamp(x, -1e6f, 1e6f), e.phaseY = std::clamp(y, -1e6f, 1e6f);
    }
    for (Effect& e : s.items) {
        const float angle = r.f32();
        if (!r.ok) break;
        if (std::isfinite(angle)) e.patternAngle = std::clamp(angle, -180.f, 180.f);
    }
    for (Effect& e : s.items) {
        const std::vector<uint8_t> clip = r.bytes();
        if (!r.ok) break;
        if (clip.empty() || !e.pattern.valid()) continue;
        e.pattern.exact = decodeClip(clip.data(), clip.size());
        if (e.pattern.exact && (e.pattern.exact->size.w != e.pattern.width || e.pattern.exact->size.h != e.pattern.height)) e.pattern.exact = nullptr;
    }
    for (Effect& e : s.items)
        for (uint8_t k = r.u8(); r.ok && k > 0; --k) {
            const auto rgb = r.rgb();
            ExactInks::Cmyk cmyk{};
            for (float& v : cmyk) v = std::clamp(r.f32(), 0.f, 1.f);
            if (r.ok && std::ranges::all_of(cmyk, [](float v) { return std::isfinite(v); })) e.inks.add(rgb, cmyk);
        }
    for (Effect& e : s.items)
        for (FxContour* c : {&e.contour, &e.gloss, &e.bevelContourCurve})
            if (const std::vector<uint8_t> flags = r.bytes(); r.ok && !flags.empty() && flags.size() == c->points.size()) c->setCorners(flags);
    return s;
}

std::vector<uint8_t> encodeLight(const GlobalLight& l)
{
    Writer w;
    w.f32(l.angle);
    w.f32(l.altitude);
    return w.o;
}

std::optional<GlobalLight> decodeLight(const uint8_t* data, size_t size)
{
    Reader r{data, data + size};
    GlobalLight l;
    l.angle = r.f32();
    l.altitude = std::clamp(r.f32(), 0.f, 90.f);
    if (!r.ok) return std::nullopt;
    return l;
}

} // namespace img

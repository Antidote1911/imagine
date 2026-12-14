#include "effects.h"

#include "parallel.h"
#include "translate.h"

#include <algorithm>
#include <deque>
#include <memory>
#include <cmath>
#include <cstring>
#include <limits>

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
struct Map {
    int w = 0, h = 0;
    std::vector<float> v;
    Map() = default;
    Map(int w_, int h_, float fill) : w(w_), h(h_), v(static_cast<size_t>(w_) * static_cast<size_t>(h_), fill) {}
    float get(long x, long y) const { return x < 0 || y < 0 || x >= w || y >= h ? 0.f : v[static_cast<size_t>(y) * w + x]; }
    template <class F> Map mapped(F f) const
    {
        Map m = *this;
        for (float& x : m.v) x = f(x);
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
        const auto s = [&](long x, long y) { return x < 0 || y < 0 || x >= w || y >= h ? outside : v[static_cast<size_t>(y) * w + x]; };
        for (long y = 0; y < h; ++y)
            for (long x = 0; x < w; ++x) {
                const long sx = x - static_cast<long>(fx), sy = y - static_cast<long>(fy);
                const float top = s(sx, sy) * (1 - ax) + s(sx - 1, sy) * ax;
                const float bot = s(sx, sy - 1) * (1 - ax) + s(sx - 1, sy - 1) * ax;
                out.v[static_cast<size_t>(y) * w + x] = top * (1 - ay) + bot * ay;
            }
        return out;
    }
};

// Tampon de pixels non prémultipliés sur un rectangle
struct Buf {
    Rect rect;
    std::vector<Px> px;
    Buf(Rect r, Px fill = {0, 0, 0, 0}) : rect(r), px(static_cast<size_t>(std::max(r.w, 0)) * static_cast<size_t>(std::max(r.h, 0)), fill) {}
};

// ---------------------------------------------------------------- fusion

// La source s (alpha déjà dosé) sur b, dans ce mode (couleurs non prémultipliées, PhotoCraft psblend::composite)
Px compositePx(BlendMode mode, const Px& b, const Px& s)
{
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
    for (long y = 0; y < m.h; ++y)
        for (long x = 0; x < m.w; ++x)
            a[static_cast<size_t>(y) * m.w + x] = kSizeOneTaps[0] * m.get(x - 1, y) + kSizeOneTaps[1] * m.get(x, y) + kSizeOneTaps[2] * m.get(x + 1, y);
    const auto at = [&](long x, long y) { return x < 0 || y < 0 || x >= m.w || y >= m.h ? 0.f : a[static_cast<size_t>(y) * m.w + x]; };
    for (long y = 0; y < m.h; ++y)
        for (long x = 0; x < m.w; ++x)
            m.v[static_cast<size_t>(y) * m.w + x] = kSizeOneTaps[0] * at(x, y - 1) + kSizeOneTaps[1] * at(x, y) + kSizeOneTaps[2] * at(x, y + 1);
}

// ---------------------------------------------------------------- distances (PhotoCraft distance.rs)

// Transformée de distance au carré sur une ligne (Felzenszwalb et Huttenlocher), avec l'indice du plus proche
void dt1(const std::vector<float>& f, std::vector<float>& out, std::vector<size_t>& near)
{
    const size_t n = f.size();
    std::vector<size_t> v(n);
    std::vector<float> z(n + 1);
    size_t k = 0;
    v[0] = 0;
    z[0] = -std::numeric_limits<float>::infinity();
    z[1] = std::numeric_limits<float>::infinity();
    for (size_t q = 1; q < n; ++q) {
        for (;;) {
            const size_t p = v[k];
            const float s = ((f[q] + static_cast<float>(q * q)) - (f[p] + static_cast<float>(p * p))) / (2.f * q - 2.f * p);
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
        while (z[k + 1] < static_cast<float>(q)) ++k;
        const size_t p = v[k];
        const float d = static_cast<float>(q) - static_cast<float>(p);
        out[q] = d * d + f[p];
        near[q] = p;
    }
}

// Distance euclidienne exacte au plus proche pixel « dedans », et l'indice de ce pixel
std::pair<std::vector<float>, std::vector<size_t>> edtNearest(const std::vector<bool>& in, int w, int h)
{
    const size_t total = static_cast<size_t>(w) * h;
    constexpr float INF = 1e20f;
    if (total == 0) return {};
    std::vector<float> gc(total);
    std::vector<size_t> nc(total);
    {
        std::vector<float> f(static_cast<size_t>(h)), o(static_cast<size_t>(h));
        std::vector<size_t> nr(static_cast<size_t>(h));
        for (int x = 0; x < w; ++x) {
            for (int y = 0; y < h; ++y) f[static_cast<size_t>(y)] = in[static_cast<size_t>(y) * w + x] ? 0.f : INF;
            dt1(f, o, nr);
            for (int y = 0; y < h; ++y) {
                gc[static_cast<size_t>(x) * h + y] = o[static_cast<size_t>(y)];
                nc[static_cast<size_t>(x) * h + y] = nr[static_cast<size_t>(y)];
            }
        }
    }
    std::vector<float> g(total);
    std::vector<size_t> nearest(total);
    std::vector<float> f(static_cast<size_t>(w)), o(static_cast<size_t>(w));
    std::vector<size_t> nr(static_cast<size_t>(w));
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) f[static_cast<size_t>(x)] = gc[static_cast<size_t>(x) * h + y];
        dt1(f, o, nr);
        for (int x = 0; x < w; ++x) {
            g[static_cast<size_t>(y) * w + x] = std::sqrt(o[static_cast<size_t>(x)]);
            const size_t px = nr[static_cast<size_t>(x)];
            nearest[static_cast<size_t>(y) * w + x] = nc[px * h + y] * w + px;
        }
    }
    return {g, nearest};
}

// Chanfrein 5 × 5 (pas exacts 1, √2, √5) depuis des valeurs de départ (kChamferInf : pas une graine)
std::vector<float> chamferFrom(std::vector<float> d, int w, int h)
{
    constexpr float S2 = 1.41421356f, S5 = 2.236068f;
    struct Step {
        int ox, oy;
        float wt;
    };
    constexpr Step fwd[8] = {{-1, 0, 1.f}, {-1, -1, S2}, {0, -1, 1.f}, {1, -1, S2}, {-1, -2, S5}, {1, -2, S5}, {-2, -1, S5}, {2, -1, S5}};
    const auto relax = [&](int x, int y, int sign) {
        const size_t i = static_cast<size_t>(y) * w + x;
        float best = d[i];
        for (const Step& s : fwd) {
            const int nx = x + s.ox * sign, ny = y + s.oy * sign;
            if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
            best = std::min(best, d[static_cast<size_t>(ny) * w + nx] + s.wt);
        }
        d[i] = best;
    };
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) relax(x, y, 1);
    for (int y = h - 1; y >= 0; --y)
        for (int x = w - 1; x >= 0; --x) relax(x, y, -1);
    return d;
}

enum class Metric { Euclidean, Chamfer };

// Distance du centre de chaque pixel hors de la forme à son bord (le bord dans le pixel le plus proche est
// placé par sa couverture) ; -0,5 dans la forme
std::vector<float> distOutside(const Map& s, Metric m)
{
    if (m == Metric::Chamfer) {
        std::vector<float> start(s.v.size());
        for (size_t i = 0; i < s.v.size(); ++i) start[i] = inside(s.v[i]) ? 1 - std::min(s.v[i], 1.f) : kChamferInf;
        std::vector<float> d = chamferFrom(std::move(start), s.w, s.h);
        for (size_t i = 0; i < d.size(); ++i) d[i] = inside(s.v[i]) ? -0.5f : d[i] - 0.5f;
        return d;
    }
    std::vector<bool> in(s.v.size());
    for (size_t i = 0; i < s.v.size(); ++i) in[i] = inside(s.v[i]);
    auto [d, near] = edtNearest(in, s.w, s.h);
    for (size_t i = 0; i < d.size(); ++i) d[i] = in[i] ? -0.5f : d[i] - 0.5f + (1 - std::min(s.v[near[i]], 1.f));
    return d;
}

// Distance du centre de chaque pixel de la forme à son bord ; -0,5 dehors
std::vector<float> distInside(const Map& s)
{
    std::vector<bool> out(s.v.size());
    for (size_t i = 0; i < s.v.size(); ++i) out[i] = !inside(s.v[i]);
    auto [d, near] = edtNearest(out, s.w, s.h);
    for (size_t i = 0; i < d.size(); ++i) d[i] = out[i] ? -0.5f : d[i] - 0.5f;
    return d;
}

// Alpha rapporté au maximum de son voisinage 3 × 3
Map localCoverage(const Map& s)
{
    Map out = s;
    for (long y = 0; y < s.h; ++y)
        for (long x = 0; x < s.w; ++x) {
            const float a = s.get(x, y);
            if (!inside(a)) continue;
            float mx = a;
            for (long dy = -1; dy <= 1; ++dy)
                for (long dx = -1; dx <= 1; ++dx) mx = std::max(mx, s.get(x + dx, y + dy));
            out.v[static_cast<size_t>(y) * s.w + x] = std::min(a / mx, 1.f);
        }
    return out;
}

// Distance au chanfrein pour les contours intérieurs et centrés
std::vector<float> strokeInsideDistance(const Map& s)
{
    std::vector<float> seeds = localCoverage(s).v;
    for (size_t i = 0; i < seeds.size(); ++i) seeds[i] = !inside(s.v[i]) ? 0.f : seeds[i] < 1 - kInsideEps ? seeds[i] : kChamferInf;
    std::vector<float> d = chamferFrom(std::move(seeds), s.w, s.h);
    for (size_t i = 0; i < d.size(); ++i) {
        const float a = s.v[i];
        d[i] = !inside(a) ? -0.5f : (a < 1 && d[i] > 1) ? 0.f : d[i] - 0.5f;
    }
    return d;
}

bool strokeOutsideExact(float outW) { return outW >= 20.f; }

// Grossit la forme de r pixels (au chanfrein), en gardant son bord adouci
Map dilate(const Map& s, float r)
{
    if (r <= 0) return s;
    const std::vector<float> d = distOutside(s, Metric::Chamfer);
    Map out = s;
    for (size_t i = 0; i < out.v.size(); ++i) out.v[i] = d[i] < 0 ? std::min(out.v[i] + r, 1.f) : std::max(out.v[i], std::clamp(r + 0.5f - d[i], 0.f, 1.f));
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

Map applyLut(Map m, const Lut& l)
{
    if (!l) return m;
    for (float& v : m.v) v = lutAt(*l, v);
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
    return rangedLut(g.contour, g.range);
}

std::pair<float, float> spreadSplit(float size, float spread) { return {std::round(size * spread), size * (1 - spread)}; }

float softerFullCoverage(float bw)
{
    const auto [r, t] = tentKernel(bw);
    if (r < 1) return 0;
    return t[static_cast<size_t>(r)] * t[static_cast<size_t>(2 * r - 1)];
}

// Le transfert d'une lueur externe à contour personnalisé, plafonné par sa portée (PhotoCraft glow_paint_lut)
Lut glowPaintLut(const Effect& g, bool inner)
{
    Lut lut = glowLut(g, inner);
    if (inner || g.contour.linear() || !lut) return lut;
    const float range = std::isfinite(g.range) ? std::clamp(g.range, 0.01f, 1.f) : 1.f;
    const float full = g.precise ? 0.12f : softerFullCoverage(spreadSplit(g.size, g.spread).second);
    const float steps = kLutLen - 1;
    const float perCoverage = steps / std::max(1.f, std::floor(full * steps));
    std::vector<float> out(kLutLen);
    for (int k = 0; k < kLutLen; ++k) {
        const float v = static_cast<float>(k) / (kLutLen - 1);
        const float c = lutAt(*lut, v), linear = std::min(v / range, 1.f);
        float edge = 0;
        if (v > 0) {
            edge = perCoverage * v;
            edge = std::isfinite(edge) ? std::clamp(edge, 0.f, 1.f) : 1.f;
        }
        out[static_cast<size_t>(k)] = std::min(c, std::max(edge, linear));
    }
    return out;
}

// Bruit des effets (curseur Bruit) : moucheture de la couverture (PhotoCraft, mesuré sur Photoshop)
void addNoise(Map& m, float amount, int x0, int y0)
{
    if (!std::isfinite(amount) || amount <= 0) return;
    for (int y = 0; y < m.h; ++y)
        for (int x = 0; x < m.w; ++x) {
            float& v = m.v[static_cast<size_t>(y) * m.w + x];
            if (v <= 0) continue;
            const float n = dissolveNoise(x0 + x, y0 + y);
            if (v >= 0.95f) {
                v = std::clamp(v * (1 + (n - 0.5f) * 2 * amount), 0.f, 1.f);
                continue;
            }
            const float kill = std::min(amount * (1 - v) * (0.22f + 0.024f / v), 1.f);
            v = n < kill ? 0.f : std::clamp(v * (1 + 2 * amount * n), 0.f, 1.f);
        }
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

float satinAaShift(bool on, const FxContour& c, float size)
{
    return on && (isPreset(c, kGaussianContour) || isPreset(c, kRingContour)) && antiAliasedGeometry(size, 0) ? -1.f / 3 : 0.f;
}

Map shadowMap(const Map& shape, const Effect& s, const GlobalLight& light, bool inner, int ox, int oy)
{
    const float angle = s.globalLight ? light.angle : s.angle;
    const auto [dx, dy] = offset(angle, s.distance);
    const float aa = aaShift(s.antiAlias, s.contour, s.size, s.spread);
    const Map src = inner ? shape.mapped([](float a) { return 1 - a; }) : shape;
    Map m = src.shifted(dx + aa, dy + aa, inner ? 1.f : 0.f);
    const auto [r, bw] = spreadSplit(s.size, s.spread);
    m = dilate(m, r);
    if (inner && s.size == 1 && s.spread == 0) sizeOneBlur(m);
    else blur(m, bw);
    m = applyLut(std::move(m), contourLut(s.contour));
    addNoise(m, s.noise, ox, oy);
    if (inner)
        for (size_t i = 0; i < m.v.size(); ++i) m.v[i] *= shape.v[i];
    return m;
}

Map glowMap(const Map& shape, const Effect& g, bool inner, int ox, int oy)
{
    const Map src = inner ? shape.mapped([](float a) { return 1 - a; }) : shape;
    Map m;
    if (!g.precise && inner && !g.center && g.size == 1 && g.spread == 0) {
        m = src;
        sizeOneBlur(m);
    } else if (g.precise) {
        const std::vector<float> d = inner ? distInside(shape) : distOutside(src, Metric::Euclidean);
        const float solid = g.size * g.spread, soft = std::max(g.size + 1 - solid, 1e-3f);
        m = Map(shape.w, shape.h, 0);
        for (size_t i = 0; i < d.size(); ++i) {
            const float di = d[i] + 0.5f;
            m.v[i] = di <= solid ? 1.f : 0.5f * std::clamp(1 - (di - solid) / soft, 0.f, 1.f);
        }
    } else {
        const auto [r, bw] = spreadSplit(g.size, g.spread);
        m = dilate(src, r);
        if (!inner && g.size == 1 && g.spread == 0) sizeOneBlur(m);
        else blur(m, bw);
    }
    m = applyLut(std::move(m), glowPaintLut(g, inner));
    if (inner && g.center) m = m.mapped([](float v) { return 1 - v; });
    const bool measured = inner && !g.precise && !g.center;
    addNoise(m, measured && g.noise > 0 ? std::sqrt(g.noise) : g.noise, ox, oy);
    if (inner)
        for (size_t i = 0; i < m.v.size(); ++i) m.v[i] *= shape.v[i];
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
    for (size_t i = 0; i < m.v.size(); ++i) m.v[i] = std::abs(a.v[i] - b.v[i]);
    m = applyLut(std::move(m), satinLut(s.contour));
    if (s.invert) m = m.mapped([](float v) { return 1 - v; });
    for (size_t i = 0; i < m.v.size(); ++i) m.v[i] *= shape.v[i];
    return m;
}

// ---------------------------------------------------------------- biseau (PhotoCraft bevel.rs)

enum class BevelPaint { Inner, Outer, Both };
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
    float ax = 0, ay = 0, scale = 1;
};

// Couleur non prémultipliée d'un motif au point (x, y) du document
Px patternAt(const Pattern& p, const PatternPlace& place, float x, float y)
{
    if (!p.valid()) return {0, 0, 0, 0};
    const float s = std::max(place.scale, 0.01f);
    const int px = static_cast<int>(std::floor((x - place.ax) / s)), py = static_cast<int>(std::floor((y - place.ay) / s));
    const Rgba8 c = p.at(px, py);
    if (c.a == 0) return {0, 0, 0, 0};
    return {c.r / static_cast<float>(c.a), c.g / static_cast<float>(c.a), c.b / static_cast<float>(c.a), c.a / 255.f};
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
        const std::vector<float> din = distInside(shape), dout = distOutside(shape, Metric::Euclidean);
        const bool soft = g.chiselSoft > 0;
        h = Map(shape.w, shape.h, 0);
        for (size_t i = 0; i < h.v.size(); ++i) h.v[i] = bevelChiselH(g.paint, size, din[i], dout[i], soft);
        if (soft && g.paint == BevelPaint::Both) tent(h, g.chiselSoft);
    }
    if (b.bevelContour) {
        Lut l = contourLut(b.bevelContourCurve);
        if (!l) {
            l = std::vector<float>(kLutLen);
            for (int k = 0; k < kLutLen; ++k) (*l)[static_cast<size_t>(k)] = static_cast<float>(k) / (kLutLen - 1);
        }
        h = applyLut(std::move(h), l);
    }
    if (b.texture && b.pattern.valid()) {
        const float unit = std::abs(b.depth) > 1e-6f ? std::max(std::abs(g.depth / b.depth), 1e-3f) : std::max(g.width, 1.f);
        const float k = b.textureDepth / unit;
        for (int y = 0; y < h.h; ++y)
            for (int x = 0; x < h.w; ++x) {
                const Px p = patternAt(b.pattern, place, rect.x + x + 0.5f, rect.y + y + 0.5f);
                const float l = (0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2]) * p[3];
                h.v[static_cast<size_t>(y) * h.w + x] += k * (b.textureInvert ? 1 - l : l);
            }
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
    const Lut gloss = contourLut(b.gloss);
    const auto shade = [&](float depth, bool outer) {
        Map hi(shape.w, shape.h, 0), sh(shape.w, shape.h, 0);
        for (long y = 0; y < shape.h; ++y)
            for (long x = 0; x < shape.w; ++x) {
                const size_t i = static_cast<size_t>(y) * shape.w + x;
                const float gx = (hmap.get(x + 1, y) - hmap.get(x - 1, y)) * 0.5f * depth;
                const float gy = (hmap.get(x, y + 1) - hmap.get(x, y - 1)) * 0.5f * depth;
                const float len = std::sqrt(gx * gx + gy * gy + 1);
                const float s = (-gx * lv[0] - gy * lv[1] + lv[2]) / len;
                const float region = !outer ? shape.v[i] : static_cast<float>(shape.v[i] < 1 - kInsideEps && onBevel(x, y));
                const float k = (gloss ? lutAt(*gloss, s) : s) - se;
                if (k > 0) hi.v[i] = std::clamp(k / std::max(1 - se, 1e-3f), 0.f, 1.f) * region;
                else sh.v[i] = std::clamp(-k / std::max(se, 1e-3f), 0.f, 1.f) * region;
            }
        return std::pair{hi, sh};
    };
    if (g.paint != BevelPaint::Both) {
        auto [hi, sh] = shade(g.depth, g.paint == BevelPaint::Outer);
        return {{hi, sh}, g.paint};
    }
    auto [hi, sh] = shade(g.depth, false);
    auto [ho, so] = shade(g.pillow ? -g.depth : g.depth, true);
    const auto mix = [&](const Map& a, const Map& o) {
        Map m(a.w, a.h, 0);
        for (size_t i = 0; i < m.v.size(); ++i) {
            const float s = shape.v[i];
            m.v[i] = (inside(s) ? a.v[i] : 0.f) + o.v[i] * (1 - std::min(s, 1.f));
        }
        return m;
    };
    return {{mix(hi, ho), mix(sh, so)}, BevelPaint::Both};
}

// ---------------------------------------------------------------- peinture

// Couleur d'un dégradé à la position t (0 à 1), arrêts de couleur de f
Rgb gradientColor(const FillContent& f, float t)
{
    if (f.stops.empty()) return {t, t, t};
    if (t <= f.stops.front().first) return f.stops.front().second;
    for (size_t k = 1; k < f.stops.size(); ++k)
        if (t <= f.stops[k].first) {
            const auto& [p0, c0] = f.stops[k - 1];
            const auto& [p1, c1] = f.stops[k];
            const float u = p1 > p0 ? (t - p0) / (p1 - p0) : 0;
            return {c0[0] + (c1[0] - c0[0]) * u, c0[1] + (c1[1] - c0[1]) * u, c0[2] + (c1[2] - c0[2]) * u};
        }
    return f.stops.back().second;
}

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
void paintFill(Buf& dst, const Map& m, const Effect& e, FxFill fill, Rect frame, const PatternPlace& place, BlendMode blend, float opacity)
{
    const int w = std::max(dst.rect.w, 1);
    switch (fill) {
    case FxFill::Color: paintColor(dst, m, e.color, blend, opacity); return;
    case FxFill::Gradient:
        paint(dst, m,
              [&](size_t i) {
                  const float x = dst.rect.x + static_cast<int>(i % w) + 0.5f, y = dst.rect.y + static_cast<int>(i / w) + 0.5f;
                  const Rgb c = gradientColor(e.gradient, fillGradientPosition(e.gradient, frame, x, y));
                  return Px{c[0], c[1], c[2], 1};
              },
              blend, opacity);
        return;
    case FxFill::Pattern:
        paint(dst, m,
              [&](size_t i) {
                  return patternAt(e.pattern, place, dst.rect.x + static_cast<int>(i % w) + 0.5f, dst.rect.y + static_cast<int>(i / w) + 0.5f);
              },
              blend, opacity);
        return;
    }
}

// Lueur : un dégradé suit la lueur (position 1 − v), opaque dès la force range²
void paintGlow(Buf& dst, const Map& m, const Effect& g, Rect frame, const PatternPlace& place)
{
    if (g.fill != FxFill::Gradient) return paintFill(dst, m, g, g.fill, frame, place, g.blend, g.opacity);
    const float r = std::isfinite(g.range) ? std::clamp(g.range, 0.01f, 1.f) : 1.f, gain = 1 / (r * r);
    Map strength = m.mapped([gain](float v) { return std::min(v * gain, 1.f); });
    paint(dst, strength,
          [&](size_t i) {
              const Rgb c = gradientColor(g.gradient, 1 - std::clamp(m.v[i], 0.f, 1.f));
              return Px{c[0], c[1], c[2], 1};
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

void replaceUnderStroke(Px& pixel, const Px& paint, float coverage)
{
    if (paint[3] <= 0) return;
    const float kept = pixel[3] * (1 - std::clamp(coverage, 0.f, 1.f)), alpha = kept + paint[3];
    if (alpha > 0)
        pixel = {(pixel[0] * kept + paint[0] * paint[3]) / alpha, (pixel[1] * kept + paint[1] * paint[3]) / alpha, (pixel[2] * kept + paint[2] * paint[3]) / alpha,
                 std::min(alpha, 1.f)};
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

// Les cartes des effets sur une zone (voir EffectMaps)
struct Maps : EffectMaps {
    Rect area;
    std::vector<Effect> effects; // effets actifs, dégradés cuits
    Map shape;
    std::vector<std::vector<Map>> per;
    std::vector<BevelPaint> bevelPaint;
    std::vector<float> din, dout, doutExact; // distances au bord des contours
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
        e.opacity = 0.75f;
        e.color = {0, 0, 0};
        e.distance = 5;
        e.size = 5;
        break;
    case FxKind::OuterGlow:
    case FxKind::InnerGlow:
        e.blend = BlendMode::Screen;
        e.opacity = 0.35f;
        e.color = {1, 1, 190 / 255.f}; // jaune clair de Photoshop (ffffbe)
        e.size = 7;
        e.range = 0.5f;
        e.gradient.kind = FillContent::Kind::Gradient;
        e.gradient.stops = {{0.f, {1, 1, 190 / 255.f}}, {1.f, {1, 1, 1}}};
        break;
    case FxKind::Stroke:
        e.size = 3;
        e.position = StrokePosition::Outside;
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
        e.angle = 19;
        e.distance = 11;
        e.size = 14;
        e.antiAlias = true;
        e.invert = true;
        e.globalLight = false;
        e.contour = builtinContours()[5]; // Gaussienne
        break;
    case FxKind::BevelEmboss:
        e.blend = BlendMode::Screen;
        e.opacity = 0.75f;
        e.color = {1, 1, 1};
        e.shadowBlend = BlendMode::Multiply;
        e.shadowOpacity = 0.75f;
        e.shadowColor = {0, 0, 0};
        e.size = 5;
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
                                                    const uint8_t* shapeOverride)
{
    auto M = std::make_shared<Maps>();
    M->area = big;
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
        c.gradient.stops = bakeGradientColors(g.stops, g.midpoints, g.smoothness, g.method);
        c.gradient.midpoints.clear();
        c.gradient.smoothness = 0;
        c.gradient.method = GradientMethod::Classic;
        M->effects.push_back(std::move(c));
    }
    std::vector<const Effect*> items;
    for (const Effect& e : M->effects) items.push_back(&e);
    const PatternPlace place{static_cast<float>(frame.x), static_cast<float>(frame.y), 1};

    // Forme : l'alpha du contenu
    M->shape = Map(w, h, 0);
    Map& shape = M->shape;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * w + x;
            shape.v[i] = shapeOverride ? shapeOverride[i] / 255.f : toStraight(content + i * 4)[3];
        }

    // Cartes de chaque effet
    M->per.resize(items.size());
    M->bevelPaint.assign(items.size(), BevelPaint::Inner);
    auto& per = M->per;
    auto& bevelPaint = M->bevelPaint;
    for (size_t k = 0; k < items.size(); ++k) {
        const Effect& e = *items[k];
        switch (e.kind) {
        case FxKind::DropShadow: per[k] = {shadowMap(shape, e, light, false, big.x, big.y)}; break;
        case FxKind::InnerShadow: per[k] = {shadowMap(shape, e, light, true, big.x, big.y)}; break;
        case FxKind::OuterGlow: per[k] = {glowMap(shape, e, false, big.x, big.y)}; break;
        case FxKind::InnerGlow: per[k] = {glowMap(shape, e, true, big.x, big.y)}; break;
        case FxKind::Satin: per[k] = {satinMap(shape, e)}; break;
        case FxKind::BevelEmboss: {
            PatternPlace tex = place;
            tex.scale = e.patternScale;
            if (!e.link) tex.ax = tex.ay = 0;
            if (e.style == BevelStyle::StrokeEmboss) {
                // Estampage du contour : biseau interne de la forme avec ses contours, n'ombrant que les contours
                std::optional<Map> band;
                bool strokesIn = true, any = false;
                for (const Effect* s : items)
                    if (s->kind == FxKind::Stroke) {
                        any = true;
                        const auto [inW, outW] = strokeWidths(*s);
                        if (outW > 0) strokesIn = false;
                        std::vector<float> din, dout;
                        if (inW > 0) din = strokeInsideDistance(shape);
                        if (outW > 0) dout = distOutside(shape, strokeOutsideExact(outW) ? Metric::Euclidean : Metric::Chamfer);
                        Map b(w, h, 0);
                        for (size_t i = 0; i < b.v.size(); ++i)
                            b.v[i] = inside(shape.v[i]) ? (din.empty() ? 0.f : std::clamp(inW + 0.5f - din[i], 0.f, 1.f))
                                                        : (dout.empty() ? 0.f : std::clamp(outW + 0.5f - dout[i], 0.f, 1.f));
                        if (!band) band = std::move(b);
                        else
                            for (size_t i = 0; i < b.v.size(); ++i) band->v[i] = std::max(band->v[i], b.v[i]);
                    }
                bevelPaint[k] = any && strokesIn ? BevelPaint::Inner : BevelPaint::Both;
                if (!band) {
                    per[k] = {Map(w, h, 0), Map(w, h, 0)};
                    break;
                }
                Map outline(w, h, 0);
                for (size_t i = 0; i < outline.v.size(); ++i) outline.v[i] = inside(shape.v[i]) ? shape.v[i] : std::max(shape.v[i], band->v[i]);
                Effect inner = e;
                inner.style = BevelStyle::InnerBevel;
                auto maps = bevelMaps(outline, inner, light, big, tex).first;
                for (Map& m : maps)
                    for (size_t i = 0; i < m.v.size(); ++i) m.v[i] *= band->v[i];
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
    // Contours : distances au bord
    std::vector<const Effect*> strokes;
    for (const Effect* e : items)
        if (e->kind == FxKind::Stroke) strokes.push_back(e);
    std::vector<float>&din = M->din, &dout = M->dout, &doutExact = M->doutExact;
    if (!strokes.empty()) {
        din = strokeInsideDistance(shape);
        bool chamfer = false, exact = false;
        for (const Effect* s : strokes)
            if (const float ow = strokeWidths(*s).second; ow > 0) (strokeOutsideExact(ow) ? exact : chamfer) = true;
        if (chamfer) dout = distOutside(shape, Metric::Chamfer);
        if (exact) doutExact = distOutside(shape, Metric::Euclidean);
    }
    return M;
}

void paintEffects(const EffectMaps& maps, const LayerStyle& style, BlendMode layerBlend, uint8_t opacity8, uint8_t fill8, const uint8_t* content, Rect frame,
                  Rect canvas, uint8_t* out, std::ptrdiff_t stride, Rect r, bool shapeOverride, bool blendInterior)
{
    const Maps& M = static_cast<const Maps&>(maps);
    const Rect big = M.area;
    const int w = big.w, h = big.h;
    if (w <= 0 || h <= 0 || r.empty()) return;
    const float fillOpacity = fill8 / 255.f, layerOpacity = opacity8 / 255.f;
    std::vector<const Effect*> items;
    for (const Effect& e : M.effects) items.push_back(&e);
    // Les effets d'un même type : le premier de la liste est au-dessus, on peint donc depuis la fin
    const auto rev = [&](auto f) {
        for (size_t k = items.size(); k-- > 0;) f(*items[k], k);
    };
    const PatternPlace place{static_cast<float>(frame.x), static_cast<float>(frame.y), 1};
    const Map& shape = M.shape;
    const auto& per = M.per;
    const auto& bevelPaint = M.bevelPaint;
    Buf contentBuf(big);
    for (size_t i = 0; i < contentBuf.px.size(); ++i) contentBuf.px[i] = toStraight(content + i * 4);

    // Ce qui est dessous, sur big
    Buf before(r), work(big);
    for (int y = 0; y < r.h; ++y)
        for (int x = 0; x < r.w; ++x) {
            const Px p = toStraight(out + y * stride + x * 4);
            before.px[static_cast<size_t>(y) * r.w + x] = p;
            work.px[static_cast<size_t>(y + r.y - big.y) * w + (x + r.x - big.x)] = p;
        }

    // Effets extérieurs : ombres portées, puis lueurs externes
    const float seeThrough = (layerBlend == BlendMode::Normal || layerBlend == BlendMode::Dissolve || layerBlend == BlendMode::PassThrough) ? 1 - fillOpacity : 1.f;
    rev([&](const Effect& e, size_t k) {
        if (e.kind != FxKind::DropShadow) return;
        Map m = per[k][0];
        if (e.knocksOut)
            for (size_t i = 0; i < m.v.size(); ++i) m.v[i] *= 1 - shape.v[i] * seeThrough;
        paintColor(work, m, e.color, e.blend, e.opacity);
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
    const float contentFill = interiorGroup ? 1.f : fillOpacity;
    Buf lay(big);
    for (size_t i = 0; i < lay.px.size(); ++i) {
        const Px& p = contentBuf.px[i];
        float a = inside(shape.v[i]) ? contentFill : 0.f;
        if (shapeOverride && a > 0) a *= std::min(p[3] / shape.v[i], 1.f); // l'alpha du contenu, comme le fond
        lay.px[i] = {p[0], p[1], p[2], a};
    }
    if (premerge)
        for (size_t i = 0; i < lay.px.size(); ++i) lay.px[i] = compositePx(layerBlend, work.px[i], lay.px[i]);

    Map full(w, h, 0);
    for (size_t i = 0; i < full.v.size(); ++i) full.v[i] = inside(shape.v[i]) ? 1.f : 0.f;
    rev([&](const Effect& e, size_t) {
        if (e.kind != FxKind::PatternOverlay) return;
        PatternPlace p = place;
        p.scale = e.patternScale;
        if (!e.link) p.ax = p.ay = 0;
        paintFill(lay, full, e, FxFill::Pattern, frame, p, e.blend, e.opacity);
    });
    rev([&](const Effect& e, size_t) {
        if (e.kind == FxKind::GradientOverlay) paintFill(lay, full, e, FxFill::Gradient, e.gradient.align ? frame : canvas, place, e.blend, e.opacity);
    });
    rev([&](const Effect& e, size_t) {
        if (e.kind == FxKind::ColorOverlay) paintColor(lay, full, e.color, e.blend, e.opacity);
    });
    rev([&](const Effect& e, size_t k) {
        if (e.kind == FxKind::Satin) paintColor(lay, relativeToShape(per[k][0], shape), e.color, e.blend, e.opacity);
    });
    rev([&](const Effect& e, size_t k) {
        if (e.kind == FxKind::InnerGlow) paintGlow(lay, relativeToShape(per[k][0], shape), e, frame, place);
    });
    if (interiorGroup)
        for (Px& p : lay.px) p[3] *= fillOpacity;
    rev([&](const Effect& e, size_t k) {
        if (e.kind == FxKind::InnerShadow) paintColor(lay, relativeToShape(per[k][0], shape), e.color, e.blend, e.opacity);
    });

    // Contours (distances au bord prises dans les cartes)
    std::vector<const Effect*> strokes;
    for (const Effect* e : items)
        if (e->kind == FxKind::Stroke) strokes.push_back(e);
    const std::vector<float>&din = M.din, &dout = M.dout, &doutExact = M.doutExact;
    // Un contour en dégradé aligné sur le calque s'étend sur le cadre agrandi de sa largeur extérieure
    const auto strokeFrame = [&](const Effect& st) {
        const int grow = std::max(static_cast<int>(std::ceil(std::min(strokeWidths(st).second, kMaxReach))) - 1, 0);
        return Rect{frame.x - grow, frame.y - grow, frame.w + 2 * grow, frame.h + 2 * grow};
    };
    const auto paintStroke = [&](Buf& dst, const Map& m, const Effect& st, BlendMode blend, float op, const std::vector<float>* t) {
        if (t) {
            paint(dst, m,
                  [&](size_t i) {
                      const float u = (*t)[i];
                      const Rgb c = gradientColor(st.gradient, st.gradient.reverse ? 1 - u : u);
                      return Px{c[0], c[1], c[2], 1};
                  },
                  blend, op);
            return;
        }
        PatternPlace p = place;
        p.scale = st.patternScale;
        paintFill(dst, m, st, st.fill, st.gradient.align ? strokeFrame(st) : canvas, p, blend, op);
    };
    // Parties intérieures, par-dessus le calque (de la dernière à la première)
    for (size_t k = strokes.size(); k-- > 0;) {
        const Effect& st = *strokes[k];
        const float inW = strokeWidths(st).first;
        if (inW <= 0) continue;
        const float limit = inW + 0.5f;
        Map m(w, h, 0);
        for (size_t i = 0; i < m.v.size(); ++i) m.v[i] = inside(shape.v[i]) ? std::clamp(limit - din[i], 0.f, 1.f) : 0.f;
        std::vector<float> t;
        if (burst(st)) {
            t.resize(m.v.size());
            const bool center = st.position == StrokePosition::Center;
            for (size_t i = 0; i < t.size(); ++i) t[i] = shapeBurstT(center ? inW - din[i] : din[i], st.size, center);
        }
        if (st.blend == BlendMode::Normal) {
            Buf px(big);
            paintStroke(px, m, st, BlendMode::Normal, st.opacity, t.empty() ? nullptr : &t);
            for (size_t i = 0; i < lay.px.size(); ++i) replaceUnderStroke(lay.px[i], px.px[i], m.v[i]);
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
    // L'alpha de la forme
    for (size_t i = 0; i < lay.px.size(); ++i) lay.px[i][3] *= std::min(shape.v[i], 1.f);

    // Parties extérieures des contours, sous le calque : chaque contour prend la part laissée par ceux du dessus
    if (std::any_of(strokes.begin(), strokes.end(), [](const Effect* s) { return strokeWidths(*s).second > 0; })) {
        const Buf base = work;
        std::vector<Px> acc(work.px.size(), Px{0, 0, 0, 0});
        std::vector<float> cover(work.px.size(), 0);
        for (const Effect* stp : strokes) {
            const Effect& st = *stp;
            const float outW = strokeWidths(st).second;
            if (outW <= 0) continue;
            const std::vector<float>& d = strokeOutsideExact(outW) ? doutExact : dout;
            std::vector<float> share(work.px.size(), 0);
            for (size_t i = 0; i < share.size(); ++i) {
                const float band = std::clamp(outW + 0.5f - d[i], 0.f, 1.f);
                float k = (inside(shape.v[i]) ? band * outlineShare(shape.v[i], lay.px[i][3]) : band) * st.opacity;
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
    const BlendMode mode = premerge || layerBlend == BlendMode::PassThrough ? BlendMode::Normal : layerBlend;
    for (size_t i = 0; i < work.px.size(); ++i)
        if (lay.px[i][3] > 0) work.px[i] = compositePx(mode, work.px[i], lay.px[i]);
    // Estampages : ils ombrent le calque fusionné
    paintBevel(work, BevelPaint::Both, false);

    // Résultat dans out à l'opacité du calque
    for (int y = 0; y < r.h; ++y)
        for (int x = 0; x < r.w; ++x) {
            const Px& a = before.px[static_cast<size_t>(y) * r.w + x];
            const Px& b = work.px[static_cast<size_t>(y + r.y - big.y) * w + (x + r.x - big.x)];
            Px o;
            if (layerBlend == BlendMode::Dissolve) o = dissolveNoise(r.x + x, r.y + y) < layerOpacity ? b : a;
            else o = mixPremul(a, b, layerOpacity);
            toPremul(o, out + y * stride + x * 4);
        }
}

void compositeWithEffects(const LayerStyle& style, const GlobalLight& light, BlendMode layerBlend, uint8_t opacity8, uint8_t fill8, const uint8_t* content, Rect big,
                          Rect frame, Rect canvas, uint8_t* out, std::ptrdiff_t stride, Rect r, const uint8_t* shapeOverride, bool blendInterior)
{
    if (big.w <= 0 || big.h <= 0 || r.empty()) return;
    const auto maps = computeEffectMaps(style, light, content, big, frame, shapeOverride);
    paintEffects(*maps, style, layerBlend, opacity8, fill8, content, frame, canvas, out, stride, r, shapeOverride != nullptr, blendInterior);
}

std::shared_ptr<const EffectMaps> cropEffectMaps(const EffectMaps& maps, Rect r)
{
    const Maps& M = static_cast<const Maps&>(maps);
    auto C = std::make_shared<Maps>();
    C->area = r;
    C->effects = M.effects;
    C->bevelPaint = M.bevelPaint;
    const auto cropMap = [&](const Map& m) {
        Map o(r.w, r.h, 0);
        if (m.v.empty()) return o;
        for (int y = 0; y < r.h; ++y)
            for (int x = 0; x < r.w; ++x) o.v[static_cast<size_t>(y) * r.w + x] = m.get(r.x - M.area.x + x, r.y - M.area.y + y);
        return o;
    };
    // Distances : hors de la zone, loin de tout
    const auto cropDist = [&](const std::vector<float>& d) {
        std::vector<float> o;
        if (d.empty()) return o;
        o.assign(static_cast<size_t>(r.w) * r.h, 1e9f);
        for (int y = 0; y < r.h; ++y)
            for (int x = 0; x < r.w; ++x) {
                const int sx = r.x - M.area.x + x, sy = r.y - M.area.y + y;
                if (sx >= 0 && sy >= 0 && sx < M.area.w && sy < M.area.h) o[static_cast<size_t>(y) * r.w + x] = d[static_cast<size_t>(sy) * M.area.w + sx];
            }
        return o;
    };
    C->shape = cropMap(M.shape);
    for (const auto& list : M.per) {
        std::vector<Map> out;
        for (const Map& m : list) out.push_back(cropMap(m));
        C->per.push_back(std::move(out));
    }
    C->din = cropDist(M.din);
    C->dout = cropDist(M.dout);
    C->doutExact = cropDist(M.doutExact);
    return C;
}

LayerStyle scaleStyle(LayerStyle s, float f)
{
    for (Effect& e : s.items) {
        e.distance *= f;
        e.size *= f;
        e.soften *= f;
        e.patternScale *= f;
        e.gradient.scale *= f;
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

#include "projection.h"

#include "parallel.h"
#include "pixelkinds.h"
#include "scaleaxes.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

namespace img {

namespace {

// Pixels contigus (prémultipliés) à leur place dans le document, transparents hors de leur cadre
template <class K> struct Pixels {
    using T = typename K::T;
    K kind;
    Rect r;
    std::vector<T> px;
    Pixels(K k, Rect rect) : kind(k), r(rect), px(static_cast<size_t>(rect.w) * static_cast<size_t>(rect.h) * K::n) {}
    const T* row(int y) const { return px.data() + static_cast<size_t>(y - r.y) * static_cast<size_t>(r.w) * K::n; }
    const T* at(int x, int y) const
    {
        static const T none[K::n] = {};
        if (x < r.x || y < r.y || x >= r.right() || y >= r.bottom()) return none;
        return row(y) + static_cast<size_t>(x - r.x) * K::n;
    }
};

double keysWeight(double x, double a)
{
    x = std::abs(x);
    if (x < 1) return ((a + 2) * x - (a + 3)) * x * x + 1;
    if (x < 2) return a * (((x - 5) * x + 8) * x - 4);
    return 0;
}

// keysWeight(t - (k - 1), -0.75) pour k de 0 à 3, t de 0 à 1 : sans branche, les quatre se calculent ensemble
inline void cubicWeights(double t, float* w)
{
    constexpr double a = -0.75;
    const auto near = [](double x) { return ((a + 2) * x - (a + 3)) * x * x + 1; };
    const auto far = [](double x) { return a * (((x - 5) * x + 8) * x - 4); };
    w[0] = static_cast<float>(far(t + 1));
    w[1] = static_cast<float>(near(t));
    w[2] = static_cast<float>(near(1 - t));
    w[3] = static_cast<float>(far(2 - t));
}

struct Keys {
    double a = -0.75, stretch = 1;
};

// Filtres bicubiques de Photoshop pour une échelle s, élargis de 1/s en réduction (jusqu'à un quart)
Keys keysFor(ProjectionOptions::Keys kind, double s)
{
    s = std::clamp(s, 0.25, 1.0);
    if (kind == ProjectionOptions::Keys::Smoother) return {-0.625 - 0.5 * (1 - s), 1.15 / s};
    if (kind == ProjectionOptions::Keys::Sharper) return {-1 - 1.6 * (1 - s), 1.05 / s};
    return {-0.75, 1 / s};
}

// Poids des pixels source d'un échantillon pris en u (centre du pixel i : i), à l'échelle scale. Sous un quart, la
// source est d'abord moyennée à quatre fois l'arrivée. edge : indices extrêmes, au-delà desquels le bord se répète.
std::vector<std::pair<int, float>> axisWeights(double u, double scale, Keys k, std::optional<std::pair<int, int>> edge)
{
    const double inner = std::min(4 * scale, 1.0);
    std::optional<std::pair<int, int>> e = edge;
    if (edge && inner < 1)
        e = std::pair{static_cast<int>(std::ceil(edge->first * inner - 1e-9)), static_cast<int>(std::ceil((edge->second + 1.0) * inner - 1e-9)) - 1};
    if (e) e->second = std::max(e->first, e->second);
    u = (u + 0.5) * inner - 0.5;
    if (e) u = std::clamp(u, static_cast<double>(e->first), static_cast<double>(e->second));
    u = std::floor(u) + std::round((u - std::floor(u)) * 128) / 128; // positions au 1/128 de pixel, comme Photoshop
    std::map<int, double> w;
    double total = 0;
    for (int i = static_cast<int>(std::floor(u - 2 * k.stretch)); i <= static_cast<int>(std::ceil(u + 2 * k.stretch)); ++i) {
        const double v = keysWeight((u - i) / k.stretch, k.a);
        if (v == 0) continue;
        total += v;
        const int at = e ? std::clamp(i, e->first, e->second) : i;
        if (inner >= 1) {
            w[at] += v;
            continue;
        }
        const int lo = static_cast<int>(std::floor(at / inner + 1e-9));
        const int hi = std::max(lo + 1, static_cast<int>(std::floor((at + 1) / inner + 1e-9)));
        for (int j = lo; j < hi; ++j) w[edge ? std::clamp(j, edge->first, edge->second) : j] += v / (hi - lo);
    }
    std::vector<std::pair<int, float>> out;
    for (const auto& [i, v] : w) out.emplace_back(i, static_cast<float>(v / total));
    return out;
}

using Weights = std::vector<std::vector<std::pair<int, float>>>;

// Filtre séparable : la ligne y (ou la colonne x) du résultat est la somme pondérée des lignes (colonnes) de s
template <class K> Pixels<K> filterRows(const Pixels<K>& s, Rect dst, const Weights& wy)
{
    constexpr size_t n = K::n;
    Pixels<K> out(s.kind, dst);
    parallelFor(static_cast<size_t>(dst.h), [&](size_t j) {
        std::vector<float> acc(static_cast<size_t>(dst.w) * n);
        for (const auto& [y, w] : wy[j]) {
            if (y < s.r.y || y >= s.r.bottom()) continue;
            const typename K::T* p = s.row(y);
            for (size_t i = 0; i < acc.size(); ++i) acc[i] += w * p[i];
        }
        for (size_t i = 0; i < static_cast<size_t>(dst.w); ++i) s.kind.store(acc.data() + i * n, 1, out.px.data() + (j * static_cast<size_t>(dst.w) + i) * n);
    });
    return out;
}

template <class K> Pixels<K> filterColumns(const Pixels<K>& s, Rect dst, const Weights& wx)
{
    constexpr size_t n = K::n;
    Pixels<K> out(s.kind, dst);
    parallelFor(static_cast<size_t>(dst.h), [&](size_t j) {
        const int y = dst.y + static_cast<int>(j);
        typename K::T* o = out.px.data() + j * static_cast<size_t>(dst.w) * n;
        for (int i = 0; i < dst.w; ++i, o += n) {
            float acc[n] = {};
            for (const auto& [x, w] : wx[static_cast<size_t>(i)]) {
                const typename K::T* p = s.at(x, y);
                for (size_t k = 0; k < n; ++k) acc[k] += w * p[k];
            }
            s.kind.store(acc, 1, o);
        }
    });
    return out;
}

Rect scaledRect(Rect r, double fx, double fy)
{
    const int x0 = static_cast<int>(std::floor(r.x * fx)), y0 = static_cast<int>(std::floor(r.y * fy));
    return {x0, y0, static_cast<int>(std::ceil(r.right() * fx)) - x0, static_cast<int>(std::ceil(r.bottom() * fy)) - y0};
}

// Taille de l'image, aux échelles fx et fy autour de l'origine du document : la largeur avec le filtre kx, puis la
// hauteur avec ky. Un axe à l'échelle 1 n'est pas filtré.
template <class K>
Pixels<K> reduced(Pixels<K> s, double fx, double fy, ProjectionOptions::Keys kx, ProjectionOptions::Keys ky, const std::optional<Rect>& canvas)
{
    const Rect to = scaledRect(s.r, fx, fy);
    const std::optional<Rect> edge = canvas ? std::optional(s.r.united(*canvas)) : std::nullopt;
    const auto weights = [&](int from, int n, double f, ProjectionOptions::Keys kind, std::optional<std::pair<int, int>> e) {
        const Keys k = keysFor(kind, f);
        Weights w;
        for (int i = 0; i < n; ++i) w.push_back(axisWeights((from + i + 0.5) / f - 0.5, f, k, e));
        return w;
    };
    if (fx != 1) s = filterColumns(s, {to.x, s.r.y, to.w, s.r.h}, weights(to.x, to.w, fx, kx, edge ? std::optional(std::pair{edge->x, edge->right() - 1}) : std::nullopt));
    if (fy != 1) s = filterRows(s, to, weights(to.y, to.h, fy, ky, edge ? std::optional(std::pair{edge->y, edge->bottom() - 1}) : std::nullopt));
    return s;
}

// Taille de l'image en bicubique, à l'échelle f : la largeur, puis la hauteur
template <class K> Pixels<K> reduced(const Pixels<K>& s, double f, const std::optional<Rect>& canvas)
{
    return reduced(s, f, f, ProjectionOptions::Keys::None, ProjectionOptions::Keys::None, canvas);
}

bool isVariant(Resample m) { return m == Resample::BicubicSmoother || m == Resample::BicubicSharper || m == Resample::BicubicAutomatic; }

// h ramenée à un dernier terme de 1 (la même application) ; rien quand ce terme est nul ou n'est pas fini
std::optional<Homography> normalized(const Homography& h)
{
    const double w = h.m[8];
    if (!std::isfinite(w) || std::abs(w) <= 1e-12) return std::nullopt;
    Homography out = h;
    for (double& v : out.m) v /= w;
    return out;
}

// L'échelle par axe d'une h affine qui garde les axes de r (ni rotation ni inclinaison, peut-être une symétrie) ; rien
// pour toute autre, y compris avec le moindre terme de perspective (PhotoCraft, axis_scales)
std::optional<std::pair<double, double>> axisScales(const Homography& h, Rect r)
{
    const auto n = normalized(h);
    if (!n) return std::nullopt;
    const auto& m = n->m;
    // L'arrondi laisse une trace d'inclinaison dans un demi-tour. Elle compte par le déplacement qu'elle donne aux
    // pixels de r, qui peut être loin de l'origine.
    const auto still = [](double v, int a, int b) { return std::abs(v) * std::max(std::abs(static_cast<double>(a)), std::abs(static_cast<double>(b))) < 1e-4; };
    // Une boîte déplacée comme rectangle et quadrilatère a une échelle à une erreur d'arrondi de 1 : elle garde sa taille
    const auto whole = [](double k) { return std::abs(k - 1.0) < 1e-9 ? 1.0 : k; };
    if (!still(m[1], r.y, r.bottom()) || !still(m[3], r.x, r.right()) || m[6] != 0.0 || m[7] != 0.0) return std::nullopt;
    return std::pair{whole(std::abs(m[0])), whole(std::abs(m[4]))};
}

using Matrix = std::array<double, 4>; // ligne par ligne

double weightAt(const Homography& h, double x, double y) { return h.m[6] * x + h.m[7] * y + h.m[8]; }

// Dérivée de h au point (x, y) : le déplacement de l'image par pas en x et en y
Matrix jacobian(const Homography& h, double x, double y)
{
    const auto& m = h.m;
    const double w = weightAt(h, x, y);
    const auto [u, v] = h.apply(x, y);
    return {(m[0] - m[6] * u) / w, (m[1] - m[7] * u) / w, (m[3] - m[6] * v) / w, (m[4] - m[7] * v) / w};
}

// Étirements le plus grand et le plus petit d'un pas unité par j (ses valeurs singulières) ; zéros si j n'est pas finie
std::pair<double, double> stretches(const Matrix& j)
{
    double m = 0;
    for (const double v : j) m = std::max(m, std::abs(v));
    if (!(m > 0) || !std::all_of(j.begin(), j.end(), [](double v) { return std::isfinite(v); })) return {0, 0};
    const double a = j[0] / m, b = j[1] / m, c = j[2] / m, d = j[3] / m;
    const double f = a * a + b * b + c * c + d * d, det = std::abs(a * d - b * c);
    const double most = std::sqrt((f + std::sqrt(std::max(f * f - 4 * det * det, 0.0))) / 2);
    return {most * m, det / most * m};
}

// La réduction de chaque axe de la source sous une application de dérivée j : la longueur de l'image de l'axe, bornée
// par keep. Une application qui écrase en biais (réduction tournée, inclinaison qui aplatit) rétrécit une direction
// entre les axes plus que chacun d'eux ; les deux axes descendent alors ensemble, jusqu'à ce qu'aucune direction ne
// rétrécisse encore sous √(σmin / σmax), ce que laisse un facteur unique, ni sous 50 %, où le cubique simple commence à
// créneler (le plus bas des deux). PhotoCraft, axis_factors.
template <class F> std::pair<double, double> axisFactors(const Matrix& j, F keep)
{
    const double fx = keep(std::hypot(j[0], j[2])), fy = keep(std::hypot(j[1], j[3]));
    const auto [most, least] = stretches(j);
    const double left = stretches({j[0] / fx, j[1] / fy, j[2] / fx, j[3] / fy}).second;
    const double target = most > 0 ? std::min(std::sqrt(least / most), 0.5) : 0;
    if (left < target) return {keep(fx * left / target), keep(fy * left / target)};
    return {fx, fy};
}

// L'échelle à laquelle réduire chaque axe de la source avant qu'une h affine l'échantillonne, 1 pour un axe qui ne
// rétrécit pas ; rien pour une perspective, dont l'échelle change d'un point à l'autre de r. one : l'échelle unique
// √|det J|, qu'une réduction uniforme, tournée ou non, garde sur les deux axes. PhotoCraft, affine_scales.
std::optional<std::pair<double, double>> affineScales(const Homography& h, Rect r, double one)
{
    // Un quadrilatère laisse des termes projectifs de l'ordre de l'arrondi : c'est leur effet sur r qui compte
    const double first = weightAt(h, r.x, r.y);
    if (!std::isfinite(first) || first == 0) return std::nullopt;
    for (const auto& [x, y] : {std::pair{r.right(), r.y}, {r.right(), r.bottom()}, {r.x, r.bottom()}})
        if (std::abs(weightAt(h, x, y) - first) > 1e-9 * std::abs(first)) return std::nullopt;
    const Matrix j = jacobian(h, r.x, r.y);
    const auto off = [&](double a, double b) { return std::abs(std::hypot(a, b) - one) > 1e-6 * one; };
    if (!off(j[0], j[2]) && !off(j[1], j[3])) return std::pair{one, one};
    return axisFactors(j, [](double f) { return f > 0 && f < 0.999 ? std::max(f, 1.0 / 64) : 1.0; });
}

// Filtre de Keys (a, étirement) d'un axe après une réduction éventuelle : celui du Bicubique, ou celui de Bicubique plus
// lisse ou plus net à pleine échelle
struct Sampling {
    double a = -0.75, stretch = 1;
};

Sampling samplingOf(ProjectionOptions::Keys kind)
{
    if (kind == ProjectionOptions::Keys::Smoother) return {-0.625, 1.15};
    if (kind == ProjectionOptions::Keys::Sharper) return {-1.0, 1.05};
    return {};
}

// Poids normalisés du filtre k pour un échantillon à t (0 à 1) après le pixel i : les pixels de i + 1 − n à i + n,
// n = ⌈2 × étirement⌉ (3 au plus). Rend n.
int keysTaps(double t, Sampling k, float w[6])
{
    const int n = std::clamp(static_cast<int>(std::ceil(2.0 * k.stretch)), 2, 3);
    double v[6], total = 0;
    for (int i = 0; i < 2 * n; ++i) total += v[i] = keysWeight((t - (i + 1 - n)) / k.stretch, k.a);
    for (int i = 0; i < 2 * n; ++i) w[i] = static_cast<float>(std::abs(total) > 1e-12 ? v[i] / total : v[i]);
    return n;
}

// Échelle locale de h au point (x, y) : racine de l'aire d'un pixel
double localScale(const Homography& h, double x, double y)
{
    const auto a = h.apply(x - 0.5, y), b = h.apply(x + 0.5, y), c = h.apply(x, y - 0.5), d = h.apply(x, y + 0.5);
    return std::sqrt(std::abs((b.first - a.first) * (d.second - c.second) - (b.second - a.second) * (d.first - c.first)));
}

double extent(double e) { return std::isfinite(e) && e > 1e-12 ? e : 1.0; }

enum class Frame { Filter, Turn, Shrink };

// Le filtre déborde d'un pixel. La transformation manuelle garde seulement les colonnes entre
// les coins arrondis et les lignes touchées. Une échelle droite arrondit les quatre côtés.
std::optional<Rect> projectedBounds(const Homography& h, const std::array<double, 4>& span, Frame frame, double reach = 1 << 20)
{
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    for (const auto& [cx, cy] : {std::pair{span[0], span[1]}, {span[2], span[1]}, {span[2], span[3]}, {span[0], span[3]}}) {
        const auto [px, py] = h.apply(cx, cy);
        if (!std::isfinite(px) || !std::isfinite(py)) return std::nullopt;
        x0 = std::min(x0, px), y0 = std::min(y0, py), x1 = std::max(x1, px), y1 = std::max(y1, py);
    }
    const auto limit = [reach](double v) { return static_cast<int>(std::clamp(v, -reach, reach)); };
    // Éviter qu'un quart de tour n'ajoute une ligne par simple erreur d'arrondi.
    const auto lo = [&](double v) { return limit(std::floor(v + 1e-6)); };
    const auto hi = [&](double v) { return limit(std::ceil(v - 1e-6)); };
    if (frame == Frame::Filter) return Rect{lo(x0) - 1, lo(y0) - 1, hi(x1) - lo(x0) + 2, hi(y1) - lo(y0) + 2};
    if (frame == Frame::Shrink) {
        // Les moitiés s'arrondissent vers le haut, aussi sous zéro : un bord en −5,5 se dessine en −5 (mesure de PhotoCraft)
        const auto up = [&](double v) { return limit(std::floor(v + 0.5)); };
        const int left = up(x0), top = up(y0);
        return Rect{left, top, up(x1) - left, up(y1) - top};
    }
    int left = limit(std::round(x0)), right = limit(std::round(x1));
    if (left == right) left = lo(x0), right = hi(x1); // trait plus fin qu'une colonne
    return Rect{left, lo(y0), right - left, hi(y1) - lo(y0)};
}

// Bicubique par une perspective (Torsion, Perspective) : chaque pixel d'arrivée est filtré pour sa propre réduction, le
// long de chaque axe de la source, car aucune réduction préalable ne convient à une application qui rétrécit chaque
// partie d'une quantité différente (PhotoCraft, crates/algo/src/transform/per_pixel.rs).
//
// La source est réduite de 2⁻ᵃ en x et de 2⁻ᵇ en y dans des cases (a, b), (0, 0) étant la source elle-même. Un pixel
// lit, par axe, l'octave la plus fine qui n'est pas plus petite que son facteur, avec un filtre de Keys élargi de ce que
// cette octave laisse, et passe en fondu à la suivante avant que le filtre ne double. Seules les cases lues sont faites.
constexpr int kOctaves = 7;        // la dernière, 2⁻⁶, est le 1/64 où s'arrête toute réduction préalable
constexpr double kFadeStart = 0.75; // début, dans une octave, du fondu vers la suivante
constexpr int kWideTaps = 9;       // échantillons d'un filtre élargi au double

double octaveScale(int a) { return 1.0 / (1 << a); }

// Le filtre d'un axe : les deux octaves lues, l'élargissement de leur filtre (1 à 2) et leur poids
struct Octaves {
    struct Entry {
        int octave;
        double widened, weight;
    };
    std::array<Entry, 2> entry;
    explicit Octaves(double f)
    {
        const double e = std::clamp(-std::log2(f), 0.0, kOctaves - 1.0), t = e - std::floor(e);
        const int a = static_cast<int>(e);
        const double next = a + 1 < kOctaves ? std::max((t - kFadeStart) / (1 - kFadeStart), 0.0) : 0.0;
        entry = {Entry{a, std::exp2(t), 1 - next}, Entry{a + 1, 1.0, next}};
    }
};

struct PixelFilter {
    double u, v;
    Octaves x, y;
    double coverage; // part du pixel que couvre la source transformée
};

struct PerspectiveMap {
    Homography h, inv;
    Rect edge;
    double front = 0; // signe de w de l'inverse du côté visible de l'horizon, 0 : pas d'horizon
    double least = 0; // le plus petit w de l'inverse sur la source, quand elle est toute du même côté ; sinon 0

    Rect cell(int a, int b) const { return scaledRect(edge, octaveScale(a), octaveScale(b)); }

    // Le carré du pixel (x, y), ramené dans la source, la touche-t-il ? Près de l'horizon, l'étendue prise au centre du
    // pixel va bien plus loin que lui.
    bool touches(int x, int y) const
    {
        const std::array<std::pair<double, double>, 4> square{{{x, y}, {x + 1, y}, {x + 1, y + 1}, {x, y + 1}}};
        std::array<double, 4> w{};
        for (size_t i = 0; i < 4; ++i) w[i] = weightAt(inv, square[i].first, square[i].second);
        double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
        const auto add = [&](double px, double py) {
            const auto [u, v] = inv.apply(px, py);
            x0 = std::min(x0, u), y0 = std::min(y0, v), x1 = std::max(x1, u), y1 = std::max(y1, v);
        };
        if (least > 0) {
            for (size_t i = 0; i < 4; ++i) {
                const auto &p = square[i], &q = square[(i + 1) % 4];
                const double dp = front * w[i] - least, dq = front * w[(i + 1) % 4] - least;
                if (dp >= 0) add(p.first, p.second);
                if ((dp >= 0) != (dq >= 0)) add(p.first + (q.first - p.first) * dp / (dp - dq), p.second + (q.second - p.second) * dp / (dp - dq));
            }
            if (x0 > x1) return false;
        } else {
            if (std::any_of(w.begin(), w.end(), [](double v) { return v <= 0; }) && std::any_of(w.begin(), w.end(), [](double v) { return v >= 0; })) return true;
            for (const auto& p : square) add(p.first, p.second);
        }
        return std::floor(x0) < edge.right() && std::ceil(x1) > edge.x && std::floor(y0) < edge.bottom() && std::ceil(y1) > edge.y;
    }

    std::optional<PixelFilter> filter(int x, int y) const
    {
        const double px = x + 0.5, py = y + 0.5;
        if (front != 0 && front * weightAt(inv, px, py) <= 0) return std::nullopt;
        const auto [u, v] = inv.apply(px, py);
        if (!std::isfinite(u) || !std::isfinite(v)) return std::nullopt;
        const Matrix back = jacobian(inv, px, py);
        const auto share = [](double p, double reach, int lo, int hi) {
            const double e = extent(reach);
            return std::clamp((std::min(p + e / 2, double(hi)) - std::max(p - e / 2, double(lo))) / e, 0.0, 1.0);
        };
        const double coverage = share(u, std::abs(back[0]) + std::abs(back[1]), edge.x, edge.right()) *
                                share(v, std::abs(back[2]) + std::abs(back[3]), edge.y, edge.bottom());
        if (!(coverage > 0)) return std::nullopt;
        const bool centred = u >= edge.x && u <= edge.right() && v >= edge.y && v <= edge.bottom();
        if (!centred && !touches(x, y)) return std::nullopt;
        // Un facteur à peine sous 1 n'est pas arrondi : le filtre change continûment d'un pixel au suivant
        const auto [fx, fy] = axisFactors(jacobian(h, u, v), [](double f) { return std::isfinite(f) && f > 0 ? std::clamp(f, 1.0 / 64, 1.0) : 1.0; });
        return PixelFilter{u, v, Octaves(fx), Octaves(fy), coverage};
    }
};

// Premier et dernier pixel que lit autour de p un filtre élargi de r
std::pair<int, int> tapSpan(double p, double r) { return {static_cast<int>(std::floor(p - 2 * r)) + 1, static_cast<int>(std::ceil(p + 2 * r)) - 1}; }

struct WideTaps {
    std::array<int, kWideTaps> at{};
    std::array<float, kWideTaps> weight{};
    int count = 0;
    WideTaps(double p, double r, int lo, int hi)
    {
        const auto [first, last] = tapSpan(p, r);
        double total = 0;
        std::array<double, kWideTaps> v{};
        for (int i = first; i <= last && count < kWideTaps; ++i, ++count) {
            at[static_cast<size_t>(count)] = std::clamp(i, lo, hi - 1);
            total += v[static_cast<size_t>(count)] = keysWeight((p - i) / r, -0.75);
        }
        for (size_t i = 0; i < static_cast<size_t>(count); ++i) weight[i] = static_cast<float>(v[i] / total);
    }
};

template <class K> void drawPerspective(const Pixels<K>& s, const PerspectiveMap& map, Rect dst, TileBuffer& to)
{
    using T = typename K::T;
    constexpr int channels = K::n;
    using Boxes = std::array<Rect, kOctaves * kOctaves>;
    const auto index = [](int a, int b) { return static_cast<size_t>(a * kOctaves + b); };
    // Ce que les pixels d'arrivée lisent de chaque case
    std::vector<Boxes> perRow(static_cast<size_t>(dst.h));
    parallelFor(static_cast<size_t>(dst.h), [&](size_t j) {
        for (int i = 0; i < dst.w; ++i) {
            const auto f = map.filter(dst.x + i, dst.y + static_cast<int>(j));
            if (!f) continue;
            for (const auto& ex : f->x.entry)
                for (const auto& ey : f->y.entry) {
                    if (ex.weight <= 0 || ey.weight <= 0) continue;
                    const Rect cell = map.cell(ex.octave, ey.octave);
                    const auto [x0, x1] = tapSpan(f->u * octaveScale(ex.octave) - 0.5, ex.widened);
                    const auto [y0, y1] = tapSpan(f->v * octaveScale(ey.octave) - 0.5, ey.widened);
                    const int l = std::clamp(x0, cell.x, cell.right() - 1), r = std::clamp(x1, cell.x, cell.right() - 1);
                    const int t = std::clamp(y0, cell.y, cell.bottom() - 1), b = std::clamp(y1, cell.y, cell.bottom() - 1);
                    Rect& box = perRow[j][index(ex.octave, ey.octave)];
                    box = box.united({l, t, r - l + 1, b - t + 1});
                }
        }
    });
    Boxes boxes{};
    for (const Boxes& row : perRow)
        for (size_t i = 0; i < boxes.size(); ++i) boxes[i] = boxes[i].united(row[i]);
    // Les cases, réduites en x une fois par octave a. Les réductions répètent le bord de la source : seule la part
    // couverte adoucit le contour.
    std::vector<std::optional<Pixels<K>>> cells(boxes.size());
    const auto weights = [](int from, int n, double f, std::pair<int, int> edge) {
        const Keys k = keysFor(ProjectionOptions::Keys::None, f);
        Weights w;
        for (int i = 0; i < n; ++i) w.push_back(axisWeights((from + i + 0.5) / f - 0.5, f, k, edge));
        return w;
    };
    const Rect& edge = map.edge;
    for (int a = 0; a < kOctaves; ++a) {
        Rect need;
        for (int b = 0; b < kOctaves; ++b) {
            const Rect& box = boxes[index(a, b)];
            if (box.empty() || (a == 0 && b == 0)) continue;
            const int pad = b > 0 ? (2 << b) + 4 : 0;
            need = need.united({box.x, box.y * (1 << b) - pad, box.w, box.h * (1 << b) + 2 * pad});
        }
        if (need.empty()) continue;
        std::optional<Pixels<K>> narrow;
        if (a > 0) {
            // Le bord haut et bas se répète en y : ses lignes sont toujours lues
            const int y0 = std::clamp(need.y, edge.y, edge.bottom() - 1), y1 = std::clamp(need.bottom(), y0 + 1, edge.bottom());
            narrow = filterColumns(s, {need.x, y0, need.w, y1 - y0}, weights(need.x, need.w, octaveScale(a), {edge.x, edge.right() - 1}));
        }
        const Pixels<K>& columns = narrow ? *narrow : s;
        for (int b = 0; b < kOctaves; ++b) {
            const Rect& box = boxes[index(a, b)];
            if (box.empty() || (a == 0 && b == 0)) continue;
            if (b == 0) {
                cells[index(a, b)] = columns;
                continue;
            }
            const Weights wy = weights(box.y, box.h, octaveScale(b), {edge.y, edge.bottom() - 1});
            if (narrow) {
                Pixels<K> out = filterRows(columns, {need.x, box.y, need.w, box.h}, wy);
                cells[index(a, b)] = std::move(out);
            } else {
                // Lignes de la source mises à la largeur voulue avant d'être réduites
                const int y0 = std::max(edge.y, need.y), y1 = std::min(edge.bottom(), need.bottom());
                Pixels<K> part(s.kind, {box.x, y0, box.w, std::max(y1 - y0, 1)});
                for (int y = part.r.y; y < part.r.bottom(); ++y)
                    for (int x = part.r.x; x < part.r.right(); ++x)
                        std::copy_n(s.at(x, y), channels, part.px.data() + (static_cast<size_t>(y - part.r.y) * static_cast<size_t>(part.r.w) + static_cast<size_t>(x - part.r.x)) * channels);
                cells[index(a, b)] = filterRows(part, {box.x, box.y, box.w, box.h}, wy);
            }
        }
    }
    std::vector<T> band;
    for (int y0 = dst.y; y0 < dst.bottom();) {
        const int y1 = std::min(dst.bottom(), (floorDiv(y0, kTile) + 1) * kTile);
        band.assign(static_cast<size_t>(dst.w) * static_cast<size_t>(y1 - y0) * channels, T{});
        parallelFor(static_cast<size_t>(y1 - y0), [&](size_t j) {
            T* o = band.data() + j * static_cast<size_t>(dst.w) * channels;
            for (int i = 0; i < dst.w; ++i, o += channels) {
                const auto f = map.filter(dst.x + i, y0 + static_cast<int>(j));
                if (!f) continue;
                float acc[channels] = {};
                for (const auto& ex : f->x.entry)
                    for (const auto& ey : f->y.entry) {
                        if (ex.weight <= 0 || ey.weight <= 0) continue;
                        const auto& made = cells[index(ex.octave, ey.octave)];
                        const Pixels<K>& from = made ? *made : s;
                        const Rect cell = map.cell(ex.octave, ey.octave);
                        const WideTaps cols(f->u * octaveScale(ex.octave) - 0.5, ex.widened, cell.x, cell.right());
                        const WideTaps rows(f->v * octaveScale(ey.octave) - 0.5, ey.widened, cell.y, cell.bottom());
                        const float share = static_cast<float>(ex.weight * ey.weight);
                        for (size_t b = 0; b < static_cast<size_t>(rows.count); ++b)
                            for (size_t a = 0; a < static_cast<size_t>(cols.count); ++a) {
                                const T* p = from.at(cols.at[a], rows.at[b]);
                                const float m = cols.weight[a] * rows.weight[b] * share;
                                for (int c = 0; c < channels; ++c) acc[c] += m * p[c];
                            }
                    }
                s.kind.store(acc, static_cast<float>(f->coverage), o);
            }
        });
        s.kind.write(to, {dst.x, y0, dst.w, y1 - y0}, band.data());
        y0 = y1;
    }
}

template <class K> Layer projected(const Layer& source, const Homography& forward, Resample method, const ProjectionOptions& options, K kind)
{
    using T = typename K::T;
    constexpr int channels = K::n;
    Layer out = source;
    out.mask.reset();
    out.pixels.clear();
    out.x = out.y = 0;
    const Rect content = contentBounds(source);
    auto inverse = forward.inverted();
    if (content.empty() || !inverse || (options.clip && options.clip->empty())) return out;
    Rect edge = options.source ? options.source->united(content) : content; // hors d'elle, son bord se répète
    // Les variantes du bicubique sont celles de la transformation manuelle ; un recadrage garde son propre filtre
    const bool free = !options.crop && options.keys == ProjectionOptions::Keys::None;
    // Un simple déplacement n'a pas d'échelle que les variantes puissent filtrer : il garde l'échantillonnage du Bicubique
    if (free && isVariant(method) && axisScales(forward, edge) == std::optional(std::pair{1.0, 1.0})) method = Resample::Bicubic;
    // Une transformation qui garde les axes (échelle et déplacement), en Bicubique plus lisse, plus net ou automatique,
    // se dessine comme dans l'application de référence : les passes de Taille de l'image dans la boîte arrondie.
    // Un objet dynamique y passe aussi, avec les bords de son contenu (PhotoCraft #28339).
    const bool ownEdge = options.source && options.canvas == options.source && edge == *options.source;
    if (free && isVariant(method) && (ownEdge || (!options.canvas && !options.source))) {
        const auto scales = axisScales(forward, edge);
        const auto n = normalized(forward);
        if (scales && n && n->m[0] > 0 && n->m[4] > 0) {
            const AxisFilter filter = method == Resample::BicubicSmoother ? AxisFilter::Smoother : method == Resample::BicubicSharper ? AxisFilter::Sharper : AxisFilter::Automatic;
            if (auto done = scaleAxes(source, edge, {scales->first, scales->second, n->m[0] * edge.x + n->m[2], n->m[4] * edge.y + n->m[5]}, filter, options.clip))
                return std::move(*done);
        }
    }
    Pixels<K> s(kind, content);
    kind.read(source.pixels, s.r.translated(-source.x, -source.y), s.px.data());
    // Étendue exacte de la source : réduite, elle finit entre deux pixels (PhotoCraft l'arrondit et déborde d'un pixel)
    std::array<double, 4> span{double(edge.x), double(edge.y), double(edge.right()), double(edge.bottom())};
    Homography h = forward;
    const bool aligned = h.m[1] == 0 && h.m[3] == 0 && h.m[6] == 0 && h.m[7] == 0;
    const bool keys = options.keys != ProjectionOptions::Keys::None && method == Resample::Bicubic && aligned;
    const bool smooth = !options.crop && !options.canvas && !options.source && options.keys == ProjectionOptions::Keys::None && method != Resample::Nearest;
    const bool eight = !source.pixels.color() || source.pixels.color()->format.sample == SampleType::U8;
    const double sx = std::abs(h.m[0]), sy = std::abs(h.m[4]), unit = std::abs(h.m[8]);
    // Une échelle droite a des bords nets et opaques à ses coins arrondis, à toute profondeur (PhotoCraft #25183, #28926).
    // Trop mince pour garder un pixel, elle reste sur le contour adouci, sauf une réduction à 8 bits, alors vide. Un
    // déplacement écrit en quadrilatère a une échelle à une erreur d'arrondi de 1 : elle ne compte que posée sur des pixels entiers.
    const auto hardEdged = [&] {
        if (!smooth || !aligned || !std::isfinite(unit) || !std::isfinite(sx) || !std::isfinite(sy) || sx <= 0 || sy <= 0 || (sx == unit && sy == unit)) return false;
        const bool reduced8 = eight && sx <= unit && sy <= unit;
        const auto whole = [](std::pair<double, double> c) { return std::abs(c.first - std::round(c.first)) < 1e-6 && std::abs(c.second - std::round(c.second)) < 1e-6; };
        if (axisScales(h, edge) == std::optional(std::pair{1.0, 1.0}) && !(whole(h.apply(span[0], span[1])) && whole(h.apply(span[2], span[3])))) return false;
        if (reduced8) return true;
        const auto rounded = projectedBounds(h, span, Frame::Shrink);
        return rounded && !rounded->empty();
    };
    const bool hard = hardEdged();
    // Les coins d'origine déterminent les limites du contenu, même après une pré-réduction bicubique.
    const auto given = span;
    // Bicubique automatique choisit plus net ou plus lisse par axe quand la transformation garde les axes, et vaut le
    // Bicubique pour toute autre. Les deux autres gardent leur filtre sur les deux axes.
    const auto axes = free && (isVariant(method) || method == Resample::Bicubic) ? axisScales(h, edge) : std::nullopt;
    if (free && method == Resample::BicubicAutomatic && !axes) method = Resample::Bicubic;
    const bool variant = free && isVariant(method);
    Sampling kernelX, kernelY;
    bool perPixel = false;
    if ((method == Resample::Bicubic && !keys) || variant) {
        const auto [cx, cy] = options.clip ? inverse->apply(options.clip->x + options.clip->w / 2.0, options.clip->y + options.clip->h / 2.0)
                                           : std::pair{edge.x + edge.w / 2.0, edge.y + edge.h / 2.0};
        const double scale = localScale(h, cx, cy);
        double fx = 1, fy = 1;
        using Filter = ProjectionOptions::Keys;
        Filter filterX = Filter::None, filterY = Filter::None;
        // Chaque axe a son échelle : un facteur commun rend flou celui qui rétrécit le moins (PhotoCraft #27069). Un
        // recadrage garde le facteur unique, une perspective en Bicubique est filtrée pixel par pixel.
        const auto scales = free ? (axes ? axes : affineScales(h, edge, scale)) : std::nullopt;
        if (!variant) {
            const auto [kx, ky] = scales.value_or(std::pair{scale, scale});
            perPixel = free && !scales;
            if (!perPixel && kx > 0 && kx < 0.999) fx = std::max(kx, 1.0 / 64);
            if (!perPixel && ky > 0 && ky < 0.999) fy = std::max(ky, 1.0 / 64);
        } else {
            // Chaque axe qui rétrécit est d'abord réduit par son filtre, comme le fait Taille de l'image ; l'échantillonnage
            // lit ensuite l'image réduite à peu près à 1:1.
            const auto [kx, ky] = scales.value_or(std::pair{scale, scale});
            const auto perAxis = [&](double k) {
                if (method == Resample::BicubicAutomatic) return k < 1 ? Filter::Sharper : k > 1 ? Filter::Smoother : Filter::None;
                return method == Resample::BicubicSmoother ? Filter::Smoother : Filter::Sharper;
            };
            filterX = perAxis(kx), filterY = perAxis(ky);
            if (kx < 0.999 && kx > 0) fx = std::max(kx, 1.0 / 64);
            if (ky < 0.999 && ky > 0) fy = std::max(ky, 1.0 / 64);
            // Un axe réduit se lit à 1:1 en Bicubique simple, comme celui qui garde sa taille ; celui qui grandit
            // s'échantillonne avec le filtre propre à sa méthode.
            const auto plain = [&](double k) { return k < 0.999 || (axes && k <= 1); };
            if (!plain(kx)) kernelX = samplingOf(filterX);
            if (!plain(ky)) kernelY = samplingOf(filterY);
        }
        if (fx != 1 || fy != 1) {
            s = reduced(std::move(s), fx, fy, filterX, filterY, hard ? std::optional(edge) : options.canvas);
            h = h * Homography{{1 / fx, 0, 0, 0, 1 / fy, 0, 0, 0, 1}};
            edge = scaledRect(edge, fx, fy);
            if (options.canvas) span = {span[0] * fx, span[1] * fy, span[2] * fx, span[3] * fy};
            else span = {double(edge.x), double(edge.y), double(edge.right()), double(edge.bottom())};
            inverse = h.inverted();
            if (!inverse) return out;
        }
    }
    const Homography inv = *inverse;
    const auto w = weightAt;
    // Une source à cheval sur l'horizon ne montre que sa face avant : celle de la zone d'arrivée d'un recadrage, sinon
    // celle du plus grand nombre de coins (le milieu à égalité)
    const double ex0 = edge.x - 1, ey0 = edge.y - 1, ex1 = edge.right() + 1, ey1 = edge.bottom() + 1;
    const double fw[4] = {w(h, ex0, ey0), w(h, ex1, ey0), w(h, ex1, ey1), w(h, ex0, ey1)};
    const bool oneSide = std::all_of(fw, fw + 4, [](double v) { return v > 0; }) || std::all_of(fw, fw + 4, [](double v) { return v < 0; });
    double front = 0; // signe voulu, 0 : pas d'horizon
    if (!oneSide && options.clip) {
        front = w(inv, options.clip->x + options.clip->w / 2.0, options.clip->y + options.clip->h / 2.0);
    } else if (!oneSide) {
        const int ahead = (w(h, edge.x, edge.y) > 0) + (w(h, edge.right(), edge.y) > 0) + (w(h, edge.right(), edge.bottom()) > 0) + (w(h, edge.x, edge.bottom()) > 0);
        front = ahead != 2 ? ahead - 2 : w(h, edge.x + edge.w / 2.0, edge.y + edge.h / 2.0) >= 0 ? 1 : -1;
    }
    // Garder les tuiles entières du filtre pour estimer la surface d'un pixel. Seule la réduction
    // droite borne d'emblée le rendu, y compris si l'on n'en demande qu'une partie.
    const auto keep = oneSide && smooth && !aligned ? projectedBounds(forward, given, Frame::Turn) : std::nullopt;
    Rect dst;
    if (options.clip && !oneSide) {
        dst = *options.clip;
    } else {
        const auto bounds = hard ? projectedBounds(forward, given, Frame::Shrink)
                                 : projectedBounds(h, span, Frame::Filter, oneSide ? 1 << 20 : 1 << 15);
        if (!bounds) return out;
        dst = options.clip ? bounds->intersected(*options.clip) : *bounds;
    }
    if (dst.empty()) return out;
    if (perPixel) {
        PerspectiveMap map{h, inv, edge, front, 0};
        if (oneSide) {
            map.front = fw[0] > 0 ? 1 : -1;
            map.least = 1 / std::max({std::abs(fw[0]), std::abs(fw[1]), std::abs(fw[2]), std::abs(fw[3])});
        }
        drawPerspective(s, map, keep ? dst.intersected(*keep) : dst, out.pixels);
        out.pixels.pruneEmpty();
        return out;
    }

    // Filtre d'un recadrage droit : séparable, poids par colonne et par ligne d'arrivée
    Weights wx, wy;
    if (keys) {
        if (options.canvas) edge = edge.united(*options.canvas);
        const double sx = std::abs(h.m[0] / h.m[8]), sy = std::abs(h.m[4] / h.m[8]);
        const Keys k = keysFor(options.keys, sy != 1 ? sy : sx);
        for (int i = 0; i < dst.w; ++i) wx.push_back(axisWeights(inv.apply(dst.x + i + 0.5, 0).first - 0.5, sx, k, std::pair{edge.x, edge.right() - 1}));
        for (int j = 0; j < dst.h; ++j) wy.push_back(axisWeights(inv.apply(0, dst.y + j + 0.5).second - 0.5, sy, k, std::pair{edge.y, edge.bottom() - 1}));
    }

    // Par rangées de tuiles d'arrivée : la mémoire reste bornée pour les très grandes images
    const auto floorTile = [](int v) { return floorDiv(v, kTile); };
    std::vector<T> band;
    const int tileRows = keys ? 1 : static_cast<int>(std::clamp<int64_t>((int64_t(64) << 20) / (int64_t(dst.w) * kTile * channels * static_cast<int>(sizeof(T))), 1, 16));
    for (int y0 = dst.y; y0 < dst.bottom();) {
        const int y1 = std::min(dst.bottom(), (floorTile(y0) + tileRows) * kTile);
        band.resize(static_cast<size_t>(dst.w) * static_cast<size_t>(y1 - y0) * channels); // chaque rangée est écrite plus bas
        if (keys) {
            // Lignes source utiles, filtrées en largeur d'abord
            std::map<int, size_t> rows;
            for (int y = y0; y < y1; ++y)
                for (const auto& [sy, v] : wy[static_cast<size_t>(y - dst.y)])
                    if (sy >= s.r.y && sy < s.r.bottom()) rows.emplace(sy, 0);
            std::vector<int> order;
            for (auto& [sy, at] : rows) at = order.size(), order.push_back(sy);
            const size_t stride = static_cast<size_t>(dst.w) * channels;
            std::vector<float> wide(order.size() * stride);
            parallelFor(order.size(), [&](size_t n) {
                float* o = wide.data() + n * stride;
                for (int i = 0; i < dst.w; ++i, o += channels)
                    for (const auto& [x, v] : wx[static_cast<size_t>(i)]) {
                        const T* p = s.at(x, order[n]);
                        for (int c = 0; c < channels; ++c) o[c] += v * p[c];
                    }
            });
            parallelFor(static_cast<size_t>(y1 - y0), [&](size_t j) {
                std::vector<float> acc(stride);
                const int y = y0 + static_cast<int>(j);
                for (const auto& [sy, v] : wy[static_cast<size_t>(y - dst.y)]) {
                    const auto it = rows.find(sy);
                    if (it == rows.end()) continue;
                    const float* p = wide.data() + it->second * stride;
                    for (size_t i = 0; i < stride; ++i) acc[i] += v * p[i];
                }
                const double footU = extent(std::abs(inv.m[0] / inv.m[8])), footV = extent(std::abs(inv.m[4] / inv.m[8]));
                for (int i = 0; i < dst.w; ++i) {
                    const auto [u, v] = inv.apply(dst.x + i + 0.5, y + 0.5);
                    const double cu = std::clamp(std::min(u - edge.x, edge.right() - u) / footU + 0.5, 0.0, 1.0);
                    const double cv = std::clamp(std::min(v - edge.y, edge.bottom() - v) / footV + 0.5, 0.0, 1.0);
                    kind.store(acc.data() + static_cast<size_t>(i) * channels, static_cast<float>(cu * cv), band.data() + (j * static_cast<size_t>(dst.w) + static_cast<size_t>(i)) * channels);
                }
            });
        } else {
            // Étendue d'un pixel d'arrivée dans la source, prise au milieu de chaque tuile
            std::vector<std::array<double, 2>> foot;
            const int t0 = floorTile(dst.x), r0 = floorTile(y0), columns = floorTile(dst.right() - 1) - t0 + 1;
            for (int row = r0; row <= floorTile(y1 - 1); ++row)
                for (int t = t0; t < t0 + columns; ++t) {
                    const double mx = (std::max(dst.x, t * kTile) + std::min(dst.right(), (t + 1) * kTile)) / 2.0;
                    const double my = (std::max(dst.y, row * kTile) + std::min(dst.bottom(), (row + 1) * kTile)) / 2.0;
                    const auto o = inv.apply(mx, my), dx = inv.apply(mx + 1, my), dy = inv.apply(mx, my + 1);
                    foot.push_back({extent(std::abs(dx.first - o.first) + std::abs(dy.first - o.first)), extent(std::abs(dx.second - o.second) + std::abs(dy.second - o.second))});
                }
            const auto px = [&](int x, int y) { return s.at(std::clamp(x, edge.x, edge.right() - 1), std::clamp(y, edge.y, edge.bottom() - 1)); };
            // Une boîte où l'interpolation bicubique d'une transformation sans perspective ne touche aucun bord
            const Rect whole = edge.intersected(s.r);
            const bool flat = !variant && method != Resample::Nearest && method != Resample::Bilinear && front == 0 && inv.m[6] == 0 && inv.m[7] == 0 && inv.m[8] == 1;
            double reachU = 0, reachV = 0;
            for (const auto& [footU, footV] : foot) reachU = std::max(reachU, footU), reachV = std::max(reachV, footV);
            const std::array<double, 4> safe{std::max(span[0] + reachU, whole.x + 2.5), std::max(span[1] + reachV, whole.y + 2.5), std::min(span[2] - reachU, whole.right() - 2.5),
                                             std::min(span[3] - reachV, whole.bottom() - 2.5)};
            parallelFor(static_cast<size_t>(y1 - y0), [&](size_t j) {
                T* o = band.data() + j * static_cast<size_t>(dst.w) * channels;
                std::fill_n(o, static_cast<size_t>(dst.w) * channels, T{});
                const double cy = y0 + static_cast<int>(j) + 0.5;
                const std::array<double, 2>* const feet = &foot[static_cast<size_t>(floorTile(y0 + static_cast<int>(j)) - r0) * static_cast<size_t>(columns)];
                for (int i = 0; i < dst.w; ++i, o += channels) {
                    const double cx = dst.x + i + 0.5;
                    if (keep && !keep->contains(dst.x + i, y0 + static_cast<int>(j))) continue;
                    if (flat) {
                        // Loin du bord, la couverture vaut 1 et aucun des seize pixels ne sort de la source : les mêmes calculs que
                        // plus bas, sans leurs divisions ni leurs bornes
                        const double uc = inv.m[0] * cx + inv.m[1] * cy + inv.m[2], vc = inv.m[3] * cx + inv.m[4] * cy + inv.m[5];
                        if (uc >= safe[0] && vc >= safe[1] && uc <= safe[2] && vc <= safe[3]) {
                            const double u = uc - 0.5, v = vc - 0.5;
                            const int ix = static_cast<int>(u), iy = static_cast<int>(v); // positifs ou ramenés plus bas
                            const int fx = ix - (u < ix), fy = iy - (v < iy);
                            float acc[channels] = {}, wu[4], wv[4];
                            cubicWeights(u - fx, wu);
                            cubicWeights(v - fy, wv);
                            const T* line = s.row(fy - 1) + static_cast<size_t>(fx - 1 - s.r.x) * channels;
                            for (int b = 0; b < 4; ++b, line += static_cast<size_t>(s.r.w) * channels)
                                for (int a = 0; a < 4; ++a) {
                                    const float m = wu[a] * wv[b];
                                    for (int c = 0; c < channels; ++c) acc[c] += m * line[a * channels + c];
                                }
                            kind.store(acc, 1.f, o);
                            continue;
                        }
                    }
                    if (front != 0 && front * w(inv, cx, cy) <= 0) continue;
                    const auto [uc, vc] = inv.apply(cx, cy);
                    const double u = uc - 0.5, v = vc - 0.5;
                    if (!(u >= edge.x - 1.0 && v >= edge.y - 1.0 && u <= edge.right() && v <= edge.bottom())) continue;
                    if (method == Resample::Nearest) {
                        std::copy_n(s.at(static_cast<int>(std::floor(u + 0.5)), static_cast<int>(std::floor(v + 0.5))), channels, o);
                        continue;
                    }
                    const auto& [footU, footV] = feet[floorTile(dst.x + i) - t0];
                    const double cu = hard ? 1.0 : std::clamp(std::min(uc - span[0], span[2] - uc) / footU + 0.5, 0.0, 1.0);
                    const double cv = hard ? 1.0 : std::clamp(std::min(vc - span[1], span[3] - vc) / footV + 0.5, 0.0, 1.0);
                    if (cu * cv <= 0) continue;
                    const int ix = static_cast<int>(std::floor(u)), iy = static_cast<int>(std::floor(v));
                    const double tx = u - ix, ty = v - iy;
                    float acc[channels] = {}, wu[6], wv[6];
                    int nu = method == Resample::Bilinear ? 2 : 4, nv = nu, firstU = nu == 2 ? 0 : -1, firstV = firstU;
                    if (variant) {
                        const int hu = keysTaps(tx, kernelX, wu), hv = keysTaps(ty, kernelY, wv);
                        nu = 2 * hu, nv = 2 * hv, firstU = 1 - hu, firstV = 1 - hv;
                    } else {
                        for (int k = 0; k < nu; ++k) {
                            wu[k] = static_cast<float>(nu == 2 ? (k ? tx : 1 - tx) : keysWeight(tx - (k - 1), -0.75));
                            wv[k] = static_cast<float>(nu == 2 ? (k ? ty : 1 - ty) : keysWeight(ty - (k - 1), -0.75));
                        }
                    }
                    for (int b = 0; b < nv; ++b)
                        for (int a = 0; a < nu; ++a) {
                            const T* p = px(ix + firstU + a, iy + firstV + b);
                            const float m = wu[a] * wv[b];
                            for (int c = 0; c < channels; ++c) acc[c] += m * p[c];
                        }
                    kind.store(acc, static_cast<float>(cu * cv), o);
                }
            });
        }
        kind.write(out.pixels, {dst.x, y0, dst.w, y1 - y0}, band.data());
        y0 = y1;
    }
    out.pixels.pruneEmpty();
    return out;
}

} // namespace

Layer projectPixels(const Layer& source, const Homography& forward, Resample method, const ProjectionOptions& options)
{
    // Un déplacement entier rend chaque pixel tel quel : le calque change de place et garde ses tuiles
    if (!options.clip && !options.crop && options.keys == ProjectionOptions::Keys::None) {
        const std::array<double, 9> move{1, 0, forward.m[2], 0, 1, forward.m[5], 0, 0, 1};
        const auto whole = [](double v) { return v == std::round(v) && std::abs(v) < 1 << 20; };
        if (forward.m == move && whole(forward.m[2]) && whole(forward.m[5])) {
            Layer out = source;
            out.mask.reset();
            out.x += static_cast<int>(forward.m[2]);
            out.y += static_cast<int>(forward.m[5]);
            out.pixels.pruneEmpty();
            return out;
        }
    }
    return withPixelKind(source.pixels, [&](auto kind) { return projected(source, forward, method, options, kind); });
}

} // namespace img

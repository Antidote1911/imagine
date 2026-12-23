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

Rect scaledRect(Rect r, double f) { return scaledRect(r, f, f); }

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
// les coins arrondis et les lignes touchées. Une réduction droite 8 bits arrondit les quatre côtés.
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
    if (free && isVariant(method) && !options.canvas && !options.source) {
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
    const bool hard = smooth && aligned && eight && std::isfinite(unit) && sx > 0 && sy > 0 && sx <= unit && sy <= unit && (sx < unit || sy < unit);
    // Les coins d'origine déterminent les limites du contenu, même après une pré-réduction bicubique.
    const auto given = span;
    // Bicubique automatique choisit plus net ou plus lisse par axe quand la transformation garde les axes, et vaut le
    // Bicubique pour toute autre. Les deux autres gardent leur filtre sur les deux axes.
    const auto axes = free && isVariant(method) ? axisScales(h, edge) : std::nullopt;
    if (free && method == Resample::BicubicAutomatic && !axes) method = Resample::Bicubic;
    const bool variant = free && isVariant(method);
    Sampling kernelX, kernelY;
    if ((method == Resample::Bicubic && !keys) || variant) {
        const auto [cx, cy] = options.clip ? inverse->apply(options.clip->x + options.clip->w / 2.0, options.clip->y + options.clip->h / 2.0)
                                           : std::pair{edge.x + edge.w / 2.0, edge.y + edge.h / 2.0};
        const double scale = localScale(h, cx, cy);
        double fx = 1, fy = 1;
        using Filter = ProjectionOptions::Keys;
        Filter filterX = Filter::None, filterY = Filter::None;
        if (!variant) {
            if (scale > 0 && scale < 0.999) fx = fy = std::max(scale, 1.0 / 64);
        } else {
            // Chaque axe qui rétrécit est d'abord réduit par son filtre, comme le fait Taille de l'image ; l'échantillonnage
            // lit ensuite l'image réduite à peu près à 1:1.
            const auto [kx, ky] = axes.value_or(std::pair{scale, scale});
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
    const auto w = [](const Homography& m, double x, double y) { return m.m[6] * x + m.m[7] * y + m.m[8]; };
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
    for (int y0 = dst.y; y0 < dst.bottom();) {
        const int y1 = std::min(dst.bottom(), (floorTile(y0) + 1) * kTile);
        band.assign(static_cast<size_t>(dst.w) * static_cast<size_t>(y1 - y0) * channels, T{});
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
            const int t0 = floorTile(dst.x);
            for (int t = t0; t <= floorTile(dst.right() - 1); ++t) {
                const double mx = (std::max(dst.x, t * kTile) + std::min(dst.right(), (t + 1) * kTile)) / 2.0, my = (y0 + y1) / 2.0;
                const auto o = inv.apply(mx, my), dx = inv.apply(mx + 1, my), dy = inv.apply(mx, my + 1);
                foot.push_back({extent(std::abs(dx.first - o.first) + std::abs(dy.first - o.first)), extent(std::abs(dx.second - o.second) + std::abs(dy.second - o.second))});
            }
            const auto px = [&](int x, int y) { return s.at(std::clamp(x, edge.x, edge.right() - 1), std::clamp(y, edge.y, edge.bottom() - 1)); };
            parallelFor(static_cast<size_t>(y1 - y0), [&](size_t j) {
                T* o = band.data() + j * static_cast<size_t>(dst.w) * channels;
                const double cy = y0 + static_cast<int>(j) + 0.5;
                for (int i = 0; i < dst.w; ++i, o += channels) {
                    const double cx = dst.x + i + 0.5;
                    if (keep && !keep->contains(dst.x + i, y0 + static_cast<int>(j))) continue;
                    if (front != 0 && front * w(inv, cx, cy) <= 0) continue;
                    const auto [uc, vc] = inv.apply(cx, cy);
                    const double u = uc - 0.5, v = vc - 0.5;
                    if (!(u >= edge.x - 1.0 && v >= edge.y - 1.0 && u <= edge.right() && v <= edge.bottom())) continue;
                    if (method == Resample::Nearest) {
                        std::copy_n(s.at(static_cast<int>(std::floor(u + 0.5)), static_cast<int>(std::floor(v + 0.5))), channels, o);
                        continue;
                    }
                    const auto& [footU, footV] = foot[static_cast<size_t>(floorTile(dst.x + i) - t0)];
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
    return withPixelKind(source.pixels, [&](auto kind) { return projected(source, forward, method, options, kind); });
}

} // namespace img

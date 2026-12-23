#include "scaleaxes.h"

#include "parallel.h"
#include "pixelkinds.h"

#include <algorithm>
#include <atomic>
#include <climits>
#include <cmath>
#include <span>
#include <utility>
#include <vector>

namespace img {

namespace {

// Unité des poids : 14 bits
constexpr double kOne = 16384;
// Le moins d'échantillons qu'un axe redimensionné doit avoir : à pleine échelle le filtre en lit cinq, et sur un axe
// plus mince chaque résultat mêlerait la transparence d'au-delà du bord (une colonne d'un pixel étirée s'effacerait).
constexpr size_t kThinnest = 5;
// Échantillons (pixels × couches) qu'une image mise à l'échelle peut contenir à une étape
constexpr uint64_t kMaxSamples = uint64_t(1) << 31;
// Échantillons d'arrivée d'une bande de lignes : l'image entre les deux passes garde à peu près cette taille
constexpr size_t kBandSamples = size_t(1) << 24;
// Lignes lues par tâche
constexpr size_t kLoadRows = 32;

std::atomic<size_t> largest{0};

std::vector<float> zeros(size_t len)
{
    size_t seen = largest.load(std::memory_order_relaxed);
    while (seen < len && !largest.compare_exchange_weak(seen, len, std::memory_order_relaxed)) {}
    return std::vector<float>(len);
}

// Niveaux entiers (8 et 16 bits) ou valeurs telles quelles (32 bits), couleur droite, alpha en dernier
struct Image {
    size_t w = 0, h = 0, n = 0;
    std::vector<float> px;
};

struct Depth {
    float levels = 0; // le plus grand niveau (255, 65535) ; 0 en 32 bits : sans arrondi, couleur sans borne

    // sum / kOne, moitiés vers le haut, borné aux niveaux (l'alpha à [0, 1] en 32 bits)
    float settle(double sum, bool alpha) const
    {
        if (levels > 0) {
            const auto whole = static_cast<int64_t>(sum + (sum < 0 ? -0.5 : 0.5));
            return std::clamp(static_cast<float>((whole + 8192) >> 14), 0.f, levels);
        }
        const double v = sum / kOne;
        return static_cast<float>(alpha ? std::clamp(v, 0.0, 1.0) : v);
    }
    // Moyenne arrondie de count échantillons de somme sum
    float mean(double sum, size_t count) const
    {
        const double c = static_cast<double>(std::max<size_t>(count, 1));
        if (levels > 0) return std::clamp(static_cast<float>(std::floor(sum / c + 0.5)), 0.f, levels);
        return static_cast<float>(sum / c);
    }
};

Depth depthOf(const BytePixels&) { return {255.f}; }
template <int N> Depth depthOf(const ExactPixels<N>& k)
{
    const SampleType s = k.c->format.sample;
    return {s == SampleType::U8 ? 255.f : s == SampleType::F32 ? 0.f : 65535.f};
}

// Les pixels de la zone r du tampon. Le RVB 8 bits est gardé prémultiplié : sa couleur droite est retrouvée au niveau près.
Image loadRows(const BytePixels& kind, const TileBuffer& b, Rect r, Depth)
{
    const size_t w = static_cast<size_t>(r.w), h = static_cast<size_t>(r.h);
    Image img{w, h, 4, zeros(w * h * 4)};
    parallelFor((h + kLoadRows - 1) / kLoadRows, [&](size_t i) {
        const size_t y0 = i * kLoadRows, rows = std::min(kLoadRows, h - y0);
        std::vector<uint8_t> px(rows * w * 4);
        kind.read(b, {r.x, r.y + static_cast<int>(y0), r.w, static_cast<int>(rows)}, px.data());
        float* o = img.px.data() + y0 * w * 4;
        const uint8_t* p = px.data();
        for (size_t k = 0; k < rows * w; ++k, p += 4, o += 4) {
            if (p[3] == 255) {
                o[0] = p[0], o[1] = p[1], o[2] = p[2], o[3] = 255;
            } else if (p[3]) {
                const float f = 255.f / static_cast<float>(p[3]);
                for (int c = 0; c < 3; ++c) o[c] = std::min(std::floor(static_cast<float>(p[c]) * f + 0.5f), 255.f);
                o[3] = p[3];
            }
        }
    });
    return img;
}

template <int N> Image loadRows(const ExactPixels<N>& kind, const TileBuffer& b, Rect r, Depth depth)
{
    const size_t w = static_cast<size_t>(r.w), h = static_cast<size_t>(r.h);
    Image img{w, h, static_cast<size_t>(N), zeros(w * h * N)};
    parallelFor((h + kLoadRows - 1) / kLoadRows, [&](size_t i) {
        const size_t y0 = i * kLoadRows, rows = std::min(kLoadRows, h - y0);
        float* o = img.px.data() + y0 * w * N;
        kind.copyFrom(b, {r.x, r.y + static_cast<int>(y0), r.w, static_cast<int>(rows)}, o);
        if (depth.levels > 0)
            for (size_t k = 0; k < rows * w * N; ++k) o[k] = static_cast<float>(static_cast<int>(static_cast<double>(std::clamp(o[k], 0.f, 1.f) * depth.levels) + 0.5));
    });
    return img;
}

// Écrit les lignes d'img dans la zone r du tampon. Un pixel entièrement transparent perd sa couleur.
void writeRows(const BytePixels& kind, TileBuffer& out, Rect r, Image& img, Depth)
{
    std::vector<uint8_t> px(img.px.size());
    parallelFor(img.h, [&](size_t y) {
        const float* p = img.px.data() + y * img.w * 4;
        uint8_t* o = px.data() + y * img.w * 4;
        for (size_t x = 0; x < img.w; ++x, p += 4, o += 4) {
            if (p[3] <= 0) continue;
            const auto a = static_cast<uint8_t>(p[3]);
            for (int c = 0; c < 3; ++c) o[c] = a == 255 ? static_cast<uint8_t>(p[c]) : std::min(a, static_cast<uint8_t>(p[c] * p[3] / 255.f + 0.5f));
            o[3] = a;
        }
    });
    kind.write(out, r, px.data());
}

template <int N> void writeRows(const ExactPixels<N>& kind, TileBuffer& out, Rect r, Image& img, Depth depth)
{
    const float per = depth.levels > 0 ? 1 / depth.levels : 1.f;
    parallelFor(img.h, [&](size_t y) {
        float* p = img.px.data() + y * img.w * N;
        for (size_t x = 0; x < img.w; ++x, p += N) {
            if (p[N - 1] <= 0) std::fill_n(p, N, 0.f);
            else
                for (int c = 0; c < N; ++c) p[c] *= per;
        }
    });
    kind.copyTo(out, r, img.px.data());
}

// Paramètre de Keys et étirement (en échantillons source) du filtre pour l'échelle k : ceux de Taille de l'image,
// élargis de 1/k en réduction, jusqu'à un quart
std::pair<double, double> kernel(AxisFilter filter, double k)
{
    if (filter == AxisFilter::Automatic) filter = k < 1 ? AxisFilter::Sharper : AxisFilter::Smoother;
    const double s = std::clamp(k, 0.25, 1.0);
    if (filter == AxisFilter::Sharper) return {-1.0 - 1.6 * (1.0 - s), 1.05 / s};
    return {-0.625 - 0.5 * (1.0 - s), 1.15 / s};
}

double keys(double x, double a)
{
    x = std::abs(x);
    if (x < 1.0) return (a + 2.0) * x * x * x - (a + 3.0) * x * x + 1.0;
    if (x < 2.0) return a * (x * x * x - 5.0 * x * x + 8.0 * x - 4.0);
    return 0.0;
}

// Où lisent les échantillons d'arrivée d'un axe : l'échelle exacte (source → document) et le dépassement du placement
// exact sur la boîte de pixels entiers
struct Exact {
    double scale = 1, phase = 0;
};

// Fenêtres source des échantillons d'arrivée first, first + 1… : premier indice source et poids de 14 bits
struct TapTable {
    std::vector<int64_t> start;
    std::vector<size_t> at{0};
    std::vector<double> q;
    size_t size() const { return start.size(); }
    std::span<const double> weights(size_t i) const { return {q.data() + at[i], at[i + 1] - at[i]}; }
};

TapTable tapTable(size_t first, size_t count, size_t have, double a, double stretch, Exact exact)
{
    TapTable t;
    t.start.reserve(count);
    t.at.reserve(count + 1);
    const double last = static_cast<double>(have - std::min<size_t>(have, 1));
    std::vector<double> w;
    for (size_t o = first; o < first + count; ++o) {
        double u = std::clamp((static_cast<double>(o) + 0.5 - exact.phase) / exact.scale - 0.5, 0.0, last);
        const double j = std::floor(u);
        u = j + std::nearbyint((u - j) * 128.0) / 128.0;
        const auto lo = static_cast<int64_t>(std::floor(u - 2.0 * stretch)), hi = static_cast<int64_t>(std::ceil(u + 2.0 * stretch));
        w.clear();
        double total = 0;
        for (int64_t i = lo; i <= hi; ++i) {
            w.push_back(keys((u - static_cast<double>(i)) / stretch, a));
            total += w.back();
        }
        // Le plus grand poids (le premier, s'il y en a plusieurs) prend le reste
        size_t big = 0;
        double others = 0;
        const size_t base = t.q.size();
        for (size_t i = 0; i < w.size(); ++i) {
            if (w[i] > w[big]) big = i;
            t.q.push_back(std::trunc(w[i] / total * kOne));
        }
        for (size_t i = 0; i < w.size(); ++i)
            if (i != big) others += t.q[base + i];
        t.q[base + big] = kOne - others;
        t.start.push_back(lo);
        t.at.push_back(t.q.size());
    }
    return t;
}

// Ajoute q fois le pixel p à acc : ses couches, puis le poids qu'a sa couleur. Un pixel entièrement transparent n'a pas
// de couleur à donner ; un pixel répété depuis un bord (hors de l'image) n'ajoute pas d'alpha.
inline void add(double* acc, const float* p, size_t n, double q, bool within)
{
    const float a = p[n - 1];
    if (a > 0) {
        for (size_t c = 0; c + 1 < n; ++c) acc[c] += static_cast<double>(p[c]) * q;
        acc[n] += q;
    }
    if (within) acc[n - 1] += static_cast<double>(a) * q;
}

// Le pixel des sommes d'add pour des poids de kOne en tout, la couleur ramenée à cette unité. Le poids de la couleur
// peut être négatif (lobes du filtre sur un bord répété) : ses sommes le sont alors aussi, et leur rapport est une couleur.
inline void settlePixel(const double* acc, size_t n, Depth depth, float* out)
{
    const double part = acc[n] / kOne;
    for (size_t c = 0; c + 1 < n; ++c) out[c] = depth.settle(part != 0.0 ? acc[c] / part : 0.0, false);
    out[n - 1] = depth.settle(acc[n - 1], true);
}

// Une ligne de la passe horizontale : le pixel o de row vaut ses poids sur les count pixels de line
void blendLine(const float* line, size_t count, size_t n, const TapTable& taps, Depth depth, float* row)
{
    const auto last = static_cast<int64_t>(count) - 1;
    double acc[8];
    for (size_t o = 0; o < taps.size(); ++o, row += n) {
        std::fill_n(acc, n + 1, 0.0);
        const auto q = taps.weights(o);
        const int64_t s = taps.start[o];
        if (s >= 0 && s + static_cast<int64_t>(q.size()) - 1 <= last) {
            const float* p = line + static_cast<size_t>(s) * n;
            for (const double v : q) {
                add(acc, p, n, v, true);
                p += n;
            }
        } else {
            for (size_t k = 0; k < q.size(); ++k) {
                const int64_t i = s + static_cast<int64_t>(k);
                add(acc, line + static_cast<size_t>(std::clamp<int64_t>(i, 0, std::max<int64_t>(last, 0))) * n, n, q[k], i >= 0 && i <= last);
            }
        }
        settlePixel(acc, n, depth, row);
    }
}

// Une ligne de la passe verticale : les poids q, depuis la ligne start, sur les lignes d'img, qui contient les lignes
// source à partir de first, sur total
void blendRows(const Image& img, std::span<const double> q, int64_t start, size_t first, size_t total, Depth depth, float* out, std::vector<double>& acc)
{
    const size_t n = img.n, w = img.w;
    acc.assign(w * (n + 1), 0.0);
    const auto last = static_cast<int64_t>(total) - 1;
    for (size_t k = 0; k < q.size(); ++k) {
        const int64_t i = start + static_cast<int64_t>(k);
        const auto row = static_cast<size_t>(std::clamp<int64_t>(i, 0, std::max<int64_t>(last, 0)));
        if (row < first || row - first >= img.h) continue;
        const float* src = img.px.data() + (row - first) * w * n;
        const bool within = i >= 0 && i <= last;
        double* s = acc.data();
        for (size_t x = 0; x < w; ++x, s += n + 1, src += n) add(s, src, n, q[k], within);
    }
    const double* s = acc.data();
    for (size_t x = 0; x < w; ++x, s += n + 1, out += n) settlePixel(s, n, depth, out);
}

// Les échantillons source [a, b) que moyenne l'échantillon o de len sur have (un au moins)
std::pair<size_t, size_t> span(size_t o, size_t have, size_t len)
{
    const uint64_t l = std::max<uint64_t>(len, 1), a = static_cast<uint64_t>(o) * have / l;
    const uint64_t b = std::min<uint64_t>(std::max<uint64_t>((static_cast<uint64_t>(o) + 1) * have / l, a + 1), have);
    return {static_cast<size_t>(a), static_cast<size_t>(b)};
}

// Le pixel moyen de count pixels sommés par add : l'alpha sur tous, la couleur sur ceux qui en ont une (chacun pèse 1),
// en une seule division pour qu'une moitié exacte s'arrondisse encore vers le haut
inline void meanPixel(const double* acc, size_t count, size_t n, Depth depth, float* out)
{
    for (size_t c = 0; c + 1 < n; ++c) out[c] = depth.mean(acc[c], static_cast<size_t>(acc[n]));
    out[n - 1] = depth.mean(acc[n - 1], count);
}

// Les colonnes moyennées à len échantillons
Image averageColumns(const Image& img, size_t len, Depth depth)
{
    const size_t n = img.n;
    Image out{len, img.h, n, zeros(len * img.h * n)};
    std::vector<std::pair<size_t, size_t>> spans(len);
    for (size_t o = 0; o < len; ++o) spans[o] = span(o, img.w, len);
    parallelFor(img.h, [&](size_t y) {
        const float* line = img.px.data() + y * img.w * n;
        float* o = out.px.data() + y * len * n;
        double acc[8];
        for (size_t x = 0; x < len; ++x, o += n) {
            std::fill_n(acc, n + 1, 0.0);
            for (size_t i = spans[x].first; i < spans[x].second; ++i) add(acc, line + i * n, n, 1.0, true);
            meanPixel(acc, spans[x].second - spans[x].first, n, depth, o);
        }
    });
    return out;
}

// Les lignes [from, to) de la moyenne, à len lignes, d'une image de w × h : rows en donne une plage à la fois,
// d'environ budget échantillons au plus, pour ne jamais tenir l'image entière
template <class Rows> Image averageRows(const Rows& rows, size_t w, size_t h, size_t n, size_t len, size_t from, size_t to, Depth depth, size_t budget)
{
    const size_t line = std::max<size_t>(w * n, 1), sumLine = std::max<size_t>(w * (n + 1), 1), read = std::max<size_t>(budget / line, 1), total = to - from;
    // Les lignes moyennées sommées ensemble : autant qu'une lecture en couvre
    const size_t group = std::clamp<size_t>(read / std::max<size_t>((h + std::max<size_t>(len, 1) - 1) / std::max<size_t>(len, 1), 1), 1, std::max<size_t>(total, 1));
    Image out{w, total, n, zeros(line * total)};
    std::vector<double> acc;
    for (size_t done = 0; done < total; done += group) {
        const size_t first = from + done, count = std::min(group, total - done);
        const size_t top = span(first, h, len).first, bottom = span(first + count - 1, h, len).second;
        cancellationPoint();
        acc.assign(sumLine * count, 0.0);
        for (size_t r0 = top; r0 < bottom;) {
            const size_t r1 = std::min(r0 + read, bottom);
            const Image img = rows(r0, r1);
            parallelFor(count, [&](size_t i) {
                const auto [a, b] = span(first + i, h, len);
                for (size_t y = std::max(a, r0); y < std::min(b, r1); ++y) {
                    const float* p = img.px.data() + (y - r0) * line;
                    double* s = acc.data() + i * sumLine;
                    for (size_t x = 0; x < w; ++x, s += n + 1, p += n) add(s, p, n, 1.0, true);
                }
            });
            r0 = r1;
        }
        parallelFor(count, [&](size_t i) {
            const auto [a, b] = span(first + i, h, len);
            const double* s = acc.data() + i * sumLine;
            float* o = out.px.data() + (done + i) * line;
            for (size_t x = 0; x < w; ++x, s += n + 1, o += n) meanPixel(s, b - a, n, depth, o);
        });
    }
    return out;
}

template <class K>
std::optional<Layer> scaled(const Layer& source, K kind, Rect bounds, std::array<double, 4> place, AxisFilter filter, const std::optional<Rect>& clip, size_t bandSamples)
{
    const auto [sx, sy, x0, y0] = place;
    if (!std::isfinite(sx) || !std::isfinite(sy) || !std::isfinite(x0) || !std::isfinite(y0) || sx <= 0 || sy <= 0 || bounds.empty()) return std::nullopt;
    // Règle 1 : chaque bord arrondi où il tombe
    const auto edge = [](double v) -> std::optional<int> {
        const double r = std::floor(v + 0.5);
        return std::abs(r) < INT_MAX / 2 ? std::optional(static_cast<int>(r)) : std::nullopt;
    };
    const auto left = edge(x0), top = edge(y0), right = edge(x0 + sx * bounds.w), bottom = edge(y0 + sy * bounds.h);
    if (!left || !top || !right || !bottom || *right <= *left || *bottom <= *top) return std::nullopt;
    const Rect rect{*left, *top, *right - *left, *bottom - *top};
    constexpr size_t n = K::n;
    const size_t w = static_cast<size_t>(bounds.w), h = static_cast<size_t>(bounds.h), nx = static_cast<size_t>(rect.w), ny = static_cast<size_t>(rect.h);
    if ((nx != w && w < kThinnest) || (ny != h && h < kThinnest)) return std::nullopt;
    if (static_cast<uint64_t>(std::max(w, nx)) * std::max(h, ny) > kMaxSamples / n) return std::nullopt;
    Layer out = source;
    out.mask.reset();
    out.pixels.clear();
    out.x = out.y = 0;
    const Rect want = clip ? rect.intersected(*clip) : rect;
    if (want.empty()) return out;
    // Colonnes et lignes voulues, comptées depuis le coin de la boîte
    const size_t cx = static_cast<size_t>(want.x - rect.x), cw = static_cast<size_t>(want.w), cy = static_cast<size_t>(want.y - rect.y), ch = static_cast<size_t>(want.h);
    const Depth depth = depthOf(kind);
    const Exact alongX{sx, x0 - rect.x}, alongY{sy, y0 - rect.y};
    const int bx = bounds.x - source.x, by = bounds.y - source.y;

    // Passe horizontale : sur la ligne source, ou sous un quart sur sa moyenne à quatre fois l'arrivée
    const bool far = nx != w && static_cast<double>(nx) / static_cast<double>(w) < 0.25;
    const size_t haveX = far ? nx * 4 : w;
    const auto [ax, stretchX] = kernel(filter, far ? 0.25 : static_cast<double>(nx) / static_cast<double>(w));
    const TapTable tapsX = nx == w ? TapTable{} : tapTable(cx, cw, haveX, ax, stretchX, {alongX.scale * static_cast<double>(w) / static_cast<double>(haveX), alongX.phase});
    // Les lignes source [r0, r1) (comptées du haut de bounds), filtrées en largeur. La source peut être bien plus large que
    // le résultat : elle est lue par parts d'au plus bandSamples échantillons.
    const size_t read = std::max<size_t>(bandSamples / std::max<size_t>(w * n, 1), 1);
    const auto rows = [&](size_t r0, size_t r1) {
        if (nx == w) return loadRows(kind, source.pixels, {bx + static_cast<int>(cx), by + static_cast<int>(r0), static_cast<int>(cw), static_cast<int>(r1 - r0)}, depth);
        Image filtered{cw, r1 - r0, n, zeros(cw * (r1 - r0) * n)};
        for (size_t from = r0; from < r1; from += read) {
            cancellationPoint();
            const size_t to = std::min(from + read, r1);
            Image part = loadRows(kind, source.pixels, {bx, by + static_cast<int>(from), bounds.w, static_cast<int>(to - from)}, depth);
            if (far) part = averageColumns(part, haveX, depth);
            parallelFor(to - from, [&](size_t y) { blendLine(part.px.data() + y * part.w * n, part.w, n, tapsX, depth, filtered.px.data() + (from - r0 + y) * cw * n); });
        }
        return filtered;
    };
    const auto write = [&](size_t y, Image& img) { writeRows(kind, out.pixels, {want.x, rect.y + static_cast<int>(y), want.w, static_cast<int>(img.h)}, img, depth); };
    const size_t band = std::clamp<size_t>(bandSamples / std::max<size_t>(cw * n, 1), 1, ny);
    if (ny == h) {
        // Lignes recopiées : chaque bande lit les siennes
        for (size_t y = cy; y < cy + ch; y += band) {
            cancellationPoint();
            Image img = rows(y, std::min(y + band, cy + ch));
            write(y, img);
        }
        out.pixels.pruneEmpty();
        return out;
    }
    // Passe verticale. Sous un quart (règle 4), les lignes sont d'abord moyennées, une bande à la fois : chaque bande ne
    // construit que les lignes moyennées que lisent ses poids, sans jamais tenir l'image moyennée entière.
    const bool farY = static_cast<double>(ny) < 0.25 * static_cast<double>(h);
    const size_t haveY = farY ? ny * 4 : h;
    const auto [ay, stretchY] = kernel(filter, farY ? 0.25 : static_cast<double>(ny) / static_cast<double>(h));
    cancellationPoint();
    const TapTable tapsY = tapTable(cy, ch, haveY, ay, stretchY, farY ? Exact{alongY.scale * static_cast<double>(h) / static_cast<double>(haveY), alongY.phase} : alongY);
    const auto last = static_cast<int64_t>(haveY) - 1;
    // Les bandes se comptent en lignes lues : quatre lignes moyennées par ligne d'arrivée, ou jusqu'à quatre lignes source
    const size_t step = std::max<size_t>(band / (farY ? 4 : (h + ny - 1) / ny), 1);
    for (size_t y = cy; y < cy + ch; y += step) {
        const size_t y1 = std::min(y + step, cy + ch);
        int64_t r0 = last, r1 = 0;
        for (size_t o = y - cy; o < y1 - cy; ++o) {
            r0 = std::min(r0, std::clamp<int64_t>(tapsY.start[o], 0, last));
            r1 = std::max(r1, std::clamp<int64_t>(tapsY.start[o] + static_cast<int64_t>(tapsY.weights(o).size()) - 1, 0, last));
        }
        cancellationPoint();
        const auto first = static_cast<size_t>(r0), end = static_cast<size_t>(std::max(r0, r1)) + 1;
        const Image img = farY ? averageRows(rows, cw, h, n, haveY, first, end, depth, bandSamples) : rows(first, end);
        Image lines{cw, y1 - y, n, zeros(cw * (y1 - y) * n)};
        parallelFor(y1 - y, [&](size_t j) {
            std::vector<double> acc;
            const size_t o = y - cy + j;
            blendRows(img, tapsY.weights(o), tapsY.start[o], first, haveY, depth, lines.px.data() + j * cw * n, acc);
        });
        write(y, lines);
    }
    out.pixels.pruneEmpty();
    return out;
}

} // namespace

std::optional<Layer> detail::scaleAxesInBands(const Layer& source, Rect bounds, std::array<double, 4> place, AxisFilter filter, const std::optional<Rect>& clip, size_t bandSamples)
{
    return withPixelKind(source.pixels, [&](auto kind) { return scaled(source, kind, bounds, place, filter, clip, bandSamples); });
}

size_t detail::takeLargestScaleAxesBuffer()
{
    return largest.exchange(0, std::memory_order_relaxed);
}

std::optional<Layer> scaleAxes(const Layer& source, Rect bounds, std::array<double, 4> place, AxisFilter filter, const std::optional<Rect>& clip)
{
    return detail::scaleAxesInBands(source, bounds, place, filter, clip, kBandSamples);
}

} // namespace img

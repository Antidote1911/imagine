#include "selectmodify.h"

#include "parallel.h"
#include "refineedge.h"
#include "selectioncoverage.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace img {

namespace {

// Valeurs de la sélection (0 à 1) sur un rectangle qui peut dépasser du document.
struct Window {
    Rect r;
    std::vector<float> v;
    float& at(int x, int y) { return v[static_cast<size_t>(y) * r.w + x]; }
    float at(int x, int y) const { return v[static_cast<size_t>(y) * r.w + x]; }
};

// Les mêmes valeurs, de 0 à 255
struct Levels {
    Rect r;
    std::vector<uint8_t> v;
    uint8_t& at(int x, int y) { return v[static_cast<size_t>(y) * static_cast<size_t>(r.w) + static_cast<size_t>(x)]; }
    uint8_t at(int x, int y) const { return v[static_cast<size_t>(y) * static_cast<size_t>(r.w) + static_cast<size_t>(x)]; }
};

// Donne à put(x, y, valeur) les valeurs de m sur le rectangle r ; hors du document : rien aux limites de la zone de travail,
// sinon la valeur du bord le plus proche.
template <class Put> void readEdges(const Mask& m, Rect r, bool atCanvasBounds, Put put)
{
    std::vector<uint8_t> row(static_cast<size_t>(m.width()));
    for (int y = 0; y < r.h; ++y) {
        int dy = r.y + y;
        if (dy < 0 || dy >= m.height()) {
            if (atCanvasBounds) continue;
            dy = std::clamp(dy, 0, m.height() - 1);
        }
        m.readRow(dy, 0, m.width(), row.data());
        for (int x = 0; x < r.w; ++x) {
            int dx = r.x + x;
            if (dx < 0 || dx >= m.width()) {
                if (atCanvasBounds) continue;
                dx = std::clamp(dx, 0, m.width() - 1);
            }
            put(x, y, row[static_cast<size_t>(dx)]);
        }
    }
}

// Le cadre de la sélection agrandi de halo ; hors du document : 0 aux limites de la zone de travail, sinon
// la valeur du bord le plus proche (la sélection se prolonge).
Window readWindow(const Mask& m, int halo, bool atCanvasBounds)
{
    const Rect b = m.bounds();
    Window w;
    w.r = {b.x - halo, b.y - halo, b.w + 2 * halo, b.h + 2 * halo};
    w.v.assign(static_cast<size_t>(w.r.w) * w.r.h, 0.0f);
    readEdges(m, w.r, atCanvasBounds, [&](int x, int y, uint8_t v) { w.at(x, y) = v / 255.0f; });
    return w;
}

// Remet la partie du rectangle qui est dans le document dans un masque de la taille du document.
Mask writeWindow(const Window& w, int width, int height)
{
    std::vector<uint8_t> out(static_cast<size_t>(width) * height, 0);
    const Rect in = w.r.intersected({0, 0, width, height});
    for (int y = in.y; y < in.bottom(); ++y)
        for (int x = in.x; x < in.right(); ++x)
            out[static_cast<size_t>(y) * width + x] =
                static_cast<uint8_t>(std::clamp(w.at(x - w.r.x, y - w.r.y) * 255.0f + 0.5f, 0.0f, 255.0f));
    return Mask::fromBytes(width, height, out.data(), width);
}

// Transformée de distance euclidienne (Felzenszwalb et Huttenlocher) : distance de chaque pixel au centre du
// germe le plus proche (0 sur un germe).
constexpr float kFar = 1e20f;

void distance1d(const float* f, int n, float* d, std::vector<int>& v, std::vector<double>& z)
{
    v.assign(static_cast<size_t>(n), 0);
    z.assign(static_cast<size_t>(n) + 1, 0.0);
    const auto meet = [f](int q, int p) {
        return ((static_cast<double>(f[q]) + double(q) * q) - (static_cast<double>(f[p]) + double(p) * p)) / (2.0 * (q - p));
    };
    int k = 0;
    z[0] = -1e30;
    z[1] = 1e30;
    for (int q = 1; q < n; ++q) {
        double s = meet(q, v[static_cast<size_t>(k)]);
        while (s <= z[static_cast<size_t>(k)]) {
            --k;
            s = meet(q, v[static_cast<size_t>(k)]);
        }
        ++k;
        v[static_cast<size_t>(k)] = q;
        z[static_cast<size_t>(k)] = s;
        z[static_cast<size_t>(k) + 1] = 1e30;
    }
    k = 0;
    for (int q = 0; q < n; ++q) {
        while (z[static_cast<size_t>(k) + 1] < q) ++k;
        const int p = v[static_cast<size_t>(k)];
        d[q] = static_cast<float>(double(q - p) * (q - p) + f[p]);
    }
}

std::vector<float> distanceTransform(const std::vector<bool>& seeds, int w, int h)
{
    std::vector<float> g(seeds.size());
    for (size_t i = 0; i < seeds.size(); ++i) g[i] = seeds[i] ? 0.0f : kFar;
    std::vector<int> v;
    std::vector<double> z;
    std::vector<float> col(static_cast<size_t>(h)), out(static_cast<size_t>(std::max(w, h)));
    for (int x = 0; x < w; ++x) {
        for (int y = 0; y < h; ++y) col[static_cast<size_t>(y)] = g[static_cast<size_t>(y) * w + x];
        distance1d(col.data(), h, out.data(), v, z);
        for (int y = 0; y < h; ++y) g[static_cast<size_t>(y) * w + x] = out[static_cast<size_t>(y)];
    }
    for (int y = 0; y < h; ++y) {
        float* rowp = g.data() + static_cast<size_t>(y) * w;
        distance1d(rowp, w, out.data(), v, z);
        for (int x = 0; x < w; ++x) rowp[x] = std::sqrt(std::min(out[static_cast<size_t>(x)], kFar));
    }
    return g;
}

enum class Morph { Expand, Contract, Border };

// Le rectangle que remplissent seuls les pixels sélectionnés, sinon rien
Rect oneRectangle(const Window& w)
{
    Rect box;
    size_t count = 0;
    for (int y = 0; y < w.r.h; ++y)
        for (int x = 0; x < w.r.w; ++x)
            if (w.at(x, y) >= 0.5f) {
                box = box.united({x, y, 1, 1});
                ++count;
            }
    return count == static_cast<size_t>(box.w) * static_cast<size_t>(box.h) ? box : Rect{};
}

// Force du cadre à d pixels de l'autre côté du bord d'un rectangle, pour une largeur de 20 px au plus : elle baisse d'un nombre
// entier de niveaux par pixel ; une largeur impaire n'a qu'un pixel plein, le premier à l'intérieur (PhotoCraft #26935)
float measuredBorder(float d, int r, bool inside)
{
    const bool odd = r % 2 == 1;
    const float steps = odd && !inside ? d : d - 1, width = static_cast<float>(odd ? r + 1 : r);
    if (steps >= width) return 0; // le pas arrondi laisserait quelques niveaux au bout de la bande
    return std::clamp((255 - steps * std::round(255 / width)) / 255, 0.0f, 1.0f);
}

Mask morphology(const Mask& m, int r, Morph kind, bool atCanvasBounds)
{
    if (m.empty() || r <= 0) return kind == Morph::Border ? Mask(m.width(), m.height()) : m;
    Window w = readWindow(m, r + 1, kind == Morph::Border || atCanvasBounds);
    const Rect box = kind == Morph::Border && r <= 20 ? oneRectangle(w) : Rect{};
    const bool measured = !box.empty();
    const size_t n = w.v.size();
    std::vector<bool> seeds(n);
    Window out = w;
    if (kind == Morph::Border) std::fill(out.v.begin(), out.v.end(), 0.0f);
    for (int pass = 0; pass < (kind == Morph::Border ? 2 : 1); ++pass) {
        for (size_t i = 0; i < n; ++i) {
            const bool selected = w.v[i] >= 0.5f;
            seeds[i] = kind == Morph::Contract ? !selected : (pass == 0 ? selected : !selected);
        }
        std::vector<float> d;
        if (measured && pass == 0) { // dehors, les coins sont coupés à 45° ; dedans, ils restent carrés (PhotoCraft #26936)
            d.reserve(n);
            for (int y = 0; y < w.r.h; ++y)
                for (int x = 0; x < w.r.w; ++x)
                    d.push_back(static_cast<float>(std::abs(x - std::clamp(x, box.x, box.right() - 1)) + std::abs(y - std::clamp(y, box.y, box.bottom() - 1))));
        } else {
            d = distanceTransform(seeds, w.r.w, w.r.h);
        }
        for (size_t i = 0; i < n; ++i) {
            const float reach = std::clamp(static_cast<float>(r) + 1.0f - d[i], 0.0f, 1.0f);
            switch (kind) {
            case Morph::Expand: out.v[i] = std::max(w.v[i], reach); break;
            case Morph::Contract: out.v[i] = 1.0f - std::max(1.0f - w.v[i], reach); break;
            case Morph::Border:
                // 1er passage : les pixels hors sélection, selon leur distance à la sélection ; 2e : l'inverse
                if ((w.v[i] >= 0.5f) == (pass == 1))
                    out.v[i] = measured ? measuredBorder(d[i], r, pass == 1) : std::clamp(1.0f - (d[i] - 1.0f) / static_cast<float>(r), 0.0f, 1.0f);
                break;
            }
        }
    }
    return writeWindow(out, m.width(), m.height());
}

// Flou séparable d'un rectangle par un noyau symétrique (k[0] au centre) ; hors du rectangle : 0.
float selectionSigma(float radius)
{
    const float sigma = std::min(std::max(0.f, radius), 1000.f);
    if (sigma < 0.1f) return 0;
    return sigma < 1.f ? std::pow(sigma, 0.57f) : sigma; // réponse mesurée des petits rayons
}

void convolve(Window& w, float radius, bool trim = false)
{
    const float sigma = selectionSigma(radius);
    if (sigma == 0 || w.r.empty()) return;
    const int r = featherSelectionReach(radius);
    std::vector<float> k(static_cast<size_t>(2 * r + 1));
    float sum = 0;
    for (int i = 0; i <= r; ++i) {
        const float v = std::exp(-static_cast<float>(i * i) / (2 * sigma * sigma));
        k[r + i] = k[r - i] = v;
        sum += i == 0 ? v : 2 * v;
    }
    for (float& v : k) v /= sum;
    // Deux passes bornées à la fenêtre. La passe verticale cumule par lignes contiguës.
    const int width = w.r.w, height = w.r.h;
    std::vector<float> tmp(w.v.size());
    const size_t band = std::max<size_t>(1, 8192 / width);
    const size_t bands = (height + band - 1) / band;
    parallelFor(bands, [&](size_t b) {
        for (size_t y = b * band; y < std::min((b + 1) * band, static_cast<size_t>(height)); ++y) {
            const float* src = w.v.data() + y * width;
            float* dst = tmp.data() + y * width;
            for (int x = 0; x < width; ++x) {
                if (src[x] == 0) continue;
                const int end = std::min(width, x + r + 1);
                for (int j = std::max(0, x - r); j < end; ++j) dst[j] += src[x] * k[r + j - x];
            }
        }
    });
    parallelFor(bands, [&](size_t b) {
        std::vector<float> row(static_cast<size_t>(width));
        const int end = std::min(static_cast<int>((b + 1) * band), height);
        for (int y = static_cast<int>(b * band); y < end; ++y) {
            std::fill(row.begin(), row.end(), 0.f);
            for (int j = std::max(0, y - r); j <= std::min(height - 1, y + r); ++j) {
                const float* src = tmp.data() + static_cast<size_t>(j) * width;
                const float weight = k[r + j - y];
                for (int x = 0; x < width; ++x) row[x] += src[x] * weight;
            }
            // Le Lasso élimine la frange nouvellement créée sous un niveau, sans écraser un
            // pixel déjà faiblement couvert (PhotoCraft, gaussian_feather).
            for (int x = 0; x < width; ++x)
                w.at(x, y) = trim && w.at(x, y) == 0 && row[x] < 0.96f / 255 ? 0.f : row[x];
        }
    });
}

// Plus petite valeur sur les 2 reach + 1 pixels d'une ligne centrée en chaque point, de pas (dx, dy). Hors de la
// fenêtre, rien ne compte. Les longueurs doublent d'une passe à l'autre.
void lineMinimum(Levels& w, int dx, int dy, int reach)
{
    if (reach <= 0) return;
    const int width = w.r.w, height = w.r.h, n = 2 * reach + 1;
    std::vector<uint8_t> next(w.v.size());
    // next(p) = min(v(p + a pas), v(p + b pas))
    const auto combine = [&](int a, int b) {
        parallelFor(static_cast<size_t>(height), [&](size_t row) {
            uint8_t* out = next.data() + row * static_cast<size_t>(width);
            std::fill_n(out, width, uint8_t{255});
            for (const int k : {a, b}) {
                const int sx = k * dx, sy = static_cast<int>(row) + k * dy;
                if (sy < 0 || sy >= height) continue;
                const uint8_t* src = w.v.data() + static_cast<size_t>(sy) * static_cast<size_t>(width);
                for (int x = std::max(0, -sx); x < std::min(width, width - sx); ++x) out[x] = std::min(out[x], src[x + sx]);
            }
        });
        w.v.swap(next);
    };
    int done = 1; // pixels déjà réunis, à partir du point
    for (; 2 * done <= n; done *= 2) combine(0, done);
    combine(-reach, reach + 1 - done);
}

// Le retrait en octogone : un carré de demi-côté r / 2, puis un losange du reste. Le losange est la somme de deux
// diagonales et d'une croix ; de rayon pair, il prend une seconde croix.
Mask erodeOctagon(const Mask& m, int r, bool atCanvasBounds)
{
    if (m.empty() || r <= 0) return m;
    // Des plus petites valeurs seulement : les octets suffisent, un contour gardé loin hors de l'image tient en mémoire
    const Rect image = m.bounds();
    Levels from;
    from.r = {image.x - r - 1, image.y - r - 1, image.w + 2 * r + 2, image.h + 2 * r + 2};
    from.v.assign(static_cast<size_t>(from.r.w) * static_cast<size_t>(from.r.h), 0);
    readEdges(m, from.r, atCanvasBounds, [&](int x, int y, uint8_t v) { from.at(x, y) = v; });
    Levels w = from;
    const int square = r / 2, diamond = r - square;
    lineMinimum(w, 1, 0, square);
    lineMinimum(w, 0, 1, square);
    const int diagonal = (diamond - 1) / 2;
    lineMinimum(w, 1, 1, diagonal);
    lineMinimum(w, 1, -1, diagonal);
    for (int cross = 2 * diagonal; cross < diamond; ++cross) {
        const Levels v = w;
        parallelFor(static_cast<size_t>(w.r.h), [&](size_t row) {
            const int y = static_cast<int>(row);
            for (int x = 0; x < w.r.w; ++x) {
                uint8_t least = v.at(x, y);
                if (x > 0) least = std::min(least, v.at(x - 1, y));
                if (x + 1 < w.r.w) least = std::min(least, v.at(x + 1, y));
                if (y > 0) least = std::min(least, v.at(x, y - 1));
                if (y + 1 < w.r.h) least = std::min(least, v.at(x, y + 1));
                w.at(x, y) = least;
            }
        });
    }
    for (size_t i = 0; i < w.v.size(); ++i) w.v[i] = std::min(w.v[i], from.v[i]);
    std::vector<uint8_t> out(static_cast<size_t>(m.width()) * static_cast<size_t>(m.height()), 0);
    const Rect in = w.r.intersected(m.extent());
    for (int y = in.y; y < in.bottom(); ++y)
        std::copy_n(&w.at(in.x - w.r.x, y - w.r.y), in.w, out.data() + static_cast<size_t>(y) * static_cast<size_t>(m.width()) + in.x);
    return Mask::fromBytes(m.width(), m.height(), out.data(), m.width());
}

} // namespace

Mask expandSelection(const Mask& m, int radius, bool atCanvasBounds)
{
    if (m.empty() || radius <= 0) return m;
    Window w = readWindow(m, radius + 1, atCanvasBounds);
    w.v = morph(w.v, w.r.w, w.r.h, std::min(radius, w.r.w + w.r.h), true); // ⌈r/2⌉ carrés puis ⌊r/2⌋ croix : l'octogone mesuré
    return writeWindow(w, m.width(), m.height());
}

Mask expandRound(const Mask& m, int radius, bool atCanvasBounds) { return morphology(m, radius, Morph::Expand, atCanvasBounds); }

Mask contractSelection(const Mask& m, int radius, bool atCanvasBounds) { return erodeOctagon(m, radius, atCanvasBounds); }

Mask contractRound(const Mask& m, int radius, bool atCanvasBounds) { return morphology(m, radius, Morph::Contract, atCanvasBounds); }

Mask borderSelection(const Mask& m, int width) { return morphology(m, width, Morph::Border, true); }

Mask smoothSelection(const Mask& m, int radius, bool atCanvasBounds)
{
    if (m.empty() || radius <= 0) return m;
    // La médiane d'un carré de côté 2 r + 1 : un bord adouci le reste, les coins s'arrondissent, les poussières et les petits
    // trous partent (PhotoCraft #32005). Hors du cadre de la sélection, plus de la moitié de chaque carré est vide : rien
    const int r = std::min(radius, 1000);
    const Window w = readWindow(m, r, atCanvasBounds);
    const Rect b = m.bounds();
    const auto line = static_cast<size_t>(w.r.w);
    std::vector<uint8_t> levels(w.v.size());
    for (size_t i = 0; i < levels.size(); ++i) levels[i] = static_cast<uint8_t>(w.v[i] * 255.0f + 0.5f);
    std::vector<uint8_t> out(static_cast<size_t>(m.width()) * static_cast<size_t>(m.height()), 0);
    // Un histogramme par colonne, qui descend d'une ligne à la fois ; celui du carré gagne une colonne et en perd une. Chaque
    // bande de lignes refait les siens : elles ne sont pas plus courtes que le carré
    const int side = 2 * r + 1, band = std::max(side, 64);
    parallelFor(static_cast<size_t>((b.h + band - 1) / band), [&](size_t k) {
        using Column = std::array<uint32_t, 256>;
        std::vector<Column> columns(line, Column{});
        const auto count = [&](int y, uint32_t by) {
            const uint8_t* row = levels.data() + static_cast<size_t>(y) * line;
            for (size_t x = 0; x < line; ++x) columns[x][row[x]] += by;
        };
        const int first = static_cast<int>(k) * band, last = std::min(first + band, b.h);
        for (int y = first; y < first + side - 1; ++y) count(y, 1);
        const uint32_t half = static_cast<uint32_t>(side) * static_cast<uint32_t>(side) / 2;
        for (int y = first; y < last; ++y) {
            count(y + side - 1, 1);
            Column box{};
            for (int x = 0; x < side - 1; ++x)
                for (size_t v = 0; v < box.size(); ++v) box[v] += columns[static_cast<size_t>(x)][v];
            uint8_t* to = out.data() + static_cast<size_t>(b.y + y) * static_cast<size_t>(m.width()) + b.x;
            for (int x = 0; x < b.w; ++x) {
                const Column& in = columns[static_cast<size_t>(x + side - 1)];
                for (size_t v = 0; v < box.size(); ++v) box[v] += in[v];
                uint32_t seen = box[0];
                size_t level = 0;
                while (seen <= half) seen += box[++level];
                to[x] = static_cast<uint8_t>(level);
                const Column& gone = columns[static_cast<size_t>(x)];
                for (size_t v = 0; v < box.size(); ++v) box[v] -= gone[v];
            }
            count(y, ~uint32_t{0});
        }
    });
    return Mask::fromBytes(m.width(), m.height(), out.data(), m.width());
}

int featherSelectionReach(float radius) { return static_cast<int>(std::ceil(3 * selectionSigma(radius))); }

void featherCoverage(std::vector<float>& coverage, Rect window, float radius)
{
    if (window.empty() || coverage.size() != static_cast<size_t>(window.w) * window.h) return;
    Window w{window, std::move(coverage)};
    convolve(w, radius, radius <= 20);
    coverage = std::move(w.v);
}

Mask featherSelection(const Mask& m, float radius, bool atCanvasBounds)
{
    const int reach = featherSelectionReach(radius);
    if (reach == 0 || m.empty()) return m;
    // Sans « limites de la zone de travail », la sélection est prolongée au-delà du document sur toute la
    // portée du flou ; le rectangle dépasse d'autant pour que ses propres bords (des zéros) n'interviennent pas
    Window w = readWindow(m, 2 * reach + 1, atCanvasBounds);
    convolve(w, radius);
    return writeWindow(w, m.width(), m.height());
}

// La plus grande valeur du disque dx² + dy² ≤ reach autour de chaque pixel du document ; w déborde de pad pixels vides. Le
// disque est un empilement de cordes, et le maximum d'une corde celui des deux plages de longueur 2^k qui la couvrent
static std::vector<float> largestWithin(std::vector<float> m, int pad, int w, int h, int reach)
{
    const auto root = [](int v) {
        int r = static_cast<int>(std::sqrt(static_cast<double>(v)));
        while (r * r > v) --r;
        while ((r + 1) * (r + 1) <= v) ++r;
        return r;
    };
    const int r = root(reach), pw = w + 2 * pad;
    std::vector<float> out(static_cast<size_t>(w) * h);
    for (int span = 1; span <= 2 * r + 1; span *= 2) { // m[x] : le plus grand des span pixels à partir de x
        std::vector<std::pair<int, int>> chords;
        for (int dy = 0; dy <= r; ++dy)
            if (const int half = root(reach - dy * dy); 2 * half + 1 >= span && 2 * half + 1 < 2 * span) chords.emplace_back(dy, half);
        parallelFor(static_cast<size_t>(h), [&](size_t y) {
            float* o = out.data() + y * static_cast<size_t>(w);
            for (const auto& [dy, half] : chords)
                for (const int row : {pad + static_cast<int>(y) - dy, pad + static_cast<int>(y) + dy}) {
                    const float* first = m.data() + static_cast<size_t>(row) * pw + pad - half;
                    const float* last = first + 2 * half + 1 - span;
                    for (int x = 0; x < w; ++x) o[x] = std::max({o[x], first[x], last[x]});
                }
        });
        parallelFor(static_cast<size_t>(h + 2 * pad), [&](size_t y) {
            float* row = m.data() + y * static_cast<size_t>(pw);
            for (int x = 0; x + span < pw; ++x) row[x] = std::max(row[x], row[x + span]);
        });
    }
    return out;
}

Mask strokeBand(const Mask& edge, int width, int location, bool ofLayer)
{
    width = std::clamp(width, 1, 250);
    const int out = location == 0 ? 0 : location == 2 ? width : width / 2;
    const int in = width - out;
    bool hard = true;
    std::vector<uint8_t> line(static_cast<size_t>(edge.width()));
    for (int y = 0; hard && y < edge.height(); ++y) {
        edge.readRow(y, 0, edge.width(), line.data());
        hard = std::all_of(line.begin(), line.end(), [](uint8_t v) { return v == 0 || v == 255; });
    }
    // Bord franc : des pixels entiers, le centre à moins de width + 1 d'un pixel sélectionné dehors, de width + ½ d'un pixel
    // hors de la sélection dedans. Le bord d'un calque transparent par endroits : le contour en a la force (PhotoCraft
    // #26654), le plus petit entre l'alpha le plus fort à portée dehors et ce qui manque à l'alpha le plus faible dedans
    if (hard || ofLayer) {
        const Rect b = edge.bounds();
        if (b.empty()) return Mask(edge.width(), edge.height());
        const int pad = std::max(out, in) + 1;
        const Rect r = Rect{b.x - out - 1, b.y - out - 1, b.w + 2 * out + 2, b.h + 2 * out + 2}.intersected({0, 0, edge.width(), edge.height()});
        const int pw = r.w + 2 * pad;
        std::vector<float> v(static_cast<size_t>(pw) * (r.h + 2 * pad));
        for (int y = 0; y < r.h + 2 * pad; ++y) {
            const int dy = r.y - pad + y;
            if (dy < 0 || dy >= edge.height()) continue;
            edge.readRow(dy, 0, edge.width(), line.data());
            for (int x = 0; x < pw; ++x)
                if (const int dx = r.x - pad + x; dx >= 0 && dx < edge.width()) v[static_cast<size_t>(y) * pw + x] = line[static_cast<size_t>(dx)] / 255.0f;
        }
        std::vector<float> clear(v.size());
        std::transform(v.begin(), v.end(), clear.begin(), [](float a) { return 1 - a; });
        const std::vector<float> grown = largestWithin(std::move(v), pad, r.w, r.h, out * (out + 2));
        clear = largestWithin(std::move(clear), pad, r.w, r.h, in * (in + 1));
        Window w{r, grown};
        for (size_t i = 0; i < w.v.size(); ++i) w.v[i] = std::min(w.v[i], clear[i]);
        return writeWindow(w, edge.width(), edge.height());
    }
    Mask band = out > 0 ? expandSelection(edge, out, true) : edge;
    if (in > 0) band.combine(contractRound(edge, in, true), Mask::Op::Subtract);
    else band.combine(edge, Mask::Op::Subtract);
    return band;
}

bool hasVisibleOutline(const Mask& m)
{
    for (int ty = 0; ty < m.tilesY(); ++ty)
        for (int tx = 0; tx < m.tilesX(); ++tx)
            if (const MaskTile* t = m.tile(tx, ty))
                for (uint8_t v : t->v)
                    if (v >= 128) return true;
    return false;
}

Mask growSelection(const Mask& m, const uint8_t* rgba, std::ptrdiff_t stride, int tolerance, bool contiguous)
{
    const int w = m.width(), h = m.height();
    if (m.empty() || w <= 0 || h <= 0) return m;
    const auto px = [&](int x, int y) { return rgba + y * stride + static_cast<std::ptrdiff_t>(x) * 4; };
    const auto key = [](const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; };

    // Couleurs des pixels sélectionnés à plus de 50 %, rangées par cases de la taille de la tolérance
    std::vector<uint8_t> sel(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; ++y) m.readRow(y, 0, w, sel.data() + static_cast<size_t>(y) * w);
    const int cell = tolerance + 1;
    const auto cellKey = [cell](int r, int g, int b) { return uint32_t(r / cell) | uint32_t(g / cell) << 8 | uint32_t(b / cell) << 16; };
    std::unordered_map<uint32_t, std::vector<std::array<uint8_t, 4>>> cells;
    std::unordered_map<uint32_t, bool> seen;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            if (sel[static_cast<size_t>(y) * w + x] < 128) continue;
            const uint8_t* p = px(x, y);
            if (!seen.emplace(key(p), true).second) continue;
            cells[cellKey(p[0], p[1], p[2])].push_back({p[0], p[1], p[2], p[3]});
        }
    if (cells.empty()) return m;
    // Étendre laisse un pixel transparent à part d'un opaque, même à la tolérance la plus haute (PhotoCraft)
    const int alphaTolerance = contiguous ? std::min(tolerance, 254) : tolerance;
    std::unordered_map<uint32_t, bool> memo;
    const auto matches = [&](const uint8_t* p) {
        const uint32_t k = key(p);
        if (const auto it = memo.find(k); it != memo.end()) return it->second;
        bool found = false;
        const int cr = p[0] / cell, cg = p[1] / cell, cb = p[2] / cell;
        for (int dr = -1; dr <= 1 && !found; ++dr)
            for (int dg = -1; dg <= 1 && !found; ++dg)
                for (int db = -1; db <= 1 && !found; ++db) {
                    if (cr + dr < 0 || cg + dg < 0 || cb + db < 0) continue;
                    const auto it = cells.find(uint32_t(cr + dr) | uint32_t(cg + dg) << 8 | uint32_t(cb + db) << 16);
                    if (it == cells.end()) continue;
                    for (const auto& c : it->second) {
                        int d = 0;
                        for (int i = 0; i < 4; ++i) d = std::max(d, std::abs(int(c[static_cast<size_t>(i)]) - int(p[i])));
                        if (d <= tolerance && std::abs(int(c[3]) - int(p[3])) <= alphaTolerance) {
                            found = true;
                            break;
                        }
                    }
                }
        memo.emplace(k, found);
        return found;
    };

    std::vector<uint8_t> out(sel.size());
    for (size_t i = 0; i < sel.size(); ++i) out[i] = sel[i] >= 128 ? 255 : 0;
    if (contiguous) {
        // Depuis le bord de la sélection, de proche en proche
        std::vector<std::pair<int, int>> stack;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (out[static_cast<size_t>(y) * w + x]) stack.emplace_back(x, y);
        while (!stack.empty()) {
            const auto [x, y] = stack.back();
            stack.pop_back();
            const std::pair<int, int> next[4] = {{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}};
            for (const auto& [nx, ny] : next) {
                if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                uint8_t& o = out[static_cast<size_t>(ny) * w + nx];
                if (o || !matches(px(nx, ny))) continue;
                o = 255;
                stack.emplace_back(nx, ny);
            }
        }
    } else {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                uint8_t& o = out[static_cast<size_t>(y) * w + x];
                if (!o && matches(px(x, y))) o = 255;
            }
    }
    return Mask::fromBytes(w, h, out.data(), w);
}

} // namespace img

// Découpage de la Galerie de filtres, d'après PhotoCraft (crates/algo/src/cutout).
#include "cutout.h"

#include "parallel.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <numeric>
#include <queue>
#include <unordered_map>

namespace img::gallery {
namespace {

using Px = std::array<float, 3>;
constexpr uint32_t outside = UINT32_MAX;

uint32_t findRoot(std::vector<uint32_t>& parent, uint32_t i)
{
    while (parent[i] != i) {
        parent[i] = parent[parent[i]];
        i = parent[i];
    }
    return i;
}

float bySimplicity(const std::array<float, 11>& table, float simplicity)
{
    const float s = std::isfinite(simplicity) ? std::clamp(simplicity, 0.0f, 10.0f) : 0.0f;
    const size_t i = std::min<size_t>(static_cast<size_t>(std::floor(s)), 9);
    const float t = s - static_cast<float>(i);
    return table[i] + (table[i + 1] - table[i]) * t;
}

// Les pixels d'une même bande forment des zones. Fusionner les petites
// zones avec la voisine qui partage le plus de bord, en commençant par la plus petite.
struct Regions {
    std::vector<uint32_t> ids;
    std::vector<Px> colours;
};

Regions regions(const std::vector<Px>& pixels, size_t w, size_t h, int levelsIn, float simplicity)
{
    const int levels = std::clamp(levelsIn, 2, 8);
    // Sur la rampe de la galerie les seuils sont des multiples d'une
    // largeur entière (37 niveaux pour sept bandes, 43 pour six).
    const int step = (256 + levels / 2) / levels;
    std::vector<uint8_t> labels(w * h);
    for (size_t i = 0; i < labels.size(); ++i) {
        const Px& p = pixels[i];
        float v = (p[0] + p[1] + p[2]) / 3;
        v = std::isfinite(v) ? std::clamp(v, 0.0f, 1.0f) : 0.0f;
        // Garder la précision du document entre les seuils, en particulier
        // pour le tracé des obliques sur les rampes en virgule flottante.
        labels[i] = static_cast<uint8_t>(std::min(static_cast<int>(256 * v) / step, levels - 1));
    }
    // Zones 4-connexes, numérotées dans l'ordre du balayage
    std::vector<uint32_t> comp(w * h), parent;
    for (size_t y = 0; y < h; ++y)
        for (size_t x = 0; x < w; ++x) {
            const size_t i = y * w + x;
            const bool up = y > 0 && labels[i - w] == labels[i], left = x > 0 && labels[i - 1] == labels[i];
            if (up && left) {
                const uint32_t ra = findRoot(parent, comp[i - w]), rb = findRoot(parent, comp[i - 1]);
                const uint32_t lo = std::min(ra, rb), hi = std::max(ra, rb);
                parent[hi] = lo;
                comp[i] = lo;
            } else if (up) {
                comp[i] = comp[i - w];
            } else if (left) {
                comp[i] = comp[i - 1];
            } else {
                parent.push_back(static_cast<uint32_t>(parent.size()));
                comp[i] = static_cast<uint32_t>(parent.size() - 1);
            }
        }
    // Deux plages de même ton peuvent aussi se toucher en un seul point.
    // À un croisement de deux diagonales, ne pas souder tout le damier.
    // On raccorde le ton le plus sombre de deux bandes voisines si les
    // quatre coins sont des aplats, pour ne pas enchaîner des grains isolés.
    const auto join = [&](size_t i, size_t j) {
        const uint32_t a = findRoot(parent, comp[i]), b = findRoot(parent, comp[j]);
        parent[std::max(a, b)] = std::min(a, b);
    };
    for (size_t y = 1; y < h; ++y)
        for (size_t x = 1; x < w; ++x) {
            const size_t se = y * w + x, sw = se - 1, ne = se - w, nw = ne - 1;
            const bool down = labels[nw] == labels[se] && labels[nw] != labels[ne] && labels[nw] != labels[sw];
            const bool up = labels[ne] == labels[sw] && labels[ne] != labels[nw] && labels[ne] != labels[se];
            if (down && up) {
                if (std::abs(labels[nw] - labels[ne]) != 1 || x < 2 || y < 2 || x + 1 == w || y + 1 == h) continue;
                const auto flat = [&](size_t i, size_t a, size_t b, size_t c) {
                    return labels[i] == labels[a] && labels[i] == labels[b] && labels[i] == labels[c];
                };
                if (!flat(nw, nw - 1, nw - w, nw - w - 1) || !flat(ne, ne + 1, ne - w, ne - w + 1) ||
                    !flat(sw, sw - 1, sw + w, sw + w - 1) || !flat(se, se + 1, se + w, se + w + 1)) continue;
                if (labels[nw] < labels[ne]) join(nw, se);
                else join(ne, sw);
            } else if (down) join(nw, se);
            else if (up) join(ne, sw);
        }
    std::vector<uint32_t> index(parent.size(), UINT32_MAX);
    uint32_t n = 0;
    for (uint32_t& c : comp) {
        const uint32_t root = findRoot(parent, c);
        if (index[root] == UINT32_MAX) index[root] = n++;
        c = index[root];
    }
    // Fusion des petites zones
    std::vector<uint32_t> area(n, 0);
    std::vector<std::array<double, 3>> sum(n, {0, 0, 0});
    for (size_t i = 0; i < comp.size(); ++i) {
        ++area[comp[i]];
        for (size_t c = 0; c < 3; ++c) sum[comp[i]][c] += pixels[i][c];
    }
    std::unordered_map<uint64_t, uint32_t> shared;
    for (size_t y = 0; y < h; ++y)
        for (size_t x = 0; x < w; ++x) {
            const uint32_t a = comp[y * w + x];
            for (const auto& [nx, ny] : {std::pair{x + 1, y}, std::pair{x, y + 1}})
                if (nx < w && ny < h) {
                    const uint32_t b = comp[ny * w + nx];
                    if (a != b) ++shared[(static_cast<uint64_t>(std::min(a, b)) << 32) | std::max(a, b)];
                }
        }
    std::vector<std::vector<std::pair<uint32_t, uint32_t>>> adj(n);
    std::vector<std::pair<uint64_t, uint32_t>> pairs(shared.begin(), shared.end());
    std::sort(pairs.begin(), pairs.end());
    for (const auto& [key, len] : pairs) {
        const auto a = static_cast<uint32_t>(key >> 32), b = static_cast<uint32_t>(key);
        adj[a].push_back({b, len});
        adj[b].push_back({a, len});
    }
    static constexpr std::array<float, 11> kArea{25, 25, 25, 50, 100, 400, 1500, 5000, 10000, 16000, 30000};
    const auto minArea = static_cast<uint32_t>(std::round(bySimplicity(kArea, simplicity)));
    std::vector<uint32_t> owner(n);
    std::iota(owner.begin(), owner.end(), 0u);
    using Item = std::pair<uint32_t, uint32_t>;
    std::priority_queue<Item, std::vector<Item>, std::greater<>> heap;
    for (uint32_t i = 0; i < n; ++i)
        if (area[i] < minArea) heap.push({area[i], i});
    while (!heap.empty()) {
        const auto [a, id] = heap.top();
        heap.pop();
        if (findRoot(owner, id) != id || area[id] != a || a >= minArea) continue;
        std::vector<std::pair<uint32_t, uint32_t>> nb;
        for (const auto& [k, len] : adj[id]) {
            const uint32_t r = findRoot(owner, k);
            if (r != id) nb.push_back({r, len});
        }
        adj[id].clear();
        std::sort(nb.begin(), nb.end());
        std::vector<std::pair<uint32_t, uint32_t>> merged;
        for (const auto& e : nb) {
            if (!merged.empty() && merged.back().first == e.first) merged.back().second += e.second;
            else merged.push_back(e);
        }
        if (merged.empty()) continue;
        // La voisine au plus long bord commun ; à égalité, la plus petite
        auto best = merged.front();
        for (const auto& e : merged)
            if (e.second > best.second || (e.second == best.second && e.first < best.first)) best = e;
        const uint32_t t = best.first;
        owner[id] = t;
        area[t] += area[id];
        for (size_t c = 0; c < 3; ++c) sum[t][c] += sum[id][c];
        for (const auto& e : merged)
            if (e.first != t) adj[t].push_back(e);
        if (area[t] < minArea) heap.push({area[t], t});
    }
    std::vector<uint32_t> reg(comp.size());
    std::vector<Px> colours;
    std::vector<uint32_t> regionOf(n, UINT32_MAX);
    for (size_t i = 0; i < comp.size(); ++i) {
        const uint32_t root = findRoot(owner, comp[i]);
        if (regionOf[root] == UINT32_MAX) {
            regionOf[root] = static_cast<uint32_t>(colours.size());
            const double a = std::max<uint32_t>(area[root], 1);
            colours.push_back({static_cast<float>(sum[root][0] / a), static_cast<float>(sum[root][1] / a), static_cast<float>(sum[root][2] / a)});
        }
        reg[i] = regionOf[root];
    }
    return {std::move(reg), std::move(colours)};
}

struct Point {
    float x = 0, y = 0;
    Point operator+(Point b) const { return {x + b.x, y + b.y}; }
    Point operator-(Point b) const { return {x - b.x, y - b.y}; }
    Point operator*(float f) const { return {x * f, y * f}; }
    float length() const { return std::sqrt(x * x + y * y); }
};

float cross(Point a, Point b) { return a.x * b.y - a.y * b.x; }

struct Chain {
    std::vector<Point> points;
    uint32_t left = outside, right = outside;
    bool closed = false;
};

// À chaque sommet de la grille, les quatre bits de poids faible indiquent les arêtes
// à suivre vers l'est, le sud, l'ouest et le nord. Une arête ne se trace qu'une fois,
// les deux zones qui la bordent la parcourront en sens opposés au remplissage.
std::vector<Chain> trace(const Regions& zones, const std::vector<Px>& pixels, int w, int h)
{
    const size_t stride = size_t(w) + 1;
    const auto index = [stride](int x, int y) { return size_t(y) * stride + size_t(x); };
    const auto pixel = [w](int x, int y) { return size_t(y) * size_t(w) + size_t(x); };
    const auto at = [&](int x, int y) { return x < 0 || y < 0 || x >= w || y >= h ? outside : zones.ids[pixel(x, y)]; };
    constexpr uint8_t junction = 16;
    std::vector<uint8_t> grid(stride * (size_t(h) + 1));
    parallelFor(size_t(h) + 1, [&](size_t row) {
        const int y = int(row);
        uint32_t a = outside, d = outside;
        for (int x = 0; x <= w; ++x) {
            const uint32_t b = at(x, y - 1), c = at(x, y);
            const unsigned mask = (b != c ? 1u : 0u) | (c != d ? 2u : 0u) | (d != a ? 4u : 0u) | (a != b ? 8u : 0u);
            const bool corner = (x == 0 || x == w) && (y == 0 || y == h);
            grid[index(x, y)] = uint8_t(mask | (corner || std::popcount(mask) >= 3 ? junction : 0));
            a = b;
            d = c;
        }
    });

    // Replacer l'arête entre deux pixels d'après leur mélange des couleurs des deux zones.
    const auto sample = [&](int lx, int ly, int rx, int ry) {
        const Point mid{float(lx + rx + 1) / 2, float(ly + ry + 1) / 2};
        const uint32_t l = at(lx, ly), r = at(rx, ry);
        if (l == outside || r == outside) return mid;
        const auto& a = zones.colours[l];
        const auto& b = zones.colours[r];
        const Px diff{b[0] - a[0], b[1] - a[1], b[2] - a[2]};
        const auto dot = [&](Px c) { return c[0] * diff[0] + c[1] * diff[1] + c[2] * diff[2]; };
        const float norm = dot(diff);
        if (!std::isfinite(norm) || norm < 1e-4f) return mid;
        const auto fraction = [&](Px c) { return std::clamp(dot({c[0] - a[0], c[1] - a[1], c[2] - a[2]}) / norm, 0.f, 1.f); };
        const float offset = std::clamp((1.f - fraction(pixels[pixel(rx, ry)])) - fraction(pixels[pixel(lx, ly)]), -0.5f, 0.5f);
        if (!std::isfinite(offset)) return mid;
        return mid + Point{float(rx - lx), float(ry - ly)} * offset;
    };
    std::vector<Chain> chains;
    const auto walk = [&](int x, int y, bool closed) {
        constexpr int dx[]{1, 0, -1, 0}, dy[]{0, 1, 0, -1};
        constexpr int cx[]{0, 0, -1, -1}, cy[]{-1, 0, 0, -1};
        Chain chain;
        chain.closed = closed;
        if (!closed) chain.points.push_back({float(x), float(y)});
        bool first = true;
        while (const unsigned available = grid[index(x, y)] & 15u) {
            const int dir = std::countr_zero(available);
            const int lx = x + cx[dir], ly = y + cy[dir];
            const int rx = x + cx[(dir + 1) % 4], ry = y + cy[(dir + 1) % 4];
            if (first) {
                chain.left = at(lx, ly);
                chain.right = at(rx, ry);
                first = false;
            }
            chain.points.push_back(sample(lx, ly, rx, ry));
            grid[index(x, y)] ^= uint8_t(1u << dir);
            x += dx[dir];
            y += dy[dir];
            grid[index(x, y)] ^= uint8_t(1u << (dir ^ 2));
            if (grid[index(x, y)] & junction) {
                chain.points.push_back({float(x), float(y)});
                chain.closed = false;
                break;
            }
        }
        if (chain.points.size() > 1) chains.push_back(std::move(chain));
    };
    // Les chaînes entre jonctions d'abord. Il ne reste ensuite que les boucles isolées.
    for (int y = 0; y <= h; ++y)
        for (int x = 0; x <= w; ++x)
            if (grid[index(x, y)] & junction)
                while (grid[index(x, y)] & 15u) walk(x, y, false);
    for (int y = 0; y <= h; ++y)
        for (int x = 0; x <= w; ++x)
            if (grid[index(x, y)] & 3u) walk(x, y, true);
    return chains;
}

double signedArea(const std::vector<Point>& points)
{
    const auto origin = points.front();
    double area = 0;
    for (size_t i = 1; i < points.size(); ++i) {
        const auto a = points[i - 1], b = points[i];
        area += (double(a.x) - origin.x) * (double(b.y) - origin.y) - (double(a.y) - origin.y) * (double(b.x) - origin.x);
    }
    return area * 0.5;
}

// Douglas-Peucker avec une pile explicite, y compris pour le tronçon qui ferme une boucle.
void simplify(const std::vector<Point>& points, size_t start, size_t end, float tolerance, std::vector<Point>& out)
{
    const size_t n = points.size();
    std::vector<std::pair<size_t, size_t>> stack{{start, end}};
    while (!stack.empty()) {
        const auto [a, b] = stack.back();
        stack.pop_back();
        const Point from = points[a % n], d = points[b % n] - from;
        const float length = d.length();
        size_t best = a;
        float maxDist = tolerance;
        for (size_t i = a + 1; i < b; ++i) {
            const Point offset = points[i % n] - from;
            const float distance = length < 1e-6f ? offset.length() : std::abs(cross(offset, d)) / length;
            if (distance > maxDist) best = i, maxDist = distance;
        }
        if (best == a) out.push_back(from);
        else {
            stack.emplace_back(best, b);
            stack.emplace_back(a, best);
        }
    }
}

void fit(Chain& chain, float tolerance, float fidelity)
{
    const auto& original = chain.points;
    const size_t n = original.size();
    if (n < 3) return;
    const bool closed = chain.closed;
    auto points = original;
    // À faible fidélité, deux passes arrondissent le contour sans déplacer les jonctions.
    const size_t radius = size_t(std::max(0.f, std::round((2.f - fidelity) * 3)));
    for (int pass = 0; radius && pass < 2; ++pass) {
        const auto src = points;
        for (size_t i = 0; i < n; ++i) {
            const size_t r = closed ? std::min(radius, (n - 1) / 2) : std::min({radius, i, n - 1 - i});
            if (!r) continue;
            Point sum;
            for (size_t k = 0; k <= 2 * r; ++k) sum = sum + src[(i + n - r + k) % n];
            points[i] = {sum.x / float(2 * r + 1), sum.y / float(2 * r + 1)};
        }
    }
    // Retenir les maxima locaux de changement de direction sur trois pas de chaque côté.
    const float limit = (100.f - 22.5f * fidelity) * (std::numbers::pi_v<float> / 180.f);
    constexpr size_t k = 3;
    const size_t begin = closed ? 0 : k, end = closed ? n : n - k;
    std::vector<float> turns(n);
    for (size_t i = begin; i < end; ++i) {
        const Point a = points[i] - points[(i + n - k) % n], b = points[(i + k) % n] - points[i];
        const float la = a.length(), lb = b.length();
        if (la >= 1e-6f && lb >= 1e-6f)
            turns[i] = std::acos(std::clamp((a.x * b.x + a.y * b.y) / (la * lb), -1.f, 1.f));
    }
    std::vector<size_t> keep;
    if (!closed) keep.push_back(0);
    for (size_t i = begin; i < end; ++i) {
        if (turns[i] <= limit) continue;
        bool sharpest = true;
        for (size_t j = 1; j <= k; ++j)
            if (turns[(i + n - j) % n] >= turns[i] || turns[(i + j) % n] > turns[i]) sharpest = false;
        if (sharpest) keep.push_back(i);
    }
    if (!closed) keep.push_back(n - 1);

    // Replacer un angle vif à l'intersection des deux côtés si elle est à un pixel au plus.
    const auto rounded = points;
    for (size_t i : keep) {
        if (!closed && (i == 0 || i + 1 == n)) continue;
        const Point a = rounded[(i + n - k) % n], b = rounded[(i + 1) % n];
        const Point da = rounded[(i + n - 1) % n] - a, db = rounded[(i + k) % n] - b;
        const float det = cross(da, db);
        if (std::abs(det) < 1e-6f) continue;
        const Point hit = a + da * (cross(b - a, db) / det);
        if ((hit - rounded[i]).length() <= 1.f) points[i] = hit;
    }
    if (closed && keep.size() < 2) {
        const size_t a = keep.empty() ? 0 : keep.front();
        float maxDist = 0;
        size_t far = a;
        for (size_t i = 0; i < n; ++i)
            if (const float d = (points[i] - points[a]).length(); d >= maxDist) far = i, maxDist = d;
        if (a == far) far = (a + n / 2) % n;
        keep = {std::min(a, far), std::max(a, far)};
    }
    std::vector<Point> out;
    for (size_t i = 1; i < keep.size(); ++i) simplify(points, keep[i - 1], keep[i], tolerance, out);
    if (!closed) out.push_back(points.back());
    else {
        simplify(points, keep.back(), keep.front() + n, tolerance, out);
        out.push_back(out.front());
        // Un petit îlot ne doit ni changer de sens ni perdre plus de la moitié de sa surface.
        const double before = signedArea(original), after = signedArea(out);
        if (before * after <= 0 || std::abs(after) < std::abs(before) * 0.5) {
            chain.points.push_back(original.front());
            return;
        }
    }
    chain.points = std::move(out);
}

struct Shape {
    float x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
    std::vector<std::pair<size_t, bool>> edges;
    void include(Point p)
    {
        x0 = std::min(x0, p.x);
        y0 = std::min(y0, p.y);
        x1 = std::max(x1, p.x);
        y1 = std::max(y1, p.y);
    }
};

// L'aire signée à droite d'un segment se cumule par différences sur chaque ligne.
// Les deux colonnes en plus reçoivent la fin des segments au bord droit de la zone.
struct Coverage {
    int left, top, right, bottom;
    size_t stride;
    std::vector<float> rows;

    void reset(const Shape& shape, int w, int h)
    {
        left = std::clamp(int(std::floor(shape.x0)) - 1, 0, w);
        top = std::clamp(int(std::floor(shape.y0)), 0, h);
        right = std::clamp(int(std::ceil(shape.x1)) + 1, left, w);
        bottom = std::clamp(int(std::ceil(shape.y1)), top, h);
        stride = size_t(right - left) + 2;
        rows.assign(stride * size_t(bottom - top), 0.f);
    }

    float* row(int y) { return rows.data() + size_t(y - top) * stride; }

    void line(Point a, Point b)
    {
        if (a.y == b.y) return;
        const float dir = a.y < b.y ? 1.f : -1.f;
        if (dir < 0) std::swap(a, b);
        const int start = std::max(int(std::floor(a.y)), top), end = std::min(int(std::ceil(b.y)), bottom);
        if (start >= end) return;
        const float slope = (b.x - a.x) / (b.y - a.y);
        float x = a.x + std::max(float(start) - a.y, 0.f) * slope;
        for (int y = start; y < end; ++y) {
            const float dy = std::min(float(y + 1), b.y) - std::max(float(y), a.y);
            const float next = x + slope * dy;
            const float d = dy * dir;
            const float x0 = std::clamp(std::min(x, next), float(left), float(right));
            const float x1 = std::clamp(std::max(x, next), float(left), float(right));
            const float low = std::floor(x0), high = std::ceil(x1);
            const int i = int(low) - left, j = int(high) - left;
            float* dst = row(y);
            if (j <= i + 1) {
                const float f = 0.5f * (x0 + x1) - low;
                dst[i] += d - d * f;
                dst[i + 1] += d * f;
            } else {
                // Aire des deux triangles aux extrémités, puis des trapèzes intérieurs.
                const float sx = 1.f / (x1 - x0);
                const float u = x0 - low, v = x1 - high + 1.f;
                const float first = 0.5f * sx * (1.f - u) * (1.f - u), last = 0.5f * sx * v * v;
                dst[i] += d * first;
                if (j == i + 2) dst[i + 1] += d * (1.f - first - last);
                else {
                    const float area = sx * (1.5f - u);
                    dst[i + 1] += d * (area - first);
                    for (int k = i + 2; k < j - 1; ++k) dst[k] += d * sx;
                    dst[j - 1] += d * (1.f - (area + float(j - i - 3) * sx) - last);
                }
                dst[j] += d * last;
            }
            x = next;
        }
    }

    void segment(Point a, Point b, float width)
    {
        if (a.y == b.y) return;
        // La partie à gauche de l'image compte sur toute la ligne. Celle à droite ne compte pas.
        const Point d = b - a;
        float cuts[4]{};
        int count = 1;
        if (d.x != 0)
            for (float x : {d.x > 0 ? 0.f : width, d.x > 0 ? width : 0.f}) {
                const float t = (x - a.x) / d.x;
                if (t > 0 && t < 1) cuts[count++] = t;
            }
        cuts[count++] = 1.f;
        for (int i = 1; i < count; ++i) {
            Point p = a + d * cuts[i - 1], q = a + d * cuts[i];
            const float mid = (p.x + q.x) / 2;
            if (mid >= width) continue;
            if (mid < 0) p.x = q.x = 0;
            else {
                p.x = std::clamp(p.x, 0.f, width);
                q.x = std::clamp(q.x, 0.f, width);
            }
            line(p, q);
        }
    }
};

void fill(std::vector<Px>& pixels, int w, int h, const std::vector<Chain>& chains, const std::vector<Px>& colours)
{
    std::vector<Shape> shapes(colours.size());
    for (size_t i = 0; i < chains.size(); ++i) {
        const auto& chain = chains[i];
        for (auto [region, reverse] : {std::pair{chain.left, false}, std::pair{chain.right, true}}) {
            if (region == outside) continue;
            auto& shape = shapes[region];
            shape.edges.emplace_back(i, reverse);
            for (Point p : chain.points) shape.include(p);
        }
    }
    std::fill(pixels.begin(), pixels.end(), Px{});
    std::vector<float> weights(pixels.size());
    Coverage coverage;
    for (size_t r = 0; r < shapes.size(); ++r) {
        const auto& shape = shapes[r];
        if (shape.edges.empty()) continue;
        coverage.reset(shape, w, h);
        for (const auto& [id, reverse] : shape.edges) {
            const auto& points = chains[id].points;
            for (size_t i = 1; i < points.size(); ++i) {
                if (reverse) coverage.segment(points[i], points[i - 1], float(w));
                else coverage.segment(points[i - 1], points[i], float(w));
            }
        }
        for (int y = coverage.top; y < coverage.bottom; ++y) {
            const float* row = coverage.row(y);
            float sum = 0;
            for (int x = coverage.left; x < coverage.right; ++x) {
                sum += row[x - coverage.left];
                const float area = std::min(std::abs(sum), 1.f);
                if (area <= 0) continue;
                const size_t i = size_t(y) * size_t(w) + size_t(x);
                for (size_t c = 0; c < 3; ++c) pixels[i][c] += colours[r][c] * area;
                weights[i] += area;
            }
        }
    }
    for (size_t i = 0; i < pixels.size(); ++i)
        if (weights[i] > 1e-6f)
            for (float& value : pixels[i]) value /= weights[i];
}

// Un bord droit entre deux aplats reçoit un sixième du ton voisin.
// Les obliques ont déjà été lissées par leur couverture fractionnaire.
void softenSteps(std::vector<Px>& pixels, int w, int h)
{
    for (int axis = 0; axis < 2; ++axis) {
        const int length = axis ? h : w, stride = axis ? w : 1;
        if (length < 4) continue;
        parallelFor(static_cast<size_t>(axis ? w : h), [&](size_t line) {
            Px* p = pixels.data() + (axis ? line : line * w);
            bool flat = p[0] == p[stride];
            for (int i = 1; i < length - 2; ++i) {
                const size_t j = static_cast<size_t>(i) * stride;
                const Px a = p[j], b = p[j + stride];
                if (!flat || a == b || b != p[j + 2 * stride]) {
                    flat = a == b;
                    continue;
                }
                for (size_t c = 0; c < 3; ++c) {
                    p[j][c] = (5 * a[c] + b[c]) / 6;
                    p[j + stride][c] = (a[c] + 5 * b[c]) / 6;
                }
                // Les deux pixels de droite étaient égaux avant le mélange.
                // Ne pas perdre le prochain bord si l'aplat ne fait que 2 px.
                ++i;
            }
        });
    }
}

} // namespace

void cutout(std::vector<Px>& pixels, int width, int height, int levels, float simplicity, float fidelity)
{
    if (width <= 0 || height <= 0 || pixels.size() != size_t(width) * size_t(height)) return;
    // Un échantillon non fini d'un document flottant ne doit pas contaminer toute une zone.
    for (auto& pixel : pixels)
        for (float& value : pixel)
            if (!std::isfinite(value)) value = 0;
    auto zones = regions(pixels, size_t(width), size_t(height), levels, simplicity);
    auto chains = trace(zones, pixels, width, height);
    std::vector<uint32_t>().swap(zones.ids);
    constexpr std::array<float, 11> tolerance{0.5f, 0.5f, 0.6f, 0.8f, 1.0f, 1.5f, 2.5f, 4.0f, 7.0f, 12.0f, 20.0f};
    fidelity = std::isfinite(fidelity) ? std::clamp(fidelity, 1.f, 3.f) : 2.f;
    const float tol = bySimplicity(tolerance, simplicity) * std::pow(2.f, 2.f - fidelity);
    parallelFor(chains.size(), [&](size_t i) { fit(chains[i], tol, fidelity); });
    fill(pixels, width, height, chains, zones.colours);
    softenSteps(pixels, width, height);
}

} // namespace img::gallery

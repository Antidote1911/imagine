// Découpage de la Galerie de filtres. Les mires de la série 33 isolent
// le tracé par seuil, la sélection des sommets et la couleur des aplats.
#include "cutout.h"

#include "parallel.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

namespace img::gallery {
namespace {

using Px = std::array<float, 3>;

struct Point {
    int x, y;
    bool operator==(const Point&) const = default;
};

// Un contour suit les centres des pixels clairs. Une diagonale entre deux
// pixels clairs est un pas, tout comme un déplacement horizontal ou vertical.
class Contours {
    int w, h, step, threshold = 0;
    double cosine;
    const std::vector<uint8_t>& input;
    std::vector<uint8_t> visited, mask;
    std::vector<Point> path;
    std::vector<std::vector<int>> crossings;

    size_t index(Point p) const { return static_cast<size_t>(p.y) * w + p.x; }

    bool light(Point p) const
    {
        return p.x >= 0 && p.y >= 0 && p.x < w && p.y < h && input[index(p)] >= threshold;
    }

    // Aux fidélités 2 et 3, garder aussi les sommets où la direction
    // change de 80° ou 40° en onze pas de part et d'autre du point.
    bool corner(size_t i) const
    {
        if (cosine < -1) return false;
        const size_t n = path.size();
        const Point a = path[(i + n - 11) % n], b = path[i], c = path[(i + 11) % n];
        const int ux = b.x - a.x, uy = b.y - a.y, vx = c.x - b.x, vy = c.y - b.y;
        const int dot = ux * vx + uy * vy;
        return dot <= cosine * std::sqrt(static_cast<double>((ux * ux + uy * uy) * (vx * vx + vy * vy)));
    }

    void paint(uint8_t value)
    {
        const size_t n = path.size();
        if (n < 24 || n <= 2 * static_cast<size_t>(step)) return;
        int first = h, last = 0;
        size_t previous = 0;
        for (size_t j = 1; j <= n; ++j) {
            if (j != n && j % step && !corner(j)) continue;
            Point a = path[previous], b = path[j == n ? 0 : j];
            previous = j;
            if (a.y > b.y) std::swap(a, b);
            first = std::min(first, a.y);
            last = std::max(last, b.y);
            // Intersection à mi-hauteur de chaque ligne. Les deux
            // extrémités horizontales sont incluses, le bas est exclu.
            const int64_t dy = 2LL * (b.y - a.y);
            for (int y = a.y; y < b.y; ++y) {
                const int64_t num = a.x * dy + (b.x - a.x) * (2LL * (y - a.y) + 1);
                crossings[y].push_back(static_cast<int>(num / dy));
            }
        }
        for (int y = first; y < last; ++y) {
            auto& row = crossings[y];
            std::sort(row.begin(), row.end());
            auto* dst = mask.data() + static_cast<size_t>(y) * w;
            for (size_t i = 1; i < row.size(); i += 2)
                std::fill(dst + row[i - 1], dst + row[i] + 1, value);
            row.clear();
        }
    }

    void follow(Point start, int side)
    {
        // La normale pointe vers le côté sombre. Une même case peut
        // appartenir à plusieurs contours, d'où les quatre bits de visite.
        constexpr Point directions[]{{-1, 0}, {0, 1}, {1, 0}, {0, -1}};
        Point p = start;
        int k = side;
        path.clear();
        do {
            visited[index(p)] |= static_cast<uint8_t>(1 << k);
            const Point normal = directions[k], along = directions[(k + 1) % 4];
            const Point next{p.x + along.x, p.y + along.y};
            const Point diagonal{next.x + normal.x, next.y + normal.y};
            if (light(diagonal)) {
                path.push_back(p);
                p = diagonal;
                k = (k + 3) % 4;
            } else if (light(next)) {
                path.push_back(p);
                p = next;
            } else {
                k = (k + 1) % 4;
            }
        } while (p != start || k != side);
        // Le balayage rencontre l'extérieur à gauche avant les trous
        // à droite, puis les éventuels îlots à l'intérieur des trous.
        paint(side == 0 ? 1 : 0);
    }

public:
    Contours(int width, int height, const std::vector<uint8_t>& labels, int simplicity, int fidelity)
        : w(width), h(height), step(1 << simplicity),
          cosine(fidelity == 1 ? -2.0 : std::cos((fidelity == 2 ? 80.0 : 40.0) * std::numbers::pi / 180)),
          input(labels), visited(input.size()), mask(input.size()), crossings(height)
    {}

    std::vector<uint8_t> bands(int levels)
    {
        std::vector<uint8_t> result(input.size());
        for (threshold = 1; threshold < levels; ++threshold) {
            std::fill(visited.begin(), visited.end(), 0);
            std::fill(mask.begin(), mask.end(), 0);
            for (int y = 0; y < h; ++y) {
                cancellationPoint();
                for (int x = 0; x < w; ++x) {
                    const Point p{x, y};
                    const size_t i = index(p);
                    if (input[i] < threshold) continue;
                    if (!(visited[i] & 1) && !light({x - 1, y})) follow(p, 0);
                    if (!(visited[i] & 4) && !light({x + 1, y})) follow(p, 2);
                }
            }
            for (size_t i = 0; i < result.size(); ++i)
                if (mask[i]) result[i] = static_cast<uint8_t>(threshold);
        }
        return result;
    }
};

// La couleur moyenne est celle des pixels couverts après simplification.
// Explorer par segments horizontaux pour ne pas empiler chaque pixel d'un
// grand aplat. Deux segments qui se touchent en diagonale communiquent.
void flatColors(std::span<Px> pixels, std::vector<uint8_t>& labels, int w, int h, bool bytes)
{
    struct Run { int left, right, y; };
    std::vector<Run> runs;
    constexpr uint8_t done = 255;
    for (size_t start = 0; start < labels.size(); ++start) {
        const uint8_t label = labels[start];
        if (label == done) continue;
        cancellationPoint();
        runs.clear();
        std::array<double, 3> sum{};
        size_t count = 0;
        const auto append = [&](int x, int y) {
            const size_t row = static_cast<size_t>(y) * w;
            int left = x, right = x;
            while (left && labels[row + left - 1] == label) --left;
            while (right + 1 < w && labels[row + right + 1] == label) ++right;
            runs.push_back({left, right, y});
            for (int j = left; j <= right; ++j) {
                labels[row + j] = done;
                for (size_t c = 0; c < 3; ++c) sum[c] += pixels[row + j][c];
            }
            count += static_cast<size_t>(right - left + 1);
            return right;
        };
        append(static_cast<int>(start % w), static_cast<int>(start / w));
        for (size_t k = 0; k < runs.size(); ++k) {
            if (k % 256 == 0) cancellationPoint();
            const auto [left, right, y] = runs[k];
            for (int yy : {y - 1, y + 1}) {
                if (yy < 0 || yy >= h) continue;
                const size_t row = static_cast<size_t>(yy) * w;
                for (int x = std::max(0, left - 1); x <= std::min(w - 1, right + 1); ++x)
                    if (labels[row + x] == label) x = append(x, yy);
            }
        }
        Px color;
        for (size_t c = 0; c < 3; ++c) {
            const double v = sum[c] / static_cast<double>(count);
            color[c] = static_cast<float>(bytes ? std::round(v) : v);
        }
        for (const auto& run : runs)
            std::fill_n(pixels.data() + static_cast<size_t>(run.y) * w + run.left, run.right - run.left + 1, color);
    }
}

// Le lissage final utilise les quatre voisins directs. Conserver la ligne
// précédente avant de la remplacer, sans seconde copie de toute l'image.
void soften(std::span<Px> pixels, int w, int h, bool bytes)
{
    std::vector<Px> above(pixels.begin(), pixels.begin() + w);
    for (int y = 0; y < h; ++y) {
        cancellationPoint();
        auto* row = pixels.data() + static_cast<size_t>(y) * w;
        const auto* below = y + 1 < h ? row + w : row;
        Px left = row[0];
        for (int x = 0; x < w; ++x) {
            const Px current = row[x], right = row[std::min(w - 1, x + 1)];
            for (size_t c = 0; c < 3; ++c) {
                const float v = (2 * current[c] + left[c] + right[c] + above[x][c] + below[x][c]) / 6;
                row[x][c] = bytes ? std::floor(v) : v;
            }
            above[x] = left = current;
        }
    }
}
} // namespace

void cutout(std::span<Px> pixels, int width, int height, int levels, float simplicity, float fidelity, SampleType sample)
{
    if (width <= 0 || height <= 0 || pixels.size() != size_t(width) * size_t(height)) return;
    levels = std::clamp(levels, 2, 8);
    const int detail = std::isfinite(fidelity) ? static_cast<int>(std::round(std::clamp(fidelity, 1.f, 3.f))) : 2;
    const int simple = std::isfinite(simplicity) ? static_cast<int>(std::round(std::clamp(simplicity, 0.f, 10.f))) : 0;
    const bool bytes = sample == SampleType::U8;
    const int step = (256 + levels / 2) / levels;
    std::vector<uint8_t> labels(pixels.size());
    for (size_t i = 0; i < pixels.size(); ++i) {
        auto& p = pixels[i];
        for (auto& v : p) {
            v = std::isfinite(v) ? 255 * std::clamp(v, 0.f, 1.f) : 0;
            if (bytes) v = std::round(v);
        }
        const float tone = (p[0] + p[1] + p[2]) / 3;
        const int gray = static_cast<int>(bytes ? std::ceil(tone) : tone * (256.f / 255));
        labels[i] = static_cast<uint8_t>(std::min(gray / step, levels - 1));
    }
    labels = Contours(width, height, labels, simple, detail).bands(levels);
    flatColors(pixels, labels, width, height, bytes);
    soften(pixels, width, height, bytes);
    for (auto& p : pixels)
        for (auto& v : p) v /= 255;
}

} // namespace img::gallery

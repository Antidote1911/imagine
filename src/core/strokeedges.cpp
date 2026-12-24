#include "strokeedges.h"

#include "parallel.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

namespace img {

namespace {

// Position de la droite qui découpe la fraction c du carré unité, le long de la normale.
// Si elle ne coupe qu'un coin du pixel, c est l'aire d'un triangle (PhotoCraft, edge_offset).
float edgeOffset(float nx, float ny, float c)
{
    const float u = std::max(std::abs(nx), std::abs(ny)), v = std::min(std::abs(nx), std::abs(ny));
    const float a = std::min(c, 1 - c);
    const float r = 2 * a * u >= v ? (0.5f - a) * u : (u + v) * 0.5f - std::sqrt(2 * u * v * a);
    return c > 0.5f ? r : -r;
}

// Longueur du plus court chemin par les pas 1, √2 et √5 du chanfrein 5 × 5.
float chamferLength(float dx, float dy)
{
    const float a = std::max(std::abs(dx), std::abs(dy)), b = std::min(std::abs(dx), std::abs(dy));
    return 2 * b <= a ? b * 2.236068f + (a - 2 * b) : (a - b) * 2.236068f + (2 * b - a) * 1.41421356f;
}

} // namespace

StrokeEdges::StrokeEdges(std::span<const float> alpha, int w, int h) : alpha_(alpha), w_(w), h_(h)
{
    // Écarter d'emblée les formes à bord franc. Une opacité uniforme, même réduite, ne
    // doit pas être interprétée comme du lissage.
    const auto partial = [](float a) { return a > epsilon && a < 1 - epsilon; };
    std::atomic<bool> any{false};
    parallelRows(h, alpha.size(), [&](int y) {
        const auto row = alpha.subspan(static_cast<size_t>(y) * w, static_cast<size_t>(w));
        if (!any && std::any_of(row.begin(), row.end(), partial)) any = true;
    });
    if (!any) return;
    coverage_.resize(alpha.size());
    any = false;
    parallelRows(h, alpha.size(), [&](int y) {
        bool found = false;
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * w + x;
            const float a = alpha[i];
            if (!(a > epsilon)) continue;
            float peak = a;
            if (partial(a))
                for (int v = std::max(0, y - 1); v <= std::min(h - 1, y + 1); ++v)
                    for (int u = std::max(0, x - 1); u <= std::min(w - 1, x + 1); ++u)
                        peak = std::max(peak, alpha[static_cast<size_t>(v) * w + u]);
            coverage_[i] = a / peak;
            found |= partial(coverage_[i]);
        }
        if (found) any = true;
    });
    if (!any) {
        coverage_.clear();
        return;
    }

    // Sur une transition nette, le voisinage contient à la fois du vide et une couverture
    // pleine. Le gradient de Sobel pointe vers l'intérieur. Les pentes douces gardent leur alpha.
    const auto at = [&](int x, int y) { return coverage_[static_cast<size_t>(std::clamp(y, 0, h - 1)) * w + std::clamp(x, 0, w - 1)]; };
    std::vector<std::vector<Edge>> found(static_cast<size_t>(h)); // par ligne : réunis ensuite dans l'ordre des pixels
    parallelRows(h, alpha.size(), [&](int y) {
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * w + x;
            const float c = coverage_[i];
            if (!partial(c)) continue;
            bool empty = false, full = false;
            for (int v = y - 1; v <= y + 1; ++v)
                for (int u = x - 1; u <= x + 1; ++u) {
                    const float neighbour = at(u, v);
                    empty |= neighbour <= epsilon;
                    full |= neighbour >= 1 - epsilon;
                }
            if (!empty || !full) continue;
            const auto col = [&](int u) { return at(u, y - 1) + 2 * at(u, y) + at(u, y + 1); };
            const auto row = [&](int v) { return at(x - 1, v) + 2 * at(x, v) + at(x + 1, v); };
            const float gx = col(x + 1) - col(x - 1), gy = row(y + 1) - row(y - 1);
            const float len = std::hypot(gx, gy);
            const float nx = len > 1e-6f ? gx / len : 0, ny = len > 1e-6f ? gy / len : 0;
            found[static_cast<size_t>(y)].push_back({i, nx, ny, edgeOffset(nx, ny, c)});
        }
    });
    for (const auto& row : found) edges_.insert(edges_.end(), row.begin(), row.end());
    if (edges_.empty()) return;
    slot_.resize(alpha.size());
    for (size_t k = 0; k < edges_.size(); ++k) slot_[edges_[k].at] = static_cast<uint32_t>(k + 1);
    fitNormals();
}

// Ajuster la droite par les points de bord proches et de même orientation. La pente de
// Sobel seule laisse une petite ondulation régulière sur les diagonales. Conserver cette
// estimation initiale si les points ne s'alignent pas, notamment sur une courbe serrée.
void StrokeEdges::fitNormals()
{
    const auto before = edges_;
    // Vingt cases voisines au moins par bord : le seuil de parallelRows les compte
    parallelRows(static_cast<int>(edges_.size()), edges_.size() * 20, [&](int k) {
        Edge& e = edges_[static_cast<size_t>(k)];
        const int x = static_cast<int>(e.at % w_), y = static_cast<int>(e.at / w_);
        struct Point { float x, y; };
        std::array<Point, (2 * radius + 1) * (2 * radius + 1)> points;
        size_t count = 0;
        float sx = 0, sy = 0;
        for (int v = std::max(0, y - radius); v <= std::min(h_ - 1, y + radius); ++v)
            for (int u = std::max(0, x - radius); u <= std::min(w_ - 1, x + radius); ++u) {
                const int dx = u - x, dy = v - y;
                if (dx * dx + dy * dy > radius * radius) continue;
                const auto k = slot_[static_cast<size_t>(v) * w_ + u];
                if (!k) continue;
                const Edge& p = before[k - 1];
                if (p.nx * e.nx + p.ny * e.ny <= 0.9f) {
                    e.corner = true;
                    continue;
                }
                const Point point{dx - p.offset * p.nx, dy - p.offset * p.ny};
                points[count++] = point;
                sx += point.x;
                sy += point.y;
            }
        if (count < 3) return;
        const float n = static_cast<float>(count);
        float xx = 0, xy = 0, yy = 0;
        for (size_t j = 0; j < count; ++j) {
            const float u = points[j].x - sx / n, v = points[j].y - sy / n;
            xx += u * u;
            xy += u * v;
            yy += v * v;
        }
        const float half = (xx + yy) / 2, delta = std::hypot((xx - yy) / 2, xy);
        if (half + delta <= n * 0.7f * 0.7f || half - delta >= n * 0.1f * 0.1f) return;
        const float angle = 0.5f * std::atan2(2 * xy, xx - yy);
        const float nx = -std::sin(angle), ny = std::cos(angle);
        const float sign = nx * e.nx + ny * e.ny < 0 ? -1.f : 1.f;
        e = {e.at, nx * sign, ny * sign, edgeOffset(nx, ny, coverage_[e.at])};
    });
}

void StrokeEdges::refine(Field field, float width, std::span<const uint32_t> nearest, std::span<float> distance) const
{
    const bool inner = field == Field::Inside;
    if (nearest.empty() || !(inner ? hasPartial() : hasSharp())) return;
    // Au-delà de la bande, même l'écart maximal du chanfrein (2,7 %) ne peut modifier la peinture.
    const float limit = width * 1.03f + 3;
    constexpr size_t chunk = 8192;
    parallelFor((distance.size() + chunk - 1) / chunk, [&](size_t block) {
        const size_t end = std::min(distance.size(), (block + 1) * chunk);
        for (size_t i = block * chunk; i < end; ++i) {
            if (distance[i] <= 0 || distance[i] > limit || (inner && coverage_[i] < 1 - epsilon)) continue;
            const size_t q = nearest[i];
            const int x = static_cast<int>(i % w_), y = static_cast<int>(i / w_);
            const int qx = static_cast<int>(q % w_), qy = static_cast<int>(q / w_);
            float best = limit;
            bool corrected = false;
            for (int v = std::max(0, qy - 2); v <= std::min(h_ - 1, qy + 2); ++v)
                for (int u = std::max(0, qx - 2); u <= std::min(w_ - 1, qx + 2); ++u) {
                    const size_t j = static_cast<size_t>(v) * w_ + u;
                    const float a = alpha_[j], c = coverage_[j];
                    if (inner ? c >= 1 - epsilon : !(a > epsilon)) continue;
                    const float dx = static_cast<float>(x - u), dy = static_cast<float>(y - v);
                    const Edge* e = edge(j);
                    if (inner ? !(a > epsilon) : !e) {
                        const float step = field == Field::OutsideExact ? std::hypot(dx, dy) : chamferLength(dx, dy);
                        best = std::min(best, step - (inner ? 0.5f : std::min(a, 1.f) - 0.5f));
                        continue;
                    }
                    // Distance au segment centré sur le pied de la normale. Au coin, ou du
                    // mauvais côté du bord, mesurer la couverture dans la direction du pixel.
                    corrected = true;
                    const float side = inner ? 1.f : -1.f;
                    const float across = e && !e->corner ? side * (e->offset + dx * e->nx + dy * e->ny) : 0;
                    float d;
                    if (across > 0) {
                        const float along = std::abs(dy * e->nx - dx * e->ny);
                        d = std::hypot(across, std::max(0.f, along - 0.75f));
                    } else {
                        const float len = std::hypot(dx, dy);
                        d = len + side * edgeOffset(dx / len, dy / len, c);
                    }
                    if (!inner) d += 1 - std::min(a / c, 1.f);
                    best = std::min(best, d);
                }
            if (corrected) distance[i] = best;
        }
    });
}

} // namespace img

#include "brushcursor.h"

#include "brush.h"
#include "pyramid.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace img {

bool darkBrushCursor(const Pyramid& view, int x, int y, double zoom, double checkerGray)
{
    // PhotoCraft : gris 102 -> blanc, gris 103 -> noir. Le voisinage fait au plus
    // 65 × 65 pixels du document et rétrécit quand on grossit l'image.
    constexpr double threshold = 102.1;
    const int reach = zoom > 1 ? static_cast<int>(std::ceil(32 / zoom)) : 32;
    const int side = 2 * reach + 1;
    const Rect canvas = view.extent(0);
    if (x < -reach || y < -reach || x >= canvas.w + reach || y >= canvas.h + reach) return false;
    const Rect sample = Rect{x - reach, y - reach, side, side}.intersected(canvas);
    // Ce qui dépasse du document compte comme le fond sombre de la fenêtre.
    int total = side * side, light = 0;
    const int shown = view.levelFor(zoom);
    for (int ty = sample.y / kTile; ty * kTile < sample.bottom(); ++ty) {
        for (int tx = sample.x / kTile; tx * kTile < sample.right(); ++tx) {
            const int ox = tx * kTile, oy = ty * kTile;
            const Rect part = sample.intersected({ox, oy, kTile, kTile});
            // Au zoom arrière, la tuile d'origine a pu sortir du cache. Son
            // emplacement dans la réduction affichée donne alors le contraste.
            int level = 0;
            const auto* slot = view.slot(0, tx, ty);
            // Un écran dense montre un cran moins réduit
            for (int l = shown; !slot && l > 0; --l) {
                level = l;
                slot = view.slot(level, tx >> level, ty >> level);
            }
            if (!slot) {
                // Tuile hors de la vue : ne pas lancer de fusion au mouvement du pointeur.
                total -= part.w * part.h;
            } else if (!slot->tile) {
                if (checkerGray >= threshold) light += part.w * part.h;
            } else {
                for (int row = part.y; row < part.bottom(); ++row) {
                    for (int col = part.x; col < part.right(); ++col) {
                        const uint8_t* p = slot->tile->at((col >> level) % kTile, (row >> level) % kTile);
                        // RVBA prémultiplié après affichage des couches et conversion écran.
                        const double gray = 0.299 * p[0] + 0.587 * p[1] + 0.114 * p[2] + checkerGray * (255 - p[3]) / 255;
                        if (gray >= threshold) ++light;
                    }
                }
            }
        }
    }
    return light * 2 > total;
}

namespace {

using Ring = std::vector<Point2>;

// Chaque intersection au seuil est partagée par deux cases. L'indice de l'arête
// de la grille les relie exactement, sans comparer des coordonnées flottantes.
struct Crossing {
    Point2 point;
    int first = -1, second = -1;
    void link(int other) { (first < 0 ? first : second) = other; }
};

std::vector<Ring> trace(const BrushTip& tip, double scale, float level)
{
    // Une ligne et une colonne transparentes de chaque côté ferment les bords peints.
    const int w = static_cast<int>(std::ceil(tip.width * scale)) + 2;
    const int h = static_cast<int>(std::ceil(tip.height * scale)) + 2;
    std::vector<float> coverage(static_cast<size_t>(w * h));
    for (int y = 1; y < h - 1; ++y)
        for (int x = 1; x < w - 1; ++x)
            coverage[static_cast<size_t>(y * w + x)] = tip.at(static_cast<float>((x - 0.5) / scale), static_cast<float>((y - 0.5) / scale));
    std::vector<int> edges(static_cast<size_t>(2 * w * h), -1);
    std::vector<Crossing> nodes;
    const auto crossing = [&](int base, bool vertical) {
        int& id = edges[static_cast<size_t>(2 * base + vertical)];
        if (id >= 0) return id;
        const float a = coverage[static_cast<size_t>(base)], b = coverage[static_cast<size_t>(base + (vertical ? w : 1))];
        const double t = (level - a) / (b - a);
        id = static_cast<int>(nodes.size());
        nodes.push_back({{base % w + (vertical ? 0 : t), base / w + (vertical ? t : 0)}});
        return id;
    };
    const auto connect = [&](int a, int b) {
        nodes[static_cast<size_t>(a)].link(b);
        nodes[static_cast<size_t>(b)].link(a);
    };
    for (int y = 0; y + 1 < h; ++y) {
        for (int x = 0; x + 1 < w; ++x) {
            const int i = y * w + x;
            const float* p = coverage.data() + i;
            const bool a = p[0] >= level, b = p[1] >= level, c = p[w + 1] >= level, d = p[w] >= level;
            int cut[4], n = 0;
            if (a != b) cut[n++] = crossing(i, false);
            if (b != c) cut[n++] = crossing(i + 1, true);
            if (d != c) cut[n++] = crossing(i + w, false);
            if (a != d) cut[n++] = crossing(i, true);
            if (n == 2) connect(cut[0], cut[1]);
            if (n == 4) {
                // Deux diagonales possibles : la valeur au centre départage les deux.
                if (a == (p[0] + p[1] + p[w] + p[w + 1] >= 4 * level)) std::swap(cut[1], cut[3]);
                connect(cut[0], cut[1]);
                connect(cut[2], cut[3]);
            }
        }
    }
    std::vector<Ring> rings;
    for (size_t start = 0; start < nodes.size(); ++start) {
        if (nodes[start].first < 0) continue;
        Ring ring;
        int previous = -1, current = static_cast<int>(start);
        while (current >= 0) {
            Crossing& node = nodes[static_cast<size_t>(current)];
            if (node.first < 0) break;
            ring.push_back(node.point);
            const int next = node.first == previous ? node.second : node.first;
            node.first = -1;
            previous = current;
            current = next;
        }
        if (ring.size() >= 3) rings.push_back(std::move(ring));
    }
    return rings;
}

double area(const Ring& r)
{
    double sum = 0;
    Point2 prev = r.back();
    for (const auto& p : r) {
        sum += prev.first * p.second - prev.second * p.first;
        prev = p;
    }
    return std::abs(sum) / 2;
}

} // namespace

std::vector<Ring> sampledTipOutline(const BrushTip& tip, bool full)
{
    if (tip.width <= 0 || tip.height <= 0 || tip.data.size() != static_cast<size_t>(tip.width) * tip.height) return {};
    const double size = std::max(tip.width, tip.height);
    const double scale = size <= 160 ? 2 : 160 / size;
    auto rings = trace(tip, scale, full ? 1.0f / 255 : 0.5f);
    std::erase_if(rings, [&](const Ring& r) { return area(r) < 0.9 * scale * scale; });
    std::stable_sort(rings.begin(), rings.end(), [](const Ring& a, const Ring& b) { return area(a) > area(b); });
    // Simplifier les boucles fermées, en gardant les plus grandes en priorité.
    constexpr size_t budget = 512;
    for (Ring& ring : rings) ring.push_back(ring.front());
    std::vector<Ring> result;
    for (double tolerance = 0.5;; tolerance *= 1.5) {
        std::vector<Ring> candidate;
        size_t used = 0;
        bool overflow = false;
        for (const Ring& ring : rings) {
            Ring reduced = ring.size() <= 5 ? ring : simplifyPolyline(ring, tolerance);
            reduced.pop_back();
            if (reduced.size() < 3) continue;
            if (used + reduced.size() > budget) {
                overflow = true;
                continue;
            }
            used += reduced.size();
            candidate.push_back(std::move(reduced));
        }
        // Si tous les grains disparaissent au même seuil, garder les plus grands
        // du passage précédent plutôt que de perdre la silhouette entière.
        if (!candidate.empty()) result = std::move(candidate);
        if (!overflow || tolerance >= 8) break;
    }
    // Même centre de pixel et même diamètre de référence que BrushStroke::dab.
    for (Ring& ring : result)
        for (auto& [x, y] : ring) {
            x = ((x - 0.5) / scale - tip.width / 2.0) * 2 / size;
            y = ((y - 0.5) / scale - tip.height / 2.0) * 2 / size;
        }
    return result;
}

SampledTipPlace sampledTipPlace(const BrushSettings& b, SampleType sample)
{
    SampledTipPlace place{b.size};
    if (!b.tip || !b.tip->valid() || !(b.size > 0) || b.dualBrush.enabled || b.angle != 0 || (b.viewAngle != 0 && tipFollowsScreen(b)) || b.roundness < 1 || b.flipX || b.flipY ||
        !measuredSampledTip(b, sample) || !b.tip->mips()->binary)
        return place;
    const int side = std::max(b.tip->width, b.tip->height);
    if (side > 1 && b.size < static_cast<float>(side)) place.size = wholeTipSize(b.size);
    const auto shift = [side](int n) { return n % 2 == 0 ? -1.0 / side : 0.0; };
    place.dx = shift(b.tip->width);
    place.dy = shift(b.tip->height);
    return place;
}

double brushRingRadius(double size, double hardness, bool upright)
{
    const double r = size / 2, h = std::clamp(hardness, 0.0, 1.0);
    if (!upright) {
        const TipProfile tip(1, static_cast<float>(h));
        return r * (tip.core + tip.shoulder * std::sqrt(64 * (1 - std::pow(0.5, 1.0 / 64))));
    }
    // Largeurs de Photoshop, trait compris. Bout doux : la plus grande de deux droites, l'une pour les petites pointes,
    // l'autre pour les grandes. Bout net : une part de plus de 40 à 2 000 pixels, selon le logarithme de la taille
    // (PhotoCraft #25431)
    const double large = std::clamp(std::log(std::max(size, 40.0) / 40) / std::log(50.0), 0.0, 1.0);
    const double soft = std::max(0.68 * r, 0.7825 * r - 1.5), hard = r * (0.98 + 0.018 * large);
    return soft + (hard - soft) * h;
}

double brushFullRingRadius(double size, double hardness, bool upright)
{
    const double r = size / 2, h = std::clamp(hardness, 0.0, 1.0);
    if (!upright) return r;
    // Bout doux : 20 px -> 33, 40 -> 65, 1 000 -> 1 649 de large, trait compris ; il peut couper la queue pâle du tampon
    const double soft = std::max(1.5 * r, 1.65 * r - 2);
    return std::max(soft + (r - soft) * h, brushRingRadius(size, hardness, true));
}

double brushOutlineWidth(int weight)
{
    static constexpr double widths[4] = {1, 2, 2.5, 3};
    return widths[std::clamp(weight, 0, 3)];
}

namespace {
// Le contour des pixels remplis d'une zone de w × h, dont le coin est en (x0, y0) : un point par virage. Là où deux pixels ne se
// touchent que par un coin, chaque anneau tourne pour rester sur le sien (PhotoCraft, pixel_rings)
std::vector<std::vector<std::array<int, 2>>> pixelRings(const std::vector<uint8_t>& on, int w, int h, int x0, int y0)
{
    constexpr size_t kMaxCorners = 1 << 14;
    static constexpr int dirs[4][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}}; // est, sud, ouest, nord
    const auto filled = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && on[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)]; };
    const auto corner = [&](int x, int y) { return static_cast<size_t>(y) * static_cast<size_t>(w + 1) + static_cast<size_t>(x); };
    std::vector<uint8_t> ways(corner(w, h) + 1); // les côtés qui partent de chaque coin
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            if (!filled(x, y)) continue;
            if (!filled(x, y - 1)) ways[corner(x, y)] |= 1;
            if (!filled(x + 1, y)) ways[corner(x + 1, y)] |= 2;
            if (!filled(x, y + 1)) ways[corner(x + 1, y + 1)] |= 4;
            if (!filled(x - 1, y)) ways[corner(x, y + 1)] |= 8;
        }
    std::vector<std::vector<std::array<int, 2>>> rings;
    size_t corners = 0;
    for (int sy = 0; sy <= h; ++sy)
        for (int sx = 0; sx <= w; ++sx)
            while (const unsigned left = ways[corner(sx, sy)]) {
                const int first = std::countr_zero(left);
                int x = sx, y = sy, k = first;
                std::vector<std::array<int, 2>> ring;
                do {
                    ways[corner(x, y)] &= static_cast<uint8_t>(~(1u << k));
                    x += dirs[k][0], y += dirs[k][1];
                    unsigned here = ways[corner(x, y)];
                    if (x == sx && y == sy) here |= 1u << first;
                    const int next = std::popcount(here) == 1 ? std::countr_zero(here) : (k + 1) % 4;
                    if (!(here >> next & 1)) return {};
                    if (next != k) ring.push_back({x0 + x, y0 + y});
                    k = next;
                } while (x != sx || y != sy || k != first);
                corners += ring.size();
                if (corners > kMaxCorners) return {};
                rings.push_back(std::move(ring));
            }
    return rings;
}
} // namespace

std::vector<std::vector<std::array<int, 2>>> pencilOutline(const BrushSettings& b, const std::shared_ptr<const DocumentColor>& color)
{
    if (!(b.size > 0) || b.size > 500) return {}; // au-delà, l'anneau lisse est à moins d'un pixel des marches
    BrushSettings s;
    s.size = b.size;
    s.hardness = b.hardness;
    s.tip = b.tip;
    s.angle = b.angle;
    s.roundness = b.roundness;
    s.flipX = b.flipX;
    s.flipY = b.flipY;
    s.aliased = true;
    s.pressureSize = false;
    Plane plane;
    if (color) plane.pixels.setColor(color);
    const int reach = static_cast<int>(std::ceil(b.size * (b.tip ? 0.75f : 0.5f))) + 3;
    const Rect all{-reach, -reach, 2 * reach, 2 * reach};
    BrushStroke stroke(plane, s, Rgba8{0, 0, 0, 255}, false, all);
    const Rect area = stroke.begin(0, 0, 1).united(stroke.finish()).intersected(all);
    if (area.empty()) return {};
    std::vector<uint8_t> on(static_cast<size_t>(area.w) * static_cast<size_t>(area.h));
    for (int y = 0; y < area.h; ++y)
        for (int x = 0; x < area.w; ++x) on[static_cast<size_t>(y) * static_cast<size_t>(area.w) + static_cast<size_t>(x)] = plane.pixels.pixel(area.x + x - plane.x, area.y + y - plane.y).a > 0;
    return pixelRings(on, area.w, area.h, area.x, area.y);
}

BrushPointer brushPointer(const BrushPointerState& s)
{
    if (s.stroking && s.noCursorWhilePainting && !s.onlyCrosshairWhilePainting && !s.capsLock) return BrushPointer::Hidden;
    const bool swap = s.capsLock && !s.block && !(s.aliased && s.cursor == PaintingCursor::Precise);
    PaintingCursor cursor = s.cursor;
    if (swap) {
        if (cursor != PaintingCursor::Precise) return BrushPointer::Precise;
        cursor = PaintingCursor::NormalTip;
    }
    if (cursor == PaintingCursor::Precise) return BrushPointer::Precise;
    if (cursor == PaintingCursor::Standard) return BrushPointer::Icon;
    if (s.stroking && s.onlyCrosshairWhilePainting) return BrushPointer::Precise;
    if (s.block && s.centre) return BrushPointer::Cross;
    return cursor == PaintingCursor::FullSizeTip ? BrushPointer::FullRing : BrushPointer::NormalRing;
}

} // namespace img

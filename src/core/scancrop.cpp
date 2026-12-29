// Portage de PhotoCraft (crates/algo/src/scancrop.rs, crates/engine-core/src/cmd/photo_cmds.rs).
#include "scancrop.h"

#include "document.h"
#include "perspective.h"
#include "pixelsource.h"
#include "transform.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <numbers>
#include <optional>
#include <span>
#include <unordered_set>

namespace img {

namespace {

using P = std::array<double, 2>;

float otsu(const std::vector<float>& v)
{
    constexpr int B = 256;
    std::array<double, B> hist{};
    for (float x : v) hist[static_cast<size_t>(std::min(1.f, std::max(0.f, x)) * (B - 1))] += 1;
    double total = 0, sum = 0;
    for (int i = 0; i < B; ++i) total += hist[static_cast<size_t>(i)], sum += i * hist[static_cast<size_t>(i)];
    double wb = 0, sb = 0, best = 0;
    int thr = 0;
    for (int i = 0; i < B; ++i) {
        const double h = hist[static_cast<size_t>(i)];
        wb += h;
        if (wb == 0) continue;
        const double wf = total - wb;
        if (wf == 0) break;
        sb += i * h;
        const double mb = sb / wb, mf = (sum - sb) / wf;
        const double between = wb * wf * (mb - mf) * (mb - mf);
        if (between > best) best = between, thr = i;
    }
    return (static_cast<float>(thr) + 0.5f) / (B - 1);
}

// outside : ce qu'il y a au-delà du scan
std::vector<uint8_t> morph(int w, int h, const std::vector<uint8_t>& m, int r, bool dilate, bool outside)
{
    const auto pass = [&](const std::vector<uint8_t>& src, bool horizontal) {
        std::vector<uint8_t> out(static_cast<size_t>(w) * static_cast<size_t>(h), 0);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                bool acc = !dilate;
                for (int d = -r; d <= r; ++d) {
                    const int xx = horizontal ? x + d : x, yy = horizontal ? y : y + d;
                    const bool v = xx < 0 || yy < 0 || xx >= w || yy >= h ? outside : src[static_cast<size_t>(yy) * static_cast<size_t>(w) + static_cast<size_t>(xx)] != 0;
                    if (dilate) acc = acc || v;
                    else acc = acc && v;
                }
                out[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] = acc;
            }
        return out;
    };
    return pass(pass(m, true), false);
}

std::vector<P> convexHull(std::vector<P> pts)
{
    std::sort(pts.begin(), pts.end());
    pts.erase(std::unique(pts.begin(), pts.end()), pts.end());
    if (pts.size() < 3) return pts;
    const auto cross = [](P o, P a, P b) { return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0]); };
    std::vector<P> lower, upper;
    for (const P& p : pts) {
        while (lower.size() >= 2 && cross(lower[lower.size() - 2], lower.back(), p) <= 0) lower.pop_back();
        lower.push_back(p);
    }
    for (auto it = pts.rbegin(); it != pts.rend(); ++it) {
        while (upper.size() >= 2 && cross(upper[upper.size() - 2], upper.back(), *it) <= 0) upper.pop_back();
        upper.push_back(*it);
    }
    lower.pop_back();
    upper.pop_back();
    lower.insert(lower.end(), upper.begin(), upper.end());
    return lower;
}

// Rectangle d'aire minimale autour d'une enveloppe convexe : centre, largeur, hauteur, angle (degrés)
std::tuple<P, double, double, double> minRect(const std::vector<P>& hull)
{
    double bestArea = std::numeric_limits<double>::max(), bw = 0, bh = 0, bang = 0;
    P bc{0, 0};
    const size_t n = hull.size();
    for (size_t i = 0; i < n; ++i) {
        const P a = hull[i], b = hull[(i + 1) % n];
        const double th = std::atan2(b[1] - a[1], b[0] - a[0]);
        const double s = std::sin(th), c = std::cos(th);
        double x0 = std::numeric_limits<double>::max(), y0 = x0, x1 = std::numeric_limits<double>::lowest(), y1 = x1;
        for (const P& p : hull) {
            const double u = c * p[0] + s * p[1], v = -s * p[0] + c * p[1];
            x0 = std::min(x0, u), x1 = std::max(x1, u), y0 = std::min(y0, v), y1 = std::max(y1, v);
        }
        const double area = (x1 - x0) * (y1 - y0);
        if (area < bestArea) {
            const double cu = (x0 + x1) / 2, cv = (y0 + y1) / 2;
            bestArea = area, bc = {c * cu - s * cv, s * cu + c * cv}, bw = x1 - x0, bh = y1 - y0, bang = th * 180 / std::numbers::pi;
        }
    }
    while (bang > 45) bang -= 90, std::swap(bw, bh);
    while (bang < -45) bang += 90, std::swap(bw, bh);
    return {bc, bw, bh, bang};
}

} // namespace

std::array<std::array<double, 2>, 4> FoundPhoto::corners() const
{
    const double a = angle * std::numbers::pi / 180, s = std::sin(a), c = std::cos(a);
    const double hw = width / 2, hh = height / 2;
    std::array<std::array<double, 2>, 4> out;
    const std::array<std::pair<double, double>, 4> local{{{-hw, -hh}, {hw, -hh}, {hw, hh}, {-hw, hh}}};
    for (size_t i = 0; i < 4; ++i) {
        const auto [x, y] = local[i];
        out[i] = {center[0] + c * x - s * y, center[1] + s * x + c * y};
    }
    return out;
}

namespace {

using Rgb = std::array<float, 3>;
using Rgba = std::array<float, 4>;

Rgb median(const std::vector<Rgb>& edge)
{
    Rgb bg{};
    std::vector<float> channel(edge.size());
    const auto mid = channel.begin() + static_cast<std::ptrdiff_t>(edge.size() / 2);
    for (size_t c = 0; c < 3; ++c) {
        std::transform(edge.begin(), edge.end(), channel.begin(), [c](const Rgb& p) { return p[c]; });
        std::nth_element(channel.begin(), mid, channel.end());
        bg[c] = *mid;
    }
    return bg;
}

// Les pixels du scan qui montrent une photo, un bit chacun
struct Shown {
    size_t w, h;
    std::vector<bool> on;
    bool operator()(size_t x, size_t y) const { return on[y * w + x]; }
};

// Les couleurs du scan près de ses bords, seules à être relues au hasard
struct Rim {
    size_t w, h, deep;
    std::vector<Rgb> sides, ends;
    Rim(size_t width, size_t height, size_t d) : w(width), h(height), deep(d), sides(h * 2 * std::min(d, w)), ends(w * 2 * std::min(d, h)) {}
    void keep(size_t y, const Rgba* row)
    {
        const size_t dx = std::min(deep, w), dy = std::min(deep, h);
        const auto rgb = [&](size_t x) { return Rgb{row[x][0], row[x][1], row[x][2]}; };
        for (size_t i = 0; i < dx; ++i) sides[y * 2 * dx + i] = rgb(i), sides[y * 2 * dx + dx + i] = rgb(w - dx + i);
        if (y < dy)
            for (size_t x = 0; x < w; ++x) ends[y * w + x] = rgb(x);
        if (y >= h - dy)
            for (size_t x = 0; x < w; ++x) ends[(dy + y - (h - dy)) * w + x] = rgb(x);
    }
    const Rgb& operator()(size_t x, size_t y) const
    {
        const size_t dx = std::min(deep, w), dy = std::min(deep, h);
        if (x < dx) return sides[y * 2 * dx + x];
        if (x >= w - dx) return sides[y * 2 * dx + dx + x - (w - dx)];
        return y < dy ? ends[y * w + x] : ends[(dy + y - (h - dy)) * w + x];
    }
};

// f(x, y) pour un pixel et ses huit voisins ; s'arrête dès que f répond faux
template <class F> bool around(size_t x, size_t y, size_t w, size_t h, F&& f)
{
    for (size_t v = y > 0 ? y - 1 : 0; v < std::min(y + 2, h); ++v)
        for (size_t u = x > 0 ? x - 1 : 0; u < std::min(x + 2, w); ++u)
            if (!f(u, v)) return false;
    return true;
}

// Les centres des pixels du bord d'une photo (PhotoCraft #29943). cells : les pixels de la copie de travail qui la montrent,
// de k × k px. Ceux qu'elle couvre à peine n'y sont pas : on cherche aussi à côté, mais seulement ce qui tient à la photo sans
// être un trait mince, le reste étant de la poussière.
std::vector<P> edgePixels(const std::vector<uint8_t>& cells, size_t sw, size_t k, const Shown& photo)
{
    const size_t w = photo.w, h = photo.h, sh = (h + k - 1) / k;
    std::vector<std::pair<size_t, size_t>> edge, points;
    for (size_t y = 0; y < sh; ++y)
        for (size_t x = 0; x < sw; ++x) {
            int n = 0;
            if (cells[y * sw + x]) around(x, y, sw, sh, [&](size_t u, size_t v) { return n += cells[v * sw + u], true; });
            if (cells[y * sw + x] && n < 9) edge.emplace_back(x, y); // au bord du scan, il y en a moins de neuf autour
        }
    // Le bruit donne un pixel seul çà et là, ou quelques-uns voisins ; une impression en points en a tout un champ, au moins
    // 13 dans un rayon de 12 px.
    const auto single = [&](size_t x, size_t y) {
        int n = 0;
        return photo(x, y) && around(x, y, w, h, [&](size_t u, size_t v) { return n += photo(u, v), n <= 2; });
    };
    const auto printed = [&](size_t x, size_t y) {
        int n = 0;
        for (size_t v = y > 12 ? y - 12 : 0; v < std::min(y + 13, h); ++v)
            for (size_t u = x > 12 ? x - 12 : 0; u < std::min(x + 13, w); ++u)
                if (single(u, v) && ++n == 13) return true;
        return false;
    };
    const auto collect = [&](const auto& taken) {
        for (const auto& [cx, cy] : edge)
            for (size_t y = cy * k; y < std::min(cy * k + k, h); ++y)
                for (size_t x = cx * k; x < std::min(cx * k + k, w); ++x)
                    if (photo(x, y) && taken(x, y)) points.emplace_back(x, y);
    };
    collect([&](size_t x, size_t y) { return !single(x, y) || printed(x, y); });
    if (points.empty()) collect([](size_t, size_t) { return true; });
    std::vector<uint8_t> beside(cells.size(), 0);
    for (const auto& [cx, cy] : edge) around(cx, cy, sw, sh, [&](size_t u, size_t v) { return beside[v * sw + u] = !cells[v * sw + u], true; });
    const auto solid = [&](size_t x, size_t y) { return around(x, y, w, h, photo); };
    std::unordered_set<size_t> seen;
    for (size_t next = 0; next < points.size(); ++next) {
        const auto [px, py] = points[next];
        around(px, py, w, h, [&](size_t x, size_t y) {
            if (beside[y / k * sw + x / k] && photo(x, y) && !seen.contains(y * w + x) &&
                !around(x, y, w, h, [&](size_t u, size_t v) { return !solid(u, v); })) {
                seen.insert(y * w + x);
                points.emplace_back(x, y);
            }
            return true;
        });
    }
    std::vector<P> out;
    out.reserve(points.size());
    for (const auto& [x, y] : points) out.push_back({static_cast<double>(x) + 0.5, static_cast<double>(y) + 0.5});
    return out;
}

// Combien de pixels sont ôtés aux bords gauche, droit, haut et bas du scan, pour chaque pixel de ce bord : une ligne sombre,
// comme l'ombre du couvercle, qui ne va pas plus loin que r + 2 pixels de la copie de travail (dark, de k px chacun).
// Une bande sombre de la photo contre une claire peut avoir le même aspect. La ligne, elle, se poursuit sans photo juste
// derrière et n'est pas prise entre les deux bouts d'un cadre, ou bien elle suit presque tout le bord. Elle est ôtée tant que
// des pixels clairs la séparent d'une photo ; là où une photo l'atteint, sa couleur dit si on la voit encore ou si la photo
// la cache et va jusqu'au bord.
std::array<std::vector<size_t>, 4> edgeLines(const std::vector<uint8_t>& dark, size_t k, size_t r, const Rim& colour, const Shown& photo)
{
    const size_t w = photo.w, h = photo.h, sw = (w + k - 1) / k, sh = (h + k - 1) / k, most = r + 2;
    const auto side = [&](bool across, bool far) -> std::vector<size_t> {
        const size_t length = across ? w : h, depth = across ? h : w;
        // Le pixel à « along » le long du bord et à « deep » de lui, sur un scan de cette profondeur
        const auto place = [&](size_t along, size_t deep, size_t whole) {
            const size_t d = far ? whole - 1 - deep : deep;
            return across ? std::pair{along, d} : std::pair{d, along};
        };
        const auto photoAt = [&](size_t along, size_t deep) {
            const auto [x, y] = place(along, deep, depth);
            return photo(x, y);
        };
        const size_t cells = across ? sw : sh, deepCells = across ? sh : sw;
        const auto darkAt = [&](size_t along, size_t deep) {
            const auto [x, y] = place(along, deep, deepCells);
            return dark[y * sw + x] != 0;
        };
        // Pour chaque pixel de la copie de travail, la première suite sombre vers l'intérieur : où elle finit, si aucune photo
        // n'est juste derrière, et si rien ne la suit qu'une ombre au bord opposé. Les plus longues sont une photo, ou la
        // ligne du bord voisin quand elles vont d'un bout à l'autre.
        struct Run {
            size_t end;
            bool free, clear;
        };
        std::vector<std::optional<Run>> runs(cells);
        std::vector<size_t> longer, all, free;
        std::vector<uint8_t> isPhoto(cells, 0);
        for (size_t cell = 0; cell < cells; ++cell) {
            const size_t from = cell * k, to = std::min(from + k, length);
            const auto lineAt = [&](size_t deep) {
                size_t n = 0;
                for (size_t along = from; along < to; ++along) n += photoAt(along, deep);
                return n * 2 >= to - from;
            };
            size_t start = 0;
            const size_t limit = std::min(most * k, depth);
            while (start < limit && !lineAt(start)) ++start;
            if (start == limit) continue;
            size_t end = start;
            while (end < depth && lineAt(end)) ++end;
            // Le premier pixel de la copie de travail qui n'a rien de la suite. Ils se comptent depuis la gauche et le haut :
            // le dernier peut être plus étroit.
            const size_t behind = far ? deepCells - (depth - end) / k : (end + k - 1) / k;
            const auto nothing = [&](size_t until) {
                for (size_t deep = behind; deep < std::min(until, deepCells); ++deep)
                    if (darkAt(cell, deep)) return false;
                return true;
            };
            if (end > most * k) longer.push_back(cell), isPhoto[cell] = end + most * k < depth;
            else {
                runs[cell] = Run{end, nothing(behind + 2 * r + 1), nothing(deepCells > 3 * r ? deepCells - 3 * r : 0)};
                all.push_back(cell);
                if (runs[cell]->free) free.push_back(cell);
            }
        }
        const auto widest = [&](std::span<const size_t> part) {
            size_t most_ = 0;
            for (size_t cell : part) most_ = std::max(most_, runs[cell]->end);
            return most_;
        };
        // Les suites de pixels séparés d'au plus « gap »
        const auto parts = [](const std::vector<size_t>& list, size_t gap) {
            std::vector<std::span<const size_t>> out;
            for (size_t i = 0, from = 0; i < list.size(); ++i)
                if (i + 1 == list.size() || list[i + 1] - list[i] > gap) out.emplace_back(list.data() + from, i + 1 - from), from = i + 1;
            return out;
        };
        size_t width = all.size() * 10 >= cells * 9 ? widest(all) : 0;
        for (const auto part : parts(free, most)) {
            const size_t first = part.front(), last = part.back();
            const auto among = [&](size_t from, size_t to) {
                for (size_t cell = from; cell < to; ++cell)
                    if (isPhoto[cell]) return true;
                return false;
            };
            const bool framed = among(first > most ? first - most : 0, first) && among(last + 1, std::min(cells, last + 1 + most));
            size_t clear = 0, narrowest = std::numeric_limits<size_t>::max();
            for (size_t cell : part) clear += runs[cell]->clear, narrowest = std::min(narrowest, runs[cell]->end);
            // Le coin d'une photo tournée n'a rien derrière lui non plus, mais sur quelques pixels, ou en s'élargissant
            const bool even = widest(part) - narrowest <= k;
            if (part.size() >= (even ? most : 3 * most) && (!framed || clear > 2)) width = std::max(width, widest(part));
        }
        std::vector<size_t> cut(length, 0);
        if (width == 0) return cut;
        // Elle n'est pas partout aussi large.
        const size_t zone = std::min(width + k, depth);
        for (size_t along = 0; along < length; ++along)
            for (size_t deep = zone; deep-- > 0;)
                if (!photoAt(along, deep)) {
                    cut[along] = deep;
                    break;
                }
        const auto colourAt = [&](size_t along, size_t deep) {
            const auto [x, y] = place(along, deep, depth);
            return colour(x, y);
        };
        const auto mean = [&](std::span<const size_t> list, size_t from, size_t to) {
            Rgb sum{};
            float n = 0;
            for (size_t cell : list)
                for (size_t along = cell * k; along < std::min(cell * k + k, length); ++along)
                    for (size_t deep = from; deep < to; ++deep) {
                        const Rgb v = colourAt(along, deep);
                        for (size_t c = 0; c < 3; ++c) sum[c] += v[c];
                        ++n;
                    }
            for (float& v : sum) v /= std::max(n, 1.f);
            return sum;
        };
        const auto apart = [](const Rgb& a, const Rgb& b) {
            float sum = 0;
            for (size_t c = 0; c < 3; ++c) sum += (a[c] - b[c]) * (a[c] - b[c]);
            return sum;
        };
        const Rgb line = mean(free.empty() ? all : free, 0, std::min(width, k));
        for (const auto reached : parts(longer, 1)) {
            const Rgb inside = mean(reached, zone, std::min(zone + k, depth));
            // Son rang extérieur peut être dans le pixel voisin de la copie de travail, surtout fait de fond.
            const size_t first = reached.front(), last = reached.back();
            for (size_t along = (first > 0 ? first - 1 : 0) * k; along < std::min((last + 2) * k, length); ++along) {
                size_t n = 0;
                while (n < width && (!photoAt(along, n) || apart(colourAt(along, n), line) < apart(colourAt(along, n), inside))) ++n;
                cut[along] = std::max(cut[along], n);
            }
        }
        return cut;
    };
    return {side(false, false), side(false, true), side(true, false), side(true, true)};
}

std::vector<FoundPhoto> findPhotosByRow(int w, int h, const std::function<const Rgba*(int)>& readRow)
{
    if (w < 8 || h < 8) return {};
    // Réduction en lisant une seule ligne du scan à la fois, puis calcul sur 800 px au plus.
    const int k = std::max(1, (std::max(w, h) + 799) / 800);
    const int sw = (w + k - 1) / k, sh = (h + k - 1) / k;
    const size_t sn = static_cast<size_t>(sw) * static_cast<size_t>(sh);
    std::vector<Rgb> small(sn, {0, 0, 0});
    std::vector<uint32_t> cnt(sn, 0);
    for (int y = 0; y < h; ++y) {
        const Rgba* row = readRow(y);
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y / k) * static_cast<size_t>(sw) + static_cast<size_t>(x / k);
            for (size_t c = 0; c < 3; ++c) small[i][c] += row[x][c];
            ++cnt[i];
        }
    }
    for (size_t i = 0; i < sn; ++i)
        for (float& v : small[i]) v /= static_cast<float>(std::max<uint32_t>(cnt[i], 1));
    // Fond : médiane du bord, couche par couche
    std::vector<Rgb> border;
    for (int x = 0; x < sw; ++x) border.push_back(small[static_cast<size_t>(x)]), border.push_back(small[static_cast<size_t>(sh - 1) * static_cast<size_t>(sw) + static_cast<size_t>(x)]);
    for (int y = 0; y < sh; ++y)
        border.push_back(small[static_cast<size_t>(y) * static_cast<size_t>(sw)]), border.push_back(small[static_cast<size_t>(y) * static_cast<size_t>(sw) + static_cast<size_t>(sw - 1)]);
    const auto bg = median(border);
    const auto distance = [&bg](const auto& p) {
        return std::sqrt(((p[0] - bg[0]) * (p[0] - bg[0]) + (p[1] - bg[1]) * (p[1] - bg[1]) + (p[2] - bg[2]) * (p[2] - bg[2])) / 3.f);
    };
    std::vector<float> dist(sn);
    std::vector<uint8_t> dark(sn);
    float thr = 0;
    const auto threshold = [&] {
        std::transform(small.begin(), small.end(), dist.begin(), distance);
        thr = std::max(otsu(dist), 0.04f);
        for (size_t i = 0; i < sn; ++i) dark[i] = dist[i] > thr;
    };
    threshold();
    const int r = std::max(1, std::max(sw, sh) / 200);
    // La fermeture joindrait l'ombre du couvercle à une photo proche du bord : elle part d'abord.
    const auto uw = static_cast<size_t>(w), uh = static_cast<size_t>(h), uk = static_cast<size_t>(k), usw = static_cast<size_t>(sw);
    Shown photo{uw, uh, std::vector<bool>(uw * uh)};
    Rim rim(uw, uh, static_cast<size_t>(r + 4) * uk);
    for (size_t y = 0; y < uh; ++y) {
        const Rgba* row = readRow(static_cast<int>(y));
        for (size_t x = 0; x < uw; ++x) photo.on[y * uw + x] = distance(row[x]) > thr;
        rim.keep(y, row);
    }
    {
        const auto cuts = edgeLines(dark, uk, static_cast<size_t>(r), rim, photo);
        const auto& [left, right, top, bottom] = cuts;
        const auto cutOff = [&](size_t x, size_t y) { return x < left[y] || uw - 1 - x < right[y] || y < top[x] || uh - 1 - y < bottom[x]; };
        if (std::ranges::any_of(cuts, [](const auto& cut) { return std::ranges::any_of(cut, [](size_t n) { return n > 0; }); })) {
            std::fill(small.begin(), small.end(), Rgb{});
            for (size_t y = 0; y < uh; ++y) {
                const Rgba* row = readRow(static_cast<int>(y));
                for (size_t x = 0; x < uw; ++x) {
                    const bool cut = cutOff(x, y);
                    for (size_t c = 0; c < 3; ++c) small[y / uk * usw + x / uk][c] += cut ? bg[c] : row[x][c];
                }
            }
            for (size_t i = 0; i < sn; ++i)
                for (float& v : small[i]) v /= static_cast<float>(std::max<uint32_t>(cnt[i], 1));
            threshold();
            for (size_t y = 0; y < uh; ++y) {
                const Rgba* row = readRow(static_cast<int>(y));
                for (size_t x = 0; x < uw; ++x) photo.on[y * uw + x] = !cutOff(x, y) && distance(row[x]) > thr;
            }
        }
    }
    // Une photo peut se poursuivre au-delà du scan : le rétrécissement ne l'y entame pas.
    std::vector<uint8_t> mask = morph(sw, sh, morph(sw, sh, dark, r, true, false), r, false, true);
    mask = morph(sw, sh, morph(sw, sh, mask, 1, false, false), 1, true, false);
    // Composantes 8-connexes
    std::vector<uint32_t> label(sn, std::numeric_limits<uint32_t>::max());
    std::vector<std::vector<size_t>> comps;
    for (size_t s = 0; s < sn; ++s) {
        if (!mask[s] || label[s] != std::numeric_limits<uint32_t>::max()) continue;
        const auto id = static_cast<uint32_t>(comps.size());
        std::vector<size_t> stack{s}, px;
        label[s] = id;
        while (!stack.empty()) {
            const size_t i = stack.back();
            stack.pop_back();
            px.push_back(i);
            const int x = static_cast<int>(i % static_cast<size_t>(sw)), y = static_cast<int>(i / static_cast<size_t>(sw));
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    const int xx = x + dx, yy = y + dy;
                    if (xx < 0 || yy < 0 || xx >= sw || yy >= sh) continue;
                    const size_t j = static_cast<size_t>(yy) * static_cast<size_t>(sw) + static_cast<size_t>(xx);
                    if (mask[j] && label[j] == std::numeric_limits<uint32_t>::max()) label[j] = id, stack.push_back(j);
                }
        }
        comps.push_back(std::move(px));
    }
    const double total = static_cast<double>(sn);
    std::vector<FoundPhoto> out;
    for (const auto& c : comps) {
        if (static_cast<double>(c.size()) <= total * 0.01) continue;
        // Une ombre du bord trop large pour une ligne n'est pas une photo non plus.
        size_t deepest[4] = {};
        for (size_t i : c) {
            const size_t x = i % usw, y = i / usw;
            const size_t from[] = {x, usw - 1 - x, y, static_cast<size_t>(sh) - 1 - y};
            for (size_t e = 0; e < 4; ++e) deepest[e] = std::max(deepest[e], from[e]);
        }
        if (std::ranges::any_of(deepest, [&](size_t d) { return d < static_cast<size_t>(3 * r); })) continue;
        // Sans ce que la fermeture a seulement comblé entre la photo et le bord, ni une poussière
        std::vector<uint8_t> shown(sn, 0);
        for (size_t i : c) shown[i] = dark[i];
        const auto [center, wd, ht, ang] = minRect(convexHull(edgePixels(shown, usw, uk, photo)));
        // Des centres des pixels extérieurs à leurs bords
        out.push_back({center, wd + 1, ht + 1, ang, static_cast<double>(c.size()) / total});
    }
    // La photo dont un coin est le plus haut vient en premier ; à la même hauteur, à un pixel près de la copie de travail,
    // de gauche à droite (PhotoCraft #29947)
    const auto top = [](const FoundPhoto& p) {
        const double a = p.angle * std::numbers::pi / 180;
        return p.center[1] - (std::abs(std::sin(a)) * p.width + std::abs(std::cos(a)) * p.height) / 2;
    };
    std::stable_sort(out.begin(), out.end(), [&](const FoundPhoto& a, const FoundPhoto& b) { return top(a) < top(b); });
    for (auto from = out.begin(); from != out.end();) {
        const auto end = std::find_if(from + 1, out.end(), [&, limit = top(*from) + static_cast<double>(k)](const FoundPhoto& p) { return top(p) >= limit; });
        std::stable_sort(from, end, [](const FoundPhoto& a, const FoundPhoto& b) { return a.center[0] < b.center[0]; });
        from = end;
    }
    return out;
}

// Le fond blanc ne sert qu'à la détection. La découpe relit les composantes d'origine.
std::vector<FoundPhoto> selectedPhotos(const TileBuffer& scan, Rect area, const Mask& selection, bool* noneSelected)
{
    const size_t width = static_cast<size_t>(area.w);
    std::vector<float> pixels(width * 4);
    std::vector<Rgba> row(width);
    const auto read = [&](int y) {
        readRgba(scan, scan.color().get(), {area.x, y, area.w, 1}, pixels.data());
        for (size_t x = 0; x < width; ++x) {
            const float* p = pixels.data() + x * 4;
            for (size_t c = 0; c < 3; ++c) row[x][c] = std::isfinite(p[c]) ? p[c] * p[3] + (1 - p[3]) : 1.f;
            row[x][3] = 1.f;
        }
    };

    // Pour les trous et les intervalles entre régions, prendre la médiane du bord de la sélection.
    std::vector<uint8_t> mask;
    Rgb bg{};
    if (!selection.empty() && !selection.sharpRect()) {
        mask.resize(width);
        std::vector<Rgb> edge;
        for (int y = area.y; y < area.bottom(); ++y) {
            selection.readRow(y, area.x, area.w, mask.data());
            bool loaded = false;
            for (size_t i = 0; i < width; ++i) {
                if (mask[i] < 128) continue;
                const int x = area.x + static_cast<int>(i);
                if (i > 0 && i + 1 < width && mask[i - 1] >= 128 && mask[i + 1] >= 128 &&
                    selection.at(x, y - 1) >= 128 && selection.at(x, y + 1) >= 128) continue;
                if (!loaded) read(y);
                loaded = true;
                edge.push_back({row[i][0], row[i][1], row[i][2]});
            }
        }
        if (edge.empty()) {
            if (noneSelected) *noneSelected = true;
            return {};
        }
        bg = median(edge);
    }
    auto found = findPhotosByRow(area.w, area.h, [&](int y) {
        read(area.y + y);
        if (!mask.empty()) {
            selection.readRow(area.y + y, area.x, area.w, mask.data());
            for (size_t x = 0; x < width; ++x)
                if (mask[x] < 128) row[x] = {bg[0], bg[1], bg[2], 1.f};
        }
        return row.data();
    });
    for (auto& f : found) f.center = {f.center[0] + area.x, f.center[1] + area.y};
    return found;
}

// Comme PhotoCraft, rendre l'épreuve opaque après le rééchantillonnage, sans éclaircir ses couleurs.
void makeOpaque(TileBuffer& pixels, Rect bounds)
{
    const auto* color = pixels.color().get();
    const auto n = static_cast<size_t>(color ? color->format.channels() : 4);
    std::vector<float> px;
    for (int y = 0; y < bounds.h; y += kTile) {
        const Rect band{0, y, bounds.w, std::min(kTile, bounds.h - y)};
        px.resize(static_cast<size_t>(band.w) * static_cast<size_t>(band.h) * n);
        if (color) readNative(pixels, *color, band, px.data());
        else readRgba(pixels, nullptr, band, px.data());
        bool changed = false;
        for (size_t i = n - 1; i < px.size(); i += n) {
            if (px[i] == 1.f) continue;
            px[i] = 1.f;
            changed = true;
        }
        if (!changed) continue;
        if (color) writeNative(pixels, *color, band, px.data());
        else writeRgba(pixels, nullptr, band, px.data());
    }
}

} // namespace

std::vector<FoundPhoto> findPhotos(int w, int h, const std::vector<std::array<float, 4>>& rgba)
{
    if (w < 8 || h < 8 || rgba.size() != static_cast<size_t>(w) * static_cast<size_t>(h)) return {};
    return findPhotosByRow(w, h, [&](int y) { return rgba.data() + static_cast<size_t>(y) * static_cast<size_t>(w); });
}

bool canCropAndStraighten(const Document& doc)
{
    const Layer* active = doc.activeLayer();
    return active && doc.color.format.mode != ColorMode::Indexed && doc.shown(doc.active()) && !active->pixelsLocked();
}

std::vector<Document> cropAndStraighten(const Document& doc, const std::string& background, bool* noneSelected)
{
    if (noneSelected) *noneSelected = false;
    if (!canCropAndStraighten(doc)) return {};
    const Rect area = doc.hasSelection() ? doc.selection().bounds().intersected(doc.bounds()) : doc.bounds();
    if (area.empty()) {
        if (noneSelected) *noneSelected = true;
        return {};
    }
    const Plane scan = mergedPlane(doc);
    const auto found = selectedPhotos(scan.pixels, area, doc.selection(), noneSelected);
    std::vector<Document> out;
    out.reserve(found.size());
    for (const FoundPhoto& f : found) {
        const int pw = std::max(1, static_cast<int>(std::lround(f.width))), ph = std::max(1, static_cast<int>(std::lround(f.height)));
        const Quad q = f.corners();
        const auto hm = Homography::rectToQuad({0, 0, static_cast<double>(pw), static_cast<double>(ph)}, q);
        if (!hm) continue;
        // Ne déplier que les tuiles de la photo, avec les deux pixels nécessaires au bicubique.
        Rect region;
        for (const auto& [x, y] : q)
            region = region.united({static_cast<int>(std::floor(x)) - 2, static_cast<int>(std::floor(y)) - 2, 5, 5});
        Layer source;
        source.pixels.setColor(scan.pixels.color());
        for (const auto& [key, tile] : scan.pixels.tiles()) {
            const int tx = tileKeyX(key), ty = tileKeyY(key);
            if (!region.intersected({tx * kTile, ty * kTile, kTile, kTile}).empty()) source.pixels.setTile(tx, ty, tile);
        }

        Document& photo = out.emplace_back(pw, ph);
        photo.color = doc.color;
        photo.resolution = doc.resolution;
        photo.addLayer(background);
        Layer& bg = photo.layer(0);
        bg.pixels = warpedLayer(source, photo.bounds(), [&hm](double x, double y) { return hm->apply(x, y); }, Resample::Bicubic).pixels;
        makeOpaque(bg.pixels, photo.bounds());
        bg.background = true;
    }
    return out;
}

} // namespace img

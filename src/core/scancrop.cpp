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

std::vector<uint8_t> morph(int w, int h, const std::vector<uint8_t>& m, int r, bool dilate)
{
    const auto pass = [&](const std::vector<uint8_t>& src, bool horizontal) {
        std::vector<uint8_t> out(static_cast<size_t>(w) * static_cast<size_t>(h), 0);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                bool acc = !dilate;
                for (int d = -r; d <= r; ++d) {
                    const int xx = horizontal ? x + d : x, yy = horizontal ? y : y + d;
                    const bool v = xx >= 0 && yy >= 0 && xx < w && yy < h && src[static_cast<size_t>(yy) * static_cast<size_t>(w) + static_cast<size_t>(xx)];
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
    std::vector<float> dist(sn);
    for (size_t i = 0; i < sn; ++i)
        dist[i] = std::sqrt((small[i][0] - bg[0]) * (small[i][0] - bg[0]) + (small[i][1] - bg[1]) * (small[i][1] - bg[1]) + (small[i][2] - bg[2]) * (small[i][2] - bg[2])) /
                  std::sqrt(3.0f);
    const float thr = std::max(otsu(dist), 0.04f);
    std::vector<uint8_t> mask(sn);
    for (size_t i = 0; i < sn; ++i) mask[i] = dist[i] > thr;
    const int r = std::max(1, std::max(sw, sh) / 200);
    mask = morph(sw, sh, morph(sw, sh, mask, r, true), r, false);
    mask = morph(sw, sh, morph(sw, sh, mask, 1, false), 1, true);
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
        std::vector<P> pts;
        for (size_t i : c) {
            const size_t x = i % static_cast<size_t>(sw), y = i / static_cast<size_t>(sw);
            const bool edge = x == 0 || y == 0 || x + 1 == static_cast<size_t>(sw) || y + 1 == static_cast<size_t>(sh) || !mask[i - 1] || !mask[i + 1] ||
                              !mask[i - static_cast<size_t>(sw)] || !mask[i + static_cast<size_t>(sw)];
            if (!edge) continue;
            const double fx = static_cast<double>(x), fy = static_cast<double>(y);
            for (const P& p : {P{fx, fy}, P{fx + 1, fy}, P{fx, fy + 1}, P{fx + 1, fy + 1}}) pts.push_back({p[0] * k, p[1] * k});
        }
        const auto [center, wd, ht, ang] = minRect(convexHull(std::move(pts)));
        const double inset = k;
        out.push_back({center, std::max(wd - 2 * inset, 1.0), std::max(ht - 2 * inset, 1.0), ang, static_cast<double>(c.size()) / total});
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

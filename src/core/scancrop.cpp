// Portage de PhotoCraft (crates/algo/src/scancrop.rs, crates/engine-core/src/cmd/photo_cmds.rs).
#include "scancrop.h"

#include "layer.h"
#include "mask.h"
#include "perspective.h"
#include "transform.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace img {

namespace {

using P = std::array<double, 2>;

float otsu(const std::vector<float>& v)
{
    constexpr int B = 256;
    std::array<double, B> hist{};
    for (float x : v) hist[static_cast<size_t>(std::clamp(x, 0.0f, 1.0f) * (B - 1))] += 1;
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

std::vector<FoundPhoto> findPhotos(int w, int h, const std::vector<std::array<float, 4>>& rgba)
{
    if (w < 8 || h < 8 || rgba.size() != static_cast<size_t>(w) * static_cast<size_t>(h)) return {};
    // Calcul sur 800 px au plus
    const int k = std::max(1, (std::max(w, h) + 799) / 800);
    const int sw = (w + k - 1) / k, sh = (h + k - 1) / k;
    const size_t sn = static_cast<size_t>(sw) * static_cast<size_t>(sh);
    std::vector<std::array<float, 3>> small(sn, {0, 0, 0});
    std::vector<uint32_t> cnt(sn, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y / k) * static_cast<size_t>(sw) + static_cast<size_t>(x / k);
            const auto& p = rgba[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)];
            for (size_t c = 0; c < 3; ++c) small[i][c] += p[c];
            ++cnt[i];
        }
    for (size_t i = 0; i < sn; ++i)
        for (float& v : small[i]) v /= static_cast<float>(std::max<uint32_t>(cnt[i], 1));
    // Fond : médiane du bord, couche par couche
    std::vector<std::array<float, 3>> border;
    for (int x = 0; x < sw; ++x) border.push_back(small[static_cast<size_t>(x)]), border.push_back(small[static_cast<size_t>(sh - 1) * static_cast<size_t>(sw) + static_cast<size_t>(x)]);
    for (int y = 0; y < sh; ++y)
        border.push_back(small[static_cast<size_t>(y) * static_cast<size_t>(sw)]), border.push_back(small[static_cast<size_t>(y) * static_cast<size_t>(sw) + static_cast<size_t>(sw - 1)]);
    std::array<float, 3> bg{};
    for (size_t c = 0; c < 3; ++c) {
        std::vector<float> v;
        for (const auto& p : border) v.push_back(p[c]);
        std::sort(v.begin(), v.end());
        bg[c] = v[v.size() / 2];
    }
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
    // Ordre de lecture : rangées par centre (bandes d'un tiers de la plus petite photo), puis x
    double band = std::numeric_limits<double>::max();
    for (const auto& p : out) band = std::min(band, std::min(p.width, p.height));
    band = std::max(band, 1.0) / 3;
    std::sort(out.begin(), out.end(), [band](const FoundPhoto& a, const FoundPhoto& b) {
        const double ra = std::floor(a.center[1] / band), rb = std::floor(b.center[1] / band);
        return ra != rb ? ra < rb : a.center[0] < b.center[0];
    });
    return out;
}

std::vector<CroppedPhoto> cropAndStraighten(const std::vector<uint8_t>& merged, int w, int h, const Mask* selection, bool* noneSelected)
{
    if (noneSelected) *noneSelected = false;
    // Comme Photoshop, seule la zone sélectionnée est cherchée
    Rect area{0, 0, w, h};
    if (selection && !selection->empty()) area = selection->bounds().intersected(area);
    if (area.empty()) {
        if (noneSelected) *noneSelected = true;
        return {};
    }
    const size_t n = static_cast<size_t>(area.w) * static_cast<size_t>(area.h);
    std::vector<std::array<float, 4>> rgba(n);
    for (int y = 0; y < area.h; ++y)
        for (int x = 0; x < area.w; ++x) {
            const uint8_t* p = merged.data() + (static_cast<size_t>(area.y + y) * static_cast<size_t>(w) + static_cast<size_t>(area.x + x)) * 4;
            const float a = p[3] / 255.0f;
            // Prémultiplié : un pixel transparent compte comme du blanc (fond)
            rgba[static_cast<size_t>(y) * static_cast<size_t>(area.w) + static_cast<size_t>(x)] = {p[0] / 255.0f + (1 - a), p[1] / 255.0f + (1 - a), p[2] / 255.0f + (1 - a), 1};
        }
    if (selection && !selection->empty()) {
        std::vector<uint8_t> inside(n), row(static_cast<size_t>(area.w));
        for (int y = 0; y < area.h; ++y) {
            selection->readRow(area.y + y, area.x, area.w, row.data());
            for (int x = 0; x < area.w; ++x) inside[static_cast<size_t>(y) * static_cast<size_t>(area.w) + static_cast<size_t>(x)] = row[static_cast<size_t>(x)] >= 128;
        }
        if (std::none_of(inside.begin(), inside.end(), [](uint8_t b) { return b; })) {
            if (noneSelected) *noneSelected = true;
            return {};
        }
        if (!std::all_of(inside.begin(), inside.end(), [](uint8_t b) { return b; })) {
            // Hors de la sélection : la couleur médiane du bord de la sélection
            const auto in = [&](int x, int y) { return x >= 0 && y >= 0 && x < area.w && y < area.h && inside[static_cast<size_t>(y) * static_cast<size_t>(area.w) + static_cast<size_t>(x)]; };
            std::vector<std::array<float, 4>> edge;
            for (int y = 0; y < area.h; ++y)
                for (int x = 0; x < area.w; ++x)
                    if (in(x, y) && (!in(x - 1, y) || !in(x + 1, y) || !in(x, y - 1) || !in(x, y + 1)))
                        edge.push_back(rgba[static_cast<size_t>(y) * static_cast<size_t>(area.w) + static_cast<size_t>(x)]);
            std::array<float, 4> bg{1, 1, 1, 1};
            for (size_t c = 0; c < 4 && !edge.empty(); ++c) {
                std::vector<float> v;
                for (const auto& p : edge) v.push_back(p[c]);
                std::sort(v.begin(), v.end());
                bg[c] = v[v.size() / 2];
            }
            for (size_t i = 0; i < n; ++i)
                if (!inside[i]) rgba[i] = bg;
        }
    }
    std::vector<FoundPhoto> found = findPhotos(area.w, area.h, rgba);
    Layer scan;
    scan.pixels.writeRect({0, 0, w, h}, merged.data(), static_cast<std::ptrdiff_t>(w) * 4);
    std::vector<CroppedPhoto> out;
    for (FoundPhoto& f : found) {
        f.center = {f.center[0] + area.x, f.center[1] + area.y};
        const int pw = std::max(1, static_cast<int>(std::lround(f.width))), ph = std::max(1, static_cast<int>(std::lround(f.height)));
        const auto c = f.corners();
        Quad q;
        for (size_t i = 0; i < 4; ++i) q[i] = {c[i][0], c[i][1]};
        const auto hm = Homography::rectToQuad({0, 0, static_cast<double>(pw), static_cast<double>(ph)}, q);
        if (!hm) continue;
        const Layer up = warpedLayer(scan, {0, 0, pw, ph}, [&hm](double x, double y) { return hm->apply(x, y); }, Resample::Bicubic);
        CroppedPhoto p;
        p.width = pw, p.height = ph, p.photo = f;
        p.rgba.resize(static_cast<size_t>(pw) * static_cast<size_t>(ph) * 4);
        up.pixels.readRect({-up.x, -up.y, pw, ph}, p.rgba.data(), static_cast<std::ptrdiff_t>(pw) * 4);
        // Opaque, comme une épreuve scannée (le fond blanc sous les rares pixels transparents du bord)
        for (size_t i = 0; i < p.rgba.size(); i += 4) {
            const int a = p.rgba[i + 3];
            for (size_t k = 0; k < 3; ++k) p.rgba[i + k] = static_cast<uint8_t>(std::min(255, p.rgba[i + k] + 255 - a));
            p.rgba[i + 3] = 255;
        }
        out.push_back(std::move(p));
    }
    return out;
}

} // namespace img

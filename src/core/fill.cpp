#include "fill.h"

#include <cmath>
#include <cstring>

namespace img {

namespace {

inline uint8_t toOpacity(float v)
{
    return static_cast<uint8_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f);
}

// Zone utile : limitée au rectangle englobant de la sélection s'il y en a une.
Rect usefulArea(Rect area, const Mask& selection)
{
    return selection.empty() ? area : area.intersected(selection.bounds());
}

} // namespace

Rect paintRows(Plane& layer, Rect area, const Mask& selection, const FillOptions& o, const RowSource& source)
{
    area = usefulArea(area, selection);
    const uint8_t opacity = toOpacity(o.opacity);
    if (area.empty() || opacity == 0) return {};
    const bool masked = !selection.empty();
    const size_t n = static_cast<size_t>(area.w);
    std::vector<uint8_t> src(n * 4), sel(n), saved(static_cast<size_t>(kTile) * 4);

    for (int y = area.y; y < area.bottom(); ++y) {
        source(y, area.x, area.w, src.data());
        if (masked) {
            selection.readRow(y, area.x, area.w, sel.data());
            for (size_t i = 0; i < n; ++i) {
                if (sel[i] == 255) continue;
                uint8_t* p = src.data() + i * 4;
                p[0] = mul255(p[0], sel[i]);
                p[1] = mul255(p[1], sel[i]);
                p[2] = mul255(p[2], sel[i]);
                p[3] = mul255(p[3], sel[i]);
            }
        }
        // La ligne, coupée selon les tuiles du calque (qui a sa propre position)
        const int ly = y - layer.y, ty = floorDiv(ly, kTile);
        const int lx0 = area.x - layer.x, lx1 = lx0 + area.w;
        for (int tx = floorDiv(lx0, kTile); tx <= floorDiv(lx1 - 1, kTile); ++tx) {
            const int a = std::max(lx0, tx * kTile), b = std::min(lx1, (tx + 1) * kTile);
            const uint8_t* s = src.data() + static_cast<size_t>(a - lx0) * 4;
            bool any = false;
            for (int i = 0; i < b - a && !any; ++i) any = s[i * 4 + 3] != 0;
            if (!any) continue;
            if (o.preserveTransparency && !layer.pixels.tile(tx, ty)) continue; // rien à conserver : tout est transparent
            uint8_t* dst = layer.pixels.writable(tx, ty).at(a - tx * kTile, ly - ty * kTile);
            if (!o.preserveTransparency) {
                blendRow(dst, s, b - a, opacity, o.mode);
                continue;
            }
            // Fusion normale, puis retour à l'alpha d'origine : la couleur change, pas la transparence
            std::memcpy(saved.data(), dst, static_cast<size_t>(b - a) * 4);
            blendRow(dst, s, b - a, opacity, o.mode);
            for (int i = 0; i < b - a; ++i) {
                uint8_t* p = dst + i * 4;
                const unsigned was = saved[static_cast<size_t>(i) * 4 + 3], now = p[3];
                if (was == now) continue;
                if (was == 0 || now == 0) {
                    std::memcpy(p, saved.data() + static_cast<size_t>(i) * 4, 4);
                    continue;
                }
                for (int c = 0; c < 3; ++c) p[c] = static_cast<uint8_t>(std::min(was, (p[c] * was + now / 2) / now));
                p[3] = static_cast<uint8_t>(was);
            }
        }
    }
    return area;
}

Rect fillColor(Plane& layer, Rect area, Rgba8 c, const Mask& selection, const FillOptions& options)
{
    const uint8_t px[4] = {mul255(c.r, c.a), mul255(c.g, c.a), mul255(c.b, c.a), c.a};
    return paintRows(layer, area, selection, options, [&px](int, int, int n, uint8_t* out) {
        for (int i = 0; i < n; ++i) std::memcpy(out + i * 4, px, 4);
    });
}

Rect clearPixels(Plane& layer, Rect area, const Mask& selection)
{
    area = usefulArea(area, selection).intersected(layer.bounds());
    if (area.empty()) return {};
    const bool masked = !selection.empty();
    std::vector<uint8_t> sel(static_cast<size_t>(area.w), 255);
    for (int y = area.y; y < area.bottom(); ++y) {
        if (masked) selection.readRow(y, area.x, area.w, sel.data());
        const int ly = y - layer.y, ty = floorDiv(ly, kTile);
        const int lx0 = area.x - layer.x, lx1 = lx0 + area.w;
        for (int tx = floorDiv(lx0, kTile); tx <= floorDiv(lx1 - 1, kTile); ++tx) {
            if (!layer.pixels.tile(tx, ty)) continue;
            const int a = std::max(lx0, tx * kTile), b = std::min(lx1, (tx + 1) * kTile);
            const uint8_t* s = sel.data() + (a - lx0);
            bool any = false;
            for (int i = 0; i < b - a && !any; ++i) any = s[i] != 0;
            if (!any) continue;
            uint8_t* dst = layer.pixels.writable(tx, ty).at(a - tx * kTile, ly - ty * kTile);
            for (int i = 0; i < b - a; ++i, dst += 4) {
                const unsigned keep = 255u - s[i];
                dst[0] = mul255(dst[0], keep);
                dst[1] = mul255(dst[1], keep);
                dst[2] = mul255(dst[2], keep);
                dst[3] = mul255(dst[3], keep);
            }
        }
    }
    return area;
}

Mask floodRegion(const uint8_t* rgba, int w, int h, std::ptrdiff_t stride, int seedX, int seedY, int tolerance, bool contiguous, bool antialias)
{
    if (w <= 0 || h <= 0 || seedX < 0 || seedY < 0 || seedX >= w || seedY >= h) return Mask(w, h);
    const auto at = [&](int x, int y) { return rgba + y * stride + static_cast<std::ptrdiff_t>(x) * 4; };
    uint8_t seed[4];
    std::memcpy(seed, at(seedX, seedY), 4);
    // Écart à la couleur de départ : la composante qui diffère le plus
    const auto distance = [&seed](const uint8_t* p) {
        int d = 0;
        for (int c = 0; c < 4; ++c) d = std::max(d, std::abs(static_cast<int>(p[c]) - static_cast<int>(seed[c])));
        return d;
    };
    const auto matches = [&](int x, int y) { return distance(at(x, y)) <= tolerance; };

    std::vector<uint8_t> cov(static_cast<size_t>(w) * h, 0);
    const auto c = [&](int x, int y) -> uint8_t& { return cov[static_cast<size_t>(y) * w + x]; };
    if (!contiguous) {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (matches(x, y)) c(x, y) = 255;
    } else {
        // Remplissage par segments horizontaux
        std::vector<std::pair<int, int>> stack{{seedX, seedY}};
        while (!stack.empty()) {
            const auto [sx, sy] = stack.back();
            stack.pop_back();
            if (c(sx, sy) || !matches(sx, sy)) continue;
            int x0 = sx, x1 = sx;
            while (x0 > 0 && !c(x0 - 1, sy) && matches(x0 - 1, sy)) --x0;
            while (x1 < w - 1 && !c(x1 + 1, sy) && matches(x1 + 1, sy)) ++x1;
            for (int x = x0; x <= x1; ++x) c(x, sy) = 255;
            for (int ny : {sy - 1, sy + 1}) {
                if (ny < 0 || ny >= h) continue;
                bool open = false; // un seul départ par suite de pixels à remplir
                for (int x = x0; x <= x1; ++x) {
                    const bool want = !c(x, ny) && matches(x, ny);
                    if (want && !open) stack.emplace_back(x, ny);
                    open = want;
                }
            }
        }
    }
    if (antialias) {
        // Les pixels voisins de la région sont pris en partie, d'autant plus que leur couleur est proche
        std::vector<std::pair<size_t, uint8_t>> fringe;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                if (c(x, y) == 255) continue;
                const bool near = (x > 0 && c(x - 1, y) == 255) || (x < w - 1 && c(x + 1, y) == 255) || (y > 0 && c(x, y - 1) == 255) ||
                                  (y < h - 1 && c(x, y + 1) == 255);
                if (near) fringe.emplace_back(static_cast<size_t>(y) * w + x, static_cast<uint8_t>(255 - distance(at(x, y))));
            }
        }
        for (const auto& [i, v] : fringe) cov[i] = v;
    }
    return Mask::fromBytes(w, h, cov.data(), w);
}

float gradientPosition(GradientType type, PointF p0, PointF p1, float x, float y)
{
    const float dx = p1.x - p0.x, dy = p1.y - p0.y;
    const float len = std::max(std::sqrt(dx * dx + dy * dy), 1e-6f);
    const float ux = dx / len, uy = dy / len;
    const float px = x - p0.x, py = y - p0.y;
    const float along = px * ux + py * uy, across = -px * uy + py * ux;
    float t = 0;
    switch (type) {
    case GradientType::Linear: t = along / len; break;
    case GradientType::Radial: t = std::sqrt(px * px + py * py) / len; break;
    case GradientType::Reflected: t = std::fabs(along) / len; break;
    case GradientType::Diamond: t = (std::fabs(along) + std::fabs(across)) / len; break;
    case GradientType::Angle: {
        t = std::atan2(across, along) / 6.2831853f;
        t -= std::floor(t);
        break;
    }
    }
    return std::clamp(t, 0.0f, 1.0f);
}

Rect fillGradient(Plane& layer, Rect area, PointF p0, PointF p1, const GradientOptions& o, const Mask& selection)
{
    const Rgba8 a = o.reverse ? o.to : o.from, b = o.reverse ? o.from : o.to;
    return paintRows(layer, area, selection, o.fill, [&](int y, int x, int n, uint8_t* out) {
        for (int i = 0; i < n; ++i, out += 4) {
            const float t = gradientPosition(o.type, p0, p1, static_cast<float>(x + i) + 0.5f, static_cast<float>(y) + 0.5f);
            // Bruit d'un niveau au plus, le même sur les trois couleurs
            float noise = 0;
            if (o.dither) {
                uint32_t hash = static_cast<uint32_t>(x + i) * 73856093u ^ static_cast<uint32_t>(y) * 19349663u;
                hash = (hash ^ (hash >> 13)) * 0x5bd1e995u;
                noise = static_cast<float>((hash >> 16) & 0xff) / 255.0f - 0.5f;
            }
            const auto mix = [t](uint8_t from, uint8_t to) { return static_cast<float>(from) + (static_cast<float>(to) - static_cast<float>(from)) * t; };
            const float alpha = mix(a.a, b.a);
            const auto channel = [&](uint8_t from, uint8_t to) {
                return static_cast<uint8_t>(std::clamp(mix(from, to) * alpha / 255.0f + noise + 0.5f, 0.0f, alpha));
            };
            out[0] = channel(a.r, b.r);
            out[1] = channel(a.g, b.g);
            out[2] = channel(a.b, b.b);
            out[3] = static_cast<uint8_t>(alpha + 0.5f);
        }
    });
}

void maskPixels(uint8_t* rgba, Rect r, std::ptrdiff_t stride, const Mask& selection)
{
    if (selection.empty() || r.empty()) return;
    std::vector<uint8_t> sel(static_cast<size_t>(r.w));
    for (int y = 0; y < r.h; ++y) {
        selection.readRow(r.y + y, r.x, r.w, sel.data());
        uint8_t* p = rgba + y * stride;
        for (int x = 0; x < r.w; ++x, p += 4) {
            p[0] = mul255(p[0], sel[static_cast<size_t>(x)]);
            p[1] = mul255(p[1], sel[static_cast<size_t>(x)]);
            p[2] = mul255(p[2], sel[static_cast<size_t>(x)]);
            p[3] = mul255(p[3], sel[static_cast<size_t>(x)]);
        }
    }
}

} // namespace img

namespace img {

void fillBehind(Plane& plane, Rect r, Rgba8 color)
{
    const Rect local = r.translated(-plane.x, -plane.y);
    if (local.empty()) return;
    const uint8_t c[4] = {color.r, color.g, color.b, 255};
    for (int ty = floorDiv(local.y, kTile); ty <= floorDiv(local.bottom() - 1, kTile); ++ty)
        for (int tx = floorDiv(local.x, kTile); tx <= floorDiv(local.right() - 1, kTile); ++tx) {
            const Rect part = local.intersected({tx * kTile, ty * kTile, kTile, kTile});
            const Tile* t = plane.pixels.tile(tx, ty);
            if (!t && part.w == kTile && part.h == kTile) { // tuile vide entière : une seule couleur
                plane.pixels.fillRect(part, {color.r, color.g, color.b, 255});
                continue;
            }
            Tile& dst = plane.pixels.writable(tx, ty);
            for (int y = part.y; y < part.bottom(); ++y) {
                uint8_t* px = dst.at(part.x - tx * kTile, y - ty * kTile);
                for (int x = 0; x < part.w; ++x, px += 4) {
                    const unsigned inv = 255u - px[3];
                    if (inv == 0) continue;
                    for (int k = 0; k < 4; ++k) px[k] = static_cast<uint8_t>(px[k] + mul255(c[k], inv));
                }
            }
        }
}

} // namespace img

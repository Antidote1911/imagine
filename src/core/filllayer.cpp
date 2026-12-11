#include "filllayer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace img {

namespace {

constexpr float kPi = 3.14159265358979f;

// Longueurs d'un dégradé dans un cadre w × h selon l'angle : la corde du cadre par son centre (linéaire,
// réfléchi) et la norme d'ellipse (radial, angle, losange) — PhotoCraft, gradient_units
std::pair<float, float> gradientUnits(float angle, float w, float h)
{
    const float a = angle * kPi / 180, s = std::sin(a), c = std::cos(a);
    const float len = std::max(1.0f, std::sqrt((c * w) * (c * w) + (s * h) * (s * h)));
    const float chord = std::max(1.0f, std::min(w / std::max(std::abs(c), 1e-6f), h / std::max(std::abs(s), 1e-6f)));
    return {chord, len};
}

struct Layout {
    float angle, scale, ox, oy;
};

// Linéaire et réfléchi : extrémités ramenées sur la grille des pixels, comme Photoshop (PhotoCraft,
// fill_layout::gradient_layout)
Layout layout(const FillContent& f, Rect frame)
{
    Layout out{f.angle, f.scale, 0, 0};
    if (f.style != GradientType::Linear && f.style != GradientType::Reflected) return out;
    const double w = std::max(1, frame.w), h = std::max(1, frame.h);
    const double cx = frame.x + w / 2, cy = frame.y + h / 2;
    const auto chordOf = [w, h](double a) {
        const double s = std::sin(a), c = std::cos(a);
        return std::max(1.0, std::min(w / std::max(std::abs(c), 1e-6), h / std::max(std::abs(s), 1e-6)));
    };
    const double a = f.angle * 3.141592653589793 / 180;
    const double half = chordOf(a) * std::max(1e-3, double(f.scale)) / 2;
    const double dx = std::cos(a) * half, dy = -std::sin(a) * half;
    const auto snap = [](double v) { return std::floor(v + 1e-4); };
    const double ex = snap(cx + dx), ey = snap(cy + dy);
    double sx = cx, sy = cy, mx = cx, my = cy;
    if (f.style != GradientType::Reflected) {
        sx = snap(cx - dx);
        sy = snap(cy - dy);
        mx = (sx + ex) / 2;
        my = (sy + ey) / 2;
    }
    const double vx = ex - sx, vy = ey - sy, len = std::hypot(vx, vy);
    if (len < 0.5) return out;
    const double a2 = std::atan2(-vy, vx);
    const double span = f.style == GradientType::Reflected ? 2 * len : len;
    out.angle = static_cast<float>(a2 * 180 / 3.141592653589793);
    out.scale = static_cast<float>(span / chordOf(a2));
    out.ox = static_cast<float>((mx - cx) / w);
    out.oy = static_cast<float>((my - cy) / h);
    return out;
}

} // namespace

float fillGradientPosition(const FillContent& f, Rect frame, float x, float y)
{
    const Layout L = layout(f, frame);
    const float w = static_cast<float>(std::max(1, frame.w)), h = static_cast<float>(std::max(1, frame.h));
    const float cx = frame.x + w / 2 + L.ox * w, cy = frame.y + h / 2 + L.oy * h;
    const float a = L.angle * kPi / 180, s = std::sin(a), c = std::cos(a);
    const float dx = x - cx, dy = y - cy;
    const float along = dx * c - dy * s, across = dx * s + dy * c;
    auto [chord, len] = gradientUnits(L.angle, w, h);
    chord *= std::max(1e-3f, L.scale);
    len *= std::max(1e-3f, L.scale);
    // Linéaire et réfléchi lisent le coin haut gauche du pixel, un demi-pixel avant son centre
    const float corner = 0.5f * (c - s);
    float t = 0;
    switch (f.style) {
    case GradientType::Linear: t = (along - corner) / chord + 0.5f; break;
    case GradientType::Reflected: t = std::abs((along - corner) / (chord / 2)); break;
    case GradientType::Radial: t = std::sqrt(dx * dx + dy * dy) / (len / 2); break;
    case GradientType::Diamond: t = (std::abs(along) + std::abs(across)) / (len / 2); break;
    case GradientType::Angle: {
        // balayage dans le sens des aiguilles d'une montre depuis l'angle du dégradé
        float u = (a - std::atan2(-dy, dx)) / (2 * kPi);
        t = u - std::floor(u);
        break;
    }
    }
    if (!std::isfinite(t)) t = 1;
    t = std::clamp(t, 0.0f, 1.0f);
    return f.reverse ? 1 - t : t;
}

void renderFillRow(const FillContent& f, Rect frame, int x, int y, int count, uint8_t* out)
{
    const auto put = [](uint8_t* p, std::array<float, 3> c, float bias) {
        for (int k = 0; k < 3; ++k) p[k] = static_cast<uint8_t>(std::clamp(std::lround(c[static_cast<size_t>(k)] * 255 + bias), 0L, 255L));
        p[3] = 255;
    };
    if (f.kind == FillContent::Kind::Pattern) {
        // Motif répété depuis l'origine du document ; échelle : chaque pixel du motif couvre scale pixels (au plus
        // proche)
        const int w = f.patternWidth, h = f.patternHeight;
        if (w <= 0 || h <= 0 || f.patternPixels.size() != static_cast<size_t>(w) * h * 4) {
            for (int i = 0; i < count; ++i) put(out + i * 4, {1, 1, 1}, 0);
            return;
        }
        const double s = std::max(0.01, static_cast<double>(f.scale));
        int py = static_cast<int>(std::floor((y + 0.5) / s)) % h;
        if (py < 0) py += h;
        for (int i = 0; i < count; ++i) {
            int px = static_cast<int>(std::floor((x + i + 0.5) / s)) % w;
            if (px < 0) px += w;
            std::memcpy(out + i * 4, &f.patternPixels[(static_cast<size_t>(py) * w + px) * 4], 4);
        }
        return;
    }
    if (f.kind != FillContent::Kind::Gradient || f.stops.empty()) {
        // Couleur unie
        const std::array<float, 3> c = f.kind == FillContent::Kind::Solid ? f.color : std::array<float, 3>{1, 1, 1};
        for (int i = 0; i < count; ++i) put(out + i * 4, c, 0);
        return;
    }
    static constexpr int kBayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    // Les arrêts cuits selon la méthode, le lissage et les milieux (tels quels en Classique sans lissage)
    const auto stops = bakeGradientColors(f.stops, f.midpoints, f.smoothness, f.method);
    for (int i = 0; i < count; ++i) {
        const float t = fillGradientPosition(f, frame, static_cast<float>(x + i) + 0.5f, static_cast<float>(y) + 0.5f);
        std::array<float, 3> c = stops.back().second;
        if (t <= stops.front().first) {
            c = stops.front().second;
        } else {
            for (size_t k = 1; k < stops.size(); ++k)
                if (t <= stops[k].first) {
                    const auto& [p0, c0] = stops[k - 1];
                    const auto& [p1, c1] = stops[k];
                    const float u = p1 > p0 ? (t - p0) / (p1 - p0) : 0;
                    for (size_t j = 0; j < 3; ++j) c[j] = c0[j] + (c1[j] - c0[j]) * u;
                    break;
                }
        }
        const float bias = f.dither ? (kBayer[(y & 3)][((x + i) & 3)] + 0.5f) / 16 - 0.5f : 0;
        put(out + i * 4, c, bias);
    }
}

namespace {
void u32(std::vector<uint8_t>& o, uint32_t v)
{
    for (int k = 0; k < 4; ++k) o.push_back(static_cast<uint8_t>(v >> (8 * k)));
}
void f32(std::vector<uint8_t>& o, float v)
{
    uint32_t b;
    std::memcpy(&b, &v, 4);
    u32(o, b);
}
} // namespace

std::vector<uint8_t> encodeFill(const FillContent& f)
{
    std::vector<uint8_t> o;
    u32(o, f.kind == FillContent::Kind::Pattern ? 2 : 1); // version (2 : avec le motif)
    o.push_back(static_cast<uint8_t>(f.kind));
    for (float v : f.color) f32(o, v);
    u32(o, static_cast<uint32_t>(f.stops.size()));
    for (const auto& [pos, c] : f.stops) {
        f32(o, pos);
        for (float v : c) f32(o, v);
    }
    o.push_back(static_cast<uint8_t>(f.style));
    f32(o, f.angle);
    f32(o, f.scale);
    o.push_back(static_cast<uint8_t>((f.reverse ? 1 : 0) | (f.dither ? 2 : 0) | (f.align ? 4 : 0)));
    if (f.kind == FillContent::Kind::Pattern) {
        u32(o, static_cast<uint32_t>(f.patternName.size()));
        o.insert(o.end(), f.patternName.begin(), f.patternName.end());
        u32(o, static_cast<uint32_t>(f.patternWidth));
        u32(o, static_cast<uint32_t>(f.patternHeight));
        o.insert(o.end(), f.patternPixels.begin(), f.patternPixels.end());
    }
    // Ajouté après coup, à la fin (une version plus ancienne l'ignore) : méthode, lissage, milieux
    u32(o, static_cast<uint32_t>(f.method));
    f32(o, f.smoothness);
    u32(o, static_cast<uint32_t>(f.midpoints.size()));
    for (float m : f.midpoints) f32(o, m);
    return o;
}

std::optional<FillContent> decodeFill(const uint8_t* p, size_t size)
{
    const uint8_t* end = p + size;
    bool ok = true;
    const auto u8 = [&]() -> uint8_t {
        if (p >= end) {
            ok = false;
            return 0;
        }
        return *p++;
    };
    const auto u = [&]() -> uint32_t {
        if (end - p < 4) {
            ok = false;
            return 0;
        }
        const uint32_t v = static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 | static_cast<uint32_t>(p[3]) << 24;
        p += 4;
        return v;
    };
    const auto f = [&]() {
        const uint32_t b = u();
        float v;
        std::memcpy(&v, &b, 4);
        if (!std::isfinite(v)) ok = false;
        return v;
    };
    const uint32_t version = u();
    if (version != 1 && version != 2) return std::nullopt;
    FillContent c;
    const uint8_t kind = u8();
    if (kind > 2) return std::nullopt;
    c.kind = static_cast<FillContent::Kind>(kind);
    for (float& v : c.color) v = f();
    const uint32_t n = u();
    if (n > 4096) return std::nullopt;
    for (uint32_t i = 0; i < n && ok; ++i) {
        const float pos = f();
        std::array<float, 3> col{};
        for (float& v : col) v = f();
        c.stops.emplace_back(pos, col);
    }
    const uint8_t style = u8();
    if (style > 4) return std::nullopt;
    c.style = static_cast<GradientType>(style);
    c.angle = f();
    c.scale = f();
    const uint8_t flags = u8();
    c.reverse = flags & 1;
    c.dither = flags & 2;
    c.align = flags & 4;
    if (version >= 2 && c.kind == FillContent::Kind::Pattern) {
        const uint32_t n = u();
        if (n > 4096 || static_cast<size_t>(end - p) < n) return std::nullopt;
        c.patternName.assign(reinterpret_cast<const char*>(p), n);
        p += n;
        const uint32_t w = u(), h = u();
        if (!ok || w == 0 || h == 0 || w > 16384 || h > 16384) return std::nullopt;
        const size_t bytes = static_cast<size_t>(w) * h * 4;
        if (static_cast<size_t>(end - p) < bytes) return std::nullopt;
        c.patternWidth = static_cast<int>(w);
        c.patternHeight = static_cast<int>(h);
        c.patternPixels.assign(p, p + bytes);
        p += bytes;
    }
    if (!ok) return std::nullopt;
    if (end - p >= 12) {
        const uint32_t method = u();
        const float smoothness = f();
        const uint32_t n = u();
        if (ok && method <= static_cast<uint32_t>(GradientMethod::Smooth) && n <= 4096 && static_cast<size_t>(end - p) >= size_t{n} * 4) {
            std::vector<float> mids(n);
            for (float& m : mids) m = std::clamp(f(), 0.05f, 0.95f);
            if (ok) {
                c.method = static_cast<GradientMethod>(method);
                c.smoothness = std::clamp(smoothness, 0.0f, 1.0f);
                c.midpoints = std::move(mids);
            }
        }
        ok = true; // une fin illisible n'empêche pas le remplissage
    }
    return c;
}

} // namespace img

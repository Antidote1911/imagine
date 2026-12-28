#include "filllayer.h"

#include "colormanage.h"
#include "layer.h"
#include "pattern.h"
#include "pixelsource.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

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
Layout layout(const FillContent& f, Rect frame, bool overlay)
{
    Layout out{f.angle, f.scale, f.offsetX, f.offsetY};
    if (f.style != GradientType::Linear && f.style != GradientType::Reflected) return out;
    const double w = std::max(1, frame.w), h = std::max(1, frame.h);
    const double cx = frame.x + w / 2 + f.offsetX * w, cy = frame.y + h / 2 + f.offsetY * h;
    const auto chordOf = [w, h](double a) {
        const double s = std::sin(a), c = std::cos(a);
        return std::max(1.0, std::min(w / std::max(std::abs(c), 1e-6), h / std::max(std::abs(s), 1e-6)));
    };
    const double a = f.angle * 3.141592653589793 / 180;
    // Une incrustation linéaire à l'échelle cale ses extrémités à 100 %, puis réduit ce vecteur entier autour du milieu
    // calé (PhotoCraft, overlay_gradient_layout)
    const double scale = std::max(1e-3, double(f.scale));
    const bool scaled = overlay && f.style == GradientType::Linear && f.scale != 1;
    const double half = chordOf(a) * (scaled ? 1 : scale) / 2;
    const double dx = std::cos(a) * half, dy = -std::sin(a) * half;
    const auto snap = [](double v) { return std::floor(v + 1e-4); };
    double ex = snap(cx + dx), ey = snap(cy + dy);
    double sx = cx, sy = cy, mx = cx, my = cy;
    if (f.style != GradientType::Reflected) {
        sx = snap(cx - dx);
        sy = snap(cy - dy);
        mx = (sx + ex) / 2;
        my = (sy + ey) / 2;
    }
    if (scaled) {
        const double hx = std::trunc((ex - mx) * scale), hy = std::trunc((ey - my) * scale);
        sx = mx - hx;
        sy = my - hy;
        ex = mx + hx;
        ey = my + hy;
    }
    const double vx = ex - sx, vy = ey - sy, len = std::hypot(vx, vy);
    if (len < 0.5) return out;
    const double a2 = std::atan2(-vy, vx);
    const double span = f.style == GradientType::Reflected ? 2 * len : len;
    out.angle = static_cast<float>(a2 * 180 / 3.141592653589793);
    out.scale = static_cast<float>(span / chordOf(a2));
    out.ox = static_cast<float>((mx - (frame.x + w / 2)) / w);
    out.oy = static_cast<float>((my - (frame.y + h / 2)) / h);
    return out;
}

} // namespace

float fillDither(int x, int y)
{
    // Bruit fixe par position, sans motif visible (dither_noise de PhotoCraft)
    uint32_t h = static_cast<uint32_t>(x) * 0x9E3779B1u ^ static_cast<uint32_t>(y) * 0x85EBCA77u;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    return static_cast<float>(h & 0xFFFF) / 65536.0f - 0.5f;
}

float fillGradientPosition(const FillContent& f, Rect frame, float x, float y, bool overlay)
{
    overlay = overlay && std::max(1, frame.w) % 2 == 0 && std::max(1, frame.h) % 2 == 0;
    const Layout L = layout(f, frame, overlay);
    const float w = static_cast<float>(std::max(1, frame.w)), h = static_cast<float>(std::max(1, frame.h));
    // Retirer l’origine avant de calculer le centre fractionnaire d’un petit masque éloigné.
    const float cx = w / 2 + L.ox * w, cy = h / 2 + L.oy * h;
    const float a = L.angle * kPi / 180, s = std::sin(a), c = std::cos(a);
    // Radial, angle et losange d'une incrustation lisent eux aussi le coin haut gauche du pixel
    const bool atCorner = overlay && f.style != GradientType::Linear && f.style != GradientType::Reflected;
    const float dx = (x - frame.x) - cx - (atCorner ? 0.5f : 0), dy = (y - frame.y) - cy - (atCorner ? 0.5f : 0);
    const float along = dx * c - dy * s, across = dx * s + dy * c;
    auto [chord, len] = gradientUnits(L.angle, w, h);
    chord *= std::max(1e-3f, L.scale);
    len *= std::max(1e-3f, L.scale);
    // Linéaire et réfléchi lisent le coin haut gauche du pixel, un demi-pixel avant son centre
    const float corner = 0.5f * (c - s);
    const float ratio = validGradientRatio(f.aspectRatio);
    const float minor = across * ratio;
    float t = 0;
    switch (f.style) {
    case GradientType::Linear: t = (along - corner) / chord + 0.5f; break;
    case GradientType::Reflected: t = std::abs((along - corner) / (chord / 2)); break;
    case GradientType::Radial:
        t = std::sqrt(ratio == 1 ? dx * dx + dy * dy : along * along + minor * minor) / (len / 2);
        break;
    case GradientType::Diamond: t = (std::abs(along) + std::abs(minor)) / (overlay ? std::max(len / 2 - 1, 0.5f) : len / 2); break;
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

std::optional<std::array<int, 2>> quarterTurnTexel(const FillContent& f, int x, int y)
{
    if (f.align || f.patternX != 0 || f.patternY != 0 || f.scale != 1 || std::abs(f.patternAngle) != 90 || f.patternWidth <= 0 || f.patternHeight <= 0) return std::nullopt;
    const bool left = f.patternAngle > 0; // lit la largeur à rebours ; à −90°, la hauteur
    std::array<int, 2> t = left ? std::array{-y, x} : std::array{y, -x};
    const std::array<int, 2> size{f.patternWidth, f.patternHeight};
    const size_t reversed = left ? 0 : 1, forward = 1 - reversed;
    for (size_t k = 0; k < 2; ++k) t[k] = ((t[k] % size[k]) + size[k]) % size[k];
    if (size[forward] % 2 == 0) {
        int& lowered = t[size[reversed] % 2 == 0 ? reversed : forward];
        if (lowered > 0) --lowered;
    }
    return t;
}

void renderFillRow(const FillContent& f, Rect frame, int x, int y, int count, uint8_t* out, bool shape)
{
    const auto put = [](uint8_t* p, std::array<float, 3> c, float bias) {
        for (int k = 0; k < 3; ++k) p[k] = static_cast<uint8_t>(std::clamp(std::lround(c[static_cast<size_t>(k)] * 255 + bias), 0L, 255L));
        p[3] = 255;
    };
    if (f.kind == FillContent::Kind::Pattern) {
        // Motif répété depuis son origine ; échelle : chaque pixel du motif couvre scale pixels (PhotoCraft, Placement)
        const int w = f.patternWidth, h = f.patternHeight;
        if (w <= 0 || h <= 0 || f.patternPixels.size() != static_cast<size_t>(w) * h * 4) {
            for (int i = 0; i < count; ++i) put(out + i * 4, {1, 1, 1}, 0);
            return;
        }
        const PatternTile sampler = PatternTile::in(nullptr, f.patternPixels, f.patternExact, w, h, f.scale, f.patternAngle);
        const double ox = (f.align ? frame.x : 0) + static_cast<double>(f.patternX), oy = (f.align ? frame.y : 0) + static_cast<double>(f.patternY);
        for (int i = 0; i < count; ++i) {
            const auto turned = shape ? std::nullopt : quarterTurnTexel(f, x + i, y);
            const std::array<float, 4> c = turned ? sampler.texel((*turned)[0], (*turned)[1]) : sampler.at(x + i + 0.5 - ox, y + 0.5 - oy);
            for (size_t k = 0; k < 4; ++k) out[static_cast<size_t>(i) * 4 + k] = static_cast<uint8_t>(std::clamp(std::lround(c[k] * 255), 0L, 255L));
        }
        return;
    }
    if (f.kind != FillContent::Kind::Gradient || f.stops.empty()) {
        // Couleur unie
        const std::array<float, 3> c = f.kind == FillContent::Kind::Solid ? f.color : std::array<float, 3>{1, 1, 1};
        for (int i = 0; i < count; ++i) put(out + i * 4, c, 0);
        return;
    }
    // Les arrêts cuits selon la méthode, le lissage et les milieux (tels quels en Classique sans lissage)
    const auto stops = bakeGradientColors(f.stops, f.midpoints, f.smoothness, f.method);
    const auto alphas = f.opacity.empty() ? std::vector<std::pair<float, float>>{{0.0f, 1.0f}}
                        : shape            ? bakeGradientOpacity(f.opacity, f.opacityMidpoints, f.smoothness, f.method)
                                           : bakeFillOpacity(f.opacity, f.opacityMidpoints, f.smoothness, f.method);
    const auto alphaAt = [&alphas](float t) {
        if (t <= alphas.front().first) return alphas.front().second;
        for (size_t k = 1; k < alphas.size(); ++k)
            if (t <= alphas[k].first) {
                const float span = alphas[k].first - alphas[k - 1].first;
                return alphas[k - 1].second + (alphas[k].second - alphas[k - 1].second) * (span > 0 ? (t - alphas[k - 1].first) / span : 0);
            }
        return alphas.back().second;
    };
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
        const float bias = f.dither ? fillDither(x + i, y) : 0;
        put(out + i * 4, c, bias);
        if (f.opacity.empty()) continue;
        const auto a = static_cast<uint8_t>(std::clamp(std::lround(alphaAt(t) * 255), 0L, 255L));
        for (int k = 0; k < 4; ++k) out[i * 4 + k] = mul255(out[i * 4 + k], a);
    }
}

void turnGradients(Layer& l, double a, double b, double c, double d)
{
    const auto turn = [&](std::shared_ptr<const FillContent>& fill) {
        if (!fill || fill->kind != FillContent::Kind::Gradient) return;
        auto f = std::make_shared<FillContent>(*fill);
        const double r = f->angle * std::numbers::pi / 180, dx = std::cos(r), dy = -std::sin(r); // y vers le bas
        const double nx = a * dx + c * dy, ny = b * dx + d * dy;
        if (std::abs(nx) >= 1e-9 || std::abs(ny) >= 1e-9) {
            double out = std::atan2(-ny, nx) * 180 / std::numbers::pi;
            if (std::abs(out - std::round(out)) < 1e-4) out = std::round(out); // un angle entier le reste
            if (out <= -180) out += 360;
            if (std::abs(std::remainder(out - f->angle, 360)) >= 1e-3) f->angle = static_cast<float>(out);
        }
        if (f->style == GradientType::Angle && a * d - b * c < 0) f->reverse = !f->reverse; // il balaie dans l'autre sens
        // Le centre, une fraction du cadre : seul le sens de chaque axe compte, le cadre change déjà de taille
        const double u = std::hypot(a, b), v = std::hypot(c, d), x = f->offsetX, y = f->offsetY;
        if (u >= 1e-9 && v >= 1e-9) {
            f->offsetX = static_cast<float>(a / u * x + c / v * y);
            f->offsetY = static_cast<float>(b / u * x + d / v * y);
        }
        if (encodeFill(*f) != encodeFill(*fill)) fill = std::move(f);
    };
    const bool shown = l.showsFillRendering();
    turn(l.fill);
    if (shown) l.fillRendering = std::make_shared<const Layer::FillRendering>(Layer::FillRendering{l.fill, l.fillRendering->pixels});
    if (l.stroke) turn(l.stroke->paint);
}

void setFillGradient(FillContent& f, const GradientPreset& preset, std::array<float, 3> foreground, std::array<float, 3> background)
{
    f.kind = FillContent::Kind::Gradient;
    f.stops.clear();
    for (const auto& c : preset.colors)
        f.stops.emplace_back(c.location, c.source == GradientPreset::Source::Foreground   ? foreground
                                         : c.source == GradientPreset::Source::Background ? background
                                                                                          : c.rgb);
    f.midpoints = preset.colorMidpoints;
    // Seule la rangée par défaut est implicite. Des arrêts opaques peuvent avoir été ajoutés ou déplacés.
    const bool opaque = preset.opacity.size() == 2 && preset.opacity.front().first == 0 && preset.opacity.back().first == 1 &&
                        preset.opacity.front().second == 1 && preset.opacity.back().second == 1 &&
                        (preset.opacityMidpoints.empty() || preset.opacityMidpoints.front() == 0.5f);
    f.opacity = opaque ? std::vector<std::pair<float, float>>{} : preset.opacity;
    f.opacityMidpoints = opaque ? std::vector<float>{} : preset.opacityMidpoints;
    f.smoothness = preset.smoothness;
}

GradientPreset fillGradientPreset(const FillContent& f)
{
    GradientPreset g;
    for (const auto& [t, c] : f.stops) g.colors.push_back({t, GradientPreset::Source::Rgb, c});
    g.colorMidpoints = f.midpoints;
    g.opacity = f.opacity;
    g.opacityMidpoints = f.opacityMidpoints;
    g.smoothness = f.smoothness;
    return g;
}

void toneFillGradient(FillContent& f, const DocumentColor& c, const FillContent* before)
{
    if (f.kind != FillContent::Kind::Gradient) return;
    const std::shared_ptr<const ColorTransform> tones = patternGrayTransform(c);
    if (!tones) return;
    static const std::vector<std::pair<float, std::array<float, 3>>> kNone;
    const auto& kept = before && before->kind == FillContent::Kind::Gradient ? before->stops : kNone;
    const auto shown = [](const std::array<float, 3>& v) { // ce que l'éditeur montre et rend
        std::array<long, 3> o{};
        for (size_t i = 0; i < 3; ++i) o[i] = std::lround(std::clamp(v[i], 0.f, 1.f) * 255);
        return o;
    };
    // Dans l'ordre : la même couleur, puis celle qui se montre pareille à la même place, puis la première qui se montre pareille
    const auto known = [&](float at, const std::array<float, 3>& v) -> const std::array<float, 3>* {
        for (const auto& [t, k] : kept)
            if (k == v) return &k;
        const std::array<float, 3>* first = nullptr;
        for (const auto& [t, k] : kept) {
            if (shown(k) != shown(v)) continue;
            if (t == at) return &k;
            if (!first) first = &k;
        }
        return first;
    };
    for (auto& [t, v] : f.stops) {
        if (const auto* k = known(t, v)) {
            v = *k;
            continue;
        }
        const std::array<float, 3> g = grayTone(*tones, v);
        if (g != v) v.fill(std::round(g[0] * 255) / 255);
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
    // Puis les arrêts de transparence et leurs milieux
    const bool pattern = f.kind == FillContent::Kind::Pattern;
    const float ratio = validGradientRatio(f.aspectRatio);
    const bool moved = f.kind == FillContent::Kind::Gradient && (f.offsetX != 0 || f.offsetY != 0 || ratio != 1);
    // Des encres exactes viennent en dernier : tout ce qui les précède est alors écrit
    const auto& inks = f.inks.all();
    const bool gradient = f.kind == FillContent::Kind::Gradient, inked = !pattern && !inks.empty();
    if (!f.opacity.empty() || pattern || moved || inked) {
        u32(o, static_cast<uint32_t>(f.opacity.size()));
        for (const auto& [t, a] : f.opacity) {
            f32(o, t);
            f32(o, a);
        }
        u32(o, static_cast<uint32_t>(f.opacityMidpoints.size()));
        for (float m : f.opacityMidpoints) f32(o, m);
    }
    // Puis la place du motif
    if (pattern)
        for (float v : {f.patternAngle, f.patternX, f.patternY}) f32(o, v);
    // et ses valeurs exactes
    if (pattern && f.patternExact) {
        const std::vector<uint8_t> exact = encodeClip(*f.patternExact);
        u32(o, static_cast<uint32_t>(exact.size()));
        o.insert(o.end(), exact.begin(), exact.end());
    }
    // ou le centre du dégradé
    if (moved || (inked && gradient)) {
        for (float v : {f.offsetX, f.offsetY}) f32(o, v);
        if (ratio != 1 || inked) f32(o, ratio);
    }
    if (inked) {
        u32(o, static_cast<uint32_t>(inks.size()));
        for (const auto& [rgb, cmyk] : inks) {
            for (float v : rgb) f32(o, v);
            for (float v : cmyk) f32(o, v);
        }
    }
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
    const bool pattern = c.kind == FillContent::Kind::Pattern;
    if (pattern) c.align = false; // fichier d'avant la place du motif : il partait toujours de l'origine du document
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
            if (ok && end - p >= 8) {
                std::vector<std::pair<float, float>> stops;
                for (uint32_t k = u(); ok && k > 0 && stops.size() < 4096; --k) {
                    const float t = std::clamp(f(), 0.0f, 1.0f);
                    stops.emplace_back(t, std::clamp(f(), 0.0f, 1.0f));
                }
                std::vector<float> between;
                for (uint32_t k = u(); ok && k > 0 && between.size() < 4096; --k) between.push_back(std::clamp(f(), 0.05f, 0.95f));
                if (ok && std::is_sorted(stops.begin(), stops.end(), [](const auto& a, const auto& b) { return a.first < b.first; })) {
                    c.opacity = std::move(stops);
                    c.opacityMidpoints = std::move(between);
                }
                if (ok && c.kind == FillContent::Kind::Gradient && end - p >= 8) {
                    const float x = f(), y = f();
                    if (ok) c.offsetX = std::clamp(x, -100.0f, 100.0f), c.offsetY = std::clamp(y, -100.0f, 100.0f);
                    if (ok && end - p >= 4) c.aspectRatio = validGradientRatio(f());
                }
                if (ok && !pattern && end - p >= 4)
                    for (uint32_t k = u(); ok && k > 0 && c.inks.all().size() < 4098; --k) {
                        ExactInks::Rgb rgb{};
                        ExactInks::Cmyk cmyk{};
                        for (float& v : rgb) v = f();
                        for (float& v : cmyk) v = std::clamp(f(), 0.0f, 1.0f);
                        if (ok) c.inks.add(rgb, cmyk);
                    }
                if (ok && pattern && end - p >= 12) {
                    const float angle = f(), x = f(), y = f();
                    if (ok) {
                        c.patternAngle = std::clamp(angle, -180.0f, 180.0f);
                        c.patternX = std::clamp(x, -1e7f, 1e7f);
                        c.patternY = std::clamp(y, -1e7f, 1e7f);
                        c.align = flags & 4;
                    }
                    if (const uint32_t bytes = ok && end - p > 4 ? u() : 0; bytes && bytes <= static_cast<size_t>(end - p)) {
                        c.patternExact = decodeClip(p, bytes);
                        if (c.patternExact && (c.patternExact->size.w != c.patternWidth || c.patternExact->size.h != c.patternHeight)) c.patternExact = nullptr;
                    }
                }
            }
        }
        ok = true; // une fin illisible n'empêche pas le remplissage
    }
    return c;
}

} // namespace img

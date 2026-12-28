#include "livegradient.h"

#include "document.h"
#include "geometry.h"

#include <algorithm>
#include <cmath>

namespace img {

namespace {

constexpr double kPi = 3.141592653589793;
constexpr double kMinLength = 0.5; // longueur la plus courte d'une ligne (PhotoCraft, MIN_LEN)

std::pair<double, double> frameDims(Rect frame) { return {std::max(1, frame.w), std::max(1, frame.h)}; }

// Corde du cadre par son centre et norme d'ellipse selon l'angle (PhotoCraft, gradient_units)
std::pair<double, double> units(double angle, double w, double h)
{
    const double a = angle * kPi / 180, s = std::sin(a), c = std::cos(a);
    const double len = std::max(1.0, std::sqrt((c * w) * (c * w) + (s * h) * (s * h)));
    const double chord = std::max(1.0, std::min(w / std::max(std::abs(c), 1e-6), h / std::max(std::abs(s), 1e-6)));
    return {chord, len};
}

// Portée du dégradé depuis son centre à l'échelle 1 : la corde entière en linéaire, sa moitié en réfléchi, le rayon
// pour les autres (PhotoCraft, unit_reach)
double unitReach(GradientType style, double angle, Rect frame)
{
    const auto [w, h] = frameDims(frame);
    const auto [chord, len] = units(angle, w, h);
    switch (style) {
    case GradientType::Linear: return chord;
    case GradientType::Reflected: return chord / 2;
    default: return len / 2;
    }
}

GradientLine handlesOf(GradientType style, double angle, double scale, double ox, double oy, Rect frame)
{
    const auto [w, h] = frameDims(frame);
    const double cx = frame.x + w / 2 + ox * w, cy = frame.y + h / 2 + oy * h;
    const double a = angle * kPi / 180, dx = std::cos(a), dy = -std::sin(a);
    const double reach = unitReach(style, angle, frame) * std::max(1e-3, scale);
    if (style == GradientType::Linear) {
        const double half = reach / 2;
        return {{cx - dx * half, cy - dy * half}, {cx + dx * half, cy + dy * half}};
    }
    return {{cx, cy}, {cx + dx * reach, cy + dy * reach}};
}

struct Placement {
    double angle, scale, ox, oy;
};

// PhotoCraft, from_handles
Placement fromHandles(GradientType style, GradientPoint from, GradientPoint to, Rect frame, double fallbackAngle)
{
    const double dx = to[0] - from[0], dy = to[1] - from[1];
    double len = std::hypot(dx, dy);
    const double angle = len > 1e-4 ? std::atan2(-dy, dx) * 180 / kPi : fallbackAngle;
    len = std::max(len, kMinLength);
    const GradientPoint c = style == GradientType::Linear ? GradientPoint{(from[0] + to[0]) / 2, (from[1] + to[1]) / 2} : from;
    const auto [w, h] = frameDims(frame);
    return {angle, len / unitReach(style, angle, frame), (c[0] - frame.x - w / 2) / w, (c[1] - frame.y - h / 2) / h};
}

GradientPoint pixelCentre(GradientPoint p) { return {std::floor(p[0]) + 0.5, std::floor(p[1]) + 0.5}; }

} // namespace

GradientLine gradientHandles(const FillContent& f, Rect frame) { return handlesOf(f.style, f.angle, f.scale, f.offsetX, f.offsetY, frame); }

void placeGradient(FillContent& f, Rect frame, std::optional<GradientPoint> from, std::optional<GradientPoint> to)
{
    const GradientLine cur = gradientHandles(f, frame);
    const GradientPoint f0 = from.value_or(cur.start), t0 = to.value_or(cur.end);
    const Placement p = fromHandles(f.style, f0, t0, frame, f.angle);
    const double scale = std::clamp(p.scale, double(kLiveGradientScaleMin), double(kLiveGradientScaleMax));
    f.angle = static_cast<float>(p.angle);
    f.scale = static_cast<float>(scale);
    double ox = p.ox, oy = p.oy;
    // Au-delà de l'échelle permise, l'extrémité tirée s'arrête et l'autre reste où elle est (PhotoCraft #1243) : le
    // linéaire se centre sur son milieu, l'échelle bornée déplacerait sinon les deux bouts
    if (from.has_value() != to.has_value() && scale != p.scale) {
        const GradientLine now = handlesOf(f.style, p.angle, scale, ox, oy, frame);
        const GradientPoint pin = from ? t0 : f0, at = from ? now.end : now.start;
        const auto [w, h] = frameDims(frame);
        ox += (pin[0] - at[0]) / w;
        oy += (pin[1] - at[1]) / h;
    }
    f.offsetX = static_cast<float>(ox);
    f.offsetY = static_cast<float>(oy);
}

void placeGradientExactly(FillContent& f, Rect frame, GradientPoint from, GradientPoint to)
{
    const Placement p = fromHandles(f.style, from, to, frame, f.angle);
    f.angle = static_cast<float>(p.angle);
    f.scale = static_cast<float>(p.scale);
    f.offsetX = static_cast<float>(p.ox);
    f.offsetY = static_cast<float>(p.oy);
}

FillContent liveGradientFill(const GradientPreset& preset, std::array<float, 3> foreground, std::array<float, 3> background, GradientType style,
                             bool reverse, bool dither, Rect canvas, GradientPoint from, GradientPoint to, GradientMethod method)
{
    FillContent f;
    setFillGradient(f, preset, foreground, background);
    // Méthode Lisse, sans lissage : sa courbe de couleur n'en dépend pas ; les autres l'ont en entier (PhotoCraft, with_method)
    f.method = method;
    f.smoothness = method == GradientMethod::Smooth ? 0.f : 1.f;
    f.style = style;
    f.reverse = reverse;
    f.dither = dither;
    f.align = false;
    if (style == GradientType::Angle) {
        from = pixelCentre(from);
        to = pixelCentre(to);
    }
    const Placement p = fromHandles(style, from, to, canvas, 0);
    f.angle = static_cast<float>(p.angle);
    f.scale = static_cast<float>(std::clamp(p.scale, double(kLiveGradientScaleMin), double(kLiveGradientScaleMax)));
    f.offsetX = static_cast<float>(p.ox);
    f.offsetY = static_cast<float>(p.oy);
    return f;
}

int liveGradientConvertTarget(const Document& d)
{
    const int i = d.activeOrNone();
    if (i < 0 || i >= d.layerCount() || d.selectedLayers().size() > 1) return -1;
    const Layer& l = d.layer(i);
    // Un calque de pixels simple : ni groupe, ni réglage, ni remplissage, ni texte, ni objet dynamique, ni arrière-plan
    if (!l.hasPixels() || l.text || l.smart || l.shape || l.frame || l.background || l.artboard) return -1;
    if (l.video) return -1; // vide à cette image, un calque vidéo peut avoir des pixels sur les autres
    // Un verrou ou un groupe masqué autour du calque compte comme le sien
    if (l.allLocks() != 0 || !d.shown(i) || l.mask || l.vmask) return -1;
    return contentBounds(l).empty() ? i : -1;
}

std::vector<LiveStop> liveStops(const FillContent& f, bool opacity)
{
    std::vector<LiveStop> v;
    if (opacity) {
        if (f.opacity.empty()) return {{0, {0, 0, 0}}, {1, {0, 0, 0}}};
        v.reserve(f.opacity.size());
        for (size_t i = 0; i < f.opacity.size(); ++i) {
            const auto [t, alpha] = f.opacity[i];
            const float g = 1 - alpha;
            v.push_back({t, {g, g, g}, i < f.opacityMidpoints.size() ? f.opacityMidpoints[i] : 0.5f, alpha});
        }
    } else {
        v.reserve(f.stops.size());
        for (size_t i = 0; i < f.stops.size(); ++i) v.push_back({f.stops[i].first, f.stops[i].second, i < f.midpoints.size() ? f.midpoints[i] : 0.5f});
    }
    std::stable_sort(v.begin(), v.end(), [](const LiveStop& a, const LiveStop& b) { return a.location < b.location; });
    return v;
}

void setLiveStops(FillContent& f, std::vector<LiveStop> stops, bool opacity)
{
    std::stable_sort(stops.begin(), stops.end(), [](const LiveStop& a, const LiveStop& b) { return a.location < b.location; });
    if (opacity) f.opacity.clear();
    else f.stops.clear();
    auto& mids = opacity ? f.opacityMidpoints : f.midpoints;
    mids.clear();
    for (size_t i = 0; i < stops.size(); ++i) {
        if (opacity) f.opacity.emplace_back(stops[i].location, stops[i].opacity);
        else f.stops.emplace_back(stops[i].location, stops[i].color);
        if (i + 1 < stops.size()) mids.push_back(stops[i].midpoint);
    }
    if (std::all_of(mids.begin(), mids.end(), [](float v) { return std::abs(v - 0.5f) < 1e-6f; })) mids.clear();
}

float roundStopLocation(float t)
{
    if (!std::isfinite(t)) t = 0;
    return std::round(std::clamp(t, 0.0f, 1.0f) * 1000) / 1000;
}

namespace {
int insertStop(FillContent& f, LiveStop stop, bool opacity)
{
    std::vector<LiveStop> v = liveStops(f, opacity);
    if (v.size() >= 1024) return -1;
    const auto at = std::partition_point(v.begin(), v.end(), [&](const LiveStop& s) { return s.location <= stop.location; });
    const int i = static_cast<int>(at - v.begin());
    v.insert(at, stop);
    if (i > 0) v[static_cast<size_t>(i - 1)].midpoint = 0.5f;
    setLiveStops(f, std::move(v), opacity);
    return i;
}
} // namespace

int addLiveStop(FillContent& f, float t, std::array<float, 3> color)
{
    return insertStop(f, {std::isfinite(t) ? std::clamp(t, 0.f, 1.f) : 0.f, color}, false);
}

int addLiveOpacityStop(FillContent& f, float t)
{
    t = std::isfinite(t) ? std::clamp(t, 0.f, 1.f) : 0.f;
    const float alpha = f.opacity.empty() ? 1.f : sampleGradient(resolveGradient(fillGradientPreset(f), {}, {}, f.method), t)[3];
    return insertStop(f, {t, {}, 0.5f, alpha}, true);
}

bool setLiveStopOpacity(FillContent& f, int i, float value)
{
    auto stops = liveStops(f, true);
    if (!std::isfinite(value) || i < 0 || i >= static_cast<int>(stops.size())) return false;
    value = std::clamp(value, 0.f, 1.f);
    if (stops[static_cast<size_t>(i)].opacity == value) return true;
    stops[static_cast<size_t>(i)].opacity = value;
    setLiveStops(f, std::move(stops), true);
    return true;
}

int moveLiveStop(FillContent& f, int i, float t, bool opacity)
{
    std::vector<LiveStop> v = liveStops(f, opacity);
    if (i < 0 || i >= static_cast<int>(v.size())) return i;
    t = std::isfinite(t) ? std::clamp(t, 0.0f, 1.0f) : 0;
    LiveStop s = v[static_cast<size_t>(i)];
    v.erase(v.begin() + i);
    const float from = s.location;
    s.location = t;
    // craft, stops::relocate : vers la droite, avant les arrêts de même position ; vers la gauche, après
    int at = i;
    if (t > from) at = static_cast<int>(std::partition_point(v.begin(), v.end(), [t](const LiveStop& x) { return x.location < t; }) - v.begin());
    else if (t < from) at = static_cast<int>(std::partition_point(v.begin(), v.end(), [t](const LiveStop& x) { return x.location <= t; }) - v.begin());
    v.insert(v.begin() + at, s);
    setLiveStops(f, std::move(v), opacity); // le tri stable conserve les égalités ci-dessus
    return at;
}

bool removeLiveStop(FillContent& f, int i, bool opacity)
{
    std::vector<LiveStop> v = liveStops(f, opacity);
    if (i < 0 || i >= static_cast<int>(v.size()) || v.size() <= 2) return false;
    v.erase(v.begin() + i);
    setLiveStops(f, std::move(v), opacity);
    return true;
}

bool setLiveMidpoint(FillContent& f, int i, float m)
{
    std::vector<LiveStop> v = liveStops(f);
    if (i < 0 || i + 1 >= static_cast<int>(v.size())) return false;
    v[static_cast<size_t>(i)].midpoint = std::isfinite(m) ? std::clamp(m, 0.05f, 0.95f) : 0.5f;
    setLiveStops(f, v);
    return true;
}

std::optional<float> liveMidpointLocation(const FillContent& f, int i)
{
    const std::vector<LiveStop> v = liveStops(f);
    if (i < 0 || i + 1 >= static_cast<int>(v.size())) return std::nullopt;
    const LiveStop &a = v[static_cast<size_t>(i)], &b = v[static_cast<size_t>(i + 1)];
    if (b.location - a.location <= 0.001f) return std::nullopt; // craft, MIN_MIDPOINT_GAP
    return a.location + a.midpoint * (b.location - a.location);
}

bool setLiveStopColor(FillContent& f, int i, std::array<float, 3> color)
{
    std::vector<LiveStop> v = liveStops(f);
    if (i < 0 || i >= static_cast<int>(v.size())) return false;
    v[static_cast<size_t>(i)].color = color;
    setLiveStops(f, v);
    return true;
}

GradientPoint gradientRatioHandle(GradientLine line, float ratio)
{
    const double r = validGradientRatio(ratio);
    return {line.start[0] + (line.end[1] - line.start[1]) / r, line.start[1] - (line.end[0] - line.start[0]) / r};
}

float gradientRatioAt(GradientLine line, GradientPoint pointer)
{
    const double dx = line.end[0] - line.start[0], dy = line.end[1] - line.start[1];
    const double square = dx * dx + dy * dy;
    const double projected = (pointer[0] - line.start[0]) * dy - (pointer[1] - line.start[1]) * dx;
    if (!std::isfinite(square) || square <= 1e-20 || !std::isfinite(projected)) return 1;
    return static_cast<float>(square / std::clamp(projected, square / kMaxGradientRatio, square));
}

GradientLine turnGradientLine(GradientLine line, double degrees)
{
    const double a = degrees * kPi / 180, s = std::sin(a), c = std::cos(a);
    const double dx = line.end[0] - line.start[0], dy = line.end[1] - line.start[1];
    return {line.start, {line.start[0] + dx * c - dy * s, line.start[1] + dx * s + dy * c}};
}

std::pair<double, double> projectOnLine(GradientPoint a, GradientPoint b, GradientPoint p)
{
    const double dx = b[0] - a[0], dy = b[1] - a[1], len2 = dx * dx + dy * dy;
    const double u = len2 > 0 ? std::clamp(((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / len2, 0.0, 1.0) : 0.0;
    return {u, std::hypot(a[0] + dx * u - p[0], a[1] + dy * u - p[1])};
}

} // namespace img

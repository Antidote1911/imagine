#include "lens.h"
#include <map>

#include "nativepixels.h"
#include "parallel.h"
#include "translate.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

namespace img {

namespace {

std::array<float, 4> catmullRom(float t)
{
    const float t2 = t * t, t3 = t2 * t;
    return {-0.5f * t3 + t2 - 0.5f * t, 1.5f * t3 - 2.5f * t2 + 1.0f, -1.5f * t3 + 2.0f * t2 + 0.5f * t, 0.5f * t3 - 0.5f * t2};
}

} // namespace

LensProfile genericLensProfile(double focal)
{
    // (focale, k1, k2, v1, v2)
    static constexpr double table[7][5] = {
        {12, -0.16, 0.04, -0.60, 0.15}, {16, -0.11, 0.025, -0.50, 0.12}, {24, -0.06, 0.012, -0.38, 0.08}, {35, -0.025, 0.004, -0.28, 0.05},
        {50, 0.0, 0.0, -0.22, 0.04},    {85, 0.012, 0.0, -0.16, 0.02},   {200, 0.02, 0.0, -0.10, 0.01},
    };
    const double f = std::clamp(focal, table[0][0], table[6][0]);
    int k = 5;
    for (int i = 0; i < 6; ++i)
        if (f <= table[i + 1][0]) {
            k = i;
            break;
        }
    const auto& a = table[k];
    const auto& b = table[k + 1];
    // Interpolation sur le logarithme de la focale
    const double t = (std::log(f) - std::log(a[0])) / (std::log(b[0]) - std::log(a[0]));
    const auto l = [t](double x, double y) { return x + (y - x) * t; };
    LensProfile p;
    p.name = img::arg(img::translate("core", "Objectif générique (%1 mm équivalent)"), std::format("{:.0f}", focal));
    p.k1 = l(a[1], b[1]);
    p.k2 = l(a[2], b[2]);
    p.vignette = {l(a[3], b[3]), l(a[4], b[4]), 0.0};
    return p;
}

double LensModel::radiusSquared(std::array<double, 2> p, Rect f) const
{
    const double d = std::max({1, f.w, f.h});
    const double x = (p[0] - f.x - center[0] * f.w) / (d * focal[0]);
    const double y = (p[1] - f.y - center[1] * f.h) / (d * focal[1]);
    return x * x + y * y;
}

std::array<double, 2> LensModel::map(std::array<double, 2> p, Rect f) const
{
    const double d = std::max({1, f.w, f.h});
    const double cx = f.x + center[0] * f.w, cy = f.y + center[1] * f.h;
    const double x = (p[0] - cx) / (d * focal[0]), y = (p[1] - cy) / (d * focal[1]);
    if (fisheye) {
        const double dx = p[0] - cx, dy = p[1] - cy, r = std::hypot(dx, dy);
        if (!r) return {cx, cy};
        const double theta = std::atan2(r, d * std::sqrt(focal[0] * focal[1]));
        const double t = theta * theta;
        const double radius = theta * (1 + t * (radial[0] + t * (radial[1] + t * radial[2])));
        const double factor = d * scale * radius / r;
        return {cx + dx * focal[0] * factor, cy + dy * focal[1] * factor};
    }
    const double r2 = x * x + y * y;
    double k = 1 + r2 * (radial[0] + r2 * (radial[1] + r2 * radial[2]));
    if (oddRadial[0] || oddRadial[1]) k += std::sqrt(r2) * (oddRadial[0] + r2 * oddRadial[1]);
    const auto [a, b] = tangential;
    return {cx + d * focal[0] * scale * (x * k + 2 * a * x * y + b * (r2 + 2 * x * x)),
            cy + d * focal[1] * scale * (y * k + 2 * b * x * y + a * (r2 + 2 * y * y))};
}

namespace {
LensModel blendModels(const LensModel& a, const LensModel& b, double t)
{
    LensModel out = a;
    auto mix = [t](auto& dst, const auto& src) {
        for (size_t i = 0; i < dst.size(); ++i) dst[i] = std::lerp(dst[i], src[i], t);
    };
    mix(out.focal, b.focal);
    mix(out.center, b.center);
    mix(out.radial, b.radial);
    mix(out.oddRadial, b.oddRadial);
    mix(out.tangential, b.tangential);
    out.scale = std::lerp(a.scale, b.scale, t);
    return out;
}

template<class T, class Get>
LensModel interpolateAxis(const std::map<double, T>& samples, double query, Get get)
{
    auto hi = samples.lower_bound(query);
    if (hi == samples.end()) return get(samples.rbegin()->second);
    if (hi == samples.begin() || hi->first == query) return get(hi->second);
    const auto lo = std::prev(hi);
    return blendModels(get(lo->second), get(hi->second), (query - lo->first) / (hi->first - lo->first));
}
} // namespace

std::optional<LensProfile> interpolateLens(const LensCalibrations& data, double focal, double fNumber, double distance)
{
    if (data.empty()) return {};
    LensProfile out;
    out.name = data.front().profile.name;
    out.make = data.front().profile.make;
    out.model = data.front().profile.model;
    out.lens = data.front().profile.lens;
    // La grille d’un profil peut être irrégulière. Chaque modèle utilise ses propres mesures,
    // notamment le vignetage, souvent renseigné pour davantage d’ouvertures que la géométrie.
    for (size_t k = 0; k < LensModelCount; ++k) {
        struct Distances {
            std::map<double, const LensModel*> measured;
            const LensModel* fallback = nullptr;
        };
        using Stops = std::map<double, Distances>;
        std::map<double, Stops> zoom;
        for (const auto& c : data) {
            if (!c.profile.models[k]) continue;
            const double axis = c.focal > 0 ? std::log(c.focal) : 0.;
            auto& samples = zoom[axis][c.aperture.value_or(0.)];
            // Une distance non renseignée ne doit pas servir de borne pour une mesure en mètres.
            if (c.distance > 0 && std::isfinite(c.distance)) samples.measured.try_emplace(std::log(c.distance), &*c.profile.models[k]);
            else if (!samples.fallback) samples.fallback = &*c.profile.models[k];
        }
        if (zoom.empty()) continue;
        out.models[k] = interpolateAxis(zoom, focal > 0 ? std::log(focal) : zoom.begin()->first, [&](const Stops& stops) {
            return interpolateAxis(stops, fNumber > 0 ? 2 * std::log2(fNumber) : stops.begin()->first, [&](const Distances& samples) {
                if (samples.measured.empty()) return *samples.fallback;
                if (!(distance > 0)) return *samples.measured.rbegin()->second;
                return interpolateAxis(samples.measured, std::log(distance), [](const LensModel* m) { return *m; });
            });
        });
    }
    return out.models[GeometryModel] ? std::optional(out) : std::nullopt;
}

bool LensCorrection::identity() const
{
    if (profile && ((correctDistortion && profile->models[GeometryModel]) ||
                    (correctCa && (profile->models[RedModel] || profile->models[BlueModel])) ||
                    (correctVignette && profile->models[VignetteModel]))) return false;
    const bool profiled = profile && ((correctDistortion && (profile->k1 || profile->k2 || profile->p1 || profile->p2)) ||
                                      (correctCa && (profile->caRed || profile->caBlue)) ||
                                      (correctVignette && (profile->vignette[0] || profile->vignette[1] || profile->vignette[2])));
    return !profiled && distortion == 0 && redCyan == 0 && greenMagenta == 0 && blueYellow == 0 && vignetteAmount == 0 && vertical == 0 &&
           horizontal == 0 && angle == 0 && scale == 100;
}

LensMap::LensMap(const LensCorrection& lc, Rect frame)
{
    c_ = {frame.x + frame.w / 2.0, frame.y + frame.h / 2.0};
    r_ = std::max(std::hypot(static_cast<double>(frame.w), static_cast<double>(frame.h)), 2.0) / 2;
    const LensProfile prof = lc.profile.value_or(LensProfile{});
    frame_ = frame;
    models_ = prof.models;
    for (auto& m : models_)
        if (m && m->halfDiagonal) m->focal.fill(r_ / std::max({1, frame.w, frame.h}));
    const bool d = lc.correctDistortion;
    if (lc.correctCa && models_[GreenModel]) models_[GeometryModel] = models_[GreenModel];
    if (!d) models_[GeometryModel].reset();
    if (!lc.correctCa) { models_[RedModel].reset(); models_[BlueModel].reset(); }
    if (!lc.correctVignette) models_[VignetteModel].reset();
    // Trapèze x' = x / (1 + h x + g y), y' = y / (1 + h x + g y), en coordonnées normalisées par r
    g_ = -lc.vertical / 100 * 0.5;
    h_ = lc.horizontal / 100 * 0.5; // une valeur positive agrandit le côté gauche (PhotoCraft #30698)
    const double a = lc.angle * std::numbers::pi / 180;
    sin_ = std::sin(a);
    cos_ = std::cos(a);
    slider_ = lc.distortion / 100;
    k1_ = d ? prof.k1 : 0;
    k2_ = d ? prof.k2 : 0;
    p1_ = d ? prof.p1 : 0;
    p2_ = d ? prof.p2 : 0;
    // Une valeur positive réduit la couche nommée (PhotoCraft #30700). Vert/magenta : réduire le vert revient à agrandir le
    // rouge et le bleu
    caR_ = (lc.correctCa ? prof.caRed : 0) + lc.redCyan * 4e-5 - lc.greenMagenta * 4e-5;
    caB_ = (lc.correctCa ? prof.caBlue : 0) + lc.blueYellow * 4e-5 - lc.greenMagenta * 4e-5;
    vig_ = lc.correctVignette ? prof.vignette : std::array<double, 3>{0, 0, 0};
    vigAmount_ = lc.vignetteAmount / 100;
    vigMid_ = std::clamp(lc.vignetteMidpoint, 0.0, 100.0) / 100;
    scale_ = std::clamp(lc.scale / 100, 0.05, 20.0);
}

std::optional<LensSample> LensMap::sample(double x, double y) const
{
    // Échelle et rotation défaites (autour du centre)
    const double dx = (x - c_[0]) / scale_, dy = (y - c_[1]) / scale_;
    const double rx = cos_ * dx + sin_ * dy, ry = -sin_ * dx + cos_ * dy;
    // Trapèze défait
    const double nx = rx / r_, ny = ry / r_;
    const double w = -h_ * nx - g_ * ny + 1;
    if (w <= 0.05) return std::nullopt;
    const double ux = nx / w, uy = ny / w;
    // Déformation de l'objectif (Brown–Conrady)
    const double r2 = ux * ux + uy * uy;
    const double radial = 1 + slider_ * (1 - r2) + k1_ * r2 + k2_ * r2 * r2;
    const double sx = ux * radial + 2 * p1_ * ux * uy + p2_ * (r2 + 2 * ux * ux);
    const double sy = uy * radial + p1_ * (r2 + 2 * uy * uy) + 2 * p2_ * ux * uy;
    const auto toPx = [&](double k) { return std::array<double, 2>{c_[0] + sx * k * r_, c_[1] + sy * k * r_}; };
    // Vignetage sur le rayon de la source
    const double rs2 = sx * sx + sy * sy;
    const double falloff = std::max(1 + vig_[0] * rs2 + vig_[1] * rs2 * rs2 + vig_[2] * rs2 * rs2 * rs2, 0.05);
    const double start = (1 - vigMid_) * 0.9;
    const double t = std::clamp((std::sqrt(rs2) - start) / (1 - start + 1e-9), 0.0, 1.0);
    const double ramp = t * t * (3 - 2 * t);
    const double gain = std::pow(2.0, vigAmount_ * 1.5 * ramp) / falloff;
    LensSample s{toPx(1), toPx(1 + caR_), toPx(1 + caB_), static_cast<float>(gain)};
    if (const auto& m = models_[GeometryModel]) {
        s.p = m->map(s.p, frame_);
        s.pr = m->map(s.pr, frame_);
        s.pb = m->map(s.pb, frame_);
    }
    if (const auto& m = models_[RedModel]) s.pr = m->map(s.pr, frame_);
    if (const auto& m = models_[BlueModel]) s.pb = m->map(s.pb, frame_);
    if (const auto& m = models_[VignetteModel]) {
        const double q = m->radiusSquared(s.p, frame_);
        const auto [a, b, c] = m->radial;
        const double response = 1 + q * (a + q * (b + q * c));
        // Certaines courbes Lensfun passent sous zéro hors du cercle utile.
        // Dans cette zone, le bord reste noir au lieu d'être amplifié vingt fois.
        if (m->halfDiagonal && response <= 0) s.gain = 0;
        else s.gain /= static_cast<float>(std::max(.05, response));
    }
    for (double v : {s.p[0], s.p[1], s.pr[0], s.pr[1], s.pb[0], s.pb[1]})
        if (!std::isfinite(v) || std::abs(v) > 1e9) return std::nullopt;
    return s;
}

double lensAutoScale(const LensCorrection& lc, Rect frame)
{
    if (frame.w < 2 || frame.h < 2) return lc.scale;
    const auto covers = [&](double scale) {
        LensCorrection c = lc;
        c.scale = scale;
        const LensMap m(c, frame);
        // Chaque centre de pixel du bord doit lire au moins un demi-pixel dans le cadre
        const double x0 = frame.x + 0.5, y0 = frame.y + 0.5, x1 = frame.right() - 0.5, y1 = frame.bottom() - 0.5;
        // Une frange réglée à la main peut tirer une couche en deçà du bord : les trois comptent alors
        const bool fringe = lc.redCyan != 0 || lc.blueYellow != 0 || lc.greenMagenta != 0;
        const auto within = [&](const std::array<double, 2>& p) { return p[0] >= x0 && p[0] <= x1 && p[1] >= y0 && p[1] <= y1; };
        const auto inside = [&](double x, double y) {
            const auto s = m.sample(x, y);
            return s && within(s->p) && (!fringe || (within(s->pr) && within(s->pb)));
        };
        for (int i = 0; i < frame.w; ++i)
            if (!inside(x0 + i, y0) || !inside(x0 + i, y1)) return false;
        for (int j = 0; j < frame.h; ++j)
            if (!inside(x0, y0 + j) || !inside(x1, y0 + j)) return false;
        // Très loin, une forte déformation revient vers le centre : le bord peut lire dans le cadre, et un anneau à l'intérieur non
        static constexpr int kGrid = 64;
        for (int j = 1; j < kGrid; ++j)
            for (int i = 1; i < kGrid; ++i)
                if (!inside(x0 + (x1 - x0) * i / kGrid, y0 + (y1 - y0) * j / kGrid)) return false;
        return true;
    };
    if (covers(lc.scale)) return lc.scale; // la mise à l'échelle auto ne fait qu'agrandir
    double lo = lc.scale, hi = lc.scale;
    while (!covers(hi) && hi < 400) hi *= 1.25;
    for (int i = 0; i < 30; ++i) {
        const double mid = (lo + hi) / 2;
        (covers(mid) ? hi : lo) = mid;
    }
    return hi;
}

double straightenAngle(std::array<double, 2> a, std::array<double, 2> b)
{
    const double deg = std::atan2(b[1] - a[1], b[0] - a[0]) * 180 / std::numbers::pi;
    const double target = std::round(deg / 90) * 90; // le multiple de 90° le plus proche
    return -(deg - target);
}

void lensCorrectPremul(const float* src, int w, int h, const LensCorrection& lc, float* dst, const LensPixels& pixels)
{
    const Rect frame{0, 0, w, h};
    const LensMap map(lc, frame);
    const double fx0 = 0, fy0 = 0, fx1 = w, fy1 = h;
    const float gray = lc.edge == LensEdge::White ? 1.0f : 0.0f;
    const std::array<float, 3> edgeColor = pixels.edge.value_or(std::array{gray, gray, gray});
    const bool solid = lc.edge == LensEdge::Black || lc.edge == LensEdge::White;
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int x = 0; x < w; ++x) {
            float* o = dst + (static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4;
            const auto s = map.sample(x + 0.5, y + 0.5);
            if (!s) {
                for (size_t c = 0; c < 3; ++c) o[c] = solid ? edgeColor[c] : 0.0f;
                o[3] = solid ? 1.0f : 0.0f;
                continue;
            }
            // Bicubique sur les pixels prémultipliés, bords répétés
            const auto bicubic = [&](int c, std::array<double, 2> p) {
                const double px = std::clamp(p[0] - 0.5, fx0, fx1 - 1), py = std::clamp(p[1] - 0.5, fy0, fy1 - 1);
                const double xi = std::floor(px), yi = std::floor(py);
                const auto wx = catmullRom(static_cast<float>(px - xi)), wy = catmullRom(static_cast<float>(py - yi));
                float acc = 0;
                for (int j = 0; j < 4; ++j) {
                    const int sy = std::clamp(static_cast<int>(yi) + j - 1, 0, h - 1);
                    for (int i = 0; i < 4; ++i) {
                        const int sx = std::clamp(static_cast<int>(xi) + i - 1, 0, w - 1);
                        acc += wx[static_cast<size_t>(i)] * wy[static_cast<size_t>(j)] *
                               src[(static_cast<size_t>(sy) * static_cast<size_t>(w) + static_cast<size_t>(sx)) * 4 + static_cast<size_t>(c)];
                    }
                }
                return acc;
            };
            const float alpha = std::clamp(bicubic(3, s->p), 0.0f, 1.0f);
            float col[3];
            for (int c = 0; c < 3; ++c) {
                const auto& p = !pixels.fringes ? s->p : c == 0 ? s->pr : c == 2 ? s->pb : s->p;
                const float straight = alpha > 1e-6f ? bicubic(c, p) / alpha : 0.0f;
                col[c] = pixels.lightnessOnly && c > 0 ? straight : static_cast<float>(straight * s->gain);
                if (!pixels.unbounded) col[c] = std::clamp(col[c], 0.0f, 1.0f);
            }
            // Poids dans le cadre (bord doux d'un pixel), sauf en extension du contour
            float inside = 1;
            if (lc.edge != LensEdge::Extension) {
                const double ix = std::clamp(std::min(s->p[0] - fx0, fx1 - s->p[0]) + 0.5, 0.0, 1.0);
                const double iy = std::clamp(std::min(s->p[1] - fy0, fy1 - s->p[1]) + 0.5, 0.0, 1.0);
                inside = static_cast<float>(ix * iy);
            }
            float a = alpha * inside;
            if (solid && inside < 1) {
                // Vers la couleur du contour selon la part hors du cadre
                const float oa = alpha * inside + (1 - inside);
                for (size_t c = 0; c < 3; ++c) col[c] = oa > 1e-6f ? (col[c] * alpha * inside + edgeColor[c] * (1 - inside)) / oa : 0.0f;
                a = oa;
            }
            for (int c = 0; c < 3; ++c) o[c] = col[c] * a;
            o[3] = a;
        }
    });
}

void lensCorrect(const uint8_t* src, int w, int h, const LensCorrection& lc, uint8_t* dst)
{
    const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h) * 4;
    std::vector<float> in(n), out(n);
    for (size_t i = 0; i < n; ++i) in[i] = src[i] / 255.0f;
    lensCorrectPremul(in.data(), w, h, lc, out.data());
    for (size_t i = 0; i < n; ++i) dst[i] = static_cast<uint8_t>(std::lround(std::clamp(out[i], 0.0f, 1.0f) * 255));
}

void lensCorrectStraight(std::vector<float>& px, int w, int h, const LensCorrection& lc, const LensPixels& pixels)
{
    if (lc.identity()) return;
    const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
    std::vector<float> in(n * 4), out(n * 4);
    for (size_t i = 0; i < n; ++i) {
        const float a = px[i * 4 + 3];
        for (int c = 0; c < 3; ++c) in[i * 4 + static_cast<size_t>(c)] = px[i * 4 + static_cast<size_t>(c)] * a;
        in[i * 4 + 3] = a;
    }
    lensCorrectPremul(in.data(), w, h, lc, out.data(), pixels);
    for (size_t i = 0; i < n; ++i) {
        const float a = out[i * 4 + 3];
        for (size_t c = 0; c < 3; ++c) {
            const float v = a > 1e-6f ? out[i * 4 + c] / a : 0.0f;
            px[i * 4 + c] = pixels.unbounded ? v : std::min(1.0f, v);
        }
        px[i * 4 + 3] = a;
    }
}

FilterExact lensExact(const LensCorrection& lc)
{
    return {FilterSamples::Together, [lc](FloatImage& px, FloatImage& black, const DocumentColor& c, int w, int h, int, int) {
                LensPixels p;
                p.fringes = c.format.mode == ColorMode::Rgb;
                p.lightnessOnly = c.format.mode == ColorMode::Lab;
                p.unbounded = c.format.sample == SampleType::F32;
                const float gray = lc.edge == LensEdge::White ? 1.0f : 0.0f;
                std::array<float, 4> edge = filterColor(c, {gray, gray, gray});
                if (black.empty()) {
                    p.edge = {edge[0], edge[1], edge[2]};
                    lensCorrectStraight(px, w, h, lc, p);
                    return;
                }
                // Encres : le vignetage éclaircit ou assombrit 1 − encre
                const auto flip = [](FloatImage& im) {
                    for (size_t i = 0; i < im.size(); i += 4)
                        for (size_t k = 0; k < 3; ++k) im[i + k] = 1 - im[i + k];
                };
                flip(px), flip(black);
                p.edge = {1 - edge[0], 1 - edge[1], 1 - edge[2]};
                lensCorrectStraight(px, w, h, lc, p);
                p.edge = {1 - edge[3], 1 - edge[3], 1 - edge[3]};
                lensCorrectStraight(black, w, h, lc, p);
                flip(px), flip(black);
            }, {}};
}

} // namespace img

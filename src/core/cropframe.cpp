#include "cropframe.h"

#include "heal.h"
#include "pixelkinds.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <numbers>

namespace img {

namespace {
constexpr int kPartX[8] = {-1, 0, 1, 1, 1, 0, -1, -1}, kPartY[8] = {-1, -1, -1, 0, 1, 1, 1, 0};
constexpr double kInvPhi = 0.6180339887498949, kPhi = 1 + kInvPhi;
constexpr double kPi = std::numbers::pi;
constexpr double kGridMax = 96; // cases au plus par axe de la Grille

double sign(double v) { return v < 0 ? -1 : 1; }

// Cadre droit : le coin opposé (ou le centre) reste en place
CropFrame resizedUpright(const CropFrame& f, int hx, int hy, double dx, double dy, double ratio, bool diagonal, bool centered)
{
    const double w0 = f.width(), h0 = f.height();
    if (ratio <= 0 && diagonal) {
        if (hx && hy) { // le glissement est projeté sur la diagonale
            const double vx = hx * w0, vy = hy * h0, t = (dx * vx + dy * vy) / (vx * vx + vy * vy);
            if (std::isfinite(t)) dx = vx * t, dy = vy * t;
        } else if (w0 > 0 && h0 > 0) {
            ratio = w0 / h0;
        }
    }
    struct Axis {
        double fixed, extent;
        bool half; // l'étendue part du centre
    };
    const auto axis = [&](double lo, double hi, int h, double d) -> Axis {
        const double c = (lo + hi) / 2;
        if (h > 0) return centered ? Axis{c, hi + d - c, true} : Axis{lo, hi + d - lo, false};
        if (h < 0) return centered ? Axis{c, lo + d - c, true} : Axis{hi, lo + d - hi, false};
        return {c, (hi - lo) / 2, true};
    };
    Axis x = axis(f.x0, f.x1, hx, dx), y = axis(f.y0, f.y1, hy, dy);
    if (ratio > 0) {
        double w = std::abs(x.extent) * (x.half ? 2 : 1), h = std::abs(y.extent) * (y.half ? 2 : 1);
        if (hx && hy) h = std::max(w / ratio, h), w = h * ratio;
        else if (hx) h = w / ratio;
        else w = h * ratio;
        x.extent = sign(x.extent) * (x.half ? w / 2 : w);
        y.extent = sign(y.extent) * (y.half ? h / 2 : h);
    }
    const auto span = [](const Axis& a) {
        const double p = a.half ? a.fixed - a.extent : a.fixed, q = a.fixed + a.extent;
        return std::pair{std::min(p, q), std::max(p, q)};
    };
    const auto [ax, bx] = span(x);
    const auto [ay, by] = span(y);
    return {ax, ay, bx, by, 0};
}

std::vector<PointD> goldenSpiral(double w, double h)
{
    // Quarts de cercle dans des rectangles d'or emboîtés (espace phi × 1), assez fins pour rester à 0,1 pixel de la courbe
    const double larger = std::max(w / kPhi, h);
    double r[4] = {0, 0, kPhi, 1};
    PointD p{0, 1};
    std::vector<PointD> pts{p};
    for (int i = 0; i < 12; ++i) {
        const double s = std::min(r[2] - r[0], r[3] - r[1]);
        if (s < 1e-4) break;
        PointD centre, end;
        switch (i % 4) {
        case 0: r[0] += s, centre = {r[0], r[3]}, end = {r[0], r[1]}; break;
        case 1: r[1] += s, centre = {r[0], r[1]}, end = {r[2], r[1]}; break;
        case 2: r[2] -= s, centre = {r[2], r[1]}, end = {r[2], r[3]}; break;
        default: r[3] -= s, centre = {r[2], r[3]}, end = {r[0], r[3]}; break;
        }
        const double a0 = std::atan2(p.y - centre.y, p.x - centre.x);
        const double da = std::remainder(std::atan2(end.y - centre.y, end.x - centre.x) - a0, 2 * kPi);
        const int steps = static_cast<int>(std::clamp(std::ceil(std::abs(da) / std::sqrt(0.8 / (s * larger))), 2.0, 1024.0));
        for (int k = 1; k <= steps; ++k) {
            const double a = a0 + da * k / steps;
            pts.push_back({centre.x + s * std::cos(a), centre.y + s * std::sin(a)});
        }
        p = end;
    }
    for (PointD& q : pts) q = {std::clamp(q.x / kPhi, 0.0, 1.0), std::clamp(q.y, 0.0, 1.0)};
    return pts;
}
} // namespace

PointD turnedAbout(PointD p, PointD c, double degrees)
{
    if (degrees == 0) return p;
    const double r = degrees * kPi / 180, s = std::sin(r), k = std::cos(r), dx = p.x - c.x, dy = p.y - c.y;
    return {c.x + k * dx - s * dy, c.y + s * dx + k * dy};
}

double normalizedAngle(double degrees)
{
    if (!std::isfinite(degrees)) return 0;
    const double a = std::fmod(degrees, 360);
    return a > 180 ? a - 360 : a <= -180 ? a + 360 : a;
}

PointD CropFrame::corner(int part) const
{
    const PointD c = center();
    return turnedAbout({c.x + kPartX[part] * width() / 2, c.y + kPartY[part] * height() / 2}, c, angle);
}

CropFrame CropFrame::swapped() const
{
    const PointD c = center();
    return {c.x - height() / 2, c.y - width() / 2, c.x + height() / 2, c.y + width() / 2, angle};
}

Rect CropFrame::rounded() const
{
    return {static_cast<int>(std::lround(x0)), static_cast<int>(std::lround(y0)), std::max(1, static_cast<int>(std::lround(width()))),
            std::max(1, static_cast<int>(std::lround(height())))};
}

CropFrame resizedCrop(const CropFrame& f, int part, double dx, double dy, double ratio, bool diagonal, bool centered)
{
    const PointD c = f.center(), local = turnedAbout({dx, dy}, {}, -f.angle);
    const CropFrame n = resizedUpright(f, kPartX[part], kPartY[part], local.x, local.y, ratio, diagonal, centered);
    if (f.angle == 0) return n;
    const PointD nc = turnedAbout(n.center(), c, f.angle);
    return {nc.x - n.width() / 2, nc.y - n.height() / 2, nc.x + n.width() / 2, nc.y + n.height() / 2, f.angle};
}

CropFrame drawnCrop(PointD a, PointD b, double ratio, bool square, bool centered)
{
    double dx = b.x - a.x, dy = b.y - a.y;
    if (ratio > 0) {
        const double n = std::max(std::abs(dx) / ratio, std::abs(dy));
        dx = sign(dx) * n * ratio, dy = sign(dy) * n;
    } else if (square) {
        const double n = std::max(std::abs(dx), std::abs(dy));
        dx = sign(dx) * n, dy = sign(dy) * n;
    }
    const PointD p = centered ? PointD{a.x - dx, a.y - dy} : a, q{a.x + dx, a.y + dy};
    return {std::min(p.x, q.x), std::min(p.y, q.y), std::max(p.x, q.x), std::max(p.y, q.y), 0};
}

CropFrame turnedCrop(const CropFrame& f, PointD from, PointD to, double step)
{
    const PointD c = f.center();
    const double sweep = (std::atan2(to.y - c.y, to.x - c.x) - std::atan2(from.y - c.y, from.x - c.x)) * 180 / kPi;
    CropFrame out = f;
    out.angle = normalizedAngle(step > 0 ? std::round((f.angle + sweep) / step) * step : f.angle + sweep);
    return out;
}

CropFrame cropAtRatio(const CropFrame& f, double ratio, bool keepWidth)
{
    const double w0 = f.width(), h0 = f.height();
    if (!(ratio > 0) || !std::isfinite(ratio) || w0 <= 0 || h0 <= 0 || std::abs(w0 / h0 / ratio - 1) < 1e-12) return f;
    const PointD c = f.center();
    const bool wide = !keepWidth && w0 / h0 > ratio;
    const double w = wide ? h0 * ratio : w0, h = wide ? h0 : w0 / ratio;
    return {c.x - w / 2, c.y - h / 2, c.x + w / 2, c.y + h / 2, f.angle};
}

std::optional<double> levelAngle(PointD a, PointD b)
{
    const double dx = b.x - a.x, dy = b.y - a.y;
    if (!std::isfinite(dx) || !std::isfinite(dy) || (dx == 0 && dy == 0)) return std::nullopt;
    double deg = std::atan2(dy, dx) * 180 / kPi; // sans direction : ramené à ]-90, 90], puis à l'axe le plus proche
    if (deg > 90) deg -= 180;
    else if (deg <= -90) deg += 180;
    if (deg > 45) deg -= 90;
    else if (deg <= -45) deg += 90;
    return deg + 0.0;
}

std::optional<CropFrame> fittedCrop(const CropFrame& f, double w, double h, double angle)
{
    const double fw = f.width(), fh = f.height(), r = angle * kPi / 180;
    if (!std::isfinite(r) || !(fw > 0 && fh > 0 && w > 0 && h > 0)) return std::nullopt;
    const double s = std::abs(std::sin(r)), c = std::abs(std::cos(r));
    const double k = std::min(w / (fw * c + fh * s), h / (fw * s + fh * c));
    if (!std::isfinite(k) || k <= 0) return std::nullopt;
    return CropFrame{w / 2 - fw * k / 2, h / 2 - fh * k / 2, w / 2 + fw * k / 2, h / 2 + fh * k / 2, normalizedAngle(angle)};
}

CropFrame cropKeptInside(const CropFrame& f, double w, double h)
{
    const double r = f.angle * kPi / 180, s = std::abs(std::sin(r)), c = std::abs(std::cos(r));
    const double ex = (f.width() * c + f.height() * s) / 2, ey = (f.width() * s + f.height() * c) / 2;
    const PointD m = f.center();
    // Une erreur d'arrondi à 90° ou 180° ne doit pas faire passer un cadre pour débordant.
    constexpr double eps = 1e-7;
    if (m.x - ex >= -eps && m.x + ex <= w + eps && m.y - ey >= -eps && m.y + ey <= h + eps) return f;
    if (!(ex > 0 && ey > 0 && w > 0 && h > 0)) return f;
    const double fit = std::min(w / (2 * ex), h / (2 * ey));
    const double k = fit >= 1 - 1e-9 ? 1 : fit;
    const auto along = [](double v, double e, double size) { return 2 * e >= size ? size / 2 : std::clamp(v, e, size - e); };
    const double x = along(m.x, ex * k, w), y = along(m.y, ey * k, h);
    if (k == 1) return f.moved(x - m.x, y - m.y);
    const double hw = f.width() * k / 2, hh = f.height() * k / 2;
    return {x - hw, y - hh, x + hw, y + hh, f.angle};
}

int cropGuideOrientations(CropGuide guide) { return guide == CropGuide::Triangle ? 2 : guide == CropGuide::GoldenSpiral ? 8 : 1; }

std::vector<std::vector<PointD>> cropGuideLines(CropGuide guide, int orientation, double w, double h, double gridStep)
{
    std::vector<std::vector<PointD>> lines;
    if (!std::isfinite(w) || !std::isfinite(h) || w < 1 || h < 1) return lines;
    const auto cross = [&](double f) {
        lines.push_back({{f, 0}, {f, 1}});
        lines.push_back({{0, f}, {1, f}});
    };
    switch (guide) {
    case CropGuide::Thirds: cross(1 / 3.0), cross(2 / 3.0); break;
    case CropGuide::GoldenRatio: cross(1 - kInvPhi), cross(kInvPhi); break;
    case CropGuide::Grid: { // cases carrées comptées depuis le centre, aucune ligne sur le bord
        double step = std::max(gridStep, 1.0);
        step *= std::max(1.0, std::ceil(std::max(w, h) / step / kGridMax));
        for (const bool vertical : {true, false}) {
            const double len = vertical ? w : h, reach = std::ceil(len / 2 / step) - 1;
            for (double i = -reach; i <= reach; ++i) {
                const double f = 0.5 + i * step / len;
                if (vertical) lines.push_back({{f, 0}, {f, 1}});
                else lines.push_back({{0, f}, {1, f}});
            }
        }
        break;
    }
    case CropGuide::Diagonal: { // à 45° à l'écran depuis chaque coin
        const double u = std::min(w, h) / w, v = std::min(w, h) / h;
        lines = {{{0, 0}, {u, v}}, {{1, 0}, {1 - u, v}}, {{0, 1}, {u, 1 - v}}, {{1, 1}, {1 - u, 1 - v}}};
        break;
    }
    case CropGuide::Triangle: { // une diagonale et ses perpendiculaires depuis les deux autres coins
        const double t = w >= h ? 1 / (1 + (h / w) * (h / w)) : 1 - 1 / (1 + (w / h) * (w / h)), s = 1 - t;
        lines = {{{0, 0}, {1, 1}}, {{1, 0}, {t, t}}, {{0, 1}, {s, s}}};
        break;
    }
    case CropGuide::GoldenSpiral: lines = {goldenSpiral(w, h)}; break;
    }
    const int o = orientation % cropGuideOrientations(guide);
    // Axes permutés, puis miroir en x, puis en y
    static constexpr std::array<std::array<bool, 3>, 8> spiral = {{{false, false, false}, {true, true, false}, {true, false, false}, {true, false, true},
                                                                   {true, true, true}, {false, false, true}, {false, true, true}, {false, true, false}}};
    const std::array<bool, 3> turn = guide == CropGuide::GoldenSpiral ? spiral[static_cast<size_t>(o)] : std::array<bool, 3>{false, o == 1, false};
    for (auto& line : lines)
        for (PointD& p : line) {
            if (turn[0]) std::swap(p.x, p.y);
            if (turn[1]) p.x = 1 - p.x;
            if (turn[2]) p.y = 1 - p.y;
        }
    return lines;
}

// ---------------------------------------------------------------- recadrage

namespace {
bool pixelLayer(const Layer& l) { return !l.group && !l.text && !l.shape && !l.smart && !l.adjustment && !l.filterLayer && !l.fill; }

// Calques que le remplissage d'après le contenu complète, -1 sans objet
struct FillTargets {
    int base = -1;      // l'arrière-plan, ou le « Calque 0 » que le recadrage en a fait ; sans lui, le calque de pixels actif
    int own = -1;       // le calque de pixels actif, visible et sans verrou, s'il n'est pas l'arrière-plan
    bool plain = false; // lui seul est rempli, de ses propres pixels : rien d'autre à remplir, ou il se voit tel quel (PhotoCraft #28485)
};

// Rien, ni sur le calque ni sur ses groupes, ne change la façon dont ses pixels se voient
bool plainLook(const Document& doc, int index)
{
    for (int i = index; i >= 0; i = doc.parentOf(i)) {
        const Layer& l = doc.layer(i);
        if (l.opacity != 255 || l.fillOpacity != 255 || l.mask || l.vmask || l.clipped || (l.style && l.style->enabled && std::ranges::any_of(l.style->items, &Effect::enabled)) || l.frame || l.artboard || !l.advanced.isDefault() ||
            (l.blend != BlendMode::Normal && !(l.group && l.blend == BlendMode::PassThrough)))
            return false;
    }
    return true;
}

FillTargets fillTargets(const Document& doc, int layer0)
{
    FillTargets out;
    const int active = doc.activeOrNone();
    const bool pixels = active >= 0 && pixelLayer(doc.layer(active));
    if (doc.hasBackground()) out.base = 0;
    else if (layer0 >= 0) out.base = layer0;
    else if (pixels) out.base = active;
    if (pixels && !(doc.hasBackground() && active == 0) && doc.shown(active) && !doc.layer(active).allLocks()) out.own = active;
    out.plain = out.own >= 0 && (out.own == out.base || plainLook(doc, out.own));
    return out;
}

// Le plan a quelque chose de peint dans area
bool paintedIn(const Plane& p, Rect area)
{
    area = area.intersected(contentBounds(p));
    for (int y = area.y; y < area.bottom(); ++y)
        for (int x = area.x; x < area.right(); ++x)
            if (p.pixelAt(x, y).a > 0) return true;
    return false;
}
} // namespace

CropResult cropToFrame(Document& doc, const CropFrame& frame, bool deletePixels, bool contentAware, int layer0, size_t sampleBytes)
{
    CropResult out;
    Rect r = frame.rounded();
    const int w0 = doc.width(), h0 = doc.height();
    const bool turned = std::abs(normalizedAngle(frame.angle)) >= 1e-9;
    const FillTargets targets = contentAware ? fillTargets(doc, layer0) : FillTargets{};
    if (contentAware && !turned) {
        // Un autre calque a du contenu caché dans ce qui s'ajoute d'un seul côté : le recadrage reste simple (PhotoCraft #17689)
        std::vector<Rect> added;
        if (r.x < 0) added.push_back({r.x, r.y, std::min(0, r.right()) - r.x, r.h});
        if (r.y < 0) added.push_back({r.x, r.y, r.w, std::min(0, r.bottom()) - r.y});
        if (r.right() > w0) added.push_back({std::max(w0, r.x), r.y, r.right() - std::max(w0, r.x), r.h});
        if (r.bottom() > h0) added.push_back({r.x, std::max(h0, r.y), r.w, r.bottom() - std::max(h0, r.y)});
        const bool alone = targets.plain && paintedIn(doc.layer(targets.own), r.intersected(doc.bounds())); // l'arrière-plan ne sera pas rempli
        for (int i = 0; i < doc.layerCount() && added.size() == 1; ++i)
            if (!doc.layer(i).group && i != targets.own && (alone || i != targets.base) &&
                !contentBounds(doc.layer(i)).intersected(added[0]).empty())
                contentAware = false;
    }
    std::optional<Layer> heldBase, heldOwn; // sous un cadre tourné, les pixels cachés hors du document comptent comme de l'image
    if (contentAware && turned) {
        if (targets.base >= 0) heldBase = doc.layer(targets.base);
        if (targets.own >= 0) heldOwn = doc.layer(targets.own);
    }
    // Un calque aux pixels tout à fait opaques ou transparents se prolonge en pixels opaques ; un cadre tourné adoucit ses
    // bords, ses pixels d'avant décident (PhotoCraft #28489)
    if (turned) {
        const PointD c = turnedAbout({r.x + r.w / 2.0, r.y + r.h / 2.0}, {w0 / 2.0, h0 / 2.0}, -frame.angle);
        // En Couleurs indexées, le pixel le plus proche : aucune couleur mêlée à ramener à la palette (PhotoCraft #17677)
        rotateDocument(doc, -frame.angle, doc.color.format.mode == ColorMode::Indexed ? Resample::Nearest : Resample::Bicubic);
        r.x = static_cast<int>(std::lround(doc.width() / 2.0 + c.x - w0 / 2.0 - r.w / 2.0));
        r.y = static_cast<int>(std::lround(doc.height() / 2.0 + c.y - h0 / 2.0 - r.h / 2.0));
        const double a = -frame.angle * kPi / 180, cs = std::cos(a), sn = std::sin(a);
        out.map = Affine::translation(doc.width() / 2.0, doc.height() / 2.0) * Affine{cs, sn, -sn, cs, 0, 0} * Affine::translation(-w0 / 2.0, -h0 / 2.0);
    }
    out.map = Affine::translation(-r.x, -r.y) * out.map;
    cropDocument(doc, r, deletePixels);
    doc.setSelection({});
    if (!contentAware || targets.base < 0) return out;

    // Pixels que l'image ne couvrait pas, et les morceaux (8 voisins) qu'ils forment
    const Affine back = out.map.inverted();
    const double margin = 0.5 * (std::abs(back.a) + std::abs(back.c)) + (turned ? 1 : 0);
    const size_t n = static_cast<size_t>(r.w) * r.h;
    // own : le calque actif ne prend que ses propres pixels. Faux quand il n'en a aucun à prendre
    // ou qu'un morceau est trop loin d'eux et reste tel quel
    const auto fill = [&](int index, bool own) {
        Layer& layer = doc.layer(index);
        const std::optional<Layer>& held = own ? heldOwn : heldBase;
        const auto holds = [&](double x, double y) {
            if (!held) return false;
            for (const auto& [dx, dy] : {std::pair{0, 0}, {-1, 0}, {1, 0}, {0, -1}, {0, 1}})
                if (held->pixelAt(static_cast<int>(std::floor(x)) + dx, static_cast<int>(std::floor(y)) + dy).a <= 127) return false;
            return true;
        };
        std::vector<uint8_t> state(n, 0); // 0 couvert, 255 à remplir, 1 déjà rangé dans un morceau
        bool any = false, covered = false;
        Rect donors;
        for (int y = 0; y < r.h; ++y)
            for (int x = 0; x < r.w; ++x) {
                const double px = back.a * (x + 0.5) + back.c * (y + 0.5) + back.tx, py = back.b * (x + 0.5) + back.d * (y + 0.5) + back.ty;
                if ((px >= margin && py >= margin && px <= w0 - margin && py <= h0 - margin) || holds(px, py)) {
                    covered = true;
                    if (layer.pixelAt(x, y).a > 0) donors = donors.united({x, y, 1, 1});
                } else {
                    state[static_cast<size_t>(y) * r.w + x] = 255;
                    any = true;
                }
            }
        if (!any) return true;
        if (!covered || donors.empty()) return false; // rien à prendre : le recadrage reste simple (PhotoCraft #28486)
        std::vector<uint8_t> bytes = state;
        for (size_t i = 0; i < n && own; ++i)
            if (layer.pixelAt(static_cast<int>(i % r.w), static_cast<int>(i / r.w)).a == 0) bytes[i] = 255;
        const Mask unusable = Mask::fromBytes(r.w, r.h, bytes.data(), r.w);
        // Un calque dont les pixels sont tous opaques ou transparents dans le cadre se prolonge en opaque ; une rotation
        // adoucit ses bords, donc ses pixels d'avant décident, à 3 pixels du cadre près (PhotoCraft #28489)
        bool opaque = own;
        if (own) {
            bool clear = false;
            const auto look = [&](uint8_t a) {
                clear |= a < 255;
                if (a > 0 && a < 255) opaque = false;
            };
            for (size_t i = 0; i < n; ++i)
                if (state[i] == 0) {
                    const uint8_t a = layer.pixelAt(static_cast<int>(i % r.w), static_cast<int>(i / r.w)).a;
                    if (held) clear |= a < 255;
                    else look(a);
                }
            if (held && opaque) {
                constexpr double reach = 3;
                PointD low{1e30, 1e30}, high{-1e30, -1e30};
                for (const auto& [u, v] : {std::pair{0.0, 0.0}, {double(r.w), 0.0}, {0.0, double(r.h)}, {double(r.w), double(r.h)}}) {
                    const double x = back.a * u + back.c * v + back.tx, y = back.b * u + back.d * v + back.ty;
                    low = {std::min(low.x, x), std::min(low.y, y)}, high = {std::max(high.x, x), std::max(high.y, y)};
                }
                const int x0 = static_cast<int>(std::floor(low.x - reach)), y0 = static_cast<int>(std::floor(low.y - reach));
                const Rect area = contentBounds(*held).intersected({x0, y0, static_cast<int>(std::ceil(high.x + reach)) - x0, static_cast<int>(std::ceil(high.y + reach)) - y0});
                for (int y = area.y; y < area.bottom() && opaque; ++y)
                    for (int x = area.x; x < area.right() && opaque; ++x) {
                        const double u = out.map.a * (x + 0.5) + out.map.c * (y + 0.5) + out.map.tx, v = out.map.b * (x + 0.5) + out.map.d * (y + 0.5) + out.map.ty;
                        if (u >= -reach && v >= -reach && u <= r.w + reach && v <= r.h + reach) look(held->pixelAt(x, y).a);
                    }
            }
            opaque = opaque && clear;
        }
        const auto donates = [&](Rect area) { // un pixel du calque où prélever
            area = area.intersected(donors);
            for (int y = area.y; y < area.bottom(); ++y)
                for (int x = area.x; x < area.right(); ++x)
                    if (!unusable.at(x, y)) return true;
            return false;
        };
        bool whole = true;
        for (size_t start = 0; start < n; ++start) {
            if (state[start] != 255) continue;
            std::fill(bytes.begin(), bytes.end(), 0);
            Rect piece;
            std::vector<size_t> stack{start};
            state[start] = 1;
            while (!stack.empty()) {
                const int x = static_cast<int>(stack.back() % r.w), y = static_cast<int>(stack.back() / r.w);
                stack.pop_back();
                bytes[static_cast<size_t>(y) * r.w + x] = 255;
                piece = piece.united({x, y, 1, 1});
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        if (x + dx < 0 || y + dy < 0 || x + dx >= r.w || y + dy >= r.h) continue;
                        const size_t j = static_cast<size_t>(y + dy) * r.w + (x + dx);
                        if (state[j] == 255) state[j] = 1, stack.push_back(j);
                    }
            }
            // Rien à prendre dans la fenêtre d'échantillonnage ordinaire : elle s'étend aux pixels du calque, sauf au-delà de
            // sampleBytes à lire, où le morceau reste tel que le recadrage simple l'a laissé (PhotoCraft #28486)
            Rect wider;
            if (own && !donates(samplingWindow(piece, doc.bounds()))) {
                wider = samplingWindow(piece.united(donors), doc.bounds());
                if (static_cast<size_t>(wider.w) * wider.h * static_cast<size_t>(doc.color.format.channels()) * sizeof(float) > sampleBytes) {
                    whole = false;
                    continue;
                }
            }
            out.filled |= !contentAwareFill(layer, Mask::fromBytes(r.w, r.h, bytes.data(), r.w), doc.bounds(), BlendMode::Normal, 1, false, true, wider, &unusable, opaque).empty();
        }
        return whole;
    };
    if (targets.plain && (fill(targets.own, true) || targets.own == targets.base)) return out; // l'arrière-plan prend sa couleur
    fill(targets.base, false);
    if (targets.own >= 0 && !targets.plain) fill(targets.own, true);
    return out;
}

} // namespace img

#include "printlayout.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace img {

std::optional<PrintLayout> printLayout(int pixelsW, int pixelsH, double dpi, double paperW, double paperH, const PrintSettings& s,
                                       std::optional<PrintRect> printable)
{
    if (pixelsW <= 0 || pixelsH <= 0 || paperW <= 0 || paperH <= 0) return std::nullopt;
    const double res = std::max(dpi, 1.0);
    const double iw = pixelsW * 72.0 / res, ih = pixelsH * 72.0 / res;
    const bool marks = s.marks.any();
    // Mise à l'échelle du support : la zone imprimable, moins 36 pt de chaque côté pour les repères, ou la moitié du
    // contour qui déborde de l'image (PhotoCraft #14147)
    PrintRect box;
    if (printable) {
        const double inset = marks ? 36 : std::clamp(s.border, 0.0, kMaxPrintBorder) / 2;
        if (!(printable->w > 2 * inset && printable->h > 2 * inset)) return std::nullopt;
        box = {printable->x + inset, printable->y + inset, printable->w - 2 * inset, printable->h - 2 * inset};
    } else {
        const double margin = marks ? 36 : 18;
        box = {margin, margin, paperW - 2 * margin, paperH - 2 * margin};
    }
    const double scale = s.scaleToFit ? std::min(box.w / iw, box.h / ih) : (s.scale > 0 ? s.scale : 100) / 100.0;
    const double w = iw * scale, h = ih * scale;
    // La coupe doit garder une surface, sinon les repères des angles opposés se croisent ; refusé même sans repères
    // de coupe, comme PhotoCraft (le fond perdu ne sert alors à rien, mais la valeur reste celle saisie)
    if (2 * s.marks.bleed >= std::min(w, h)) return std::nullopt;
    double x, y;
    if (s.center && s.scaleToFit) x = box.x + (box.w - w) / 2, y = box.y + (box.h - h) / 2;
    else if (s.center) x = (paperW - w) / 2, y = (paperH - h) / 2;
    else x = s.left * 72, y = s.top * 72;
    for (double v : {x, y, w, h, scale})
        if (!std::isfinite(v) || std::abs(v) > 1e9) return std::nullopt;
    if (w <= 0 || h <= 0) return std::nullopt;
    return PrintLayout{{x, y, w, h}, scale};
}

std::vector<PrintSegment> printMarkSegments(const PrintMarks& m, const PrintRect& r)
{
    std::vector<PrintSegment> out;
    const double gap = kMarkGap, len = kMarkLen;
    if (m.cornerCrop) {
        // Un trait horizontal et un vertical par angle, hors de l'image, sur la ligne de coupe (fond perdu à l'intérieur)
        const double corners[4][4] = {{r.x, r.y, -1, -1}, {r.x + r.w, r.y, 1, -1}, {r.x, r.y + r.h, -1, 1}, {r.x + r.w, r.y + r.h, 1, 1}};
        for (const auto& c : corners) {
            const double cx = c[0], cy = c[1], dx = c[2], dy = c[3];
            const double tx = cx - dx * m.bleed, ty = cy - dy * m.bleed;
            out.push_back({cx + dx * gap, ty, cx + dx * (gap + len), ty});
            out.push_back({tx, cy + dy * gap, tx, cy + dy * (gap + len)});
        }
    }
    if (m.centerCrop) {
        const double mx = r.x + r.w / 2, my = r.y + r.h / 2;
        out.push_back({mx, r.y - gap, mx, r.y - gap - len});
        out.push_back({mx, r.y + r.h + gap, mx, r.y + r.h + gap + len});
        out.push_back({r.x - gap, my, r.x - gap - len, my});
        out.push_back({r.x + r.w + gap, my, r.x + r.w + gap + len, my});
        // La barre de la croix, parallèle à chaque côté, au milieu du trait (PhotoCraft #14141)
        const double off = gap + len / 2, half = len / 2;
        out.push_back({mx - half, r.y - off, mx + half, r.y - off});
        out.push_back({mx - half, r.y + r.h + off, mx + half, r.y + r.h + off});
        out.push_back({r.x - off, my - half, r.x - off, my + half});
        out.push_back({r.x + r.w + off, my - half, r.x + r.w + off, my + half});
    }
    const double cr = 5;
    for (const auto& c : registrationCenters(m, r)) { // croix des repères de montage
        out.push_back({c[0] - cr * 1.6, c[1], c[0] + cr * 1.6, c[1]});
        out.push_back({c[0], c[1] - cr * 1.6, c[0], c[1] + cr * 1.6});
    }
    return out;
}

std::vector<std::array<double, 2>> registrationCenters(const PrintMarks& m, const PrintRect& r)
{
    if (!m.registration) return {};
    const double off = kMarkGap + kMarkLen / 2;
    return {{r.x + r.w / 2, r.y - off}, {r.x + r.w / 2, r.y + r.h + off}, {r.x - off, r.y + r.h / 2}, {r.x + r.w + off, r.y + r.h / 2}};
}

std::vector<std::array<std::array<double, 2>, 4>> registrationStars(const PrintMarks& m, const PrintRect& r)
{
    if (!m.registration) return {};
    constexpr int kWedges = 12;
    constexpr double kRadius = 7, kSector = std::numbers::pi / kWedges;
    const double off = kMarkGap + kMarkLen / 2;
    std::vector<std::array<std::array<double, 2>, 4>> out;
    for (const auto& c : {std::array{r.x - off, r.y - off}, std::array{r.x + r.w + off, r.y + r.h + off}})
        for (int k = 0; k < kWedges; ++k) {
            const auto at = [&](double a, double d) { return std::array{c[0] + d * std::cos(a), c[1] + d * std::sin(a)}; };
            const double a = 2 * k * kSector;
            out.push_back({c, at(a, kRadius), at(a + kSector / 2, kRadius / std::cos(kSector / 2)), at(a + kSector, kRadius)});
        }
    return out;
}

} // namespace img

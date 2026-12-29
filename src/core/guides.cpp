#include "guides.h"

#include "document.h"
#include "translate.h"

#include <algorithm>
#include <cmath>

namespace img {

namespace {

void pushUnique(std::vector<Guide>& out, bool vertical, double v)
{
    for (const Guide& g : out)
        if (g.vertical == vertical && std::abs(g.position - v) < 0.01) return;
    out.push_back({vertical, v, std::nullopt});
}

// Les deux bords de chaque colonne (ou rangée) entre start et end ; une taille fixe range les colonnes depuis
// start (ou les centre)
bool axis(double start, double end, int count, double fixed, double gap, bool center, bool vertical, std::vector<Guide>& out)
{
    if (count <= 0) return true;
    const double available = end - start, n = count;
    const double width = fixed > 0 ? fixed : (available - (n - 1) * gap) / n;
    const double total = n * width + (n - 1) * gap;
    if (width <= 0 || !std::isfinite(total) || total > available + 0.001) return false;
    const double origin = center && fixed > 0 ? start + (available - total) / 2 : start;
    for (int i = 0; i < count; ++i) {
        const double a = origin + i * (width + gap);
        pushUnique(out, vertical, a);
        pushUnique(out, vertical, a + width);
    }
    return true;
}

// La disposition en pixels sur cette cible
GuideLayout inPixels(GuideLayout l, Rect target)
{
    double* const lengths[8] = {&l.width, &l.gutter, &l.height, &l.rowGutter, &l.top, &l.left, &l.bottom, &l.right};
    for (size_t i = 0; i < 8; ++i)
        if (l.percent[i]) *lengths[i] *= (i < 2 || i == 5 || i == 7 ? target.w : target.h) / 100.0;
    l.percent = {};
    return l;
}

} // namespace

std::optional<std::vector<Guide>> layoutGuides(const GuideLayout& given, Rect target, const std::vector<Guide>& existing, std::string& error)
{
    const GuideLayout l = inPixels(given, target);
    if (l.columns < 0 || l.rows < 0 || l.columns > 1000 || l.rows > 1000) {
        error = img::translate("core", "Le nombre de colonnes ou de rangées doit être compris entre 0 et 1000.");
        return std::nullopt;
    }
    const double x0 = target.x + l.left, y0 = target.y + l.top, x1 = target.x + target.w - l.right, y1 = target.y + target.h - l.bottom;
    if (x0 >= x1 || y0 >= y1) {
        error = img::translate("core", "Les marges doivent laisser de la place dans le document.");
        return std::nullopt;
    }
    std::vector<Guide> added;
    if (l.top || l.left || l.bottom || l.right) {
        pushUnique(added, true, x0);
        pushUnique(added, true, x1);
        pushUnique(added, false, y0);
        pushUnique(added, false, y1);
    }
    if (!axis(x0, x1, l.columns, l.width, l.gutter, l.center, true, added) || !axis(y0, y1, l.rows, l.height, l.rowGutter, l.center, false, added)) {
        error = img::translate("core", "Le nombre, la taille et la gouttière doivent tenir entre les marges.");
        return std::nullopt;
    }
    if (added.empty()) {
        error = img::translate("core", "Indiquez des colonnes, des rangées ou une marge.");
        return std::nullopt;
    }
    std::vector<Guide> out = l.clear ? std::vector<Guide>{} : existing;
    for (const Guide& g : added) {
        const size_t before = out.size();
        pushUnique(out, g.vertical, g.position);
        if (out.size() > before) out.back().color = l.color;
    }
    return out;
}

std::optional<std::vector<Guide>> layoutGuidesOn(const GuideLayout& l, const std::vector<Rect>& boards, const std::vector<Guide>& existing, std::string& error)
{
    std::vector<Guide> out = existing;
    if (l.clear)
        std::erase_if(out, [&](const Guide& g) {
            return std::ranges::any_of(boards, [&](const Rect& r) {
                const int from = g.vertical ? r.x : r.y, size = g.vertical ? r.w : r.h;
                return g.position >= from && g.position <= from + size;
            });
        });
    GuideLayout each = l;
    each.clear = false;
    for (const Rect& r : boards) {
        auto next = layoutGuides(each, r, out, error);
        if (!next) return std::nullopt;
        out = std::move(*next);
    }
    return out;
}

} // namespace img

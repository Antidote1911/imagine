#include "shc.h"

#include <algorithm>
#include <cmath>

namespace img::psd {

namespace {
constexpr size_t kMaxContours = 4096, kMaxPoints = 256, kMaxName = 1024;

std::string readName(Reader& r)
{
    const size_t units = r.count(r.u32(), 2);
    std::vector<uint16_t> name;
    uint16_t last = 1;
    for (size_t i = 0; i < units; ++i) {
        last = r.u16();
        if (name.size() < kMaxName) name.push_back(last);
    }
    // Certains fichiers omettent le zéro final dans le compte.
    if (last != 0 && r.remaining() >= 2 && r.rest()[0] == 0 && r.rest()[1] == 0) r.skip(2);
    std::string label = fromUtf16(name);
    // Les bibliothèques livrées avec Photoshop donnent une clé de traduction suivie du nom.
    if (label.starts_with("$$$/")) {
        const auto sep = label.find('=');
        if (sep != std::string::npos) label.erase(0, sep + 1);
    }
    return label;
}

std::vector<FxContour> readContours(Reader r, size_t count, bool legacy)
{
    const auto invalid = [] { throw PsdError(translate("core", "ce n'est pas un fichier de contours")); };
    std::vector<FxContour> contours;
    for (size_t k = 0; k < count; ++k) {
        const uint32_t version = r.u32();
        if (version != 1 && version != 2) invalid();
        FxContour c;
        c.name = readName(r);
        const uint32_t curve = legacy ? version : r.u16();
        if (curve != 1 && curve != 2) invalid();
        const size_t points = r.count(r.u16(), curve == 2 ? 5 : 4);
        if (points > kMaxPoints) throw PsdError(translate("core", "nombre d'éléments impossible"));
        if (!points) invalid();
        for (size_t i = 0; i < points; ++i) {
            const uint16_t y = r.u16(), x = r.u16();
            if (x > 255 || y > 255) invalid();
            c.points.emplace_back(x / 255.f, y / 255.f);
        }
        if (curve == 2) {
            std::vector<uint8_t> corners;
            for (size_t i = 0; i < points; ++i) {
                const uint8_t smooth = r.u8();
                if (smooth > 1) invalid();
                corners.push_back(smooth == 0);
            }
            c.setCorners(corners);
        }
        const uint32_t lo = r.u32(), hi = r.u32();
        // La plage constante permet de distinguer les anciens fichiers d'une courbe Photoshop tronquée.
        if (legacy && version == 2 && (lo != 0 || hi != 255)) invalid();
        contours.push_back(std::move(c));
    }
    if (!r.atEnd()) invalid();
    return contours;
}
} // namespace

ShcRead readShc(View data)
{
    ShcRead out;
    try {
        Reader r(data);
        if (r.tag() != "8BFS" || r.u16() != 1) throw PsdError(translate("core", "ce n'est pas un fichier de contours"));
        const size_t n = r.count(r.u32(), 18);
        if (n > kMaxContours) throw PsdError(translate("core", "nombre d'éléments impossible"));
        try {
            out.contours = readContours(r, n, false);
        } catch (const PsdError&) {
            // Les premières versions d'Imagine omettaient la version de la courbe après le nom.
            out.contours = readContours(r, n, true);
        }
    } catch (const PsdError& e) {
        out.error = e.what();
    }
    return out;
}

Bytes writeShc(const std::vector<FxContour>& contours)
{
    Writer w;
    w.tag("8BFS");
    w.u16(1);
    w.u32(static_cast<uint32_t>(contours.size()));
    for (const FxContour& c : contours) {
        const CurvePoints points = c.points.empty() ? CurvePoints{{0.f, 0.f}, {1.f, 1.f}} : c.points;
        const size_t n = std::min(points.size(), kMaxPoints);
        auto name = toUtf16(c.name);
        while (!name.empty() && name.back() == 0) name.pop_back();
        name.push_back(0);
        w.u32(2);
        w.u32(static_cast<uint32_t>(name.size()));
        for (const uint16_t u : name) w.u16(u);
        w.u16(2); // version propre à la courbe
        w.u16(static_cast<uint16_t>(n));
        const auto level = [](float v) { return static_cast<uint16_t>(std::clamp(std::lround(v * 255), 0l, 255l)); };
        for (size_t i = 0; i < n; ++i) {
            w.u16(level(points[i].second));
            w.u16(level(points[i].first));
        }
        for (size_t i = 0; i < n; ++i) w.u8(!c.corner(i));
        w.u32(0);
        w.u32(0);
    }
    return std::move(w.out);
}

} // namespace img::psd

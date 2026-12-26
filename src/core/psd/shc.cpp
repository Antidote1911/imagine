#include "shc.h"

#include <algorithm>
#include <cmath>

namespace img::psd {

namespace {
constexpr size_t kMaxContours = 4096, kMaxPoints = 256, kMaxName = 1024;
}

ShcRead readShc(View data)
{
    ShcRead out;
    try {
        Reader r(data);
        if (r.tag() != "8BFS" || r.u16() != 1) throw PsdError(translate("core", "ce n'est pas un fichier de contours"));
        const size_t n = r.count(r.u32(), 18);
        if (n > kMaxContours) throw PsdError(translate("core", "nombre d'éléments impossible"));
        for (size_t k = 0; k < n; ++k) {
            const uint32_t version = r.u32();
            if (version != 1 && version != 2) throw PsdError(translate("core", "ce n'est pas un fichier de contours"));
            FxContour c;
            const size_t units = r.count(r.u32(), 2);
            std::vector<uint16_t> name;
            uint16_t last = 1;
            for (size_t i = 0; i < units; ++i) {
                last = r.u16();
                if (name.size() < kMaxName) name.push_back(last);
            }
            // Un nombre qui ne compte pas le zéro final : il suit
            if (last != 0 && r.remaining() >= 2 && r.rest()[0] == 0 && r.rest()[1] == 0) r.skip(2);
            c.name = fromUtf16(name);
            const size_t points = r.count(r.u16(), version == 2 ? 5 : 4);
            if (points > kMaxPoints) throw PsdError(translate("core", "nombre d'éléments impossible"));
            for (size_t i = 0; i < points; ++i) {
                const float y = std::min<float>(r.u16(), 255), x = std::min<float>(r.u16(), 255);
                c.points.emplace_back(x / 255, y / 255);
            }
            if (version == 2)
                for (size_t i = 0; i < points; ++i) c.corners |= r.u8() == 0;
            r.skip(8);
            out.contours.push_back(std::move(c));
        }
    } catch (const PsdError& e) {
        out = {{}, e.what()};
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
        w.u16(static_cast<uint16_t>(n));
        const auto level = [](float v) { return static_cast<uint16_t>(std::clamp(std::lround(v * 255), 0l, 255l)); };
        for (size_t i = 0; i < n; ++i) {
            w.u16(level(points[i].second));
            w.u16(level(points[i].first));
        }
        for (size_t i = 0; i < n; ++i) w.u8(!c.corners);
        w.u32(0);
        w.u32(255);
    }
    return std::move(w.out);
}

} // namespace img::psd

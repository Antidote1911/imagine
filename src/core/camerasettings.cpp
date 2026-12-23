#include "camerasettings.h"
#include <algorithm>
#include <charconv>
#include <cmath>

namespace img
{
std::vector<CrField> crFields(CameraRaw& p)
{
    std::vector<CrField> out{{"temperature", "Temp", &p.temperature},
                             {"tint", "Tint", &p.tint},
                             {"exposure", "Ex12", &p.exposure, -5, 5, true},
                             {"contrast", "Cr12", &p.contrast},
                             {"highlights", "Hi12", &p.highlights},
                             {"shadows", "Sh12", &p.shadows},
                             {"whites", "Wh12", &p.whites},
                             {"blacks", "Bk12", &p.blacks},
                             {"texture", "CrTx", &p.texture},
                             {"clarity", "Cl12", &p.clarity},
                             {"dehaze", "Dhze", &p.dehaze},
                             {"vibrance", "Vibr", &p.vibrance},
                             {"saturation", "Strt", &p.saturation},
                             {"curveHighlights", "PC_H", &p.curveHighlights},
                             {"curveLights", "PC_L", &p.curveLights},
                             {"curveDarks", "PC_D", &p.curveDarks},
                             {"curveShadows", "PC_S", &p.curveShadows},
                             {"gradeBlending", "CgBl", &p.gradeBlending, 0},
                             {"gradeBalance", "STB ", &p.gradeBalance},
                             {"sharpenAmount", "Shrp", &p.sharpenAmount, 0, 150},
                             {"sharpenRadius", "ShpR", &p.sharpenRadius, .5f, 3, true},
                             {"sharpenDetail", "ShpD", &p.sharpenDetail, 0},
                             {"sharpenMasking", "ShpM", &p.sharpenMasking, 0},
                             {"noiseLuminance", "LNR ", &p.noiseLuminance, 0},
                             {"noiseLuminanceDetail", "LNRD", &p.noiseLuminanceDetail, 0},
                             {"noiseColor", "CNR ", &p.noiseColor, 0},
                             {"noiseColorDetail", "CNRD", &p.noiseColorDetail, 0},
                             {"grainAmount", "GRNA", &p.grainAmount, 0},
                             {"grainSize", "GRNS", &p.grainSize, 0},
                             {"grainRoughness", "GRNF", &p.grainRoughness, 0},
                             {"vignetteAmount", "PCVA", &p.vignetteAmount},
                             {"vignetteMidpoint", "PCVM", &p.vignetteMidpoint, 0},
                             {"vignetteRoundness", "PCVR", &p.vignetteRoundness},
                             {"vignetteFeather", "PCVF", &p.vignetteFeather, 0},
                             {"vignetteHighlights", "", &p.vignetteHighlights, 0},
                             {"shadowTint", "", &p.shadowTint},
                             {"encodingGamma", "", &p.encodingGamma, 0, 4, true}};
    for (int i = 0; i < 3; ++i) {
        out.push_back({"curveSplit" + std::to_string(i), "PC_" + std::to_string(i + 1), &p.curveSplits[i], 0});
        out.push_back({"calibrationHue" + std::to_string(i), "", &p.calibrationHue[i]});
        out.push_back({"calibrationSat" + std::to_string(i), "", &p.calibrationSat[i]});
    }
    for (int i = 0; i < 8; ++i) {
        const char band = "ROYGABPM"[i];
        out.push_back({"hslHue" + std::to_string(i), std::string("HA_") + band, &p.hslHue[i]});
        out.push_back({"hslSat" + std::to_string(i), std::string("SA_") + band, &p.hslSat[i]});
        out.push_back({"hslLum" + std::to_string(i), std::string("LA_") + band, &p.hslLum[i]});
    }
    const auto wheel = [&](const std::string& name, CrWheel& w, const char* h, const char* s, const char* l) {
        out.push_back({name + "Hue", h, &w.hue, 0, 360});
        out.push_back({name + "Sat", s, &w.sat, 0});
        out.push_back({name + "Lum", l, &w.lum});
    };
    wheel("gradeShadows", p.gradeShadows, "STSH", "STSS", "CgSL");
    wheel("gradeMidtones", p.gradeMidtones, "CgMH", "CgMS", "CgML");
    wheel("gradeHighlights", p.gradeHighlights, "STHH", "STHS", "CgHL");
    wheel("gradeGlobal", p.gradeGlobal, "CgGH", "CgGS", "CgGL");
    return out;
}

std::array<CrCurve, 4> crCurves(CameraRaw& p)
{
    return {{{"pointCurve", "Crv ", &p.pointCurve},
             {"pointCurveRed", "CrvR", &p.pointCurveRed},
             {"pointCurveGreen", "CrvG", &p.pointCurveGreen},
             {"pointCurveBlue", "CrvB", &p.pointCurveBlue}}};
}

// Texte historique des actions, indépendant de la langue. Les valeurs par défaut sont omises.
std::string crEncode(CameraRaw p)
{
    CameraRaw defaults;
    const auto fields = crFields(p), base = crFields(defaults);
    std::string text;
    auto name = [&](std::string_view n) {
        if (!text.empty()) text += ';';
        text += n;
        text += '=';
    };
    auto number = [&](float v) {
        char b[32];
        auto out = std::to_chars(b, b + sizeof b, v, std::chars_format::general, 9);
        text.append(b, out.ptr);
    };
    for (size_t i = 0; i < fields.size(); ++i)
        if (*fields[i].value != *base[i].value) {
            name(fields[i].name);
            number(*fields[i].value);
        }
    if (p.vignetteStyle != defaults.vignetteStyle) {
        name("vignetteStyle");
        number(static_cast<float>(p.vignetteStyle));
    }
    for (const auto& c : crCurves(p)) {
        if (c.points->empty()) continue;
        name(c.name);
        for (const auto& pt : *c.points) {
            if (text.back() != '=') text += ' ';
            number(pt[0]);
            text += ',';
            number(pt[1]);
        }
    }
    return text;
}

std::optional<CameraRaw> crDecode(std::string_view text)
{
    if (text.size() > 32767) return {};
    CameraRaw p;
    auto fields = crFields(p);
    auto curves = crCurves(p);
    auto pop = [](std::string_view& src, char sep) {
        size_t end = src.find(sep);
        auto part = src.substr(0, end);
        src.remove_prefix(end == std::string_view::npos ? src.size() : end + 1);
        return part;
    };
    auto number = [](std::string_view value, float& v) {
        auto result = std::from_chars(value.data(), value.data() + value.size(), v);
        return result.ec == std::errc{} && result.ptr == value.data() + value.size() && std::isfinite(v);
    };
    while (!text.empty()) {
        auto value = pop(text, ';');
        auto key = pop(value, '=');
        if (value.empty()) return {};
        if (key == "vignetteStyle") {
            if (value.size() != 1 || value[0] < '0' || value[0] > '2') return {};
            p.vignetteStyle = static_cast<CrVignetteStyle>(value[0] - '0');
        } else if (auto field = std::ranges::find(fields, key, &CrField::name); field != fields.end()) {
            if (!number(value, *field->value)) return {};
        } else if (auto curve = std::ranges::find(curves, key, &CrCurve::name); curve != curves.end()) {
            while (!value.empty()) {
                auto xy = pop(value, ' ');
                auto x = pop(xy, ',');
                std::array<float, 2> pt;
                if (curve->points->size() >= 16 || !number(x, pt[0]) || !number(xy, pt[1])) return {};
                curve->points->push_back(pt);
            }
            if (!crValidateCurve(*curve->points).empty()) return {};
        } else
            return {};
    }
    return p;
}
} // namespace img

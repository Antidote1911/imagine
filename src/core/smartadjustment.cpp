#include "smartadjustment.h"

#include "base64.h"

#include <array>
#include <charconv>
#include <cmath>
#include <string_view>

namespace img {
namespace {

constexpr std::string_view kAdjustment = "x:adj=";

// Les dix nombres dans l'ordre de la boîte. Les positions des curseurs, moins précises, sont
// ignorées. Dans un PSD, l'identifiant 781 sans Fltr donne les valeurs par défaut.
std::optional<ShadowsHighlights> storedShadows(const SmartFilter& filter, bool defaultsOnly)
{
    ShadowsHighlights p;
    struct Field {
        float& value;
        float low, high;
    };
    const std::array<Field, 10> fields{{
        {p.shadowAmount, 0, 100}, {p.shadowTone, 0, 100}, {p.shadowRadius, 0, 2500},
        {p.highlightAmount, 0, 100}, {p.highlightTone, 0, 100}, {p.highlightRadius, 0, 2500},
        {p.color, -100, 100}, {p.midtone, -100, 100}, {p.blackClip, 0, 50}, {p.whiteClip, 0, 50},
    }};
    size_t i = 0;
    for (const std::string& value : filter.values) {
        if (!value.starts_with("s:")) continue;
        if (i == fields.size()) return std::nullopt;
        const auto& field = fields[i++];
        float x = 0;
        const char* end = value.data() + value.size();
        const auto read = std::from_chars(value.data() + 2, end, x);
        if (read.ec != std::errc() || read.ptr != end || !std::isfinite(x) || x < field.low || x > field.high) return std::nullopt;
        if (defaultsOnly && std::abs(x - field.value) > 1e-4f) return std::nullopt;
        field.value = x;
    }
    if (i != 0 && i != fields.size()) return std::nullopt;
    return p;
}

} // namespace

std::string smartAdjustmentValue(const Adjustment& adjustment)
{
    return std::string(kAdjustment) + base64Encode(encodeAdjustment(adjustment));
}

std::optional<Adjustment> storedSmartAdjustment(const std::vector<std::string>& values)
{
    for (const std::string& v : values)
        if (v.starts_with(kAdjustment)) {
            const auto bytes = base64Decode(std::string_view(v).substr(kAdjustment.size()));
            if (bytes) return decodeAdjustment(bytes->data(), bytes->size());
            break;
        }
    return std::nullopt;
}

std::optional<ShadowsHighlights> smartShadows(const SmartFilter& filter)
{
    return storedShadows(filter, false);
}

bool defaultSmartShadows(const SmartFilter& filter)
{
    return storedShadows(filter, true).has_value();
}

PlaneFilter recordedAdjustmentFilter(const SmartFilter& filter)
{
    // Niveaux enregistré par Auto dans un PSD : mesuré de nouveau sur ce que le filtre reçoit (PhotoCraft #28028)
    if (const bool tone = filter.command == "image.autoTone"; tone || filter.command == "image.autoContrast")
        return [kind = tone ? AutoLevels::Tone : AutoLevels::Contrast](Plane& layer, const Rect& area, const Mask& mask) {
            return applyAdjustment(layer, area, autoLevels(layer, area, kind), mask);
        };
    if (!filter.command.starts_with("image.adjustments.")) return {};
    if (filter.command == "image.adjustments.shadowsHighlights") {
        const auto p = storedShadows(filter, false);
        if (!p) return {};
        return [p = *p](Plane& layer, const Rect& area, const Mask& mask) { return shadowsHighlights(layer, area, p, mask); };
    }
    if (filter.command == "image.adjustments.equalize")
        return [](Plane& layer, const Rect& area, const Mask& mask) { return equalize(layer, area, mask, true); };
    std::optional<Adjustment> adjustment;
    if (filter.command == "image.adjustments.invert") adjustment.emplace().kind = Adjustment::Kind::Invert;
    else if (filter.command == "image.adjustments.desaturate") adjustment.emplace().kind = Adjustment::Kind::Desaturate;
    else adjustment = storedSmartAdjustment(filter.values);
    if (!adjustment) return {};
    return [a = std::move(*adjustment)](Plane& layer, const Rect& area, const Mask& mask) { return applyAdjustment(layer, area, a, mask); };
}

} // namespace img

#include "hdt.h"

#include "psd/psdio.h"

#include <algorithm>
#include <cmath>

namespace img {
namespace {

using Method = HdrToning::Method;
constexpr std::array methods{Method::HighlightCompression, Method::ExposureGamma, Method::EqualizeHistogram, Method::LocalAdaptation};

bool valid(const HdrPreset& preset)
{
    const auto& t = preset.tone;
    const auto within = [](float x, float lo, float hi) { return x >= lo && x <= hi; };
    if (!within(t.radius, 1, 500) || !within(t.strength, .1f, 4) || !within(t.detail, -100, 300) ||
        !within(t.gamma, .01f, 9.99f) || !within(t.exposure, -5, 5) || !within(preset.globalGamma, .01f, 9.99f) ||
        !within(preset.globalExposure, -5, 5) || preset.reserved > 1) return false;
    for (float v : {t.shadow, t.highlight, t.vibrance, t.saturation})
        if (!within(v, -100, 100)) return false;
    if (t.curve.size() == 1 || t.curve.size() > 256 || (!t.corners.empty() && t.corners.size() != t.curve.size())) return false;
    int last = -1;
    for (auto [x, y] : t.curve) {
        if (!within(x, 0, 1) || !within(y, 0, 1)) return false;
        const int level = static_cast<int>(std::lround(x * 255));
        if (level <= last) return false;
        last = level;
    }
    return true;
}

} // namespace

std::optional<HdrPreset> readHdt(std::span<const uint8_t> bytes)
{
    if (bytes.size() > kMaxHdtBytes) return {};
    try {
        psd::Reader r(bytes);
        if (r.tag() != "hdrt" || r.u32() != 3) return {};
        HdrPreset preset;
        auto& t = preset.tone;
        t.strength = r.f32();
        if (r.u32() != 2) return {};
        r.skip(uint64_t(r.u32()) * 2); // nom de la courbe en UTF-16
        if (r.u16() != 2) return {};
        const int count = r.u16();
        if (count < 2 || count > 256) return {};
        for (int i = 0; i < count; ++i) {
            const auto y = r.u16(), x = r.u16();
            t.curve.emplace_back(x / 255.f, y / 255.f);
        }
        for (int i = 0; i < count; ++i) {
            const auto smooth = r.u8();
            if (smooth > 1) return {};
            t.corners.push_back(!smooth);
        }
        if (r.u64() != 0) return {};
        t.radius = r.f32();
        const auto method = r.u32();
        if (method >= methods.size()) return {};
        t.method = methods[method];
        preset.globalExposure = r.f32();
        preset.globalGamma = r.f32();
        if (r.tag() != "hdra" || r.u32() != 6) return {};
        t.exposure = r.f32();
        t.saturation = r.f32();
        t.detail = r.f32();
        t.shadow = r.f32();
        t.highlight = r.f32();
        t.gamma = r.f32();
        t.vibrance = r.f32();
        preset.reserved = r.u8();
        const auto smooth = r.u8();
        if (smooth > 1 || !r.atEnd() || !valid(preset)) return {};
        t.smoothEdges = smooth != 0;
        return preset;
    } catch (const psd::PsdError&) {
        return {};
    }
}

std::vector<uint8_t> writeHdt(const HdrPreset& preset)
{
    if (!valid(preset)) return {};
    const auto& t = preset.tone;
    const auto method = std::find(methods.begin(), methods.end(), t.method);
    if (method == methods.end()) return {};
    psd::Writer w;
    w.tag("hdrt");
    w.u32(3);
    w.f32(t.strength);
    w.u32(2);
    constexpr char name[] = "Default";
    w.u32(sizeof name);
    for (char c : name) w.u16(static_cast<uint16_t>(c));
    w.u16(2);
    const auto& points = t.curve.empty() ? CurvePoints{{0, 0}, {1, 1}} : t.curve;
    w.u16(static_cast<uint16_t>(points.size()));
    for (auto [x, y] : points) {
        w.u16(static_cast<uint16_t>(std::lround(y * 255)));
        w.u16(static_cast<uint16_t>(std::lround(x * 255)));
    }
    for (size_t i = 0; i < points.size(); ++i) w.u8(t.corners.empty() || !t.corners[i]);
    w.u64(0);
    w.f32(t.radius);
    w.u32(static_cast<uint32_t>(method - methods.begin()));
    w.f32(preset.globalExposure);
    w.f32(preset.globalGamma);
    w.tag("hdra");
    w.u32(6);
    for (float v : {t.exposure, t.saturation, t.detail, t.shadow, t.highlight, t.gamma, t.vibrance}) w.f32(v);
    w.u8(preset.reserved);
    w.u8(t.smoothEdges);
    return std::move(w.out);
}

} // namespace img

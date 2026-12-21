#include "adobepresets.h"

#include "psd/psdio.h"
#include "psd/psdstyle.h"

#include <cmath>

namespace img {
namespace {

using Kind = Adjustment::Kind;
using Space = Adjustment::ToneSpace;

bool validExposure(const Adjustment& a)
{
    return a.exposure >= -20 && a.exposure <= 20 && a.offset >= -.5f && a.offset <= .5f && a.gamma >= .01f && a.gamma <= 9.99f;
}

bool validSelective(const Adjustment& a)
{
    for (const auto& range : a.selective)
        for (const float v : range)
            if (!(v >= -100 && v <= 100)) return false;
    return true;
}

} // namespace

std::optional<Adjustment> readCha(std::span<const uint8_t> bytes, Space space)
{
    if (bytes.size() != kChaBytes) return {};
    psd::Reader r(bytes);
    if (r.u16() != 1) return {};
    const int mono = r.u16();
    if (mono > 1) return {};
    Adjustment a{.kind = Kind::ChannelMixer, .monochrome = mono != 0, .toneSpace = space};
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 5; ++j) {
            const int v = r.i16();
            if (v < -200 || v > 200) return {};
            if (space == Space::Cmyk) a.inkMixer[i][j] = v / 100.f;
            else if (i == 3 || j == 3) {
                if (v != 0) return {}; // le mélange utilise le noir
            } else a.mixer[i][j == 4 ? 3 : j] = v / 100.f;
        }
    }
    return a;
}

std::vector<uint8_t> writeCha(const Adjustment& a)
{
    if (a.kind != Kind::ChannelMixer) return {};
    psd::Writer w;
    w.u16(1);
    w.u16(a.monochrome);
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 5; ++j) {
            float v = 0;
            if (a.toneSpace == Space::Cmyk) v = a.inkMixer[i][j];
            else if (i < 3 && j != 3) v = a.mixer[i][j == 4 ? 3 : j];
            if (!(v >= -2 && v <= 2)) return {};
            w.i16(static_cast<int>(std::lround(v * 100)));
        }
    }
    return std::move(w.out);
}

std::optional<Adjustment> readEap(std::span<const uint8_t> bytes)
{
    if (bytes.size() != kEapBytes) return {};
    psd::Reader r(bytes);
    if (r.u16() != 1) return {};
    Adjustment a{.kind = Kind::Exposure, .exposure = r.f32(), .offset = r.f32(), .gamma = r.f32()};
    if (!validExposure(a)) return {};
    return a;
}

std::vector<uint8_t> writeEap(const Adjustment& a)
{
    if (a.kind != Kind::Exposure || !validExposure(a)) return {};
    psd::Writer w;
    w.u16(1);
    w.f32(a.exposure);
    w.f32(a.offset);
    w.f32(a.gamma);
    return std::move(w.out);
}

// Le fichier ASV reprend le bloc « selc » du PSD. Photoshop ignore la première
// ligne réservée et la remet à zéro quand il réenregistre le réglage.
std::optional<Adjustment> readAsv(std::span<const uint8_t> bytes)
{
    if (bytes.size() != kAsvBytes || bytes[2] || bytes[3] > 1) return {};
    auto a = psd::parseAdjustment("selc", bytes, nullptr, {});
    if (!a || !validSelective(*a)) return {};
    return a;
}

std::vector<uint8_t> writeAsv(const Adjustment& a)
{
    if (a.kind != Kind::SelectiveColor || !validSelective(a)) return {};
    return *psd::writeAdjustment(a, {}).front().data;
}

} // namespace img

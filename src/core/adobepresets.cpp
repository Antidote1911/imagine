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

bool validHue(float h, float s, float l, bool colorize)
{
    return h >= (colorize ? 0 : -180) && h <= (colorize ? 360 : 180) && s >= (colorize ? 0 : -100) && s <= 100 && l >= -100 && l <= 100;
}

bool validHues(const Adjustment& a)
{
    if (!validHue(a.hue, a.saturation, a.lightness, a.colorize)) return false;
    if (a.hueHidden) {
        const auto& t = *a.hueHidden;
        if (!validHue(t[0], t[1], t[2], !a.colorize)) return false;
    }
    for (const auto& range : a.ranges) {
        if (!validHue(range.hue, range.saturation, range.lightness, false)) return false;
        for (const float v : range.bounds)
            if (!std::isfinite(v) || std::abs(v) > 720) return false;
    }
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

std::optional<Adjustment> readAhu(std::span<const uint8_t> bytes)
{
    if (bytes.size() != kAhuBytes && bytes.size() != kMaxAhuBytes) return {};
    // Les préréglages livrés avec Photoshop ont 100 octets. La version 28.1
    // ajoute les six pastilles de couleur et sept emplacements de 8 octets.
    // Ne pas importer silencieusement des réglages supplémentaires inconnus.
    psd::Reader r(bytes);
    if (r.u16() != 2 || r.u8() > 1 || r.u8() != 0) return {};
    const int tint = r.i16();
    if (tint < -180 || tint > 180) return {};
    r.skip(10);
    for (int i = 0; i < 6; ++i) {
        int first = r.u16(), previous = first;
        if (first >= 360) return {};
        for (int j = 1; j < 4; ++j) {
            int v = r.u16();
            if (v >= 360) return {};
            if (v < previous) v += 360;
            if (v < previous || v >= first + 360) return {};
            previous = v;
        }
        r.skip(6);
    }
    if (!r.atEnd()) {
        for (int i = 0; i < 6; ++i)
            if (r.u16() > 360 || r.u16() > 100 || r.u16() > 100) return {};
        for (int i = 0; i < 7; ++i)
            if (r.u64() != 0x7ff8000000000000ULL) return {};
    }
    auto a = psd::parseAdjustment("hue2", bytes.first(kAhuBytes), nullptr, {});
    if (!a || !validHues(*a)) return {};
    return a;
}

std::vector<uint8_t> writeAhu(const Adjustment& a)
{
    if (a.kind != Kind::HueSaturation || !validHues(a)) return {};
    return *psd::writeAdjustment(a, {}).front().data;
}

// Un fichier BLW contient le descripteur du bloc « blwh ». Contrairement au
// calque PSD, un préréglage incomplet ne doit pas remplacer les valeurs en cours.
std::optional<Adjustment> readBlw(std::span<const uint8_t> bytes)
{
    if (bytes.size() > kMaxBlwBytes) return {};
    try {
        psd::Reader r(bytes);
        auto d = psd::readVersioned(r);
        if (!r.atEnd()) return {};
        Adjustment a{.kind = Kind::BlackWhite};
        constexpr std::array keys{"Rd  ", "Yllw", "Grn ", "Cyn ", "Bl  ", "Mgnt"};
        for (size_t i = 0; i < keys.size(); ++i) {
            const auto v = d.number(keys[i]);
            if (!v || !(*v >= -200 && *v <= 300) || *v != std::round(*v)) return {};
            a.bwWeights[i] = static_cast<float>(*v);
        }
        const auto* useTint = d.get("useTint");
        if (!useTint || useTint->type != psd::Value::Type::Boolean) return {};
        a.bwTint = d.flag("useTint", false);
        const auto* color = d.obj("tintColor");
        if (!color || color->classId != "RGBC") return {};
        constexpr std::array channels{"Rd  ", "Grn ", "Bl  "};
        for (size_t i = 0; i < channels.size(); ++i) {
            const auto v = color->number(channels[i]);
            if (!v || !(*v >= 0 && *v <= 255)) return {};
            a.tintColor[i] = static_cast<float>(*v / 255.);
        }
        return a;
    } catch (const psd::PsdError&) {
        return {};
    }
}

std::vector<uint8_t> writeBlw(const Adjustment& a)
{
    if (a.kind != Kind::BlackWhite) return {};
    for (float v : a.bwWeights)
        if (!(v >= -200 && v <= 300)) return {};
    for (float v : a.tintColor)
        if (!(v >= 0 && v <= 1)) return {};
    return *psd::writeAdjustment(a, {}).front().data;
}

} // namespace img

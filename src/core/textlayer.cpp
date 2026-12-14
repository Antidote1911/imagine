#include "textlayer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace img {

std::string TextContent::layerName() const
{
    std::string line = text.substr(0, text.find('\n'));
    // Au plus 30 caractères (UTF-8 : on ne coupe pas un caractère)
    size_t chars = 0, i = 0;
    while (i < line.size() && chars < 30) {
        const unsigned char c = static_cast<unsigned char>(line[i]);
        i += c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        ++chars;
    }
    line = line.substr(0, std::min(i, line.size()));
    return line;
}

void TextContent::transform(const std::array<double, 6>& b)
{
    const std::array<double, 6> a = m;
    m = {b[0] * a[0] + b[2] * a[1], b[1] * a[0] + b[3] * a[1], b[0] * a[2] + b[2] * a[3], b[1] * a[2] + b[3] * a[3],
         b[0] * a[4] + b[2] * a[5] + b[4], b[1] * a[4] + b[3] * a[5] + b[5]};
}

std::optional<std::pair<double, double>> TextContent::unmap(double x, double y) const
{
    const double det = m[0] * m[3] - m[2] * m[1];
    if (std::abs(det) < 1e-12) return std::nullopt;
    const double dx = x - m[4], dy = y - m[5];
    return std::pair{(m[3] * dx - m[2] * dy) / det, (-m[1] * dx + m[0] * dy) / det};
}

namespace {

void put32(std::vector<uint8_t>& o, uint32_t v)
{
    for (int i = 0; i < 4; ++i) o.push_back(static_cast<uint8_t>(v >> (8 * i)));
}

void putF(std::vector<uint8_t>& o, float v)
{
    uint32_t b;
    std::memcpy(&b, &v, 4);
    put32(o, b);
}

void putD(std::vector<uint8_t>& o, double v)
{
    uint64_t b;
    std::memcpy(&b, &v, 8);
    for (int i = 0; i < 8; ++i) o.push_back(static_cast<uint8_t>(b >> (8 * i)));
}

void putS(std::vector<uint8_t>& o, const std::string& s)
{
    put32(o, static_cast<uint32_t>(s.size()));
    o.insert(o.end(), s.begin(), s.end());
}

} // namespace

std::vector<uint8_t> encodeText(const TextContent& t)
{
    std::vector<uint8_t> o;
    put32(o, 6); // version (2 : réglages du panneau Caractère à la fin ; 3 : puis ceux du panneau Paragraphe ; 4 : OpenType ; 5 : déformation ; 6 : styles)
    putS(o, t.text);
    putS(o, t.family);
    putS(o, t.style);
    putF(o, t.size);
    for (float v : t.color) putF(o, v);
    o.push_back(static_cast<uint8_t>(t.align));
    o.push_back(static_cast<uint8_t>(t.antialias));
    o.push_back(static_cast<uint8_t>((t.vertical ? 1 : 0) | (t.box ? 2 : 0)));
    putD(o, t.boxW);
    putD(o, t.boxH);
    for (double v : t.m) putD(o, v);
    putF(o, t.leading);
    put32(o, static_cast<uint32_t>(t.tracking));
    o.push_back(static_cast<uint8_t>(t.kerning));
    putF(o, t.hscale);
    putF(o, t.vscale);
    putF(o, t.baselineShift);
    o.push_back(t.styles);
    o.push_back(static_cast<uint8_t>(t.justify));
    for (float v : {t.indentLeft, t.indentRight, t.indentFirst, t.spaceBefore, t.spaceAfter}) putF(o, v);
    o.push_back(t.hyphenate ? 1 : 0);
    put32(o, t.openType);
    put32(o, t.stylisticSets);
    o.push_back(t.warpStyle);
    o.push_back(t.warpVertical ? 1 : 0);
    for (float v : {t.warpBend, t.warpHDistort, t.warpVDistort}) putF(o, v);
    putS(o, t.charStyle);
    putS(o, t.paraStyle);
    return o;
}

std::optional<TextContent> decodeText(const uint8_t* p, size_t size)
{
    const uint8_t* end = p + size;
    bool ok = true;
    const auto u8 = [&]() -> uint8_t {
        if (p >= end) {
            ok = false;
            return 0;
        }
        return *p++;
    };
    const auto u32 = [&]() -> uint32_t {
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) v |= static_cast<uint32_t>(u8()) << (8 * i);
        return v;
    };
    const auto f32 = [&]() {
        const uint32_t b = u32();
        float v;
        std::memcpy(&v, &b, 4);
        return std::isfinite(v) ? v : 0.f;
    };
    const auto f64 = [&]() {
        uint64_t b = 0;
        for (int i = 0; i < 8; ++i) b |= static_cast<uint64_t>(u8()) << (8 * i);
        double v;
        std::memcpy(&v, &b, 8);
        return std::isfinite(v) ? v : 0.0;
    };
    const auto str = [&]() {
        const uint32_t n = u32();
        if (!ok || n > static_cast<size_t>(end - p)) {
            ok = false;
            return std::string();
        }
        std::string s(reinterpret_cast<const char*>(p), n);
        p += n;
        return s;
    };
    const uint32_t version = u32();
    if (version < 1 || version > 6) return std::nullopt;
    TextContent t;
    t.text = str();
    t.family = str();
    t.style = str();
    t.size = f32();
    for (float& v : t.color) v = f32();
    t.align = static_cast<TextContent::Align>(std::min<uint8_t>(u8(), 2));
    t.antialias = static_cast<TextContent::AntiAlias>(std::min<uint8_t>(u8(), 6));
    const uint8_t flags = u8();
    t.vertical = flags & 1;
    t.box = flags & 2;
    t.boxW = f64();
    t.boxH = f64();
    for (double& v : t.m) v = f64();
    if (version >= 2) {
        t.leading = std::clamp(f32(), 0.f, 10000.f);
        t.tracking = std::clamp(static_cast<int32_t>(u32()), -1000, 10000);
        t.kerning = static_cast<TextContent::Kerning>(std::min<uint8_t>(u8(), 2));
        t.hscale = std::clamp(f32(), 0.f, 1000.f);
        t.vscale = std::clamp(f32(), 0.f, 1000.f);
        t.baselineShift = std::clamp(f32(), -10000.f, 10000.f);
        t.styles = u8();
        if (t.hscale <= 0) t.hscale = 100;
        if (t.vscale <= 0) t.vscale = 100;
    }
    if (version >= 3) {
        t.justify = static_cast<TextContent::Justify>(std::min<uint8_t>(u8(), 4));
        for (float* v : {&t.indentLeft, &t.indentRight, &t.indentFirst, &t.spaceBefore, &t.spaceAfter}) *v = std::clamp(f32(), -10000.f, 10000.f);
        t.hyphenate = u8() != 0;
    }
    if (version >= 4) {
        t.openType = u32() & 0x1fff;
        t.stylisticSets = u32() & 0xfffff;
    }
    if (version >= 5) {
        t.warpStyle = u8();
        if (t.warpStyle == 1 || t.warpStyle > 16) t.warpStyle = 0; // pas de déformation personnalisée sur un texte
        t.warpVertical = u8() != 0;
        for (float* v : {&t.warpBend, &t.warpHDistort, &t.warpVDistort}) *v = std::clamp(f32(), -100.f, 100.f);
    }
    if (version >= 6) {
        t.charStyle = str();
        t.paraStyle = str();
    }
    if (!ok || t.size <= 0 || t.size > 10000) return std::nullopt;
    return t;
}

} // namespace img

#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Le fichier de PhotoCraft (codecs/dicom.rs synth) : méta en VR explicite, puis les éléments du groupe 0028 et les pixels
inline std::vector<uint8_t> dicomFixture(const std::string& ts, bool explicitVr, uint16_t planar, uint16_t rows, uint16_t cols, uint16_t samples, uint16_t bits, std::string photometric, const std::vector<uint8_t>& pixels, std::string frames = {}, bool encapsulated = false)
{
    std::vector<uint8_t> b(128, 0);
    b.insert(b.end(), {'D', 'I', 'C', 'M'});
    const auto le16 = [&](uint16_t v) { b.insert(b.end(), {static_cast<uint8_t>(v), static_cast<uint8_t>(v >> 8)}); };
    const auto le32 = [&](uint32_t v) { le16(static_cast<uint16_t>(v)), le16(static_cast<uint16_t>(v >> 16)); };
    std::string uid = ts;
    if (uid.size() % 2) uid.push_back('\0');
    le16(2), le16(0x10), b.insert(b.end(), {'U', 'I'}), le16(static_cast<uint16_t>(uid.size())), b.insert(b.end(), uid.begin(), uid.end());
    const auto us = [&](uint16_t e, uint16_t v) {
        le16(0x28), le16(e);
        if (explicitVr) b.insert(b.end(), {'U', 'S'}), le16(2);
        else le32(2);
        le16(v);
    };
    us(0x10, rows), us(0x11, cols), us(0x02, samples), us(0x06, planar);
    if (photometric.size() % 2) photometric.push_back('\0');
    le16(0x28), le16(0x04);
    if (explicitVr) b.insert(b.end(), {'C', 'S'}), le16(static_cast<uint16_t>(photometric.size()));
    else le32(static_cast<uint32_t>(photometric.size()));
    b.insert(b.end(), photometric.begin(), photometric.end());
    us(0x100, bits), us(0x101, bits), us(0x102, static_cast<uint16_t>(bits - 1)), us(0x103, 0);
    if (!frames.empty()) {
        if (frames.size() % 2) frames.push_back(' ');
        le16(0x28), le16(0x08);
        if (explicitVr) b.insert(b.end(), {'I', 'S'}), le16(static_cast<uint16_t>(frames.size()));
        else le32(static_cast<uint32_t>(frames.size()));
        b.insert(b.end(), frames.begin(), frames.end());
    }
    le16(0x7fe0), le16(0x10);
    if (explicitVr) b.insert(b.end(), {'O', 'B'}), le16(0);
    le32(encapsulated ? 0xffffffffu : static_cast<uint32_t>(pixels.size()));
    b.insert(b.end(), pixels.begin(), pixels.end());
    return b;
}

// Un ou deux fragments par image, avec ou sans table de décalages de base.
inline std::vector<uint8_t> dicomFragments(const std::vector<std::vector<uint8_t>>& frames, bool offsets, bool split = false)
{
    std::vector<uint8_t> b;
    const auto le32 = [&](uint32_t v) {
        for (int k = 0; k < 4; ++k) b.push_back(uint8_t(v >> (8 * k)));
    };
    le32(0xe000fffe);
    le32(offsets ? uint32_t(frames.size() * 4) : 0);
    uint32_t pos = 0;
    if (offsets) {
        for (const auto& frame : frames) {
            le32(pos);
            pos += (split ? 16 : 8) + uint32_t(frame.size() + frame.size() % 2);
        }
    }
    for (const auto& frame : frames) {
        auto begin = frame.begin();
        if (split) {
            const auto cut = frame.size() / 4 * 2;
            le32(0xe000fffe);
            le32(uint32_t(cut));
            b.insert(b.end(), begin, begin + cut);
            begin += cut;
        }
        le32(0xe000fffe);
        le32(uint32_t(frame.end() - begin + frame.size() % 2));
        b.insert(b.end(), begin, frame.end());
        if (b.size() % 2) b.push_back(0);
    }
    le32(0xe0ddfffe);
    le32(0);
    return b;
}

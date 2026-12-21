#include "acv.h"

#include "psd/psdio.h"

#include <cmath>

namespace img {
namespace {

bool readCurve(psd::Reader& r, CurveRecords& curves, unsigned channel)
{
    const int count = r.u16();
    if (count < 2 || count > 19) return false;
    CurvePoints points;
    int previous = -1;
    for (int i = 0; i < count; ++i) {
        const int y = r.u16(), x = r.u16();
        if (x > 255 || y > 255 || x <= previous) return false;
        points.emplace_back(x / 255.f, y / 255.f);
        previous = x;
    }
    const bool identity = count == 2 && points[0] == std::pair{0.f, 0.f} && points[1] == std::pair{1.f, 1.f};
    if (channel >= curves.size()) return identity;
    if (identity) points.clear();
    curves[channel] = std::move(points);
    return true;
}

} // namespace

std::optional<CurveRecords> readAcv(std::span<const uint8_t> bytes)
{
    if (bytes.size() > kMaxAcvBytes) return {};
    try {
        psd::Reader r(bytes);
        const unsigned version = r.u16(), header = r.u16();
        CurveRecords curves;
        // Photoshop 28.1 réenregistre les courbes en version 5 avec les mêmes paires de points.
        if (version == 4 || version == 5) {
            if (!header || header > 62) return {};
            for (unsigned i = 0; i < header; ++i)
                if (!readCurve(r, curves, i)) return {};
        } else if (version == 1) {
            // Les premières versions indiquent les couches par un masque de bits.
            for (unsigned i = 0; i < 16; ++i)
                if ((header & (1u << i)) && !readCurve(r, curves, i)) return {};
            if (!r.atEnd()) {
                if (r.tag() != "Crv " || r.u16() != 4) return {};
                const auto count = r.u32();
                if (count > 62) return {};
                uint64_t seen = 0;
                for (uint32_t i = 0; i < count; ++i) {
                    const unsigned channel = r.u16();
                    if (channel >= 62 || (seen & (uint64_t{1} << channel)) || !readCurve(r, curves, channel)) return {};
                    seen |= uint64_t{1} << channel;
                }
            } else if (!header) return {};
        } else return {};
        if (!r.atEnd()) return {};
        return curves;
    } catch (const psd::PsdError&) {
        return {};
    }
}

std::vector<uint8_t> writeAcv(const CurveRecords& curves)
{
    psd::Writer w;
    w.u16(4);
    w.u16(static_cast<uint16_t>(curves.size()));
    const CurvePoints diagonal{{0, 0}, {1, 1}};
    for (const auto& points : curves) {
        const auto& curve = points.empty() ? diagonal : points;
        if (curve.size() < 2 || curve.size() > 19) return {};
        w.u16(static_cast<uint16_t>(curve.size()));
        int previous = -1;
        for (auto [x, y] : curve) {
            if (!(x >= 0 && x <= 1 && y >= 0 && y <= 1)) return {};
            const int input = static_cast<int>(std::lround(255 * x));
            if (input <= previous) return {};
            previous = input;
            w.u16(static_cast<uint16_t>(std::lround(255 * y)));
            w.u16(static_cast<uint16_t>(input));
        }
    }
    return std::move(w.out);
}

// Un fichier AMP est une suite de tables de 256 octets sans en-tête.
// Trois tables seules correspondent directement aux composantes RVB.
std::optional<CurveRecords> readAmp(std::span<const uint8_t> bytes, AmpTarget target)
{
    if (bytes.empty() || bytes.size() > kMaxAmpBytes || bytes.size() % 256) return {};
    CurveRecords curves;
    const auto count = bytes.size() / 256;
    const bool rgbOnly = count == 3;
    if (target == AmpTarget::Single && rgbOnly) {
        // Pondération et arrondi relevés sur les tables converties en gris par Photoshop 28.1.
        for (size_t i = 0; i < 256; ++i) {
            const int gray = (4915 * bytes[i] + 9667 * bytes[i + 256] + 1802 * bytes[i + 512] + 8192) >> 14;
            curves[0].emplace_back(i / 255.f, gray / 255.f);
        }
        return curves;
    }
    const size_t active = target == AmpTarget::Single ? 1 : target == AmpTarget::Cmyk ? 5 : 4;
    for (size_t i = 0; i < count; ++i) {
        const size_t c = rgbOnly ? i + 1 : i;
        if (c >= active) continue;
        auto& curve = curves[c];
        for (size_t j = 0; j < 256; ++j) curve.emplace_back(j / 255.f, bytes[i * 256 + j] / 255.f);
    }
    return curves;
}

std::vector<uint8_t> writeAmp(const CurveRecords& curves, AmpTarget target)
{
    std::array<std::array<uint8_t, 256>, 5> tables;
    std::array<bool, 5> changed{};
    for (size_t c = 0; c < tables.size(); ++c) {
        const auto& points = curves[c];
        if (!points.empty() && points.size() != 256) return {};
        for (size_t i = 0; i < 256; ++i) {
            const float x = i / 255.f;
            const auto v = points.empty() ? x : points[i].second;
            if (!(v >= 0 && v <= 1) || (!points.empty() && !(std::abs(points[i].first - x) < .5f / 255))) return {};
            tables[c][i] = static_cast<uint8_t>(std::lround(255 * v));
            if (tables[c][i] != i) changed[c] = true;
        }
    }
    std::vector<uint8_t> out;
    const auto append = [&](const auto& t) { out.insert(out.end(), t.begin(), t.end()); };
    if (target == AmpTarget::Single) append(tables[0]);
    else if (target == AmpTarget::Rgb && !changed[0]) {
        for (size_t i = 1; i < 4; ++i) append(tables[i]);
    } else {
        for (const auto& table : tables) append(table);
        // Une table neutre après le noir, comme dans les fichiers CMJN de Photoshop.
        if (target == AmpTarget::Cmyk && changed[4])
            for (int v = 0; v < 256; ++v) out.push_back(static_cast<uint8_t>(v));
    }
    return out;
}

} // namespace img

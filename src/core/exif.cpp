#include "exif.h"

#include <cmath>
#include <cstring>
#include <limits>

namespace img {

namespace {

// Un bloc TIFF (en-tête « II*\0 » ou « MM\0* ») et ses répertoires
struct Tiff {
    const uint8_t* p;
    size_t n;
    bool little;

    bool has(size_t at, size_t len) const { return at <= n && len <= n - at; }
    uint16_t u16(size_t at) const
    {
        if (!has(at, 2)) return 0;
        return little ? static_cast<uint16_t>(p[at] | p[at + 1] << 8) : static_cast<uint16_t>(p[at] << 8 | p[at + 1]);
    }
    uint32_t u32(size_t at) const
    {
        if (!has(at, 4)) return 0;
        return little ? static_cast<uint32_t>(p[at] | p[at + 1] << 8 | p[at + 2] << 16 | static_cast<uint32_t>(p[at + 3]) << 24)
                      : static_cast<uint32_t>(static_cast<uint32_t>(p[at]) << 24 | p[at + 1] << 16 | p[at + 2] << 8 | p[at + 3]);
    }
    // Valeur d'une entrée : en place si elle tient dans 4 octets, sinon à l'adresse donnée
    size_t valueAt(size_t entry, size_t bytes) const { return bytes <= 4 ? entry + 8 : u32(entry + 8); }
};

std::string ascii(const Tiff& t, size_t entry)
{
    const uint32_t count = t.u32(entry + 4);
    const size_t at = t.valueAt(entry, count);
    if (!t.has(at, count)) return {};
    std::string s(reinterpret_cast<const char*>(t.p + at), count);
    while (!s.empty() && (s.back() == '\0' || s.back() == ' ')) s.pop_back();
    return s;
}

void readIfd(const Tiff& t, size_t ifd, CameraInfo& info, int depth)
{
    if (depth > 2 || !t.has(ifd, 2)) return;
    const uint16_t count = t.u16(ifd);
    for (uint16_t k = 0; k < count; ++k) {
        const size_t e = ifd + 2 + static_cast<size_t>(k) * 12;
        if (!t.has(e, 12)) return;
        const uint16_t tag = t.u16(e), type = t.u16(e + 2);
        switch (tag) {
        case 0x010F: info.make = ascii(t, e); break;
        case 0x0110: info.model = ascii(t, e); break;
        case 0x0112:
            if (depth == 0 && type == 3 && t.u32(e + 4) == 1) info.orientation = t.u16(e + 8);
            break;
        case 0xA433: if (type == 2) info.lensMake = ascii(t, e); break;
        case 0xA434: if (type == 2) info.lensModel = ascii(t, e); break;
        case 0x8769: readIfd(t, t.u32(e + 8), info, depth + 1); break; // répertoire EXIF
        case 0x9206: // SubjectDistance, en mètres. Le numérateur seul signale l'infini.
            if (type == 5 && t.u32(e + 4) == 1) {
                const size_t at = t.valueAt(e, 8);
                if (!t.has(at, 8)) break;
                const uint32_t num = t.u32(at), den = t.u32(at + 4);
                if (num == UINT32_MAX) info.subjectDistance = std::numeric_limits<double>::infinity();
                else if (num && den) info.subjectDistance = double(num) / den;
            }
            break;
        case 0x920A:                                                    // FocalLength : RATIONAL
            if (type == 5) {
                const size_t at = t.valueAt(e, 8);
                const uint32_t num = t.u32(at), den = t.u32(at + 4);
                if (den) info.focal = static_cast<double>(num) / den;
            }
            break;
        case 0x829A: // ExposureTime : RATIONAL
        case 0x829D: // FNumber : RATIONAL
            if (type == 5) {
                const size_t at = t.valueAt(e, 8);
                const uint32_t num = t.u32(at), den = t.u32(at + 4);
                if (den) (tag == 0x829A ? info.exposureTime : info.fNumber) = static_cast<double>(num) / den;
            }
            break;
        case 0x8827: // ISOSpeedRatings : SHORT (ou LONG)
            if (type == 3) info.iso = t.u16(e + 8);
            else if (type == 4) info.iso = t.u32(e + 8);
            break;
        case 0xA405: // FocalLengthIn35mmFilm : SHORT
            if (type == 3) info.focal35 = t.u16(e + 8);
            break;
        default: break;
        }
    }
}

CameraInfo readTiff(const uint8_t* p, size_t n)
{
    CameraInfo info;
    if (n < 8) return info;
    Tiff t{p, n, p[0] == 'I'};
    if (!((p[0] == 'I' && p[1] == 'I') || (p[0] == 'M' && p[1] == 'M')) || t.u16(2) != 42) return info;
    readIfd(t, t.u32(4), info, 0);
    return info;
}

} // namespace

Density checkedDensity(double x, double y)
{
    const auto good = [](double v) { return v > 0 && v <= 1e6; };
    return good(x) && good(y) ? Density{x, y} : Density{};
}

Density exifDensity(std::span<const uint8_t> b)
{
    if (b.size() >= 6 && std::memcmp(b.data(), "Exif\0\0", 6) == 0) b = b.subspan(6);
    if (b.size() < 8) return {};
    const Tiff t{b.data(), b.size(), b[0] == 'I'};
    if (b[0] != b[1] || (b[0] != 'I' && b[0] != 'M') || t.u16(2) != 42) return {};
    const size_t ifd = t.u32(4);
    double x = 0, y = 0;
    int unit = 2;
    for (uint16_t k = 0, count = t.u16(ifd); k < count; ++k) {
        const size_t e = ifd + 2 + static_cast<size_t>(k) * 12;
        if (!t.has(e, 12)) break;
        const uint16_t tag = t.u16(e), type = t.u16(e + 2);
        if ((tag == 282 || tag == 283) && type == 5) {
            const size_t at = t.valueAt(e, 8);
            const uint32_t num = t.u32(at), den = t.u32(at + 4);
            if (den) (tag == 282 ? x : y) = static_cast<double>(num) / den;
        } else if (tag == 296 && type == 3) unit = t.u16(e + 8);
    }
    const double scale = unit == 3 ? 2.54 : unit == 2 ? 1 : 0;
    return checkedDensity(x * scale, y * scale);
}

std::vector<uint8_t> densityExif(double ppi)
{
    if (!checkedDensity(ppi, ppi)) return {};
    std::vector<uint8_t> out{'I', 'I', 42, 0, 8, 0, 0, 0, 3, 0};
    const auto put = [&out](uint32_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) out.push_back(static_cast<uint8_t>(v >> 8 * i));
    };
    const auto entry = [&](uint32_t tag, uint32_t type, uint32_t value) { put(tag, 2), put(type, 2), put(1, 4), put(value, 4); };
    constexpr uint32_t kValues = 8 + 2 + 3 * 12 + 4; // après le répertoire et le lien vers le suivant
    entry(282, 5, kValues);
    entry(283, 5, kValues + 8);
    entry(296, 3, 2);
    put(0, 4);
    const uint32_t den = ppi == std::floor(ppi) ? 1 : ppi < 4e5 ? 10000 : 1000;
    for (int i = 0; i < 2; ++i) put(static_cast<uint32_t>(std::llround(ppi * den)), 4), put(den, 4);
    return out;
}

CameraInfo readCameraInfo(const uint8_t* p, size_t n)
{
    if (n >= 6 && std::memcmp(p, "Exif\0\0", 6) == 0) return readTiff(p + 6, n - 6);
    if (n >= 4 && ((p[0] == 'I' && p[1] == 'I') || (p[0] == 'M' && p[1] == 'M'))) return readTiff(p, n);
    if (n < 4 || p[0] != 0xFF || p[1] != 0xD8) return {};
    // JPEG : segments jusqu'au début de l'image ; APP1 « Exif\0\0 » porte un bloc TIFF
    size_t at = 2;
    while (at + 4 <= n && p[at] == 0xFF) {
        const uint8_t marker = p[at + 1];
        if (marker == 0xDA || marker == 0xD9) break;
        const size_t len = static_cast<size_t>(p[at + 2] << 8 | p[at + 3]);
        if (len < 2 || at + 2 + len > n) break;
        if (marker == 0xE1 && len >= 8 && std::memcmp(p + at + 4, "Exif\0\0", 6) == 0) return readTiff(p + at + 10, len - 8);
        at += 2 + len;
    }
    return {};
}

} // namespace img

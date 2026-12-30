#include "exif.h"
#include "gps.h"

#include <cmath>
#include <cstring>
#include <limits>
#include <string_view>
#include <tuple>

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

// left : les octets d'entrées et de textes encore à lire. Dans un fichier correct ils sont distincts : jamais plus que sa taille, même
// si des milliers d'entrées désignent les mêmes (PhotoCraft #3683, #5982)
void readIfd(const Tiff& t, size_t ifd, CameraInfo& info, int depth, size_t& left)
{
    if (depth > 2 || !t.has(ifd, 2)) return;
    const uint16_t count = t.u16(ifd);
    for (uint16_t k = 0; k < count; ++k) {
        const size_t e = ifd + 2 + static_cast<size_t>(k) * 12;
        if (!t.has(e, 12)) return;
        const uint16_t tag = t.u16(e), type = t.u16(e + 2);
        const bool text = tag == 0x010F || tag == 0x0110 || tag == 0xA433 || tag == 0xA434;
        const size_t cost = 12 + (text && t.u32(e + 4) > 4 ? size_t{t.u32(e + 4)} : 0);
        if (cost > left) {
            if (left < 12) return;
            continue;
        }
        left -= cost;
        switch (tag) {
        case 0x010F: info.make = ascii(t, e); break;
        case 0x0110: info.model = ascii(t, e); break;
        case 0x0112:
            if (depth == 0 && type == 3 && t.u32(e + 4) == 1) info.orientation = t.u16(e + 8);
            break;
        case 0xA433: if (type == 2) info.lensMake = ascii(t, e); break;
        case 0xA434: if (type == 2) info.lensModel = ascii(t, e); break;
        case 0x8769: readIfd(t, t.u32(e + 8), info, depth + 1, left); break; // répertoire EXIF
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
    if (!((p[0] == 'I' && p[1] == 'I') || (p[0] == 'M' && p[1] == 'M'))) return info;
    if (t.u16(2) == 43) { // BigTIFF : ses répertoires EXIF et GPS remis en TIFF classique
        const std::vector<uint8_t> block = exifBlock(exifFields({p, n}));
        return block.empty() ? info : readTiff(block.data(), block.size());
    }
    if (t.u16(2) != 42) return info;
    size_t left = n;
    readIfd(t, t.u32(4), info, 0, left);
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

bool exifSaysSrgb(std::span<const uint8_t> exif)
{
    const ExifFields f = exifFields(exif);
    const auto space = std::ranges::find(f.photo, uint16_t(0xA001), &ExifField::tag);
    if (space == f.photo.end() || space->type != 3 || space->value.size() < 2) return false;
    const auto& v = space->value;
    return (f.little ? v[0] | v[1] << 8 : v[0] << 8 | v[1]) == 1;
}

ExifFields exifFields(std::span<const uint8_t> b, std::optional<uint16_t> alone)
{
    if (b.size() >= 6 && std::memcmp(b.data(), "Exif\0\0", 6) == 0) b = b.subspan(6);
    ExifFields out;
    if (b.size() < 14 || b[0] != b[1] || (b[0] != 'I' && b[0] != 'M')) return out;
    const Tiff t{b.data(), b.size(), out.little = b[0] == 'I'};
    // BigTIFF : comptes et adresses sur 8 octets (PhotoCraft #4876)
    const bool wide = t.u16(2) == 43 && t.u16(4) == 8 && b.size() >= 16;
    if (const uint16_t kind = t.u16(2); kind != 42 && kind != 0x55 && kind != 0x4F52 && kind != 0x5352 && !wide) return out; // RW2 et ORF aussi
    const size_t head = wide ? 8 : 2, step = wide ? 20 : 12, room = wide ? 8 : 4;
    const auto address = [&](size_t at) {
        if (!wide) return size_t{t.u32(at)};
        const uint64_t v = t.little ? t.u32(at) | uint64_t{t.u32(at + 4)} << 32 : uint64_t{t.u32(at)} << 32 | t.u32(at + 4);
        return static_cast<size_t>(std::min<uint64_t>(v, SIZE_MAX));
    };
    const auto entries = [&](size_t ifd) { return !t.has(ifd, head) ? size_t{0} : wide ? std::min<size_t>(address(ifd), 0xffff) : size_t{t.u16(ifd)}; };
    constexpr size_t kMost = 1024;      // entrées gardées d'un répertoire
    constexpr uint64_t kLarge = 1 << 24; // au-delà, une valeur n'est pas une donnée de prise de vue
    size_t left = std::min<size_t>(b.size(), 4 << 20); // à copier en tout : des entrées peuvent désigner les mêmes octets (PhotoCraft #5982)
    const auto read = [&](size_t ifd, auto&& keep) {
        std::vector<ExifField> fields;
        for (size_t i = 0, n = entries(ifd); ifd >= 8 && i < n && fields.size() < kMost && t.has(ifd + head + i * step, step); ++i) {
            const size_t e = ifd + head + i * step;
            const uint16_t tag = t.u16(e), type = t.u16(e + 2);
            constexpr uint8_t kWidths[] = {0, 1, 1, 2, 4, 8, 1, 1, 2, 4, 8, 4, 8, 4};
            // Les adresses d'autres répertoires (EXIF, GPS, interopérabilité) ne valent que dans leur fichier
            if (type == 0 || type >= std::size(kWidths) || tag == 34665 || tag == 34853 || tag == 40965 || !keep(tag)) continue;
            const size_t count = address(e + 4);
            if (count == 0 || count > kLarge / kWidths[type]) continue;
            const size_t bytes = count * kWidths[type], at = bytes <= room ? e + 4 + room : address(e + 4 + room);
            if (bytes > left || !t.has(at, bytes)) continue; // une valeur plus petite peut suivre
            left -= bytes;
            fields.push_back({tag, type, static_cast<uint32_t>(count), {t.p + at, t.p + at + bytes}});
        }
        return fields;
    };
    const size_t first = address(wide ? 8 : 4);
    size_t photo = 0, gps = 0;
    for (size_t i = 0, n = entries(first); i < n && t.has(first + head + i * step, step); ++i) {
        const size_t e = first + head + i * step;
        const uint16_t type = t.u16(e + 2);
        const size_t to = type == 16 || type == 18 ? address(e + 4 + room) : t.u32(e + 4 + room);
        if (t.u16(e) == 34665) photo = to;
        if (t.u16(e) == 34853) gps = to;
    }
    if (alone && *alone) {
        (*alone == 34665 ? out.photo : out.gps) = read(first, [](uint16_t) { return true; });
        return out;
    }
    // Les petits répertoires d'abord : une énorme note du fabricant ne prend pas la place du lieu
    if (gps != first) out.gps = read(gps, [](uint16_t) { return true; });
    out.main = read(first, [](uint16_t tag) { return tag == 270 || tag == 271 || tag == 272 || tag == 305 || tag == 306 || tag == 315 || tag == 33432 || tag == 0xC62F; }); // 0xC62F : le numéro de série d'un DNG
    if (photo != first) out.photo = read(photo, [](uint16_t) { return true; });
    if (!alone && out.photo.empty() && out.gps.empty()) out.main.clear();
    return out;
}

std::vector<uint8_t> rawExif(std::span<const uint8_t> f)
{
    if (f.size() < 100) return {};
    const auto be32 = [&f](size_t at) { return Tiff{f.data(), f.size(), false}.u32(at); };
    if (f[0] == f[1] && (f[0] == 'I' || f[0] == 'M')) {
        const uint16_t kind = Tiff{f.data(), f.size(), f[0] == 'I'}.u16(2);
        return kind == 0x55 || kind == 0x4F52 || kind == 0x5352 ? exifBlock(exifFields(f)) : std::vector<uint8_t>();
    }
    if (std::memcmp(f.data(), "FUJIFILMCCD-RAW", 15) == 0) {
        const size_t at = be32(84), size = be32(88);
        if (at < 100 || at >= f.size() || size > f.size() - at || std::memcmp(&f[at], "\xFF\xD8\xFF", 3) != 0) return {};
        return exifBlock(exifFields(metadataBlocks(f.subspan(at, size)).exif));
    }
    if (std::memcmp(&f[4], "ftypcrx ", 8) != 0) return {};
    // moov › uuid de Canon › CMT1 (appareil), CMT2 (prise de vue) et CMT4 (lieu) : trois TIFF d'un seul répertoire
    ExifFields all;
    const auto boxes = [&](size_t from, size_t to, auto&& found) {
        for (size_t at = from; at + 8 <= to;) {
            const size_t len = be32(at);
            if (len < 8 || len > to - at) return;
            found(std::string_view(reinterpret_cast<const char*>(&f[at + 4]), 4), at + 8, at + len);
            at += len;
        }
    };
    static constexpr uint8_t kCanon[] = {0x85, 0xC0, 0xB6, 0x87, 0x82, 0x0F, 0x11, 0xE0, 0x81, 0x11, 0xF4, 0xCE, 0x46, 0x2B, 0x6A, 0x48};
    boxes(0, f.size(), [&](std::string_view top, size_t in, size_t end) {
        if (top != "moov") return;
        boxes(in, end, [&](std::string_view kind, size_t from, size_t to) {
            if (kind != "uuid" || to - from < 16 || std::memcmp(&f[from], kCanon, 16) != 0) return;
            boxes(from + 16, to, [&](std::string_view name, size_t start, size_t stop) {
                if (name != "CMT1" && name != "CMT2" && name != "CMT4") return;
                ExifFields one = exifFields(f.subspan(start, stop - start), name == "CMT2" ? 34665 : name == "CMT4" ? 34853 : 0);
                if (one.photo.empty() && one.gps.empty() && one.main.empty()) return;
                all.little = one.little;
                if (name == "CMT1") all.main = std::move(one.main);
                else (name == "CMT2" ? all.photo : all.gps) = std::move(name == "CMT2" ? one.photo : one.gps);
            });
        });
    });
    return exifBlock(all);
}

std::vector<uint8_t> exifBlock(const ExifFields& f)
{
    if (f.photo.empty() && f.gps.empty()) return {};
    std::vector<uint8_t> out{uint8_t(f.little ? 'I' : 'M'), uint8_t(f.little ? 'I' : 'M')};
    const auto number = [little = f.little](uint32_t v, int bytes) {
        std::vector<uint8_t> n;
        for (int i = 0; i < bytes; ++i) n.push_back(static_cast<uint8_t>(v >> 8 * (little ? i : bytes - 1 - i)));
        return n;
    };
    const auto put = [&](const std::vector<uint8_t>& v) { out.insert(out.end(), v.begin(), v.end()); };
    const auto size = [](const std::vector<ExifField>& fields) {
        size_t n = 2 + 12 * fields.size() + 4;
        for (const ExifField& one : fields)
            if (one.value.size() > 4) n += (one.value.size() + 1) & ~size_t{1};
        return n;
    };
    std::vector<ExifField> main = f.main;
    if (!f.photo.empty()) main.push_back({34665, 4, 1, std::vector<uint8_t>(4)});
    if (!f.gps.empty()) main.push_back({34853, 4, 1, std::vector<uint8_t>(4)});
    const size_t photo = 8 + size(main), gps = photo + (f.photo.empty() ? 0 : size(f.photo));
    for (ExifField& one : main)
        if (one.tag == 34665 || one.tag == 34853) one.value = number(static_cast<uint32_t>(one.tag == 34665 ? photo : gps), 4);
    put(number(42, 2)), put(number(8, 4));
    const auto directory = [&](std::vector<ExifField> fields) {
        std::ranges::stable_sort(fields, {}, &ExifField::tag);
        size_t at = out.size() + 2 + 12 * fields.size() + 4;
        std::vector<uint8_t> values;
        put(number(static_cast<uint32_t>(fields.size()), 2));
        for (const ExifField& one : fields) {
            put(number(one.tag, 2)), put(number(one.type, 2)), put(number(one.count, 4));
            std::vector<uint8_t> v = one.value;
            if (v.size() <= 4) {
                v.resize(4);
                put(v);
                continue;
            }
            put(number(static_cast<uint32_t>(at), 4));
            if (v.size() % 2) v.push_back(0);
            at += v.size();
            values.insert(values.end(), v.begin(), v.end());
        }
        put(number(0, 4)), put(values);
    };
    directory(std::move(main));
    if (!f.photo.empty()) directory(f.photo);
    if (!f.gps.empty()) directory(f.gps);
    return out;
}

void swapExifValue(uint16_t type, std::vector<uint8_t>& value)
{
    const size_t n = type == 3 || type == 8 ? 2 : type == 4 || type == 5 || (type >= 9 && type <= 11) || type == 13 ? 4 : type == 12 ? 8 : 1;
    for (size_t i = 0; i + n <= value.size(); i += n) std::reverse(value.begin() + std::ptrdiff_t(i), value.begin() + std::ptrdiff_t(i + n));
}

std::vector<uint8_t> exportExif(std::span<const uint8_t> b, double ppi, int width, int height, bool addDensity)
{
    if (b.size() >= 6 && std::memcmp(b.data(), "Exif\0\0", 6) == 0) b = b.subspan(6);
    std::vector<uint8_t> out(b.begin(), b.end());
    if (out.size() < 14 || out.size() > UINT32_MAX / 2 || out[0] != out[1] || (out[0] != 'I' && out[0] != 'M')) return {};
    const Tiff t{out.data(), out.size(), out[0] == 'I'};
    const size_t first = t.u32(4), count = t.u16(first);
    if (t.u16(2) != 42 || first < 8 || !t.has(first, 2 + count * 12 + 4)) return {};
    const auto put = [little = t.little](std::vector<uint8_t>& to, size_t at, uint32_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) to[at + size_t(i)] = static_cast<uint8_t>(v >> 8 * (little ? i : bytes - 1 - i));
    };
    // Une valeur entière seule, dans le type qu'elle a
    const auto whole = [&](size_t entry, uint32_t v) {
        const uint16_t type = t.u16(entry + 2);
        if (t.u32(entry + 4) == 1 && (type == 4 || (type == 3 && v <= 0xffff))) put(out, entry + 8, v, type == 3 ? 2 : 4);
    };
    const bool sized = checkedDensity(ppi, ppi).x > 0;
    const uint32_t den = ppi == std::floor(ppi) ? 1 : ppi < 4e5 ? 10000 : 1000;
    const uint32_t num = sized ? static_cast<uint32_t>(std::llround(ppi * den)) : 0;
    bool x = false, y = false;
    const std::vector<uint8_t> source(b.begin(), b.end()); // les entrées se lisent dans l'original : une adresse peut mener au répertoire
    const Tiff s{source.data(), source.size(), t.little};
    for (size_t k = 0; k < count; ++k) {
        const size_t e = first + 2 + k * 12;
        const uint16_t tag = s.u16(e);
        if (tag == 0x0112) whole(e, 1);
        else if ((tag == 282 || tag == 283) && sized && s.u16(e + 2) == 5 && s.u32(e + 4) == 1) {
            const size_t at = s.u32(e + 8);
            if (at < 8 || !s.has(at, 8)) continue;
            put(out, at, num, 4), put(out, at + 4, den, 4);
            (tag == 282 ? x : y) = true;
        } else if (tag == 296 && sized) whole(e, 2);
        else if (tag == 0x8769) {
            const size_t photo = s.u32(e + 8), n = s.u16(photo);
            for (size_t i = 0; photo >= 8 && i < n && s.has(photo + 2 + i * 12, 12); ++i) {
                const size_t q = photo + 2 + i * 12;
                if (s.u16(q) == 0xA002 && width > 0) whole(q, uint32_t(width));
                if (s.u16(q) == 0xA003 && height > 0) whole(q, uint32_t(height));
            }
        }
    }
    // Le deuxième répertoire est celui de la vignette
    const size_t link = first + 2 + count * 12, second = s.u32(link);
    if (second >= 8) {
        size_t from = 0, length = 0;
        for (size_t i = 0, n = s.u16(second); i < n && s.has(second + 2 + i * 12, 12); ++i) {
            const size_t q = second + 2 + i * 12;
            if (s.u16(q) == 0x0201) from = s.u32(q + 8);
            if (s.u16(q) == 0x0202) length = s.u32(q + 8);
        }
        // Une vignette rangée à la fin s'enlève ; ailleurs, ses octets sont effacés sur place, sans déplacer le reste
        if (from > link + 4 && length && s.has(from, length)) {
            if (from + length + 1 >= out.size()) out.resize(from);
            else std::fill(out.begin() + std::ptrdiff_t(from), out.begin() + std::ptrdiff_t(from + length), uint8_t{0});
        }
        put(out, link, 0, 4);
    }
    if (!addDensity || !sized || (x && y) || count > 0xffff - 3) return out;
    // Le premier répertoire recopié à la fin, avec les trois entrées à leur rang
    struct Entry {
        uint16_t tag;
        std::vector<uint8_t> bytes;
    };
    std::vector<Entry> entries;
    for (size_t k = 0; k < count; ++k) {
        const auto at = out.begin() + std::ptrdiff_t(first + 2 + k * 12);
        const uint16_t tag = s.u16(first + 2 + k * 12);
        if (tag != 282 && tag != 283 && tag != 296) entries.push_back({tag, {at, at + 12}});
    }
    if (out.size() % 2) out.push_back(0);
    const size_t values = out.size();
    out.resize(values + 8);
    put(out, values, num, 4), put(out, values + 4, den, 4);
    for (const auto& [tag, type, v] : {std::tuple(282, 5, uint32_t(values)), std::tuple(283, 5, uint32_t(values)), std::tuple(296, 3, uint32_t(2))}) {
        std::vector<uint8_t> one(12);
        put(one, 0, uint32_t(tag), 2), put(one, 2, uint32_t(type), 2), put(one, 4, 1, 4), put(one, 8, v, type == 3 ? 2 : 4);
        entries.push_back({static_cast<uint16_t>(tag), std::move(one)});
    }
    std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& c) { return a.tag < c.tag; });
    const size_t ifd = out.size();
    put(out, 4, uint32_t(ifd), 4);
    out.resize(ifd + 2);
    put(out, ifd, uint32_t(entries.size()), 2);
    for (const Entry& entry : entries) out.insert(out.end(), entry.bytes.begin(), entry.bytes.end());
    out.insert(out.end(), 4, uint8_t{0});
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

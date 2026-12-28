// DPX (SMPTE 268M) et Kodak Cineon, portés de PhotoCraft (craft-libs crates/image-codecs/src/codecs/dpx.rs).
//
// Lecture DPX : les deux ordres d'octets (« SDPX » gros-boutiste, « XPDS » petit-boutiste) ; le premier élément
// d'image, descripteur 6 (luminance), 50 (RVB) ou 51 (RVBA), non signé, sans compression RLE, en 8, 10, 12 ou 16 bits.
// 10 bits : flux de bits continu (rangement 0) ou trois échantillons par mot de 32 bits, bourrage en bas (1, méthode A)
// ou en haut (2, méthode B) ; 12 bits : flux continu (0) ou un échantillon par demi-mot, dans ses bits hauts (1). Les
// lignes commencent sur un mot de 32 bits. Les valeurs 8 et 16 bits sont gardées telles quelles ; les 10 et 12 bits
// deviennent du 16 bits par round(c × 65535 / (2^b − 1)), si bien qu'elles reviennent exactes une fois réécrites à leur
// profondeur. Pas de transformation des couleurs : la caractéristique de transfert et la colorimétrie sont signalées.
// L'orientation de l'en-tête est appliquée. Les champs descriptifs, le codage et les repères du film sont conservés.
//
// Écriture DPX : un élément, gros-boutiste, non compressé, descripteur 6, 50 ou 51 ; 8 et 16 bits en rangement 0,
// 10 et 12 bits en rangement 1 (méthode A).
//
// Cineon (.cin) : 10 bits, gros-boutiste, gris ou RVB, trois échantillons par mot (le rangement 1 du DPX).
#include "rastercodecs.h"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <limits>

namespace img {

namespace {

constexpr size_t kHeaderLen = 2048;      // en-têtes générique et industrie : début de nos données
constexpr uint32_t kGenericLen = 1664;
constexpr uint32_t kIndustryLen = 384;
constexpr uint32_t kUndef32 = 0xFFFFFFFFu; // « non défini » des champs de 32 bits
constexpr uint8_t kUndef8 = 0xFF;
constexpr size_t kElement0 = 780;        // premier élément d'image, 72 octets chacun
constexpr size_t kElementLen = 72;
constexpr uint16_t kMaxElements = 8;
constexpr size_t kOrientation = 768;
constexpr size_t kFramePosition = 1712;
constexpr size_t kFrameRate = 1724;
constexpr size_t kTimeCode = 1920;
struct DpxString {
    std::string_view key;
    size_t at, length;
    std::string_view fallback;
};
constexpr DpxString kStrings[] = {{"DPX:Creator", 160, 100, "Imagine"}, {"DPX:Project", 260, 200, {}},
                                  {"DPX:Copyright", 460, 200, {}}, {"DPX:CreationTime", 136, 24, {}}};

constexpr size_t kCineonHeaderLen = 2048;
constexpr uint32_t kCineonGenericLen = 1024;
constexpr size_t kCineonChannel0 = 196; // premier des huit descripteurs de couche de 28 octets
constexpr uint32_t kCineonMagic = 0x802A5FD7u;

// Lecture bornée dans l'ordre d'octets du fichier
struct Reader {
    const uint8_t* p;
    size_t n;
    bool big;
    bool u16(size_t at, uint16_t& v) const
    {
        if (at > n || n - at < 2) return false;
        v = big ? static_cast<uint16_t>(p[at] << 8 | p[at + 1]) : static_cast<uint16_t>(p[at + 1] << 8 | p[at]);
        return true;
    }
    bool u32(size_t at, uint32_t& v) const
    {
        if (at > n || n - at < 4) return false;
        const uint32_t a = p[at], b = p[at + 1], c = p[at + 2], d = p[at + 3];
        v = big ? (a << 24 | b << 16 | c << 8 | d) : (d << 24 | c << 16 | b << 8 | a);
        return true;
    }
    bool u8(size_t at, uint8_t& v) const
    {
        if (at >= n) return false;
        v = p[at];
        return true;
    }
};

// L'ordre d'octets d'après la signature ; faux si ce n'est pas du DPX
bool dpxOrder(const std::vector<uint8_t>& b, bool& big)
{
    if (b.size() < 4) return false;
    if (std::memcmp(b.data(), "SDPX", 4) == 0) {
        big = true;
        return true;
    }
    if (std::memcmp(b.data(), "XPDS", 4) == 0) {
        big = false;
        return true;
    }
    return false;
}

// Orientation EXIF (1 à 8) qui redresse les lignes enregistrées : codes 0 à 7 du SMPTE 268M (et de Cineon) ; tout
// autre code, « non défini » compris, vaut 1
int exifFromDpxOrientation(unsigned code)
{
    switch (code) {
    case 1: return 2;
    case 2: return 4;
    case 3: return 3;
    case 4: return 5;
    case 5: return 6;
    case 6: return 8;
    case 7: return 7;
    default: return 1;
    }
}

// Octets d'une ligne enregistrée de `samples` échantillons, complétée à un mot de 32 bits ; faux en cas de dépassement
bool lineBytes(size_t samples, unsigned bits, unsigned packing, size_t& out)
{
    size_t words;
    if (bits == 10 && (packing == 1 || packing == 2))
        words = samples / 3 + (samples % 3 != 0);
    else if (bits == 12 && (packing == 1 || packing == 2))
        words = samples / 2 + (samples % 2 != 0);
    else {
        if (samples > std::numeric_limits<size_t>::max() / bits) return false;
        const size_t total = samples * bits;
        words = total / 32 + (total % 32 != 0);
    }
    if (words > std::numeric_limits<size_t>::max() / 4) return false;
    out = words * 4;
    return true;
}

// Valeurs codées d'une ligne enregistrée (line : le reste des données, avail octets)
bool unpackLine(const uint8_t* line, size_t avail, bool big, unsigned bits, unsigned packing, uint16_t* out, size_t count)
{
    const Reader r{line, avail, big};
    if (bits == 8) {
        if (avail < count) return false;
        for (size_t i = 0; i < count; ++i) out[i] = line[i];
    } else if (bits == 16) {
        for (size_t i = 0; i < count; ++i)
            if (!r.u16(i * 2, out[i])) return false;
    } else if (bits == 10 && (packing == 1 || packing == 2)) {
        const unsigned base = packing == 1 ? 22 : 20;
        for (size_t i = 0; i < count; ++i) {
            uint32_t word;
            if (!r.u32(i / 3 * 4, word)) return false;
            out[i] = static_cast<uint16_t>((word >> (base - 10 * static_cast<unsigned>(i % 3))) & 0x3FF);
        }
    } else if (bits == 12 && (packing == 1 || packing == 2)) {
        const unsigned shift = packing == 1 ? 4 : 0;
        for (size_t i = 0; i < count; ++i) {
            uint16_t v;
            if (!r.u16(i * 2, v)) return false;
            out[i] = static_cast<uint16_t>((v >> shift) & 0xFFF);
        }
    } else {
        // Rangement 0 : un seul flux de bits à travers les mots de 32 bits de la ligne, bits hauts d'abord
        const uint64_t mask = (uint64_t(1) << bits) - 1;
        uint64_t acc = 0;
        unsigned have = 0;
        size_t word = 0;
        for (size_t i = 0; i < count; ++i) {
            while (have < bits) {
                uint32_t w;
                if (!r.u32(word * 4, w)) return false;
                acc = (acc << 32) | w;
                ++word;
                have += 32;
            }
            have -= bits;
            out[i] = static_cast<uint16_t>((acc >> have) & mask);
        }
    }
    return true;
}

// Valeur codée sur 10 ou 12 bits en échantillon de 16 bits : round(c × 65535 / max)
uint16_t widen(uint16_t c, uint64_t max)
{
    return static_cast<uint16_t>(std::min<uint64_t>((uint64_t(c) * 2 * 65535 + max) / (2 * max), 65535));
}

// L'inverse de widen : round(v × max / 65535)
uint16_t narrow(uint16_t v, uint64_t max)
{
    return static_cast<uint16_t>((uint64_t(v) * 2 * max + 65535) / (2 * 65535));
}

// Nom (version française du SMPTE 268M) d'un code de caractéristique de transfert ou de colorimétrie
const char* dpxCodeName(uint8_t code)
{
    switch (code) {
    case 0: return "définie par l'utilisateur";
    case 1: return "densité d'impression";
    case 2: return "linéaire";
    case 3: return "logarithmique";
    case 4: return "vidéo non précisée";
    case 5: return "SMPTE 274M";
    case 6: return "UIT-R BT.709";
    case 7: return "UIT-R BT.601 625 lignes";
    case 8: return "UIT-R BT.601 525 lignes";
    case 9: return "vidéo composite NTSC";
    case 10: return "vidéo composite PAL";
    case 11: return "Z linéaire";
    case 12: return "Z homogène";
    case 255: return "non définie";
    default: return "inconnue";
    }
}

// Redresse l'image d'après l'orientation EXIF o (2 à 8 ; craft orientation.rs, walk)
bool orient(RasterImage& im, int o)
{
    if (o < 2 || o > 8) return true;
    const int64_t w = im.width, h = im.height;
    const size_t bpp = im.pixelBytes();
    const bool swap = o >= 5;
    const int64_t ow = swap ? h : w, oh = swap ? w : h;
    std::vector<uint8_t> out;
    try {
        out.assign(im.data.size(), 0);
    } catch (...) {
        return false;
    }
    for (int64_t y2 = 0; y2 < oh; ++y2) {
        int64_t base, step;
        switch (o) {
        case 2: base = y2 * w + w - 1, step = -1; break;
        case 3: base = (h - 1 - y2) * w + w - 1, step = -1; break;
        case 4: base = (h - 1 - y2) * w, step = 1; break;
        case 5: base = y2, step = w; break;
        case 6: base = (h - 1) * w + y2, step = -w; break;
        case 7: base = (h - 1) * w + (w - 1 - y2), step = -w; break;
        default: base = w - 1 - y2, step = w; break; // 8
        }
        uint8_t* dst = out.data() + static_cast<size_t>(y2 * ow) * bpp;
        int64_t i = base;
        for (int64_t x2 = 0; x2 < ow; ++x2, i += step)
            std::memcpy(dst + static_cast<size_t>(x2) * bpp, im.data.data() + static_cast<size_t>(i) * bpp, bpp);
    }
    im.data.swap(out);
    im.width = static_cast<int>(ow);
    im.height = static_cast<int>(oh);
    return true;
}

// Écriture d'un en-tête gros-boutiste
struct Writer {
    std::vector<uint8_t>& h;
    void u8(size_t at, uint8_t v) { h[at] = v; }
    void u16(size_t at, uint16_t v)
    {
        h[at] = static_cast<uint8_t>(v >> 8);
        h[at + 1] = static_cast<uint8_t>(v);
    }
    void u32(size_t at, uint32_t v)
    {
        for (int k = 0; k < 4; ++k) h[at + static_cast<size_t>(k)] = static_cast<uint8_t>(v >> (24 - 8 * k));
    }
    // Une suite de champs numériques « non définis » (tous les bits à un)
    void undefined(size_t from, size_t to) { std::fill(h.begin() + static_cast<std::ptrdiff_t>(from), h.begin() + static_cast<std::ptrdiff_t>(to), uint8_t(0xFF)); }
    // Chaîne ASCII, coupée pour laisser la place d'un NUL final
    void string(size_t at, size_t len, std::string_view v)
    {
        const std::string s = headerAscii(v);
        std::memcpy(h.data() + at, s.data(), std::min(s.size(), len - 1));
    }
};

// Le code temporel est en décimal codé binaire. Les codes qui contiennent d'autres bits sont gardés en hexadécimal.
std::string timeCode(uint32_t value)
{
    std::string hex = "0x00000000";
    for (unsigned i = 0; i < 8; ++i) hex[9 - i] = "0123456789abcdef"[(value >> (4 * i)) & 15];
    if (hex.find_first_not_of("0123456789", 2) != std::string::npos) return hex;
    return hex.substr(2, 2) + ":" + hex.substr(4, 2) + ":" + hex.substr(6, 2) + ":" + hex.substr(8, 2);
}

uint32_t numberOrUndefined(std::string_view text, int base = 10)
{
    if (text.starts_with('+')) text.remove_prefix(1);
    if (text.empty()) return kUndef32;
    uint32_t v;
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), v, base);
    return ec == std::errc{} && end == text.data() + text.size() ? v : kUndef32;
}

uint32_t parseTimeCode(std::string_view text)
{
    if (text.starts_with("0x")) return numberOrUndefined(text.substr(2), 16);
    if (text.size() != 11) return kUndef32;
    uint32_t value = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        if (i % 3 == 2) {
            if (text[i] != ':') return kUndef32;
        } else {
            if (text[i] < '0' || text[i] > '9') return kUndef32;
            value = (value << 4) | static_cast<uint32_t>(text[i] - '0');
        }
    }
    return value;
}

std::string_view trimmed(std::string_view s)
{
    const auto first = s.find_first_not_of(" \t\r\n");
    return first == s.npos ? std::string_view{} : s.substr(first, s.find_last_not_of(" \t\r\n") + 1 - first);
}

void readDpxMetadata(const Reader& r, uint8_t transfer, uint8_t colorimetric, TextMetadata& text)
{
    for (const auto& field : kStrings) {
        if (field.at + field.length > r.n) continue;
        std::string s;
        for (size_t i = field.at; i < field.at + field.length && r.p[i]; ++i)
            if (r.p[i] >= 32 && r.p[i] <= 126) s += static_cast<char>(r.p[i]);
        if (const auto value = trimmed(s); !value.empty()) text.emplace_back(field.key, value);
    }
    if (transfer != kUndef8) text.emplace_back("DPX:Transfer", std::to_string(transfer));
    if (colorimetric != kUndef8) text.emplace_back("DPX:Colorimetric", std::to_string(colorimetric));
    // Sans en-tête industrie, ces positions peuvent déjà contenir des pixels.
    uint32_t v;
    if (r.n < kHeaderLen || !r.u32(28, v) || !v || v == kUndef32) return;
    if (r.u32(kFramePosition, v) && v != kUndef32) text.emplace_back("DPX:FramePosition", std::to_string(v));
    if (r.u32(kFrameRate, v) && std::isfinite(std::bit_cast<float>(v))) {
        char buffer[64];
        const auto end = std::to_chars(buffer, buffer + sizeof buffer, std::bit_cast<float>(v), std::chars_format::fixed);
        if (end.ec == std::errc{}) text.emplace_back("DPX:FrameRate", std::string(buffer, end.ptr));
    }
    if (r.u32(kTimeCode, v) && v != kUndef32) text.emplace_back("DPX:TimeCode", timeCode(v));
}

void writeDpxMetadata(Writer& wr, const TextMetadata& text)
{
    const auto get = [&text](std::string_view key) {
        for (const auto& [name, value] : text)
            if (name == key) return trimmed(value);
        return std::string_view{};
    };
    for (const auto& field : kStrings) {
        const auto value = get(field.key);
        wr.string(field.at, field.length, value.empty() ? field.fallback : value);
    }
    const auto code = [&get](std::string_view key) { return static_cast<uint8_t>(std::min(numberOrUndefined(get(key)), uint32_t(kUndef8))); };
    wr.u8(kElement0 + 21, code("DPX:Transfer"));
    wr.u8(kElement0 + 22, code("DPX:Colorimetric"));
    wr.u32(kFramePosition, numberOrUndefined(get("DPX:FramePosition")));
    auto rate = get("DPX:FrameRate");
    if (rate.starts_with('+')) rate.remove_prefix(1);
    if (!rate.empty()) {
        float fps;
        const auto [end, ec] = std::from_chars(rate.data(), rate.data() + rate.size(), fps);
        if (ec == std::errc{} && end == rate.data() + rate.size() && std::isfinite(fps)) wr.u32(kFrameRate, std::bit_cast<uint32_t>(fps));
    }
    wr.u32(kTimeCode, parseTimeCode(get("DPX:TimeCode")));
}

uint32_t floatBits(float f)
{
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}

// Ajoute les valeurs codées d'une ligne, complétée à un mot de 32 bits
void packLine(std::vector<uint8_t>& out, const uint16_t* codes, size_t count, unsigned bits)
{
    const size_t start = out.size();
    if (bits == 8) {
        for (size_t i = 0; i < count; ++i) out.push_back(static_cast<uint8_t>(codes[i]));
    } else if (bits == 10) {
        for (size_t i = 0; i < count; i += 3) {
            uint32_t word = 0;
            for (size_t k = 0; k < 3 && i + k < count; ++k) word |= uint32_t(codes[i + k] & 0x3FF) << (22 - 10 * static_cast<unsigned>(k));
            for (int k = 0; k < 4; ++k) out.push_back(static_cast<uint8_t>(word >> (24 - 8 * k)));
        }
    } else {
        for (size_t i = 0; i < count; ++i) {
            const uint16_t c = bits == 12 ? static_cast<uint16_t>((codes[i] & 0xFFF) << 4) : codes[i];
            out.push_back(static_cast<uint8_t>(c >> 8));
            out.push_back(static_cast<uint8_t>(c));
        }
    }
    const size_t written = out.size() - start;
    out.resize(start + (written + 3) / 4 * 4, 0);
}

// L'image convertie comme Image::converted de craft : disposition de même modèle (l'alpha retiré) et échantillons
// (8 → 16 bits : × 257 ; 16 → 8 : (v + 128) / 257 ; flottants bornés à 0..1 puis arrondis)
bool converted(const RasterImage& src, RasterImage::Layout layout, RasterImage::Sample sample, RasterImage& out, std::string& error)
{
    using S = RasterImage::Sample;
    if (!rasterSizeOk(src.width, src.height, int64_t(RasterImage::channels(layout)) * RasterImage::sampleBytes(sample), error)) return false;
    if (!out.allocate(src.width, src.height, layout, sample)) {
        error = "Mémoire insuffisante.";
        return false;
    }
    const size_t pixels = static_cast<size_t>(src.width) * static_cast<size_t>(src.height);
    const int fc = src.channels(), tc = out.channels();
    const size_t expected = pixels * static_cast<size_t>(fc) * static_cast<size_t>(RasterImage::sampleBytes(src.sample));
    if (src.data.size() != expected) {
        error = "L'image n'a pas le bon nombre d'échantillons.";
        return false;
    }
    for (size_t p = 0; p < pixels; ++p)
        for (int c = 0; c < tc; ++c) {
            const size_t si = p * static_cast<size_t>(fc) + static_cast<size_t>(c), di = p * static_cast<size_t>(tc) + static_cast<size_t>(c);
            if (src.sample == S::F32) {
                float v = src.f32(si);
                v = std::isnan(v) ? 0.f : std::clamp(v, 0.f, 1.f);
                if (sample == S::U8)
                    out.data[di] = static_cast<uint8_t>(std::round(v * 255.f));
                else
                    out.setU16(di, static_cast<uint16_t>(std::round(v * 65535.f)));
            } else if (src.sample == S::U8) {
                if (sample == S::U8)
                    out.data[di] = src.data[si];
                else
                    out.setU16(di, static_cast<uint16_t>(src.data[si] * 257));
            } else {
                if (sample == S::U8)
                    out.data[di] = static_cast<uint8_t>((uint32_t(src.u16(si)) + 128) / 257);
                else
                    out.setU16(di, src.u16(si));
            }
        }
    return true;
}

} // namespace

// ---------------------------------------------------------------- DPX

bool decodeDpx(const std::vector<uint8_t>& file, RasterImage& out, std::string& error)
{
    bool big = true;
    if (!dpxOrder(file, big)) {
        error = "Ce n'est pas un fichier DPX (signature SDPX ou XPDS absente).";
        return false;
    }
    const Reader r{file.data(), file.size(), big};
    const auto missing = [&](const char* what) {
        error = std::string("L'en-tête DPX s'arrête avant ") + what + ".";
        return false;
    };
    uint32_t imageOffset, width, height;
    uint16_t orientation, elements;
    if (!r.u32(4, imageOffset)) return missing("le début des données d'image");
    if (!r.u16(kOrientation, orientation)) return missing("l'orientation");
    if (!r.u16(kOrientation + 2, elements)) return missing("le nombre d'éléments");
    if (elements < 1 || elements > kMaxElements) {
        error = "Nombre d'éléments d'image incorrect (" + std::to_string(elements) + ").";
        return false;
    }
    if (!r.u32(772, width)) return missing("la longueur des lignes");
    if (!r.u32(776, height)) return missing("le nombre de lignes");
    const size_t e = kElement0;
    uint32_t sign, dataOffset, eolPadding;
    uint8_t descriptor, transfer, colorimetric, bits8;
    uint16_t packing, encoding;
    if (!r.u32(e + 28, dataOffset) || !r.u32(e + 32, eolPadding) || !r.u32(e, sign) || !r.u8(e + 20, descriptor) || !r.u8(e + 21, transfer)
        || !r.u8(e + 22, colorimetric) || !r.u8(e + 23, bits8) || !r.u16(e + 24, packing) || !r.u16(e + 26, encoding))
        return missing("l'élément d'image 1");
    if (dataOffset == 0 || dataOffset == kUndef32) dataOffset = imageOffset;
    if (eolPadding == kUndef32) eolPadding = 0;
    const unsigned bits = bits8;

    RasterImage::Layout layout;
    switch (descriptor) {
    case 6: layout = RasterImage::Layout::Gray; break;
    case 50: layout = RasterImage::Layout::Rgb; break;
    case 51: layout = RasterImage::Layout::Rgba; break;
    default:
        error = "Le descripteur DPX " + std::to_string(descriptor) + " n'est pas pris en charge (seulement 6 luminance, 50 RVB et 51 RVBA).";
        return false;
    }
    if (sign == 1) {
        error = "Les échantillons DPX signés ne sont pas pris en charge.";
        return false;
    }
    if (encoding != 0) {
        error = "Le codage DPX " + std::to_string(encoding) + " (données compressées RLE) n'est pas pris en charge.";
        return false;
    }
    bool packingOk;
    switch (bits) {
    case 8:
    case 16: packingOk = packing == 0; break;
    case 10: packingOk = packing <= 2; break;
    case 12: packingOk = packing <= 1; break;
    default:
        error = "Les échantillons DPX de " + std::to_string(bits) + " bits ne sont pas pris en charge (seulement 8, 10, 12 et 16).";
        return false;
    }
    if (!packingOk) {
        error = "Le rangement DPX " + std::to_string(packing) + " n'est pas pris en charge en " + std::to_string(bits) + " bits.";
        return false;
    }
    const auto sample = bits == 8 ? RasterImage::Sample::U8 : RasterImage::Sample::U16;
    const int nc = RasterImage::channels(layout);
    if (!rasterSizeOk(width, height, int64_t(nc) * RasterImage::sampleBytes(sample), error)) return false;

    const size_t perLine = size_t(width) * size_t(nc), lines = height;
    if (dataOffset > file.size()) {
        error = "Les données d'image DPX commencent après la fin du fichier.";
        return false;
    }
    const uint8_t* data = file.data() + dataOffset;
    const size_t dataLen = file.size() - dataOffset;
    const auto tooLarge = [&] {
        error = "Image DPX trop grande.";
        return false;
    };
    size_t lineLen;
    if (!lineBytes(perLine, bits, packing, lineLen)) return tooLarge();
    size_t stride = lineLen + eolPadding;
    // Les lignes sont espacées de stride ; la dernière n'a pas besoin de bourrage
    const auto span = [&](size_t s, size_t l, size_t& need) {
        if (lines - 1 != 0 && s > (std::numeric_limits<size_t>::max() - l) / (lines - 1)) return false;
        need = s * (lines - 1) + l;
        return true;
    };
    // Des logiciels écrivent les lignes 8 et 16 bits sans les compléter à un mot : on prend cette forme quand le
    // fichier est trop court pour les lignes complétées mais contient les autres
    const size_t tight = perLine * (bits / 8);
    size_t need;
    if ((bits == 8 || bits == 16) && eolPadding == 0 && lineLen != tight && (!span(stride, lineLen, need) || dataLen < need)) lineLen = stride = tight;
    if (!span(stride, lineLen, need)) return tooLarge();
    if (need > dataLen) {
        error = "Les données d'image DPX sont tronquées.";
        return false;
    }

    RasterImage im;
    if (!im.allocate(static_cast<int>(width), static_cast<int>(height), layout, sample)) return tooLarge();
    std::vector<uint16_t> row(perLine);
    const uint64_t max = (uint64_t(1) << bits) - 1;
    for (size_t y = 0; y < lines; ++y) {
        const size_t start = y * stride;
        if (!unpackLine(data + start, dataLen - start, big, bits, packing, row.data(), perLine)) {
            error = "Les données d'image DPX sont tronquées.";
            return false;
        }
        const size_t at = y * perLine;
        for (size_t i = 0; i < perLine; ++i) {
            if (bits == 8)
                im.data[at + i] = static_cast<uint8_t>(row[i]);
            else
                im.setU16(at + i, bits == 16 ? row[i] : widen(row[i], max));
        }
    }
    readDpxMetadata(r, transfer, colorimetric, im.textMetadata);
    if (elements > 1)
        im.warnings.push_back("Seul le premier des " + std::to_string(elements) + " éléments d'image du fichier DPX a été importé.");
    if (transfer != kUndef8 || colorimetric != kUndef8)
        im.warnings.push_back(std::string("Caractéristique de transfert DPX : ") + dpxCodeName(transfer) + " (" + std::to_string(transfer) + "), colorimétrie : "
                              + dpxCodeName(colorimetric) + " (" + std::to_string(colorimetric)
                              + ") ; les valeurs ont été importées telles quelles, sans transformation des couleurs.");
    if (!orient(im, exifFromDpxOrientation(orientation))) return tooLarge();
    out = std::move(im);
    return true;
}

std::vector<uint8_t> encodeDpx(const RasterImage& image, int bits, std::string& error)
{
    using L = RasterImage::Layout;
    using S = RasterImage::Sample;
    if (bits != 0 && bits != 8 && bits != 10 && bits != 12 && bits != 16) {
        error = "Profondeur DPX impossible (" + std::to_string(bits) + " bits ; 8, 10, 12 ou 16).";
        return {};
    }
    // Le DPX n'a pas de descripteur luminance + alpha : le gris avec alpha est écrit en luminance, l'alpha laissé
    uint8_t descriptor;
    L layout;
    switch (image.layout) {
    case L::Gray:
    case L::GrayA: descriptor = 6, layout = L::Gray; break;
    case L::Rgb: descriptor = 50, layout = L::Rgb; break;
    case L::Rgba: descriptor = 51, layout = L::Rgba; break;
    default: error = "Le DPX ne garde que le gris, le RVB et le RVBA."; return {};
    }
    // Échantillons d'après la profondeur choisie : 8 bits pour 8, 16 pour 10, 12 et 16 ; sinon d'après l'image
    const S sample = bits == 8 || (bits == 0 && image.sample == S::U8) ? S::U8 : S::U16;
    if (bits == 0) bits = sample == S::U8 ? 8 : 16;
    RasterImage img;
    if (!converted(image, layout, sample, img, error)) return {};

    const uint32_t w = static_cast<uint32_t>(img.width), h = static_cast<uint32_t>(img.height);
    const size_t perLine = size_t(w) * size_t(img.channels());
    const unsigned packing = bits == 10 || bits == 12 ? 1 : 0;
    size_t lineLen;
    if (!lineBytes(perLine, static_cast<unsigned>(bits), packing, lineLen) || lineLen > (size_t(kUndef32) - kHeaderLen) / std::max<size_t>(h, 1)) {
        error = "Image trop grande pour un fichier DPX (4 Gio).";
        return {};
    }
    const size_t dataLen = lineLen * h;

    std::vector<uint8_t> out(kHeaderLen, 0);
    Writer wr{out};
    // En-tête générique du fichier
    std::memcpy(out.data(), "SDPX", 4);
    wr.u32(4, uint32_t(kHeaderLen));
    wr.string(8, 8, "V2.0");
    wr.u32(16, static_cast<uint32_t>(kHeaderLen + dataLen));
    wr.u32(20, 1);
    wr.u32(24, kGenericLen);
    wr.u32(28, kIndustryLen);
    wr.u32(32, 0);
    wr.u32(660, kUndef32);
    // Informations d'image : orientation par défaut, un élément
    wr.u16(kOrientation, 0);
    wr.u16(kOrientation + 2, 1);
    wr.u32(772, w);
    wr.u32(776, h);
    const size_t e = kElement0;
    wr.u32(e, 0);
    wr.u32(e + 4, 0);
    wr.u32(e + 8, kUndef32);
    wr.u32(e + 12, std::min<uint32_t>((uint32_t(1) << bits) - 1, 65535));
    wr.u32(e + 16, kUndef32);
    wr.u8(e + 20, descriptor);
    wr.u8(e + 23, static_cast<uint8_t>(bits));
    wr.u16(e + 24, static_cast<uint16_t>(packing));
    wr.u16(e + 26, 0);
    wr.u32(e + 28, uint32_t(kHeaderLen));
    wr.u32(e + 32, 0);
    wr.u32(e + 36, 0);
    // Les sept éléments inutilisés et les nombres des en-têtes source et industrie sont « non définis » ; leurs
    // chaînes restent vides
    wr.undefined(e + kElementLen, e + kElementLen * kMaxElements);
    wr.undefined(1408, 1432);
    wr.undefined(1620, 1644);
    wr.undefined(kFramePosition, 1732);
    wr.undefined(kTimeCode, 1972);
    writeDpxMetadata(wr, image.textMetadata);

    try {
        out.reserve(kHeaderLen + dataLen);
    } catch (...) {
        error = "Mémoire insuffisante.";
        return {};
    }
    const size_t total = perLine * h;
    if (bits == 8) {
        for (size_t y = 0; y < h; ++y) {
            const size_t start = out.size();
            out.insert(out.end(), img.data.begin() + static_cast<std::ptrdiff_t>(y * perLine), img.data.begin() + static_cast<std::ptrdiff_t>((y + 1) * perLine));
            out.resize(start + (perLine + 3) / 4 * 4, 0);
        }
    } else {
        std::vector<uint16_t> codes(total);
        const uint64_t max = (uint64_t(1) << bits) - 1;
        for (size_t i = 0; i < total; ++i) codes[i] = bits == 16 ? img.u16(i) : narrow(img.u16(i), max);
        for (size_t y = 0; y < h; ++y) packLine(out, codes.data() + y * perLine, perLine, static_cast<unsigned>(bits));
    }
    return out;
}

// ---------------------------------------------------------------- Cineon (Kodak .cin)
//
// Le format de numérisation de film en 10 bits dont le DPX est issu (même famille d'en-têtes Kodak, gros-boutiste).
// En-tête générique de 1024 octets : les informations du fichier, puis à 192 l'orientation (1 octet), le nombre de
// couches (1 octet) et jusqu'à huit descripteurs de couche de 28 octets (le premier porte les bits par échantillon et
// les dimensions). Les données : trois échantillons de 10 bits par mot de 32 bits, lignes sur un mot.

bool decodeCineon(const std::vector<uint8_t>& file, RasterImage& out, std::string& error)
{
    if (file.size() < 4 || !(file[0] == 0x80 && file[1] == 0x2A && file[2] == 0x5F && file[3] == 0xD7)) {
        error = "Ce n'est pas un fichier Cineon (signature 802A5FD7 absente).";
        return false;
    }
    const Reader r{file.data(), file.size(), true};
    const auto missing = [&](const char* what) {
        error = std::string("L'en-tête Cineon s'arrête avant ") + what + ".";
        return false;
    };
    uint32_t imageOffset, width, height;
    uint8_t channels, bits, orientation;
    if (!r.u32(4, imageOffset)) return missing("le début des données d'image");
    if (!r.u8(193, channels)) return missing("le nombre de couches");
    if (!r.u8(198, bits)) return missing("le nombre de bits par échantillon");
    if (bits != 10) {
        error = "Les échantillons Cineon de " + std::to_string(bits) + " bits ne sont pas pris en charge (les images Cineon sont en 10 bits).";
        return false;
    }
    RasterImage::Layout layout;
    if (channels == 1)
        layout = RasterImage::Layout::Gray;
    else if (channels == 3)
        layout = RasterImage::Layout::Rgb;
    else {
        error = "Une image Cineon de " + std::to_string(channels) + " couches n'est pas prise en charge (1 ou 3).";
        return false;
    }
    if (!r.u32(200, width)) return missing("le nombre de pixels par ligne");
    if (!r.u32(204, height)) return missing("le nombre de lignes");
    if (!rasterSizeOk(width, height, int64_t(channels) * 2, error)) return false;
    r.u8(192, orientation);

    const size_t perLine = size_t(width) * channels, lines = height;
    size_t lineLen;
    const auto tooLarge = [&] {
        error = "Image Cineon trop grande.";
        return false;
    };
    if (!lineBytes(perLine, 10, 1, lineLen)) return tooLarge();
    if (imageOffset > file.size()) {
        error = "Les données d'image Cineon commencent après la fin du fichier.";
        return false;
    }
    const size_t dataLen = file.size() - imageOffset;
    if (lineLen > std::numeric_limits<size_t>::max() / lines) return tooLarge();
    if (dataLen < lineLen * lines) {
        error = "Les données d'image Cineon sont tronquées.";
        return false;
    }
    RasterImage im;
    if (!im.allocate(static_cast<int>(width), static_cast<int>(height), layout, RasterImage::Sample::U16)) return tooLarge();
    std::vector<uint16_t> row(perLine);
    for (size_t y = 0; y < lines; ++y) {
        unpackLine(file.data() + imageOffset + y * lineLen, lineLen, true, 10, 1, row.data(), perLine);
        for (size_t i = 0; i < perLine; ++i) im.setU16(y * perLine + i, widen(row[i], 1023));
    }
    if (!orient(im, exifFromDpxOrientation(orientation))) return tooLarge();
    out = std::move(im);
    return true;
}

bool keepsCodes(const RasterImage& image, int bits)
{
    if (image.sample != RasterImage::Sample::U16) return false;
    const uint64_t max = (uint64_t(1) << bits) - 1;
    for (size_t i = 0, n = image.data.size() / 2; i < n; ++i)
        if (widen(narrow(image.u16(i), max), max) != image.u16(i)) return false;
    return true;
}

std::vector<uint8_t> encodeCineon(const RasterImage& image, std::string& error)
{
    using L = RasterImage::Layout;
    // Désignation des couches : 0 pour le noir et blanc, 1 à 3 pour le rouge, le vert et le bleu
    std::vector<uint8_t> designators;
    if (image.layout == L::Gray)
        designators = {0};
    else if (image.layout == L::Rgb)
        designators = {1, 2, 3};
    else {
        error = "Le Cineon ne garde que le gris et le RVB.";
        return {};
    }
    RasterImage img;
    if (!converted(image, image.layout, RasterImage::Sample::U16, img, error)) return {};
    const uint32_t w = static_cast<uint32_t>(img.width), h = static_cast<uint32_t>(img.height);
    const size_t perLine = size_t(w) * designators.size();
    size_t lineLen;
    if (!lineBytes(perLine, 10, 1, lineLen) || lineLen > (size_t(kUndef32) - kCineonHeaderLen) / std::max<size_t>(h, 1)) {
        error = "Image trop grande pour un fichier Cineon (4 Gio).";
        return {};
    }
    const size_t dataLen = lineLen * h;

    std::vector<uint8_t> out(kCineonHeaderLen, 0);
    Writer wr{out};
    // Informations du fichier
    wr.u32(0, kCineonMagic);
    wr.u32(4, uint32_t(kCineonHeaderLen));
    wr.u32(8, kCineonGenericLen);
    wr.u32(12, uint32_t(kCineonHeaderLen) - kCineonGenericLen);
    wr.u32(16, 0);
    wr.u32(20, static_cast<uint32_t>(kCineonHeaderLen + dataLen));
    wr.string(24, 8, "V4.5");
    // Informations d'image : orientation par défaut, puis le descripteur de chaque couche ; les inutilisés, le point
    // blanc et les primaires sont « non définis »
    wr.u8(192, 0);
    wr.u8(193, static_cast<uint8_t>(designators.size()));
    wr.undefined(kCineonChannel0, 420);
    for (size_t i = 0; i < designators.size(); ++i) {
        const size_t c = kCineonChannel0 + 28 * i;
        wr.u8(c, 0);
        wr.u8(c + 1, designators[i]);
        wr.u8(c + 2, 10);
        wr.u8(c + 3, 0);
        wr.u32(c + 4, w);
        wr.u32(c + 8, h);
        // Les valeurs 0 à 1023 représentent les densités d'impression 0 à 2,048 (convention Cineon), en flottants
        wr.u32(c + 12, floatBits(0.f));
        wr.u32(c + 16, floatBits(0.f));
        wr.u32(c + 20, floatBits(1023.f));
        wr.u32(c + 24, floatBits(2.048f));
    }
    // Entrelacement par pixel, non signé, positif, sans bourrage de ligne ni de couche
    wr.u8(681, 5);
    // Origine de l'image : pas des pixels et gamma inconnus
    wr.undefined(972, 984);
    // En-tête film : fabricant, type, décalage de perforation, préfixe, compte, position et cadence inconnus
    wr.undefined(1024, 1036);
    wr.undefined(1068, 1076);

    try {
        out.reserve(kCineonHeaderLen + dataLen);
    } catch (...) {
        error = "Mémoire insuffisante.";
        return {};
    }
    std::vector<uint16_t> codes(perLine);
    for (size_t y = 0; y < h; ++y) {
        for (size_t i = 0; i < perLine; ++i) codes[i] = narrow(img.u16(y * perLine + i), 1023);
        packLine(out, codes.data(), perLine, 10);
    }
    return out;
}

} // namespace img

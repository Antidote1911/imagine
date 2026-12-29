// Targa, QOI, PCX, Netpbm et Amiga IFF (craft image-codecs : codecs/tga.rs, via_image.rs et la caisse image pour lire
// Targa et QOI, codecs/pcx.rs, pnm.rs, iff.rs), la reconnaissance des formats (format.rs) et le passage aux images
// à plat d'Imagine (PhotoCraft crates/io/src/flat.rs : apply_flat_format, prepare_flat, tga_image, dds_image).
#include "rastercodecs.h"
#include "number.h"

#include "imagefile.h"
#include "translate.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace img {

namespace {

uint16_t le16(const std::vector<uint8_t>& b, size_t i) { return static_cast<uint16_t>(b[i] | b[i + 1] << 8); }
uint32_t be32(const uint8_t* p) { return static_cast<uint32_t>(p[0]) << 24 | static_cast<uint32_t>(p[1]) << 16 | static_cast<uint32_t>(p[2]) << 8 | p[3]; }
uint16_t be16(const uint8_t* p) { return static_cast<uint16_t>(p[0] << 8 | p[1]); }
bool startsWith(const std::vector<uint8_t>& b, const char* s, size_t n) { return b.size() >= n && std::memcmp(b.data(), s, n) == 0; }
bool space(uint8_t c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }

bool fail(std::string& error, const std::string& why)
{
    error = why;
    return false;
}

// ---------------------------------------------------------------- Targa (caisse image, codecs/tga)

// Plus proches entiers de 255 x / 31
constexpr uint8_t k5to8[32] = {0, 8, 16, 25, 33, 41, 49, 58, 66, 74, 82, 90, 99, 107, 115, 123, 132, 140, 148, 156, 165, 173, 181, 189, 197, 206, 214, 222, 230, 239, 247, 255};
void rgb15(const uint8_t* p, uint8_t* out) // 5 bits par primaire, en BGR comme le reste du fichier
{
    const unsigned v = static_cast<unsigned>(p[0] | p[1] << 8);
    out[0] = k5to8[v & 31];
    out[1] = k5to8[(v >> 5) & 31];
    out[2] = k5to8[(v >> 10) & 31];
}

// Run-length d'une ligne : une suite de deux pixels égaux ou plus est un paquet répété, le reste des paquets bruts ;
// aucun paquet ne passe d'une ligne à la suivante (TGA 2.0)
void tgaRow(const uint8_t* row, size_t n, size_t bpp, std::vector<uint8_t>& out)
{
    const auto same = [&](size_t a, size_t b) { return std::memcmp(row + a * bpp, row + b * bpp, bpp) == 0; };
    size_t i = 0;
    while (i < n) {
        size_t run = 1;
        while (i + run < n && run < 128 && same(i + run, i)) ++run;
        if (run >= 2) {
            out.push_back(static_cast<uint8_t>(0x80 | (run - 1)));
            out.insert(out.end(), row + i * bpp, row + (i + 1) * bpp);
            i += run;
            continue;
        }
        const size_t start = i;
        while (i < n && i - start < 128 && !(i > start && i + 1 < n && same(i, i + 1))) ++i;
        out.push_back(static_cast<uint8_t>(i - start - 1));
        out.insert(out.end(), row + start * bpp, row + i * bpp);
    }
}

// La plausibilité de l'en-tête, faute de signature (format.rs looks_like_tga)
bool looksLikeTga(const std::vector<uint8_t>& b)
{
    if (b.size() < 18) return false;
    if (b.size() >= 26 && std::memcmp(b.data() + b.size() - 18, "TRUEVISION-XFILE.\0", 18) == 0) return true;
    const int cmapType = b[1], type = b[2], cmapLen = le16(b, 5), cmapDepth = b[7], w = le16(b, 12), h = le16(b, 14), depth = b[16], desc = b[17];
    const bool typeOk = type == 1 || type == 2 || type == 3 || type == 9 || type == 10 || type == 11;
    const bool mapped = type == 1 || type == 9;
    const bool cmapOk = cmapType == 0 ? cmapLen == 0 && cmapDepth == 0 && !mapped
                        : cmapType == 1 ? mapped && cmapLen > 0 && (cmapDepth == 15 || cmapDepth == 16 || cmapDepth == 24 || cmapDepth == 32)
                                        : false;
    const bool depthOk = mapped ? depth == 8 : (type == 3 || type == 11) ? depth == 8 || depth == 16 : depth == 15 || depth == 16 || depth == 24 || depth == 32;
    return typeOk && cmapOk && depthOk && w > 0 && h > 0 && (desc & 0xc0) == 0;
}

// ---------------------------------------------------------------- PCX (codecs/pcx.rs)

bool looksLikePcx(const std::vector<uint8_t>& b)
{
    if (b.size() < 128 || b[0] != 0x0a || !(b[1] == 0 || (b[1] >= 2 && b[1] <= 5)) || b[2] != 1) return false;
    const unsigned bits = b[3], planes = b[65], stride = le16(b, 66);
    const unsigned x0 = le16(b, 4), y0 = le16(b, 6), x1 = le16(b, 8), y1 = le16(b, 10);
    if (x1 < x0 || y1 < y0 || !(bits == 1 || bits == 2 || bits == 4 || bits == 8) || planes < 1 || planes > 4) return false;
    const unsigned width = x1 - x0 + 1, minStride = (width * bits + 7) / 8;
    return stride >= minStride && stride > 0 && (bits != 8 || planes == 1 || planes == 3 || planes == 4) && (bits == 8 || bits * planes <= 4);
}

// Une ligne compressée, tous ses plans ; un paquet ne passe jamais d'une ligne à l'autre
bool pcxRow(const uint8_t* b, size_t end, size_t& pos, std::vector<uint8_t>& out, std::string& error)
{
    size_t n = 0;
    while (n < out.size()) {
        if (pos >= end) return fail(error, "PCX : données de pixels tronquées.");
        const uint8_t code = b[pos++];
        size_t count = 1;
        uint8_t value = code;
        if (code >= 0xc0) {
            count = code & 0x3f;
            if (pos >= end) return fail(error, "PCX : paquet RLE tronqué.");
            value = b[pos++];
        }
        if (count == 0 || count > out.size() - n) return fail(error, "PCX : un paquet RLE déborde de sa ligne ou est vide.");
        std::fill_n(out.begin() + static_cast<std::ptrdiff_t>(n), count, value);
        n += count;
    }
    return true;
}

// ---------------------------------------------------------------- Netpbm (codecs/pnm.rs)

struct PnmReader {
    const std::vector<uint8_t>& b;
    size_t pos = 0;
    void skipSpaceAndComments()
    {
        while (pos < b.size()) {
            if (b[pos] == '#') {
                while (pos < b.size() && b[pos] != '\n' && b[pos] != '\r') ++pos;
            } else if (space(b[pos])) {
                ++pos;
            } else {
                break;
            }
        }
    }
    bool token(std::string& out)
    {
        skipSpaceAndComments();
        const size_t start = pos;
        while (pos < b.size() && !space(b[pos]) && b[pos] != '#') ++pos;
        out.assign(b.begin() + static_cast<std::ptrdiff_t>(start), b.begin() + static_cast<std::ptrdiff_t>(pos));
        return pos > start;
    }
    bool uint(uint32_t& v)
    {
        std::string t;
        if (!token(t) || t.empty() || t.size() > 10 || !std::all_of(t.begin(), t.end(), [](char c) { return c >= '0' && c <= '9'; })) return false;
        const unsigned long long x = std::stoull(t);
        if (x > 0xffffffffull) return false;
        v = static_cast<uint32_t>(x);
        return true;
    }
    bool singleSpace()
    {
        if (pos < b.size() && space(b[pos])) {
            ++pos;
            return true;
        }
        return false;
    }
    // P4 à P6 permettent un commentaire avant le séparateur unique
    bool rawSeparator()
    {
        if (pos < b.size() && b[pos] == '#')
            while (pos < b.size() && b[pos] != '\n' && b[pos] != '\r') ++pos;
        return singleSpace();
    }
    // PAM finit son en-tête par une ligne close par LF
    bool pamEnd()
    {
        while (pos < b.size()) {
            const uint8_t c = b[pos++];
            if (c == '\n') return true;
            if (!space(c)) return false;
        }
        return false;
    }
};

// Les valeurs de 0 à maxval ramenées à toute l'étendue de l'échantillon (8 bits jusqu'à 255, 16 bits au-delà)
struct PnmSamples {
    uint32_t maxval = 255;
    RasterImage* out = nullptr;
    size_t at = 0;
    bool push(uint32_t v)
    {
        if (v > maxval) return false;
        if (out->sample == RasterImage::Sample::U8) {
            out->data[at] = static_cast<uint8_t>(maxval == 255 ? v : (v * 255 + maxval / 2) / maxval);
        } else {
            const auto q = static_cast<uint16_t>(maxval == 65535 ? v : (static_cast<uint64_t>(v) * 65535 + maxval / 2) / maxval);
            out->setU16(at, q);
        }
        ++at;
        return true;
    }
};

bool pnmBinary(const std::vector<uint8_t>& b, size_t pos, PnmSamples& s, size_t n, std::string& error)
{
    const size_t unit = s.maxval < 256 ? 1 : 2;
    if (b.size() < pos || (b.size() - pos) / unit < n) return fail(error, "Netpbm : données tronquées.");
    for (size_t i = 0; i < n; ++i) {
        const uint32_t v = unit == 1 ? b[pos + i] : be16(&b[pos + 2 * i]);
        if (!s.push(v)) return fail(error, "Netpbm : une valeur dépasse maxval.");
    }
    return true;
}

// left : les octets qui suivent l'en-tête ; perSample : le moins qu'une valeur en prend (0 : le PBM brut, un bit).
// Un petit fichier n'obtient pas la mémoire de l'image énorme qu'il annonce (PhotoCraft #1110)
bool pnmAllocate(RasterImage& out, uint32_t w, uint32_t h, RasterImage::Layout l, uint32_t maxval, size_t left, size_t perSample, std::string& error)
{
    if (maxval < 1 || maxval > 65535) return fail(error, "Netpbm : maxval " + std::to_string(maxval) + " invalide.");
    const RasterImage::Sample s = maxval <= 255 ? RasterImage::Sample::U8 : RasterImage::Sample::U16;
    if (!rasterSizeOk(w, h, RasterImage::channels(l) * RasterImage::sampleBytes(s), error)) return false;
    const uint64_t n = uint64_t(w) * h * static_cast<uint64_t>(RasterImage::channels(l));
    const uint64_t need = perSample ? n * perSample : (uint64_t(w) + 7) / 8 * h;
    if (left < need) return fail(error, "Netpbm : données tronquées.");
    if (!out.allocate(static_cast<int>(w), static_cast<int>(h), l, s)) return fail(error, "Image trop grande.");
    return true;
}

// ---------------------------------------------------------------- Amiga IFF/ILBM (codecs/iff.rs)

bool looksLikeIff(const std::vector<uint8_t>& b) { return b.size() >= 12 && std::memcmp(b.data(), "FORM", 4) == 0 && (std::memcmp(b.data() + 8, "ILBM", 4) == 0 || std::memcmp(b.data() + 8, "PBM ", 4) == 0); }

struct IffChunk {
    char id[4];
    const uint8_t* data;
    size_t len;
};
// Les morceaux du FORM, depuis l'octet 12 jusqu'à sa longueur ; s'arrête au premier mal formé
std::vector<IffChunk> iffChunks(const std::vector<uint8_t>& b)
{
    std::vector<IffChunk> out;
    if (b.size() < 8) return out;
    const size_t end = std::min(b.size(), static_cast<size_t>(be32(b.data() + 4)) + 8);
    size_t pos = 12;
    while (pos + 8 <= end) {
        const size_t len = be32(b.data() + pos + 4), start = pos + 8;
        if (len > b.size() - start) break;
        IffChunk c{};
        std::memcpy(c.id, b.data() + pos, 4);
        c.data = b.data() + start;
        c.len = len;
        out.push_back(c);
        pos = start + len + (len & 1); // longueur paire
    }
    return out;
}
const IffChunk* iffFind(const std::vector<IffChunk>& chunks, const char* id)
{
    for (const IffChunk& c : chunks)
        if (!std::memcmp(c.id, id, 4)) return &c;
    return nullptr;
}

// ByteRun1 (PackBits) d'une ligne de plan ; rend les octets lus, ou -1. Un octet 0x80 ne fait rien.
long unpackByteRun1(const uint8_t* src, size_t len, uint8_t* out, size_t n, std::string& error)
{
    size_t i = 0, o = 0;
    while (o < n) {
        if (i >= len) return fail(error, "IFF : données ByteRun1 tronquées."), -1;
        const auto c = static_cast<int8_t>(src[i++]);
        if (c >= 0) {
            const size_t count = static_cast<size_t>(c) + 1;
            if (count > len - i) return fail(error, "IFF : suite ByteRun1 tronquée."), -1;
            if (count > n - o) return fail(error, "IFF : une suite ByteRun1 déborde de la ligne de plan."), -1;
            std::memcpy(out + o, src + i, count);
            i += count;
            o += count;
        } else if (c != -128) {
            const size_t count = static_cast<size_t>(1 - c);
            if (i >= len) return fail(error, "IFF : répétition ByteRun1 tronquée."), -1;
            const uint8_t v = src[i++];
            if (count > n - o) return fail(error, "IFF : une répétition ByteRun1 déborde de la ligne de plan."), -1;
            std::memset(out + o, v, count);
            o += count;
        }
    }
    return static_cast<long>(i);
}

// Trois octets égaux ou plus font une répétition (128 au plus), le reste des suites littérales (128 au plus)
void packByteRun1(const uint8_t* row, size_t n, std::vector<uint8_t>& out)
{
    size_t i = 0;
    while (i < n) {
        const uint8_t v = row[i];
        size_t repeat = 0;
        while (i + repeat < n && repeat < 128 && row[i + repeat] == v) ++repeat;
        if (repeat >= 3) {
            out.push_back(static_cast<uint8_t>(static_cast<int8_t>(1 - static_cast<int>(repeat))));
            out.push_back(v);
            i += repeat;
            continue;
        }
        const size_t start = i;
        while (i < n && i - start < 128) {
            if (i + 2 < n && row[i] == row[i + 1] && row[i + 1] == row[i + 2]) break;
            ++i;
        }
        out.push_back(static_cast<uint8_t>(i - start - 1));
        out.insert(out.end(), row + start, row + i);
    }
}

void iffChunk(std::vector<uint8_t>& out, const char* id, const std::vector<uint8_t>& data)
{
    out.insert(out.end(), id, id + 4);
    const auto n = static_cast<uint32_t>(data.size());
    for (int k = 24; k >= 0; k -= 8) out.push_back(static_cast<uint8_t>(n >> k));
    out.insert(out.end(), data.begin(), data.end());
    if (data.size() % 2) out.push_back(0);
}

} // namespace

// ---------------------------------------------------------------- reconnaissance

RasterFormat rasterFormatOf(const std::vector<uint8_t>& b)
{
    // Les formats que lisent Qt ou core/imagefile.h ne sont pas les nôtres (detect les essaie d'abord)
    if (startsWith(b, "\x89PNG", 4) || startsWith(b, "\xff\xd8", 2) || startsWith(b, "GIF8", 4) || startsWith(b, "II*\0", 4) || startsWith(b, "MM\0*", 4) ||
        startsWith(b, "II+\0", 4) || startsWith(b, "MM\0+", 4) || (b.size() >= 14 && startsWith(b, "BM", 2)) || (b.size() >= 12 && startsWith(b, "RIFF", 4)) ||
        startsWith(b, "\x76\x2f\x31\x01", 4) || startsWith(b, "#?RADIANCE", 10) || startsWith(b, "#?RGBE", 6) || startsWith(b, "%PDF", 4) || startsWith(b, "8BPS", 4))
        return RasterFormat::None;
    if (startsWith(b, "qoif", 4)) return RasterFormat::Qoi;
    if (startsWith(b, "DDS ", 4)) return RasterFormat::Dds;
    if (b.size() >= 3 && b[0] == 'P' && ((b[1] >= '1' && b[1] <= '7') || b[1] == 'F' || b[1] == 'f') && space(b[2])) return RasterFormat::Netpbm;
    if (startsWith(b, "SDPX", 4) || startsWith(b, "XPDS", 4)) return RasterFormat::Dpx;
    if (startsWith(b, "\x80\x2a\x5f\xd7", 4)) return RasterFormat::Cineon;
    if (b.size() >= 132 && std::memcmp(b.data() + 128, "DICM", 4) == 0) return RasterFormat::Dicom;
    if (looksLikeIff(b)) return RasterFormat::Iff;
    if (startsWith(b, "SIMPLE  =", 9)) return RasterFormat::Fits;
    if (looksLikePcx(b)) return RasterFormat::Pcx;
    if (looksLikeTga(b)) return RasterFormat::Targa;
    return RasterFormat::None;
}

RasterFormat rasterFormatForSuffix(const std::string& s)
{
    if (s == "tga" || s == "icb" || s == "vda" || s == "vst") return RasterFormat::Targa;
    if (s == "dds") return RasterFormat::Dds;
    if (s == "qoi") return RasterFormat::Qoi;
    if (s == "fits" || s == "fit" || s == "fts") return RasterFormat::Fits;
    if (s == "dcm" || s == "dicom" || s == "dc3" || s == "dic") return RasterFormat::Dicom;
    if (s == "dpx") return RasterFormat::Dpx;
    if (s == "cin") return RasterFormat::Cineon;
    if (s == "iff" || s == "lbm" || s == "ilbm") return RasterFormat::Iff;
    if (s == "pcx") return RasterFormat::Pcx;
    if (s == "pnm" || s == "pbm" || s == "pgm" || s == "ppm" || s == "pam" || s == "pfm") return RasterFormat::Netpbm;
    return RasterFormat::None;
}

const char* rasterFormatName(RasterFormat f)
{
    switch (f) {
    case RasterFormat::Targa: return "Targa";
    case RasterFormat::Dds: return "DDS";
    case RasterFormat::Qoi: return "QOI";
    case RasterFormat::Fits: return "FITS";
    case RasterFormat::Dicom: return "DICOM";
    case RasterFormat::Dpx: return "DPX";
    case RasterFormat::Cineon: return "Cineon";
    case RasterFormat::Iff: return "Amiga IFF";
    case RasterFormat::Pcx: return "PCX";
    case RasterFormat::Netpbm: return "Netpbm";
    case RasterFormat::None: break;
    }
    return "";
}

bool rasterWritable(RasterFormat f) { return f != RasterFormat::None && f != RasterFormat::Pcx && f != RasterFormat::Qoi && f != RasterFormat::Dicom; }

// ---------------------------------------------------------------- Targa

bool decodeTga(const std::vector<uint8_t>& b, RasterImage& out, std::string& error)
{
    if (b.size() < 18) return fail(error, "Targa : en-tête tronqué.");
    const int idLength = b[0], mapType = b[1], type = b[2], mapOrigin = le16(b, 3), mapLength = le16(b, 5), mapEntry = b[7];
    const int width = le16(b, 12), height = le16(b, 14), depth = b[16], desc = b[17];
    if (width == 0 || height == 0) return fail(error, "Targa : image vide.");
    const bool mapped = type == 1 || type == 9, rle = type == 9 || type == 10 || type == 11, color = type == 1 || type == 2 || type == 9 || type == 10;
    if (!(mapped || type == 2 || type == 3 || type == 10 || type == 11)) return fail(error, "Targa : type d'image " + std::to_string(type) + " non pris en charge.");
    if (mapped) {
        if (mapType != 1) return fail(error, "Targa : une image à palette demande une table de couleurs.");
        if (depth != 8 && depth != 16) return fail(error, "Targa : les index de la palette doivent faire 1 ou 2 octets.");
        if (depth > mapEntry) return fail(error, "Targa : index plus larges que les couleurs.");
    }
    const int attrib = desc & 0x0f, total = mapped ? mapEntry : depth, other = total - attrib;
    if (other < 0) return fail(error, "Targa : plus de bits d'alpha que de bits de pixel.");
    // Disposition : BGR et BGRA ; le bit « attribut » des pixels de 5 bits par primaire n'est pas un alpha
    RasterImage::Layout layout;
    bool five = false;
    if (color && ((attrib == 0 && other == 32) || (attrib == 8 && other == 24))) layout = RasterImage::Layout::Rgba;
    else if (color && attrib == 0 && other == 24) layout = RasterImage::Layout::Rgb;
    else if (color && ((attrib == 1 && other == 15) || (attrib == 0 && (other == 15 || other == 16)))) {
        layout = RasterImage::Layout::Rgb;
        five = true;
    } else if (!color && attrib == 8 && other == 8) layout = RasterImage::Layout::GrayA;
    else if (!color && ((attrib == 0 && other == 8) || (attrib == 8 && other == 0))) layout = RasterImage::Layout::Gray;
    else return fail(error, "Targa : profondeur de " + std::to_string(depth) + " bits non prise en charge.");

    size_t pos = 18 + static_cast<size_t>(idLength);
    std::vector<uint8_t> map; // couleurs de la palette en BGR(A), 5 bits déjà étendus
    size_t entry = 0;
    if (mapType == 1) {
        if (mapEntry != 15 && mapEntry != 16 && mapEntry != 24 && mapEntry != 32) return fail(error, "Targa : taille d'entrée de palette non prise en charge.");
        entry = (static_cast<size_t>(mapEntry) + 7) / 8;
        const size_t n = entry * static_cast<size_t>(mapLength);
        if (b.size() < pos + n) return fail(error, "Targa : palette tronquée.");
        if (mapped) {
            if (mapEntry <= 16) {
                for (size_t i = 0; i < static_cast<size_t>(mapLength); ++i) {
                    uint8_t c[3];
                    rgb15(&b[pos + 2 * i], c);
                    map.insert(map.end(), c, c + 3);
                }
                entry = 3;
            } else {
                map.assign(b.begin() + static_cast<std::ptrdiff_t>(pos), b.begin() + static_cast<std::ptrdiff_t>(pos + n));
            }
        }
        pos += n;
    } else if (pos > b.size()) {
        return fail(error, "Targa : en-tête tronqué.");
    }
    const size_t raw = (static_cast<size_t>(depth) + 7) / 8;
    if (!rasterSizeOk(width, height, RasterImage::channels(layout), error)) return false;
    const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
    std::vector<uint8_t> data(count * raw);
    if (rle) {
        size_t at = 0;
        while (at < data.size()) {
            if (pos >= b.size()) return fail(error, "Targa : données tronquées.");
            const uint8_t packet = b[pos++];
            if (packet & 0x80) {
                const size_t repeat = (packet & 0x7f) + 1u;
                if (b.size() - pos < raw) return fail(error, "Targa : données tronquées.");
                for (size_t k = 0; k < repeat && at < data.size(); ++k, at += raw) std::memcpy(&data[at], &b[pos], raw);
                pos += raw;
            } else {
                const size_t n = std::min((packet + 1u) * raw, data.size() - at);
                if (b.size() - pos < n) return fail(error, "Targa : données tronquées.");
                std::memcpy(&data[at], &b[pos], n);
                pos += n;
                at += n;
            }
        }
    } else {
        if (b.size() - pos < data.size()) return fail(error, "Targa : données tronquées.");
        std::memcpy(data.data(), &b[pos], data.size());
    }
    // Origine en bas (bit 5 à 0) : lignes retournées ; de droite à gauche (bit 4) : pixels retournés
    const size_t rowBytes = static_cast<size_t>(width) * raw;
    if (!(desc & 0x20))
        for (size_t y = 0; y < static_cast<size_t>(height) / 2; ++y)
            std::swap_ranges(data.begin() + static_cast<std::ptrdiff_t>(y * rowBytes), data.begin() + static_cast<std::ptrdiff_t>((y + 1) * rowBytes),
                             data.begin() + static_cast<std::ptrdiff_t>((static_cast<size_t>(height) - 1 - y) * rowBytes));
    if (desc & 0x10)
        for (size_t y = 0; y < static_cast<size_t>(height); ++y)
            for (size_t x = 0; x < static_cast<size_t>(width) / 2; ++x)
                std::swap_ranges(data.begin() + static_cast<std::ptrdiff_t>(y * rowBytes + x * raw), data.begin() + static_cast<std::ptrdiff_t>(y * rowBytes + (x + 1) * raw),
                                 data.begin() + static_cast<std::ptrdiff_t>(y * rowBytes + (static_cast<size_t>(width) - 1 - x) * raw));
    if (!out.allocate(width, height, layout, RasterImage::Sample::U8)) return fail(error, "Image trop grande.");
    const size_t bpp = static_cast<size_t>(out.channels());
    for (size_t i = 0; i < count; ++i) {
        uint8_t* o = &out.data[i * bpp];
        const uint8_t* p = &data[i * raw];
        if (mapped) {
            const size_t index = raw == 1 ? p[0] : static_cast<size_t>(p[0] | p[1] << 8);
            if (index < static_cast<size_t>(mapOrigin) || (index - static_cast<size_t>(mapOrigin) + 1) * entry > map.size()) return fail(error, "Targa : index de palette invalide.");
            p = &map[(index - static_cast<size_t>(mapOrigin)) * entry];
            std::memcpy(o, p, bpp);
        } else if (five) {
            rgb15(p, o);
        } else {
            std::memcpy(o, p, bpp);
        }
        if (bpp >= 3) std::swap(o[0], o[2]); // BGR vers RVB
    }
    return true;
}

std::vector<uint8_t> encodeTga(const RasterImage& img, std::string& error, bool rle, bool rgb555)
{
    if (img.sample != RasterImage::Sample::U8) return fail(error, "Targa : 8 bits par couche seulement."), std::vector<uint8_t>();
    int type = 10, alpha = 0;
    switch (img.layout) {
    case RasterImage::Layout::Gray: type = 11; break;
    case RasterImage::Layout::GrayA: type = 11, alpha = 8; break;
    case RasterImage::Layout::Rgb: break;
    case RasterImage::Layout::Rgba: alpha = 8; break;
    default: return fail(error, "Targa : disposition des couches impossible."), std::vector<uint8_t>();
    }
    if (img.width > 65535 || img.height > 65535) return fail(error, "Targa : 65535 × 65535 pixels au plus."), std::vector<uint8_t>();
    if (!rle) type -= 8;
    if (rgb555 && img.layout != RasterImage::Layout::Rgb) return fail(error, "Targa 16 bits : image RVB attendue."), std::vector<uint8_t>();
    const size_t bpp = rgb555 ? 2 : static_cast<size_t>(img.channels()), row = img.rowBytes();
    if (img.width <= 0 || img.height <= 0 || img.data.size() < row * size_t(img.height))
        return fail(error, "Targa : données de pixels incomplètes."), std::vector<uint8_t>();
    std::vector<uint8_t> out{0, 0, static_cast<uint8_t>(type), 0, 0, 0, 0, 0, 0, 0, 0, 0};
    for (int v : {img.width, img.height}) {
        out.push_back(static_cast<uint8_t>(v));
        out.push_back(static_cast<uint8_t>(v >> 8));
    }
    out.push_back(static_cast<uint8_t>(bpp * 8));
    out.push_back(static_cast<uint8_t>(alpha)); // bits d'alpha, origine en bas à gauche
    std::vector<uint8_t> px(size_t(img.width) * bpp);
    for (int y = img.height - 1; y >= 0; --y) {
        const auto* src = img.data.data() + size_t(y) * row;
        if (rgb555) {
            const auto five = [](unsigned v) { return (v * 31 + 127) / 255; };
            for (int x = 0; x < img.width; ++x, src += 3) {
                const unsigned v = (five(src[0]) << 10) | (five(src[1]) << 5) | five(src[2]);
                px[2 * x] = uint8_t(v);
                px[2 * x + 1] = uint8_t(v >> 8);
            }
        } else {
            std::memcpy(px.data(), src, row);
            if (bpp >= 3)
                for (size_t x = 0; x < static_cast<size_t>(img.width); ++x) std::swap(px[x * bpp], px[x * bpp + 2]);
        }
        if (rle) tgaRow(px.data(), static_cast<size_t>(img.width), bpp, out);
        else out.insert(out.end(), px.begin(), px.end());
    }
    static const char footer[] = "\0\0\0\0\0\0\0\0TRUEVISION-XFILE.";
    out.insert(out.end(), footer, footer + 26); // avec le zéro final
    return out;
}

// ---------------------------------------------------------------- QOI (caisse qoi)

bool decodeQoi(const std::vector<uint8_t>& b, RasterImage& out, std::string& error)
{
    if (b.size() < 14 || !startsWith(b, "qoif", 4)) return fail(error, "QOI : en-tête invalide.");
    const uint32_t w = be32(&b[4]), h = be32(&b[8]);
    const int channels = b[12];
    if (channels != 3 && channels != 4) return fail(error, "QOI : nombre de couches invalide.");
    if (b[13] > 1) return fail(error, "QOI : espace de couleurs invalide.");
    if (!rasterSizeOk(w, h, channels, error)) return false;
    if (!out.allocate(static_cast<int>(w), static_cast<int>(h), channels == 4 ? RasterImage::Layout::Rgba : RasterImage::Layout::Rgb, RasterImage::Sample::U8)) return fail(error, "Image trop grande.");
    std::array<std::array<uint8_t, 4>, 64> index{};
    std::array<uint8_t, 4> px{0, 0, 0, 255};
    size_t pos = 14, run = 0;
    const size_t n = static_cast<size_t>(w) * h, end = b.size();
    for (size_t i = 0; i < n; ++i) {
        if (run > 0) {
            --run;
        } else {
            if (pos >= end) return fail(error, "QOI : données tronquées.");
            const uint8_t op = b[pos++];
            if (op == 0xfe || op == 0xff) {
                const size_t k = op == 0xfe ? 3 : 4;
                if (end - pos < k) return fail(error, "QOI : données tronquées.");
                std::memcpy(px.data(), &b[pos], k);
                pos += k;
            } else if ((op >> 6) == 0) {
                px = index[op & 63];
            } else if ((op >> 6) == 1) {
                px[0] = static_cast<uint8_t>(px[0] + ((op >> 4) & 3) - 2);
                px[1] = static_cast<uint8_t>(px[1] + ((op >> 2) & 3) - 2);
                px[2] = static_cast<uint8_t>(px[2] + (op & 3) - 2);
            } else if ((op >> 6) == 2) {
                if (pos >= end) return fail(error, "QOI : données tronquées.");
                const int g = (op & 63) - 32, next = b[pos++];
                px[0] = static_cast<uint8_t>(px[0] + g - 8 + ((next >> 4) & 15));
                px[1] = static_cast<uint8_t>(px[1] + g);
                px[2] = static_cast<uint8_t>(px[2] + g - 8 + (next & 15));
            } else {
                run = op & 63;
            }
            index[(px[0] * 3u + px[1] * 5u + px[2] * 7u + px[3] * 11u) % 64] = px;
        }
        std::memcpy(&out.data[i * static_cast<size_t>(channels)], px.data(), static_cast<size_t>(channels));
    }
    return true;
}

// ---------------------------------------------------------------- PCX

bool decodePcx(const std::vector<uint8_t>& b, RasterImage& out, std::string& error)
{
    if (!looksLikePcx(b)) return fail(error, "PCX : en-tête invalide ou disposition des pixels non prise en charge.");
    const size_t w = le16(b, 8) - le16(b, 4) + 1u, h = le16(b, 10) - le16(b, 6) + 1u;
    const size_t bits = b[3], planes = b[65], stride = le16(b, 66);
    const RasterImage::Layout layout = bits == 8 && planes == 4 ? RasterImage::Layout::Rgba : RasterImage::Layout::Rgb;
    if (!rasterSizeOk(static_cast<int64_t>(w), static_cast<int64_t>(h), RasterImage::channels(layout), error)) return false;
    const size_t rowLen = stride * planes;
    // Les 769 derniers octets peuvent être la palette VGA d'une image 8 bits à index
    bool vga = bits == 8 && planes == 1 && b.size() >= 128 + 769 && b[b.size() - 769] == 0x0c;
    if (bits == 8 && planes == 1 && !vga && le16(b, 68) != 2) return fail(error, "PCX : image 8 bits à index sans palette de 256 couleurs.");
    size_t imageEnd = vga ? b.size() - 769 : b.size();
    const bool ambiguous = vga && le16(b, 68) == 2;
    // Assez d'octets pour toutes les lignes, avant de réserver l'image
    const size_t minPackets = rowLen / 63 * 2 + (rowLen % 63 == 0 ? 0 : rowLen % 63 == 1 ? 1 : 2);
    const size_t encodedEnd = ambiguous ? b.size() : imageEnd;
    if (encodedEnd - std::min<size_t>(encodedEnd, 128) < minPackets * h) return fail(error, "PCX : données trop courtes pour l'image annoncée.");
    std::vector<uint8_t> row(rowLen);
    if (ambiguous) {
        // Une image en gris sans palette peut avoir 0x0C à la place de la marque : la fin des lignes tranche
        size_t rasterEnd = 128;
        for (size_t y = 0; y < h; ++y)
            if (!pcxRow(b.data(), b.size(), rasterEnd, row, error)) return false;
        if (rasterEnd > imageEnd) {
            if (rasterEnd != b.size()) return fail(error, "PCX : fin de palette ambiguë dans une image en gris.");
            vga = false;
            imageEnd = b.size();
        }
    }
    if (!out.allocate(static_cast<int>(w), static_cast<int>(h), layout, RasterImage::Sample::U8)) return fail(error, "Image trop grande.");
    const size_t nc = static_cast<size_t>(out.channels());
    size_t p = 128;
    for (size_t y = 0; y < h; ++y) {
        if (!pcxRow(b.data(), imageEnd, p, row, error)) return false;
        for (size_t x = 0; x < w; ++x) {
            uint8_t rgba[4] = {0, 0, 0, 255};
            if (bits == 8 && planes >= 3) {
                for (size_t c = 0; c < planes; ++c) rgba[c] = row[c * stride + x];
            } else {
                size_t index;
                if (bits == 8) {
                    index = row[x];
                } else {
                    const size_t bit = x * bits, shift = 8 - bits - bit % 8, mask = (1u << bits) - 1;
                    index = 0;
                    for (size_t plane = 0; plane < planes; ++plane) index |= ((static_cast<size_t>(row[plane * stride + bit / 8]) >> shift) & mask) << (plane * bits);
                }
                if (vga) {
                    std::memcpy(rgba, &b[imageEnd + 1 + index * 3], 3);
                } else if (bits == 8) {
                    rgba[0] = rgba[1] = rgba[2] = static_cast<uint8_t>(index); // palette-info 2 : niveaux de gris
                } else {
                    std::memcpy(rgba, &b[16 + index * 3], 3);
                }
            }
            std::memcpy(&out.data[(y * w + x) * nc], rgba, nc);
        }
    }
    const int xdpi = le16(b, 12), ydpi = le16(b, 14);
    if (xdpi > 0 && ydpi > 0) out.dpi = xdpi;
    return true;
}

// ---------------------------------------------------------------- Netpbm

bool decodePnm(const std::vector<uint8_t>& b, RasterImage& out, std::string& error)
{
    using L = RasterImage::Layout;
    if (b.size() < 2 || b[0] != 'P') return fail(error, "Netpbm : ce n'est pas un fichier Netpbm.");
    const uint8_t kind = b[1];
    PnmReader r{b, 2};
    const std::string badHeader = "Netpbm : en-tête invalide.";
    if (kind == '1' || kind == '4') {
        uint32_t w = 0, h = 0;
        if (!r.uint(w) || !r.uint(h)) return fail(error, badHeader);
        if (!pnmAllocate(out, w, h, L::Gray, 255, b.size() - r.pos, kind == '1' ? 1 : 0, error)) return false;
        if (kind == '4') {
            if (!r.rawSeparator()) return fail(error, "Netpbm : il manque l'espace après l'en-tête.");
            const size_t row = (w + 7) / 8;
            if (b.size() - r.pos < row * h) return fail(error, "Netpbm : données tronquées.");
            for (size_t y = 0; y < h; ++y)
                for (size_t x = 0; x < w; ++x) out.data[y * w + x] = (b[r.pos + y * row + x / 8] >> (7 - x % 8)) & 1 ? 0 : 255;
        } else {
            for (size_t i = 0, n = static_cast<size_t>(w) * h; i < n; ++i) {
                r.skipSpaceAndComments();
                if (r.pos >= b.size()) return fail(error, "Netpbm : données tronquées.");
                const uint8_t c = b[r.pos++];
                if (c != '0' && c != '1') return fail(error, "Netpbm : chiffre PBM invalide.");
                out.data[i] = c == '1' ? 0 : 255;
            }
        }
        return true;
    }
    if (kind == '2' || kind == '3' || kind == '5' || kind == '6') {
        uint32_t w = 0, h = 0, maxval = 0;
        if (!r.uint(w) || !r.uint(h) || !r.uint(maxval)) return fail(error, badHeader);
        const L layout = kind == '2' || kind == '5' ? L::Gray : L::Rgb;
        // En ASCII, un chiffre et un espace par valeur
        if (!pnmAllocate(out, w, h, layout, maxval, b.size() - r.pos + 1, kind <= '3' || maxval > 255 ? 2 : 1, error)) return false;
        PnmSamples s{maxval, &out};
        const size_t n = out.samples();
        if (kind == '5' || kind == '6') {
            if (!r.rawSeparator()) return fail(error, "Netpbm : il manque l'espace après l'en-tête.");
            return pnmBinary(b, r.pos, s, n, error);
        }
        for (size_t i = 0; i < n; ++i) {
            uint32_t v = 0;
            if (!r.uint(v)) return fail(error, "Netpbm : valeur invalide ou données tronquées.");
            if (!s.push(v)) return fail(error, "Netpbm : une valeur dépasse maxval.");
        }
        return true;
    }
    if (kind == '7') {
        uint32_t w = 0, h = 0, depth = 0, maxval = 0;
        bool hw = false, hh = false, hd = false, hm = false;
        std::string tupltype, tok;
        for (;;) {
            if (!r.token(tok)) return fail(error, badHeader);
            if (tok == "WIDTH") hw = r.uint(w);
            else if (tok == "HEIGHT") hh = r.uint(h);
            else if (tok == "DEPTH") hd = r.uint(depth);
            else if (tok == "MAXVAL") hm = r.uint(maxval);
            else if (tok == "TUPLTYPE") {
                std::string t;
                if (!r.token(t)) return fail(error, badHeader);
                if (!tupltype.empty()) tupltype += ' ';
                tupltype += t;
            } else if (tok == "ENDHDR") break;
            else return fail(error, "Netpbm : champ d'en-tête PAM inconnu.");
            if ((tok == "WIDTH" && !hw) || (tok == "HEIGHT" && !hh) || (tok == "DEPTH" && !hd) || (tok == "MAXVAL" && !hm)) return fail(error, badHeader);
        }
        if (!r.pamEnd()) return fail(error, "Netpbm : fin d'en-tête PAM invalide.");
        if (!hw || !hh || !hd || !hm) return fail(error, "Netpbm : en-tête PAM incomplet.");
        L layout;
        const std::string& t = tupltype;
        if ((t == "BLACKANDWHITE" || t == "GRAYSCALE" || t.empty()) && depth == 1) layout = L::Gray;
        else if ((t == "BLACKANDWHITE_ALPHA" || t == "GRAYSCALE_ALPHA" || t.empty()) && depth == 2) layout = L::GrayA;
        else if ((t == "RGB" || t.empty()) && depth == 3) layout = L::Rgb;
        else if ((t == "RGB_ALPHA" || t.empty()) && depth == 4) layout = L::Rgba;
        else if (t == "CMYK" && depth == 4) layout = L::Cmyk;
        else if (t == "CMYK_ALPHA" && depth == 5) layout = L::CmykA;
        else return fail(error, "Netpbm : type PAM « " + t + " » de profondeur " + std::to_string(depth) + " non pris en charge.");
        if (!pnmAllocate(out, w, h, layout, maxval, b.size() - r.pos, maxval > 255 ? 2 : 1, error)) return false;
        PnmSamples s{maxval, &out};
        return pnmBinary(b, r.pos, s, out.samples(), error);
    }
    if (kind == 'F' || kind == 'f') {
        uint32_t w = 0, h = 0;
        std::string scaleText;
        if (!r.uint(w) || !r.uint(h) || !r.token(scaleText)) return fail(error, badHeader);
        double parsed = 0;
        const bool read = parseDecimal(scaleText, parsed);
        const auto scale = static_cast<float>(parsed);
        if (!read || !std::isfinite(scale) || scale == 0) return fail(error, "Netpbm : échelle PFM invalide.");
        if (!r.singleSpace()) return fail(error, "Netpbm : il manque l'espace après l'en-tête.");
        const L layout = kind == 'F' ? L::Rgb : L::Gray;
        if (!rasterSizeOk(w, h, RasterImage::channels(layout) * 4, error)) return false;
        if ((b.size() - r.pos) / 4 / static_cast<size_t>(RasterImage::channels(layout)) < size_t(w) * h) return fail(error, "Netpbm : données tronquées.");
        if (!out.allocate(static_cast<int>(w), static_cast<int>(h), layout, RasterImage::Sample::F32)) return fail(error, "Image trop grande.");
        const size_t row = static_cast<size_t>(w) * static_cast<size_t>(out.channels());
        if ((b.size() - r.pos) / 4 < row * h) return fail(error, "Netpbm : données tronquées.");
        const bool le = scale < 0;
        for (size_t y = 0; y < h; ++y) // lignes de bas en haut
            for (size_t i = 0; i < row; ++i) {
                const uint8_t* p = &b[r.pos + (y * row + i) * 4];
                const uint32_t bits = le ? static_cast<uint32_t>(p[0] | p[1] << 8 | p[2] << 16) | static_cast<uint32_t>(p[3]) << 24 : be32(p);
                float v;
                std::memcpy(&v, &bits, 4);
                out.setF32((static_cast<size_t>(h) - 1 - y) * row + i, v);
            }
        return true;
    }
    return fail(error, "Netpbm : sous-type inconnu.");
}

std::vector<uint8_t> encodePnm(const RasterImage& img, std::string& error)
{
    using L = RasterImage::Layout;
    std::string head;
    const std::string size = std::to_string(img.width) + " " + std::to_string(img.height);
    std::vector<uint8_t> out;
    if (img.sample == RasterImage::Sample::F32) {
        if (img.layout != L::Gray && img.layout != L::Rgb) return fail(error, "PFM : gris ou RVB seulement."), std::vector<uint8_t>();
        head = (img.layout == L::Gray ? "Pf\n" : "PF\n") + size + "\n-1.0\n";
        out.assign(head.begin(), head.end());
        const size_t row = static_cast<size_t>(img.width) * static_cast<size_t>(img.channels());
        for (size_t y = static_cast<size_t>(img.height); y-- > 0;)
            for (size_t i = 0; i < row; ++i) {
                const float v = img.f32(y * row + i);
                uint32_t bits;
                std::memcpy(&bits, &v, 4);
                for (int k = 0; k < 32; k += 8) out.push_back(static_cast<uint8_t>(bits >> k));
            }
        return out;
    }
    const std::string maxval = img.sample == RasterImage::Sample::U8 ? "255" : "65535";
    if (img.layout == L::Gray) head = "P5\n" + size + "\n" + maxval + "\n";
    else if (img.layout == L::Rgb) head = "P6\n" + size + "\n" + maxval + "\n";
    else {
        const char* t = img.layout == L::GrayA ? "GRAYSCALE_ALPHA" : img.layout == L::Rgba ? "RGB_ALPHA" : img.layout == L::Cmyk ? "CMYK" : "CMYK_ALPHA";
        head = "P7\nWIDTH " + std::to_string(img.width) + "\nHEIGHT " + std::to_string(img.height) + "\nDEPTH " + std::to_string(img.channels()) + "\nMAXVAL " + maxval +
               "\nTUPLTYPE " + t + "\nENDHDR\n";
    }
    out.assign(head.begin(), head.end());
    if (img.sample == RasterImage::Sample::U8) {
        out.insert(out.end(), img.data.begin(), img.data.end());
    } else {
        for (size_t i = 0, n = img.samples(); i < n; ++i) {
            const uint16_t v = img.u16(i);
            out.push_back(static_cast<uint8_t>(v >> 8));
            out.push_back(static_cast<uint8_t>(v));
        }
    }
    return out;
}

// ---------------------------------------------------------------- Amiga IFF/ILBM

bool decodeIff(const std::vector<uint8_t>& b, RasterImage& out, std::string& error)
{
    if (!looksLikeIff(b)) return fail(error, "IFF : ce n'est pas un fichier IFF/ILBM (pas de FORM … ILBM).");
    const bool chunky = std::memcmp(b.data() + 8, "PBM ", 4) == 0;
    const std::vector<IffChunk> chunks = iffChunks(b);
    const IffChunk* bmhd = iffFind(chunks, "BMHD");
    if (!bmhd) return fail(error, "IFF : pas de bloc BMHD.");
    if (bmhd->len < 20) return fail(error, "IFF : bloc BMHD trop court.");
    const uint8_t* d = bmhd->data;
    const size_t w = be16(d), h = be16(d + 2);
    const int planes = d[8], masking = d[9], compression = d[10];
    const size_t transparent = be16(d + 12);
    if (w == 0 || h == 0) return fail(error, "IFF : image vide.");
    if (!((planes >= 1 && planes <= 8) || planes == 24)) return fail(error, "IFF : " + std::to_string(planes) + " plans (1 à 8 avec une palette, ou 24) non pris en charge.");
    if (masking > 2) return fail(error, "IFF : masquage " + std::to_string(masking) + " non pris en charge.");
    if (planes == 24 && masking == 2) return fail(error, "IFF : une couleur transparente dans une image de 24 plans n'est pas prise en charge.");
    if (compression > 1) return fail(error, "IFF : compression " + std::to_string(compression) + " non prise en charge (seulement aucune et ByteRun1).");
    if (chunky && (planes != 8 || masking == 1)) return fail(error, "IFF : PBM demande des index de 8 bits sans plan de masque.");
    if (const IffChunk* camg = iffFind(chunks, "CAMG")) {
        if (camg->len < 4) return fail(error, "IFF : bloc CAMG trop court.");
        if (be32(camg->data) & (0x80 | 0x800)) return fail(error, "IFF : les modes EHB et HAM ne sont pas pris en charge.");
    }
    const RasterImage::Layout layout = masking == 0 ? RasterImage::Layout::Rgb : RasterImage::Layout::Rgba;
    if (!rasterSizeOk(static_cast<int64_t>(w), static_cast<int64_t>(h), RasterImage::channels(layout), error)) return false;
    const IffChunk* cmap = iffFind(chunks, "CMAP");
    if (cmap && cmap->len == 0) cmap = nullptr;
    const size_t colors = size_t(1) << std::min(planes, 24);
    const auto palette = [&](size_t i, uint8_t* c) {
        if (cmap) {
            if (i * 3 + 3 <= cmap->len) std::memcpy(c, cmap->data + i * 3, 3);
            else c[0] = c[1] = c[2] = 0; // entrées manquantes : noir
        } else {
            c[0] = c[1] = c[2] = static_cast<uint8_t>(i * 255 / std::max<size_t>(colors - 1, 1)); // sans palette : rampe de gris
        }
    };
    const IffChunk* body = iffFind(chunks, "BODY");
    if (!body) return fail(error, "IFF : pas de bloc BODY.");
    const size_t planeRow = chunky ? (w + 1) / 2 * 2 : (w + 15) / 16 * 2; // mots de 16 bits
    const size_t rowsPlanes = chunky ? 1 : static_cast<size_t>(planes) + (masking == 1 ? 1 : 0);
    const size_t totalRows = h * rowsPlanes, totalBytes = totalRows * planeRow;
    // Garde contre les bombes : ByteRun1 ne compresse jamais mieux que 128 pour 1
    if (totalBytes > (size_t(1) << 20) + body->len * (compression == 0 ? 1 : 128)) return fail(error, "IFF : données trop courtes pour l'image annoncée.");
    std::vector<uint8_t> stored(totalBytes);
    size_t cursor = 0;
    for (size_t r = 0; r < totalRows; ++r) {
        uint8_t* row = stored.data() + r * planeRow;
        if (compression == 0) {
            if (cursor > body->len || body->len - cursor < planeRow) return fail(error, "IFF : bloc BODY tronqué.");
            std::memcpy(row, body->data + cursor, planeRow);
            cursor += planeRow;
        } else {
            if (cursor > body->len) return fail(error, "IFF : bloc BODY tronqué.");
            const long used = unpackByteRun1(body->data + cursor, body->len - cursor, row, planeRow, error);
            if (used < 0) return false;
            cursor += static_cast<size_t>(used);
        }
    }
    const auto bit = [&](size_t base, size_t x) { return (stored[base + x / 8] & (0x80 >> (x % 8))) != 0; };
    if (!out.allocate(static_cast<int>(w), static_cast<int>(h), layout, RasterImage::Sample::U8)) return fail(error, "Image trop grande.");
    const size_t nc = static_cast<size_t>(out.channels()), np = static_cast<size_t>(planes);
    for (size_t y = 0; y < h; ++y)
        for (size_t x = 0; x < w; ++x) {
            size_t index = 0;
            if (chunky) index = stored[y * planeRow + x];
            else
                for (size_t p = 0; p < np; ++p)
                    if (bit((y * rowsPlanes + p) * planeRow, x)) index |= size_t(1) << p;
            uint8_t* o = &out.data[(y * w + x) * nc];
            if (planes == 24) {
                o[0] = static_cast<uint8_t>(index);
                o[1] = static_cast<uint8_t>(index >> 8);
                o[2] = static_cast<uint8_t>(index >> 16);
            } else {
                palette(index, o);
            }
            if (masking != 0) o[3] = (masking == 1 ? bit((y * rowsPlanes + np) * planeRow, x) : index != transparent) ? 255 : 0;
        }
    return true;
}

std::vector<uint8_t> encodeIff(const RasterImage& img, std::string& error)
{
    if (img.layout != RasterImage::Layout::Rgb && img.layout != RasterImage::Layout::Rgba) return fail(error, "IFF : RVB ou RVBA seulement."), std::vector<uint8_t>();
    if (img.sample != RasterImage::Sample::U8) return fail(error, "IFF : 8 bits par couche seulement."), std::vector<uint8_t>();
    if (img.width > 65535 || img.height > 65535) return fail(error, "IFF : 65535 × 65535 pixels au plus."), std::vector<uint8_t>();
    const bool masked = img.layout == RasterImage::Layout::Rgba;
    const size_t w = static_cast<size_t>(img.width), ch = static_cast<size_t>(img.channels()), planes = 24 + (masked ? 1 : 0);
    std::vector<uint8_t> planeRow((w + 15) / 16 * 2), body;
    for (size_t y = 0; y < static_cast<size_t>(img.height); ++y) {
        const uint8_t* px = &img.data[y * w * ch];
        for (size_t plane = 0; plane < planes; ++plane) {
            std::fill(planeRow.begin(), planeRow.end(), uint8_t(0));
            for (size_t x = 0; x < w; ++x) {
                const uint8_t* p = px + x * ch;
                if (plane == 24 ? p[3] >= 128 : ((p[plane / 8] >> (plane % 8)) & 1) != 0) planeRow[x / 8] |= static_cast<uint8_t>(0x80 >> (x % 8));
            }
            packByteRun1(planeRow.data(), planeRow.size(), body);
        }
    }
    const auto u16 = [](std::vector<uint8_t>& v, int x) {
        v.push_back(static_cast<uint8_t>(x >> 8));
        v.push_back(static_cast<uint8_t>(x));
    };
    std::vector<uint8_t> bmhd;
    u16(bmhd, img.width);
    u16(bmhd, img.height);
    bmhd.insert(bmhd.end(), {0, 0, 0, 0});               // origine x et y
    bmhd.push_back(24);                                  // plans
    bmhd.push_back(masked ? 1 : 0);                      // masquage : un plan de masque suit les plans de couleur
    bmhd.push_back(1);                                   // ByteRun1
    bmhd.push_back(0);                                   // bourrage
    bmhd.insert(bmhd.end(), {0, 0, 1, 1});               // couleur transparente (inutile), pixels carrés
    u16(bmhd, img.width);                                // taille de la page
    u16(bmhd, img.height);
    std::vector<uint8_t> out{'F', 'O', 'R', 'M', 0, 0, 0, 0, 'I', 'L', 'B', 'M'};
    iffChunk(out, "BMHD", bmhd);
    iffChunk(out, "BODY", body);
    if (out.size() - 8 > 0xffffffffull) return fail(error, "IFF : image trop grande pour un fichier IFF (4 Gio)."), std::vector<uint8_t>();
    const auto n = static_cast<uint32_t>(out.size() - 8);
    for (int k = 0; k < 4; ++k) out[4 + static_cast<size_t>(k)] = static_cast<uint8_t>(n >> (24 - 8 * k));
    return out;
}

// ---------------------------------------------------------------- images à plat

namespace {

bool decodeAny(RasterFormat f, const std::vector<uint8_t>& file, RasterImage& out, std::string& error)
{
    switch (f) {
    case RasterFormat::Targa: return decodeTga(file, out, error);
    case RasterFormat::Dds: return decodeDds(file, out, error);
    case RasterFormat::Qoi: return decodeQoi(file, out, error);
    case RasterFormat::Fits: return decodeFits(file, out, error);
    case RasterFormat::Dicom: return decodeDicom(file, out, error);
    case RasterFormat::Dpx: return decodeDpx(file, out, error);
    case RasterFormat::Cineon: return decodeCineon(file, out, error);
    case RasterFormat::Iff: return decodeIff(file, out, error);
    case RasterFormat::Pcx: return decodePcx(file, out, error);
    case RasterFormat::Netpbm: return decodePnm(file, out, error);
    case RasterFormat::None: break;
    }
    return fail(error, "Format de fichier inconnu.");
}

float rasterValue(const RasterImage& r, size_t i)
{
    switch (r.sample) {
    case RasterImage::Sample::U8: return r.data[i] / 255.f;
    case RasterImage::Sample::U16: return r.u16(i) / 65535.f;
    case RasterImage::Sample::F32: return r.f32(i);
    }
    return 0;
}

void setRasterValue(RasterImage& r, size_t i, float v)
{
    switch (r.sample) {
    case RasterImage::Sample::U8: r.data[i] = static_cast<uint8_t>(std::lround(std::clamp(v, 0.f, 1.f) * 255.f)); break;
    case RasterImage::Sample::U16: r.setU16(i, static_cast<uint16_t>(std::lround(std::clamp(v, 0.f, 1.f) * 65535.f))); break;
    case RasterImage::Sample::F32: r.setF32(i, v); break;
    }
}
} // namespace

bool decodeRasterFile(RasterFormat format, const std::vector<uint8_t>& file, FlatImage& out, std::string& error)
{
    RasterImage r;
    if (!decodeAny(format, file, r, error) || !rasterToFlat(format, r, out, error)) return false;
    // Un PBM, en texte ou binaire, a des pixels de 1 bit : il s'ouvre en mode Bitmap, comme un TIFF de 1 bit (PhotoCraft #31000)
    if (format == RasterFormat::Netpbm && file.size() > 1 && (file[1] == '1' || file[1] == '4')) out.format.mode = ColorMode::Bitmap;
    return true;
}

bool rasterToFlat(RasterFormat format, RasterImage& r, FlatImage& out, std::string& error)
{
    using L = RasterImage::Layout;
    const int colors = r.layout == L::Gray || r.layout == L::GrayA ? 1 : r.layout == L::Cmyk || r.layout == L::CmykA ? 4 : 3;
    const ColorMode mode = colors == 1 ? ColorMode::Grayscale : colors == 4 ? ColorMode::Cmyk : ColorMode::Rgb;
    const SampleType s = r.sample == RasterImage::Sample::U8 ? SampleType::U8 : r.sample == RasterImage::Sample::U16 ? SampleType::U16 : SampleType::F32;
    if (!out.allocate(r.width, r.height, {mode, s})) return fail(error, "Image trop grande.");
    // Un Targa RVBA s'ouvre comme Photoshop l'ouvre : un arrière-plan opaque aux couleurs gardées et la couche « Alpha 1 »
    const bool tgaAlpha = format == RasterFormat::Targa && r.layout == L::Rgba;
    out.alpha = r.hasAlpha() && !tgaAlpha;
    if (tgaAlpha) out.extras.push_back({{}, std::vector<float>(out.pixels())});
    const size_t n = out.pixels(), in = static_cast<size_t>(r.channels());
    const int bytes = sampleBytes(s);
    for (size_t i = 0; i < n; ++i) {
        uint8_t* o = out.at(i);
        const size_t at = i * in;
        if (r.sample == RasterImage::Sample::F32 || !r.hasAlpha() || tgaAlpha) {
            for (int c = 0; c < colors; ++c) writeSample(o, s, c, rasterValue(r, at + static_cast<size_t>(c)));
            writeSample(o, s, colors, r.hasAlpha() && !tgaAlpha ? rasterValue(r, at + static_cast<size_t>(colors)) : 1.f);
            if (tgaAlpha) out.extras.front().a[i] = rasterValue(r, at + 3);
        } else {
            std::memcpy(o, &r.data[at * static_cast<size_t>(bytes)], in * static_cast<size_t>(bytes)); // mêmes octets : couleurs puis alpha
        }
    }
    out.dpi = r.dpi;
    out.textMetadata = std::move(r.textMetadata);
    out.warnings = std::move(r.warnings);
    return true;
}

std::vector<uint8_t> encodeRasterFile(RasterFormat format, const FlatImage& image, std::string& error, std::vector<std::string>* warnings,
                                      const RasterWriteOptions& options)
{
    using L = RasterImage::Layout;
    using S = RasterImage::Sample;
    const auto warn = [&](const std::string& w) {
        if (warnings) warnings->push_back(w);
    };
    const int colors = image.format.colors();
    const bool gray = colors == 1, cmyk = image.format.mode == ColorMode::Cmyk;
    if (!gray && colors != 3 && !(cmyk && format == RasterFormat::Netpbm)) return fail(error, "Ce mode colorimétrique ne peut pas être enregistré dans ce format."), std::vector<uint8_t>();
    // Ce que chaque format garde (craft format_caps, fidelity::plan)
    bool alpha = image.alpha, matte = false, toRgb = false;
    S sample = image.format.sample == SampleType::U8 ? S::U8 : image.format.sample == SampleType::U16 ? S::U16 : S::F32;
    const FlatImage::Extra* channel = nullptr; // couche alpha qui devient l'alpha du fichier (Targa, DDS)
    switch (format) {
    case RasterFormat::Targa:
    case RasterFormat::Dds:
        sample = S::U8;
        if (format == RasterFormat::Dds && (options.dds.compression == DdsCompression::Bc4 || options.dds.compression == DdsCompression::Bc5)) {
            if (alpha || !image.extras.empty())
                warn(translate("core", "Les formats DDS BC4 et BC5 ne conservent ni la transparence ni les couches alpha."));
            alpha = false;
            break;
        }
        if (format == RasterFormat::Targa && gray && options.tgaBits != 0)
            warn("Un Targa de " + std::to_string(options.tgaBits) + " bits s'applique aux images RVB ; l'image en gris est écrite telle quelle.");
        if (format == RasterFormat::Targa && !gray && (options.tgaBits == 16 || options.tgaBits == 24)) {
            // 16 ou 24 bits : les couleurs seules, posées sur du blanc sous la transparence.
            const std::string bits = std::to_string(options.tgaBits);
            if (!image.extras.empty()) {
                std::string names;
                for (size_t k = 0; k < image.extras.size(); ++k)
                    names += (k ? ", « " : "« ") + (image.extras[k].name.empty() ? "Alpha " + std::to_string(k + 1) : image.extras[k].name) + " »";
                warn("Un Targa " + bits + " bits n'a pas d'alpha ; non enregistrée(s) : " + names + ".");
            }
            if (alpha) {
                warn("Transparence posée sur du blanc : un Targa " + bits + " bits n'a pas d'alpha.");
                matte = true;
            }
            alpha = false;
            break;
        }
        if (format == RasterFormat::Dds && options.ddsAlpha >= 0) {
            if (options.ddsAlpha == 0) break;
            const size_t index = static_cast<size_t>(options.ddsAlpha - 1);
            if (index >= image.extras.size()) {
                error = translate("core", "La couche alpha choisie pour la texture DDS est introuvable.");
                return {};
            }
            channel = &image.extras[index];
        } else if (!gray && image.extras.size() == 1) {
            channel = &image.extras.front();
        }
        if (channel) {
            if (channel->a.size() != image.pixels()) {
                error = translate("core", "La couche alpha n’a pas les dimensions de l’image.");
                return {};
            }
            if (alpha) {
                warn(format == RasterFormat::Targa ? "Transparence posée sur du blanc : la couche alpha est l'alpha du Targa." :
                                                    translate("core", "La couche alpha choisie remplace la transparence de l’image, posée sur du blanc."));
                matte = true;
            }
        } else if (image.extras.size() > 1) {
            warn(format == RasterFormat::Targa ? "Un Targa garde une seule couche alpha ; avec plusieurs, aucune n'est écrite (comme dans Photoshop)." : "Une texture DDS garde une seule couche alpha ; avec plusieurs, aucune n'est écrite.");
        } else if (gray && image.extras.size() == 1 && format == RasterFormat::Dds) {
            warn("Un DDS en gris garde la transparence des calques ; la couche alpha n'est pas enregistrée.");
        }
        if (channel) alpha = true;
        // Targa 32 bits par défaut dès qu'il y a une couche alpha ou de la transparence, sinon 24 ; 32 bits demandés :
        // un alpha opaque sans l'une ni l'autre
        if (format == RasterFormat::Targa && !gray && (!image.extras.empty() || options.tgaBits == 32)) alpha = true;
        break;
    case RasterFormat::Fits:
    case RasterFormat::Cineon:
        if (alpha) {
            matte = true;
            warn(std::string("Transparence posée sur du blanc : le format ") + rasterFormatName(format) + " n'a pas d'alpha.");
        }
        alpha = false;
        if (format == RasterFormat::Cineon) sample = S::U16;
        break;
    case RasterFormat::Dpx:
        if (sample == S::F32) sample = S::U16;
        if (gray) alpha = false; // pas de descripteur gris + alpha : l'alpha est laissé
        break;
    case RasterFormat::Iff:
        sample = S::U8;
        toRgb = gray;
        break;
    case RasterFormat::Netpbm:
        if (sample == S::F32) alpha = false; // PFM : gris ou RVB
        break;
    default: return fail(error, std::string(rasterFormatName(format)) + " : ce format n'est que lu."), std::vector<uint8_t>();
    }
    RasterImage r;
    const int outColors = toRgb ? 3 : colors;
    const L layout = outColors == 1 ? (alpha ? L::GrayA : L::Gray) : outColors == 4 ? (alpha ? L::CmykA : L::Cmyk) : alpha ? L::Rgba : L::Rgb;
    if (!r.allocate(image.width, image.height, layout, sample)) return fail(error, "Image trop grande."), std::vector<uint8_t>();
    if (format == RasterFormat::Fits || format == RasterFormat::Dpx) r.textMetadata = image.textMetadata;
    const size_t n = image.pixels(), nc = static_cast<size_t>(r.channels());
    for (size_t i = 0; i < n; ++i) {
        const uint8_t* p = image.at(i);
        const float a = std::clamp(readSample(p, image.format.sample, colors), 0.f, 1.f);
        for (int c = 0; c < outColors; ++c) {
            float v = readSample(p, image.format.sample, toRgb ? 0 : c);
            if (matte) v = v * a + (cmyk ? 0.f : 1.f) * (1 - a); // posée sur du blanc
            setRasterValue(r, i * nc + static_cast<size_t>(c), v);
        }
        if (alpha) setRasterValue(r, i * nc + static_cast<size_t>(outColors), channel ? channel->a[i] : image.alpha ? a : 1.f);
    }
    // Moins de bits que l'image n'en a : dit, sauf quand chaque valeur est déjà un code de cette profondeur (PhotoCraft #8793)
    if (const int bits = format == RasterFormat::Cineon ? 10 : format == RasterFormat::Dpx && (options.dpxBits == 10 || options.dpxBits == 12) ? options.dpxBits : 0;
        bits && image.format.sample != SampleType::U8 && (image.format.sample != SampleType::U16 || !keepsCodes(r, bits))) {
        std::string w = translate("core", "Les %1 bits par couche de l'image seront réduits à %2.");
        for (const auto& [mark, n] : {std::pair("%1", image.format.sample == SampleType::U16 ? 16 : 32), std::pair("%2", bits)}) w.replace(w.find(mark), 2, std::to_string(n));
        warn(w);
    }
    switch (format) {
    case RasterFormat::Targa: return encodeTga(r, error, options.tgaRle, options.tgaBits == 16 && !gray);
    case RasterFormat::Dds: return encodeDds(r, options.dds, error);
    case RasterFormat::Fits: return encodeFits(r, error);
    case RasterFormat::Cineon: return encodeCineon(r, error);
    case RasterFormat::Dpx: return encodeDpx(r, options.dpxBits, error);
    case RasterFormat::Iff: return encodeIff(r, error);
    case RasterFormat::Netpbm: return encodePnm(r, error);
    default: break;
    }
    return {};
}

} // namespace img

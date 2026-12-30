// Le JPEG que l'appareil a mis dans un fichier RAW, ouvert à la place des données du capteur quand elles ne sont pas lisibles
// (PhotoCraft, import_raw_with et preview_image). Le plus grand de ceux de LibRaw et des répertoires du fichier.
#include "exif.h"
#include "color.h"
#include "jpegpixels.h"
#include "jxlfile.h"
#include "rawfile.h"

#include <libraw/libraw.h>

#include <array>
#include <climits>
#include <cmath>
#include <cstring>
#include <set>

namespace img
{
namespace
{
using Bytes = std::span<const uint8_t>;

// La taille d'un JPEG lue dans son en-tête ; 0 pour un JPEG sans perte, qui serait l'image du capteur
uint64_t jpegArea(Bytes b)
{
    if (b.size() < 4 || b[0] != 0xFF || b[1] != 0xD8) return 0;
    for (size_t at = 2; at + 9 < b.size();) {
        if (b[at] != 0xFF) return 0;
        const uint8_t marker = b[at + 1];
        if (marker == 0xFF) {
            ++at;
            continue;
        }
        if (marker >= 0xC0 && marker <= 0xC2) return (uint64_t(b[at + 5]) << 8 | b[at + 6]) * (uint64_t(b[at + 7]) << 8 | b[at + 8]);
        if (marker == 0xDA || (marker >= 0xC3 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC)) return 0;
        at += 2 + (size_t(b[at + 2]) << 8 | b[at + 3]);
    }
    return 0;
}

struct Candidate {
    Bytes bytes;
    uint64_t area = 0;
    int space = 0; // PreviewColorSpace d'un DNG : 2 sRVB, 3 Adobe RVB, 4 ProPhoto
};

// Les répertoires d'un fichier de forme TIFF
struct Directories {
    Bytes b;
    bool be = false, dng = false, adobe = false;
    Candidate jpeg, jxl;
    std::set<size_t> seen;
    // Les listes de corrections du plus grand répertoire de capteur (CFA ou LinearRaw)
    std::array<Bytes, 3> opcodes{};
    uint64_t sensor = 0;

    uint32_t u16(size_t at) const { return at + 2 > b.size() ? 0 : uint32_t(b[at + !be]) << 8 | b[at + be]; }
    uint32_t u32(size_t at) const { return be ? u16(at) << 16 | u16(at + 2) : u16(at + 2) << 16 | u16(at); }

    explicit Directories(Bytes bytes) : b(bytes)
    {
        if (b.size() < 16) return;
        be = b[0] == 'M';
        if (std::memcmp(b.data(), "FUJIFILMCCD-RAW", 15) == 0 && b.size() >= 100) { // RAF : sa place est dans l'en-tête
            be = true;
            offer(jpeg, u32(84), u32(88), 0);
            return;
        }
        if ((b[0] == 'I' && b[1] == 'I') || (be && b[1] == 'M')) walk(u32(4), 0);
    }
    void offer(Candidate& to, size_t at, size_t size, int space)
    {
        if (at >= b.size() || size > b.size() - at) return;
        const Bytes one = b.subspan(at, size);
        if (const uint64_t area = jpegArea(one); area > to.area) to = {one, area, space};
    }
    void walk(size_t at, int depth)
    {
        for (; at >= 8 && at + 2 <= b.size() && seen.size() < 64 && seen.insert(at).second;) {
            const size_t count = std::min<size_t>(u16(at), (b.size() - at - 2) / 12);
            uint32_t w = 0, h = 0, compression = 0, strip = 0, stripSize = 0, strips = 0, jpegAt = 0, jpegSize = 0, exif = 0, space = 0, photometric = 0;
            std::array<Bytes, 3> lists{};
            std::vector<size_t> inner;
            for (size_t i = 0; i < count; ++i) {
                const size_t e = at + 2 + i * 12;
                const uint32_t type = u16(e + 2), n = u32(e + 4), value = type == 3 ? u16(e + 8) : u32(e + 8);
                switch (u16(e)) {
                case 256: w = value; break;
                case 257: h = value; break;
                case 259: compression = value; break;
                case 262: photometric = value; break;
                case 273: case 324: strip = value, strips = n; break;
                case 279: case 325: stripSize = value; break;
                case 330:
                    if (n == 1) inner.push_back(value);
                    else for (uint32_t k = 0; k < std::min(n, 16u); ++k) inner.push_back(u32(size_t(value) + 4 * k));
                    break;
                case 513: jpegAt = value; break;
                case 514: jpegSize = value; break;
                case 0x2E: offer(jpeg, value, n, 0); break; // JpgFromRaw d'un RW2
                case 34665: exif = value; break;
                case 50706: dng = dng || depth == 0; break;
                case 50970: space = value; break;
                case 51008: case 51009: case 51022: // OpcodeList1 à 3
                    if (n > 4 && value < b.size() && n <= b.size() - value) lists[u16(e) == 51022 ? 2 : u16(e) - 51008] = b.subspan(value, n);
                    break;
                default: break;
                }
            }
            if (const uint64_t area = uint64_t(w) * h; (photometric == 32803 || photometric == 34892) && area > sensor) sensor = area, opcodes = lists;
            if (jpegAt) offer(jpeg, jpegAt, jpegSize, int(space));
            if (strips == 1 && (compression == 6 || compression == 7)) offer(jpeg, strip, stripSize, int(space));
            if (strips == 1 && compression == 52546 && strip < b.size() && stripSize <= b.size() - strip)
                if (const uint64_t area = uint64_t(w) * h; area > jxl.area) jxl = {b.subspan(strip, stripSize), area, int(space)};
            if (exif && depth == 0) adobe = adobe || saysAdobe(exif);
            if (depth < 3)
                for (const size_t one : inner) walk(one, depth + 1);
            at = u32(at + 2 + count * 12);
        }
    }
    // Un boîtier en Adobe RVB n'écrit pas de profil dans son JPEG : ColorSpace non calibré, et InteropIndex « R03 »
    bool saysAdobe(size_t at) const
    {
        const auto find = [&](size_t dir, uint32_t tag) -> size_t {
            if (dir + 2 > b.size()) return 0;
            for (size_t i = 0, n = std::min<size_t>(u16(dir), (b.size() - dir - 2) / 12); i < n; ++i)
                if (u16(dir + 2 + i * 12) == tag) return dir + 2 + i * 12;
            return 0;
        };
        const size_t color = find(at, 0xA001), interop = find(at, 0xA005);
        if (!color || u16(color + 8) != 0xFFFF || !interop) return false;
        const size_t index = find(u32(interop + 8), 1);
        return index && std::memcmp(b.data() + index + 8, "R03", 3) == 0;
    }
};

const char* builtinOf(int space, bool adobe)
{
    return space == 4 ? "prophoto-compat" : space == 3 || (!space && adobe) ? "adobe-rgb-compat" : nullptr;
}
} // namespace

bool rawIsDng(Bytes bytes) { return Directories(bytes).dng; }

std::array<Bytes, 3> dngOpcodeLists(Bytes bytes) { return Directories(bytes).opcodes; }

bool rawPreview(Bytes bytes, FlatImage& out, bool* jpegXl)
{
    Directories dirs(bytes);
    // LibRaw connaît aussi la place du JPEG dans les autres conteneurs (CR3, X3F, MRW…)
    auto decoder = std::make_unique<LibRaw>();
    int flip = 0;
    if (bytes.size() >= 16 && decoder->open_buffer(const_cast<uint8_t*>(bytes.data()), bytes.size()) == LIBRAW_SUCCESS) {
        flip = decoder->imgdata.sizes.flip;
        dirs.adobe = dirs.adobe || decoder->imgdata.color.ExifColorSpace == LIBRAW_COLORSPACE_AdobeRGB;
        const auto& thumb = decoder->imgdata.thumbnail;
        if (decoder->unpack_thumb() == LIBRAW_SUCCESS && thumb.tformat == LIBRAW_THUMBNAIL_JPEG && thumb.thumb) {
            const Bytes one(reinterpret_cast<const uint8_t*>(thumb.thumb), size_t(thumb.tlength));
            if (const uint64_t area = jpegArea(one); area > dirs.jpeg.area) dirs.jpeg = {one, area, 0};
        }
    }
    int turn = readCameraInfo(bytes.data(), bytes.size()).orientation;
    if (turn <= 1) turn = flip == 5 ? 8 : flip == 3 || flip == 6 ? flip : 1;

    FlatImage image;
    std::string why;
    const bool xl = dirs.jxl.area > dirs.jpeg.area && decodeJxl(dirs.jxl.bytes, image, why);
    if (xl) {
        // L'espace que le DNG annonce ; sRVB s'il n'en dit rien
        const char* space = builtinOf(dirs.jxl.space, false);
        image.icc = space ? IccProfile::builtin(space)->bytes() : std::vector<uint8_t>{};
    } else {
        SmallJpeg jpeg;
        if (!dirs.jpeg.area || !decodeSmallJpeg(dirs.jpeg.bytes, INT_MAX / 2, jpeg, true)) return false;
        image = {};
        if (!image.allocate(jpeg.width, jpeg.height, {jpeg.grey ? ColorMode::Grayscale : ColorMode::Rgb, SampleType::U8})) return false;
        const size_t colors = jpeg.grey ? 1 : 3;
        for (size_t i = 0; i < image.pixels(); ++i) {
            std::memcpy(image.at(i), jpeg.rgb.data() + i * 3, colors);
            image.at(i)[colors] = 255;
        }
        image.icc = std::move(jpeg.icc);
        if (const char* space = image.icc.empty() && !jpeg.grey ? builtinOf(dirs.jpeg.space, dirs.adobe) : nullptr) image.icc = IccProfile::builtin(space)->bytes();
        // Son orientation à lui passe avant celle du RAW
        const MetadataBlocks own = metadataBlocks(dirs.jpeg.bytes);
        if (const int o = own.exif.empty() ? 1 : readCameraInfo(own.exif.data(), own.exif.size()).orientation; o > 1) turn = o;
    }
    if (turn > 1) image.turnUpright(turn);
    out = std::move(image);
    if (jpegXl) *jpegXl = xl;
    return true;
}
} // namespace img

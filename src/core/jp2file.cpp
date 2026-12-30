#include "jp2file.h"
#include "memory.h"
#include "parallel.h"
#include "rastercodecs.h"
#include "tilescratch.h"
#include "translate.h"

#include <openjpeg.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <functional>
#include <memory>
#include <numeric>
#include <optional>

namespace img {
namespace {

constexpr uint64_t kMaxPixels = 256u * 1024 * 1024;
constexpr size_t kMaxProfile = 16u * 1024 * 1024;
constexpr uint8_t kSignature[] = {0, 0, 0, 12, 'j', 'P', ' ', ' ', 13, 10, 135, 10};
using Codec = std::unique_ptr<opj_codec_t, decltype(&opj_destroy_codec)>;
using Image = std::unique_ptr<opj_image_t, decltype(&opj_image_destroy)>;
using Stream = std::unique_ptr<opj_stream_t, decltype(&opj_stream_destroy)>;

// OpenJPEG lit et écrit par blocs et peut revenir en arrière pour compléter des longueurs.
struct Memory {
    std::span<const uint8_t> input;
    std::vector<uint8_t> output;
    size_t pos = 0;

    static OPJ_SIZE_T read(void* dst, OPJ_SIZE_T size, void* context)
    {
        auto& m = *static_cast<Memory*>(context);
        const size_t n = std::min<size_t>(size, m.input.size() - m.pos);
        if (!n) return OPJ_SIZE_T(-1);
        std::memcpy(dst, m.input.data() + m.pos, n);
        m.pos += n;
        return n;
    }

    static OPJ_SIZE_T write(void* src, OPJ_SIZE_T size, void* context)
    {
        auto& m = *static_cast<Memory*>(context);
        if (size > m.output.max_size() - m.pos) return OPJ_SIZE_T(-1);
        try {
            if (m.pos + size > m.output.size()) m.output.resize(m.pos + size);
        } catch (const std::bad_alloc&) {
            return OPJ_SIZE_T(-1);
        }
        std::memcpy(m.output.data() + m.pos, src, size);
        m.pos += size;
        return size;
    }

    static OPJ_BOOL seek(OPJ_OFF_T offset, void* context)
    {
        auto& m = *static_cast<Memory*>(context);
        if (offset < 0 || uint64_t(offset) > (m.input.empty() ? m.output.max_size() : m.input.size())) return OPJ_FALSE;
        m.pos = size_t(offset);
        return OPJ_TRUE;
    }

    static OPJ_OFF_T skip(OPJ_OFF_T delta, void* context)
    {
        const auto pos = OPJ_OFF_T(static_cast<Memory*>(context)->pos);
        if (delta < -pos || delta > INT64_MAX - pos) return -1;
        return seek(pos + delta, context) ? delta : -1;
    }

    Stream stream()
    {
        Stream s(opj_stream_default_create(!input.empty()), opj_stream_destroy);
        if (!s) return s;
        opj_stream_set_user_data(s.get(), this, nullptr);
        opj_stream_set_skip_function(s.get(), skip);
        opj_stream_set_seek_function(s.get(), seek);
        if (input.empty()) opj_stream_set_write_function(s.get(), write);
        else {
            opj_stream_set_read_function(s.get(), read);
            opj_stream_set_user_data_length(s.get(), input.size());
        }
        return s;
    }
};

bool validSize(uint32_t w, uint32_t h)
{
    return w && h && w <= 300000 && h <= 300000 && uint64_t(w) * h <= kMaxPixels;
}

bool validComponents(const opj_image_t& image)
{
    if (!image.comps || image.numcomps < 1 || image.numcomps > 5) return false;
    for (uint32_t i = 0; i < image.numcomps; ++i) {
        const auto& c = image.comps[i];
        if (!c.dx || !c.dy || !c.prec || c.prec > 16 || !validSize(c.w, c.h) || c.w > image.x1 - image.x0 || c.h > image.y1 - image.y0) return false;
    }
    return true;
}

float channel(const opj_image_comp_t& c, uint32_t x, uint32_t y)
{
    // Origine de la grille de référence, puis coordonnées propres à la composante sous-échantillonnée.
    const uint32_t u = std::min(c.w - 1, uint32_t(std::max<int64_t>(0, int64_t(x / c.dx) - c.x0)));
    const uint32_t v = std::min(c.h - 1, uint32_t(std::max<int64_t>(0, int64_t(y / c.dy) - c.y0)));
    const int value = c.data[size_t(v) * c.w + u];
    const int bias = c.sgnd ? 1 << (c.prec - 1) : 0;
    return std::clamp((float(value) + bias) / ((1 << c.prec) - 1), 0.f, 1.f);
}

// Le flux J2K est identique avec ou sans profil. Construire l'en-tête JP2 ici permet aussi
// d'incorporer les profils ICC sur les versions d'OpenJPEG qui ne les écrivent pas.
std::vector<uint8_t> container(const FlatImage& f, std::span<const uint8_t> stream)
{
    const int colors = f.format.colors(), channels = colors + f.alpha;
    const uint32_t colr = f.icc.empty() ? 15 : uint32_t(11 + f.icc.size());
    const uint32_t cdef = f.alpha ? 10 + 6 * channels : 0;
    std::vector<uint8_t> bytes;
    bytes.reserve(94 + colr + cdef + f.exif.size() + 24 + f.xmp.size() + stream.size());
    auto u16 = [&](uint32_t x) { bytes.push_back(uint8_t(x >> 8)); bytes.push_back(uint8_t(x)); };
    auto u32 = [&](uint32_t x) { u16(x >> 16); u16(x); };
    auto tag = [&](const char* s) { bytes.insert(bytes.end(), s, s + 4); };
    bytes.insert(bytes.end(), std::begin(kSignature), std::end(kSignature));
    u32(20); tag("ftyp"); tag("jp2 "); u32(0); tag("jp2 ");
    u32(8 + 22 + colr + cdef); tag("jp2h");
    u32(22); tag("ihdr"); u32(f.height); u32(f.width); u16(channels);
    bytes.insert(bytes.end(), {uint8_t(f.format.sample == SampleType::U16 ? 15 : 7), 7, 0, 0});
    u32(colr); tag("colr"); bytes.push_back(f.icc.empty() ? 1 : 2); u16(0);
    if (f.icc.empty()) u32(colors == 1 ? 17 : 16);
    else bytes.insert(bytes.end(), f.icc.begin(), f.icc.end());
    if (f.alpha) {
        u32(cdef); tag("cdef"); u16(channels);
        for (int c = 0; c < colors; ++c) { u16(c); u16(0); u16(c + 1); }
        u16(colors); u16(1); u16(0); // opacité droite pour toutes les composantes
    }
    if (!f.exif.empty()) { // la boîte uuid qu'écrivent les autres logiciels pour l'EXIF
        static constexpr char kExif[] = "JpgTiffExif->JP2";
        u32(uint32_t(24 + f.exif.size())); tag("uuid");
        bytes.insert(bytes.end(), kExif, kExif + 16);
        bytes.insert(bytes.end(), f.exif.begin(), f.exif.end());
    }
    if (!f.xmp.empty()) { // celle du paquet XMP, sous l'identifiant de la norme
        static constexpr uint8_t kXmp[] = {0xBE, 0x7A, 0xCF, 0xCB, 0x97, 0xA9, 0x42, 0xE8, 0x9C, 0x71, 0x99, 0x94, 0x91, 0xE3, 0xAF, 0xAC};
        u32(uint32_t(24 + f.xmp.size())); tag("uuid");
        bytes.insert(bytes.end(), std::begin(kXmp), std::end(kXmp));
        bytes.insert(bytes.end(), f.xmp.begin(), f.xmp.end());
    }
    u32(0); tag("jp2c"); // dernière boîte, jusqu'à la fin du fichier
    bytes.insert(bytes.end(), stream.begin(), stream.end());
    return bytes;
}

bool matchesDicom(const opj_image_t& image, const DicomJ2k& format)
{
    if (format.width != image.x1 - image.x0 || format.height != image.y1 - image.y0 ||
        image.numcomps != format.channels || (format.channels != 1 && format.channels != 3) ||
        (format.bits != 8 && format.bits != 16) || format.stored > format.bits) return false;
    for (uint32_t i = 0; i < image.numcomps; ++i) {
        const auto& c = image.comps[i];
        if (c.w != format.width || c.h != format.height || c.prec != format.stored ||
            bool(c.sgnd) != format.isSigned || c.alpha) return false;
    }
    return true;
}

struct Jp2Head {
    uint32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    uint32_t tileTop = 0, tileHeight = 0, tilesDown = 1;
    uint32_t components = 1;
    uint32_t dy = 1; // rangées de l'image pour des rangées entières de chaque composante
};

// part : les rangées à décoder seules, d'après l'en-tête
bool readJp2Image(std::span<const uint8_t> data, Image& image, std::string& error, const DicomJ2k* dicom = nullptr,
                  const std::function<std::pair<uint32_t, uint32_t>(const Jp2Head&)>& part = {})
{
    const auto bad = [&] {
        error = translate("core", "Image JPEG 2000 illisible ou incomplète.");
        return false;
    };
    if (!isJp2(data) || (dicom && data[0] != 0xff)) return bad();
    const bool bare = data[0] == 0xff;
    Memory mem;
    mem.input = data;
    auto stream = mem.stream();
    Codec codec(opj_create_decompress(bare ? OPJ_CODEC_J2K : OPJ_CODEC_JP2), opj_destroy_codec);
    opj_dparameters_t parameters;
    opj_set_default_decoder_parameters(&parameters);
    if (!codec || !stream || !opj_setup_decoder(codec.get(), &parameters)) return bad();
    opj_codec_set_threads(codec.get(), std::clamp(opj_get_num_cpus(), 1, 8));
    opj_image_t* raw = nullptr;
    const bool header = opj_read_header(stream.get(), codec.get(), &raw);
    image.reset(raw);
    if (!header || !image) return bad();
    const uint32_t width = image->x1 - image->x0, height = image->y1 - image->y0;
    if (image->x1 <= image->x0 || image->y1 <= image->y0 || !validSize(width, height) || !validComponents(*image)) {
        error = translate("core", "Dimensions, couches ou profondeur JPEG 2000 non prises en charge.");
        return false;
    }
    if (dicom && !matchesDicom(*image, *dicom)) return bad();
    if (part) {
        Jp2Head h{image->x0, image->y0, image->x1, image->y1};
        if (opj_codestream_info_v2_t* info = opj_get_cstr_info(codec.get())) {
            h.tileTop = info->ty0, h.tileHeight = std::max(1u, info->tdy), h.tilesDown = info->th;
            opj_destroy_cstr_info(&info);
        }
        h.components = image->numcomps;
        for (uint32_t i = 0; i < image->numcomps; ++i) h.dy = std::lcm(h.dy, std::min(image->comps[i].dy, 256u));
        const auto [top, bottom] = part(h);
        if ((top != h.y0 || bottom != h.y1) &&
            !opj_set_decode_area(codec.get(), image.get(), OPJ_INT32(h.x0), OPJ_INT32(top), OPJ_INT32(h.x1), OPJ_INT32(bottom))) return bad();
    }
    if (!opj_decode(codec.get(), stream.get(), image.get()) || !opj_end_decompress(codec.get(), stream.get()) || !validComponents(*image)) return bad();
    if (dicom && !matchesDicom(*image, *dicom)) return bad();
    for (uint32_t i = 0; i < image->numcomps; ++i)
        if (!image->comps[i].data) return bad();
    return true;
}

} // namespace

bool isJp2(std::span<const uint8_t> data)
{
    return (data.size() >= sizeof(kSignature) && !std::memcmp(data.data(), kSignature, sizeof(kSignature))) ||
           (data.size() >= 4 && !std::memcmp(data.data(), "\xff\x4f\xff\x51", 4));
}

bool decodeDicomJ2k(std::span<const uint8_t> data, const DicomJ2k& format, RasterImage& out, std::string& error)
{
    Image image(nullptr, opj_image_destroy);
    if (!readJp2Image(data, image, error, &format)) return false;
    const auto layout = format.channels == 1 ? RasterImage::Layout::Gray : RasterImage::Layout::Rgb;
    const auto sample = format.bits == 8 ? RasterImage::Sample::U8 : RasterImage::Sample::U16;
    if (!out.allocate(int(format.width), int(format.height), layout, sample)) {
        error = translate("core", "Image trop grande.");
        return false;
    }
    // OpenJPEG a déjà inversé la transformation de couleur RCT ou ICT.
    // Les gris signés et les profondeurs intermédiaires occupent toute la plage de sortie.
    const uint32_t sourceMax = (1u << format.stored) - 1, destMax = (1u << format.bits) - 1;
    const int64_t bias = format.isSigned ? 1u << (format.stored - 1) : 0;
    for (uint32_t k = 0; k < format.channels; ++k) {
        const auto* values = image->comps[k].data;
        for (size_t i = 0; i < size_t(format.width) * format.height; ++i) {
            uint32_t v = uint32_t(std::clamp<int64_t>(values[i] + bias, 0, sourceMax));
            if (format.inverted) v = sourceMax - v;
            v = (v * destMax + sourceMax / 2) / sourceMax;
            const size_t at = i * format.channels + k;
            if (format.bits == 8) out.data[at] = uint8_t(v);
            else out.setU16(at, uint16_t(v));
        }
    }
    return true;
}

bool decodeJp2(std::span<const uint8_t> data, FlatImage& out, std::string& error)
{
    FlatImage f;
    if (!decodeJp2(data, wholeSink(f), error)) return false;
    out = std::move(f);
    return true;
}

namespace {
// À quoi sert chaque composante d'une image décodée
struct Roles {
    FlatImage head; // sans pixels, à la taille de l'image décodée
    std::array<const opj_image_comp_t*, 4> color{};
    const opj_image_comp_t* alpha = nullptr;
    bool ycc = false;
};

bool rolesOf(const opj_image_t& image, Roles& r)
{
    FlatImage& f = r.head;
    if (image.icc_profile_buf) {
        if (!image.icc_profile_len || image.icc_profile_len > kMaxProfile) return false;
        f.icc.assign(image.icc_profile_buf, image.icc_profile_buf + image.icc_profile_len);
    }
    const auto profile = f.icc.empty() ? nullptr : IccProfile::parse(f.icc);
    const bool cmyk = image.color_space == OPJ_CLRSPC_CMYK || (profile && profile->space() == IccSpace::Cmyk);
    // FFmpeg marque aussi en sYCC ses JP2 à deux composantes (gris et alpha), sans chrominance.
    r.ycc = image.numcomps >= 3 && image.color_space == OPJ_CLRSPC_SYCC;
    if (image.color_space == OPJ_CLRSPC_EYCC) return false;
    const int colors = cmyk ? 4 : image.numcomps <= 2 ? 1 : 3;
    if (image.numcomps < unsigned(colors) || image.numcomps > unsigned(colors + 1) || (r.ycc && colors != 3)) return false;
    int n = 0;
    bool deep = false;
    for (uint32_t i = 0; i < image.numcomps; ++i) {
        const auto& c = image.comps[i];
        deep |= c.prec > 8;
        if (c.alpha || n == colors) {
            if (r.alpha) return false;
            r.alpha = &c;
        } else r.color[size_t(n++)] = &c;
    }
    if (n != colors) return false;
    f.alpha = r.alpha != nullptr;
    f.format = {cmyk ? ColorMode::Cmyk : colors == 1 ? ColorMode::Grayscale : ColorMode::Rgb, deep ? SampleType::U16 : SampleType::U8};
    f.width = int(image.x1 - image.x0);
    f.height = int(image.y1 - image.y0);
    return true;
}

// Une rangée ; y : depuis le haut de l'image décodée
void copyRow(const opj_image_t& image, const Roles& r, uint32_t y, uint8_t* to)
{
    const auto sample = r.head.format.sample;
    const int colors = r.head.format.colors();
    for (uint32_t x = 0; x < uint32_t(r.head.width); ++x, to += r.head.format.pixelBytes()) {
        const uint32_t u = x + image.x0, v = y + image.y0;
        const float a = r.alpha ? channel(*r.alpha, u, v) : 1.f;
        float values[4]{};
        for (int i = 0; i < colors; ++i) values[i] = channel(*r.color[size_t(i)], u, v);
        if (r.ycc) {
            const auto chroma = [&](size_t i) {
                const int half = 1 << (r.color[i]->prec - 1);
                return values[i] - float(half) / float(2 * half - 1);
            };
            const float l = values[0], cb = chroma(1), cr = chroma(2);
            values[0] = l + 1.402f * cr;
            values[1] = l - .344136f * cb - .714136f * cr;
            values[2] = l + 1.772f * cb;
        }
        for (int i = 0; i < colors; ++i) {
            if (r.alpha && r.alpha->alpha == 2) values[i] = a > 0 ? values[i] / a : 0;
            writeSample(to, sample, i, values[i]);
        }
        writeSample(to, sample, colors, a);
    }
}

// Les rangées à décoder à la fois, coupées à from + k × step ; step nul : l'image entière
struct Cuts {
    uint32_t from = 0, step = 0;
};

// Une petite image se décode d'un coup, plus vite. Une grande, par rangées de ses tuiles, ou par morceaux d'une tuile unique : OpenJPEG
// rend les mêmes valeurs, mais garde chaque valeur sur 32 bits
Cuts cutsOf(const Jp2Head& h, uint64_t free)
{
    constexpr uint64_t kSmall = uint64_t(16) << 20, kAtOnce = uint64_t(8) << 20;
    const uint64_t pixels = uint64_t(h.x1 - h.x0) * (h.y1 - h.y0);
    if (pixels <= kSmall) return {};
    // Une tuile unique relue par morceaux coûte la moitié du temps en plus : d'un coup, tant que ses valeurs et l'image qui en
    // sort tiennent dans le quart de la mémoire libre
    if (h.tilesDown <= 1 && pixels * h.components * 5 <= (free ? free : measureMemory().available) / 4) return {};
    const uint32_t unit = h.tilesDown > 1 ? h.tileHeight : uint32_t(kFlatBand);
    const uint64_t rows = std::max<uint64_t>(1, kAtOnce / (h.x1 - h.x0));
    const Cuts out{h.tilesDown > 1 ? h.tileTop : 0, uint32_t(std::min<uint64_t>(std::max<uint64_t>(1, (rows + unit - 1) / unit) * unit, uint64_t(1) << 30))};
    // Une couleur sur deux rangées ne se coupe pas en deux
    return out.from % h.dy == 0 && out.step % h.dy == 0 ? out : Cuts{};
}
} // namespace

bool decodeJp2(std::span<const uint8_t> data, const FlatSink& to, std::string& error, uint64_t free)
{
    const auto bad = [&] {
        error = translate("core", "Image JPEG 2000 illisible ou incomplète.");
        return false;
    };
    std::optional<FlatRows> rows;
    FlatImage head;
    Jp2Head file;
    Cuts cuts;
    for (uint32_t y = 0, end = 0;; y = end) {
        Image image(nullptr, opj_image_destroy);
        const auto part = [&](const Jp2Head& h) { // l'en-tête est lu : les rangées à décoder cette fois
            if (!rows) {
                file = h;
                cuts = cutsOf(h, free);
                y = h.y0;
            }
            end = !cuts.step ? h.y1 : uint32_t(std::min<uint64_t>(h.y1, y < cuts.from ? cuts.from : cuts.from + (uint64_t(y - cuts.from) / cuts.step + 1) * cuts.step));
            return std::pair(y, end);
        };
        if (!readJp2Image(data, image, error, nullptr, part)) return false;
        Roles roles;
        if (!rolesOf(*image, roles)) return bad();
        if (!rows) {
            head = roles.head;
            head.height = int(file.y1 - file.y0);
            if (!to.begin(head)) return bad();
            rows.emplace(head, to);
        }
        if (roles.head.width != head.width || roles.head.height != int(end - y) || roles.head.format != head.format || roles.head.alpha != head.alpha) return bad();
        std::vector<uint8_t*> at(end - y);
        for (uint32_t i = 0; i < end - y; ++i)
            if (!(at[i] = rows->row(int(y - file.y0 + i)))) return bad();
        parallelRows(int(at.size()), size_t(head.width) * at.size() * 16, [&](int i) { copyRow(*image, roles, uint32_t(i), at[size_t(i)]); });
        for (uint32_t i = 0; i < image->numcomps; ++i) dropPages(image->comps[i].data, size_t(image->comps[i].w) * image->comps[i].h * sizeof(OPJ_INT32));
        image.reset();
        for (uint32_t i = 0; i < end - y; ++i) rows->wrote(int(y - file.y0 + i), head.width);
        cancellationPoint();
        if (end >= file.y1) break;
    }
    return rows->finish() || bad();
}

std::vector<uint8_t> encodeJp2(const FlatImage& f, int quality, std::string& error)
{
    const bool whole = f.width > 0 && f.height > 0 && f.px.size() == f.pixels() * f.format.pixelBytes();
    return encodeJp2Bands(whole ? bandsOf(f) : FlatBands{f.described(), {}}, quality, error);
}

std::vector<uint8_t> encodeJp2Bands(const FlatBands& bands, int quality, std::string& error, uint64_t free)
{
    const FlatImage& f = bands.head;
    const auto bad = [&]() -> std::vector<uint8_t> {
        error = translate("core", "Impossible d’encoder l’image JPEG 2000.");
        return {};
    };
    if (f.width <= 0 || f.height <= 0 || !validSize(uint32_t(f.width), uint32_t(f.height)) || !bands.rows || f.icc.size() > kMaxProfile ||
        (f.format.mode != ColorMode::Rgb && f.format.mode != ColorMode::Grayscale) || f.format.sample == SampleType::F32) return bad();
    const int colors = f.format.colors(), count = colors + f.alpha;
    const bool deep = f.format.sample == SampleType::U16;
    std::array<opj_image_cmptparm_t, 4> components{};
    for (auto& c : components) {
        c.dx = c.dy = 1;
        c.w = f.width;
        c.h = f.height;
        c.prec = deep ? 16 : 8;
    }
    // D'un seul tenant, OpenJPEG garde l'image et sa transformée, à quatre octets par valeur chacune
    constexpr int kSide = 2048;
    if (!free) free = measureMemory().available;
    const uint64_t whole = uint64_t(f.width) * uint64_t(f.height) * uint64_t(count) * 8;
    const bool tiled = free && whole > free / 2 && (f.width > kSide || f.height > kSide);
    Image image((tiled ? opj_image_tile_create : opj_image_create)(count, components.data(), colors == 1 ? OPJ_CLRSPC_GRAY : OPJ_CLRSPC_SRGB), opj_image_destroy);
    if (!image) return bad();
    image->x1 = f.width;
    image->y1 = f.height;
    if (!tiled) {
        FlatImage band;
        for (int y = 0; y < f.height; y += kFlatBand) {
            if (!bands.rows(y, std::min(kFlatBand, f.height - y), band)) return bad();
            const size_t from = size_t(y) * size_t(f.width);
            for (size_t i = 0; i < band.pixels(); ++i) {
                const auto* p = band.at(i);
                for (int c = 0; c < count; ++c) {
                    uint16_t value = p[c];
                    if (deep) std::memcpy(&value, p + 2 * c, 2);
                    image->comps[c].data[from + i] = value;
                }
            }
        }
    }
    Memory mem;
    auto stream = mem.stream();
    Codec codec(opj_create_compress(OPJ_CODEC_J2K), opj_destroy_codec);
    opj_cparameters_t parameters;
    opj_set_default_encoder_parameters(&parameters);
    parameters.numresolution = std::min(6, int(std::bit_width(unsigned(std::min(f.width, f.height)))));
    parameters.tcp_numlayers = 1;
    parameters.cp_disto_alloc = 1;
    parameters.tcp_mct = colors == 3;
    parameters.irreversible = quality < 100;
    if (tiled) {
        parameters.tile_size_on = OPJ_TRUE;
        parameters.cp_tdx = parameters.cp_tdy = kSide;
    }
    parameters.tcp_rates[0] = quality >= 100 ? 0.f : std::exp2((100.f - std::max(quality, 1)) / 15.f);
    if (!codec || !stream || !opj_setup_encoder(codec.get(), &parameters, image.get())) return bad();
    opj_codec_set_threads(codec.get(), std::clamp(opj_get_num_cpus(), 1, 8));
    if (!opj_start_compress(codec.get(), image.get(), stream.get())) return bad();
    if (tiled) {
        const size_t bytes = deep ? 2 : 1, across = (size_t(f.width) + kSide - 1) / kSide, unit = size_t(count) * bytes;
        std::vector<uint8_t> strip(size_t(f.width) * size_t(std::min(kSide, f.height)) * unit), tile; // couche après couche dans chaque rangée
        FlatImage band;
        for (int y0 = 0; y0 < f.height; y0 += kSide) {
            const int h = std::min(kSide, f.height - y0);
            for (int y = 0; y < h; y += kFlatBand) {
                const int n = std::min(kFlatBand, h - y);
                if (!bands.rows(y0 + y, n, band)) return bad();
                parallelRows(n, band.pixels() * unit, [&](int i) {
                    const uint8_t* p = band.at(size_t(i) * size_t(f.width));
                    uint8_t* o = strip.data() + size_t(y + i) * size_t(f.width) * unit;
                    const size_t step = band.format.pixelBytes();
                    for (int c = 0; c < count; ++c)
                        for (int x = 0; x < f.width; ++x, o += bytes) std::memcpy(o, p + size_t(x) * step + size_t(c) * bytes, bytes);
                });
            }
            for (size_t t = 0; t < across; ++t) {
                cancellationPoint();
                const size_t x0 = t * kSide, w = std::min(size_t(kSide), size_t(f.width) - x0);
                tile.resize(w * size_t(h) * unit);
                uint8_t* o = tile.data();
                for (size_t c = 0; c < size_t(count); ++c)
                    for (int y = 0; y < h; ++y, o += w * bytes) std::memcpy(o, strip.data() + (size_t(y) * size_t(count) + c) * size_t(f.width) * bytes + x0 * bytes, w * bytes);
                const auto k = OPJ_UINT32(size_t(y0 / kSide) * across + t);
                if (!opj_write_tile(codec.get(), k, tile.data(), OPJ_UINT32(tile.size()), stream.get())) return bad();
            }
        }
    }
    if ((!tiled && !opj_encode(codec.get(), stream.get())) ||
        !opj_end_compress(codec.get(), stream.get()) || mem.output.empty()) return bad();
    return container(f, mem.output);
}

} // namespace img

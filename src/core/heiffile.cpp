#include "heiffile.h"
#include "parallel.h"
#include "tilescratch.h"
#include "translate.h"
#include <libheif/heif.h>
#include <libheif/heif_properties.h>
#include <atomic>
#include <cmath>
#include <cstring>
#include <string_view>
#include <memory>
#include <algorithm>

namespace img
{
namespace
{
uint32_t be32(const uint8_t* p)
{
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}
struct Primary {
    std::unique_ptr<heif_context, decltype(&heif_context_free)> context{heif_context_alloc(), heif_context_free};
    heif_image_handle* handle = nullptr;
    ~Primary()
    {
        if (handle) heif_image_handle_release(handle);
    }
    bool open(std::span<const uint8_t> data)
    {
        if (!context || !isHeif(data)) return false;
        if (heif_context_read_from_memory_without_copy(context.get(), data.data(), data.size(), nullptr).code != heif_error_Ok ||
            heif_context_get_primary_image_handle(context.get(), &handle).code != heif_error_Ok)
            return false;
        const int w = heif_image_handle_get_width(handle), h = heif_image_handle_get_height(handle);
        return w > 0 && h > 0 && w <= 300000 && h <= 300000 && int64_t(w) * h <= 256LL * 1024 * 1024;
    }
};
} // namespace

bool isHeif(std::span<const uint8_t> data)
{
    if (data.size() < 16 || std::memcmp(data.data() + 4, "ftyp", 4)) return false;
    const auto length = std::min<size_t>(be32(data.data()), data.size());
    for (size_t i = 8; i + 4 <= length && i < 1024; i += 4) {
        if (i == 12) continue;
        const std::string_view kind(reinterpret_cast<const char*>(data.data() + i), 4);
        if (kind == "crx ") return false;
        if (kind == "heic" || kind == "heix" || kind == "avif" || kind == "avis" || kind == "mif1" || kind == "hevc" || kind == "hevx" ||
            kind == "msf1")
            return true;
    }
    return false;
}

std::vector<uint8_t> heifExif(std::span<const uint8_t> data)
{
    Primary file;
    if (!file.open(data)) return {};
    heif_item_id id;
    if (heif_image_handle_get_list_of_metadata_block_IDs(file.handle, "Exif", &id, 1) != 1) return {};
    size_t n = heif_image_handle_get_metadata_size(file.handle, id);
    if (n < 12 || n > 16 * 1024 * 1024) return {};
    std::vector<uint8_t> bytes(n);
    if (heif_image_handle_get_metadata(file.handle, id, bytes.data()).code != heif_error_Ok) return {};
    const size_t skip = be32(bytes.data());
    if (skip > n - 12) return {};
    bytes.erase(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(skip + 4));
    return bytes;
}

std::string heifXmp(std::span<const uint8_t> data)
{
    Primary file;
    if (!file.open(data)) return {};
    std::vector<heif_item_id> ids(static_cast<size_t>(std::max(0, heif_image_handle_get_number_of_metadata_blocks(file.handle, "mime"))));
    if (!ids.empty()) ids.resize(static_cast<size_t>(std::max(0, heif_image_handle_get_list_of_metadata_block_IDs(file.handle, "mime", ids.data(), int(ids.size())))));
    for (const heif_item_id id : ids) {
        const char* type = heif_image_handle_get_metadata_content_type(file.handle, id);
        const size_t n = heif_image_handle_get_metadata_size(file.handle, id);
        if (!type || std::string_view(type) != "application/rdf+xml" || !n || n > 16 * 1024 * 1024) continue;
        std::string packet(n, '\0');
        if (heif_image_handle_get_metadata(file.handle, id, packet.data()).code == heif_error_Ok) return packet;
    }
    return {};
}

CameraInfo heifCameraInfo(std::span<const uint8_t> data) { return readCameraInfo(heifExif(data)); }

namespace
{
using Raster = std::unique_ptr<heif_image, decltype(&heif_image_release)>;

// Les pixels RVBA rendus par libheif, d'une image ou d'une tuile
struct Samples {
    const uint8_t* src = nullptr;
    int stride = 0, bits = 8, w = 0, h = 0;
    Samples(heif_image* raw, bool deep) : w(heif_image_get_primary_width(raw)), h(heif_image_get_primary_height(raw))
    {
        src = heif_image_get_plane_readonly(raw, heif_channel_interleaved, &stride);
        if (deep) bits = heif_image_get_bits_per_pixel_range(raw, heif_channel_interleaved);
    }
    bool valid(bool deep) const { return src && w > 0 && h > 0 && stride >= int64_t(w) * (deep ? 8 : 4) && bits >= 8 && bits <= 16; }
    // n pixels de la rangée y, à partir de x, posés en dst
    void copy(int x0, int y, int n, uint8_t* dst, const FlatImage& f, bool premultiplied) const
    {
        const bool deep = f.format.sample == SampleType::U16;
        const auto* line = src + size_t(y) * stride + size_t(x0) * (deep ? 8 : 4);
        if (!deep && !premultiplied) {
            std::memcpy(dst, line, size_t(n) * 4);
            return;
        }
        const unsigned max = (1u << bits) - 1;
        for (int x = 0; x < n; ++x) {
            auto value = [&](int k) {
                size_t i = size_t(4 * x + k);
                return deep ? unsigned(line[2 * i]) | unsigned(line[2 * i + 1]) << 8 : unsigned(line[i]);
            };
            const auto alpha = f.alpha ? value(3) : max;
            for (int c = 0; c < 4; ++c) {
                const auto v = c == 3 ? alpha : value(c);
                const auto scale = premultiplied && c != 3 ? alpha : max;
                writeSample(dst, f.format.sample, 4 * x + c, scale ? std::min(1.f, float(v) / float(scale)) : 0.f);
            }
        }
    }
};

heif_chroma chromaOf(bool deep) { return deep ? heif_chroma_interleaved_RRGGBBAA_LE : heif_chroma_interleaved_RGBA; }

// Ce que le conteneur dit de l'image : couche alpha et profil
void describe(heif_image_handle* handle, FlatImage& f)
{
    f.alpha = heif_image_handle_has_alpha_channel(handle);
    const auto n = heif_image_handle_get_raw_color_profile_size(handle);
    if (n && n <= 16 * 1024 * 1024) {
        f.icc.resize(n);
        if (heif_image_handle_get_raw_color_profile(handle, f.icc.data()).code != heif_error_Ok) f.icc.clear();
    }
    if (f.icc.empty()) {
        heif_color_profile_nclx* color = nullptr;
        if (heif_image_handle_get_nclx_color_profile(handle, &color).code == heif_error_Ok && color) {
            const int primaries = color->color_primaries, transfer = color->transfer_characteristics;
            const auto profile = IccProfile::builtin(primaries == 12 ? "display-p3" : primaries == 9 ? "rec2020" : "srgb");
            if (profile) f.icc = profile->bytes();
            if (transfer == 16 || transfer == 18) f.warnings.push_back(translate("core", "Le transfert HDR PQ ou HLG n’est pas reproduit."));
            heif_nclx_color_profile_free(color);
        }
    }
}

#if LIBHEIF_HAVE_VERSION(1, 19, 0)
// Une image en grille (les photos d'iPhone) : une rangée de tuiles à la fois, données de haut en bas. Faux, sans rien dire, si
// l'image n'est pas une grille simple ou si une tuile manque : elle se décode alors d'un bloc
bool decodeGrid(const Primary& file, std::span<const uint8_t> data, bool deep, const FlatSink& to)
{
    heif_image_tiling grid{};
    const auto id = heif_image_handle_get_item_id(file.handle);
    if (heif_image_handle_has_alpha_channel(file.handle) || heif_image_handle_get_image_tiling(file.handle, 1, &grid).code != heif_error_Ok ||
        grid.number_of_extra_dimensions || uint64_t(grid.num_columns) * grid.num_rows < 2 ||
        heif_item_get_properties_of_type(file.context.get(), id, heif_item_property_type_transform_crop, nullptr, 0) > 0 ||
        heif_item_get_properties_of_type(file.context.get(), id, heif_item_property_type_transform_mirror, nullptr, 0) > 0)
        return false;
    const int w = heif_image_handle_get_width(file.handle), h = heif_image_handle_get_height(file.handle);
    if (grid.image_width != uint32_t(w) || grid.image_height != uint32_t(h) || grid.tile_width > 65536 || grid.tile_height > 65536) return false;
    // La grille dépasse l'image à droite et en bas ; tournée, à gauche ou en haut. libheif 1.23 donne alors un décalage non nul,
    // mais pas toujours le bon
    const int64_t tw = grid.tile_width, th = grid.tile_height, wide = int64_t(grid.num_columns) * tw - w, high = int64_t(grid.num_rows) * th - h;
    if (wide < 0 || wide >= tw || high < 0 || high >= th) return false;
    const int64_t left = grid.left_offset ? wide : 0, top = grid.top_offset ? high : 0;

    FlatImage head;
    head.width = w;
    head.height = h;
    head.format = {ColorMode::Rgb, deep ? SampleType::U16 : SampleType::U8};
    describe(file.handle, head);
    // Un contexte par fil : libheif ne promet pas de partager le même
    const size_t threads = std::min<size_t>({threadCount(), 8, grid.num_columns});
    std::vector<std::unique_ptr<Primary>> others(threads);
    bool begun = false;
    for (uint32_t row = 0; row < grid.num_rows; ++row) {
        const int64_t y0 = int64_t(row) * th - top, from = std::max<int64_t>(0, y0), until = std::min<int64_t>(h, y0 + th);
        FlatImage band = head.described();
        if (!band.allocate(w, int(until - from), head.format)) return false;
        std::atomic<uint32_t> next{0};
        std::atomic<bool> failed{false};
        onThreads(int(threads), [&](int t) {
            auto& other = others[size_t(t)];
            if (!other) {
                other = std::make_unique<Primary>();
                if (!other->open(data)) failed = true;
            }
            for (uint32_t column = next++; column < grid.num_columns && !failed; column = next++) {
                heif_image* raw = nullptr;
                const auto status = heif_image_handle_decode_image_tile(other->handle, &raw, heif_colorspace_RGB, chromaOf(deep), nullptr, column, row);
                const Raster tile(raw, heif_image_release);
                if (status.code != heif_error_Ok || !tile) {
                    failed = true;
                    return;
                }
                const Samples samples(raw, deep);
                if (!samples.valid(deep) || samples.w != tw || samples.h != th) {
                    failed = true;
                    return;
                }
                const int64_t x0 = int64_t(column) * tw - left, start = std::max<int64_t>(0, x0), end = std::min<int64_t>(w, x0 + tw);
                for (int64_t y = from; y < until; ++y)
                    samples.copy(int(start - x0), int(y - y0), int(end - start), band.at(size_t(y - from) * size_t(w) + size_t(start)), band, false);
            }
        });
        if (failed) return false;
        if (!begun && !to.begin(head)) return false;
        begun = true;
        if (!to.add(band)) return false;
    }
    return true;
}
#endif
// L'image que libheif rend d'un bloc, donnée par bandes : chacune quitte le bloc aussitôt, au lieu d'attendre la fin de l'autre copie
bool decodeWhole(const Primary& file, bool deep, const FlatSink& to, std::string& error)
{
    heif_image* raw = nullptr;
    const auto status = heif_decode_image(file.handle, &raw, heif_colorspace_RGB, chromaOf(deep), nullptr);
    const Raster image(raw, heif_image_release);
    if (status.code != heif_error_Ok || !image) {
        error = arg(translate("core", "Décodage HEIF ou AVIF impossible (%1)."), status.message ? status.message : "");
        return false;
    }
    const auto bad = [&] {
        error = translate("core", "Dimensions ou profondeur HEIF incorrectes.");
        return false;
    };
    const Samples samples(raw, deep);
    if (!samples.valid(deep) || int64_t(samples.w) * samples.h > 256LL * 1024 * 1024) return bad();
    FlatImage head;
    head.width = samples.w;
    head.height = samples.h;
    head.format = {ColorMode::Rgb, deep ? SampleType::U16 : SampleType::U8};
    describe(file.handle, head);
    const bool premultiplied = head.alpha && heif_image_handle_is_premultiplied_alpha(file.handle);
    if (!to.begin(head)) return bad();
    FlatImage band = head.described();
    for (int y = 0; y < head.height; y += kFlatBand) {
        const int n = std::min(kFlatBand, head.height - y);
        if (!band.allocate(head.width, n, head.format)) return bad();
        for (int i = 0; i < n; ++i) samples.copy(0, y + i, head.width, band.at(size_t(i) * size_t(head.width)), band, premultiplied);
        if (!to.add(band)) return bad();
        dropPages(samples.src + size_t(y) * size_t(samples.stride), size_t(n) * size_t(samples.stride));
    }
    return true;
}
} // namespace

bool decodeHeif(std::span<const uint8_t> data, const FlatSink& to, std::string& error)
{
    Primary file;
    if (!file.open(data)) {
        error = translate("core", "Conteneur HEIF ou AVIF illisible ou trop grand.");
        return false;
    }
    const bool deep = heif_image_handle_get_luma_bits_per_pixel(file.handle) > 8;
#if LIBHEIF_HAVE_VERSION(1, 19, 0)
    if (decodeGrid(file, data, deep, to)) return true;
#endif
    return decodeWhole(file, deep, to, error);
}

bool decodeHeif(std::span<const uint8_t> data, FlatImage& out, std::string& error)
{
    Primary file;
    if (!file.open(data)) {
        error = translate("core", "Conteneur HEIF ou AVIF illisible ou trop grand.");
        return false;
    }
    FlatImage f;
    if (!decodeWhole(file, heif_image_handle_get_luma_bits_per_pixel(file.handle) > 8, wholeSink(f), error)) return false;
    out = std::move(f);
    return true;
}

bool canEncodeAvif() { return heif_have_encoder_for_format(heif_compression_AV1) != 0; }

std::vector<uint8_t> encodeAvif(const FlatImage& f, int quality, std::string& error)
{
    const bool whole = f.width > 0 && f.height > 0 && f.px.size() == f.pixels() * f.format.pixelBytes();
    return encodeAvifBands(whole ? bandsOf(f) : FlatBands{f.described(), {}}, quality, error);
}

std::vector<uint8_t> encodeAvifBands(const FlatBands& bands, int quality, std::string& error)
{
    const FlatImage& f = bands.head;
    const int w = f.width, h = f.height;
    const bool deep = f.format.sample == SampleType::U16;
    const bool gray = f.format.colors() == 1;
    if (w <= 0 || h <= 0 || w > 65536 || h > 65536 || f.pixels() > 256u * 1024 * 1024 ||
        (!gray && f.format.mode != ColorMode::Rgb) || (!deep && f.format.sample != SampleType::U8) ||
        !bands.rows) {
        error = translate("core", "Dimensions ou profondeur AVIF incorrectes.");
        return {};
    }
    if (!canEncodeAvif()) {
        error = translate("core", "Aucun encodeur AV1 disponible pour enregistrer au format AVIF.");
        return {};
    }
    const auto ok = [&](heif_error status) {
        if (status.code == heif_error_Ok) return true;
        error = arg(translate("core", "Encodage AVIF impossible (%1)."), status.message ? status.message : "");
        return false;
    };
    std::unique_ptr<heif_context, decltype(&heif_context_free)> context(heif_context_alloc(), heif_context_free);
    if (!context) {
        error = translate("core", "Mémoire insuffisante pour l’encodage AVIF.");
        return {};
    }
    heif_encoder* encoder = nullptr;
    if (!ok(heif_context_get_encoder_for_format(context.get(), heif_compression_AV1, &encoder))) return {};
    std::unique_ptr<heif_encoder, decltype(&heif_encoder_release)> codec(encoder, heif_encoder_release);
    if (!ok(heif_encoder_set_lossy_quality(encoder, std::clamp(quality, 1, 100)))) return {};
    // Options de l'encodeur AOM. D'autres modules AV1 peuvent ne pas les proposer.
    heif_encoder_set_parameter_string(encoder, "chroma", "444");
    if (f.alpha) heif_encoder_set_parameter_boolean(encoder, "lossless-alpha", 1);
    const auto chroma = deep ? (f.alpha ? heif_chroma_interleaved_RRGGBBAA_LE : heif_chroma_interleaved_RRGGBB_LE)
                             : (f.alpha ? heif_chroma_interleaved_RGBA : heif_chroma_interleaved_RGB);
    heif_image* raw = nullptr;
    if (!ok(heif_image_create(w, h, heif_colorspace_RGB, chroma, &raw))) return {};
    std::unique_ptr<heif_image, decltype(&heif_image_release)> image(raw, heif_image_release);
    if (!ok(heif_image_add_plane(raw, heif_channel_interleaved, w, h, deep ? 10 : 8))) return {};
    int stride = 0;
    auto* data = heif_image_get_plane(raw, heif_channel_interleaved, &stride);
    const int channels = f.alpha ? 4 : 3;
    if (!data || stride < w * channels * (deep ? 2 : 1)) {
        error = translate("core", "Mémoire insuffisante pour l’encodage AVIF.");
        return {};
    }
    FlatImage band;
    for (int y = 0; y < h; ++y) {
        if (y % kFlatBand == 0 && !bands.rows(y, std::min(kFlatBand, h - y), band)) {
            error = translate("core", "Mémoire insuffisante pour l’encodage AVIF.");
            return {};
        }
        auto* dst = data + size_t(y) * stride;
        const auto* src = band.at(size_t(y % kFlatBand) * w);
        if (!deep && !gray && f.alpha) {
            std::memcpy(dst, src, size_t(w) * 4);
            continue;
        }
        for (int x = 0; x < w; ++x)
            for (int c = 0; c < channels; ++c) {
                const int i = gray ? x * 2 + (c == 3) : x * 4 + c;
                if (deep) {
                    const auto value = static_cast<unsigned>(std::lround(readSample(src, SampleType::U16, i) * 1023.f));
                    *dst++ = static_cast<uint8_t>(value);
                    *dst++ = static_cast<uint8_t>(value >> 8);
                } else *dst++ = src[i];
            }
    }
    if (!f.icc.empty() && !ok(heif_image_set_raw_color_profile(raw, "prof", f.icc.data(), f.icc.size()))) return {};
    heif_image_handle* handle = nullptr;
    if (!ok(heif_context_encode_image(context.get(), raw, encoder, nullptr, &handle))) return {};
    const std::unique_ptr<heif_image_handle, decltype(&heif_image_handle_release)> written(handle, heif_image_handle_release);
    if (!f.exif.empty() && !ok(heif_context_add_exif_metadata(context.get(), handle, f.exif.data(), int(f.exif.size())))) return {};
    if (!f.xmp.empty() && !ok(heif_context_add_XMP_metadata(context.get(), handle, f.xmp.data(), int(f.xmp.size())))) return {};
    std::vector<uint8_t> bytes;
    heif_writer writer{};
    writer.writer_api_version = 1;
    writer.write = [](heif_context*, const void* chunk, size_t size, void* user) -> heif_error {
        auto& out = *static_cast<std::vector<uint8_t>*>(user);
        const auto* p = static_cast<const uint8_t*>(chunk);
        try {
            if (size) out.insert(out.end(), p, p + size);
        } catch (...) {
            return {heif_error_Memory_allocation_error, heif_suberror_Unspecified, "AVIF"};
        }
        return {heif_error_Ok, heif_suberror_Unspecified, "OK"};
    };
    if (!ok(heif_context_write(context.get(), &writer, &bytes))) return {};
    return bytes;
}
} // namespace img

#include "heiffile.h"
#include "translate.h"
#include <libheif/heif.h>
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

CameraInfo heifCameraInfo(std::span<const uint8_t> data) { return readCameraInfo(heifExif(data)); }

bool decodeHeif(std::span<const uint8_t> data, FlatImage& out, std::string& error)
{
    Primary file;
    if (!file.open(data)) {
        error = translate("core", "Conteneur HEIF ou AVIF illisible ou trop grand.");
        return false;
    }
    const bool deep = heif_image_handle_get_luma_bits_per_pixel(file.handle) > 8;
    heif_image* raw = nullptr;
    auto status =
        heif_decode_image(file.handle, &raw, heif_colorspace_RGB, deep ? heif_chroma_interleaved_RRGGBBAA_LE : heif_chroma_interleaved_RGBA, nullptr);
    std::unique_ptr<heif_image, decltype(&heif_image_release)> image(raw, heif_image_release);
    if (status.code != heif_error_Ok || !image) {
        error = arg(translate("core", "Décodage HEIF ou AVIF impossible (%1)."), status.message ? status.message : "");
        return false;
    }
    const int w = heif_image_get_primary_width(raw), h = heif_image_get_primary_height(raw);
    int stride = 0;
    const auto* src = heif_image_get_plane_readonly(raw, heif_channel_interleaved, &stride);
    const int bits = deep ? heif_image_get_bits_per_pixel_range(raw, heif_channel_interleaved) : 8;
    FlatImage f;
    if (!src || w <= 0 || h <= 0 || int64_t(w) * h > 256LL * 1024 * 1024 || stride < int64_t(w) * (deep ? 8 : 4) || bits < 8 || bits > 16 ||
        !f.allocate(w, h, {ColorMode::Rgb, deep ? SampleType::U16 : SampleType::U8})) {
        error = translate("core", "Dimensions ou profondeur HEIF incorrectes.");
        return false;
    }
    f.alpha = heif_image_handle_has_alpha_channel(file.handle);
    const bool premultiplied = f.alpha && heif_image_handle_is_premultiplied_alpha(file.handle);
    const unsigned max = (1u << bits) - 1;
    for (int y = 0; y < h; ++y) {
        const auto* line = src + size_t(y) * stride;
        auto* dst = f.at(size_t(y) * w);
        if (!deep && !premultiplied) {
            std::memcpy(dst, line, size_t(w) * 4);
            continue;
        }
        for (int x = 0; x < w; ++x) {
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
    const auto n = heif_image_handle_get_raw_color_profile_size(file.handle);
    if (n && n <= 16 * 1024 * 1024) {
        f.icc.resize(n);
        if (heif_image_handle_get_raw_color_profile(file.handle, f.icc.data()).code != heif_error_Ok) f.icc.clear();
    }
    if (f.icc.empty()) {
        heif_color_profile_nclx* color = nullptr;
        if (heif_image_handle_get_nclx_color_profile(file.handle, &color).code == heif_error_Ok && color) {
            const int primaries = color->color_primaries, transfer = color->transfer_characteristics;
            const auto profile = IccProfile::builtin(primaries == 12 ? "display-p3" : primaries == 9 ? "rec2020" : "srgb");
            if (profile) f.icc = profile->bytes();
            if (transfer == 16 || transfer == 18) f.warnings.push_back(translate("core", "Le transfert HDR PQ ou HLG n’est pas reproduit."));
            heif_nclx_color_profile_free(color);
        }
    }
    out = std::move(f);
    return true;
}

bool canEncodeAvif() { return heif_have_encoder_for_format(heif_compression_AV1) != 0; }

std::vector<uint8_t> encodeAvif(const FlatImage& f, int quality, std::string& error)
{
    const int w = f.width, h = f.height;
    const bool deep = f.format.sample == SampleType::U16;
    const bool gray = f.format.colors() == 1;
    if (w <= 0 || h <= 0 || w > 65536 || h > 65536 || f.pixels() > 256u * 1024 * 1024 ||
        (!gray && f.format.mode != ColorMode::Rgb) || (!deep && f.format.sample != SampleType::U8) ||
        f.px.size() != f.pixels() * f.format.pixelBytes()) {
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
    for (int y = 0; y < h; ++y) {
        auto* dst = data + size_t(y) * stride;
        const auto* src = f.at(size_t(y) * w);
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
    if (!ok(heif_context_encode_image(context.get(), raw, encoder, nullptr, nullptr))) return {};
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

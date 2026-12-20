#include "heiffile.h"
#include "translate.h"
#include <libheif/heif.h>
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

CameraInfo heifCameraInfo(std::span<const uint8_t> data)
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
    return readCameraInfo(bytes.data() + skip + 4, n - skip - 4);
}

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
} // namespace img

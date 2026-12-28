#include "jxlfile.h"
#include "translate.h"

#include <jxl/decode.h>
#include <jxl/encode.h>
#include <jxl/thread_parallel_runner.h>
#include <jxl/version.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>

namespace img {
namespace {

constexpr size_t kMaxProfile = 16 * 1024 * 1024;
constexpr uint64_t kMaxPixels = 256u * 1024 * 1024;

auto workerPool()
{
    const size_t count = std::min<size_t>(8, JxlThreadParallelRunnerDefaultNumWorkerThreads());
    return std::unique_ptr<void, decltype(&JxlThreadParallelRunnerDestroy)>(JxlThreadParallelRunnerCreate(nullptr, count), JxlThreadParallelRunnerDestroy);
}

JxlPixelFormat pixels(PixelFormat format, bool alpha)
{
    const auto type = format.sample == SampleType::F32 ? JXL_TYPE_FLOAT : format.sample == SampleType::U16 ? JXL_TYPE_UINT16 : JXL_TYPE_UINT8;
    return {static_cast<uint32_t>(format.colors() + alpha), type, JXL_NATIVE_ENDIAN, 0};
}

// Depuis libjxl 0.9, les deux fonctions n'ont plus le paramètre de format, auparavant inutilisé.
bool readProfile(JxlDecoder* decoder, std::vector<uint8_t>& profile)
{
    constexpr auto target = JXL_COLOR_PROFILE_TARGET_DATA;
    size_t size = 0;
#if JPEGXL_NUMERIC_VERSION < JPEGXL_COMPUTE_NUMERIC_VERSION(0, 9, 0)
    if (JxlDecoderGetICCProfileSize(decoder, nullptr, target, &size) != JXL_DEC_SUCCESS) return false;
#else
    if (JxlDecoderGetICCProfileSize(decoder, target, &size) != JXL_DEC_SUCCESS) return false;
#endif
    if (!size || size > kMaxProfile) return false;
    profile.resize(size);
#if JPEGXL_NUMERIC_VERSION < JPEGXL_COMPUTE_NUMERIC_VERSION(0, 9, 0)
    return JxlDecoderGetColorAsICCProfile(decoder, nullptr, target, profile.data(), size) == JXL_DEC_SUCCESS;
#else
    return JxlDecoderGetColorAsICCProfile(decoder, target, profile.data(), size) == JXL_DEC_SUCCESS;
#endif
}

} // namespace

bool isJxl(std::span<const uint8_t> data)
{
    if (data.size() < 2) return false;
    const auto signature = JxlSignatureCheck(data.data(), data.size());
    return signature == JXL_SIG_CODESTREAM || signature == JXL_SIG_CONTAINER;
}

// libjxl a déjà de quoi la décompresser
std::vector<uint8_t> jxlPackedBox(std::span<const uint8_t> data, const char* type)
{
    if (!isJxl(data)) return {};
    std::unique_ptr<JxlDecoder, decltype(&JxlDecoderDestroy)> dec(JxlDecoderCreate(nullptr), JxlDecoderDestroy);
    if (!dec || JxlDecoderSubscribeEvents(dec.get(), JXL_DEC_BOX) != JXL_DEC_SUCCESS || JxlDecoderSetDecompressBoxes(dec.get(), JXL_TRUE) != JXL_DEC_SUCCESS ||
        JxlDecoderSetInput(dec.get(), data.data(), data.size()) != JXL_DEC_SUCCESS)
        return {};
    JxlDecoderCloseInput(dec.get());
    constexpr size_t kMost = size_t(64) << 20;
    std::vector<uint8_t> out;
    size_t used = 0;
    bool reading = false;
    const auto room = [&](size_t more) {
        out.resize(used + more);
        return JxlDecoderSetBoxBuffer(dec.get(), out.data() + used, more) == JXL_DEC_SUCCESS;
    };
    for (;;) {
        const auto status = JxlDecoderProcessInput(dec.get());
        if (reading && (status == JXL_DEC_BOX || status == JXL_DEC_SUCCESS)) {
            out.resize(out.size() - JxlDecoderReleaseBoxBuffer(dec.get()));
            return out;
        }
        if (status == JXL_DEC_BOX) {
            JxlBoxType raw{}, real{};
            if (JxlDecoderGetBoxType(dec.get(), raw, JXL_FALSE) != JXL_DEC_SUCCESS || JxlDecoderGetBoxType(dec.get(), real, JXL_TRUE) != JXL_DEC_SUCCESS) return {};
            if (std::memcmp(raw, "brob", 4) != 0 || std::memcmp(real, type, 4) != 0) continue;
            reading = true;
            if (!room(65536)) return {};
        } else if (status == JXL_DEC_BOX_NEED_MORE_OUTPUT && reading) {
            used = out.size() - JxlDecoderReleaseBoxBuffer(dec.get());
            if (used > kMost || !room(std::max<size_t>(used, 65536))) return {};
        } else return {}; // la fin, ou un fichier abîmé
    }
}

bool decodeJxl(std::span<const uint8_t> data, FlatImage& out, std::string& error)
{
    const auto bad = [&] {
        error = translate("core", "Image JPEG XL illisible ou incomplète.");
        return false;
    };
    if (!isJxl(data)) return bad();
    auto pool = workerPool();
    std::unique_ptr<JxlDecoder, decltype(&JxlDecoderDestroy)> dec(JxlDecoderCreate(nullptr), JxlDecoderDestroy);
    if (!dec || !pool || JxlDecoderSetParallelRunner(dec.get(), JxlThreadParallelRunner, pool.get()) != JXL_DEC_SUCCESS ||
        JxlDecoderSetUnpremultiplyAlpha(dec.get(), JXL_TRUE) != JXL_DEC_SUCCESS ||
        JxlDecoderSubscribeEvents(dec.get(), JXL_DEC_BASIC_INFO | JXL_DEC_COLOR_ENCODING | JXL_DEC_FULL_IMAGE) != JXL_DEC_SUCCESS ||
        JxlDecoderSetInput(dec.get(), data.data(), data.size()) != JXL_DEC_SUCCESS)
        return bad();
    JxlDecoderCloseInput(dec.get());
    FlatImage f;
    bool complete = false;
    for (;;) {
        switch (JxlDecoderProcessInput(dec.get())) {
        case JXL_DEC_BASIC_INFO: {
            JxlBasicInfo info{};
            if (JxlDecoderGetBasicInfo(dec.get(), &info) != JXL_DEC_SUCCESS || (info.num_color_channels != 1 && info.num_color_channels != 3)) return bad();
            if (info.have_animation) {
                error = translate("core", "Les animations JPEG XL ne sont pas prises en charge.");
                return false;
            }
            if (!info.xsize || !info.ysize || info.xsize > 300000 || info.ysize > 300000 || uint64_t(info.xsize) * info.ysize > kMaxPixels) {
                error = translate("core", "Dimensions JPEG XL incorrectes ou trop grandes.");
                return false;
            }
            f.width = static_cast<int>(info.xsize);
            f.height = static_cast<int>(info.ysize);
            f.alpha = info.alpha_bits != 0;
            const auto bits = std::max(info.bits_per_sample, info.alpha_bits);
            f.format.mode = info.num_color_channels == 1 ? ColorMode::Grayscale : ColorMode::Rgb;
            f.format.sample = info.exponent_bits_per_sample || info.alpha_exponent_bits || bits > 16 ? SampleType::F32 : bits > 8 ? SampleType::U16 : SampleType::U8;
            if (info.num_extra_channels > unsigned(f.alpha))
                f.warnings.push_back(translate("core", "Les couches supplémentaires du JPEG XL ne sont pas conservées séparément."));
            break;
        }
        case JXL_DEC_COLOR_ENCODING:
            if (!readProfile(dec.get(), f.icc)) {
                f.icc.clear();
                f.warnings.push_back(translate("core", "Le profil ICC du JPEG XL est illisible ou trop grand."));
            }
            break;
        case JXL_DEC_NEED_IMAGE_OUT_BUFFER: {
            // Les tampons d'Imagine ont toujours une composante alpha, même dans une image opaque.
            const auto format = pixels(f.format, true);
            size_t bytes = 0;
            if (JxlDecoderImageOutBufferSize(dec.get(), &format, &bytes) != JXL_DEC_SUCCESS || bytes != f.pixels() * f.format.pixelBytes() ||
                !f.allocate(f.width, f.height, f.format) || JxlDecoderSetImageOutBuffer(dec.get(), &format, f.px.data(), bytes) != JXL_DEC_SUCCESS)
                return bad();
            break;
        }
        case JXL_DEC_FULL_IMAGE: complete = true; break;
        case JXL_DEC_SUCCESS:
            if (!complete || f.px.empty()) return bad();
            out = std::move(f);
            return true;
        default: return bad();
        }
    }
}

std::vector<uint8_t> encodeJxl(const FlatImage& f, int quality, std::string& error)
{
    const auto bad = [&]() -> std::vector<uint8_t> {
        error = translate("core", "Impossible d’encoder l’image JPEG XL.");
        return {};
    };
    const bool gray = f.format.colors() == 1;
    if ((!gray && f.format.mode != ColorMode::Rgb) || f.width <= 0 || f.height <= 0 || f.width > 300000 || f.height > 300000 ||
        f.pixels() > kMaxPixels || f.px.size() != f.pixels() * f.format.pixelBytes())
        return bad();
    if (f.icc.size() > kMaxProfile) {
        error = translate("core", "Le profil ICC du JPEG XL est illisible ou trop grand.");
        return {};
    }
    auto pool = workerPool();
    std::unique_ptr<JxlEncoder, decltype(&JxlEncoderDestroy)> enc(JxlEncoderCreate(nullptr), JxlEncoderDestroy);
    if (!enc || !pool || JxlEncoderSetParallelRunner(enc.get(), JxlThreadParallelRunner, pool.get()) != JXL_ENC_SUCCESS) return bad();
    JxlBasicInfo info;
    JxlEncoderInitBasicInfo(&info);
    info.xsize = f.width;
    info.ysize = f.height;
    const bool floating = f.format.sample == SampleType::F32;
    info.bits_per_sample = floating ? 32 : f.format.sample == SampleType::U16 ? 16 : 8;
    info.exponent_bits_per_sample = floating ? 8 : 0;
    info.num_color_channels = gray ? 1 : 3;
    info.num_extra_channels = f.alpha ? 1 : 0;
    info.alpha_bits = f.alpha ? info.bits_per_sample : 0;
    info.alpha_exponent_bits = f.alpha ? info.exponent_bits_per_sample : 0;
    info.uses_original_profile = JXL_TRUE;
    if ((info.bits_per_sample > 12 || f.width > 262144 || f.height > 262144 || f.icc.size() > 4 * 1024 * 1024) &&
        JxlEncoderSetCodestreamLevel(enc.get(), 10) != JXL_ENC_SUCCESS)
        return bad();
    if ((!f.exif.empty() || !f.xmp.empty()) && JxlEncoderUseBoxes(enc.get()) != JXL_ENC_SUCCESS) return bad();
    if (JxlEncoderSetBasicInfo(enc.get(), &info) != JXL_ENC_SUCCESS) return bad();
    if (!f.icc.empty()) {
        if (JxlEncoderSetICCProfile(enc.get(), f.icc.data(), f.icc.size()) != JXL_ENC_SUCCESS) return bad();
    } else {
        JxlColorEncoding color{};
        if (floating) JxlColorEncodingSetToLinearSRGB(&color, gray);
        else JxlColorEncodingSetToSRGB(&color, gray);
        if (JxlEncoderSetColorEncoding(enc.get(), &color) != JXL_ENC_SUCCESS) return bad();
    }
    auto* settings = JxlEncoderFrameSettingsCreate(enc.get(), nullptr);
    if (!settings) return bad();
    if (quality >= 100) {
        if (JxlEncoderSetFrameLossless(settings, JXL_TRUE) != JXL_ENC_SUCCESS ||
            JxlEncoderFrameSettingsSetOption(settings, JXL_ENC_FRAME_SETTING_KEEP_INVISIBLE, 1) != JXL_ENC_SUCCESS)
            return bad();
        // Sur de petites images HDR, le choix automatique échoue ou altère des flottants
        // selon la version de libjxl. La prédiction nulle conserve leurs bits tels quels.
        if (floating && JxlEncoderFrameSettingsSetOption(settings, JXL_ENC_FRAME_SETTING_MODULAR_PREDICTOR, 0) != JXL_ENC_SUCCESS)
            return bad();
    } else {
        // Échelle de JxlEncoderDistanceFromQuality, également pour les versions antérieures à 0.9.
        const float q = static_cast<float>(std::max(quality, 1));
        const float distance = q >= 30 ? .1f + (100 - q) * .09f : (53.f / 3000 * q - 23.f / 20) * q + 25;
        if (JxlEncoderSetFrameDistance(settings, distance) != JXL_ENC_SUCCESS) return bad();
    }
    const auto format = pixels(f.format, f.alpha);
    std::vector<uint8_t> opaque;
    if (!f.alpha) {
        const size_t stride = f.format.pixelBytes(), colors = stride / f.format.channels() * f.format.colors();
        opaque.resize(f.pixels() * colors);
        for (size_t i = 0; i < f.pixels(); ++i) std::memcpy(&opaque[i * colors], f.at(i), colors);
    }
    const auto& input = f.alpha ? f.px : opaque;
    // libjxl accepte les valeurs HDR hors de [0, 1], mais exige des échantillons finis.
    if (floating) {
        for (size_t i = 0; i < input.size(); i += sizeof(float)) {
            float value;
            std::memcpy(&value, input.data() + i, sizeof(value));
            if (!std::isfinite(value)) return bad();
        }
    }
    if (!f.exif.empty()) { // boîte « Exif » : l'adresse du bloc TIFF, puis lui
        std::vector<uint8_t> box(4);
        box.insert(box.end(), f.exif.begin(), f.exif.end());
        if (JxlEncoderAddBox(enc.get(), "Exif", box.data(), box.size(), JXL_FALSE) != JXL_ENC_SUCCESS) return bad();
    }
    // boîte « xml » : le paquet XMP
    if (!f.xmp.empty() && JxlEncoderAddBox(enc.get(), "xml ", reinterpret_cast<const uint8_t*>(f.xmp.data()), f.xmp.size(), JXL_FALSE) != JXL_ENC_SUCCESS) return bad();
    if (!f.exif.empty() || !f.xmp.empty()) JxlEncoderCloseBoxes(enc.get());
    if (JxlEncoderAddImageFrame(settings, &format, input.data(), input.size()) != JXL_ENC_SUCCESS) return bad();
    JxlEncoderCloseInput(enc.get());
    std::vector<uint8_t> out(65536);
    size_t used = 0;
    for (;;) {
        uint8_t* next = out.data() + used;
        size_t free = out.size() - used;
        const auto status = JxlEncoderProcessOutput(enc.get(), &next, &free);
        used = out.size() - free;
        if (status == JXL_ENC_SUCCESS) {
            out.resize(used);
            return out;
        }
        if (status != JXL_ENC_NEED_MORE_OUTPUT || out.size() > out.max_size() / 2) return bad();
        out.resize(out.size() * 2);
    }
}

} // namespace img

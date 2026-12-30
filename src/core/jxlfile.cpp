#include "jxlfile.h"
#include "color.h"
#include "parallel.h"
#include "translate.h"

#include <jxl/decode.h>
#include <jxl/encode.h>
#include <jxl/thread_parallel_runner.h>
#include <jxl/version.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <exception>
#include <map>
#include <memory>
#include <mutex>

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
    FlatImage f;
    if (!decodeJxl(data, wholeSink(f), error)) return false;
    out = std::move(f);
    return true;
}

namespace {
// Les pixels que libjxl rend par morceaux de rangées, dans le désordre et de plusieurs fils
struct JxlRows {
    FlatRows rows;
    size_t pixel;
    std::mutex lock;
    bool ok = true;
    std::exception_ptr thrown; // elle ne traverse pas libjxl
    JxlRows(const FlatImage& head, const FlatSink& to) : rows(head, to), pixel(size_t(head.format.pixelBytes())) {}
    static void take(void* self, size_t x, size_t y, size_t n, const void* from) noexcept
    {
        auto& me = *static_cast<JxlRows*>(self);
        const auto held = [&me](const auto& work) {
            const std::lock_guard guard(me.lock);
            if (!me.ok) return;
            try {
                work();
            } catch (...) {
                me.thrown = std::current_exception();
                me.ok = false;
            }
        };
        uint8_t* to = nullptr;
        held([&] { me.ok = (to = me.rows.row(int(y))) != nullptr; });
        if (!to) return;
        std::memcpy(to + x * me.pixel, from, n * me.pixel); // hors du verrou : la bande attend ces pixels pour partir
        held([&] { me.rows.wrote(int(y), int(n)); });
    }
};
} // namespace

namespace {
// Le profil intégré des mêmes couleurs, à la place de celui que libjxl refait sous un nom à lui
std::vector<uint8_t> knownProfile(std::vector<uint8_t> icc)
{
    if (const IccProfilePtr own = IccProfile::parse(icc))
        for (const std::string& id : IccProfile::builtinIds())
            if (const IccProfilePtr p = IccProfile::builtin(id); p && p->space() == own->space() && sameColors(own, p)) return p->bytes();
    return icc;
}
} // namespace

bool decodeJxl(std::span<const uint8_t> data, const FlatSink& to, std::string& error)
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
    FlatImage f; // décrite, sans pixels
    bool converted = false; // écrite dans l'espace de libjxl, qui refait un profil équivalent à celui de l'image
    std::unique_ptr<JxlRows> rows;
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
            converted = !info.uses_original_profile;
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
            if (converted) f.icc = knownProfile(std::move(f.icc));
            break;
        case JXL_DEC_NEED_IMAGE_OUT_BUFFER: {
            // Les tampons d'Imagine ont toujours une composante alpha, même dans une image opaque.
            const auto format = pixels(f.format, true);
            if (rows || !to.begin(f)) return bad();
            rows = std::make_unique<JxlRows>(f, to);
            if (JxlDecoderSetImageOutCallback(dec.get(), &format, JxlRows::take, rows.get()) != JXL_DEC_SUCCESS) return bad();
            break;
        }
        case JXL_DEC_FULL_IMAGE: complete = true; break;
        case JXL_DEC_SUCCESS:
            if (rows && rows->thrown) std::rethrow_exception(rows->thrown);
            if (!complete || !rows || !rows->ok || !rows->rows.finish()) return bad();
            return true;
        default: return bad();
        }
    }
}

namespace {
// libjxl accepte les valeurs HDR hors de [0, 1], mais exige des échantillons finis
bool finite(std::span<const uint8_t> samples, SampleType type)
{
    if (type != SampleType::F32) return true;
    for (size_t i = 0; i + sizeof(float) <= samples.size(); i += sizeof(float)) {
        float value;
        std::memcpy(&value, samples.data() + i, sizeof(value));
        if (!std::isfinite(value)) return false;
    }
    return true;
}

#if JPEGXL_NUMERIC_VERSION >= JPEGXL_COMPUTE_NUMERIC_VERSION(0, 10, 0)
// L'image que libjxl demande par rectangles de 2 048 pixels au plus : les couleurs, puis l'alpha à part
struct JxlSource {
    const FlatBands& bands;
    FlatImage kept; // les rangées du dernier rectangle, entières
    int top = 0, bottom = 0;
    std::map<const void*, std::vector<uint8_t>> lent;
    std::mutex lock;
    bool ok = true;
    std::exception_ptr thrown; // elle ne traverse pas libjxl
    explicit JxlSource(const FlatBands& b) : bands(b) {}

    const void* rectangle(size_t x, size_t y, size_t w, size_t h, bool alpha, size_t* stride) noexcept
    {
        const std::lock_guard guard(lock);
        const PixelFormat f = bands.head.format;
        const size_t channels = size_t(f.channels()), pixel = size_t(f.pixelBytes()), sample = pixel / channels;
        const size_t skip = alpha ? sample * (channels - 1) : 0, unit = alpha ? sample : sample * (channels - 1);
        *stride = w * unit;
        const auto lend = [this](std::vector<uint8_t>&& px) {
            const void* at = px.data();
            lent.emplace(at, std::move(px));
            return at;
        };
        std::vector<uint8_t> px;
        try {
            px.resize(std::max<size_t>(1, w * h * unit));
            if (ok && (int(y) < top || int(y + h) > bottom)) {
                top = int(y) / kFlatBand * kFlatBand;
                bottom = std::min(bands.head.height, (int(y + h) + kFlatBand - 1) / kFlatBand * kFlatBand);
                ok = bands.rows(top, bottom - top, kept);
            }
            if (ok)
                for (size_t j = 0; j < h; ++j) {
                    const uint8_t* from = kept.at((y + j - size_t(top)) * size_t(bands.head.width) + x) + skip;
                    uint8_t* to = px.data() + j * w * unit;
                    for (size_t i = 0; i < w; ++i, from += pixel, to += unit) std::memcpy(to, from, unit);
                }
            ok = ok && finite(px, f.sample);
        } catch (...) { // calcul abandonné, ou plus de mémoire : l'écriture s'arrêtera, après des pixels nuls
            if (!thrown) thrown = std::current_exception();
            ok = false;
        }
        try {
            return px.empty() ? nullptr : lend(std::move(px));
        } catch (...) {
            return nullptr;
        }
    }
    JxlPixelFormat one(uint32_t n) const
    {
        JxlPixelFormat p = pixels(bands.head.format, false);
        p.num_channels = n;
        return p;
    }
    JxlChunkedFrameInputSource input()
    {
        JxlChunkedFrameInputSource s{};
        s.opaque = this;
        s.get_color_channels_pixel_format = [](void* me, JxlPixelFormat* p) { *p = static_cast<JxlSource*>(me)->one(uint32_t(static_cast<JxlSource*>(me)->bands.head.format.colors())); };
        s.get_extra_channel_pixel_format = [](void* me, size_t, JxlPixelFormat* p) { *p = static_cast<JxlSource*>(me)->one(1); };
        s.get_color_channel_data_at = [](void* me, size_t x, size_t y, size_t w, size_t h, size_t* stride) { return static_cast<JxlSource*>(me)->rectangle(x, y, w, h, false, stride); };
        s.get_extra_channel_data_at = [](void* me, size_t, size_t x, size_t y, size_t w, size_t h, size_t* stride) { return static_cast<JxlSource*>(me)->rectangle(x, y, w, h, true, stride); };
        s.release_buffer = [](void* me, const void* p) {
            const std::lock_guard guard(static_cast<JxlSource*>(me)->lock);
            static_cast<JxlSource*>(me)->lent.erase(p);
        };
        return s;
    }
};

// Le fichier écrit, dont libjxl reprend le début à la fin
struct JxlOut {
    JxlSource& source; // en échec, l'écriture s'arrête
    std::vector<uint8_t> bytes;
    size_t at = 0, end = 0;
    JxlEncoderOutputProcessor processor()
    {
        JxlEncoderOutputProcessor p{};
        p.opaque = this;
        p.get_buffer = [](void* self, size_t* size) -> void* {
            auto& me = *static_cast<JxlOut*>(self);
            try {
                if (me.source.ok) {
                    *size = std::max<size_t>(*size, 65536);
                    if (me.bytes.size() < me.at + *size) me.bytes.resize(me.at + *size);
                    return me.bytes.data() + me.at;
                }
            } catch (...) {
                me.source.thrown = std::current_exception();
                me.source.ok = false;
            }
            *size = 0;
            return nullptr;
        };
        p.release_buffer = [](void* self, size_t written) {
            auto& me = *static_cast<JxlOut*>(self);
            me.at += written;
            me.end = std::max(me.end, me.at);
        };
        p.seek = [](void* self, uint64_t position) { static_cast<JxlOut*>(self)->at = size_t(position); };
        p.set_finalized_position = [](void*, uint64_t) {};
        return p;
    }
};
#else
// Une image opaque s'écrit sans sa composante alpha
std::vector<uint8_t> colorsOf(const FlatImage& f)
{
    const size_t stride = size_t(f.format.pixelBytes()), colors = stride / size_t(f.format.channels()) * size_t(f.format.colors());
    std::vector<uint8_t> out(f.pixels() * colors);
    for (size_t i = 0; i < f.pixels(); ++i) std::memcpy(&out[i * colors], f.at(i), colors);
    return out;
}
#endif

// converted : dans l'espace perceptif de libjxl (XYB), au lieu des composantes de l'image
std::vector<uint8_t> encode(const FlatBands& bands, int quality, bool converted, std::string& error)
{
    const FlatImage& f = bands.head;
    const auto bad = [&]() -> std::vector<uint8_t> {
        error = translate("core", "Impossible d’encoder l’image JPEG XL.");
        return {};
    };
    const bool gray = f.format.colors() == 1;
    if ((!gray && f.format.mode != ColorMode::Rgb) || f.width <= 0 || f.height <= 0 || f.width > 300000 || f.height > 300000 ||
        f.pixels() > kMaxPixels || !bands.rows)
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
    info.uses_original_profile = converted ? JXL_FALSE : JXL_TRUE;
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
        float distance = q >= 30 ? .1f + (100 - q) * .09f : (53.f / 3000 * q - 23.f / 20) * q + 25;
        // Dans l'espace de libjxl, la même distance perd un peu plus que dans celui du fichier : la moitié garde ce que la
        // qualité choisie gardait, pour un fichier deux à trois fois plus léger
        if (converted) distance *= .5f;
        if (JxlEncoderSetFrameDistance(settings, distance) != JXL_ENC_SUCCESS) return bad();
    }
    if (!f.exif.empty()) { // boîte « Exif » : l'adresse du bloc TIFF, puis lui
        std::vector<uint8_t> box(4);
        box.insert(box.end(), f.exif.begin(), f.exif.end());
        if (JxlEncoderAddBox(enc.get(), "Exif", box.data(), box.size(), JXL_FALSE) != JXL_ENC_SUCCESS) return bad();
    }
    // boîte « xml » : le paquet XMP
    if (!f.xmp.empty() && JxlEncoderAddBox(enc.get(), "xml ", reinterpret_cast<const uint8_t*>(f.xmp.data()), f.xmp.size(), JXL_FALSE) != JXL_ENC_SUCCESS) return bad();
    if (!f.exif.empty() || !f.xmp.empty()) JxlEncoderCloseBoxes(enc.get());
#if JPEGXL_NUMERIC_VERSION >= JPEGXL_COMPUTE_NUMERIC_VERSION(0, 10, 0)
    JxlSource source(bands);
    JxlOut written{source};
    if (JxlEncoderSetOutputProcessor(enc.get(), written.processor()) != JXL_ENC_SUCCESS) return bad();
    const bool done = JxlEncoderAddChunkedFrame(settings, JXL_TRUE, source.input()) == JXL_ENC_SUCCESS;
    if (source.thrown) std::rethrow_exception(source.thrown);
    if (!done || !source.ok) return bad();
    JxlEncoderCloseInput(enc.get());
    if (JxlEncoderFlushInput(enc.get()) != JXL_ENC_SUCCESS || !source.ok) return bad();
    written.bytes.resize(written.end);
    return std::move(written.bytes);
#else
    // libjxl d'avant 0.10 veut l'image entière
    const FlatImage whole = bands.whole();
    if (whole.px.size() != f.pixels() * f.format.pixelBytes()) return bad();
    const auto format = pixels(f.format, f.alpha);
    std::vector<uint8_t> opaque;
    if (!f.alpha) opaque = colorsOf(whole);
    const auto& input = f.alpha ? whole.px : opaque;
    if (!finite(input, f.format.sample) || JxlEncoderAddImageFrame(settings, &format, input.data(), input.size()) != JXL_ENC_SUCCESS) return bad();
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
#endif
}

// Si une image convertie retrouve les couleurs de ce profil : libjxl ne sait décrire que des primaires et une courbe simple, et les
// autres programmes la rendraient sinon en sRVB. Un pixel suffit à le savoir
bool survives(const std::vector<uint8_t>& icc, PixelFormat format)
{
    if (icc.empty()) return true;
    const IccProfilePtr own = IccProfile::parse(icc);
    FlatImage one, back;
    if (!own || !one.allocate(1, 1, format)) return false;
    one.icc = icc;
    std::string why;
    return decodeJxl(encode(bandsOf(one), 90, true, why), back, why) && sameColors(own, IccProfile::parse(back.icc));
}
} // namespace

std::vector<uint8_t> encodeJxlBands(const FlatBands& bands, int quality, std::string& error)
{
    // Avec perte, libjxl est fait pour son propre espace : à la même qualité, un fichier de moitié et plus fidèle que dans celui de
    // l'image, lu par morceaux au lieu d'être gardé entier. Les flottants, qui peuvent sortir de 0 à 1, gardent leurs composantes
    const PixelFormat format = bands.head.format;
    return encode(bands, quality, quality < 100 && format.sample != SampleType::F32 && survives(bands.head.icc, format), error);
}

std::vector<uint8_t> encodeJxl(const FlatImage& f, int quality, std::string& error)
{
    const bool whole = f.width > 0 && f.height > 0 && f.px.size() == f.pixels() * f.format.pixelBytes();
    return encodeJxlBands(whole ? bandsOf(f) : FlatBands{f.described(), {}}, quality, error);
}

} // namespace img

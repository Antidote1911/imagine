// Le module WebP de Qt est facultatif. En liant ce lecteur à Imagine, les boîtes de fichier,
// les aperçus, l'import en calques et les exportations ont les mêmes capacités partout.
#include "core/exif.h"
#include "core/imagefile.h"
#include "core/parallel.h"
#include "webpformat.h"

#include <QColorSpace>
#include <QIODevice>
#include <QImageIOPlugin>
#include <QVariant>

#include <webp/decode.h>
#include <webp/demux.h>
#include <webp/encode.h>
#include <webp/mux.h>

#include <algorithm>
#include <cstring>
#include <functional>
#include <memory>

namespace {

const auto kWebpXmp = QStringLiteral("XML:com.adobe.xmp");

bool looksLikeWebp(QIODevice* device)
{
    if (!device || !device->isReadable()) return false;
    return imageio::isWebp(device->peek(12));
}

QByteArray chunk(const WebPDemuxer* demux, const char* name)
{
    WebPChunkIterator it{};
    if (!WebPDemuxGetChunk(demux, name, 1, &it)) return {};
    QByteArray bytes;
    if (it.chunk.size <= 16 * 1024 * 1024)
        bytes = QByteArray(reinterpret_cast<const char*>(it.chunk.bytes), static_cast<qsizetype>(it.chunk.size));
    WebPDemuxReleaseChunkIterator(&it);
    return bytes;
}

constexpr double kWebpRead = 0.2; // la part de l'avancement que prend la lecture des rangées

// n rangées RVBA à partir de y, à lire avant l'appel suivant ; nul : arrêter
using WebpRows = std::function<const uint8_t*(int y, int n, int& stride)>;

// Les mêmes octets que WebPEncodeRGBA et WebPEncodeLosslessRGBA, l'image leur étant posée par bandes d'un nombre pair de rangées :
// sans perte, elle est gardée en ARVB ; avec perte, en luminance et chrominance, soit la moitié
bool importRows(WebPPicture& to, bool alpha, const WebpRows& rows)
{
    constexpr int kBand = 256;
    if (!to.use_argb) to.colorspace = alpha ? WEBP_YUV420A : WEBP_YUV420;
    if (!WebPPictureAlloc(&to)) return false;
    for (int y = 0; y < to.height; y += kBand) {
        WebPPicture band;
        if (!WebPPictureInit(&band)) return false;
        const std::unique_ptr<WebPPicture, decltype(&WebPPictureFree)> freed(&band, WebPPictureFree);
        band.use_argb = to.use_argb;
        band.width = to.width;
        band.height = std::min(kBand, to.height - y);
        int stride = 0;
        img::cancellationPoint();
        const uint8_t* from = rows(y, band.height, stride);
        img::progress(kWebpRead * (y + band.height) / to.height);
        if (!from || !WebPPictureImportRGBA(&band, from, stride)) return false;
        const auto copy = [](const auto* src, int srcStride, auto* dst, int dstStride, int w, int n) {
            for (int i = 0; i < n; ++i) std::copy_n(src + ptrdiff_t(i) * srcStride, w, dst + ptrdiff_t(i) * dstStride);
        };
        if (to.use_argb) {
            copy(band.argb, band.argb_stride, to.argb + ptrdiff_t(y) * to.argb_stride, to.argb_stride, to.width, band.height);
            continue;
        }
        const int half = (to.width + 1) / 2, n = (band.height + 1) / 2;
        copy(band.y, band.y_stride, to.y + ptrdiff_t(y) * to.y_stride, to.y_stride, to.width, band.height);
        copy(band.u, band.uv_stride, to.u + ptrdiff_t(y / 2) * to.uv_stride, to.uv_stride, half, n);
        copy(band.v, band.uv_stride, to.v + ptrdiff_t(y / 2) * to.uv_stride, to.uv_stride, half, n);
        if (!alpha) continue;
        uint8_t* a = to.a + ptrdiff_t(y) * to.a_stride;
        if (band.a) copy(band.a, band.a_stride, a, to.a_stride, to.width, band.height);
        else for (int i = 0; i < band.height; ++i) std::fill_n(a + ptrdiff_t(i) * to.a_stride, to.width, uint8_t(255));
    }
    return true;
}

// Le fichier ; vide : refusé
QByteArray encoded(int width, int height, bool alpha, bool lossless, int quality, const QByteArray& profile, const QByteArray& xmp, const std::vector<uint8_t>& exif, const WebpRows& rows)
{
    if (width <= 0 || height <= 0 || width > WEBP_MAX_DIMENSION || height > WEBP_MAX_DIMENSION) return {};
    WebPConfig config;
    WebPPicture picture;
    if (!WebPConfigPreset(&config, WEBP_PRESET_DEFAULT, lossless ? 70.f : static_cast<float>(quality)) || !WebPPictureInit(&picture)) return {}; // 70 : l'effort de WebPEncodeLosslessRGBA
    const std::unique_ptr<WebPPicture, decltype(&WebPPictureFree)> freed(&picture, WebPPictureFree);
    config.lossless = picture.use_argb = lossless;
    picture.width = width;
    picture.height = height;
    WebPMemoryWriter written;
    WebPMemoryWriterInit(&written);
    const std::unique_ptr<WebPMemoryWriter, decltype(&WebPMemoryWriterClear)> cleared(&written, WebPMemoryWriterClear);
    picture.writer = WebPMemoryWrite;
    picture.custom_ptr = &written;
    picture.progress_hook = [](int percent, const WebPPicture*) -> int { // rien ne doit sortir de la bibliothèque par une exception
        img::progress(percent / 100.0);
        return !img::detail::cancelFlag || !img::detail::cancelFlag->load(std::memory_order_relaxed);
    };
    if (!importRows(picture, alpha, rows)) return {};
    const img::ProgressPart part(kWebpRead, 1); // l'image est lue
    if (!WebPEncode(&config, &picture)) return {};
    const auto bytes = [](const WebPData& d) { return QByteArray(reinterpret_cast<const char*>(d.bytes), static_cast<qsizetype>(d.size)); };
    const WebPData image{written.mem, written.size}, icc{reinterpret_cast<const uint8_t*>(profile.constData()), static_cast<size_t>(profile.size())};
    if (profile.isEmpty() && xmp.isEmpty() && exif.empty()) return bytes(image);
    std::unique_ptr<WebPMux, decltype(&WebPMuxDelete)> mux(WebPMuxCreate(&image, 0), WebPMuxDelete);
    if (!mux || (!profile.isEmpty() && WebPMuxSetChunk(mux.get(), "ICCP", &icc, 0) != WEBP_MUX_OK)) return {};
    if (!xmp.isEmpty()) {
        const WebPData packet{reinterpret_cast<const uint8_t*>(xmp.constData()), static_cast<size_t>(xmp.size())};
        if (WebPMuxSetChunk(mux.get(), "XMP ", &packet, 0) != WEBP_MUX_OK) return {};
    }
    if (const WebPData block{exif.data(), exif.size()}; !exif.empty() && WebPMuxSetChunk(mux.get(), "EXIF", &block, 0) != WEBP_MUX_OK) return {};
    WebPData joined{};
    if (WebPMuxAssemble(mux.get(), &joined) != WEBP_MUX_OK) return {};
    const QByteArray out = bytes(joined);
    WebPDataClear(&joined);
    return out;
}

class WebpHandler final : public QImageIOHandler {
public:
    bool canRead() const override
    {
        if (loaded_) return next_ < count_;
        return looksLikeWebp(device());
    }

    bool read(QImage* image) override
    {
        if (!image || !load() || next_ >= count_) return false;
        QImage out;
        if (!allocateImage(size_, pixelFormat_, &out)) return false;
        if (!animated_) {
            if (!WebPDecodeRGBAInto(data_.bytes, data_.size, out.bits(), out.sizeInBytes(), static_cast<int>(out.bytesPerLine()))) return false;
        } else {
            if (!decoder_) decoder_.reset(WebPAnimDecoderNew(&data_, nullptr));
            if (!decoder_) return false;
            if (next_ <= current_) {
                WebPAnimDecoderReset(decoder_.get());
                current_ = -1;
                time_ = 0;
            }
            uint8_t* rgba = nullptr;
            while (current_ < next_) {
                int end = 0;
                if (!WebPAnimDecoderGetNext(decoder_.get(), &rgba, &end)) return false;
                delay_ = end - time_;
                time_ = end;
                ++current_;
            }
            // Le décodeur compose chaque image sur le canevas et réutilise sa mémoire au prochain appel.
            if (!rgba) return false;
            std::memcpy(out.bits(), rgba, out.sizeInBytes());
        }
        if (color_.isValid()) out.setColorSpace(color_);
        if (!xmp_.isEmpty()) out.setText(kWebpXmp, QString::fromUtf8(xmp_));
        current_ = next_++;
        *image = std::move(out);
        return true;
    }

    bool write(const QImage& image) override
    {
        if (image.isNull() || image.width() > WEBP_MAX_DIMENSION || image.height() > WEBP_MAX_DIMENSION || !device()) return false;
        const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
        if (rgba.isNull()) return false;
        // Qualité 100 reste sans perte pour les anciens appels. Un sous-type
        // explicite permet aussi de demander le niveau 100 du mode avec perte.
        const bool lossless = subtype_ == "lossless" || (subtype_.isEmpty() && quality_ == 100);
        const QByteArray photo = QByteArray::fromBase64(image.text(QString::fromLatin1(imageio::kExifKey)).toLatin1());
        const std::vector<uint8_t> exif = !photo.isEmpty() ? std::vector<uint8_t>(photo.begin(), photo.end())
                                                           : img::densityExif(image.text(QString::fromLatin1(imageio::kDensityKey)).toDouble());
        const QByteArray out = encoded(rgba.width(), rgba.height(), rgba.hasAlphaChannel(), lossless, quality_, image.colorSpace().iccProfile(), image.text(kWebpXmp).toUtf8(), exif,
                                       [&rgba](int y, int, int& stride) {
                                           stride = static_cast<int>(rgba.bytesPerLine());
                                           return rgba.constScanLine(y);
                                       });
        return !out.isEmpty() && device()->write(out) == out.size();
    }

    bool supportsOption(ImageOption option) const override
    {
        return option == Size || option == Quality || option == SubType || option == ImageFormat || option == ImageTransformation || (option == Animation && load() && animated_);
    }
    QVariant option(ImageOption option) const override
    {
        if (option == Quality) return quality_;
        if (option == SubType) return subtype_;
        if (!load()) return {};
        if (option == Size) return size_;
        if (option == Animation) return animated_;
        if (option == ImageFormat) return pixelFormat_;
        if (option == ImageTransformation) return int(transform_);
        return {};
    }
    void setOption(ImageOption option, const QVariant& value) override
    {
        if (option == SubType) subtype_ = value.toByteArray();
        if (option == Quality) quality_ = value.toInt() < 0 ? 75 : std::min(value.toInt(), 100);
    }
    int imageCount() const override { return load() ? count_ : 0; }
    int currentImageNumber() const override { return current_; }
    int nextImageDelay() const override { return delay_; }
    int loopCount() const override { return load() && animated_ ? loops_ : 0; }
    bool jumpToNextImage() override { return jumpToImage(current_ + 1); }
    bool jumpToImage(int number) override
    {
        if (!load() || number < 0 || number >= count_) return false;
        next_ = number;
        return true;
    }

private:
    bool load() const
    {
        if (loaded_) return count_ > 0;
        loaded_ = true;
        if (!looksLikeWebp(device())) return false;
        file_ = device()->readAll();
        data_ = {reinterpret_cast<const uint8_t*>(file_.constData()), static_cast<size_t>(file_.size())};
        WebPBitstreamFeatures features{};
        if (WebPGetFeatures(data_.bytes, data_.size, &features) != VP8_STATUS_OK || features.width <= 0 || features.height <= 0 ||
            int64_t(features.width) * features.height > 256LL * 1024 * 1024)
            return false;
        std::unique_ptr<WebPDemuxer, decltype(&WebPDemuxDelete)> demux(WebPDemux(&data_), WebPDemuxDelete);
        if (!demux) return false;
        size_ = QSize(features.width, features.height);
        animated_ = features.has_animation;
        pixelFormat_ = features.has_alpha || animated_ ? QImage::Format_RGBA8888 : QImage::Format_RGBX8888;
        count_ = static_cast<int>(WebPDemuxGetI(demux.get(), WEBP_FF_FRAME_COUNT));
        loops_ = static_cast<int>(WebPDemuxGetI(demux.get(), WEBP_FF_LOOP_COUNT)) - 1;
        const auto icc = chunk(demux.get(), "ICCP");
        if (!icc.isEmpty()) color_ = QColorSpace::fromIccProfile(icc);
        xmp_ = chunk(demux.get(), "XMP ");
        const auto exif = chunk(demux.get(), "EXIF");
        if (!exif.isEmpty()) {
            const auto info = img::readCameraInfo(reinterpret_cast<const uint8_t*>(exif.constData()), static_cast<size_t>(exif.size()));
            static constexpr Transformation transforms[] = {TransformationNone, TransformationMirror, TransformationRotate180, TransformationFlip,
                                                             TransformationFlipAndRotate90, TransformationRotate90, TransformationMirrorAndRotate90, TransformationRotate270};
            if (info.orientation >= 1 && info.orientation <= 8) transform_ = transforms[info.orientation - 1];
        }
        return count_ > 0;
    }

    QByteArray subtype_;
    mutable QByteArray file_, xmp_;
    mutable WebPData data_{};
    mutable QSize size_;
    mutable QColorSpace color_;
    mutable QImage::Format pixelFormat_ = QImage::Format_Invalid;
    mutable Transformation transform_ = TransformationNone;
    mutable int count_ = 0, loops_ = 0;
    mutable bool loaded_ = false, animated_ = false;
    std::unique_ptr<WebPAnimDecoder, decltype(&WebPAnimDecoderDelete)> decoder_{nullptr, WebPAnimDecoderDelete};
    int next_ = 0, current_ = -1, delay_ = 0, time_ = 0, quality_ = 75;
};

} // namespace

namespace imageio {

QByteArray encodeWebp(const img::FlatBands& image, int quality, const QByteArray& xmp, const std::vector<uint8_t>& exif)
{
    const img::FlatImage& f = image.head;
    const bool gray = f.format == img::PixelFormat{img::ColorMode::Grayscale, img::SampleType::U8}; // répété sur les trois composantes
    if (!gray && !f.format.plainRgb8()) return {};
    std::vector<uint8_t> wide;
    img::FlatImage band;
    const int side = quality < 0 ? 75 : std::min(quality, 100);
    return encoded(f.width, f.height, f.alpha, side == 100, side, {reinterpret_cast<const char*>(f.icc.data()), static_cast<qsizetype>(f.icc.size())}, xmp, exif,
                   [&](int y, int n, int& stride) -> const uint8_t* {
                       stride = f.width * 4;
                       if (!image.rows(y, n, band)) return nullptr;
                       if (!gray) return band.px.data();
                       wide.resize(band.pixels() * 4);
                       for (size_t i = 0; i < band.pixels(); ++i) {
                           const uint8_t* from = band.at(i);
                           std::fill_n(&wide[i * 4], 3, from[0]);
                           wide[i * 4 + 3] = from[1];
                       }
                       return wide.data();
                   });
}

struct WebpAnimation::Encoder {
    std::unique_ptr<WebPAnimEncoder, decltype(&WebPAnimEncoderDelete)> webp{nullptr, WebPAnimEncoderDelete};
    WebPConfig config{};
    QSize size;
    bool ok = false;
};

WebpAnimation::WebpAnimation(QSize size) : encoder_(std::make_unique<Encoder>())
{
    WebPAnimEncoderOptions options;
    if (size.isEmpty() || size.width() > kMaxSide || size.height() > kMaxSide || !WebPAnimEncoderOptionsInit(&options) || !WebPConfigInit(&encoder_->config) ||
        !WebPConfigLosslessPreset(&encoder_->config, 6))
        return;
    options.anim_params.loop_count = 0; // sans fin
    encoder_->size = size;
    encoder_->webp.reset(WebPAnimEncoderNew(size.width(), size.height(), &options));
    encoder_->ok = encoder_->webp != nullptr;
}

WebpAnimation::~WebpAnimation() = default;

bool WebpAnimation::add(const QImage& image, int atMs)
{
    Encoder& e = *encoder_;
    const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
    WebPPicture picture;
    if (!e.ok || rgba.size() != e.size || !WebPPictureInit(&picture)) return e.ok = false;
    picture.use_argb = 1;
    picture.width = rgba.width();
    picture.height = rgba.height();
    e.ok = WebPPictureImportRGBA(&picture, rgba.constBits(), static_cast<int>(rgba.bytesPerLine())) && WebPAnimEncoderAdd(e.webp.get(), &picture, atMs, &e.config);
    WebPPictureFree(&picture);
    return e.ok;
}

QByteArray WebpAnimation::finish(int endMs)
{
    Encoder& e = *encoder_;
    WebPData data{};
    QByteArray out;
    if (e.ok && WebPAnimEncoderAdd(e.webp.get(), nullptr, endMs, nullptr) && WebPAnimEncoderAssemble(e.webp.get(), &data))
        out = QByteArray(reinterpret_cast<const char*>(data.bytes), static_cast<qsizetype>(data.size));
    WebPDataClear(&data);
    return out;
}

} // namespace imageio

class ImagineWebpPlugin final : public QImageIOPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QImageIOHandlerFactoryInterface_iid FILE "webp.json")
public:
    Capabilities capabilities(QIODevice* device, const QByteArray& format) const override
    {
        if (format == "webp" || format == imageio::kWebpFormat) return CanRead | CanWrite;
        return format.isEmpty() && looksLikeWebp(device) ? CanRead : Capabilities{};
    }
    QImageIOHandler* create(QIODevice* device, const QByteArray&) const override
    {
        auto* handler = new WebpHandler;
        handler->setDevice(device);
        handler->setFormat("webp");
        return handler;
    }
};

#include "webpplugin.moc"

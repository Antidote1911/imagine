// Le module WebP de Qt est facultatif. En liant ce lecteur à Imagine, les boîtes de fichier,
// les aperçus, l'import en calques et les exportations ont les mêmes capacités partout.
#include "core/exif.h"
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

    // WebPEncodeRGBA et WebPEncodeLosslessRGBA, avec l'avancement (img::progress) et l'abandon (img::CancelScope), dans ce fil
    bool encode(const QImage& rgba, bool lossless, WebPMemoryWriter& to) const
    {
        WebPConfig config;
        WebPPicture picture;
        if (!WebPConfigPreset(&config, WEBP_PRESET_DEFAULT, lossless ? 70 : static_cast<float>(quality_)) || !WebPPictureInit(&picture)) return false;
        const std::unique_ptr<WebPPicture, decltype(&WebPPictureFree)> freed(&picture, WebPPictureFree);
        config.lossless = lossless;
        picture.use_argb = lossless;
        picture.width = rgba.width();
        picture.height = rgba.height();
        picture.writer = WebPMemoryWrite;
        picture.custom_ptr = &to;
        picture.progress_hook = [](int percent, const WebPPicture*) -> int { // rien ne doit sortir de la bibliothèque par une exception
            img::progress(percent / 100.0);
            return !img::detail::cancelFlag || !img::detail::cancelFlag->load(std::memory_order_relaxed);
        };
        return WebPPictureImportRGBA(&picture, rgba.constBits(), static_cast<int>(rgba.bytesPerLine())) && WebPEncode(&config, &picture);
    }

    bool write(const QImage& image) override
    {
        if (image.isNull() || image.width() > WEBP_MAX_DIMENSION || image.height() > WEBP_MAX_DIMENSION || !device()) return false;
        const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
        if (rgba.isNull()) return false;
        // Qualité 100 reste sans perte pour les anciens appels. Un sous-type
        // explicite permet aussi de demander le niveau 100 du mode avec perte.
        const bool lossless = subtype_ == "lossless" || (subtype_.isEmpty() && quality_ == 100);
        WebPMemoryWriter memory;
        WebPMemoryWriterInit(&memory);
        const std::unique_ptr<WebPMemoryWriter, decltype(&WebPMemoryWriterClear)> buffer(&memory, WebPMemoryWriterClear);
        if (!encode(rgba, lossless, memory) || !memory.size) return false;
        const uint8_t* const bytes = memory.mem;
        const size_t n = memory.size;
        const QByteArray profile = image.colorSpace().iccProfile();
        const QByteArray xmp = image.text(kWebpXmp).toUtf8();
        const QByteArray photo = QByteArray::fromBase64(image.text(QString::fromLatin1(imageio::kExifKey)).toLatin1());
        const std::vector<uint8_t> exif = !photo.isEmpty() ? std::vector<uint8_t>(photo.begin(), photo.end())
                                                           : img::densityExif(image.text(QString::fromLatin1(imageio::kDensityKey)).toDouble());
        if (profile.isEmpty() && xmp.isEmpty() && exif.empty()) return writeBytes({bytes, n});
        const WebPData encoded{bytes, n}, icc{reinterpret_cast<const uint8_t*>(profile.constData()), static_cast<size_t>(profile.size())};
        std::unique_ptr<WebPMux, decltype(&WebPMuxDelete)> mux(WebPMuxCreate(&encoded, 0), WebPMuxDelete);
        if (!mux || (!profile.isEmpty() && WebPMuxSetChunk(mux.get(), "ICCP", &icc, 0) != WEBP_MUX_OK)) return false;
        if (!xmp.isEmpty()) {
            const WebPData packet{reinterpret_cast<const uint8_t*>(xmp.constData()), static_cast<size_t>(xmp.size())};
            if (WebPMuxSetChunk(mux.get(), "XMP ", &packet, 0) != WEBP_MUX_OK) return false;
        }
        if (const WebPData block{exif.data(), exif.size()}; !exif.empty() && WebPMuxSetChunk(mux.get(), "EXIF", &block, 0) != WEBP_MUX_OK) return false;
        WebPData joined{};
        if (WebPMuxAssemble(mux.get(), &joined) != WEBP_MUX_OK) return false;
        const bool ok = writeBytes(joined);
        WebPDataClear(&joined);
        return ok;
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
    bool writeBytes(WebPData bytes)
    {
        return device()->write(reinterpret_cast<const char*>(bytes.bytes), static_cast<qint64>(bytes.size)) == static_cast<qint64>(bytes.size);
    }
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

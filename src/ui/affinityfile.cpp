#include "affinityfile.h"

#include "core/colormanage.h"
#include "core/affinity.h"
#include "core/imagefile.h"
#include "core/parallel.h"
#include "session.h"
#include "textrender.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QFile>
#include <QFontMetricsF>
#include <QImageReader>
#include <QThread>

#include <algorithm>
#include <atomic>
#include <memory>
#include <stdexcept>

namespace affinityfile {

namespace {

constexpr qint64 kMaxPixels = 64LL << 20;                // d'une image incorporée ou d'un texte
constexpr size_t kTextTiles = (size_t(512) << 20) / (size_t(img::kTile) * img::kTile * 4);
constexpr uint kStack = 64u << 20;                       // les calques s'imbriquent sur 128 niveaux

// Une image incorporée : ce que Qt lit d'après son contenu (sauf un SVG, qui peut montrer un fichier du disque) et le TIFF
QImage image(const std::vector<uint8_t>& bytes)
{
    if (bytes.size() > size_t{INT_MAX}) return {};
    QByteArray data = QByteArray::fromRawData(reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size()));
    QBuffer buffer(&data);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    const QByteArray format = reader.format();
    if (format.isEmpty() || format.startsWith("svg") || format == "pdf") return {};
    reader.setAutoTransform(false); // la place de l'image tient déjà compte de ses pixels tels quels
    const QSize size = reader.size();
    if (size.isValid() && qint64(size.width()) * size.height() > kMaxPixels) return {};
    return reader.read();
}

double lineHeight(const std::string& family, const std::string& style)
{
    img::CharStyle c;
    c.family = family, c.style = style, c.size = 1000;
    const QFontMetricsF fm(textFont(c, img::TextContent::AntiAlias::Smooth, false));
    const double dpi = fm.fontDpi();
    return dpi > 0 ? (fm.ascent() + fm.descent() + std::max(fm.leading(), 0.0)) / (1000 * dpi / 72) : 0;
}

double textHeight(const img::TextContent& t) { return layoutText(t)->needed; }

std::optional<img::Document> openImage(const std::vector<uint8_t>& bytes)
{
    if (img::isTiff(bytes)) {
        img::FlatImage flat;
        std::string why;
        if (!img::decodeTiff(bytes, flat, why) || flat.pixels() > size_t(kMaxPixels)) return std::nullopt;
        return img::documentFromFlat(flat, Session::tr("Arrière-plan").toStdString(), Session::tr("Calque 0").toStdString());
    }
    const QImage shown = image(bytes);
    if (shown.isNull() || qint64(shown.width()) * shown.height() > kMaxPixels) return std::nullopt;
    return Session::documentFromImage(shown);
}

std::vector<uint8_t> imagePixels(const std::vector<uint8_t>& bytes, uint32_t width, uint32_t height)
{
    const auto starts = [&](std::initializer_list<uint8_t> with) { return bytes.size() >= with.size() && std::equal(with.begin(), with.end(), bytes.begin()); };
    if (!starts({0xFF, 0xD8, 0xFF}) && !starts({0x89, 'P', 'N', 'G'})) return {};
    const QImage shown = image(bytes).convertToFormat(QImage::Format_RGBA8888);
    if (shown.isNull() || shown.width() != qint64(width) || shown.height() != qint64(height)) return {};
    std::vector<uint8_t> out(size_t(width) * height * 4);
    for (int y = 0; y < shown.height(); ++y) std::copy_n(shown.constScanLine(y), size_t(width) * 4, out.data() + size_t(y) * width * 4);
    return out;
}

// Les pixels des calques de texte, dans une mémoire bornée : un texte de trop reste modifiable, sans pixels
bool renderTexts(img::Document& doc, QStringList* warnings, const Wait& wait)
{
    size_t left = kTextTiles;
    int empty = 0;
    for (int i = 0; i < doc.layerCount(); ++i) {
        if (!doc.layers()[static_cast<size_t>(i)].text) continue;
        if (wait && !wait()) return false;
        img::Layer& l = doc.layer(i);
        if (!left || !renderTextLayer(l, kMaxPixels) || l.pixels.allocatedTiles() > left) {
            l.pixels.clear();
            ++empty;
            continue;
        }
        left -= l.pixels.allocatedTiles();
    }
    if (empty && warnings)
        *warnings << QCoreApplication::translate("affinityfile", "Affinity : %n calque(s) de texte au-delà de la mémoire permise, laissé(s) sans pixels jusqu'à une modification.", nullptr, empty);
    return true;
}

} // namespace

bool isSuffix(const QString& suffix)
{
    return std::any_of(std::begin(img::kAffinitySuffixes), std::end(img::kAffinitySuffixes), [&](const char* s) { return suffix == QLatin1String(s); });
}

QStringList patterns()
{
    QStringList out;
    for (const char* s : img::kAffinitySuffixes) out << QStringLiteral("*.") + QLatin1String(s);
    return out;
}

bool matches(const QByteArray& head) { return img::isAffinity(reinterpret_cast<const uint8_t*>(head.constData()), static_cast<size_t>(head.size())); }

QString previewRefusal()
{
    return QCoreApplication::translate("affinityfile", "seul l'aperçu incorporé de ce fichier Affinity a pu être lu ; ouvrez-le par Fichier › Ouvrir… ou exportez un PSD ou un PNG depuis Affinity");
}

bool decode(const QByteArray& bytes, img::Document& doc, QString& error, QStringList* warnings, const Wait& wait)
{
    img::AffinityResult result;
    std::atomic<bool> cancel{false};
    bool memory = false;
    const std::unique_ptr<QThread> worker(QThread::create(img::withColorSettings([&] {
        const img::CancelScope scope(&cancel);
        try {
            result = img::readAffinity(reinterpret_cast<const uint8_t*>(bytes.constData()), static_cast<size_t>(bytes.size()), {openImage, imagePixels, lineHeight, textHeight});
        } catch (const img::Cancelled&) {
        } catch (const std::bad_alloc&) {
            memory = true;
        } catch (const std::length_error&) {
            memory = true;
        } catch (const std::exception& e) { // rien ne doit sortir du fil : le programme s'arrêterait
            result.ok = false;
            result.error = e.what();
        }
    })));
    worker->setStackSize(kStack);
    worker->start();
    while (!worker->wait(wait ? 30 : ULONG_MAX))
        if (wait && !cancel && !wait()) cancel = true;
    if (cancel) return false;
    if (!result.ok) {
        error = memory ? QCoreApplication::translate("affinityfile", "Mémoire insuffisante pour ouvrir ce document Affinity.") : QString::fromStdString(result.error);
        return false;
    }
    if (warnings)
        for (const std::string& w : result.warnings) *warnings << QString::fromStdString(w);
    if (!renderTexts(result.doc, warnings, wait)) return false;
    doc = std::move(result.doc);
    doc.sourceReadOnly = true;
    doc.previewOnly = result.preview;
    return true;
}

bool read(const QString& path, img::Document& doc, QString& error, QStringList* warnings, const Wait& wait)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return false;
    }
    return decode(file.readAll(), doc, error, warnings, wait);
}

} // namespace affinityfile

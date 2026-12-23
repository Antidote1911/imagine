#include "psdfiles.h"
#include "imageio.h"
#include "preferences.h"
#include "session.h"

#include "core/xmp.h"
#include "core/fileformat.h"
#include "core/geometry.h"
#include "core/pdfimport.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QSaveFile>

namespace psdfiles {

namespace {

// Image du document entier en petit (160 px au plus, sur du blanc), comme celle de PhotoCraft
img::PsdWriteOptions::Thumbnail thumbnail(const img::Document& doc)
{
    constexpr int kSide = 160;
    const QImage image = imageio::filePreview(doc, kSide).convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    if (image.isNull()) return {};
    QImage opaque(image.size(), QImage::Format_RGB32);
    for (int y = 0; y < image.height(); ++y) {
        const uchar* p = image.constScanLine(y);
        QRgb* o = reinterpret_cast<QRgb*>(opaque.scanLine(y));
        for (int x = 0; x < image.width(); ++x, p += 4) o[x] = qRgb(p[0] + 255 - p[3], p[1] + 255 - p[3], p[2] + 255 - p[3]);
    }
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    if (!opaque.save(&buffer, "JPEG", 85)) return {};
    return {{bytes.begin(), bytes.end()}, opaque.width(), opaque.height()};
}

// Contenu d'un objet dynamique : document d'Imagine, PDF ou image
std::optional<img::Document> openContents(const std::string&, const std::vector<uint8_t>& bytes)
{
    img::Document doc(1, 1);
    std::string error;
    if (bytes.size() > size_t{INT_MAX}) return std::nullopt;
    if (img::decodeDocument(bytes.data(), bytes.size(), doc, error)) return doc;
    if (img::isPdf(bytes.data(), bytes.size())) {
        const Preferences prefs = Preferences::load();
        img::PdfImportOptions options;
        options.dpi = prefs.pdfDpi;
        options.firstPage = options.lastPage = 1; // un objet dynamique montre une page
        img::PdfImportResult r = img::importPdf(bytes.data(), bytes.size(), options);
        if (!r.error.empty() || r.cancelled) return std::nullopt;
        return std::move(r.doc);
    }
    QByteArray data = QByteArray::fromRawData(reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size()));
    if (imageio::svgRefused(data)) return std::nullopt;
    QBuffer buffer(&data);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    reader.setAutoTransform(true);
    const QImage image = reader.read();
    if (image.isNull()) return std::nullopt;
    return Session::documentFromImage(image);
}

void tell(QStringList* notes, const std::vector<std::string>& warnings)
{
    if (notes)
        for (const std::string& w : warnings) *notes << QString::fromStdString(w);
}

} // namespace

img::PsdReadOptions layerReadOptions()
{
    img::PsdReadOptions options;
    options.openContents = openContents;
    return options;
}

QStringList patterns() { return {QStringLiteral("*.psd"), QStringLiteral("*.psb"), QStringLiteral("*.psdt")}; }

bool isSuffix(const QString& suffix) { return suffix == QLatin1String("psd") || suffix == QLatin1String("psb") || suffix == QLatin1String("psdt"); }

bool matches(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return false;
    const QByteArray head = file.peek(26);
    return img::isPsd({reinterpret_cast<const uint8_t*>(head.constData()), static_cast<size_t>(head.size())});
}

bool read(const QString& path, img::Document& doc, QString& error, QStringList* notes)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return false;
    }
    const QDateTime modified = file.fileTime(QFileDevice::FileModificationTime);
    const QDateTime metadata = file.fileTime(QFileDevice::FileMetadataChangeTime);
    const QByteArray data = file.readAll();
    if (data.size() != file.size()) {
        error = file.errorString();
        return false;
    }
    auto options = layerReadOptions();
    options.keepMerged = modified == file.fileTime(QFileDevice::FileModificationTime) && metadata == file.fileTime(QFileDevice::FileMetadataChangeTime);
    std::string why;
    std::vector<std::string> warnings;
    if (!img::readPsd({reinterpret_cast<const uint8_t*>(data.constData()), static_cast<size_t>(data.size())}, doc, why, &warnings, options)) {
        error = QString::fromStdString(why);
        return false;
    }
    doc.xmp = img::psdXmp(doc);
    doc.info = img::readFileInfo(doc.xmp);
    doc.gps = img::psdGps(doc);
    doc.camera = img::psdCamera(doc);
    tell(notes, warnings);
    return true;
}

bool write(const QString& path, const img::Document& doc, QString& error, QStringList* notes, std::optional<bool> maximize, bool embedProfile,
           std::optional<bool> preview, std::optional<bool> big)
{
    img::PsdWriteOptions options;
    options.big = big.value_or(QFileInfo(path).suffix().toLower() == QLatin1String("psb"));
    const Preferences prefs = Preferences::load();
    options.embedProfile = embedProfile;
    options.maximizeCompatibility = maximize.value_or(prefs.maximizePsd != 1);
    if (preview.value_or(prefs.imagePreviews != 1)) options.thumbnail = thumbnail(doc);
    // Le paquet du fichier d'origine, avec les seuls champs que Fichier › Informations a changés
    options.xmp = img::documentXmp(doc);
    std::string why;
    std::vector<std::string> warnings;
    const std::vector<uint8_t> bytes = img::writePsd(doc, why, &warnings, options);
    if (bytes.empty()) {
        error = QString::fromStdString(why);
        return false;
    }
    QSaveFile out(path);
    const auto size = static_cast<qint64>(bytes.size());
    if (!out.open(QIODevice::WriteOnly) || out.write(reinterpret_cast<const char*>(bytes.data()), size) != size || !out.commit()) {
        error = out.errorString();
        return false;
    }
    tell(notes, warnings);
    return true;
}

std::optional<img::Document> layerDocument(const img::Document& doc, int layer, bool trim)
{
    if (layer < 0 || layer >= doc.layerCount()) return std::nullopt;
    img::Document one = doc;
    std::vector<img::Layer> kept;
    const int start = doc.subtreeStart(layer);
    for (int i = 0; i < doc.layerCount(); ++i) {
        bool parent = false;
        for (int p = doc.parentOf(layer); p >= 0 && !parent; p = doc.parentOf(p)) parent = i == p;
        if (!parent && (i < start || i > layer)) continue;
        img::Layer l = doc.layer(i);
        if (parent || i == layer) l.visible = true, l.clipped = false;
        kept.push_back(std::move(l));
    }
    one.restore(std::move(kept), layer - start);
    one.comps = {};
    if (trim) {
        std::vector<uint8_t> row(static_cast<size_t>(one.width()) * 4);
        int x0 = one.width(), y0 = -1, x1 = 0, y1 = 0;
        for (int y = 0; y < one.height(); ++y) {
            one.composite({0, y, one.width(), 1}, row.data(), static_cast<std::ptrdiff_t>(row.size()));
            for (int x = 0; x < one.width(); ++x)
                if (row[static_cast<size_t>(x) * 4 + 3]) {
                    x0 = std::min(x0, x), x1 = std::max(x1, x + 1), y1 = y + 1;
                    if (y0 < 0) y0 = y;
                }
        }
        if (y0 < 0) return std::nullopt;
        img::cropDocument(one, {x0, y0, x1 - x0, y1 - y0}, true);
    }
    return one;
}

} // namespace psdfiles

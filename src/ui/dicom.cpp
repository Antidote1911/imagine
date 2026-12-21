#include "dicom.h"
#include "session.h"

#include "core/imagefile.h"
#include "core/rastercodecs.h"
#include "core/smartobject.h"

#include <QCollator>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QLocale>

#include <algorithm>

namespace dicom {
namespace {

QString tr(const char* text) { return QCoreApplication::translate("dicom", text); }

struct Stack {
    std::vector<img::Document> images;
    int width = 0, height = 0;
    uint64_t tiledPixels = 0;
    bool rgb = false, deep = false;

    bool append(const std::vector<uint8_t>& data, QString& error, const std::function<bool(double)>& progress)
    {
        img::RasterImage raster;
        std::string why;
        const bool ok = img::decodeDicom(data, raster, why, [&](size_t index, size_t count) {
            if (progress && !progress(double(index) / double(count))) return false;
            // Une série de petites images peut occuper bien plus que sa taille sur disque.
            // Compter les tuiles entières dans la limite de pixels des formats raster.
            const auto padded = [](int side) { return uint64_t((side + img::kTile - 1) / img::kTile) * img::kTile; };
            const auto pixels = padded(raster.width) * padded(raster.height);
            constexpr uint64_t limit = uint64_t{1} << 30;
            if (count - index > (limit - tiledPixels) / pixels) {
                error = tr("La série DICOM est trop volumineuse pour un seul document.");
                return false;
            }
            img::FlatImage flat;
            if (!img::rasterToFlat(img::RasterFormat::Dicom, raster, flat, why)) return false;
            tiledPixels += pixels;
            width = std::max(width, flat.width);
            height = std::max(height, flat.height);
            rgb |= flat.format.mode == img::ColorMode::Rgb;
            deep |= flat.format.sample == img::SampleType::U16;
            images.push_back(img::documentFromFlat(flat, Session::tr("Arrière-plan").toStdString(), {}));
            return true;
        });
        if (!ok && !why.empty()) error = QString::fromStdString(why);
        return ok;
    }

    bool finish(img::Document& doc, QString& error, bool folder)
    {
        if (images.empty()) {
            error = tr("Ce dossier ne contient aucune image DICOM.");
            return false;
        }
        if (!folder && images.size() == 1) {
            doc = std::move(images.front());
            return true;
        }
        img::Document stack(width, height);
        stack.color.format = {rgb ? img::ColorMode::Rgb : img::ColorMode::Grayscale,
                              deep ? img::SampleType::U16 : img::SampleType::U8};
        const auto host = stack.color.format.plainRgb8() ? nullptr : std::make_shared<const img::DocumentColor>(stack.color);
        // Aucun nom de fichier ou attribut du patient dans les noms de calques.
        for (size_t i = images.size(); i > 0; --i) {
            auto& image = images[i - 1];
            const int layer = stack.addLayer(tr("Image %1").arg(i).toStdString());
            stack.layer(layer).pixels = image.color.format == stack.color.format
                ? std::move(image.layer(0).pixels) : img::flattenedFor(image, host);
        }
        stack.setActive(stack.layerCount() - 1);
        doc = std::move(stack);
        return true;
    }
};

} // namespace

bool read(const std::vector<uint8_t>& data, img::Document& doc, QString& error)
{
    error.clear();
    Stack stack;
    return stack.append(data, error, {}) && stack.finish(doc, error, false);
}

bool readFolder(const QString& path, img::Document& doc, QString& error, const std::function<bool(double)>& progress)
{
    error.clear();
    QDir dir(path);
    if (path.isEmpty() || !dir.exists() || !dir.isReadable()) {
        error = tr("Impossible de lire le dossier DICOM.");
        return false;
    }
    auto files = dir.entryInfoList(QDir::Files, QDir::Name);
    QCollator collator(QLocale::English);
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::stable_sort(files.begin(), files.end(), [&](const QFileInfo& a, const QFileInfo& b) {
        return collator.compare(a.fileName(), b.fileName()) < 0;
    });
    Stack stack;
    for (qsizetype i = 0; i < files.size(); ++i) {
        if (progress && !progress(double(i) / files.size())) return false;
        const auto& info = files[i];
        const bool named = img::rasterFormatForSuffix(info.suffix().toLower().toStdString()) == img::RasterFormat::Dicom;
        if (!named && (!info.suffix().isEmpty() || !info.fileName().compare(QStringLiteral("DICOMDIR"), Qt::CaseInsensitive))) continue;
        QFile file(info.filePath());
        const auto failure = [&](const QString& why) {
            error = tr("Impossible de lire « %1 ».\n%2").arg(info.fileName(), why);
            return false;
        };
        if (!file.open(QIODevice::ReadOnly)) return failure(file.errorString());
        if (!named && file.peek(132).mid(128, 4) != "DICM") continue;
        const qint64 size = file.size();
        if (size < 0 || size > (qint64{8} << 30)) return failure(tr("Taille de fichier DICOM invalide."));
        std::vector<uint8_t> data(static_cast<size_t>(size));
        if (file.read(reinterpret_cast<char*>(data.data()), size) != size) return failure(file.errorString());
        if (!stack.append(data, error, [&](double f) { return !progress || progress((double(i) + f) / files.size()); }))
            return error.isEmpty() ? false : failure(error);
    }
    if (progress && !progress(1.0)) return false;
    return stack.finish(doc, error, true);
}

} // namespace dicom

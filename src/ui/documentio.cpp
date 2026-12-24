#include "documentio.h"

#include "affinityfile.h"
#include "core/fileformat.h"
#include "core/pdfimport.h"
#include "core/postscript.h"
#include "core/pdn.h"
#include "core/xcf.h"
#include "core/xmp.h"
#include "filebands.h"
#include "fileinfodialog.h"
#include "krafile.h"
#include "orafile.h"
#include "psdfiles.h"
#include "session.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QSaveFile>

namespace documentio {

static const char* const kNativeSuffix = "imagine";

std::optional<bool> readLayered(const QString& path, const QString& format, img::Document& doc, QString& error, QStringList& notes, const std::function<bool()>& wait)
{
    if (format == QLatin1String(kNativeSuffix) || (format.isEmpty() && QFileInfo(path).suffix().toLower() == QLatin1String(kNativeSuffix)))
        return Session::readNative(path, doc, error);
    if (psdfiles::isSuffix(format) || (format.isEmpty() && psdfiles::matches(path))) return psdfiles::read(path, doc, error, &notes);
    enum class Kind { None, Ora, Kra, Xcf, Pdn, Affinity };
    const Kind kind = [&] { // par l'extension choisie ou le contenu
        if (orafile::isSuffix(format)) return Kind::Ora;
        if (krafile::isSuffix(format)) return Kind::Kra;
        if (format == QLatin1String("xcf")) return Kind::Xcf;
        if (format == QLatin1String("pdn")) return Kind::Pdn;
        if (affinityfile::isSuffix(format)) return Kind::Affinity;
        QFile f(path);
        if (!format.isEmpty() || !f.open(QIODevice::ReadOnly)) return Kind::None;
        const QByteArray head = f.peek(512);
        if (affinityfile::matches(head)) return Kind::Affinity;
        if (orafile::matches(head)) return Kind::Ora;
        if (krafile::matches(head)) return Kind::Kra;
        const std::vector<uint8_t> bytes(head.begin(), head.begin() + std::min<qsizetype>(head.size(), 16));
        if (img::isXcf(bytes) || img::isGzippedXcf(QFileInfo(path).fileName().toStdString(), bytes)) return Kind::Xcf;
        if (img::isPdn(bytes)) return Kind::Pdn;
        // Abîmé ou d'un autre logiciel : le lecteur Affinity dit pourquoi, sauf pour une image mal nommée
        return affinityfile::isSuffix(QFileInfo(path).suffix().toLower()) && QImageReader::imageFormat(path).isEmpty() ? Kind::Affinity : Kind::None;
    }();
    if (kind == Kind::None) return std::nullopt;
    if (kind == Kind::Ora) return orafile::read(path, doc, error, &notes);
    if (kind == Kind::Kra) return krafile::read(path, doc, error, &notes);
    if (kind == Kind::Affinity) return affinityfile::read(path, doc, error, &notes, wait);
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return false;
    }
    const QByteArray data = file.readAll();
    const std::vector<uint8_t> bytes(data.begin(), data.end());
    std::string why;
    std::vector<std::string> said;
    const bool ok = kind == Kind::Xcf ? img::readXcf(bytes, doc, why, &said) : img::readPdn(bytes, doc, why, &said);
    if (!ok) error = QString::fromStdString(why);
    for (const std::string& n : said) notes << QString::fromStdString(n);
    return ok;
}

static const uint8_t* data(const QByteArray& bytes) { return reinterpret_cast<const uint8_t*>(bytes.constData()); }

std::optional<bool> pdfBytes(const QString& path, const QString& format, QByteArray& bytes, QString& error)
{
    const QString suffix = format.isEmpty() ? QFileInfo(path).suffix().toLower() : format;
    QFile file(path);
    const bool opened = file.open(QIODevice::ReadOnly);
    const bool pdf = suffix == QLatin1String("pdf"), postScript = suffix == QLatin1String("eps"), illustrator = suffix == QLatin1String("ai");
    // Le contenu l'emporte sur l'extension, sauf pour « Ouvrir sous » un autre format. Un programme PostScript qui n'est ni un
    // EPS ni un fichier d'Illustrator ne s'ouvre que sous le nom d'un des deux
    if (!pdf && !postScript && !illustrator) {
        if (!format.isEmpty() || !opened) return std::nullopt;
        const QByteArray head = file.peek(300 << 10); // la limite des commentaires d'en-tête d'un EPS
        if (!head.startsWith("%PDF-") && !img::isEps(data(head), static_cast<size_t>(head.size()))) return std::nullopt;
    }
    if (!opened) {
        error = file.errorString();
        return false;
    }
    bytes = file.readAll();
    const auto size = static_cast<size_t>(bytes.size());
    if (format != QLatin1String("eps") && img::isPdf(data(bytes), size)) return true;
    if (format != QLatin1String("pdf") && (postScript || illustrator ? img::isPostScript(data(bytes), size) : img::isEps(data(bytes), size))) return true;
    if (QImageReader(path).canRead()) return std::nullopt; // une image mal nommée
    error = postScript    ? QCoreApplication::translate("MainWindow", "Ce fichier n'est pas un EPS.")
            : illustrator ? QCoreApplication::translate("MainWindow", "Ce fichier Illustrator ne contient ni PDF ni PostScript.")
                          : QCoreApplication::translate("MainWindow", "Ce fichier n'est pas un PDF.");
    return false;
}

img::PdfImportResult readPages(const QByteArray& bytes, const img::PdfImportOptions& options, const std::function<bool(float)>& progress)
{
    const auto size = static_cast<size_t>(bytes.size());
    return img::isPostScript(data(bytes), size) ? img::importEps(data(bytes), size, options, progress) : img::importPdf(data(bytes), size, options, progress);
}

bool readImage(const QString& path, const QString& format, img::Document& doc, QString& error, QStringList& notes, bool asStored)
{
    QImage image;
    if (!imageio::read(path, format.toLatin1(), doc, error, &image, &notes, asStored)) return false;
    readFileMetadata(path, image, doc);
    return true;
}

static bool encodeTo(const img::FileSink& sink, const img::Document& doc, const QString& suffix, const imageio::WriteOptions& options, const img::Document& source,
                     QString& error, QStringList* notes)
{
    // Fichier › Informations et le reste du paquet du fichier d'origine : segment APP1 du JPEG, bloc iTXt du PNG. Ils se
    // placent dans les premiers octets : l'en-tête JFIF du JPEG, le bloc IHDR du PNG
    const bool jpeg = suffix == QLatin1String("jpg") || suffix == QLatin1String("jpeg");
    if (!jpeg && suffix != QLatin1String("png")) return imageio::writeTo(sink, doc, suffix, options, error, notes);
    filebands::HeadEditor head(sink, jpeg ? 64 : 33, [&](const QByteArray& start) {
        return jpeg ? jpegWithDocumentXmp(start, source, &error) : pngWithXmp(start, QByteArray::fromStdString(img::documentXmp(source)));
    });
    return imageio::writeTo(head.sink(), doc, suffix, options, error, notes) && head.finish();
}

QByteArray encodeImage(const img::Document& doc, const QString& suffix, const imageio::WriteOptions& options, const img::Document& source, QString& error, QStringList* notes)
{
    QByteArray bytes;
    if (!encodeTo(filebands::memorySink(bytes), doc, suffix, options, source, error, notes)) return {};
    return bytes;
}

bool saveImage(const QString& path, const img::Document& doc, const QString& suffix, const imageio::WriteOptions& options, const img::Document& source, QString& error,
               QStringList* notes)
{
    return filebands::save(path, error, [&](const img::FileSink& sink) { return encodeTo(sink, doc, suffix, options, source, error, notes); });
}

bool writeBytes(const QString& path, const QByteArray& bytes, QString& error)
{
    QSaveFile out(path);
    if (out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() && out.commit()) return true;
    error = out.errorString();
    return false;
}

} // namespace documentio

#include "documentio.h"

#include "affinityfile.h"
#include "canvaswidget.h"
#include "core/exif.h"
#include "core/fileformat.h"
#include "core/pdfimport.h"
#include "core/postscript.h"
#include "core/pdn.h"
#include "core/psd/psd.h"
#include "core/smartobject.h"
#include "core/video.h"
#include "core/xcf.h"
#include "core/xmp.h"
#include "filebands.h"
#include "fileinfodialog.h"
#include "footage.h"
#include "krafile.h"
#include "orafile.h"
#include "pdfsave.h"
#include "psdfiles.h"
#include "rawbytes.h"
#include "rawopen.h"
#include "session.h"

#include <QElapsedTimer>
#include <QApplication>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QGlyphRun>
#include <QImageReader>
#include <QPainterPath>
#include <QProgressDialog>
#include <QRawFont>
#include <QSaveFile>
#include <QTextLayout>
#include <QThread>
#include <QTransform>

#include <climits>
#include <algorithm>
#include <chrono>
#include <future>
#include <map>
#include <memory>
#include <system_error>
#include <thread>

namespace documentio {

static const char* const kNativeSuffix = "imagine";

std::optional<bool> readLayered(const QString& path, const QString& format, img::Document& doc, QString& error, QStringList& notes, const std::function<bool()>& wait)
{
    if (const auto layout = rawbytes::layout(format)) return rawbytes::read(path, *layout, doc, error);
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

// La police du système la plus proche d'un nom PostScript ; Qt choisit pour les familles absentes, dans le même genre
static QRawFont nearestFont(const std::string& postScriptName)
{
    const auto [name, styleName] = img::fontOfPostScript(postScriptName);
    const QString family = QString::fromStdString(name), style = QString::fromStdString(styleName), all = family + style;
    const auto has = [&](std::initializer_list<const char*> words) {
        return std::ranges::any_of(words, [&](const char* w) { return all.contains(QLatin1String(w), Qt::CaseInsensitive); });
    };
    // Les polices Symbol du système rangent leurs dessins sous des lettres latines : le grec se prend dans une police de texte
    const bool symbol = family == QLatin1String("Symbol");
    QFont f(symbol ? QStringLiteral("Times") : family);
    if (has({"Courier", "Mono", "Typewriter", "Consol"})) f.setStyleHint(QFont::Monospace);
    else if (has({"Times", "Symbol", "Serif", "Roman", "Garamond", "Georgia", "Palatino", "Bookman", "Schoolbook", "Minion", "Caslon", "Baskerville"}) && !has({"Sans"}))
        f.setStyleHint(QFont::Serif);
    else f.setStyleHint(QFont::SansSerif);
    f.setWeight(has({"Black", "Heavy"}) ? QFont::Black : has({"Semi", "Demi"}) ? QFont::DemiBold : has({"Bold"}) ? QFont::Bold : has({"Light", "Thin"}) ? QFont::Light : QFont::Normal);
    f.setItalic(has({"Italic", "Oblique"}) || styleName.ends_with("It"));
    f.setPixelSize(1000);
    f.setHintingPreference(QFont::PreferNoHinting);
    return QRawFont::fromFont(f);
}

static img::ReplacementFont replacementFonts()
{
    // Un QRawFont reste dans le fil qui l'a créé : celui de la lecture, qui les garde jusqu'à sa fin
    return [known = std::make_shared<std::map<std::string, QRawFont>>()](const std::string& name, char32_t c) -> std::optional<img::ReplacementGlyph> {
        auto it = known->find(name);
        if (it == known->end()) it = known->emplace(name, nearestFont(name)).first;
        QRawFont raw = it->second;
        if (!raw.isValid()) return std::nullopt;
        // D050000L range les symboles aux positions PostScript. Sans elle, rechercher le caractère Unicode
        // dans une police du système, jamais la lettre latine qui porte le même numéro dans StandardEncoding.
        if (raw.familyName() == QLatin1String("D050000L") && !raw.supportsCharacter(c))
            if (const auto code = img::ps::dingbatsCode(c); code && raw.supportsCharacter(code)) c = code;
        if (!raw.supportsCharacter(c)) {
            // Une police du système qui a ce caractère (grec et signes de Symbol)
            const std::string other = name + '\n' + std::to_string(uint32_t{c});
            const auto more = known->find(other);
            if (more != known->end()) raw = more->second;
            else {
                QFont serif(QStringLiteral("Times"));
                serif.setStyleHint(QFont::Serif);
                serif.setPixelSize(1000);
                QTextLayout line(QString::fromUcs4(&c, 1), serif);
                line.beginLayout();
                line.createLine();
                line.endLayout();
                const auto runs = line.glyphRuns();
                raw = runs.isEmpty() ? QRawFont() : runs.first().rawFont();
                known->emplace(other, raw);
            }
            if (!raw.isValid() || !raw.supportsCharacter(c)) return std::nullopt;
        }
        const auto glyphs = raw.glyphIndexesForString(QString::fromUcs4(&c, 1));
        if (glyphs.isEmpty() || glyphs.first() == 0) return std::nullopt;
        const double em = raw.pixelSize();
        img::ReplacementGlyph g;
        std::vector<img::PdfPath> paths;
        addPdfPath(paths, QTransform::fromScale(1 / em, -1 / em).map(raw.pathForGlyph(glyphs.first())), {});
        if (!paths.empty()) g.path = std::move(paths.front().elements);
        const auto advances = raw.advancesForGlyphIndexes({glyphs.first()}, QRawFont::UseDesignMetrics);
        g.width = advances.isEmpty() ? 0.5 : advances.first().x() / em;
        return g;
    };
}

img::PdfImportResult readPages(const QByteArray& bytes, const img::PdfImportOptions& options, const std::function<bool(float)>& progress)
{
    const auto size = static_cast<size_t>(bytes.size());
    if (!img::isPostScript(data(bytes), size)) return img::importPdf(data(bytes), size, options, progress);
    img::PdfImportOptions with = options;
    if (!with.fonts) with.fonts = replacementFonts();
    return img::importEps(data(bytes), size, with, progress);
}

bool readImage(const QString& path, const QString& format, img::Document& doc, QString& error, QStringList& notes, bool asStored, bool svgPage)
{
    QImage image;
    if (!imageio::read(path, format.toLatin1(), doc, error, &image, &notes, asStored, svgPage)) return false;
    readFileMetadata(path, image, doc, &notes);
    return true;
}

QString lostXmp(const img::Document& doc)
{
    if (!img::xmpReplaced(doc)) return {};
    return QCoreApplication::translate("MainWindow", "Les métadonnées XMP d'origine, mal formées, ne sont pas gardées : seuls les champs d'Informations sont écrits.");
}

static bool encodeTo(const img::FileSink& sink, const img::Document& doc, const QString& suffix, const imageio::WriteOptions& options, const img::Document& source,
                     QString& error, QStringList* notes)
{
    // Fichier › Informations et le reste du paquet du fichier d'origine : segment APP1 du JPEG, bloc iTXt du PNG. Ils se
    // placent dans les premiers octets : l'en-tête JFIF du JPEG, le bloc IHDR du PNG
    const bool jpeg = suffix == QLatin1String("jpg") || suffix == QLatin1String("jpeg");
    imageio::WriteOptions with = options;
    const bool webp = suffix == QLatin1String("webp");
    const bool tiff = suffix == QLatin1String("tif") || suffix == QLatin1String("tiff");
    const bool boxes = suffix == QLatin1String("jxl") || suffix == QLatin1String("jp2") || suffix == QLatin1String("avif"); // sans autre champ pour la résolution
    if (jpeg || webp || tiff || boxes) with.exif = documentExif(source, doc.width(), doc.height(), webp || boxes || doc.color.format.mode == img::ColorMode::Cmyk);
    constexpr qsizetype kSegment = 65535 - 8; // un seul segment JPEG : sans les notes du fabricant s'il le faut
    if (jpeg && with.exif.size() > kSegment) {
        img::ExifFields fields = img::exifFields({reinterpret_cast<const uint8_t*>(with.exif.constData()), static_cast<size_t>(with.exif.size())});
        std::erase_if(fields.photo, [](const img::ExifField& f) { return f.tag == 37500; });
        const std::vector<uint8_t> less = img::exifBlock(fields);
        with.exif = static_cast<qsizetype>(less.size()) > kSegment ? QByteArray() : QByteArray(reinterpret_cast<const char*>(less.data()), static_cast<qsizetype>(less.size()));
    }
    // Le paquet XMP d'origine que le fichier n'aura pas : à dire, plutôt que de le perdre en silence
    if (notes) {
        if (const QString lost = lostXmp(source); !lost.isEmpty())
            *notes << lost;
        else if (jpeg && !jpegKeepsXmp(source))
            *notes << QCoreApplication::translate("MainWindow", "Les métadonnées XMP d'origine sont trop longues pour un JPEG : seuls les champs d'Informations sont écrits.");
    }
    if (!jpeg && suffix != QLatin1String("png")) return imageio::writeTo(sink, doc, suffix, with, error, notes);
    filebands::HeadEditor head(sink, jpeg ? 64 : 33, [&](const QByteArray& start) {
        if (jpeg) return jpegWithExif(jpegWithDocumentXmp(start, source, &error), with.exif);
        // Une image en relief garde aussi la place de ses deux vues (PhotoCraft #6063)
        return pngWithXmp(pngWithExif(pngWithStereo(pngWithTexts(start, source), source.pngStereo), documentExif(source, doc.width(), doc.height())),
                          QByteArray::fromStdString(img::documentXmp(source)));
    });
    return imageio::writeTo(head.sink(), doc, suffix, with, error, notes) && head.finish();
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
    if (out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size()) {
        if (!filebands::mayReplace(error)) return false;
        filebands::keepAttributes(path, out.handle());
        if (out.commit()) {
            error = filebands::folderNotice(path);
            return true;
        }
    }
    error = out.errorString();
    return false;
}

QString keptOriginal(const Session* s, const QString& path)
{
    if (beforeOverwrite && QThread::isMainThread()) beforeOverwrite();
    const QFileInfo file(path);
    if (!file.exists()) return {};
    const QString name = file.fileName();
    if (rawio::isRawFile(path))
        return QCoreApplication::translate("MainWindow", "« %1 » est une photo RAW, qu'Imagine ne remplace pas. Enregistrez dans un autre fichier.").arg(name);
    if (!s) return {};
    if (!s->path().isEmpty() && file == QFileInfo(s->path()))
        return QCoreApplication::translate("MainWindow", "« %1 » est le fichier du document : choisissez un autre dossier pour la copie.").arg(name);
    const auto source = [&](const std::string& stored) {
        if (stored.empty()) return false;
        const QString known = footage::resolve(QString::fromStdString(stored), s->path());
        if (known.isEmpty()) return false;
        const QFileInfo from(known);
        return from == file || (from.isDir() && from == QFileInfo(file.absolutePath())); // un dossier : une suite d'images
    };
    for (const img::Layer& l : s->doc().layers())
        if ((l.smart && source(l.smart->linkedPath)) || (l.video && source(l.video->path)))
            return QCoreApplication::translate("MainWindow", "« %1 » est un fichier source de ce document : choisissez un autre dossier.").arg(name);
    return keptOpen(s, path);
}

QString keptOpen(const Session* s, const QString& path)
{
    const QString name = QFileInfo(path).fileName(), other = QCoreApplication::translate("MainWindow", "« %1 » est le fichier d'un autre document ouvert : fermez-le ou choisissez un autre dossier.").arg(name);
    QStringList open;
    for (const QWidget* w : QApplication::allWidgets()) // sans parent, une vue fermée qui attend sa suppression
        if (const auto* c = qobject_cast<const CanvasWidget*>(w); c && c->parentWidget() && c->session() && c->session() != s && !c->session()->path().isEmpty() && !open.contains(c->session()->path()))
            open << c->session()->path();
    if (open.isEmpty()) return {};
    const auto same = [path, open, before = comparing] {
        if (before) before();
        const QFileInfo file(path);
        return file.exists() && std::ranges::any_of(open, [&](const QString& p) { return file == QFileInfo(p); });
    };
    if (!QThread::isMainThread()) return same() ? other : QString();
    // Un partage de réseau éteint peut mettre des dizaines de secondes à répondre : la question est posée à part, et la fenêtre
    // répond. Annuler n'attend pas la réponse, et n'écrit rien (PhotoCraft #32920)
    auto answer = std::make_shared<std::promise<bool>>();
    std::future<bool> answered = answer->get_future();
    try {
        std::thread([answer, same] { answer->set_value(same()); }).detach();
    } catch (const std::system_error&) { // plus de fil disponible
        return same() ? other : QString();
    }
    std::unique_ptr<QProgressDialog> waiting;
    QElapsedTimer clock;
    clock.start();
    while (answered.wait_for(std::chrono::milliseconds(30)) != std::future_status::ready) {
        if (!waiting) {
            waiting = std::make_unique<QProgressDialog>(QCoreApplication::translate("MainWindow", "Comparaison de « %1 » avec les documents ouverts…").arg(name),
                                                        QCoreApplication::translate("MainWindow", "Annuler"), 0, 0, QApplication::activeModalWidget() ? QApplication::activeModalWidget() : QApplication::activeWindow());
            waiting->setObjectName(QStringLiteral("comparingDialog"));
            waiting->setWindowModality(Qt::ApplicationModal);
            waiting->setMinimumDuration(INT_MAX); // montrée ici, sa barre n'ayant pas de fin
        }
        if (!waiting->isVisible() && clock.elapsed() >= 500) waiting->show();
        QApplication::processEvents(waiting->isVisible() ? QEventLoop::AllEvents : QEventLoop::ExcludeUserInputEvents);
        if (waiting->wasCanceled()) return QCoreApplication::translate("MainWindow", "« %1 » n'a pas pu être comparé aux documents ouverts : rien n'est écrit.").arg(name);
    }
    return answered.get() ? other : QString();
}

} // namespace documentio

#include "psdfiles.h"
#include "documentio.h"
#include "filebands.h"
#include "imageio.h"
#include "jpegreader.h"
#include "opentype.h"
#include "preferences.h"
#include "session.h"
#include "textrender.h"

#include "core/memory.h"
#include "core/xmp.h"
#include "core/fileformat.h"
#include "core/geometry.h"
#include "core/pdfimport.h"
#include "core/postscript.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QImageReader>
#include <QLocale>

#include <map>

namespace psdfiles {

namespace {

uint64_t fixedBudget = 0, fixedCeiling = 0;

// Image du document entier en petit (160 px au plus, sur du blanc), comme celle de PhotoCraft
constexpr int kThumbnail = 160;
img::PsdWriteOptions::Thumbnail thumbnail(const QImage& small)
{
    const QImage image = small.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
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

// Contenu d'un objet dynamique : document d'Imagine, PDF, EPS ou image
std::optional<img::Document> openContents(const std::string&, const std::vector<uint8_t>& bytes)
{
    img::Document doc(1, 1);
    std::string error;
    if (bytes.size() > size_t{INT_MAX}) return std::nullopt;
    if (img::decodeDocument(bytes.data(), bytes.size(), doc, error)) return doc;
    const bool eps = img::isPostScript(bytes.data(), bytes.size());
    if (eps || img::isPdf(bytes.data(), bytes.size())) {
        const Preferences prefs = Preferences::load();
        img::PdfImportOptions options;
        options.dpi = prefs.pdfDpi;
        options.firstPage = options.lastPage = 1; // un objet dynamique montre une page
        img::PdfImportResult r = eps ? documentio::readPages(QByteArray::fromRawData(reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size())), options) : img::importPdf(bytes.data(), bytes.size(), options);
        if (!r.error.empty() || r.cancelled) return std::nullopt;
        return std::move(r.doc);
    }
    QByteArray data = QByteArray::fromRawData(reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size()));
    if (!imageio::svgTrap(data).isEmpty() || imageio::svgRefused(data)) return std::nullopt;
    QBuffer buffer(&data);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    reader.setAutoTransform(true);
    QString why;
    const QImage image = reader.format().startsWith("svg") ? imageio::svgImage(data, why) : reader.read();
    if (image.isNull()) return std::nullopt;
    return Session::documentFromImage(image);
}

void tell(QStringList* notes, const std::vector<std::string>& warnings)
{
    if (notes)
        for (const std::string& w : warnings) *notes << QString::fromStdString(w);
}

const bool named = (img::setPostScriptNames(installedPostScriptName), true);

// Un nom PostScript ne dit pas où sont les espaces d'une famille : « DejaVuSans » lu « Deja Vu Sans » est la famille installée
// « DejaVu Sans », dont le style droit s'appelle « Book » (PhotoCraft #1406). Il peut aussi ne rien devoir au nom de la famille :
// « Adwaita Sans » s'y appelle « InterVariable ». Rend faux si aucune police ne le porte
bool findInstalled(const QStringList& families, std::string& family, std::string& style)
{
    static const auto key = [](QString s) { return s.removeIf([](QChar c) { return !c.isLetterOrNumber(); }).toLower(); };
    const QString asked = key(QString::fromStdString(family));
    const std::pair wanted{family, style.empty() ? std::string("Regular") : style};
    // Une famille installée peut nommer son style autrement : « -Oblique » est lu « Italic »
    const QString exact = QString::fromStdString(family);
    for (const QString& f : families.contains(exact) ? QStringList{exact} : families) {
        const QStringList styles = QFontDatabase::styles(f);
        if (styles.isEmpty()) continue;
        // Une seule police lue par famille : ses autres styles ont le même préfixe
        const QString own = key(f);
        if (!own.startsWith(asked) && !asked.startsWith(own) &&
            img::fontOfPostScript(installedPostScriptName(f.toStdString(), styles.front().toStdString())).first != family) continue;
        for (const QString& s : styles)
            if (const std::string ps = installedPostScriptName(f.toStdString(), s.toStdString()); !ps.empty() && img::fontOfPostScript(ps) == wanted) {
                family = f.toStdString(), style = s.toStdString();
                return true;
            }
    }
    return false;
}

// Une police variable qui a aussi des italiques nomme ses instances droites « JosefinSansRoman-Bold » : la famille installée est
// « Josefin Sans » (PhotoCraft #11527)
void findFamilies(img::Document& doc)
{
    static constexpr std::string_view kRoman = " Roman";
    std::map<std::pair<std::string, std::string>, std::pair<std::string, std::string>> known;
    const QStringList families = QFontDatabase::families(); // hasFamily suit aussi les alias du système
    const auto fix = [&](std::string& family, std::string& style) {
        if (family.empty()) return;
        const QString installed = QString::fromStdString(family);
        if (families.contains(installed) && (style.empty() || QFontDatabase::styles(installed).contains(QString::fromStdString(style)))) return;
        const std::pair asked{family, style};
        if (const auto it = known.find(asked); it != known.end()) return void(std::tie(family, style) = it->second);
        const bool found = findInstalled(families, family, style);
        known[asked] = {family, style};
        if (found || !family.ends_with(kRoman) || QFontDatabase::hasFamily(installed)) return;
        const std::string own = family.substr(0, family.size() - kRoman.size());
        if (QFontDatabase::hasFamily(QString::fromStdString(own))) family = own;
        known[asked] = {family, style};
    };
    for (int i = 0; i < doc.layerCount(); ++i) {
        if (!doc.layer(i).text) continue;
        img::TextContent t = *doc.layer(i).text;
        fix(t.family, t.style);
        for (img::CharRun& r : t.runs) fix(r.style.family, r.style.style);
        if (t != *doc.layer(i).text) doc.layer(i).text = std::make_shared<const img::TextContent>(std::move(t));
    }
    for (auto* styles : {&doc.textStyles.character, &doc.textStyles.paragraph})
        for (img::TextStyle& s : *styles) fix(s.chars.value.family, s.chars.value.style);
    fix(doc.textStyles.basic.chars.value.family, doc.textStyles.basic.chars.value.style);
}

// ag-psd, GIMP et d'autres écrivent un texte sans pixels, que Photoshop dessine à l'ouverture (PhotoCraft #1406)
void renderBareTexts(img::Document& doc)
{
    for (int i = 0; i < doc.layerCount(); ++i)
        if (img::Layer& l = doc.layer(i); l.text && !l.text->text.empty() && l.pixels.tiles().empty()) renderTextLayer(l);
}

} // namespace

void setReadBudget(uint64_t bytes, uint64_t most) { fixedBudget = bytes, fixedCeiling = most; }

uint64_t readBudget()
{
    if (fixedBudget) return fixedBudget;
    // Les pixels peuvent prendre les trois quarts de la mémoire libre, comme une grande image JPEG
    const uint64_t free = imageio::availableMemory(), least = img::PsdReadOptions().pixelBudget;
    return free && sizeof(void*) == 8 ? std::max(least, free - free / 4) : least;
}

uint64_t readCeiling()
{
    if (fixedCeiling) return fixedCeiling;
    const uint64_t total = img::measureMemory().total, least = img::PsdReadOptions().pixelBudget;
    return total ? std::max(least, total - total / 4) : UINT64_MAX;
}

QString reopeningNote(uint64_t bytes)
{
    const uint64_t budget = readBudget();
    if (bytes <= budget) return {};
    const QLocale locale;
    return QCoreApplication::translate("PsdFiles", "Rouvrir ce fichier demanderait environ %1 de mémoire pour ses pixels, plus que les %2 qu'Imagine peut prendre en ce moment sur cet ordinateur.")
        .arg(locale.formattedDataSize(static_cast<qint64>(bytes)), locale.formattedDataSize(static_cast<qint64>(budget)));
}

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
    filebands::Input input(path);
    if (!input.open(error)) return false;
    const QFile& file = input.file;
    const QDateTime modified = file.fileTime(QFileDevice::FileModificationTime);
    const QDateTime metadata = file.fileTime(QFileDevice::FileMetadataChangeTime);
    // Lu par morceaux, de plusieurs fils : un document de plusieurs gigaoctets ne passe pas entier en mémoire
    auto options = layerReadOptions();
    options.pixelBudget = readBudget();
    options.unchanged = [&] {
        return modified == file.fileTime(QFileDevice::FileModificationTime) && metadata == file.fileTime(QFileDevice::FileMetadataChangeTime);
    };
    std::string why;
    std::vector<std::string> warnings;
    img::Document opened(1, 1);
    const bool ok = img::readPsdFile(input.source(), opened, why, &warnings, options);
    if (!ok || !input.failure().isEmpty()) {
        error = input.failure().isEmpty() ? QString::fromStdString(why) : input.failure();
        return false;
    }
    doc = std::move(opened);
    if (qGuiApp) {
        findFamilies(doc);
        renderBareTexts(doc);
    }
    doc.xmp = img::psdXmp(doc);
    doc.info = img::readFileInfo(doc.xmp);
    if (const auto exif = img::psdExif(doc); !exif.empty()) doc.exif = std::make_shared<const std::vector<uint8_t>>(exif.begin(), exif.end());
    doc.gps = img::psdGps(doc);
    doc.camera = img::psdCamera(doc);
    tell(notes, warnings);
    return true;
}

bool write(const QString& path, const img::Document& doc, QString& error, QStringList* notes, std::optional<bool> maximize, bool embedProfile,
           std::optional<bool> preview, std::optional<bool> big, bool* merged)
{
    img::PsdWriteOptions options;
    options.big = big.value_or(QFileInfo(path).suffix().toLower() == QLatin1String("psb"));
    const Preferences prefs = Preferences::load();
    options.embedProfile = embedProfile;
    options.maximizeCompatibility = maximize.value_or(prefs.maximizePsd != 1);
    options.merged = merged;
    if (preview.value_or(prefs.imagePreviews != 1)) {
        // Des rangées de l'image fusionnée quand l'écriture la compose, sinon composée à part
        const auto sum = std::make_shared<std::optional<imageio::ThumbnailSum>>();
        options.later.begin = [sum, &doc] { sum->emplace(doc.width(), doc.height(), kThumbnail); };
        options.later.add = [sum](const uint8_t* px, int y, int rows) { (*sum)->add(px, y, rows); };
        options.later.finish = [sum, &doc] {
            if (!*sum || !(*sum)->whole()) return thumbnail(imageio::filePreview(doc, kThumbnail));
            QImage image = (*sum)->image();
            imageio::convertToSrgb(image, imageio::shownProfile(doc));
            return thumbnail(image);
        };
    }
    // Le paquet du fichier d'origine, avec les seuls champs que Fichier › Informations a changés
    options.xmp = img::documentXmp(doc);
    uint64_t reopening = 0;
    options.reopening = &reopening;
    std::string why;
    std::vector<std::string> warnings;
    const bool ok = filebands::save(path, error, [&](const img::FileSink& sink) {
        const bool written = img::writePsd(doc, sink, why, &warnings, options);
        error = QString::fromStdString(why);
        return written;
    });
    if (!ok) return false;
    tell(notes, warnings);
    if (const QString lost = documentio::lostXmp(doc); notes && !lost.isEmpty()) *notes << lost;
    // Un fichier qu'Imagine refuserait de rouvrir : le dire maintenant (PhotoCraft #11697)
    if (const QString note = reopeningNote(reopening); notes && !note.isEmpty()) *notes << note;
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

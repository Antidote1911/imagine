#include "files.h"

#include "core/pdfimport.h"
#include "documentio.h"
#include "filebands.h"
#include "imageio.h"
#include "orafile.h"
#include "pdfsave.h"
#include "psdfiles.h"
#include "rawopen.h"
#include "saveformats.h"
#include "session.h"
#include "textrender.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>

#include <cstdio>
#include <filesystem>

namespace cli {

namespace {

void put(FILE* to, const QString& line)
{
    const QByteArray bytes = line.toUtf8() + '\n';
    std::fwrite(bytes.constData(), 1, static_cast<size_t>(bytes.size()), to);
    std::fflush(to);
}

std::filesystem::path native(const QString& path) { return std::filesystem::path(path.toStdU16String()); }

bool isJpeg(const QString& s) { return s == QLatin1String("jpg"); }
bool isTiff(const QString& s) { return s == QLatin1String("tif") || s == QLatin1String("tiff"); }
bool isLayered(const QString& s) { return s == QLatin1String("imagine") || psdfiles::isSuffix(s); }

// Le nom d'écriture d'un format, en minuscules et sans point
QString normal(QString s)
{
    s = s.toLower();
    if (s.startsWith(QLatin1Char('.'))) s.remove(0, 1);
    if (s == QLatin1String("jpeg") || s == QLatin1String("jpe") || s == QLatin1String("jfif")) return QStringLiteral("jpg");
    return s;
}

// Un pixel du document laisse-t-il voir la transparence ?
bool showsTransparency(const img::Document& doc)
{
    const int bottom = doc.layerCount() > 0 ? 0 : -1;
    if (bottom >= 0) {
        const img::Layer& l = doc.layer(bottom);
        if (l.background && l.visible) return false;
    }
    const QImage image = imageio::filePreview(doc, 1024);
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            if (qAlpha(image.pixel(x, y)) < 255) return true;
    return false;
}

// Ce qu'un format perd forcément, dans les termes de PhotoCraft (FidelityWarning)
QStringList fidelity(const img::Document& doc, const QString& suffix, bool lossy)
{
    QStringList out;
    const auto depth = doc.color.format.sample;
    const bool deep = suffix == QLatin1String("exr") || suffix == QLatin1String("hdr") || isTiff(suffix) || suffix == QLatin1String("dpx") || suffix == QLatin1String("fits") ||
                      suffix == QLatin1String("fit") || suffix == QLatin1String("fts");
    const bool sixteen = deep || suffix == QLatin1String("png") || suffix == QLatin1String("jp2") || suffix == QLatin1String("jxl") || suffix == QLatin1String("avif") ||
                         suffix == QLatin1String("ppm") || suffix == QLatin1String("pgm") || suffix == QLatin1String("pnm") || suffix == QLatin1String("pam") || suffix == QLatin1String("pfm");
    const QString from = depth == img::SampleType::F32 ? text(QT_TRANSLATE_NOOP("cli", "32 bits par couche")) : text(QT_TRANSLATE_NOOP("cli", "16 bits par couche"));
    if ((depth == img::SampleType::F32 && !deep) || (depth == img::SampleType::U16 && !sixteen))
        out << text(QT_TRANSLATE_NOOP("cli", "%1 sera réduit à %2")).arg(from, sixteen ? text(QT_TRANSLATE_NOOP("cli", "16 bits par couche")) : text(QT_TRANSLATE_NOOP("cli", "8 bits par couche")));
    const bool opaque = isJpeg(suffix) || suffix == QLatin1String("bmp") || suffix == QLatin1String("ppm") || suffix == QLatin1String("pgm") || suffix == QLatin1String("pbm") ||
                        suffix == QLatin1String("pnm") || suffix == QLatin1String("hdr") || suffix == QLatin1String("pdf");
    if ((opaque || suffix == QLatin1String("gif")) && showsTransparency(doc))
        out << (opaque ? text(QT_TRANSLATE_NOOP("cli", "la transparence sera perdue")) : text(QT_TRANSLATE_NOOP("cli", "la transparence sera réduite à visible ou invisible")));
    if (suffix == QLatin1String("gif") && doc.color.format.mode != img::ColorMode::Indexed) out << text(QT_TRANSLATE_NOOP("cli", "les couleurs seront réduites à une palette de 256 couleurs"));
    if (lossy) out << lossyNotice();
    return out;
}

} // namespace

void print(const QString& line) { put(stdout, line); }
void complain(const QString& line) { put(stderr, line); }

QStringList Warnings::fresh(const QStringList& lines)
{
    QStringList out;
    for (const QString& l : lines)
        if (!l.isEmpty() && !seen_.contains(l)) {
            seen_.insert(l);
            out << l;
        }
    return out;
}

void Warnings::say(const QStringList& lines)
{
    for (const QString& l : fresh(lines)) complain(QStringLiteral("warning: ") + l);
}

PdfPages pdfPages(const Args& args)
{
    PdfPages p;
    if (args.has("pdf-dpi")) p.dpi = args.value("pdf-dpi").toDouble();
    if (!args.has("pdf-pages")) return p;
    const QString s = args.value("pdf-pages");
    const auto m = QRegularExpression(QStringLiteral("^\\s*\\+?(\\d+)\\s*(?:-\\s*\\+?(\\d+)\\s*)?$")).match(s);
    bool a = m.hasMatch(), b = a;
    if (a) {
        p.first = m.captured(1).toInt(&a);
        p.last = m.captured(2).isEmpty() ? p.first : m.captured(2).toInt(&b);
    }
    if (!a || !b) throw Error{text(QT_TRANSLATE_NOOP("cli", "--pdf-pages « %1 » est refusé ; écrivez N ou N-M")).arg(s)};
    if (p.first == 0 || p.last == 0) throw Error{text(QT_TRANSLATE_NOOP("cli", "--pdf-pages compte à partir de 1 ; « %1 » part de 0")).arg(s)};
    if (p.first > p.last) std::swap(p.first, p.last);
    return p;
}

img::Document open(const QString& path, QStringList& warnings, const PdfPages& pdf)
{
    const auto fail = [&](const QString& why) -> Error { return {QStringLiteral("%1: %2").arg(QDir::toNativeSeparators(path), why)}; };
    const QFileInfo info(path);
    if (!info.exists()) throw fail(text(QT_TRANSLATE_NOOP("cli", "ce fichier n'existe pas")));
    if (info.isDir()) throw fail(text(QT_TRANSLATE_NOOP("cli", "c'est un dossier")));
    img::Document doc;
    QString error;
    if (const auto read = documentio::readLayered(path, {}, doc, error, warnings)) {
        if (!*read) throw fail(error);
        return doc;
    }
    QByteArray bytes;
    if (const auto isPdf = documentio::pdfBytes(path, {}, bytes, error)) {
        if (!*isPdf) throw fail(error);
        img::PdfImportOptions options;
        options.dpi = pdf.dpi;
        options.firstPage = pdf.first;
        options.lastPage = pdf.last;
        img::PdfImportResult r = documentio::readPages(bytes, options);
        if (!r.error.empty()) throw fail(QString::fromStdString(r.error));
        for (const std::string& w : r.warnings) warnings << QString::fromStdString(w);
        return std::move(r.doc);
    }
    if (!documentio::readImage(path, {}, doc, error, warnings)) throw fail(error);
    return doc;
}

QStringList missingFontWarnings(const img::Document& doc)
{
    QStringList out;
    for (const img::Layer& l : doc.layers()) {
        if (!l.text) continue;
        for (const QString& font : missingTextFonts(*l.text)) {
            const QString w = text(QT_TRANSLATE_NOOP("cli", "la police « %1 » n'est pas installée ; le texte peut apparaître avec une police de remplacement")).arg(font);
            if (!out.contains(w)) out << w;
        }
    }
    return out;
}

QString cutTextWarning(const img::Layer& layer)
{
    const auto cut = layer.text ? cutText(*layer.text) : std::nullopt;
    if (!cut) return {};
    const QString message = cut->vertical ? text(QT_TRANSLATE_NOOP("cli", "calque de texte « %1 » (calque %2) : %3 caractères sur %4 tiennent dans son cadre ; il lui faut une largeur de %5 px et il en a %6"))
                                          : text(QT_TRANSLATE_NOOP("cli", "calque de texte « %1 » (calque %2) : %3 caractères sur %4 tiennent dans son cadre ; il lui faut une hauteur de %5 px et il en a %6"));
    return message.arg(QString::fromStdString(layer.name), QString::number(layer.uid), QString::number(cut->drawn), QString::number(cut->characters), QString::number(cut->needed),
                       QString::number(cut->vertical ? layer.text->boxW : layer.text->boxH, 'g', 7));
}

QString suffixOf(const QString& path) { return normal(QFileInfo(path).suffix()); }

bool keepsAll(const img::Document& doc, const QString& path, const QString& format)
{
    QString suffix = writeSuffix(path, format);
    if (!canWrite(suffix)) return true; // save dira pourquoi
    // Les types absents de la boîte Enregistrer sous comptent comme celui de leur famille
    const img::ColorMode mode = doc.color.format.mode;
    if ((suffix == QLatin1String("pbm") || suffix == QLatin1String("xbm")) && mode != img::ColorMode::Bitmap) return false;
    if (suffix == QLatin1String("pgm") && mode != img::ColorMode::Bitmap && mode != img::ColorMode::Grayscale) return false;
    if (QStringList{"pbm", "xbm", "pgm", "ppm", "pam", "pfm"}.contains(suffix)) suffix = QStringLiteral("pnm");
    else if (QStringList{"icb", "vda", "vst"}.contains(suffix)) suffix = QStringLiteral("tga");
    else if (suffix == QLatin1String("xpm")) suffix = QStringLiteral("bmp");
    else if (suffix == QLatin1String("cur")) suffix = QStringLiteral("ico");
    for (const QString& id : saveformats::ids())
        if (const QString f = saveformats::filter(id); f.contains(QStringLiteral("*.%1)").arg(suffix)) || f.contains(QStringLiteral("*.%1 ").arg(suffix)))
            return saveformats::keeping(doc, {id}).contains(id);
    return saveformats::keeping(doc, {suffix}).contains(suffix);
}

bool canWrite(const QString& suffix)
{
    return isLayered(suffix) || orafile::isSuffix(suffix) || suffix == QLatin1String("pdf") || isJpeg(suffix) || imageio::writableSuffixes().contains(suffix);
}

QString writeSuffix(const QString& path, const QString& format) { return normal(format.isEmpty() ? QFileInfo(path).suffix() : format); }
QString lossyNotice() { return text(QT_TRANSLATE_NOOP("cli", "compression avec perte")); }

QStringList imagesIn(const QString& dir)
{
    // Les formats des lecteurs et des raws que PhotoCraft prend (openable_name) ; les raws CR3, ORF… n'en sont pas
    static const QSet<QString> known = [] {
        const QStringList read = imageio::readableSuffixes();
        QSet<QString> s(read.begin(), read.end());
        for (const char* more : {"imagine", "psd", "psb", "psdt", "ora", "kra", "krz", "xcf", "xcfgz", "pdn", "af", "afphoto", "afdesign", "afpub", "jpe", "jfif", "svg", "svgz", "eps", "ai"}) s.insert(QLatin1String(more));
        for (const char* less : {"cr3", "orf", "raf", "rw2", "srf", "sr2"}) s.remove(QLatin1String(less));
        return s;
    }();
    QStringList names = QDir(dir).entryList(QDir::Files | QDir::Hidden, QDir::NoSort);
    std::ranges::sort(names, [](const QString& a, const QString& b) { return a.toUtf8() < b.toUtf8(); });
    QStringList out;
    for (const QString& n : names)
        if (known.contains(QFileInfo(n).suffix().toLower()) || n.endsWith(QLatin1String(".xcf.gz"), Qt::CaseInsensitive)) out << (dir.endsWith(QLatin1Char('/')) ? dir + n : dir + QLatin1Char('/') + n);
    return out;
}

QStringList save(const img::Document& source, const QString& path, const QString& format, const Args& args, QString* folder, const Stamp& known)
{
    const QString suffix = writeSuffix(path, format);
    const auto fail = [&](const QString& why) -> Error { return {QStringLiteral("%1: %2").arg(QDir::toNativeSeparators(path), why)}; };
    if (suffix.isEmpty()) throw fail(text(QT_TRANSLATE_NOOP("cli", "ce nom n'a pas d'extension : donnez --format")));
    if (!canWrite(suffix) || suffix == QLatin1String("psdt")) throw fail(text(QT_TRANSLATE_NOOP("cli", "le format « %1 » ne s'écrit pas")).arg(suffix));
    const QString metadata = args.value("metadata", QStringLiteral("all"));
    const bool layered = isLayered(suffix);
    if (metadata == QLatin1String("scrub") && (layered || suffix == QLatin1String("pdf") || orafile::isSuffix(suffix)))
        throw fail(text(QT_TRANSLATE_NOOP("cli", "retirer l'EXIF demande un format d'image aplatie")));
    if (QFileInfo(path).isDir()) throw fail(text(QT_TRANSLATE_NOOP("cli", "c'est un dossier")));
    // Une photo RAW ne se refait pas : même --in-place n'y écrit rien
    if (rawio::isRawFile(path)) throw fail(text(QT_TRANSLATE_NOOP("cli", "c'est une photo RAW, qu'Imagine ne remplace pas : choisissez un autre fichier")));
    if (const QString dir = QFileInfo(path).path(); !QDir().mkpath(dir)) throw fail(text(QT_TRANSLATE_NOOP("cli", "le dossier n'a pas pu être créé")));

    QString error;
    QStringList notes;
    const Stamp before = known ? known : Session::fileStampOf(path);
    const auto same = [&] {
        const Stamp now = Session::fileStampOf(path);
        return !now || now == before; // un fichier disparu n'a plus rien à perdre
    };
    const auto changed = [&] { return fail(text(QT_TRANSLATE_NOOP("cli", "une autre application a modifié ce fichier entre-temps : sa version est gardée"))); };
    if (!same()) throw changed();
    filebands::Replacing replacing{same, {}};
    const filebands::ReplaceScope scope(&replacing);
    // Écrit : error ne dit plus que l'avis du dossier
    const auto done = [&](QStringList told) {
        if (replacing.finish) throw changed();
        if (folder) *folder = error;
        else if (!error.isEmpty()) told << error;
        return told;
    };
    if (suffix == QLatin1String("imagine")) {
        Session s(source, {});
        if (!s.writeNative(path, error)) throw fail(error);
        return done(notes);
    }
    if (layered) {
        if (!psdfiles::write(path, source, error, &notes, !args.has("no-maximize-compatibility"), true, std::nullopt, suffix == QLatin1String("psb"))) throw fail(error);
        return done(notes);
    }
    if (orafile::isSuffix(suffix)) {
        if (!orafile::write(path, source, error, &notes)) throw fail(error);
        return done(notes);
    }
    if (suffix == QLatin1String("pdf")) {
        const auto standard = img::pdfXFromId(args.value("pdf-standard").toStdString());
        PdfSaveResult pdf;
        if (standard) {
            img::PdfXOptions x;
            x.standard = *standard;
            x.bleedMm = args.value("pdf-bleed-mm").toDouble();
            x.convert = !args.has("pdf-keep-colors");
            // Sans profil demandé : celui d'un document CMJN, sinon l'espace de travail (PhotoCraft)
            const bool own = source.color.format.mode == img::ColorMode::Cmyk && img::documentProfile(source.color);
            x.output = args.value("pdf-output-profile", own ? QStringLiteral("document") : QStringLiteral("working-cmyk")).toStdString();
            x.profile = img::pdfXOutput(source, x);
            if (!x.profile && args.has("pdf-output-profile"))
                throw fail(x.output == "document" ? text(QT_TRANSLATE_NOOP("cli", "le document n'a pas de profil CMJN"))
                                                  : text(QT_TRANSLATE_NOOP("cli", "le profil « %1 » ne se lit pas")).arg(args.value("pdf-output-profile")));
            pdf = documentToPdfX(source, x, QFileInfo(path).completeBaseName());
        } else pdf = documentToPdf(source);
        if (pdf.bytes.isEmpty()) throw fail(pdf.error);
        if (!documentio::writeBytes(path, pdf.bytes, error)) throw fail(error);
        return done(pdf.warnings);
    }

    // Une image aplatie
    std::optional<img::Document> bare; // --metadata none et scrub
    if (metadata != QLatin1String("all")) {
        bare = source;
        bare->xmp.clear();
        bare->info = {};
        bare->textMetadata.clear();
    }
    const img::Document& doc = bare ? *bare : source;
    imageio::WriteOptions o;
    const bool webp = suffix == QLatin1String("webp");
    o.quality = args.has("quality") ? args.value("quality").toInt() : webp ? 100 : 90;
    // 100 est le WebP sans perte d'Imagine : une qualité demandée garde le format avec perte, comme PhotoCraft
    if (webp && args.has("quality")) o.quality = std::min(o.quality, 99);
    const QString jpeg = args.value("jpeg-format");
    o.jpegFormat = jpeg == QLatin1String("optimized") ? imageio::JpegFormat::Optimized : jpeg == QLatin1String("progressive") ? imageio::JpegFormat::Progressive : imageio::JpegFormat::Baseline;
    const QString tiff = args.value("tiff-compression");
    o.tiff = tiff == QLatin1String("lzw") ? img::TiffCompression::Lzw : tiff == QLatin1String("zip") ? img::TiffCompression::Deflate : img::TiffCompression::None;
    o.tiffLayers = args.has("tiff-layers");
    o.tiffPyramid = args.has("tiff-pyramid");
    if (args.has("tiff-transparency")) o.tiffTransparency = args.value("tiff-transparency") == QLatin1String("on");
    else if (std::ranges::any_of(doc.channels, [](const img::AlphaChannel& c) { return !c.quickMask; })) o.tiffTransparency = false;
    o.raster.tgaBits = args.value("tga-bits").toInt();
    o.raster.dpxBits = args.value("dpx-bits").toInt();
    const QString dds = args.value("dds-compression");
    o.raster.dds.compression = dds == QLatin1String("bc1") ? img::DdsCompression::Bc1 : dds == QLatin1String("bc2") ? img::DdsCompression::Bc2
                             : dds == QLatin1String("bc3") ? img::DdsCompression::Bc3 : img::DdsCompression::None;
    o.raster.dds.mipmaps = args.has("dds-mipmaps");
    if (!documentio::saveImage(path, doc, suffix, o, doc, error, &notes)) throw fail(error);
    const bool lossy = isJpeg(suffix) || suffix == QLatin1String("avif") || (webp && args.has("quality"));
    for (const QString& n : fidelity(doc, suffix, lossy))
        if (!notes.contains(n)) notes << n;
    return done(notes);
}

bool sameFile(const QString& a, const QString& b)
{
    std::error_code ec;
    return std::filesystem::equivalent(native(a), native(b), ec) && !ec;
}

QString destination(const QString& path)
{
    // Composant par composant : un dossier ou un lien qui existe est résolu avant d'appliquer le suivant (« .. » après
    // un lien remonte de sa cible), ce qui manque garde son nom
    QString at = QDir::isAbsolutePath(path) ? QString() : QDir::currentPath();
    QStringList parts = QDir::fromNativeSeparators(path).split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (at.isEmpty()) at = path.startsWith(QLatin1Char('/')) || path.startsWith(QLatin1Char('\\')) ? QStringLiteral("/") : parts.takeFirst() + QLatin1Char('/');
    for (const QString& p : parts) {
        if (p == QLatin1String(".")) continue;
        if (p == QLatin1String("..")) {
            at = QFileInfo(at).path();
            continue;
        }
        const QString next = at.endsWith(QLatin1Char('/')) ? at + p : at + QLatin1Char('/') + p;
        const QString real = QFileInfo(next).canonicalFilePath();
        at = real.isEmpty() ? next : real;
    }
#ifdef Q_OS_WIN
    at = at.toLower();
#endif
    return at;
}

bool sameDestination(const QString& a, const QString& b) { return sameFile(a, b) || destination(a) == destination(b); }

void refuseOverwriting(const Args& args, const QString& input, const QString& output)
{
    if (!args.has("in-place") && sameFile(input, output))
        throw Error{text(QT_TRANSLATE_NOOP("cli", "%1 est le fichier source, le résultat remplacerait donc l'original : choisissez un autre fichier, ou ajoutez --in-place pour le remplacer")).arg(QDir::toNativeSeparators(output))};
}

} // namespace cli

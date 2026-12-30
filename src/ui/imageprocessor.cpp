#include "imageprocessor.h"
#include "core/colormode.h"

#include "core/geometry.h"
#include "exportdialog.h"
#include "filebands.h"
#include "imageio.h"
#include "affinityfile.h"
#include "psdfiles.h"
#include "rawopen.h"
#include "session.h"

#include <QApplication>
#include <QDialogButtonBox>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPlainTextEdit>
#include <QSaveFile>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <type_traits>

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QXmlStreamReader>

#include <algorithm>
#include <cmath>

namespace {
// Un seul inventaire pour les préférences et les fichiers de configuration.
template<class Settings, class Visit>
void processorFields(Settings& s, Visit visit)
{
    visit("useOpen", s.useOpen);
    visit("inputDir", s.inputDir);
    visit("subfolders", s.subfolders);
    visit("openFirst", s.openFirst);
    visit("sameLocation", s.sameLocation);
    visit("outputDir", s.outputDir);
    visit("keepStructure", s.keepStructure);
    visit("skipExisting", s.skipExisting);
    visit("jpeg", s.jpeg);
    visit("quality", s.quality);
    visit("jpegResize", s.jpegResize);
    visit("jpegWidth", s.jpegWidth);
    visit("jpegHeight", s.jpegHeight);
    visit("psd", s.psd);
    visit("psdMaximize", s.psdMaximize);
    visit("psdResize", s.psdResize);
    visit("psdWidth", s.psdWidth);
    visit("psdHeight", s.psdHeight);
    visit("srgb", s.srgb);
    visit("tiff", s.tiff);
    visit("tiffLzw", s.tiffLzw);
    visit("tiffResize", s.tiffResize);
    visit("tiffWidth", s.tiffWidth);
    visit("tiffHeight", s.tiffHeight);
    visit("copyright", s.copyright);
    visit("icc", s.icc);
    visit("runAction", s.runAction);
    visit("actionSet", s.actionSet);
    visit("action", s.action);
    visit("actionSetName", s.actionSetName);
    visit("actionName", s.actionName);
}

// Le fichier de réglages de Photoshop : ses éléments, dans son ordre (PhotoCraft image_processor_ui/settings.rs)
constexpr int kProcessorFile = 262144;
template<class Settings, class Visit>
void processorElements(Settings& s, Visit visit)
{
    visit("useopen", s.useOpen);
    visit("includesub", s.subfolders);
    visit("source", s.inputDir);
    visit("open", s.openFirst);
    visit("saveinsame", s.sameLocation);
    visit("dest", s.outputDir);
    visit("jpeg", s.jpeg);
    visit("psd", s.psd);
    visit("tiff", s.tiff);
    visit("lzw", s.tiffLzw);
    visit("converticc", s.srgb);
    visit("q", s.quality);
    visit("max", s.psdMaximize);
    visit("jpegresize", s.jpegResize);
    visit("jpegw", s.jpegWidth);
    visit("jpegh", s.jpegHeight);
    visit("psdresize", s.psdResize);
    visit("psdw", s.psdWidth);
    visit("psdh", s.psdHeight);
    visit("tiffresize", s.tiffResize);
    visit("tiffw", s.tiffWidth);
    visit("tiffh", s.tiffHeight);
    visit("runaction", s.runAction);
    visit("actionset", s.actionSetName);
    visit("action", s.actionName);
    visit("info", s.copyright);
    visit("icc", s.icc);
    visit("keepstructure", s.keepStructure);
}
// Le choix « Ignorer » d'Imagine, que Photoshop n'a pas : une instruction, qu'il passe
constexpr const char *kProcessorPi = "Imagine", *kSkipsExisting = "existing=\"skip\"";
} // namespace

QByteArray ImageProcessorSettings::encodeXml() const
{
    QString xml = QStringLiteral("\ufeff<ImageProcessor>\n");
    if (skipExisting) xml += QStringLiteral("\t<?%1 %2?>\n").arg(QLatin1String(kProcessorPi), QLatin1String(kSkipsExisting));
    xml += QStringLiteral("\t<version>1</version>\n");
    bool valid = true;
    processorElements(*this, [&]<class T>(const char* key, const T& value) {
        QString text;
        if constexpr (std::is_same_v<T, bool>) text = value ? QStringLiteral("true") : QStringLiteral("false");
        else if constexpr (std::is_same_v<T, int>) {
            const bool q = &value == &quality;
            if (value > (q ? 12 : 30000) || (q && value < 1)) valid = false; // Photoshop commence à 1
            text = QString::number(std::max(value, 1)); // un côté jamais donné
        } else {
            for (const QChar c : value) valid = valid && (c.unicode() >= 32 || c == u'\n' || c == u'\r' || c == u'\t') && c.unicode() < 0xfffe;
            text = value.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("&#10;")).replace(QLatin1Char('\r'), QStringLiteral("&#13;"));
        }
        xml += QStringLiteral("\t<%1>%2</%1>\n").arg(QLatin1String(key), text);
    });
    const QByteArray bytes = (xml + QStringLiteral("</ImageProcessor>\n")).toUtf8();
    return valid && bytes.size() <= kProcessorFile ? bytes : QByteArray();
}

std::optional<ImageProcessorSettings> ImageProcessorSettings::decodeXml(const QByteArray& bytes, const ImageProcessorSettings& from)
{
    if (bytes.size() > kProcessorFile) return std::nullopt;
    QXmlStreamReader in(bytes);
    ImageProcessorSettings out = from;
    out.skipExisting = false;
    QStringList seen;
    while (!in.atEnd()) {
        in.readNext();
        if (in.isDTD() || in.hasError()) return std::nullopt;
        if (in.isStartElement()) break;
    }
    if (in.name() != QLatin1String("ImageProcessor") || !in.namespaceUri().isEmpty()) return std::nullopt;
    while (!in.atEnd()) {
        in.readNext();
        if (in.isProcessingInstruction() && in.processingInstructionTarget() == QLatin1String(kProcessorPi) && in.processingInstructionData() == QLatin1String(kSkipsExisting)) out.skipExisting = true;
        if (in.isCharacters() && !in.isWhitespace()) return std::nullopt;
        if (!in.isStartElement()) continue;
        const QString tag = in.name().toString();
        bool known = tag == QLatin1String("version"), valid = true, read = false;
        processorElements(out, [&]<class T>(const char* key, T& value) {
            if (read || !in.namespaceUri().isEmpty() || tag != QLatin1String(key)) return;
            known = read = true;
            const QString text = in.readElementText(QXmlStreamReader::ErrorOnUnexpectedElement), word = text.trimmed();
            if constexpr (std::is_same_v<T, bool>) {
                valid = word == QLatin1String("true") || word == QLatin1String("false");
                value = word == QLatin1String("true");
            } else if constexpr (std::is_same_v<T, int>) {
                const double number = word.toDouble(&valid); // une qualité peut avoir des décimales
                const bool q = &value == &out.quality;
                valid = valid && number >= 1 && number <= (q ? 12 : 30000) && (q || number == std::floor(number));
                value = valid ? static_cast<int>(std::lround(number)) : value;
            } else value = text;
        });
        if (tag == QLatin1String("version") && !read) valid = in.readElementText() == QLatin1String("1");
        else if (!known) in.skipCurrentElement(); // un élément qu'une autre version ajouterait
        if (!valid || in.hasError() || (known && seen.contains(tag))) return std::nullopt;
        seen << tag;
    }
    if (in.hasError() || (out.runAction && (out.actionSetName.isEmpty() || out.actionName.isEmpty()))) return std::nullopt;
    return out;
}

void ImageProcessorSettings::load()
{
    QSettings prefs;
    prefs.beginGroup("imageProcessor");
    processorFields(*this, [&]<class T>(const char* key, T& value) {
        const QVariant stored = prefs.value(QLatin1String(key), value);
        value = stored.value<T>();
    });
    quality = std::clamp(quality, 0, 12);
}

void ImageProcessorSettings::save() const
{
    QSettings prefs;
    prefs.beginGroup("imageProcessor");
    processorFields(*this, [&](const char* key, const auto& value) { prefs.setValue(QLatin1String(key), value); });
}

QByteArray ImageProcessorSettings::encode() const
{
    QJsonObject data{{"format", "imagine.imageProcessor"}, {"version", 1}};
    processorFields(*this, [&](const char* key, const auto& value) { data.insert(QLatin1String(key), value); });
    return QJsonDocument(data).toJson();
}

std::optional<ImageProcessorSettings> ImageProcessorSettings::decode(const QByteArray& bytes)
{
    if (bytes.size() > 262144) return std::nullopt;
    const auto data = QJsonDocument::fromJson(bytes).object();
    if (data.value("format").toString() != "imagine.imageProcessor" || data.value("version").toInt() != 1) return std::nullopt;
    ImageProcessorSettings out;
    bool valid = true;
    processorFields(out, [&]<class T>(const char* key, T& value) {
        const auto v = data.value(QLatin1String(key));
        if constexpr (std::is_same_v<T, int>) {
            value = v.toInt(-2);
            const bool index = &value == &out.actionSet || &value == &out.action;
            if (value < (index ? -1 : 0) || value > (&value == &out.quality ? 12 : 300000)) valid = false;
        } else if constexpr (std::is_same_v<T, bool>) {
            if (!v.isBool()) valid = false;
            value = v.toBool();
        } else {
            if (!v.isString() || v.toString().contains(QChar::Null)) valid = false;
            value = v.toString();
        }
    });
    if (!valid || (out.runAction && (out.actionSetName.isEmpty() || out.actionName.isEmpty()))) return std::nullopt;
    return out;
}

int jpegQuality(int q)
{
    return int(std::lround(std::clamp(q, 0, 12) / 12.0 * 99.0 + 1.0));
}

static QStringList readablePatterns()
{
    QStringList patterns{QStringLiteral("*.imagine")};
    patterns << psdfiles::patterns() << affinityfile::patterns();
    for (const char* f : {"ora", "kra", "krz", "xcf", "xcf.gz", "xcfgz", "pdn"}) patterns << QStringLiteral("*.") + QLatin1String(f);
    for (const QString& f : imageio::readableSuffixes()) patterns << QStringLiteral("*.") + f;
    return patterns;
}

bool processorReadable(const QString& path) { return QDir::match(readablePatterns(), QFileInfo(path).fileName()); }

QStringList processorFolderFiles(const QString& dir, bool subfolders)
{
    const QStringList patterns = readablePatterns();
    QStringList out;
    QDirIterator it(dir, patterns, QDir::Files, subfolders ? QDirIterator::Subdirectories : QDirIterator::NoIteratorFlags);
    while (it.hasNext()) out << it.next();
    std::sort(out.begin(), out.end(), [](const QString& a, const QString& b) {
        const int cmp = a.compare(b, Qt::CaseInsensitive);
        return cmp ? cmp < 0 : a < b;
    });
    return out;
}

QStringList processorInputFiles(const ImageProcessorSettings& st)
{
    const QDir root(st.inputDir);
    const QString input = root.canonicalPath();
    if (st.inputDir.isEmpty() || input.isEmpty()) return {};
    const QString output = st.sameLocation ? input : QDir(st.outputDir).canonicalPath();
    const QString rel = QDir(input).relativeFilePath(output);
    const bool nested = !output.isEmpty() && output != input && rel != ".." && !rel.startsWith("../") && QDir::isRelativePath(rel);
    QStringList out;
    for (const auto& file : processorFolderFiles(st.inputDir, st.subfolders)) {
        const QFileInfo f(file);
        if (nested && f.canonicalFilePath().startsWith(output + '/')) continue;
        // Au même emplacement, chaque dossier source peut avoir ses propres sous-dossiers de sortie.
        if (st.subfolders && output == input) {
            const QStringList parts = root.relativeFilePath(f.absolutePath()).split('/');
            if (st.sameLocation || st.keepStructure || parts.size() == 1) {
                const auto folder = parts.last();
                const auto suffix = f.suffix().toLower();
                if ((folder == "JPEG" && suffix == "jpg") || (folder == "PSD" && suffix == "psd") ||
                    (folder == "TIFF" && suffix == "tif")) continue;
            }
        }
        out << file;
    }
    return out;
}

QString ProcessorReport::summary() const
{
    if (cancelled) return QObject::tr("Traitement annulé avant l’écriture des fichiers.");
    return QObject::tr("Images lues %1/%2 · Fichiers écrits %3 · Renommés %4 · Ignorés %5 · Erreurs %6")
        .arg(loaded).arg(sources).arg(saved).arg(renamed).arg(skipped).arg(failures);
}

QString ProcessorReport::text() const
{
    return summary() + "\n\n" + details.join('\n') + '\n';
}

void showProcessorReport(QWidget* parent, const ProcessorReport& report)
{
    auto* dialog = new QDialog(parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setObjectName("processorReport");
    dialog->setWindowTitle(QObject::tr("Bilan du processeur d’images"));
    auto* layout = new QVBoxLayout(dialog);
    layout->addWidget(new QLabel(report.summary()));
    auto* lines = new QPlainTextEdit;
    lines->setReadOnly(true);
    lines->setPlainText(report.details.join('\n'));
    layout->addWidget(lines);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto* save = buttons->addButton(QObject::tr("Enregistrer le bilan…"), QDialogButtonBox::ActionRole);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::close);
    QObject::connect(save, &QPushButton::clicked, dialog, [dialog, report] {
        const auto path = QFileDialog::getSaveFileName(dialog, dialog->windowTitle(), "bilan.txt", QObject::tr("Texte (*.txt)"));
        if (path.isEmpty()) return;
        const auto bytes = report.text().toUtf8();
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit())
            QMessageBox::warning(dialog, dialog->windowTitle(), QObject::tr("Impossible d'écrire %1").arg(path));
    });
    layout->addWidget(buttons);
    dialog->resize(760, 410);
    dialog->show();
}

ProcessorReport processImages(const ImageProcessorSettings& st, const std::vector<ProcessorSource>& sources, QStringList& written, QStringList& errors,
                              const std::function<bool(img::Document&, QString& error)>& runAction, QWidget* parent)
{
    ProcessorReport report;
    report.sources = int(sources.size());
    if (!st.jpeg && !st.psd && !st.tiff) return report;
    if (sources.empty()) {
        report.details << QObject::tr("Aucune image à traiter.");
        return report;
    }
    const auto fail = [&](const QString& name, const QString& why) {
        ++report.failures;
        errors << QStringLiteral("%1 : %2").arg(name, why);
        report.details << QObject::tr("Erreur — %1").arg(errors.last());
    };
    const auto note = [&](const QString& source, const QStringList& notes) {
        for (const auto& message : notes) report.details << QObject::tr("Avertissement — %1 — %2").arg(source, message);
    };
    // Ouvrir le premier RAW lisible avant toute écriture, même si d’autres formats le précèdent.
    std::optional<rawio::Recipe> recipe;
    const auto raw = [&](const ProcessorSource& src, img::Document& doc, QString& error) {
        QFile file(src.path);
        if (!file.open(QIODevice::ReadOnly)) {
            error = file.errorString();
            return false;
        }
        QStringList notes;
        const bool ok = rawio::open(src.path, file.readAll(), doc, error, &notes, parent, false, &recipe);
        note(src.path, notes);
        return ok;
    };
    const bool series = !st.useOpen && st.openFirst;
    size_t first = sources.size();
    img::Document developed;
    if (series) {
        for (size_t i = 0; i < sources.size(); ++i) {
            if (!sources[i].raw) continue;
            QString error;
            if (raw(sources[i], developed, error)) {
                first = i;
                report.details << QObject::tr("Réglages RAW — %1").arg(sources[i].path);
                break;
            }
            if (error.isEmpty()) {
                report.cancelled = true;
                return report;
            }
            fail(sources[i].path, error);
        }
        if (!recipe) report.details << QObject::tr("Aucun RAW lisible. Les autres formats gardent leurs réglages.");
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const auto cursor = qScopeGuard([] { QApplication::restoreOverrideCursor(); });
    for (size_t i = 0; i < sources.size(); ++i) {
        const ProcessorSource& src = sources[i];
        if (series && src.raw && i < first) continue; // erreur déjà signalée
        const QString name = src.path.isEmpty() ? src.stem : src.path;
        QString base = st.sameLocation ? src.dir : st.outputDir;
        if (base.isEmpty()) {
            fail(name, QObject::tr("Le document n’a jamais été enregistré. Choisissez un dossier de destination."));
            continue;
        }
        if (!st.sameLocation && st.keepStructure && !src.relDir.isEmpty()) base = QDir(base).filePath(src.relDir);
        img::Document doc;
        QString error;
        if (i == first) doc = std::move(developed);
        else if (!(series && src.raw ? raw(src, doc, error) : src.load(doc, error))) {
            fail(name, error.isEmpty() ? QObject::tr("lecture impossible") : error);
            continue;
        }
        ++report.loaded;
        // Un JPEG n'a qu'un calque : l'action y voit l'image aplatie, comme le fichier. Le PSD et le TIFF la jouent sur les calques
        // (PhotoCraft). Rien ne s'écrit si elle échoue
        img::Document flat;
        const bool layered = st.psd || st.tiff;
        if (st.jpeg && st.runAction) {
            Session one(doc, name);
            one.flatten();
            flat = one.doc();
        }
        if (st.runAction && (!runAction || (layered && !runAction(doc, error)) || (st.jpeg && !runAction(flat, error)))) {
            fail(name, error.isEmpty() ? QObject::tr("Action indisponible.") : error);
            continue;
        }
        if (st.jpeg && !st.runAction) flat = doc;
        for (img::Document* d : {&doc, &flat})
            if (!st.copyright.isEmpty()) {
                d->info.copyright = st.copyright.toStdString();
                d->info.copyrightStatus = 1;
            }
        // Écrire dans le dossier cible, puis publier le fichier complet sans écraser un nom déjà pris.
        const auto publish = [&](const QString& kind, const QString& suffix, const auto& encode) {
            const QDir folder(QDir(base).filePath(kind));
            if (!folder.mkpath(".")) {
                fail(name, QObject::tr("Impossible de créer le dossier %1.").arg(folder.path()));
                return;
            }
            const auto target = [&](int n) {
                const auto stem = n ? QStringLiteral("%1_%2").arg(src.stem).arg(n) : src.stem;
                return folder.filePath(stem + '.' + suffix);
            };
            int n = 0;
            QString path = target(n);
            while (QFileInfo::exists(path) || QFileInfo(path).isSymLink()) {
                if (st.skipExisting) {
                    ++report.skipped;
                    report.details << QObject::tr("Ignoré — %1 → %2").arg(name, path);
                    return;
                }
                path = target(++n);
            }
            QTemporaryDir staging(folder.filePath(".imagine-XXXXXX"));
            if (!staging.isValid()) {
                fail(path, staging.errorString());
                return;
            }
            QFile temp(staging.filePath("export." + suffix));
            QString why;
            QStringList notes;
            const bool ok = encode(temp, why, notes);
            note(path, notes);
            if (!ok) {
                fail(name + " → " + path, why.isEmpty() ? QObject::tr("encodage impossible") : why);
                return;
            }
            temp.close();
            if (!temp.rename(path)) {
                fail(name + " → " + path, temp.errorString());
                return;
            }
            written << path;
            filebands::exported(path);
            ++report.saved;
            if (n) ++report.renamed;
            report.details << (n ? QObject::tr("Renommé — %1 → %2") : QObject::tr("Écrit — %1 → %2")).arg(name, path);
        };
        const auto bytesTo = [](QFile& file, const QByteArray& data, QString& why) {
            if (data.isEmpty()) return false;
            if (file.open(QIODevice::WriteOnly | QIODevice::NewOnly) && file.write(data) == data.size() && file.flush()) return true;
            why = file.errorString();
            return false;
        };
        const auto fitted = [](img::Document d, bool on, int width, int height) {
            if (on && width > 0 && height > 0)
                if (const auto [w, h] = img::fitSize(d.width(), d.height(), width, height, false); w != d.width() || h != d.height())
                    img::resizeDocument(d, w, h, img::Resample::Bicubic);
            return d;
        };
        if (st.psd) publish("PSD", "psd", [&](QFile& file, QString& why, QStringList& notes) {
            return psdfiles::write(file.fileName(), fitted(doc, st.psdResize, st.psdWidth, st.psdHeight), why, &notes, st.psdMaximize, st.icc);
        });
        if (st.tiff) publish("TIFF", "tif", [&](QFile& file, QString& why, QStringList& notes) {
            imageio::WriteOptions o;
            o.tiff = st.tiffLzw ? img::TiffCompression::Lzw : img::TiffCompression::None;
            o.embed = st.icc;
            o.tiffTransparency = false;
            const auto out = fitted(doc, st.tiffResize, st.tiffWidth, st.tiffHeight);
            return bytesTo(file, imageio::write(out, "tif", o, why, &notes), why);
        });
        if (st.jpeg) publish("JPEG", "jpg", [&](QFile& file, QString& why, QStringList&) {
            flat = fitted(std::move(flat), st.jpegResize, st.jpegWidth, st.jpegHeight);
            QImage image(flat.width(), flat.height(), QImage::Format_RGBA8888_Premultiplied);
            if (image.isNull()) return false;
            flat.composite(flat.bounds(), image.bits(), image.bytesPerLine());
            ExportEncoding e;
            e.dpi = flat.resolution;
            e.format = "jpg";
            e.quality = jpegQuality(st.quality);
            e.transparency = false;
            e.embed = st.icc;
            e.srgb = st.srgb;
            e.profile = imageio::shownProfile(flat);
            // Le processeur ne publie que le copyright dans les JPEG.
            e.metadata.copyright = flat.info.copyright;
            e.metadata.copyrightStatus = flat.info.copyrightStatus;
            return bytesTo(file, encodeExport(image, e, nullptr, &why), why);
        });
    }
    return report;
}

namespace {

QGroupBox* step(int n, const QString& title, QLayout* content)
{
    auto* box = new QGroupBox;
    auto* row = new QHBoxLayout(box);
    auto* number = new QLabel(QString::number(n));
    QFont f = number->font();
    f.setPointSizeF(f.pointSizeF() * 1.8);
    f.setBold(true);
    number->setFont(f);
    number->setAlignment(Qt::AlignTop);
    row->addWidget(number);
    auto* col = new QVBoxLayout;
    auto* head = new QLabel(QStringLiteral("<b>%1</b>").arg(title));
    col->addWidget(head);
    col->addLayout(content);
    row->addLayout(col, 1);
    return box;
}

QSpinBox* pixels(const QString& name)
{
    auto* s = new QSpinBox;
    s->setObjectName(name);
    s->setRange(0, 300000);
    s->setSuffix(QStringLiteral(" px"));
    s->setSpecialValueText(QStringLiteral(" "));
    return s;
}

} // namespace

ImageProcessorDialog::ImageProcessorDialog(QWidget* parent, bool hasOpenImages, const std::vector<img::ActionSet>& sets)
    : QDialog(parent), hasOpen_(hasOpenImages)
{
    setWindowTitle(tr("Processeur d'images"));
    ImageProcessorSettings st;
    st.load();
    auto* main = new QHBoxLayout(this);
    auto* left = new QVBoxLayout;
    main->addLayout(left, 1);

    // 1 : les images à traiter
    auto* g1 = new QGridLayout;
    useOpen_ = new QRadioButton(tr("Utiliser les images ouvertes"));
    useOpen_->setObjectName(QStringLiteral("ipUseOpen"));
    subfolders_ = new QCheckBox(tr("Inclure tous les sous-dossiers"));
    subfolders_->setObjectName(QStringLiteral("ipSubfolders"));
    useFolder_ = new QRadioButton;
    auto* chooseIn = new QPushButton(tr("Sélectionner un dossier…"));
    chooseIn->setObjectName(QStringLiteral("ipChooseInput"));
    inputDir_ = new QLabel;
    inputDir_->setTextFormat(Qt::PlainText);
    inputDir_->setObjectName(QStringLiteral("ipInputDir"));
    openFirst_ = new QCheckBox(tr("Ouvrir la première image pour appliquer les paramètres"));
    openFirst_->setObjectName("ipOpenFirst");
    openFirst_->setToolTip(tr("Régler le premier RAW lisible dans Camera Raw et appliquer ses réglages et son cadrage aux autres RAW."));
    g1->addWidget(useOpen_, 0, 0, 1, 2);
    g1->addWidget(subfolders_, 0, 2);
    auto* inRow = new QHBoxLayout;
    inRow->addWidget(useFolder_);
    inRow->addWidget(chooseIn);
    inRow->addWidget(inputDir_, 1);
    g1->addLayout(inRow, 1, 0, 1, 3);
    g1->addWidget(openFirst_, 2, 0, 1, 3);
    left->addWidget(step(1, tr("Sélectionner les images à traiter"), g1));
    useOpen_->setEnabled(hasOpen_);

    // 2 : l'emplacement d'enregistrement
    auto* g2 = new QGridLayout;
    sameLocation_ = new QRadioButton(tr("Enregistrer au même emplacement"));
    sameLocation_->setObjectName(QStringLiteral("ipSameLocation"));
    keepStructure_ = new QCheckBox(tr("Conserver la structure de dossiers"));
    keepStructure_->setObjectName(QStringLiteral("ipKeepStructure"));
    otherFolder_ = new QRadioButton;
    otherFolder_->setObjectName(QStringLiteral("ipOtherFolder"));
    auto* chooseOut = new QPushButton(tr("Sélectionner un dossier…"));
    chooseOut->setObjectName(QStringLiteral("ipChooseOutput"));
    outputDir_ = new QLabel;
    outputDir_->setTextFormat(Qt::PlainText);
    outputDir_->setObjectName(QStringLiteral("ipOutputDir"));
    g2->addWidget(sameLocation_, 0, 0, 1, 2);
    g2->addWidget(keepStructure_, 0, 2);
    auto* outRow = new QHBoxLayout;
    outRow->addWidget(otherFolder_);
    outRow->addWidget(chooseOut);
    outRow->addWidget(outputDir_, 1);
    g2->addLayout(outRow, 1, 0, 1, 3);
    skipExisting_ = new QCheckBox(tr("Ignorer les fichiers existants"));
    skipExisting_->setObjectName("ipSkipExisting");
    skipExisting_->setToolTip(tr("Si cette case est décochée, une copie numérotée est créée."));
    g2->addWidget(skipExisting_, 2, 0, 1, 3);
    left->addWidget(step(2, tr("Sélectionner l'emplacement d'enregistrement des images traitées"), g2));

    // 3 : le type de fichier
    auto* g3 = new QGridLayout;
    jpeg_ = new QCheckBox(tr("Enregistrer au format JPEG"));
    jpeg_->setObjectName(QStringLiteral("ipJpeg"));
    jpegResize_ = new QCheckBox(tr("Redimensionner"));
    jpegResize_->setObjectName(QStringLiteral("ipJpegResize"));
    quality_ = new QSpinBox;
    quality_->setObjectName(QStringLiteral("ipQuality"));
    quality_->setRange(0, 12);
    jpegWidth_ = pixels(QStringLiteral("ipJpegWidth"));
    jpegHeight_ = pixels(QStringLiteral("ipJpegHeight"));
    srgb_ = new QCheckBox(tr("Convertir le profil en sRVB"));
    srgb_->setObjectName(QStringLiteral("ipSrgb"));
    int r = 0;
    g3->addWidget(jpeg_, r, 0, 1, 2);
    g3->addWidget(jpegResize_, r++, 2, 1, 2);
    g3->addWidget(new QLabel(tr("Qualité :")), r, 0);
    g3->addWidget(quality_, r, 1);
    g3->addWidget(new QLabel(tr("L :")), r, 2);
    g3->addWidget(jpegWidth_, r++, 3);
    g3->addWidget(srgb_, r, 0, 1, 2);
    g3->addWidget(new QLabel(tr("H :")), r, 2);
    g3->addWidget(jpegHeight_, r++, 3);
    // PSD : le document avec ses calques
    psd_ = new QCheckBox(tr("Enregistrer au format PSD"));
    psd_->setObjectName(QStringLiteral("ipPsd"));
    psdResize_ = new QCheckBox(tr("Redimensionner"));
    psdResize_->setObjectName(QStringLiteral("ipPsdResize"));
    psdMaximize_ = new QCheckBox(tr("Maximiser la compatibilité"));
    psdMaximize_->setObjectName(QStringLiteral("ipPsdMaximize"));
    psdWidth_ = pixels(QStringLiteral("ipPsdWidth"));
    psdHeight_ = pixels(QStringLiteral("ipPsdHeight"));
    g3->addWidget(psd_, r, 0, 1, 2);
    g3->addWidget(psdResize_, r++, 2, 1, 2);
    g3->addWidget(psdMaximize_, r, 0, 1, 2);
    g3->addWidget(new QLabel(tr("L :")), r, 2);
    g3->addWidget(psdWidth_, r++, 3);
    g3->addWidget(new QLabel(tr("H :")), r, 2);
    g3->addWidget(psdHeight_, r++, 3);
    tiff_ = new QCheckBox(tr("Enregistrer au format TIFF"));
    tiff_->setObjectName(QStringLiteral("ipTiff"));
    tiffResize_ = new QCheckBox(tr("Redimensionner"));
    tiffLzw_ = new QCheckBox(tr("Compression LZW"));
    tiffLzw_->setObjectName(QStringLiteral("ipTiffLzw"));
    tiffWidth_ = pixels(QStringLiteral("ipTiffWidth"));
    tiffHeight_ = pixels(QStringLiteral("ipTiffHeight"));
    g3->addWidget(tiff_, r, 0, 1, 2);
    g3->addWidget(tiffResize_, r++, 2, 1, 2);
    g3->addWidget(tiffLzw_, r, 0, 1, 2);
    g3->addWidget(new QLabel(tr("L :")), r, 2);
    g3->addWidget(tiffWidth_, r++, 3);
    g3->addWidget(new QLabel(tr("H :")), r, 2);
    g3->addWidget(tiffHeight_, r++, 3);
    left->addWidget(step(3, tr("Type de fichier"), g3));

    // 4 : les préférences
    auto* g4 = new QGridLayout;
    // Exécuter l'action : une action du panneau Actions, sur chaque image avant son enregistrement
    runAction_ = new QCheckBox(tr("Exécuter l'action :"));
    runAction_->setObjectName(QStringLiteral("ipRunAction"));
    actionSet_ = new QComboBox;
    actionSet_->setObjectName(QStringLiteral("ipActionSet"));
    for (const img::ActionSet& a : sets) actionSet_->addItem(QString::fromStdString(a.name));
    action_ = new QComboBox;
    action_->setObjectName(QStringLiteral("ipAction"));
    std::vector<QStringList> names; // copie : la liste vit plus longtemps que l'argument
    for (const img::ActionSet& a : sets) {
        names.emplace_back();
        for (const img::Action& x : a.actions) names.back() << QString::fromStdString(x.name);
    }
    const auto fillActions = [this, names] {
        action_->clear();
        const int k = actionSet_->currentIndex();
        if (k >= 0 && k < static_cast<int>(names.size())) action_->addItems(names[static_cast<size_t>(k)]);
    };
    fillActions();
    connect(actionSet_, &QComboBox::currentIndexChanged, this, [fillActions, this] {
        fillActions();
        updateState();
    });
    connect(runAction_, &QCheckBox::toggled, this, [this] { updateState(); });
    g4->addWidget(runAction_, 0, 0);
    g4->addWidget(actionSet_, 0, 1);
    g4->addWidget(action_, 0, 2);
    g4->addWidget(new QLabel(tr("Informations de copyright :")), 1, 0);
    copyright_ = new QLineEdit;
    copyright_->setObjectName(QStringLiteral("ipCopyright"));
    g4->addWidget(copyright_, 1, 1, 1, 2);
    icc_ = new QCheckBox(tr("Inclure le profil ICC"));
    icc_->setObjectName(QStringLiteral("ipIcc"));
    g4->addWidget(icc_, 2, 0, 1, 3);
    left->addWidget(step(4, tr("Préférences"), g4));

    // Boutons, à droite comme dans Photoshop
    auto* right = new QVBoxLayout;
    auto* run = new QPushButton(tr("Exécuter"));
    run->setObjectName(QStringLiteral("ipRun"));
    run->setDefault(true);
    auto* cancel = new QPushButton(tr("Annuler"));
    auto* loadB = new QPushButton(tr("Charger…"));
    auto* saveB = new QPushButton(tr("Enregistrer…"));
    loadB->setObjectName("ipLoad");
    saveB->setObjectName("ipSave");
    const auto types = tr("Configuration du processeur d’images (*.xml *.json)");
    connect(loadB, &QPushButton::clicked, this, [this, types] {
        const auto path = QFileDialog::getOpenFileName(this, tr("Charger la configuration"), {}, types);
        if (path.isEmpty()) return;
        QString error;
        if (!loadPreset(path, error)) QMessageBox::warning(this, windowTitle(), error);
    });
    connect(saveB, &QPushButton::clicked, this, [this, types] {
        QFileDialog chooser(this, tr("Enregistrer la configuration"), {}, types);
        chooser.setAcceptMode(QFileDialog::AcceptSave);
        chooser.setDefaultSuffix("xml");
        if (chooser.exec() != QDialog::Accepted) return;
        QString error;
        if (!savePreset(chooser.selectedFiles().first(), error)) QMessageBox::warning(this, windowTitle(), error);
    });
    for (QPushButton* b : {run, cancel}) right->addWidget(b);
    right->addSpacing(12);
    for (QPushButton* b : {loadB, saveB}) right->addWidget(b);
    right->addStretch();
    main->addLayout(right);

    connect(chooseIn, &QPushButton::clicked, this, [this] {
        const QString d = QFileDialog::getExistingDirectory(this, tr("Sélectionner un dossier"), inputPath_);
        if (d.isEmpty()) return;
        inputPath_ = d;
        useFolder_->setChecked(true);
        updateState();
    });
    connect(chooseOut, &QPushButton::clicked, this, [this] {
        const QString d = QFileDialog::getExistingDirectory(this, tr("Sélectionner un dossier"), outputPath_);
        if (d.isEmpty()) return;
        outputPath_ = d;
        otherFolder_->setChecked(true);
        updateState();
    });
    for (QAbstractButton* b : std::initializer_list<QAbstractButton*>{useOpen_, useFolder_, sameLocation_, otherFolder_, jpeg_, jpegResize_, psd_, psdResize_, tiff_, tiffResize_, subfolders_})
        connect(b, &QAbstractButton::toggled, this, &ImageProcessorDialog::updateState);
    connect(run, &QPushButton::clicked, this, &ImageProcessorDialog::validate);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    applySettings(st);
}

void ImageProcessorDialog::applySettings(const ImageProcessorSettings& st)
{
    inputPath_ = st.inputDir;
    outputPath_ = st.outputDir;
    (st.useOpen && hasOpen_ ? useOpen_ : useFolder_)->setChecked(true);
    subfolders_->setChecked(st.subfolders);
    openFirst_->setChecked(st.openFirst);
    (st.sameLocation ? sameLocation_ : otherFolder_)->setChecked(true);
    keepStructure_->setChecked(st.keepStructure);
    skipExisting_->setChecked(st.skipExisting);
    jpeg_->setChecked(st.jpeg);
    quality_->setValue(st.quality);
    jpegResize_->setChecked(st.jpegResize);
    jpegWidth_->setValue(st.jpegWidth);
    jpegHeight_->setValue(st.jpegHeight);
    srgb_->setChecked(st.srgb);
    psd_->setChecked(st.psd);
    psdMaximize_->setChecked(st.psdMaximize);
    psdResize_->setChecked(st.psdResize);
    psdWidth_->setValue(st.psdWidth);
    psdHeight_->setValue(st.psdHeight);
    tiff_->setChecked(st.tiff);
    tiffLzw_->setChecked(st.tiffLzw);
    tiffResize_->setChecked(st.tiffResize);
    tiffWidth_->setValue(st.tiffWidth);
    tiffHeight_->setValue(st.tiffHeight);
    copyright_->setText(st.copyright);
    icc_->setChecked(st.icc);
    // Garder le nom même si le panneau Actions a été réorganisé. Ne jamais substituer une autre action.
    const auto choose = [](QComboBox* box, const QString& name, int index) {
        if (!name.isEmpty() && (index < 0 || index >= box->count() || box->itemText(index) != name))
            index = box->findText(name);
        box->setCurrentIndex(index >= 0 && index < box->count() ? index : 0);
        return index >= 0 && index < box->count();
    };
    const bool setFound = choose(actionSet_, st.actionSetName, st.actionSet);
    const bool actionFound = choose(action_, st.actionName, st.action);
    runAction_->setChecked(st.runAction && setFound && actionFound);
    updateState();
}

bool ImageProcessorDialog::loadPreset(const QString& path, QString& error)
{
    error.clear();
    QFile file(path);
    const QByteArray bytes = file.open(QIODevice::ReadOnly) ? file.read(kProcessorFile + 1) : QByteArray();
    const QByteArray start = bytes.first(std::min<qsizetype>(bytes.size(), 64)).trimmed();
    const auto st = start.startsWith('<') || start.startsWith("\xef\xbb\xbf") ? ImageProcessorSettings::decodeXml(bytes, settings()) : ImageProcessorSettings::decode(bytes);
    if (!st) {
        error = tr("Configuration du processeur d’images illisible ou non prise en charge.");
        return false;
    }
    const auto previous = settings();
    applySettings(*st);
    if (st->runAction && !runAction_->isChecked()) {
        applySettings(previous);
        error = tr("Action introuvable dans le panneau Actions (%1 / %2).").arg(st->actionSetName, st->actionName);
        return false;
    }
    return true;
}

bool ImageProcessorDialog::savePreset(const QString& path, QString& error) const
{
    error.clear();
    QSaveFile file(path);
    const bool xml = path.endsWith(QLatin1String(".xml"), Qt::CaseInsensitive);
    const auto data = xml ? settings().encodeXml() : settings().encode();
    if (data.isEmpty()) {
        error = tr("Un fichier de configuration de Photoshop commence à la qualité 1 et s'arrête à 30 000 pixels de côté. Enregistrez en .json pour garder ces réglages.");
        return false;
    }
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        error = tr("Impossible d'écrire %1").arg(path);
        return false;
    }
    return true;
}

void ImageProcessorDialog::updateState()
{
    const QFontMetrics fm(inputDir_->font());
    inputDir_->setText(fm.elidedText(inputPath_, Qt::ElideMiddle, 260));
    inputDir_->setToolTip(inputPath_);
    outputDir_->setText(fm.elidedText(outputPath_, Qt::ElideMiddle, 260));
    outputDir_->setToolTip(outputPath_);
    subfolders_->setEnabled(useFolder_->isChecked());
    openFirst_->setEnabled(useFolder_->isChecked());
    keepStructure_->setEnabled(useFolder_->isChecked() && subfolders_->isChecked() && otherFolder_->isChecked());
    for (QWidget* w : std::initializer_list<QWidget*>{quality_, jpegResize_, srgb_}) w->setEnabled(jpeg_->isChecked());
    jpegWidth_->setEnabled(jpeg_->isChecked() && jpegResize_->isChecked());
    jpegHeight_->setEnabled(jpeg_->isChecked() && jpegResize_->isChecked());
    psdResize_->setEnabled(psd_->isChecked());
    psdMaximize_->setEnabled(psd_->isChecked());
    for (QWidget* w : {psdWidth_, psdHeight_}) w->setEnabled(psd_->isChecked() && psdResize_->isChecked());
    for (QWidget* w : std::initializer_list<QWidget*>{tiffLzw_, tiffResize_}) w->setEnabled(tiff_->isChecked());
    for (QSpinBox* b : {tiffWidth_, tiffHeight_}) b->setEnabled(tiff_->isChecked() && tiffResize_->isChecked());
    // Exécuter l'action : il faut une action dans le panneau Actions
    runAction_->setEnabled(actionSet_->count() > 0);
    actionSet_->setEnabled(runAction_->isEnabled() && runAction_->isChecked());
    action_->setEnabled(runAction_->isEnabled() && runAction_->isChecked() && action_->count() > 0);
}

void ImageProcessorDialog::validate()
{
    const ImageProcessorSettings st = settings();
    // Les messages de Photoshop
    if (!st.jpeg && !st.psd && !st.tiff) {
        QMessageBox::warning(this, windowTitle(), tr("Vous devez enregistrer au moins un type de fichier."));
        return;
    }
    if (!st.useOpen && (st.inputDir.isEmpty() || !QFileInfo(st.inputDir).isDir())) {
        QMessageBox::warning(this, windowTitle(), tr("Sélectionnez un dossier source."));
        return;
    }
    if (!st.sameLocation && (st.outputDir.isEmpty() || !QFileInfo(st.outputDir).isDir())) {
        QMessageBox::warning(this, windowTitle(), tr("Sélectionnez un dossier de destination."));
        return;
    }
    if ((st.jpeg && st.jpegResize && (st.jpegWidth <= 0 || st.jpegHeight <= 0)) || (st.psd && st.psdResize && (st.psdWidth <= 0 || st.psdHeight <= 0)) ||
        (st.tiff && st.tiffResize && (st.tiffWidth <= 0 || st.tiffHeight <= 0))) {
        QMessageBox::warning(this, windowTitle(), tr("Indiquez une largeur et une hauteur pour le redimensionnement."));
        return;
    }
    st.save();
    accept();
}

ImageProcessorSettings ImageProcessorDialog::settings() const
{
    ImageProcessorSettings st;
    st.useOpen = useOpen_->isChecked();
    st.inputDir = inputPath_;
    st.subfolders = subfolders_->isChecked();
    st.openFirst = openFirst_->isEnabled() && openFirst_->isChecked();
    st.skipExisting = skipExisting_->isChecked();
    st.sameLocation = sameLocation_->isChecked();
    st.outputDir = outputPath_;
    st.keepStructure = keepStructure_->isEnabled() && keepStructure_->isChecked();
    st.jpeg = jpeg_->isChecked();
    st.quality = quality_->value();
    st.jpegResize = jpegResize_->isChecked();
    st.jpegWidth = jpegWidth_->value();
    st.jpegHeight = jpegHeight_->value();
    st.psd = psd_->isChecked();
    st.psdMaximize = psdMaximize_->isChecked();
    st.psdResize = psdResize_->isChecked();
    st.psdWidth = psdWidth_->value();
    st.psdHeight = psdHeight_->value();
    st.srgb = srgb_->isChecked();
    st.tiff = tiff_->isChecked();
    st.tiffLzw = tiffLzw_->isChecked();
    st.tiffResize = tiffResize_->isChecked();
    st.tiffWidth = tiffWidth_->value();
    st.tiffHeight = tiffHeight_->value();
    st.copyright = copyright_->text();
    st.icc = icc_->isChecked();
    st.runAction = runAction_->isChecked() && action_->count() > 0;
    st.actionSet = actionSet_->currentIndex();
    st.action = action_->currentIndex();
    st.actionSetName = actionSet_->currentText();
    st.actionName = action_->currentText();
    return st;
}

// Automatisation, jeux de données, scripts, exportation de calques, piles et assemblages.
#include "mainwindow.h"
#include "filebands.h"
#include "mainwindow_p.h"

#include "actionspanel.h"
#include "affinityfile.h"
#include "aligndialogs.h"
#include "batchdialog.h"
#include "canvaswidget.h"
#include "colordialogs.h"
#include "contactsheet.h"
#include "core/artboard.h"
#include "core/exif.h"
#include "core/imagefile.h"
#include "core/memory.h"
#include "core/psd/atn.h"
#include "core/psd/psd.h"
#include "core/scancrop.h"
#include "core/smartobject.h"
#include "core/stack.h"
#include "documentarea.h"
#include "documentio.h"
#include "fileinfodialog.h"
#include "imageio.h"
#include "imageprocessor.h"
#include "krafile.h"
#include "orafile.h"
#include "pdfsave.h"
#include "psdfiles.h"
#include "rawopen.h"
#include "savewebdialog.h"
#include "scriptevents.h"
#include "session.h"
#include "startfolder.h"
#include "variablesdialogs.h"

#include <QAbstractItemModel>
#include <QAbstractItemView>
#include <QApplication>
#include <QByteArray>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDate>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHash>
#include <QIODevice>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QLocale>
#include <QObject>
#include <QScopedValueRollback>
#include <QPoint>
#include <QPointer>
#include <QProgressDialog>
#include <QPushButton>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QSize>
#include <QSpinBox>
#include <QStatusBar>
#include <QString>
#include <QStringList>
#include <QVBoxLayout>
#include <QtAlgorithms>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace mainwindow;

int MainWindow::contactSheet(const ContactSheetSettings& st)
{
    std::vector<ContactSheetSource> sources;
    if (st.source == 0) {
        for (int i = 0; i < tabs_->count(); ++i)
            if (auto* c = canvasAt(i)) {
                const img::Document copy = c->session()->doc();
                sources.push_back({c->session()->title(), c->session()->title(), QString(), [copy](img::Document& d) {
                                       d = copy;
                                       return true;
                                   }});
            }
    } else {
        readStopped_ = false;
        const QStringList files = st.source == 1 ? (st.folder.isEmpty() ? QStringList() : processorFolderFiles(st.folder, st.subfolders)) : st.files;
        for (const QString& path : files) {
            const QFileInfo f(path);
            sources.push_back({f.fileName(), f.completeBaseName(), f.absolutePath(), [this, path](img::Document& d) {
                                   if (readStopped_) return false; // Annuler arrête toute la planche
                                   const bool read = readDocument(path, d);
                                   if (read && !prefs_.ignoreExifProfile) img::tagExifSrgb(d);
                                   return read;
                               }});
        }
    }
    QStringList errors;
    constexpr img::ColorMode sheet[] = {img::ColorMode::Grayscale, img::ColorMode::Rgb, img::ColorMode::Cmyk, img::ColorMode::Lab};
    colorui::awaitWorking(img::ColorMode::Rgb); // la page naît en RVB, sans profil
    colorui::awaitWorking(sheet[std::clamp(st.mode, 0, 3)]);
    std::vector<img::Document> pages = makeContactSheets(sources, st, &errors);
    if (st.source != 0 && readStopped_) return -1;
    int n = 0;
    for (img::Document& page : pages) {
        auto* session = new Session(std::move(page), tr("Planche contact II"));
        session->setUnsaved(true); // jamais enregistré : le fermer demande de l'enregistrer (PhotoCraft #29212)
        session->setUntitledName(QStringLiteral("ContactSheet-%1").arg(++n, 3, 10, QLatin1Char('0')));
        addCanvas(session);
    }
    return n;
}

img::ImageLoader MainWindow::dataSetLoader(Session* s)
{
    const QString base = s && !s->path().isEmpty() ? QFileInfo(s->path()).absolutePath() : QString();
    return [this, base](const std::string& path) {
        img::LoadedImage got;
        QString file = QString::fromStdString(path);
        if (QFileInfo(file).isRelative() && !base.isEmpty()) file = QDir(base).filePath(file);
        if (file.isEmpty() || !QFileInfo(file).isFile()) {
            got.missing = true;
            return got;
        }
        auto doc = std::make_shared<img::Document>();
        QString failure;
        if (!readDocument(file, *doc, {}, &failure)) {
            got.error = failure.toStdString();
            return got;
        }
        got.doc = std::move(doc);
        return got;
    };
}

bool MainWindow::applyDataSet(Session* s, int index)
{
    QString error;
    if (s->applyDataSet(index, dataSetLoader(s), error)) return true;
    if (!error.isEmpty()) QMessageBox::warning(this, tr("Appliquer l'ensemble de données"), error);
    return false;
}

void MainWindow::variablesDialog(bool dataSets)
{
    Session* s = idleSession();
    if (!s) return;
    VariablesDialog d(this, s, dataSets ? VariablesDialog::Page::DataSets : VariablesDialog::Page::Define, [this, s](int index) { return applyDataSet(s, index); });
    d.exec();
    updateActions();
}

void MainWindow::applyDataSetDialog()
{
    Session* s = idleSession();
    if (!s || s->doc().variables.dataSets.empty()) return;
    QStringList names;
    for (const img::DataSet& set : s->doc().variables.dataSets) names << QString::fromStdString(set.name);
    const img::ImageLoader load = dataSetLoader(s);
    ApplyDataSetDialog d(
        this, names, std::max(0, s->doc().variables.active),
        [s, load](int index) {
            QString error;
            if (index < 0) s->endDataSetPreview();
            else s->previewDataSet(index, load, error);
        },
        [this, s](int index) { return applyDataSet(s, index); });
    d.exec();
}

void MainWindow::importDataSets()
{
    Session* s = idleSession();
    if (!s || s->doc().variables.defs.empty()) return;
    ImportDataSetDialog d(this);
    if (d.exec() != QDialog::Accepted) return;
    QFile f(d.path());
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, tr("Importer un ensemble de données"), tr("« %1 » n'a pas pu être lu.").arg(QFileInfo(d.path()).fileName()));
        return;
    }
    const QByteArray raw = f.readAll();
    std::string text, error;
    if (!img::decodeDataSets(std::vector<uint8_t>(raw.begin(), raw.end()), d.encoding(), text, error)) {
        QMessageBox::warning(this, tr("Importer un ensemble de données"), tr("Ce fichier ne peut pas être lu : %1.").arg(QString::fromStdString(error)));
        return;
    }
    std::vector<img::DataSet> sets;
    img::DataImportProblem problem{};
    if (!img::readDataSets(s->doc().variables, text, d.options(), sets, problem, tr("Ensemble de données %1").toStdString())) {
        QMessageBox::warning(this, tr("Importer un ensemble de données"), dataImportProblemText(problem));
        return;
    }
    s->importDataSets(std::move(sets), d.options().replace);
    updateActions();
}

void MainWindow::exportDataSets()
{
    Session* s = idleSession();
    if (!s || s->doc().variables.dataSets.empty()) return;
    ExportDataSetsDialog d(this);
    if (d.exec() != QDialog::Accepted) return;
    const img::Variables vars = s->doc().variables;
    std::vector<std::string> names;
    std::pair<std::string, std::string> clash;
    if (!img::dataSetFileNames(vars, s->title().toStdString(), d.naming(), names, clash)) {
        QMessageBox::warning(this, tr("Exporter les ensembles de données"),
                             tr("Les ensembles de données « %1 » et « %2 » donneraient le même fichier ; ajoutez {index} au nom de fichier pour les distinguer.")
                                 .arg(QString::fromStdString(clash.first), QString::fromStdString(clash.second)));
        return;
    }
    bool missing = false; // le dernier échec vient d'une image de remplacement introuvable
    const img::ImageLoader load = [&missing, read = dataSetLoader(s)](const std::string& path) {
        img::LoadedImage image = read(path);
        missing = missing || image.missing;
        return image;
    };
    QProgressDialog progress(this);
    progress.setObjectName(QStringLiteral("dataSetsProgress"));
    progress.setWindowTitle(tr("Exporter les ensembles de données"));
    progress.setCancelButtonText(tr("Annuler"));
    progress.setRange(0, static_cast<int>(names.size()));
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(500);
    QString failure;
    QStringList skipped;
    int written = 0;
    bool stopped = false;
    for (size_t i = 0; i < names.size() && failure.isEmpty(); ++i) {
        // Annuler arrête entre deux ensembles : les fichiers déjà écrits restent, aucun n'est écrit à moitié (PhotoCraft #26698)
        progress.setLabelText(tr("Exportation de l'ensemble de données %1 sur %2 : %3").arg(i + 1).arg(names.size()).arg(QString::fromStdString(vars.dataSets[i].name)));
        progress.setValue(static_cast<int>(i));
        QApplication::processEvents();
        if (progress.wasCanceled()) {
            stopped = true;
            break;
        }
        missing = false;
        // Chaque ensemble appliqué au document le temps de l'écrire, puis retiré : le document ne change pas
        QString error;
        if (!s->previewDataSet(static_cast<int>(i), load, error)) {
            const QString set = QString::fromStdString(vars.dataSets[i].name);
            // Image introuvable avant le dernier ensemble : passer au suivant, ou s'arrêter là (PhotoCraft #13767)
            if (missing && i + 1 < names.size()) {
                if (QMessageBox::question(this, tr("Exporter les ensembles de données"),
                                          tr("L'ensemble de données « %1 » n'a pas pu être appliqué : une image de remplacement est introuvable. Continuer avec l'ensemble suivant ?").arg(set),
                                          QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) == QMessageBox::Yes) {
                    skipped << set;
                    continue;
                }
                stopped = true;
                break;
            }
            failure = error.isEmpty() ? tr("L'ensemble de données « %1 » n'a pas pu être appliqué.").arg(set) : error;
            break;
        }
        std::string why;
        const std::vector<uint8_t> bytes = img::writePsd(s->doc(), why);
        s->endDataSetPreview();
        const QString path = QDir(d.folder()).filePath(QString::fromStdString(names[i]));
        if (failure = documentio::keptOriginal(s, path); !failure.isEmpty()) break;
        QDir().mkpath(QFileInfo(path).absolutePath());
        QSaveFile out(path);
        if (bytes.empty() || !out.open(QIODevice::WriteOnly) || out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<qint64>(bytes.size())) != static_cast<qint64>(bytes.size()) || !out.commit()) {
            failure = tr("« %1 » n'a pas pu être écrit%2").arg(QDir::toNativeSeparators(path), why.empty() ? QStringLiteral(".") : QStringLiteral(" : %1.").arg(QString::fromStdString(why)));
            break;
        }
        ++written;
        filebands::exported(path);
    }
    progress.reset();
    if (failure.isEmpty() && !stopped) d.remember(); // seule une exportation menée au bout se retient
    if (!failure.isEmpty()) QMessageBox::warning(this, tr("Exporter les ensembles de données"), failure);
    else if (stopped) statusBar()->showMessage(tr("Exportation arrêtée : %n fichier(s) écrit(s) dans %1", nullptr, written).arg(QDir::toNativeSeparators(d.folder())), 8000);
    else if (!skipped.isEmpty()) statusBar()->showMessage(tr("%n fichier(s) écrit(s) ; ensembles ignorés : %1", nullptr, written).arg(skipped.join(QStringLiteral(", "))), 8000);
    else statusBar()->showMessage(tr("%n fichier(s) écrit(s) dans %1", nullptr, written).arg(QDir::toNativeSeparators(d.folder())), 8000);
}

int MainWindow::exportLayers(Session* s, const QString& dir, const QString& prefix, const QString& format, bool visibleOnly, bool trim, bool icc, int jpegQuality,
                             img::TiffCompression tiff, fileexport::Options options)
{
    int written = 0;
    std::vector<Session::LayerFile> files = s->layerFileNames(prefix, visibleOnly);
    if (fileexport::suffix(format) == QLatin1String("png")) // un PNG a des tirets pour les espaces (PhotoCraft)
        for (Session::LayerFile& f : files) f.name.replace(QLatin1Char(' '), QLatin1Char('-'));
    // Un calque de réglage n'a pas de pixels à lui : un fichier vide en PNG et en JPEG, s'il est hors des groupes et que son
    // masque ne cache rien, aucun ailleurs (PhotoCraft #13966)
    const bool blank = fileexport::suffix(format) == QLatin1String("png") || format == QLatin1String("jpg");
    std::erase_if(files, [&](const Session::LayerFile& f) {
        const img::Layer& l = s->doc().layer(f.layer);
        const bool masked = l.vmask || (l.mask && (!l.mask->more.empty() || l.mask->inverted || (l.mask->enabled && (l.mask->outside() < 255 || !l.mask->bounds().empty()))));
        return l.adjustment && (!blank || masked || l.depth > 0);
    });
    // Un nom qu'aucun disque n'accepte arrête tout avant le premier fichier (PhotoCraft #15201)
    for (const Session::LayerFile& f : files)
        if (const QString name = f.name + QLatin1Char('.') + fileexport::suffix(format); QFile::encodeName(name).size() > 255) {
            QMessageBox::warning(this, tr("Exportation impossible"),
                                 tr("Le nom du fichier du calque « %1 » dépasse 255 octets. Raccourcissez le nom du calque ou le préfixe.").arg(QString::fromStdString(s->doc().layer(f.layer).name)));
            return -1;
        }
    // Un TIFF sans compression ou en LZW est posé sur du blanc (PhotoCraft #13967)
    const bool white = format == QLatin1String("tif") && (tiff == img::TiffCompression::None || tiff == img::TiffCompression::Lzw) &&
                       s->doc().color.format.mode == img::ColorMode::Rgb && s->doc().color.format.sample != img::SampleType::F32;
    for (const Session::LayerFile& f : files) {
        if (const QString kept = documentio::keptOriginal(s, QDir(dir).filePath(f.name + QLatin1Char('.') + fileexport::suffix(format))); !kept.isEmpty()) {
            QMessageBox::warning(this, tr("Exportation impossible"), kept);
            return -1;
        }
        if (format == QLatin1String("psd")) { // le calque lui-même, dans ses groupes (PhotoCraft)
            auto one = psdfiles::layerDocument(s->doc(), f.layer, trim);
            if (!one) one = psdfiles::layerDocument(s->doc(), f.layer, false);
            if (!one) continue;
            QString why;
            if (!psdfiles::write(dir + QLatin1Char('/') + f.name + QStringLiteral(".psd"), *one, why)) {
                QMessageBox::warning(this, tr("Exportation impossible"), tr("« %1 » n'a pas pu être exporté :\n%2").arg(f.name, why));
                return -1;
            }
            filebands::exportNoticed(why);
            ++written;
            continue;
        }
        QPoint corner;
        QImage image = s->renderLayerAlone(f.layer, trim, &corner);
        if (image.isNull()) image = s->renderLayerAlone(f.layer, false, &corner); // calque vide : rien à rogner (PhotoCraft)
        if (image.isNull()) continue;
        if (format == QLatin1String("pdf")) {
            // Le calque seul ; un texte ou une forme simple y reste en vecteurs
            img::Document one = s->doc();
            img::Layer l = one.layer(f.layer);
            if (!trim && (l.text || l.shape)) {
                l.depth = 0;
                l.visible = true;
                l.clipped = false;
                one.restore({std::move(l)}, 0, one.selection());
            } else one.isolateLayer(f.layer);
            // Un calque de pixels : dans le mode du document, comme l'image entière
            const bool pixels = trim || !(s->doc().layer(f.layer).text || s->doc().layer(f.layer).shape);
            const PdfSaveResult pdf = pixels ? PdfSaveResult{imageToPdf(one, {corner.x(), corner.y(), image.width(), image.height()}, icc), {}, {}} : documentToPdf(one, icc);
            QFile out(dir + QLatin1Char('/') + f.name + QStringLiteral(".pdf"));
            if (pdf.bytes.isEmpty() || !out.open(QIODevice::WriteOnly) || out.write(pdf.bytes) != pdf.bytes.size()) {
                QMessageBox::warning(this, tr("Exportation impossible"),
                                     tr("« %1 » n'a pas pu être exporté :\n%2").arg(f.name, pdf.bytes.isEmpty() ? pdf.error : out.errorString()));
                return -1;
            }
            filebands::exported(out.fileName());
            ++written;
            continue;
        }
        imageio::WriteOptions o;
        // Qualité de 0 à 12 ; sans elle, celle du codeur (90, PhotoCraft EncodeOptions)
        o.quality = jpegQuality >= 0 ? img::jpegQualityPercent(jpegQuality) : 90;
        o.tiff = tiff;
        if (format == QLatin1String("tif") && tiff == img::TiffCompression::Jpeg) {
            o.tiffTransparency = false;
            o.tiffLayout.jpegQuality = jpegQuality >= 0 ? jpegQuality : img::jpegQualityStep(o.quality);
        } else if (white) o.tiffTransparency = false;
        o.embed = icc;
        const QString path = QDir(dir).filePath(f.name + QLatin1Char('.') + fileexport::suffix(format));
        QString why;
        if (!fileexport::write(s->doc(), std::move(image), path, format, o, options, &why)) {
            QMessageBox::warning(this, tr("Exportation impossible"), why);
            return -1;
        }
        ++written;
    }
    return written;
}

void MainWindow::layersToFiles()
{
    Session* s = idleSession();
    if (!s) return;
    if (s->doc().layerCount() == 1 && s->doc().hasBackground()) { // rien à séparer (PhotoCraft #13968)
        QMessageBox::warning(this, tr("Calques vers fichiers"), tr("Cette commande demande un document à plusieurs calques."));
        return;
    }
    // La boîte de Photoshop : Destination, Préfixe du nom de fichier, Calques visibles uniquement, Type de fichier,
    // Inclure le profil ICC, options du format, Rogner les calques
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Exporter les calques vers des fichiers"));
    auto* form = new QFormLayout(&dlg);
    QSettings settings;
    auto* destRow = new QHBoxLayout;
    auto* dest = new QLineEdit(settings.value(QStringLiteral("export/layersDir"), s->path().isEmpty() ? QDir::homePath() : QFileInfo(s->path()).path()).toString());
    dest->setObjectName(QStringLiteral("layersDir"));
    auto* browse = new QPushButton(tr("Parcourir…"));
    destRow->addWidget(dest, 1);
    destRow->addWidget(browse);
    connect(browse, &QPushButton::clicked, &dlg, [&] {
        const QString d = QFileDialog::getExistingDirectory(&dlg, tr("Destination"), dest->text());
        if (!d.isEmpty()) dest->setText(d);
    });
    const QString base = s->path().isEmpty() ? s->title() : QFileInfo(s->path()).completeBaseName();
    auto* prefix = new QLineEdit(base);
    prefix->setObjectName(QStringLiteral("layersPrefix"));
    auto* visibleOnly = new QCheckBox(tr("Calques visibles uniquement"));
    visibleOnly->setObjectName(QStringLiteral("layersVisibleOnly"));
    visibleOnly->setChecked(true);
    form->addRow(tr("Destination :"), destRow);
    form->addRow(tr("Préfixe du nom de fichier :"), prefix);
    form->addRow(QString(), visibleOnly);
    const fileexport::FormatFields fields(form, QStringLiteral("export/layers"), QStringLiteral("layers"));
    auto* type = fields.type;
    // Options du format : la qualité d'un JPEG (0 à 12, case à cocher : PhotoCraft export_quality, 10 au départ) et la
    // compression d'un TIFF (Photoshop)
    auto* qualityOn = new QCheckBox(tr("Qualité :"));
    qualityOn->setObjectName(QStringLiteral("layersQualityOn"));
    auto* quality = new QSpinBox;
    quality->setObjectName(QStringLiteral("layersQuality"));
    quality->setRange(0, 12);
    quality->setValue(10);
    auto* tiffCompression = new QComboBox;
    tiffCompression->setObjectName(QStringLiteral("layersTiffCompression"));
    tiffCompression->addItem(tr("Sans"), int(img::TiffCompression::None));
    tiffCompression->addItem(QStringLiteral("LZW"), int(img::TiffCompression::Lzw));
    tiffCompression->addItem(QStringLiteral("ZIP"), int(img::TiffCompression::Deflate));
    tiffCompression->addItem(tr("JPEG (fond blanc)"), int(img::TiffCompression::Jpeg));
    const auto syncFormat = [=] {
        const QString t = type->currentData().toString();
        const bool tiff = t == QLatin1String("tif");
        const bool jpeg = t == QLatin1String("jpg") || (tiff && tiffCompression->currentData().toInt() == int(img::TiffCompression::Jpeg));
        qualityOn->setEnabled(jpeg);
        quality->setEnabled(jpeg && qualityOn->isChecked());
        tiffCompression->setEnabled(tiff);
    };
    connect(type, &QComboBox::currentIndexChanged, &dlg, syncFormat);
    connect(tiffCompression, &QComboBox::currentIndexChanged, &dlg, syncFormat);
    connect(qualityOn, &QCheckBox::toggled, &dlg, syncFormat);
    syncFormat();
    auto* trim = new QCheckBox(tr("Rogner les calques"));
    trim->setObjectName(QStringLiteral("layersTrim"));
    form->addRow(qualityOn, quality);
    form->addRow(tr("Compression TIFF :"), tiffCompression);
    form->addRow(QString(), trim);
    auto* help = new QLabel(tr("Indiquez le format et l'emplacement d'enregistrement de chaque calque."));
    help->setWordWrap(true);
    form->addRow(help);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    buttons->addButton(tr("Exécuter"), QDialogButtonBox::AcceptRole);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return;
    const QString dir = dest->text();
    // Une destination vide ou absente est refusée, jamais créée (PhotoCraft d4309845ab)
    if (dir.trimmed().isEmpty() || !QDir(dir).exists()) {
        QMessageBox::warning(this, tr("Exportation impossible"),
                             dir.trimmed().isEmpty() ? tr("Indiquez une destination.") : tr("Le dossier « %1 » n'existe pas.").arg(dir));
        return;
    }
    settings.setValue(QStringLiteral("export/layersDir"), dir);
    const auto options = fields.save();
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const int n = exportLayers(s, dir, prefix->text(), type->currentData().toString(), visibleOnly->isChecked(), trim->isChecked(), fields.icc->isChecked(),
                               qualityOn->isChecked() ? quality->value() : -1, static_cast<img::TiffCompression>(tiffCompression->currentData().toInt()), options);
    QApplication::restoreOverrideCursor();
    if (n >= 0) QMessageBox::information(this, tr("Calques vers fichiers"), tr("Le script Calques vers fichiers a abouti (%n fichier(s)).", nullptr, n));
}

// Fichier › Automatisation › Rogner et redresser les photos (règles de PhotoCraft) : les photos posées sur un
// scan (l'image fusionnée, dans la sélection s'il y en a une) s'ouvrent chacune droite dans un nouveau document ;
// le document d'origine ne change pas, sauf sa sélection.
void MainWindow::cropAndStraightenPhotos()
{
    Session* s = idleSession();
    if (!s || !img::canCropAndStraighten(s->doc())) return;
    // Plusieurs calques choisis, sans groupe parmi eux : refusé avant tout changement (PhotoCraft 6494914b68)
    if (const auto chosen = s->doc().selectedLayers(); chosen.size() > 1 && std::ranges::none_of(chosen, [&](int i) { return s->doc().layer(i).group; })) {
        QMessageBox::warning(this, tr("Imagine"), tr("Plusieurs calques sont sélectionnés. Sélectionnez un seul calque pour rogner ses photos."));
        return;
    }
    bool none = false;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    auto photos = img::cropAndStraighten(s->doc(), tr("Arrière-plan").toStdString(), &none);
    QApplication::restoreOverrideCursor();
    if (none) {
        QMessageBox::warning(this, tr("Imagine"), tr("Aucun pixel n'est sélectionné à plus de 50 %."));
        return;
    }
    if (photos.empty()) {
        QMessageBox::information(this, tr("Imagine"), tr("Aucune photo n'a été trouvée sur un fond uniforme."));
        return;
    }
    // La sélection a servi : elle s'en va, en une étape (PhotoCraft #29955)
    if (s->doc().hasSelection()) s->selectMask({}, tr("Rogner et redresser les photos"));
    const QString source = QFileInfo(s->title()).completeBaseName().isEmpty() ? s->title() : QFileInfo(s->title()).completeBaseName();
    CanvasWidget* first = nullptr;
    for (size_t k = 0; k < photos.size(); ++k) {
        auto* session = new Session(std::move(photos[k]), tr("Ouvrir"));
        session->setUnsaved(true); // jamais enregistré : le fermer demande de l'enregistrer (PhotoCraft #29212)
        session->setUntitledName(tr("%1 copie %2").arg(source, QString::number(k + 1)));
        CanvasWidget* made = addCanvas(session);
        if (!first) first = made;
    }
    if (first) tabs_->setCurrentIndex(area_->indexOf(first)); // la première photo devant, non la dernière (PhotoCraft #29950)
}

bool MainWindow::browseScript(const QString& given)
{
    const QString title = tr("Parcourir");
    // Lecture d'une action : le fichier enregistré dans l'étape, sans boîte
    QString path = given;
    if (path.isEmpty())
        if (const auto values = actionsPanel_->takeStepValues(); values && !values->empty()) path = QString::fromStdString(values->front());
    if (path.isEmpty()) path = browseScriptPath_;
    if (path.isEmpty()) {
        // La boîte de Photoshop : « Charger », un seul filtre pour les scripts, dans le dossier du dernier script
        QSettings st;
        path = QFileDialog::getOpenFileName(this, tr("Charger"), st.value(QStringLiteral("scripts/lastDir")).toString(),
                                            tr("Fichiers de script (*.psjs *.ccjs *.jsx *.js *.jsxbin *.json *.txt)"));
        if (path.isEmpty()) return false;
        st.setValue(QStringLiteral("scripts/lastDir"), QFileInfo(path).absolutePath());
    }
    const auto refuse = [&](const QString& why) {
        QMessageBox::warning(this, title, why);
        return false;
    };
    if (img::isExtendScript(path.toStdString()))
        return refuse(tr("Les scripts d'Imagine sont en JSON ou des listes de commandes (une « commande.id [réglages] » par ligne), "
                         "pas de l'ExtendScript de Photoshop (.js, .jsx)."));
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return refuse(tr("« %1 » n'a pas pu être lu :\n%2").arg(QFileInfo(path).fileName(), file.errorString()));
    std::vector<img::ActionStep> steps;
    std::string error;
    if (!img::parseScript(file.readAll().toStdString(), steps, error)) return refuse(QString::fromStdString(error));
    for (img::ActionStep& s : steps) {
        const QString id = QString::fromStdString(s.command);
        if (!commands_.contains(id)) return refuse(tr("Commande inconnue dans le script : %1").arg(id));
        s.label = labels_.value(id, id).toStdString();
    }
    if (scriptDepth_ >= 16) return refuse(tr("Les scripts sont imbriqués sur plus de 16 niveaux."));
    // Enregistrée dans une action, l'étape nomme le fichier : la lecture relance le fichier
    actionsPanel_->recordValues({path.toStdString()}, {tr("Script : %1").arg(QFileInfo(path).fileName()).toStdString()});
    ++scriptDepth_;
    const bool ok = actionsPanel_->playSteps(steps);
    --scriptDepth_;
    if (ok) statusBar()->showMessage(tr("Script %1 exécuté").arg(QFileInfo(path).fileName()), 6000);
    return ok;
}

QStringList MainWindow::generateImageAssets(Session* s, const QString& given, QStringList* errorsOut)
{
    QStringList files, errors;
    QString dir = given;
    if (dir.isEmpty() && !s->path().isEmpty()) {
        const QFileInfo f(s->path());
        dir = f.dir().filePath(f.completeBaseName() + QStringLiteral("-assets"));
    }
    if (dir.isEmpty()) return files;
    const img::Document& doc = s->doc();
    const double dpi = std::max(1.0, doc.resolution);
    // Du bas vers le haut : le dernier calque « default » donne les variantes, et de deux calques qui écrivent le même fichier
    // celui du bas le garde (PhotoCraft #29971)
    std::vector<img::web::AssetDefault> variants;
    std::vector<std::vector<std::pair<int, img::web::AssetSpec>>> byLayer;
    for (int i = 0; i < doc.layerCount(); ++i) {
        const img::Layer& l = doc.layer(i);
        if (auto d = img::web::parseAssetDefaults(l.name, dpi)) {
            variants = std::move(*d);
            continue;
        }
        if (l.adjustment || l.filterLayer) continue;
        std::vector<std::pair<int, img::web::AssetSpec>> specs;
        std::vector<std::string> why;
        std::vector<img::web::AssetSpec> named = img::web::parseAssetName(l.name, dpi, &why);
        if (!why.empty()) {
            QStringList reasons;
            for (const std::string& r : why) reasons << QString::fromStdString(r);
            errors << tr("%1 : %2").arg(QString::fromStdString(l.name), reasons.join(QStringLiteral(", ")));
        }
        for (img::web::AssetSpec& spec : named) specs.emplace_back(i, std::move(spec));
        byLayer.push_back(std::move(specs));
    }
    if (variants.empty()) variants.emplace_back();
    const auto relative = [](const img::web::AssetSpec& spec, const img::web::AssetDefault& v) {
        const QString file = QString::fromStdString(spec.file);
        const qsizetype dot = file.lastIndexOf(QLatin1Char('.'));
        return QString::fromStdString(v.folder) + file.left(dot) + QString::fromStdString(v.suffix) + file.mid(dot);
    };
    const auto fileKey = [](const QString& rel) { return rel.toLower().replace(QLatin1Char('\\'), QLatin1Char('/')); };
    // Les noms se multiplient par les variantes : 4 096 fichiers et 65 536 noms au plus, sinon rien n'est écrit (PhotoCraft)
    constexpr size_t mostFiles = 4096, mostNames = 16 * mostFiles;
    size_t names = 0;
    for (const auto& layer : byLayer) names += layer.size() * variants.size();
    QString limit = names > mostNames ? tr("les noms des calques demandent plus de %1 noms de fichiers en une fois").arg(mostNames) : QString();
    if (limit.isEmpty() && names > mostFiles) {
        QSet<QString> distinct;
        for (const auto& layer : byLayer)
            for (const auto& [index, spec] : layer)
                for (const img::web::AssetDefault& v : variants)
                    if (const QString rel = relative(spec, v); img::web::assetPathSafe(rel.toStdString())) distinct.insert(fileKey(rel));
        if (distinct.size() > qsizetype(mostFiles)) limit = tr("les noms des calques demandent plus de %1 fichiers en une fois").arg(mostFiles);
    }
    if (!limit.isEmpty()) {
        errors.prepend(limit);
        if (errorsOut) *errorsOut = errors;
        return files;
    }
    QSet<QString> written;
    size_t tried = 0;
    const QDir root(dir);
    for (const auto& layer : byLayer)
        for (const auto& [index, spec] : layer)
            for (const img::web::AssetDefault& v : variants) {
                const QString file = QString::fromStdString(spec.file);
                const auto fail = [&](const QString& why) { errors << tr("%1 : %2").arg(file, why); };
                const QString rel = relative(spec, v);
                std::vector<std::string> parts;
                if (!img::web::assetPathSafe(rel.toStdString(), &parts)) {
                    fail(tr("chemin dangereux"));
                    continue;
                }
                const QString key = fileKey(rel);
                if (written.contains(key)) {
                    fail(tr("un autre calque écrit déjà ce fichier ; renommez l'un des calques"));
                    continue;
                }
                if (++tried > mostFiles) { // un nom dont le rendu a échoué est réessayé pour le calque suivant
                    fail(tr("laissé de côté : %1 fichiers ont déjà été essayés").arg(mostFiles));
                    continue;
                }
                // Un plan de travail garde tout son plan, bords transparents compris ; un calque est rogné à ses pixels
                QImage image;
                if (doc.layer(index).artboard) {
                    const std::vector<uint8_t> px = img::renderArtboard(doc, index, false, true);
                    const img::Rect r = doc.layer(index).artboard->rect;
                    image = QImage(px.data(), r.w, r.h, r.w * 4, QImage::Format_RGBA8888_Premultiplied).copy();
                    bool any = false;
                    for (size_t k = 3; k < px.size() && !any; k += 4) any = px[k] > 0;
                    if (!any) image = QImage();
                } else {
                    image = s->renderLayerAlone(index, true);
                }
                if (image.isNull()) {
                    // Un calque de pixels sans un seul pixel ni effet ne demande rien (PhotoCraft #29972)
                    const img::Layer& l = doc.layer(index);
                    if (l.hasPixels() && !l.smart && !l.text && !l.shape && !(l.style && l.style->active()) && img::contentBounds(l).empty()) continue;
                    fail(tr("le calque est vide"));
                    continue;
                }
                // La taille écrite dans le nom du calque l'emporte sur l'échelle de la variante (PhotoCraft #29966)
                const double w0 = image.width(), h0 = image.height();
                double k = spec.scale.value_or(1), tw = w0 * k, th = h0 * k;
                if (spec.width && spec.height) tw = *spec.width, th = *spec.height;
                else if (spec.width) tw = *spec.width, th = h0 * *spec.width / w0;
                else if (spec.height) tw = w0 * *spec.height / h0, th = *spec.height;
                k = spec.scale || spec.width || spec.height ? 1 : v.scale.value_or(1);
                tw *= k;
                th *= k;
                if (v.width && v.height) tw = *v.width, th = *v.height;
                else if (v.width) th = th * *v.width / tw, tw = *v.width;
                else if (v.height) tw = tw * *v.height / th, th = *v.height;
                const QSize size(std::max(1, static_cast<int>(std::lround(tw))), std::max(1, static_cast<int>(std::lround(th))));
                if (size != image.size()) image = image.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
                const WebEncoded e = encodeWebImage(image, img::web::assetSettings(spec), doc);
                if (!e.error.isEmpty() || e.bytes.isEmpty()) {
                    fail(e.error);
                    continue;
                }
                QString folder = root.absolutePath();
                for (size_t p = 0; p + 1 < parts.size(); ++p) folder += QLatin1Char('/') + QString::fromStdString(parts[p]);
                // Le dossier choisi peut être un lien ; ce qui vient des noms de calques doit rester dedans
                if (!QDir().mkpath(folder)) {
                    fail(tr("le dossier n'a pas pu être créé"));
                    continue;
                }
                const QString canonicalRoot = QFileInfo(root.absolutePath()).canonicalFilePath(), canonicalFolder = QFileInfo(folder).canonicalFilePath();
                if (canonicalFolder != canonicalRoot && !canonicalFolder.startsWith(canonicalRoot + QLatin1Char('/'))) {
                    fail(tr("le chemin sort du dossier des fichiers"));
                    continue;
                }
                const QString out = folder + QLatin1Char('/') + QString::fromStdString(parts.back());
                if (QFileInfo(out).isSymLink()) {
                    fail(tr("le fichier est un lien"));
                    continue;
                }
                if (const QString kept = documentio::keptOriginal(s, out); !kept.isEmpty()) {
                    fail(kept);
                    continue;
                }
                QSaveFile f(out);
                if (!f.open(QIODevice::WriteOnly) || f.write(e.bytes) != e.bytes.size() || !f.commit()) {
                    fail(f.errorString());
                    continue;
                }
                written.insert(key);
                filebands::exported(out);
                files << root.filePath(rel);
            }
    if (errorsOut) *errorsOut = errors;
    return files;
}

bool MainWindow::createDroplet()
{
    BatchDialog dlg(this, actionsPanel_->sets(), false, true);
    if (dlg.exec() != QDialog::Accepted) return false;
    BatchSettings st = dlg.settings();
    const auto& sets = actionsPanel_->sets();
    if (st.set < 0 || st.set >= static_cast<int>(sets.size()) || st.action < 0 || st.action >= static_cast<int>(sets[static_cast<size_t>(st.set)].actions.size()))
        return false;
    QString launcher, error;
    const img::atn::CarriedAction taken = img::atn::carried(sets, {static_cast<size_t>(st.set), static_cast<size_t>(st.action)});
    const bool ok = writeDroplet(st, taken.action, QCoreApplication::applicationFilePath(), launcher, error, taken.library);
    if (!ok || !error.isEmpty()) QMessageBox::warning(this, tr("Créer un droplet"), error);
    if (ok) statusBar()->showMessage(launcher.isEmpty() ? tr("Droplet enregistré.") : tr("Droplet enregistré : déposez des fichiers sur %1.").arg(QFileInfo(launcher).fileName()), 10000);
    return ok;
}

int MainWindow::runDroplet(const QString& path, const QStringList& files)
{
    QString error;
    std::optional<BatchSettings> st = readDroplet(path, error);
    if (!st) {
        QMessageBox::warning(this, tr("Droplet"), error);
        return 0;
    }
    st->files = files;
    QStringList errors;
    return runBatch(*st, &errors, true);
}

void MainWindow::logHistory(const QString& label, bool opening, Session* session)
{
    const bool toFile = prefs_.historyLogTo != 0 && !prefs_.historyLogFile.isEmpty(), toMetadata = prefs_.historyLogTo != 1 && session;
    if (!prefs_.historyLog || (!toFile && !toMetadata) || (prefs_.historyLogDetail == 0 && !opening)) return;
    QString line = label;
    if (prefs_.historyLogDetail == 2 && !runningCommand_.isEmpty()) {
        line += QStringLiteral("  ") + runningCommand_;
        // Les réglages de sa boîte, comme le panneau Actions les écrit (PhotoCraft history_log : les paramètres)
        if (const img::ActionStep* step = actionsPanel_->notedStep()) {
            QStringList values;
            for (const std::string& d : step->details) values << QString::fromStdString(d).simplified();
            if (!values.isEmpty()) line += QStringLiteral("  ") + values.join(QStringLiteral(" ; "));
        }
    }
    if (toMetadata) session->logToMetadata(line);
    if (!toFile) return;
    // Un échec ne reprend ni le travail ni la ligne : il se dit une fois, avec le fichier et la raison (PhotoCraft)
    QFile file(prefs_.historyLogFile);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text) || file.write(line.toUtf8() + '\n') < 0 || !file.flush())
        statusBar()->showMessage(tr("Journal de l'historique (%1) : %2").arg(prefs_.historyLogFile, file.errorString()), 8000);
}

int MainWindow::fireScriptEvent(const QString& event)
{
    if (firingEvents_) return 0;
    const std::vector<ScriptBinding> jobs = ScriptEvents::load().forEvent(event);
    if (jobs.empty()) return 0;
    firingEvents_ = true;
    for (const ScriptBinding& b : jobs) {
        if (!b.script.isEmpty()) {
            browseScript(b.script);
            continue;
        }
        const auto& sets = actionsPanel_->sets();
        for (size_t si = 0; si < sets.size(); ++si) {
            if (QString::fromStdString(sets[si].name) != b.set) continue;
            for (size_t ai = 0; ai < sets[si].actions.size(); ++ai)
                if (QString::fromStdString(sets[si].actions[ai].name) == b.action) {
                    actionsPanel_->playAction(static_cast<int>(si), static_cast<int>(ai));
                    break;
                }
            break;
        }
    }
    firingEvents_ = false;
    return static_cast<int>(jobs.size());
}

QStringList MainWindow::stackModeNames()
{
    return {tr("Entropie"), tr("Aplatissement"), tr("Maximum"), tr("Moyenne"), tr("Médiane"), tr("Minimum"), tr("Etendue"),
            tr("Asymétrie"), tr("Ecart type"), tr("Somme"), tr("Variance")};
}

namespace {
// Une étape qui enregistre le document ; copy : une copie, dont il garde le nom
bool savesDocument(const img::ActionStep& step, bool* copy = nullptr)
{
    using Kind = img::atn::Op::Kind;
    const auto ops = step.command == img::kActionPhotoshopStep ? img::atn::ops(step.values) : std::vector<img::atn::Op>{};
    const bool aside = step.command == "file.saveACopy" || std::ranges::any_of(ops, [](const img::atn::Op& op) { return op.kind == Kind::Save && op.v[0] != 0; });
    if (copy) *copy = aside;
    return aside || step.command == "file.saveAs" || step.command == "file.save" || std::ranges::any_of(ops, [](const img::atn::Op& op) { return op.kind == Kind::Save; });
}
} // namespace

std::function<bool(img::Document&, QString&)> MainWindow::processorAction(const ImageProcessorSettings& st)
{
    // L'image passe par une fenêtre de document le temps de l'action, qui joue les commandes de menu sur elle
    return [this, set = st.actionSet, action = st.action](img::Document& doc, QString& error) {
        auto* session = new Session(doc, tr("Ouvrir"));
        CanvasWidget* c = addCanvas(session);
        tabs_->setCurrentIndex(area_->indexOf(c));
        const auto oldAsk = actionsPanel_->askContinue;
        QString failure;
        actionsPanel_->askContinue = [&failure](const QString& message) {
            failure = message;
            return false;
        };
        // Le processeur écrit lui-même les fichiers : l'action n'enregistre que le contenu d'un objet dynamique (PhotoCraft)
        const auto oldSkip = actionsPanel_->skipStep;
        actionsPanel_->skipStep = [this, oldSkip](const img::ActionStep& step) {
            const CanvasWidget* now = currentCanvas();
            if (savesDocument(step) && !(step.command == "file.save" && now && now->session()->smartParent())) return true;
            return oldSkip && oldSkip(step);
        };
        const bool ok = actionsPanel_->playAction(set, action);
        actionsPanel_->skipStep = oldSkip;
        actionsPanel_->askContinue = oldAsk;
        if (ok) doc = c->session()->doc();
        else error = failure.isEmpty() ? tr("l'action s'est arrêtée") : failure;
        if (const int i = area_->indexOf(c); i >= 0) removeDocument(i);
        return ok;
    };
}

int MainWindow::runBatch(const BatchSettings& st, QStringList* errorsOut, bool interactive, BatchReport* report)
{
    if (!actionsPanel_) return 0;
    if (!st.droplet) {
        if (st.set < 0 || st.set >= static_cast<int>(actionsPanel_->sets().size())) return 0;
        if (st.action < 0 || st.action >= static_cast<int>(actionsPanel_->sets()[static_cast<size_t>(st.set)].actions.size())) return 0;
    }
    QStringList errors;
    // Les documents : les fichiers du dossier (ouverts un à un), ou les documents ouverts
    struct Item {
        QString path;
        QPointer<CanvasWidget> canvas;
    };
    std::vector<Item> items;
    if (st.source == BatchSettings::Source::Folder) {
        for (const QString& path : processorFolderFiles(st.inputDir, st.subfolders)) items.push_back({path, nullptr});
    } else if (st.source == BatchSettings::Source::Files) {
        // Fichiers déposés sur un droplet : un dossier donne ses fichiers (et ceux de ses sous-dossiers si demandé)
        for (const QString& path : st.files) {
            if (QFileInfo(path).isDir())
                for (const QString& f : processorFolderFiles(path, st.subfolders)) items.push_back({f, nullptr});
            else if (processorReadable(path)) items.push_back({path, nullptr}); // un fichier qui n'est pas une image est passé (PhotoCraft #13717)
        }
    } else if (st.source == BatchSettings::Source::OpenFiles) {
        QSet<Session*> seen;
        for (int i = 0; i < tabs_->count(); ++i)
            if (CanvasWidget* c = canvasAt(i); c && !seen.contains(c->session())) {
                seen.insert(c->session());
                items.push_back({c->session()->path(), c});
            }
    }
    // Le nom du fichier produit ; l'extension, celle du fichier (celle d'Imagine s'il n'en a pas d'enregistrable)
    const QDate today = QDate::currentDate();
    QSet<QString> writable;
    for (const QString& f : imageio::writableSuffixes()) writable.insert(f);
    writable << QStringLiteral("psd") << QStringLiteral("psb") << QStringLiteral("ora");
    const auto outputPath = [&](const Item& item, const QString& title, int serial) {
        QString suffix = QFileInfo(item.path).suffix().toLower();
        if (suffix.isEmpty() || (suffix != QLatin1String(kNativeSuffix) && !writable.contains(suffix))) suffix = QLatin1String(kNativeSuffix);
        const QString stem = item.path.isEmpty() ? title : QFileInfo(item.path).completeBaseName();
        QString name = QString::fromStdString(img::batchFileName(st.naming, stem.toStdString(), ("." + suffix).toStdString(), serial,
                                                                 {today.year(), today.month(), today.day()}, st.compat));
        // Sans extension dans la dénomination, le fichier garde la sienne (sinon le format serait inconnu)
        if (QFileInfo(name).suffix().toLower() != suffix) name += QLatin1Char('.') + suffix;
        return QDir(st.outputDir).filePath(name);
    };
    // Un fichier produit ne remplace ni un autre fichier source ni un autre document ouvert, et le journal ne remplace
    // aucun fichier du traitement (PhotoCraft) : refusé avant d'écrire quoi que ce soit
    const auto identity = [](const QString& path) { return path.isEmpty() ? QString() : QFileInfo(path).canonicalFilePath(); };
    QHash<QString, size_t> inputs;
    for (size_t i = 0; i < items.size(); ++i)
        if (const QString id = identity(items[i].path); !id.isEmpty()) inputs.insert(id, i);
    const auto replaces = [&](const QString& out, size_t own, const CanvasWidget* canvas) -> QString {
        const QString id = identity(out);
        if (id.isEmpty()) return {}; // rien à remplacer
        if (const auto it = inputs.constFind(id); it != inputs.cend() && *it != own) return items[*it].path;
        for (int i = 0; i < tabs_->count(); ++i)
            if (CanvasWidget* c = canvasAt(i); c && (!canvas || c->session() != canvas->session()) && identity(c->session()->path()) == id &&
                                               identity(items[own].path) != id)
                return c->session()->path();
        return {};
    };
    const auto refusal = [&](const QString& out, const QString& other) {
        return tr("« %1 » remplacerait « %2 » ; choisissez une autre destination ou une autre dénomination").arg(QDir::toNativeSeparators(out), QDir::toNativeSeparators(other));
    };
    {
        QString refused;
        const QString log = st.logErrors && !st.logFile.isEmpty() ? QFileInfo(st.logFile).absoluteFilePath() : QString();
        const QString logId = identity(log);
        if (!logId.isEmpty() && inputs.contains(logId)) refused = refusal(log, items[inputs.value(logId)].path);
        else if (!logId.isEmpty() && logId == identity(st.dropletPath)) refused = refusal(log, st.dropletPath); // le droplet qui s'exécute (PhotoCraft #13713)
        if (st.destination == BatchSettings::Destination::Folder)
            for (size_t i = 0; i < items.size() && refused.isEmpty(); ++i) {
                const QString out = outputPath(items[i], items[i].canvas ? items[i].canvas->session()->title() : QString(), st.startSerial + int(i));
                if (const QString other = replaces(out, i, items[i].canvas); !other.isEmpty()) refused = refusal(out, other);
                else if (!log.isEmpty() && QFileInfo(out).absoluteFilePath() == log) refused = refusal(log, out);
            }
        if (!refused.isEmpty()) {
            if (errorsOut) *errorsOut = {refused};
            if (interactive && (st.logErrors || st.droplet)) QMessageBox::warning(this, tr("Traitement par lots"), refused); // sinon la commande le montre
            return 0;
        }
    }
    // Lecture : les priorités sur « Ouvrir » et « Enregistrer sous » sautent ces étapes ; une erreur est notée, et
    // arrête le traitement sauf si on la consigne dans un fichier
    QString current, currentPath;
    bool stopped = false;
    const auto oldSkip = actionsPanel_->skipStep;
    const auto oldAsk = actionsPanel_->askContinue;
    const bool ownOpen = st.overrideOpen && (st.source == BatchSettings::Source::Folder || st.source == BatchSettings::Source::Files);
    const bool ownSave = st.overrideSave && st.destination != BatchSettings::Destination::None;
    const bool files = st.source == BatchSettings::Source::Folder || st.source == BatchSettings::Source::Files;
    bool readFailed = false;         // le fichier ne se lit pas : plus rien ne se joue pour lui
    std::function<void()> openInput; // une étape Ouvrir prend le fichier du traitement, à la place du sien
    // L'image comme l'a trouvée la dernière étape d'enregistrement sautée : c'est elle qui s'écrit si l'action ferme ensuite le
    // document, ou finit sur un autre (PhotoCraft)
    std::optional<img::Document> saved;
    QPointer<CanvasWidget> savedCanvas;
    const auto oldLibrary = std::exchange(actionsPanel_->library, st.dropletLibrary); // une étape Traitement par lots en joue un dans un autre
    actionsPanel_->skipStep = [&](const img::ActionStep& step) {
        using Kind = img::atn::Op::Kind;
        if (readFailed) return true;
        const QString id = QString::fromStdString(step.command);
        const auto ops = step.command == img::kActionPhotoshopStep ? img::atn::ops(step.values) : std::vector<img::atn::Op>{};
        const auto has = [&ops](Kind kind) { return std::ranges::any_of(ops, [kind](const img::atn::Op& op) { return op.kind == kind; }); };
        if (ownOpen && (id == QLatin1String("file.open") || id == QLatin1String("file.openAs") || has(Kind::Open))) {
            openInput();
            return true;
        }
        // Le lot écrit lui-même : une Exportation rapide enregistrée n'écrit pas à côté du fichier, et les zooms ne servent à rien (PhotoCraft #4747)
        static const QStringList idle{QStringLiteral("file.export.quickExportAsPng"), QStringLiteral("file.export.exportAs"), QStringLiteral("view.fitOnScreen"), QStringLiteral("view.actualPixels"), QStringLiteral("view.zoomIn"), QStringLiteral("view.zoomOut")};
        if (st.destination != BatchSettings::Destination::None && idle.contains(id)) return true;
        bool copy = false;
        if (!ownSave || !savesDocument(step, &copy)) return false;
        if (savedCanvas = currentCanvas(); savedCanvas) {
            saved = savedCanvas->session()->doc();
            if (files && !copy) savedCanvas->session()->setUnsaved(false); // une étape Fermer ne demande pas de l'enregistrer
        }
        return true;
    };
    // Arrêter pour les erreurs : Photoshop demande s'il continue avec le fichier suivant, puis confirme l'arrêt
    // (PhotoCraft d42b6ead46, 6de55939d0) ; sans la boîte (appel direct), la première erreur arrête
    const auto stops = [&](const QString& message) {
        if (!interactive) return true;
        const auto ask = [&](const QString& text, const QString& detail, bool stopByDefault) {
            QMessageBox box(QMessageBox::Warning, tr("Traitement par lots"), text, QMessageBox::NoButton, this);
            box.setInformativeText(detail);
            QPushButton* go = box.addButton(tr("Continuer"), QMessageBox::AcceptRole);
            QPushButton* stop = box.addButton(tr("Arrêter"), QMessageBox::RejectRole);
            box.setDefaultButton(stopByDefault ? stop : go);
            box.setEscapeButton(stop);
            box.exec();
            return box.clickedButton() != go;
        };
        return ask(message, current, false) && ask(tr("Une commande a été annulée ou arrêtée pendant le traitement par lots. Continuer avec le fichier suivant ou arrêter ?"), QString(), true);
    };
    const auto fail = [&](const QString& message) {
        errors << QStringLiteral("%1 : %2").arg(current, message);
        if (report) report->failed.emplace_back(currentPath, message);
        if (std::exchange(batchSaveStopped_, false)) stopped = true; // Annuler pendant l'enregistrement : sans autre question
        if (!st.logErrors && !stopped) stopped = stops(message);
    };
    bool stepFailed = false;
    actionsPanel_->askContinue = [&](const QString& message) {
        fail(message);
        stepFailed = !st.logErrors;
        return st.logErrors;
    };
    // Fermer sans question : le document est enregistré, ou laissé tel quel par le traitement
    const auto closeQuietly = [this](CanvasWidget* c) {
        if (const int i = area_->indexOf(c); i >= 0) removeDocument(i);
    };
    // Le numéro de série suit le rang de la source : un fichier lu mais illisible donne le sien au suivant, un fichier absent ou
    // un échec pendant l'action garde le sien (PhotoCraft #14875)
    int serial = st.startSerial, done = 0, written = 0;
    const QScopedValueRollback batching(batching_, true);
    batchSaveStopped_ = false;
    // Sans « Supprimer les boîtes de dialogue d'options d'ouverture de fichiers », la première photo RAW demande ses réglages dans
    // Camera Raw, et les suivantes les prennent. Avec elle, ou sans personne devant l'écran : les Paramètres RAW par défaut et le
    // fichier .xmp associé (PhotoCraft)
    std::optional<rawio::Recipe> recipe;
    const bool askRaw = interactive && files && !st.suppressOpenDialogs && rawio::Defaults::load().interactive;
    const auto readInput = [&](const QString& path, img::Document& doc, QString& why) {
        if (!askRaw || !rawio::isRawFile(path)) return readDocument(path, doc, {}, &why);
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            why = file.errorString();
            return false;
        }
        if (!rawio::open(path, file.readAll(), doc, why, nullptr, this, false, &recipe)) {
            if (why.isEmpty()) why = tr("lecture annulée");
            return false;
        }
        readFileMetadata(path, {}, doc);
        return true;
    };
    std::optional<DocumentArea::Visit> visit(std::in_place, area_);
    QHash<QString, QString> made; // fichiers écrits par ce traitement → leur source
    for (size_t at = 0; at < items.size(); ++at) {
        Item& item = items[at];
        if (stopped) break;
        CanvasWidget* c = item.canvas;
        current = item.path.isEmpty() && c ? c->session()->title() : QFileInfo(item.path).fileName();
        currentPath = item.path;
        const qsizetype failures = errors.size();
        const int number = serial++;
        // Les documents que l'utilisateur a ouverts ne sont pas ceux du traitement : une étape jouée avant Ouvrir, ou après
        // Fermer, n'agit sur aucun d'eux (la session à part de PhotoCraft)
        std::vector<CanvasWidget*> before;
        for (int i = 0; i < tabs_->count(); ++i) before.push_back(canvasAt(i));
        const auto isNew = [&before](const CanvasWidget* one) { return one && std::ranges::find(before, one) == before.end(); };
        std::vector<QPointer<CanvasWidget>> sources; // le fichier, une fois par étape Ouvrir
        readFailed = false;
        QPointer<CanvasWidget> own(c);
        saved.reset();
        savedCanvas = nullptr;
        const auto outer = outOfPlay_;
        if (files) outOfPlay_ = before;
        const auto inPlay = qScopeGuard([this, &outer] { outOfPlay_ = outer; });
        openInput = [&] {
            if (readFailed) return;
            img::Document doc;
            QString why;
            if (!readInput(item.path, doc, why)) {
                readFailed = true;
                stopped = stopped || (!(askRaw && rawio::isRawFile(item.path)) && readStopped_); // Annuler arrête tout le traitement
                if (QFile f(item.path); sources.empty() && f.open(QIODevice::ReadOnly) && f.size() > 0) --serial;
                return fail(why);
            }
            if (!prefs_.ignoreExifProfile) img::tagExifSrgb(doc);
            // Les règles de Couleurs…, comme par Ouvrir ; leur question sauf « Supprimer les avertissements de profil colorimétrique »
            if (!interactive || st.suppressProfileWarnings) colorui::openQuietly(doc);
            else if (!colorui::askOpenProfile(this, QFileInfo(item.path).fileName(), doc)) {
                readFailed = true;
                return fail(tr("lecture annulée"));
            }
            c = addCanvas(openedSession(std::move(doc), item.path));
            tabs_->setCurrentIndex(area_->indexOf(c));
            sources.emplace_back(c);
            own = c;
        };
        if (!c && !ownOpen) openInput();
        if (c) tabs_->setCurrentIndex(area_->indexOf(c));
        else if (!readFailed) currentChanged(); // aucun document n'est courant jusqu'à l'étape Ouvrir
        stepFailed = false;
        const bool played = !readFailed && (st.droplet ? actionsPanel_->playSteps(st.droplet->steps)
                                                  : actionsPanel_->playing() ? actionsPanel_->playSteps(std::vector(actionsPanel_->sets()[static_cast<size_t>(st.set)].actions[static_cast<size_t>(st.action)].steps))
                                                                             : actionsPanel_->playAction(st.set, st.action));
        const auto closeSources = [&] {
            for (const QPointer<CanvasWidget>& one : sources)
                if (one) closeQuietly(one);
        };
        if (std::exchange(batchSaveStopped_, false)) { // Annuler pendant l'enregistrement d'une étape
            errors << QStringLiteral("%1 : %2").arg(current, tr("Enregistrement annulé."));
            if (report) report->failed.emplace_back(currentPath, tr("Enregistrement annulé."));
            stopped = true;
        }
        if (stopped) break;
        if (stepFailed || readFailed) { // « Continuer » : le fichier en échec n'est pas enregistré ; un document déjà ouvert garde son onglet
            closeSources();
            continue;
        }
        // Priorité sur « Ouvrir » : sans étape Ouvrir, le fichier n'est pas ouvert, ni enregistré (PhotoCraft)
        if (ownOpen && sources.empty()) {
            errors.resize(failures); // les étapes jouées sans document : une seule raison
            fail(tr("l'action n'a pas d'étape « Ouvrir » : le fichier n'est pas ouvert"));
            continue;
        }
        // Priorité sur « Enregistrer sous » : une action sans étape d'enregistrement n'écrit rien pour un dossier (PhotoCraft #23111)
        if (ownSave && !saved && st.source == BatchSettings::Source::Folder) {
            closeSources();
            ++done;
            if (report && errors.size() == failures) report->done << item.path;
            continue;
        }
        if (own && area_->indexOf(own) < 0) own = nullptr; // fermé par l'action, détruit plus tard
        if (st.destination != BatchSettings::Destination::None) {
            // Le document de l'étape d'enregistrement, sinon celui sur lequel l'action finit
            CanvasWidget* const last = currentCanvas();
            if (saved && (!savedCanvas || last != savedCanvas)) {
                Session* s = openedSession(std::move(*saved), item.path);
                if (item.path.isEmpty()) s->setUntitledName(current);
                c = addCanvas(s);
                sources.emplace_back(c);
            } else if (files && isNew(last) && st.destination == BatchSettings::Destination::Folder) {
                c = last;
                sources.emplace_back(c);
            } else if (!own) {
                fail(tr("l'action a fermé le document avant son enregistrement"));
                closeSources();
                continue;
            }
        }
        if (st.destination == BatchSettings::Destination::SaveAndClose) {
            QString why;
            const QString path = c->session()->path();
            if (path.isEmpty()) fail(tr("le document n'a jamais été enregistré"));
            else if (const QString kept = keptOriginal(c->session(), path); !kept.isEmpty()) fail(kept);
            else if (!writeFile(c, path, false, &why)) fail(why);
            else {
                closeQuietly(c);
                closeSources();
            }
        } else if (st.destination == BatchSettings::Destination::Folder) {
            const QString out = outputPath(item, c->session()->title(), number);
            QString why;
            // Un fichier en échec décale les numéros : le nom est revu juste avant l'écriture
            const QString key = QFileInfo(out).absoluteFilePath().toLower();
            if (const QString other = replaces(out, at, c); !other.isEmpty()) fail(refusal(out, other));
            else if (made.contains(key))
                fail(tr("« %1 » contient déjà le résultat de « %2 »").arg(QDir::toNativeSeparators(out), QDir::toNativeSeparators(made.value(key))));
            else if (st.logErrors && !st.logFile.isEmpty() && QFileInfo(st.logFile).absoluteFilePath().toLower() == key)
                fail(refusal(st.logFile, out));
            else if (const QString kept = keptOriginal(c->session(), out); !kept.isEmpty()) fail(kept);
            else if (!QDir().mkpath(st.outputDir) || !writeFile(c, out, true, &why))
                fail(why.isEmpty() ? tr("le dossier de destination n'a pas pu être créé") : why);
            else {
                ++written;
                made.insert(key, item.path.isEmpty() ? current : item.path);
                if (!item.path.isEmpty()) { // un document jamais enregistré reste ouvert (PhotoCraft)
                    closeQuietly(c);
                    closeSources();
                }
            }
        }
        ++done;
        if (report && errors.size() == failures) report->done << item.path;
    }
    visit.reset();
    if (files && currentCanvas()) currentChanged(); // le document de l'utilisateur redevient le courant
    actionsPanel_->skipStep = oldSkip;
    actionsPanel_->library = oldLibrary;
    actionsPanel_->askContinue = oldAsk;
    // Consigner les erreurs dans un fichier
    bool logged = true;
    const auto liveLog = [&] { // un document ouvert entre-temps depuis ce fichier le garde
        const QString id = identity(st.logFile);
        for (int i = 0; !id.isEmpty() && i < tabs_->count(); ++i)
            if (CanvasWidget* c = canvasAt(i); c && identity(c->session()->path()) == id) return true;
        return false;
    };
    if (st.logErrors && !errors.isEmpty() && !st.logFile.isEmpty()) {
        QFile log(st.logFile);
        const QByteArray text = (errors.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8();
        logged = !liveLog() && log.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text) && log.write(text) == text.size();
    }
    // Le dossier de destination n'est retenu qu'après un traitement mené à son terme et qui a écrit (PhotoCraft)
    if (interactive && !st.droplet && !stopped && logged && (written > 0 || errors.isEmpty()))
        QSettings().setValue(QStringLiteral("batch/outputDir"), st.outputDir);
    if (errorsOut) *errorsOut = errors;
    if (report) report->logged = logged;
    return done;
}

namespace {

// Focale équivalente 24 × 36 médiane des photos qui la donnent
std::optional<double> medianFocal(const QStringList& paths, bool* camera = nullptr)
{
    std::vector<double> focals;
    for (const QString& path : paths) {
        QFile f(path);
        if (path.isEmpty() || !f.open(QIODevice::ReadOnly)) continue;
        const QByteArray bytes = f.readAll();
        const img::CameraInfo info = img::readCameraInfo(reinterpret_cast<const uint8_t*>(bytes.constData()), static_cast<size_t>(bytes.size()));
        if (info.focal35 > 0) focals.push_back(info.focal35);
        if (camera && !(info.make.empty() && info.model.empty())) *camera = true;
    }
    if (focals.empty()) return std::nullopt;
    std::ranges::sort(focals);
    return focals[focals.size() / 2];
}

} // namespace

void MainWindow::autoAlignLayers()
{
    Session* s = idleSession();
    if (!s || img::alignableLayers(s->doc()).size() < 2) return;
    bool camera = false;
    const std::optional<double> focal = medianFocal({s->path()}, &camera);
    auto options = askAutoAlign(this, camera);
    if (!options) return;
    options->focal35 = focal;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const img::AutoAlignResult r = s->autoAlign(*options);
    QApplication::restoreOverrideCursor();
    using Error = img::AutoAlignResult::Error;
    QString text;
    switch (r.error) {
    case Error::None:
        if (r.unplaced > 0) text = tr("Certains calques n'ont pas pu être alignés automatiquement.");
        else if (r.noVignette) text = tr("Les calques ne montrent aucun vignetage à supprimer.");
        break;
    case Error::TooFew: text = tr("L'alignement automatique demande au moins deux calques de pixels."); break;
    case Error::NoDetail: // PhotoCraft #16708
        text = tr("Les calques ne se recouvrent pas assez pour trouver un alignement. Des images à aligner devraient se recouvrir d'environ 40 %.");
        break;
    case Error::Locked: text = tr("Le calque verrouillé « %1 » ne peut pas être déplacé.").arg(QString::fromStdString(r.layer)); break;
    case Error::TooLarge: text = tr("Le résultat serait trop grand (%1 × %2 pixels). Essayez une autre projection.").arg(r.width).arg(r.height); break;
    }
    if (text.isEmpty()) return;
    // Rien de commun entre les calques : l'alerte peut se taire, le message reste dans la barre d'état (PhotoCraft #14200)
    const QString key = QStringLiteral("dialogs/autoAlignNoMatchSkip");
    if (r.error == Error::NoDetail && QSettings().value(key).toBool()) return statusBar()->showMessage(text, 6000);
    QMessageBox box(QMessageBox::Warning, tr("Alignement automatique des calques"), text, QMessageBox::Ok, this);
    box.setObjectName(QStringLiteral("autoAlignAlert"));
    if (r.error == Error::NoDetail) box.setCheckBox(new QCheckBox(tr("Ne plus afficher")));
    box.exec();
    if (box.checkBox() && box.checkBox()->isChecked()) QSettings().setValue(key, true);
}

void MainWindow::autoBlendLayers()
{
    Session* s = idleSession();
    if (!s || !img::canAutoBlend(s->doc())) return;
    const auto choice = askAutoBlend(this);
    if (!choice) return;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QString error;
    const bool ok = s->autoBlend(choice->options, choice->fill, error);
    QApplication::restoreOverrideCursor();
    if (!ok) QMessageBox::warning(this, tr("Fusion automatique des calques"), error);
}

CanvasWidget* MainWindow::photomerge(const PhotomergeChoice& choice, QString& error, QString* warning)
{
    std::vector<img::MergeSource> sources;
    QStringList paths;
    if (choice.useOpen) {
        for (int i = 0; i < tabs_->count(); ++i)
            if (auto* c = canvasAt(i)) {
                sources.push_back({c->session()->title().toStdString(), c->session()->doc()});
                paths << c->session()->path();
            }
    } else {
        for (const QString& path : choice.paths.isEmpty() ? processorFolderFiles(choice.folder, false) : choice.paths) {
            img::Document d(1, 1);
            if (!readDocument(path, d)) {
                if (readStopped_) return nullptr; // tout le panorama, sans message
                continue;
            }
            sources.push_back({QFileInfo(path).fileName().toStdString(), std::move(d)});
            paths << path;
        }
    }
    if (sources.size() < 2) {
        error = tr("Photomerge demande au moins deux images.");
        return nullptr;
    }
    img::PhotomergeOptions options = choice.options;
    options.focal35 = medianFocal(paths);
    if (!options.room) options.room = img::measureMemory().available;
    const QString merged = tr("%1 (fusionné)").arg(QString::fromStdString(sources.front().name));
    img::PhotomergeResult r = img::photomerge(std::move(sources), options, merged.toStdString());
    if (r.needed) {
        const QLocale here;
        const auto size = [&](uint64_t n) { return here.formattedDataSize(static_cast<qint64>(n)); };
        error = tr("Ce panorama de %1 × %2 pixels demanderait %3 de mémoire, et il n'en reste que %4 : fermez d'autres documents ou réduisez les images.")
                    .arg(r.width).arg(r.height).arg(size(r.needed), size(options.room));
        return nullptr;
    }
    if (!r.doc) {
        error = r.aligned ? tr("Le panorama serait trop grand (%1 × %2 pixels). Essayez une autre disposition.").arg(r.width).arg(r.height)
                          : tr("Les images n'ont pas pu être alignées, et sont trop grandes pour être posées côte à côte (%1 × %2 pixels).").arg(r.width).arg(r.height);
        return nullptr;
    }
    // Calques ciblés : tous après une fusion, celui du bas sans elle, le calque rempli s'il existe (PhotoCraft)
    const bool blended = options.blend, filled = blended && r.aligned && options.fill;
    const int last = r.doc->layerCount() - 1;
    if (!filled) {
        r.doc->setActive(blended ? last : 0);
        for (int i = 0; blended && i <= last; ++i) r.doc->setLayerSelected(i, true);
    }
    auto* session = new Session(std::move(*r.doc), !blended ? tr("Déplacement") : filled ? tr("Remplir") : tr("Fusion automatique des calques"));
    session->setUnsaved(true); // jamais enregistré : le fermer demande de l'enregistrer (PhotoCraft #29212)
    if (r.before) session->setSnapshot(*r.before);
    // Le premier numéro qu'aucun document ouvert ne porte (PhotoCraft #14093)
    int number = 1;
    const auto taken = [this](const QString& name) {
        for (int i = 0; i < area_->count(); ++i)
            if (canvasAt(i)->session()->title() == name) return true;
        return false;
    };
    while (taken(tr("Panorama_sans_titre-%1").arg(number))) ++number;
    session->setUntitledName(tr("Panorama_sans_titre-%1").arg(number));
    if (warning && r.unplaced > 0) *warning = tr("Certaines images n'ont pas pu être alignées automatiquement.");
    return addCanvas(session);
}

CanvasWidget* MainWindow::imageStatistics(const QStringList& paths, int mode, bool align)
{
    static constexpr img::StackStat stats[] = {img::StackStat::Entropy, img::StackStat::Kurtosis, img::StackStat::Maximum, img::StackStat::Mean,
                                               img::StackStat::Median, img::StackStat::Minimum, img::StackStat::Range, img::StackStat::Skewness,
                                               img::StackStat::StandardDeviation, img::StackStat::Summation, img::StackStat::Variance};
    if (mode < 0 || mode >= 11) return nullptr;
    // Comme le script de Photoshop : les fichiers chargés en calques, réunis en un objet dynamique, puis le mode
    // d'empilement choisi
    return loadFilesIntoStack(paths, true, stats[mode], align);
}

// Règles de PhotoCraft : la zone de travail prend les plus grandes dimensions, chaque fichier aplati devient un calque
// nommé d'après lui (extension comprise), placé en haut à gauche, le premier fichier en haut de la pile ; la
// résolution est celle du dernier fichier ; un nouveau document « Sans titre »
CanvasWidget* MainWindow::loadFilesIntoStack(const QStringList& paths, bool smartObject, std::optional<img::StackStat> stat, bool align)
{
    std::vector<std::pair<QString, img::Document>> docs;
    for (const QString& p : paths) {
        img::Document d;
        if (!readDocument(p, d, {}, nullptr, prefs_.ignoreRotation)) return nullptr;
        docs.emplace_back(QFileInfo(p).fileName(), std::move(d));
    }
    if (docs.empty()) return nullptr;
    int w = 1, h = 1;
    for (const auto& [name, d] : docs) w = std::max(w, d.width()), h = std::max(h, d.height());
    img::Document stack(w, h);
    stack.resolution = docs.back().second.resolution;
    // Les métadonnées aussi viennent du fichier du bas (PhotoCraft #26330)
    stack.info = docs.back().second.info;
    stack.xmp = docs.back().second.xmp;
    stack.gps = docs.back().second.gps;
    stack.camera = docs.back().second.camera;
    stack.textMetadata = docs.back().second.textMetadata;
    // Le fichier du bas donne le mode, la profondeur et le profil ; un fichier 16 bits porte une pile 8 bits à 16 (PhotoCraft)
    if (const img::ColorMode m = docs.back().second.color.format.mode;
        m == img::ColorMode::Rgb || m == img::ColorMode::Cmyk || m == img::ColorMode::Lab || m == img::ColorMode::Grayscale)
        stack.color = docs.back().second.color;
    if (stack.color.format.sample == img::SampleType::U8 &&
        std::any_of(docs.begin(), docs.end(), [](const auto& d) { return d.second.color.format.sample == img::SampleType::U16; }))
        stack.color.format.sample = img::SampleType::U16;
    const auto host = stack.color.format.plainRgb8() ? nullptr : std::make_shared<const img::DocumentColor>(stack.color);
    for (auto it = docs.rbegin(); it != docs.rend(); ++it) {
        const img::Document& d = it->second;
        const int i = stack.addLayer(it->first.toStdString());
        stack.layer(i).pixels = img::flattenedFor(d, host);
    }
    stack.setActive(stack.layerCount() - 1);
    if (align && stack.layerCount() > 1) {
        for (int i = 0; i < stack.layerCount(); ++i) stack.layer(i).selected = true;
        // La référence est le calque du bas pour deux images, le premier fichier au-delà (PhotoCraft)
        img::AutoAlignOptions options;
        options.reference = stack.layerCount() > 2 ? stack.layerCount() - 1 : -1;
        options.focal35 = medianFocal(paths);
        if (const img::AutoAlignResult r = img::autoAlignLayers(stack, options, tr("Calque 0").toStdString()); !r.ok() || r.unplaced > 0)
            statusBar()->showMessage(tr("Certaines images n'ont pas pu être alignées automatiquement."), 6000);
        // La zone de travail s'agrandit à toutes les images alignées (PhotoCraft #13999)
        img::cropDocument(stack, img::revealAllBounds(stack), false);
        if (!smartObject) stack.setActive(stack.layerCount() - 1);
    }
    if (smartObject) {
        // Créer un objet dynamique après le chargement des calques : tous les calques dans un seul objet
        for (int i = 0; i < stack.layerCount(); ++i) stack.layer(i).selected = true;
        if (!img::convertToSmartObject(stack)) return nullptr;
        if (stat) {
            const int top = stack.active();
            img::Layer& l = stack.layer(top);
            auto sm = std::make_shared<img::SmartObject>(*l.smart);
            sm->stackMode = *stat;
            l.smart = sm;
            img::renderSmartObject(l);
        }
    }
    auto* session = new Session(std::move(stack), stat ? tr("Statistiques") : tr("Charger les calques"));
    session->setUnsaved(true); // jamais enregistré : le fermer demande de l'enregistrer (PhotoCraft #29212)
    session->setUntitledName(tr("Sans titre %1").arg(++untitledCounter_));
    return addCanvas(session);
}

// La boîte « Charger les calques » de Photoshop : Fichiers ou Dossier, la liste, Parcourir…, Supprimer, Ajouter les
// fichiers ouverts
void MainWindow::loadFilesIntoStackDialog(bool statistics)
{
    static int lastMode = 3; // Moyenne ; le dernier choix, pour la séance seulement (PhotoCraft #26636)
    static bool lastAlign = false;
    QDialog dlg(this);
    dlg.setWindowTitle(statistics ? tr("Statistiques de l'image") : tr("Charger les calques"));
    auto* main = new QVBoxLayout(&dlg);
    QComboBox* stackMode = nullptr;
    if (statistics) {
        // Statistiques de l'image : le mode d'empilement d'abord, Moyenne par défaut
        auto* modeRow = new QHBoxLayout;
        modeRow->addWidget(new QLabel(tr("Choisir le mode d'empilement :")));
        stackMode = new QComboBox;
        stackMode->setObjectName(QStringLiteral("stackMode"));
        // Un ordre à elle, différent du menu Mode d'empilement (PhotoCraft #26636)
        const QStringList names = stackModeNames();
        for (const int mode : {3, 9, 5, 2, 4, 10, 8, 7, 1, 6, 0}) stackMode->addItem(names[mode], mode);
        stackMode->setCurrentIndex(std::max(0, stackMode->findData(lastMode)));
        modeRow->addWidget(stackMode);
        modeRow->addStretch();
        main->addLayout(modeRow);
        main->addWidget(new QLabel(tr("Fichiers sources")));
    }
    auto* top = new QHBoxLayout;
    top->addWidget(new QLabel(tr("Utiliser :")));
    auto* use = new QComboBox;
    use->addItems({tr("Fichiers"), tr("Dossier")});
    top->addWidget(use);
    top->addStretch();
    auto* hint = new QLabel(statistics ? tr("Choisissez au moins deux fichiers sur lesquels calculer les statistiques.")
                                       : tr("Choisissez au moins deux fichiers à charger dans une pile d'images."));
    hint->setObjectName(QStringLiteral("stackHint"));
    // Au-dessus de « Utiliser » pour les calques (PhotoCraft #14006)
    if (!statistics) main->addWidget(hint);
    main->addLayout(top);
    if (statistics) main->addWidget(hint);
    auto* row = new QHBoxLayout;
    auto* list = new QListWidget;
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    row->addWidget(list, 1);
    auto* side = new QVBoxLayout;
    auto* browse = new QPushButton(tr("Parcourir…"));
    auto* remove = new QPushButton(tr("Supprimer"));
    auto* opened = new QPushButton(tr("Ajouter les fichiers ouverts"));
    auto* sort = new QPushButton(tr("Trier par nom"));
    opened->setObjectName(QStringLiteral("stackAddOpen"));
    sort->setObjectName(QStringLiteral("stackSort"));
    for (QPushButton* b : {browse, remove, opened, sort}) side->addWidget(b);
    side->addStretch();
    row->addLayout(side);
    main->addLayout(row, 1);
    auto* align = new QCheckBox(tr("Tenter d'aligner automatiquement les images sources"));
    align->setObjectName(QStringLiteral("stackAlign"));
    auto* smart = new QCheckBox(tr("Créer un objet dynamique après le chargement des calques"));
    smart->setObjectName(QStringLiteral("stackSmartObject"));
    main->addWidget(align);
    main->addWidget(smart);
    smart->setVisible(!statistics);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("OK"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
    main->addWidget(buttons);
    const auto add = [list](const QString& path) {
        for (int i = 0; i < list->count(); ++i)
            if (list->item(i)->data(Qt::UserRole).toString() == path) return;
        auto* item = new QListWidgetItem(QFileInfo(path).fileName(), list);
        item->setData(Qt::UserRole, path);
        item->setToolTip(path);
    };
    QObject::connect(browse, &QPushButton::clicked, &dlg, [&] {
        const QString dir = lastFolder();
        if (use->currentIndex() == 1) {
            const QString folder = QFileDialog::getExistingDirectory(&dlg, tr("Choisir un dossier"), dir);
            if (folder.isEmpty()) return;
            QStringList patterns;
            patterns << psdfiles::patterns() << QStringLiteral("*.ora") << QStringLiteral("*.kra") << QStringLiteral("*.krz") << QStringLiteral("*.xcf") << QStringLiteral("*.xcf.gz") << QStringLiteral("*.xcfgz") << QStringLiteral("*.pdn") << affinityfile::patterns();
            for (const QString& f : imageio::readableSuffixes()) patterns << QStringLiteral("*.") + f;
            patterns << QStringLiteral("*.") + QLatin1String(kNativeSuffix);
            for (const QFileInfo& f : QDir(folder).entryInfoList(patterns, QDir::Files, QDir::Name)) add(f.absoluteFilePath());
        } else {
            // Les fichiers qui ne sont pas des images sont écartés, s'il reste au moins une image (PhotoCraft)
            QStringList files = QFileDialog::getOpenFileNames(&dlg, tr("Ouvrir"), dir), images;
            const QStringList formats = imageio::readableSuffixes();
            for (const QString& f : files)
                if (const QString ext = QFileInfo(f).suffix().toLower(); ext == QLatin1String(kNativeSuffix) || psdfiles::isSuffix(ext) || orafile::isSuffix(ext) || krafile::isSuffix(ext) || affinityfile::isSuffix(ext) || ext == QLatin1String("xcf") || ext == QLatin1String("xcfgz") || ext == QLatin1String("pdn") || f.toLower().endsWith(QLatin1String(".xcf.gz")) || formats.contains(ext)) images << f;
            for (const QString& f : images.isEmpty() ? files : images) add(f);
        }
    });
    QObject::connect(remove, &QPushButton::clicked, &dlg, [list] { qDeleteAll(list->selectedItems()); });
    QObject::connect(opened, &QPushButton::clicked, &dlg, [&] {
        // Seulement les documents enregistrés et inchangés depuis ; un message s'il en reste d'autres (PhotoCraft)
        bool left = false;
        for (int t = 0; t < tabs_->count(); ++t)
            if (auto* c = canvasAt(t)) {
                if (c->session()->path().isEmpty() || c->session()->isModified()) left = true;
                else add(c->session()->path());
            }
        if (left) QMessageBox::information(&dlg, tr("Imagine"), tr("Les documents doivent être enregistrés avant de pouvoir être fusionnés."));
    });
    QObject::connect(sort, &QPushButton::clicked, &dlg, [list] { list->sortItems(); });
    if (statistics) align->setChecked(lastAlign);
    // OK attend deux fichiers, ou un dossier ; Aligner aussi, sans perdre sa coche (PhotoCraft #14000, #26639)
    const auto refresh = [=] {
        const bool ready = list->count() >= (use->currentIndex() == 1 ? 1 : 2);
        buttons->button(QDialogButtonBox::Ok)->setEnabled(ready);
        align->setEnabled(ready);
        sort->setEnabled(list->count() > 1);
        remove->setEnabled(!list->selectedItems().isEmpty()); // (PhotoCraft #14004)
    };
    QObject::connect(list, &QListWidget::itemSelectionChanged, &dlg, refresh);
    QObject::connect(use, &QComboBox::currentIndexChanged, &dlg, refresh);
    QObject::connect(list->model(), &QAbstractItemModel::rowsInserted, &dlg, refresh);
    QObject::connect(list->model(), &QAbstractItemModel::rowsRemoved, &dlg, refresh);
    refresh();
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    dlg.resize(560, 380);
    if (dlg.exec() != QDialog::Accepted || list->count() == 0) return;
    QStringList paths;
    for (int i = 0; i < list->count(); ++i) paths << list->item(i)->data(Qt::UserRole).toString();
    if (stackMode) {
        const int mode = stackMode->currentData().toInt();
        lastMode = mode;
        lastAlign = align->isChecked();
        QApplication::setOverrideCursor(Qt::WaitCursor);
        imageStatistics(paths, mode, align->isChecked());
        QApplication::restoreOverrideCursor();
        return;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    loadFilesIntoStack(paths, smart->isChecked(), {}, align->isChecked());
    QApplication::restoreOverrideCursor();
}

std::vector<ProcessorSource> MainWindow::processorSources(const ImageProcessorSettings& st)
{
    std::vector<ProcessorSource> out;
    if (st.useOpen) {
        for (int t = 0; t < tabs_->count(); ++t) {
            auto* c = canvasAt(t);
            if (!c) continue;
            Session* s = c->session();
            ProcessorSource src;
            src.path = s->path();
            src.stem = s->path().isEmpty() ? s->title() : QFileInfo(s->path()).completeBaseName();
            if (!s->path().isEmpty()) src.dir = QFileInfo(s->path()).absolutePath();
            src.load = [s](img::Document& d, QString&) {
                d = s->doc();
                return true;
            };
            out.push_back(std::move(src));
        }
        return out;
    }
    const QDir root(st.inputDir);
    const auto stop = std::make_shared<bool>(false); // Annuler une lecture arrête aussi les suivantes
    for (const QString& path : processorInputFiles(st)) {
        ProcessorSource src;
        const QFileInfo f(path);
        src.stem = f.completeBaseName();
        src.dir = f.absolutePath();
        const QString rel = root.relativeFilePath(src.dir);
        src.relDir = rel == QLatin1String(".") ? QString() : rel;
        src.path = path;
        if (st.openFirst) {
            QFile file(path);
            src.raw = file.open(QIODevice::ReadOnly) && rawio::matches(path, {}, file.peek(65536));
        }
        src.load = [this, path, stop](img::Document& d, QString& error) {
            if (!*stop && readDocument(path, d, {}, &error)) return true;
            if (*stop = *stop || readStopped_; *stop) error = tr("lecture annulée");
            return false;
        };
        out.push_back(std::move(src));
    }
    return out;
}

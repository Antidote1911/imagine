// Calque › Calques vidéo, Pixellisation › Vidéo, Fichier › Exportation › Rendu vidéo… et Importation › Images vidéo dans
// des calques… : les commandes de la fenêtre principale (le modèle est dans core/video.h, la lecture dans footage.h)
#include "mainwindow.h"
#include "actionrecorder.h"

#include "canvaswidget.h"
#include "documentio.h"
#include "filebands.h"
#include "footage.h"
#include "imageio.h"
#include "session.h"
#include "startfolder.h"
#include "timelinepanel.h"

#include <QApplication>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QScopeGuard>
#include <QSettings>
#include <QStatusBar>

namespace {
QString lastDir() { return lastFolder(); }
void keepDir(const QString& path) { QSettings().setValue(QStringLiteral("files/lastDir"), QFileInfo(path).absolutePath()); }
} // namespace

bool MainWindow::loadFootage(Session* s, const QString& path, const QString& title, img::Footage& out)
{
    const auto host = s->doc().color.format.plainRgb8() ? nullptr : std::make_shared<const img::DocumentColor>(s->doc().color);
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QString error;
    const bool ok = footage::load(path, host, [this](const QString& file, img::Document& doc, QString* why) { return readDocument(file, doc, {}, why); }, out, error);
    QApplication::restoreOverrideCursor();
    if (!ok) QMessageBox::warning(this, title, error);
    return ok;
}

// Un métrage incomplet le dit après coup (PhotoCraft footage_warnings)
void MainWindow::footageWarnings(const img::Footage& footage, const QString& title)
{
    if (footage.warnings.empty()) return;
    QStringList lines;
    for (const std::string& w : footage.warnings) lines << QString::fromStdString(w);
    QMessageBox::warning(this, title, lines.join(QLatin1Char('\n')));
}

bool MainWindow::videoFramesToLayers(const QString& given)
{
    Session* s = idleSession();
    if (!s) return false;
    const QString title = tr("Images vidéo dans des calques");
    QString path = given;
    if (path.isEmpty()) path = QFileDialog::getExistingDirectory(this, title, lastDir());
    img::Footage footage;
    if (path.isEmpty() || !loadFootage(s, path, title, footage) || !s->insertFrameLayers(footage.frames)) return false;
    footageWarnings(footage, title);
    return true;
}

bool MainWindow::editVideo(const QString& label, const std::function<std::string(img::Document&)>& change)
{
    Session* s = idleSession();
    if (!s) return false;
    const QString why = s->editVideo(label, change);
    if (!why.isEmpty()) QMessageBox::warning(this, label, why);
    return why.isEmpty();
}

void MainWindow::videoCommand(const QString& label, img::VideoCommand command)
{
    editVideo(label, [command](img::Document& d) { return img::videoCommand(d, command); });
}

void MainWindow::rasterizeVideo()
{
    if (Session* s = idleSession(); s && s->doc().activeLayer() && img::isVideo(*s->doc().activeLayer()))
        editVideo(tr("Pixelliser la vidéo"), [](img::Document& d) {
            img::rasterizeVideo(d);
            return std::string();
        });
}

bool MainWindow::newVideoLayerFromFile(const QString& given)
{
    Session* s = idleSession();
    if (!s) return false;
    QString path = given;
    if (path.isEmpty()) path = QFileDialog::getOpenFileName(this, tr("Nouveau calque vidéo d'après un fichier"), lastDir());
    if (path.isEmpty()) return false;
    keepDir(path);
    const QString title = tr("Nouveau calque vidéo d'après un fichier");
    const QString absolute = QFileInfo(path).absoluteFilePath(), stem = QFileInfo(absolute).completeBaseName();
    if (!QFileInfo(absolute).isFile()) { // un dossier serait lu comme une suite, un tube attendrait (PhotoCraft bb6f324cc8)
        QMessageBox::warning(this, title, tr("« %1 » n'a pas pu être lu comme métrage.").arg(QFileInfo(absolute).fileName()));
        return false;
    }
    img::Footage footage;
    if (!loadFootage(s, absolute, title, footage)) return false;
    if (!editVideo(tr("Ajouter un calque vidéo"), [&](img::Document& d) { return img::addVideoLayer(d, footage, absolute.toStdString(), (stem.isEmpty() ? tr("Vidéo") : stem).toStdString()); }))
        return false; // le panneau Montage garde sa visibilité (PhotoCraft 7d8ea2ad34)
    recorder::instead({{.kind = recorder::Kind::VideoFile, .v = {0}, .text = absolute.toStdString()}});
    footageWarnings(footage, title);
    return true;
}

bool MainWindow::replaceFootage(const QString& given)
{
    Session* s = idleSession();
    if (!s) return false;
    const QString title = tr("Remplacer le métrage");
    QString path = given;
    if (path.isEmpty()) path = QFileDialog::getOpenFileName(this, title, lastDir());
    if (path.isEmpty()) return false;
    keepDir(path);
    const QString absolute = QFileInfo(path).absoluteFilePath();
    img::Footage footage;
    if (!loadFootage(s, absolute, title, footage)) return false;
    if (!editVideo(title, [&](img::Document& d) { return img::replaceFootage(d, footage, absolute.toStdString()); })) return false;
    recorder::instead({{.kind = recorder::Kind::VideoFile, .v = {1}, .text = absolute.toStdString()}});
    if (s->doc().timeline) showPanel(QStringLiteral("timeline"));
    footageWarnings(footage, title);
    return true;
}

bool MainWindow::reloadVideoFrame()
{
    Session* s = idleSession();
    const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
    if (!l || !img::isVideo(*l)) return false;
    const QString title = tr("Recharger l'image");
    if (img::beforeClip(s->doc(), *l)) { // avant de lire le fichier
        emit s->refused(QString::fromStdString(img::beforeClipRefusal()));
        return false;
    }
    img::Footage footage;
    if (!l->video->path.empty()) { // sinon la commande dit elle-même qu'il n'y a rien à relire
        const QString stored = QString::fromStdString(l->video->path), file = footage::resolve(stored, s->path());
        if (file.isEmpty()) {
            QMessageBox::warning(this, title, tr("Le métrage « %1 » n'est pas ouvert : son chemin n'est pas celui d'un fichier de cet ordinateur.").arg(stored));
            return false;
        }
        if (!loadFootage(s, file, title, footage)) return false;
    }
    if (!editVideo(title, [&](img::Document& d) { return img::reloadFrame(d, footage); })) return false;
    footageWarnings(footage, title);
    return true;
}

// La boîte de la cadence ; rien si elle est annulée
static std::optional<double> askRate(QWidget* parent, const QString& name, const QString& title, float now)
{
    QDialog dlg(parent);
    dlg.setObjectName(name);
    dlg.setWindowTitle(title);
    auto* form = new QFormLayout(&dlg);
    auto* fps = new QDoubleSpinBox;
    fps->setObjectName(QStringLiteral("footageFps"));
    fps->setDecimals(2);
    fps->setRange(0.01, 1000);
    fps->setValue(static_cast<double>(now));
    form->addRow(MainWindow::tr("Cadence (images par seconde) :"), fps);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Cancel)->setText(MainWindow::tr("Annuler"));
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(buttons);
    fps->selectAll();
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    return fps->value();
}

void MainWindow::interpretFootageDialog()
{
    Session* s = idleSession();
    const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
    if (!l || !img::isVideo(*l)) return;
    const QString title = tr("Interpréter le métrage");
    if (const auto rate = askRate(this, QStringLiteral("interpretFootage"), title, l->video->fps))
        editVideo(title, [rate = *rate](img::Document& d) { return img::interpretFootage(d, rate); });
}

// Cadence du montage, annulable : la durée en secondes reste, sauf avec un calque vidéo (PhotoCraft, timeline.setProps, qui
// n'a pas de boîte)
void MainWindow::timelineRateDialog()
{
    Session* s = idleSession();
    if (!s || !s->doc().timeline) return;
    const float now = s->doc().timeline->fps;
    const QString title = tr("Cadence du montage");
    const auto rate = askRate(this, QStringLiteral("timelineRate"), title, now);
    if (!rate || std::abs(*rate - static_cast<double>(now)) < 0.005) return;
    editVideo(title, [rate = *rate](img::Document& d) {
        img::setTimelineProps(d, {.fps = rate});
        return std::string();
    });
}

// Rendu vidéo… : le menu de PhotoCraft ne demande qu'un dossier, puis y écrit une suite PNG, une image du montage par
// fichier, posée sur du noir. Le document ne change pas
int MainWindow::renderVideo(const QString& given)
{
    Session* s = idleSession();
    if (!s) return 0;
    const QString title = tr("Rendu vidéo");
    QString dir = given;
    if (dir.isEmpty()) dir = QFileDialog::getExistingDirectory(this, title, lastDir());
    if (dir.isEmpty()) return 0;
    if (!QDir().mkpath(dir)) {
        QMessageBox::warning(this, title, tr("Impossible de créer le dossier « %1 ».").arg(QDir::toNativeSeparators(dir)));
        return 0;
    }
    img::Document doc = s->doc();
    img::storeVideo(doc);
    const int frames = doc.timeline ? std::max(1, doc.timeline->duration) : 1;
    QString stem = QFileInfo(s->title()).completeBaseName().trimmed();
    if (stem.count(QLatin1Char('.')) == stem.size()) stem = QStringLiteral("video");
    stem.replace(QLatin1Char('/'), QLatin1Char('_'));
    imageio::WriteOptions options;
    options.pngMatte = img::Rgba8{0, 0, 0, 255};
    QProgressDialog progress(this);
    progress.setObjectName(QStringLiteral("renderVideoProgress"));
    progress.setWindowTitle(title);
    progress.setCancelButtonText(tr("Annuler"));
    progress.setRange(0, frames);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(500);
    int written = 0;
    for (; written < frames; ++written) {
        // Annuler arrête entre deux images : celles déjà écrites restent
        progress.setLabelText(tr("Rendu de l'image %1 sur %2").arg(written + 1).arg(frames));
        progress.setValue(written);
        QApplication::processEvents();
        if (progress.wasCanceled()) {
            statusBar()->showMessage(tr("Rendu vidéo annulé : %1 images écrites").arg(written), 8000);
            return written;
        }
        if (doc.timeline) doc.timeline->current = written;
        img::syncVideo(doc);
        QString error;
        const QByteArray bytes = documentio::encodeImage(doc, QStringLiteral("png"), options, doc, error);
        const QString path = QDir(dir).filePath(stem + QStringLiteral("_%1.png").arg(written, 4, 10, QLatin1Char('0')));
        if (const QString kept = documentio::keptOriginal(s, path); !kept.isEmpty()) error = kept;
        if (!error.isEmpty() || bytes.isEmpty() || !documentio::writeBytes(path, bytes, error)) {
            progress.setValue(frames);
            QMessageBox::warning(this, title, tr("Image %1 : %2").arg(written + 1).arg(error));
            return written;
        }
        filebands::exportNoticed(error);
    }
    progress.setValue(frames);
    statusBar()->showMessage(tr("%1 images écrites dans « %2 »").arg(written).arg(QDir::toNativeSeparators(dir)), 8000);
    return written;
}

// Un calque vidéo ne se transforme pas : il devient d'abord un objet dynamique, après confirmation (PhotoCraft
// video_transform_prompt). Faux : la transformation ne commence pas
bool MainWindow::convertVideoForTransform()
{
    CanvasWidget* c = currentCanvas();
    Session* s = c ? c->session() : nullptr;
    const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
    if (!l || !img::isVideo(*l) || c->isTransforming() || s->editingMask() || s->alphaTarget() >= 0 || s->maskTransformTarget() || !s->transformMembers().empty()) return true;
    if (l->allLocks() & (img::LockPosition | img::LockAll | img::LockPixels)) return true; // le refus habituel dira pourquoi
    const QString key = QStringLiteral("dialogs/videoTransformSkip");
    if (!QSettings().value(key).toBool()) {
        QMessageBox box(QMessageBox::Warning, tr("Transformation manuelle"), tr("Transformer un calque vidéo demande de le convertir en objet dynamique."), QMessageBox::NoButton, this);
        box.setObjectName(QStringLiteral("videoTransformBox"));
        auto* convert = box.addButton(tr("Convertir"), QMessageBox::AcceptRole);
        box.addButton(tr("Annuler"), QMessageBox::RejectRole);
        box.setDefaultButton(convert);
        auto* skip = new QCheckBox(tr("Ne plus afficher"));
        box.setCheckBox(skip);
        box.exec();
        if (box.clickedButton() != convert) return false;
        if (skip->isChecked()) QSettings().setValue(key, true);
    }
    convertToSmartObject();
    l = s->doc().activeLayer();
    return l && l->smart;
}

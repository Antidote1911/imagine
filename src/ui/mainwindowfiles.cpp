// Création, ouverture, enregistrement et fermeture des documents.
#include "mainwindow.h"
#include "filebands.h"
#include "mainwindow_p.h"
#include "mainwindowaspects_p.h"

#include "actionrecorder.h"
#include "actionspanel.h"
#include "affinityfile.h"
#include "brushespanel.h"
#include "canvaswidget.h"
#include "clonesourcepanel.h"
#include "colordialogs.h"
#include "core/colormanage.h"
#include "core/artboard.h"
#include "core/frame.h"
#include "core/heiffile.h"
#include "core/imagefile.h"
#include "core/mockup.h"
#include "core/parallel.h"
#include "core/pdfimport.h"
#include "core/postscript.h"
#include "core/psd/atn.h"
#include "core/psd/psd.h"
#include "core/smartobject.h"
#include "diagnostics.h"
#include "documentarea.h"
#include "documentfonts.h"
#include "documentio.h"
#include "exportdialog.h"
#include "exportsvg.h"
#include "fileinfodialog.h"
#include "gradientpicker.h"
#include "homescreen.h"
#include "imageio.h"
#include "kys.h"
#include "layerspanel.h"
#include "newdocdialog.h"
#include "optionsbar.h"
#include "orafile.h"
#include "patternpicker.h"
#include "pdfsave.h"
#include "psdfiles.h"
#include "rawbytes.h"
#include "rawopen.h"
#include "rawseries.h"
#include "recovery.h"
#include "saveformats.h"
#include "saveoptions.h"
#include "scratchdisk.h"
#include "session.h"
#include "shapepicker.h"
#include "shortcutsdialog.h"
#include "startfolder.h"
#include "stylepicker.h"
#include "swatchespanel.h"

#include <QAction>
#include <QApplication>
#include <QByteArray>
#include <QCheckBox>
#include <QClipboard>
#include <QCollator>
#include <QColor>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QEvent>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHash>
#include <QIODevice>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QMap>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QObject>
#include <QPoint>
#include <QPointF>
#include <QPointer>
#include <QProgressDialog>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScopeGuard>
#include <QScopedValueRollback>
#include <QSet>
#include <QSettings>
#include <QSinglePointEvent>
#include <QSize>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QShortcut>
#include <QString>
#include <QStringList>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace mainwindow;

namespace mainwindow {

// Éclairage global des nouveaux documents : 120° et 30° s'il n'a pas été réglé sans document ouvert
img::GlobalLight newDocumentLight()
{
    img::GlobalLight l;
    QSettings settings;
    l.angle = std::clamp(settings.value(QStringLiteral("layerStyle/lightAngle"), l.angle).toFloat(), -180.f, 180.f);
    l.altitude = std::clamp(settings.value(QStringLiteral("layerStyle/lightAltitude"), l.altitude).toFloat(), 0.f, 90.f);
    return l;
}

} // namespace mainwindow

CanvasWidget* MainWindow::newDocument(int width, int height, bool whiteBackground, const QColor& background, double resolution)
{
    // Comme dans Photoshop : un fond blanc donne le seul calque Arrière-plan, un fond transparent « Calque 1 »
    img::Document doc(width, height);
    doc.light = newDocumentLight();
    if (resolution > 0) doc.resolution = resolution;
    if (whiteBackground) {
        doc.addLayer(tr("Arrière-plan").toStdString());
        doc.layer(0).pixels.fillRect(doc.bounds(), toRgba8(background));
        doc.layer(0).background = true;
    } else {
        doc.addLayer(tr("Calque 1").toStdString());
    }
    doc.xmp = newDocumentXmp(doc);
    auto* session = new Session(std::move(doc), tr("Nouveau"));
    session->setUntitledName(tr("Sans titre %1").arg(++untitledCounter_));
    return addCanvas(session);
}

// Ouvrir sous : le format demandé est nommé (PhotoCraft #14119)
static QString openFailure(const QString& path, const QString& format, const QString& why)
{
    const QString name = QFileInfo(path).fileName();
    return format.isEmpty() ? MainWindow::tr("« %1 » n'a pas pu être ouvert :\n%2").arg(name, why)
                            : MainWindow::tr("« %1 » n'a pas pu être ouvert au format %2 :\n%3").arg(name, rawbytes::layout(format) ? QStringLiteral("Photoshop Raw") : format.toUpper(), why);
}

// Un nom de fichier que l'Unicode ne sait pas écrire arrive avec U+FFFD à la place de ses octets : il ne désigne plus ce fichier,
// et l'ouvrir ou y écrire en viserait un autre (PhotoCraft #6601)
static bool lostName(const QString& path) { return path.contains(QChar::ReplacementCharacter) && !QFileInfo::exists(path); }

bool MainWindow::readDocument(const QString& path, img::Document& doc, const QString& format, QString* failure, bool asStored, bool preview, bool placed, bool* stopped)
{
    const auto refuse = [&](const QString& why) {
        if (failure) *failure = why;
        else QMessageBox::warning(this, tr("Ouverture impossible"), openFailure(path, format, why));
        return false;
    };
    if (lostName(path)) return refuse(tr("Le chemin n'est pas de l'Unicode valable ; renommez le fichier et ouvrez-le de nouveau."));
    QString error;
    QStringList notes;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    // Un document Affinity se lit dans un autre fil : une longue lecture montre une boîte, qui l'arrête
    std::unique_ptr<QProgressDialog> waiting;
    const QString reading = tr("Lecture de « %1 »…").arg(QFileInfo(path).fileName());
    readStopped_ = false;
    // Toute lecture se fait hors du fil de la fenêtre, qui répond ; sans fenêtre à l'écran, directement
    if (!stopped && isVisible() && QThread::currentThread() == thread()) stopped = &readStopped_;
    std::optional<bool> layered;
    if (stopped) {
        // L'arrêt demandé se lit dans ce fil-là ; false : la mémoire a manqué, ou annulé
        if (!awaitAside(reading, [&] { layered = documentio::readLayered(path, format, doc, error, notes, [] { return !img::detail::cancelFlag || !*img::detail::cancelFlag; }); }, *stopped, error)) layered = false;
    } else layered = documentio::readLayered(path, format, doc, error, notes, [&] {
        if (!waiting) {
            waiting = std::make_unique<QProgressDialog>(reading, tr("Annuler"), 0, 0, this);
            waiting->setObjectName(QStringLiteral("readingDialog"));
            waiting->setWindowModality(Qt::WindowModal);
            waiting->setMinimumDuration(500);
        }
        QApplication::processEvents(waiting->isVisible() ? QEventLoop::AllEvents : QEventLoop::ExcludeUserInputEvents);
        return !waiting->wasCanceled();
    });
    const bool cancelled = stopped ? *stopped : waiting && waiting->wasCanceled();
    waiting.reset();
    QApplication::restoreOverrideCursor();
    readStopped_ = cancelled;
    if (layered) {
        if (cancelled) { // par l'utilisateur : pas de message
            if (failure) *failure = tr("lecture annulée");
            return false;
        }
        if (!*layered) return refuse(error);
        // L'aperçu d'un document Affinity illisible s'ouvre, mais ne passe pas pour l'image elle-même
        if (doc.previewOnly && !preview) return refuse(affinityfile::previewRefusal());
        if (doc.previewOnly) {
            auto* told = new QMessageBox(QMessageBox::Information, tr("Ouvrir"), notes.join(QStringLiteral("\n\n")), QMessageBox::Ok, this);
            told->setObjectName(QStringLiteral("affinityPreview"));
            told->setTextFormat(Qt::PlainText);
            told->setAttribute(Qt::WA_DeleteOnClose);
            told->open();
        }
        if (!notes.isEmpty()) statusBar()->showMessage(notes.join(QStringLiteral(" · ")), 10000);
        return true;
    }
    if (const std::optional<bool> pdf = readPdf(path, doc, format, failure)) return *pdf;
    bool read = false;
    const auto image = [&] { read = documentio::readImage(path, format, doc, error, notes, asStored, !placed); };
    if (stopped) read = awaitAside(reading, image, *stopped, error) && read;
    else image();
    if (stopped && *stopped) {
        readStopped_ = true;
        if (failure) *failure = tr("lecture annulée");
        return false;
    }
    if (!read) return refuse(error);
    if (!notes.isEmpty()) statusBar()->showMessage(notes.join(QLatin1Char(' ')), 10000);
    return true;
}

// Un PDF, ou un fichier Illustrator (.ai) enregistré avec son PDF : une page par plan de travail (core/pdfimport.h), à la
// résolution et pour les pages choisies dans Préférences › Gestion des fichiers. Un EPS ou un .ai en PostScript : un seul
// plan de travail, de la taille de sa boîte englobante, à la même résolution. Rien si le fichier n'en est pas un
std::optional<bool> MainWindow::readPdf(const QString& path, img::Document& doc, const QString& format, QString* failure)
{
    QByteArray bytes;
    QString error;
    const std::optional<bool> found = documentio::pdfBytes(path, format, bytes, error);
    if (!found) return std::nullopt;
    if (!*found) {
        if (failure) *failure = error;
        else QMessageBox::warning(this, tr("Ouverture impossible"), openFailure(path, format, error));
        return false;
    }
    return readPdfData(path, bytes, doc, 0, failure);
}

bool MainWindow::readPdfData(const QString& path, const QByteArray& bytes, img::Document& doc, int page, QString* failure)
{
    img::PdfImportOptions options;
    options.dpi = prefs_.pdfDpi;
    options.singlePage = page > 0;
    options.firstPage = page ? page : prefs_.pdfFirstPage;
    options.lastPage = page ? page : prefs_.pdfLastPage;
    options.pageName = tr("Page %1").toStdString();
    QProgressDialog wait(tr("Lecture de « %1 »…").arg(QFileInfo(path).fileName()), tr("Annuler"), 0, 100, this);
    wait.setWindowModality(Qt::WindowModal);
    wait.setMinimumDuration(500);
    img::PdfImportResult r;
    { // dans son fil : une page lourde ou le programme d'un EPS peut tourner longtemps sans rien peindre, et Annuler répond
        std::atomic<float> done = 0;
        std::atomic<bool> stop = false;
        QElapsedTimer since;
        since.start();
        auto job = std::async(std::launch::async, img::withColorSettings([&] {
            return documentio::readPages(bytes, options, [&](float t) {
                done = t;
                return !stop;
            });
        }));
        while (job.wait_for(std::chrono::milliseconds(20)) != std::future_status::ready) {
            if (!stop && !wait.isVisible() && since.elapsed() > wait.minimumDuration()) wait.show();
            wait.setValue(std::min(99, static_cast<int>(done * 100)));
            if (wait.isVisible()) QCoreApplication::processEvents(); // la boîte est modale : rien d'autre ne s'ouvre pendant la lecture
            stop = stop || wait.wasCanceled();
        }
        r = job.get();
    }
    wait.reset();
    if (r.cancelled) {
        readStopped_ = true;
        if (failure) *failure = QString::fromStdString(r.error);
        return false; // annulé par l'utilisateur : pas de message
    }
    if (!r.error.empty()) {
        const auto why = QString::fromStdString(r.error);
        if (failure) *failure = why;
        else QMessageBox::warning(this, tr("Ouverture impossible"), tr("« %1 » n'a pas pu être ouvert :\n%2").arg(QFileInfo(path).fileName(), why));
        return false;
    }
    doc = std::move(r.doc);
    QStringList notes;
    for (const std::string& w : r.warnings) notes << QString::fromStdString(w);
    if (!notes.isEmpty()) statusBar()->showMessage(notes.join(QLatin1Char(' ')), 10000);
    return true;
}

// Fichier › Version précédente : le document reprend son fichier enregistré, en un état d'historique (comme dans
// Photoshop, on peut revenir en arrière)
void MainWindow::revert()
{
    CanvasWidget* canvas = currentCanvas();
    if (!canvas || canvas->isStroking()) return;
    Session* s = canvas->session();
    if (s->path().isEmpty()) return;
    canvas->cancelTransform();
    reloadDocument(s, tr("Version précédente"));
}

bool MainWindow::reloadDocument(Session* s, const QString& label, QString* failure)
{
    waitForSave();
    const QPointer<Session> kept(s);
    img::Document doc;
    if (!readDocument(s->path(), doc, {}, failure, prefs_.ignoreRotation && !s->upright()) || !kept) return false;
    if (!prefs_.ignoreExifProfile) img::tagExifSrgb(doc); // comme à l'ouverture
    s->takeSavedGeometry(doc);
    const bool raw = s->rawOriginal();
    s->replaceWithFile(std::move(doc), label);
    s->markSaved(s->path());
    s->setRawOriginal(raw);
    return true;
}

// Le document à transformation ouverte passe en premier. Fichier, les raccourcis et Quitter vont ensuite du dernier document
// ouvert au plus ancien, où que soient les onglets ; le menu d'un onglet prend l'actif, puis ceux de gauche en s'éloignant,
// puis ceux de droite (PhotoCraft #30329, #27771). Un document sans modification se ferme à son tour, sans question.
bool MainWindow::closeViews(QWidget* kept, bool fromTab, bool quitting)
{
    struct View {
        QPointer<CanvasWidget> canvas;
        std::array<int, 3> rank;
    };
    std::vector<View> views;
    const int active = std::max(0, area_->indexOf(currentCanvas()));
    for (int i = 0; i < area_->count(); ++i) {
        CanvasWidget* c = canvasAt(i);
        if (!c || c == kept) continue;
        const int first = c->isTransforming() ? 0 : 1;
        if (fromTab) views.push_back({c, {first, i <= active ? 0 : 1, i <= active ? active - i : i}});
        else views.push_back({c, {first, -c->session()->property("openRank").toInt(), -i}});
    }
    std::ranges::stable_sort(views, {}, &View::rank);
    const QPointer<CanvasWidget> front = currentCanvas();
    const auto pencil = qScopeGuard([this, front, normal = pencilClosesWith(front)] {
        if (!normal || (front && area_->indexOf(front) >= 0)) return;
        setPencilNormal();
        optionsBar_->refresh();
    });
    CloseAnswers answers;
    // Tout fermer et Fermer les autres sur plusieurs documents, modifiés ou non : la case est là à chaque question (PhotoCraft #29990)
    std::set<const Session*> closed;
    for (const View& v : views)
        if (!kept || static_cast<CanvasWidget*>(kept)->session() != v.canvas->session()) closed.insert(v.canvas->session());
    answers.several = closed.size() > 1;
    for (const View& v : views)
        if (Session* s = v.canvas->session(); s->isModified() && (!kept || static_cast<CanvasWidget*>(kept)->session() != s) && !answers.has(s)) answers.asked.emplace_back(s);
    // Le contenu ouvert d'un objet dynamique se ferme avant le document qui le porte : l'enregistrer demande ce document
    // (PhotoCraft)
    while (!views.empty()) {
        const auto holds = [&](const View& v) {
            return v.canvas && std::ranges::any_of(views, [&](const View& o) { return o.canvas && o.canvas != v.canvas && o.canvas->session()->smartParent() == v.canvas->session(); });
        };
        auto next = std::ranges::find_if_not(views, holds);
        if (next == views.end()) next = views.begin();
        const QPointer<CanvasWidget> canvas = next->canvas;
        views.erase(next);
        if (!canvas) continue;
        if (const int at = area_->indexOf(canvas); at >= 0 && !closeTab(at, true, quitting ? nullptr : &answers)) return false;
    }
    return true;
}

void MainWindow::closeOthers(bool fromTab)
{
    QPointer<CanvasWidget> kept = currentCanvas();
    if (!kept || !closeViews(kept, fromTab) || !kept) return;
    if (const int at = area_->indexOf(kept); at >= 0) tabs_->setCurrentIndex(at);
}

// Fichier › Ouvrir et le dépôt, y compris sur une vue, reconnaissent les mêmes bibliothèques.
static const QMap<QString, QString> presetPanels{
    {QStringLiteral("abr"), QStringLiteral("brushes")},
    {QStringLiteral("grd"), QStringLiteral("gradients")},
    {QStringLiteral("asl"), QStringLiteral("styles")},
    {QStringLiteral("csh"), QStringLiteral("shapes")},
    {QStringLiteral("atn"), QStringLiteral("actions")},
    {QStringLiteral("pat"), QStringLiteral("patterns")},
    {QStringLiteral("acb"), QStringLiteral("swatches")},
    {QStringLiteral("aco"), QStringLiteral("swatches")},
    {QStringLiteral("act"), QStringLiteral("swatches")},
    {QStringLiteral("ase"), QStringLiteral("swatches")},
    {QStringLiteral("kys"), QStringLiteral("shortcuts")},
    {QStringLiteral("psp"), QStringLiteral("shortcuts")},
};

bool MainWindow::openPresetFile(const QString& path, const QString& panel)
{
    // Un dossier, un tube ou un périphérique ne se lit pas comme un préréglage (PhotoCraft)
    if (const QFileInfo info(path); info.exists() && !info.isFile()) {
        QMessageBox::warning(this, tr("Importation impossible"), tr("« %1 » n'est pas un fichier ordinaire.").arg(info.fileName()));
        return false;
    }
    QString error;
    QStringList notes;
    QString firstBrush;
    QString status;
    if (panel == QLatin1String("shortcuts")) {
        const auto set = kys::readFile(path);
        if (set.error.isEmpty()) {
            editShortcuts(0, &set);
            return true;
        }
        error = set.error;
    } else if (panel == QLatin1String("brushes") || panel == QLatin1String("gradients")) {
        const bool brushes = panel == QLatin1String("brushes");
        const auto result = brushes ? BrushLibrary::instance().importAbr(path, this) : GradientStore::instance().importFile(path, this);
        error = result.error;
        if (error.isEmpty() && !result.count) return false;
        notes = result.notes;
        if (result.count) {
            if (brushes) {
                const auto& lib = BrushLibrary::instance();
                firstBrush = QString::fromStdString(lib.at(lib.count() - result.count)->name);
            }
            status = tr("Groupe « %1 » importé depuis « %2 ».").arg(result.group, QFileInfo(path).fileName());
        }
    } else if (panel == QLatin1String("styles")) {
        error = StyleLibrary::instance().importFile(path, &notes);
    } else if (panel == QLatin1String("patterns")) {
        PatternLibrary::instance().importFile(path, error);
    } else if (panel == QLatin1String("shapes")) {
        QString group;
        error = ShapeLibrary::instance().importFile(path, &group);
        status = tr("Groupe « %1 » importé depuis « %2 ».").arg(group, QFileInfo(path).fileName());
    } else if (panel == QLatin1String("actions")) {
        if (actionsPanel_->recording() || actionsPanel_->playing() || !actionsPanel_->loadFile(path, false)) return false;
    } else {
        error = SwatchStore::instance().importFile(path, false, &notes);
    }
    if (!error.isEmpty()) {
        QMessageBox::warning(this, tr("Importation impossible"), tr("Impossible d'importer « %1 ».\n%2").arg(QFileInfo(path).fileName(), error));
        return false;
    }
    QSettings().setValue(QStringLiteral("files/lastDir"), QFileInfo(path).absolutePath());
    setHomeVisible(false);
    if (!firstBrush.isEmpty()) brushesPanel_->choose(firstBrush);
    showPanel(panel);
    notes.prepend(status.isEmpty() ? tr("Bibliothèque « %1 » importée.").arg(QFileInfo(path).fileName()) : status);
    statusBar()->showMessage(notes.join(QStringLiteral(" · ")), 10000);
    return true;
}

// Le document lu dans path. Un format qu'Imagine n'écrit pas laisse le document sans fichier : Enregistrer en demande un autre
// et ne touche jamais au sien
Session* mainwindow::openedSession(img::Document doc, const QString& path)
{
    const bool readOnly = std::exchange(doc.sourceReadOnly, false);
    doc.previewOnly = false;
    auto* session = new Session(std::move(doc), QCoreApplication::translate("MainWindow", "Ouvrir"));
    if (readOnly) session->setUntitledName(QFileInfo(path).completeBaseName());
    session->markSaved(readOnly ? QString() : path);
    return session;
}

// Un fichier déjà ouvert montre son onglet : pas de second exemplaire lié au même fichier (PhotoCraft #6598)
bool MainWindow::showIfOpen(const QString& path)
{
    const QString file = QFileInfo(path).canonicalFilePath();
    if (file.isEmpty()) return false;
    for (int i = 0; i < tabs_->count(); ++i)
        if (const CanvasWidget* c = canvasAt(i); c && !c->session()->path().isEmpty() && !c->session()->fileReplaced() && QFileInfo(c->session()->path()).canonicalFilePath() == file) {
            tabs_->setCurrentIndex(i);
            setHomeVisible(false);
            addRecent(path); // le dernier demandé reste en tête des fichiers récents
            return true;
        }
    return false;
}

void MainWindow::openFromLaunch(const QStringList& files)
{
    if (isMinimized()) setWindowState((windowState() & ~Qt::WindowMinimized) | Qt::WindowActive);
    raise();
    activateWindow();
    launched_ += files;
    if (launched_.isEmpty() || launchTimer_) return;
    const auto open = [this] {
        if (QApplication::activeModalWidget() || QApplication::activePopupWidget() || QApplication::mouseButtons() != Qt::NoButton || asides_ > 0 || actionsPanel_->playing()) return;
        // Arrêté d'abord : une ouverture longue fait tourner la boucle avant qu'il soit supprimé
        launchTimer_->stop();
        std::exchange(launchTimer_, nullptr)->deleteLater();
        for (const QString& path : std::exchange(launched_, {})) openFile(path);
    };
    launchTimer_ = new QTimer(this);
    connect(launchTimer_, &QTimer::timeout, this, open);
    launchTimer_->start(200);
    open();
}

bool MainWindow::openFile(const QString& path, const QString& format, bool upright, const rawio::Recipe* recipe)
{
    if (diagnostics::enabled()) diagnostics::record("file.open.begin", nullptr, nullptr, {{"type", diagnostics::fileType(path)}, {"forced", !format.isEmpty()}});
    const auto finishOpen = qScopeGuard([] { diagnostics::record("file.open.end"); });
    if (format.isEmpty()) {
        const QString panel = presetPanels.value(QFileInfo(path).suffix().toLower());
        if (!panel.isEmpty()) return openPresetFile(path, panel);
        if (showIfOpen(path)) return true;
    }
    const documentfonts::Loaded fonts = documentfonts::load(path); // avant la lecture : ses textes les trouvent déjà
    img::Document doc;
    std::optional<img::Document> read; // un .imagine tel quel, que son historique attend
    bool recolored = false;            // la réponse sur le profil a changé le document
    QFile file(path);
    const bool raw = file.open(QIODevice::ReadOnly) && rawio::matches(path, format.toLatin1(), file.peek(65536));
    if (raw) {
        QString error;
        QStringList notes;
        std::optional<rawio::Recipe> given;
        if (recipe) given = *recipe;
        file.close();
        if (!rawio::openFile(path, doc, error, &notes, this, recipe ? &given : nullptr)) {
            if (!error.isEmpty()) QMessageBox::warning(this, tr("Ouverture impossible"), error);
            return false;
        }
        if (!notes.isEmpty()) statusBar()->showMessage(notes.join(QLatin1Char(' ')), 10000);
    } else {
        file.close();
        if (!readDocument(path, doc, format, nullptr, prefs_.ignoreRotation && !upright, true)) return false;
        if (QFileInfo(path).suffix().compare(QLatin1String(kNativeSuffix), Qt::CaseInsensitive) == 0 && (format.isEmpty() || format == QLatin1String(kNativeSuffix))) read = doc;
        if (!prefs_.ignoreExifProfile) img::tagExifSrgb(doc);
        if (!colorui::askOpenProfile(this, QFileInfo(path).fileName(), doc, &recolored)) return false;
    }
    auto* session = openedSession(std::move(doc), path);
    session->setUpright(upright);
    session->setRawOriginal(raw);
    layersPanel_->collapseEffects(session->doc());
    addCanvas(session);
    if (read) session->loadHistory(path, std::move(*read), scratch_ ? scratch_->shared() : nullptr);
    if (recolored) session->setUnsaved(true); // le fermer demande de l'enregistrer (PhotoCraft #30907)
    QSettings().setValue(QStringLiteral("files/lastDir"), QFileInfo(path).absolutePath());
    addRecent(path);
    if (!fonts.notes.isEmpty()) statusBar()->showMessage(fonts.notes.join(QLatin1Char(' ')), 10000);
    fireScriptEvent(QStringLiteral("openDocument"));
    return true;
}

// Le document que décrit la boîte Nouveau document, ou imagine-cli run --new
img::Document MainWindow::documentFor(const NewDocumentSpec& spec)
{
    img::Document doc(spec.width, spec.height);
    doc.resolution = spec.resolution;
    doc.pixelAspect = {spec.pixelAspect, spec.pixelAspectName.toStdString()};
    doc.light = newDocumentLight();
    doc.color.format = {spec.mode, spec.depth};
    if (!spec.profile.isEmpty()) doc.color.setProfile(img::resolveProfile(spec.profile.toStdString()));
    if (spec.artboard) {
        // Le fond est celui du plan, le calque de peinture reste vide (PhotoCraft, new_artboard_document).
        img::Artboard board;
        using Background = img::Artboard::Background;
        if (!spec.background) board.background = Background::Transparent;
        else if (*spec.background == Qt::black) board.background = Background::Black;
        else if (*spec.background != Qt::white) {
            board.background = Background::Custom;
            board.color = toRgba8(*spec.background);
        }
        doc.addLayer(tr("Calque 1").toStdString());
        doc.layer(0).depth = 1;
        img::makeArtboard(doc, doc.bounds(), board, img::nextArtboardName(doc, tr("Plan de travail").toStdString()), false);
    } else if (spec.background) { // fond coloré : le seul calque Arrière-plan
        doc.addLayer(tr("Arrière-plan").toStdString());
        const QColor& c = *spec.background;
        img::Rgba8 fill{static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue()), 255};
        if (spec.mode == img::ColorMode::Bitmap) fill = qGray(c.rgb()) >= 128 ? img::Rgba8{255, 255, 255, 255} : img::Rgba8{0, 0, 0, 255}; // noir ou blanc seulement
        doc.layer(0).pixels.fillRect(doc.bounds(), fill);
        doc.layer(0).background = true;
        img::settle(doc, nullptr);
    } else {
        doc.addLayer(tr("Calque 1").toStdString());
    }
    doc.xmp = newDocumentXmp(doc);
    return doc;
}

void MainWindow::newDialog()
{
    // La boîte de Photoshop ; le préréglage « Presse-papiers » quand le presse-papiers contient une image
    std::optional<QSize> clip;
    if (const QImage im = mainwindow::copiedImage(); !im.isNull()) clip = im.size();
    // Mêmes formats et coefficients que le menu Affichage. Le dialogue propose déjà les pixels carrés.
    NewDocumentDefaults defaults{prefs_.printPpi(), prefs_.screenPpi(), {}, prefs_.printResolutionPerCm, prefs_.screenResolutionPerCm, prefs_.legacyNewDocument,
                                 prefs_.rulerUnit == 1 || prefs_.rulerUnit == 4 || prefs_.rulerUnit == 5};
    const AspectList aspects = AspectList::load();
    for (const auto& [id, ratio] : kPixelAspects) {
        const auto* action = commands_.value(QLatin1String(id));
        if (ratio == 1 || !action || !action->isVisible()) continue;
        const QString name = aspects.renamed.value(QLatin1String(id)).toString();
        const bool own = aspects.renamed.contains(QLatin1String(id));
        defaults.aspects.push_back({QLatin1String(id), own ? name : action->text().remove(QLatin1Char('&')), ratio, name});
    }
    for (const auto& [name, ratio] : aspects.saved)
        if (ratio >= 0.1 && ratio <= 10)
            defaults.aspects.push_back({QStringLiteral("custom:%1:%2").arg(QString::number(ratio, 'g', 16), name), name, ratio, name});
    // Le facteur en plus quand plusieurs portent le même nom (PhotoCraft #27908)
    const auto listed = defaults.aspects;
    for (auto& entry : defaults.aspects)
        if (std::ranges::count(listed, entry.label, &DocumentPixelAspect::label) > 1) entry.label = AspectList::label(entry.label, entry.ratio);
    const auto spec = askNewDocument(this, tr("Sans titre %1").arg(untitledCounter_ + 1), tools_.background, clip, defaults);
    if (!spec) return;
    auto* session = new Session(documentFor(*spec), tr("Nouveau"));
    ++untitledCounter_;
    session->setUntitledName(spec->name);
    auto* canvas = addCanvas(session);
    if (canvas->viewStretch() != 1.) canvas->fitToWindow();
    updateActions();
    // Un document créé par une action ou un script ne lance pas l'événement (PhotoCraft #26532)
    if (scriptDepth_ == 0 && (!actionsPanel_ || !actionsPanel_->playing())) fireScriptEvent(QStringLiteral("newDocument"));
}

void MainWindow::openDialog()
{
    QStringList patterns{QStringLiteral("*.") + QLatin1String(kNativeSuffix)};
    patterns << psdfiles::patterns() << QStringLiteral("*.ora") << QStringLiteral("*.kra") << QStringLiteral("*.krz") << QStringLiteral("*.xcf") << QStringLiteral("*.xcf.gz") << QStringLiteral("*.xcfgz") << QStringLiteral("*.pdn") << affinityfile::patterns();
    for (const QString& f : imageio::readableSuffixes()) patterns << QStringLiteral("*.") + f;
    for (const QString& ext : presetPanels.keys())
        patterns << QStringLiteral("*.") + ext << QStringLiteral("*.") + ext.toUpper();
    if (img::pdfImportAvailable()) patterns << QStringLiteral("*.pdf") << QStringLiteral("*.ai") << QStringLiteral("*.eps");
    const QString dir = lastFolder();
    QStringList filters = tr("Images et paramètres prédéfinis (%1);;Tous les fichiers (*)").arg(patterns.join(QLatin1Char(' '))).split(QStringLiteral(";;"));
    const QStringList each = saveformats::openFilters(patterns);
    for (qsizetype i = 0; i < each.size(); ++i) filters.insert(1 + i, each[i]);
    const QStringList paths = QFileDialog::getOpenFileNames(this, tr("Ouvrir"), dir, filters.join(QStringLiteral(";;")));
    recordOpen(openFiles(paths));
}

// Des fichiers ouverts ensemble : plusieurs photos RAW partagent une seule fenêtre Camera Raw, où celles qui restent choisies
// s'ouvrent avec leurs réglages (PhotoCraft #21760)
QStringList MainWindow::openFiles(const QStringList& paths)
{
    QStringList raws;
    if (paths.size() > 1 && rawio::Defaults::load().interactive)
        for (const QString& p : paths)
            if (QFile file(p); file.open(QIODevice::ReadOnly) && rawio::matches(p, {}, file.peek(65536)) && !raws.contains(p)) raws << p;
    QHash<QString, rawio::Recipe> recipes;
    QStringList previews; // les photos qui n'ont que le JPEG de l'appareil à montrer
    if (raws.size() > 1) {
        QStringList notes;
        const auto photos = rawio::openSeries(this, raws, &notes, &previews);
        if (photos)
            for (const auto& photo : *photos) recipes.insert(photo.path, photo.recipe);
        if (!notes.isEmpty()) statusBar()->showMessage(notes.join(QLatin1Char(' ')), 10000);
    }
    QStringList opened;
    for (const QString& p : paths) {
        if (raws.size() > 1 && raws.contains(p) && !previews.contains(p)) {
            const auto recipe = recipes.constFind(p);
            if (recipe != recipes.cend() && openFile(p, {}, false, &*recipe)) opened << p;
        } else if (openFile(p)) opened << p;
    }
    return opened;
}

// Les fichiers ouverts sont dans l'étape, que la lecture rouvre sans boîte (PhotoCraft)
void MainWindow::recordOpen(const QStringList& paths, const QString& format)
{
    std::vector<img::atn::Op> steps;
    for (const QString& p : paths)
        steps.push_back({.kind = img::atn::Op::Kind::Open, .text = img::atn::joined(QFileInfo(p).absoluteFilePath().toStdString(), format.toStdString())});
    if (steps.empty()) actionsPanel_->dropCommand();
    else recorder::instead(steps);
}

// Une maquette ne garde sa modification que dans le format d'Imagine (PhotoCraft mockup_export_loses_editability) : ailleurs
// le document est écrit en copie, et jamais par-dessus son propre fichier, qui garderait sinon une maquette aplatie
static bool mockupLosesEditability(const Session* s, const QString& path)
{
    return QFileInfo(path).suffix().toLower() != QLatin1String(kNativeSuffix) && img::hasMockups(s->doc());
}

// Un PSD écrit comme des pixels les objets dynamiques emboîtés sur plus de 8 niveaux : il ne garde pas tout le document
// (PhotoCraft holds_at et losses_at, #22746). L'enregistrement n'est alors qu'une copie, et Enregistrer passe par
// Enregistrer sous pour ne pas remplacer le fichier du document par moins que ce qu'il contient.
// De même pour les images des calques vidéo, dans un TIFF à calques aussi (#30080).
static QStringList layeredLosses(const Session* s, const QString& path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    const bool psd = psdfiles::isSuffix(suffix), tiff = (suffix == QLatin1String("tif") || suffix == QLatin1String("tiff")) && imageio::tiffCanKeepLayers(s->doc());
    QStringList lost;
    if ((psd || tiff) && (img::holdsVideo(s->doc()) || img::contentsHoldVideo(s->doc()))) lost << MainWindow::tr("les images des calques vidéo");
    if (psd && img::psdFlattensNested(s->doc())) lost << MainWindow::tr("objets dynamiques emboîtés sur plus de 8 niveaux");
    return lost;
}

bool MainWindow::refuseMockupExport(const Session* s, const QString& path, QString* failure)
{
    if (s->path().isEmpty() || !mockupLosesEditability(s, path)) return false;
    const QFileInfo target(path), original(s->path());
    if (target.absoluteFilePath() != original.absoluteFilePath() && target != original) return false;
    const QString reason = tr("Exportez la maquette dans un autre fichier pour garder l'original modifiable.");
    if (failure) *failure = reason;
    else QMessageBox::warning(this, tr("Imagine"), reason);
    return true;
}

bool mainwindow::isOwnFile(const Session* s, const QString& path)
{
    if (s->path().isEmpty()) return false;
    const QFileInfo target(path), own(s->path());
    return target.absoluteFilePath() == own.absoluteFilePath() || target == own;
}

bool MainWindow::writeFile(CanvasWidget* canvas, const QString& path, bool copy, QString* failure, const imageio::WriteOptions* options)
{
    if (lostName(path)) {
        if (failure) *failure = tr("Le chemin n'est pas de l'Unicode valable ; enregistrez sous un autre nom.");
        return false;
    }
    // Les appels directs doivent enregistrer le même résultat que les commandes du menu Fichier.
    if (mockupLosesEditability(canvas->session(), path)) {
        if (refuseMockupExport(canvas->session(), path, failure)) return false;
        copy = true;
    }
    if (!layeredLosses(canvas->session(), path).isEmpty()) copy = true;
    if (canvas->isTransforming()) {
        const bool applied = canvas->commitTransform();
        if (canvas->isTransforming()) {
            if (failure) *failure = tr("La boîte est trop déformée pour conserver la grille. Déplacez un coin.");
            return false;
        }
        if (!applied) { // Non à la question des formes dynamiques
            if (failure) *failure = tr("La transformation des points n'a pas été appliquée.");
            return false;
        }
    }
    if (!writeSessionFile(canvas->session(), path, copy, failure, options, true)) return false;
    wrote_ = true;
    return true;
}

// Un autre document ouvert sur le même fichier n'est plus celui du disque (#6597).
void MainWindow::fileWritten(Session* s, const QString& path)
{
    const QFileInfo target(path);
    for (int i = 0; i < area_->count(); ++i) {
        auto* other = canvasAt(i);
        if (!other || other->session() == s || other->session()->path().isEmpty()) continue;
        if (QFileInfo(other->session()->path()) == target) other->session()->setFileReplaced();
    }
}

void MainWindow::afterSave(const QPointer<Session>& session, const QString& path, bool copy)
{
    refreshLinked(path, session); // les objets dynamiques liés à ce fichier reprennent son contenu
    fireScriptEvent(QStringLiteral("saveDocument"));
    // Fichiers d'image : écrits après chaque enregistrement du document (pas d'une copie)
    if (!copy && session && session->imageAssets() && prefs_.generatorEnabled) {
        QStringList errors;
        const QStringList files = generateImageAssets(session, {}, &errors);
        if (!files.isEmpty() || !errors.isEmpty())
            statusBar()->showMessage(tr("%n fichier(s) d'image généré(s).", nullptr, static_cast<int>(files.size())) +
                                         (errors.isEmpty() ? QString() : QStringLiteral(" ") + errors.join(QStringLiteral(" · "))),
                                     10000);
    }
}

bool MainWindow::askSaveOptions(Session* s, const QString& path, imageio::WriteOptions& options)
{
    if (saveoptions::ask(this, s->doc(), QFileInfo(path).suffix(), prefs_.quickQuality, options, tools_.foreground, tools_.background)) return true;
    statusBar()->showMessage(tr("Enregistrement annulé."), 6000);
    return false;
}

bool MainWindow::writeSessionFile(Session* s, const QString& path, bool copy, QString* failure, const imageio::WriteOptions* options, bool open)
{
    const QPointer<Session> alive(s);
    const auto agreed = std::exchange(agreed_, std::nullopt);
    waitForSave(); // jamais deux écritures à la fois
    if (!alive) return false;
    if (diagnostics::enabled()) diagnostics::record("file.save.begin", s, &tools_, {{"copy", copy}, {"type", diagnostics::fileType(path)}});
    const auto finishSave = qScopeGuard([] { diagnostics::record("file.save.end"); });
    const auto refuse = [this, failure, path](const QString& why) {
        if (failure) *failure = why;
        else QMessageBox::warning(this, tr("Enregistrement impossible"), tr("« %1 » n'a pas pu être enregistré :\n%2").arg(QFileInfo(path).fileName(), why));
        return false;
    };
    // Même après un Oui à la question de la boîte de fichier : rien ne referait une photo RAW
    if (const QString kept = documentio::keptOriginal(nullptr, path); !kept.isEmpty()) return refuse(kept);
    s->writeLogToMetadata();
    const QString suffix = QFileInfo(path).suffix().toLower();
    std::optional<bool> preview, maximize;
    const bool psd = psdfiles::isSuffix(suffix), pdf = suffix == QLatin1String("pdf");
    const bool native = suffix == QLatin1String(kNativeSuffix), own = isOwnFile(s, path);
    // Enregistrer, et Enregistrer et fermer d'un lot, gardent l'image fusionnée du PSD ou s'en passent comme lui ; Enregistrer sous et
    // une copie suivent la préférence (PhotoCraft #28449)
    if (psd && own && !copy && (!options || options->inPlace)) maximize = s->doc().psdMerged;
    if (!failure && (psd || native)) {
        const auto prefs = Preferences::load();
        const bool askPreview = prefs.imagePreviews == 2 && (psd || s->canSavePreview());
        const bool askMerged = psd && prefs.maximizePsd == 2 && !maximize;
        const QPointer<Session> target(s);
        // « Ne plus afficher » (PhotoCraft #25904) : la réponse devient celle des Préférences, jusqu'à la remise à zéro des avertissements
        auto* skip = askMerged ? new QCheckBox(tr("Ne plus afficher")) : nullptr;
        if (skip) {
            skip->setObjectName(QStringLiteral("psdCompatibilitySkip"));
            skip->setToolTip(tr("Garder cette réponse dans Préférences › Gestion des fichiers"));
        }
        const auto keep = [skip](const char* key, const std::optional<bool>& yes) {
            if (!skip || !skip->isChecked() || !yes) return;
            QSettings().setValue(QStringLiteral("prefs/") + QLatin1String(key), *yes ? 0 : 1);
            QSettings().setValue(QStringLiteral("dialogs/%1Skip").arg(QLatin1String(key)), *yes ? 0 : 1);
        };
        if (askMerged && askPreview) {
            // Un seul dialogue pour deux préférences indépendantes.
            QDialog dlg(this);
            dlg.setWindowTitle(tr("Compatibilité PSD et PSB"));
            auto* layout = new QVBoxLayout(&dlg);
            auto* thumb = new QCheckBox(tr("Enregistrer une vignette pour l’accueil"));
            auto* merged = new QCheckBox(tr("Inclure une image fusionnée pour les autres applications (fichier plus volumineux)"));
            thumb->setObjectName(QStringLiteral("savePreview"));
            merged->setObjectName(QStringLiteral("saveMerged"));
            thumb->setChecked(true);
            merged->setChecked(true);
            layout->addWidget(thumb);
            layout->addWidget(merged);
            layout->addWidget(skip);
            auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
            connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
            connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
            layout->addWidget(buttons);
            if (dlg.exec() != QDialog::Accepted) return false;
            preview = thumb->isChecked();
            maximize = merged->isChecked();
            keep("imagePreviews", preview);
            keep("maximizePsd", maximize);
        } else if (askMerged || askPreview) {
            QMessageBox box(QMessageBox::Question, askMerged ? tr("Compatibilité PSD et PSB") : tr("Aperçu de l’image"),
                askMerged ? tr("Inclure une image fusionnée pour les applications qui ne lisent pas les calques ? Le fichier sera plus volumineux.")
                          : tr("Enregistrer une vignette dans ce fichier pour l’afficher à l’accueil ?"),
                QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, this);
            box.setDefaultButton(QMessageBox::Yes);
            if (skip) box.setCheckBox(skip);
            const int answer = box.exec();
            if (answer != QMessageBox::Yes && answer != QMessageBox::No) return false;
            (askMerged ? maximize : preview) = answer == QMessageBox::Yes;
            keep("maximizePsd", maximize);
        }
        if (!target) return false;
    }
    // Le document tel qu'il est maintenant : ses tuiles sont partagées, et une retouche faite pendant l'écriture n'y entre pas
    s->finishLate();
    const auto saving = std::make_shared<Session::Saving>(native ? s->withHistory() : s->saving());
    const bool ora = orafile::isSuffix(suffix);
    const bool drawable = s->readyApart(saving->doc); // sinon, un filtre dynamique ne se refait que dans ce fil
    WriteWork work;
    if (pdf) {
        work = [saving, path, pdfX = options ? options->pdfX : std::nullopt, title = QFileInfo(s->path().isEmpty() ? path : s->title()).completeBaseName()](Written& w) {
            const PdfSaveResult r = pdfX ? documentToPdfX(saving->doc, *pdfX, title) : documentToPdf(saving->doc);
            w.error = r.error;
            w.notes = r.warnings;
            w.ok = !r.bytes.isEmpty() && documentio::writeBytes(path, r.bytes, w.error);
        };
    } else if (native) {
        work = [saving, path, preview](Written& w) { w.ok = Session::writeStored(*saving, path, w.error, preview, &w.note); };
    } else {
        // Le mode, la profondeur et le profil du document, autant que le format les garde (src/ui/imageio.h)
        work = [saving, path, suffix, psd, ora, preview, maximize, given = options && copy, options = options ? std::optional(*options) : std::nullopt](Written& w) {
            const img::Document& all = saving->doc;
            // Une copie sans ses calques ou ses couches alpha : le document ouvert les garde
            const std::optional<img::Document> lighter = given ? saveoptions::copyOf(all, suffix, *options) : std::nullopt;
            const img::Document& doc = lighter ? *lighter : all;
            if (ora) return void(w.ok = orafile::write(path, all, w.error, &w.notes));
            if (psd) return void(w.ok = psdfiles::write(path, doc, w.error, &w.notes, maximize, true, preview, std::nullopt, &w.merged));
            imageio::WriteOptions defaults = options.value_or(imageio::WriteOptions());
            // Un WebP reste comme il est venu, sans perte ou à sa qualité ; un autre document s'enregistre sans perte (PhotoCraft #4032)
            if (suffix == QLatin1String("webp") && !defaults.qualityAsked) defaults.quality = all.sourceWebpQuality >= 0 ? all.sourceWebpQuality : 100;
            if (!options && all.sourceJpegQuality && saveoptions::kindFor(all, suffix) == saveoptions::Kind::Jpeg) defaults.quality = all.sourceJpegQuality;
            w.ok = documentio::saveImage(path, doc, suffix, defaults, all, w.error, &w.notes);
        };
    }
    // La version du fichier que cette écriture remplace. Une autre application peut la changer entre-temps ; un fichier disparu, lui,
    // n'a plus rien à perdre
    const auto expected = own && !copy && agreed ? agreed : Session::fileStampOf(path);
    work = [work = std::move(work), path, expected](Written& w) {
        filebands::Replacing replacing{[&] { const auto now = Session::fileStampOf(path); return !now || now == expected; }, {}};
        {
            const filebands::ReplaceScope scope(&replacing);
            work(w);
        }
        if (w.ok && !replacing.finish) w.stamp = Session::fileStampOf(path);
        if (w.ok) w.finish = std::move(replacing.finish);
    };
    const bool tiff = suffix == QLatin1String("tif") || suffix == QLatin1String("tiff");
    const bool apart = open && prefs_.backgroundSave && drawable && s->bigEnoughForLate(), step = actionsPanel_->recording() || actionsPanel_->playing() || batching_;
    const bool late = apart && lateSaves_ && !failure && !step;
    // Ce qui suit attend le fichier : une étape, un lot, Tout enregistrer. Sans fenêtre, sur place
    const bool watched = apart && !late && (step || savingAll_) && isVisible();
    const bool cancellable = native || psd || tiff || ora || pdf || suffix == QLatin1String("png") || suffix == QLatin1String("webp");
    const auto done = [=, this, tiffLayers = !options || options->tiffLayers](Session* to, const Written& result) {
        if (!result.ok) return refuse(result.error);
        Written w = result;
        if (w.finish) { // le nouveau fichier attend à côté, l'ancien est entier
            if (failure || actionsPanel_->playing()) return refuse(tr("Une autre application l'a modifié pendant l'enregistrement. Sa version est gardée."));
            const QPointer<Session> asked(to);
            for (auto seen = Session::fileStampOf(path); seen;) {
                if (!askReplaceChanged(path, own && !copy)) {
                    statusBar()->showMessage(tr("Enregistrement annulé."), 6000);
                    return false;
                }
                const auto now = Session::fileStampOf(path); // encore changé pendant la question
                if (now == seen) break;
                seen = now;
            }
            to = asked;
            w.error.clear();
            if (!w.finish(w.error)) return refuse(w.error);
            w.stamp = Session::fileStampOf(path);
        }
        saving->stamp = w.stamp;
        bool asCopy = copy;
        QString message;
        int time = 6000;
        if (pdf) {
            message = w.notes.join(QLatin1Char(' '));
            time = 10000;
        } else if (native) {
            message = copy ? tr("Copie enregistrée.") : tr("Enregistré.");
            if (!w.note.isEmpty()) message += QLatin1Char(' ') + w.note, time = 12000;
        } else if (psd || ora) {
            // Les avertissements d'écriture OpenRaster signalent des données que l'archive ne garde pas.
            if (ora && !w.notes.isEmpty()) asCopy = true;
            // Ce que le format ne garde pas tel quel ; sinon, un enregistrement comme un autre
            message = !w.notes.isEmpty() ? w.notes.join(QStringLiteral(" · ")) : asCopy ? tr("Copie enregistrée.") : tr("Enregistré.");
            if (!w.notes.isEmpty()) time = 10000;
        } else {
            const img::Document& doc = saving->doc;
            const bool layeredTiff = tiff && imageio::tiffCanKeepLayers(doc);
            const bool kept = layeredTiff && tiffLayers;
            if (layeredTiff && !kept) asCopy = true;
            const bool flattened = !kept && doc.layerCount() > 1;
            // Une note dit ce que le TIFF ne garde pas de l'image ; celle du XMP d'origine n'en fait pas une copie
            if (tiff && w.notes != QStringList(documentio::lostXmp(doc)) && !w.notes.isEmpty()) asCopy = true;
            message = flattened && tiff ? tr("Copie TIFF aplatie enregistrée.")
                      : flattened       ? tr("Enregistré (image aplatie : ce format ne garde pas les calques).")
                      : asCopy          ? tr("Copie enregistrée.")
                                        : tr("Enregistré.");
            if (!w.notes.isEmpty()) message += QLatin1Char(' ') + w.notes.join(QLatin1Char(' ')), time = 10000;
        }
        if (!w.error.isEmpty()) message += QLatin1Char(' ') + w.error, time = 15000; // le dossier, pas sur disque (filebands::save)
        // Ce que le fichier du document a maintenant, même par une copie posée dessus ; ce n'est pas un état de l'historique
        if (to && psd && (!asCopy || own)) to->doc().psdMerged = saving->doc.psdMerged = suffix == QLatin1String("psb") ? std::nullopt : std::optional(w.merged);
        if (to && !asCopy) to->markSaved(path, *saving);
        addRecent(path);
        statusBar()->showMessage(message, time);
        if (!open) return true;
        // copy, et non asCopy : ce qui suit va avec ce que la commande a demandé
        if (to && copy && isOwnFile(to, path)) to->noteOwnCopy(*saving); // la copie posée sur le fichier du document vient d'ici
        fileWritten(to, path);
        const auto after = [this, session = QPointer<Session>(to), path, copy = copy] { afterSave(session, path, copy); };
        if (late) afterSaves_.push_back(after);
        else after();
        return true;
    };
    if (late) {
        writeLate(s, path, cancellable, std::move(work), done);
        return true;
    }
    if (watched) {
        std::optional<bool> result;
        const QScopedValueRollback watching(watching_, true);
        writeLate(s, path, cancellable, std::move(work), [&](Session* to, const Written& w) { return *(result = done(to, w)); });
        watchSave(savingAll_ ? Watch::SaveAll : Watch::Step);
        if (result) return *result;
        stepSaveStopped_ = batchSaveStopped_ = true;
        if (failure) *failure = tr("Enregistrement annulé.");
        return false;
    }
    if (psd || ora) QApplication::setOverrideCursor(Qt::WaitCursor);
    const Written w = written(work);
    if (psd || ora) QApplication::restoreOverrideCursor();
    return done(s, w);
}

bool MainWindow::quickExportPng(CanvasWidget* canvas, QString path, bool layer)
{
    if (!canvas) return false;
    Session* s = canvas->session();
    // Calque › Exportation rapide : le calque actif seul, rogné, sous son nom, toujours en PNG (PhotoCraft)
    const std::vector<Session::LayerAsset> assets = layer ? s->selectedAssets() : std::vector<Session::LayerAsset>();
    if (layer && assets.empty()) {
        QMessageBox::warning(this, tr("Exportation impossible"), tr("Le calque n'a aucun pixel visible."));
        return false;
    }
    // Préférences › Exportation : format, qualité, métadonnées, espace colorimétrique, emplacement
    ExportEncoding e;
    e.dpi = s->doc().resolution;
    e.format = layer ? QStringLiteral("png") : prefs_.quickSuffix();
    e.layer = layer;
    e.profile = imageio::shownProfile(s->doc());
    if (!layer) {
        e.transparency = prefs_.quickTransparency;
        e.smaller = prefs_.quickSmaller;
        e.quality = prefs_.quickQuality;
        e.srgb = prefs_.quickSrgb; // et jamais de profil dans le fichier (PhotoCraft)
        if (prefs_.quickCopyright) e.metadata = copyrightAndContact(s->doc().info);
    }
    if (s->doc().color.format.mode == img::ColorMode::Indexed && !layer) {
        e.indexed = s->doc().color;
        e.origin = QPoint();
    }
    const QString format = e.format.toUpper();
    const QString base = layer ? assets.front().name
                         : s->path().isEmpty() ? QString(s->title()).replace(QRegularExpression(QStringLiteral("[/\\\\:*?\"<>|]")), QStringLiteral("_")) : QFileInfo(s->path()).completeBaseName();
    if (assets.size() > 1) {
        // Plusieurs calques : un fichier chacun, sous son nom, dans un dossier ; un fichier qui existe est gardé
        const bool asked = path.isEmpty();
        if (asked) path = QFileDialog::getExistingDirectory(this, tr("Choisir un dossier pour les fichiers exportés"), exportFolder(s->saveFolder(), s->path()));
        if (path.isEmpty()) return false;
        QSet<QString> reserved;
        for (const Session::LayerAsset& a : assets) reserved.insert(a.name.toCaseFolded());
        for (const Session::LayerAsset& a : assets) {
            QString name = a.name;
            for (int n = 1; QFileInfo(QDir(path).filePath(name + QStringLiteral(".png"))).exists() || (n > 1 && reserved.contains(name.toCaseFolded())); ++n)
                name = QStringLiteral("%1-%2").arg(a.name, QString::number(n));
            QSaveFile out(QDir(path).filePath(name + QStringLiteral(".png")));
            QString error;
            const QByteArray bytes = encodeExport(a.image, e, nullptr, &error);
            if (bytes.isEmpty() || !out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit()) {
                QMessageBox::warning(this, tr("Exportation impossible"), tr("« %1 » n'a pas pu être exporté :\n%2").arg(QFileInfo(out.fileName()).fileName(), bytes.isEmpty() ? error : out.errorString()));
                return false;
            }
            filebands::exported(out.fileName());
        }
        if (asked) {
            s->setSaveFolder(path);
            rememberExportFolder(path);
        }
        statusBar()->showMessage(tr("%n fichier(s) exporté(s).", nullptr, static_cast<int>(assets.size())), 6000);
        fireScriptEvent(QStringLiteral("export"));
        return true;
    }
    if (path.isEmpty() && !layer && !prefs_.quickAskLocation) {
        // Un dossier de ressources « nom-assets » à côté du document, comme Photoshop ; « Documents-assets » à côté du dossier
        // Documents pour un document jamais enregistré
        const QFileInfo near(s->path().isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) : s->path());
        const QDir dir(near.path());
        const QString assets = (s->path().isEmpty() ? near.fileName() : near.completeBaseName()) + QStringLiteral("-assets");
        if (dir.mkpath(assets)) path = dir.filePath(assets + QLatin1Char('/') + base + QLatin1Char('.') + e.format);
        if (const QString kept = documentio::keptOriginal(s, path); !kept.isEmpty()) {
            QMessageBox::warning(this, tr("Exportation impossible"), kept);
            return false;
        }
    }
    const bool asked = path.isEmpty();
    if (asked) {
        path = QFileDialog::getSaveFileName(this, tr("Exportation rapide au format %1").arg(format), startFile(exportFolder(s->saveFolder(), s->path()), base + QLatin1Char('.') + e.format),
                                            QStringLiteral("%1 (*.%2)").arg(format, e.format));
        if (path.isEmpty()) return false;
        if (const QString chosen = path; QFileInfo(path).suffix().isEmpty()) {
            path += QLatin1Char('.') + e.format;
            if (!mayReplace(this, chosen, path)) return false;
        }
    }
    // Le nom saisi peut changer le format de la commande rapide du document.
    if (!layer) {
        const QString suffix = QFileInfo(path).suffix().toLower();
        if (suffix.isEmpty()) path += QLatin1Char('.') + e.format;
        else if (suffix == QLatin1String("jpeg")) e.format = QStringLiteral("jpg");
        else if (suffix == QLatin1String("png") || suffix == QLatin1String("jpg") || suffix == QLatin1String("gif")
                 || suffix == QLatin1String("svg") || suffix == QLatin1String("webp") || suffix == QLatin1String("exr")) e.format = suffix;
        else {
            QMessageBox::warning(this, tr("Exportation impossible"),
                                 tr("Extension « %1 » non prise en charge pour l’exportation rapide. Choisissez PNG, JPEG, GIF, SVG, WebP ou OpenEXR.").arg(suffix));
            return false;
        }
        e.progressive = e.format == QLatin1String("jpg"); // à toutes les qualités (PhotoCraft #13825)
    }
    if (const QString kept = documentio::keptOriginal(nullptr, path); !kept.isEmpty()) {
        QMessageBox::warning(this, tr("Exportation impossible"), kept);
        return false;
    }
    QSaveFile out(path);
    QString error;
    QByteArray bytes;
    if (e.format == QLatin1String("exr")) {
        // La fusion linéaire conserve les hautes lumières et les valeurs négatives.
        bytes = imageio::write(s->doc(), e.format, {}, error);
    } else {
        const QImage image = layer ? assets.front().image : s->render();
        if (e.format == QLatin1String("webp")) {
            e.webpLossless = prefs_.quickWebpLossless;
            e.quality = prefs_.quickWebpQuality;
            e.embed = true;
        }
        e.progressive = e.format == QLatin1String("jpg");
        bytes = e.format == QLatin1String("svg") ? svgexport::quick(s->doc(), image, e, &error) : encodeExport(image, e, nullptr, &error);
    }
    if (bytes.isEmpty() || !out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit()) {
        QMessageBox::warning(this, tr("Exportation impossible"), tr("« %1 » n'a pas pu être exporté :\n%2").arg(QFileInfo(path).fileName(), bytes.isEmpty() ? error : out.errorString()));
        return false;
    }
    filebands::exported(path);
    if (asked) {
        s->setSaveFolder(QFileInfo(path).absolutePath());
        rememberExportFolder(s->saveFolder());
    }
    statusBar()->showMessage(tr("Exporté."), 6000);
    fireScriptEvent(QStringLiteral("export"));
    return true;
}

// L'étape du panneau Actions : le fichier, son format et ses réglages. named : le document a gardé son nom, l'étape ne garde
// alors que le dossier, et chaque document s'enregistre sous le sien (PhotoCraft)
static img::atn::Op saveStep(const QString& path, const imageio::WriteOptions& options, bool copy, bool named)
{
    const QFileInfo file(path);
    QString suffix = file.suffix().toLower();
    if (suffix == QLatin1String("jpeg")) suffix = QStringLiteral("jpg");
    if (suffix == QLatin1String("tiff")) suffix = QStringLiteral("tif");
    const bool jpeg = suffix == QLatin1String("jpg");
    // La qualité de Photoshop va de 0 à 12 : un cran juste quand il y en a un
    double quality = -1;
    if (jpeg) {
        quality = options.quality * 12 / 100.0;
        if (qRound(std::round(quality) * 100 / 12) == options.quality) quality = std::round(quality);
    }
    if (const QString answers = saveoptions::answers(options, jpeg); !answers.isEmpty()) suffix += QLatin1Char(';') + answers;
    return {.kind = img::atn::Op::Kind::Save, .v = {double(copy), double(named), quality}, .text = img::atn::joined((named ? file.absolutePath() : file.absoluteFilePath()).toStdString(), suffix.toStdString())};
}

// L'extension d'un nom proposé : celle du fichier telle qu'elle est écrite (« Foo.PNG ») tant que le format reste le sien
static QString typedSuffix(const QString& suffix, const QString& path)
{
    const QString own = QFileInfo(path).suffix();
    return own.toLower() == suffix ? own : suffix;
}

// Ce type de fichier, l'extension telle que tapée en tête : la boîte de Qt réécrit le nom proposé avec la première du type choisi
static QString typedFilter(QString filter, const QString& typed)
{
    const QString first = QStringLiteral("*.") + typed;
    const qsizetype at = filter.indexOf(QStringLiteral("*."));
    const QString now = filter.mid(at).section(QRegularExpression(QStringLiteral("[ )]")), 0, 0);
    if (at < 0 || now == first || !filter.contains(first, Qt::CaseInsensitive)) return filter;
    return filter.insert(at, first + QLatin1Char(' '));
}

// Préférences › Extension de fichier : en minuscules, l'extension tapée le devient ; en majuscules, elle reste comme elle est
// tapée et seul le nom proposé change (PhotoCraft #1941, #25909). Un fichier qui existe garde son nom : l'écrire à côté en
// ferait un second
static QString withExtensionCase(const QString& path, bool lower)
{
    const qsizetype n = QFileInfo(path).suffix().size();
    return lower && !QFileInfo::exists(path) ? path.chopped(n) + path.last(n).toLower() : path;
}

// Fichier › Enregistrer une copie : nom proposé « nom copie », comme dans Photoshop, ou le sien s'il n'a jamais été enregistré (PhotoCraft #14169) ; le document garde son fichier
bool MainWindow::saveACopy(CanvasWidget* canvas)
{
    if (!canvas) return false;
    Session* s = canvas->session();
    const QString dir = !startFolder(s->saveFolder()).isEmpty() ? s->saveFolder()
                        : s->path().isEmpty() ? QSettings().value(QStringLiteral("files/lastDir")).toString() : QFileInfo(s->path()).path();
    const QString base = s->path().isEmpty() ? s->title() : QFileInfo(s->path()).completeBaseName();
    const QString own = QFileInfo(s->path()).suffix().toLower();
    const bool readOnlyAvif = own == QLatin1String("avif") && !img::canEncodeAvif();
    const QString suffix = s->path().isEmpty() || readOnlyAvif || (s->doc().layerCount() > 1 && !psdfiles::isSuffix(own)) ? QString::fromLatin1(kNativeSuffix) : own;
    // Les types de Personnaliser les formats de fichier de la boîte Enregistrer ; un format désactivé devient psd
    QString filter, wanted = suffix;
    // et, d'eux, ceux qui prennent le mode et la profondeur du document (PhotoCraft #14170)
    QStringList filters = saveformats::dialogFilters(wanted, &filter, nullptr, &s->doc().color.format);
    const QString typed = prefs_.lowercaseExtension ? typedSuffix(wanted, s->path()) : wanted.toUpper();
    filters.replaceInStrings(filter, typedFilter(filter, typed));
    filter = typedFilter(filter, typed);
    const QString offered = filter;
    const QString start = startFile(dir, (prefs_.doNotAppendCopy || s->path().isEmpty() ? base : tr("%1 copie").arg(base)) + QLatin1Char('.') + typed);
    QString path = QFileDialog::getSaveFileName(this, tr("Enregistrer une copie"), start, filters.join(QStringLiteral(";;")), &filter);
    if (path.isEmpty()) return false;
    const QString chosen = path;
    path = saveformats::withPickedType(path, typed, offered, filter);
    path = withExtensionCase(path, prefs_.lowercaseExtension);
    if (path != chosen && !mayReplace(this, chosen, path)) return false;
    if (!saveformats::copyTakes(s->doc().color.format, QFileInfo(path).suffix().toLower())) { // une extension tapée à la main
        QMessageBox::warning(this, tr("Enregistrer une copie"), tr("Choisissez un type de fichier qui prend le mode colorimétrique et la profondeur de ce document."));
        return false;
    }
    s->setSaveFolder(QFileInfo(path).absolutePath());
    if (refuseMockupExport(s, path)) return false;
    imageio::WriteOptions options; // Options du format avant l'écriture (PhotoCraft save_a_copy)
    if (!askSaveOptions(s, path, options)) return false;
    if (!saveoptions::askCopy(this, s->doc(), QFileInfo(path).suffix(), options)) return false;
    const bool replaces = isOwnFile(s, path);
    if (!writeFile(canvas, path, true, nullptr, &options)) return false;
    savedStep_ = saveStep(path, options, true, false);
    savedStep_->v[4] = (options.copyLayers ? 0 : 1) + (options.copyAlpha ? 0 : 2);
    savedStep_->v[3] = replaces; // la boîte a demandé : la lecture peut le remplacer aussi (PhotoCraft)
    return true;
}

void MainWindow::runSave(const std::function<bool()>& save)
{
    savedStep_.reset();
    wrote_ = false;
    bool done = false;
    {
        const QScopedValueRollback late(lateSaves_, currentSession() && currentSession()->allowsLate());
        done = save() || wrote_;
    }
    if (savedStep_) recorder::instead({*savedStep_});
    else if (!done) actionsPanel_->dropCommand(); // rien d'écrit : rien à refaire
    savedStep_.reset();
}

// Un fichier aplati qui perd les calques n'est qu'une copie. Le document modifiable reste à enregistrer.
bool mainwindow::savesCopy(const Session* s, const QString& path, const imageio::WriteOptions& options)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == QLatin1String(kNativeSuffix)) return false;
    if (img::hasMockups(s->doc()) || !layeredLosses(s, path).isEmpty()) return true;
    if (psdfiles::isSuffix(suffix) || orafile::isSuffix(suffix)) return false;
    if ((suffix == QLatin1String("tif") || suffix == QLatin1String("tiff")) && imageio::tiffCanKeepLayers(s->doc()))
        return !options.tiffLayers;
    const QString own = QFileInfo(s->path()).suffix().toLower();
    if (own == QLatin1String(kNativeSuffix) || psdfiles::isSuffix(own) || orafile::isSuffix(own) || s->doc().layerCount() != 1) return true;
    const auto& l = s->doc().layer(0);
    return !l.hasPixels() || l.text || l.smart || l.video || !l.visible || l.opacity != 255 || l.fillOpacity != 255 || l.mask || l.vmask ||
           (l.style && !l.style->items.empty()) || l.blend != img::BlendMode::Normal || !l.advanced.isDefault() || l.clipped;
}

// Rien n'écrit d'EPS ni de photo RAW : Enregistrer demande un autre fichier au lieu de remplacer l'original, quelle que soit son
// extension (PhotoCraft source_read_only). Le contenu du fichier répond : une récupération ou un autre onglet n'y changent rien
QString mainwindow::keptOriginal(const Session* s, const QString& path)
{
    if ((isOwnFile(s, path) && s->rawOriginal()) || rawio::isRawFile(path))
        return MainWindow::tr("« %1 » est une photo RAW, qu'Imagine ne remplace pas. Enregistrez dans un autre fichier.").arg(QFileInfo(path).fileName());
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const QByteArray head = file.peek(16);
    if (!img::isPostScript(reinterpret_cast<const uint8_t*>(head.constData()), static_cast<size_t>(head.size()))) return {};
    return MainWindow::tr("« %1 » est un fichier PostScript, qu'Imagine n'écrit pas. Enregistrez dans un autre fichier.").arg(QFileInfo(path).fileName());
}

bool MainWindow::save(CanvasWidget* canvas, QString* failure)
{
    if (!canvas) return false;
    canvas->session()->finishLate();
    const QPointer<CanvasWidget> alive(canvas);
    waitForSave();
    if (!alive) return false;
    // Le contenu d'un objet dynamique (Modifier le contenu) : enregistrer met à jour l'objet
    // et, s'il a aussi son propre fichier, celui-ci ensuite (PhotoCraft #27790)
    if (Session* s = canvas->session(); s->smartContentsId() != 0 && (s->path().isEmpty() || (s->smartParent() && s->isModified()))) {
        const bool done = commitSmartContents(canvas, failure);
        if (!done || s->path().isEmpty() || !s->isModified()) return done;
    }
    const QString path = canvas->session()->path();
    const QString suffix = QFileInfo(path).suffix().toLower();
    const QString kept = path.isEmpty() ? QString() : keptOriginal(canvas->session(), path);
    if (!kept.isEmpty() && actionsPanel_->playing()) { // une action ou un lot : ni remplacer, ni attendre une réponse
        actionsPanel_->setStepRefusal(kept);
        if (failure) *failure = kept;
        return false;
    }
    if (path.isEmpty() || !kept.isEmpty() || (suffix != QLatin1String(kNativeSuffix) && !psdfiles::isSuffix(suffix) && !orafile::isSuffix(suffix) && !imageio::writableSuffixes().contains(suffix)))
        return saveAs(canvas, failure, true);
    if (refuseMockupExport(canvas->session(), path, failure)) return false;
    if (const QStringList lost = layeredLosses(canvas->session(), path); !lost.isEmpty()) {
        // Son propre fichier ne garderait pas tout : dire ce qui s'y perdrait, puis demander où enregistrer
        statusBar()->showMessage(tr("« %1 » ne peut pas tout garder de ce document : %2. "
                                    "Choisissez un format qui les garde, comme Imagine (.imagine), ou enregistrez une copie.")
                                     .arg(QFileInfo(path).fileName(), lost.join(QStringLiteral(", "))),
                                 10000);
        return saveAs(canvas, failure, true);
    }
    // Une autre application a modifié le fichier depuis : demander d'abord, sauf pendant une action (PhotoCraft disk_change_prompt)
    // Ce qui y change ensuite, même pendant une boîte d'options, se voit au moment de le remplacer (writeSessionFile)
    std::optional<std::pair<qint64, QDateTime>> agreed;
    if (!actionsPanel_->playing()) agreed = canvas->session()->fileStamp();
    if (canvas->session()->changedOnDisk() && !actionsPanel_->playing()) {
        const QPointer<CanvasWidget> asked(canvas);
        agreed = Session::fileStampOf(path);
        if (!askReplaceChanged(path, true) || !asked) return false;
    }
    const QScopedValueRollback accepted(agreed_, agreed);
    // Le fichier du document lui-même demande aussi ses options (PhotoCraft save_flat_in_place, #2223, #3531)
    imageio::WriteOptions options;
    if (!askSaveOptions(canvas->session(), path, options)) return false;
    options.inPlace = true;
    const QPointer<Session> session = canvas->session();
    const bool copy = savesCopy(session, path, options);
    return writeFile(canvas, path, copy, failure, &options) && !copy && session && !session->isModified();
}

bool MainWindow::askReplaceChanged(const QString& path, bool own)
{
    const QString name = QFileInfo(path).fileName();
    QMessageBox box(QMessageBox::Warning, tr("Fichier modifié"),
                    own ? tr("« %1 » a été modifié par une autre application depuis que ce document l'a ouvert ou enregistré.").arg(name)
                        : tr("« %1 » a été modifié par une autre application pendant l'enregistrement.").arg(name),
                    QMessageBox::Cancel, this);
    box.setObjectName(QStringLiteral("changedOnDisk"));
    box.setTextFormat(Qt::PlainText);
    box.setInformativeText(tr("Remplacez-le par ce document, ou annulez et choisissez Enregistrer sous pour garder les deux."));
    QPushButton* replace = box.addButton(tr("Remplacer"), QMessageBox::DestructiveRole);
    box.setDefaultButton(replace); // la réponse d'Entrée, comme dans PhotoCraft
    box.exec();
    return box.clickedButton() == replace;
}

bool MainWindow::saveAs(CanvasWidget* canvas, QString* failure, bool fromSave)
{
    if (!canvas) return false;
    Session* s = canvas->session();
    s->finishLate();
    // Format proposé : celui du fichier s'il garde tout le document, sinon le format à calques d'Imagine
    QString start = s->path();
    if (start.isEmpty()) start = startFile(QSettings().value(QStringLiteral("files/lastDir")).toString(), s->title());
    const QFileInfo info(start);
    QString suffix = info.suffix().toLower();
    const bool layeredTiff = (suffix == QLatin1String("tif") || suffix == QLatin1String("tiff")) && imageio::tiffCanKeepLayers(s->doc());
    if (s->path().isEmpty() || img::rawSuffix(suffix.toStdString()) || s->rawOriginal() || rawio::isRawFile(s->path()) || suffix == QLatin1String("eps") || suffix == QLatin1String("ai") ||
        suffix == QLatin1String("heic") || suffix == QLatin1String("heif") || (suffix == QLatin1String("avif") && !img::canEncodeAvif()) ||
        (s->doc().layerCount() > 1 && !psdfiles::isSuffix(suffix) && !orafile::isSuffix(suffix) && !layeredTiff))
        suffix = QLatin1String(kNativeSuffix);
    if (img::hasMockups(s->doc())) suffix = QLatin1String(kNativeSuffix); // le seul format qui garde une maquette (PhotoCraft)
    if (!layeredLosses(s, QStringLiteral("x.") + suffix).isEmpty()) suffix = QLatin1String(kNativeSuffix);
    // Les types de Personnaliser les formats de fichier de la boîte Enregistrer ; un format désactivé devient psd
    QString filter;
    // Enregistrer sous n'offre que les types qui gardent tout le document ; Enregistrer qui doit demander un nom les garde tous
    // (PhotoCraft #26060)
    QStringList filters = saveformats::dialogFilters(suffix, &filter, fromSave ? nullptr : &s->doc());
    const QString typed = s->path().isEmpty() && !prefs_.lowercaseExtension ? suffix.toUpper() : typedSuffix(suffix, start);
    filters.replaceInStrings(filter, typedFilter(filter, typed));
    filter = typedFilter(filter, typed);
    const QString offered = filter;
    if (s->path().isEmpty()) start += QLatin1Char('.') + typed;
    else start = startFile(info.path(), info.completeBaseName() + QLatin1Char('.') + typed);

    QString path = QFileDialog::getSaveFileName(this, tr("Enregistrer sous"), start, filters.join(QStringLiteral(";;")), &filter);
    if (path.isEmpty()) {
        saveAsCancelled_ = true;
        return false;
    }
    const QString chosen = path;
    path = saveformats::withPickedType(path, typed, offered, filter);
    path = withExtensionCase(path, prefs_.lowercaseExtension);
    if (path != chosen && !mayReplace(this, chosen, path)) {
        saveAsCancelled_ = true;
        return false;
    }
    QSettings().setValue(QStringLiteral("files/lastDir"), QFileInfo(path).absolutePath());
    s->setSaveFolder(QFileInfo(path).absolutePath());
    if (refuseMockupExport(s, path, failure)) return false;
    imageio::WriteOptions options; // Options JPEG, TIFF, Targa ou DDS d'abord (PhotoCraft save_to)
    if (!askSaveOptions(s, path, options)) return false;
    const QPointer<Session> session = s;
    const bool copy = savesCopy(s, path, options), named = QFileInfo(path).completeBaseName() == QFileInfo(s->title()).completeBaseName();
    if (!writeFile(canvas, path, copy, failure, &options)) return false;
    savedStep_ = saveStep(path, options, false, named);
    return !copy && session && !session->isModified();
}

// Enregistrer n'a rien à écrire (PhotoCraft #29977, #26071) : un document neuf auquel rien n'a changé, ou inchangé depuis son
// ouverture ou son enregistrement. Un fichier modifié ou supprimé par une autre application se réenregistre, comme le contenu
// d'un objet dynamique, qui n'a pas de fichier. Une transformation, une saisie ou un recadrage ouverts comptent comme un changement.
bool MainWindow::nothingToSave() const
{
    const CanvasWidget* c = currentCanvas();
    if (!c) return true;
    const Session* s = c->session();
    if (s->isModified() || s->healing() || s->isLate() || c->isTransforming() || c->isEditingText() || c->cropPending()) return false;
    if (s->path().isEmpty()) return s->smartContentsId() == 0;
    return !s->fileStamp() || Session::fileStampOf(s->path()) == s->fileStamp();
}

void MainWindow::updateSaveAll()
{
    commands_[QStringLiteral("file.save")]->setEnabled(!nothingToSave());
    bool dirty = false;
    for (int i = 0; !savingAll_ && !dirty && i < area_->count(); ++i)
        if (auto* canvas = canvasAt(i)) dirty = canvas->session()->isModified();
    commands_[QStringLiteral("file.saveAll")]->setEnabled(dirty);
}

// Une seule écriture par document, même avec plusieurs vues. Les événements de script peuvent modifier
// ou fermer des documents entre deux enregistrements, d'où les pointeurs surveillés et le bilan final.
void MainWindow::saveAll()
{
    if (savingAll_ || !idleSession()) return;
    savingAll_ = true;
    saveAllStopped_ = false;
    saveAllAt_ = 0;
    updateSaveAll();
    std::optional<DocumentArea::Visit> visit(std::in_place, area_);
    const auto modified = [this] {
        QList<QPointer<Session>> documents;
        for (int i = 0; i < area_->count(); ++i) {
            auto* canvas = canvasAt(i);
            if (canvas && canvas->session()->isModified() && !documents.contains(canvas->session())) documents.append(canvas->session());
        }
        return documents;
    };
    QList<QPointer<Session>> written;
    QHash<Session*, QString> errors;
    const auto documents = modified();
    saveAllCount_ = static_cast<int>(documents.size());
    for (const auto& doc : documents) {
        if (saveAllStopped_) break;
        ++saveAllAt_;
        if (!doc || !doc->isModified()) continue;
        for (int i = 0; i < area_->count(); ++i) {
            auto* canvas = canvasAt(i);
            if (!canvas || canvas->session() != doc) continue;
            tabs_->setCurrentIndex(i);
            QString reason;
            if (save(canvas, &reason)) written.append(doc);
            else if (doc && !reason.isEmpty()) errors.insert(doc, reason);
            break;
        }
    }
    visit.reset(); // retour au document de départ
    const auto remaining = modified();
    int saved = 0;
    for (const auto& doc : written)
        if (!doc || !remaining.contains(doc)) ++saved;
    QString report = remaining.isEmpty() ? tr("Documents enregistrés : %1").arg(saved)
                                         : tr("Documents enregistrés : %1. Non enregistrés : %2").arg(saved).arg(remaining.size());
    if (actionsPanel_->recording()) report += tr(". « Tout enregistrer » ne figure pas dans l'action en cours.");
    statusBar()->showMessage(report, 10000);
    if (!remaining.isEmpty() && (!saveAllStopped_ || !errors.isEmpty())) { // après Annuler, le bilan de la barre d'état suffit
        QStringList lines;
        constexpr int kShown = 20; // plus de lignes sortiraient de l'écran
        for (const auto& doc : remaining) {
            if (lines.size() == kShown && remaining.size() > kShown + 1) {
                lines << tr("… et %n autre(s)", nullptr, static_cast<int>(remaining.size()) - kShown);
                break;
            }
            const QString reason = errors.value(doc);
            lines << (reason.isEmpty() ? doc->title() : tr("%1 : %2").arg(doc->title(), reason));
        }
        QMessageBox box(QMessageBox::Warning, tr("Certains documents n'ont pas été enregistrés"), {}, QMessageBox::Ok, this);
        box.setTextFormat(Qt::PlainText);
        box.setText(lines.join(QLatin1Char('\n')));
        box.exec();
    }
    savingAll_ = false;
    updateSaveAll();
}

bool MainWindow::closeDocumentView(CanvasWidget* canvas)
{
    const int i = area_->indexOf(canvas);
    return i < 0 || closeTab(i);
}

bool MainWindow::closeTab(int index, bool several, CloseAnswers* answers)
{
    auto* canvas = canvasAt(index);
    if (!canvas) return true;
    if (canvas == compareCanvas_) endCompare(); // avant la question, même si la réponse est Annuler ; un autre document la laisse (PhotoCraft #28255)
    canvas->session()->finishLate();
    const bool pencilNormal = !several && pencilClosesWith(canvas);
    if (canvas == currentCanvas() && !settlePerspectiveCrop(tr("Recadrer l'image avant de fermer ?"))) return false;
    if (!canvas->commitTransform()) return false;
    canvas->commitText();
    if (savingLate(canvas->session())) { // le fermer attend son fichier ; un script d'enregistrement a pu le faire lui-même
        const QPointer<CanvasWidget> open(canvas);
        watchSave();
        if (!open || (index = area_->indexOf(canvas)) < 0) return true;
    }
    // Une autre vue du même document reste ouverte : fermer celle-ci ne perd rien
    for (int i = 0; i < area_->count(); ++i)
        if (CanvasWidget* twin = canvasAt(i); twin && twin != canvas && twin->session() == canvas->session()) {
            if (canvas->session()->parent() == canvas) canvas->session()->setParent(twin);
            Session* session = canvas->session();
            area_->removeDocument(index);
            for (CanvasWidget* view : viewsOf(session)) updateTabTitle(view); // numéros refaits ; aucun s'il n'en reste qu'une
            updateActions();
            return true;
        }
    if (canvas->session()->isModified()) {
        // Un onglet d'arrière-plan se montre avant la question, sauf s'il se voit déjà (fenêtre flottante, mosaïque) ou si l'actif
        // a une modification inachevée, que changer d'onglet terminerait (PhotoCraft #27772)
        const QPointer<CanvasWidget> before = currentCanvas();
        const bool open = before && before->hasUnfinishedEdit();
        const bool shown = before != canvas && (several || (!area_->isFloating(canvas) && area_->frameCount() == 0 && !open));
        if (shown) tabs_->setCurrentIndex(index);
        // Un enregistrement qui n'aboutit pas ramène la question ; Annuler dans Enregistrer sous finit la fermeture d'un seul
        // document, mais Tout fermer, Fermer les autres et Quitter redemandent (PhotoCraft save_as_cancelled, #29996)
        const QPointer<CanvasWidget> closing(canvas);
        auto answer = QMessageBox::Save;
        for (bool saved = false; answer == QMessageBox::Save && !saved;) {
            Session* s = canvas->session();
            // « Appliquer à tous » répond pour les documents en question à l'ouverture ; celui dont l'enregistrement échoue est
            // redemandé, et ceux d'après aussi (PhotoCraft #8983)
            if (answers && answers->all && answers->has(s)) {
                answer = *answers->all;
            } else {
                QMessageBox box(QMessageBox::Question, tr("Fermer le document"), tr("Enregistrer les modifications de « %1 » ?").arg(s->title()),
                                QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
                box.setDefaultButton(QMessageBox::Save);
                // Ctrl+D répond « Ne pas enregistrer » (PhotoCraft #533) ; Alt et la lettre soulignée d'un bouton aussi
                connect(new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_D), &box), &QShortcut::activated, box.button(QMessageBox::Discard), &QAbstractButton::click);
                QCheckBox* all = nullptr;
                if (answers && (answers->several || std::ranges::count_if(answers->asked, [this](const QPointer<Session>& o) { return o && o->isModified() && !viewsOf(o).empty(); }) > 1)) {
                    all = new QCheckBox(tr("Appliquer à tous"));
                    all->setObjectName(QStringLiteral("closeApplyToAll"));
                    box.setCheckBox(all);
                }
                answer = static_cast<QMessageBox::StandardButton>(box.exec());
                if (answer == QMessageBox::Cancel) return false;
                if (answers) answers->all = all && all->isChecked() ? std::optional(answer) : std::nullopt;
            }
            if (answer != QMessageBox::Save) break;
            saveAsCancelled_ = false;
            {
                const QScopedValueRollback late(lateSaves_, true); // fermer en attend la fin de toute façon
                saved = save(canvas);
            }
            if (closing && savingLate(canvas->session())) {
                watchSave();
                saved = closing && !canvas->session()->isModified();
            }
            if (!closing) return true; // un script l'a fermé pendant l'enregistrement
            if (!saved && saveAsCancelled_ && !several) return false;
            if (!saved && answers) answers->all.reset();
        }
        index = area_->indexOf(canvas);
        // Ne pas enregistrer rend l'onglet d'avant
        if (answer == QMessageBox::Discard && shown && !several && before)
            if (const int at = area_->indexOf(before); at >= 0) tabs_->setCurrentIndex(at);
    }
    removeDocument(index);
    if (pencilNormal) {
        setPencilNormal();
        optionsBar_->refresh();
    }
    logHistory(tr("Fermer"), true);
    fireScriptEvent(QStringLiteral("closeDocument"));
    return true;
}

bool MainWindow::openExrParts(const QString& given)
{
    QString path = given.isEmpty() ? openExrPartsPath_ : given;
    if (path.isEmpty())
        path = QFileDialog::getOpenFileName(this, tr("Ouvrir les parties EXR"), lastFolder(), tr("OpenEXR (*.exr);;Tous les fichiers (*)"));
    if (path.isEmpty()) return false;
    const auto refuse = [&](const QString& why) {
        QMessageBox::warning(this, tr("Ouverture impossible"), tr("« %1 » n'a pas pu être ouvert :\n%2").arg(QFileInfo(path).fileName(), why));
        return false;
    };
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return refuse(file.errorString());
    const QByteArray raw = file.readAll();
    const std::vector<uint8_t> bytes(raw.begin(), raw.end());
    std::string error;
    std::vector<img::ExrEntry> entries;
    if (!img::exrEntries(bytes, entries, error)) return refuse(QString::fromStdString(error));

    // La boîte de PhotoCraft : le fichier, la vue, le precomp, puis une case par partie (la première en couleurs cochée)
    // et par groupe de couches
    QDialog dlg(this);
    dlg.setObjectName(QStringLiteral("openExrPartsDialog"));
    dlg.setWindowTitle(tr("Ouvrir les parties EXR"));
    auto* form = new QFormLayout(&dlg);
    form->addRow(tr("Fichier :"), new QLabel(QFileInfo(path).fileName()));
    auto* view = new QComboBox;
    view->setObjectName(QStringLiteral("exrView"));
    view->addItem(tr("Les deux"), QStringLiteral("both"));
    view->addItem(tr("Gauche"), QStringLiteral("left"));
    view->addItem(tr("Droite"), QStringLiteral("right"));
    form->addRow(tr("Vue :"), view);
    auto* precomp = new QCheckBox(tr("Ajouter le precomp de la passe beauty d'après les AOV"));
    precomp->setObjectName(QStringLiteral("exrPrecomp"));
    form->addRow(precomp);
    std::vector<std::pair<QCheckBox*, const img::ExrEntry*>> boxes;
    bool any = false;
    for (const img::ExrEntry& e : entries) {
        const QString name = QString::fromStdString(e.name);
        QString label;
        bool on = false;
        if (e.kind == img::ExrEntry::Kind::Part) {
            on = !any && e.channels >= 3;
            any |= on;
            label = tr("%1 (%2 × %3, %4 c.)").arg(name, QString::number(e.width), QString::number(e.height), QString::number(e.channels));
            if (!e.view.empty()) label += QStringLiteral(" · ") + QString::fromStdString(e.view);
        } else {
            label = tr("%1 (%2 c.)").arg(name, QString::number(e.channels));
        }
        auto* box = new QCheckBox(label);
        box->setObjectName((e.kind == img::ExrEntry::Kind::Part ? QStringLiteral("part/") : QStringLiteral("group/")) + name);
        box->setChecked(on);
        form->addRow(box);
        boxes.emplace_back(box, &e);
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(buttons);
    if (dlg.exec() != QDialog::Accepted) return false;

    img::ExrSelection sel;
    sel.view = view->currentData().toString().toStdString();
    sel.precomp = precomp->isChecked();
    for (const auto& [box, e] : boxes)
        if (box->isChecked()) (e->kind == img::ExrEntry::Kind::Part ? sel.parts : sel.groups).push_back(e->name);
    std::vector<img::NamedFlat> layers;
    std::vector<std::string> warnings;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = img::importExrParts(bytes, sel, layers, warnings, error);
    QApplication::restoreOverrideCursor();
    if (!ok) return refuse(QString::fromStdString(error));
    img::Document doc = img::documentFromLayers(layers);
    // Lumière linéaire de la scène, comme Fichier › Ouvrir
    const auto declared = std::ranges::find_if(layers, [](const img::NamedFlat& l) { return l.image.ownPrimaries; });
    doc.color.setProfile(declared != layers.end() ? img::IccProfile::parse(declared->image.icc) : imageio::exrProfile());
    auto* session = new Session(std::move(doc), tr("Ouvrir les parties EXR"));
    // Le fichier a des parties que le choix a pu laisser : Enregistrer ne l'écrase pas (PhotoCraft)
    if (entries.size() > 1) session->setUntitledName(QFileInfo(path).completeBaseName());
    else session->markSaved(path);
    layersPanel_->collapseEffects(session->doc());
    addCanvas(session);
    QSettings().setValue(QStringLiteral("files/lastDir"), QFileInfo(path).absolutePath());
    addRecent(path);
    if (!warnings.empty()) {
        QStringList notes;
        for (const std::string& w : warnings) notes << QString::fromStdString(w);
        statusBar()->showMessage(notes.join(QLatin1Char(' ')), 10000);
    }
    return true;
}

bool MainWindow::importNotes(const QString& given)
{
    Session* s = currentSession();
    if (!s) return false;
    QString path = given;
    if (path.isEmpty())
        path = QFileDialog::getOpenFileName(this, tr("Importer des annotations"), lastFolder(),
                                            tr("Annotations (*.pdf *.psd *.psb *.%1);;Tous les fichiers (*)").arg(QLatin1String(kNativeSuffix)));
    if (path.isEmpty()) return false;
    // Une source illisible ou sans annotation : l'alerte de Photoshop
    img::Document source;
    QString failure;
    double height = 0;
    // Un PDF : les annotations de texte de sa première page (PhotoCraft #11796)
    QByteArray pdf;
    if (QFile file(path); file.open(QIODevice::ReadOnly) && file.peek(1024).contains("%PDF-")) pdf = file.readAll();
    const bool read = !pdf.isEmpty() ? img::readPdfNotes(reinterpret_cast<const uint8_t*>(pdf.constData()), static_cast<size_t>(pdf.size()), source.notes, height)
                                     : readDocument(path, source, {}, &failure);
    if (pdf.isEmpty()) height = source.height();
    if (!read && pdf.isEmpty() && readStopped_) return false;
    if (!read || source.notes.empty()) {
        QMessageBox::information(this, tr("Importer des annotations"), tr("Aucune annotation n'a été importée."));
        return false;
    }
    bool outside = false;
    std::vector<img::Note> notes = std::move(source.notes);
    if (!img::placeNotes(notes, s->doc().width(), s->doc().height(), height, outside)) {
        QMessageBox::information(this, tr("Importer des annotations"), tr("Aucune annotation n'a été importée."));
        return false;
    }
    s->importNotes(std::move(notes));
    // Les annotations importées se voient sur la zone de travail
    if (QAction* show = command(QStringLiteral("view.show.notes")); show && !show->isChecked()) show->setChecked(true);
    if (outside) QMessageBox::information(this, tr("Importer des annotations"), tr("Certaines annotations sont placées hors de la zone de travail."));
    return true;
}

bool MainWindow::closeAll(bool fromTab) { return closeViews(nullptr, fromTab); }

Session* MainWindow::layerDropTarget(QPoint pos) const
{
    CanvasWidget* active = currentCanvas();
    const LayerDrop to = active ? layerDropAt(pos) : LayerDrop{};
    return to && to.view->session() != active->session() ? to.view->session() : nullptr;
}

QWidget* MainWindow::widgetUnder(QPoint pos) const
{
    QWidget* apart = area_->floatingAt(mapToGlobal(pos));
    return apart ? apart : childAt(pos);
}

MainWindow::LayerDrop MainWindow::layerDropAt(QPoint pos) const
{
    using Place = LayerDrop::Place;
    const QPoint global = mapToGlobal(pos);
    for (QWidget* w = widgetUnder(pos); w; w = w->parentWidget()) {
        if (auto* c = qobject_cast<CanvasWidget*>(w)) return {Place::Image, c, c->toDoc(c->unrotate(QPointF(c->mapFromGlobal(global))))};
        if (auto* bar = qobject_cast<QTabBar*>(w))
            if (auto* c = static_cast<CanvasWidget*>(area_->viewOfTab(bar, bar->tabAt(bar->mapFromGlobal(global))))) return {Place::Tab, c, {}};
        for (int k = 0; k < tabs_->count(); ++k)
            if (auto* c = canvasAt(k); c && area_->floatingFrame(c) == w && c->isVisible()) return {Place::Frame, c, {}};
    }
    return {};
}

bool MainWindow::dropLayersInto(const LayerDrop& to, const img::Document& from, std::optional<QPointF> grab, bool shift)
{
    Session* s = to.view->session();
    if (!s || to.view->isStroking()) return false;
    to.view->commitTransform();
    if (to.view->isTransforming()) return false;
    to.view->commitText();
    using Kind = Session::LayerLanding::Kind;
    Session::LayerLanding landing{Kind::Center, {}};
    if (to.place == LayerDrop::Place::Image && !shift) landing = grab ? Session::LayerLanding{Kind::Offset, to.at - *grab} : Session::LayerLanding{Kind::At, to.at};
    else if (to.place != LayerDrop::Place::Frame && from.bounds() == s->doc().bounds()) landing.kind = Kind::Keep;
    QString why;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool done = s->receiveLayers(from, {}, std::nullopt, &why, landing);
    QApplication::restoreOverrideCursor();
    if (!done) {
        if (!why.isEmpty()) statusBar()->showMessage(why, 8000);
        return false;
    }
    tabs_->setCurrentIndex(area_->indexOf(to.view));
    return true;
}

bool MainWindow::layerDragOut(CanvasWidget* from, QPoint global, bool released, Qt::KeyboardModifiers mods)
{
    const LayerDrop to = layerDropAt(mapFromGlobal(global));
    // Au-dessus d'une autre vue, le geste reste ici jusqu'au relâchement ; un onglet montre aussitôt son document
    if (!to || to.view->session() == from->session() || (!released && to.place != LayerDrop::Place::Tab)) return false;
    const auto drag = from->layerDrag();
    if (!drag) return false;
    // Une pièce part seule, avec les couleurs de son document
    std::optional<img::Layer> piece = drag->pixels ? from->session()->liftedLayer() : std::nullopt;
    if (drag->pixels && !piece) return false;
    from->abandonLayerDrag();

    // Les calques glissés, jusqu'au relâchement : la vue de départ peut se cacher derrière l'onglet survolé, la fenêtre garde la souris
    struct Transfer : QObject {
        MainWindow* window;
        QPointer<CanvasWidget> from;
        CanvasWidget::LayerDrag drag;
        std::optional<img::Layer> piece;
        QPointer<QLabel> ghost;
        bool over = false;

        void drop(QPoint global, Qt::KeyboardModifiers mods)
        {
            const LayerDrop to = window->layerDropAt(window->mapFromGlobal(global));
            if (!to || !from) return;
            const img::Document& doc = from->session()->doc();
            // L'arrière-plan n'est copié que tant qu'il est encore le seul calque de son document (PhotoCraft #27054)
            if (drag.background && (doc.layerCount() != 1 || !doc.layer(0).background || doc.layer(0).uid != drag.background)) return;
            if (to.view->session() == from->session()) {
                if (!drag.background) {
                    // Un seul calque, revenu sur un cadre de son document, en devient l'image (PhotoCraft layer_transfer.rs)
                    window->tabs_->setCurrentIndex(window->area_->indexOf(to.view));
                    const std::vector<int> blocks = doc.selectedBlocks();
                    const int frame = to.place == LayerDrop::Place::Image ? img::frameAt(doc, to.at.x(), to.at.y()) : -1;
                    if (piece || frame < 0 || blocks.size() != 1) return;
                    QString why;
                    const recorder::Op content = recorder::layer(doc, blocks[0]);
                    const recorder::Op fill{.kind = recorder::Kind::FillFrame, .v = {double(recorder::ordinal(doc, frame))}, .text = doc.layer(frame).name};
                    if (to.view->session()->fillFrame(doc.layer(frame).uid, doc.layer(blocks[0]).uid, false, &why)) recorder::add({content, fill});
                    else if (!why.isEmpty()) window->statusBar()->showMessage(why, 8000);
                    return;
                }
                window->tabs_->setCurrentIndex(window->area_->indexOf(from));
                if (drag.offers) emit from->convertBackgroundRequested();
                else emit from->message(CanvasWidget::tr("Impossible de déplacer le calque : sa position est verrouillée."));
                return;
            }
            const bool shift = mods & Qt::ShiftModifier;
            if (!piece) {
                window->dropLayersInto(to, doc, drag.grab, shift);
                return;
            }
            img::Document alone(doc.width(), doc.height());
            alone.color = doc.color;
            piece->selected = true;
            alone.restore({*piece}, 0);
            window->dropLayersInto(to, alone, drag.grab, shift);
        }
        void follow(QPoint global)
        {
            const QPoint at = window->mapFromGlobal(global);
            const LayerDrop to = window->layerDropAt(at);
            if (to && to.place == LayerDrop::Place::Tab && to.view != window->currentCanvas()) window->tabs_->setCurrentIndex(window->area_->indexOf(to.view));
            QApplication::changeOverrideCursor(to && from && to.view->session() != from->session() ? Qt::DragCopyCursor : Qt::ArrowCursor);
            if (!ghost) return;
            ghost->move(at + QPoint(12, 6));
            ghost->show();
            ghost->raise();
        }
        void end()
        {
            if (std::exchange(over, true)) return;
            qApp->removeEventFilter(this);
            window->releaseMouse();
            QApplication::restoreOverrideCursor();
            delete ghost;
            deleteLater();
        }
        bool eventFilter(QObject*, QEvent* e) override
        {
            switch (e->type()) {
            case QEvent::MouseMove:
            case QEvent::TabletMove: {
                const auto* p = static_cast<QSinglePointEvent*>(e);
                if (p->buttons() & Qt::LeftButton) follow(p->globalPosition().toPoint());
                else end(); // le relâchement s'est perdu
                return true;
            }
            case QEvent::MouseButtonRelease:
            case QEvent::TabletRelease: {
                const auto* p = static_cast<QSinglePointEvent*>(e);
                if (e->type() == QEvent::MouseButtonRelease && p->button() != Qt::LeftButton) return true;
                const QPoint at = p->globalPosition().toPoint();
                const Qt::KeyboardModifiers mods = p->modifiers();
                end();
                drop(at, mods);
                return true;
            }
            case QEvent::MouseButtonPress:
            case QEvent::MouseButtonDblClick:
            case QEvent::TabletPress: return true;
            case QEvent::ShortcutOverride: e->accept(); return true;
            case QEvent::KeyPress:
                if (static_cast<QKeyEvent*>(e)->key() == Qt::Key_Escape) end(); // les calques restent où ils étaient
                return true;
            default: return false;
            }
        }
    };
    auto* transfer = new Transfer;
    transfer->setParent(this);
    transfer->window = this;
    transfer->from = from;
    transfer->drag = *drag;
    transfer->piece = std::move(piece);
    if (released) {
        transfer->drop(global, mods);
        delete transfer;
        return true;
    }
    auto* ghost = new QLabel(this);
    ghost->setObjectName(QStringLiteral("layerDragGhost"));
    ghost->setAttribute(Qt::WA_TransparentForMouseEvents);
    ghost->setStyleSheet(QStringLiteral("background: #3a3a3a; border: 1px solid #1e1e1e; padding: 4px 10px;"));
    ghost->setTextFormat(Qt::PlainText);
    const img::Document& doc = from->session()->doc();
    const std::vector<int> blocks = doc.selectedBlocks();
    ghost->setText(blocks.size() == 1 ? QString::fromStdString(doc.layer(blocks.front()).name) : tr("%1 calques").arg(blocks.size()));
    ghost->adjustSize();
    transfer->ghost = ghost;
    QApplication::setOverrideCursor(Qt::DragCopyCursor);
    qApp->installEventFilter(transfer);
    grabMouse();
    transfer->follow(global);
    return true;
}

void MainWindow::dragEnterEvent(QDragEnterEvent* e)
{
    if (e->mimeData()->hasUrls()) e->acceptProposedAction();
    else if (e->mimeData()->hasFormat(QLatin1String(LayersPanel::kLayersMime))) e->accept(); // la place compte : dragMoveEvent
}

void MainWindow::dragMoveEvent(QDragMoveEvent* e)
{
    if (e->mimeData()->hasUrls()) {
        e->acceptProposedAction();
        area_->showDropMark(tabSlotAt(e->position().toPoint())); // où l'onglet s'ouvrirait (PhotoCraft #739)
        return;
    }
    if (!e->mimeData()->hasFormat(QLatin1String(LayersPanel::kLayersMime)) || !layerDropTarget(e->position().toPoint())) {
        e->ignore();
        return;
    }
    e->setDropAction(Qt::CopyAction); // les calques restent dans leur document
    e->accept();
}

void MainWindow::dragLeaveEvent(QDragLeaveEvent*) { area_->showDropMark({}); }

DocumentArea::Slot MainWindow::tabSlotAt(QPoint pos) const
{
    const QWidget* under = widgetUnder(pos);
    if (!under || (under != area_ && !area_->isAncestorOf(under))) return {};
    return area_->slotAt(mapToGlobal(pos));
}

QStringList MainWindow::inNameOrder(QStringList files)
{
    QCollator order;
    order.setNumericMode(true);
    order.setCaseSensitivity(Qt::CaseInsensitive);
    std::ranges::stable_sort(files, [&](const QString& a, const QString& b) { return order.compare(QFileInfo(a).fileName(), QFileInfo(b).fileName()) < 0; });
    return files;
}

void MainWindow::dropEvent(QDropEvent* e)
{
    area_->showDropMark({});
    if (e->mimeData()->hasFormat(QLatin1String(LayersPanel::kLayersMime))) {
        Session* target = layerDropTarget(e->position().toPoint());
        CanvasWidget* from = currentCanvas();
        if (!target || !from) return;
        e->setDropAction(Qt::CopyAction);
        e->accept();
        const LayerDrop to = layerDropAt(e->position().toPoint());
        const QPointer<CanvasWidget> view = to.view;
        const QPointer<Session> source = from->session();
        // Après le glisser : la copie active l'autre document
        QTimer::singleShot(0, this, [this, to, view, source, shift = bool(e->modifiers() & Qt::ShiftModifier)] {
            if (view && source) dropLayersInto(to, source->doc(), std::nullopt, shift);
        });
        return;
    }
    QStringList files;
    for (const QUrl& url : e->mimeData()->urls())
        if (url.isLocalFile()) files << url.toLocalFile();
    CanvasWidget* target = nullptr;
    for (QWidget* w = widgetUnder(e->position().toPoint()); w && !target; w = w->parentWidget())
        target = qobject_cast<CanvasWidget*>(w);
    if (target && area_->indexOf(target) >= 0) {
        // Relever le cadre avant que l'ouverture d'une bibliothèque ne déplace la vue.
        const QPointF point = target->toDoc(target->unrotate(target->mapFromGlobal(mapToGlobal(e->position()))));
        const auto& doc = target->session()->doc();
        const int frame = img::frameAt(doc, point.x(), point.y());
        const uint64_t uid = frame >= 0 ? doc.layer(frame).uid : 0;
        // Hors d'un cadre, le plan de travail du calque actif reçoit le fichier en son centre : ni le plan sous le pointeur
        // ni le point du dépôt ne comptent (PhotoCraft #22485)
        const int board = frame >= 0 ? -1 : img::artboardOf(doc, doc.activeOrNone());
        const uint64_t boardUid = board >= 0 && doc.layer(board).visible ? doc.layer(board).uid : 0;
        QStringList images;
        for (const QString& file : files) {
            if (presetPanels.contains(QFileInfo(file).suffix().toLower())) openFile(file);
            else images << file;
        }
        if (!images.isEmpty()) {
            tabs_->setCurrentIndex(area_->indexOf(target));
            if (currentCanvas() != target || target->isStroking() || refusesPlacing(target->session())) return;
            target->commitTransform();
            if (target->isTransforming()) return;
            target->commitText();
            target->setFocus(Qt::OtherFocusReason);
            target->session()->queuePlaces(images, uid, boardUid);
            placeNextFile();
        }
    } else {
        // Sur une barre d'onglets, les fichiers s'ouvrent à la place visée, à la suite (PhotoCraft #739)
        const DocumentArea::Slot slot = tabSlotAt(e->position().toPoint());
        const QPointer<QTabWidget> bar = slot.bar;
        std::vector<const QWidget*> before;
        for (int i = 0; i < area_->count(); ++i) before.push_back(area_->documentAt(i));
        openFiles(inNameOrder(files));
        if (bar) {
            std::vector<QWidget*> opened;
            for (int i = 0; i < area_->count(); ++i)
                if (QWidget* view = area_->documentAt(i); std::ranges::find(before, view) == before.end()) opened.push_back(view);
            area_->placeDocuments(slot, opened);
        }
    }
    e->acceptProposedAction();
}

// ---------------------------------------------------------------- fichiers récents

void MainWindow::addRecent(const QString& path)
{
    QStringList list = QSettings().value(QStringLiteral("files/recent")).toStringList();
    const QString full = QFileInfo(path).absoluteFilePath();
    list.removeAll(full);
    list.prepend(full);
    storeRecent(list.mid(0, prefs_.recentFiles), full);
}

void MainWindow::storeRecent(const QStringList& paths, const QString& opened)
{
    QSettings settings;
    if (paths.isEmpty()) {
        settings.remove(QStringLiteral("files/recent"));
        settings.remove(QStringLiteral("files/recentOpened"));
    } else {
        QVariantMap times = settings.value(QStringLiteral("files/recentOpened")).toMap();
        if (!opened.isEmpty()) times.insert(opened, QDateTime::currentSecsSinceEpoch());
        times.removeIf([&](auto it) { return !paths.contains(it.key()); });
        settings.setValue(QStringLiteral("files/recent"), paths);
        settings.setValue(QStringLiteral("files/recentOpened"), times);
    }
    command(QStringLiteral("file.openRecent.clear"))->setEnabled(!paths.isEmpty());
    refreshHome();
}

void MainWindow::removeRecent(const QString& path)
{
    QStringList list = QSettings().value(QStringLiteral("files/recent")).toStringList();
    list.removeAll(path);
    storeRecent(list);
}

void MainWindow::openRecent(const QString& path)
{
    if (pages_->currentWidget() == home_) {
        // Revenir au document déjà ouvert, sans perdre ses modifications ni créer un second onglet.
        for (int i = 0; i < tabs_->count(); ++i) {
            // Un document dont le fichier a été remplacé par l'enregistrement d'un autre n'est plus ce fichier : l'ouvrir
            // lit ce qui y a été écrit (PhotoCraft #22746, copie ou non)
            const QString file = canvasAt(i)->session()->fileReplaced() ? QString() : canvasAt(i)->session()->path();
            if (!file.isEmpty() && QFileInfo(file).absoluteFilePath() == path) {
                tabs_->setCurrentIndex(i);
                setHomeVisible(false);
                addRecent(path);
                return;
            }
        }
    }
    if (!QFileInfo::exists(path)) {
        QMessageBox::warning(this, tr("Ouverture impossible"), tr("« %1 » n'existe plus : il est retiré de la liste.").arg(path));
        removeRecent(path);
        return;
    }
    openFile(path);
}

void MainWindow::fillRecentMenu()
{
    if (!recentMenu_) return;
    QAction* clear = commands_.value(QStringLiteral("file.openRecent.clear"));
    for (QAction* a : recentMenu_->actions())
        if (a != clear) {
            recentMenu_->removeAction(a);
            a->deleteLater();
        }
    const QStringList list = QSettings().value(QStringLiteral("files/recent")).toStringList().mid(0, prefs_.recentFiles);
    int rank = 0;
    for (const QString& path : list) {
        // Comme dans Photoshop : le rang depuis 0 (PhotoCraft #25912) et le nom du fichier, le chemin en info-bulle
        auto* a = new QAction(QStringLiteral("%1 %2").arg(QString::number(rank++), QFileInfo(path).fileName().replace(QLatin1Char('&'), QLatin1String("&&"))), recentMenu_);
        a->setToolTip(path);
        connect(a, &QAction::triggered, this, [this, path] { openRecent(path); });
        recentMenu_->insertAction(clear, a);
    }
    if (!list.isEmpty()) recentMenu_->insertSeparator(clear);
    recentMenu_->setToolTipsVisible(true);
    clear->setEnabled(!list.isEmpty());
}

bool MainWindow::packageTo(CanvasWidget* canvas, const QString& dir, bool replace)
{
    if (!canvas) return false;
    Session* s = canvas->session();
    const QString name = s->path().isEmpty() ? s->title() : QFileInfo(s->path()).completeBaseName();
    QDir base(dir);
    // Un seul nom de dossier : les caractères refusés par Windows et ceux de commande deviennent « _ », les guillemets
    // restent, les points et espaces du début et de la fin sont ôtés (PhotoCraft #13098)
    QString component = tr("Dossier %1").arg(name);
    for (QChar& c : component)
        if (c.category() == QChar::Other_Control || QStringLiteral("<>:\"/\\|?*").contains(c)) c = QLatin1Char('_');
    const auto blank = [](QChar c) { return c == QLatin1Char('.') || c.isSpace(); };
    while (!component.isEmpty() && blank(component.front())) component.remove(0, 1);
    while (!component.isEmpty() && blank(component.back())) component.chop(1);
    const QString folder = base.filePath(component);
    const QFileInfo old(folder);
    if (old.exists() || old.isSymLink()) {
        if (!old.isDir() || old.isSymLink()) {
            QMessageBox::warning(this, tr("Assemblage impossible"), tr("« %1 » existe et n'est pas un dossier d'assemblage.").arg(folder));
            return false;
        }
        // Seul l'assemblage de ce document est remplacé, pas un autre dossier du même nom (PhotoCraft)
        const auto holds = [&](const char* suffix) { return QFileInfo(QDir(folder).filePath(name + QLatin1Char('.') + QLatin1String(suffix))).isFile(); };
        if (!holds(kNativeSuffix) && !holds("psd") && !holds("psb")) {
            QMessageBox::warning(this, tr("Assemblage impossible"),
                                 tr("« %1 » ne contient pas l'assemblage de ce document : il n'est pas remplacé. Choisissez une autre destination ou déplacez ce dossier.").arg(folder));
            return false;
        }
        if (!replace && QMessageBox::question(this, tr("Assemblage"), tr("Le dossier d'assemblage « %1 » existe déjà. Le remplacer ?").arg(folder), QMessageBox::Yes | QMessageBox::Cancel) != QMessageBox::Yes)
            return false;
    }
    // L'assemblage se fait à côté, puis prend la place de l'ancien dossier une fois complet : un échec laisse l'ancien intact, et
    // un document ouvert depuis cet assemblage garde ses fichiers liés le temps de la copie (PhotoCraft 594e680104, 521653b40b)
    QTemporaryDir build(base.filePath(QStringLiteral(".assemblage-XXXXXX")));
    const QString newFolder = build.filePath(QStringLiteral("nouveau")), finalLinks = folder + QStringLiteral("/Links");
    if (!build.isValid() || !base.mkpath(newFolder + QStringLiteral("/Links"))) {
        QMessageBox::warning(this, tr("Assemblage impossible"), tr("Le dossier « %1 » n'a pas pu être créé.").arg(folder));
        return false;
    }
    // Les fichiers des objets liés sont copiés dans Links ; le document assemblé est lié à ces copies
    const QDir links(newFolder + QStringLiteral("/Links"));
    // Noms uniques sans tenir compte de la casse ; un fichier déjà dans le dossier Links remplacé garde son nom
    QHash<QString, QString> taken; // nom en minuscules → fichier d'origine
    // Les objets incorporés sont suivis jusqu'à huit niveaux : leurs fichiers liés sont assemblés aussi (PhotoCraft #14081)
    constexpr int kEmbeddedDepth = 8;
    const std::function<bool(const std::vector<img::Layer>&, int)> reserve = [&](const std::vector<img::Layer>& list, int depth) {
        for (const img::Layer& l : list) {
            if (!l.smart) continue;
            if (!l.smart->linked() && l.smart->contents && depth < kEmbeddedDepth && !reserve(l.smart->contents->layers(), depth + 1)) return false;
            if (l.smart->linkedPath.empty()) continue;
            const QFileInfo info(QString::fromStdString(l.smart->linkedPath));
            if (!info.exists() || info.absolutePath() != QFileInfo(finalLinks).absoluteFilePath()) continue;
            const QString key = info.fileName().toLower();
            if (taken.contains(key) && taken[key] != info.absoluteFilePath()) {
                QMessageBox::warning(this, tr("Assemblage impossible"), tr("Le document est lié à « %1 » et « %2 », dont les noms ne diffèrent que par la casse ; liez d'abord l'un d'eux à un autre fichier.").arg(taken[key], info.absoluteFilePath()));
                return false;
            }
            taken.insert(key, info.absoluteFilePath());
        }
        return true;
    };
    if (!reserve(s->doc().layers(), 0)) return false;
    img::Document doc = s->doc();
    std::map<std::string, std::pair<std::string, img::LinkedFileStamp>> copied; // fichier d'origine → copie, date
    std::map<const img::Document*, std::shared_ptr<const img::Document>> embedded; // un contenu partagé le reste
    // Le document dont les liens visent les copies ; vide si une copie a échoué
    const std::function<std::optional<bool>(img::Document&, int)> relink = [&](img::Document& target, int depth) -> std::optional<bool> {
        std::vector<img::Layer> layers = target.layers();
        bool relinked = false;
        for (img::Layer& l : layers) {
            if (l.smart && !l.smart->linked() && l.smart->contents && depth < kEmbeddedDepth) {
                const std::shared_ptr<const img::Document> source = l.smart->contents;
                auto known = embedded.find(source.get());
                if (known == embedded.end()) {
                    auto inside = std::make_shared<img::Document>(*source);
                    const std::optional<bool> changed = relink(*inside, depth + 1);
                    if (!changed) return std::nullopt;
                    known = embedded.emplace(source.get(), *changed ? std::shared_ptr<const img::Document>(inside) : source).first;
                }
                if (known->second != source) {
                    auto sm = std::make_shared<img::SmartObject>(*l.smart);
                    sm->contents = known->second;
                    l.smart = sm;
                    relinked = true;
                }
            }
            if (!l.smart || l.smart->linkedPath.empty()) continue;
            auto it = copied.find(l.smart->linkedPath);
            if (it == copied.end()) {
                const QString from = QString::fromStdString(l.smart->linkedPath);
                if (!QFileInfo::exists(from)) continue; // fichier lié manquant : le lien reste tel quel
                // Deux fichiers de même nom : « nom_1.ext »…
                const QFileInfo info(from);
                QString file = info.fileName();
                const QString origin = info.absoluteFilePath();
                for (int n = 1; taken.contains(file.toLower()) && taken[file.toLower()] != origin; ++n)
                    file = QStringLiteral("%1_%2%3").arg(info.completeBaseName(), QString::number(n), info.suffix().isEmpty() ? QString() : QLatin1Char('.') + info.suffix());
                taken.insert(file.toLower(), origin);
                const QString to = links.filePath(file);
                if (!QFile::copy(from, to)) {
                    QMessageBox::warning(this, tr("Assemblage impossible"), tr("Le fichier lié « %1 » n'a pas pu être copié.").arg(from));
                    return std::nullopt;
                }
                it = copied.emplace(l.smart->linkedPath, std::make_pair((finalLinks + QLatin1Char('/') + file).toStdString(), linkedFileStamp(to))).first;
            }
            // Un calque nommé d'après son fichier prend le nouveau nom de la copie
            const std::string before = QFileInfo(QString::fromStdString(l.smart->linkedPath)).completeBaseName().toStdString();
            const std::string after = QFileInfo(QString::fromStdString(it->second.first)).completeBaseName().toStdString();
            if (before != after && l.name.starts_with(before)) l.name = after + l.name.substr(before.size());
            auto sm = std::make_shared<img::SmartObject>(*l.smart);
            sm->linkedPath = it->second.first;
            sm->linkedStamp = it->second.second;
            l.smart = sm;
            relinked = true;
        }
        if (relinked) target.restore(std::move(layers), target.activeOrNone(), target.selection(), false);
        return relinked;
    };
    if (!relink(doc, 0)) return false;
    QString error;
    Session packaged(std::move(doc), tr("Assemblage"));
    if (!packaged.writeNative(newFolder + QLatin1Char('/') + name + QLatin1Char('.') + QLatin1String(kNativeSuffix), error)) {
        QMessageBox::warning(this, tr("Assemblage impossible"), error);
        return false;
    }
    const QString aside = build.filePath(QStringLiteral("ancien")); // supprimé avec le dossier temporaire
    const bool moved = QFileInfo::exists(folder) && QDir().rename(folder, aside);
    if (!QDir().rename(newFolder, folder)) {
        if (moved) QDir().rename(aside, folder);
        QMessageBox::warning(this, tr("Assemblage impossible"), tr("Le dossier « %1 » n'a pas pu être créé.").arg(folder));
        return false;
    }
    return true;
}

CanvasWidget* MainWindow::addDocument(img::Document doc, const QString& path, const QString& name)
{
    auto* session = path.isEmpty() ? new Session(std::move(doc), tr("Nouveau")) : openedSession(std::move(doc), path);
    if (path.isEmpty()) session->setUntitledName(name);
    CanvasWidget* canvas = addCanvas(session);
    tabs_->setCurrentIndex(area_->indexOf(canvas));
    updateActions();
    return canvas;
}

void MainWindow::dropDocuments()
{
    while (area_->count() > 0) removeDocument(area_->count() - 1);
}

// La dernière vue d'un document : sa copie de secours s'en va avec lui
void MainWindow::removeDocument(int index)
{
    Session* s = canvasAt(index)->session();
    const bool last = viewsOf(s).size() < 2;
    if (recovery_ && last) recovery_->closed(s);
    // Les sources de duplication prises dans ce document redeviennent neuves (PhotoCraft #27622)
    if (last)
        for (CloneSlot& slot : tools_.clone.sources)
            if (slot.owner == s) slot = {};
    area_->removeDocument(index);
    if (last) cloneSourcePanel_->refresh();
    if (area_->count() == 0) setScreenMode(0); // le plein écran montre un document (PhotoCraft #9349)
    updateActions(); // l'onglet suivant était déjà montré : seul le nombre de documents vient de changer
}

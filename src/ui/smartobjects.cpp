// Calque › Objets dynamiques, Fichier › Importer et incorporer / Importer et lier, Fichier › Ouvrir en tant
// qu'objet dynamique : les commandes de la fenêtre principale (le modèle est dans core/smartobject.h)
#include "actionrecorder.h"
#include "actionspanel.h"
#include "mainwindow.h"
#include "documentio.h"
#include "mainwindow_p.h"
#include "layerspanel.h"
#include "affinityfile.h"

#include "canvaswidget.h"
#include "documentarea.h"
#include "orafile.h"
#include "psdfiles.h"
#include "saveformats.h"
#include "session.h"

#include "core/colormanage.h"
#include "core/pdfimport.h"
#include "core/frame.h"
#include "core/geometry.h"
#include "core/psd/psddata.h"
#include "core/smartobject.h"
#include "core/mockup.h"
#include "colordialogs.h"
#include "colorpicker.h"
#include "core/parallel.h"
#include "imageio.h"
#include "rawopen.h"
#include "startfolder.h"

#include <QElapsedTimer>
#include <QApplication>
#include <QCheckBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPromise>
#include <QPushButton>
#include <QScopeGuard>
#include <QScopedValueRollback>
#include <QSemaphore>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QStatusBar>
#include <QTabWidget>
#include <QThread>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>

#include <climits>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <map>

namespace {

constexpr const char* kNative = "imagine";

// Les fichiers qu'Imagine sait lire (boîtes Ouvrir, Importer, Remplacer le contenu)
QString openFilters()
{
    QStringList patterns{QStringLiteral("*.") + QLatin1String(kNative)};
    patterns << psdfiles::patterns() << affinityfile::patterns();
    for (const QString& f : imageio::readableSuffixes()) patterns << QStringLiteral("*.") + f;
    if (img::pdfImportAvailable()) patterns << QStringLiteral("*.pdf") << QStringLiteral("*.ai") << QStringLiteral("*.eps");
    return QCoreApplication::translate("MainWindow", "Images (%1);;Tous les fichiers (*)").arg(patterns.join(QLatin1Char(' ')));
}

QString lastDir()
{
    return lastFolder();
}

// Le calque actif s'il est un objet dynamique
const img::Layer* activeSmart(const Session* s)
{
    const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
    return l && l->smart ? l : nullptr;
}

// Change l'objet dynamique de chaque occurrence de contentsId (copie de l'objet, puis f, puis nouveau rendu si render)
bool editInstances(img::Document& d, uint64_t contentsId, const std::function<void(img::SmartObject&)>& f, bool render)
{
    bool any = false;
    std::vector<img::Layer> layers = d.layers();
    for (img::Layer& l : layers) {
        if (!l.smart || l.smart->contentsId != contentsId) continue;
        img::SmartObject sm = *l.smart;
        f(sm);
        l.smart = std::make_shared<const img::SmartObject>(std::move(sm));
        if (render) img::renderSmartObject(d.tagged(l));
        any = true;
    }
    if (any) d.restore(std::move(layers), d.activeOrNone(), d.selection(), false);
    return any;
}

} // namespace

img::LinkedFileStamp linkedFileStamp(const QString& path)
{
    using namespace std::chrono;
    const auto file = QFileInfo(path).filesystemFilePath();
    std::error_code error;
    const auto size = std::filesystem::file_size(file, error);
    if (error) return {};
    const auto time = std::filesystem::last_write_time(file, error);
    if (error) return {};
    const auto modified = file_clock::to_sys(time);
    const auto ms = floor<milliseconds>(modified);
    return {ms.time_since_epoch().count(), static_cast<int64_t>(size), static_cast<uint32_t>(duration_cast<nanoseconds>(modified - ms).count())};
}

LinkState linkState(const img::SmartObject& sm, const Session* session)
{
    if (sm.pendingLink) return LinkState::Missing;
    if (sm.linkedPath.empty()) return LinkState::Embedded;
    if (session) {
        const auto& files = session->linkedFiles();
        if (const auto it = files.find(sm.linkedPath); it != files.end()) {
            if (it->second.missing) return LinkState::Missing;
            if (it->second.last.size < 0) return LinkState::UpToDate; // pas encore observé : le disque tarde
            return sm.linkedStamp.matches(it->second.last) ? LinkState::UpToDate : LinkState::Modified;
        }
    }
    const auto now = linkedFileStamp(QString::fromStdString(sm.linkedPath));
    if (now.size < 0) return LinkState::Missing;
    return sm.linkedStamp.matches(now) ? LinkState::UpToDate : LinkState::Modified;
}

SmartPick smartPick(const img::Document& doc)
{
    SmartPick pick;
    pick.layers = doc.selectedLayers();
    std::ranges::sort(pick.layers);
    const bool inGroup = std::ranges::any_of(pick.layers, [&](int g) {
        if (!doc.layer(g).group) return false;
        for (int k = doc.subtreeStart(g); k < g; ++k)
            if (doc.layer(k).smart) return true;
        return false;
    });
    if (inGroup || pick.layers.empty()) {
        pick.layers.clear();
        if (const int active = doc.activeOrNone(); active >= 0) pick.layers.push_back(active);
    }
    for (const int i : pick.layers) {
        const img::Layer& l = doc.layer(i);
        if (!l.smart) continue;
        pick.smart.push_back(i);
        pick.locked = pick.locked || (l.allLocks() & img::LockAll);
    }
    if (!pick.layers.empty()) pick.top = pick.layers.back();
    pick.mixed = !pick.smart.empty() && pick.smart.size() < pick.layers.size();
    return pick;
}

std::shared_ptr<const img::Document> MainWindow::readContents(const QString& path, QString* why, bool* cancelled, bool whole)
{
    // Un contenu à qui il manque une image ne remplace pas l'ancien (PhotoCraft #16550)
    if (QFile file(path); whole && file.open(QIODevice::ReadOnly) && file.size() < (64 << 20) && imageio::svgLosesImage(file.readAll())) {
        if (why) *why = tr("une image de ce SVG n'a pas pu être lue");
        return nullptr;
    }
    img::Document doc;
    if (!readDocument(path, doc, {}, why, false, false, true, cancelled)) return nullptr;
    doc.clearSelection();
    return std::make_shared<const img::Document>(std::move(doc));
}

bool MainWindow::awaitAside(const QString& label, const std::function<void()>& work, bool& cancelled, QString& error)
{
    std::atomic<bool> stop{false};
    QString failed;
    const std::unique_ptr<QThread> worker(QThread::create(img::withColorSettings([&] {
        const img::CancelScope scope(&stop);
        try {
            work();
        } catch (const img::Cancelled&) {
        } catch (const std::bad_alloc&) {
            failed = tr("Mémoire insuffisante.");
        } catch (const std::length_error&) {
            failed = tr("Mémoire insuffisante.");
        } catch (const std::exception& e) { // rien ne doit sortir du fil : le programme s'arrêterait
            failed = QString::fromUtf8(e.what());
        }
    })));
    worker->setStackSize(64u << 20); // des groupes et des objets imbriqués
    worker->start();
    waitWithBox(label, [&] { return worker->wait(30); }, stop);
    cancelled = stop;
    if (!failed.isEmpty()) error = failed;
    return !stop && failed.isEmpty();
}

void MainWindow::waitWithBox(const QString& label, const std::function<bool()>& ended, std::atomic<bool>& stop)
{
    ++asides_;
    const auto over = qScopeGuard([this] { --asides_; });
    std::unique_ptr<QProgressDialog> waiting;
    QElapsedTimer clock;
    clock.start();
    // Un menu ouvert prend la souris : la boîte n'y répondrait pas. L'attente se dit dans la barre d'état
    bool told = false;
    const auto quiet = [&] {
        if (!std::exchange(told, false)) return;
        QGuiApplication::restoreOverrideCursor();
        statusBar()->clearMessage();
    };
    const auto after = qScopeGuard(quiet);
    while (!ended()) {
        if (stop) continue;
        if (!waiting) {
            waiting = std::make_unique<QProgressDialog>(label, tr("Annuler"), 0, 0, this);
            waiting->setObjectName(QStringLiteral("asideDialog"));
            waiting->setWindowModality(Qt::WindowModal);
            waiting->setMinimumDuration(INT_MAX); // montrée ici, sa barre n'ayant pas de fin
        }
        if (!waiting->isVisible() && clock.elapsed() >= 500) {
            if (!QApplication::activePopupWidget()) {
                quiet();
                waiting->show();
            } else if (!std::exchange(told, true)) {
                QGuiApplication::setOverrideCursor(Qt::WaitCursor);
                statusBar()->showMessage(label);
            }
        }
        QApplication::processEvents(waiting->isVisible() ? QEventLoop::AllEvents : QEventLoop::ExcludeUserInputEvents);
        stop = waiting->wasCanceled();
    }
}

bool MainWindow::convertToSmartObject()
{
    Session* s = idleSession();
    if (!s || !s->doc().activeLayer()) return false;
    const std::string background = tr("Calque 0").toStdString();
    const bool done = s->editLayers([&](img::Document& d) { return img::convertToSmartObject(d, background, true); }, tr("Convertir en objet dynamique"));
    if (!done) QMessageBox::information(this, tr("Imagine"), tr("Impossible de convertir en objet dynamique : le calque est vide."));
    return done;
}

void MainWindow::convertToMockup()
{
    Session* s = idleSession();
    if (!s) return;
    std::string why;
    if (!s->editLayers([&](img::Document& d) { return img::convertToMockup(d, &why) >= 0; }, tr("Convertir en maquette")) && !why.empty())
        QMessageBox::information(this, tr("Imagine"), QString::fromStdString(why));
}

// La boîte de PhotoCraft (filter.mockup.settings) : ses neuf réglages dans son ordre, avec l'aperçu sur l'image
bool MainWindow::mockupSettings(int layer, int index)
{
    Session* s = idleSession();
    if (!s || layer < 0 || layer >= s->doc().layerCount()) return false;
    img::Layer& l = s->doc().layer(layer);
    if (!l.smart || index < 0 || index >= static_cast<int>(l.smart->filters.size())) return false;
    const auto start = l.smart->filters[static_cast<size_t>(index)].mockup;
    if (!start) return false;
    img::MockupSettings set = start->settings;
    QDialog dlg(this);
    dlg.setObjectName(QStringLiteral("mockupSettings"));
    dlg.setWindowTitle(tr("Paramètres de la maquette"));
    auto* form = new QFormLayout(&dlg);
    const auto update = std::make_shared<std::function<void()>>();
    const auto slider = [&](const QString& label, const char* name, float& value, int max) {
        auto* row = new QHBoxLayout;
        auto* bar = new QSlider(Qt::Horizontal);
        bar->setRange(0, max);
        auto* box = new QSpinBox;
        box->setObjectName(QLatin1String(name));
        box->setRange(0, max);
        box->setValue(static_cast<int>(std::lround(value)));
        bar->setValue(box->value());
        row->addWidget(bar, 1);
        row->addWidget(box);
        connect(bar, &QSlider::valueChanged, box, &QSpinBox::setValue);
        connect(box, &QSpinBox::valueChanged, bar, &QSlider::setValue);
        connect(box, &QSpinBox::valueChanged, &dlg, [&value, update](int v) {
            value = static_cast<float>(v);
            (*update)();
        });
        form->addRow(label, row);
    };
    slider(tr("Profondeur :"), "mockupDepth", set.depth, 200);
    slider(tr("Éclairage ambiant :"), "mockupLighting", set.lighting, 100);
    slider(tr("Texture fine :"), "mockupTexture", set.texture, 100);
    slider(tr("Accentuer les tons clairs et les ombres :"), "mockupAccent", set.accent, 100);
    slider(tr("Normales de surface :"), "mockupNormals", set.normals, 100);
    slider(tr("Segmentation des couleurs :"), "mockupSegmentation", set.segmentation, 100);
    slider(tr("Masquage des couleurs :"), "mockupColorMask", set.colorMask, 100);
    auto* color = new QPushButton;
    color->setObjectName(QStringLiteral("mockupColor"));
    const auto paint = [color, &set] {
        QPixmap swatch(36, 16);
        swatch.fill(QColor(set.maskColor[0], set.maskColor[1], set.maskColor[2]));
        color->setIcon(QIcon(swatch));
        color->setIconSize(swatch.size());
    };
    paint();
    connect(color, &QPushButton::clicked, &dlg, [&, paint, update] {
        const auto show = [&, paint, update](const QColor& c) { // PhotoCraft #9886
            set.maskColor = {static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue())};
            paint();
            (*update)();
        };
        if (const QColor c = ColorPickerDialog::getColor(QColor(set.maskColor[0], set.maskColor[1], set.maskColor[2]), &dlg, tr("Couleur"), show); c.isValid()) show(c);
    });
    form->addRow(tr("Couleur :"), color);
    slider(tr("Tolérance des couleurs :"), "mockupTolerance", set.tolerance, 100);
    auto* preview = new QCheckBox(tr("Aperçu"));
    preview->setChecked(true);
    form->addRow(QString(), preview);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    // Aperçu : l'objet refait avec ces réglages, sans état d'historique ; Annuler rend l'objet d'avant
    const auto savedSmart = l.smart;
    const img::TileBuffer savedPixels = l.pixels;
    const int savedX = l.x, savedY = l.y;
    const auto restore = [=] {
        img::Layer& t = s->doc().layer(layer);
        const img::Rect was = t.bounds();
        t.smart = savedSmart;
        t.pixels = savedPixels;
        t.x = savedX;
        t.y = savedY;
        const img::Rect b = was.united(t.bounds());
        emit s->pixelsChanged(QRect(b.x, b.y, b.w, b.h));
    };
    const auto settingsOf = [&set, index](img::SmartObject& sm) {
        img::SmartFilter& f = sm.filters[static_cast<size_t>(index)];
        img::Mockup m = *f.mockup;
        m.settings = set;
        f.mockup = std::make_shared<const img::Mockup>(std::move(m));
    };
    *update = [&, restore, settingsOf] {
        restore();
        if (!preview->isChecked()) return;
        img::Layer& t = s->doc().layer(layer);
        const img::Rect was = t.bounds();
        img::editSmartFilters(t, s->doc().bounds(), settingsOf);
        const img::Rect b = was.united(t.bounds());
        emit s->pixelsChanged(QRect(b.x, b.y, b.w, b.h));
    };
    connect(preview, &QCheckBox::toggled, &dlg, [update] { (*update)(); });
    const bool ok = dlg.exec() == QDialog::Accepted;
    restore();
    if (!ok || set == start->settings) return false;
    return s->editSmartFilters(layer, Session::filterEditLabel(tr("Paramètres de la maquette")), settingsOf);
}

void MainWindow::newSmartObjectViaCopy()
{
    Session* s = idleSession();
    if (!activeSmart(s)) return;
    const QString copyName = tr("%1 copie").arg(QString::fromStdString(s->doc().activeLayer()->name));
    s->editLayers(
        [&](img::Document& d) {
            const int c = d.duplicateLayer(d.active());
            if (c < 0) return false;
            img::Layer& l = d.layer(c);
            l.name = copyName.toStdString();
            // Un contenu à lui : le modifier ne change plus l'original (un objet lié devient incorporé, PhotoCraft)
            img::SmartObject sm = *l.smart;
            sm.contentsId = img::newContentsId();
            sm.pendingLink = false;
            sm.linkedPath.clear();
            l.smart = std::make_shared<const img::SmartObject>(std::move(sm));
            return true;
        },
        tr("Nouvel objet dynamique par Copier"));
}

void MainWindow::editSmartContents()
{
    Session* s = idleSession();
    if (!s) return;
    // Plusieurs objets sélectionnés : celui du haut, quel que soit le calque actif (PhotoCraft #18464)
    if (const SmartPick pick = smartPick(s->doc()); !pick.smart.empty() && pick.smart.back() != s->doc().activeOrNone())
        s->setLayerSelection(s->doc().selectedLayers(), pick.smart.back());
    const img::Layer* l = activeSmart(s);
    if (!l) return;
    if (l->smart->raw) {
        QString error;
        if (!rawio::edit(s, this, error) && !error.isEmpty()) QMessageBox::warning(this, tr("Imagine"), error);
        return;
    }
    // Objet lié : son fichier s'ouvre lui-même ; l'enregistrer met à jour les objets liés à lui
    if (!l->smart->linkedPath.empty()) {
        const QString path = QString::fromStdString(l->smart->linkedPath);
        for (int i = 0; i < tabs_->count(); ++i)
            if (CanvasWidget* c = canvasAt(i); c && QFileInfo(c->session()->path()) == QFileInfo(path)) {
                tabs_->setCurrentIndex(i);
                return;
            }
        if (!QFileInfo::exists(path)) {
            QMessageBox::warning(this, tr("Imagine"), tr("Le fichier lié « %1 » est introuvable.").arg(path));
            return;
        }
        openFile(path, {}, true);
        return;
    }
    // Déjà ouvert : on y revient
    const uint64_t id = l->smart->contentsId;
    for (int i = 0; i < tabs_->count(); ++i)
        if (CanvasWidget* c = canvasAt(i); c && c->session()->smartParent() == s && c->session()->smartContentsId() == id) {
            tabs_->setCurrentIndex(i);
            return;
        }
    auto* child = new Session(*l->smart->contents, tr("Ouvrir"));
    child->setUntitledName(QString::fromStdString(l->smart->fileName.empty() ? l->name + "." + kNative : l->smart->fileName));
    child->setSmartParent(s, id);
    addCanvas(child);
    // Comment rendre les modifications à l'objet ; la case est cochée d'avance (PhotoCraft #18465)
    const QString key = QStringLiteral("dialogs/editContentsSkip");
    if (QSettings().value(key).toBool() || actionsPanel_->playing()) return;
    auto* box = new QMessageBox(QMessageBox::Information, tr("Imagine"),
                                tr("Enregistrez ce document pour appliquer vos modifications à l'objet dynamique de « %1 ».").arg(s->title()), QMessageBox::Ok, this);
    box->setObjectName(QStringLiteral("editContentsBox"));
    box->setAttribute(Qt::WA_DeleteOnClose);
    auto* skip = new QCheckBox(tr("Ne plus afficher"));
    skip->setChecked(true);
    box->setCheckBox(skip);
    connect(box, &QMessageBox::finished, this, [key, skip] {
        if (skip->isChecked()) QSettings().setValue(key, true);
    });
    box->open();
}

// Le nom d'un contenu modifié : un PNG le reste tant qu'un PNG garde tout ; une autre image à plat, ou un PNG qui n'y suffit
// plus, devient un contenu d'Imagine, que l'export propose alors sans rien perdre (PhotoCraft #27006)
static std::string contentsFileName(const std::string& name, bool png)
{
    const QFileInfo file(QString::fromStdString(name));
    const QString suffix = file.suffix().toLower();
    if (!imageio::writableSuffixes().contains(suffix) || suffix == QLatin1String(kNative) || psdfiles::isSuffix(suffix) || orafile::isSuffix(suffix) || (png && suffix == QLatin1String("png"))) return name;
    return (file.completeBaseName() + QLatin1Char('.') + QLatin1String(kNative)).toStdString();
}

bool MainWindow::commitSmartContents(CanvasWidget* canvas, QString* failure)
{
    Session* child = canvas->session();
    Session* parent = child->smartParent();
    img::Document contents = child->doc();
    contents.clearSelection();
    auto c = std::make_shared<const img::Document>(std::move(contents));
    const uint64_t id = child->smartContentsId();
    const bool png = saveformats::keeping(*c, {QStringLiteral("png")}).contains(QStringLiteral("png"));
    const auto update = [&](img::Document& d) {
        if (img::replaceSmartContents(d, id, c, false, tools_.imageInterpolation) == 0) return false;
        for (int i = 0; i < d.layerCount(); ++i) {
            img::Layer& l = d.layer(i);
            if (!l.smart || l.smart->contentsId != id || l.smart->linked()) continue;
            const std::string name = contentsFileName(l.smart->fileName, png);
            if (name == l.smart->fileName) continue;
            img::SmartObject sm = *l.smart;
            sm.fileName = name;
            l.smart = std::make_shared<const img::SmartObject>(std::move(sm));
        }
        return true;
    };
    // Annuler, ou un document d'origine retouché pendant le calcul : le contenu reste à enregistrer
    Aside end = Aside::Done;
    const QPointer<CanvasWidget> view(canvas);
    const bool updated = parent && editLayersAside(parent, tr("Mise à jour de l'objet dynamique…"), update, tr("Mettre à jour les objets dynamiques"), &end);
    if (!view) return false;
    if (end != Aside::Done) {
        const QString why = end == Aside::Changed ? tr("Le document a changé pendant le calcul : rien n'est modifié.") : tr("Opération annulée.");
        if (failure) *failure = why;
        else statusBar()->showMessage(why, 10000);
        return false;
    }
    if (!updated) {
        // Le document d'origine est fermé, ou l'objet n'y est plus : le contenu s'enregistre comme un fichier
        if (!child->path().isEmpty()) { // il a déjà le sien
            child->setSmartParent(nullptr, 0);
            return true;
        }
        QMessageBox::information(this, tr("Imagine"), tr("L'objet dynamique d'origine n'existe plus : enregistrez ce contenu dans un fichier."));
        child->setSmartParent(nullptr, 0);
        return saveAs(canvas, failure);
    }
    if (!child->path().isEmpty()) return true; // son propre fichier reste à écrire (PhotoCraft #27790)
    child->markSaved({}); // le contenu reste sans fichier, mais n'est plus à enregistrer
    statusBar()->showMessage(tr("Objet dynamique mis à jour."), 6000);
    return true;
}

bool MainWindow::editLayersAside(Session* s, const QString& waiting, const std::function<bool(img::Document&)>& edit, const QString& label, Aside* behind)
{
    if (behind) *behind = Aside::Done;
    const QPointer<Session> alive(s);
    s->finishLate();
    img::Document made = s->doc();
    if (!s->readyApart(made)) return s->editLayers(edit, label); // un filtre dynamique que seul ce fil sait refaire
    const uint64_t state = s->history().currentId();
    bool changed = false, cancelled = false;
    QString error;
    if (!awaitAside(waiting, [&] { changed = edit(made); }, cancelled, error)) {
        statusBar()->showMessage(cancelled ? tr("Opération annulée.") : error, 10000);
        if (behind) *behind = Aside::Cancelled;
        return false;
    }
    const bool there = alive && (idleSession() == s || (behind && currentSession() != s));
    if (!there || s->history().currentId() != state) {
        if (behind) {
            *behind = Aside::Changed;
            return false;
        }
        statusBar()->showMessage(tr("Le document a changé pendant le calcul : rien n'est modifié."), 10000);
        return false;
    }
    return changed && s->editLayers(
                          [&](img::Document& d) {
                              d.restore(std::vector<img::Layer>(made.layers()), d.activeOrNone(), d.selection(), false);
                              return true;
                          },
                          label);
}

// L'étape d'action d'une commande qui prend un fichier
static recorder::Op smartFile(recorder::Op::SmartFileAction action, const QString& path)
{
    return {.kind = recorder::Kind::SmartFile, .v = {double(action)}, .text = QFileInfo(path).absoluteFilePath().toStdString()};
}

bool MainWindow::replaceSmartContents(const QString& given)
{
    const QPointer<Session> s = idleSession();
    const img::Layer* l = activeSmart(s);
    if (!l || s->doc().selectedLayers().size() > 1) return false; // un seul objet à la fois (PhotoCraft #31773)
    const auto object = l->smart;
    const QString path = given.isEmpty() ? QFileDialog::getOpenFileName(this, tr("Remplacer le fichier"), lastDir(), openFilters()) : given;
    if (path.isEmpty()) return false;
    QString why;
    bool cancelled = false;
    const auto c = readContents(path, &why, &cancelled, true);
    if (cancelled) {
        statusBar()->showMessage(tr("Opération annulée."), 6000);
        return false;
    }
    if (!c) {
        QMessageBox::warning(this, tr("Imagine"), tr("« %1 » n'a pas pu être ouvert :\n%2").arg(QFileInfo(path).fileName(), why));
        return false;
    }
    if (!s || idleSession() != s || !(l = activeSmart(s)) || l->smart != object) return false; // fermé, ou changé pendant la lecture
    const uint64_t id = object->contentsId;
    const bool linked = object->linked();
    const std::string fileName = QFileInfo(path).fileName().toStdString(),
                      linkedPath = linked ? QFileInfo(path).absoluteFilePath().toStdString() : std::string();
    const auto stamp = linked ? linkedFileStamp(path) : img::LinkedFileStamp{};
    const auto stem = [](const std::string& file) { return QFileInfo(QString::fromStdString(file)).completeBaseName().toStdString(); };
    const bool replaced = editLayersAside(
        s, tr("Mise à jour de l'objet dynamique…"),
        [&](img::Document& d) {
            // Un calque nommé d'après l'ancien fichier prend le nom du nouveau, suite comprise : « a copie » → « b copie » (PhotoCraft #31772)
            for (int i = 0; i < d.layerCount(); ++i) {
                img::Layer& layer = d.layer(i);
                if (!layer.smart || layer.smart->contentsId != id) continue;
                const std::string old = stem(layer.smart->linked() ? layer.smart->linkedPath : layer.smart->fileName);
                if (!old.empty() && layer.name.starts_with(old)) layer.name = stem(fileName) + layer.name.substr(old.size());
            }
            if (img::replaceSmartContents(d, id, c, false) == 0) return false;
            return editInstances(
                d, id,
                [&](img::SmartObject& sm) {
                    sm.fileName = fileName;
                    sm.pendingLink = false;
                    sm.linkedPath = linkedPath;
                    sm.linkedStamp = stamp;
                },
                false);
        },
        tr("Remplacer le contenu"));
    if (!replaced) return false;
    recorder::instead({smartFile(recorder::Op::ReplaceContents, path)});
    reportSkippedFilters(s, id);
    return true;
}

// Un nouveau contenu recalcule l'objet : dit quels filtres dynamiques n'ont pas pu l'être (PhotoCraft #19463)
void MainWindow::reportSkippedFilters(const Session* s, uint64_t contents)
{
    QStringList names;
    for (const img::Layer& l : s->doc().layers())
        if (l.smart && l.smart->contentsId == contents)
            for (const std::string& name : img::skippedSmartFilters(l))
                if (const QString n = QString::fromStdString(name); !names.contains(n)) names << n;
    if (!names.isEmpty()) statusBar()->showMessage(tr("Filtres dynamiques non appliqués au nouveau contenu : %1.").arg(names.join(QStringLiteral(", "))), 15000);
}

// Ni photo RAW, quel que soit son nom, ni PostScript ; et une action, qui ne demande rien, ne prend ni le fichier d'un document ouvert,
// ni un fichier dont il se sert
bool MainWindow::keepsFile(const QString& path)
{
    const bool playing = actionsPanel_->playing();
    QString why;
    for (int i = 0; why.isEmpty() && i < tabs_->count(); ++i)
        if (const CanvasWidget* c = canvasAt(i); c && mainwindow::isOwnFile(c->session(), path)) {
            why = mainwindow::keptOriginal(c->session(), path);
            if (why.isEmpty() && playing) why = tr("« %1 » est le fichier d'un document ouvert, que l'action ne remplace pas.").arg(QFileInfo(path).fileName());
        } else if (c && playing) why = documentio::keptOriginal(c->session(), path); // ni un fichier lié, ni un métrage
    if (why.isEmpty()) why = mainwindow::keptOriginal(currentSession(), path);
    if (why.isEmpty()) return false;
    if (playing) actionsPanel_->setStepRefusal(why);
    else QMessageBox::warning(this, tr("Enregistrement impossible"), why);
    return true;
}

bool MainWindow::exportSmartContents(const QString& given)
{
    Session* s = idleSession();
    const img::Layer* l = activeSmart(s);
    // Un seul objet, incorporé : un objet lié a déjà son fichier (PhotoCraft #27007)
    if (!l || l->smart->linked() || s->doc().selectedLayers().size() > 1) return false;
    QString name = QString::fromStdString(l->smart->fileName);
    if (name.isEmpty()) name = QString::fromStdString(l->name) + QLatin1Char('.') + QLatin1String(kNative);
    const QString path = !given.isEmpty() ? given
                         : QFileDialog::getSaveFileName(this, tr("Exporter le contenu"), lastDir() + QLatin1Char('/') + name,
                                                        tr("Imagine (*.imagine);;Photoshop (*.psd);;Format de document volumineux (*.psb);;PNG (*.png);;JPEG (*.jpg *.jpeg);;WebP (*.webp);;TIFF (*.tif *.tiff);;BMP (*.bmp)"));
    if (path.isEmpty() || keepsFile(path)) return false;
    Session contents(*l->smart->contents, tr("Ouvrir"));
    if (!writeSessionFile(&contents, path, true)) return false;
    recorder::instead({smartFile(recorder::Op::ExportContents, path)});
    statusBar()->showMessage(tr("Contenu exporté."), 6000);
    return true;
}

void MainWindow::convertSmartToLayers()
{
    Session* s = idleSession();
    const std::vector<int> chosen = s ? smartPick(s->doc()).smart : std::vector<int>();
    if (chosen.empty()) return;
    bool keep = false;
    if (std::ranges::any_of(chosen, [s](int i) { return !s->doc().layer(i).smart->filters.empty(); })) {
        // Photoshop demande s'il faut garder les filtres dynamiques ; la réponse peut être retenue
        QSettings settings;
        const QString skipKey = QStringLiteral("dialogs/convertToLayersSkip"), keepKey = QStringLiteral("dialogs/convertToLayersKeep");
        keep = settings.value(keepKey, true).toBool();
        if (!settings.value(skipKey).toBool()) {
            QMessageBox box(QMessageBox::Question, tr("Convertir en calques"),
                            tr("Conserver les filtres dynamiques ? Oui les applique aux pixels des calques convertis ; Non les supprime."), QMessageBox::Yes | QMessageBox::No, this);
            box.setObjectName(QStringLiteral("convertToLayersBox"));
            box.button(QMessageBox::Yes)->setText(tr("Oui"));
            box.button(QMessageBox::No)->setText(tr("Non"));
            box.setDefaultButton(QMessageBox::Yes);
            box.addButton(tr("Annuler"), QMessageBox::RejectRole);
            auto* skip = new QCheckBox(tr("Ne plus afficher"));
            box.setCheckBox(skip);
            const int answer = box.exec();
            if (answer != QMessageBox::Yes && answer != QMessageBox::No) return;
            keep = answer == QMessageBox::Yes;
            if (skip->isChecked()) {
                settings.setValue(skipKey, true);
                settings.setValue(keepKey, keep);
            }
        }
    }
    // Un objet mis à l'échelle, tourné, incliné ou déformé : garder la transformation ? (PhotoCraft #18468) Oui par
    // défaut ; « Ne plus afficher » n'est retenu qu'avec Oui
    bool retain = true, dropWarp = false;
    {
        QSettings settings;
        const QString skipKey = QStringLiteral("dialogs/convertToLayersRetainSkip");
        const img::Document& d = s->doc();
        bool transformed = false;
        for (const int i : chosen) {
            // Un objet déformé d'un seul calque peut garder sa déformation, dans ses pixels ; pas plusieurs calques
            const img::Layer& l = d.layer(i);
            const bool warped = img::placementWarps(l), lone = img::loneSmartContents(l);
            if (img::placementTransforms(l) || (warped && lone && !(keep && !l.smart->filters.empty()))) transformed = true;
            if (warped && !lone) dropWarp = true;
        }
        if (transformed && !settings.value(skipKey).toBool()) {
            QMessageBox box(QMessageBox::Question, tr("Convertir en calques"), tr("Conserver la transformation de l'objet dynamique sur les calques convertis ?"),
                            QMessageBox::Yes | QMessageBox::No, this);
            box.setObjectName(QStringLiteral("convertToLayersRetainBox"));
            box.button(QMessageBox::Yes)->setText(tr("Oui"));
            box.button(QMessageBox::No)->setText(tr("Non"));
            box.setDefaultButton(QMessageBox::Yes);
            box.addButton(tr("Annuler"), QMessageBox::RejectRole);
            auto* skip = new QCheckBox(tr("Ne plus afficher"));
            box.setCheckBox(skip);
            const int answer = box.exec();
            if (answer != QMessageBox::Yes && answer != QMessageBox::No) return;
            retain = answer == QMessageBox::Yes;
            if (retain && skip->isChecked()) settings.setValue(skipKey, true);
        }
        if (dropWarp && retain) {
            // Adobe : la conversion rend les calques d'origine et abandonne les transformations
            QMessageBox box(QMessageBox::Warning, tr("Convertir en calques"),
                            tr("L'objet dynamique déformé contient plusieurs calques. Ils reviendront à leur taille d'origine, sans la déformation."), QMessageBox::Ok | QMessageBox::Cancel, this);
            box.setObjectName(QStringLiteral("convertToLayersWarpBox"));
            box.button(QMessageBox::Ok)->setText(tr("Convertir"));
            box.button(QMessageBox::Cancel)->setText(tr("Annuler"));
            box.setDefaultButton(QMessageBox::Ok);
            if (box.exec() != QMessageBox::Ok) return;
        }
    }
    colorui::awaitUntagged(s->doc().color);
    int lost = 0;
    const std::string groupName = tr("%1 - Groupe d'objets dynamiques").toStdString();
    if (s->editLayers([&](img::Document& d) { return img::convertSelectedSmartToLayers(d, keep, &lost, retain, dropWarp, groupName); }, tr("Convertir l'objet dynamique en calques"))) {
        if (keep && lost > 0) statusBar()->showMessage(tr("Converti en calques. Filtres dynamiques impossibles à conserver, supprimés : %1").arg(lost), 8000);
    } else
        QMessageBox::information(this, tr("Imagine"), tr("Impossible de convertir cet objet dynamique en calques."));
}

void MainWindow::resetSmartTransform()
{
    Session* s = idleSession();
    const img::Layer* l = activeSmart(s);
    if (!l) return;
    // Le contenu redessiné sans lui perdrait son effet (PhotoCraft reset_transform)
    if (const img::SmartFilter* f = img::keptFilter(*l->smart)) {
        QMessageBox::warning(this, tr("Imagine"), tr("Le filtre dynamique « %1 » n'est pas pris en charge : les transformations de l'objet dynamique ne peuvent pas être réinitialisées.").arg(QString::fromStdString(f->name)));
        return;
    }
    if (l->allLocks() & (img::LockPosition | img::LockAll)) {
        QMessageBox::information(this, tr("Imagine"), tr("Impossible : la position du calque « %1 » est verrouillée.").arg(QString::fromStdString(l->name)));
        return;
    }
    // Déjà à 100 % : rien ne change, sans état d'historique (PhotoCraft)
    if (img::smartTransformIsIdentity(*l)) return;
    editLayersAside(s, tr("Mise à jour de l'objet dynamique…"), [](img::Document& d) { return img::resetSmartTransform(d.layer(d.active())); }, tr("Réinitialiser les transformations"));
}

void MainWindow::setSmartInterpolation(img::Resample method)
{
    const QPointer<Session> s = idleSession();
    const img::Layer* l = activeSmart(s);
    if (!l || s->isTransforming() || !img::canSetSmartInterpolation(*l) || l->smart->method == method) return;
    const auto source = l->smart;
    std::shared_ptr<const img::Document> contents;
    img::LinkedFileStamp stamp;
    if (!source->linkedPath.empty()) {
        const QString path = QString::fromStdString(source->linkedPath);
        QString why;
        stamp = linkedFileStamp(path);
        contents = readContents(path, &why);
        if (!contents) {
            updateProperties();
            if (!readStopped_) QMessageBox::warning(this, tr("Imagine"), tr("Le fichier lié « %1 » n'a pas pu être lu :\n%2").arg(path, why));
            return;
        }
    }
    const img::Layer* current = activeSmart(s);
    if (!current || s != idleSession() || current->smart != source) return;
    const bool set = editLayersAside(
        s, tr("Mise à jour de l'objet dynamique…"),
        [&](img::Document& d) {
            img::Layer layer = d.layer(d.active());
            if (contents && source->linkedStamp != stamp) {
                auto sm = std::make_shared<img::SmartObject>(*source);
                sm->contents = contents;
                sm->linkedStamp = stamp;
                layer.smart = std::move(sm);
            }
            if (!img::setSmartInterpolation(layer, method)) return false;
            d.layer(d.active()) = std::move(layer);
            return true;
        },
        tr("Interpolation de l'objet dynamique"));
    if (!set) updateProperties(); // annulé : la liste reprend la méthode de l'objet
}

void MainWindow::setSmartStackMode(int mode)
{
    Session* s = idleSession();
    const img::Layer* object = activeSmart(s);
    if (!object) return;
    if (mode >= 0 && object->smart->contents && img::stackFrames(*object->smart->contents).empty()) {
        QMessageBox::information(this, tr("Imagine"), tr("Le contenu de l'objet dynamique n'a aucun calque visible à combiner."));
        return;
    }
    const std::optional<img::StackStat> stat = mode < 0 ? std::nullopt : std::optional(static_cast<img::StackStat>(mode));
    editLayersAside(
        s, tr("Mise à jour de l'objet dynamique…"),
        [&](img::Document& d) {
            img::Layer& l = d.layer(d.active());
            if (l.smart->stackMode == stat) return false;
            img::SmartObject sm = *l.smart;
            sm.stackMode = stat;
            l.smart = std::make_shared<const img::SmartObject>(std::move(sm));
            img::renderSmartObject(l);
            return true;
        },
        mode < 0 ? tr("Mode d'empilement : Aucun") : tr("Rendu de la pile d'images %1").arg(stackModeNames().value(mode))); // PhotoCraft #18295
    updateActions();
}

// Un document sans calques ne reçoit pas de fichier : refusé avant tout changement (PhotoCraft #30967)
bool MainWindow::refusesPlacing(const Session* s)
{
    const img::ColorMode mode = s->doc().color.format.mode;
    if (mode != img::ColorMode::Bitmap && mode != img::ColorMode::Indexed) return false;
    auto* box = new QMessageBox(QMessageBox::Warning, tr("Imagine"),
                                mode == img::ColorMode::Bitmap ? tr("L'importation n'est pas possible dans un document en mode Bitmap.") : tr("L'importation n'est pas possible dans un document en couleurs indexées."),
                                QMessageBox::Ok, this);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->open(); // sans boucle : un dépôt se termine
    return true;
}

void MainWindow::placeFile(bool linked, const QString& given)
{
    if (!idleSession() || refusesPlacing(idleSession())) return;
    if (!linked) {
        placeFiles(given.isEmpty() ? QFileDialog::getOpenFileNames(this, tr("Importer et incorporer"), lastDir(), openFilters()) : QStringList{given});
        return;
    }
    const auto path = given.isEmpty() ? QFileDialog::getOpenFileName(this, tr("Importer et lier"), lastDir(), openFilters()) : given;
    CanvasWidget* canvas = currentCanvas();
    if (path.isEmpty() || !canvas) return;
    canvas->commitTransform();
    if (!canvas->isTransforming()) placeOne(canvas, {path}, true);
}

void MainWindow::placeFiles(const QStringList& paths)
{
    CanvasWidget* canvas = currentCanvas();
    if (paths.isEmpty() || !canvas || !idleSession() || refusesPlacing(canvas->session())) return;
    canvas->commitTransform();
    if (canvas->isTransforming()) return;
    Session* s = canvas->session();
    if (paths.size() == 1 && !s->hasPendingPlaces()) {
        placeOne(canvas, {paths.front()}, false);
        return;
    }
    // Une série n'écrase pas l'image du cadre actif. Chaque fichier forme son propre calque.
    s->queuePlaces(paths);
    placeNextFile();
}

void MainWindow::placeNextFile()
{
    if (placingFile_) return;
    QScopedValueRollback guard(placingFile_, true);
    while (auto* canvas = currentCanvas()) {
        Session* s = canvas->session();
        if (canvas->isTransforming() || idleSession() != s || !s->hasPendingPlaces()) break;
        if (s->isWholeLate()) { // l'image d'avant se calcule encore ; abandonnée, sa boîte se rouvre
            connect(s, &Session::wholeEnded, this, &MainWindow::placeNextFile, static_cast<Qt::ConnectionType>(Qt::QueuedConnection | Qt::SingleShotConnection));
            return;
        }
        // Une question de fermeture peut suivre la validation de la transformation.
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
            connect(dialog, &QDialog::finished, this, [this] { QTimer::singleShot(0, this, &MainWindow::placeNextFile); }, Qt::SingleShotConnection);
            return;
        }
        const auto next = s->takeNextPlace();
        if (next.splitPdf && queuePdfPages(s, next.path, next.artboard)) continue;
        QString error;
        placeOne(canvas, next, false, &error);
        if (!error.isEmpty()) statusBar()->showMessage(error, 10000);
    }
}

// Le dépôt sur le canevas sépare les pages avant de passer au fichier suivant (#13136).
// Dans un cadre, ou depuis la boîte Importer, le PDF reste une seule image.
bool MainWindow::queuePdfPages(Session* s, const QString& path, uint64_t artboard)
{
    if (!path.endsWith(QStringLiteral(".pdf"), Qt::CaseInsensitive)) return false;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.peek(5) != "%PDF-") return false;
    const QByteArray bytes = file.readAll();
    const int total = img::pdfPageCount(reinterpret_cast<const uint8_t*>(bytes.constData()), static_cast<size_t>(bytes.size()));
    const auto [first, count, requested] = img::pdfPageRange(total, prefs_.pdfFirstPage, prefs_.pdfLastPage);
    if (total < 2 || !count) return false; // la lecture ordinaire signale aussi les plages hors du document
    if (requested > count)
        statusBar()->showMessage(tr("La plage contient %1 pages. Seules les pages %2 à %3 seront placées (limite de %4 pages).")
                                     .arg(requested).arg(first).arg(first + count - 1).arg(count), 10000);
    for (int i = count - 1; i >= 0; --i) s->prependPlace({path, 0, false, first + i, bytes, artboard});
    return true;
}

void MainWindow::placeOne(CanvasWidget* canvas, const PendingPlace& source, bool linked, QString* failure, const PlacePose* given)
{
    const QPointer<Session> s = canvas->session();
    const auto& path = source.path;
    const auto frame = source.frame;
    QSettings().setValue(QStringLiteral("files/lastDir"), QFileInfo(path).absolutePath());
    QString why;
    bool cancelled = false;
    const auto left = [&](const QString& said) { // sans boîte : l'utilisateur vient d'annuler, ou le document a changé
        if (failure) *failure = said;
        else statusBar()->showMessage(said, 10000);
    };
    std::shared_ptr<const img::Document> c;
    if (source.page) {
        img::Document page;
        if (readPdfData(path, source.pdf, page, source.page, &why)) c = std::make_shared<const img::Document>(std::move(page));
    } else {
        c = readContents(path, &why, &cancelled); // la fenêtre répond pendant la lecture d'un gros fichier (PhotoCraft #10147)
    }
    if (cancelled) return left(tr("Importation annulée."));
    if (!c) {
        const auto message = tr("« %1 » n'a pas pu être ouvert :\n%2").arg(QFileInfo(path).fileName(), why);
        if (failure) *failure = message;
        else QMessageBox::warning(this, tr("Imagine"), message);
        return;
    }
    if (!s || currentCanvas() != canvas || idleSession() != s || s->isTransforming()) return;
    const img::Document& doc = s->doc();
    const int cw = c->width(), ch = c->height();
    const std::string name = QFileInfo(path).completeBaseName().toStdString();
    const QString fileName = source.page ? QFileInfo(path).completeBaseName() + QLatin1Char(' ') + tr("Page %1").arg(source.page) + QStringLiteral(".imagine")
                                         : QFileInfo(path).fileName();
    // Mis à l'échelle dans un autre fil lui aussi ; rien si l'attente est annulée ou si le document a changé entre-temps
    const auto place = [&](const img::Affine& pose) -> std::optional<img::Layer> {
        std::optional<img::Layer> made;
        const img::DocumentColor color = doc.color;
        const uint64_t state = s->history().currentId();
        QString error;
        if (!awaitAside(tr("Importation de « %1 »…").arg(QFileInfo(path).fileName()), [&] {
                made = img::smartLayerFromDocument(*c, name, fileName.toStdString(), img::homographyOf(pose),
                                                   linked ? QFileInfo(path).absoluteFilePath().toStdString() : std::string(),
                                                   linked ? linkedFileStamp(path) : img::LinkedFileStamp{}, &color);
            }, cancelled, error)) {
            left(cancelled ? tr("Importation annulée.") : error);
            return std::nullopt;
        }
        if (s && currentCanvas() == canvas && idleSession() == s && !s->isTransforming() && s->history().currentId() == state) return made;
        left(tr("Le document a changé pendant l'importation."));
        return std::nullopt;
    };
    // L'étape garde le fichier ; une page d'un PDF ne se dit pas
    const recorder::Op step{.kind = recorder::Kind::PlaceFile, .v = {double(linked)}, .text = QFileInfo(path).absoluteFilePath().toStdString()};
    const bool recorded = !given && !source.page;
    // Place donnée : la même image, aux échelles, à l'angle et à l'écart demandés autour du centre c
    const auto posed = [&](double k, QPointF c) -> img::Affine {
        const double w = given->width > 0 ? given->width / 100 : k, h = given->height > 0 ? given->height / 100 : k;
        const double turn = given->angle * std::numbers::pi / 180, cosine = std::cos(turn), sine = std::sin(turn);
        const double a = cosine * w, b = sine * w, m = -sine * h, d = cosine * h;
        return {a, b, m, d, c.x() + given->dx - (a * cw + m * ch) / 2, c.y() + given->dy - (b * cw + d * ch) / 2};
    };
    // L'état porte le nom de ce qui est créé (PhotoCraft #14106)
    const bool smart = linked || prefs_.alwaysCreateSmartObjectsWhenPlacing;
    const QString label = linked ? tr("Importer et lier un objet dynamique") : tr("Importer et incorporer un objet dynamique");
    // Le contenu d'un cadre est toujours un objet dynamique. Un cadre vide entièrement verrouillé
    // laisse l'image incorporée à côté, sauf si c'est un groupe qui le verrouille (PhotoCraft).
    int f = frame ? -1 : img::frameOf(doc, doc.active());
    if (frame && *frame) {
        for (int i = 0; i < doc.layerCount(); ++i)
            if (doc.layer(i).uid == *frame && doc.layer(i).frame) {
                f = i;
                break;
            }
        if (f < 0) {
            if (failure) *failure = tr("Le cadre de destination n'est plus disponible.");
            return;
        }
    }
    if (f >= 0) {
        const bool beside = !linked && (doc.layer(f).locks & img::LockAll) && img::frameContent(doc, f) < 0 && !(doc.parentOf(f) >= 0 && img::frameLocked(doc, doc.parentOf(f)));
        if (!beside) {
            if (img::frameLocked(doc, f)) {
                if (failure) *failure = tr("Le cadre est verrouillé.");
                else QMessageBox::warning(this, tr("Imagine"), tr("Le cadre est verrouillé."));
                return;
            }
            const bool filled = img::frameContent(doc, f) >= 0;
            auto pose = img::frameImagePlacement(doc, f, cw, ch, linked, prefs_.resizeImageDuringPlace);
            if (given) pose = posed(pose.a, {pose.tx + pose.a * cw / 2, pose.ty + pose.d * ch / 2});
            std::optional<img::Layer> image = place(pose);
            if (!image) return;
            s->editLayers(
                [&](img::Document& d) {
                    const int at = img::putInFrame(d, f, std::move(*image));
                    if (!linked) {
                        d.layer(at + 1).name = tr("Cadre %1").arg(QString::fromStdString(name)).toStdString();
                        d.setActive(at);
                    }
                    return true;
                },
                linked ? label : filled ? tr("Remplacer le contenu du cadre") : label);
            if (recorded) recorder::instead({step});
            return;
        }
    }
    const int dw = doc.width(), dh = doc.height();
    // Une source plus dense conserve ses dimensions physiques (#14105). Seule une image
    // encore trop grande à cette échelle est réduite pour tenir sur la page.
    const double base = doc.resolution > 0 && c->resolution > doc.resolution && std::isfinite(c->resolution) ? doc.resolution / c->resolution : 1.0;
    const double k = prefs_.resizeImageDuringPlace ? std::min({base, double(dw) / cw, double(dh) / ch}) : base;
    // Un rectangle net prime pour l'incorporation (#14102). Sinon, les deux commandes visent
    // la partie visible si la vue coupe la page sur les deux axes et n'est pas tournée (#14103).
    const bool onSelection = !given && !frame && !linked && doc.selection().sharpRect();
    const QRectF page(0, 0, dw, dh);
    QPointF center = page.center();
    if (onSelection) {
        center = QRectF(toQRect(doc.selection().bounds())).center();
    } else if (!given && !frame && std::abs(canvas->viewAngle()) <= 1e-6) {
        const auto visible = canvas->visibleDocArea().boundingRect().intersected(page);
        if (!visible.isEmpty() && visible.width() < dw && visible.height() < dh) center = visible.center();
    }
    if (source.artboard) {
        int board = 0;
        while (board < doc.layerCount() && (doc.layer(board).uid != source.artboard || !doc.layer(board).artboard)) ++board;
        if (board == doc.layerCount()) {
            if (failure) *failure = tr("Le plan de travail de destination n'est plus disponible.");
            return;
        }
        center = QRectF(toQRect(doc.layer(board).artboard->rect)).center();
    }
    const auto offset = [smart](double v) { return smart && v >= 0 ? v : std::round(v); };
    const double tx = offset(center.x() - cw * k / 2), ty = offset(center.y() - ch * k / 2);
    img::Affine pose{k, 0, 0, k, tx, ty};
    if (given) {
        pose = posed(k, center);
        if (given->angle == 0) pose.tx = offset(pose.tx), pose.ty = offset(pose.ty);
    }
    std::optional<img::Layer> placed = place(pose);
    if (!placed) return;
    if (!smart) placed->smart.reset(); // le rendu est déjà dans le mode et la profondeur du document
    s->stagePlacement(std::move(*placed), onSelection, smart ? label : tr("Importer une image"), source.artboard);
    const QRectF box(tx, ty, cw * k, ch * k);
    if (given || prefs_.skipTransformWhenPlacing || !canvas->beginTransform(CanvasWidget::TransformMode::Free, false, false, box)) {
        s->finishPlacement(true);
        if (recorded) recorder::instead({step});
    } else if (recorded) { // enregistrée avec la boîte de transformation, si elle est validée
        s->setPlacedFile(path, linked);
        recorder::drop();
    }
}

void MainWindow::openAsSmartObject(const QString& path)
{
    if (path.isEmpty()) { // un document par fichier, dans l'ordre choisi ; un fichier refusé n'arrête pas les suivants (PhotoCraft #28779)
        for (const QString& file : QFileDialog::getOpenFileNames(this, tr("Ouvrir en tant qu'objet dynamique"), lastDir(), openFilters())) {
            readStopped_ = false;
            openAsSmartObject(file);
            if (readStopped_) return; // Annuler, lui, les arrête
        }
        return;
    }
    QSettings().setValue(QStringLiteral("files/lastDir"), QFileInfo(path).absolutePath());
    QString why;
    img::Document doc;
    QFile raw(path);
    if (raw.open(QIODevice::ReadOnly) && rawio::matches(path, {}, raw.peek(65536))) {
        QStringList notes;
        QByteArray bytes;
        if (!rawio::readAside(path, bytes, why, this) || !rawio::open(path, bytes, doc, why, &notes, this, true)) {
            if (!why.isEmpty()) QMessageBox::warning(this, tr("Ouverture impossible"), why);
            return;
        }
        if (!notes.isEmpty()) statusBar()->showMessage(notes.join(QLatin1Char(' ')), 10000);
    } else {
        raw.close();
        auto c = readContents(path, &why);
        if (c && !prefs_.ignoreExifProfile) { // comme Ouvrir (PhotoCraft #204)
            img::Document tagged = *c;
            if (img::tagExifSrgb(tagged)) c = std::make_shared<const img::Document>(std::move(tagged));
        }
        if (!c) {
            if (!readStopped_) QMessageBox::warning(this, tr("Ouverture impossible"), tr("« %1 » n'a pas pu être ouvert :\n%2").arg(QFileInfo(path).fileName(), why));
            return;
        }
        // Un document de la taille du fichier, dont le seul calque est l'objet dynamique du nom du fichier
        doc = img::Document(c->width(), c->height());
        doc.resolution = c->resolution;
        // Dans le mode, la profondeur et le profil du fichier ; une image indexée, en bichromie ou multicouche, en RVB
        using img::ColorMode;
        if (const ColorMode m = c->color.format.mode; m == ColorMode::Rgb || m == ColorMode::Cmyk || m == ColorMode::Lab || m == ColorMode::Grayscale) doc.color = c->color;
        doc.guides = c->guides; // ses repères viennent avec lui (PhotoCraft #28388)
        doc.restore({img::smartLayerFromDocument(*c, QFileInfo(path).completeBaseName().toStdString(), QFileInfo(path).fileName().toStdString(), {}, {}, {}, &doc.color)}, 0);
        if (!colorui::askOpenProfile(this, QFileInfo(path).fileName(), doc)) return; // les règles de Couleurs, comme Ouvrir
    }
    auto* session = new Session(std::move(doc), tr("Ouvrir"));
    session->setUnsaved(true); // jamais enregistré : le fermer demande de l'enregistrer (PhotoCraft #29212)
    // Un document sans titre « nom-N » : le numéro après le plus grand des documents sans titre ouverts sous ce nom, sans
    // reprendre un nom pris (PhotoCraft #28389)
    const QString stem = QFileInfo(path).completeBaseName();
    QString name;
    quint64 first = 1;
    for (int i = 0; i < tabs_->count(); ++i)
        if (CanvasWidget* other = canvasAt(i); other && other->session()->path().isEmpty() && other->session()->title().startsWith(stem + QLatin1Char('-'))) {
            bool number = false;
            const quint64 n = other->session()->title().mid(stem.size() + 1).toULongLong(&number);
            if (number && n >= first && n < std::numeric_limits<quint64>::max()) first = n + 1;
        }
    for (quint64 n = first;; ++n) {
        name = QStringLiteral("%1-%2").arg(stem, QString::number(n));
        bool used = false;
        for (int i = 0; i < tabs_->count() && !used; ++i)
            if (CanvasWidget* other = canvasAt(i)) used = other->session()->title() == name;
        if (!used) break;
    }
    session->setUntitledName(name);
    addCanvas(session);
}

void MainWindow::updateLinkedContent(bool all)
{
    Session* s = idleSession();
    if (!s) return;
    QStringList paths;
    if (all) {
        for (const img::Layer& l : s->doc().layers())
            if (l.smart && !l.smart->linkedPath.empty() && !paths.contains(QString::fromStdString(l.smart->linkedPath)))
                paths << QString::fromStdString(l.smart->linkedPath);
    } else if (const img::Layer* l = activeSmart(s); l && !l->smart->linkedPath.empty()) {
        paths << QString::fromStdString(l->smart->linkedPath);
    }
    const QString label = all ? tr("Mettre à jour tous les objets dynamiques modifiés") : tr("Mettre à jour l'objet dynamique modifié"); // PhotoCraft #18466
    if (paths.isEmpty()) { // rien de lié : l'étape seule
        if (all && std::ranges::any_of(s->doc().layers(), [](const img::Layer& l) { return l.smart != nullptr; })) s->noteStep(label);
        return;
    }
    const QPointer<Session> alive(s);
    std::vector<std::tuple<std::string, std::shared_ptr<const img::Document>, img::LinkedFileStamp>> read;
    for (const QString& p : paths) {
        QString why;
        if (!QFileInfo::exists(p)) {
            QMessageBox::warning(this, tr("Imagine"), tr("Le fichier lié « %1 » est introuvable.").arg(p));
            return;
        }
        bool cancelled = false;
        const auto c = readContents(p, &why, &cancelled);
        if (cancelled) return statusBar()->showMessage(tr("Opération annulée."), 6000);
        if (!c) {
            QMessageBox::warning(this, tr("Imagine"), tr("Le fichier lié « %1 » n'a pas pu être lu :\n%2").arg(p, why));
            return;
        }
        if (!alive || idleSession() != s) return; // fermé, ou un autre document pendant la lecture
        read.emplace_back(p.toStdString(), c, linkedFileStamp(p));
    }
    editLayersAside(
        s, paths.size() == 1 ? tr("Mise à jour de l'objet dynamique…") : tr("Mise à jour des objets dynamiques…"),
        [&](img::Document& d) {
            int n = 0;
            for (const auto& [p, c, stamp] : read) n += img::relinkSmartObjects(d, p, c, stamp);
            return n > 0;
        },
        label);
}

bool MainWindow::relinkSmartObject(const QString& given)
{
    const QPointer<Session> s = idleSession();
    const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
    if (!l || (!l->smart && img::psd::cachedSmartSource(*l) != img::psd::SmartSource::Linked)) return false;
    const auto uid = l->uid;
    const QString path = given.isEmpty() ? QFileDialog::getOpenFileName(this, tr("Rééditer le lien au fichier"), lastDir(), openFilters()) : given;
    if (path.isEmpty()) return false;
    QString why;
    bool cancelled = false;
    const auto c = readContents(path, &why, &cancelled, true);
    if (cancelled) {
        statusBar()->showMessage(tr("Opération annulée."), 6000);
        return false;
    }
    if (!c) {
        QMessageBox::warning(this, tr("Imagine"), tr("« %1 » n'a pas pu être ouvert :\n%2").arg(QFileInfo(path).fileName(), why));
        return false;
    }
    if (!s || idleSession() != s || !(l = s->doc().activeLayer()) || l->uid != uid) return false;
    const std::string abs = QFileInfo(path).absoluteFilePath().toStdString(), fileName = QFileInfo(path).fileName().toStdString();
    const auto stamp = linkedFileStamp(path);
    if (!l->smart) {
        Aside end = Aside::Done;
        const bool done = editLayersAside(s, tr("Mise à jour de l'objet dynamique…"), [&](img::Document& d) { return img::psd::relinkCachedObjects(d, c, abs, fileName, stamp); },
                                          tr("Rééditer le lien au fichier"), &end);
        if (done) recorder::instead({smartFile(recorder::Op::RelinkToFile, path)});
        else if (end == Aside::Changed) statusBar()->showMessage(tr("Le document a changé pendant le calcul : rien n'est modifié."), 10000);
        else if (end == Aside::Done)
            QMessageBox::warning(this, tr("Imagine"), tr("Impossible de restituer tous les placements et filtres de cet objet. Les aperçus sont conservés."));
        return done;
    }
    const uint64_t id = l->smart->contentsId;
    const bool relinked = editLayersAside(
        s, tr("Mise à jour de l'objet dynamique…"),
        [&](img::Document& d) {
            return editInstances(
                d, id,
                [&](img::SmartObject& sm) {
                    sm.contents = c;
                    sm.raw.reset();
                    sm.pendingLink = false;
                    sm.linkedPath = abs;
                    sm.linkedStamp = stamp;
                    sm.fileName = fileName;
                },
                true);
        },
        tr("Rééditer le lien au fichier"));
    if (!relinked) return false;
    recorder::instead({smartFile(recorder::Op::RelinkToFile, path)});
    reportSkippedFilters(s, id);
    return true;
}

void MainWindow::embedLinked(bool all)
{
    Session* s = idleSession();
    if (!s) return;
    // Tous les objets liés aux mêmes fichiers que ceux choisis, copies ou non, en une étape (PhotoCraft #18182, #18460)
    std::vector<std::pair<uint64_t, std::string>> chosen;
    for (const int i : smartPick(s->doc()).smart)
        if (const auto& sm = s->doc().layer(i).smart; sm->linked()) chosen.emplace_back(sm->contentsId, sm->linkedPath);
    const QString label = all ? tr("Incorporer tous les objets dynamiques liés") : tr("Incorporer l'objet lié");
    const bool embedded = s->editLayers(
        [&](img::Document& d) {
            bool any = false;
            std::vector<img::Layer> layers = d.layers();
            for (img::Layer& x : layers) {
                if (!x.smart || !x.smart->linked()) continue;
                if (!all && std::ranges::none_of(chosen, [&](const auto& c) { return c.first == x.smart->contentsId || (!c.second.empty() && c.second == x.smart->linkedPath); })) continue;
                img::SmartObject sm = *x.smart;
                sm.pendingLink = false;
                sm.linkedPath.clear();
                x.smart = std::make_shared<const img::SmartObject>(std::move(sm));
                any = true;
            }
            if (any) d.restore(std::move(layers), d.activeOrNone(), d.selection(), false);
            return any;
        },
        label);
    // Rien de lié : l'étape seule (PhotoCraft #18459)
    if (!embedded && all && std::ranges::any_of(s->doc().layers(), [](const img::Layer& l) { return l.smart != nullptr; })) s->noteStep(label);
}

// Le nom proposé : celui du calque, avec l'extension du contenu. Un contenu vectoriel, PDF ou brut, sans extension, ou un
// calque qui porte déjà cette extension : le nom du contenu (PhotoCraft #26920)
QString MainWindow::linkedFileName(const QString& layer, const QString& contents)
{
    const QString lower = contents.toLower();
    const qsizetype cut = lower.endsWith(QLatin1String(".xcf.gz")) ? contents.size() - 7 : contents.lastIndexOf(QLatin1Char('.'));
    if (cut <= 0 || cut + 1 == contents.size()) return contents;
    const QString extension = contents.mid(cut), key = extension.mid(1).toLower();
    static const QStringList kept{QStringLiteral("svg"), QStringLiteral("svgz"), QStringLiteral("ai"),  QStringLiteral("eps"), QStringLiteral("pdf"),
                                  QStringLiteral("dng"), QStringLiteral("cr2"),  QStringLiteral("cr3"), QStringLiteral("nef"), QStringLiteral("arw"),
                                  QStringLiteral("orf"), QStringLiteral("rw2"),  QStringLiteral("raf"), QStringLiteral("pef"), QStringLiteral("srw")};
    if (kept.contains(key) || layer.endsWith(extension, Qt::CaseInsensitive)) return contents;
    QString stem = layer;
    for (QChar& c : stem)
        if (c.category() == QChar::Other_Control || QStringLiteral("<>:\"/\\|?*").contains(c)) c = QLatin1Char('_');
    if (std::ranges::all_of(stem, [](QChar c) { return c.isSpace() || c == QLatin1Char('.'); })) stem = tr("calque");
    while (stem.toUtf8().size() > 200) stem.chop(stem.back().isLowSurrogate() ? 2 : 1); // un nom de fichier tient en 255 octets
    return QString::fromStdString(img::portableDeviceName(stem.toStdString())) + extension;
}

bool MainWindow::convertToLinked(const QString& given)
{
    Session* s = idleSession();
    const img::Layer* l = activeSmart(s);
    if (!l && s) // le plus haut des objets choisis avec le calque actif (PhotoCraft #18462)
        if (const SmartPick pick = smartPick(s->doc()); pick.mixed) l = &s->doc().layer(pick.smart.back());
    if (!l || !l->smart->linkedPath.empty()) return false;
    QString name = QString::fromStdString(l->smart->fileName);
    if (name.isEmpty()) name = QStringLiteral("x.") + QLatin1String(kNative);
    if (!l->smart->raw) name = linkedFileName(QString::fromStdString(l->name), name);
    QString path = !given.isEmpty() ? given
                   : QFileDialog::getSaveFileName(this, tr("Convertir en objet lié"), lastDir() + QLatin1Char('/') + name,
                                                  tr("Imagine (*.imagine);;Photoshop (*.psd);;Format de document volumineux (*.psb);;PNG (*.png);;JPEG (*.jpg *.jpeg);;WebP (*.webp);;TIFF (*.tif *.tiff);;BMP (*.bmp)"));
    if (path.isEmpty()) return false;
    if (const QString chosen = path; QFileInfo(path).suffix().isEmpty()) {
        path += QLatin1Char('.') + QLatin1String(kNative);
        if (keepsFile(path) || !mayReplace(this, chosen, path)) return false;
    } else if (keepsFile(path)) return false;
    Session contents(*l->smart->contents, tr("Ouvrir"));
    if (!writeSessionFile(&contents, path, true)) return false;
    // Ce calque seul est lié, avec un contenu à lui : les copies qui partageaient le sien le gardent (PhotoCraft #26917)
    const uint64_t layer = l->uid;
    const std::string abs = QFileInfo(path).absoluteFilePath().toStdString(), fileName = QFileInfo(path).fileName().toStdString();
    const bool linked = s->editLayers(
        [&](img::Document& d) {
            for (int i = 0; i < d.layerCount(); ++i) {
                img::Layer& x = d.layer(i);
                if (x.uid != layer || !x.smart) continue;
                img::SmartObject sm = *x.smart;
                sm.contentsId = img::newContentsId();
                sm.raw.reset();
                sm.pendingLink = false;
                sm.linkedPath = abs;
                sm.linkedStamp = linkedFileStamp(path);
                sm.fileName = fileName;
                x.smart = std::make_shared<const img::SmartObject>(std::move(sm));
                return true;
            }
            return false;
        },
        tr("Convertir l'objet dynamique en objet lié"));
    if (linked) recorder::instead({smartFile(recorder::Op::ConvertToLinked, path)});
    return linked;
}

void MainWindow::revealLinkedFile()
{
    const img::Layer* l = activeSmart(currentSession());
    if (!l || l->smart->linkedPath.empty()) return;
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(QString::fromStdString(l->smart->linkedPath)).absolutePath()));
}

void MainWindow::refreshLinked(const QString& path, Session* except)
{
    const std::string abs = QFileInfo(path).absoluteFilePath().toStdString();
    QList<QPointer<Session>> users;
    for (int i = 0; i < tabs_->count(); ++i) {
        CanvasWidget* canvas = canvasAt(i);
        if (!canvas || canvas->session() == except || users.contains(canvas->session())) continue;
        Session* s = canvas->session();
        const bool uses = std::any_of(s->doc().layers().begin(), s->doc().layers().end(), [&](const img::Layer& l) { return l.smart && l.smart->linkedPath == abs; });
        if (uses) users << s;
    }
    if (users.isEmpty()) return;
    // Annulé : ce fichier-là compte comme vu, la veille des liens ne le reprend pas aussitôt
    const auto stamp = linkedFileStamp(path);
    const auto leave = [&](Session* s) { s->linkedFiles()[abs] = {stamp, stamp.size < 0}; };
    bool cancelled = false;
    const auto c = readContents(path, nullptr, &cancelled);
    if (cancelled) statusBar()->showMessage(tr("Opération annulée."), 6000);
    for (const QPointer<Session>& s : std::as_const(users)) {
        if (!s) continue; // fermé pendant l'attente
        Aside end = Aside::Done;
        if (c && !cancelled)
            editLayersAside(s, tr("Mise à jour de l'objet dynamique…"), [&](img::Document& d) { return img::relinkSmartObjects(d, abs, c, stamp) > 0; },
                            tr("Mettre à jour les objets dynamiques"), &end);
        if (s && (cancelled || end == Aside::Cancelled)) leave(s);
    }
}

// Une veille par document, commune à toutes ses vues. Les dates observées restent en dehors de
// l'historique pour qu'Annuler une mise à jour la laisse annulée jusqu'au prochain changement.
class MainWindow::LinkWatch final : public QObject {
    using Stamp = img::LinkedFileStamp;
    using Links = std::map<std::string, std::vector<std::pair<uint64_t, Stamp>>>;

    MainWindow* window;
    Session* session;
    QTimer timer;
    Links links;
    std::map<std::string, Stamp> unsure; // la date qu'un calque vient de prendre, le disque n'ayant pas répondu à temps
    Session::LinkedFiles& files;
    uint64_t revision = 0;
    bool running = false;

    // Les dates des fichiers, lues dans un autre fil : un partage de réseau muet ne retient la fenêtre que 100 ms
    static std::map<std::string, Stamp> stampsOf(const std::vector<std::string>& paths)
    {
        if (paths.empty()) return {};
        static auto& pool = *new QThreadPool; // à part : les calculs d'image occupent l'autre ; jamais attendu en quittant
        struct Answer {
            std::map<std::string, Stamp> stamps;
            QSemaphore ready;
        };
        const auto answer = std::make_shared<Answer>();
        pool.start([answer, paths] {
            for (const std::string& path : paths) answer->stamps[path] = linkedFileStamp(QString::fromStdString(path));
            answer->ready.release();
        });
        return answer->ready.tryAcquire(1, 100) ? std::move(answer->stamps) : std::map<std::string, Stamp>();
    }

    void collect()
    {
        Links current;
        for (const img::Layer& l : session->doc().layers())
            if (l.smart && !l.smart->linkedPath.empty()) current[l.smart->linkedPath].emplace_back(l.uid, l.smart->linkedStamp);
        if (links == current) return;
        ++revision;
        std::erase_if(files, [&](const auto& f) { return !current.contains(f.first); });
        std::erase_if(unsure, [&](const auto& f) { return !current.contains(f.first); });
        std::vector<std::string> asked;
        for (const auto& [path, layers] : current)
            if (const auto old = links.find(path); old == links.end() || (old->second.front().second != layers.front().second && files.at(path).last != layers.front().second)) asked.push_back(path);
        const auto disks = stampsOf(asked);
        for (const std::string& path : asked) {
            const Stamp taken = current.at(path).front().second;
            const auto disk = disks.find(path);
            // À l'ouverture, un fichier déjà modifié est seulement signalé. Une lecture manuelle
            // ou un enregistrement dans Imagine compte également comme une observation du fichier.
            if (!links.contains(path)) {
                if (disk == disks.end()) files[path] = {}; // la première veille l'observera
                else files[path] = {disk->second, disk->second.size < 0};
            } else if (disk == disks.end()) unsure[path] = taken;
            else if (disk->second == taken) files[path] = {taken, false};
        }
        links = std::move(current);
        if (links.empty()) timer.stop();
        else if (!timer.isActive() && window->currentSession() == session) timer.start();
    }

    bool ready() const
    {
        CanvasWidget* view = window->currentCanvas();
        return !window->asides_ && view && view->session() == session && !session->previewing() && !session->isTransforming() && !view->isStroking()
            && !view->isEditingText() && !view->isPuppetWarping() && !view->isPerspectiveWarping() && !view->contentMoveBoxUp()
            && !QApplication::activeModalWidget() && !QApplication::activePopupWidget() && !QApplication::mouseButtons();
    }

    using Stamps = std::map<std::string, Stamp>;
    void apply(const Stamps& scanned)
    {
        bool refresh = false;
        int updated = 0;
        for (const auto& [path, disk] : scanned) {
            const auto entry = files.find(path);
            if (entry == files.end()) continue; // le lien est parti pendant une attente
            auto& file = entry->second;
            const bool missing = disk.size < 0;
            refresh |= missing != file.missing;
            file.missing = missing;
            if (missing) continue; // une sauvegarde par renommage peut laisser le fichier absent un instant
            if (const auto it = unsure.find(path); it != unsure.end()) {
                if (it->second == disk) file.last = disk;
                unsure.erase(it);
            }
            const auto before = file.last;
            refresh |= before.size < 0;
            if (before.size < 0 || before == disk) {
                file.last = disk;
                continue;
            }

            // Une écriture inachevée ne doit ni ouvrir de boîte ni être retentée toutes les deux secondes.
            QString error;
            // L'importation d'un PDF peut traiter des événements pendant le rendu de ses pages.
            const auto at = revision;
            const QPointer<LinkWatch> alive(this);
            bool cancelled = false;
            const auto contents = window->readContents(QString::fromStdString(path), &error, &cancelled);
            if (!alive || at != revision || !ready()) return;
            file.last = disk; // annulé aussi : reproposé au prochain changement du fichier seulement
            if (cancelled) window->statusBar()->showMessage(MainWindow::tr("Opération annulée."), 6000);
            if (!contents || cancelled) {
                refresh = true;
                continue;
            }
            int n = 0;
            Aside end = Aside::Done;
            const bool changed = window->editLayersAside(session, MainWindow::tr("Mise à jour de l'objet dynamique…"),
                                                         [&](img::Document& doc) { return (n = img::relinkSmartObjects(doc, path, contents, disk)) > 0; },
                                                         MainWindow::tr("Mettre à jour les objets dynamiques"), &end); // mise à jour automatique (PhotoCraft #14117)
            if (!alive) return;
            if (changed) updated += n;
            if (const auto kept = files.find(path); end == Aside::Changed && kept != files.end() && kept->second.last == disk) kept->second.last = before; // repris à la prochaine veille
        }
        if (refresh) {
            window->layersPanel_->refresh();
            window->updateStatus();
        }
        if (updated) window->statusBar()->showMessage(MainWindow::tr("Objets dynamiques liés mis à jour après modification du fichier : %1").arg(updated), 5000);
    }

    void scan()
    {
        if (running || links.empty() || !ready()) return;
        running = true;
        auto stamps = std::make_shared<Stamps>();
        for (const auto& [path, layers] : links) stamps->try_emplace(path);
        auto* watcher = new QFutureWatcher<void>(this);
        connect(watcher, &QFutureWatcher<void>::finished, this, [this, watcher, stamps, at = revision] {
            watcher->deleteLater();
            const QPointer<LinkWatch> alive(this);
            if (at == revision && ready()) apply(*stamps);
            if (alive) running = false;
        });
        auto job = std::make_shared<QPromise<void>>();
        job->start();
        watcher->setFuture(job->future());
        QThreadPool::globalInstance()->start(img::withColorSettings([job, stamps] {
            for (auto& [path, stamp] : *stamps) stamp = linkedFileStamp(QString::fromStdString(path));
            job->finish();
        }));
    }

public:
    LinkWatch(MainWindow* w, Session* s) : QObject(s), window(w), session(s), files(s->linkedFiles())
    {
        timer.setInterval(2000);
        connect(&timer, &QTimer::timeout, this, &LinkWatch::scan);
        connect(s, &Session::layersChanged, this, &LinkWatch::collect);
        connect(w->tabs_, &QTabWidget::currentChanged, this, [this] {
            if (links.empty() || window->currentSession() != session) timer.stop();
            else {
                timer.start();
                scan();
            }
        });
        connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
            if (state == Qt::ApplicationActive) scan();
        });
        collect();
    }
};

void MainWindow::watchLinks(Session* session)
{
    new LinkWatch(this, session);
}

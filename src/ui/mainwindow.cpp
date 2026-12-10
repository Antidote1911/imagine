#include "mainwindow.h"

#include "canvaswidget.h"
#include "colorpanel.h"
#include "colorwell.h"
#include "historypanel.h"
#include "layerspanel.h"
#include "optionsbar.h"
#include "session.h"
#include "theme.h"
#include "toolbox.h"

#include <DockAreaWidget.h>
#include <DockManager.h>
#include <DockWidget.h>

#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QImageReader>
#include <QImageWriter>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QSettings>
#include <QShortcut>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTabWidget>

namespace {
// Formats d'enregistrement : tous aplatis (le format à calques d'Imagine reste à faire, voir todo.md).
const char* kSaveFilters = QT_TRANSLATE_NOOP("MainWindow", "PNG (*.png);;JPEG (*.jpg *.jpeg);;WebP (*.webp);;TIFF (*.tif *.tiff);;BMP (*.bmp)");
constexpr int kMaxSide = 30000;
constexpr int kLayoutVersion = 2; // à augmenter quand les panneaux changent : l'ancienne disposition est ignorée

// Arborescence des menus de Photoshop, en français (tools/gen_menus.py).
struct MenuEntry {
    const char *path, *label, *shortcut, *id;
};
const MenuEntry kMenus[] = {
#include "menucatalog.inc"
};

QWidget* notYet()
{
    auto* l = new QLabel(QCoreApplication::translate("MainWindow", "Pas encore disponible"));
    l->setAlignment(Qt::AlignCenter);
    l->setEnabled(false);
    return l;
}
} // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("Imagine"));
    resize(1500, 920);
    setAcceptDrops(true);

    // Qt Advanced Docking System : configuration globale, avant le gestionnaire (comme Hydra64 et DollyDbg).
    using DM = ads::CDockManager;
    DM::setConfigFlags(DM::DefaultOpaqueConfig);
    DM::setConfigFlag(DM::DockAreaHasUndockButton, false);
    DM::setConfigFlag(DM::ActiveTabHasCloseButton, false);
    DM::setConfigFlag(DM::DockAreaDynamicTabsMenuButtonVisibility, true);
    DM::setConfigFlag(DM::FloatingContainerHasWidgetTitle, true);
    DM::setConfigFlag(DM::FocusHighlighting, false);
    DM::setConfigFlag(DM::DockAreaHideDisabledButtons, true);
    // Sous X11, une fenêtre flottante déplacée par la barre du gestionnaire de fenêtres ne montre pas les
    // repères d'ancrage : la barre dessinée par ADS gère elle-même le déplacement.
    if (QGuiApplication::platformName() == QLatin1String("xcb")) DM::setConfigFlag(DM::FloatingContainerForceQWidgetTitleBar, true);
    DM::setAutoHideConfigFlags(DM::DefaultAutoHideConfig);
    dm_ = new DM(this);
    dm_->setStyleSheet(dm_->styleSheet() + theme::dockStyleSheet());

    createBars();
    createDocks();
    createMenus();

    // Barre d'état comme au bas d'une fenêtre de document de Photoshop : zoom, puis informations
    zoomLabel_ = new QLabel;
    infoLabel_ = new QLabel;
    statusBar()->addWidget(zoomLabel_);
    statusBar()->addWidget(infoLabel_);

    QSettings settings;
    restoreGeometry(settings.value(QStringLiteral("window/geometry")).toByteArray());
    if (settings.value(QStringLiteral("window/layoutVersion")).toInt() == kLayoutVersion) {
        const QByteArray layout = settings.value(QStringLiteral("window/docks")).toByteArray();
        if (!layout.isEmpty()) dm_->restoreState(layout);
    }
    currentChanged();
}

MainWindow::~MainWindow() = default;

// ---------------------------------------------------------------- construction

void MainWindow::createBars()
{
    optionsBar_ = new OptionsBar(&tools_);
    addToolBar(Qt::TopToolBarArea, optionsBar_);
    toolBox_ = new ToolBox(&tools_);
    addToolBar(Qt::LeftToolBarArea, toolBox_);

    connect(toolBox_, &ToolBox::toolSelected, this, &MainWindow::setTool);
    connect(toolBox_->colorWell(), &ColorWell::changed, this, &MainWindow::colorsChanged);
    connect(optionsBar_, &OptionsBar::changed, this, &MainWindow::brushChanged);
    connect(optionsBar_, &OptionsBar::zoomActualRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->zoomActual();
    });
    connect(optionsBar_, &OptionsBar::fitOnScreenRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->fitToWindow();
    });

    // Raccourcis des outils : la lettre prend l'outil du groupe, Maj + lettre passe au suivant.
    QSet<char> keys;
    for (const auto& group : toolGroups())
        for (Tool t : group)
            if (toolInfo(t).done && toolInfo(t).key) keys.insert(toolInfo(t).key);
    for (char key : std::as_const(keys)) {
        connect(new QShortcut(QKeySequence(QString(QLatin1Char(key))), this), &QShortcut::activated, this, [this, key] { toolBox_->selectByKey(key, false); });
        connect(new QShortcut(QKeySequence(QStringLiteral("Shift+%1").arg(QLatin1Char(key))), this), &QShortcut::activated, this,
                [this, key] { toolBox_->selectByKey(key, true); });
    }
    // Autres raccourcis de Photoshop sans commande de menu
    const auto key = [this](const char* sequence, std::function<void()> run) {
        connect(new QShortcut(QKeySequence(QLatin1String(sequence)), this), &QShortcut::activated, this, run);
    };
    key("X", [this] {
        std::swap(tools_.foreground, tools_.background);
        colorsChanged();
    });
    key("D", [this] {
        tools_.foreground = Qt::black;
        tools_.background = Qt::white;
        colorsChanged();
    });
    key("[", [this] { resizeBrush(1 / 1.15); });
    key("]", [this] { resizeBrush(1.15); });
}

void MainWindow::createDocks()
{
    // Zone centrale : les documents en onglets, ou un message d'accueil quand rien n'est ouvert.
    tabs_ = new QTabWidget;
    tabs_->setDocumentMode(true);
    tabs_->setTabsClosable(true);
    tabs_->setMovable(true);
    auto* welcome = new QLabel(tr("Créez un document (Ctrl+N), ouvrez une image (Ctrl+O)\nou déposez un fichier dans la fenêtre."));
    welcome->setAlignment(Qt::AlignCenter);
    welcome->setEnabled(false);
    center_ = new QStackedWidget;
    center_->addWidget(welcome);
    center_->addWidget(tabs_);
    connect(tabs_, &QTabWidget::currentChanged, this, &MainWindow::currentChanged);
    connect(tabs_, &QTabWidget::tabCloseRequested, this, &MainWindow::closeTab);

    auto* central = new ads::CDockWidget(dm_, tr("Documents"));
    central->setObjectName(QStringLiteral("documents"));
    central->setWidget(center_, ads::CDockWidget::ForceNoScrollArea);
    central->setFeature(ads::CDockWidget::NoTab, true);
    dm_->setCentralWidget(central);

    const auto dock = [this](const char* id, const QString& title, QWidget* content) {
        auto* d = new ads::CDockWidget(dm_, title);
        d->setObjectName(QLatin1String(id));
        d->setWidget(content, ads::CDockWidget::ForceNoScrollArea);
        d->setMinimumSizeHintMode(ads::CDockWidget::MinimumSizeHintFromContentMinimumSize);
        content->setMinimumSize(std::max(content->minimumWidth(), 250), std::max(content->minimumHeight(), 100));
        docks_.insert(QLatin1String(id), d);
        return d;
    };
    colorPanel_ = new ColorPanel(&tools_);
    auto* swatches = new SwatchesPanel(&tools_);
    layersPanel_ = new LayersPanel;
    historyPanel_ = new HistoryPanel;
    propertiesLabel_ = new QLabel;
    propertiesLabel_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    propertiesLabel_->setMargin(10);

    // Espace de travail « Les indispensables » : trois groupes empilés à droite, Historique replié sur le bord.
    ads::CDockAreaWidget* top = dm_->addDockWidget(ads::RightDockWidgetArea, dock("color", tr("Couleur"), colorPanel_));
    dm_->addDockWidgetTabToArea(dock("swatches", tr("Nuancier"), swatches), top);
    dm_->addDockWidgetTabToArea(dock("gradients", tr("Dégradés"), notYet()), top);
    dm_->addDockWidgetTabToArea(dock("patterns", tr("Motifs"), notYet()), top);
    ads::CDockAreaWidget* middle = dm_->addDockWidget(ads::BottomDockWidgetArea, dock("properties", tr("Propriétés"), propertiesLabel_), top);
    dm_->addDockWidgetTabToArea(dock("adjustments", tr("Réglages"), notYet()), middle);
    ads::CDockAreaWidget* bottom = dm_->addDockWidget(ads::BottomDockWidgetArea, dock("layers", tr("Calques"), layersPanel_), middle);
    dm_->addDockWidgetTabToArea(dock("channels", tr("Couches"), notYet()), bottom);
    dm_->addDockWidgetTabToArea(dock("paths", tr("Tracés"), notYet()), bottom);
    dm_->addAutoHideDockWidget(ads::SideBarRight, dock("history", tr("Historique"), historyPanel_));
    for (const char* front : {"color", "properties", "layers"}) docks_[QLatin1String(front)]->setAsCurrentTab();

    connect(colorPanel_, &ColorPanel::changed, this, &MainWindow::colorsChanged);
    connect(swatches, &SwatchesPanel::changed, this, &MainWindow::colorsChanged);
}

QHash<QString, MainWindow::Handler> MainWindow::handlers()
{
    const auto onSession = [this](void (Session::*slot)()) {
        return [this, slot] {
            CanvasWidget* c = currentCanvas();
            if (c && !c->isStroking()) (c->session()->*slot)();
        };
    };
    const auto onCanvas = [this](std::function<void(CanvasWidget*)> run) {
        return [this, run] {
            if (CanvasWidget* c = currentCanvas()) run(c);
        };
    };
    return {
        {QStringLiteral("file.new"), {[this] { newDialog(); }, false}},
        {QStringLiteral("file.open"), {[this] { openDialog(); }, false}},
        {QStringLiteral("file.close"), {[this] { closeTab(tabs_->currentIndex()); }}},
        {QStringLiteral("file.closeAll"), {[this] { closeAll(); }}},
        {QStringLiteral("file.save"), {[this] { save(currentCanvas()); }}},
        {QStringLiteral("file.saveAs"), {[this] { saveAs(currentCanvas()); }}},
        {QStringLiteral("file.exit"), {[this] { close(); }, false}},
        {QStringLiteral("edit.undo"), {onSession(&Session::undo)}},
        {QStringLiteral("edit.redo"), {onSession(&Session::redo)}},
        {QStringLiteral("layer.new.layer"), {onSession(&Session::addLayer)}},
        {QStringLiteral("layer.new.layerViaCopy"), {onSession(&Session::duplicateLayer)}},
        {QStringLiteral("layer.duplicate"), {onSession(&Session::duplicateLayer)}},
        {QStringLiteral("layer.delete"), {onSession(&Session::removeLayer)}},
        {QStringLiteral("layer.arrange.bringToFront"), {onSession(&Session::moveLayerToFront)}},
        {QStringLiteral("layer.arrange.bringForward"), {onSession(&Session::moveLayerUp)}},
        {QStringLiteral("layer.arrange.sendBackward"), {onSession(&Session::moveLayerDown)}},
        {QStringLiteral("layer.arrange.sendToBack"), {onSession(&Session::moveLayerToBack)}},
        {QStringLiteral("layer.mergeLayers"), {onSession(&Session::mergeDown)}},
        {QStringLiteral("layer.flattenImage"), {onSession(&Session::flatten)}},
        {QStringLiteral("view.zoomIn"), {onCanvas([](CanvasWidget* c) { c->zoomBy(1.25); })}},
        {QStringLiteral("view.zoomOut"), {onCanvas([](CanvasWidget* c) { c->zoomBy(0.8); })}},
        {QStringLiteral("view.fitOnScreen"), {onCanvas([](CanvasWidget* c) { c->fitToWindow(); })}},
        {QStringLiteral("view.actualPixels"), {onCanvas([](CanvasWidget* c) { c->zoomActual(); })}},
        {QStringLiteral("view.twoHundredPercent"), {onCanvas([](CanvasWidget* c) { c->zoomTo(2, c->rect().center()); })}},
    };
}

void MainWindow::createMenus()
{
    const QHash<QString, Handler> known = handlers();
    // Le catalogue ne donne pas de raccourci à ces commandes ; ce sont ceux de Photoshop.
    const QHash<QString, QString> extraKeys{{QStringLiteral("edit.undo"), QStringLiteral("Ctrl+Z")},
                                            {QStringLiteral("edit.redo"), QStringLiteral("Ctrl+Shift+Z")},
                                            {QStringLiteral("file.exit"), QStringLiteral("Ctrl+Q")}};
    // Commandes « Fenêtre » qui affichent un panneau existant
    const QHash<QString, QAction*> panels{
        {QStringLiteral("window.panel.color"), docks_[QStringLiteral("color")]->toggleViewAction()},
        {QStringLiteral("window.panel.swatches"), docks_[QStringLiteral("swatches")]->toggleViewAction()},
        {QStringLiteral("window.panel.gradients"), docks_[QStringLiteral("gradients")]->toggleViewAction()},
        {QStringLiteral("window.panel.patterns"), docks_[QStringLiteral("patterns")]->toggleViewAction()},
        {QStringLiteral("window.panel.properties"), docks_[QStringLiteral("properties")]->toggleViewAction()},
        {QStringLiteral("window.panel.adjustments"), docks_[QStringLiteral("adjustments")]->toggleViewAction()},
        {QStringLiteral("window.panel.layers"), docks_[QStringLiteral("layers")]->toggleViewAction()},
        {QStringLiteral("window.panel.channels"), docks_[QStringLiteral("channels")]->toggleViewAction()},
        {QStringLiteral("window.panel.paths"), docks_[QStringLiteral("paths")]->toggleViewAction()},
        {QStringLiteral("window.panel.history"), docks_[QStringLiteral("history")]->toggleViewAction()},
        {QStringLiteral("window.panel.options"), optionsBar_->toggleViewAction()},
        {QStringLiteral("window.panel.tools"), toolBox_->toggleViewAction()},
    };

    QHash<QString, QMenu*> menus;
    const auto menuFor = [&](const QString& path) {
        QMenu* menu = nullptr;
        QString sofar;
        for (const QString& part : path.split(QLatin1Char('/'))) {
            sofar += QLatin1Char('/') + part;
            QMenu*& slot = menus[sofar];
            if (!slot) slot = menu ? menu->addMenu(part) : menuBar()->addMenu(part);
            menu = slot;
        }
        return menu;
    };

    for (const MenuEntry& e : kMenus) {
        QMenu* menu = menuFor(QString::fromUtf8(e.path));
        if (qstrcmp(e.label, "---") == 0) {
            menu->addSeparator();
            continue;
        }
        const QString id = QLatin1String(e.id), label = QString::fromUtf8(e.label);
        QString keys = extraKeys.value(id, QLatin1String(e.shortcut));
        if (QAction* panel = panels.value(id)) {
            panel->setText(label);
            if (!keys.isEmpty()) panel->setShortcut(QKeySequence(keys));
            menu->addAction(panel);
            commands_.insert(id, panel);
            continue;
        }
        QAction* a = menu->addAction(label);
        commands_.insert(id, a);
        const auto h = known.constFind(id);
        if (h == known.constEnd()) {
            a->setEnabled(false); // commande de Photoshop pas encore faite
            // Son raccourci est montré mais pas actif : la touche reste libre pour le reste de l'interface.
            if (!keys.isEmpty()) a->setText(label + QLatin1Char('\t') + QKeySequence(keys).toString(QKeySequence::NativeText));
            continue;
        }
        if (!keys.isEmpty()) a->setShortcut(QKeySequence(keys));
        connect(a, &QAction::triggered, this, h->run);
        if (h->needsDocument) documentActions_ << a;
    }

    QMenu* help = menuBar()->addMenu(tr("Aide"));
    help->addAction(tr("A propos d'Imagine…"), this, [this] {
        QMessageBox::about(this, tr("A propos d'Imagine"),
                           tr("Imagine %1\n\nEditeur d'images à calques, en C++ et Qt.").arg(QApplication::applicationVersion()));
    });
}

void MainWindow::setTool(Tool tool)
{
    if (!toolInfo(tool).done) return;
    tools_.tool = tool;
    toolBox_->setCurrent(tool);
    optionsBar_->refresh();
    if (CanvasWidget* c = currentCanvas()) c->toolChanged();
}

void MainWindow::colorsChanged()
{
    toolBox_->colorWell()->update();
    colorPanel_->refresh();
}

void MainWindow::brushChanged()
{
    if (CanvasWidget* c = currentCanvas()) c->toolChanged();
}

void MainWindow::resizeBrush(double factor)
{
    if (!tools_.painting()) return;
    float& size = tools_.activeBrush().size;
    const double scaled = size * factor;
    // Au moins un pixel de variation, pour que les petites tailles bougent aussi
    const double stepped = factor > 1 ? std::max(scaled, size + 1.0) : std::min(scaled, size - 1.0);
    size = static_cast<float>(std::clamp(stepped, 1.0, 5000.0));
    optionsBar_->refresh();
    brushChanged();
}

// ---------------------------------------------------------------- documents

CanvasWidget* MainWindow::currentCanvas() const
{
    return qobject_cast<CanvasWidget*>(tabs_->currentWidget());
}

Session* MainWindow::currentSession() const
{
    CanvasWidget* c = currentCanvas();
    return c ? c->session() : nullptr;
}

CanvasWidget* MainWindow::addCanvas(Session* session)
{
    auto* canvas = new CanvasWidget(session, &tools_);
    session->setParent(canvas);
    connect(session, &Session::titleChanged, this, [this, canvas] { updateTabTitle(canvas); });
    connect(session, &Session::historyChanged, this, &MainWindow::updateActions);
    connect(session, &Session::layersChanged, this, [this, canvas] { updateTabTitle(canvas); });
    connect(canvas, &CanvasWidget::zoomChanged, this, [this, canvas] {
        updateTabTitle(canvas);
        updateStatus();
    });
    connect(canvas, &CanvasWidget::message, this, [this](const QString& text) { statusBar()->showMessage(text, 5000); });
    connect(canvas, &CanvasWidget::colorPicked, this, [this](const QColor& c) {
        tools_.foreground = c;
        colorsChanged();
    });
    tabs_->setCurrentIndex(tabs_->addTab(canvas, QString()));
    updateTabTitle(canvas);
    return canvas;
}

CanvasWidget* MainWindow::newDocument(int width, int height, bool whiteBackground)
{
    img::Document doc(width, height);
    if (whiteBackground) {
        doc.addLayer(tr("Arrière-plan").toStdString());
        doc.layer(0).pixels.fill({255, 255, 255, 255});
    }
    doc.addLayer(tr("Calque 1").toStdString());
    auto* session = new Session(std::move(doc), tr("Nouveau"));
    session->setUntitledName(tr("Sans titre %1").arg(++untitledCounter_));
    return addCanvas(session);
}

bool MainWindow::openFile(const QString& path)
{
    QImageReader reader(path);
    reader.setAutoTransform(true); // orientation EXIF
    const QImage image = reader.read();
    if (image.isNull()) {
        QMessageBox::warning(this, tr("Ouverture impossible"),
                             tr("« %1 » n'a pas pu être ouvert :\n%2").arg(QFileInfo(path).fileName(), reader.errorString()));
        return false;
    }
    auto* session = new Session(Session::documentFromImage(image, tr("Arrière-plan")), tr("Ouvrir"));
    session->markSaved(path);
    addCanvas(session);
    QSettings().setValue(QStringLiteral("files/lastDir"), QFileInfo(path).absolutePath());
    return true;
}

void MainWindow::newDialog()
{
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Nouveau document"));
    auto* form = new QFormLayout(&dlg);
    auto* w = new QSpinBox;
    auto* h = new QSpinBox;
    for (QSpinBox* s : {w, h}) {
        s->setRange(1, kMaxSide);
        s->setSuffix(tr(" px"));
    }
    QSettings settings;
    w->setValue(settings.value(QStringLiteral("new/width"), 1920).toInt());
    h->setValue(settings.value(QStringLiteral("new/height"), 1080).toInt());
    auto* white = new QCheckBox(tr("Fond blanc"));
    white->setChecked(settings.value(QStringLiteral("new/white"), true).toBool());
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(tr("Largeur"), w);
    form->addRow(tr("Hauteur"), h);
    form->addRow(QString(), white);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return;
    settings.setValue(QStringLiteral("new/width"), w->value());
    settings.setValue(QStringLiteral("new/height"), h->value());
    settings.setValue(QStringLiteral("new/white"), white->isChecked());
    newDocument(w->value(), h->value(), white->isChecked());
}

void MainWindow::openDialog()
{
    QStringList patterns;
    for (const QByteArray& f : QImageReader::supportedImageFormats()) patterns << QStringLiteral("*.") + QString::fromLatin1(f);
    const QString dir = QSettings().value(QStringLiteral("files/lastDir")).toString();
    const QStringList paths = QFileDialog::getOpenFileNames(this, tr("Ouvrir"), dir,
                                                            tr("Images (%1);;Tous les fichiers (*)").arg(patterns.join(QLatin1Char(' '))));
    for (const QString& p : paths) openFile(p);
}

bool MainWindow::writeFile(CanvasWidget* canvas, const QString& path)
{
    Session* s = canvas->session();
    QImage image = s->render();
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == QLatin1String("jpg") || suffix == QLatin1String("jpeg") || suffix == QLatin1String("bmp")) {
        // Formats sans transparence : fond blanc
        QImage opaque(image.size(), QImage::Format_RGB32);
        opaque.fill(Qt::white);
        QPainter(&opaque).drawImage(0, 0, image);
        image = opaque;
    } else {
        image = image.convertToFormat(QImage::Format_RGBA8888);
    }
    QImageWriter writer(path);
    if (suffix == QLatin1String("jpg") || suffix == QLatin1String("jpeg")) writer.setQuality(92);
    if (!writer.write(image)) {
        QMessageBox::warning(this, tr("Enregistrement impossible"),
                             tr("« %1 » n'a pas pu être enregistré :\n%2").arg(QFileInfo(path).fileName(), writer.errorString()));
        return false;
    }
    const bool flattened = s->doc().layerCount() > 1;
    s->markSaved(path);
    statusBar()->showMessage(flattened ? tr("Enregistré (image aplatie : ce format ne garde pas les calques).") : tr("Enregistré."), 6000);
    return true;
}

bool MainWindow::save(CanvasWidget* canvas)
{
    if (!canvas) return false;
    const QString path = canvas->session()->path();
    if (path.isEmpty() || !QImageWriter::supportedImageFormats().contains(QFileInfo(path).suffix().toLower().toLatin1()))
        return saveAs(canvas);
    return writeFile(canvas, path);
}

bool MainWindow::saveAs(CanvasWidget* canvas)
{
    if (!canvas) return false;
    Session* s = canvas->session();
    QString start = s->path();
    if (start.isEmpty()) start = QSettings().value(QStringLiteral("files/lastDir")).toString() + QLatin1Char('/') + s->title() + QStringLiteral(".png");
    QString path = QFileDialog::getSaveFileName(this, tr("Enregistrer sous"), start, tr(kSaveFilters));
    if (path.isEmpty()) return false;
    if (QFileInfo(path).suffix().isEmpty()) path += QStringLiteral(".png");
    QSettings().setValue(QStringLiteral("files/lastDir"), QFileInfo(path).absolutePath());
    return writeFile(canvas, path);
}

bool MainWindow::closeTab(int index)
{
    auto* canvas = qobject_cast<CanvasWidget*>(tabs_->widget(index));
    if (!canvas) return true;
    if (canvas->session()->isModified()) {
        tabs_->setCurrentIndex(index);
        const auto answer = QMessageBox::question(this, tr("Fermer le document"),
                                                  tr("Enregistrer les modifications de « %1 » ?").arg(canvas->session()->title()),
                                                  QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
        if (answer == QMessageBox::Cancel) return false;
        if (answer == QMessageBox::Save && !save(canvas)) return false;
    }
    tabs_->removeTab(index);
    canvas->deleteLater();
    return true;
}

// ---------------------------------------------------------------- état de l'interface

bool MainWindow::closeAll()
{
    while (tabs_->count() > 0)
        if (!closeTab(tabs_->count() - 1)) return false;
    return true;
}

void MainWindow::currentChanged()
{
    Session* s = currentSession();
    center_->setCurrentIndex(tabs_->count() > 0 ? 1 : 0);
    layersPanel_->setSession(s);
    historyPanel_->setSession(s);
    propertiesLabel_->setText(s ? tr("Document\n\nZone de travail\nL : %1 px\nH : %2 px\n\nMode : Couleurs RVB, 8 bits/couche").arg(s->doc().width()).arg(s->doc().height())
                                : tr("Aucune propriété"));
    if (CanvasWidget* c = currentCanvas()) c->toolChanged();
    updateStatus();
    updateActions();
}

void MainWindow::updateActions()
{
    Session* s = currentSession();
    for (QAction* a : std::as_const(documentActions_)) a->setEnabled(s != nullptr);
    commands_[QStringLiteral("edit.undo")]->setEnabled(s && s->history().canUndo());
    commands_[QStringLiteral("edit.redo")]->setEnabled(s && s->history().canRedo());
}

// Onglet comme dans Photoshop : « photo.jpg @ 33,3 % (Calque 1, RVB/8) * »
void MainWindow::updateTabTitle(CanvasWidget* canvas)
{
    const int i = tabs_->indexOf(canvas);
    if (i < 0) return;
    Session* s = canvas->session();
    const img::Layer* layer = s->doc().activeLayer();
    QString zoom = QLocale().toString(canvas->zoom() * 100, 'f', 1);
    if (zoom.endsWith(QLocale().decimalPoint() + QLatin1Char('0'))) zoom.chop(2);
    tabs_->setTabText(i, tr("%1 @ %2 % (%3, RVB/8)%4")
                             .arg(s->title(), zoom, layer ? QString::fromStdString(layer->name) : QString(), s->isModified() ? QStringLiteral(" *") : QString()));
    tabs_->setTabToolTip(i, s->path());
}

void MainWindow::updateStatus()
{
    CanvasWidget* c = currentCanvas();
    zoomLabel_->setText(c ? tr("%1 %").arg(QLocale().toString(c->zoom() * 100, 'f', 2)) : QString());
    infoLabel_->setText(c ? tr("%1 px x %2 px").arg(c->session()->doc().width()).arg(c->session()->doc().height()) : QString());
}

// ---------------------------------------------------------------- fenêtre

void MainWindow::closeEvent(QCloseEvent* e)
{
    if (!closeAll()) {
        e->ignore();
        return;
    }
    QSettings settings;
    settings.setValue(QStringLiteral("window/layoutVersion"), kLayoutVersion);
    settings.setValue(QStringLiteral("window/geometry"), saveGeometry());
    settings.setValue(QStringLiteral("window/docks"), dm_->saveState());
    e->accept();
}

void MainWindow::dragEnterEvent(QDragEnterEvent* e)
{
    if (e->mimeData()->hasUrls()) e->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* e)
{
    for (const QUrl& url : e->mimeData()->urls())
        if (url.isLocalFile()) openFile(url.toLocalFile());
    e->acceptProposedAction();
}

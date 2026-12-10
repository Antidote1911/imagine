#include "mainwindow.h"

#include "core/history.h"

#include "shortcutsdialog.h"

#include "blendcombo.h"
#include "canvaswidget.h"
#include "colorpanel.h"
#include "colorwell.h"
#include "glview.h"
#include "imagedialogs.h"
#include "core/fileformat.h"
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
#include <QClipboard>
#include <QColorDialog>
#include <QComboBox>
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
#include <QOpenGLWidget>
#include <QPainter>
#include <QRegularExpression>
#include <QSettings>
#include <QShortcut>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QStatusBar>
#include <QTabWidget>

namespace {
// Formats d'enregistrement : le format d'Imagine garde les calques, les autres enregistrent l'image aplatie.
const char* kNativeSuffix = "imagine";
const char* kOriginMime = "application/x-imagine-origin"; // position d'une copie dans son document, pour « Coller en place »
const char* kSaveFilters = QT_TRANSLATE_NOOP(
    "MainWindow", "Imagine (*.imagine);;PNG (*.png);;JPEG (*.jpg *.jpeg);;WebP (*.webp);;TIFF (*.tif *.tiff);;BMP (*.bmp)");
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

    // Une fenêtre qui reçoit son premier widget OpenGL après son affichage est recréée (elle clignote) :
    // ce widget vide lui donne dès le départ le bon type de surface.
    if (GlView::available()) {
        auto* warm = new QOpenGLWidget(this);
        warm->setGeometry(0, 0, 0, 0);
        warm->hide();
    }

    prefs_ = Preferences::load();
    createBars();
    createDocks();
    createMenus();
    applyPreferences();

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
    connect(QApplication::clipboard(), &QClipboard::dataChanged, this, &MainWindow::updateActions);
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
    connect(optionsBar_, &OptionsBar::transformEdited, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->update();
    });
    connect(optionsBar_, &OptionsBar::transformCommitRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->commitTransform();
    });
    connect(optionsBar_, &OptionsBar::transformCancelRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->cancelTransform();
    });
    connect(optionsBar_, &OptionsBar::cropCommitRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->commitCrop();
    });
    connect(optionsBar_, &OptionsBar::cropCancelRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->cancelCrop();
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
    key("Alt+Backspace", [this] { fillWith(tools_.foreground); });
    key("Ctrl+Backspace", [this] { fillWith(tools_.background); });
    key("Shift+Backspace", [this] { fillDialog(); });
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
    QHash<QString, Handler> h{
        {QStringLiteral("file.new"), {[this] { newDialog(); }, false}},
        {QStringLiteral("file.open"), {[this] { openDialog(); }, false}},
        {QStringLiteral("file.close"), {[this] { closeTab(tabs_->currentIndex()); }}},
        {QStringLiteral("file.closeAll"), {[this] { closeAll(); }}},
        {QStringLiteral("file.save"), {[this] { save(currentCanvas()); }}},
        {QStringLiteral("file.saveAs"), {[this] { saveAs(currentCanvas()); }}},
        {QStringLiteral("file.exit"), {[this] { close(); }, false}},
        {QStringLiteral("edit.undo"), {onSession(&Session::undo)}},
        {QStringLiteral("edit.redo"), {onSession(&Session::redo)}},
        {QStringLiteral("edit.cut"), {[this] { cut(); }}},
        {QStringLiteral("edit.copy"), {[this] { copy(false); }}},
        {QStringLiteral("edit.copyMerged"), {[this] { copy(true); }}},
        {QStringLiteral("edit.paste"), {[this] { paste(false); }}},
        {QStringLiteral("edit.pasteSpecial.pasteInPlace"), {[this] { paste(true); }}},
        {QStringLiteral("edit.clear"), {[this] {
             Session* s = currentSession();
             if (s && !currentCanvas()->isStroking() && canPaint(s)) s->clearSelected(tr("Effacer"), toRgba8(tools_.background));
         }}},
        {QStringLiteral("edit.fill"), {[this] { fillDialog(); }}},
        {QStringLiteral("image.imageRotation.180"), {[this] { if (Session* s = idleSession()) s->turn(img::Turn::Rotate180); }}},
        {QStringLiteral("image.imageRotation.90cw"), {[this] { if (Session* s = idleSession()) s->turn(img::Turn::Rotate90Cw); }}},
        {QStringLiteral("image.imageRotation.90ccw"), {[this] { if (Session* s = idleSession()) s->turn(img::Turn::Rotate90Ccw); }}},
        {QStringLiteral("image.imageRotation.flipCanvasHorizontal"), {[this] { if (Session* s = idleSession()) s->turn(img::Turn::FlipHorizontal); }}},
        {QStringLiteral("image.imageRotation.flipCanvasVertical"), {[this] { if (Session* s = idleSession()) s->turn(img::Turn::FlipVertical); }}},
        {QStringLiteral("edit.transform.rotate180"), {[this] { if (Session* s = idleSession()) s->turnLayer(img::Turn::Rotate180); }}},
        {QStringLiteral("edit.transform.rotate90Cw"), {[this] { if (Session* s = idleSession()) s->turnLayer(img::Turn::Rotate90Cw); }}},
        {QStringLiteral("edit.transform.rotate90Ccw"), {[this] { if (Session* s = idleSession()) s->turnLayer(img::Turn::Rotate90Ccw); }}},
        {QStringLiteral("edit.transform.flipHorizontal"), {[this] { if (Session* s = idleSession()) s->turnLayer(img::Turn::FlipHorizontal); }}},
        {QStringLiteral("edit.transform.flipVertical"), {[this] { if (Session* s = idleSession()) s->turnLayer(img::Turn::FlipVertical); }}},
        {QStringLiteral("image.imageSize"), {[this] { imageSizeDialog(); }}},
        {QStringLiteral("layer.lockLayers"), {[this] {
             Session* s = idleSession();
             if (!s || !s->doc().activeLayer()) return;
             if (const auto locks = askLocks(this, s->doc().activeLayer()->locks)) s->setLayerLocks(s->doc().active(), *locks);
         }}},
        {QStringLiteral("layer.layerMask.revealAll"), {[this] { addMask(int(Session::MaskKind::RevealAll)); }}},
        {QStringLiteral("layer.layerMask.hideAll"), {[this] { addMask(int(Session::MaskKind::HideAll)); }}},
        {QStringLiteral("layer.layerMask.revealSelection"), {[this] { addMask(int(Session::MaskKind::RevealSelection)); }}},
        {QStringLiteral("layer.layerMask.hideSelection"), {[this] { addMask(int(Session::MaskKind::HideSelection)); }}},
        {QStringLiteral("layer.layerMask.fromTransparency"), {[this] { addMask(int(Session::MaskKind::FromTransparency)); }}},
        {QStringLiteral("layer.layerMask.delete"), {[this] { if (Session* s = idleSession()) s->deleteMask(); }}},
        {QStringLiteral("layer.layerMask.apply"), {[this] { if (Session* s = idleSession()) s->applyMask(); }}},
        {QStringLiteral("layer.layerMask.enabled"), {[this] {
             if (Session* s = idleSession(); s && s->hasMask()) s->setMaskEnabled(!s->doc().activeLayer()->mask->enabled);
         }}},
        {QStringLiteral("layer.layerMask.linked"), {[this] {
             if (Session* s = idleSession(); s && s->hasMask()) s->setMaskLinked(!s->doc().activeLayer()->mask->linked);
         }}},
        {QStringLiteral("image.rotation.arbitrary"), {[this] { rotateDialog(); }}},
        {QStringLiteral("edit.freeTransform"), {[this] { startTransform(int(CanvasWidget::TransformMode::Free)); }}},
        {QStringLiteral("edit.transform.scale"), {[this] { startTransform(int(CanvasWidget::TransformMode::Scale)); }}},
        {QStringLiteral("edit.transform.rotate"), {[this] { startTransform(int(CanvasWidget::TransformMode::Rotate)); }}},
        {QStringLiteral("edit.transform.skew"), {[this] { startTransform(int(CanvasWidget::TransformMode::Skew)); }}},
        {QStringLiteral("edit.transform.again"), {[this] {
             CanvasWidget* c = currentCanvas();
             if (c && tools_.lastTransform && idleSession() && canPaint(c->session()) && !c->repeatTransform(*tools_.lastTransform))
                 statusBar()->showMessage(tr("Rien à transformer : le calque ou la sélection est vide."), 5000);
         }}},
        {QStringLiteral("image.canvasSize"), {[this] { canvasSizeDialog(); }}},
        {QStringLiteral("image.crop"), {[this] { cropToSelection(); }}},
        {QStringLiteral("image.trim"), {[this] { trimDialog(); }}},
        {QStringLiteral("image.revealAll"), {[this] { if (Session* s = idleSession()) s->revealAll(); }}},
        {QStringLiteral("select.all"), {onSession(&Session::selectAll)}},
        {QStringLiteral("select.deselect"), {onSession(&Session::deselect)}},
        {QStringLiteral("select.reselect"), {onSession(&Session::reselect)}},
        {QStringLiteral("select.inverse"), {onSession(&Session::invertSelection)}},
        {QStringLiteral("layer.new.layer"), {onSession(&Session::addLayer)}},
        {QStringLiteral("layer.new.layerViaCopy"), {onSession(&Session::duplicateLayer)}},
        {QStringLiteral("layer.duplicate"), {onSession(&Session::duplicateLayer)}},
        {QStringLiteral("layer.delete"), {[this] { deleteLayers(); }}},
        {QStringLiteral("layer.new.group"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             if (const auto g = askNewGroup(this, s->nextGroupName(), false)) s->newGroup(g->name, g->mode, g->opacity);
         }}},
        {QStringLiteral("layer.new.groupFromLayers"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             if (const auto g = askNewGroup(this, s->nextGroupName(), true)) s->groupSelected(g->name, g->mode, g->opacity);
         }}},
        {QStringLiteral("layer.new.layerFromBackground"), {[this] {
             Session* s = idleSession();
             if (!s || !s->activeIsBackground()) return;
             if (const auto l = askNewLayer(this, tr("Calque 0"))) s->layerFromBackground(l->name, l->mode, l->opacity);
         }}},
        {QStringLiteral("layer.new.backgroundFromLayer"), {[this] {
             if (Session* s = idleSession()) s->backgroundFromLayer(toRgba8(tools_.background));
         }}},
        {QStringLiteral("layer.groupLayers"), {[this] {
             if (Session* s = idleSession()) s->groupSelected(s->nextGroupName());
         }}},
        {QStringLiteral("layer.ungroupLayers"), {[this] {
             if (Session* s = idleSession()) s->ungroupLayers();
         }}},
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
    // Fichiers récents, préférences, raccourcis : sans document
    h.insert(QStringLiteral("file.openRecent.clear"), {[this] {
                 QSettings().remove(QStringLiteral("files/recent"));
                 fillRecentMenu();
             },
                                                         false});
    const QStringList pages = preferencePageIds();
    for (int k = 0; k < pages.size(); ++k) h.insert(pages[k], {[this, k] { openPreferences(k); }, false});
    h.insert(QStringLiteral("edit.keyboardShortcuts"), {[this] { editShortcuts(); }, false});
    return h;
}

void MainWindow::createMenus()
{
    const QHash<QString, Handler> known = handlers();
    // Le catalogue ne donne pas de raccourci à ces commandes ; ce sont ceux de Photoshop.
    const QHash<QString, QString> extraKeys{{QStringLiteral("edit.undo"), QStringLiteral("Ctrl+Z")},
                                            {QStringLiteral("edit.redo"), QStringLiteral("Ctrl+Shift+Z")},
                                            {QStringLiteral("edit.cut"), QStringLiteral("Ctrl+X")},
                                            {QStringLiteral("edit.copy"), QStringLiteral("Ctrl+C")},
                                            {QStringLiteral("edit.paste"), QStringLiteral("Ctrl+V")},
                                            {QStringLiteral("edit.clear"), QStringLiteral("Del")},
                                            {QStringLiteral("select.inverse"), QStringLiteral("Ctrl+Shift+I")},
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

    QSettings settings;
    settings.beginGroup(QStringLiteral("shortcuts"));
    QHash<QString, QVariant> saved;
    for (const QString& id : settings.childKeys()) saved.insert(id, settings.value(id));
    settings.endGroup();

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
        // Une commande présente dans deux menus (Raccourcis clavier…) est la même action
        if (QAction* twice = commands_.value(id)) {
            menu->addAction(twice);
            continue;
        }
        const QString defaults = extraKeys.value(id, QLatin1String(e.shortcut));
        defaultKeys_.insert(id, defaults);
        labels_.insert(id, label);
        // Raccourci changé dans Edition › Raccourcis clavier…
        const QString keys = saved.contains(id) ? saved.value(id).toString() : defaults;
        if (QAction* panel = panels.value(id)) {
            panel->setText(label);
            menu->addAction(panel);
            commands_.insert(id, panel);
            done_.insert(id);
            setCommandKeys(id, keys);
            continue;
        }
        QAction* a = menu->addAction(label);
        commands_.insert(id, a);
        const auto h = known.constFind(id);
        if (h == known.constEnd()) {
            a->setEnabled(false); // commande de Photoshop pas encore faite
            setCommandKeys(id, keys);
            continue;
        }
        done_.insert(id);
        setCommandKeys(id, keys);
        const bool keepsTransform = id.startsWith(QLatin1String("view.")) || id == QLatin1String("edit.freeTransform") ||
                                    id == QLatin1String("edit.transform.scale") || id == QLatin1String("edit.transform.rotate") ||
                                    id == QLatin1String("edit.transform.skew");
        connect(a, &QAction::triggered, this, [this, run = h->run, keepsTransform, undo = id == QLatin1String("edit.undo")] {
            CanvasWidget* c = currentCanvas();
            if (c && c->isTransforming() && !keepsTransform) {
                // Comme dans Photoshop, Annuler pendant la transformation l'abandonne
                if (undo) {
                    c->cancelTransform();
                    return;
                }
                c->commitTransform();
            }
            run();
        });
        if (h->needsDocument) documentActions_ << a;
    }

    // Fichier › Ouvrir les fichiers récents : rempli à l'ouverture du sous-menu
    if (QAction* clear = commands_.value(QStringLiteral("file.openRecent.clear")))
        for (QObject* o : clear->associatedObjects())
            if (auto* m = qobject_cast<QMenu*>(o)) recentMenu_ = m;
    if (recentMenu_) {
        connect(recentMenu_, &QMenu::aboutToShow, this, &MainWindow::fillRecentMenu);
        fillRecentMenu();
    }

    QMenu* help = menuBar()->addMenu(tr("Aide"));
    help->addAction(tr("A propos d'Imagine…"), this, [this] {
        QMessageBox::about(this, tr("A propos d'Imagine"),
                           tr("Imagine %1\n\nEditeur d'images à calques, en C++ et Qt.\n\nAffichage : %2")
                               .arg(QApplication::applicationVersion(), GlView::available() ? tr("carte graphique (OpenGL)") : tr("logiciel")));
    });
}

void MainWindow::setTool(Tool tool)
{
    if (!toolInfo(tool).done) return;
    settleTransforms(); // changer d'outil valide la transformation en cours, comme dans Photoshop
    tools_.tool = tool;
    toolBox_->setCurrent(tool);
    optionsBar_->refresh();
    if (CanvasWidget* c = currentCanvas()) c->toolChanged();
}

void MainWindow::colorsChanged()
{
    toolBox_->colorWell()->update();
    colorPanel_->refresh();
    optionsBar_->refresh(); // aperçu du dégradé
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
    connect(session, &Session::selectionChanged, this, &MainWindow::updateActions);
    connect(session, &Session::layersChanged, this, [this, canvas] {
        updateTabTitle(canvas);
        updateActions();
    });
    connect(canvas, &CanvasWidget::zoomChanged, this, [this, canvas] {
        updateTabTitle(canvas);
        updateStatus();
    });
    connect(canvas, &CanvasWidget::transformChanged, this, &MainWindow::transformStateChanged);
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
    // Comme dans Photoshop : un fond blanc donne le seul calque Arrière-plan, un fond transparent « Calque 1 »
    img::Document doc(width, height);
    if (whiteBackground) {
        doc.addLayer(tr("Arrière-plan").toStdString());
        doc.layer(0).pixels.fillRect(doc.bounds(), {255, 255, 255, 255});
        doc.layer(0).background = true;
    } else {
        doc.addLayer(tr("Calque 1").toStdString());
    }
    auto* session = new Session(std::move(doc), tr("Nouveau"));
    session->setUntitledName(tr("Sans titre %1").arg(++untitledCounter_));
    return addCanvas(session);
}

bool MainWindow::openFile(const QString& path)
{
    const auto refuse = [&](const QString& why) {
        QMessageBox::warning(this, tr("Ouverture impossible"), tr("« %1 » n'a pas pu être ouvert :\n%2").arg(QFileInfo(path).fileName(), why));
        return false;
    };
    img::Document doc;
    if (QFileInfo(path).suffix().toLower() == QLatin1String(kNativeSuffix)) {
        QString error;
        if (!Session::readNative(path, doc, error)) return refuse(error);
    } else {
        QImageReader reader(path);
        reader.setAutoTransform(true); // orientation EXIF
        const QImage image = reader.read();
        if (image.isNull()) return refuse(reader.errorString());
        doc = Session::documentFromImage(image);
    }
    auto* session = new Session(std::move(doc), tr("Ouvrir"));
    session->markSaved(path);
    addCanvas(session);
    QSettings().setValue(QStringLiteral("files/lastDir"), QFileInfo(path).absolutePath());
    addRecent(path);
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
    QStringList patterns{QStringLiteral("*.") + QLatin1String(kNativeSuffix)};
    for (const QByteArray& f : QImageReader::supportedImageFormats()) patterns << QStringLiteral("*.") + QString::fromLatin1(f);
    const QString dir = QSettings().value(QStringLiteral("files/lastDir")).toString();
    const QStringList paths = QFileDialog::getOpenFileNames(this, tr("Ouvrir"), dir,
                                                            tr("Images (%1);;Tous les fichiers (*)").arg(patterns.join(QLatin1Char(' '))));
    for (const QString& p : paths) openFile(p);
}

bool MainWindow::writeFile(CanvasWidget* canvas, const QString& path)
{
    Session* s = canvas->session();
    const auto refuse = [&](const QString& why) {
        QMessageBox::warning(this, tr("Enregistrement impossible"), tr("« %1 » n'a pas pu être enregistré :\n%2").arg(QFileInfo(path).fileName(), why));
        return false;
    };
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == QLatin1String(kNativeSuffix)) {
        QString error;
        if (!s->writeNative(path, error)) return refuse(error);
        s->markSaved(path);
        addRecent(path);
        statusBar()->showMessage(tr("Enregistré."), 6000);
        return true;
    }
    QImage image = s->render();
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
    if (!writer.write(image)) return refuse(writer.errorString());
    const bool flattened = s->doc().layerCount() > 1;
    s->markSaved(path);
    addRecent(path);
    statusBar()->showMessage(flattened ? tr("Enregistré (image aplatie : ce format ne garde pas les calques).") : tr("Enregistré."), 6000);
    return true;
}

bool MainWindow::save(CanvasWidget* canvas)
{
    if (!canvas) return false;
    const QString path = canvas->session()->path();
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (path.isEmpty() || (suffix != QLatin1String(kNativeSuffix) && !QImageWriter::supportedImageFormats().contains(suffix.toLatin1())))
        return saveAs(canvas);
    return writeFile(canvas, path);
}

bool MainWindow::saveAs(CanvasWidget* canvas)
{
    if (!canvas) return false;
    Session* s = canvas->session();
    // Format proposé : celui du fichier s'il garde tout le document, sinon le format à calques d'Imagine
    QString start = s->path();
    if (start.isEmpty()) start = QSettings().value(QStringLiteral("files/lastDir")).toString() + QLatin1Char('/') + s->title();
    const QFileInfo info(start);
    QString suffix = info.suffix().toLower();
    if (s->path().isEmpty() || s->doc().layerCount() > 1) suffix = QLatin1String(kNativeSuffix);
    if (s->path().isEmpty()) start += QLatin1Char('.') + suffix;
    else start = info.path() + QLatin1Char('/') + info.completeBaseName() + QLatin1Char('.') + suffix;
    const QStringList filters = tr(kSaveFilters).split(QStringLiteral(";;"));
    QString filter = filters.first();
    for (const QString& f : filters)
        if (f.contains(QStringLiteral("*.%1").arg(suffix))) filter = f;

    QString path = QFileDialog::getSaveFileName(this, tr("Enregistrer sous"), start, filters.join(QStringLiteral(";;")), &filter);
    if (path.isEmpty()) return false;
    if (QFileInfo(path).suffix().isEmpty()) {
        // Pas d'extension saisie : celle du format choisi dans la liste
        const qsizetype star = filter.indexOf(QStringLiteral("*."));
        path += QLatin1Char('.') + filter.mid(star + 2).section(QRegularExpression(QStringLiteral("[ )]")), 0, 0);
    }
    QSettings().setValue(QStringLiteral("files/lastDir"), QFileInfo(path).absolutePath());
    return writeFile(canvas, path);
}

bool MainWindow::closeTab(int index)
{
    auto* canvas = qobject_cast<CanvasWidget*>(tabs_->widget(index));
    if (!canvas) return true;
    canvas->commitTransform();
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

// ---------------------------------------------------------------- presse-papiers et remplissages

void MainWindow::deleteLayers()
{
    Session* s = idleSession();
    if (!s) return;
    bool withContent = true;
    if (s->activeIsGroup() && s->doc().selectedLayers().size() == 1) {
        const auto answer = askDeleteGroup(this);
        if (!answer) return;
        withContent = *answer;
    }
    s->removeLayer(withContent);
}

bool MainWindow::canPaint(Session* s)
{
    const img::Layer* layer = s->doc().activeLayer();
    if (layer && layer->group && !s->editingMask()) {
        QMessageBox::information(this, tr("Imagine"), tr("Impossible : le calque cible « %1 » est un groupe.").arg(QString::fromStdString(layer->name)));
        return false;
    }
    if (!layer || !s->doc().shown(s->doc().active())) {
        statusBar()->showMessage(tr("Le calque actif est masqué : impossible de le modifier."), 5000);
        return false;
    }
    if (s->targetLocked()) {
        QMessageBox::information(this, tr("Imagine"), tr("Impossible : les pixels du calque « %1 » sont verrouillés.").arg(QString::fromStdString(layer->name)));
        return false;
    }
    return true;
}

void MainWindow::copy(bool merged)
{
    Session* s = currentSession();
    if (!s) return;
    QPoint origin;
    const QImage image = s->copyImage(merged, &origin);
    if (image.isNull()) return;
    // L'image (alpha droit, pour les autres logiciels) et sa position, que seul Imagine relit
    auto* data = new QMimeData;
    data->setImageData(image.convertToFormat(QImage::Format_ARGB32));
    data->setData(QLatin1String(kOriginMime), QByteArray::number(origin.x()) + ' ' + QByteArray::number(origin.y()));
    QApplication::clipboard()->setMimeData(data);
}

void MainWindow::cut()
{
    Session* s = currentSession();
    if (!s || currentCanvas()->isStroking() || !canPaint(s)) return;
    copy(false);
    s->clearSelected(tr("Couper"), toRgba8(tools_.background));
}

void MainWindow::paste(bool inPlace)
{
    CanvasWidget* c = currentCanvas();
    if (!c || c->isStroking()) return;
    Session* s = c->session();
    const QImage image = QApplication::clipboard()->image();
    if (image.isNull()) return;
    QPoint at;
    const QMimeData* data = QApplication::clipboard()->mimeData();
    const QList<QByteArray> origin = data ? data->data(QLatin1String(kOriginMime)).split(' ') : QList<QByteArray>();
    if (inPlace && origin.size() == 2) {
        at = QPoint(origin[0].toInt(), origin[1].toInt()); // l'image vient d'Imagine : elle retrouve sa place
    } else {
        // Centrée sur la sélection s'il y en a une, sinon sur la partie visible du document
        QRectF target = s->doc().hasSelection() ? QRectF(toQRect(s->doc().selection().bounds()))
                                                : QRectF(c->toDoc(QPointF(0, 0)), c->toDoc(QPointF(c->width(), c->height()))).intersected(s->docRect());
        if (target.isEmpty()) target = s->docRect();
        at = QPoint(static_cast<int>(std::lround(target.center().x() - image.width() / 2.0)),
                    static_cast<int>(std::lround(target.center().y() - image.height() / 2.0)));
    }
    s->pasteImage(image, at);
}

void MainWindow::fillWith(const QColor& color)
{
    Session* s = currentSession();
    if (!s || currentCanvas()->isStroking() || !canPaint(s)) return;
    s->fill(toRgba8(color), {}, tr("Remplir"));
}

// Edition › Remplir : contenu, mode, opacité, « Conserver les zones transparentes », comme dans Photoshop.
void MainWindow::fillDialog()
{
    Session* s = currentSession();
    if (!s || currentCanvas()->isStroking() || !canPaint(s)) return;
    enum Contents { Foreground, Background, Custom, ContentAware, Pattern, History, Black, Gray, White };

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Remplir"));
    auto* form = new QFormLayout(&dlg);
    auto* contents = new QComboBox;
    contents->addItem(tr("Couleur de premier plan"), Foreground);
    contents->addItem(tr("Couleur d'arrière-plan"), Background);
    contents->addItem(tr("Couleur…"), Custom);
    contents->insertSeparator(contents->count());
    contents->addItem(tr("Contenu pris en compte"), ContentAware);
    contents->addItem(tr("Motif"), Pattern);
    contents->addItem(tr("Historique"), History);
    contents->insertSeparator(contents->count());
    contents->addItem(tr("Noir"), Black);
    contents->addItem(tr("50 % gris"), Gray);
    contents->addItem(tr("Blanc"), White);
    // Contenus pas encore faits : présents et grisés
    auto* model = qobject_cast<QStandardItemModel*>(contents->model());
    for (int what : {ContentAware, Pattern, History})
        if (model) model->item(contents->findData(what))->setEnabled(false);
    contents->setCurrentIndex(contents->findData(fillContents_));
    QColor custom = fillCustom_;
    connect(contents, &QComboBox::activated, &dlg, [&](int index) {
        if (contents->itemData(index).toInt() != Custom) return;
        const QColor picked = QColorDialog::getColor(custom, &dlg, tr("Sélecteur de couleurs (couleur de remplissage)"));
        if (picked.isValid()) custom = picked;
    });
    auto* mode = new QComboBox;
    fillBlendModes(mode);
    selectBlendMode(mode, fillMode_);
    auto* opacity = new QSpinBox;
    opacity->setRange(1, 100);
    opacity->setSuffix(QStringLiteral(" %"));
    opacity->setValue(fillOpacity_);
    auto* preserve = new QCheckBox(tr("Conserver les zones transparentes"));
    preserve->setChecked(fillPreserve_);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(tr("Contenu :"), contents);
    form->addRow(new QLabel(tr("Fusion")));
    form->addRow(tr("Mode :"), mode);
    form->addRow(tr("Opacité :"), opacity);
    form->addRow(QString(), preserve);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return;

    fillContents_ = contents->currentData().toInt();
    fillMode_ = blendModeOf(mode);
    fillOpacity_ = opacity->value();
    fillPreserve_ = preserve->isChecked();
    fillCustom_ = custom;
    QColor color;
    switch (fillContents_) {
    case Background: color = tools_.background; break;
    case Custom: color = custom; break;
    case Black: color = Qt::black; break;
    case Gray: color = QColor(128, 128, 128); break;
    case White: color = Qt::white; break;
    default: color = tools_.foreground; break;
    }
    img::FillOptions options;
    options.opacity = static_cast<float>(fillOpacity_) / 100.0f;
    options.mode = fillMode_;
    options.preserveTransparency = fillPreserve_;
    s->fill(toRgba8(color), options, tr("Remplir"));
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
    settleTransforms(currentCanvas()); // la transformation d'un autre document est validée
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

// ---------------------------------------------------------------- menu Image

Session* MainWindow::idleSession() const
{
    CanvasWidget* c = currentCanvas();
    return c && !c->isStroking() ? c->session() : nullptr;
}

void MainWindow::imageSizeDialog()
{
    Session* s = idleSession();
    if (!s) return;
    if (const auto choice = askImageSize(this, s->doc().width(), s->doc().height(), img::kMaxDocumentSide))
        s->resizeImage(choice->width, choice->height, choice->method);
}

void MainWindow::canvasSizeDialog()
{
    Session* s = idleSession();
    if (!s) return;
    const auto choice = askCanvasSize(this, s->doc().width(), s->doc().height(), img::kMaxDocumentSide, s->doc().hasBackground());
    if (!choice || choice->rect == s->docRect()) return;
    const QRect* r = &choice->rect;
    QColor fill;
    switch (choice->color) {
    case CanvasColor::Foreground: fill = tools_.foreground; break;
    case CanvasColor::Background: fill = tools_.background; break;
    case CanvasColor::White: fill = Qt::white; break;
    case CanvasColor::Black: fill = Qt::black; break;
    case CanvasColor::Gray: fill = QColor(128, 128, 128); break;
    case CanvasColor::Other:
        fill = QColorDialog::getColor(tools_.background, this, tr("Couleur d'arrière-plan de la zone de travail"));
        if (!fill.isValid()) return;
        break;
    }
    // Comme Photoshop : prévenir avant de couper une partie de l'image
    if (r->width() < s->doc().width() || r->height() < s->doc().height()) {
        const auto answer = QMessageBox::warning(this, tr("Imagine"),
                                                 tr("La nouvelle zone de travail est plus petite que l'actuelle : l'image sera en partie rognée."),
                                                 QMessageBox::Ok | QMessageBox::Cancel);
        if (answer != QMessageBox::Ok) return;
    }
    s->crop(*r, true, tr("Taille de la zone de travail"), toRgba8(fill));
}

void MainWindow::trimDialog()
{
    Session* s = idleSession();
    if (!s) return;
    const auto choice = askTrim(this);
    if (choice && !s->trim(choice->basis, choice->sides))
        QMessageBox::information(this, tr("Imagine"), tr("Impossible de rogner : toute l'image serait retirée."));
}

void MainWindow::rotateDialog()
{
    Session* s = idleSession();
    if (!s) return;
    if (const auto angle = askRotation(this)) s->rotateImage(*angle, toRgba8(tools_.background));
}

// ---------------------------------------------------------------- transformation manuelle

void MainWindow::startTransform(int mode)
{
    CanvasWidget* c = currentCanvas();
    if (!c || c->isStroking()) return;
    if (!c->isTransforming() && !canPaint(c->session())) return;
    // Le verrou de position de l'utilisateur ; l'arrière-plan, lui, devient un calque à la validation
    if (const img::Layer* l = c->session()->doc().activeLayer(); !c->isTransforming() && l && (l->locks & (img::LockPosition | img::LockAll))) {
        QMessageBox::information(this, tr("Imagine"), tr("Impossible de transformer : la position du calque « %1 » est verrouillée.").arg(QString::fromStdString(l->name)));
        return;
    }
    if (!c->beginTransform(static_cast<CanvasWidget::TransformMode>(mode)))
        QMessageBox::information(this, tr("Imagine"), tr("Impossible de transformer : le calque ou la zone sélectionnée est vide."));
}

void MainWindow::addMask(int kind)
{
    Session* s = idleSession();
    if (s && s->addMask(static_cast<Session::MaskKind>(kind))) updateActions();
}

void MainWindow::settleTransforms(CanvasWidget* except)
{
    for (int i = 0; i < tabs_->count(); ++i)
        if (auto* c = qobject_cast<CanvasWidget*>(tabs_->widget(i)); c && c != except) c->commitTransform();
}

// Pendant la transformation, la barre d'options montre ses valeurs ; les panneaux Calques et Historique sont
// bloqués, comme dans Photoshop.
void MainWindow::transformStateChanged()
{
    CanvasWidget* c = currentCanvas();
    const bool on = c && c->isTransforming();
    layersPanel_->setEnabled(!on);
    historyPanel_->setEnabled(!on);
    optionsBar_->refresh();
    updateActions();
}

// Image › Recadrer : le document prend le rectangle englobant de la sélection, qui est gardée.
void MainWindow::cropToSelection()
{
    Session* s = idleSession();
    if (!s || !s->doc().hasSelection()) return;
    const img::Rect b = s->doc().selection().bounds();
    s->crop(QRect(b.x, b.y, b.w, b.h), true, tr("Recadrer"));
}

void MainWindow::updateActions()
{
    Session* s = currentSession();
    for (QAction* a : std::as_const(documentActions_)) a->setEnabled(s != nullptr);
    commands_[QStringLiteral("edit.undo")]->setEnabled(s && s->history().canUndo());
    commands_[QStringLiteral("edit.redo")]->setEnabled(s && s->history().canRedo());
    const bool selected = s && s->doc().hasSelection();
    // Comme dans Photoshop : couper, copier et effacer demandent une sélection
    for (const char* id : {"edit.cut", "edit.copy", "edit.copyMerged", "edit.clear"}) commands_[QLatin1String(id)]->setEnabled(selected);
    const bool clip = s && QApplication::clipboard()->mimeData() && QApplication::clipboard()->mimeData()->hasImage();
    commands_[QStringLiteral("edit.paste")]->setEnabled(clip);
    commands_[QStringLiteral("edit.pasteSpecial.pasteInPlace")]->setEnabled(clip);
    commands_[QStringLiteral("image.crop")]->setEnabled(selected);
    // Masque de fusion : on en ajoute un au calque qui n'en a pas ; les autres commandes demandent un masque.
    // Comme dans Photoshop, les libellés disent ce que la commande va faire.
    const img::Layer* layer = s ? s->doc().activeLayer() : nullptr;
    const bool mask = layer && layer->mask;
    // L'arrière-plan peut recevoir un masque : il devient d'abord « Calque 0 », comme dans Photoshop
    const bool background = layer && layer->background;
    for (const char* id : {"layer.layerMask.revealAll", "layer.layerMask.hideAll", "layer.layerMask.fromTransparency"})
        commands_[QLatin1String(id)]->setEnabled(layer && !mask);
    for (const char* id : {"layer.layerMask.revealSelection", "layer.layerMask.hideSelection"})
        commands_[QLatin1String(id)]->setEnabled(layer && !mask && selected);
    commands_[QStringLiteral("layer.new.layerFromBackground")]->setEnabled(background);
    commands_[QStringLiteral("layer.new.backgroundFromLayer")]->setEnabled(s && !s->doc().hasBackground() && layer && !layer->group);
    for (const char* id : {"layer.layerMask.delete", "layer.layerMask.apply", "layer.layerMask.enabled", "layer.layerMask.linked"})
        commands_[QLatin1String(id)]->setEnabled(mask);
    commands_[QStringLiteral("layer.layerMask.enabled")]->setText(mask && layer->mask->enabled ? tr("Désactiver le masque de fusion")
                                                                                                 : tr("Activer le masque de fusion"));
    commands_[QStringLiteral("layer.layerMask.linked")]->setText(mask && layer->mask->linked ? tr("Délier le masque de fusion")
                                                                                               : tr("Lier le masque de fusion"));
    // Groupes et ordre de la pile
    const bool group = layer && layer->group, inGroup = layer && layer->depth > 0;
    commands_[QStringLiteral("layer.ungroupLayers")]->setEnabled(group || inGroup);
    const bool several = s && s->doc().selectedBlocks().size() > 1;
    commands_[QStringLiteral("layer.mergeLayers")]->setEnabled(s && (several || s->doc().canMergeDown(s->doc().active())));
    commands_[QStringLiteral("layer.mergeLayers")]->setText(several ? tr("Fusionner les calques") : group ? tr("Fusionner le groupe")
                                                                                                         : tr("Fusionner avec le calque inférieur"));
    // Un groupe n'a pas de pixels : les transformations de pixels ne s'appliquent pas (pas encore faites sur un groupe)
    for (const char* id : {"edit.freeTransform", "edit.transform.scale", "edit.transform.rotate", "edit.transform.skew", "edit.transform.again",
                           "edit.transform.rotate180", "edit.transform.rotate90Cw", "edit.transform.rotate90Ccw", "edit.transform.flipHorizontal",
                           "edit.transform.flipVertical", "edit.fill"})
        if (QAction* a = commands_.value(QLatin1String(id))) a->setEnabled(s && !(group && !s->editingMask()));
    commands_[QStringLiteral("select.deselect")]->setEnabled(selected);
    commands_[QStringLiteral("select.inverse")]->setEnabled(selected);
    commands_[QStringLiteral("select.reselect")]->setEnabled(s && s->canReselect());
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
    // Comme dans Photoshop : « (Calque 1, RVB/8) », ou « (Calque 1, Masque de fusion/8) » quand le masque est la cible
    tabs_->setTabText(i, tr("%1 @ %2 % (%3, %4/8)%5")
                             .arg(s->title(), zoom, layer ? QString::fromStdString(layer->name) : QString(),
                                  s->editingMask() ? tr("Masque de fusion") : tr("RVB"), s->isModified() ? QStringLiteral(" *") : QString()));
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
    if (prefs_.resetOnQuit) settings.clear(); // « Réinitialiser les préférences à la fermeture »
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

// ---------------------------------------------------------------- fichiers récents

void MainWindow::addRecent(const QString& path)
{
    QSettings settings;
    QStringList list = settings.value(QStringLiteral("files/recent")).toStringList();
    const QString full = QFileInfo(path).absoluteFilePath();
    list.removeAll(full);
    list.prepend(full);
    while (list.size() > prefs_.recentFiles) list.removeLast();
    settings.setValue(QStringLiteral("files/recent"), list);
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
    for (const QString& path : list) {
        // Comme dans Photoshop : le nom du fichier, le chemin en info-bulle
        auto* a = new QAction(QFileInfo(path).fileName(), recentMenu_);
        a->setToolTip(path);
        connect(a, &QAction::triggered, this, [this, path] {
            if (!QFileInfo::exists(path)) {
                QMessageBox::warning(this, tr("Ouverture impossible"), tr("« %1 » n'existe plus : il est retiré de la liste.").arg(path));
                QSettings settings;
                QStringList l = settings.value(QStringLiteral("files/recent")).toStringList();
                l.removeAll(path);
                settings.setValue(QStringLiteral("files/recent"), l);
                return;
            }
            openFile(path);
        });
        recentMenu_->insertAction(clear, a);
    }
    if (!list.isEmpty()) recentMenu_->insertSeparator(clear);
    recentMenu_->setToolTipsVisible(true);
    clear->setEnabled(!list.isEmpty());
}

// ---------------------------------------------------------------- préférences et raccourcis

void MainWindow::openPreferences(int page)
{
    Preferences p = prefs_;
    if (!askPreferences(this, p, page) || p == prefs_) return;
    if (p.useGpu != prefs_.useGpu)
        QMessageBox::information(this, tr("Préférences"), tr("Le changement de processeur graphique prendra effet au prochain lancement d'Imagine."));
    prefs_ = p;
    prefs_.save();
    applyPreferences();
}

namespace {
// Retire toutes les info-bulles de l'application (Préférences › Outils › « Afficher les info-bulles »)
class TooltipFilter : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject*, QEvent* e) override { return e->type() == QEvent::ToolTip; }
};
} // namespace

void MainWindow::applyPreferences()
{
    img::History::defaultLimit = prefs_.historyStates;
    for (int i = 0; i < tabs_->count(); ++i)
        if (auto* c = qobject_cast<CanvasWidget*>(tabs_->widget(i))) c->session()->setHistoryLimit(prefs_.historyStates);
    tools_.wheelZooms = prefs_.wheelZooms;
    if (!prefs_.showTooltips && !tooltipFilter_) {
        tooltipFilter_ = new TooltipFilter(this);
        qApp->installEventFilter(tooltipFilter_);
    } else if (prefs_.showTooltips && tooltipFilter_) {
        delete tooltipFilter_; // retire aussi le filtre de l'application
        tooltipFilter_ = nullptr;
    }
    // La liste des fichiers récents suit sa nouvelle longueur
    QSettings settings;
    QStringList list = settings.value(QStringLiteral("files/recent")).toStringList();
    if (list.size() > prefs_.recentFiles) settings.setValue(QStringLiteral("files/recent"), list.mid(0, prefs_.recentFiles));
    fillRecentMenu();
}

void MainWindow::setCommandKeys(const QString& id, const QString& keys)
{
    QAction* a = commands_.value(id);
    if (!a) return;
    const QString label = labels_.value(id, a->text().section(QLatin1Char('\t'), 0, 0));
    if (done_.contains(id)) {
        a->setText(label);
        a->setShortcut(QKeySequence(keys));
    } else {
        // Commande pas encore faite : son raccourci est montré mais pas actif, la touche reste libre.
        a->setText(keys.isEmpty() ? label : label + QLatin1Char('\t') + QKeySequence(keys).toString(QKeySequence::NativeText));
    }
}

void MainWindow::editShortcuts()
{
    std::vector<ShortcutEntry> entries;
    for (const MenuEntry& e : kMenus) {
        if (qstrcmp(e.label, "---") == 0) continue;
        const QString id = QLatin1String(e.id);
        QAction* a = commands_.value(id);
        if (!a) continue;
        const QString keys = done_.contains(id) ? a->shortcut().toString(QKeySequence::PortableText)
                                                : QKeySequence(a->text().section(QLatin1Char('\t'), 1), QKeySequence::NativeText).toString(QKeySequence::PortableText);
        entries.push_back({id, QString::fromUtf8(e.path), labels_.value(id), defaultKeys_.value(id), keys});
    }
    const auto result = askShortcuts(this, entries);
    if (!result) return;
    QSettings settings;
    for (const ShortcutEntry& e : *result) {
        setCommandKeys(e.id, e.keys);
        // Seuls les raccourcis différents de ceux de Photoshop sont enregistrés
        if (e.keys == QKeySequence(e.defaults).toString(QKeySequence::PortableText)) settings.remove(QStringLiteral("shortcuts/") + e.id);
        else settings.setValue(QStringLiteral("shortcuts/") + e.id, e.keys);
    }
}

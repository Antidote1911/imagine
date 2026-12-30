// Fenêtre principale, accueil, barres d'outils, panneaux et espaces de travail.
#include "mainwindow.h"
#include "filebands.h"
#include "mainwindow_p.h"

#include "actionrecorder.h"
#include "actionspanel.h"
#include "adjustdialogs.h"
#include "analysisdialogs.h"
#include "brushespanel.h"
#include "brushsettingspanel.h"
#include "canvaswidget.h"
#include "fullwindow.h"
#include "channeldialogs.h"
#include "channelspanel.h"
#include "characterpanel.h"
#include "clonesourcepanel.h"
#include "colordialogs.h"
#include "colormenu.h"
#include "colorpanel.h"
#include "colorpicker.h"
#include "colorwell.h"
#include "core/artboard.h"
#include "core/psd/atn.h"
#include "core/silentpath.h"
#include "core/smartobject.h"
#include "docksizes.h"
#include "dropmarks.h"
#include "documentarea.h"
#include "documentio.h"
#include "fieldcalc.h"
#include "glview.h"
#include "glyphspanel.h"
#include "gradientpicker.h"
#include "histogrampanel.h"
#include "historypanel.h"
#include "homescreen.h"
#include "icons.h"
#include "imagepick.h"
#include "infopanel.h"
#include "layercompspanel.h"
#include "imagedialogs.h"
#include "layerspanel.h"
#include "measurementlogpanel.h"
#include "modifierkeyspanel.h"
#include "monitorprofile.h"
#include "navigatorpanel.h"
#include "notespanel.h"
#include "optionsbar.h"
#include "panelicons.h"
#include "paragraphpanel.h"
#include "patternpicker.h"
#include "presetmanager.h"
#include "presetpanel.h"
#include "propertiespanel.h"
#include "recovery.h"
#include "scratchdisk.h"
#include "searchpanel.h"
#include "session.h"
#include "shapepicker.h"
#include "shortcutsdialog.h"
#include "stylepicker.h"
#include "swatchespanel.h"
#include "textstylespanel.h"
#include "theme.h"
#include "timelinepanel.h"
#include "titlebar.h"
#include "toolbox.h"
#include "toolpresets.h"
#include "toolsettings.h"
#include "valuescrub.h"

#include <DockAreaWidget.h>
#include <DockManager.h>
#include <DockWidget.h>
#include <DockWidgetTab.h>
#include <FloatingDockContainer.h>

#include <QSlider>
#include <QMouseEvent>
#include <QAbstractSpinBox>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QByteArray>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QColor>
#include <QCoreApplication>
#include <QCursor>
#include <QDialog>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHash>
#include <QImage>
#include <QInputDialog>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QMimeData>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QMetaObject>
#include <QObject>
#include <QOpenGLWidget>
#include <QPlainTextEdit>
#include <QPoint>
#include <QPointF>
#include <QPointer>
#include <QRect>
#include <QSettings>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSize>
#include <QSizeF>
#include <QSizePolicy>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStatusTipEvent>
#include <QString>
#include <QStringList>
#include <QTabWidget>
#include <QTextEdit>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVariant>
#include <QVariantList>
#include <QWidget>
#include <QWindow>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace mainwindow;

namespace mainwindow {

// Espaces de travail prédéfinis, dans l'ordre du menu Fenêtre › Espace de travail
const QStringList kBuiltinWorkspaces = {QStringLiteral("coreTools"), QStringLiteral("essentials"), QStringLiteral("graphicAndWeb"), QStringLiteral("motion"),
                                        QStringLiteral("painting"), QStringLiteral("photography"), QStringLiteral("pixelArt")};

QStringList deletedWorkspaces() { return QSettings().value(QStringLiteral("workspace/deletedBuiltin")).toStringList(); }

} // namespace mainwindow

namespace {
// Le groupe de comptage que montre la barre d'options : l'actif, ou celui qui serait créé en premier
img::CountGroup shownCountGroup(const img::Document& doc)
{
    if (doc.countGroups.empty()) return Session::countDefaults();
    return doc.countGroups[static_cast<size_t>(std::clamp(doc.activeCountGroup, 0, static_cast<int>(doc.countGroups.size()) - 1))];
}

constexpr int kLayoutVersion = 15; // à augmenter quand les panneaux changent : l'ancienne disposition est ignorée

// Fenêtres flottantes d'ADS rattachées à la fenêtre principale (fenêtre parente : xdg_toplevel.set_parent
// sous Wayland, WM_TRANSIENT_FOR sous X11), comme les panneaux flottants de Photoshop : elles restent devant
// elle, sans entrée dans la barre des tâches. ADS les crée sans parent (cmake/patch-qtads.cmake) et ne les
// garde devant que sous X11 ; sous Wayland, un clic dans la fenêtre principale ou le lâcher d'un panneau
// sur elle (ADS active alors la fenêtre qui reçoit le dépôt) les faisait passer derrière.
// La fenêtre parente est donnée à l'affichage, avant que Qt ne crée la fenêtre du système.
// Pour Qt, sans widget parent, les raccourcis de la fenêtre principale (Ctrl+Q, Ctrl+Z, les lettres des outils) n'y valent
// pas : une touche qu'aucun champ du panneau ne demande lance la commande d'ici.
class FloatingParent : public QObject {
public:
    explicit FloatingParent(MainWindow* main) : QObject(main), main_(main) {}

protected:
    bool eventFilter(QObject* obj, QEvent* e) override
    {
        auto* floating = qobject_cast<ads::CFloatingDockContainer*>(obj);
        if (floating && e->type() == QEvent::Move && floating->isVisible() && (QGuiApplication::mouseButtons() & Qt::LeftButton)) main_->trackPanelDrag(floating);
        // Des fichiers déposés sur un panneau flottant s'ouvrent, comme sur un panneau de la fenêtre principale
        if (floating && (e->type() == QEvent::DragEnter || e->type() == QEvent::DragMove || e->type() == QEvent::Drop)) {
            auto* drop = static_cast<QDropEvent*>(e);
            if (!drop->mimeData()->hasUrls()) return false;
            drop->acceptProposedAction();
            QStringList files;
            for (const QUrl& url : drop->mimeData()->urls())
                if (url.isLocalFile()) files << url.toLocalFile();
            if (e->type() == QEvent::Drop) main_->openFiles(MainWindow::inNameOrder(files));
            return true;
        }
        if (e->type() == QEvent::KeyPress && run_) { // la touche dont la commande vient d'être trouvée : pour elle seule
            qApp->removeEventFilter(this);
            const auto run = std::exchange(run_, nullptr);
            if (static_cast<QKeyEvent*>(e)->key() != key_) return false;
            run();
            return true;
        }
        if (floating && e->type() == QEvent::ShortcutOverride && !e->isAccepted()) {
            const auto* key = static_cast<QKeyEvent*>(e);
            if (auto run = mainShortcut(*key)) {
                run_ = std::move(run);
                key_ = key->key();
                qApp->installEventFilter(this);
                e->accept(); // la touche arrive alors telle quelle, au filtre ci-dessus d'abord
                return true;
            }
        }
        if (floating && e->type() == QEvent::KeyRelease) QCoreApplication::sendEvent(main_, e); // fin d'un outil temporaire
        if (e->type() != QEvent::Show) return false;
        if (!floating || !floating->windowHandle() || floating->windowHandle()->transientParent()) return false;
        floating->windowHandle()->setTransientParent(main_->windowHandle());
        return false;
    }

private:
    std::function<void()> mainShortcut(const QKeyEvent& e) const
    {
        QList<QKeySequence> keys{QKeySequence(e.keyCombination())};
        // Un signe tapé avec Maj, comme « + » ou « ? », se compare aussi sans elle
        if (const QString text = e.text(); text.size() == 1 && text[0].isPrint() && !text[0].isLetter())
            keys << QKeySequence(QKeyCombination(e.modifiers() & ~Qt::ShiftModifier, static_cast<Qt::Key>(text[0].unicode())));
        const auto window = [](Qt::ShortcutContext c) { return c == Qt::WindowShortcut || c == Qt::ApplicationShortcut; };
        const auto ours = [this](const QAction* a) { // pas les actions d'une boîte ouverte à côté
            return std::ranges::any_of(a->associatedObjects(), [this](QObject* o) {
                const auto* w = qobject_cast<QWidget*>(o);
                return w && (qobject_cast<QMenu*>(o) || w->window() == main_);
            });
        };
        for (const QKeySequence& k : keys) {
            for (QAction* a : main_->findChildren<QAction*>())
                if (a->isEnabled() && ours(a) && window(a->shortcutContext()) && a->shortcuts().contains(k)) {
                    if (e.isAutoRepeat() && !a->autoRepeat()) return [] {};
                    return [a = QPointer(a), main = main_] { if (a) main->triggerByKey(a); };
                }
            for (QShortcut* s : main_->findChildren<QShortcut*>())
                if (s->isEnabled() && window(s->context()) && s->parentWidget() && s->parentWidget()->window() == main_ && s->keys().contains(k)) {
                    if (e.isAutoRepeat() && !s->autoRepeat()) return [] {};
                    return [s = QPointer(s)] { if (s) emit s->activated(); };
                }
        }
        return {};
    }

    MainWindow* main_;
    std::function<void()> run_;
    int key_ = 0;
};
} // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent)
{
    ValueScrub::install();
    FieldCalc::install();
    watchMenuPicks();
    colorui::loadSettings();
    img::silentpath::onLateAnswer(this, [this] { // d'un autre fil
        QMetaObject::invokeMethod(this, [this] {
            if (colorui::settleSettings()) colorSettingsChanged();
            if (pluginsAwaited_) loadPlugins(true);
        }, Qt::QueuedConnection);
    });
    monitorprofile::watch(this, [this] { colorSettingsChanged(); });
    setWindowTitle(QStringLiteral("Imagine"));
    resize(1500, 920);
    // Sans cadre du système : la barre de titre d'Imagine porte les menus, le titre et les boutons (PhotoCraft)
    // ou, au choix des préférences, le cadre du système (PhotoCraft #1271)
    systemTitleBar_ = QSettings().value(QStringLiteral("prefs/systemTitleBar")).toBool();
    setWindowFlag(Qt::FramelessWindowHint, !systemTitleBar_);
    menuBar_ = new ColorMenuBar;
    titleBar_ = new TitleBar(this, menuBar_, systemTitleBar_);
    setMenuWidget(titleBar_);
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
    // Pas de panneaux masqués sur le bord (onglets verticaux d'ADS) : Photoshop réduit les panneaux en icônes
    pages_ = new QStackedWidget(this);
    setCentralWidget(pages_);
    dm_ = new DM(pages_);
    pages_->addWidget(dm_);
    dm_->setStyleSheet(dm_->styleSheet() + theme::dockStyleSheet());
    for (auto* place : dm_->findChildren<ads::CDockOverlay*>()) new DropMarks(place);
    connect(dm_, &DM::dockAreaCreated, this, &MainWindow::installPanelMenu);
    auto* floatingParent = new FloatingParent(this);
    connect(dm_, &DM::floatingWidgetCreated, floatingParent,
            [this, floatingParent](ads::CFloatingDockContainer* f) {
                f->setAcceptDrops(true);
                f->setStyleSheet(dm_->styleSheet()); // sans parent, elle n'en hérite pas : l'onglet actif ne se distinguait pas
                // Qt ne dit au gestionnaire de fenêtres X11 à quelle fenêtre elle appartient que pour ce genre de fenêtre : sinon, un
                // panneau rétabli avec l'espace de travail restait derrière la principale
                if (QGuiApplication::platformName() == QLatin1String("xcb")) {
                    f->setWindowFlag(Qt::Tool); // les raccourcis de la fenêtre principale y répondent aussi
                    f->setAttribute(Qt::WA_X11NetWmWindowTypeDialog); // KDE cache les fenêtres d'outils quand une autre application est devant
                }
                f->installEventFilter(floatingParent);
            });

    // Une fenêtre qui reçoit son premier widget OpenGL après son affichage est recréée (elle clignote) :
    // ce widget vide lui donne dès le départ le bon type de surface.
    if (GlView::available()) {
        auto* warm = new QOpenGLWidget(this);
        warm->setGeometry(0, 0, 0, 0);
        warm->hide();
    }

    // Le dossier d'une exportation n'a pas pu être mis sur disque : à la suite du message de cette exportation (PhotoCraft #5420)
    filebands::showExportNotice = [w = QPointer<MainWindow>(this)](const QString& notice) {
        if (!w) return;
        const QString now = w->statusBar()->currentMessage();
        w->statusBar()->showMessage(now.isEmpty() ? notice : now + QLatin1Char(' ') + notice, 15000);
    };

    prefs_ = Preferences::load();
    ColorMenu::showColors = prefs_.showMenuColors;
    legacyChannels_ = QSettings().value(QStringLiteral("prefs/useLegacyChannelShortcuts")).toBool();
    legacyUndo_ = QSettings().value(QStringLiteral("prefs/useLegacyUndoShortcuts")).toBool();
    if (keepToolSettings) loadToolSettings(QSettings(), tools_); // réglages des outils du lancement précédent
    createBars();
    if (keepToolSettings) { // chaque case de la barre et chaque lettre retrouvent leur dernier outil (PhotoCraft #3569)
        std::vector<Tool> recent;
        for (const QVariant& v : QSettings().value(QStringLiteral("tools/recentTools")).toList())
            if (const int t = v.toInt(); t >= 0 && t <= static_cast<int>(Tool::OutlineFill)) recent.push_back(static_cast<Tool>(t));
        toolBox_->setRecentTools(recent);
    }
    createDocks();
    createMenus();
    {
        // Bouton fx : Options de fusion, puis les effets, comme le menu Calque › Style de calque ; les commandes existent dès ici
        auto* fxMenu = new QMenu(this);
        for (const char* id : std::initializer_list<const char*>{"layer.layerStyle.blendingOptions", nullptr, "layer.layerStyle.bevelEmboss", "layer.layerStyle.stroke",
                               "layer.layerStyle.innerShadow", "layer.layerStyle.innerGlow", "layer.layerStyle.satin", "layer.layerStyle.colorOverlay",
                               "layer.layerStyle.gradientOverlay", "layer.layerStyle.patternOverlay", "layer.layerStyle.outerGlow",
                               "layer.layerStyle.dropShadow"}) {
            if (!id) fxMenu->addSeparator();
            else if (QAction* act = commands_.value(QLatin1String(id))) fxMenu->addAction(act);
        }
        layersPanel_->setStyleMenu(fxMenu);
    }
    QAction* quick = commands_[QStringLiteral("select.editInQuickMaskMode")];
    const auto quickTip = [this, quick] {
        QString title = quick->isChecked() ? tr("Quitter le mode Masque") : tr("Modifier en mode Masque");
        if (!quick->shortcut().isEmpty()) title += QStringLiteral(" (%1)").arg(theme::shownKeys(quick->shortcut()));
        toolBox_->quickMaskButton()->setToolTip(title + QLatin1Char('\n') + tr("Double-cliquez pour modifier les options du mode Masque"));
    };
    connect(quick, &QAction::changed, this, quickTip);
    quickTip();
    connect(qGuiApp, &QGuiApplication::fontDatabaseChanged, this, &MainWindow::updateOpenTypeActions, Qt::QueuedConnection);
    characterPanel_->bindJapaneseFeatures(commands_[QStringLiteral("type.openType.proportionalMetrics")], panelJapanese_[0], panelJapanese_[1]);
    rebuildToolShortcuts(); // les touches des commandes sont connues
    applyPreferences();

    // Barre d'état comme au bas d'une fenêtre de document de Photoshop : zoom, puis informations
    zoomField_ = new QLineEdit;
    zoomField_->setObjectName(QStringLiteral("statusZoom"));
    zoomField_->setFixedWidth(std::max(68, zoomField_->fontMetrics().horizontalAdvance(fullwindow::percent(CanvasWidget::maxZoom())) + 20)); // « 3 200,00 % »
    zoomField_->setFrame(false);
    zoomField_->setStyleSheet(QStringLiteral("QLineEdit { background: transparent; }"));
    connect(zoomField_, &QLineEdit::editingFinished, this, [this] {
        // Une valeur tapée puis Entrée : le zoom, comme dans Photoshop (« 50 », « 50 % », « 33,3 », « 1/3 »)
        setZoomText(currentCanvas(), zoomField_);
    });
    infoLabel_ = new QLabel;
    infoLabel_->setObjectName(QStringLiteral("statusInfo"));
    infoButton_ = new QToolButton;
    infoButton_->setObjectName(QStringLiteral("statusInfoMenu"));
    infoButton_->setAutoRaise(true);
    infoButton_->setIcon(icons::get(QStringLiteral("chevron-right")));
    infoButton_->setIconSize({12, 12});
    infoButton_->setPopupMode(QToolButton::InstantPopup);
    infoButton_->setStyleSheet(QStringLiteral("QToolButton::menu-indicator { image: none; }"));
    {
        statusInfo_ = static_cast<StatusInfo>(std::clamp(QSettings().value(QStringLiteral("status/info"), 0).toInt(), 0, 11));
        infoButton_->setMenu(statusMenu(infoButton_, [this] { return currentCanvas(); }));
    }
    statusBar()->addWidget(zoomField_);
    // Exposition 32 bits : un curseur qui ne change que l'aperçu ; un double-clic le remet à zéro
    struct ExposureSlider : QSlider {
        ExposureSlider() : QSlider(Qt::Horizontal) {}
        void mouseDoubleClickEvent(QMouseEvent*) override { setValue(0); }
    };
    exposureSlider_ = new ExposureSlider;
    exposureSlider_->setObjectName(QStringLiteral("statusExposure"));
    exposureSlider_->setAccessibleName(tr("Exposition 32 bits"));
    exposureSlider_->setToolTip(tr("Régler l'exposition de l'aperçu 32 bits, sans changer l'image. Double-cliquez pour revenir à zéro"));
    exposureSlider_->setRange(-2000, 2000);
    exposureSlider_->setSingleStep(10);
    exposureSlider_->setPageStep(100);
    exposureSlider_->setFixedWidth(140);
    connect(exposureSlider_, &QSlider::valueChanged, this, [this](int hundredths) {
        CanvasWidget* c = currentCanvas();
        if (!c) return;
        img::ViewColor v = c->viewColor();
        v.hdr.exposure = static_cast<float>(hundredths) / 100.f;
        c->setViewColor(v);
        updateStatus();
    });
    statusBar()->addWidget(exposureSlider_);
    statusBar()->addWidget(infoLabel_);
    statusBar()->addWidget(infoButton_);

    QSettings settings;
    restoreGeometry(settings.value(QStringLiteral("window/geometry")).toByteArray());
    defaultDocks_ = dm_->saveState(); // « Les indispensables », base des espaces prédéfinis
    if (settings.value(QStringLiteral("window/layoutVersion")).toInt() == kLayoutVersion) {
        const QByteArray layout = settings.value(QStringLiteral("window/docks")).toByteArray();
        restoreIconColumns(settings.value(QStringLiteral("window/iconColumns")).toList());
        layoutRestored_ = !layout.isEmpty() && dm_->restoreState(layout);
        syncIconPanels();
        if (settings.contains(QStringLiteral("window/icons"))) panelIcons_->setShown(settings.value(QStringLiteral("window/icons")).toStringList());
        closeSavedIcons(settings.value(QStringLiteral("window/iconColumns")).toList());
        workspace_ = settings.value(QStringLiteral("workspace/current"), workspace_).toString();
    } else {
        // Ancienne disposition ignorée : les espaces gardés avec elle aussi
        settings.remove(QStringLiteral("workspace/modified"));
        settings.remove(QStringLiteral("workspace/saved"));
        settings.remove(QStringLiteral("workspace/custom"));
        settings.remove(QStringLiteral("workspace/current"));
    }
    if (workspace_.startsWith(QLatin1String("custom:")) ? !customWorkspaces().contains(workspace_.mid(7)) : !kBuiltinWorkspaces.contains(workspace_))
        workspace_ = QStringLiteral("essentials");
    if (QStringList deleted = deletedWorkspaces(); deleted.removeAll(workspace_) > 0) // l'espace actif n'est jamais supprimé
        settings.setValue(QStringLiteral("workspace/deletedBuiltin"), deleted);
    setWorkspaceLocked(settings.value(QStringLiteral("workspace/locked"), false).toBool());
    restoreOptionsPlace();
    refreshWorkspaceMenu();
    new DockSizes(dm_);
    fitIconColumn();
    connect(QApplication::clipboard(), &QClipboard::dataChanged, this, &MainWindow::updateActions);
    createHome();
    currentChanged();
    documentio::beforeOverwrite = [this] { waitForSave(); };
}

MainWindow::~MainWindow()
{
    dropLateSave();
    BrushLibrary::instance().importImage = nullptr;
    img::silentpath::onLateAnswer(this, {});
    for (int i = 0; i < area_->count(); ++i)
        if (auto* canvas = canvasAt(i)) canvas->session()->dropLate(); // plus personne pour en recevoir le résultat
    hide(); // cachées plus tard, par ~QWidget, les vues préviendraient une fenêtre déjà détruite
}

void MainWindow::createHome()
{
    home_ = new HomeScreen;
    pages_->addWidget(home_);
    connect(home_, &HomeScreen::shown, this, &MainWindow::refreshHome);
    connect(home_, &HomeScreen::newRequested, command(QStringLiteral("file.new")), &QAction::trigger);
    connect(home_, &HomeScreen::openRequested, command(QStringLiteral("file.open")), &QAction::trigger);
    connect(home_, &HomeScreen::openRecent, this, &MainWindow::openRecent);
    connect(home_, &HomeScreen::removeRecent, this, &MainWindow::removeRecent);
    connect(home_, &HomeScreen::clearRecent, command(QStringLiteral("file.openRecent.clear")), &QAction::trigger);
    connect(home_, &HomeScreen::returnRequested, this, [this] { setHomeVisible(false); });
    connect(toolBox_, &ToolBox::screenModeClicked, this, [this](bool back) { chooseScreenMode((screenMode_ + (back ? 2 : 1)) % 3); });
    connect(toolBox_, &ToolBox::screenModeChosen, this, [this](int mode) {
        chooseScreenMode(mode);
        toolBox_->setScreenMode(screenMode_); // le plein écran a pu être refusé
    });
    connect(optionsBar_, &OptionsBar::homeRequested, command(QStringLiteral("window.home")), &QAction::trigger);
    connect(optionsBar_, &OptionsBar::searchRequested, this, [this] {
        command(QStringLiteral("edit.search"))->trigger();
        optionsBar_->searchButton()->setChecked(searchOpen_);
    });
    connect(optionsBar_->workspaceButton()->menu(), &QMenu::aboutToShow, this, &MainWindow::fillWorkspaceButton);
    connect(area_, &DocumentArea::openRequested, command(QStringLiteral("file.open")), &QAction::trigger);
    for (auto it = commands_.cbegin(); it != commands_.cend(); ++it)
        if (it.key().startsWith(QLatin1String("window.panel.")))
            connect(it.value(), &QAction::triggered, this, [this] { setHomeVisible(false); });
}

void MainWindow::setHomeVisible(bool visible)
{
    if (!home_ || visible == (pages_->currentWidget() == home_)) return;
    if (visible) {
        if (screenMode_ == 2 || tabs_->count() == 0) setScreenMode(0);
        homeHidden_ = panelsHidden_; // masqués par Tab : rendus, puis masqués de nouveau en quittant l'accueil
        if (panelsHidden_ != 0) {
            panelsHidden_ = 0;
            updateChrome();
        }
        closeFlyouts();
        restoreOptions_ = !optionsBar_->isHidden();
        restoreTools_ = !toolBox_->isHidden();
        if (!optionsFloating_) optionsBar_->hide(); // flottante, elle reste sur l'accueil (PhotoCraft #19792)
        toolBox_->hide();
        statusBar()->hide();
        // ADS garde les panneaux détachés et leurs onglets pour le prochain affichage du gestionnaire.
        dm_->hideManagerAndFloatingWidgets();
        home_->setHasDocument(tabs_->count() > 0);
        pages_->setCurrentWidget(home_);
        home_->setFocus();
        showSearch(searchOpen_);
    } else {
        optionsBar_->setVisible(restoreOptions_);
        toolBox_->setVisible(restoreTools_);
        statusBar()->setVisible(screenMode_ == 0);
        pages_->setCurrentWidget(dm_);
        showSearch(searchOpen_);
        fitIconColumn();
        if (homeHidden_ != 0) {
            panelsHidden_ = std::exchange(homeHidden_, 0);
            updateChrome();
        }
        if (CanvasWidget* c = currentCanvas()) c->setFocus();
    }
}

void MainWindow::refreshHome()
{
    const QSettings settings;
    QStringList paths;
    if (prefs_.showHomeRecentFiles) paths = settings.value(QStringLiteral("files/recent")).toStringList().mid(0, prefs_.recentFiles);
    HomeScreen::keepStored(paths);
    if (!home_ || !home_->isVisible()) return;
    QHash<QString, QImage> previews;
    // Pour un document ouvert, montrer aussi les modifications qui ne sont pas encore enregistrées.
    for (int i = 0; i < tabs_->count() && !paths.isEmpty(); ++i) {
        Session* s = canvasAt(i)->session();
        if (s->path().isEmpty()) continue;
        const QString path = QFileInfo(s->path()).absoluteFilePath();
        if (paths.contains(path) && !previews.contains(path)) previews.insert(path, s->thumbnail(256));
    }
    home_->setRecent(paths, settings.value(QStringLiteral("files/recentOpened")).toMap(), previews);
}

// ---------------------------------------------------------------- construction

void MainWindow::createBars()
{
    dynamicText_ = new QAction(icons::get("type-dynamic"), tr("Texte dynamique"), this);
    dynamicText_->setObjectName(QStringLiteral("dynamicTextToggle"));
    dynamicText_->setToolTip(tr("Texte dynamique : ajuster chaque ligne à la largeur de son cadre"));
    dynamicText_->setCheckable(true);
    dynamicText_->setEnabled(false);
    connect(dynamicText_, &QAction::triggered, this, &MainWindow::switchDynamicText);
    optionsBar_ = new OptionsBar(&tools_);
    for (QToolButton* b : optionsBar_->findChildren<QToolButton*>(QStringLiteral("textDynamic"))) b->setDefaultAction(dynamicText_); // un par outil Texte
    addToolBar(Qt::TopToolBarArea, optionsBar_);
    toolBox_ = new ToolBox(&tools_);
    addToolBar(isRightToLeft() ? Qt::RightToolBarArea : Qt::LeftToolBarArea, toolBox_); // de droite à gauche, elle passe à droite (PhotoCraft)
    // Posées sur l'image quand elles reparaissent au bord ou en plein écran (screenmodes.cpp) : jamais transparentes
    for (QWidget* bar : std::initializer_list<QWidget*>{titleBar_, optionsBar_, toolBox_}) bar->setAutoFillBackground(true);

    connect(toolBox_, &ToolBox::toolSelected, this, &MainWindow::setTool);
    connect(toolBox_, &ToolBox::toolClicked, this, &MainWindow::toolClicked);
    connect(toolBox_, &ToolBox::customizeRequested, this, [this] {
        if (comparing()) statusBar()->showMessage(waitingRefusal(QStringLiteral("edit.toolbar")), 5000);
        else commands_[QStringLiteral("edit.toolbar")]->trigger();
    });
    connect(toolBox_->colorWell(), &ColorWell::changed, this, &MainWindow::colorsChanged);
    connect(toolBox_->colorWell(), &ColorWell::foregroundPicked, this, [this] { recolorSelected(false); });
    connect(toolBox_->quickMaskButton(), &QToolButton::clicked, this, [this] {
        if (removeHolds()) return toolBox_->quickMaskButton()->setChecked(false);
        commands_[QStringLiteral("select.editInQuickMaskMode")]->trigger();
    });
    connect(toolBox_, &ToolBox::quickMaskDoubleClicked, this, [this] {
        if (removeHolds()) return;
        // Le premier clic a déjà basculé le mode. Le double-clic le laisse actif et ouvre ses options
        // pour le seul document qui a reçu le geste (#14012).
        QTimer::singleShot(0, this, [this, s = QPointer<Session>(idleSession())] {
            if (!s || s != idleSession()) return;
            if (!s->inQuickMask()) commands_[QStringLiteral("select.editInQuickMaskMode")]->trigger();
            if (!s || s != idleSession()) return;
            const auto& channels = s->doc().channels;
            const auto it = std::find_if(channels.begin(), channels.end(), [](const auto& c) { return c.quickMask; });
            if (it != channels.end()) channelOptions(static_cast<int>(it - channels.begin()));
        });
    });
    connect(optionsBar_, &OptionsBar::changed, this, &MainWindow::brushChanged);
    connect(optionsBar_, &OptionsBar::gripDragged, this, &MainWindow::dragOptions);
    connect(optionsBar_, &OptionsBar::compareToolChosen, this, [this](Tool tool) { setTool(tool); });
    connect(optionsBar_, &OptionsBar::compareClosed, this, [this] { endCompare(); });
    connect(optionsBar_, &OptionsBar::compareViewChosen, this, &MainWindow::chooseCompareView);
    connect(optionsBar_, &OptionsBar::adjustmentLayerRequested, this, &MainWindow::addBrushAdjustment);
    connect(optionsBar_, &OptionsBar::mixerCommand, this, [this](const QString& id) { commands_[id]->trigger(); });
    connect(optionsBar_, &OptionsBar::colorsChanged, this, &MainWindow::colorsChanged);
    connect(optionsBar_, &OptionsBar::artboardBackgroundChosen, this, [this] {
        if (Session* s = idleSession()) recorder::boardBackground(*s, tools_.artboard.next, true);
    });
    // Outil Plan de travail : la taille va au plan choisi (son coin haut gauche reste), sinon au prochain plan
    connect(optionsBar_, &OptionsBar::artboardSizeChosen, this, [this](int width, int height, const QString& preset) {
        CanvasWidget* c = currentCanvas();
        const int b = c && c->session()->doc().hasActive() ? img::artboardOf(c->session()->doc(), c->session()->doc().active()) : -1;
        if (b < 0) {
            tools_.artboard.width = width;
            tools_.artboard.height = height;
            return;
        }
        const img::Rect r = c->session()->doc().layer(b).artboard->rect;
        if (preset.isEmpty() && c->session()->selectedArtboards().size() > 1) { // le côté tapé seulement
            c->session()->setArtboardSizes(width != r.w ? std::optional(width) : std::nullopt, height != r.h ? std::optional(height) : std::nullopt);
            return;
        }
        c->session()->setArtboardRect(b, QRect(r.x, r.y, width, height), false, preset.isEmpty() ? std::nullopt : std::optional(preset.toStdString()));
    });
    connect(optionsBar_, &OptionsBar::zoomActualRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->gliding([c] { c->zoomActual(); });
    });
    connect(optionsBar_, &OptionsBar::transformEdited, this, [this] {
        if (CanvasWidget* c = currentCanvas()) {
            c->update();
            emit c->transformChanged(); // une valeur saisie déplace aussi la boîte dans Navigation
        }
    });
    // La même case que dans Préférences › Outils
    connect(optionsBar_, &OptionsBar::referencePointShown, this, [this](bool on) {
        prefs_.showReferencePoint = tools_.showReferencePoint = on;
        prefs_.save();
        if (CanvasWidget* c = currentCanvas()) c->update();
    });
    // La barre des tâches contextuelle épinglée retrouve sa place d'un lancement à l'autre (PhotoCraft #19762)
    ContextTaskBar::sharedPlace() = {QSettings().value(QStringLiteral("taskBar/pinned"), false).toBool(), {}, {}, {}};
    if (const QVariant at = QSettings().value(QStringLiteral("taskBar/at")); at.isValid()) ContextTaskBar::sharedPlace().at = at.toPoint();
    // Outils Texte
    connect(optionsBar_, &OptionsBar::textPanelsToggled, this, [this] { togglePanel(QStringLiteral("character")); });
    connect(optionsBar_, &OptionsBar::warpTextRequested, this, [this] { commands_[QStringLiteral("type.warpText")]->trigger(); });
    connect(optionsBar_, &OptionsBar::familyHovered, this, &MainWindow::previewTextFamily);
    connect(optionsBar_, &OptionsBar::textColorTried, this, &MainWindow::previewTextColor);
    connect(optionsBar_, &OptionsBar::shapeColorTried, this, &MainWindow::previewShapeColor);
    connect(optionsBar_, &OptionsBar::textOptionsChanged, this, [this] {
        if (CanvasWidget* c = currentCanvas(); c && c->textTarget()) {
            applyTextOptions();
            return;
        }
        // Sans texte : la couleur choisie devient la couleur de premier plan, comme dans Photoshop
        const bool chosen = tools_.textChange().fields & img::CharPatch::Color; // pas la couleur d'un outil prédéfini
        const QColor color = codedColor(tools_.text.color);
        if (chosen) tools_.presetTextColor.reset();
        applyTextOptions();
        if (chosen && color != tools_.foreground) {
            tools_.foreground = color;
            colorsChanged();
        }
    });
    connect(optionsBar_, &OptionsBar::sliceOrderRequested, this, [this](int order) {
        Session* s = idleSession();
        if (s && s->selectedSlices().size() == 1 && !s->slicesLocked()) s->reorderSlice(s->selectedSlices()[0], static_cast<Session::SliceOrder>(order));
    });
    connect(optionsBar_, &OptionsBar::slicePromoteRequested, this, [this] {
        Session* s = idleSession();
        if (!s || !s->selectedAutoSlice() || s->slicesLocked()) return;
        if (const uint32_t id = s->promoteSlice(*s->selectedAutoSlice())) s->selectSlices({id});
    });
    connect(optionsBar_, &OptionsBar::sliceDivideRequested, this, &MainWindow::divideSelectedSlice);
    connect(optionsBar_, &OptionsBar::sliceAlignRequested, this, [this](int mode) {
        if (Session* s = idleSession()) s->alignSlices(mode);
    });
    connect(optionsBar_, &OptionsBar::sliceOptionsRequested, this, &MainWindow::editSliceOptions);
    connect(optionsBar_, &OptionsBar::slicesFromGuidesRequested, this, [this] {
        if (Session* s = idleSession()) s->slicesFromGuides();
    });
    connect(optionsBar_, &OptionsBar::alignRequested, this, &MainWindow::alignFromBar);
    connect(optionsBar_, &OptionsBar::alignToChanged, this, &MainWindow::updateActions);
    connect(optionsBar_, &OptionsBar::autoAlignRequested, this, &MainWindow::autoAlignLayers);
    connect(optionsBar_, &OptionsBar::distributeRequested, this, [this](int kind) {
        static constexpr const char* names[] = {"topEdges", "verticalCenters", "bottomEdges", "leftEdges", "horizontalCenters", "rightEdges"};
        if (kind >= 0 && kind < 6) commands_[QStringLiteral("layer.distribute.") + QLatin1String(names[kind])]->trigger(); // les actions l'enregistrent
    });
    connect(optionsBar_, &OptionsBar::objectRefreshRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->refreshObjectFinder();
    });
    connect(optionsBar_, &OptionsBar::subjectRequested, this, [this] {
        // Bouton de la barre d'options : « Échantillonner tous les calques » de l'outil actif
        const bool all = tools_.tool == Tool::ObjectSelection ? tools_.object.allLayers
                         : tools_.tool == Tool::QuickSelection ? tools_.quick.allLayers
                                                               : tools_.wand.allLayers;
        selectSubject(all);
    });
    connect(optionsBar_, &OptionsBar::selectAndMaskRequested, this, [this] { selectAndMask(false); });
    connect(optionsBar_, &OptionsBar::textCommitRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->commitText();
    });
    connect(optionsBar_, &OptionsBar::textCancelRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->cancelText();
    });
    connect(optionsBar_, &OptionsBar::textOrientationRequested, this, [this] {
        CanvasWidget* c = currentCanvas();
        const std::vector<int> texts = textCommandLayers();
        const img::Layer* l = texts.empty() ? nullptr : &c->session()->doc().layer(texts.back());
        // Le texte en cours tourne sans finir sa saisie (PhotoCraft #34015) ; bouton grisé sans calque de texte
        if (c && c->isEditingText()) setTextVertical(!c->editedContent()->vertical);
        else if (l) setTextVertical(!l->text->vertical);
    });
    connect(optionsBar_, &OptionsBar::transformCommitRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->applyTransform();
    });
    connect(optionsBar_, &OptionsBar::transformCancelRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->cancelTransform();
    });
    connect(optionsBar_, &OptionsBar::warpToggleRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->toggleWarp();
    });
    connect(optionsBar_, &OptionsBar::warpGridRequested, this, &MainWindow::changeWarpGrid);
    connect(optionsBar_, &OptionsBar::warpResetRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->resetWarp();
    });
    connect(optionsBar_, &OptionsBar::warpPicked, this, [this] {
        if (CanvasWidget* c = currentCanvas(); c && c->isTransforming()) c->setFocus();
    });
    connect(optionsBar_, &OptionsBar::warpEdited, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->warpChanged();
    });
    connect(optionsBar_, &OptionsBar::puppetEdited, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->puppetOptionsChanged();
        // La case « Afficher le maillage » et Affichage › Afficher › Filet restent d'accord
        if (QAction* a = command(QStringLiteral("view.show.mesh")); a && tools_.transform.puppet) {
            const QSignalBlocker block(a);
            a->setChecked(tools_.transform.puppet->showMesh);
        }
    });
    connect(optionsBar_, &OptionsBar::puppetRemoveAllRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->puppetRemoveAll();
    });
    connect(optionsBar_, &OptionsBar::puppetDepthRequested, this, [this](int delta) {
        if (CanvasWidget* c = currentCanvas()) c->puppetDepth(delta);
    });
    connect(optionsBar_, &OptionsBar::puppetRotationRequested, this, [this](bool fixed, double degrees) {
        if (CanvasWidget* c = currentCanvas()) c->puppetSetRotation(fixed ? std::optional<double>(degrees) : std::nullopt);
    });
    connect(optionsBar_, &OptionsBar::perspectiveModeRequested, this, [this](bool warping) {
        if (CanvasWidget* c = currentCanvas()) c->perspectiveSetMode(warping);
    });
    connect(optionsBar_, &OptionsBar::perspectiveStraightenRequested, this, [this](int how) {
        if (CanvasWidget* c = currentCanvas()) c->perspectiveStraighten(how == 0 ? img::Straighten::Vertical : how == 1 ? img::Straighten::Horizontal : img::Straighten::Auto);
    });
    connect(optionsBar_, &OptionsBar::perspectiveResetRequested, this, [this] {
        CanvasWidget* c = currentCanvas();
        if (!c || !c->isPerspectiveWarping()) return;
        std::vector<img::PerspectivePlane> planes = tools_.transform.perspective->planes;
        for (auto& p : planes) p.dst = p.src; // Supprimer la déformation : les plans reprennent leur disposition
        c->perspectiveSetPlanes(std::move(planes), tools_.transform.perspective->selected);
    });
    connect(optionsBar_, &OptionsBar::cropCommitRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->commitCrop();
    });
    connect(optionsBar_, &OptionsBar::pathSelectionRequested, this, [this] { pathAction(PathsPanel::Action::Selection, true); });
    connect(optionsBar_, &OptionsBar::pathAlignRequested, this, [this](int group, int index) {
        if (CanvasWidget* c = currentCanvas()) c->alignSelectedSubpaths(group, index);
    });
    connect(optionsBar_, &OptionsBar::pathArrangeRequested, this, [this](int how) {
        if (CanvasWidget* c = currentCanvas()) c->arrangeSelectedSubpaths(how);
    });
    connect(optionsBar_, &OptionsBar::pathMaskRequested, this, [this] {
        // Comme Calque › Masque vectoriel › Tracé sélectionné ; le tracé en cours de dessin, terminé d'abord (PhotoCraft make_mask)
        if (CanvasWidget* c = currentCanvas(); c && idleSession()) c->endPath();
        if (QAction* a = command(QStringLiteral("layer.vectorMask.currentPath")); a && a->isEnabled()) a->trigger();
    });
    connect(optionsBar_, &OptionsBar::pathShapeRequested, this, [this] {
        Session* s = idleSession();
        if (!s) return;
        // Une image en couleurs indexées n'a pas de calques : la commande le dit et ne change rien (PhotoCraft #33443)
        if (s->doc().color.format.mode == img::ColorMode::Indexed) {
            QMessageBox::warning(this, tr("Imagine"), tr("Impossible de créer une forme, car l'image est en couleurs indexées. Convertissez-la en couleurs RVB."));
            return;
        }
        if (CanvasWidget* c = currentCanvas()) c->endPath(); // le tracé en cours de dessin, terminé d'abord
        const int target = s->targetPath();
        const QColor fill = tools_.shape.fill.isValid() ? tools_.shape.fill : tools_.foreground;
        if (target == Session::kLayerPath || s->shapeFromPath(target, s->docColor(toToolColor(fill)), ToolState::shapeStroke(tools_.shape), tools_.shape.alignEdges, ToolState::shapeFill(tools_.shape)) < 0)
            QMessageBox::warning(this, tr("Imagine"), tr("Aucun tracé pour créer une forme : dessinez-en un avec la Plume ou choisissez-en un dans le panneau Tracés."));
    });
    connect(optionsBar_, &OptionsBar::shapeFillChanged, this, [this] {
        // Comme dans Photoshop, le Fond s'applique aussi au calque de forme actif
        Session* s = idleSession();
        const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
        if (!l || !l->shape || !l->fill) return;
        const ToolState::ShapeSettings& o = tools_.shape;
        if (o.noFill) return s->setShapeFill(s->doc().active(), std::nullopt);
        img::FillContent f = o.fillPaint ? *o.fillPaint : *l->fill;
        if (!o.fillPaint) {
            f.kind = img::FillContent::Kind::Solid;
            f.color = img::codedRgb(s->docColor(toToolColor(o.fill)));
        }
        s->setShapeFill(s->doc().active(), std::move(f));
    });
    connect(optionsBar_, &OptionsBar::shapeFillGradientRequested, this, [this] {
        // L'aperçu suit sur le calque de forme actif ; sans lui, le dégradé est celui de la forme suivante
        Session* s = idleSession();
        const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
        if (l && l->shape && l->fill) {
            editShapeFillGradient(this, s, s->doc().active(), tools_);
            return syncShapeOptions(); // la pastille a pu suivre l'aperçu d'une boîte annulée
        }
        if (auto f = editToolGradient(this, tools_.shape.fillPaint.get(), tools_, false)) {
            tools_.shape.fillPaint = std::make_shared<const img::FillContent>(std::move(*f));
            tools_.shape.noFill = false;
            optionsBar_->refresh();
        }
    });
    connect(optionsBar_, &OptionsBar::shapeSizeRequested, this, [this](double width, double height) {
        Session* s = currentSession();
        const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
        if (!l || !l->shape) return;
        // Trait dynamique : L sa longueur, H son épaisseur, dans son propre repère (PhotoCraft #13250)
        if (const img::LiveShape* live = l->vmask ? img::liveShape(*l->vmask) : nullptr; live && img::lineFrameSize(*live)) {
            const QString refusal = s->lineSizeRefusal(s->doc().active(), width, height);
            if (!s->resizeLine(s->doc().active(), width, height) && !refusal.isEmpty()) {
                statusBar()->showMessage(refusal, 8000);
                syncShapeOptions(); // les champs reprennent la taille gardée
            }
        } else
            s->resizeShape(s->doc().active(), width, height);
    });
    connect(optionsBar_, &OptionsBar::shapeAlignEdgesChanged, this, [this](bool on) {
        if (Session* s = idleSession()) s->setShapeAlignEdges(s->doc().active(), on);
        syncShapeOptions();
    });
    connect(optionsBar_, &OptionsBar::shapeStrokeChanged, this, [this](OptionsBar::StrokeChange change) {
        Session* s = idleSession();
        const auto* layer = s ? s->doc().activeLayer() : nullptr;
        if (!layer || !layer->shape || layer->pixelsLocked()) return;
        auto next = ToolState::shapeStroke(tools_.shape);
        // Un réglage de la barre ne remplace pas l'opacité, la peinture ni les tirets importés des autres champs.
        if (next && layer->stroke) {
            auto stroke = *layer->stroke;
            if (change == OptionsBar::StrokeChange::Color) {
                if (stroke.width <= 0) stroke.width = next->width; // une couleur rend le contour visible
                stroke.color = next->color;
                stroke.paint.reset();
            } else if (change == OptionsBar::StrokeChange::Width) {
                stroke.width = next->width;
            } else {
                stroke.align = next->align;
                stroke.cap = next->cap;
                stroke.join = next->join;
                stroke.dashes = next->dashes;
                stroke.dashOffset = next->dashOffset;
            }
            next = std::move(stroke);
        }
        s->setShapeStroke(s->doc().active(), std::move(next));
    });
    connect(optionsBar_, &OptionsBar::shapeStrokePaintRequested, this, [this](img::FillContent::Kind kind) {
        Session* s = idleSession();
        const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
        if (l && l->shape) {
            editShapeStrokePaint(this, s, s->doc().active(), tools_, kind);
            return syncShapeOptions();
        }
        if (kind != img::FillContent::Kind::Gradient) return;
        ToolState::ShapeSettings& o = tools_.shape;
        if (auto f = editToolGradient(this, o.strokePaint.get(), tools_, true)) {
            o.strokePaint = std::make_shared<const img::FillContent>(std::move(*f));
            if (!o.stroke.isValid()) o.stroke = Qt::white;
            if (o.strokeWidth <= 0) o.strokeWidth = 3;
            optionsBar_->refresh();
        }
    });
    optionsBar_->componentsChosen = [this] {
        CanvasWidget* c = currentCanvas();
        return c && !c->pathSelection().empty();
    };
    connect(optionsBar_, &OptionsBar::pathOpChosen, this, [this](img::PathOp op) {
        if (CanvasWidget* c = currentCanvas()) c->setSelectedSubpathsOp(op);
    });
    optionsBar_->cropDocument = [this] {
        const Session* s = currentSession();
        return s ? std::pair{s->docRect().size(), s->doc().resolution} : std::pair{QSize(), 72.0};
    };
    connect(optionsBar_, &OptionsBar::toolLetterTyped, this, [this](char key, bool shift) {
        const QKeySequence typed((shift ? QStringLiteral("Shift+") : QString()) + QLatin1Char(key));
        if (const auto it = std::ranges::find_if(toolShortcuts_, [&](const QShortcut* s) { return s->key() == typed; }); it != toolShortcuts_.end()) emit (*it)->activated();
    });
    connect(optionsBar_, &OptionsBar::canvasFocusRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->setFocus(Qt::OtherFocusReason);
    });
    connect(optionsBar_, &OptionsBar::cropRefitRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->refitCrop();
    });
    connect(optionsBar_, &OptionsBar::cropSelectionRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->takeCropSelection();
    });
    connect(optionsBar_, &OptionsBar::cropSwapRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->swapCrop();
    });
    connect(optionsBar_, &OptionsBar::cropResetRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->resetCrop();
    });
    connect(optionsBar_, &OptionsBar::cropCancelRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->cancelCrop();
    });
    connect(optionsBar_, &OptionsBar::straightenRequested, this, [this](bool keepSize) {
        if (CanvasWidget* c = currentCanvas()) c->straightenLayer(keepSize);
    });
    connect(optionsBar_, &OptionsBar::viewAngleRequested, this, [this](double degrees) {
        if (tools_.rotateAll) {
            for (int i = 0; i < tabs_->count(); ++i)
                if (auto* c = canvasAt(i)) c->setViewAngle(degrees);
        } else if (CanvasWidget* c = currentCanvas()) {
            c->setViewAngle(degrees);
        }
    });
    connect(optionsBar_, &OptionsBar::clearSamplersRequested, this, [this] {
        if (Session* s = currentSession()) s->setSamplers({});
    });
    // Outil Comptage : les réglages du groupe actif vont au document (et à son historique)
    connect(optionsBar_, &OptionsBar::countGroupChosen, this, [this](int g) {
        if (Session* s = currentSession()) s->setActiveCountGroup(g);
    });
    connect(optionsBar_, &OptionsBar::countVisibilityToggled, this, [this] {
        if (Session* s = currentSession()) s->editCountGroup([](img::CountGroup& g) { g.visible = !g.visible; }, tr("Visibilité du groupe de comptage"));
    });
    connect(optionsBar_, &OptionsBar::countNewGroupRequested, this, [this] {
        Session* s = currentSession();
        if (!s) return;
        bool ok = true;
        const QString name = QInputDialog::getText(this, tr("Nom du groupe de comptage"), tr("Nom :"), QLineEdit::Normal,
                                                   tr("Groupe de comptage %1").arg(s->doc().countGroups.size() + 1), &ok);
        if (ok) s->newCountGroup(name.trimmed());
    });
    connect(optionsBar_, &OptionsBar::countRenameRequested, this, [this] {
        Session* s = currentSession();
        if (!s || s->doc().countGroups.empty()) return;
        const img::CountGroup& g = s->doc().countGroups[static_cast<size_t>(std::clamp(s->doc().activeCountGroup, 0, static_cast<int>(s->doc().countGroups.size()) - 1))];
        bool ok = true;
        const QString name = QInputDialog::getText(this, tr("Nom du groupe de comptage"), tr("Nom du groupe de comptage :"), QLineEdit::Normal,
                                                   QString::fromStdString(g.name), &ok).trimmed();
        if (ok && !name.isEmpty() && name.toStdString() != g.name)
            s->editCountGroup([n = name.toStdString()](img::CountGroup& grp) { grp.name = n; }, tr("Renommer le groupe de comptage"));
    });
    connect(optionsBar_, &OptionsBar::countDeleteGroupRequested, this, [this] {
        if (Session* s = currentSession()) s->deleteCountGroup();
    });
    connect(optionsBar_, &OptionsBar::countClearRequested, this, [this] {
        if (Session* s = currentSession()) s->clearCount();
    });
    connect(optionsBar_, &OptionsBar::countColorRequested, this, [this] {
        Session* s = currentSession();
        if (!s) return;
        const img::CountGroup g = shownCountGroup(s->doc());
        const QColor c = ColorPickerDialog::getColor(toolColor(g.color), this, tr("Couleur du comptage"), true);
        if (c.isValid())
            s->editCountGroup([color = s->keptColor(toToolColor(c))](img::CountGroup& grp) { grp.color = color; },
                              tr("Couleur du groupe de comptage"), true);
    });
    connect(optionsBar_, &OptionsBar::countSizesEdited, this, [this](int marker, int label) {
        Session* s = currentSession();
        if (!s) return;
        const img::CountGroup g = shownCountGroup(s->doc());
        if (g.markerSize == marker && g.labelSize == label) return;
        s->editCountGroup([marker, label](img::CountGroup& grp) {
            grp.markerSize = marker;
            grp.labelSize = label;
        }, g.labelSize == label ? tr("Taille des marqueurs de comptage") : tr("Taille des étiquettes de comptage"), true); // PhotoCraft #11763
    });
    // Outil Annotation
    connect(optionsBar_, &OptionsBar::notesClearAllRequested, this, [this] {
        Session* s = currentSession();
        if (s && !s->doc().notes.empty() && confirmNotes(tr("Voulez-vous vraiment supprimer toutes les annotations ?"))) s->clearNotes();
    });
    connect(optionsBar_, &OptionsBar::noteAuthorEdited, this, [this](const QString& author) {
        if (Session* s = currentSession()) s->setNoteAuthor(s->selectedNote(), author);
    });
    connect(optionsBar_, &OptionsBar::noteColorEdited, this, [this](const QColor& c) {
        if (Session* s = currentSession())
            s->setNoteColor(s->selectedNote(), {static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue()), 255});
    });
    connect(optionsBar_, &OptionsBar::notesPanelRequested, this, [this] {
        if (docks_[QStringLiteral("notes")]->isVisible() || stripOf(QStringLiteral("notes"))) togglePanel(QStringLiteral("notes"));
        else showPanel(QStringLiteral("notes"));
    });
    connect(optionsBar_, &OptionsBar::contentMoveAnswered, this, [this](bool apply) {
        CanvasWidget* c = currentCanvas();
        if (!c) return;
        if (apply) c->commitContentMoveBox();
        else c->cancelContentMoveBox();
    });
    connect(optionsBar_, &OptionsBar::removeAnswered, this, [this](bool apply) {
        CanvasWidget* c = currentCanvas();
        if (!c) return;
        if (apply) c->commitRemove();
        else c->cancelRemove();
    });
    connect(optionsBar_, &OptionsBar::usePatternRequested, this, [this] {
        Session* s = currentSession();
        if (!s || currentCanvas()->isStroking() || !canPaint(s)) return;
        if (currentCanvas()->refusedEmptyArea({})) return;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        s->patchWithPattern(tools_.pattern);
        QApplication::restoreOverrideCursor();
    });
    connect(optionsBar_, &OptionsBar::rulerScaleToggled, this, &MainWindow::rulerChanged);
    connect(optionsBar_, &OptionsBar::rulerClearRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->clearRuler();
    });
    connect(optionsBar_, &OptionsBar::mergeComponentsRequested, this, [this] {
        // Ce que fond PhotoCraft (merge_target) : la Sélection directe, le tracé de ses points choisis ; elle et la Sélection
        // de tracé, le tracé qu'elles visent ; les plumes et les outils de forme, le calque de forme en mode Forme, sinon le
        // masque vectoriel visé, le tracé choisi, ou le tracé de travail même caché. Il faut deux composants au moins
        Session* s = idleSession();
        CanvasWidget* c = currentCanvas();
        if (!s || !c) return;
        c->endPath(); // le tracé en cours de dessin, terminé d'abord
        const Tool tool = tools_.tool;
        const bool selects = tool == Tool::PathSelection || tool == Tool::DirectSelection;
        const bool shapes = !selects && (ToolState::shapeTool(tool) ? tools_.shape.mode == ToolState::ShapeMode::Shape : tools_.penShape);
        const int target = [&] {
            if (shapes) return Session::kLayerPath;
            if (tool == Tool::DirectSelection && !c->pathSelection().empty()) return s->editedPath();
            if (s->editingVectorMask() && (!selects || s->activePath() == -1)) return Session::kLayerPath;
            if (selects) return s->toolPath();
            return s->chosenPath() != -1 ? s->chosenPath() : s->shownWorkPath(true);
        }();
        const QString step = tool == Tool::PathSelection ? tr("Combiner les composants du tracé") : tr("Fusionner les composants de forme"); // (PhotoCraft #13290)
        if (target == Session::kLayerPath && !shapes && s->editingVectorMask()) {
            if (!s->mergeVectorMask(step)) refuseOpenMerge();
            return;
        }
        if (target == Session::kLayerPath || (selects && target == -1)) return combineShapes(-1);
        img::Path* path = s->pathAt(target);
        if (!path || path->components().size() < 2) return;
        if (!img::canBakePath(*path)) return refuseOpenMerge();
        if (target != s->activePath()) s->editPath(target); // fondu sans être choisi ; caché, il se montre à nouveau
        else s->editPath(-1);
        *path = img::bakePath(*path);
        s->pathEdited(step);
    });
    connect(optionsBar_, &OptionsBar::fitOnScreenRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) fitOnScreen(c, false);
    });
    connect(optionsBar_, &OptionsBar::fillScreenRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) fitOnScreen(c, true);
    });
    // Double-clic sur l'outil Zoom : 100 % ; sur la Main : taille écran (Photoshop) ; sur la Rotation : la vue droite (PhotoCraft #18744)
    connect(toolBox_, &ToolBox::toolDoubleClicked, this, [this](Tool t) {
        if (t == Tool::Zoom) commands_[QStringLiteral("view.actualPixels")]->trigger();
        else if (t == Tool::Hand) commands_[QStringLiteral("view.fitOnScreen")]->trigger();
        else if (t == Tool::RotateView) emit optionsBar_->viewAngleRequested(0);
    });

    // Raccourcis des outils : la lettre prend l'outil du groupe, Maj + lettre passe au suivant.
    rebuildToolShortcuts();
    // Tab : masquer ou montrer les panneaux, les outils et la barre d'options ; Maj + Tab : les panneaux seuls (Photoshop).
    // Dans un champ ou pendant la saisie d'un texte, la touche garde son rôle
    auto* tab = new QShortcut(QKeySequence(Qt::Key_Tab), this);
    auto* shiftTab = new QShortcut(QKeySequence(Qt::SHIFT | Qt::Key_Tab), this);
    const auto tabKey = [this, tab, shiftTab](bool shift) {
        if (home_ && home_->isVisible()) {
            focusNextPrevChild(!shift);
            return;
        }
        QWidget* fw = QApplication::focusWidget();
        CanvasWidget* c = currentCanvas();
        const bool typing = (c && c->isEditingText()) || qobject_cast<QLineEdit*>(fw) || qobject_cast<QAbstractSpinBox*>(fw) ||
                            qobject_cast<QTextEdit*>(fw) || qobject_cast<QPlainTextEdit*>(fw);
        // Dans les listes du filtre des calques, la touche passe au contrôle suivant et laisse les panneaux (PhotoCraft #27802)
        const auto inFilterRow = [](const QWidget* w) {
            for (; w; w = w->parentWidget())
                if (w->objectName() == QLatin1String("layerFilterRow")) return true;
            return false;
        };
        if ((typing && fw) || inFilterRow(fw)) {
            // La touche rendue au champ, sans repasser par ces raccourcis
            for (QShortcut* sc : {tab, shiftTab}) sc->setEnabled(false);
            QKeyEvent press(QEvent::KeyPress, shift ? Qt::Key_Backtab : Qt::Key_Tab, shift ? Qt::ShiftModifier : Qt::NoModifier);
            QCoreApplication::sendEvent(fw, &press);
            for (QShortcut* sc : {tab, shiftTab}) sc->setEnabled(true);
            return;
        }
        togglePanels(!shift);
    };
    connect(tab, &QShortcut::activated, this, [tabKey] { tabKey(false); });
    connect(shiftTab, &QShortcut::activated, this, [tabKey] { tabKey(true); });
    // Autres raccourcis de Photoshop sans commande de menu
    const auto key = [this](const char* sequence, std::function<void()> run) {
        connect(new QShortcut(QKeySequence(QLatin1String(sequence)), this), &QShortcut::activated, this, run);
    };
    key("X", [this] {
        if (removeHolds()) return;
        tools_.swapColors();
        colorsChanged();
    });
    key("D", [this] {
        tools_.resetColors();
        colorsChanged();
    });
    key("Alt+Backspace", [this] {
        // Rien sur un ton direct ciblé quand le calque actif verrouille ses pixels ; le Pinceau et Edition › Remplir y
        // peignent (PhotoCraft #28475)
        if (const Session* s = currentSession(); s && s->spotTarget() && s->doc().color.format.mode != img::ColorMode::Multichannel)
            if (const img::Layer* l = s->doc().activeLayer(); l && l->pixelsLocked()) return;
        fillWith(false);
    });
    key("Ctrl+Backspace", [this] { fillWith(true); });
    // Avec Maj : en conservant les zones transparentes (PhotoCraft #249)
    key("Alt+Shift+Backspace", [this] { fillWith(false, true); });
    key("Ctrl+Shift+Backspace", [this] { fillWith(true, true); });
    // Remplir avec l'historique (edit.fillHistory de PhotoCraft) : la source de la Forme d'historique
    key("Ctrl+Alt+Backspace", [this] {
        Session* s = currentSession();
        if (!s || currentCanvas()->isStroking() || !canPaint(s, true)) return;
        if (const QString why = s->fillHistory({}, tr("Remplir")); !why.isEmpty()) QMessageBox::warning(this, tr("Remplir"), why);
    });
    // Une copie fusionnée, sans toucher aux calques d'origine (Photoshop ; PhotoCraft #217)
    key("Ctrl+Alt+Shift+E", [this] { stampLayers(true); });
    key("Ctrl+Alt+E", [this] { stampLayers(false); });
    // « \ » : le masque de fusion du calque actif en surimpression, ou l'image (Photoshop)
    key("\\", [this] {
        if (Session* s = currentSession(); s && s->hasMask()) s->setMaskView(s->maskView() ? 0 : 2); // du noir et blanc, l'image (PhotoCraft #19800)
    });
    // Barre d'espace enfoncée, F passe à la couleur suivante autour de l'image (Photoshop)
    const auto cycle = [this](int step) {
        if (CanvasWidget* c = currentCanvas(); c && c->spaceHeld())
            setPasteboardChoice((prefs_.pasteboard[static_cast<size_t>(pasteboardSlot(c->session()))] + (step > 0 ? 1 : 5)) % 6);
        else if (currentCanvas()) setScreenMode((screenMode_ + (step > 0 ? 1 : 2)) % 3); // sans document, rien (PhotoCraft #9349)
    };
    key("F", [cycle] { cycle(1); });
    key("Shift+F", [cycle] { cycle(-1); });
}

// La fenêtre flottante d'un panneau prend sa taille : jamais montré, il aurait les 640 × 480 de Qt
static void ownSize(ads::CDockWidget* d, const QWidget* content)
{
    if (content) d->resize(content->sizeHint().expandedTo(content->minimumSize()).expandedTo(QSize(260, 240)).boundedTo(QSize(480, 600)) + QSize(0, 60));
}

void MainWindow::createDocks()
{
    // Zone centrale de l'espace de travail, également accessible sans document par Échap depuis l'accueil.
    area_ = new DocumentArea;
    tabs_ = area_->tabs();
    area_->viewSize = [](const QWidget* view) {
        const auto* canvas = static_cast<const CanvasWidget*>(view);
        const img::Document& d = canvas->session()->doc();
        return DocumentArea::ViewSize{QSizeF(d.width(), d.height()), canvas->placedZoom(), canvas->chromeSize()};
    };
    area_->documentOf = [](const QWidget* view) -> const void* { return static_cast<const CanvasWidget*>(view)->session(); };
    area_->nameOf = [](const QWidget* view) { return static_cast<const CanvasWidget*>(view)->session()->title(); };
    tabs_->tabBar()->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(tabs_->tabBar(), &QWidget::customContextMenuRequested, this, [this](QPoint pos) {
        const int index = tabs_->tabBar()->tabAt(pos);
        if (index < 0) return emptyTabBarMenu(tabs_->tabBar()->mapToGlobal(pos));
        QWidget* front = area_->frontTab();
        tabs_->setCurrentIndex(index); // le menu porte sur l'onglet cliqué
        execContextMenu(tabContextItems(front), tabs_->tabBar()->mapToGlobal(pos));
    });
    // Le vide à droite du dernier onglet appartient à l'ensemble, pas à la barre (PhotoCraft #27776)
    tabs_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(tabs_, &QWidget::customContextMenuRequested, this, [this](QPoint pos) {
        const QRect bar = tabs_->tabBar()->geometry();
        if (pos.y() >= bar.top() && pos.y() <= bar.bottom() && !bar.contains(pos)) emptyTabBarMenu(tabs_->mapToGlobal(pos));
    });
    connect(tabs_, &QTabWidget::currentChanged, this, &MainWindow::currentChanged);
    // La requête reste d'une ouverture du volet à l'autre, tant qu'on ne change pas de document entre-temps (PhotoCraft #26538)
    connect(tabs_, &QTabWidget::currentChanged, this, [this] {
        if (searchPanel_ && !searchOpen_) searchPanel_->setQuery(QString());
    });
    connect(area_, &DocumentArea::closeRequested, this, [this](int index) { closeTab(index); });
    connect(area_, &DocumentArea::documentMoved, this, &MainWindow::updateActions);
    connect(area_, &DocumentArea::tabMenuRequested, this, [this](QWidget* view, QPoint at) {
        QWidget* front = currentCanvas();
        tabs_->setCurrentIndex(area_->indexOf(view));
        execContextMenu(tabContextItems(front, true), at);
    });
    connect(area_, &DocumentArea::titleMenuRequested, this, [this](QWidget* view, QPoint at) {
        tabs_->setCurrentIndex(area_->indexOf(view)); // les commandes portent sur ce document, devenu actif
        execContextMenu(titleBarItems(), at);
    });
    connect(area_, &DocumentArea::floatingPressed, this, [](QWidget* view) { static_cast<CanvasWidget*>(view)->ignoreActivatingClick(); });
    connect(area_, &DocumentArea::panesAboutToGo, this, [this] { // statusBar_ ne part pas avec le pied qui la porte
        if (!statusBar_ || !documents_ || statusBar_->parentWidget() == documents_) return;
        const bool shown = !statusBar_->isHidden();
        documents_->layout()->addWidget(statusBar_);
        statusBar_->setVisible(shown);
    });
    connect(area_, &DocumentArea::panesChanged, this, [this] {
        if (zoomField_) updateStatus();
    });

    auto* central = new ads::CDockWidget(dm_, tr("Documents"));
    central->setObjectName(QStringLiteral("documents"));
    // La barre d'état est au bas de la zone des documents, entre les colonnes de panneaux, et non sur toute la largeur
    // de la fenêtre (PhotoCraft #19805)
    documents_ = new QWidget;
    documents_->setObjectName(QStringLiteral("documentsPage"));
    statusBar_ = new QStatusBar;
    statusBar_->setSizeGripEnabled(false);
    statusBar_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed); // ne retient pas la largeur de la zone
    auto* column = new QVBoxLayout(documents_);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    column->addWidget(area_, 1);
    column->addWidget(statusBar_);
    documentsHost_ = new QWidget; // la page en sort quand les panneaux sont masqués (screenmodes.cpp)
    auto* host = new QVBoxLayout(documentsHost_);
    host->setContentsMargins(0, 0, 0, 0);
    host->addWidget(documents_);
    // Les panneaux peuvent prendre presque toute la place : il reste une bande de 30 pixels (PhotoCraft #28299)
    documentsHost_->setMinimumSize(30, 30);
    central->setWidget(documentsHost_, ads::CDockWidget::ForceNoScrollArea);
    central->setMinimumSizeHintMode(ads::CDockWidget::MinimumSizeHintFromContentMinimumSize);
    edgeTimer_ = new QTimer(this);
    edgeTimer_->setInterval(50);
    connect(edgeTimer_, &QTimer::timeout, this, [this] {
        if (!edgeClock_.isValid()) edgeClock_.start();
        trackEdges(QCursor::pos(), edgeClock_.elapsed());
    });
    central->setFeature(ads::CDockWidget::NoTab, true);
    dm_->setCentralWidget(central);

    const auto dock = [this](const char* id, const QString& title, QWidget* content) {
        auto* d = new ads::CDockWidget(dm_, title);
        d->setObjectName(QLatin1String(id));
        d->setWidget(content, ads::CDockWidget::ForceNoScrollArea);
        d->setMinimumSizeHintMode(ads::CDockWidget::MinimumSizeHintFromContentMinimumSize);
        // La colonne des calques, des couches et des tracés va plus bas que les autres (PhotoCraft #28299)
        const bool narrow = d->objectName() == QLatin1String("layers") || d->objectName() == QLatin1String("channels") || d->objectName() == QLatin1String("paths");
        content->setMinimumSize(std::max(content->minimumWidth(), narrow ? LayersPanel::kLeastWidth : 250), std::max(content->minimumHeight(), 100));
        ownSize(d, content);
        docks_.insert(QLatin1String(id), d);
        return d;
    };
    colorPanel_ = new ColorPanel(&tools_);
    auto* swatches = new SwatchesPanel(&tools_);
    layersPanel_ = new LayersPanel;
    layersPanel_->boxChanged = [this] { return !tools_.transform.contentAware && !tools_.transform.puppet && !tools_.transform.perspective && !tools_.transform.isIdentity(); };
    {
        // Un appui dans le panneau valide d'abord le cadre de recadrage en attente ; il agit alors sur le document recadré. Un clic
        // droit s'arrête là (PhotoCraft #17660)
        class CropFirst final : public QObject {
        public:
            CropFirst(MainWindow* w, QWidget* panel) : QObject(w), w_(w), panel_(panel) { qApp->installEventFilter(this); }

        protected:
            bool eventFilter(QObject* o, QEvent* e) override
            {
                if (e->type() == QEvent::ContextMenu && std::exchange(noMenu_, false)) return true;
                if (e->type() == QEvent::MouseButtonPress && o->isWidgetType() && w_->heldPanelPressed(static_cast<QWidget*>(o))) return true;
                if (e->type() != QEvent::MouseButtonPress || !o->isWidgetType() || !panel_ || !panel_->isAncestorOf(static_cast<QWidget*>(o))) return false;
                noMenu_ = false;
                CanvasWidget* c = w_->currentCanvas();
                if (w_->comparing()) { // l'appui finit seulement la comparaison (PhotoCraft #28255)
                    noMenu_ = static_cast<QMouseEvent*>(e)->button() == Qt::RightButton;
                    w_->endCompare();
                    return true;
                }
                if (!c || !c->cropPending() || w_->tools().crop.classic) return false;
                const QPointer<QObject> still(o);
                const bool right = static_cast<QMouseEvent*>(e)->button() == Qt::RightButton;
                c->commitCrop();
                noMenu_ = right;
                if (!still) return true;
                w_->syncCropPreview();
                return w_->layersPanel_->clickPastCrop(o, static_cast<QMouseEvent*>(e)) || right;
            }

        private:
            MainWindow* w_;
            QPointer<QWidget> panel_;
            bool noMenu_ = false;
        };
        new CropFirst(this, layersPanel_);
    }
    layersPanel_->setAdjustmentMenu(adjustmentLayerMenu());
    connect(layersPanel_, &LayersPanel::editStyle, this, [this](int, int kind) {
        openLayerStyle(kind < 0 ? std::nullopt : std::optional(static_cast<img::FxKind>(kind)));
    });
    connect(layersPanel_, &LayersPanel::layerHovered, this, [this](int layer) {
        if (CanvasWidget* c = currentCanvas()) c->setPanelHover(layer);
    });
    connect(layersPanel_, &LayersPanel::artboardLockClicked, this, [this] { setTool(Tool::Artboard); });
    connect(layersPanel_, &LayersPanel::artboardRowClicked, this, [this] {
        if (tools_.tool == Tool::Move) setTool(Tool::Artboard);
    });
    connect(layersPanel_, &LayersPanel::fieldLeft, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->setFocus();
    });
    connect(layersPanel_, &LayersPanel::editAdjustment, this, [this](int layer) { editAdjustmentLayer(layer); });
    connect(layersPanel_, &LayersPanel::editContentsRequested, this, [this](int) { editSmartContents(); });
    connect(layersPanel_, &LayersPanel::editSmartFilterRequested, this, [this](int layer, int k) {
        QTimer::singleShot(0, this, [this, layer, k] { editSmartFilter(layer, k); }); // après le double-clic
    });
    connect(layersPanel_, &LayersPanel::smartFilterOptionsRequested, this, [this](int layer, int k) {
        QTimer::singleShot(0, this, [this, layer, k] { smartFilterBlendingOptions(layer, k); });
    });
    connect(layersPanel_, &LayersPanel::deletePressed, this, [this] {
        if (const CanvasWidget* c = currentCanvas(); c && !c->isTransforming() && !c->isEditingText()) deleteKey();
    });
    connect(layersPanel_, &LayersPanel::escapePressed, this, [this] {
        CanvasWidget* c = currentCanvas();
        if (!c) return;
        c->setFocus();
        QKeyEvent press(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(c, &press);
    });
    connect(layersPanel_, &LayersPanel::editTextRequested, this, [this](int layer) {
        CanvasWidget* c = currentCanvas();
        if (c) editTextFrom(c, layer);
    });
    connect(layersPanel_, &LayersPanel::contextMenuRequested, this, [this](int layer, LayersPanel::MenuPart part, QPoint global) {
        const auto items = layerContextItems(layer, static_cast<int>(part));
        const img::Document* d = currentCanvas() ? &currentCanvas()->session()->doc() : nullptr;
        // Les menus réduits n'ont pas les couleurs (PhotoCraft)
        if (part != LayersPanel::MenuPart::Layer || layer < 0 || (d && d->selectedLayers().size() < 2 && !bareLayerItems(*d, layer).empty())) {
            execContextMenu(items, global);
            return;
        }
        QMenu colors; // les couleurs du calque, en bas du menu comme dans Photoshop
        layersPanel_->addColorItems(&colors);
        execContextMenu(items, global, &colors);
    });
    connect(layersPanel_, &LayersPanel::blankVideoEmpty, this, [this] {
        const QString key = QStringLiteral("layers/skipBlankVideoNoPixels");
        if (QSettings().value(key).toBool()) return;
        auto* box = new QMessageBox(QMessageBox::Warning, tr("Avertissement"), tr("Aucun pixel n'est sélectionné."), QMessageBox::Ok, this);
        box->setObjectName(QStringLiteral("blankVideoNoPixels"));
        box->setAttribute(Qt::WA_DeleteOnClose);
        auto* skip = new QCheckBox(tr("Ne plus afficher"));
        box->setCheckBox(skip);
        connect(box, &QDialog::finished, this, [skip, key] {
            if (skip->isChecked()) QSettings().setValue(key, true);
        });
        box->open();
    });
    layersPanel_->endBox = [this] {
        CanvasWidget* c = currentCanvas();
        if (!c || !c->isTransforming()) return true;
        if (!c->applyTransform()) return false;
        c->session()->finishLate(); // l'appui agit sur le résultat
        return !c->isTransforming();
    };
    connect(layersPanel_, &LayersPanel::refused, this, [this](const QString& why) { statusBar()->showMessage(why, 8000); });
    connect(layersPanel_, &LayersPanel::duplicateDialogRequested, this, [this] { duplicateLayerDialog(); });
    connect(layersPanel_, &LayersPanel::newLayerDialog, this, &MainWindow::newLayerDialog);
    connect(layersPanel_, &LayersPanel::newGroupDialog, this, [this](bool fromLayers) {
        commands_[fromLayers ? QStringLiteral("layer.new.groupFromLayers") : QStringLiteral("layer.new.group")]->trigger();
    });
    connect(layersPanel_, &LayersPanel::isolationChanged, this, [this](bool on) {
        commands_[QStringLiteral("select.isolateLayers")]->setChecked(on);
    });
    historyPanel_ = new HistoryPanel;
    historyPanel_->held = [this] {
        const CanvasWidget* c = currentCanvas();
        return (c && c->isTransforming()) || removeHolds(); // une transformation ouverte garde l'état courant, sans rien dire
    };
    connect(historyPanel_, &HistoryPanel::copyRequested, this, [this](int index, bool snapshot) {
        Session* s = idleSession();
        if (!s || s->isTransforming() || removeHolds()) return;
        // Une action enregistre la copie de l'état courant, indépendante des numéros d'états du document.
        if (actionsPanel_->recording()) {
            commands_[QStringLiteral("history.newDocument")]->trigger();
            return;
        }
        if (!snapshot) index = historyPanel_->chooseState(index);
        if (index >= 0 && s == idleSession()) newHistoryDocument(index, snapshot);
    });
    connect(historyPanel_, &HistoryPanel::purgeFileRequested, this, &MainWindow::purgeFileHistory);
    propertiesPanel_ = new PropertiesPanel([this](const QString& id) { return commands_.value(id); }, &tools_);
    connect(propertiesPanel_, &PropertiesPanel::alignRequested, this, &MainWindow::alignFromBar);
    connect(propertiesPanel_, &PropertiesPanel::alignToChanged, this, &MainWindow::updateActions);
    connect(propertiesPanel_, &PropertiesPanel::textChanged, this, [this] { applyTextOptions(); });
    connect(propertiesPanel_, &PropertiesPanel::dynamicTextSwitched, this, &MainWindow::switchDynamicText);
    connect(propertiesPanel_, &PropertiesPanel::dynamicSpacingChanged, this, &MainWindow::setDynamicSpacing);
    connect(propertiesPanel_, &PropertiesPanel::familyHovered, this, &MainWindow::previewTextFamily);
    connect(propertiesPanel_, &PropertiesPanel::textColorTried, this, &MainWindow::previewTextColor);
    connect(propertiesPanel_, &PropertiesPanel::orientationRequested, optionsBar_, &OptionsBar::textOrientationRequested);
    connect(propertiesPanel_, &PropertiesPanel::rulerUnitRequested, this, &MainWindow::setRulerUnit);
    connect(propertiesPanel_, &PropertiesPanel::message, this, [this](const QString& text) { statusBar()->showMessage(text, 8000); });
    connect(propertiesPanel_, &PropertiesPanel::mergeShapesRequested, this, [this] { combineShapes(-1); });
    connect(propertiesPanel_, &PropertiesPanel::editAdjustmentRequested, this, [this](int layer) { editAdjustmentLayer(layer); });
    connect(propertiesPanel_, &PropertiesPanel::smartInterpolationRequested, this, &MainWindow::setSmartInterpolation);
    connect(layersPanel_, &LayersPanel::thumbnailClicked, propertiesPanel_, &PropertiesPanel::showLayerMask);
    connect(layersPanel_, &LayersPanel::propertiesRequested, this, &MainWindow::showProperties);
    propertiesPanel_->setAdjustmentEditor([this](QWidget* host, int index) { buildAdjustmentEditor(host, index); });
    // Pipettes des réglages : la vue de l'image active
    imagepick::setSource(this, {[this]() -> QRect {
                              CanvasWidget* c = currentCanvas();
                              return c && c->isVisible() ? QRect(c->mapToGlobal(QPoint(0, 0)), c->size()) : QRect();
                          },
                          [this](QPoint global) -> std::optional<QPoint> {
                              CanvasWidget* c = currentCanvas();
                              if (!c) return std::nullopt;
                              const QPointF d = c->toDoc(c->unrotate(c->mapFromGlobal(global)));
                              return QPoint(static_cast<int>(std::floor(d.x())), static_cast<int>(std::floor(d.y())));
                          },
                          [this] { return tools_.eyedropperSize; },
                          [this](QPoint global) -> std::optional<QPointF> {
                              CanvasWidget* c = currentCanvas();
                              if (!c) return std::nullopt;
                              return c->toDoc(c->unrotate(c->mapFromGlobal(global)));
                          },
                          [this]() -> QWidget* { return currentCanvas(); }, [this](const QKeyEvent& e) { return viewKeyUnderDialog(e); }, [this] { return prefs_.otherCursors == 1; },
                          [this](ColorPickerDialog& picker) { sampleInto(picker); }});
    connect(propertiesPanel_, &PropertiesPanel::canvasSizeRequested, this, [this](const QRect& r) {
        // Sans avertissement, même si l'image est rognée (règle de PhotoCraft pour ce panneau)
        if (Session* s = idleSession()) s->resizeCanvas(r, s->docColor(toRgba8(tools_.background)));
    });

    // Espace de travail « Les indispensables », comme PhotoCraft : à droite trois groupes ouverts (Couleur,
    // Propriétés, Calques) et, à leur gauche, la colonne des panneaux réduits en icônes (Navigation, Historique,
    // Formes).
    panelIcons_ = new PanelIcons;
    panelIcons_->addGroup({{QStringLiteral("navigator"), tr("Navigation"), QStringLiteral("compass"), navigatorPanel_ = new NavigatorPanel},
                           {QStringLiteral("histogram"), tr("Histogramme"), QStringLiteral("chart-line"), histogramPanel_ = new HistogramPanel},
                           {QStringLiteral("info"), tr("Informations"), QStringLiteral("info"), infoPanel_ = new InfoPanel}});
    panelIcons_->addGroup({{QStringLiteral("history"), tr("Historique"), QStringLiteral("history"), historyPanel_},
                           {QStringLiteral("actions"), tr("Actions"), QStringLiteral("play"), actionsPanel_ = new ActionsPanel},
                           {QStringLiteral("layerComps"), tr("Compositions de calques"), QStringLiteral("copy"),
                            layerCompsPanel_ = new LayerCompsPanel}});
    // Formes et Paramètres de forme : la forme de l'outil actif ; le panneau suit l'outil et la barre d'options
    brushSettingsPanel_ = new BrushSettingsPanel(&tools_);
    BrushLibrary::instance().importImage = [this](const QString& path) { return importBrushImage(path); };
    brushSettingsPanel_->inBitmap = [this] {
        const Session* s = currentSession();
        return s && s->doc().color.format.mode == img::ColorMode::Bitmap;
    };
    connect(brushSettingsPanel_, &BrushSettingsPanel::changed, this, [this] {
        optionsBar_->refresh();
        if (brushesPanel_) brushesPanel_->refresh();
        if (CanvasWidget* c = currentCanvas()) c->toolChanged(); // curseur à la nouvelle forme
    });
    connect(optionsBar_, &OptionsBar::brushPresetChosen, this, [this](int index) {
        const img::BrushPreset* preset = BrushLibrary::instance().at(index);
        if (!preset) return;
        tools_.pickBrushPreset(*preset, BrushLibrary::instance().rankOf(index));
        if (preset->foreground) colorsChanged();
        else optionsBar_->refresh();
        brushChanged();
    });
    // Une forme récente revient avec sa taille et son outil (PhotoCraft #25077)
    connect(optionsBar_, &OptionsBar::recentBrushChosen, this, [this](int i) {
        if (i < 0 || i >= static_cast<int>(tools_.recentBrushes.size())) return;
        const ToolState::RecentBrush recent = tools_.recentBrushes[static_cast<size_t>(i)];
        const int index = BrushLibrary::instance().indexOf(recent.name, recent.rank);
        if (index < 0) return;
        if (tools_.tool != recent.tool) setTool(recent.tool);
        if (tools_.tool != recent.tool) return;
        const img::BrushPreset preset = *BrushLibrary::instance().at(index);
        tools_.pickBrushPreset(preset, recent.rank);
        tools_.activeBrush().resizeWithDual(recent.size);
        if (preset.foreground) colorsChanged();
        else optionsBar_->refresh();
        brushChanged();
    });
    connect(optionsBar_, &OptionsBar::symmetryRequested, this, [this](int mode) { chooseSymmetry(mode); });
    connect(optionsBar_, &OptionsBar::lastSymmetryRequested, this, &MainWindow::restoreLastSymmetry);
    connect(optionsBar_, &OptionsBar::pathSymmetryRequested, this, [this] { pathAction(PathsPanel::Action::Symmetry, false); });
    connect(optionsBar_, &OptionsBar::transformSymmetryRequested, this, &MainWindow::transformSymmetry);
    connect(optionsBar_, &OptionsBar::hideSymmetryRequested, this, [this] {
        if (Session* s = currentSession(); s && s->symmetry()) {
            s->setSymmetryHidden(!s->symmetryHidden());
            recorder::add({.kind = recorder::Kind::Symmetry, .v = {recorder::Op::SymmetryHide, double(s->symmetryHidden())}});
        }
    });
    optionsBar_->symmetryHidden = [this] {
        const Session* s = currentSession();
        return s && s->symmetryHidden();
    };
    optionsBar_->symmetryInForce = [this] {
        const Session* s = currentSession();
        return s ? s->symmetry() : std::nullopt;
    };
    optionsBar_->symmetrySources = [this] {
        const CanvasWidget* c = currentCanvas();
        return std::pair{c && c->session()->canRestoreSymmetry(), c && (c->session()->pathAt(c->session()->activePath()) || c->session()->shownWorkPath() >= 0)};
    };
    connect(optionsBar_, &OptionsBar::brushSettingsToggled, this, [this] { togglePanel(QStringLiteral("brushSettings")); });
    connect(optionsBar_, &OptionsBar::toolPresetChosen, this, &MainWindow::chooseToolPreset);
    connect(optionsBar_, &OptionsBar::toolPresetCreateRequested, this, &MainWindow::createToolPreset);
    connect(optionsBar_, &OptionsBar::toolPresetManagerRequested, this, [this] { presetManager(PresetManagerDialog::Tools); });
    connect(optionsBar_, &OptionsBar::cloneSourceToggled, this, [this] {
        const QString id = QStringLiteral("cloneSource");
        ads::CDockWidget* d = docks_[id];
        if (stripOf(id)) { // réduit en icône : son volet
            togglePanel(id);
            return;
        }
        // Derrière un autre onglet, le panneau passe devant ; montré, il se ferme
        const bool show = d->isClosed() || !d->isCurrentTab();
        d->toggleView(show);
        if (show) d->setAsCurrentTab();
        optionsBar_->setCloneSourceVisible(show);
    });
    connect(brushSettingsPanel_, &BrushSettingsPanel::brushesRequested, this, [this] { showPanel(QStringLiteral("brushes")); });
    brushesPanel_ = new BrushesPanel(&tools_);
    connect(brushesPanel_, &BrushesPanel::brushToolNeeded, this, [this] {
        if (const auto tool = toolForBrush(true)) setTool(*tool);
    });
    connect(brushesPanel_, &BrushesPanel::foregroundChanged, this, &MainWindow::colorsChanged);
    connect(brushesPanel_, &BrushesPanel::changed, this, [this] {
        optionsBar_->refresh();
        brushSettingsPanel_->refresh();
        if (CanvasWidget* c = currentCanvas()) c->toolChanged();
        if (toolPresetsPanel_) toolPresetsPanel_->mark();
    });
    connect(brushesPanel_, &BrushesPanel::brushSettingsRequested, this, [this] { showPanel(QStringLiteral("brushSettings")); });
    panelIcons_->addGroup({{QStringLiteral("brushSettings"), tr("Paramètres de forme"), QStringLiteral("sliders-horizontal"), brushSettingsPanel_},
                           {QStringLiteral("brushes"), tr("Formes"), QStringLiteral("brush"), brushesPanel_}});
    iconsDock_ = new ads::CDockWidget(dm_, tr("Panneaux réduits"));
    iconsDock_->setObjectName(QStringLiteral("panelIcons"));
    iconsDock_->setWidget(panelIcons_, ads::CDockWidget::ForceNoScrollArea);
    iconsDock_->setFeatures(ads::CDockWidget::NoTab);
    dm_->addDockWidget(ads::RightDockWidgetArea, iconsDock_);
    ads::CDockAreaWidget* top = dm_->addDockWidget(ads::RightDockWidgetArea, dock("color", tr("Couleur"), colorPanel_));
    dm_->addDockWidgetTabToArea(dock("swatches", tr("Nuancier"), swatches), top);
    // Panneau Dégradés : un clic choisit le dégradé de l'outil Dégradé, comme dans Photoshop
    gradientsPanel_ = new GradientPicker;
    gradientsPanel_->setObjectName(QStringLiteral("gradientsPanel"));
    gradientsPanel_->enablePanelActions(); // un dégradé glissé sur l'image s'y dépose (PhotoCraft 1a67d02b95)
    connect(gradientsPanel_, &GradientPicker::chosen, this, [this](const img::GradientPreset& preset) {
        if (gradientFillLocked()) return; // rien ne change, pas même l'outil (PhotoCraft #24982)
        tools_.gradient.preset = preset;
        optionsBar_->refresh();
        if (gradientPresetClicked(preset)) recorder::add(img::atn::gradientPresetOp(preset, std::nullopt));
    });
    auto* gradientsView = new PresetPanel(gradientsPanel_);
    gradientsView->addGradientButtons([this] { return tools_.gradient.preset; });
    dm_->addDockWidgetTabToArea(dock("gradients", tr("Dégradés"), gradientsView), top);
    // Panneau Motifs : un clic choisit le motif des outils et de la boîte Remplir
    auto* patterns = new PatternPicker;
    patterns->setObjectName(QStringLiteral("patternsPanel"));
    patterns->enableLibraryActions();
    patterns->offerNew([this] { return commands_.value(QStringLiteral("edit.definePattern"))->isEnabled(); });
    connect(patterns, &PatternPicker::newRequested, this, [this, patterns] { definePattern(patterns->selectedId(), patterns->selectedGroup()); });
    auto* patternsView = new PresetPanel(patterns);
    // Un bouton grisé avec sa commande, créée après les panneaux
    const auto followCommand = [this](QToolButton* button, const QString& id) {
        QTimer::singleShot(0, button, [this, button, id] {
            const auto* command = commands_.value(id);
            const auto follow = [button, command] { button->setEnabled(command->isEnabled()); };
            connect(command, &QAction::changed, button, follow);
            follow();
        });
    };
    followCommand(patternsView->addPatternButtons(), QStringLiteral("edit.definePattern"));
    panelRows_.insert(QStringLiteral("patterns"), [patternsView](QMenu& menu) { patternsView->fillMenu(menu); });
    connect(&PatternLibrary::instance(), &PatternLibrary::storageError, this, [this](const QString& text) { statusBar()->showMessage(text, 8000); });
    connect(patterns, &PatternPicker::chosen, this, [this](const img::Pattern& pattern) {
        tools_.pattern = pattern;
        tools_.patternStampPattern = pattern; // celui du Tampon de motif aussi, quel que soit l'outil (PhotoCraft #31574)
        optionsBar_->refresh();
    });
    dm_->addDockWidgetTabToArea(dock("patterns", tr("Motifs"), patternsView), top);
    ads::CDockAreaWidget* middle = dm_->addDockWidget(ads::BottomDockWidgetArea, dock("properties", tr("Propriétés"), propertiesPanel_), top);
    dm_->addDockWidgetTabToArea(dock("adjustments", tr("Réglages"), adjustmentsPanel()), middle);
    ads::CDockAreaWidget* bottom = dm_->addDockWidget(ads::BottomDockWidgetArea, dock("layers", tr("Calques"), layersPanel_), middle);
    channelsPanel_ = new ChannelsPanel;
    channelsPanel_->setObjectName(QStringLiteral("channelsPanel"));
    connect(channelsPanel_, &ChannelsPanel::maskOptionsRequested, this, &MainWindow::maskDisplayOptions);
    infoRows_ = QSettings().value(QStringLiteral("info/statusRows"), 3).toInt();
    infoHints_ = QSettings().value(QStringLiteral("info/toolHints"), true).toBool();
    toolBox_->colorWell()->shown = [this](const QColor& c) { return wellColor(c); };
    for (auto* well : {toolBox_->colorWell(), colorPanel_->findChild<ColorWell*>()}) well->preparePicker = imagepick::samplesImage;
    infoPanel_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(infoPanel_, &QWidget::customContextMenuRequested, this, [this](QPoint at) {
        emit infoPanel_->rulerUnitsRequested(infoPanel_->mapToGlobal(at));
    });
    connect(infoPanel_, &InfoPanel::rulerUnitsRequested, this, [this](QPoint global) {
        QMenu menu(this);
        addRulerUnits(&menu);
        menu.exec(global);
    });
    // Menu de « #n » du panneau Informations : mode d'affichage du point, ou Supprimer
    connect(infoPanel_, &InfoPanel::samplerModeChanged, this, [this](int i, int mode) {
        if (Session* s = currentSession()) s->setSamplerMode(i, mode);
    });
    connect(infoPanel_, &InfoPanel::samplerDeleteRequested, this, [this](int i) {
        Session* s = currentSession();
        if (!s || i < 0 || i >= static_cast<int>(s->samplers().size())) return;
        std::vector<QPoint> points = s->samplers();
        points.erase(points.begin() + i);
        s->setSamplers(std::move(points));
    });
    connect(channelsPanel_, &ChannelsPanel::deleteMaskRequested, this, [this] {
        if (QAction* a = commands_.value(QStringLiteral("layer.layerMask.delete")); a && a->isEnabled()) a->trigger();
    });
    connect(channelsPanel_, &ChannelsPanel::duplicateRequested, this, &MainWindow::duplicateChannelDialog);
    connect(channelsPanel_, &ChannelsPanel::optionsRequested, this, &MainWindow::channelOptions);
    connect(channelsPanel_, &ChannelsPanel::newChannelRequested, this, [this] {
        Session* s = idleSession();
        if (!s || !s->admitChannel()) return;
        auto o = askNewChannel(this, newChannelStart(s->nextChannelName()));
        if (o && Session::alphaNumber(QString::fromStdString(o->name))) o->name.clear(); // « Alpha N » : le nom automatique (PhotoCraft #31187)
        if (!o || !s->newChannel(*o)) return;
        rememberNewChannel(*o);
        recorder::add({.kind = recorder::Kind::NewChannel, .v = {double(o->selectedAreas), o->color[0], o->color[1], o->color[2], std::round(o->opacity * 100)}, .text = o->name});
    });
    connect(channelsPanel_, &ChannelsPanel::saveSelectionRequested, this, [this] {
        const QPointer<Session> s = idleSession();
        if (!s || !s->doc().hasSelection() || !s->admitChannel()) return;
        auto o = askNewChannel(this, newChannelStart(s->nextChannelName()));
        if (o && Session::alphaNumber(QString::fromStdString(o->name))) o->name.clear();
        if (!o || !s || s != idleSession() || !s->saveSelection(*o)) return; // la boîte d'une autre image n'écrit pas dans celle-ci
        rememberNewChannel(*o);
        recorder::add({.kind = recorder::Kind::SaveSelection, .v = {double(o->selectedAreas), o->color[0], o->color[1], o->color[2], std::round(o->opacity * 100)}, .text = o->name});
    });
    connect(channelsPanel_, &ChannelsPanel::newSpotRequested, this, [this] {
        Session* s = idleSession();
        if (!s || !s->canNewSpot() || !s->admitChannel()) return;
        // Le nom suivant, et l'encre de la dernière fois (PhotoCraft)
        QSettings settings;
        img::AlphaChannel start;
        start.name = s->nextSpotName().toStdString();
        const QColor ink(settings.value(QStringLiteral("channels/spotColor"), QStringLiteral("#ff0000")).toString());
        if (ink.isValid()) start.color = {static_cast<float>(ink.redF()), static_cast<float>(ink.greenF()), static_cast<float>(ink.blueF())};
        start.opacity = static_cast<float>(std::clamp(settings.value(QStringLiteral("channels/spotSolidity"), 0).toInt(), 0, 100)) / 100.f;
        const auto got = askNewSpotChannel(this, start);
        if (!got || !s->newSpotChannel(*got)) return;
        settings.setValue(QStringLiteral("channels/spotColor"), QColor::fromRgbF(got->color[0], got->color[1], got->color[2]).name());
        settings.setValue(QStringLiteral("channels/spotSolidity"), static_cast<int>(std::lround(got->opacity * 100)));
    });
    connect(channelsPanel_, &ChannelsPanel::mergeSpotRequested, this, [this](int k) {
        const QPointer<Session> s = idleSession();
        if (!s || k < 0 || k >= static_cast<int>(s->doc().channels.size())) return;
        // La fusion aplatit les calques : la question d'abord, sauf pour un seul calque ou une fusion refusée (PhotoCraft #27563)
        if (s->doc().layerCount() > 1 && s->canMergeSpot(k) && !(actionsPanel_ && actionsPanel_->playing())) {
            const uint64_t asked = s->history().stateId(s->history().index());
            QMessageBox box(QMessageBox::Question, tr("Imagine"), tr("Aplatir les calques ?"), QMessageBox::Ok | QMessageBox::Cancel, this);
            box.setObjectName(QStringLiteral("mergeSpotFlatten"));
            box.setDefaultButton(QMessageBox::Ok);
            if (box.exec() != QMessageBox::Ok) return;
            // La boîte n'arrête ni le contrôle à distance, ni un travail en cours
            if (!s || currentSession() != s || s->history().stateId(s->history().index()) != asked) {
                QMessageBox::warning(this, tr("Imagine"), tr("Le document a changé. Choisissez de nouveau « Fusionner la couche de ton direct »."));
                return;
            }
        }
        const std::string name = k == s->alphaRow() ? std::string() : s->doc().channels[static_cast<size_t>(k)].name;
        if (s->mergeSpotChannel(k)) recorder::add({.kind = recorder::Kind::MergeSpot, .text = name});
    });
    connect(channelsPanel_, &ChannelsPanel::splitRequested, this, [this] {
        if (splitChannels()) recorder::add({.kind = recorder::Kind::SplitChannels});
    });
    connect(channelsPanel_, &ChannelsPanel::mergeRequested, this, &MainWindow::mergeChannels);
    dm_->addDockWidgetTabToArea(dock("channels", tr("Couches"), channelsPanel_), bottom);
    pathsPanel_ = new PathsPanel;
    connect(pathsPanel_, &PathsPanel::enterPressed, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->putPathAway();
    });
    // Suppr dans Tracés : un outil de tracé supprime le tracé visé, tout autre outil le tracé de travail seul. PhotoCraft y supprime
    // le calque, pas Imagine
    pathsPanel_->deleteKey = [this](bool press) {
        CanvasWidget* c = currentCanvas();
        return c && c->deletePathByKey(press);
    };
    connect(channelsPanel_, &ChannelsPanel::deletePressed, this, [this] {
        if (const CanvasWidget* c = currentCanvas(); c && !c->isTransforming() && !c->isEditingText()) deleteKey();
    });
    connect(pathsPanel_, &PathsPanel::actionRequested, this, [this](PathsPanel::Action a, bool dialog, int operation) {
        // Contour du tracé : les composants choisis avec Sélection de tracé, s'il y en a, sinon tout le tracé (PhotoCraft e2005ee944)
        const Session* s = currentSession();
        const CanvasWidget* c = currentCanvas();
        const bool part = a == PathsPanel::Action::Stroke && s && c && tools_.tool == Tool::PathSelection && s->editedPath() == s->targetPath();
        pathAction(a, dialog, part ? c->selectedComponents() : std::vector<int>(), operation);
    });
    dm_->addDockWidgetTabToArea(dock("paths", tr("Tracés"), pathsPanel_), bottom);
    for (const char* front : {"color", "properties", "layers"}) docks_[QLatin1String(front)]->setAsCurrentTab();
    panelRows_.insert(QStringLiteral("color"), [this](QMenu& m) { colorPanel_->fillPanelMenu(m); });
    panelRows_.insert(QStringLiteral("actions"), [this](QMenu& m) { actionsPanel_->fillMenu(m); });
    panelRows_.insert(QStringLiteral("history"), [this](QMenu& m) { historyPanel_->fillPanelMenu(m); });
    // Appelées à l'ouverture du menu : les panneaux créés plus loin existent alors
    panelRows_.insert(QStringLiteral("swatches"), [this](QMenu& m) {
        if (auto* p = docks_.value(QStringLiteral("swatches")) ? qobject_cast<SwatchesPanel*>(docks_[QStringLiteral("swatches")]->widget()) : nullptr) p->fillMenu(m);
    });
    // Propriétés : avec le masque de fusion pour cible, ses options et ses chargements en sélection (PhotoCraft,
    // properties_masks_flyout)
    panelRows_.insert(QStringLiteral("properties"), [this](QMenu& m) {
        Session* s = currentSession();
        if (!s || s->doc().active() < 0) return;
        const int i = s->doc().active();
        // La coche est commune à ces réglages. Filtre photo retrouve ses valeurs de départ, Isohélie et Vibrance les valeurs
        // par défaut (PhotoCraft #19661).
        if (const auto& a = s->doc().layer(i).adjustment; a && propertiesPanel_->adjustmentShown()) {
            if (!propertiesPanel_->hasAdjustmentMenu()) return;
            auto* automatic = m.addAction(PropertiesPanel::tr("Sélection automatique du paramètre"), this, &PropertiesPanel::setAutoSelectParameter);
            automatic->setCheckable(true);
            automatic->setChecked(PropertiesPanel::autoSelectParameter());
            m.addSeparator();
            if (a->kind == img::Adjustment::Kind::PhotoFilter)
                m.addAction(tr("Réinitialiser les filtres photo"), propertiesPanel_, &PropertiesPanel::restoreAdjustment);
            else if (a->kind == img::Adjustment::Kind::Levels)
                propertiesPanel_->fillLevelsMenu(m);
            else if (a->kind == img::Adjustment::Kind::Vibrance)
                m.addAction(PropertiesPanel::tr("Réinitialiser la vibrance"), propertiesPanel_, &PropertiesPanel::resetToDefaults)
                    ->setEnabled(img::encodeAdjustment(*a) != img::encodeAdjustment({.kind = img::Adjustment::Kind::Vibrance}));
            else
                m.addAction(PropertiesPanel::tr("Réinitialiser l'isohélie"), propertiesPanel_, &PropertiesPanel::resetAdjustment)->setEnabled(a->levels != img::Adjustment{}.levels);
            return;
        }
        if (!s->editingMask() || s->editingFilterMask()) return;
        m.addAction(tr("Options du masque de fusion…"), this, [this] { maskDisplayOptions(); });
        m.addSeparator();
        m.addAction(tr("Ajouter le masque à la sélection"), this, [s, i] { s->selectFromLayer(i, true, img::Mask::Op::Add); });
        m.addAction(tr("Soustraire le masque de la sélection"), this, [s, i] { s->selectFromLayer(i, true, img::Mask::Op::Subtract); });
        m.addAction(tr("Intersection du masque avec la sélection"), this, [s, i] { s->selectFromLayer(i, true, img::Mask::Op::Intersect); });
    });
    panelRows_.insert(QStringLiteral("gradients"), [gradientsView](QMenu& menu) { gradientsView->fillMenu(menu); });
    panelRows_.insert(QStringLiteral("styles"), [this](QMenu& m) { stylesPanel_->fillMenu(m); });
    panelRows_.insert(QStringLiteral("characterStyles"), [this](QMenu& m) { characterStylesPanel_->fillMenu(m); });
    panelRows_.insert(QStringLiteral("paragraphStyles"), [this](QMenu& m) { paragraphStylesPanel_->fillMenu(m); });
    panelRows_.insert(QStringLiteral("brushes"), [this](QMenu& m) { brushesPanel_->fillMenu(m); });
    panelRows_.insert(QStringLiteral("brushSettings"), [this](QMenu& m) { brushSettingsPanel_->fillMenu(m); });
    panelRows_.insert(QStringLiteral("character"), [this](QMenu& m) { characterPanel_->fillMenu(m); });
    panelRows_.insert(QStringLiteral("paragraph"), [this](QMenu& m) {
        const CanvasWidget* c = currentCanvas();
        paragraphPanel_->fillMenu(m, c && (c->isEditingText() || !c->session()->selectedTextLayers().empty()));
    });
    panelRows_.insert(QStringLiteral("toolPresets"), [this](QMenu& m) { toolPresetsPanel_->fillMenu(m); });
    panelRows_.insert(QStringLiteral("channels"), [this](QMenu& m) { channelsPanel_->fillPanelMenu(m); });
    // Tracés : pas de lignes dans PhotoCraft (son menu du clic droit reste dans le panneau)
    panelRows_.insert(QStringLiteral("navigator"), [this](QMenu& m) { navigatorPanel_->fillMenu(m); });
    panelRows_.insert(QStringLiteral("histogram"), [this](QMenu& m) { histogramPanel_->fillMenu(m); });
    panelRows_.insert(QStringLiteral("info"), [this](QMenu& m) {
        // Échantillonnages de couleur : coché et grisé sans point ; décoché, les points se cachent
        Session* s = currentSession();
        const bool available = s && !s->samplers().empty();
        QAction* a = m.addAction(tr("Échantillonnages de couleur"), this, [this] {
            tools_.hideColorSamplers = !tools_.hideColorSamplers;
            updateInfo();
            if (CanvasWidget* c = currentCanvas()) c->update();
        });
        a->setCheckable(true);
        a->setChecked(!available || !tools_.hideColorSamplers);
        a->setEnabled(available);
        m.addSeparator();
        m.addAction(tr("Options de panneau…"), this, &MainWindow::editInfoOptions);
    });
    panelRows_.insert(QStringLiteral("layers"), [this](QMenu& m) {
        addContextItems(m, layersPanelItems());
        // Lignes du panneau lui-même (craft::layers::ui::panel::panel_rows)
        if (!m.isEmpty()) m.addSeparator();
        QMenu* filters = m.addMenu(tr("Options de filtrage"));
        QAction* show = filters->addAction(tr("Afficher les filtres"), this, [this](bool on) { layersPanel_->setFiltersShown(on); });
        show->setCheckable(true);
        show->setChecked(layersPanel_->filtersShown());
        m.addAction(tr("Options de panneau…"), layersPanel_, &LayersPanel::editOptions);
        // Le menu court s'arrête là
        if (const CanvasWidget* c = currentCanvas(); c && c->session()->doc().selectedLayers().size() == 1
            && !simplifiedLayerItems(c->session()->doc().activeOrNone()).empty()) return;
        m.addSeparator();
        m.addAction(tr("Réduire tous les groupes"), this, [this] { layersPanel_->collapseAllGroups(); })->setEnabled(currentCanvas() != nullptr);
        m.addSeparator();
        QAction* clip = m.addAction(tr("Découper les vignettes aux limites du calque"));
        clip->setCheckable(true);
        clip->setChecked(layersPanel_->clipThumbnails());
        connect(clip, &QAction::triggered, this, [this](bool on) { layersPanel_->setThumbnails(layersPanel_->thumbnailSize(), on); });
    });
    const auto floatSized = [this](ads::CDockWidget* d, const QWidget* content) {
        ownSize(d, content);
        return dm_->addDockWidgetFloating(d);
    };
    // Les panneaux de la colonne d'icônes ont aussi leur panneau ADS, fermé tant qu'ils restent dans la colonne.
    // Tiré hors de la colonne (icône ou onglet du volet), le panneau devient un panneau ordinaire qu'on ancre où
    // l'on veut, comme dans Photoshop ; fermé, il quitte l'espace de travail, et Fenêtre le ramène dans la colonne.
    for (const QString& id : panelIcons_->allPanels()) {
        auto* d = new ads::CDockWidget(dm_, panelIcons_->title(id));
        d->setObjectName(id);
        d->setMinimumSizeHintMode(ads::CDockWidget::MinimumSizeHintFromContentMinimumSize);
        // Même taille minimale que les autres panneaux : ancré, il ne peut pas être écrasé à zéro
        if (QWidget* content = panelIcons_->content(id))
            content->setMinimumSize(std::max(content->minimumWidth(), 250), std::max(content->minimumHeight(), 100));
        setIconDockContent(d, nullptr);
        docks_.insert(id, d);
        floatSized(d, panelIcons_->content(id));
        d->toggleView(false);
    }
    // Annotations : panneau flottant, fermé par défaut, comme dans Photoshop
    notesPanel_ = new NotesPanel;
    connect(notesPanel_, &NotesPanel::deleteRequested, this, &MainWindow::askDeleteNote);
    // Styles : panneau flottant, fermé par défaut (absent de « Les indispensables ») ; un clic applique le style
    stylesPanel_ = new StylePicker;
    stylesPanel_->setObjectName(QStringLiteral("stylesPanel"));
    connect(stylesPanel_, &StylePicker::chosen, this, [this](const img::StylePreset& preset, bool add) {
        Session* s = idleSession();
        // L'étape garde le nom du style, comme style.presets.apply de PhotoCraft (#32111)
        if (s && s->applyStylePreset(preset, add)) recorder::add({.kind = recorder::Kind::StylePreset, .v = {double(add)}, .text = preset.name});
        else if (s && s->doc().hasActive() && s->effectsLocked(s->doc().active()))
            statusBar()->showMessage(tr("Impossible de modifier le style : le calque « %1 » est verrouillé.").arg(QString::fromStdString(s->doc().activeLayer()->name)), 5000);
    });
    connect(stylesPanel_, &StylePicker::clearRequested, this, [this] { command(QStringLiteral("layer.layerStyle.clear"))->trigger(); });
    connect(stylesPanel_, &StylePicker::newRequested, this, &MainWindow::newStylePreset);
    connect(stylesPanel_, &StylePicker::message, this, [this](const QString& t) { statusBar()->showMessage(t, 8000); });
    ads::CDockWidget* stylesDock = dock("styles", tr("Styles"), stylesPanel_);
    floatSized(stylesDock, stylesDock->widget());
    stylesDock->toggleView(false);
    // Caractère : panneau flottant, fermé par défaut, comme dans « Les indispensables » de Photoshop
    characterPanel_ = new CharacterPanel(&tools_);
    paragraphPanel_ = new ParagraphPanel(&tools_);
    // Au texte en cours de saisie, sinon au calque de texte actif (quel que soit l'outil, comme Photoshop)
    connect(characterPanel_, &CharacterPanel::familyHovered, this, &MainWindow::previewTextFamily);
    connect(characterPanel_, &CharacterPanel::textColorTried, this, &MainWindow::previewTextColor);
    connect(characterPanel_, &CharacterPanel::changed, this, [this] { applyTextOptions(); });
    connect(characterPanel_, &CharacterPanel::orientationRequested, optionsBar_, &OptionsBar::textOrientationRequested);
    connect(paragraphPanel_, &ParagraphPanel::changed, this, [this] { applyTextOptions(); });
    paragraphPanel_->editingText = [this] { return currentCanvas() && currentCanvas()->isEditingText(); };
    paragraphPanel_->refusal = [this] {
        const CanvasWidget* c = currentCanvas();
        return c && !c->isEditingText() && textsLocked(c->session()->selectedTextLayers()) ? tr("Impossible de modifier le texte : le calque est verrouillé.") : QString();
    };
    connect(paragraphPanel_, &ParagraphPanel::previewRequested, this, [this](const img::ParaPatch& change) {
        if (CanvasWidget* c = currentCanvas()) c->previewParagraphs(change);
    });
    connect(paragraphPanel_, &ParagraphPanel::resetRequested, this, [this] {
        CanvasWidget* c = currentCanvas();
        if (!c || c->isStroking()) return;
        if (!c->isEditingText() && textsLocked(c->session()->selectedTextLayers())) {
            statusBar()->showMessage(tr("Impossible de modifier le texte : le calque est verrouillé."), 5000);
            return;
        }
        c->resetParagraphs();
        syncTextOptions();
    });
    // Caractère et Paragraphe : un groupe flottant, fermé par défaut, comme dans Photoshop
    ads::CDockWidget* characterDock = dock("character", tr("Caractère"), characterPanel_);
    ads::CDockWidget* paragraphDock = dock("paragraph", tr("Paragraphe"), paragraphPanel_);
    ads::CFloatingDockContainer* textFloat = floatSized(characterDock, characterDock->widget());
    dm_->addDockWidgetTabToArea(paragraphDock, characterDock->dockAreaWidget());
    characterDock->setAsCurrentTab();
    (void)textFloat;
    characterDock->toggleView(false);
    paragraphDock->toggleView(false);
    // Glyphes : panneau flottant, fermé par défaut
    glyphsPanel_ = new GlyphsPanel;
    panelRows_.insert(QStringLiteral("glyphs"), [this](QMenu& m) { glyphsPanel_->fillMenu(m); });
    connect(glyphsPanel_, &GlyphsPanel::refused, this, [this](const QString& message) { statusBar()->showMessage(message, 8000); });
    connect(glyphsPanel_, &GlyphsPanel::faceChosen, this, [this](const QString& family, const QString& style) {
        if (family.isEmpty()) tools_.setTextStyle(style);
        else tools_.setTextFamily(family);
        if (!family.isEmpty() && !style.isEmpty()) tools_.setTextStyle(style); // une ligne de la recherche donne les deux (PhotoCraft #17345)
        applyTextOptions(tr("Définir le style de caractère"));
    });
    connect(glyphsPanel_, &GlyphsPanel::glyphChosen, this, [this](const QString& ch, const GlyphSource& chosen) {
        GlyphSource source = chosen;
        // À la place de plusieurs polices, un caractère prend la première
        if (CanvasWidget* c = currentCanvas(); c && c->isEditingText() && !source.alternate && !source.recent && (tools_.textMixed.fields & (img::CharPatch::Family | img::CharPatch::FontStyle)))
            source.family.clear();
        const auto change = [&source](const img::CharStyle& at) { return source.change(at); };
        // Dans le texte en cours de saisie (à la place de la sélection), sinon à la fin du calque de texte actif
        if (CanvasWidget* c = currentCanvas(); c && c->isEditingText()) c->insertGlyph(ch, change);
        else if (Session* s = idleSession(); s && s->doc().activeLayer() && s->doc().activeLayer()->text)
            s->changeActiveText(
                [&](img::TextContent t) {
                    const size_t end = t.text.size();
                    t.replaceText(end, end, ch.toStdString());
                    t.restyle(end, t.text.size(), [&](img::CharStyle& at) { change(at).apply(at, t.shownScale()); });
                    return t;
                },
                tr("Insérer un glyphe"));
        else {
            statusBar()->showMessage(tr("Sélectionnez un calque de texte ou cliquez dans un texte pour insérer des glyphes."), 6000);
            return;
        }
        glyphsPanel_->addRecent(ch, source);
    });
    // Journal des mesures : panneau flottant, fermé par défaut ; il s'ouvre au premier enregistrement
    measureLog_.dataPoints = savedMeasurementPoints();
    measureLogPanel_ = new MeasurementLogPanel(&measureLog_);
    connect(measureLogPanel_, &MeasurementLogPanel::recordRequested, this, [this] { command(QStringLiteral("image.analysis.recordMeasurements"))->trigger(); });
    connect(measureLogPanel_, &MeasurementLogPanel::deleteRequested, this, [this](const std::vector<uint64_t>& ids) {
        measureLog_.remove(ids);
        measureLogPanel_->refresh();
    });
    connect(measureLogPanel_, &MeasurementLogPanel::exportRequested, this, [this](const std::vector<uint64_t>& ids) {
        QFileDialog dialog(this, tr("Exporter les mesures"));
        dialog.setAcceptMode(QFileDialog::AcceptSave);
        const auto csv = tr("Texte séparé par des virgules (*.csv)");
        dialog.setNameFilters({tr("Texte séparé par des tabulations (*.txt *.tsv)"), csv});
        dialog.setDefaultSuffix(QStringLiteral("txt"));
        dialog.selectFile(tr("Mesures"));
        connect(&dialog, &QFileDialog::filterSelected, &dialog, [&dialog, csv](const QString& filter) {
            dialog.setDefaultSuffix(filter == csv ? QStringLiteral("csv") : QStringLiteral("txt"));
        });
        if (dialog.exec() == QDialog::Accepted && !dialog.selectedFiles().isEmpty()) exportMeasurements(dialog.selectedFiles().front(), ids);
    });
    ads::CDockWidget* logDock = dock("measurementLog", tr("Journal des mesures"), measureLogPanel_);
    floatSized(logDock, logDock->widget());
    logDock->toggleView(false);
    connect(logDock, &ads::CDockWidget::viewToggled, measureLogPanel_, [this](bool open) { // pas l'onglet caché derrière un autre
        if (!open) measureLogPanel_->resetWidths();
    });
    ads::CDockWidget* glyphsDock = dock("glyphs", tr("Glyphes"), glyphsPanel_);
    floatSized(glyphsDock, glyphsDock->widget());
    glyphsDock->toggleView(false);
    // Styles de caractères et de paragraphes : fermés dans « Les indispensables »
    characterStylesPanel_ = new TextStylesPanel(&tools_, false);
    paragraphStylesPanel_ = new TextStylesPanel(&tools_, true);
    for (TextStylesPanel* p : {characterStylesPanel_, paragraphStylesPanel_}) {
        p->menuTail = [this](QMenu& m) {
            m.addSeparator();
            for (const char* id : {"type.loadDefaultTypeStyles", "type.saveDefaultTypeStyles"}) m.addAction(commands_.value(QLatin1String(id)));
        };
        connect(p, &TextStylesPanel::toolTextChanged, this, [this] { syncTextOptions(); });
        connect(p, &TextStylesPanel::message, this, [this](const QString& text) { statusBar()->showMessage(text, 8000); });
    }
    // Pendant la saisie : aux caractères sélectionnés, ou au paragraphe du texte en cours
    for (TextStylesPanel* p : {characterStylesPanel_, paragraphStylesPanel_})
        p->setEditing({[this, p](const std::string& name, bool clear) {
                           CanvasWidget* c = currentCanvas();
                           if (!c || !c->canFormatText()) return false;
                           c->applyTextStyle(p == paragraphStylesPanel_, name, clear);
                           return true;
                       },
                       [this, p] {
                           CanvasWidget* c = currentCanvas();
                           if (!c || !c->canFormatText()) return false;
                           c->clearTextStyleOverrides(p == paragraphStylesPanel_);
                           return true;
                       },
                       [this]() -> std::optional<img::TextContent> {
                           const CanvasWidget* c = currentCanvas();
                           return c && c->canFormatText() ? std::optional(c->selectedText()) : std::nullopt;
                       },
                       [this] {
                           const CanvasWidget* c = currentCanvas();
                           return c && c->hasTextSelection();
                       },
                       [this] {
                           const CanvasWidget* c = currentCanvas();
                           if (!c || !c->hasTextSelection()) return false;
                           const auto [a, b] = c->textSelection();
                           return std::min(a, b) == 0 && std::max(a, b) == c->editedText().size();
                       }});
    ads::CDockWidget* charStylesDock = dock("characterStyles", tr("Styles de caractères"), characterStylesPanel_);
    floatSized(charStylesDock, charStylesDock->widget());
    ads::CDockWidget* paraStylesDock = dock("paragraphStyles", tr("Styles de paragraphes"), paragraphStylesPanel_);
    dm_->addDockWidgetTabToArea(paraStylesDock, charStylesDock->dockAreaWidget()); // un seul groupe (PhotoCraft #27594)
    charStylesDock->setAsCurrentTab();
    charStylesDock->toggleView(false);
    paraStylesDock->toggleView(false);
    ads::CDockWidget* notes = dock("notes", tr("Annotations"), notesPanel_);
    connect(notes, &ads::CDockWidget::visibilityChanged, optionsBar_, &OptionsBar::setNotesPanelVisible);
    floatSized(notes, notes->widget());
    notes->toggleView(false);
    // Montage : sous les documents, fermé par défaut (PhotoCraft)
    timelinePanel_ = new TimelinePanel;
    connect(timelinePanel_, &TimelinePanel::rateRequested, this, &MainWindow::timelineRateDialog);
    timelinePanel_->ready = [this] { return idleSession() && !currentCanvas()->isTransforming(); };
    ads::CDockWidget* timeline = dock("timeline", tr("Montage"), timelinePanel_);
    ads::CDockAreaWidget* timelineArea = dm_->addDockWidget(ads::BottomDockWidgetArea, timeline, central->dockAreaWidget());
    connect(timeline, &ads::CDockWidget::viewToggled, this, [this](bool open) {
        if (!open) timelinePanel_->stop();
    });
    if (auto* split = qobject_cast<QSplitter*>(timelineArea->parentWidget())) split->setSizes({10'000, std::max(154, timelinePanel_->minimumSizeHint().height())}); // PhotoCraft #28298
    timeline->toggleView(false);
    // Formes : panneau flottant, fermé par défaut ; un clic choisit la forme de l'outil Forme personnalisée
    auto* shapes = new ShapePicker;
    shapes->setObjectName(QStringLiteral("shapesPanel"));
    shapes->enablePanelActions();
    connect(&ShapeLibrary::instance(), &ShapeLibrary::renamed, this, [this](const img::ShapePreset& previous, const QString& name) {
        for (auto* settings : {&tools_.shape, &tools_.frame.s}) {
            auto& selected = settings->custom;
            if (selected && selected->name == previous.name && selected->path == previous.path) selected->name = name.toStdString();
        }
        optionsBar_->refresh();
    });
    connect(&PatternLibrary::instance(), &PatternLibrary::renamed, this, [this](const img::Pattern& previous, const QString& name) {
        if (Session* s = currentSession()) s->renamePattern(previous, name.toStdString());
        const auto selected = [&](img::Pattern& p) {
            if (p.name == previous.name && p.rgba == previous.rgba) p.name = name.toStdString();
        };
        selected(tools_.pattern);
        if (tools_.patternStampPattern) selected(*tools_.patternStampPattern);
        optionsBar_->refresh();
    });
    connect(shapes, &ShapePicker::chosen, this, [this](const img::ShapePreset& shape) {
        tools_.shape.custom = shape;
        setTool(Tool::CustomShape);
        optionsBar_->refresh();
    });
    // Nouveau groupe, Créer une forme et Supprimer sous la liste (PhotoCraft #10656)
    auto* shapesView = new QWidget;
    auto* shapesColumn = new QVBoxLayout(shapesView);
    shapesColumn->setContentsMargins(0, 0, 0, 0);
    shapesColumn->setSpacing(2);
    shapesColumn->addWidget(shapes, 1);
    auto* shapesFoot = new QHBoxLayout;
    shapesFoot->setContentsMargins(4, 0, 4, 2);
    shapesFoot->setSpacing(2);
    shapesFoot->addStretch();
    shapesColumn->addLayout(shapesFoot);
    const auto shapeButton = [shapesFoot](const char* name, const char* icon, const QString& title) {
        auto* b = new QToolButton;
        b->setObjectName(QLatin1String(name));
        b->setIcon(icons::get(QLatin1String(icon)));
        b->setToolTip(title);
        b->setAccessibleName(title);
        b->setAutoRaise(true);
        shapesFoot->addWidget(b);
        return b;
    };
    connect(shapeButton("shapesNewGroup", "folder", tr("Créer un groupe")), &QToolButton::clicked, shapes, &ShapePicker::newGroup);
    auto* newShape = shapeButton("shapesNew", "square-plus", tr("Créer une forme"));
    connect(newShape, &QToolButton::clicked, this, [this] { commands_.value(QStringLiteral("edit.defineCustomShape"))->trigger(); });
    followCommand(newShape, QStringLiteral("edit.defineCustomShape"));
    auto* removeShape = shapeButton("shapesDelete", "trash-2", tr("Supprimer"));
    connect(removeShape, &QToolButton::clicked, shapes, &ShapePicker::deleteRow);
    const auto refreshShapes = [shapes, removeShape] { removeShape->setEnabled(shapes->currentItem()); };
    connect(shapes, &QTreeWidget::currentItemChanged, this, refreshShapes);
    refreshShapes();
    ads::CDockWidget* shapesDock = dock("shapes", tr("Formes"), shapesView);
    floatSized(shapesDock, shapesDock->widget());
    shapesDock->toggleView(false);
    // Source de duplication : panneau flottant, fermé par défaut
    cloneSourcePanel_ = new CloneSourcePanel(&tools_);
    cloneSourcePanel_->resolution = [this] { return currentSession() ? currentSession()->doc().resolution : 72.; };
    connect(cloneSourcePanel_, &CloneSourcePanel::changed, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->update();
    });
    ads::CDockWidget* cloneDock = dock("cloneSource", tr("Source de duplication"), cloneSourcePanel_);
    connect(cloneDock, &ads::CDockWidget::visibilityChanged, optionsBar_, &OptionsBar::setCloneSourceVisible);
    floatSized(cloneDock, cloneDock->widget());
    cloneDock->toggleView(false);
    // Outils prédéfinis : panneau flottant, fermé par défaut
    toolPresetsPanel_ = new ToolPresetList(&tools_, false);
    toolPresetsPanel_->setObjectName(QStringLiteral("toolPresetsPanel"));
    connect(toolPresetsPanel_, &ToolPresetList::chosen, this, &MainWindow::chooseToolPreset);
    connect(toolPresetsPanel_, &ToolPresetList::createRequested, this, &MainWindow::createToolPreset);
    connect(toolPresetsPanel_, &ToolPresetList::managerRequested, this, [this] { presetManager(PresetManagerDialog::Tools); });
    connect(toolPresetsPanel_, &ToolPresetList::resetRequested, this, [this](bool all) { all ? optionsBar_->askResetTools() : optionsBar_->resetTools(false); });
    connect(optionsBar_, &OptionsBar::allToolsReset, toolBox_, &ToolBox::showDefaults);
    ads::CDockWidget* presetsDock = dock("toolPresets", tr("Outils prédéfinis"), toolPresetsPanel_);
    floatSized(presetsDock, presetsDock->widget());
    presetsDock->toggleView(false);
    // Touches de modification : panneau flottant, fermé par défaut
    ads::CDockWidget* keysDock = dock("modifierKeys", tr("Touches de modification"), new ModifierKeysPanel);
    floatSized(keysDock, keysDock->widget());
    keysDock->toggleView(false);
    createIconStrips();

    connect(colorPanel_, &ColorPanel::changed, this, &MainWindow::colorsChanged);
    connect(colorPanel_, &ColorPanel::foregroundPicked, this, [this](int gesture) { recolorSelected(false, gesture); });
    connect(swatches, &SwatchesPanel::changed, this, &MainWindow::colorsChanged);
    connect(swatches, &SwatchesPanel::foregroundPicked, this, [this] { recolorSelected(true); });
    connect(swatches, &SwatchesPanel::message, this, [this](const QString& text) { statusBar()->showMessage(text, 8000); });
}

// ---------------------------------------------------------------- espaces de travail

namespace {
// Panneaux de chaque espace prédéfini, par groupe (règle de PhotoCraft) ; les autres groupes sont fermés
QStringList workspaceGroups(const QString& id)
{
    if (id == QLatin1String("coreTools")) return {QStringLiteral("properties"), QStringLiteral("layers"), QStringLiteral("history")};
    if (id == QLatin1String("photography")) return {QStringLiteral("navigator"), QStringLiteral("history"), QStringLiteral("properties"), QStringLiteral("layers")};
    if (id == QLatin1String("painting")) return {QStringLiteral("color"), QStringLiteral("layers")};
    if (id == QLatin1String("graphicAndWeb")) return {QStringLiteral("properties"), QStringLiteral("character"), QStringLiteral("layers")};
    if (id == QLatin1String("pixelArt")) return {QStringLiteral("color"), QStringLiteral("navigator"), QStringLiteral("layers")};
    if (id == QLatin1String("motion")) return {QStringLiteral("properties"), QStringLiteral("layers"), QStringLiteral("timeline")};
    return {QStringLiteral("color"), QStringLiteral("properties"), QStringLiteral("layers"), QStringLiteral("navigator"), QStringLiteral("history"), QStringLiteral("brushes")};
}

} // namespace

QString MainWindow::workspaceTitle(const QString& id) const
{
    if (id.startsWith(QLatin1String("custom:"))) return id.mid(7);
    if (QAction* a = commands_.value(QStringLiteral("window.workspace.") + id)) return a->text().remove(QLatin1Char('&'));
    return id;
}

QStringList MainWindow::shownIconPanels() const { return panelIcons_->shown(); }

namespace {

// Les lettres des outils suivent les raccourcis. La barre ne contient que les groupes et les outils supplémentaires.
const QStringList kWorkspaceMenus{QStringLiteral("menus/hidden"), QStringLiteral("menus/colors"), QStringLiteral("menus/set")};
const QStringList kWorkspaceToolbar{QStringLiteral("toolbar/groups"), QStringLiteral("toolbar/extras"), QStringLiteral("toolbar/extrasKeysOff"),
                                    QStringLiteral("toolbar/hidden")};
const QStringList kWorkspaceKeyboard{QStringLiteral("keyboard/set"), QStringLiteral("prefs/useLegacyChannelShortcuts")};

// La barre d'outils qu'un espace prédéfini apporte : ses cases, et tous les autres outils parmi les supplémentaires (PhotoCraft #27197)
std::optional<ToolbarLayout> ownToolbar(const QString& id)
{
    if (id != QLatin1String("coreTools")) return std::nullopt;
    ToolbarLayout l;
    l.groups = {{Tool::Move}, {Tool::RectMarquee}, {Tool::SelectionBrush, Tool::Lasso}, {Tool::Crop}, {Tool::ObjectSelection, Tool::QuickSelection},
                {Tool::Eyedropper}, {Tool::Remove, Tool::SpotHealing, Tool::Healing}, {Tool::Brush, Tool::AdjustmentBrush}, {Tool::CloneStamp}, {Tool::Gradient},
                {Tool::Dodge, Tool::Burn}, {Tool::Pen}, {Tool::Type},
                {Tool::Rectangle, Tool::EllipseShape, Tool::Triangle, Tool::Polygon, Tool::Star, Tool::Line, Tool::CustomShape}, {Tool::Hand}, {Tool::Zoom}};
    for (const auto& group : ToolbarLayout::defaults().groups)
        for (const Tool t : group)
            if (std::ranges::none_of(l.groups, [t](const auto& slot) { return std::ranges::find(slot, t) != slot.end(); })) l.extras.push_back(t);
    return l;
}

QVariantMap storedToolbar()
{
    const QSettings s;
    QVariantMap out{{QStringLiteral("kept"), true}}; // la barre par défaut n'a rien d'autre
    for (const QString& key : kWorkspaceToolbar)
        if (s.contains(key)) out.insert(key, s.value(key));
    return out;
}

} // namespace

// Un espace qui a sa propre barre d'outils la montre telle qu'on l'a laissée ; celle que les autres se partagent attend, et
// revient avec le prochain qui n'en a pas ni n'en a enregistré une
void MainWindow::switchToolbar(const QString& left, const QString& id)
{
    if (left == id) return;
    QSettings s;
    const QString ownKey = QStringLiteral("workspace/ownToolbars"), sharedKey = QStringLiteral("workspace/sharedToolbar");
    const auto show = [&](const QVariantMap& values) {
        for (const QString& key : kWorkspaceToolbar) {
            if (values.contains(key)) s.setValue(key, values.value(key));
            else s.remove(key);
        }
        setToolbarLayout(ToolbarLayout::load());
    };
    QVariantMap own = s.value(ownKey).toMap();
    const bool leavesOwn = ownToolbar(left).has_value();
    if (leavesOwn) {
        own[left] = storedToolbar();
        s.setValue(ownKey, own);
    }
    if (const auto fresh = ownToolbar(id)) {
        // Une barre qui attend déjà est la partagée : celle du moment vient d'un espace enregistré avec la sienne
        if (!leavesOwn && !s.contains(sharedKey)) s.setValue(sharedKey, storedToolbar());
        if (own.contains(id)) show(own.value(id).toMap());
        else setToolbarLayout(*fresh);
        return;
    }
    const bool captured = id.startsWith(QLatin1String("custom:")) &&
                          s.value(QStringLiteral("workspace/saved")).toMap().value(id.mid(7)).toList().value(2).toMap().contains(QStringLiteral("toolbar"));
    if (captured || !s.contains(sharedKey)) return;
    const QVariantMap shared = s.value(sharedKey).toMap();
    s.remove(sharedKey);
    show(shared);
}

QVariantList MainWindow::captureWorkspace(WorkspaceCapture capture) const
{
    // Le champ des options est toujours là, même vide : les colonnes d'icônes le suivent. Une version d'avant ne lit
    // que les trois premiers
    QVariantList state{dm_->saveState(), panelIcons_->shown()};
    const QSettings settings;
    const auto values = [&](const QStringList& keys) {
        QVariantMap result;
        for (const auto& key : keys)
            if (settings.contains(key)) result.insert(key, settings.value(key));
        return result;
    };
    // Une rubrique vide restaure ses valeurs par défaut. Une rubrique absente laisse les réglages en place.
    QVariantMap options;
    if (capture.shortcuts) {
        QVariantMap keys = values(kWorkspaceKeyboard);
        QVariantMap bindings;
        for (const auto& entry : shortcutEntries())
            if (entry.bindings() != entry.defaultBindings()) bindings.insert(entry.id, entry.bindings());
        keys.insert(QStringLiteral("bindings"), bindings);
        options.insert(QStringLiteral("shortcuts"), keys);
    }
    if (capture.menus) options.insert(QStringLiteral("menus"), values(kWorkspaceMenus));
    if (capture.toolbar) options.insert(QStringLiteral("toolbar"), values(kWorkspaceToolbar));
    state.append(options);
    state.append(QVariant(captureIconColumns()));
    return state;
}

void MainWindow::applyWorkspaceState(const QVariantList& state)
{
    if (state.size() < 2) return;
    restoreIconColumns(state.value(3).toList());
    layoutRestored_ = dm_->restoreState(state[0].toByteArray());
    syncIconPanels();
    panelIcons_->setShown(state[1].toStringList());
    closeSavedIcons(state.value(3).toList());
    fitIconColumn();

    const auto options = state.value(2).toMap();
    if (options.isEmpty()) return; // compatibilité avec les dispositions à deux champs
    QSettings settings;
    const auto restore = [&](const QStringList& keys, const QVariantMap& values) {
        for (const auto& key : keys) {
            if (values.contains(key)) settings.setValue(key, values.value(key));
            else settings.remove(key);
        }
    };
    if (options.contains(QStringLiteral("shortcuts"))) {
        const auto keys = options.value(QStringLiteral("shortcuts")).toMap();
        restore(kWorkspaceKeyboard, keys);
        const auto bindings = keys.value(QStringLiteral("bindings")).toMap();
        auto entries = shortcutEntries();
        for (auto& entry : entries)
            entry.setBindings(bindings.contains(entry.id) ? bindings.value(entry.id).toStringList() : entry.defaultBindings());
        applyShortcutKeys(entries);
    }
    if (options.contains(QStringLiteral("menus"))) {
        restore(kWorkspaceMenus, options.value(QStringLiteral("menus")).toMap());
        applyMenuCustomization();
    }
    if (options.contains(QStringLiteral("toolbar"))) {
        restore(kWorkspaceToolbar, options.value(QStringLiteral("toolbar")).toMap());
        setToolbarLayout(ToolbarLayout::load());
    }
}

void MainWindow::applyWorkspacePreset(const QString& id)
{
    // La disposition « Les indispensables », puis les groupes que l'espace ne montre pas fermés
    restoreIconColumns({});
    dm_->restoreState(defaultDocks_);
    layoutRestored_ = false;
    syncIconPanels();
    const QStringList groups = workspaceGroups(id);
    const std::pair<const char*, std::initializer_list<const char*>> docked[] = {
        {"color", {"color", "swatches", "gradients", "patterns"}}, {"properties", {"properties", "adjustments"}}, {"layers", {"layers", "channels", "paths"}}};
    for (const auto& [group, panels] : docked)
        if (!groups.contains(QLatin1String(group)))
            for (const char* p : panels) docks_[QLatin1String(p)]->toggleView(false);
    if (id == QLatin1String("coreTools")) // les Calques seuls
        for (const char* p : {"channels", "paths"}) docks_[QLatin1String(p)]->toggleView(false);
    if (groups.contains(QStringLiteral("timeline"))) docks_[QStringLiteral("timeline")]->toggleView(true);
    QStringList icons;
    for (const char* g : {"navigator", "history", "brushes"})
        if (groups.contains(QLatin1String(g))) icons << QLatin1String(g);
    panelIcons_->setShown(icons);
    iconsDock_->toggleView(!icons.isEmpty());
    fitIconColumn();
}

void MainWindow::applyWorkspace(const QString& id)
{
    if (panelsHidden_ != 0) togglePanels(true); // un espace de travail montre ses panneaux
    const QVariantMap modified = QSettings().value(QStringLiteral("workspace/modified")).toMap();
    if (modified.contains(id)) applyWorkspaceState(modified[id].toList());
    else if (id.startsWith(QLatin1String("custom:"))) {
        QSettings s;
        applyWorkspaceState(s.value(QStringLiteral("workspace/saved")).toMap().value(id.mid(7)).toList());
    } else applyWorkspacePreset(id);
}

void MainWindow::storeWorkspaceChanges()
{
    QSettings s;
    QVariantMap modified = s.value(QStringLiteral("workspace/modified")).toMap();
    const auto options = workspace_.startsWith(QLatin1String("custom:"))
                             ? s.value(QStringLiteral("workspace/saved")).toMap().value(workspace_.mid(7)).toList().value(2).toMap()
                             : QVariantMap{};
    modified[workspace_] = captureWorkspace({options.contains(QStringLiteral("shortcuts")), options.contains(QStringLiteral("menus")),
                                            options.contains(QStringLiteral("toolbar"))});
    s.setValue(QStringLiteral("workspace/modified"), modified);
}

void MainWindow::selectWorkspace(const QString& id)
{
    setHomeVisible(false);
    if (deletedWorkspaces().contains(id)) return;
    if (!kBuiltinWorkspaces.contains(id) && !(id.startsWith(QLatin1String("custom:")) && customWorkspaces().contains(id.mid(7)))) return;
    if (id != workspace_) {
        if (panelsHidden_ != 0) togglePanels(true); // la barre d'options masquée par Tab n'est pas celle de l'espace
        // Chaque espace garde sa barre d'options, montrée ou masquée (PhotoCraft #31226)
        keepOptionsBarShown();
        storeWorkspaceChanges(); // Photoshop garde les changements d'un espace jusqu'à Réinitialiser
        const QString left = std::exchange(workspace_, id);
        QSettings().setValue(QStringLiteral("workspace/current"), id);
        switchToolbar(left, id); // avant la barre qu'un espace de l'utilisateur a enregistrée
        applyWorkspace(id);
        restoreOptionsPlace();
        optionsBar_->setVisible(!QSettings().value(QStringLiteral("workspace/optionsHidden")).toStringList().contains(id));
    }
    refreshWorkspaceMenu();
}

void MainWindow::keepOptionsBarShown()
{
    QSettings s;
    QStringList hidden = s.value(QStringLiteral("workspace/optionsHidden")).toStringList();
    hidden.removeAll(workspace_);
    if (!optionsBar_->toggleViewAction()->isChecked()) hidden << workspace_;
    s.setValue(QStringLiteral("workspace/optionsHidden"), hidden);
}

void MainWindow::resetWorkspace()
{
    QSettings s;
    QVariantMap modified = s.value(QStringLiteral("workspace/modified")).toMap();
    modified.remove(workspace_);
    s.setValue(QStringLiteral("workspace/modified"), modified);
    applyWorkspace(workspace_);
    setOptionsPlace(false);
    if (const auto own = ownToolbar(workspace_)) setToolbarLayout(*own);
    if (!workspace_.startsWith(QLatin1String("custom:"))) toolBox_->showOneColumn(); // PhotoCraft #13045
    // Les deux barres reviennent, même masquées (PhotoCraft #10071)
    optionsBar_->show();
    toolBox_->show();
}

QStringList MainWindow::customWorkspaces() const { return QSettings().value(QStringLiteral("workspace/custom")).toStringList(); }

void MainWindow::newWorkspace(const QString& name, WorkspaceCapture capture)
{
    if (panelsHidden_ == 0) keepOptionsBarShown();
    QSettings s;
    QStringList names = customWorkspaces();
    if (!names.contains(name)) names << name;
    s.setValue(QStringLiteral("workspace/custom"), names);
    QVariantMap saved = s.value(QStringLiteral("workspace/saved")).toMap();
    saved[name] = captureWorkspace(capture);
    s.setValue(QStringLiteral("workspace/saved"), saved);
    // Le nouvel espace devient l'espace actif, sans modification
    QVariantMap modified = s.value(QStringLiteral("workspace/modified")).toMap();
    modified.remove(QStringLiteral("custom:") + name);
    s.setValue(QStringLiteral("workspace/modified"), modified);
    const QString left = std::exchange(workspace_, QStringLiteral("custom:") + name);
    s.setValue(QStringLiteral("workspace/current"), workspace_);
    switchToolbar(left, workspace_); // sans la barre d'outils, il prend la partagée
    if (panelsHidden_ == 0) keepOptionsBarShown(); // le nouvel espace prend la barre du moment
    setOptionsPlace(optionsFloating_);
    refreshWorkspaceMenu();
}

bool MainWindow::deleteWorkspace(const QString& name)
{
    QStringList names = customWorkspaces();
    QSettings s;
    if (!names.contains(name)) {
        // Un espace prédéfini, par son identifiant : il quitte les listes et perd ses changements ; Préférences › Espace de
        // travail le rétablit (PhotoCraft #26020)
        QStringList deleted = deletedWorkspaces();
        if (!kBuiltinWorkspaces.contains(name) || workspace_ == name || deleted.contains(name)) return false;
        s.setValue(QStringLiteral("workspace/deletedBuiltin"), deleted << name);
        for (const QString& key : {QStringLiteral("workspace/modified"), QStringLiteral("workspace/ownToolbars")}) {
            QVariantMap kept = s.value(key).toMap();
            if (kept.remove(name)) s.setValue(key, kept);
        }
        forgetOptionsPlace(name);
        QStringList bars = s.value(QStringLiteral("workspace/optionsHidden")).toStringList();
        if (bars.removeAll(name)) s.setValue(QStringLiteral("workspace/optionsHidden"), bars);
        refreshWorkspaceMenu();
        return true;
    }
    if (workspace_ == QStringLiteral("custom:") + name) return false; // pas l'espace actif
    names.removeAll(name);
    forgetOptionsPlace(QStringLiteral("custom:") + name);
    s.setValue(QStringLiteral("workspace/custom"), names);
    QVariantMap saved = s.value(QStringLiteral("workspace/saved")).toMap();
    saved.remove(name);
    s.setValue(QStringLiteral("workspace/saved"), saved);
    QVariantMap modified = s.value(QStringLiteral("workspace/modified")).toMap();
    modified.remove(QStringLiteral("custom:") + name);
    s.setValue(QStringLiteral("workspace/modified"), modified);
    refreshWorkspaceMenu();
    return true;
}

void MainWindow::setWorkspaceLocked(bool locked)
{
    // Verrouiller : les panneaux ne se détachent plus, ne se déplacent plus et ne flottent plus
    workspaceLocked_ = locked;
    optionsBar_->setGripEnabled(optionsFloating_ || !locked); // une barre qui flotte se déplace encore
    dm_->lockDockWidgetFeaturesGlobally(locked ? ads::CDockWidget::GloballyLockableFeatures : ads::CDockWidget::NoDockWidgetFeatures);
    for (const IconStrip& s : strips_) s.icons->setDragEnabled(!locked);
    QSettings().setValue(QStringLiteral("workspace/locked"), locked);
    if (QAction* a = commands_.value(QStringLiteral("workspace.lock"))) a->setChecked(locked);
}

// Coche l'espace actif, met son nom dans « Réinitialiser », place les espaces de l'utilisateur par nom au-dessus des
// prédéfinis, avec un séparateur (PhotoCraft #29132)
void MainWindow::refreshWorkspaceMenu()
{
    QAction* first = commands_.value(QStringLiteral("window.workspace.") + kBuiltinWorkspaces.front());
    if (!first) return;
    QMenu* menu = nullptr; // le sous-menu Espace de travail, où l'action est placée
    for (QObject* o : first->associatedObjects())
        if (auto* m = qobject_cast<QMenu*>(o); m && m != optionsBar_->workspaceButton()->menu()) menu = m;
    QStringList names = customWorkspaces();
    std::ranges::stable_sort(names, {}, [](const QString& n) { return n.toLower(); });
    QStringList present;
    for (QAction* a : customWorkspaceActions_) present << a->text();
    if (menu && present != names) {
        // Reconstruits seulement si la liste change ; supprimés plus tard, l'un d'eux peut être en cours de déclenchement
        for (QAction* a : customWorkspaceActions_) {
            menu->removeAction(a);
            a->setActionGroup(nullptr);
            a->deleteLater();
        }
        customWorkspaceActions_.clear();
        if (customWorkspaceSeparator_) {
            menu->removeAction(customWorkspaceSeparator_);
            customWorkspaceSeparator_->deleteLater();
            customWorkspaceSeparator_ = nullptr;
        }
        for (const QString& name : names) {
            auto* a = new QAction(name, menu);
            a->setCheckable(true);
            a->setActionGroup(workspaceGroup_);
            const QString id = QStringLiteral("custom:") + name;
            connect(a, &QAction::triggered, this, [this, id] { selectWorkspace(id); });
            menu->insertAction(first, a);
            customWorkspaceActions_ << a;
        }
        if (!names.isEmpty()) customWorkspaceSeparator_ = menu->insertSeparator(first);
    }
    const QStringList deleted = deletedWorkspaces();
    for (const QString& id : kBuiltinWorkspaces)
        if (QAction* a = commands_.value(QStringLiteral("window.workspace.") + id)) {
            a->setChecked(id == workspace_);
            const bool absent = deleted.contains(id);
            a->setEnabled(!absent);
            if (a->property(ColorMenu::kAbsent).toBool() == absent) continue; // la personnalisation des menus garde son choix
            a->setProperty(ColorMenu::kAbsent, absent);
            a->setVisible(!absent);
        }
    for (QAction* a : customWorkspaceActions_) a->setChecked(QStringLiteral("custom:") + a->text() == workspace_);
    if (QAction* reset = commands_.value(QStringLiteral("workspace.reset"))) reset->setText(tr("Réinitialiser %1").arg(workspaceTitle(workspace_)));
}

// Le menu du bouton au bout de la barre d'options : les espaces prédéfinis par nom, ceux de l'utilisateur, puis Réinitialiser,
// Nouvel espace et Supprimer (PhotoCraft #16799). Les commandes sont celles de Fenêtre › Espace de travail
void MainWindow::fillWorkspaceButton()
{
    refreshWorkspaceMenu();
    QMenu* menu = optionsBar_->workspaceButton()->menu();
    menu->clear();
    QList<QAction*> builtin;
    for (const QString& id : kBuiltinWorkspaces)
        if (QAction* a = commands_.value(QStringLiteral("window.workspace.") + id); a && a->isVisible()) builtin << a;
    std::ranges::stable_sort(builtin, [](QAction* a, QAction* b) { return QString::localeAwareCompare(a->text(), b->text()) < 0; });
    menu->addActions(builtin);
    if (!customWorkspaceActions_.isEmpty()) {
        menu->addSeparator();
        menu->addActions(customWorkspaceActions_);
    }
    menu->addSeparator();
    for (const char* id : {"workspace.reset", "workspace.new", "workspace.delete"})
        if (QAction* a = commands_.value(QLatin1String(id))) menu->addAction(a);
}

void MainWindow::askDeleteNote(int index)
{
    Session* s = currentSession();
    if (!s || index < 0 || index >= static_cast<int>(s->doc().notes.size())) return;
    QSettings settings;
    if (!confirmNotes_ && !settings.value(QStringLiteral("dialogs/deleteNoteSkip")).toBool()) {
        QMessageBox box(QMessageBox::Question, tr("Supprimer l'annotation"), tr("Voulez-vous supprimer cette annotation ?"),
                        QMessageBox::Yes | QMessageBox::No, this);
        box.setObjectName(QStringLiteral("deleteNoteBox"));
        box.button(QMessageBox::Yes)->setText(tr("Oui"));
        box.button(QMessageBox::No)->setText(tr("Non"));
        auto* skip = new QCheckBox(tr("Ne plus afficher"));
        box.setCheckBox(skip);
        if (box.exec() != QMessageBox::Yes) return;
        if (skip->isChecked()) settings.setValue(QStringLiteral("dialogs/deleteNoteSkip"), true);
    }
    s->deleteNote(index);
    s->selectNote(-1);
    updateActions();
}

bool MainWindow::confirmNotes(const QString& question)
{
    if (confirmNotes_) return true;
    return QMessageBox::question(this, tr("Annotations"), question, QMessageBox::Ok | QMessageBox::Cancel) == QMessageBox::Ok;
}

QWidget* MainWindow::panel(const QString& name) const
{
    for (const IconStrip& s : strips_)
        if (s.icons->contains(name)) return s.icons->content(name); // réduit en icône, ou sorti de sa colonne
    const ads::CDockWidget* d = docks_.value(name);
    return d ? d->widget() : nullptr;
}

// Le panneau id d'une colonne d'icônes suit l'état de son panneau ADS : ouvert, il quitte la colonne ; fermé
// (espace de travail, disposition relue), il y revient ; le fermer à la main cache aussi son icône. Un panneau ordinaire n'y garde pas de place
void MainWindow::syncIconPanel(const QString& id)
{
    ads::CDockWidget* d = docks_.value(id);
    if (!d || columnBusy_) return;
    for (const IconStrip& s : strips_) {
        if (!s.icons->contains(id)) continue;
        if (!d->isClosed() && !s.icons->isDetached(id)) {
            setIconDockContent(d, iconPanels().contains(id) ? s.icons->take(id) : s.icons->remove(id).content);
        } else if (d->isClosed() && s.icons->isDetached(id)) {
            setIconDockContent(d, nullptr); // avant restore : le contenu quitte le panneau ADS
            s.icons->restore(id);
        }
        break;
    }
    updateIconPanelAction(id);
}

void MainWindow::updateIconPanelAction(const QString& id)
{
    QAction* a = commands_.value(QStringLiteral("window.panel.") + id);
    if (!a) return;
    const ads::CDockWidget* d = docks_.value(id);
    const IconStrip* s = stripOf(id);
    a->setChecked(s ? s->icons->openPanel() == id : d && !d->isClosed());
    // Réduit en icône, c'est son volet qui le montre : le bouton de la barre d'options le suit (PhotoCraft #26223)
    if (id == QLatin1String("notes") && optionsBar_) optionsBar_->setNotesPanelVisible(s ? a->isChecked() : d && d->isVisible());
}

// L'icône ou l'onglet du panneau id est tiré hors de la colonne : le panneau passe dans son panneau ADS, dans
// une fenêtre flottante que la souris emmène, avec les zones d'ancrage d'ADS comme pour un onglet ordinaire
void MainWindow::dragIconPanel(PanelIcons* column, const QString& id, const QPoint& globalPress)
{
    ads::CDockWidget* d = docks_.value(id);
    if (!d || workspaceLocked_) return;
    QWidget* content = iconPanels().contains(id) ? column->take(id) : column->remove(id).content;
    const QSize size = content->sizeHint().expandedTo(content->minimumSize()).expandedTo(QSize(260, 240));
    setIconDockContent(d, content);
    // Le panneau est ouvert sans être montré, puis mis dans une fenêtre flottante neuve, jamais montrée : comme
    // pour un onglet d'ADS. Sous Wayland, le compositeur ne place la fenêtre sous la souris que si elle n'est pas
    // encore affichée quand le glisser commence.
    struct Opener : ads::CDockWidget {
        static void open(ads::CDockWidget* d)
        {
            (d->*(&Opener::setClosedState))(false);
        }
    };
    Opener::open(d);
    d->tabWidget()->show();
    {
        const QSignalBlocker block(d->toggleViewAction());
        d->toggleViewAction()->setChecked(true);
    }
    auto* floating = new ads::CFloatingDockContainer(d);
    updateIconPanelAction(id);
    const QPoint grab(qMin(60, size.width() / 2), 12); // la souris tient la barre de titre
    // La colonne mène le glisser : l'onglet appuyé disparaît avec le volet
    QWidget* source = column;
    if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        // Wayland ne laisse pas placer une fenêtre : glisser mené par le compositeur (bloquant jusqu'au lâcher)
        ads::CFloatingDockContainer::startPlatformDragForFloatingWidget(floating, grab, size, globalPress, source);
        closeEmptyStrips();
        return;
    }
    // Ailleurs : la fenêtre suit la souris, que la source garde jusqu'au relâchement
    source->grabMouse();
    floating->startDragging(grab, size, source);
    struct Follow : QObject {
        MainWindow* window;
        ads::CFloatingDockContainer* panels;
        ads::IFloatingWidget* floating; // la même fenêtre, par son interface de déplacement
        bool eventFilter(QObject* watched, QEvent* e) override
        {
            if (e->type() == QEvent::MouseMove) {
                floating->moveFloating();
                window->trackPanelDrag(panels);
                return true;
            }
            if (e->type() == QEvent::MouseButtonRelease) {
                floating->finishDragging();
                static_cast<QWidget*>(watched)->releaseMouse();
                watched->removeEventFilter(this);
                QTimer::singleShot(0, window, [w = window] { w->closeEmptyStrips(); }); // après un retour dans la colonne
                deleteLater();
                return true;
            }
            return false;
        }
    };
    auto* follow = new Follow;
    follow->window = this;
    follow->panels = floating;
    follow->floating = floating;
    source->installEventFilter(follow);
}

// Le contenu du panneau ADS d'un panneau de la colonne : le vrai panneau quand il est sorti, sinon une page vide.
// Le panneau ADS ne reste jamais sans contenu : ADS refuse de montrer un panneau qui n'en a pas (une disposition
// relue le laisserait caché).
void MainWindow::setIconDockContent(ads::CDockWidget* d, QWidget* content)
{
    if (QWidget* old = d->takeWidget()) {
        if (old->property("iconPlaceholder").toBool()) old->deleteLater();
        else old->hide();
    }
    if (!content) {
        content = new QWidget;
        content->setProperty("iconPlaceholder", true);
    }
    d->setWidget(content, ads::CDockWidget::ForceNoScrollArea);
    content->show(); // le vrai panneau était caché tant qu'il était rangé dans la colonne
}

// Après une disposition relue : chaque panneau de la colonne là où son panneau ADS le met
void MainWindow::syncIconPanels()
{
    for (const QString& id : docks_.keys()) syncIconPanel(id);
}

// La colonne d'icônes garde sa largeur : sa zone ne s'élargit pas avec la fenêtre, sans barre d'onglets
void MainWindow::fitIconColumn()
{
    for (const IconStrip& strip : strips_) {
        ads::CDockAreaWidget* area = strip.dock->isClosed() ? nullptr : strip.dock->dockAreaWidget();
        if (!area) continue;
        area->setDockAreaFlag(ads::CDockAreaWidget::HideSingleWidgetTitleBar, true);
        area->setAllowedAreas(ads::NoDockWidgetArea); // un panneau lâché ici devient une icône (dropOnIcons)
        area->setFixedWidth(strip.icons->width());
        // Seule dans une fenêtre flottante, elle se ferme avec elle, et la fenêtre prend sa largeur
        ads::CFloatingDockContainer* floating = area->dockContainer()->floatingWidget();
        strip.dock->setFeatures(floating ? ads::CDockWidget::NoTab | ads::CDockWidget::DockWidgetClosable : ads::CDockWidget::DockWidgetFeatures(ads::CDockWidget::NoTab));
        if (floating) {
            // Au bord d'une fenêtre plus large qu'elle (son titre, le volet ouvert) : la mise en page la centrait, et le volet s'éloignait
            if (QLayoutItem* all = area->dockContainer()->layout()->itemAt(0)) {
                all->setAlignment(area->dockContainer()->openedDockAreas().size() == 1 ? Qt::AlignLeading : Qt::Alignment());
                area->dockContainer()->layout()->invalidate();
            }
            if (!strip.icons->flyout() && area->dockContainer()->openedDockAreas().size() == 1) floating->resize(area->width(), floating->height());
            continue;
        }
        // ADS pose la zone avant sa largeur fixe : le séparateur lui a donné trop de place, et le surplus resterait vide.
        // Il revient aux panneaux de droite dans la disposition de départ ; dans une disposition relue, il a été pris à
        // la vue, à gauche : le donner aux panneaux les élargirait à chaque lancement
        auto* splitter = qobject_cast<QSplitter*>(area->parentWidget());
        if (!splitter || splitter->orientation() != Qt::Horizontal) continue;
        QList<int> sizes = splitter->sizes();
        const int i = splitter->indexOf(area);
        const int extra = i >= 0 ? sizes[i] - area->width() : 0;
        if (extra <= 0) continue;
        sizes[i] -= extra;
        int next = -1; // la zone visible la plus proche, de ce côté d'abord
        for (const int step : {layoutRestored_ ? -1 : 1, layoutRestored_ ? 1 : -1})
            for (int k = i + step; k >= 0 && k < sizes.size() && next < 0; k += step)
                if (sizes[k] > 0) next = k;
        if (next < 0) continue;
        sizes[next] += extra;
        splitter->setSizes(sizes);
    }
}

bool MainWindow::event(QEvent* e)
{
    // QMainWindow n'écrit ces messages que dans sa propre barre d'état
    if (e->type() == QEvent::StatusTip && statusBar_) {
        statusBar_->showMessage(static_cast<QStatusTipEvent*>(e)->tip());
        return true;
    }
    return QMainWindow::event(e);
}

void MainWindow::changeEvent(QEvent* e)
{
    if (e->type() == QEvent::ActivationChange && area_ && !commands_.isEmpty()) updateSaveAll(); // une autre application a pu changer le fichier
    if (e->type() == QEvent::ActivationChange && !isActiveWindow()) {
        tools_.handKeyHeld = false;
        if (!objectPreviewHeld_.isEmpty()) holdObjectPreview(false);
        if (heldTool_) {
            heldTool_->keys.clear();
            finishToolHold();
        }
    }
    if (e->type() == QEvent::WindowStateChange) titleBar_->windowStateChanged();
    QMainWindow::changeEvent(e);
}

void MainWindow::showEvent(QShowEvent* e)
{
    QMainWindow::showEvent(e);
    if (!edgesInstalled_ && windowHandle()) {
        if (!systemTitleBar_) windowHandle()->installEventFilter(new FrameEdges(this));
        edgesInstalled_ = true;
        QTimer::singleShot(0, this, [this] {
            fitIconColumn(); // tailles du séparateur connues après la mise en page
            // La disposition est relue avant que la fenêtre soit montrée : ADS laisse alors cachées les fenêtres
            // flottantes, même quand leurs panneaux sont ouverts
            if (!dm_->isVisible()) return;
            for (ads::CFloatingDockContainer* f : dm_->floatingWidgets())
                if (f && !f->isVisible() && !f->dockContainer()->openedDockWidgets().isEmpty()) f->show();
        });
    }
}

// ---------------------------------------------------------------- fenêtre

void MainWindow::closeEvent(QCloseEvent* e)
{
    // Quitter vient aussi du système, qui passe par-dessus une boîte ouverte : ce qui attend un fichier doit d'abord finir
    if (watching_ || !closeViews(nullptr, false, true)) {
        e->ignore();
        return;
    }
    setHomeVisible(false); // enregistrer les panneaux de l'espace de travail, y compris les fenêtres flottantes
    setScreenMode(0); // la disposition et la taille enregistrées sont celles du mode standard
    if (panelsHidden_ != 0) togglePanels(true); // panneaux masqués par Tab : rendus avant d'enregistrer
    QSettings settings;
    settings.setValue(QStringLiteral("window/layoutVersion"), kLayoutVersion);
    settings.setValue(QStringLiteral("window/geometry"), saveGeometry());
    settings.setValue(QStringLiteral("window/docks"), dm_->saveState());
    settings.setValue(QStringLiteral("window/icons"), panelIcons_->shown());
    settings.setValue(QStringLiteral("window/iconColumns"), captureIconColumns());
    if (keepToolSettings) {
        saveToolSettings(settings, tools_);
        QVariantList recent;
        for (Tool t : toolBox_->recentTools()) recent << static_cast<int>(t);
        settings.setValue(QStringLiteral("tools/recentTools"), recent);
    }
    settings.sync();
    if (prefs_.resetOnQuit) resetSavedSettings(); // « Réinitialiser les préférences à la fermeture »
    e->accept();
}

void MainWindow::startRecovery(const QString& dir)
{
    if (recovery_) return;
    recovery_ = new Recovery(this, dir);
    if (prefs_.recoverOnLaunch) recovery_->reopen();
}

void MainWindow::askScratchDisks()
{
    Preferences p = prefs_;
    if (!::askScratchDisks(this, p)) return;
    prefs_.scratchFolders = p.scratchFolders;
    prefs_.save();
    if (scratch_) scratch_->configure(prefs_);
}

void MainWindow::firstTool()
{
    if (!QSettings().contains(QStringLiteral("tools/tool"))) setTool(Tool::Move);
}

void MainWindow::startScratch()
{
    if (!scratch_) scratch_ = new ScratchDisk(this);
}

// Un clic sur l'image donne sa couleur au sélecteur ouvert (#19717) ; un seul endroit pour tous (PhotoCraft #21906)
void MainWindow::sampleInto(ColorPickerDialog& picker)
{
    Session* s = currentSession();
    if (!s) return;
    // Hors de l'image, la couleur affichée ; un glisser continue le prélèvement (PhotoCraft #21010)
    const auto pick = [this, s, &picker, canvas = QPointer(currentCanvas())](QPoint p, QPoint global) {
        if (canvas && !s->docRect().contains(p)) {
            const QPointF at = canvas->mapFromGlobal(global);
            if (canvas->openArea().contains(at))
                if (const auto shown = canvas->shownAt(at)) picker.setColor(*shown);
            return;
        }
        // Avec la Taille et l'Échantillon de la Pipette, comme elle (PhotoCraft #16746)
        const Session::SampleBox size(imagepick::sampleSize(), shownZoom());
        const img::SampleLayers from = tools_.eyedropperLayers;
        // En Lab, les nombres gardés du pixel, sans passer par le RVB (PhotoCraft #19720)
        if (const auto lab = s->pickLab(p, size, from)) picker.chooseLab(*lab);
        else if (const auto tone = s->pickInkTone(p, size.size)) picker.setColor(*tone);
        else if (const auto color = s->pickColor(p, size, from)) picker.setColor(*color);
    };
    // Le clic droit ouvre le menu de la Pipette sans rien prélever ; le sélecteur reste ouvert (PhotoCraft #19715)
    imagepick::attachEyedropper(&picker, pick, [this](QPoint p, QPoint global) { execContextMenu(eyedropperItems(p), global); });
    infoPanel_->showColorHint(infoHints_);
    connect(&picker, &QDialog::finished, infoPanel_, [this] { infoPanel_->showColorHint(false); });
}

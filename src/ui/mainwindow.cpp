#include "mainwindow.h"
#include "colorpicker.h"
#include "contactsheet.h"
#include "characterpanel.h"
#include "paragraphpanel.h"
#include "warptextdialog.h"
#include "glyphspanel.h"
#include "analysisdialogs.h"
#include "measurementlogpanel.h"
#include "propertiespanel.h"
#include "documentarea.h"
#include "colormenu.h"
#include "toolbardialog.h"
#include "core/artboard.h"
#include "artboardexport.h"
#include "layercompspanel.h"
#include "actionspanel.h"
#include "batchdialog.h"
#include "textstylespanel.h"
#include "typetaskbar.h"
#include "updater.h"
#include "filtergallery.h"
#include "core/frame.h"
#include "core/smartobject.h"
#include "core/layermask.h"
#include "core/stack.h"
#include "core/pathexport.h"
#include "i18n.h"
#include "core/lutexport.h"

#include "newdocdialog.h"
#include "shapepicker.h"
#include "textrender.h"
#include "notespanel.h"

#include "core/history.h"

#include "shortcutsdialog.h"

#include "blendcombo.h"
#include "colorrangedialog.h"
#include "core/applyimage.h"
#include "canvaswidget.h"
#include "colorpanel.h"
#include "colorwell.h"
#include "glview.h"
#include "imagedialogs.h"
#include "core/fileformat.h"
#include "historypanel.h"
#include "infopanel.h"
#include "navigatorpanel.h"
#include "histogrampanel.h"
#include "brushsettingspanel.h"
#include "brushespanel.h"
#include "clonesourcepanel.h"
#include "toolsettings.h"
#include "toolpresets.h"
#include "modifierkeyspanel.h"
#include "gradientpicker.h"
#include "patternpicker.h"
#include "layerspanel.h"
#include "optionsbar.h"
#include "session.h"
#include "slicedialogs.h"
#include "guidedialogs.h"
#include "layerstyledialog.h"
#include "stylepicker.h"
#include "channelspanel.h"
#include "channeldialogs.h"
#include "theme.h"
#include "titlebar.h"
#include "panelicons.h"
#include "adjustdialogs.h"
#include "adjusticon.h"
#include "imagepick.h"
#include "renderdialogs.h"
#include "lensbatch.h"
#include "lensdialog.h"
#include "liquifydialog.h"
#include "exportdialog.h"
#include "printdialog.h"
#include "fileinfodialog.h"
#include "findreplace.h"
#include "searchdialog.h"
#include "imageprocessor.h"
#include "core/scancrop.h"
#include "core/layercss.h"
#include "toolbox.h"
#include "icons.h"

#include <DockAreaWidget.h>
#include <DockContainerWidget.h>
#include <DockWidgetTab.h>
#include <FloatingDockContainer.h>
#include <DockManager.h>
#include <DockWidget.h>

#include <QDockWidget>
#include <QApplication>
#include <QDoubleSpinBox>
#include <QDesktopServices>
#include <QDir>
#include <QSplitter>
#include <QGroupBox>
#include <QRadioButton>
#include <QRandomGenerator>
#include <QCheckBox>
#include <QClipboard>
#include <QFontComboBox>
#include <QFontDatabase>
#include <QGridLayout>
#include <QGuiApplication>
#include <QComboBox>
#include <QCloseEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QTreeWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QImageReader>
#include <QImageWriter>
#include <QBuffer>
#include <QFile>
#include <QLabel>
#include <QListWidget>
#include <QToolButton>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QWindow>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QActionGroup>
#include <QElapsedTimer>
#include <QLineEdit>
#include <QInputDialog>
#include <QMenu>
#include <QWidgetAction>
#include <QMimeData>
#include <QPointer>
#include <QScreen>
#include <QUrl>
#include <QStandardPaths>
#include <QTimer>
#include <QDropEvent>
#include <QDataStream>
#include <QOpenGLWidget>
#include <QPainter>
#include <QAbstractButton>
#include <QDateTime>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QTextEdit>
#include <QAbstractSpinBox>
#include <QKeyEvent>
#include <QShortcut>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QStatusBar>
#include <QTabWidget>

namespace {

constexpr const char* kFontPreviewIds[] = {"type.fontPreviewSize.small", "type.fontPreviewSize.medium", "type.fontPreviewSize.large",
                                           "type.fontPreviewSize.extraLarge", "type.fontPreviewSize.huge"};

// Un paragraphe de faux texte, celui de PhotoCraft
constexpr const char* kLoremIpsum =
    "Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do eiusmod tempor incididunt ut labore et dolore magna aliqua. "
    "Ut enim ad minim veniam, quis nostrud exercitation ullamco laboris nisi ut aliquip ex ea commodo consequat. "
    "Duis aute irure dolor in reprehenderit in voluptate velit esse cillum dolore eu fugiat nulla pariatur. "
    "Excepteur sint occaecat cupidatat non proident, sunt in culpa qui officia deserunt mollit anim id est laborum. "
    "Neque porro quisquam est qui dolorem ipsum quia dolor sit amet, consectetur, adipisci velit. "
    "Dum verba in pagina disponuntur, lector ordinem litterarum et spatium inter lineas considerat. "
    "Scriptor idem initium retinet et diversas sententias addit, ut forma paginae sine imagine clarius appareat. "
    "Alia verba brevia sunt, alia longiora, et finis cuiusque lineae pro latitudine spatii mutatur. "
    "Interdum pagina amplior plures litteras recipit, interdum angusta paucis verbis impletur. "
    "Utraque forma exemplum praebet, dum verba suo ordine manent.";

// Texte › OpenType : commandes à bascule et fonction de chacune ; Chiffres : combinaisons de lnum, onum, pnum, tnum
using OT = img::TextContent::OpenType;
constexpr std::pair<const char*, uint32_t> kOpenTypeToggles[] = {
    {"type.openType.standardLigatures", OT::Liga},  {"type.openType.contextualAlternates", OT::Calt}, {"type.openType.discretionaryLigatures", OT::Dlig},
    {"type.openType.swash", OT::Swsh},              {"type.openType.oldstyle", OT::Onum},             {"type.openType.stylisticAlternates", OT::Salt},
    {"type.openType.titlingAlternates", OT::Titl},  {"type.openType.ornaments", OT::Ornm},            {"type.openType.ordinals", OT::Ordn},
    {"type.openType.fractions", OT::Frac},
};
constexpr uint32_t kNumeralMask = OT::Lnum | OT::Onum | OT::Pnum | OT::Tnum;
constexpr const char* kNumeralIds[9] = {"type.openType.numerals.default",          "type.openType.numerals.lining",
                                        "type.openType.numerals.oldstyle",         "type.openType.numerals.proportional",
                                        "type.openType.numerals.tabular",          "type.openType.numerals.proportionalLining",
                                        "type.openType.numerals.tabularLining",    "type.openType.numerals.proportionalOldstyle",
                                        "type.openType.numerals.tabularOldstyle"};
constexpr uint32_t kNumeralBits[9] = {0, OT::Lnum, OT::Onum, OT::Pnum, OT::Tnum, OT::Pnum | OT::Lnum, OT::Tnum | OT::Lnum, OT::Pnum | OT::Onum, OT::Tnum | OT::Onum};

// Affichage › Format des pixels : préréglages de Photoshop (largeur d'un pixel pour une hauteur de 1)
constexpr std::pair<const char*, double> kPixelAspects[] = {
    {"view.pixelAspectRatio.square", 1.0},
    {"view.pixelAspectRatio.d1DvNtsc", 0.9091},
    {"view.pixelAspectRatio.d1DvPal", 1.0940},
    {"view.pixelAspectRatio.d1DvNtscWidescreen", 1.2121},
    {"view.pixelAspectRatio.hdv1080", 1.3333},
    {"view.pixelAspectRatio.d1DvPalWidescreen", 1.4587},
    {"view.pixelAspectRatio.dvcproHd1080", 1.5},
    {"view.pixelAspectRatio.anamorphic2To1", 2.0},
};

// Formats d'enregistrement : le format d'Imagine garde les calques, les autres enregistrent l'image aplatie.
const char* kNativeSuffix = "imagine";
const char* kOriginMime = "application/x-imagine-origin"; // position d'une copie dans son document, pour « Coller en place »
const char* kSaveFilters = QT_TRANSLATE_NOOP(
    "MainWindow", "Imagine (*.imagine);;PNG (*.png);;JPEG (*.jpg *.jpeg);;WebP (*.webp);;TIFF (*.tif *.tiff);;BMP (*.bmp)");
constexpr int kMaxSide = 30000;
// Espaces de travail prédéfinis, dans l'ordre du menu Fenêtre › Espace de travail
const QStringList kBuiltinWorkspaces = {QStringLiteral("essentials"), QStringLiteral("photography"), QStringLiteral("painting"),
                                        QStringLiteral("pixelArt"), QStringLiteral("graphicAndWeb"), QStringLiteral("motion")};
constexpr int kLayoutVersion = 14; // à augmenter quand les panneaux changent : l'ancienne disposition est ignorée

// Arborescence des menus de Photoshop, en français et en anglais (tools/gen_menus.py).
struct MenuEntry {
    const char *pathFr, *labelFr, *shortcut, *id, *pathEn, *labelEn;
    // Chemin et libellé dans la langue de l'interface
    QString path() const { return QString::fromUtf8(i18n::english() ? pathEn : pathFr); }
    const char* label() const { return i18n::english() ? labelEn : labelFr; }
};
const MenuEntry kMenus[] = {
#include "menucatalog.inc"
};

// Les styles de texte par défaut (Texte › Enregistrer les styles de texte par défaut)
std::optional<img::TextStyles> defaultTextStyles()
{
    const QByteArray b = QSettings().value(QStringLiteral("type/defaultTextStyles")).toByteArray();
    if (b.isEmpty()) return std::nullopt;
    return img::decodeTextStyles(reinterpret_cast<const uint8_t*>(b.constData()), static_cast<size_t>(b.size()));
}

// Panneau Actions : les commandes qui s'enregistrent (celles qui agissent sur l'image ou le document ; pas
// l'affichage, les panneaux, l'espace de travail ni l'aide, que Photoshop n'enregistre pas non plus)
bool actionRecordable(const QString& id)
{
    for (const char* prefix : {"view.", "window.", "workspace.", "help.", "file.openRecent.", "edit.preferences.", "plugins."})
        if (id.startsWith(QLatin1String(prefix))) return false;
    for (const char* other : {"edit.undo", "edit.redo", "edit.stepForward", "edit.stepBackward", "file.exit", "edit.keyboardShortcuts", "edit.menus",
                              "edit.toolbar", "file.close", "file.closeAll", "file.closeOthers"})
        if (id == QLatin1String(other)) return false;
    return true;
}

// Libellé d'une commande dans le panneau Actions : son texte de menu, sans « & » ni points de suspension
QString actionLabel(const QAction* a)
{
    QString t = a->text();
    t.remove(QLatin1Char('&'));
    while (t.endsWith(QChar(0x2026)) || t.endsWith(QLatin1Char('.'))) t.chop(1);
    return t.trimmed();
}

// Fenêtres flottantes d'ADS rattachées à la fenêtre principale (fenêtre parente : xdg_toplevel.set_parent
// sous Wayland, WM_TRANSIENT_FOR sous X11), comme les panneaux flottants de Photoshop : elles restent devant
// elle, sans entrée dans la barre des tâches. ADS les crée sans parent (cmake/patch-qtads.cmake) et ne les
// garde devant que sous X11 ; sous Wayland, un clic dans la fenêtre principale ou le lâcher d'un panneau
// sur elle (ADS active alors la fenêtre qui reçoit le dépôt) les faisait passer derrière.
// La fenêtre parente est donnée à l'affichage, avant que Qt ne crée la fenêtre du système.
class FloatingParent : public QObject {
public:
    explicit FloatingParent(QWidget* main) : QObject(main), main_(main) {}

protected:
    bool eventFilter(QObject* obj, QEvent* e) override
    {
        if (e->type() != QEvent::Show) return false;
        auto* floating = qobject_cast<ads::CFloatingDockContainer*>(obj);
        if (!floating || !floating->windowHandle() || floating->windowHandle()->transientParent()) return false;
        floating->windowHandle()->setTransientParent(main_->windowHandle());
        return false;
    }

private:
    QWidget* main_;
};

} // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("Imagine"));
    resize(1500, 920);
    // Sans cadre du système : la barre de titre d'Imagine porte les menus, le titre et les boutons (PhotoCraft)
    setWindowFlag(Qt::FramelessWindowHint);
    menuBar_ = new QMenuBar;
    titleBar_ = new TitleBar(this, menuBar_);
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
    dm_ = new DM(this);
    dm_->setStyleSheet(dm_->styleSheet() + theme::dockStyleSheet());
    auto* floatingParent = new FloatingParent(this);
    connect(dm_, &DM::floatingWidgetCreated, floatingParent,
            [floatingParent](ads::CFloatingDockContainer* f) { f->installEventFilter(floatingParent); });

    // Une fenêtre qui reçoit son premier widget OpenGL après son affichage est recréée (elle clignote) :
    // ce widget vide lui donne dès le départ le bon type de surface.
    if (GlView::available()) {
        auto* warm = new QOpenGLWidget(this);
        warm->setGeometry(0, 0, 0, 0);
        warm->hide();
    }

    prefs_ = Preferences::load();
    if (keepToolSettings) loadToolSettings(QSettings(), tools_); // réglages des outils du lancement précédent
    createBars();
    createDocks();
    createMenus();
    applyPreferences();

    // Barre d'état comme au bas d'une fenêtre de document de Photoshop : zoom, puis informations
    zoomField_ = new QLineEdit;
    zoomField_->setObjectName(QStringLiteral("statusZoom"));
    zoomField_->setFixedWidth(68);
    zoomField_->setFrame(false);
    zoomField_->setStyleSheet(QStringLiteral("QLineEdit { background: transparent; }"));
    connect(zoomField_, &QLineEdit::editingFinished, this, [this] {
        // Une valeur tapée puis Entrée : le zoom, comme dans Photoshop (« 50 », « 50 % », « 33,3 »)
        CanvasWidget* c = currentCanvas();
        if (!c) return;
        QString t = zoomField_->text();
        t.remove(QLatin1Char('%')).replace(QLatin1Char(','), QLatin1Char('.'));
        bool ok = false;
        const double v = t.trimmed().toDouble(&ok);
        if (ok && v > 0) c->zoomTo(std::clamp(v / 100.0, 0.01, 32.0), QPointF(c->rect().center()));
        updateStatus();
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
        auto* menu = new QMenu(infoButton_);
        auto* group = new QActionGroup(menu);
        const std::pair<StatusInfo, QString> items[] = {
            {StatusInfo::DocumentSizes, tr("Tailles du document")},         {StatusInfo::DocumentProfile, tr("Profil du document")},
            {StatusInfo::DocumentDimensions, tr("Dimensions du document")}, {StatusInfo::MeasurementScale, tr("Échelle de mesure")},
            {StatusInfo::ScratchSizes, tr("Tailles du disque de travail")}, {StatusInfo::Efficiency, tr("Efficacité")},
            {StatusInfo::Timing, tr("Durée")},                              {StatusInfo::CurrentTool, tr("Outil actif")},
            {StatusInfo::Exposure32, tr("Exposition 32 bits")},             {StatusInfo::SaveProgress, tr("Progression de l'enregistrement")},
            {StatusInfo::SmartObjects, tr("Objets dynamiques")},            {StatusInfo::LayerCount, tr("Nombre de calques")}};
        statusInfo_ = static_cast<StatusInfo>(std::clamp(QSettings().value(QStringLiteral("status/info"), 0).toInt(), 0, 11));
        for (const auto& [info, label] : items) {
            QAction* a = menu->addAction(label);
            a->setCheckable(true);
            a->setChecked(info == statusInfo_);
            a->setActionGroup(group);
            // Pas de profondeur 32 bits dans Imagine
            a->setEnabled(info != StatusInfo::Exposure32);
            connect(a, &QAction::triggered, this, [this, info] { setStatusInfo(info); });
        }
        infoButton_->setMenu(menu);
    }
    statusBar()->addWidget(zoomField_);
    statusBar()->addWidget(infoLabel_);
    statusBar()->addWidget(infoButton_);

    QSettings settings;
    restoreGeometry(settings.value(QStringLiteral("window/geometry")).toByteArray());
    defaultDocks_ = dm_->saveState(); // « Les indispensables », base des espaces prédéfinis
    if (settings.value(QStringLiteral("window/layoutVersion")).toInt() == kLayoutVersion) {
        const QByteArray layout = settings.value(QStringLiteral("window/docks")).toByteArray();
        if (!layout.isEmpty()) dm_->restoreState(layout);
        syncIconPanels();
        if (settings.contains(QStringLiteral("window/icons"))) panelIcons_->setShown(settings.value(QStringLiteral("window/icons")).toStringList());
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
    setWorkspaceLocked(settings.value(QStringLiteral("workspace/locked"), false).toBool());
    refreshWorkspaceMenu();
    fitIconColumn();
    connect(QApplication::clipboard(), &QClipboard::dataChanged, this, &MainWindow::updateActions);
    currentChanged();
    // De retour dans Imagine : les objets liés dont le fichier a changé sont mis à jour (comme Photoshop)
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive) updateModifiedLinks();
    });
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
    connect(toolBox_, &ToolBox::customizeRequested, this, [this] { commands_[QStringLiteral("edit.toolbar")]->trigger(); });
    connect(toolBox_->colorWell(), &ColorWell::changed, this, &MainWindow::colorsChanged);
    connect(toolBox_->quickMaskButton(), &QToolButton::clicked, this, [this] { commands_[QStringLiteral("select.editInQuickMaskMode")]->trigger(); });
    connect(optionsBar_, &OptionsBar::changed, this, &MainWindow::brushChanged);
    connect(optionsBar_, &OptionsBar::colorsChanged, this, &MainWindow::colorsChanged);
    // Outil Plan de travail : la taille va au plan choisi (son coin haut gauche reste), sinon au prochain plan
    connect(optionsBar_, &OptionsBar::artboardSizeChosen, this, [this](int width, int height) {
        CanvasWidget* c = currentCanvas();
        const int b = c ? img::artboardOf(c->session()->doc(), c->session()->doc().active()) : -1;
        if (b < 0) {
            tools_.artboard.width = width;
            tools_.artboard.height = height;
            return;
        }
        const img::Rect r = c->session()->doc().layer(b).artboard->rect;
        c->session()->setArtboardRect(b, QRect(r.x, r.y, width, height));
    });
    connect(optionsBar_, &OptionsBar::zoomActualRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->zoomActual();
    });
    connect(optionsBar_, &OptionsBar::transformEdited, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->update();
    });
    // Barre des tâches contextuelle du texte : posée sur la vue du document en cours
    taskBarPinned_ = QSettings().value(QStringLiteral("taskBar/pinned"), false).toBool();
    // Outils Texte
    connect(optionsBar_, &OptionsBar::warpTextRequested, this, [this] { commands_[QStringLiteral("type.warpText")]->trigger(); });
    connect(optionsBar_, &OptionsBar::textOptionsChanged, this, [this] {
        if (characterPanel_) characterPanel_->refresh();
        if (paragraphPanel_) paragraphPanel_->refresh();
        CanvasWidget* c = currentCanvas();
        const img::Layer* l = c ? c->session()->doc().activeLayer() : nullptr;
        if (c && (c->isEditingText() || (l && l->text && !ToolState::typeMaskTool(tools_.tool)))) {
            c->applyTextOptions();
            return;
        }
        // Sans texte : la couleur choisie devient la couleur de premier plan, comme dans Photoshop
        const QColor color = QColor::fromRgbF(tools_.text.color[0], tools_.text.color[1], tools_.text.color[2]);
        if (color != tools_.foreground) {
            tools_.foreground = color;
            colorsChanged();
        }
    });
    connect(optionsBar_, &OptionsBar::sliceOrderRequested, this, [this](int order) {
        Session* s = idleSession();
        if (s && s->selectedSlices().size() == 1) s->reorderSlice(s->selectedSlices()[0], static_cast<Session::SliceOrder>(order));
    });
    connect(optionsBar_, &OptionsBar::slicePromoteRequested, this, [this] {
        Session* s = idleSession();
        if (!s || !s->selectedAutoSlice() || s->slicesLocked()) return;
        if (const uint32_t id = s->promoteSlice(*s->selectedAutoSlice())) s->selectSlices({id});
    });
    connect(optionsBar_, &OptionsBar::sliceDivideRequested, this, [this] {
        Session* s = idleSession();
        if (!s || s->selectedSlices().size() != 1 || s->slicesLocked()) return;
        const uint32_t id = s->selectedSlices()[0];
        const std::vector<img::Slice> before = s->doc().slices;
        const img::Rect r = s->slice(id)->rect;
        const auto cuts = askDivideSlice(this, QSize(r.w, r.h), [s, id, &before](const SliceCuts& c) {
            // Aperçu : les tranches divisées, sans état d'historique ; rien coché : les tranches d'avant
            s->previewSlices(before);
            if (auto next = s->dividedSlices(id, c.xs, c.ys)) s->previewSlices(std::move(*next));
        });
        if (cuts) s->divideSlice(id, cuts->xs, cuts->ys);
    });
    connect(optionsBar_, &OptionsBar::sliceAlignRequested, this, [this](int mode) {
        if (Session* s = idleSession()) s->alignSlices(mode);
    });
    connect(optionsBar_, &OptionsBar::sliceOptionsRequested, this, &MainWindow::editSliceOptions);
    connect(optionsBar_, &OptionsBar::slicesFromGuidesRequested, this, [this] {
        if (Session* s = idleSession()) s->slicesFromGuides();
    });
    connect(optionsBar_, &OptionsBar::alignRequested, this, &MainWindow::alignLayers);
    connect(optionsBar_, &OptionsBar::distributeRequested, this, &MainWindow::distributeLayers);
    connect(optionsBar_, &OptionsBar::subjectRequested, this, [this] {
        // Bouton de la barre d'options : « Échantillonner tous les calques » de l'outil actif
        const bool all = tools_.tool == Tool::ObjectSelection ? tools_.object.allLayers
                         : tools_.tool == Tool::QuickSelection ? tools_.quick.allLayers
                                                               : tools_.wand.allLayers;
        selectSubject(all);
    });
    connect(optionsBar_, &OptionsBar::textCommitRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->commitText();
    });
    connect(optionsBar_, &OptionsBar::textCancelRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->cancelText();
    });
    connect(optionsBar_, &OptionsBar::textOrientationRequested, this, [this] {
        CanvasWidget* c = currentCanvas();
        if (c) c->commitText();
        const img::Layer* l = c ? c->session()->doc().activeLayer() : nullptr;
        if (l && l->text && !ToolState::typeMaskTool(tools_.tool)) {
            setTextVertical(!l->text->vertical);
            return;
        }
        // Sans calque de texte : l'outil de l'autre orientation
        switch (tools_.tool) {
        case Tool::Type: setTool(Tool::VerticalType); break;
        case Tool::VerticalType: setTool(Tool::Type); break;
        case Tool::HorizontalTypeMask: setTool(Tool::VerticalTypeMask); break;
        case Tool::VerticalTypeMask: setTool(Tool::HorizontalTypeMask); break;
        default: break;
        }
    });
    connect(optionsBar_, &OptionsBar::transformCommitRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->commitTransform();
    });
    connect(optionsBar_, &OptionsBar::transformCancelRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->cancelTransform();
    });
    connect(optionsBar_, &OptionsBar::warpToggleRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->toggleWarp();
    });
    connect(optionsBar_, &OptionsBar::warpGridRequested, this, [this](int n) {
        if (CanvasWidget* c = currentCanvas()) c->setWarpGrid(n);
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
        // Comme Calque › Masque vectoriel › Tracé sélectionné
        if (QAction* a = command(QStringLiteral("layer.vectorMask.currentPath")); a && a->isEnabled()) a->trigger();
    });
    connect(optionsBar_, &OptionsBar::pathShapeRequested, this, [this] {
        Session* s = idleSession();
        if (!s) return;
        if (CanvasWidget* c = currentCanvas()) c->endPath(); // le tracé en cours de dessin, terminé d'abord
        const QColor fill = tools_.shape.fill.isValid() ? tools_.shape.fill : tools_.foreground;
        if (s->activePath() == Session::kLayerPath || s->shapeFromPath(s->activePath(), toRgba8(fill), ToolState::shapeStroke(tools_.shape)) < 0)
            QMessageBox::warning(this, tr("Imagine"), tr("Aucun tracé pour créer une forme : dessinez-en un avec la Plume ou choisissez-en un dans le panneau Tracés."));
    });
    connect(optionsBar_, &OptionsBar::shapeFillChosen, this, [this](const QColor& c) {
        // Comme dans Photoshop, le Fond s'applique aussi au calque de forme actif
        if (Session* s = currentSession(); s && s->doc().activeLayer() && s->doc().activeLayer()->shape) s->setShapeColor(s->doc().active(), toRgba8(c));
    });
    connect(optionsBar_, &OptionsBar::shapeSizeRequested, this, [this](double width, double height) {
        if (Session* s = currentSession(); s && s->doc().activeLayer() && s->doc().activeLayer()->shape) s->resizeShape(s->doc().active(), width, height);
    });
    connect(optionsBar_, &OptionsBar::shapeStrokeChanged, this, [this] {
        // Le contour aussi (couleur, épaisseur, type), comme Photoshop
        if (Session* s = currentSession(); s && s->doc().activeLayer() && s->doc().activeLayer()->shape)
            s->setShapeStroke(s->doc().active(), ToolState::shapeStroke(tools_.shape));
    });
    connect(optionsBar_, &OptionsBar::pathOpChosen, this, [this](img::PathOp op) {
        if (CanvasWidget* c = currentCanvas()) c->setSelectedSubpathsOp(op);
    });
    connect(optionsBar_, &OptionsBar::frontImageRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) optionsBar_->setPerspectiveSize(c->session()->docRect().size());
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
        if (!s || s->doc().countGroups.empty()) return;
        const img::CountGroup& g = s->doc().countGroups[static_cast<size_t>(std::clamp(s->doc().activeCountGroup, 0, static_cast<int>(s->doc().countGroups.size()) - 1))];
        const QColor c = ColorPickerDialog::getColor(QColor(g.color.r, g.color.g, g.color.b), this, tr("Couleur du comptage"));
        if (c.isValid())
            s->editCountGroup([c](img::CountGroup& grp) { grp.color = {static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue()), 255}; },
                              tr("Couleur du groupe de comptage"));
    });
    connect(optionsBar_, &OptionsBar::countSizesEdited, this, [this](int marker, int label) {
        Session* s = currentSession();
        if (!s || s->doc().countGroups.empty()) return;
        const img::CountGroup& g = s->doc().countGroups[static_cast<size_t>(std::clamp(s->doc().activeCountGroup, 0, static_cast<int>(s->doc().countGroups.size()) - 1))];
        if (g.markerSize == marker && g.labelSize == label) return;
        s->editCountGroup([marker, label](img::CountGroup& grp) {
            grp.markerSize = marker;
            grp.labelSize = label;
        }, tr("Taille du comptage"));
    });
    // Outil Annotation
    connect(optionsBar_, &OptionsBar::notesClearAllRequested, this, [this] {
        Session* s = currentSession();
        if (s && !s->doc().notes.empty() && confirmNotes(tr("Voulez-vous vraiment supprimer toutes les annotations ?"))) s->clearNotes();
    });
    connect(optionsBar_, &OptionsBar::notesPanelRequested, this, [this] { docks_[QStringLiteral("notes")]->toggleView(!docks_[QStringLiteral("notes")]->isVisible()); });
    connect(optionsBar_, &OptionsBar::usePatternRequested, this, [this] {
        Session* s = currentSession();
        if (!s || currentCanvas()->isStroking() || !canPaint(s)) return;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        s->patchWithPattern(tools_.pattern);
        QApplication::restoreOverrideCursor();
    });
    connect(optionsBar_, &OptionsBar::rulerScaleToggled, this, &MainWindow::rulerChanged);
    connect(optionsBar_, &OptionsBar::rulerClearRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->clearRuler();
    });
    connect(optionsBar_, &OptionsBar::mergeComponentsRequested, this, [this] {
        // Comme Photoshop : sur le tracé choisi dans le panneau Tracés (tracé de travail ou enregistré), ses
        // composants sont fondus ; sinon, sur le calque de forme
        Session* s = idleSession();
        if (!s) return;
        if (s->activePath() != Session::kLayerPath)
            if (img::Path* path = s->pathAt(s->activePath()); path && !path->empty()) {
                *path = img::bakePath(*path);
                s->pathEdited(tr("Fusionner les composants de forme"));
                return;
            }
        combineShapes(-1);
    });
    connect(optionsBar_, &OptionsBar::fitOnScreenRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->fitToWindow();
    });
    connect(optionsBar_, &OptionsBar::fillScreenRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->fillScreen();
    });
    // Double-clic sur l'outil Zoom : 100 % ; sur la Main : taille écran (Photoshop)
    connect(toolBox_, &ToolBox::toolDoubleClicked, this, [this](Tool t) {
        if (t == Tool::Zoom) commands_[QStringLiteral("view.actualPixels")]->trigger();
        else if (t == Tool::Hand) commands_[QStringLiteral("view.fitOnScreen")]->trigger();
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
    // Tab : masquer ou montrer les panneaux, les outils et la barre d'options ; Maj + Tab : les panneaux seuls (Photoshop).
    // Dans un champ ou pendant la saisie d'un texte, la touche garde son rôle
    auto* tab = new QShortcut(QKeySequence(Qt::Key_Tab), this);
    auto* shiftTab = new QShortcut(QKeySequence(Qt::SHIFT | Qt::Key_Tab), this);
    const auto tabKey = [this, tab, shiftTab](bool shift) {
        QWidget* fw = QApplication::focusWidget();
        CanvasWidget* c = currentCanvas();
        const bool typing = (c && c->isEditingText()) || qobject_cast<QLineEdit*>(fw) || qobject_cast<QAbstractSpinBox*>(fw) ||
                            qobject_cast<QTextEdit*>(fw) || qobject_cast<QPlainTextEdit*>(fw);
        if (typing && fw) {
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
    // « \ » : le masque de fusion du calque actif en surimpression, ou l'image (Photoshop)
    key("\\", [this] {
        if (Session* s = currentSession(); s && s->hasMask()) s->setMaskView(s->maskView() == 2 ? 0 : 2);
    });
    key("F", [this] { setScreenMode((screenMode_ + 1) % 3); });
    key("Shift+F", [this] { setScreenMode((screenMode_ + 2) % 3); });
    key("[", [this] { resizeBrush(1 / 1.15); });
    key("]", [this] { resizeBrush(1.15); });
}

void MainWindow::createDocks()
{
    // Zone centrale : les documents en onglets, ou un message d'accueil quand rien n'est ouvert.
    area_ = new DocumentArea;
    tabs_ = area_->tabs();
    tabs_->tabBar()->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(tabs_->tabBar(), &QWidget::customContextMenuRequested, this, [this](QPoint pos) {
        const int index = tabs_->tabBar()->tabAt(pos);
        if (index < 0) return;
        tabs_->setCurrentIndex(index); // le menu porte sur l'onglet cliqué
        execContextMenu(tabContextItems(), tabs_->tabBar()->mapToGlobal(pos));
    });
    connect(tabs_, &QTabWidget::currentChanged, this, &MainWindow::currentChanged);
    connect(area_, &DocumentArea::closeRequested, this, &MainWindow::closeTab);

    auto* central = new ads::CDockWidget(dm_, tr("Documents"));
    central->setObjectName(QStringLiteral("documents"));
    central->setWidget(area_, ads::CDockWidget::ForceNoScrollArea);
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
    layersPanel_->setAdjustmentMenu(adjustmentLayerMenu());
    {
        // Bouton fx : Options de fusion, puis les effets, comme le menu Calque › Style de calque
        auto* fxMenu = new QMenu(this);
        for (const char* id : std::initializer_list<const char*>{"layer.layerStyle.blendingOptions", nullptr, "layer.layerStyle.bevelEmboss", "layer.layerStyle.stroke",
                               "layer.layerStyle.innerShadow", "layer.layerStyle.innerGlow", "layer.layerStyle.satin", "layer.layerStyle.colorOverlay",
                               "layer.layerStyle.gradientOverlay", "layer.layerStyle.patternOverlay", "layer.layerStyle.outerGlow",
                               "layer.layerStyle.dropShadow"}) {
            if (!id) fxMenu->addSeparator();
            else if (QAction* act = commands_.value(QLatin1String(id))) fxMenu->addAction(act);
        }
        layersPanel_->setStyleMenu(fxMenu);
        connect(layersPanel_, &LayersPanel::editStyle, this, [this](int, int kind) {
            openLayerStyle(kind < 0 ? std::nullopt : std::optional(static_cast<img::FxKind>(kind)));
        });
    }
    connect(layersPanel_, &LayersPanel::editAdjustment, this, &MainWindow::editAdjustmentLayer);
    connect(layersPanel_, &LayersPanel::editContentsRequested, this, [this](int) { editSmartContents(); });
    connect(layersPanel_, &LayersPanel::editSmartFilterRequested, this, [this](int layer, int k) {
        QTimer::singleShot(0, this, [this, layer, k] { editSmartFilter(layer, k); }); // après le double-clic
    });
    connect(layersPanel_, &LayersPanel::smartFilterOptionsRequested, this, [this](int layer, int k) {
        QTimer::singleShot(0, this, [this, layer, k] { smartFilterBlendingOptions(layer, k); });
    });
    connect(layersPanel_, &LayersPanel::editTextRequested, this, [this](int layer) {
        CanvasWidget* c = currentCanvas();
        if (!c || layer < 0 || layer >= c->session()->doc().layerCount() || !c->session()->doc().layer(layer).text) return;
        setTool(c->session()->doc().layer(layer).text->vertical ? Tool::VerticalType : Tool::Type);
        c->editTextLayer(layer);
    });
    connect(layersPanel_, &LayersPanel::contextMenuRequested, this, [this](int layer, LayersPanel::MenuPart part, QPoint global) {
        const auto items = layerContextItems(layer, static_cast<int>(part));
        if (part != LayersPanel::MenuPart::Layer || layer < 0) {
            execContextMenu(items, global);
            return;
        }
        QMenu colors; // les couleurs du calque, en bas du menu comme dans Photoshop
        layersPanel_->addColorItems(&colors);
        execContextMenu(items, global, &colors);
    });
    connect(layersPanel_, &LayersPanel::newLayerDialog, this, &MainWindow::newLayerDialog);
    historyPanel_ = new HistoryPanel;
    connect(historyPanel_, &HistoryPanel::commandRequested, this, [this](const QString& id) {
        if (QAction* a = commands_.value(id); a && a->isEnabled()) a->trigger();
    });
    propertiesPanel_ = new PropertiesPanel([this](const QString& id) { return commands_.value(id); });
    connect(propertiesPanel_, &PropertiesPanel::editAdjustmentRequested, this, &MainWindow::editAdjustmentLayer);
    propertiesPanel_->setAdjustmentEditor([this](QWidget* host, int index) { buildAdjustmentEditor(host, index); });
    // Pipettes des réglages : la vue de l'image active
    imagepick::setSource({[this]() -> QRect {
                              CanvasWidget* c = currentCanvas();
                              return c && c->isVisible() ? QRect(c->mapToGlobal(QPoint(0, 0)), c->size()) : QRect();
                          },
                          [this](QPoint global) -> std::optional<QPoint> {
                              CanvasWidget* c = currentCanvas();
                              if (!c) return std::nullopt;
                              const QPointF d = c->toDoc(QPointF(c->mapFromGlobal(global)));
                              return QPoint(static_cast<int>(std::floor(d.x())), static_cast<int>(std::floor(d.y())));
                          },
                          [this] { return tools_.wand.sampleSize; }});
    connect(propertiesPanel_, &PropertiesPanel::canvasSizeRequested, this, [this](const QRect& r) {
        // Sans avertissement, même si l'image est rognée (règle de PhotoCraft pour ce panneau)
        if (Session* s = idleSession()) s->crop(r, true, tr("Taille de la zone de travail"), toRgba8(tools_.background));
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
    connect(brushSettingsPanel_, &BrushSettingsPanel::changed, this, [this] {
        optionsBar_->refresh();
        if (brushesPanel_) brushesPanel_->refresh();
        if (CanvasWidget* c = currentCanvas()) c->toolChanged(); // curseur à la nouvelle forme
    });
    connect(optionsBar_, &OptionsBar::brushPresetChosen, this, [this](int index) {
        const img::BrushPreset* preset = BrushLibrary::instance().at(index);
        if (!preset) return;
        img::BrushSettings& b = tools_.activeBrush();
        b = img::pickPreset(*preset, b);
        optionsBar_->refresh();
        brushChanged();
    });
    connect(optionsBar_, &OptionsBar::symmetryRequested, this, [this](int mode) { chooseSymmetry(mode); });
    connect(optionsBar_, &OptionsBar::brushSettingsToggled, this, [this] { panelIcons_->toggle(QStringLiteral("brushSettings")); });
    connect(optionsBar_, &OptionsBar::toolPresetChosen, this, &MainWindow::chooseToolPreset);
    connect(optionsBar_, &OptionsBar::toolPresetCreateRequested, this, &MainWindow::createToolPreset);
    connect(optionsBar_, &OptionsBar::cloneSourceToggled, this, [this] {
        ads::CDockWidget* d = docks_[QStringLiteral("cloneSource")];
        d->toggleView(d->isClosed());
    });
    connect(brushSettingsPanel_, &BrushSettingsPanel::brushesRequested, this, [this] { panelIcons_->open(QStringLiteral("brushes")); });
    brushesPanel_ = new BrushesPanel(&tools_);
    connect(brushesPanel_, &BrushesPanel::changed, this, [this] {
        optionsBar_->refresh();
        brushSettingsPanel_->refresh();
        if (CanvasWidget* c = currentCanvas()) c->toolChanged();
    });
    connect(brushesPanel_, &BrushesPanel::brushSettingsRequested, this, [this] { panelIcons_->open(QStringLiteral("brushSettings")); });
    panelIcons_->addGroup({{QStringLiteral("brushes"), tr("Formes"), QStringLiteral("brush"), brushesPanel_},
                           {QStringLiteral("brushSettings"), tr("Paramètres de forme"), QStringLiteral("sliders-horizontal"), brushSettingsPanel_}});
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
    connect(gradientsPanel_, &GradientPicker::chosen, this, [this](const img::GradientPreset& preset) {
        tools_.gradient.preset = preset;
        optionsBar_->refresh();
    });
    dm_->addDockWidgetTabToArea(dock("gradients", tr("Dégradés"), gradientsPanel_), top);
    // Panneau Motifs : un clic choisit le motif des outils et de la boîte Remplir
    auto* patterns = new PatternPicker;
    patterns->setObjectName(QStringLiteral("patternsPanel"));
    connect(patterns, &PatternPicker::chosen, this, [this](const img::Pattern& pattern) {
        tools_.pattern = pattern;
        optionsBar_->refresh();
    });
    dm_->addDockWidgetTabToArea(dock("patterns", tr("Motifs"), patterns), top);
    ads::CDockAreaWidget* middle = dm_->addDockWidget(ads::BottomDockWidgetArea, dock("properties", tr("Propriétés"), propertiesPanel_), top);
    dm_->addDockWidgetTabToArea(dock("adjustments", tr("Réglages"), adjustmentsPanel()), middle);
    ads::CDockAreaWidget* bottom = dm_->addDockWidget(ads::BottomDockWidgetArea, dock("layers", tr("Calques"), layersPanel_), middle);
    channelsPanel_ = new ChannelsPanel;
    channelsPanel_->setObjectName(QStringLiteral("channelsPanel"));
    connect(channelsPanel_, &ChannelsPanel::maskOptionsRequested, this, &MainWindow::maskDisplayOptions);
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
    connect(channelsPanel_, &ChannelsPanel::optionsRequested, this, [this](int k) {
        Session* s = idleSession();
        if (!s || k < 0 || k >= static_cast<int>(s->doc().channels.size())) return;
        if (const auto o = askChannelOptions(this, s->doc().channels[static_cast<size_t>(k)])) s->setChannelOptions(k, *o, tr("Options de couche"));
    });
    dm_->addDockWidgetTabToArea(dock("channels", tr("Couches"), channelsPanel_), bottom);
    // Ctrl+2 : RVB ; Ctrl+3 à Ctrl+5 : Rouge, Vert, Bleu ; Ctrl+6 à Ctrl+9 : les couches alpha (Photoshop)
    for (int n = 2; n <= 9; ++n) {
        auto* sc = new QShortcut(QKeySequence(QStringLiteral("Ctrl+%1").arg(n)), this);
        connect(sc, &QShortcut::activated, this, [this, n] {
            Session* s = idleSession();
            if (!s) return;
            const int c = n == 2 ? -1 : n - 3;
            if (c >= 3 + static_cast<int>(s->doc().channels.size())) return;
            s->selectChannel(c, false);
        });
    }
    pathsPanel_ = new PathsPanel;
    connect(pathsPanel_, &PathsPanel::actionRequested, this, &MainWindow::pathAction);
    dm_->addDockWidgetTabToArea(dock("paths", tr("Tracés"), pathsPanel_), bottom);
    for (const char* front : {"color", "properties", "layers"}) docks_[QLatin1String(front)]->setAsCurrentTab();
    // Les panneaux de la colonne d'icônes ont aussi leur panneau ADS, fermé tant qu'ils restent dans la colonne.
    // Tiré hors de la colonne (icône ou onglet du volet), le panneau devient un panneau ordinaire qu'on ancre où
    // l'on veut, comme dans Photoshop ; fermé, il revient à sa place dans la colonne.
    for (const QString& id : panelIcons_->allPanels()) {
        auto* d = new ads::CDockWidget(dm_, panelIcons_->title(id));
        d->setObjectName(id);
        d->setMinimumSizeHintMode(ads::CDockWidget::MinimumSizeHintFromContentMinimumSize);
        // Même taille minimale que les autres panneaux : ancré, il ne peut pas être écrasé à zéro
        if (QWidget* content = panelIcons_->content(id))
            content->setMinimumSize(std::max(content->minimumWidth(), 250), std::max(content->minimumHeight(), 100));
        setIconDockContent(d, nullptr);
        docks_.insert(id, d);
        dm_->addDockWidgetFloating(d);
        d->toggleView(false);
        connect(d, &ads::CDockWidget::viewToggled, this, [this, id] { syncIconPanel(id); });
    }
    connect(panelIcons_, &PanelIcons::dragOut, this, &MainWindow::dragIconPanel);
    // Annotations : panneau flottant, fermé par défaut, comme dans Photoshop
    notesPanel_ = new NotesPanel;
    connect(notesPanel_, &NotesPanel::deleteRequested, this, &MainWindow::askDeleteNote);
    // Styles : panneau flottant, fermé par défaut (absent de « Les indispensables ») ; un clic applique le style
    stylesPanel_ = new StylePicker;
    stylesPanel_->setObjectName(QStringLiteral("stylesPanel"));
    connect(stylesPanel_, &StylePicker::chosen, this, [this](const img::StylePreset& preset, bool add) {
        if (Session* s = idleSession()) s->applyStylePreset(preset, add);
    });
    connect(stylesPanel_, &StylePicker::clearRequested, this, [this] { command(QStringLiteral("layer.layerStyle.clear"))->trigger(); });
    connect(stylesPanel_, &StylePicker::newRequested, this, &MainWindow::newStylePreset);
    ads::CDockWidget* stylesDock = dock("styles", tr("Styles"), stylesPanel_);
    dm_->addDockWidgetFloating(stylesDock);
    stylesDock->toggleView(false);
    // Caractère : panneau flottant, fermé par défaut, comme dans « Les indispensables » de Photoshop
    characterPanel_ = new CharacterPanel(&tools_);
    paragraphPanel_ = new ParagraphPanel(&tools_);
    // Au texte en cours de saisie, sinon au calque de texte actif (quel que soit l'outil, comme Photoshop)
    const auto applyText = [this](bool paragraph) {
        CanvasWidget* c = currentCanvas();
        if (c && c->isEditingText()) c->applyTextOptions();
        else if (Session* s = idleSession(); s && s->doc().activeLayer() && s->doc().activeLayer()->text)
            s->changeActiveText(
                [this, paragraph](const img::TextContent& t) {
                    img::TextContent r = t;
                    if (paragraph) r.takeParagraph(tools_.text);
                    else r.takeCharacter(tools_.text);
                    return r;
                },
                tr("Modifier le calque de texte"));
        if (ToolState::typeTool(tools_.tool)) optionsBar_->refresh();
    };
    connect(characterPanel_, &CharacterPanel::changed, this, [applyText] { applyText(false); });
    connect(paragraphPanel_, &ParagraphPanel::changed, this, [applyText] { applyText(true); });
    // Caractère et Paragraphe : un groupe flottant, fermé par défaut, comme dans Photoshop
    ads::CDockWidget* characterDock = dock("character", tr("Caractère"), characterPanel_);
    ads::CDockWidget* paragraphDock = dock("paragraph", tr("Paragraphe"), paragraphPanel_);
    ads::CFloatingDockContainer* textFloat = dm_->addDockWidgetFloating(characterDock);
    dm_->addDockWidgetTabToArea(paragraphDock, characterDock->dockAreaWidget());
    characterDock->setAsCurrentTab();
    (void)textFloat;
    characterDock->toggleView(false);
    paragraphDock->toggleView(false);
    // Glyphes : panneau flottant, fermé par défaut
    glyphsPanel_ = new GlyphsPanel;
    connect(glyphsPanel_, &GlyphsPanel::glyphChosen, this, [this](const QString& ch) {
        // Dans le texte en cours de saisie (à la place de la sélection), sinon à la fin du calque de texte actif
        if (CanvasWidget* c = currentCanvas(); c && c->isEditingText()) c->pasteText(ch);
        else if (Session* s = idleSession(); s && s->doc().activeLayer() && s->doc().activeLayer()->text)
            s->changeActiveText(
                [&ch](img::TextContent t) {
                    t.text += ch.toStdString();
                    return t;
                },
                tr("Insérer un glyphe"));
        else {
            statusBar()->showMessage(tr("Sélectionnez un calque de texte ou cliquez dans un texte pour insérer des glyphes."), 6000);
            return;
        }
        glyphsPanel_->addRecent(ch);
    });
    // Journal des mesures : panneau flottant, fermé par défaut ; il s'ouvre au premier enregistrement
    {
        QSettings settings;
        const QStringList keys = settings.value(QStringLiteral("analysis/dataPoints")).toStringList();
        if (settings.contains(QStringLiteral("analysis/dataPoints")))
            for (int k = 0; k < img::kDataPointCount; ++k)
                measureLog_.dataPoints[static_cast<size_t>(k)] = keys.contains(QLatin1String(img::dataPointKey(static_cast<img::DataPoint>(k))));
    }
    measureLogPanel_ = new MeasurementLogPanel(&measureLog_);
    connect(measureLogPanel_, &MeasurementLogPanel::recordRequested, this, [this] { command(QStringLiteral("image.analysis.recordMeasurements"))->trigger(); });
    connect(measureLogPanel_, &MeasurementLogPanel::deleteRequested, this, [this](const std::vector<uint64_t>& ids) {
        measureLog_.remove(ids);
        measureLogPanel_->refresh();
    });
    connect(measureLogPanel_, &MeasurementLogPanel::exportRequested, this, [this](const std::vector<uint64_t>& ids) {
        const QString path = QFileDialog::getSaveFileName(this, tr("Exporter les mesures"), tr("Mesures.csv"), tr("Texte séparé par des virgules (*.csv)"));
        if (!path.isEmpty()) exportMeasurements(path, ids);
    });
    ads::CDockWidget* logDock = dock("measurementLog", tr("Journal des mesures"), measureLogPanel_);
    dm_->addDockWidgetFloating(logDock);
    logDock->toggleView(false);
    ads::CDockWidget* glyphsDock = dock("glyphs", tr("Glyphes"), glyphsPanel_);
    dm_->addDockWidgetFloating(glyphsDock);
    glyphsDock->toggleView(false);
    // Styles de caractères et de paragraphes : fermés dans « Les indispensables »
    characterStylesPanel_ = new TextStylesPanel(&tools_, false);
    paragraphStylesPanel_ = new TextStylesPanel(&tools_, true);
    for (TextStylesPanel* p : {characterStylesPanel_, paragraphStylesPanel_})
        connect(p, &TextStylesPanel::toolTextChanged, this, [this] { syncTextOptions(); });
    ads::CDockWidget* charStylesDock = dock("characterStyles", tr("Styles de caractères"), characterStylesPanel_);
    dm_->addDockWidgetFloating(charStylesDock);
    charStylesDock->toggleView(false);
    ads::CDockWidget* paraStylesDock = dock("paragraphStyles", tr("Styles de paragraphes"), paragraphStylesPanel_);
    dm_->addDockWidgetFloating(paraStylesDock);
    paraStylesDock->toggleView(false);
    ads::CDockWidget* notes = dock("notes", tr("Annotations"), notesPanel_);
    dm_->addDockWidgetFloating(notes);
    notes->toggleView(false);
    // Formes : panneau flottant, fermé par défaut ; un clic choisit la forme de l'outil Forme personnalisée
    auto* shapes = new ShapePicker;
    shapes->setObjectName(QStringLiteral("shapesPanel"));
    connect(shapes, &ShapePicker::chosen, this, [this](const img::ShapePreset& shape) {
        tools_.shape.custom = shape;
        setTool(Tool::CustomShape);
        optionsBar_->refresh();
    });
    ads::CDockWidget* shapesDock = dock("shapes", tr("Formes"), shapes);
    dm_->addDockWidgetFloating(shapesDock);
    shapesDock->toggleView(false);
    // Source de duplication : panneau flottant, fermé par défaut
    cloneSourcePanel_ = new CloneSourcePanel(&tools_);
    connect(cloneSourcePanel_, &CloneSourcePanel::changed, this, [this] {
        if (CanvasWidget* c = currentCanvas()) c->update();
    });
    ads::CDockWidget* cloneDock = dock("cloneSource", tr("Source de duplication"), cloneSourcePanel_);
    dm_->addDockWidgetFloating(cloneDock);
    cloneDock->toggleView(false);
    // Outils prédéfinis : panneau flottant, fermé par défaut
    toolPresetsPanel_ = new ToolPresetList(&tools_, false);
    toolPresetsPanel_->setObjectName(QStringLiteral("toolPresetsPanel"));
    connect(toolPresetsPanel_, &ToolPresetList::chosen, this, &MainWindow::chooseToolPreset);
    connect(toolPresetsPanel_, &ToolPresetList::createRequested, this, &MainWindow::createToolPreset);
    ads::CDockWidget* presetsDock = dock("toolPresets", tr("Outils prédéfinis"), toolPresetsPanel_);
    dm_->addDockWidgetFloating(presetsDock);
    presetsDock->toggleView(false);
    // Touches de modification : panneau flottant, fermé par défaut
    ads::CDockWidget* keysDock = dock("modifierKeys", tr("Touches de modification"), new ModifierKeysPanel);
    dm_->addDockWidgetFloating(keysDock);
    keysDock->toggleView(false);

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
        // Image › Réglages
        {QStringLiteral("edit.fade"), {[this] { fadeDialog(); }}},
        {QStringLiteral("image.autoTone"), {[this] { if (Session* s = idleSession()) s->autoAdjust(img::AutoLevels::Tone); }}},
        {QStringLiteral("image.autoContrast"), {[this] { if (Session* s = idleSession()) s->autoAdjust(img::AutoLevels::Contrast); }}},
        {QStringLiteral("image.autoColor"), {[this] { if (Session* s = idleSession()) s->autoAdjust(img::AutoLevels::Color); }}},
        {QStringLiteral("image.adjustments.invert"), {[this] { adjustNow(img::Adjustment::Kind::Invert, tr("Négatif")); }}},
        {QStringLiteral("image.adjustments.desaturate"), {[this] { adjustNow(img::Adjustment::Kind::Desaturate, tr("Désaturation")); }}},
        {QStringLiteral("image.adjustments.equalize"), {[this] {
             Session* s = idleSession();
             if (!s || !s->canAdjust()) return;
             if (!s->doc().hasSelection()) {
                 s->equalize(true);
             } else if (const auto whole = askEqualize(this)) {
                 s->equalize(*whole);
             }
         }}},
        {QStringLiteral("image.adjustments.brightnessContrast"), {[this] { adjustDialog(runBrightnessContrast); }}},
        {QStringLiteral("image.adjustments.posterize"), {[this] { adjustDialog(runPosterize); }}},
        {QStringLiteral("image.adjustments.threshold"), {[this] { adjustDialog(runThreshold); }}},
        {QStringLiteral("image.adjustments.exposure"), {[this] { adjustDialog(runExposure); }}},
        {QStringLiteral("image.adjustments.hueSaturation"), {[this] { adjustDialog(runHueSaturation); }}},
        {QStringLiteral("image.adjustments.levels"), {[this] { adjustDialog(runLevels); }}},
        {QStringLiteral("image.adjustments.curves"), {[this] { adjustDialog(runCurves); }}},
        {QStringLiteral("image.adjustments.vibrance"), {[this] { adjustDialog(runVibrance); }}},
        {QStringLiteral("image.adjustments.colorBalance"), {[this] { adjustDialog(runColorBalance); }}},
        {QStringLiteral("image.adjustments.blackWhite"), {[this] { adjustDialog(runBlackWhite); }}},
        {QStringLiteral("image.adjustments.photoFilter"), {[this] { adjustDialog(runPhotoFilter); }}},
        {QStringLiteral("image.adjustments.channelMixer"), {[this] { adjustDialog(runChannelMixer); }}},
        {QStringLiteral("image.adjustments.selectiveColor"), {[this] { adjustDialog(runSelectiveColor); }}},
        {QStringLiteral("image.adjustments.shadowsHighlights"), {[this] { adjustDialog(runShadowsHighlights); }}},
        // Filtres (règles de PhotoCraft : Flou = flou gaussien 0,6 ; Renforcement, Plus net, Contours plus nets =
        // accentuations fixes ; Flou intérieur = flou de surface 2 / 12)
        {QStringLiteral("filter.lastFilter"), {[this] { repeatFilter(); }}},
        // Modules externes (« Panneau Modules externes » et « Parcourir les modules externes… » servent aux modules
        // UXP et à la boutique d'Adobe : grisés)
        {QStringLiteral("plugins.manage"), {[this] { managePluginsDialog(); }, false}},
        {QStringLiteral("filter.blur.average"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             // La moyenne pondérée par la sélection, posée sur la sélection
             const img::Mask sel = s->doc().selection();
             quickFilter(tr("Moyenne"), [sel](img::FloatImage& px, int w, int h, int x0, int y0) {
                 if (sel.empty()) return img::averageColor(px, w, h, nullptr);
                 std::vector<uint8_t> weights(static_cast<size_t>(w) * h);
                 for (int y = 0; y < h; ++y) sel.readRow(y0 + y, x0, w, &weights[static_cast<size_t>(y) * w]);
                 img::averageColor(px, w, h, &weights);
             });
         }}},
        {QStringLiteral("filter.blur.blur"), {[this] { quickFilter(tr("Flou"), [](img::FloatImage& px, int w, int h, int, int) { img::gaussianBlur(px, w, h, 0.6f); }); }}},
        {QStringLiteral("filter.blur.blurMore"), {[this] { quickFilter(tr("Plus flou"), [](img::FloatImage& px, int w, int h, int, int) { img::blurMore(px, w, h); }); }}},
        {QStringLiteral("filter.blur.boxBlur"), {[this] { filterDialog(runBoxBlur); }}},
        {QStringLiteral("filter.blur.gaussianBlur"), {[this] { filterDialog(runGaussianBlur); }}},
        {QStringLiteral("filter.blur.surfaceBlur"), {[this] { filterDialog(runSurfaceBlur); }}},
        {QStringLiteral("filter.noise.addNoise"), {[this] { filterDialog(runAddNoise); }}},
        {QStringLiteral("filter.noise.despeckle"), {[this] { quickFilter(tr("Flou intérieur"), [](img::FloatImage& px, int w, int h, int, int) { img::surfaceBlur(px, w, h, 2, 12); }); }}},
        {QStringLiteral("filter.noise.dustAndScratches"), {[this] { filterDialog(runDustAndScratches); }}},
        {QStringLiteral("filter.noise.median"), {[this] { filterDialog(runMedian); }}},
        {QStringLiteral("filter.sharpen.sharpen"), {[this] { quickFilter(tr("Renforcement"), [](img::FloatImage& px, int w, int h, int, int) { img::unsharpMask(px, w, h, 60, 0.5f, 0); }); }}},
        {QStringLiteral("filter.sharpen.sharpenMore"), {[this] { quickFilter(tr("Plus net"), [](img::FloatImage& px, int w, int h, int, int) { img::unsharpMask(px, w, h, 150, 0.6f, 0); }); }}},
        {QStringLiteral("filter.sharpen.sharpenEdges"), {[this] { quickFilter(tr("Contours plus nets"), [](img::FloatImage& px, int w, int h, int, int) { img::unsharpMask(px, w, h, 100, 0.8f, 6); }); }}},
        {QStringLiteral("filter.sharpen.unsharpMask"), {[this] { filterDialog(runUnsharpMask); }}},
        {QStringLiteral("filter.other.highPass"), {[this] { filterDialog(runHighPass); }}},
        {QStringLiteral("filter.other.minimum"), {[this] { filterDialog(runMinimum); }}},
        {QStringLiteral("filter.other.maximum"), {[this] { filterDialog(runMaximum); }}},
        {QStringLiteral("filter.other.offset"), {[this] {
             Session* s = idleSession();
             if (!s || !s->canAdjust()) return;
             if (auto done = runOffset(this, s, tools_.background)) {
                 lastFilter_ = std::move(done);
                 updateActions();
             }
         }}},
        {QStringLiteral("filter.pixelate.mosaic"), {[this] { filterDialog(runMosaic); }}},
        {QStringLiteral("filter.blur.motionBlur"), {[this] { filterDialog(runMotionBlur); }}},
        {QStringLiteral("filter.blur.radialBlur"), {[this] { filterDialog(runRadialBlur); }}},
        {QStringLiteral("filter.distort.twirl"), {[this] { filterDialog(runTwirl); }}},
        {QStringLiteral("filter.distort.pinch"), {[this] { filterDialog(runPinch); }}},
        {QStringLiteral("filter.distort.spherize"), {[this] { filterDialog(runSpherize); }}},
        {QStringLiteral("filter.distort.ripple"), {[this] { filterDialog(runRipple); }}},
        {QStringLiteral("filter.distort.wave"), {[this] { filterDialog(runWave); }}},
        {QStringLiteral("filter.distort.polarCoordinates"), {[this] { filterDialog(runPolarCoordinates); }}},
        {QStringLiteral("filter.stylize.diffuse"), {[this] { filterDialog(runDiffuse); }}},
        {QStringLiteral("filter.stylize.traceContour"), {[this] { filterDialog(runTraceContour); }}},
        {QStringLiteral("filter.stylize.wind"), {[this] { filterDialog(runWind); }}},
        {QStringLiteral("filter.stylize.oilPaint"), {[this] { filterDialog(runOilPaint); }}},
        {QStringLiteral("filter.stylize.extrude"), {[this] { filterDialog(runExtrude); }}},
        {QStringLiteral("filter.noise.reduceNoise"), {[this] { filterDialog(runReduceNoise); }}},
        {QStringLiteral("filter.render.lensFlare"), {[this] { filterDialog(runLensFlare); }}},
        // Rendu › Flamme, Cadre photo, Arbre : sur le calque de pixels actif, sinon sur un nouveau calque
        {QStringLiteral("filter.render.flame"), {[this] { renderArt(runFlame); }}},
        {QStringLiteral("filter.liquify"), {[this] { filterDialog(runLiquify); }}},
        {QStringLiteral("filter.lensCorrection"), {[this] { filterDialog(runLensCorrection); }}},
        {QStringLiteral("filter.render.pictureFrame"), {[this] { renderArt(runPictureFrame); }}},
        {QStringLiteral("filter.render.tree"), {[this] { renderArt(runTree); }}},
        {QStringLiteral("filter.blur.shapeBlur"), {[this] { filterDialog(runShapeBlur); }}},
        {QStringLiteral("filter.render.lightingEffects"), {[this] { filterDialog(runLightingEffects); }}},
        {QStringLiteral("filter.blur.lensBlur"), {[this] { filterDialog(runLensBlur); }}},
        // Edition › Purger : comme Photoshop, une confirmation (l'opération ne s'annule pas)
        // Calque › Combiner les formes
        {QStringLiteral("layer.combineShapes.unite"), {[this] { combineShapes(int(img::PathOp::Combine)); }}},
        {QStringLiteral("layer.combineShapes.subtractFrontShape"), {[this] { combineShapes(int(img::PathOp::Subtract)); }}},
        {QStringLiteral("layer.combineShapes.intersectShapeAreas"), {[this] { combineShapes(int(img::PathOp::Intersect)); }}},
        {QStringLiteral("layer.combineShapes.excludeOverlappingShapes"), {[this] { combineShapes(int(img::PathOp::Exclude)); }}},
        {QStringLiteral("layer.combineShapes.mergeShapeComponents"), {[this] { combineShapes(-1); }}},
        {QStringLiteral("edit.purge.undo"), {[this] { purge(0); }}},
        {QStringLiteral("edit.purge.clipboard"), {[this] { purge(1); }}},
        {QStringLiteral("edit.purge.histories"), {[this] { purge(2); }}},
        {QStringLiteral("edit.purge.all"), {[this] { purge(3); }}},
        {QStringLiteral("edit.purge.videoCache"), {[this] { purge(4); }}}, // pas de vidéo : rien à libérer (PhotoCraft)
        {QStringLiteral("filter.distort.displace"), {[this] {
             if (!idleSession() || !idleSession()->canAdjust()) return;
             const QString path = QFileDialog::getOpenFileName(this, tr("Choisir une carte de déplacement"), QString(),
                                                               tr("Images (*.png *.jpg *.jpeg *.bmp *.tif *.tiff *.webp *.psd)"));
             if (!path.isEmpty()) displaceWith(path);
         }}},
        {QStringLiteral("filter.blurGallery.fieldBlur"), {[this] { filterDialog([](QWidget* p, Session* s) { return runBlurGallery(p, s, 0); }); }}},
        {QStringLiteral("filter.blurGallery.irisBlur"), {[this] { filterDialog([](QWidget* p, Session* s) { return runBlurGallery(p, s, 1); }); }}},
        {QStringLiteral("filter.blurGallery.tiltShift"), {[this] { filterDialog([](QWidget* p, Session* s) { return runBlurGallery(p, s, 2); }); }}},
        {QStringLiteral("filter.blurGallery.pathBlur"), {[this] { filterDialog([](QWidget* p, Session* s) { return runBlurGallery(p, s, 3); }); }}},
        {QStringLiteral("filter.blurGallery.spinBlur"), {[this] { filterDialog([](QWidget* p, Session* s) { return runBlurGallery(p, s, 4); }); }}},
        {QStringLiteral("filter.pixelate.facet"), {[this] { quickFilter(tr("Facettes"), [](img::FloatImage& px, int w, int h, int, int) { img::facet(px, w, h); }); }}},
        {QStringLiteral("filter.pixelate.fragment"), {[this] { quickFilter(tr("Fragmentation"), [](img::FloatImage& px, int w, int h, int, int) { img::fragment(px, w, h); }); }}},
        {QStringLiteral("filter.render.clouds"), {[this] { renderClouds(false); }}},
        {QStringLiteral("filter.video.deInterlace"), {[this] { filterDialog(runDeinterlace); }}},
        {QStringLiteral("filter.video.ntscColors"), {[this] { quickFilter(tr("Couleurs NTSC"), [](img::FloatImage& px, int w, int h, int, int) { img::ntscColors(px, w, h); }); }}},
        {QStringLiteral("filter.other.custom"), {[this] { filterDialog(runCustom); }}},
        {QStringLiteral("filter.other.hsbHsl"), {[this] { filterDialog(runHsbHsl); }}},
        {QStringLiteral("filter.pixelate.crystallize"), {[this] { filterDialog(runCrystallize); }}},
        {QStringLiteral("filter.pixelate.pointillize"), {[this] {
             Session* s = idleSession();
             if (!s || !s->canAdjust()) return;
             if (auto done = runPointillize(this, s, tools_.background)) {
                 lastFilter_ = std::move(done);
                 updateActions();
             }
         }}},
        {QStringLiteral("filter.pixelate.mezzotint"), {[this] { filterDialog(runMezzotint); }}},
        {QStringLiteral("filter.pixelate.colorHalftone"), {[this] { filterDialog(runColorHalftone); }}},
        {QStringLiteral("filter.distort.shear"), {[this] { filterDialog(runShear); }}},
        {QStringLiteral("filter.distort.zigZag"), {[this] { filterDialog(runZigZag); }}},
        {QStringLiteral("filter.blur.smartBlur"), {[this] { filterDialog(runSmartBlur); }}},
        {QStringLiteral("filter.sharpen.smartSharpen"), {[this] { filterDialog(runSmartSharpen); }}},
        {QStringLiteral("filter.stylize.tiles"), {[this] {
             Session* s = idleSession();
             if (!s || !s->canAdjust()) return;
             if (auto done = runTiles(this, s, tools_.foreground, tools_.background)) {
                 lastFilter_ = std::move(done);
                 updateActions();
             }
         }}},
        {QStringLiteral("filter.render.fibers"), {[this] {
             Session* s = idleSession();
             if (!s || !s->canAdjust()) return;
             if (auto done = runFibers(this, s, tools_.foreground, tools_.background)) {
                 lastFilter_ = std::move(done);
                 updateActions();
             }
         }}},
        {QStringLiteral("filter.render.differenceClouds"), {[this] { renderClouds(true); }}},
        {QStringLiteral("filter.filterGallery"), {[this] {
             Session* s = idleSession();
             if (!s || !s->canAdjust()) return;
             if (auto done = runFilterGallery(this, s, tools_.foreground, tools_.background)) {
                 lastFilter_ = std::move(done);
                 updateActions();
             }
         }}},
        {QStringLiteral("filter.stylize.emboss"), {[this] { filterDialog(runEmboss); }}},
        {QStringLiteral("filter.stylize.findEdges"), {[this] { quickFilter(tr("Tracé des contours"), [](img::FloatImage& px, int w, int h, int, int) { img::findEdges(px, w, h); }); }}},
        {QStringLiteral("filter.stylize.solarize"), {[this] { quickFilter(tr("Solarisation"), [](img::FloatImage& px, int w, int h, int, int) { img::solarize(px, w, h); }); }}},
        {QStringLiteral("image.adjustments.colorLookup"), {[this] { adjustDialog(runColorLookup); }}},
        {QStringLiteral("image.adjustments.hdrToning"), {[this] {
             // Sur toute l'image : grisé avec une sélection (comme Photoshop)
             Session* s = idleSession();
             if (s && !s->doc().hasSelection()) runHdrToning(this, s);
         }}},
        {QStringLiteral("image.adjustments.replaceColor"), {[this] {
             Session* s = idleSession();
             if (s && s->canAdjust()) runReplaceColor(this, s, tools_.foreground);
         }}},
        {QStringLiteral("image.adjustments.matchColor"), {[this] {
             Session* s = idleSession();
             if (!s || !s->canAdjust()) return;
             // Les autres documents ouverts peuvent servir de source (le document cible aussi, comme dans Photoshop)
             std::vector<std::pair<QString, Session*>> docs;
             for (int i = 0; i < tabs_->count(); ++i)
                 if (auto* c = canvasAt(i)) docs.emplace_back(c->session()->title(), c->session());
             runMatchColor(this, s, docs);
         }}},
        {QStringLiteral("image.adjustments.gradientMap"), {[this] {
             Session* s = idleSession();
             if (s && s->canAdjust()) runGradientMap(this, s, tools_.foreground, tools_.background);
         }}},
        {QStringLiteral("layer.createClippingMask"), {[this] { if (Session* s = idleSession()) s->toggleClipping(); }}},
        {QStringLiteral("layer.rasterize.fillContent"), {[this] {
             // Calque de forme : seul le fond devient des pixels, la forme reste en masque vectoriel
             if (Session* s = idleSession()) {
                 if (s->doc().activeLayer() && s->doc().activeLayer()->vmask) s->rasterizePart(Session::RasterizePart::Fill);
                 else s->rasterize(false);
             }
         }}},
        {QStringLiteral("layer.rasterize.layer"), {[this] { if (Session* s = idleSession()) s->rasterize(false); }}},
        {QStringLiteral("layer.rasterize.shape"), {[this] { if (Session* s = idleSession()) s->rasterizePart(Session::RasterizePart::Shape); }}},
        {QStringLiteral("layer.rasterize.type"), {[this] { if (Session* s = idleSession()) s->rasterizePart(Session::RasterizePart::Text); }}},
        {QStringLiteral("type.rasterizeTypeLayer"), {[this] { if (Session* s = idleSession()) s->rasterizePart(Session::RasterizePart::Text); }}},
        {QStringLiteral("type.antiAlias.none"), {[this] { setTextAntialias(img::TextContent::AntiAlias::None); }}},
        {QStringLiteral("type.antiAlias.sharp"), {[this] { setTextAntialias(img::TextContent::AntiAlias::Sharp); }}},
        {QStringLiteral("type.antiAlias.crisp"), {[this] { setTextAntialias(img::TextContent::AntiAlias::Crisp); }}},
        {QStringLiteral("type.antiAlias.strong"), {[this] { setTextAntialias(img::TextContent::AntiAlias::Strong); }}},
        {QStringLiteral("type.antiAlias.smooth"), {[this] { setTextAntialias(img::TextContent::AntiAlias::Smooth); }}},
        {QStringLiteral("type.antiAlias.windowsLcd"), {[this] { setTextAntialias(img::TextContent::AntiAlias::WindowsLcd); }}},
        {QStringLiteral("type.antiAlias.windows"), {[this] { setTextAntialias(img::TextContent::AntiAlias::Windows); }}},
        {QStringLiteral("type.orientation.horizontal"), {[this] { setTextVertical(false); }}},
        {QStringLiteral("type.orientation.vertical"), {[this] { setTextVertical(true); }}},
        {QStringLiteral("type.createWorkPath"), {[this] {
             Session* s = idleSession();
             const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
             if (l && l->text) s->workPathFromPath(textOutline(*l->text), tr("Créer un tracé de travail"));
         }}},
        {QStringLiteral("select.subject"), {[this] { selectSubject(true); }}},
        {QStringLiteral("layer.align.topEdges"), {[this] { alignLayers(0); }}},
        {QStringLiteral("layer.align.verticalCenters"), {[this] { alignLayers(1); }}},
        {QStringLiteral("layer.align.bottomEdges"), {[this] { alignLayers(2); }}},
        {QStringLiteral("layer.align.leftEdges"), {[this] { alignLayers(3); }}},
        {QStringLiteral("layer.align.horizontalCenters"), {[this] { alignLayers(4); }}},
        {QStringLiteral("layer.align.rightEdges"), {[this] { alignLayers(5); }}},
        {QStringLiteral("layer.distribute.topEdges"), {[this] { distributeLayers(0); }}},
        {QStringLiteral("layer.distribute.verticalCenters"), {[this] { distributeLayers(1); }}},
        {QStringLiteral("layer.distribute.bottomEdges"), {[this] { distributeLayers(2); }}},
        {QStringLiteral("layer.distribute.leftEdges"), {[this] { distributeLayers(3); }}},
        {QStringLiteral("layer.distribute.horizontalCenters"), {[this] { distributeLayers(4); }}},
        {QStringLiteral("layer.distribute.rightEdges"), {[this] { distributeLayers(5); }}},
        {QStringLiteral("layer.distribute.horizontally"), {[this] { distributeLayers(6); }}},
        {QStringLiteral("layer.distribute.vertically"), {[this] { distributeLayers(7); }}},

        {QStringLiteral("view.snapTo.all"), {[this] { setSnapTargets(true); }}},
        {QStringLiteral("view.snapTo.none"), {[this] { setSnapTargets(false); }}},
        {QStringLiteral("view.show.all"), {[this] {
             // Afficher › Tout : tous les extras affichés
             for (const char* id : {"view.show.grid", "view.show.guides", "view.show.canvasGuides", "view.show.artboardGuides", "view.show.count",
                                    "view.show.slices",
                                    "view.show.notes", "view.show.targetPath", "view.show.artboardNames"})
                 commands_[QLatin1String(id)]->setChecked(true);
         }}},
        {QStringLiteral("view.show.showExtrasOptions"), {[this] {
             // Les extras que montre Affichage › Extras (liste de PhotoCraft) ; ceux pas encore faits restent grisés
             static const std::pair<const char*, const char*> items[] = {
                 {"view.show.layerEdges", QT_TR_NOOP("Contours du calque")},
                 {"view.show.selectionEdges", QT_TR_NOOP("Contours de la sélection")},
                 {"view.show.targetPath", QT_TR_NOOP("Tracé cible")},
                 {"view.show.notes", QT_TR_NOOP("Annotations")},
                 {"view.show.pixelGrid", QT_TR_NOOP("Grille de pixels")},
                 {"view.show.slices", QT_TR_NOOP("Tranches")},
                 {"view.show.count", QT_TR_NOOP("Comptage")},
                 {"view.show.smartGuides", QT_TR_NOOP("Repères commentés")},
                 {"view.show.brushPreview", QT_TR_NOOP("Aperçu de la forme")},
                 {"view.show.mesh", QT_TR_NOOP("Filet")},
                 {"view.show.editPins", QT_TR_NOOP("Modifier les épingles")},
                 {"view.show.canvasGuides", QT_TR_NOOP("Repères de la zone de travail")},
                 {"view.show.artboardGuides", QT_TR_NOOP("Repères de plan de travail")},
             };
             QDialog dlg(this);
             dlg.setObjectName(QStringLiteral("extrasOptionsDialog"));
             dlg.setWindowTitle(tr("Options d'affichage des extras"));
             auto* layout = new QVBoxLayout(&dlg);
             std::vector<std::pair<QAction*, QCheckBox*>> boxes;
             for (const auto& [id, label] : items) {
                 QAction* a = commands_.value(QLatin1String(id));
                 auto* box = new QCheckBox(tr(label));
                 box->setObjectName(QStringLiteral("extras_") + QLatin1String(id).mid(10));
                 box->setEnabled(a && a->isEnabled() && a->isCheckable());
                 box->setChecked(a && a->isChecked());
                 layout->addWidget(box);
                 boxes.emplace_back(a, box);
             }
             auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
             connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
             connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
             layout->addWidget(buttons);
             if (dlg.exec() != QDialog::Accepted) return;
             for (const auto& [a, box] : boxes)
                 if (a && box->isEnabled() && a->isChecked() != box->isChecked()) a->setChecked(box->isChecked());
             updateActions();
         }}},
        {QStringLiteral("view.newGuide"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             if (const auto g = askNewGuide(this, prefs_.guideColor)) s->addGuide(*g, tr("Nouveau repère"));
         }}},
        {QStringLiteral("view.newGuideLayout"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             const std::vector<img::Guide> before = s->doc().guides;
             std::string why;
             const auto layout = askGuideLayout(this, [s, &before, &why](const std::optional<img::GuideLayout>& l) {
                 // Aperçu : les repères de la disposition, sans état d'historique
                 std::vector<img::Guide> shown = before;
                 if (l)
                     if (auto next = img::layoutGuides(*l, s->doc().bounds(), before, why)) shown = std::move(*next);
                 s->setGuides(std::move(shown), QString());
             });
             s->setGuides(before, QString());
             if (!layout) return;
             if (auto next = img::layoutGuides(*layout, s->doc().bounds(), before, why)) s->setGuides(std::move(*next), tr("Nouvelle disposition de repères"));
             else QMessageBox::information(this, tr("Imagine"), QString::fromStdString(why));
         }}},
        {QStringLiteral("view.newGuidesFromShape"), {[this] {
             // Les bords et le centre du tracé du calque de forme (règle de PhotoCraft)
             Session* s = idleSession();
             const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
             if (!l || !l->shape || !l->vmask) return;
             const auto b = l->vmask->path.controlBounds();
             if (!b) return;
             const auto [bx0, by0, bx1, by1] = *b;
             std::vector<img::Guide> guides = s->doc().guides;
             const auto add = [&](bool vertical, double v) {
                 for (const img::Guide& g : guides)
                     if (g.vertical == vertical && std::abs(g.position - v) < 0.01) return;
                 guides.push_back({vertical, v, std::nullopt});
             };
             for (const double x : {bx0, (bx0 + bx1) / 2, bx1}) add(true, x);
             for (const double y : {by0, (by0 + by1) / 2, by1}) add(false, y);
             s->setGuides(std::move(guides), tr("Nouveaux repères d'après la forme"));
         }}},
        {QStringLiteral("view.clearGuides"), {[this] {
             if (Session* s = idleSession()) s->setGuides({}, tr("Effacer les repères"));
         }}},
        {QStringLiteral("view.clearCanvasGuides"), {[this] {
             // Sans plan de travail, tous les repères sont des repères de la zone de travail
             if (Session* s = idleSession()) s->setGuides({}, tr("Effacer les repères de la zone de travail"));
         }}},
        {QStringLiteral("view.clearSelectedGuides"), {[this] {
             CanvasWidget* c = currentCanvas();
             if (!c || !idleSession()) return;
             const std::vector<int> sel = c->selectedGuides();
             c->clearSelectedGuides();
             c->session()->removeGuides(sel, tr("Effacer les repères sélectionnés"));
         }}},
        {QStringLiteral("view.editSelectedGuides"), {[this] {
             CanvasWidget* c = currentCanvas();
             if (!c || !idleSession() || c->selectedGuides().empty()) return;
             std::vector<img::Guide> guides = c->session()->doc().guides, chosen;
             for (const int i : c->selectedGuides()) chosen.push_back(guides[static_cast<size_t>(i)]);
             const auto edit = askEditGuides(this, chosen, prefs_.guideColor);
             if (!edit) return;
             for (const int i : c->selectedGuides()) {
                 img::Guide& g = guides[static_cast<size_t>(i)];
                 if (edit->position) g.position = *edit->position;
                 g.color = edit->color;
             }
             c->session()->setGuides(std::move(guides), tr("Modifier les repères"));
         }}},
        {QStringLiteral("view.clearSlices"), {[this] {
             if (Session* s = idleSession()) {
                 s->clearSlices();
                 s->selectSlices({});
             }
         }}},
        {QStringLiteral("layer.layerStyle.blendingOptions"), {[this] { openLayerStyle(std::nullopt); }}},
        {QStringLiteral("layer.layerStyle.bevelEmboss"), {[this] { openLayerStyle(img::FxKind::BevelEmboss); }}},
        {QStringLiteral("layer.layerStyle.stroke"), {[this] { openLayerStyle(img::FxKind::Stroke); }}},
        {QStringLiteral("layer.layerStyle.innerShadow"), {[this] { openLayerStyle(img::FxKind::InnerShadow); }}},
        {QStringLiteral("layer.layerStyle.innerGlow"), {[this] { openLayerStyle(img::FxKind::InnerGlow); }}},
        {QStringLiteral("layer.layerStyle.satin"), {[this] { openLayerStyle(img::FxKind::Satin); }}},
        {QStringLiteral("layer.layerStyle.colorOverlay"), {[this] { openLayerStyle(img::FxKind::ColorOverlay); }}},
        {QStringLiteral("layer.layerStyle.gradientOverlay"), {[this] { openLayerStyle(img::FxKind::GradientOverlay); }}},
        {QStringLiteral("layer.layerStyle.patternOverlay"), {[this] { openLayerStyle(img::FxKind::PatternOverlay); }}},
        {QStringLiteral("layer.layerStyle.outerGlow"), {[this] { openLayerStyle(img::FxKind::OuterGlow); }}},
        {QStringLiteral("layer.layerStyle.dropShadow"), {[this] { openLayerStyle(img::FxKind::DropShadow); }}},
        {QStringLiteral("layer.layerStyle.copyLayerStyle"), {[this] {
             // Le style et les Options de fusion du calque actif (presse-papiers des styles, commun aux documents)
             Session* s = idleSession();
             const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
             if (!l) return;
             CopiedStyle c;
             if (l->style && !l->style->items.empty()) c.style = *l->style;
             c.blend = l->blend;
             c.opacity = (l->opacity * 100 + 127) / 255;
             c.fill = (l->fillOpacity * 100 + 127) / 255;
             c.advanced = l->advanced;
             styleClipboard_ = c;
             updateActions();
         }}},
        {QStringLiteral("layer.layerStyle.pasteLayerStyle"), {[this] {
             Session* s = idleSession();
             if (!s || !styleClipboard_) return;
             const CopiedStyle& c = *styleClipboard_;
             bool any = false;
             for (int i : s->doc().selectedLayers()) {
                 if (!s->canStyle(i)) continue;
                 // Passe-transmission est le mode d'un groupe : collé sur un autre calque, il devient Normal
                 const bool group = s->doc().layer(i).group;
                 const img::BlendMode blend = c.blend == img::BlendMode::PassThrough && !group ? img::BlendMode::Normal : c.blend;
                 s->setStyleState(i, c.style, blend, c.opacity, c.fill, s->doc().light, c.advanced);
                 any = true;
             }
             if (any) s->commit(tr("Coller le style de calque"));
         }}},
        {QStringLiteral("layer.layerStyle.clear"), {[this] {
             if (Session* s = idleSession()) s->setLayerStyles(s->doc().selectedLayers(), std::nullopt, tr("Effacer le style de calque"));
         }}},
        {QStringLiteral("layer.layerStyle.hideAllEffects"), {[this] {
             // Masquer tous les effets / Afficher tous les effets : l'interrupteur des styles de tous les calques
             Session* s = idleSession();
             if (!s) return;
             bool anyShown = false;
             for (int i = 0; i < s->doc().layerCount(); ++i)
                 if (const auto& st = s->doc().layer(i).style; st && st->enabled) anyShown = true;
             for (int i = 0; i < s->doc().layerCount(); ++i)
                 if (const auto& st = s->doc().layer(i).style) {
                     img::LayerStyle copy = *st;
                     copy.enabled = !anyShown;
                     s->setLayerStyle(i, copy, QString());
                 }
             s->commit(anyShown ? tr("Masquer tous les effets") : tr("Afficher tous les effets"));
         }}},
        {QStringLiteral("layer.layerStyle.globalLight"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             if (const auto l = askGlobalLight(this, s->doc().light, [s](img::GlobalLight x) { s->setGlobalLight(x, QString()); }))
                 s->setGlobalLight(*l, tr("Éclairage global"));
         }}},
        {QStringLiteral("layer.layerStyle.scaleEffects"), {[this] {
             Session* s = idleSession();
             const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
             if (!l || !l->style) return;
             const int i = s->doc().active();
             const img::LayerStyle before = *l->style;
             const auto scale = askScaleEffects(this, [s, i, before](double f) { s->setLayerStyle(i, img::scaleStyle(before, static_cast<float>(f)), QString()); });
             s->setLayerStyle(i, scale ? img::scaleStyle(before, static_cast<float>(*scale)) : before, scale ? tr("Mise à l'échelle des effets") : QString());
         }}},
        {QStringLiteral("layer.layerStyle.createLayer"), {[this] {
             if (Session* s = idleSession()) s->createStyleLayers();
         }}},
        {QStringLiteral("layer.rasterize.layerStyle"), {[this] {
             if (Session* s = idleSession()) s->rasterizeStyle();
         }}},
        {QStringLiteral("layer.newLayerBasedSlice"), {[this] {
             if (Session* s = idleSession())
                 if (const uint32_t id = s->layerBasedSlice()) s->selectSlices({id});
         }}},
        {QStringLiteral("type.convertToShape"), {[this] { if (Session* s = idleSession()) s->convertTextToShape(); }}},
        {QStringLiteral("type.updateAllTextLayers"), {[this] {
             // Redessine tous les calques de texte d'après leur texte (police installée depuis, par exemple)
             Session* s = idleSession();
             if (!s) return;
             bool any = false;
             for (const img::Layer& l : s->doc().layers()) any = any || l.text;
             if (!any) return;
             s->renderTextLayers();
             emit s->pixelsChanged(s->docRect());
             s->commitText(tr("Mettre à jour tous les calques de texte"));
         }}},
        {QStringLiteral("type.convertToParagraphText"), {[this] {
             if (Session* s = idleSession()) s->changeActiveText(toParagraphText, tr("Convertir en texte de paragraphe"));
         }}},
        {QStringLiteral("type.convertToPointText"), {[this] {
             if (Session* s = idleSession()) s->changeActiveText(toPointText, tr("Convertir en texte de point"));
         }}},
        {QStringLiteral("layer.rasterize.vectorMask"), {[this] { if (Session* s = idleSession()) s->rasterizePart(Session::RasterizePart::VectorMask); }}},
        {QStringLiteral("layer.vectorMask.revealAll"), {[this] { if (Session* s = idleSession()) s->addVectorMask(0); }}},
        {QStringLiteral("layer.vectorMask.hideAll"), {[this] { if (Session* s = idleSession()) s->addVectorMask(1); }}},
        {QStringLiteral("layer.vectorMask.currentPath"), {[this] { if (Session* s = idleSession()) s->addVectorMask(2); }}},
        {QStringLiteral("layer.vectorMask.delete"), {[this] { if (Session* s = idleSession()) s->deleteVectorMask(); }}},
        {QStringLiteral("layer.vectorMask.enabled"), {[this] {
             if (Session* s = idleSession(); s && s->doc().activeLayer() && s->doc().activeLayer()->vmask)
                 s->setVectorMaskEnabled(!s->doc().activeLayer()->vmask->enabled);
         }}},
        {QStringLiteral("layer.vectorMask.linked"), {[this] {
             if (Session* s = idleSession(); s && s->doc().activeLayer() && s->doc().activeLayer()->vmask)
                 s->setVectorMaskLinked(!s->doc().activeLayer()->vmask->linked);
         }}},
        {QStringLiteral("layer.rasterize.allLayers"), {[this] { if (Session* s = idleSession()) s->rasterize(true); }}},
        {QStringLiteral("layer.newFillLayer.solidColor"), {[this] { newFillLayer(img::FillContent::Kind::Solid, true); }}},
        {QStringLiteral("layer.newFillLayer.gradient"), {[this] { newFillLayer(img::FillContent::Kind::Gradient, true); }}},
        {QStringLiteral("layer.newFillLayer.pattern"), {[this] { newFillLayer(img::FillContent::Kind::Pattern, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.brightnessContrast"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::BrightnessContrast, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.levels"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::Levels, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.curves"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::Curves, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.exposure"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::Exposure, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.vibrance"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::Vibrance, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.hueSaturation"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::HueSaturation, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.colorBalance"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::ColorBalance, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.blackWhite"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::BlackWhite, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.photoFilter"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::PhotoFilter, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.channelMixer"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::ChannelMixer, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.colorLookup"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::ColorLookup, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.invert"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::Invert, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.posterize"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::Posterize, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.threshold"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::Threshold, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.gradientMap"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::GradientMap, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.selectiveColor"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::SelectiveColor, true); }}},
        {QStringLiteral("file.open"), {[this] { openDialog(); }, false}},
        {QStringLiteral("file.close"), {[this] { closeTab(tabs_->currentIndex()); }}},
        {QStringLiteral("file.closeAll"), {[this] { closeAll(); }}},
        {QStringLiteral("file.closeOthers"), {[this] { closeOthers(); }}},
        {QStringLiteral("image.analysis.rulerTool"), {[this] { setTool(Tool::Ruler); }, false}},
        {QStringLiteral("image.analysis.countTool"), {[this] { setTool(Tool::Count); }, false}},
        {QStringLiteral("file.export.quickExportAsPng"), {[this] { quickExportPng(currentCanvas()); }}},
        {QStringLiteral("file.export.exportPreferences"), {[this] { openPreferences(int(preferencePageIds().indexOf(QStringLiteral("edit.preferences.export")))); }, false}},
        {QStringLiteral("edit.search"), {[this] {
             SearchDialog dlg(this, searchEntries());
             dlg.exec();
         }, false}},
        {QStringLiteral("edit.findAndReplaceText"), {[this] {
             if (Session* s = idleSession()) runFindReplace(this, s);
         }}},
        {QStringLiteral("file.scripts.imageProcessor"), {[this] {
             if (currentCanvas() && !idleSession()) return;
             ImageProcessorDialog dlg(this, tabs_->count() > 0, actionsPanel_->sets());
             if (dlg.exec() != QDialog::Accepted) return;
             const ImageProcessorSettings st = dlg.settings();
             QStringList written, errors;
             QApplication::setOverrideCursor(Qt::WaitCursor);
             processImages(st, processorSources(st), written, errors, processorAction(st));
             QApplication::restoreOverrideCursor();
             if (!errors.isEmpty())
                 QMessageBox::warning(this, tr("Processeur d'images"), tr("Certaines images n'ont pas été traitées :\n%1").arg(errors.join(QLatin1Char('\n'))));
             statusBar()->showMessage(tr("Processeur d'images : %n fichier(s) écrit(s).", nullptr, int(written.size())), 6000);
         }, false}},
        {QStringLiteral("file.automate.batch"), {[this] {
             if (currentCanvas() && !idleSession()) return;
             BatchDialog dlg(this, actionsPanel_->sets(), tabs_->count() > 0);
             if (dlg.exec() != QDialog::Accepted) return;
             QStringList errors;
             const BatchSettings st = dlg.settings();
             const int done = runBatch(st, &errors);
             // Arrêter pour les erreurs : l'erreur qui a arrêté le traitement
             if (!errors.isEmpty() && !st.logErrors) QMessageBox::warning(this, tr("Traitement par lots"), errors.join(QLatin1Char('\n')));
             statusBar()->showMessage(tr("Traitement par lots : %n document(s) traité(s).", nullptr, done), 6000);
         }, false}},
        {QStringLiteral("file.automate.lensCorrection"), {[this] {
             const auto st = askLensBatch(this);
             if (!st) return;
             QStringList written, errors;
             QApplication::setOverrideCursor(Qt::WaitCursor);
             runLensBatch(*st, written, errors);
             QApplication::restoreOverrideCursor();
             if (!errors.isEmpty())
                 QMessageBox::warning(this, tr("Correction de l'objectif"), tr("Certaines images n'ont pas été traitées :\n%1").arg(errors.join(QLatin1Char('\n'))));
             statusBar()->showMessage(tr("Correction de l'objectif : %n fichier(s) écrit(s).", nullptr, int(written.size())), 6000);
         }, false}},
        {QStringLiteral("file.scripts.loadFilesIntoStack"), {[this] {
             if (idleSession() || !currentCanvas()) loadFilesIntoStackDialog();
         }, false}},
        {QStringLiteral("file.package"), {[this] {
             CanvasWidget* canvas = currentCanvas();
             if (!canvas || !idleSession()) return;
             Session* s = canvas->session();
             // Comme Photoshop : le document doit être enregistré avant l'assemblage
             if (s->path().isEmpty() || s->isModified()) {
                 if (QMessageBox::question(this, tr("Assemblage"), tr("Le document doit être enregistré avant l'assemblage. Enregistrer ?"),
                                           QMessageBox::Save | QMessageBox::Cancel) != QMessageBox::Save ||
                     !save(canvas))
                     return;
             }
             const QString dir = QFileDialog::getExistingDirectory(this, tr("Sélectionner un dossier pour l'assemblage"), QFileInfo(s->path()).path());
             if (!dir.isEmpty() && packageTo(canvas, dir)) statusBar()->showMessage(tr("Assemblage terminé."), 6000);
         }}},
        {QStringLiteral("file.fileInfo"), {[this] {
             if (Session* s = idleSession()) runFileInfo(this, s);
         }}},
        {QStringLiteral("file.print"), {[this] {
             if (Session* s = idleSession(); s && runPrint(this, s)) statusBar()->showMessage(tr("Imprimé."), 6000);
         }}},
        {QStringLiteral("file.printOneCopy"), {[this] {
             if (Session* s = idleSession(); s && printOneCopy(this, s)) statusBar()->showMessage(tr("Imprimé."), 6000);
         }}},
        {QStringLiteral("layer.copyCSS"), {[this] {
             // Calque › Copier CSS : le texte va dans le presse-papiers
             if (Session* s = idleSession()) {
                 const std::string css = img::layerCss(s->doc(), defaultFontFamily().toStdString());
                 if (css.empty()) return;
                 QGuiApplication::clipboard()->setText(QString::fromStdString(css));
                 statusBar()->showMessage(tr("CSS copiée."), 6000);
             }
         }}},
        {QStringLiteral("layer.exportAs"), {[this] {
             if (Session* s = idleSession(); s && runExportAs(this, s, true)) statusBar()->showMessage(tr("Exporté."), 6000);
         }}},
        {QStringLiteral("file.export.exportAs"), {[this] {
             if (Session* s = idleSession(); s && runExportAs(this, s)) statusBar()->showMessage(tr("Exporté."), 6000);
         }}},
        {QStringLiteral("layer.quickExportAsPng"), {[this] { if (idleSession()) quickExportPng(currentCanvas(), QString(), true); }}},
        {QStringLiteral("file.scripts.deleteAllEmptyLayers"), {[this] {
             if (Session* s = idleSession()) {
                 const int n = s->deleteEmptyLayers();
                 statusBar()->showMessage(n ? tr("%n calque(s) vide(s) supprimé(s).", nullptr, n) : tr("Aucun calque vide."), 6000);
             }
         }}},
        {QStringLiteral("file.scripts.flattenAllLayerEffects"), {[this] {
             if (Session* s = idleSession()) {
                 const int n = s->flattenAllEffects();
                 statusBar()->showMessage(n ? tr("%n calque(s) aplati(s).", nullptr, n) : tr("Aucun effet de calque à aplatir."), 6000);
             }
         }}},
        {QStringLiteral("file.scripts.flattenAllMasks"), {[this] {
             if (Session* s = idleSession()) {
                 const int n = s->flattenAllMasks();
                 statusBar()->showMessage(n ? tr("%n masque(s) aplati(s).", nullptr, n) : tr("Aucun masque à aplatir."), 6000);
             }
         }}},
        {QStringLiteral("file.saveACopy"), {[this] { saveACopy(currentCanvas()); }}},
        {QStringLiteral("file.revert"), {[this] { revert(); }}},
        {QStringLiteral("edit.toggleLastState"), {onSession(&Session::toggleLastState)}},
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
        {QStringLiteral("edit.pasteSpecial.pasteInto"), {[this] { paste(false, 1); }}},
        {QStringLiteral("edit.pasteSpecial.pasteOutside"), {[this] { paste(false, -1); }}},
        {QStringLiteral("edit.clear"), {[this] {
             Session* s = currentSession();
             // Outil Annotation avec une note choisie : Suppr supprime la note, pas les pixels (règle de PhotoCraft)
             if (s && tools_.tool == Tool::Note && s->selectedNote() >= 0) {
                 askDeleteNote(s->selectedNote());
                 return;
             }
             if (s && !currentCanvas()->isStroking() && canPaint(s)) s->clearSelected(tr("Effacer"), toRgba8(tools_.background));
         }}},
        {QStringLiteral("edit.fill"), {[this] { fillDialog(); }}},
        {QStringLiteral("edit.stroke"), {[this] { strokeDialog(); }}},
        {QStringLiteral("image.duplicate"), {[this] { duplicateImage(); }}},
        {QStringLiteral("file.automate.cropAndStraightenPhotos"), {[this] { cropAndStraightenPhotos(); }}},
        {QStringLiteral("file.export.layersToFiles"), {[this] { layersToFiles(); }}},
        {QStringLiteral("file.export.artboardsToFiles"), {[this] {
             if (Session* s = idleSession()) runArtboardsToFiles(this, s);
         }}},
        {QStringLiteral("file.export.layerCompsToFiles"), {[this] {
             if (Session* s = idleSession()) runLayerCompsToFiles(this, s, layerCompsPanel_->selectedComp());
         }}},
        {QStringLiteral("file.export.artboardsToPdf"), {[this] {
             if (Session* s = idleSession()) runArtboardsToPdf(this, s);
         }}},
        {QStringLiteral("view.clearSelectedArtboardGuides"), {[this] {
             // Affichage › Repères › Effacer les repères du plan de travail sélectionné (PhotoCraft)
             Session* s = idleSession();
             if (!s) return;
             const int b = img::artboardOf(s->doc(), s->doc().active());
             std::vector<img::Guide> kept = img::withoutArtboardGuides(s->doc(), b);
             if (kept.size() != s->doc().guides.size()) s->setGuides(std::move(kept), tr("Effacer les repères du plan de travail sélectionné"));
         }}},
        {QStringLiteral("view.fitArtboardOnScreen"), {[this] {
             if (CanvasWidget* c = currentCanvas()) c->fitArtboardToWindow();
         }}},
        {QStringLiteral("image.applyImage"), {[this] { applyImageDialog(); }}},
        {QStringLiteral("image.calculations"), {[this] { calculationsDialog(); }}},
        {QStringLiteral("select.colorRange"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             const std::optional<img::ColorRangeOptions> o = askColorRange(this, s->render(), tools_.foreground);
             if (o && !s->colorRangeSelect(*o))
                 QMessageBox::warning(this, tr("Imagine"), tr("Aucun pixel n'est sélectionné."));
         }}},
        {QStringLiteral("layer.renameLayer"), {[this] {
             if (!idleSession()) return;
             if (QDockWidget* dock = qobject_cast<QDockWidget*>(layersPanel_->parentWidget())) dock->raise();
             layersPanel_->editActiveName();
         }}},
        {QStringLiteral("layer.matting.removeBlackMatte"), {[this] { if (Session* s = idleSession()) s->removeMatte(false); }}},
        {QStringLiteral("layer.matting.removeWhiteMatte"), {[this] { if (Session* s = idleSession()) s->removeMatte(true); }}},
        {QStringLiteral("layer.matting.defringe"), {[this] {
             Session* s = idleSession();
             if (!s || !s->canMatte()) return;
             bool ok = false;
             const int width = QInputDialog::getInt(this, tr("Supprimer la frange"), tr("Largeur (pixels) :"), defringeWidth_, 1, 200, 1, &ok);
             if (!ok) return;
             defringeWidth_ = width;
             s->defringe(width);
         }}},
        {QStringLiteral("edit.definePattern"), {[this] { definePattern(); }}},
        {QStringLiteral("edit.defineBrushPreset"), {[this] { defineBrushPreset(); }}},
        {QStringLiteral("edit.defineCustomShape"), {[this] {
             // D'après le tracé choisi (ou la forme du calque de forme actif), comme dans Photoshop
             Session* s = idleSession();
             const img::Path* p = s ? s->pathAt(s->activePath()) : nullptr;
             if (!p || p->empty()) return;
             const auto name = askPathName(this, tr("Nom de la forme"), ShapeLibrary::instance().nextName());
             if (!name) return;
             ShapeLibrary::instance().add({name->toStdString(), *p});
         }}},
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
        {QStringLiteral("select.transformSelection"), {[this] {
             CanvasWidget* c = currentCanvas();
             if (!c || c->isStroking() || c->isTransforming() || !c->session()->doc().hasSelection()) return;
             c->beginTransform(CanvasWidget::TransformMode::Free, true);
         }}},
        {QStringLiteral("edit.transform.scale"), {[this] { startTransform(int(CanvasWidget::TransformMode::Scale)); }}},
        {QStringLiteral("edit.transform.rotate"), {[this] { startTransform(int(CanvasWidget::TransformMode::Rotate)); }}},
        {QStringLiteral("edit.transform.skew"), {[this] { startTransform(int(CanvasWidget::TransformMode::Skew)); }}},
        {QStringLiteral("edit.transform.distort"), {[this] { startTransform(int(CanvasWidget::TransformMode::Distort)); }}},
        {QStringLiteral("edit.transform.perspective"), {[this] { startTransform(int(CanvasWidget::TransformMode::Perspective)); }}},
        {QStringLiteral("edit.transform.warp"), {[this] { startTransform(int(CanvasWidget::TransformMode::Warp)); }}},
        {QStringLiteral("edit.contentAwareScale"), {[this] { startContentAwareScale(); }}},
        {QStringLiteral("edit.puppetWarp"), {[this] {
             CanvasWidget* c = currentCanvas();
             Session* s = idleSession();
             if (!c || !s || c->isStroking() || !s->canPuppetWarp()) return;
             c->beginPuppetWarp();
         }}},
        {QStringLiteral("edit.perspectiveWarp"), {[this] {
             CanvasWidget* c = currentCanvas();
             Session* s = idleSession();
             if (!c || !s || c->isStroking() || !s->canPuppetWarp()) return;
             c->beginPerspectiveWarp();
         }}},
        {QStringLiteral("edit.transform.splitWarpHorizontally"), {[this] { splitWarp(int(img::WarpSplit::Horizontal)); }}},
        {QStringLiteral("edit.transform.splitWarpVertically"), {[this] { splitWarp(int(img::WarpSplit::Vertical)); }}},
        {QStringLiteral("edit.transform.splitWarpCrosswise"), {[this] { splitWarp(int(img::WarpSplit::Crosswise)); }}},
        {QStringLiteral("edit.transform.removeWarpSplit"), {[this] { splitWarp(int(img::WarpSplit::Remove)); }}},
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
        {QStringLiteral("select.saveSelection"), {[this] {
             Session* s = idleSession();
             if (!s || !s->doc().hasSelection()) return;
             QStringList names;
             for (const img::AlphaChannel& c : s->doc().channels) names << QString::fromStdString(c.name);
             if (const auto a = askSaveSelection(this, names, s->nextChannelName())) s->saveSelection(a->into, a->name, a->op);
         }}},
        {QStringLiteral("select.loadSelection"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             // Sources : couches alpha, puis la transparence et le masque du calque actif
             QStringList sources;
             std::vector<std::pair<Session::SelectionSource, int>> kinds;
             for (size_t k = 0; k < s->doc().channels.size(); ++k) {
                 sources << QString::fromStdString(s->doc().channels[k].name);
                 kinds.push_back({Session::SelectionSource::Channel, static_cast<int>(k)});
             }
             if (const img::Layer* l = s->doc().activeLayer()) {
                 const QString name = QString::fromStdString(l->name);
                 if (l->hasPixels()) {
                     sources << tr("%1 Transparence").arg(name);
                     kinds.push_back({Session::SelectionSource::Transparency, -1});
                 }
                 if (l->mask) {
                     sources << tr("%1 Masque").arg(name);
                     kinds.push_back({Session::SelectionSource::LayerMask, -1});
                 }
             }
             if (sources.isEmpty()) return;
             if (const auto a = askLoadSelection(this, sources, s->doc().hasSelection())) {
                 const auto [kind, k] = kinds[static_cast<size_t>(a->source)];
                 s->loadSelection(kind, k, a->invert, a->op);
             }
         }}},
        {QStringLiteral("select.inverse"), {onSession(&Session::invertSelection)}},
        {QStringLiteral("select.modify.border"),
         {[this] { modifySelection(static_cast<int>(Session::Modify::Border), "border", tr("Cadre de la sélection"), tr("Largeur :"), 1, 200, 0, false); }}},
        {QStringLiteral("select.modify.smooth"),
         {[this] { modifySelection(static_cast<int>(Session::Modify::Smooth), "smooth", tr("Lisser la sélection"), tr("Rayon d'échantillonnage :"), 1, 500, 0, true); }}},
        {QStringLiteral("select.modify.expand"),
         {[this] { modifySelection(static_cast<int>(Session::Modify::Expand), "expand", tr("Dilater la sélection"), tr("Dilater de :"), 1, 500, 0, true); }}},
        {QStringLiteral("select.modify.contract"),
         {[this] { modifySelection(static_cast<int>(Session::Modify::Contract), "contract", tr("Contracter la sélection"), tr("Contracter de :"), 1, 500, 0, true); }}},
        {QStringLiteral("select.modify.feather"),
         {[this] { modifySelection(static_cast<int>(Session::Modify::Feather), "feather", tr("Contour progressif de la sélection"), tr("Rayon :"), 0.1, 1000, 1, true); }}},
        {QStringLiteral("select.grow"),
         {[this] { if (Session* s = idleSession()) s->growSelection(tools_.wand.tolerance, tools_.wand.allLayers, true); }}},
        {QStringLiteral("select.similar"),
         {[this] { if (Session* s = idleSession()) s->growSelection(tools_.wand.tolerance, tools_.wand.allLayers, false); }}},
        {QStringLiteral("layer.new.layer"), {[this] { newLayerDialog(); }}},
        {QStringLiteral("layer.new.layerViaCopy"), {[this] { layerVia(false); }}},
        {QStringLiteral("layer.new.layerViaCut"), {[this] { layerVia(true); }}},
        {QStringLiteral("layer.duplicate"), {onSession(&Session::duplicateLayer)}},
        {QStringLiteral("layer.delete"), {[this] { deleteLayers(); }}},
        {QStringLiteral("layer.new.group"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             if (const auto g = askNewGroup(this, s->nextGroupName(), false)) {
                 s->newGroup(g->name, g->mode, g->opacity);
                 s->amendLayerColor(g->color);
             }
         }}},
        {QStringLiteral("layer.new.groupFromLayers"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             if (const auto g = askNewGroup(this, s->nextGroupName(), true)) {
                 s->groupSelected(g->name, g->mode, g->opacity);
                 s->amendLayerColor(g->color);
             }
         }}},
        {QStringLiteral("layer.new.artboard"), {[this] {
             // Calque › Nouveau › Plan de travail… : à la taille du canevas, à droite du dernier plan (PhotoCraft)
             Session* s = idleSession();
             if (!s) return;
             const img::Document& d = s->doc();
             const QString name = QString::fromStdString(img::nextArtboardName(d, tr("Plan de travail").toStdString()));
             const auto c = askArtboard(this, tr("Nouveau plan de travail"), name, QSize(d.width(), d.height()));
             if (!c) return;
             const std::string n = c->name.toStdString();
             s->editLayers([&](img::Document& doc) {
                 img::makeArtboard(doc, img::newArtboardRect(doc, c->width, c->height), c->board, n, false);
                 return true;
             }, tr("Nouveau plan de travail"));
         }}},
        {QStringLiteral("layer.new.artboardFromGroup"), {[this] {
             if (Session* s = idleSession())
                 s->editLayers([](img::Document& doc) { return img::artboardFromGroup(doc, doc.active(), img::Artboard{}) >= 0; },
                               tr("Plan de travail d'après un groupe"));
         }}},
        {QStringLiteral("layer.new.artboardFromLayers"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             const img::Document& d = s->doc();
             img::Rect b;
             for (int k : d.selectedBlocks()) b = b.united(img::shownBounds(d, k));
             if (b.empty()) b = d.bounds();
             const QString name = QString::fromStdString(img::nextArtboardName(d, tr("Plan de travail").toStdString()));
             const auto c = askArtboard(this, tr("Plan de travail d'après des calques"), name, QSize(b.w, b.h));
             if (!c) return;
             const std::string n = c->name.toStdString();
             s->editLayers([&](img::Document& doc) { return img::artboardFromLayers(doc, n, c->width, c->height, c->board) >= 0; },
                           tr("Nouveau plan de travail d'après des calques"));
         }}},
        {QStringLiteral("layer.new.frameFromLayers"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             const img::Document& d = s->doc();
             img::Rect b;
             for (int k : d.selectedBlocks()) b = b.united(img::shownBounds(d, k));
             if (b.empty()) b = d.bounds();
             // « Cadre n » : le premier numéro libre
             int n = 1;
             const auto used = [&](int k) {
                 return std::any_of(d.layers().begin(), d.layers().end(), [&](const img::Layer& l) { return QString::fromStdString(l.name) == tr("Cadre") + QLatin1Char(' ') + QString::number(k); });
             };
             while (used(n)) ++n;
             const auto c = askFrame(this, tr("Cadre") + QLatin1Char(' ') + QString::number(n), QSizeF(b.w, b.h));
             if (!c) return;
             const std::string name = c->name.toStdString();
             s->editLayers([&](img::Document& doc) { return img::frameFromLayers(doc, name, c->width, c->height) >= 0; },
                           tr("Ajouter un cadre aux calques"));
         }}},
        // Calque › Objets dynamiques (smartobjects.cpp)
        {QStringLiteral("layer.smartObjects.convertToSmartObject"), {[this] { convertToSmartObject(); }}},
        {QStringLiteral("filter.convertForSmartFilters"), {[this] {
             // L'avertissement de Photoshop, avec « Ne plus afficher »
             if (!QSettings().value(QStringLiteral("smartObjects/skipFilterNotice")).toBool()) {
                 QMessageBox box(QMessageBox::Information, tr("Imagine"),
                                 tr("Pour activer les filtres dynamiques, le calque sélectionné va être converti en objet dynamique."),
                                 QMessageBox::Ok | QMessageBox::Cancel, this);
                 auto* skip = new QCheckBox(tr("Ne plus afficher"));
                 box.setCheckBox(skip);
                 if (box.exec() != QMessageBox::Ok) return;
                 if (skip->isChecked()) QSettings().setValue(QStringLiteral("smartObjects/skipFilterNotice"), true);
             }
             convertToSmartObject();
         }}},
        {QStringLiteral("layer.smartObjects.newSmartObjectViaCopy"), {[this] { newSmartObjectViaCopy(); }}},
        // Calque › Options de contenu de calque… : la boîte du calque de réglage ou de remplissage actif
        {QStringLiteral("layer.layerContentOptions"), {[this] {
             if (Session* s = idleSession()) editAdjustmentLayer(s->doc().active());
         }}},
        {QStringLiteral("layer.maskAllObjects"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             QApplication::setOverrideCursor(Qt::WaitCursor);
             const bool found = s->maskAllObjects();
             QApplication::restoreOverrideCursor();
             if (!found) QMessageBox::information(this, tr("Imagine"), tr("Aucun objet n'a été trouvé dans le calque."));
         }}},
        // Calque › Filtre dynamique (smartfilters.cpp) : sur l'objet dynamique actif, le filtre du haut pour les options
        {QStringLiteral("layer.smartFilter.disableSmartFilters"), {[this] {
             if (Session* s = idleSession(); s && s->doc().activeLayer() && s->doc().activeLayer()->smart)
                 setSmartFilterVisible(s->doc().active(), -1, !s->doc().activeLayer()->smart->filtersEnabled);
         }}},
        {QStringLiteral("layer.smartFilter.deleteFilterMask"), {[this] {
             if (Session* s = idleSession())
                 s->editSmartFilters(s->doc().active(), tr("Supprimer le masque filtrant"), [](img::SmartObject& sm) { sm.filterMask.reset(); });
         }}},
        {QStringLiteral("layer.smartFilter.disableFilterMask"), {[this] {
             Session* s = idleSession();
             const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
             if (!l || !l->smart || !l->smart->filterMask) return;
             const bool on = !l->smart->filterMask->enabled;
             s->editSmartFilters(s->doc().active(), on ? tr("Activer le masque filtrant") : tr("Désactiver le masque filtrant"),
                                 [on](img::SmartObject& sm) { sm.filterMask->enabled = on; });
         }}},
        {QStringLiteral("layer.smartFilter.blendingOptions"), {[this] {
             if (Session* s = idleSession()) smartFilterBlendingOptions(s->doc().active(), -1);
         }}},
        {QStringLiteral("layer.smartFilter.clearSmartFilters"), {[this] {
             if (Session* s = idleSession())
                 s->editSmartFilters(s->doc().active(), tr("Effacer les filtres dynamiques"), [](img::SmartObject& sm) {
                     sm.filters.clear();
                     sm.filterMask.reset();
                 });
         }}},
        {QStringLiteral("layer.smartObjects.revealInFinder"), {[this] { revealLinkedFile(); }}},
        {QStringLiteral("layer.smartObjects.updateModifiedContent"), {[this] { updateLinkedContent(false); }}},
        {QStringLiteral("layer.smartObjects.updateAllModifiedContent"), {[this] { updateLinkedContent(true); }}},
        {QStringLiteral("layer.smartObjects.editContents"), {[this] { editSmartContents(); }}},
        {QStringLiteral("layer.smartObjects.resetTransform"), {[this] { resetSmartTransform(); }}},
        {QStringLiteral("layer.smartObjects.relinkToFile"), {[this] { relinkSmartObject(); }}},
        {QStringLiteral("layer.smartObjects.replaceContents"), {[this] { replaceSmartContents(); }}},
        {QStringLiteral("layer.smartObjects.exportContents"), {[this] { exportSmartContents(); }}},
        {QStringLiteral("layer.smartObjects.convertToEmbedded"), {[this] { embedLinked(false); }}},
        {QStringLiteral("layer.smartObjects.embedAllLinked"), {[this] { embedLinked(true); }}},
        {QStringLiteral("layer.smartObjects.convertToLinked"), {[this] { convertToLinked(); }}},
        {QStringLiteral("layer.smartObjects.convertToLayers"), {[this] { convertSmartToLayers(); }}},
        {QStringLiteral("layer.smartObjects.rasterize"), {[this] {
             if (Session* s = idleSession()) s->rasterizePart(Session::RasterizePart::SmartObject);
         }}},
        {QStringLiteral("layer.rasterize.smartObject"), {[this] {
             if (Session* s = idleSession()) s->rasterizePart(Session::RasterizePart::SmartObject);
         }}},
        {QStringLiteral("file.openAsSmartObject"), {[this] { openAsSmartObject(); }, false}},
        {QStringLiteral("file.placeEmbedded"), {[this] { placeFile(false); }}},
        {QStringLiteral("file.placeLinked"), {[this] { placeFile(true); }}},
        {QStringLiteral("layer.frame.convert"), {[this] {
             Session* s = idleSession();
             const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
             if (!l || !(l->shape || l->text)) return;
             QSizeF size(100, 100);
             if (l->shape && l->vmask) {
                 if (const auto cb = l->vmask->path.controlBounds()) size = QSizeF((*cb)[2] - (*cb)[0], (*cb)[3] - (*cb)[1]);
             } else if (const img::Rect r = img::contentBounds(*l); !r.empty()) {
                 size = QSizeF(r.w, r.h);
             }
             const auto c = askFrame(this, QString::fromStdString(l->name), size);
             if (!c) return;
             const std::string name = c->name.toStdString();
             s->editLayers([&](img::Document& doc) { return img::convertToFrame(doc, doc.active(), name, c->width, c->height) >= 0; },
                           tr("Convertir en cadre"));
         }}},
        {QStringLiteral("layer.new.layerFromBackground"), {[this] {
             Session* s = idleSession();
             if (!s || !s->activeIsBackground()) return;
             if (const auto l = askNewLayer(this, tr("Calque 0"))) {
                 s->layerFromBackground(l->name, l->mode, l->opacity);
                 s->amendLayerColor(l->color);
             }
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
        {QStringLiteral("layer.arrange.reverse"), {onSession(&Session::reverseLayers)}},
        {QStringLiteral("layer.delete.hiddenLayers"), {[this] {
             Session* s = idleSession();
             if (!s || !s->hasHiddenLayers()) return;
             // Photoshop demande confirmation
             if (QMessageBox::question(this, tr("Imagine"), tr("Supprimer les calques masqués ?"), QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) return;
             s->removeHiddenLayers();
         }}},
        {QStringLiteral("layer.mergeLayers"), {onSession(&Session::mergeDown)}},
        {QStringLiteral("layer.flattenImage"), {onSession(&Session::flatten)}},
        {QStringLiteral("layer.mergeVisible"), {[this] {
             Session* s = idleSession();
             if (s && !s->mergeVisible())
                 QMessageBox::warning(this, QStringLiteral("Imagine"), tr("Impossible de fusionner les calques visibles : il n'y a pas assez de calques visibles."));
         }}},
        {QStringLiteral("select.allLayers"), {onSession(&Session::selectAllLayers)}},
        {QStringLiteral("select.focusArea"), {[this] { focusArea(); }}},
        // Sélection › Convertir en forme (règle de PhotoCraft) : le contour de la sélection, tracé avec une tolérance de
        // 2 px, devient un calque de forme « Forme n » rempli de la couleur de premier plan
        {QStringLiteral("select.convertToShape"), {[this] {
             Session* s = idleSession();
             if (!s || !s->doc().hasSelection()) return;
             const img::Path path = img::traceSelection(s->doc().selection(), 2.0);
             if (s->newShapeLayer(path, toRgba8(tools_.foreground), tr("Forme"), std::nullopt, tr("Convertir en forme")) < 0)
                 statusBar()->showMessage(tr("La sélection n'a pas de contour à convertir."), 5000);
         }}},
        {QStringLiteral("select.sky"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             QApplication::setOverrideCursor(Qt::WaitCursor);
             const bool found = s->selectSky();
             QApplication::restoreOverrideCursor();
             if (!found) statusBar()->showMessage(tr("Aucun ciel trouvé."), 5000);
         }}},
        {QStringLiteral("type.panels.glyphs"), {[this] {
             ads::CDockWidget* d = docks_[QStringLiteral("glyphs")];
             d->toggleView(d->isClosed());
         },
                                                false}},
        {QStringLiteral("type.panels.characterStyles"), {[this] {
             ads::CDockWidget* d = docks_[QStringLiteral("characterStyles")];
             d->toggleView(d->isClosed());
         },
                                                         false}},
        {QStringLiteral("type.panels.paragraphStyles"), {[this] {
             ads::CDockWidget* d = docks_[QStringLiteral("paragraphStyles")];
             d->toggleView(d->isClosed());
         },
                                                         false}},
        {QStringLiteral("type.panels.paragraph"), {[this] {
             ads::CDockWidget* d = docks_[QStringLiteral("paragraph")];
             d->toggleView(d->isClosed());
         },
                                                   false}},
        // Texte › Panneaux › Panneau Caractère : ouvre ou ferme le panneau
        {QStringLiteral("type.panels.character"), {[this] {
             ads::CDockWidget* d = docks_[QStringLiteral("character")];
             d->toggleView(d->isClosed());
         },
                                                   false}},
        // Texte › Taille de l'aperçu de la police (réglage gardé, Moyenne par défaut)
        {QStringLiteral("type.fontPreviewSize.small"), {[this] { setFontPreviewSize(0); }, false}},
        {QStringLiteral("type.fontPreviewSize.medium"), {[this] { setFontPreviewSize(1); }, false}},
        {QStringLiteral("type.fontPreviewSize.large"), {[this] { setFontPreviewSize(2); }, false}},
        {QStringLiteral("type.fontPreviewSize.extraLarge"), {[this] { setFontPreviewSize(3); }, false}},
        {QStringLiteral("type.fontPreviewSize.huge"), {[this] { setFontPreviewSize(4); }, false}},
        // Texte › Coller le texte Lorem Ipsum : au curseur du texte en cours de saisie (texte de PhotoCraft)
        {QStringLiteral("type.pasteLoremIpsum"), {[this] {
             if (CanvasWidget* c = currentCanvas(); c && c->isEditingText()) c->pasteText(QString::fromUtf8(kLoremIpsum));
         }}},
        // Rechercher les calques : filtre Nom du panneau Calques ; Isoler les calques : filtre Sélectionné
        {QStringLiteral("select.findLayers"), {[this] {
             if (auto* d = docks_.value(QStringLiteral("layers"))) d->toggleView(true);
             layersPanel_->findLayers();
         }}},
        {QStringLiteral("select.isolateLayers"), {[this] {
             if (auto* d = docks_.value(QStringLiteral("layers"))) d->toggleView(true);
             layersPanel_->toggleIsolate();
             updateActions();
         }}},
        {QStringLiteral("layer.hideLayers"), {onSession(&Session::toggleSelectedLayersVisible)}},
        {QStringLiteral("layer.linkLayers"), {onSession(&Session::toggleLinkLayers)}},
        {QStringLiteral("layer.selectLinkedLayers"), {onSession(&Session::selectLinkedLayers)}},
        {QStringLiteral("select.editInQuickMaskMode"), {onSession(&Session::toggleQuickMask)}},
        {QStringLiteral("view.zoomIn"), {onCanvas([this](CanvasWidget* c) {
             c->zoomStep(true);
             if (tools_.zoomResizesWindows) fitWindowToZoom(c);
         })}},
        {QStringLiteral("view.zoomOut"), {onCanvas([this](CanvasWidget* c) {
             c->zoomStep(false);
             if (tools_.zoomResizesWindows) fitWindowToZoom(c);
         })}},
        {QStringLiteral("view.fitOnScreen"), {onCanvas([](CanvasWidget* c) { c->fitToWindow(); })}},
        {QStringLiteral("view.actualPixels"), {onCanvas([](CanvasWidget* c) { c->zoomActual(); })}},
        // Taille réelle : la taille physique d'après la résolution du document et celle de l'écran ; Taille
        // d'impression : d'après la « Résolution de l'écran » de Photoshop (Unités et règles, 72 ppp par défaut)
        {QStringLiteral("view.actualSize"), {onCanvas([](CanvasWidget* c) {
             c->zoomTo(c->logicalDpiX() / std::max(1.0, c->session()->doc().resolution), c->rect().center());
         })}},
        {QStringLiteral("view.printSize"), {onCanvas([](CanvasWidget* c) {
             c->zoomTo(72.0 / std::max(1.0, c->session()->doc().resolution), c->rect().center());
         })}},
        {QStringLiteral("view.fitLayersOnScreen"), {onCanvas([](CanvasWidget* c) { c->fitLayersToWindow(); })}},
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
    h.insert(QStringLiteral("edit.menus"), {[this] { editShortcuts(1); }, false});
    // Texte › Remplacer toutes les polices manquantes : par la police par défaut (règle de PhotoCraft)
    h.insert(QStringLiteral("type.replaceAllMissingFonts"), {[this] {
                 const QString fallback = defaultFontFamily();
                 QMap<std::string, std::string> map;
                 for (const QString& f : missingFonts(currentSession())) map.insert(f.toStdString(), fallback.toStdString());
                 replaceFonts(map, tr("Remplacer toutes les polices manquantes"));
             }});
    // Texte › Résoudre les polices manquantes… : une police installée pour chaque police manquante
    h.insert(QStringLiteral("type.resolveMissingFonts"), {[this] {
                 const QStringList missing = missingFonts(currentSession());
                 if (missing.isEmpty()) return;
                 QDialog dlg(this);
                 dlg.setObjectName(QStringLiteral("resolveFontsDialog"));
                 dlg.setWindowTitle(tr("Résoudre les polices manquantes"));
                 auto* root = new QVBoxLayout(&dlg);
                 root->addWidget(new QLabel(tr("Les polices suivantes sont manquantes. Choisissez une police de remplacement pour chacune.")));
                 auto* grid = new QGridLayout;
                 grid->addWidget(new QLabel(tr("<b>Police manquante</b>")), 0, 0);
                 grid->addWidget(new QLabel(tr("<b>Remplacer par</b>")), 0, 1);
                 std::vector<QFontComboBox*> boxes;
                 for (int r = 0; r < missing.size(); ++r) {
                     grid->addWidget(new QLabel(missing[r]), r + 1, 0);
                     auto* box = new QFontComboBox;
                     box->setObjectName(QStringLiteral("resolveFont%1").arg(r));
                     box->setCurrentFont(QFont(defaultFontFamily()));
                     grid->addWidget(box, r + 1, 1);
                     boxes.push_back(box);
                 }
                 root->addLayout(grid);
                 auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
                 buttons->button(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
                 connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
                 connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
                 root->addWidget(buttons);
                 if (dlg.exec() != QDialog::Accepted) return;
                 QMap<std::string, std::string> map;
                 for (int r = 0; r < missing.size(); ++r) map.insert(missing[r].toStdString(), boxes[size_t(r)]->currentFont().family().toStdString());
                 replaceFonts(map, tr("Remplacer les polices"));
             }});
    // Texte › Enregistrer / Charger les styles de texte par défaut (Photoshop) : les styles de caractères et de
    // paragraphes du document, gardés dans les préférences ; un nouveau document les reçoit
    h.insert(QStringLiteral("type.saveDefaultTypeStyles"), {[this] {
                 Session* s = idleSession();
                 if (!s) return;
                 const std::vector<uint8_t> bytes = img::encodeTextStyles(s->doc().textStyles);
                 QSettings().setValue(QStringLiteral("type/defaultTextStyles"), QByteArray(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size())));
                 updateActions();
             }});
    h.insert(QStringLiteral("type.loadDefaultTypeStyles"), {[this] {
                 const auto d = defaultTextStyles();
                 Session* s = idleSession();
                 if (!d || !s) return;
                 // Les styles par défaut s'ajoutent ; un style du même nom est remplacé et ses calques le suivent
                 s->editTextStyles(
                     [&d](img::Document& doc) {
                         const img::TextStyles before = doc.textStyles;
                         for (const bool paragraph : {false, true})
                             for (const img::TextStyle& st : paragraph ? d->paragraph : d->character) {
                                 if (img::findTextStyle(doc.textStyles, paragraph, st.name)) img::setTextStyle(doc, paragraph, st.name, st);
                                 else (paragraph ? doc.textStyles.paragraph : doc.textStyles.character).push_back(st);
                             }
                         img::TextStyle basic{std::string(), d->basicParagraph};
                         img::setTextStyle(doc, true, std::string(), basic);
                         return !(doc.textStyles == before);
                     },
                     tr("Charger les styles de texte par défaut"));
             }});
    // Texte › Déformer le texte… : sur le calque de texte actif, avec aperçu en direct
    h.insert(QStringLiteral("type.warpText"), {[this] {
                 Session* s = idleSession();
                 const int i = s ? s->doc().active() : -1;
                 if (i < 0 || !s->doc().layer(i).text) return;
                 img::TextContent t = *s->doc().layer(i).text;
                 // Comme Photoshop : pas de déformation d'un texte en faux gras
                 if (t.has(img::TextContent::FauxBold)) {
                     QMessageBox::warning(this, QStringLiteral("Imagine"),
                                          tr("Impossible de terminer votre requête, car le calque de texte utilise un style Faux gras."));
                     return;
                 }
                 const img::TextContent before = t;
                 if (!askWarpText(this, t, [s, i](const img::TextContent& p) { s->setLayerText(i, p); })) {
                     s->cancelText(); // retour au texte d'avant l'aperçu
                     return;
                 }
                 s->setLayerText(i, t);
                 if (t != before) s->commitText(tr("Déformer le texte"));
                 else s->cancelText();
             }});
    // Affichage › Format des pixels : la largeur des pixels du document actif ; Correction : étirés à l'écran
    for (const auto& [id, ratio] : kPixelAspects)
        h.insert(QLatin1String(id), {[this, r = ratio] {
                     if (CanvasWidget* c = currentCanvas()) c->setPixelAspect(r, aspectCorrection_);
                     updateActions();
                 }});
    h.insert(QStringLiteral("view.pixelAspectRatio.custom"), {[this] {
                 CanvasWidget* c = currentCanvas();
                 if (!c) return;
                 QDialog dlg(this);
                 dlg.setObjectName(QStringLiteral("pixelAspectDialog"));
                 dlg.setWindowTitle(tr("Enregistrer le format des pixels"));
                 auto* form = new QFormLayout(&dlg);
                 auto* name = new QLineEdit(tr("Format des pixels personnalisé"));
                 auto* factor = new QDoubleSpinBox;
                 factor->setObjectName(QStringLiteral("pixelAspectFactor"));
                 factor->setRange(0.1, 10);
                 factor->setDecimals(4);
                 factor->setValue(c->pixelAspect());
                 form->addRow(tr("Nom :"), name);
                 form->addRow(tr("Facteur :"), factor);
                 auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
                 buttons->button(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
                 connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
                 connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
                 form->addRow(buttons);
                 if (dlg.exec() != QDialog::Accepted) return;
                 c->setPixelAspect(factor->value(), aspectCorrection_);
                 updateActions();
             }});
    // Format d'épreuve : choisir une épreuve allume aussi Couleurs d'épreuve (règle de PhotoCraft)
    static const std::pair<const char*, img::ProofKind> proofs[] = {
        {"view.proofSetup.workingCmyk", img::ProofKind::WorkingCmyk},
        {"view.proofSetup.workingCyanPlate", img::ProofKind::CyanPlate},
        {"view.proofSetup.workingMagentaPlate", img::ProofKind::MagentaPlate},
        {"view.proofSetup.workingYellowPlate", img::ProofKind::YellowPlate},
        {"view.proofSetup.workingBlackPlate", img::ProofKind::BlackPlate},
        {"view.proofSetup.workingCmyPlate", img::ProofKind::CmyPlate},
        {"view.proofSetup.legacyMacintoshRgb", img::ProofKind::LegacyMacRgb},
        {"view.proofSetup.internetStandardRgb", img::ProofKind::InternetSrgb},
        {"view.proofSetup.monitorRgb", img::ProofKind::MonitorRgb},
        {"view.proofSetup.colorBlindnessProtanopia", img::ProofKind::Protanopia},
        {"view.proofSetup.colorBlindnessDeuteranopia", img::ProofKind::Deuteranopia},
    };
    for (const auto& [id, kind] : proofs)
        h.insert(QLatin1String(id), {[this, kind] {
                     if (CanvasWidget* c = currentCanvas()) c->setProof(kind, true);
                     updateActions();
                 }});
    h.insert(QStringLiteral("view.proofColors"), {[this] {
                 if (CanvasWidget* c = currentCanvas()) c->setProof(c->proofKind(), !c->proofColors());
                 updateActions();
             }});
    h.insert(QStringLiteral("window.arrange.newWindowForDocument"), {[this] {
                 CanvasWidget* c = currentCanvas();
                 if (!c) return;
                 CanvasWidget* view = addCanvas(c->session());
                 view->setViewAngle(c->viewAngle());
                 view->setProof(c->proofKind(), c->proofColors());
                 updateActions();
             }});
    h.insert(QStringLiteral("view.pixelArtPreview"), {[this] {
                 pixelArtPreview_ = !pixelArtPreview_;
                 for (CanvasWidget* c : findChildren<CanvasWidget*>()) c->setPixelArtPreview(pixelArtPreview_);
                 updateActions();
             }});
    h.insert(QStringLiteral("view.patternPreview"), {[this] {
                 patternPreview_ = !patternPreview_;
                 for (CanvasWidget* c : findChildren<CanvasWidget*>()) c->setPatternPreview(patternPreview_);
                 updateActions();
             }});
    h.insert(QStringLiteral("view.flipHorizontal"), {[this] {
                 if (CanvasWidget* c = currentCanvas()) c->setViewFlipped(!c->viewFlipped());
                 updateActions();
             }});
    h.insert(QStringLiteral("view.pixelAspectRatioCorrection"), {[this] {
                 aspectCorrection_ = !aspectCorrection_;
                 for (int i = 0; i < area_->count(); ++i)
                     if (CanvasWidget* c = canvasAt(i)) c->setPixelAspect(c->pixelAspect(), aspectCorrection_);
                 updateActions();
             }});
    // Texte › OpenType : bascules, Chiffres (un choix parmi neuf), Jeux stylistiques
    for (const auto& [id, bit] : kOpenTypeToggles)
        h.insert(QLatin1String(id), {[this, bit] {
                     const bool on = !(tools_.text.openType & bit);
                     changeTextFeatures([bit, on](img::TextContent& t) { t.openType = on ? t.openType | bit : t.openType & ~bit; });
                 }});
    for (int i = 0; i < 9; ++i)
        h.insert(QLatin1String(kNumeralIds[i]), {[this, bits = kNumeralBits[i]] {
                     changeTextFeatures([bits](img::TextContent& t) { t.openType = (t.openType & ~kNumeralMask) | bits; });
                 }});
    for (int n = 0; n < 20; ++n)
        h.insert(QStringLiteral("type.openType.stylisticSets.set%1").arg(n + 1), {[this, bit = 1u << n] {
                     const bool on = !(tools_.text.stylisticSets & bit);
                     changeTextFeatures([bit, on](img::TextContent& t) { t.stylisticSets = on ? t.stylisticSets | bit : t.stylisticSets & ~bit; });
                 }});
    // Fichier › Ouvrir sous… : le fichier lu dans le format choisi, quelle que soit son extension
    h.insert(QStringLiteral("file.openAs"), {[this] {
                 QStringList filters{tr("Imagine (*)")};
                 QStringList formats{QLatin1String(kNativeSuffix)};
                 for (const QByteArray& f : QImageReader::supportedImageFormats()) {
                     filters << QStringLiteral("%1 (*)").arg(QString::fromLatin1(f).toUpper());
                     formats << QString::fromLatin1(f);
                 }
                 QFileDialog dlg(this, tr("Ouvrir sous"), QSettings().value(QStringLiteral("files/lastDir")).toString());
                 dlg.setFileMode(QFileDialog::ExistingFile);
                 dlg.setNameFilters(filters);
                 dlg.setObjectName(QStringLiteral("openAsDialog"));
                 if (dlg.exec() != QDialog::Accepted || dlg.selectedFiles().isEmpty()) return;
                 const qsizetype k = filters.indexOf(dlg.selectedNameFilter());
                 openFile(dlg.selectedFiles().first(), formats.value(k < 0 ? 0 : k));
             },
                                             false});
    // Fichier › Automatisation › Adapter l'image… : l'image ramenée dans une boîte, proportions gardées
    h.insert(QStringLiteral("file.automate.fitImage"), {[this] {
                 Session* s = idleSession();
                 if (!s) return;
                 QDialog dlg(this);
                 dlg.setWindowTitle(tr("Adapter l'image"));
                 auto* form = new QFormLayout(&dlg);
                 auto* box = new QGroupBox(tr("Contrainte dans"));
                 auto* bl = new QFormLayout(box);
                 const QSettings st;
                 const auto field = [&](const char* name, int value) {
                     auto* spin = new QSpinBox;
                     spin->setObjectName(QLatin1String(name));
                     spin->setRange(1, kMaxSide);
                     spin->setSuffix(tr(" pixels"));
                     spin->setValue(value);
                     return spin;
                 };
                 auto* width = field("fitWidth", st.value(QStringLiteral("fitImage/width"), s->doc().width()).toInt());
                 auto* height = field("fitHeight", st.value(QStringLiteral("fitImage/height"), s->doc().height()).toInt());
                 bl->addRow(tr("Largeur :"), width);
                 bl->addRow(tr("Hauteur :"), height);
                 form->addRow(box);
                 auto* noEnlarge = new QCheckBox(tr("Ne pas agrandir"));
                 noEnlarge->setObjectName(QStringLiteral("fitNoEnlarge"));
                 noEnlarge->setChecked(st.value(QStringLiteral("fitImage/noEnlarge"), false).toBool());
                 form->addRow(noEnlarge);
                 auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
                 form->addRow(buttons);
                 connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
                 connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
                 if (dlg.exec() != QDialog::Accepted) return;
                 QSettings out;
                 out.setValue(QStringLiteral("fitImage/width"), width->value());
                 out.setValue(QStringLiteral("fitImage/height"), height->value());
                 out.setValue(QStringLiteral("fitImage/noEnlarge"), noEnlarge->isChecked());
                 const auto [fw, fh] = img::fitSize(s->doc().width(), s->doc().height(), width->value(), height->value(), !noEnlarge->isChecked());
                 if (fw != s->doc().width() || fh != s->doc().height()) s->resizeImage(fw, fh, img::Resample::Bicubic);
             }});
    h.insert(QStringLiteral("file.automate.contactSheetII"), {[this] {
                 ContactSheetDialog dlg(ContactSheetSettings::load(), tabs_->count() > 0, this);
                 if (dlg.exec() != QDialog::Accepted) return;
                 dlg.settings().save();
                 QApplication::setOverrideCursor(Qt::WaitCursor);
                 const int pages = contactSheet(dlg.settings());
                 QApplication::restoreOverrideCursor();
                 if (pages == 0) QMessageBox::information(this, tr("Planche contact II"), tr("Aucune image à placer."));
             },
                                                              false});
    h.insert(QStringLiteral("file.export.pathsToIllustrator"), {[this] {
                 Session* s = idleSession();
                 if (!s) return;
                 // La boîte « Exporter les tracés vers un fichier » de Photoshop, puis l'emplacement du fichier
                 QDialog dlg(this);
                 dlg.setWindowTitle(tr("Exporter les tracés vers un fichier"));
                 auto* form = new QFormLayout(&dlg);
                 auto* which = new QComboBox;
                 which->setObjectName(QStringLiteral("illustratorPath"));
                 which->addItems(illustratorPathChoices());
                 which->setCurrentIndex(1);
                 form->addRow(tr("Tracé :"), which);
                 auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
                 form->addRow(buttons);
                 connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
                 connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
                 if (dlg.exec() != QDialog::Accepted) return;
                 const QString dir = QSettings().value(QStringLiteral("files/lastDir")).toString();
                 const QString file = QFileDialog::getSaveFileName(this, tr("Exporter les tracés vers un fichier"),
                                                                   QDir(dir).filePath(QFileInfo(s->title()).completeBaseName() + QStringLiteral(".ai")),
                                                                   tr("Adobe Illustrator (*.ai)"));
                 if (file.isEmpty()) return;
                 if (!exportPathsToIllustrator(which->currentIndex(), file))
                     QMessageBox::warning(this, tr("Imagine"), tr("Impossible d'enregistrer « %1 ».").arg(QFileInfo(file).fileName()));
             }});
    h.insert(QStringLiteral("file.export.colorLookupTables"), {[this] {
                 Session* s = idleSession();
                 if (!s || img::lutLayers(s->doc()).empty()) return;
                 // La boîte de Photoshop : description, copyright, points de grille, formats
                 QDialog dlg(this);
                 dlg.setWindowTitle(tr("Exporter les tables de correspondance des couleurs"));
                 auto* form = new QFormLayout(&dlg);
                 auto* description = new QLineEdit(QFileInfo(s->title()).completeBaseName());
                 auto* copyright = new QLineEdit(QSettings().value(QStringLiteral("lut/copyright")).toString());
                 form->addRow(tr("Description :"), description);
                 form->addRow(tr("Copyright :"), copyright);
                 auto* quality = new QGroupBox(tr("Qualité"));
                 auto* ql = new QFormLayout(quality);
                 auto* grid = new QSpinBox;
                 grid->setRange(2, 256);
                 grid->setValue(QSettings().value(QStringLiteral("lut/grid"), 32).toInt());
                 ql->addRow(tr("Points de grille :"), grid);
                 form->addRow(quality);
                 auto* formats = new QGroupBox(tr("Formats"));
                 auto* fl = new QHBoxLayout(formats);
                 for (const QString& f : {QStringLiteral("3DL"), QStringLiteral("CUBE"), QStringLiteral("CSP"), tr("Profil ICC")}) {
                     auto* box = new QCheckBox(f);
                     box->setChecked(f == QLatin1String("CUBE"));
                     box->setEnabled(false); // .CUBE seulement, comme PhotoCraft
                     fl->addWidget(box);
                 }
                 form->addRow(formats);
                 auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
                 form->addRow(buttons);
                 connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
                 connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
                 if (dlg.exec() != QDialog::Accepted) return;
                 QSettings().setValue(QStringLiteral("lut/copyright"), copyright->text());
                 QSettings().setValue(QStringLiteral("lut/grid"), grid->value());
                 const QString dir = QSettings().value(QStringLiteral("files/lastDir")).toString();
                 const QString file = QFileDialog::getSaveFileName(this, tr("Exporter les tables de correspondance des couleurs"),
                                                                   QDir(dir).filePath(description->text() + QStringLiteral(".CUBE")), tr("CUBE (*.cube *.CUBE)"));
                 if (file.isEmpty()) return;
                 QApplication::setOverrideCursor(Qt::WaitCursor);
                 const bool ok = exportColorLookup(file, grid->value(), description->text(), copyright->text());
                 QApplication::restoreOverrideCursor();
                 if (!ok) QMessageBox::warning(this, tr("Imagine"), tr("Impossible d'enregistrer « %1 ».").arg(QFileInfo(file).fileName()));
             }});
    h.insert(QStringLiteral("edit.toolbar"), {[this] {
                 ToolbarDialog dlg(toolBox_->toolbarLayout(), this);
                 if (dlg.exec() == QDialog::Accepted) setToolbarLayout(dlg.toolbarLayout());
             },
                                              false});
    h.insert(QStringLiteral("file.scripts.statistics"), {[this] { loadFilesIntoStackDialog(true); }, false});
    // Fenêtre › Disposition › Faire correspondre
    h.insert(QStringLiteral("window.arrange.matchZoom"), {[this] { matchViews(true, false, false); }});
    h.insert(QStringLiteral("window.arrange.matchLocation"), {[this] { matchViews(false, true, false); }});
    h.insert(QStringLiteral("window.arrange.matchRotation"), {[this] { matchViews(false, false, true); }});
    h.insert(QStringLiteral("window.arrange.matchAll"), {[this] { matchViews(true, true, true); }});
    // Fenêtre › Disposition : mosaïques, onglets, fenêtres flottantes
    for (const auto& [id, layout] : arrangeLayouts())
        h.insert(QLatin1String(id), {[this, layout] {
                                             area_->arrange(layout);
                                             updateActions();
                                         }});
    h.insert(QStringLiteral("window.arrange.floatInWindow"), {[this] {
                 area_->floatDocument(currentCanvas());
                 updateActions();
             }});
    h.insert(QStringLiteral("window.arrange.floatAllInWindows"), {[this] {
                 area_->floatAll();
                 updateActions();
             }});
    h.insert(QStringLiteral("window.arrange.cascade"), {[this] {
                 area_->cascade();
                 updateActions();
             }});
    // Espaces de travail
    h.insert(QStringLiteral("workspace.reset"), {[this] { resetWorkspace(); }, false});
    h.insert(QStringLiteral("workspace.new"), {[this] {
                 // La boîte « Nouvel espace de travail » de Photoshop
                 QDialog dlg(this);
                 dlg.setWindowTitle(tr("Nouvel espace de travail"));
                 auto* form = new QFormLayout(&dlg);
                 auto* name = new QLineEdit(tr("Espace de travail %1").arg(customWorkspaces().size() + 1));
                 name->setObjectName(QStringLiteral("workspaceName"));
                 name->selectAll();
                 form->addRow(tr("Nom :"), name);
                 auto* capture = new QGroupBox(tr("Capturer"));
                 auto* cl = new QVBoxLayout(capture);
                 auto* note = new QLabel(tr("Les positions des panneaux seront enregistrées dans cet espace de travail.\n"
                                            "Les raccourcis clavier, les menus et la barre d'outils sont facultatifs."));
                 note->setWordWrap(true);
                 cl->addWidget(note);
                 for (const QString& label : {tr("Raccourcis clavier"), tr("Menus"), tr("Barre d'outils")}) {
                     auto* box = new QCheckBox(label);
                     box->setEnabled(false); // pas encore fait : seule la disposition des panneaux est gardée
                     cl->addWidget(box);
                 }
                 form->addRow(capture);
                 auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
                 buttons->button(QDialogButtonBox::Ok)->setText(tr("Enregistrer"));
                 form->addRow(buttons);
                 connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
                 connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
                 connect(name, &QLineEdit::textChanged, buttons, [buttons](const QString& t) { buttons->button(QDialogButtonBox::Ok)->setEnabled(!t.trimmed().isEmpty()); });
                 if (dlg.exec() != QDialog::Accepted) return;
                 const QString n = name->text().trimmed();
                 if (customWorkspaces().contains(n) &&
                     QMessageBox::question(this, tr("Imagine"), tr("Un espace de travail nommé « %1 » existe déjà. Voulez-vous le remplacer ?").arg(n)) != QMessageBox::Yes)
                     return;
                 newWorkspace(n);
             },
                                                  false});
    h.insert(QStringLiteral("workspace.delete"), {[this] {
                 QStringList names = customWorkspaces();
                 if (workspace_.startsWith(QLatin1String("custom:"))) names.removeAll(workspace_.mid(7)); // pas l'espace actif
                 if (names.isEmpty()) return;
                 QDialog dlg(this);
                 dlg.setWindowTitle(tr("Supprimer l'espace de travail"));
                 auto* form = new QFormLayout(&dlg);
                 auto* list = new QComboBox;
                 list->setObjectName(QStringLiteral("workspaceList"));
                 list->addItems(names);
                 form->addRow(tr("Espace de travail :"), list);
                 auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
                 buttons->button(QDialogButtonBox::Ok)->setText(tr("Supprimer"));
                 form->addRow(buttons);
                 connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
                 connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
                 if (dlg.exec() != QDialog::Accepted) return;
                 const QString n = list->currentText();
                 if (QMessageBox::question(this, tr("Imagine"), tr("Supprimer l'espace de travail « %1 » ?").arg(n)) == QMessageBox::Yes) deleteWorkspace(n);
             },
                                                     false});
    // Image › Analyse
    h.insert(QStringLiteral("image.analysis.setMeasurementScale.default"), {[this] {
                 if (Session* s = idleSession()) s->setMeasurementScale({}, tr("Échelle de mesure par défaut"));
                 updateStatus();
             }});
    h.insert(QStringLiteral("image.analysis.setMeasurementScale.custom"), {[this] {
                 Session* s = idleSession();
                 if (!s) return;
                 if (const auto m = askMeasurementScale(this, s->doc().scale)) s->setMeasurementScale(*m, tr("Échelle de mesure personnalisée"));
                 updateStatus();
             }});
    h.insert(QStringLiteral("image.analysis.selectDataPoints"), {[this] {
                 if (!askDataPoints(this, measureLog_.dataPoints)) return;
                 QStringList keys;
                 for (int k = 0; k < img::kDataPointCount; ++k)
                     if (measureLog_.dataPoints[static_cast<size_t>(k)]) keys << QLatin1String(img::dataPointKey(static_cast<img::DataPoint>(k)));
                 QSettings().setValue(QStringLiteral("analysis/dataPoints"), keys);
             },
                                                              false});
    h.insert(QStringLiteral("image.analysis.recordMeasurements"), {[this] { recordMeasurements(); }});
    h.insert(QStringLiteral("image.analysis.placeScaleMarker"), {[this] {
                 Session* s = idleSession();
                 if (!s) return;
                 static ScaleMarkerOptions last;
                 last.length = 0; // longueur proposée d'après l'image, comme dans Photoshop
                 const auto o = askScaleMarker(this, s->doc(), last);
                 if (!o) return;
                 last = *o;
                 const img::Document& d = s->doc();
                 const double fontPx = o->fontSize * d.resolution / 72;
                 const auto bar = img::scaleBarRect(d, o->length, fontPx, o->showText, o->textTop);
                 if (!bar) return;
                 const uint8_t v = o->white ? 255 : 0;
                 std::optional<img::TextContent> label;
                 if (o->showText) {
                     img::TextContent t;
                     t.text = (QLocale().toString(o->length, 'g', 10) + QLatin1Char(' ') + QString::fromStdString(d.scale.units)).toStdString();
                     t.family = o->family.toStdString();
                     t.size = static_cast<float>(fontPx);
                     t.color = {v / 255.f, v / 255.f, v / 255.f};
                     // Ligne de base sous la barre (ou au-dessus), au bord gauche de la barre (règle de PhotoCraft)
                     t.m[4] = bar->x;
                     t.m[5] = o->textTop ? bar->y - fontPx * 0.3 : bar->bottom() + fontPx;
                     label = t;
                 }
                 s->placeScaleMarker(*bar, {v, v, v, 255}, label);
             }});
    return h;
}

// ---------------------------------------------------------------- espaces de travail

namespace {
// Panneaux de chaque espace prédéfini, par groupe (règle de PhotoCraft) ; les autres groupes sont fermés
QStringList workspaceGroups(const QString& id)
{
    if (id == QLatin1String("photography")) return {QStringLiteral("navigator"), QStringLiteral("history"), QStringLiteral("properties"), QStringLiteral("layers")};
    if (id == QLatin1String("painting")) return {QStringLiteral("color"), QStringLiteral("layers")};
    if (id == QLatin1String("graphicAndWeb")) return {QStringLiteral("properties"), QStringLiteral("character"), QStringLiteral("layers")};
    if (id == QLatin1String("pixelArt")) return {QStringLiteral("color"), QStringLiteral("navigator"), QStringLiteral("layers")};
    if (id == QLatin1String("motion")) return {QStringLiteral("properties"), QStringLiteral("layers")};
    return {QStringLiteral("color"), QStringLiteral("properties"), QStringLiteral("layers"), QStringLiteral("navigator"), QStringLiteral("history"), QStringLiteral("brushes")};
}

} // namespace

int MainWindow::contactSheet(const ContactSheetSettings& st)
{
    std::vector<ContactSheetSource> sources;
    if (st.source == 0) {
        for (int i = 0; i < tabs_->count(); ++i)
            if (auto* c = canvasAt(i)) {
                const img::Document copy = c->session()->doc();
                sources.push_back({c->session()->title(), QString(), [copy](img::Document& d) {
                                       d = copy;
                                       return true;
                                   }});
            }
    } else {
        const QStringList files = st.source == 1 ? (st.folder.isEmpty() ? QStringList() : processorFolderFiles(st.folder, st.subfolders)) : st.files;
        for (const QString& path : files) {
            const QFileInfo f(path);
            sources.push_back({f.completeBaseName(), f.absolutePath(), [this, path](img::Document& d) { return readDocument(path, d); }});
        }
    }
    QStringList errors;
    std::vector<img::Document> pages = makeContactSheets(sources, st, &errors);
    int n = 0;
    for (img::Document& page : pages) {
        auto* session = new Session(std::move(page), tr("Planche contact II"));
        session->setUntitledName(QStringLiteral("ContactSheet-%1").arg(++n, 3, 10, QLatin1Char('0')));
        addCanvas(session);
    }
    return n;
}

void MainWindow::matchViews(bool zoom, bool location, bool rotation)
{
    CanvasWidget* src = currentCanvas();
    if (!src) return;
    const QSize srcSize(src->session()->doc().width(), src->session()->doc().height());
    const QPointF srcCenter = src->toDoc(QPointF(src->rect().center()));
    for (int i = 0; i < tabs_->count(); ++i) {
        auto* c = canvasAt(i);
        if (!c || c == src) continue;
        if (zoom) c->zoomTo(src->zoom(), QPointF(c->rect().center()));
        if (location) {
            // Le même point relatif : le centre de la vue mis à l'échelle de chaque document
            const QSize size(c->session()->doc().width(), c->session()->doc().height());
            const auto axis = [](double center, int from, int to) { return from == to || from == 0 || to == 0 ? center : center / from * to; };
            c->centerOn({axis(srcCenter.x(), srcSize.width(), size.width()), axis(srcCenter.y(), srcSize.height(), size.height())});
        }
        if (rotation) c->setViewAngle(src->viewAngle());
    }
}

void MainWindow::fitWindowToZoom(CanvasWidget* canvas)
{
    QWidget* top = canvas->window();
    if (top == this || !top->isVisible()) return; // onglet de la fenêtre principale : comme Photoshop, rien ne change
    const img::Document& doc = canvas->session()->doc();
    const QSize want(static_cast<int>(std::ceil(doc.width() * canvas->zoom())), static_cast<int>(std::ceil(doc.height() * canvas->zoom())));
    QSize size = top->size() + (want - canvas->size());
    if (QScreen* screen = top->screen()) size = size.boundedTo(screen->availableGeometry().size());
    top->resize(size.expandedTo(top->minimumSizeHint()).expandedTo(QSize(200, 150)));
    // La vue prend sa nouvelle taille un peu plus tard : l'image y est alors recentrée
    QTimer::singleShot(50, canvas, [canvas] {
        const img::Document& d = canvas->session()->doc();
        canvas->centerOn(QPointF(d.width() / 2.0, d.height() / 2.0));
    });
}

QString MainWindow::workspaceTitle(const QString& id) const
{
    if (id.startsWith(QLatin1String("custom:"))) return id.mid(7);
    if (QAction* a = commands_.value(QStringLiteral("window.workspace.") + id)) return a->text().remove(QLatin1Char('&'));
    return id;
}

QStringList MainWindow::shownIconPanels() const { return panelIcons_->shown(); }

QVariantList MainWindow::captureWorkspace() const { return {dm_->saveState(), panelIcons_->shown()}; }

void MainWindow::applyWorkspaceState(const QVariantList& state)
{
    if (state.size() < 2) return;
    panelIcons_->close();
    dm_->restoreState(state[0].toByteArray());
    syncIconPanels();
    panelIcons_->setShown(state[1].toStringList());
    fitIconColumn();
}

void MainWindow::applyWorkspacePreset(const QString& id)
{
    // La disposition « Les indispensables », puis les groupes que l'espace ne montre pas fermés
    panelIcons_->close();
    dm_->restoreState(defaultDocks_);
    syncIconPanels();
    const QStringList groups = workspaceGroups(id);
    const std::pair<const char*, std::initializer_list<const char*>> docked[] = {
        {"color", {"color", "swatches", "gradients", "patterns"}}, {"properties", {"properties", "adjustments"}}, {"layers", {"layers", "channels", "paths"}}};
    for (const auto& [group, panels] : docked)
        if (!groups.contains(QLatin1String(group)))
            for (const char* p : panels) docks_[QLatin1String(p)]->toggleView(false);
    QStringList icons;
    for (const char* g : {"navigator", "history", "brushes"})
        if (groups.contains(QLatin1String(g))) icons << QLatin1String(g);
    panelIcons_->setShown(icons);
    iconsDock_->toggleView(!icons.isEmpty());
    fitIconColumn();
}

void MainWindow::applyWorkspace(const QString& id)
{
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
    modified[workspace_] = captureWorkspace();
    s.setValue(QStringLiteral("workspace/modified"), modified);
}

void MainWindow::selectWorkspace(const QString& id)
{
    if (!kBuiltinWorkspaces.contains(id) && !(id.startsWith(QLatin1String("custom:")) && customWorkspaces().contains(id.mid(7)))) return;
    if (id != workspace_) {
        storeWorkspaceChanges(); // Photoshop garde les changements d'un espace jusqu'à Réinitialiser
        workspace_ = id;
        QSettings().setValue(QStringLiteral("workspace/current"), id);
        applyWorkspace(id);
    }
    refreshWorkspaceMenu();
}

void MainWindow::resetWorkspace()
{
    QSettings s;
    QVariantMap modified = s.value(QStringLiteral("workspace/modified")).toMap();
    modified.remove(workspace_);
    s.setValue(QStringLiteral("workspace/modified"), modified);
    applyWorkspace(workspace_);
}

QStringList MainWindow::customWorkspaces() const { return QSettings().value(QStringLiteral("workspace/custom")).toStringList(); }

void MainWindow::newWorkspace(const QString& name)
{
    QSettings s;
    QStringList names = customWorkspaces();
    if (!names.contains(name)) names << name;
    s.setValue(QStringLiteral("workspace/custom"), names);
    QVariantMap saved = s.value(QStringLiteral("workspace/saved")).toMap();
    saved[name] = captureWorkspace();
    s.setValue(QStringLiteral("workspace/saved"), saved);
    // Le nouvel espace devient l'espace actif, sans modification
    QVariantMap modified = s.value(QStringLiteral("workspace/modified")).toMap();
    modified.remove(QStringLiteral("custom:") + name);
    s.setValue(QStringLiteral("workspace/modified"), modified);
    workspace_ = QStringLiteral("custom:") + name;
    s.setValue(QStringLiteral("workspace/current"), workspace_);
    refreshWorkspaceMenu();
}

bool MainWindow::deleteWorkspace(const QString& name)
{
    QStringList names = customWorkspaces();
    if (!names.contains(name) || workspace_ == QStringLiteral("custom:") + name) return false; // pas l'espace actif
    names.removeAll(name);
    QSettings s;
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
    dm_->lockDockWidgetFeaturesGlobally(locked ? ads::CDockWidget::GloballyLockableFeatures : ads::CDockWidget::NoDockWidgetFeatures);
    panelIcons_->setDragEnabled(!locked);
    QSettings().setValue(QStringLiteral("workspace/locked"), locked);
    if (QAction* a = commands_.value(QStringLiteral("workspace.lock"))) a->setChecked(locked);
}

// Coche l'espace actif, met son nom dans « Réinitialiser », place les espaces de l'utilisateur après les prédéfinis
void MainWindow::refreshWorkspaceMenu()
{
    QAction* last = commands_.value(QStringLiteral("window.workspace.motion"));
    if (!last) return;
    QMenu* menu = nullptr; // le sous-menu Espace de travail, où l'action est placée
    for (QObject* o : last->associatedObjects())
        if (auto* m = qobject_cast<QMenu*>(o)) menu = m;
    QStringList present;
    for (QAction* a : customWorkspaceActions_) present << a->text();
    if (menu && present != customWorkspaces()) {
        // Reconstruits seulement si la liste change ; supprimés plus tard, l'un d'eux peut être en cours de déclenchement
        for (QAction* a : customWorkspaceActions_) {
            menu->removeAction(a);
            a->setActionGroup(nullptr);
            a->deleteLater();
        }
        customWorkspaceActions_.clear();
        const QList<QAction*> all = menu->actions();
        QAction* before = all.value(static_cast<int>(all.indexOf(last)) + 1);
        for (const QString& name : customWorkspaces()) {
            auto* a = new QAction(name, menu);
            a->setCheckable(true);
            a->setActionGroup(workspaceGroup_);
            const QString id = QStringLiteral("custom:") + name;
            connect(a, &QAction::triggered, this, [this, id] { selectWorkspace(id); });
            menu->insertAction(before, a);
            customWorkspaceActions_ << a;
        }
    }
    for (const QString& id : kBuiltinWorkspaces)
        if (QAction* a = commands_.value(QStringLiteral("window.workspace.") + id)) a->setChecked(id == workspace_);
    for (QAction* a : customWorkspaceActions_) a->setChecked(QStringLiteral("custom:") + a->text() == workspace_);
    if (QAction* reset = commands_.value(QStringLiteral("workspace.reset"))) reset->setText(tr("Réinitialiser %1").arg(workspaceTitle(workspace_)));
    if (QAction* del = commands_.value(QStringLiteral("workspace.delete"))) {
        QStringList names = customWorkspaces();
        if (workspace_.startsWith(QLatin1String("custom:"))) names.removeAll(workspace_.mid(7));
        del->setEnabled(!names.isEmpty());
    }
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
    QHash<QString, QAction*> panels{
        {QStringLiteral("window.panel.color"), docks_[QStringLiteral("color")]->toggleViewAction()},
        {QStringLiteral("window.panel.swatches"), docks_[QStringLiteral("swatches")]->toggleViewAction()},
        {QStringLiteral("window.panel.gradients"), docks_[QStringLiteral("gradients")]->toggleViewAction()},
        {QStringLiteral("window.panel.patterns"), docks_[QStringLiteral("patterns")]->toggleViewAction()},
        {QStringLiteral("window.panel.properties"), docks_[QStringLiteral("properties")]->toggleViewAction()},
        {QStringLiteral("window.panel.adjustments"), docks_[QStringLiteral("adjustments")]->toggleViewAction()},
        {QStringLiteral("window.panel.layers"), docks_[QStringLiteral("layers")]->toggleViewAction()},
        {QStringLiteral("window.panel.channels"), docks_[QStringLiteral("channels")]->toggleViewAction()},
        {QStringLiteral("window.panel.paths"), docks_[QStringLiteral("paths")]->toggleViewAction()},
        {QStringLiteral("window.panel.notes"), docks_[QStringLiteral("notes")]->toggleViewAction()},
        {QStringLiteral("window.panel.character"), docks_[QStringLiteral("character")]->toggleViewAction()},
        {QStringLiteral("window.panel.paragraph"), docks_[QStringLiteral("paragraph")]->toggleViewAction()},
        {QStringLiteral("window.panel.glyphs"), docks_[QStringLiteral("glyphs")]->toggleViewAction()},
        {QStringLiteral("window.panel.characterStyles"), docks_[QStringLiteral("characterStyles")]->toggleViewAction()},
        {QStringLiteral("window.panel.paragraphStyles"), docks_[QStringLiteral("paragraphStyles")]->toggleViewAction()},
        {QStringLiteral("window.panel.measurementLog"), docks_[QStringLiteral("measurementLog")]->toggleViewAction()},
        {QStringLiteral("window.panel.shapes"), docks_[QStringLiteral("shapes")]->toggleViewAction()},
        {QStringLiteral("window.panel.cloneSource"), docks_[QStringLiteral("cloneSource")]->toggleViewAction()},
        {QStringLiteral("window.panel.toolPresets"), docks_[QStringLiteral("toolPresets")]->toggleViewAction()},
        {QStringLiteral("window.panel.modifierKeys"), docks_[QStringLiteral("modifierKeys")]->toggleViewAction()},
        {QStringLiteral("window.panel.styles"), docks_[QStringLiteral("styles")]->toggleViewAction()},
        {QStringLiteral("window.panel.options"), optionsBar_->toggleViewAction()},
        {QStringLiteral("window.panel.contextualTaskBar"), [this] {
             // Fenêtre › Barre des tâches contextuelle : cochée par défaut, retenue d'un lancement à l'autre
             auto* a = new QAction(this);
             a->setCheckable(true);
             a->setChecked(QSettings().value(QStringLiteral("taskBar/shown"), true).toBool());
             connect(a, &QAction::toggled, this, [this](bool on) {
                 QSettings().setValue(QStringLiteral("taskBar/shown"), on);
                 updateTypeTaskBar();
             });
             return a;
         }()},
        {QStringLiteral("window.panel.tools"), toolBox_->toggleViewAction()},
    };

    // Affichage › Afficher › Comptage : montre ou cache les repères de l'outil Comptage dans toutes les vues
    {
        auto* a = new QAction(this);
        a->setCheckable(true);
        a->setChecked(true);
        connect(a, &QAction::toggled, this, [this](bool on) {
            showCounts_ = on;
            for (CanvasWidget* c : findChildren<CanvasWidget*>()) c->setShowCounts(on);
        });
        panels.insert(QStringLiteral("view.show.count"), a);
    }
    {
        auto* a = new QAction(this);
        a->setCheckable(true);
        a->setChecked(true);
        connect(a, &QAction::toggled, this, [this](bool on) {
            showNotes_ = on;
            for (CanvasWidget* c : findChildren<CanvasWidget*>()) c->setShowNotes(on);
        });
        panels.insert(QStringLiteral("view.show.notes"), a);
    }
    // Affichage › Afficher › Filet : le maillage de la déformation de la marionnette, la même chose que la case
    // « Afficher le maillage » de sa barre d'options (réglage retenu)
    {
        auto* a = new QAction(this);
        a->setCheckable(true);
        a->setChecked(QSettings().value(QStringLiteral("puppet/showMesh"), true).toBool());
        connect(a, &QAction::toggled, this, [this](bool on) {
            QSettings().setValue(QStringLiteral("puppet/showMesh"), on);
            if (tools_.transform.puppet && tools_.transform.puppet->showMesh != on) {
                tools_.transform.puppet->showMesh = on;
                if (CanvasWidget* c = currentCanvas()) c->puppetOptionsChanged();
            }
        });
        panels.insert(QStringLiteral("view.show.mesh"), a);
    }
    // Affichage › Afficher › Modifier les épingles : les épingles de la Galerie d'effets de flou (réglage retenu)
    {
        auto* a = new QAction(this);
        a->setCheckable(true);
        a->setChecked(QSettings().value(QStringLiteral("view/editPins"), true).toBool());
        connect(a, &QAction::toggled, this, [](bool on) { QSettings().setValue(QStringLiteral("view/editPins"), on); });
        panels.insert(QStringLiteral("view.show.editPins"), a);
    }
    // Affichage › Extras, Règles, Afficher › Grille / Repères, Verrouiller les repères, Magnétisme et ses cibles :
    // cases à cocher, appliquées à toutes les vues par applyExtras()
    {
        const auto toggle = [&](const char* id, bool* flag) {
            auto* a = new QAction(this);
            a->setCheckable(true);
            a->setChecked(*flag);
            connect(a, &QAction::toggled, this, [this, flag](bool on) {
                *flag = on;
                applyExtras();
            });
            panels.insert(QLatin1String(id), a);
        };
        toggle("view.extras", &extrasOn_);
        toggle("view.rulers", &viewExtras_.rulers);
        toggle("view.show.grid", &viewExtras_.grid);
        toggle("view.show.guides", &viewExtras_.guides);
        toggle("view.show.canvasGuides", &canvasGuides_);
        toggle("view.show.artboardGuides", &artboardGuides_);
        toggle("view.lockGuides", &viewExtras_.lockGuides);
        toggle("view.snap", &viewExtras_.snap);
        toggle("view.snapTo.guides", &viewExtras_.snapGuides);
        toggle("view.snapTo.grid", &viewExtras_.snapGrid);
        toggle("view.snapTo.layers", &viewExtras_.snapLayers);
        toggle("view.snapTo.slices", &viewExtras_.snapSlices);
        toggle("view.snapTo.documentBounds", &viewExtras_.snapBounds);
        toggle("view.show.pixelGrid", &viewExtras_.pixelGrid);
        toggle("view.show.selectionEdges", &viewExtras_.selectionEdges);
        toggle("view.show.layerEdges", &viewExtras_.layerEdges);
        toggle("view.show.smartGuides", &viewExtras_.smartGuides);
        toggle("view.show.artboardNames", &viewExtras_.artboardNames);
    }
    // Affichage › Afficher › Tranches
    {
        auto* a = new QAction(this);
        a->setCheckable(true);
        a->setChecked(true);
        connect(a, &QAction::toggled, this, [this](bool on) {
            showSlices_ = on;
            for (CanvasWidget* c : findChildren<CanvasWidget*>()) c->setShowSlices(on);
        });
        panels.insert(QStringLiteral("view.show.slices"), a);
    }
    // Affichage › Verrouiller les tranches (pour le document actif)
    {
        auto* a = new QAction(this);
        a->setCheckable(true);
        connect(a, &QAction::triggered, this, [this](bool on) {
            if (Session* s = currentSession()) s->setSlicesLocked(on);
            if (CanvasWidget* c = currentCanvas()) c->update();
        });
        panels.insert(QStringLiteral("view.lockSlices"), a);
    }
    {
        auto* a = new QAction(this);
        a->setCheckable(true);
        a->setChecked(true);
        connect(a, &QAction::toggled, this, [this](bool on) {
            showTargetPath_ = on;
            for (CanvasWidget* c : findChildren<CanvasWidget*>()) c->setShowTargetPath(on);
        });
        panels.insert(QStringLiteral("view.show.targetPath"), a);
    }

    // Calque › Objets dynamiques › Mode d'empilement : un choix coché, celui de l'objet actif
    {
        int mode = -1;
        for (const char* id : {"layer.smartObjects.stackMode.none", "layer.smartObjects.stackMode.entropy", "layer.smartObjects.stackMode.kurtosis",
                               "layer.smartObjects.stackMode.maximum", "layer.smartObjects.stackMode.mean", "layer.smartObjects.stackMode.median",
                               "layer.smartObjects.stackMode.minimum", "layer.smartObjects.stackMode.range", "layer.smartObjects.stackMode.skewness",
                               "layer.smartObjects.stackMode.standardDeviation", "layer.smartObjects.stackMode.summation",
                               "layer.smartObjects.stackMode.variance"}) {
            auto* a = new QAction(this);
            a->setCheckable(true);
            connect(a, &QAction::triggered, this, [this, mode] { setSmartStackMode(mode); });
            panels.insert(QLatin1String(id), a);
            ++mode;
        }
    }
    // Affichage › Mode d'affichage : trois choix cochés, un seul à la fois
    {
        int mode = 0;
        for (const char* id : {"view.screenMode.standard", "view.screenMode.fullScreenWithMenuBar", "view.screenMode.fullScreen"}) {
            auto* a = new QAction(this);
            a->setCheckable(true);
            a->setChecked(mode == 0);
            connect(a, &QAction::triggered, this, [this, a, mode] {
                setScreenMode(mode);
                a->setChecked(screenMode_ == mode);
            });
            panels.insert(QLatin1String(id), a);
            ++mode;
        }
    }

    // Fenêtre › Espace de travail : un espace coché à la fois ; Verrouiller, coché
    workspaceGroup_ = new QActionGroup(this);
    for (const QString& id : kBuiltinWorkspaces) {
        auto* a = new QAction(this);
        a->setCheckable(true);
        a->setActionGroup(workspaceGroup_);
        connect(a, &QAction::triggered, this, [this, id] { selectWorkspace(id); });
        panels.insert(QStringLiteral("window.workspace.") + id, a);
    }
    {
        auto* a = new QAction(this);
        a->setCheckable(true);
        connect(a, &QAction::triggered, this, [this](bool on) { setWorkspaceLocked(on); });
        panels.insert(QStringLiteral("workspace.lock"), a);
    }

    // Panneaux réduits en icônes : la commande ouvre ou referme leur volet
    for (const char* id : {"navigator", "histogram", "info", "history", "actions", "layerComps", "brushes", "brushSettings"}) {
        auto* a = new QAction(this);
        a->setCheckable(true);
        const QString panel = QLatin1String(id);
        // Sorti de la colonne : la commande montre le panneau, ou le ferme s'il est déjà devant (il revient alors
        // dans la colonne)
        connect(a, &QAction::triggered, this, [this, panel] {
            ads::CDockWidget* d = docks_.value(panel);
            if (!panelIcons_->isDetached(panel) || !d) {
                // Dans la colonne : son icône reparaît si son groupe ou la colonne étaient masqués, puis le volet
                // s'ouvre à côté d'elle (PhotoCraft : le panneau d'une colonne d'icônes s'ouvre dans son volet)
                if (!panelIcons_->isRevealed(panel) || iconsDock_->isClosed()) {
                    panelIcons_->reveal(panel);
                    iconsDock_->toggleView(true);
                    fitIconColumn();
                    panelIcons_->open(panel);
                } else {
                    panelIcons_->toggle(panel);
                }
            } else if (d->isCurrentTab() && d->isVisible()) d->toggleView(false);
            else {
                // Ouvert mais pas à l'écran : sa fenêtre flottante est remontrée, son onglet mis devant
                if (ads::CDockContainerWidget* c = d->dockContainer(); c && c->floatingWidget()) c->floatingWidget()->show();
                d->setAsCurrentTab();
            }
            updateIconPanelAction(panel);
        });
        connect(panelIcons_, &PanelIcons::openChanged, a, [this, panel] { updateIconPanelAction(panel); });
        panels.insert(QStringLiteral("window.panel.") + panel, a);
    }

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
            if (!slot) {
                // Menus qui suivent l'onglet Menus (commandes masquées, colorées)
                slot = new ColorMenu(part, menu ? static_cast<QWidget*>(menu) : static_cast<QWidget*>(menuBar_));
                if (menu) menu->addMenu(slot);
                else menuBar_->addMenu(slot);
            }
            menu = slot;
        }
        return menu;
    };

    for (const MenuEntry& e : kMenus) {
        QMenu* menu = menuFor(e.path());
        if (qstrcmp(e.label(), "---") == 0) {
            menu->addSeparator();
            continue;
        }
        const QString id = QLatin1String(e.id), label = QString::fromUtf8(e.label());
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
        commandRuns_.insert(id, h->run);
        setCommandKeys(id, keys);
        const bool filterCommand = id.startsWith(QLatin1String("filter.")) && id != QLatin1String("filter.lastFilter") &&
                                   id != QLatin1String("filter.convertForSmartFilters");
        const bool keepsTransform = id.startsWith(QLatin1String("view.")) || id == QLatin1String("edit.freeTransform") ||
                                    id == QLatin1String("edit.transform.scale") || id == QLatin1String("edit.transform.rotate") ||
                                    id == QLatin1String("edit.transform.skew") || id == QLatin1String("edit.transform.distort") ||
                                    id == QLatin1String("edit.transform.perspective") || id.startsWith(QLatin1String("edit.transform.splitWarp")) ||
                                    id == QLatin1String("edit.transform.warp") || id == QLatin1String("edit.transform.removeWarpSplit");
        const bool id_keeps_text = id.startsWith(QLatin1String("view.")) || id.startsWith(QLatin1String("type.antiAlias.")) || id.startsWith(QLatin1String("window.")) ||
                                   id.startsWith(QLatin1String("type.openType.")) ||
                                   id == QLatin1String("type.pasteLoremIpsum");
        const bool recordable = actionRecordable(id);
        connect(a, &QAction::triggered, this, [this, a, id, recordable, run = h->run, keepsTransform, id_keeps_text, filterCommand, undo = id == QLatin1String("edit.undo")] {
            // Panneau Actions : la commande est enregistrée (ou seulement relevée par Insérer une commande de menu…)
            const bool announced = recordable && actionsPanel_;
            if (announced && !actionsPanel_->beginCommand(id, actionLabel(a))) return;
            const struct End {
                ActionsPanel* panel;
                ~End()
                {
                    if (panel) panel->endCommand();
                }
            } end{announced ? actionsPanel_ : nullptr};
            CanvasWidget* c = currentCanvas();
            if (c && c->isEditingText() && !id_keeps_text) {
                // Comme dans Photoshop, une commande valide le texte en cours ; Annuler l'abandonne
                if (undo) {
                    c->cancelText();
                    return;
                }
                c->commitText();
            }
            if (c && c->isPuppetWarping() && (undo || id == QLatin1String("edit.redo"))) {
                // Déformation de la marionnette : Annuler et Rétablir reprennent les épingles (Photoshop)
                if (undo) c->puppetUndo();
                else c->puppetRedo();
                return;
            }
            if (c && c->isPerspectiveWarping() && (undo || id == QLatin1String("edit.redo"))) {
                // Déformation de perspective : de même pour les plans
                if (undo) c->perspectiveUndo();
                else c->perspectiveRedo();
                return;
            }
            if (c && c->isTransforming() && !keepsTransform) {
                // Comme dans Photoshop, Annuler pendant la transformation l'abandonne
                if (undo) {
                    c->cancelTransform();
                    return;
                }
                c->commitTransform();
            }
            QElapsedTimer timer;
            timer.start();
            if (filterCommand) runFilterCommand(id, run); // sur un objet dynamique : un filtre dynamique
            else run();
            lastDuration_ = timer.nsecsElapsed() / 1e9; // pour « Durée » de la barre d'état
            if (statusInfo_ == StatusInfo::Timing) updateStatus();
        });
        if (h->needsDocument) documentActions_ << a;
    }

    applyMenuCustomization();
    // Panneau Actions : une étape relance sa commande de menu
    actionsPanel_->runCommand = [this](const QString& id) {
        updateActions();
        QAction* a = commands_.value(id);
        if (!a || !a->isEnabled() || !done_.contains(id)) return false;
        a->trigger();
        return true;
    };
    {
        auto* group = new QActionGroup(this);
        for (const char* id : kFontPreviewIds) {
            QAction* a = commands_[QLatin1String(id)];
            a->setCheckable(true);
            group->addAction(a);
        }
        setFontPreviewSize(QSettings().value(QStringLiteral("type/fontPreview"), 1).toInt());
    }

    // Filtre : les modules externes en bas du menu
    if (QAction* last = commands_.value(QStringLiteral("filter.lastFilter")))
        for (QObject* o : last->associatedObjects())
            if (auto* m = qobject_cast<QMenu*>(o)) filterMenu_ = m;
    if (filterMenu_) connect(filterMenu_, &QMenu::aboutToShow, this, &MainWindow::fillPluginMenu);

    // Fichier › Ouvrir les fichiers récents : rempli à l'ouverture du sous-menu
    if (QAction* clear = commands_.value(QStringLiteral("file.openRecent.clear")))
        for (QObject* o : clear->associatedObjects())
            if (auto* m = qobject_cast<QMenu*>(o)) recentMenu_ = m;
    if (recentMenu_) {
        connect(recentMenu_, &QMenu::aboutToShow, this, &MainWindow::fillRecentMenu);
        fillRecentMenu();
    }

    QMenu* help = menuBar_->addMenu(tr("Aide"));
    help->addAction(tr("A propos d'Imagine…"), this, [this] {
        // Boîte avec l'icône de l'application (papillon)
        QMessageBox box(this);
        box.setObjectName(QStringLiteral("aboutBox"));
        box.setWindowTitle(tr("A propos d'Imagine"));
        // Le papillon bat des ailes : chaque moitié de l'image se replie vers le corps (deux battements, puis une pause)
        const QPixmap butterfly = QIcon(QStringLiteral(":/app/imagine-256.png")).pixmap(96, 96);
        box.setIconPixmap(butterfly);
        std::vector<QPixmap> frames;
        {
            constexpr int kFlap = 14, kRest = 40; // images d'un battement, puis de la pause (à 30 images par seconde)
            const qreal dpr = butterfly.devicePixelRatio();
            const QImage src = butterfly.toImage();
            const int w = src.width(), h = src.height(), half = w / 2;
            for (int k = 0; k < 2 * kFlap + kRest; ++k) {
                const qreal t = k < 2 * kFlap ? static_cast<qreal>(k % kFlap) / kFlap : 0;
                const qreal open = 0.25 + 0.75 * (0.5 + 0.5 * std::cos(2 * M_PI * t)); // 1 : ailes ouvertes
                QImage frame(w, h, QImage::Format_ARGB32_Premultiplied);
                frame.fill(Qt::transparent);
                QPainter p(&frame);
                p.setRenderHint(QPainter::SmoothPixmapTransform);
                const int wing = std::max(1, static_cast<int>(std::lround(half * open)));
                p.drawImage(QRect(half - wing, 0, wing, h), src, QRect(0, 0, half, h));
                p.drawImage(QRect(half, 0, wing, h), src, QRect(half, 0, w - half, h));
                p.end();
                QPixmap px = QPixmap::fromImage(frame);
                px.setDevicePixelRatio(dpr);
                frames.push_back(px);
            }
        }
        auto* wings = new QTimer(&box);
        wings->setObjectName(QStringLiteral("aboutWings"));
        wings->setInterval(33);
        connect(wings, &QTimer::timeout, &box, [&box, frames, k = size_t(0)]() mutable {
            k = (k + 1) % frames.size();
            box.setIconPixmap(frames[k]);
        });
        wings->start();
        box.setTextFormat(Qt::RichText);
        box.setText(tr("<p><b>Imagine %1</b></p>"
                       "<p>Retouche photo et création d'images, calque par calque.</p>"
                       "<p>Accélération vidéo : %2</p>"
                       "<p>© 2026 Antidote1911<br><a href=\"https://github.com/Antidote1911/imagine\">github.com/Antidote1911/imagine</a></p>"
                       "<p>Merci à PhotoCraft, dont Imagine reprend de nombreuses règles :<br>"
                       "<a href=\"https://github.com/storytold/photocraft\">github.com/storytold/photocraft</a></p>")
                        .arg(QApplication::applicationVersion(),
                             GlView::available() ? tr("activée (%1)").arg(GlView::description().toHtmlEscaped()) : tr("désactivée")));
        if (auto* label = box.findChild<QLabel*>(QStringLiteral("qt_msgbox_label"))) {
            label->setOpenExternalLinks(true);
            label->setTextInteractionFlags(Qt::TextBrowserInteraction);
        }
        box.exec();
    });
#ifdef Q_OS_WIN
    // Mises à jour : seulement la version Windows (sous Linux, le gestionnaire de paquets ou l'AppImage s'en chargent)
    help->addSeparator();
    help->addAction(tr("Rechercher les mises à jour…"), this, [this] { checkForUpdates(true); });
    QAction* autoUpdate = help->addAction(tr("Rechercher les mises à jour au démarrage"));
    autoUpdate->setCheckable(true);
    autoUpdate->setChecked(QSettings().value(QStringLiteral("update/auto"), true).toBool());
    connect(autoUpdate, &QAction::toggled, this, [](bool on) { QSettings().setValue(QStringLiteral("update/auto"), on); });
    // Fichiers remplacés par la mise à jour précédente et archive téléchargée : supprimés une fois redémarré
    updater::removeReplacedFiles(QCoreApplication::applicationDirPath());
    QDir(updater::workDirectory()).removeRecursively();
    // Au plus une vérification par jour, quelques secondes après l'ouverture
    const QDateTime last = QSettings().value(QStringLiteral("update/lastCheck")).toDateTime();
    if (autoUpdate->isChecked() && (!last.isValid() || last.secsTo(QDateTime::currentDateTimeUtc()) > 24 * 3600))
        QTimer::singleShot(5000, this, [this] { checkForUpdates(false); });
#endif
}

void MainWindow::checkForUpdates(bool manual)
{
    auto* checker = new updater::Checker(this);
    connect(checker, &updater::Checker::available, this, [this, checker, manual](const updater::Release& r) {
        checker->deleteLater();
        QSettings().setValue(QStringLiteral("update/lastCheck"), QDateTime::currentDateTimeUtc());
        if (!manual && QSettings().value(QStringLiteral("update/ignored")).toString() == r.version) return;
        QMessageBox box(QMessageBox::Information, tr("Mise à jour"),
                        tr("Imagine %1 est disponible (version installée : %2).").arg(r.version, QCoreApplication::applicationVersion()),
                        QMessageBox::NoButton, this);
        box.setObjectName(QStringLiteral("updateBox"));
        box.setInformativeText(tr("« Installer » télécharge la nouvelle version, remplace celle-ci puis redémarre Imagine."));
        if (!r.notes.isEmpty()) box.setDetailedText(r.notes);
        QAbstractButton* install = box.addButton(tr("Installer"), QMessageBox::AcceptRole);
        QAbstractButton* page = box.addButton(tr("Voir la version"), QMessageBox::HelpRole);
        QAbstractButton* ignore = box.addButton(tr("Ignorer cette version"), QMessageBox::DestructiveRole);
        box.addButton(tr("Plus tard"), QMessageBox::RejectRole);
        box.setDefaultButton(qobject_cast<QPushButton*>(install));
        box.exec();
        if (box.clickedButton() == install) installUpdate(r);
        else if (box.clickedButton() == page) QDesktopServices::openUrl(QUrl(r.pageUrl));
        else if (box.clickedButton() == ignore) QSettings().setValue(QStringLiteral("update/ignored"), r.version);
    });
    connect(checker, &updater::Checker::upToDate, this, [this, checker, manual](const QString& latest) {
        checker->deleteLater();
        QSettings().setValue(QStringLiteral("update/lastCheck"), QDateTime::currentDateTimeUtc());
        if (manual)
            QMessageBox::information(this, tr("Mise à jour"),
                                     tr("Imagine est à jour (version %1, dernière publiée : %2).").arg(QCoreApplication::applicationVersion(), latest));
    });
    connect(checker, &updater::Checker::failed, this, [this, checker, manual](const QString& error) {
        checker->deleteLater();
        if (manual) QMessageBox::warning(this, tr("Mise à jour"), tr("Impossible de vérifier les mises à jour : %1").arg(error));
    });
    checker->check();
}

void MainWindow::installUpdate(const updater::Release& release)
{
    const QString appDir = QCoreApplication::applicationDirPath();
    // Chemin pris avant le remplacement : sous Windows, celui du programme suit son renommage
    const QString exe = QCoreApplication::applicationFilePath();
    QString error;
    // Version installée par l'installateur : le nouvel installateur, lancé en mode silencieux, attend la fermeture
    // d'Imagine, remplace les fichiers et le relance
    if (updater::installedBySetup() && !release.setup.url.isEmpty()) {
        const auto setup = updater::download(release, release.setup, this, &error);
        if (!setup) {
            if (!error.isEmpty()) QMessageBox::warning(this, tr("Mise à jour"), error);
            return;
        }
        if (!close()) return; // fermeture refusée (document non enregistré…) : rien n'est installé
        if (!updater::runSetup(*setup, &error)) QMessageBox::warning(nullptr, tr("Mise à jour"), error);
        QCoreApplication::quit();
        return;
    }
    // Version portable (zip) ; un dossier en lecture seule (Program Files…) : la page de la version à la place
    {
        QFile probe(QDir(appDir).filePath(QStringLiteral(".imagine-write-test")));
        const bool writable = probe.open(QIODevice::WriteOnly);
        probe.remove();
        if (!writable) {
            if (QMessageBox::question(this, tr("Mise à jour"),
                                      tr("Le dossier d'Imagine (%1) est en lecture seule : la mise à jour ne peut pas l'installer. "
                                         "Ouvrir la page de téléchargement ?")
                                          .arg(QDir::toNativeSeparators(appDir))) == QMessageBox::Yes)
                QDesktopServices::openUrl(QUrl(release.pageUrl));
            return;
        }
    }
    const auto zip = updater::download(release, release.zip, this, &error);
    const auto extracted = zip ? updater::extract(*zip, this, &error) : std::nullopt;
    if (!extracted) {
        if (!error.isEmpty()) QMessageBox::warning(this, tr("Mise à jour"), error);
        return;
    }
    if (!updater::replaceInstallation(*extracted, appDir, &error)) {
        QMessageBox::warning(this, tr("Mise à jour"), tr("Installation annulée, rien n'a été modifié : %1").arg(error));
        return;
    }
    QDir(updater::workDirectory()).removeRecursively();
    // Les nouveaux fichiers sont en place ; l'ancien programme continue jusqu'à sa fermeture
    if (!close()) {
        QMessageBox::information(this, tr("Mise à jour"), tr("Imagine %1 est installé : il sera utilisé au prochain démarrage.").arg(release.version));
        return;
    }
    QProcess::startDetached(exe, {}, appDir);
    QCoreApplication::quit();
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
    const ads::CDockWidget* d = docks_.value(name);
    return d ? d->widget() : nullptr;
}

void MainWindow::setTool(Tool tool)
{
    if (!toolInfo(tool).done) return;
    settleTransforms(); // changer d'outil valide la transformation en cours, comme dans Photoshop
    tools_.tool = tool;
    toolBox_->setCurrent(tool);
    if (toolPresetsPanel_ && toolPresetsPanel_->currentOnly()->isChecked()) toolPresetsPanel_->refresh();
    if (statusInfo_ == StatusInfo::CurrentTool) updateStatus();
    if (CanvasWidget* c = currentCanvas()) c->toolChanged();
    syncTextOptions();
    syncShapeOptions();
    optionsBar_->refresh();
    updateTypeTaskBar();
    if (brushSettingsPanel_) brushSettingsPanel_->refresh();
    if (brushesPanel_) brushesPanel_->refresh();
}

void MainWindow::alignLayers(int edge)
{
    Session* s = idleSession();
    QString why;
    if (s && !s->alignLayers(edge, &why) && !why.isEmpty()) QMessageBox::information(this, tr("Imagine"), tr("Impossible d'aligner : %1").arg(why));
}

void MainWindow::distributeLayers(int kind)
{
    Session* s = idleSession();
    QString why;
    if (s && !s->distributeLayers(kind, &why) && !why.isEmpty()) QMessageBox::information(this, tr("Imagine"), tr("Impossible de répartir : %1").arg(why));
}

void MainWindow::newStylePreset()
{
    // Nouveau style d'après le calque actif : ses effets et, au choix, ses options de fusion
    Session* s = idleSession();
    const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
    if (!l || !s->canStyle(s->doc().active())) return;
    img::StylePreset p;
    if (l->style) p.style = *l->style;
    p.blend = l->blend;
    p.fill = l->fillOpacity;
    p.opacity = l->opacity;
    const auto answer = askNewStyle(this, StyleLibrary::instance().nextName(), p);
    if (!answer) return;
    p.name = answer->name.toStdString();
    if (!answer->effects) p.style.items.clear();
    if (!answer->blending) p.blend.reset(), p.fill.reset(), p.opacity.reset();
    StyleLibrary::instance().add(std::move(p));
}

void MainWindow::openLayerStyle(std::optional<img::FxKind> page)
{
    Session* s = idleSession();
    if (!s) return;
    const int i = s->doc().active();
    if (!s->canStyle(i)) return;
    const img::Layer& l = s->doc().layer(i);
    LayerStyleDialog::State start;
    if (l.style) start.style = *l.style;
    start.blend = l.blend;
    start.opacity = (l.opacity * 100 + 127) / 255;
    start.fill = (l.fillOpacity * 100 + 127) / 255;
    start.light = s->doc().light;
    start.advanced = l.advanced;
    const LayerStyleDialog::State before = start;
    const auto apply = [s, i](const LayerStyleDialog::State& st) { s->setStyleState(i, st.style, st.blend, st.opacity, st.fill, st.light, st.advanced); };
    LayerStyleDialog dlg(this, start, page, apply, l.group);
    if (page) dlg.showEffect(*page, true);
    if (dlg.exec() == QDialog::Accepted) {
        apply(dlg.state());
        s->commit(tr("Style de calque"));
    } else {
        apply(before);
    }
}

void MainWindow::applyExtras()
{
    ViewExtras e = viewExtras_;
    e.prefs = prefs_;
    // Extras (Ctrl+H) cache les repères, la grille, les tranches, les annotations, le comptage et le tracé cible
    e.guides = viewExtras_.guides && (canvasGuides_ || artboardGuides_) && extrasOn_;
    e.canvasGuides = canvasGuides_;
    e.artboardGuides = artboardGuides_;
    e.grid = viewExtras_.grid && extrasOn_;
    e.pixelGrid = viewExtras_.pixelGrid && extrasOn_;
    e.selectionEdges = viewExtras_.selectionEdges && extrasOn_;
    e.layerEdges = viewExtras_.layerEdges && extrasOn_;
    e.artboardNames = viewExtras_.artboardNames && extrasOn_;
    for (CanvasWidget* c : findChildren<CanvasWidget*>()) {
        c->setExtras(e);
        c->setShowSlices(showSlices_ && extrasOn_);
        c->setShowNotes(showNotes_ && extrasOn_);
        c->setShowCounts(showCounts_ && extrasOn_);
        c->setShowTargetPath(showTargetPath_ && extrasOn_);
    }
    updateActions();
}

void MainWindow::setSnapTargets(bool on)
{
    // Magnétisme › Tout et Sans : toutes les cibles, ou aucune
    for (const char* id : {"view.snapTo.guides", "view.snapTo.grid", "view.snapTo.layers", "view.snapTo.slices", "view.snapTo.documentBounds"})
        commands_[QLatin1String(id)]->setChecked(on);
}

void MainWindow::editSliceOptions()
{
    Session* s = idleSession();
    if (!s || s->selectedSlices().size() != 1) return;
    const img::Slice* slice = s->slice(s->selectedSlices()[0]);
    if (!slice) return;
    if (const auto next = askSliceOptions(this, *slice, s->docRect().size())) s->setSliceOptions(slice->id, *next);
}

void MainWindow::focusArea()
{
    Session* s = idleSession();
    if (!s) return;
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Zone de mise au point"));
    dlg.setObjectName(QStringLiteral("focusAreaDialog"));
    auto* v = new QVBoxLayout(&dlg);
    // Outils Ajout et Soustraction de zone de mise au point : présents, grisés (pas encore faits)
    {
        auto* row = new QHBoxLayout;
        for (const auto& [icon, tip] : {std::pair{"plus", QT_TR_NOOP("Outil Ajout de zone de mise au point")}, std::pair{"minus", QT_TR_NOOP("Outil Soustraction de zone de mise au point")}}) {
            auto* b = new QToolButton;
            b->setIcon(icons::get(QString::fromLatin1(icon)));
            b->setToolTip(tr(tip));
            b->setEnabled(false);
            row->addWidget(b);
        }
        row->addStretch();
        v->addLayout(row);
    }
    auto* viewBox = new QGroupBox(tr("Affichage"));
    auto* viewForm = new QFormLayout(viewBox);
    auto* viewMode = new QComboBox;
    viewMode->setObjectName(QStringLiteral("focusAreaView"));
    // Les modes d'affichage de Photoshop ; seul « Fourmis en marche » est fait (la sélection sur l'image)
    const QStringList modes{tr("Pellicule (V)"), tr("Fourmis en marche (M)"), tr("Incrustation (O)"), tr("Sur noir (A)"), tr("Sur blanc (T)"),
                            tr("Noir et blanc (K)"), tr("Sur les calques (Y)")};
    viewMode->addItems(modes);
    for (int i = 0; i < modes.size(); ++i)
        if (i != 1) viewMode->setItemData(i, 0, Qt::UserRole - 1);
    viewMode->setCurrentIndex(1);
    auto* preview = new QCheckBox(tr("Aperçu"));
    preview->setObjectName(QStringLiteral("focusAreaPreview"));
    preview->setChecked(true);
    viewForm->addRow(tr("Mode d'affichage :"), viewMode);
    viewForm->addRow(preview);
    v->addWidget(viewBox);

    auto* params = new QGroupBox(tr("Paramètres"));
    auto* pf = new QFormLayout(params);
    // Plage de mise au point : 0 à 7,5 ; Auto prend la valeur moyenne (PhotoCraft : 0,5 de la plage)
    auto* range = new QDoubleSpinBox;
    range->setObjectName(QStringLiteral("focusAreaRange"));
    range->setRange(0, 7.5);
    range->setDecimals(2);
    range->setSingleStep(0.1);
    range->setValue(3.75);
    auto* rangeAuto = new QCheckBox(tr("Auto"));
    rangeAuto->setObjectName(QStringLiteral("focusAreaRangeAuto"));
    rangeAuto->setChecked(true);
    range->setEnabled(false);
    auto* rangeRow = new QHBoxLayout;
    rangeRow->addWidget(range, 1);
    rangeRow->addWidget(rangeAuto);
    pf->addRow(tr("Plage de mise au point :"), rangeRow);
    auto* noise = new QDoubleSpinBox;
    noise->setObjectName(QStringLiteral("focusAreaNoise"));
    noise->setRange(0, 1);
    noise->setDecimals(2);
    noise->setSingleStep(0.05);
    auto* noiseAuto = new QCheckBox(tr("Auto"));
    noiseAuto->setObjectName(QStringLiteral("focusAreaNoiseAuto"));
    noiseAuto->setChecked(true);
    noise->setEnabled(false);
    auto* noiseRow = new QHBoxLayout;
    noiseRow->addWidget(noise, 1);
    noiseRow->addWidget(noiseAuto);
    auto* advanced = new QGroupBox(tr("Avancé"));
    auto* af = new QFormLayout(advanced);
    af->addRow(tr("Bruit d'image :"), noiseRow);
    pf->addRow(advanced);
    v->addWidget(params);

    auto* output = new QGroupBox(tr("Sortie"));
    auto* of = new QFormLayout(output);
    auto* soften = new QCheckBox(tr("Adoucir le contour"));
    soften->setObjectName(QStringLiteral("focusAreaSoften"));
    auto* to = new QComboBox;
    to->setObjectName(QStringLiteral("focusAreaOutput"));
    to->addItems({tr("Sélection"), tr("Masque de fusion"), tr("Nouveau calque"), tr("Nouveau calque avec masque de fusion"), tr("Nouveau document"),
                  tr("Nouveau document avec masque de fusion")});
    // Les sorties qui partent des pixels du calque actif demandent un calque de pixels
    const img::Layer* active = s->doc().activeLayer();
    const bool pixelLayer = active && !active->group && active->hasPixels();
    for (int i = 1; i < 6; ++i)
        if (!pixelLayer || (i == 1 && (active->mask || active->background))) to->setItemData(i, 0, Qt::UserRole - 1);
    to->setCurrentIndex(to->model()->flags(to->model()->index(focusAreaOutput_, 0)) & Qt::ItemIsEnabled ? focusAreaOutput_ : 0);
    of->addRow(soften);
    of->addRow(tr("Sortie vers :"), to);
    v->addWidget(output);

    auto* bottom = new QHBoxLayout;
    auto* refine = new QPushButton(tr("Sélectionner et masquer..."));
    refine->setEnabled(false); // l'espace de travail Sélectionner et masquer n'est pas encore fait
    bottom->addWidget(refine);
    bottom->addStretch();
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    bottom->addWidget(box);
    v->addLayout(bottom);

    const img::Mask before = s->doc().selection();
    std::optional<img::Mask> result;
    const auto compute = [&] {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        result = s->focusAreaMask(static_cast<float>((rangeAuto->isChecked() ? 3.75 : range->value()) / 7.5),
                                  static_cast<float>(noiseAuto->isChecked() ? 0.0 : noise->value()), soften->isChecked());
        QApplication::restoreOverrideCursor();
        // Aperçu : la zone montrée en sélection sur l'image, sans état d'historique
        s->doc().setSelection(preview->isChecked() && result ? *result : before);
        emit s->selectionChanged();
    };
    connect(rangeAuto, &QCheckBox::toggled, range, [range](bool on) { range->setEnabled(!on); });
    connect(noiseAuto, &QCheckBox::toggled, noise, [noise](bool on) { noise->setEnabled(!on); });
    for (QCheckBox* c : {rangeAuto, noiseAuto, soften, preview}) connect(c, &QCheckBox::toggled, &dlg, compute);
    for (QDoubleSpinBox* sp : {range, noise}) connect(sp, &QDoubleSpinBox::valueChanged, &dlg, compute);
    compute();
    const bool ok = dlg.exec() == QDialog::Accepted;
    s->doc().setSelection(before);
    emit s->selectionChanged();
    if (!ok) return;
    focusAreaOutput_ = to->currentIndex();
    if (!result) {
        QMessageBox::information(this, tr("Imagine"), tr("Aucune zone nette n'a été trouvée."));
        return;
    }
    const int out = to->currentIndex();
    if (out == 0) {
        s->selectMask(*result, tr("Zone de mise au point"));
        return;
    }
    if (out >= 4) {
        // Nouveau document : le calque actif seul, découpé par la zone ou masqué par elle
        img::Layer layer = *active;
        layer.background = false;
        layer.locks = 0;
        layer.depth = 0;
        layer.mask = img::maskFromSelection(*result, true);
        layer.vmask.reset();
        if (out == 4) img::applyLayerMask(layer, s->doc().bounds());
        img::Document doc(s->doc().width(), s->doc().height());
        doc.restore({std::move(layer)}, 0);
        auto* session = new Session(std::move(doc), tr("Zone de mise au point"));
        session->setUntitledName(tr("Sans titre"));
        addCanvas(session);
        return;
    }
    s->selectMask(*result, tr("Zone de mise au point"));
    if (out == 2) {
        layerVia(false);
    } else {
        if (out == 3) s->duplicateLayer();
        s->addMask(Session::MaskKind::RevealSelection);
    }
    if (s->doc().hasSelection() && out != 2) s->deselect();
}

void MainWindow::selectSubject(bool allLayers)
{
    Session* s = idleSession();
    if (!s) return;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool found = s->selectSubject(allLayers);
    QApplication::restoreOverrideCursor();
    if (!found) statusBar()->showMessage(tr("Aucun sujet trouvé."), 5000);
}

void MainWindow::setTextAntialias(img::TextContent::AntiAlias aa)
{
    // Pendant la saisie : au texte en cours ; sinon au calque de texte actif
    tools_.text.antialias = aa;
    optionsBar_->refresh();
    if (CanvasWidget* c = currentCanvas(); c && c->isEditingText()) c->applyTextOptions();
    else if (Session* s = idleSession())
        s->changeActiveText([aa](img::TextContent t) { t.antialias = aa; return t; }, tr("Modifier le calque de texte"));
}

void MainWindow::changeTextFeatures(const std::function<void(img::TextContent&)>& change)
{
    // Comme le lissage : au texte en cours de saisie, sinon au calque de texte actif
    change(tools_.text);
    if (CanvasWidget* c = currentCanvas(); c && c->isEditingText()) c->applyTextOptions();
    else if (Session* s = idleSession())
        s->changeActiveText(
            [&change](img::TextContent t) {
                change(t);
                return t;
            },
            tr("Modifier la fonction OpenType"));
    if (characterPanel_) characterPanel_->refresh();
}

QStringList MainWindow::missingFonts(const Session* s)
{
    // Familles des calques de texte que la base des polices ne fournit pas, dans l'ordre des calques
    QStringList out;
    if (!s) return out;
    for (const img::Layer& l : s->doc().layers()) {
        if (!l.text || l.text->family.empty()) continue;
        const QString f = QString::fromStdString(l.text->family);
        if (!QFontDatabase::hasFamily(f) && !out.contains(f)) out << f;
    }
    return out;
}

void MainWindow::replaceFonts(const QMap<std::string, std::string>& map, const QString& label)
{
    // Tous les calques de texte qui utilisent une police de map, en un état d'historique
    Session* s = idleSession();
    if (!s || map.isEmpty()) return;
    bool any = false;
    for (int i = 0; i < s->doc().layerCount(); ++i) {
        const img::Layer& l = s->doc().layer(i);
        if (!l.text || !map.contains(l.text->family)) continue;
        img::TextContent t = *l.text;
        t.family = map.value(t.family);
        t.style.clear();
        s->setLayerText(i, t);
        any = true;
    }
    if (any) s->commitText(label);
    syncTextOptions();
}

void MainWindow::setTextVertical(bool vertical)
{
    if (Session* s = idleSession())
        s->changeActiveText([vertical](img::TextContent t) { t.vertical = vertical; return t; }, tr("Modifier le calque de texte"));
}

void MainWindow::syncArtboardOptions()
{
    // La barre de l'outil Plan de travail montre la taille du plan choisi (celui du calque actif)
    std::optional<QSize> board;
    if (CanvasWidget* c = currentCanvas()) {
        const img::Document& d = c->session()->doc();
        if (const int b = img::artboardOf(d, d.active()); b >= 0) board = QSize(d.layer(b).artboard->rect.w, d.layer(b).artboard->rect.h);
    }
    if (board == tools_.artboard.board) return;
    tools_.artboard.board = board;
    if (tools_.tool == Tool::Artboard) optionsBar_->refresh();
}

void MainWindow::syncShapeOptions()
{
    syncArtboardOptions();
    // Comme Photoshop : avec un outil de forme, la barre d'options montre le fond et le contour du calque de forme
    // choisi (les formes suivantes les prennent)
    static constexpr Tool shapeTools[] = {Tool::Rectangle, Tool::EllipseShape, Tool::Triangle, Tool::Polygon, Tool::Star, Tool::Line, Tool::CustomShape};
    const bool pen = tools_.penShape && (tools_.tool == Tool::Pen || tools_.tool == Tool::FreeformPen || tools_.tool == Tool::CurvaturePen);
    if (!pen && std::find(std::begin(shapeTools), std::end(shapeTools), tools_.tool) == std::end(shapeTools)) return;
    CanvasWidget* c = currentCanvas();
    const img::Layer* l = c ? c->session()->doc().activeLayer() : nullptr;
    // L et H : la taille du calque de forme choisi
    std::optional<QSizeF> size;
    if (l && l->shape && l->vmask)
        if (const auto cb = l->vmask->path.controlBounds()) size = QSizeF((*cb)[2] - (*cb)[0], (*cb)[3] - (*cb)[1]);
    optionsBar_->setShapeSize(size);
    if (!l || !l->shape || !l->fill) return;
    ToolState::ShapeSettings& s = tools_.shape;
    if (l->fill->kind == img::FillContent::Kind::Solid) s.fill = QColor::fromRgbF(l->fill->color[0], l->fill->color[1], l->fill->color[2]);
    if (l->stroke) {
        const img::ShapeStroke& st = *l->stroke;
        s.stroke = QColor::fromRgbF(st.color[0], st.color[1], st.color[2]);
        s.strokeWidth = st.width;
        s.strokeAlign = st.align;
        s.strokeCap = st.cap;
        s.strokeJoin = st.join;
        s.strokeDash = st.dashes.empty() ? 0 : st.dashes == img::strokeDashes(2) ? 2 : 1;
    } else {
        s.stroke = QColor();
    }
    optionsBar_->refresh();
}

void MainWindow::syncTextOptions()
{
    // Barre d'options des outils Texte : les réglages du calque de texte actif, sinon la couleur de premier plan
    CanvasWidget* c = currentCanvas();
    if (c && c->isEditingText()) return;
    const img::Layer* l = c ? c->session()->doc().activeLayer() : nullptr;
    if (l && l->text) {
        const img::TextContent& t = *l->text;
        tools_.text.takeCharacter(t);
        tools_.text.takeParagraph(t);
    } else {
        tools_.text.color = {static_cast<float>(tools_.foreground.redF()), static_cast<float>(tools_.foreground.greenF()), static_cast<float>(tools_.foreground.blueF())};
    }
    if (ToolState::typeTool(tools_.tool)) optionsBar_->refresh();
    if (characterPanel_) characterPanel_->refresh();
    if (paragraphPanel_) paragraphPanel_->refresh();
    if (glyphsPanel_ && l && l->text) glyphsPanel_->setFontFamily(QString::fromStdString(l->text->family), QString::fromStdString(l->text->style));
}

void MainWindow::colorsChanged()
{
    syncTextOptions();
    toolBox_->colorWell()->update();
    colorPanel_->refresh();
    optionsBar_->refresh(); // aperçu du dégradé
    if (gradientsPanel_) gradientsPanel_->setColors(tools_.foreground, tools_.background);
}

void MainWindow::chooseSymmetry(int mode, int axes)
{
    if (mode < 0) {
        tools_.symmetry.reset();
    } else {
        const auto m = static_cast<img::SymmetryMode>(mode);
        CanvasWidget* c = currentCanvas();
        const int w = c ? c->session()->doc().width() : 0, h = c ? c->session()->doc().height() : 0;
        img::Symmetry s = img::Symmetry::forDocument(m, w, h);
        const auto range = img::Symmetry::axesRange(m);
        if (range[1] > range[0]) {
            if (axes < 0) {
                // Nombre de segments, comme la boîte de Photoshop
                bool ok = false;
                axes = QInputDialog::getInt(this, m == img::SymmetryMode::Radial ? tr("Symétrie radiale") : tr("Symétrie mandala"), tr("Nombre de segments :"),
                                            s.axes, range[0], range[1], 1, &ok);
                if (!ok) {
                    optionsBar_->refresh();
                    return;
                }
            }
            s.axes = std::clamp(axes, range[0], range[1]);
        }
        tools_.symmetry = s;
    }
    optionsBar_->refresh();
    if (CanvasWidget* c = currentCanvas()) c->update();
}

void MainWindow::brushChanged()
{
    if (CanvasWidget* c = currentCanvas()) c->toolChanged();
    if (brushSettingsPanel_) brushSettingsPanel_->refresh();
    if (brushesPanel_) brushesPanel_->refresh();
}

void MainWindow::resizeBrush(double factor)
{
    if (tools_.tool == Tool::MagneticLasso) {
        // [ et ] : largeur de détection du lasso magnétique, d'un pixel, comme dans Photoshop
        tools_.magnetic.width = std::clamp(tools_.magnetic.width + (factor > 1 ? 1 : -1), 1, 256);
        optionsBar_->refresh();
        return;
    }
    if (!tools_.painting() && tools_.tool != Tool::SelectionBrush && tools_.tool != Tool::QuickSelection) return;
    float& size = tools_.activeBrush().size;
    const double scaled = size * factor;
    // Au moins un pixel de variation, pour que les petites tailles bougent aussi
    const double stepped = factor > 1 ? std::max(scaled, size + 1.0) : std::min(scaled, size - 1.0);
    size = static_cast<float>(std::clamp(stepped, 1.0, 5000.0));
    optionsBar_->refresh();
    brushChanged();
}

// ---------------------------------------------------------------- documents

void MainWindow::setFontPreviewSize(int size)
{
    size = std::clamp(size, 0, 4);
    optionsBar_->setFontPreviewSize(size);
    commands_[QLatin1String(kFontPreviewIds[size])]->setChecked(true);
    if (size == 1) QSettings().remove(QStringLiteral("type/fontPreview"));
    else QSettings().setValue(QStringLiteral("type/fontPreview"), size);
}

const std::vector<std::pair<const char*, DocumentArea::Layout>>& MainWindow::arrangeLayouts()
{
    using L = DocumentArea::Layout;
    static const std::vector<std::pair<const char*, L>> layouts{
        {"window.arrange.tileAllVertically", L::TileAllVertically}, {"window.arrange.tileAllHorizontally", L::TileAllHorizontally},
        {"window.arrange.twoUpHorizontal", L::TwoUpHorizontal},     {"window.arrange.twoUpVertical", L::TwoUpVertical},
        {"window.arrange.threeUpHorizontal", L::ThreeUpHorizontal}, {"window.arrange.threeUpVertical", L::ThreeUpVertical},
        {"window.arrange.threeUpStacked", L::ThreeUpStacked},       {"window.arrange.fourUp", L::FourUp},
        {"window.arrange.sixUp", L::SixUp},                         {"window.arrange.consolidateAllToTabs", L::Tabs},
        {"window.arrange.tile", L::Tile},
    };
    return layouts;
}

CanvasWidget* MainWindow::canvasAt(int index) const
{
    return static_cast<CanvasWidget*>(area_->documentAt(index));
}

CanvasWidget* MainWindow::currentCanvas() const
{
    return canvasAt(tabs_->currentIndex());
}

Session* MainWindow::currentSession() const
{
    if (forcedSession_) return forcedSession_;
    CanvasWidget* c = currentCanvas();
    return c ? c->session() : nullptr;
}

void MainWindow::maskDisplayOptions()
{
    Session* s = currentSession();
    if (!s) return;
    const auto& c = s->doc().maskOverlayColor;
    const auto got = askMaskDisplayOptions(this, {QColor(c[0], c[1], c[2]), s->doc().maskOverlayOpacity});
    if (!got) return;
    s->setMaskOverlay(img::Rgba8{static_cast<uint8_t>(got->color.red()), static_cast<uint8_t>(got->color.green()),
                                 static_cast<uint8_t>(got->color.blue()), 255},
                      got->opacity);
    QSettings settings;
    settings.setValue(QStringLiteral("masks/overlayColor"), got->color.name());
    settings.setValue(QStringLiteral("masks/overlayOpacity"), got->opacity);
}

CanvasWidget* MainWindow::addCanvas(Session* session)
{
    // Options d'affichage du masque de fusion : un document sans les siennes prend les dernières choisies (PhotoCraft)
    if (session->doc().maskOverlayColor == std::array<uint8_t, 3>{255, 0, 0} && session->doc().maskOverlayOpacity == 50) {
        const QSettings settings;
        const QColor c(settings.value(QStringLiteral("masks/overlayColor"), QStringLiteral("#ff0000")).toString());
        const int op = std::clamp(settings.value(QStringLiteral("masks/overlayOpacity"), 50).toInt(), 0, 100);
        if (c.isValid()) {
            session->doc().maskOverlayColor = {static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue())};
            session->doc().maskOverlayOpacity = static_cast<uint8_t>(op);
        }
    }
    auto* canvas = new CanvasWidget(session, &tools_);
    // Fenêtre › Disposition › Nouvelle fenêtre : une deuxième vue du même document garde la session de la première
    if (!qobject_cast<CanvasWidget*>(session->parent())) session->setParent(canvas);
    connect(session, &Session::titleChanged, canvas, [this, canvas] { updateTabTitle(canvas); });
    connect(session, &Session::historyChanged, canvas, [this, canvas] {
        updateActions();
        if (canvas == currentCanvas()) updateProperties(); // bornes du calque, taille du document
    });
    connect(session, &Session::selectionChanged, this, &MainWindow::updateActions);
    connect(session, &Session::pathsChanged, this, &MainWindow::updateActions); // Créer une forme personnalisée, Tracé sélectionné
    connect(session, &Session::pathsChanged, canvas, [this, canvas] {
        if (canvas == currentCanvas()) syncShapeOptions(); // L et H suivent le tracé
    });
    connect(session, &Session::layersChanged, canvas, [this, canvas] {
        updateTabTitle(canvas);
        updateActions();
        updateProperties();
        if (canvas == currentCanvas()) updateStatus(); // tailles du document, nombre de calques
    });
    connect(canvas, &CanvasWidget::zoomChanged, this, [this, canvas] {
        updateTabTitle(canvas);
        updateStatus();
    });
    // Outil Zoom : « Zoom toutes fenêtres » donne le même zoom aux autres documents ; « Redimensionner les
    // fenêtres » ajuste la fenêtre flottante
    connect(canvas, &CanvasWidget::zoomToolUsed, this, [this, canvas] {
        if (tools_.zoomAllWindows)
            for (int i = 0; i < tabs_->count(); ++i)
                if (auto* c = canvasAt(i); c && c != canvas) c->zoomTo(canvas->zoom(), QPointF(c->rect().center()));
        if (tools_.zoomResizeWindows) fitWindowToZoom(canvas);
    });
    // Main : « Défilement de toutes les fenêtres » (ou Maj) fait défiler les autres documents d'autant
    connect(canvas, &CanvasWidget::panned, this, [this, canvas](QPointF delta) {
        for (int i = 0; i < tabs_->count(); ++i)
            if (auto* c = canvasAt(i); c && c != canvas) c->panBy(delta);
    });
    connect(canvas, &CanvasWidget::transformChanged, this, &MainWindow::transformStateChanged);
    // Importer et incorporer : Echap pendant la transformation retire l'objet importé (Photoshop) ; la valider le garde
    connect(canvas, &CanvasWidget::transformCancelled, this, [this, canvas] {
        if (placing_ == canvas && canvas->session()->history().index() == placingState_) canvas->session()->undo();
        placing_ = nullptr;
    });
    connect(canvas, &CanvasWidget::transformChanged, this, [this, canvas] {
        if (placing_ == canvas && !canvas->isTransforming()) placing_ = nullptr;
    });
    connect(canvas, &CanvasWidget::rulerChanged, this, &MainWindow::rulerChanged);
    connect(session, &Session::layersChanged, canvas, [this, canvas] {
        if (canvas != currentCanvas()) return;
        syncTextOptions();
        syncShapeOptions();
        // Pinceau de réglage : la liste suit le calque de réglage devenu actif
        if (tools_.tool == Tool::AdjustmentBrush && followAdjustmentLayer(tools_, canvas->session()->doc().activeLayer())) optionsBar_->refresh();
    });
    connect(canvas, &CanvasWidget::toolColorsChanged, this, &MainWindow::colorsChanged);
    connect(canvas, &CanvasWidget::textEditChanged, this, [this, canvas] {
        if (canvas != currentCanvas()) return;
        optionsBar_->setTextEditing(canvas->isEditingText());
        updateActions();
        updateTypeTaskBar();
    });
    for (auto signal : {&CanvasWidget::textLayoutChanged, &CanvasWidget::viewChanged})
        connect(canvas, signal, this, [this, canvas] {
            if (canvas == currentCanvas()) updateTypeTaskBar();
        });
    connect(canvas, &CanvasWidget::shapeDialogRequested, this, [this, canvas](QPointF at) {
        // Clic sans glisser : la taille dans une boîte de dialogue, la forme posée au point cliqué
        const Tool tool = tools_.tool;
        const int kind = tool == Tool::Rectangle ? 0 : tool == Tool::EllipseShape ? 1 : tool == Tool::Triangle ? 2 : tool == Tool::Polygon ? 3 : tool == Tool::Star ? 4 : -1;
        if (kind < 0) return; // le Trait n'a pas de boîte
        ToolState::ShapeSettings& s = tools_.shape;
        ShapeSizeChoice last = shapeSize_;
        last.radius = kind == 0 || kind == 4 ? s.radii[0] : kind == 2 ? s.triangleRadius : kind == 3 ? s.polygonRadius : 0;
        last.sides = kind == 4 ? s.starPoints : s.sides;
        last.starIndent = s.starIndent;
        const auto c = askShapeSize(this, kind, last);
        if (!c) return;
        shapeSize_ = *c;
        if (kind == 0 || kind == 4) s.radii = {c->radius, c->radius, c->radius, c->radius};
        if (kind == 4) s.starPoints = c->sides;
        else if (kind == 2) s.triangleRadius = c->radius;
        else if (kind == 3) {
            s.polygonRadius = c->radius;
            s.sides = c->sides;
            s.starIndent = c->starIndent;
        }
        optionsBar_->refresh();
        const double x = c->fromCenter ? at.x() - c->width / 2 : at.x(), y = c->fromCenter ? at.y() - c->height / 2 : at.y();
        canvas->commitShape(ToolState::shapePath(tool, s, x, y, c->width, c->height));
    });
    connect(canvas, &CanvasWidget::toolOptionsChanged, optionsBar_, &OptionsBar::refresh);
    canvas->setShowCounts(showCounts_);
    canvas->setShowNotes(showNotes_);
    canvas->setPatternPreview(patternPreview_);
    canvas->setPixelArtPreview(pixelArtPreview_);
    canvas->setShowSlices(showSlices_ && extrasOn_);
    {
        ViewExtras e = viewExtras_;
        e.prefs = prefs_;
        e.guides = viewExtras_.guides && (canvasGuides_ || artboardGuides_) && extrasOn_;
        e.canvasGuides = canvasGuides_;
        e.artboardGuides = artboardGuides_;
        e.grid = viewExtras_.grid && extrasOn_;
        canvas->setExtras(e);
    }
    connect(canvas, &CanvasWidget::guideSelectionChanged, this, [this, canvas] {
        if (canvas == currentCanvas()) updateActions();
    });
    connect(canvas->session(), &Session::guidesChanged, canvas, [this, canvas] {
        if (canvas == currentCanvas()) updateActions();
    });
    connect(canvas, &CanvasWidget::sliceOptionsRequested, this, &MainWindow::editSliceOptions);
    connect(canvas, &CanvasWidget::freeTransformRequested, this, [this] { startTransform(int(CanvasWidget::TransformMode::Free)); });
    connect(canvas, &CanvasWidget::editTextRequested, this, [this, canvas](int layer, QPointF at) {
        const img::Document& d = canvas->session()->doc();
        if (layer < 0 || layer >= d.layerCount() || !d.layer(layer).text) return;
        setTool(d.layer(layer).text->vertical ? Tool::VerticalType : Tool::Type);
        canvas->editTextLayer(layer, at);
    });
    connect(canvas, &CanvasWidget::contextMenuRequested, this, [this, canvas](QPointF at, QPoint global) {
        if (canvas != currentCanvas() || canvas->isEditingText()) return;
        // Outils de peinture : le sélecteur de formes prédéfinies, comme dans Photoshop
        const Tool t = tools_.tool;
        if (!canvas->isTransforming() && (t == Tool::Brush || t == Tool::Pencil || t == Tool::Eraser || t == Tool::MixerBrush || t == Tool::ColorReplacement
                                          || t == Tool::CloneStamp || t == Tool::PatternStamp || t == Tool::HistoryBrush || t == Tool::ArtHistoryBrush
                                          || t == Tool::BackgroundEraser || t == Tool::Blur || t == Tool::Sharpen || t == Tool::Smudge || t == Tool::Dodge
                                          || t == Tool::Burn || t == Tool::Sponge || t == Tool::SpotHealing || t == Tool::Healing)) {
            optionsBar_->popupBrushPreset(global);
            return;
        }
        execContextMenu(canvasContextItems(at), global);
    });
    connect(canvas->session(), &Session::slicesChanged, canvas, [this, canvas] {
        if (canvas == currentCanvas()) updateActions();
    });
    canvas->setShowTargetPath(showTargetPath_);
    connect(canvas, &CanvasWidget::deleteNoteRequested, this, &MainWindow::askDeleteNote);
    connect(canvas, &CanvasWidget::cloneSourceChanged, this, [this] { cloneSourcePanel_->refresh(); });
    connect(canvas, &CanvasWidget::noteCreated, this, [this] {
        docks_[QStringLiteral("notes")]->toggleView(true);
        notesPanel_->editor()->setFocus();
    });
    connect(canvas->session(), &Session::countsChanged, canvas, [this, canvas] {
        if (canvas == currentCanvas()) optionsBar_->showCount(&canvas->session()->doc());
    });
    connect(canvas, &CanvasWidget::hoverChanged, this, [this, canvas](std::optional<QPointF> at) {
        if (canvas == currentCanvas()) updateInfoPointer(at);
    });
    connect(session, &Session::samplersChanged, this, [this] { updateInfo(); });
    connect(session, &Session::selectionChanged, this, [this] { updateInfo(); });
    connect(session, &Session::pixelsChanged, canvas, [this, canvas] {
        if (canvas == currentCanvas()) updateInfo();
    });
    connect(canvas, &CanvasWidget::viewAngleChanged, this, [this, canvas](double degrees) {
        if (canvas != currentCanvas()) return;
        optionsBar_->setViewAngle(degrees);
        // « Pivoter toutes les fenêtres » : le geste sur un document tourne aussi les autres
        if (tools_.rotateAll)
            for (int i = 0; i < tabs_->count(); ++i)
                if (auto* c = canvasAt(i); c && c != canvas) c->setViewAngle(degrees);
    });
    connect(canvas, &CanvasWidget::message, this, [this](const QString& text) { statusBar()->showMessage(text, 5000); });
    connect(canvas, &CanvasWidget::colorPicked, this, [this](const QColor& c) {
        tools_.foreground = c;
        colorsChanged();
    });
    if (screenMode_ == 2) canvas->setPasteboard(Qt::black);
    area_->addDocument(canvas);
    updateTabTitle(canvas);
    resolveSmartFilters(session); // filtres dynamiques lus dans un fichier : leur calcul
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
    if (const auto styles = defaultTextStyles()) doc.textStyles = *styles; // Texte › Enregistrer les styles de texte par défaut
    auto* session = new Session(std::move(doc), tr("Nouveau"));
    session->setUntitledName(tr("Sans titre %1").arg(++untitledCounter_));
    return addCanvas(session);
}

bool MainWindow::readDocument(const QString& path, img::Document& doc, const QString& format, QString* failure)
{
    const auto refuse = [&](const QString& why) {
        if (failure) *failure = why;
        else QMessageBox::warning(this, tr("Ouverture impossible"), tr("« %1 » n'a pas pu être ouvert :\n%2").arg(QFileInfo(path).fileName(), why));
        return false;
    };
    if (format == QLatin1String(kNativeSuffix) || (format.isEmpty() && QFileInfo(path).suffix().toLower() == QLatin1String(kNativeSuffix))) {
        QString error;
        if (!Session::readNative(path, doc, error)) return refuse(error);
    } else {
        QImageReader reader(path);
        if (!format.isEmpty()) { // Ouvrir sous : le format choisi, quelle que soit l'extension
            reader.setFormat(format.toLatin1());
            reader.setDecideFormatFromContent(false);
        }
        reader.setAutoTransform(true); // orientation EXIF
        const QImage image = reader.read();
        if (image.isNull()) return refuse(reader.errorString());
        doc = Session::documentFromImage(image);
        doc.info = fileInfoFromFile(path, image);
    }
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
    img::Document doc;
    if (!readDocument(s->path(), doc)) return;
    s->replaceDocument(std::move(doc), tr("Version précédente"));
    s->markSaved(s->path());
}

void MainWindow::closeOthers()
{
    const int keep = tabs_->currentIndex();
    if (keep < 0) return;
    QWidget* kept = tabs_->widget(keep);
    for (int i = tabs_->count() - 1; i >= 0; --i)
        if (tabs_->widget(i) != kept && !closeTab(i)) return;
}

bool MainWindow::openFile(const QString& path, const QString& format)
{
    img::Document doc;
    if (!readDocument(path, doc, format)) return false;
    refreshLinkedIn(doc); // les objets dynamiques liés reprennent leur fichier
    auto* session = new Session(std::move(doc), tr("Ouvrir"));
    session->markSaved(path);
    addCanvas(session);
    QSettings().setValue(QStringLiteral("files/lastDir"), QFileInfo(path).absolutePath());
    addRecent(path);
    return true;
}

void MainWindow::newDialog()
{
    // La boîte de Photoshop ; le préréglage « Presse-papiers » quand le presse-papiers contient une image
    std::optional<QSize> clip;
    if (const QMimeData* m = QApplication::clipboard()->mimeData(); m && m->hasImage())
        if (const QImage im = QApplication::clipboard()->image(); !im.isNull()) clip = im.size();
    const auto spec = askNewDocument(this, tr("Sans titre %1").arg(untitledCounter_ + 1), tools_.background, clip);
    if (!spec) return;
    img::Document doc(spec->width, spec->height);
    doc.resolution = spec->resolution;
    if (spec->background) { // fond coloré : le seul calque Arrière-plan
        doc.addLayer(tr("Arrière-plan").toStdString());
        const QColor& c = *spec->background;
        doc.layer(0).pixels.fillRect(doc.bounds(), {static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue()), 255});
        doc.layer(0).background = true;
    } else {
        doc.addLayer(tr("Calque 1").toStdString());
    }
    auto* session = new Session(std::move(doc), tr("Nouveau"));
    ++untitledCounter_;
    session->setUntitledName(spec->name);
    addCanvas(session);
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

bool MainWindow::writeFile(CanvasWidget* canvas, const QString& path, bool copy, QString* failure)
{
    if (!writeSessionFile(canvas->session(), path, copy, failure)) return false;
    refreshLinked(path, canvas->session()); // les objets dynamiques liés à ce fichier reprennent son contenu
    return true;
}

bool MainWindow::writeSessionFile(Session* s, const QString& path, bool copy, QString* failure)
{
    const auto refuse = [&](const QString& why) {
        if (failure) *failure = why;
        else QMessageBox::warning(this, tr("Enregistrement impossible"), tr("« %1 » n'a pas pu être enregistré :\n%2").arg(QFileInfo(path).fileName(), why));
        return false;
    };
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == QLatin1String(kNativeSuffix)) {
        QString error;
        if (!s->writeNative(path, error)) return refuse(error);
        if (!copy) s->markSaved(path);
        addRecent(path);
        statusBar()->showMessage(copy ? tr("Copie enregistrée.") : tr("Enregistré."), 6000);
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
    if (suffix == QLatin1String("png") && !s->doc().info.empty()) {
        // Fichier › Informations : le paquet XMP dans un bloc iTXt
        QByteArray bytes;
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        QImageWriter writer(&buffer, "png");
        if (!writer.write(image)) return refuse(writer.errorString());
        QFile out(path);
        if (!out.open(QIODevice::WriteOnly) || out.write(pngWithXmp(bytes, s->doc().info)) < 0) return refuse(out.errorString());
    } else {
        QImageWriter writer(path);
        if (suffix == QLatin1String("jpg") || suffix == QLatin1String("jpeg")) writer.setQuality(92);
        if (!writer.write(image)) return refuse(writer.errorString());
    }
    const bool flattened = s->doc().layerCount() > 1;
    if (!copy) s->markSaved(path);
    addRecent(path);
    statusBar()->showMessage(flattened ? tr("Enregistré (image aplatie : ce format ne garde pas les calques).")
                             : copy  ? tr("Copie enregistrée.")
                                     : tr("Enregistré."),
                             6000);
    return true;
}

bool MainWindow::quickExportPng(CanvasWidget* canvas, QString path, bool layer)
{
    if (!canvas) return false;
    Session* s = canvas->session();
    // Calque › Exportation rapide : le calque actif seul, rogné, sous son nom, toujours en PNG (PhotoCraft)
    const QImage image = layer ? s->renderActiveLayer() : s->render();
    if (layer && image.isNull()) {
        QMessageBox::warning(this, tr("Exportation impossible"), tr("Le calque n'a aucun pixel visible."));
        return false;
    }
    // Préférences › Exportation : format, qualité, métadonnées, espace colorimétrique, emplacement
    ExportEncoding e;
    e.format = layer ? QStringLiteral("png") : prefs_.quickSuffix();
    if (!layer) {
        e.transparency = prefs_.quickTransparency;
        e.smaller = prefs_.quickSmaller;
        e.quality = prefs_.quickQuality;
        e.embed = prefs_.quickSrgb;
        if (prefs_.quickCopyright) e.metadata = copyrightAndContact(s->doc().info);
    }
    const QString format = e.format.toUpper();
    const QString base = layer ? QString::fromStdString(s->doc().activeLayer()->name)
                         : s->path().isEmpty() ? s->title() : QFileInfo(s->path()).completeBaseName();
    if (path.isEmpty() && !layer && !prefs_.quickAskLocation && !s->path().isEmpty()) {
        // Un dossier de ressources « nom-assets » à côté du document, comme Photoshop
        const QDir dir(QFileInfo(s->path()).path());
        const QString assets = QFileInfo(s->path()).completeBaseName() + QStringLiteral("-assets");
        if (dir.mkpath(assets)) path = dir.filePath(assets + QLatin1Char('/') + base + QLatin1Char('.') + e.format);
    }
    if (path.isEmpty()) {
        const QString dir = s->path().isEmpty() ? QSettings().value(QStringLiteral("files/lastDir")).toString() : QFileInfo(s->path()).path();
        path = QFileDialog::getSaveFileName(this, tr("Exportation rapide au format %1").arg(format), dir + QLatin1Char('/') + base + QLatin1Char('.') + e.format,
                                            QStringLiteral("%1 (*.%2)").arg(format, e.format));
        if (path.isEmpty()) return false;
        if (QFileInfo(path).suffix().isEmpty()) path += QLatin1Char('.') + e.format;
    }
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly) || out.write(encodeExport(image, e)) < 0) {
        QMessageBox::warning(this, tr("Exportation impossible"), tr("« %1 » n'a pas pu être exporté :\n%2").arg(QFileInfo(path).fileName(), out.errorString()));
        return false;
    }
    statusBar()->showMessage(tr("Exporté."), 6000);
    return true;
}

// Fichier › Enregistrer une copie : nom proposé « nom copie », comme dans Photoshop ; le document garde son fichier
bool MainWindow::saveACopy(CanvasWidget* canvas)
{
    if (!canvas) return false;
    Session* s = canvas->session();
    const QString dir = s->path().isEmpty() ? QSettings().value(QStringLiteral("files/lastDir")).toString() : QFileInfo(s->path()).path();
    const QString base = s->path().isEmpty() ? s->title() : QFileInfo(s->path()).completeBaseName();
    const QString suffix = s->path().isEmpty() || s->doc().layerCount() > 1 ? QString::fromLatin1(kNativeSuffix) : QFileInfo(s->path()).suffix().toLower();
    const QString start = dir + QLatin1Char('/') + tr("%1 copie").arg(base) + QLatin1Char('.') + suffix;
    const QStringList filters = tr(kSaveFilters).split(QStringLiteral(";;"));
    QString filter = filters.first();
    for (const QString& f : filters)
        if (f.contains(QStringLiteral("*.%1").arg(suffix))) filter = f;
    QString path = QFileDialog::getSaveFileName(this, tr("Enregistrer une copie"), start, filters.join(QStringLiteral(";;")), &filter);
    if (path.isEmpty()) return false;
    if (QFileInfo(path).suffix().isEmpty()) {
        const qsizetype star = filter.indexOf(QStringLiteral("*."));
        path += QLatin1Char('.') + filter.mid(star + 2).section(QRegularExpression(QStringLiteral("[ )]")), 0, 0);
    }
    return writeFile(canvas, path, true);
}

bool MainWindow::save(CanvasWidget* canvas)
{
    if (!canvas) return false;
    // Le contenu d'un objet dynamique (Modifier le contenu) : enregistrer met à jour l'objet
    if (canvas->session()->smartContentsId() != 0 && canvas->session()->path().isEmpty()) return commitSmartContents(canvas);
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

bool MainWindow::closeDocumentView(CanvasWidget* canvas)
{
    const int i = area_->indexOf(canvas);
    return i < 0 || closeTab(i);
}

bool MainWindow::closeTab(int index)
{
    auto* canvas = canvasAt(index);
    if (!canvas) return true;
    canvas->commitTransform();
    canvas->commitText();
    // Une autre vue du même document reste ouverte : fermer celle-ci ne perd rien
    for (int i = 0; i < area_->count(); ++i)
        if (CanvasWidget* twin = canvasAt(i); twin && twin != canvas && twin->session() == canvas->session()) {
            if (canvas->session()->parent() == canvas) canvas->session()->setParent(twin);
            area_->removeDocument(index);
            return true;
        }
    if (canvas->session()->isModified()) {
        tabs_->setCurrentIndex(index);
        const auto answer = QMessageBox::question(this, tr("Fermer le document"),
                                                  tr("Enregistrer les modifications de « %1 » ?").arg(canvas->session()->title()),
                                                  QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
        if (answer == QMessageBox::Cancel) return false;
        if (answer == QMessageBox::Save && !save(canvas)) return false;
    }
    area_->removeDocument(index);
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
    if (layer && layer->text && !s->editingMask()) {
        // Comme dans Photoshop : le texte doit devenir des pixels avant d'être peint
        if (QMessageBox::question(this, tr("Imagine"), tr("Ce calque de texte doit être pixellisé avant de poursuivre. Son texte ne sera plus modifiable. Pixelliser le texte ?"),
                                  QMessageBox::Ok | QMessageBox::Cancel) != QMessageBox::Ok)
            return false;
        s->rasterizePart(Session::RasterizePart::Text);
        layer = s->doc().activeLayer();
    }
    if (layer && layer->smart && !s->editingMask()) {
        // Comme le texte : un objet dynamique doit devenir des pixels avant d'être peint (message de PhotoCraft)
        if (QMessageBox::question(this, tr("Imagine"),
                                  tr("Cet objet dynamique doit être pixellisé avant de poursuivre. La commande Modifier le contenu ne sera plus disponible. "
                                     "Pixelliser l'objet dynamique ?"),
                                  QMessageBox::Ok | QMessageBox::Cancel) != QMessageBox::Ok)
            return false;
        s->rasterizePart(Session::RasterizePart::SmartObject);
        layer = s->doc().activeLayer();
    }
    if (layer && (layer->group || layer->adjustment || layer->fill) && !s->editingMask()) {
        QMessageBox::information(this, tr("Imagine"),
                                 (layer->group ? tr("Impossible : le calque cible « %1 » est un groupe.") : tr("Impossible : le calque cible « %1 » n'a pas de pixels."))
                                     .arg(QString::fromStdString(layer->name)));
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

void MainWindow::paste(bool inPlace, int into)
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
    s->pasteImage(image, at, into);
}

void MainWindow::layerVia(bool cut)
{
    Session* s = idleSession();
    if (!s) return;
    if (!s->layerVia(cut, toRgba8(tools_.background)) && (s->doc().hasSelection() || cut))
        QMessageBox::warning(this, QStringLiteral("Imagine"), tr("Impossible d'exécuter la commande : la zone sélectionnée est vide."));
}

void MainWindow::fillWith(const QColor& color)
{
    Session* s = currentSession();
    if (!s || currentCanvas()->isStroking() || !canPaint(s)) return;
    s->fill(toRgba8(color), {}, tr("Remplir"));
}

// Edition › Remplir : contenu, mode, opacité, « Conserver les zones transparentes », comme dans Photoshop.
// Commandes du panneau Tracés (boutons, menu du panneau, double-clic)
void MainWindow::pathAction(PathsPanel::Action action, bool dialog)
{
    using A = PathsPanel::Action;
    Session* s = idleSession();
    if (!s) return;
    const int index = s->activePath();
    const auto* named = index >= 0 ? &s->paths()[static_cast<size_t>(index)] : nullptr;
    switch (action) {
    case A::New: {
        QString name = s->nextPathName();
        if (dialog) {
            const auto chosen = askPathName(this, tr("Nouveau tracé"), name);
            if (!chosen) return;
            name = *chosen;
        }
        s->newPath(name);
        break;
    }
    case A::Rename:
        if (!named) return;
        if (named->work) {
            // Double-clic sur le tracé de travail : « Enregistrer le tracé »
            if (const auto name = askPathName(this, tr("Enregistrer le tracé"), s->nextPathName())) s->savePath(index, *name);
        } else if (const auto name = askPathName(this, tr("Nom du tracé"), QString::fromStdString(named->name))) {
            s->renamePath(index, *name);
        }
        break;
    case A::Duplicate:
        if (!named) return;
        if (const auto name = askPathName(this, tr("Dupliquer le tracé"), QString::fromStdString(named->name) + tr(" copie"))) {
            const int copy = s->duplicatePath(index);
            s->renamePath(copy, *name);
        }
        break;
    case A::Delete:
        if (named) s->deletePath(index);
        break;
    case A::Selection: {
        if (!named) return;
        PathSelectionChoice c{0, true, img::Mask::Op::Replace};
        if (dialog) {
            const auto chosen = askPathSelection(this, pathSelection_, s->doc().hasSelection());
            if (!chosen) return;
            c = pathSelection_ = *chosen;
        }
        s->selectionFromPath(index, c.feather, c.antialias, c.op);
        break;
    }
    case A::Fill: {
        if (!named || !canPaint(s)) return;
        PathFillChoice c;
        if (dialog) {
            const auto chosen = askPathFill(this, pathFill_, s->targetHasTransparency());
            if (!chosen) return;
            c = pathFill_ = *chosen;
        }
        QColor color = tools_.foreground;
        const img::Pattern* pattern = nullptr;
        switch (c.contents) {
        case PathFillChoice::Background: color = tools_.background; break;
        case PathFillChoice::Custom: color = c.custom; break;
        case PathFillChoice::Pattern: pattern = &tools_.pattern; break;
        case PathFillChoice::Black: color = Qt::black; break;
        case PathFillChoice::Gray: color = QColor(128, 128, 128); break;
        case PathFillChoice::White: color = Qt::white; break;
        default: break;
        }
        img::FillOptions o;
        o.mode = c.mode;
        o.opacity = c.opacity / 100.0f;
        o.preserveTransparency = c.preserve;
        s->fillPath(index, toRgba8(color), o, c.feather, c.antialias, pattern);
        break;
    }
    case A::Stroke: {
        if (!named || !canPaint(s)) return;
        PathStrokeChoice c;
        // Le bouton prend l'outil de peinture actif (crayon, gomme), sinon la forme
        c.tool = tools_.tool == Tool::Pencil ? PathStrokeChoice::Pencil : tools_.tool == Tool::Eraser ? PathStrokeChoice::Eraser : PathStrokeChoice::Brush;
        if (dialog) {
            const auto chosen = askPathStroke(this, pathStroke_);
            if (!chosen) return;
            c = pathStroke_ = *chosen;
        }
        const img::BrushSettings& brush = c.tool == PathStrokeChoice::Pencil ? tools_.pencil : c.tool == PathStrokeChoice::Eraser ? tools_.eraser : tools_.brush;
        const bool erase = c.tool == PathStrokeChoice::Eraser;
        s->strokePath(index, brush, toRgba8(erase ? tools_.background : tools_.foreground), erase, c.simulatePressure);
        break;
    }
    case A::WorkPath: {
        if (!s->doc().hasSelection()) return;
        double tolerance = workPathTolerance_;
        if (dialog) {
            const auto chosen = askWorkPathTolerance(this, workPathTolerance_);
            if (!chosen) return;
            tolerance = workPathTolerance_ = *chosen;
        }
        s->workPathFromSelection(tolerance);
        break;
    }
    case A::Mask: break; // pas encore fait : les masques vectoriels
    }
}

int MainWindow::exportLayers(Session* s, const QString& dir, const QString& prefix, const QString& format, bool visibleOnly, bool trim)
{
    int written = 0;
    const bool jpeg = format == QLatin1String("jpg");
    for (const Session::LayerFile& f : s->layerFileNames(prefix, visibleOnly)) {
        if (s->doc().layer(f.layer).adjustment) continue; // un calque de réglage n'a pas de pixels à lui (PhotoCraft)
        QImage image = s->renderLayerAlone(f.layer, trim);
        if (image.isNull()) continue; // calque vide, rogné à rien
        image = jpeg || format == QLatin1String("bmp") ? image.convertToFormat(QImage::Format_RGB32) : image.convertToFormat(QImage::Format_RGBA8888);
        if (jpeg || format == QLatin1String("bmp")) { // pas de transparence : sur du blanc, comme Photoshop
            QImage flat(image.size(), QImage::Format_RGB32);
            flat.fill(Qt::white);
            QPainter p(&flat);
            p.drawImage(0, 0, s->renderLayerAlone(f.layer, trim));
            p.end();
            image = flat;
        }
        QImageWriter writer(dir + QLatin1Char('/') + f.name + QLatin1Char('.') + format, format.toLatin1());
        if (!writer.write(image)) {
            QMessageBox::warning(this, tr("Exportation impossible"), tr("« %1 » n'a pas pu être exporté :\n%2").arg(f.name, writer.errorString()));
            return -1;
        }
        ++written;
    }
    return written;
}

void MainWindow::applyImageDialog()
{
    Session* s = idleSession();
    if (!s || !canPaint(s) || !s->doc().activeLayer() || !s->doc().activeLayer()->hasPixels()) return;
    // Les sources : les documents ouverts de la même taille (comme dans Photoshop)
    std::vector<Session*> sources;
    for (int k = 0; k < tabs_->count(); ++k)
        if (auto* c = canvasAt(k); c && c->session()->docRect().size() == s->docRect().size())
            sources.push_back(c->session());
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Appliquer une image"));
    auto* root = new QVBoxLayout(&dlg);
    auto* sourceBox = new QGroupBox(tr("Source"));
    auto* sourceForm = new QFormLayout(sourceBox);
    auto* document = new QComboBox;
    document->setObjectName(QStringLiteral("applySource"));
    for (Session* src : sources) document->addItem(src->title());
    document->setCurrentIndex(static_cast<int>(std::find(sources.begin(), sources.end(), s) - sources.begin()));
    auto* layer = new QComboBox;
    layer->setObjectName(QStringLiteral("applyLayer"));
    auto* channel = new QComboBox;
    channel->setObjectName(QStringLiteral("applyChannel"));
    for (const QString& c : {tr("RVB"), tr("Rouge"), tr("Vert"), tr("Bleu"), tr("Transparence")}) channel->addItem(c);
    auto* invert = new QCheckBox(tr("Inverser"));
    invert->setObjectName(QStringLiteral("applyInvert"));
    const auto fillLayers = [&] {
        layer->clear();
        Session* src = sources[static_cast<size_t>(std::max(0, document->currentIndex()))];
        layer->addItem(tr("Fusionné"), -1);
        for (int i = src->doc().layerCount() - 1; i >= 0; --i)
            if (src->doc().layer(i).hasPixels()) layer->addItem(QString::fromStdString(src->doc().layer(i).name), i);
    };
    fillLayers();
    sourceForm->addRow(tr("Source :"), document);
    sourceForm->addRow(tr("Calque :"), layer);
    auto* channelRow = new QHBoxLayout;
    channelRow->addWidget(channel, 1);
    channelRow->addWidget(invert);
    sourceForm->addRow(tr("Couche :"), channelRow);
    auto* target = new QLabel(tr("%1 (%2, RVB)").arg(s->title(), QString::fromStdString(s->doc().activeLayer()->name)));
    auto* blendBox = new QGroupBox;
    auto* blendForm = new QFormLayout(blendBox);
    auto* mode = new QComboBox;
    mode->setObjectName(QStringLiteral("applyMode"));
    fillBlendModes(mode);
    // Pas de Fondu ni de modes de couleur ; Ajout et Soustraction après Mélange maximal, comme dans Photoshop
    for (int k = mode->count() - 1; k >= 0; --k) {
        const QVariant d = mode->itemData(k);
        if (!d.isValid()) continue;
        const auto m = static_cast<img::BlendMode>(d.toInt());
        if (m == img::BlendMode::Dissolve || m == img::BlendMode::Hue || m == img::BlendMode::Saturation || m == img::BlendMode::Color ||
            m == img::BlendMode::Luminosity)
            mode->removeItem(k);
    }
    while (mode->count() && !mode->itemData(mode->count() - 1).isValid()) mode->removeItem(mode->count() - 1);
    const int hardMix = mode->findData(static_cast<int>(img::BlendMode::HardMix));
    mode->insertItem(hardMix + 1, tr("Ajout"), 1000);
    mode->insertItem(hardMix + 2, tr("Soustraction"), 1001);
    selectBlendMode(mode, img::BlendMode::Multiply);
    auto* opacity = new QSpinBox;
    opacity->setObjectName(QStringLiteral("applyOpacity"));
    opacity->setRange(0, 100);
    opacity->setValue(100);
    opacity->setSuffix(QStringLiteral(" %"));
    auto* scale = new QDoubleSpinBox;
    scale->setRange(1, 2);
    scale->setDecimals(3);
    scale->setValue(1);
    auto* offset = new QSpinBox;
    offset->setRange(-255, 255);
    auto* preserve = new QCheckBox(tr("Conserver la transparence"));
    preserve->setChecked(s->doc().activeLayer()->transparencyLocked());
    auto* maskBox = new QCheckBox(tr("Masque…"));
    maskBox->setEnabled(false); // pas encore fait
    auto* scaleRow = new QHBoxLayout;
    auto* scaleLabel = new QLabel(tr("Échelle :"));
    auto* offsetLabel = new QLabel(tr("Décalage :"));
    scaleRow->addWidget(scaleLabel);
    scaleRow->addWidget(scale);
    scaleRow->addWidget(offsetLabel);
    scaleRow->addWidget(offset);
    blendForm->addRow(tr("Cible :"), target);
    blendForm->addRow(tr("Fusion :"), mode);
    blendForm->addRow(tr("Opacité :"), opacity);
    blendForm->addRow(QString(), scaleRow);
    blendForm->addRow(QString(), preserve);
    blendForm->addRow(QString(), maskBox);
    auto* previewBox = new QCheckBox(tr("Aperçu"));
    previewBox->setChecked(true);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    root->addWidget(sourceBox);
    root->addWidget(blendBox);
    root->addWidget(previewBox);
    root->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    const auto blending = [&] {
        img::ApplyBlend b;
        const int d = mode->currentData().toInt();
        b.kind = d == 1000 ? img::ApplyBlend::Kind::Add : d == 1001 ? img::ApplyBlend::Kind::Subtract : img::ApplyBlend::Kind::Mode;
        if (d < 1000) b.mode = static_cast<img::BlendMode>(d);
        b.scale = static_cast<float>(scale->value());
        b.offset = static_cast<float>(offset->value());
        return b;
    };
    const auto filter = [&]() -> Session::Filter {
        Session* src = sources[static_cast<size_t>(std::max(0, document->currentIndex()))];
        auto planes = std::make_shared<std::vector<std::array<float, 3>>>(src->channelSource(layer->currentData().toInt(), channel->currentIndex(), invert->isChecked()));
        const img::ApplyBlend b = blending();
        const float op = static_cast<float>(opacity->value()) / 100.0f;
        const bool keep = preserve->isChecked() || s->doc().activeLayer()->transparencyLocked() || s->doc().activeLayer()->background;
        const int w = s->doc().width();
        return [planes, b, op, keep, w](img::Plane& plane, const img::Rect& area, const img::Mask& sel) {
            return img::applyImage(plane, area, sel, *planes, w, b, op, keep);
        };
    };
    const auto update = [&] {
        const bool addSub = mode->currentData().toInt() >= 1000;
        for (QWidget* widget : std::initializer_list<QWidget*>{scaleLabel, scale, offsetLabel, offset}) widget->setVisible(addSub);
        if (previewBox->isChecked()) s->previewFilter(filter());
        else s->hidePreview();
    };
    connect(document, &QComboBox::currentIndexChanged, &dlg, [&] {
        fillLayers();
        update();
    });
    for (QComboBox* c : {layer, channel, mode}) connect(c, &QComboBox::currentIndexChanged, &dlg, update);
    for (QCheckBox* c : {invert, preserve, previewBox}) connect(c, &QCheckBox::toggled, &dlg, update);
    connect(opacity, &QSpinBox::valueChanged, &dlg, update);
    connect(offset, &QSpinBox::valueChanged, &dlg, update);
    connect(scale, &QDoubleSpinBox::valueChanged, &dlg, update);
    update();
    if (dlg.exec() == QDialog::Accepted) {
        s->previewFilter(filter());
        s->endPreview(true, tr("Appliquer une image"));
    } else {
        s->endPreview(false, QString());
    }
}

void MainWindow::calculationsDialog()
{
    Session* s = idleSession();
    if (!s) return;
    std::vector<Session*> sources;
    for (int k = 0; k < tabs_->count(); ++k)
        if (auto* c = canvasAt(k); c && c->session()->docRect().size() == s->docRect().size())
            sources.push_back(c->session());
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Opérations"));
    auto* root = new QVBoxLayout(&dlg);
    // Deux groupes Source 1 et Source 2 : Source, Calque, Couche, Inverser
    struct SourceRow {
        QComboBox *document, *layer, *channel;
        QCheckBox* invert;
    };
    std::array<SourceRow, 2> rows{};
    for (int k = 0; k < 2; ++k) {
        auto* box = new QGroupBox(tr("Source %1").arg(k + 1));
        auto* form = new QFormLayout(box);
        SourceRow& r = rows[static_cast<size_t>(k)];
        r.document = new QComboBox;
        r.document->setObjectName(QStringLiteral("calcSource%1").arg(k + 1));
        for (Session* src : sources) r.document->addItem(src->title());
        r.document->setCurrentIndex(static_cast<int>(std::find(sources.begin(), sources.end(), s) - sources.begin()));
        r.layer = new QComboBox;
        r.channel = new QComboBox;
        r.channel->setObjectName(QStringLiteral("calcChannel%1").arg(k + 1));
        r.invert = new QCheckBox(tr("Inverser"));
        r.invert->setObjectName(QStringLiteral("calcInvert%1").arg(k + 1));
        const auto refill = [&r, &sources] {
            Session* src = sources[static_cast<size_t>(std::max(0, r.document->currentIndex()))];
            r.layer->clear();
            r.layer->addItem(tr("Fusionné"), -1);
            for (int i = src->doc().layerCount() - 1; i >= 0; --i)
                if (src->doc().layer(i).hasPixels()) r.layer->addItem(QString::fromStdString(src->doc().layer(i).name), i);
            r.channel->clear();
            for (const QString& c : {tr("Gris"), tr("Rouge"), tr("Vert"), tr("Bleu"), tr("Transparence")}) r.channel->addItem(c);
            for (const img::AlphaChannel& a : src->doc().channels) r.channel->addItem(QString::fromStdString(a.name));
        };
        refill();
        connect(r.document, &QComboBox::currentIndexChanged, &dlg, refill);
        form->addRow(tr("Source :"), r.document);
        form->addRow(tr("Calque :"), r.layer);
        auto* channelRow = new QHBoxLayout;
        channelRow->addWidget(r.channel, 1);
        channelRow->addWidget(r.invert);
        form->addRow(tr("Couche :"), channelRow);
        root->addWidget(box);
    }
    auto* blendBox = new QWidget;
    auto* blendForm = new QFormLayout(blendBox);
    auto* mode = new QComboBox;
    mode->setObjectName(QStringLiteral("calcMode"));
    fillBlendModes(mode);
    for (int k = mode->count() - 1; k >= 0; --k) {
        const QVariant d = mode->itemData(k);
        if (!d.isValid()) continue;
        const auto m = static_cast<img::BlendMode>(d.toInt());
        if (m == img::BlendMode::Dissolve || m == img::BlendMode::Hue || m == img::BlendMode::Saturation || m == img::BlendMode::Color ||
            m == img::BlendMode::Luminosity || m == img::BlendMode::DarkerColor || m == img::BlendMode::LighterColor)
            mode->removeItem(k);
    }
    while (mode->count() && !mode->itemData(mode->count() - 1).isValid()) mode->removeItem(mode->count() - 1);
    const int hardMix = mode->findData(static_cast<int>(img::BlendMode::HardMix));
    mode->insertItem(hardMix + 1, tr("Ajout"), 1000);
    mode->insertItem(hardMix + 2, tr("Soustraction"), 1001);
    selectBlendMode(mode, img::BlendMode::Multiply);
    auto* opacity = new QSpinBox;
    opacity->setRange(0, 100);
    opacity->setValue(100);
    opacity->setSuffix(QStringLiteral(" %"));
    auto* scale = new QDoubleSpinBox;
    scale->setRange(1, 2);
    scale->setDecimals(3);
    scale->setValue(1);
    auto* offset = new QSpinBox;
    offset->setRange(-255, 255);
    auto* maskBox = new QCheckBox(tr("Masque…"));
    maskBox->setEnabled(false); // pas encore fait
    auto* result = new QComboBox;
    result->setObjectName(QStringLiteral("calcResult"));
    result->addItems({tr("Nouvelle couche"), tr("Nouveau document"), tr("Sélection")});
    blendForm->addRow(tr("Fusion :"), mode);
    blendForm->addRow(tr("Opacité :"), opacity);
    blendForm->addRow(tr("Échelle :"), scale);
    blendForm->addRow(tr("Décalage :"), offset);
    blendForm->addRow(QString(), maskBox);
    blendForm->addRow(tr("Résultat :"), result);
    root->addWidget(blendBox); // Fusion, Opacité, Masque et Résultat sous les deux sources, comme dans Photoshop
    const auto showScale = [&] {
        const bool addSub = mode->currentData().toInt() >= 1000;
        for (QWidget* widget : std::initializer_list<QWidget*>{scale, offset}) {
            widget->setVisible(addSub);
            if (QWidget* label = blendForm->labelForField(widget)) label->setVisible(addSub);
        }
    };
    connect(mode, &QComboBox::currentIndexChanged, &dlg, showScale);
    showScale();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    root->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return;
    const auto plane = [&](const SourceRow& r) {
        Session* src = sources[static_cast<size_t>(std::max(0, r.document->currentIndex()))];
        return src->graySource(r.layer->currentData().toInt(), r.channel->currentIndex(), r.invert->isChecked());
    };
    img::ApplyBlend b;
    const int d = mode->currentData().toInt();
    b.kind = d == 1000 ? img::ApplyBlend::Kind::Add : d == 1001 ? img::ApplyBlend::Kind::Subtract : img::ApplyBlend::Kind::Mode;
    if (d < 1000) b.mode = static_cast<img::BlendMode>(d);
    b.scale = static_cast<float>(scale->value());
    b.offset = static_cast<float>(offset->value());
    const std::vector<float> values = img::calculations(plane(rows[0]), plane(rows[1]), b, static_cast<float>(opacity->value()) / 100.0f);
    if (result->currentIndex() != 1) {
        s->applyCalculations(values, result->currentIndex());
        return;
    }
    // Nouveau document : la couche résultat en gris, sur un arrière-plan
    img::Document doc(s->doc().width(), s->doc().height());
    doc.addLayer(tr("Arrière-plan").toStdString());
    doc.layer(0).background = true;
    const int w = doc.width();
    std::vector<uint8_t> row(static_cast<size_t>(w) * 4);
    for (int y = 0; y < doc.height(); ++y) {
        for (int x = 0; x < w; ++x) {
            const auto v = static_cast<uint8_t>(std::lround(values[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] * 255.0f));
            uint8_t* p = row.data() + static_cast<size_t>(x) * 4;
            p[0] = p[1] = p[2] = v;
            p[3] = 255;
        }
        doc.layer(0).pixels.writeRect({0, y, w, 1}, row.data(), static_cast<std::ptrdiff_t>(row.size()));
    }
    auto* session = new Session(std::move(doc), tr("Opérations"));
    session->setUntitledName(tr("Sans titre %1").arg(++untitledCounter_));
    addCanvas(session);
}

void MainWindow::layersToFiles()
{
    Session* s = idleSession();
    if (!s) return;
    // La boîte de Photoshop : Destination, Préfixe du nom de fichier, Calques visibles uniquement, Type de fichier,
    // Inclure le profil ICC, options du format, Rogner les calques
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Calques vers fichiers"));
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
    auto* type = new QComboBox;
    type->setObjectName(QStringLiteral("layersType"));
    // Les types de Photoshop, dans son ordre ; ceux qu'Imagine n'écrit pas encore sont grisés
    const std::pair<const char*, const char*> types[] = {{"BMP", "bmp"}, {"JPEG", "jpg"}, {"PDF", ""}, {"PSD", ""}, {"Targa", ""},
                                                         {"TIFF", "tif"}, {"PNG-8", ""}, {"PNG-24", "png"}};
    for (const auto& [label, ext] : types) type->addItem(QLatin1String(label), QLatin1String(ext));
    if (auto* model = qobject_cast<QStandardItemModel*>(type->model()))
        for (int k = 0; k < type->count(); ++k)
            if (type->itemData(k).toString().isEmpty()) model->item(k)->setEnabled(false);
    type->setCurrentIndex(type->findData(settings.value(QStringLiteral("export/layersType"), QStringLiteral("png")).toString()));
    auto* icc = new QCheckBox(tr("Inclure le profil ICC"));
    icc->setEnabled(false); // pas de gestion des couleurs
    auto* trim = new QCheckBox(tr("Rogner les calques"));
    trim->setObjectName(QStringLiteral("layersTrim"));
    form->addRow(tr("Destination :"), destRow);
    form->addRow(tr("Préfixe du nom de fichier :"), prefix);
    form->addRow(QString(), visibleOnly);
    form->addRow(tr("Type de fichier :"), type);
    form->addRow(QString(), icc);
    form->addRow(QString(), trim);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    buttons->addButton(tr("Exécuter"), QDialogButtonBox::AcceptRole);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return;
    const QString dir = dest->text();
    if (!QDir(dir).exists() && !QDir().mkpath(dir)) {
        QMessageBox::warning(this, tr("Exportation impossible"), tr("Le dossier « %1 » n'existe pas.").arg(dir));
        return;
    }
    settings.setValue(QStringLiteral("export/layersDir"), dir);
    settings.setValue(QStringLiteral("export/layersType"), type->currentData());
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const int n = exportLayers(s, dir, prefix->text(), type->currentData().toString(), visibleOnly->isChecked(), trim->isChecked());
    QApplication::restoreOverrideCursor();
    if (n >= 0) QMessageBox::information(this, tr("Calques vers fichiers"), tr("Le script Calques vers fichiers a abouti (%n fichier(s)).", nullptr, n));
}

// Fichier › Automatisation › Rogner et redresser les photos (règles de PhotoCraft) : les photos posées sur un
// scan (l'image fusionnée, dans la sélection s'il y en a une) s'ouvrent chacune droite dans un nouveau document ;
// le document d'origine ne change pas.
void MainWindow::cropAndStraightenPhotos()
{
    Session* s = idleSession();
    if (!s) return;
    const QImage merged = s->render();
    std::vector<uint8_t> px(static_cast<size_t>(merged.width()) * static_cast<size_t>(merged.height()) * 4);
    for (int y = 0; y < merged.height(); ++y)
        std::memcpy(px.data() + static_cast<size_t>(y) * static_cast<size_t>(merged.width()) * 4, merged.constScanLine(y), static_cast<size_t>(merged.width()) * 4);
    bool none = false;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const std::vector<img::CroppedPhoto> photos =
        img::cropAndStraighten(px, merged.width(), merged.height(), s->doc().hasSelection() ? &s->doc().selection() : nullptr, &none);
    QApplication::restoreOverrideCursor();
    if (none) {
        QMessageBox::warning(this, tr("Imagine"), tr("Aucun pixel n'est sélectionné à plus de 50 %."));
        return;
    }
    if (photos.empty()) {
        QMessageBox::information(this, tr("Imagine"), tr("Aucune photo n'a été trouvée sur un fond uniforme."));
        return;
    }
    const QString source = QFileInfo(s->title()).completeBaseName().isEmpty() ? s->title() : QFileInfo(s->title()).completeBaseName();
    for (size_t k = 0; k < photos.size(); ++k) {
        const img::CroppedPhoto& p = photos[k];
        img::Document doc(p.width, p.height);
        doc.addLayer(tr("Arrière-plan").toStdString());
        doc.layer(0).pixels.writeRect({0, 0, p.width, p.height}, p.rgba.data(), static_cast<std::ptrdiff_t>(p.width) * 4);
        doc.layer(0).background = true;
        auto* session = new Session(std::move(doc), tr("Ouvrir"));
        session->setUntitledName(tr("%1 copie %2").arg(source).arg(k + 1));
        addCanvas(session);
    }
}

void MainWindow::duplicateImage()
{
    Session* s = idleSession();
    if (!s) return;
    // La boîte « Dupliquer l'image » de Photoshop : Dupliquer, En, « Dupliquer les calques fusionnés uniquement »
    const QString source = QFileInfo(s->title()).completeBaseName().isEmpty() ? s->title() : QFileInfo(s->title()).completeBaseName();
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Dupliquer l'image"));
    auto* form = new QFormLayout(&dlg);
    form->addRow(tr("Dupliquer :"), new QLabel(s->title()));
    auto* name = new QLineEdit(tr("%1 copie").arg(source));
    name->setObjectName(QStringLiteral("duplicateName"));
    form->addRow(tr("En :"), name);
    auto* merged = new QCheckBox(tr("Dupliquer les calques fusionnés uniquement"));
    merged->setObjectName(QStringLiteral("duplicateMerged"));
    merged->setEnabled(s->doc().layerCount() > 1);
    form->addRow(QString(), merged);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return;
    img::Document copy = s->doc();
    copy.clearSelection(); // la sélection ne suit pas, comme dans Photoshop
    if (merged->isChecked() && merged->isEnabled()) copy.flatten(tr("Arrière-plan").toStdString());
    auto* session = new Session(std::move(copy), tr("Dupliquer l'image"));
    session->setUntitledName(name->text().trimmed().isEmpty() ? tr("%1 copie").arg(source) : name->text().trimmed());
    addCanvas(session);
}

void MainWindow::strokeDialog()
{
    Session* s = currentSession();
    if (!s || currentCanvas()->isStroking() || !canPaint(s) || !s->canStroke()) return;
    // La boîte de Photoshop : Contour (Épaisseur, Couleur), Position, Fusion
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Contour"));
    auto* root = new QVBoxLayout(&dlg);
    auto* strokeBox = new QGroupBox(tr("Contour"));
    auto* strokeForm = new QFormLayout(strokeBox);
    auto* width = new QSpinBox;
    width->setObjectName(QStringLiteral("strokeWidth"));
    width->setRange(1, 250);
    width->setSuffix(QStringLiteral(" px"));
    width->setValue(strokeWidth_);
    QColor color = strokeColor_.value_or(tools_.foreground);
    auto* swatch = new QPushButton;
    swatch->setObjectName(QStringLiteral("strokeColor"));
    swatch->setFixedSize(60, 22);
    const auto paintSwatch = [&] { swatch->setStyleSheet(QStringLiteral("background: %1; border: 1px solid #888;").arg(color.name())); };
    paintSwatch();
    connect(swatch, &QPushButton::clicked, &dlg, [&] {
        const QColor picked = ColorPickerDialog::getColor(color, &dlg, tr("Sélecteur de couleurs (couleur du contour)"));
        if (picked.isValid()) {
            color = picked;
            paintSwatch();
        }
    });
    strokeForm->addRow(tr("Épaisseur :"), width);
    strokeForm->addRow(tr("Couleur :"), swatch);
    auto* positionBox = new QGroupBox(tr("Position"));
    auto* positionRow = new QHBoxLayout(positionBox);
    QRadioButton* positions[3] = {new QRadioButton(tr("Intérieur")), new QRadioButton(tr("Centre")), new QRadioButton(tr("Extérieur"))};
    for (int k = 0; k < 3; ++k) {
        positions[k]->setObjectName(QStringLiteral("strokePosition%1").arg(k));
        positionRow->addWidget(positions[k]);
    }
    positions[std::clamp(strokeLocation_, 0, 2)]->setChecked(true);
    auto* blendBox = new QGroupBox(tr("Fusion"));
    auto* blendForm = new QFormLayout(blendBox);
    auto* mode = new QComboBox;
    fillBlendModes(mode, true, true);
    setPaintModesEnabled(mode, s->targetHasTransparency(), true);
    selectBlendMode(mode, strokeMode_);
    auto* opacity = new QSpinBox;
    opacity->setRange(1, 100);
    opacity->setSuffix(QStringLiteral(" %"));
    opacity->setValue(strokeOpacity_);
    auto* preserve = new QCheckBox(tr("Conserver les zones transparentes"));
    preserve->setChecked(strokePreserve_);
    blendForm->addRow(tr("Mode :"), mode);
    blendForm->addRow(tr("Opacité :"), opacity);
    blendForm->addRow(QString(), preserve);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    root->addWidget(strokeBox);
    root->addWidget(positionBox);
    root->addWidget(blendBox);
    root->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return;
    strokeWidth_ = width->value();
    for (int k = 0; k < 3; ++k)
        if (positions[k]->isChecked()) strokeLocation_ = k;
    if (color != tools_.foreground) strokeColor_ = color;
    strokeMode_ = blendModeOf(mode);
    strokeOpacity_ = opacity->value();
    strokePreserve_ = preserve->isChecked();
    img::FillOptions options;
    options.opacity = static_cast<float>(strokeOpacity_) / 100.0f;
    options.mode = usableMode(strokeMode_, s->targetHasTransparency(), true);
    options.preserveTransparency = strokePreserve_;
    s->stroke(strokeWidth_, strokeLocation_, toRgba8(color), options);
}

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
    if (model) model->item(contents->findData(History))->setEnabled(false);
    // Sans sélection, « Contenu pris en compte » n'a rien à remplir
    if (model && !s->doc().hasSelection()) model->item(contents->findData(ContentAware))->setEnabled(false);
    if (fillContents_ == ContentAware && !s->doc().hasSelection()) fillContents_ = Foreground;
    contents->setCurrentIndex(contents->findData(fillContents_));
    QColor custom = fillCustom_;
    connect(contents, &QComboBox::activated, &dlg, [&](int index) {
        if (contents->itemData(index).toInt() != Custom) return;
        const QColor picked = ColorPickerDialog::getColor(custom, &dlg, tr("Sélecteur de couleurs (couleur de remplissage)"));
        if (picked.isValid()) custom = picked;
    });
    auto* mode = new QComboBox;
    fillBlendModes(mode, true, true); // avec « Derrière » et « Effacer », comme dans Photoshop
    setPaintModesEnabled(mode, s->targetHasTransparency(), true);
    selectBlendMode(mode, fillMode_);
    auto* opacity = new QSpinBox;
    opacity->setRange(1, 100);
    opacity->setSuffix(QStringLiteral(" %"));
    opacity->setValue(fillOpacity_);
    // Options du contenu pris en compte (visibles avec ce contenu, comme dans Photoshop)
    auto* adapt = new QCheckBox(tr("Adaptation de la couleur"));
    adapt->setChecked(true);
    adapt->setEnabled(false); // pas encore faite
    adapt->setVisible(contents->currentData().toInt() == ContentAware);
    // Options du motif : « Motif personnalisé » (sélecteur), « Script » grisé (pas encore fait)
    img::Pattern pattern = tools_.pattern;
    auto* patternButton = new QToolButton;
    patternButton->setObjectName(QStringLiteral("fillPattern"));
    patternButton->setIconSize(QSize(32, 32));
    patternButton->setPopupMode(QToolButton::InstantPopup);
    patternButton->setIcon(patternIcon(pattern, patternButton->iconSize()));
    patternButton->setToolTip(QString::fromStdString(pattern.name));
    auto* patternMenu = new QMenu(patternButton);
    auto* picker = new PatternPicker;
    picker->setMinimumSize(240, 300);
    auto* pickerAction = new QWidgetAction(patternMenu);
    pickerAction->setDefaultWidget(picker);
    patternMenu->addAction(pickerAction);
    patternButton->setMenu(patternMenu);
    connect(picker, &PatternPicker::chosen, &dlg, [&](const img::Pattern& p) {
        pattern = p;
        patternButton->setIcon(patternIcon(p, patternButton->iconSize()));
        patternButton->setToolTip(QString::fromStdString(p.name));
        patternMenu->close();
    });
    auto* script = new QCheckBox(tr("Script"));
    script->setEnabled(false); // pas encore fait
    auto* patternLabel = new QLabel(tr("Motif personnalisé :"));
    const auto showOptions = [&] {
        const int what = contents->currentData().toInt();
        adapt->setVisible(what == ContentAware);
        for (QWidget* widget : std::initializer_list<QWidget*>{patternLabel, patternButton, script}) widget->setVisible(what == Pattern);
    };
    connect(contents, &QComboBox::currentIndexChanged, &dlg, showOptions);
    auto* preserve = new QCheckBox(tr("Conserver les zones transparentes"));
    preserve->setChecked(fillPreserve_);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(tr("Contenu :"), contents);
    form->addRow(QString(), adapt);
    form->addRow(patternLabel, patternButton);
    form->addRow(QString(), script);
    showOptions();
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
    if (fillContents_ == Pattern) tools_.pattern = pattern;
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
    options.mode = usableMode(fillMode_, s->targetHasTransparency(), true);
    options.preserveTransparency = fillPreserve_;
    if (fillContents_ == ContentAware) {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        s->contentAwareFill(options.mode, options.opacity, options.preserveTransparency, tr("Remplir"));
        QApplication::restoreOverrideCursor();
        return;
    }
    s->fill(toRgba8(color), options, tr("Remplir"), fillContents_ == Pattern ? &pattern : nullptr);
}

// Edition › Utiliser comme motif : la zone de la sélection rectangulaire (sinon toute l'image), fusionnée ; la
// boîte « Nom du motif » propose le nom du document, comme Photoshop
// Edition › Définir une forme prédéfinie… : la sélection (ou tout le document) de l'image fusionnée devient une pointe ;
// noir = pleine peinture, blanc ou transparent = aucune (règle de PhotoCraft) ; la forme devient celle de l'outil
void MainWindow::defineBrushPreset()
{
    Session* s = currentSession();
    if (!s) return;
    const img::Document& doc = s->doc();
    const img::Mask& sel = doc.selection();
    const img::Rect area = sel.empty() ? doc.bounds() : sel.bounds().intersected(doc.bounds());
    if (area.empty()) return;
    if (std::max(area.w, area.h) > img::kMaxDefinedTip) {
        QMessageBox::warning(this, QStringLiteral("Imagine"), tr("Impossible de définir la forme : elle est trop grande (%1 pixels au plus).").arg(img::kMaxDefinedTip));
        return;
    }
    const QImage image = s->render();
    std::vector<float> amount(static_cast<size_t>(area.w) * static_cast<size_t>(area.h), 0.0f);
    for (int y = 0; y < area.h; ++y)
        for (int x = 0; x < area.w; ++x) {
            const int dx = area.x + x, dy = area.y + y;
            const float selected = sel.empty() ? 1.0f : sel.at(dx, dy) / 255.0f;
            if (selected <= 0) continue;
            const QColor c = image.pixelColor(dx, dy);
            if (c.alpha() == 0) continue;
            // Sur fond blanc, puis en gris (poids de la luminance)
            const auto over = [&c](double v) { return v * c.alphaF() + (1 - c.alphaF()); };
            const double gray = 0.299 * over(c.redF()) + 0.587 * over(c.greenF()) + 0.114 * over(c.blueF());
            amount[static_cast<size_t>(y) * static_cast<size_t>(area.w) + static_cast<size_t>(x)] = static_cast<float>((1 - gray) * selected);
        }
    auto tip = img::makeBrushTip(amount, area.w, area.h);
    if (!tip) {
        QMessageBox::warning(this, QStringLiteral("Imagine"), tr("Impossible de définir la forme : les pixels ne contiennent pas de peinture (tout est blanc ou transparent)."));
        return;
    }
    img::BrushPreset preset;
    preset.brush.tip = tip;
    preset.brush.size = static_cast<float>(std::max(tip->width, tip->height));
    preset.brush.spacing = 0.25f;
    preset.brush.pressureSize = false;
    QString name = BrushLibrary::instance().nextName();
    if (!defineBrushName_.isNull()) { // tests : sans boîte
        name = defineBrushName_;
    } else {
        QDialog dlg(this);
        dlg.setWindowTitle(tr("Nom de la forme"));
        auto* form = new QFormLayout(&dlg);
        auto* preview = new QLabel;
        preview->setPixmap(brushPresetThumbnail(preset.brush, 160, 48));
        auto* edit = new QLineEdit(name);
        edit->selectAll();
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        form->addRow(preview);
        form->addRow(tr("Nom :"), edit);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        if (dlg.exec() != QDialog::Accepted) return;
        name = edit->text().trimmed();
    }
    preset.name = name.toStdString();
    // La nouvelle forme devient celle du pinceau, avec sa taille (règle de PhotoCraft)
    img::BrushSettings& b = tools_.activeBrush();
    b = img::pickPreset(preset, b);
    BrushLibrary::instance().add(std::move(preset));
    optionsBar_->refresh();
    brushChanged();
}

void MainWindow::chooseToolPreset(int index)
{
    const auto& presets = ToolPresetLibrary::instance().presets();
    if (index < 0 || index >= static_cast<int>(presets.size())) return;
    const ToolPreset p = presets[static_cast<size_t>(index)];
    if (!toolInfo(p.tool).done) return;
    applyToolOptions(tools_, p.tool, p.options);
    if (p.color) {
        tools_.foreground = *p.color;
        colorsChanged();
    }
    setTool(p.tool);
    optionsBar_->refresh();
    brushChanged();
}

void MainWindow::createToolPreset()
{
    const Tool tool = tools_.tool;
    ToolPreset preset{ToolPresetLibrary::instance().nextName(tool), tool, captureToolOptions(tools_, tool), std::nullopt};
    bool withColor = false;
    if (!toolPresetName_.isNull()) { // tests : sans boîte
        preset.name = toolPresetName_;
        withColor = toolPresetColor_;
    } else {
        // Comme dans Photoshop : Nom, et « Inclure la couleur » pour les outils qui peignent une couleur
        QDialog dlg(this);
        dlg.setWindowTitle(tr("Nouvel outil prédéfini"));
        auto* form = new QFormLayout(&dlg);
        auto* name = new QLineEdit(preset.name);
        name->selectAll();
        form->addRow(tr("Nom :"), name);
        QCheckBox* color = nullptr;
        if (toolPaintsColor(tool)) form->addRow(color = new QCheckBox(tr("Inclure la couleur")));
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        if (dlg.exec() != QDialog::Accepted || name->text().trimmed().isEmpty()) return;
        preset.name = name->text().trimmed();
        withColor = color && color->isChecked();
    }
    if (withColor && toolPaintsColor(tool)) preset.color = tools_.foreground;
    ToolPresetLibrary::instance().add(std::move(preset));
}

void MainWindow::definePattern()
{
    Session* s = currentSession();
    if (!s) return;
    auto pattern = s->patternFromImage();
    if (!pattern) {
        QMessageBox::warning(this, QStringLiteral("Imagine"),
                             tr("Impossible d'utiliser comme motif : la sélection doit être rectangulaire et sans contour progressif."));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Nom du motif"));
    auto* form = new QFormLayout(&dlg);
    auto* preview = new QLabel;
    preview->setPixmap(patternIcon(*pattern, QSize(64, 64)).pixmap(64, 64));
    auto* name = new QLineEdit(QFileInfo(s->title()).completeBaseName());
    if (name->text().isEmpty()) name->setText(tr("Motif"));
    name->selectAll();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(preview);
    form->addRow(tr("Nom :"), name);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (!definePatternName_.isNull()) { // tests : sans boîte
        name->setText(definePatternName_);
    } else if (dlg.exec() != QDialog::Accepted) {
        return;
    }
    pattern->name = name->text().trimmed().toStdString();
    tools_.pattern = *pattern;
    PatternLibrary::instance().add(std::move(*pattern));
    optionsBar_->refresh();
}

// ---------------------------------------------------------------- état de l'interface

bool MainWindow::closeAll()
{
    while (tabs_->count() > 0)
        if (!closeTab(tabs_->count() - 1)) return false;
    return true;
}

// Le panneau id de la colonne d'icônes suit l'état de son panneau ADS : ouvert, il quitte la colonne ; fermé
// (bouton de fermeture, espace de travail, disposition relue), il y revient
void MainWindow::syncIconPanel(const QString& id)
{
    ads::CDockWidget* d = docks_.value(id);
    if (!d) return;
    if (!d->isClosed() && !panelIcons_->isDetached(id)) {
        setIconDockContent(d, panelIcons_->take(id));
    } else if (d->isClosed() && panelIcons_->isDetached(id)) {
        setIconDockContent(d, nullptr); // avant restore : le contenu quitte le panneau ADS
        panelIcons_->restore(id);
    }
    updateIconPanelAction(id);
}

void MainWindow::updateIconPanelAction(const QString& id)
{
    QAction* a = commands_.value(QStringLiteral("window.panel.") + id);
    if (!a) return;
    const ads::CDockWidget* d = docks_.value(id);
    a->setChecked(panelIcons_->isDetached(id) ? d && !d->isClosed() : panelIcons_->openPanel() == id);
}

// L'icône ou l'onglet du panneau id est tiré hors de la colonne : le panneau passe dans son panneau ADS, dans
// une fenêtre flottante que la souris emmène, avec les zones d'ancrage d'ADS comme pour un onglet ordinaire
void MainWindow::dragIconPanel(const QString& id, const QPoint& globalPress)
{
    ads::CDockWidget* d = docks_.value(id);
    if (!d || workspaceLocked_) return;
    QWidget* content = panelIcons_->take(id);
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
    QWidget* source = panelIcons_;
    if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        // Wayland ne laisse pas placer une fenêtre : glisser mené par le compositeur (bloquant jusqu'au lâcher)
        ads::CFloatingDockContainer::startPlatformDragForFloatingWidget(floating, grab, size, globalPress, source);
        return;
    }
    // Ailleurs : la fenêtre suit la souris, que la source garde jusqu'au relâchement
    source->grabMouse();
    floating->startDragging(grab, size, source);
    struct Follow : QObject {
        ads::IFloatingWidget* floating;
        bool eventFilter(QObject* watched, QEvent* e) override
        {
            if (e->type() == QEvent::MouseMove) {
                floating->moveFloating();
                return true;
            }
            if (e->type() == QEvent::MouseButtonRelease) {
                floating->finishDragging();
                static_cast<QWidget*>(watched)->releaseMouse();
                watched->removeEventFilter(this);
                deleteLater();
                return true;
            }
            return false;
        }
    };
    auto* follow = new Follow;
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
    for (const QString& id : panelIcons_->allPanels()) syncIconPanel(id);
}

// La colonne d'icônes garde sa largeur : sa zone ne s'élargit pas avec la fenêtre, sans barre d'onglets
void MainWindow::fitIconColumn()
{
    if (ads::CDockAreaWidget* area = iconsDock_->dockAreaWidget()) {
        area->setDockAreaFlag(ads::CDockAreaWidget::HideSingleWidgetTitleBar, true);
        area->setAllowedAreas(ads::OuterDockAreas); // pas de panneau en onglet avec la colonne
        area->setFixedWidth(panelIcons_->width());
        // La place que le séparateur réserve à la zone (lue dans la disposition enregistrée) peut dépasser sa
        // largeur fixe : le surplus resterait vide entre la colonne et les panneaux. Il revient à la zone voisine.
        auto* splitter = qobject_cast<QSplitter*>(area->parentWidget());
        if (!splitter || splitter->orientation() != Qt::Horizontal) return;
        QList<int> sizes = splitter->sizes();
        const int i = splitter->indexOf(area);
        const int extra = i >= 0 ? sizes[i] - area->width() : 0;
        if (extra <= 0) return;
        sizes[i] -= extra;
        int next = -1; // la zone visible la plus proche, à droite d'abord
        for (int k = i + 1; k < sizes.size() && next < 0; ++k)
            if (sizes[k] > 0) next = k;
        for (int k = i - 1; k >= 0 && next < 0; --k)
            if (sizes[k] > 0) next = k;
        if (next < 0) return;
        sizes[next] += extra;
        splitter->setSizes(sizes);
    }
}

void MainWindow::changeEvent(QEvent* e)
{
    if (e->type() == QEvent::WindowStateChange) titleBar_->windowStateChanged();
    QMainWindow::changeEvent(e);
}

void MainWindow::showEvent(QShowEvent* e)
{
    QMainWindow::showEvent(e);
    if (!edgesInstalled_ && windowHandle()) {
        windowHandle()->installEventFilter(new FrameEdges(this));
        edgesInstalled_ = true;
        QTimer::singleShot(0, this, [this] {
            fitIconColumn(); // tailles du séparateur connues après la mise en page
            // La disposition est relue avant que la fenêtre soit montrée : ADS laisse alors cachées les fenêtres
            // flottantes, même quand leurs panneaux sont ouverts
            for (ads::CFloatingDockContainer* f : dm_->floatingWidgets())
                if (f && !f->isVisible() && !f->dockContainer()->openedDockWidgets().isEmpty()) f->show();
        });
    }
}

// Titre de la barre comme PhotoCraft : le nom du document, suivi d'un point s'il n'est pas enregistré
void MainWindow::updateWindowTitle()
{
    Session* s = currentSession();
    setWindowTitle(s ? s->title() + (s->isModified() ? QStringLiteral("  \u2022") : QString()) : QStringLiteral("Imagine"));
}

void MainWindow::currentChanged()
{
    settleTransforms(currentCanvas()); // la transformation d'un autre document est validée
    Session* s = currentSession();
    layersPanel_->setSession(s);
    channelsPanel_->setSession(s);
    historyPanel_->setSession(s);
    navigatorPanel_->setCanvas(currentCanvas());
    histogramPanel_->setSession(s);
    notesPanel_->setSession(s);
    layerCompsPanel_->setSession(s);
    characterStylesPanel_->setSession(s);
    paragraphStylesPanel_->setSession(s);
    pathsPanel_->setSession(s);
    optionsBar_->showCount(s ? &s->doc() : nullptr);
    syncArtboardOptions();
    updateProperties();
    if (CanvasWidget* c = currentCanvas()) c->toolChanged();
    updateWindowTitle();
    updateStatus();
    updateActions();
    updateTypeTaskBar();
}

void MainWindow::updateTypeTaskBar()
{
    CanvasWidget* c = currentCanvas();
    QAction* toggle = commands_.value(QStringLiteral("window.panel.contextualTaskBar"));
    // Comme PhotoCraft : un outil Texte, une saisie en cours, la barre activée dans le menu Fenêtre
    const bool shown = c && toggle && toggle->isChecked() && ToolState::typeTool(tools_.tool) && c->isEditingText() && !c->textEditRect().isEmpty();
    if (!shown) {
        if (typeTaskBar_) typeTaskBar_->hide();
        return;
    }
    if (!typeTaskBar_ || typeTaskBar_->parentWidget() != c) {
        delete typeTaskBar_;
        typeTaskBar_ = new TypeTaskBar(&tools_, c);
        typeTaskBar_->setPinned(taskBarPinned_);
        connect(typeTaskBar_, &TypeTaskBar::warpRequested, this, [this] { commands_[QStringLiteral("type.warpText")]->trigger(); });
        connect(typeTaskBar_, &TypeTaskBar::changed, this, [this] {
            optionsBar_->refresh();
            emit optionsBar_->textOptionsChanged();
        });
        connect(typeTaskBar_, &TypeTaskBar::hideRequested, this, [this] { commands_[QStringLiteral("window.panel.contextualTaskBar")]->setChecked(false); });
        connect(typeTaskBar_, &TypeTaskBar::pinnedChanged, this, [this](bool on) {
            taskBarPinned_ = on;
            QSettings().setValue(QStringLiteral("taskBar/pinned"), on);
        });
    }
    typeTaskBar_->refresh();
    typeTaskBar_->place(c->textEditRect(), c->size(), c->textEditContext());
    typeTaskBar_->show();
    typeTaskBar_->raise();
}

// ---------------------------------------------------------------- menu Image

void MainWindow::adjustNow(img::Adjustment::Kind kind, const QString& label)
{
    Session* s = idleSession();
    if (s && s->canAdjust()) s->adjust(img::Adjustment{.kind = kind}, label);
}

void MainWindow::adjustDialog(bool (*run)(QWidget*, Session*))
{
    Session* s = idleSession();
    if (s && s->canAdjust()) run(this, s);
}

void MainWindow::renderArt(bool (*run)(QWidget*, Session*))
{
    Session* s = idleSession();
    if (!s) return;
    const img::Layer* l = s->doc().activeLayer();
    if (l && l->hasPixels() && !l->shape && !l->text && (l->pixelsLocked() || s->editingMask())) {
        QMessageBox::warning(this, tr("Imagine"), s->editingMask() ? tr("Le rendu ne s'applique pas à un masque.") : tr("Impossible : le calque est verrouillé."));
        return;
    }
    run(this, s);
}

void MainWindow::combineShapes(int op)
{
    Session* s = idleSession();
    if (!s || !s->canCombineShapes()) return;
    static const char* labels[] = {"Réunir les formes", "Soustraire la forme du premier plan", "Réunir les formes au niveau du chevauchement",
                                   "Soustraire les formes au niveau du chevauchement"};
    const bool merge = op < 0;
    const QString label = merge ? tr("Fusionner les composants de forme") : tr(labels[op]);
    if (!s->combineShapes(merge ? std::nullopt : std::optional(static_cast<img::PathOp>(op)), label) && merge)
        QMessageBox::warning(this, tr("Imagine"), tr("Impossible de fusionner les composants de forme : un calque de forme est verrouillé."));
}

void MainWindow::togglePanels(bool all)
{
    if (screenMode_ == 2) return; // plein écran : rien n'est montré
    if (panelsHidden_ != 0) {
        // Une deuxième pression montre tout
        if (!hiddenDockState_.isEmpty()) {
            dm_->restoreState(hiddenDockState_);
            syncIconPanels();
        }
        hiddenDockState_.clear();
        optionsBar_->show();
        toolBox_->show();
        panelsHidden_ = 0;
        if (CanvasWidget* c = currentCanvas()) c->setFocus(); // les panneaux rendus ne prennent pas le clavier
        return;
    }
    hiddenDockState_ = dm_->saveState();
    for (ads::CDockWidget* d : dm_->dockWidgetsMap())
        if (d != dm_->centralWidget() && !d->isClosed()) d->toggleView(false);
    if (all) {
        optionsBar_->hide();
        toolBox_->hide();
    }
    panelsHidden_ = all ? 1 : 2;
    if (CanvasWidget* c = currentCanvas()) c->setFocus();
}

void MainWindow::setScreenMode(int mode)
{
    mode = std::clamp(mode, 0, 2);
    if (mode == screenMode_) return;
    if (screenMode_ == 0) wasMaximized_ = isMaximized();
    const bool full = mode == 2;
    // Plein écran : ni menus, ni panneaux, ni barres ; l'image seule sur fond noir
    if (full) {
        dockState_ = dm_->saveState();
        for (ads::CDockWidget* d : dm_->dockWidgetsMap())
            if (d != dm_->centralWidget() && !d->isClosed()) d->toggleView(false);
    } else if (screenMode_ == 2 && !dockState_.isEmpty()) {
        dm_->restoreState(dockState_);
        syncIconPanels();
        dockState_.clear();
    }
    if (titleBar_) titleBar_->setVisible(!full);
    optionsBar_->setVisible(!full);
    toolBox_->setVisible(!full);
    statusBar()->setVisible(!full);
    // Hors du mode standard, les onglets des documents disparaissent (Ctrl+Tab passe de l'un à l'autre)
    tabs_->tabBar()->setVisible(mode == 0);
    for (int i = 0; i < tabs_->count(); ++i)
        if (auto* c = canvasAt(i)) c->setPasteboard(full ? Qt::black : QColor(0x28, 0x28, 0x28));
    if (mode == 0) {
        if (wasMaximized_) showMaximized();
        else showNormal();
    } else {
        showFullScreen();
    }
    screenMode_ = mode;
    commands_[QStringLiteral("view.screenMode.standard")]->setChecked(mode == 0);
    commands_[QStringLiteral("view.screenMode.fullScreenWithMenuBar")]->setChecked(mode == 1);
    commands_[QStringLiteral("view.screenMode.fullScreen")]->setChecked(mode == 2);
}

bool MainWindow::canPurgeClipboard() const
{
    const QMimeData* m = QApplication::clipboard()->mimeData();
    return styleClipboard_.has_value() || (m && m->hasImage());
}

void MainWindow::purge(int what)
{
    Session* s = idleSession();
    if (what == 0 && !s) return;
    if (QMessageBox::warning(this, tr("Imagine"), tr("Cette opération ne peut pas être annulée.\nVoulez-vous continuer ?"),
                             QMessageBox::Ok | QMessageBox::Cancel, QMessageBox::Ok) != QMessageBox::Ok)
        return;
    if (what == 0) s->purgeUndo();
    if (what == 1 || what == 3) {
        styleClipboard_.reset();
        if (const QMimeData* m = QApplication::clipboard()->mimeData(); m && m->hasImage()) QApplication::clipboard()->clear();
    }
    if (what == 2 || what == 3)
        for (int i = 0; i < tabs_->count(); ++i)
            if (auto* c = canvasAt(i); c && !c->isTransforming()) c->session()->purgeHistory();
    updateActions();
}

bool MainWindow::displaceWith(const QString& mapPath)
{
    const QImage map(mapPath);
    if (map.isNull()) {
        QMessageBox::warning(this, tr("Imagine"), tr("Impossible de lire la carte de déplacement « %1 ».").arg(QFileInfo(mapPath).fileName()));
        return false;
    }
    filterDialog([map](QWidget* p, Session* s) { return runDisplace(p, s, map); });
    return true;
}

void MainWindow::filterDialog(const std::function<std::optional<LastFilter>(QWidget*, Session*)>& run)
{
    Session* s = idleSession();
    if (!s || !s->canAdjust()) return;
    if (auto done = run(this, s)) {
        lastFilter_ = std::move(done);
        updateActions();
    }
}

void MainWindow::quickFilter(const QString& name, std::function<void(img::FloatImage&, int, int, int, int)> fn,
                             std::shared_ptr<std::optional<img::plugin::Error>> pluginError, bool layerCopy, int overlap)
{
    Session* s = idleSession();
    if (!s || !s->canAdjust(layerCopy)) return;
    const int before = s->history().index();
    // Filtre dynamique sans boîte : ses réglages hors champs (graine, couleurs) gardés avec lui
    if (s->smartFilterPending() && !repeatingSmart_) s->setSmartFilterValues(smartFilterExtras());
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = s->applyFilterNow(pluginError ? makePluginFilter(s, fn, pluginError, layerCopy, overlap) : makeFilter(s, fn), name, layerCopy);
    QApplication::restoreOverrideCursor();
    if (pluginError && pluginFailed(s, before, pluginError)) return;
    if (ok) {
        lastFilter_ = LastFilter{name, std::move(fn), pluginError, layerCopy, overlap};
        updateActions();
    }
}

bool MainWindow::pluginFailed(Session* s, int indexBefore, const std::shared_ptr<std::optional<img::plugin::Error>>& error)
{
    if (!error || !error->has_value()) return false;
    const img::plugin::Error e = **error;
    error->reset();
    // Le filtre n'a rien changé (makePluginFilter) ; un état ajouté malgré tout est retiré
    if (s->history().index() != indexBefore) s->deleteHistoryFrom(s->history().index());
    QMessageBox::warning(this, tr("Modules externes"), QString::fromStdString(e.text()));
    return true;
}

QString MainWindow::pluginsFolder()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/plugins");
}

void MainWindow::loadPlugins(bool force)
{
    QStringList folders{pluginsFolder()};
    if (prefs_.extraPluginsOn && !prefs_.extraPluginsFolder.isEmpty()) folders << prefs_.extraPluginsFolder;
    const QString key = folders.join(QLatin1Char('\n'));
    if (!force && key == pluginFolders_) return;
    pluginFolders_ = key;
    img::plugin::registry::clear();
    disabledPlugins_.clear();
    QStringList failures;
    for (const QString& dir : folders) {
        if (!QFileInfo(dir).isDir()) continue;
        const img::plugin::registry::FolderReport r = img::plugin::registry::loadFolder(dir.toStdString());
        for (const auto& [file, error] : r.failed) failures << QStringLiteral("%1 : %2").arg(QFileInfo(QString::fromStdString(file)).fileName(), QString::fromStdString(error));
    }
    // Les modules désactivés dans « Gérer les modules externes » sont lus, puis retirés des menus
    for (const QString& id : QSettings().value(QStringLiteral("plugins/disabled")).toStringList())
        if (auto p = img::plugin::registry::get(id.toStdString())) {
            disabledPlugins_.push_back(p);
            img::plugin::registry::remove(id.toStdString());
        }
    if (!failures.isEmpty()) statusBar()->showMessage(tr("Modules externes non chargés : %1").arg(failures.join(QStringLiteral(" ; "))), 15000);
    fillPluginMenu();
}

void MainWindow::fillPluginMenu()
{
    if (!filterMenu_) return;
    if (!pluginMenu_) {
        // En bas du menu Filtre, comme les modules externes de Photoshop (un sous-menu par éditeur) : le sous-menu
        // « Modules externes », avec l'installation d'un module
        filterMenu_->addSeparator();
        pluginMenu_ = filterMenu_->addMenu(tr("Modules externes"));
        pluginMenu_->setObjectName(QStringLiteral("pluginMenu"));
        pluginMenu_->setToolTipsVisible(true);
        // L'installation est dans Modules externes › Gérer les modules externes…, comme dans Photoshop
        pluginNone_ = pluginMenu_->addAction(tr("Aucun module externe installé"));
        pluginNone_->setObjectName(QStringLiteral("pluginNone"));
        pluginNone_->setEnabled(false);
    }
    if (pluginRevision_ == img::plugin::registry::revision()) return;
    pluginRevision_ = img::plugin::registry::revision();
    for (QAction* a : pluginActions_) {
        pluginMenu_->removeAction(a);
        a->deleteLater();
    }
    pluginActions_.clear();
    for (QObject* o : ffMenuItems_) {
        if (auto* menu = qobject_cast<QMenu*>(o)) filterMenu_->removeAction(menu->menuAction());
        else if (auto* a = qobject_cast<QAction*>(o); a && qobject_cast<QMenu*>(a->parent())) // séparateur dans un sous-menu
            static_cast<QMenu*>(a->parent())->removeAction(a);
        o->deleteLater();
    }
    ffMenuItems_.clear();
    auto plugins = img::plugin::registry::list();
    std::sort(plugins.begin(), plugins.end(), [](const auto& a, const auto& b) {
        return QString::fromStdString(a->manifest().name).localeAwareCompare(QString::fromStdString(b->manifest().name)) < 0;
    });
    Session* s = currentSession();
    QAction* before = pluginNone_;
    // Filtres Filter Factory : un sous-menu par catégorie en bas du menu Filtre, comme dans Photoshop (ajoutés à un
    // sous-menu de même nom quand il existe)
    std::map<QString, QMenu*, decltype([](const QString& a, const QString& b) { return a.localeAwareCompare(b) < 0; })> categories;
    const auto categoryMenu = [&](const QString& name) -> QMenu* {
        if (auto it = categories.find(name); it != categories.end()) return it->second;
        QMenu* menu = nullptr;
        for (QAction* a : filterMenu_->actions())
            if (a->menu() && a->menu() != pluginMenu_ && !ffMenuItems_.contains(a->menu()) && a->text().remove(QLatin1Char('&')) == name) {
                menu = a->menu();
                ffMenuItems_ << menu->addSeparator();
                break;
            }
        if (!menu) {
            menu = new QMenu(name, filterMenu_);
            menu->setObjectName(QStringLiteral("ffCategory:") + name);
            menu->setToolTipsVisible(true);
            ffMenuItems_ << menu;
        }
        categories[name] = menu;
        return menu;
    };
    bool anyWasm = false;
    for (const auto& p : plugins) {
        QMenu* menu = p->filterFactory() ? categoryMenu(QString::fromStdString(p->category())) : pluginMenu_;
        anyWasm |= !p->filterFactory();
        auto* a = new QAction(pluginMenuName(*p), menu);
        a->setObjectName(QStringLiteral("plugin:") + QString::fromStdString(p->id()));
        QString tip = QString::fromStdString(p->manifest().description);
        if (!p->manifest().author.empty() && !tip.contains(QString::fromStdString(p->manifest().author)))
            tip += (tip.isEmpty() ? QString() : QStringLiteral("\n")) + QString::fromStdString(p->manifest().author);
        a->setToolTip(tip);
        a->setProperty("layerCopy", p->manifest().layerCopy);
        a->setEnabled(s && s->canAdjust(p->manifest().layerCopy));
        const QString id = QString::fromStdString(p->id());
        connect(a, &QAction::triggered, this, [this, id] { runPlugin(id); });
        if (menu == pluginMenu_) menu->insertAction(before, a);
        else menu->addAction(a);
        pluginActions_ << a;
    }
    pluginNone_->setVisible(!anyWasm);
    // Les nouveaux sous-menus, dans l'ordre alphabétique, avant « Modules externes »
    for (const auto& [name, menu] : categories)
        if (ffMenuItems_.contains(menu)) filterMenu_->insertMenu(pluginMenu_->menuAction(), menu);
}

bool MainWindow::installPlugins(const QStringList& files)
{
    // Chaque fichier est vérifié (chargé) avant d'être copié dans le dossier des modules externes d'Imagine
    QDir().mkpath(pluginsFolder());
    QStringList installed, errors;
    for (const QString& file : files) {
        img::plugin::Error e;
        auto p = img::plugin::registry::loadFile(file.toStdString(), img::plugin::Limits{}, &e);
        if (!p) {
            errors << QStringLiteral("%1 : %2").arg(QFileInfo(file).fileName(), QString::fromStdString(e.text()));
            continue;
        }
        // Un module de même identifiant déjà dans le dossier est remplacé
        if (auto old = img::plugin::registry::get(p->id());
            old && QFileInfo(QString::fromStdString(old->source())).absolutePath() == QFileInfo(pluginsFolder()).absoluteFilePath())
            QFile::remove(QString::fromStdString(old->source()));
        const QString target = pluginsFolder() + QLatin1Char('/') + QFileInfo(file).fileName();
        if (QFileInfo(file).absoluteFilePath() != QFileInfo(target).absoluteFilePath()) {
            QFile::remove(target);
            if (!QFile::copy(file, target)) {
                errors << tr("%1 : copie impossible dans %2").arg(QFileInfo(file).fileName(), pluginsFolder());
                continue;
            }
        }
        installed << QString::fromStdString(p->manifest().name);
    }
    loadPlugins(true);
    if (!errors.isEmpty()) QMessageBox::warning(this, tr("Modules externes"), errors.join(QLatin1Char('\n')));
    if (!installed.isEmpty()) statusBar()->showMessage(tr("Module externe installé : %1").arg(installed.join(QStringLiteral(", "))), 8000);
    return errors.isEmpty();
}

std::vector<std::pair<std::shared_ptr<img::plugin::Plugin>, bool>> MainWindow::pluginList() const
{
    std::vector<std::pair<std::shared_ptr<img::plugin::Plugin>, bool>> out;
    for (auto& p : img::plugin::registry::list()) out.emplace_back(p, true);
    for (const auto& p : disabledPlugins_) out.emplace_back(p, false);
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
        return QString::fromStdString(a.first->manifest().name).localeAwareCompare(QString::fromStdString(b.first->manifest().name)) < 0;
    });
    return out;
}

void MainWindow::setPluginEnabled(const QString& id, bool on)
{
    QStringList disabled = QSettings().value(QStringLiteral("plugins/disabled")).toStringList();
    disabled.removeAll(id);
    if (!on) disabled << id;
    if (disabled.isEmpty()) QSettings().remove(QStringLiteral("plugins/disabled"));
    else QSettings().setValue(QStringLiteral("plugins/disabled"), disabled);
    loadPlugins(true);
}

bool MainWindow::uninstallPlugin(const QString& id)
{
    for (const auto& [p, on] : pluginList()) {
        if (QString::fromStdString(p->id()) != id) continue;
        const QFileInfo file(QString::fromStdString(p->source()));
        // Seulement depuis le dossier des modules externes d'Imagine : un dossier supplémentaire appartient à l'utilisateur
        if (file.absolutePath() != QFileInfo(pluginsFolder()).absoluteFilePath() || !QFile::remove(file.absoluteFilePath())) return false;
        QStringList disabled = QSettings().value(QStringLiteral("plugins/disabled")).toStringList();
        if (disabled.removeAll(id)) QSettings().setValue(QStringLiteral("plugins/disabled"), disabled);
        loadPlugins(true);
        statusBar()->showMessage(tr("Module externe désinstallé : %1").arg(QString::fromStdString(p->manifest().name)), 8000);
        return true;
    }
    return false;
}

void MainWindow::managePluginsDialog()
{
    // Modules externes › Gérer les modules externes… : la liste des modules installés, chacun activé ou non, avec
    // l'installation et la désinstallation (dans Photoshop, la fenêtre des modules de Creative Cloud)
    loadPlugins();
    QDialog dlg(this);
    dlg.setObjectName(QStringLiteral("managePluginsDialog"));
    dlg.setWindowTitle(tr("Gérer les modules externes"));
    dlg.resize(720, 400);
    auto* v = new QVBoxLayout(&dlg);
    auto* tree = new QTreeWidget;
    tree->setObjectName(QStringLiteral("pluginList"));
    tree->setRootIsDecorated(false);
    tree->setHeaderLabels({tr("Nom"), tr("Type"), tr("Version"), tr("Auteur"), tr("Fichier")});
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    v->addWidget(tree, 1);
    auto* empty = new QLabel(tr("Aucun module externe installé. Les filtres WebAssembly (.wasm) et Filter Factory (.8bf, "
                                ".afs, .pff, .txt) s'installent avec « Installer… »."));
    empty->setWordWrap(true);
    v->addWidget(empty);
    auto* buttons = new QHBoxLayout;
    auto* install = new QPushButton(tr("Installer…"));
    install->setObjectName(QStringLiteral("pluginInstall"));
    auto* uninstall = new QPushButton(tr("Désinstaller"));
    uninstall->setObjectName(QStringLiteral("pluginUninstall"));
    auto* folder = new QPushButton(tr("Afficher le dossier"));
    folder->setObjectName(QStringLiteral("pluginFolder"));
    auto* close = new QPushButton(tr("Fermer"));
    buttons->addWidget(install);
    buttons->addWidget(uninstall);
    buttons->addWidget(folder);
    buttons->addStretch();
    buttons->addWidget(close);
    v->addLayout(buttons);
    const QString own = QFileInfo(pluginsFolder()).absoluteFilePath();
    const auto removable = [own](QTreeWidgetItem* item) { return item && QFileInfo(item->data(4, Qt::UserRole).toString()).absolutePath() == own; };
    const auto fill = [this, tree, empty, uninstall, removable] {
        const QSignalBlocker block(tree);
        const QString current = tree->currentItem() ? tree->currentItem()->data(0, Qt::UserRole).toString() : QString();
        tree->clear();
        for (const auto& [p, on] : pluginList()) {
            const img::plugin::Manifest& m = p->manifest();
            const QString source = QString::fromStdString(p->source());
            auto* item = new QTreeWidgetItem(tree, {QString::fromStdString(m.name), p->filterFactory() ? tr("Filter Factory") : tr("WebAssembly"),
                                                    QString::fromStdString(m.version), QString::fromStdString(m.author), QFileInfo(source).fileName()});
            item->setData(0, Qt::UserRole, QString::fromStdString(p->id()));
            item->setData(4, Qt::UserRole, source);
            item->setToolTip(4, QDir::toNativeSeparators(source));
            item->setCheckState(0, on ? Qt::Checked : Qt::Unchecked); // activé
            if (item->data(0, Qt::UserRole).toString() == current) tree->setCurrentItem(item);
        }
        empty->setVisible(tree->topLevelItemCount() == 0);
        uninstall->setEnabled(removable(tree->currentItem()));
    };
    fill();
    connect(tree, &QTreeWidget::currentItemChanged, &dlg, [uninstall, removable](QTreeWidgetItem* item) {
        uninstall->setEnabled(removable(item));
        uninstall->setToolTip(item && !removable(item) ? tr("Ce module vient d'un dossier supplémentaire (Préférences › Modules externes) : "
                                                            "retirez-le de ce dossier")
                                                       : QString());
    });
    connect(tree, &QTreeWidget::itemChanged, &dlg, [this, &dlg, fill](QTreeWidgetItem* item, int column) {
        if (column != 0) return;
        setPluginEnabled(item->data(0, Qt::UserRole).toString(), item->checkState(0) == Qt::Checked);
        QTimer::singleShot(0, &dlg, fill); // pas pendant le signal de l'élément, que fill() détruit
    });
    connect(install, &QPushButton::clicked, &dlg, [this, &dlg, fill] {
        const QStringList files = QFileDialog::getOpenFileNames(&dlg, tr("Installer un module externe"), QString(),
                                                                tr("Modules WebAssembly et filtres Filter Factory (*.wasm *.8bf *.afs *.pff *.txt)"));
        if (files.isEmpty()) return;
        installPlugins(files);
        fill();
    });
    connect(uninstall, &QPushButton::clicked, &dlg, [this, &dlg, tree, fill] {
        QTreeWidgetItem* item = tree->currentItem();
        if (!item) return;
        if (QMessageBox::question(&dlg, tr("Désinstaller"), tr("Désinstaller « %1 » ? Son fichier est supprimé du dossier des modules externes.").arg(item->text(0))) !=
            QMessageBox::Yes)
            return;
        if (!uninstallPlugin(item->data(0, Qt::UserRole).toString()))
            QMessageBox::warning(&dlg, tr("Modules externes"), tr("%1 ne peut pas être supprimé").arg(item->data(4, Qt::UserRole).toString()));
        fill();
    });
    connect(folder, &QPushButton::clicked, &dlg, [] {
        QDir().mkpath(pluginsFolder());
        QDesktopServices::openUrl(QUrl::fromLocalFile(pluginsFolder()));
    });
    connect(close, &QPushButton::clicked, &dlg, &QDialog::accept);
    dlg.exec();
}

void MainWindow::runPlugin(const QString& id)
{
    auto plugin = img::plugin::registry::get(id.toStdString());
    if (!plugin) {
        QMessageBox::warning(this, tr("Modules externes"),
                             QString::fromStdString(img::plugin::Error{img::plugin::Error::Kind::NotFound, id.toStdString()}.text()));
        return;
    }
    Session* s = idleSession();
    if (!s || !s->canAdjust(plugin->manifest().layerCopy)) return;
    if (plugin->manifest().params.empty()) { // sans réglage : appliqué tout de suite
        const QSize canvas(s->doc().width(), s->doc().height());
        auto error = std::make_shared<std::optional<img::plugin::Error>>();
        quickFilter(pluginMenuName(*plugin), pluginFilterFn(plugin, img::json::Value::object(), canvas, error), error, plugin->manifest().layerCopy,
                    plugin->manifest().overlap);
        return;
    }
    const int before = s->history().index();
    auto done = runPluginFilter(this, s, plugin);
    if (!done || pluginFailed(s, before, done->pluginError)) return;
    lastFilter_ = std::move(done);
    updateActions();
}

void MainWindow::renderClouds(bool difference)
{
    // Entre la couleur de premier plan et celle d'arrière-plan ; un nouveau motif à chaque fois
    const uint32_t seed = filterSeed();
    const std::array<float, 3> fg{static_cast<float>(tools_.foreground.redF()), static_cast<float>(tools_.foreground.greenF()),
                                  static_cast<float>(tools_.foreground.blueF())};
    const std::array<float, 3> bg{static_cast<float>(tools_.background.redF()), static_cast<float>(tools_.background.greenF()),
                                  static_cast<float>(tools_.background.blueF())};
    quickFilter(difference ? tr("Nuages par différence") : tr("Nuages"), [=](img::FloatImage& px, int w, int h, int, int) {
        img::clouds(px, w, h, seed, difference, fg.data(), bg.data());
    });
}

void MainWindow::repeatFilter()
{
    if (!lastFilter_) return;
    if (Session* s = idleSession(); s && s->smartFilterTarget()) {
        repeatSmartFilter();
        return;
    }
    const LastFilter last = *lastFilter_;
    quickFilter(last.name, last.fn, last.pluginError, last.layerCopy, last.overlap);
}

namespace {
// Les réglages qui ont un calque de réglage : nom de Photoshop (nom du calque, sans le numéro) et boîte
struct AdjustmentLayerKind {
    img::Adjustment::Kind kind;
    const char* name;
    bool (*run)(QWidget*, Session*);
};
const AdjustmentLayerKind kAdjustmentLayers[] = {
    {img::Adjustment::Kind::BrightnessContrast, QT_TRANSLATE_NOOP("MainWindow", "Luminosité/Contraste"), runBrightnessContrast},
    {img::Adjustment::Kind::Levels, QT_TRANSLATE_NOOP("MainWindow", "Niveaux"), runLevels},
    {img::Adjustment::Kind::Curves, QT_TRANSLATE_NOOP("MainWindow", "Courbes"), runCurves},
    {img::Adjustment::Kind::Exposure, QT_TRANSLATE_NOOP("MainWindow", "Exposition"), runExposure},
    {img::Adjustment::Kind::Vibrance, QT_TRANSLATE_NOOP("MainWindow", "Vibrance"), runVibrance},
    {img::Adjustment::Kind::HueSaturation, QT_TRANSLATE_NOOP("MainWindow", "Teinte/Saturation"), runHueSaturation},
    {img::Adjustment::Kind::ColorBalance, QT_TRANSLATE_NOOP("MainWindow", "Balance des couleurs"), runColorBalance},
    {img::Adjustment::Kind::BlackWhite, QT_TRANSLATE_NOOP("MainWindow", "Noir et blanc"), runBlackWhite},
    {img::Adjustment::Kind::PhotoFilter, QT_TRANSLATE_NOOP("MainWindow", "Filtre photo"), runPhotoFilter},
    {img::Adjustment::Kind::ChannelMixer, QT_TRANSLATE_NOOP("MainWindow", "Mélangeur de couches"), runChannelMixer},
    {img::Adjustment::Kind::ColorLookup, QT_TRANSLATE_NOOP("MainWindow", "Correspondance de couleurs"), runColorLookup},
    {img::Adjustment::Kind::Invert, QT_TRANSLATE_NOOP("MainWindow", "Négatif"), nullptr},
    {img::Adjustment::Kind::Posterize, QT_TRANSLATE_NOOP("MainWindow", "Isohélie"), runPosterize},
    {img::Adjustment::Kind::Threshold, QT_TRANSLATE_NOOP("MainWindow", "Seuil"), runThreshold},
    {img::Adjustment::Kind::GradientMap, QT_TRANSLATE_NOOP("MainWindow", "Courbe de transfert de dégradé"), nullptr},
    {img::Adjustment::Kind::SelectiveColor, QT_TRANSLATE_NOOP("MainWindow", "Correction sélective"), runSelectiveColor},
};
// Premier nom libre « base n » parmi les calques du document
QString nextLayerName(const img::Document& doc, const QString& base)
{
    int n = 1;
    for (const img::Layer& l : doc.layers()) {
        const QString name = QString::fromStdString(l.name);
        bool ok = false;
        if (name.startsWith(base + QLatin1Char(' '))) {
            const int v = name.mid(base.size() + 1).toInt(&ok);
            if (ok) n = std::max(n, v + 1);
        }
    }
    return QStringLiteral("%1 %2").arg(base).arg(n);
}
const AdjustmentLayerKind* adjustmentLayerKind(img::Adjustment::Kind kind)
{
    for (const AdjustmentLayerKind& k : kAdjustmentLayers)
        if (k.kind == kind) return &k;
    return nullptr;
}
} // namespace

void MainWindow::updateProperties()
{
    if (propertiesPanel_) propertiesPanel_->setSession(currentSession());
}

// Panneau Réglages : « Ajouter un réglage », puis les boutons des calques de réglage en trois rangées, dans l'ordre de
// Photoshop ; un clic crée le calque de réglage au-dessus du calque actif
QWidget* MainWindow::adjustmentsPanel()
{
    using K = img::Adjustment::Kind;
    struct Button {
        K kind;
        const char* tip;
    };
    const std::vector<std::vector<Button>> rows = {
        {{K::BrightnessContrast, QT_TR_NOOP("Luminosité/Contraste")},
         {K::Levels, QT_TR_NOOP("Niveaux")},
         {K::Curves, QT_TR_NOOP("Courbes")},
         {K::Exposure, QT_TR_NOOP("Exposition")}},
        {{K::Vibrance, QT_TR_NOOP("Vibrance")},
         {K::HueSaturation, QT_TR_NOOP("Teinte/Saturation")},
         {K::ColorBalance, QT_TR_NOOP("Balance des couleurs")},
         {K::BlackWhite, QT_TR_NOOP("Noir et blanc")},
         {K::PhotoFilter, QT_TR_NOOP("Filtre photo")},
         {K::ChannelMixer, QT_TR_NOOP("Mélangeur de couches")},
         {K::ColorLookup, QT_TR_NOOP("Correspondance de la couleur")}},
        {{K::Invert, QT_TR_NOOP("Négatif")},
         {K::Posterize, QT_TR_NOOP("Isohélie")},
         {K::Threshold, QT_TR_NOOP("Seuil")},
         {K::GradientMap, QT_TR_NOOP("Courbe de transfert de dégradé")},
         {K::SelectiveColor, QT_TR_NOOP("Correction sélective")}},
    };
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(10, 8, 10, 8);
    v->addWidget(new QLabel(tr("Ajouter un réglage")));
    for (const auto& row : rows) {
        auto* h = new QHBoxLayout;
        h->setSpacing(2);
        for (const Button& b : row) {
            auto* button = new QToolButton;
            button->setIcon(icons::get(adjustmentIcon(b.kind)));
            button->setIconSize(QSize(18, 18));
            button->setAutoRaise(true);
            button->setToolTip(tr("Créer un calque de réglage %1").arg(tr(b.tip)));
            button->setObjectName(QStringLiteral("adjust-%1").arg(static_cast<int>(b.kind)));
            const K kind = b.kind;
            connect(button, &QToolButton::clicked, this, [this, kind] { newAdjustmentLayer(kind, false); });
            adjustmentButtons_.push_back(button);
            h->addWidget(button);
        }
        h->addStretch();
        v->addLayout(h);
    }
    v->addStretch();
    return w;
}

void MainWindow::newAdjustmentLayer(img::Adjustment::Kind kind, bool ask)
{
    Session* s = idleSession();
    const AdjustmentLayerKind* k = adjustmentLayerKind(kind);
    if (!s || !k) return;
    // Nom de Photoshop : le réglage suivi du premier numéro libre (« Niveaux 1 »)
    const QString base = tr(k->name);
    QString name = nextLayerName(s->doc(), base);
    img::BlendMode mode = img::BlendMode::Normal;
    int opacity = 100, color = 0;
    bool clip = false;
    if (ask) {
        const auto choice = askNewLayer(this, name, 1);
        if (!choice) return;
        name = choice->name;
        mode = choice->mode;
        opacity = choice->opacity;
        color = choice->color;
        clip = choice->clip;
    }
    img::Adjustment adj{.kind = kind};
    if (kind == img::Adjustment::Kind::GradientMap) // du premier plan vers l'arrière-plan, comme dans Photoshop
        adj.gradientStops = {{0.0f, {static_cast<float>(tools_.foreground.redF()), static_cast<float>(tools_.foreground.greenF()), static_cast<float>(tools_.foreground.blueF())}},
                             {1.0f, {static_cast<float>(tools_.background.redF()), static_cast<float>(tools_.background.greenF()), static_cast<float>(tools_.background.blueF())}}};
    const int created = s->newAdjustmentLayer(adj, name, tr(k->name), mode, opacity);
    s->amendLayerColor(color);
    if (clip) s->amendClipping(created);
    editAdjustmentLayer(created);
}


void MainWindow::newFillLayer(img::FillContent::Kind kind, bool ask)
{
    Session* s = idleSession();
    if (!s) return;
    // Noms de Photoshop : « Couleur unie 1 », « Dégradé 1 », « Motif 1 »
    const QString base = kind == img::FillContent::Kind::Solid ? tr("Couleur unie") : kind == img::FillContent::Kind::Gradient ? tr("Dégradé") : tr("Motif");
    QString name = nextLayerName(s->doc(), base);
    img::BlendMode mode = img::BlendMode::Normal;
    int opacity = 100, color = 0;
    bool clip = false;
    if (ask) {
        const auto choice = askNewLayer(this, name, 1);
        if (!choice) return;
        name = choice->name;
        mode = choice->mode;
        opacity = choice->opacity;
        color = choice->color;
        clip = choice->clip;
    }
    const auto rgb = [](const QColor& c) { return std::array<float, 3>{static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF())}; };
    // Comme Photoshop : la couleur de premier plan ; le dégradé du premier plan à l'arrière-plan, à 90°
    img::FillContent fill{.kind = kind, .color = rgb(tools_.foreground)};
    if (kind == img::FillContent::Kind::Gradient) fill.stops = {{0.0f, rgb(tools_.foreground)}, {1.0f, rgb(tools_.background)}};
    if (kind == img::FillContent::Kind::Pattern) setFillPattern(fill, tools_.pattern); // le motif choisi
    const int at = s->newFillLayer(fill, name, base, mode, opacity, false);
    if (at >= 0) s->doc().layer(at).color = static_cast<uint8_t>(color);
    if (at >= 0 && clip) s->doc().setClipped(at, true);
    const QString label = tr("Nouveau calque %1").arg(base);
    const bool ok = kind == img::FillContent::Kind::Solid      ? runSolidColorFill(this, s, at, label)
                    : kind == img::FillContent::Kind::Gradient ? runGradientFill(this, s, at, label)
                                                               : runPatternFill(this, s, at, label);
    if (!ok) s->revert(); // Annuler : pas de calque, comme dans Photoshop
}

void MainWindow::fadeDialog()
{
    Session* s = idleSession();
    if (!s) return;
    const std::optional<QString> what = s->fadeable();
    if (!what) return;
    // La boîte de Photoshop : Opacité, Mode, Aperçu
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Atténuer"));
    auto* form = new QFormLayout(&dlg);
    auto* opacityRow = new QHBoxLayout;
    auto* slider = new QSlider(Qt::Horizontal);
    slider->setRange(0, 100);
    slider->setValue(100);
    auto* opacity = new QSpinBox;
    opacity->setObjectName(QStringLiteral("fadeOpacity"));
    opacity->setRange(0, 100);
    opacity->setValue(100);
    opacity->setSuffix(QStringLiteral(" %"));
    opacityRow->addWidget(slider, 1);
    opacityRow->addWidget(opacity);
    connect(slider, &QSlider::valueChanged, opacity, &QSpinBox::setValue);
    connect(opacity, &QSpinBox::valueChanged, slider, &QSlider::setValue);
    auto* mode = new QComboBox;
    mode->setObjectName(QStringLiteral("fadeMode"));
    fillBlendModes(mode);
    selectBlendMode(mode, img::BlendMode::Normal);
    auto* preview = new QCheckBox(tr("Aperçu"));
    preview->setChecked(true);
    form->addRow(tr("Opacité :"), opacityRow);
    form->addRow(tr("Mode :"), mode);
    form->addRow(QString(), preview);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    const auto update = [&] {
        if (preview->isChecked()) s->fadePreview(opacity->value(), blendModeOf(mode));
        else s->fadePreview(100, img::BlendMode::Normal); // le résultat de l'opération, sans atténuation
    };
    connect(opacity, &QSpinBox::valueChanged, &dlg, update);
    connect(mode, &QComboBox::currentIndexChanged, &dlg, update);
    connect(preview, &QCheckBox::toggled, &dlg, update);
    if (dlg.exec() == QDialog::Accepted) {
        s->fadePreview(opacity->value(), blendModeOf(mode));
        s->endFade(true);
    } else {
        s->endFade(false);
    }
}

void MainWindow::newLayerDialog()
{
    Session* s = idleSession();
    if (!s) return;
    const auto l = askNewLayer(this, s->nextLayerName(), 2);
    if (!l) return;
    s->newLayer(l->name, l->color, l->mode, l->opacity, l->clip, l->neutral);
}

void MainWindow::editAdjustmentLayer(int index)
{
    Session* s = idleSession();
    if (!s || index < 0 || index >= s->doc().layerCount()) return;
    if (const auto& fill = s->doc().layer(index).fill) {
        if (fill->kind == img::FillContent::Kind::Solid) runSolidColorFill(this, s, index, tr("Modifier le calque de remplissage"));
        else if (fill->kind == img::FillContent::Kind::Gradient) runGradientFill(this, s, index, tr("Modifier le calque de remplissage"));
        else runPatternFill(this, s, index, tr("Modifier le calque de remplissage"));
        return;
    }
    if (!s->doc().layer(index).adjustment) return;
    const img::Adjustment current = *s->doc().layer(index).adjustment;
    const AdjustmentLayerKind* k = adjustmentLayerKind(current.kind);
    if (!k) return;
    // Comme Photoshop : les réglages sont dans le panneau Propriétés, montré au premier plan
    if (s->doc().active() != index) s->setActiveLayer(index);
    if (auto* d = docks_.value(QStringLiteral("properties"))) {
        d->toggleView(true);
        d->raise();
    }
}

void MainWindow::buildAdjustmentEditor(QWidget* host, int index)
{
    Session* s = currentSession();
    if (!s || index < 0 || index >= s->doc().layerCount() || !s->doc().layer(index).adjustment) return;
    const img::Adjustment current = *s->doc().layer(index).adjustment;
    const AdjustmentLayerKind* k = adjustmentLayerKind(current.kind);
    if (!k) return;
    const AdjustDialog::Embed embed(host, index, current);
    if (current.kind == img::Adjustment::Kind::GradientMap) runGradientMap(host, s, tools_.foreground, tools_.background);
    else if (k->run) k->run(host, s);
}

QMenu* MainWindow::adjustmentLayerMenu()
{
    auto* menu = new QMenu(this);
    menu->addAction(tr("Couleur unie…"), this, [this] { newFillLayer(img::FillContent::Kind::Solid, false); });
    menu->addAction(tr("Dégradé…"), this, [this] { newFillLayer(img::FillContent::Kind::Gradient, false); });
    menu->addAction(tr("Motif…"), this, [this] { newFillLayer(img::FillContent::Kind::Pattern, false); });
    // Mêmes groupes que le menu de Photoshop
    const int breaks[] = {4, 11};
    int i = 0;
    menu->addSeparator();
    for (const AdjustmentLayerKind& k : kAdjustmentLayers) {
        if (i == breaks[0] || i == breaks[1]) menu->addSeparator();
        const img::Adjustment::Kind kind = k.kind;
        menu->addAction(tr(k.name) + QStringLiteral("…"), this, [this, kind] { newAdjustmentLayer(kind, false); });
        ++i;
    }
    return menu;
}

Session* MainWindow::idleSession() const
{
    if (forcedSession_) return forcedSession_;
    CanvasWidget* c = currentCanvas();
    return c && !c->isStroking() ? c->session() : nullptr;
}

void MainWindow::imageSizeDialog()
{
    Session* s = idleSession();
    if (!s) return;
    if (const auto choice = askImageSize(this, s->doc().width(), s->doc().height(), img::kMaxDocumentSide, s->doc().resolution))
        s->resizeImage(choice->width, choice->height, choice->method, choice->resolution);
}

void MainWindow::canvasSizeDialog()
{
    Session* s = idleSession();
    if (!s) return;
    const auto choice = askCanvasSize(this, s->doc().width(), s->doc().height(), img::kMaxDocumentSide, s->doc().hasBackground(), s->doc().resolution);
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
        fill = ColorPickerDialog::getColor(tools_.background, this, tr("Couleur d'arrière-plan de la zone de travail"));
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

void MainWindow::modifySelection(int kind, const char* key, const QString& title, const QString& label, double min, double max, int decimals,
                                 bool boundsOption)
{
    Session* s = idleSession();
    if (!s || !s->doc().hasSelection()) return;
    // Comme Photoshop, la boîte reprend les dernières valeurs
    QSettings settings;
    const QString base = QStringLiteral("select/") + QLatin1String(key);
    ModifyChoice current{settings.value(base + QStringLiteral("/value"), kind == static_cast<int>(Session::Modify::Feather) ? 2.0 : 1.0).toDouble(),
                         settings.value(base + QStringLiteral("/bounds"), false).toBool()};
    const auto choice = askSelectionModify(this, title, label, min, max, decimals, current, boundsOption);
    if (!choice) return;
    settings.setValue(base + QStringLiteral("/value"), choice->value);
    settings.setValue(base + QStringLiteral("/bounds"), choice->atCanvasBounds);
    s->modifySelection(static_cast<Session::Modify>(kind), choice->value, choice->atCanvasBounds);
    if (kind == static_cast<int>(Session::Modify::Feather)) warnIfOutlineHidden(this, s->doc().selection());
}

// ---------------------------------------------------------------- transformation manuelle

void MainWindow::startTransform(int mode)
{
    CanvasWidget* c = currentCanvas();
    if (!c || c->isStroking()) return;
    // Un groupe ou plusieurs calques : tous leurs calques se transforment ; un verrouillé l'empêche
    if (const std::vector<int> many = c->session()->transformMembers(); !c->isTransforming() && !many.empty()) {
        for (int k : many)
            if (const img::Layer& l = c->session()->doc().layer(k); l.locks & (img::LockPosition | img::LockAll | img::LockPixels)) {
                QMessageBox::information(this, tr("Imagine"), tr("Impossible de transformer : le calque « %1 » est verrouillé.").arg(QString::fromStdString(l.name)));
                return;
            }
        if (!c->beginTransform(static_cast<CanvasWidget::TransformMode>(mode)))
            QMessageBox::information(this, tr("Imagine"), tr("Impossible de transformer : les calques sont vides."));
        return;
    }
    // Un calque de forme se transforme par son tracé
    const img::Layer* active = c->session()->doc().activeLayer();
    if (!c->isTransforming() && !(active && (active->shape || active->smart)) && !canPaint(c->session())) return;
    // Le verrou de position de l'utilisateur ; l'arrière-plan, lui, devient un calque à la validation
    if (const img::Layer* l = c->session()->doc().activeLayer(); !c->isTransforming() && l && (l->locks & (img::LockPosition | img::LockAll))) {
        QMessageBox::information(this, tr("Imagine"), tr("Impossible de transformer : la position du calque « %1 » est verrouillée.").arg(QString::fromStdString(l->name)));
        return;
    }
    if (!c->beginTransform(static_cast<CanvasWidget::TransformMode>(mode)))
        QMessageBox::information(this, tr("Imagine"), tr("Impossible de transformer : le calque ou la zone sélectionnée est vide."));
}

// Edition › Echelle basée sur le contenu : une boîte de transformation sans rotation ; les pixels passent à la
// nouvelle taille par coutures à la validation (règles de PhotoCraft)
void MainWindow::startContentAwareScale()
{
    CanvasWidget* c = currentCanvas();
    Session* s = idleSession();
    if (!c || !s || c->isStroking() || !canPaint(s)) return;
    QStringList channels;
    for (const img::AlphaChannel& ch : s->doc().channels) channels << QString::fromStdString(ch.name);
    optionsBar_->setAlphaChannels(channels);
    if (!c->beginContentAwareScale())
        QMessageBox::information(this, tr("Imagine"), tr("Impossible de mettre à l'échelle : le calque ou la zone sélectionnée est vide."));
}

// Edition › Transformation › Fractionner… : commence la déformation au besoin, puis arme le fractionnement
void MainWindow::splitWarp(int how)
{
    CanvasWidget* c = currentCanvas();
    if (!c) return;
    if (!c->isTransforming()) {
        startTransform(int(CanvasWidget::TransformMode::Warp));
        if (!c->isTransforming()) return;
    }
    c->warpSplit(static_cast<img::WarpSplit>(how));
    updateActions();
}

void MainWindow::addMask(int kind)
{
    Session* s = idleSession();
    if (s && s->addMask(static_cast<Session::MaskKind>(kind))) updateActions();
}

void MainWindow::settleTransforms(CanvasWidget* except)
{
    for (int i = 0; i < tabs_->count(); ++i)
        if (auto* c = canvasAt(i); c && c != except) {
            c->commitTransform();
            c->commitText();
        }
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

void MainWindow::updateInfoPointer(std::optional<QPointF> docPos)
{
    Session* s = currentSession();
    InfoPanel::Sample sample;
    if (s && docPos) {
        const QPoint px(static_cast<int>(std::floor(docPos->x())), static_cast<int>(std::floor(docPos->y())));
        sample.position = *docPos;
        sample.color = s->sampleColor(px, tools_.wand.sampleSize);
    }
    infoPanel_->setPointer(sample);
}

void MainWindow::updateInfo()
{
    Session* s = currentSession();
    if (!s) {
        infoPanel_->setPointer({});
        infoPanel_->setSelectionSize({});
        infoPanel_->setDocumentSizes({});
        infoPanel_->setSamplers({});
        return;
    }
    if (s->doc().hasSelection()) {
        const img::Rect b = s->doc().selection().bounds();
        infoPanel_->setSelectionSize(QSizeF(b.w, b.h));
    } else {
        infoPanel_->setSelectionSize({});
    }
    infoPanel_->setDocumentSizes(s->documentSizes());
    std::vector<std::optional<QColor>> colors;
    for (const QPoint& p : s->samplers()) colors.push_back(s->sampleColor(p, tools_.wand.sampleSize));
    infoPanel_->setSamplers(colors, s->samplerModes());
}

void MainWindow::updateActions()
{
    rulerChanged();
    updateInfo();
    if (CanvasWidget* c = currentCanvas()) optionsBar_->setViewAngle(c->viewAngle());
    Session* s = currentSession();
    optionsBar_->setPaintTarget(!s || s->targetHasTransparency(), !s || !s->editingMask());
    for (QAction* a : std::as_const(documentActions_)) a->setEnabled(s != nullptr);
    commands_[QStringLiteral("edit.undo")]->setEnabled(s && s->history().canUndo());
    commands_[QStringLiteral("edit.redo")]->setEnabled(s && s->history().canRedo());
    // Déformation de la marionnette : Annuler et Rétablir portent sur les épingles
    if (CanvasWidget* c = currentCanvas(); c && c->isPuppetWarping() && tools_.transform.puppet) {
        commands_[QStringLiteral("edit.undo")]->setEnabled(!tools_.transform.puppet->undo.empty());
        commands_[QStringLiteral("edit.redo")]->setEnabled(!tools_.transform.puppet->redo.empty());
    }
    if (CanvasWidget* c = currentCanvas(); c && c->isPerspectiveWarping() && tools_.transform.perspective) {
        commands_[QStringLiteral("edit.undo")]->setEnabled(!tools_.transform.perspective->undo.empty());
        commands_[QStringLiteral("edit.redo")]->setEnabled(!tools_.transform.perspective->redo.empty());
    }
    commands_[QStringLiteral("edit.toggleLastState")]->setEnabled(s && (s->history().canUndo() || s->canToggleBack()));
    commands_[QStringLiteral("file.revert")]->setEnabled(s && !s->path().isEmpty() && s->isModified());
    commands_[QStringLiteral("file.closeOthers")]->setEnabled(tabs_->count() > 1);
    commands_[QStringLiteral("file.export.colorLookupTables")]->setEnabled(s && !img::lutLayers(s->doc()).empty());
    commands_[QStringLiteral("type.pasteLoremIpsum")]->setEnabled(currentCanvas() && currentCanvas()->isEditingText());
    commands_[QStringLiteral("select.isolateLayers")]->setCheckable(true);
    commands_[QStringLiteral("select.isolateLayers")]->setChecked(layersPanel_->isolating());
    // Une disposition à N vignettes demande N documents ; la disposition en cours est cochée
    for (const auto& [id, layout] : arrangeLayouts()) {
        QAction* a = commands_[QLatin1String(id)];
        const int frames = DocumentArea::frames(layout);
        if (frames > 0) {
            a->setCheckable(true);
            a->setChecked(area_->layout() == layout && area_->frameCount() > 0);
            a->setEnabled(tabs_->count() >= frames);
        }
    }
    commands_[QStringLiteral("window.arrange.floatInWindow")]->setEnabled(s && !area_->isFloating(currentCanvas()));
    for (const char* id : {"window.arrange.matchZoom", "window.arrange.matchLocation", "window.arrange.matchRotation", "window.arrange.matchAll"})
        commands_[QLatin1String(id)]->setEnabled(tabs_->count() > 1);
    const bool selected = s && s->doc().hasSelection();
    // Comme dans Photoshop : couper, copier et effacer demandent une sélection
    for (const char* id : {"edit.cut", "edit.copy", "edit.copyMerged", "edit.clear"}) commands_[QLatin1String(id)]->setEnabled(selected);
    if (s && tools_.tool == Tool::Note && s->selectedNote() >= 0) commands_[QStringLiteral("edit.clear")]->setEnabled(true);
    const bool clip = s && QApplication::clipboard()->mimeData() && QApplication::clipboard()->mimeData()->hasImage();
    commands_[QStringLiteral("edit.paste")]->setEnabled(clip);
    commands_[QStringLiteral("edit.pasteSpecial.pasteInPlace")]->setEnabled(clip);
    // Coller dedans et dehors demandent une sélection
    commands_[QStringLiteral("edit.pasteSpecial.pasteInto")]->setEnabled(clip && s && s->doc().hasSelection());
    commands_[QStringLiteral("edit.pasteSpecial.pasteOutside")]->setEnabled(clip && s && s->doc().hasSelection());
    commands_[QStringLiteral("image.crop")]->setEnabled(selected);
    // Alignement : un calque avec un contenu ; répartition : trois calques
    {
        const bool align = s && s->canAlign(), distribute = s && s->canDistribute();
        for (const char* k : {"topEdges", "verticalCenters", "bottomEdges", "leftEdges", "horizontalCenters", "rightEdges"}) {
            commands_[QStringLiteral("layer.align.") + QLatin1String(k)]->setEnabled(align);
            commands_[QStringLiteral("layer.distribute.") + QLatin1String(k)]->setEnabled(distribute);
        }
        commands_[QStringLiteral("layer.distribute.horizontally")]->setEnabled(distribute);
        commands_[QStringLiteral("layer.distribute.vertically")]->setEnabled(distribute);
        optionsBar_->setAlignState(align, distribute);
    }
    // Styles de calque
    {
        const int active = s ? s->doc().active() : -1;
        const bool styleable = s && s->canStyle(active);
        const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
        const bool styled = styleable && l && l->style && !l->style->items.empty();
        for (const char* id : {"layer.layerStyle.blendingOptions", "layer.layerStyle.bevelEmboss", "layer.layerStyle.stroke", "layer.layerStyle.innerShadow",
                               "layer.layerStyle.innerGlow", "layer.layerStyle.satin", "layer.layerStyle.colorOverlay", "layer.layerStyle.gradientOverlay",
                               "layer.layerStyle.patternOverlay", "layer.layerStyle.outerGlow", "layer.layerStyle.dropShadow"})
            commands_[QLatin1String(id)]->setEnabled(styleable);
        commands_[QStringLiteral("layer.layerStyle.copyLayerStyle")]->setEnabled(styleable);
        commands_[QStringLiteral("layer.layerStyle.pasteLayerStyle")]->setEnabled(styleable && styleClipboard_.has_value());
        commands_[QStringLiteral("layer.layerStyle.clear")]->setEnabled(styled);
        commands_[QStringLiteral("layer.layerStyle.scaleEffects")]->setEnabled(styled);
        commands_[QStringLiteral("layer.rasterize.layerStyle")]->setEnabled(styled && l->hasPixels() && !l->text);
        commands_[QStringLiteral("layer.layerStyle.createLayer")]->setEnabled(styled && l->style->enabled && !l->group);
        commands_[QStringLiteral("layer.layerStyle.globalLight")]->setEnabled(s != nullptr);
        stylesPanel_->setStyleable(styleable);
        commands_[QStringLiteral("select.saveSelection")]->setEnabled(s && s->doc().hasSelection());
        commands_[QStringLiteral("layer.copyCSS")]->setEnabled(s && img::canCopyCss(s->doc()));
        {
            // Rechercher et remplacer du texte : grisé quand tout le texte du document est verrouillé (PhotoCraft)
            bool anyText = false, editable = false;
            for (int i = 0; s && i < s->doc().layerCount(); ++i)
                if (const img::Layer& l = s->doc().layer(i); l.text) {
                    anyText = true;
                    editable = editable || !(l.locks & img::LockAll);
                }
            commands_[QStringLiteral("edit.findAndReplaceText")]->setEnabled(s && (!anyText || editable));
        }
        bool sources = s && !s->doc().channels.empty();
        if (const img::Layer* a = s ? s->doc().activeLayer() : nullptr) sources = sources || a->hasPixels() || a->mask;
        commands_[QStringLiteral("select.loadSelection")]->setEnabled(sources);
        commands_[QStringLiteral("layer.linkLayers")]->setEnabled(s && s->canLinkLayers());
        commands_[QStringLiteral("layer.linkLayers")]->setText(s && s->selectedLayersLinked() ? tr("Délier les calques") : tr("Lier les calques"));
        commands_[QStringLiteral("layer.selectLinkedLayers")]->setEnabled(s && s->doc().activeLayer() && s->doc().activeLayer()->link);
        commands_[QStringLiteral("layer.hideLayers")]->setText(s && s->selectedLayersHidden() ? tr("Afficher les calques") : tr("Masquer les calques"));
        commands_[QStringLiteral("edit.stroke")]->setEnabled(s && s->canStroke());
        commands_[QStringLiteral("select.transformSelection")]->setEnabled(s && s->doc().hasSelection() && !s->isTransforming());
        for (const char* id : {"filter.render.flame", "filter.render.pictureFrame", "filter.render.tree"})
            commands_[QLatin1String(id)]->setEnabled(s && !s->isTransforming());
        for (const char* id : {"layer.combineShapes.unite", "layer.combineShapes.subtractFrontShape", "layer.combineShapes.intersectShapeAreas",
                               "layer.combineShapes.excludeOverlappingShapes", "layer.combineShapes.mergeShapeComponents"})
            commands_[QLatin1String(id)]->setEnabled(s && !s->isTransforming() && s->canCombineShapes());
        {
            bool histories = false;
            for (int i = 0; i < tabs_->count(); ++i)
                if (auto* c = canvasAt(i); c && c->session()->history().count() > 1) histories = true;
            commands_[QStringLiteral("edit.purge.undo")]->setEnabled(s && s->history().canUndo());
            commands_[QStringLiteral("edit.purge.clipboard")]->setEnabled(canPurgeClipboard());
            commands_[QStringLiteral("edit.purge.histories")]->setEnabled(histories);
            commands_[QStringLiteral("edit.purge.all")]->setEnabled(histories || canPurgeClipboard());
        }
        commands_[QStringLiteral("layer.delete.hiddenLayers")]->setEnabled(s && s->hasHiddenLayers());
        commands_[QStringLiteral("image.applyImage")]->setEnabled(s && s->doc().activeLayer() && s->doc().activeLayer()->hasPixels() && !s->doc().activeLayer()->group);
        {
            int blocks = 0;
            if (s)
                for (int i : s->doc().selectedBlocks()) blocks += !s->doc().layer(i).background;
            commands_[QStringLiteral("layer.arrange.reverse")]->setEnabled(blocks >= 2);
        }
        for (const char* id : {"layer.matting.removeBlackMatte", "layer.matting.removeWhiteMatte", "layer.matting.defringe"})
            commands_[QLatin1String(id)]->setEnabled(s && s->canMatte());
        commands_[QStringLiteral("layer.renameLayer")]->setEnabled(s && s->doc().activeLayer());
        // Atténuer : le nom de la dernière opération, comme dans Photoshop (« Atténuer Flou gaussien… »)
        const std::optional<QString> fade = s ? s->fadeable() : std::nullopt;
        commands_[QStringLiteral("edit.fade")]->setEnabled(fade.has_value());
        commands_[QStringLiteral("file.export.quickExportAsPng")]->setText(tr("Exportation rapide au format %1").arg(prefs_.quickSuffix().toUpper()));
        commands_[QStringLiteral("edit.fade")]->setText(fade ? tr("Atténuer %1…").arg(*fade) : tr("Atténuer…"));
        // Mode Masque : la commande est cochée, le bouton de la barre d'outils aussi
        QAction* quick = commands_[QStringLiteral("select.editInQuickMaskMode")];
        quick->setCheckable(true);
        quick->setChecked(s && s->inQuickMask());
        toolBox_->quickMaskButton()->setChecked(s && s->inQuickMask());
        toolBox_->quickMaskButton()->setEnabled(s != nullptr);
        bool anyStyle = false, anyShown = false;
        for (int k = 0; s && k < s->doc().layerCount(); ++k)
            if (const auto& st = s->doc().layer(k).style) {
                anyStyle = true;
                anyShown = anyShown || st->enabled;
            }
        QAction* hide = commands_[QStringLiteral("layer.layerStyle.hideAllEffects")];
        hide->setEnabled(anyStyle);
        hide->setText(anyStyle && !anyShown ? tr("Afficher tous les effets") : tr("Masquer tous les effets"));
    }
    // Repères
    {
        const bool guides = s && !s->doc().guides.empty();
        commands_[QStringLiteral("view.clearGuides")]->setEnabled(guides);
        commands_[QStringLiteral("view.clearCanvasGuides")]->setEnabled(guides);
        const CanvasWidget* c = currentCanvas();
        const bool chosen = c && !c->selectedGuides().empty();
        commands_[QStringLiteral("view.clearSelectedGuides")]->setEnabled(chosen);
        commands_[QStringLiteral("view.editSelectedGuides")]->setEnabled(chosen);
        const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
        commands_[QStringLiteral("view.newGuidesFromShape")]->setEnabled(l && l->shape && l->vmask && l->vmask->path.controlBounds().has_value());
        // Les cibles du magnétisme suivent la case Magnétisme, comme dans Photoshop
        for (const char* id : {"view.snapTo.guides", "view.snapTo.grid", "view.snapTo.layers", "view.snapTo.slices", "view.snapTo.documentBounds",
                               "view.snapTo.all", "view.snapTo.none"})
            commands_[QLatin1String(id)]->setEnabled(viewExtras_.snap);
    }
    // Tranches
    commands_[QStringLiteral("view.clearSlices")]->setEnabled(s && !s->doc().slices.empty() && !s->slicesLocked());
    commands_[QStringLiteral("view.lockSlices")]->setChecked(s && s->slicesLocked());
    {
        const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
        commands_[QStringLiteral("layer.newLayerBasedSlice")]->setEnabled(l && l->hasPixels() && !img::contentBounds(*l).intersected(s->doc().bounds()).empty());
    }
    if (s) {
        int user = 0;
        for (const uint32_t id : s->selectedSlices()) user += s->slice(id) != nullptr;
        optionsBar_->setSliceState(user, s->selectedAutoSlice().has_value() && !s->slicesLocked(), !s->doc().guides.empty() && !s->slicesLocked());
    } else {
        optionsBar_->setSliceState(0, false, false);
    }
    // Réglages : sur des pixels modifiables (pas un groupe, pas un calque aux pixels verrouillés)
    for (const char* id : {"image.adjustments.invert", "image.adjustments.desaturate", "image.adjustments.equalize",
                           "image.adjustments.brightnessContrast", "image.adjustments.posterize", "image.adjustments.threshold",
                           "image.adjustments.exposure", "image.adjustments.hueSaturation", "image.adjustments.levels",
                           "image.adjustments.curves", "image.adjustments.vibrance", "image.adjustments.colorBalance",
                           "image.adjustments.blackWhite", "image.adjustments.photoFilter", "image.adjustments.channelMixer",
                           "image.adjustments.selectiveColor", "image.adjustments.gradientMap",
                           "image.adjustments.shadowsHighlights", "image.adjustments.colorLookup",
                           "image.adjustments.replaceColor", "image.adjustments.matchColor"})
        commands_[QLatin1String(id)]->setEnabled(s && s->canAdjust());
    commands_[QStringLiteral("image.adjustments.hdrToning")]->setEnabled(s && !s->doc().hasSelection());
    // Filtres : sur des pixels modifiables, comme les réglages
    const bool smartTarget = s && s->smartFilterTarget(); // objet dynamique : les filtres deviennent des filtres dynamiques
    for (const char* id : {"filter.blur.average", "filter.blur.blur", "filter.blur.blurMore", "filter.blur.boxBlur", "filter.stylize.oilPaint", "filter.stylize.extrude", "filter.noise.reduceNoise", "filter.render.lensFlare", "filter.blur.shapeBlur", "filter.render.lightingEffects", "filter.blur.lensBlur", "filter.distort.displace", "filter.blurGallery.fieldBlur", "filter.blurGallery.irisBlur", "filter.blurGallery.tiltShift", "filter.blurGallery.pathBlur", "filter.blurGallery.spinBlur",
                           "filter.blur.gaussianBlur", "filter.blur.surfaceBlur", "filter.noise.addNoise", "filter.noise.despeckle",
                           "filter.noise.dustAndScratches", "filter.noise.median", "filter.sharpen.sharpen",
                           "filter.sharpen.sharpenMore", "filter.sharpen.sharpenEdges", "filter.sharpen.unsharpMask",
                           "filter.other.highPass", "filter.other.minimum", "filter.other.maximum", "filter.other.offset",
                           "filter.pixelate.mosaic", "filter.stylize.emboss", "filter.stylize.findEdges", "filter.stylize.solarize",
                           "filter.blur.motionBlur", "filter.blur.radialBlur", "filter.distort.twirl", "filter.distort.pinch",
                           "filter.distort.spherize", "filter.distort.ripple", "filter.distort.wave", "filter.distort.polarCoordinates",
                           "filter.stylize.diffuse", "filter.stylize.traceContour", "filter.stylize.wind", "filter.pixelate.facet",
                           "filter.pixelate.fragment", "filter.render.clouds", "filter.render.differenceClouds",
                           "filter.video.deInterlace", "filter.video.ntscColors", "filter.other.custom", "filter.other.hsbHsl",
                           "filter.pixelate.crystallize", "filter.pixelate.pointillize", "filter.pixelate.mezzotint",
                           "filter.pixelate.colorHalftone", "filter.distort.shear", "filter.distort.zigZag",
                           "filter.blur.smartBlur", "filter.sharpen.smartSharpen", "filter.render.fibers", "filter.stylize.tiles"})
        commands_[QLatin1String(id)]->setEnabled(s && (s->canAdjust() || (smartTarget && smartFilterAllowed(QLatin1String(id)))));
    commands_[QStringLiteral("filter.lastFilter")]->setEnabled(
        s && lastFilter_ &&
        (smartTarget ? lastFilter_->name == lastFilterName_ && smartFilterAllowed(lastFilterCommand_) : s->canAdjust(lastFilter_->layerCopy)));
    for (QAction* a : pluginActions_) a->setEnabled(s && s->canAdjust(a->property("layerCopy").toBool()));
    {
        const img::Layer* active = s ? s->doc().activeLayer() : nullptr;
        bool anyFill = false;
        if (s)
            for (const img::Layer& l : s->doc().layers()) anyFill = anyFill || l.fill;
        commands_[QStringLiteral("layer.rasterize.fillContent")]->setEnabled(active && active->fill);
        commands_[QStringLiteral("layer.rasterize.layer")]->setEnabled(active && (active->fill || active->vmask || active->text || active->smart));
        // Objets dynamiques : la plupart des commandes demandent un objet actif ; les objets liés, un objet lié
        const img::SmartObject* sm = active ? active->smart.get() : nullptr;
        const bool linked = sm && !sm->linkedPath.empty();
        bool anyLinked = false;
        if (s)
            for (const img::Layer& l : s->doc().layers()) anyLinked = anyLinked || (l.smart && !l.smart->linkedPath.empty());
        commands_[QStringLiteral("layer.smartObjects.convertToSmartObject")]->setEnabled(active);
        commands_[QStringLiteral("filter.convertForSmartFilters")]->setEnabled(active && !sm);
        commands_[QStringLiteral("layer.layerContentOptions")]->setEnabled(active && (active->adjustment || active->fill));
        commands_[QStringLiteral("layer.maskAllObjects")]->setEnabled(active && !(active->locks & img::LockAll));
        {
            // Calque › Filtre dynamique : les libellés suivent l'état, comme dans Photoshop
            const bool filtered = sm && !sm->filters.empty() && !(active->locks & img::LockAll);
            const bool mask = filtered && sm->filterMask;
            QAction* all = commands_[QStringLiteral("layer.smartFilter.disableSmartFilters")];
            all->setEnabled(filtered);
            all->setText(filtered && !sm->filtersEnabled ? tr("Activer les filtres dynamiques") : tr("Désactiver les filtres dynamiques"));
            QAction* maskOn = commands_[QStringLiteral("layer.smartFilter.disableFilterMask")];
            maskOn->setEnabled(mask);
            maskOn->setText(mask && !sm->filterMask->enabled ? tr("Activer le masque filtrant") : tr("Désactiver le masque filtrant"));
            commands_[QStringLiteral("layer.smartFilter.deleteFilterMask")]->setEnabled(mask);
            commands_[QStringLiteral("layer.smartFilter.blendingOptions")]->setEnabled(filtered);
            commands_[QStringLiteral("layer.smartFilter.clearSmartFilters")]->setEnabled(filtered);
        }
        for (const char* id : {"layer.smartObjects.newSmartObjectViaCopy", "layer.smartObjects.editContents", "layer.smartObjects.resetTransform",
                               "layer.smartObjects.relinkToFile", "layer.smartObjects.replaceContents", "layer.smartObjects.exportContents",
                               "layer.smartObjects.convertToLayers", "layer.smartObjects.rasterize", "layer.rasterize.smartObject"})
            commands_[QLatin1String(id)]->setEnabled(sm);
        for (const char* id : {"layer.smartObjects.revealInFinder", "layer.smartObjects.updateModifiedContent", "layer.smartObjects.convertToEmbedded"})
            commands_[QLatin1String(id)]->setEnabled(linked);
        commands_[QStringLiteral("layer.smartObjects.convertToLinked")]->setEnabled(sm && !linked);
        commands_[QStringLiteral("layer.smartObjects.embedAllLinked")]->setEnabled(anyLinked);
        commands_[QStringLiteral("layer.smartObjects.updateAllModifiedContent")]->setEnabled(anyLinked);
        {
            int mode = -1;
            for (const char* id : {"layer.smartObjects.stackMode.none", "layer.smartObjects.stackMode.entropy", "layer.smartObjects.stackMode.kurtosis",
                                   "layer.smartObjects.stackMode.maximum", "layer.smartObjects.stackMode.mean", "layer.smartObjects.stackMode.median",
                                   "layer.smartObjects.stackMode.minimum", "layer.smartObjects.stackMode.range", "layer.smartObjects.stackMode.skewness",
                                   "layer.smartObjects.stackMode.standardDeviation", "layer.smartObjects.stackMode.summation",
                                   "layer.smartObjects.stackMode.variance"}) {
                QAction* a = commands_[QLatin1String(id)];
                a->setEnabled(sm);
                a->setChecked(sm && (mode < 0 ? !sm->stackMode : sm->stackMode && static_cast<int>(*sm->stackMode) == mode));
                ++mode;
            }
        }
        // Menu Texte : sur le calque de texte actif
        const img::TextContent* text = active ? active->text.get() : nullptr;
        commands_[QStringLiteral("layer.rasterize.type")]->setEnabled(text);
        for (const char* id : {"type.rasterizeTypeLayer", "type.createWorkPath", "type.convertToShape"}) commands_[QLatin1String(id)]->setEnabled(text);
        commands_[QStringLiteral("type.convertToParagraphText")]->setEnabled(text && !text->box);
        commands_[QStringLiteral("type.convertToPointText")]->setEnabled(text && text->box);
        commands_[QStringLiteral("type.warpText")]->setEnabled(text);
        // Polices manquantes : grisé s'il n'y en a pas, comme dans Photoshop
        const bool missing = !missingFonts(s).isEmpty();
        commands_[QStringLiteral("type.replaceAllMissingFonts")]->setEnabled(missing);
        commands_[QStringLiteral("type.resolveMissingFonts")]->setEnabled(missing);
        commands_[QStringLiteral("type.saveDefaultTypeStyles")]->setEnabled(s);
        commands_[QStringLiteral("type.loadDefaultTypeStyles")]->setEnabled(s && defaultTextStyles().has_value());
        for (QToolButton* b : optionsBar_->findChildren<QToolButton*>(QStringLiteral("textWarp"))) b->setEnabled(text || (currentCanvas() && currentCanvas()->isEditingText()));
        // Affichage › Format des pixels : le préréglage du document actif ; Correction grisée pour des pixels carrés
        {
            CanvasWidget* c = currentCanvas();
            for (const auto& [id, ratio] : kPixelAspects) {
                QAction* a = commands_[QLatin1String(id)];
                a->setCheckable(true);
                a->setEnabled(c);
                a->setChecked(c && std::abs(c->pixelAspect() - ratio) < 1e-4);
            }
            commands_[QStringLiteral("view.pixelAspectRatio.custom")]->setEnabled(c);
            static const char* proofIds[] = {"view.proofSetup.workingCmyk", "view.proofSetup.workingCyanPlate", "view.proofSetup.workingMagentaPlate",
                                             "view.proofSetup.workingYellowPlate", "view.proofSetup.workingBlackPlate", "view.proofSetup.workingCmyPlate",
                                             "view.proofSetup.legacyMacintoshRgb", "view.proofSetup.internetStandardRgb", "view.proofSetup.monitorRgb",
                                             "view.proofSetup.colorBlindnessProtanopia", "view.proofSetup.colorBlindnessDeuteranopia"};
            for (size_t k = 0; k < std::size(proofIds); ++k) {
                QAction* a = commands_[QLatin1String(proofIds[k])];
                a->setCheckable(true);
                a->setEnabled(c);
                a->setChecked(c && static_cast<size_t>(c->proofKind()) == k);
            }
            QAction* proofOn = commands_[QStringLiteral("view.proofColors")];
            proofOn->setCheckable(true);
            proofOn->setEnabled(c);
            proofOn->setChecked(c && c->proofColors());
            QAction* pattern = commands_[QStringLiteral("view.patternPreview")];
            pattern->setCheckable(true);
            pattern->setChecked(patternPreview_);
            QAction* pixelArt = commands_[QStringLiteral("view.pixelArtPreview")];
            pixelArt->setCheckable(true);
            pixelArt->setChecked(pixelArtPreview_);
            QAction* flip = commands_[QStringLiteral("view.flipHorizontal")];
            flip->setCheckable(true);
            flip->setEnabled(c);
            flip->setChecked(c && c->viewFlipped());
            QAction* correction = commands_[QStringLiteral("view.pixelAspectRatioCorrection")];
            correction->setCheckable(true);
            correction->setEnabled(c && std::abs(c->pixelAspect() - 1) > 1e-4);
            correction->setChecked(aspectCorrection_);
        }
        // Texte › OpenType : coché selon le calque de texte actif (ou le texte en cours de saisie)
        {
            const img::TextContent* ot = currentCanvas() && currentCanvas()->isEditingText() ? &tools_.text : text;
            for (const auto& [id, bit] : kOpenTypeToggles) {
                QAction* a = commands_[QLatin1String(id)];
                a->setCheckable(true);
                a->setEnabled(ot);
                a->setChecked(ot && (ot->openType & bit));
            }
            for (int i = 0; i < 9; ++i) {
                QAction* a = commands_[QLatin1String(kNumeralIds[i])];
                a->setCheckable(true);
                a->setEnabled(ot);
                a->setChecked(ot && (ot->openType & kNumeralMask) == kNumeralBits[i]);
            }
            for (int n = 0; n < 20; ++n) {
                QAction* a = commands_[QStringLiteral("type.openType.stylisticSets.set%1").arg(n + 1)];
                a->setCheckable(true);
                a->setEnabled(ot);
                a->setChecked(ot && (ot->stylisticSets & (1u << n)));
            }
        }
        static const char* const aaIds[7] = {"type.antiAlias.none",   "type.antiAlias.sharp",      "type.antiAlias.crisp",  "type.antiAlias.strong",
                                             "type.antiAlias.smooth", "type.antiAlias.windowsLcd", "type.antiAlias.windows"};
        for (int i = 0; i < 7; ++i) {
            QAction* a = commands_[QLatin1String(aaIds[i])];
            a->setCheckable(true);
            a->setEnabled(text);
            a->setChecked(text && static_cast<int>(text->antialias) == i);
        }
        for (const bool v : {false, true}) {
            QAction* a = commands_[v ? QStringLiteral("type.orientation.vertical") : QStringLiteral("type.orientation.horizontal")];
            a->setCheckable(true);
            a->setEnabled(text);
            a->setChecked(text && text->vertical == v);
        }
        commands_[QStringLiteral("layer.rasterize.shape")]->setEnabled(active && active->shape);
        commands_[QStringLiteral("layer.rasterize.vectorMask")]->setEnabled(active && active->vmask);
        bool anyText = false;
        if (s)
            for (const img::Layer& l : s->doc().layers()) anyText = anyText || l.text || l.vmask;
        commands_[QStringLiteral("layer.rasterize.allLayers")]->setEnabled(anyFill || anyText);
        // Même commande, libellé selon le calque actif, comme dans Photoshop
        const bool clipped = active && active->clipped;
        QAction* clip = commands_[QStringLiteral("layer.createClippingMask")];
        clip->setText(clipped ? tr("Annuler le masque d'écrêtage") : tr("Créer un masque d'écrêtage"));
        clip->setEnabled(s && (clipped || s->doc().canClip(s->doc().active())));
    }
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
    // Plans de travail et cadres (conditions de PhotoCraft)
    {
        const img::Document* d = s ? &s->doc() : nullptr;
        bool freeLayers = d != nullptr, unframed = d != nullptr, boards = false;
        if (d) {
            const std::vector<int> blocks = d->selectedBlocks();
            freeLayers = unframed = !blocks.empty();
            for (int k : blocks) {
                freeLayers = freeLayers && img::artboardOf(*d, k) < 0 && !d->layer(k).background;
                unframed = unframed && img::frameOf(*d, k) < 0 && !d->layer(k).artboard;
            }
            for (const img::Layer& l : d->layers()) boards = boards || l.artboard;
        }
        commands_[QStringLiteral("layer.new.artboard")]->setEnabled(d);
        commands_[QStringLiteral("layer.new.artboardFromGroup")]->setEnabled(layer && layer->group && !layer->artboard && !layer->frame);
        commands_[QStringLiteral("layer.new.artboardFromLayers")]->setEnabled(freeLayers);
        commands_[QStringLiteral("layer.new.frameFromLayers")]->setEnabled(unframed);
        commands_[QStringLiteral("layer.frame.convert")]->setEnabled(layer && (layer->shape || layer->text) && d && img::frameOf(*d, d->active()) < 0);
        commands_[QStringLiteral("view.show.artboardNames")]->setEnabled(boards);
        commands_[QStringLiteral("file.export.artboardsToFiles")]->setEnabled(boards);
        commands_[QStringLiteral("file.export.layerCompsToFiles")]->setEnabled(d && !d->comps.list.empty());
        commands_[QStringLiteral("file.export.artboardsToPdf")]->setEnabled(boards);
        commands_[QStringLiteral("view.fitArtboardOnScreen")]->setEnabled(d && img::artboardOf(*d, d->active()) >= 0);
        commands_[QStringLiteral("view.clearSelectedArtboardGuides")]->setEnabled(
            d && img::withoutArtboardGuides(*d, img::artboardOf(*d, d->active())).size() != d->guides.size());
    }
    commands_[QStringLiteral("layer.new.backgroundFromLayer")]->setEnabled(s && !s->doc().hasBackground() && layer && !layer->group);
    for (const char* id : {"layer.layerMask.delete", "layer.layerMask.apply", "layer.layerMask.enabled", "layer.layerMask.linked"})
        commands_[QLatin1String(id)]->setEnabled(mask);
    commands_[QStringLiteral("layer.layerMask.enabled")]->setText(mask && layer->mask->enabled ? tr("Désactiver le masque de fusion")
                                                                                                 : tr("Activer le masque de fusion"));
    commands_[QStringLiteral("layer.layerMask.linked")]->setText(mask && layer->mask->linked ? tr("Délier le masque de fusion")
                                                                                               : tr("Lier le masque de fusion"));
    // Masque vectoriel : un calque de forme a déjà le sien (sa forme)
    const bool vmask = layer && layer->vmask, shape = layer && layer->shape;
    for (const char* id : {"layer.vectorMask.revealAll", "layer.vectorMask.hideAll"})
        commands_[QLatin1String(id)]->setEnabled(layer && !vmask && !layer->group);
    commands_[QStringLiteral("layer.vectorMask.currentPath")]->setEnabled(layer && !vmask && !layer->group && s->activePath() >= 0);
    commands_[QStringLiteral("layer.vectorMask.delete")]->setEnabled(vmask && !shape);
    commands_[QStringLiteral("edit.defineCustomShape")]->setEnabled(s && s->pathAt(s->activePath()) && !s->pathAt(s->activePath())->empty());
    commands_[QStringLiteral("layer.vectorMask.enabled")]->setEnabled(vmask && !shape);
    commands_[QStringLiteral("layer.vectorMask.linked")]->setEnabled(vmask);
    commands_[QStringLiteral("layer.vectorMask.enabled")]->setText(vmask && layer->vmask->enabled ? tr("Désactiver le masque vectoriel")
                                                                                                    : tr("Activer le masque vectoriel"));
    commands_[QStringLiteral("layer.vectorMask.linked")]->setText(vmask && layer->vmask->linked ? tr("Délier le masque vectoriel")
                                                                                                  : tr("Lier le masque vectoriel"));
    // Groupes et ordre de la pile
    const bool group = layer && layer->group, inGroup = layer && layer->depth > 0;
    commands_[QStringLiteral("layer.ungroupLayers")]->setEnabled(group || inGroup);
    const bool several = s && s->doc().selectedBlocks().size() > 1;
    commands_[QStringLiteral("layer.mergeLayers")]->setEnabled(s && (several || s->doc().canMergeDown(s->doc().active())));
    commands_[QStringLiteral("layer.mergeLayers")]->setText(several ? tr("Fusionner les calques") : group ? tr("Fusionner le groupe")
                                                                                                         : tr("Fusionner avec le calque inférieur"));
    // Un groupe, ou plusieurs calques : les transformations emportent tous leurs calques, comme Photoshop ; Remplir et
    // l'échelle basée sur le contenu restent pour un calque seul
    const std::vector<int> members = s ? s->transformMembers() : std::vector<int>{};
    const bool many = !members.empty();
    bool manyText = false; // un calque de texte parmi eux : ni torsion, ni perspective, ni déformation
    for (int k : members) manyText = manyText || s->doc().layer(k).text;
    for (const char* id : {"edit.freeTransform", "edit.transform.scale", "edit.transform.rotate", "edit.transform.skew", "edit.transform.again",
                           "edit.transform.rotate180", "edit.transform.rotate90Cw", "edit.transform.rotate90Ccw", "edit.transform.flipHorizontal",
                           "edit.transform.flipVertical", "edit.fill", "edit.transform.distort", "edit.transform.perspective", "edit.transform.warp",
                           "edit.transform.splitWarpHorizontally", "edit.transform.splitWarpVertically", "edit.transform.splitWarpCrosswise",
                           "edit.transform.removeWarpSplit", "edit.contentAwareScale"})
        if (QAction* a = commands_.value(QLatin1String(id))) {
            const std::string_view sid(id);
            if (many) {
                a->setEnabled(sid != "edit.fill" && sid != "edit.contentAwareScale");
                continue;
            }
            a->setEnabled(s && !(group && !s->editingMask()) &&
                          !(layer && ((layer->adjustment && !(layer->mask && std::string_view(id) != "edit.contentAwareScale")) || (layer->fill && !layer->shape)) &&
                            std::string_view(id) != "edit.fill") &&
                          !(layer && layer->shape && std::string_view(id) == "edit.fill")); // un calque de forme se transforme par son tracé
        }
    // Un calque de texte ne se tord pas (Photoshop grise Torsion et Perspective)
    if ((layer && layer->text && !many) || manyText)
        for (const char* id : {"edit.transform.distort", "edit.transform.perspective", "edit.transform.warp", "edit.transform.splitWarpHorizontally",
                               "edit.transform.splitWarpVertically", "edit.transform.splitWarpCrosswise", "edit.transform.removeWarpSplit"})
            commands_[QLatin1String(id)]->setEnabled(false);
    // Déformation de la marionnette : un calque de pixels seul, ni arrière-plan ni verrouillé (PhotoCraft)
    if (QAction* a = commands_.value(QStringLiteral("edit.puppetWarp"))) a->setEnabled(s && s->canPuppetWarp());
    if (QAction* a = commands_.value(QStringLiteral("edit.perspectiveWarp"))) a->setEnabled(s && s->canPuppetWarp());
    // Echelle basée sur le contenu : un calque de pixels seulement (PhotoCraft)
    if (layer && (layer->shape || layer->text || layer->smart)) commands_[QStringLiteral("edit.contentAwareScale")]->setEnabled(false);
    // Supprimer le fractionnement : seulement pendant une déformation fractionnée
    if (CanvasWidget* c = currentCanvas(); QAction* a = commands_.value(QStringLiteral("edit.transform.removeWarpSplit"))) {
        const auto& w = tools_.transform.warp;
        a->setEnabled(a->isEnabled() && c && c->isTransforming() && w && w->mesh && (w->mesh->us.size() > 2 || w->mesh->vs.size() > 2));
    }
    commands_[QStringLiteral("select.deselect")]->setEnabled(selected);
    commands_[QStringLiteral("select.inverse")]->setEnabled(selected);
    commands_[QStringLiteral("select.convertToShape")]->setEnabled(selected);
    for (const char* id : {"select.modify.border", "select.modify.smooth", "select.modify.expand", "select.modify.contract", "select.modify.feather",
                           "select.grow", "select.similar"})
        commands_[QLatin1String(id)]->setEnabled(selected);
    commands_[QStringLiteral("select.reselect")]->setEnabled(s && s->canReselect());
}

// Onglet comme dans Photoshop : « photo.jpg @ 33,3 % (Calque 1, RVB/8) * »
void MainWindow::updateTabTitle(CanvasWidget* canvas)
{
    const int i = area_->indexOf(canvas);
    if (i < 0) return;
    Session* s = canvas->session();
    const img::Layer* layer = s->doc().activeLayer();
    QString zoom = QLocale().toString(canvas->zoom() * 100, 'f', 1);
    if (zoom.endsWith(QLocale().decimalPoint() + QLatin1Char('0'))) zoom.chop(2);
    // Comme dans Photoshop : « (Calque 1, RVB/8) », ou « (Calque 1, Masque de fusion/8) » quand le masque est la cible
    // Couche ciblée dans le panneau Couches : « (Alpha 1/8) », « (Calque 1, Rouge/8) »
    QString target = s->editingMask() ? tr("Masque de fusion") : tr("RVB");
    const uint8_t colors = s->colorTarget();
    if (colors == 1) target = tr("Rouge");
    else if (colors == 2) target = tr("Vert");
    else if (colors == 4) target = tr("Bleu");
    else if (colors == 3) target = tr("RV");
    else if (colors == 5) target = tr("RB");
    else if (colors == 6) target = tr("VB");
    const QString modified = s->isModified() ? QStringLiteral(" *") : QString();
    if (const int k = s->alphaTarget(); k >= 0)
        area_->setTitle(canvas, tr("%1 @ %2 % (%3/8)%4").arg(s->title(), zoom, QString::fromStdString(s->doc().channels[static_cast<size_t>(k)].name), modified), s->path());
    else
        area_->setTitle(canvas, tr("%1 @ %2 % (%3, %4/8)%5").arg(s->title(), zoom, layer ? QString::fromStdString(layer->name) : QString(), target, modified), s->path());
    if (canvas == currentCanvas()) updateWindowTitle();
}

void MainWindow::setStatusInfo(StatusInfo info)
{
    statusInfo_ = info;
    QSettings().setValue(QStringLiteral("status/info"), static_cast<int>(info));
    for (QAction* a : infoButton_->menu()->actions()) a->setChecked(a == infoButton_->menu()->actions().value(static_cast<int>(info)));
    updateStatus();
}

namespace {
// Taille en mémoire à la façon de Photoshop : « 22,9M », « 512,0K »
QString psBytes(double bytes)
{
    if (bytes >= 1024.0 * 1024 * 1024) return QLocale().toString(bytes / (1024.0 * 1024 * 1024), 'f', 2) + QStringLiteral("G");
    if (bytes >= 1024.0 * 1024) return QLocale().toString(bytes / (1024.0 * 1024), 'f', 1) + QStringLiteral("M");
    return QLocale().toString(bytes / 1024.0, 'f', 1) + QStringLiteral("K");
}

// Mémoire libre du système (Linux : /proc/meminfo), 0 si inconnue
double availableMemory()
{
    QFile f(QStringLiteral("/proc/meminfo"));
    if (!f.open(QIODevice::ReadOnly)) return 0;
    for (const QByteArray& line : f.readAll().split('\n'))
        if (line.startsWith("MemAvailable:")) return line.mid(13).trimmed().split(' ').value(0).toDouble() * 1024;
    return 0;
}
} // namespace

QString MainWindow::statusInfoText() const
{
    CanvasWidget* c = currentCanvas();
    if (!c) return QString();
    const img::Document& d = c->session()->doc();
    const double flat = static_cast<double>(d.width()) * d.height() * 3; // RVB 8 bits, aplati
    double layered = 0;
    // Avec les calques : le contenu de chacun dans le document (RVB pour l'arrière-plan, RVBA sinon) et ses masques
    for (int i = 0; i < d.layerCount(); ++i) {
        const img::Layer& l = d.layer(i);
        const img::Rect b = l.bounds().intersected(d.bounds()); // les tuiles du calque (sans parcourir ses pixels)
        layered += static_cast<double>(b.w) * b.h * (l.background ? 3 : 4);
        if (l.mask) layered += static_cast<double>(d.width()) * d.height();
    }
    switch (statusInfo_) {
    case StatusInfo::DocumentSizes: return tr("Doc : %1/%2").arg(psBytes(flat), psBytes(std::max(flat, layered)));
    case StatusInfo::DocumentProfile: return tr("Non marqué (RVB/8)");
    case StatusInfo::DocumentDimensions:
        return tr("%1 px x %2 px (%3 ppp)").arg(d.width()).arg(d.height()).arg(QLocale().toString(d.resolution, 'f', d.resolution == std::floor(d.resolution) ? 0 : 2));
    case StatusInfo::MeasurementScale: {
        const img::MeasurementScale& m = d.scale;
        return tr("%1 %2 = %3 %4")
            .arg(QLocale().toString(m.pixelLength, 'g', 10), m.pixelLength == 1 ? tr("pixel") : tr("pixels"), QLocale().toString(m.logicalLength, 'f', 4),
                 QString::fromStdString(m.units));
    }
    case StatusInfo::ScratchSizes: {
        double used = 0;
        for (int t = 0; t < tabs_->count(); ++t)
            if (auto* w = canvasAt(t))
                for (int i = 0; i < w->session()->doc().layerCount(); ++i) {
                    const img::Rect b = w->session()->doc().layer(i).bounds();
                    used += static_cast<double>(b.w) * b.h * 4;
                }
        const double free = availableMemory();
        return tr("Travail : %1/%2").arg(psBytes(used), free > 0 ? psBytes(used + free) : QStringLiteral("—"));
    }
    case StatusInfo::Efficiency: return tr("Efficacité : 100 %");
    case StatusInfo::Timing: return lastDuration_ < 0 ? tr("Durée : —") : tr("%1 s").arg(QLocale().toString(lastDuration_, 'f', 1));
    case StatusInfo::CurrentTool: return toolName(tools_.tool);
    case StatusInfo::Exposure32: return QString();
    case StatusInfo::SmartObjects: {
        // Comme Photoshop : les objets liés dont le fichier manque ou a changé
        int missing = 0, changed = 0;
        for (const img::Layer& l : d.layers())
            if (l.smart) {
                const LinkState st = linkState(*l.smart);
                missing += st == LinkState::Missing;
                changed += st == LinkState::Modified;
            }
        return tr("Objets dynamiques : %1 manquant(s), %2 modifié(s)").arg(missing).arg(changed);
    }
    case StatusInfo::SaveProgress: return tr("Enregistrement : terminé");
    case StatusInfo::LayerCount: return tr("Calques : %1").arg(d.layerCount());
    }
    return QString();
}

void MainWindow::updateStatus()
{
    CanvasWidget* c = currentCanvas();
    if (!zoomField_->hasFocus()) zoomField_->setText(c ? tr("%1 %").arg(QLocale().toString(c->zoom() * 100, 'f', 2)) : QString());
    zoomField_->setEnabled(c != nullptr);
    infoLabel_->setText(statusInfoText());
    infoButton_->setVisible(c != nullptr);
}

// ---------------------------------------------------------------- fenêtre

void MainWindow::closeEvent(QCloseEvent* e)
{
    if (!closeAll()) {
        e->ignore();
        return;
    }
    setScreenMode(0); // la disposition et la taille enregistrées sont celles du mode standard
    if (panelsHidden_ != 0) togglePanels(true); // panneaux masqués par Tab : rendus avant d'enregistrer
    QSettings settings;
    settings.setValue(QStringLiteral("window/layoutVersion"), kLayoutVersion);
    settings.setValue(QStringLiteral("window/geometry"), saveGeometry());
    settings.setValue(QStringLiteral("window/docks"), dm_->saveState());
    settings.setValue(QStringLiteral("window/icons"), panelIcons_->shown());
    if (keepToolSettings) saveToolSettings(settings, tools_);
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

// Règles de PhotoCraft : la zone de travail prend les plus grandes dimensions, chaque fichier aplati devient un calque
// nommé d'après lui (extension comprise), placé en haut à gauche, le premier fichier en haut de la pile ; la
// résolution est celle du dernier fichier ; un nouveau document « Sans titre »
QStringList MainWindow::illustratorPathChoices() const
{
    Session* s = currentSession();
    QStringList out{tr("Limites du document"), tr("Tous les tracés")};
    if (!s) return out;
    for (const img::NamedPath& p : s->doc().paths) out << QString::fromStdString(p.name);
    if (const QString layer = s->layerPathName(); !layer.isEmpty()) out << layer;
    return out;
}

bool MainWindow::exportPathsToIllustrator(int choice, const QString& file)
{
    Session* s = currentSession();
    if (!s) return false;
    const img::Document& d = s->doc();
    std::vector<const img::Path*> paths;
    const img::Layer* active = d.activeLayer();
    const img::Path* layerPath = active && active->vmask ? &active->vmask->path : nullptr;
    if (choice == 1) { // Tous les tracés : ceux du panneau, puis celui du calque actif
        for (const img::NamedPath& p : d.paths) paths.push_back(&p.path);
        if (layerPath) paths.push_back(layerPath);
    } else if (choice >= 2 && choice - 2 < static_cast<int>(d.paths.size())) {
        paths.push_back(&d.paths[static_cast<size_t>(choice - 2)].path);
    } else if (choice == 2 + static_cast<int>(d.paths.size()) && layerPath) {
        paths.push_back(layerPath);
    }
    const std::string text = img::pathsToIllustrator(paths, s->title().toStdString(), d.width(), d.height(), d.resolution);
    QFile f(file);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    return f.write(text.data(), static_cast<qint64>(text.size())) == static_cast<qint64>(text.size());
}

bool MainWindow::exportColorLookup(const QString& file, int gridPoints, const QString& description, const QString& copyright)
{
    Session* s = currentSession();
    if (!s || img::lutLayers(s->doc()).empty()) return false;
    const int n = std::clamp(gridPoints, 2, 256);
    const std::string text = img::cubeText(img::bakeLut(s->doc(), n), n, description.toStdString(), copyright.toStdString());
    QFile f(file);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    return f.write(text.data(), static_cast<qint64>(text.size())) == static_cast<qint64>(text.size());
}

void MainWindow::setToolbarLayout(const ToolbarLayout& layout)
{
    layout.save();
    toolBox_->setToolbarLayout(layout);
}

QStringList MainWindow::stackModeNames()
{
    return {tr("Entropie"), tr("Aplatissement"), tr("Maximum"), tr("Moyenne"), tr("Médiane"), tr("Minimum"), tr("Etendue"),
            tr("Asymétrie"), tr("Ecart type"), tr("Somme"), tr("Variance")};
}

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
        const bool ok = actionsPanel_->playAction(set, action);
        actionsPanel_->askContinue = oldAsk;
        if (ok) doc = c->session()->doc();
        else error = failure.isEmpty() ? tr("l'action s'est arrêtée") : failure;
        if (const int i = area_->indexOf(c); i >= 0) area_->removeDocument(i);
        return ok;
    };
}

int MainWindow::runBatch(const BatchSettings& st, QStringList* errorsOut)
{
    if (!actionsPanel_ || st.set < 0 || st.set >= static_cast<int>(actionsPanel_->sets().size())) return 0;
    if (st.action < 0 || st.action >= static_cast<int>(actionsPanel_->sets()[static_cast<size_t>(st.set)].actions.size())) return 0;
    QStringList errors;
    // Les documents : les fichiers du dossier (ouverts un à un), ou les documents ouverts
    struct Item {
        QString path;
        QPointer<CanvasWidget> canvas;
    };
    std::vector<Item> items;
    if (st.source == BatchSettings::Source::Folder) {
        for (const QString& path : processorFolderFiles(st.inputDir, st.subfolders)) items.push_back({path, nullptr});
    } else if (st.source == BatchSettings::Source::OpenFiles) {
        QSet<Session*> seen;
        for (int i = 0; i < tabs_->count(); ++i)
            if (CanvasWidget* c = canvasAt(i); c && !seen.contains(c->session())) {
                seen.insert(c->session());
                items.push_back({c->session()->path(), c});
            }
    }
    // Lecture : les priorités sur « Ouvrir » et « Enregistrer sous » sautent ces étapes ; une erreur est notée, et
    // arrête le traitement sauf si on la consigne dans un fichier
    QString current;
    bool stopped = false;
    const auto oldSkip = actionsPanel_->skipStep;
    const auto oldAsk = actionsPanel_->askContinue;
    actionsPanel_->skipStep = [&st](const img::ActionStep& step) {
        const QString id = QString::fromStdString(step.command);
        if (st.overrideOpen && st.source == BatchSettings::Source::Folder && (id == QLatin1String("file.open") || id == QLatin1String("file.openAs")))
            return true;
        return st.overrideSave && st.destination != BatchSettings::Destination::None &&
               (id == QLatin1String("file.saveAs") || id == QLatin1String("file.saveACopy") || id == QLatin1String("file.save"));
    };
    actionsPanel_->askContinue = [&](const QString& message) {
        errors << QStringLiteral("%1 : %2").arg(current, message);
        if (!st.logErrors) stopped = true;
        return st.logErrors;
    };
    const auto fail = [&](const QString& message) {
        errors << QStringLiteral("%1 : %2").arg(current, message);
        if (!st.logErrors) stopped = true;
    };
    // Fermer sans question : le document est enregistré, ou laissé tel quel par le traitement
    const auto closeQuietly = [this](CanvasWidget* c) {
        if (const int i = area_->indexOf(c); i >= 0) area_->removeDocument(i);
    };
    const QDate today = QDate::currentDate();
    int serial = st.startSerial, done = 0;
    QSet<QString> writable;
    for (const QByteArray& f : QImageWriter::supportedImageFormats()) writable.insert(QString::fromLatin1(f).toLower());
    for (Item& item : items) {
        if (stopped) break;
        CanvasWidget* c = item.canvas;
        current = item.path.isEmpty() && c ? c->session()->title() : QFileInfo(item.path).fileName();
        if (!c) {
            img::Document doc;
            QString why;
            if (!readDocument(item.path, doc, {}, &why)) {
                fail(why);
                continue;
            }
            auto* session = new Session(std::move(doc), tr("Ouvrir"));
            session->markSaved(item.path);
            c = addCanvas(session);
        }
        tabs_->setCurrentIndex(area_->indexOf(c));
        if (!actionsPanel_->playAction(st.set, st.action) && stopped) break;
        if (st.destination == BatchSettings::Destination::SaveAndClose) {
            QString why;
            const QString path = c->session()->path();
            if (path.isEmpty()) fail(tr("le document n'a jamais été enregistré"));
            else if (!writeFile(c, path, false, &why)) fail(why);
            else closeQuietly(c);
        } else if (st.destination == BatchSettings::Destination::Folder) {
            // Dénomination des fichiers ; l'extension, celle du fichier (celle d'Imagine s'il n'en a pas d'enregistrable)
            QString suffix = QFileInfo(item.path).suffix().toLower();
            if (suffix.isEmpty() || (suffix != QLatin1String(kNativeSuffix) && !writable.contains(suffix))) suffix = QLatin1String(kNativeSuffix);
            const QString stem = item.path.isEmpty() ? c->session()->title() : QFileInfo(item.path).completeBaseName();
            QString name = QString::fromStdString(img::batchFileName(st.naming, stem.toStdString(), ("." + suffix).toStdString(), serial++,
                                                                     {today.year(), today.month(), today.day()}, st.compat));
            // Sans extension dans la dénomination, le fichier garde la sienne (sinon le format serait inconnu)
            if (QFileInfo(name).suffix().toLower() != suffix) name += QLatin1Char('.') + suffix;
            QString why;
            if (!QDir().mkpath(st.outputDir) || !writeFile(c, QDir(st.outputDir).filePath(name), true, &why))
                fail(why.isEmpty() ? tr("le dossier de destination n'a pas pu être créé") : why);
            else closeQuietly(c);
        }
        ++done;
    }
    actionsPanel_->skipStep = oldSkip;
    actionsPanel_->askContinue = oldAsk;
    // Consigner les erreurs dans un fichier
    if (st.logErrors && !errors.isEmpty() && !st.logFile.isEmpty()) {
        QFile log(st.logFile);
        if (log.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) log.write((errors.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8());
    }
    if (errorsOut) *errorsOut = errors;
    return done;
}

CanvasWidget* MainWindow::imageStatistics(const QStringList& paths, int mode)
{
    static constexpr img::StackStat stats[] = {img::StackStat::Entropy, img::StackStat::Kurtosis, img::StackStat::Maximum, img::StackStat::Mean,
                                               img::StackStat::Median, img::StackStat::Minimum, img::StackStat::Range, img::StackStat::Skewness,
                                               img::StackStat::StandardDeviation, img::StackStat::Summation, img::StackStat::Variance};
    if (mode < 0 || mode >= 11) return nullptr;
    // Comme le script de Photoshop : les fichiers chargés en calques, réunis en un objet dynamique, puis le mode
    // d'empilement choisi
    return loadFilesIntoStack(paths, true, stats[mode]);
}

CanvasWidget* MainWindow::loadFilesIntoStack(const QStringList& paths, bool smartObject, std::optional<img::StackStat> stat)
{
    std::vector<std::pair<QString, img::Document>> docs;
    for (const QString& p : paths) {
        img::Document d;
        if (!readDocument(p, d)) return nullptr;
        docs.emplace_back(QFileInfo(p).fileName(), std::move(d));
    }
    if (docs.empty()) return nullptr;
    int w = 1, h = 1;
    for (const auto& [name, d] : docs) w = std::max(w, d.width()), h = std::max(h, d.height());
    img::Document stack(w, h);
    stack.resolution = docs.back().second.resolution;
    for (auto it = docs.rbegin(); it != docs.rend(); ++it) {
        const img::Document& d = it->second;
        std::vector<uint8_t> pixels(size_t(d.width()) * size_t(d.height()) * 4);
        d.composite(d.bounds(), pixels.data(), std::ptrdiff_t(d.width()) * 4);
        const int i = stack.addLayer(it->first.toStdString());
        stack.layer(i).pixels.writeRect({0, 0, d.width(), d.height()}, pixels.data(), std::ptrdiff_t(d.width()) * 4);
    }
    stack.setActive(stack.layerCount() - 1);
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
    session->setUntitledName(tr("Sans titre %1").arg(++untitledCounter_));
    return addCanvas(session);
}

// La boîte « Charger les calques » de Photoshop : Fichiers ou Dossier, la liste, Parcourir…, Supprimer, Ajouter les
// fichiers ouverts
void MainWindow::loadFilesIntoStackDialog(bool statistics)
{
    QDialog dlg(this);
    dlg.setWindowTitle(statistics ? tr("Statistiques de l'image") : tr("Charger les calques"));
    auto* main = new QVBoxLayout(&dlg);
    QComboBox* stackMode = nullptr;
    if (statistics) {
        // Statistiques de l'image : le mode d'empilement d'abord, Médiane par défaut
        auto* modeRow = new QHBoxLayout;
        modeRow->addWidget(new QLabel(tr("Choisir le mode d'empilement :")));
        stackMode = new QComboBox;
        stackMode->setObjectName(QStringLiteral("stackMode"));
        stackMode->addItems(stackModeNames());
        stackMode->setCurrentIndex(std::clamp(QSettings().value(QStringLiteral("statistics/mode"), 4).toInt(), 0, 10));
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
    main->addLayout(top);
    auto* row = new QHBoxLayout;
    auto* list = new QListWidget;
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    row->addWidget(list, 1);
    auto* side = new QVBoxLayout;
    auto* browse = new QPushButton(tr("Parcourir…"));
    auto* remove = new QPushButton(tr("Supprimer"));
    auto* opened = new QPushButton(tr("Ajouter les fichiers ouverts"));
    for (QPushButton* b : {browse, remove, opened}) side->addWidget(b);
    side->addStretch();
    row->addLayout(side);
    main->addLayout(row, 1);
    auto* align = new QCheckBox(tr("Tenter d'aligner automatiquement les images sources"));
    align->setEnabled(false);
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
        const QString dir = QSettings().value(QStringLiteral("files/lastDir")).toString();
        if (use->currentIndex() == 1) {
            const QString folder = QFileDialog::getExistingDirectory(&dlg, tr("Choisir un dossier"), dir);
            if (folder.isEmpty()) return;
            QStringList patterns;
            for (const QByteArray& f : QImageReader::supportedImageFormats()) patterns << QStringLiteral("*.") + QString::fromLatin1(f);
            patterns << QStringLiteral("*.") + QLatin1String(kNativeSuffix);
            for (const QFileInfo& f : QDir(folder).entryInfoList(patterns, QDir::Files, QDir::Name)) add(f.absoluteFilePath());
        } else {
            for (const QString& f : QFileDialog::getOpenFileNames(&dlg, tr("Ouvrir"), dir)) add(f);
        }
    });
    QObject::connect(remove, &QPushButton::clicked, &dlg, [list] { qDeleteAll(list->selectedItems()); });
    QObject::connect(opened, &QPushButton::clicked, &dlg, [&] {
        for (int t = 0; t < tabs_->count(); ++t)
            if (auto* c = canvasAt(t); c && !c->session()->path().isEmpty()) add(c->session()->path());
    });
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    dlg.resize(560, 380);
    if (dlg.exec() != QDialog::Accepted || list->count() == 0) return;
    QStringList paths;
    for (int i = 0; i < list->count(); ++i) paths << list->item(i)->data(Qt::UserRole).toString();
    if (stackMode) {
        QSettings().setValue(QStringLiteral("statistics/mode"), stackMode->currentIndex());
        QApplication::setOverrideCursor(Qt::WaitCursor);
        imageStatistics(paths, stackMode->currentIndex());
        QApplication::restoreOverrideCursor();
        return;
    }
    loadFilesIntoStack(paths, smart->isChecked());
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
    for (const QString& path : processorFolderFiles(st.inputDir, st.subfolders)) {
        ProcessorSource src;
        const QFileInfo f(path);
        src.stem = f.completeBaseName();
        src.dir = f.absolutePath();
        const QString rel = root.relativeFilePath(src.dir);
        src.relDir = rel == QLatin1String(".") ? QString() : rel;
        src.load = [this, path](img::Document& d, QString& error) {
            if (readDocument(path, d)) return true;
            error = tr("lecture impossible");
            return false;
        };
        out.push_back(std::move(src));
    }
    return out;
}

bool MainWindow::execContextMenu(const std::vector<ContextItem>& items, QPoint globalPos, QMenu* extra)
{
    QMenu menu(this);
    std::vector<std::pair<QAction*, std::function<void()>>> runs;
    lastContextLabels_.clear();
    bool separator = false;
    for (const ContextItem& it : items) {
        if (it.id.isEmpty() && it.label.isEmpty()) {
            separator = !menu.isEmpty();
            continue;
        }
        if (separator) {
            menu.addSeparator();
            lastContextLabels_ << QStringLiteral("---");
            separator = false;
        }
        QAction* cmd = it.id.isEmpty() ? nullptr : commands_.value(it.id);
        QString text = it.label.isEmpty() && cmd ? cmd->text() : it.label;
        text.remove(QLatin1Char('&'));
        lastContextLabels_ << text;
        if (cmd && !cmd->shortcut().isEmpty()) text += QLatin1Char('\t') + cmd->shortcut().toString(QKeySequence::NativeText);
        QAction* a = menu.addAction(text);
        if (cmd && !cmd->icon().isNull()) a->setIcon(cmd->icon());
        // Une commande pas encore faite reste présente et grisée
        a->setEnabled(it.enabled && (it.run ? true : cmd ? cmd->isEnabled() : false));
        if (it.checked >= 0) {
            a->setCheckable(true);
            a->setChecked(it.checked == 1);
        }
        runs.emplace_back(a, it.run ? it.run : cmd ? std::function<void()>([cmd] { cmd->trigger(); }) : std::function<void()>());
    }
    if (extra && !extra->actions().isEmpty()) {
        menu.addSeparator();
        lastContextLabels_ << QStringLiteral("---");
        for (QAction* a : extra->actions()) {
            menu.addAction(a);
            lastContextLabels_ << a->text();
        }
    }
    QAction* chosen = nullptr;
    if (!contextChoice_.isNull()) { // tests : sans ouvrir le menu
        for (QAction* a : menu.actions())
            if (a->text().section(QLatin1Char('\t'), 0, 0).remove(QLatin1Char('&')) == contextChoice_) chosen = a;
        contextChoice_.clear();
        contextChoice_ = QString();
        if (!chosen || !chosen->isEnabled()) return false;
    } else {
        if (menu.isEmpty()) return false;
        chosen = menu.exec(globalPos);
    }
    if (!chosen) return false;
    // L'entrée est lancée une fois le menu fermé : elle peut ouvrir sa propre boîte de dialogue
    for (const auto& [a, run] : runs)
        if (a == chosen) {
            if (run) run();
            return true;
        }
    chosen->trigger(); // une couleur du calque
    return true;
}

// Menus du panneau Calques : ceux de Photoshop, dans l'ordre que PhotoCraft a relevé (ligne d'un calque, d'un groupe,
// de plusieurs calques ; vignette ; masque ; masque vectoriel ; effets)
std::vector<MainWindow::ContextItem> MainWindow::layerContextItems(int i, int partValue)
{
    using P = LayersPanel::MenuPart;
    const auto part = static_cast<P>(partValue);
    CanvasWidget* canvas = currentCanvas();
    if (!canvas) return {};
    updateActions();
    Session* s = canvas->session();
    const img::Document& d = s->doc();
    std::vector<ContextItem> v;
    const auto cmd = [&](const char* id, const QString& label = QString()) { v.push_back({QLatin1String(id), label}); };
    const auto own = [&](const QString& label, std::function<void()> run, bool enabled = true, int checked = -1) {
        v.push_back({QString(), label, std::move(run), enabled, checked});
    };
    const auto greyed = [&](const QString& label, int checked = -1) { v.push_back({QString(), label, {}, false, checked}); };
    const auto sep = [&] { v.push_back({}); };
    const auto thumbnails = [&] {
        // Taille des vignettes : réglage du panneau pas encore fait
        greyed(tr("Pas de vignettes"), 0);
        greyed(tr("Petites vignettes"), 1);
        greyed(tr("Vignettes moyennes"), 0);
        greyed(tr("Grandes vignettes"), 0);
        sep();
        greyed(tr("Découper les vignettes aux limites du calque"), 0);
        greyed(tr("Découper les vignettes aux limites du document"), 1);
    };
    if (part == P::Empty) {
        thumbnails();
        return v;
    }
    if (i < 0 || i >= d.layerCount()) return {};
    const img::Layer& l = d.layer(i);
    const bool hasSelection = !d.selection().empty();
    const bool multi = d.selectedLayers().size() > 1;
    switch (part) {
    case P::Thumbnail: {
        const bool loads = !l.background && !l.group;
        v.push_back({QStringLiteral("layer.layerStyle.blendingOptions"), QString(), {}, !l.background});
        cmd("layer.layerContentOptions", tr("Modifier le réglage…"));
        sep();
        own(tr("Sélectionner les pixels"), [s, i] { s->selectFromLayer(i, false); }, loads);
        sep();
        own(tr("Ajouter un masque de transparence"), [s, i] { s->selectFromLayer(i, false, img::Mask::Op::Add); }, loads && hasSelection);
        own(tr("Soustraire le masque de transparence"), [s, i] { s->selectFromLayer(i, false, img::Mask::Op::Subtract); }, loads && hasSelection);
        own(tr("Intersection avec le masque de transparence"), [s, i] { s->selectFromLayer(i, false, img::Mask::Op::Intersect); }, loads && hasSelection);
        sep();
        thumbnails();
        return v;
    }
    case P::Mask: {
        if (!l.mask) return {};
        cmd("layer.layerMask.enabled");
        sep();
        cmd("layer.layerMask.delete", tr("Supprimer le masque de fusion"));
        v.push_back({QStringLiteral("layer.layerMask.apply"), tr("Appliquer le masque de fusion"), {}, !l.group});
        sep();
        own(tr("Ajouter le masque à la sélection"), [s, i] { s->selectFromLayer(i, true, img::Mask::Op::Add); });
        own(tr("Soustraire le masque de la sélection"), [s, i] { s->selectFromLayer(i, true, img::Mask::Op::Subtract); });
        own(tr("Intersection du masque avec la sélection"), [s, i] { s->selectFromLayer(i, true, img::Mask::Op::Intersect); });
        sep();
        cmd("select.selectAndMask");
        greyed(tr("Améliorer le contour"));
        sep();
        own(tr("Options du masque de fusion…"), [this] { maskDisplayOptions(); });
        return v;
    }
    case P::VectorMask: {
        if (!l.vmask) return {};
        cmd("layer.vectorMask.enabled");
        sep();
        cmd("layer.vectorMask.delete", tr("Supprimer le masque vectoriel"));
        v.push_back({QStringLiteral("layer.rasterize.vectorMask"), tr("Pixelliser le masque vectoriel"), {}, l.vmask->enabled});
        return v;
    }
    case P::Effects: {
        const bool on = l.style && l.style->enabled;
        own(on ? tr("Désactiver les effets de calque") : tr("Activer les effets de calque"), [s, i, on] { s->setEffectVisible(i, -1, !on); }, l.style != nullptr);
        sep();
        cmd("layer.layerStyle.blendingOptions");
        sep();
        const std::pair<const char*, img::FxKind> kinds[] = {
            {"layer.layerStyle.bevelEmboss", img::FxKind::BevelEmboss},       {"layer.layerStyle.stroke", img::FxKind::Stroke},
            {"layer.layerStyle.innerShadow", img::FxKind::InnerShadow},       {"layer.layerStyle.innerGlow", img::FxKind::InnerGlow},
            {"layer.layerStyle.satin", img::FxKind::Satin},                   {"layer.layerStyle.colorOverlay", img::FxKind::ColorOverlay},
            {"layer.layerStyle.gradientOverlay", img::FxKind::GradientOverlay}, {"layer.layerStyle.patternOverlay", img::FxKind::PatternOverlay},
            {"layer.layerStyle.outerGlow", img::FxKind::OuterGlow},           {"layer.layerStyle.dropShadow", img::FxKind::DropShadow}};
        for (const auto& [id, kind] : kinds) {
            const bool has = l.style && std::any_of(l.style->items.begin(), l.style->items.end(), [kind](const img::Effect& e) { return e.kind == kind; });
            v.push_back({QLatin1String(id), QString(), {}, true, has ? 1 : 0});
        }
        sep();
        cmd("layer.layerStyle.copyLayerStyle");
        cmd("layer.layerStyle.pasteLayerStyle");
        cmd("layer.layerStyle.clear");
        sep();
        cmd("layer.layerStyle.globalLight");
        cmd("layer.layerStyle.createLayer");
        cmd("layer.layerStyle.hideAllEffects");
        cmd("layer.layerStyle.scaleEffects");
        return v;
    }
    default: break;
    }
    // Ligne d'un groupe, ou de plusieurs calques dont un groupe
    bool selectionHasGroup = false;
    for (int k : d.selectedLayers()) selectionHasGroup = selectionHasGroup || d.layer(k).group;
    const auto rename = [&](const QString& label) { own(label, [this] { commands_[QStringLiteral("layer.renameLayer")]->trigger(); }, !multi); };
    const auto collapse = [&] { own(tr("Réduire tous les groupes"), [this] { layersPanel_->collapseAllGroups(); }); };
    const auto hide = [&](bool group) {
        const bool hidden = s->selectedLayersHidden();
        v.push_back({QStringLiteral("layer.hideLayers"), group ? (hidden ? tr("Afficher le groupe") : tr("Masquer le groupe")) : QString()});
    };
    if (multi ? selectionHasGroup : l.group) {
        const bool empty = !multi && d.childrenOf(i).empty();
        const bool locked = !multi && (l.locks & img::LockAll);
        greyed(tr("Nettoyage du calque"));
        sep();
        cmd("layer.new.layer");
        cmd("layer.new.group");
        cmd("layer.duplicate", multi ? tr("Dupliquer les calques…") : tr("Dupliquer le groupe…"));
        if (!locked) cmd("layer.delete", multi ? tr("Supprimer les calques") : tr("Supprimer le groupe"));
        cmd("layer.ungroupLayers");
        sep();
        if (!empty) {
            cmd("layer.quickExportAsPng");
            cmd("layer.exportAs");
            sep();
        }
        if (!empty && (multi || l.visible)) cmd("layer.mergeLayers");
        if (multi || l.visible) cmd("layer.mergeVisible");
        cmd("layer.flattenImage");
        sep();
        if (multi) cmd("layer.linkLayers");
        if (!empty) cmd("layer.lockLayers", multi ? tr("Verrouiller les calques…") : tr("Verrouiller le groupe…"));
        rename(multi ? tr("Renommer le calque…") : tr("Renommer le groupe…"));
        hide(!multi);
        sep();
        if (!locked) {
            cmd("layer.layerStyle.blendingOptions");
            sep();
        }
        cmd("layer.new.groupFromLayers");
        collapse();
        if (multi) cmd("layer.new.frameFromLayers");
        sep();
        if (!multi) {
            cmd("layer.new.artboard");
            cmd("layer.new.artboardFromGroup");
        }
        cmd("layer.new.artboardFromLayers");
        sep();
        if (!locked) cmd("layer.smartObjects.convertToSmartObject");
        cmd("layer.smartObjects.updateAllModifiedContent");
        sep();
        if (!multi && l.mask) {
            cmd("layer.layerMask.enabled");
            sep();
        }
        if (!multi && l.style && !l.style->items.empty()) {
            cmd("layer.layerStyle.copyLayerStyle");
            cmd("layer.layerStyle.clear");
            sep();
        }
        greyed(tr("Copier le SVG"));
        if (multi || (!empty && l.visible)) cmd("layer.copyCSS");
        return v;
    }
    // Ligne d'un calque (ou de plusieurs calques sans groupe)
    if (l.background && !multi) {
        cmd("layer.new.layerFromBackground");
        sep();
    }
    const bool common = !multi;
    cmd("layer.layerStyle.blendingOptions");
    if (!multi && (l.adjustment || l.fill)) cmd("layer.layerContentOptions", l.adjustment ? tr("Modifier le réglage…") : QString());
    sep();
    if (common) {
        cmd("layer.new.layer");
        cmd("layer.new.group");
    }
    cmd("layer.duplicate", multi ? tr("Dupliquer les calques…") : tr("Dupliquer le calque…"));
    cmd("layer.delete", multi ? tr("Supprimer les calques") : tr("Supprimer le calque"));
    cmd("layer.new.groupFromLayers");
    if (common) collapse();
    sep();
    cmd("layer.quickExportAsPng");
    cmd("layer.exportAs");
    sep();
    cmd("layer.mergeLayers");
    cmd("layer.mergeVisible");
    cmd("layer.flattenImage");
    sep();
    if (common) {
        cmd("layer.lockLayers");
        rename(tr("Renommer le calque…"));
        hide(false);
        sep();
        cmd("layer.new.artboard");
    }
    cmd("layer.new.artboardFromLayers");
    if (!multi && (l.shape || l.text)) cmd("layer.frame.convert");
    else cmd("layer.new.frameFromLayers");
    sep();
    cmd("layer.smartObjects.convertToSmartObject");
    if (multi) cmd("layer.rasterize.layer", tr("Pixelliser les calques"));
    else if (l.smart) {
        // Après Convertir en objet dynamique, l'ordre de Photoshop (relevé par PhotoCraft)
        cmd("layer.smartObjects.newSmartObjectViaCopy");
        cmd("layer.smartObjects.editContents");
        cmd("layer.smartObjects.resetTransform");
        cmd("layer.smartObjects.replaceContents");
        cmd("layer.smartObjects.relinkToFile");
        cmd("layer.smartObjects.exportContents");
        cmd(l.smart->linkedPath.empty() ? "layer.smartObjects.convertToLinked" : "layer.smartObjects.convertToEmbedded");
        cmd("layer.smartObjects.convertToLayers");
        if (common) cmd("layer.maskAllObjects");
        cmd("layer.rasterize.smartObject", tr("Pixelliser le calque"));
    } else if (l.shape) cmd("layer.rasterize.shape", tr("Pixelliser le calque"));
    else if (l.fill) cmd("layer.rasterize.fillContent", tr("Pixelliser le calque"));
    else if (!l.text) {
        if (common && !l.adjustment) cmd("layer.maskAllObjects");
        cmd("layer.rasterize.layer", tr("Pixelliser le calque"));
    }
    if (multi || (!l.text && l.style && !l.style->items.empty())) cmd("layer.rasterize.layerStyle", tr("Pixelliser le style de calque"));
    if (l.shape) {
        sep();
        if (!multi) greyed(tr("Copier les attributs de forme"));
        greyed(tr("Coller les attributs de forme"));
    }
    sep();
    if (l.mask && !multi) {
        cmd("layer.layerMask.enabled");
        cmd("layer.layerMask.apply", tr("Appliquer le masque de fusion"));
        cmd("layer.layerMask.delete", tr("Supprimer le masque de fusion"));
    } else {
        cmd(hasSelection ? "layer.layerMask.revealSelection" : "layer.layerMask.revealAll", tr("Ajouter un masque de fusion"));
    }
    cmd("layer.createClippingMask");
    if (!multi && l.text) {
        sep();
        cmd(l.text->box ? "type.convertToPointText" : "type.convertToParagraphText");
        cmd("type.warpText");
        sep();
        cmd("type.createWorkPath");
        cmd("type.convertToShape");
        sep();
        cmd("layer.rasterize.type", tr("Pixelliser le texte"));
        if (l.style && !l.style->items.empty()) cmd("layer.rasterize.layerStyle", tr("Pixelliser le style de calque"));
    }
    sep();
    cmd("layer.linkLayers");
    cmd("layer.selectLinkedLayers");
    sep();
    cmd("layer.layerStyle.copyLayerStyle");
    cmd("layer.layerStyle.pasteLayerStyle");
    cmd("layer.layerStyle.clear");
    return v;
}

// Menu du clic droit dans l'image : celui de Photoshop pour l'outil actif
std::vector<MainWindow::ContextItem> MainWindow::canvasContextItems(QPointF docPos)
{
    CanvasWidget* canvas = currentCanvas();
    if (!canvas) return {};
    updateActions();
    Session* s = canvas->session();
    const img::Document& d = s->doc();
    std::vector<ContextItem> v;
    const auto cmd = [&](const char* id, const QString& label = QString()) { v.push_back({QLatin1String(id), label}); };
    const auto sep = [&] { v.push_back({}); };
    const Tool tool = tools_.tool;
    if (canvas->isTransforming()) { // transformation en cours : les modes et les rotations
        cmd("edit.transform.scale", tr("Homothétie"));
        cmd("edit.transform.rotate", tr("Rotation"));
        cmd("edit.transform.skew", tr("Inclinaison"));
        cmd("edit.transform.distort", tr("Torsion"));
        cmd("edit.transform.perspective", tr("Perspective"));
        cmd("edit.transform.warp", tr("Déformation"));
        sep();
        cmd("edit.transform.splitWarpHorizontally");
        cmd("edit.transform.splitWarpVertically");
        cmd("edit.transform.splitWarpCrosswise");
        cmd("edit.transform.removeWarpSplit");
        sep();
        v.push_back({QString(), tr("Rotation de 180°"), [this] { commands_[QStringLiteral("edit.transform.rotate180")]->trigger(); },
                     commands_.contains(QStringLiteral("edit.transform.rotate180"))});
        v.push_back({QString(), tr("Rotation de 90° horaire"), [this] { commands_[QStringLiteral("edit.transform.rotate90CW")]->trigger(); },
                     commands_.contains(QStringLiteral("edit.transform.rotate90CW"))});
        v.push_back({QString(), tr("Rotation de 90° antihoraire"), [this] { commands_[QStringLiteral("edit.transform.rotate90CCW")]->trigger(); },
                     commands_.contains(QStringLiteral("edit.transform.rotate90CCW"))});
        sep();
        cmd("edit.transform.flipHorizontal", tr("Symétrie axe horizontal"));
        cmd("edit.transform.flipVertical", tr("Symétrie axe vertical"));
        return v;
    }
    // Outil Échantillonnage de couleur sur un point : Supprimer, puis son mode d'affichage (Photoshop)
    if (tool == Tool::ColorSampler) {
        const int i = canvas->samplerAt(canvas->fromDoc(docPos));
        if (i >= 0) {
            v.push_back({QString(), tr("Supprimer"), [s, i] {
                             std::vector<QPoint> points = s->samplers();
                             if (i < static_cast<int>(points.size())) points.erase(points.begin() + i);
                             s->setSamplers(std::move(points));
                         }});
            sep();
            const int current = s->samplerModes()[static_cast<size_t>(i)];
            for (int m = 0; m < InfoPanel::ReadoutCount; ++m) {
                v.push_back({QString(), InfoPanel::readoutName(m), [s, i, m] { s->setSamplerMode(i, m); }, true, m == current ? 1 : 0});
                if (m == InfoPanel::Proof || m == InfoPanel::Rgb || m == InfoPanel::Opacity) sep();
            }
            return v;
        }
    }
    // Outil Annotation : le menu de la note sous le pointeur
    if (tool == Tool::Note) {
        const int note = canvas->noteAtDoc(docPos);
        ads::CDockWidget* panel = docks_.value(QStringLiteral("notes"));
        v.push_back({QString(), tr("Ouvrir l'annotation"), [this, s, note, panel] {
                         s->selectNote(note);
                         panel->toggleView(true);
                         notesPanel_->editor()->setFocus();
                     },
                     note >= 0});
        v.push_back({QString(), tr("Fermer l'annotation"), [panel] { panel->toggleView(false); }, note >= 0 && !panel->isClosed()});
        v.push_back({QString(), tr("Supprimer l'annotation"), [this, s, note] {
                         s->selectNote(note);
                         askDeleteNote(note);
                     },
                     note >= 0});
        v.push_back({QString(), tr("Supprimer toutes les annotations"), [this, s] {
                         if (confirmNotes(tr("Voulez-vous vraiment supprimer toutes les annotations ?"))) s->clearNotes();
                     },
                     !d.notes.empty()});
        return v;
    }
    switch (tool) {
    case Tool::RectMarquee: case Tool::EllipseMarquee: case Tool::SingleRowMarquee: case Tool::SingleColumnMarquee:
    case Tool::Lasso: case Tool::PolygonLasso: case Tool::MagneticLasso: case Tool::ObjectSelection: case Tool::QuickSelection:
    case Tool::MagicWand: case Tool::SelectionBrush: {
        if (d.selection().empty()) { // sans sélection
            cmd("select.all");
            cmd("select.reselect");
            sep();
            cmd("layer.new.layer");
            sep();
            cmd("edit.freeTransform");
            sep();
            cmd("edit.fill");
            sep();
            cmd("filter.lastFilter");
            cmd("edit.fade");
            return v;
        }
        cmd("select.deselect");
        cmd("select.inverse", tr("Sélectionner l'inverse"));
        sep();
        cmd("select.modify.feather", tr("Contour progressif…"));
        cmd("select.selectAndMask");
        sep();
        cmd("select.saveSelection");
        v.push_back({QString(), tr("Créer un tracé de travail…"), [this] {
                         if (QAction* a = commands_.value(QStringLiteral("paths.makeWorkPath"))) a->trigger();
                     }, commands_.contains(QStringLiteral("paths.makeWorkPath")) && commands_[QStringLiteral("paths.makeWorkPath")]->isEnabled()});
        sep();
        cmd("layer.new.layerViaCopy");
        cmd("layer.new.layerViaCut");
        cmd("layer.new.layer");
        sep();
        cmd("edit.freeTransform");
        cmd("select.transformSelection");
        sep();
        cmd("edit.fill");
        cmd("edit.stroke");
        cmd("edit.contentAwareFill");
        sep();
        cmd("filter.lastFilter");
        cmd("edit.fade");
        return v;
    }
    case Tool::Move: { // les calques qui ont un pixel sous le pointeur, du haut vers le bas
        const int x = static_cast<int>(std::floor(docPos.x())), y = static_cast<int>(std::floor(docPos.y()));
        for (int k = d.layerCount() - 1; k >= 0; --k) {
            const img::Layer& l = d.layer(k);
            if (l.group || !d.shown(k)) continue;
            if (l.pixelAt(x, y).a == 0 && !l.background) continue;
            v.push_back({QString(), QString::fromStdString(l.name), [s, k] { s->setActiveLayer(k); }, true, d.active() == k ? 1 : 0});
        }
        return v;
    }
    case Tool::Zoom: case Tool::Hand: case Tool::RotateView:
        cmd("view.fitOnScreen");
        cmd("view.actualPixels", tr("100 %"));
        cmd("view.twoHundredPercent", tr("200 %"));
        cmd("view.printSize");
        sep();
        cmd("view.zoomIn");
        cmd("view.zoomOut");
        return v;
    case Tool::Crop: case Tool::PerspectiveCrop: // les mêmes commandes que la barre d'options
        v.push_back({QString(), tr("Valider"), [canvas] { canvas->commitCrop(); }, true});
        v.push_back({QString(), tr("Annuler"), [canvas] { canvas->cancelCrop(); }, true});
        return v;
    default: break;
    }
    return v;
}

// Menu du clic droit sur l'onglet d'un document (Photoshop)
std::vector<MainWindow::ContextItem> MainWindow::tabContextItems()
{
    updateActions();
    std::vector<ContextItem> v;
    const auto cmd = [&](const char* id, const QString& label = QString()) { v.push_back({QLatin1String(id), label}); };
    cmd("file.close");
    cmd("file.closeAll");
    cmd("file.closeOthers");
    v.push_back({});
    cmd("window.arrange.floatInWindow", tr("Déplacer vers une nouvelle fenêtre"));
    cmd("window.arrange.consolidateAllToTabs");
    v.push_back({});
    cmd("file.new", tr("Nouveau document"));
    cmd("file.open", tr("Ouvrir un document"));
    CanvasWidget* c = currentCanvas();
    const QString path = c ? c->session()->path() : QString();
    v.push_back({QString(), tr("Afficher dans le gestionnaire de fichiers"),
                 [path] { QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath())); }, !path.isEmpty()});
    return v;
}

bool MainWindow::packageTo(CanvasWidget* canvas, const QString& dir)
{
    if (!canvas) return false;
    Session* s = canvas->session();
    const QString name = s->path().isEmpty() ? s->title() : QFileInfo(s->path()).completeBaseName();
    QDir base(dir);
    // Un dossier qui n'existe pas encore : « nom », sinon « nom 2 », « nom 3 »…
    QString folder = name;
    for (int n = 2; base.exists(folder); ++n) folder = QStringLiteral("%1 %2").arg(name).arg(n);
    if (!base.mkpath(folder + QStringLiteral("/Links"))) {
        QMessageBox::warning(this, tr("Assemblage impossible"), tr("Le dossier « %1 » n'a pas pu être créé.").arg(base.filePath(folder)));
        return false;
    }
    // Les fichiers des objets liés sont copiés dans Links ; le document assemblé est lié à ces copies
    const QDir links(base.filePath(folder + QStringLiteral("/Links")));
    img::Document doc = s->doc();
    std::map<std::string, std::pair<std::string, int64_t>> copied; // fichier d'origine → copie, date
    std::vector<img::Layer> layers = doc.layers();
    bool relinked = false;
    for (img::Layer& l : layers) {
        if (!l.smart || l.smart->linkedPath.empty()) continue;
        auto it = copied.find(l.smart->linkedPath);
        if (it == copied.end()) {
            const QString from = QString::fromStdString(l.smart->linkedPath);
            if (!QFileInfo::exists(from)) continue; // fichier lié manquant : le lien reste tel quel
            // Deux fichiers de même nom : « nom 2.ext »…
            const QFileInfo info(from);
            QString file = info.fileName();
            for (int n = 2; links.exists(file); ++n)
                file = QStringLiteral("%1 %2%3").arg(info.completeBaseName()).arg(n).arg(info.suffix().isEmpty() ? QString() : QLatin1Char('.') + info.suffix());
            const QString to = links.filePath(file);
            if (!QFile::copy(from, to)) {
                QMessageBox::warning(this, tr("Assemblage impossible"), tr("Le fichier lié « %1 » n'a pas pu être copié.").arg(from));
                return false;
            }
            it = copied.emplace(l.smart->linkedPath, std::make_pair(to.toStdString(), linkedFileStamp(to))).first;
        }
        auto sm = std::make_shared<img::SmartObject>(*l.smart);
        sm->linkedPath = it->second.first;
        sm->linkedStamp = it->second.second;
        l.smart = sm;
        relinked = true;
    }
    if (relinked) doc.restore(std::move(layers), doc.active(), doc.selection(), false);
    QString error;
    Session packaged(std::move(doc), tr("Assemblage"));
    if (!packaged.writeNative(base.filePath(folder + QLatin1Char('/') + name + QLatin1Char('.') + QLatin1String(kNativeSuffix)), error)) {
        QMessageBox::warning(this, tr("Assemblage impossible"), error);
        return false;
    }
    return true;
}

std::vector<SearchEntry> MainWindow::searchEntries()
{
    updateActions();
    std::vector<SearchEntry> out;
    QSet<QString> seen;
    for (const MenuEntry& m : kMenus) {
        const QString id = QLatin1String(m.id);
        if (id == QLatin1String("---") || id == QLatin1String("edit.search") || seen.contains(id)) continue;
        QAction* a = commands_.value(id);
        if (!a || a->menu()) continue;
        seen.insert(id);
        SearchEntry e;
        e.title = a->text().remove(QLatin1Char('&'));
        e.where = m.path().replace(QLatin1Char('/'), QStringLiteral(" › "));
        e.shortcut = a->shortcut().toString(QKeySequence::NativeText);
        e.icon = a->icon();
        e.enabled = a->isEnabled();
        e.run = [a] { a->trigger(); };
        out.push_back(std::move(e));
    }
    for (const auto& group : toolGroups())
        for (Tool t : group) {
            const ToolInfo& info = toolInfo(t);
            SearchEntry e;
            e.title = toolName(t);
            e.where = tr("Outils");
            if (info.key) e.shortcut = QString(QLatin1Char(info.key));
            e.icon = icons::get(QString::fromLatin1(info.icon));
            e.enabled = info.done;
            e.run = [this, t] { setTool(t); };
            out.push_back(std::move(e));
        }
    return out;
}

void MainWindow::openPreferences(int page)
{
    Preferences p = prefs_;
    if (!askPreferences(this, p, page) || p == prefs_) return;
    if (p.useGpu != prefs_.useGpu)
        QMessageBox::information(this, tr("Préférences"), tr("Le changement de processeur graphique prendra effet au prochain lancement d'Imagine."));
    prefs_ = p;
    prefs_.save();
    applyPreferences();
    applyExtras();
    updateActions(); // libellé de l'exportation rapide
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
        if (auto* c = canvasAt(i)) c->session()->setHistoryLimit(prefs_.historyStates);
    tools_.wheelZooms = prefs_.wheelZooms;
    tools_.animatedZoom = prefs_.animatedZoom;
    tools_.zoomResizesWindows = prefs_.zoomResizesWindows;
    tools_.zoomClickedToCenter = prefs_.zoomClickedToCenter;
    loadPlugins(); // dossier supplémentaire changé : les modules sont relus
    if (panelIcons_) panelIcons_->setAutoCollapse(prefs_.autoCollapseIconPanels);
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

void MainWindow::applyMenuCustomization()
{
    const QSettings s;
    const QStringList hidden = s.value(QStringLiteral("menus/hidden")).toStringList();
    const QVariantMap colors = s.value(QStringLiteral("menus/colors")).toMap();
    for (auto it = commands_.constBegin(); it != commands_.constEnd(); ++it) {
        QAction* a = it.value();
        const bool hide = hidden.contains(it.key());
        if (a->property(ColorMenu::kHidden).toBool() != hide) {
            a->setProperty(ColorMenu::kHidden, hide);
            a->setVisible(!hide);
        }
        a->setProperty(ColorMenu::kColor, colors.value(it.key(), 0).toInt());
    }
}

void MainWindow::editShortcuts(int tab)
{
    std::vector<ShortcutEntry> entries;
    for (const MenuEntry& e : kMenus) {
        if (qstrcmp(e.label(), "---") == 0) continue;
        const QString id = QLatin1String(e.id);
        QAction* a = commands_.value(id);
        if (!a) continue;
        const QString keys = done_.contains(id) ? a->shortcut().toString(QKeySequence::PortableText)
                                                : QKeySequence(a->text().section(QLatin1Char('\t'), 1), QKeySequence::NativeText).toString(QKeySequence::PortableText);
        entries.push_back({id, e.path(), labels_.value(id), defaultKeys_.value(id), keys, a->property(ColorMenu::kHidden).toBool(),
                           a->property(ColorMenu::kColor).toInt()});
    }
    const auto result = askShortcuts(this, entries, tab);
    if (!result) return;
    QSettings settings;
    // Onglet Menus : seules les commandes masquées et colorées sont enregistrées
    QStringList hidden;
    QVariantMap colors;
    for (const ShortcutEntry& e : *result) {
        if (e.hidden && !hidden.contains(e.id)) hidden << e.id;
        if (e.color > 0) colors.insert(e.id, e.color);
    }
    if (hidden.isEmpty()) settings.remove(QStringLiteral("menus/hidden"));
    else settings.setValue(QStringLiteral("menus/hidden"), hidden);
    if (colors.isEmpty()) settings.remove(QStringLiteral("menus/colors"));
    else settings.setValue(QStringLiteral("menus/colors"), colors);
    applyMenuCustomization();
    for (const ShortcutEntry& e : *result) {
        setCommandKeys(e.id, e.keys);
        // Seuls les raccourcis différents de ceux de Photoshop sont enregistrés
        if (e.keys == QKeySequence(e.defaults).toString(QKeySequence::PortableText)) settings.remove(QStringLiteral("shortcuts/") + e.id);
        else settings.setValue(QStringLiteral("shortcuts/") + e.id, e.keys);
    }
}

void MainWindow::rulerChanged()
{
    CanvasWidget* c = currentCanvas();
    if (!c || !c->ruler()) {
        optionsBar_->setRuler(false, 0, 0, 0, 0, 0, 0, {});
        return;
    }
    // Comme Photoshop : angle compté depuis l'horizontale, sens antihoraire ; avec le rapporteur, angle entre
    // les deux branches
    const CanvasWidget::Ruler& r = *c->ruler();
    const double dx = r.end.x() - r.start.x(), dy = r.end.y() - r.start.y();
    double angle = std::atan2(-dy, dx) * 180 / M_PI;
    std::optional<double> l2;
    if (r.protractor) {
        const double ex = r.protractor->x() - r.start.x(), ey = r.protractor->y() - r.start.y();
        l2 = std::hypot(ex, ey);
        angle = std::abs(angle - std::atan2(-ey, ex) * 180 / M_PI);
        if (angle > 180) angle = 360 - angle;
    }
    // « Utiliser l'échelle de mesure » : longueurs et positions dans les unités logiques du document
    double f = 1;
    QString unit = QStringLiteral("px");
    if (optionsBar_->rulerUsesScale() && c->session()) {
        const img::MeasurementScale& m = c->session()->doc().scale;
        f = m.factor();
        unit = QString::fromStdString(m.units);
    }
    if (l2) *l2 *= f;
    optionsBar_->setRuler(true, r.start.x() * f, r.start.y() * f, dx * f, dy * f, angle, std::hypot(dx, dy) * f, l2, unit);
}

bool MainWindow::recordMeasurements()
{
    Session* s = idleSession();
    if (!s) return false;
    std::optional<img::RulerLine> ruler;
    if (CanvasWidget* c = currentCanvas(); c && c->ruler()) {
        const CanvasWidget::Ruler& r = *c->ruler();
        ruler = img::RulerLine{{r.start.x(), r.start.y()}, {r.end.x(), r.end.y()}, {}};
        if (r.protractor) ruler->protractor = img::RulerPoint{r.protractor->x(), r.protractor->y()};
    }
    const std::string error = measureLog_.record(s->doc(), s->title().toStdString(),
                                                 QDateTime::currentDateTime().toString(Qt::ISODate).toStdString(), ruler);
    if (!error.empty()) {
        QMessageBox::warning(this, tr("Enregistrer les mesures"), QString::fromStdString(error));
        return false;
    }
    // Comme Photoshop : le panneau Journal des mesures s'ouvre et montre la nouvelle ligne
    if (ads::CDockWidget* d = docks_.value(QStringLiteral("measurementLog")); d && d->isClosed()) d->toggleView(true);
    measureLogPanel_->refresh();
    return true;
}

bool MainWindow::exportMeasurements(const QString& path, const std::vector<uint64_t>& ids)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QMessageBox::warning(this, tr("Exporter les mesures"), tr("Impossible d'écrire « %1 ».").arg(path));
        return false;
    }
    const std::string csv = measureLog_.csv(ids);
    f.write(csv.data(), static_cast<qint64>(csv.size()));
    return true;
}

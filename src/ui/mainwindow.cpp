#include "mainwindow.h"
#include "dashdialog.h"
#include "actionrecorder.h"
#include "diagnostics.h"
#include "saveformats.h"
#include "saveoptions.h"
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
#include "core/xmp.h"
#include "core/smartadjustment.h"
#include "core/psd/atn.h"
#include "core/psd/psdmap.h"
#include "core/blendnative.h"
#include "core/filtergallery.h"
#include "core/psd/psd.h"
#include "core/psd/psddata.h"
#include "core/pdfimport.h"
#include "core/pdn.h"
#include "core/xcf.h"
#include "pdfsave.h"
#include "krafile.h"
#include "orafile.h"
#include "psdfiles.h"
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
#include "core/mockup.h"
#include "core/layermask.h"
#include "core/stack.h"
#include "core/pathexport.h"
#include "i18n.h"

#include "valuescrub.h"
#include "newdocdialog.h"
#include "shapepicker.h"
#include "spellingdialog.h"
#include "textrender.h"
#include "notespanel.h"

#include "core/history.h"

#include "shortcutsdialog.h"
#include "kys.h"

#include "blendcombo.h"
#include "colorrangedialog.h"
#include "core/applyimage.h"
#include "core/colormode.h"
#include "core/imagefile.h"
#include "core/heiffile.h"
#include "canvaswidget.h"
#include "colordialogs.h"
#include "colorpanel.h"
#include "colorwell.h"
#include "glview.h"
#include "imagedialogs.h"
#include "core/fileformat.h"
#include "core/base64.h"
#include "core/gradientmask.h"
#include "core/selectmodify.h"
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
#include "gradienteditor.h"
#include "gradientpicker.h"
#include "gradienttaskbar.h"
#include "patternpicker.h"
#include "presetpanel.h"
#include "panelcommands.h"
#include "presetmanager.h"
#include "savewebdialog.h"
#include "scriptedfilldialog.h"
#include "mergehdr.h"
#include "core/hdrmerge.h"
#include "core/exif.h"
#include "scriptevents.h"
#include "layerspanel.h"
#include "optionsbar.h"
#include "opentype.h"
#include "session.h"
#include "slicedialogs.h"
#include "aligndialogs.h"
#include "core/exif.h"
#include "guidedialogs.h"
#include "layerstyledialog.h"
#include "stylepicker.h"
#include "channelspanel.h"
#include "channeldialogs.h"
#include "calculationspreview.h"
#include "theme.h"
#include "titlebar.h"
#include "aboutdialog.h"
#include "homescreen.h"
#include "panelicons.h"
#include "adjustdialogs.h"
#include "adjusticon.h"
#include "imagepick.h"
#include "renderdialogs.h"
#include "lensbatch.h"
#include "lensdialog.h"
#include "wideangledialog.h"
#include "vanishingdialog.h"
#include "camerarawdialog.h"
#include "rawopen.h"
#include "liquifydialog.h"
#include "selectmaskdialog.h"
#include "contentawarefilldialog.h"
#include "matchfontdialog.h"
#include "variablesdialogs.h"
#include "exportdialog.h"
#include "exportsvg.h"
#include "printdialog.h"
#include "fileinfodialog.h"
#include "findreplace.h"
#include "searchdialog.h"
#include "imageprocessor.h"
#include "core/scancrop.h"
#include "core/layercss.h"
#include "core/layersvg.h"
#include "toolbox.h"
#include "icons.h"
#include "imageio.h"
#include "dicom.h"
#include "webpformat.h"
#include "jpegreader.h"

#include <DockAreaTitleBar.h>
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
#include <QCollator>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QFormLayout>
#include <QImageReader>
#include <QProgressDialog>
#include <QSaveFile>
#include <QBuffer>
#include <QFile>
#include <QLabel>
#include <QListWidget>
#include <QToolButton>
#include <algorithm>
#include <bit>
#include <cstring>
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
#include <QScopedValueRollback>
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
#include <QStatusTipEvent>
#include <QSvgRenderer>
#include <span>
#include <QTabWidget>

namespace {
const QString kPreviewMode = QStringLiteral("tools.togglePreviewMode");
const QString kPreviewKey = QStringLiteral("N");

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
    {"type.openType.fractions", OT::Frac},          {"type.openType.justificationAlternates", OT::Jalt},
};
// Lignes du japonais : Kana et Italiques romains, puis les trois formes japonaises (une au plus)
constexpr std::tuple<const char*, uint32_t, const char*> kJapaneseToggles[] = {{"type.openType.kana", OT::Hkna, "hkna"},
                                                                                {"type.openType.romanItalics", OT::Ital, "ital"}};
constexpr std::tuple<const char*, uint32_t, const char*> kJapaneseForms[] = {
    {"type.openType.japanese78", OT::Jp78, "jp78"}, {"type.openType.japaneseExpert", OT::Expt, "expt"}, {"type.openType.japaneseTraditional", OT::Trad, "trad"}};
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
const char* kPathMime = "application/x-imagine-path";     // composants de tracé copiés
const char* kOriginMime = "application/x-imagine-origin"; // position d'une copie dans son document, pour « Coller en place »
constexpr int kMaxSide = 30000;
// Espaces de travail prédéfinis, dans l'ordre du menu Fenêtre › Espace de travail
const QStringList kBuiltinWorkspaces = {QStringLiteral("essentials"), QStringLiteral("photography"), QStringLiteral("painting"),
                                        QStringLiteral("pixelArt"), QStringLiteral("graphicAndWeb"), QStringLiteral("motion")};
constexpr int kLayoutVersion = 14; // à augmenter quand les panneaux changent : l'ancienne disposition est ignorée

// Arborescence des menus de Photoshop, en français et en anglais (tools/gen_menus.py).
struct MenuEntry {
    const char *pathFr, *labelFr, *shortcut, *id, *pathEn, *labelEn;
    // Commande sans ligne de menu (chemin précédé de « - ») : raccourcis seulement, comme dans PhotoCraft
    bool hidden() const { return pathEn[0] == '-'; }
    // Chemin (sans la marque « - ») et libellé dans la langue de l'interface
    QString path() const
    {
        const QString path = QString::fromUtf8((i18n::english() ? pathEn : pathFr) + (hidden() ? 1 : 0));
        if (!i18n::english() || i18n::language() == QLatin1String("en")) return path;
        QStringList parts = path.split(QLatin1Char('/'));
        // « / » sépare les menus : celui d'une traduction devient une barre semblable
        for (QString& part : parts) part = QString::fromUtf8(i18n::fromEnglish(part.toUtf8().constData())).replace(QLatin1Char('/'), QChar(0x2215));
        return parts.join(QLatin1Char('/'));
    }
    const char* label() const { return i18n::english() ? i18n::fromEnglish(labelEn) : labelFr; }
};
QString channelCommand(int slot, bool load)
{
    if (slot == 2) return load ? QStringLiteral("select.loadLuminosity") : QStringLiteral("channel.target.composite");
    return (load ? QStringLiteral("channel.load.slot%1") : QStringLiteral("channel.target.slot%1")).arg(slot);
}

const MenuEntry kMenus[] = {
#include "menucatalog.inc"
};

// Sous les anciens raccourcis, le bloc d'annulation d'Édition change de commandes au
// démarrage. Annuler et Rétablir restent accessibles par leurs éventuelles touches personnelles.
std::span<const MenuEntry> menusForRun(bool legacyUndo)
{
    if (!legacyUndo) return kMenus;
    static const auto legacy = [] {
        std::vector<MenuEntry> rows;
        for (auto e : kMenus) {
            if (!std::strcmp(e.id, "edit.undo") || !std::strcmp(e.id, "edit.redo")) {
                e.pathFr = "-Edition";
                e.pathEn = "-Edit";
            }
            if (!std::strcmp(e.id, "edit.toggleLastState")) {
                rows.push_back({"Edition", "Annuler/Rétablir", "Ctrl+Z", e.id, "Edit", "Undo/Redo"});
                rows.push_back({"Edition", "Avancer d'un pas", "Ctrl+Shift+Z", "history.stepForward", "Edit", "Step Forward"});
                rows.push_back({"Edition", "Reculer d'un pas", "Ctrl+Alt+Z", "history.stepBackward", "Edit", "Step Backward"});
            } else rows.push_back(e);
        }
        return rows;
    }();
    return legacy;
}

// Éclairage global des nouveaux documents : 120° et 30° s'il n'a pas été réglé sans document ouvert
img::GlobalLight newDocumentLight()
{
    img::GlobalLight l;
    QSettings settings;
    l.angle = std::clamp(settings.value(QStringLiteral("layerStyle/lightAngle"), l.angle).toFloat(), -180.f, 180.f);
    l.altitude = std::clamp(settings.value(QStringLiteral("layerStyle/lightAltitude"), l.altitude).toFloat(), 0.f, 90.f);
    return l;
}

// Panneau Actions : les commandes qui s'enregistrent (celles qui agissent sur l'image ou le document ; pas
// l'affichage, les panneaux, l'espace de travail ni l'aide, que Photoshop n'enregistre pas non plus)
bool actionRecordable(const QString& id)
{
    for (const char* zoom : {"view.fitOnScreen", "view.actualPixels", "view.zoomIn", "view.zoomOut", "view.clearGuides"})
        if (id == QLatin1String(zoom)) return true;
    for (const char* prefix : {"view.", "window.", "workspace.", "help.", "file.openRecent.", "edit.preferences.", "plugins."})
        if (id.startsWith(QLatin1String(prefix))) return false;
    for (const char* other : {"edit.undo", "edit.redo", "history.stepForward", "history.stepBackward", "file.exit", "edit.keyboardShortcuts", "edit.menus",
                              // La boîte de transformation s'ouvre seulement : l'étape est la transformation validée
                              "edit.freeTransform", "edit.transform.scale", "edit.transform.rotate", "edit.transform.skew", "edit.transform.distort",
                              "edit.transform.perspective", "edit.transform.warp", "edit.transform.splitWarpHorizontally", "edit.transform.splitWarpVertically",
                              "edit.transform.splitWarpCrosswise", "edit.transform.removeWarpSplit", "edit.puppetWarp", "edit.perspectiveWarp",
                              "select.transformSelection", "edit.toolbar", "file.close", "file.closeAll", "file.closeOthers", "file.saveAll", "edit.presets.presetManager"})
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

// QMenu ferme le menu dès l'appui sur Alt. Dans Filtre, on doit pouvoir appuyer sur Alt après
// l'ouverture, viser la première ligne et relâcher la touche pour revenir à la répétition directe.
class LastFilterMenu : public QObject {
public:
    LastFilterMenu(QMenu* menu, QAction* action) : QObject(menu), action_(action) { menu->installEventFilter(this); }

    void prepare(QString name, bool editable)
    {
        name_ = name.replace(QLatin1Char('&'), QLatin1String("&&"));
        editable_ = editable;
        action_->setText(name_);
    }

protected:
    bool eventFilter(QObject*, QEvent* e) override
    {
        if (name_.isEmpty() || !action_ || !action_->isEnabled()) return false;
        if (e->type() == QEvent::Hide) action_->setText(name_);
        if (e->type() != QEvent::KeyPress && e->type() != QEvent::KeyRelease) return false;
        if (static_cast<QKeyEvent*>(e)->key() != Qt::Key_Alt) return false;
        if (editable_) action_->setText(e->type() == QEvent::KeyPress ? name_ + QChar(0x2026) : name_);
        e->accept();
        return true;
    }

private:
    QPointer<QAction> action_;
    QString name_;
    bool editable_ = false;
};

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
                    return [a = QPointer(a)] { if (a) a->trigger(); };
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
    colorui::loadSettings();
    setWindowTitle(QStringLiteral("Imagine"));
    resize(1500, 920);
    // Sans cadre du système : la barre de titre d'Imagine porte les menus, le titre et les boutons (PhotoCraft)
    setWindowFlag(Qt::FramelessWindowHint);
    menuBar_ = new ColorMenuBar;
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
    pages_ = new QStackedWidget(this);
    setCentralWidget(pages_);
    dm_ = new DM(pages_);
    pages_->addWidget(dm_);
    dm_->setStyleSheet(dm_->styleSheet() + theme::dockStyleSheet());
    connect(dm_, &DM::dockAreaCreated, this, &MainWindow::installPanelMenu);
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
    legacyChannels_ = QSettings().value(QStringLiteral("prefs/useLegacyChannelShortcuts")).toBool();
    legacyUndo_ = QSettings().value(QStringLiteral("prefs/useLegacyUndoShortcuts")).toBool();
    if (keepToolSettings) loadToolSettings(QSettings(), tools_); // réglages des outils du lancement précédent
    createBars();
    createDocks();
    createMenus();
    QAction* quick = commands_[QStringLiteral("select.editInQuickMaskMode")];
    const auto quickTip = [this, quick] {
        QString title = quick->isChecked() ? tr("Quitter le mode Masque") : tr("Modifier en mode Masque");
        if (!quick->shortcut().isEmpty()) title += QStringLiteral(" (%1)").arg(quick->shortcut().toString(QKeySequence::NativeText));
        toolBox_->quickMaskButton()->setToolTip(title + QLatin1Char('\n') + tr("Double-cliquez pour modifier les options du mode Masque"));
    };
    connect(quick, &QAction::changed, this, quickTip);
    quickTip();
    connect(qGuiApp, &QGuiApplication::fontDatabaseChanged, this, &MainWindow::updateOpenTypeActions, Qt::QueuedConnection);
    characterPanel_->bindJapaneseFeatures(commands_[QStringLiteral("type.openType.proportionalMetrics")], commands_[QStringLiteral("type.openType.kana")],
                                          commands_[QStringLiteral("type.openType.romanItalics")]);
    rebuildToolShortcuts(); // les touches des commandes sont connues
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
            a->setData(static_cast<int>(info));
            a->setCheckable(true);
            a->setChecked(info == statusInfo_);
            a->setActionGroup(group);
            // L'exposition d'aperçu 32 bits n'a pas encore de commande.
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
        restoreIconColumns(settings.value(QStringLiteral("window/iconColumns")).toList());
        layoutRestored_ = !layout.isEmpty() && dm_->restoreState(layout);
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
    createHome();
    currentChanged();
}

MainWindow::~MainWindow()
{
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
    connect(optionsBar_, &OptionsBar::homeRequested, command(QStringLiteral("window.home")), &QAction::trigger);
    connect(area_, &DocumentArea::openRequested, command(QStringLiteral("file.open")), &QAction::trigger);
    for (auto it = commands_.cbegin(); it != commands_.cend(); ++it)
        if (it.key().startsWith(QLatin1String("window.panel.")))
            connect(it.value(), &QAction::triggered, this, [this] { setHomeVisible(false); });
}

void MainWindow::setHomeVisible(bool visible)
{
    if (!home_ || visible == (pages_->currentWidget() == home_)) return;
    if (visible) {
        if (screenMode_ == 2) setScreenMode(0);
        homeHidden_ = panelsHidden_; // masqués par Tab : rendus, puis masqués de nouveau en quittant l'accueil
        if (panelsHidden_ != 0) {
            panelsHidden_ = 0;
            updateChrome();
        }
        closeFlyouts();
        restoreOptions_ = !optionsBar_->isHidden();
        restoreTools_ = !toolBox_->isHidden();
        optionsBar_->hide();
        toolBox_->hide();
        statusBar()->hide();
        // ADS garde les panneaux détachés et leurs onglets pour le prochain affichage du gestionnaire.
        dm_->hideManagerAndFloatingWidgets();
        home_->setHasDocument(tabs_->count() > 0);
        pages_->setCurrentWidget(home_);
        home_->setFocus();
    } else {
        optionsBar_->setVisible(restoreOptions_);
        toolBox_->setVisible(restoreTools_);
        statusBar()->show();
        pages_->setCurrentWidget(dm_);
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
    if (!home_ || !home_->isVisible()) return;
    const QSettings settings;
    QStringList paths;
    if (prefs_.showHomeRecentFiles) paths = settings.value(QStringLiteral("files/recent")).toStringList().mid(0, prefs_.recentFiles);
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
    connect(toolBox_, &ToolBox::customizeRequested, this, [this] { commands_[QStringLiteral("edit.toolbar")]->trigger(); });
    connect(toolBox_->colorWell(), &ColorWell::changed, this, &MainWindow::colorsChanged);
    connect(toolBox_->quickMaskButton(), &QToolButton::clicked, this, [this] { commands_[QStringLiteral("select.editInQuickMaskMode")]->trigger(); });
    connect(toolBox_, &ToolBox::quickMaskDoubleClicked, this, [this] {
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
    connect(optionsBar_, &OptionsBar::mixerCommand, this, [this](const QString& id) { commands_[id]->trigger(); });
    connect(optionsBar_, &OptionsBar::gradientOptionsEdited, this, [this](bool style, bool reverse, bool dither) {
        if (CanvasWidget* c = currentCanvas()) c->liveGradientOptionsEdited(style, reverse, dither); // mode Dégradé
    });
    connect(optionsBar_, &OptionsBar::colorsChanged, this, &MainWindow::colorsChanged);
    connect(optionsBar_, &OptionsBar::artboardBackgroundChosen, this, [this] {
        if (Session* s = idleSession()) s->setArtboardBackground(tools_.artboard.next);
    });
    // Outil Plan de travail : la taille va au plan choisi (son coin haut gauche reste), sinon au prochain plan
    connect(optionsBar_, &OptionsBar::artboardSizeChosen, this, [this](int width, int height) {
        CanvasWidget* c = currentCanvas();
        const int b = c && c->session()->doc().hasActive() ? img::artboardOf(c->session()->doc(), c->session()->doc().active()) : -1;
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
    // Barre des tâches contextuelle du texte : posée sur la vue du document en cours
    ContextTaskBar::sharedPlace() = {QSettings().value(QStringLiteral("taskBar/pinned"), false).toBool(), {}, {}, {}};
    // Outils Texte
    connect(optionsBar_, &OptionsBar::warpTextRequested, this, [this] { commands_[QStringLiteral("type.warpText")]->trigger(); });
    connect(optionsBar_, &OptionsBar::familyHovered, this, &MainWindow::previewTextFamily);
    connect(optionsBar_, &OptionsBar::textOptionsChanged, this, [this] {
        if (CanvasWidget* c = currentCanvas(); c && c->textTarget()) {
            applyTextOptions();
            return;
        }
        // Sans texte : la couleur choisie devient la couleur de premier plan, comme dans Photoshop
        const QColor color = codedColor(tools_.text.color);
        applyTextOptions();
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
    connect(optionsBar_, &OptionsBar::autoAlignRequested, this, &MainWindow::autoAlignLayers);
    connect(optionsBar_, &OptionsBar::distributeRequested, this, &MainWindow::distributeLayers);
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
        if (c) c->commitText();
        const img::Layer* l = c ? c->session()->doc().activeLayer() : nullptr;
        if (l && l->text) setTextVertical(!l->text->vertical); // bouton grisé sans calque de texte (PhotoCraft)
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
    connect(optionsBar_, &OptionsBar::warpGridRequested, this, [this](int n) {
        if (CanvasWidget* c = currentCanvas()) c->setWarpGrid(n);
    });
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
        // Comme Calque › Masque vectoriel › Tracé sélectionné
        if (QAction* a = command(QStringLiteral("layer.vectorMask.currentPath")); a && a->isEnabled()) a->trigger();
    });
    connect(optionsBar_, &OptionsBar::pathShapeRequested, this, [this] {
        Session* s = idleSession();
        if (!s) return;
        if (CanvasWidget* c = currentCanvas()) c->endPath(); // le tracé en cours de dessin, terminé d'abord
        const QColor fill = tools_.shape.fill.isValid() ? tools_.shape.fill : tools_.foreground;
        if (s->activePath() == Session::kLayerPath || s->shapeFromPath(s->activePath(), s->docColor(toToolColor(fill)), ToolState::shapeStroke(tools_.shape), tools_.shape.alignEdges) < 0)
            QMessageBox::warning(this, tr("Imagine"), tr("Aucun tracé pour créer une forme : dessinez-en un avec la Plume ou choisissez-en un dans le panneau Tracés."));
    });
    connect(optionsBar_, &OptionsBar::shapeFillChosen, this, [this](const QColor& c) {
        // Comme dans Photoshop, le Fond s'applique aussi au calque de forme actif
        if (Session* s = currentSession(); s && s->doc().activeLayer() && s->doc().activeLayer()->shape) s->setShapeColor(s->doc().active(), toToolColor(c));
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
        if (Session* s = idleSession()) editShapeStrokePaint(this, s, s->doc().active(), tools_, kind);
    });
    optionsBar_->componentsChosen = [this] {
        CanvasWidget* c = currentCanvas();
        return c && !c->pathSelection().empty();
    };
    connect(optionsBar_, &OptionsBar::pathOpChosen, this, [this](img::PathOp op) {
        if (CanvasWidget* c = currentCanvas()) c->setSelectedSubpathsOp(op);
    });
    connect(optionsBar_, &OptionsBar::frontImageRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) optionsBar_->setPerspectiveSize(c->session()->docRect().size());
    });
    optionsBar_->cropDocument = [this] {
        const Session* s = currentSession();
        return s ? std::pair{s->docRect().size(), s->doc().resolution} : std::pair{QSize(), 72.0};
    };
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
        if (!s || s->doc().countGroups.empty()) return;
        const img::CountGroup& g = s->doc().countGroups[static_cast<size_t>(std::clamp(s->doc().activeCountGroup, 0, static_cast<int>(s->doc().countGroups.size()) - 1))];
        const QColor c = ColorPickerDialog::getColor(toolColor(g.color), this, tr("Couleur du comptage"), true);
        if (c.isValid())
            s->editCountGroup([color = s->keptColor(toToolColor(c))](img::CountGroup& grp) { grp.color = color; },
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
        if (s->patchAreaEmpty({})) {
            statusBar()->showMessage(tr("Impossible d'utiliser l'outil Pièce : la zone sélectionnée est vide."), 5000);
            return;
        }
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
        if (CanvasWidget* c = currentCanvas()) fitOnScreen(c, false);
    });
    connect(optionsBar_, &OptionsBar::fillScreenRequested, this, [this] {
        if (CanvasWidget* c = currentCanvas()) fitOnScreen(c, true);
    });
    // Double-clic sur l'outil Zoom : 100 % ; sur la Main : taille écran (Photoshop)
    connect(toolBox_, &ToolBox::toolDoubleClicked, this, [this](Tool t) {
        if (t == Tool::Zoom) commands_[QStringLiteral("view.actualPixels")]->trigger();
        else if (t == Tool::Hand) commands_[QStringLiteral("view.fitOnScreen")]->trigger();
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
    // Remplir avec l'historique (edit.fillHistory de PhotoCraft) : la source de la Forme d'historique
    key("Ctrl+Alt+Backspace", [this] {
        Session* s = currentSession();
        if (!s || currentCanvas()->isStroking() || !canPaint(s)) return;
        if (const QString why = s->fillHistory({}, tr("Remplir")); !why.isEmpty()) QMessageBox::warning(this, tr("Remplir"), why);
    });
    // « \ » : le masque de fusion du calque actif en surimpression, ou l'image (Photoshop)
    key("\\", [this] {
        if (Session* s = currentSession(); s && s->hasMask()) s->setMaskView(s->maskView() == 2 ? 0 : 2);
    });
    // Barre d'espace enfoncée, F passe à la couleur suivante autour de l'image (Photoshop)
    const auto cycle = [this](int step) {
        if (CanvasWidget* c = currentCanvas(); c && c->spaceHeld())
            setPasteboardChoice((prefs_.pasteboard[static_cast<size_t>(pasteboardSlot(c->session()))] + (step > 0 ? 1 : 5)) % 6);
        else setScreenMode((screenMode_ + (step > 0 ? 1 : 2)) % 3);
    };
    key("F", [cycle] { cycle(1); });
    key("Shift+F", [cycle] { cycle(-1); });
    key("[", [this] { resizeBrush(false); });
    key("]", [this] { resizeBrush(true); });
    // Maj + [ et Maj + ] : la dureté, par quarts ; selon le clavier, le système donne { et }
    for (const char* k : {"Shift+[", "{"}) key(k, [this] { hardenBrush(false); });
    for (const char* k : {"Shift+]", "}"}) key(k, [this] { hardenBrush(true); });
    // « , » et « . » : forme prédéfinie précédente et suivante ; avec Maj, la première et la dernière
    key(",", [this] { stepBrushPreset(false, false); });
    key(".", [this] { stepBrushPreset(false, true); });
    for (const char* k : {"Shift+,", "<"}) key(k, [this] { stepBrushPreset(true, false); });
    for (const char* k : {"Shift+.", ">"}) key(k, [this] { stepBrushPreset(true, true); });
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
    tabs_->tabBar()->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(tabs_->tabBar(), &QWidget::customContextMenuRequested, this, [this](QPoint pos) {
        const int index = tabs_->tabBar()->tabAt(pos);
        if (index < 0) return;
        tabs_->setCurrentIndex(index); // le menu porte sur l'onglet cliqué
        execContextMenu(tabContextItems(), tabs_->tabBar()->mapToGlobal(pos));
    });
    connect(tabs_, &QTabWidget::currentChanged, this, &MainWindow::currentChanged);
    connect(tabs_, &QTabWidget::currentChanged, this, [this] { searchQuery_.clear(); });
    connect(area_, &DocumentArea::closeRequested, this, &MainWindow::closeTab);
    connect(area_, &DocumentArea::documentMoved, this, &MainWindow::updateActions);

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
    central->setWidget(documentsHost_, ads::CDockWidget::ForceNoScrollArea);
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
    connect(layersPanel_, &LayersPanel::layerHovered, this, [this](int layer) {
        if (CanvasWidget* c = currentCanvas()) c->setPanelHover(layer);
    });
    connect(layersPanel_, &LayersPanel::artboardLockClicked, this, [this] { setTool(Tool::Artboard); });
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
    connect(historyPanel_, &HistoryPanel::copyRequested, this, [this](int index, bool snapshot) {
        Session* s = idleSession();
        if (!s || s->isTransforming()) return;
        // Une action enregistre la copie de l'état courant, indépendante des numéros d'états du document.
        if (actionsPanel_->recording()) {
            commands_[QStringLiteral("history.newDocument")]->trigger();
            return;
        }
        if (!snapshot) index = historyPanel_->chooseState(index);
        if (index >= 0 && s == idleSession()) newHistoryDocument(index, snapshot);
    });
    propertiesPanel_ = new PropertiesPanel([this](const QString& id) { return commands_.value(id); }, &tools_);
    connect(propertiesPanel_, &PropertiesPanel::textChanged, this, [this] { applyTextOptions(); });
    connect(propertiesPanel_, &PropertiesPanel::dynamicTextSwitched, this, &MainWindow::switchDynamicText);
    connect(propertiesPanel_, &PropertiesPanel::dynamicSpacingChanged, this, &MainWindow::setDynamicSpacing);
    connect(propertiesPanel_, &PropertiesPanel::familyHovered, this, &MainWindow::previewTextFamily);
    connect(propertiesPanel_, &PropertiesPanel::orientationRequested, optionsBar_, &OptionsBar::textOrientationRequested);
    connect(propertiesPanel_, &PropertiesPanel::rulerUnitRequested, this, &MainWindow::setRulerUnit);
    connect(propertiesPanel_, &PropertiesPanel::message, this, [this](const QString& text) { statusBar()->showMessage(text, 8000); });
    connect(propertiesPanel_, &PropertiesPanel::mergeShapesRequested, this, [this] { combineShapes(-1); });
    connect(propertiesPanel_, &PropertiesPanel::editAdjustmentRequested, this, &MainWindow::editAdjustmentLayer);
    connect(propertiesPanel_, &PropertiesPanel::smartInterpolationRequested, this, &MainWindow::setSmartInterpolation);
    connect(layersPanel_, &LayersPanel::thumbnailClicked, propertiesPanel_, &PropertiesPanel::showLayerMask);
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
                          [this]() -> QWidget* { return currentCanvas(); }});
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
    connect(optionsBar_, &OptionsBar::symmetryRequested, this, [this](int mode) { chooseSymmetry(mode); });
    connect(optionsBar_, &OptionsBar::lastSymmetryRequested, this, &MainWindow::restoreLastSymmetry);
    connect(optionsBar_, &OptionsBar::pathSymmetryRequested, this, [this] { pathAction(PathsPanel::Action::Symmetry, false); });
    connect(optionsBar_, &OptionsBar::transformSymmetryRequested, this, &MainWindow::transformSymmetry);
    connect(optionsBar_, &OptionsBar::hideSymmetryRequested, this, [this] {
        if (Session* s = currentSession(); s && s->symmetry()) s->setSymmetryHidden(!s->symmetryHidden());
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
        return std::pair{c && c->session()->canRestoreSymmetry(), c && c->session()->pathAt(c->session()->activePath())};
    };
    connect(optionsBar_, &OptionsBar::brushSettingsToggled, this, [this] { togglePanel(QStringLiteral("brushSettings")); });
    connect(optionsBar_, &OptionsBar::toolPresetChosen, this, &MainWindow::chooseToolPreset);
    connect(optionsBar_, &OptionsBar::toolPresetCreateRequested, this, &MainWindow::createToolPreset);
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
    connect(brushesPanel_, &BrushesPanel::brushToolNeeded, this, [this] { setTool(Tool::Brush); });
    connect(brushesPanel_, &BrushesPanel::foregroundChanged, this, &MainWindow::colorsChanged);
    connect(brushesPanel_, &BrushesPanel::changed, this, [this] {
        optionsBar_->refresh();
        brushSettingsPanel_->refresh();
        if (CanvasWidget* c = currentCanvas()) c->toolChanged();
        if (toolPresetsPanel_) toolPresetsPanel_->mark();
    });
    connect(brushesPanel_, &BrushesPanel::brushSettingsRequested, this, [this] { showPanel(QStringLiteral("brushSettings")); });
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
    gradientsPanel_->enablePanelActions(); // un dégradé glissé sur l'image s'y dépose (PhotoCraft 1a67d02b95)
    connect(gradientsPanel_, &GradientPicker::chosen, this, [this](const img::GradientPreset& preset) {
        tools_.gradient.preset = preset;
        optionsBar_->refresh();
        gradientPresetClicked(preset);
    });
    auto* gradientsView = new PresetPanel(gradientsPanel_);
    dm_->addDockWidgetTabToArea(dock("gradients", tr("Dégradés"), gradientsView), top);
    // Panneau Motifs : un clic choisit le motif des outils et de la boîte Remplir
    auto* patterns = new PatternPicker;
    patterns->setObjectName(QStringLiteral("patternsPanel"));
    patterns->enableLibraryActions();
    auto* patternsView = new PresetPanel(patterns);
    panelRows_.insert(QStringLiteral("patterns"), [patternsView](QMenu& menu) { patternsView->fillMenu(menu); });
    connect(&PatternLibrary::instance(), &PatternLibrary::storageError, this, [this](const QString& text) { statusBar()->showMessage(text, 8000); });
    connect(patterns, &PatternPicker::chosen, this, [this](const img::Pattern& pattern) {
        tools_.pattern = pattern;
        if (tools_.tool == Tool::PatternStamp) tools_.patternStampPattern = pattern;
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
    // Le sélecteur des deux carrés de couleur peut aussi prélever sur l'image (#19717).
    for (auto* well : {toolBox_->colorWell(), colorPanel_->findChild<ColorWell*>()}) {
        well->preparePicker = [this](ColorPickerDialog& picker) {
            Session* s = currentSession();
            if (!s) return;
            imagepick::attachPick(&picker, [s, &picker](QPoint p, Qt::KeyboardModifiers) {
                if (const auto color = s->pickColor(p, imagepick::sampleSize())) picker.setColor(*color);
            });
            infoPanel_->showColorHint(infoHints_);
            connect(&picker, &QDialog::finished, infoPanel_, [this] { infoPanel_->showColorHint(false); });
        };
    }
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
    connect(channelsPanel_, &ChannelsPanel::optionsRequested, this, &MainWindow::channelOptions);
    connect(channelsPanel_, &ChannelsPanel::newChannelRequested, this, [this] {
        Session* s = idleSession();
        if (!s) return;
        img::AlphaChannel start;
        start.name = s->nextChannelName().toStdString();
        const auto o = askNewChannel(this, start);
        if (o && s->newChannel(*o))
            recorder::add({.kind = recorder::Kind::NewChannel, .v = {double(o->selectedAreas), o->color[0], o->color[1], o->color[2], std::round(o->opacity * 100)}, .text = o->name});
    });
    connect(channelsPanel_, &ChannelsPanel::newSpotRequested, this, [this] {
        Session* s = idleSession();
        if (!s) return;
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
        if (Session* s = idleSession()) s->mergeSpotChannel(k);
    });
    connect(channelsPanel_, &ChannelsPanel::splitRequested, this, &MainWindow::splitChannels);
    connect(channelsPanel_, &ChannelsPanel::mergeRequested, this, &MainWindow::mergeChannels);
    dm_->addDockWidgetTabToArea(dock("channels", tr("Couches"), channelsPanel_), bottom);
    pathsPanel_ = new PathsPanel;
    connect(pathsPanel_, &PathsPanel::actionRequested, this, [this](PathsPanel::Action a, bool dialog) { pathAction(a, dialog); });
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
        if (!s || !s->editingMask() || s->editingFilterMask() || s->doc().active() < 0) return;
        const int i = s->doc().active();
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
        m.addSeparator();
        m.addAction(tr("Réduire tous les groupes"), this, [this] { layersPanel_->collapseAllGroups(); })->setEnabled(currentCanvas() != nullptr);
        m.addSeparator();
        QAction* clip = m.addAction(tr("Découper les vignettes aux limites du calque"));
        clip->setCheckable(true);
        clip->setChecked(layersPanel_->clipThumbnails());
        connect(clip, &QAction::triggered, this, [this](bool on) { layersPanel_->setThumbnails(layersPanel_->thumbnailSize(), on); });
    });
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
    }
    // Annotations : panneau flottant, fermé par défaut, comme dans Photoshop
    notesPanel_ = new NotesPanel;
    connect(notesPanel_, &NotesPanel::deleteRequested, this, &MainWindow::askDeleteNote);
    // Styles : panneau flottant, fermé par défaut (absent de « Les indispensables ») ; un clic applique le style
    stylesPanel_ = new StylePicker;
    stylesPanel_->setObjectName(QStringLiteral("stylesPanel"));
    connect(stylesPanel_, &StylePicker::chosen, this, [this](const img::StylePreset& preset, bool add) {
        Session* s = idleSession();
        const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
        const img::Layer before = l ? *l : img::Layer();
        if (s && s->applyStylePreset(preset, add) && l) recorder::add(recorder::look(before, *s->doc().activeLayer()));
    });
    connect(stylesPanel_, &StylePicker::clearRequested, this, [this] { command(QStringLiteral("layer.layerStyle.clear"))->trigger(); });
    connect(stylesPanel_, &StylePicker::newRequested, this, &MainWindow::newStylePreset);
    connect(stylesPanel_, &StylePicker::message, this, [this](const QString& t) { statusBar()->showMessage(t, 8000); });
    ads::CDockWidget* stylesDock = dock("styles", tr("Styles"), stylesPanel_);
    dm_->addDockWidgetFloating(stylesDock);
    stylesDock->toggleView(false);
    // Caractère : panneau flottant, fermé par défaut, comme dans « Les indispensables » de Photoshop
    characterPanel_ = new CharacterPanel(&tools_);
    paragraphPanel_ = new ParagraphPanel(&tools_);
    // Au texte en cours de saisie, sinon au calque de texte actif (quel que soit l'outil, comme Photoshop)
    connect(characterPanel_, &CharacterPanel::familyHovered, this, &MainWindow::previewTextFamily);
    connect(characterPanel_, &CharacterPanel::changed, this, [this] { applyTextOptions(); });
    connect(characterPanel_, &CharacterPanel::orientationRequested, optionsBar_, &OptionsBar::textOrientationRequested);
    connect(paragraphPanel_, &ParagraphPanel::changed, this, [this] { applyTextOptions(); });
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
                    t.replaceText(t.text.size(), t.text.size(), ch.toStdString());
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
    // Pendant la saisie : aux caractères sélectionnés, ou au paragraphe du texte en cours
    for (TextStylesPanel* p : {characterStylesPanel_, paragraphStylesPanel_})
        p->setEditing({[this, p](const std::string& name) {
                           CanvasWidget* c = currentCanvas();
                           if (!c || !c->canFormatText()) return false;
                           c->applyTextStyle(p == paragraphStylesPanel_, name);
                           return true;
                       },
                       [this]() -> std::optional<img::TextContent> {
                           const CanvasWidget* c = currentCanvas();
                           return c && c->canFormatText() ? std::optional(c->selectedText()) : std::nullopt;
                       }});
    ads::CDockWidget* charStylesDock = dock("characterStyles", tr("Styles de caractères"), characterStylesPanel_);
    dm_->addDockWidgetFloating(charStylesDock);
    charStylesDock->toggleView(false);
    ads::CDockWidget* paraStylesDock = dock("paragraphStyles", tr("Styles de paragraphes"), paragraphStylesPanel_);
    dm_->addDockWidgetFloating(paraStylesDock);
    paraStylesDock->toggleView(false);
    ads::CDockWidget* notes = dock("notes", tr("Annotations"), notesPanel_);
    connect(notes, &ads::CDockWidget::visibilityChanged, optionsBar_, &OptionsBar::setNotesPanelVisible);
    dm_->addDockWidgetFloating(notes);
    notes->toggleView(false);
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
    connect(cloneDock, &ads::CDockWidget::visibilityChanged, optionsBar_, &OptionsBar::setCloneSourceVisible);
    dm_->addDockWidgetFloating(cloneDock);
    cloneDock->toggleView(false);
    // Outils prédéfinis : panneau flottant, fermé par défaut
    toolPresetsPanel_ = new ToolPresetList(&tools_, false);
    toolPresetsPanel_->setObjectName(QStringLiteral("toolPresetsPanel"));
    connect(toolPresetsPanel_, &ToolPresetList::chosen, this, &MainWindow::chooseToolPreset);
    connect(toolPresetsPanel_, &ToolPresetList::createRequested, this, &MainWindow::createToolPreset);
    connect(toolPresetsPanel_, &ToolPresetList::resetRequested, this, [this](bool all) { all ? optionsBar_->askResetTools() : optionsBar_->resetTools(false); });
    ads::CDockWidget* presetsDock = dock("toolPresets", tr("Outils prédéfinis"), toolPresetsPanel_);
    dm_->addDockWidgetFloating(presetsDock);
    presetsDock->toggleView(false);
    // Touches de modification : panneau flottant, fermé par défaut
    ads::CDockWidget* keysDock = dock("modifierKeys", tr("Touches de modification"), new ModifierKeysPanel);
    dm_->addDockWidgetFloating(keysDock);
    keysDock->toggleView(false);
    createIconStrips();

    connect(colorPanel_, &ColorPanel::changed, this, &MainWindow::colorsChanged);
    connect(swatches, &SwatchesPanel::changed, this, &MainWindow::colorsChanged);
    connect(swatches, &SwatchesPanel::message, this, [this](const QString& text) { statusBar()->showMessage(text, 8000); });
}

namespace {
// Ce que les filtres sans boîte reçoivent d'un document 16 ou 32 bits, CMJN, Lab ou gris
const img::FilterExact kChannelFilter{img::FilterSamples::Channels, {}, {}}, kRgbFilter{img::FilterSamples::Rgb, {}, {}};
QString nextLayerName(const img::Document& doc, const QString& base); // plus bas
} // namespace

namespace {
constexpr struct {
    const char* suffix;
    img::FilterLayer::Kind kind;
} filterLayers[] = {
    {"blur.blur", img::FilterLayer::Kind::Blur},
    {"blur.blurMore", img::FilterLayer::Kind::BlurMore},
    {"blur.gaussianBlur", img::FilterLayer::Kind::GaussianBlur},
    {"blur.boxBlur", img::FilterLayer::Kind::BoxBlur},
    {"blur.motionBlur", img::FilterLayer::Kind::MotionBlur},
    {"blur.surfaceBlur", img::FilterLayer::Kind::SurfaceBlur},
    {"sharpen.sharpen", img::FilterLayer::Kind::Sharpen},
    {"sharpen.sharpenMore", img::FilterLayer::Kind::SharpenMore},
    {"sharpen.sharpenEdges", img::FilterLayer::Kind::SharpenEdges},
    {"sharpen.unsharpMask", img::FilterLayer::Kind::UnsharpMask},
    {"sharpen.smartSharpen", img::FilterLayer::Kind::SmartSharpen},
    {"noise.addNoise", img::FilterLayer::Kind::AddNoise},
    {"noise.despeckle", img::FilterLayer::Kind::Despeckle},
    {"noise.median", img::FilterLayer::Kind::Median},
    {"noise.dustAndScratches", img::FilterLayer::Kind::DustAndScratches},
    {"pixelate.mosaic", img::FilterLayer::Kind::Mosaic},
    {"stylize.emboss", img::FilterLayer::Kind::Emboss},
    {"stylize.findEdges", img::FilterLayer::Kind::FindEdges},
    {"stylize.solarize", img::FilterLayer::Kind::Solarize},
    {"other.highPass", img::FilterLayer::Kind::HighPass},
    {"other.minimum", img::FilterLayer::Kind::Minimum},
    {"other.maximum", img::FilterLayer::Kind::Maximum},
};
} // namespace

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
    const auto navigate = [this](LayersPanel::Step step, bool add = false) {
        return [this, step, add] { if (idleSession()) layersPanel_->navigate(step, add); };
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
             // Sur un objet dynamique, la sélection devient le masque filtrant : rien à demander
             const img::Layer* layer = s->doc().activeLayer();
             if (!s->doc().hasSelection() || s->smartFilterPending() || (layer && layer->smart)) {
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
             quickFilter(tr("Moyenne"), {[sel](img::FloatImage& px, int w, int h, int x0, int y0) {
                 if (sel.empty()) return img::averageColor(px, w, h, nullptr);
                 std::vector<uint8_t> weights(static_cast<size_t>(w) * h);
                 for (int y = 0; y < h; ++y) sel.readRow(y0 + y, x0, w, &weights[static_cast<size_t>(y) * w]);
                 img::averageColor(px, w, h, &weights);
             }, img::FilterReach::Canvas, kRgbFilter});
         }}},
        {QStringLiteral("filter.blur.blur"), {[this] { quickFilter(tr("Flou"), {[](img::FloatImage& px, int w, int h, int, int) { img::gaussianBlur(px, w, h, 0.6f); }, img::FilterReach::Layer, kChannelFilter}); }}},
        {QStringLiteral("filter.blur.blurMore"), {[this] { quickFilter(tr("Plus flou"), {[](img::FloatImage& px, int w, int h, int, int) { img::blurMore(px, w, h); }, img::FilterReach::Layer, kChannelFilter}); }}},
        {QStringLiteral("filter.blur.boxBlur"), {[this] { filterDialog(runBoxBlur); }}},
        {QStringLiteral("filter.blur.gaussianBlur"), {[this] { filterDialog(runGaussianBlur); }}},
        {QStringLiteral("filter.blur.surfaceBlur"), {[this] { filterDialog(runSurfaceBlur); }}},
        {QStringLiteral("filter.noise.addNoise"), {[this] { filterDialog(runAddNoise); }}},
        {QStringLiteral("filter.noise.despeckle"), {[this] { quickFilter(tr("Flou intérieur"), {[](img::FloatImage& px, int w, int h, int, int) { img::surfaceBlur(px, w, h, 2, 12); }, img::FilterReach::Layer,
             {img::FilterSamples::Together, [](img::FloatImage& px, img::FloatImage& black, const img::DocumentColor& c, int w, int h, int, int) {
                  for (img::FloatImage* p : {&px, &black})
                      if (!p->empty()) img::surfaceBlur(*p, w, h, 2, 12, c.format.sample != img::SampleType::U8);
              }, {}}}); }}},
        {QStringLiteral("filter.noise.dustAndScratches"), {[this] { filterDialog(runDustAndScratches); }}},
        {QStringLiteral("filter.noise.median"), {[this] { filterDialog(runMedian); }}},
        {QStringLiteral("filter.sharpen.sharpen"), {[this] { quickFilter(tr("Renforcement"), {[](img::FloatImage& px, int w, int h, int, int) { img::unsharpMask(px, w, h, 60, 0.5f, 0, true); }, img::FilterReach::Layer, kChannelFilter}); }}},
        {QStringLiteral("filter.sharpen.sharpenMore"), {[this] { quickFilter(tr("Plus net"), {[](img::FloatImage& px, int w, int h, int, int) { img::unsharpMask(px, w, h, 150, 0.6f, 0, true); }, img::FilterReach::Layer, kChannelFilter}); }}},
        {QStringLiteral("filter.sharpen.sharpenEdges"), {[this] { quickFilter(tr("Contours plus nets"), {[](img::FloatImage& px, int w, int h, int, int) { img::unsharpMask(px, w, h, 100, 0.8f, 6, true); }, img::FilterReach::Layer, kChannelFilter}); }}},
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
        {QStringLiteral("filter.adaptiveWideAngle"), {[this] { filterDialog(runAdaptiveWideAngle); }}},
        {QStringLiteral("filter.vanishingPoint"), {[this] { filterDialog(runVanishingPoint); }}},
        {QStringLiteral("filter.cameraRaw"), {[this] { filterDialog(runCameraRawFilter); }}},
        {QStringLiteral("layer.blendIntoScene"), {[this] {
             // PhotoCraft n'a pas encore de lien vers la couche d'IA partagée : aucun service ne prend le travail
             if (!blendIntoSceneAllowed()) return;
             QMessageBox::information(this, tr("Fondre dans la scène (IA)"),
                                      tr("Aucun service d'IA n'est configuré pour fondre un calque dans la scène (fonction image.harmonize) ; le document n'a pas changé."));
         }}},
        {QStringLiteral("filter.render.pictureFrame"), {[this] { renderArt(runPictureFrame); }}},
        {QStringLiteral("filter.render.tree"), {[this] { renderArt(runTree); }}},
        {QStringLiteral("filter.blur.shapeBlur"), {[this] { filterDialog(runShapeBlur); }}},
        {QStringLiteral("filter.render.lightingEffects"), {[this] { filterDialog([this](QWidget* p, Session* s) { return runLightingEffects(p, s, currentCanvas()); }); }}},
        {QStringLiteral("filter.blur.lensBlur"), {[this] { filterDialog([this](QWidget* p, Session* s) { return runLensBlur(p, s, currentCanvas()); }); }}},
        // Edition › Purger : comme Photoshop, une confirmation (l'opération ne s'annule pas)
        // Calque › Combiner les formes
        {QStringLiteral("layer.combineShapes.unite"), {[this] { combineShapes(int(img::PathOp::Combine)); }}},
        {QStringLiteral("layer.combineShapes.subtractFrontShape"), {[this] { combineShapes(int(img::PathOp::Subtract)); }}},
        {QStringLiteral("layer.combineShapes.intersectShapeAreas"), {[this] { combineShapes(int(img::PathOp::Intersect)); }}},
        {QStringLiteral("layer.combineShapes.excludeOverlappingShapes"), {[this] { combineShapes(int(img::PathOp::Exclude)); }}},
        {QStringLiteral("shape.roundCorners"), {[this] { roundCornersDialog(this, idleSession()); }}},
        {QStringLiteral("edit.purge.undo"), {[this] { purge(0); }}},
        {QStringLiteral("edit.purge.clipboard"), {[this] { purge(1); }}},
        {QStringLiteral("edit.purge.histories"), {[this] { purge(2); }}},
        {QStringLiteral("edit.purge.all"), {[this] { purge(3); }}},
        {QStringLiteral("edit.purge.videoCache"), {[this] { purge(4); }}}, // pas de vidéo : rien à libérer (PhotoCraft)
        {QStringLiteral("filter.distort.displace"), {[this] { displaceWith(); }}},
        {QStringLiteral("filter.blurGallery.fieldBlur"), {[this] { filterDialog([this](QWidget* p, Session* s) { return runBlurGallery(p, s, currentCanvas(), 0); }); }}},
        {QStringLiteral("filter.blurGallery.irisBlur"), {[this] { filterDialog([this](QWidget* p, Session* s) { return runBlurGallery(p, s, currentCanvas(), 1); }); }}},
        {QStringLiteral("filter.blurGallery.tiltShift"), {[this] { filterDialog([this](QWidget* p, Session* s) { return runBlurGallery(p, s, currentCanvas(), 2); }); }}},
        {QStringLiteral("filter.blurGallery.pathBlur"), {[this] { filterDialog([this](QWidget* p, Session* s) { return runBlurGallery(p, s, currentCanvas(), 3); }); }}},
        {QStringLiteral("filter.blurGallery.spinBlur"), {[this] { filterDialog([this](QWidget* p, Session* s) { return runBlurGallery(p, s, currentCanvas(), 4); }); }}},
        {QStringLiteral("filter.pixelate.facet"), {[this] { quickFilter(tr("Facettes"), {[](img::FloatImage& px, int w, int h, int, int) { img::facet(px, w, h); }, img::FilterReach::Layer,
             img::byLuma([](img::FloatImage& px, const std::vector<float>& luma, int w, int h, int, int) { img::facet(px, luma, w, h); })}); }}},
        {QStringLiteral("filter.pixelate.fragment"), {[this] { quickFilter(tr("Fragmentation"), {[](img::FloatImage& px, int w, int h, int, int) { img::fragment(px, w, h); }, img::FilterReach::Layer, kChannelFilter}); }}},
        {QStringLiteral("filter.render.clouds"), {[this] { renderClouds(false); }}},
        {QStringLiteral("filter.video.deInterlace"), {[this] { filterDialog(runDeinterlace); }}},
        {QStringLiteral("filter.video.ntscColors"), {[this] { quickFilter(tr("Couleurs NTSC"), {[](img::FloatImage& px, int w, int h, int, int) { img::ntscColors(px, w, h); }, img::FilterReach::Layer, kRgbFilter}); }}},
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
             if (auto done = runFilterGallery(this, s, tools_.foreground, tools_.background, initialGalleryFilter_)) {
                 lastFilter_ = std::move(done);
                 updateActions();
             }
         }}},
        {QStringLiteral("filter.stylize.emboss"), {[this] { filterDialog(runEmboss); }}},
        {QStringLiteral("filter.stylize.findEdges"), {[this] { quickFilter(tr("Tracé des contours"), {[](img::FloatImage& px, int w, int h, int, int) { img::findEdges(px, w, h); }, img::FilterReach::Layer,
             img::perChannel([](img::FloatImage& px, int w, int h, int, int, int) { img::findEdges(px, w, h); }, true)}); }}},
        {QStringLiteral("filter.stylize.solarize"), {[this] { quickFilter(tr("Solarisation"), {[](img::FloatImage& px, int w, int h, int, int) { img::solarize(px, w, h); }, img::FilterReach::Layer,
             img::perChannel([](img::FloatImage& px, int w, int h, int, int, int) { img::solarize(px, w, h); }, true)}); }}},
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
        {QStringLiteral("type.rasterizeTypeLayer"), {[this] { if (Session* s = idleSession(); s && !textsLocked(textCommandLayers(), true)) s->rasterizeTexts(textCommandLayers()); }}},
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
             // Un masque de texte en cours de saisie donne le tracé de ses lettres et reste ouvert (PhotoCraft #28145)
             if (const CanvasWidget* c = currentCanvas(); s && c && c->isTypingMask()) {
                 s->workPathFromPath(textOutline(*c->editedContent()), tr("Créer un tracé de travail"), true);
                 return;
             }
             const std::vector<int> layers = s ? textCommandLayers() : std::vector<int>();
             if (layers.size() == 1) s->workPathFromPath(textOutline(*s->doc().layer(layers.front()).text), tr("Créer un tracé de travail"), true);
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
        {QStringLiteral("view.show.patternPreviewTileBounds"), {[this] {
             // Le cadre du document parmi les copies de l'Aperçu du motif ; l'afficher rallume les Extras (PhotoCraft)
             Session* s = currentSession();
             if (!s || !patternPreview_) return;
             const bool on = s->property("tileBoundsHidden").toBool();
             s->setProperty("tileBoundsHidden", !on);
             if (on) commands_[QStringLiteral("view.extras")]->setChecked(true);
             applyExtras();
         }}},
        {QStringLiteral("view.show.all"), {[this] {
             // Afficher › Tout (PhotoCraft all_shown) : chaque élément du sous-menu affiché sauf les Tranches, et les Extras
             if (Session* s = currentSession()) s->setProperty("tileBoundsHidden", false);
             for (QAction* a : showItems()) a->setChecked(a != commands_.value(QStringLiteral("view.show.slices")));
             commands_[QStringLiteral("view.extras")]->setChecked(true);
             applyExtras();
         }}},
        {QStringLiteral("view.show.none"), {[this] {
             // Afficher › Aucun : tous les extras masqués, grille et repères compris (PhotoCraft #18527)
             if (Session* s = currentSession()) s->setProperty("tileBoundsHidden", true);
             for (const MenuEntry& m : kMenus)
                 if (QLatin1String(m.pathEn).endsWith(QLatin1String("View/Show")))
                     if (QAction* a = commands_.value(QLatin1String(m.id)); a && a->isCheckable()) a->setChecked(false);
             applyExtras();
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
             c.mode = s->doc().color.format.mode;
             styleClipboard_ = c;
             updateActions();
         }}},
        {QStringLiteral("layer.layerStyle.pasteLayerStyle"), {[this] {
             Session* s = idleSession();
             if (!s || !styleClipboard_) return;
             CopiedStyle c = *styleClipboard_;
             if (c.mode != s->doc().color.format.mode) { // d'un autre mode : seul le Gris de Fusion si garde un sens (PhotoCraft)
                 c.advanced.excluded = 0;
                 for (size_t i = 1; i < c.advanced.blendIf.size(); ++i) c.advanced.blendIf[i] = {};
             }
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
             if (!s) { // sans document : l'éclairage des prochains nouveaux documents (PhotoCraft 1ebb6513be)
                 if (currentSession()) return;
                 if (const auto l = askGlobalLight(this, newDocumentLight(), {})) {
                     QSettings().setValue(QStringLiteral("layerStyle/lightAngle"), l->angle);
                     QSettings().setValue(QStringLiteral("layerStyle/lightAltitude"), l->altitude);
                 }
                 return;
             }
             if (const auto l = askGlobalLight(this, s->doc().light, [s](img::GlobalLight x) { s->setGlobalLight(x, QString()); }))
                 s->setGlobalLight(*l, tr("Éclairage global"));
         }}},
        {QStringLiteral("layer.layerStyle.scaleEffects"), {[this] {
             Session* s = idleSession();
             const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
             if (!l || !l->style) return;
             const int i = s->doc().active();
             const img::LayerStyle before = *l->style;
             const auto scale = askScaleEffects(this, [s, i, before](double f) { s->setLayerStyle(i, img::scaleStyleRounded(before, f), QString()); });
             s->setLayerStyle(i, scale ? img::scaleStyleRounded(before, *scale) : before, scale ? tr("Mise à l'échelle des effets") : QString());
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
        {QStringLiteral("type.convertToShape"), {[this] { if (Session* s = idleSession(); s && !textsLocked(textCommandLayers())) s->convertTextsToShapes(textCommandLayers()); }}},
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
        {QStringLiteral("type.convertToParagraphText"), {[this] { convertText(TextConversion::Paragraph); }}},
        {QStringLiteral("type.convertToPointText"), {[this] { convertText(TextConversion::Point); }}},
        {QStringLiteral("type.dynamicText.block"), {[this] { switchDynamicText(true); }}},
        {QStringLiteral("type.dynamicText.off"), {[this] { switchDynamicText(false); }}},
        {QStringLiteral("type.togglePointParagraph"), {[this] { convertText(TextConversion::Toggle); }}},
        {QStringLiteral("type.detachFromPath"), {[this] { releaseTextFromPath(); }}},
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
        {QStringLiteral("layer.newAdjustmentLayer.clarityDehaze"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::ClarityDehaze, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.grain"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::Grain, true); }}},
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
             // La requête reste d'une ouverture à l'autre, tant qu'on ne change pas de document (PhotoCraft #26538)
             SearchDialog dlg(this, searchEntries());
             dlg.setQuery(searchQuery_);
             connect(&dlg, &SearchDialog::queryChanged, this, [this](const QString& text) { searchQuery_ = text; });
             dlg.exec();
         }, false}},
        {QStringLiteral("edit.checkSpelling"), {[this] {
             // Aussi pendant la saisie d'un texte : ce texte seul
             if (CanvasWidget* c = currentCanvas(); c && !c->isStroking()) runSpelling(this, c->session(), c);
         }}},
        {QStringLiteral("edit.findAndReplaceText"), {[this] {
             // Aussi pendant la saisie d'un texte : ce texte seul
             CanvasWidget* c = currentCanvas();
             if (!c || c->isStroking()) return;
             if (findReplace_ && findReplace_->isVisible()) {
                 findReplace_->activateWindow();
                 findReplace_->focusFind();
             } else findReplace_ = openFindReplace(this, c);
         }}},
        {QStringLiteral("file.scripts.imageProcessor"), {[this] {
             if (currentCanvas() && !idleSession()) return;
             ImageProcessorDialog dlg(this, tabs_->count() > 0, actionsPanel_->sets());
             if (dlg.exec() != QDialog::Accepted) return;
             const ImageProcessorSettings st = dlg.settings();
             QStringList written, errors;
             const auto report = processImages(st, processorSources(st), written, errors, processorAction(st), this);
             statusBar()->showMessage(report.summary(), 8000);
             if (!report.cancelled) showProcessorReport(this, report);
         }, false}},
        {QStringLiteral("file.automate.batch"), {[this] {
             if (currentCanvas() && !idleSession()) return;
             BatchDialog dlg(this, actionsPanel_->sets(), tabs_->count() > 0);
             if (dlg.exec() != QDialog::Accepted) return;
             QStringList errors;
             const BatchSettings st = dlg.settings();
             const int done = runBatch(st, &errors, true);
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
             if (errors.isEmpty() || !written.isEmpty()) st->save(); // pas après un traitement refusé
             QApplication::restoreOverrideCursor();
             if (!errors.isEmpty())
                 QMessageBox::warning(this, tr("Correction de l'objectif"), tr("Certaines images n'ont pas été traitées :\n%1").arg(errors.join(QLatin1Char('\n'))));
             statusBar()->showMessage(tr("Correction de l'objectif : %n fichier(s) écrit(s).", nullptr, int(written.size())), 6000);
         }, false}},
        {QStringLiteral("file.scripts.loadMultipleDicomFiles"), {[this] {
             if (currentCanvas() && !idleSession()) return;
             const QString folder = QFileDialog::getExistingDirectory(this, tr("Sélectionnez le dossier des fichiers DICOM à importer"));
             if (folder.isEmpty()) return;
             QProgressDialog wait(tr("Chargement des images DICOM…"), tr("Annuler"), 0, 1000, this);
             wait.setWindowModality(Qt::WindowModal);
             wait.setMinimumDuration(500);
             img::Document doc;
             QString error;
             const bool ok = dicom::readFolder(folder, doc, error, [&wait](double fraction) {
                 wait.setValue(std::min(999, int(1000 * fraction)));
                 return !wait.wasCanceled();
             });
             wait.reset();
             if (!ok) {
                 if (!error.isEmpty()) QMessageBox::warning(this, tr("Ouverture impossible"), error);
                 return;
             }
             auto* session = new Session(std::move(doc), tr("Chargement des fichiers DICOM"));
             session->setUntitledName(tr("Fichiers DICOM %1").arg(++untitledCounter_));
             addCanvas(session);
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
             if (Session* s = idleSession(); s && runPrint(this, s)) {
                 statusBar()->showMessage(tr("Imprimé."), 6000);
                 fireScriptEvent(QStringLiteral("print"));
             }
         }}},
        {QStringLiteral("file.printOneCopy"), {[this] {
             if (Session* s = idleSession(); s && printOneCopy(this, s)) {
                 statusBar()->showMessage(tr("Imprimé."), 6000);
                 fireScriptEvent(QStringLiteral("print"));
             }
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
        {QStringLiteral("layer.copySvg"), {[this] {
             // Calque › Copier le SVG : le texte va dans le presse-papiers
             if (Session* s = idleSession()) {
                 std::vector<std::string> omitted;
                 const std::string svg = img::layerSvg(s->doc(), defaultFontFamily().toStdString(), textLines, &omitted);
                 if (svg.empty()) return;
                 QGuiApplication::clipboard()->setText(QString::fromStdString(svg));
                 QStringList warnings;
                 for (const auto& name : omitted) warnings << tr("Le calque de filtre « %1 » a été omis du SVG.").arg(QString::fromStdString(name));
                 if (!warnings.empty()) QMessageBox::information(this, tr("Copier le SVG"), warnings.join(QLatin1Char('\n')));
                 statusBar()->showMessage(tr("SVG copié."), 6000);
             }
         }}},
        {QStringLiteral("layer.exportAs"), {[this] {
             if (Session* s = idleSession(); s && runExportAs(this, s, true)) {
                 statusBar()->showMessage(tr("Exporté."), 6000);
                 fireScriptEvent(QStringLiteral("export"));
             }
         }}},
        {QStringLiteral("file.export.exportAs"), {[this] {
             if (Session* s = idleSession(); s && runExportAs(this, s)) {
                 statusBar()->showMessage(tr("Exporté."), 6000);
                 fireScriptEvent(QStringLiteral("export"));
             }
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
        {QStringLiteral("file.saveACopy"), {[this] { runSave([this] { return saveACopy(currentCanvas()); }); }}},
        {QStringLiteral("file.revert"), {[this] { revert(); }}},
        {QStringLiteral("edit.toggleLastState"), {onSession(&Session::toggleLastState)}},
        {QStringLiteral("history.stepForward"), {onSession(&Session::redo)}},
        {QStringLiteral("history.stepBackward"), {onSession(&Session::undo)}},
        {QStringLiteral("file.save"), {[this] { runSave([this] { return save(currentCanvas()); }); }}},
        {QStringLiteral("file.saveAll"), {[this] { saveAll(); }}},
        {QStringLiteral("file.saveAs"), {[this] { runSave([this] { return saveAs(currentCanvas()); }); }}},
        {QStringLiteral("edit.customizeSaveFormats"), {[this] { saveformats::ask(this); }, false}},
        {QStringLiteral("file.exit"), {[this] { close(); }, false}},
        {QStringLiteral("edit.undo"), {onSession(&Session::undo)}},
        {QStringLiteral("edit.redo"), {onSession(&Session::redo)}},
        {QStringLiteral("edit.cut"), {[this] { cut(); }}},
        {QStringLiteral("edit.copy"), {[this] { copy(false); }}},
        {QStringLiteral("edit.copyMerged"), {[this] { copy(true); }}},
        {QStringLiteral("edit.paste"), {[this] { paste(false); }}},
        {QStringLiteral("edit.pasteSpecial.pasteInPlace"), {[this] { paste(true); }}},
        {QStringLiteral("edit.pasteSpecial.pasteWithoutFormatting"), {[this] {
             if (CanvasWidget* c = currentCanvas(); c && c->isEditingText()) c->pastePlainText();
         }}},
        {QStringLiteral("edit.pasteSpecial.pasteInto"), {[this] { paste(false, 1); }}},
        {QStringLiteral("edit.pasteSpecial.pasteOutside"), {[this] { paste(false, -1); }}},
        {QStringLiteral("edit.clear"), {[this] {
             Session* s = currentSession();
             // Outil Annotation avec une note choisie : Suppr supprime la note, pas les pixels (règle de PhotoCraft)
             if (s && tools_.tool == Tool::Note && s->selectedNote() >= 0) {
                 askDeleteNote(s->selectedNote());
                 return;
             }
             if (s && !currentCanvas()->isStroking() && canPaint(s)) s->clearSelected(tr("Effacer"), s->docColor(toToolColor(tools_.background)));
         }}},
        {QStringLiteral("edit.fill"), {[this] { fillDialog(); }}},
        {QStringLiteral("edit.contentAwareFill"), {[this] {
             Session* s = idleSession();
             if (!s || !s->contentAwareFillUnavailable().isEmpty()) return;
             std::vector<img::atn::Op> fills;
             runContentAwareFill(this, s, img::atn::op(actionsPanel_->takeSettings()), &fills);
             if (fills.empty()) return;
             // L'étape garde les réglages, pas l'état des champs ; une par Appliquer, même si l'espace se ferme par Annuler
             std::vector<std::string> values, details;
             for (const img::atn::Op& op : fills) {
                 values.push_back(img::atn::value(op));
                 for (const QString& d : contentFillDetails(op)) details.push_back(d.toStdString());
             }
             actionsPanel_->recordValues(std::move(values), std::move(details));
             actionsPanel_->keepCommand();
         }}},
        {QStringLiteral("edit.deleteAndFillSelection"), {[this] {
             QString error;
             if (Session* s = idleSession(); s && !s->deleteAndFillSelection(&error)) QMessageBox::information(this, tr("Imagine"), error);
         }}},
        {QStringLiteral("edit.stroke"), {[this] { strokeDialog(); }}},
        {QStringLiteral("image.duplicate"), {[this] { duplicateImage(); }}},
        {QStringLiteral("history.newDocument"), {[this] {
             if (Session* s = idleSession()) newHistoryDocument(s->history().index(), false);
         }}},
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
             const std::optional<img::ColorRangeOptions> o = askColorRange(this, currentCanvas(), tools_.foreground);
             if (o && !s->colorRangeSelect(*o))
                 QMessageBox::warning(this, tr("Imagine"), tr("Aucun pixel n'est sélectionné."));
         }}},
        {QStringLiteral("layer.renameLayer"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             if (s->doc().selectedLayers().size() > 1) return renameLayersDialog(*s); // un seul : sur place, dans le panneau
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
        {QStringLiteral("image.trap"), {[this] {
             Session* s = idleSession();
             if (!s || !s->canTrap()) return;
             static int lastWidth = 1;
             bool ok = false;
             const int width = QInputDialog::getInt(this, tr("Recouvrement"), tr("Largeur (pixels) :"), lastWidth, 1, 32767, 1, &ok);
             if (!ok) return;
             lastWidth = width;
             s->trap(width);
         }}},
        {QStringLiteral("layer.matting.colorDecontaminate"), {[this] { colorDecontaminate(); }}},
        {QStringLiteral("edit.definePattern"), {[this] { definePattern(); }}},
        {QStringLiteral("edit.defineBrushPreset"), {[this] { defineBrushPreset(); }}},
        {QStringLiteral("edit.presets.presetManager"), {[this] { presetManager(); }, false}},
        {QStringLiteral("file.openExrParts"), {[this] { openExrParts(); }, false}},
        {QStringLiteral("file.import.notes"), {[this] { importNotes(); }}},
        {QStringLiteral("file.scripts.browse"), {[this] { browseScript(); }, false}},
        {QStringLiteral("file.automate.createDroplet"), {[this] { createDroplet(); }, false}},
        {QStringLiteral("file.import.videoFramesToLayers"), {[this] { videoFramesToLayers(); }}},
        {QStringLiteral("file.scripts.scriptEventsManager"), {[this] {
             ScriptEventsDialog dlg(this, actionsPanel_->sets());
             dlg.exec();
         }, false}},
        {QStringLiteral("file.export.saveForWebLegacy"), {[this] {
             if (Session* s = currentSession(); s && runSaveForWeb(this, s)) fireScriptEvent(QStringLiteral("export"));
         }}},
        {QStringLiteral("edit.presets.migratePresets"), {[this] { migratePresets(); }, false}},
        {QStringLiteral("edit.defineCustomShape"), {[this] {
             // D'après le tracé choisi, sinon la forme ou le masque vectoriel du calque actif
             Session* s = idleSession();
             const img::Path* p = customShapePath(s);
             if (!p) return;
             // Un tracé du panneau s'enregistre avec celui du calque actif (PhotoCraft)
             std::optional<img::Path> whole = *p;
             if (const img::Layer* l = s->doc().activeLayer(); s->activePath() >= 0 && p == s->pathAt(s->activePath()) && l && l->vmask && !l->vmask->path.empty()) {
                 whole = l->vmask->inverted ? std::nullopt : img::withLayerPath(l->vmask->path, *p);
                 if (!whole) {
                     QMessageBox::warning(this, tr("Imagine"), tr("Impossible de réunir le tracé choisi et celui du calque actif en une seule forme : les deux "
                                                                  "découpent, l'un est inversé, ou leurs règles de remplissage diffèrent."));
                     return;
                 }
             }
             const img::Path path = img::plainOutlines(*whole);
             const img::ShapeRefusal refusal = img::shapeRefusal(path);
             if (refusal == img::ShapeRefusal::Empty)
                 QMessageBox::warning(this, tr("Imagine"), tr("Impossible de définir la forme personnalisée : le tracé est vide."));
             if (refusal != img::ShapeRefusal::None) return;
             const auto name = askShapeName(this, ShapeLibrary::instance().nextName());
             if (name) ShapeLibrary::instance().add({name->toStdString(), path});
         }}},
        {QStringLiteral("image.imageRotation.180"), {[this] { if (Session* s = idleSession()) s->turn(img::Turn::Rotate180); }}},
        {QStringLiteral("image.imageRotation.90cw"), {[this] { if (Session* s = idleSession()) s->turn(img::Turn::Rotate90Cw); }}},
        {QStringLiteral("image.imageRotation.90ccw"), {[this] { if (Session* s = idleSession()) s->turn(img::Turn::Rotate90Ccw); }}},
        {QStringLiteral("image.imageRotation.flipCanvasHorizontal"), {[this] { if (Session* s = idleSession()) s->turn(img::Turn::FlipHorizontal); }}},
        {QStringLiteral("image.imageRotation.flipCanvasVertical"), {[this] { if (Session* s = idleSession()) s->turn(img::Turn::FlipVertical); }}},
        {QStringLiteral("edit.transform.rotate180"), {[this] { turnLayerOrBox(img::Turn::Rotate180); }}},
        {QStringLiteral("edit.transform.rotate90Cw"), {[this] { turnLayerOrBox(img::Turn::Rotate90Cw); }}},
        {QStringLiteral("edit.transform.rotate90Ccw"), {[this] { turnLayerOrBox(img::Turn::Rotate90Ccw); }}},
        {QStringLiteral("edit.transform.flipHorizontal"), {[this] { turnLayerOrBox(img::Turn::FlipHorizontal); }}},
        {QStringLiteral("edit.transform.flipVertical"), {[this] { turnLayerOrBox(img::Turn::FlipVertical); }}},
        {QStringLiteral("image.imageSize"), {[this] { imageSizeDialog(); }}},
        {QStringLiteral("layer.lockLayers"), {[this] {
             Session* s = idleSession();
             if (!s || !s->doc().activeLayer()) return;
             if (const auto locks = askLocks(this, s->doc())) s->setSelectedLocks(locks->mask, locks->values);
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
        {QStringLiteral("edit.autoAlignLayers"), {[this] { autoAlignLayers(); }}},
        {QStringLiteral("edit.autoBlendLayers"), {[this] { autoBlendLayers(); }}},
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
             if (c && tools_.lastTransform && idleSession() && (c->pathTransformTarget() || canPaint(c->session())) && !c->repeatTransform(*tools_.lastTransform))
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
             // Garder en tête les sélections enregistrées, puis les sources du calque actif.
             QStringList sources;
             std::vector<std::pair<Session::SelectionSource, int>> kinds;
             for (size_t k = 0; k < s->doc().channels.size(); ++k) {
                 sources << QString::fromStdString(s->doc().channels[k].name);
                 kinds.push_back({Session::SelectionSource::Channel, static_cast<int>(k)});
             }
             if (const img::Layer* l = s->doc().activeLayer()) {
                 const QString name = QString::fromStdString(l->name);
                 if (l->hasPixels() && !l->background) {
                     sources << tr("%1 Transparence").arg(name);
                     kinds.push_back({Session::SelectionSource::Transparency, -1});
                 }
                 if (l->mask) {
                     sources << tr("%1 Masque").arg(name);
                     kinds.push_back({Session::SelectionSource::LayerMask, -1});
                 }
             }
             // La composite et ses couleurs restent disponibles même sans calque ciblé.
             const auto& doc = s->doc();
             if (img::hasComposite(doc)) {
                 sources << compositeChannelName(doc.color.format.mode);
                 kinds.push_back({Session::SelectionSource::Color, -1});
                 const auto colors = colorChannelNames(doc.color.format.mode);
                 for (int c = 0; c < img::panelColors(doc); ++c) {
                     sources << colors[c];
                     kinds.push_back({Session::SelectionSource::Color, c});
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
        {QStringLiteral("select.selectAndMask"), {[this] { selectAndMask(true); }}},
        {QStringLiteral("select.modify.feather"),
         {[this] { modifySelection(static_cast<int>(Session::Modify::Feather), "feather", tr("Contour progressif de la sélection"), tr("Rayon :"), 0.1, 1000, 1, true); }}},
        {QStringLiteral("select.grow"),
         {[this] { if (Session* s = idleSession()) s->growSelection(tools_.wand.tolerance, tools_.wand.allLayers, true); }}},
        {QStringLiteral("select.similar"),
         {[this] { if (Session* s = idleSession()) s->growSelection(tools_.wand.tolerance, tools_.wand.allLayers, false); }}},
        {QStringLiteral("layer.new.layer"), {[this] { newLayerDialog(); }}},
        {QStringLiteral("layer.new.layerViaCopy"), {[this] { layerVia(false); }}},
        {QStringLiteral("layer.new.layerViaCut"), {[this] { layerVia(true); }}},
        {QStringLiteral("layer.duplicate"), {[this] { duplicateLayerDialog(); }}},
        {QStringLiteral("layer.delete"), {[this] { deleteLayers(); }}},
        {QStringLiteral("layer.new.group"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             if (const auto g = askNewGroup(this, s->nextGroupName(), false, s->doc().color.format)) {
                 s->newGroup(g->name, g->mode, g->opacity);
                 s->amendLayerColor(g->color);
             }
         }}},
        {QStringLiteral("layer.new.groupFromLayers"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             if (const auto g = askNewGroup(this, s->nextGroupName(), true, s->doc().color.format)) {
                 s->groupSelected(g->name, g->mode, g->opacity, true);
                 s->amendLayerColor(g->color);
             }
         }}},
        {QStringLiteral("layer.new.artboard"), {[this] {
             // Calque › Nouveau › Plan de travail… : à la taille du canevas, à droite du dernier plan (PhotoCraft)
             Session* s = idleSession();
             if (!s) return;
             const img::Document& d = s->doc();
             const QString name = QString::fromStdString(img::nextArtboardName(d, tr("Plan de travail").toStdString()));
             QSize size(d.width(), d.height()); // celle du plan le plus haut de la pile, sinon celle du document
             for (const img::Layer& l : d.layers())
                 if (l.artboard) size = QSize(l.artboard->rect.w, l.artboard->rect.h);
             auto c = askArtboard(this, tr("Nouveau plan de travail"), name, size);
             if (!c) return;
             c->board.color = s->keptColor(c->board.color);
             const std::string n = c->name.toStdString();
             s->editLayers([&](img::Document& doc) {
                 img::makeArtboard(doc, img::newArtboardRect(doc, c->width, c->height), c->board, n, false, true);
                 return true;
             }, tr("Nouveau plan de travail"));
         }}},
        {QStringLiteral("layer.new.artboardFromGroup"), {[this] {
             Session* s = idleSession();
             if (s && s->editLayers([](img::Document& doc) { return img::artboardFromGroup(doc, doc.active(), img::Artboard{}) >= 0; },
                                    tr("Plan de travail d'après un groupe")))
                 setTool(Tool::Artboard); // PhotoCraft : l'outil Plan de travail devient l'outil courant
         }}},
        {QStringLiteral("layer.new.artboardFromLayers"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             const img::Document& d = s->doc();
             img::Rect b;
             for (int k : d.selectedBlocks()) b = b.united(img::shownBounds(d, k));
             if (b.empty()) b = d.bounds();
             const QString name = QString::fromStdString(img::nextArtboardName(d, tr("Plan de travail").toStdString()));
             auto c = askArtboard(this, tr("Plan de travail d'après des calques"), name, QSize(b.w, b.h));
             if (!c) return;
             c->board.color = s->keptColor(c->board.color);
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
        {QStringLiteral("layer.convertToMockup"), {[this] { convertToMockup(); }}},
        {QStringLiteral("layer.fillBehind"), {[this] {
             if (Session* s = idleSession())
                 s->fillBehind(toolRgb(tools_.foreground, true),
                               nextLayerName(s->doc(), tr("Arrière-plan")));
         }}},
        // Pinceau mélangeur (PhotoCraft #11959, #13056)
        {QStringLiteral("brush.mixer.load"), {[this] { optionsBar_->loadMixer(false); }, false}},
        {QStringLiteral("brush.mixer.clean"), {[this] { optionsBar_->loadMixer(true); }, false}},
        {QStringLiteral("brush.mixer.autoLoad"), {[this] { toggleMixer(tools_.mixer.loadAfterStroke); }, false}},
        {QStringLiteral("brush.mixer.autoClean"), {[this] { toggleMixer(tools_.mixer.cleanAfterStroke); }, false}},
        {QStringLiteral("brush.mixer.sampleAllLayers"), {[this] { toggleMixer(tools_.mixerSampleAll); }, false}},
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
        // Sans ligne de menu : barre des tâches et Actions rapides de Propriétés
        {QStringLiteral("layer.removeBackground"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             QApplication::setOverrideCursor(Qt::WaitCursor);
             const bool found = s->removeBackground();
             QApplication::restoreOverrideCursor();
             if (!found) statusBar()->showMessage(tr("Aucun sujet trouvé."), 5000);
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
             const img::Path letters = l->text ? textOutline(*l->text) : img::Path{};
             const auto size = img::convertSize(*l, letters);
             const auto c = askFrame(this, QString::fromStdString(l->name), size ? QSizeF((*size)[0], (*size)[1]) : QSizeF(100, 100), true);
             if (!c) return;
             const std::string name = c->name.toStdString();
             s->editLayers([&](img::Document& doc) { return img::convertToFrame(doc, doc.active(), name, c->width, c->height, letters) >= 0; },
                           tr("Convertir en cadre"));
         }}},
        {QStringLiteral("layer.new.layerFromBackground"), {[this] {
             Session* s = idleSession();
             if (!s || !s->activeIsBackground()) return;
             if (const auto l = askNewLayer(this, tr("Calque 0"), 0, s->doc().color.format)) {
                 s->layerFromBackground(l->name, l->mode, l->opacity);
                 s->amendLayerColor(l->color);
             }
         }}},
        {QStringLiteral("layer.new.backgroundFromLayer"), {[this] {
             if (Session* s = idleSession()) s->backgroundFromLayer(s->docColor(toRgba8(tools_.background)));
         }}},
        {QStringLiteral("layer.groupLayers"), {[this] {
             if (Session* s = idleSession()) s->groupSelected(s->nextGroupName());
         }}},
        {QStringLiteral("layer.ungroupLayers"), {[this] {
             if (Session* s = idleSession()) s->ungroupLayers();
         }}},
        {QStringLiteral("layer.selectAbove"), {navigate(LayersPanel::Step::Above)}},
        {QStringLiteral("layer.selectBelow"), {navigate(LayersPanel::Step::Below)}},
        {QStringLiteral("layer.selectTop"), {navigate(LayersPanel::Step::Top)}},
        {QStringLiteral("layer.selectBottom"), {navigate(LayersPanel::Step::Bottom)}},
        {QStringLiteral("layer.addAboveToSelection"), {navigate(LayersPanel::Step::Above, true)}},
        {QStringLiteral("layer.addBelowToSelection"), {navigate(LayersPanel::Step::Below, true)}},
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
        // Tous les calques : ceux que le panneau Calques liste quand son filtre agit, sur le filtre du document actif
        // (PhotoCraft #27747) ; le contenu d'un cadre n'a pas de ligne
        {QStringLiteral("select.allLayers"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             layersPanel_->setSession(s);
             if (!layersPanel_->filtering()) return s->selectAllLayers();
             const std::vector<int> listed = layersPanel_->listedLayers();
             s->selectAllLayers(&listed);
         }}},
        {QStringLiteral("select.deselectLayers"), {onSession(&Session::deselectLayers)}},
        {QStringLiteral("select.focusArea"), {[this] { focusArea(); }}},
        // Sélection › Convertir en forme (règle de PhotoCraft) : le contour de la sélection, tracé avec une tolérance de
        // 2 px, devient un calque de forme « Forme n » rempli de la couleur de premier plan
        {QStringLiteral("select.convertToShape"), {[this] {
             Session* s = idleSession();
             if (!s || !s->doc().hasSelection()) return;
             const img::Path path = img::traceSelection(s->doc().selection(), 2.0);
             if (s->newShapeLayer(path, s->docColor(toToolColor(tools_.foreground)), tr("Forme"), std::nullopt, tr("Convertir en forme")) < 0)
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
             togglePanel(QStringLiteral("glyphs"));
         },
                                                false}},
        {QStringLiteral("type.panels.characterStyles"), {[this] {
             togglePanel(QStringLiteral("characterStyles"));
         },
                                                         false}},
        {QStringLiteral("type.panels.paragraphStyles"), {[this] {
             togglePanel(QStringLiteral("paragraphStyles"));
         },
                                                         false}},
        {QStringLiteral("type.panels.paragraph"), {[this] {
             togglePanel(QStringLiteral("paragraph"));
         },
                                                   false}},
        // Texte › Panneaux › Panneau Caractère : ouvre ou ferme le panneau
        {QStringLiteral("type.panels.character"), {[this] {
             togglePanel(QStringLiteral("character"));
         },
                                                   false}},
        // Texte › Taille de l'aperçu de la police (réglage gardé, Moyenne par défaut)
        // Texte › Options de langue : un choix retenu, sans autre effet (comme PhotoCraft)
        {QStringLiteral("image.variables.define"), {[this] { variablesDialog(false); }}},
        {QStringLiteral("image.variables.dataSets"), {[this] { variablesDialog(true); }}},
        {QStringLiteral("image.applyDataSet"), {[this] { applyDataSetDialog(); }}},
        {QStringLiteral("file.import.variableDataSets"), {[this] { importDataSets(); }}},
        {QStringLiteral("file.export.dataSetsAsFiles"), {[this] { exportDataSets(); }}},
        {QStringLiteral("type.matchFont"), {[this] {
             CanvasWidget* c = currentCanvas();
             if (!c || c->isEditingText()) return;
             if (MatchFontDialog* d = currentMatchFontDialog()) {
                 d->raise();
                 d->activateWindow();
                 return;
             }
             auto* d = new MatchFontDialog(this, c, [this](const QString& family, const QString& style) {
                 // La police choisie devient celle de l'outil Texte
                 tools_.textDefault.family = tools_.text.family = family.toStdString();
                 tools_.textDefault.style = tools_.text.style = style.toStdString();
                 syncTextOptions();
             });
             d->show();
         }}},
        {QStringLiteral("type.languageOptions.defaultFeatures"), {[] { QSettings().remove(QStringLiteral("type/languageFeatures")); }, false}},
        {QStringLiteral("type.languageOptions.eastAsianFeatures"), {[] { QSettings().setValue(QStringLiteral("type/languageFeatures"), 1); }, false}},
        {QStringLiteral("type.languageOptions.middleEasternFeatures"), {[] { QSettings().setValue(QStringLiteral("type/languageFeatures"), 2); }, false}},
        {QStringLiteral("type.languageOptions.middleEasternAndSouthAsianComposer"), {[this] {
             QSettings().setValue(QStringLiteral("type/middleEasternComposer"),
                                  commands_[QStringLiteral("type.languageOptions.middleEasternAndSouthAsianComposer")]->isChecked());
         }, false}},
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
             showPanel(QStringLiteral("layers"));
             layersPanel_->findLayers();
         }}},
        {QStringLiteral("select.isolateLayers"), {[this] {
             showPanel(QStringLiteral("layers"));
             layersPanel_->toggleIsolate();
             updateActions();
         }}},
        {QStringLiteral("layer.hideLayers"), {onSession(&Session::toggleSelectedLayersVisible)}},
        {QStringLiteral("layer.linkLayers"), {onSession(&Session::toggleLinkLayers)}},
        {QStringLiteral("layer.selectLinkedLayers"), {onSession(&Session::selectLinkedLayers)}},
        {QStringLiteral("select.editInQuickMaskMode"), {[this] {
             CanvasWidget* c = currentCanvas();
             if (!c || c->isStroking()) return;
             Session* s = c->session();
             // Un document Bitmap n'a pas de couches : on n'y entre pas, l'alerte le dit ; en sortir reste permis (PhotoCraft #25432)
             if (!s->inQuickMask() && s->doc().color.format.mode == img::ColorMode::Bitmap) {
                 QMessageBox box(QMessageBox::Warning, tr("Imagine"), tr("Le mode Masque demande des couches, et les documents Bitmap n'en ont pas."), QMessageBox::Ok, this);
                 box.setObjectName(QStringLiteral("quickMaskBitmap"));
                 box.exec();
                 commands_[QStringLiteral("select.editInQuickMaskMode")]->setChecked(false); // l'action cochable s'était cochée
                 toolBox_->quickMaskButton()->setChecked(false);
                 return;
             }
             s->toggleQuickMask(&tools_.quickMaskOptions);
         }}},
        {QStringLiteral("view.zoomIn"), {onCanvas([this](CanvasWidget* c) {
             c->zoomStep(true);
             if (tools_.zoomResizesWindows) fitWindowToZoom(c);
         })}},
        {QStringLiteral("view.zoomOut"), {onCanvas([this](CanvasWidget* c) {
             c->zoomStep(false);
             if (tools_.zoomResizesWindows) fitWindowToZoom(c);
         })}},
        {QStringLiteral("view.fitOnScreen"), {onCanvas([this](CanvasWidget* c) { fitOnScreen(c, false); })}},
        {QStringLiteral("view.actualPixels"), {onCanvas([](CanvasWidget* c) { c->zoomActual(); })}},
        // Taille réelle utilise les dimensions physiques de l'écran. Les coordonnées de Qt sont en
        // pixels logiques. PhotoCraft garde la partie entière des ppp de l'écran, sans toucher au document.
        {QStringLiteral("view.actualSize"), {onCanvas([this](CanvasWidget* c) {
             double ppi = prefs_.screenResolution;
             if (const auto* screen = c->screen()) {
                 const double mm = screen->physicalSize().width();
                 const double px = screen->geometry().width() * screen->devicePixelRatio();
                 if (mm > 0 && std::isfinite(mm) && px * 25.4 >= mm) ppi = px * 25.4 / mm;
             }
             c->zoomTo(std::floor(ppi) / c->devicePixelRatioF() / std::max(1.0, c->session()->doc().resolution), QRectF(c->rect()).center());
         })}},
        {QStringLiteral("view.printSize"), {onCanvas([this](CanvasWidget* c) {
             c->zoomTo(std::floor(prefs_.screenResolution) / std::max(1.0, c->session()->doc().resolution), QRectF(c->rect()).center());
         })}},
        {QStringLiteral("view.fitLayersOnScreen"), {onCanvas([](CanvasWidget* c) { c->fitLayersToWindow(); })}},
        {QStringLiteral("view.twoHundredPercent"), {onCanvas([](CanvasWidget* c) { c->zoomTo(2, c->rect().center()); })}},
    };
    // Fichiers récents, préférences, raccourcis : sans document
    h.insert(QStringLiteral("file.openRecent.clear"), {[this] { storeRecent({}); }, false});
    h.insert(QStringLiteral("window.home"), {[this] { setHomeVisible(tabs_->count() == 0 || pages_->currentWidget() != home_); }, false});
    h.insert(QStringLiteral("edit.preferences.rawDefaults"), {[this] { rawio::preferences(this); }, false});
    const QStringList pages = preferencePageIds();
    for (int k = 0; k < pages.size(); ++k) h.insert(pages[k], {[this, k] { openPreferences(k); }, false});
    h.insert(QStringLiteral("edit.keyboardShortcuts"), {[this] { editShortcuts(); }, false});
    h.insert(QStringLiteral("edit.menus"), {[this] { editShortcuts(1); }, false});
    // Texte › Convertir le texte de point et de paragraphe : une seule entrée, dont le libellé suit le calque actif (PhotoCraft #18338)
    h.insert(QStringLiteral("type.convertTextShape"), {[this] { convertText(TextConversion::Toggle); }, false});
    // Texte › Remplacer toutes les polices manquantes : par la police par défaut (règle de PhotoCraft)
    h.insert(QStringLiteral("type.replaceAllMissingFonts"), {[this] {
                 if (missingFonts(currentSession()).isEmpty()) return;
                 replaceFonts([fallback = defaultFontFamily().toStdString()](const img::CharStyle& c) { return missingTextFont(c).isEmpty() ? std::nullopt : std::optional(fallback); },
                              tr("Remplacer toutes les polices manquantes"));
             }});
    // Texte › Gérer les polices manquantes… (PhotoCraft #18322) : une ligne par face manquante (famille et style), qui
    // garde la face ou prend la police par défaut ou une police installée que le document utilise déjà ; la case
    // remplace tout par la police par défaut. Rien n'est retenu d'une ouverture à l'autre.
    h.insert(QStringLiteral("type.resolveMissingFonts"), {[this] {
                 Session* s = currentSession();
                 const std::vector<std::pair<std::string, std::string>> faces = missingFaces(s);
                 if (faces.empty()) return;
                 const QString fallback = defaultFontFamily();
                 QStringList used;
                 for (const img::Layer& l : s->doc().layers()) {
                     if (!l.text) continue;
                     for (const img::CharRun& r : l.text->charRuns())
                         if (const QString f = QString::fromStdString(r.style.family); !f.isEmpty() && QFontDatabase::hasFamily(f) && f != fallback && !used.contains(f)) used << f;
                 }
                 used.sort();
                 QDialog dlg(this);
                 dlg.setObjectName(QStringLiteral("resolveFontsDialog"));
                 dlg.setWindowTitle(tr("Gérer les polices manquantes"));
                 auto* root = new QVBoxLayout(&dlg);
                 auto* about = new QLabel(tr("Certaines polices de ce document sont manquantes. Remplacez chacune par la police par défaut ou par une "
                                             "police que le document utilise déjà, ou remplacez-les toutes par la police par défaut. Les "
                                             "changements s'appliquent à tout le document."));
                 about->setWordWrap(true);
                 root->addWidget(about);
                 auto* form = new QFormLayout;
                 std::vector<QComboBox*> boxes;
                 for (size_t r = 0; r < faces.size(); ++r) {
                     auto* box = new QComboBox;
                     box->setObjectName(QStringLiteral("resolveFont%1").arg(r));
                     box->addItem(tr("Ne pas remplacer"));
                     box->addItem(fallback, fallback);
                     for (const QString& f : used) box->addItem(f, f);
                     box->insertSeparator(2);
                     const QString family = QString::fromStdString(faces[r].first), style = QString::fromStdString(faces[r].second);
                     const bool regular = style.isEmpty() || style.compare(QLatin1String("Regular"), Qt::CaseInsensitive) == 0;
                     form->addRow(regular ? family : family + QLatin1Char(' ') + style, box);
                     boxes.push_back(box);
                 }
                 root->addLayout(form);
                 auto* all = new QCheckBox(tr("Remplacer toutes les polices manquantes par la police par défaut"));
                 all->setObjectName(QStringLiteral("resolveFontsAll"));
                 connect(all, &QCheckBox::toggled, &dlg, [&boxes](bool on) {
                     for (QComboBox* box : boxes) box->setEnabled(!on);
                 });
                 root->addWidget(all);
                 auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
                 buttons->button(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
                 connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
                 connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
                 root->addWidget(buttons);
                 if (dlg.exec() != QDialog::Accepted) return;
                 if (all->isChecked()) {
                     commands_[QStringLiteral("type.replaceAllMissingFonts")]->trigger();
                     return;
                 }
                 std::map<std::pair<std::string, std::string>, std::string> chosen;
                 for (size_t r = 0; r < faces.size(); ++r)
                     if (const QString to = boxes[r]->currentData().toString(); !to.isEmpty()) chosen[faces[r]] = to.toStdString();
                 if (chosen.empty()) return;
                 replaceFonts(
                     [&chosen](const img::CharStyle& c) -> std::optional<std::string> {
                         const auto it = chosen.find({c.family, c.style});
                         return it == chosen.end() ? std::nullopt : std::optional(it->second);
                     },
                     tr("Remplacer les polices"));
             }});
    // Texte › Enregistrer / Charger les styles de texte par défaut (PhotoCraft) : les réglages du calque de texte actif,
    // gardés tant qu'Imagine est ouvert, puis posés sur les calques de texte choisis. Sans calque de texte, rien ne se
    // passe. Le texte à venir et les nouveaux documents n'en dépendent pas (#27927)
    h.insert(QStringLiteral("type.saveDefaultTypeStyles"), {[this] {
                 const Session* s = idleSession();
                 if (!s || !s->doc().hasActive() || !s->doc().activeLayer()->text) return;
                 defaultTypeStyles_ = img::defaultTypeStylesOf(*s->doc().activeLayer()->text);
             }});
    h.insert(QStringLiteral("type.loadDefaultTypeStyles"), {[this] {
                 Session* s = idleSession();
                 if (!s) return;
                 const std::vector<int> layers = s->selectedTextLayers();
                 if (layers.empty()) return;
                 if (!defaultTypeStyles_) {
                     statusBar()->showMessage(tr("Aucun style de texte par défaut n'a été enregistré."), 8000);
                     return;
                 }
                 s->changeTexts(layers, [this](const img::TextContent& t) { return img::withDefaultTypeStyles(t, *defaultTypeStyles_); },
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
                     if (CanvasWidget* c = currentCanvas()) c->session()->setPixelAspect(r, {}, tr("Format des pixels"));
                     updateActions();
                 }});
    h.insert(QStringLiteral("view.pixelAspectRatio.custom"), {[this] {
                 CanvasWidget* c = currentCanvas();
                 if (!c) return;
                 QDialog dlg(this);
                 dlg.setObjectName(QStringLiteral("pixelAspectDialog"));
                 dlg.setWindowTitle(tr("Enregistrer le format des pixels"));
                 auto* form = new QFormLayout(&dlg);
                 const auto& savedName = c->session()->doc().pixelAspect.name;
                 auto* name = new QLineEdit(savedName.empty() ? tr("Format des pixels personnalisé") : QString::fromStdString(savedName));
                 name->setObjectName(QStringLiteral("pixelAspectName"));
                 name->setMaxLength(1024);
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
                 const QString n = name->text().trimmed();
                 c->session()->setPixelAspect(factor->value(), n, tr("Format des pixels"));
                 if (!n.isEmpty()) { // rejoint le sous-menu (PhotoCraft)
                     QSettings st;
                     QVariantMap saved = st.value(QStringLiteral("view/pixelAspects")).toMap();
                     saved.insert(n, factor->value());
                     st.setValue(QStringLiteral("view/pixelAspects"), saved);
                     fillPixelAspectMenu();
                 }
                 updateActions();
             }});
    // Supprimer le format des pixels… (PhotoCraft) : un préréglage ou un format enregistré quitte le sous-menu, Pixels
    // carrés jamais ; les documents ne changent pas. Rien n'est retenu d'une ouverture à l'autre.
    h.insert(QStringLiteral("view.pixelAspectRatio.delete"), {[this] {
                 QSettings st;
                 const QStringList deleted = st.value(QStringLiteral("view/pixelAspectsDeleted")).toStringList();
                 QVariantMap saved = st.value(QStringLiteral("view/pixelAspects")).toMap();
                 QDialog dlg(this);
                 dlg.setObjectName(QStringLiteral("deletePixelAspectDialog"));
                 dlg.setWindowTitle(tr("Supprimer le format des pixels"));
                 auto* root = new QHBoxLayout(&dlg);
                 auto* field = new QVBoxLayout;
                 field->addWidget(new QLabel(tr("Paramètre prédéfini :")));
                 root->addLayout(field, 1);
                 auto* preset = new QComboBox;
                 preset->setObjectName(QStringLiteral("pixelAspectPreset"));
                 for (const auto& [id, ratio] : kPixelAspects)
                     if (QLatin1String(id) == QLatin1String("view.pixelAspectRatio.square") || !deleted.contains(QLatin1String(id)))
                         preset->addItem(QLatin1String(id) == QLatin1String("view.pixelAspectRatio.square") ? tr("Pixels carrés") : commands_[QLatin1String(id)]->text().remove(QLatin1Char('&')), QLatin1String(id));
                 for (auto it = saved.begin(); it != saved.end(); ++it)
                     preset->addItem(QStringLiteral("%1 (%2)").arg(it.key(), QLocale().toString(it.value().toDouble(), 'g', 6)), QStringLiteral("saved.") + it.key());
                 if (auto* model = qobject_cast<QStandardItemModel*>(preset->model())) model->item(0)->setEnabled(false); // Pixels carrés
                 if (preset->count() < 2) return;
                 preset->setCurrentIndex(1);
                 field->addWidget(preset);
                 field->addStretch();
                 auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, Qt::Vertical);
                 buttons->button(QDialogButtonBox::Ok)->setText(tr("Supprimer"));
                 buttons->button(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
                 connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
                 connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
                 root->addWidget(buttons);
                 if (dlg.exec() != QDialog::Accepted) return;
                 const QString key = preset->currentData().toString();
                 if (key.startsWith(QLatin1String("saved."))) {
                     saved.remove(key.mid(6));
                     st.setValue(QStringLiteral("view/pixelAspects"), saved);
                 } else if (key != QLatin1String("view.pixelAspectRatio.square")) {
                     st.setValue(QStringLiteral("view/pixelAspectsDeleted"), QStringList(deleted) << key);
                 }
                 fillPixelAspectMenu();
                 updateActions();
             }});
    // Réinitialiser les formats des pixels… (PhotoCraft) : OK remet la liste d'usine seule ; Ajouter la remet et garde
    // les formats enregistrés que la liste d'usine ne donne pas déjà ; ni le format affiché ni les documents ne changent
    h.insert(QStringLiteral("view.pixelAspectRatio.reset"), {[this] {
                 QMessageBox box(QMessageBox::Warning, QStringLiteral("Imagine"), tr("Remplacer les formats des pixels actuels par les valeurs par défaut ?"), QMessageBox::NoButton, this);
                 box.setObjectName(QStringLiteral("resetPixelAspectBox"));
                 QPushButton* ok = box.addButton(tr("OK"), QMessageBox::AcceptRole);
                 box.addButton(tr("Annuler"), QMessageBox::RejectRole);
                 QPushButton* append = box.addButton(tr("Ajouter"), QMessageBox::ActionRole);
                 box.setDefaultButton(ok);
                 box.exec();
                 if (box.clickedButton() != ok && box.clickedButton() != append) return;
                 QSettings st;
                 st.remove(QStringLiteral("view/pixelAspectsDeleted"));
                 QVariantMap saved = st.value(QStringLiteral("view/pixelAspects")).toMap();
                 if (box.clickedButton() == ok) saved.clear();
                 else
                     for (auto it = saved.begin(); it != saved.end();)
                         if (std::any_of(std::begin(kPixelAspects), std::end(kPixelAspects), [&it](const auto& f) { return std::abs(f.second - it.value().toDouble()) < 0.0005; })) it = saved.erase(it);
                         else ++it;
                 if (saved.isEmpty()) st.remove(QStringLiteral("view/pixelAspects"));
                 else st.setValue(QStringLiteral("view/pixelAspects"), saved);
                 fillPixelAspectMenu();
                 updateActions();
             }, false});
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
                 // Un onglet juste après la première, dans le même cadre ou la même fenêtre flottante, à 100 % (PhotoCraft
                 // #28420)
                 CanvasWidget* view = addCanvas(c->session(), c);
                 view->openAtActualSize();
                 view->setViewColor(c->viewColor());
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
    // Kana et Italiques romains : dans le texte japonais seulement ; le sens suit sa première plage visée (PhotoCraft)
    for (const auto& [id, bit, tag] : kJapaneseToggles)
        h.insert(QLatin1String(id), {[this, bit, tag] {
                     if (!japaneseFeatureOffered(tag)) return;
                     const bool on = !japaneseFeature(bit).value_or(false);
                     tools_.textShown.openType = on ? tools_.textShown.openType & ~bit : tools_.textShown.openType | bit; // toujours un changement
                     changeTextFeatures([bit, on](img::TextContent& t) { t.openType = on ? t.openType | bit : t.openType & ~bit; });
                 }});
    // Formes japonaises : une au plus ; choisir celle en place revient à la forme par défaut
    for (const auto& [id, bit, tag] : kJapaneseForms)
        h.insert(QLatin1String(id), {[this, bit] {
                     const uint32_t form = (tools_.text.openType & OT::JapaneseForms) == bit ? 0 : bit;
                     tools_.textShown.openType = (tools_.textShown.openType & ~OT::JapaneseForms) | (~form & OT::JapaneseForms);
                     changeTextFeatures([form](img::TextContent& t) { t.openType = (t.openType & ~OT::JapaneseForms) | form; });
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
                 if (img::pdfImportAvailable()) {
                     filters << QStringLiteral("PDF (*)");
                     formats << QStringLiteral("pdf");
                 }
                 filters << QStringLiteral("Photoshop (*)") << tr("Format de document volumineux (*)");
                 formats << QStringLiteral("psd") << QStringLiteral("psb");
                 filters << QStringLiteral("OpenRaster (*)") << QStringLiteral("Krita (*)") << QStringLiteral("GIMP (*)") << QStringLiteral("Paint.NET (*)");
                 formats << QStringLiteral("ora") << QStringLiteral("kra") << QStringLiteral("xcf") << QStringLiteral("pdn");
                 for (const QString& f : imageio::readableSuffixes()) {
                     if (f == QLatin1String("pdf") || psdfiles::isSuffix(f)) continue;
                     filters << QStringLiteral("%1 (*)").arg(f.toUpper());
                     formats << f;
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
    h.insert(QStringLiteral("file.automate.photomerge"), {[this] {
                 if (!idleSession() && currentCanvas()) return;
                 const auto choice = askPhotomerge(this, tabs_->count());
                 if (!choice) return;
                 QString error, warning;
                 QApplication::setOverrideCursor(Qt::WaitCursor);
                 const bool ok = photomerge(*choice, error, &warning);
                 QApplication::restoreOverrideCursor();
                 if (!ok || !warning.isEmpty()) QMessageBox::warning(this, tr("Photomerge"), ok ? warning : error);
             },
                                                         false});
    h.insert(QStringLiteral("file.automate.mergeToHdrPro"), {[this] { mergeToHdrPro(); }, false});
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
                 // Le tracé choisi dans le panneau Tracés, sinon tous
                 const int row = s->activePath() >= 0 ? 2 + s->activePath() : s->activePath() == Session::kLayerPath && s->hasLayerPath() ? which->count() - 1 : 1;
                 which->setCurrentIndex(std::min(row, which->count() - 1));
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
    h.insert(QStringLiteral("file.export.colorLookupTables"), {[this] { exportColorLookupDialog(); }});
    h.insert(QStringLiteral("edit.toolbar"), {[this] {
                 ToolbarDialog dlg(toolBox_->toolbarLayout(), this);
                 for (const QString& id : std::as_const(done_))
                     if (const QString k = commands_.value(id) ? commands_.value(id)->shortcut().toString(QKeySequence::PortableText) : QString(); k.size() == 1)
                         dlg.taken.insert(k[0].toLatin1(), labels_.value(id));
                 if (dlg.exec() != QDialog::Accepted) return;
                 setToolKeys(dlg.letters());
                 setToolbarLayout(dlg.toolbarLayout());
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
                 const auto option = [&](const QString& label, const char* id) {
                     auto* box = new QCheckBox(label);
                     box->setObjectName(QLatin1String(id));
                     cl->addWidget(box);
                     return box;
                 };
                 auto* shortcuts = option(tr("Raccourcis clavier"), "workspaceShortcuts");
                 auto* menus = option(tr("Menus"), "workspaceMenus");
                 auto* toolbar = option(tr("Barre d'outils"), "workspaceToolbar");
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
                 newWorkspace(n, {shortcuts->isChecked(), menus->isChecked(), toolbar->isChecked()});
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
                 auto* canvas = currentCanvas();
                 if (!canvas || !idleSession()) return;
                 if (!scaleDialog_ || !scaleDialog_->isVisible()) {
                     scaleDialog_ = measurementScaleDialog(canvas, [this, canvas](const img::MeasurementScale& scale) {
                         if (currentCanvas() != canvas || !idleSession()) return;
                         canvas->session()->setMeasurementScale(scale, tr("Échelle de mesure personnalisée"));
                         updateStatus();
                     });
                     scaleDialog_->show();
                 }
                 scaleDialog_->raise();
                 scaleDialog_->activateWindow();
             }});
    h.insert(QStringLiteral("image.analysis.selectDataPoints"), {[this] {
                 if (askDataPoints(this, measureLog_.dataPoints)) saveMeasurementPoints(measureLog_.dataPoints);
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
                     t.m[5] = static_cast<float>(img::scaleTextBaseline(d, *bar, fontPx, o->textTop));
                     label = t;
                 }
                 bool replace = false;
                 if (!s->scaleMarkers().empty()) {
                     QMessageBox ask(QMessageBox::Question, QStringLiteral("Imagine"), tr("Supprimer les marqueurs d'échelle existants ?"), QMessageBox::NoButton, this);
                     QPushButton* remove = ask.addButton(tr("Supprimer"), QMessageBox::AcceptRole);
                     QPushButton* keep = ask.addButton(tr("Conserver"), QMessageBox::NoRole);
                     ask.setDefaultButton(remove);
                     ask.setEscapeButton(ask.addButton(tr("Annuler"), QMessageBox::RejectRole));
                     ask.exec();
                     if (ask.clickedButton() != remove && ask.clickedButton() != keep) return;
                     replace = ask.clickedButton() == remove;
                 }
                 s->placeScaleMarker(*bar, {v, v, v, 255}, label, replace);
             }});
    for (const auto& entry : filterLayers) {
        const QString suffix = QString::fromLatin1(entry.suffix);
        h.insert(QStringLiteral("layer.newFilterLayer.") + suffix, {[this, suffix, kind = entry.kind] {
                     Session* s = idleSession();
                     if (!s) return;
                     QString base = labels_.value(QStringLiteral("filter.") + suffix);
                     base.remove(QChar(0x2026)).replace(QStringLiteral("&&"), QStringLiteral("&"));
                     runFilterLayer(this, s, kind, nextLayerName(s->doc(), base));
                 }});
    }
    // Les numéros suivent la liste du panneau sans compter le masque de fusion.
    h.insert(QStringLiteral("channel.target.layerMask"), {[this] {
                 if (auto* s = idleSession(); s && s->hasMask()) {
                     if (s->alphaTarget() >= 0) s->selectChannel(-1, false);
                     s->setEditingMask(true);
                 }
             }});
    for (int slot = 2; slot <= 11; ++slot)
        for (const bool load : {false, true})
            h.insert(channelCommand(slot, load), {[this, slot, load] {
                         auto* s = idleSession();
                         if (!s) return;
                         const auto& d = s->doc();
                         const auto c = img::channelAtSlot(d, slot);
                         if (!c) return;
                         const int k = *c - img::alphaBase(d);
                         if (!load) {
                             s->selectChannel(*c, false);
                             if (k < 0) s->setEditingMask(false);
                             return;
                         }
                         const bool empty = !d.hasSelection();
                         if (!s->loadSelection(k < 0 ? Session::SelectionSource::Color : Session::SelectionSource::Channel,
                                               k < 0 ? *c : k, false, img::Mask::Op::Replace))
                             return;
                         // Même une couche noire laisse une étape avant l'avertissement (#18436).
                         if (empty && !d.hasSelection()) s->commit(tr("Récupérer la sélection"));
                         warnIfOutlineHidden(this, d.selection(), true);
                     }});
    addColorHandlers(h);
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
                sources.push_back({c->session()->title(), c->session()->title(), QString(), [copy](img::Document& d) {
                                       d = copy;
                                       return true;
                                   }});
            }
    } else {
        const QStringList files = st.source == 1 ? (st.folder.isEmpty() ? QStringList() : processorFolderFiles(st.folder, st.subfolders)) : st.files;
        for (const QString& path : files) {
            const QFileInfo f(path);
            sources.push_back({f.fileName(), f.completeBaseName(), f.absolutePath(), [this, path](img::Document& d) { return readDocument(path, d); }});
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
            c->keepInEdges(); // PhotoCraft
        }
        if (rotation) c->setViewAngle(src->viewAngle());
    }
}

void MainWindow::fitOnScreen(CanvasWidget* canvas, bool fill)
{
    QWidget* top = area_->floatingFrame(canvas);
    if (!top || !top->isVisible() || !canvas->isVisibleTo(top)) { // ou sous un autre onglet de sa fenêtre
        fill ? canvas->fillScreen() : canvas->fitToWindow();
        return;
    }
    // Fenêtre flottante (PhotoCraft #21055) : Ajuster et Remplir l'écran prennent toute la zone des documents ; Remplir
    // y étend la fenêtre, Ajuster l'enroule autour de l'image au zoom trouvé. Le coin supérieur gauche reste tant que
    // la fenêtre tient, et ne bouge que de ce qu'il faut sinon.
    const QPoint corner = top->pos();
    const QSize area = area_->size();
    top->setGeometry(QRect(QPoint(0, 0), area));
    if (QLayout* l = top->layout()) l->activate();
    fill ? canvas->fillScreen() : canvas->fitToWindow();
    QSize size = area;
    if (!fill) {
        const QSize want = canvas->displayedDocumentSize();
        size = (top->size() + (want - canvas->size())).boundedTo(area).expandedTo(top->minimumSizeHint()).expandedTo(QSize(200, 150)).boundedTo(area);
    }
    const QPoint at(std::max(0, std::min(corner.x(), area.width() - size.width())), std::max(0, std::min(corner.y(), area.height() - size.height())));
    top->setGeometry(QRect(at, size));
    if (QLayout* l = top->layout()) l->activate();
    if (!fill) {
        const img::Document& d = canvas->session()->doc();
        canvas->centerOn(QPointF(d.width() / 2.0, d.height() / 2.0));
    }
}

void MainWindow::fitWindowToZoom(CanvasWidget* canvas)
{
    QWidget* top = area_->floatingFrame(canvas);
    if (!top || !top->isVisible() || !canvas->isVisibleTo(top)) return; // onglet de la fenêtre principale : comme Photoshop, rien ne change
    const QSize want = canvas->displayedDocumentSize();
    QSize size = top->size() + (want - canvas->size());
    size = size.boundedTo(area_->size());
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

namespace {

// Les lettres des outils suivent les raccourcis. La barre ne contient que les groupes et les outils supplémentaires.
const QStringList kWorkspaceMenus{QStringLiteral("menus/hidden"), QStringLiteral("menus/colors"), QStringLiteral("menus/set")};
const QStringList kWorkspaceToolbar{QStringLiteral("toolbar/groups"), QStringLiteral("toolbar/extras"), QStringLiteral("toolbar/extrasKeysOff")};
const QStringList kWorkspaceKeyboard{QStringLiteral("keyboard/set"), QStringLiteral("prefs/useLegacyChannelShortcuts")};

} // namespace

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

void MainWindow::newWorkspace(const QString& name, WorkspaceCapture capture)
{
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
    for (const IconStrip& s : strips_) s.icons->setDragEnabled(!locked);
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
    const QHash<QString, QString> extraKeys{{QStringLiteral("edit.undo"), legacyUndo_ ? QString() : QStringLiteral("Ctrl+Z")},
                                            {QStringLiteral("edit.redo"), legacyUndo_ ? QString() : QStringLiteral("Ctrl+Shift+Z")},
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
                 updateTaskBar();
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
            for (CanvasWidget* c : findChildren<CanvasWidget*>()) c->setShowCounts(on && extrasOn_);
        });
        panels.insert(QStringLiteral("view.show.count"), a);
    }
    {
        auto* a = new QAction(this);
        a->setCheckable(true);
        a->setChecked(true);
        connect(a, &QAction::toggled, this, [this](bool on) {
            showNotes_ = on;
            for (CanvasWidget* c : findChildren<CanvasWidget*>()) c->setShowNotes(on && extrasOn_);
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
        // Extras décoché cache la grille ; affichée ensuite, elle se voit sans les extras (PhotoCraft #18532, #28098)
        connect(panels[QStringLiteral("view.extras")], &QAction::toggled, this, [this](bool on) {
            if (std::exchange(gridOverExtras_, false) && !on) applyExtras();
        });
        toggle("view.rulers", &viewExtras_.rulers);
        toggle("view.show.grid", &viewExtras_.grid);
        connect(panels[QStringLiteral("view.show.grid")], &QAction::toggled, this, [this](bool on) {
            gridOverExtras_ = on && !extrasOn_;
            if (gridOverExtras_) applyExtras();
        });
        // Repères commande ses deux sortes (PhotoCraft) : les deux, aucune, la zone de travail, les deux… ; dans un document
        // dont aucun repère n'est d'un plan de travail, la zone de travail seule
        auto* master = new QAction(this);
        master->setCheckable(true);
        master->setChecked(true);
        panels.insert(QStringLiteral("view.show.guides"), master);
        connect(master, &QAction::triggered, this, [this] {
            const bool canvasOnly = canvasGuidesOnly();
            const bool canvas = canvasGuides_, artboard = artboardGuides_;
            const bool nextCanvas = canvasOnly ? !canvas : !(canvas && artboard), nextArtboard = canvasOnly ? artboard : canvas && !artboard;
            commands_[QStringLiteral("view.show.canvasGuides")]->setChecked(nextCanvas);
            commands_[QStringLiteral("view.show.artboardGuides")]->setChecked(nextArtboard);
            if (nextCanvas || (!canvasOnly && nextArtboard)) commands_[QStringLiteral("view.extras")]->setChecked(true);
            updateActions();
        });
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
        connect(a, &QAction::toggled, this, [this](bool on) { // décoché au départ (PhotoCraft)
            showSlices_ = on;
            for (CanvasWidget* c : findChildren<CanvasWidget*>()) c->setShowSlices(on);
        });
        panels.insert(QStringLiteral("view.show.slices"), a);
    }
    // Fichier › Générer › Fichiers d'image (pour le document actif) : activé, les fichiers sont écrits maintenant si le
    // document a un fichier, puis à chaque enregistrement
    {
        auto* a = new QAction(this);
        a->setCheckable(true);
        connect(a, &QAction::triggered, this, [this](bool on) {
            Session* s = currentSession();
            if (!s) return;
            s->setImageAssets(on);
            if (!on) return;
            if (s->path().isEmpty()) {
                statusBar()->showMessage(tr("Les fichiers d'image seront écrits à l'enregistrement du document."), 8000);
                return;
            }
            QStringList errors;
            const QStringList files = generateImageAssets(s, {}, &errors);
            statusBar()->showMessage(errors.isEmpty() ? tr("%n fichier(s) d'image généré(s).", nullptr, static_cast<int>(files.size()))
                                                      : tr("%n fichier(s) d'image généré(s) ; ", nullptr, static_cast<int>(files.size())) + errors.join(QStringLiteral(" · ")),
                                     10000);
        });
        panels.insert(QStringLiteral("file.generate.imageAssets"), a);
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
                chooseScreenMode(mode);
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
        connect(a, &QAction::triggered, this, [this, panel] { togglePanel(panel); });
        panels.insert(QStringLiteral("window.panel.") + panel, a);
    }

    QSettings settings;
    settings.beginGroup(QStringLiteral("shortcuts"));
    QHash<QString, QVariant> saved;
    for (const QString& id : settings.childKeys()) saved.insert(id, settings.value(id));
    settings.endGroup();
    QSet<QString> assigned;
    for (const auto& shortcut : std::as_const(saved)) assigned.insert(shortcut.toString());
    settings.beginGroup(QStringLiteral("alternateShortcuts"));
    for (const auto& id : settings.childKeys())
        for (const auto& key : settings.value(id).toStringList()) assigned.insert(key);
    settings.endGroup();
    setObjectPreviewKeys(QStringList{saved.value(kPreviewMode, kPreviewKey).toString()} +
                         settings.value(QStringLiteral("alternateShortcuts/") + kPreviewMode).toStringList());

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

    for (const MenuEntry& e : menusForRun(legacyUndo_)) {
        QMenu* menu = e.hidden() ? nullptr : menuFor(e.path());
        if (qstrcmp(e.label(), "---") == 0) {
            menu->addSeparator();
            continue;
        }
        const QString id = QLatin1String(e.id), label = QString::fromUtf8(e.label());
        if (id == QLatin1String("type.openType.standardLigatures")) openTypeMenu_ = menu;
        if (id == QLatin1String("edit.transform.scale")) transformMenu_ = menu, transformMenuTitle_ = menu->title();
        if (id == QLatin1String("type.openType.numerals.default")) numeralsMenu_ = menu;
        if (id == QLatin1String("type.openType.stylisticSets.set1")) stylisticSetsMenu_ = menu;
        // Une commande présente dans deux menus (Raccourcis clavier…) est la même action
        if (QAction* twice = commands_.value(id)) {
            if (!menu) continue;
            if (labels_.value(id) == label) menu->addAction(twice);
            else connect(menu->addAction(label), &QAction::triggered, twice, &QAction::trigger); // autre libellé, sans raccourci (PhotoCraft)
            continue;
        }
        const QString defaults = extraKeys.value(id, QLatin1String(e.shortcut));
        QString keys = saved.value(id, defaults).toString();
        // Une combinaison déjà affectée par l'utilisateur garde sa commande après le changement de mode.
        if (!saved.contains(id) && assigned.contains(defaults) &&
            (id == "edit.undo" || id == "edit.redo" || id == "edit.toggleLastState" || id == "history.stepForward" || id == "history.stepBackward"))
            keys.clear();
        defaultKeys_.insert(id, defaults);
        labels_.insert(id, label);
        const QString path = QStringLiteral("alternateShortcuts/") + id;
        QStringList alternates = settings.value(path, defaultAlternateKeys(id)).toStringList();
        if (!settings.contains(path)) {
            // Les raccourcis personnalisés avant l'arrivée des touches secondaires ont priorité.
            for (auto it = saved.cbegin(); it != saved.cend(); ++it)
                if (it.key() != id) alternates.removeAll(it.value().toString());
            if (saved.contains(id) && keys.isEmpty()) alternates.clear();
        }
        if (QAction* panel = panels.value(id)) {
            panel->setText(label);
            if (menu) menu->addAction(panel);
            else addAction(panel); // sans ligne de menu
            commands_.insert(id, panel);
            done_.insert(id);
            setCommandKeys(id, keys, alternates);
            continue;
        }
        QAction* a = menu ? menu->addAction(label) : new QAction(label, this);
        if (!menu) addAction(a); // sans ligne de menu : le raccourci reste actif dans la fenêtre
        commands_.insert(id, a);
        const auto h = known.constFind(id);
        if (h == known.constEnd()) {
            a->setEnabled(false); // commande de Photoshop pas encore faite
            setCommandKeys(id, keys, alternates);
            continue;
        }
        done_.insert(id);
        commandRuns_.insert(id, h->run);
        setCommandKeys(id, keys, alternates);
        const bool filterCommand = id.startsWith(QLatin1String("filter.")) && id != QLatin1String("filter.lastFilter") &&
                                   id != QLatin1String("filter.convertForSmartFilters");
        const bool mixer = id.startsWith(QLatin1String("brush.mixer.")); // réglage d'outil : rien à valider avant
        const bool keepsTransform = mixer || id == QLatin1String("window.home") || id.startsWith(QLatin1String("view.")) || id == QLatin1String("edit.freeTransform") ||
                                    id == QLatin1String("edit.transform.scale") || id == QLatin1String("edit.transform.rotate") ||
                                    id == QLatin1String("edit.transform.skew") || id == QLatin1String("edit.transform.distort") ||
                                    id == QLatin1String("edit.transform.perspective") || id.startsWith(QLatin1String("edit.transform.splitWarp")) ||
                                    id == QLatin1String("edit.transform.warp") || id == QLatin1String("edit.transform.removeWarpSplit") ||
                                    // Rotations et symétries : elles changent la boîte ouverte (PhotoCraft)
                                    id == QLatin1String("edit.transform.rotate180") || id == QLatin1String("edit.transform.rotate90Cw") ||
                                    id == QLatin1String("edit.transform.rotate90Ccw") || id.startsWith(QLatin1String("edit.transform.flip"));
        const bool id_keeps_text = mixer || id.startsWith(QLatin1String("view.")) || id.startsWith(QLatin1String("type.antiAlias.")) || id.startsWith(QLatin1String("window.")) ||
                                   id.startsWith(QLatin1String("type.openType.")) ||
                                   id == QLatin1String("edit.findAndReplaceText") || id == QLatin1String("edit.checkSpelling") ||
                                   id == QLatin1String("type.pasteLoremIpsum") || id == QLatin1String("edit.paste") ||
                                   id == QLatin1String("edit.pasteSpecial.pasteWithoutFormatting");
        const bool recordable = actionRecordable(id);
        const bool undo = id == QLatin1String("edit.undo") || id == QLatin1String("history.stepBackward") ||
                          (legacyUndo_ && id == QLatin1String("edit.toggleLastState"));
        const bool redo = id == QLatin1String("edit.redo") || id == QLatin1String("history.stepForward");
        connect(a, &QAction::triggered, this, [this, a, id, recordable, run = h->run, keepsTransform, id_keeps_text, filterCommand, undo, redo] {
            if (diagnostics::enabled()) diagnostics::record("command.begin", currentSession(), &tools_, {{"id", id}});
            const auto finishCommand = qScopeGuard([&] {
                if (diagnostics::enabled()) diagnostics::record("command.end", currentSession(), &tools_, {{"id", id}});
            });
            // La réponse à la question des formes dynamiques vaut pour le document tel qu'il était (#16902)
            if (CanvasWidget::liveShapeQuestionOpen() && !id.startsWith(QLatin1String("view.zoom")) && !id.startsWith(QLatin1String("view.fit"))) {
                statusBar()->showMessage(tr("Répondez d'abord à la question ouverte."), 5000);
                return;
            }
            if (home_ && home_->isVisible() && documentActions_.contains(a)) setHomeVisible(false);
            const QScopedValueRollback running(runningCommand_, id);
            if (undo && currentSession() && currentSession()->history().canUndo()) logHistory(tr("Annuler"));
            if (redo && currentSession() && currentSession()->history().canRedo()) logHistory(tr("Rétablir"));
            // Panneau Actions : la commande est enregistrée (ou seulement relevée par Insérer une commande de menu…)
            // Alt + clic reprend la commande d'origine. Une action enregistre alors ce filtre et ses nouveaux réglages.
            const bool editLast = id == QLatin1String("filter.lastFilter") && QApplication::keyboardModifiers() == Qt::AltModifier && canEditLastFilter();
            const QString commandId = editLast ? lastFilterCommand_ : id;
            const bool announced = recordable && actionsPanel_;
            if (announced && !actionsPanel_->beginCommand(commandId, actionLabel(editLast ? commands_.value(commandId) : a))) return;
            const struct End {
                ActionsPanel* panel;
                ~End()
                {
                    if (panel) panel->endCommand();
                }
            } end{announced ? actionsPanel_ : nullptr};
            CanvasWidget* c = currentCanvas();
            if (c && c->isEditingText() && !id_keeps_text && !(id == QLatin1String("type.createWorkPath") && c->isTypingMask())) {
                // Comme dans Photoshop, une commande valide le texte en cours ; Annuler et Rétablir en reprennent les pas
                if (undo || redo) {
                    if (undo) c->textUndo();
                    else c->textRedo();
                    return;
                }
                // Valider un calque vide peut le supprimer. La conversion ne doit jamais atteindre le calque du dessous.
                const bool convert = id == QLatin1String("type.togglePointParagraph") || id == QLatin1String("type.convertTextShape") ||
                                     id == QLatin1String("type.convertToPointText") || id == QLatin1String("type.convertToParagraphText") ||
                                     id == QLatin1String("type.convertToShape") || id == QLatin1String("type.createWorkPath") ||
                                     id == QLatin1String("type.rasterizeTypeLayer") || id == QLatin1String("type.detachFromPath") ||
                                     id.startsWith(QLatin1String("type.dynamicText."));
                const int layer = convert ? c->textEditContext().second : -1;
                const uint64_t uid = layer >= 0 ? c->session()->doc().layer(layer).uid : 0;
                c->commitText();
                if (convert && (!c->session()->doc().activeLayer() || c->session()->doc().activeLayer()->uid != uid)) return;
            }
            if (c && undo && c->undoRemove()) return; // traits de l'outil Retirer en attente : le dernier est repris
            // Boîte de Transformer en cas de dépôt : une commande l'abandonne avec tout le déplacement, et Annuler
            // ne fait que cela (PhotoCraft cancel_stale)
            if (c && c->contentMoveBoxUp() && !id.startsWith(QLatin1String("view.")) && !id.startsWith(QLatin1String("window."))) {
                c->cancelContentMoveBox();
                if (undo) return;
            }
            // Recadrage en attente : Annuler et Rétablir reprennent les pas du cadre (PhotoCraft)
            if (c && (undo || redo) && (c->stepCrop(undo ? -1 : 1) || c->stepWarp(undo ? -1 : 1))) return;
            if (c && c->isPuppetWarping() && (undo || redo)) {
                // Déformation de la marionnette : Annuler et Rétablir reprennent les épingles (Photoshop)
                if (undo) c->puppetUndo();
                else c->puppetRedo();
                return;
            }
            if (c && c->isPerspectiveWarping() && (undo || redo)) {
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
                if (!c->commitTransform()) return;
            }
            if (refusesEmptyLayer(id) || (filterTakesText(id) && !prepareTextFilter(id))) return;
            QElapsedTimer timer;
            timer.start();
            if (editLast && lastFilter_->displacement) {
                // L’indice du document dans la liste peut maintenant désigner une autre image.
                const QScopedValueRollback restore(initialDisplacement_, lastFilter_->displacement);
                runFilterCommand(commandId, commandRuns_.value(commandId));
            } else if (editLast) runFilterCommand(commandId, commandRuns_.value(commandId), lastFilterValues_);
            else if (filterCommand) runFilterCommand(id, run); // sur un objet dynamique : un filtre dynamique
            else if (Session* s = idleSession(); s && id.startsWith(QLatin1String("image.adjustments.")) && s->smartFilterTarget() && smartFilterAllowed(id))
                runSmartFilter(id, -1, {}); // un réglage aussi (PhotoCraft)
            else run();
            lastDuration_ = timer.nsecsElapsed() / 1e9; // pour « Durée » de la barre d'état
            if (statusInfo_ == StatusInfo::Timing) updateStatus();
            if (infoRow(StatusInfo::Timing)) updateInfoStatus();
        });
        if (h->needsDocument) documentActions_ << a;
    }

    // Lignes des menus de panneau : une action partagée, qui peut avoir une touche (PhotoCraft)
    for (const PanelCommand& row : panelCommands()) {
        const QString id = QLatin1String(row.id);
        if (commands_.contains(id)) continue; // la ligne reprend une commande des menus
        auto* a = new QAction(row.label(), this);
        addAction(a);
        connect(a, &QAction::triggered, this, [this, &row] { runPanelCommand(row); });
        commands_.insert(id, a);
        labels_.insert(id, row.label());
        defaultKeys_.insert(id, {});
        done_.insert(id);
        setCommandKeys(id, saved.value(id).toString(), settings.value(QStringLiteral("alternateShortcuts/") + id).toStringList());
    }

    applyMenuCustomization();
    updateZoomVariants();
    // Panneau Actions : une étape relance sa commande de menu
    actionsPanel_->commandLabel = [this](const QString& id) { return labels_.value(id); };
    actionsPanel_->chosenPath = [this]() -> const img::Path* {
        Session* s = currentSession();
        return s ? s->pathAt(s->activePath()) : nullptr;
    };
    actionsPanel_->stepValues = [this](const img::ActionStep& step) { return actionValues(step); };
    actionsPanel_->runCommand = [this](const QString& id) {
        updateActions();
        QAction* a = commands_.value(id);
        const bool refused = mixerSwitchRefused(id); // la raison va dans la barre d'état
        if (!a || !a->isEnabled() || !done_.contains(id)) return false;
        a->trigger();
        if (refused) return false;
        return true;
    };
    actionsPanel_->runRecorded = [this](const img::ActionStep& step) { return playPhotoshopStep(step); };
    {
        auto* group = new QActionGroup(this);
        for (const char* id : kFontPreviewIds) {
            QAction* a = commands_[QLatin1String(id)];
            a->setCheckable(true);
            group->addAction(a);
        }
        setFontPreviewSize(QSettings().value(QStringLiteral("type/fontPreview"), 1).toInt());
    }
    {
        // Texte › Options de langue : Fonctionnalités par défaut, d'Asie orientale ou du Moyen-Orient, et le compositeur
        auto* group = new QActionGroup(this);
        const char* ids[] = {"type.languageOptions.defaultFeatures", "type.languageOptions.eastAsianFeatures", "type.languageOptions.middleEasternFeatures"};
        for (const char* id : ids) {
            QAction* a = commands_[QLatin1String(id)];
            a->setCheckable(true);
            group->addAction(a);
        }
        commands_[QLatin1String(ids[std::clamp(QSettings().value(QStringLiteral("type/languageFeatures"), 0).toInt(), 0, 2)])]->setChecked(true);
        QAction* composer = commands_[QStringLiteral("type.languageOptions.middleEasternAndSouthAsianComposer")];
        composer->setCheckable(true);
        composer->setChecked(QSettings().value(QStringLiteral("type/middleEasternComposer"), false).toBool());
    }

    bindMeasurementPresets(commands_.value(QStringLiteral("image.analysis.setMeasurementScale.custom")),
                           commands_.value(QStringLiteral("image.analysis.selectDataPoints")),
                           [this](const img::MeasurementScale& scale) {
                               if (auto* session = idleSession()) {
                                   if (scaleDialog_) scaleDialog_->reject();
                                   session->setMeasurementScale(scale, tr("Échelle de mesure personnalisée"));
                                   updateStatus();
                               }
                           },
                           [this](const MeasurementPoints& points) {
                               measureLog_.dataPoints = points;
                               saveMeasurementPoints(points);
                           });

    // Filtre : les modules externes en bas du menu
    if (QAction* last = commands_.value(QStringLiteral("filter.lastFilter")))
        for (QObject* o : last->associatedObjects())
            if (auto* m = qobject_cast<QMenu*>(o)) filterMenu_ = m;
    if (filterMenu_) {
        connect(filterMenu_, &QMenu::aboutToShow, this, &MainWindow::fillPluginMenu);
        auto* last = commands_.value(QStringLiteral("filter.lastFilter"));
        auto* keys = new LastFilterMenu(filterMenu_, last);
        connect(filterMenu_, &QMenu::aboutToShow, this, [this, keys, last] {
            if (!lastFilter_) return;
            const bool editable = canEditLastFilter();
            keys->prepare(lastFilter_->name, editable);
            last->setStatusTip(editable ? tr("Alt + clic pour modifier les réglages du dernier filtre.") : QString());
        });
    }

    // Fichier › Ouvrir les fichiers récents : rempli à l'ouverture du sous-menu
    if (QAction* clear = commands_.value(QStringLiteral("file.openRecent.clear")))
        for (QObject* o : clear->associatedObjects())
            if (auto* m = qobject_cast<QMenu*>(o)) recentMenu_ = m;
    fillPixelAspectMenu();
    if (recentMenu_) {
        connect(recentMenu_, &QMenu::aboutToShow, this, &MainWindow::fillRecentMenu);
        fillRecentMenu();
    }

    QMenu* help = menuBar_->addMenu(tr("Aide"));
    help->addAction(tr("À propos d'Imagine…"), this, [this] {
        AboutDialog box(this);
        box.exec();
    });
    help->addAction(tr("Rapports de plantage…"), this, [this] { diagnostics::showReports(this); })
        ->setObjectName(QStringLiteral("diagnosticReportsAction"));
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
    // Au plus une vérification par heure : quelques secondes après l'ouverture, puis toutes les heures tant qu'Imagine
    // reste ouvert (la case « automatique » décochée entre-temps l'arrête)
    const auto due = [] {
        const QDateTime last = QSettings().value(QStringLiteral("update/lastCheck")).toDateTime();
        return QSettings().value(QStringLiteral("update/auto"), true).toBool() &&
               (!last.isValid() || last.secsTo(QDateTime::currentDateTimeUtc()) >= 3600);
    };
    if (due()) QTimer::singleShot(5000, this, [this] { checkForUpdates(false); });
    auto* hourly = new QTimer(this);
    hourly->setInterval(3600 * 1000);
    connect(hourly, &QTimer::timeout, this, [this, due] {
        if (due() && !QApplication::activeModalWidget()) checkForUpdates(false);
    });
    hourly->start();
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
    for (const IconStrip& s : strips_)
        if (s.icons->contains(name)) return s.icons->content(name); // réduit en icône, ou sorti de sa colonne
    const ads::CDockWidget* d = docks_.value(name);
    return d ? d->widget() : nullptr;
}

// Créer une forme personnalisée : un tracé choisi dans le panneau, avec tous les outils ; sinon, celui du calque actif,
// que les outils de sélection, de peinture et de navigation laissent de côté
const img::Path* MainWindow::customShapePath(Session* s) const
{
    if (!s) return nullptr;
    const img::Path* p = s->activePath() >= 0 ? s->pathAt(s->activePath()) : nullptr;
    if (p && !p->empty()) return p;
    switch (tools_.tool) {
    case Tool::RectMarquee: case Tool::EllipseMarquee: case Tool::Lasso: case Tool::Brush: case Tool::Eraser:
    case Tool::Crop: case Tool::Eyedropper: case Tool::Hand: case Tool::Zoom: return nullptr;
    default: break;
    }
    p = s->hasLayerPath() ? s->pathAt(Session::kLayerPath) : nullptr;
    return p && !p->empty() ? p : nullptr;
}

void MainWindow::updateDefineShape()
{
    if (QAction* a = commands_.value(QStringLiteral("edit.defineCustomShape"))) a->setEnabled(customShapePath(currentSession()) != nullptr);
}

// Un clic dans la barre d'outils : le quadrilatère du Recadrage de perspective en cours est recadré, abandonné ou gardé
void MainWindow::toolClicked(Tool tool)
{
    if (tool != Tool::PerspectiveCrop && !settlePerspectiveCrop(tr("Recadrer l'image ?"))) {
        toolBox_->setCurrent(tools_.tool);
        return;
    }
    setTool(tool);
}

// false : le quadrilatère reste, avec l'outil
bool MainWindow::settlePerspectiveCrop(const QString& question)
{
    CanvasWidget* c = currentCanvas();
    if (!c || tools_.tool != Tool::PerspectiveCrop || !c->perspectiveQuad()) return true;
    QMessageBox box(QMessageBox::Question, tr("Imagine"), question, QMessageBox::NoButton, this);
    box.setObjectName(QStringLiteral("perspectiveCropBox"));
    // Recadrer, Annuler, Ne pas recadrer : l'ordre de la référence, sur toutes les plateformes (PhotoCraft #14965,
    // #21052). La disposition Windows range Accepter, Rejeter puis Appliquer, quel que soit le style du bureau.
    box.setStyleSheet(QStringLiteral("QDialogButtonBox { button-layout: %1; }").arg(int(QDialogButtonBox::WinLayout)));
    auto* crop = box.addButton(tr("Recadrer"), QMessageBox::AcceptRole);
    box.addButton(QMessageBox::Cancel);
    auto* drop = box.addButton(tr("Ne pas recadrer"), QMessageBox::ApplyRole);
    box.setDefaultButton(crop);
    box.setEscapeButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() == crop) {
        c->commitCrop();
        return !c->perspectiveQuad(); // refusé (côtés croisés) : il est encore là
    }
    if (box.clickedButton() != drop) return false;
    c->cancelCrop();
    return true;
}

void MainWindow::setTool(Tool tool)
{
    if (!toolInfo(tool).done) return;
    heldTool_.reset(); // une sélection explicite remplace le choix temporaire
    setHomeVisible(false);
    if (!settleTransforms()) return; // changer d'outil valide la transformation en cours, comme dans Photoshop
    if (tool != Tool::ObjectSelection) {
        objectPreviewHeld_.clear();
        tools_.object.showAll = false;
    }
    if (tool != Tool::AdjustmentBrush) tools_.adjustmentBrush.chooseObject = false; // « Choisir un objet » finit avec l'outil (PhotoCraft #20043)
    const bool leavingCrop = tools_.tool == Tool::Crop && tool != Tool::Crop;
    if (CanvasWidget* c = currentCanvas(); c && leavingCrop && c->cropPending()) c->commitCrop(); // et le cadre de recadrage
    if (tool != tools_.tool) // changer d'outil pose les pixels qui flottent
        for (int i = 0; i < tabs_->count(); ++i)
            if (CanvasWidget* c = canvasAt(i)) c->session()->dropFloating();
    const bool pathToolChanged = (tools_.tool == Tool::PathSelection) != (tool == Tool::PathSelection);
    tools_.tool = tool;
    if (!toolKeyDown_) dropOtherToolPreset();
    if (diagnostics::enabled()) diagnostics::record("tool.selected", currentSession(), &tools_);
    toolBox_->setCurrent(tool);
    if (toolPresetsPanel_ && toolPresetsPanel_->currentOnly()->isChecked()) toolPresetsPanel_->refresh();
    if (statusInfo_ == StatusInfo::CurrentTool) updateStatus();
    if (infoRow(StatusInfo::CurrentTool)) updateInfoStatus();
    if (CanvasWidget* c = currentCanvas()) c->toolChanged();
    if (pathToolChanged) updateProperties();
    updateDefineShape();
    rulerChanged();
    if (leavingCrop) updateInfoSize();
    syncTextOptions();
    syncShapeOptions();
    optionsBar_->refresh();
    updateTaskBar();
    if (brushSettingsPanel_) brushSettingsPanel_->refresh();
    if (brushesPanel_) brushesPanel_->refresh();
    commands_[QStringLiteral("image.analysis.recordMeasurements")]->setEnabled(canRecordMeasurements());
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
    const img::Rect frame = s->doc().styleFrame(i);
    start.frameX = static_cast<float>(frame.x), start.frameY = static_cast<float>(frame.y);
    start.mode = s->doc().color.format.mode;
    const img::Layer original = l;
    bool previewed = false;
    const auto apply = [s, i, &original, &previewed](const LayerStyleDialog::State& st) {
        previewed = true;
        s->setStyleState(i, st.style, st.blend, st.opacity, st.fill, st.light, st.advanced, &original);
    };
    LayerStyleDialog dlg(this, start, page, apply, l.group);
    // Incrustation de motif, avec l'outil Main : un glisser sur l'image déplace le motif
    const auto hand = [this] { return tools_.tool == Tool::Hand; };
    const QString hint = tr("Cliquez et faites glisser pour repositionner le motif.");
    dlg.attachPatternDrag(hand, [this, hand, hint](bool pattern) {
        if (pattern && hand()) statusBar()->showMessage(hint);
        else if (statusBar()->currentMessage() == hint) statusBar()->clearMessage();
    });
    const auto clearHint = qScopeGuard([this, hint] { if (statusBar()->currentMessage() == hint) statusBar()->clearMessage(); });
    if (page) dlg.showEffect(*page, true);
    const bool accepted = dlg.exec() == QDialog::Accepted;
    const auto& end = dlg.state();
    if (accepted && (end.blend != start.blend || end.opacity != start.opacity || end.fill != start.fill ||
                     end.light.angle != start.light.angle || end.light.altitude != start.light.altitude ||
                     end.advanced != start.advanced || img::encodeStyle(end.style) != img::encodeStyle(start.style))) {
        apply(end);
        s->commit(tr("Style de calque"));
        // Dans une action : ce que devient le calque, pas les champs de la boîte. Les options de fusion avancées n'ont pas
        // d'étape : la commande garde alors les siens.
        if (end.advanced == start.advanced) {
            auto ops = recorder::look(original, s->doc().layer(i));
            const bool lit = end.light.angle != start.light.angle || end.light.altitude != start.light.altitude;
            const auto style = std::ranges::find(ops, img::atn::Op::Kind::Style, &img::atn::Op::kind);
            if (style != ops.end()) *style = img::atn::styleOp(end.style, lit ? std::optional(end.light) : std::nullopt);
            else if (lit) ops.push_back(img::atn::styleOp(end.style, end.light));
            recorder::instead(ops);
        }
    } else if (previewed) {
        apply(start);
    }
    updateActions(); // Qt a basculé la coche de l'effet choisi dans le menu
}

// Le document a des repères, dont aucun n'est d'un plan de travail
bool MainWindow::canvasGuidesOnly() const
{
    const Session* s = currentSession();
    return s && !s->doc().guides.empty() && std::ranges::none_of(s->doc().guides, [s](const img::Guide& g) { return img::isArtboardGuide(s->doc(), g); });
}

// Les cases du sous-menu Affichage › Afficher, sans le cadre des carreaux de l'Aperçu du motif (propre au document)
QList<QAction*> MainWindow::showItems() const
{
    QList<QAction*> out;
    for (const MenuEntry& m : kMenus)
        if (QLatin1String(m.pathEn).endsWith(QLatin1String("View/Show")) && QLatin1String(m.id) != QLatin1String("view.show.patternPreviewTileBounds"))
            if (QAction* a = commands_.value(QLatin1String(m.id)); a && a->isCheckable() && !out.contains(a)) out.push_back(a);
    return out;
}

// Tout est grisé quand tout ce qu'il affiche l'est déjà, Aucun quand tout est déjà masqué (PhotoCraft #25186, #18527)
void MainWindow::updateShowAllNone()
{
    QAction* all = commands_.value(QStringLiteral("view.show.all"));
    QAction* none = commands_.value(QStringLiteral("view.show.none"));
    QAction* extras = commands_.value(QStringLiteral("view.extras"));
    if (!all || !none || !extras) return;
    // Chaque case recalcule l'état, quel que soit le chemin qui la change.
    connect(extras, &QAction::toggled, this, &MainWindow::updateShowAllNone, Qt::UniqueConnection);
    const QAction* slices = commands_.value(QStringLiteral("view.show.slices"));
    bool allOn = extras->isChecked(), allOff = true;
    for (QAction* a : showItems()) {
        connect(a, &QAction::toggled, this, &MainWindow::updateShowAllNone, Qt::UniqueConnection);
        allOn = allOn && a->isChecked() == (a != slices);
        allOff = allOff && !a->isChecked();
    }
    // Le cadre des carreaux compte pour Tout pendant l'Aperçu du motif
    if (const Session* s = currentSession(); patternPreview_ && s && s->property("tileBoundsHidden").toBool()) allOn = false;
    const bool doc = !documentActions_.contains(all) || currentSession();
    all->setEnabled(doc && !allOn);
    none->setEnabled(doc && !allOff);
}

// Extras (Ctrl+H) cache les repères, la grille, les tranches, les annotations, le comptage et le tracé cible
ViewExtras MainWindow::shownExtras() const
{
    ViewExtras e = viewExtras_;
    e.prefs = prefs_;
    e.guides = (canvasGuides_ || artboardGuides_) && extrasOn_;
    e.canvasGuides = canvasGuides_;
    e.artboardGuides = artboardGuides_;
    e.grid = viewExtras_.grid && (extrasOn_ || gridOverExtras_);
    e.pixelGrid = viewExtras_.pixelGrid && extrasOn_;
    e.selectionEdges = viewExtras_.selectionEdges && extrasOn_;
    e.layerEdges = viewExtras_.layerEdges && extrasOn_;
    e.artboardNames = viewExtras_.artboardNames && extrasOn_;
    return e;
}

void MainWindow::applyExtras()
{
    updateShowAllNone();
    if (propertiesPanel_) {
        propertiesPanel_->setRulerUnit(prefs_.rulerUnit);
        propertiesPanel_->interpolation = prefs_.interpolation() == img::Resample::PreserveDetails ? img::Resample::Bicubic : prefs_.interpolation();
    }
    ViewExtras e = shownExtras();
    for (CanvasWidget* c : findChildren<CanvasWidget*>()) {
        // Limites des carreaux : un choix par document (PhotoCraft), retenu par sa session
        e.tileBounds = extrasOn_ && !c->session()->property("tileBoundsHidden").toBool();
        c->setExtras(e);
        c->setShowSlices(showSlices_ && extrasOn_);
        c->setShowNotes(showNotes_ && extrasOn_);
        c->setShowCounts(showCounts_ && extrasOn_);
        c->setShowTargetPath(showTargetPath_ && extrasOn_);
    }
    rulerChanged(); // ses longueurs suivent l'unité des règles
    updateInfo();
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
    tools_.text.antialias = aa;
    applyTextOptions();
}

void MainWindow::previewTextFamily(const QString& family)
{
    // Une liste qui se ferme ne doit pas annuler l'aperçu d'une autre.
    if (family.isEmpty() && familyOwner_ != sender()) return;
    familyOwner_ = family.isEmpty() ? nullptr : sender();
    familyCanvas_ = currentCanvas();
    if (familyCanvas_) familyCanvas_->previewTextFamily(family);
}

void MainWindow::applyTextOptions(const QString& label)
{
    if (CanvasWidget* c = currentCanvas(); c && !c->isStroking()) c->applyTextOptions(label);
    syncTextOptions();
}

std::vector<int> MainWindow::textCommandLayers() const
{
    const Session* s = currentSession();
    if (!s) return {};
    if (!textCommandLayer_) return s->selectedTextLayers();
    for (int i = 0; i < s->doc().layerCount(); ++i)
        if (s->doc().layer(i).uid == textCommandLayer_ && s->doc().layer(i).text) return {i};
    return {};
}

bool MainWindow::textsLocked(const std::vector<int>& layers, bool ownOnly) const
{
    const Session* s = currentSession();
    return s && std::ranges::any_of(layers, [&](int i) {
        const img::Layer& l = s->doc().layer(i);
        return ((ownOnly ? l.locks : l.allLocks()) & img::LockAll) != 0;
    });
}

std::vector<int> MainWindow::textsToConvert(TextConversion conversion, bool* paragraph) const
{
    std::vector<int> layers = textCommandLayers();
    if (layers.empty()) return layers;
    const img::Document& d = currentSession()->doc();
    std::erase_if(layers, [&](int i) { return d.layer(i).text->shape.has_value(); }); // un texte sur un tracé reste
    if (layers.empty()) return layers;
    const int first = std::ranges::count(layers, d.activeOrNone()) ? d.activeOrNone() : layers.front();
    const bool toParagraph = conversion == TextConversion::Toggle ? !d.layer(first).text->box : conversion == TextConversion::Paragraph;
    if (paragraph) *paragraph = toParagraph;
    std::erase_if(layers, [&](int i) { return d.layer(i).text->box == toParagraph; });
    return layers;
}

void MainWindow::runTextCommand(const QString& id, uint64_t layer)
{
    if (!layer) return;
    textCommandLayer_ = layer;
    const auto done = qScopeGuard([this] {
        textCommandLayer_ = 0;
        updateActions();
    });
    updateActions(); // la commande est jugée sur ce calque
    commands_[id]->trigger();
}

void MainWindow::convertText(TextConversion conversion)
{
    Session* s = idleSession();
    if (!s) return;
    bool paragraph = false;
    const std::vector<int> layers = textsToConvert(conversion, &paragraph);
    if (layers.empty()) return;
    if (textsLocked(layers)) {
        statusBar()->showMessage(tr("Impossible de modifier le texte : le calque est verrouillé."), 5000);
        return;
    }
    if (paragraph) {
        s->changeTexts(layers, toParagraphText, tr("Convertir en texte de paragraphe"));
        return;
    }
    // Le texte qui sort d'un des cadres sera supprimé : la même question pour le menu et pour le raccourci.
    const QString skipKey = QStringLiteral("dialogs/pointTextOverflowSkip");
    bool remember = false;
    if (!QSettings().value(skipKey).toBool() && std::ranges::any_of(layers, [s](int i) { return hidesText(*s->doc().layer(i).text); })) {
        const auto texts = [&] {
            std::vector<std::pair<uint64_t, std::shared_ptr<const img::TextContent>>> v;
            for (const int i : layers)
                if (i < s->doc().layerCount()) v.emplace_back(s->doc().layer(i).uid, s->doc().layer(i).text);
            return v;
        };
        const auto before = texts();
        QMessageBox box(QMessageBox::Warning, tr("Convertir en texte de point"),
                        tr("Une partie du texte ne tient pas dans son cadre et sera supprimée si vous convertissez en texte de point. Continuer ?"),
                        QMessageBox::Ok | QMessageBox::Cancel, this);
        box.setObjectName(QStringLiteral("pointTextOverflowBox"));
        auto* skip = new QCheckBox(tr("Ne plus afficher"));
        box.setCheckBox(skip);
        if (box.exec() != QMessageBox::Ok || idleSession() != s) return;
        if (texts() != before || textsToConvert(conversion) != layers) return;
        remember = skip->isChecked();
    }
    if (s->changeTexts(layers, toPointText, tr("Convertir en texte de point")) && remember) QSettings().setValue(skipKey, true);
}

int MainWindow::dynamicTextLayer() const
{
    const std::vector<int> layers = textCommandLayers();
    return layers.size() == 1 && layers.front() == currentSession()->doc().activeOrNone() && !textsLocked(layers) ? layers.front() : -1;
}

// Pendant la saisie, le changement est un pas du texte en cours : Annuler le reprend avec la frappe (PhotoCraft)
void MainWindow::changeDynamicText(const std::function<img::TextContent(const img::TextContent&)>& f, const QString& label)
{
    CanvasWidget* c = currentCanvas();
    if (c && c->isEditingText()) {
        if (!c->isTypingMask()) c->editText([&f](img::TextContent& t, size_t, size_t) { t = f(t); });
    } else if (const int i = dynamicTextLayer(); i >= 0) {
        if (Session* s = idleSession()) s->changeTexts({i}, f, label);
    }
    syncTextOptions();
    updateActions(); // la coche suit le calque, pas le clic
}

void MainWindow::switchDynamicText(bool on)
{
    if (on) changeDynamicText(toDynamicBlock, tr("Convertir en texte dynamique (Bloc)"));
    else changeDynamicText([](img::TextContent t) { t.dynamic.reset(); return t; }, tr("Désactiver le texte dynamique"));
}

void MainWindow::setDynamicSpacing(bool words, double value)
{
    changeDynamicText([&](const img::TextContent& t) {
        if (!t.dynamic || t.dynamic->layout != img::DynamicText::Layout::Block) return t;
        img::DynamicText next = *t.dynamic;
        (words ? next.wordSpacing : next.lineSpacing) = value;
        return next == *t.dynamic ? t : withDynamicSpacing(t, next);
    }, words ? tr("Espacement des mots du texte dynamique") : tr("Interligne du texte dynamique"));
}

// Le texte en cours de saisie, sinon le calque de texte actif ; un masque de texte reste tel qu'il est saisi
void MainWindow::syncDynamicText()
{
    const CanvasWidget* c = currentCanvas();
    const bool editing = c && c->isEditingText();
    const int i = !editing && idleSession() ? dynamicTextLayer() : -1;
    const img::TextContent* t = editing ? (c->isTypingMask() ? nullptr : c->editedContent()) : i >= 0 ? currentSession()->doc().layer(i).text.get() : nullptr;
    const img::Layer* active = c ? c->session()->doc().activeLayer() : nullptr;
    const img::TextContent* shown = t ? t : active && !editing ? active->text.get() : nullptr;
    dynamicText_->setChecked(shown && shown->dynamic);
    dynamicText_->setEnabled(t && (t->dynamic || !t->onPath()));
    if (propertiesPanel_) propertiesPanel_->setDynamicText(shown, dynamicText_->isEnabled());
}

void MainWindow::releaseTextFromPath()
{
    if (Session* s = idleSession())
        s->changeActiveText([](img::TextContent t) { img::releaseText(t); return t; }, tr("Libérer le texte du tracé"));
}

void MainWindow::updateOpenTypeActions()
{
    const CanvasWidget* canvas = currentCanvas();
    const auto* layer = canvas ? canvas->session()->doc().activeLayer() : nullptr;
    const auto* ot = canvas && canvas->isEditingText() ? &tools_.text : layer ? layer->text.get() : nullptr;
    // Le menu suit toutes les plages visées. Une plage sans langue ou dont la police manque garde les choix usuels.
    const auto features = ot ? offeredOpenType(openTypeTargets()) : std::nullopt;
    const bool any = ot && (!features || features->bits || features->sets);
    for (const auto& [id, bit] : kOpenTypeToggles) {
        QAction* a = commands_[QLatin1String(id)];
        a->setCheckable(true);
        // Variantes de justification reste grisée et décochée, même si le texte a jalt (#18313).
        a->setEnabled(ot && bit != OT::Jalt && (!features || (features->bits & bit)));
        a->setChecked(ot && bit != OT::Jalt && (ot->openType & bit));
    }
    numeralsMenu_->setEnabled(any);
    for (int i = 0; i < 9; ++i) {
        QAction* a = commands_[QLatin1String(kNumeralIds[i])];
        a->setCheckable(true);
        a->setEnabled(any && (!features || (features->bits & kNumeralBits[i]) == kNumeralBits[i]));
        a->setChecked(ot && (ot->openType & kNumeralMask) == kNumeralBits[i]);
    }
    stylisticSetsMenu_->setEnabled(ot && (!features || features->sets));
    for (int n = 0; n < 20; ++n) {
        QAction* a = commands_[QStringLiteral("type.openType.stylisticSets.set%1").arg(n + 1)];
        a->setCheckable(true);
        a->setEnabled(ot && (!features || (features->sets & (1u << n))));
        a->setChecked(ot && (ot->stylisticSets & (1u << n)));
    }
    // Kana et Italiques romains gardent leur portée propre. Les formes dépendent de la première plage (#18312).
    bool japanese = false;
    for (const auto& [id, bit, tag] : kJapaneseToggles) {
        QAction* a = commands_[QLatin1String(id)];
        const bool offered = ot && japaneseFeatureOffered(tag);
        a->setCheckable(true);
        a->setEnabled(offered);
        a->setChecked(ot && japaneseFeature(bit).value_or(false));
        japanese |= offered;
    }
    for (const auto& [id, bit, tag] : kJapaneseForms) {
        QAction* a = commands_[QLatin1String(id)];
        const bool offered = ot && ot->japanese() && fontHasFeature(*ot, tag);
        a->setCheckable(true);
        a->setEnabled(offered);
        a->setChecked(ot && (ot->openType & OT::JapaneseForms) == bit);
        japanese |= offered;
    }
    QAction* proportional = commands_[QStringLiteral("type.openType.proportionalMetrics")];
    proportional->setCheckable(true);
    proportional->setChecked(true);
    proportional->setEnabled(false);
    openTypeMenu_->setEnabled(any || japanese);
}

void MainWindow::changeTextFeatures(const std::function<void(img::TextContent&)>& change)
{
    change(tools_.text);
    applyTextOptions(tr("Modifier la fonction OpenType"));
}

std::vector<std::tuple<const img::TextContent*, size_t, size_t>> MainWindow::openTypeTargets() const
{
    std::vector<std::tuple<const img::TextContent*, size_t, size_t>> out;
    const CanvasWidget* c = currentCanvas();
    if (!c) return out;
    if (const img::TextContent* t = c->editedContent()) {
        // La sélection ; sans sélection, tout le texte
        auto [a, b] = c->editedRange();
        if (a >= b) a = 0, b = t->text.size();
        out.emplace_back(t, a, b);
        return out;
    }
    // Sans saisie : le calque actif et les calques de texte choisis, tout leur texte
    const img::Document& doc = c->session()->doc();
    const std::vector<int> chosen = doc.selectedLayers();
    for (int i = 0; i < doc.layerCount(); ++i)
        if (const img::TextContent* t = doc.layer(i).text.get(); t && (i == doc.activeOrNone() || std::find(chosen.begin(), chosen.end(), i) != chosen.end()))
            out.emplace_back(t, 0, t->text.size());
    return out;
}

std::optional<bool> MainWindow::japaneseFeature(uint32_t bit) const
{
    for (const auto& [t, a, b] : openTypeTargets()) {
        const std::vector<img::CharRun> runs = t->charRuns();
        for (size_t k = 0; k < runs.size(); ++k) {
            const size_t end = k + 1 < runs.size() ? runs[k + 1].start : t->text.size();
            if (runs[k].start < std::max(b, a + 1) && end > a && runs[k].style.japanese()) return (runs[k].style.openType & bit) != 0;
        }
    }
    return std::nullopt;
}

bool MainWindow::japaneseFeatureOffered(const char* tag) const
{
    for (const auto& [t, a, b] : openTypeTargets()) {
        const std::vector<img::CharRun> runs = t->charRuns();
        for (size_t k = 0; k < runs.size(); ++k) {
            const size_t end = k + 1 < runs.size() ? runs[k + 1].start : t->text.size();
            if (runs[k].start < std::max(b, a + 1) && end > a && runs[k].style.japanese() && fontHasFeature(runs[k].style, tag)) return true;
        }
    }
    return false;
}

QStringList MainWindow::missingFonts(const Session* s)
{
    // Polices des calques de texte que la base ne fournit pas (famille, ou famille et style), dans l'ordre des calques
    QStringList out;
    if (!s) return out;
    for (const img::Layer& l : s->doc().layers()) {
        if (!l.text) continue;
        for (const QString& font : missingTextFonts(*l.text))
            if (!out.contains(font)) out << font;
    }
    return out;
}

std::vector<std::pair<std::string, std::string>> MainWindow::missingFaces(const Session* s)
{
    // Faces (famille et style) des polices manquantes, triées par famille puis par style (PhotoCraft)
    std::vector<std::pair<std::string, std::string>> out;
    if (!s) return out;
    for (const img::Layer& l : s->doc().layers()) {
        if (!l.text) continue;
        for (const img::CharRun& r : l.text->charRuns())
            if (!missingTextFont(r.style).isEmpty()) out.emplace_back(r.style.family, r.style.style);
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

void MainWindow::replaceFonts(const std::function<std::optional<std::string>(const img::CharStyle&)>& pick, const QString& label)
{
    // Les caractères dont pick donne une police, dans tous les calques de texte, en un état d'historique
    Session* s = idleSession();
    if (!s) return;
    bool any = false;
    for (int i = 0; i < s->doc().layerCount(); ++i) {
        const img::Layer& l = s->doc().layer(i);
        if (!l.text) continue;
        img::TextContent t = *l.text;
        t.restyle([&pick](img::CharStyle& c) {
            const std::optional<std::string> to = pick(c);
            if (to) replaceTextFamily(c, *to);
        });
        if (t == *l.text) continue;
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
    std::optional<img::Artboard> first;
    if (CanvasWidget* c = currentCanvas()) {
        const img::Document& d = c->session()->doc();
        const int b = d.hasActive() ? img::artboardOf(d, d.active()) : -1;
        if (b >= 0) board = QSize(d.layer(b).artboard->rect.w, d.layer(b).artboard->rect.h);
        const auto selected = c->session()->selectedArtboards();
        if (!selected.empty()) first = d.layer(selected.front()).artboard;
    }
    if (board == tools_.artboard.board && first == tools_.artboard.firstSelected) return;
    tools_.artboard.board = board;
    tools_.artboard.firstSelected = first;
    if (tools_.tool == Tool::Artboard) optionsBar_->refresh();
}

void MainWindow::syncShapeOptions()
{
    syncArtboardOptions();
    // Comme Photoshop : avec un outil de forme, la barre d'options montre le fond et le contour du calque de forme
    // choisi (les formes suivantes les prennent)
    static constexpr Tool shapeTools[] = {Tool::Rectangle, Tool::EllipseShape, Tool::Triangle, Tool::Polygon, Tool::Star, Tool::Line, Tool::CustomShape};
    const bool pen = tools_.penShape && (tools_.tool == Tool::Pen || tools_.tool == Tool::FreeformPen || tools_.tool == Tool::CurvaturePen);
    const bool selection = tools_.tool == Tool::PathSelection || tools_.tool == Tool::DirectSelection;
    if (!pen && !selection && std::find(std::begin(shapeTools), std::end(shapeTools), tools_.tool) == std::end(shapeTools)) return;
    CanvasWidget* c = currentCanvas();
    const img::Layer* l = c ? c->session()->doc().activeLayer() : nullptr;
    // L et H : la taille du calque de forme choisi
    std::optional<QSizeF> size;
    bool isLine = false;
    if (l && l->shape && l->vmask) {
        const img::LiveShape* live = img::liveShape(*l->vmask);
        if (const auto line = live ? img::lineFrameSize(*live) : std::nullopt) {
            size = QSizeF(line->first, line->second); // trait : longueur, épaisseur
            isLine = true;
        } else if (const auto cb = l->vmask->path.controlBounds()) size = QSizeF((*cb)[2] - (*cb)[0], (*cb)[3] - (*cb)[1]);
    }
    optionsBar_->setShapeSize(size, isLine);
    if (l && l->shape) tools_.shape.alignEdges = l->alignEdges;
    if (selection) {
        optionsBar_->refresh();
        return;
    }
    if (!l || !l->shape || !l->fill) return;
    ToolState::ShapeSettings& s = tools_.shape;
    if (l->fill->kind == img::FillContent::Kind::Solid) s.fill = codedColor(l->fill->color);
    s.strokePaint = l->stroke ? l->stroke->paint : nullptr;
    if (l->stroke) {
        const img::ShapeStroke& st = *l->stroke;
        s.stroke = codedColor(st.color);
        s.strokeWidth = st.width;
        s.strokeAlign = st.align;
        s.strokeCap = st.cap;
        s.strokeJoin = st.join;
        s.strokeDash = strokeDashIndex(st);
        if (s.strokeDash == 3) {
            s.customDashes = st.dashes;
            s.dashOffset = st.dashOffset;
        }
    } else {
        s.stroke = QColor();
    }
    optionsBar_->refresh();
}

void MainWindow::syncTextOptions()
{
    // Barre d'options des outils Texte : les réglages du calque de texte actif, sinon la couleur de premier plan
    CanvasWidget* c = currentCanvas();
    const img::Layer* l = c ? c->session()->doc().activeLayer() : nullptr;
    const TypeFields::Units units{prefs_.typeUnit, c ? c->session()->doc().resolution : 72.};
    const bool unitsChanged = tools_.textUnits != units;
    tools_.textUnits = units;
    const img::TextContent before = tools_.textShown;
    const uint32_t mixed = tools_.textMixed.fields, mixedParagraphs = tools_.paraMixed;
    const std::vector<std::string> mixedAxes = tools_.textMixed.axes;
    if (c) {
        c->showTextOptions();
    } else {
        if (tools_.textIsDefault) tools_.keepTextChange();
        tools_.showTextDefaults(tools_.textDefault.size);
    }
    syncDynamicText();
    // À chaque frappe et à chaque mouvement du point d'insertion : rien à redessiner si rien ne change
    if (!unitsChanged && c && c->isEditingText() && before == tools_.textShown && mixed == tools_.textMixed.fields && mixedParagraphs == tools_.paraMixed && mixedAxes == tools_.textMixed.axes) return;
    if (ToolState::typeTool(tools_.tool)) optionsBar_->refresh();
    if (characterPanel_) characterPanel_->refresh();
    if (paragraphPanel_) paragraphPanel_->refresh();
    if (propertiesPanel_) propertiesPanel_->refreshText(c && c->isEditingText());
    if (characterStylesPanel_ && c && c->isEditingText()) characterStylesPanel_->refresh();
    if (glyphsPanel_ && l && l->text) glyphsPanel_->setFontFamily(QString::fromStdString(l->text->family), QString::fromStdString(l->text->style));
}

void MainWindow::colorsChanged()
{
    // Pendant la saisie, la nouvelle couleur de premier plan va aux caractères sélectionnés (PhotoCraft)
    if (CanvasWidget* c = currentCanvas(); c && c->canFormatText() && c->textSelection().first != c->textSelection().second && tools_.foreground != textForeground_) {
        tools_.setTextColor(tools_.foreground);
        c->applyTextOptions();
    }
    textForeground_ = tools_.foreground;
    syncTextOptions();
    toolBox_->colorWell()->update();
    colorPanel_->refresh();
    optionsBar_->refresh(); // aperçu du dégradé
    if (gradientsPanel_) gradientsPanel_->setColors(tools_.foreground, tools_.background);
}

// « Dernière symétrie utilisée » : celle que « Désactiver la symétrie » a retirée, où elle était (PhotoCraft #17379)
void MainWindow::restoreLastSymmetry()
{
    if (Session* s = idleSession()) s->restoreSymmetry();
}

void MainWindow::symmetryChanged()
{
    const Session* s = currentSession();
    const auto symmetry = s ? s->symmetry() : std::nullopt;
    const int shown = symmetry ? static_cast<int>(symmetry->mode) : -1;
    if (shown == symmetryShown_) return;
    symmetryShown_ = shown;
    optionsBar_->refresh();
}

void MainWindow::transformSymmetry()
{
    CanvasWidget* c = currentCanvas();
    if (!c || c->isStroking() || c->isTransforming() || !c->session()->symmetry()) return;
    if (!c->beginSymmetryTransform()) QMessageBox::information(this, tr("Imagine"), tr("Impossible de transformer la symétrie : le calque de son tracé est verrouillé."));
}

void MainWindow::chooseSymmetry(int mode, int axes, bool place)
{
    CanvasWidget* c = currentCanvas();
    Session* s = idleSession();
    if (!c || !s) return;
    if (c->isTransforming()) c->cancelTransform();
    if (mode < 0) {
        s->disableSymmetry();
        return;
    }
    const auto m = static_cast<img::SymmetryMode>(mode);
    img::Symmetry chosen = img::Symmetry::forDocument(m, s->doc().width(), s->doc().height());
    if (const auto range = img::Symmetry::axesRange(m); range[1] > range[0]) {
        // Le même type choisi à nouveau propose le nombre de segments en vigueur (PhotoCraft)
        if (const auto now = s->symmetry(); now && now->mode == m) chosen.axes = now->axes;
        if (axes < 0) {
            // Nombre de segments, comme la boîte de Photoshop
            bool ok = false;
            axes = QInputDialog::getInt(this, m == img::SymmetryMode::Radial ? tr("Symétrie radiale") : tr("Symétrie mandala"), tr("Nombre de segments :"),
                                        chosen.axes, range[0], range[1], 1, &ok);
            if (!ok) {
                optionsBar_->refresh();
                return;
            }
        }
        chosen.axes = std::clamp(axes, range[0], range[1]);
    }
    if (s->newSymmetryPath(chosen) && place) c->beginSymmetryTransform();
    optionsBar_->refresh(); // la ligne cochée du menu, même si le type n'a pas changé
}

void MainWindow::brushChanged()
{
    if (tools_.tool == Tool::Eyedropper || tools_.tool == Tool::ColorSampler) updateInfo();
    if (CanvasWidget* c = currentCanvas()) c->toolChanged();
    if (brushSettingsPanel_) brushSettingsPanel_->refresh();
    if (brushesPanel_) brushesPanel_->refresh();
    if (toolPresetsPanel_) toolPresetsPanel_->mark();
}

void MainWindow::stepBrushPreset(bool end, bool forward)
{
    if (!tools_.hasBrush()) return;
    const BrushLibrary& lib = BrushLibrary::instance();
    const int at = lib.indexOf(tools_.brushPreset(), tools_.brushPresetRank(tools_.tool));
    // Précédente et suivante partent de la forme choisie et s'arrêtent aux bouts (PhotoCraft #17633)
    if (!end && at < 0) return;
    const int to = end ? (forward ? lib.count() - 1 : 0) : std::clamp(at + (forward ? 1 : -1), 0, lib.count() - 1);
    if (!end && to == at) return;
    tools_.pickBrushPreset(*lib.at(to), lib.rankOf(to));
    if (lib.at(to)->foreground) colorsChanged();
    else optionsBar_->refresh();
    brushChanged();
}

void MainWindow::resizeBrush(bool larger)
{
    // Le pavé de la Gomme ne suit pas la forme : [ ] et Maj + [ ] n'y font rien (PhotoCraft #17695)
    if (tools_.tool == Tool::Eraser && tools_.eraserMode == EraserMode::Block) return;
    if (tools_.tool == Tool::MagneticLasso || tools_.usingMagneticPen()) {
        // [ et ] modifient la largeur de détection du lasso ou de la plume d’un pixel.
        auto& width = tools_.magneticSettings().width;
        width = std::clamp(width + (larger ? 1 : -1), 1, 256);
        optionsBar_->refresh();
        return;
    }
    if (CanvasWidget* c = currentCanvas(); c && c->stepHoverLayer(larger)) return;
    if (!tools_.painting() && tools_.tool != Tool::SelectionBrush && tools_.tool != Tool::QuickSelection) return;
    img::BrushSettings& b = tools_.activeBrush();
    b.resizeWithDual(img::brushSizeStep(b.size, larger));
    optionsBar_->refresh();
    brushChanged();
}

void MainWindow::hardenBrush(bool harder)
{
    if (tools_.tool == Tool::MagneticLasso || tools_.usingMagneticPen()) {
        tools_.magneticSettings().width = harder ? 256 : 1;
        optionsBar_->refresh();
        return;
    }
    if (!tools_.painting() && tools_.tool != Tool::SelectionBrush) return;
    if (tools_.tool == Tool::Eraser && tools_.eraserMode == EraserMode::Block) return;
    if (tools_.activeBrush().tip) return; // une pointe échantillonnée n'a pas de dureté (PhotoCraft #17635)
    float& hardness = tools_.activeBrush().hardness;
    hardness = img::brushHardnessStep(hardness, harder);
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

void MainWindow::channelOptions(int index)
{
    QPointer<Session> s = idleSession();
    if (!s || index < 0 || index >= static_cast<int>(s->doc().channels.size())) return;
    const auto& channel = s->doc().channels[static_cast<size_t>(index)];
    const bool quick = channel.quickMask, selected = channel.selectedAreas;
    const auto o = askChannelOptions(this, channel);
    if (!o || !s || s != idleSession()) return;
    QString label = tr("Options de couche");
    if (quick) {
        tools_.quickMaskOptions.color = o->color;
        tools_.quickMaskOptions.opacity = o->opacity;
        tools_.quickMaskOptions.selectedAreas = o->selectedAreas;
        label = selected != o->selectedAreas ? tr("Inverser le masque") : tr("Options du mode Masque");
    }
    const std::string name = channel.name;
    const bool own = index == s->alphaTarget();
    s->setChannelOptions(index, *o, label);
    if (quick || o->spot) return;
    if (!own) recorder::add({.kind = recorder::Kind::SelectChannel, .text = name});
    recorder::add({.kind = recorder::Kind::ChannelOptions, .v = {double(o->selectedAreas), o->color[0], o->color[1], o->color[2], std::round(o->opacity * 100)}, .text = o->name});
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

CanvasWidget* MainWindow::addCanvas(Session* session, const CanvasWidget* after)
{
    session->setLegacyUndo(legacyUndo_);
    setHomeVisible(false);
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
    // Toutes les vues du document suivent le rapport enregistré et son historique.
    // La correction reste un choix d’affichage, sans effet sur les pixels enregistrés.
    const auto syncAspect = [this, canvas, session] {
        canvas->setPixelAspect(session->doc().pixelAspect.ratio, aspectCorrection_);
    };
    syncAspect();
    connect(session, &Session::historyChanged, canvas, syncAspect);
    diagnostics::record("document.created", session, &tools_);
    connect(session, &Session::layersChanged, canvas, [this, session] {
        diagnostics::record("target.changed", session, &tools_);
    });
    canvas->addAction(commands_[QStringLiteral("type.togglePointParagraph")]); // raccourci admis pendant la saisie
    // Fenêtre › Disposition › Nouvelle fenêtre : une deuxième vue du même document garde la session de la première
    if (!qobject_cast<CanvasWidget*>(session->parent())) {
        session->setParent(canvas);
        watchLinks(session);
        logHistory(QString::fromStdString(session->history().label(0)), true);
        connect(session, &Session::committed, this, [this](const QString& label) { logHistory(label); });
    }
    connect(session, &Session::titleChanged, canvas, [this, canvas] {
        updateTabTitle(canvas);
        updateSaveAll();
    });
    connect(session, &Session::historyChanged, canvas, [this, canvas] {
        updateActions();
        if (canvas == currentCanvas()) symmetryChanged();
        if (canvas == currentCanvas()) updateProperties(); // bornes du calque, taille du document
    });
    connect(session, &Session::selectionChanged, this, &MainWindow::updateActions);
    connect(session, &Session::pathsChanged, this, &MainWindow::updateActions); // Créer une forme personnalisée, Tracé sélectionné
    connect(session, &Session::pathsChanged, canvas, [this, canvas] {
        if (canvas != currentCanvas()) return;
        symmetryChanged();
        syncShapeOptions(); // L et H suivent le tracé
        if (tools_.tool == Tool::PathSelection) updateProperties();
    });
    connect(session, &Session::layersChanged, canvas, [this, canvas] {
        updateTabTitle(canvas);
        updateActions();
        updateProperties();
        if (canvas == currentCanvas()) updateStatus(); // tailles du document, nombre de calques
    });
    connect(canvas, &CanvasWidget::zoomChanged, this, [this, canvas] {
        if (canvas == currentCanvas() && ToolState::typeTool(tools_.tool) && !canvas->textTarget()) syncTextOptions(); // corps d'un nouveau texte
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
    connect(canvas, &CanvasWidget::rolloverChanged, this, [this, canvas](int layer) {
        if (canvas == currentCanvas()) layersPanel_->setRollover(layer);
    });
    connect(canvas, &CanvasWidget::transformChanged, this, [this, canvas] {
        if (!canvas->isTransforming() && canvas->session()->hasPendingPlaces())
            QTimer::singleShot(0, this, &MainWindow::placeNextFile);
    });
    connect(canvas, &CanvasWidget::rulerChanged, this, &MainWindow::rulerChanged);
    connect(canvas, &CanvasWidget::rulerMenuRequested, this, [this](QPoint at) {
        QMenu menu(this);
        addRulerUnits(&menu);
        menu.exec(at);
    });
    connect(session, &Session::layersChanged, canvas, [this, canvas] {
        if (canvas != currentCanvas()) return;
        syncTextOptions();
        syncShapeOptions();
        // Pinceau de réglage : la liste suit le calque de réglage devenu actif
        if (tools_.tool == Tool::AdjustmentBrush && followAdjustmentLayer(tools_, canvas->session()->doc().activeLayer())) optionsBar_->refresh();
    });
    connect(canvas, &CanvasWidget::toolColorsChanged, this, &MainWindow::colorsChanged);
    connect(canvas, &CanvasWidget::textCaretMoved, this, [this, canvas] {
        if (canvas != currentCanvas()) return;
        syncTextOptions();
        updateOpenTypeActions();
    });
    connect(canvas, &CanvasWidget::textEditChanged, this, [this, canvas] {
        if (canvas != currentCanvas()) return;
        updateInfoHint();
        syncTextOptions();
        optionsBar_->setTextEditing(canvas->isEditingText());
        propertiesPanel_->refreshText(canvas->isEditingText());
        updateActions();
        updateTaskBar();
    });
    connect(canvas, &CanvasWidget::gradientPickerRequested, optionsBar_, &OptionsBar::popupGradientPreset);
    connect(canvas, &CanvasWidget::selectionBrushOpacityRequested, optionsBar_, &OptionsBar::focusSelectionBrushOpacity);
    connect(canvas, &CanvasWidget::showCountsRequested, this, [this] { command(QStringLiteral("view.show.count"))->setChecked(true); });
    connect(canvas->session(), &Session::gradientSelectionChanged, canvas, [this, canvas] {
        if (canvas == currentCanvas()) updateTaskBar();
    });
    for (auto signal : {&CanvasWidget::textLayoutChanged, &CanvasWidget::viewChanged, &CanvasWidget::transformChanged, &CanvasWidget::cropMoved,
                        &CanvasWidget::gradientGestureChanged})
        connect(canvas, signal, this, [this, canvas] {
            if (canvas == currentCanvas()) updateTaskBar();
        });
    connect(canvas, &CanvasWidget::shapeDialogRequested, this, [this, canvas](QPointF at) {
        // Clic sans glisser : la taille dans une boîte de dialogue, la forme posée au point cliqué
        const Tool tool = tools_.tool;
        if (tool == Tool::Line) {
            ToolState::ShapeSettings& settings = tools_.shape;
            LineSizeChoice initial;
            initial.weight = settings.weight;
            const auto* l = canvas->session()->doc().activeLayer();
            if (const auto* line = l && l->shape && l->vmask ? img::liveShape(*l->vmask) : nullptr) {
                if (const auto size = img::lineFrameSize(*line)) {
                    initial.length = size->first;
                    initial.angle = img::lineAngle(*line);
                }
            }
            const auto choice = askLineSize(this, initial);
            if (!choice) return;
            settings.weight = choice->weight;
            optionsBar_->refresh();
            // QLineF compte les angles positifs vers le haut, le document vers le bas.
            QPointF delta = QLineF::fromPolar(choice->length, -choice->angle).p2();
            if (std::abs(choice->angle) == 90) delta.setX(0);
            if (choice->angle == 0 || std::abs(choice->angle) == 180) delta.setY(0);
            const QPointF start = choice->fromCenter ? at - delta / 2 : at;
            canvas->commitShape(ToolState::shapePath(tool, settings, start.x(), start.y(), delta.x(), delta.y()),
                                ToolState::shapeLive(tool, settings, start.x(), start.y(), delta.x(), delta.y()));
            return;
        }
        const int kind = tool == Tool::Rectangle ? 0 : tool == Tool::EllipseShape ? 1 : tool == Tool::Triangle ? 2 : tool == Tool::Polygon ? 3 : tool == Tool::Star ? 4 : -1;
        if (kind < 0) return;
        ToolState::ShapeSettings& s = tools_.shape;
        ShapeSizeChoice last = shapeSize_;
        // Créer un rectangle repart de 100 × 100 à chaque fois ; une largeur de 0 ne crée rien (PhotoCraft)
        if (kind == 0) last.width = last.height = 100, last.fromCenter = false;
        // Créer une ellipse : la taille de l'ellipse active, ou 100 × 100 sur un calque de pixels ou sans calque
        // (PhotoCraft #13229) ; Créer un triangle : le cadre du contour du triangle actif (#24004). Une autre forme
        // active garde les valeurs retenues.
        if (const img::Layer* l = canvas->session()->doc().activeLayer(); kind >= 1 && kind <= 3) {
            const img::LiveShape* live = l && l->shape && l->vmask ? img::liveShape(*l->vmask) : nullptr;
            if (kind == 1 && live && live->kind == img::LiveShape::Kind::Ellipse) {
                if (live->rect[2] >= 1 && live->rect[3] >= 1) last.width = live->rect[2], last.height = live->rect[3], last.fromCenter = false;
            } else if (kind == 3 && live && live->kind == img::LiveShape::Kind::Polygon) {
                // Le contour du polygone, courbes comprises ; hors des limites, 100 × 100 (PhotoCraft)
                std::array<double, 4> b{1e300, 1e300, -1e300, -1e300};
                for (const img::Subpath& sp : l->vmask->path.subpaths) {
                    const auto sb = img::subpathBounds(sp);
                    b = {std::min(b[0], sb[0]), std::min(b[1], sb[1]), std::max(b[2], sb[2]), std::max(b[3], sb[3])};
                }
                const double pw = b[2] - b[0], ph = b[3] - b[1];
                const bool fits = pw >= 1 && ph >= 1 && pw <= 300000 && ph <= 300000;
                last.width = fits ? pw : 100, last.height = fits ? ph : 100;
            } else if (kind == 3 && !(l && l->shape)) {
                last.width = last.height = 100;
            } else if (kind == 1 && !(l && l->shape)) {
                last.width = last.height = 100, last.fromCenter = false;
            } else if (kind == 2 && live && live->kind == img::LiveShape::Kind::Triangle) {
                std::array<double, 4> b{1e300, 1e300, -1e300, -1e300};
                for (const img::Subpath& sp : l->vmask->path.subpaths) {
                    const auto sb = img::subpathBounds(sp);
                    b = {std::min(b[0], sb[0]), std::min(b[1], sb[1]), std::max(b[2], sb[2]), std::max(b[3], sb[3])};
                }
                if (b[0] <= b[2]) last.width = std::clamp(b[2] - b[0], 1.0, 300000.0), last.height = std::clamp(b[3] - b[1], 1.0, 300000.0);
            }
        }
        last.radius = kind == 0 || kind == 4 ? s.radii[0] : kind == 2 ? s.triangleRadius : kind == 3 ? s.polygonRadius : 0;
        last.sides = kind == 4 ? s.starPoints : s.sides;
        last.starIndent = s.starIndent;
        const auto c = askShapeSize(this, kind, last);
        if (!c || c->width <= 0) return;
        if (kind != 0) shapeSize_ = *c;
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
        canvas->commitShape(ToolState::shapePath(tool, s, x, y, c->width, c->height), ToolState::shapeLive(tool, s, x, y, c->width, c->height));
    });
    connect(canvas, &CanvasWidget::paragraphSizeRequested, this, [this, canvas](QRectF box, bool centred) {
        QDialog dlg(this);
        dlg.setObjectName(QStringLiteral("paragraphSizeDialog"));
        dlg.setWindowTitle(tr("Taille du texte de paragraphe"));
        auto* form = new QFormLayout(&dlg);
        const auto field = [&](const QString& label, double value) {
            auto* f = new QDoubleSpinBox;
            f->setRange(1, 300000);
            f->setDecimals(1);
            f->setSuffix(tr(" px"));
            f->setValue(value);
            form->addRow(label, f);
            return f;
        };
        QDoubleSpinBox* width = field(tr("Largeur :"), box.width());
        QDoubleSpinBox* height = field(tr("Hauteur :"), box.height());
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        form->addRow(buttons);
        width->selectAll();
        if (dlg.exec() != QDialog::Accepted) return;
        QRectF r(box.topLeft(), QSizeF(width->value(), height->value()));
        if (centred) r.moveCenter(box.center());
        canvas->newParagraph(r);
    });
    connect(canvas, &CanvasWidget::moveToolRequested, this, [this, canvas] {
        if (canvas == currentCanvas()) setTool(Tool::Move);
    });
    connect(canvas, &CanvasWidget::artboardToolRequested, this, [this, canvas] {
        if (canvas == currentCanvas()) setTool(Tool::Artboard);
    });
    connect(canvas, &CanvasWidget::toolOptionsChanged, optionsBar_, &OptionsBar::refresh);
    connect(canvas, &CanvasWidget::contentMoveBoxChanged, this, &MainWindow::transformStateChanged);
    connect(canvas, &CanvasWidget::removeWaitingChanged, this, [this](int strokes) {
        optionsBar_->setRemoveWaiting(strokes > 0);
        updateActions();
    });
    canvas->setShowCounts(showCounts_ && extrasOn_);
    canvas->setShowNotes(showNotes_ && extrasOn_);
    canvas->setPatternPreview(patternPreview_);
    canvas->setPixelArtPreview(pixelArtPreview_);
    canvas->setShowSlices(showSlices_ && extrasOn_);
    canvas->setExtras(shownExtras());
    connect(canvas, &CanvasWidget::guideSelectionChanged, this, [this, canvas] {
        if (canvas == currentCanvas()) updateActions();
    });
    connect(canvas->session(), &Session::guidesChanged, canvas, [this, canvas] {
        if (canvas == currentCanvas()) updateActions();
    });
    connect(canvas, &CanvasWidget::sliceOptionsRequested, this, &MainWindow::editSliceOptions);
    connect(canvas, &CanvasWidget::pathSelectionChanged, this, [this, canvas] {
        if (canvas != currentCanvas()) return;
        updateActions();
        if (tools_.tool == Tool::PathSelection) updateProperties();
    });
    connect(canvas, &CanvasWidget::convertBackgroundRequested, this, [this, canvas] {
        if (canvas != currentCanvas()) return;
        QMessageBox box(QMessageBox::Question, tr("Imagine"),
                        tr("Un Arrière-plan ne peut pas être déplacé ni réorganisé, et son mode de fusion et son opacité ne changent pas. Convertissez-le en "
                           "calque normal pour le faire."),
                        QMessageBox::Cancel, this);
        QPushButton* convert = box.addButton(tr("Convertir en calque normal"), QMessageBox::AcceptRole);
        box.setDefaultButton(convert);
        box.exec();
        if (box.clickedButton() == convert) canvas->session()->layerFromBackground(tr("Calque 0"));
    });
    // La Baguette magique et le mode Masque ont le même message, mais deux préférences distinctes.
    const auto warnNoPixels = [this](const QString& name, const QString& key) {
        if (QSettings().value(key).toBool() || findChild<QMessageBox*>(name)) return;
        auto* box = new QMessageBox(QMessageBox::Warning, tr("Avertissement"), tr("Aucun pixel n'est sélectionné."), QMessageBox::Ok, this);
        box->setObjectName(name);
        box->setAttribute(Qt::WA_DeleteOnClose);
        auto* skip = new QCheckBox(tr("Ne plus afficher"));
        box->setCheckBox(skip);
        connect(box, &QDialog::finished, this, [skip, key] {
            if (skip->isChecked()) QSettings().setValue(key, true);
        });
        box->open();
    };
    connect(canvas, &CanvasWidget::lineFoundNothing, this, [warnNoPixels] {
        warnNoPixels(QStringLiteral("polygonNoPixels"), QStringLiteral("polygonLasso/skipNoPixels"));
    });
    connect(canvas, &CanvasWidget::wandFoundNothing, this, [warnNoPixels] {
        warnNoPixels(QStringLiteral("wandNoPixels"), QStringLiteral("magicWand/skipNoPixels"));
    });
    connect(canvas->session(), &Session::refused, this, [this](const QString& why) { statusBar()->showMessage(why, 8000); });
    connect(canvas->session(), &Session::quickMaskEmptied, this, [warnNoPixels] {
        warnNoPixels(QStringLiteral("quickMaskNoPixels"), QStringLiteral("quickMask/skipNoPixels"));
    });
    connect(canvas, &CanvasWidget::standardScreenRequested, this, [this] { setScreenMode(0); });
    connect(canvas, &CanvasWidget::freeTransformRequested, this, [this] { startTransform(int(CanvasWidget::TransformMode::Free)); });
    connect(canvas, &CanvasWidget::editMissingFontsRequested, this, [this, canvas](int layer, QPointF at, const QStringList& missing) {
        if (canvas != currentCanvas()) return;
        Session* s = canvas->session();
        const auto text = s->doc().layer(layer).text;
        const uint64_t uid = s->doc().layer(layer).uid;
        QMessageBox box(QMessageBox::Warning, QStringLiteral("Imagine"), {}, QMessageBox::Cancel, this);
        box.setObjectName(QStringLiteral("missingFontEdit"));
        box.setTextFormat(Qt::PlainText);
        box.setText(tr("Ce calque de texte utilise des polices qui ne sont pas installées.") + QStringLiteral("\n\n") + missing.join(QLatin1Char('\n')));
        box.setInformativeText(tr("Remplacer utilise la police par défaut pour modifier ce calque. Gérer ouvre la liste des polices manquantes de tout le document."));
        auto* replace = box.addButton(tr("Remplacer"), QMessageBox::AcceptRole);
        auto* manage = box.addButton(tr("Gérer"), QMessageBox::ActionRole);
        box.setDefaultButton(QMessageBox::Cancel);
        box.setEscapeButton(QMessageBox::Cancel);
        box.exec();
        if (canvas != currentCanvas() || s != currentSession()) return;
        if (box.clickedButton() == manage) return commands_[QStringLiteral("type.resolveMissingFonts")]->trigger();
        if (box.clickedButton() != replace || canvas->isEditingText() || layer >= s->doc().layerCount()) return;
        const img::Layer& target = s->doc().layer(layer);
        if (target.uid != uid || target.text != text) return;
        s->setActiveLayer(layer);
        if (s->doc().layer(layer).allLocks() & img::LockAll) {
            emit canvas->message(tr("Impossible de modifier le texte : le calque est verrouillé."));
            return;
        }
        // Le remplacement fait partie de la saisie : une seule validation ou une seule annulation pour les deux.
        const std::string fallback = defaultFontFamily().toStdString();
        img::TextContent changed = *text;
        changed.restyle([&](img::CharStyle& c) {
            if (missing.contains(missingTextFont(c))) replaceTextFamily(c, fallback);
        });
        s->setLayerText(layer, changed);
        canvas->editTextLayer(layer, at);
    });
    connect(canvas, &CanvasWidget::editTextRequested, this, [this, canvas](int layer, QPointF at) {
        const img::Document& d = canvas->session()->doc();
        if (layer < 0 || layer >= d.layerCount() || !d.layer(layer).text) return;
        setTool(d.layer(layer).text->vertical ? Tool::VerticalType : Tool::Type);
        canvas->editTextLayer(layer, at);
    });
    connect(canvas, &CanvasWidget::contextMenuRequested, this, [this, canvas](QPointF at, QPoint global) {
        if (canvas != currentCanvas()) return;
        // Outils de peinture : le sélecteur de formes prédéfinies, comme dans Photoshop
        const Tool t = tools_.tool;
        if (pasteboardMenuAt(at)) {
            execContextMenu(canvasContextItems(at), global);
            return;
        }
        if (!canvas->isTransforming() && (t == Tool::Brush || t == Tool::Pencil || t == Tool::Eraser || t == Tool::MixerBrush || t == Tool::ColorReplacement
                                          || t == Tool::CloneStamp || t == Tool::PatternStamp || t == Tool::HistoryBrush || t == Tool::ArtHistoryBrush
                                          || t == Tool::BackgroundEraser || t == Tool::Blur || t == Tool::Sharpen || t == Tool::Smudge || t == Tool::Dodge
                                          || t == Tool::Burn || t == Tool::Sponge || t == Tool::SpotHealing || t == Tool::Healing)) {
            optionsBar_->popupBrushPreset(global);
            return;
        }
        if (!canvas->isTransforming() && t == Tool::CustomShape) { // le sélecteur de formes, jamais un menu (PhotoCraft)
            optionsBar_->popupShapePicker(global);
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
        showPanel(QStringLiteral("notes"));
        notesPanel_->editor()->setFocus();
    });
    connect(canvas->session(), &Session::notesChanged, canvas, [this, canvas] {
        if (canvas == currentCanvas()) showSelectedNote();
    });
    connect(canvas->session(), &Session::countsChanged, canvas, [this, canvas] {
        if (canvas == currentCanvas()) optionsBar_->showCount(&canvas->session()->doc());
    });
    connect(canvas, &CanvasWidget::hoverChanged, this, [this, canvas](std::optional<QPointF> at) {
        if (canvas == currentCanvas()) updateInfoPointer(at);
    });
    connect(canvas, &CanvasWidget::cropMoved, this, [this, canvas] {
        if (canvas == currentCanvas()) updateInfoSize();
    });
    // La boîte de transformation a sa propre aide : elle suit aussi son ouverture et sa fermeture au clavier
    for (auto signal : {&CanvasWidget::infoHintChanged, &CanvasWidget::transformChanged})
        connect(canvas, signal, this, [this, canvas] {
            if (canvas == currentCanvas()) updateInfoHint();
        });
    connect(session, &Session::samplersChanged, this, [this] { updateInfo(); });
    connect(session, &Session::selectionChanged, this, [this] { updateInfo(); });
    connect(session, &Session::pixelsChanged, canvas, [this, canvas] {
        if (canvas == currentCanvas()) updateInfo();
    });
    connect(canvas, &CanvasWidget::canvasPressed, this, [this, canvas] {
        if (heldTool_ && heldTool_->canvas == canvas) heldTool_->used = true;
    });
    connect(canvas, &CanvasWidget::canvasReleased, this, [this, canvas] {
        if (heldTool_ && heldTool_->canvas == canvas && heldTool_->keys.isEmpty()) finishToolHold();
    });
    connect(canvas, &CanvasWidget::viewAngleChanged, this, [this, canvas](double degrees) {
        if (canvas != currentCanvas()) return;
        optionsBar_->setViewAngle(degrees);
        // « Pivoter toutes les fenêtres » : le geste sur un document tourne aussi les autres
        if (tools_.rotateAll)
            for (int i = 0; i < tabs_->count(); ++i)
                if (auto* c = canvasAt(i); c && c != canvas) c->setViewAngle(degrees);
    });
    connect(canvas, &CanvasWidget::objectLayerHint, this, [this, canvas](bool show) {
        const auto hint = tr("Le calque actif ne contient aucun pixel ici. Cochez « Échantillonner tous les calques » ou sélectionnez un calque contenant des pixels.");
        if (show && canvas == currentCanvas()) statusBar()->showMessage(hint);
        else if (!show && statusBar()->currentMessage() == hint) statusBar()->clearMessage();
    });
    connect(canvas, &CanvasWidget::message, this, [this](const QString& text) { statusBar()->showMessage(text, 5000); });
    connect(canvas, &CanvasWidget::brushResized, this, [this] {
        optionsBar_->refresh();
        if (brushSettingsPanel_) brushSettingsPanel_->refresh();
        if (brushesPanel_) brushesPanel_->refresh();
    });
    connect(canvas, &CanvasWidget::brushRasterizationRequested, this, [this, canvas] { canPaint(canvas->session()); });
    connect(canvas, &CanvasWidget::refused, this, [this](const QString& text) {
        auto* box = new QMessageBox(QMessageBox::Information, tr("Imagine"), text, QMessageBox::Ok, this);
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->open(); // sans boucle : l'appui de la souris se termine
    });
    connect(canvas, &CanvasWidget::colorPicked, this, [this](const QColor& c, bool background) {
        (background ? tools_.background : tools_.foreground) = c;
        colorsChanged();
    });
    canvas->setPasteboard(prefs_.pasteboardColor(pasteboardSlot(session)));
    area_->addDocument(canvas, after, !prefs_.openAsTabs && !after); // les documents déjà ouverts restent où ils sont (PhotoCraft)
    for (CanvasWidget* view : viewsOf(session)) updateTabTitle(view); // « :1 », « :2 » dès la deuxième
    resolveSmartFilters(session); // filtres dynamiques lus dans un fichier : leur calcul
    return canvas;
}

void MainWindow::splitChannels()
{
    Session* s = idleSession();
    if (!s || !img::canSplit(s->doc())) return;
    // Noms des nouveaux documents : « photo_R », « photo_Alpha 1 » (PhotoCraft)
    QStringList names;
    if (s->doc().color.format.mode != img::ColorMode::Multichannel)
        for (const QString& n : colorChannelNames(s->doc().color.format.mode == img::ColorMode::Indexed ? img::ColorMode::Rgb : s->doc().color.format.mode)) names << n.left(1).toUpper();
    for (const img::AlphaChannel& c : s->doc().channels) names << QString::fromStdString(c.name);
    std::vector<img::Document> docs = img::splitChannels(s->doc(), tr("Arrière-plan").toStdString());
    const QString base = s->title();
    // L'original se ferme, sans rien demander : ses couches sont toutes là
    s->setUnsaved(false);
    if (!closeDocumentView(currentCanvas())) return;
    for (size_t k = 0; k < docs.size(); ++k) {
        auto* session = new Session(std::move(docs[k]), tr("Diviser les couches"));
        session->setUntitledName(QStringLiteral("%1_%2").arg(base, names.value(static_cast<qsizetype>(k))));
        session->setUnsaved(true);
        addCanvas(session);
    }
}

void MainWindow::mergeChannels()
{
    Session* active = idleSession();
    if (!active) return;
    // Les documents ouverts en niveaux de gris de la taille de celui-ci, lui d'abord
    QList<QPointer<CanvasWidget>> canvases;
    QStringList names;
    const auto offer = [&](CanvasWidget* c) {
        const img::Document& d = c->session()->doc();
        if (d.color.format.mode != img::ColorMode::Grayscale || d.width() != active->doc().width() || d.height() != active->doc().height()) return;
        for (const auto& known : canvases)
            if (known->session() == c->session()) return; // une autre vue du même document
        canvases << c;
        names << c->session()->title();
    };
    offer(currentCanvas());
    for (int i = 0; i < area_->count(); ++i)
        if (CanvasWidget* c = canvasAt(i)) offer(c);
    const std::optional<MergeChannels> pick = askMergeChannels(this, names);
    if (!pick) return;
    std::vector<const img::Document*> sources;
    for (const int i : pick->picks) {
        if (!canvases[i]) return; // fermé pendant la boîte
        sources.push_back(&canvases[i]->session()->doc());
    }
    std::optional<img::Document> merged = img::mergeChannels(sources, pick->mode, tr("Arrière-plan").toStdString(), "Alpha");
    if (!merged) return;
    for (const int i : pick->picks) {
        canvases[i]->session()->setUnsaved(false);
        closeDocumentView(canvases[i]);
    }
    auto* session = new Session(std::move(*merged), tr("Fusionner les couches"));
    session->setUntitledName(tr("Sans titre %1").arg(++untitledCounter_));
    session->setUnsaved(true);
    addCanvas(session);
}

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
        QDir().mkpath(QFileInfo(path).absolutePath());
        QSaveFile out(path);
        if (bytes.empty() || !out.open(QIODevice::WriteOnly) || out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<qint64>(bytes.size())) != static_cast<qint64>(bytes.size()) || !out.commit()) {
            failure = tr("« %1 » n'a pas pu être écrit%2").arg(QDir::toNativeSeparators(path), why.empty() ? QStringLiteral(".") : QStringLiteral(" : %1.").arg(QString::fromStdString(why)));
            break;
        }
        ++written;
    }
    progress.reset();
    if (!failure.isEmpty()) QMessageBox::warning(this, tr("Exporter les ensembles de données"), failure);
    else if (stopped) statusBar()->showMessage(tr("Exportation arrêtée : %n fichier(s) écrit(s) dans %1", nullptr, written).arg(QDir::toNativeSeparators(d.folder())), 8000);
    else if (!skipped.isEmpty()) statusBar()->showMessage(tr("%n fichier(s) écrit(s) ; ensembles ignorés : %1", nullptr, written).arg(skipped.join(QStringLiteral(", "))), 8000);
    else statusBar()->showMessage(tr("%n fichier(s) écrit(s) dans %1", nullptr, written).arg(QDir::toNativeSeparators(d.folder())), 8000);
}

bool MainWindow::readDocument(const QString& path, img::Document& doc, const QString& format, QString* failure, bool asStored)
{
    const auto refuse = [&](const QString& why) {
        if (failure) *failure = why;
        else QMessageBox::warning(this, tr("Ouverture impossible"), tr("« %1 » n'a pas pu être ouvert :\n%2").arg(QFileInfo(path).fileName(), why));
        return false;
    };
    if (format == QLatin1String(kNativeSuffix) || (format.isEmpty() && QFileInfo(path).suffix().toLower() == QLatin1String(kNativeSuffix))) {
        QString error;
        if (!Session::readNative(path, doc, error)) return refuse(error);
    } else if (psdfiles::isSuffix(format) || (format.isEmpty() && psdfiles::matches(path))) {
        QString error;
        QStringList notes;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const bool ok = psdfiles::read(path, doc, error, &notes);
        QApplication::restoreOverrideCursor();
        if (!ok) return refuse(error);
        if (!notes.isEmpty()) statusBar()->showMessage(notes.join(QStringLiteral(" · ")), 10000);
    } else if (const int zipped = [&] { // OpenRaster (1) ou Krita (2), par l'extension choisie ou le contenu
                   if (orafile::isSuffix(format)) return 1;
                   if (krafile::isSuffix(format)) return 2;
                   QFile f(path);
                   if (!format.isEmpty() || !f.open(QIODevice::ReadOnly)) return 0;
                   const QByteArray head = f.peek(512);
                   return orafile::matches(head) ? 1 : krafile::matches(head) ? 2 : 0;
               }()) {
        QString error;
        QStringList notes;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const bool ok = zipped == 1 ? orafile::read(path, doc, error, &notes) : krafile::read(path, doc, error, &notes);
        QApplication::restoreOverrideCursor();
        if (!ok) return refuse(error);
        if (!notes.isEmpty()) statusBar()->showMessage(notes.join(QStringLiteral(" · ")), 10000);
    } else if (const int layered = [&] { // GIMP (1) ou Paint.NET (2), par l'extension choisie ou le contenu
                   if (format == QLatin1String("xcf")) return 1;
                   if (format == QLatin1String("pdn")) return 2;
                   QFile f(path);
                   if (!format.isEmpty() || !f.open(QIODevice::ReadOnly)) return 0;
                   const QByteArray head = f.peek(16);
                   const std::vector<uint8_t> bytes(head.begin(), head.end());
                   return img::isXcf(bytes) || img::isGzippedXcf(QFileInfo(path).fileName().toStdString(), bytes) ? 1 : img::isPdn(bytes) ? 2 : 0;
               }()) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return refuse(file.errorString());
        const QByteArray data = file.readAll();
        const std::vector<uint8_t> bytes(data.begin(), data.end());
        std::string error;
        std::vector<std::string> notes;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const bool ok = layered == 1 ? img::readXcf(bytes, doc, error, &notes) : img::readPdn(bytes, doc, error, &notes);
        QApplication::restoreOverrideCursor();
        if (!ok) return refuse(QString::fromStdString(error));
        QStringList shown;
        for (const std::string& n : notes) shown << QString::fromStdString(n);
        if (!shown.isEmpty()) statusBar()->showMessage(shown.join(QStringLiteral(" · ")), 10000);
    } else if (const std::optional<bool> pdf = readPdf(path, doc, format, failure)) {
        return *pdf;
    } else {
        QString error;
        QImage image;
        QStringList notes;
        if (!imageio::read(path, format.toLatin1(), doc, error, &image, &notes, asStored)) return refuse(error);
        if (!notes.isEmpty()) statusBar()->showMessage(notes.join(QLatin1Char(' ')), 10000);
        readFileMetadata(path, image, doc);
    }
    return true;
}

// Un PDF, ou un fichier Illustrator (.ai) enregistré avec son PDF : une page par plan de travail (core/pdfimport.h), à la
// résolution et pour les pages choisies dans Préférences › Gestion des fichiers. Rien si le fichier n'en est pas un
std::optional<bool> MainWindow::readPdf(const QString& path, img::Document& doc, const QString& format, QString* failure)
{
    const QString suffix = format.isEmpty() ? QFileInfo(path).suffix().toLower() : format;
    QFile file(path);
    const bool opened = file.open(QIODevice::ReadOnly);
    const bool named = suffix == QLatin1String("pdf") || suffix == QLatin1String("ai");
    // Le contenu l'emporte sur l'extension, sauf pour « Ouvrir sous » un autre format
    if (!named && (!format.isEmpty() || !opened || file.peek(5) != "%PDF-")) return std::nullopt;
    const auto refuse = [&](const QString& why) {
        if (failure) *failure = why;
        else QMessageBox::warning(this, tr("Ouverture impossible"), tr("« %1 » n'a pas pu être ouvert :\n%2").arg(QFileInfo(path).fileName(), why));
        return false;
    };
    if (!opened) return refuse(file.errorString());
    const QByteArray bytes = file.readAll();
    if (!bytes.startsWith("%PDF-")) {
        if (!QImageReader(path).canRead())
            return refuse(suffix == QLatin1String("ai") ? tr("Ce fichier Illustrator est enregistré sans PDF : Imagine ne lit pas le PostScript.")
                                                        : tr("Ce fichier n'est pas un PDF."));
        return std::nullopt; // une image mal nommée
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
    img::PdfImportResult r = img::importPdf(reinterpret_cast<const uint8_t*>(bytes.constData()), static_cast<size_t>(bytes.size()), options, [&wait](float t) {
        wait.setValue(std::min(99, static_cast<int>(t * 100)));
        return !wait.wasCanceled();
    });
    wait.reset();
    if (r.cancelled) {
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
    img::Document doc;
    if (!readDocument(s->path(), doc, {}, nullptr, prefs_.ignoreRotation && !s->upright())) return;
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

// Fichier › Ouvrir et le dépôt, y compris sur une vue, reconnaissent les mêmes bibliothèques.
static const QMap<QString, QString> presetPanels{
    {QStringLiteral("abr"), QStringLiteral("brushes")},
    {QStringLiteral("grd"), QStringLiteral("gradients")},
    {QStringLiteral("asl"), QStringLiteral("styles")},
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

bool MainWindow::openFile(const QString& path, const QString& format, bool upright)
{
    if (diagnostics::enabled()) diagnostics::record("file.open.begin", nullptr, nullptr, {{"type", diagnostics::fileType(path)}, {"forced", !format.isEmpty()}});
    const auto finishOpen = qScopeGuard([] { diagnostics::record("file.open.end"); });
    if (format.isEmpty()) {
        const QString panel = presetPanels.value(QFileInfo(path).suffix().toLower());
        if (!panel.isEmpty()) return openPresetFile(path, panel);
    }
    img::Document doc;
    QFile file(path);
    if (file.open(QIODevice::ReadOnly) && rawio::matches(path, format.toLatin1(), file.peek(65536))) {
        QString error;
        QStringList notes;
        if (!rawio::open(path, file.readAll(), doc, error, &notes, this)) {
            if (!error.isEmpty()) QMessageBox::warning(this, tr("Ouverture impossible"), error);
            return false;
        }
        readFileMetadata(path, {}, doc);
        if (!notes.isEmpty()) statusBar()->showMessage(notes.join(QLatin1Char(' ')), 10000);
    } else {
        file.close();
        if (!readDocument(path, doc, format, nullptr, prefs_.ignoreRotation && !upright)) return false;
        if (!colorui::askOpenProfile(this, QFileInfo(path).fileName(), doc)) return false;
    }
    auto* session = new Session(std::move(doc), tr("Ouvrir"));
    session->markSaved(path);
    session->setUpright(upright);
    layersPanel_->collapseEffects(session->doc());
    addCanvas(session);
    QSettings().setValue(QStringLiteral("files/lastDir"), QFileInfo(path).absolutePath());
    addRecent(path);
    fireScriptEvent(QStringLiteral("openDocument"));
    return true;
}

void MainWindow::newDialog()
{
    // La boîte de Photoshop ; le préréglage « Presse-papiers » quand le presse-papiers contient une image
    std::optional<QSize> clip;
    if (const QMimeData* m = QApplication::clipboard()->mimeData(); m && m->hasImage())
        if (const QImage im = QApplication::clipboard()->image(); !im.isNull()) clip = im.size();
    // Mêmes formats et coefficients que le menu Affichage. Le dialogue propose déjà les pixels carrés.
    NewDocumentDefaults defaults{prefs_.printResolution, prefs_.screenResolution, {}};
    for (const auto& [id, ratio] : kPixelAspects) {
        const auto* action = commands_.value(QLatin1String(id));
        if (ratio != 1 && action && action->isVisible())
            defaults.aspects.push_back({QLatin1String(id), action->text().remove(QLatin1Char('&')), ratio});
    }
    const auto custom = QSettings().value(QStringLiteral("view/pixelAspects")).toMap();
    for (auto it = custom.begin(); it != custom.end(); ++it) {
        const double ratio = it.value().toDouble();
        if (ratio >= 0.1 && ratio <= 10)
            defaults.aspects.push_back({QStringLiteral("custom:%1:%2").arg(ratio, 0, 'g', 16).arg(it.key()), it.key(), ratio});
    }
    const auto spec = askNewDocument(this, tr("Sans titre %1").arg(untitledCounter_ + 1), tools_.background, clip, defaults);
    if (!spec) return;
    img::Document doc(spec->width, spec->height);
    doc.resolution = spec->resolution;
    doc.pixelAspect = {spec->pixelAspect, spec->pixelAspectName.toStdString()};
    doc.light = newDocumentLight();
    doc.color.format = {spec->mode, spec->depth};
    if (!spec->profile.isEmpty()) doc.color.setProfile(img::resolveProfile(spec->profile.toStdString()));
    if (spec->artboard) {
        // Le fond est celui du plan, le calque de peinture reste vide (PhotoCraft, new_artboard_document).
        img::Artboard board;
        using Background = img::Artboard::Background;
        if (!spec->background) board.background = Background::Transparent;
        else if (*spec->background == Qt::black) board.background = Background::Black;
        else if (*spec->background != Qt::white) {
            board.background = Background::Custom;
            board.color = toRgba8(*spec->background);
        }
        doc.addLayer(tr("Calque 1").toStdString());
        doc.layer(0).depth = 1;
        img::makeArtboard(doc, doc.bounds(), board, img::nextArtboardName(doc, tr("Plan de travail").toStdString()), false);
    } else if (spec->background) { // fond coloré : le seul calque Arrière-plan
        doc.addLayer(tr("Arrière-plan").toStdString());
        const QColor& c = *spec->background;
        img::Rgba8 fill{static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue()), 255};
        if (spec->mode == img::ColorMode::Bitmap) fill = qGray(c.rgb()) >= 128 ? img::Rgba8{255, 255, 255, 255} : img::Rgba8{0, 0, 0, 255}; // noir ou blanc seulement
        doc.layer(0).pixels.fillRect(doc.bounds(), fill);
        doc.layer(0).background = true;
        img::settle(doc, nullptr);
    } else {
        doc.addLayer(tr("Calque 1").toStdString());
    }
    doc.xmp = newDocumentXmp(doc);
    auto* session = new Session(std::move(doc), tr("Nouveau"));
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
    patterns << psdfiles::patterns() << QStringLiteral("*.ora") << QStringLiteral("*.kra") << QStringLiteral("*.krz") << QStringLiteral("*.xcf") << QStringLiteral("*.xcf.gz") << QStringLiteral("*.xcfgz") << QStringLiteral("*.pdn");
    for (const QString& f : imageio::readableSuffixes()) patterns << QStringLiteral("*.") + f;
    for (const QString& ext : presetPanels.keys())
        patterns << QStringLiteral("*.") + ext << QStringLiteral("*.") + ext.toUpper();
    if (img::pdfImportAvailable()) patterns << QStringLiteral("*.pdf") << QStringLiteral("*.ai");
    const QString dir = QSettings().value(QStringLiteral("files/lastDir")).toString();
    const QStringList paths = QFileDialog::getOpenFileNames(this, tr("Ouvrir"), dir,
                                                            tr("Images et paramètres prédéfinis (%1);;Tous les fichiers (*)").arg(patterns.join(QLatin1Char(' '))));
    for (const QString& p : paths) openFile(p);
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
static bool psdLosesNested(const Session* s, const QString& path)
{
    return psdfiles::isSuffix(QFileInfo(path).suffix().toLower()) && img::psdFlattensNested(s->doc());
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

static bool isOwnFile(const Session* s, const QString& path)
{
    if (s->path().isEmpty()) return false;
    const QFileInfo target(path), own(s->path());
    return target.absoluteFilePath() == own.absoluteFilePath() || target == own;
}

bool MainWindow::writeFile(CanvasWidget* canvas, const QString& path, bool copy, QString* failure, const imageio::WriteOptions* options)
{
    // Les appels directs doivent enregistrer le même résultat que les commandes du menu Fichier.
    if (mockupLosesEditability(canvas->session(), path)) {
        if (refuseMockupExport(canvas->session(), path, failure)) return false;
        copy = true;
    }
    if (psdLosesNested(canvas->session(), path)) copy = true;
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
    const QPointer<Session> session = canvas->session();
    if (!writeSessionFile(session, path, copy, failure, options)) return false;
    wrote_ = true;
    if (copy && session && isOwnFile(session, path)) session->stampFile(); // la copie posée sur le fichier du document vient d'ici
    // Un autre document ouvert sur le même fichier n'est plus celui du disque (#6597).
    const QFileInfo target(path);
    for (int i = 0; i < area_->count(); ++i) {
        auto* other = canvasAt(i);
        if (!other || other->session() == session || other->session()->path().isEmpty()) continue;
        if (QFileInfo(other->session()->path()) == target) other->session()->setFileReplaced();
    }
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
    return true;
}

bool MainWindow::askSaveOptions(Session* s, const QString& path, imageio::WriteOptions& options)
{
    if (saveoptions::ask(this, s->doc(), QFileInfo(path).suffix(), prefs_.quickQuality, options, tools_.foreground, tools_.background)) return true;
    statusBar()->showMessage(tr("Enregistrement annulé."), 6000);
    return false;
}

bool MainWindow::writeSessionFile(Session* s, const QString& path, bool copy, QString* failure, const imageio::WriteOptions* options)
{
    if (diagnostics::enabled()) diagnostics::record("file.save.begin", s, &tools_, {{"copy", copy}, {"type", diagnostics::fileType(path)}});
    const auto finishSave = qScopeGuard([] { diagnostics::record("file.save.end"); });
    const auto refuse = [&](const QString& why) {
        if (failure) *failure = why;
        else QMessageBox::warning(this, tr("Enregistrement impossible"), tr("« %1 » n'a pas pu être enregistré :\n%2").arg(QFileInfo(path).fileName(), why));
        return false;
    };
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == QLatin1String("pdf")) {
        const PdfSaveResult pdf = documentToPdf(s->doc());
        if (pdf.bytes.isEmpty()) return refuse(pdf.error);
        QSaveFile out(path);
        if (!out.open(QIODevice::WriteOnly) || out.write(pdf.bytes) != pdf.bytes.size() || !out.commit()) return refuse(out.errorString());
        if (!copy) s->markSaved(path);
        addRecent(path);
        statusBar()->showMessage(pdf.warnings.join(QLatin1Char(' ')), 10000);
        return true;
    }
    // Une copie sans ses calques ou ses couches alpha : le document ouvert les garde
    const std::optional<img::Document> lighter = copy && options ? saveoptions::copyOf(s->doc(), suffix, *options) : std::nullopt;
    const img::Document& doc = lighter ? *lighter : s->doc();
    std::optional<bool> preview, maximize;
    const bool psd = psdfiles::isSuffix(suffix);
    const bool native = suffix == QLatin1String(kNativeSuffix);
    if (!failure && (psd || native)) {
        const auto prefs = Preferences::load();
        const bool askPreview = prefs.imagePreviews == 2 && (psd || s->canSavePreview());
        const bool askMerged = psd && prefs.maximizePsd == 2;
        const QPointer<Session> target(s);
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
            auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
            connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
            connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
            layout->addWidget(buttons);
            if (dlg.exec() != QDialog::Accepted) return false;
            preview = thumb->isChecked();
            maximize = merged->isChecked();
        } else if (askMerged || askPreview) {
            const auto answer = QMessageBox::question(this, askMerged ? tr("Compatibilité PSD et PSB") : tr("Aperçu de l’image"),
                askMerged ? tr("Inclure une image fusionnée pour les applications qui ne lisent pas les calques ? Le fichier sera plus volumineux.")
                          : tr("Enregistrer une vignette dans ce fichier pour l’afficher à l’accueil ?"),
                QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::Yes);
            if (answer != QMessageBox::Yes && answer != QMessageBox::No) return false;
            (askMerged ? maximize : preview) = answer == QMessageBox::Yes;
        }
        if (!target) return false;
    }
    if (native) {
        QString error;
        if (!s->writeNative(path, error, preview)) return refuse(error);
        if (!copy) s->markSaved(path);
        addRecent(path);
        statusBar()->showMessage(copy ? tr("Copie enregistrée.") : tr("Enregistré."), 6000);
        return true;
    }
    if (psd || orafile::isSuffix(suffix)) {
        QString error;
        QStringList notes;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const bool ok = psd ? psdfiles::write(path, doc, error, &notes, maximize, true, preview) : orafile::write(path, s->doc(), error, &notes);
        QApplication::restoreOverrideCursor();
        if (!ok) return refuse(error);
        // Les avertissements d'écriture OpenRaster signalent des données que l'archive ne garde pas.
        if (orafile::isSuffix(suffix) && !notes.isEmpty()) copy = true;
        if (!copy) s->markSaved(path);
        addRecent(path);
        // Ce que le format ne garde pas tel quel ; sinon, un enregistrement comme un autre
        statusBar()->showMessage(!notes.isEmpty() ? notes.join(QStringLiteral(" · ")) : copy ? tr("Copie enregistrée.") : tr("Enregistré."), notes.isEmpty() ? 6000 : 10000);
        return true;
    }
    // Le mode, la profondeur et le profil du document, autant que le format les garde (src/ui/imageio.h)
    QString error;
    QStringList notes;
    imageio::WriteOptions defaults;
    if (!options && s->doc().sourceJpegQuality && saveoptions::kindFor(s->doc(), suffix) == saveoptions::Kind::Jpeg)
        defaults.quality = s->doc().sourceJpegQuality;
    QByteArray bytes = imageio::write(doc, suffix, options ? *options : defaults, error, &notes);
    if (bytes.isEmpty()) return refuse(error);
    // Fichier › Informations et le reste du paquet du fichier d'origine : segment APP1 du JPEG, bloc iTXt du PNG
    if (suffix == QLatin1String("jpg") || suffix == QLatin1String("jpeg")) {
        bytes = jpegWithDocumentXmp(std::move(bytes), s->doc(), &error);
        if (bytes.isEmpty()) return refuse(error);
    }
    if (suffix == QLatin1String("png")) bytes = pngWithXmp(bytes, QByteArray::fromStdString(img::documentXmp(s->doc())));
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit()) return refuse(out.errorString());
    const bool tiff = suffix == QLatin1String("tif") || suffix == QLatin1String("tiff");
    const bool layeredTiff = tiff && imageio::tiffCanKeepLayers(s->doc());
    const bool kept = layeredTiff && (!options || options->tiffLayers);
    if (layeredTiff && !kept) copy = true;
    const bool flattened = !kept && s->doc().layerCount() > 1;
    if (tiff && !notes.isEmpty()) copy = true;
    if (!copy) s->markSaved(path);
    addRecent(path);
    statusBar()->showMessage((flattened && tiff ? tr("Copie TIFF aplatie enregistrée.")
                              : flattened ? tr("Enregistré (image aplatie : ce format ne garde pas les calques).")
                              : copy  ? tr("Copie enregistrée.")
                                      : tr("Enregistré.")) +
                                 (notes.isEmpty() ? QString() : QLatin1Char(' ') + notes.join(QLatin1Char(' '))),
                             notes.isEmpty() ? 6000 : 10000);
    return true;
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
        if (path.isEmpty()) path = QFileDialog::getExistingDirectory(this, tr("Choisir un dossier pour les fichiers exportés"), QSettings().value(QStringLiteral("files/lastDir")).toString());
        if (path.isEmpty()) return false;
        QSet<QString> reserved;
        for (const Session::LayerAsset& a : assets) reserved.insert(a.name.toCaseFolded());
        for (const Session::LayerAsset& a : assets) {
            QString name = a.name;
            for (int n = 1; QFileInfo(QDir(path).filePath(name + QStringLiteral(".png"))).exists() || (n > 1 && reserved.contains(name.toCaseFolded())); ++n)
                name = QStringLiteral("%1-%2").arg(a.name).arg(n);
            QSaveFile out(QDir(path).filePath(name + QStringLiteral(".png")));
            QString error;
            const QByteArray bytes = encodeExport(a.image, e, nullptr, &error);
            if (bytes.isEmpty() || !out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit()) {
                QMessageBox::warning(this, tr("Exportation impossible"), tr("« %1 » n'a pas pu être exporté :\n%2").arg(QFileInfo(out.fileName()).fileName(), bytes.isEmpty() ? error : out.errorString()));
                return false;
            }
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
    }
    if (path.isEmpty()) {
        const QString dir = s->path().isEmpty() ? QSettings().value(QStringLiteral("files/lastDir")).toString() : QFileInfo(s->path()).path();
        path = QFileDialog::getSaveFileName(this, tr("Exportation rapide au format %1").arg(format), dir + QLatin1Char('/') + base + QLatin1Char('.') + e.format,
                                            QStringLiteral("%1 (*.%2)").arg(format, e.format));
        if (path.isEmpty()) return false;
        if (QFileInfo(path).suffix().isEmpty()) path += QLatin1Char('.') + e.format;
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

// Fichier › Enregistrer une copie : nom proposé « nom copie », comme dans Photoshop ; le document garde son fichier
bool MainWindow::saveACopy(CanvasWidget* canvas)
{
    if (!canvas) return false;
    Session* s = canvas->session();
    const QString dir = s->path().isEmpty() ? QSettings().value(QStringLiteral("files/lastDir")).toString() : QFileInfo(s->path()).path();
    const QString base = s->path().isEmpty() ? s->title() : QFileInfo(s->path()).completeBaseName();
    const QString own = QFileInfo(s->path()).suffix().toLower();
    const bool readOnlyAvif = own == QLatin1String("avif") && !img::canEncodeAvif();
    const QString suffix = s->path().isEmpty() || readOnlyAvif || (s->doc().layerCount() > 1 && !psdfiles::isSuffix(own)) ? QString::fromLatin1(kNativeSuffix) : own;
    // Les types de Personnaliser les formats de fichier de la boîte Enregistrer ; un format désactivé devient psd
    QString filter, wanted = suffix;
    const QStringList filters = saveformats::dialogFilters(wanted, &filter);
    const QString start = dir + QLatin1Char('/') + (prefs_.doNotAppendCopy ? base : tr("%1 copie").arg(base)) + QLatin1Char('.') + wanted;
    QString path = QFileDialog::getSaveFileName(this, tr("Enregistrer une copie"), start, filters.join(QStringLiteral(";;")), &filter);
    if (path.isEmpty()) return false;
    if (QFileInfo(path).suffix().isEmpty()) {
        const qsizetype star = filter.indexOf(QStringLiteral("*."));
        path += QLatin1Char('.') + filter.mid(star + 2).section(QRegularExpression(QStringLiteral("[ )]")), 0, 0);
    }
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
    const bool done = save() || wrote_;
    if (savedStep_) recorder::instead({*savedStep_});
    else if (!done) actionsPanel_->dropCommand(); // rien d'écrit : rien à refaire
    savedStep_.reset();
}

// Un fichier aplati qui perd les calques n'est qu'une copie. Le document modifiable reste à enregistrer.
static bool savesCopy(const Session* s, const QString& path, const imageio::WriteOptions& options)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == QLatin1String(kNativeSuffix)) return false;
    if (img::hasMockups(s->doc()) || psdLosesNested(s, path)) return true;
    if (psdfiles::isSuffix(suffix) || orafile::isSuffix(suffix)) return false;
    if ((suffix == QLatin1String("tif") || suffix == QLatin1String("tiff")) && imageio::tiffCanKeepLayers(s->doc()))
        return !options.tiffLayers;
    const QString own = QFileInfo(s->path()).suffix().toLower();
    if (own == QLatin1String(kNativeSuffix) || psdfiles::isSuffix(own) || orafile::isSuffix(own) || s->doc().layerCount() != 1) return true;
    const auto& l = s->doc().layer(0);
    return !l.hasPixels() || l.text || l.smart || !l.visible || l.opacity != 255 || l.fillOpacity != 255 || l.mask || l.vmask ||
           (l.style && !l.style->items.empty()) || l.blend != img::BlendMode::Normal || !l.advanced.isDefault() || l.clipped;
}

bool MainWindow::save(CanvasWidget* canvas, QString* failure)
{
    if (!canvas) return false;
    // Le contenu d'un objet dynamique (Modifier le contenu) : enregistrer met à jour l'objet
    if (canvas->session()->smartContentsId() != 0 && canvas->session()->path().isEmpty()) return commitSmartContents(canvas, failure);
    const QString path = canvas->session()->path();
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (path.isEmpty() || (suffix != QLatin1String(kNativeSuffix) && !psdfiles::isSuffix(suffix) && !orafile::isSuffix(suffix) && !imageio::writableSuffixes().contains(suffix)))
        return saveAs(canvas, failure);
    if (refuseMockupExport(canvas->session(), path, failure)) return false;
    if (psdLosesNested(canvas->session(), path)) {
        // Son propre fichier ne garderait pas tout : dire ce qui s'y perdrait, puis demander où enregistrer
        statusBar()->showMessage(tr("« %1 » ne peut pas tout garder de ce document : objets dynamiques emboîtés sur plus de 8 niveaux. "
                                    "Choisissez un format qui les garde, comme Imagine (.imagine), ou enregistrez une copie.")
                                     .arg(QFileInfo(path).fileName()),
                                 10000);
        return saveAs(canvas, failure);
    }
    // Une autre application a modifié le fichier depuis : demander d'abord, sauf pendant une action (PhotoCraft disk_change_prompt)
    if (canvas->session()->changedOnDisk() && !actionsPanel_->playing()) {
        const QPointer<CanvasWidget> asked(canvas);
        QMessageBox box(QMessageBox::Warning, tr("Fichier modifié"),
                        tr("« %1 » a été modifié par une autre application depuis que ce document l'a ouvert ou enregistré.").arg(QFileInfo(path).fileName()),
                        QMessageBox::Cancel, this);
        box.setObjectName(QStringLiteral("changedOnDisk"));
        box.setTextFormat(Qt::PlainText);
        box.setInformativeText(tr("Remplacez-le par ce document, ou annulez et choisissez Enregistrer sous pour garder les deux."));
        QPushButton* replace = box.addButton(tr("Remplacer"), QMessageBox::DestructiveRole);
        box.setDefaultButton(replace); // la réponse d'Entrée, comme dans PhotoCraft
        box.exec();
        if (box.clickedButton() != replace || !asked) return false;
    }
    // Le fichier du document lui-même demande aussi ses options (PhotoCraft save_flat_in_place, #2223, #3531)
    imageio::WriteOptions options;
    if (!askSaveOptions(canvas->session(), path, options)) return false;
    const QPointer<Session> session = canvas->session();
    const bool copy = savesCopy(session, path, options);
    return writeFile(canvas, path, copy, failure, &options) && !copy && session && !session->isModified();
}

bool MainWindow::saveAs(CanvasWidget* canvas, QString* failure)
{
    if (!canvas) return false;
    Session* s = canvas->session();
    // Format proposé : celui du fichier s'il garde tout le document, sinon le format à calques d'Imagine
    QString start = s->path();
    if (start.isEmpty()) start = QSettings().value(QStringLiteral("files/lastDir")).toString() + QLatin1Char('/') + s->title();
    const QFileInfo info(start);
    QString suffix = info.suffix().toLower();
    const bool layeredTiff = (suffix == QLatin1String("tif") || suffix == QLatin1String("tiff")) && imageio::tiffCanKeepLayers(s->doc());
    if (s->path().isEmpty() || img::rawSuffix(suffix.toStdString()) ||
        suffix == QLatin1String("heic") || suffix == QLatin1String("heif") || (suffix == QLatin1String("avif") && !img::canEncodeAvif()) ||
        (s->doc().layerCount() > 1 && !psdfiles::isSuffix(suffix) && !orafile::isSuffix(suffix) && !layeredTiff))
        suffix = QLatin1String(kNativeSuffix);
    if (img::hasMockups(s->doc())) suffix = QLatin1String(kNativeSuffix); // le seul format qui garde une maquette (PhotoCraft)
    if (psdLosesNested(s, QStringLiteral("x.") + suffix)) suffix = QLatin1String(kNativeSuffix);
    // Les types de Personnaliser les formats de fichier de la boîte Enregistrer ; un format désactivé devient psd
    QString filter;
    const QStringList filters = saveformats::dialogFilters(suffix, &filter);
    if (s->path().isEmpty()) start += QLatin1Char('.') + suffix;
    else start = info.path() + QLatin1Char('/') + info.completeBaseName() + QLatin1Char('.') + suffix;

    QString path = QFileDialog::getSaveFileName(this, tr("Enregistrer sous"), start, filters.join(QStringLiteral(";;")), &filter);
    if (path.isEmpty()) return false;
    if (QFileInfo(path).suffix().isEmpty()) {
        // Pas d'extension saisie : celle du format choisi dans la liste
        const qsizetype star = filter.indexOf(QStringLiteral("*."));
        path += QLatin1Char('.') + filter.mid(star + 2).section(QRegularExpression(QStringLiteral("[ )]")), 0, 0);
    }
    QSettings().setValue(QStringLiteral("files/lastDir"), QFileInfo(path).absolutePath());
    if (refuseMockupExport(s, path, failure)) return false;
    imageio::WriteOptions options; // Options JPEG, TIFF, Targa ou DDS d'abord (PhotoCraft save_to)
    if (!askSaveOptions(s, path, options)) return false;
    const QPointer<Session> session = s;
    const bool copy = savesCopy(s, path, options), named = QFileInfo(path).completeBaseName() == QFileInfo(s->title()).completeBaseName();
    if (!writeFile(canvas, path, copy, failure, &options)) return false;
    savedStep_ = saveStep(path, options, false, named);
    return !copy && session && !session->isModified();
}

void MainWindow::updateSaveAll()
{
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
    updateSaveAll();
    const QPointer<CanvasWidget> active = currentCanvas();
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
    for (const auto& doc : modified()) {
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
    if (active && area_->indexOf(active) >= 0) tabs_->setCurrentIndex(area_->indexOf(active));
    const auto remaining = modified();
    int saved = 0;
    for (const auto& doc : written)
        if (!doc || !remaining.contains(doc)) ++saved;
    QString report = remaining.isEmpty() ? tr("Documents enregistrés : %1").arg(saved)
                                         : tr("Documents enregistrés : %1. Non enregistrés : %2").arg(saved).arg(remaining.size());
    if (actionsPanel_->recording()) report += tr(". « Tout enregistrer » ne figure pas dans l'action en cours.");
    statusBar()->showMessage(report, 10000);
    if (!remaining.isEmpty()) {
        QStringList lines;
        for (const auto& doc : remaining) {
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

bool MainWindow::closeTab(int index)
{
    auto* canvas = canvasAt(index);
    if (!canvas) return true;
    if (canvas == currentCanvas() && !settlePerspectiveCrop(tr("Recadrer l'image avant de fermer ?"))) return false;
    if (!canvas->commitTransform()) return false;
    canvas->commitText();
    // Une autre vue du même document reste ouverte : fermer celle-ci ne perd rien
    for (int i = 0; i < area_->count(); ++i)
        if (CanvasWidget* twin = canvasAt(i); twin && twin != canvas && twin->session() == canvas->session()) {
            if (canvas->session()->parent() == canvas) canvas->session()->setParent(twin);
            Session* session = canvas->session();
            area_->removeDocument(index);
            for (CanvasWidget* view : viewsOf(session)) updateTabTitle(view); // numéros refaits ; aucun s'il n'en reste qu'une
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
    logHistory(tr("Fermer"), true);
    fireScriptEvent(QStringLiteral("closeDocument"));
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
        actionsPanel_->recordSettings({withContent ? img::atn::kGroupAndContents : img::atn::kGroupOnly});
    }
    s->removeLayer(withContent);
}

bool MainWindow::canPaint(Session* s)
{
    if (s->alphaTarget() >= 0) return true; // une couche alpha ou le mode Masque : le calque actif n'est pas touché (PhotoCraft edits_channel)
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
    if (layer && (layer->group || layer->adjustment || layer->filterLayer || layer->fill) && !s->editingMask()) {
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

// Composants de tracé dans le presse-papiers
static QByteArray writeComponents(const img::Path& path, const std::vector<int>& subs)
{
    QByteArray bytes;
    QDataStream out(&bytes, QIODevice::WriteOnly);
    out << quint32(subs.size());
    for (size_t n = 0; n < subs.size(); ++n) {
        const img::Subpath& s = path.subpaths[static_cast<size_t>(subs[n])];
        // Le premier composant d'un tracé combine toujours, quelle que soit l'opération inscrite
        out << s.closed << quint8(subs[n] == 0 || (n == 0 && s.op == img::PathOp::Join) ? img::PathOp::Combine : s.op) << quint32(s.knots.size());
        for (const img::Knot& k : s.knots) out << k.smooth << k.anchor.x << k.anchor.y << k.in.x << k.in.y << k.out.x << k.out.y;
    }
    return bytes;
}

static std::vector<img::Subpath> readComponents(const QByteArray& bytes)
{
    std::vector<img::Subpath> subs;
    QDataStream in(bytes);
    quint32 count = 0;
    in >> count;
    for (quint32 n = 0; n < count && in.status() == QDataStream::Ok; ++n) {
        img::Subpath s;
        quint8 op = 0;
        quint32 knots = 0;
        in >> s.closed >> op >> knots;
        s.op = static_cast<img::PathOp>(std::min<quint8>(op, quint8(img::PathOp::Join)));
        for (quint32 i = 0; i < knots && in.status() == QDataStream::Ok; ++i) {
            img::Knot k;
            in >> k.smooth >> k.anchor.x >> k.anchor.y >> k.in.x >> k.in.y >> k.out.x >> k.out.y;
            s.knots.push_back(k);
        }
        if (in.status() == QDataStream::Ok && !s.knots.empty()) subs.push_back(std::move(s));
    }
    return subs;
}

// Les composants choisis, quand un outil de sélection de tracé les montre
static std::vector<int> chosenComponents(const CanvasWidget* c, Tool tool)
{
    return c && (tool == Tool::PathSelection || tool == Tool::DirectSelection) ? c->selectedComponents() : std::vector<int>();
}

// Valeurs exactes et document source de la dernière copie, communs aux fenêtres d'Imagine.
struct ExactClip {
    img::PixelClip pixels;
    QPointer<Session> source;
    int id = 0;
};
static ExactClip& exactClip()
{
    static ExactClip clip;
    return clip;
}
// Dessin SVG du presse-papiers, quand il n'y a pas d'image : le format natif, sinon un texte qui commence par « < »
// (PhotoCraft #21018), dans la limite de 16 Mio ; un pixel par unité
constexpr qsizetype kMaxClipboardSvg = 16 * 1024 * 1024;
static QByteArray clipboardSvgText(const QMimeData* data)
{
    if (!data || !data->hasText()) return {};
    QByteArray text = data->text().toUtf8();
    if (text.startsWith("\xEF\xBB\xBF")) text.remove(0, 3);
    text = text.trimmed();
    return text.size() <= kMaxClipboardSvg && text.startsWith('<') && text.contains("<svg") ? text : QByteArray();
}
static bool clipboardHasImage(const QMimeData* data)
{
    return data && (data->hasImage() || data->hasFormat(QStringLiteral("image/svg+xml")) || !clipboardSvgText(data).isEmpty());
}
static QImage clipboardImage(const QMimeData* data)
{
    if (!data) return {};
    if (data->hasImage())
        if (const QImage image = QApplication::clipboard()->image(); !image.isNull()) return image;
    const auto drawn = [](const QByteArray& svg) -> QImage {
        QSvgRenderer renderer;
        if (svg.isEmpty() || svg.size() > kMaxClipboardSvg || !renderer.load(svg)) return {};
        const QSize size = renderer.defaultSize();
        if (size.width() < 1 || size.height() < 1 || size.width() > 30000 || size.height() > 30000 || qint64(size.width()) * size.height() > 300'000'000) return {};
        QImage image(size, QImage::Format_RGBA8888_Premultiplied);
        if (image.isNull()) return {};
        image.fill(Qt::transparent);
        QPainter p(&image);
        renderer.render(&p);
        return image;
    };
    const QImage native = drawn(data->data(QStringLiteral("image/svg+xml")));
    return native.isNull() ? drawn(clipboardSvgText(data)) : native; // un SVG natif illisible laisse la place au texte
}
static QByteArray clipTag() { return QByteArray::number(QCoreApplication::applicationPid()) + '-' + QByteArray::number(exactClip().id); }

void MainWindow::copy(bool merged)
{
    Session* s = currentSession();
    if (!s) return;
    if (const std::vector<int> subs = chosenComponents(currentCanvas(), tools_.tool); !merged && !subs.empty()) {
        auto* data = new QMimeData; // des composants de tracé choisis : eux, pas les pixels (PhotoCraft)
        data->setData(QLatin1String(kPathMime), writeComponents(*s->pathAt(s->activePath()), subs));
        QApplication::clipboard()->setMimeData(data);
        return;
    }
    QPoint origin;
    const QImage image = s->copyImage(merged, &origin);
    if (image.isNull()) return;
    // L'image (alpha droit, pour les autres logiciels) et sa position, que seul Imagine relit
    auto* data = new QMimeData;
    data->setImageData(image.convertToFormat(QImage::Format_ARGB32));
    // Le troisième nombre dit quelles valeurs exactes vont avec l'image, si le presse-papiers n'a pas changé depuis
    exactClip() = {s->copyExact(merged, QRect(origin, image.size())), s, exactClip().id + 1};
    data->setData(QLatin1String(kOriginMime), QByteArray::number(origin.x()) + ' ' + QByteArray::number(origin.y()) + ' ' + clipTag());
    QApplication::clipboard()->setMimeData(data);
}

// Ctrl+V sans document ouvert : une image du presse-papiers devient un document à un calque (PhotoCraft)
bool MainWindow::pasteAsDocument()
{
    const QMimeData* data = QApplication::clipboard()->mimeData();
    const QImage image = clipboardImage(data);
    if (image.isNull()) return false;
    img::Document doc = Session::documentFromImage(image);
    doc.light = newDocumentLight();
    doc.layer(0).background = false;
    doc.layer(0).name = tr("Calque 1").toStdString();
    // Copie faite dans Imagine : le mode, la profondeur et les valeurs exactes du document d'origine
    const QList<QByteArray> origin = data->data(QLatin1String(kOriginMime)).split(' ');
    const img::PixelClip& exact = exactClip().pixels;
    if (origin.size() == 3 && origin[2] == clipTag() && !exact.empty())
        if (const auto own = exact.plane.pixels.color()) {
            using enum img::ColorMode;
            const auto mode = own->format.mode;
            if (mode == Rgb || mode == Grayscale || mode == Cmyk || mode == Lab) {
                doc.color = *own;
                img::pastePixels(doc.layer(0), doc.color, exact);
            }
        }
    auto* session = new Session(std::move(doc), tr("Nouveau"));
    session->setUntitledName(tr("Sans titre %1").arg(++untitledCounter_));
    session->setUnsaved(true);
    addCanvas(session);
    return true;
}

void MainWindow::cut()
{
    Session* s = currentSession();
    if (!s || currentCanvas()->isStroking() || !canPaint(s)) return;
    copy(false);
    s->clearSelected(tr("Couper"), s->docColor(toToolColor(tools_.background)));
}

void MainWindow::paste(bool inPlace, int into)
{
    CanvasWidget* c = currentCanvas();
    if (!c || c->isStroking()) return;
    if (c->isEditingText()) return c->pasteStyledText();
    Session* s = c->session();
    if (const QMimeData* m = QApplication::clipboard()->mimeData(); m && into == 0 && m->hasFormat(QLatin1String(kPathMime))) {
        const std::vector<img::Subpath> subs = readComponents(m->data(QLatin1String(kPathMime)));
        if (const int first = s->pasteComponents(subs); first >= 0) c->selectComponents(first, static_cast<int>(subs.size()));
        else if (!subs.empty()) statusBar()->showMessage(tr("Le tracé du calque actif est verrouillé ou masqué."), 4000);
        return;
    }
    const QMimeData* data = QApplication::clipboard()->mimeData();
    const QImage image = clipboardImage(data);
    if (image.isNull()) return;
    const QList<QByteArray> origin = data ? data->data(QLatin1String(kOriginMime)).split(' ') : QList<QByteArray>();
    const bool own = origin.size() == 3 && origin[2] == clipTag();
    Session::PastePlacement placement;
    placement.view = QRectF(c->toDoc({}), c->toDoc(QPointF(c->width(), c->height())));
    if (own || (inPlace && origin.size() >= 2)) placement.origin = QPoint(origin[0].toInt(), origin[1].toInt());
    placement.sameDocument = own && exactClip().source == s;
    placement.inPlace = inPlace;
    s->pasteImage(image, placement, into, own ? &exactClip().pixels : nullptr);
}

// Calque › Cache › Décontamination des couleurs… (PhotoCraft) : Quantité et Rayon, avec aperçu ; la sélection n'y
// change rien, l'alpha du calque mène la décontamination
void MainWindow::colorDecontaminate()
{
    Session* s = idleSession();
    if (!s || !s->canMatte()) return;
    static int lastAmount = 100, lastRadius = 4;
    QDialog dlg(this);
    dlg.setObjectName(QStringLiteral("colorDecontaminateDialog"));
    dlg.setWindowTitle(tr("Décontamination des couleurs"));
    auto* form = new QFormLayout(&dlg);
    auto* amount = new QSpinBox;
    amount->setObjectName(QStringLiteral("decontaminateAmount"));
    amount->setRange(0, 100);
    amount->setSuffix(tr(" %"));
    amount->setValue(lastAmount);
    auto* radius = new QSpinBox;
    radius->setObjectName(QStringLiteral("decontaminateRadius"));
    radius->setRange(1, 100);
    radius->setSuffix(tr(" px"));
    radius->setValue(lastRadius);
    auto* preview = new QCheckBox(tr("Aperçu"));
    preview->setChecked(true);
    form->addRow(tr("Quantité :"), amount);
    form->addRow(tr("Rayon :"), radius);
    form->addRow(preview);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(box);
    const auto filter = [&]() -> Session::Filter {
        const float a = static_cast<float>(amount->value()), r = static_cast<float>(radius->value());
        return [a, r](img::Plane& plane, const img::Rect&, const img::Mask&) { return img::colorDecontaminate(plane, r, a); };
    };
    const auto update = [&] {
        if (preview->isChecked()) s->previewFilter(filter());
        else s->hidePreview();
    };
    connect(amount, &QSpinBox::valueChanged, &dlg, update);
    connect(radius, &QSpinBox::valueChanged, &dlg, update);
    connect(preview, &QCheckBox::toggled, &dlg, update);
    update();
    const bool ok = dlg.exec() == QDialog::Accepted;
    if (ok) {
        lastAmount = amount->value();
        lastRadius = radius->value();
        s->previewFilter(filter());
    }
    s->endPreview(ok, tr("Décontamination des couleurs"));
}

void MainWindow::selectAndMask(bool needsSelection, std::optional<bool> targetMask)
{
    Session* s = idleSession();
    // Il faut un calque actif ; le menu demande aussi une sélection ou un masque de fusion
    if (!s || !s->doc().activeLayer() || (needsSelection && !s->canSelectAndMask())) return;
    Session::RefineEdgeOptions o;
    // Un masque de fusion ciblé est ce qui est amélioré
    if (!runSelectMask(this, s, targetMask.value_or(s->editingMask()), &o)) return;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    std::optional<img::Document> doc;
    s->selectAndMask(o, &doc);
    QApplication::restoreOverrideCursor();
    if (doc) {
        auto* session = new Session(std::move(*doc), tr("Sélectionner et masquer"));
        addCanvas(session);
    }
}

void MainWindow::layerVia(bool cut)
{
    Session* s = idleSession();
    if (!s) return;
    if (!s->layerVia(cut, s->docColor(toRgba8(tools_.background))) && (s->doc().hasSelection() || cut))
        QMessageBox::warning(this, QStringLiteral("Imagine"), tr("Impossible d'exécuter la commande : la zone sélectionnée est vide."));
}

void MainWindow::fillWith(const QColor& color)
{
    Session* s = currentSession();
    if (!s || currentCanvas()->isStroking() || !canPaint(s)) return;
    s->fill(s->docColor(toToolColor(color)), {}, tr("Remplir"));
}

// Edition › Remplir : contenu, mode, opacité, « Conserver les zones transparentes », comme dans Photoshop.
// Commandes du panneau Tracés (boutons, menu du panneau, double-clic)
void MainWindow::pathAction(PathsPanel::Action action, bool dialog, const std::vector<int>& subs)
{
    using A = PathsPanel::Action;
    Session* s = idleSession();
    if (!s) return;
    const int index = s->activePath();
    const auto* named = index >= 0 ? &s->paths()[static_cast<size_t>(index)] : nullptr;
    using Op = img::atn::Op;
    // Une partie du tracé seulement (menu de l'outil) n'a pas d'étape
    const auto record = [&subs](const Op& op) { if (subs.empty()) recorder::add(op); };
    switch (action) {
    case A::New: {
        QString name = s->nextPathName();
        if (dialog) {
            const auto chosen = askPathName(this, tr("Nouveau tracé"), name);
            if (!chosen) return;
            name = *chosen;
        }
        s->newPath(name);
        record({.kind = Op::Kind::NewPath, .text = name.toStdString()});
        break;
    }
    case A::Rename: {
        if (!named) return;
        if (named->work) {
            // Double-clic sur le tracé de travail : « Enregistrer le tracé »
            if (const auto name = askPathName(this, tr("Enregistrer le tracé"), s->nextPathName())) {
                s->savePath(index, *name);
                record({.kind = Op::Kind::SavePath, .text = name->toStdString()});
            }
        } else if (const auto name = askPathName(this, tr("Nom du tracé"), QString::fromStdString(named->name))) {
            s->renamePath(index, *name);
            record({.kind = Op::Kind::RenamePath, .text = name->toStdString()});
        }
        break;
    }
    case A::Duplicate:
        if (!named) return;
        if (const auto name = askPathName(this, tr("Dupliquer le tracé"), QString::fromStdString(named->name) + tr(" copie"))) {
            const int copy = s->duplicatePath(index);
            s->renamePath(copy, *name);
            record({.kind = Op::Kind::DuplicatePath, .text = name->toStdString()});
        }
        break;
    case A::Delete:
        if (!named) return;
        s->deletePath(index);
        record({.kind = Op::Kind::DeletePath});
        break;
    case A::Clipping: {
        // Les tracés enregistrés ; le tracé de détourage, sinon le tracé choisi, est montré d'abord
        QStringList names;
        std::vector<int> indices;
        int chosen = -1;
        double flatness = 0;
        for (int i = 0; i < static_cast<int>(s->paths().size()); ++i) {
            const img::NamedPath& p = s->paths()[static_cast<size_t>(i)];
            if (p.work) continue;
            if (p.clipping) chosen = static_cast<int>(names.size()), flatness = p.flatness;
            names << QString::fromStdString(p.name);
            indices.push_back(i);
        }
        if (names.isEmpty()) return;
        if (chosen < 0)
            if (const auto it = std::find(indices.begin(), indices.end(), index); it != indices.end()) chosen = static_cast<int>(it - indices.begin());
        const auto c = askClippingPath(this, names, chosen, flatness);
        if (!c) return;
        const int to = c->index >= 0 ? indices[static_cast<size_t>(c->index)] : -1;
        if (s->setClippingPath(to, c->flatness)) record({.kind = Op::Kind::ClippingPath, .v = {c->flatness}, .text = to >= 0 ? s->paths()[static_cast<size_t>(to)].name : std::string()});
        break;
    }
    case A::Symmetry: {
        // « Créer un tracé de symétrie » : le tracé devient la symétrie de peinture, ses points reflétés par rapport à
        // son segment le plus proche (PhotoCraft paint.symmetryFromPath)
        // ou le tracé du calque de forme ou du masque vectoriel actif
        QString why;
        if (!s->makeSymmetryPath(index, &why) && !why.isEmpty()) QMessageBox::information(this, tr("Imagine"), why);
        break;
    }
    case A::SymmetryOff: chooseSymmetry(-1); break;
    case A::Selection: {
        if (!s->pathAt(index)) return;
        PathSelectionChoice c{0, true, img::Mask::Op::Replace};
        if (dialog) {
            const auto chosen = askPathSelection(this, pathSelection_, s->doc().hasSelection());
            if (!chosen) return;
            c = pathSelection_ = *chosen;
        }
        if (s->selectionFromPath(index, c.feather, c.antialias, c.op)) record({.kind = Op::Kind::PathSelection, .v = {double(c.op), double(c.feather), double(c.antialias)}});
        break;
    }
    case A::Fill: {
        if (!s->pathAt(index) || !canPaint(s)) return;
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
        if (!s->fillPath(index, toToolColor(color), o, c.feather, c.antialias, pattern, subs)) return;
        char content = 'f';
        std::string text;
        switch (c.contents) {
        case PathFillChoice::Background: content = 'b'; break;
        case PathFillChoice::Custom:
            content = 'c';
            text = img::atn::colorText({color.redF(), color.greenF(), color.blueF()});
            break;
        case PathFillChoice::Pattern:
            content = 'p';
            text = pattern->name;
            break;
        case PathFillChoice::Black: content = 'k'; break;
        case PathFillChoice::Gray: content = 'g'; break;
        case PathFillChoice::White: content = 'w'; break;
        default: break;
        }
        record({.kind = Op::Kind::FillPath, .v = {double(content), double(c.opacity), double(c.mode), double(c.preserve), double(c.feather), double(c.antialias)}, .text = text});
        break;
    }
    case A::Stroke: {
        if (!s->pathAt(index) || !canPaint(s)) return;
        PathStrokeChoice c; // le bouton du panneau utilise toujours le Pinceau, Alt + clic ouvre le choix de l’outil
        if (dialog) {
            const auto chosen = askPathStroke(this, pathStroke_);
            if (!chosen) return;
            c = pathStroke_ = *chosen;
        }
        if (auto* canvas = currentCanvas(); canvas && canvas->strokePath(s->pathForPainting(index, subs), c.tool, c.simulatePressure))
            record({.kind = Op::Kind::StrokePath, .v = {double(c.tool), double(c.simulatePressure)}});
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
        if (s->workPathFromSelection(tolerance)) record({.kind = Op::Kind::WorkPath, .v = {tolerance}});
        break;
    }
    case A::Mask: break; // pas encore fait : les masques vectoriels
    }
}

int MainWindow::exportLayers(Session* s, const QString& dir, const QString& prefix, const QString& format, bool visibleOnly, bool trim, bool icc, int jpegQuality,
                             img::TiffCompression tiff, fileexport::Options options)
{
    int written = 0;
    for (const Session::LayerFile& f : s->layerFileNames(prefix, visibleOnly)) {
        if (s->doc().layer(f.layer).adjustment) continue; // un calque de réglage n'a pas de pixels à lui (PhotoCraft)
        if (format == QLatin1String("psd")) { // le calque lui-même, dans ses groupes (PhotoCraft)
            const auto one = psdfiles::layerDocument(s->doc(), f.layer, trim);
            if (!one) continue;
            QString why;
            if (!psdfiles::write(dir + QLatin1Char('/') + f.name + QStringLiteral(".psd"), *one, why)) {
                QMessageBox::warning(this, tr("Exportation impossible"), tr("« %1 » n'a pas pu être exporté :\n%2").arg(f.name, why));
                return -1;
            }
            ++written;
            continue;
        }
        QImage image = s->renderLayerAlone(f.layer, trim);
        if (image.isNull()) continue; // calque vide, rogné à rien
        if (format == QLatin1String("pdf")) {
            // Le calque seul ; un texte ou une forme simple y reste en vecteurs
            img::Document one = s->doc();
            img::Layer l = one.layer(f.layer);
            if (!trim && (l.text || l.shape)) {
                l.depth = 0;
                l.visible = true;
                l.clipped = false;
                one.restore({std::move(l)}, 0, one.selection());
            } else {
                one = Session::documentFromImage(image);
                one.resolution = s->doc().resolution;
            }
            const PdfSaveResult pdf = documentToPdf(one);
            QFile out(dir + QLatin1Char('/') + f.name + QStringLiteral(".pdf"));
            if (pdf.bytes.isEmpty() || !out.open(QIODevice::WriteOnly) || out.write(pdf.bytes) != pdf.bytes.size()) {
                QMessageBox::warning(this, tr("Exportation impossible"),
                                     tr("« %1 » n'a pas pu être exporté :\n%2").arg(f.name, pdf.bytes.isEmpty() ? pdf.error : out.errorString()));
                return -1;
            }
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
        }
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

namespace {

// Les rangs changent quand un onglet, un calque ou une couche disparaît. Retrouver la source par son identité.
struct ChannelChoice {
    QPointer<Session> document;
    uint64_t layer = 0;
    int channel = -1;
    QString name;

    void remember(Session* src, const QComboBox* layers, const QComboBox* channels)
    {
        document = src;
        const int index = layers->currentData().toInt();
        layer = index < 0 ? 0 : src->doc().layer(index).uid;
        channel = channels->currentData().toInt();
        name = channels->currentText();
    }

    void restoreLayer(QComboBox* layers) const
    {
        if (!document || !layer) return;
        for (int i = 0; i < layers->count(); ++i) {
            const int index = layers->itemData(i).toInt();
            if (index >= 0 && document->doc().layer(index).uid == layer) {
                layers->setCurrentIndex(i);
                return;
            }
        }
    }

    void restoreChannel(QComboBox* channels) const
    {
        const int index = channels->findData(channel);
        if (index >= 0 && (channel < img::kSourceAlpha || channels->itemText(index) == name)) {
            channels->setCurrentIndex(index);
            return;
        }
        if (channel < img::kSourceAlpha) return;
        for (int i = 0; i < channels->count(); ++i)
            if (channels->itemData(i).toInt() >= img::kSourceAlpha && channels->itemText(i) == name) {
                channels->setCurrentIndex(i);
                return;
            }
    }
};

// Dans Appliquer une image, chaque document garde des choix distincts pour la source et le masque (#23604).
struct SourceChoices {
    QPointer<Session> current;
    std::vector<ChannelChoice> rows;

    ChannelChoice& select(Session* src)
    {
        current = src;
        for (auto& row : rows)
            if (row.document == src) return row;
        auto& row = rows.emplace_back();
        row.document = src;
        return row;
    }

    void remember(const QComboBox* layers, const QComboBox* channels)
    {
        std::erase_if(rows, [](const auto& row) { return !row.document; });
        for (auto& row : rows)
            if (row.document == current) row.remember(current, layers, channels);
    }
};

struct ApplyImageMemory {
    QPointer<Session> target;
    SourceChoices source, mask;
    int mode = static_cast<int>(img::BlendMode::Multiply), opacity = 100, offset = 0;
    double scale = 1;
    bool invert = false, preserve = false, masked = false, invertMask = false;
};

// Groupe « Masque… » d'Appliquer une image et d'Opérations : une case, puis Source, Calque, Couche et Inverser ; la
// couche choisie dose l'effet
struct ChannelMaskGroup {
    std::vector<Session*> sources;
    SourceChoices choices;
    bool calculations = false;
    QCheckBox *on = nullptr, *invert = nullptr;
    QComboBox *document = nullptr, *layer = nullptr, *channel = nullptr;
    QWidget* box = nullptr;

    void build(QFormLayout* form, const std::vector<Session*>& docs, const std::function<void()>& changed, Session* calculationsTarget,
               const ApplyImageMemory* last = nullptr)
    {
        calculations = calculationsTarget != nullptr;
        on = new QCheckBox(MainWindow::tr("Masque…"));
        on->setObjectName(QStringLiteral("channelMask"));
        box = new QWidget;
        auto* rows = new QFormLayout(box);
        rows->setContentsMargins(0, 0, 0, 0);
        document = new QComboBox;
        document->setObjectName(QStringLiteral("channelMaskSource"));
        // Les deux sources d’Opérations peuvent avoir une autre profondeur, son masque doit avoir celle de la cible.
        for (Session* src : docs) {
            if (calculations && src->doc().color.format.sample != calculationsTarget->doc().color.format.sample) continue;
            sources.push_back(src);
            document->addItem(src->title());
            if (src == calculationsTarget || (last && last->mask.current == src)) document->setCurrentIndex(document->count() - 1);
        }
        layer = new QComboBox;
        layer->setObjectName(QStringLiteral("channelMaskLayer"));
        channel = new QComboBox;
        channel->setObjectName(QStringLiteral("channelMaskChannel"));
        // Une autre source peut ajouter « Sélection » ou des couches alpha après l’ouverture.
        channel->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        channel->setMinimumContentsLength(12);
        invert = new QCheckBox(MainWindow::tr("Inverser"));
        invert->setObjectName(QStringLiteral("channelMaskInvert"));
        auto* channelRow = new QHBoxLayout;
        channelRow->addWidget(channel, 1);
        channelRow->addWidget(invert);
        rows->addRow(MainWindow::tr("Source :"), document);
        rows->addRow(MainWindow::tr("Calque :"), layer);
        rows->addRow(MainWindow::tr("Couche :"), channelRow);
        if (last) {
            choices = last->mask;
            on->setChecked(last->masked);
            invert->setChecked(last->invertMask);
        }
        form->addRow(QString(), on);
        form->addRow(QString(), box);
        box->setHidden(!on->isChecked());
        refill();
        QObject::connect(on, &QCheckBox::toggled, box, [this, changed](bool shown) {
            box->setVisible(shown);
            changed();
        });
        QObject::connect(document, &QComboBox::currentIndexChanged, box, [this, changed] {
            choices.remember(layer, channel);
            refill();
            changed();
        });
        for (QComboBox* c : {layer, channel}) QObject::connect(c, &QComboBox::currentIndexChanged, box, changed);
        QObject::connect(invert, &QCheckBox::toggled, box, changed);
    }
    void refill()
    {
        const QSignalBlocker a(layer), b(channel);
        layer->clear();
        channel->clear();
        Session* src = sources[static_cast<size_t>(std::max(0, document->currentIndex()))];
        const auto& saved = choices.select(src);
        const img::Document& d = src->doc();
        if (calculations || d.layerCount() != 1 || !d.layer(0).hasPixels()) layer->addItem(MainWindow::tr("Fusionné"), -1);
        for (int i = d.layerCount() - 1; i >= 0; --i)
            if (d.layer(i).hasPixels()) layer->addItem(QString::fromStdString(d.layer(i).name), i);
        fillSourceChannels(channel, d, -1, SourceList::Weight); // pas de Transparence ici (PhotoCraft)
        if (d.hasSelection()) channel->addItem(MainWindow::tr("Sélection"), img::kSourceSelection);
        // Opérations privilégie la première couche alpha, les deux commandes la première couleur à défaut.
        const int first = channel->findData(calculations && !d.channels.empty() ? img::kSourceAlpha : 1);
        if (first >= 0) channel->setCurrentIndex(first);
        saved.restoreLayer(layer);
        saved.restoreChannel(channel);
    }
    // La couche choisie (0 à 1), ou rien si la case est décochée
    std::shared_ptr<const std::vector<float>> plane() const
    {
        if (!on->isChecked()) return nullptr;
        const Session* src = sources[static_cast<size_t>(std::max(0, document->currentIndex()))];
        return std::make_shared<const std::vector<float>>(img::grayPlane(src->doc(), layer->currentData().toInt(), channel->currentData().toInt(), invert->isChecked()));
    }
};

} // namespace

void MainWindow::applyImageDialog()
{
    Session* s = idleSession();
    if (!s || !canPaint(s) || !s->paintTarget()) return;
    auto last = property("applyImage").value<ApplyImageMemory>();
    const bool gray = s->grayTarget(); // masque de fusion ou couche alpha : une seule couche
    // Les sources : les documents ouverts de la même taille et de la même profondeur (comme dans Photoshop)
    const img::PixelFormat format = s->doc().color.format;
    std::vector<Session*> sources;
    for (int k = 0; k < tabs_->count(); ++k)
        if (auto* c = canvasAt(k); c && c->session()->docRect().size() == s->docRect().size() && c->session()->doc().color.format.sample == format.sample &&
            std::find(sources.begin(), sources.end(), c->session()) == sources.end())
            sources.push_back(c->session());
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Appliquer une image"));
    auto* root = new QVBoxLayout(&dlg);
    auto* sourceBox = new QGroupBox(tr("Source"));
    auto* sourceForm = new QFormLayout(sourceBox);
    auto* document = new QComboBox;
    document->setObjectName(QStringLiteral("applySource"));
    for (Session* src : sources) document->addItem(src->title());
    // Seule la même cible retrouve son document source, à condition qu'il soit toujours compatible.
    auto active = std::find(sources.begin(), sources.end(), last.source.current.data());
    if (last.target != s || active == sources.end()) active = std::find(sources.begin(), sources.end(), s);
    document->setCurrentIndex(static_cast<int>(active - sources.begin()));
    auto* layer = new QComboBox;
    layer->setObjectName(QStringLiteral("applyLayer"));
    auto* channel = new QComboBox;
    channel->setObjectName(QStringLiteral("applyChannel"));
    auto* invert = new QCheckBox(tr("Inverser"));
    invert->setObjectName(QStringLiteral("applyInvert"));
    const auto fillChannels = [&] {
        fillSourceChannels(channel, sources[static_cast<size_t>(std::max(0, document->currentIndex()))]->doc(), layer->currentData().toInt(), SourceList::Image);
    };
    const auto fillLayers = [&] {
        const QSignalBlocker a(layer), b(channel);
        layer->clear();
        channel->clear();
        Session* src = sources[static_cast<size_t>(std::max(0, document->currentIndex()))];
        layer->addItem(tr("Fusionné"), -1);
        for (int i = src->doc().layerCount() - 1; i >= 0; --i)
            if (src->doc().layer(i).hasPixels()) layer->addItem(QString::fromStdString(src->doc().layer(i).name), i);
        const auto& saved = last.source.select(src);
        saved.restoreLayer(layer);
        fillChannels();
        saved.restoreChannel(channel);
    };
    fillLayers();
    connect(layer, &QComboBox::currentIndexChanged, &dlg, fillChannels); // avant l'aperçu, branché plus bas
    sourceForm->addRow(tr("Source :"), document);
    sourceForm->addRow(tr("Calque :"), layer);
    auto* channelRow = new QHBoxLayout;
    channelRow->addWidget(channel, 1);
    channelRow->addWidget(invert);
    sourceForm->addRow(tr("Couche :"), channelRow);
    const QString targetName = s->alphaTarget() >= 0 ? QString::fromStdString(s->doc().channels[static_cast<size_t>(s->alphaTarget())].name)
                               : gray               ? tr("%1, masque de fusion").arg(QString::fromStdString(s->doc().activeLayer()->name))
                                                    : QStringLiteral("%1, %2").arg(QString::fromStdString(s->doc().activeLayer()->name), compositeChannelName(format.mode));
    auto* target = new QLabel(QStringLiteral("%1 (%2)").arg(s->title(), targetName));
    auto* blendBox = new QGroupBox;
    auto* blendForm = new QFormLayout(blendBox);
    auto* mode = new QComboBox;
    mode->setObjectName(QStringLiteral("applyMode"));
    fillBlendModes(mode);
    // Pas de Fondu ni de modes de couleur ; Ajout et Soustraction après Mélange maximal, comme dans Photoshop. Couleur plus
    // foncée et plus claire comparent des pixels RVB : ni en CMJN ni en Lab, sauf sur une seule couche (PhotoCraft)
    const bool wholeTarget = !gray && s->allColorsTargeted();
    const bool wholeRefused = wholeTarget && format.colors() > 1 && format.mode != img::ColorMode::Rgb;
    for (int k = mode->count() - 1; k >= 0; --k) {
        const QVariant d = mode->itemData(k);
        if (!d.isValid()) continue;
        const auto m = static_cast<img::BlendMode>(d.toInt());
        if (m == img::BlendMode::Dissolve || m == img::BlendMode::Hue || m == img::BlendMode::Saturation || m == img::BlendMode::Color ||
            m == img::BlendMode::Luminosity ||
            ((m == img::BlendMode::DarkerColor || m == img::BlendMode::LighterColor) && wholeRefused))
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
    preserve->setObjectName(QStringLiteral("applyPreserve"));
    const bool single = !s->allColorsTargeted() && std::has_single_bit(s->colorTarget());
    preserve->setEnabled(!gray && !s->doc().activeLayer()->background && !single);
    preserve->setChecked(preserve->isEnabled() && (last.preserve || s->doc().activeLayer()->transparencyLocked()));
    std::function<void()> update;
    ChannelMaskGroup mask;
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
    mask.build(blendForm, sources, [&update] { update(); }, nullptr, &last);
    auto* previewBox = new QCheckBox(tr("Aperçu"));
    previewBox->setChecked(true);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    root->addWidget(sourceBox);
    root->addWidget(blendBox);
    root->addWidget(previewBox);
    root->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    invert->setChecked(last.invert);
    if (const int i = mode->findData(last.mode); i >= 0) mode->setCurrentIndex(i);
    opacity->setValue(last.opacity);
    scale->setValue(last.scale);
    offset->setValue(last.offset);
    const auto blending = [&] {
        img::ApplyBlend b;
        const int d = mode->currentData().toInt();
        b.kind = d == 1000 ? img::ApplyBlend::Kind::Add : d == 1001 ? img::ApplyBlend::Kind::Subtract : img::ApplyBlend::Kind::Mode;
        if (d < 1000) b.mode = static_cast<img::BlendMode>(d);
        b.scale = static_cast<float>(scale->value());
        b.offset = static_cast<float>(offset->value());
        return b;
    };
    std::shared_ptr<const img::SourcePlanes> source;
    std::optional<std::tuple<const Session*, int, int, bool>> read;
    const auto filter = [&]() -> Session::Filter {
        const Session* src = sources[static_cast<size_t>(std::max(0, document->currentIndex()))];
        // L'aperçu change le calque, qui peut être sa propre source : elle se lit sans lui, une fois par choix
        const std::tuple key{src, layer->currentData().toInt(), channel->currentData().toInt(), invert->isChecked()};
        if (!read || *read != key) {
            s->hidePreview();
            const auto& [from, l, c, inverted] = key;
            source = std::make_shared<const img::SourcePlanes>(gray ? img::SourcePlanes{img::ColorMode::Grayscale, false, {img::maskSource(from->doc(), l, c, inverted)}}
                                                                    : img::sourcePlanes(from->doc(), l, c, inverted));
            read = key;
        }
        img::ApplyBlend b = blending();
        if (!wholeTarget && b.mode == img::BlendMode::DarkerColor) b.mode = img::BlendMode::Darken;
        if (!wholeTarget && b.mode == img::BlendMode::LighterColor) b.mode = img::BlendMode::Lighten;
        const float op = static_cast<float>(opacity->value()) / 100.0f;
        if (mask.on->isChecked()) s->hidePreview(); // la couche du masque aussi
        const auto weight = mask.plane();
        const bool keep = gray || preserve->isChecked() || s->doc().activeLayer()->transparencyLocked() || s->doc().activeLayer()->background;
        const int w = s->doc().width();
        if (gray) {
            auto planes = std::make_shared<std::vector<std::array<float, 3>>>(source->planes[0].size());
            for (size_t i = 0; i < planes->size(); ++i) (*planes)[i].fill(source->planes[0][i]);
            return [planes, b, op, keep, w, ink = s->spotTarget(), weight](img::Plane& plane, const img::Rect& area, const img::Mask& sel) {
                return img::applyImage(plane, area, sel, *planes, w, b, op, keep, weight.get(), true, ink);
            };
        }
        return [planes = source, color = s->doc().color, b, op, keep, w, weight](img::Plane& plane, const img::Rect& area, const img::Mask& sel) {
            return img::applyImage(plane, color, area, sel, *planes, w, b, op, keep, weight.get());
        };
    };
    update = [&] {
        const bool addSub = mode->currentData().toInt() >= 1000;
        for (QWidget* widget : std::initializer_list<QWidget*>{scaleLabel, scale, offsetLabel, offset}) widget->setVisible(addSub);
        if (previewBox->isChecked()) s->previewFilter(filter());
        else s->hidePreview();
    };
    connect(document, &QComboBox::currentIndexChanged, &dlg, [&] {
        last.source.remember(layer, channel);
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
        last.target = s;
        last.source.remember(layer, channel);
        mask.choices.remember(mask.layer, mask.channel);
        last.mask = std::move(mask.choices);
        last.masked = mask.on->isChecked();
        last.invertMask = mask.invert->isChecked();
        last.invert = invert->isChecked();
        last.mode = mode->currentData().toInt();
        last.opacity = opacity->value();
        last.scale = scale->value();
        last.offset = offset->value();
        if (preserve->isEnabled()) last.preserve = preserve->isChecked();
        setProperty("applyImage", QVariant::fromValue(last));
    } else {
        s->endPreview(false, QString());
    }
}

namespace {

// Les réglages validés suivent le document ouvert. Les indices d’onglet, de calque et de couche peuvent changer.
struct CalculationMemory {
    std::array<ChannelChoice, 2> sources;
    std::array<bool, 2> invert{};
    int opacity = 100, offset = 0, result = 0;
    double scale = 1;
};

} // namespace

void MainWindow::calculationsDialog()
{
    Session* s = idleSession();
    if (!s) return;
    std::vector<Session*> sources;
    for (int k = 0; k < tabs_->count(); ++k)
        if (auto* c = canvasAt(k); c && c->session()->docRect().size() == s->docRect().size() &&
            std::find(sources.begin(), sources.end(), c->session()) == sources.end())
            sources.push_back(c->session());
    auto kept = s->property("calculations").value<CalculationMemory>();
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
        r.layer->setObjectName(QStringLiteral("calcLayer%1").arg(k + 1));
        r.channel = new QComboBox;
        r.channel->setObjectName(QStringLiteral("calcChannel%1").arg(k + 1));
        r.invert = new QCheckBox(tr("Inverser"));
        r.invert->setObjectName(QStringLiteral("calcInvert%1").arg(k + 1));
        const auto refill = [&r, &sources] {
            Session* src = sources[static_cast<size_t>(std::max(0, r.document->currentIndex()))];
            const QSignalBlocker block(r.layer);
            r.layer->clear();
            r.layer->addItem(tr("Fusionné"), -1);
            for (int i = src->doc().layerCount() - 1; i >= 0; --i)
                if (src->doc().layer(i).hasPixels()) r.layer->addItem(QString::fromStdString(src->doc().layer(i).name), i);
            r.channel->clear();
            fillSourceChannels(r.channel, src->doc(), -1, SourceList::Gray);
        };
        refill();
        connect(r.document, &QComboBox::currentIndexChanged, &dlg, refill);
        connect(r.layer, &QComboBox::currentIndexChanged, &dlg, [&r, &sources] {
            fillSourceChannels(r.channel, sources[static_cast<size_t>(std::max(0, r.document->currentIndex()))]->doc(), r.layer->currentIndex() < 0 ? -1 : r.layer->currentData().toInt(), SourceList::Gray);
        });
        const auto& saved = kept.sources[static_cast<size_t>(k)];
        r.invert->setChecked(kept.invert[static_cast<size_t>(k)]);
        if (const auto it = std::find(sources.begin(), sources.end(), saved.document.data()); it != sources.end()) {
            r.document->setCurrentIndex(static_cast<int>(it - sources.begin()));
            saved.restoreLayer(r.layer);
            saved.restoreChannel(r.channel);
        }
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
    // Seule la fusion est commune aux documents (#14531).
    const auto lastBlend = property("calculationsBlend");
    if (lastBlend.isValid()) mode->setCurrentIndex(mode->findData(lastBlend));
    auto* opacity = new QSpinBox;
    opacity->setObjectName(QStringLiteral("calcOpacity"));
    opacity->setRange(0, 100);
    opacity->setValue(kept.opacity);
    opacity->setSuffix(QStringLiteral(" %"));
    auto* scale = new QDoubleSpinBox;
    scale->setObjectName(QStringLiteral("calcScale"));
    scale->setRange(1, 2);
    scale->setDecimals(3);
    scale->setValue(kept.scale);
    auto* offset = new QSpinBox;
    offset->setObjectName(QStringLiteral("calcOffset"));
    offset->setRange(-255, 255);
    offset->setValue(kept.offset);
    ChannelMaskGroup mask;
    auto* result = new QComboBox;
    result->setObjectName(QStringLiteral("calcResult"));
    result->addItems({tr("Nouvelle couche"), tr("Nouveau document"), tr("Sélection")});
    result->setCurrentIndex(kept.result);
    blendForm->addRow(tr("Fusion :"), mode);
    blendForm->addRow(tr("Opacité :"), opacity);
    blendForm->addRow(tr("Échelle :"), scale);
    blendForm->addRow(tr("Décalage :"), offset);
    std::function<void()> update;
    mask.build(blendForm, sources, [&update] { update(); }, s);
    blendForm->addRow(tr("Résultat :"), result);
    root->addWidget(blendBox); // Fusion, Opacité, Masque et Résultat sous les deux sources, comme dans Photoshop
    const auto showScale = [&] {
        const bool addSub = mode->currentData().toInt() >= 1000;
        if (!addSub) {
            scale->setValue(1);
            offset->setValue(0);
        }
        for (QWidget* widget : std::initializer_list<QWidget*>{scale, offset}) {
            widget->setVisible(addSub);
            if (QWidget* label = blendForm->labelForField(widget)) label->setVisible(addSub);
        }
    };
    connect(mode, &QComboBox::currentIndexChanged, &dlg, showScale);
    showScale();
    auto* previewBox = new QCheckBox(tr("Aperçu"));
    previewBox->setObjectName(QStringLiteral("calcPreview"));
    previewBox->setChecked(true);
    previewBox->setShortcut(QKeySequence(Qt::ALT | Qt::Key_P));
    root->addWidget(previewBox);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    root->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    // Le masque a sa propre liste de documents. Deux sources du même document partagent leur instantané.
    QHash<Session*, std::shared_ptr<const img::Document>> snapshots;
    const auto source = [&](const auto& row, const std::vector<Session*>& documents) {
        Session* src = documents[static_cast<size_t>(row.document->currentIndex())];
        auto& copy = snapshots[src];
        if (!copy) copy = std::make_shared<const img::Document>(src->doc());
        return img::CalculationSource{copy, row.layer->currentData().toInt(), row.channel->currentData().toInt(), row.invert->isChecked()};
    };
    CalculationsPreview preview(currentCanvas(), [&] {
        img::Calculation request;
        for (size_t i = 0; i < rows.size(); ++i) request.sources[i] = source(rows[i], sources);
        if (mask.on->isChecked()) request.mask = source(mask, mask.sources);
        const int d = mode->currentData().toInt();
        auto& b = request.blend;
        b.kind = d == 1000 ? img::ApplyBlend::Kind::Add : d == 1001 ? img::ApplyBlend::Kind::Subtract : img::ApplyBlend::Kind::Mode;
        if (d < 1000) b.mode = static_cast<img::BlendMode>(d);
        b.scale = static_cast<float>(scale->value());
        b.offset = static_cast<float>(offset->value());
        request.opacity = static_cast<float>(opacity->value()) / 100.f;
        return request;
    });
    update = [&] { preview.update(previewBox->isChecked()); };
    for (const auto& r : rows) {
        for (QComboBox* box : {r.document, r.layer, r.channel}) connect(box, &QComboBox::currentIndexChanged, &dlg, update);
        connect(r.invert, &QCheckBox::toggled, &dlg, update);
    }
    connect(mode, &QComboBox::currentIndexChanged, &dlg, update);
    connect(opacity, &QSpinBox::valueChanged, &dlg, update);
    connect(scale, &QDoubleSpinBox::valueChanged, &dlg, update);
    connect(offset, &QSpinBox::valueChanged, &dlg, update);
    connect(previewBox, &QCheckBox::toggled, &dlg, update);
    update();
    if (dlg.exec() != QDialog::Accepted) return;
    auto values = preview.takeResult();
    if (values.empty()) {
        QMessageBox::warning(this, tr("Opérations"), tr("Impossible de calculer la couche résultat."));
        return;
    }
    for (size_t i = 0; i < rows.size(); ++i) {
        const auto& r = rows[i];
        kept.sources[i].remember(sources[static_cast<size_t>(r.document->currentIndex())], r.layer, r.channel);
        kept.invert[i] = r.invert->isChecked();
    }
    kept.opacity = opacity->value();
    kept.scale = scale->value();
    kept.offset = offset->value();
    kept.result = result->currentIndex();
    if (kept.result != 1 && !s->applyCalculations(values, kept.result)) return;
    s->setProperty("calculations", QVariant::fromValue(kept));
    setProperty("calculationsBlend", mode->currentData());
    if (kept.result != 1) return;
    // Dans le document Multicouche, « Alpha 1 » contient la quantité d’encre noire, complément du ton calculé.
    img::Document doc(s->doc().width(), s->doc().height());
    doc.color.format = {img::ColorMode::Multichannel, s->doc().color.format.sample};
    doc.resolution = s->doc().resolution;
    doc.addLayer(tr("Arrière-plan").toStdString());
    doc.layer(0).background = true;
    auto& ink = doc.channels.emplace_back();
    ink.name = tr("Alpha %1").arg(1).toStdString();
    ink.color = {0, 0, 0};
    ink.opacity = 0;
    ink.spot = ink.visible = true;
    for (float& v : values) v = 1.f - v;
    img::writeCoverage(ink.plane.pixels, doc.color.format.sample, doc.bounds(), values.data());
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
// le document d'origine ne change pas.
void MainWindow::cropAndStraightenPhotos()
{
    Session* s = idleSession();
    if (!s || !img::canCropAndStraighten(s->doc())) return;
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
    const QString source = QFileInfo(s->title()).completeBaseName().isEmpty() ? s->title() : QFileInfo(s->title()).completeBaseName();
    for (size_t k = 0; k < photos.size(); ++k) {
        auto* session = new Session(std::move(photos[k]), tr("Ouvrir"));
        session->setUntitledName(tr("%1 copie %2").arg(source).arg(k + 1));
        addCanvas(session);
    }
}

void MainWindow::duplicateLayerDialog()
{
    Session* s = idleSession();
    if (!s) return;
    // Le dépôt sur le bouton Nouveau calque et le menu du panneau arrivent ici sans l'état grisé du menu : la raison
    // est dite au lieu d'ouvrir la boîte (PhotoCraft #27888)
    if (const QString why = s->duplicateRefusal(); !why.isEmpty()) {
        if (s->doc().activeLayer()) statusBar()->showMessage(why, 8000);
        return;
    }
    const std::vector<int> blocks = s->doc().selectedBlocks();
    if (blocks.empty()) return;
    const img::Layer& l = s->doc().layer(blocks.back());
    const bool several = s->doc().selectedLayers().size() > 1;
    const QString own = QString::fromStdString(l.name), copy = QString::fromStdString(s->doc().copyName(l.name, Session::copySuffix()));
    QDialog dlg(this);
    dlg.setObjectName(QStringLiteral("duplicateLayerDialog"));
    dlg.setWindowTitle(several ? tr("Dupliquer les calques") : l.artboard ? tr("Dupliquer le plan de travail") : l.group ? tr("Dupliquer le groupe") : tr("Dupliquer le calque"));
    auto* form = new QFormLayout(&dlg);
    form->addRow(tr("Dupliquer :"), new QLabel(several ? QString() : own));
    auto* name = new QLineEdit(several ? QString() : copy);
    name->setObjectName(QStringLiteral("duplicateLayerName"));
    name->setEnabled(!several); // plusieurs calques gardent leurs noms
    name->selectAll();
    form->addRow(tr("En tant que :"), name);
    auto* box = new QGroupBox(tr("Destination"));
    auto* to = new QFormLayout(box);
    auto* document = new QComboBox;
    document->setObjectName(QStringLiteral("duplicateLayerDocument"));
    std::vector<QPointer<Session>> targets;
    // Les documents sans calques (Couleurs indexées, Bitmap, Multicouche, Bichromie) ne sont pas proposés, le document
    // d'origine toujours (PhotoCraft #14612)
    const auto layered = [](const img::Document& d) {
        const img::ColorMode mode = d.color.format.mode;
        return mode == img::ColorMode::Rgb || mode == img::ColorMode::Grayscale || mode == img::ColorMode::Cmyk || mode == img::ColorMode::Lab;
    };
    for (int k = 0; k < tabs_->count(); ++k)
        if (auto* c = canvasAt(k); c && c->session() && (c->session() == s || layered(c->session()->doc()))) {
            targets.emplace_back(c->session());
            document->addItem(c->session()->title());
            if (c->session() == s) document->setCurrentIndex(document->count() - 1);
        }
    document->addItem(tr("Nouveau"));
    auto* documentName = new QLineEdit;
    documentName->setObjectName(QStringLiteral("duplicateLayerDocumentName"));
    documentName->setEnabled(false);
    // Destination › Plan de travail (PhotoCraft #14613) : Zone de travail, puis les plans de travail du document choisi,
    // du bas vers le haut, celui de son calque actif proposé. Chaque entrée porte l'identifiant du plan : plusieurs
    // peuvent avoir le même nom (#27852). Grisé sur Zone de travail quand le document choisi n'en a pas ; le document
    // d'origine et Nouveau n'en proposent pas (une copie dans le document d'origine reste une simple copie)
    auto* artboard = new QComboBox;
    artboard->setObjectName(QStringLiteral("duplicateLayerArtboard"));
    const auto fillArtboards = [&, artboard](int k) {
        artboard->clear();
        artboard->addItem(tr("Zone de travail"), QVariant::fromValue<qulonglong>(0));
        const Session* to = k >= 0 && k < static_cast<int>(targets.size()) ? targets[static_cast<size_t>(k)].data() : nullptr;
        if (to && to != s) {
            const img::Document& d = to->doc();
            const int on = d.hasActive() ? img::artboardOf(d, d.active()) : -1;
            for (int i = 0; i < d.layerCount(); ++i)
                if (d.layer(i).artboard && d.parentOf(i) < 0) {
                    artboard->addItem(QString::fromStdString(d.layer(i).name), QVariant::fromValue<qulonglong>(d.layer(i).uid));
                    if (i == on) artboard->setCurrentIndex(artboard->count() - 1);
                }
        }
        artboard->setEnabled(artboard->count() > 1);
    };
    fillArtboards(document->currentIndex());
    to->addRow(tr("Document :"), document);
    to->addRow(tr("Plan de travail :"), artboard);
    to->addRow(tr("Nom :"), documentName);
    form->addRow(box);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    // Vers un autre document, le calque ou le groupe garde son nom ; un nom tapé reste, même s'il redevient celui d'une
    // proposition d'avant (PhotoCraft #27856)
    std::optional<QString> proposed = copy;
    // L'Arrière-plan reste celui d'un document neuf et y garde son nom : « En tant que » y est grisé sur ce nom, et
    // retrouve ailleurs ce qu'il montrait (PhotoCraft #28113)
    const bool keepsName = !several && l.background;
    std::optional<QString> beforeNew;
    connect(document, &QComboBox::currentIndexChanged, &dlg, [&](int k) {
        const bool fresh = k == static_cast<int>(targets.size());
        fillArtboards(k);
        documentName->setEnabled(fresh);
        if (fresh) documentName->setFocus();
        if (several) return;
        if (keepsName && fresh) {
            beforeNew = name->text();
            name->setText(own);
            name->setEnabled(false);
            return;
        }
        if (beforeNew) {
            name->setText(*beforeNew);
            name->setEnabled(true);
            beforeNew.reset();
        }
        if (!name->text().isEmpty() && name->text() != proposed) {
            proposed.reset();
            return;
        }
        proposed = !fresh && targets[static_cast<size_t>(k)] == s ? copy : own;
        name->setText(*proposed);
    });
    if (dlg.exec() != QDialog::Accepted) return;
    const QString typed = several ? QString() : name->text();
    if (document->currentIndex() == static_cast<int>(targets.size())) {
        img::Document doc = s->doc();
        doc.clearSelection();
        // Le document neuf ne garde que les calques copiés
        std::vector<img::Layer> kept;
        for (const int i : blocks)
            for (int k = doc.subtreeStart(i); k <= i; ++k) {
                kept.push_back(doc.layer(k));
                img::Layer& c = kept.back();
                c.depth -= doc.depth(i);
                c.selected = false;
            }
        if (!several && !kept.back().background && !typed.isEmpty()) kept.back().name = typed.toStdString();
        const int top = static_cast<int>(kept.size()) - 1;
        doc.comps = {};
        doc.restore(std::move(kept), top);
        auto* session = new Session(std::move(doc), tr("Dupliquer le calque"));
        if (!documentName->text().trimmed().isEmpty()) session->setUntitledName(documentName->text().trimmed());
        // Le document neuf n'a jamais été enregistré : le fermer demande de l'enregistrer (PhotoCraft #27844)
        session->setUnsaved(true);
        addCanvas(session);
        return;
    }
    const QPointer<Session> target = targets[static_cast<size_t>(document->currentIndex())];
    if (!target) return;
    if (target == s) {
        s->duplicateLayer(typed);
        return;
    }
    target->receiveLayers(s->doc(), typed, artboard->currentData().toULongLong()); // le document d'origine reste actif (PhotoCraft #14605)
}

void MainWindow::newHistoryDocument(int index, bool snapshot)
{
    Session* s = idleSession();
    if (!s) return;
    const auto& h = s->history();
    auto copy = h.copyDocument(s->doc(), index, snapshot);
    if (!copy) return;
    const QString label = QString::fromStdString(snapshot ? h.snapshotName(index) : h.label(index));
    auto* session = new Session(std::move(*copy), tr("Nouveau document"));
    session->setUntitledName(label.trimmed().isEmpty() ? tr("%1 copie").arg(s->title()) : label);
    session->setUnsaved(true);
    addCanvas(session);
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

namespace {
// Opacité de Remplir et de Contour, règles de PhotoCraft (#14649, #17483, #17484, #19862) : un pourcentage entier de 1 à
// 100. En quittant le champ, une fraction ou une valeur hors de la plage est arrondie ou bornée, avec une alerte au nom de
// la boîte ; Entrée la laisse alors ouverte. Sans aucun chiffre, la valeur d'avant revient sans alerte.
class OpacityField final : public QSpinBox {
public:
    explicit OpacityField(int value)
    {
        setObjectName(QStringLiteral("blendOpacity"));
        setRange(1, 100);
        setSuffix(QStringLiteral(" %"));
        setValue(value);
    }

protected:
    QValidator::State validate(QString& text, int& pos) const override
    {
        // Seuls les chiffres, la virgule décimale et le signe moins entrent dans le champ
        const QString allowed = QLocale().decimalPoint() + QLatin1Char('-') + suffix();
        for (qsizetype i = text.size(); i-- > 0;)
            if (!(text[i] >= QLatin1Char('0') && text[i] <= QLatin1Char('9')) && !allowed.contains(text[i])) {
                text.remove(i, 1);
                if (pos > i) --pos;
            }
        QString copy = text;
        int cursor = pos;
        return QSpinBox::validate(copy, cursor) == QValidator::Acceptable ? QValidator::Acceptable : QValidator::Intermediate;
    }
    void focusOutEvent(QFocusEvent* event) override
    {
        submit();
        QSpinBox::focusOutEvent(event);
    }
    void keyPressEvent(QKeyEvent* event) override
    {
        if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !submit()) return;
        QSpinBox::keyPressEvent(event);
    }

private:
    bool submit()
    {
        if (!lineEdit()->isModified()) return true;
        lineEdit()->setModified(false);
        const QString decimal = QLocale().decimalPoint();
        QString typed;
        for (const QChar c : cleanText())
            if ((c >= QLatin1Char('0') && c <= QLatin1Char('9')) || decimal.contains(c)) typed += c;
        QStringList parts = typed.split(decimal);
        if (parts.join(QString()).isEmpty()) {
            setValue(value());
            return true;
        }
        // Une seconde virgule finit le nombre et fait oublier la fraction ; la valeur compte quand même comme inexacte
        const bool cut = parts.size() > 2;
        const double number = (parts[0] + QLatin1Char('.') + (cut || parts.size() < 2 ? QString() : parts[1])).toDouble();
        const int kept = static_cast<int>(std::clamp(std::floor(number + 0.5), double(minimum()), double(maximum())));
        setValue(kept);
        if (!cut && number == kept) return true;
        const QString text = QCoreApplication::translate("OptionsBar", "Un entier compris entre %1 et %2 est requis. La valeur la plus proche a été insérée.")
                                 .arg(minimum()).arg(maximum());
        QTimer::singleShot(0, this, [this, text] {
            if (!window()->isVisible()) return;
            auto* box = new QMessageBox(QMessageBox::Warning, window()->windowTitle(), text, QMessageBox::Ok, window());
            box->setObjectName(QStringLiteral("opacityWarning"));
            box->setAttribute(Qt::WA_DeleteOnClose);
            box->open();
        });
        return false;
    }
};
} // namespace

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
    QColor color = tools_.foreground; // à chaque ouverture (PhotoCraft #26645)
    auto* swatch = new QPushButton;
    swatch->setObjectName(QStringLiteral("strokeColor"));
    swatch->setFixedSize(60, 22);
    const auto paintSwatch = [&] { swatch->setStyleSheet(QStringLiteral("background: %1; border: 1px solid #888;").arg(color.name())); };
    paintSwatch();
    // Un clic sur l'image prend la couleur de premier plan et celle du contour, sans changer la pastille ; une
    // couleur choisie ensuite dans le sélecteur l'emporte (PhotoCraft #26650)
    std::optional<QColor> sampled;
    connect(swatch, &QPushButton::clicked, &dlg, [&] {
        const QColor picked = ColorPickerDialog::getColor(color, &dlg, tr("Sélecteur de couleurs (couleur du contour)"), true);
        if (picked.isValid()) {
            color = picked;
            sampled.reset();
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
    greyBlendModes(mode, img::greyedModes(s->doc().color.format));
    auto* opacity = new OpacityField(strokeOpacity_);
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
    // Alt + Annuler rend les réglages de départ, mais garde la pastille affichée (PhotoCraft #26646)
    bindResetButton(&dlg, buttons->button(QDialogButtonBox::Cancel), [=] {
        width->setValue(1);
        positions[1]->setChecked(true);
        selectBlendMode(mode, img::BlendMode::Normal);
        opacity->setValue(100);
        preserve->setChecked(false);
    });
    imagepick::attachPick(&dlg, [this, s, &sampled](QPoint p, Qt::KeyboardModifiers mods) {
        if (mods & Qt::AltModifier) return;
        if (const auto c = s->pickColor(p, imagepick::sampleSize())) {
            sampled = tools_.foreground = *c;
            colorsChanged();
        }
    });
    infoPanel_->showColorHint(infoHints_);
    const int answer = dlg.exec();
    infoPanel_->showColorHint(false);
    if (answer != QDialog::Accepted) return;
    if (sampled) color = *sampled;
    strokeWidth_ = width->value();
    for (int k = 0; k < 3; ++k)
        if (positions[k]->isChecked()) strokeLocation_ = k;
    strokeMode_ = blendModeOf(mode);
    strokeOpacity_ = opacity->value();
    strokePreserve_ = preserve->isChecked();
    img::FillOptions options;
    options.opacity = static_cast<float>(strokeOpacity_) / 100.0f;
    options.mode = usableMode(strokeMode_, s->targetHasTransparency(), true);
    options.preserveTransparency = strokePreserve_;
    s->stroke(strokeWidth_, strokeLocation_, toToolColor(color), options);
    // La couleur choisie dans la boîte devient celle de premier plan (PhotoCraft #26645)
    if (color != tools_.foreground) {
        tools_.foreground = color;
        colorsChanged();
    }
}

// Une couleur gardée dans une étape, « r;v;b » de 0 à 1
static std::optional<QColor> opColor(const std::string& text)
{
    const QStringList p = QString::fromStdString(text).split(QLatin1Char(';'));
    if (p.size() != 3) return std::nullopt;
    const auto part = [&](int k) { return static_cast<float>(std::clamp(p[k].toDouble(), 0.0, 1.0)); };
    return QColor::fromRgbF(part(0), part(1), part(2));
}

void MainWindow::fillDialog()
{
    Session* s = currentSession();
    if (!s || currentCanvas()->isStroking()) return;
    if (s->severalToFill()) {
        statusBar()->showMessage(tr("Plusieurs calques sont sélectionnés : sélectionnez-en un seul pour le remplir."), 5000);
        return;
    }
    if (!canPaint(s)) return;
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
    // Historique : grisé sans source de la taille, du mode et de la profondeur du document (PhotoCraft #17464)
    auto* model = qobject_cast<QStandardItemModel*>(contents->model());
    if (model) model->item(contents->findData(History))->setEnabled(s->fillHistoryUsable());
    if (fillContents_ == History && !s->fillHistoryUsable()) fillContents_ = Foreground;
    // Sans sélection, « Contenu pris en compte » n'a rien à remplir
    if (model && !s->doc().hasSelection()) model->item(contents->findData(ContentAware))->setEnabled(false);
    if (fillContents_ == ContentAware && !s->doc().hasSelection()) fillContents_ = Foreground;
    contents->setCurrentIndex(contents->findData(fillContents_));
    QColor custom = fillCustom_;
    // Les réglages d'une étape d'action dont la boîte s'ouvre
    static constexpr std::pair<char, Contents> kinds[] = {{'f', Foreground}, {'b', Background}, {'c', Custom}, {'p', Pattern}, {'k', Black}, {'g', Gray}, {'w', White}};
    auto given = img::atn::op(actionsPanel_->takeSettings());
    if (given && given->kind != img::atn::Op::Kind::Fill) given.reset();
    if (given) {
        for (const auto& [code, what] : kinds)
            if (given->v[0] == code) contents->setCurrentIndex(contents->findData(what));
        if (given->v[0] == 'c') custom = opColor(given->text).value_or(custom);
    }
    connect(contents, &QComboBox::activated, &dlg, [&](int index) {
        if (contents->itemData(index).toInt() != Custom) return;
        const QColor picked = ColorPickerDialog::getColor(custom, &dlg, tr("Sélecteur de couleurs (couleur de remplissage)"), true);
        if (picked.isValid()) custom = picked;
    });
    auto* mode = new QComboBox;
    fillBlendModes(mode, true, true); // avec « Derrière » et « Effacer », comme dans Photoshop
    mode->setObjectName(QStringLiteral("fillMode"));
    // Un masque ou une seule couche n'a ni transparence ni couleur (PhotoCraft #17488, #27910)
    const bool single = s->grayTarget() || (!s->allColorsTargeted() && std::popcount(s->colorTarget()) == 1);
    const bool transparency = !single && s->targetHasTransparency();
    setPaintModesEnabled(mode, transparency, !single);
    selectBlendMode(mode, usableMode(given ? static_cast<img::BlendMode>(static_cast<int>(given->v[2])) : fillMode_, transparency, !single));
    greyBlendModes(mode, img::greyedModes(s->doc().color.format));
    auto* opacity = new OpacityField(given ? qRound(given->v[1]) : fillOpacity_);
    // Options du contenu pris en compte (visibles avec ce contenu, comme dans Photoshop)
    auto* adapt = new QCheckBox(tr("Adaptation de la couleur"));
    adapt->setObjectName(QStringLiteral("fillColorAdaptation"));
    adapt->setChecked(fillAdapt_);
    adapt->setVisible(contents->currentData().toInt() == ContentAware);
    // Options du motif : « Motif personnalisé » (sélecteur) et « Script », dont OK ouvre la boîte (PhotoCraft #17428)
    img::Pattern pattern = tools_.pattern;
    if (given && given->v[0] == 'p')
        if (const img::Pattern* named = PatternLibrary::instance().find(given->text)) pattern = *named;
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
    script->setObjectName(QStringLiteral("fillScripted"));
    script->setChecked(fillScripted_);
    auto* scripts = new QComboBox;
    scripts->setObjectName(QStringLiteral("fillScript"));
    for (int i = 0; i < img::kPatternScripts; ++i) scripts->addItem(ScriptedFillDialog::scriptName(static_cast<img::PatternScript>(i)));
    scripts->setCurrentIndex(fillScript_);
    scripts->setEnabled(fillScripted_);
    connect(script, &QCheckBox::toggled, scripts, &QWidget::setEnabled);
    auto* patternLabel = new QLabel(tr("Motif personnalisé :"));
    const auto showOptions = [&] {
        const int what = contents->currentData().toInt();
        adapt->setVisible(what == ContentAware);
        for (QWidget* widget : std::initializer_list<QWidget*>{patternLabel, patternButton, script, scripts}) widget->setVisible(what == Pattern);
    };
    connect(contents, &QComboBox::currentIndexChanged, &dlg, showOptions);
    auto* preserve = new QCheckBox(tr("Conserver les zones transparentes"));
    preserve->setObjectName(QStringLiteral("fillPreserve"));
    // L’arrière-plan impose « non », le verrou des pixels transparents impose « oui ».
    const img::Layer* layer = s->doc().activeLayer();
    const bool forced = !single && layer && layer->transparencyLocked();
    preserve->setChecked(single ? false : forced ? !layer->background : given ? given->v[3] != 0 : fillPreserve_);
    const auto updatePreserve = [=] {
        const auto m = blendModeOf(mode);
        preserve->setEnabled(!single && !forced && m != img::BlendMode::Behind && m != img::BlendMode::Clear);
    };
    connect(mode, &QComboBox::currentIndexChanged, &dlg, updatePreserve);
    updatePreserve();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(tr("Contenu :"), contents);
    form->addRow(QString(), adapt);
    form->addRow(patternLabel, patternButton);
    form->addRow(script, scripts);
    showOptions();
    form->addRow(new QLabel(tr("Fusion")));
    form->addRow(tr("Mode :"), mode);
    form->addRow(tr("Opacité :"), opacity);
    form->addRow(QString(), preserve);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    imagepick::attachPick(&dlg, [this, s](QPoint p, Qt::KeyboardModifiers) {
        if (const auto color = s->pickColor(p, imagepick::sampleSize())) {
            tools_.foreground = *color;
            colorsChanged();
        }
    });
    infoPanel_->showColorHint(infoHints_);
    const int answer = dlg.exec();
    infoPanel_->showColorHint(false);
    if (answer != QDialog::Accepted) return;

    fillContents_ = contents->currentData().toInt();
    const img::BlendMode chosen = blendModeOf(mode);
    if (!single || usableMode(fillMode_, false, false) == fillMode_) fillMode_ = chosen; // le mode que la couche grisait sert encore ailleurs
    fillOpacity_ = opacity->value();
    if (preserve->isEnabled()) fillPreserve_ = preserve->isChecked();
    fillAdapt_ = adapt->isChecked();
    fillCustom_ = custom;
    if (fillContents_ == Pattern) {
        tools_.pattern = pattern;
        fillScripted_ = script->isChecked();
        fillScript_ = scripts->currentIndex();
    }
    const bool scripted = fillContents_ == Pattern && fillScripted_;
    // L'étape enregistrée garde les réglages mêmes, sauf ceux que Photoshop n'a pas, un script et un motif qui n'est pas dans la bibliothèque
    for (const auto& [code, what] : kinds) {
        if (what != fillContents_ || (what == Pattern && (scripted || !PatternLibrary::instance().find(pattern.name)))) continue;
        std::string text = what == Pattern ? pattern.name : std::string();
        if (what == Custom) text = img::atn::colorText({custom.red() / 255.0f, custom.green() / 255.0f, custom.blue() / 255.0f});
        actionsPanel_->recordSettings({img::atn::value(img::atn::Op{.kind = img::atn::Op::Kind::Fill, .v = {double(code), double(fillOpacity_), double(chosen), double(preserve->isChecked())}, .text = std::move(text)})});
    }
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
    options.mode = usableMode(chosen, transparency, !single);
    options.preserveTransparency = (forced || preserve->isEnabled()) && preserve->isChecked();
    if (fillContents_ == ContentAware) {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        s->contentAwareFill(options.mode, options.opacity, options.preserveTransparency, tr("Remplir"), fillAdapt_);
        QApplication::restoreOverrideCursor();
        return;
    }
    if (fillContents_ == History) {
        if (const QString why = s->fillHistory(options, tr("Remplir")); !why.isEmpty()) QMessageBox::warning(this, tr("Remplir"), why);
        return;
    }
    if (scripted) {
        img::ScriptedPattern fill{.script = static_cast<img::PatternScript>(fillScript_), .values = {}, .seed = 1, .path = {}};
        QString why;
        const auto refuse = [&] { QMessageBox::warning(this, tr("Remplir"), why); };
        // Sans tracé à suivre, le refus vient avant la boîte du script
        if (fill.script == img::PatternScript::PlaceAlongPath && !s->hasSelectedPath()) {
            s->fillScripted(pattern, fill, options, tr("Remplir"), &why);
            if (!why.isEmpty()) refuse();
            return;
        }
        ScriptedFillDialog settings(this, fill.script, pattern, fill.usesPath() && s->hasSelectedPath());
        if (settings.exec() != QDialog::Accepted) return;
        fill.values = settings.values();
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const bool filled = s->fillScripted(pattern, fill, options, tr("Remplir"), &why);
        QApplication::restoreOverrideCursor();
        if (filled) settings.remember();
        else if (!why.isEmpty()) refuse();
        return;
    }
    s->fill(toToolColor(color), options, tr("Remplir"), fillContents_ == Pattern ? &pattern : nullptr);
}

// Edition › Utiliser comme motif : la zone de la sélection rectangulaire (sinon toute l'image), fusionnée ; la
// boîte « Nom du motif » propose le nom du document, comme Photoshop
void MainWindow::migratePresets()
{
    // Règle de PhotoCraft : les réglages d'une autre installation (ou d'une version précédente) sont fusionnés dans la
    // bibliothèque ; seuls les groupes dont le nom manque sont ajoutés à la fin (dégradés, styles, formes
    // personnalisées), et les outils prédéfinis dont le nom manque
    QString path = migratePresetsPath_;
    if (path.isEmpty())
        path = QFileDialog::getOpenFileName(this, tr("Migrer les paramètres prédéfinis"), QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation),
                                            tr("Réglages d'Imagine (*.conf *.ini);;Tous les fichiers (*)"));
    if (path.isEmpty()) return;
    QSettings other(path, QSettings::IniFormat);
    if (other.status() != QSettings::NoError || other.allKeys().isEmpty()) {
        QMessageBox::warning(this, tr("Migrer les paramètres prédéfinis"), tr("« %1 » n'est pas un fichier de réglages d'Imagine.").arg(QFileInfo(path).fileName()));
        return;
    }
    const int gradients = GradientStore::instance().migrateFrom(other);
    const int styles = StyleLibrary::instance().migrateFrom(other);
    const int shapes = ShapeLibrary::instance().migrateFrom(other);
    const int tools = ToolPresetLibrary::instance().migrateFrom(other);
    const int total = gradients + styles + shapes + tools;
    lastMigration_ = {gradients, styles, shapes, tools};
    QMessageBox::information(this, tr("Migrer les paramètres prédéfinis"),
                             total == 0 ? tr("Aucun paramètre prédéfini nouveau dans ce fichier.")
                                        : tr("Paramètres prédéfinis migrés : %1 groupes de dégradés, %2 groupes de styles, %3 groupes de formes, %4 outils prédéfinis.")
                                              .arg(gradients)
                                              .arg(styles)
                                              .arg(shapes)
                                              .arg(tools));
}

void MainWindow::presetManager()
{
    PresetManagerDialog dialog(this);
    dialog.exec();
}

bool MainWindow::openExrParts(const QString& given)
{
    QString path = given.isEmpty() ? openExrPartsPath_ : given;
    if (path.isEmpty())
        path = QFileDialog::getOpenFileName(this, tr("Ouvrir les parties EXR"), QSettings().value(QStringLiteral("files/lastDir")).toString(), tr("OpenEXR (*.exr);;Tous les fichiers (*)"));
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
            label = tr("%1 (%2 × %3, %4 c.)").arg(name).arg(e.width).arg(e.height).arg(e.channels);
            if (!e.view.empty()) label += QStringLiteral(" · ") + QString::fromStdString(e.view);
        } else {
            label = tr("%1 (%2 c.)").arg(name).arg(e.channels);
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
    // Lumière linéaire de la scène : le profil sRVB linéaire, comme Fichier › Ouvrir
    doc.color.setProfile(img::IccProfile::builtin("linear-srgb"));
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
        path = QFileDialog::getOpenFileName(this, tr("Importer des annotations"), QSettings().value(QStringLiteral("files/lastDir")).toString(),
                                            tr("Annotations (*.psd *.psb *.%1);;Tous les fichiers (*)").arg(QLatin1String(kNativeSuffix)));
    if (path.isEmpty()) return false;
    // Une source illisible ou sans annotation : l'alerte de Photoshop
    img::Document source;
    QString failure;
    if (!readDocument(path, source, {}, &failure) || source.notes.empty()) {
        QMessageBox::information(this, tr("Importer des annotations"), tr("Aucune annotation n'a été importée."));
        return false;
    }
    bool outside = false;
    std::vector<img::Note> notes = std::move(source.notes);
    if (!img::placeNotes(notes, s->doc().width(), s->doc().height(), source.height(), outside)) {
        QMessageBox::information(this, tr("Importer des annotations"), tr("Aucune annotation n'a été importée."));
        return false;
    }
    s->importNotes(std::move(notes));
    // Les annotations importées se voient sur la zone de travail
    if (QAction* show = command(QStringLiteral("view.show.notes")); show && !show->isChecked()) show->setChecked(true);
    if (outside) QMessageBox::information(this, tr("Importer des annotations"), tr("Certaines annotations sont placées hors de la zone de travail."));
    return true;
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

bool MainWindow::videoFramesToLayers(const QString& given)
{
    Session* s = idleSession();
    if (!s) return false;
    QString dir = given;
    if (dir.isEmpty()) dir = QFileDialog::getExistingDirectory(this, tr("Images vidéo dans des calques"), QSettings().value(QStringLiteral("files/lastDir")).toString());
    if (dir.isEmpty()) return false;
    const auto refuse = [&](const QString& why) {
        QMessageBox::warning(this, tr("Images vidéo dans des calques"), why);
        return false;
    };
    static const QStringList kinds{QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("tif"), QStringLiteral("tiff"),
                                   QStringLiteral("webp"), QStringLiteral("bmp"), QStringLiteral("gif"), QStringLiteral("tga"), QStringLiteral("exr"),
                                   QLatin1String(kNativeSuffix), QStringLiteral("psd")};
    QStringList files;
    for (const QFileInfo& f : QDir(dir).entryInfoList(QDir::Files, QDir::Name))
        if (kinds.contains(f.suffix().toLower())) files << f.absoluteFilePath();
    if (files.isEmpty()) return refuse(tr("Aucune image dans « %1 ».").arg(QDir(dir).dirName()));
    std::vector<img::Document> frames;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const auto cursor = qScopeGuard([] { QApplication::restoreOverrideCursor(); });
    for (const QString& path : files) {
        // Un GIF, un WebP animé ou un TIFF de plusieurs pages donne toutes ses images
        const QString suffix = QFileInfo(path).suffix().toLower();
        if (suffix == QLatin1String("gif") || suffix == QLatin1String("webp") || suffix == QLatin1String("tif") || suffix == QLatin1String("tiff")) {
            QImageReader reader(path);
            if (suffix == QLatin1String("webp")) {
                reader.setFormat(imageio::kWebpFormat);
                reader.setAutoDetectImageFormat(false);
                reader.setAutoTransform(true);
            }
            if (reader.imageCount() > 1 || suffix == QLatin1String("gif")) {
                std::vector<img::Document> pages;
                const int count = reader.imageCount();
                if (count > 10000 - int(frames.size())) return refuse(tr("Le métrage a plus de 10 000 images."));
                for (;;) {
                    const QImage frame = reader.read();
                    if (frame.isNull()) break;
                    pages.push_back(Session::documentFromImage(frame));
                    if ((count > 0 && static_cast<int>(pages.size()) >= count) || !reader.jumpToNextImage()) break;
                }
                if (!pages.empty()) {
                    for (img::Document& d : pages) frames.push_back(std::move(d));
                    continue;
                }
            }
        }
        img::Document d;
        QString why;
        if (!readDocument(path, d, {}, &why)) return refuse(tr("« %1 » n'a pas pu être lu :\n%2").arg(QFileInfo(path).fileName(), why));
        frames.push_back(std::move(d));
    }
    if (frames.size() > 10000) return refuse(tr("Le métrage a plus de 10 000 images."));
    return s->insertFrameLayers(frames);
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
    // Du bas vers le haut : le dernier calque « default » donne les variantes ; les fichiers des calques du haut d'abord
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
        for (img::web::AssetSpec& spec : img::web::parseAssetName(l.name, dpi)) specs.emplace_back(i, std::move(spec));
        byLayer.push_back(std::move(specs));
    }
    if (variants.empty()) variants.emplace_back();
    QSet<QString> written;
    const QDir root(dir);
    for (auto layer = byLayer.rbegin(); layer != byLayer.rend(); ++layer)
        for (const auto& [index, spec] : *layer)
            for (const img::web::AssetDefault& v : variants) {
                const QString file = QString::fromStdString(spec.file);
                const auto fail = [&](const QString& why) { errors << tr("%1 : %2").arg(file, why); };
                const qsizetype dot = file.lastIndexOf(QLatin1Char('.'));
                const QString rel = QString::fromStdString(v.folder) + file.left(dot) + QString::fromStdString(v.suffix) + file.mid(dot);
                std::vector<std::string> parts;
                if (!img::web::assetPathSafe(rel.toStdString(), &parts)) {
                    fail(tr("chemin dangereux"));
                    continue;
                }
                const QString key = rel.toLower().replace(QLatin1Char('\\'), QLatin1Char('/'));
                if (written.contains(key)) {
                    fail(tr("un autre calque écrit déjà ce fichier ; renommez l'un des calques"));
                    continue;
                }
                // Un plan de travail garde tout son plan, bords transparents compris ; un calque est rogné à ses pixels
                QImage image;
                if (doc.layer(index).artboard) {
                    const std::vector<uint8_t> px = img::renderArtboard(doc, index, true, true);
                    const img::Rect r = doc.layer(index).artboard->rect;
                    image = QImage(px.data(), r.w, r.h, r.w * 4, QImage::Format_RGBA8888_Premultiplied).copy();
                    bool any = false;
                    for (size_t k = 3; k < px.size() && !any; k += 4) any = px[k] > 0;
                    if (!any) image = QImage();
                } else {
                    image = s->renderLayerAlone(index, true);
                }
                if (image.isNull()) {
                    fail(tr("le calque est vide"));
                    continue;
                }
                // La taille du calque d'abord, puis celle de la variante
                const double w0 = image.width(), h0 = image.height();
                double k = spec.scale.value_or(1), tw = w0 * k, th = h0 * k;
                if (spec.width && spec.height) tw = *spec.width, th = *spec.height;
                else if (spec.width) tw = *spec.width, th = h0 * *spec.width / w0;
                else if (spec.height) tw = w0 * *spec.height / h0, th = *spec.height;
                k = v.scale.value_or(1);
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
                QSaveFile f(out);
                if (!f.open(QIODevice::WriteOnly) || f.write(e.bytes) != e.bytes.size() || !f.commit()) {
                    fail(f.errorString());
                    continue;
                }
                written.insert(key);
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
    const bool ok = writeDroplet(st, sets[static_cast<size_t>(st.set)].actions[static_cast<size_t>(st.action)], QCoreApplication::applicationFilePath(), launcher, error);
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

void MainWindow::logHistory(const QString& label, bool opening)
{
    if (!prefs_.historyLog || prefs_.historyLogFile.isEmpty() || (prefs_.historyLogDetail == 0 && !opening)) return;
    QString line = label;
    if (prefs_.historyLogDetail == 2 && !runningCommand_.isEmpty()) line += QStringLiteral("  ") + runningCommand_;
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
    // Couche alpha ou mode Masque ciblé : son gris, l'image est ignorée ; couche de couleur ciblée (la première) : ses
    // valeurs ; sinon l'image fusionnée, dans le gris de travail (PhotoCraft #18233, #18230)
    const img::AlphaChannel* plane = s->alphaTarget() >= 0 ? &doc.channels[static_cast<size_t>(s->alphaTarget())] : nullptr;
    const uint8_t colors = s->colorTarget();
    const int single = plane || s->allColorsTargeted() || !colors ? -1 : colors & 1 ? 0 : colors & 2 ? 1 : colors & 4 ? 2 : 3;
    // CMJN et Lab : le gris qu'aurait l'image convertie en niveaux de gris, calques gardés, et non celui de ses couleurs à
    // l'écran (PhotoCraft #21405). Un calque de filtre garde l'autre voie, comme dans PhotoCraft
    const img::ColorMode from = doc.color.format.mode;
    bool native = !plane && single < 0 && (from == img::ColorMode::Cmyk || from == img::ColorMode::Lab);
    for (int i = 0; native && i < doc.layerCount(); ++i) native = !doc.layer(i).filterLayer || !doc.shown(i);
    img::Document toned = native ? doc : img::Document(1, 1);
    native = native && img::convertMode(toned, img::ColorMode::Grayscale, false, {});
    QImage image = plane ? QImage() : native ? QImage(doc.width(), doc.height(), QImage::Format_RGBA8888_Premultiplied) : s->render();
    if (native) toned.composite(toned.bounds(), image.bits(), image.bytesPerLine());
    std::vector<float> amount(static_cast<size_t>(area.w) * static_cast<size_t>(area.h), 0.0f);
    const auto parts = static_cast<size_t>(img::panelColors(doc));
    std::vector<float> tones(single >= 0 ? amount.size() * parts : 0);
    if (single >= 0) img::channelTones(doc, area, tones.data());
    for (int y = 0; y < area.h; ++y)
        for (int x = 0; x < area.w; ++x) {
            const int dx = area.x + x, dy = area.y + y;
            const float selected = sel.empty() ? 1.0f : sel.at(dx, dy) / 255.0f;
            if (selected <= 0) continue;
            float gray = 1;
            if (plane) {
                gray = static_cast<float>(plane->plane.pixelAt(dx, dy).r) / 255.0f;
            } else {
                const QColor c = image.pixelColor(dx, dy);
                if (c.alpha() == 0) continue;
                const auto over = [&c](float v) { return v * c.alphaF() + (1 - c.alphaF()); }; // sur fond blanc
                const std::array<float, 3> rgb{over(c.redF()), over(c.greenF()), over(c.blueF())};
                gray = single >= 0 ? tones[(static_cast<size_t>(y) * static_cast<size_t>(area.w) + static_cast<size_t>(x)) * parts + static_cast<size_t>(single)]
                       // Déjà un gris ; un contour de cadre ou le fond d'un plan de travail reste en couleurs
                       : native && c.red() == c.green() && c.green() == c.blue() ? rgb[0] : img::workingGray(rgb);
            }
            amount[static_cast<size_t>(y) * static_cast<size_t>(area.w) + static_cast<size_t>(x)] = (1 - gray) * selected;
        }
    auto tip = img::makeBrushTip(amount, area.w, area.h);
    if (!tip) {
        QMessageBox::warning(this, QStringLiteral("Imagine"), tr("Impossible de terminer la commande, car la zone sélectionnée est vide."));
        return;
    }
    img::BrushPreset preset;
    preset.brush.tip = tip;
    preset.brush.size = static_cast<float>(std::max(tip->width, tip->height));
    preset.brush.spacing = 0.10f; // pas d'une forme définie dans PhotoCraft
    preset.brush.pressureSize = false;
    const QString name0 = s->path().isEmpty() ? QString() : s->title();
    QString name = BrushLibrary::instance().nextName(name0);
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
    preset.name = preset.brush.tipName = name.toStdString();
    // La nouvelle forme devient celle de l'outil s'il prend une pointe échantillonnée, sinon du Pinceau, avec sa taille ;
    // la Gomme en mode Pavé passe en mode Pinceau (règles de PhotoCraft, #18237)
    if (!tools_.takesSampledTip()) setTool(Tool::Brush);
    if (tools_.tool == Tool::Eraser && tools_.eraserMode == EraserMode::Block) tools_.eraserMode = EraserMode::Brush;
    int rank = 0;
    while (BrushLibrary::instance().indexOf(preset.name, rank) >= 0) ++rank;
    tools_.pickBrushPreset(preset, rank);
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
    tools_.toolPreset = p.name;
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
    if (ToolPresetLibrary::instance().presets().size() >= ToolPresetLibrary::MaxPresets) {
        QMessageBox::warning(this, tr("Nouvel outil prédéfini"), ToolPresetLibrary::tr("La bibliothèque est limitée à 1 000 outils prédéfinis."));
        return;
    }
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
        name->setMaxLength(255);
        name->selectAll();
        form->addRow(tr("Nom :"), name);
        QCheckBox* color = nullptr;
        if (toolPaintsColor(tool)) {
            form->addRow(color = new QCheckBox(tr("Inclure la couleur")));
            color->setChecked(tool != Tool::Brush || brushPresetColor_);
        }
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        form->addRow(buttons);
        const auto validate = [name, buttons] {
            const auto& presets = ToolPresetLibrary::instance().presets();
            const QString typed = name->text().trimmed();
            QString reason;
            if (typed.isEmpty()) reason = tr("Saisissez un nom pour l'outil prédéfini.");
            else if (presets.size() >= 1000) reason = tr("La liste des outils prédéfinis est pleine. Supprimez d'abord des outils prédéfinis.");
            else if (std::any_of(presets.begin(), presets.end(), [&](const ToolPreset& p) { return !typed.compare(p.name, Qt::CaseInsensitive); }))
                reason = tr("Un outil prédéfini porte déjà ce nom.");
            buttons->button(QDialogButtonBox::Ok)->setToolTip(reason);
            buttons->button(QDialogButtonBox::Ok)->setEnabled(reason.isEmpty());
            return reason.isEmpty();
        };
        connect(name, &QLineEdit::textChanged, &dlg, validate);
        validate();
        connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        if (dlg.exec() != QDialog::Accepted || !validate()) return;
        preset.name = name->text().trimmed();
        withColor = color && color->isChecked();
        if (tool == Tool::Brush) brushPresetColor_ = withColor;
    }
    if (withColor && toolPaintsColor(tool)) preset.color = tools_.foreground;
    ToolPresetLibrary::instance().add(std::move(preset));
}

// Calque › Renommer avec plusieurs calques choisis : un nom pour tous, numérotés à la demande (PhotoCraft rename_layers_ui)
void MainWindow::renameLayersDialog(Session& s)
{
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Renommer les calques"));
    auto* form = new QFormLayout(&dlg);
    const img::Layer* active = s.doc().activeLayer();
    auto* name = new QLineEdit(active ? QString::fromStdString(active->name) : QString());
    name->selectAll();
    auto* number = new QCheckBox(tr("Numéroter les calques"));
    auto* start = new QSpinBox;
    start->setRange(0, 999999999);
    start->setValue(1);
    auto* digits = new QSpinBox;
    digits->setRange(1, 9);
    digits->setValue(3);
    for (QSpinBox* b : {start, digits}) {
        b->setEnabled(false);
        connect(number, &QCheckBox::toggled, b, &QWidget::setEnabled);
    }
    form->addRow(tr("Nom :"), name);
    form->addRow(number);
    form->addRow(tr("Commencer à :"), start);
    form->addRow(tr("Chiffres :"), digits);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(name, &QLineEdit::textChanged, buttons, [buttons](const QString& t) { buttons->button(QDialogButtonBox::Ok)->setEnabled(!t.trimmed().isEmpty()); });
    form->addRow(buttons);
    if (dlg.exec() == QDialog::Accepted) s.renameSelectedLayers(name->text(), number->isChecked(), start->value(), digits->value());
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
    // Une zone entièrement transparente est refusée (PhotoCraft)
    bool visible = false;
    for (size_t i = 3; i < pattern->rgba.size() && !visible; i += 4) visible = pattern->rgba[i] > 0;
    if (!visible) {
        QMessageBox::warning(this, QStringLiteral("Imagine"), tr("Impossible d'exécuter la commande Définir un motif : la zone sélectionnée est vide."));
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

// Le panneau id d'une colonne d'icônes suit l'état de son panneau ADS : ouvert, il quitte la colonne ; fermé
// (bouton de fermeture, espace de travail, disposition relue), il y revient. Un panneau ordinaire n'y garde pas de place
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

void MainWindow::setObjectPreviewKeys(const QStringList& keys)
{
    if (!objectPreviewHeld_.isEmpty()) holdObjectPreview(false);
    objectPreviewKeys_.clear();
    QStringList names;
    for (const auto& key : keys) {
        const QKeySequence seq(key, QKeySequence::PortableText);
        if (seq.count() != 1 || seq[0].key() == Qt::Key_unknown || objectPreviewKeys_.contains(seq[0])) continue;
        objectPreviewKeys_ << seq[0];
        names << seq.toString(QKeySequence::NativeText);
        if (names.size() > maxShortcutAlternates) break;
    }
    optionsBar_->setObjectPreviewKey(names.join(QStringLiteral(" · ")));
}

void MainWindow::holdObjectPreview(bool down)
{
    if (!down) objectPreviewHeld_.clear();
    tools_.object.showAll = down;
    optionsBar_->refresh();
    if (CanvasWidget* c = currentCanvas()) c->toolChanged();
}

// Changer d'outil enlève la surbrillance de l'outil prédéfini d'un autre outil ; une touche tenue la laisse, puisqu'elle
// rendra l'outil (PhotoCraft #27037)
void MainWindow::dropOtherToolPreset()
{
    if (tools_.toolPreset.isEmpty()) return;
    const Tool chosen = heldTool_ ? heldTool_->previous : tools_.tool;
    const auto& presets = ToolPresetLibrary::instance().presets();
    const auto at = std::ranges::find(presets, tools_.toolPreset, &ToolPreset::name);
    if (at == presets.end() || at->tool == chosen) return;
    tools_.toolPreset.clear();
    if (toolPresetsPanel_) toolPresetsPanel_->mark();
}

void MainWindow::activateToolKey(char key, bool shift)
{
    auto* canvas = currentCanvas();
    // Laisser le trait en cours à l’outil qui l’a commencé.
    if (canvas && canvas->pointerBusy()) return;
    const Tool before = tools_.tool;
    auto held = std::move(heldTool_);
    heldTool_.reset();
    QElapsedTimer press;
    press.start();
    // Une fois su si la touche est tenue ou l'outil choisi pour de bon
    const auto settled = qScopeGuard([this] { dropOtherToolPreset(); });
    {
        const QScopedValueRollback<bool> down(toolKeyDown_, true);
        toolBox_->selectByKey(key, shift);
    }
    if (!canvas || canvas != currentCanvas() || shift || !prefs_.springTools) return;
    if (tools_.tool == Tool::Hand) { // déjà choisi ou non, sa touche tenue donne la vue d'ensemble
        tools_.handKeyHeld = true;
        handKey_ = key;
    }
    if (held && held->canvas == canvas && held->active == before && !held->keys.isEmpty()) {
        held->keys.insert(key);
        held->used = true;
        held->active = tools_.tool;
        heldTool_ = std::move(held);
    } else if (before != tools_.tool && !toolBindings(before).contains(QString(QLatin1Char(key)))) {
        heldTool_ = ToolHold{before, tools_.tool, canvas, {key}, press};
    }
}

void MainWindow::finishToolHold()
{
    if (!heldTool_ || !heldTool_->keys.isEmpty()) return;
    CanvasWidget* c = heldTool_->canvas;
    if (!c || c != currentCanvas() || !prefs_.springTools || tools_.tool != heldTool_->active ||
        c->isEditingText() || c->isTransforming() || c->cropPending() || c->perspectiveQuad()) {
        // La saisie ou le cadre en cours appartient désormais à l'outil choisi.
        heldTool_.reset();
        dropOtherToolPreset();
        return;
    }
    if (c->pointerBusy()) return; // attendre aussi la fin du geste au stylet ou à la souris
    const auto previous = heldTool_->previous;
    heldTool_.reset();
    setTool(previous);
}

void MainWindow::keyPressEvent(QKeyEvent* e)
{
    // Les champs de saisie ont d'abord reçu la touche.
    if (objectPreviewKeys_.contains(e->keyCombination()) && tools_.tool == Tool::ObjectSelection && currentCanvas()) {
        if (!e->isAutoRepeat()) {
            objectPreviewHeld_.insert(e->key());
            if (objectPreviewHeld_.size() == 1) holdObjectPreview(true);
        }
        return;
    }
    // Sans document, Coller est grisée : sa touche arrive ici
    if (!currentCanvas() && !e->isAutoRepeat() && commands_[QStringLiteral("edit.paste")]->shortcuts().contains(QKeySequence(e->keyCombination())) &&
        pasteAsDocument())
        return;
    QMainWindow::keyPressEvent(e);
}

void MainWindow::keyReleaseEvent(QKeyEvent* e)
{
    if (e->key() == handKey_ && !e->isAutoRepeat()) tools_.handKeyHeld = false;
    if (heldTool_ && heldTool_->keys.contains(e->key())) {
        if (!e->isAutoRepeat()) {
            heldTool_->keys.remove(e->key());
            if (heldTool_->keys.isEmpty()) {
                if (!heldTool_->used && heldTool_->since.elapsed() < prefs_.springTimingMs) {
                    heldTool_.reset();
                    dropOtherToolPreset();
                } else {
                    finishToolHold();
                }
            }
        }
        return;
    }
    // La touche de modification peut avoir été relâchée avant la lettre.
    if (objectPreviewHeld_.contains(e->key())) {
        if (!e->isAutoRepeat()) {
            objectPreviewHeld_.remove(e->key());
            if (objectPreviewHeld_.isEmpty()) holdObjectPreview(false);
        }
        return;
    }
    QMainWindow::keyReleaseEvent(e);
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
        windowHandle()->installEventFilter(new FrameEdges(this));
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

// Titre de la barre comme PhotoCraft : le nom du document, suivi d'un point s'il n'est pas enregistré
std::vector<CanvasWidget*> MainWindow::viewsOf(const Session* session) const
{
    std::vector<CanvasWidget*> out;
    for (int i = 0; i < area_->count(); ++i)
        if (CanvasWidget* c = canvasAt(i); c && c->session() == session) out.push_back(c);
    std::ranges::sort(out, {}, &CanvasWidget::serial); // leur ordre d'ouverture, où que soient leurs onglets
    return out;
}

QString MainWindow::viewTitle(CanvasWidget* canvas) const
{
    const auto views = viewsOf(canvas->session());
    const QString& title = canvas->session()->title();
    return views.size() < 2 ? title : QStringLiteral("%1:%2").arg(title).arg(std::ranges::find(views, canvas) - views.begin() + 1);
}

void MainWindow::updateWindowTitle()
{
    Session* s = currentSession();
    setWindowTitle(s ? viewTitle(currentCanvas()) + (s->isModified() ? QStringLiteral("  \u2022") : QString()) : QStringLiteral("Imagine"));
}

// L'auteur et la couleur de la note choisie dans la barre de l'outil Annotation
void MainWindow::showSelectedNote()
{
    const Session* s = currentSession();
    const int i = s ? s->selectedNote() : -1;
    optionsBar_->showNote(i >= 0 ? &s->doc().notes[static_cast<size_t>(i)] : nullptr);
}

void MainWindow::currentChanged()
{
    if (scaleDialog_ && scaleDialog_->parentWidget() != currentCanvas()) scaleDialog_->reject();
    if (findReplace_ && findReplace_->canvas() != currentCanvas()) findReplace_->reject(); // elle est à son document
    setHomeVisible(tabs_->count() == 0 && prefs_.autoShowHome);
    if (familyCanvas_) familyCanvas_->previewTextFamily({});
    familyCanvas_ = nullptr;
    if (!settleTransforms(currentCanvas())) return; // la transformation d'un autre document est validée
    for (int i = 0; i < tabs_->count(); ++i)
        if (auto* c = canvasAt(i); c && c != currentCanvas() && c->cropPending()) c->cancelCrop();
    Session* s = currentSession();
    diagnostics::record("document.activated", s, &tools_);
    if (s && s->hasPendingPlaces()) QTimer::singleShot(0, this, &MainWindow::placeNextFile);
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
    symmetryChanged();
    optionsBar_->showCount(s ? &s->doc() : nullptr);
    showSelectedNote();
    syncArtboardOptions();
    updateProperties();
    if (CanvasWidget* c = currentCanvas()) {
        c->toolChanged();
        c->takeTextEdit();
    }
    updateWindowTitle();
    updateStatus();
    updateActions();
    updateTaskBar();
}

void MainWindow::showProperties()
{
    showPanel(QStringLiteral("properties"));
}

namespace {
// Un tracé d'un seul rectangle droit (cadre mesuré par PhotoCraft)
bool frameIsRectangle(const img::Path& p)
{
    if (p.subpaths.size() != 1 || p.subpaths[0].knots.size() != 4) return false;
    const auto cb = p.controlBounds();
    if (!cb) return false;
    for (const img::Knot& k : p.subpaths[0].knots) {
        if (!(k.in == k.anchor && k.out == k.anchor)) return false;
        const bool onX = k.anchor.x == (*cb)[0] || k.anchor.x == (*cb)[2], onY = k.anchor.y == (*cb)[1] || k.anchor.y == (*cb)[3];
        if (!onX || !onY) return false;
    }
    return true;
}
} // namespace

TypeTaskBar* MainWindow::typeTaskBar() const
{
    return qobject_cast<TypeTaskBar*>(taskBar_.data());
}

ContextTaskBar* MainWindow::buildTaskBar(const QString& kind, CanvasWidget* c)
{
    const auto cmd = [this](const char* id) { return commands_.value(QLatin1String(id)); };
    ContextTaskBar* bar = nullptr;
    if (kind == QLatin1String("type")) {
        auto* t = new TypeTaskBar(&tools_, dynamicText_, c);
        connect(t, &TypeTaskBar::familyHovered, this, &MainWindow::previewTextFamily);
        connect(t, &TypeTaskBar::warpRequested, this, [this] { commands_[QStringLiteral("type.warpText")]->trigger(); });
        connect(t, &TypeTaskBar::changed, this, [this] {
            optionsBar_->refresh();
            emit optionsBar_->textOptionsChanged();
        });
        connect(t, &TypeTaskBar::sizesHeld, this, [this, c, held = std::make_shared<std::vector<std::pair<uint64_t, img::TextContent>>>()](bool restore) {
            Session* s = c->session();
            if (!restore) {
                held->clear();
                if (const auto* text = c->editedContent()) held->emplace_back(0, *text);
                else
                    for (int i : s->doc().selectedLayers())
                        if (const auto& l = s->doc().layer(i); l.text) held->emplace_back(l.uid, *l.text);
                return;
            }
            if (c->isEditingText()) {
                if (!held->empty()) c->editText([&](img::TextContent& to, size_t, size_t) { to = held->front().second; });
            } else {
                for (const auto& [uid, text] : *held)
                    for (int i = 0; i < s->doc().layerCount(); ++i)
                        if (s->doc().layer(i).uid == uid) s->setLayerText(i, text);
                s->commitText(tr("Modifier le calque de texte"));
            }
            syncTextOptions();
        });
        bar = t;
    } else if (kind == QLatin1String("gradient")) {
        auto* b = new GradientTaskBar(c, &tools_);
        connect(b, &GradientTaskBar::propertiesRequested, this, &MainWindow::showProperties);
        bar = b;
    } else if (kind == QLatin1String("transform")) {
        // Transformation manuelle (PhotoCraft #16756) : les quatre transformations toutes faites, Annuler et Terminé ;
        // pas de menu ⋯ (Fenêtre › Barre des tâches contextuelle la masque)
        auto* b = new CommandTaskBar(QStringLiteral("transformTaskBar"), c);
        b->addCommand(cmd("edit.transform.rotate90Ccw"), "rotate-ccw", tr("Rotation de 90° antihoraire"));
        b->addCommand(cmd("edit.transform.rotate90Cw"), "rotate-cw", tr("Rotation de 90° horaire"));
        b->addCommand(cmd("edit.transform.flipHorizontal"), "flip-horizontal-2", tr("Symétrie axe horizontal"));
        b->addCommand(cmd("edit.transform.flipVertical"), "flip-vertical-2", tr("Symétrie axe vertical"));
        QToolButton* cancel = b->addText(tr("Annuler"), QStringLiteral("transformTaskBarCancel"));
        QToolButton* done = b->addText(tr("Terminé"), QStringLiteral("transformTaskBarDone"));
        connect(cancel, &QToolButton::clicked, this, [this] {
            if (CanvasWidget* v = currentCanvas()) v->cancelTransform();
        });
        connect(done, &QToolButton::clicked, this, [this] {
            if (CanvasWidget* v = currentCanvas()) v->applyTransform();
        });
        bar = b;
    } else if (kind == QLatin1String("selection")) {
        // Sélection (PhotoCraft #16752) : Modifier la sélection, Inverser, Créer un masque, Remplir, Créer un calque de
        // réglage, ⋯, Désélectionner
        auto* b = new CommandTaskBar(QStringLiteral("selectionTaskBar"), c);
        b->addMenu("brush", tr("Modifier la sélection"),
                   {cmd("select.transformSelection"), cmd("select.modify.border"), cmd("select.modify.smooth"), cmd("select.modify.expand"),
                    cmd("select.modify.contract"), cmd("select.modify.feather"), cmd("select.selectAndMask")});
        b->addCommand(cmd("select.inverse"), "squares-exclude", tr("Inverser la sélection"));
        b->addCommand(cmd("layer.layerMask.revealSelection"), "circle-dot", tr("Créer un masque à partir de la sélection"));
        b->addCommand(cmd("edit.fill"), "paint-bucket", tr("Remplir"));
        QList<QAction*> adjustments; // les lignes de Calque › Nouveau calque de réglage
        for (const MenuEntry& e : kMenus)
            if (!std::strcmp(e.pathEn, "Layer/New Adjustment Layer")) adjustments << (std::strcmp(e.id, "---") ? cmd(e.id) : nullptr);
        b->addMenu("contrast", tr("Nouveau calque de réglage"), adjustments);
        b->more();
        b->addCommand(cmd("select.deselect"), nullptr, tr("Désélectionner"));
        bar = b;
    } else if (kind == QLatin1String("crop")) {
        // Recadrage (PhotoCraft #10890) : la liste des paramètres prédéfinis de la barre d'options (les deux restent
        // d'accord), Redresser, ⋯, puis Annuler et Terminé pendant un recadrage en attente. Le Remplissage génératif de
        // Photoshop n'y est pas (IA).
        auto* b = new CommandTaskBar(QStringLiteral("cropTaskBar"), c);
        auto* presets = new QComboBox;
        presets->setObjectName(QStringLiteral("cropTaskBarPreset"));
        presets->setToolTip(optionsBar_->cropPresetCombo()->toolTip());
        presets->setModel(optionsBar_->cropPresetCombo()->model());
        presets->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        presets->setMinimumContentsLength(14);
        presets->setCurrentIndex(optionsBar_->cropPresetCombo()->currentIndex());
        connect(presets, &QComboBox::activated, this, [this](int i) {
            optionsBar_->cropPresetCombo()->setCurrentIndex(i);
            optionsBar_->chooseCropPreset(i);
        });
        connect(optionsBar_->cropPresetCombo(), &QComboBox::currentIndexChanged, presets, [presets](int i) {
            if (presets->currentIndex() != i) presets->setCurrentIndex(i);
        });
        b->addWidget(presets);
        QToolButton* straighten = b->addText(QString(), QStringLiteral("cropTaskBarStraighten"), "ruler");
        straighten->setToolButtonStyle(Qt::ToolButtonIconOnly);
        straighten->setToolTip(tr("Redresser"));
        straighten->setCheckable(true);
        QToolButton* option = optionsBar_->cropStraightenButton();
        straighten->setChecked(option->isChecked());
        connect(straighten, &QToolButton::clicked, option, [option, straighten] {
            if (option->isChecked() != straighten->isChecked()) option->click();
        });
        connect(option, &QToolButton::toggled, straighten, [straighten](bool on) {
            const QSignalBlocker block(straighten);
            straighten->setChecked(on);
        });
        b->more();
        connect(b->addText(tr("Annuler"), QStringLiteral("cropTaskBarCancel")), &QToolButton::clicked, this, [this] {
            if (CanvasWidget* v = currentCanvas()) v->cancelCrop();
            updateTaskBar();
        });
        connect(b->addText(tr("Terminé"), QStringLiteral("cropTaskBarDone")), &QToolButton::clicked, this, [this] {
            if (CanvasWidget* v = currentCanvas()) v->commitCrop();
            updateTaskBar();
        });
        bar = b;
    } else if (kind == QLatin1String("frame")) {
        // Cadre (PhotoCraft #19676) : Importer ou Remplacer l'image, ajustement du cadre et de son contenu, contour du
        // cadre (couleur, épaisseur, alignement) ; le menu ⋯ commence par Plus de propriétés (#19679)
        auto* b = new CommandTaskBar(QStringLiteral("frameTaskBar"), c);
        Session* s = c->session();
        const int frame = s->doc().active();
        const bool filled = img::frameContent(s->doc(), frame) >= 0, locked = img::frameLocked(s->doc(), frame);
        connect(b->addText(filled ? tr("Remplacer l'image…") : tr("Importer une image…"), QStringLiteral("frameTaskBarPlace")), &QToolButton::clicked, this,
                [this] { commands_[QStringLiteral("file.placeEmbedded")]->trigger(); });
        if (filled) {
            QList<QAction*> fits;
            const std::pair<img::FrameFit, QString> rows[] = {{img::FrameFit::Fill, tr("Remplir le cadre proportionnellement")},
                                                              {img::FrameFit::FrameToContent, tr("Adapter le cadre au contenu")},
                                                              {img::FrameFit::Center, tr("Centrer le contenu dans le cadre")}};
            for (const auto& [how, label] : rows) {
                auto* a = new QAction(label, b);
                connect(a, &QAction::triggered, this, [this, frame, how = how] {
                    if (Session* ss = idleSession()) {
                        if (const QString refused = ss->fitFrame(frame, how, tools_.transformInterpolation()); !refused.isEmpty()) statusBar()->showMessage(refused, 4000);
                    }
                });
                fits << a;
            }
            QToolButton* fit = b->addMenu("ratio", tr("Choisir comment le cadre et son contenu s'ajustent l'un à l'autre"), fits);
            fit->setObjectName(QStringLiteral("frameTaskBarFit"));
        }
        // Contour du cadre choisi
        const std::optional<img::ShapeStroke> st = s->doc().layer(frame).stroke;
        auto* color = new QToolButton;
        color->setObjectName(QStringLiteral("frameTaskBarStroke"));
        color->setToolTip(tr("Définir le type de contour du cadre"));
        color->setFixedSize(26, 20);
        color->setPopupMode(QToolButton::InstantPopup);
        color->setStyleSheet(st ? QStringLiteral("QToolButton { background: %1; border: 1px solid #888; }")
                                      .arg(QColor::fromRgbF(st->color[0], st->color[1], st->color[2]).name())
                                : QStringLiteral("QToolButton { background: white; border: 1px solid #888; }"));
        const auto setStroke = [this, frame](const std::function<void(std::optional<img::ShapeStroke>&)>& edit) {
            Session* ss = idleSession();
            if (!ss || frame >= ss->doc().layerCount()) return;
            std::optional<img::ShapeStroke> next = ss->doc().layer(frame).stroke;
            edit(next);
            ss->setFrameStroke(frame, next);
        };
        auto* strokeMenu = new QMenu(color);
        strokeMenu->addAction(tr("Aucune couleur"), this, [setStroke] { setStroke([](std::optional<img::ShapeStroke>& x) { x.reset(); }); });
        strokeMenu->addAction(tr("Couleur…"), this, [this, setStroke, st] {
            const QColor start = st ? QColor::fromRgbF(st->color[0], st->color[1], st->color[2]) : QColor(Qt::black);
            const QColor picked = ColorPickerDialog::getColor(start, this, tr("Sélecteur de couleurs (Couleur du contour)"));
            if (!picked.isValid()) return;
            setStroke([&](std::optional<img::ShapeStroke>& x) {
                if (!x) x = img::ShapeStroke{};
                x->color = {static_cast<float>(picked.redF()), static_cast<float>(picked.greenF()), static_cast<float>(picked.blueF())};
            });
        });
        color->setMenu(strokeMenu);
        b->addWidget(color);
        auto* width = new QDoubleSpinBox;
        width->setObjectName(QStringLiteral("frameTaskBarStrokeWidth"));
        width->setRange(0, 288);
        width->setDecimals(2);
        width->setSuffix(tr(" px"));
        width->setKeyboardTracking(false);
        width->setToolTip(tr("Définir l'épaisseur du contour du cadre"));
        width->setValue(st ? st->width : 0);
        connect(width, &QDoubleSpinBox::valueChanged, this, [setStroke](double v) {
            setStroke([v](std::optional<img::ShapeStroke>& x) {
                if (!x) x = img::ShapeStroke{};
                x->width = static_cast<float>(v);
            });
        });
        b->addWidget(width);
        auto* align = new QComboBox;
        align->setObjectName(QStringLiteral("frameTaskBarStrokeAlign"));
        align->addItems({tr("Intérieur"), tr("Centre"), tr("Extérieur")});
        align->setToolTip(tr("Définir le type d'alignement du contour"));
        align->setCurrentIndex(st ? static_cast<int>(st->align) : 0);
        connect(align, &QComboBox::activated, this, [setStroke](int i) {
            setStroke([i](std::optional<img::ShapeStroke>& x) {
                if (!x) x = img::ShapeStroke{};
                x->align = static_cast<img::StrokeAlign>(i);
            });
        });
        b->addWidget(align);
        // Cadre verrouillé (position ou tout) : le contour ne se change pas
        for (QWidget* w : {static_cast<QWidget*>(color), static_cast<QWidget*>(width), static_cast<QWidget*>(align)}) w->setEnabled(!locked);
        auto* props = new QAction(tr("Plus de propriétés"), b);
        connect(props, &QAction::triggered, this, [this] { showProperties(); });
        b->more({}, {props});
        bar = b;
    } else if (kind == QLatin1String("shape")) {
        // Calque de forme (PhotoCraft #16755, rectangle dynamique seul sélectionné) : Fond et Contour, épaisseur et type
        // du contour, Rayon des angles (tous, puis chaque angle), Dupliquer le calque, Plus de propriétés, puis ⋯
        auto* b = new CommandTaskBar(QStringLiteral("shapeTaskBar"), c);
        Session* s = c->session();
        const int index = s->doc().active();
        const img::Layer& l = s->doc().layer(index);
        const bool locked = l.pixelsLocked();
        const auto rgb = [](const std::array<float, 3>& x) { return QColor::fromRgbF(x[0], x[1], x[2]); };
        const auto chip = [&](const char* name, const QString& tip, std::optional<QColor> color) {
            auto* w = new QToolButton;
            w->setObjectName(QLatin1String(name));
            w->setToolTip(tip);
            w->setAccessibleName(tip);
            w->setFixedSize(26, 20);
            w->setStyleSheet(QStringLiteral("QToolButton { background: %1; border: 1px solid #888; }").arg(color ? color->name() : QStringLiteral("white")));
            return w;
        };
        const auto shapeLayer = [this, index]() -> Session* {
            Session* ss = idleSession();
            return ss && index < ss->doc().layerCount() && ss->doc().layer(index).shape ? ss : nullptr;
        };
        std::vector<QWidget*> editors;
        // Fond : la couleur unie du calque
        const bool solid = l.fill && l.fill->kind == img::FillContent::Kind::Solid;
        auto* fill = chip("shapeTaskBarFill", tr("Définir le type de fond de la forme"), solid ? std::optional(rgb(l.fill->color)) : std::nullopt);
        connect(fill, &QToolButton::clicked, this, [this, shapeLayer, index] {
            Session* ss = shapeLayer();
            if (!ss || !ss->doc().layer(index).fill) return;
            const QColor picked = ColorPickerDialog::getColor(codedColor(ss->doc().layer(index).fill->color), this, tr("Sélecteur de couleurs (couleur de fond)"), true);
            if (picked.isValid() && (ss = shapeLayer()))
                ss->setShapeColor(index, toToolColor(picked));
        });
        b->addWidget(new QLabel(tr("Fond")));
        b->addWidget(fill);
        // Contour : couleur, dégradé, motif ou aucun, épaisseur, type
        const std::optional<img::ShapeStroke> st = l.stroke;
        const auto setStroke = [shapeLayer, index](const std::function<void(std::optional<img::ShapeStroke>&)>& edit) {
            Session* ss = shapeLayer();
            if (!ss) return;
            std::optional<img::ShapeStroke> next = ss->doc().layer(index).stroke;
            edit(next);
            if (next != ss->doc().layer(index).stroke) ss->setShapeStroke(index, next);
        };
        auto* stroke = chip("shapeTaskBarStroke", tr("Définir le type de contour de la forme"), st ? std::optional(rgb(st->color)) : std::nullopt);
        setupShapeStrokeMenu(stroke, this, s, index, &tools_, QStringLiteral("shapeTaskBarStroke"));
        b->addWidget(new QLabel(tr("Contour")));
        b->addWidget(stroke);
        auto* width = new QDoubleSpinBox;
        width->setObjectName(QStringLiteral("shapeTaskBarStrokeWidth"));
        width->setRange(0, 1000);
        width->setDecimals(2);
        width->setSuffix(tr(" px"));
        width->setKeyboardTracking(false);
        width->setToolTip(tr("Épaisseur du contour"));
        width->setAccessibleName(width->toolTip());
        width->setValue(st ? st->width : 0);
        connect(width, &QDoubleSpinBox::valueChanged, this, [setStroke](double v) {
            setStroke([v](std::optional<img::ShapeStroke>& x) {
                if (!x && v <= 0) return; // 0 sur une forme sans contour : rien ne change
                if (!x) x = img::ShapeStroke{};
                if (v <= 0) x.reset();
                else x->width = static_cast<float>(v);
            });
        });
        b->addWidget(width);
        auto* type = new QComboBox;
        type->setObjectName(QStringLiteral("shapeTaskBarStrokeType"));
        type->addItems({tr("Trait plein"), tr("Tirets"), tr("Points"), tr("Autre…")});
        type->setToolTip(tr("Définir le type de contour de la forme"));
        type->setCurrentIndex(st ? strokeDashIndex(*st) : 0);
        type->setEnabled(st.has_value());
        connect(type, &QComboBox::activated, this, [this, type, setStroke](int i) {
            setStroke([this, type, i](std::optional<img::ShapeStroke>& x) {
                if (!x) return;
                if (i == 3) {
                    if (!editStrokeDashes(this, x->dashes, x->dashOffset, x->cap)) type->setCurrentIndex(strokeDashIndex(*x));
                    return;
                }
                x->dashes = img::strokeDashes(i);
                x->dashOffset = 0;
                if (i == 2) x->cap = img::LineCap::Round;
            });
        });
        b->addWidget(type);
        // Rayon des angles : une fenêtre avec le rayon de tous les angles, puis Haut gauche, Haut droit, Bas gauche,
        // Bas droit (rayons rangés haut gauche, haut droit, bas droit, bas gauche)
        const img::LiveShape live = *img::liveShape(*l.vmask);
        auto* corners = new QToolButton;
        corners->setObjectName(QStringLiteral("shapeTaskBarCorners"));
        corners->setIcon(icons::get("scan"));
        corners->setToolTip(tr("Rayon des angles"));
        corners->setAccessibleName(corners->toolTip());
        corners->setAutoRaise(true);
        corners->setPopupMode(QToolButton::InstantPopup);
        auto* cornersMenu = new QMenu(corners);
        auto* form = new QWidget;
        auto* grid = new QFormLayout(form);
        const auto editRadii = [shapeLayer, index](const std::function<void(std::array<double, 4>&)>& edit) {
            Session* ss = shapeLayer();
            if (!ss || !ss->doc().layer(index).vmask) return;
            const img::LiveShape* cur = img::liveShape(*ss->doc().layer(index).vmask);
            if (!cur) return;
            img::LiveShape n = *cur;
            edit(n.radii);
            ss->editLiveShape(index, n);
        };
        const bool equal = live.radii[0] == live.radii[1] && live.radii[1] == live.radii[2] && live.radii[2] == live.radii[3];
        const auto radius = [&](const char* name, const QString& label, double value, int corner) {
            auto* f = new QDoubleSpinBox;
            f->setObjectName(QLatin1String(name));
            f->setRange(0, 150000);
            f->setDecimals(2);
            f->setSuffix(tr(" px"));
            f->setKeyboardTracking(false);
            f->setAccessibleName(label);
            f->setValue(value);
            connect(f, &QDoubleSpinBox::valueChanged, this, [editRadii, corner](double r) {
                editRadii([r, corner](std::array<double, 4>& radii) {
                    if (corner < 0) radii = {r, r, r, r};
                    else radii[static_cast<size_t>(corner)] = r;
                });
            });
            grid->addRow(label, f);
            return f;
        };
        // Rayons différents : le champ commun reste vide
        QDoubleSpinBox* all = radius("shapeTaskBarRadius", tr("Rayon des angles"), live.radii[0], -1);
        if (!equal) {
            if (auto* edit = all->findChild<QLineEdit*>()) edit->clear();
        }
        radius("shapeTaskBarRadiusTopLeft", tr("Haut gauche"), live.radii[0], 0);
        radius("shapeTaskBarRadiusTopRight", tr("Haut droit"), live.radii[1], 1);
        radius("shapeTaskBarRadiusBottomLeft", tr("Bas gauche"), live.radii[3], 3);
        radius("shapeTaskBarRadiusBottomRight", tr("Bas droit"), live.radii[2], 2);
        auto* holder = new QWidgetAction(cornersMenu);
        holder->setDefaultWidget(form);
        cornersMenu->addAction(holder);
        corners->setMenu(cornersMenu);
        b->addWidget(corners);
        // Calque verrouillé (pixels ou tout) : la forme ne se change pas
        for (QWidget* w : {static_cast<QWidget*>(fill), static_cast<QWidget*>(stroke), static_cast<QWidget*>(width), static_cast<QWidget*>(type),
                           static_cast<QWidget*>(corners)})
            if (locked) w->setEnabled(false);
        // Dupliquer le calque sans boîte de dialogue (layer.duplicate de PhotoCraft), Plus de propriétés
        auto* dup = new QAction(tr("Dupliquer le calque"), b);
        connect(dup, &QAction::triggered, this, [this] {
            if (Session* ss = idleSession()) ss->duplicateLayer();
        });
        b->addCommand(dup, "copy", tr("Dupliquer le calque"))->setObjectName(QStringLiteral("shapeTaskBarDuplicate"));
        auto* props = new QAction(tr("Plus de propriétés"), b);
        connect(props, &QAction::triggered, this, [this] { showProperties(); });
        b->addCommand(props, "sliders-horizontal", tr("Plus de propriétés"))->setObjectName(QStringLiteral("shapeTaskBarProperties"));
        b->more();
        bar = b;
    } else if (kind == QLatin1String("adjustmentBrush")) {
        auto* b = new CommandTaskBar(QStringLiteral("adjustmentTaskBar"), c);
        optionsBar_->addAdjustmentBrushControls(b);
        auto* props = b->addText({}, "adjustmentTaskProperties", "sliders-horizontal");
        props->setToolTip(tr("Propriétés"));
        props->setAccessibleName(props->toolTip());
        connect(props, &QToolButton::clicked, this, &MainWindow::showProperties);
        b->more();
        bar = b;
    } else if (kind == QLatin1String("mask")) {
        // Masque de fusion (PhotoCraft #16753) : Soustraire du masque, Ajouter au masque, Propriétés du masque, Activer ou
        // Désactiver le masque, Affichage du masque, puis ⋯ (Réinitialiser, Inverser, Charger comme sélection, Propriétés)
        auto* b = new CommandTaskBar(QStringLiteral("maskTaskBar"), c);
        const auto paint = [this](bool subtract) {
            // L'outil Pinceau, noir sur blanc pour retirer, blanc sur noir pour ajouter ; pas d'état d'historique
            setTool(Tool::Brush);
            tools_.foreground = subtract ? Qt::black : Qt::white;
            tools_.background = subtract ? Qt::white : Qt::black;
            colorsChanged();
        };
        connect(b->addText(tr("Soustraire du masque"), QStringLiteral("maskTaskBarSubtract"), "minus"), &QToolButton::clicked, this, [paint] { paint(true); });
        connect(b->addText(tr("Ajouter au masque"), QStringLiteral("maskTaskBarAdd"), "plus"), &QToolButton::clicked, this, [paint] { paint(false); });
        // Propriétés du masque : Densité et Contour progressif (comme le panneau Propriétés), puis Sélectionner et masquer
        QToolButton* props = b->addMenu("sliders-horizontal", tr("Propriétés du masque"), {});
        props->setObjectName(QStringLiteral("maskTaskBarProperties"));
        QMenu* popup = props->menu();
        connect(popup, &QMenu::aboutToShow, this, [this, popup] {
            popup->clear();
            Session* s = currentCanvas() ? currentCanvas()->session() : nullptr;
            const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
            if (!l || !l->mask) return;
            auto* box = new QWidget;
            auto* v = new QVBoxLayout(box);
            v->setContentsMargins(10, 8, 10, 4);
            PropertiesPanel::maskSliders(box, v, QStringLiteral("maskTaskBar"), l->mask->density, l->mask->feather, true,
                                         [this](float d, float f, bool validate) {
                                             if (CanvasWidget* v2 = currentCanvas()) v2->session()->setMaskProperties(d, f, validate);
                                         }, [this] {
                                             if (CanvasWidget* v2 = currentCanvas()) v2->session()->commitMaskEdit();
                                         });
            box->setMinimumWidth(320);
            auto* w = new QWidgetAction(popup);
            w->setDefaultWidget(box);
            popup->addAction(w);
            popup->addSeparator();
            popup->addAction(commands_[QStringLiteral("select.selectAndMask")]);
        });
        QToolButton* toggle = b->addCommand(cmd("layer.layerMask.enabled"), "toggle-right", tr("Désactiver le masque"));
        toggle->setObjectName(QStringLiteral("maskTaskBarToggle"));
        // Affichage du masque : sur les calques, en noir et blanc, en incrustation ; pas d'état d'historique
        auto* views = new QActionGroup(b);
        QList<QAction*> viewRows;
        const QString viewNames[3] = {tr("Sur les calques"), tr("Noir et blanc"), tr("Incrustation")};
        for (int k = 0; k < 3; ++k) {
            auto* a = new QAction(viewNames[k], views);
            a->setCheckable(true);
            a->setData(k);
            connect(a, &QAction::triggered, this, [this, k] {
                if (CanvasWidget* v = currentCanvas()) v->session()->setMaskView(k);
            });
            viewRows << a;
        }
        QToolButton* view = b->addMenu("eye", tr("Affichage du masque"), viewRows);
        view->setObjectName(QStringLiteral("maskTaskBarView"));
        connect(view->menu(), &QMenu::aboutToShow, this, [this, viewRows] {
            const int now = currentCanvas() ? currentCanvas()->session()->maskView() : 0;
            for (QAction* a : viewRows) a->setChecked(a->data().toInt() == now);
        });
        const auto row = [b](const QString& text, auto run) {
            auto* a = new QAction(text, b);
            connect(a, &QAction::triggered, b, run);
            return a;
        };
        // Ses lignes d'abord, puis celles de la barre (PhotoCraft #23457)
        b->more({}, {row(tr("Réinitialiser le masque de fusion"), [this] { if (Session* s = idleSession()) s->resetMask(); }),
                 row(tr("Inverser le masque"), [this] { commands_[QStringLiteral("image.adjustments.invert")]->trigger(); }),
                 row(tr("Charger comme sélection"), [this] {
                     if (Session* s = idleSession()) s->loadSelection(Session::SelectionSource::LayerMask, -1, false, img::Mask::Op::Replace);
                 }),
                 row(tr("Plus de propriétés"), [this] { showProperties(); })});
        bar = b;
    } else if (kind == QLatin1String("image") || kind == QLatin1String("emptyImage")) {
        // Calque d'image (PhotoCraft, place_action_bar) : Supprimer l'arrière-plan, Sélectionner le sujet,
        // Transformation manuelle, Ajouter une image, ⋯ (Plus de propriétés) ; « Ajouter depuis l'appareil » sur un calque vide
        auto* b = new CommandTaskBar(QStringLiteral("imageTaskBar"), c);
        if (kind == QLatin1String("emptyImage")) {
            b->addCommand(cmd("file.placeEmbedded"), "image", tr("Ajouter depuis l'appareil"), true);
        } else {
            const bool indexed = c->session()->doc().color.format.mode == img::ColorMode::Indexed;
            // Supprimer l'arrière-plan reste actif sur un calque verrouillé (PhotoCraft #23448)
            QToolButton* remove = b->addText(tr("Supprimer l'arrière-plan"), QStringLiteral("imageTaskBarRemoveBackground"), "scissors");
            remove->setEnabled(!indexed && c->session()->canRemoveBackground());
            connect(remove, &QToolButton::clicked, commands_[QStringLiteral("layer.removeBackground")], &QAction::trigger);
            // En couleurs indexées, lui, Sélectionner le sujet et Transformation manuelle sont grisés ; sur l'arrière-plan aussi
            // Transformation manuelle
            b->addCommand(indexed ? nullptr : cmd("select.subject"), "user", tr("Sélectionner le sujet"));
            b->addCommand(indexed || c->session()->activeIsBackground() ? nullptr : cmd("edit.freeTransform"), "move-diagonal", tr("Transformation manuelle"));
            b->addMenu("image", tr("Ajouter une image"), {cmd("file.placeEmbedded")});
        }
        // En premier dans le menu, au-dessus des lignes de la barre (PhotoCraft #16947) ; montre le panneau sans le
        // basculer (#23404)
        auto* props = new QAction(tr("Plus de propriétés"), b);
        connect(props, &QAction::triggered, this, [this] { showProperties(); });
        b->more({}, {props});
        bar = b;
    }
    if (!bar) return nullptr;
    connect(bar, &ContextTaskBar::hideRequested, this, [this] { commands_[QStringLiteral("window.panel.contextualTaskBar")]->setChecked(false); });
    connect(bar, &ContextTaskBar::pinnedChanged, this, [](bool on) { QSettings().setValue(QStringLiteral("taskBar/pinned"), on); });
    return bar;
}

void MainWindow::updateTaskBar()
{
    CanvasWidget* c = currentCanvas();
    QAction* toggle = commands_.value(QStringLiteral("window.panel.contextualTaskBar"));
    QString kind, context, build;
    QRectF anchor;
    ContextTaskBar::Align align = ContextTaskBar::Align::Center;
    // La barre se montre quand Fenêtre › Barre des tâches contextuelle est cochée, sans boîte de dialogue, sans les
    // panneaux masqués par Tab ; une seule à la fois, dans l'ordre de PhotoCraft
    if (c && toggle && toggle->isChecked() && !c->gradientGesture() && !panelsHidden_ && !QApplication::activeModalWidget()) {
        Session* s = c->session();
        const img::Document& d = s->doc();
        const QTransform view = QTransform(c->zoom(), 0, 0, c->zoom(), c->fromDoc({0, 0}).x(), c->fromDoc({0, 0}).y()) * c->viewRotation();
        const TransformState& t = tools_.transform;
        if (tools_.tool == Tool::Crop) {
            // Recadrage : sous le cadre, centrée ; un recadrage appliqué ou abandonné ouvre un autre contexte
            const img::CropFrame f = c->cropFrame();
            QPolygonF quad;
            for (int part : {0, 2, 4, 6}) {
                const img::PointD p = f.corner(part);
                quad << QPointF(p.x, p.y);
            }
            anchor = view.map(quad).boundingRect();
            kind = QStringLiteral("crop");
            context = QStringLiteral("crop %1 %2").arg(quintptr(s)).arg(c->cropEnds());
        } else if (c->isTransforming()) {
            // Transformation manuelle dans sa boîte : pas pour la déformation, la sélection transformée, l'échelle basée
            // sur le contenu, la marionnette ni la perspective. La barre pend du bord gauche de la boîte, un bouton avant lui.
            if (t.active && !t.warp && !t.contentAware && !t.puppet && !t.perspective && !s->transformingOutline() && tools_.tool != Tool::Crop) {
                QPolygonF quad;
                if (t.quad) for (const QPointF& p : *t.quad) quad << p;
                else for (const QPointF& p : {t.box.topLeft(), t.box.topRight(), t.box.bottomRight(), t.box.bottomLeft()}) quad << t.map(p);
                anchor = view.map(quad).boundingRect();
                anchor.setLeft(anchor.left() - 28);
                kind = QStringLiteral("transform");
                context = QStringLiteral("transform %1 %2 %3").arg(quintptr(s)).arg(t.box.x()).arg(t.box.y());
                align = ContextTaskBar::Align::Start;
            }
        } else if (tools_.tool == Tool::AdjustmentBrush) {
            kind = QStringLiteral("adjustmentBrush");
            context = QStringLiteral("adjustmentBrush %1").arg(quintptr(s));
            anchor = view.mapRect(QRectF(0, 0, d.width(), d.height()));
        } else if (const img::Layer* sl = d.activeLayer();
                   sl && sl->shape && sl->vmask && d.selectedLayers().size() == 1 && d.shown(d.active()) && img::liveShape(*sl->vmask) &&
                   img::liveShape(*sl->vmask)->kind == img::LiveShape::Kind::Rect && sl->vmask->path.controlBounds()) {
            // Calque de forme seul sélectionné, rectangle dynamique visible : sous la forme, alignée sur son bord gauche
            // (PhotoCraft #16755 ; une ellipse ou un tracé n'ont pas de barre). Refaite quand la forme change
            const auto cb = *sl->vmask->path.controlBounds();
            kind = QStringLiteral("shape");
            anchor = view.mapRect(QRectF(QPointF(cb[0], cb[1]), QPointF(cb[2], cb[3])));
            context = QStringLiteral("shape %1 %2").arg(quintptr(s)).arg(sl->uid);
            align = ContextTaskBar::Align::Start;
            const img::LiveShape& lv = *img::liveShape(*sl->vmask);
            build = context + QStringLiteral(" %1 %2 %3 %4 %5").arg(lv.radii[0]).arg(lv.radii[1]).arg(lv.radii[2]).arg(lv.radii[3]).arg(sl->pixelsLocked());
            if (sl->fill) build += QStringLiteral(" f%1 %2 %3 %4").arg(int(sl->fill->kind)).arg(sl->fill->color[0]).arg(sl->fill->color[1]).arg(sl->fill->color[2]);
            if (sl->stroke)
                build += QStringLiteral(" s%1 %2 %3 %4 %5").arg(sl->stroke->color[0]).arg(sl->stroke->color[1]).arg(sl->stroke->color[2]).arg(sl->stroke->width).arg(sl->stroke->dashes.size());
        } else if (ToolState::typeTool(tools_.tool) && c->isEditingText()) {
            if (!c->textEditRect().isEmpty()) {
                kind = QStringLiteral("type");
                anchor = c->textEditRect();
                const auto [layer, index] = c->textEditContext();
                context = QStringLiteral("type %1 %2").arg(quintptr(layer)).arg(index);
            }
        } else if (const img::Layer* fl = d.activeLayer(); fl && fl->frame && fl->vmask && fl->vmask->path.controlBounds() && d.selectedLayers().size() == 1 &&
                                                           (fl->depth == 0 && frameIsRectangle(fl->vmask->path) ? tools_.tool != Tool::Crop && !d.hasSelection()
                                                                                                                : tools_.tool == Tool::Frame && d.shown(d.active()))) {
            // Cadre choisi seul : un cadre rectangulaire au niveau supérieur avec tout outil sauf Recadrage, sans sélection ;
            // un autre cadre avec l'outil Cadre, s'il se voit (PhotoCraft #19677)
            const auto cb = *fl->vmask->path.controlBounds();
            kind = QStringLiteral("frame");
            anchor = view.mapRect(QRectF(QPointF(cb[0], cb[1]), QPointF(cb[2], cb[3])));
            context = QStringLiteral("frame %1 %2").arg(quintptr(s)).arg(fl->uid);
            // Refaite quand l'image ou le contour change (sans changer de contexte)
            build = context + QStringLiteral(" %1").arg(img::frameContent(d, d.active()) >= 0);
            if (fl->stroke) build += QStringLiteral(" %1 %2 %3 %4 %5").arg(fl->stroke->color[0]).arg(fl->stroke->color[1]).arg(fl->stroke->color[2]).arg(fl->stroke->width).arg(int(fl->stroke->align));
        } else if (GradientTaskBar::available(*c)) {
            const img::Layer& l = *d.activeLayer();
            kind = QStringLiteral("gradient");
            context = QStringLiteral("gradient %1 %2").arg(quintptr(s)).arg(l.uid);
        } else if (tools_.tool != Tool::Crop && d.hasSelection()) {
            // Sélection : sous son bord bas, alignée sur son bord gauche ; sous l'image et centrée quand elle la couvre
            const img::Rect b = d.selection().bounds().intersected(d.bounds());
            if (!b.empty()) {
                const bool whole = b.x == 0 && b.y == 0 && b.w == d.width() && b.h == d.height();
                kind = QStringLiteral("selection");
                anchor = view.mapRect(QRectF(b.x, b.y, b.w, b.h));
                context = QStringLiteral("selection %1 %2 %3 %4 %5").arg(quintptr(s)).arg(b.x).arg(b.y).arg(b.w).arg(b.h);
                align = whole ? ContextTaskBar::Align::Center : ContextTaskBar::Align::Start;
            }
        } else if (const img::Layer* l = d.activeLayer(); tools_.tool != Tool::Crop && l && l->mask && s->editingMask() && !s->editingFilterMask() &&
                                                           !s->inQuickMask() && d.selectedLayers().size() == 1 &&
                                                           ((l->hasPixels() && !l->text && !l->smart) || l->isAdjustment())) {
            // Masque de fusion ciblé d'un calque de pixels ou de réglage seul sélectionné, sans sélection : centrée sous l'image
            kind = QStringLiteral("mask");
            anchor = view.mapRect(QRectF(0, 0, d.width(), d.height()));
            context = QStringLiteral("mask %1 %2").arg(quintptr(s)).arg(l->uid);
        } else if (tools_.tool != Tool::Crop && d.selectedLayers().size() == 1 && d.active() >= 0) {
            // Calque d'image (pixels, arrière-plan ou objet dynamique) seul sélectionné : centrée sous l'image
            const img::Layer& l = d.layers()[static_cast<size_t>(d.active())];
            if (l.hasPixels() && !l.text && !l.artboard) {
                kind = !l.background && !l.smart && l.bounds().empty() ? QStringLiteral("emptyImage") : QStringLiteral("image");
                anchor = view.mapRect(QRectF(0, 0, d.width(), d.height()));
                context = QStringLiteral("image %1 %2").arg(quintptr(s)).arg(l.uid);
            }
        }
    }
    if (kind.isEmpty()) {
        if (taskBar_) taskBar_->hide();
        return;
    }
    // Les barres d'image et de cadre sont refaites pour un autre calque (leur contenu en dépend)
    if (kind == QLatin1String("image")) build = context;
    if (!taskBar_ || taskBar_->parentWidget() != c || taskBarKind_ != kind || taskBar_->property("build").toString() != build) {
        delete taskBar_;
        taskBar_ = buildTaskBar(kind, c);
        taskBarKind_ = kind;
        taskBar_->setProperty("build", build);
    }
    if (TypeTaskBar* t = typeTaskBar()) t->refresh();
    if (auto* g = qobject_cast<GradientTaskBar*>(taskBar_.data())) {
        g->refresh();
        anchor = g->anchor();
    }
    for (const char* name : {"cropTaskBarCancel", "cropTaskBarDone"})
        if (auto* b = taskBar_->findChild<QToolButton*>(QLatin1String(name))) b->setVisible(c->cropPending());
    if (auto* toggle = taskBar_->findChild<QToolButton*>(QStringLiteral("maskTaskBarToggle"))) {
        const img::Layer* l = c->session()->doc().activeLayer();
        const QString tip = l && l->mask && !l->mask->enabled ? tr("Activer le masque") : tr("Désactiver le masque");
        toggle->setToolTip(tip);
        toggle->setAccessibleName(tip);
    }
    taskBar_->place(anchor, c->size(), context, align);
    taskBar_->show();
    taskBar_->raise();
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
    if (!s || !s->canCombineShapes(op < 0)) return;
    static const char* labels[] = {"Réunir les formes", "Soustraire la forme du premier plan", "Réunir les formes au niveau du chevauchement",
                                   "Soustraire les formes au niveau du chevauchement"};
    const bool merge = op < 0;
    const QString label = merge ? tr("Fusionner les composants de forme") : tr(labels[op]);
    if (!s->combineShapes(merge ? std::nullopt : std::optional(static_cast<img::PathOp>(op)), label) && merge)
        QMessageBox::warning(this, tr("Imagine"), tr("Impossible de fusionner les composants de forme : un calque de forme est verrouillé."));
}

int MainWindow::pasteboardSlot(const Session* s) const
{
    if (s)
        for (int i = 0; i < s->doc().layerCount(); ++i)
            if (s->doc().layer(i).artboard) return 3; // un plan de travail : sa couleur, quel que soit l'écran
    return screenMode_;
}

void MainWindow::applyPasteboards()
{
    for (int i = 0; i < tabs_->count(); ++i)
        if (auto* c = canvasAt(i)) c->setPasteboard(prefs_.pasteboardColor(pasteboardSlot(c->session())));
}

void MainWindow::setPasteboardChoice(int choice)
{
    prefs_.pasteboard[static_cast<size_t>(pasteboardSlot(currentSession()))] = choice;
    prefs_.save();
    applyPasteboards();
}

// Hors de l'image, le clic droit donne les couleurs du tour (outils et règle de PhotoCraft)
bool MainWindow::pasteboardMenuAt(QPointF docPos) const
{
    const CanvasWidget* canvas = currentCanvas();
    if (!canvas || canvas->isTransforming()) return false;
    const QRectF image(canvas->session()->docRect());
    if (docPos.x() >= image.left() && docPos.y() >= image.top() && docPos.x() < image.right() && docPos.y() < image.bottom()) return false;
    switch (tools_.tool) {
    case Tool::FreeformPen: case Tool::CurvaturePen: case Tool::AddAnchorPoint: case Tool::DeleteAnchorPoint: case Tool::ConvertPoint:
    case Tool::DirectSelection: case Tool::ColorReplacement: case Tool::AdjustmentBrush: case Tool::BackgroundEraser:
    case Tool::Healing: case Tool::SelectionBrush: return false;
    default: return true;
    }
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
        exactClip().pixels = {};
        exactClip().source.clear();
    }
    if (what == 2 || what == 3)
        for (int i = 0; i < tabs_->count(); ++i)
            if (auto* c = canvasAt(i); c && !c->isTransforming()) c->session()->purgeHistory();
    updateActions();
}

bool MainWindow::displaceWith(const QString& mapPath)
{
    Session* s = idleSession();
    if (!s || !s->canAdjust()) return false;
    const auto load = [&](const QString& path, img::Document& doc) {
        if (path.isEmpty()) return false;
        QString error;
        if (QFileInfo(path).size() > (512LL << 20))
            error = tr("La carte de déplacement dépasse 512 Mo.");
        else if (readDocument(path, doc, {}, &error)) return true;
        QMessageBox::warning(this, tr("Imagine"), tr("Impossible de lire la carte de déplacement « %1 ».").arg(QFileInfo(path).fileName())
                                                   + QLatin1Char('\n') + error);
        return false;
    };
    img::Document supplied;
    std::vector<DisplaceSource> sources;
    if (mapPath.isEmpty()) sources.push_back({tr("Choisir un fichier après OK…")});
    else {
        if (!load(mapPath, supplied)) return false;
        sources.push_back({QFileInfo(mapPath).fileName(), &supplied});
    }
    for (int i = 0; i < tabs_->count(); ++i)
        if (auto* c = canvasAt(i)) {
            Session* src = c->session();
            if (std::none_of(sources.begin(), sources.end(), [&](const auto& entry) { return entry.doc == &src->doc(); }))
                sources.push_back({src->title(), &src->doc()});
        }
    auto done = runDisplace(this, s, sources, [&](img::Document& doc) {
        const QString path = QFileDialog::getOpenFileName(this, tr("Choisir une carte de déplacement"), QString(),
                                                         tr("Images (*.png *.jpg *.jpeg *.bmp *.tif *.tiff *.webp *.psd *.psb)"));
        return load(path, doc);
    }, initialDisplacement_);
    if (!done) return false;
    lastFilter_ = std::move(done);
    updateActions();
    return true;
}

bool MainWindow::blendIntoSceneAllowed() const
{
    // Règle de PhotoCraft (relevée sur Photoshop) : un seul calque ciblé, de pixels ou objet dynamique, visible, non
    // vide, pas l'arrière-plan, qui ne couvre pas toute la zone de travail ; RVB, CMJN ou Lab en 8 ou 16 bits
    const Session* s = currentSession();
    if (!s) return false;
    const img::Document& d = s->doc();
    const img::ColorMode mode = d.color.format.mode;
    if (mode != img::ColorMode::Rgb && mode != img::ColorMode::Cmyk && mode != img::ColorMode::Lab) return false;
    if (d.color.format.sample == img::SampleType::F32 || d.selectedLayers().size() > 1) return false;
    const img::Layer* l = d.activeLayer();
    if (!l || l->background || !l->visible || l->group || l->adjustment || l->filterLayer || l->fill || l->text || l->shape) return false;
    const img::Rect b = l->smart ? l->bounds() : img::contentBounds(*l);
    const img::Rect c = d.bounds();
    if (b.empty()) return false;
    return !(b.x <= c.x && b.y <= c.y && b.right() >= c.right() && b.bottom() >= c.bottom());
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

void MainWindow::quickFilter(const QString& name, FilterFn fn,
                             std::shared_ptr<std::optional<img::plugin::Error>> pluginError, bool layerCopy, int overlap)
{
    applyQuickFilter(LastFilter{name, std::move(fn), std::move(pluginError), layerCopy, overlap});
}

void MainWindow::applyQuickFilter(LastFilter filter)
{
    Session* s = idleSession();
    if (!s || !s->canAdjust(filter.layerCopy)) return;
    const int before = s->history().index();
    // Filtre dynamique sans boîte : ses réglages hors champs (graine, couleurs) gardés avec lui
    if (s->smartFilterPending() && !repeatingSmart_) s->setSmartFilterValues(smartFilterExtras());
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const auto apply = filter.pluginError ? makePluginFilter(s, filter.fn, filter.pluginError, filter.layerCopy, filter.overlap) : makeFilter(s, filter.fn);
    const bool ok = s->applyFilterNow(apply, filter.name, filter.layerCopy, filter.fn.displacement);
    QApplication::restoreOverrideCursor();
    if (filter.pluginError && pluginFailed(s, before, filter.pluginError)) return;
    if (ok) {
        lastFilter_ = std::move(filter);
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

void MainWindow::updateGalleryMenus()
{
    const bool shown = !galleryMenuItems_.isEmpty() && galleryMenuItems_.first()->isVisible();
    if (!filterMenu_ || shown == prefs_.galleryMenus) return;
    if (galleryMenuItems_.isEmpty()) {
        // Distorsion et Esthétiques ont déjà un sous-menu. Les quatre
        // autres dossiers prennent place avant le groupe indiqué.
        const char* const anchors[] = {"filter.blur.average", "filter.distort.displace", "filter.distort.displace",
                                       "filter.stylize.emboss", "filter.stylize.emboss", "filter.video.deInterlace"};
        auto* gallery = command(QStringLiteral("filter.filterGallery"));
        const auto& filters = img::gallery::filters();
        for (int group = 0; group < 6; ++group) {
            auto* anchor = command(QLatin1String(anchors[group]));
            auto* menu = anchor ? qobject_cast<QMenu*>(anchor->parent()) : nullptr;
            if (!menu) continue;
            if (group == 2 || group == 4) {
                galleryMenuItems_ << menu->addSeparator();
            } else {
                auto* before = menu->menuAction();
                menu = new ColorMenu(galleryCategoryName(group), filterMenu_);
                filterMenu_->insertMenu(before, menu);
                galleryMenuItems_ << menu->menuAction();
            }
            for (size_t i = 0; i < filters.size(); ++i) {
                if (filters[i].category != group) continue;
                const int index = static_cast<int>(i);
                auto* item = menu->addAction(galleryFilterName(index) + QStringLiteral("…"));
                item->setObjectName(QStringLiteral("filter.gallery.") + QString::fromStdString(filters[i].key));
                galleryMenuItems_ << item;
                item->setEnabled(gallery->isEnabled());
                connect(gallery, &QAction::enabledChanged, item, &QAction::setEnabled);
                connect(item, &QAction::triggered, this, [this, gallery, index] {
                    // Même commande pour le contrôle du calque, les actions,
                    // les objets dynamiques et la répétition du dernier filtre.
                    const QScopedValueRollback<int> restore(initialGalleryFilter_, index);
                    gallery->trigger();
                });
            }
        }
    }
    for (auto* item : galleryMenuItems_) item->setVisible(prefs_.galleryMenus);
    // Un module Filter Factory peut partager le nom d'un groupe de la galerie.
    pluginRevision_ = UINT64_MAX;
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
            if (a->isVisible() && a->menu() && a->menu() != pluginMenu_ && !ffMenuItems_.contains(a->menu()) && a->text().remove(QLatin1Char('&')) == name) {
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
    const Session* s = currentSession();
    const bool light = s && img::linearLight(s->doc().color.format);
    const std::array<float, 3> fg = toolRgb(tools_.foreground, light), bg = toolRgb(tools_.background, light);
    // Le motif suit le document (ou l'objet dynamique) ; la différence change aussi le calque qui en dépasse
    FilterFn fn;
    fn.reach = difference ? img::FilterReach::Layer : img::FilterReach::Canvas;
    fn.atBounds = [=](const img::FilterArea& area, const img::Mask&) {
        return [=, frame = img::Rect(area)](img::FloatImage& px, int w, int h, int x0, int y0) {
            img::clouds(px, w, h, seed, difference, fg.data(), bg.data(), frame.translated(-x0, -y0));
        };
    };
    fn.exactAtBounds = [=](const img::FilterArea& area) {
        return img::FilterExact{img::FilterSamples::Rgb,
                                [=, frame = img::Rect(area)](img::FloatImage& px, img::FloatImage&, const img::DocumentColor& c, int w, int h, int x0, int y0) {
                                    img::clouds(px, w, h, seed, difference, img::documentRgb(&c, fg).data(), img::documentRgb(&c, bg).data(),
                                                frame.translated(-x0, -y0));
                                }, {}};
    };
    quickFilter(difference ? tr("Nuages par différence") : tr("Nuages"), std::move(fn));
}

// Les trois réglages ne changent que si le Pinceau mélangeur est choisi, comme leurs touches dans Photoshop
// (PhotoCraft #13056)
bool MainWindow::mixerSwitchRefused(const QString& id) const
{
    return tools_.tool != Tool::MixerBrush && (id == QLatin1String("brush.mixer.autoLoad") || id == QLatin1String("brush.mixer.autoClean") ||
                                               id == QLatin1String("brush.mixer.sampleAllLayers"));
}

void MainWindow::toggleMixer(bool& setting)
{
    if (tools_.tool != Tool::MixerBrush) {
        actionsPanel_->dropCommand();
        statusBar()->showMessage(tr("Choisissez le Pinceau mélangeur pour changer ses réglages."), 5000);
        return;
    }
    setting = !setting;
    optionsBar_->refresh();
    brushChanged();
}

void MainWindow::repeatFilter()
{
    if (!lastFilter_) return;
    if (Session* s = idleSession(); s && s->smartFilterTarget()) {
        repeatSmartFilter();
        return;
    }
    applyQuickFilter(*lastFilter_);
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
    {img::Adjustment::Kind::ClarityDehaze, QT_TRANSLATE_NOOP("MainWindow", "Clarté et correction du voile"), runClarityDehaze},
    {img::Adjustment::Kind::Grain, QT_TRANSLATE_NOOP("MainWindow", "Grain"), runGrain},
    {img::Adjustment::Kind::Vibrance, QT_TRANSLATE_NOOP("MainWindow", "Couleur et vibrance"), runVibrance},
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
    // Lumière est créé par le Pinceau de réglage, sans entrée dans le menu Calque.
    static const AdjustmentLayerKind light{img::Adjustment::Kind::Light, QT_TRANSLATE_NOOP("MainWindow", "Lumière"), runLight};
    if (kind == light.kind) return &light;
    for (const AdjustmentLayerKind& k : kAdjustmentLayers)
        if (k.kind == kind) return &k;
    return nullptr;
}
} // namespace

void MainWindow::updateProperties()
{
    if (!propertiesPanel_) return;
    const CanvasWidget* c = currentCanvas();
    propertiesPanel_->setSession(currentSession(), c && tools_.tool == Tool::PathSelection ? c->selectedComponents() : std::vector<int>());
    syncDynamicText();
    updatePropertiesTransform();
}

// Le cadre, en pixels entiers, d'un calque de pixels ou d'un objet dynamique dont les pixels bounds suivent la boîte : gauche,
// droite et bas au plus proche, haut au pixel qui le contient (mesures de PhotoCraft, #17888). Une déformation garde celui de la
// boîte d'où elle est partie.
static std::optional<QRectF> followedBox(const TransformState& t, const img::Rect& bounds)
{
    const auto map = t.docProjection();
    if (!map) return std::nullopt;
    const auto corners = [&](const QRectF& r) -> std::optional<QRectF> {
        double x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY, side = 0;
        for (const QPointF p : {r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft()}) {
            const double w = map->m[6] * p.x() + map->m[7] * p.y() + map->m[8];
            if (w * side < 0 || w == 0) return std::nullopt; // un coin derrière l'horizon de la perspective
            side = w;
            const auto [x, y] = map->apply(p.x(), p.y());
            x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
        }
        const QPointF from(std::round(x0), std::floor(y0 + 0.001)), to(std::round(x1), std::round(y1));
        return std::isfinite(x0 + y0 + x1 + y1) ? std::optional(QRectF(from, to)) : std::nullopt;
    };
    // Un masque ne laisse voir qu'une partie du calque dans la boîte : les valeurs restent celles de tous ses pixels
    const auto whole = corners(QRectF(bounds.x, bounds.y, bounds.w, bounds.h));
    return whole ? whole : corners(t.placed ? t.placed->frame : t.box);
}

// Plusieurs calques ou un groupe dans une boîte modifiée : le cadre, en pixels entiers, des calques tels que la boîte les
// place, sans les coins de la boîte qui ne portent aucun calque. Leurs cadres sont projetés, rien n'est rééchantillonné.
// Un coin derrière l'horizon d'une boîte retournée, ou une projection qui ne tient pas : le cadre de la boîte elle-même
// (PhotoCraft #19064).
static std::optional<QRectF> membersBox(const TransformState& t, const std::vector<QRectF>& frames)
{
    const auto around = [](const std::vector<QPointF>& points) -> std::optional<QRectF> {
        double x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
        for (const QPointF& p : points) {
            if (!std::isfinite(p.x()) || !std::isfinite(p.y())) return std::nullopt;
            x0 = std::min(x0, p.x()), x1 = std::max(x1, p.x()), y0 = std::min(y0, p.y()), y1 = std::max(y1, p.y());
        }
        if (points.empty()) return std::nullopt;
        return QRectF(QPointF(std::round(x0), std::round(y0)), QPointF(std::round(x1), std::round(y1)));
    };
    const auto content = [&]() -> std::optional<QRectF> {
        const auto map = t.boxProjection();
        if (!map || frames.empty()) return std::nullopt;
        const auto w = [&](const QPointF& p) { return map->m[6] * p.x() + map->m[7] * p.y() + map->m[8]; };
        const double side = w(t.box.center()) < 0 ? -1 : 1;
        std::vector<QPointF> moved;
        for (const QRectF& f : frames)
            for (const QPointF p : {f.topLeft(), f.topRight(), f.bottomRight(), f.bottomLeft()}) {
                if (w(p) * side <= 0) return std::nullopt;
                const auto [x, y] = map->apply(p.x(), p.y());
                moved.emplace_back(x, y);
            }
        return around(moved);
    };
    if (const auto box = content()) return box;
    return around({t.map(t.box.topLeft()), t.map(t.box.topRight()), t.map(t.box.bottomRight()), t.map(t.box.bottomLeft())});
}

// Transformation d'un texte seul, de plusieurs calques ou d'un groupe : montrer le cadre modifié, champs grisés. Un calque
// de pixels ou un objet dynamique seul suit la boîte même pendant le glissement, plusieurs calques et un groupe aussi.
void MainWindow::updatePropertiesTransform()
{
    const CanvasWidget* c = currentCanvas();
    const TransformState& t = tools_.transform;
    std::optional<QRectF> box;
    bool several = false;
    if (c && c->isTransforming() && !t.warp && !t.puppet && !t.perspective && !t.contentAware && !t.isIdentity()) {
        const Session* s = c->session();
        // Un groupe se déplace entier : une sélection de pixels ne limite que les calques choisis eux-mêmes (PhotoCraft #19064)
        const std::vector<int> blocks = s->doc().selectedBlocks();
        const bool groups = s->transformingMany() && std::ranges::all_of(blocks, [&](int b) { return s->doc().layer(b).group; });
        if (s->loneTextFrame()) {
            if (QGuiApplication::mouseButtons() != Qt::NoButton) return; // pendant le glissement, les valeurs d'avant
            box = QPolygonF({t.map(t.box.topLeft()), t.map(t.box.topRight()), t.map(t.box.bottomRight()), t.map(t.box.bottomLeft())}).boundingRect();
        } else if (groups || s->doc().selectedLayers().size() > 1) {
            box = membersBox(t, s->transformingMany() ? PropertiesPanel::memberFrames(*s) : std::vector<QRectF>());
            several = box.has_value();
        }
    }
    if (!box && c && c->isTransforming() && !t.puppet && !t.perspective && !t.contentAware)
        if (const auto whole = c->session()->wholeTransformBounds()) box = followedBox(t, *whole);
    // Le corps des textes suit la boîte tant qu'elle reste un parallélogramme (PhotoCraft #26497)
    std::optional<std::array<double, 4>> linear;
    if (several && t.box.width() > 0 && t.box.height() > 0) {
        const QPointF a = t.map(t.box.topLeft()), b = t.map(t.box.topRight()), o = t.map(t.box.bottomRight()), d = t.map(t.box.bottomLeft());
        const QPointF gap = a + o - b - d;
        const double w = t.box.width(), h = t.box.height();
        if (std::max(std::abs(gap.x()), std::abs(gap.y())) <= 1e-4 * std::max(w, h)) linear = {(b.x() - a.x()) / w, (b.y() - a.y()) / w, (d.x() - a.x()) / h, (d.y() - a.y()) / h};
    }
    if (tools_.textBox != linear) {
        tools_.textBox = linear;
        syncTextOptions();
    }
    propertiesPanel_->setTransformBox(box);
    propertiesPanel_->transformStateChanged();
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
         {K::Exposure, QT_TR_NOOP("Exposition")},
         {K::ClarityDehaze, QT_TR_NOOP("Clarté et correction du voile")},
         {K::Grain, QT_TR_NOOP("Grain")}},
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
            button->setProperty("adjustmentKind", int(kind));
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

// Pourquoi un calque de réglage n'est pas permis dans ce document, vide s'il l'est (règles de PhotoCraft)
static QString adjustmentLayerRefusal(const img::PixelFormat& f, img::Adjustment::Kind kind)
{
    using K = img::Adjustment::Kind;
    using enum img::ColorMode;
    const auto in = [&f](std::initializer_list<img::ColorMode> modes) { return std::find(modes.begin(), modes.end(), f.mode) != modes.end(); };
    const bool rgb32 = f.mode == Rgb && f.sample == img::SampleType::F32;
    bool refused = false;
    switch (kind) {
    case K::BrightnessContrast:
    case K::Levels:
    case K::Curves: refused = in({Bitmap, Indexed}); break;                                      // #25580
    case K::PhotoFilter:
    case K::ColorBalance: refused = in({Grayscale, Indexed, Bitmap, Multichannel}); break;       // #25598
    case K::Vibrance: refused = rgb32 || in({Grayscale, Cmyk, Lab, Indexed, Bitmap, Multichannel}); break; // #26728
    case K::ChannelMixer: refused = in({Grayscale, Lab}); break;                                 // #25590
    case K::Exposure: refused = in({Cmyk, Lab, Bitmap, Indexed}); break;                         // #25639
    case K::Threshold:                                                                           // #26656
    case K::Invert: refused = rgb32 || in({Bitmap, Indexed, Multichannel}); break;
    case K::ClarityDehaze:
    case K::Grain: refused = in({Bitmap, Indexed, Multichannel}); break;
    default: break;
    }
    return refused ? MainWindow::tr("Ce réglage n’est pas disponible dans ce mode colorimétrique.") : QString();
}

// Couleur unie n'existe ni en Bitmap ni en Couleurs indexées (PhotoCraft #26631)
static bool solidFillAllowed(const Session* s)
{
    return s && s->doc().color.format.mode != img::ColorMode::Bitmap && s->doc().color.format.mode != img::ColorMode::Indexed;
}

void MainWindow::newAdjustmentLayer(img::Adjustment::Kind kind, bool ask)
{
    Session* s = idleSession();
    const AdjustmentLayerKind* k = adjustmentLayerKind(kind);
    if (!s || !k) return;
    if (const QString why = adjustmentLayerRefusal(s->doc().color.format, kind); !why.isEmpty()) {
        statusBar()->showMessage(why, 4000);
        return;
    }
    // Nom de Photoshop : le réglage suivi du premier numéro libre (« Niveaux 1 »)
    const QString base = tr(k->name);
    QString name = nextLayerName(s->doc(), base);
    img::BlendMode mode = img::BlendMode::Normal;
    int opacity = 100, color = 0;
    bool clip = false;
    if (ask) {
        const auto choice = askNewLayer(this, name, 1, s->doc().color.format);
        if (!choice) return;
        name = choice->name;
        mode = choice->mode;
        opacity = choice->opacity;
        color = choice->color;
        clip = choice->clip;
    }
    img::Adjustment adj{.kind = kind};
    if (kind == img::Adjustment::Kind::Levels || kind == img::Adjustment::Kind::Curves || kind == img::Adjustment::Kind::ChannelMixer) {
        const auto mode = s->doc().color.format.mode;
        if (mode == img::ColorMode::Cmyk) adj.toneSpace = img::Adjustment::ToneSpace::Cmyk;
        if (mode == img::ColorMode::Lab) adj.toneSpace = img::Adjustment::ToneSpace::Lab;
    }
    // En RVB 8 bits, du premier plan vers l'arrière-plan avec le lissage de Photoshop ; ailleurs, du noir au blanc
    if (kind == img::Adjustment::Kind::GradientMap && s->doc().color.format == img::PixelFormat{} && !s->grayTarget())
        img::setGradientMapColors(adj, rgbFloats(tools_.foreground), rgbFloats(tools_.background));
    const int created = s->newAdjustmentLayer(adj, name, tr(k->name), mode, opacity);
    s->amendLayerColor(color);
    if (clip) s->amendClipping(created);
    editAdjustmentLayer(created);
}


void MainWindow::gradientPresetClicked(const img::GradientPreset& preset)
{
    // Sur un calque de pixels ou un groupe : un calque Dégradé écrêté au-dessus ; sur un calque Dégradé : son dégradé.
    // Arrière-plan, calque entièrement verrouillé et autres genres de calque : rien d'autre que l'outil (PhotoCraft #17722)
    Session* s = currentSession();
    if (!s || s->previewing() || !s->doc().activeLayer()) return;
    const int i = s->doc().active();
    const img::Layer l = s->doc().layer(i);
    if (l.background || (l.allLocks() & img::LockAll)) return;
    const auto rgb = [light = img::linearLight(s->doc().color.format)](const QColor& c) { return toolRgb(c, light); };
    if (l.fill && l.fill->kind == img::FillContent::Kind::Gradient && !l.shape) {
        img::FillContent f = *l.fill;
        img::setFillGradient(f, preset, rgb(tools_.foreground), rgb(tools_.background));
        f.method = img::GradientMethod::Classic;
        s->setLayerFill(i, f);
        s->commit(tr("Modifier le dégradé prédéfini"));
        return;
    }
    if (!l.group && !(l.hasPixels() && !l.text && !l.shape && !l.smart && !l.fill && !l.adjustment)) return;
    img::FillContent f;
    img::setFillGradient(f, preset, rgb(tools_.foreground), rgb(tools_.background));
    f.dither = true;
    f.align = false;
    if (l.group) s->doc().layer(i).expanded = false; // au-dessus du groupe, pas dedans
    const int at = s->newFillLayer(f, nextLayerName(s->doc(), tr("Dégradé")), tr("Dégradé"), img::BlendMode::Normal, 100, false);
    if (l.group) s->doc().layer(i).expanded = l.expanded;
    if (at < 0) return;
    s->doc().layer(at).clipped = true;
    emit s->layersChanged();
    emit s->pixelsChanged(s->docRect());
    s->commit(tr("Nouveau calque %1").arg(tr("Dégradé")));
}

void MainWindow::newFillLayer(img::FillContent::Kind kind, bool ask)
{
    Session* s = idleSession();
    if (!s || (kind == img::FillContent::Kind::Solid && !solidFillAllowed(s))) return;
    // Noms de Photoshop : « Couleur unie 1 », « Dégradé 1 », « Motif 1 »
    const QString base = kind == img::FillContent::Kind::Solid ? tr("Couleur unie") : kind == img::FillContent::Kind::Gradient ? tr("Dégradé") : tr("Motif");
    QString name = nextLayerName(s->doc(), base);
    img::BlendMode mode = img::BlendMode::Normal;
    int opacity = 100, color = 0;
    bool clip = false;
    if (ask) {
        const auto choice = askNewLayer(this, name, 1, s->doc().color.format);
        if (!choice) return;
        name = choice->name;
        mode = choice->mode;
        opacity = choice->opacity;
        color = choice->color;
        clip = choice->clip;
    }
    const auto rgb = [light = img::linearLight(s->doc().color.format)](const QColor& c) { return toolRgb(c, light); };
    // Comme Photoshop : la couleur de premier plan ; le dégradé du premier plan à la transparence, à 90° (PhotoCraft #8708)
    img::FillContent fill{.kind = kind, .color = rgb(tools_.foreground)};
    if (kind == img::FillContent::Kind::Gradient) {
        fill.stops = {{0.0f, rgb(tools_.foreground)}, {1.0f, rgb(tools_.foreground)}};
        fill.opacity = {{0.0f, 1.0f}, {1.0f, 0.0f}};
    }
    if (kind == img::FillContent::Kind::Pattern) {
        // Le premier motif de la bibliothèque, quel que soit le choix du panneau Motifs (PhotoCraft #25813)
        const auto& groups = PatternLibrary::instance().groups();
        const auto group = std::find_if(groups.begin(), groups.end(), [](const img::PatternGroup& g) { return !g.items.empty(); });
        setFillPattern(fill, group == groups.end() ? tools_.pattern : group->items.front());
    }
    const int at = s->newFillLayer(fill, name, base, mode, opacity, false);
    if (at >= 0) s->doc().layer(at).color = static_cast<uint8_t>(color);
    if (at >= 0 && clip) s->doc().setClipped(at, true);
    // Un motif part de l'origine du document, même dans le cadre d'une sélection (PhotoCraft #19912)
    if (at >= 0)
        if (const auto anchor = img::patternAnchor(s->doc().layer(at), s->doc().bounds())) {
            img::FillContent f = *s->doc().layer(at).fill;
            f.patternX = static_cast<float>(-(*anchor)[0]);
            f.patternY = static_cast<float>(-(*anchor)[1]);
            s->doc().layer(at).fill = std::make_shared<const img::FillContent>(std::move(f));
        }
    const QString label = tr("Nouveau calque %1").arg(base);
    const bool ok = kind == img::FillContent::Kind::Solid      ? runSolidColorFill(this, s, at, label)
                    : kind == img::FillContent::Kind::Gradient ? runGradientFill(this, s, at, label)
                                                               : runPatternFill(this, s, at, label);
    if (!ok) s->revert(); // Annuler : pas de calque, comme dans Photoshop
    else if (s->hasMask()) s->setEditingMask(true); // un dégradé aussi : les outils et les filtres visent son masque (PhotoCraft #3369)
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
    // La boîte repart de la dernière atténuation validée (PhotoCraft)
    static int lastOpacity = 100;
    static img::BlendMode lastMode = img::BlendMode::Normal;
    slider->setRange(0, 100);
    slider->setValue(lastOpacity);
    auto* opacity = new QSpinBox;
    opacity->setObjectName(QStringLiteral("fadeOpacity"));
    opacity->setRange(0, 100);
    opacity->setValue(lastOpacity);
    opacity->setSuffix(QStringLiteral(" %"));
    opacityRow->addWidget(slider, 1);
    opacityRow->addWidget(opacity);
    connect(slider, &QSlider::valueChanged, opacity, &QSpinBox::setValue);
    connect(opacity, &QSpinBox::valueChanged, slider, &QSlider::setValue);
    auto* mode = new QComboBox;
    mode->setObjectName(QStringLiteral("fadeMode"));
    fillBlendModes(mode);
    selectBlendMode(mode, lastMode);
    greyBlendModes(mode, img::greyedModes(s->doc().color.format));
    auto* preview = new QCheckBox(tr("Aperçu"));
    preview->setChecked(true);
    form->addRow(tr("Opacité :"), opacityRow);
    form->addRow(tr("Mode :"), mode);
    form->addRow(QString(), preview);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    const auto update = [&] {
        if (preview->isChecked()) s->fadePreview(opacity->value(), blendModeOf(mode));
        else s->fadePreview(100, img::BlendMode::Normal); // le résultat de l'opération, sans atténuation
    };
    const int openingOpacity = opacity->value();
    const auto openingMode = blendModeOf(mode);
    bool restoreOpening = false;
    const auto edited = [&] {
        restoreOpening = opacity->value() != openingOpacity;
        update();
    };
    connect(opacity, &QSpinBox::valueChanged, &dlg, edited);
    connect(mode, &QComboBox::currentIndexChanged, &dlg, edited);
    auto* cancel = buttons->button(QDialogButtonBox::Cancel);
    cancel->setText(tr("Annuler"));
    bindResetButton(&dlg, cancel, [&] {
        // L'opacité modifiée rappelle les valeurs d'ouverture, le seul mode modifié revient
        // à 100 % Normal. La remise à zéro elle-même ne change pas cette règle (#13812, #15104).
        const QSignalBlocker blockOpacity(opacity), blockMode(mode);
        opacity->setValue(restoreOpening ? openingOpacity : 100);
        slider->setValue(opacity->value());
        selectBlendMode(mode, restoreOpening ? openingMode : img::BlendMode::Normal);
        update();
    });
    connect(preview, &QCheckBox::toggled, &dlg, update);
    if (lastOpacity != 100 || lastMode != img::BlendMode::Normal) update();
    if (dlg.exec() == QDialog::Accepted) {
        lastOpacity = opacity->value();
        lastMode = blendModeOf(mode);
        s->fadePreview(lastOpacity, lastMode);
        s->endFade(true);
    } else {
        s->endFade(false);
    }
}

void MainWindow::newLayerDialog()
{
    Session* s = idleSession();
    if (!s) return;
    if (const QString why = s->layerModeRefusal(); !why.isEmpty()) {
        statusBar()->showMessage(why, 8000);
        return;
    }
    using Op = img::atn::Op;
    std::optional<GroupChoice> given;
    if (const auto o = img::atn::op(actionsPanel_->takeSettings()); o && o->kind == Op::Kind::NewLayer) {
        given = GroupChoice{QString::fromStdString(o->text), static_cast<img::BlendMode>(static_cast<int>(o->v[0])), qRound(o->v[1]), std::clamp(static_cast<int>(o->v[4]), 0, 7), o->v[2] != 0, {}};
        if (o->v[3] != 0) given->neutral = img::Rgba8{};
    }
    const QString proposed = s->nextLayerName();
    const auto l = askNewLayer(this, proposed, 2, s->doc().color.format, given ? &*given : nullptr);
    if (!l) return;
    // Le nom proposé n'est pas enregistré : l'étape prend celui du document où elle se joue, comme dans Photoshop
    const std::string name = l->name == proposed ? std::string() : l->name.toStdString();
    std::vector<std::string> settings{img::atn::value(Op{.kind = Op::Kind::NewLayer, .v = {double(l->mode), double(l->opacity), double(l->clip), double(l->neutral.has_value()), double(l->color)}, .text = name})};
    if (!name.empty()) settings.push_back("l:" + name);
    actionsPanel_->recordSettings(std::move(settings));
    s->newLayer(l->name, l->color, l->mode, l->opacity, l->clip, l->neutral);
}

void MainWindow::editAdjustmentLayer(int index)
{
    Session* s = idleSession();
    if (!s || index < 0 || index >= s->doc().layerCount()) return;
    const img::Layer& layer = s->doc().layer(index);
    if (layer.filterLayer) {
        if (layer.filterLayer->configurable() && !(layer.allLocks() & img::LockAll))
            runFilterLayer(this, s, layer.filterLayer->kind, QString::fromStdString(layer.name), index);
        return;
    }
    if (const auto& fill = s->doc().layer(index).fill) {
        // Verrouillé : le message vient avant la boîte, pas à sa validation (PhotoCraft)
        bool locked = s->doc().layer(index).pixelsLocked();
        for (int p = s->doc().parentOf(index); p >= 0; p = s->doc().parentOf(p)) locked = locked || (s->doc().layer(p).locks & img::LockAll);
        if (locked && fill->kind != img::FillContent::Kind::Gradient) {
            QMessageBox::information(this, tr("Imagine"),
                                     tr("Impossible : les pixels du calque « %1 » sont verrouillés.").arg(QString::fromStdString(s->doc().layer(index).name)));
            return;
        }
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
    if (s->doc().activeOrNone() != index) s->setActiveLayer(index);
    showProperties();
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
    QAction* solid = menu->addAction(tr("Couleur unie…"), this, [this] { newFillLayer(img::FillContent::Kind::Solid, false); });
    connect(menu, &QMenu::aboutToShow, solid, [this, solid] { solid->setEnabled(!currentSession() || solidFillAllowed(currentSession())); });
    menu->addAction(tr("Dégradé…"), this, [this] { newFillLayer(img::FillContent::Kind::Gradient, false); });
    menu->addAction(tr("Motif…"), this, [this] { newFillLayer(img::FillContent::Kind::Pattern, false); });
    // Mêmes groupes que le menu de Photoshop
    const int breaks[] = {6, 13};
    int i = 0;
    // Trait plus clair entre remplissages et réglages (PhotoCraft #18699)
    auto* rule = new QWidgetAction(menu);
    auto* line = new QFrame;
    line->setObjectName(QStringLiteral("strongSeparator"));
    line->setFixedHeight(9);
    line->setStyleSheet(QStringLiteral("#strongSeparator { background: #808080; margin: 4px 0; }"));
    rule->setDefaultWidget(line);
    rule->setSeparator(true);
    menu->addAction(rule);
    for (const AdjustmentLayerKind& k : kAdjustmentLayers) {
        if (i == breaks[0] || i == breaks[1]) menu->addSeparator();
        const img::Adjustment::Kind kind = k.kind;
        QAction* a = menu->addAction(tr(k.name) + QStringLiteral("…"), this, [this, kind] { newAdjustmentLayer(kind, false); });
        // Grisé dans les modes qui refusent ce calque (PhotoCraft #25580)
        connect(menu, &QMenu::aboutToShow, a, [this, a, kind] {
            const Session* s = currentSession();
            a->setEnabled(!s || adjustmentLayerRefusal(s->doc().color.format, kind).isEmpty());
        });
        ++i;
    }
    return menu;
}

void MainWindow::turnLayerOrBox(img::Turn turn)
{
    // Pendant la transformation manuelle, la boîte tourne ou se reflète (PhotoCraft : les préréglages changent la boîte)
    if (CanvasWidget* c = currentCanvas(); c && c->isTransforming()) {
        if (tools_.transform.warp || tools_.transform.puppet || tools_.transform.perspective || tools_.transform.contentAware) return;
        tools_.transform.preset(turn);
        c->update();
        emit c->transformChanged(); // la barre d'options et la barre des tâches suivent
        return;
    }
    // Un tracé visé par la Sélection de tracé ou directe tourne ou se reflète seul, en un état « Transformer le tracé »
    if (CanvasWidget* c = currentCanvas(); c && !c->isStroking() && c->pathTransformTarget()) {
        if (!c->turnPathPoints(turn) && c->beginTransform()) {
            tools_.transform.preset(turn);
            c->commitTransform();
        }
        return;
    }
    if (Session* s = idleSession()) s->turnLayer(turn);
}

Session* MainWindow::idleSession() const
{
    if (forcedSession_) return forcedSession_;
    CanvasWidget* c = currentCanvas();
    return c && !c->isStroking() ? c->session() : nullptr;
}

bool MainWindow::playPhotoshopTransform(Session* s, const img::atn::Op& op)
{
    using Op = img::atn::Op;
    const int flags = static_cast<int>(op.v[5]);
    const bool outline = flags & Op::Outline;
    const img::Document& d = s->doc();
    if (outline ? !d.hasSelection() : !d.hasActive()) return false;
    const double unit = flags & Op::InPoints ? d.resolution / 72 : 1;
    double dx = op.v[3] * unit, dy = op.v[4] * unit;
    // Perspective : en pourcentage par point du document (mesurée dans Photoshop 28.1, à 72 et 144 ppp)
    const QStringList tilt = QString::fromStdString(op.text).split(QLatin1Char(';'));
    const double dot = d.resolution > 0 ? d.resolution / 72 : 1;
    const double ph = tilt.size() == 2 ? tilt[0].toDouble() / 100 / dot : 0, pv = tilt.size() == 2 ? tilt[1].toDouble() / 100 / dot : 0;
    const bool perspective = ph != 0 || pv != 0;
    const bool moves = op.v[0] == 100 && op.v[1] == 100 && op.v[2] == 0 && !perspective;
    if (flags & Op::Copy) {
        if (d.hasSelection()) return false; // Photoshop copie alors les pixels sélectionnés : pas la même commande
        const int before = d.layerCount();
        s->duplicateLayer(QString());
        if (d.layerCount() == before) return false;
    }
    if (!outline && moves && !d.hasSelection() && dx == std::round(dx) && dy == std::round(dy)) {
        if (dx == 0 && dy == 0) return true;
        if (s->moveLocked(d.active())) return false;
        s->moveActiveLayerBy(static_cast<int>(dx), static_cast<int>(dy));
        s->commitMove(tr("Déplacement"));
        return true;
    }
    if (moves && dx == std::round(dx) && dy == std::round(dy) && d.hasSelection() && !(flags & Op::Copy)) {
        if (dx == 0 && dy == 0) return true;
        if (outline) {
            s->moveOutlineTo(d.selection(), static_cast<int>(dx), static_cast<int>(dy));
            s->endMoveOutline();
            return true;
        }
        // Les pixels sélectionnés, comme l'outil Déplacement ; un objet qu'il refuse passe par la transformation
        if (s->beginMoveSelected(false, s->docColor(toRgba8(tools_.background))).isEmpty()) {
            s->moveSelectedTo(static_cast<int>(dx), static_cast<int>(dy));
            s->endMoveSelected();
            return true;
        }
    }
    const int part = flags & 15;
    if (!outline && !perspective && op.v[0] == 100 && op.v[1] == 100 && std::abs(op.v[2]) == 90 && part == 0 && dx == 0 && dy == 0) {
        s->turnLayer(op.v[2] > 0 ? img::Turn::Rotate90Cw : img::Turn::Rotate90Ccw);
        return true;
    }
    if (!s->beginTransform(outline)) return false;
    // Autour du point de référence du cadre, comme les champs de la barre d'options
    const QRectF r = s->floatingBox();
    static constexpr double places[9][2] = {{.5, .5}, {0, 0}, {1, 0}, {1, 1}, {0, 1}, {.5, 0}, {1, .5}, {.5, 1}, {0, .5}};
    const double x = r.x() + r.width() * places[std::min(part, 8)][0], y = r.y() + r.height() * places[std::min(part, 8)][1];
    const double a = qDegreesToRadians(op.v[2]), c = std::cos(a), sn = std::sin(a), sx = op.v[0] / 100, sy = op.v[1] / 100;
    img::Affine m{c * sx, sn * sx, -sn * sy, c * sy, 0, 0};
    m.tx = x + dx - m.a * x - m.c * y;
    m.ty = y + dy - m.b * x - m.d * y;
    const int shifted = flags / Op::MethodShift;
    const img::Resample method = shifted > 0 ? static_cast<img::Resample>(std::min(shifted - 1, static_cast<int>(img::Resample::Automatic))) : tools_.transformInterpolation();
    if (perspective) {
        // L'échelle et la perspective dans le cadre d'origine, puis la rotation et le décalage. Un coin qui passerait derrière
        // l'horizon : Photoshop refuse aussi.
        for (const double cx : {r.left() - x, r.right() - x})
            for (const double cy : {r.top() - y, r.bottom() - y})
                if (1 + ph * cx + pv * cy < 0.01) {
                    s->endTransform(nullptr, method);
                    return false;
                }
        const img::Homography local{{m.a, m.c, 0, m.b, m.d, 0, ph, pv, 1}}, from{{1, 0, -x, 0, 1, -y, 0, 0, 1}}, to{{1, 0, x + dx, 0, 1, y + dy, 0, 0, 1}};
        s->endTransformProjective(to * local * from, method, {}, shifted > 0);
        return true;
    }
    s->endTransform(&m, method, {}, shifted > 0);
    return true;
}

std::vector<std::string> MainWindow::actionValues(const img::ActionStep& step) const
{
    // Un effet de la Galerie enregistré par Photoshop prend les couleurs du moment, pas celles de l'étape
    std::vector<std::string> values = step.values;
    const auto at = std::ranges::find(values, img::psd::kGalleryColors);
    if (at == values.end()) return values;
    values.erase(at);
    auto stack = img::gallery::recorded(values);
    const auto rgb = [](const QColor& c) { return std::array<float, 3>{c.redF(), c.greenF(), c.blueF()}; };
    for (auto& e : stack) {
        e.foreground = rgb(tools_.foreground);
        e.background = rgb(tools_.background);
    }
    for (std::string& v : values)
        if (const size_t hash = v.find('#'); v.starts_with("l:") && hash != std::string::npos && !stack.empty()) v = v.substr(0, hash + 1) + img::gallery::encode(stack);
    return values;
}

bool MainWindow::playPhotoshopOp(const img::atn::Op& op)
{
    using Kind = img::atn::Op::Kind;
    const auto rgb = [](double r, double g, double b) {
        return QColor::fromRgbF(static_cast<float>(std::clamp(r, 0.0, 1.0)), static_cast<float>(std::clamp(g, 0.0, 1.0)), static_cast<float>(std::clamp(b, 0.0, 1.0)));
    };
    switch (op.kind) { // sans document
    case Kind::Color: (op.v[0] == 0 ? tools_.foreground : tools_.background) = rgb(op.v[1], op.v[2], op.v[3]); colorsChanged(); return true;
    case Kind::DefaultColors:
        tools_.foreground = Qt::black;
        tools_.background = Qt::white;
        colorsChanged();
        return true;
    case Kind::SwapColors: std::swap(tools_.foreground, tools_.background); colorsChanged(); return true;
    case Kind::NewDocument: {
        const auto side = [&](double v) { return static_cast<int>(std::lround(static_cast<int>(op.v[4]) == img::atn::Op::Points ? v * op.v[2] / 72 : v)); };
        const int w = side(op.v[0]), h = side(op.v[1]);
        if (w < 1 || h < 1 || w > 300000 || h > 300000) return false;
        const char fill = static_cast<char>(op.v[3]);
        CanvasWidget* c = newDocument(w, h, fill != 't', fill == 'b' ? tools_.background : QColor(Qt::white), op.v[2]);
        if (!op.text.empty()) c->session()->setUntitledName(QString::fromStdString(op.text));
        updateActions();
        return true;
    }
    default: break;
    }
    Session* s = idleSession();
    if (!s) return false;
    const img::Document& d = s->doc();
    const int active = d.activeOrNone();
    using Op = img::atn::Op;
    // Une longueur du document, en pixels
    const auto length = [&d](double v, double u, int side) { const int unit = static_cast<int>(u); return unit == Op::Percent ? v * side / 100 : unit == Op::Points ? v * d.resolution / 72 : v; };
    const auto run = [this](const char* id) {
        updateActions();
        QAction* a = commands_.value(QLatin1String(id));
        if (!a || !a->isEnabled()) return false;
        a->trigger();
        return true;
    };
    // La première couche alpha de ce nom ; sinon −1
    const auto channelNamed = [&d](const std::string& name) {
        for (size_t k = 0; k < d.channels.size(); ++k)
            if (!d.channels[k].quickMask && d.channels[k].name == name) return static_cast<int>(k);
        return -1;
    };
    const auto layerNamed = [&d](const std::string& name, double rank = 0) { // rank : parmi ceux de ce nom, du plus haut
        for (int i = d.layerCount() - 1; i >= 0; --i)
            if (d.layer(i).name == name && --rank < 0) return i;
        return -1;
    };
    const auto pathNamed = [s](const std::string& name) {
        const auto& paths = s->paths();
        const auto at = std::ranges::find_if(paths, [&](const img::NamedPath& p) { return name.empty() ? p.work : !p.work && p.name == name; });
        return at == paths.end() ? -1 : static_cast<int>(at - paths.begin());
    };
    const auto combine = [](double v) { return static_cast<img::Mask::Op>(std::clamp(static_cast<int>(v), 0, 3)); };
    const auto unlocked = [&](int i) { return i >= 0 && !(d.layer(i).allLocks() & img::LockAll); };
    // L'opacité ou le fond des calques choisis
    const auto levels = [&d](bool opacity) {
        std::vector<uint8_t> out;
        for (const int i : d.selectedLayers()) out.push_back(opacity ? d.layer(i).opacity : d.layer(i).fillOpacity);
        return out;
    };
    // La couleur d'un Remplir ou d'un Fond du tracé
    const auto fillColor = [&](char content) {
        return content == 'b'   ? tools_.background
               : content == 'w' ? QColor(Qt::white)
               : content == 'k' ? QColor(Qt::black)
               : content == 'g' ? QColor(128, 128, 128)
               : content == 'c' ? opColor(op.text).value_or(tools_.foreground)
                                : tools_.foreground;
    };
    // « Contour progressif » d'un outil de sélection
    const auto soft = [](img::Mask shape, double feather) { return feather > 0 ? img::featherSelection(shape, static_cast<float>(feather), false) : shape; };
    switch (op.kind) {
    case Kind::LoadChannel: {
        const auto how = combine(op.v[0]);
        switch (static_cast<int>(op.v[1])) {
        case Op::Channel: return s->loadSelection(Session::SelectionSource::Channel, channelNamed(op.text), false, how);
        case Op::Composite: return s->loadSelection(Session::SelectionSource::Color, static_cast<int>(op.v[3]) - 1, false, how);
        case Op::Transparency:
        case Op::LayerMask: {
            const int i = op.text.empty() ? active : layerNamed(op.text, op.v[2]);
            const bool mask = static_cast<int>(op.v[1]) == Op::LayerMask;
            if (i < 0 || (mask ? !d.layer(i).mask : !d.layer(i).hasPixels())) return false;
            s->selectFromLayer(i, mask, how);
            return true;
        }
        case Op::Target: {
            if (s->alphaTarget() >= 0) return s->loadSelection(Session::SelectionSource::Channel, s->alphaTarget(), false, how);
            if (s->editingMask()) return s->loadSelection(Session::SelectionSource::LayerMask, 0, false, how);
            if (s->allColorsTargeted()) return s->loadSelection(Session::SelectionSource::Color, -1, false, how);
            const unsigned target = s->colorTarget();
            return std::has_single_bit(target) && s->loadSelection(Session::SelectionSource::Color, std::countr_zero(target), false, how);
        }
        default: return false;
        }
    }
    case Kind::SaveSelection: return s->saveSelection(-1, QString::fromStdString(op.text), img::Mask::Op::Replace);
    case Kind::DuplicateChannel: {
        const int k = s->alphaTarget();
        if (k < 0 || d.channels[static_cast<size_t>(k)].quickMask) return false;
        const QString name = op.text.empty() ? tr("%1 copie").arg(QString::fromStdString(d.channels[static_cast<size_t>(k)].name)) : QString::fromStdString(op.text);
        const size_t before = d.channels.size();
        if (!s->duplicateChannel(k, name) || d.channels.size() <= before) return false;
        // La copie devient la couche ciblée, comme dans Photoshop
        int at = static_cast<int>(d.channels.size()) - 1;
        while (at > 0 && d.channels[static_cast<size_t>(at)].quickMask) --at;
        s->selectChannel(img::alphaBase(d) + at, false);
        return true;
    }
    case Kind::DeleteChannel: {
        if (op.text.empty() && s->alphaTarget() < 0) return s->editingMask() && run("layer.layerMask.delete");
        return s->deleteChannel(op.text.empty() ? s->alphaTarget() : channelNamed(op.text));
    }
    case Kind::ChannelOptions:
    case Kind::RenameChannel: {
        const int k = s->alphaTarget();
        if (k < 0 || d.channels[static_cast<size_t>(k)].quickMask) return false;
        img::AlphaChannel options = d.channels[static_cast<size_t>(k)];
        options.name = op.text;
        if (op.kind == Kind::ChannelOptions) {
            options.selectedAreas = op.v[0] != 0;
            for (size_t c = 0; c < 3; ++c) options.color[c] = static_cast<float>(op.v[c + 1]);
            options.opacity = static_cast<float>(op.v[4] / 100);
        }
        return s->setChannelOptions(k, options, tr("Options de couche"));
    }
    case Kind::SelectChannel: {
        if (!op.text.empty()) {
            const int k = channelNamed(op.text);
            if (k < 0) return false;
            s->selectChannel(img::alphaBase(d) + k, op.v[2] != 0);
            return true;
        }
        // La couche composite existe dans tous les modes
        if (op.v[0] >= 0 && static_cast<int>(op.v[1]) != static_cast<int>(d.color.format.mode)) return false;
        s->selectChannel(static_cast<int>(op.v[0]), op.v[2] != 0);
        s->setEditingMask(false); // la cible redevient les pixels, comme au panneau
        return true;
    }
    case Kind::ColorChannel:
        s->setChannelVisible(static_cast<int>(op.v[0]), op.v[1] != 0);
        return true;
    case Kind::MoveChannel: {
        const int k = channelNamed(op.text);
        return k >= 0 && (k == static_cast<int>(op.v[0]) || s->moveChannel(k, static_cast<int>(op.v[0])));
    }
    case Kind::TargetMask:
        if (op.v[0] != 0 && !s->hasMask()) return false;
        if (s->alphaTarget() >= 0) s->selectChannel(-1, false);
        s->setEditingMask(op.v[0] != 0);
        return true;
    case Kind::ShowChannel: {
        const int k = channelNamed(op.text);
        if (k < 0) return false;
        s->setChannelVisible(img::alphaBase(d) + k, op.v[0] != 0);
        return true;
    }
    case Kind::NewChannel: {
        img::AlphaChannel c;
        c.name = op.text.empty() ? s->nextChannelName().toStdString() : op.text;
        c.selectedAreas = op.v[0] != 0;
        for (size_t k = 0; k < 3; ++k) c.color[k] = static_cast<float>(op.v[k + 1]);
        c.opacity = static_cast<float>(op.v[4] / 100);
        return s->newChannel(c);
    }
    case Kind::DeleteLayer: {
        const int i = layerNamed(op.text);
        if (i < 0) return false;
        s->setActiveLayer(i);
        if (!s->activeIsGroup()) return run("layer.delete");
        s->removeLayer(true); // et son contenu, sans la question de la commande
        return true;
    }
    case Kind::NewLayer: {
        if (!s->layerModeRefusal().isEmpty()) return false;
        const auto mode = static_cast<img::BlendMode>(static_cast<int>(op.v[0]));
        std::optional<img::Rgba8> neutral;
        if (op.v[3] != 0) {
            const auto n = neutralColor(mode);
            if (!n) return false;
            neutral = n->first;
        }
        s->newLayer(QString::fromStdString(op.text), std::clamp(static_cast<int>(op.v[4]), 0, 7), mode, qRound(op.v[1]), op.v[2] != 0, neutral);
        return true;
    }
    case Kind::NewFill: {
        const auto content = img::atn::fill(op);
        if (!content) return false;
        const bool gradient = content->kind == img::FillContent::Kind::Gradient;
        const QString kind = gradient ? tr("Dégradé") : tr("Couleur unie");
        const std::string name = img::atn::parted(op.text).first;
        s->newContentLayer(
            [&](img::Layer& l) {
                l.fill = std::make_shared<const img::FillContent>(*content);
                l.clipped = op.v[2] != 0 && d.layerCount() > 1;
                l.color = static_cast<uint8_t>(std::clamp(op.v[4], 0.0, 7.0));
            },
            name.empty() ? nextLayerName(d, kind) : QString::fromStdString(name), kind, static_cast<img::BlendMode>(static_cast<int>(op.v[0])), qRound(op.v[1]), true);
        if (s->hasMask()) s->setEditingMask(true); // l'étape suivante, « Nuages » par exemple, vise le masque
        return true;
    }
    case Kind::Guide:
        s->addGuide({op.v[0] != 0, length(op.v[1], op.v[2], op.v[0] != 0 ? d.width() : d.height()), std::nullopt}, tr("Nouveau repère"));
        return true;
    case Kind::GuideLayout: {
        img::GuideLayout l;
        l.columns = static_cast<int>(op.v[0]);
        l.rows = static_cast<int>(op.v[2]);
        l.gutter = length(op.v[1], op.v[5], d.width());
        l.rowGutter = length(op.v[3], op.v[5], d.height());
        l.clear = op.v[4] != 0;
        std::string why;
        auto guides = img::layoutGuides(l, d.bounds(), d.guides, why);
        if (guides) s->setGuides(std::move(*guides), tr("Nouvelle disposition de repères"));
        return guides.has_value();
    }
    case Kind::Group: return s->groupSelected(QString::fromStdString(op.text));
    case Kind::Crop: {
        Session::CropOptions o;
        o.fitArtboard = false;
        o.deletePixels = static_cast<int>(op.v[5]) & 1;
        o.contentAware = (static_cast<int>(op.v[5]) & 2) && s->contentAwareCropRefusal().isEmpty();
        o.fitArtboard = static_cast<int>(op.v[5]) & 4;
        o.fill = s->docColor(toRgba8(tools_.background));
        o.resample = tools_.imageInterpolation;
        if (const QStringList to = QString::fromStdString(op.text).split(QLatin1Char(';')); to.size() == 3) {
            o.target = QSize(std::clamp(to[0].toInt(), 1, 300000), std::clamp(to[1].toInt(), 1, 300000));
            o.resolution = to[2].toDouble();
        }
        const auto edge = [&](size_t k) { return op.v[4] == 0 ? std::round(op.v[k]) : op.v[k]; };
        s->cropFrame({edge(1), edge(0), edge(3), edge(2), op.v[4]}, o);
        return true;
    }
    case Kind::Transform: return playPhotoshopTransform(s, op);
    case Kind::Distort: {
        const QStringList n = QString::fromStdString(op.text).split(QLatin1Char(';'));
        const int flags = static_cast<int>(op.v[0]);
        const bool outline = flags & Op::Outline;
        if (n.size() != 9 || (outline ? !d.hasSelection() : !d.hasActive())) return false;
        img::Homography local;
        for (size_t k = 0; k < 9; ++k) local.m[k] = n[static_cast<qsizetype>(k)].toDouble();
        if (!s->beginTransform(outline)) return false;
        const QRectF r = s->floatingBox();
        const double x = r.center().x(), y = r.center().y();
        const img::Resample method = flags >= Op::MethodShift ? static_cast<img::Resample>(std::min(flags / Op::MethodShift - 1, static_cast<int>(img::Resample::Automatic))) : tools_.transformInterpolation();
        // Sur un cadre plus grand, un coin peut passer derrière l'horizon
        for (const double cx : {r.left() - x, r.right() - x})
            for (const double cy : {r.top() - y, r.bottom() - y})
                if (local.m[6] * cx + local.m[7] * cy + local.m[8] < 0.01) {
                    s->endTransform(nullptr, method);
                    return false;
                }
        s->endTransformProjective(img::Homography{{1, 0, x, 0, 1, y, 0, 0, 1}} * local * img::Homography{{1, 0, -x, 0, 1, -y, 0, 0, 1}}, method, {}, flags >= Op::MethodShift);
        return true;
    }
    case Kind::Warp:
    case Kind::PuppetWarp:
    case Kind::PerspectiveWarp: {
        // En pixels du document, comme dans PhotoCraft : l'étape ne suit pas le cadre du calque où elle se joue
        const int flags = static_cast<int>(op.v[5]);
        const img::Resample method = img::offeredTransformMethod(d, flags >= Op::MethodShift ? static_cast<img::Resample>(std::min(flags / Op::MethodShift - 1, static_cast<int>(img::Resample::Automatic))) : tools_.transformInterpolation());
        if (op.kind == Kind::Warp) {
            const bool outline = flags & Op::Outline;
            const auto warp = img::atn::warp(op);
            if (!warp || (outline ? !d.hasSelection() : !d.hasActive())) return false;
            // Un calque à la fois ; un texte ne prend que les styles de Déformer le texte
            if (!outline && (!s->transformMembers().empty() || (d.activeLayer()->text && !s->maskTransformTarget()))) return false;
            if (!s->beginTransform(outline)) return false;
            // Sur un objet dynamique déjà déformé, elle remplace sa déformation, ou la retire si elle est plane (PhotoCraft) ; la
            // grille d'un objet tourné se reconnaît à sa boîte
            if (const img::StoredWarp* stored = s->storedWarp()) {
                s->endTransformStoredWarp(*warp, stored->overSource && warp->style == img::WarpStyle::Custom && warp->bounds == stored->warp.bounds);
                return true;
            }
            if (warp->isIdentity()) {
                s->endTransform(nullptr, method);
                return false;
            }
            s->endTransformWarp(*warp, method, {}, tools_.imageInterpolation == img::Resample::Nearest);
            return true;
        }
        if (!s->canPuppetWarp()) return false;
        if (op.kind == Kind::PerspectiveWarp) {
            const auto planes = img::atn::planes(op);
            if (!planes || img::perspectiveIdentity(*planes) || !s->beginTransform(false, true)) return false;
            s->endTransformPerspective(*planes, method);
            return true;
        }
        const auto warp = img::atn::puppet(op);
        if (!warp || warp->isIdentity() || !s->beginTransform(false)) return false;
        const bool meshed = !img::buildPuppetMesh(s->floatingSource(), warp->density, warp->expansion).tris.empty();
        s->endTransformPuppet(*warp, method); // sans pixel assez opaque, il rend le calque tel quel
        return meshed;
    }
    case Kind::PerspectiveCrop: {
        const QStringList n = QString::fromStdString(op.text).split(QLatin1Char(';'));
        const int w = static_cast<int>(op.v[0]), h = static_cast<int>(op.v[1]);
        if (n.size() != 8 || w < 1 || h < 1 || w > 300000 || h > 300000) return false;
        img::Quad q;
        for (size_t k = 0; k < 4; ++k) q[k][0] = n[static_cast<qsizetype>(2 * k)].toDouble(), q[k][1] = n[static_cast<qsizetype>(2 * k + 1)].toDouble();
        return img::convexQuadAnyWinding(q) && s->perspectiveCrop(q, w, h, s->docColor(toRgba8(tools_.background)), tools_.transformInterpolation());
    }
    case Kind::Bucket: {
        if (!currentCanvas() || currentCanvas()->isStroking() || !canPaint(s) || s->targetLocked()) return false;
        const QPoint at(static_cast<int>(std::floor(length(op.v[0], op.v[2], d.width()))), static_cast<int>(std::floor(length(op.v[1], op.v[2], d.height()))));
        const int flags = static_cast<int>(op.v[4]);
        const auto [mode, name] = img::atn::parted(op.text);
        const img::Pattern* pattern = !(flags & Op::WithPattern) ? nullptr : name.empty() ? &tools_.pattern : PatternLibrary::instance().find(name);
        if (!s->docRect().contains(at) || ((flags & Op::WithPattern) && !pattern)) return false;
        img::FillOptions options;
        options.opacity = static_cast<float>(std::clamp(op.v[5], 0.0, 100.0)) / 100.0f;
        options.mode = usableMode(static_cast<img::BlendMode>(std::clamp(QString::fromStdString(mode).toInt(), 0, static_cast<int>(img::BlendMode::Clear))), s->targetHasTransparency(), true);
        return s->bucketFill(at, s->docColor(toToolColor(tools_.foreground)), qRound(op.v[3]), !(flags & Op::Scattered), flags & Op::Smooth, flags & Op::Merged, options, pattern);
    }
    case Kind::PaintStroke: {
        CanvasWidget* c = currentCanvas();
        return c && c->session() == s && canPaint(s) && c->playTape(op.text);
    }
    case Kind::AddText: {
        const auto bytes = img::base64Decode(op.text);
        img::Document own;
        std::string error;
        if (!bytes || !img::decodeDocument(bytes->data(), bytes->size(), own, error)) return false;
        const auto from = std::ranges::find_if(own.layers(), [](const img::Layer& l) { return l.text != nullptr; });
        if (from == own.layers().end()) return false;
        img::TextContent t = *from->text;
        if (op.v[2] != 0) { // un autre texte pour le calque actif, à sa place
            if (active < 0 || !d.layer(active).text || !unlocked(active)) return false;
            s->changeActiveText(
                [&](const img::TextContent& was) {
                    img::TextContent to = t;
                    to.m = was.m;
                    return to;
                },
                tr("Modifier le calque de texte"));
            return true;
        }
        const double k = own.resolution > 0 && d.resolution > 0 ? d.resolution / own.resolution : 1;
        for (size_t i = 0; i < 4; ++i) t.m[i] *= k;
        t.m[4] = std::round(op.v[0] * d.width() / 100), t.m[5] = std::round(op.v[1] * d.height() / 100);
        s->newTextLayer(t);
        s->commit(tr("Calque de texte"));
        return true;
    }
    case Kind::Style: {
        const auto style = img::atn::style(op);
        if (!style || !unlocked(active) || !s->canStyle(active)) return false;
        if (op.v[0] != 0 || op.v[2] != 0) { // l'éclairage global du document, dans le même état
            img::GlobalLight light = d.light;
            if (op.v[0] != 0) light.angle = static_cast<float>(op.v[1]);
            if (op.v[2] != 0) light.altitude = static_cast<float>(op.v[3]);
            s->setGlobalLight(light, QString());
        }
        return s->setLayerStyle(active, *style, tr("Style de calque"));
    }
    case Kind::LayerFill: {
        if (!unlocked(active) || d.layer(active).group) return false;
        const auto was = levels(false);
        s->setSelectedFillOpacity(qRound(op.v[0]));
        if (levels(false) != was) s->commitLayerFillOpacity();
        return true;
    }
    case Kind::LayerColor:
        if (active < 0) return false;
        s->setLayerColor(std::clamp(static_cast<int>(op.v[0]), 0, 7));
        return true;
    case Kind::Reorder: {
        const int ref = op.text.empty() ? -1 : layerNamed(op.text, op.v[0]);
        if (active < 0 || (ref < 0 && !op.text.empty()) || (op.v[1] != 0 && !d.isGroup(ref))) return false;
        return s->moveSelectedBlocks(ref, op.v[1] != 0, ref < 0 ? 0 : op.v[1] != 0 ? d.depth(ref) + 1 : std::min(static_cast<int>(op.v[2]), d.depth(ref)), op.v[3] != 0);
    }
    case Kind::EffectVisible: {
        const int i = op.text.empty() ? active : layerNamed(op.text, op.v[3]);
        if (i < 0 || !d.layer(i).style) return false;
        int effect = -1;
        if (op.v[0] >= 0) {
            double rank = op.v[1];
            const auto& items = d.layer(i).style->items;
            for (size_t k = 0; k < items.size() && effect < 0; ++k)
                if (static_cast<int>(items[k].kind) == static_cast<int>(op.v[0]) && --rank < 0) effect = static_cast<int>(k);
            if (effect < 0) return false;
        }
        return s->setEffectVisible(i, effect, op.v[2] != 0);
    }
    case Kind::SelectPath: {
        const int to = !op.text.empty() || op.v[0] == 0 ? pathNamed(op.text) : op.v[0] == 2 ? Session::kLayerPath : -1;
        if (to == -1 && (!op.text.empty() || op.v[0] != 1)) return false;
        if (to == Session::kLayerPath && !s->hasLayerPath()) return false;
        s->setActivePath(to);
        return true;
    }
    case Kind::NewPath: s->newPath(op.text.empty() ? s->nextPathName() : QString::fromStdString(op.text)); return true;
    case Kind::SavePath: {
        const int work = pathNamed({});
        if (work < 0) return false;
        s->savePath(work, op.text.empty() ? s->nextPathName() : QString::fromStdString(op.text));
        return true;
    }
    case Kind::RenamePath:
    case Kind::DuplicatePath:
    case Kind::DeletePath: {
        const int i = s->activePath();
        if (i < 0) return false;
        const auto& path = s->paths()[static_cast<size_t>(i)];
        if (op.kind == Kind::DeletePath) s->deletePath(i);
        else if (op.kind == Kind::RenamePath) {
            if (path.work) return false;
            s->renamePath(i, QString::fromStdString(op.text));
        } else {
            const QString name = op.text.empty() ? QString::fromStdString(path.name) + tr(" copie") : QString::fromStdString(op.text);
            s->renamePath(s->duplicatePath(i), name);
        }
        return true;
    }
    case Kind::ClippingPath: {
        const int i = op.text.empty() ? -1 : pathNamed(op.text);
        return (i >= 0 || op.text.empty()) && (s->setClippingPath(i, op.v[0]) || true);
    }
    case Kind::PathSelection: return s->pathAt(s->activePath()) && s->selectionFromPath(s->activePath(), op.v[1], op.v[2] != 0, combine(op.v[0]));
    case Kind::WorkPath: return d.hasSelection() && s->workPathFromSelection(op.v[0]);
    case Kind::SetPath: {
        auto path = img::atn::path(op);
        return path && s->workPathFromPath(std::move(*path), tr("Définir le tracé de travail"));
    }
    case Kind::FillPath: {
        const int i = s->activePath();
        if (!currentCanvas() || currentCanvas()->isStroking() || !s->pathAt(i) || !canPaint(s)) return false;
        const char content = static_cast<char>(op.v[0]);
        const img::Pattern* pattern = content != 'p' ? nullptr : op.text.empty() ? &tools_.pattern : PatternLibrary::instance().find(op.text);
        if (content == 'p' && !pattern) return false;
        img::FillOptions options;
        options.opacity = static_cast<float>(op.v[1]) / 100.0f;
        options.mode = usableMode(static_cast<img::BlendMode>(static_cast<int>(op.v[2])), !s->grayTarget() && s->targetHasTransparency(), !s->grayTarget());
        options.preserveTransparency = op.v[3] != 0;
        return s->fillPath(i, toToolColor(fillColor(content)), options, op.v[4], op.v[5] != 0, pattern);
    }
    case Kind::StrokePath: {
        CanvasWidget* c = currentCanvas();
        return c && c->session() == s && s->pathAt(s->activePath()) && canPaint(s) && c->strokePath(s->pathForPainting(s->activePath(), {}), static_cast<Tool>(static_cast<int>(op.v[0])), op.v[1] != 0);
    }
    case Kind::SelectSnapshot:
    case Kind::DeleteSnapshot: {
        for (int i = 0; i < s->history().snapshotCount(); ++i)
            if (s->history().snapshotName(i) == op.text) return op.kind == Kind::SelectSnapshot ? s->selectSnapshot(i) : s->deleteSnapshot(i);
        return false;
    }
    case Kind::DeleteState: return s->deleteHistoryFrom(s->history().index() + static_cast<int>(op.v[0]));
    case Kind::Lock:
        if (active < 0 || d.layer(active).background) return false;
        s->setSelectedLocks(static_cast<uint8_t>(op.v[0]), static_cast<uint8_t>(op.v[1]));
        return true;
    case Kind::Stroke: {
        if (!currentCanvas() || currentCanvas()->isStroking() || !canPaint(s) || !s->canStroke()) return false;
        const auto color = opColor(op.text);
        img::FillOptions options;
        options.opacity = static_cast<float>(op.v[2]) / 100.0f;
        options.mode = usableMode(static_cast<img::BlendMode>(static_cast<int>(op.v[3])), !s->grayTarget() && s->targetHasTransparency(), !s->grayTarget());
        options.preserveTransparency = op.v[4] != 0;
        return s->stroke(qRound(op.v[0]), static_cast<int>(op.v[1]), toRgba8(color.value_or(tools_.foreground)), options);
    }
    case Kind::Fade:
        if (!s->fadeable()) return false;
        s->fadePreview(qRound(op.v[0]), static_cast<img::BlendMode>(static_cast<int>(op.v[1])));
        s->endFade(true);
        return true;
    case Kind::Polygon: {
        const QStringList parts = QString::fromStdString(op.text).split(QLatin1Char(';'));
        std::vector<img::PointF> points;
        for (qsizetype k = 0; k + 1 < parts.size(); k += 2)
            points.push_back({static_cast<float>(length(parts[k].toDouble(), op.v[1], d.width())), static_cast<float>(length(parts[k + 1].toDouble(), op.v[1], d.height()))});
        if (points.size() < 3) return false;
        const img::Mask shape = soft(img::Mask::polygon(d.width(), d.height(), points, op.v[2] != 0), op.v[3]);
        if (static_cast<int>(op.v[0]) == Op::Replace) s->selectMask(shape, tr("Lasso polygonal"));
        else s->combineSelection(shape, combine(op.v[0]), tr("Lasso polygonal"));
        return true;
    }
    case Kind::Wand: {
        const QPoint at(static_cast<int>(std::floor(length(op.v[0], op.v[2], d.width()))), static_cast<int>(std::floor(length(op.v[1], op.v[2], d.height()))));
        if (!s->docRect().contains(at)) return false;
        const int flags = static_cast<int>(op.v[5]);
        return s->magicWand(at, tools_.wand.sampleSize, qRound(op.v[3]), flags ? !(flags & Op::AnyPlace) : tools_.wand.contiguous, op.v[4] != 0, flags ? (flags & Op::AllLayers) != 0 : tools_.wand.allLayers, combine(flags & 3));
    }
    case Kind::Grow:
        if (!d.hasSelection()) return false;
        s->growSelection(qRound(op.v[0]), tools_.wand.allLayers, true);
        return true;
    case Kind::StampVisible: return s->stampVisible();
    case Kind::ShowOnly: return s->showOnly(active);
    case Kind::MoveTo: {
        const auto to = img::atn::moveTarget(d, active, static_cast<int>(op.v[0]));
        if (to.at < 0) return false;
        if (to.at != active || to.depth != d.depth(active)) s->moveLayerBlock(active, to.at, to.depth);
        return true;
    }
    case Kind::Subject: selectSubject(false); return true;
    case Kind::ConvertProfile: {
        const img::IccProfilePtr profile = img::resolveProfile(op.text);
        if (!profile) return false;
        img::Document doc = d;
        const bool flatten = op.v[3] != 0 && d.layerCount() > 1;
        if (flatten) img::flattenNative(doc, tr("Arrière-plan").toStdString());
        const auto own = img::embeddedProfile(doc.color);
        const bool same = own && doc.color.format.mode != img::ColorMode::Indexed && img::sameColors(own, profile);
        if (!same && !img::convertToProfile(doc, profile, {static_cast<img::RenderingIntent>(static_cast<int>(op.v[0])), op.v[1] != 0, op.v[2] != 0 && doc.color.format.sample == img::SampleType::U8})) return false;
        if (!same || flatten) s->replaceColors(std::move(doc), tr("Convertir en profil"));
        return true;
    }
    case Kind::Close: {
        CanvasWidget* c = currentCanvas();
        if (!c || c->session() != s) return false;
        if (op.v[0] != 0 && !save(c)) return false;
        if (op.v[0] == 0) s->setUnsaved(false); // les modifications sont abandonnées, comme l'action le demande
        return closeTab(tabs_->currentIndex());
    }
    case Kind::ClearHistory: s->purgeHistory(true); return true;
    case Kind::PixelAspect: s->setPixelAspect(op.v[0], QString::fromStdString(op.text), tr("Format des pixels")); return true;
    case Kind::TextWarp: {
        if (active < 0 || !d.layer(active).text) return false;
        s->changeActiveText(
            [&](const img::TextContent& t) {
                img::TextContent to = t;
                to.warpStyle = static_cast<uint8_t>(std::clamp(static_cast<int>(op.v[0]), 0, 16));
                to.warpVertical = op.v[1] != 0;
                to.warpBend = static_cast<float>(op.v[2]);
                to.warpHDistort = static_cast<float>(op.v[3]);
                to.warpVDistort = static_cast<float>(op.v[4]);
                return to;
            },
            tr("Déformer le texte"));
        return true;
    }
    case Kind::NewText: {
        auto t = img::atn::newText(op);
        if (!t) return false;
        // Les corps sont en points : la matrice les met à la résolution du document
        const double k = d.resolution > 0 ? d.resolution / 72 : 1;
        t->text.m = {k * t->scaleX, 0, 0, k * t->scaleY, std::round(t->x * d.width() / 100), std::round(t->y * d.height() / 100)};
        s->newTextLayer(t->text);
        s->commit(tr("Outil Texte horizontal"));
        return true;
    }
    case Kind::Save: {
        CanvasWidget* c = currentCanvas();
        if (!c || c->session() != s) return false;
        const auto [where, format] = img::atn::parted(op.text);
        const QString answers = QString::fromStdString(format).section(QLatin1Char(';'), 1);
        QString path = QString::fromStdString(where);
        if (op.v[1] != 0) {
            // Sous le nom du document, dans le dossier de l'étape
            if (!QFileInfo(path).isDir()) return false;
            path = QDir(path).filePath(QFileInfo(s->title()).completeBaseName() + QLatin1Char('.') + QString::fromStdString(format).section(QLatin1Char(';'), 0, 0));
        }
        imageio::WriteOptions options;
        if (op.v[0] != 0 && isOwnFile(s, path) && op.v[3] == 0) {
            // Une copie ne remplace pas le fichier du document sans accord (PhotoCraft)
            statusBar()->showMessage(tr("« %1 » est le fichier du document : choisissez un autre dossier pour la copie.").arg(QFileInfo(path).fileName()), 10000);
            return false;
        }
        if (op.v[0] != 0 && op.v[1] != 0) options.tiffLayers = false; // une copie dans un dossier est aplatie, sauf réponse contraire
        if (!answers.isEmpty() && !saveoptions::setAnswers(options, answers)) return false;
        if (op.v[2] >= 0) options.quality = std::clamp(qRound(op.v[2] * 100 / 12), 1, 100);
        const int left = static_cast<int>(op.v[4]);
        options.copyLayers = !(left & 1), options.copyAlpha = !(left & 2);
        QString failure;
        if (writeFile(c, path, op.v[0] != 0 || savesCopy(s, path, options), &failure, &options)) return true;
        statusBar()->showMessage(failure, 10000);
        return false;
    }
    case Kind::ScreenView: return (op.text.starts_with("view.") || op.text.starts_with("window.panel.")) && run(op.text.c_str());
    case Kind::CopySelected: {
        const QPoint by(qRound(length(op.v[0], op.v[2], d.width())), qRound(length(op.v[1], op.v[2], d.height())));
        if (!d.hasSelection() || !s->beginMoveSelected(true, toToolColor(tools_.background)).isEmpty()) return false;
        s->moveSelectedTo(by.x(), by.y());
        s->endMoveSelected();
        return true;
    }
    case Kind::DuplicateLayer: return active >= 0 && s->duplicateLayer(QString::fromStdString(op.text));
    case Kind::ApplyMerged: {
        if (!currentCanvas() || currentCanvas()->isStroking() || d.color.format.mode != img::ColorMode::Rgb || !canPaint(s) || !s->paintTarget() || s->grayTarget() || !s->allColorsTargeted()) return false;
        const auto planes = std::make_shared<const img::SourcePlanes>(img::sourcePlanes(d, -1, 0, false));
        const img::Layer* l = d.activeLayer();
        const bool keep = l->background || l->transparencyLocked();
        s->previewFilter([planes, color = d.color, w = d.width(), keep](img::Plane& plane, const img::Rect& area, const img::Mask& sel) {
            img::ApplyBlend b;
            b.mode = img::BlendMode::Normal;
            return img::applyImage(plane, color, area, sel, *planes, w, b, 1.0f, keep);
        });
        s->endPreview(true, tr("Appliquer une image"));
        return true;
    }
    case Kind::Calculation: {
        const auto [first, second] = img::atn::parted(op.text);
        std::array<std::vector<float>, 2> planes;
        for (size_t k = 0; k < 2; ++k) {
            const auto from = img::atn::calculationSource(k ? second : first);
            if (!from) return false;
            int channel = 0;
            if (from->kind == img::atn::CalculationInput::Kind::Merged) {
                if (d.color.format.mode != img::ColorMode::Rgb) return false;
                channel = from->color + 1;
            } else {
                const int at = from->kind == img::atn::CalculationInput::Kind::Channel ? channelNamed(from->name) : s->alphaTarget();
                const unsigned colors = s->colorTarget();
                if (at >= 0) channel = img::kSourceAlpha + at;
                else if (from->kind == img::atn::CalculationInput::Kind::Target && !s->grayTarget() && std::has_single_bit(colors)) channel = std::countr_zero(colors) + 1;
                else return false;
            }
            planes[k] = img::grayPlane(d, -1, channel, false);
        }
        img::ApplyBlend b;
        b.kind = op.v[0] < 0 ? img::ApplyBlend::Kind::Add : img::ApplyBlend::Kind::Mode;
        if (op.v[0] >= 0) b.mode = static_cast<img::BlendMode>(static_cast<int>(op.v[0]));
        b.scale = static_cast<float>(std::clamp(op.v[2], 1.0, 2.0));
        b.offset = static_cast<float>(std::clamp(op.v[3], -255.0, 255.0));
        return s->applyCalculations(img::calculations(planes[0], planes[1], b, 1.0f), op.v[1] != 0 ? 2 : 0);
    }
    case Kind::Gradient: {
        if (!currentCanvas() || currentCanvas()->isStroking() || !canPaint(s)) return false;
        const int unit = static_cast<int>(op.v[4]) % 10, look = static_cast<int>(op.v[5]);
        const QPointF from(length(op.v[0], unit, d.width()), length(op.v[1], unit, d.height())), to(length(op.v[2], unit, d.width()), length(op.v[3], unit, d.height()));
        // Le dégradé par défaut : du premier plan à l'arrière-plan, opaque
        ToolState classic = tools_;
        classic.gradient = GradientSettings{};
        classic.gradient.method = img::GradientMethod::Classic;
        img::GradientOptions o;
        o.type = static_cast<img::GradientType>(std::clamp(static_cast<int>(op.v[4]) / 10, 0, static_cast<int>(img::GradientType::Diamond)));
        o.from = toToolColor(tools_.foreground);
        o.to = toToolColor(tools_.background);
        o.stops = classic.gradientStops(false, img::linearLight(d.color.format));
        if (!op.text.empty()) { // enregistré avec ses couleurs, comme l'outil les pose
            const auto look = img::atn::gradientLook(op);
            if (!look) return false;
            const bool light = img::linearLight(d.color.format);
            GradientSettings& g = classic.gradient;
            g.preset = img::fillGradientPreset(look->fill);
            g.method = look->fill.method;
            g.transparency = look->transparency;
            img::GradientPreset preset = g.preset;
            preset.smoothness = 1;
            const std::array<float, 3> none{};
            const bool gray = d.color.format.mode == img::ColorMode::Grayscale && (d.color.format.sample == img::SampleType::U8 || d.color.format.sample == img::SampleType::U16) && !s->grayTarget() && !s->inQuickMask();
            if (s->grayTarget() || s->inQuickMask() || !img::setLinearToolGradient(o, d.color.format, preset, none, none, g.method, g.transparency)) o.stops = classic.gradientStops(gray, light);
            o.fill.opacity = static_cast<float>(look->opacity) / 100.0f;
            o.fill.mode = usableMode(static_cast<img::BlendMode>(look->mode), s->targetHasTransparency(), true);
            if (const auto greyed = img::greyedLayerModes(d.color.format); std::ranges::find(greyed, o.fill.mode) != greyed.end()) o.fill.mode = img::BlendMode::Normal;
            if (!g.transparency) preset.opacity.clear();
            if (s->editingMask() && s->alphaTarget() < 0 && !s->inQuickMask())
                if (auto mask = img::maskToolGradient(preset, none, none, g.method, g.classic, o.fill.mode == img::BlendMode::Normal, d.color)) o.stops = std::move(*mask);
        }
        o.dither = look & 1;
        o.reverse = look & 2;
        return s->gradient(from, to, o);
    }
    case Kind::BlendIf: {
        const QStringList n = QString::fromStdString(op.text).split(QLatin1Char(';'));
        const int source = static_cast<int>(op.v[0]);
        if (n.size() != 8 || source < 0 || source > 3 || !unlocked(active) || !s->canStyle(active) || d.color.format.mode != img::ColorMode::Rgb) return false;
        const img::Layer& l = d.layer(active);
        img::AdvancedBlending advanced = l.advanced;
        for (size_t k = 0; k < 2; ++k) {
            const auto at = [&](size_t i) { return static_cast<float>(std::clamp(n[static_cast<qsizetype>(4 * k + i)].toDouble(), 0.0, 255.0)); };
            img::BlendRange& range = advanced.blendIf[static_cast<size_t>(source)][k];
            for (size_t i = 0; i < 2; ++i) {
                range.black[i] = static_cast<std::remove_reference_t<decltype(range.black[i])>>(at(i));
                range.white[i] = static_cast<std::remove_reference_t<decltype(range.white[i])>>(at(2 + i));
            }
        }
        if (advanced == l.advanced) return true;
        const auto percent = [](uint8_t v) { return (v * 100 + 127) / 255; };
        s->setStyleState(active, l.style ? std::optional(*l.style) : std::nullopt, l.blend, percent(l.opacity), percent(l.fillOpacity), d.light, advanced);
        s->commit(tr("Options de fusion"));
        return true;
    }
    case Kind::LinkLayers: {
        const int other = layerNamed(op.text);
        if (active < 0 || other < 0 || other == active) return false;
        if (d.layer(active).link && d.layer(active).link == d.layer(other).link) return true;
        const std::vector<int> picked = d.selectedLayers();
        s->setLayerSelection({std::min(active, other), std::max(active, other)}, active);
        s->toggleLinkLayers();
        s->setLayerSelection(picked, active);
        s->amendLast();
        return true;
    }
    case Kind::IndexedExact: {
        img::Document doc = d;
        img::IndexedOptions o;
        o.palette = img::PaletteKind::Exact;
        o.forced = img::ForcedColors::None;
        o.dither = img::DitherKind::None;
        if (doc.color.format.mode != img::ColorMode::Rgb || !img::convertToIndexed(doc, o, tr("Index").toStdString(), tr("Arrière-plan").toStdString())) return false;
        s->replaceColors(std::move(doc), tr("Couleurs indexées"));
        return true;
    }
    case Kind::SetLayer: {
        if (active < 0 || (d.layer(active).allLocks() & img::LockAll)) return false;
        if (!op.text.empty()) s->renameLayer(active, QString::fromStdString(op.text));
        if (op.v[1] >= 0) {
            const auto mode = static_cast<img::BlendMode>(static_cast<int>(op.v[1]));
            if (mode == img::BlendMode::PassThrough && !d.layer(active).group) return false;
            s->setSelectedBlend(mode);
        }
        if (op.v[0] >= 0) {
            const auto was = levels(true);
            s->setSelectedOpacity(qRound(op.v[0]));
            if (levels(true) != was) s->commitLayerOpacity();
        }
        return true;
    }
    case Kind::SetAdjustment: {
        const auto adj = img::storedSmartAdjustment({op.text});
        if (active < 0 || !adj || !d.layer(active).adjustment || d.layer(active).adjustment->kind != adj->kind || (d.layer(active).allLocks() & img::LockAll)) return false;
        if (img::smartAdjustmentValue(*d.layer(active).adjustment) == op.text) return true;
        s->setLayerAdjustment(active, *adj);
        const AdjustmentLayerKind* k = adjustmentLayerKind(adj->kind);
        s->commit(k ? tr(k->name) : tr("Réglage"));
        return true;
    }
    case Kind::ShowLayer: {
        const int i = op.text.empty() ? active : layerNamed(op.text, op.v[1]);
        if (i < 0) return false;
        s->setLayerVisible(i, op.v[0] != 0);
        return true;
    }
    case Kind::SelectLayer: {
        // Les lignes du panneau Calques, de haut en bas ; un groupe fermé compte pour une seule (PhotoCraft layer_nav_cmds)
        std::vector<int> rows;
        int closed = -1, here = -1;
        for (int i = d.layerCount() - 1; i >= 0; --i) {
            const img::Layer& l = d.layer(i);
            if (closed >= 0 && l.depth <= closed) closed = -1;
            if (closed < 0) {
                rows.push_back(i);
                if (l.group && !l.expanded) closed = l.depth;
            }
            if (i == active) here = static_cast<int>(rows.size()) - 1;
        }
        const int last = static_cast<int>(rows.size()) - 1;
        if (last < 0) return false;
        int to = -1;
        switch (static_cast<int>(op.v[0])) {
        case img::atn::Op::Named:
            to = layerNamed(op.text, op.v[2]);
            break;
        case img::atn::Op::Front: to = rows.front(); break;
        case img::atn::Op::Back: to = rows.back(); break;
        case img::atn::Op::Above: to = rows[static_cast<size_t>(here < 0 ? 0 : here == 0 ? last : here - 1)]; break;
        case img::atn::Op::Background: if (d.layer(0).background) to = 0; break;
        case img::atn::Op::Below: to = rows[static_cast<size_t>(here < 0 ? last : here == last ? 0 : here + 1)]; break;
        default: break;
        }
        if (to < 0) return false;
        if (op.v[1] == 3) { // retiré de la sélection
            if (d.isSelected(to) && d.selectedLayers().size() > 1) s->toggleLayerSelected(to);
            return true;
        }
        if (op.v[1] != 0 && active >= 0) { // ajouté à la sélection, seul ou avec les calques entre les deux
            std::vector<int> picked = d.selectedLayers();
            const auto a = std::ranges::find(rows, active), b = std::ranges::find(rows, to);
            if (op.v[1] == 2 && a != rows.end() && b != rows.end()) picked.insert(picked.end(), std::min(a, b), std::max(a, b));
            picked.push_back(to);
            std::ranges::sort(picked);
            picked.erase(std::unique(picked.begin(), picked.end()), picked.end());
            s->setLayerSelection(picked, to);
            return true;
        }
        s->setActiveLayer(to);
        return true;
    }
    case Kind::Fill: {
        if (!currentCanvas() || currentCanvas()->isStroking() || s->severalToFill() || !canPaint(s)) return false;
        const char content = static_cast<char>(op.v[0]);
        const QColor color = fillColor(content);
        // Un motif sans nom : le motif courant, le dernier défini
        const img::Pattern* pattern = content != 'p' ? nullptr : op.text.empty() ? &tools_.pattern : PatternLibrary::instance().find(op.text);
        if (content == 'p' && !pattern) return false;
        const img::Layer* layer = d.activeLayer();
        const bool locked = !s->grayTarget() && layer && layer->transparencyLocked();
        const bool transparency = !s->grayTarget() && s->targetHasTransparency();
        // Un masque ou une couche alpha refuse les modes de couleur, Derrière, Effacer et la transparence conservée (PhotoCraft #27910)
        if (const auto asked = static_cast<img::BlendMode>(static_cast<int>(op.v[2])); s->grayTarget() && (op.v[3] != 0 || usableMode(asked, false, false) != asked)) return false;
        img::FillOptions options;
        options.opacity = static_cast<float>(op.v[1]) / 100.0f;
        options.mode = usableMode(static_cast<img::BlendMode>(static_cast<int>(op.v[2])), transparency, !s->grayTarget());
        options.preserveTransparency = locked ? !layer->background : op.v[3] != 0;
        s->fill(toToolColor(color), options, tr("Remplir"), pattern);
        return true;
    }
    case Kind::Select: {
        const auto at = [&](size_t k, int side) { return qRound(length(op.v[k], op.v[5], side)); };
        const int top = at(1, d.height()), left = at(2, d.width()), bottom = at(3, d.height()), right = at(4, d.width());
        if (right <= left || bottom <= top) return false;
        const int shape = static_cast<int>(op.v[0]) % 10, how = static_cast<int>(op.v[0]) / 10;
        const img::Mask mask = soft(shape ? img::Mask::ellipse(d.width(), d.height(), static_cast<float>(left), static_cast<float>(top), static_cast<float>(right), static_cast<float>(bottom), shape == 1)
                                     : img::Mask::rect(d.width(), d.height(), {left, top, right - left, bottom - top}),
                                    QString::fromStdString(op.text).toDouble());
        const QString label = shape ? tr("Sélection elliptique") : tr("Sélection rectangulaire");
        if (how == Op::Replace) s->selectMask(mask, label);
        else s->combineSelection(mask, combine(how), label);
        return true;
    }
    case Kind::ContentFill: {
        const bool remembered = op.v[0] < 0;
        const ContentFillMemory memory = remembered ? rememberedContentFill() : ContentFillMemory{};
        const auto rq = remembered ? std::optional(memory.request) : img::atn::contentFill(op);
        if (!rq || !s->contentAwareFillUnavailable().isEmpty()) return false;
        if (remembered && rq->sampling == img::CafSampling::Custom) { // sa zone est peinte : elle n'est pas retenue
            actionsPanel_->setStepRefusal(ContentAwareFillDialog::tr(kCustomAreaNotRemembered));
            return false;
        }
        const bool sampleAll = remembered ? memory.sampleAll.value_or(d.activeLayer()->pixels.tiles().empty()) : op.v[1] != 0;
        QString why;
        const bool done = s->contentAwareFillWorkspace(d.active(), *rq, remembered ? memory.output : static_cast<Session::CafOutput>(static_cast<int>(op.v[5])), sampleAll, &why);
        if (!done) actionsPanel_->setStepRefusal(why);
        return done;
    }
    case Kind::Snapshot:
        return s->newSnapshot(op.text.empty() ? s->nextSnapshotName() : QString::fromStdString(op.text), static_cast<img::History::SnapshotFrom>(std::clamp(static_cast<int>(op.v[0]), 0, 2))) >= 0;
    default: return false;
    }
}

std::optional<bool> MainWindow::playPhotoshopStep(const img::ActionStep& step)
{
    if (step.values.empty() && !step.dialog) {
        // Photoshop la passe sans rien dire (PhotoCraft, noop_step)
        if (Session* s = idleSession(); s && step.command == "select.deselect" && !s->doc().hasSelection()) return true;
        // « Supprimer » d'un .atn prend le groupe et son contenu, sans la question de la commande
        if (Session* s = idleSession(); s && step.command == "layer.delete" && !step.photoshop.empty() && s->activeIsGroup() && commands_.value(QStringLiteral("layer.delete"))->isEnabled()) {
            s->removeLayer(true);
            return true;
        }
    }
    if (step.values.empty() || !step.values[0].starts_with("x:")) return std::nullopt;
    if (step.values[0] == img::atn::kModeFlatten) {
        const std::pair<const char*, img::ColorMode> modes[] = {{"image.mode.grayscale", img::ColorMode::Grayscale}, {"image.mode.rgb", img::ColorMode::Rgb}, {"image.mode.cmyk", img::ColorMode::Cmyk}, {"image.mode.lab", img::ColorMode::Lab}};
        const auto to = std::ranges::find(modes, step.command, [](const auto& m) { return std::string_view(m.first); });
        updateActions();
        if (to == std::end(modes) || !idleSession() || !commands_.value(QString::fromStdString(step.command))->isEnabled()) return false;
        changeMode(to->second, false, true);
        return true;
    }
    if (step.values[0] == img::atn::kGroupBelow) {
        if (step.dialog) return std::nullopt; // sa boîte s'ouvre
        Session* s = idleSession();
        updateActions();
        if (!s || !commands_.value(QStringLiteral("layer.new.group"))->isEnabled()) return false;
        s->newGroup(s->nextGroupName(), img::BlendMode::PassThrough, 100, true);
        return true;
    }
    if (step.values[0] == img::atn::kGroupAndContents || step.values[0] == img::atn::kGroupOnly) { // Supprimer un groupe, sans sa question
        Session* s = idleSession();
        if (!s || !s->doc().hasActive()) return false;
        s->removeLayer(step.values[0] == img::atn::kGroupAndContents);
        return true;
    }
    if (const auto all = img::atn::ops(step.values); step.command == img::kActionPhotoshopStep || !all.empty()) {
        if (step.dialog && step.command != img::kActionPhotoshopStep) return std::nullopt; // sa boîte s'ouvre
        return !all.empty() && std::ranges::all_of(all, [this](const img::atn::Op& op) { return playPhotoshopOp(op); });
    }
    const bool clip = step.values[0] == img::atn::kClippingOn, release = step.values[0] == img::atn::kClippingOff;
    const auto adjustment = img::storedSmartAdjustment(step.values);
    const auto size = img::atn::imageSize(step.values);
    const auto canvas = img::atn::canvasSize(step.values);
    if ((!clip && !release && !adjustment && !size && !canvas) || (step.dialog && !clip && !release)) return std::nullopt;
    updateActions();
    const QString id = QString::fromStdString(step.command);
    QAction* a = commands_.value(id);
    Session* s = idleSession();
    if (!s || !a || !a->isEnabled()) return false;
    if (clip || release) {
        // Déjà dans l'état demandé : rien à faire
        const img::Layer* l = s->doc().activeLayer();
        return l && (l->clipped == clip || s->toggleClipping());
    }
    if (size) {
        const auto to = img::atn::resolve(*size, s->doc().width(), s->doc().height(), s->doc().resolution);
        s->resizeImage(to.width, to.height, size->method.value_or(img::Resample::Bicubic), to.resolution, size->scaleStyles);
        return true;
    }
    if (canvas) {
        const img::Rect r = img::atn::resolve(*canvas, s->doc().width(), s->doc().height(), s->doc().resolution);
        const QColor fill = canvas->color == 'c'   ? QColor::fromRgbF(canvas->custom[0], canvas->custom[1], canvas->custom[2])
                            : canvas->color == 'f' ? tools_.foreground
                            : canvas->color == 'w' ? QColor(Qt::white)
                            : canvas->color == 'k' ? QColor(Qt::black)
                            : canvas->color == 'g' ? QColor(128, 128, 128)
                                                   : tools_.background;
        const QRect to(r.x, r.y, r.w, r.h);
        if (to != s->docRect()) s->resizeCanvas(to, toRgba8(fill));
        return true;
    }
    const AdjustmentLayerKind* k = adjustmentLayerKind(adjustment->kind);
    if (!k) return false;
    if (id.startsWith(QLatin1String("layer.newAdjustmentLayer."))) {
        const std::string& last = step.values.back();
        const QString name = last.starts_with("l:") ? QString::fromStdString(last.substr(2)) : nextLayerName(s->doc(), tr(k->name));
        const auto o = img::atn::layerOptions(step.values).value_or(img::atn::LayerOptions{});
        const int at = s->newContentLayer(
            [&](img::Layer& l) {
                l.adjustment = std::make_shared<const img::Adjustment>(*adjustment);
                l.clipped = o.clip && s->doc().layerCount() > 1;
                l.color = static_cast<uint8_t>(o.color);
            },
            name, tr(k->name), static_cast<img::BlendMode>(o.mode), o.opacity, true);
        if (at >= 0) editAdjustmentLayer(at);
        return at >= 0;
    }
    if (!s->canAdjust()) return false;
    s->adjust(*adjustment, tr(k->name)); // faux aussi quand le réglage ne change rien
    return true;
}

void MainWindow::imageSizeDialog()
{
    Session* s = idleSession();
    if (!s) return;
    if (const auto choice = askImageSize(this, s->doc(), prefs_, img::atn::imageSize(actionsPanel_->takeSettings()))) {
        actionsPanel_->recordSettings({img::atn::value(choice->asked)});
        s->resizeImage(choice->width, choice->height, choice->method, choice->resolution, choice->scaleStyles);
    }
}

void MainWindow::canvasSizeDialog()
{
    Session* s = idleSession();
    if (!s) return;
    const auto given = img::atn::canvasSize(actionsPanel_->takeSettings());
    auto choice = askCanvasSize(this, s->doc(), prefs_, given);
    if (!choice) return;
    actionsPanel_->recordSettings({img::atn::value(choice->asked)});
    if (choice->rect == s->docRect()) return;
    const QRect* r = &choice->rect;
    QColor fill;
    switch (choice->color) {
    case CanvasColor::Foreground: fill = tools_.foreground; break;
    case CanvasColor::Background: fill = tools_.background; break;
    case CanvasColor::White: fill = Qt::white; break;
    case CanvasColor::Black: fill = Qt::black; break;
    case CanvasColor::Gray: fill = QColor(128, 128, 128); break;
    case CanvasColor::Other:
        fill = ColorPickerDialog::getColor(given && given->color == 'c' ? QColor::fromRgbF(given->custom[0], given->custom[1], given->custom[2]) : tools_.background, this, tr("Couleur d'arrière-plan de la zone de travail"));
        if (!fill.isValid()) return;
        choice->asked.custom = {fill.red() / 255.0f, fill.green() / 255.0f, fill.blue() / 255.0f};
        actionsPanel_->recordSettings({img::atn::value(choice->asked)});
        break;
    }
    // Comme Photoshop : prévenir avant de couper une partie de l'image
    if (r->width() < s->doc().width() || r->height() < s->doc().height()) {
        const auto answer = QMessageBox::warning(this, tr("Imagine"),
                                                 tr("La nouvelle zone de travail est plus petite que l'actuelle : l'image sera en partie rognée."),
                                                 QMessageBox::Ok | QMessageBox::Cancel);
        if (answer != QMessageBox::Ok) return;
    }
    s->resizeCanvas(*r, toRgba8(fill));
}

void MainWindow::trimDialog()
{
    Session* s = idleSession();
    if (!s) return;
    const auto choice = askTrim(this);
    if (choice) s->trim(choice->basis, choice->sides);
}

void MainWindow::rotateDialog()
{
    Session* s = idleSession();
    if (!s) return;
    if (const auto angle = askRotation(this)) s->rotateImage(*angle, s->docColor(toRgba8(tools_.background)), tools_.imageInterpolation);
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

// Le calque actif est un objet dynamique masqué, et c'est lui que viserait une transformation
static bool hiddenSmartTarget(const Session* s)
{
    if (!s || s->alphaTarget() >= 0 || s->inQuickMask()) return false;
    const img::Layer* l = s->doc().activeLayer();
    return l && l->smart && !l->visible && s->doc().selectedLayers().size() < 2;
}

void MainWindow::startTransform(int mode)
{
    CanvasWidget* c = currentCanvas();
    if (!c || c->isStroking()) return;
    // Transformation libre du tracé : le tracé choisi seul, quel que soit le calque (PhotoCraft free_transform_path)
    if (!c->isTransforming() && c->pathTransformTarget()) {
        c->beginTransform(static_cast<CanvasWidget::TransformMode>(mode));
        return;
    }
    // Un groupe ou plusieurs calques : tous leurs calques se transforment ; un verrouillé l'empêche
    if (const std::vector<int> many = c->session()->transformMembers(); !c->isTransforming() && !many.empty()) {
        // La Déformation ne prend qu'un calque (PhotoCraft #18500, #25371) : la commande est grisée, le raccourci ne fait rien
        if (mode == int(CanvasWidget::TransformMode::Warp)) return;
        for (int k : many)
            if (const img::Layer& l = c->session()->doc().layer(k); l.allLocks() & (img::LockPosition | img::LockAll | img::LockPixels)) {
                QMessageBox::information(this, tr("Imagine"), tr("Impossible de transformer : le calque « %1 » est verrouillé.").arg(QString::fromStdString(l.name)));
                return;
            }
        if (!c->beginTransform(static_cast<CanvasWidget::TransformMode>(mode)))
            QMessageBox::information(this, tr("Imagine"), tr("Impossible de transformer : les calques sont vides."));
        return;
    }
    if (!c->isTransforming() && hiddenSmartTarget(c->session())) {
        statusBar()->showMessage(tr("Cette commande n'est pas disponible : le calque visé est masqué."), 5000);
        return;
    }
    // Un calque de forme se transforme par son tracé
    const img::Layer* active = c->session()->doc().activeLayer();
    const bool freeMask = c->session()->maskTransformTarget() && !c->session()->maskTransformLocked(); // délié, il ignore les verrous du calque
    if (!c->isTransforming() && !(active && (active->shape || active->smart)) && !canPaint(c->session())) return;
    // Le verrou de position de l'utilisateur ; l'arrière-plan, lui, devient un calque à la validation
    if (const img::Layer* l = c->session()->doc().activeLayer(); !c->isTransforming() && l && !freeMask && (l->allLocks() & (img::LockPosition | img::LockAll))) {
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

bool MainWindow::settleTransforms(CanvasWidget* except)
{
    for (int i = 0; i < tabs_->count(); ++i)
        if (auto* c = canvasAt(i); c && c != except) {
            c->commitTransform();
            if (c->isTransforming()) {
                tabs_->setCurrentIndex(i);
                return false;
            }
            if (!except || c->session() != except->session()) c->commitText(); // sinon la saisie passe dans la vue active (takeTextEdit)
            c->cancelContentMoveBox(); // la boîte de Transformer en cas de dépôt abandonne le déplacement (PhotoCraft)
        }
    return true;
}

namespace {

// Tant qu'une transformation est ouverte, un clic dans les champs de Propriétés › Transformation, qui se lisent sans se
// modifier, garde Entrée au panneau ; Échap annule toujours. Un clic ailleurs, un autre widget ou une autre fenêtre qui
// prend le clavier, ou le panneau masqué rendent Entrée à la boîte (PhotoCraft #18645)
class EnterHold final : public QObject {
public:
    EnterHold(CanvasWidget* canvas, PropertiesPanel* panel, QObject* parent) : QObject(parent), canvas_(canvas), panel_(panel) { qApp->installEventFilter(this); }
    CanvasWidget* canvas() const { return canvas_; }

protected:
    bool eventFilter(QObject* o, QEvent* e) override
    {
        if (!canvas_ || !panel_) return false;
        switch (e->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick: {
            if (!o->isWidgetType()) return false;
            const auto* press = static_cast<QMouseEvent*>(e);
            if (!panel_->overTransformFields(static_cast<QWidget*>(o), press->globalPosition().toPoint())) {
                canvas_->holdEnter = false;
            } else if (press->button() == Qt::LeftButton) {
                canvas_->holdEnter = true;
                // Les champs sont grisés : le clavier reste au document, pour Échap
                QTimer::singleShot(0, canvas_, [c = canvas_] {
                    if (!c || !c->holdEnter) return;
                    c->activateWindow();
                    c->setFocus();
                });
            }
            return false;
        }
        case QEvent::ShortcutOverride:
        case QEvent::KeyPress: {
            // Ctrl + A, les chiffres et Tab restent aussi au panneau : derrière la boîte, ils sélectionneraient tout, changeraient
            // l'opacité ou cacheraient les panneaux (PhotoCraft #25387)
            if (o != canvas_ || !canvas_->holdEnter || !canvas_->isTransforming()) return false;
            const auto* key = static_cast<QKeyEvent*>(e);
            const auto mods = key->modifiers() & ~Qt::KeypadModifier;
            const bool digit = key->key() >= Qt::Key_0 && key->key() <= Qt::Key_9;
            const bool held = (digit && !(mods & ~Qt::ShiftModifier)) || (key->key() == Qt::Key_Tab && mods == Qt::NoModifier) ||
                              (key->key() == Qt::Key_A && mods == Qt::ControlModifier);
            if (!held) return false;
            e->accept();
            return true;
        }
        case QEvent::FocusIn:
            if (o->isWidgetType() && o != canvas_ && !panel_->holdsTransformFields(static_cast<QWidget*>(o))) canvas_->holdEnter = false;
            return false;
        case QEvent::Hide:
            if (o == panel_) canvas_->holdEnter = false;
            return false;
        default: return false;
        }
    }

private:
    QPointer<CanvasWidget> canvas_;
    QPointer<PropertiesPanel> panel_;
};

} // namespace

// Pendant la transformation, la barre d'options montre ses valeurs ; les panneaux Calques et Historique sont
// bloqués, comme dans Photoshop.
void MainWindow::transformStateChanged()
{
    CanvasWidget* c = currentCanvas();
    // La boîte de Transformer en cas de dépôt bloque aussi Calques et Historique : le document attend la validation
    const bool on = c && (c->isTransforming() || c->contentMoveBoxUp());
    if (auto* hold = static_cast<EnterHold*>(enterHold_); hold && (!on || hold->canvas() != c)) {
        delete hold;
        enterHold_ = nullptr;
    }
    if (on && !enterHold_ && propertiesPanel_) enterHold_ = new EnterHold(c, propertiesPanel_, this);
    layersPanel_->setEnabled(!on);
    historyPanel_->setEnabled(!on);
    optionsBar_->refresh();
    optionsBar_->setContentMoveBox(c && c->contentMoveBoxUp());
    updateActions();
    if (propertiesPanel_) updatePropertiesTransform();
}

// Image › Recadrer : le document prend le rectangle englobant de la sélection, qui disparaît (PhotoCraft).
void MainWindow::cropToSelection()
{
    Session* s = idleSession();
    if (!s || !s->doc().hasSelection()) return;
    const img::Rect b = s->doc().selection().bounds();
    Session::CropOptions o;
    o.fitArtboard = false;
    o.fill = s->docColor(toRgba8(tools_.background));
    s->cropFrame({double(b.x), double(b.y), double(b.right()), double(b.bottom())}, o);
}

void MainWindow::editInfoOptions()
{
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("infoOptions"));
    dialog.setWindowTitle(tr("Options du panneau Informations"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* readings = new QFormLayout;
    std::array<QComboBox*, 2> modes;
    for (int k = 0; k < 2; ++k) {
        auto* combo = modes[k] = new QComboBox;
        combo->setObjectName(QStringLiteral("infoReadout%1").arg(k + 1));
        for (int i = 0; i < InfoPanel::ReadoutCount; ++i) combo->addItem(InfoPanel::readoutName(i));
        combo->setCurrentIndex(infoPanel_->readoutMode(k));
        readings->addRow(k ? tr("Seconde lecture de couleur") : tr("Première lecture de couleur"), combo);
    }
    auto* depth = new QComboBox;
    depth->setObjectName(QStringLiteral("infoDepth"));
    for (int i = 0; i < InfoPanel::DepthCount; ++i) depth->addItem(InfoPanel::depthName(i));
    depth->setCurrentIndex(infoPanel_->depth());
    readings->addRow(tr("Échelle des valeurs"), depth);
    auto* unit = new QComboBox;
    unit->setObjectName(QStringLiteral("infoUnit"));
    unit->addItems(Preferences::unitNames());
    unit->setCurrentIndex(prefs_.rulerUnit);
    readings->addRow(tr("Unités des règles"), unit);
    layout->addLayout(readings);

    // Même liste que la barre d'état, mais plusieurs lignes peuvent être visibles ensemble.
    auto* group = new QGroupBox(tr("Informations d’état"));
    auto* rows = new QGridLayout(group);
    const auto actions = infoButton_->menu()->actions();
    const int height = (static_cast<int>(actions.size()) + 1) / 2;
    std::vector<std::pair<StatusInfo, QCheckBox*>> boxes;
    for (QAction* action : actions) {
        const auto info = static_cast<StatusInfo>(action->data().toInt());
        auto* box = new QCheckBox(action->text());
        box->setObjectName(QStringLiteral("infoRow%1").arg(static_cast<int>(info)));
        box->setEnabled(action->isEnabled());
        box->setChecked(box->isEnabled() && infoRow(info));
        const int i = static_cast<int>(boxes.size());
        rows->addWidget(box, i % height, i / height);
        boxes.emplace_back(info, box);
    }
    layout->addWidget(group);
    auto* hints = new QCheckBox(tr("Afficher les astuces sur les outils"));
    hints->setObjectName(QStringLiteral("infoToolHints"));
    hints->setChecked(infoHints_);
    layout->addWidget(hints);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;

    for (int k = 0; k < 2; ++k) infoPanel_->setReadoutMode(k, modes[k]->currentIndex());
    infoPanel_->setDepth(depth->currentIndex());
    infoHints_ = hints->isChecked();
    infoRows_ = 0;
    for (const auto& [info, box] : boxes)
        if (box->isChecked()) infoRows_ |= 1 << static_cast<int>(info);
    QSettings settings;
    settings.setValue(QStringLiteral("info/toolHints"), infoHints_);
    settings.setValue(QStringLiteral("info/statusRows"), infoRows_);
    if (prefs_.rulerUnit != unit->currentIndex()) setRulerUnit(unit->currentIndex());
    else updateInfo();
}

void MainWindow::updateInfoStatus()
{
    QStringList lines;
    if (currentCanvas() && infoButton_) {
        for (const auto* action : infoButton_->menu()->actions()) {
            const auto info = static_cast<StatusInfo>(action->data().toInt());
            if (info == StatusInfo::DocumentSizes || info == StatusInfo::DocumentProfile || !infoRow(info) || !action->isEnabled()) continue;
            lines << statusInfoText(info);
        }
    }
    infoPanel_->setStatusRows(infoRow(StatusInfo::DocumentSizes), infoRow(StatusInfo::DocumentProfile), lines);
}

void MainWindow::updateInfoHint()
{
    const auto* c = currentCanvas();
    infoPanel_->setToolHint(infoHints_ && c ? c->infoHint() : QString());
}

void MainWindow::updateInfoPointer(std::optional<QPointF> docPos)
{
    Session* s = currentSession();
    InfoPanel::Sample sample;
    if (s && docPos) {
        const QPoint px(static_cast<int>(std::floor(docPos->x())), static_cast<int>(std::floor(docPos->y())));
        sample.position = *docPos;
        sample.color = s->sampleValues(px, tools_.eyedropperSize);
        sample.entry = img::entryAt(s->doc(), px.x(), px.y());
    }
    infoPanel_->setPointer(sample);
    updateInfoMeasure();
}

void MainWindow::updateInfoMeasure()
{
    // Outil Règle avec une règle tracée : angle et distances (PhotoCraft ruler_rows, analysis ruler_info)
    Session* s = currentSession();
    std::optional<InfoPanel::Measure> m;
    if (s && tools_.tool == Tool::Ruler && s->doc().ruler) {
        const img::Document::RulerLine& r = *s->doc().ruler;
        const double dx = r.x2 - r.x1, dy = r.y2 - r.y1;
        InfoPanel::Measure out;
        out.lengths = {std::hypot(dx, dy)};
        if (!r.protractor) {
            out.angle = std::atan2(-dy, dx) * 180 / M_PI; // sens trigonométrique, y vers le haut, de −180 à 180
            out.point = QPointF(r.x1, r.y1);
            out.size = QSizeF(dx, dy);
        } else {
            const double ex = r.px - r.x1, ey = r.py - r.y1;
            double a = std::abs((std::atan2(-dy, dx) - std::atan2(-ey, ex)) * 180 / M_PI);
            if (a > 180) a = 360 - a;
            out.angle = a;
            out.lengths.push_back(std::hypot(ex, ey));
            out.point = QPointF(r.px, r.py);
        }
        m = out;
    }
    const bool had = infoMeasured_;
    infoMeasured_ = m.has_value();
    infoPanel_->setMeasure(m);
    if (had && !infoMeasured_) updateInfo(); // la position et la taille reviennent au pointeur et à la sélection
}

// Pendant un glissement, seules L et H changent. Inutile de recalculer la taille du document
// et les échantillons de couleur. Le cadre se mesure sur ses deux côtés avant rotation (#3145).
void MainWindow::updateInfoSize()
{
    const Session* s = currentSession();
    const CanvasWidget* c = currentCanvas();
    std::optional<QSizeF> size;
    if (tools_.tool == Tool::Crop && c && c->session() == s) {
        size = c->cropRect().size();
    } else if (s && s->doc().hasSelection()) {
        const img::Rect b = s->doc().selection().bounds();
        size = QSizeF(b.w, b.h);
    }
    infoPanel_->setAreaSize(size);
}

void MainWindow::updateInfo()
{
    Session* s = currentSession();
    updateInfoHint();
    // Panneau Couleur et sélecteur : les encres du document, et le curseur N pour une couche alpha
    const std::shared_ptr<const img::CmykSpace> space = s && s->doc().color.format.mode == img::ColorMode::Cmyk ? s->doc().color.cmyk : nullptr;
    ColorPickerDialog::setCmyk(space);
    ColorPickerDialog::setLight(s && img::linearLight(s->doc().color.format));
    colorPanel_->setDocument(space, s && s->alphaTarget() >= 0 && !s->spotTarget());
    if (!s) {
        infoPanel_->setPointer({});
        infoPanel_->setAreaSize({});
        infoPanel_->setDocumentSizes({});
        infoPanel_->setSamplers({});
        histogramPanel_->setSamplers({});
        infoPanel_->setDocumentColor(nullptr);
        updateInfoStatus();
        return;
    }
    infoPanel_->setUnit(prefs_.rulerUnit, QSizeF(s->doc().width(), s->doc().height()), s->doc().resolution);
    updateInfoSize();
    infoPanel_->setDocumentSizes(s->documentSizes());
    infoPanel_->setDocumentColor(&s->doc().color);
    updateInfoStatus();
    std::vector<std::optional<img::Readout>> colors;
    if (!tools_.hideColorSamplers)
        for (const QPoint& p : s->samplers()) colors.push_back(s->sampleValues(p, tools_.eyedropperSize));
    infoPanel_->setSamplers(colors, tools_.hideColorSamplers ? std::vector<int>{} : s->samplerModes());
    histogramPanel_->setSamplers(colors);
    if (infoMeasured_ || (tools_.tool == Tool::Ruler && s->doc().ruler)) updateInfoMeasure();
}

// Calque › Style de calque : la commande de chaque effet
static constexpr std::pair<const char*, img::FxKind> kStyleCommands[] = {
    {"layer.layerStyle.bevelEmboss", img::FxKind::BevelEmboss},         {"layer.layerStyle.stroke", img::FxKind::Stroke},
    {"layer.layerStyle.innerShadow", img::FxKind::InnerShadow},         {"layer.layerStyle.innerGlow", img::FxKind::InnerGlow},
    {"layer.layerStyle.satin", img::FxKind::Satin},                     {"layer.layerStyle.colorOverlay", img::FxKind::ColorOverlay},
    {"layer.layerStyle.gradientOverlay", img::FxKind::GradientOverlay}, {"layer.layerStyle.patternOverlay", img::FxKind::PatternOverlay},
    {"layer.layerStyle.outerGlow", img::FxKind::OuterGlow},             {"layer.layerStyle.dropShadow", img::FxKind::DropShadow}};

// Boîte de transformation ouverte : tout le menu Calque est grisé, ses commandes porteraient sur les calques d'avant la boîte
// (PhotoCraft #27896)
void MainWindow::greyLayerMenu()
{
    const CanvasWidget* c = currentCanvas();
    if (!c || !c->isTransforming() || c->isPuppetWarping() || c->isPerspectiveWarping()) return;
    for (const MenuEntry& e : kMenus) {
        const std::string_view path(e.hidden() ? e.pathEn + 1 : e.pathEn);
        if (path != "Layer" && !path.starts_with("Layer/")) continue;
        if (QAction* a = commands_.value(QLatin1String(e.id))) a->setEnabled(false);
    }
}

void MainWindow::updateActions()
{
    const auto last = qScopeGuard([this] { greyLayerMenu(); });
    rulerChanged();
    updateInfo();
    applyPasteboards(); // un plan de travail créé ou supprimé
    if (CanvasWidget* c = currentCanvas()) optionsBar_->setViewAngle(c->viewAngle());
    Session* s = currentSession();
    optionsBar_->setHasSelection(s && s->doc().hasSelection());
    optionsBar_->setDocumentTarget(s);
    optionsBar_->setPaintTarget(!s || s->targetHasTransparency(), !s || !s->editingMask(),
                                s ? img::greyedLayerModes(s->doc().color.format) : std::vector<img::BlendMode>(),
                                s && s->doc().color.format.mode == img::ColorMode::Indexed);
    if (CanvasWidget* c = currentCanvas()) optionsBar_->setGradientTarget(c->liveGradientForced(), c->gradientMaskControls());
    else optionsBar_->setGradientTarget(false, false);
    optionsBar_->setEraseHistoryAvailable(!s || s->historyHasActiveLayer());
    for (QAction* a : std::as_const(documentActions_)) a->setEnabled(s != nullptr);
    updateChannelShortcuts(s);
    commands_[QStringLiteral("channel.target.layerMask")]->setEnabled(s && s->hasMask());
    for (int slot = 2; slot <= 11; ++slot) {
        const bool present = s && img::channelAtSlot(s->doc(), slot).has_value();
        commands_[channelCommand(slot, false)]->setEnabled(present);
        commands_[channelCommand(slot, true)]->setEnabled(present);
    }
    updateShowAllNone();
    commands_[QStringLiteral("edit.undo")]->setEnabled(s && s->history().canUndo());
    if (CanvasWidget* c = currentCanvas(); c && c->removeWaiting() > 0) commands_[QStringLiteral("edit.undo")]->setEnabled(true);
    commands_[QStringLiteral("edit.redo")]->setEnabled(s && s->history().canRedo());
    if (CanvasWidget* c = currentCanvas(); c && c->isEditingText()) { // ... ou sur les pas de la saisie
        commands_[QStringLiteral("edit.undo")]->setEnabled(true);
        commands_[QStringLiteral("edit.redo")]->setEnabled(c->canRedoText());
    }
    if (CanvasWidget* c = currentCanvas(); c && (c->canStepCrop(-1) || c->canStepCrop(1))) { // ... ou sur le cadre de recadrage
        commands_[QStringLiteral("edit.undo")]->setEnabled(c->canStepCrop(-1) || s->history().canUndo());
        commands_[QStringLiteral("edit.redo")]->setEnabled(c->canStepCrop(1) || s->history().canRedo());
    }
    const auto* canvas = currentCanvas();
    const bool selectionFrame = canvas && canvas->session() == s && s->doc().hasSelection() && !canvas->cropPending();
    optionsBar_->setCropState(s && s->doc().hasBackground(), s ? s->contentAwareCropRefusal() : QString(), selectionFrame);
    // Déformation de la marionnette : Annuler et Rétablir portent sur les épingles
    if (CanvasWidget* c = currentCanvas(); c && (c->canStepWarp(-1) || c->canStepWarp(1))) {
        commands_[QStringLiteral("edit.undo")]->setEnabled(true);
        commands_[QStringLiteral("edit.redo")]->setEnabled(c->canStepWarp(1));
    }
    if (CanvasWidget* c = currentCanvas(); c && c->isPuppetWarping() && tools_.transform.puppet) {
        commands_[QStringLiteral("edit.undo")]->setEnabled(!tools_.transform.puppet->undo.empty());
        commands_[QStringLiteral("edit.redo")]->setEnabled(!tools_.transform.puppet->redo.empty());
    }
    if (CanvasWidget* c = currentCanvas(); c && c->isPerspectiveWarping() && tools_.transform.perspective) {
        commands_[QStringLiteral("edit.undo")]->setEnabled(!tools_.transform.perspective->undo.empty());
        commands_[QStringLiteral("edit.redo")]->setEnabled(!tools_.transform.perspective->redo.empty());
    }
    auto* toggle = commands_[QStringLiteral("edit.toggleLastState")];
    if (legacyUndo_) {
        using Toggle = img::History::LegacyToggle;
        const auto action = s ? s->history().legacyToggle() : Toggle::Nothing;
        const bool undo = commands_[QStringLiteral("edit.undo")]->isEnabled();
        commands_[QStringLiteral("history.stepBackward")]->setEnabled(undo);
        commands_[QStringLiteral("history.stepForward")]->setEnabled(commands_[QStringLiteral("edit.redo")]->isEnabled());
        toggle->setEnabled(undo || action != Toggle::Nothing);
        QString label;
        switch (action) {
        case Toggle::Nothing: label = labels_.value(QStringLiteral("edit.undo")); break;
        case Toggle::UndoClear: label = tr("Annuler l’effacement de l’historique"); break;
        case Toggle::Revert: label = tr("Annuler le changement d’état"); break;
        case Toggle::Resume: label = tr("Rétablir le changement d’état"); break;
        case Toggle::Hold: label = tr("Annuler %1").arg(QString::fromStdString(s->history().label(s->history().index()))); break;
        case Toggle::Restore: label = tr("Rétablir %1").arg(QString::fromStdString(s->history().heldLabel())); break;
        case Toggle::Redo: label = tr("Rétablir %1").arg(QString::fromStdString(s->history().label(s->history().index() + 1))); break;
        }
        toggle->setText(label.replace(u'&', QStringLiteral("&&")));
    } else toggle->setEnabled(s && (s->history().canUndo() || s->canToggleBack()));
    commands_[QStringLiteral("file.revert")]->setEnabled(s && !s->path().isEmpty() && s->isModified());
    updateSaveAll();
    commands_[QStringLiteral("file.closeOthers")]->setEnabled(tabs_->count() > 1);
    commands_[QStringLiteral("type.pasteLoremIpsum")]->setEnabled(currentCanvas() && currentCanvas()->isEditingText());
    commands_[QStringLiteral("select.isolateLayers")]->setCheckable(true);
    commands_[QStringLiteral("select.isolateLayers")]->setChecked(s && layersPanel_->isolating());
    // Une disposition à N vignettes demande N documents ; la disposition en cours est cochée
    for (const auto& [id, layout] : arrangeLayouts()) {
        QAction* a = commands_[QLatin1String(id)];
        const int frames = DocumentArea::frames(layout);
        if (frames > 0) {
            a->setCheckable(true);
            a->setChecked(area_->layout() == layout && area_->frameCount() > 0 && !area_->customized());
            a->setEnabled(tabs_->count() >= frames);
        }
    }
    // Cascade demande une fenêtre flottante, Fenêtre flottante une vue ancrée ; les autres, un document (PhotoCraft #16890)
    commands_[QStringLiteral("window.arrange.cascade")]->setEnabled(area_->floatingCount() > 0);
    commands_[QStringLiteral("window.arrange.floatInWindow")]->setEnabled(tabs_->count() > area_->floatingCount());
    const bool selected = s && s->doc().hasSelection();
    commands_[QStringLiteral("image.analysis.recordMeasurements")]->setEnabled(canRecordMeasurements());
    // Comme dans Photoshop : couper, copier et effacer demandent une sélection
    for (const char* id : {"edit.cut", "edit.copy", "edit.copyMerged", "edit.clear"}) commands_[QLatin1String(id)]->setEnabled(selected);
    if (!chosenComponents(currentCanvas(), tools_.tool).empty()) commands_[QStringLiteral("edit.copy")]->setEnabled(true);
    if (s && tools_.tool == Tool::Note && s->selectedNote() >= 0) commands_[QStringLiteral("edit.clear")]->setEnabled(true);
    const bool clip = s && clipboardHasImage(QApplication::clipboard()->mimeData());
    const bool parts = s && QApplication::clipboard()->mimeData() && QApplication::clipboard()->mimeData()->hasFormat(QLatin1String(kPathMime));
    commands_[QStringLiteral("view.show.guides")]->setChecked(canvasGuides_ || (artboardGuides_ && !canvasGuidesOnly())); // selon ce qui se voit
    // Pendant la saisie d'un texte, Coller suit le texte du presse-papiers, même copié après des pixels ; les autres
    // collages attendent la fin de la saisie (PhotoCraft #18253, #18977)
    const bool typing = currentCanvas() && currentCanvas()->isEditingText();
    const bool typed = typing && !QApplication::clipboard()->text().isEmpty();
    commands_[QStringLiteral("edit.paste")]->setEnabled(typing ? typed : clip || parts);
    commands_[QStringLiteral("edit.pasteSpecial.pasteInPlace")]->setEnabled(!typing && (clip || parts));
    // Coller sans mise en forme : pendant la saisie d'un texte, avec du texte dans le presse-papiers (PhotoCraft)
    commands_[QStringLiteral("edit.pasteSpecial.pasteWithoutFormatting")]->setEnabled(typed);
    // Coller dedans et dehors demandent une sélection
    commands_[QStringLiteral("edit.pasteSpecial.pasteInto")]->setEnabled(!typing && clip && s && s->doc().hasSelection());
    commands_[QStringLiteral("edit.pasteSpecial.pasteOutside")]->setEnabled(!typing && clip && s && s->doc().hasSelection());
    commands_[QStringLiteral("image.crop")]->setEnabled(selected);
    commands_[QStringLiteral("image.trim")]->setEnabled(s && s->doc().color.format.mode != img::ColorMode::Bitmap); // PhotoCraft #26693
    // Alignement : un calque avec un contenu ; répartition : trois calques
    {
        const bool align = s && s->canAlign(), distribute = s && s->canDistribute();
        for (const char* k : {"topEdges", "verticalCenters", "bottomEdges", "leftEdges", "horizontalCenters", "rightEdges"}) {
            commands_[QStringLiteral("layer.align.") + QLatin1String(k)]->setEnabled(align);
            commands_[QStringLiteral("layer.distribute.") + QLatin1String(k)]->setEnabled(distribute);
        }
        commands_[QStringLiteral("layer.distribute.horizontally")]->setEnabled(distribute);
        commands_[QStringLiteral("layer.distribute.vertically")]->setEnabled(distribute);
        const bool autoAlign = s && img::alignableLayers(s->doc()).size() >= 2;
        commands_[QStringLiteral("edit.autoAlignLayers")]->setEnabled(autoAlign);
        commands_[QStringLiteral("edit.autoBlendLayers")]->setEnabled(s && img::canAutoBlend(s->doc()));
        optionsBar_->setAlignState(align, distribute, autoAlign);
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
        // Les effets que le calque a (même éteints) sont cochés dans le menu et sous le bouton fx (PhotoCraft)
        for (const auto& [id, kind] : kStyleCommands) {
            QAction* a = commands_[QLatin1String(id)];
            a->setCheckable(true);
            a->setChecked(styled && std::any_of(l->style->items.begin(), l->style->items.end(), [k = kind](const img::Effect& e) { return e.kind == k; }));
        }
        commands_[QStringLiteral("layer.layerStyle.copyLayerStyle")]->setEnabled(styleable);
        commands_[QStringLiteral("layer.blendIntoScene")]->setEnabled(blendIntoSceneAllowed());
        commands_[QStringLiteral("layer.layerStyle.pasteLayerStyle")]->setEnabled(styleable && styleClipboard_.has_value());
        commands_[QStringLiteral("layer.layerStyle.clear")]->setEnabled(styled);
        commands_[QStringLiteral("layer.layerStyle.scaleEffects")]->setEnabled(styled);
        commands_[QStringLiteral("layer.rasterize.layerStyle")]->setEnabled(styled && l->hasPixels() && !l->text);
        commands_[QStringLiteral("layer.layerStyle.createLayer")]->setEnabled(styled && l->style->enabled && !l->group);
        commands_[QStringLiteral("layer.layerStyle.globalLight")]->setEnabled(!currentCanvas() || (s && (s->doc().layerCount() > 1 || !s->doc().hasBackground())));
        stylesPanel_->setStyleable(styleable);
        commands_[QStringLiteral("select.saveSelection")]->setEnabled(s && s->doc().hasSelection());
        commands_[QStringLiteral("layer.copyCSS")]->setEnabled(s && img::canCopyCss(s->doc()));
        commands_[QStringLiteral("layer.copySvg")]->setEnabled(s && img::canCopyCss(s->doc()));
        {
            // Rechercher et remplacer du texte : grisé quand tout le texte du document est verrouillé (PhotoCraft)
            bool anyText = false, editable = false;
            for (int i = 0; s && i < s->doc().layerCount(); ++i)
                if (const img::Layer& l = s->doc().layer(i); l.text) {
                    anyText = true;
                    editable = editable || !(l.allLocks() & img::LockAll);
                }
            commands_[QStringLiteral("edit.checkSpelling")]->setEnabled(s); // tout document, même sans calque de texte (PhotoCraft)
            commands_[QStringLiteral("edit.findAndReplaceText")]->setEnabled(s && (!anyText || editable));
        }
        // Seul un arrière-plan sans sélection enregistrée attend une couche alpha ou le mode Masque (#13293).
        const bool backgroundOnly = s && s->doc().layerCount() == 1 && s->doc().layer(0).background;
        const auto* activeSource = s ? s->doc().activeLayer() : nullptr;
        const bool layerSource = activeSource && ((!activeSource->background && activeSource->hasPixels()) || activeSource->mask);
        const bool sources = s && (!s->doc().channels.empty() || (!backgroundOnly && (layerSource || img::hasComposite(s->doc()))));
        commands_[QStringLiteral("select.loadSelection")]->setEnabled(sources);
        commands_[QStringLiteral("layer.linkLayers")]->setEnabled(s && s->canLinkLayers());
        commands_[QStringLiteral("layer.linkLayers")]->setText(s && s->selectedLayersLinked() ? tr("Délier les calques") : tr("Lier les calques"));
        commands_[QStringLiteral("layer.selectLinkedLayers")]->setEnabled(s && s->doc().activeLayer() && s->doc().activeLayer()->link);
        commands_[QStringLiteral("layer.hideLayers")]->setText(s && s->selectedLayersHidden() ? tr("Afficher les calques") : tr("Masquer les calques"));
        commands_[QStringLiteral("edit.stroke")]->setEnabled(s && s->canStroke());
        // Grisés quand un masque de fusion est la cible (PhotoCraft #18232)
        for (const char* id : {"edit.defineBrushPreset", "edit.definePattern"}) commands_[QLatin1String(id)]->setEnabled(s && !s->editingMask());
    // Définir un motif : sans sélection ou avec un seul rectangle net (PhotoCraft)
    if (s && s->doc().hasSelection() && !s->doc().selection().sharpRect()) commands_[QStringLiteral("edit.definePattern")]->setEnabled(false);
        commands_[QStringLiteral("select.transformSelection")]->setEnabled(s && s->doc().hasSelection() && !s->isTransforming());
        for (const char* id : {"filter.render.flame", "filter.render.pictureFrame", "filter.render.tree"})
            commands_[QLatin1String(id)]->setEnabled(s && !s->isTransforming());
        for (const char* id : {"layer.combineShapes.unite", "layer.combineShapes.subtractFrontShape", "layer.combineShapes.intersectShapeAreas",
                               "layer.combineShapes.excludeOverlappingShapes"})
            commands_[QLatin1String(id)]->setEnabled(s && !s->isTransforming() && s->canCombineShapes());
        commands_[QStringLiteral("shape.roundCorners")]->setEnabled(canRoundCorners(s));
        {
            bool histories = false;
            for (int i = 0; i < tabs_->count(); ++i)
                if (auto* c = canvasAt(i); c && c->session()->history().hasStoredStates()) histories = true;
            commands_[QStringLiteral("edit.purge.undo")]->setEnabled(s && s->history().canUndo());
            commands_[QStringLiteral("edit.purge.clipboard")]->setEnabled(canPurgeClipboard());
            commands_[QStringLiteral("edit.purge.histories")]->setEnabled(histories);
            commands_[QStringLiteral("edit.purge.all")]->setEnabled(histories || canPurgeClipboard());
        }
        commands_[QStringLiteral("layer.delete.hiddenLayers")]->setEnabled(s && s->hasHiddenLayers());
        commands_[QStringLiteral("image.applyImage")]->setEnabled(s && s->doc().activeLayer() && (s->grayTarget() || s->doc().activeLayer()->hasPixels()));
        {
            int blocks = 0;
            if (s)
                for (int i : s->doc().selectedBlocks()) blocks += !s->doc().layer(i).background;
            commands_[QStringLiteral("layer.arrange.reverse")]->setEnabled(blocks >= 2);
        }
        for (const char* id : {"layer.matting.removeBlackMatte", "layer.matting.removeWhiteMatte", "layer.matting.defringe",
                               "layer.matting.colorDecontaminate"})
            commands_[QLatin1String(id)]->setEnabled(s && s->canMatte());
        commands_[QStringLiteral("image.trap")]->setEnabled(s && s->canTrap());
        commands_[QStringLiteral("layer.renameLayer")]->setEnabled(s && s->doc().activeLayer());
        // Atténuer : le nom de la dernière opération, comme dans Photoshop (« Atténuer Flou gaussien… »)
        const std::optional<QString> fade = s ? s->fadeable() : std::nullopt;
        commands_[QStringLiteral("edit.fade")]->setEnabled(fade.has_value());
        commands_[QStringLiteral("file.export.quickExportAsPng")]->setText(
            tr("Exportation rapide au format %1").arg(prefs_.quickFormat == 0 && prefs_.quickSmaller ? QStringLiteral("PNG-8")
                                                     : prefs_.quickFormat == 4 ? QStringLiteral("WebP")
                                                     : prefs_.quickFormat == 5 ? QStringLiteral("OpenEXR") : prefs_.quickSuffix().toUpper()) +
            (prefs_.quickAskLocation ? QStringLiteral("…") : QString())); // des points quand une boîte s'ouvre
        commands_[QStringLiteral("edit.fade")]->setText(fade ? tr("Atténuer %1…").arg(*fade) : tr("Atténuer…"));
        // Mode Masque : la commande est cochée, le bouton de la barre d'outils aussi
        QAction* quick = commands_[QStringLiteral("select.editInQuickMaskMode")];
        quick->setCheckable(true);
        quick->setChecked(s && s->inQuickMask());
        toolBox_->quickMaskButton()->setChecked(s && s->inQuickMask());
        toolBox_->colorWell()->update(); // ses gris suivent le mode et la couche visée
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
    // Générer › Fichiers d'image : avec Préférences › Modules externes › Activer le générateur (PhotoCraft)
    commands_[QStringLiteral("file.generate.imageAssets")]->setEnabled(s && prefs_.generatorEnabled);
    commands_[QStringLiteral("file.generate.imageAssets")]->setChecked(s && s->imageAssets());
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
        commands_[QLatin1String(id)]->setEnabled(s && (s->canAdjust() || (s->smartFilterTarget() && smartFilterAllowed(QLatin1String(id)))));
    for (const char* id : {"image.adjustments.hueSaturation", "image.adjustments.colorLookup", "image.adjustments.channelMixer", "image.adjustments.brightnessContrast"})
        commands_[QLatin1String(id)]->setEnabled(s && (s->canAdjustHidden(QLatin1String(id) == QLatin1String("image.adjustments.brightnessContrast")) ||
                                                       (s->smartFilterTarget() && smartFilterAllowed(QLatin1String(id)))));
    {
        // Refus de PhotoCraft selon le mode (une couche alpha se règle dans tous)
        using enum img::ColorMode;
        const img::PixelFormat f = s ? s->doc().color.format : img::PixelFormat{};
        const auto refuse = [&](const char* id, std::initializer_list<img::ColorMode> modes) {
            if (std::find(modes.begin(), modes.end(), f.mode) != modes.end()) commands_[QLatin1String(id)]->setEnabled(false);
        };
        if (s && s->alphaTarget() < 0) {
            if (f.sample != img::SampleType::F32) refuse("image.adjustments.hueSaturation", {Grayscale});
            refuse("image.adjustments.hueSaturation", {Multichannel});
            if (!s->grayTarget()) {
                refuse("image.adjustments.blackWhite", {Grayscale, Cmyk, Lab, Indexed});
                if (f.mode == Rgb && s->doc().hasActive() && !s->doc().shown(s->doc().active()))
                    commands_[QStringLiteral("image.adjustments.blackWhite")]->setEnabled(false);
            }
        }
        refuse("image.adjustments.channelMixer", {Grayscale, Lab, Indexed, Multichannel});
        refuse("image.adjustments.colorLookup", {Grayscale, Indexed, Multichannel, Cmyk, Lab});
        commands_[QStringLiteral("image.adjustments.hdrToning")]->setEnabled(s && !s->doc().hasSelection());
        refuse("image.adjustments.hdrToning", {Cmyk, Lab, Indexed});
        refuse("image.adjustments.exposure", {Cmyk, Lab, Indexed, Multichannel}); // PhotoCraft #14630
        // Tons foncés/Tons clairs : ni en RVB 32 bits, ni sur un calque de pixels masqué, ni avec plusieurs calques
        // choisis (PhotoCraft #26564) ; un masque ou une couche alpha suit la règle commune
        if (s && !s->grayTarget()) {
            const img::Layer* l = s->doc().activeLayer();
            refuse("image.adjustments.shadowsHighlights", {Indexed, Multichannel});
            if ((f.mode == Rgb && f.sample == img::SampleType::F32) || s->doc().selectedLayers().size() > 1 || (l && !l->smart && !l->visible))
                commands_[QStringLiteral("image.adjustments.shadowsHighlights")]->setEnabled(false);
        }
        for (const auto& [suffix, kind] : {std::pair{"brightnessContrast", img::Adjustment::Kind::BrightnessContrast}, {"levels", img::Adjustment::Kind::Levels},
                                          {"curves", img::Adjustment::Kind::Curves}, {"exposure", img::Adjustment::Kind::Exposure},
                                          {"vibrance", img::Adjustment::Kind::Vibrance}, {"colorBalance", img::Adjustment::Kind::ColorBalance},
                                          {"photoFilter", img::Adjustment::Kind::PhotoFilter}, {"channelMixer", img::Adjustment::Kind::ChannelMixer},
                                          {"invert", img::Adjustment::Kind::Invert}, {"threshold", img::Adjustment::Kind::Threshold}, {"clarityDehaze", img::Adjustment::Kind::ClarityDehaze},
                                          {"grain", img::Adjustment::Kind::Grain}})
            commands_[QStringLiteral("layer.newAdjustmentLayer.") + QLatin1String(suffix)]->setEnabled(s && adjustmentLayerRefusal(f, kind).isEmpty());
        commands_[QStringLiteral("layer.newFillLayer.solidColor")]->setEnabled(solidFillAllowed(s));
        for (const auto& entry : filterLayers)
            commands_[QStringLiteral("layer.newFilterLayer.") + QLatin1String(entry.suffix)]->setEnabled(s && f.mode != Bitmap && f.mode != Indexed && f.mode != Multichannel);
        for (QToolButton* b : adjustmentButtons_) {
            const auto kind = static_cast<img::Adjustment::Kind>(b->property("adjustmentKind").toInt());
            b->setEnabled(!s || adjustmentLayerRefusal(f, kind).isEmpty());
        }
        // Enregistrer pour le web : ni Multicouche ni 32 bits (PhotoCraft)
        refuse("file.export.saveForWebLegacy", {Multichannel});
        if (f.sample == img::SampleType::F32) commands_[QStringLiteral("file.export.saveForWebLegacy")]->setEnabled(false);
    }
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
        commands_[QLatin1String(id)]->setEnabled(s && (s->canAdjust() || filterTakesText(QLatin1String(id)) || (smartTarget && smartFilterAllowed(QLatin1String(id)))));
    commands_[QStringLiteral("filter.lastFilter")]->setEnabled(
        s && lastFilter_ &&
        (filterTakesText(QStringLiteral("filter.lastFilter")) ? true : smartTarget ? lastFilter_->name == lastFilterName_ && smartFilterAllowed(lastFilterCommand_) : s->canAdjust(lastFilter_->layerCopy)));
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
            for (const img::Layer& l : s->doc().layers()) anyLinked = anyLinked || (l.smart && l.smart->linked());
        commands_[QStringLiteral("layer.smartObjects.convertToSmartObject")]->setEnabled(active);
        // Convertir en maquette : un fond, une carte de profondeur masquée facultative et l'illustration, voisins (PhotoCraft)
        commands_[QStringLiteral("layer.convertToMockup")]->setEnabled(s && img::mockupRefusal(s->doc()).empty());
        commands_[QStringLiteral("filter.convertForSmartFilters")]->setEnabled(active && !sm);
        commands_[QStringLiteral("layer.layerContentOptions")]->setEnabled(active && (active->adjustment || active->fill ||
            (active->filterLayer && active->filterLayer->configurable() && !(active->allLocks() & img::LockAll))));
        commands_[QStringLiteral("layer.removeBackground")]->setEnabled(s && s->canRemoveBackground());
        commands_[QStringLiteral("layer.maskAllObjects")]->setEnabled(active && !(active->allLocks() & img::LockAll));
        {
            // Calque › Filtre dynamique : les libellés suivent l'état, comme dans Photoshop
            const bool filtered = sm && !sm->filters.empty() && !(active->allLocks() & img::LockAll);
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
                               "layer.smartObjects.replaceContents", "layer.smartObjects.exportContents",
                               "layer.smartObjects.convertToLayers", "layer.smartObjects.rasterize", "layer.rasterize.smartObject"})
            commands_[QLatin1String(id)]->setEnabled(sm);
        commands_[QStringLiteral("layer.smartObjects.relinkToFile")]->setEnabled(
            sm || (active && img::psd::cachedSmartSource(*active) == img::psd::SmartSource::Linked));
        for (const char* id : {"layer.smartObjects.revealInFinder", "layer.smartObjects.updateModifiedContent"})
            commands_[QLatin1String(id)]->setEnabled(linked);
        commands_[QStringLiteral("layer.smartObjects.convertToEmbedded")]->setEnabled(sm && sm->linked());
        commands_[QStringLiteral("layer.smartObjects.convertToLinked")]->setEnabled(sm && !sm->linked());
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
                a->setEnabled(sm && s->doc().selectedLayers().size() == 1); // un seul calque (PhotoCraft)
                a->setChecked(sm && (mode < 0 ? !sm->stackMode : sm->stackMode && static_cast<int>(*sm->stackMode) == mode));
                ++mode;
            }
        }
        // Menu Texte : sur le calque de texte actif
        const img::TextContent* text = active ? active->text.get() : nullptr;
        commands_[QStringLiteral("layer.rasterize.type")]->setEnabled(text);
        // Conversions : sur tous les calques de texte choisis, même si un calque de pixels est actif ; un tracé de travail
        // ne vient que d'un seul (PhotoCraft #27881)
        // Un seul calque entièrement verrouillé les refuse tous. Pixelliser ne regarde que le verrou du calque, pas celui de
        // son groupe ; le tracé de travail, qui ne fait que lire, reste permis (PhotoCraft #27912)
        const std::vector<int> texts = textCommandLayers();
        const auto free = [this](const std::vector<int>& layers, bool ownOnly = false) { return !layers.empty() && !textsLocked(layers, ownOnly); };
        commands_[QStringLiteral("type.rasterizeTypeLayer")]->setEnabled(free(texts, true));
        commands_[QStringLiteral("type.convertToShape")]->setEnabled(free(texts));
        commands_[QStringLiteral("type.createWorkPath")]->setEnabled(texts.size() == 1 || (currentCanvas() && currentCanvas()->isTypingMask()));
        // Sur un tracé ou dans une forme, il faut d'abord libérer le texte (PhotoCraft)
        commands_[QStringLiteral("type.convertToParagraphText")]->setEnabled(free(textsToConvert(TextConversion::Paragraph)));
        commands_[QStringLiteral("type.convertToPointText")]->setEnabled(free(textsToConvert(TextConversion::Point)));
        bool toParagraph = false;
        const std::vector<int> toggled = textsToConvert(TextConversion::Toggle, &toParagraph);
        const bool toggles = free(toggled);
        commands_[QStringLiteral("type.togglePointParagraph")]->setEnabled(toggles);
        commands_[QStringLiteral("type.detachFromPath")]->setEnabled(text && text->shape);
        {
            // Sans texte à convertir, l'entrée est grisée et garde son dernier libellé
            if (!toggled.empty()) convertToParagraph_ = toParagraph;
            QAction* slot = commands_[QStringLiteral("type.convertTextShape")];
            slot->setText(convertToParagraph_ ? tr("Convertir en texte de paragraphe") : tr("Convertir en texte de point"));
            slot->setEnabled(toggles);
        }
        // Texte dynamique : un seul calque de texte, celui qui est actif ; la disposition qu'il a est cochée (PhotoCraft #16203)
        const int dynamicLayer = dynamicTextLayer();
        commands_[QStringLiteral("type.dynamicText.block")]->setEnabled(dynamicLayer >= 0 && !text->onPath());
        commands_[QStringLiteral("type.dynamicText.off")]->setEnabled(dynamicLayer >= 0 && text->dynamic);
        for (const auto& [id, layout] : {std::pair("block", img::DynamicText::Layout::Block), std::pair("circle", img::DynamicText::Layout::Circle),
                                         std::pair("arch", img::DynamicText::Layout::Arch), std::pair("bow", img::DynamicText::Layout::Bow)}) {
            QAction* a = commands_[QStringLiteral("type.dynamicText.%1").arg(QLatin1String(id))];
            a->setCheckable(true);
            a->setChecked(text && text->dynamic && text->dynamic->layout == layout);
        }
        syncDynamicText();
        commands_[QStringLiteral("type.warpText")]->setEnabled(text);
        // Polices manquantes : sans effet s'il n'y en a pas, mais jamais grisé (PhotoCraft)
        commands_[QStringLiteral("type.replaceAllMissingFonts")]->setEnabled(s);
        commands_[QStringLiteral("type.resolveMissingFonts")]->setEnabled(s);
        commands_[QStringLiteral("type.saveDefaultTypeStyles")]->setEnabled(s);
        commands_[QStringLiteral("type.loadDefaultTypeStyles")]->setEnabled(s);
        if (characterPanel_) characterPanel_->setTarget(text, currentCanvas() && currentCanvas()->isEditingText(), text && text->vertical);
        // Texte déformé et orientation : sur un calque de texte ou le texte en cours
        for (const char* name : {"textWarp", "textOrientation"})
            for (QToolButton* b : optionsBar_->findChildren<QToolButton*>(QLatin1String(name)))
                b->setEnabled(text || (currentCanvas() && currentCanvas()->isEditingText()));
        // Affichage › Format des pixels : le préréglage du document actif ; Correction grisée pour des pixels carrés
        {
            CanvasWidget* c = currentCanvas();
            for (const auto& [id, ratio] : kPixelAspects) {
                QAction* a = commands_[QLatin1String(id)];
                a->setCheckable(true);
                a->setEnabled(c);
                a->setChecked(c && std::abs(c->pixelAspect() - ratio) < 1e-4);
            }
            for (QAction* a : pixelAspectActions_) {
                a->setEnabled(c);
                a->setChecked(c && std::abs(c->pixelAspect() - a->data().toDouble()) < 1e-4);
            }
            commands_[QStringLiteral("view.pixelAspectRatio.custom")]->setEnabled(c);
            // Supprimer… : tant qu'un autre format que Pixels carrés est dans la liste
            bool other = !pixelAspectActions_.isEmpty();
            for (const auto& [id, ratio] : kPixelAspects) other = other || (QLatin1String(id) != QLatin1String("view.pixelAspectRatio.square") && commands_[QLatin1String(id)]->isVisible());
            commands_[QStringLiteral("view.pixelAspectRatio.delete")]->setEnabled(c && other);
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
            updateColorActions();
            // Un document Bitmap ne prend ni filtre ni réglage, sauf Négatif (PhotoCraft)
            if (c && c->session()->doc().color.format.mode == img::ColorMode::Bitmap) {
                for (auto it = commands_.cbegin(); it != commands_.cend(); ++it)
                    if ((it.key().startsWith(QLatin1String("filter.")) || it.key().startsWith(QLatin1String("image.adjustments."))) && it.key() != QLatin1String("image.adjustments.invert"))
                        it.value()->setEnabled(false);
                for (QAction* a : pluginActions_) a->setEnabled(false);
            }
            QAction* proofOn = commands_[QStringLiteral("view.proofColors")];
            proofOn->setCheckable(true);
            proofOn->setEnabled(c);
            proofOn->setChecked(c && c->proofColors());
            QAction* pattern = commands_[QStringLiteral("view.patternPreview")];
            pattern->setCheckable(true);
            pattern->setChecked(patternPreview_);
            // Limites des carreaux : rien à montrer sans l'Aperçu du motif ; cochée par document (PhotoCraft)
            QAction* tiles = commands_[QStringLiteral("view.show.patternPreviewTileBounds")];
            tiles->setCheckable(true);
            tiles->setEnabled(s && patternPreview_);
            tiles->setChecked(s && !s->property("tileBoundsHidden").toBool());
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
        updateOpenTypeActions();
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
        bool unframed = d != nullptr, boards = false;
        if (d) {
            const std::vector<int> blocks = d->selectedBlocks();
            unframed = !blocks.empty();
            for (int k : blocks) unframed = unframed && img::frameOf(*d, k) < 0 && !d->layer(k).artboard;
            // Un seul calque : un texte et une forme prennent Convertir en cadre, un groupe ne s'encadre pas (PhotoCraft #17327)
            if (blocks.size() == 1) unframed = unframed && !d->layer(blocks[0]).text && !d->layer(blocks[0]).shape && !d->layer(blocks[0]).group;
            for (const img::Layer& l : d->layers()) boards = boards || l.artboard;
        }
        commands_[QStringLiteral("layer.new.artboard")]->setEnabled(d);
        commands_[QStringLiteral("layer.new.artboardFromGroup")]->setEnabled(d && img::canMakeArtboardFromGroup(*d));
        commands_[QStringLiteral("layer.new.artboardFromLayers")]->setEnabled(d && img::canMakeArtboardFromLayers(*d));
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
    const std::vector<int> picked = s ? s->doc().selectedLayers() : std::vector<int>{};
    // Arrière-plan d'après un calque : un seul calque choisi (PhotoCraft #17306), ni groupe ni réglage
    commands_[QStringLiteral("layer.new.backgroundFromLayer")]->setEnabled(s && !s->doc().hasBackground() && layer && picked.size() < 2 && !layer->group &&
                                                                           !layer->adjustment && !layer->filterLayer);
    // Groupe d'après des calques : ni l'arrière-plan (PhotoCraft #14709) ni un plan de travail (#18190) n'entre dans un
    // groupe ; Associer les calques, lui, ne change pas
    commands_[QStringLiteral("layer.new.groupFromLayers")]->setEnabled(layer && std::none_of(picked.begin(), picked.end(), [&](int k) {
        return s->doc().layer(k).background || s->doc().layer(k).artboard;
    }));
    commands_[QStringLiteral("layer.layerMask.apply")]->setEnabled(mask && img::canApplyLayerMask(*layer));
    for (const char* id : {"layer.layerMask.delete", "layer.layerMask.enabled", "layer.layerMask.linked"})
        commands_[QLatin1String(id)]->setEnabled(mask);
    commands_[QStringLiteral("layer.layerMask.enabled")]->setText(mask && layer->mask->enabled ? tr("Désactiver le masque de fusion")
                                                                                                 : tr("Activer le masque de fusion"));
    commands_[QStringLiteral("layer.layerMask.linked")]->setText(mask && layer->mask->linked ? tr("Délier le masque de fusion")
                                                                                               : tr("Lier le masque de fusion"));
    // Masque vectoriel : un calque de forme a déjà le sien (sa forme) ; un groupe en prend un comme un calque
    const bool vmask = layer && layer->vmask, shape = layer && layer->shape;
    for (const char* id : {"layer.vectorMask.revealAll", "layer.vectorMask.hideAll"})
        commands_[QLatin1String(id)]->setEnabled(layer && !vmask);
    commands_[QStringLiteral("layer.vectorMask.currentPath")]->setEnabled(layer && !vmask && s->activePath() >= 0);
    commands_[QStringLiteral("layer.vectorMask.delete")]->setEnabled(vmask && !shape);
    updateDefineShape();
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
            if (sid == "edit.fill" && s && (s->severalToFill() || s->alphaTarget() >= 0)) {
                a->setEnabled(!s->severalToFill()); // une couche se remplit quel que soit le calque, un groupe compris
                continue;
            }
            if (many && sid != "edit.fill") { // les calques liés se transforment ensemble mais ne se remplissent pas
                a->setEnabled(sid != "edit.contentAwareScale");
                continue;
            }
            if (s && s->maskTransformTarget()) {
                a->setEnabled(sid != "edit.contentAwareScale");
                continue;
            }
            a->setEnabled(s && !(group && !s->editingMask()) &&
                          !(layer && (((layer->adjustment || layer->filterLayer) && !(layer->mask && std::string_view(id) != "edit.contentAwareScale")) || (layer->fill && !layer->shape)) &&
                            std::string_view(id) != "edit.fill") &&
                          !(layer && layer->shape && std::string_view(id) == "edit.fill")); // un calque de forme se transforme par son tracé
        }
    // Transformation libre du tracé : le tracé seul se transforme, sur tout calque, l'arrière-plan compris (PhotoCraft) ;
    // le menu Édition le dit
    const bool pathTarget = currentCanvas() && !currentCanvas()->isTransforming() && currentCanvas()->pathTransformTarget();
    if (pathTarget)
        for (const char* id : {"edit.freeTransform", "edit.transform.scale", "edit.transform.rotate", "edit.transform.skew", "edit.transform.distort",
                               "edit.transform.perspective", "edit.transform.warp", "edit.transform.rotate180", "edit.transform.rotate90Cw",
                               "edit.transform.rotate90Ccw", "edit.transform.flipHorizontal", "edit.transform.flipVertical"})
            if (QAction* a = commands_.value(QLatin1String(id))) a->setEnabled(true);
    if (QAction* a = commands_.value(QStringLiteral("edit.freeTransform"))) {
        if (!a->property("plainText").isValid()) a->setProperty("plainText", a->text());
        const CanvasWidget* c = currentCanvas();
        // Des points choisis avec la Sélection directe : eux seuls (PhotoCraft #13209, #16902)
        const bool points = pathTarget && !c->pathTransformKnots().empty();
        if (transformMenu_) transformMenu_->setTitle(points ? tr("Transformation des points") : transformMenuTitle_);
        a->setText(points ? tr("Transformation manuelle des points") : pathTarget ? tr("Transformation libre du tracé") : a->property("plainText").toString());
    }
    // Un calque de texte ne se tord pas (Photoshop grise Torsion et Perspective)
    if ((layer && layer->text && !many && !pathTarget) || manyText)
        for (const char* id : {"edit.transform.distort", "edit.transform.perspective", "edit.transform.warp", "edit.transform.splitWarpHorizontally",
                               "edit.transform.splitWarpVertically", "edit.transform.splitWarpCrosswise", "edit.transform.removeWarpSplit"})
            commands_[QLatin1String(id)]->setEnabled(false);
    // Déformation : un calque à la fois, ni plusieurs calques ni un groupe, un plan de travail compris (PhotoCraft
    // #18500, #25371) ; le tracé choisi et le masque ciblé suivent leur propre règle
    if (CanvasWidget* c = currentCanvas(); c && !c->isTransforming() && !pathTarget && !s->transformMembers().empty())
        for (const char* id : {"edit.transform.warp", "edit.transform.splitWarpHorizontally", "edit.transform.splitWarpVertically",
                               "edit.transform.splitWarpCrosswise", "edit.transform.removeWarpSplit"})
            commands_[QLatin1String(id)]->setEnabled(false);
    // Objet dynamique seul, masqué (PhotoCraft #25418) ou à la position verrouillée (#25417) : Édition › Transformation est
    // grisé ; masqué, la Transformation manuelle aussi. Une couche alpha, le masque rapide et le masque délié se
    // transforment à sa place
    if (CanvasWidget* c = currentCanvas(); c && !c->isTransforming() && layer && layer->smart && !many && s->alphaTarget() < 0 && !s->inQuickMask() &&
                                           (s->maskTransformTarget() ? s->maskTransformLocked() : !layer->visible || layer->positionLocked()))
        for (const char* id : {"edit.freeTransform", "edit.transform.scale", "edit.transform.rotate", "edit.transform.skew", "edit.transform.distort",
                               "edit.transform.perspective", "edit.transform.warp", "edit.transform.splitWarpHorizontally",
                               "edit.transform.splitWarpVertically", "edit.transform.splitWarpCrosswise", "edit.transform.removeWarpSplit",
                               "edit.transform.again", "edit.transform.rotate180", "edit.transform.rotate90Cw", "edit.transform.rotate90Ccw",
                               "edit.transform.flipHorizontal", "edit.transform.flipVertical"}) {
            const std::string_view sid(id);
            const bool free = sid == "edit.freeTransform", turns = sid.starts_with("edit.transform.rotate") || sid.starts_with("edit.transform.flip");
            if ((free && layer->visible) || (pathTarget && (!turns || sid == "edit.transform.rotate") && sid != "edit.transform.again")) continue;
            commands_[QLatin1String(id)]->setEnabled(false);
        }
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
    // Sélectionner et masquer : une sélection, ou un masque de fusion sur le calque actif (has_selection_or_mask)
    commands_[QStringLiteral("select.selectAndMask")]->setEnabled(s && s->canSelectAndMask());
    // Variables : un document ouvert ; Appliquer et Exporter demandent des ensembles de données, Importer des variables
    {
        Session* vs = idleSession();
        commands_[QStringLiteral("image.variables.define")]->setEnabled(vs);
        commands_[QStringLiteral("image.variables.dataSets")]->setEnabled(vs);
        const bool sets = vs && !vs->doc().variables.dataSets.empty();
        commands_[QStringLiteral("image.applyDataSet")]->setEnabled(sets);
        commands_[QStringLiteral("file.export.dataSetsAsFiles")]->setEnabled(sets);
        commands_[QStringLiteral("file.import.variableDataSets")]->setEnabled(vs && !vs->doc().variables.defs.empty());
    }
    // Correspondance de police : un document ouvert, sans saisie de texte en cours
    commands_[QStringLiteral("type.matchFont")]->setEnabled(currentCanvas() && !currentCanvas()->isEditingText());
    commands_[QStringLiteral("file.automate.cropAndStraightenPhotos")]->setEnabled(s && img::canCropAndStraighten(s->doc()));
    // Remplissage d'après le contenu : une sélection sur un calque de pixels visible ; Supprimer et remplir, qui écrit
    // dans le calque, le demande aussi déverrouillé (PhotoCraft #23469)
    {
        const bool fill = s && !s->isTransforming() && s->contentAwareFillUnavailable().isEmpty();
        commands_[QStringLiteral("edit.contentAwareFill")]->setEnabled(fill);
        commands_[QStringLiteral("edit.deleteAndFillSelection")]->setEnabled(fill && !s->doc().activeLayer()->pixelsLocked());
    }
    commands_[QStringLiteral("select.reselect")]->setEnabled(s && s->canReselect());
    // Aucun calque actif (Sélection › Désélectionner les calques) : les commandes qui portent sur le calque ou les calques
    // sélectionnés sont grisées, comme dans PhotoCraft (relevé de ses commandes sans calque actif). Calque par Copier
    // et Faire apparaître la sélection y restent actifs mais refusent « no active layer » : grisés ici.
    if (s && !s->doc().hasActive() && s->doc().layerCount() > 0) {
        static constexpr const char* kNeedLayer[] = {
            "edit.cut", "edit.copy", "edit.clear", "edit.fill", "edit.stroke", "edit.contentAwareScale", "edit.puppetWarp",
            "edit.perspectiveWarp", "edit.freeTransform", "edit.transform.again", "edit.transform.scale", "edit.transform.rotate",
            "edit.transform.skew", "edit.transform.distort", "edit.transform.perspective", "edit.transform.warp",
            "edit.transform.rotate180", "edit.transform.rotate90Cw", "edit.transform.rotate90Ccw", "edit.transform.flipHorizontal",
            "edit.transform.flipVertical", "edit.transform.splitWarpCrosswise", "edit.transform.splitWarpHorizontally",
            "edit.transform.splitWarpVertically", "edit.transform.removeWarpSplit",
            "filter.filterGallery", "filter.lensCorrection", "filter.adaptiveWideAngle", "filter.vanishingPoint", "filter.cameraRaw", "filter.liquify", "image.autoColor", "image.autoContrast", "image.autoTone",
            "layer.arrange.bringForward", "layer.arrange.bringToFront", "layer.arrange.sendBackward", "layer.arrange.sendToBack",
            "layer.createClippingMask", "layer.delete", "layer.duplicate", "layer.exportAs", "layer.quickExportAsPng", "layer.groupLayers",
            "layer.hideLayers", "layer.lockLayers", "layer.mergeLayers", "layer.new.groupFromLayers", "layer.new.layerViaCopy",
            "layer.new.layerViaCut", "layer.layerMask.revealSelection", "layer.layerStyle.blendingOptions", "layer.layerStyle.bevelEmboss",
            "layer.layerStyle.stroke", "layer.layerStyle.innerShadow", "layer.layerStyle.innerGlow", "layer.layerStyle.satin",
            "layer.layerStyle.colorOverlay", "layer.layerStyle.gradientOverlay", "layer.layerStyle.patternOverlay",
            "layer.layerStyle.outerGlow", "layer.layerStyle.dropShadow", "layer.layerStyle.copyLayerStyle", "select.isolateLayers"};
        for (const char* id : kNeedLayer)
            if (QAction* a = commands_.value(QLatin1String(id))) a->setEnabled(false);
    }
    // Calque › Nouveau dans les modes sans calques, ligne par ligne comme PhotoCraft (#16762, #17370, #18163, #20028).
    // Nouveau calque reste actif en Bitmap et Multicouche, où il dit pourquoi il refuse ; les plans de travail d'après
    // un groupe ou des calques ne dépendent pas du mode.
    if (s && !s->layerModeRefusal().isEmpty()) {
        for (const char* id : {"layer.new.layerFromBackground", "layer.new.group", "layer.new.artboard", "layer.new.frameFromLayers",
                               "layer.new.layerViaCopy", "layer.new.layerViaCut"})
            commands_[QLatin1String(id)]->setEnabled(false);
        if (s->doc().color.format.mode == img::ColorMode::Indexed)
            for (const char* id : {"layer.new.layer", "layer.new.backgroundFromLayer", "layer.new.groupFromLayers", "layer.groupLayers"})
                commands_[QLatin1String(id)]->setEnabled(false);
    }
    // Dupliquer le calque : grisé en Bitmap, Couleurs indexées et Multicouche, des modes sans calques (PhotoCraft #27888)
    if (s && !s->duplicateRefusal().isEmpty()) commands_[QStringLiteral("layer.duplicate")]->setEnabled(false);
    updateTaskBar(); // la barre dépend de la sélection, du calque et de l'outil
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
    const img::DocumentColor& color = s->doc().color;
    const int bits = img::sampleBytes(color.format.sample) * 8;
    QString target = s->editingMask() ? tr("Masque de fusion") : QString();
    if (s->alphaTarget() < 0 && !s->allColorsTargeted()) { // une couche : son nom ; plusieurs : leurs initiales
        const QStringList names = colorChannelNames(s->doc().color.format.mode);
        QStringList some;
        for (int c = 0; c < names.size(); ++c)
            if (s->colorTarget() & 1 << c) some << names[c];
        if (some.size() == 1) target = some[0];
        else {
            target.clear();
            for (const QString& n : some) target += n.left(1).toUpper();
        }
    }
    // « RVB/8 » ; « RVB/8* » : le profil du document n'est pas l'espace de travail
    if (color.format.mode == img::ColorMode::Multichannel && target.isEmpty() && !s->doc().channels.empty()) target = QString::fromStdString(s->doc().channels.front().name);
    const bool mask = s->editingMask();
    target = target.isEmpty() ? colorui::modeAndDepth(color) : QStringLiteral("%1/%2").arg(target).arg(bits);
    if (!mask && color.format.mode == img::ColorMode::Rgb && color.format.sample != img::SampleType::F32 && img::differsFromWorking(color)) target += QLatin1Char('*');
    const QString modified = s->isModified() ? QStringLiteral(" *") : QString();
    if (const int k = s->alphaTarget(); k >= 0)
        area_->setTitle(canvas, tr("%1 @ %2 % (%3/%4)%5").arg(viewTitle(canvas), zoom, QString::fromStdString(s->doc().channels[static_cast<size_t>(k)].name)).arg(bits).arg(modified), s->path());
    else
        area_->setTitle(canvas, tr("%1 @ %2 % (%3, %4)%5").arg(viewTitle(canvas), zoom, layer ? QString::fromStdString(layer->name) : QString(), target, modified), s->path());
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

} // namespace

QString MainWindow::statusInfoText() const
{
    return statusInfoText(statusInfo_);
}

QString MainWindow::statusInfoText(StatusInfo info) const
{
    CanvasWidget* c = currentCanvas();
    if (!c) return QString();
    const img::Document& d = c->session()->doc();
    switch (info) {
    case StatusInfo::DocumentSizes: {
        const double sample = img::sampleBytes(d.color.format.sample), colors = d.color.format.mode == img::ColorMode::Indexed ? 1 : d.color.format.colors();
        const double flat = static_cast<double>(d.width()) * d.height() * colors * sample; // aplati
        double layered = 0;
        // Avec les calques : le contenu de chacun dans le document (RVB pour l'arrière-plan, RVBA sinon) et ses masques
        for (int i = 0; i < d.layerCount(); ++i) {
            const img::Layer& l = d.layer(i);
            const img::Rect b = l.bounds().intersected(d.bounds());
            layered += static_cast<double>(b.w) * b.h * (l.background ? colors : colors + 1) * sample;
            if (l.mask) layered += static_cast<double>(d.width()) * d.height();
        }
        return tr("Doc : %1/%2").arg(psBytes(flat), psBytes(std::max(flat, layered)));
    }
    case StatusInfo::DocumentProfile: return QStringLiteral("%1 (%2)").arg(d.color.profile ? QString::fromStdString(d.color.profile->description()) : tr("Non marqué"), colorui::modeAndDepth(d.color));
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
        const double free = static_cast<double>(imageio::availableMemory());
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
                const LinkState st = linkState(*l.smart, c->session());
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
    setHomeVisible(false); // enregistrer les panneaux de l'espace de travail, y compris les fenêtres flottantes
    setScreenMode(0); // la disposition et la taille enregistrées sont celles du mode standard
    if (panelsHidden_ != 0) togglePanels(true); // panneaux masqués par Tab : rendus avant d'enregistrer
    QSettings settings;
    settings.setValue(QStringLiteral("window/layoutVersion"), kLayoutVersion);
    settings.setValue(QStringLiteral("window/geometry"), saveGeometry());
    settings.setValue(QStringLiteral("window/docks"), dm_->saveState());
    settings.setValue(QStringLiteral("window/icons"), panelIcons_->shown());
    settings.setValue(QStringLiteral("window/iconColumns"), captureIconColumns());
    if (keepToolSettings) saveToolSettings(settings, tools_);
    settings.sync();
    if (prefs_.resetOnQuit) resetSavedSettings(); // « Réinitialiser les préférences à la fermeture »
    e->accept();
}

Session* MainWindow::layerDropTarget(QPoint pos) const
{
    CanvasWidget* active = currentCanvas();
    if (!active) return nullptr;
    Session* target = nullptr;
    for (QWidget* w = childAt(pos); w && !target; w = w->parentWidget()) {
        if (auto* c = qobject_cast<CanvasWidget*>(w)) target = c->session();
        else if (auto* bar = qobject_cast<QTabBar*>(w))
            if (auto* c = static_cast<CanvasWidget*>(area_->viewOfTab(bar, bar->tabAt(bar->mapFrom(this, pos))))) target = c->session();
    }
    return target && target != active->session() ? target : nullptr;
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
        return;
    }
    if (!e->mimeData()->hasFormat(QLatin1String(LayersPanel::kLayersMime)) || !layerDropTarget(e->position().toPoint())) {
        e->ignore();
        return;
    }
    e->setDropAction(Qt::CopyAction); // les calques restent dans leur document
    e->accept();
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
    if (e->mimeData()->hasFormat(QLatin1String(LayersPanel::kLayersMime))) {
        Session* target = layerDropTarget(e->position().toPoint());
        CanvasWidget* from = currentCanvas();
        if (!target || !from) return;
        e->setDropAction(Qt::CopyAction);
        e->accept();
        const QPointer<Session> keep = target, source = from->session();
        // Après le glisser : la copie active l'autre document
        QTimer::singleShot(0, this, [this, keep, source] {
            if (!keep || !source || !keep->receiveLayers(source->doc(), {})) return;
            for (int k = 0; k < tabs_->count(); ++k)
                if (auto* c = canvasAt(k); c && c->session() == keep) tabs_->setCurrentIndex(k);
        });
        return;
    }
    QStringList files;
    for (const QUrl& url : e->mimeData()->urls())
        if (url.isLocalFile()) files << url.toLocalFile();
    CanvasWidget* target = nullptr;
    for (QWidget* w = childAt(e->position().toPoint()); w && !target; w = w->parentWidget())
        target = qobject_cast<CanvasWidget*>(w);
    if (target && area_->indexOf(target) >= 0) {
        // Relever le cadre avant que l'ouverture d'une bibliothèque ne déplace la vue.
        const QPointF point = target->toDoc(target->unrotate(target->mapFrom(this, e->position())));
        const auto& doc = target->session()->doc();
        const int frame = img::frameAt(doc, point.x(), point.y());
        const uint64_t uid = frame >= 0 ? doc.layer(frame).uid : 0;
        QStringList images;
        for (const QString& file : files) {
            if (presetPanels.contains(QFileInfo(file).suffix().toLower())) openFile(file);
            else images << file;
        }
        if (!images.isEmpty()) {
            tabs_->setCurrentIndex(area_->indexOf(target));
            if (currentCanvas() != target || target->isStroking()) return;
            target->commitTransform();
            if (target->isTransforming()) return;
            target->commitText();
            target->setFocus(Qt::OtherFocusReason);
            target->session()->queuePlaces(images, uid);
            placeNextFile();
        }
    } else {
        for (const QString& file : inNameOrder(files)) openFile(file);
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

void MainWindow::fillPixelAspectMenu()
{
    // Les formats enregistrés, après les préréglages : « Nom (facteur) »
    QMenu* menu = nullptr;
    for (QObject* o : commands_.value(QStringLiteral("view.pixelAspectRatio.custom"))->associatedObjects())
        if (auto* m = qobject_cast<QMenu*>(o)) menu = m;
    if (!menu) return;
    qDeleteAll(pixelAspectActions_);
    pixelAspectActions_.clear();
    // Les préréglages supprimés quittent le sous-menu (Pixels carrés reste)
    const QStringList deleted = QSettings().value(QStringLiteral("view/pixelAspectsDeleted")).toStringList();
    for (const auto& [id, ratio] : kPixelAspects) commands_[QLatin1String(id)]->setVisible(!deleted.contains(QLatin1String(id)) || QLatin1String(id) == QLatin1String("view.pixelAspectRatio.square"));
    const QVariantMap saved = QSettings().value(QStringLiteral("view/pixelAspects")).toMap();
    for (auto it = saved.begin(); it != saved.end(); ++it) {
        const double ratio = it.value().toDouble();
        QAction* a = menu->addAction(QStringLiteral("%1 (%2)").arg(it.key(), QLocale().toString(ratio, 'g', 6)), this, [this, ratio, name = it.key()] {
            if (CanvasWidget* c = currentCanvas()) c->session()->setPixelAspect(ratio, name, tr("Format des pixels"));
            updateActions();
        });
        a->setCheckable(true);
        a->setData(ratio);
        pixelAspectActions_ << a;
    }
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
        connect(a, &QAction::triggered, this, [this, path] { openRecent(path); });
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
    const std::string text = img::pathsToIllustrator(paths, QFileInfo(file).fileName().toStdString(), d.width(), d.height(), d.resolution);
    QFile f(file);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    return f.write(text.data(), static_cast<qint64>(text.size())) == static_cast<qint64>(text.size());
}

namespace {
constexpr struct {
    const char* extension;
    img::LutExportFormat format;
} lutFormats[] = {{"3DL", img::LutExportFormat::ThreeDl}, {"CUBE", img::LutExportFormat::Cube},
                  {"CSP", img::LutExportFormat::Csp}, {"ICC", img::LutExportFormat::Icc}};

std::optional<img::LutExportFormat> lutFormat(const QString& suffix)
{
    for (const auto& f : lutFormats)
        if (suffix.compare(QLatin1String(f.extension), Qt::CaseInsensitive) == 0) return f.format;
    return std::nullopt;
}
} // namespace

void MainWindow::exportColorLookupDialog()
{
    QPointer<Session> s = idleSession();
    if (!s) return;
    if (const auto why = img::lutExportError(s->doc()); !why.empty()) {
        QMessageBox::information(this, tr("Exporter les tables de correspondance des couleurs"), QString::fromStdString(why));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Exporter les tables de correspondance des couleurs"));
    auto* form = new QFormLayout(&dlg);
    form->setSizeConstraint(QLayout::SetFixedSize);
    const auto defaultName = QFileInfo(s->title()).completeBaseName();
    auto* description = new QLineEdit(defaultName);
    description->setMinimumWidth(280);
    description->setObjectName(QStringLiteral("lutDescription"));
    QSettings settings;
    auto* copyright = new QLineEdit(settings.value(QStringLiteral("lut/copyright")).toString());
    copyright->setObjectName(QStringLiteral("lutCopyright"));
    form->addRow(tr("Description :"), description);
    form->addRow(tr("Copyright :"), copyright);
    auto* scope = new QComboBox;
    scope->setObjectName(QStringLiteral("lutScope"));
    scope->addItem(s->doc().color.format.mode == img::ColorMode::Rgb ? tr("Tous les calques visibles") : tr("Tous les réglages visibles du premier niveau"));
    scope->addItem(tr("Réglages sélectionnés"));
    if (!img::lutLayers(s->doc(), img::LutScope::Selected).empty()) scope->setCurrentIndex(1);
    else if (auto* model = qobject_cast<QStandardItemModel*>(scope->model())) model->item(1)->setEnabled(false);
    form->addRow(tr("Portée :"), scope);
    const auto selectedScope = [scope] { return scope->currentIndex() == 1 ? img::LutScope::Selected : img::LutScope::All; };
    auto* quality = new QGroupBox(tr("Qualité"));
    auto* ql = new QFormLayout(quality);
    auto* grid = new QSpinBox;
    grid->setRange(7, 256);
    grid->setValue(settings.value(QStringLiteral("lut/grid"), 32).toInt());
    ql->addRow(tr("Points de grille :"), grid);
    form->addRow(quality);
    auto* formats = new QGroupBox(tr("Formats"));
    auto* fl = new QHBoxLayout(formats);
    const auto saved = settings.value(QStringLiteral("lut/formats"), QStringList{QStringLiteral("CUBE")}).toStringList();
    QList<QCheckBox*> choices;
    for (const auto& format : lutFormats) {
        const auto ext = QString::fromLatin1(format.extension);
        auto* box = new QCheckBox(ext == QLatin1String("ICC") ? tr("Profil ICC") : ext);
        box->setObjectName(QStringLiteral("lutFormat") + ext);
        box->setChecked(saved.contains(ext));
        choices.push_back(box);
        fl->addWidget(box);
    }
    form->addRow(formats);
    auto* hint = new QLabel;
    hint->setObjectName(QStringLiteral("lutHint"));
    hint->setWordWrap(true);
    form->addRow(hint);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    const auto selected = [&]() {
        QStringList checked;
        for (int i = 0; i < choices.size(); ++i)
            if (choices[i]->isChecked()) checked << QString::fromLatin1(lutFormats[i].extension);
        return checked;
    };
    const auto refresh = [&] {
        const auto checked = selected();
        const bool iccOnly = checked.size() == 1 && checked.first() == QLatin1String("ICC");
        const int n = iccOnly ? std::min(grid->value(), 255) : grid->value();
        const bool fits = s && img::lutGridFits(s->doc(), n, selectedScope());
        const bool spatial = s && img::lutReadsNeighbours(s->doc(), selectedScope());
        buttons->button(QDialogButtonBox::Ok)->setEnabled(!checked.isEmpty() && fits && !spatial);
        QStringList notes;
        if (spatial) notes << tr("Une table de correspondance des couleurs ne peut pas contenir un calque Clarté et correction du voile : masquez-le, puis exportez à nouveau.");
        if (!fits) notes << tr("L’image est trop petite pour cette grille. Réduisez le nombre de points ou agrandissez l’image.");
        if (checked.contains(QStringLiteral("3DL")))
            notes << tr("Certains lecteurs 3DL éclaircissent ou refusent les tables sombres. Pour ces tables, choisissez CUBE ou CSP.");
        if (checked.contains(QStringLiteral("ICC")) && grid->value() == 256)
            notes << tr("Le profil ICC utilisera 255 points par axe.");
        if (s && !img::lutGrainLayers(s->doc(), selectedScope()).empty()) notes << tr("Une table ne peut pas garder le grain : il en sera absent.");
        hint->setText(notes.join(QLatin1Char('\n')));
        hint->setVisible(!notes.isEmpty());
        dlg.adjustSize();
    };
    for (auto* box : choices) connect(box, &QCheckBox::toggled, &dlg, refresh);
    connect(grid, &QSpinBox::valueChanged, &dlg, refresh);
    connect(scope, &QComboBox::currentIndexChanged, &dlg, refresh);
    refresh();
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return;
    const auto checked = selected();
    if (checked.isEmpty()) return;
    // Un seul nom, avec ou sans suffixe. Les points du nom de base sont conservés.
    const QDir dir(settings.value(QStringLiteral("files/lastDir")).toString());
    auto name = QFileInfo(description->text()).fileName();
    if (name.isEmpty()) name = defaultName;
    const auto suffix = QFileInfo(name).suffix();
    if (lutFormat(suffix)) name.chop(suffix.size() + 1);
    QStringList patterns;
    for (const auto& ext : checked) patterns << QStringLiteral("*.") + ext << QStringLiteral("*.") + ext.toLower();
    const auto filter = checked.join(QStringLiteral(", ")) + QStringLiteral(" (") + patterns.join(QLatin1Char(' ')) + QLatin1Char(')');
    const auto file = QFileDialog::getSaveFileName(this, dlg.windowTitle(), dir.filePath(name + QLatin1Char('.') + checked.first()),
                                                   filter, nullptr, QFileDialog::DontConfirmOverwrite);
    if (file.isEmpty()) return;
    const auto selectedSuffix = QFileInfo(file).suffix().toUpper();
    const auto base = lutFormat(selectedSuffix) ? file.chopped(selectedSuffix.size() + 1) : file;
    QStringList files, existing;
    for (const auto& ext : checked) {
        const auto target = ext == selectedSuffix ? file : base + QLatin1Char('.') + ext;
        files << target;
        if (QFileInfo::exists(target)) existing << QFileInfo(target).fileName();
    }
    if (!existing.isEmpty()) {
        const auto message = tr("Remplacer les fichiers existants ?\n%1").arg(existing.join(QLatin1Char('\n')));
        if (QMessageBox::question(this, dlg.windowTitle(), message, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    }
    if (!s || idleSession() != s) return;
    QString failed;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = exportColorLookup(files, grid->value(), description->text(), copyright->text(), &failed, selectedScope());
    QApplication::restoreOverrideCursor();
    if (!ok) {
        QMessageBox::warning(this, tr("Imagine"), tr("Impossible d'enregistrer « %1 ».").arg(QFileInfo(failed).fileName()));
        return;
    }
    settings.setValue(QStringLiteral("lut/copyright"), copyright->text());
    settings.setValue(QStringLiteral("lut/grid"), grid->value());
    settings.setValue(QStringLiteral("lut/formats"), checked);
    settings.setValue(QStringLiteral("files/lastDir"), QFileInfo(file).absolutePath());
}

bool MainWindow::exportColorLookup(const QStringList& files, int gridPoints, const QString& description, const QString& copyright,
                                   QString* failed, img::LutScope scope)
{
    Session* s = currentSession();
    if (failed) *failed = files.value(0);
    if (!s || files.isEmpty() || !img::lutExportError(s->doc()).empty() || img::lutReadsNeighbours(s->doc(), scope)) return false;
    // Préparer tous les fichiers temporaires avant de remplacer la première destination.
    struct Output {
        img::LutExportFormat format;
        std::unique_ptr<QSaveFile> file;
    };
    std::vector<Output> outputs;
    QSet<QString> seen;
    for (const auto& path : files) {
        if (failed) *failed = path;
        const QFileInfo info(path);
        const auto format = lutFormat(info.suffix());
        const auto key = info.exists() ? info.canonicalFilePath() : info.absoluteFilePath();
        if (!format || info.isDir() || seen.contains(key)) return false;
        seen.insert(key);
        auto file = std::make_unique<QSaveFile>(path);
        if (!file->open(QIODevice::WriteOnly)) return false;
        outputs.push_back({*format, std::move(file)});
    }
    const int n = std::clamp(gridPoints, 2, 256);
    const img::LutMetadata meta{description.toStdString(), copyright.toStdString()};
    img::LutTable table;
    int current = 0;
    try {
        for (const auto& [format, file] : outputs) {
            if (failed) *failed = file->fileName();
            // À 256 points seul le profil ICC demande une seconde grille.
            const int side = format == img::LutExportFormat::Icc ? std::min(n, 255) : n;
            if (current != side) {
                table = img::LutTable{};
                table = img::bakeLut(s->doc(), side, scope);
                current = side;
            }
            const auto write = [&](std::string_view block) {
                return file->write(block.data(), qint64(block.size())) == qint64(block.size());
            };
            if (!img::writeLut(format, table, side, meta, write)) return false;
        }
    } catch (const std::bad_alloc&) {
        return false;
    }
    for (auto& out : outputs) {
        if (failed) *failed = out.file->fileName();
        if (!out.file->commit()) return false;
    }
    if (failed) failed->clear();
    return true;
}

void MainWindow::rebuildToolShortcuts()
{
    qDeleteAll(toolShortcuts_);
    toolShortcuts_.clear();
    QSet<char> keys;
    for (const auto& group : toolGroups())
        for (Tool t : group)
            if (toolInfo(t).done)
                for (const auto& key : toolBindings(t)) keys.insert(key.front().toLatin1());
    // Une touche qu'une autre commande tient déjà lui reste (Maj + F : mode d'affichage)
    const auto taken = [this](const QKeySequence& k) {
        return std::any_of(done_.cbegin(), done_.cend(), [&](const QString& id) { return commands_.value(id) && commands_.value(id)->shortcuts().contains(k); });
    };
    for (char key : std::as_const(keys)) {
        if (!fixedLetterCommand(key).isEmpty()) continue;
        for (const bool shift : {false, true}) {
            const QKeySequence k((shift ? QStringLiteral("Shift+") : QString()) + QLatin1Char(key));
            if (taken(k)) continue;
            auto* sc = new QShortcut(k, this);
            sc->setAutoRepeat(false);
            connect(sc, &QShortcut::activated, this, [this, key, shift] { activateToolKey(key, shift); });
            toolShortcuts_.push_back(sc);
        }
    }
}

// Les pastilles de la barre d'outils (PhotoCraft #17490, #17567, #18311) : en gris sur un masque, une couche alpha ou en
// mode Masque, sur une seule couche de couleur d'un document RVB et dans un document Bitmap. Les couleurs ne changent pas
QColor MainWindow::wellColor(const QColor& c) const
{
    Session* s = currentSession();
    if (!s) return c;
    const std::array<float, 3> rgb = toolRgb(c, false);
    const auto gray = [&](float g) { return QColor::fromRgbF(g, g, g, c.alphaF()); };
    if (s->inQuickMask() || (s->grayTarget() && !s->spotTarget())) return gray(std::clamp(img::rgbToGray(rgb), 0.f, 1.f));
    const img::ColorMode mode = s->doc().color.format.mode;
    const int targets = s->colorTarget();
    const bool channel = mode == img::ColorMode::Rgb && s->alphaTarget() < 0 && (targets == 1 || targets == 2 || targets == 4);
    if (!channel && mode != img::ColorMode::Bitmap) return c;
    const auto g = img::swatchGray(rgb, channel);
    return g ? gray(*g) : c;
}

void MainWindow::setToolbarLayout(const ToolbarLayout& layout)
{
    layout.save();
    toolBox_->setToolbarLayout(layout);
    rebuildToolShortcuts();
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

int MainWindow::runBatch(const BatchSettings& st, QStringList* errorsOut, bool interactive)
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
            else items.push_back({path, nullptr});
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
    QString current;
    bool stopped = false;
    const auto oldSkip = actionsPanel_->skipStep;
    const auto oldAsk = actionsPanel_->askContinue;
    actionsPanel_->skipStep = [&st](const img::ActionStep& step) {
        const QString id = QString::fromStdString(step.command);
        if (st.overrideOpen && (st.source == BatchSettings::Source::Folder || st.source == BatchSettings::Source::Files) &&
            (id == QLatin1String("file.open") || id == QLatin1String("file.openAs")))
            return true;
        return st.overrideSave && st.destination != BatchSettings::Destination::None &&
               (id == QLatin1String("file.saveAs") || id == QLatin1String("file.saveACopy") || id == QLatin1String("file.save") ||
                (step.command == img::kActionPhotoshopStep && std::ranges::any_of(img::atn::ops(step.values), [](const img::atn::Op& op) { return op.kind == img::atn::Op::Kind::Save; })));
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
        if (const int i = area_->indexOf(c); i >= 0) area_->removeDocument(i);
    };
    // Le numéro de série suit le rang de la source : un fichier lu mais illisible donne le sien au suivant, un fichier absent ou
    // un échec pendant l'action garde le sien (PhotoCraft #14875)
    int serial = st.startSerial, done = 0, written = 0;
    QHash<QString, QString> made; // fichiers écrits par ce traitement → leur source
    for (size_t at = 0; at < items.size(); ++at) {
        Item& item = items[at];
        if (stopped) break;
        CanvasWidget* c = item.canvas;
        current = item.path.isEmpty() && c ? c->session()->title() : QFileInfo(item.path).fileName();
        const int number = serial++;
        if (!c) {
            img::Document doc;
            QString why;
            if (!readDocument(item.path, doc, {}, &why)) {
                if (QFile f(item.path); f.open(QIODevice::ReadOnly) && f.size() > 0) --serial;
                fail(why);
                continue;
            }
            auto* session = new Session(std::move(doc), tr("Ouvrir"));
            session->markSaved(item.path);
            c = addCanvas(session);
        }
        tabs_->setCurrentIndex(area_->indexOf(c));
        stepFailed = false;
        const bool played = st.droplet ? actionsPanel_->playSteps(st.droplet->steps) : actionsPanel_->playAction(st.set, st.action);
        if (!played && stopped) break;
        if (stepFailed) { // « Continuer » : le fichier en échec n'est pas enregistré ; un document déjà ouvert garde son onglet
            if (!item.canvas) closeQuietly(c);
            continue;
        }
        if (st.destination == BatchSettings::Destination::SaveAndClose) {
            QString why;
            const QString path = c->session()->path();
            if (path.isEmpty()) fail(tr("le document n'a jamais été enregistré"));
            else if (!writeFile(c, path, false, &why)) fail(why);
            else closeQuietly(c);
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
            else if (!QDir().mkpath(st.outputDir) || !writeFile(c, out, true, &why))
                fail(why.isEmpty() ? tr("le dossier de destination n'a pas pu être créé") : why);
            else {
                ++written;
                made.insert(key, item.path.isEmpty() ? current : item.path);
                if (!item.path.isEmpty()) closeQuietly(c); // un document jamais enregistré reste ouvert (PhotoCraft)
            }
        }
        ++done;
    }
    actionsPanel_->skipStep = oldSkip;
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
    case Error::NoDetail: text = tr("L'alignement automatique n'a pas trouvé assez de détails communs entre les calques."); break;
    case Error::Locked: text = tr("Le calque verrouillé « %1 » ne peut pas être déplacé.").arg(QString::fromStdString(r.layer)); break;
    case Error::TooLarge: text = tr("Le résultat serait trop grand (%1 × %2 pixels). Essayez une autre projection.").arg(r.width).arg(r.height); break;
    }
    if (!text.isEmpty()) QMessageBox::warning(this, tr("Alignement automatique des calques"), text);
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
        for (const QString& path : processorFolderFiles(choice.folder, false)) {
            img::Document d(1, 1);
            if (!readDocument(path, d)) continue;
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
    const QString merged = tr("%1 (fusionné)").arg(QString::fromStdString(sources.front().name));
    img::PhotomergeResult r = img::photomerge(std::move(sources), options, merged.toStdString());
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
    if (r.before) session->setSnapshot(*r.before);
    session->setUntitledName(tr("Panorama sans titre %1").arg(++panoramaCounter_));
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
        // Un ordre à elle, différent du menu Mode d'empilement (PhotoCraft #26636)
        const QStringList names = stackModeNames();
        for (const int mode : {3, 9, 5, 2, 4, 10, 8, 7, 1, 6, 0}) stackMode->addItem(names[mode], mode);
        stackMode->setCurrentIndex(std::max(0, stackMode->findData(std::clamp(QSettings().value(QStringLiteral("statistics/mode"), 4).toInt(), 0, 10))));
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
    auto* hint = new QLabel(statistics ? tr("Choisissez au moins deux fichiers sur lesquels calculer les statistiques.")
                                       : tr("Choisissez au moins deux fichiers à charger dans une pile d'images."));
    hint->setObjectName(QStringLiteral("stackHint"));
    main->addWidget(hint);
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
        const QString dir = QSettings().value(QStringLiteral("files/lastDir")).toString();
        if (use->currentIndex() == 1) {
            const QString folder = QFileDialog::getExistingDirectory(&dlg, tr("Choisir un dossier"), dir);
            if (folder.isEmpty()) return;
            QStringList patterns;
            patterns << psdfiles::patterns() << QStringLiteral("*.ora") << QStringLiteral("*.kra") << QStringLiteral("*.krz") << QStringLiteral("*.xcf") << QStringLiteral("*.xcf.gz") << QStringLiteral("*.xcfgz") << QStringLiteral("*.pdn");
            for (const QString& f : imageio::readableSuffixes()) patterns << QStringLiteral("*.") + f;
            patterns << QStringLiteral("*.") + QLatin1String(kNativeSuffix);
            for (const QFileInfo& f : QDir(folder).entryInfoList(patterns, QDir::Files, QDir::Name)) add(f.absoluteFilePath());
        } else {
            // Les fichiers qui ne sont pas des images sont écartés, s'il reste au moins une image (PhotoCraft)
            QStringList files = QFileDialog::getOpenFileNames(&dlg, tr("Ouvrir"), dir), images;
            const QStringList formats = imageio::readableSuffixes();
            for (const QString& f : files)
                if (const QString ext = QFileInfo(f).suffix().toLower(); ext == QLatin1String(kNativeSuffix) || psdfiles::isSuffix(ext) || orafile::isSuffix(ext) || krafile::isSuffix(ext) || ext == QLatin1String("xcf") || ext == QLatin1String("xcfgz") || ext == QLatin1String("pdn") || f.toLower().endsWith(QLatin1String(".xcf.gz")) || formats.contains(ext)) images << f;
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
    if (statistics) align->setChecked(QSettings().value(QStringLiteral("statistics/align"), false).toBool());
    // OK attend deux fichiers, ou un dossier ; Aligner aussi, sans perdre sa coche (PhotoCraft #14000, #26639)
    const auto refresh = [=] {
        const bool ready = list->count() >= (use->currentIndex() == 1 ? 1 : 2);
        buttons->button(QDialogButtonBox::Ok)->setEnabled(ready);
        align->setEnabled(ready);
        sort->setEnabled(list->count() > 1);
    };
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
        QSettings().setValue(QStringLiteral("statistics/mode"), mode);
        QSettings().setValue(QStringLiteral("statistics/align"), align->isChecked());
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
        src.load = [this, path](img::Document& d, QString& error) { return readDocument(path, d, {}, &error); };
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
    // Clic sur une ligne de la sélection, quand Convertir en maquette est possible : la commande en dernier (PhotoCraft)
    const auto mockup = [&] {
        if (d.isSelected(i) && commands_.value(QStringLiteral("layer.convertToMockup"))->isEnabled()) cmd("layer.convertToMockup");
    };
    const auto thumbnails = [&] {
        using Size = LayersPanel::ThumbnailSize;
        const auto choice = [&](const QString& name, Size size) {
            own(name, [this, size] { layersPanel_->setThumbnails(size, layersPanel_->clipThumbnails()); },
                true, layersPanel_->thumbnailSize() == size);
        };
        choice(tr("Pas de vignettes"), Size::None);
        choice(tr("Petites vignettes"), Size::Small);
        choice(tr("Vignettes moyennes"), Size::Medium);
        choice(tr("Grandes vignettes"), Size::Large);
        sep();
        const bool clip = layersPanel_->clipThumbnails();
        own(tr("Découper les vignettes aux limites du calque"), [this] { layersPanel_->setThumbnails(layersPanel_->thumbnailSize(), true); }, true, clip);
        own(tr("Découper les vignettes aux limites du document"), [this] { layersPanel_->setThumbnails(layersPanel_->thumbnailSize(), false); }, true, !clip);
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
        cmd("layer.layerContentOptions", l.filterLayer ? tr("Modifier le filtre…") : tr("Modifier le réglage…"));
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
        v.push_back({QStringLiteral("layer.layerMask.apply"), tr("Appliquer le masque de fusion"), {}, img::canApplyLayerMask(l)});
        sep();
        own(tr("Ajouter le masque à la sélection"), [s, i] { s->selectFromLayer(i, true, img::Mask::Op::Add); });
        own(tr("Soustraire le masque de la sélection"), [s, i] { s->selectFromLayer(i, true, img::Mask::Op::Subtract); });
        own(tr("Intersection du masque avec la sélection"), [s, i] { s->selectFromLayer(i, true, img::Mask::Op::Intersect); });
        sep();
        // Les deux ouvrent Sélectionner et masquer sur le masque ; Améliorer le contour est grisé sur le masque d'un
        // calque de réglage (PhotoCraft)
        const bool refine = s->canSelectAndMask();
        const auto onMask = [this, s, i] {
            if (s->doc().activeOrNone() != i) return;
            s->setEditingMask(true);
            selectAndMask(true, true);
        };
        own(tr("Sélectionner et masquer…"), onMask, refine);
        own(tr("Améliorer le contour"), onMask, refine && !l.isAdjustment());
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
        for (const auto& [id, kind] : kStyleCommands) {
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
        const bool locked = !multi && (l.allLocks() & img::LockAll);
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
        if (multi || (!empty && l.visible)) cmd("layer.copyCSS");
        cmd("layer.copySvg");
        mockup();
        return v;
    }
    // Ligne d'un calque (ou de plusieurs calques sans groupe)
    if (l.background && !multi) {
        cmd("layer.new.layerFromBackground");
        sep();
    }
    const bool common = !multi;
    cmd("layer.layerStyle.blendingOptions");
    if (!multi && (l.adjustment || l.fill || (l.filterLayer && l.filterLayer->configurable())))
        cmd("layer.layerContentOptions", l.filterLayer ? tr("Modifier le filtre…") : l.adjustment ? tr("Modifier le réglage…") : QString());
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
        cmd("layer.smartObjects.relinkToFile");
        cmd("layer.smartObjects.replaceContents");
        cmd("layer.smartObjects.exportContents");
        cmd(!l.smart->linked() ? "layer.smartObjects.convertToLinked" : "layer.smartObjects.convertToEmbedded");
        cmd("layer.smartObjects.convertToLayers");
        if (common) cmd("layer.maskAllObjects");
        cmd("layer.rasterize.smartObject", tr("Pixelliser le calque"));
    } else if (img::psd::cachedSmartSource(l) == img::psd::SmartSource::Linked) {
        cmd("layer.smartObjects.relinkToFile");
        if (common) cmd("layer.maskAllObjects");
    } else if (l.shape) cmd("layer.rasterize.shape", tr("Pixelliser le calque"));
    else if (l.fill) cmd("layer.rasterize.fillContent", tr("Pixelliser le calque"));
    else if (!l.text) {
        if (common && !l.adjustment && !l.filterLayer) cmd("layer.maskAllObjects");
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
        cmd(l.text->shape ? "type.detachFromPath" : l.text->box ? "type.convertToPointText" : "type.convertToParagraphText");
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
    mockup();
    return v;
}

// Lignes communes aux menus du texte : lissage, Faux gras et Faux italique
void MainWindow::textStyleItems(std::vector<ContextItem>& v, CanvasWidget* canvas, bool stylesFirst)
{
    const auto antialias = [&] {
        for (const char* id : {"none", "sharp", "crisp", "strong", "smooth", "windowsLcd", "windows"}) {
            const QAction* a = commands_.value(QStringLiteral("type.antiAlias.") + QLatin1String(id));
            v.push_back({QString(), a->text(), [this, id] { commands_[QStringLiteral("type.antiAlias.") + QLatin1String(id)]->trigger(); }, true, 0});
        }
        const size_t first = v.size() - 7;
        v[first + static_cast<size_t>(tools_.text.antialias)].checked = 1;
    };
    const auto styles = [&] {
        for (const auto& [label, bit] : {std::pair{tr("Faux gras"), img::CharStyle::FauxBold}, {tr("Faux italique"), img::CharStyle::FauxItalic}})
            v.push_back({QString(), label, [this, canvas, bit] {
                             if (canvas->isEditingText()) return canvas->toggleTextStyle(bit);
                             tools_.text.styles ^= bit;
                             applyTextOptions();
                         },
                         true, tools_.text.styles & bit ? 1 : 0});
    };
    if (stylesFirst) styles();
    else antialias();
    v.push_back({});
    if (stylesFirst) antialias();
    else styles();
}

// Clic droit pendant la saisie d'un texte (PhotoCraft) ; les commandes du calque entier valident d'abord le texte
std::vector<MainWindow::ContextItem> MainWindow::textContextItems(CanvasWidget* canvas, QPointF docPos)
{
    std::vector<ContextItem> v;
    if (const auto error = canvas->spellingAt(docPos)) {
        const auto& [start, end, word, language, suggestions] = *error;
        if (suggestions.isEmpty()) v.push_back({QStringLiteral("spelling.none"), tr("Aucune suggestion orthographique"), {}, false});
        for (int i = 0; i < suggestions.size(); ++i) {
            const QString replacement = suggestions.at(i);
            v.push_back({QStringLiteral("spelling.replace.%1").arg(i), replacement, [c = QPointer<CanvasWidget>(canvas), start, end, word, replacement] {
                             if (!c || c->editedText().mid(start, end - start) != word) return;
                             c->correctWord(start, end, replacement);
                         }});
        }
        const auto accept = [this, word](bool add) {
            if (add) SpellingDialog::addUserWord(word);
            else tools_.ignoredSpelling.insert(spell::dictionaryKey(word));
            for (int i = 0; i < tabs_->count(); ++i)
                if (auto* c = canvasAt(i)) c->refreshSpelling();
        };
        v.push_back({QStringLiteral("spelling.ignoreAll"), tr("Tout ignorer"), [accept] { accept(false); }});
        v.push_back({QStringLiteral("spelling.add"), tr("Ajouter au dictionnaire"), [accept] { accept(true); }});
        v.push_back({});
    }
    const bool mask = ToolState::typeMaskTool(tools_.tool);
    const auto [anchor, caret] = canvas->textSelection();
    const bool selected = anchor != caret;
    const QMimeData* clip = QApplication::clipboard()->mimeData();
    const auto sep = [&] { v.push_back({}); };
    const auto onLayer = [&](const char* id) {
        QAction* a = commands_[QLatin1String(id)];
        v.push_back({QString(), a->text(), [canvas, a] {
                         canvas->commitText();
                         if (a->isEnabled()) a->trigger();
                     },
                     !mask});
    };
    const ContextItem all{QString(), tr("Tout sélectionner"), [canvas] { canvas->selectAllText(); }, !canvas->editedText().isEmpty()};
    if (mask) {
        v.push_back({QString(), tr("Annuler"), [canvas] { canvas->textUndo(); }});
    } else {
        v.push_back(all);
    }
    sep();
    v.push_back({QString(), tr("Couper"), [canvas] { canvas->copyText(true); }, selected});
    v.push_back({QString(), tr("Copier"), [canvas] { canvas->copyText(false); }, selected});
    v.push_back({QString(), tr("Coller"), [canvas] { canvas->pasteStyledText(); }, clip && clip->hasText()});
    v.push_back({QString(), tr("Coller sans mise en forme"), [canvas] { canvas->pastePlainText(); }, clip && clip->hasText()});
    if (mask) {
        v.push_back(all);
    } else {
        // Ordre mesuré de PhotoCraft : Coller les attributs de texte, Effacer, puis Afficher les variantes à part
        v.push_back({QString(), tr("Coller les attributs de texte"), [canvas] { canvas->pasteTextAttributes(); }, canvas->canPasteTextAttributes()});
        v.push_back({QString(), tr("Effacer"), [canvas] { canvas->deleteSelectedText(); }, selected});
        sep();
        v.push_back({QString(), tr("Afficher les variantes pour la sélection"), [canvas] { canvas->showAlternatesForSelection(); }, selected});
    }
    sep();
    v.push_back({QStringLiteral("edit.checkSpelling"), QString()});
    onLayer("edit.findAndReplaceText");
    sep();
    textStyleItems(v, canvas, mask);
    sep();
    const img::Layer* active = mask ? nullptr : canvas->session()->doc().activeLayer();
    const bool box = active && active->text && active->text->box;
    if (active && active->text && active->text->shape) {
        onLayer("type.detachFromPath");
    } else {
        // Sur le seul texte modifié ; vide et neuf, il disparaît à la validation et la commande n'atteint aucun autre calque
        const int edited = mask ? -1 : canvas->textEditContext().second;
        const uint64_t uid = edited >= 0 ? canvas->session()->doc().layer(edited).uid : 0;
        const auto convert = [&](const char* id) {
            v.push_back({QString(), commands_[QLatin1String(id)]->text(), [this, canvas, id = QString::fromLatin1(id), uid] {
                             canvas->commitText();
                             runTextCommand(id, uid);
                         },
                         !mask});
        };
        if (mask || !box) convert("type.convertToParagraphText");
        if (mask || box) convert("type.convertToPointText");
    }
    if (!mask) sep();
    onLayer("type.warpText");
    return v;
}

// Clic droit des outils Texte sur un texte validé : il devient le calque actif
std::vector<MainWindow::ContextItem> MainWindow::textLayerContextItems(CanvasWidget* canvas, int layer)
{
    Session* s = canvas->session();
    const std::vector<int> chosen = s->doc().selectedLayers();
    if (layer != s->doc().activeOrNone()) {
        // L'un de plusieurs calques choisis : il devient actif et le choix reste
        if (std::ranges::count(chosen, layer)) s->setLayerSelection(chosen, layer);
        else s->setActiveLayer(layer);
    }
    updateActions();
    std::vector<ContextItem> v;
    const auto cmd = [&](const char* id) { v.push_back({QLatin1String(id), QString()}); };
    const auto sep = [&] { v.push_back({}); };
    v.push_back({QString(), tr("Modifier le texte…"), [canvas, layer] { canvas->editTextLayer(layer); }});
    sep();
    cmd("edit.checkSpelling");
    cmd("edit.findAndReplaceText");
    sep();
    // Ces lignes ne visent que le calque cliqué, même s'il est l'un de plusieurs calques choisis (PhotoCraft #27881)
    const auto here = [&, uid = s->doc().layer(layer).uid](const char* id) {
        v.push_back({QLatin1String(id), QString(), [this, id = QString::fromLatin1(id), uid] { runTextCommand(id, uid); }});
    };
    here("type.rasterizeTypeLayer");
    here("type.createWorkPath");
    here("type.convertToShape");
    sep();
    cmd("type.orientation.horizontal");
    cmd("type.orientation.vertical");
    sep();
    textStyleItems(v, canvas, false);
    sep();
    const auto& text = *s->doc().layer(layer).text;
    if (text.shape) cmd("type.detachFromPath");
    else here(text.box ? "type.convertToPointText" : "type.convertToParagraphText");
    sep();
    cmd("type.warpText");
    sep();
    v.push_back({QStringLiteral("layer.layerStyle.blendingOptions"), tr("Style de calque…")});
    return v;
}

// Menu du clic droit dans l'image : celui de Photoshop pour l'outil actif
// Fin des menus des outils de tracé et de forme (PhotoCraft) : les quatre opérations, le remplissage et le contour des
// calques de forme, Isoler les calques
void MainWindow::addShapeRows(std::vector<ContextItem>& v)
{
    Session* s = currentSession();
    const img::Document& d = s->doc();
    const img::Layer* l = d.activeLayer();
    const bool shape = l && l->shape && l->vmask;
    const bool combine = s->canCombineShapes(false) || (shape && d.selectedLayers().size() <= 1 && l->vmask->path.components().size() > 1);
    const auto op = [&](img::PathOp o, const QString& label) {
        v.push_back({QString(), label, [s, o, label] { s->combineShapes(o, label); }, combine});
    };
    op(img::PathOp::Combine, tr("Réunir les formes"));
    op(img::PathOp::Subtract, tr("Soustraire la forme du premier plan"));
    op(img::PathOp::Intersect, tr("Réunir les formes au niveau du chevauchement"));
    op(img::PathOp::Exclude, tr("Soustraire les formes au niveau du chevauchement"));
    v.push_back({});
    const int at = d.active();
    const bool free = shape && !(l->locks & (img::LockPixels | img::LockAll));
    // Avec un outil de forme, les lignes du remplissage restent actives sur un calque de pixels et disent qu'il n'est pas
    // une forme (PhotoCraft #13705, #13706), sauf pendant qu'un tracé se dessine à la Plume
    const bool overPixels = !ToolState::pathTool(tools_.tool) && l && l->hasPixels() && !l->text && !l->shape && !l->group && currentCanvas()->penSubpath() < 0;
    const auto notShape = [this] { statusBar()->showMessage(tr("Le calque actif n'est pas un calque de forme."), 5000); };
    if (overPixels) v.push_back({QString(), tr("Copier le remplissage"), notShape});
    else v.push_back({QString(), tr("Copier le remplissage"), [this, s, at] { fillClipboard_ = s->doc().layer(at).fill; }, shape && l->fill});
    v.push_back({QString(), tr("Copier le contour complet"), [this, s, at] { strokeClipboard_ = s->doc().layer(at).stroke; }, shape && l->stroke});
    v.push_back({});
    if (overPixels) v.push_back({QString(), tr("Coller le remplissage"), notShape});
    else v.push_back({QString(), tr("Coller le remplissage"), [this, s, at] {
                     s->setLayerFill(at, *fillClipboard_);
                     s->commit(tr("Coller le remplissage"));
                 },
                 free && l->fill && fillClipboard_});
    v.push_back({QString(), tr("Coller le contour complet"), [this, s, at] { s->setShapeStroke(at, strokeClipboard_); }, free && strokeClipboard_});
    v.push_back({});
    v.push_back({QStringLiteral("select.isolateLayers"), {}});
}

// Menu du clic droit des outils de tracé
std::vector<MainWindow::ContextItem> MainWindow::pathContextItems(QPointF docPos)
{
    CanvasWidget* canvas = currentCanvas();
    Session* s = canvas->session();
    const img::Layer* l = s->doc().activeLayer();
    const img::Path* path = s->pathAt(s->activePath());
    const bool has = path && !path->empty();
    const bool pixels = l && l->hasPixels() && !l->text && !l->shape && !l->group;
    std::vector<ContextItem> v;
    const Tool tool = tools_.tool;
    // Outils de points : d'abord le point ou le segment sous le pointeur
    if (const std::optional<bool> remove = canvas->pointRowAt(docPos))
        v.push_back({QString(), *remove ? tr("Supprimer le point d'ancrage") : tr("Ajouter un point d'ancrage"), [canvas, docPos] { canvas->editPointAt(docPos); }}), v.push_back({});
    v.push_back({QStringLiteral("layer.vectorMask.currentPath"), tr("Créer un masque vectoriel")});
    v.push_back({QString(), tr("Supprimer le tracé"), [this] { pathAction(PathsPanel::Action::Delete, false); }, s->activePath() >= 0});
    v.push_back({});
    v.push_back({QStringLiteral("edit.defineCustomShape"), {}});
    v.push_back({});
    v.push_back({QString(), tr("Créer une sélection…"), [this] { pathAction(PathsPanel::Action::Selection, true); }, has});
    v.push_back({QStringLiteral("view.newGuidesFromShape"), {}});
    const std::vector<int> subs = tool == Tool::PathSelection ? canvas->selectedComponents() : std::vector<int>();
    const bool one = subs.size() == 1;
    v.push_back({QString(), subs.empty() ? tr("Remplir le tracé…") : one ? tr("Remplir le sous-tracé…") : tr("Remplir les sous-tracés…"),
                 [this, subs] { pathAction(PathsPanel::Action::Fill, true, subs); }, has && pixels});
    v.push_back({QString(), subs.empty() ? tr("Contourner le tracé…") : one ? tr("Contourner le sous-tracé…") : tr("Contourner les sous-tracés…"),
                 [this, subs] { pathAction(PathsPanel::Action::Stroke, true, subs); }, has && pixels});
    v.push_back({});
    // Tracé de détourage… : sur un tracé enregistré, ou avec la Sélection de tracé (PhotoCraft)
    const bool saved = s->activePath() >= 0 && !s->paths()[static_cast<size_t>(s->activePath())].work;
    const bool anySaved = std::any_of(s->paths().begin(), s->paths().end(), [](const img::NamedPath& p) { return !p.work; });
    v.push_back({QString(), tr("Tracé de détourage…"), [this] { pathAction(PathsPanel::Action::Clipping, true); }, anySaved && (saved || tool == Tool::PathSelection)});
    v.push_back({});
    // Le calque de forme se transforme avec son tracé ; le tracé de travail ou enregistré choisi, seul
    v.push_back({QString(), path ? tr("Transformation libre du tracé") : tr("Transformation manuelle"),
                 [this, canvas, s] {
                     if (s->activePath() >= 0) canvas->beginTransform(CanvasWidget::TransformMode::Free, false, true);
                     else commands_[QStringLiteral("edit.freeTransform")]->trigger();
                 },
                 has && ((s->activePath() == Session::kLayerPath && l->shape && commands_[QStringLiteral("edit.freeTransform")]->isEnabled()) ||
                         (s->activePath() >= 0 && !s->isTransforming()))});
    v.push_back({});
    addShapeRows(v);
    // Symétrie de peinture d'après le tracé (PhotoCraft PEN_MENU)
    v.push_back({});
    const bool source = s->isSymmetryPath(s->activePath());
    v.push_back({QString(), tr("Créer un tracé de symétrie"), [this] { pathAction(PathsPanel::Action::Symmetry, false); }, has && !source});
    v.push_back({QString(), tr("Désactiver le tracé de symétrie"), [this] { chooseSymmetry(-1); }, s->symmetry().has_value()});
    return v;
}

// Menu du clic droit des outils Trait, Ellipse, Rectangle, Triangle, Polygone et Étoile : en mode Forme sur un calque de pixels
// ou de forme, et pour trois d'entre eux en mode Tracé sur le tracé de travail
std::vector<MainWindow::ContextItem> MainWindow::shapeContextItems(QPointF docPos)
{
    CanvasWidget* canvas = currentCanvas();
    Session* s = canvas->session();
    const img::Layer* l = s->doc().activeLayer();
    const Tool tool = tools_.tool;
    if (!l) return {};
    const bool pixels = l->hasPixels() && !l->text && !l->shape && !l->group;
    const int active = s->activePath();
    const bool asPath = tools_.shape.mode == ToolState::ShapeMode::Path;
    if (tools_.shape.mode == ToolState::ShapeMode::Shape) {
        if (!pixels && !l->shape) return {};
        if (tool == Tool::Rectangle && canvas->shapeLayerAt(docPos) >= 0) return {};
        // L'Ellipse : pas de menu sur un calque de pixels quand un tracé est actif ou en cours (PhotoCraft)
        if (tool == Tool::EllipseShape && pixels && (s->pathAt(active) || canvas->penSubpath() >= 0)) return {};
    } else if (!asPath || !pixels || active < 0 || !s->paths()[static_cast<size_t>(active)].work || tool == Tool::Line || tool == Tool::Star || tool == Tool::EllipseShape) {
        return {};
    }
    const img::Path* path = s->pathAt(active);
    const bool has = path && !path->empty(), polygonPath = asPath && tool == Tool::Polygon;
    std::vector<ContextItem> v;
    const auto cmd = [&](const char* id, const QString& label = QString()) { v.push_back({QLatin1String(id), label}); };
    const auto sep = [&] { v.push_back({}); };
    if (polygonPath) v.push_back({QString(), commands_[QStringLiteral("edit.defineCustomShape")]->text(), {}, false});
    else cmd("edit.defineCustomShape");
    sep();
    cmd("layer.layerStyle.blendingOptions");
    sep();
    v.push_back({QString(), tr("Créer une sélection…"), [this] { pathAction(PathsPanel::Action::Selection, true); }, has});
    cmd("view.newGuidesFromShape");
    v.push_back({QString(), polygonPath ? tr("Remplir le sous-tracé…") : tr("Remplir le tracé…"), [this] { pathAction(PathsPanel::Action::Fill, true); }, has && pixels && !polygonPath});
    v.push_back({QString(), polygonPath ? tr("Contourner le sous-tracé…") : tr("Contourner le tracé…"), [this] { pathAction(PathsPanel::Action::Stroke, true); }, has && pixels && !polygonPath});
    sep();
    cmd("layer.rasterize.layer", tr("Pixelliser le calque"));
    cmd("layer.rasterize.layerStyle", tr("Pixelliser le style de calque"));
    cmd("layer.rasterize.vectorMask", tr("Pixelliser le masque vectoriel"));
    sep();
    if (path && !l->shape) v.push_back({QString(), tr("Transformation libre du tracé"), {}, false});
    else cmd("edit.freeTransform", path ? tr("Transformation libre du tracé") : QString());
    sep();
    addShapeRows(v);
    return v;
}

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
    // Déformation de la marionnette (PhotoCraft #16734). Le clic droit sur une épingle
    // du groupe le garde. Seule la suppression porte sur tout le groupe.
    if (canvas->isPuppetWarping()) {
        const auto& p = *tools_.transform.puppet;
        const auto& pins = p.warp.pins;
        const int hit = canvas->puppetPinAt(canvas->fromDoc(docPos));
        if (hit < 0 && !canvas->puppetRestPoint(docPos)) return {};
        const auto pin = hit < 0 ? std::nullopt : std::optional{pins[size_t(hit)]};
        const auto row = [&](const QString& name, std::function<void()> run, bool enabled = true) {
            v.push_back({{}, name, [this, canvas, hit, pin, run = std::move(run)] {
                // Une annulation ou un changement de document peut avoir invalidé la cible pendant le menu.
                if (currentCanvas() != canvas || !canvas->isPuppetWarping()) return;
                const auto& now = tools_.transform.puppet->warp.pins;
                if (pin && (size_t(hit) >= now.size() || now[size_t(hit)] != *pin)) return;
                run();
            }, enabled});
        };
        if (pin) {
            if (std::find(p.selected.begin(), p.selected.end(), hit) == p.selected.end()) canvas->puppetSelect({hit});
            const auto change = [this, canvas, hit](auto apply) {
                return [this, canvas, hit, apply] {
                    const auto& current = *tools_.transform.puppet;
                    auto edited = current.warp.pins;
                    apply(edited[size_t(hit)]);
                    canvas->puppetSetPins(std::move(edited), current.selected);
                };
            };
            row(tr("Supprimer l'épingle"), [canvas] { canvas->puppetRemoveSelected(); });
            row(tr("Rotation automatique"), change([](auto& target) { target.rotate.reset(); }), pin->rotate.has_value());
            row(tr("Réinitialiser la profondeur"), change([](auto& target) { target.depth = 0; }));
            sep();
            row(tr("Avancer l'épingle"), change([](auto& target) { ++target.depth; }));
            row(tr("Reculer l'épingle"), change([](auto& target) { --target.depth; }));
        } else {
            row(tr("Ajouter une épingle"), [canvas, docPos] { canvas->puppetAddPin(docPos); });
        }
        sep();
        row(tr("Supprimer toutes les épingles"), [canvas] { canvas->puppetRemoveAll(); }, !pins.empty());
        row(tr("Sélectionner toutes les épingles"), [canvas] { canvas->puppetSelectAll(); }, pins.size() > 1);
        row(p.showMesh ? tr("Masquer le maillage") : tr("Afficher le maillage"), [this] { command(QStringLiteral("view.show.mesh"))->trigger(); });
        return v;
    }
    if (canvas->isEditingText()) return textContextItems(canvas, docPos);
    if (tool == Tool::Type || tool == Tool::VerticalType)
        if (const int i = canvas->textLayerUnder(docPos); i >= 0) return textLayerContextItems(canvas, i);
    if (canvas->isTransforming()) {
        // Transformation en cours (PhotoCraft #16728, #16732) : les entrées du menu mesuré, dans ses groupes ; aucune
        // n'est cochée. Un objet dynamique incorporé a le menu du placement, qui commence par Placer et Annuler.
        const img::Layer& l = s->floatingLayer();
        const bool placement = l.smart && l.smart->linkedPath.empty() && !s->transformingOutline() && !s->transformingMany();
        const bool warp = tools_.transform.warp.has_value();
        const auto greyed = [&](const char* id) { v.push_back({QString(), commands_[QLatin1String(id)]->text(), {}, false}); };
        const auto rotations = [&] {
            for (const auto& [id, label] : {std::pair{"edit.transform.rotate180", tr("Rotation de 180°")}, std::pair{"edit.transform.rotate90Cw", tr("Rotation de 90° horaire")},
                                             std::pair{"edit.transform.rotate90Ccw", tr("Rotation de 90° antihoraire")}})
                v.push_back({QString(), label, [this, id] { commands_[QLatin1String(id)]->trigger(); }, commands_.contains(QLatin1String(id))});
        };
        const auto warps = [&] {
            cmd("edit.transform.warp", tr("Déformation"));
            for (const char* id : {"edit.transform.splitWarpHorizontally", "edit.transform.splitWarpVertically", "edit.transform.splitWarpCrosswise", "edit.transform.removeWarpSplit"})
                if (warp) cmd(id);
                else greyed(id);
            sep();
            v.push_back({QString(), tr("Convertir le point d'ancrage de la déformation"), {}, false});
            sep();
            v.push_back({QString(), tr("Afficher/masquer les repères"), {}, false});
            sep();
        };
        if (placement) {
            v.push_back({QString(), tr("Placer"), [canvas] { canvas->commitTransform(); }});
            v.push_back({QString(), tr("Annuler"), [canvas] { canvas->cancelTransform(); }});
            sep();
            cmd("edit.transform.scale", tr("Homothétie"));
            cmd("edit.transform.rotate", tr("Rotation"));
            cmd("edit.transform.skew", tr("Inclinaison"));
            cmd("edit.transform.perspective", tr("Perspective"));
            cmd("edit.transform.distort", tr("Torsion"));
            sep();
            v.push_back({QString(), tr("Faire pivoter l'objet"), {}, false});
            sep();
            rotations();
            sep();
            warps();
        } else {
            cmd("edit.freeTransform", l.shape ? tr("Transformation libre du tracé") : tr("Transformation manuelle"));
            sep();
            cmd("edit.transform.scale", tr("Homothétie"));
            cmd("edit.transform.rotate", tr("Rotation"));
            cmd("edit.transform.skew", tr("Inclinaison"));
            cmd("edit.transform.distort", tr("Torsion"));
            cmd("edit.transform.perspective", tr("Perspective"));
            sep();
            warps();
            // Échelle basée sur le contenu et Déformation de la marionnette ne se choisissent pas pendant la transformation
            greyed("edit.contentAwareScale");
            greyed("edit.puppetWarp");
            sep();
            v.push_back({QString(), tr("Faire pivoter l'objet"), {}, false});
            sep();
            rotations();
            sep();
        }
        cmd("edit.transform.flipHorizontal", tr("Symétrie axe horizontal"));
        cmd("edit.transform.flipVertical", tr("Symétrie axe vertical"));
        return v;
    }
    if (pasteboardMenuAt(docPos)) {
        if (tool == Tool::Move) {
            const bool bar = commands_[QStringLiteral("window.panel.contextualTaskBar")]->isChecked();
            cmd("window.panel.contextualTaskBar", bar ? tr("Masquer la barre des tâches contextuelle") : tr("Afficher la barre des tâches contextuelle"));
            sep();
        }
        const size_t slot = static_cast<size_t>(pasteboardSlot(s));
        const QString names[6] = {tr("Par défaut"), tr("Noir"), tr("Gris foncé"), tr("Gris moyen"), tr("Gris clair"), tr("Personnalisée")};
        for (int i = 0; i < 6; ++i) v.push_back({QString(), names[i], [this, i] { setPasteboardChoice(i); }, true, prefs_.pasteboard[slot] == i ? 1 : 0});
        v.push_back({QString(), tr("Choisir une couleur personnalisée…"), [this, slot] {
                         const QColor c = ColorPickerDialog::getColor(prefs_.pasteboardCustom[slot], this, tr("Sélecteur de couleurs (couleur de la zone de travail)"));
                         if (!c.isValid()) return;
                         prefs_.pasteboardCustom[slot] = c;
                         setPasteboardChoice(5);
                     }});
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
        v.push_back({QString(), tr("Ouvrir l'annotation"), [this, s, note] {
                         s->selectNote(note);
                         showPanel(QStringLiteral("notes"));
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
    if (ToolState::pathTool(tool)) return pathContextItems(docPos);
    switch (tool) {
    case Tool::Line: case Tool::EllipseShape: case Tool::Rectangle: case Tool::Triangle: case Tool::Polygon: case Tool::Star: return shapeContextItems(docPos);
    case Tool::RectMarquee: case Tool::EllipseMarquee: case Tool::SingleRowMarquee: case Tool::SingleColumnMarquee:
    case Tool::Lasso: case Tool::PolygonLasso: case Tool::MagneticLasso: case Tool::ObjectSelection: case Tool::QuickSelection:
    case Tool::MagicWand: case Tool::SelectionBrush: case Tool::Type: {
        if (d.selection().empty() && tool == Tool::Type) { // hors d'un texte : le menu du calque
            cmd("layer.layerStyle.blendingOptions");
            sep();
            cmd("layer.duplicate");
            cmd("layer.delete", tr("Supprimer le calque"));
            cmd("layer.new.groupFromLayers");
            sep();
            cmd("layer.smartObjects.convertToSmartObject");
            cmd("layer.smartObjects.convertToLayers");
            sep();
            cmd("layer.rasterize.layer", tr("Pixelliser le calque"));
            cmd("layer.rasterize.layerStyle", tr("Pixelliser le style de calque"));
            sep();
            cmd("edit.freeTransform");
            sep();
            cmd("select.colorRange");
            cmd("select.loadSelection");
            cmd("select.reselect");
            return v;
        }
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
        if (tool == Tool::Type && d.activeLayer() && d.activeLayer()->text) v.push_back({QString(), tr("Transformation manuelle"), {}, false}); // grisée, comme dans PhotoCraft
        else cmd("edit.freeTransform");
        cmd("select.transformSelection");
        sep();
        cmd("edit.fill");
        cmd("edit.stroke");
        cmd("edit.contentAwareFill");
        cmd("edit.generativeFill");
        cmd("edit.deleteAndFillSelection");
        sep();
        cmd("filter.lastFilter");
        cmd("edit.fade");
        // Rectangles, ellipses et lassos : ce que grisent les Couleurs indexées et le Bitmap (PhotoCraft #19572, #17084)
        if (const img::ColorMode mode = d.color.format.mode; (tools_.marquee() || tools_.lasso() || tool == Tool::MagneticLasso) &&
                                                             (mode == img::ColorMode::Indexed || mode == img::ColorMode::Bitmap))
            for (ContextItem& it : v)
                for (const char* id : {"select.selectAndMask", "layer.new.layerViaCopy", "layer.new.layerViaCut", "layer.new.layer", "edit.contentAwareFill",
                                       "edit.generativeFill", "filter.lastFilter", mode == img::ColorMode::Bitmap ? "edit.freeTransform" : "edit.generativeFill"})
                    if (it.id == QLatin1String(id)) it.enabled = false;
        return v;
    }
    case Tool::Move: { // les calques qui ont un pixel sous le pointeur, du haut vers le bas
        const int x = static_cast<int>(std::floor(docPos.x())), y = static_cast<int>(std::floor(docPos.y()));
        for (int k = d.layerCount() - 1; k >= 0; --k) {
            const img::Layer& l = d.layer(k);
            if (l.group || !d.shown(k)) continue;
            if (l.pixelAt(x, y).a == 0 && !l.background) continue;
            v.push_back({QString(), QString::fromStdString(l.name), [s, k] { s->setActiveLayer(k); }, true, d.activeOrNone() == k ? 1 : 0});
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
    v.push_back({QStringLiteral("window.arrange.consolidateAllToTabs"), QString(), {}, tabs_->count() > 1});
    v.push_back({});
    cmd("file.new", tr("Nouveau document"));
    cmd("file.open", tr("Ouvrir un document"));
    CanvasWidget* c = currentCanvas();
    const QString path = c ? c->session()->path() : QString();
    v.push_back({QString(), tr("Afficher dans le gestionnaire de fichiers"),
                 [path] { QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath())); }, !path.isEmpty()});
    return v;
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
                    file = QStringLiteral("%1_%2%3").arg(info.completeBaseName()).arg(n).arg(info.suffix().isEmpty() ? QString() : QLatin1Char('.') + info.suffix());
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

std::vector<SearchEntry> MainWindow::searchEntries()
{
    updateActions();
    std::vector<SearchEntry> out;
    QSet<QString> seen;
    for (const MenuEntry& m : menusForRun(legacyUndo_)) {
        const QString id = QLatin1String(m.id);
        if (id == QLatin1String("---") || id == QLatin1String("edit.search") || m.hidden() || seen.contains(id)) continue;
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
            e.shortcut = toolBindings(t).join(QStringLiteral(" · "));
            e.icon = icons::get(QString::fromLatin1(info.icon));
            e.enabled = info.done;
            e.run = [this, t] { setTool(t); };
            out.push_back(std::move(e));
        }
    return out;
}

void MainWindow::openPreferences(int page)
{
    // Tracé : les Options de tracé de l'engrenage, un seul réglage (PhotoCraft #18995)
    prefs_.pathColor = tools_.pathColor;
    prefs_.pathWidth = tools_.pathThickness;
    Preferences p = prefs_;
    const bool accepted = askPreferences(this, p, page, [this](bool on) { area_->setLargeTabs(on); });
    area_->setLargeTabs((accepted ? p : prefs_).largeTabs);
    prefs_.resetOnQuit = p.resetOnQuit; // confirmé dans sa propre boîte, même si celle-ci est annulée
    if (!accepted || p == prefs_) return;
    if (p.pathColor != prefs_.pathColor || p.pathWidth != prefs_.pathWidth) {
        tools_.pathColor = p.pathColor;
        tools_.pathThickness = p.pathWidth;
        optionsBar_->refresh();
        if (CanvasWidget* c = currentCanvas()) c->update();
    }
    if (p.useGpu != prefs_.useGpu)
        QMessageBox::information(this, tr("Préférences"), tr("Le changement de processeur graphique prendra effet au prochain lancement d'Imagine."));
    if (p.crashReports != diagnostics::enabled()) {
        if (!p.crashReports) diagnostics::stop();
        else if (diagnostics::start()) {
            diagnostics::graphicsReady();
            diagnostics::record("diagnostic.enabled", currentSession(), &tools_);
        } else {
            p.crashReports = false;
            QMessageBox::warning(this, tr("Diagnostic"), tr("Impossible de démarrer le journal de diagnostic. Vérifiez les droits d’écriture et l’espace disponible."));
        }
    }
    prefs_ = p;
    prefs_.save();
    applyPreferences();
    if (tools_.textUnits.kind != prefs_.typeUnit) {
        syncTextOptions();
        updateTaskBar();
    }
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
    updateGalleryMenus();
    if (area_) area_->setLargeTabs(prefs_.largeTabs);
    applyPasteboards();
    if (propertiesPanel_) propertiesPanel_->setRulerUnit(prefs_.rulerUnit);
    if (histogramPanel_) histogramPanel_->setCacheLevels(prefs_.cacheLevels);
    img::History::defaultLimit = prefs_.historyStates;
    for (int i = 0; i < tabs_->count(); ++i)
        if (auto* c = canvasAt(i)) c->session()->setHistoryLimit(prefs_.historyStates);
    if (const Checkerboard checker = Checkerboard::from(prefs_); !(checker == Checkerboard::current)) {
        Checkerboard::current = checker;
        for (int i = 0; i < tabs_->count(); ++i)
            if (auto* c = canvasAt(i)) c->refreshChecker();
        if (layersPanel_) layersPanel_->refresh();
    }
    LayersPanel::rolloverColor = prefs_.hoverPanelColor;
    if (ToolBox::richTooltips != prefs_.richTooltipsOn()) {
        ToolBox::richTooltips = prefs_.richTooltipsOn();
        toolBox_->refreshTips();
    }
    for (int i = 0; i < tabs_->count(); ++i)
        if (auto* c = canvasAt(i)) c->setViewColor(gamutLook(c->viewColor()));
    if (!prefs_.springTools) {
        heldTool_.reset();
        dropOtherToolPreset();
    }
    tools_.wheelZooms = prefs_.wheelZooms;
    toolBox_->shiftKeyForSwitch = prefs_.shiftKeyForTools;
    tools_.animatedZoom = prefs_.animatedZoom;
    tools_.zoomResizesWindows = prefs_.zoomResizesWindows;
    tools_.zoomClickedToCenter = prefs_.zoomClickedToCenter;
    tools_.textPrefs = {prefs_.textAutoSize, prefs_.textEscCommits, prefs_.textPlaceholder, prefs_.textAlternates, prefs_.textSpelling,
                        prefs_.textAutoLists};
    for (int i = 0; i < tabs_->count(); ++i)
        if (auto* canvas = canvasAt(i)) canvas->refreshSpelling();
    tools_.createNewLayerWhenBrushing = prefs_.createNewLayerWhenBrushing;
    tools_.imageInterpolation = prefs_.interpolation();
    tools_.followInterpolation();
    tools_.arrowsRotateTip = prefs_.arrowsRotateTip;
    tools_.showReferencePoint = prefs_.showReferencePoint;
    tools_.bundleNudges = prefs_.bundleNudges;
    tools_.nudgeBundlePauseMs = prefs_.nudgeBundlePauseMs;
    loadPlugins(); // dossier supplémentaire changé : les modules sont relus
    for (const IconStrip& s : strips_) s.icons->setAutoCollapse(prefs_.autoCollapseIconPanels);
    if (chromeAltered_) updateChrome(); // « Afficher automatiquement les panneaux masqués »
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
    if (list.size() > prefs_.recentFiles) storeRecent(list.mid(0, prefs_.recentFiles));
    else refreshHome();
    fillRecentMenu();
}

// Les anciens raccourcis des couches ne changent que les touches actives. La boîte et les
// ensembles enregistrés gardent les affectations normales (#14325, #18436).
void MainWindow::updateChannelShortcuts(Session* s)
{
    const auto layout = s ? img::channelKeys(s->doc().color.format, s->editingMask() && s->hasMask(), legacyChannels_)
                          : img::ChannelKeys::Standard;
    if (channelLayout_ == layout) return;
    channelLayout_ = layout;
    channelsPanel_->setShortcutLayout(layout);
    QSettings settings;
    QHash<QString, QStringList> user;
    QSet<QKeySequence> taken;
    for (const auto& group : {QStringLiteral("shortcuts"), QStringLiteral("alternateShortcuts")}) {
        settings.beginGroup(group);
        for (const auto& id : settings.childKeys())
            for (const auto& key : settings.value(id).toStringList()) {
                user[id] << key;
                if (!key.isEmpty()) taken.insert(QKeySequence(key));
            }
        settings.endGroup();
    }
    QHash<QString, QList<QKeySequence>> legacy;
    QSet<QKeySequence> digits;
    if (layout != img::ChannelKeys::Standard) {
        for (int digit = 0; digit <= 9; ++digit)
            for (const bool load : {false, true}) {
                const auto key = digit == 0 ? Qt::Key_QuoteLeft : static_cast<Qt::Key>(Qt::Key_0 + digit);
                const QKeySequence seq(load ? Qt::CTRL | Qt::ALT | key : Qt::CTRL | key);
                digits.insert(seq);
                if (!taken.contains(seq)) legacy[channelCommand(img::channelSlot(layout, digit), load)] << seq;
            }
    }
    const auto apply = [&](const QString& id) {
        auto* action = commands_.value(id);
        const auto primary = primaryKeys_.value(id);
        QList<QKeySequence> keys;
        for (const auto& text : QStringList{primary} + alternateKeys_.value(id)) {
            const QKeySequence seq(text);
            if (!seq.isEmpty() && (user.value(id).contains(text) || (!digits.contains(seq) && !taken.contains(seq)))) keys << seq;
        }
        // Une touche supprimée reste supprimée, même après un changement de mode du document.
        if (!primary.isEmpty() || !settings.contains(QStringLiteral("shortcuts/") + id)) keys += legacy.value(id);
        action->setShortcuts(keys);
        if (id == "view.actualPixels") {
            QString caption = labels_.value(id);
            if (!primary.isEmpty() && action->shortcut() != QKeySequence(primary))
                caption += QLatin1Char('\t') + QKeySequence(primary).toString(QKeySequence::NativeText);
            action->setText(caption);
        }
    };
    apply(QStringLiteral("view.actualPixels"));
    for (int slot = 2; slot <= 11; ++slot)
        for (const bool load : {false, true}) apply(channelCommand(slot, load));
}

void MainWindow::setCommandKeys(const QString& id, const QString& keys, const QStringList& alternates)
{
    QAction* a = commands_.value(id);
    if (!a) return;
    QList<QKeySequence> shortcuts;
    if (!keys.isEmpty()) shortcuts << QKeySequence(keys);
    primaryKeys_[id] = keys;
    auto& other = alternateKeys_[id];
    other.clear();
    for (const auto& text : alternates) {
        const auto key = QKeySequence::fromString(text, QKeySequence::PortableText);
        if (key.count() != 1 || key[0].key() == Qt::Key_unknown || shortcuts.contains(key)) continue;
        shortcuts << key;
        other << key.toString(QKeySequence::PortableText);
        if (other.size() == maxShortcutAlternates) break;
    }
    const QString label = labels_.value(id, a->text().section(QLatin1Char('\t'), 0, 0));
    if (done_.contains(id)) {
        a->setText(label);
        a->setShortcuts(shortcuts);
    } else {
        // Commande pas encore faite : son raccourci est montré mais pas actif, la touche reste libre.
        a->setText(keys.isEmpty() ? label : label + QLatin1Char('\t') + QKeySequence(keys).toString(QKeySequence::NativeText));
    }
}

void MainWindow::updateZoomVariants()
{
    // Les accords déjà pris par une commande
    QSet<QKeyCombination> taken;
    for (QAction* a : std::as_const(commands_))
        for (const QKeySequence& k : a->shortcuts())
            if (k.count() == 1) taken.insert(k[0]);
    for (const bool in : {true, false}) {
        QAction*& variant = zoomVariants_[in ? 0 : 1];
        if (!variant) {
            variant = new QAction(this);
            variant->setObjectName(in ? QStringLiteral("zoomInInverted") : QStringLiteral("zoomOutInverted"));
            addAction(variant);
            connect(variant, &QAction::triggered, this, [this, in] {
                if (CanvasWidget* c = currentCanvas()) {
                    c->zoomStep(in);
                    if (!tools_.zoomResizesWindows) fitWindowToZoom(c);
                }
            });
        }
        QList<QKeySequence> keys;
        const QAction* command = commands_.value(in ? QStringLiteral("view.zoomIn") : QStringLiteral("view.zoomOut"));
        for (const QKeySequence& k : command ? command->shortcuts() : QList<QKeySequence>()) {
            if (k.count() != 1) continue;
            const Qt::KeyboardModifiers mods = k[0].keyboardModifiers();
            if (!(mods & Qt::ControlModifier) || (mods & Qt::AltModifier)) continue;
            std::vector<Qt::Key> variants{k[0].key()};
            if (k[0].key() == Qt::Key_Equal) variants.push_back(Qt::Key_Plus); // la même touche
            else if (k[0].key() == Qt::Key_Plus) variants.push_back(Qt::Key_Equal);
            for (const Qt::Key key : variants) {
                const QKeyCombination chord(mods | Qt::AltModifier, key);
                if (!taken.contains(chord) && !keys.contains(QKeySequence(chord))) keys << QKeySequence(chord);
            }
        }
        variant->setShortcuts(keys);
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

// Commandes du menu du panneau Calques, dans tous ses états (PhotoCraft, layers_panel_ui::shortcut_rows) : la boîte
// Raccourcis clavier les range dans « Menus des panneaux »
static const QStringList& layersPanelCommands()
{
    static const QStringList ids = {
        QStringLiteral("layer.new.layerFromBackground"), QStringLiteral("layer.new.layer"), QStringLiteral("layer.new.group"),
        QStringLiteral("layer.duplicate"), QStringLiteral("layer.new.groupFromLayers"), QStringLiteral("layer.ungroupLayers"),
        QStringLiteral("layer.quickExportAsPng"), QStringLiteral("layer.exportAs"), QStringLiteral("layer.mergeLayers"),
        QStringLiteral("layer.new.artboardFromLayers"), QStringLiteral("layer.mergeVisible"), QStringLiteral("layer.flattenImage"),
        QStringLiteral("layer.createClippingMask"), QStringLiteral("layer.lockLayers"), QStringLiteral("layer.renameLayer"),
        QStringLiteral("layer.hideLayers"), QStringLiteral("layer.blendIntoScene"), QStringLiteral("layer.new.artboard")};
    return ids;
}

std::vector<ShortcutEntry> MainWindow::shortcutEntries() const
{
    std::vector<ShortcutEntry> entries;
    for (const MenuEntry& e : menusForRun(legacyUndo_)) {
        if (qstrcmp(e.label(), "---") == 0) continue;
        const QString id = QLatin1String(e.id);
        QAction* a = commands_.value(id);
        if (!a) continue;
        const QString keys = primaryKeys_.value(id);
        entries.push_back({id, e.path(), labels_.value(id), defaultKeys_.value(id), keys, a->property(ColorMenu::kHidden).toBool(),
                           a->property(ColorMenu::kColor).toInt()});
        entries.back().importNames = {QString::fromUtf8(e.labelEn), QString::fromUtf8(e.labelFr)};
        if (legacyUndo_ && id == "edit.toggleLastState") entries.back().importNames << "Toggle Last State" << QStringLiteral("Basculer vers le dernier état");
        entries.back().shortcutOnly = e.hidden();
        entries.back().toolCommand = id.startsWith(QLatin1String("brush.mixer."));
        if (layersPanelCommands().contains(id)) entries.back().panel = tr("Calques");
        for (const PanelCommand& row : panelCommands())
            if (id == QLatin1String(row.id)) entries.back().panel = panelTitle(row.panel);
        entries.back().alternates = alternateKeys_.value(id);
    }
    // Les commandes propres aux menus de panneau
    QSet<QString> listed;
    for (const ShortcutEntry& e : entries) listed.insert(e.id);
    for (const PanelCommand& row : panelCommands()) {
        const QString id = QLatin1String(row.id);
        if (listed.contains(id)) continue;
        const QString title = panelTitle(row.panel);
        ShortcutEntry e{id, QCoreApplication::translate("ShortcutsDialog", "Menus des panneaux") + QLatin1Char('/') + title, labels_.value(id), {}, primaryKeys_.value(id)};
        e.importNames = {QString::fromUtf8(row.text)};
        e.panel = title;
        e.shortcutOnly = e.panelOnly = true;
        e.alternates = alternateKeys_.value(id);
        entries.push_back(e);
    }
    for (const auto& group : toolGroups())
        for (Tool t : group) {
            const char key = toolInfo(t).key;
            ShortcutEntry e{QStringLiteral("tools.select.%1").arg(static_cast<int>(t)), tr("Outils"), toolName(t), key ? QString(QLatin1Char(key)) : QString(), {}};
            e.tool = static_cast<int>(t);
            e.setBindings(toolBindings(t));
            entries.push_back(e);
        }
    QStringList previewKeys;
    for (const auto key : std::as_const(objectPreviewKeys_)) previewKeys << QKeySequence(key).toString(QKeySequence::PortableText);
    ShortcutEntry preview{kPreviewMode, tr("Outils"), tr("Basculer le mode d'aperçu"), kPreviewKey, {}};
    preview.held = true;
    preview.setBindings(previewKeys);
    preview.importNames = {QStringLiteral("Toggle Preview Mode"), QStringLiteral("Basculer le mode d'aperçu")};
    entries.push_back(preview);
    return entries;
}

void MainWindow::offerPhotoshopShortcuts(const std::function<kys::LiveSet()>& find)
{
    QSettings settings;
    const auto key = QStringLiteral("dialogs/photoshopShortcuts");
    if (settings.contains(key)) return;
    const auto live = find();
    if (live.path.isEmpty()) return;
    const auto remember = [&](bool imported) {
        settings.setValue(key, QVariantMap{{QStringLiteral("source"), live.path}, {QStringLiteral("imported"), imported}});
    };
    if (!live.set.error.isEmpty()) {
        remember(false);
        statusBar()->showMessage(live.set.error, 8000);
        return;
    }
    auto entries = shortcutEntries();
    // Une personnalisation existante, même sur une touche secondaire, reste prioritaire.
    if (std::ranges::any_of(entries, [](const auto& e) { return e.bindings() != e.defaultBindings(); })) {
        remember(false);
        return;
    }
    const auto plan = kys::plan(live.set, entries);
    if (plan.changes.isEmpty()) {
        remember(false);
        return;
    }

    QDialog prompt(this);
    prompt.setObjectName(QStringLiteral("shortcutOffer"));
    prompt.setWindowTitle(tr("Importer les raccourcis clavier ?"));
    auto* layout = new QVBoxLayout(&prompt);
    const auto changes = plan.changes.size() == 1 ? tr("Le raccourci d’une commande changera.")
                                                 : tr("Les raccourcis de %1 commandes changeront.").arg(plan.changes.size());
    auto* question = new QLabel(tr("Voulez-vous importer l’ensemble de raccourcis Photoshop « %1 » ?").arg(live.set.name) + u' ' + changes);
    question->setTextFormat(Qt::PlainText);
    question->setWordWrap(true);
    question->setToolTip(live.path);
    layout->addWidget(question);
    auto* hint = new QLabel(tr("Pour annuler cet import, choisissez Édition › Raccourcis clavier › Tout réinitialiser."));
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto* buttons = new QDialogButtonBox;
    auto* yes = buttons->addButton(QObject::tr("Importer"), QDialogButtonBox::AcceptRole);
    auto* no = buttons->addButton(tr("Ne pas importer"), QDialogButtonBox::RejectRole);
    yes->setObjectName(QStringLiteral("shortcutOfferImport"));
    no->setObjectName(QStringLiteral("shortcutOfferSkip"));
    yes->setDefault(true);
    layout->addWidget(buttons);
    prompt.resize(430, prompt.sizeHint().height());
    connect(yes, &QPushButton::clicked, &prompt, &QDialog::accept);
    // Fermer la fenêtre sans répondre laisse la proposition pour le démarrage suivant.
    const auto decline = [&] { prompt.done(QMessageBox::No); };
    connect(no, &QPushButton::clicked, &prompt, decline);
    connect(new QShortcut(QKeySequence(Qt::Key_Escape), &prompt), &QShortcut::activated, &prompt, decline);
    const int answer = prompt.exec();
    if (answer == QDialog::Rejected) return;
    remember(answer == QDialog::Accepted);
    if (answer != QDialog::Accepted) return;
    plan.apply(entries);
    applyShortcutKeys(entries);
    const auto message = tr("Raccourcis clavier de « %1 » importés.").arg(live.set.name);
    statusBar()->showMessage(plan.notices.empty() ? message : message + tr(" Touches ou commandes ignorées (%1).").arg(plan.notices.size()), 8000);
}

void MainWindow::editShortcuts(int tab, const kys::Set* incoming)
{
    QSettings settings;
    PanelMenuRows panelMenus;
    panelMenus.shown = menusKind_;
    {
        const QStringList hidden = settings.value(QStringLiteral("menus/hidden")).toStringList();
        const QVariantMap colors = settings.value(QStringLiteral("menus/colors")).toMap();
        for (const PanelCommand& row : panelCommands()) {
            const QString id = row.menuId();
            QString path = panelTitle(row.panel);
            if (QLatin1String(row.id).startsWith(QLatin1String("type.openType."))) path += QStringLiteral("/OpenType");
            panelMenus.rows.push_back({id, path, row.context ? row.label() : labels_.value(QLatin1String(row.id)), {}, {}, hidden.contains(id), colors.value(id, 0).toInt()});
        }
        for (const QString& command : layersPanelCommands()) {
            const QString id = QStringLiteral("panel:layers/") + command;
            panelMenus.rows.push_back({id, tr("Calques"), labels_.value(command), {}, {}, hidden.contains(id), colors.value(id, 0).toInt()});
        }
        // Les panneaux dans l'ordre alphabétique (PhotoCraft)
        std::ranges::stable_sort(panelMenus.rows, [](const ShortcutEntry& a, const ShortcutEntry& b) { return QString::localeAwareCompare(a.path.section(u'/', 0, 0), b.path.section(u'/', 0, 0)) < 0; });
    }
    const auto result = askShortcuts(this, shortcutEntries(), tab, shortcutCategory_, incoming, legacyUndo_, &panelMenus);
    menusKind_ = panelMenus.shown;
    if (!result) return;
    // Onglet Menus : seules les commandes masquées et colorées sont enregistrées
    QStringList hidden;
    QVariantMap colors;
    for (const auto* list : {&*result, &std::as_const(panelMenus.rows)})
        for (const ShortcutEntry& e : *list) {
            if (e.hidden && !hidden.contains(e.id)) hidden << e.id;
            if (e.color > 0) colors.insert(e.id, e.color);
        }
    if (hidden.isEmpty()) settings.remove(QStringLiteral("menus/hidden"));
    else settings.setValue(QStringLiteral("menus/hidden"), hidden);
    if (colors.isEmpty()) settings.remove(QStringLiteral("menus/colors"));
    else settings.setValue(QStringLiteral("menus/colors"), colors);
    applyMenuCustomization();
    applyShortcutKeys(*result);
}

void MainWindow::applyShortcutKeys(const std::vector<ShortcutEntry>& entries)
{
    std::map<Tool, QStringList> letters;
    for (const ShortcutEntry& e : entries)
        if (e.tool >= 0) letters[static_cast<Tool>(e.tool)] = e.bindings();
    setToolBindings(letters);
    QSettings settings;
    for (const ShortcutEntry& e : entries) {
        if (e.tool >= 0) continue;
        if (e.id == kPreviewMode) setObjectPreviewKeys(e.bindings());
        else setCommandKeys(e.id, e.keys, e.alternates);
        const auto path = QStringLiteral("alternateShortcuts/") + e.id;
        if (e.alternates == defaultAlternateKeys(e.id)) settings.remove(path);
        else settings.setValue(path, e.alternates);
        // Seuls les raccourcis différents de ceux de Photoshop sont enregistrés
        if (e.keys == QKeySequence(e.defaults).toString(QKeySequence::PortableText)) settings.remove(QStringLiteral("shortcuts/") + e.id);
        else settings.setValue(QStringLiteral("shortcuts/") + e.id, e.keys);
    }
    legacyChannels_ = settings.value(QStringLiteral("prefs/useLegacyChannelShortcuts")).toBool();
    channelLayout_.reset();
    updateActions();
    updateZoomVariants();
    setToolbarLayout(toolBox_->toolbarLayout()); // les lettres des outils, leurs menus et leurs info-bulles
}

void MainWindow::setRulerUnit(int unit)
{
    prefs_.rulerUnit = std::clamp(unit, 0, 6);
    prefs_.save();
    applyExtras();
}

void MainWindow::addRulerUnits(QMenu* menu)
{
    const QStringList names = Preferences::unitNames();
    for (int i = 0; i < names.size(); ++i) {
        QAction* a = menu->addAction(names[i], this, [this, i] { setRulerUnit(i); });
        a->setCheckable(true);
        a->setChecked(i == prefs_.rulerUnit);
    }
}

void MainWindow::rulerChanged()
{
    updateInfoMeasure();
    CanvasWidget* c = currentCanvas();
    commands_[QStringLiteral("image.analysis.recordMeasurements")]->setEnabled(canRecordMeasurements());
    if (!c || !c->ruler()) {
        optionsBar_->setRuler({});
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
    const img::Document& doc = c->session()->doc();
    const auto fixed = [](double v, int decimals) {
        const QString t = QString::number(v, 'f', decimals);
        return t.toDouble() == 0 ? QString::number(0.0, 'f', decimals) : t; // pas de « -0 »
    };
    const auto degrees = [&](double v) { return fixed(v, 1) + QChar(0xB0); };
    if (optionsBar_->rulerUsesScale()) {
        const double f = doc.scale.factor();
        const QString unit = QLatin1Char(' ') + QString::fromStdString(doc.scale.units);
        const auto scaled = [&](double v) { return fixed(v * f, 2) + unit; };
        optionsBar_->setRuler({scaled(r.start.x()), scaled(r.start.y()), scaled(dx), scaled(dy), degrees(angle), scaled(std::hypot(dx, dy)), l2 ? scaled(*l2) : QString()});
        return;
    }
    // Sinon dans l'unité des règles ; en pixels quand elles sont cachées
    static const char* const suffixes[7] = {" px", " in", " cm", " mm", " pt", " pc", " %"};
    const int u = viewExtras_.rulers ? prefs_.rulerUnit : 0;
    const auto along = [&](double v, double extent) { return fixed(v / Preferences::unitPixels(u, extent, doc.resolution), Preferences::unitDecimals(u)) + QLatin1String(suffixes[u]); };
    // Une longueur en biais n'a pas de pourcentage
    const auto length = [&](double v) {
        return u == 6 ? QString() : fixed(v / Preferences::unitPixels(u, 0, doc.resolution), u == 0 ? 2 : Preferences::unitDecimals(u)) + QLatin1String(suffixes[u]);
    };
    optionsBar_->setRuler({along(r.start.x(), doc.width()), along(r.start.y(), doc.height()), along(dx, doc.width()), along(dy, doc.height()), degrees(angle), length(std::hypot(dx, dy)), l2 ? length(*l2) : QString()});
}

// Les outils Règle et Compteur enregistrent leurs propres mesures, et le Rectangle de sélection la sélection seule :
// rien à enregistrer sans elles (règle de PhotoCraft)
bool MainWindow::canRecordMeasurements() const
{
    CanvasWidget* c = currentCanvas();
    if (!c) return false;
    const Session* s = c->session();
    switch (tools_.tool) {
    case Tool::Ruler: return c->ruler().has_value();
    case Tool::Count: return s->countTotal() > 0;
    case Tool::RectMarquee: return s->doc().hasSelection();
    default: return true;
    }
}

bool MainWindow::recordMeasurements()
{
    Session* s = idleSession();
    if (!s || !canRecordMeasurements()) return false;
    std::optional<img::MeasureSource> source;
    if (tools_.tool == Tool::Ruler) source = img::MeasureSource::Ruler;
    else if (tools_.tool == Tool::Count) source = img::MeasureSource::Count;
    else if (tools_.tool == Tool::RectMarquee) source = img::MeasureSource::Selection;
    std::optional<img::RulerLine> ruler;
    if (CanvasWidget* c = currentCanvas(); c && c->ruler()) {
        const CanvasWidget::Ruler& r = *c->ruler();
        ruler = img::RulerLine{{r.start.x(), r.start.y()}, {r.end.x(), r.end.y()}, {}};
        if (r.protractor) ruler->protractor = img::RulerPoint{r.protractor->x(), r.protractor->y()};
    }
    const std::string error = measureLog_.record(s->doc(), s->title().toStdString(),
                                                 QDateTime::currentDateTime().toString(Qt::ISODate).toStdString(), ruler, source);
    if (!error.empty()) {
        QMessageBox::warning(this, tr("Enregistrer les mesures"), QString::fromStdString(error));
        return false;
    }
    // Comme Photoshop : le panneau Journal des mesures s'ouvre et montre la nouvelle ligne
    if (ads::CDockWidget* d = docks_.value(QStringLiteral("measurementLog")); d && d->isClosed()) showPanel(QStringLiteral("measurementLog"));
    measureLogPanel_->refresh();
    return true;
}

bool MainWindow::exportMeasurements(const QString& path, const std::vector<uint64_t>& ids)
{
    const auto suffix = QFileInfo(path).suffix().toLower();
    const bool tabs = suffix == QStringLiteral("txt") || suffix == QStringLiteral("tsv");
    const std::string text = tabs ? measureLog_.tsv(ids) : measureLog_.csv(ids);
    QSaveFile f(path);
    const auto size = static_cast<qint64>(text.size());
    if (!f.open(QIODevice::WriteOnly) || f.write(text.data(), size) != size || !f.commit()) {
        QMessageBox::warning(this, tr("Exporter les mesures"), tr("Impossible d'écrire « %1 ».").arg(path));
        return false;
    }
    return true;
}

// ---------------------------------------------------------------- menu des panneaux

// Bouton « Menu du panneau » de chaque zone de panneaux (PhotoCraft #19814) : le menu est refait à chaque ouverture
// pour le panneau affiché de la zone.
void MainWindow::installPanelMenu(ads::CDockAreaWidget* area)
{
    auto* button = new QToolButton(area->titleBar());
    button->setObjectName(QStringLiteral("panelMenuButton"));
    button->setText(QStringLiteral("\u2261"));
    button->setAutoRaise(true);
    button->setPopupMode(QToolButton::InstantPopup);
    button->setToolTip(tr("Menu du panneau"));
    button->setStyleSheet(QStringLiteral("QToolButton::menu-indicator { image: none; }"));
    auto* menu = new ColorMenu(QString(), button);
    menu->setObjectName(QStringLiteral("panelMenu"));
    connect(menu, &QMenu::aboutToShow, this, [this, menu, area] {
        menu->clear();
        fillPanelMenu(*menu, area);
        menu->prepare();
    });
    // Fermé, le menu garde ses lignes : leurs touches ne doivent pas disputer celles des commandes
    connect(menu, &QMenu::aboutToHide, this, [menu] {
        for (QAction* a : menu->findChildren<QAction*>()) a->setShortcuts(QList<QKeySequence>());
    });
    button->setMenu(menu);
    ads::CDockAreaTitleBar* bar = area->titleBar();
    bar->insertWidget(bar->indexOf(bar->button(ads::TitleBarButtonClose)), button);
    // Ni la zone des documents ni la colonne des panneaux réduits n'ont ce menu
    const auto sync = [this, area, button] {
        ads::CDockWidget* d = area->currentDockWidget();
        button->setVisible(d && !area->isCentralWidgetArea() && !isIconsDock(d));
    };
    connect(area, &ads::CDockAreaWidget::currentChanged, button, sync);
    sync();
}

QString MainWindow::panelTitle(const char* id) const
{
    const ads::CDockWidget* panel = docks_.value(QLatin1String(id));
    return panel ? panel->windowTitle() : QLatin1String(id);
}

// La touche d'une ligne de menu de panneau : la même ligne, dans l'état actuel du panneau, même caché
void MainWindow::runPanelCommand(const PanelCommand& command)
{
    QMenu menu;
    panelMenuRows(QLatin1String(command.panel), menu);
    if (QAction* a = panelRow(menu, command, {}); a && a->isEnabled()) a->trigger();
}

void MainWindow::fillPanelMenu(QMenu& menu, ads::CDockAreaWidget* area)
{
    ads::CDockWidget* panel = area->currentDockWidget();
    if (!panel) return;
    // Groupe d'onglets : les onglets de la zone dans leur ordre, l'actif coché ; en choisir un l'affiche
    QMenu* group = menu.addMenu(tr("Groupe d'onglets"));
    group->setObjectName(QStringLiteral("panelMenuTabGroup"));
    for (ads::CDockWidget* d : area->openedDockWidgets()) {
        QAction* a = group->addAction(d->windowTitle(), this, [area, d] { area->setCurrentDockWidget(d); });
        a->setCheckable(true);
        a->setChecked(d == panel);
    }
    menu.addSeparator();
    const auto rows = panelRows_.constFind(panel->objectName());
    if (rows != panelRows_.constEnd()) {
        (*rows)(menu);
        // Édition › Menus : lignes masquées et colorées, sauf celles du panneau Calques, que Photoshop laisse telles quelles
        // (mesuré par PhotoCraft #14447)
        const QSettings settings;
        const QStringList hidden = settings.value(QStringLiteral("menus/hidden")).toStringList();
        const QVariantMap colors = settings.value(QStringLiteral("menus/colors")).toMap();
        const bool custom = panel->objectName() != QLatin1String("layers");
        for (const PanelCommand& row : panelCommands()) {
            if (panel->objectName() != QLatin1String(row.panel)) continue;
            const QAction* command = commands_.value(QLatin1String(row.id));
            QAction* a = panelRow(menu, row, labels_.value(QLatin1String(row.id)));
            if (!a) continue;
            if (!command->shortcut().isEmpty()) {
                a->setShortcut(command->shortcut());
                a->setShortcutVisibleInContextMenu(true);
            }
            if (!custom) continue;
            const QString id = row.menuId();
            a->setProperty(ColorMenu::kHidden, hidden.contains(id));
            a->setProperty(ColorMenu::kColor, colors.value(id, 0).toInt());
        }
        menu.addSeparator();
    }
    const auto addClosingRows = [this, panel, area, &menu] {
        menu.addAction(tr("Fermer"), this, [panel] { panel->toggleView(false); });
        menu.addAction(tr("Fermer le groupe d'onglets"), this, [area] {
            for (ads::CDockWidget* d : area->openedDockWidgets()) d->toggleView(false);
        });
    };
    if (panel->objectName() == QLatin1String("character")) {
        addClosingRows();
        return;
    }
    // Lignes du dock, dans l'ordre de PhotoCraft
    const bool floating = area->dockContainer() && area->dockContainer()->isFloating();
    menu.addAction(tr("Faire flotter"), this, [panel] { panel->setFloating(); })->setEnabled(!floating || area->openedDockWidgets().size() > 1);
    // Zones où le panneau peut aller : celles des autres panneaux, hors documents et colonne des icônes
    QList<ads::CDockAreaWidget*> targets;
    for (ads::CDockContainerWidget* c : dm_->dockContainers())
        for (int i = 0; i < c->dockAreaCount(); ++i) {
            ads::CDockAreaWidget* a = c->dockArea(i);
            if (a && a != area && !a->isCentralWidgetArea() && a->currentDockWidget() && !isIconsDock(a->currentDockWidget()) && a->isVisible())
                targets.append(a);
        }
    if (floating) {
        menu.addAction(tr("Ancrer le panneau"), this, [this, panel] {
            // Dans le premier groupe ancré, sinon à droite
            for (int i = 0; i < dm_->dockAreaCount(); ++i) {
                ads::CDockAreaWidget* a = dm_->dockArea(i);
                if (a && !a->isCentralWidgetArea() && a->currentDockWidget() && !isIconsDock(a->currentDockWidget()) && a->isVisible()) {
                    dm_->addDockWidgetTabToArea(panel, a);
                    panel->setAsCurrentTab();
                    return;
                }
            }
            dm_->addDockWidget(ads::RightDockWidgetArea, panel);
        });
    }
    if (!targets.isEmpty()) {
        QMenu* move = menu.addMenu(tr("Déplacer le panneau vers"));
        move->setObjectName(QStringLiteral("panelMenuMoveTo"));
        for (ads::CDockAreaWidget* a : targets)
            move->addAction(a->currentDockWidget()->windowTitle(), this, [this, panel, a] {
                dm_->addDockWidgetTabToArea(panel, a);
                panel->setAsCurrentTab();
            });
    }
    addClosingRows();
    if (!floating) {
        // Réduire : ADS ne réduit pas une zone à sa barre d'onglets (écart noté dans todo.md)
        menu.addAction(tr("Réduire"))->setEnabled(false);
        // Monter et descendre le groupe dans sa colonne : échange avec la zone voisine du séparateur vertical
        auto* split = qobject_cast<QSplitter*>(area->parentWidget());
        const int at = split ? split->indexOf(area) : -1;
        const bool column = split && split->orientation() == Qt::Vertical;
        const auto step = [split, area](int by) {
            const int from = split->indexOf(area);
            QList<int> sizes = split->sizes();
            sizes.swapItemsAt(from, from + by);
            split->insertWidget(from + by, area);
            split->setSizes(sizes);
        };
        menu.addAction(tr("Monter le groupe"), this, [step] { step(-1); })->setEnabled(column && at > 0);
        menu.addAction(tr("Descendre le groupe"), this, [step] { step(1); })->setEnabled(column && at >= 0 && at + 1 < split->count());
    }
    menu.addAction(tr("Faire flotter le groupe d'onglets"), this, [area] { area->setFloating(); })->setEnabled(!floating);
}

void MainWindow::addContextItems(QMenu& menu, const std::vector<ContextItem>& items)
{
    bool separator = false;
    for (const ContextItem& it : items) {
        if (it.id.isEmpty() && it.label.isEmpty()) {
            separator = !menu.isEmpty();
            continue;
        }
        if (separator) {
            menu.addSeparator();
            separator = false;
        }
        QAction* cmd = it.id.isEmpty() ? nullptr : commands_.value(it.id);
        QString text = it.label.isEmpty() && cmd ? cmd->text() : it.label;
        text.remove(QLatin1Char('&'));
        QAction* a = menu.addAction(text);
        if (cmd && !cmd->shortcut().isEmpty()) a->setShortcut(cmd->shortcut());
        a->setShortcutVisibleInContextMenu(true);
        // Une commande pas encore faite reste présente et grisée
        a->setEnabled(it.enabled && (it.run ? true : cmd ? cmd->isEnabled() : false));
        if (it.checked >= 0) {
            a->setCheckable(true);
            a->setChecked(it.checked == 1);
        }
        std::function<void()> run = it.run ? it.run : cmd ? std::function<void()>([cmd] { cmd->trigger(); }) : std::function<void()>();
        // Lancée une fois le menu fermé : elle peut ouvrir sa propre boîte de dialogue
        if (run) connect(a, &QAction::triggered, this, [this, run] { QTimer::singleShot(0, this, run); });
    }
}

// Menu du panneau Calques, dans l'ordre de PhotoCraft (layers_panel_ui::panel_rows)
std::vector<MainWindow::ContextItem> MainWindow::layersPanelItems()
{
    std::vector<ContextItem> v;
    CanvasWidget* canvas = currentCanvas();
    if (!canvas) return v;
    updateActions();
    const img::Document& d = canvas->session()->doc();
    const int i = d.activeOrNone();
    const img::Layer* l = i >= 0 && i < d.layerCount() ? &d.layer(i) : nullptr;
    const bool multi = d.selectedLayers().size() > 1;
    const auto cmd = [&](const char* id, const QString& label = QString()) { v.push_back({QLatin1String(id), label}); };
    const auto sep = [&] { v.push_back({}); };
    if (l && l->background) {
        cmd("layer.new.layerFromBackground");
        sep();
    }
    cmd("layer.new.layer");
    cmd("layer.new.group");
    cmd("layer.duplicate", multi ? tr("Dupliquer les calques…") : QString());
    cmd("layer.new.groupFromLayers");
    if (l && l->group) cmd("layer.ungroupLayers");
    if (!(l && (l->adjustment || l->filterLayer))) {
        cmd("layer.quickExportAsPng");
        cmd("layer.exportAs");
    }
    sep();
    if (commands_.value(QStringLiteral("layer.mergeLayers")) && commands_.value(QStringLiteral("layer.mergeLayers"))->isEnabled()) cmd("layer.mergeLayers");
    cmd("layer.mergeVisible");
    cmd("layer.flattenImage");
    sep();
    cmd("layer.createClippingMask"); // son texte dit Créer ou Annuler
    sep();
    cmd("layer.lockLayers");
    cmd("layer.renameLayer");
    cmd("layer.hideLayers"); // son texte dit Masquer ou Afficher
    sep();
    // Fondre dans la scène : un seul calque de pixels ou objet dynamique, hors arrière-plan
    if (l && !multi && !l->background && !l->group && !l->adjustment && !l->filterLayer && !l->fill && !l->text && !l->shape) {
        cmd("layer.blendIntoScene");
        sep();
    }
    cmd("layer.new.artboard");
    return v;
}

// ---------------------------------------------------------------- Fusion HDR Pro

bool MainWindow::loadHdrSources(const QStringList& paths, std::vector<HdrSourceImage>& out, QString& error)
{
    out.clear();
    if (paths.size() < 2) {
        error = tr("La fusion HDR Pro demande au moins deux expositions.");
        return false;
    }
    for (const QString& path : paths) {
        img::Document doc;
        QString why;
        if (!readDocument(path, doc, {}, &why)) {
            error = tr("« %1 » n'a pas pu être lu :\n%2").arg(QFileInfo(path).fileName(), why);
            return false;
        }
        HdrSourceImage s;
        s.path = path;
        s.name = QFileInfo(path).fileName();
        s.width = doc.width();
        s.height = doc.height();
        // Valeurs RVBA droites de l'image fusionnée, telles que dans le document (lumière linéaire en 32 bits)
        const img::Rect b = doc.bounds();
        s.px.resize(static_cast<size_t>(b.w) * b.h);
        if (doc.color.format.plainRgb8()) {
            std::vector<uint8_t> buf(s.px.size() * 4);
            doc.composite(b, buf.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
            for (size_t i = 0; i < s.px.size(); ++i) {
                const float a = buf[i * 4 + 3] / 255.f;
                for (int c = 0; c < 3; ++c) s.px[i][c] = a > 0 ? std::min(buf[i * 4 + c] / 255.f / a, 1.f) : 0;
                s.px[i][3] = a;
            }
        } else {
            doc.compositeNative(b, reinterpret_cast<float*>(s.px.data()));
        }
        QFile f(path);
        if (f.open(QIODevice::ReadOnly)) {
            const QByteArray bytes = f.readAll();
            const img::CameraInfo info = img::readCameraInfo(reinterpret_cast<const uint8_t*>(bytes.constData()), static_cast<size_t>(bytes.size()));
            if (const double factor = info.exposureFactor(); factor > 0 && std::isfinite(factor)) s.exifEv = std::log2(factor);
        }
        // Aperçu (au plus 220 points de côté) et luminosité moyenne, pour Définir l'IL manuellement
        const bool linear = img::linearLight(doc.color.format);
        const int side = 220;
        const double scale = std::min(1.0, side / static_cast<double>(std::max({b.w, b.h, 1})));
        const int pw = std::max(1, static_cast<int>(std::lround(b.w * scale))), ph = std::max(1, static_cast<int>(std::lround(b.h * scale)));
        s.preview = QImage(pw, ph, QImage::Format_RGBA8888);
        double sum = 0;
        for (int y = 0; y < ph; ++y)
            for (int x = 0; x < pw; ++x) {
                const auto& q = s.px[static_cast<size_t>(std::min(y * b.h / ph, b.h - 1)) * b.w + std::min(x * b.w / pw, b.w - 1)];
                const auto clip = [](float v) { return std::isfinite(v) ? std::clamp(v, 0.f, 1.f) : 0.f; };
                const float r = clip(q[0]), g = clip(q[1]), bl = clip(q[2]);
                sum += 0.2126 * r + 0.7152 * g + 0.0722 * bl;
                const auto shown = [&](float v) { return static_cast<int>(std::lround((linear ? img::linearToSrgb(v) : v) * 255)); };
                s.preview.setPixelColor(x, y, QColor(shown(r), shown(g), shown(bl), static_cast<int>(std::lround(clip(q[3]) * 255))));
            }
        s.brightness = sum / (static_cast<double>(pw) * ph);
        out.push_back(std::move(s));
    }
    for (const HdrSourceImage& s : out)
        if (s.width != out[0].width || s.height != out[0].height) {
            error = tr("Les images à fusionner doivent avoir la même taille");
            return false;
        }
    return true;
}

CanvasWidget* MainWindow::mergeToHdr(std::vector<HdrSourceImage> sources, bool align, const std::optional<std::vector<double>>& manual,
                                     const mergehdr::Settings& initial, QString& error, bool interactive)
{
    namespace hdr = img::hdr;
    if (sources.size() < 2) {
        error = tr("La fusion HDR Pro demande au moins deux expositions.");
        return nullptr;
    }
    const int w = sources[0].width, h = sources[0].height;
    std::vector<const std::vector<hdr::Px>*> refs;
    for (const auto& s : sources) refs.push_back(&s.px);
    // Expositions : données, sinon l'EXIF de toutes les sources, sinon estimées sur les pixels
    std::vector<double> exposures;
    if (manual) {
        if (manual->size() != sources.size()) {
            error = tr("Il faut un IL par image.");
            return nullptr;
        }
        for (double ev : *manual) exposures.push_back(std::pow(2.0, ev));
    } else if (std::ranges::all_of(sources, [](const auto& s) { return s.exifEv.has_value(); })) {
        for (const auto& s : sources) exposures.push_back(std::pow(2.0, *s.exifEv));
    } else {
        exposures = hdr::estimateExposures(refs);
    }
    if (std::ranges::any_of(exposures, [](double e) { return !(std::isfinite(e) && e > 0); })) {
        error = tr("Les expositions doivent être positives.");
        return nullptr;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const auto restoreCursor = qScopeGuard([] { QApplication::restoreOverrideCursor(); });
    // Alignement (bitmaps à seuil médian de Ward) sur l'exposition du milieu, d'après une copie grise réduite
    std::vector<size_t> order(sources.size());
    std::iota(order.begin(), order.end(), 0);
    std::ranges::stable_sort(order, [&](size_t a, size_t b) { return exposures[a] < exposures[b]; });
    const size_t mid = order[order.size() / 2];
    if (align) {
        const int k = std::max(1, (std::max(w, h) + 1535) / 1536);
        const int sw = (w + k - 1) / k, sh = (h + k - 1) / k;
        const auto grey = [&](const std::vector<hdr::Px>& im) {
            std::vector<float> g(static_cast<size_t>(sw) * sh), c(g.size());
            for (size_t i = 0; i < im.size(); ++i) {
                const size_t j = static_cast<size_t>(static_cast<int>(i / w) / k) * sw + static_cast<int>(i % w) / k;
                g[j] += (54 * im[i][0] + 183 * im[i][1] + 19 * im[i][2]) / 256;
                c[j] += 1;
            }
            for (size_t j = 0; j < g.size(); ++j) g[j] /= std::max(c[j], 1.f);
            return g;
        };
        const std::vector<float> ref = grey(sources[mid].px);
        for (size_t i = 0; i < sources.size(); ++i) {
            if (i == mid) continue;
            const auto [dx, dy] = hdr::mtbOffset(sw, sh, ref, grey(sources[i].px), 5);
            if (dx != 0 || dy != 0) sources[i].px = hdr::shift(sources[i].px, w, h, dx * k, dy * k);
        }
    }
    auto settings = initial;
    if (interactive) {
        mergehdr::Preview preview(w, h, refs, exposures);
        QApplication::restoreOverrideCursor();
        MergeHdrSettingsDialog dlg(this, settings, &preview);
        const int result = dlg.exec();
        QApplication::setOverrideCursor(Qt::WaitCursor);
        if (result != QDialog::Accepted) {
            error.clear();
            return nullptr;
        }
        settings = dlg.settings();
        settings.save();
    }
    hdr::MergeOptions options;
    options.exposures = exposures;
    options.removeGhosts = settings.removeGhosts;
    hdr::Merged merged = hdr::merge(w, h, refs, options);
    std::vector<hdr::Px>& px = merged.px;
    img::SampleType depth = img::SampleType::F32;
    if (settings.mode != 32) {
        hdr::toneMap(px, w, h, settings.tone);
        depth = settings.mode == 8 ? img::SampleType::U8 : img::SampleType::U16;
    }
    // Le résultat est opaque : un vrai arrière-plan
    img::FlatImage flat;
    if (!flat.allocate(w, h, {img::ColorMode::Rgb, depth})) {
        error = tr("Image trop grande.");
        return nullptr;
    }
    for (size_t i = 0; i < flat.pixels(); ++i) {
        for (int c = 0; c < 3; ++c) img::writeSample(flat.at(i), depth, c, depth == img::SampleType::F32 ? px[i][c] : std::clamp(px[i][c], 0.f, 1.f));
        img::writeSample(flat.at(i), depth, 3, 1.f);
    }
    if (depth == img::SampleType::F32) {
        flat.icc = img::IccProfile::builtin("linear-srgb")->bytes();
    } else {
        // Le profil de la première source
        img::Document first;
        if (readDocument(sources[0].path, first) && first.color.profile && first.color.format.mode == img::ColorMode::Rgb) flat.icc = first.color.profile->bytes();
    }
    const std::string background = tr("Arrière-plan").toStdString();
    img::Document doc = img::documentFromFlat(flat, background, background);
    auto* session = new Session(std::move(doc), tr("Fusion HDR Pro"));
    session->setUntitledName(tr("Sans titre_HDR%1").arg(++untitledCounter_));
    return addCanvas(session);
}

void MainWindow::mergeToHdrPro()
{
    // 1. Les fichiers sources
    QStringList paths = mergeHdrPaths_;
    bool align = QSettings().value(QStringLiteral("mergeHdr/align"), true).toBool();
    if (paths.isEmpty()) {
        HdrSourcesDialog dlg(this, tabs_->count() > 0, [this] {
            // Seulement les documents enregistrés et inchangés depuis
            QStringList saved;
            bool skipped = false;
            for (int t = 0; t < tabs_->count(); ++t)
                if (auto* c = canvasAt(t)) {
                    if (c->session()->path().isEmpty() || c->session()->isModified()) skipped = true;
                    else saved << c->session()->path();
                }
            return std::pair{saved, skipped};
        });
        if (dlg.exec() != QDialog::Accepted) return;
        paths = dlg.files();
        align = dlg.align();
    }
    std::vector<HdrSourceImage> sources;
    QString error;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool loaded = loadHdrSources(paths, sources, error);
    QApplication::restoreOverrideCursor();
    if (!loaded) {
        QMessageBox::warning(this, tr("Fusion HDR Pro"), error);
        return;
    }
    // 2. Une source sans données d'exposition : Définir l'IL manuellement
    std::optional<std::vector<double>> evs = mergeHdrEvs_;
    if (!evs && !std::ranges::all_of(sources, [](const auto& s) { return s.exifEv.has_value(); })) {
        std::vector<HdrManualEvDialog::Source> shown;
        for (const auto& s : sources) shown.push_back({s.name, s.preview, s.brightness});
        HdrManualEvDialog dlg(this, std::move(shown));
        if (dlg.exec() != QDialog::Accepted) return;
        evs = dlg.evs();
    }
    // 3. L'aperçu et le document final utilisent les mêmes expositions et le même alignement.
    const auto settings = mergehdr::Settings::load();
    CanvasWidget* made = mergeToHdr(std::move(sources), align, evs, settings, error, mergeHdrPaths_.isEmpty());
    if (!made && !error.isEmpty()) QMessageBox::warning(this, tr("Fusion HDR Pro"), error);
}

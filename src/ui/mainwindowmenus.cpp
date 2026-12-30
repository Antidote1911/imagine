// Menus, recherche, préférences et raccourcis clavier.
#include "mainwindow.h"
#include "taskspacekeys.h"
#include "theme.h"
#include "mainwindow_p.h"
#include "mainwindowmenus_p.h"
#include "mainwindowaspects_p.h"

#include "aboutdialog.h"
#include "actionrecorder.h"
#include "actionspanel.h"
#include "analysisdialogs.h"
#include "brushespanel.h"
#include "canvaswidget.h"
#include "channelspanel.h"
#include "colormenu.h"
#include "colorpanel.h"
#include "core/filtergallery.h"
#include "core/history.h"
#include "diagnostics.h"
#include "diskwatch.h"
#include "gradientpicker.h"
#include "histogrampanel.h"
#include "homescreen.h"
#include "i18n.h"
#include "icons.h"
#include "kys.h"
#include "layerspanel.h"
#include "measurementlogpanel.h"
#include "menukeys.h"
#include "optionsbar.h"
#include "panelcommands.h"
#include "patternpicker.h"
#include "propertiespanel.h"
#include "recovery.h"
#include "scratchdisk.h"
#include "searchpanel.h"
#include "session.h"
#include "shapepicker.h"
#include "shortcutsdialog.h"
#include "stylepicker.h"
#include "swatchespanel.h"
#include "toolbox.h"
#include "toolpresets.h"
#include "updater.h"

#include <DockWidget.h>

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAccessible>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QColor>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QFrame>
#include <QHash>
#include <QIODevice>
#include <QIcon>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QObject>
#include <QPalette>
#include <QPixmap>
#include <QPoint>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QRect>
#include <QScopeGuard>
#include <QScopedValueRollback>
#include <QSet>
#include <QSettings>
#include <QShortcut>
#include <QShortcutEvent>
#include <QSize>
#include <QStackedWidget>
#include <QStatusBar>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QVariant>
#include <QWidget>
#include <QtAlgorithms>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

using namespace mainwindow;

namespace mainwindow {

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

} // namespace mainwindow

namespace {
const QString kPreviewMode = QStringLiteral("tools.togglePreviewMode");
const QString kPreviewKey = QStringLiteral("N");

// Panneau Actions : les commandes qui s'enregistrent (celles qui agissent sur l'image ou le document ; pas
// l'affichage, les panneaux, l'espace de travail ni l'aide, que Photoshop n'enregistre pas non plus)
bool actionRecordable(const QString& id)
{
    for (const char* zoom : {"view.fitOnScreen", "view.actualPixels", "view.zoomIn", "view.zoomOut", "view.clearGuides",
                             "view.thirtyTwoBitPreviewOptions"}) // PhotoCraft #27409
        if (id == QLatin1String(zoom)) return true;
    for (const char* prefix : {"tools.", "view.", "window.", "workspace.", "help.", "file.openRecent.", "edit.preferences.", "plugins.",
                               "edit.purge."}) // Purger ne laisse pas d'étape ; une étape déjà enregistrée se joue encore (PhotoCraft #29705)
        if (id.startsWith(QLatin1String(prefix))) return false;
    for (const char* other : {"edit.undo", "edit.redo", "history.stepForward", "history.stepBackward", "file.exit", "edit.keyboardShortcuts", "edit.menus",
                              // La boîte de transformation s'ouvre seulement : l'étape est la transformation validée
                              "edit.freeTransform", "edit.transform.scale", "edit.transform.rotate", "edit.transform.skew", "edit.transform.distort",
                              "edit.transform.perspective", "edit.transform.warp", "edit.transform.splitWarpHorizontally", "edit.transform.splitWarpVertically",
                              "edit.transform.splitWarpCrosswise", "edit.transform.removeWarpSplit", "edit.transform.convertWarpAnchorPoint", "edit.transform.toggleWarpGuides", "edit.puppetWarp", "edit.perspectiveWarp",
                              "select.transformSelection", "edit.toolbar", "file.close", "file.closeAll", "file.closeOthers", "file.saveAll", "edit.presets.presetManager"})
        if (id == QLatin1String(other)) return false;
    return true;
}

// Calque › Nouveau calque de réglage : les lettres d'accès mesurées par PhotoCraft (#28268), et une lettre par ligne en français. En
// anglais, Light et Levels partagent L, qui passe de l'une à l'autre, et Color Lookup n'en a pas. Une autre langue n'en reçoit pas.
QString adjustmentLabel(const QString& id, const QString& label)
{
    static constexpr struct {
        std::string_view id;
        char french, english;
    } keys[] = {{"light", 'L', 'L'}, {"brightnessContrast", 'U', 'N'}, {"vibrance", 'V', 'R'}, {"clarityDehaze", 'C', 'C'}, {"grain", 'G', 'G'}, {"rawDevelop", 'W', 'W'},
                {"levels", 'N', 'L'}, {"curves", 'O', 'V'}, {"exposure", 'E', 'E'}, {"hueSaturation", 'T', 'H'}, {"colorBalance", 'B', 'B'},
                {"blackWhite", 'R', 'K'}, {"photoFilter", 'F', 'F'}, {"channelMixer", 'M', 'X'}, {"colorLookup", 'P', 0}, {"selectiveColor", 'S', 'S'},
                {"invert", 'A', 'I'}, {"posterize", 'H', 'P'}, {"threshold", 'I', 'T'}, {"gradientMap", 'D', 'M'}};
    const QLatin1String prefix("layer.newAdjustmentLayer.");
    if (!id.startsWith(prefix)) return label;
    const std::string name = id.mid(prefix.size()).toStdString();
    const auto key = std::ranges::find(keys, std::string_view(name), [](const auto& k) { return k.id; });
    return key == std::end(keys) ? label : i18n::withAccessKey(label, key->french, key->english);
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
} // namespace

namespace {
// Le raccourci d'une commande, quel qu'il soit, à part de sa ligne de menu : Édition › Effacer, Calque › Verrouiller les calques
class ClearKey final : public QObject {
public:
    ClearKey(std::function<bool()> run, QObject* parent) : QObject(parent), run_(std::move(run)) {}

protected:
    bool eventFilter(QObject*, QEvent* e) override { return e->type() == QEvent::Shortcut && run_(); }

private:
    std::function<bool()> run_;
};

// Sous un menu ou une liste déroulante ouverts, Qt n'entend plus les raccourcis de la fenêtre : celui d'une commande, avec Ctrl ou
// une touche de fonction, les ferme et la lance, du même appui. Un champ où l'on tape garde les siens (PhotoCraft #9065)
class PopupKeys final : public QObject {
public:
    PopupKeys(const QHash<QString, QAction*>& commands, QObject* parent) : QObject(parent), commands_(commands) { qApp->installEventFilter(this); }

protected:
    bool eventFilter(QObject* o, QEvent* e) override
    {
        if (e->type() != QEvent::KeyPress || !o->isWidgetType()) return false;
        QWidget* popup = QApplication::activePopupWidget();
        if (!popup || QApplication::activeModalWidget() || (!qobject_cast<QMenu*>(popup) && !qobject_cast<QComboBox*>(popup->parentWidget()))) return false;
        const auto* key = static_cast<QKeyEvent*>(e);
        const Qt::KeyboardModifiers mods = key->modifiers() & ~Qt::KeypadModifier;
        if (!(mods & Qt::ControlModifier) && (key->key() < Qt::Key_F1 || key->key() > Qt::Key_F35)) return false;
        for (const QWidget* w : {qobject_cast<QWidget*>(o), popup->focusWidget()})
            if (w && w->testAttribute(Qt::WA_InputMethodEnabled) && !qobject_cast<const QAbstractItemView*>(w)) return false;
        const QKeySequence keys(QKeyCombination(mods, Qt::Key(key->key())));
        for (QAction* a : commands_) {
            if (!a || !a->isEnabled() || !a->shortcuts().contains(keys)) continue;
            while (QWidget* open = QApplication::activePopupWidget()) {
                if (auto* list = qobject_cast<QComboBox*>(open->parentWidget())) list->hidePopup();
                else open->close();
                if (QApplication::activePopupWidget() == open) break;
            }
            // Après la fermeture, par le même chemin que la touche
            QTimer::singleShot(0, a, [a, keys] {
                QShortcutEvent pressed(keys, 0);
                QCoreApplication::sendEvent(a, &pressed);
            });
            return true;
        }
        return false;
    }

private:
    const QHash<QString, QAction*>& commands_;
};

// La touche de Verrouiller les calques : Ctrl+/ bascule les verrous, Ctrl+Maj+/ ouvre la boîte (PhotoCraft #28590). Là où « / »
// se tape avec Maj, ailleurs qu'à la place d'un clavier américain (AZERTY, allemand), Ctrl+/ tient aussi Maj : il bascule
class LockKey final : public QObject {
public:
    LockKey(std::function<void()> toggle, QObject* action) : QObject(action), toggle_(std::move(toggle))
    {
        action->installEventFilter(this);
        qApp->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject* watched, QEvent* e) override
    {
        if (e->type() == QEvent::ShortcutOverride) away_ = slashElsewhere(*static_cast<QKeyEvent*>(e));
        if (e->type() != QEvent::Shortcut || watched != parent()) return false;
        if (!away_ && static_cast<QShortcutEvent*>(e)->key() == QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Slash)) return false;
        toggle_();
        return true;
    }

private:
    static bool slashElsewhere(const QKeyEvent& e)
    {
        if (e.key() != Qt::Key_Slash || (e.modifiers() & Qt::KeypadModifier)) return false;
#ifdef Q_OS_WIN
        return e.nativeScanCode() && (e.nativeScanCode() & 0xff) != 0x35;
#elif defined(Q_OS_MACOS)
        return e.nativeVirtualKey() && e.nativeVirtualKey() != 44;
#else
        return e.nativeScanCode() && e.nativeScanCode() != 61; // numéro X11, le même sous Wayland
#endif
    }
    std::function<void()> toggle_;
    bool away_ = false;
};
} // namespace

void MainWindow::createMenus()
{
    new PopupKeys(commands_, this);
    new MenuKeys(menuBar_);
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
        {QStringLiteral("window.panel.timeline"), docks_[QStringLiteral("timeline")]->toggleViewAction()},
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

    // Ce qui était décoché dans Affichage au dernier lancement (PhotoCraft #3762)
    const int off = QSettings().value(QStringLiteral("view/off"), 0).toInt();
    extrasOn_ = !(off & OffExtras);
    showCounts_ = !(off & OffCounts);
    showNotes_ = !(off & OffNotes);
    lastSnap_ = !(off & OffSnap);
    // Affichage › Afficher › Comptage : montre ou cache les repères de l'outil Comptage dans toutes les vues
    {
        auto* a = new QAction(this);
        a->setCheckable(true);
        a->setChecked(showCounts_);
        connect(a, &QAction::toggled, this, [this](bool on) {
            showCounts_ = on;
            keepView();
            for (CanvasWidget* c : findChildren<CanvasWidget*>()) c->setShowCounts(on && extrasOn_);
        });
        panels.insert(QStringLiteral("view.show.count"), a);
    }
    {
        auto* a = new QAction(this);
        a->setCheckable(true);
        a->setChecked(showNotes_);
        connect(a, &QAction::toggled, this, [this](bool on) {
            showNotes_ = on;
            keepView();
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
                if (flag == &viewExtras_.snap) lastSnap_ = on;
                keepShow();
                keepView();
                applyExtras();
            });
            panels.insert(QLatin1String(id), a);
        };
        newShow_ = QSettings().value(QStringLiteral("view/newShow"), newShow_).toInt() & ShowInherited; // d'un lancement à l'autre
        viewExtras_.grid = newShow_ & ShowGrid;
        gridOverExtras_ = newShow_ & ShowGridOverExtras;
        viewExtras_.smartGuides = newShow_ & ShowSmartGuides;
        canvasGuides_ = newShow_ & ShowCanvasGuides;
        artboardGuides_ = newShow_ & ShowArtboardGuides;
        viewExtras_.pixelGrid = !(off & OffPixelGrid);
        viewExtras_.snap = lastSnap_;
        viewExtras_.snapGuides = !(off & ShowSnapGuides);
        viewExtras_.snapGrid = !(off & ShowSnapGrid);
        viewExtras_.snapLayers = !(off & ShowSnapLayers);
        viewExtras_.snapSlices = !(off & ShowSnapSlices);
        viewExtras_.snapBounds = !(off & ShowSnapBounds);
        toggle("view.extras", &extrasOn_);
        // Extras décoché cache la grille ; affichée ensuite, elle se voit sans les extras (PhotoCraft #18532, #28098)
        const auto editing = [this] {
            CanvasWidget* c = currentCanvas();
            return c && c->isEditingText() ? c : nullptr;
        };
        connect(panels[QStringLiteral("view.extras")], &QAction::triggered, this, [editing, extras = panels[QStringLiteral("view.extras")]](bool on) {
            CanvasWidget* c = editing();
            if (!c) return;
            extras->setChecked(!on); // pendant la saisie, la commande est celle du texte (PhotoCraft #28589)
            c->toggleTextMarks();
        });
        connect(panels[QStringLiteral("view.extras")], &QAction::toggled, this, [this, editing](bool on) {
            if (editing()) return;
            bool redraw = std::exchange(gridOverExtras_, false);
            keepShow();
            for (CanvasWidget* c : findChildren<CanvasWidget*>()) { // les contours des sélections faites entre-temps aussi (#21684)
                redraw = redraw || c->session()->property("selectionOverExtras").toBool();
                c->session()->setProperty("selectionOverExtras", false);
                if (const QVariant kept = c->session()->property("showFlags"); kept.isValid() && c->session() != shownSession_) {
                    redraw = redraw || kept.toInt() & ShowGridOverExtras;
                    c->session()->setProperty("showFlags", kept.toInt() & ~ShowGridOverExtras);
                }
            }
            if (redraw && !on) applyExtras();
        });
        toggle("view.rulers", &viewExtras_.rulers);
        toggle("view.show.grid", &viewExtras_.grid);
        connect(panels[QStringLiteral("view.show.grid")], &QAction::toggled, this, [this](bool on) {
            gridOverExtras_ = on && !extrasOn_;
            keepShow();
            if (gridOverExtras_) applyExtras();
        });
        // Repères commande ses deux sortes (PhotoCraft) : les deux, aucune, la zone de travail, les deux… ; dans un document
        // dont aucun repère n'est d'un plan de travail, la zone de travail seule
        auto* master = new QAction(this);
        master->setCheckable(true);
        master->setChecked(true);
        panels.insert(QStringLiteral("view.show.guides"), master);
        connect(master, &QAction::triggered, this, [this] {
            const auto [canvasOnly, boardOnly] = onlyGuideKind();
            const bool canvas = canvasGuides_, artboard = artboardGuides_;
            const bool nextCanvas = canvasOnly ? !canvas : boardOnly ? canvas : !(canvas && artboard);
            const bool nextArtboard = canvasOnly ? artboard : boardOnly ? !artboard : canvas && !artboard;
            commands_[QStringLiteral("view.show.canvasGuides")]->setChecked(nextCanvas);
            commands_[QStringLiteral("view.show.artboardGuides")]->setChecked(nextArtboard);
            if ((nextCanvas && !boardOnly) || (nextArtboard && !canvasOnly)) commands_[QStringLiteral("view.extras")]->setChecked(true);
            updateActions();
        });
        toggle("view.show.canvasGuides", &canvasGuides_);
        toggle("view.show.artboardGuides", &artboardGuides_);
        toggle("view.lockGuides", &viewExtras_.lockGuides);
        // Un repère verrouillé ne reste pas choisi (PhotoCraft #29716)
        connect(panels[QStringLiteral("view.lockGuides")], &QAction::toggled, this, [this](bool on) {
            if (CanvasWidget* c = currentCanvas(); on && c) c->clearSelectedGuides();
        });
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
            applyExtras();
        });
        panels.insert(QStringLiteral("view.show.slices"), a);
    }
    // Fichier › Automatisation › Modules externes Generator › Fichiers d'image (pour le document actif) : activé, les fichiers sont écrits maintenant si le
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
            applyExtras();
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
            if (mode != 0) documentActions_ << a; // les deux pleins écrans montrent un document (PhotoCraft #9349)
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
    for (const auto& k : taskspaces::all()) saved.remove(QLatin1String(k.id)); // ne valent que dans leur espace de travail
    QSet<QString> assigned;
    for (const auto& shortcut : std::as_const(saved)) assigned.insert(shortcut.toString());
    settings.beginGroup(QStringLiteral("alternateShortcuts"));
    for (const auto& id : settings.childKeys())
        if (!taskspaces::find(id))
            for (const auto& key : settings.value(id).toStringList()) assigned.insert(key);
    settings.endGroup();
    setObjectPreviewKeys(QStringList{saved.value(kPreviewMode, kPreviewKey).toString()} +
                         settings.value(QStringLiteral("alternateShortcuts/") + kPreviewMode).toStringList());

    QHash<QString, QMenu*> menus;
    const auto menuFor = [&](const QString& path, const char* pathEn) {
        const QStringList english = QString::fromUtf8(pathEn).split(QLatin1Char('/'));
        QStringList id; // du sous-menu, la même dans toutes les langues : « Edit > Paste Special » (PhotoCraft #14338)
        QMenu* menu = nullptr;
        QString sofar;
        for (const QString& part : path.split(QLatin1Char('/'))) {
            sofar += QLatin1Char('/') + part;
            QMenu*& slot = menus[sofar];
            id << english.value(id.size());
            if (!slot) {
                // Menus qui suivent l'onglet Menus (commandes masquées, colorées)
                slot = new ColorMenu(part, menu ? static_cast<QWidget*>(menu) : static_cast<QWidget*>(menuBar_));
                if (menu) submenus_.push_back({id.join(QLatin1String(" > ")), sofar.mid(1), menu->addMenu(slot)});
                else menuBar_->addMenu(slot);
            }
            menu = slot;
        }
        return menu;
    };

    for (const MenuEntry& e : menusForRun(legacyUndo_)) {
        QMenu* menu = e.hidden() ? nullptr : menuFor(e.path(), e.pathEn);
        if (qstrcmp(e.label(), "---") == 0) {
            menu->addSeparator();
            continue;
        }
        const QString id = QLatin1String(e.id);
        QString label = QString::fromUtf8(e.label());
#ifndef Q_OS_MACOS
        // Pas de Finder ici : le gestionnaire de fichiers, comme au menu des onglets (PhotoCraft #11401)
        if (id == QLatin1String("layer.smartObjects.revealInFinder")) label = tr("Afficher dans le gestionnaire de fichiers");
#endif
        if (id == QLatin1String("type.openType.standardLigatures")) openTypeMenu_ = menu;
        if (id == QLatin1String("edit.transform.scale")) transformMenu_ = menu, transformMenuTitle_ = menu->title();
        if (id == QLatin1String("type.openType.numerals.default")) numeralsMenu_ = menu;
        if (id == QLatin1String("layer.renameLayer")) layerMenu_ = menu;
        if (id == QLatin1String("type.openType.stylisticSets.set1")) stylisticSetsMenu_ = menu;
        // Une commande présente dans deux menus (Raccourcis clavier…) est la même action
        if (QAction* twice = commands_.value(id)) {
            if (!menu) continue;
            if (labels_.value(id) == label) menu->addAction(twice);
            else connect(menu->addAction(label), &QAction::triggered, twice, &QAction::trigger); // autre libellé, sans raccourci (PhotoCraft)
            continue;
        }
        QString defaults = extraKeys.value(id, QLatin1String(e.shortcut));
#ifdef Q_OS_MACOS
        // Ctrl+Tab y est la touche Contrôle : Commande+Tab appartient au système
        if (id == QLatin1String("window.nextDocument") || id == QLatin1String("window.previousDocument")) defaults.replace(QLatin1String("Ctrl"), QLatin1String("Meta"));
#endif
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
        QAction* a = menu ? menu->addAction(adjustmentLabel(id, label)) : new QAction(label, this);
        if (id.startsWith(QLatin1String("layer.distribute."))) {
            // Les mêmes icônes que dans la barre du Déplacement (PhotoCraft #30490).
            static const QHash<QString, QString> iconsByEdge{
                {QStringLiteral("topEdges"), QStringLiteral("align-vertical-distribute-start")},
                {QStringLiteral("verticalCenters"), QStringLiteral("align-vertical-distribute-center")},
                {QStringLiteral("bottomEdges"), QStringLiteral("align-vertical-distribute-end")},
                {QStringLiteral("leftEdges"), QStringLiteral("align-horizontal-distribute-start")},
                {QStringLiteral("horizontalCenters"), QStringLiteral("align-horizontal-distribute-center")},
                {QStringLiteral("rightEdges"), QStringLiteral("align-horizontal-distribute-end")},
                {QStringLiteral("horizontally"), QStringLiteral("arrow-left-right")},
                {QStringLiteral("vertically"), QStringLiteral("arrow-down-up")}};
            a->setIcon(icons::get(iconsByEdge.value(id.section(QLatin1Char('.'), -1))));
        }
        if (id.startsWith(QLatin1String("window.arrange."))) {
            // Les dix premières lignes montrent leur disposition (PhotoCraft #16889)
            static const QHash<QString, QString> layoutIcons{
                {QStringLiteral("tileAllVertically"), QStringLiteral("arrange-tile-vertically")},
                {QStringLiteral("tileAllHorizontally"), QStringLiteral("arrange-tile-horizontally")},
                {QStringLiteral("twoUpHorizontal"), QStringLiteral("rows-2")},
                {QStringLiteral("twoUpVertical"), QStringLiteral("columns-2")},
                {QStringLiteral("threeUpHorizontal"), QStringLiteral("arrange-rows-3")},
                {QStringLiteral("threeUpVertical"), QStringLiteral("arrange-columns-3")},
                {QStringLiteral("threeUpStacked"), QStringLiteral("arrange-stacked-3")},
                {QStringLiteral("fourUp"), QStringLiteral("grid-2x2")},
                {QStringLiteral("sixUp"), QStringLiteral("arrange-grid-6")},
                {QStringLiteral("consolidateAllToTabs"), QStringLiteral("arrange-tabs")}};
            if (const QString icon = layoutIcons.value(id.section(QLatin1Char('.'), -1)); !icon.isEmpty()) a->setIcon(icons::get(icon));
        }
        if (!menu) addAction(a); // sans ligne de menu : le raccourci reste actif dans la fenêtre
        commands_.insert(id, a);
        if (id == QLatin1String("layer.lockLayers"))
            new LockKey([this, a] {
                const QScopedValueRollback byKey(lockByKey_, true);
                a->trigger();
            }, a);
        // La touche d'Annuler ne fait rien sur le cadre fini du Recadrage de perspective ; la ligne du menu, si (PhotoCraft #11807)
        if (id == QLatin1String("edit.undo"))
            a->installEventFilter(new ClearKey([this] {
                const CanvasWidget* c = currentCanvas();
                return c && tools_.tool == Tool::PerspectiveCrop && c->perspectiveQuad();
            }, a));
        if (id == QLatin1String("edit.clear")) a->installEventFilter(new ClearKey([this, a] { return a->isEnabled() && fillByDelete(); }, a));
        const auto h = known.constFind(id);
        if (h == known.constEnd()) {
            a->setEnabled(false); // commande de Photoshop pas encore faite
            setCommandKeys(id, keys, alternates);
            continue;
        }
        done_.insert(id);
        commandRuns_.insert(id, h->run);
        setCommandKeys(id, keys, alternates);
        if (id.startsWith(QLatin1String("tools."))) { // un réglage de la forme : rien à valider, à fermer ni à enregistrer
            connect(a, &QAction::triggered, this, h->run);
            continue;
        }
        const bool filterCommand = id.startsWith(QLatin1String("filter.")) && id != QLatin1String("filter.lastFilter") &&
                                   id != QLatin1String("filter.convertForSmartFilters");
        const bool mixer = id.startsWith(QLatin1String("brush.mixer.")); // réglage d'outil : rien à valider avant
        const bool keepsTransform = mixer || id == QLatin1String("window.home") || id == QLatin1String("window.nextDocument") || id == QLatin1String("window.previousDocument") || id.startsWith(QLatin1String("view.")) || id == QLatin1String("edit.freeTransform") ||
                                    id == QLatin1String("edit.transform.scale") || id == QLatin1String("edit.transform.rotate") ||
                                    id == QLatin1String("edit.transform.skew") || id == QLatin1String("edit.transform.distort") ||
                                    id == QLatin1String("edit.transform.perspective") || id.startsWith(QLatin1String("edit.transform.splitWarp")) ||
                                    id == QLatin1String("edit.transform.warp") || id == QLatin1String("edit.transform.removeWarpSplit") ||
                                    id == QLatin1String("edit.transform.convertWarpAnchorPoint") ||
                                    id == QLatin1String("edit.transform.toggleWarpGuides") ||
                                    // Rotations et symétries : elles changent la boîte ouverte (PhotoCraft)
                                    id == QLatin1String("edit.transform.rotate180") || id == QLatin1String("edit.transform.rotate90Cw") ||
                                    id == QLatin1String("edit.transform.rotate90Ccw") || id.startsWith(QLatin1String("edit.transform.flip")) ||
                                    // Rotation de l'image : sans effet, la boîte reste (PhotoCraft #30410)
                                    id.startsWith(QLatin1String("image.imageRotation.")) || id == QLatin1String("image.rotation.arbitrary") ||
                                    id == QLatin1String("select.editInQuickMaskMode"); // attend la fin (PhotoCraft #17799)
        const bool id_keeps_text = mixer || id.startsWith(QLatin1String("view.")) || id.startsWith(QLatin1String("type.antiAlias.")) || id.startsWith(QLatin1String("window.")) ||
                                   id.startsWith(QLatin1String("type.openType.")) || id.startsWith(QLatin1String("type.orientation.")) ||
                                   id == QLatin1String("type.saveDefaultTypeStyles") || id == QLatin1String("type.loadDefaultTypeStyles") ||
                                   id == QLatin1String("edit.findAndReplaceText") || id == QLatin1String("edit.checkSpelling") ||
                                   id == QLatin1String("type.pasteLoremIpsum") || id == QLatin1String("edit.paste") ||
                                   id == QLatin1String("edit.pasteSpecial.pasteWithoutFormatting") || id == QLatin1String("type.pasteTextAttributes");
        const bool recordable = actionRecordable(id);
        const bool undo = id == QLatin1String("edit.undo") || id == QLatin1String("history.stepBackward") ||
                          (legacyUndo_ && id == QLatin1String("edit.toggleLastState"));
        const bool redo = id == QLatin1String("edit.redo") || id == QLatin1String("history.stepForward");
        if (id == QLatin1String("image.analysis.recordMeasurements")) // le bouton du panneau suit la commande (PhotoCraft #30790)
            connect(a, &QAction::enabledChanged, this, [this](bool on) { if (measureLogPanel_) measureLogPanel_->setCanRecord(on); });
        if (id.startsWith(QLatin1String("type.panels."))) { // la coche de Fenêtre (PhotoCraft #30296)
            const QAction* shown = docks_[id.mid(12)]->toggleViewAction();
            a->setCheckable(true);
            a->setChecked(shown->isChecked());
            connect(shown, &QAction::toggled, a, &QAction::setChecked);
            connect(a, &QAction::triggered, a, [a, shown] { a->setChecked(shown->isChecked()); }, Qt::QueuedConnection);
        }
        connect(a, &QAction::triggered, this, [this, a, id, recordable, run = h->run, needsDocument = h->needsDocument, keepsTransform, id_keeps_text, filterCommand, undo, redo] {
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
            // Couper, Copier et Tout sélectionner du menu portent sur le texte en cours de saisie, sans le valider ni toucher aux
            // pixels (PhotoCraft #1448, #2893)
            if (CanvasWidget* typing = currentCanvas(); typing && typing->isEditingText()) {
                if (id == QLatin1String("select.all")) return typing->selectAllText();
                if (id == QLatin1String("edit.cut") || id == QLatin1String("edit.copy")) return typing->copyText(id == QLatin1String("edit.cut"));
            }
            const QScopedValueRollback running(runningCommand_, id);
            if (Session* s = currentSession()) s->finishLate();
            // Une action jouée attend chaque étape
            const Session::Later later(actionsPanel_ && actionsPanel_->playing() ? nullptr : currentSession());
            if (undo && currentSession() && currentSession()->history().canUndo()) logHistory(tr("Annuler"), false, currentSession());
            if (redo && currentSession() && currentSession()->history().canRedo()) logHistory(tr("Rétablir"), false, currentSession());
            // Panneau Actions : la commande est enregistrée (ou seulement relevée par Insérer une commande de menu…)
            // Alt + clic reprend la commande d'origine. Une action enregistre alors ce filtre et ses nouveaux réglages.
            const bool editLast = id == QLatin1String("filter.lastFilter") && QApplication::keyboardModifiers() == Qt::AltModifier && canEditLastFilter();
            if (editLast && lastFilterCommand_ == QLatin1String(kPluginFilter)) { // comme depuis son menu
                if (CanvasWidget* c = currentCanvas(); c && c->isEditingText()) c->commitText();
                if (!filterTakesText(id) || prepareTextFilter(id)) reopenLastPlugin();
                return;
            }
            // Alt + une commande Fusionner garde les calques d'origine (Photoshop ; PhotoCraft #217)
            if ((id == QLatin1String("layer.mergeLayers") || id == QLatin1String("layer.mergeVisible")) && QApplication::keyboardModifiers() == Qt::AltModifier &&
                !(actionsPanel_ && actionsPanel_->playing()))
                return stampLayers(id == QLatin1String("layer.mergeVisible"));
            const QString commandId = editLast ? lastFilterCommand_ : id;
            const bool announced = recordable && actionsPanel_;
            if (announced) actionsPanel_->noteValues(prefs_.historyLog && prefs_.historyLogDetail == 2 && (prefs_.historyLogTo != 1 || !prefs_.historyLogFile.isEmpty()));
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
                if (convert && (!c->session()->doc().activeLayer() || c->session()->doc().activeLayer()->uid != uid)) {
                    return;
                }
            }
            if (c && undo && c->undoRemove()) return; // traits de l'outil Retirer en attente : le dernier est repris
            // Boîte de Transformer en cas de dépôt : Annuler et Rétablir en reprennent les pas, sans toucher au document
            // (PhotoCraft #33337) ; une autre commande l'abandonne avec tout le déplacement (cancel_stale)
            if (c && c->contentMoveBoxUp() && (undo || redo)) return c->stepContentMove(undo ? -1 : 1);
            if (c && c->contentMoveBoxUp() && id == QLatin1String("edit.toggleLastState")) {
                statusBar()->showMessage(tr("Validez ou annulez d'abord la transformation en cours."), 5000);
                return;
            }
            if (c && c->contentMoveBoxUp() && !id.startsWith(QLatin1String("view.")) && !id.startsWith(QLatin1String("window."))) {
                c->cancelContentMoveBox();
            }
            // Recadrage en attente : Annuler et Rétablir reprennent les pas du cadre (PhotoCraft)
            if (c && (undo || redo) && (c->stepCrop(undo ? -1 : 1) || c->canStepCrop(undo ? 1 : -1) || c->stepWarp(undo ? -1 : 1))) return;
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
                // Annuler et Rétablir ne reprennent que les pas de la boîte ; sans pas à reprendre, elle reste (PhotoCraft)
                if (undo || redo || id == QLatin1String("edit.toggleLastState")) return;
                if (!c->commitTransform()) {
                    return;
                }
            }
            // Filtre sur toutes les encres d'un document Multicouche
            const QPointer<Session> filtered = filtersInks(commandId) ? currentSession() : nullptr;
            if (filtered) filtered->setInkFilter(true);
            const auto filterDone = qScopeGuard([&] {
                if (!filtered) return;
                filtered->setInkFilter(false);
                updateActions(); // l'état du filtre a rafraîchi les menus quand il était encore permis
            });
            if (refusesEmptyLayer(id) || (filterTakesText(id) && (id != QLatin1String("filter.lastFilter") || editLast) && !prepareTextFilter(id))) {
                return;
            }
            // Un enregistrement en cours finit avant ce qui lit ou écrit des fichiers ; s'il n'a rien laissé à enregistrer, Enregistrer
            // a fini aussi. Un script d'enregistrement a pu fermer le document : la commande ne passe pas à celui d'à côté
            if (id.startsWith(QLatin1String("file.")) && !id.startsWith(QLatin1String("file.new")) && !id.startsWith(QLatin1String("file.open"))) {
                const QPointer<Session> meant = currentSession();
                const bool had = meant;
                const bool closes = id.startsWith(QLatin1String("file.close")) || id == QLatin1String("file.exit"); // closeTab attend lui-même
                if (!closes && waitForSave() && id == QLatin1String("file.save") && nothingToSave()) return;
                if (had && needsDocument && (!meant || viewsOf(meant).empty()) && id != QLatin1String("file.closeAll") && id != QLatin1String("file.saveAll")) return;
            }
            QElapsedTimer timer;
            timer.start();
            if (editLast && lastFilter_->displacement) {
                // L’indice du document dans la liste peut maintenant désigner une autre image.
                const QScopedValueRollback restore(initialDisplacement_, lastFilter_->displacement);
                runFilterCommand(commandId, commandRuns_.value(commandId));
            } else if (editLast) runFilterCommand(commandId, commandRuns_.value(commandId), lastFilterValues_);
            else if (filterCommand) runFilterCommand(id, run); // sur un objet dynamique : un filtre dynamique
            else if (Session* s = idleSession(); s && id.startsWith(QLatin1String("image.adjustments.")) && s->takesSmartFilter() && smartFilterAllowed(id))
                runSmartFilter(id, -1, {}); // un réglage aussi (PhotoCraft)
            else run();
            lastDuration_ = timer.nsecsElapsed() / 1e9; // pour « Durée » de la barre d'état
            if (statusInfo_ == StatusInfo::Timing) updateStatus();
            if (infoRow(StatusInfo::Timing)) updateInfoStatus();
        });
        if (h->needsDocument) documentActions_ << a;
    }

    // Kana et Italiques romains restent accessibles par le panneau quand une sélection mêlée grise le menu Texte.
    for (size_t i = 0; i < panelJapanese_.size(); ++i) {
        const QString id = QLatin1String(std::get<0>(kJapaneseToggles[i]));
        auto* panel = panelJapanese_[i] = new QAction(commands_[id]->text(), this);
        panel->setCheckable(true);
        connect(panel, &QAction::triggered, this, known.value(id).run);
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

    // Une commande choisie dans un menu ou par sa touche, non une étape d'action
    for (auto it = commands_.cbegin(); it != commands_.cend(); ++it)
        connect(it.value(), &QAction::triggered, this, [this, id = it.key()] {
            if (done_.contains(id) && !actionsPanel_->playing()) noteRecentCommand(id);
        });

    applyMenuCustomization();
    updateZoomVariants();
    // Panneau Actions : une étape relance sa commande de menu
    actionsPanel_->commandLabel = [this](const QString& id) { return labels_.value(id); };
    actionsPanel_->chosenPath = [this]() -> const img::Path* {
        Session* s = currentSession();
        return s ? s->pathAt(s->activePath()) : nullptr;
    };
    actionsPanel_->stepValues = [this](const img::ActionStep& step) { return actionValues(step); };
    actionsPanel_->conditionHolds = [this](const std::string& condition) {
        const Session* s = currentSession();
        return img::atn::holds(condition, s ? &s->doc() : nullptr, s && s->isModified());
    };
    actionsPanel_->playHeld = [this] { return removeHolds(); };
    actionsPanel_->stepHeld = [this](const img::ActionStep& step) {
        // Jamais une autre forme à la place de celle de l'étape
        if (const QString shape = step.command == "filter.blur.shapeBlur" ? missingBlurShape(step.values) : QString(); !shape.isEmpty())
            return tr("La forme « %1 » de l'étape n'est pas installée : importez son fichier .csh depuis le menu du panneau Formes.").arg(shape);
        // Une étape de Photoshop, sans commande de menu, compte comme une commande qui change l'image
        return waitingRefusal(step.command == img::kActionPhotoshopStep ? QStringLiteral("image.") : QString::fromStdString(step.command));
    };
    actionsPanel_->runCommand = [this](const QString& id) {
        if (id == QLatin1String("image.revealAll") && idleSession()) {
            idleSession()->revealAll();
            return true;
        }
        if (const Session* s = currentSession(); id == QLatin1String("file.saveAs") && s && !s->path().isEmpty() && !actionsPanel_->stepAsks())
            if (const QString kept = keptOriginal(s, s->path()); !kept.isEmpty()) { // l'étape demande sa boîte, ou échoue
                actionsPanel_->setStepRefusal(kept);
                return false;
            }
        updateActions();
        QAction* a = commands_.value(id);
        const bool refused = mixerSwitchRefused(id); // la raison va dans la barre d'état
        if (id == QLatin1String("view.zoomIn") && zoomFull_) return true; // rien de plus à agrandir : l'étape ne rate pas
        // Un effet seul de la Galerie de filtres se joue aussi là où la galerie est refusée, comme par son entrée de menu
        const bool single = std::exchange(singleGalleryStep_, false) && a && !a->isEnabled() && galleryEffects_;
        // Une étape enregistre comme avant, même sans changement (PhotoCraft #29977)
        if (single || (a && id == QLatin1String("file.save") && currentSession())) a->setEnabled(true);
        // Aplatir un Arrière-plan seul n'y change rien, mais l'étape ne rate pas (PhotoCraft #1238)
        const Session* idle = id == QLatin1String("layer.mergeVisible") || id == QLatin1String("layer.flattenImage") ? idleSession() : nullptr;
        if (idle && idle->doc().layerCount() == 1 && idle->doc().layer(0).background) return true;
        if (!a || !a->isEnabled() || !done_.contains(id)) return false;
        a->trigger();
        if (single) {
            if (lastFilter_ && lastFilter_->gallery) lastFilter_->gallery = false;
            updateActions();
        }
        if (id == QLatin1String("file.save") && !actionsPanel_->stepRefusal().isEmpty()) return false; // l'original est gardé
        if (refused) return false;
        return true;
    };
    actionsPanel_->stepStopped = [this] {
        const bool computing = currentSession() && currentSession()->takeStopped();
        return std::exchange(stepSaveStopped_, false) || computing;
    };
    actionsPanel_->runRecorded = [this](const img::ActionStep& step) {
        singleGalleryStep_ = step.command == "filter.filterGallery" && !step.dialog && img::gallery::recorded(step.values).size() == 1;
        return playPhotoshopStep(step);
    };
    {
        auto* group = new QActionGroup(this);
        for (const char* id : kFontPreviewIds) {
            QAction* a = commands_[QLatin1String(id)];
            a->setCheckable(true);
            group->addAction(a);
        }
        setFontPreviewSize(QSettings().value(QStringLiteral("type/fontPreview"), 2).toInt());
    }
    {
        // Texte › Options de langue : Fonctionnalités par défaut, d'Asie orientale ou du Moyen-Orient
        auto* group = new QActionGroup(this);
        const char* ids[] = {"type.languageOptions.defaultFeatures", "type.languageOptions.eastAsianFeatures", "type.languageOptions.middleEasternFeatures"};
        for (const char* id : ids) {
            QAction* a = commands_[QLatin1String(id)];
            a->setCheckable(true);
            group->addAction(a);
        }
        commands_[QLatin1String(ids[std::clamp(QSettings().value(QStringLiteral("type/languageFeatures"), 0).toInt(), 0, 2)])]->setChecked(true);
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

void MainWindow::setFontPreviewSize(int size)
{
    size = std::clamp(size, -1, 4);
    optionsBar_->setFontPreviewSize(size);
    commands_[QLatin1String(kFontPreviewIds[size + 1])]->setChecked(true);
    if (size == 2) QSettings().remove(QStringLiteral("type/fontPreview"));
    else QSettings().setValue(QStringLiteral("type/fontPreview"), size);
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
    const AspectList aspects = AspectList::load();
    for (const auto& [id, ratio] : kPixelAspects) {
        QAction* a = commands_[QLatin1String(id)];
        a->setVisible(aspects.shows(id));
        // Renommé par l'utilisateur : « Nom (facteur) », et son libellé d'origine quand il le perd
        if (!a->property("factoryText").isValid()) a->setProperty("factoryText", a->text());
        const auto own = aspects.renamed.find(QLatin1String(id));
        a->setText(own != aspects.renamed.end() ? AspectList::label(own->toString(), ratio).replace(QLatin1Char('&'), QLatin1String("&&")) : a->property("factoryText").toString());
    }
    for (const auto& [name, ratio] : aspects.saved) {
        QAction* a = menu->addAction(AspectList::label(name, ratio), this, [this, ratio, name] {
            if (CanvasWidget* c = currentCanvas()) c->session()->setPixelAspect(ratio, name, tr("Format des pixels"));
            updateActions();
        });
        a->setCheckable(true);
        a->setData(ratio);
        pixelAspectActions_ << a;
    }
}

// ---------------------------------------------------------------- préférences et raccourcis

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
// mode Masque, sur une seule couche de couleur d'un document RVB, dans un document Bitmap ou en niveaux de gris 8 bits.
// Les couleurs ne changent pas
QColor MainWindow::wellColor(const QColor& c) const
{
    Session* s = currentSession();
    if (!s) return c;
    const std::array<float, 3> rgb = toolRgb(c, false);
    const auto gray = [&](float g) { return QColor::fromRgbF(g, g, g, c.alphaF()); };
    const img::PixelFormat format = s->doc().color.format;
    const img::ColorMode mode = format.mode;
    const bool depth8 = format.sample == img::SampleType::U8, mask = s->inQuickMask() || s->editingMask();
    const int targets = s->colorTarget();
    const bool oneChannel = s->alphaTarget() < 0 && (targets == 1 || targets == 2 || targets == 4);
    // En Lab 8 bits, une couche isolée ou un masque de fusion affiche la pastille en gris (#28562).
    if (mode == img::ColorMode::Lab && depth8 && !s->inQuickMask() && (oneChannel || mask || (s->alphaTarget() >= 0 && !s->spotTarget()))) {
        const auto g = img::swatchGray(rgb, false);
        return g ? gray(*g) : c;
    }
    // Le masque de fusion et le mode Masque d'un document RVB 8 bits montrent ce niveau dans l'espace de travail Gris (#27758)
    if (mask && mode == img::ColorMode::Rgb && depth8)
        if (const auto g = img::swatchGray(rgb, true)) return gray(*g);
    if (mask || (s->grayTarget() && !s->spotTarget())) return gray(std::clamp(img::rgbToGray(rgb), 0.f, 1.f));
    if (mode == img::ColorMode::Duotone)
        if (const auto v = img::swatchInks(s->doc().color, rgb)) return QColor::fromRgbF(std::clamp((*v)[0], 0.f, 1.f), std::clamp((*v)[1], 0.f, 1.f), std::clamp((*v)[2], 0.f, 1.f), c.alphaF());
    const bool channel = mode == img::ColorMode::Rgb && oneChannel;
    if (!channel && mode != img::ColorMode::Bitmap && (mode != img::ColorMode::Grayscale || !depth8)) return c; // (#27767)
    const auto g = img::swatchGray(rgb, channel);
    return g ? gray(*g) : c;
}

void MainWindow::setToolbarLayout(const ToolbarLayout& layout)
{
    layout.save();
    toolBox_->setToolbarLayout(layout);
    rebuildToolShortcuts();
}

std::vector<MainWindow::CommandInfo> MainWindow::commandList()
{
    updateActions();
    std::vector<CommandInfo> out;
    QSet<QString> seen;
    for (const MenuEntry& m : menusForRun(legacyUndo_)) {
        const QString id = QLatin1String(m.id);
        const QAction* a = commands_.value(id);
        if (!a || a->menu() || !done_.contains(id) || seen.contains(id)) continue;
        seen.insert(id);
        out.push_back({id, QString::fromUtf8(m.label()), m.hidden() ? QStringList() : m.path().split(QLatin1Char('/')),
                       a->shortcut().toString(QKeySequence::PortableText), a->isEnabled(), documentActions_.contains(a)});
    }
    for (const PanelCommand& row : panelCommands())
        if (const QString id = QLatin1String(row.id); !seen.contains(id) && done_.contains(id)) {
            seen.insert(id);
            const QAction* a = commands_.value(id);
            out.push_back({id, row.label(), {}, a->shortcut().toString(QKeySequence::PortableText), a->isEnabled(), false});
        }
    return out;
}

void MainWindow::noteRecentCommand(const QString& id)
{
    if (id == QLatin1String("edit.search") || id == recentCommands_.value(0)) return;
    recentCommands_.removeAll(id);
    recentCommands_.prepend(id);
    while (recentCommands_.size() > SearchPanel::kRecents) recentCommands_.removeLast();
    if (searchPanel_) searchPanel_->setRecents(recentCommands_);
}

// Edition › Rechercher : le volet au bord droit de la fenêtre. Il ne prend pas le clavier ; l'accueil le couvre.
void MainWindow::showSearch(bool open)
{
    if (open && !searchPanel_) {
        searchPanel_ = new SearchPanel([this] { return searchEntries(); });
        connect(searchPanel_, &SearchPanel::closeRequested, this, [this] { showSearch(false); });
        connect(searchPanel_, &SearchPanel::pointed, this, &MainWindow::showSearchPlace);
        connect(searchPanel_, &SearchPanel::picked, this, &MainWindow::noteRecentCommand);
        searchPanel_->setRecents(recentCommands_);
        searchDock_ = new QDockWidget(this);
        searchDock_->setObjectName(QStringLiteral("search"));
        searchDock_->setFeatures(QDockWidget::NoDockWidgetFeatures);
        searchDock_->setTitleBarWidget(new QWidget);
        searchDock_->setWidget(searchPanel_);
        addDockWidget(Qt::RightDockWidgetArea, searchDock_);
    }
    searchOpen_ = open;
    optionsBar_->searchButton()->setChecked(open);
    if (!searchDock_) return;
    const bool shown = open && pages_->currentWidget() != home_, focused = searchDock_->isAncestorOf(QApplication::focusWidget());
    searchDock_->setVisible(shown);
    if (!shown && searchPlace_) searchPlace_->hide();
    if (!shown && focused)
        if (CanvasWidget* c = currentCanvas()) c->setFocus();
}

namespace {
// Montre où se trouve un résultat de la recherche ; l'action suivante l'enlève
class PlaceNote : public QLabel {
public:
    explicit PlaceNote(QWidget* parent) : QLabel(parent)
    {
        setObjectName(QStringLiteral("searchPlace"));
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setTextFormat(Qt::PlainText);
        setForegroundRole(QPalette::ToolTipText);
        setBackgroundRole(QPalette::ToolTipBase);
        setAutoFillBackground(true);
        setFrameShape(QFrame::Box);
        setMargin(6);
    }

protected:
    void showEvent(QShowEvent* e) override
    {
        qApp->installEventFilter(this);
        QLabel::showEvent(e);
    }
    void hideEvent(QHideEvent* e) override
    {
        qApp->removeEventFilter(this);
        QLabel::hideEvent(e);
    }
    bool eventFilter(QObject*, QEvent* e) override
    {
        if (e->type() == QEvent::MouseButtonPress || e->type() == QEvent::KeyPress) hide();
        return false;
    }
};
} // namespace

// Un outil à sa case de la barre d'outils, une commande au titre de son menu (PhotoCraft #26896). Rien pour ce que la fenêtre ne
// montre pas, ni pour un paramètre prédéfini.
void MainWindow::showSearchPlace(const SearchEntry& entry)
{
    if (searchPlace_) searchPlace_->hide();
    if (!SearchPanel::locationMarks() || entry.preset) return;
    QRect place;
    QString text;
    const bool tool = entry.id.startsWith(QLatin1String("tool:"));
    if (tool) {
        bool front = false;
        const QToolButton* slot = nullptr;
        for (const auto& group : toolGroups())
            for (const Tool t : group)
                if (entry.id.mid(5) == QLatin1String(toolInfo(t).name)) slot = toolBox_->buttonOf(t, front);
        if (!slot || !slot->isVisible()) return;
        place = QRect(slot->mapTo(this, QPoint()), slot->size());
        if (slot == toolBox_->extrasButton()) text = tr("%1 (Outils supplémentaires, bouton « … »)").arg(entry.title);
        else text = front ? entry.title : tr("%1 (cliquer et maintenir pour le montrer)").arg(entry.title);
    } else {
        if (!menuBar_->isVisible()) return;
        const QStringList path = entry.where.split(QStringLiteral(" › "));
        for (QAction* menu : menuBar_->actions())
            if (QString(menu->text()).remove(QLatin1Char('&')) == path.front()) place = menuBar_->actionGeometry(menu);
        if (place.isEmpty()) return;
        place.moveTopLeft(menuBar_->mapTo(this, place.topLeft()));
        text = entry.where + QStringLiteral(" › ") + QString(entry.title).remove(QChar(0x2026));
    }
    if (!searchPlace_) searchPlace_ = new PlaceNote(this);
    const int right = searchDock_->isVisible() ? searchDock_->x() : width();
    const int room = right - (tool ? place.right() + 8 : 0) - 4;
    if (room <= 0) return;
    searchPlace_->setText(text);
    searchPlace_->setMaximumWidth(room);
    searchPlace_->setWordWrap(searchPlace_->fontMetrics().horizontalAdvance(text) + 2 * (searchPlace_->margin() + searchPlace_->frameWidth()) > room);
    searchPlace_->adjustSize();
    const QSize size = searchPlace_->size();
    const QPoint at = tool ? QPoint(place.right() + 8, place.center().y() - size.height() / 2) : QPoint(place.left(), place.bottom() + 6);
    searchPlace_->move(std::max(0, std::min(at.x(), right - size.width() - 4)), std::clamp(at.y(), 0, std::max(0, height() - size.height())));
    searchPlace_->show();
    searchPlace_->raise();
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0) && QT_CONFIG(accessibility)
    if (QAccessible::isActive()) {
        QAccessibleAnnouncementEvent message(searchPlace_, text);
        QAccessible::updateAccessibility(&message);
    }
#endif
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
        e.shortcut = theme::shownKeys(a->shortcut());
        e.icon = a->icon();
        e.enabled = a->isEnabled();
        e.english = QString::fromUtf8(m.labelEn);
        e.id = id;
        e.run = [a] { a->trigger(); };
        // Un panneau trouvé se montre, même s'il est déjà ouvert derrière un autre
        if (const QString panel = id.startsWith(QLatin1String("window.panel.")) ? id.mid(13) : QString(); docks_.contains(panel))
            e.run = [this, panel] { showPanel(panel); };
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
            e.id = QStringLiteral("tool:") + QString::fromLatin1(toolInfo(t).name);
            e.run = [this, t] { setTool(t); };
            out.push_back(std::move(e));
        }
    // Les paramètres prédéfinis : les choisir ici fait ce que fait un clic dans leur panneau
    const auto preset = [&out](const std::string& name, const QStringList& where, std::function<QIcon()> thumbnail, std::function<void()> run, bool enabled = true) {
        SearchEntry e;
        e.title = QString::fromStdString(name);
        e.where = where.join(QStringLiteral(" › "));
        e.enabled = enabled;
        e.run = std::move(run);
        e.preset = true;
        e.id = QStringLiteral("preset:") + e.where + QLatin1Char('/') + e.title;
        e.thumbnail = std::move(thumbnail);
        out.push_back(std::move(e));
    };
    const QSize small(32, 32);
    const auto kinds = [](const char* name) { return QCoreApplication::translate("PresetManagerDialog", name); };
    const BrushLibrary& brushes = BrushLibrary::instance();
    for (int i = 0; i < brushes.count(); ++i) {
        const img::BrushPreset& b = *brushes.at(i);
        QStringList where{kinds("Formes")};
        if (!b.group.empty()) where << QString::fromStdString(b.group);
        for (const std::string& folder : b.folder) where << QString::fromStdString(folder);
        preset(b.name, where, [i] { return BrushLibrary::instance().thumbnail(i, 64, 32); }, [this, i] { brushesPanel_->choose(i); });
    }
    if (auto* picker = docks_[QStringLiteral("shapes")]->findChild<ShapePicker*>())
        for (const auto& group : ShapeLibrary::instance().groups())
            for (const auto& s : group.items)
                preset(s.name, {kinds("Formes personnalisées"), QString::fromStdString(group.name)}, [path = s.path, small] { return shapeIcon(path, small); },
                       [picker, s] { emit picker->chosen(s); });
    const auto rgb = [](const QColor& c) { return std::array<float, 3>{c.redF(), c.greenF(), c.blueF()}; };
    const std::function<void(const img::GradientGroup&, QStringList)> gradients = [&](const img::GradientGroup& group, QStringList where) {
        where << QString::fromStdString(group.name);
        for (const auto& sub : group.subgroups) gradients(sub, where);
        for (const auto& g : group.items)
            preset(g.name, where, [g, small, front = rgb(tools_.foreground), back = rgb(tools_.background)] { return gradientPresetIcon(img::resolveGradient(g, front, back), small); },
                   [this, g] { emit gradientsPanel_->chosen(g); });
    };
    for (const auto& group : GradientStore::instance().groups()) gradients(group, {tr("Dégradés")});
    if (auto* picker = docks_[QStringLiteral("patterns")]->findChild<PatternPicker*>())
        for (const auto& group : PatternLibrary::instance().groups())
            for (const auto& item : group.items) {
                const auto p = std::make_shared<const img::Pattern>(item);
                preset(p->name, {tr("Motifs"), QString::fromStdString(group.name)}, [p, small] { return patternIcon(*p, small); }, [picker, p] { emit picker->chosen(*p); });
            }
    const bool styleable = stylesPanel_->styleable();
    for (const auto& group : StyleLibrary::instance().groups())
        for (const auto& s : group.items)
            preset(s.name, group.name.empty() ? QStringList{tr("Styles")} : QStringList{tr("Styles"), QString::fromStdString(group.name)}, [s] { return styleIcon(s, 32); }, [this, s] { emit stylesPanel_->chosen(s, false); }, styleable);
    if (auto* swatches = docks_[QStringLiteral("swatches")]->findChild<SwatchesPanel*>()) {
        const auto& groups = SwatchStore::instance().groups();
        for (int g = 0; g < static_cast<int>(groups.size()); ++g)
            for (int i = 0; i < static_cast<int>(groups[static_cast<size_t>(g)].entries.size()); ++i) {
                const img::SwatchEntry& s = groups[static_cast<size_t>(g)].entries[static_cast<size_t>(i)];
                if (!s.colorOf()) continue;
                preset(s.name, {tr("Nuancier"), QString::fromStdString(groups[static_cast<size_t>(g)].name)},
                       [color = SwatchStore::display(s), small] {
                           QPixmap chip(small);
                           chip.fill(color);
                           return QIcon(chip);
                       },
                       [swatches, g, i] { swatches->choose({g, i}); });
            }
    }
    const auto& toolPresets = ToolPresetLibrary::instance().presets();
    for (int i = 0; i < static_cast<int>(toolPresets.size()); ++i) {
        const ToolPreset& p = toolPresets[static_cast<size_t>(i)];
        preset(p.name.toStdString(), {tr("Outils prédéfinis"), toolName(p.tool)}, [icon = toolInfo(p.tool).icon] { return icons::get(QLatin1String(icon)); },
               [this, i] { chooseToolPreset(i); }, toolInfo(p.tool).done);
    }
    return out;
}

void MainWindow::openPreferences(int page)
{
    // Tracé : les Options de tracé de l'engrenage, un seul réglage (PhotoCraft #18995)
    prefs_.pathColor = tools_.pathColor;
    prefs_.pathWidth = tools_.pathThickness;
    Preferences p = prefs_;
    const bool accepted = askPreferences(this, p, page, [this](bool on) { area_->setLargeTabs(on); }, [this](const Preferences& draft) { showChecker(draft); },
                                         [this] { refreshWorkspaceMenu(); });
    showChecker(accepted ? p : prefs_);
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
    ColorMenu::showColors = prefs_.showMenuColors;
    prefs_.save();
    applyPreferences();
    if (tools_.textUnits.kind != prefs_.typeUnit || tools_.textUnits.points != Preferences::pointsPerInch()) {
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

// Le damier de la transparence, montré aussi pendant le choix dans la boîte ouverte (PhotoCraft #25998)
void MainWindow::showChecker(const Preferences& prefs)
{
    const Checkerboard checker = Checkerboard::from(prefs);
    if (checker == Checkerboard::current) return;
    Checkerboard::current = checker;
    for (int i = 0; i < tabs_->count(); ++i)
        if (auto* c = canvasAt(i)) c->refreshChecker();
    if (layersPanel_) layersPanel_->refresh();
}

void MainWindow::applyPreferences()
{
    updateGalleryMenus();
    if (recovery_) recovery_->configure(prefs_);
    if (prefs_.autoUpdateDocuments && !diskWatch_) diskWatch_ = new DiskWatch(this);
    if (diskWatch_) diskWatch_->setOn(prefs_.autoUpdateDocuments);
    if (scratch_) scratch_->configure(prefs_);
    if (area_) {
        area_->setLargeTabs(prefs_.largeTabs);
        area_->setDocking(prefs_.dockFloatingWindows);
    }
    applyPasteboards();
    if (propertiesPanel_) propertiesPanel_->setRulerUnit(prefs_.rulerUnit);
    if (optionsBar_) optionsBar_->setRulerUnit(prefs_.rulerUnit), optionsBar_->setNarrow(prefs_.narrowOptions);
    if (histogramPanel_) histogramPanel_->setCacheLevels(prefs_.cacheLevels);
    img::History::defaultLimit = prefs_.historyStates;
    for (int i = 0; i < tabs_->count(); ++i)
        if (auto* c = canvasAt(i)) c->session()->setHistoryLimit(prefs_.historyStates);
    showChecker(prefs_);
    LayersPanel::rolloverColor = prefs_.hoverPanelColor;
    if (img::channelsInColor() != prefs_.channelsInColor) {
        img::setChannelsInColor(prefs_.channelsInColor);
        for (CanvasWidget* c : findChildren<CanvasWidget*>()) c->channelsTintChanged();
        if (channelsPanel_) channelsPanel_->refresh();
    }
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
    if (std::exchange(ColorPanel::dynamicSliders, prefs_.dynamicColorSliders) != prefs_.dynamicColorSliders && colorPanel_) colorPanel_->update();
    updateWindowTitle();
    tools_.wheelZooms = prefs_.wheelZooms;
    toolBox_->shiftKeyForSwitch = prefs_.shiftKeyForTools;
    toolBox_->setGroupsOnHover(prefs_.toolGroupsOnHover);
    tools_.animatedZoom = prefs_.animatedZoom;
    tools_.outlineLayerDrags = prefs_.outlineLayerDrags;
    tools_.flickPanning = prefs_.flickPanning;
    if (std::exchange(tools_.overscroll, prefs_.overscroll) != prefs_.overscroll && tabs_)
        for (int i = 0; i < tabs_->count(); ++i)
            if (CanvasWidget* c = canvasAt(i)) c->overscrollChanged();
    tools_.zoomResizesWindows = prefs_.zoomResizesWindows;
    tools_.zoomClickedToCenter = prefs_.zoomClickedToCenter;
    tools_.textPrefs = {prefs_.textAutoSize, prefs_.textEscCommits, prefs_.textPlaceholder, prefs_.textAlternates, prefs_.textSpelling,
                        prefs_.textAutoLists};
    for (int i = 0; i < tabs_->count(); ++i)
        if (auto* canvas = canvasAt(i)) canvas->refreshSpelling();
    tools_.createNewLayerWhenBrushing = prefs_.createNewLayerWhenBrushing;
    tools_.hudColorPicker = prefs_.hudColorPicker;
    tools_.imageInterpolation = prefs_.interpolation();
    tools_.followInterpolation();
    tools_.arrowsRotateTip = prefs_.arrowsRotateTip;
    tools_.hudVariesHardness = prefs_.hudVariesHardness;
    tools_.hudKeepsOpacity = prefs_.hudKeepsOpacity;
    tools_.tabletPressure = prefs_.tabletPressure;
    tools_.pressureCurve = prefs_.pressureCurve;
    tools_.eraserTipFromBrush = prefs_.eraserTipFromBrush;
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
            for (const auto& key : taskspaces::find(id) ? QStringList() : settings.value(id).toStringList()) {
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
                caption += QLatin1Char('\t') + theme::shownKeys(QKeySequence(primary));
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
        a->setText(adjustmentLabel(id, label));
        a->setShortcuts(shortcuts);
    } else {
        // Commande pas encore faite : son raccourci est montré mais pas actif, la touche reste libre.
        a->setText(keys.isEmpty() ? label : label + QLatin1Char('\t') + theme::shownKeys(QKeySequence(keys)));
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
    // Le raccourci de Nouveau calque avec Alt en plus fait le calque sans la boîte (PhotoCraft #4794)
    if (!newLayerAtOnce_) {
        newLayerAtOnce_ = new QAction(this);
        newLayerAtOnce_->setObjectName(QStringLiteral("newLayerAtOnce"));
        addAction(newLayerAtOnce_);
        connect(newLayerAtOnce_, &QAction::triggered, this, [this] {
            Session* s = idleSession();
            if (!s || !commands_.value(QStringLiteral("layer.new.layer"))->isEnabled() || !s->layerModeRefusal().isEmpty()) return;
            s->addLayer();
            recorder::command("layer.new.layer", {img::atn::value({.kind = recorder::Kind::NewLayer, .v = {double(img::BlendMode::Normal), 100}})}, true);
        });
    }
    QList<QKeySequence> keys;
    for (const QKeySequence& k : commands_.value(QStringLiteral("layer.new.layer"))->shortcuts()) {
        if (k.count() != 1 || (k[0].keyboardModifiers() & Qt::AltModifier)) continue;
        const QKeyCombination chord(k[0].keyboardModifiers() | Qt::AltModifier, k[0].key());
        if (!taken.contains(chord)) keys << QKeySequence(chord);
    }
    newLayerAtOnce_->setShortcuts(keys);
    // Transformation manuelle et Répéter, avec Alt en plus : sur une copie (PhotoCraft #352)
    for (const bool again : {false, true}) {
        QAction*& copy = transformCopies_[again];
        if (!copy) {
            copy = new QAction(this);
            copy->setObjectName(again ? QStringLiteral("transformAgainCopy") : QStringLiteral("freeTransformCopy"));
            addAction(copy);
            connect(copy, &QAction::triggered, this, [this, again] { again ? repeatTransformCopy() : startTransformCopy(); });
        }
        QList<QKeySequence> chords;
        for (const QKeySequence& k : commands_.value(again ? QStringLiteral("edit.transform.again") : QStringLiteral("edit.freeTransform"))->shortcuts()) {
            if (k.count() != 1 || (k[0].keyboardModifiers() & Qt::AltModifier)) continue;
            const QKeyCombination chord(k[0].keyboardModifiers() | Qt::AltModifier, k[0].key());
            if (!taken.contains(chord)) chords << QKeySequence(chord);
        }
        copy->setShortcuts(chords);
    }
    // Le raccourci d'un réglage avec Alt en plus ouvre sa boîte aux derniers réglages (PhotoCraft #8900)
    for (const char* name : {"levels", "curves", "hueSaturation", "colorBalance", "brightnessContrast", "exposure", "vibrance", "photoFilter", "channelMixer",
                             "selectiveColor", "colorLookup", "gradientMap", "threshold", "posterize", "shadowsHighlights", "hdrToning", "replaceColor", "matchColor"}) {
        const QString id = QStringLiteral("image.adjustments.") + QLatin1String(name);
        QAction* command = commands_.value(id);
        if (!command) continue;
        QAction*& again = adjustAgain_[id];
        if (!again) {
            again = new QAction(this);
            again->setObjectName(QStringLiteral("lastSettings.") + QLatin1String(name));
            addAction(again);
            connect(again, &QAction::triggered, this, [this, id] {
                const QScopedValueRollback last(lastAdjustment_, true);
                if (QAction* a = commands_.value(id); a && a->isEnabled()) a->trigger();
            });
        }
        QList<QKeySequence> chords;
        for (const QKeySequence& k : command->shortcuts()) {
            if (k.count() != 1 || !(k[0].keyboardModifiers() & Qt::ControlModifier) || (k[0].keyboardModifiers() & Qt::AltModifier)) continue;
            const QKeyCombination chord(k[0].keyboardModifiers() | Qt::AltModifier, k[0].key());
            if (!taken.contains(chord)) chords << QKeySequence(chord);
        }
        again->setShortcuts(chords);
    }
}

void MainWindow::applyMenuCustomization()
{
    const QSettings s;
    const QStringList hidden = s.value(QStringLiteral("menus/hidden")).toStringList();
    const QVariantMap colors = s.value(QStringLiteral("menus/colors")).toMap();
    for (auto it = commands_.constBegin(); it != commands_.constEnd(); ++it) {
        QAction* a = it.value();
        a->setProperty(ColorMenu::kHidden, hidden.contains(it.key()) && ColorMenu::hideable(it.key()));
        a->setProperty(ColorMenu::kColor, colors.value(it.key(), 0).toInt());
    }
    for (const Submenu& m : submenus_) {
        m.action->setProperty(ColorMenu::kHidden, hidden.contains(m.id) && ColorMenu::hideable(m.id));
        m.action->setProperty(ColorMenu::kColor, colors.value(m.id, 0).toInt());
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
        // Un espace de travail prédéfini supprimé quitte l'onglet Menus, et la liste s'il n'a pas de touche (PhotoCraft #26020)
        const bool deleted = id.startsWith(QLatin1String("window.workspace.")) && deletedWorkspaces().contains(id.mid(17));
        if (deleted && keys.isEmpty() && alternateKeys_.value(id).isEmpty()) continue;
        entries.push_back({id, e.path(), labels_.value(id), defaultKeys_.value(id), keys, a->property(ColorMenu::kHidden).toBool(),
                           a->property(ColorMenu::kColor).toInt()});
        entries.back().importNames = {QString::fromUtf8(e.labelEn), QString::fromUtf8(e.labelFr)};
        if (legacyUndo_ && id == "edit.toggleLastState") entries.back().importNames << "Toggle Last State" << QStringLiteral("Basculer vers le dernier état");
        entries.back().shortcutOnly = e.hidden();
        entries.back().panelOnly = deleted;
        entries.back().toolCommand = id.startsWith(QLatin1String("brush.mixer.")) || id.startsWith(QLatin1String("tools."));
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
    // Les touches des espaces de travail (PhotoCraft #25170)
    const QSettings settings;
    for (const auto& k : taskspaces::all()) {
        const auto usual = taskspaces::defaults(k);
        ShortcutEntry e{QLatin1String(k.id), taskspaces::path(k), QCoreApplication::translate("ShortcutsDialog", k.label), usual.first(), {}};
        e.shortcutOnly = e.panelOnly = true;
        e.scope = QLatin1String(k.scope);
        e.scopeTool = k.tool;
        e.same = k.same;
        e.setBindings(QStringList{settings.value(QStringLiteral("shortcuts/") + e.id, usual.first()).toString()} +
                      settings.value(QStringLiteral("alternateShortcuts/") + e.id, usual.mid(1)).toStringList());
        entries.push_back(e);
    }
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
    panelMenus.applyToAll = shortcutsApplyToAll_;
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
    for (const Submenu& m : submenus_)
        panelMenus.submenus.push_back({m.id, m.path, m.path.section(u'/', -1), {}, {}, m.action->property(ColorMenu::kHidden).toBool(), m.action->property(ColorMenu::kColor).toInt()});
    const auto result = askShortcuts(this, shortcutEntries(), tab, shortcutCategory_, incoming, legacyUndo_, &panelMenus);
    menusKind_ = panelMenus.shown;
    shortcutsApplyToAll_ = panelMenus.applyToAll;
    if (!result) return;
    // Onglet Menus : seules les commandes masquées et colorées sont enregistrées
    QStringList hidden;
    QVariantMap colors;
    for (const auto* list : {&*result, &std::as_const(panelMenus.rows), &std::as_const(panelMenus.submenus)})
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

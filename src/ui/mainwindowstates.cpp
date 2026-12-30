// Disponibilité, noms et coches des commandes.
#include "mainwindow.h"
#include "mainwindow_p.h"
#include "mainwindowmenus_p.h"
#include "mainwindowaspects_p.h"

#include "actionspanel.h"
#include "canvaswidget.h"
#include "characterpanel.h"
#include "colormenu.h"
#include "colorwell.h"
#include "core/artboard.h"
#include "core/blendnative.h"
#include "core/filtergallery.h"
#include "core/frame.h"
#include "core/frequency.h"
#include "core/history.h"
#include "core/layercss.h"
#include "core/mockup.h"
#include "core/psd/psddata.h"
#include "core/scancrop.h"
#include "core/smartobject.h"
#include "documentarea.h"
#include "infopanel.h"
#include "layerspanel.h"
#include "lensbatch.h"
#include "optionsbar.h"
#include "propertiespanel.h"
#include "session.h"
#include "smartlink.h"
#include "stylepicker.h"
#include "toolbox.h"

#include <QCheckBox>
#include <QMessageBox>
#include <QTimer>
#include <QSettings>
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QMenu>
#include <QMimeData>
#include <QObject>
#include <QScopeGuard>
#include <QStatusBar>
#include <QString>
#include <QStringView>
#include <QToolButton>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iterator>
#include <optional>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace mainwindow;

// Boîte de transformation ouverte : tout le menu Calque est grisé, ses commandes porteraient sur les calques d'avant la boîte
// (PhotoCraft #27896)
void MainWindow::greyLayerMenu()
{
    const CanvasWidget* c = currentCanvas();
    const bool transforming = c && c->isTransforming() && !c->isPuppetWarping() && !c->isPerspectiveWarping(), typing = c && c->isEditingText();
    // Enregistrer pour le web lit le document sans la transformation en cours (PhotoCraft #6737)
    if (c && c->isTransforming()) commands_[QStringLiteral("file.export.saveForWebLegacy")]->setEnabled(false);
    if (transforming)
        for (const MenuEntry& e : menusForRun()) {
            const std::string_view path(e.hidden() ? e.pathEn + 1 : e.pathEn);
            if (path != "Layer" && !path.starts_with("Layer/")) continue;
            if (QAction* a = commands_.value(QLatin1String(e.id))) a->setEnabled(false);
        }
    // Pendant la saisie d'un texte, les commandes sur le calque entier, et les sous-menus qui n'ont plus rien d'autre
    // (PhotoCraft #32918)
    if (typing)
        for (const auto& [id, action] : commands_.asKeyValueRange())
            if (greyedWhileTyping(id)) action->setEnabled(false);
    // Le menu Image ne garde que Taille de la zone de travail (PhotoCraft #30411)
    if (typing)
        for (const MenuEntry& e : menusForRun()) {
            const std::string_view path(e.hidden() ? e.pathEn + 1 : e.pathEn);
            if ((path != "Image" && !path.starts_with("Image/")) || std::string_view(e.id) == "image.canvasSize") continue;
            if (QAction* a = commands_.value(QLatin1String(e.id))) a->setEnabled(false);
        }
    if (!layerMenu_) return;
    const std::function<bool(const QMenu*)> live = [&](const QMenu* menu) {
        return std::ranges::any_of(menu->actions(), [&](const QAction* a) { return a->menu() ? live(a->menu()) : !a->isSeparator() && a->isEnabled(); });
    };
    // Masque de fusion : grisé en entier sans calque choisi, avec plusieurs, ou sur un calque tout verrouillé par lui-même. Les
    // raccourcis, les actions et le panneau Calques gardent leurs commandes (PhotoCraft #30512)
    const Session* s = currentSession();
    const std::vector<int> chosen = s ? s->doc().selectedLayers() : std::vector<int>{};
    const bool masks = !s || (chosen.size() == 1 && !(s->doc().layer(chosen[0]).locks & img::LockAll));
    const QAction* firstMask = commands_.value(QStringLiteral("layer.layerMask.revealAll"));
    for (QAction* a : layerMenu_->actions())
        if (a->menu()) a->setEnabled((!typing || live(a->menu())) && (masks || !a->menu()->actions().contains(firstMask)));
}

// Un sous-menu dont toutes les commandes sont grisées l'est aussi (PhotoCraft #1984). Restent à part les menus remplis à leur
// ouverture, et ceux du menu Texte qui suivent les traits de la police
void MainWindow::greySubmenus()
{
    const std::function<bool(const QMenu*)> live = [&](const QMenu* menu) {
        return std::ranges::any_of(menu->actions(), [&](const QAction* a) { return a->menu() ? live(a->menu()) : !a->isSeparator() && a->isEnabled(); });
    };
    for (const Submenu& m : submenus_) {
        const QMenu* menu = m.action->menu();
        if (menu == recentMenu_ || menu == openTypeMenu_ || menu == numeralsMenu_ || menu == stylisticSetsMenu_ || menu->isEmpty()) continue;
        const bool held = layerMenu_ && layerMenu_->actions().contains(m.action) && !m.action->isEnabled(); // grisé par greyLayerMenu
        // Repères et Magnétisme : jamais sans document, quoi que leurs cases permettent (PhotoCraft #31241)
        const bool off = !currentCanvas() && (m.id == QLatin1String("View > Guides") || m.id == QLatin1String("View > Snap To"));
        m.action->setEnabled(!held && !off && live(menu));
    }
}

// Ce qui marche encore pendant que des traits de l'outil Retirer attendent (PhotoCraft #33029, retouch_ui/wait.rs) : ni un
// menu ni un raccourci ne doit changer l'image sous les traits, ou les abandonner
bool MainWindow::heldByRemove(const QString& id) const
{
    const qsizetype dot = id.indexOf(QLatin1Char('.'));
    const QStringView menu = QStringView(id).first(std::max<qsizetype>(dot, 0)), item = QStringView(id).sliced(dot + 1);
    const auto is = [item](std::initializer_list<const char*> names) {
        return std::ranges::any_of(names, [item](const char* n) { return item == QLatin1String(n); });
    };
    const auto starts = [item](std::initializer_list<const char*> names) {
        return std::ranges::any_of(names, [item](const char* n) { return item.startsWith(QLatin1String(n)); });
    };
    for (const char* whole : {"image", "layer", "type", "select", "filter", "workspace", "plugins"})
        if (menu == QLatin1String(whole)) return true;
    if (menu == QLatin1String("file")) return !is({"close", "save", "saveAs", "saveACopy", "exit"}) && !starts({"openRecent."});
    // Annuler reprend le dernier trait ; en mode d'annulation ancien, c'est la bascule qui porte Ctrl+Z
    if (menu == QLatin1String("edit")) return !is({"undo", "search"}) && !(legacyUndo_ && is({"toggleLastState"}));
    if (menu == QLatin1String("view"))
        return starts({"proofSetup", "pixelAspectRatio", "thirtyTwoBitPreviewOptions", "patternPreview", "screenMode.", "newGuide", "clear"}) ||
               is({"editSelectedGuides", "show.showExtrasOptions"});
    if (menu == QLatin1String("window")) return starts({"arrange.", "workspace."}) || is({"nextDocument", "previousDocument", "panel.adjustments", "panel.contextualTaskBar"});
    if (menu == QLatin1String("help")) return is({"about", "systemInfo"});
    if (menu == QLatin1String("history")) return is({"stepForward", "stepBackward", "newDocument"});
    return false;
}

// Les panneaux qui retouchent attendent la fin de la comparaison : leurs curseurs ne montrent rien, et un appui en dit la raison
// (PhotoCraft #28255). Le panneau Calques, lui, la finit
void MainWindow::holdPanels(bool on)
{
    for (const char* id : {"properties", "history", "channels", "paths", "layerComps", "adjustments", "styles", "timeline"})
        if (QWidget* w = panel(QLatin1String(id))) {
            if (on ? w->isEnabled() : heldPanels_.contains(w)) w->setEnabled(!on);
            if (on && !w->isEnabled()) heldPanels_ << w;
        }
    if (!on) heldPanels_.clear();
}

static QString compareRefusal() { return MainWindow::tr("Cette commande attend la fin de la comparaison avec l'original : Échap la quitte."); }

bool MainWindow::heldPanelPressed(const QWidget* at)
{
    if (!comparing() || std::ranges::none_of(heldPanels_, [at](const QPointer<QWidget>& w) { return w && (w == at || w->isAncestorOf(at)); })) return false;
    statusBar()->showMessage(compareRefusal(), 5000);
    return true;
}

bool MainWindow::comparing() const { return compareCanvas_ && compareCanvas_->comparing(); }

void MainWindow::startCompare()
{
    CanvasWidget* c = currentCanvas();
    // Une action en pause perdrait ses étapes suivantes, que la comparaison retient (PhotoCraft #28255)
    if (!c || comparing() || (actionsPanel_ && actionsPanel_->playing()) || !c->startCompare()) return;
    const Tool before = tools_.tool;
    compareCanvas_ = c;
    compareTool_ = before;
    optionsBar_->showCompareView(static_cast<int>(c->compareShown()), c->compareSplits());
    optionsBar_->setComparing(true);
    holdPanels(true);
    setTool(QSettings().value(QStringLiteral("compare/zoom"), false).toBool() ? Tool::Zoom : Tool::Hand); // celui de la dernière fois
    const auto view = c->compareShown();
    statusBar()->showMessage(view == CanvasWidget::CompareView::LeftRight   ? tr("L'original est à gauche de la ligne. Échap quitte la comparaison.")
                             : view == CanvasWidget::CompareView::TopBottom ? tr("L'original est au-dessus de la ligne. Échap quitte la comparaison.")
                                                                            : tr("L'original est affiché seul. Échap quitte la comparaison."), 5000);
    updateActions();
    // Un document converti n'a pas la vue divisée choisie : dit une fois par séance (PhotoCraft #28254)
    const QString key = QStringLiteral("dialogs/compareConvertedSkip");
    if (CanvasWidget::compareView() == CanvasWidget::CompareView::Single || !c->compareConverted() || compareConvertedTold_ || QSettings().value(key).toBool()) return;
    compareConvertedTold_ = true;
    auto* box = new QMessageBox(QMessageBox::Information, tr("Comparer avec l'original"),
                                tr("Les vues divisées ne sont pas disponibles : le mode de couleur ou le nombre de bits de ce document a changé depuis son ouverture. "
                                   "Seul l'original est affiché."),
                                QMessageBox::Ok, this);
    box->setObjectName(QStringLiteral("compareConverted"));
    box->setAttribute(Qt::WA_DeleteOnClose);
    auto* skip = new QCheckBox(tr("Ne plus afficher"));
    box->setCheckBox(skip);
    connect(box, &QDialog::finished, this, [this, skip, key] {
        if (skip->isChecked()) QSettings().setValue(key, true);
        QTimer::singleShot(0, this, &MainWindow::updateTaskBar); // la boîte cachait la barre
    });
    box->open();
}

void MainWindow::chooseCompareView(int view)
{
    if (!compareCanvas_) return;
    compareCanvas_->setCompareView(static_cast<CanvasWidget::CompareView>(view));
    const int shown = static_cast<int>(compareCanvas_->compareShown());
    optionsBar_->showCompareView(shown, compareCanvas_->compareSplits());
    updateTaskBar();
}

void MainWindow::endCompare(bool restoreTool)
{
    CanvasWidget* c = std::exchange(compareCanvas_, nullptr);
    if (!c) return;
    if (restoreTool && (tools_.tool == Tool::Hand || tools_.tool == Tool::Zoom)) QSettings().setValue(QStringLiteral("compare/zoom"), tools_.tool == Tool::Zoom);
    c->endCompare();
    optionsBar_->setComparing(false);
    holdPanels(false);
    if (restoreTool && (tools_.tool == Tool::Hand || tools_.tool == Tool::Zoom)) setTool(compareTool_);
    updateActions();
}

QString MainWindow::waitingRefusal(const QString& id) const
{
    // La comparaison laisse les panneaux, la barre des tâches, les autres documents et l'aide (PhotoCraft #28255)
    const auto free = [&id] {
        return id.startsWith(QLatin1String("window.panel.")) || id.startsWith(QLatin1String("help.")) || id == QLatin1String("window.nextDocument") ||
               id == QLatin1String("window.previousDocument");
    };
    if (comparing() && ((heldByRemove(id) && !free()) || id == QLatin1String("edit.undo") || id == QLatin1String("edit.toggleLastState")))
        return compareRefusal();
    const CanvasWidget* c = currentCanvas();
    return c && c->removeWaiting() > 0 && heldByRemove(id) ? tr("Appliquez ou réinitialisez d'abord les traits de l'outil Retirer.") : QString();
}

// Vrai, avec la raison dans la barre d'état, tant que des traits de l'outil Retirer attendent
bool MainWindow::removeHolds()
{
    CanvasWidget* c = currentCanvas();
    if (!c || !c->removeLive()) return false;
    statusBar()->showMessage(tr("Appliquez ou réinitialisez d'abord les traits de l'outil Retirer."), 5000);
    return true;
}

void MainWindow::releaseRemoveHold()
{
    for (QAction* a : std::exchange(heldByRemove_, {})) a->setEnabled(true); // updateActions ne règle pas toutes les commandes
    if (CanvasWidget* c = currentCanvas()) c->removeLive(); // un autre calque ou une autre cible a pu les abandonner
}

void MainWindow::holdForRemove()
{
    const CanvasWidget* c = currentCanvas();
    if (!c || (c->removeWaiting() == 0 && !comparing())) return;
    for (const auto& [id, action] : commands_.asKeyValueRange())
        if (action->isEnabled() && !waitingRefusal(id).isEmpty()) {
            action->setEnabled(false);
            heldByRemove_ << action;
        }
}

bool MainWindow::bitmapRefuses(const QString& id)
{
    return (id.startsWith(QLatin1String("filter.")) || id.startsWith(QLatin1String("image.adjustments."))) && id != QLatin1String("image.adjustments.invert");
}

// Les grisages qui passent après tous les autres : le mode Masque, Multicouche et Bitmap, l'arrière-plan seul
void MainWindow::greyByMode()
{
    const Session* s = currentSession();
    if (!s) return;
    // Les couleurs, les calques et l'image entière n'ont pas de sens sur un masque : grisés en mode Masque (PhotoCraft #31697)
    if (s->inQuickMask()) {
        for (const auto& [id, action] : commands_.asKeyValueRange())
            if (id.startsWith(QLatin1String("image.mode.")) || id.startsWith(QLatin1String("layer.matting."))) action->setEnabled(false);
        for (const char* id : {"select.colorRange", "select.focusArea", "select.subject", "select.sky", "image.autoColor", "image.applyImage", "image.calculations",
                               "image.adjustments.exposure", "image.adjustments.vibrance", "image.adjustments.hueSaturation", "image.adjustments.colorBalance",
                               "image.adjustments.blackWhite", "image.adjustments.photoFilter", "image.adjustments.channelMixer", "image.adjustments.colorLookup",
                               "image.adjustments.gradientMap", "image.adjustments.selectiveColor", "image.adjustments.desaturate", "image.adjustments.matchColor",
                               "edit.copyMerged", "edit.stroke", "edit.contentAwareScale", "edit.puppetWarp", "edit.perspectiveWarp", "layer.createClippingMask",
                               "layer.mergeLayers"})
            commands_[QLatin1String(id)]->setEnabled(false);
    }
    if (const auto mode = s->doc().color.format.mode; mode == img::ColorMode::Indexed || mode == img::ColorMode::Bitmap)
        commands_[QStringLiteral("select.focusArea")]->setEnabled(false); // PhotoCraft #27013
    // Multicouche n'a pas d'image composite à lire ; Plage de couleurs reste (PhotoCraft #28417), sauf en Bitmap (#26952)
    if (s->doc().color.format.mode == img::ColorMode::Multichannel)
        for (const char* id : {"select.focusArea", "select.subject", "select.sky", "select.selectAndMask"}) commands_[QLatin1String(id)]->setEnabled(false);
    // Toutes les encres ciblées : ces commandes demandent une seule couche (PhotoCraft #19850)
    if (s->allInks()) {
        for (const auto& [id, action] : commands_.asKeyValueRange())
            if (id.startsWith(QLatin1String("edit.transform."))) action->setEnabled(false);
        for (const char* id : {"edit.cut", "edit.copy", "edit.stroke", "edit.freeTransform", "edit.contentAwareScale", "edit.puppetWarp",
                               "edit.perspectiveWarp", "image.applyImage", "image.autoColor"})
            commands_[QLatin1String(id)]->setEnabled(false);
    }
    // Sujet et Ciel ne lisent ni les couleurs indexées ni le Bitmap ; Étendre et Généraliser, pas le Bitmap (PhotoCraft #31849)
    if (const img::ColorMode mode = s->doc().color.format.mode; mode == img::ColorMode::Indexed || mode == img::ColorMode::Bitmap) {
        for (const char* id : {"select.subject", "select.sky"}) commands_[QLatin1String(id)]->setEnabled(false);
        if (mode == img::ColorMode::Bitmap)
            for (const char* id : {"select.colorRange", "select.grow", "select.similar"}) commands_[QLatin1String(id)]->setEnabled(false);
    }
    // Un document Bitmap n'a que du noir et du blanc : ni filtre, ni réglage, ni module, sauf Négatif (PhotoCraft #10484)
    if (s->doc().color.format.mode == img::ColorMode::Bitmap) {
        for (const auto& [id, action] : commands_.asKeyValueRange())
            if (bitmapRefuses(id)) action->setEnabled(false);
        for (QAction* plugin : pluginActions_) plugin->setEnabled(false);
    }
    if (!s->canGroupLayers()) commands_[QStringLiteral("layer.groupLayers")]->setEnabled(false);
}

void MainWindow::updateActions()
{
    releaseRemoveHold();
    const auto last = qScopeGuard([this] {
        greyByMode();
        greyHiddenLayer();
        greyLayerMenu();
        holdForRemove();
        greySubmenus();
    });
    syncCropPreview();
    syncColorPair();
    rulerChanged();
    updateInfo();
    applyPasteboards(); // un plan de travail créé ou supprimé
    if (CanvasWidget* c = currentCanvas()) optionsBar_->setViewAngle(c->viewAngle());
    Session* s = currentSession();
    optionsBar_->setHasSelection(s && s->doc().hasSelection());
    optionsBar_->setDocumentTarget(s);
    optionsBar_->setPathReady(s && s->targetPath() >= 0);
    optionsBar_->setPaintTarget(!s || s->targetHasTransparency(), !s || !s->editingMask(),
                                s ? img::greyedLayerModes(s->doc().color.format) : std::vector<img::BlendMode>(),
                                s && s->doc().color.format.mode == img::ColorMode::Indexed);
    if (CanvasWidget* c = currentCanvas()) {
        const img::Layer* chosen = c->session()->doc().activeLayer();
        optionsBar_->setGradientTarget(c->liveGradientForced(), c->gradientMaskControls(),
                                       chosen && !chosen->shape && chosen->fill && chosen->fill->kind == img::FillContent::Kind::Gradient);
    }
    else optionsBar_->setGradientTarget(false, false, false);
    // Grisée pour un calque absent de la source, la case garde sa coche ; pour une autre taille d'image, un masque ou une
    // couche absents, elle paraît décochée (PhotoCraft #17691, #28514, #28521)
    const bool history = !s || s->historyHasActiveLayer();
    optionsBar_->setEraseHistoryAvailable(history, history || !(s->grayTarget() || s->historyOtherSize()));
    for (QAction* a : std::as_const(documentActions_)) a->setEnabled(s != nullptr);
    updateChannelShortcuts(s);
    commands_[QStringLiteral("channel.target.layerMask")]->setEnabled(s && s->hasMask());
    for (int slot = 2; slot <= 11; ++slot) {
        const auto at = s ? img::channelAtSlot(s->doc(), slot) : std::nullopt;
        commands_[channelCommand(slot, false)]->setEnabled(at.has_value());
        commands_[channelCommand(slot, true)]->setEnabled(at && (*at >= 0 || img::hasComposite(s->doc()))); // plusieurs encres : aucune à charger
    }
    updateShowAllNone();
    const QString pasteUndo = currentCanvas() ? currentCanvas()->textPasteUndo() : QString();
    commands_[QStringLiteral("edit.undo")]->setText(pasteUndo.isEmpty() ? labels_.value(QStringLiteral("edit.undo")) : pasteUndo);
    commands_[QStringLiteral("edit.undo")]->setEnabled(s && s->history().canUndo());
    if (CanvasWidget* c = currentCanvas(); c && c->removeWaiting() > 0) commands_[QStringLiteral("edit.undo")]->setEnabled(true);
    commands_[QStringLiteral("edit.redo")]->setEnabled(s && s->history().canRedo());
    if (CanvasWidget* c = currentCanvas(); c && c->isEditingText()) { // ... ou sur les pas de la saisie
        commands_[QStringLiteral("edit.undo")]->setEnabled(true);
        commands_[QStringLiteral("edit.redo")]->setEnabled(c->canRedoText());
    }
    if (CanvasWidget* c = currentCanvas(); c && (c->canStepCrop(-1) || c->canStepCrop(1))) { // ... ou sur le cadre de recadrage
        // Tant que le cadre a un pas dans un sens, l'autre ne touche pas au document (PhotoCraft #7730)
        commands_[QStringLiteral("edit.undo")]->setEnabled(c->canStepCrop(-1));
        commands_[QStringLiteral("edit.redo")]->setEnabled(c->canStepCrop(1));
    }
    const auto* canvas = currentCanvas();
    const bool selectionFrame = canvas && canvas->session() == s && canvas->cropFromSelection();
    optionsBar_->setCropState(s && s->doc().hasBackground(), s ? s->contentAwareCropRefusal() : QString(), selectionFrame, s && s->cropAlwaysDeletes(),
                              s && s->doc().color.format.mode == img::ColorMode::Bitmap);
    // Pas de findChild ici : un état peut s'enregistrer pendant la destruction d'une boîte, dont les enfants ne sont plus sûrs
    if (cropStraighten_) cropStraighten_->setEnabled(optionsBar_->cropStraightenButton()->isEnabled());
    if (CanvasWidget* c = currentCanvas(); c && c->isTransforming()) { // ... ou sur les pas de la boîte de transformation
        commands_[QStringLiteral("edit.undo")]->setEnabled(c->canStepWarp(-1));
        commands_[QStringLiteral("edit.redo")]->setEnabled(c->canStepWarp(1));
    }
    // Déformation de la marionnette : Annuler et Rétablir portent sur les épingles
    if (CanvasWidget* c = currentCanvas(); c && c->isPuppetWarping() && tools_.transform.puppet) {
        commands_[QStringLiteral("edit.undo")]->setEnabled(!tools_.transform.puppet->undo.empty());
        commands_[QStringLiteral("edit.redo")]->setEnabled(!tools_.transform.puppet->redo.empty());
    }
    if (CanvasWidget* c = currentCanvas(); c && c->isPerspectiveWarping() && tools_.transform.perspective) {
        commands_[QStringLiteral("edit.undo")]->setEnabled(!tools_.transform.perspective->undo.empty());
        commands_[QStringLiteral("edit.redo")]->setEnabled(!tools_.transform.perspective->redo.empty());
    }
    const bool dropped = canvas && canvas->contentMoveBoxUp(); // ... ou sur la boîte de Transformer en cas de dépôt
    if (dropped) {
        commands_[QStringLiteral("edit.undo")]->setEnabled(canvas->canStepContentMove(-1));
        commands_[QStringLiteral("edit.redo")]->setEnabled(canvas->canStepContentMove(1));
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
    } else toggle->setEnabled(s && !s->undoOrRedoLast() && (s->history().canUndo() || s->history().canRedo()));
    if (dropped) toggle->setEnabled(legacyUndo_ && canvas->canStepContentMove(-1));
    if (canvas && (canvas->isTransforming() || canvas->canStepCrop(-1) || canvas->canStepCrop(1))) toggle->setEnabled(legacyUndo_ && commands_[QStringLiteral("edit.undo")]->isEnabled());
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
    // Comme dans Photoshop : couper et effacer demandent une sélection ; sans elle, copier prend les calques entiers
    for (const char* id : {"edit.cut", "edit.copy", "edit.copyMerged", "edit.clear"}) commands_[QLatin1String(id)]->setEnabled(selected);
    if (s && (s->canCopyLayers() || s->canCopyWholeTarget())) commands_[QStringLiteral("edit.copy")]->setEnabled(true);
    if (!chosenComponents(currentCanvas(), tools_.tool).empty())
        for (const char* id : {"edit.cut", "edit.copy"}) commands_[QLatin1String(id)]->setEnabled(true);
    // La boîte de transformation ouverte grise Couper, Copier et Copier avec fusion (PhotoCraft #12876, #27059)
    if (s && currentCanvas()->isTransforming())
        for (const char* id : {"edit.cut", "edit.copy", "edit.copyMerged"}) commands_[QLatin1String(id)]->setEnabled(false);
    // Pendant la saisie d'un texte, Couper et Copier portent sur les caractères choisis (PhotoCraft #1448, #2893)
    if (s && currentCanvas()->isEditingText())
        for (const char* id : {"edit.cut", "edit.copy"}) commands_[QLatin1String(id)]->setEnabled(currentCanvas()->hasTextSelection());
    if (s && tools_.tool == Tool::Note && s->selectedNote() >= 0) commands_[QStringLiteral("edit.clear")]->setEnabled(true);
    if (s && currentCanvas()->clearsWorkPath()) commands_[QStringLiteral("edit.clear")]->setEnabled(true);
    const bool clip = s && clipboardHasImage(QApplication::clipboard()->mimeData());
    const bool parts = s && QApplication::clipboard()->mimeData() && QApplication::clipboard()->mimeData()->hasFormat(QLatin1String(kPathMime));
    commands_[QStringLiteral("view.show.guides")]->setChecked((canvasGuides_ && !onlyGuideKind().second) || (artboardGuides_ && !onlyGuideKind().first)); // selon ce qui se voit
    // Pendant la saisie d'un texte, Coller suit le texte du presse-papiers, même copié après des pixels ; les autres
    // collages attendent la fin de la saisie (PhotoCraft #18253, #18977)
    const bool typing = currentCanvas() && currentCanvas()->isEditingText();
    const bool typed = typing && !QApplication::clipboard()->text().isEmpty();
    commands_[QStringLiteral("edit.paste")]->setEnabled(typing ? typed : clip || parts);
    commands_[QStringLiteral("edit.pasteSpecial.pasteInPlace")]->setEnabled(!typing && (clip || parts));
    // Coller sans mise en forme : pendant la saisie d'un texte, avec du texte dans le presse-papiers (PhotoCraft)
    commands_[QStringLiteral("edit.pasteSpecial.pasteWithoutFormatting")]->setEnabled(typed);
    commands_[QStringLiteral("type.pasteTextAttributes")]->setEnabled(typing && !currentCanvas()->isTypingMask() && currentCanvas()->canPasteTextAttributes()); // PhotoCraft #29697
    // Coller dedans et dehors demandent une sélection, et des pixels plutôt qu'un calque entier (PhotoCraft #29692)
    const bool wholeLayer = s && s->canPasteLayers() && clipboardIsLayer();
    commands_[QStringLiteral("edit.pasteSpecial.pasteInto")]->setEnabled(!typing && clip && s && s->canPasteInto() && !wholeLayer);
    commands_[QStringLiteral("edit.pasteSpecial.pasteOutside")]->setEnabled(!typing && clip && s && s->canPasteInto() && !wholeLayer);
    commands_[QStringLiteral("image.crop")]->setEnabled(selected);
    commands_[QStringLiteral("image.trim")]->setEnabled(s && s->doc().color.format.mode != img::ColorMode::Bitmap); // PhotoCraft #26693
    commands_[QStringLiteral("image.rotation.arbitrary")]->setEnabled(s && s->doc().color.format.mode != img::ColorMode::Bitmap); // PhotoCraft #14509
    commands_[QStringLiteral("image.analysis.placeScaleMarker")]->setEnabled(s && s->doc().color.format.mode != img::ColorMode::Bitmap &&
                                                                               s->doc().color.format.mode != img::ColorMode::Indexed); // PhotoCraft #25880
    // Alignement : deux calques, une sélection ou un plan de travail ; répartition : trois calques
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
        // Aligner sur : un réglage commun au Déplacement et à Propriétés, Sélection dès que l'image a un plan de travail (PhotoCraft #10358)
        const bool boards = s && std::ranges::any_of(s->doc().layers(), [](const img::Layer& l) { return bool(l.artboard); });
        if (boards) tools_.move.alignToCanvas = false;
        const bool alignTo = tools_.move.alignToCanvas ? s && s->canAlign(true) : align;
        optionsBar_->setAlignState(alignTo, distribute, autoAlign, boards);
        propertiesPanel_->setAlignState(alignTo, boards);
    }
    // Styles de calque
    {
        const int active = s ? s->doc().active() : -1;
        // L'Arrière-plan actif ne prend pas de style (PhotoCraft enable_rules.rs) ; Coller et Effacer valent si un des calques
        // sélectionnés le peut. Copier et Éclairage global restent
        const bool copyable = s && s->canStyle(active), styleable = copyable && !s->doc().layer(active).background;
        const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
        const bool styled = styleable && l && l->style && !l->style->items.empty();
        commands_[QStringLiteral("layer.layerStyle.blendingOptions")]->setEnabled(styleable);
        for (const char* id : {"layer.layerStyle.bevelEmboss", "layer.layerStyle.stroke", "layer.layerStyle.innerShadow", "layer.layerStyle.innerGlow", "layer.layerStyle.satin", "layer.layerStyle.colorOverlay", "layer.layerStyle.gradientOverlay",
                               "layer.layerStyle.patternOverlay", "layer.layerStyle.outerGlow", "layer.layerStyle.dropShadow"})
            commands_[QLatin1String(id)]->setEnabled(styleable && !s->effectsLocked(active)); // Tout verrouiller (PhotoCraft #25704)
        // Les effets que le calque a (même éteints) sont cochés dans le menu et sous le bouton fx (PhotoCraft)
        for (const auto& [id, kind] : kStyleCommands) {
            QAction* a = commands_[QLatin1String(id)];
            a->setCheckable(true);
            a->setChecked(styled && std::any_of(l->style->items.begin(), l->style->items.end(), [k = kind](const img::Effect& e) { return e.kind == k; }));
        }
        // Copier, Créer des calques et Éclairage global ne valent que pour un calque (PhotoCraft #30520)
        const bool several = s && s->doc().selectedLayers().size() > 1;
        commands_[QStringLiteral("layer.layerStyle.copyLayerStyle")]->setEnabled(copyable && !several);
        commands_[QStringLiteral("layer.blendIntoScene")]->setEnabled(blendIntoSceneAllowed());
        commands_[QStringLiteral("layer.layerStyle.pasteLayerStyle")]->setEnabled(s && styleClipboard_.has_value() && std::ranges::any_of(s->doc().selectedLayers(), [s](int i) {
            return s->canStyle(i) && !s->doc().layer(i).background;
        }));
        // Un des calques sélectionnés a un effet (PhotoCraft Targets::Any)
        commands_[QStringLiteral("layer.layerStyle.clear")]->setEnabled(s && std::ranges::any_of(s->doc().selectedLayers(), [s](int i) {
            return s->canStyle(i) && !s->doc().layer(i).background && s->doc().layer(i).style && !s->doc().layer(i).style->items.empty();
        }));
        commands_[QStringLiteral("layer.layerStyle.scaleEffects")]->setEnabled(styled && !several); // PhotoCraft #14993
        commands_[QStringLiteral("layer.rasterize.layerStyle")]->setEnabled(s && std::ranges::any_of(s->doc().selectedLayers(), [s](int i) {
            return s->canBakeStyle(i);
        }));
        commands_[QStringLiteral("layer.layerStyle.createLayer")]->setEnabled(styled && l->style->enabled && !l->group && !several);
        commands_[QStringLiteral("layer.layerStyle.globalLight")]->setEnabled(!currentCanvas() || (s && !several && (s->doc().layerCount() > 1 || !s->doc().hasBackground())));
        stylesPanel_->setStyleable(copyable);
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
        commands_[QStringLiteral("layer.linkByProperty")]->setEnabled(s && s->canLinkByProperty());
        commands_[QStringLiteral("layer.hideLayers")]->setText(s && s->selectedLayersHidden() ? tr("Afficher les calques") : tr("Masquer les calques"));
        commands_[QStringLiteral("edit.stroke")]->setEnabled(s && s->canStroke());
        // Grisés quand un masque de fusion est la cible (PhotoCraft #18232), pas l'icône d'un réglage (#18822)
        for (const char* id : {"edit.defineBrushPreset", "edit.definePattern"}) commands_[QLatin1String(id)]->setEnabled(s && (!s->editingMask() || s->adjustmentIconChosen()));
    // Définir un motif : sans sélection ou avec un seul rectangle net (PhotoCraft)
    if (s && s->doc().hasSelection() && !s->patternTooLarge() && !s->doc().selection().sharpRect()) commands_[QStringLiteral("edit.definePattern")]->setEnabled(false);
        commands_[QStringLiteral("select.transformSelection")]->setEnabled(s && s->doc().hasSelection() && !s->isTransforming());
        // Flamme, Cadre photo et Arbre : pas sur un groupe visé lui-même, un plan de travail excepté (PhotoCraft #30208)
        const img::Layer* drawn = s ? s->doc().activeLayer() : nullptr;
        const bool drawsOnGroup = drawn && drawn->group && !s->grayTarget() && img::artboardOf(s->doc(), s->doc().active()) != s->doc().active();
        for (const char* id : {"filter.render.flame", "filter.render.pictureFrame", "filter.render.tree"})
            commands_[QLatin1String(id)]->setEnabled(s && !s->isTransforming() && !drawsOnGroup);
        // Arbre : pas sur un objet dynamique, sauf son masque de fusion visé (PhotoCraft #32299)
        if (drawn && drawn->smart && (!s->editingMask() || s->editingFilterMask() || s->alphaTarget() >= 0)) commands_[QStringLiteral("filter.render.tree")]->setEnabled(false);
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
        commands_[QStringLiteral("layer.delete.hiddenLayers")]->setEnabled(s && s->canRemoveHiddenLayers());
        commands_[QStringLiteral("image.applyImage")]->setEnabled(s && s->doc().activeLayer() && (s->grayTarget() || s->doc().activeLayer()->hasPixels()));
        {
            // Rien ne se dispose avec l'arrière-plan parmi les calques choisis. Le calque du haut du document grise En avant, celui du
            // bas En arrière-plan ; Premier plan et En arrière seulement s'il est choisi seul. Les bouts d'un groupe et un document à
            // plans de travail ne grisent rien (PhotoCraft #30465)
            const std::vector<int> chosen = s ? s->doc().selectedLayers() : std::vector<int>{};
            const auto layerOf = [&](int i) -> const img::Layer& { return s->doc().layer(i); };
            const bool movable = !chosen.empty() && std::ranges::none_of(chosen, [&](int i) { return layerOf(i).background; });
            commands_[QStringLiteral("layer.arrange.reverse")]->setEnabled(movable && s->doc().selectedBlocks().size() >= 2 && s->doc().selectedShareParent());
            bool top = false, lowest = false;
            if (movable) {
                const int count = s->doc().layerCount();
                bool boards = false;
                int low = -1;
                for (int i = 0; i < count; ++i) {
                    boards = boards || layerOf(i).artboard;
                    if (low < 0 && !layerOf(i).background && s->doc().parentOf(i) < 0) low = i;
                }
                top = !boards && s->doc().isSelected(count - 1);
                lowest = !boards && low >= 0 && s->doc().isSelected(low);
            }
            const bool lone = chosen.size() == 1;
            commands_[QStringLiteral("layer.arrange.bringToFront")]->setEnabled(movable && !(top && lone));
            commands_[QStringLiteral("layer.arrange.bringForward")]->setEnabled(movable && !top);
            commands_[QStringLiteral("layer.arrange.sendBackward")]->setEnabled(movable && !(lowest && lone));
            commands_[QStringLiteral("layer.arrange.sendToBack")]->setEnabled(movable && !lowest);
        }
        commands_[QStringLiteral("layer.matting.defringe")]->setEnabled(s && s->canMatte());
        commands_[QStringLiteral("layer.matting.colorDecontaminate")]->setEnabled(s && s->canDecontaminate());
        for (const char* id : {"layer.matting.removeBlackMatte", "layer.matting.removeWhiteMatte"}) commands_[QLatin1String(id)]->setEnabled(s && s->canRemoveMatte());
        commands_[QStringLiteral("image.trap")]->setEnabled(s && s->canTrap());
        {
            // Ni en Couleurs indexées ou en Bitmap, ni l'arrière-plan seul (PhotoCraft #30552)
            const img::Layer* named = s ? s->doc().activeLayer() : nullptr;
            const auto mode = s ? s->doc().color.format.mode : img::ColorMode::Rgb;
            commands_[QStringLiteral("layer.renameLayer")]->setEnabled(named && mode != img::ColorMode::Indexed && mode != img::ColorMode::Bitmap &&
                                                                       !(named->background && s->doc().selectedLayers().size() <= 1));
        }
        commands_[QStringLiteral("view.snap")]->setEnabled(s); // PhotoCraft #32394
        // Atténuer : le nom de la dernière opération, comme dans Photoshop (« Atténuer Flou gaussien… »)
        const std::optional<QString> fade = s ? s->fadeable() : std::nullopt;
        commands_[QStringLiteral("edit.fade")]->setEnabled(fade.has_value());
        commands_[QStringLiteral("file.export.quickExportAsPng")]->setText(
            tr("Exportation rapide au format %1").arg(prefs_.quickFormat == 0 && prefs_.quickSmaller ? QStringLiteral("PNG-8")
                                                     : prefs_.quickFormat == 4 ? QStringLiteral("WebP")
                                                     : prefs_.quickFormat == 5 ? QStringLiteral("OpenEXR") : prefs_.quickSuffix().toUpper()) +
            (prefs_.quickAskLocation ? QStringLiteral("…") : QString())); // des points quand une boîte s'ouvre
        // Fenêtre › Disposition : le nom du document que montrera la nouvelle fenêtre (PhotoCraft #16888)
        commands_[QStringLiteral("window.arrange.newWindowForDocument")]->setText(
            s ? tr("Nouvelle fenêtre pour %1").arg(QString(s->title()).replace(QLatin1Char('&'), QStringLiteral("&&"))) : tr("Nouvelle fenêtre"));
        commands_[QStringLiteral("edit.fade")]->setText(fade ? tr("Atténuer %1…").arg(*fade) : tr("Atténuer…"));
        // Mode Masque : la commande est cochée, le bouton de la barre d'outils aussi
        QAction* quick = commands_[QStringLiteral("select.editInQuickMaskMode")];
        quick->setCheckable(true);
        quick->setChecked(s && s->inQuickMask());
        toolBox_->quickMaskButton()->setChecked(s && s->inQuickMask());
        infoPanel_->setQuickMask(s && s->inQuickMask());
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
        commands_[QStringLiteral("view.newGuidesFromShape")]->setEnabled(s && !s->guideShapes().empty()); // PhotoCraft #30853
        // Les cibles du magnétisme suivent la case Magnétisme, comme dans Photoshop
        for (const char* id : {"view.snapTo.guides", "view.snapTo.grid", "view.snapTo.layers", "view.snapTo.slices", "view.snapTo.documentBounds",
                               "view.snapTo.all", "view.snapTo.none"})
            commands_[QLatin1String(id)]->setEnabled(viewExtras_.snap);
        // Sans : seulement s'il reste une cible à décocher (PhotoCraft #19606)
        commands_[QStringLiteral("view.snapTo.none")]->setEnabled(
            viewExtras_.snap && (viewExtras_.snapGuides || viewExtras_.snapGrid || viewExtras_.snapLayers || viewExtras_.snapSlices || viewExtras_.snapBounds));
        // Magnétisme décoché : les cibles choisies gardent un tiret à la place de la coche (PhotoCraft #19608, #23447)
        for (QObject* o : commands_[QStringLiteral("view.snapTo.guides")]->associatedObjects())
            if (auto* m = qobject_cast<QMenu*>(o)) {
                const QString dash = viewExtras_.snap ? QString() : QStringLiteral("QMenu::indicator:non-exclusive:checked { image: url(:/theme/minus.svg); width: 13px; height: 13px; }");
                if (m->styleSheet() != dash) m->setStyleSheet(dash);
            }
    }
    // Tranches
    commands_[QStringLiteral("view.clearSlices")]->setEnabled(s && !s->doc().slices.empty() && !s->slicesLocked());
    commands_[QStringLiteral("view.lockSlices")]->setChecked(s && s->slicesLocked());
    // Générer › Fichiers d'image : avec Préférences › Modules externes › Activer le générateur (PhotoCraft)
    commands_[QStringLiteral("file.generate.imageAssets")]->setEnabled(s && prefs_.generatorEnabled);
    commands_[QStringLiteral("file.generate.imageAssets")]->setChecked(s && s->imageAssets());
    {
        const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
        commands_[QStringLiteral("layer.newLayerBasedSlice")]->setEnabled(l && l->hasPixels() && s->canSliceLayer(*l) &&
                                                                            (img::hasContent(*l, s->doc().bounds()) || !img::contentBounds(*l).intersected(s->doc().bounds()).empty()));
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
        commands_[QLatin1String(id)]->setEnabled(s && (s->canAdjust() || (s->takesSmartFilter() && smartFilterAllowed(QLatin1String(id)))));
    {
        // Trois points quand la commande ouvre sa boîte : avec une sélection, hors objet dynamique (PhotoCraft #30382)
        QAction* equalize = commands_[QStringLiteral("image.adjustments.equalize")];
        const img::Layer* target = s ? s->doc().activeLayer() : nullptr;
        const bool asks = equalize->isEnabled() && s->doc().hasSelection() && !s->smartFilterPending() && !(target && target->smart);
        equalize->setText(asks ? tr("Egaliser…") : tr("Egaliser"));
    }
    commands_[QStringLiteral("image.autoTone")]->setEnabled(s && s->canAutoAdjust(img::AutoLevels::Tone));
    commands_[QStringLiteral("image.autoContrast")]->setEnabled(s && s->canAutoAdjust(img::AutoLevels::Contrast));
    commands_[QStringLiteral("image.autoColor")]->setEnabled(s && s->canAutoAdjust(img::AutoLevels::Color));
    for (const char* id : {"image.adjustments.hueSaturation", "image.adjustments.colorLookup", "image.adjustments.channelMixer", "image.adjustments.brightnessContrast"})
        commands_[QLatin1String(id)]->setEnabled(s && (s->canAdjustHidden(QLatin1String(id) == QLatin1String("image.adjustments.brightnessContrast")) ||
                                                       (s->takesSmartFilter() && smartFilterAllowed(QLatin1String(id)))));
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
        // Correction sélective : en RVB et en CMJN seulement, ni sur un masque, ni sur une seule couche de couleur, ni sur un
        // calque de pixels masqué (PhotoCraft #26545) ; une couche alpha et le mode Masque suivent la règle commune
        if (s && s->alphaTarget() < 0 && !s->editingFilterMask()) {
            const img::Layer* l = s->doc().activeLayer();
            refuse("image.adjustments.selectiveColor", {Lab, Grayscale, Indexed, Bitmap, Multichannel});
            if (s->editingMask() || std::popcount(s->colorTarget()) == 1 || (l && l->hasPixels() && !l->smart && !l->visible))
                commands_[QStringLiteral("image.adjustments.selectiveColor")]->setEnabled(false);
        }
        // Isohélie : ni en 32 bits, ni sur un calque de pixels dont l'œil est éteint ; les masques gardent la règle commune (PhotoCraft #25893)
        if (s && !s->editingMask() && !s->editingFilterMask()) {
            const img::Layer* l = s->alphaTarget() < 0 ? s->doc().activeLayer() : nullptr;
            if (f.sample == img::SampleType::F32 || (l && l->hasPixels() && !l->smart && !l->text && !l->visible))
                commands_[QStringLiteral("image.adjustments.posterize")]->setEnabled(false);
        }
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
            // Remplacement de couleur : les mêmes refus (PhotoCraft #26054) ; une seule couche de couleur garde la règle commune
            if (std::popcount(s->colorTarget()) != 1 &&
                ((f.mode == Rgb && f.sample == img::SampleType::F32) || s->doc().selectedLayers().size() > 1 || (l && l->hasPixels() && !l->smart && !l->visible)))
                commands_[QStringLiteral("image.adjustments.replaceColor")]->setEnabled(false);
        }
        for (const auto& [suffix, kind] : {std::pair{"brightnessContrast", img::Adjustment::Kind::BrightnessContrast}, {"light", img::Adjustment::Kind::Light}, {"levels", img::Adjustment::Kind::Levels},
                                          {"curves", img::Adjustment::Kind::Curves}, {"exposure", img::Adjustment::Kind::Exposure},
                                          {"vibrance", img::Adjustment::Kind::Vibrance}, {"hueSaturation", img::Adjustment::Kind::HueSaturation}, {"colorBalance", img::Adjustment::Kind::ColorBalance},
                                          {"photoFilter", img::Adjustment::Kind::PhotoFilter}, {"blackWhite", img::Adjustment::Kind::BlackWhite}, {"channelMixer", img::Adjustment::Kind::ChannelMixer},
                                          {"invert", img::Adjustment::Kind::Invert}, {"threshold", img::Adjustment::Kind::Threshold}, {"posterize", img::Adjustment::Kind::Posterize}, {"clarityDehaze", img::Adjustment::Kind::ClarityDehaze},
                                          {"grain", img::Adjustment::Kind::Grain}, {"rawDevelop", img::Adjustment::Kind::CameraRaw}, {"gradientMap", img::Adjustment::Kind::GradientMap}, {"colorLookup", img::Adjustment::Kind::ColorLookup}})
            commands_[QStringLiteral("layer.newAdjustmentLayer.") + QLatin1String(suffix)]->setEnabled(s && adjustmentLayerRefusal(f, kind).isEmpty());
        for (const char* id : {"layer.newFillLayer.solidColor", "layer.newFillLayer.gradient", "layer.newFillLayer.pattern"})
            commands_[QLatin1String(id)]->setEnabled(fillLayerAllowed(s));
        for (const auto& entry : filterLayers)
            commands_[QStringLiteral("layer.newFilterLayer.") + QLatin1String(entry.suffix)]->setEnabled(s && f.mode != Bitmap && f.mode != Indexed && f.mode != Multichannel);
        // Enregistrer pour le web : ni Multicouche ni 32 bits (PhotoCraft)
        refuse("file.export.saveForWebLegacy", {Multichannel});
        if (f.sample == img::SampleType::F32) commands_[QStringLiteral("file.export.saveForWebLegacy")]->setEnabled(false);
    }
    // Filtres : sur des pixels modifiables, comme les réglages
    const bool smartTarget = s && s->takesSmartFilter(); // objet dynamique : les filtres deviennent des filtres dynamiques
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
                           "filter.blur.smartBlur", "filter.sharpen.smartSharpen", "filter.render.fibers", "filter.stylize.tiles", "filter.render.relight"})
        commands_[QLatin1String(id)]->setEnabled(s && (s->canAdjust() || filterTakesText(QLatin1String(id)) || (smartTarget && smartFilterAllowed(QLatin1String(id)))));
    if (s && s->allInks())
        for (const char* id : kInkFilters) commands_[QLatin1String(id)]->setEnabled(true);
    // Contours plus nets, Flou intérieur (Despeckle) et Réduction du bruit : pas sur les pixels d'un document RVB 32 bits (PhotoCraft #30251, #30194, #31762)
    const bool noEdges = s && s->doc().color.format.mode == img::ColorMode::Rgb && s->doc().color.format.sample == img::SampleType::F32 && !s->grayTarget();
    bool lastRefused = false;
    if (noEdges)
        for (const char* id : {"filter.sharpen.sharpenEdges", "filter.noise.despeckle", "filter.noise.reduceNoise"}) {
            commands_[QLatin1String(id)]->setEnabled(false);
            lastRefused |= lastFilter_ && lastFilterCommand_ == QLatin1String(id) && lastFilter_->name == lastFilterName_;
        }
    // Tracé des contours et Solarisation : pas en RVB 32 bits ; Soufflerie et Carrelage, seulement en 8 bits (PhotoCraft #30263, #32466, #32177)
    if (s && s->doc().color.format.mode == img::ColorMode::Rgb && s->doc().color.format.sample != img::SampleType::U8 && !s->grayTarget())
        for (const char* id : {"filter.stylize.wind", "filter.stylize.tiles", "filter.stylize.findEdges", "filter.stylize.solarize"}) {
            if (!noEdges && (std::string_view(id) == "filter.stylize.findEdges" || std::string_view(id) == "filter.stylize.solarize")) continue;
            commands_[QLatin1String(id)]->setEnabled(false);
            lastRefused |= lastFilter_ && lastFilterCommand_ == QLatin1String(id) && lastFilter_->name == lastFilterName_;
        }
    // Flou optimisé : 8 bits seulement, sauf sur un masque ou une couche alpha (PhotoCraft #31998)
    if (s && s->doc().color.format.sample != img::SampleType::U8 && !s->grayTarget()) {
        const QString id = QStringLiteral("filter.blur.smartBlur");
        commands_[id]->setEnabled(false);
        lastRefused |= lastFilter_ && lastFilterCommand_ == id && lastFilter_->name == lastFilterName_;
    }
    // Solarisation et Nuages par différence : pas en couleurs Lab, sauf sur un masque ou une couche alpha (PhotoCraft #30264, #30233)
    if (s && s->doc().color.format.mode == img::ColorMode::Lab && !s->grayTarget())
        for (const char* id : {"filter.stylize.solarize", "filter.render.differenceClouds"}) {
            commands_[QLatin1String(id)]->setEnabled(false);
            lastRefused |= lastFilter_ && lastFilterCommand_ == QLatin1String(id) && lastFilter_->name == lastFilterName_;
        }
    // Couleurs NTSC et TSL/TSI veulent les trois couleurs : ni une seule couche, ni une couche alpha pour la première, ni un masque
    // de fusion pour la seconde ; deux couches, le mode Masque et le masque filtrant restent admis (PhotoCraft #30256, #30244)
    if (s) {
        const bool one = !s->grayTarget() && std::has_single_bit(static_cast<unsigned>(s->colorTarget())) && s->doc().color.format.colors() > 1;
        const auto refuse = [&](const char* id, bool refused) {
            if (!refused) return;
            commands_[QLatin1String(id)]->setEnabled(false);
            lastRefused |= lastFilter_ && lastFilterCommand_ == QLatin1String(id) && lastFilter_->name == lastFilterName_;
        };
        refuse("filter.video.ntscColors", one || (s->alphaTarget() >= 0 && !s->quickMaskTargeted()));
        // Désentrelacement : ni CMJN ni Couleurs indexées, sauf sur un masque ou une couche alpha (PhotoCraft #28024)
        const img::ColorMode mode = s->doc().color.format.mode;
        refuse("filter.video.deInterlace", !s->grayTarget() && (mode == img::ColorMode::Cmyk || mode == img::ColorMode::Indexed));
        refuse("filter.other.hsbHsl", one || (s->editingMask() && !s->editingFilterMask()));
        // Les deux filtres d'objectif et Point de fuite : jamais sur un masque ou une couche ciblés (PhotoCraft #10457)
        const bool plane = s->alphaTarget() >= 0 || (s->editingMask() && !s->editingFilterMask());
        for (const char* id : {"filter.lensCorrection", "filter.adaptiveWideAngle", "filter.vanishingPoint"}) refuse(id, plane);
        // Six filtres que l'application de référence n'offre pas dans ces modes et ces profondeurs ; un masque ou une couche alpha
        // les prend encore (PhotoCraft #29593, #29824, #30240, #30255, #30719, #30822, #31313)
        const img::SampleType depth = s->doc().color.format.sample;
        const bool pixels = !s->grayTarget(), rgb = pixels && mode == img::ColorMode::Rgb, lab = pixels && mode == img::ColorMode::Lab;
        const bool other = lab || (pixels && (mode == img::ColorMode::Grayscale || mode == img::ColorMode::Cmyk));
        const bool deep = rgb && depth == img::SampleType::F32;
        for (const char* id : {"filter.noise.dustAndScratches", "filter.noise.median"}) refuse(id, deep);
        for (const char* id : {"filter.render.lensFlare", "filter.stylize.oilPaint", "filter.video.ntscColors"}) refuse(id, other);
        refuse("filter.other.hsbHsl", other || deep);
        refuse("filter.stylize.extrude", lab || (rgb && depth != img::SampleType::U8));
    }
    // Couleur en transparence : les pixels d'un calque RVB ou en niveaux de gris, dont la transparence peut changer (l'arrière-plan
    // devient un calque) ; ni masque, ni couche (PhotoCraft #1576)
    if (s) {
        const img::Layer* l = s->doc().activeLayer();
        const img::ColorMode mode = s->doc().color.format.mode;
        const QString id = QStringLiteral("filter.other.colorToAlpha");
        const bool allowed = l && (s->canAdjust() || smartTarget) && !s->grayTarget() && (mode == img::ColorMode::Rgb || mode == img::ColorMode::Grayscale) &&
                             (l->background || !l->transparencyLocked()) && !l->pixelsLocked();
        commands_[id]->setEnabled(allowed);
        lastRefused |= !allowed && lastFilter_ && lastFilterCommand_ == id && lastFilter_->name == lastFilterName_;
    }
    // Correction de l'objectif : dit avant de proposer de pixelliser un texte
    if (s && !lensModeRefusal(s->doc().color.format).isEmpty()) {
        const QString id = QStringLiteral("filter.lensCorrection");
        commands_[id]->setEnabled(false);
        lastRefused |= lastFilter_ && lastFilterCommand_ == id && lastFilter_->name == lastFilterName_;
    }
    // Galerie d'effets de flou : pas sur le masque d'un calque de réglage (PhotoCraft #30210)
    if (s && s->editingMask() && !s->editingFilterMask() && s->doc().activeLayer() && s->doc().activeLayer()->adjustment)
        for (const char* id : {"filter.blurGallery.fieldBlur", "filter.blurGallery.irisBlur", "filter.blurGallery.tiltShift", "filter.blurGallery.pathBlur", "filter.blurGallery.spinBlur"}) {
            commands_[QLatin1String(id)]->setEnabled(false);
            lastRefused |= lastFilter_ && lastFilterCommand_ == QLatin1String(id) && lastFilter_->name == lastFilterName_;
        }
    // Point de fuite : ni RVB 32 bits, ni CMJN ou Lab 8 bits, ni Couleurs indexées (PhotoCraft #32371)
    if (s) {
        const img::PixelFormat f = s->doc().color.format;
        if (f.mode == img::ColorMode::Indexed || (f.mode == img::ColorMode::Rgb && f.sample == img::SampleType::F32) ||
            ((f.mode == img::ColorMode::Cmyk || f.mode == img::ColorMode::Lab) && f.sample == img::SampleType::U8))
            commands_[QStringLiteral("filter.vanishingPoint")]->setEnabled(false);
    }
    // Le développement RAW ne prend que le RVB et le gris ; dit avant de proposer de pixelliser un texte (PhotoCraft #27219)
    const bool rawMode = s && (s->doc().color.format.mode == img::ColorMode::Rgb || s->doc().color.format.mode == img::ColorMode::Grayscale);
    commands_[QStringLiteral("filter.cameraRaw")]->setEnabled(rawMode);
    // Grand-angle adaptatif : pas en RVB 32 bits, non plus (PhotoCraft #27519)
    if (s && s->doc().color.format.mode == img::ColorMode::Rgb && s->doc().color.format.sample == img::SampleType::F32)
        commands_[QStringLiteral("filter.adaptiveWideAngle")]->setEnabled(false);
    commands_[QStringLiteral("filter.lastFilter")]->setEnabled(
        s && lastFilter_ && (rawMode || !lastFilter_->rgbOrGray) &&
        !lastRefused &&
        (filterTakesText(QStringLiteral("filter.lastFilter")) ? true : smartTarget ? lastFilter_->name == lastFilterName_ && smartFilterAllowed(lastFilterCommand_) : s->canAdjust(lastFilter_->layerCopy) || (s->allInks() && !lastFilter_->layerCopy && filtersInks(QStringLiteral("filter.lastFilter")))));
    for (QAction* a : pluginActions_) {
        const bool copy = a->property("layerCopy").toBool();
        a->setEnabled(s && (s->canAdjust(copy) || (!copy && smartTarget)));
    }
    {
        const img::Layer* active = s ? s->doc().activeLayer() : nullptr;
        bool anyFill = false;
        if (s)
            for (const img::Layer& l : s->doc().layers()) anyFill = anyFill || l.fill;
        // Un des calques choisis s'y prête (PhotoCraft #2244)
        const auto rasterizes = [s](Session::RasterizeKind kind) {
            return s && std::ranges::any_of(s->doc().selectedLayers(), [s, kind](int i) { return Session::rasterizes(s->doc().layer(i), kind); });
        };
        commands_[QStringLiteral("layer.rasterize.fillContent")]->setEnabled(rasterizes(Session::RasterizeKind::FillContent));
        // Calques vidéo : créer demande un document, le reste un calque vidéo actif ; Rendu vidéo, autre chose que l'arrière-plan
        const bool layered = s && s->doc().color.format.mode != img::ColorMode::Indexed && s->doc().color.format.mode != img::ColorMode::Bitmap;
        commands_[QStringLiteral("layer.videoLayers.newBlankVideoLayer")]->setEnabled(layered); // PhotoCraft #30672
        if (!layered) // ces documents n'ont pas de calque où importer (PhotoCraft #30968)
            for (const char* id : {"file.placeEmbedded", "file.placeLinked"}) commands_[QLatin1String(id)]->setEnabled(false);
        const auto video = [this](const char* id) { return commands_[QStringLiteral("layer.videoLayers.") + QLatin1String(id)]; };
        video("newVideoLayerFromFile")->setEnabled(layered); // PhotoCraft #31255
        // Chacune selon ce qu'elle a à faire, sur un seul calque choisi (PhotoCraft #30678, #31792)
        for (const auto& [id, command] : {std::pair{"insertBlankFrame", img::VideoCommand::InsertBlank}, {"duplicateFrame", img::VideoCommand::Duplicate}, {"deleteFrame", img::VideoCommand::Delete},
                                          {"restoreFrame", img::VideoCommand::Restore}, {"restoreAllFrames", img::VideoCommand::RestoreAll}, {"showAlteredVideo", img::VideoCommand::ShowAltered}})
            video(id)->setEnabled(s && img::canVideoCommand(s->doc(), command));
        const bool film = active && img::isVideo(*active), oneFilm = film && s->doc().selectedLayers().size() < 2, started = film && !img::beforeClip(s->doc(), *active);
        video("interpretFootage")->setEnabled(film);
        video("replaceFootage")->setEnabled(oneFilm);
        video("reloadFrame")->setEnabled(oneFilm && !active->video->path.empty());
        video("rasterize")->setEnabled(oneFilm && started); // elle garde l'image de la tête de lecture
        // Nommée d'après ce qu'elle fera (PhotoCraft #30676)
        commands_[QStringLiteral("layer.videoLayers.showAlteredVideo")]->setText(
            active && img::isVideo(*active) && active->video->showAltered ? tr("Masquer la vidéo modifiée") : tr("Afficher la vidéo modifiée"));
        commands_[QStringLiteral("layer.rasterize.video")]->setEnabled(started);
        commands_[QStringLiteral("file.export.renderVideo")]->setEnabled(
            s && std::ranges::any_of(s->doc().layers(), [](const img::Layer& l) { return !l.background; }));
        commands_[QStringLiteral("layer.rasterize.layer")]->setEnabled(rasterizes(Session::RasterizeKind::Layer));
        commands_[QStringLiteral("layer.rasterize.layer")]->setText(s && s->doc().selectedLayers().size() > 1 ? tr("Calques") : tr("Calque")); // PhotoCraft #30597
        // Objets dynamiques : la plupart des commandes demandent un objet actif ; les objets liés, un objet lié
        const img::SmartObject* sm = active ? active->smart.get() : nullptr;
        const bool linked = sm && !sm->linkedPath.empty();
        // « Tout verrouiller » sur un calque à convertir, ou sur une instance du même contenu, les grise (PhotoCraft #26177)
        const auto locked = [](const img::Layer& l) { return (l.allLocks() & img::LockAll) != 0; };
        const bool convertible = active && std::ranges::none_of(s->doc().selectedLayers(), [&](int i) { return locked(s->doc().layer(i)); });
        const bool replaceable = !sm || std::ranges::none_of(s->doc().layers(), [&](const img::Layer& l) { return l.smart && l.smart->contentsId == sm->contentsId && locked(l); });
        commands_[QStringLiteral("layer.smartObjects.convertToSmartObject")]->setEnabled(convertible);
        // Convertir en maquette : un fond, une carte de profondeur masquée facultative et l'illustration, voisins (PhotoCraft)
        commands_[QStringLiteral("layer.convertToMockup")]->setEnabled(s && img::mockupRefusal(s->doc()).empty());
        commands_[QStringLiteral("filter.convertForSmartFilters")]->setEnabled(convertible && !sm);
        commands_[QStringLiteral("layer.layerContentOptions")]->setEnabled(active && s->doc().selectedLayers().size() < 2 && ( // PhotoCraft #27155
            active->adjustment || (active->fill && !(active->locks & img::LockAll)) || // PhotoCraft #27154
            (active->filterLayer && active->filterLayer->configurable() && !(active->allLocks() & img::LockAll))));
        commands_[QStringLiteral("layer.frequencySeparation")]->setEnabled(s && s->canSeparateFrequencies());
        commands_[QStringLiteral("layer.switchFrequency")]->setEnabled(s && img::otherFrequency(s->doc()) >= 0);
        commands_[QStringLiteral("layer.removeBackground")]->setEnabled(s && s->canRemoveBackground());
        commands_[QStringLiteral("layer.maskAllObjects")]->setEnabled(active && !(active->allLocks() & img::LockAll));
        {
            // Calque › Filtre dynamique : les libellés suivent l'état, comme dans Photoshop
            // et un seul calque choisi (PhotoCraft #30609)
            const bool filtered = sm && !sm->filters.empty() && !(active->allLocks() & img::LockAll) && s->doc().selectedLayers().size() == 1;
            const bool mask = filtered && sm->filterMask;
            QAction* all = commands_[QStringLiteral("layer.smartFilter.disableSmartFilters")];
            all->setEnabled(filtered);
            all->setText(filtered && !sm->filtersEnabled ? tr("Activer les filtres dynamiques") : tr("Désactiver les filtres dynamiques"));
            QAction* maskOn = commands_[QStringLiteral("layer.smartFilter.disableFilterMask")];
            maskOn->setEnabled(mask);
            maskOn->setText(mask && !sm->filterMask->enabled ? tr("Activer le masque filtrant") : tr("Désactiver le masque filtrant"));
            commands_[QStringLiteral("layer.smartFilter.deleteFilterMask")]->setEnabled(mask);
            // Sans masque filtrant, « Ajouter » prend la place de « Supprimer » (PhotoCraft #30607)
            commands_[QStringLiteral("layer.smartFilter.deleteFilterMask")]->setVisible(!filtered || mask);
            commands_[QStringLiteral("layer.smartFilter.addFilterMask")]->setEnabled(filtered && !mask && !img::keptFilter(*sm));
            commands_[QStringLiteral("layer.smartFilter.addFilterMask")]->setVisible(filtered && !mask);
            commands_[QStringLiteral("layer.smartFilter.blendingOptions")]->setEnabled(filtered);
            commands_[QStringLiteral("layer.smartFilter.clearSmartFilters")]->setEnabled(filtered);
        }
        // Chaque commande selon les calques choisis (PhotoCraft #18287, #18459, #18460, #18462)
        const SmartPick pick = s ? smartPick(s->doc()) : SmartPick();
        const img::Layer* top = pick.top >= 0 ? &s->doc().layer(pick.top) : nullptr;
        const bool one = pick.layers.size() == 1, all = !pick.smart.empty() && !pick.mixed;
        commands_[QStringLiteral("layer.smartObjects.newSmartObjectViaCopy")]->setEnabled(one && all && !pick.locked && !top->smart->linked());
        commands_[QStringLiteral("layer.smartObjects.editContents")]->setEnabled(top && top->smart && !locked(*top));
        commands_[QStringLiteral("layer.smartObjects.resetTransform")]->setEnabled(one && all && !(top->locks & img::LockAll));
        commands_[QStringLiteral("layer.smartObjects.convertToLayers")]->setEnabled(!pick.smart.empty() && !pick.locked);
        for (const char* id : {"layer.smartObjects.rasterize", "layer.rasterize.smartObject"}) commands_[QLatin1String(id)]->setEnabled(all && !pick.locked);
        commands_[QStringLiteral("layer.smartObjects.replaceContents")]->setEnabled(sm && replaceable && s->doc().selectedLayers().size() == 1); // PhotoCraft #31773
        // Un calque de réglage ou de filtre, seul, n'a rien à exporter (PhotoCraft #30550)
        commands_[QStringLiteral("layer.quickExportAsPng")]->setEnabled(
            s && !(active && (active->adjustment || active->filterLayer) && s->doc().selectedLayers().size() == 1));
        commands_[QStringLiteral("layer.smartObjects.relinkToFile")]->setEnabled(s && s->doc().selectedLayers().size() <= 1 && // un seul à rattacher (PhotoCraft #31763)
            replaceable && (sm || (active && !locked(*active) && img::psd::cachedSmartSource(*active) == img::psd::SmartSource::Linked)));
        commands_[QStringLiteral("layer.smartObjects.revealInFinder")]->setEnabled(linked);
        commands_[QStringLiteral("layer.smartObjects.updateModifiedContent")]->setEnabled(linked && !pick.mixed);
        commands_[QStringLiteral("layer.smartObjects.exportContents")]->setEnabled(sm && !sm->linked() && s->doc().selectedLayers().size() == 1);
        commands_[QStringLiteral("layer.smartObjects.convertToEmbedded")]->setEnabled(top && top->smart && top->smart->linked());
        commands_[QStringLiteral("layer.smartObjects.convertToLinked")]->setEnabled(sm ? !sm->linked() : pick.mixed && !s->doc().layer(pick.smart.back()).smart->linked());
        // Dès que le document a un objet, même incorporé (PhotoCraft #18459)
        const bool anySmart = s && std::ranges::any_of(s->doc().layers(), [](const img::Layer& l) { return l.smart != nullptr; });
        for (const char* id : {"layer.smartObjects.embedAllLinked", "layer.smartObjects.updateAllModifiedContent"}) commands_[QLatin1String(id)]->setEnabled(anySmart);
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
        commands_[QStringLiteral("layer.rasterize.type")]->setEnabled(rasterizes(Session::RasterizeKind::Type));
        // Conversions : sur tous les calques de texte choisis, même si un calque de pixels est actif ; un tracé de travail
        // ne vient que d'un seul (PhotoCraft #27881)
        // Un seul calque entièrement verrouillé les refuse tous. Pixelliser ne regarde que le verrou du calque, pas celui de
        // son groupe ; le tracé de travail, qui ne fait que lire, reste permis (PhotoCraft #27912)
        const std::vector<int> texts = textCommandLayers();
        const bool typed = currentCanvas() && currentCanvas()->isEditingText(); // la saisie grise la conversion (PhotoCraft #18339)
        const auto free = [this](const std::vector<int>& layers, bool ownOnly = false) { return !layers.empty() && !textsLocked(layers, ownOnly); };
        commands_[QStringLiteral("type.rasterizeTypeLayer")]->setEnabled(free(texts, true));
        commands_[QStringLiteral("type.convertToShape")]->setEnabled(free(texts));
        commands_[QStringLiteral("type.createWorkPath")]->setEnabled(texts.size() == 1 || (currentCanvas() && currentCanvas()->isTypingMask()));
        // Sur un tracé ou dans une forme, il faut d'abord libérer le texte (PhotoCraft)
        commands_[QStringLiteral("type.convertToParagraphText")]->setEnabled(!typed && free(textsToConvert(TextConversion::Paragraph)));
        commands_[QStringLiteral("type.convertToPointText")]->setEnabled(!typed && free(textsToConvert(TextConversion::Point)));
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
            slot->setEnabled(toggles && !typed);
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
        {
            // Grisé dès qu'un des textes choisis a son propre verrou complet (PhotoCraft #32433) ; coché sur un seul calque déformé
            QAction* warp = commands_[QStringLiteral("type.warpText")];
            warp->setEnabled(text && !textsLocked(textCommandLayers(), true));
            warp->setCheckable(true);
            warp->setChecked(text && text->warped() && s->doc().selectedLayers().size() == 1 && !currentCanvas()->isEditingText());
        }
        // Polices manquantes : sans effet s'il n'y en a pas, mais jamais grisé (PhotoCraft)
        commands_[QStringLiteral("type.replaceAllMissingFonts")]->setEnabled(s);
        commands_[QStringLiteral("type.resolveMissingFonts")]->setEnabled(s);
        commands_[QStringLiteral("type.saveDefaultTypeStyles")]->setEnabled(s);
        commands_[QStringLiteral("type.loadDefaultTypeStyles")]->setEnabled(s);
        if (characterPanel_) characterPanel_->setDocument(s);
        if (characterPanel_) characterPanel_->setTarget(text, currentCanvas() && currentCanvas()->isEditingText(), text && text->vertical);
        // Texte déformé et orientation : sur un calque de texte ou le texte en cours
        for (const char* name : {"textWarp", "textOrientation"})
            for (QToolButton* b : optionsBar_->findChildren<QToolButton*>(QLatin1String(name)))
                b->setEnabled((currentCanvas() && currentCanvas()->isEditingText()) ||
                              (QLatin1String(name) == QLatin1String("textWarp") ? commands_[QStringLiteral("type.warpText")]->isEnabled() : !textCommandLayers().empty()));
        // Affichage › Format des pixels : le préréglage du document actif ; Correction grisée pour des pixels carrés
        {
            CanvasWidget* c = currentCanvas();
            bool found = !c; // une seule coche, celle de la première entrée du facteur : Pixels carrés pour 1
            const auto mark = [&](QAction* a, double ratio) {
                a->setEnabled(c);
                a->setChecked(!found && sameAspect(c->pixelAspect(), ratio));
                found = found || a->isChecked();
            };
            for (const auto& [id, ratio] : kPixelAspects) {
                QAction* a = commands_[QLatin1String(id)];
                a->setCheckable(true);
                if (a->isVisible()) mark(a, ratio);
                else a->setChecked(false);
            }
            // À défaut, la première dont le libellé montre ce facteur, avant un format enregistré : 0,91 coche D1/DV NTSC (0,91),
            // de facteur 0,9091 (PhotoCraft #32409)
            for (const auto& [id, ratio] : kPixelAspects)
                if (QAction* a = commands_[QLatin1String(id)]; !found && a->isVisible() && std::abs(std::round(ratio * 100) / 100 - c->pixelAspect()) < 1e-6)
                    a->setChecked(found = true);
            for (QAction* a : pixelAspectActions_) mark(a, a->data().toDouble());
            commands_[QStringLiteral("view.pixelAspectRatio.custom")]->setEnabled(c);
            for (const char* id : {"view.rulers", "view.extras"}) commands_[QLatin1String(id)]->setEnabled(c); // (PhotoCraft #19551)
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
            // L'image d'un document en Couleurs indexées ne prend aucun filtre ; une couche alpha et le mode Masque, si (PhotoCraft #27244)
            if (c && c->session()->doc().color.format.mode == img::ColorMode::Indexed && c->session()->alphaTarget() < 0) {
                for (auto it = commands_.cbegin(); it != commands_.cend(); ++it)
                    if (it.key().startsWith(QLatin1String("filter."))) it.value()->setEnabled(false);
                for (QAction* a : pluginActions_) a->setEnabled(false);
            }
            QAction* proofOn = commands_[QStringLiteral("view.proofColors")];
            proofOn->setCheckable(true);
            proofOn->setEnabled(c);
            proofOn->setChecked(c && c->proofColors());
            QAction* pattern = commands_[QStringLiteral("view.patternPreview")];
            pattern->setCheckable(true);
            pattern->setChecked(patternPreview_);
            pattern->setEnabled(c && (patternPreview_ || !patternPreviewRefused()));
            // Limites des carreaux : rien à montrer sans l'Aperçu du motif ; cochée par document (PhotoCraft)
            QAction* tiles = commands_[QStringLiteral("view.show.patternPreviewTileBounds")];
            tiles->setCheckable(true);
            tiles->setEnabled(s && patternPreview_);
            tiles->setChecked(s && !s->property("tileBoundsHidden").toBool());
            // L'échelle de mesure du document : Par défaut ou Personnalisé (PhotoCraft #18888) ; les points de données restent
            // toujours Personnalisé
            for (const bool standard : {true, false}) {
                QAction* a = commands_[standard ? QStringLiteral("image.analysis.setMeasurementScale.default") : QStringLiteral("image.analysis.setMeasurementScale.custom")];
                a->setCheckable(true);
                a->setChecked(s && s->doc().scale.isDefault() == standard);
            }
            QAction* points = commands_[QStringLiteral("image.analysis.selectDataPoints")];
            points->setCheckable(true);
            points->setChecked(true);
            QAction* compare = commands_[QStringLiteral("view.compareWithOriginal")];
            compare->setCheckable(true);
            compare->setChecked(comparing());
            compare->setEnabled(c && (comparing() || (c->canCompare() && !(actionsPanel_ && actionsPanel_->playing()))));
            QAction* pixelArt = commands_[QStringLiteral("view.pixelArtPreview")];
            pixelArt->setCheckable(true);
            pixelArt->setChecked(pixelArtPreview_);
            QAction* lone = commands_[QStringLiteral("view.showActiveLayerOnly")];
            lone->setCheckable(true);
            lone->setEnabled(s);
            lone->setChecked(s && s->activeLayerOnly());
            QAction* flip = commands_[QStringLiteral("view.flipHorizontal")];
            flip->setCheckable(true);
            flip->setEnabled(c);
            flip->setChecked(c && c->viewFlipped());
            // Le Recadrage travaille sur une vue droite
            const bool turns = c && tools_.tool != Tool::Crop;
            for (const char* id : {"view.rotateLeft", "view.rotateRight", "view.resetView"}) commands_[QLatin1String(id)]->setEnabled(turns);
            QAction* correction = commands_[QStringLiteral("view.pixelAspectRatioCorrection")];
            correction->setCheckable(true);
            correction->setEnabled(c && std::abs(c->pixelAspect() - 1) > 1e-4);
            correction->setChecked(aspectCorrection_);
        }
        updateOpenTypeActions();
        static const char* const aaIds[7] = {"type.antiAlias.none",   "type.antiAlias.sharp",      "type.antiAlias.crisp",  "type.antiAlias.strong",
                                             "type.antiAlias.smooth", "type.antiAlias.windowsLcd", "type.antiAlias.windows"};
        // La coche suit le plus haut des calques de texte choisis, quel que soit le calque actif (PhotoCraft #32316)
        const std::vector<int> aaTexts = s ? textCommandLayers() : std::vector<int>{};
        const bool typing = s && currentCanvas() && currentCanvas()->isEditingText();
        const int aaShown = typing ? static_cast<int>(tools_.text.antialias) : aaTexts.empty() ? -1 : static_cast<int>(s->doc().layer(aaTexts.back()).text->antialias);
        for (int i = 0; i < 7; ++i) {
            QAction* a = commands_[QLatin1String(aaIds[i])];
            a->setCheckable(true);
            a->setEnabled(aaShown >= 0);
            a->setChecked(aaShown == i);
        }
        // Texte › Options de langue : les chiffres et le romain du texte visé, sinon du prochain (PhotoCraft #32323)
        const img::CharStyle& next = tools_.text;
        for (const auto& [id, digits] : {std::pair{"ltrArabicDigits", img::CharStyle::Digits::Western}, {"hindiDigits", img::CharStyle::Digits::ArabicIndic}, {"farsiDigits", img::CharStyle::Digits::Persian}}) {
            QAction* a = commands_[QStringLiteral("type.languageOptions.") + QLatin1String(id)];
            a->setCheckable(true);
            a->setEnabled(s);
            a->setChecked(s && !tools_.mixedText(img::CharPatch::Digits) && next.digits == digits);
        }
        {
            const img::TextContent* aimed = typing ? currentCanvas()->editedContent() : aaTexts.empty() ? nullptr : s->doc().layer(aaTexts.back()).text.get();
            QAction* a = commands_[QStringLiteral("type.languageOptions.standardVerticalRomanAlignment")];
            a->setCheckable(true);
            a->setEnabled(aimed && aimed->vertical);
            a->setChecked(aimed && !next.hasFeature(img::CharStyle::RotateRoman)); // droits, un caractère par carré (PhotoCraft #26783)
        }
        for (const bool v : {false, true}) {
            QAction* a = commands_[v ? QStringLiteral("type.orientation.vertical") : QStringLiteral("type.orientation.horizontal")];
            a->setCheckable(true);
            // Sur tous les textes choisis ; la coche suit le plus haut (PhotoCraft #32349)
            const img::TextContent* turned = typing ? currentCanvas()->editedContent() : aaTexts.empty() ? nullptr : s->doc().layer(aaTexts.back()).text.get();
            // Seul choisi et tout verrouillé par lui-même, le texte la grise (PhotoCraft #32350)
            a->setEnabled(turned && (typing || s->doc().selectedLayers().size() != 1 || !textsLocked(aaTexts, true)));
            a->setChecked(turned && turned->vertical == v);
        }
        // Un texte et une forme choisis ensemble : ni l'un ni l'autre actif ne la propose (PhotoCraft #30596)
        const std::vector<int> two = s ? s->doc().selectedLayers() : std::vector<int>{};
        const bool mixed = two.size() == 2 && ((s->doc().layer(two[0]).text && s->doc().layer(two[1]).shape) || (s->doc().layer(two[0]).shape && s->doc().layer(two[1]).text));
        commands_[QStringLiteral("layer.rasterize.shape")]->setEnabled(rasterizes(Session::RasterizeKind::Shape) && !mixed);
        commands_[QStringLiteral("layer.rasterize.vectorMask")]->setEnabled(active && active->vmask);
        bool anyText = false;
        if (s)
            for (const img::Layer& l : s->doc().layers()) anyText = anyText || l.text || l.vmask || l.smart;
        commands_[QStringLiteral("layer.rasterize.allLayers")]->setEnabled(anyFill || anyText);
        // Même commande, libellé selon le calque actif, comme dans Photoshop
        const bool clipped = active && s->clippingReleases();
        QAction* clip = commands_[QStringLiteral("layer.createClippingMask")];
        clip->setText(clipped ? tr("Annuler le masque d'écrêtage") : tr("Créer un masque d'écrêtage"));
        clip->setEnabled(s && (clipped || !s->clipTargets().empty()));
    }
    // Masque de fusion : on en ajoute un au calque qui n'en a pas ; les autres commandes demandent un masque.
    // Comme dans Photoshop, les libellés disent ce que la commande va faire.
    const img::Layer* layer = s ? s->doc().activeLayer() : nullptr;
    const bool mask = layer && layer->mask;
    // L'arrière-plan peut recevoir un masque : il devient d'abord « Calque 0 », comme dans Photoshop
    const bool background = layer && layer->background;
    const bool takes = s && !s->maskTargets().empty();
    commands_[QStringLiteral("layer.layerMask.fromTransparency")]->setEnabled(
        layer && !mask && !layer->pixelsLocked() && (background || !layer->transparencyLocked())); // PhotoCraft #30514
    for (const char* id : {"layer.layerMask.revealAll", "layer.layerMask.hideAll"}) commands_[QLatin1String(id)]->setEnabled(takes);
    for (const char* id : {"layer.layerMask.revealSelection", "layer.layerMask.hideSelection"})
        commands_[QLatin1String(id)]->setEnabled(takes && selected);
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
        // Ajuster à l'écran : grisé sans cible, un calque choisi ou un plan qui en tient un (PhotoCraft #32389)
        const std::vector<int> chosen = d ? d->selectedLayers() : std::vector<int>();
        commands_[QStringLiteral("view.fitArtboardOnScreen")]->setEnabled(std::ranges::any_of(chosen, [&](int i) { return img::artboardOf(*d, i) >= 0; }));
        commands_[QStringLiteral("view.fitLayersOnScreen")]->setEnabled(!chosen.empty());
        commands_[QStringLiteral("view.clearSelectedArtboardGuides")]->setEnabled(
            d && img::withoutArtboardGuides(*d, img::artboardOf(*d, d->active())).size() != d->guides.size());
    }
    const std::vector<int> picked = s ? s->doc().selectedLayers() : std::vector<int>{};
    // Calque › Supprimer nomme la cible, y compris si aucun calque n'est choisi (PhotoCraft #30493).
    const bool plainGroup = layer && layer->group && !layer->artboard && !layer->frame;
    if (s && (s->deletionLocked() || s->deletesEveryLayer())) commands_[QStringLiteral("layer.delete")]->setEnabled(false);
    commands_[QStringLiteral("layer.delete")]->setText(s && picked.size() != 1 ? tr("Calques") : plainGroup ? tr("Groupe") : tr("Calque"));
    // Arrière-plan d'après un calque : un seul calque choisi (PhotoCraft #17306), ni groupe ni réglage
    commands_[QStringLiteral("layer.new.backgroundFromLayer")]->setEnabled(s && !s->doc().hasBackground() && layer && picked.size() < 2 && !layer->group &&
                                                                           !layer->adjustment && !layer->filterLayer);
    // Le menu ne montre que l'une des deux : Calque d'après l'arrière-plan sans document ou avec un Arrière-plan (PhotoCraft #16761)
    for (const bool back : {true, false}) {
        QAction* a = commands_[back ? QStringLiteral("layer.new.layerFromBackground") : QStringLiteral("layer.new.backgroundFromLayer")];
        const bool absent = back != (!s || s->doc().hasBackground());
        if (a->property(ColorMenu::kAbsent).toBool() == absent) continue;
        a->setProperty(ColorMenu::kAbsent, absent);
        a->setVisible(!absent);
    }
    // Groupe d'après des calques : ni l'arrière-plan (PhotoCraft #14709) ni un plan de travail (#18190) n'entre dans un
    // groupe ; Associer les calques, lui, ne change pas
    commands_[QStringLiteral("layer.new.groupFromLayers")]->setEnabled(layer && std::none_of(picked.begin(), picked.end(), [&](int k) {
        return s->doc().layer(k).background || s->doc().layer(k).artboard;
    }));
    commands_[QStringLiteral("layer.layerMask.apply")]->setEnabled(mask && s->canApplyMask());
    commands_[QStringLiteral("layer.layerMask.delete")]->setEnabled(mask && !s->maskLocked());
    commands_[QStringLiteral("layer.layerMask.addAnother")]->setEnabled(s && s->canAddExtraMask());
    // Masques dynamiques (Imagine) : premier masque du calque, ou un de plus
    using Dynamic = img::DynamicMask::Kind;
    for (const auto& [id, kind] : {std::pair("layer.layerMask.dynamicLuminosity", Dynamic::Luminosity), std::pair("layer.layerMask.dynamicHue", Dynamic::Hue),
                                   std::pair("layer.layerMask.dynamicBand", Dynamic::Band)})
        commands_[QLatin1String(id)]->setEnabled(s && s->canAddDynamicMask(kind));
    commands_[QStringLiteral("layer.layerMask.paintDynamic")]->setEnabled(mask && s->chosenMask()->dynamic && !s->maskLocked());
    for (const char* id : {"layer.layerMask.enabled", "layer.layerMask.linked"}) commands_[QLatin1String(id)]->setEnabled(mask);
    commands_[QStringLiteral("layer.layerMask.enabled")]->setText(!mask || !s->chosenMask()->enabled ? tr("Activer") : tr("Désactiver")); // un mot, comme au menu Calque (PhotoCraft #30526)
    commands_[QStringLiteral("layer.layerMask.linked")]->setText(!mask || s->chosenMask()->linked ? tr("Délier") : tr("Lier"));
    // Masque vectoriel : un calque de forme a déjà le sien (sa forme) ; un groupe en prend un comme un calque
    const bool vmask = layer && layer->vmask;
    // Un fond de couleur unie qui a un masque vectoriel est une forme aussi : tout ce sous-menu est grisé (PhotoCraft #30656)
    const bool shape = layer && (layer->shape || (vmask && layer->fill && layer->fill->kind == img::FillContent::Kind::Solid));
    // Sur l'Arrière-plan, ces deux commandes le changent d'abord en Calque 0 (PhotoCraft #30651).
    const bool vectorBackground = background && picked.size() == 1 && !(layer->allLocks() & img::LockAll) && !s->inQuickMask() &&
                                  s->doc().color.format.mode != img::ColorMode::Bitmap && s->doc().color.format.mode != img::ColorMode::Indexed &&
                                  s->doc().color.format.mode != img::ColorMode::Multichannel;
    // Un seul calque à la fois ; Tout verrouiller du calque lui-même ne laisse qu'Activer et Lier (PhotoCraft #30653)
    const bool vectorOne = layer && picked.size() <= 1, vectorFree = vectorOne && !(layer->locks & img::LockAll);
    for (const char* id : {"layer.vectorMask.revealAll", "layer.vectorMask.hideAll"})
        commands_[QLatin1String(id)]->setEnabled(vectorFree && !vmask && (!background || vectorBackground));
    commands_[QStringLiteral("layer.vectorMask.currentPath")]->setEnabled(vectorFree && !vmask && s->targetPath() >= 0);
    commands_[QStringLiteral("layer.vectorMask.apply")]->setEnabled(vectorOne && s->canApplyVectorMask());
    commands_[QStringLiteral("layer.vectorMask.delete")]->setEnabled(vectorFree && vmask && !shape);
    updateDefineShape();
    commands_[QStringLiteral("layer.vectorMask.enabled")]->setEnabled(vectorOne && vmask && !shape);
    commands_[QStringLiteral("layer.vectorMask.linked")]->setEnabled(vectorOne && vmask && !shape);
    commands_[QStringLiteral("layer.vectorMask.enabled")]->setText(vmask && layer->vmask->enabled ? tr("Désactiver le masque vectoriel")
                                                                                                    : tr("Activer le masque vectoriel"));
    commands_[QStringLiteral("layer.vectorMask.linked")]->setText(vmask && layer->vmask->linked ? tr("Délier le masque vectoriel")
                                                                                                  : tr("Lier le masque vectoriel"));
    // Groupes et ordre de la pile
    const bool group = layer && layer->group, inGroup = layer && layer->depth > 0;
    commands_[QStringLiteral("layer.ungroupLayers")]->setEnabled(group || inGroup);
    const bool several = s && s->doc().selectedBlocks().size() > 1;
    commands_[QStringLiteral("layer.mergeLayers")]->setEnabled(s && (several || s->doc().canMergeClipping(s->doc().active()) || !s->doc().mergeDownRefused(s->doc().active())));
    commands_[QStringLiteral("layer.mergeLayers")]->setText(several ? tr("Fusionner les calques") : group ? tr("Fusionner le groupe")
                                                            : s && s->doc().canMergeClipping(s->doc().active()) ? tr("Fusionner le masque d'écrêtage")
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
            // Un calque masqué n'a rien à montrer ; l'arrière-plan veut une sélection (PhotoCraft #30946)
            if (sid == "edit.contentAwareScale" && layer && (!layer->visible || (layer->background && !s->doc().hasSelection()))) {
                a->setEnabled(false);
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
    // Avec un autre outil, celui choisi dans le panneau Tracés : seules les commandes qui ouvrent une boîte le prennent (PhotoCraft #29673)
    const bool panelPath = currentCanvas() && currentCanvas()->panelPathTarget();
    // Le tracé de travail choisi dans le panneau tourne et se reflète seul avec tout outil (PhotoCraft #29734)
    const bool workTurns = s && currentCanvas() && !currentCanvas()->isTransforming() && s->turnsWorkPath();
    if (workTurns)
        for (const char* id : {"edit.transform.rotate180", "edit.transform.rotate90Cw", "edit.transform.rotate90Ccw", "edit.transform.flipHorizontal", "edit.transform.flipVertical"})
            commands_[QLatin1String(id)]->setEnabled(true);
    if (QAction* a = commands_.value(QStringLiteral("edit.freeTransform"))) {
        if (!a->property("plainText").isValid()) a->setProperty("plainText", a->text());
        const CanvasWidget* c = currentCanvas();
        // Des points choisis avec la Sélection directe : eux seuls (PhotoCraft #13209, #16902)
        const bool points = pathTarget && !c->pathTransformKnots().empty();
        if (transformMenu_) transformMenu_->setTitle(points ? tr("Transformation des points") : pathTarget || panelPath ? tr("Transformation du tracé") : transformMenuTitle_);
        a->setText(points ? tr("Transformation manuelle des points") : pathTarget || panelPath ? tr("Transformation libre du tracé") : a->property("plainText").toString());
    }
    // Un calque de texte ne se tord pas (Photoshop grise Torsion et Perspective) ; seul, il prend les styles de Déformation, sans
    // fractionnement (PhotoCraft #3004)
    if ((layer && layer->text && !many && !pathTarget) || manyText)
        for (const char* id : {"edit.transform.distort", "edit.transform.perspective", "edit.transform.splitWarpHorizontally",
                               "edit.transform.splitWarpVertically", "edit.transform.splitWarpCrosswise", "edit.transform.removeWarpSplit"})
            commands_[QLatin1String(id)]->setEnabled(false);
    if (manyText) commands_[QStringLiteral("edit.transform.warp")]->setEnabled(false);
    // À nouveau : une perspective ou une torsion ne se répète pas sur du texte modifiable, même au fond d'un groupe (PhotoCraft #19416)
    if (againNeedsPixels()) commands_[QStringLiteral("edit.transform.again")]->setEnabled(false);
    {
        // Coché tant que l'objet dynamique actif est déformé, ou que sa grille est ouverte : la choisir la modifie (PhotoCraft #9798)
        QAction* warp = commands_[QStringLiteral("edit.transform.warp")];
        const CanvasWidget* c = currentCanvas();
        warp->setCheckable(true);
        warp->setChecked((c && c->isTransforming() && tools_.transform.warp) || (layer && layer->smart && std::ranges::any_of(layer->smart->steps, [](const auto& step) {
            const auto* w = std::get_if<img::Warp>(&step);
            return w && !w->isIdentity();
        })));
    }
    // Un calque de texte seul avec une sélection : ni Transformation manuelle ni sous-menu, À nouveau compris. Un masque ou un
    // tracé visé et des calques liés gardent leurs règles, une boîte ouverte aussi (PhotoCraft #29669)
    if (CanvasWidget* c = currentCanvas(); c && !c->isTransforming() && selected && layer && layer->text && !many && !pathTarget && !s->maskTransformTarget() &&
                                           s->alphaTarget() < 0 && !s->inQuickMask() && !s->editingVectorMask())
        for (const char* id : {"edit.freeTransform", "edit.transform.scale", "edit.transform.rotate", "edit.transform.skew", "edit.transform.warp", "edit.transform.again",
                               "edit.transform.rotate180", "edit.transform.rotate90Cw", "edit.transform.rotate90Ccw", "edit.transform.flipHorizontal",
                               "edit.transform.flipVertical"})
            if (!workTurns || !(std::string_view(id).starts_with("edit.transform.rotate") || std::string_view(id).starts_with("edit.transform.flip")) ||
                std::string_view(id) == "edit.transform.rotate")
                commands_[QLatin1String(id)]->setEnabled(false);
    // Déformation : un calque à la fois, ni plusieurs calques ni un groupe, un plan de travail compris (PhotoCraft
    // #18500, #25371) ; le tracé choisi et le masque ciblé suivent leur propre règle
    if (CanvasWidget* c = currentCanvas(); c && !c->isTransforming() && !pathTarget && (!s->transformMembers().empty() || s->linkedToBackground()))
        for (const char* id : {"edit.transform.warp", "edit.transform.splitWarpHorizontally", "edit.transform.splitWarpVertically",
                               "edit.transform.splitWarpCrosswise", "edit.transform.removeWarpSplit"})
            commands_[QLatin1String(id)]->setEnabled(false);
    // Calque de pixels ou objet dynamique seul et masqué (PhotoCraft #25418, #28115), ou verrous qui retiennent l'objet ou les pixels sélectionnés
    // (#25417, #28136) : la Transformation manuelle et Édition › Transformation sont grisées. Une couche alpha, le masque
    // rapide et le masque délié se transforment à leur place ; À nouveau reprend sur le calque même
    if (CanvasWidget* c = currentCanvas(); c && !c->isTransforming() && layer && s->alphaTarget() < 0 && !s->inQuickMask()) {
        const bool hidden = s->hiddenForTransform(), locked = s->transformGreyed(), again = s->transformGreyed(false);
        for (const char* id : {"edit.freeTransform", "edit.transform.scale", "edit.transform.rotate", "edit.transform.skew", "edit.transform.distort",
                               "edit.transform.perspective", "edit.transform.warp", "edit.transform.splitWarpHorizontally",
                               "edit.transform.splitWarpVertically", "edit.transform.splitWarpCrosswise", "edit.transform.removeWarpSplit",
                               "edit.transform.again", "edit.transform.rotate180", "edit.transform.rotate90Cw", "edit.transform.rotate90Ccw",
                               "edit.transform.flipHorizontal", "edit.transform.flipVertical"}) {
            const std::string_view sid(id);
            const bool repeats = sid == "edit.transform.again";
            const bool turns = sid != "edit.transform.rotate" && (sid.starts_with("edit.transform.rotate") || sid.starts_with("edit.transform.flip"));
            // Le tracé visé se transforme seul, malgré les verrous ; masqué, l'objet garde ses rotations et symétries grisées
            if (repeats ? hidden || again : pathTarget || (turns && workTurns) ? hidden && turns : hidden || locked) commands_[QLatin1String(id)]->setEnabled(false);
        }
        if (!pathTarget && s->lockedArtboardTarget()) commands_[QStringLiteral("edit.freeTransform")]->setEnabled(false);
        // Transformer à nouveau : l'arrière-plan seul demande une sélection (PhotoCraft #29741)
        if (!pathTarget && layer->background && !selected && s->doc().selectedLayers().size() < 2 && !s->againTakesBackground())
            commands_[QStringLiteral("edit.transform.again")]->setEnabled(false);
    }
    // Le masque vectoriel visé tourne ou se reflète seul : « Tout verrouiller » seul le retient (PhotoCraft #28136)
    if (CanvasWidget* c = currentCanvas(); c && !c->isTransforming() && !pathTarget && s->editingVectorMask())
        for (const char* id : {"edit.transform.rotate180", "edit.transform.rotate90Cw", "edit.transform.rotate90Ccw", "edit.transform.flipHorizontal",
                               "edit.transform.flipVertical"})
            commands_[QLatin1String(id)]->setEnabled(!s->hiddenForTransform() && !(layer->allLocks() & img::LockAll));
    if (panelPath)
        for (const char* id : {"edit.freeTransform", "edit.transform.scale", "edit.transform.rotate", "edit.transform.skew", "edit.transform.distort",
                               "edit.transform.perspective", "edit.transform.warp"})
            commands_[QLatin1String(id)]->setEnabled(true);
    // La boîte de l'échelle basée sur le contenu ne change pas de transformation et ne tourne pas (PhotoCraft #30936)
    if (const CanvasWidget* c = currentCanvas(); c && c->isTransforming() && tools_.transform.contentAware)
        for (const auto& [id, action] : commands_.asKeyValueRange())
            if (id == QLatin1String("edit.freeTransform") || id == QLatin1String("edit.contentAwareScale") || (id.startsWith(QLatin1String("edit.transform.")) && action)) action->setEnabled(false);
    // Déformation de la marionnette : un calque de pixels ou un objet dynamique seul, ni arrière-plan ni verrouillé (PhotoCraft)
    if (QAction* a = commands_.value(QStringLiteral("edit.puppetWarp"))) a->setEnabled(s && !panelPath && (s->canPuppetWarp() || (s->puppetWarpNeedsPixels() && !currentCanvas()->isEditingText()))); // elle travaille sur les pixels du calque, comme l'échelle ci-dessous
    if (QAction* a = commands_.value(QStringLiteral("edit.perspectiveWarp"))) a->setEnabled(s && s->canPuppetWarp(true));
    // Echelle basée sur le contenu : un calque de pixels seulement (PhotoCraft)
    if (panelPath || (layer && (layer->shape || layer->text || layer->smart))) commands_[QStringLiteral("edit.contentAwareScale")]->setEnabled(false);
    // Afficher/masquer les repères : la grille de déformation ouverte, pas le cylindre, qui a ses propres lignes
    if (QAction* a = commands_.value(QStringLiteral("edit.transform.toggleWarpGuides"))) {
        const auto& w = tools_.transform.warp;
        a->setEnabled(currentCanvas() && currentCanvas()->isTransforming() && w && w->style != img::WarpStyle::Cylinder);
    }
    // Supprimer le fractionnement : un seul point choisi au croisement de deux lignes, hors du bord (PhotoCraft #12942)
    if (QAction* a = commands_.value(QStringLiteral("edit.transform.removeWarpSplit")))
        a->setEnabled(a->isEnabled() && currentCanvas() && currentCanvas()->pickedWarpCrossing());
    // Convertir le point d'ancrage : un seul point de fractionnement choisi, bord compris (PhotoCraft #28381)
    if (QAction* a = commands_.value(QStringLiteral("edit.transform.convertWarpAnchorPoint")))
        a->setEnabled(currentCanvas() && currentCanvas()->pickedSplitPoint().has_value());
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
            "filter.filterGallery", "filter.lensCorrection", "filter.adaptiveWideAngle", "filter.vanishingPoint", "filter.cameraRaw", "filter.liquify",
            "layer.arrange.bringForward", "layer.arrange.bringToFront", "layer.arrange.sendBackward", "layer.arrange.sendToBack",
            "layer.createClippingMask", "layer.delete", "layer.duplicate", "layer.exportAs", "layer.quickExportAsPng", "layer.groupLayers",
            "layer.hideLayers", "layer.lockLayers", "layer.mergeLayers", "layer.new.groupFromLayers", "layer.new.layerViaCopy",
            "layer.new.layerViaCut", "layer.layerMask.revealSelection", "layer.layerStyle.blendingOptions", "layer.layerStyle.bevelEmboss",
            "layer.layerStyle.stroke", "layer.layerStyle.innerShadow", "layer.layerStyle.innerGlow", "layer.layerStyle.satin",
            "layer.layerStyle.colorOverlay", "layer.layerStyle.gradientOverlay", "layer.layerStyle.patternOverlay",
            "layer.layerStyle.outerGlow", "layer.layerStyle.dropShadow", "layer.layerStyle.copyLayerStyle", "select.isolateLayers"};
        for (const char* id : kNeedLayer)
            if (QAction* a = commands_.value(QLatin1String(id))) a->setEnabled(false);
        // Suppr ne vise pas toujours le calque : une couche alpha ou le masque temporaire, une note, un tracé
        const bool note = tools_.tool == Tool::Note && s->selectedNote() >= 0;
        commands_[QStringLiteral("edit.clear")]->setEnabled((selected && s->alphaRow() >= 0) || note || currentCanvas()->clearsWorkPath());
    }
    // Calque › Nouveau dans les modes sans calques, ligne par ligne comme PhotoCraft (#16762, #17370, #18163, #20028).
    // Nouveau calque reste actif en Bitmap et Multicouche, où il dit pourquoi il refuse ; les plans de travail d'après
    // un groupe ou des calques ne dépendent pas du mode.
    if (s && !s->layerModeRefusal().isEmpty()) {
        for (const char* id : {"layer.new.layerFromBackground", "layer.new.group", "layer.new.artboard", "layer.new.frameFromLayers",
                               "layer.new.layerViaCopy", "layer.new.layerViaCut"})
            commands_[QLatin1String(id)]->setEnabled(false);
        if (s->doc().color.format.mode == img::ColorMode::Indexed)
            for (const char* id : {"layer.new.layer", "layer.new.backgroundFromLayer", "layer.new.groupFromLayers", "layer.groupLayers", "layer.lockLayers"})
                commands_[QLatin1String(id)]->setEnabled(false);
    }
    // Calque par Couper ne prend qu'un calque ; Par Copier duplique tous ceux choisis (PhotoCraft #30560)
    if (s && s->doc().selectedLayers().size() > 1) commands_[QStringLiteral("layer.new.layerViaCut")]->setEnabled(false);
    // Dans un groupe entièrement verrouillé, le calque ne se coupe pas ; ses propres verrous n'y font rien (PhotoCraft #18277)
    if (const img::Layer* cut = s ? s->doc().activeLayer() : nullptr; cut && (cut->groupLocks & img::LockAll))
        commands_[QStringLiteral("layer.new.layerViaCut")]->setEnabled(false);
    // Zoom avant : grisé au plus grand zoom ; le menu du clic droit le propose encore (PhotoCraft #32393)
    zoomFull_ = s && currentCanvas()->zoomFull();
    if (zoomFull_) commands_[QStringLiteral("view.zoomIn")]->setEnabled(false);
    // L'arrière-plan seul n'a rien hors du document : Tout faire apparaître est grisé ; une étape d'action le lance quand même
    // (PhotoCraft #30442)
    if (s && s->doc().layerCount() == 1 && s->doc().layer(0).background)
        for (const char* id : {"image.revealAll", "layer.mergeVisible", "layer.flattenImage"}) commands_[QLatin1String(id)]->setEnabled(false); // PhotoCraft enable_rules.rs
    // Un seul Arrière-plan visible ne se masque pas ; masqué par son œil, il se montre encore (PhotoCraft #30569)
    if (s && s->doc().layerCount() == 1 && s->doc().layer(0).background && s->doc().layer(0).visible) commands_[QStringLiteral("layer.hideLayers")]->setEnabled(false);
    // Dupliquer le calque : grisé en Bitmap, Couleurs indexées et Multicouche, des modes sans calques (PhotoCraft #27888)
    if (s && !s->duplicateRefusal().isEmpty()) commands_[QStringLiteral("layer.duplicate")]->setEnabled(false);
    // La Galerie de filtres ne prend que le RVB et le gris en 8 bits, sauf sur un masque ou une couche ; grisée avant de
    // proposer de pixelliser un texte. Ses effets ouverts par leur nom gardent leur propre calcul (PhotoCraft #30204)
    {
        QAction* gallery = commands_[QStringLiteral("filter.filterGallery")];
        galleryEffects_ = gallery->isEnabled();
        for (QAction* a : std::as_const(galleryMenuItems_))
            if (a->property("galleryEffect").toBool()) a->setEnabled(galleryEffects_);
        if (galleryRefused(s)) {
            gallery->setEnabled(false);
            if (lastFilter_ && lastFilter_->gallery) commands_[QStringLiteral("filter.lastFilter")]->setEnabled(false);
        }
    }
    updateTaskBar(); // la barre dépend de la sélection, du calque et de l'outil
}

// Nouveau, Style de calque, Créer un masque d'écrêtage et Pixelliser restent actifs ; ce qui suit Répartir n'a pas été mesuré
bool MainWindow::greyedWhileTyping(const QString& id)
{
    static constexpr const char* kRows[] = {
        "copyCSS", "copySvg", "duplicate", "delete", "quickExportAsPng", "exportAs", "renameLayer", "smartFilter", "newFillLayer", "newAdjustmentLayer",
        "newFilterLayer", "blendIntoScene", "layerContentOptions", "layerMask", "maskAllObjects", "vectorMask", "smartObjects", "videoLayers",
        "groupLayers", "ungroupLayers", "hideLayers", "arrange", "combineShapes", "align", "distribute"};
    if (!id.startsWith(QLatin1String("layer."))) return false;
    const QStringView row = QStringView(id).mid(6);
    return std::ranges::any_of(kRows, [row](const char* name) {
        const QLatin1String n(name);
        return row.startsWith(n) && (row.size() == n.size() || row[n.size()] == QLatin1Char('.'));
    });
}

// PhotoCraft 26949244a8. Une action rejouée ne s'arrête pas pour elle.
void MainWindow::notePatternPreview()
{
    const QString key = QStringLiteral("dialogs/patternPreviewSkip");
    if (actionsPanel_->playing() || QSettings().value(key).toBool()) return;
    auto* box = new QMessageBox(QMessageBox::Information, tr("Aperçu du motif"),
                                tr("La transformation de calques de pixels dans l'Aperçu du motif peut donner des résultats inattendus. "
                                   "Pour de meilleurs résultats, utilisez des objets dynamiques."),
                                QMessageBox::Ok, this);
    box->setObjectName(QStringLiteral("patternPreviewNote"));
    box->setAttribute(Qt::WA_DeleteOnClose);
    auto* skip = new QCheckBox(tr("Ne plus afficher"));
    box->setCheckBox(skip);
    connect(box, &QDialog::finished, this, [skip, key] {
        if (skip->isChecked()) QSettings().setValue(key, true);
    });
    box->open();
}

// Aperçu du motif : impossible à mettre en marche devant des plans de travail (PhotoCraft #32399)
bool MainWindow::patternPreviewRefused() const
{
    const Session* s = currentSession();
    return s && std::ranges::any_of(s->doc().layers(), [](const img::Layer& l) { return l.artboard.has_value(); });
}

bool MainWindow::galleryRefused(const Session* s)
{
    if (!s || s->grayTarget() || !s->allColorsTargeted()) return false;
    const img::PixelFormat& f = s->doc().color.format;
    switch (f.mode) {
    case img::ColorMode::Cmyk:
    case img::ColorMode::Lab:
    case img::ColorMode::Multichannel: return true;
    case img::ColorMode::Rgb:
    case img::ColorMode::Grayscale: return f.sample != img::SampleType::U8;
    default: return false;
    }
}

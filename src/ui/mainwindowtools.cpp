// Outils, édition du texte, touches temporaires et barre des tâches contextuelle.
#include "mainwindow.h"
#include "mainwindow_p.h"
#include "mainwindowmenus_p.h"

#include "actionrecorder.h"
#include "adjustdialogs.h"
#include "brushespanel.h"
#include "brushsettingspanel.h"
#include "canvaswidget.h"
#include "characterpanel.h"
#include "colormenu.h"
#include "colorpanel.h"
#include "colorpicker.h"
#include "colorwell.h"
#include "core/artboard.h"
#include "core/colormanage.h"
#include "core/colormode.h"
#include "core/frame.h"
#include "core/psd/atn.h"
#include "dashdialog.h"
#include "diagnostics.h"
#include "glyphspanel.h"
#include "gradientpicker.h"
#include "gradienttaskbar.h"
#include "icons.h"
#include "layerstyledialog.h"
#include "newbrushdialog.h"
#include "opentype.h"
#include "optionsbar.h"
#include "paragraphpanel.h"
#include "patternpicker.h"
#include "presetmanager.h"
#include "propertiespanel.h"
#include "session.h"
#include "swatchespanel.h"
#include "shapepicker.h"
#include "shortcutsdialog.h"
#include "slicedialogs.h"
#include "stylepicker.h"
#include "textrender.h"
#include "textstylespanel.h"
#include "toolbox.h"
#include "toolpresets.h"
#include "typetaskbar.h"
#include "theme.h"

#include <QAbstractButton>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QImage>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QObject>
#include <QPointF>
#include <QPolygonF>
#include <QRectF>
#include <QScopeGuard>
#include <QScopedValueRollback>
#include <QSettings>
#include <QSignalBlocker>
#include <QSize>
#include <QSizeF>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStatusBar>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QToolButton>
#include <QTransform>
#include <QVBoxLayout>
#include <QWidget>
#include <QWidgetAction>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace mainwindow;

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

void MainWindow::lendTool(std::optional<Tool> shown)
{
    toolBox_->lend(shown);
    optionsBar_->lend(shown);
}

void MainWindow::setTool(Tool tool)
{
    if (!toolInfo(tool).done) return;
    if (comparing() && tool != Tool::Hand && tool != Tool::Zoom) endCompare(false); // un autre outil finit la comparaison
    // Une touche tenue et le stylet retourné rendront l'outil : il n'est pas encore quitté
    const Tool leaving = heldTool_ ? heldTool_->previous : tools_.penTool.value_or(tools_.tool);
    const bool pencilNormal = !toolKeyDown_ && !penFlipping_ && !toolReturns_ && tool != Tool::Pencil && ((heldTool_ && heldTool_->pencilNormal) || pencilModeRefused(leaving));
    heldTool_.reset(); // une sélection explicite remplace le choix temporaire
    textReturn_.reset();
    if (!toolKeyDown_ && !penFlipping_) tools_.penTool.reset(); // de même pour la Gomme du stylet retourné
    setHomeVisible(false);
    if (CanvasWidget* c = currentCanvas(); c && tool != tools_.tool) c->cancelToolGesture(); // avant de valider le cadre de recadrage
    if (!settleTransforms()) return; // changer d'outil valide la transformation en cours, comme dans Photoshop
    if (tool != Tool::ObjectSelection) {
        objectPreviewHeld_.clear();
        tools_.object.showAll = false;
    }
    if (tool != Tool::Artboard) tools_.artboard.adding = false; // « Ajouter un plan de travail » aussi (PhotoCraft #11386)
    if (tool != Tool::AdjustmentBrush) tools_.adjustmentBrush.chooseObject = false; // « Choisir un objet » finit avec l'outil (PhotoCraft #20043)
    const bool leavingCrop = tools_.tool == Tool::Crop && tool != Tool::Crop;
    if (CanvasWidget* c = currentCanvas(); c && leavingCrop && c->cropPending()) c->commitCrop(); // et le cadre de recadrage
    if (tool != tools_.tool) // changer d'outil pose les pixels qui flottent
        for (int i = 0; i < tabs_->count(); ++i)
            if (CanvasWidget* c = canvasAt(i)) c->session()->dropFloating();
    // Un autre outil fait oublier la fin du trait : Maj + clic repart seul, même au retour (PhotoCraft #17669). Une touche tenue et le
    // stylet retourné ne quittent pas l'outil.
    if (tool != tools_.tool && !toolKeyDown_ && !penFlipping_ && !toolReturns_) ++tools_.lineBreaks;
    tools_.noteRecentBrush(); // à la taille où l'outil la laisse
    const bool pathToolChanged = (tools_.tool == Tool::PathSelection) != (tool == Tool::PathSelection);
    tools_.tool = tool;
    tools_.syncShapeStroke();
    if (pencilNormal) setPencilNormal();
    switch (tool) {
    case Tool::Brush: case Tool::Pencil: case Tool::MixerBrush: case Tool::Eraser: case Tool::CloneStamp: case Tool::PatternStamp: case Tool::HistoryBrush:
    case Tool::ArtHistoryBrush: case Tool::Blur: case Tool::Sharpen: case Tool::Smudge: case Tool::Dodge: case Tool::Burn: case Tool::Sponge: lastPaintTool_ = tool; break;
    case Tool::Healing: case Tool::SpotHealing: case Tool::Remove: case Tool::BackgroundEraser: case Tool::ColorReplacement: case Tool::AdjustmentBrush:
    case Tool::QuickSelection: case Tool::SelectionBrush: lastPaintTool_ = Tool::Brush; break; // non mesurés
    default: break;
    }
    if (!toolKeyDown_) dropOtherToolPreset();
    if (diagnostics::enabled()) diagnostics::record("tool.selected", currentSession(), &tools_);
    toolBox_->setCurrent(tool);
    if (toolPresetsPanel_ && toolPresetsPanel_->currentOnly()->isChecked()) toolPresetsPanel_->refresh();
    updateStatus();
    if (infoRow(StatusInfo::CurrentTool)) updateInfoStatus();
    if (CanvasWidget* c = currentCanvas()) c->toolChanged();
    if (tool == Tool::AdjustmentBrush) {
        // Les couleurs du masque disent si l'on ajoute ou soustrait ; celles de l'image n'y changent rien
        const bool mask = tools_.colorPair == ToolState::ColorPair::Mask;
        tools_.adjustmentBrush.seen = mask ? QColor() : tools_.foreground;
        if (const Session* s = currentSession(); s && mask) adjustmentBrushColor(tools_, s->doc().activeLayer());
    }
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
    // Le Recadrage travaille sur une vue droite
    for (const char* id : {"view.rotateLeft", "view.rotateRight", "view.resetView"}) commands_[QLatin1String(id)]->setEnabled(currentCanvas() && tool != Tool::Crop);
}

void MainWindow::alignLayers(int edge, bool toCanvas)
{
    Session* s = idleSession();
    QString why;
    if (!s) return;
    if (s->alignLayers(edge, &why, toCanvas)) {
        if (toCanvas) recorder::add({.kind = recorder::Kind::AlignCanvas, .v = {double(edge)}}); // l'étape « alignToCanvas » d'un .atn
    } else if (!why.isEmpty()) QMessageBox::information(this, tr("Imagine"), tr("Impossible d'aligner : %1").arg(why));
}

void MainWindow::alignFromBar(int edge)
{
    static constexpr const char* names[] = {"topEdges", "verticalCenters", "bottomEdges", "leftEdges", "horizontalCenters", "rightEdges"};
    if (edge < 0 || edge > 5) return;
    if (tools_.move.alignToCanvas) alignLayers(edge, true);
    else commands_[QStringLiteral("layer.align.") + QLatin1String(names[edge])]->trigger(); // les actions l'enregistrent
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
    // Depuis le panneau Calques, la boîte de transformation ouverte s'applique d'abord : l'aperçu du style montre le calque à sa
    // place (PhotoCraft #4821)
    if (CanvasWidget* c = currentCanvas(); c && c->isTransforming()) {
        if (!c->applyTransform()) return;
        c->session()->finishLate(); // la boîte se règle sur le résultat
    }
    Session* s = idleSession();
    if (!s) return;
    const int i = s->doc().active();
    if (!s->canStyle(i) || s->doc().layer(i).background) return; // pas de style sur l'Arrière-plan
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
    start.frameW = static_cast<float>(frame.w), start.frameH = static_cast<float>(frame.h);
    start.mode = s->doc().color.format.mode;
    const img::Layer original = l;
    bool previewed = false;
    const auto apply = [s, i, &original, &previewed](const LayerStyleDialog::State& st) {
        previewed = true;
        s->setStyleState(i, st.style, st.blend, st.opacity, st.fill, st.light, st.advanced, &original);
    };
    LayerStyleDialog dlg(this, start, page, apply, l.group);
    dlg.editName(QString::fromStdString(l.name));
    // Un glisser sur l'image règle l'effet montré ; la barre d'état le dit
    const auto hint = [this, empty = frame.empty()](img::FxKind shown) {
        const bool hand = tools_.tool == Tool::Hand;
        switch (shown) {
        case img::FxKind::DropShadow: return hand || tools_.tool == Tool::Move ? tr("Cliquez et faites glisser pour repositionner l'effet.") : QString();
        case img::FxKind::Satin: return tr("Cliquez et faites glisser pour régler l'effet satin.");
        case img::FxKind::GradientOverlay: return hand && !empty ? tr("Cliquez et faites glisser pour repositionner le dégradé.") : QString();
        case img::FxKind::PatternOverlay: return hand ? tr("Cliquez et faites glisser pour repositionner le motif.") : QString();
        default: return QString();
        }
    };
    QString told;
    const auto clearHint = [this, &told] {
        if (!told.isEmpty() && statusBar()->currentMessage() == told) statusBar()->clearMessage();
        told.clear();
    };
    dlg.attachImageDrag([this] { return tools_.tool == Tool::Hand; }, [this, hint, clearHint, &told](img::FxKind shown) {
        const QString now = hint(shown);
        if (now == told) return;
        clearHint();
        if (!now.isEmpty()) statusBar()->showMessage(told = now);
    });
    const auto closeHint = qScopeGuard(clearHint);
    if (page) dlg.showEffect(*page, true);
    const bool accepted = dlg.exec() == QDialog::Accepted;
    const auto& end = dlg.state();
    if (accepted && s->effectsLocked(i)) { // ouverte par les Options de fusion : OK est refusé, tout le style reste (PhotoCraft)
        if (previewed) apply(start);
        statusBar()->showMessage(tr("Impossible de modifier le style : le calque « %1 » est verrouillé.").arg(QString::fromStdString(l.name)), 5000);
    } else if (accepted && (end.blend != start.blend || end.opacity != start.opacity || end.fill != start.fill ||
                     end.light.angle != start.light.angle || end.light.altitude != start.light.altitude ||
                     end.advanced != start.advanced || img::encodeStyle(end.style) != img::encodeStyle(start.style))) {
        apply(end);
        if (const QString name = dlg.layerName(); !name.isEmpty()) s->renameLayer(i, name, false); // dans la même étape
        s->commit(tr("Style de calque"));
        // Dans une action : ce que devient le calque, pas les champs de la boîte
        auto ops = recorder::look(original, s->doc().layer(i));
        const bool lit = end.light.angle != start.light.angle || end.light.altitude != start.light.altitude;
        const auto style = std::ranges::find(ops, img::atn::Op::Kind::Style, &img::atn::Op::kind);
        if (style != ops.end()) *style = img::atn::styleOp(end.style, lit ? std::optional(end.light) : std::nullopt);
        else if (lit) ops.push_back(img::atn::styleOp(end.style, end.light));
        if (const QString name = dlg.layerName(); !name.isEmpty()) ops.push_back({.kind = recorder::Kind::SetLayer, .v = {-1, -1}, .text = name.toStdString()});
        recorder::instead(ops);
    } else {
        if (previewed) apply(start);
        // Le nom seul : l'étape Renommer le calque (PhotoCraft #14852)
        if (const QString name = accepted ? dlg.layerName() : QString(); !name.isEmpty()) {
            s->renameLayer(i, name);
            recorder::instead({{.kind = recorder::Kind::SetLayer, .v = {-1, -1}, .text = name.toStdString()}});
        }
    }
    updateActions(); // Qt a basculé la coche de l'effet choisi dans le menu
}

// Les sortes de repères du document (de la zone de travail, de plan de travail)
std::pair<bool, bool> MainWindow::heldGuideKinds() const
{
    std::pair held(false, false);
    if (const Session* s = currentSession())
        for (const img::Guide& g : s->doc().guides) (img::isArtboardGuide(s->doc(), g) ? held.second : held.first) = true;
    return held;
}

// Tant que le document n'a que des repères d'une sorte, Afficher › Repères suit cette sorte seule (PhotoCraft #18903, #26787)
std::pair<bool, bool> MainWindow::onlyGuideKind() const
{
    const auto [canvas, board] = heldGuideKinds();
    return {canvas && !board, board && !canvas};
}

// Montre la sorte des repères posés ou déplacés ; l'autre garde son réglage (PhotoCraft #26787)
void MainWindow::revealGuides(const std::vector<img::Guide>& placed)
{
    const Session* s = currentSession();
    if (!s) return;
    for (const img::Guide& g : placed)
        commands_[img::isArtboardGuide(s->doc(), g) ? QStringLiteral("view.show.artboardGuides") : QStringLiteral("view.show.canvasGuides")]->setChecked(true);
}

// Les cases du sous-menu Affichage › Afficher, sans le cadre des carreaux de l'Aperçu du motif (propre au document)
QList<QAction*> MainWindow::showItems() const
{
    QList<QAction*> out;
    for (const MenuEntry& m : menusForRun())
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
    const QAction* guides = commands_.value(QStringLiteral("view.show.guides"));
    const QAction* selection = commands_.value(QStringLiteral("view.show.selectionEdges"));
    const Session* session = currentSession();
    bool allOn = extras->isChecked(), allOff = true;
    for (QAction* a : showItems()) {
        connect(a, &QAction::toggled, this, &MainWindow::updateShowAllNone, Qt::UniqueConnection);
        // Extras décoché : un tiret par case, sauf pour les limites des carreaux (hors de showItems),
        // les repères sans repère posé et une sélection faite depuis (PhotoCraft #18536, #31972).
        const bool dash = !extras->isChecked() && (a != guides || (session && !session->doc().guides.empty()))
                          && (a != selection || !session || !selectionEdgesShown(session));
        if (a->property(ColorMenu::kDash).toBool() != dash) a->setProperty(ColorMenu::kDash, dash);
        allOn = allOn && a->isChecked() == (a != slices);
        allOff = allOff && !a->isChecked();
    }
    // Le cadre des carreaux compte pour Tout et pour Aucun pendant l'Aperçu du motif
    if (const Session* s = currentSession(); patternPreview_ && s) {
        const bool hidden = s->property("tileBoundsHidden").toBool();
        allOn = allOn && !hidden;
        allOff = allOff && hidden;
    }
    const bool doc = !documentActions_.contains(all) || currentSession();
    // Une ligne sans rien à montrer est grisée ; sa case reste (PhotoCraft #18528)
    if (session) {
        const img::Document& d = session->doc();
        const auto guideKind = [&](bool artboard) { return std::ranges::any_of(d.guides, [&](const img::Guide& g) { return img::isArtboardGuide(d, g) == artboard; }); };
        const bool counted = std::ranges::any_of(d.countGroups, [](const auto& g) { return !g.points.empty(); });
        const std::pair<const char*, bool> shows[] = {{"selectionEdges", d.hasSelection()}, {"guides", !d.guides.empty()}, {"canvasGuides", guideKind(false)},
                                                      {"artboardGuides", guideKind(true)}, {"count", counted}, {"notes", !d.notes.empty()}};
        for (const auto& [id, on] : shows)
            if (QAction* a = commands_.value(QLatin1String("view.show.") + QLatin1String(id))) a->setEnabled(on);
    }
    all->setEnabled(doc && !allOn);
    none->setEnabled(doc && !allOff);
}

// Extras (Ctrl+H) cache les repères, la grille, les tranches, les annotations, le comptage et le tracé cible
int MainWindow::liveShow() const
{
    const std::pair<bool, int> all[] = {{viewExtras_.grid, ShowGrid}, {gridOverExtras_, ShowGridOverExtras}, {viewExtras_.smartGuides, ShowSmartGuides},
                                        {canvasGuides_, ShowCanvasGuides}, {artboardGuides_, ShowArtboardGuides}, {viewExtras_.layerEdges, ShowLayerEdges},
                                        {viewExtras_.selectionEdges, ShowSelectionEdges}, {showSlices_, ShowSlices}, {showTargetPath_, ShowTargetPath},
                                        {viewExtras_.snap, ShowSnap}, {viewExtras_.snapGuides, ShowSnapGuides}, {viewExtras_.snapGrid, ShowSnapGrid},
                                        {viewExtras_.snapLayers, ShowSnapLayers}, {viewExtras_.snapSlices, ShowSnapSlices}, {viewExtras_.snapBounds, ShowSnapBounds}, {patternPreview_, ShowPattern}};
    int flags = 0;
    for (const auto& [on, bit] : all) flags |= on ? bit : 0;
    return flags;
}

int MainWindow::showOf(const Session* s) const
{
    if (s && s == shownSession_) return liveShow();
    const QVariant kept = s ? s->property("showFlags") : QVariant();
    return kept.isValid() ? kept.toInt() : (newShow_ & ShowInherited) | ShowSelectionEdges | ShowTargetPath | (liveShow() & ShowPattern) |
                                         (s ? liveShow() & (ShowSnap | ShowSnapTo) : (liveShow() & ShowSnapTo) | (lastSnap_ ? ShowSnap : 0));
}

void MainWindow::loadShow(Session* s)
{
    if (s && s == shownSession_) return;
    if (shownSession_) shownSession_->setProperty("showFlags", liveShow());
    const int flags = showOf(s);
    shownSession_ = s;
    gridOverExtras_ = flags & ShowGridOverExtras;
    const std::tuple<const char*, bool*, int> all[] = {
        {"view.show.grid", &viewExtras_.grid, ShowGrid}, {"view.show.smartGuides", &viewExtras_.smartGuides, ShowSmartGuides},
        {"view.show.canvasGuides", &canvasGuides_, ShowCanvasGuides}, {"view.show.artboardGuides", &artboardGuides_, ShowArtboardGuides},
        {"view.show.layerEdges", &viewExtras_.layerEdges, ShowLayerEdges}, {"view.show.selectionEdges", &viewExtras_.selectionEdges, ShowSelectionEdges},
        {"view.show.slices", &showSlices_, ShowSlices}, {"view.show.targetPath", &showTargetPath_, ShowTargetPath},
        {"view.snap", &viewExtras_.snap, ShowSnap}, {"view.snapTo.guides", &viewExtras_.snapGuides, ShowSnapGuides},
        {"view.snapTo.grid", &viewExtras_.snapGrid, ShowSnapGrid}, {"view.snapTo.layers", &viewExtras_.snapLayers, ShowSnapLayers},
        {"view.snapTo.slices", &viewExtras_.snapSlices, ShowSnapSlices}, {"view.snapTo.documentBounds", &viewExtras_.snapBounds, ShowSnapBounds},
        {"view.patternPreview", &patternPreview_, ShowPattern}};
    for (const auto& [id, flag, bit] : all) {
        *flag = flags & bit;
        if (QAction* a = commands_.value(QLatin1String(id))) {
            const QSignalBlocker quiet(a); // les vues ont déjà ce réglage
            a->setChecked(*flag);
        }
    }
    if ((~QSettings().value(QStringLiteral("view/off"), 0).toInt() ^ flags) & ShowSnapTo) keepView(); // les cibles du document courant
}

void MainWindow::keepShow()
{
    newShow_ = liveShow() & ShowInherited;
    QSettings().setValue(QStringLiteral("view/newShow"), newShow_);
}

void MainWindow::keepView()
{
    const std::pair<bool, int> all[] = {{extrasOn_, OffExtras}, {viewExtras_.pixelGrid, OffPixelGrid}, {showCounts_, OffCounts}, {showNotes_, OffNotes}, {lastSnap_, OffSnap}};
    int off = ~liveShow() & ShowSnapTo;
    for (const auto& [on, bit] : all) off |= on ? 0 : bit;
    QSettings().setValue(QStringLiteral("view/off"), off);
}

ViewExtras MainWindow::shownExtras(const Session* s) const
{
    const int flags = showOf(s);
    ViewExtras e = viewExtras_;
    e.prefs = prefs_;
    e.guides = flags & (ShowCanvasGuides | ShowArtboardGuides) && extrasOn_;
    e.canvasGuides = flags & ShowCanvasGuides;
    e.artboardGuides = flags & ShowArtboardGuides;
    e.grid = flags & ShowGrid && (extrasOn_ || flags & ShowGridOverExtras);
    e.smartGuides = flags & ShowSmartGuides;
    e.snap = flags & ShowSnap;
    e.snapGuides = flags & ShowSnapGuides;
    e.snapGrid = flags & ShowSnapGrid;
    e.snapLayers = flags & ShowSnapLayers;
    e.snapSlices = flags & ShowSnapSlices;
    e.snapBounds = flags & ShowSnapBounds;
    e.pixelGrid = viewExtras_.pixelGrid && extrasOn_;
    e.selectionEdges = flags & ShowSelectionEdges && extrasOn_;
    e.layerEdges = flags & ShowLayerEdges && extrasOn_;
    e.artboardNames = viewExtras_.artboardNames && extrasOn_;
    e.samplers = extrasOn_;
    return e;
}

// Extras décoché cache le contour des sélections ; celui d'une sélection faite ensuite se voit seul, jusqu'au prochain Extras
// décoché (PhotoCraft #5597, #21684)
bool MainWindow::selectionEdgesShown(const Session* s) const
{
    return showOf(s) & ShowSelectionEdges && (extrasOn_ || s->property("selectionOverExtras").toBool());
}

void MainWindow::applyExtras()
{
    updateShowAllNone();
    optionsBar_->setRulerUnit(prefs_.rulerUnit);
    if (propertiesPanel_) {
        propertiesPanel_->setRulerUnit(prefs_.rulerUnit);
        propertiesPanel_->interpolation = prefs_.interpolation();
    }
    for (CanvasWidget* c : findChildren<CanvasWidget*>()) {
        ViewExtras e = shownExtras(c->session());
        const int flags = showOf(c->session());
        // Limites des carreaux : un choix par document (PhotoCraft), retenu par sa session
        e.tileBounds = extrasOn_ && !c->session()->property("tileBoundsHidden").toBool();
        e.selectionEdges = selectionEdgesShown(c->session());
        e.transformControls = extrasOn_;
        c->setExtras(e);
        c->setShowSlices(flags & ShowSlices && extrasOn_);
        c->setShowNotes(showNotes_ && extrasOn_);
        c->setShowCounts(showCounts_ && extrasOn_);
        c->setShowTargetPath(flags & ShowTargetPath && extrasOn_);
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

void MainWindow::divideSelectedSlice()
{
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
    if (cuts && s->divideSlice(id, cuts->xs, cuts->ys)) s->selectSlices({}); // aucun morceau ne reste choisi (PhotoCraft #28147)
}

void MainWindow::editSliceOptions()
{
    Session* s = idleSession();
    if (!s) return;
    if (const auto rect = s->selectedAutoSlice(); rect && !s->slicesLocked()) {
        // Tranche automatique : elle le reste si rien ne change
        img::Slice slice;
        slice.rect = toRect(*rect);
        const auto next = askSliceOptions(this, slice, s->docRect().size());
        if (!next || *next == slice) return;
        if (const uint32_t id = s->promoteSlice(*next)) s->selectSlices({id});
        return;
    }
    if (s->selectedSlices().size() != 1) return;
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

void MainWindow::selectSky(bool allLayers)
{
    Session* s = idleSession();
    if (!s) return;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool found = s->selectSky(allLayers);
    QApplication::restoreOverrideCursor();
    if (!found) statusBar()->showMessage(tr("Aucun ciel trouvé."), 5000);
}

// Lissage et OpenType sur un seul calque de texte, tout verrouillé par lui-même : l'alerte de l'outil Texte (PhotoCraft #32315,
// #32345)
bool MainWindow::lockedTextAlert()
{
    CanvasWidget* c = currentCanvas();
    if (!c || c->isEditingText()) return false;
    const std::vector<int> layers = textCommandLayers();
    if (c->session()->doc().selectedLayers().size() != 1 || layers.size() != 1 || !textsLocked(layers, true)) return false;
    emit c->refused(tr("Impossible d'utiliser l'outil Texte, car le calque est verrouillé."));
    syncTextOptions();
    updateActions(); // la coche revient
    return true;
}

void MainWindow::setTextAntialias(img::TextContent::AntiAlias aa)
{
    CanvasWidget* c = currentCanvas();
    tools_.text.antialias = aa;
    const std::vector<int> layers = textCommandLayers();
    if (c && c->isEditingText()) recorder::drop();
    if (!c || c->isEditingText() || c->isStroking() || layers.empty()) return applyTextOptions();
    if (lockedTextAlert()) return;
    // Tous les calques de texte choisis, même quand un autre calque est actif ; l'état porte le nom du lissage, « Système »
    // pour les deux de Windows (PhotoCraft #17959, #32316, #32318)
    const QString labels[7] = {tr("Lissage : Sans"), tr("Lissage : Net"), tr("Lissage : Précis"), tr("Lissage : Fort"), tr("Lissage : Léger"),
                               tr("Lissage : Système"), tr("Lissage : Système (niveaux de gris)")};
    c->session()->changeTexts(layers, [aa](img::TextContent t) {
        t.antialias = aa;
        return t;
    }, labels[static_cast<size_t>(aa)]);
    syncTextOptions();
    updateActions();
}

void MainWindow::previewTextFamily(const QString& family)
{
    // Une liste qui se ferme ne doit pas annuler l'aperçu d'une autre.
    if (family.isEmpty() && familyOwner_ != sender()) return;
    familyOwner_ = family.isEmpty() ? nullptr : sender();
    familyCanvas_ = currentCanvas();
    if (familyCanvas_) familyCanvas_->previewTextFamily(family);
}

void MainWindow::previewTextColor(const QColor& color)
{
    familyOwner_ = nullptr;
    familyCanvas_ = currentCanvas();
    if (familyCanvas_) familyCanvas_->previewTextColor(color);
}

// Le calque de forme actif montre la couleur en cours de choix dans la barre d'options, sans étape d'historique (PhotoCraft #9886)
void MainWindow::previewShapeColor(bool stroke, const QColor& color)
{
    if (!color.isValid()) {
        if (auto trial = std::exchange(shapeTrial_, {})) trial({});
        return;
    }
    if (!shapeTrial_) {
        Session* s = idleSession();
        const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
        if (!l || !l->shape) return;
        ToolState::ShapeSettings o = tools_.shape;
        o.stroke = color;
        o.strokePaint.reset();
        if (o.strokeWidth <= 0) o.strokeWidth = 3; // comme la couleur validée
        img::ShapeStroke outline = ToolState::shapeStroke(o).value_or(img::ShapeStroke{});
        if (l->stroke) {
            const float width = l->stroke->width > 0 ? l->stroke->width : outline.width;
            outline = *l->stroke;
            outline.width = width;
        }
        shapeTrial_ = shapeColorTrial(s, s->doc().active(), stroke, outline);
    }
    shapeTrial_(color);
}

void MainWindow::applyTextOptions(const QString& label)
{
    if (CanvasWidget* c = currentCanvas(); c && !c->isStroking()) c->applyTextOptions(label);
    syncTextOptions();
}

void MainWindow::chooseDigits(img::CharStyle::Digits digits)
{
    tools_.text.digits = digits;
    tools_.chooseText(img::CharPatch::Digits);
    applyTextOptions();
}

void MainWindow::chooseLanguageFeatures(int kind)
{
    const QString key = QStringLiteral("type/languageFeatures");
    if (kind) QSettings().setValue(key, kind);
    else QSettings().remove(key);
    if (characterPanel_) characterPanel_->refresh();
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
    // Un calque de pixels choisi avec le texte grise tout le menu ; l'Arrière-plan et la vidéo, non. Les boutons du panneau
    // Caractère, eux, agissent encore (PhotoCraft #32344)
    const auto* japaneseText = ot;
    if (canvas && !canvas->isEditingText()) {
        const img::Document& d = canvas->session()->doc();
        const auto pixels = [&](int i) {
            const img::Layer& l = d.layer(i);
            return l.hasPixels() && !l.text && !l.smart && !l.shape && !l.video && !l.background;
        };
        if (std::ranges::any_of(d.selectedLayers(), pixels)) ot = nullptr;
    }
    // Plusieurs calques choisis un par un : seul le premier dit ce que les lignes proposent, et la commande les change tous. Une
    // suite de calques garde ce que propose l'un d'eux (PhotoCraft #32342)
    auto targets = openTypeTargets();
    const img::TextContent* leading = ot;
    if (ot && !canvas->isEditingText())
        if (const int first = canvas->session()->firstClickedLayer(); first >= 0)
            if (const img::TextContent* t = canvas->session()->doc().layer(first).text.get()) {
                leading = t;
                targets = {{t, 0, t->text.size()}};
            }
    const auto features = ot ? offeredOpenType(targets) : std::nullopt;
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
    for (size_t i = 0; i < panelJapanese_.size(); ++i) {
        const auto& [id, bit, tag] = kJapaneseToggles[i];
        QAction* a = commands_[QLatin1String(id)];
        const bool offered = japaneseText && japaneseFeatureOffered(tag);
        const bool checked = japaneseText && japaneseFeature(bit).value_or(false);
        panelJapanese_[i]->setEnabled(offered);
        panelJapanese_[i]->setChecked(checked);
        a->setCheckable(true);
        a->setEnabled(ot && offered);
        a->setChecked(ot && checked);
        japanese |= offered;
    }
    for (const auto& [id, bit, tag] : kJapaneseForms) {
        QAction* a = commands_[QLatin1String(id)];
        const bool offered = ot && leading->japanese() && fontHasFeature(*leading, tag);
        a->setCheckable(true);
        a->setEnabled(offered);
        a->setChecked(ot && (leading->openType & OT::JapaneseForms) == bit);
        japanese |= offered;
    }
    QAction* proportional = commands_[QStringLiteral("type.openType.proportionalMetrics")];
    proportional->setCheckable(true);
    proportional->setChecked(true);
    proportional->setEnabled(false);
    openTypeMenu_->setEnabled(ot && (any || japanese));
}

void MainWindow::changeTextFeatures(const std::function<void(img::TextContent&)>& change, const img::CharPatch& set)
{
    if (lockedTextAlert()) return;
    change(tools_.text);
    applyTextOptions(tr("Définir le style de caractère"));
    if (const CanvasWidget* c = currentCanvas(); c && c->isEditingText()) recorder::drop(); // le texte validé dira tout
    else if (!set.empty() && !openTypeTargets().empty()) recorder::instead({img::atn::textOptionsOp({.chars = set, .paras = {}, .list = {}, .antialias = {}})});
}

// Rejouée sur un autre texte, une bascule pourrait ôter ce qu'elle a posé : l'action garde la valeur
void MainWindow::toggleTextFeature(uint32_t openType, uint32_t stylisticSets, bool on)
{
    img::CharPatch set;
    set.openType = openType, set.stylisticSets = stylisticSets;
    set.value.openType = on ? set.value.openType | openType : set.value.openType & ~openType;
    set.value.stylisticSets = on ? stylisticSets : 0;
    changeTextFeatures([&set](img::TextContent& t) {
        t.openType = (t.openType & ~set.openType) | (set.value.openType & set.openType);
        t.stylisticSets = (t.stylisticSets & ~set.stylisticSets) | set.value.stylisticSets;
    }, set);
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
    if (CanvasWidget* c = currentCanvas(); c && c->isEditingText()) {
        recorder::drop();
        c->turnText(vertical);
        optionsBar_->refresh(); // le masque de texte n'a pas de calque pour signaler le changement d'orientation (PhotoCraft #34015)
        updateActions();
    } else if (Session* s = idleSession()) {
        const std::vector<int> texts = textCommandLayers(); // tous les textes choisis (PhotoCraft #32349)
        if (textsLocked(texts)) statusBar()->showMessage(tr("Impossible de modifier le texte : le calque est verrouillé."), 5000);
        else s->changeTexts(texts, [vertical](img::TextContent t) { t.vertical = vertical; return t; },
                            vertical ? tr("Orientation verticale") : tr("Orientation horizontale")); // PhotoCraft #12048
    }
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
    optionsBar_->setPenDraftSize(c && pen ? c->penDraftSize() : std::nullopt); // la forme en cours passe avant celle du calque
    const img::Layer* l = c ? c->session()->doc().activeLayer() : nullptr;
    // L et H : la taille du calque de forme choisi
    std::optional<QSizeF> size;
    bool isLine = false;
    if (l && l->shape && l->vmask) {
        const img::LiveShape* live = img::liveShape(*l->vmask);
        if (const auto line = live ? img::lineFrameSize(*live) : std::nullopt) {
            size = QSizeF(line->first, line->second); // trait : longueur, épaisseur
            isLine = true;
        } else if (const auto cb = l->vmask->path.curveBounds()) size = QSizeF((*cb)[2] - (*cb)[0], (*cb)[3] - (*cb)[1]);
    }
    optionsBar_->setShapeSize(size, isLine, !c || c->session()->editedPath() < 0); // ni tracé enregistré, ni tracé de travail visé
    if (l && l->shape) tools_.shape.alignEdges = l->alignEdges;
    if (!l || !l->shape || !l->fill) {
        if (selection) optionsBar_->refresh();
        return;
    }
    ToolState::ShapeSettings& s = tools_.shape;
    if (l->fill->kind == img::FillContent::Kind::Solid) s.fill = codedColor(l->fill->color);
    s.noFill = l->fillOpacity == 0;
    s.fillPaint = l->fill->kind == img::FillContent::Kind::Solid ? nullptr : l->fill;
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

// Le lissage du prochain texte est celui du dernier calque de texte actif, seul choisi, horizontal et de point : il le prend
// quand ce calque devient actif ou en change. Entre-temps, un choix, un outil prédéfini ou une remise à zéro reste (PhotoCraft #28616)
void MainWindow::followTextAntialias()
{
    const Session* s = currentSession();
    const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
    decltype(textAntialiasFollowed_) now;
    if (l && l->text && s->doc().selectedLayers().size() == 1 && !l->text->box && !l->text->vertical && !l->text->shape && !s->textBecomesPixels(*l->text))
        now = {s, l->uid, l->text->antialias};
    // Un nouveau texte parti sans laisser de calque : le calque d'avant redevient actif sans avoir été choisi
    const CanvasWidget* c = currentCanvas();
    if (c && c->isTypingNewLayer()) newTextFollowed_ = {s, s->doc().layer(s->doc().active()).uid};
    else if (const auto typed = std::exchange(newTextFollowed_, {nullptr, 0}); typed.first && typed.first == s) {
        const auto& layers = s->doc().layers();
        if (std::ranges::none_of(layers, [&](const img::Layer& k) { return k.uid == typed.second; })) textAntialiasFollowed_ = now;
    }
    if (now == textAntialiasFollowed_) return;
    textAntialiasFollowed_ = now;
    if (now) tools_.textDefault.antialias = std::get<2>(*now);
}

void MainWindow::syncTextOptions()
{
    // Barre d'options des outils Texte : les réglages du calque de texte actif, sinon la couleur de premier plan
    CanvasWidget* c = currentCanvas();
    const img::Layer* l = c ? c->session()->doc().activeLayer() : nullptr;
    const TypeFields::Units units{prefs_.typeUnit, c ? c->session()->doc().resolution : 72., Preferences::pointsPerInch()};
    const bool unitsChanged = tools_.textUnits != units;
    tools_.textUnits = units;
    const img::TextContent before = tools_.textShown;
    const uint32_t mixed = tools_.textMixed.fields, mixedParagraphs = tools_.paraMixed;
    const std::vector<std::string> mixedAxes = tools_.textMixed.axes;
    tools_.textMask = false; // showTextOptions le dit pour un masque de texte
    if (c) {
        c->showTextOptions();
    } else {
        if (tools_.textIsDefault) tools_.keepTextChange();
        tools_.showTextDefaults(tools_.textDefault.size);
    }
    followTextAntialias();
    syncDynamicText();
    const auto [glyph, glyphStyle] = c ? c->selectedGlyph() : std::pair<QString, img::CharStyle>();
    if (glyphsPanel_) {
        glyphsPanel_->setEditing(c && c->isEditingText());
        glyphsPanel_->setSelection(glyph);
    }
    // À chaque frappe et à chaque mouvement du point d'insertion : rien à redessiner si rien ne change
    if (!unitsChanged && c && c->isEditingText() && before == tools_.textShown && mixed == tools_.textMixed.fields && mixedParagraphs == tools_.paraMixed && mixedAxes == tools_.textMixed.axes && maskShown_ == tools_.textMask) return;
    maskShown_ = tools_.textMask;
    if (ToolState::typeTool(tools_.tool)) optionsBar_->refresh();
    if (TypeTaskBar* bar = c ? typeTaskBar() : nullptr) bar->refresh(c->editingTextMask()); // la sélection du texte a pu changer seule
    if (characterPanel_) characterPanel_->refresh();
    if (paragraphPanel_) paragraphPanel_->refresh();
    if (propertiesPanel_) propertiesPanel_->refreshText(c && c->isEditingText());
    if (characterStylesPanel_ && c && c->isEditingText()) characterStylesPanel_->refresh();
    if (glyphsPanel_) {
        // Au point d'insertion, ou sans calque de texte, la police que montre l'outil
        const img::CharStyle& shown = !glyph.isEmpty() ? glyphStyle : l && l->text && !c->isEditingText() ? static_cast<const img::CharStyle&>(*l->text) : tools_.textShown;
        glyphsPanel_->setFontFamily(shown.family.empty() ? defaultFontFamily() : QString::fromStdString(shown.family), QString::fromStdString(shown.style));
    }
}

// Les couleurs montrées suivent la cible du document actif : cible, calque, onglet, Annuler, mode Masque
void MainWindow::syncColorPair()
{
    using Pair = ToolState::ColorPair;
    const Session* s = currentSession();
    if (!tools_.showColorPair(!s ? Pair::Pixels : s->inQuickMask() ? Pair::QuickMask : s->allInks() ? Pair::Inks : s->maskColors() ? Pair::Mask : Pair::Pixels)) return;
    textForeground_ = tools_.foreground; // personne n'a choisi de couleur : le texte garde les siennes
    tools_.adjustmentBrush.seen = {};    // Ajouter ou Soustraire suit la couleur du masque (PhotoCraft #31172)
    colorsChanged();
}

void MainWindow::colorsChanged()
{
    if (const Session* s = currentSession()) adjustmentBrushColor(tools_, s->doc().activeLayer());
    // Pendant la saisie, la nouvelle couleur de premier plan va aux caractères sélectionnés (PhotoCraft)
    if (CanvasWidget* c = currentCanvas(); c && c->canFormatText() && c->textSelection().first != c->textSelection().second && tools_.foreground != textForeground_) {
        tools_.setTextColor(tools_.foreground);
        c->applyTextOptions();
    }
    if (tools_.foreground != textForeground_) tools_.presetTextColor.reset();
    textForeground_ = tools_.foreground;
    syncTextOptions();
    toolBox_->colorWell()->update();
    colorPanel_->refresh();
    optionsBar_->refresh(); // aperçu du dégradé
    if (gradientsPanel_) gradientsPanel_->setColors(tools_.foreground, tools_.background);
}

// La couleur de premier plan vient d'être choisie dans le panneau Couleur, le Nuancier ou le Sélecteur : elle va aussi aux calques
// sélectionnés, aux textes avec un outil Texte, au fond des formes avec un outil de forme ou de tracé ; une nuance, aux deux quel que
// soit l'outil (PhotoCraft #364, #5568, #9238)
void MainWindow::recolorSelected(bool anyTool, int gesture)
{
    Session* s = idleSession();
    CanvasWidget* c = currentCanvas();
    if (!s || !c || c->session() != s || c->isEditingText() || s->grayTarget() || s->allInks()) return;
    const Tool t = tools_.tool;
    const bool texts = anyTool || t == Tool::Type || t == Tool::VerticalType;
    const bool shapes = anyTool || ToolState::shapeTool(t) || ToolState::pathTool(t);
    std::vector<int> textLayers, shapeLayers;
    for (const int i : s->doc().hasActive() ? s->doc().selectedLayers() : std::vector<int>()) {
        if (texts && s->doc().layer(i).text) textLayers.push_back(i);
        if (shapes && s->doc().layer(i).shape) shapeLayers.push_back(i);
    }
    if (textLayers.empty() && shapeLayers.empty()) return;
    const auto last = [s] { return s->history().stateId(s->history().index()); };
    const bool join = gesture && recolored_.gesture == gesture && recolored_.session == s && recolored_.state == last() && !s->history().canRedo();
    switch (s->recolorLayers(textLayers, shapeLayers, toToolColor(tools_.foreground), join)) {
    case Session::Recolor::Done:
        recolored_ = {s, last(), gesture};
        syncTextOptions();
        break;
    case Session::Recolor::Locked: statusBar()->showMessage(tr("Impossible de modifier le texte : le calque est verrouillé."), 5000); break;
    case Session::Recolor::None: break;
    }
}

// « Dernière symétrie utilisée » : celle que « Désactiver la symétrie » a retirée, où elle était (PhotoCraft #17379)
void MainWindow::restoreLastSymmetry()
{
    if (Session* s = idleSession(); s && s->restoreSymmetry()) recorder::add({.kind = recorder::Kind::Symmetry, .v = {recorder::Op::SymmetryLast}});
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

// Nombre de segments d'une symétrie radiale ou mandala : toujours celui du départ, et un nombre hors de la plage prend le plus
// proche avec son alerte, la boîte restant ouverte (PhotoCraft #17375)
static std::optional<int> askSegments(QWidget* parent, const QString& title, int start, int low, int high)
{
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("symmetrySegments"));
    dlg.setWindowTitle(title);
    auto* form = new QFormLayout(&dlg);
    QSpinBox* count = newBrushNumber();
    count->setObjectName(QStringLiteral("segments"));
    count->setRange(low, high);
    count->setValue(start);
    form->addRow(QCoreApplication::translate("MainWindow", "Nombre de segments :"), count);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    for (QAbstractButton* button : buttons->buttons()) button->setFocusPolicy(Qt::TabFocus); // le champ se valide ici, pas en perdant le clavier
    form->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, [&dlg, count] {
        if (!count->hasAcceptableInput()) return count->clearFocus();
        count->interpretText();
        dlg.accept();
    });
    count->setFocus();
    count->selectAll();
    return dlg.exec() == QDialog::Accepted ? std::optional(count->value()) : std::nullopt;
}

void MainWindow::chooseSymmetry(int mode, int axes, bool place)
{
    CanvasWidget* c = currentCanvas();
    Session* s = idleSession();
    if (!c || !s) return;
    if (c->isTransforming()) c->cancelTransform();
    if (mode < 0) {
        if (s->disableSymmetry()) recorder::add({.kind = recorder::Kind::Symmetry, .v = {recorder::Op::SymmetryOff}});
        return;
    }
    if (mode >= recorder::Op::SymmetryCurves) {
        if (s->newSymmetryCurve(static_cast<img::SymmetryCurve>(mode - recorder::Op::SymmetryCurves))) {
            recorder::add({.kind = recorder::Kind::Symmetry, .v = {recorder::Op::SymmetryPreset, double(mode), 1}});
            if (place) c->beginSymmetryTransform();
        }
        optionsBar_->refresh();
        return;
    }
    const auto m = static_cast<img::SymmetryMode>(mode);
    img::Symmetry chosen = img::Symmetry::forDocument(m, s->doc().width(), s->doc().height());
    if (const auto range = img::Symmetry::axesRange(m); range[1] > range[0]) {
        if (axes < 0) {
            const auto count = askSegments(this, m == img::SymmetryMode::Radial ? tr("Symétrie radiale") : tr("Symétrie mandala"), chosen.axes, range[0], range[1]);
            if (!count) {
                optionsBar_->refresh();
                return;
            }
            axes = *count;
        }
        chosen.axes = std::clamp(axes, range[0], range[1]);
    }
    if (s->newSymmetryPath(chosen)) {
        recorder::add({.kind = recorder::Kind::Symmetry, .v = {recorder::Op::SymmetryPreset, double(chosen.mode), double(chosen.axes)}});
        if (place) c->beginSymmetryTransform();
    }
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

void MainWindow::presetManager(int kind)
{
    PresetManagerDialog dialog(this);
    dialog.setKind(static_cast<PresetManagerDialog::Kind>(kind));
    dialog.exec();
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
    // RVB : dans un autre espace que le sRVB, incorporé ou de travail, le gris est celui d'Image › Mode › Niveaux de gris (PhotoCraft #21125)
    img::ColorTransformPtr toGray;
    if (!plane && single < 0 && from == img::ColorMode::Rgb)
        if (const auto own = img::compositeProfile(doc.color); own && !img::sameColors(own, img::IccProfile::builtin("srgb")))
            toGray = img::ColorTransform::make(own, img::workingProfile(img::ColorMode::Grayscale));
    const auto grayOf = [&toGray](const std::array<float, 3>& rgb) {
        if (!toGray) return img::workingGray(rgb);
        std::array<float, 4> gray{};
        toGray->exact(rgb.data(), gray.data());
        return std::clamp(gray[0], 0.0f, 1.0f);
    };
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
                       : native && c.red() == c.green() && c.green() == c.blue() ? rgb[0] : grayOf(rgb);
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
        auto* edit = new QLineEdit;
        edit->setMaxLength(240); // unités UTF-16, la limite de PhotoCraft (#18231)
        edit->setText(name);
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
    if (name0.isEmpty() && name == BrushLibrary::instance().nextName()) BrushLibrary::instance().countSampled();
    preset.name = preset.brush.tipName = name.toStdString();
    takeNewBrush(std::move(preset));
}

// Le noir de l'image, dans son opacité, devient la pointe : elle porte le nom du fichier (PhotoCraft #3279)
QString MainWindow::importBrushImage(const QString& path)
{
    img::Document doc(1, 1);
    QString failure;
    if (!readDocument(path, doc, {}, &failure)) return failure.isEmpty() ? tr("Impossible de lire l'image « %1 ».").arg(QFileInfo(path).fileName()) : failure;
    const int w = doc.width(), h = doc.height();
    if (static_cast<int64_t>(w) * h > int64_t{1} << 28) return tr("L'image est trop grande pour en faire une forme (%1 × %2 pixels).").arg(w).arg(h);
    QImage image(w, h, QImage::Format_RGBA8888_Premultiplied);
    if (image.isNull()) return tr("L'image est trop grande pour en faire une forme (%1 × %2 pixels).").arg(w).arg(h);
    doc.composite(doc.bounds(), image.bits(), image.bytesPerLine());
    std::vector<float> amount(static_cast<size_t>(w) * static_cast<size_t>(h));
    for (int y = 0; y < h; ++y) {
        const uchar* p = image.constScanLine(y);
        float* to = amount.data() + static_cast<size_t>(y) * static_cast<size_t>(w);
        // (1 − luminosité) × opacité, les couleurs étant déjà multipliées par l'opacité
        for (int x = 0; x < w; ++x, p += 4) to[x] = std::clamp((p[3] - (0.3f * p[0] + 0.59f * p[1] + 0.11f * p[2])) / 255.0f, 0.0f, 1.0f);
    }
    for (float& v : amount) v = v < 0.5f / 255 ? 0 : v; // l'arrondi d'un blanc n'est pas de la peinture
    img::BrushPreset preset;
    preset.brush.tip = img::makeBrushTip(amount, w, h);
    if (!preset.brush.tip) return tr("L'image ne contient aucune peinture : elle est toute blanche ou transparente.");
    const int side = std::max(preset.brush.tip->width, preset.brush.tip->height);
    if (side > img::kMaxDefinedTip) return tr("Impossible de définir la forme : elle est trop grande (%1 pixels au plus).").arg(img::kMaxDefinedTip);
    preset.brush.size = static_cast<float>(side);
    preset.brush.spacing = 0.25f;
    preset.brush.pressureSize = false;
    const QString base = QFileInfo(path).completeBaseName().trimmed();
    preset.brush.tipName = base.toStdString();
    preset.name = BrushLibrary::instance().nextName(base.isEmpty() ? tr("Forme importée") : base).toStdString();
    takeNewBrush(std::move(preset));
    return {};
}

void MainWindow::takeNewBrush(img::BrushPreset preset)
{
    // La nouvelle forme devient celle de l'outil s'il prend une pointe échantillonnée, sinon du Pinceau, avec sa taille ;
    // la Gomme en mode Pavé passe en mode Pinceau. Un outil prédéfini choisi garde son outil (règles de PhotoCraft, #18237)
    if (!tools_.takesSampledTip() && (tools_.toolPreset.isEmpty() || !tools_.hasBrush()))
        if (const auto tool = toolForBrush(false)) setTool(*tool);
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
    // Un calque de texte actif garde sa mise en forme : l'outil prédéfini est pour le prochain texte (PhotoCraft #31404)
    CanvasWidget* canvas = currentCanvas();
    const bool newText = canvas && !canvas->isEditingText() && canvas->textTarget() && (p.tool == Tool::Type || p.tool == Tool::VerticalType);
    if (newText) tools_.showTextDefaults(tools_.textDefault.size);
    // Un outil prédéfini livré ne nomme que ce qui diffère : le reste de l'outil reprend ses réglages de départ (PhotoCraft #31884)
    if (ToolPresetLibrary::isBundled(p)) resetTool(tools_, p.tool);
    const auto cropRatio = [&] { return canvas ? tools_.crop.ratioOf(canvas->session()->docRect().size(), canvas->session()->doc().resolution) : 0.0; };
    const double ratioBefore = cropRatio();
    const QString missing = applyToolOptions(tools_, p.tool, p.options);
    const bool subtract = tools_.adjustmentBrush.subtract; // changer d'outil le relit des couleurs
    if (newText) canvas->holdTextPreset();
    tools_.toolPreset = p.name;
    tools_.toolPresetId = p.id;
    if (p.color) {
        tools_.foreground = *p.color;
        tools_.adjustmentBrush.seen = {}; // Ajouter ou Soustraire se relit de cette couleur, même inchangée
        colorsChanged();
    }
    setTool(p.tool);
    // Le cadre affiché prend la proportion choisie, comme depuis la barre d'options (PhotoCraft #7143)
    if (canvas && p.tool == Tool::Crop && cropRatio() != ratioBefore) canvas->refitCrop();
    // La couleur gardée par l'outil prédéfini passe avant le mode enregistré (PhotoCraft 39cd306cdb)
    if (const Session* s = currentSession(); s && !p.color && p.options.contains(QStringLiteral("subtract")) &&
                                                 adjustmentBrushMode(tools_, subtract, s->doc().activeLayer(), s->doc().color.format)) colorsChanged();
    if (ToolState::typeTool(p.tool)) syncTextOptions();
    optionsBar_->refresh();
    brushChanged();
    if (!missing.isEmpty()) statusBar()->showMessage(missing, 8000);
}

// Le dernier outil de peinture employé (PhotoCraft #28240), sinon le Pinceau ; aucun si la barre d'outils ne montre ni l'un
// ni l'autre : l'outil reste, la forme est choisie quand même (PhotoCraft #17653, #18237)
std::optional<Tool> MainWindow::toolForBrush(bool last) const
{
    const auto& groups = toolBox_->toolbarLayout().groups;
    const auto shown = [&](Tool tool) { return std::ranges::any_of(groups, [tool](const std::vector<Tool>& g) { return std::ranges::find(g, tool) != g.end(); }); };
    if (last && shown(lastPaintTool_)) return lastPaintTool_;
    return shown(Tool::Brush) ? std::optional(Tool::Brush) : std::nullopt;
}

void MainWindow::createToolPreset()
{
    if (ToolPresetLibrary::instance().presets().size() >= ToolPresetLibrary::MaxPresets) {
        QMessageBox::warning(this, tr("Nouvel outil prédéfini"), ToolPresetLibrary::tr("La bibliothèque est limitée à 1 000 outils prédéfinis."));
        return;
    }
    const Tool tool = tools_.tool;
    // Le Pinceau : une forme prédéfinie conviendrait peut-être mieux (PhotoCraft #17816, #19842)
    const QString skipKey = QStringLiteral("toolPresets/skipBrushQuestion");
    if (tool == Tool::Brush && toolPresetName_.isNull() && !QSettings().value(skipKey).toBool()) {
        QMessageBox box(QMessageBox::Question, tr("Nouvel outil prédéfini"), tr("Créer plutôt une forme prédéfinie ?"),
                        QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, this);
        box.setInformativeText(tr("Une forme prédéfinie garde la pointe et ses paramètres ; elle est rangée dans le panneau Formes.") + QStringLiteral("\n\n") +
                               tr("Un outil prédéfini garde l'outil et ses options."));
        auto* skip = new QCheckBox(tr("Ne plus afficher"));
        box.setCheckBox(skip);
        box.setDefaultButton(QMessageBox::Yes);
        const int answer = box.exec();
        if (answer == QMessageBox::Yes) {
            if (NewBrushDialog::ask(tools_, this)) {
                optionsBar_->refresh();
                brushChanged();
            }
            return;
        }
        if (answer != QMessageBox::No) return;
        if (skip->isChecked()) QSettings().setValue(skipKey, true);
    }
    ToolPreset preset{ToolPresetLibrary::instance().nextName(tools_, tool), tool, captureToolOptions(tools_, tool), std::nullopt};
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

// Edition › Utiliser comme motif : la zone de la sélection rectangulaire (sinon toute l'image), fusionnée ; la
// boîte « Nom du motif » propose le nom du document, comme Photoshop
void MainWindow::definePattern(const std::string& after, int group)
{
    Session* s = currentSession();
    if (!s) return;
    if (s->patternTooLarge()) { // quelle que soit la forme de la sélection (PhotoCraft #26221)
        QMessageBox::warning(this, QStringLiteral("Imagine"), tr("Impossible d'utiliser comme motif : un motif est limité à 8 000 × 8 000 pixels."));
        return;
    }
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
    tools_.pattern.id = PatternLibrary::instance().add(std::move(*pattern), after, group); // pour le retrouver au prochain démarrage
    optionsBar_->refresh();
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
        names << theme::shownKeys(seq);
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
    const Tool chosen = heldTool_ ? heldTool_->previous : tools_.penTool.value_or(tools_.tool);
    const ToolPreset* preset = ToolPresetLibrary::instance().find(tools_.toolPresetId);
    if (!preset || preset->tool == chosen) return;
    tools_.toolPreset.clear();
    if (toolPresetsPanel_) toolPresetsPanel_->mark();
}

bool MainWindow::pencilModeRefused(Tool leaving) const
{
    const Session* s = leaving == Tool::Pencil ? currentSession() : nullptr;
    if (!s) return false;
    const img::ColorMode mode = s->doc().color.format.mode;
    return mode == img::ColorMode::Indexed || mode == img::ColorMode::Bitmap || s->inQuickMask() || s->alphaTarget() >= 0;
}

bool MainWindow::pencilClosesWith(const CanvasWidget* canvas) const
{
    const img::BlendMode m = tools_.pencil.mode;
    return canvas && canvas == currentCanvas() && !heldTool_ && tools_.penTool.value_or(tools_.tool) == Tool::Pencil && canvas->session()->doc().color.format.mode == img::ColorMode::Indexed &&
           (m == img::BlendMode::Behind || m == img::BlendMode::Clear);
}

void MainWindow::setPencilNormal()
{
    if (img::BlendMode& m = tools_.pencil.mode; m == img::BlendMode::Behind || m == img::BlendMode::Clear) m = img::BlendMode::Normal;
}

void MainWindow::activateToolKey(char key, bool shift)
{
    auto* canvas = currentCanvas();
    // Laisser le trait en cours à l’outil qui l’a commencé.
    if (canvas && canvas->pointerBusy()) return;
    if (removeHolds()) return; // un autre outil abandonnerait les traits
    // La boîte d'une pièce déposée garde les lettres d'origine : changer d'outil abandonnerait le déplacement. Une lettre donnée
    // par l'utilisateur agit (PhotoCraft #33347)
    if (canvas && canvas->contentMoveBoxUp() && (shift || defaultToolLetter(key))) return;
    // Le cadre fini du Recadrage de perspective aussi (PhotoCraft #11807)
    if (canvas && tools_.tool == Tool::PerspectiveCrop && canvas->perspectiveQuad() && (shift || defaultToolLetter(key))) return;
    const Tool before = tools_.tool, chosen = heldTool_ ? heldTool_->previous : tools_.penTool.value_or(before);
    const bool pencilNormal = (heldTool_ && heldTool_->pencilNormal) || pencilModeRefused(chosen);
    const uint64_t shapeAway = canvas ? canvas->awayShape() : 0;
    auto held = std::move(heldTool_);
    heldTool_.reset();
    QElapsedTimer press;
    press.start();
    // Une fois su si la touche est tenue ou l'outil choisi pour de bon
    const auto settled = qScopeGuard([&] {
        if (pencilNormal && !heldTool_ && tools_.tool != Tool::Pencil) setPencilNormal();
        if (!heldTool_ && tools_.tool != before) ++tools_.lineBreaks;
        dropOtherToolPreset();
    });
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
        heldTool_ = ToolHold{before, tools_.tool, canvas, {key}, press, false, shapeAway, pencilNormal};
    }
}

// Le bout gomme du stylet choisit la Gomme le temps qu'il sert ; la pointe rend l'outil d'avant (PhotoCraft)
void MainWindow::penEndChanged(bool eraser)
{
    const QScopedValueRollback<bool> flipping(penFlipping_, true);
    if (eraser) {
        if (tools_.tool == Tool::Eraser) return;
        tools_.penTool = tools_.tool;
        setTool(Tool::Eraser);
        if (tools_.tool != Tool::Eraser) tools_.penTool.reset();
        return;
    }
    const auto before = std::exchange(tools_.penTool, std::nullopt);
    if (!before) return;
    if (tools_.tool == Tool::Eraser) setTool(*before);
    // Une lettre tenue depuis rendra cet outil, pas la Gomme (#27037)
    else if (heldTool_ && heldTool_->previous == Tool::Eraser) heldTool_->previous = *before;
}

void MainWindow::finishToolHold()
{
    if (!heldTool_ || !heldTool_->keys.isEmpty()) return;
    CanvasWidget* c = heldTool_->canvas;
    if (!c || c != currentCanvas() || !prefs_.springTools || tools_.tool != heldTool_->active ||
        c->isEditingText() || c->isTransforming() || c->cropPending() || c->perspectiveQuad()) {
        // La saisie ou le cadre en cours appartient désormais à l'outil choisi.
        if (heldTool_->pencilNormal && tools_.tool != Tool::Pencil) setPencilNormal();
        heldTool_.reset();
        dropOtherToolPreset();
        return;
    }
    if (c->pointerBusy()) return; // attendre aussi la fin du geste au stylet ou à la souris
    const auto previous = heldTool_->previous;
    const uint64_t shapeAway = heldTool_->shapeAway;
    heldTool_.reset();
    toolReturns_ = true;
    setTool(previous);
    toolReturns_ = false;
    if (shapeAway) c->putShapeAway(shapeAway);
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
    // Un bouton ou une liste fermée de la barre d'options n'a que faire d'Échap : il va à la transformation (PhotoCraft #29240)
    if (CanvasWidget* c = currentCanvas(); c && e->key() == Qt::Key_Escape && c->isTransforming() && QApplication::focusWidget() && optionsBar_->isAncestorOf(QApplication::focusWidget())) {
        QCoreApplication::sendEvent(c, e);
        return;
    }
    // Sans document, Coller est grisée : sa touche arrive ici
    if (!currentCanvas() && !e->isAutoRepeat() && commands_[QStringLiteral("edit.paste")]->shortcuts().contains(QKeySequence(e->keyCombination())) &&
        pasteAsDocument())
        return;
    if (!e->isAutoRepeat() && saysGreyed(e->keyCombination())) return;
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
                    if (heldTool_->pencilNormal && tools_.tool != Tool::Pencil) setPencilNormal();
                    heldTool_.reset();
                    ++tools_.lineBreaks; // la touche frappée a changé d'outil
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

// Le calque que Supprimer l'arrière-plan vient de masquer, seul choisi : tant que c'est l'état d'historique présent, ou depuis que
// sa barre s'est ouverte (PhotoCraft #19674, cutout_layer)
int MainWindow::cutoutLayer(const Session& s) const
{
    const img::Document& d = s.doc();
    const img::Layer* l = d.activeLayer();
    if (!l || d.selectedLayers().size() != 1 || !l->hasPixels() || l->text || l->smart || l->shape || l->artboard || l->background || img::isVideo(*l) || !l->mask) return -1;
    const bool ours = cutout_ == std::pair(&s, l->uid);
    return ours || s.history().label(s.history().index()) == Session::tr("Supprimer l'arrière-plan").toStdString() ? d.active() : -1;
}

ContextTaskBar* MainWindow::buildTaskBar(const QString& kind, CanvasWidget* c)
{
    const auto cmd = [this](const char* id) { return commands_.value(QLatin1String(id)); };
    // Barres d'un masque et d'un calque détouré : l'outil Pinceau, noir sur blanc pour retirer, blanc sur noir pour ajouter ; pas
    // d'état d'historique
    const auto paintMask = [this](bool subtract) {
        setTool(Tool::Brush);
        tools_.foreground = subtract ? Qt::black : Qt::white;
        tools_.background = subtract ? Qt::white : Qt::black;
        colorsChanged();
    };
    // Densité et Contour progressif, comme le panneau Propriétés
    const auto addMaskSliders = [this](QMenu* popup, const QString& name) {
        const Session* s = currentCanvas() ? currentCanvas()->session() : nullptr;
        const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
        if (!l || !l->mask) return false;
        auto* box = new QWidget;
        auto* v = new QVBoxLayout(box);
        v->setContentsMargins(10, 8, 10, 4);
        PropertiesPanel::maskSliders(box, v, name, s->chosenMask()->density, s->chosenMask()->feather, true,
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
        return true;
    };
    ContextTaskBar* bar = nullptr;
    if (kind == QLatin1String("type")) {
        auto* t = new TypeTaskBar(&tools_, dynamicText_, c);
        connect(t, &TypeTaskBar::familyHovered, this, &MainWindow::previewTextFamily);
        connect(t, &TypeTaskBar::textColorTried, this, &MainWindow::previewTextColor);
        connect(t, &TypeTaskBar::propertiesRequested, this, &MainWindow::showProperties);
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
        for (const auto& [id, icon, tip] : {std::tuple{"edit.transform.rotate90Ccw", "rotate-ccw", tr("Rotation de 90° antihoraire")},
                                            std::tuple{"edit.transform.rotate90Cw", "rotate-cw", tr("Rotation de 90° horaire")},
                                            std::tuple{"edit.transform.flipHorizontal", "flip-horizontal-2", tr("Symétrie axe horizontal")},
                                            std::tuple{"edit.transform.flipVertical", "flip-vertical-2", tr("Symétrie axe vertical")}}) {
            QToolButton* turn = b->addCommand(cmd(id), icon, tip); // grisées avec leurs commandes dans l'échelle basée sur le contenu (PhotoCraft #30936)
            // Cliquées à la suite, elles ne font qu'un pas de la boîte ; celles du menu, un chacune (PhotoCraft #19622)
            QAction* act = cmd(id);
            disconnect(turn, &QToolButton::clicked, act, nullptr);
            connect(turn, &QToolButton::clicked, act, [this, act, b] {
                const QPointer<CanvasWidget> v = currentCanvas();
                if (v) v->stepFromBar(b);
                act->trigger();
                if (v) v->stepFromBar(nullptr);
            });
        }
        QToolButton* cancel = b->addText(tr("Annuler"), QStringLiteral("transformTaskBarCancel"));
        QToolButton* done = b->addText(tr("Terminé"), QStringLiteral("transformTaskBarDone"));
        connect(cancel, &QToolButton::clicked, this, [this] {
            if (CanvasWidget* v = currentCanvas()) v->cancelTransform();
        });
        connect(done, &QToolButton::clicked, this, [this] {
            if (CanvasWidget* v = currentCanvas()) v->applyTransform();
        });
        bar = b;
    } else if (kind == QLatin1String("compare")) {
        // Comparer avec l'original : sa liste suit celle de la barre d'options (PhotoCraft #28255)
        auto* b = new CommandTaskBar(QStringLiteral("compareTaskBar"), c);
        b->addWidget(new QLabel(tr("Comparer")));
        auto* view = new QComboBox;
        view->setObjectName(QStringLiteral("compareTaskBarView"));
        view->setAccessibleName(tr("Comparer"));
        connect(view, &QComboBox::activated, this, &MainWindow::chooseCompareView);
        b->addWidget(view);
        auto* props = new QAction(tr("Plus de propriétés"), b);
        connect(props, &QAction::triggered, this, [this] { showProperties(); });
        b->more({}, {props});
        connect(b->addText(tr("Terminé"), QStringLiteral("compareTaskBarDone")), &QToolButton::clicked, this, [this] { endCompare(); }, Qt::QueuedConnection);
        bar = b;
    } else if (kind == QLatin1String("patch")) {
        // Déplacement basé sur le contenu, Transformer en cas de dépôt : la même barre, dont les boutons tournent et reflètent
        // la boîte de la pièce, pas le calque (PhotoCraft #33101)
        auto* b = new CommandTaskBar(QStringLiteral("patchTaskBar"), c);
        for (const auto& [name, icon, tip, turn] :
             {std::tuple{"patchTaskBarCcw", "rotate-ccw", tr("Rotation de 90° antihoraire"), img::Turn::Rotate90Ccw},
              std::tuple{"patchTaskBarCw", "rotate-cw", tr("Rotation de 90° horaire"), img::Turn::Rotate90Cw},
              std::tuple{"patchTaskBarFlipH", "flip-horizontal-2", tr("Symétrie axe horizontal"), img::Turn::FlipHorizontal},
              std::tuple{"patchTaskBarFlipV", "flip-vertical-2", tr("Symétrie axe vertical"), img::Turn::FlipVertical}}) {
            QToolButton* button = b->addText({}, QLatin1String(name), icon);
            button->setToolTip(tip);
            button->setAccessibleName(tip);
            connect(button, &QToolButton::clicked, this, [this, turn = turn] {
                if (CanvasWidget* v = currentCanvas()) v->turnContentMoveBox(turn);
                updateTaskBar();
            });
        }
        connect(b->addText(tr("Annuler"), QStringLiteral("patchTaskBarCancel")), &QToolButton::clicked, this, [this] {
            if (CanvasWidget* v = currentCanvas()) v->cancelContentMoveBox();
        });
        connect(b->addText(tr("Terminé"), QStringLiteral("patchTaskBarDone")), &QToolButton::clicked, this, [this] {
            if (CanvasWidget* v = currentCanvas()) v->commitContentMoveBox();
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
        QToolButton* masks = b->addCommand(cmd("layer.layerMask.revealSelection"), "circle-dot", tr("Créer un masque à partir de la sélection"));
        masks->setObjectName(QStringLiteral("selectionTaskBarMask"));
        // Un seul calque, sans « Tout verrouiller » : le menu Calque garde sa propre règle (PhotoCraft #29093)
        const auto one = [this, masks] {
            const Session* v = currentSession();
            const img::Layer* l = v ? v->doc().activeLayer() : nullptr;
            masks->setEnabled(commands_[QStringLiteral("layer.layerMask.revealSelection")]->isEnabled() && v && v->doc().selectedLayers().size() < 2 &&
                              !(l && l->allLocks() & img::LockAll));
        };
        connect(cmd("layer.layerMask.revealSelection"), &QAction::changed, masks, one);
        connect(c->session(), &Session::layersChanged, masks, one, Qt::QueuedConnection);
        one();
        // Remplir : trois lignes ouvrent la boîte sur leur contenu, les autres remplissent aussitôt (PhotoCraft #29038)
        QList<QAction*> fills;
        for (const auto& [what, label] : {std::pair{fillwith::ContentAware, tr("Remplissage d'après le contenu…")}, std::pair{fillwith::Custom, tr("Couleur de remplissage…")},
                                          std::pair{fillwith::Pattern, tr("Motif de remplissage…")}, std::pair{fillwith::Foreground, tr("Couleur de premier plan")},
                                          std::pair{fillwith::Background, tr("Couleur d'arrière-plan")}, std::pair{fillwith::Black, tr("Noir")},
                                          std::pair{fillwith::White, tr("Blanc")}, std::pair{fillwith::Gray, tr("50 % gris")}}) {
            auto* a = new QAction(label, b);
            const auto start = fills.size() < 3 ? FillStart::Open : FillStart::AtOnce;
            connect(a, &QAction::triggered, this, [this, what, start] { QTimer::singleShot(0, this, [this, what, start] { fillDialog(what, start); }); });
            fills << a;
        }
        // Grisés comme dans la boîte (PhotoCraft #17476) : contenu pris en compte en Couleurs indexées et en Bitmap, 50 % gris en Bitmap
        const auto formats = [session = c->session(), about = fills.front(), gray = fills.back()] {
            const img::ColorMode mode = session->doc().color.format.mode;
            about->setEnabled(mode != img::ColorMode::Indexed && mode != img::ColorMode::Bitmap);
            gray->setEnabled(mode != img::ColorMode::Bitmap);
        };
        connect(c->session(), &Session::layersChanged, fills.front(), formats, Qt::QueuedConnection);
        formats();
        QToolButton* fill = b->addMenu("paint-bucket", tr("Remplir la sélection"), fills);
        if (QAction* a = cmd("edit.fill")) {
            fill->setEnabled(a->isEnabled());
            connect(a, &QAction::changed, fill, [fill, a] { fill->setEnabled(a->isEnabled()); });
        }
        // Nouveau calque de réglage : le panneau Réglages devant (PhotoCraft #29039)
        QToolButton* adjust = b->addText({}, QStringLiteral("selectionTaskBarAdjustments"), "contrast");
        adjust->setToolTip(tr("Nouveau calque de réglage"));
        adjust->setAccessibleName(tr("Nouveau calque de réglage"));
        connect(adjust, &QToolButton::clicked, this, [this] { showPanel(QStringLiteral("adjustments")); });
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
        straighten->setEnabled(option->isEnabled());
        cropStraighten_ = straighten;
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
        const auto paint = [setStroke](const QColor& picked) {
            setStroke([&](std::optional<img::ShapeStroke>& x) {
                if (!x) x = img::ShapeStroke{};
                x->color = {static_cast<float>(picked.redF()), static_cast<float>(picked.greenF()), static_cast<float>(picked.blueF())};
            });
        };
        strokeMenu->addAction(tr("Couleur…"), this, [this, paint, st] {
            const QColor start = st ? QColor::fromRgbF(st->color[0], st->color[1], st->color[2]) : QColor(Qt::black);
            const QColor picked = ColorPickerDialog::getColor(start, this, tr("Sélecteur de couleurs (Couleur du contour)"));
            if (picked.isValid()) paint(picked);
        });
        addSwatches(strokeMenu, paint);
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
        // Calque de forme (PhotoCraft #16755, #29033) : Fond et Contour, épaisseur et type du contour, Rayon des angles d'une
        // forme qui en a (tous, puis chaque angle d'un rectangle), Dupliquer le calque, Plus de propriétés, puis ⋯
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
        // Fond : couleur, dégradé ou aucun
        const bool solid = l.fill && l.fill->kind == img::FillContent::Kind::Solid;
        auto* fill = chip("shapeTaskBarFill", tr("Définir le type de fond de la forme"), solid ? std::optional(rgb(l.fill->color)) : std::nullopt);
        setupShapeFillMenu(fill, this, s, index, &tools_, QStringLiteral("shapeTaskBarFill"));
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
        const img::LiveShape* shaped = img::liveShape(*l.vmask);
        const img::LiveShape live = shaped ? *shaped : img::LiveShape{.kind = img::LiveShape::Kind::Line};
        const bool eachCorner = live.kind == img::LiveShape::Kind::Rect;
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
        const auto editRadii = [shapeLayer, index](const std::function<void(img::LiveShape&)>& edit) {
            Session* ss = shapeLayer();
            if (!ss || !ss->doc().layer(index).vmask) return;
            const img::LiveShape* cur = img::liveShape(*ss->doc().layer(index).vmask);
            if (!cur) return;
            img::LiveShape n = *cur;
            edit(n);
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
                editRadii([r, corner](img::LiveShape& n) {
                    if (corner >= 0) n.radii[static_cast<size_t>(corner)] = r;
                    else if (n.kind == img::LiveShape::Kind::Rect) n.radii = {r, r, r, r};
                    else n.cornerRadius = r;
                });
            });
            grid->addRow(label, f);
            return f;
        };
        // Rayons différents : le champ commun reste vide
        QDoubleSpinBox* all = radius("shapeTaskBarRadius", tr("Rayon des angles"), eachCorner ? live.radii[0] : live.cornerRadius, -1);
        if (eachCorner && !equal) {
            if (auto* edit = all->findChild<QLineEdit*>()) edit->clear();
        }
        if (eachCorner) {
            radius("shapeTaskBarRadiusTopLeft", tr("Haut gauche"), live.radii[0], 0);
            radius("shapeTaskBarRadiusTopRight", tr("Haut droit"), live.radii[1], 1);
            radius("shapeTaskBarRadiusBottomLeft", tr("Bas gauche"), live.radii[3], 3);
            radius("shapeTaskBarRadiusBottomRight", tr("Bas droit"), live.radii[2], 2);
        }
        auto* holder = new QWidgetAction(cornersMenu);
        holder->setDefaultWidget(form);
        cornersMenu->addAction(holder);
        corners->setMenu(cornersMenu);
        b->addWidget(corners);
        if (live.kind == img::LiveShape::Kind::Ellipse || live.kind == img::LiveShape::Kind::Line) corners->hide();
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
        const img::Layer* l = c->session()->doc().activeLayer();
        optionsBar_->addAdjustmentBrushControls(b, l && l->adjustment && l->mask);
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
        connect(b->addText(tr("Soustraire du masque"), QStringLiteral("maskTaskBarSubtract"), "minus"), &QToolButton::clicked, this, [paintMask] { paintMask(true); });
        connect(b->addText(tr("Ajouter au masque"), QStringLiteral("maskTaskBarAdd"), "plus"), &QToolButton::clicked, this, [paintMask] { paintMask(false); });
        // Propriétés du masque : Densité et Contour progressif (comme le panneau Propriétés), puis Sélectionner et masquer
        QToolButton* props = b->addMenu("sliders-horizontal", tr("Propriétés du masque"), {});
        props->setObjectName(QStringLiteral("maskTaskBarProperties"));
        QMenu* popup = props->menu();
        connect(popup, &QMenu::aboutToShow, this, [this, popup, addMaskSliders] {
            popup->clear();
            if (addMaskSliders(popup, QStringLiteral("maskTaskBar"))) popup->addAction(commands_[QStringLiteral("select.selectAndMask")]);
        });
        QToolButton* toggle = b->addCommand(cmd("layer.layerMask.enabled"), "layer-mask-slash", tr("Désactiver le masque"));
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
    } else if (kind == QLatin1String("cutout")) {
        // Calque que Supprimer l'arrière-plan vient de masquer (PhotoCraft #19674) : Remplir l'arrière-plan d'une couleur,
        // Soustraire, Ajouter, Réglages, puis ⋯ ; à la place de la barre du masque
        auto* b = new CommandTaskBar(QStringLiteral("cutoutTaskBar"), c);
        const auto button = [b](const char* icon, const QString& tip, const char* name) {
            QToolButton* t = ContextTaskBar::iconButton(icon, tip);
            t->setObjectName(QLatin1String(name));
            b->addWidget(t);
            return t;
        };
        // Le Sélecteur de couleurs part du premier plan ; OK pose un calque de couleur unie sous le calque, en une étape
        connect(button("paint-bucket", tr("Remplir l'arrière-plan d'une couleur"), "cutoutTaskBarFill"), &QToolButton::clicked, this, [this] {
            Session* s = idleSession();
            if (!s || !fillLayerAllowed(s) || cutoutLayer(*s) < 0) return;
            const img::FillContent fill{.kind = img::FillContent::Kind::Solid, .color = toolRgb(tools_.foreground, img::linearLight(s->doc().color.format))};
            const bool target = s->editingMask();
            const auto held = cutout_;
            const int at = s->newFillBehind(fill, nextLayerName(s->doc(), tr("Arrière-plan")));
            if (at < 0 || runSolidColorFill(this, s, at, tr("Arrière-plan de couleur unie"))) return;
            s->revert();
            if (target) s->setEditingMask(true);
            cutout_ = held; // Annuler ne finit pas l'état du calque détouré
            updateTaskBar();
        }, Qt::QueuedConnection); // la barre change de forme dès que le calque est là
        connect(button("minus", tr("Soustraire du masque"), "cutoutTaskBarSubtract"), &QToolButton::clicked, this, [paintMask] { paintMask(true); });
        connect(button("plus", tr("Ajouter au masque"), "cutoutTaskBarAdd"), &QToolButton::clicked, this, [paintMask] { paintMask(false); });
        QToolButton* settings = b->addMenu("settings", tr("Réglages"), {});
        settings->setObjectName(QStringLiteral("cutoutTaskBarSettings"));
        connect(settings->menu(), &QMenu::aboutToShow, this, [this, popup = settings->menu(), addMaskSliders] {
            popup->clear();
            if (!addMaskSliders(popup, QStringLiteral("cutoutTaskBar"))) return;
            auto* views = new QActionGroup(popup);
            const int now = currentCanvas()->session()->maskView();
            for (const auto& [view, text] : {std::pair(2, tr("Afficher l'incrustation")), std::pair(1, tr("Noir et blanc")), std::pair(0, tr("Sur les calques"))}) {
                QAction* a = popup->addAction(text);
                a->setCheckable(true);
                a->setChecked(view == now);
                a->setData(view);
                views->addAction(a);
                connect(a, &QAction::triggered, this, [this, view] {
                    if (CanvasWidget* v = currentCanvas()) v->session()->setMaskView(view);
                });
            }
            popup->addSeparator();
            popup->addAction(commands_[QStringLiteral("select.selectAndMask")]);
        });
        const auto row = [b](const QString& text, auto run) {
            auto* a = new QAction(text, b);
            connect(a, &QAction::triggered, b, run);
            return a;
        };
        QAction* enabled = row(tr("Désactiver le masque"), [this] { commands_[QStringLiteral("layer.layerMask.enabled")]->trigger(); });
        b->more({}, {row(tr("Réinitialiser le masque de fusion"), [this] { if (Session* s = idleSession()) s->resetMask(); }),
                 // Le masque, jamais les pixels, quelle que soit la cible
                 row(tr("Inverser le masque"), [this] {
                     Session* s = idleSession();
                     if (!s) return;
                     const bool target = s->editingMask();
                     s->setEditingMask(true);
                     commands_[QStringLiteral("image.adjustments.invert")]->trigger();
                     if (!target) s->setEditingMask(false);
                 }),
                 row(tr("Charger comme sélection"), [this] {
                     if (Session* s = idleSession()) s->loadSelection(Session::SelectionSource::LayerMask, -1, false, img::Mask::Op::Replace);
                 }), enabled, row(tr("Plus de propriétés"), [this] { showProperties(); })});
        connect(b->findChild<QMenu*>(QStringLiteral("cutoutTaskBarMenu")), &QMenu::aboutToShow, b, [this, enabled] {
            const img::LayerMask* m = currentCanvas() ? currentCanvas()->session()->chosenMask() : nullptr;
            enabled->setText(m && !m->enabled ? tr("Activer le masque") : tr("Désactiver le masque"));
        });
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
            if (!indexed && barTransformPath(c->session()) >= 0) {
                auto* path = new QAction(tr("Transformation libre du tracé"), b);
                connect(path, &QAction::triggered, this, [this] {
                    if (CanvasWidget* v = currentCanvas(); v && !v->isTransforming() && barTransformPath(v->session()) >= 0) v->beginTransform(CanvasWidget::TransformMode::Free, false, true);
                });
                b->addCommand(path, "move-diagonal", tr("Transformation manuelle"));
            } else {
                b->addCommand(indexed || barTransformHeld(c->session()) ? nullptr : cmd("edit.freeTransform"), "move-diagonal", tr("Transformation manuelle"));
            }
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
    connect(bar, &ContextTaskBar::placed, this, [] {
        const ContextTaskBar::Place& place = ContextTaskBar::sharedPlace();
        QSettings().setValue(QStringLiteral("taskBar/pinned"), place.pinned);
        place.pinned && place.at ? QSettings().setValue(QStringLiteral("taskBar/at"), *place.at) : QSettings().remove(QStringLiteral("taskBar/at"));
    });
    return bar;
}

void MainWindow::updateTaskBar()
{
    updateAdjustmentButtons();
    CanvasWidget* c = currentCanvas();
    if (cutout_.first && (!c || cutout_.first != c->session() || cutoutLayer(*c->session()) < 0)) cutout_ = {}; // un autre calque : revenir ne la rouvre pas
    QAction* toggle = commands_.value(QStringLiteral("window.panel.contextualTaskBar"));
    QString kind, context, build;
    QRectF anchor;
    ContextTaskBar::Align align = ContextTaskBar::Align::Center;
    // La barre se montre quand Fenêtre › Barre des tâches contextuelle est cochée, sans boîte de dialogue, sans les
    // panneaux masqués par Tab ; une seule à la fois, dans l'ordre de PhotoCraft
    if (c && toggle && toggle->isChecked() && !c->gradientGesture() && !panelsHidden_ && screenMode_ != 2 && !QApplication::activeModalWidget()) {
        Session* s = c->session();
        const img::Document& d = s->doc();
        const QTransform view = QTransform(c->zoom(), 0, 0, c->zoom(), c->fromDoc({0, 0}).x(), c->fromDoc({0, 0}).y()) * c->viewRotation();
        const TransformState& t = tools_.transform;
        const img::Rect chosen = d.hasSelection() ? d.selection().bounds().intersected(d.bounds()) : img::Rect{};
        if (comparing() && c == compareCanvas_) {
            // La seule barre pendant la comparaison : les autres retouchent (PhotoCraft #28255)
            kind = QStringLiteral("compare");
            anchor = view.mapRect(QRectF(0, 0, d.width(), d.height()));
            context = QStringLiteral("compare %1").arg(quintptr(s));
        } else if (tools_.tool == Tool::Crop) {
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
            // Transformation manuelle ou échelle basée sur le contenu dans sa boîte : pas pour la déformation, la sélection
            // transformée, la marionnette ni la perspective. Centrée sous la boîte (PhotoCraft #28378, #30936)
            if (t.active && !t.warp && !t.puppet && !t.perspective && !s->transformingOutline() && tools_.tool != Tool::Crop) {
                QPolygonF quad;
                if (t.quad) for (const QPointF& p : *t.quad) quad << p;
                else for (const QPointF& p : {t.box.topLeft(), t.box.topRight(), t.box.bottomRight(), t.box.bottomLeft()}) quad << t.map(p);
                anchor = view.map(quad).boundingRect();
                kind = QStringLiteral("transform");
                context = QStringLiteral("transform %1 %2 %3").arg(quintptr(s)).arg(t.box.x()).arg(t.box.y());
            }
        } else if (const TransformState* patch = c->contentMoveBox()) {
            // La boîte d'une pièce déposée prend la place de la barre de la sélection (PhotoCraft #33101)
            QPolygonF quad;
            for (const QPointF& p : {patch->box.topLeft(), patch->box.topRight(), patch->box.bottomRight(), patch->box.bottomLeft()}) quad << patch->map(p);
            anchor = view.map(quad).boundingRect();
            kind = QStringLiteral("patch");
            context = QStringLiteral("patch %1 %2").arg(quintptr(s)).arg(c->contentMoveBoxSerial());
        } else if (tools_.tool == Tool::AdjustmentBrush) {
            kind = QStringLiteral("adjustmentBrush");
            context = QStringLiteral("adjustmentBrush %1").arg(quintptr(s));
            if (const img::Layer* l = d.activeLayer(); l && l->adjustment && l->mask) build = QStringLiteral("masked"); // d'autres commandes (PhotoCraft #31781)
            anchor = view.mapRect(QRectF(0, 0, d.width(), d.height()));
        } else if (const img::Layer* sl = d.activeLayer();
                   chosen.empty() && sl && sl->shape && sl->vmask && d.selectedLayers().size() == 1 && !sl->positionLocked() && (d.parentOf(d.active()) < 0 || d.shown(d.parentOf(d.active()))) && sl->vmask->path.controlBounds() &&
                   // pas dans le passage du tracé qu'une plume est en train de dessiner
                   (c->penSubpath() < 0 || (img::liveShape(*sl->vmask) && img::liveShape(*sl->vmask)->kind == img::LiveShape::Kind::Rect))) {
            // Calque de forme seul sélectionné, quel que soit son genre : sous la forme, alignée sur son bord gauche (PhotoCraft
            // #16755, #29033). Masqué, il la garde ; Tout verrouiller, Verrouiller la position et un groupe masqué l'ôtent (#29097). Refaite quand la forme change. Une sélection sur
            // le canevas montre sa propre barre à la place (#29026)
            const auto cb = *sl->vmask->path.controlBounds();
            kind = QStringLiteral("shape");
            anchor = view.mapRect(QRectF(QPointF(cb[0], cb[1]), QPointF(cb[2], cb[3])));
            context = QStringLiteral("shape %1 %2").arg(quintptr(s)).arg(sl->uid);
            align = ContextTaskBar::Align::Start;
            const img::LiveShape none, *held = img::liveShape(*sl->vmask), &lv = held ? *held : none;
            build = context + QStringLiteral(" %6 %7 %1 %2 %3 %4 %5").arg(lv.radii[0]).arg(lv.radii[1]).arg(lv.radii[2]).arg(lv.radii[3]).arg(sl->pixelsLocked()).arg(held ? int(lv.kind) : -1).arg(lv.cornerRadius);
            if (sl->fill) build += QStringLiteral(" f%1 %2 %3 %4").arg(int(sl->fill->kind)).arg(sl->fill->color[0]).arg(sl->fill->color[1]).arg(sl->fill->color[2]);
            if (sl->stroke)
                build += QStringLiteral(" s%1 %2 %3 %4 %5").arg(sl->stroke->color[0]).arg(sl->stroke->color[1]).arg(sl->stroke->color[2]).arg(sl->stroke->width).arg(sl->stroke->dashes.size());
        } else if (const int typed = c->isEditingText() ? c->textEditContext().second
                                     : d.selectedLayers().size() == 1 && d.activeLayer() && d.activeLayer()->text ? d.active() : -2;
                   c->isEditingText() || typed >= 0) {
            // Le texte en saisie, ou un calque de texte choisi seul avec tout autre outil que Recadrage : sous le texte, alignée
            // sur son bord gauche, à la même place dans les deux cas (PhotoCraft)
            const QRectF frame = c->isEditingText() ? c->textEditRect() : c->textLayerRect(typed);
            if (!frame.isEmpty() && (!c->isEditingText() || ToolState::typeTool(tools_.tool))) {
                kind = QStringLiteral("type");
                anchor = c->viewRotation().mapRect(frame);
                context = QStringLiteral("type %1 %2").arg(quintptr(s)).arg(typed >= 0 && typed < d.layerCount() ? qlonglong(d.layer(typed).uid) : typed);
                align = ContextTaskBar::Align::Start;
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
            // Sélection : centrée sous son bord bas (PhotoCraft #28378)
            const img::Rect& b = chosen;
            if (!b.empty()) {
                kind = QStringLiteral("selection");
                anchor = view.mapRect(QRectF(b.x, b.y, b.w, b.h));
                context = QStringLiteral("selection %1 %2 %3 %4 %5").arg(quintptr(s)).arg(b.x).arg(b.y).arg(b.w).arg(b.h);
            }
        } else if (const int cut = cutoutLayer(*s); cut >= 0 && !s->inQuickMask() && !s->editingFilterMask()) {
            // Calque détouré : sa barre prend la place de celle du masque ; un calque masqué n'en a pas (PhotoCraft #19674)
            if (d.shown(cut)) {
                kind = QStringLiteral("cutout");
                anchor = view.mapRect(QRectF(0, 0, d.width(), d.height()));
                context = QStringLiteral("cutout %1 %2").arg(quintptr(s)).arg(d.layer(cut).uid);
                cutout_ = {s, d.layer(cut).uid};
            }
        } else if (const img::Layer* l = d.activeLayer(); tools_.tool != Tool::Crop && l && l->mask && s->editingMask() && !s->editingFilterMask() &&
                                                           !s->inQuickMask() && d.selectedLayers().size() == 1 &&
                                                           ((l->hasPixels() && !l->text && !l->smart && !img::isVideo(*l)) || l->isAdjustment() || (l->group && !l->frame) ||
                                                            (l->fill && !l->shape && l->fill->kind == img::FillContent::Kind::Pattern))) { // motif, plan de travail (#28375) et groupe (#28518) aussi
            // Un calque vidéo garde la barre d'image, masque ciblé ou non (PhotoCraft #19743)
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
    // Ces barres se retirent pendant un geste sur l'image, qu'elles couvriraient (PhotoCraft, in_gesture)
    const bool away = c && c->gesturing() && QStringList{QStringLiteral("shape"), QStringLiteral("frame"), QStringLiteral("cutout"), QStringLiteral("mask"), QStringLiteral("gradient")}.contains(kind);
    if (kind.isEmpty() || away) {
        if (taskBar_) taskBar_->hide();
        return;
    }
    if (kind != QLatin1String("cutout")) cutout_ = {}; // une autre barre finit la sienne
    // Les barres d'image et de cadre sont refaites pour un autre calque (leur contenu en dépend)
    if (kind == QLatin1String("image")) build = context + (barTransformHeld(c->session()) ? QStringLiteral(" held") : QString()) + (barTransformPath(c->session()) >= 0 ? QStringLiteral(" path") : QString());
    if (!taskBar_ || taskBar_->parentWidget() != c || taskBarKind_ != kind || taskBar_->property("build").toString() != build) {
        delete taskBar_;
        taskBar_ = buildTaskBar(kind, c);
        taskBarKind_ = kind;
        taskBar_->setProperty("build", build);
    }
    if (TypeTaskBar* t = typeTaskBar()) t->refresh(c->editingTextMask());
    if (auto* list = taskBar_->findChild<QComboBox*>(QStringLiteral("compareTaskBarView"))) OptionsBar::fillCompareViews(list, static_cast<int>(c->compareShown()), c->compareSplits());
    if (auto* g = qobject_cast<GradientTaskBar*>(taskBar_.data())) {
        g->refresh();
        anchor = g->anchor();
    }
    for (const char* name : {"cropTaskBarCancel", "cropTaskBarDone"})
        if (auto* b = taskBar_->findChild<QToolButton*>(QLatin1String(name))) b->setVisible(c->cropPending());
    if (auto* toggle = taskBar_->findChild<QToolButton*>(QStringLiteral("maskTaskBarToggle"))) {
        const img::LayerMask* m = c->session()->chosenMask();
        const QString tip = m && !m->enabled ? tr("Activer le masque") : tr("Désactiver le masque");
        // L'icône dit ce que fera le clic : un masque barré, ou un masque (PhotoCraft #29092)
        toggle->setIcon(icons::get(m && !m->enabled ? QStringLiteral("layer-mask") : QStringLiteral("layer-mask-slash")));
        toggle->setToolTip(tip);
        toggle->setAccessibleName(tip);
    }
    taskBar_->place(anchor, c->openArea().toRect(), context, align); // ni sur les règles ni sur les barres de défilement (PhotoCraft #16231)
    taskBar_->show();
    taskBar_->raise();
}

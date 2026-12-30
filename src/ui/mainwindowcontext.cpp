// Menus contextuels du document, des onglets et des panneaux.
#include "mainwindow.h"
#include "mainwindowmenus_p.h"

#include "actionrecorder.h"
#include "canvaswidget.h"
#include "colormenu.h"
#include "colorpicker.h"
#include "core/artboard.h"
#include "core/layermask.h"
#include "core/psd/psddata.h"
#include "infopanel.h"
#include "layerspanel.h"
#include "notespanel.h"
#include "optionsbar.h"
#include "panelcommands.h"
#include "propertiespanel.h"
#include "searchpanel.h"
#include "session.h"
#include "spellingdialog.h"
#include "theme.h"

#include <DockAreaTitleBar.h>
#include <DockAreaWidget.h>
#include <DockContainerWidget.h>
#include <DockManager.h>
#include <DockWidget.h>

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QColor>
#include <QDesktopServices>
#include <QFileInfo>
#include <QGuiApplication>
#include <QInputDialog>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QObject>
#include <QPlainTextEdit>
#include <QPoint>
#include <QPointF>
#include <QPointer>
#include <QScreen>
#include <QSettings>
#include <QSplitter>
#include <QStatusBar>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iterator>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

using namespace mainwindow;

namespace {
// Pendant le menu, le clavier va au menu : la touche tenue par la vue n'en vient plus (PhotoCraft #11271)
class SpaceAway final : public QObject {
public:
    explicit SpaceAway(CanvasWidget* view) : view_(view) { qApp->installEventFilter(this); }

protected:
    bool eventFilter(QObject* o, QEvent* e) override
    {
        if (!o->isWidgetType() || (e->type() != QEvent::KeyPress && e->type() != QEvent::KeyRelease)) return false;
        const auto* key = static_cast<QKeyEvent*>(e);
        if (key->key() != Qt::Key_Space) return false;
        if (view_ && e->type() == QEvent::KeyRelease && !key->isAutoRepeat()) view_->dropSpace();
        return true;
    }

private:
    QPointer<CanvasWidget> view_;
};
}

bool MainWindow::execContextMenu(const std::vector<ContextItem>& items, QPoint globalPos, QMenu* extra, bool upward)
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
        if (cmd && !cmd->shortcut().isEmpty()) text += QLatin1Char('\t') + theme::shownKeys(cmd->shortcut());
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
        // Vers le haut depuis le pointeur, tant que l'écran a la place
        if (upward) {
            const QScreen* at = QGuiApplication::screenAt(globalPos);
            if (const int top = globalPos.y() - menu.sizeHint().height(); top >= (at ? at : screen())->availableGeometry().top()) globalPos.setY(top);
        }
        // La barre d'espace tenue ouvre le menu : ses répétitions n'y choisissent rien, et la vue apprend son relâchement
        CanvasWidget* const view = currentCanvas();
        std::optional<SpaceAway> space;
        if (view && view->spaceHeld()) space.emplace(view);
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
        cmd("layer.layerMask.enabled", l.mask->enabled ? tr("Désactiver le masque de fusion") : tr("Activer le masque de fusion"));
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
        // Masques composés (Imagine), à la suite du menu de Photoshop
        sep();
        cmd("layer.layerMask.addAnother");
        if (l.mask->at(i == d.activeOrNone() ? d.chosenMaskIndex() : 0).dynamic) cmd("layer.layerMask.paintDynamic");
        const bool editable = !s->maskLocked() && i == d.activeOrNone();
        const img::LayerMask& chosen = l.mask->at(i == d.activeOrNone() ? d.chosenMaskIndex() : 0);
        own(tr("Inverser le masque de fusion"), [s, on = !chosen.inverted] {
            if (s->setMaskInverted(on)) recorder::maskEdit(recorder::Op::MaskInverted, on);
        }, editable, chosen.inverted);
        if (l.mask->count() > 1) {
            sep();
            for (const img::MaskOp op : {img::MaskOp::Add, img::MaskOp::Subtract, img::MaskOp::Intersect, img::MaskOp::Exclude})
                own(Session::maskOpName(op), [s, op] {
                    if (s->setMaskOp(op)) recorder::maskEdit(recorder::Op::MaskOperation, int(op));
                }, editable, chosen.op == op);
            sep();
            own(tr("Monter le masque"), [s] {
                if (s->moveMask(-1)) recorder::maskEdit(recorder::Op::MaskMoved, -1);
            }, editable && s->canMoveMask(-1));
            own(tr("Descendre le masque"), [s] {
                if (s->moveMask(1)) recorder::maskEdit(recorder::Op::MaskMoved, 1);
            }, editable && s->canMoveMask(1));
            own(tr("Renommer le masque…"), [this, s] {
                const QPointer<Session> kept(s);
                bool ok = false;
                const QString name = QInputDialog::getText(this, tr("Renommer le masque de fusion"), tr("Nom :"), QLineEdit::Normal,
                                                           Session::maskName(*s->chosenMask(), s->doc().chosenMaskIndex()), &ok);
                if (ok && kept && kept->hasMask() && kept->renameMask(name)) recorder::maskEdit(recorder::Op::MaskNamed, 0, -1, kept->chosenMask()->name);
            }, editable);
            own(tr("Sélection d'après le résultat des masques"), [s, i] { s->selectFromLayer(i, true, img::Mask::Op::Replace, Session::kAllMasks); });
        }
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
        if (multi || l.shared) cmd("layer.linkByProperty");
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
            cmd("layer.layerMask.enabled", l.mask->enabled ? tr("Désactiver le masque de fusion") : tr("Activer le masque de fusion"));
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
    if (!multi) {
        if (auto items = bareLayerItems(d, i); !items.empty()) {
            if (!l.background) items.insert(items.end(), {{}, {QStringLiteral("layer.copyCSS")}, {QStringLiteral("layer.copySvg")}});
            return items;
        }
        if (auto items = simplifiedLayerItems(i); !items.empty()) return items;
    }
    // Ligne d'un calque (ou de plusieurs calques sans groupe)
    if (l.background && !multi) {
        cmd("layer.new.layerFromBackground");
        sep();
    }
    const bool common = !multi && !img::isVideo(l); // PhotoCraft garde le menu court d'un calque vidéo
    if (multi || !(l.locks & img::LockAll)) cmd("layer.layerStyle.blendingOptions");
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
        // Copier : le remplissage et tout le contour, « sans contour » compris ; Coller n'est là qu'ensuite, et si tous les calques
        // choisis sont des formes sans verrou (PhotoCraft #18487)
        if (!multi) v.push_back({QString(), tr("Copier les attributs de forme"), [this, s, i] {
                                     const img::Layer& from = s->doc().layer(i);
                                     shapeClipboard_.emplace(from.fillOpacity ? from.fill : nullptr, from.stroke);
                                 }, true});
        const std::vector<int> targets = multi ? d.selectedLayers() : std::vector<int>{i};
        if (shapeClipboard_ && std::ranges::all_of(targets, [&](int k) { return d.layer(k).shape && d.layer(k).fill && !d.layer(k).pixelsLocked(); }))
            v.push_back({QString(), tr("Coller les attributs de forme"), [this, s, targets] { s->pasteShapeAttributes(targets, shapeClipboard_->first, shapeClipboard_->second); }, true});
    }
    sep();
    if (l.mask && !multi) {
        cmd("layer.layerMask.enabled", l.mask->enabled ? tr("Désactiver le masque de fusion") : tr("Activer le masque de fusion"));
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
    if (multi || l.shared) cmd("layer.linkByProperty");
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
        v.push_back({QString(), tr("Afficher les variantes pour la sélection"), [canvas] { canvas->showAlternatesForSelection(); }, canvas->selectionInOneLine()});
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
    // Deux calques de forme choisis avec la Sélection de tracé : pas de remplissage ni de contour à copier (PhotoCraft #27737)
    const bool shape = l && l->shape && l->vmask, two = twoShapesPicked();
    const bool combine = s->canCombineShapes(false) || (shape && l->vmask->path.components().size() > 1);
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
    const bool offered = !((tools_.tool == Tool::EllipseShape || tools_.tool == Tool::Line) && tools_.shape.mode == ToolState::ShapeMode::Path); // (PhotoCraft #33967)
    const auto notShape = [this] { statusBar()->showMessage(tr("Le calque actif n'est pas un calque de forme."), 5000); };
    if (overPixels) v.push_back({QString(), tr("Copier le remplissage"), notShape, offered});
    else v.push_back({QString(), tr("Copier le remplissage"), [this, s, at] { fillClipboard_ = s->doc().layer(at).fill; }, shape && l->fill && !two});
    v.push_back({QString(), tr("Copier le contour complet"), [this, s, at] { strokeClipboard_.emplace(s->doc().layer(at).stroke); },
                 shape && (l->stroke || tools_.tool == Tool::Pen || tools_.tool == Tool::PathSelection || (tools_.tool == Tool::FreeformPen && tools_.penShape)) && !two}); // « sans contour » se copie aussi (PhotoCraft #27725, #33952)
    v.push_back({});
    if (overPixels) v.push_back({QString(), tr("Coller le remplissage"), notShape, offered});
    else v.push_back({QString(), tr("Coller le remplissage"), [this, s, at] {
                     s->setLayerFill(at, *fillClipboard_);
                     s->commit(tr("Définir le remplissage du calque de forme")); // (PhotoCraft #27738)
                 },
                 free && l->fill && fillClipboard_});
    v.push_back({QString(), tr("Coller le contour complet"), [this, s, at] { s->setShapeStroke(at, *strokeClipboard_); }, free && strokeClipboard_});
    v.push_back({});
    v.push_back({QStringLiteral("select.isolateLayers"), {}});
}

bool MainWindow::twoShapesPicked() const
{
    const Session* s = currentSession();
    if (tools_.tool != Tool::PathSelection || !s || currentCanvas()->penSubpath() >= 0) return false;
    const std::vector<int> picked = s->doc().selectedLayers();
    return picked.size() == 2 && std::ranges::all_of(picked, [&](int i) { return s->doc().layer(i).shape; });
}

// Menu du clic droit des outils de tracé
std::vector<MainWindow::ContextItem> MainWindow::pathContextItems(QPointF docPos)
{
    CanvasWidget* canvas = currentCanvas();
    Session* s = canvas->session();
    const int target = s->targetPath(); // le tracé choisi, le tracé de travail montré ou celui du calque
    if (s->chosenPath() == -1 && canvas->penSubpath() < 0) s->editPath(target);
    const img::Layer* l = s->doc().activeLayer();
    // Le tracé de la forme active, désélectionné par un clic sur une autre : ses lignes sont grisées (PhotoCraft #27735)
    const bool unselected = tools_.tool == Tool::PathSelection && target == Session::kLayerPath && canvas->awayShape();
    const img::Path* path = unselected ? nullptr : s->pathAt(target);
    const bool has = path && !path->empty();
    const bool pixels = l && l->hasPixels() && !l->text && !l->shape && !l->group;
    std::vector<ContextItem> v;
    const Tool tool = tools_.tool;
    // Une ligne visant un point ou un sous-tracé ne fait plus rien si l'historique, le tracé ou les points choisis ont changé
    // depuis l'ouverture du menu (PhotoCraft DirectPointMenuOwner)
    const auto current = [this, canvas = QPointer(canvas), step = s->history().index(), layer = s->doc().activeOrNone(), active = s->activePath(), target,
                          chosen = canvas->pathSelection(), was = path ? *path : img::Path()] {
        if (!canvas || currentCanvas() != canvas) return false;
        Session* now = canvas->session();
        const img::Path* p = now->pathAt(target);
        return p && now->activePath() == active && now->history().index() == step && now->doc().activeOrNone() == layer && canvas->pathSelection() == chosen && *p == was;
    };
    // Outils de points et Sélection directe : d'abord le point ou le segment sous le pointeur
    if (const std::optional<bool> remove = canvas->pointRowAt(docPos))
        v.push_back({QString(), *remove ? tr("Supprimer le point d'ancrage") : tr("Ajouter un point d'ancrage"), [canvas, docPos, current] {
                         if (current()) canvas->editPointAt(docPos);
                     }}), v.push_back({});
    const int pointed = canvas->pointMenuSubpath(docPos);
    // Le tracé d'une forme d'un seul composant est son masque vectoriel (PhotoCraft #27724)
    const bool ownShape = (tool == Tool::Pen || tool == Tool::PathSelection) && canvas->penSubpath() < 0 && target == Session::kLayerPath && l && l->shape && path &&
                          path->components().size() == 1 && s->doc().selectedLayers().size() <= 1;
    v.push_back({QStringLiteral("layer.vectorMask.currentPath"), tr("Créer un masque vectoriel")});
    v.push_back({QString(), ownShape ? tr("Supprimer le masque vectoriel") : tr("Supprimer le tracé"), [this, target] {
                     // Le tracé d'un calque de forme est la forme : avec deux d'entre eux, le calque actif s'en va (PhotoCraft #27737)
                     if (target < 0) currentSession()->withLayerAlone(currentSession()->doc().active(), [this] { currentSession()->removeLayer(); });
                     else pathAction(PathsPanel::Action::Delete, false);
                 },
                 target >= 0 || (target == Session::kLayerPath && twoShapesPicked() && !l->allLocks())});
    v.push_back({});
    if (unselected) v.push_back({QString(), commands_[QStringLiteral("edit.defineCustomShape")]->text(), {}, false});
    else v.push_back({QStringLiteral("edit.defineCustomShape"), {}});
    v.push_back({});
    // Un sous-tracé pointé : la forme entière, avec le trou qu'un autre y fait (PhotoCraft)
    std::vector<int> shape;
    if (pointed >= 0 && path)
        for (auto [i, end] = path->componentOf(static_cast<size_t>(pointed)); i < end; ++i) shape.push_back(static_cast<int>(i));
    const std::vector<int> subs = pointed >= 0 ? shape : ownShape ? std::vector<int>() : tool == Tool::PathSelection && s->editedPath() == target ? canvas->selectedComponents() : std::vector<int>();
    // Les composants choisis seulement ; tous ensemble, le tracé même (PhotoCraft #29267)
    v.push_back({QString(), tr("Créer une sélection…"), [this, subs = path && subs.size() == path->subpaths.size() ? std::vector<int>() : subs, pointed, current] {
                     if (pointed < 0 || current()) pathAction(PathsPanel::Action::Selection, true, subs);
                 }, has});
    // Repères d'après une forme : offerts avec la Sélection de tracé, tracé choisi ou non (PhotoCraft #13289), et avec la Plume sur un
    // tracé enregistré ou sans tracé de travail (#27723). Sans calque de forme, la ligne dit pourquoi elle ne fait rien
    const bool savedTarget = target >= 0 && !s->paths()[static_cast<size_t>(target)].work;
    if (canvas->penSubpath() < 0 && !commands_[QStringLiteral("view.newGuidesFromShape")]->isEnabled() &&
        (tool == Tool::PathSelection || (tool == Tool::Pen && (savedTarget || std::ranges::none_of(s->paths(), &img::NamedPath::work)))))
        v.push_back({QString(), commands_[QStringLiteral("view.newGuidesFromShape")]->text(), [this] { statusBar()->showMessage(tr("Le calque actif n'est pas un calque de forme."), 5000); }});
    else v.push_back({QStringLiteral("view.newGuidesFromShape"), {}});
    // Ajout de point d'ancrage : Remplir et Contourner prennent les sous-tracés dont un point est choisi (PhotoCraft #33081)
    std::vector<int> painted = subs;
    if (tool == Tool::AddAnchorPoint && canvas->penSubpath() < 0 && s->editedPath() == target)
        for (const auto& [si, ki] : canvas->pathSelection())
            if (painted.empty() || painted.back() != si) painted.push_back(si);
    const bool one = pointed >= 0 || painted.size() == 1;
    v.push_back({QString(), painted.empty() ? tr("Remplir le tracé…") : one ? tr("Remplir le sous-tracé…") : tr("Remplir les sous-tracés…"),
                 [this, painted, pointed, current] {
                     if (pointed < 0 || current()) pathAction(PathsPanel::Action::Fill, true, painted);
                 }, has && pixels});
    v.push_back({QString(), painted.empty() ? tr("Contourner le tracé…") : one ? tr("Contourner le sous-tracé…") : tr("Contourner les sous-tracés…"),
                 [this, painted, pointed, current] {
                     if (pointed < 0 || current()) pathAction(PathsPanel::Action::Stroke, true, painted);
                 }, has && pixels});
    v.push_back({});
    // Tracé de détourage… : sur un tracé enregistré, ou avec la Sélection de tracé (PhotoCraft)
    const bool anySaved = std::any_of(s->paths().begin(), s->paths().end(), [](const img::NamedPath& p) { return !p.work; });
    v.push_back({QString(), tr("Tracé de détourage…"), [this] { pathAction(PathsPanel::Action::Clipping, true); },
                 anySaved && (savedTarget || tool == Tool::PathSelection ||
                              // la Plume, sans tracé de travail, n'a pas besoin que le tracé enregistré soit choisi (PhotoCraft #27723)
                              (tool == Tool::Pen && canvas->penSubpath() < 0 && std::ranges::none_of(s->paths(), &img::NamedPath::work)))});
    v.push_back({});
    // Le calque de forme se transforme avec son tracé ; le tracé de travail ou enregistré choisi, seul
    const bool points = pointed >= 0 || ((tool == Tool::AddAnchorPoint || tool == Tool::DeleteAnchorPoint) && !canvas->pathTransformKnots().empty()); // (PhotoCraft #33087, #33464)
    const bool drawn = tool != Tool::PathSelection && canvas->penSubpath() >= 0; // tracé en cours (PhotoCraft #12913)
    v.push_back({QString(), points || drawn ? tr("Transformation manuelle des points") : path ? tr("Transformation libre du tracé") : tr("Transformation manuelle"),
                 [this, canvas, s, points, current] {
                     if (points) { // les points choisis seuls, comme Ctrl+T
                         if (current()) commands_[QStringLiteral("edit.freeTransform")]->trigger();
                         return;
                     }
                     if (s->targetPath() >= 0) canvas->beginTransform(CanvasWidget::TransformMode::Free, false, true);
                     else commands_[QStringLiteral("edit.freeTransform")]->trigger();
                 },
                 has && ((target == Session::kLayerPath && l->shape && commands_[QStringLiteral("edit.freeTransform")]->isEnabled()) ||
                         (target >= 0 && !s->isTransforming()))});
    v.push_back({});
    addShapeRows(v);
    // Symétrie de peinture d'après le tracé (PhotoCraft PEN_MENU)
    v.push_back({});
    const bool source = s->isSymmetryPath(target);
    v.push_back({QString(), tr("Créer un tracé de symétrie"), [this] { pathAction(PathsPanel::Action::Symmetry, false); }, has && !source && !ownShape});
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
    const int active = s->targetPath();
    const bool asPath = tools_.shape.mode == ToolState::ShapeMode::Path, roundOrLine = tool == Tool::EllipseShape || tool == Tool::Line;
    if (tools_.shape.mode == ToolState::ShapeMode::Shape) {
        if (s->alphaTarget() >= 0) return {}; // la forme se peint dans la couche
        // L'Ellipse, sans tracé : aussi sur un groupe, un objet dynamique ou un texte (PhotoCraft #34022)
        const bool more = tool == Tool::EllipseShape && ((l->group && !l->artboard) || l->smart || l->text) && !s->pathAt(active) && canvas->penSubpath() < 0;
        if (!pixels && !l->shape && !more) return {};
        if (tool == Tool::Rectangle && !canvas->rectangleMenuAt(docPos)) return {};
        // L'Ellipse : pas de menu sur un calque de pixels quand un tracé est actif ou en cours (PhotoCraft)
        if (tool == Tool::EllipseShape && pixels && (s->pathAt(active) || canvas->penSubpath() >= 0)) return {};
    } else if (!asPath || !pixels || tool == Tool::Star) {
        return {};
    } else if (roundOrLine) { // sur le tracé de travail, ou sans tracé (PhotoCraft #33967)
        if (canvas->penSubpath() >= 0 || (active != -1 && (active < 0 || !s->paths()[static_cast<size_t>(active)].work))) return {};
    } else if (active < 0 || !s->paths()[static_cast<size_t>(active)].work) {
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
    // L'Ellipse et le Trait : la dernière forme dessinée seule, quand le tracé en avait déjà une
    const std::vector<int> drawn = asPath && roundOrLine ? canvas->drawnShapeSubpaths() : std::vector<int>();
    const bool part = polygonPath || !drawn.empty();
    v.push_back({QString(), part ? tr("Remplir le sous-tracé…") : tr("Remplir le tracé…"), [this, drawn] { pathAction(PathsPanel::Action::Fill, true, drawn); }, has && pixels && !polygonPath});
    v.push_back({QString(), part ? tr("Contourner le sous-tracé…") : tr("Contourner le tracé…"), [this, drawn] { pathAction(PathsPanel::Action::Stroke, true, drawn); }, has && pixels && !polygonPath});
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

// Les calques qui ont un pixel sous le pointeur, du haut vers le bas : Déplacement, et Ctrl + clic droit avec tous les outils
std::vector<MainWindow::ContextItem> MainWindow::layerPickItems(QPointF docPos)
{
    CanvasWidget* canvas = currentCanvas();
    if (!canvas) return {};
    Session* s = canvas->session();
    const img::Document& d = s->doc();
    std::vector<ContextItem> v;
    const int x = static_cast<int>(std::floor(docPos.x())), y = static_cast<int>(std::floor(docPos.y()));
    // Avant chaque calque, le plan de travail et les groupes qui le contiennent, du plus grand au plus petit, chacun un cran
    // plus à droite ; un plan sans calque sous le pointeur y est aussi (PhotoCraft #9951)
    std::vector<int> listed;
    // L'outil Image met aussi le cadre avant son image (PhotoCraft #13885)
    const auto listsParent = [&](int p) { return tools_.tool == Tool::Frame || d.layer(p).artboard || !d.layer(p).frame; };
    const auto add = [&](int k) {
        if (std::ranges::count(listed, k)) return;
        listed.push_back(k);
        int level = 0;
        for (int p = d.parentOf(k); p >= 0; p = d.parentOf(p)) level += listsParent(p);
        v.push_back({QString(), QString(4 * level, QLatin1Char(' ')) + QString::fromStdString(d.layer(k).name), [this, s, k] {
                         if (k == s->doc().activeOrNone()) s->setLayerSelection({k}, k); // lui seul
                         else s->setActiveLayer(k);
                         if (!layersPanel_->refuseHiddenPick()) layersPanel_->revealActive(true); // même déjà actif (PhotoCraft 7c4ea9af34)
                     }, true, d.activeOrNone() == k ? 1 : 0});
    };
    for (int k = d.layerCount() - 1; k >= 0; --k) {
        const img::Layer& l = d.layer(k);
        const bool board = l.artboard && d.shown(k) && l.artboard->rect.contains(x, y);
        if (board) {
            // Un groupe suit son contenu dans la liste des calques, qui se lit ici du haut vers le bas : le plan vient d'abord
            add(k);
        } else if (s->hitsLayer(k, {x, y}, Session::LayerPick::Any)) {
            std::vector<int> parents;
            for (int p = d.parentOf(k); p >= 0; p = d.parentOf(p))
                if (listsParent(p)) parents.insert(parents.begin(), p);
            for (const int p : parents) add(p);
            add(k);
        }
    }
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
    const std::optional<Tool> held = heldViewTool();
    const Tool tool = held.value_or(tools_.tool);
    const auto view = [&] {
        cmd("view.fitOnScreen");
        cmd("view.actualPixels", tr("100 %"));
        cmd("view.twoHundredPercent", tr("200 %"));
        cmd("view.printSize");
        if (tool == Tool::Hand) return; // la Main n'a ni Zoom avant ni Zoom arrière (PhotoCraft #12022)
        sep();
        v.push_back({QStringLiteral("view.zoomIn"), {}, [this] { commands_[QStringLiteral("view.zoomIn")]->trigger(); }, true}); // reste au plus grand zoom
        cmd("view.zoomOut");
    };
    // Outils Tranche et Sélection de tranche sur une tranche utilisateur, tranches déverrouillées : elle est choisie, puis
    // son menu (PhotoCraft #26582). Un clic droit sur une de deux tranches choisies les garde, pour les combiner
    if ((tool == Tool::Slice || tool == Tool::SliceSelect) && !s->slicesLocked() && !canvas->isTransforming()) {
        for (const img::ResolvedSlice& r : s->resolvedSlices()) {
            if (!r.id || r.origin != img::Slice::Origin::User || !toQRect(r.rect).contains(QPoint(int(std::floor(docPos.x())), int(std::floor(docPos.y()))))) continue;
            const uint32_t id = *r.id;
            if (std::ranges::find(s->selectedSlices(), id) == s->selectedSlices().end()) s->selectSlices({id});
            const std::vector<uint32_t> chosen = s->selectedSlices();
            const auto row = [&](const QString& text, std::function<void()> run, bool enabled = true) {
                v.push_back({QString(), text, [this, chosen, run = std::move(run)] {
                                 Session* now = idleSession(); // la tranche peut avoir disparu pendant le menu
                                 if (now && !now->slicesLocked() && now->selectedSlices() == chosen && now->slice(chosen.front())) run();
                             }, enabled});
            };
            const bool one = chosen.size() == 1;
            row(one ? tr("Supprimer la tranche") : tr("Supprimer les tranches"), [this, chosen] {
                for (const uint32_t k : chosen) idleSession()->deleteSlice(k);
                idleSession()->selectSlices({});
            });
            row(tr("Modifier les options de tranche…"), [this] { editSliceOptions(); }, one);
            sep();
            row(tr("Convertir en tranche utilisateur"), [] {}, false); // elle l'est déjà
            row(tr("Combiner les tranches"), [this] { idleSession()->combineSlices(); }, s->canCombineSlices());
            row(tr("Diviser la tranche…"), [this] { divideSelectedSlice(); }, one);
            sep();
            const auto order = [&](const QString& text, Session::SliceOrder o) { row(text, [this, id, o] { idleSession()->reorderSlice(id, o); }, one); };
            order(tr("Premier plan"), Session::SliceOrder::Front);
            order(tr("En avant"), Session::SliceOrder::Forward);
            order(tr("En arrière"), Session::SliceOrder::Backward);
            order(tr("Arrière-plan", "tranche"), Session::SliceOrder::Back);
            return v;
        }
    }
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
    const bool boxed = canvas->isTransforming(); // son menu passe avant celui du texte dessous
    if (!boxed && (tool == Tool::Type || tool == Tool::VerticalType))
        if (const int i = canvas->textLayerUnder(docPos); i >= 0) return textLayerContextItems(canvas, i);
    // Dans la forme active, seule choisie, d'un document sans texte ni sélection : le même menu, où seules les deux
    // recherches de texte vivent (PhotoCraft #27745)
    if (const img::Layer* l = d.activeLayer(); !boxed && tool == Tool::Type && l && l->shape && !d.hasSelection() && d.selectedLayers().size() == 1 &&
                                               std::ranges::none_of(d.layers(), [](const img::Layer& t) { return t.text != nullptr; }) &&
                                               std::ranges::count(s->layersAt(QPoint(qFloor(docPos.x()), qFloor(docPos.y()))), d.active())) {
        const auto off = [&](const char* id) { v.push_back({QString(), commands_[QLatin1String(id)]->text(), {}, false}); };
        v.push_back({QString(), tr("Modifier le texte…"), {}, false});
        sep();
        cmd("edit.checkSpelling");
        cmd("edit.findAndReplaceText");
        sep();
        for (const char* id : {"type.rasterizeTypeLayer", "type.createWorkPath", "type.convertToShape"}) off(id);
        sep();
        for (const char* id : {"type.orientation.horizontal", "type.orientation.vertical"}) off(id);
        sep();
        off("type.convertToParagraphText");
        sep();
        off("type.warpText");
        sep();
        v.push_back({QString(), tr("Style de calque…"), {}, false});
        return v;
    }
    if (boxed) {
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
            cmd("edit.transform.convertWarpAnchorPoint", tr("Convertir le point d'ancrage de la déformation"));
            sep();
            cmd("edit.transform.toggleWarpGuides", tr("Afficher/masquer les repères"));
            sep();
        };
        if (placement) {
            v.push_back({QString(), tr("Placer"), [canvas] { canvas->applyTransform(); }});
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
            // Un calque de forme seul, ou un tracé entier : ni des points choisis, ni un masque, ni une sélection (PhotoCraft #16730)
            const bool whole = s->transformingPath() ? !s->transformingSymmetry() && s->transformingKnots().empty()
                                                     : l.shape && !s->transformingMany() && !s->transformingOutline() && !s->maskTransformTarget() && !tools_.transform.contentAware;
            cmd("edit.freeTransform", whole ? tr("Transformation libre du tracé") : tr("Transformation manuelle"));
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
        // Échelle basée sur le contenu garde le menu de la transformation manuelle, entièrement grisé (PhotoCraft #30941).
        if (tools_.transform.contentAware)
            for (ContextItem& item : v) item.enabled = false;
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
    if (held) {
        view();
        return v;
    }
    // Outil Échantillonnage de couleur sur un point : Supprimer, puis son mode d'affichage (Photoshop)
    if (tool == Tool::ColorSampler) {
        const int i = canvas->samplerAt(canvas->fromDoc(docPos));
        {
            const bool on = i >= 0; // à côté d'un point : les mêmes lignes, grisées (PhotoCraft #11733)
            v.push_back({QString(), tr("Supprimer"), [s, i] {
                             std::vector<QPoint> points = s->samplers();
                             if (i < static_cast<int>(points.size())) points.erase(points.begin() + i);
                             s->setSamplers(std::move(points));
                         }, on});
            sep();
            const int current = on ? s->samplerModes()[static_cast<size_t>(i)] : -1, range = current - current % img::Document::kSamplerRange; // l'échelle reste
            for (const int m : InfoPanel::samplerReadouts()) {
                v.push_back({QString(), InfoPanel::readoutName(m), [s, i, m, range] { s->setSamplerMode(i, m + range); }, on, on && m + range == current ? 1 : 0});
                if (InfoPanel::samplerMenuBreak(m)) sep();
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
    const QPoint pixel(qFloor(docPos.x()), qFloor(docPos.y()));
    const bool selected = d.hasSelection(), inSelection = selected && d.bounds().contains(pixel.x(), pixel.y()) && d.selection().at(pixel.x(), pixel.y()) >= 128;
    if (tool == Tool::MagicWand) return wandContextItems();
    if (tool == Tool::ContentAwareMove) {
        // Rien pendant sa boîte, ni dans ces trois modes (PhotoCraft #12194)
        const img::ColorMode mode = d.color.format.mode;
        if (canvas->contentMoveBoxUp() || mode == img::ColorMode::Bitmap || mode == img::ColorMode::Duotone || mode == img::ColorMode::Multichannel) return v;
        if (!selected) {
            cmd("select.all");
            cmd("select.reselect");
            cmd("select.colorRange");
            sep();
            cmd("select.loadSelection");
            return v;
        }
    }
    if (inSelection && (tool == Tool::Patch || tool == Tool::ContentAwareMove)) {
        // Dans la sélection : ce que la Pièce en fait (PhotoCraft #12122), puis pour les deux outils les commandes qui la
        // refont ; Récupérer attend une couche alpha (#12194)
        if (tool == Tool::Patch) {
            v.push_back({QString(), tr("Utiliser le motif pour réparer la sélection"), [this] { emit optionsBar_->usePatternRequested(); }});
            sep();
            const auto use = [&](const QString& label, bool destination) {
                v.push_back({QString(), label, [this, destination] {
                                 tools_.patch.destination = destination;
                                 optionsBar_->refresh();
                             }});
            };
            use(tr("Utiliser la pièce comme source"), false);
            use(tr("Utiliser la pièce comme destination"), true);
            sep();
        }
        cmd("select.colorRange");
        cmd("select.loadSelection");
        if (std::ranges::all_of(d.channels, &img::AlphaChannel::spot)) v.back().enabled = false;
        return v;
    }
    // Œil rouge : un document RVB d'un seul calque de pixels, sans sélection ou dans celle-ci (PhotoCraft #12577)
    if (tool == Tool::RedEye) {
        const img::Layer* only = d.layerCount() == 1 ? &d.layer(0) : nullptr;
        if (d.color.format.mode != img::ColorMode::Rgb || !only || !only->hasPixels() || only->group || only->text || only->shape || only->fill || only->smart ||
            only->adjustment || (selected && !inSelection)) return v;
    }
    switch (tool) {
    case Tool::Line: case Tool::EllipseShape: case Tool::Rectangle: case Tool::Triangle: case Tool::Polygon: case Tool::Star: return shapeContextItems(docPos);
    case Tool::RectMarquee: case Tool::EllipseMarquee: case Tool::SingleRowMarquee: case Tool::SingleColumnMarquee:
    case Tool::Lasso: case Tool::PolygonLasso: case Tool::MagneticLasso: case Tool::ObjectSelection: case Tool::QuickSelection:
    case Tool::SelectionBrush: case Tool::Type: case Tool::Count: case Tool::Patch: case Tool::ContentAwareMove: case Tool::RedEye:
    case Tool::VerticalTypeMask: {
        // Texte hors d'un texte et Comptage : le menu du calque sans sélection (PhotoCraft #33357), et Sélection d'objet
        // (#12866), Œil rouge (#12577) et Masque de texte vertical (#12091). Rectangles, lassos, Sélection rapide et Pièce : seulement sur un calque de pixels, l'arrière-plan et les
        // autres calques gardent « Tout sélectionner » (#10835, #12935)
        const img::Layer* one = d.activeLayer();
        const bool pixels = one && one->hasPixels() && !one->background && !one->group && !one->text && !one->shape && !one->fill && !one->smart && !one->adjustment;
        const bool overPixels = tools_.marquee() || tools_.lasso() || tool == Tool::MagneticLasso || tool == Tool::QuickSelection || tool == Tool::Patch;
        if (d.selection().empty() && (tool == Tool::Type || tool == Tool::Count || tool == Tool::ObjectSelection || tool == Tool::RedEye ||
                                      tool == Tool::VerticalTypeMask || (overPixels && pixels))) {
            // Plusieurs calques choisis : leurs lignes au pluriel ; du Comptage, sur des calques de pixels, ce qui ne porte que sur un
            // calque est grisé (PhotoCraft #12358)
            const std::vector<int> chosen = d.selectedLayers();
            const bool multi = chosen.size() > 1;
            const bool lone = tool != Tool::Count || !multi || !std::ranges::all_of(chosen, [&](int i) {
                const img::Layer& l = d.layer(i);
                return l.hasPixels() && !l.text && !l.shape && !l.smart;
            });
            const auto single = [&](const char* id) { v.push_back({QLatin1String(id), {}, {}, lone}); };
            single("layer.layerStyle.blendingOptions");
            sep();
            cmd("layer.duplicate", multi ? tr("Dupliquer les calques…") : QString());
            cmd("layer.delete", multi ? tr("Supprimer les calques") : tr("Supprimer le calque"));
            cmd("layer.new.groupFromLayers");
            sep();
            cmd("layer.smartObjects.convertToSmartObject");
            cmd("layer.smartObjects.convertToLayers");
            sep();
            cmd("layer.rasterize.layer", multi ? tr("Pixelliser les calques") : tr("Pixelliser le calque"));
            cmd("layer.rasterize.layerStyle", tr("Pixelliser le style de calque"));
            sep();
            cmd("edit.freeTransform");
            sep();
            single("select.colorRange");
            single("select.loadSelection");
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
            cmd("filter.lastFilter", lastFilter_ ? lastFilter_->name : QString()); // le nom du filtre qu'il reprend (PhotoCraft)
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
        // Les quatre rectangles et ellipses disent la forme, quand elle est seule choisie (PhotoCraft #27743)
        const bool shape = tools_.marquee() && d.activeLayer() && d.activeLayer()->shape && d.selectedLayers().size() == 1;
        cmd("layer.new.layerViaCopy", shape ? tr("Calque de forme par Copier") : QString());
        cmd("layer.new.layerViaCut", shape ? tr("Calque de forme par Couper") : QString());
        cmd("layer.new.layer");
        sep();
        if (tool == Tool::Type && d.activeLayer() && d.activeLayer()->text) v.push_back({QString(), tr("Transformation manuelle"), {}, false}); // grisée, comme dans PhotoCraft
        // Une forme seule, visible et sans verrou, en RVB 8 bits, avec le Rectangle de sélection et le Lasso (PhotoCraft #27744)
        else if (const img::Layer* one = d.activeLayer(); (tool == Tool::RectMarquee || tool == Tool::Lasso) && one && one->shape && d.selectedLayers().size() == 1 &&
                 d.shown(d.active()) && !one->allLocks() && !s->editingMask() && !s->editingVectorMask() && s->alphaTarget() < 0 &&
                 d.color.format == img::PixelFormat{img::ColorMode::Rgb, img::SampleType::U8})
            v.push_back({QString(), tr("Transformation manuelle"), {}, false});
        else cmd("edit.freeTransform");
        cmd("select.transformSelection");
        if (tool == Tool::ContentAwareMove) { // hors de la sélection, le menu général a ces deux transformations en plus (PhotoCraft #12194)
            cmd("edit.transform.distort", tr("Torsion"));
            cmd("edit.transform.perspective", tr("Perspective"));
        }
        sep();
        cmd("edit.fill");
        cmd("edit.stroke");
        cmd("edit.contentAwareFill");
        cmd("edit.generativeFill");
        cmd("edit.deleteAndFillSelection");
        sep();
        cmd("filter.lastFilter", lastFilter_ ? lastFilter_->name : QString()); // le nom du filtre qu'il reprend (PhotoCraft)
        cmd("edit.fade");
        // Rectangles, ellipses et lassos : ce que grisent les Couleurs indexées et le Bitmap (PhotoCraft #19572, #17084)
        if (const img::ColorMode mode = d.color.format.mode; (tools_.marquee() || tools_.lasso() || tool == Tool::MagneticLasso) &&
                                                             (mode == img::ColorMode::Indexed || mode == img::ColorMode::Bitmap))
            for (ContextItem& it : v)
                for (const char* id : {"select.selectAndMask", "layer.new.layerViaCopy", "layer.new.layerViaCut", "layer.new.layer", "edit.contentAwareFill",
                                       "edit.generativeFill", "filter.lastFilter", mode == img::ColorMode::Bitmap ? "edit.freeTransform" : "edit.generativeFill"})
                    if (it.id == QLatin1String(id)) it.enabled = false;
        // Les mêmes outils : ce que grise l'état du calque actif, en plus des commandes elles-mêmes (PhotoCraft #19571)
        if (tools_.marquee() || tools_.lasso() || tool == Tool::MagneticLasso)
            for (ContextItem& it : v)
                if (selectionRowHeld(*s, it.id)) it.enabled = false;
        return v;
    }
    case Tool::Artboard: // dans un plan de travail seulement, la même liste (PhotoCraft #33167)
        if (canvas->isTransforming() || QApplication::keyboardModifiers() != Qt::NoModifier || img::artboardAt(d, docPos.x(), docPos.y()) < 0) return v;
        [[fallthrough]];
    case Tool::Frame: // la même, l'image d'un cadre un cran sous lui (PhotoCraft #13885)
    case Tool::Move: { // les calques qui ont un pixel sous le pointeur, du haut vers le bas
        v = layerPickItems(docPos);
        if (!v.empty()) { // Isoler les calques finit la liste (PhotoCraft #27740)
            sep();
            cmd("select.isolateLayers");
        }
        return v;
    }
    case Tool::Eyedropper: return eyedropperItems({int(std::floor(docPos.x())), int(std::floor(docPos.y()))});
    case Tool::Zoom: case Tool::Hand: case Tool::RotateView:
        view();
        return v;
    case Tool::Crop: case Tool::PerspectiveCrop: // les mêmes commandes que la barre d'options
        v.push_back({QString(), tr("Valider"), [canvas] { canvas->commitCrop(); }, true});
        v.push_back({QString(), tr("Annuler"), [canvas] { canvas->cancelCrop(); }, true});
        return v;
    default: break;
    }
    return v;
}

// Menu d'une sélection, rectangles et lassos : la ligne que grise l'état du calque actif (PhotoCraft #19571)
bool MainWindow::selectionRowHeld(const Session& s, const QString& id)
{
    const auto is = [&](std::initializer_list<const char*> ids) { return std::ranges::any_of(ids, [&](const char* one) { return id == QLatin1String(one); }); };
    const bool filter = id == QLatin1String("filter.lastFilter");
    const img::Document& d = s.doc();
    const img::Layer* l = d.activeLayer();
    if (!l)
        return filter || is({"select.selectAndMask", "layer.new.layerViaCopy", "layer.new.layerViaCut", "edit.freeTransform", "edit.fill", "edit.stroke",
                             "edit.contentAwareFill", "edit.deleteAndFillSelection"});
    const std::vector<int> chosen = d.selectedLayers();
    if (chosen.size() > 1 && std::ranges::any_of(chosen, [&](int i) { return bool(d.layer(i).text); }))
        return filter || is({"select.selectAndMask", "layer.new.layerViaCut", "edit.fill", "edit.stroke", "edit.contentAwareFill", "edit.deleteAndFillSelection"});
    if (s.alphaTarget() >= 0 || s.inQuickMask() || s.editingVectorMask()) return false;
    if (s.editingMask()) return is({"layer.new.layerViaCut", "edit.deleteAndFillSelection"});
    if (l->text || l->smart) return is({"edit.freeTransform"});
    if (!l->hasPixels() || l->shape || l->fill || l->group || l->adjustment) return false;
    if (!l->visible) return filter || is({"select.selectAndMask", "edit.freeTransform", "edit.fill", "edit.stroke", "edit.contentAwareFill"});
    return (l->locks & (img::LockAll | img::LockPixels)) && is({"edit.freeTransform"});
}

// Baguette magique : ses tailles d'échantillon, puis avec une sélection ses modes et ce qui l'étend (PhotoCraft #11783)
std::vector<MainWindow::ContextItem> MainWindow::wandContextItems()
{
    std::vector<ContextItem> v;
    const auto cmd = [&](const char* id, const QString& label = QString()) { v.push_back({QLatin1String(id), label}); };
    const auto sep = [&] { v.push_back({}); };
    for (const auto& [label, size] : sampleSizes())
        v.push_back({QString(), label, [this, size] {
                         tools_.wand.sampleSize = size;
                         optionsBar_->refresh();
                     }, true, tools_.wand.sampleSize == size});
    sep();
    const Session* s = currentSession();
    if (!s || !s->doc().hasSelection()) {
        cmd("select.all");
        sep();
        cmd("select.colorRange");
        cmd("select.loadSelection");
        return v;
    }
    for (const auto& [label, op] : {std::pair{tr("Ajouter à la sélection"), img::Mask::Op::Add}, std::pair{tr("Soustraire de la sélection"), img::Mask::Op::Subtract},
                                    std::pair{tr("Intersection avec la sélection"), img::Mask::Op::Intersect}})
        v.push_back({QString(), label, [this, op] {
                         tools_.selectionOp = op;
                         optionsBar_->refresh();
                     }});
    sep();
    cmd("select.grow");
    cmd("select.similar");
    sep();
    cmd("select.deselect");
    cmd("select.inverse", tr("Sélectionner l'inverse"));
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
    sep();
    cmd("filter.lastFilter", lastFilter_ ? lastFilter_->name : QString());
    cmd("edit.fade");
    return v;
}

std::vector<std::pair<QString, int>> MainWindow::sampleSizes()
{
    return {{tr("Échantillon ponctuel"), 1}, {tr("Moyenne 3 × 3"), 3},    {tr("Moyenne 5 × 5"), 5},     {tr("Moyenne 11 × 11"), 11},
            {tr("Moyenne 31 × 31"), 31},     {tr("Moyenne 51 × 51"), 51}, {tr("Moyenne 101 × 101"), 101}};
}

// La couleur copiée est celle de l'image sous le clic droit, tous calques, à la taille de l'échantillon (PhotoCraft #11747)
double MainWindow::shownZoom() const
{
    const CanvasWidget* c = currentCanvas();
    return c ? c->shownZoom() : 0;
}

std::vector<MainWindow::ContextItem> MainWindow::eyedropperItems(QPoint docPixel)
{
    std::vector<ContextItem> v;
    for (const auto& [label, size] : sampleSizes())
        v.push_back({QString(), label, [this, size] {
                         tools_.eyedropperSize = size;
                         optionsBar_->refresh();
                         updateInfo();
                     }, true, tools_.eyedropperSize == size});
    v.push_back({});
    const Session* s = currentSession();
    const auto color = s ? s->pickColor(docPixel, {tools_.eyedropperSize, shownZoom()}) : std::nullopt;
    const QString code = color ? color->name() : QString();
    v.push_back({QString(), tr("Copier la couleur en HTML"), [code] { QApplication::clipboard()->setText(QStringLiteral("color=\"%1\"").arg(code)); }, color.has_value()});
    v.push_back({QString(), tr("Copier le code hexadécimal de la couleur"), [code] { QApplication::clipboard()->setText(code.mid(1)); }, color.has_value()});
    return v;
}

// Menu du clic droit sur l'onglet d'un document (Photoshop)
std::vector<MainWindow::ContextItem> MainWindow::tabContextItems(QWidget* front, bool floating)
{
    updateActions();
    std::vector<ContextItem> v;
    const auto cmd = [&](const char* id, const QString& label = QString()) { v.push_back({QLatin1String(id), label}); };
    cmd("file.close");
    v.push_back({QStringLiteral("file.closeAll"), QString(), [this] { closeAll(true); }});
    v.push_back({QStringLiteral("file.closeOthers"), QString(), [this] { closeOthers(true); }});
    v.push_back({});
    cmd("window.arrange.floatInWindow", tr("Déplacer vers une nouvelle fenêtre"));
    const QString consolidate = QStringLiteral("window.arrange.consolidateAllToTabs");
    if (!front) front = area_->frontTab();
    v.push_back({consolidate, QString(), [this, consolidate, floating, front = QPointer<QWidget>(front), here = QPointer<QWidget>(currentCanvas())] {
                     if (floating && here && area_->gatherInto(here, front)) return;
                     if (front) tabs_->setCurrentIndex(area_->indexOf(front));
                     commands_[consolidate]->trigger();
                 }, tabs_->count() > 1 && (area_->frameCount() > 1 || area_->floatingCount() > 0)}); // rien à regrouper sinon (PhotoCraft #27789)
    v.push_back({});
    cmd("file.new", tr("Nouveau document"));
    cmd("file.open", tr("Ouvrir un document"));
    CanvasWidget* c = currentCanvas();
    const QString path = c ? c->session()->path() : QString();
    v.push_back({QString(), tr("Afficher dans le gestionnaire de fichiers"),
                 [path] { QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath())); }, !path.isEmpty()});
    return v;
}

// Menu du clic droit sur la barre de titre d'une fenêtre flottante (PhotoCraft #27778). Un document fermé pendant que le menu est
// ouvert n'a plus de commande, et une autre fenêtre ne la reçoit pas à sa place.
std::vector<MainWindow::ContextItem> MainWindow::titleBarItems()
{
    updateActions();
    std::vector<ContextItem> v;
    for (const char* id : {"image.duplicate", "image.imageSize", "image.canvasSize", "", "file.fileInfo", "", "file.print"}) {
        QAction* a = commands_.value(QLatin1String(id));
        if (!a) v.push_back({});
        else v.push_back({QLatin1String(id), QString(), [this, a, view = QPointer<QWidget>(currentCanvas())] {
                              if (view && view == currentCanvas()) a->trigger();
                          }, a->isEnabled()});
    }
    return v;
}

std::vector<MainWindow::ContextItem> MainWindow::emptyTabBarItems()
{
    std::vector<ContextItem> v = tabContextItems();
    const auto reveal = std::ranges::find(v, tr("Afficher dans le gestionnaire de fichiers"), &ContextItem::label);
    if (reveal != v.end()) v.erase(reveal);
    std::erase_if(v, [](const ContextItem& item) { return item.id == QLatin1String("window.arrange.floatInWindow"); });
    return v;
}

void MainWindow::emptyTabBarMenu(QPoint globalPos)
{
    if (tabs_->count() > 0) execContextMenu(emptyTabBarItems(), globalPos);
}

// ---------------------------------------------------------------- menu des panneaux

// Un panneau seul dans une fenêtre flottante garde sa rangée d'onglet : ADS la cache, sauf sous Wayland, et avec elle le menu
// du panneau, Réduire et Réduire en icônes
class FloatingTabRow final : public QObject {
public:
    FloatingTabRow(ads::CDockAreaWidget* area, std::function<bool(ads::CDockWidget*)> icons) : QObject(area->titleBar()), area_(area), icons_(std::move(icons))
    {
        area->titleBar()->installEventFilter(this);
        later();
    }

protected:
    bool eventFilter(QObject* watched, QEvent* e) override
    {
        if (watched == parent() && e->type() == QEvent::HideToParent) later();
        return false;
    }

private:
    void later()
    {
        QTimer::singleShot(0, this, [this] {
            ads::CDockWidget* front = area_->currentDockWidget();
            if (front && !icons_(front) && area_->titleBar()->isHidden() && area_->dockContainer() && area_->dockContainer()->isFloating())
                area_->titleBar()->show();
        });
    }
    ads::CDockAreaWidget* area_;
    std::function<bool(ads::CDockWidget*)> icons_;
};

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
    new FloatingTabRow(area, [this, sync](ads::CDockWidget* d) {
        sync(); // le premier panneau de la zone arrive sans currentChanged
        return isIconsDock(d);
    });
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
    // Pendant un recadrage, les rangées de l'aperçu n'ont rien d'autre (PhotoCraft #17661)
    if (panel->objectName() == QLatin1String("layers") && layersPanel_->cropPreview()) return;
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
    if (panel->objectName() == QLatin1String("character") || (panel->objectName() == QLatin1String("properties") && propertiesPanel_->hasAdjustmentMenu())) {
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
        QAction* reduce = menu.addAction(tr("Réduire"), this, [this, area = QPointer(area)](bool on) { if (area) reduceGroup(area, on); });
        reduce->setCheckable(true);
        reduce->setChecked(area->property("reducedFrom").isValid());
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

std::vector<MainWindow::ContextItem> MainWindow::bareLayerItems(const img::Document& d, int layer)
{
    if (layer < 0 || layer >= d.layerCount() || d.layer(layer).group) return {};
    const img::ColorMode mode = d.color.format.mode;
    const bool background = d.layer(layer).background, exports = mode == img::ColorMode::Indexed || mode == img::ColorMode::Bitmap;
    if (mode == img::ColorMode::Indexed ? background : !background || (mode != img::ColorMode::Bitmap && mode != img::ColorMode::Multichannel)) return {};
    std::vector<ContextItem> v;
    if (exports) v = {{QStringLiteral("layer.quickExportAsPng")}, {QStringLiteral("layer.exportAs")}, {}};
    v.push_back({QStringLiteral("layer.new.artboardFromLayers")});
    return v;
}

std::vector<MainWindow::ContextItem> MainWindow::simplifiedLayerItems(int layer)
{
    CanvasWidget* canvas = currentCanvas();
    if (!canvas || !prefs_.simplifiedLayerMenus) return {};
    const img::Document& d = canvas->session()->doc();
    if (layer < 0 || layer >= d.layerCount() || d.color.format.mode == img::ColorMode::Indexed) return {};
    const img::Layer& l = d.layer(layer);
    const bool pixels = !l.background && !l.group && !l.isAdjustment() && !l.filterLayer && !l.fill && !l.text && !l.shape && !l.smart && !img::isVideo(l);
    if (!pixels || img::psd::cachedSmartSource(l) != img::psd::SmartSource::None || l.mask || l.vmask || (l.style && !l.style->items.empty()) || l.link) return {};
    std::vector<ContextItem> v;
    const auto rows = [&v](std::initializer_list<ContextItem> items) {
        if (!v.empty()) v.push_back({});
        v.insert(v.end(), items);
    };
    rows({{QStringLiteral("layer.new.layer")}, {QStringLiteral("layer.new.group")}, {QStringLiteral("layer.duplicate"), tr("Dupliquer le calque…")},
          {QStringLiteral("layer.delete"), tr("Supprimer le calque")}});
    rows({{QStringLiteral("layer.quickExportAsPng")}, {QStringLiteral("layer.exportAs")}});
    rows({{QStringLiteral("layer.mergeLayers")}, {QStringLiteral("layer.mergeVisible")}, {QStringLiteral("layer.flattenImage")}});
    rows({{QStringLiteral("layer.lockLayers")}, {QStringLiteral("layer.renameLayer")}, {QStringLiteral("layer.hideLayers")}});
    rows({{QStringLiteral("layer.layerStyle.blendingOptions")}, {QStringLiteral("layer.blendIntoScene")}});
    rows({{QStringLiteral("layer.new.groupFromLayers")}, {QStringLiteral("layer.new.frameFromLayers")}});
    rows({{QStringLiteral("layer.new.artboard")}, {QStringLiteral("layer.new.artboardFromLayers")}});
    rows({{QStringLiteral("layer.smartObjects.convertToSmartObject")}, {QStringLiteral("layer.maskAllObjects")}});
    rows({{QStringLiteral("layer.createClippingMask")}}); // son texte dit Créer ou Annuler
    rows({{QStringLiteral("layer.copyCSS")}, {QStringLiteral("layer.copySvg")}});
    return v;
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
    if (!multi && l) {
        // Le menu du panneau ne se réduit que pour le calque d'index (PhotoCraft)
        if (d.color.format.mode == img::ColorMode::Indexed)
            if (auto items = bareLayerItems(d, i); !items.empty()) return items;
        if (auto items = simplifiedLayerItems(i); !items.empty()) return items;
    }
    const auto cmd = [&](const char* id, const QString& label = QString()) { v.push_back({QLatin1String(id), label}); };
    const auto sep = [&] { v.push_back({}); };
    if (l && l->background) {
        cmd("layer.new.layerFromBackground");
        sep();
    }
    cmd("layer.new.layer");
    cmd("layer.new.group");
    cmd("layer.duplicate", multi ? tr("Dupliquer les calques…") : QString());
    // Entrées du menu Calque absentes, et non grisées, là où elles ne servent pas (PhotoCraft #31439)
    const bool none = d.selectedLayers().empty();
    const bool plainGroup = l && l->group && !l->artboard && !l->frame;
    const auto offers = [&](std::string_view id) {
        const QAction* a = commands_.value(QLatin1String(id.data(), static_cast<qsizetype>(id.size())));
        if (!a || !a->isEnabled()) return false;
        if (id == "layer.new.frameFromLayers" && !commands_.value(QStringLiteral("layer.new.groupFromLayers"))->isEnabled()) return false;
        if (id == "layer.delete.hiddenLayers") return true;
        if (none || !l) return false;
        const bool css = id == "layer.copyCSS" || id == "layer.copySvg";
        if (multi) return id != "layer.maskAllObjects" && id != "layer.layerStyle.blendingOptions" && id != "layer.layerStyle.copyLayerStyle" && !css;
        const bool adjusts = l->adjustment || l->filterLayer;
        if (id == "layer.new.frameFromLayers") return !plainGroup && !adjusts && !l->text && !l->shape;
        if (id == "layer.maskAllObjects") return adjusts || (!l->group && !l->fill && !l->text && !l->shape);
        if (id == "layer.rasterize.layerStyle") return !plainGroup;
        if (css) return !adjusts && (!plainGroup || (l->visible && d.subtreeStart(i) < i)); // un groupe vide ou masqué n'a rien à copier
        if (id == "layer.delete" || id == "layer.layerStyle.blendingOptions" || id == "layer.smartObjects.convertToSmartObject") return !(l->locks & img::LockAll);
        return true;
    };
    const auto offer = [&](std::initializer_list<const char*> ids) {
        const size_t before = v.size();
        for (const char* id : ids)
            if (offers(id)) cmd(id);
        return v.size() > before;
    };
    if (offers("layer.delete")) cmd("layer.delete", multi ? tr("Supprimer les calques") : plainGroup ? tr("Supprimer le groupe") : tr("Supprimer le calque"));
    if (offers("layer.delete.hiddenLayers")) cmd("layer.delete.hiddenLayers", tr("Supprimer les calques masqués"));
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
    bool look = offer({"layer.layerStyle.blendingOptions"});
    // Fondre dans la scène : un seul calque de pixels ou objet dynamique, hors arrière-plan
    if (l && !multi && !l->background && !l->group && !l->adjustment && !l->filterLayer && !l->fill && !l->text && !l->shape) {
        cmd("layer.blendIntoScene");
        look = true;
    }
    if (look) sep();
    cmd("layer.new.artboard");
    offer({"layer.new.artboardFromLayers", "layer.new.frameFromLayers"});
    for (const std::initializer_list<const char*> block :
         {std::initializer_list<const char*>{"layer.smartObjects.convertToSmartObject", "layer.maskAllObjects"},
          std::initializer_list<const char*>{"layer.layerStyle.copyLayerStyle", "layer.layerStyle.clear"},
          std::initializer_list<const char*>{"layer.rasterize.layerStyle"},
          std::initializer_list<const char*>{"layer.copyCSS", "layer.copySvg"}}) {
        sep();
        if (!offer(block)) v.pop_back();
    }
    return v;
}

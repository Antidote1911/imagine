// Aperçu du prochain clic sous la pointe (Préférences › Curseurs). La vue garde une copie du document (tuiles partagées), la
// donne à un autre fil avec ce que beginPaint poserait, et montre les tuiles obtenues à la place des siennes. Le document,
// l'historique et la pyramide n'en savent rien ; le pointeur n'attend jamais.
#include "canvaswidget.h"

#include "blendcombo.h"
#include "brushpreview.h"
#include "core/colormanage.h"
#include "core/nativepixels.h"
#include "core/parallel.h"
#include "session.h"
#include "toolstate.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QRandomGenerator>
#include <QScopedValueRollback>
#include <QThreadPool>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <new>

namespace {
constexpr double kSlowMs = 16; // au-delà, l'aperçu ne suit plus le pointeur : il attend sa pause
constexpr int kPauseMs = 90;
constexpr int kEveryMs = 8; // pas plus d'un départ par image de l'écran

struct Key {
    PaintPlan plan;
    brushpreview::Target target;
    QPointF at;
    uint64_t document = 0, tiles = 0;
    int level = 0;
    img::Rect visible;
    bool same(const Key& o) const
    {
        return at == o.at && document == o.document && tiles == o.tiles && level == o.level && visible == o.visible && target == o.target && plan.same(o.plan);
    }
};
} // namespace

struct CanvasWidget::BrushPreview {
    explicit BrushPreview(CanvasWidget* view)
    {
        pool.setMaxThreadCount(1); // un aperçu à la fois, le dernier demandé
        for (QTimer* t : {&pause, &soon}) {
            t->setSingleShot(true);
            QObject::connect(t, &QTimer::timeout, view, [view] { view->syncBrushPreview(false); });
        }
    }
    ~BrushPreview()
    {
        drop();
        pool.waitForDone();
    }
    void drop()
    {
        if (running) running->store(true);
        asked.reset();
    }

    QThreadPool pool;
    QTimer pause, soon;
    std::shared_ptr<const img::Document> document; // la copie, et l'état de la session qu'elle montre
    uint64_t documentChanges = 0;
    std::shared_ptr<std::atomic<bool>> running; // le calcul en cours, à mettre à true pour l'abandonner
    std::optional<Key> asked;                   // le dernier calcul demandé, fini ou non
    bool again = false, movedSince = false;     // à refaire dès que le calcul en cours finit
    std::shared_ptr<const brushpreview::Result> shown;
    double cost = 0; // d'un calcul, en ms ; un seul départ lent ne suffit pas à l'arrêter
    QElapsedTimer started;
    int runs = 0;
    bool held = false; // un appui : rien jusqu'au prochain mouvement
    Qt::KeyboardModifiers mods;
    std::optional<quint64> seed;
    std::shared_ptr<const img::Pattern> pattern;
    const void* patternPixels = nullptr; // de l'original
    QString sourceKey;
    std::shared_ptr<LazySource> source;
    // Pinceau de réglage : le document avec le calque que l'appui créera, refait quand le document ou le réglage change
    std::shared_ptr<const img::Document> prepared, preparedFrom;
    int preparedEntry = -1;
    int grain = 0; // la graine de son calque Grain, que l'appui reprend
};

CanvasWidget::BrushPreview& CanvasWidget::brushPreview()
{
    if (!brushPreview_) brushPreview_ = std::make_shared<BrushPreview>(this);
    return *brushPreview_;
}

quint64 CanvasWidget::previewSeed(bool take)
{
    if (!brushPreview_) return QRandomGenerator::global()->generate64();
    std::optional<quint64>& seed = brushPreview_->seed;
    if (!seed) seed = QRandomGenerator::global()->generate64();
    return take ? *std::exchange(seed, std::nullopt) : *seed;
}

std::shared_ptr<const img::Pattern> CanvasWidget::previewPattern(const img::Pattern& pattern)
{
    BrushPreview& p = brushPreview();
    // Le contenu d'un grand motif ne se compare pas à chaque mouvement : son adresse suffit
    constexpr size_t kCompared = 1 << 18;
    const bool same = p.pattern && p.patternPixels == pattern.rgba.data() && p.pattern->width == pattern.width && p.pattern->height == pattern.height && p.pattern->name == pattern.name &&
                      p.pattern->id == pattern.id && p.pattern->exact == pattern.exact && p.pattern->table == pattern.table &&
                      (pattern.rgba.size() > kCompared || p.pattern->rgba == pattern.rgba);
    if (!same) {
        p.pattern = std::make_shared<const img::Pattern>(pattern);
        p.patternPixels = pattern.rgba.data();
        p.sourceKey.clear();
    }
    return p.pattern;
}

std::shared_ptr<LazySource> CanvasWidget::previewSource(const QString& key, std::function<img::PixelSource()> make)
{
    BrushPreview& p = brushPreview();
    if (!p.source || p.sourceKey != key) {
        p.source = std::make_shared<LazySource>(std::move(make));
        p.sourceKey = key;
    }
    return p.source;
}

// Un clic ici, maintenant, peindrait-il ? Tout ce qui ne dépend pas de la cible
bool CanvasWidget::brushPreviewWanted() const
{
    if (!extras_.prefs.brushResultPreview || !hover_ || !isVisible() || drag_ != Drag::None || spaceDown_ || penDown_ || text_ || editBox_ || camBox_ || birdsEye_ || !tools_->painting()) return false;
    const Tool t = tools_->tool;
    if (t == Tool::Remove) return false; // son résultat dépend du geste entier et d'un long calcul
    if (t == Tool::AdjustmentBrush && tools_->adjustmentBrush.chooseObject) return false; // le clic cherche un objet
    if (isTransforming() || session_->showsLive() || session_->previewing() || session_->layerDropPreview() || frameDrag_.shown || familyPreview_.shown || maskedPreview_.shown ||
        clippingPreview_ != img::ClippingPreview::None || session_->activeLayerOnly() || pictureLate())
        return false;
    if (QApplication::activeModalWidget() || QApplication::activePopupWidget()) return false;
    const Qt::KeyboardModifiers mods = brushPreview_ ? brushPreview_->mods : mods_;
    if (mods & Qt::ControlModifier) return false; // Déplacement, repères ou réglage de la forme
    // Alt prélève une couleur ou un point source ; il change la gomme, la Forme d'historique et les retouches
    if ((mods & Qt::AltModifier) && !(t == Tool::Eraser || t == Tool::HistoryBrush || (tools_->retouching() && t != Tool::ColorReplacement))) return false;
    return !rulerAt(lastPos_) && showsBrush();
}

bool CanvasWidget::lineWaits() const
{
    const Qt::KeyboardModifiers mods = brushPreview_ ? brushPreview_->mods : mods_;
    return (mods & Qt::ShiftModifier) && !(mods & Qt::AltModifier) && tools_->tool != Tool::ArtHistoryBrush && strokeContinues();
}

int CanvasWidget::takePreviewGrain() { return brushPreview_ ? std::exchange(brushPreview_->grain, 0) : 0; }

// Ce que fait adjustmentBrushPrepare, sur une copie
std::optional<PaintPlan> CanvasWidget::previewAdjustment(const img::Document& doc, brushpreview::Target& target)
{
    BrushPreview& p = brushPreview();
    const auto& ab = tools_->adjustmentBrush;
    const img::PixelFormat format = doc.color.format;
    const img::Layer* active = doc.activeLayer();
    if (target.channel >= 0 || format.mode == img::ColorMode::Indexed) return {};
    const auto& entries = adjustmentBrushEntries();
    int entry = ab.entry; // la liste suit le calque actif (followAdjustmentLayer)
    if (active && active->adjustment && ab.followed != active->uid)
        if (const int own = adjustmentBrushEntryOf(active->adjustment->kind); own >= 0) entry = own;
    if (entry >= 0 && entry < static_cast<int>(entries.size()) && adjustmentBrushUnavailable(entries[static_cast<size_t>(entry)], format)) return {};
    entry = adjustmentBrushEntryIn(entry, format);
    if (entry < 0 || entry >= static_cast<int>(entries.size()) || !entries[static_cast<size_t>(entry)].kind) return {};
    const AdjustmentBrushEntry& e = entries[static_cast<size_t>(entry)];
    if (adjustmentBrushNeedsMask(e, active)) return {};
    const bool paints = adjustmentBrushPaints(e, active);
    target.mask = true;
    target.allColors = true;
    const img::Document* on = &doc;
    if (!paints || doc.chosenMask()->dynamic) {
        if (!p.prepared || p.preparedFrom != p.document || p.preparedEntry != entry) {
            auto made = std::make_shared<img::Document>(doc);
            img::Layer& l = made->layer(made->addLayer(std::string()));
            img::Adjustment adjustment = adjustmentBrushLayer(e, format);
            if (adjustment.kind == img::Adjustment::Kind::Grain && !adjustment.grainSeed) {
                adjustment.grainSeed = p.grain;
                img::assignGrainSeed(adjustment);
                p.grain = adjustment.grainSeed;
            }
            l.adjustment = std::make_shared<const img::Adjustment>(std::move(adjustment));
            l.mask = made->hasSelection() ? img::maskFromSelection(made->selection(), true) : img::LayerMask(0);
            made->clearSelection();
            p.prepared = std::move(made);
            p.preparedFrom = p.document;
            p.preparedEntry = entry;
        }
        target.prepared = p.prepared;
        if (doc.hasSelection()) target.preparedArea = doc.bounds(); // elle devient le masque
        on = p.prepared.get();
    }
    if (!on->shown(on->active()) || (on->activeLayer()->allLocks() & img::LockAll)) return {};
    const bool own = paints && ab.ownColor;
    const auto gray = [&](const QColor& c) { return img::ToolColor(session_->targetGray(static_cast<const img::Rgba8&>(toToolColor(c)))); };
    PaintPlan plan;
    plan.color = gray(own ? tools_->foreground : ab.subtract ? QColor(Qt::black) : QColor(Qt::white));
    plan.brush = tools_->strokeBrush();
    plan.brush.mode = img::BlendMode::Normal;
    plan.brush.seed = previewSeed(false);
    plan.brush.background = gray(own ? tools_->background : ab.subtract ? QColor(Qt::white) : QColor(Qt::black));
    return plan;
}

// Les refus de pointerPress et de beginPaint, sans leurs messages. doc : la copie du document
std::optional<PaintPlan> CanvasWidget::previewPlan(const img::Document& doc, QPointF at, brushpreview::Target& target)
{
    const Tool tool = tools_->tool;
    const bool gray = session_->grayTarget();
    static const img::Layer none;
    const img::Layer* layer = doc.activeLayer();
    target.channel = session_->alphaTarget();
    target.mask = target.channel < 0 && session_->editingMask();
    target.colors = session_->colorTarget();
    target.allColors = session_->allColorsTargeted();
    if (tool == Tool::AdjustmentBrush) return previewAdjustment(doc, target);
    if (!layer && target.channel >= 0) layer = &none;
    if (!layer || (!gray && !layer->hasPixels())) return {};
    if (!gray && !formatRefusal(tool, doc.color.format).isEmpty() && !(tool == Tool::PatternStamp && ownPalette())) return {};
    const bool filterMask = session_->editingFilterMask();
    if ((tool == Tool::Brush || tool == Tool::Eraser) && target.channel < 0 && !filterMask && doc.selectedLayers().size() > 1) return {};
    // La Gomme se contente de l'œil du calque sur le masque d'un groupe et sur un masque filtrant, comme pointerPress
    const bool ownEye = tool == Tool::Eraser && !takesHistory(brushPreview().mods, false) && layer->visible && (filterMask || (layer->group && target.mask));
    if (target.channel < 0 && !ownEye && !doc.shown(doc.active())) return {};
    if (session_->targetLocked()) return {};
    if (tool == Tool::Brush && !gray && (layer->text || layer->smart)) return {}; // un calque de plus, ou une question
    img::Plane destination;
    if (target.channel >= 0) {
        destination = doc.channels[static_cast<size_t>(target.channel)].plane;
        destination.pixels.setColor(img::coverageColor(doc.color.format.sample));
    } else if (filterMask) {
        const Session::FilterMaskFilters filters = session_->filterMaskFilters();
        if (!filters.render) return {};
        auto mask = std::make_shared<const img::LayerMask>(*session_->filterMaskPainted());
        destination = *mask;
        target.mask = false;
        target.allColors = true;
        target.filterMask = std::move(mask);
        target.filters = filters.render;
        target.ready = filters.ready;
    } else if (target.mask) {
        if (!layer->mask) return {};
        destination = *doc.chosenMask();
    } else {
        destination = *layer;
    }
    const Qt::KeyboardModifiers mods = brushPreview().mods;
    if (tool == Tool::ColorReplacement && (gray || !target.allColors)) return {};
    if (tools_->retouching()) {
        PaintPlan plan = retouchPlan(*layer, mods);
        plan.unlocks = tool == Tool::BackgroundEraser;
        if (plan.unlocks && (gray || (session_->doc().color.format.mode == img::ColorMode::Rgb && !target.allColors))) return {};
        return plan;
    }
    if (tool == Tool::SpotHealing) {
        const SpotHealSettings& sh = tools_->spotHeal;
        PaintPlan plan;
        plan.kind = PaintPlan::Kind::Spot;
        plan.brush = sh.brush;
        plan.brush.mode = img::BlendMode::Normal;
        plan.color = img::Rgba8{255, 255, 255, 255};
        plan.keepAlpha = !gray && layer->transparencyLocked();
        plan.seesAll = sh.allLayers;
        plan.spot = sh.type;
        plan.healMode = usableMode(sh.brush.mode, session_->targetHasTransparency(), !gray);
        plan.healReplace = sh.replace;
        return plan;
    }
    if (tool == Tool::MixerBrush) {
        PaintPlan plan;
        plan.kind = PaintPlan::Kind::Mixer;
        plan.brush = tools_->mixerBrush;
        plan.brush.seed = previewSeed(false);
        plan.keepAlpha = !gray && layer->transparencyLocked();
        plan.seesAll = tools_->mixerSampleAll;
        plan.mixer = tools_->mixer;
        plan.mixerState = tools_->mixerState;
        plan.mixerState.beginStroke(session_->mixerColor(toToolColor(tools_->foreground)));
        return plan;
    }
    if (tool == Tool::ArtHistoryBrush) {
        std::optional<HistoryInk> ink = historyInk(*layer, true, false, true);
        if (!ink) return {};
        const img::History& h = session_->history();
        PaintPlan plan;
        plan.kind = PaintPlan::Kind::Art;
        plan.brush.size = tools_->artHistoryBrush.size;
        plan.keepAlpha = !gray && layer->transparencyLocked();
        plan.art = artSettings();
        plan.art.seed = static_cast<uint32_t>(previewSeed(false)); // ceux que posera le clic
        plan.artSource = std::make_shared<const img::Plane>(std::move(ink->snap));
        plan.sourceKey = QStringLiteral("%1/%2/%3").arg(h.sourceStateIndex()).arg(h.sourceSnapshotIndex()).arg(session_->changes());
        return plan;
    }
    if (tool == Tool::CloneStamp || tool == Tool::Healing) return clonePlan(*layer, destination, at, true);
    std::optional<HistoryInk> ink;
    if (takesHistory(mods, false)) {
        ink = historyInk(*layer, false, tool == Tool::Eraser, true);
        if (!ink) return {};
    }
    PaintPlan plan = strokePlan(*layer, destination, at, false, ink ? ink->source : img::PixelSource{}, previewSeed(false), true);
    if (ink) {
        const img::History& h = session_->history();
        plan.indexed = ink->indexed;
        plan.sourceKey = QStringLiteral("%1/%2/%3").arg(h.sourceStateIndex()).arg(h.sourceSnapshotIndex()).arg(session_->changes());
    }
    return plan;
}

std::shared_ptr<const brushpreview::Result> CanvasWidget::shownBrushPreview(int level) const
{
    if (!brushPreview_ || drag_ != Drag::None || !brushPreview_->shown || brushPreview_->shown->level != level) return nullptr;
    return brushPreview_->shown;
}

bool CanvasWidget::brushResultShown() const
{
    return brushPreview_ && brushPreview_->shown && !brushPreview_->running && !brushPreview_->pause.isActive() && !brushPreview_->soon.isActive();
}

int CanvasWidget::brushResultRuns() const { return brushPreview_ ? brushPreview_->runs : 0; }

void CanvasWidget::updateShown(const img::Rect& r)
{
    if (r.empty()) return;
    if (patternPreview_) return update();
    update(QRectF(fromDoc(QPointF(r.x, r.y)), QSizeF(r.w * zoom_, r.h * zoom_)).toAlignedRect().adjusted(-2, -2, 2, 2));
}

void CanvasWidget::hideBrushPreview()
{
    if (!brushPreview_) return;
    BrushPreview& p = *brushPreview_;
    p.drop();
    p.again = p.movedSince = false;
    p.pause.stop();
    p.soon.stop();
    if (const auto was = std::exchange(p.shown, nullptr); was && !was->tiles.empty()) updateShown(was->repainted);
}

void CanvasWidget::holdBrushPreview()
{
    if (!brushPreview_) return;
    hideBrushPreview();
    brushPreview_->held = true;
    brushPreview_->document.reset(); // le trait n'a pas à partager ses tuiles
    brushPreview_->sourceKey.clear();
    brushPreview_->source.reset();
    brushPreview_->prepared.reset();
    brushPreview_->preparedFrom.reset();
}

void CanvasWidget::followBrushPreview(QEvent* e)
{
    if (!extras_.prefs.brushResultPreview || !tools_->painting()) return;
    switch (e->type()) {
    case QEvent::Enter: brushPreview().mods = static_cast<QEnterEvent*>(e)->modifiers(); return; // l'image se redessine
    case QEvent::Hide: holdBrushPreview(); return;
    case QEvent::FocusOut:
    case QEvent::WindowDeactivate: brushPreview().mods = {}; break; // le relâchement de la touche n'arrivera pas
    case QEvent::KeyPress:
    case QEvent::KeyRelease:
    case QEvent::ShortcutOverride: {
        const auto* k = static_cast<QKeyEvent*>(e);
        const Qt::KeyboardModifier own = k->key() == Qt::Key_Alt ? Qt::AltModifier : k->key() == Qt::Key_Control ? Qt::ControlModifier : k->key() == Qt::Key_Shift ? Qt::ShiftModifier : Qt::NoModifier;
        Qt::KeyboardModifiers mods = k->modifiers();
        if (own != Qt::NoModifier) mods.setFlag(own, e->type() != QEvent::KeyRelease);
        brushPreview().mods = mods;
        break;
    }
    case QEvent::FocusIn:
    case QEvent::WindowActivate: break;
    default: return;
    }
    // Une fois l'événement traité : un raccourci a pu changer l'outil, sa taille ou sa couleur, une boîte s'ouvrir
    QMetaObject::invokeMethod(this, [this] { syncBrushPreview(false); }, Qt::QueuedConnection);
}

void CanvasWidget::syncBrushPreview(bool moved)
{
    if (!brushPreview_ && (!extras_.prefs.brushResultPreview || !tools_->painting())) return;
    BrushPreview& p = brushPreview();
    if (moved) {
        p.mods = mods_;
        p.held = false;
    }
    if (!brushPreviewWanted()) return hideBrushPreview();
    if (p.held) return;
    if (moved && p.cost > kSlowMs) { // trop long pour suivre : l'image d'abord, puis l'aperçu à la pause
        hideBrushPreview();
        p.pause.start(kPauseMs);
        return;
    }
    if (p.pause.isActive()) return;
    if (p.running) {
        p.again = true;
        p.movedSince = p.movedSince || moved;
        return;
    }
    if (p.started.isValid() && p.started.elapsed() < kEveryMs) {
        if (!p.soon.isActive()) p.soon.start(static_cast<int>(kEveryMs - p.started.elapsed()));
        return;
    }
    startBrushPreview();
}

void CanvasWidget::startBrushPreview()
{
    BrushPreview& p = brushPreview();
    const uint64_t changes = session_->changes();
    if (!p.document || p.documentChanges != changes) {
        p.document = std::make_shared<const img::Document>(session_->doc());
        p.documentChanges = changes;
    }
    Key key;
    key.at = toDoc(lastPos_);
    const std::optional<StrokePoint> from = lineWaits() ? lineStart() : std::nullopt;
    std::optional<PaintPlan> plan;
    {
        const QScopedValueRollback<bool> connecting(connecting_, from.has_value());
        plan = previewPlan(*p.document, from ? from->at : key.at, key.target);
    }
    if (!plan) return hideBrushPreview();
    if (from) plan->from = PaintPlan::From{static_cast<float>(from->at.x()), static_cast<float>(from->at.y()), static_cast<float>(from->pressure)};
    key.plan = std::move(*plan);
    key.document = changes;
    key.tiles = pyramid_.stamp();
    key.level = pyramid_.levelFor(zoom_ * devicePixelRatioF());
    const img::Rect extent = pyramid_.extent(key.level);
    if (patternPreview_) {
        key.visible = extent;
    } else {
        const img::Rect r = seen();
        const int x = (r.x >> key.level) - 2, y = (r.y >> key.level) - 2; // autour, pour l'interpolation
        key.visible = img::Rect{x, y, (r.right() >> key.level) + 3 - x, (r.bottom() >> key.level) + 3 - y}.intersected(extent);
    }
    if (p.asked && p.asked->same(key)) return;

    auto job = std::make_shared<brushpreview::Job>();
    job->document = p.document;
    job->plan = key.plan;
    job->target = key.target;
    job->x = static_cast<float>(key.at.x());
    job->y = static_cast<float>(key.at.y());
    job->pose = pose_;
    job->look = pyramid_.look();
    job->level = key.level;
    job->visible = key.visible;
    for (int ty = key.visible.y / img::kTile; ty * img::kTile < key.visible.bottom(); ++ty)
        for (int tx = key.visible.x / img::kTile; tx * img::kTile < key.visible.right(); ++tx)
            if (const img::Pyramid::Slot* slot = pyramid_.slot(key.level, tx, ty)) job->base.emplace(img::tileKey(tx, ty), *slot);
    p.asked = std::move(key);
    p.running = std::make_shared<std::atomic<bool>>(false);
    p.started.start();
    ++p.runs;
    p.pool.start(img::withColorSettings([this, job = std::move(job), cancel = p.running]() mutable {
        QElapsedTimer clock;
        clock.start();
        std::shared_ptr<const brushpreview::Result> result;
        try {
            const img::CancelScope scope(cancel.get());
            result = brushpreview::run(*job);
        } catch (const img::Cancelled&) {
        } catch (const std::bad_alloc&) { // sans aperçu, rien ne manque
        }
        const double ms = static_cast<double>(clock.nsecsElapsed()) / 1e6;
        // Le travail revient avec son résultat : ses tuiles se rendent dans le fil de la vue, qui réutilise les siennes
        QMetaObject::invokeMethod(this, [this, job = std::move(job), cancel, result = std::move(result), ms] { brushPreviewDone(cancel->load() ? nullptr : result, ms); }, Qt::QueuedConnection);
    }));
}

void CanvasWidget::brushPreviewDone(const std::shared_ptr<const brushpreview::Result>& result, double ms)
{
    BrushPreview& p = brushPreview();
    p.running.reset();
    const bool again = std::exchange(p.again, false), moved = std::exchange(p.movedSince, false);
    if (result) {
        p.cost = ms < p.cost ? ms : (p.cost + ms) / 2;
        const auto was = std::exchange(p.shown, result);
        if (was && !was->tiles.empty()) updateShown(was->repainted);
        if (!result->tiles.empty()) updateShown(result->repainted);
    }
    if (again) syncBrushPreview(moved);
}

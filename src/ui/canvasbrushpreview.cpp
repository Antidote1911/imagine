// Aperçu du prochain clic sous la pointe (Préférences › Curseurs). La vue garde une copie du document (tuiles partagées), la
// donne à un autre fil avec ce que beginPaint poserait, et montre les tuiles obtenues à la place des siennes. Le document,
// l'historique et la pyramide n'en savent rien ; le pointeur n'attend jamais.
#include "canvaswidget.h"

#include "brushpreview.h"
#include "core/nativepixels.h"
#include "core/parallel.h"
#include "session.h"
#include "toolstate.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QRandomGenerator>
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
    // Leur résultat dépend du geste entier ou d'un long calcul, ou l'appui change le document
    if (t == Tool::SpotHealing || t == Tool::Remove || t == Tool::MixerBrush || t == Tool::ArtHistoryBrush || t == Tool::BackgroundEraser || t == Tool::AdjustmentBrush) return false;
    if (isTransforming() || session_->showsLive() || session_->previewing() || session_->layerDropPreview() || frameDrag_.shown || familyPreview_.shown || maskedPreview_.shown ||
        clippingPreview_ != img::ClippingPreview::None || pictureLate())
        return false;
    if (QApplication::activeModalWidget() || QApplication::activePopupWidget()) return false;
    const Qt::KeyboardModifiers mods = brushPreview_ ? brushPreview_->mods : mods_;
    if (mods & Qt::ControlModifier) return false; // Déplacement, repères ou réglage de la forme
    // Alt prélève une couleur ou un point source ; il change la gomme, la Forme d'historique et les retouches
    if ((mods & Qt::AltModifier) && !(t == Tool::Eraser || t == Tool::HistoryBrush || (tools_->retouching() && t != Tool::ColorReplacement))) return false;
    if ((mods & Qt::ShiftModifier) && !(mods & Qt::AltModifier) && strokeContinues()) return false; // Maj + clic : une ligne
    return !rulerAt(lastPos_) && showsBrush();
}

// Les refus de pointerPress et de beginPaint, sans leurs messages. doc : la copie du document
std::optional<PaintPlan> CanvasWidget::previewPlan(const img::Document& doc, QPointF at, brushpreview::Target& target)
{
    if (session_->editingFilterMask()) return {};
    const Tool tool = tools_->tool;
    const bool gray = session_->grayTarget();
    static const img::Layer none;
    const img::Layer* layer = doc.activeLayer();
    target.channel = session_->alphaTarget();
    target.mask = target.channel < 0 && session_->editingMask();
    target.colors = session_->colorTarget();
    target.allColors = session_->allColorsTargeted();
    if (!layer && target.channel >= 0) layer = &none;
    if (!layer || (!gray && !layer->hasPixels())) return {};
    if (!gray && !formatRefusal(tool, doc.color.format).isEmpty() && !(tool == Tool::PatternStamp && ownPalette())) return {};
    if (target.channel < 0 && !doc.shown(doc.active())) return {};
    if (session_->targetLocked()) return {};
    if (tool == Tool::Brush && !gray && (layer->text || layer->smart)) return {}; // un calque de plus, ou une question
    img::Plane destination;
    if (target.channel >= 0) {
        destination = doc.channels[static_cast<size_t>(target.channel)].plane;
        destination.pixels.setColor(img::coverageColor(doc.color.format.sample));
    } else if (target.mask) {
        if (!layer->mask) return {};
        destination = *doc.chosenMask();
    } else {
        destination = *layer;
    }
    const Qt::KeyboardModifiers mods = brushPreview().mods;
    if (tool == Tool::ColorReplacement && (gray || !target.allColors)) return {};
    if (tools_->retouching()) return retouchPlan(*layer, mods);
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
    std::optional<PaintPlan> plan = previewPlan(*p.document, key.at, key.target);
    if (!plan) return hideBrushPreview();
    key.plan = std::move(*plan);
    key.document = changes;
    key.tiles = pyramid_.stamp();
    key.level = pyramid_.levelFor(zoom_);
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
    p.pool.start([this, job = std::move(job), cancel = p.running]() mutable {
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
    });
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

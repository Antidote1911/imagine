// Sélection d'objet et « Choisir un objet » du Pinceau de réglage (PhotoCraft, tools/object_finder.rs).
#include "canvaswidget.h"
#include "core/colormanage.h"
#include "core/objectselect.h"

#include <QFutureWatcher>
#include <QPainter>
#include <QPromise>
#include <QThreadPool>

#include <cmath>

namespace {
QPoint pixel(QPointF p)
{
    return {static_cast<int>(std::floor(p.x())), static_cast<int>(std::floor(p.y()))};
}
} // namespace

struct CanvasWidget::ObjectFinder : QObject {
    using Region = std::shared_ptr<const img::QuickRegion>;
    using Regions = std::vector<Region>;
    using Watcher = QFutureWatcher<void>;

    explicit ObjectFinder(CanvasWidget* canvas) : QObject(canvas), view(canvas)
    {
        rest.setSingleShot(true);
        rest.setInterval(120);
        connect(&rest, &QTimer::timeout, this, [this] { sync(); });
    }

    ~ObjectFinder() override
    {
        if (oneJob) oneJob->cancel();
        if (allJob) allJob->cancel();
    }

    CanvasWidget* view;
    QTimer rest;
    std::optional<QPoint> at;
    bool ready = false, brush = false, allLayers = false, hint = false;
    std::optional<img::Rect> content;
    uint64_t target = 0;
    Watcher *oneJob = nullptr, *allJob = nullptr;
    Regions found;
    std::vector<QPoint> misses;
    Region shown;
    std::optional<Regions> all;
    QRect bounds;
    QImage tint;
    std::vector<QLineF> edges;
    int color = -1, opacity = -1, outline = -1, step = 1;
    uint64_t generation = 0;

    Region cached(QPoint p) const
    {
        for (auto i = found.rbegin(); i != found.rend(); ++i)
            if (img::objectCovers(**i, p.x(), p.y())) return *i;
        return {};
    }

    void redraw()
    {
        tint = {};
        edges.clear();
        view->update();
    }

    void clearAll()
    {
        if (allJob) allJob->cancel();
        if (all) {
            all.reset();
            redraw();
        }
    }

    void reset()
    {
        ++generation;
        content.reset();
        ready = false;
        rest.stop();
        at.reset();
        if (oneJob) oneJob->cancel();
        found.clear();
        misses.clear();
        if (shown) {
            shown.reset();
            redraw();
        }
        clearAll();
    }

    // Un seul calcul de chaque sorte à la fois, même si les pixels changent en cours de recherche.
    // Les fils de calcul ne voient que leur copie du document (tuiles partagées en lecture).
    void start(bool every)
    {
        auto* watcher = new Watcher(this);
        (every ? allJob : oneJob) = watcher;
        const auto result = std::make_shared<Regions>();
        const QPoint point = at.value_or(QPoint());
        connect(watcher, &Watcher::finished, this, [this, watcher, every, point, result, revision = generation] {
            watcher->deleteLater();
            (every ? allJob : oneJob) = nullptr;
            if (!watcher->isCanceled() && revision == generation) {
                if (every) {
                    all = std::move(*result);
                    redraw();
                } else if (result->empty() || !img::objectCovers(*result->front(), point.x(), point.y())) {
                    if (misses.size() >= 64) misses.erase(misses.begin());
                    misses.push_back(point);
                } else {
                    if (found.size() >= 12) found.erase(found.begin());
                    found.push_back(std::move(result->front()));
                }
            }
            sync();
        });
        auto doc = std::make_shared<const img::Document>(view->session_->doc());
        auto job = std::make_shared<QPromise<void>>();
        job->start();
        watcher->setFuture(job->future());
        QThreadPool::globalInstance()->start(img::withColorSettings([job, doc, result, point, every, composite = allLayers, choose = brush] {
            const auto sampler = smartSampler(*doc, composite);
            const int w = doc->width(), h = doc->height();
            if (every) {
                for (auto& r : img::findAllObjects(sampler, w, h, [&] { return job->isCanceled(); }))
                    result->push_back(std::make_shared<img::QuickRegion>(std::move(r)));
            } else if (!job->isCanceled()) {
                const float x = static_cast<float>(point.x()), y = static_cast<float>(point.y());
                auto region = choose ? img::chooseObjectAt(sampler, w, h, x, y) : img::objectAt(sampler, w, h, x, y);
                if (region) result->push_back(std::make_shared<img::QuickRegion>(std::move(*region)));
            }
            job->finish();
        }));
    }

    void sync(bool refresh = false)
    {
        const auto& tools = *view->tools_;
        const auto& o = tools.object;
        const bool choose = tools.tool == Tool::AdjustmentBrush && tools.adjustmentBrush.chooseObject;
        const bool composite = choose || o.allLayers;
        const auto* layer = view->session_->doc().activeLayer();
        const uint64_t uid = composite || !layer ? 0 : layer->uid;
        const bool enabled = choose || (tools.tool == Tool::ObjectSelection && o.finder);
        if (refresh || (enabled && (brush != choose || allLayers != composite || target != uid))) reset();
        if (refresh || enabled) {
            brush = choose;
            allLayers = composite;
            target = uid;
        }
        if (refresh) ready = true;
        const bool active = enabled && view->isVisible() && view->drag_ == Drag::None && !view->isTransforming()
            && (composite || (layer && !view->session_->plainGroupTargeted(false)))
            && !(choose && (view->mods_ & (Qt::AltModifier | Qt::ControlModifier)));
        const bool showAll = active && !choose && o.showAll;
        std::optional<QPoint> point;
        if (active && view->hover_) {
            const QPoint p = pixel(view->toDoc(view->lastPos_));
            if (view->session_->docRect().contains(p)) point = p;
        }
        if ((point || showAll) && (choose || !o.manualRefresh)) ready = true;
        if (ready && showAll) {
            if (!all && !allJob) start(true);
        } else clearAll();
        if (!ready) point.reset();
        bool empty = false;
        if (point && !composite && layer && layer->hasPixels()) {
            if (!content) content = img::contentBounds(*layer);
            const bool local = layer->smart || layer->text || view->session_->grayTarget() || !view->session_->allColorsTargeted();
            empty = content->empty() || (local && !content->contains(point->x(), point->y()));
            if (empty) point.reset();
        }
        if (hint != empty) {
            hint = empty;
            emit view->objectLayerHint(hint);
        }
        if (at != point) {
            at = point;
            rest.stop();
            if (at) rest.start();
            else if (oneJob) oneJob->cancel();
        }
        const Region now = at ? cached(*at) : nullptr;
        if (now != shown) {
            shown = now;
            redraw();
        }
        if (!at || shown || rest.isActive() || oneJob) return;
        for (QPoint miss : misses)
            if (std::abs(at->x() - miss.x()) <= 2 && std::abs(at->y() - miss.y()) <= 2) return;
        start(false);
    }

    // Une seule incrustation, y compris au chevauchement de l'objet survolé et des objets de la grille.
    // La définition de l'aperçu reste bornée, la sélection garde la couverture d'origine.
    void render(const ObjectSelectSettings& o)
    {
        color = o.overlayColor;
        opacity = o.overlayOpacity;
        outline = o.overlayOutline;
        edges.clear();
        Regions regions;
        if (all) regions = *all;
        if (shown) regions.push_back(shown);
        bounds = {};
        for (const auto& r : regions) bounds |= toQRect(r->bounds);
        step = std::max(1, (std::max(bounds.width(), bounds.height()) + 1599) / 1600);
        const int w = (bounds.width() + step - 1) / step, h = (bounds.height() + step - 1) / step;
        std::vector<uint8_t> mask(static_cast<size_t>(w) * h);
        for (const auto& r : regions) {
            const QRect local = toQRect(r->bounds).translated(-bounds.topLeft());
            for (int y = (local.top() + step - 1) / step; y * step <= local.bottom(); ++y)
                for (int x = (local.left() + step - 1) / step; x * step <= local.right(); ++x) {
                    auto& v = mask[static_cast<size_t>(y) * w + x];
                    v = std::max(v, r->coverage[static_cast<size_t>(y * step - local.top()) * local.width() + x * step - local.left()]);
                }
        }
        const auto rgb = ObjectSelectSettings::colors[static_cast<size_t>(color)];
        tint = QImage(w, h, QImage::Format_ARGB32_Premultiplied);
        for (int y = 0; y < h; ++y) {
            auto* row = reinterpret_cast<QRgb*>(tint.scanLine(y));
            for (int x = 0; x < w; ++x) {
                const int alpha = (mask[static_cast<size_t>(y) * w + x] * opacity + 50) / 100;
                row[x] = qPremultiply(qRgba(qRed(rgb), qGreen(rgb), qBlue(rgb), alpha));
            }
        }
        if (outline > 0) {
            for (auto e : img::outline(img::Mask::fromBytes(w, h, mask.data(), w)))
                edges.emplace_back(e.x0 * step, e.y0 * step, e.x1 * step, e.y1 * step);
        }
    }
};

void CanvasWidget::syncObjectFinder(bool pixelsChanged)
{
    if (!finder_) {
        if (tools_->tool != Tool::ObjectSelection && !(tools_->tool == Tool::AdjustmentBrush && tools_->adjustmentBrush.chooseObject)) return;
        finder_ = new ObjectFinder(this);
    }
    if (pixelsChanged) finder_->reset();
    finder_->sync();
}

void CanvasWidget::refreshObjectFinder()
{
    if (!finder_) finder_ = new ObjectFinder(this);
    finder_->sync(true);
}

std::shared_ptr<const img::QuickRegion> CanvasWidget::cachedObject(QPointF point) const
{
    return finder_ ? finder_->cached(pixel(point)) : nullptr;
}

void CanvasWidget::paintObjectFinder(QPainter& painter)
{
    if (!finder_ || (!finder_->shown && (!finder_->all || finder_->all->empty()))) return;
    static constexpr ObjectSelectSettings defaults;
    const auto& o = finder_->brush ? defaults : tools_->object;
    if (o.overlayShow == 2 || (!o.overlayOpacity && !o.overlayOutline)) return;
    auto& f = *finder_;
    if (f.tint.isNull() || f.color != o.overlayColor || f.opacity != o.overlayOpacity || f.outline != o.overlayOutline) f.render(o);
    painter.save();
    painter.translate(fromDoc(f.bounds.topLeft()));
    painter.scale(zoom_, zoom_);
    painter.setClipRect(QRect(QPoint(), f.bounds.size()), Qt::IntersectClip);
    if (f.opacity) painter.drawImage(QRect(QPoint(), f.tint.size() * f.step), f.tint);
    if (!f.edges.empty()) {
        painter.setPen(QPen(QColor::fromRgb(ObjectSelectSettings::colors[static_cast<size_t>(f.color)]), f.outline));
        painter.drawLines(f.edges.data(), static_cast<int>(f.edges.size()));
    }
    painter.restore();
}

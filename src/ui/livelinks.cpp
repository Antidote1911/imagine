#include "livelinks.h"

#include "brushpreview.h"
#include "core/displacelink.h"
#include "core/parallel.h"
#include "session.h"

#include <algorithm>
#include <chrono>
#include <new>

namespace {
// Ce que les vues montrent de links à la place du document
img::Document shownWith(img::Document doc, const img::LiveLinkList& links)
{
    img::showLiveLinks(doc, links);
    return doc;
}
} // namespace

// Tout ce que lit l'autre fil : des copies, tuiles partagées
struct Session::LiveJob {
    std::atomic<bool> cancel{false};
    img::Document document;
    std::vector<std::shared_ptr<const img::SmartObject>> ready; // les objets, filtres prêts pour un autre fil
    std::optional<Floating> floating;
    LiveViews views;
    img::LinkView view;
    img::LiveLinkList before, made;
    std::shared_ptr<img::LiveLinks> links;
    img::Rect area; // à redessiner
    bool done = false;
    double ms = 0; // ce qu'il a pris

    void run();
};

void Session::LiveJob::run()
{
    const img::CancelScope scope(&cancel);
    // Le geste garde les autres cœurs, surtout s'il recompose toute la vue
    const bool wide = std::ranges::none_of(views.pictures, [](const auto& p) { return p->composed; });
    const img::ShareScope share(wide ? 8 : 4);
    img::Document now = document;
    if (floating) {
        const LiveTransform& t = *views.transform;
        now = transformPreview(document, *floating, t.matrix, t.method, t.warp ? &*t.warp : nullptr, t.hardOutline);
    }
    for (int i = 0; i < now.layerCount(); ++i)
        if (std::as_const(now).layer(i).smart == document.layer(i).smart) now.layer(i).smart = ready[static_cast<size_t>(i)];
    made = links->compute(document, std::move(now), view);
    const img::Rect changed = img::liveLinksArea(document, before, made);
    if (!changed.empty()) {
        const img::Document shown = shownWith(document, made);
        area = repaintedArea(shown, shown.effectFrames(), shownWith(document, before).effectFrames(), changed);
        for (const auto& p : views.pictures) {
            const img::Rect r = area.intersected(p->seen);
            if (!p->composed || r.empty()) continue;
            p->tiles.reset(p->look.width, p->look.height);
            p->tiles.setSampled(p->look.sampled);
            if (p->look.filter || p->look.source) p->tiles.setDisplayFilter(p->look.filter, p->look.source);
            const int side = 1 << p->level, x = r.x >> p->level, y = r.y >> p->level;
            p->tiles.prepare(shown, p->level, {x, y, ((r.right() + side - 1) >> p->level) - x, ((r.bottom() + side - 1) >> p->level) - y});
        }
    }
    done = true;
}

void Session::followLinks()
{
    if (!hasLinks_ || !lateLinks_ || liveAsked_) return;
    liveAsked_ = true; // les changements d'un même événement font un seul départ
    QMetaObject::invokeMethod(this, &Session::startLive, Qt::QueuedConnection);
}

void Session::startLive()
{
    liveAsked_ = false;
    if (late_) return; // il rend les cartes exactes de l'état enregistré
    if (liveTransforms_ != floating_.has_value()) dropLive();
    liveTransforms_ = floating_.has_value();
    if (floating_ ? floating_->outline || floating_->ofPath() : img::staleDisplaceLinks(doc_).empty()) return dropLive();
    if (liveJob_ || liveRest_.isActive()) {
        liveAgain_ = true;
        return;
    }
    auto job = std::make_shared<LiveJob>();
    emit liveViewsWanted(job->views);
    if (floating_ && !job->views.transform) return dropLive();
    if (job->views.pictures.empty()) return;
    int level = 5;
    for (const auto& p : job->views.pictures) {
        job->view.area = job->view.area.united(p->seen);
        level = std::min(level, p->level);
    }
    job->view.step = 1 << level;
    for (const img::Layer& l : std::as_const(doc_).layers()) {
        std::shared_ptr<const img::SmartObject> ready = l.smart;
        if (l.smart && (img::hasDisplaceLink(l) || img::hasMockup(l))) {
            const auto resolved = resolvedForLate(l);
            // Une maquette qui se transforme n'a pas ses filtres prêts
            if (!resolved || (floating_ && img::hasMockup(l))) return dropLive();
            ready = resolved->smart;
        }
        job->ready.push_back(std::move(ready));
    }
    job->document = doc_;
    if (floating_) job->floating = *floating_;
    job->before = live_;
    if (!liveLinks_) liveLinks_ = std::make_shared<img::LiveLinks>();
    job->links = liveLinks_;
    liveJob_ = job;
    livePool_.start([this, job = std::move(job)]() mutable {
        const auto start = std::chrono::steady_clock::now();
        try {
            job->run();
        } catch (const img::Cancelled&) {
        } catch (const std::bad_alloc&) {
        }
        job->ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        // Les copies se libèrent dans ce fil
        job->document = img::Document();
        job->floating.reset();
        job->ready.clear();
        job->before.clear();
        job->links.reset();
        QMetaObject::invokeMethod(this, [this, job = std::move(job)] { liveDone(job); }, Qt::QueuedConnection);
    });
}

void Session::liveDone(const std::shared_ptr<LiveJob>& job)
{
    if (liveJob_ != job) return; // abandonné
    liveJob_.reset();
    if (!job->done || liveTransforms_ != floating_.has_value()) dropLive();
    else {
        std::swap(live_, job->made);
        liveArea_ = liveArea_.united(job->area);
        ++liveRuns_;
        if (!job->area.empty()) emit liveLinksChanged(job->area, job->views);
        // L'image et les tuiles d'avant se libèrent dans l'autre fil
        livePool_.start([job] {
            job->made.clear();
            job->views.pictures.clear();
        });
    }
    // Un long calcul laisse la plus grande part de la machine au geste, qui recompose peut-être toute la vue
    constexpr double kFrameMs = 16;
    liveRest_.start(static_cast<int>(std::min((job->ms > kFrameMs ? 2 : 1) * job->ms, 500.0)));
}

void Session::stopLive()
{
    if (liveJob_) liveJob_->cancel = true;
    liveJob_.reset();
    liveAgain_ = false;
    liveRest_.stop();
}

void Session::dropLive()
{
    stopLive();
    if (liveLinks_ || !live_.empty())
        livePool_.start([links = std::exchange(liveLinks_, nullptr), old = std::exchange(live_, {})]() mutable {
            links.reset();
            old.clear();
        });
    if (const img::Rect r = std::exchange(liveArea_, {}); !r.empty()) emit liveLinksChanged(r, {});
}

img::Document Session::shownDocument() const { return shownWith(doc_, live_); }

img::LiveLinkScope Session::showLive(const img::Document& doc)
{
    // Rendu tel quel à la fin de la portée : seul ce fil lit ce document
    return img::LiveLinkScope(const_cast<img::Document&>(doc), live_);
}

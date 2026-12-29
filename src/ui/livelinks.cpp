#include "livelinks.h"

#include "brushpreview.h"
#include "core/colormanage.h"
#include "core/channels.h"
#include "core/depthlink.h"
#include "core/displacelink.h"
#include "core/dynamicmask.h"
#include "core/parallel.h"
#include "session.h"

#include <algorithm>
#include <chrono>
#include <iterator>
#include <new>

namespace {
// Ce que les vues montrent de links à la place du document
img::Document shownWith(img::Document doc, const img::LiveLinkList& links)
{
    img::showLiveLinks(doc, links);
    return doc;
}
bool quick(const img::LiveLink& k) { return (k.parts & img::kShareQuick) != 0; }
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
    img::LiveMoment moment;
    std::optional<img::Layer> channels; // le calque actif d'avant le trait, dont les couches non ciblées reviendront
    uint8_t targets = 0;
    std::vector<img::Rect> areas; // à redessiner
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
    } else if (views.gesture) views.gesture.apply(now);
    for (int i = 0; i < now.layerCount(); ++i)
        if (std::as_const(now).layer(i).smart == document.layer(i).smart) now.layer(i).smart = ready[static_cast<size_t>(i)];
    if (img::Layer* l = channels ? now.activeLayer() : nullptr) { // comme commit()
        if (!now.color.format.plainRgb8()) img::settle(l->pixels, &channels->pixels, now.color);
        img::keepChannels(*l, *channels, targets, now.color);
    }
    std::ranges::copy_if(before, std::back_inserter(made), quick);
    img::LiveLinkList computed = links->compute(document, std::move(now), view, moment);
    made.insert(made.end(), std::make_move_iterator(computed.begin()), std::make_move_iterator(computed.end()));
    const std::vector<img::Rect> changed = img::liveLinksArea(document, before, made);
    if (!changed.empty()) {
        const img::Document shown = shownWith(document, made);
        const auto frames = shown.effectFrames(), was = shownWith(document, before).effectFrames();
        for (const img::Rect& r : changed) areas.push_back(repaintedArea(shown, frames, was, r));
        areas = img::joinedAreas(std::move(areas));
        for (const auto& p : views.pictures) {
            if (!p->composed) continue;
            p->tiles.reset(p->look.width, p->look.height);
            p->tiles.setSampled(p->look.sampled);
            if (p->look.filter || p->look.source) p->tiles.setDisplayFilter(p->look.filter, p->look.source);
            for (const img::Rect& area : areas) {
                const img::Rect r = area.intersected(p->seen);
                if (r.empty()) continue;
                const int side = 1 << p->level, x = r.x >> p->level, y = r.y >> p->level;
                p->tiles.prepare(shown, p->level, {x, y, ((r.right() + side - 1) >> p->level) - x, ((r.bottom() + side - 1) >> p->level) - y});
            }
        }
    }
    done = true;
}

void Session::noteLinks()
{
    hasLinks_ = img::hasDisplaceLinks(doc_);
    hasShared_ = img::sharesProperties(doc_.layers());
    hasMasks_ = img::hasDynamicMasks(doc_);
    hasDepths_ = img::hasDepthLinks(doc_);
}

void Session::followLinks()
{
    if (!(hasLinks_ || hasShared_ || hasMasks_ || hasDepths_) || !lateLinks_ || liveAsked_) return;
    liveAsked_ = true; // les changements d'un même événement font un seul départ
    QMetaObject::invokeMethod(this, &Session::startLive, Qt::QueuedConnection);
}

void Session::startLive()
{
    liveAsked_ = false;
    if (late_) return; // il rend les cartes exactes de l'état enregistré
    if (liveTransforms_ != floating_.has_value()) dropLive();
    liveTransforms_ = floating_.has_value();
    const std::vector<img::Layer>* const before = history_.layersAt(history_.index());
    if (!before) return;
    const img::Document& doc = dropPreview_ ? *dropPreview_ : doc_; // glisser dans la pile : l'ordre que montrent les vues
    bool unseen = false;
    if (!floating_ && !dropPreview_) emit liveGestureAsked(unseen);
    // Le masque filtrant d'un objet lié se peint dans une copie, que l'objet ne reçoit qu'au relâchement
    const img::Layer* const painted = hasShared_ && !floating_ && !dropPreview_ && editingFilterMask() ? doc_.activeLayer() : nullptr;
    const bool masking = painted && painted->smart->filterMask && (painted->shared.parts & img::ShareFilterMask) &&
                         filterMaskWork_->pixels.revision() != painted->smart->filterMask->pixels.revision();
    const auto rests = [&] { return !masking && !unseen && !(hasDepths_ && img::staleDepthLinks(doc)) &&
                                      (hasShared_ || hasMasks_ ? img::restsAt(doc, *before) : img::staleDisplaceLinks(doc).empty()); };
    if (floating_ ? floating_->outline || floating_->ofPath() : rests()) return dropLive();
    if (hasShared_ && !floating_) showSettings(img::sharedSettings(doc, *before));
    if (!masking && !hasLinks_ && !hasMasks_ && !hasDepths_ && !floating_ && !unseen && !img::sharesImages(doc, *before) && std::ranges::all_of(live_, quick)) return stopLive();
    if (liveJob_ || liveRest_.isActive()) {
        liveAgain_ = true;
        return;
    }
    auto job = std::make_shared<LiveJob>();
    emit liveViewsWanted(job->views);
    if ((floating_ && !job->views.transform && !job->views.gesture) || (unseen && !job->views.gesture)) return dropLive();
    if (job->views.pictures.empty()) return;
    int level = 5;
    for (const auto& p : job->views.pictures) {
        job->view.area = job->view.area.united(p->seen);
        level = std::min(level, p->level);
    }
    job->view.step = 1 << level;
    const bool shares = hasShared_;
    for (const img::Layer& l : doc.layers()) {
        std::shared_ptr<const img::SmartObject> ready = l.smart;
        if (l.smart && (img::hasDisplaceLink(l) || img::hasMockup(l))) {
            const auto resolved = resolvedForLate(l);
            // Une maquette qui se transforme n'a pas ses filtres prêts
            if (!resolved || (floating_ && img::hasMockup(l))) return dropLive();
            ready = resolved->smart;
        } else if (l.smart && shares && (l.shared.parts & (img::ShareFilters | img::ShareFilterMask))) {
            if (const auto resolved = resolvedForLate(l)) ready = resolved->smart;
            else job->moment.filters = false;
        }
        job->ready.push_back(std::move(ready));
    }
    if (shares) {
        for (const img::Layer& l : *before)
            if (l.shared) job->moment.before.push_back(l);
        job->moment.moment = linkMoment_;
        job->moment.moment.transformed = floating_.has_value();
        auto& together = job->moment.moment.together;
        if (floating_)
            for (const img::Layer& l : floating_->originals) together.push_back(l.uid);
        if (wrapped_)
            for (const int b : movedBlocks())
                for (int k = doc_.subtreeStart(b); k <= b; ++k) together.push_back(doc_.layer(k).uid);
    }
    job->moment.refiltered = job->views.gesture.filters;
    if (masking && !job->views.gesture && job->moment.filters) {
        img::LayerMask mask = *filterMaskWork_;
        mask.pixels.setColor(img::coverageColor(doc_.color.format.sample));
        job->moment.refiltered = painted->uid;
        job->views.gesture.apply = [i = doc_.active(), smart = job->ready[static_cast<size_t>(doc_.active())], mask = std::move(mask)](img::Document& d) mutable {
            img::Layer& l = d.layer(i);
            img::fitCoverage(mask.pixels, d.color.format.sample, &smart->filterMask->pixels);
            l.smart = std::move(smart);
            img::changeSmartFilters(l, d.bounds(), [&](img::SmartObject& sm) { sm.filterMask = std::move(mask); });
        };
    }
    if (job->views.gesture.unseen) job->moment.unseen = doc_.activeLayer()->uid;
    if (const img::Layer* l = std::as_const(doc_).activeLayer(); (shares || hasMasks_ || unseen) && !masking && !floating_ && !dropPreview_ && !allColorsTargeted() && alphaTarget() < 0 && l && l->hasPixels())
        if (const img::Layer* was = history_.currentLayer(l->uid)) {
            job->channels = *was;
            job->targets = colorTarget_;
        }
    job->document = doc;
    if (job->views.transform) job->floating = *floating_;
    job->before = live_;
    if (!liveLinks_) liveLinks_ = std::make_shared<img::LiveLinks>();
    job->links = liveLinks_;
    liveJob_ = job;
    livePool_.start(img::withColorSettings([this, job = std::move(job)]() mutable {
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
        job->views.gesture = {};
        job->ready.clear();
        job->before.clear();
        job->moment = {};
        job->channels.reset();
        job->links.reset();
        QMetaObject::invokeMethod(this, [this, job = std::move(job)] { liveDone(job); }, Qt::QueuedConnection);
    }));
}

void Session::liveDone(const std::shared_ptr<LiveJob>& job)
{
    if (liveJob_ != job) return; // abandonné
    liveJob_.reset();
    if (!job->done || liveTransforms_ != floating_.has_value()) dropLive();
    else {
        // Les réglages ont pu changer depuis
        std::erase_if(job->made, quick);
        const auto kept = std::ranges::stable_partition(live_, quick).begin();
        job->made.insert(job->made.begin(), std::make_move_iterator(live_.begin()), std::make_move_iterator(kept));
        live_.erase(live_.begin(), kept);
        std::swap(live_, job->made);
        liveAreas_.insert(liveAreas_.end(), job->areas.begin(), job->areas.end());
        liveAreas_ = img::joinedAreas(std::move(liveAreas_));
        ++liveRuns_;
        if (!job->areas.empty()) emit liveLinksChanged(job->areas, job->views);
        // L'image et les tuiles d'avant se libèrent dans l'autre fil
        livePool_.start(img::withColorSettings([job] {
            job->made.clear();
            job->views.pictures.clear();
        }));
    }
    // Un long calcul laisse la plus grande part de la machine au geste, qui recompose peut-être toute la vue
    constexpr double kFrameMs = 16;
    liveRest_.start(static_cast<int>(std::min((job->ms > kFrameMs ? 2 : 1) * job->ms, 500.0)));
}

void Session::showSettings(img::LiveLinkList settings)
{
    if (settings.empty() && std::ranges::none_of(live_, quick)) return;
    const std::vector<img::Rect> areas = img::liveLinksArea(doc_, live_, [&] {
        img::LiveLinkList next = settings;
        std::ranges::copy_if(live_, std::back_inserter(next), [](const img::LiveLink& k) { return !quick(k); });
        return next;
    }());
    if (areas.empty()) return;
    std::erase_if(live_, quick);
    live_.insert(live_.begin(), std::make_move_iterator(settings.begin()), std::make_move_iterator(settings.end()));
    liveAreas_ = {doc_.bounds()}; // un réglage change le calque entier
    emit liveLinksChanged(liveAreas_, {});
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
    wrapped_ = false;
    if (liveLinks_ || !live_.empty())
        livePool_.start([links = std::exchange(liveLinks_, nullptr), old = std::exchange(live_, {})]() mutable {
            links.reset();
            old.clear();
        });
    if (const auto areas = std::exchange(liveAreas_, {}); !areas.empty()) emit liveLinksChanged(areas, {});
}

img::Document Session::shownDocument() const { return shownWith(dropPreview_ ? *dropPreview_ : doc_, live_); }

img::LiveLinkScope Session::showLive(const img::Document& doc)
{
    // Rendu tel quel à la fin de la portée : seul ce fil lit ce document
    return img::LiveLinkScope(const_cast<img::Document&>(doc), live_);
}

#include "livepreview.h"

#include "canvaswidget.h"
#include "filterpane.h"

#include "core/parallel.h"

#include <QElapsedTimer>

#include <algorithm>
#include <cmath>

namespace {

constexpr double kInteractiveMs = 60;  // au-delà, la partie visible est calculée un cran plus grossièrement
constexpr double kLongMs = 500;        // au-delà, un calcul complet dont les réglages ont changé est abandonné
constexpr int kRestMs = 60;            // pause des réglages avant le calcul complet
constexpr double kPaneMegapixels = 1.5; // l'aperçu de la boîte est calculé à part s'il n'en lit pas plus

int down(int v, int level) { return v >> level; }
int up(int v, int level) { return (v + (1 << level) - 1) >> level; }

// Le rectangle dans l'image réduite de level, agrandi aux pixels entiers
img::Rect reducedRect(const img::Rect& r, int level)
{
    const int x = down(r.x, level), y = down(r.y, level);
    return {x, y, up(r.right(), level) - x, up(r.bottom(), level) - y};
}

double megapixels(const img::Rect& r) { return static_cast<double>(r.w) * r.h * 1e-6; }

int floorDiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

} // namespace

LivePreview::LivePreview(QObject* parent, Session* session, CanvasWidget* canvas)
    : QObject(parent), session_(session), canvas_(canvas && canvas->session() == session ? canvas : nullptr), bounds_(session->doc().bounds())
{
    rest_.setSingleShot(true);
    rest_.setInterval(kRestMs);
    connect(&rest_, &QTimer::timeout, this, &LivePreview::next);
    int levels = 1;
    while (std::max(bounds_.w, bounds_.h) >> levels > 256) ++levels;
    msPerMegapixel_.assign(static_cast<size_t>(levels), 0);
}

LivePreview::~LivePreview() { stop(); }

void LivePreview::setPane(FilterPane* pane) { pane_ = pane; }

void LivePreview::setTarget(LiveTarget target) { target_ = std::move(target); }

bool LivePreview::begin()
{
    LiveTarget target;
    const QPointer<Session> session = session_;
    if (session_->smartFilterPending()) {
        auto live = session_->beginSmartLivePreview();
        if (!live) return false;
        smart_ = true;
        target = {std::move(live->input), std::move(live->mask), false, live->content, live->partial, [session](const img::Plane& made, const img::Rect&) {
                      if (session) session->showSmartLive(made);
                  }, std::move(live->through), std::move(live->under)};
    } else {
        const auto plane = session_->beginLivePreview();
        if (!plane) return false;
        target = {[plane = *plane] { return plane; }, session_->doc().selection(), true, {}, true, [session](const img::Plane& made, const img::Rect& changed) {
                      if (session) session->showLivePreview(made.pixels, changed);
                  }};
    }
    target_ = std::move(target);
    return true;
}

bool LivePreview::request(LiveFilter filter)
{
    if (!session_ || static_cast<int64_t>(bounds_.w) * bounds_.h <= kSmallArea) return false;
    if (!target_ && !begin()) return false;
    if (smart_) {
        filter.whole = [session = session_, render = session_->smartLiveRender(filter.full)](const std::vector<img::Rect>&) {
            return [session, made = render()] {
                if (session) session->showSmartLive(made, made.smart);
            };
        };
    }
    if (target_->through && filter.partial) {
        const Session::PartialFilter all = target_->through({std::move(filter.partial), filter.smallest, filter.overlap});
        filter.partial = all.make;
        filter.smallest = all.smallest;
        filter.overlap = all.overlap;
    }
    filter_ = std::move(filter);
    ++revision_;
    wanted_ = true;
    hurried_ = false;
    rest_.stop();
    if (current_) {
        // Un calcul partiel, court, va au bout pour que l'image suive le curseur ; un calcul complet aussi quand il tient
        // lieu d'aperçu, sauf s'il dure
        if (!current_->complete || (!current_->resting && completeMs_ <= kLongMs) || !abandon()) return true;
    }
    next();
    return true;
}

void LivePreview::hurry()
{
    hurried_ = true;
    if (!rest_.isActive()) return;
    rest_.stop();
    next();
}

bool LivePreview::abandon()
{
    current_->cancel = true;
    if (jobs_.size() > 1) return false; // un autre s'arrête encore : pas plus de deux images en mémoire
    current_ = nullptr;
    return true;
}

void LivePreview::stop()
{
    wanted_ = false;
    rest_.stop();
    ++revision_;
    current_ = nullptr;
    for (const auto& job : jobs_) job->cancel = true;
    for (const auto& job : jobs_) job->thread.join();
    jobs_.clear(); // finish() ne trouvera plus le calcul que son événement désigne
}

img::Rect LivePreview::extent(int level) const { return {0, 0, up(bounds_.w, level), up(bounds_.h, level)}; }

img::Rect LivePreview::seen() const
{
    if (!canvas_) return bounds_;
    const QRectF open = canvas_->openArea();
    QRectF doc;
    for (const QPointF& corner : {open.topLeft(), open.topRight(), open.bottomLeft(), open.bottomRight()}) {
        const QPointF at = canvas_->toDoc(canvas_->unrotate(corner));
        doc = doc.isNull() ? QRectF(at, QSizeF(1e-3, 1e-3)) : doc.united(QRectF(at, QSizeF(1e-3, 1e-3)));
    }
    return img::Rect{static_cast<int>(std::floor(doc.left())), static_cast<int>(std::floor(doc.top())), static_cast<int>(std::ceil(doc.width())) + 1,
                     static_cast<int>(std::ceil(doc.height())) + 1}
        .intersected(bounds_);
}

std::vector<img::Rect> LivePreview::composed() const
{
    std::vector<img::Rect> all;
    // Une tuile réduite de la vue est composée en entier à la taille réelle
    const auto add = [&](const img::Rect& r, double zoom) {
        int side = img::kTile;
        for (double z = zoom; z <= 0.5 * (1 + 1e-9) && side < std::max(bounds_.w, bounds_.h); z *= 2) side *= 2;
        if (r.empty()) return;
        const int x = r.x / side * side, y = r.y / side * side;
        all.push_back(img::Rect{x, y, (r.right() + side - 1) / side * side - x, (r.bottom() + side - 1) / side * side - y}.intersected(bounds_));
    };
    // Un pixel autour, pour l'interpolation
    const auto wider = [this](const img::Rect& r) { return img::Rect{r.x - 2, r.y - 2, r.w + 4, r.h + 4}.intersected(bounds_); };
    add(wider(seen()), canvas_ ? canvas_->zoom() : 1);
    if (pane_ && pane_->isVisible()) add(wider(pane_->seen()), pane_->zoom());
    return all;
}

// Ce que le filtre lit pour calculer area
img::Rect LivePreview::contextOf(const img::Rect& area, int level, int overlap) const
{
    if (overlap < 0) return extent(level);
    const int margin = up(overlap, level) + (level ? 2 : 0);
    return img::Rect{area.x - margin, area.y - margin, area.w + 2 * margin, area.h + 2 * margin}.intersected(extent(level));
}

// Les parties à calculer pendant le geste ; aucune si seul le calcul complet convient
std::vector<LivePreview::Region> LivePreview::regions() const
{
    if (hurried_ || (!filter_.partial && !filter_.picture) || !target_->partial || !canvas_ || (completeMs_ > 0 && completeMs_ <= immediateMs_)) return {};
    img::Rect wanted = seen();
    const img::Mask& mask = target_->mask;
    if (!mask.empty()) wanted = wanted.intersected(mask.bounds());
    const int levels = static_cast<int>(msPerMegapixel_.size());
    // Le cran de l'affichage, sans passer sous la réduction que le filtre accepte
    const double zoom = canvas_->zoom() * canvas_->devicePixelRatioF();
    int shown = 0;
    while (shown + 1 < levels && 1.0 / (2 << shown) >= zoom * 0.999) ++shown;
    int level = 0;
    while (level < shown && 1.0 / (2 << level) >= filter_.smallest) ++level;
    const auto cost = [&](int l) {
        const double read = megapixels(contextOf(reducedRect(wanted, l), l, filter_.overlap));
        // Un cran pas encore mesuré : comme le plus proche au-dessus, ou le calcul complet ; sans aucun des deux, lire presque
        // toute l'image est jugé trop long
        double rate = 0;
        for (int from = l; from >= 0 && rate <= 0; --from) rate = msPerMegapixel_[static_cast<size_t>(from)];
        if (rate <= 0 && completeMs_ > 0) rate = completeMs_ / megapixels(bounds_);
        if (rate <= 0) return read > megapixels(bounds_) / 2 ? 2 * kInteractiveMs : 0;
        return read * rate;
    };
    // Trop lent : plus grossier que ce que le filtre voudrait, jusqu'à deux crans de moins que l'affichage, trois s'il le faut
    while (level + 1 < levels && 1.0 / (2 << level) >= filter_.smallest / 4 && (level < shown + 2 ? cost(level) > kInteractiveMs : level < shown + 3 && cost(level) > 4 * kInteractiveMs)) ++level;
    if (level == 0 && megapixels(contextOf(wanted, 0, filter_.overlap)) > megapixels(bounds_) / 2) return {}; // autant tout calculer
    std::vector<Region> all;
    const auto add = [&](const img::Rect& area, int l) {
        all.push_back({area, l, filter_.overlap, filter_.picture ? Session::Filter() : filter_.partial(1.0 / (1 << l)), {}});
    };
    if (!wanted.empty()) add(reducedRect(wanted, level).intersected(extent(level)), level);
    // L'aperçu de la boîte, plus proche : ses pixels en pleine résolution, par-dessus
    if (pane_ && pane_->isVisible() && level > 0 && filter_.overlap >= 0 && pane_->zoom() > 1.0 / (1 << level)) {
        img::Rect near = pane_->seen().intersected(bounds_);
        if (!mask.empty()) near = near.intersected(mask.bounds());
        const double read = megapixels(contextOf(near, 0, filter_.overlap));
        if (!near.empty() && read <= kPaneMegapixels && read * msPerMegapixel_[0] <= kInteractiveMs) add(near, 0);
    }
    return all;
}

void LivePreview::next()
{
    if (current_ || !session_ || !target_) return;
    auto job = std::make_unique<Job>();
    job->revision = revision_;
    job->resting = !std::exchange(wanted_, false);
    if (!job->resting) job->regions = regions();
    for (double& ms : msPerMegapixel_) ms *= 0.98; // une réduction jugée trop lente est réessayée : les réglages ont changé
    job->complete = job->regions.empty();
    start(std::move(job));
}

void LivePreview::start(std::unique_ptr<Job> job)
{
    Job* const j = current_ = job.get();
    j->id = ++lastId_;
    jobs_.push_back(std::move(job));
    const auto parts = j->complete && filter_.whole ? composed() : std::vector<img::Rect>();
    j->thread = std::thread([this, j, parts, full = j->complete ? filter_.full : Session::Filter(), picture = filter_.picture, whole = j->complete ? filter_.whole : decltype(filter_.whole)()] {
        QElapsedTimer clock;
        clock.start();
        try {
            const img::CancelScope scope(&j->cancel);
            if (whole) {
                j->show = whole(parts);
            } else if (j->complete) {
                j->made = base();
                j->changed = full(j->made, bounds_, target_->mask);
            } else {
                if (picture)
                    for (Region& r : j->regions) r.picture = picture(r.level); // hors du temps mesuré
                compute(*j);
            }
            j->ok = !j->cancel;
        } catch (const img::Cancelled&) {
        } catch (const std::bad_alloc&) {
        }
        j->ms = static_cast<double>(clock.nsecsElapsed()) * 1e-6;
        // Livré au fil de l'interface ; l'objet détruit entre-temps, l'événement l'est aussi
        QMetaObject::invokeMethod(this, [this, id = j->id] { finish(id); }, Qt::QueuedConnection);
    });
}

void LivePreview::finish(uint64_t id)
{
    const auto at = std::find_if(jobs_.begin(), jobs_.end(), [id](const auto& job) { return job->id == id; });
    if (at == jobs_.end()) return; // arrêté par stop()
    const std::unique_ptr<Job> job = std::move(*at);
    jobs_.erase(at);
    job->thread.join();
    if (current_ == job.get()) current_ = nullptr;
    if (job->ok && !job->cancel && session_) {
        if (job->complete) completeMs_ = job->ms;
        for (const Region& r : job->regions) msPerMegapixel_[static_cast<size_t>(r.level)] = r.ms;
        if (job->show) job->show();
        else target_->show(job->made, job->changed);
        emit shown(job->complete, job->ms);
    }
    if (current_) return;
    if (wanted_) next();
    else if (!job->complete && job->revision == revision_) {
        if (hurried_) next();
        else rest_.start();
    }
    if (job->ok && !job->cancel && job->complete && job->revision == revision_) complete_ = revision_;
    if (settled()) emit idle();
}

// ---------------------------------------------------------------- dans le fil de calcul

// Un calcul abandonné peut s'arrêter pendant que le suivant commence
const img::Plane& LivePreview::base()
{
    const std::lock_guard lock(baseMutex_);
    if (!base_) base_ = target_->base();
    return *base_;
}

const LivePreview::Level& LivePreview::reduced(int level, bool under)
{
    std::vector<Level>& kept = under ? underLevels_ : levels_;
    const img::Plane& whole = under ? *under_ : *base_;
    while (static_cast<int>(kept.size()) < level) {
        const int k = static_cast<int>(kept.size()) + 1;
        const img::Rect from = extent(k - 1), to = extent(k);
        Level made{to.w, to.h, std::vector<uint8_t>(static_cast<size_t>(to.w) * static_cast<size_t>(to.h) * 4), {}};
        const img::Rect origin = bounds_.translated(-whole.x, -whole.y);
        const Level* below = kept.empty() ? nullptr : &kept.back();
        const size_t stride = static_cast<size_t>(from.w) * 4;
        // Moyenne de 2 × 2 pixels, comme la pyramide de la vue
        img::parallelFor(static_cast<size_t>(to.h), [&](size_t y) {
            std::vector<uint8_t> two(below ? 0 : stride * 2);
            const int y0 = static_cast<int>(y) * 2, y1 = std::min(y0 + 1, from.h - 1);
            const uint8_t *a, *b;
            if (below) {
                a = &below->px[static_cast<size_t>(y0) * stride];
                b = &below->px[static_cast<size_t>(y1) * stride];
            } else {
                whole.pixels.readRect({origin.x, origin.y + y0, from.w, y1 - y0 + 1}, two.data(), static_cast<std::ptrdiff_t>(stride));
                a = two.data();
                b = y1 > y0 ? a + stride : a;
            }
            uint8_t* o = &made.px[y * static_cast<size_t>(to.w) * 4];
            for (int x = 0; x < to.w; ++x, o += 4) {
                const int l = 8 * x, r = 4 * std::min(2 * x + 1, from.w - 1);
                for (int c = 0; c < 4; ++c) o[c] = static_cast<uint8_t>((a[l + c] + a[r + c] + b[l + c] + b[r + c] + 2) >> 2);
            }
        });
        if (!target_->mask.empty() && !under) {
            std::vector<uint8_t> cover(static_cast<size_t>(to.w) * static_cast<size_t>(to.h));
            img::parallelFor(static_cast<size_t>(to.h), [&](size_t y) {
                std::vector<uint8_t> row(static_cast<size_t>(bounds_.w));
                target_->mask.readRow(bounds_.y + (static_cast<int>(y) << k), bounds_.x, bounds_.w, row.data());
                for (size_t x = 0; x < static_cast<size_t>(to.w); ++x) cover[y * static_cast<size_t>(to.w) + x] = row[x << k];
            });
            made.selection = img::Mask::fromBytes(to.w, to.h, cover.data(), to.w);
        }
        kept.push_back(std::move(made));
    }
    return kept[static_cast<size_t>(level) - 1];
}

void LivePreview::compute(Job& job)
{
    job.made = base();
    if (target_->under && !under_) under_ = target_->under();
    for (const Region& r : job.regions) // construites une fois : hors du temps mesuré
        if (r.level > 0 && !r.picture) {
            reduced(r.level);
            if (under_) reduced(r.level, true);
        }
    for (Region& r : job.regions) {
        computeRegion(r, job.made.pixels);
        job.changed = job.changed.united(img::Rect{r.area.x << r.level, r.area.y << r.level, r.area.w << r.level, r.area.h << r.level}.intersected(bounds_));
    }
}

void LivePreview::computeRegion(Region& region, img::TileBuffer& out)
{
    QElapsedTimer clock;
    clock.start();
    const int level = region.level;
    const img::Rect area = region.area;
    const size_t stride = static_cast<size_t>(area.w) * 4;
    if (region.picture) {
        std::vector<uint8_t> px(stride * static_cast<size_t>(area.h));
        region.picture(area, px.data(), static_cast<std::ptrdiff_t>(stride));
        put(area, level, px, out);
        region.ms = static_cast<double>(clock.nsecsElapsed()) * 1e-6 / std::max(0.05, megapixels(contextOf(area, level, region.overlap)));
        return;
    }
    const img::Rect context = contextOf(area, level, region.overlap), all = extent(level);
    const img::Rect origin = bounds_.translated(-base_->x, -base_->y); // le document dans le calque
    const Level* const from = level ? &reduced(level) : nullptr;
    const img::Mask& mask = from ? from->selection : target_->mask;
    if (!target_->mask.empty() && mask.empty()) return; // trop petite pour cette réduction

    // Un calque qui n'a que les pixels lus : le filtre ne sait rien du reste
    img::Plane part;
    part.pixels.setFillValue(base_->pixels.fillValue());
    part.pixels.setColor(base_->pixels.color());
    std::vector<uint8_t> px;
    if (from) {
        part.pixels.writeRect(context, &from->px[(static_cast<size_t>(context.y) * static_cast<size_t>(from->w) + static_cast<size_t>(context.x)) * 4],
                              static_cast<std::ptrdiff_t>(from->w) * 4);
    } else {
        px.resize(static_cast<size_t>(context.w) * static_cast<size_t>(context.h) * 4);
        base_->pixels.readRect(context.translated(origin.x, origin.y), px.data(), static_cast<std::ptrdiff_t>(context.w) * 4);
        part.pixels.writeRect(context, px.data(), static_cast<std::ptrdiff_t>(context.w) * 4);
    }
    const bool dose = !mask.empty() && !target_->masksFilter;
    std::vector<uint8_t> before(dose ? stride * static_cast<size_t>(area.h) : 0);
    if (dose && !under_) part.pixels.readRect(area, before.data(), static_cast<std::ptrdiff_t>(stride));
    else if (dose && level == 0) under_->pixels.readRect(area.translated(bounds_.x - under_->x, bounds_.y - under_->y), before.data(), static_cast<std::ptrdiff_t>(stride));
    else if (dose) {
        const Level& hidden = reduced(level, true);
        for (int y = 0; y < area.h; ++y)
            std::copy_n(&hidden.px[(static_cast<size_t>(area.y + y) * static_cast<size_t>(hidden.w) + static_cast<size_t>(area.x)) * 4], stride, &before[static_cast<size_t>(y) * stride]);
    }
    region.filter(part, img::FilterArea(context, target_->content.empty() ? img::Rect{} : reducedRect(target_->content, level), all), dose ? img::Mask{} : mask);
    px.resize(stride * static_cast<size_t>(area.h));
    part.pixels.readRect(area, px.data(), static_cast<std::ptrdiff_t>(stride));
    if (dose) {
        img::parallelFor(static_cast<size_t>(area.h), [&](size_t y) {
            std::vector<uint8_t> cover(static_cast<size_t>(area.w));
            mask.readRow(area.y + static_cast<int>(y), area.x, area.w, cover.data());
            uint8_t* o = &px[y * stride];
            const uint8_t* in = &before[y * stride];
            for (size_t i = 0; i < stride; ++i) o[i] = static_cast<uint8_t>((in[i] * (255 - cover[i / 4]) + o[i] * cover[i / 4] + 127) / 255);
        });
    }

    put(area, level, px, out);
    region.ms = static_cast<double>(clock.nsecsElapsed()) * 1e-6 / std::max(0.05, megapixels(context));
}

// Chaque pixel réduit remplit son carré : la pyramide de la vue y retrouve le pixel calculé
void LivePreview::put(const img::Rect& area, int level, const std::vector<uint8_t>& px, img::TileBuffer& out) const
{
    const size_t stride = static_cast<size_t>(area.w) * 4;
    const img::Rect origin = bounds_.translated(-base_->x, -base_->y); // le document dans le calque
    const img::Rect dest = img::Rect{area.x << level, area.y << level, area.w << level, area.h << level}.intersected({0, 0, bounds_.w, bounds_.h}).translated(origin.x, origin.y);
    struct Place {
        int tx, ty;
        std::shared_ptr<img::Tile> fresh;
        img::Tile* tile;
    };
    std::vector<Place> places;
    for (int ty = floorDiv(dest.y, img::kTile); ty * img::kTile < dest.bottom(); ++ty)
        for (int tx = floorDiv(dest.x, img::kTile); tx * img::kTile < dest.right(); ++tx) {
            const img::Rect tile{tx * img::kTile, ty * img::kTile, img::kTile, img::kTile};
            places.push_back({tx, ty, nullptr, tile.intersected(dest) == tile ? nullptr : &out.writable(tx, ty)});
        }
    img::parallelFor(places.size(), [&](size_t i) {
        Place& p = places[i];
        if (!p.tile) p.fresh = std::make_shared<img::Tile>(), p.tile = p.fresh.get();
        const img::Rect r = img::Rect{p.tx * img::kTile, p.ty * img::kTile, img::kTile, img::kTile}.intersected(dest);
        const int left = r.x - p.tx * img::kTile, top = r.y - p.ty * img::kTile;
        int done = -1; // rangée réduite déjà écrite, sur la ligne d'avant
        for (int y = 0; y < r.h; ++y) {
            uint8_t* o = &p.tile->px[(static_cast<size_t>(top + y) * img::kTile + static_cast<size_t>(left)) * 4];
            const int row = ((r.y + y - origin.y) >> level) - area.y;
            if (row == done) {
                std::copy_n(o - static_cast<size_t>(img::kTile) * 4, static_cast<size_t>(r.w) * 4, o);
                continue;
            }
            done = row;
            const uint8_t* in = &px[static_cast<size_t>(row) * stride];
            const int x0 = r.x - origin.x;
            if (level == 0) std::copy_n(in + static_cast<size_t>(x0 - area.x) * 4, static_cast<size_t>(r.w) * 4, o);
            else
                for (int x = 0; x < r.w; ++x, o += 4) std::copy_n(in + static_cast<size_t>(((x0 + x) >> level) - area.x) * 4, 4, o);
        }
    });
    for (Place& p : places)
        if (p.fresh) out.setTile(p.tx, p.ty, std::move(p.fresh));
}

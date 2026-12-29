#include "pluginpreview.h"

#include "canvaswidget.h"
#include "fullwindow.h"
#include "icons.h"
#include "session.h"

#include "core/colormanage.h"
#include "core/document.h"
#include "core/parallel.h"

#include <QAbstractSpinBox>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace {

constexpr double kInteractiveMs = 120; // au-delà, un calcul plus grossier est montré d'abord
constexpr double kFluidMs = 50;        // au-delà, le temps d'un geste, la version réduite si elle ressemble au résultat
constexpr double kLongMs = 500;        // au-delà, un calcul dont les réglages ont changé est abandonné à la fin du geste
constexpr int kStaleMs = 150;          // sans autre changement pendant ce temps, le geste est fini

// Moyenne de 2 × 2 pixels (prémultipliés) ; au bord, le dernier pixel compte double
QImage halved(const QImage& in)
{
    const int w = (in.width() + 1) / 2, h = (in.height() + 1) / 2;
    QImage out(w, h, QImage::Format_RGBA8888_Premultiplied);
    uint8_t* dst = out.bits();
    const uint8_t* src = in.constBits();
    const auto dstStride = out.bytesPerLine(), srcStride = in.bytesPerLine();
    img::parallelFor(static_cast<size_t>(h), [&](size_t row) {
        const int y = static_cast<int>(row);
        const uint8_t* a = src + 2 * y * srcStride;
        const uint8_t* b = src + std::min(2 * y + 1, in.height() - 1) * srcStride;
        uint8_t* o = dst + y * dstStride;
        for (int x = 0; x < w; ++x) {
            const int l = 8 * x, r = 4 * std::min(2 * x + 1, in.width() - 1);
            for (int c = 0; c < 4; ++c) o[4 * x + c] = static_cast<uint8_t>((a[l + c] + a[r + c] + b[l + c] + b[r + c] + 2) / 4);
        }
    });
    return out;
}

// La même moyenne sur les couches d'un document (n par pixel, alpha en dernier, non prémultiplié) ; read(y, rangée) lit une
// rangée de l'image w × h
template <class Read> std::vector<float> halvedNative(int w, int h, size_t n, const Read& read)
{
    const int ow = (w + 1) / 2, oh = (h + 1) / 2;
    std::vector<float> out(static_cast<size_t>(ow) * static_cast<size_t>(oh) * n);
    img::parallelFor(static_cast<size_t>(oh), [&](size_t row) {
        std::vector<float> two(static_cast<size_t>(w) * n * 2);
        const int y = static_cast<int>(row) * 2;
        float* const second = &two[static_cast<size_t>(w) * n];
        read(y, two.data());
        read(std::min(y + 1, h - 1), second);
        float* o = &out[row * static_cast<size_t>(ow) * n];
        for (int x = 0; x < ow; ++x, o += n) {
            const size_t l = static_cast<size_t>(2 * x) * n, r = static_cast<size_t>(std::min(2 * x + 1, w - 1)) * n;
            for (const float* p : {&two[l], &two[r], second + l, second + r}) {
                for (size_t c = 0; c + 1 < n; ++c) o[c] += p[c] * p[n - 1];
                o[n - 1] += p[n - 1];
            }
            for (size_t c = 0; c + 1 < n; ++c) o[c] = o[n - 1] > 0 ? o[c] / o[n - 1] : 0;
            o[n - 1] /= 4;
        }
    });
    return out;
}

img::Rect intersect(const img::Rect& a, const img::Rect& b)
{
    const int x0 = std::max(a.x, b.x), y0 = std::max(a.y, b.y), x1 = std::min(a.right(), b.right()), y1 = std::min(a.bottom(), b.bottom());
    return x0 < x1 && y0 < y1 ? img::Rect{x0, y0, x1 - x0, y1 - y0} : img::Rect{};
}

} // namespace

PluginPreview::PluginPreview(Session* session, Process process) : PluginPreview(session, nullptr)
{
    process_ = std::move(process);
    if (process_.split) selection_ = {}, keepAlpha_ = true;
}

PluginPreview::PluginPreview(Session* session, std::shared_ptr<img::plugin::Plugin> plugin)
    : plugin_(std::move(plugin)), bounds_(session->doc().bounds()), selection_(session->smartFilterPending() ? img::Mask() : session->doc().selection()), keepAlpha_(session->filterKeepsAlpha())
{
    setObjectName(QStringLiteral("pluginPreview"));
    setMouseTracking(true);
    setMinimumSize(420, 320);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setAttribute(Qt::WA_OpaquePaintEvent);
    // Sur un objet dynamique : ce que reçoit le filtre ; la sélection n'y est qu'un masque filtrant
    const std::optional<img::Plane> input = session->filterInput();
    const img::Plane* target = &*input;
    QImage full(bounds_.w, bounds_.h, QImage::Format_RGBA8888_Premultiplied);
    target->pixels.readRect(bounds_.translated(-target->x, -target->y), full.bits(), full.bytesPerLine());
    if (plugin_) planes_ = session->filterPlanes();
    if (plugin_ && !plugin_->filterFactory() && planes_ > 1 && !plugin_->manifest().layerCopy) color_ = target->pixels.color();
    if (color_) target_.pixels = target->pixels, target_.x = target->x, target_.y = target->y;
    if (plugin_ && plugin_->filterFactory()) {
        ffRect_ = {0, 0, bounds_.w, bounds_.h};
        if (!selection_.empty()) ffRect_ = intersect(ffRect_, selection_.bounds().translated(-bounds_.x, -bounds_.y));
        ffInput_.resize(static_cast<size_t>(ffRect_.w) * static_cast<size_t>(ffRect_.h) * 4);
        img::parallelFor(static_cast<size_t>(ffRect_.h), [&](size_t y) {
            const uint8_t* in = full.constScanLine(ffRect_.y + static_cast<int>(y)) + 4 * ffRect_.x;
            uint8_t* o = &ffInput_[y * static_cast<size_t>(ffRect_.w) * 4];
            for (int x = 0; x < ffRect_.w; ++x, in += 4, o += 4) {
                const int a = in[3];
                for (int c = 0; c < 3; ++c) o[c] = a ? static_cast<uint8_t>(std::min(255L, std::lround(in[c] * 255.0 / a))) : 0;
                o[3] = static_cast<uint8_t>(a);
            }
        });
    }
    levels_.push_back(std::move(full));
    while (std::max(levels_.back().width(), levels_.back().height()) > 256) {
        if (color_) {
            const auto n = static_cast<size_t>(color_->format.channels());
            const int w = levels_.back().width(), h = levels_.back().height();
            exact_.push_back(halvedNative(w, h, n, [&](int y, float* row) {
                if (exact_.empty()) img::readNative(target_.pixels, *color_, {bounds_.x - target_.x, bounds_.y - target_.y + y, w, 1}, row);
                else std::copy_n(&exact_.back()[static_cast<size_t>(y) * static_cast<size_t>(w) * n], static_cast<size_t>(w) * n, row);
            }));
        }
        levels_.push_back(halved(levels_.back()));
    }

    refine_.setSingleShot(true);
    refine_.setInterval(60);
    connect(&refine_, &QTimer::timeout, this, &PluginPreview::next);
    stale_.setSingleShot(true);
    stale_.setInterval(kStaleMs);
    connect(&stale_, &QTimer::timeout, this, [this] {
        if (job_ && job_->revision != revision_) job_->cancel = true;
    });
    busy_.setSingleShot(true);
    busy_.setInterval(300);
    connect(&busy_, &QTimer::timeout, this, [this] {
        showBusy_ = true;
        update();
    });
}

PluginPreview::~PluginPreview()
{
    if (!job_) return;
    job_->cancel = true;
    job_->thread.join();
}

// ---------------------------------------------------------------- vue

double PluginPreview::zoom() const { return scale_ * devicePixelRatioF(); }

QRectF PluginPreview::docRect() const { return {origin_, QSizeF(bounds_.w, bounds_.h) * scale_}; }

QRectF PluginPreview::viewRect(const img::Rect& r, int level) const
{
    const double s = scale_ * (1 << level);
    return {origin_ + QPointF(r.x, r.y) * s, QSizeF(r.w, r.h) * s};
}

void PluginPreview::fit()
{
    if (bounds_.empty() || width() < 30 || height() < 30) return;
    scale_ = std::min({(width() - 20.0) / bounds_.w, (height() - 20.0) / bounds_.h, fitLimit_ / devicePixelRatioF()});
    origin_ = QPointF((width() - bounds_.w * scale_) / 2, (height() - bounds_.h * scale_) / 2);
    fitted_ = true;
    moved();
}

void PluginPreview::zoomAt(QPointF at, double factor)
{
    const QPointF doc = toDoc(at);
    scale_ = std::clamp(scale_ * factor, 0.01, 32.0);
    origin_ = at - doc * scale_;
    fitted_ = false;
    moved();
}

void PluginPreview::zoomTo(double scale) { zoomAt(QPointF(width() / 2.0, height() / 2.0), scale / zoom()); }

// Après un zoom ou un déplacement : l'image ne sort jamais entièrement de la vue
void PluginPreview::moved()
{
    const double w = bounds_.w * scale_, h = bounds_.h * scale_, keep = 60;
    origin_.setX(std::clamp(origin_.x(), keep - w, std::max(keep - w, width() - keep)));
    origin_.setY(std::clamp(origin_.y(), keep - h, std::max(keep - h, height() - keep)));
    update();
    emit zoomChanged();
    request();
}

void PluginPreview::setSplit(double fraction)
{
    split_ = std::clamp(fraction, 0.0, 1.0);
    update();
}

void PluginPreview::setCompared(bool on)
{
    compared_ = on;
    update();
}

void PluginPreview::setEffectShown(bool on)
{
    effect_ = on;
    update();
    if (on) request();
}

void PluginPreview::setParams(const img::json::Value& params)
{
    params_ = params;
    ++revision_;
    request();
}

QColor PluginPreview::resultAt(QPoint doc) const
{
    const int level = result_ ? result_->level : 0;
    const QPoint at(doc.x() >> level, doc.y() >> level);
    if (result_ && !result_->image.isNull()) {
        const img::Rect& a = result_->area;
        if (at.x() >= a.x && at.y() >= a.y && at.x() < a.right() && at.y() < a.bottom()) return result_->image.pixelColor(at.x() - a.x, at.y() - a.y);
    }
    return levels_[static_cast<size_t>(level)].pixelColor(at);
}

QColor PluginPreview::leftAt(QPoint doc) const
{
    if (!result_ || result_->left.isNull()) return {};
    return result_->left.pixelColor((doc.x() >> result_->level) - result_->area.x, (doc.y() >> result_->level) - result_->area.y);
}

// ---------------------------------------------------------------- calcul

// Le niveau réduit le plus proche de la résolution affichée (au plus 2 fois moins fin en surface), sans faire
// passer une longueur « px » sous son minimum
int PluginPreview::targetLevel() const
{
    if (!plugin_ && !process_.split) return 0; // calcul fourni : en pleine taille
    return seenLevel(process_.smallest ? process_.smallest(params_) : 0.0);
}

int PluginPreview::seenLevel(double smallest) const
{
    const double seen = std::min(1.0, zoom() * 0.7);
    const double wanted = plugin_ ? plugin_->manifest().previewScale(params_, seen) : std::min(1.0, std::max(seen, smallest));
    int level = 0;
    while (level + 1 < static_cast<int>(levels_.size()) && 1.0 / (2 << level) >= wanted) ++level;
    return level;
}

// La partie visible et sélectionnée, agrandie de grow fois la vue de chaque côté, dans l'image réduite
img::Rect PluginPreview::wantedArea(int level, double grow) const
{
    const QPointF margin(width() * grow, height() * grow);
    const QPointF a = toDoc(QPointF(0, 0) - margin), b = toDoc(QPointF(width(), height()) + margin);
    const double s = 1.0 / (1 << level);
    const auto reduced = [s](double x0, double y0, double x1, double y1) {
        const int x = static_cast<int>(std::floor(x0 * s)), y = static_cast<int>(std::floor(y0 * s));
        return img::Rect{x, y, static_cast<int>(std::ceil(x1 * s)) - x, static_cast<int>(std::ceil(y1 * s)) - y};
    };
    const QImage& im = levels_[static_cast<size_t>(level)];
    img::Rect area = intersect(reduced(a.x(), a.y(), b.x(), b.y()), {0, 0, im.width(), im.height()});
    if (!selection_.empty()) {
        const img::Rect sel = selection_.bounds();
        area = intersect(area, reduced(sel.x - bounds_.x, sel.y - bounds_.y, sel.right() - bounds_.x, sel.bottom() - bounds_.y));
    }
    return area;
}

bool PluginPreview::covers(int level, const img::Rect& area) const
{
    if (!result_ || result_->revision != revision_ || result_->level > level) return false;
    const img::Rect& r = result_->area;
    const int k = level - result_->level;
    return area.empty() || ((area.x << k) >= r.x && (area.y << k) >= r.y && std::min(area.right() << k, levels_[static_cast<size_t>(result_->level)].width()) <= r.right()
                            && std::min(area.bottom() << k, levels_[static_cast<size_t>(result_->level)].height()) <= r.bottom());
}

void PluginPreview::request()
{
    if (!effect_ || width() < 30 || params_.isNull()) return;
    wanted_ = true;
    refine_.stop();
    if (job_) {
        // Un affinage cède la place ; un calcul interactif va au bout pour que l'image suive le curseur, mais trop long
        // il ne retarde pas le dernier réglage une fois le geste fini
        if (job_->refining) {
            // Sauf s'il donne justement ce qui est demandé (la vue n'a changé que de taille ou de place)
            const img::Rect want = wantedArea(job_->level, 0);
            if (job_->revision != revision_ || job_->level != targetLevel() || want.intersected(job_->area) != want) job_->cancel = true;
        }
        else if (!plugin_ && job_->revision != revision_ && job_->expected > kLongMs) stale_.start();
        return;
    }
    next();
}

void PluginPreview::stop()
{
    stopped_ = true;
    wanted_ = false;
    refine_.stop();
    stale_.stop();
    if (job_) job_->cancel = true;
}

void PluginPreview::next()
{
    if (job_ || stopped_) return;
    const int target = targetLevel();
    if (wanted_) {
        wanted_ = false;
        if (covers(target, wantedArea(target, 0))) {
            // La vue a bougé pendant un calcul qui suffit : il n'y a plus rien en cours
            busy_.stop();
            showBusy_ = false;
            refine_.start();
            update();
            return;
        }
        int level = target;
        const bool reducible = process_.reduced && process_.smallest;
        const double minimum = reducible ? process_.smallest(params_) : plugin_ ? plugin_->manifest().previewScale(params_, 0) : process_.split && process_.smallest ? process_.smallest(params_) / 2 : 1.0; // un cran de moins, le temps du geste
        const auto expected = [&](int l) {
            const img::Rect a = wantedArea(l, 0);
            return static_cast<double>(a.w) * a.h * 1e-6 * msPerMegapixel_;
        };
        // La version réduite : jusqu'à la résolution affichée dès que la pleine taille traîne, un cran de moins si besoin
        const int seen = reducible ? seenLevel(minimum) : target;
        while (level < seen && expected(level) > kFluidMs) ++level;
        while (level >= seen && level < seen + (reducible ? 1 : 2) && level + 1 < static_cast<int>(levels_.size()) && 1.0 / (2 << level) >= minimum && expected(level) > kInteractiveMs) ++level;
        start(level, wantedArea(level, 0), false);
        return;
    }
    // Au repos : la pleine finesse, et un peu plus que la vue pour que les déplacements soient immédiats
    const img::Rect area = wantedArea(target, 0.2);
    if (!covers(target, area)) start(target, area, true);
}

void PluginPreview::start(int level, const img::Rect& area, bool refining)
{
    job_ = std::make_unique<Job>();
    job_->refining = refining;
    job_->level = level;
    job_->area = area;
    job_->revision = revision_;
    job_->expected = static_cast<double>(area.w) * area.h * 1e-6 * msPerMegapixel_;
    if (!busy_.isActive() && !showBusy_) busy_.start();
    Job* job = job_.get();
    job->thread = std::thread(img::withColorSettings([this, job, level, area, params = params_, revision = revision_] {
        QElapsedTimer clock;
        clock.start();
        Result r = compute(level, area, params, job->cancel);
        r.revision = revision;
        r.ms = static_cast<double>(clock.nsecsElapsed()) * 1e-6;
        // Livré au fil de l'interface ; la vue détruite entre-temps, l'événement l'est aussi
        QMetaObject::invokeMethod(this, [this, r = std::move(r)]() mutable { finish(std::move(r)); }, Qt::QueuedConnection);
    }));
}

void PluginPreview::finish(Result r)
{
    const bool cancelled = job_->cancel;
    job_->thread.join();
    job_.reset();
    if (!cancelled) {
        error_ = r.error;
        const double mpx = static_cast<double>(r.area.w) * r.area.h * 1e-6;
        if (r.ok && mpx > 0.05) msPerMegapixel_ = r.ms / mpx;
        if (!r.ok) r.image = r.left = {}; // l'original ; l'erreur est écrite sur la vue
        const double ms = r.ms;
        // Au repos, après une version réduite, c'est encore un résultat ; un simple débord de la vue n'en est pas un
        const int target = targetLevel();
        const bool known = covers(target, wantedArea(target, 0));
        result_ = std::move(r);
        if (result_->ok && !known) emit computed(ms);
        else emit computing(100);
    }
    if (!wanted_) {
        // Pas d'affinage après une erreur : il échouerait aussi
        if (!error_) refine_.start();
        const int target = targetLevel();
        if (error_ || covers(target, wantedArea(target, 0))) {
            busy_.stop();
            showBusy_ = false;
        }
    }
    update();
    if (wanted_) next();
}

// Dans le fil de calcul : ne lit que des membres fixés à la construction (computing est livré au fil de l'interface)
PluginPreview::Result PluginPreview::compute(int level, img::Rect area, const img::json::Value& params, const std::atomic<bool>& cancel)
{
    Result out;
    out.level = level;
    out.area = area;
    if (area.empty()) {
        out.ok = true;
        return out;
    }
    const QImage& source = levels_[static_cast<size_t>(level)];
    img::Rect context, clip;
    img::FloatImage px;
    img::plugin::Error e;
    const auto read = [&] {
        px.resize(static_cast<size_t>(context.w) * static_cast<size_t>(context.h) * 4);
        img::parallelFor(static_cast<size_t>(context.h), [&](size_t y) {
            const uint8_t* in = source.constScanLine(context.y + static_cast<int>(y)) + 4 * context.x;
            float* o = &px[y * static_cast<size_t>(context.w) * 4];
            for (int x = 0; x < context.w; ++x, in += 4, o += 4) {
                const float a = in[3] / 255.0f;
                for (int c = 0; c < 3; ++c) o[c] = a > 0 ? std::min(1.0f, in[c] / 255.0f / a) : 0.0f;
                o[3] = a;
            }
        });
    };
    out.image = QImage(area.w, area.h, QImage::Format_RGBA8888_Premultiplied);
    if (process_.split) out.left = out.image.copy();
    // Comme img::applyFilter : alpha gardé si la transparence est verrouillée, résultat dosé par la sélection
    uint8_t* bits = out.image.bits();
    uint8_t* leftBits = process_.split ? out.left.bits() : nullptr;
    const auto stride = out.image.bytesPerLine();
    const auto storeIn = [&](const img::Rect& part, const img::FloatImage& px, uint8_t* bits) { // une bande de area, calculée dans px
        img::parallelFor(static_cast<size_t>(part.h), [&](size_t y) {
            const int row = part.y + static_cast<int>(y);
            const uint8_t* in = source.constScanLine(row) + 4 * part.x;
            const float* p = &px[(static_cast<size_t>(clip.y) + y) * static_cast<size_t>(context.w) * 4 + static_cast<size_t>(clip.x) * 4];
            uint8_t* o = bits + static_cast<std::ptrdiff_t>(row - area.y) * stride;
            std::vector<uint8_t> cover;
            if (!selection_.empty()) {
                cover.resize(static_cast<size_t>(part.w) << level);
                selection_.readRow(bounds_.y + (row << level), bounds_.x + (part.x << level), static_cast<int>(cover.size()), cover.data());
            }
            for (int x = 0; x < part.w; ++x, in += 4, p += 4, o += 4) {
                const float a = keepAlpha_ ? in[3] / 255.0f : std::clamp(p[3], 0.0f, 1.0f);
                const float s = cover.empty() ? 1.0f : cover[static_cast<size_t>(x) << level] / 255.0f;
                for (int c = 0; c < 4; ++c) {
                    const float v = 255 * (c == 3 ? a : p[c] * a);
                    o[c] = static_cast<uint8_t>(in[c] + (v - in[c]) * s + 0.5f);
                }
            }
        });
    };
    const auto store = [&](const img::Rect& part) { storeIn(part, px, bits); };
    if (!plugin_) {
        int overlap = process_.overlap ? std::max(0, process_.overlap(params)) : 0;
        if (process_.split) overlap = (overlap >> level) + 2;
        else if (level > 0) overlap = std::max(0, process_.reducedOverlap(1.0 / (1 << level), params));
        const auto grow = [](int v, int by) { return static_cast<int>(std::clamp<long>(static_cast<long>(v) + by, -(1L << 28), 1L << 28)); };
        // Par bandes quand le filtre ne lit pas trop loin : un grand calcul s'arrête vite et montre son avancement
        const int band = std::max(384, grow(overlap, 3 * overlap));
        for (int y = 0; y < area.h; y += band) {
            if (cancel) return out;
            const img::Rect part{area.x, area.y + y, area.w, area.h - y < band * 3 / 2 ? area.h - y : band};
            context = intersect({grow(part.x, -overlap), grow(part.y, -overlap), grow(part.w, 2 * overlap), grow(part.h, 2 * overlap)},
                                {0, 0, source.width(), source.height()});
            read();
            clip = part.translated(-context.x, -context.y);
            try {
                const img::CancelScope scope(&cancel);
                if (process_.split) {
                    img::FloatImage left = px;
                    process_.split(left, px, context.w, context.h, 1.0 / (1 << level), params);
                    storeIn(part, left, leftBits);
                } else if (level > 0) {
                    process_.reduced(px, context, {0, 0, source.width(), source.height()}, 1.0 / (1 << level), params);
                } else {
                    process_.apply(px, context.translated(bounds_.x, bounds_.y), params);
                }
            } catch (const img::Cancelled&) {
                return out;
            }
            store(part);
            if (part.bottom() >= area.bottom()) break;
            emit computing((part.bottom() - area.y) * 100 / area.h);
        }
        out.ok = true;
        return out;
    } else if (plugin_->filterFactory()) {
        // Un pixel de la pleine taille par pixel affiché (comme FilterFoundry) : x, y, X, Y et src() gardent leur sens
        std::vector<uint8_t> o(static_cast<size_t>(area.w) * static_cast<size_t>(area.h) * 4);
        if (!plugin_->applySampled(ffInput_.data(), ffRect_.w, ffRect_.h, planes_, params, (area.x << level) - ffRect_.x,
                                   (area.y << level) - ffRect_.y, area.w, area.h, 1 << level, o.data(), &e, &cancel)) {
            out.error = e;
            return out;
        }
        context = area;
        clip = {0, 0, area.w, area.h};
        px.resize(o.size());
        for (size_t i = 0; i < o.size(); ++i) px[i] = o[i] / 255.0f;
    } else {
        const img::plugin::Manifest& m = plugin_->manifest();
        context = intersect({area.x - m.overlap, area.y - m.overlap, area.w + 2 * m.overlap, area.h + 2 * m.overlap}, {0, 0, source.width(), source.height()});
        img::PixelFormat format;
        const size_t count = static_cast<size_t>(context.w) * static_cast<size_t>(context.h);
        if (color_) {
            format = color_->format;
            const auto n = static_cast<size_t>(format.channels()), w = static_cast<size_t>(context.w);
            px.resize(count * n);
            if (level == 0) {
                img::readNative(target_.pixels, *color_, context.translated(bounds_.x - target_.x, bounds_.y - target_.y), px.data());
            } else {
                const std::vector<float>& in = exact_[static_cast<size_t>(level) - 1];
                for (size_t y = 0; y < static_cast<size_t>(context.h); ++y)
                    std::copy_n(&in[((static_cast<size_t>(context.y) + y) * static_cast<size_t>(source.width()) + static_cast<size_t>(context.x)) * n], w * n, &px[y * w * n]);
            }
        } else {
            read();
        }
        if (planes_ == 1) { // masque, couche alpha : une seule couche
            format = {img::ColorMode::Grayscale, img::SampleType::U8, true};
            for (size_t i = 0; i < count; ++i) px[i] = px[i * 4];
            px.resize(count);
        }
        const double scale = 1.0 / (1 << level);
        clip = area.translated(-context.x, -context.y);
        if (!plugin_->apply(px, context.w, context.h, context.x, context.y, source.width(), source.height(), m.scaled(params, scale), &e, &clip, &cancel, 4, format)) {
            out.error = e;
            return out;
        }
        if (color_ || planes_ == 1) { // montré en RVB
            const img::FloatImage in = std::move(px);
            px.assign(count * 4, 1.f);
            const size_t n = in.size() / std::max<size_t>(1, count);
            img::parallelFor(static_cast<size_t>(context.h), [&](size_t y) {
                for (size_t i = y * static_cast<size_t>(context.w), end = i + static_cast<size_t>(context.w); i < end; ++i) {
                    float* o = &px[i * 4];
                    if (!color_) {
                        std::fill_n(o, 3, in[i]);
                        continue;
                    }
                    const img::Rgba8 p = img::proxyPixel(*color_, &in[i * n]);
                    const float v[3] = {float(p.r), float(p.g), float(p.b)};
                    for (size_t c = 0; c < 3; ++c) o[c] = p.a ? std::min(1.f, v[c] / float(p.a)) : 0.f;
                    o[3] = p.a / 255.f;
                }
            });
        }
    }
    store(area);
    out.ok = true;
    return out;
}

// ---------------------------------------------------------------- dessin

void PluginPreview::drawSide(QPainter& p, const QRectF& clip, bool after) const
{
    if (clip.isEmpty()) return;
    p.save();
    p.setClipRect(clip);
    // Damier sous la transparence
    const int c = 8;
    const QRect tiles = clip.toAlignedRect();
    for (int y = tiles.top() / c; y <= tiles.bottom() / c; ++y)
        for (int x = tiles.left() / c; x <= tiles.right() / c; ++x) p.fillRect(x * c, y * c, c, c, ((x + y) & 1) ? QColor(204, 204, 204) : Qt::white);
    p.setRenderHint(QPainter::SmoothPixmapTransform, zoom() < 2);

    const QImage* made = !result_ || !effect_ ? nullptr : after ? &result_->image : &result_->left;
    const bool drawResult = made && !made->isNull();
    const QRectF where = drawResult ? viewRect(result_->area, result_->level) : QRectF();
    if (!drawResult || !where.contains(clip)) {
        p.save();
        if (drawResult) {
            QPainterPath around;
            around.addRect(clip);
            QPainterPath hole;
            hole.addRect(where);
            p.setClipPath(around.subtracted(hole));
        }
        const int level = targetLevel();
        const QImage& im = levels_[static_cast<size_t>(level)];
        // Seule la partie visible passe au peintre
        const double s = 1.0 / (scale_ * (1 << level));
        const QRectF seen((clip.topLeft() - origin_) * s, clip.size() * s);
        const img::Rect part = intersect({static_cast<int>(std::floor(seen.left())) - 1, static_cast<int>(std::floor(seen.top())) - 1,
                                          static_cast<int>(std::ceil(seen.width())) + 3, static_cast<int>(std::ceil(seen.height())) + 3},
                                         {0, 0, im.width(), im.height()});
        p.drawImage(viewRect(part, level), im, QRectF(part.x, part.y, part.w, part.h));
        p.restore();
    }
    if (drawResult) p.drawImage(where, *made);
    p.restore();
}

void PluginPreview::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.fillRect(rect(), QColor(40, 40, 40));
    const QRectF image = docRect().intersected(QRectF(rect()));
    const bool divided = effect_ && compared_;
    const double x = std::round(split_ * width());
    if (!divided) {
        drawSide(p, image, effect_);
    } else {
        drawSide(p, image.intersected(QRectF(0, 0, x, height())), false);
        drawSide(p, image.intersected(QRectF(x, 0, width() - x, height())), true);
    }
    const auto tag = [&](const QString& text, double left, double top) {
        const QRectF box(left, top, p.fontMetrics().horizontalAdvance(text) + 14, p.fontMetrics().height() + 6);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 150));
        p.drawRoundedRect(box, 4, 4);
        p.setPen(Qt::white);
        p.drawText(box, Qt::AlignCenter, text);
    };
    const auto widthOf = [&](const QString& text) { return p.fontMetrics().horizontalAdvance(text) + 14; };
    p.setRenderHint(QPainter::Antialiasing);
    if (divided) {
        const QString before = process_.split ? process_.leftName : tr("Avant"), after = process_.split ? process_.rightName : tr("Après");
        if (x > widthOf(before) + 24) tag(before, x - widthOf(before) - 12, 8);
        if (width() - x > widthOf(after) + 24) tag(after, x + 12, 8);
        p.setPen(QPen(QColor(0, 0, 0, 120), 3));
        p.drawLine(QPointF(x, 0), QPointF(x, height()));
        p.setPen(QPen(Qt::white, 1.5));
        p.drawLine(QPointF(x, 0), QPointF(x, height()));
        // Poignée : deux flèches
        const QPointF grip(std::clamp(x, 13.0, width() - 13.0), height() / 2.0);
        p.setPen(QPen(QColor(0, 0, 0, 120), 1));
        p.setBrush(Qt::white);
        p.drawEllipse(grip, 12, 12);
        p.setPen(QPen(QColor(50, 50, 50), 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        for (const int side : {-1, 1}) {
            const QPointF tip = grip + QPointF(7 * side, 0);
            p.drawLine(tip, tip + QPointF(-4 * side, -4));
            p.drawLine(tip, tip + QPointF(-4 * side, 4));
        }
    }
    if (effect_ && error_) {
        const QString text = QString::fromStdString(error_->text());
        const QRectF box = QRectF(rect()).adjusted(20, height() - 70, -20, -10);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(120, 20, 20, 220));
        p.drawRoundedRect(box, 4, 4);
        p.setPen(Qt::white);
        p.drawText(box.adjusted(8, 4, -8, -4), Qt::AlignCenter | Qt::TextWordWrap, text);
    } else if (effect_ && showBusy_) {
        tag(tr("Calcul…"), 8, height() - p.fontMetrics().height() - 14);
    }
}

// ---------------------------------------------------------------- gestes

void PluginPreview::resizeEvent(QResizeEvent*)
{
    if (fitted_) fit();
    else moved();
}

bool PluginPreview::onSplit(QPointF p) const
{
    if (!effect_ || !compared_) return false;
    const double x = split_ * width();
    if (std::abs(p.x() - x) <= 6) return true;
    return QLineF(p, QPointF(std::clamp(x, 13.0, width() - 13.0), height() / 2.0)).length() <= 14;
}

void PluginPreview::mousePressEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton && e->button() != Qt::MiddleButton) return;
    if (drag_ != Drag::None) return;
    from_ = e->position();
    const bool out = e->modifiers() & Qt::AltModifier;
    if (e->button() == Qt::LeftButton && space_ && (out || (e->modifiers() & Qt::ControlModifier))) {
        drag_ = Drag::Zoom;
        zoomOut_ = out;
        scrubbing_ = false;
        zoomFrom_ = scale_;
    } else drag_ = e->button() == Qt::LeftButton && !space_ && onSplit(from_) ? Drag::Split : adjust_ && effect_ && e->button() == Qt::LeftButton && !space_ ? Drag::Adjust : Drag::Pan;
    if (drag_ == Drag::Adjust) adjust_(true, 0);
    updateCursor(from_);
}

void PluginPreview::mouseMoveEvent(QMouseEvent* e)
{
    switch (drag_) {
    case Drag::None: updateCursor(e->position()); break;
    case Drag::Zoom: {
        // Un clic tremblé reste un clic
        if (!scrubbing_ && QLineF(e->position(), from_).length() < 4) break;
        scrubbing_ = true;
        zoomAt(from_, zoomFrom_ * std::pow(2.0, (e->position().x() - from_.x()) / 150.0) / scale_);
        break;
    }
    case Drag::Adjust: adjust_(false, e->position().x() - from_.x()); break;
    case Drag::Split: setSplit(e->position().x() / std::max(1, width())); break;
    case Drag::Pan:
        origin_ += e->position() - from_;
        from_ = e->position();
        fitted_ = false;
        moved();
        break;
    }
}

void PluginPreview::mouseReleaseEvent(QMouseEvent* e)
{
    if (std::exchange(drag_, Drag::None) == Drag::Zoom && !scrubbing_) zoomAt(from_, CanvasWidget::nextZoomStop(zoom(), !zoomOut_) / zoom());
    updateCursor(e->position());
}

void PluginPreview::updateCursor(QPointF p)
{
    const auto keys = QGuiApplication::queryKeyboardModifiers();
    const bool out = drag_ == Drag::Zoom ? zoomOut_ : bool(keys & Qt::AltModifier);
    if (drag_ == Drag::Zoom || (drag_ == Drag::None && space_ && (out || (keys & Qt::ControlModifier))))
        setCursor(QCursor(icons::pixmap(out ? QStringLiteral("zoom-out") : QStringLiteral("zoom-in"), 22, Qt::white), 9, 9));
    else if (drag_ == Drag::Pan) setCursor(Qt::ClosedHandCursor);
    else setCursor(drag_ == Drag::Split || (!space_ && onSplit(p)) ? Qt::SplitHCursor : adjust_ && effect_ && !space_ ? Qt::SizeHorCursor : Qt::OpenHandCursor);
}

// Espace agit dès que le pointeur est sur l'image, sauf pendant une saisie
void PluginPreview::enterEvent(QEnterEvent* e)
{
    QWidget* f = window()->focusWidget();
    if (wheelZooms_ && !qobject_cast<QAbstractSpinBox*>(f) && !qobject_cast<QLineEdit*>(f)) setFocus();
    QWidget::enterEvent(e);
}

void PluginPreview::keyPressEvent(QKeyEvent* e)
{
    if (wheelZooms_ && e->key() == Qt::Key_Space) {
        space_ = true;
        updateCursor(mapFromGlobal(QCursor::pos()));
    } else {
        QWidget::keyPressEvent(e);
        if (space_) updateCursor(mapFromGlobal(QCursor::pos())); // Ctrl ou Alt pressée après Espace
    }
}

void PluginPreview::keyReleaseEvent(QKeyEvent* e)
{
    if (!space_) {
        QWidget::keyReleaseEvent(e);
        return;
    }
    if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) space_ = false;
    updateCursor(mapFromGlobal(QCursor::pos()));
}

void PluginPreview::focusOutEvent(QFocusEvent* e)
{
    space_ = false;
    QWidget::focusOutEvent(e);
}

// Sur le séparateur : il revient au milieu
void PluginPreview::mouseDoubleClickEvent(QMouseEvent* e)
{
    if (e->button() == Qt::LeftButton && onSplit(e->position())) setSplit(0.5);
    else mousePressEvent(e);
}

void PluginPreview::wheelEvent(QWheelEvent* e)
{
    if (wheelZooms_) {
        QPointF pan;
        const double factor = fullwindow::wheel(e, *wheelZooms_, pan);
        if (factor != 1) {
            zoomAt(e->position(), factor);
        } else if (!pan.isNull()) {
            origin_ += pan;
            fitted_ = false;
            moved();
        }
    } else if (e->angleDelta().y() != 0) zoomAt(e->position(), std::pow(1.25, e->angleDelta().y() / 120.0));
    e->accept();
}

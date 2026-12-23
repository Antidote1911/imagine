#include "outlinedraft.h"

#include <algorithm>
#include <cmath>

namespace img {

namespace {
constexpr double kReach = 3; // pixels de la vue : fermer sur le premier point, ou recliquer le dernier

bool finite(Point2 p) { return std::isfinite(p.first) && std::isfinite(p.second); }
}

Point2 polygonStep(Point2 from, Point2 p)
{
    const double dx = p.first - from.first, dy = p.second - from.second, ax = std::abs(dx), ay = std::abs(dy);
    if (!finite({dx, dy}) || (dx == 0 && dy == 0)) return p;
    if (ay * 2 <= ax) return {p.first, from.second};
    if (ax * 2 <= ay) return {from.first, p.second};
    const double shorter = std::min(ax, ay);
    return {from.first + std::copysign(shorter, dx), from.second + std::copysign(shorter, dy)};
}

bool OutlineDraft::append(Point2 p)
{
    if (!points_.empty() && points_.back() == p) return false;
    points_.push_back(p);
    return true;
}

bool OutlineDraft::appendClicked(Point2 p)
{
    if (!append(p)) return false;
    clicked_.push_back(points_.size() - 1);
    return true;
}

// Polygonal : les touches du premier appui ne comptent plus tant qu'elles restent tenues (PhotoCraft #18115)
DraftKeys OutlineDraft::held(DraftKeys keys)
{
    if (kind_ != Kind::Polygonal) return keys;
    shiftHeld_ = shiftHeld_ && keys.shift;
    altHeld_ = altHeld_ && keys.alt;
    return {keys.shift && !shiftHeld_, keys.alt && !altHeld_};
}

Point2 OutlineDraft::step(Point2 at, DraftKeys keys) const
{
    return !points_.empty() && keys.shift && (kind_ == Kind::Lasso || !keys.alt) ? polygonStep(points_.back(), at) : at;
}

OutlineDraft::Step OutlineDraft::press(Point2 at, DraftKeys keys, double zoom, bool hasSelection)
{
    if (!finite(at)) return Step::None;
    if (!isOpen()) {
        const bool straight = keys.alt && !hasSelection;
        altStarted_ = keys.alt;
        intent_ = {keys.shift, keys.alt && !straight};
        points_.push_back(at);
        cursor_ = at;
        down_ = true;
        straight_ = kind_ == Kind::Polygonal || straight;
        altHeld_ = intent_.alt;
        shiftHeld_ = kind_ == Kind::Polygonal && intent_.shift;
        if (kind_ == Kind::Polygonal) following_ = 0;
        return Step::Started;
    }
    if (kind_ == Kind::Lasso)
        if (const Step ended = keysChanged(keys); ended == Step::Closed) return ended;
    keys = held(keys);
    if (hitsStart(at, zoom)) return close();
    if (!straight_) return Step::None;
    const Point2 vertex = step(at, keys);
    cursor_ = vertex;
    down_ = true;
    following_.reset();
    if (appendClicked(vertex) && kind_ == Kind::Polygonal) following_ = points_.size() - 1;
    return Step::Changed;
}

OutlineDraft::Step OutlineDraft::drag(Point2 at, DraftKeys keys)
{
    if (!down_) return hover(at, keys);
    if (!isOpen() || !finite(at)) return Step::None;
    keys = held(keys);
    if (kind_ == Kind::Polygonal && !keys.alt) {
        cursor_ = follow(at, keys);
        return Step::Changed;
    }
    following_.reset();
    // Le trait du Lasso reste libre avec Maj, qui ajoute à la sélection ; en segments droits, Maj aligne le point
    const Point2 p = kind_ == Kind::Lasso && !straight_ ? at : step(at, keys);
    append(p);
    cursor_ = p;
    return Step::Changed;
}

// Déplace le sommet que le relâchement posera, ou l'ajoute après un trait à main levée
Point2 OutlineDraft::follow(Point2 at, DraftKeys keys)
{
    if (!following_ || *following_ + 1 != points_.size()) {
        const Point2 vertex = step(at, keys);
        if (appendClicked(vertex)) following_ = points_.size() - 1;
        return vertex;
    }
    const size_t index = *following_;
    points_.pop_back();
    const Point2 vertex = step(at, keys);
    if (!append(vertex)) {
        std::erase_if(clicked_, [&](size_t i) { return i >= index; });
        following_.reset();
    }
    return vertex;
}

OutlineDraft::Step OutlineDraft::hover(Point2 at, DraftKeys keys)
{
    if (!isOpen() || !finite(at)) return Step::None;
    cursor_ = step(at, held(keys));
    return Step::Changed;
}

OutlineDraft::Step OutlineDraft::release(Point2 at, DraftKeys keys)
{
    if (!isDown()) return Step::None;
    keys = held(keys);
    down_ = false;
    if (finite(at)) {
        cursor_ = at;
        if (kind_ == Kind::Polygonal && !keys.alt) cursor_ = follow(at, keys);
    }
    following_.reset();
    if (!straight_) return close();
    retracted_ = false;
    lastRelease_ = finite(at) ? std::optional(at) : std::nullopt;
    return Step::Changed;
}

OutlineDraft::Step OutlineDraft::keysChanged(DraftKeys keys)
{
    if (kind_ == Kind::Polygonal) {
        held(keys);
        return Step::None;
    }
    if (!isOpen()) return Step::None;
    if (!keys.alt) altHeld_ = false;
    const bool was = straight_, now = keys.alt && !altHeld_;
    if (was && !now && !down_) {
        if (retracted_ && lastRelease_) append(*lastRelease_);
        return close();
    }
    if (!was && now && down_ && cursor_) appendClicked(*cursor_);
    straight_ = now;
    return was != now ? Step::Changed : Step::None;
}

OutlineDraft::Step OutlineDraft::moveTo(Point2 at)
{
    if (!isDown() || !finite(at)) return Step::None;
    const Point2 last = cursor_.value_or(points_.back());
    for (Point2& p : points_) p = {p.first + at.first - last.first, p.second + at.second - last.second};
    cursor_ = at;
    return Step::Changed;
}

OutlineDraft::Step OutlineDraft::close()
{
    if (!isOpen()) return Step::None;
    std::vector<Point2> points = std::move(points_);
    reset();
    closed_ = std::move(points);
    if (closed_.size() >= 3) return Step::Closed;
    return closed_.size() == 2 && kind_ == Kind::Polygonal ? Step::Line : Step::Cancelled;
}

OutlineDraft::Step OutlineDraft::closeAt(Point2 at, DraftKeys keys, double zoom)
{
    if (!betweenClicks() || !finite(at)) return Step::None;
    keys = held(keys);
    if (!hitsStart(at, zoom)) append(step(at, keys));
    return close();
}

OutlineDraft::Step OutlineDraft::retract()
{
    if (!betweenClicks()) return Step::None;
    if (points_.size() <= 1) {
        cancel();
        return Step::Cancelled;
    }
    points_.pop_back();
    std::erase_if(clicked_, [&](size_t i) { return i >= points_.size(); });
    return Step::Changed;
}

OutlineDraft::Step OutlineDraft::retractClicked()
{
    if (kind_ == Kind::Polygonal || !betweenClicks() || points_.size() <= 1) return retract();
    if (clicked_.empty() || clicked_.back() == 0) return Step::None;
    points_.resize(clicked_.back());
    clicked_.pop_back();
    retracted_ = true; // relâcher Alt fermera quand même par le dernier point relâché
    return Step::Changed;
}

void OutlineDraft::cancel()
{
    reset();
    closed_.clear();
}

void OutlineDraft::reset()
{
    const Kind kind = kind_;
    *this = OutlineDraft(kind);
}

std::optional<Point2> OutlineDraft::band() const { return straight_ && betweenClicks() ? cursor_ : std::nullopt; }

bool OutlineDraft::hitsStart(Point2 at, double zoom) const
{
    if (points_.size() < 3) return false;
    const Point2 last = points_.back();
    return nearStart(at, zoom) || std::hypot(last.first - at.first, last.second - at.second) * std::max(zoom, 0.01) < kReach;
}

// Un quart du petit côté du contour à l'écran, de 1 à 3 pixels : les coins d'un petit contour restent des sommets. Un carré
// pour le Lasso polygonal, un rond pour le Lasso (PhotoCraft #20370)
bool OutlineDraft::nearStart(Point2 at, double zoom) const
{
    if (points_.size() < 3) return false;
    zoom = std::max(zoom, 0.01);
    double x0 = points_[0].first, x1 = x0, y0 = points_[0].second, y1 = y0;
    for (size_t i = 0, by = std::max<size_t>((points_.size() + 63) / 64, 1); i < points_.size(); i += by) {
        const auto [x, y] = points_[i];
        x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
    }
    const double reach = std::min(std::max(std::min(x1 - x0, y1 - y0) * zoom / 4, 1.0), kReach) / zoom;
    const double dx = std::abs(at.first - points_[0].first), dy = std::abs(at.second - points_[0].second);
    if (kind_ == Kind::Polygonal) return std::max(dx, dy) <= reach + 1e-3 / zoom;
    return std::hypot(dx, dy) < reach;
}

} // namespace img

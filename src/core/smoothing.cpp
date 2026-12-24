#include "smoothing.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace img {

namespace {

constexpr double kMaxStringPx = 300.0;   // corde à 100 % : 150 px à 50 %, en pixels d'écran
constexpr double kCatchUpMs = 50.0;      // pointeur arrêté : un pas de rattrapage toutes les 50 ms
constexpr double kMouseMs = 16.0;        // souris : un pas par image au plus, les points d'entre-deux déplacent la cible
constexpr double kMaxCatchUp = 400.0;    // pas de rattrapage d'un seul point, au plus

// Part du chemin parcourue à chaque point du pointeur, selon le lissage (mesures de PhotoCraft)
constexpr std::array<std::pair<double, double>, 8> kPulls{
    {{0.01, 0.47}, {0.03, 0.43}, {0.05, 0.40}, {0.10, 0.31}, {0.25, 0.158}, {0.50, 0.066}, {0.75, 0.05}, {1.0, 0.05}}};

SmoothPoint pull(const SmoothPoint& b, const SmoothPoint& p, double f)
{
    return {b.x + (p.x - b.x) * f, b.y + (p.y - b.y) * f, b.pressure + (p.pressure - b.pressure) * static_cast<float>(f), p.time, p.pen,
            b.pose.toward(p.pose, static_cast<float>(f))};
}

} // namespace

Smoother::Smoother(const SmoothingSettings& settings, double zoom) : s_(settings), zoom_(std::max(zoom, 0.01)) {}

double Smoother::pullFor(double amount)
{
    if (!(amount > 0)) return 1.0;
    const double a = std::min(amount, 1.0);
    if (a <= kPulls.front().first) return kPulls.front().second;
    for (size_t i = 1; i < kPulls.size(); ++i) {
        const auto& [x0, v0] = kPulls[i - 1];
        const auto& [x1, v1] = kPulls[i];
        if (a <= x1) return std::exp(std::log(v0) + (std::log(v1) - std::log(v0)) * (a - x0) / (x1 - x0)); // échelle logarithmique
    }
    return kPulls.back().second;
}

double Smoother::stringLength(const SmoothingSettings& s, double zoom)
{
    const double len = std::clamp(static_cast<double>(s.amount), 0.0, 1.0) * kMaxStringPx;
    return s.adjustForZoom ? len / std::max(zoom, 0.01) : len;
}

void Smoother::push(const SmoothPoint& p, std::vector<SmoothPoint>& out)
{
    if (!std::isfinite(p.x) || !std::isfinite(p.y)) return;
    const std::optional<SmoothPoint> prev = last_;
    last_ = p;
    if (!active()) {
        out.push_back(p);
        return;
    }
    if (!pos_) {
        pos_ = target_ = p;
        movedAt_ = steppedAt_ = p.time;
        out.push_back(p);
        return;
    }
    const double amount = std::clamp(static_cast<double>(s_.amount), 0.0, 1.0);
    if (s_.pulledString) {
        // Le pinceau ne bouge que quand la corde est tendue
        const double len = stringLength(s_, zoom_);
        const double dx = p.x - pos_->x, dy = p.y - pos_->y, d = std::hypot(dx, dy);
        if (d > len) {
            pos_ = pull(*pos_, p, (d - len) / d);
            out.push_back(*pos_);
        }
        return;
    }
    // Exponentiel : chaque point du pointeur rapproche le pinceau, d'une fraction du chemin, du point d'avant, quel que
    // soit le temps entre les deux ; sans horodatage, un pas par point vers le point lui-même
    const double dt = prev ? p.time - prev->time : 0.0;
    const bool still = prev && prev->x == p.x && prev->y == p.y;
    if (still && !s_.catchUp) return; // sans Rattrapage, le pinceau s'arrête avec le pointeur
    const bool hasTime = dt > 0 && std::isfinite(dt);
    timed_ = timed_ || hasTime;
    if (!timed_) {
        pos_ = pull(*pos_, p, 1 - std::min(amount, 0.95));
        out.push_back(*pos_);
        target_ = p;
        movedAt_ = steppedAt_ = p.time;
        return;
    }
    const double sinceMove = p.time - movedAt_;
    if (!(still ? hasTime : p.pen || (sinceMove > 0 && std::isfinite(sinceMove)))) {
        if (!still) target_ = p; // même instant que le point d'avant : la cible seule avance
        return;
    }
    const double a = pullFor(amount);
    const SmoothPoint target = target_.value_or(p);
    // Rattrapage : un pas toutes les 50 ms passées depuis le dernier déplacement
    const double since = sinceMove / kCatchUpMs;
    const double due = s_.catchUp && std::isfinite(since) ? std::max(std::floor(since), 0.0) : 0.0;
    SmoothPoint cur = *pos_;
    for (int i = static_cast<int>(std::clamp(due - catchUpSteps_, 0.0, kMaxCatchUp)); i > 0; --i) {
        cur = pull(cur, target, a);
        cur.time = p.time;
        out.push_back(cur);
    }
    catchUpSteps_ = std::max(catchUpSteps_, due);
    if (!still) {
        if (p.pen || p.time - steppedAt_ >= kMouseMs) {
            cur = pull(cur, target, a);
            out.push_back(cur);
            steppedAt_ = p.time;
        }
        movedAt_ = p.time;
        catchUpSteps_ = 0;
    }
    target_ = p;
    pos_ = cur;
}

bool Smoother::lagging() const
{
    if (!active() || !s_.catchUp || s_.pulledString || !pos_ || !last_) return false;
    return std::abs(pos_->x - last_->x) + std::abs(pos_->y - last_->y) > 0.01 || std::abs(pos_->pressure - last_->pressure) > 1e-3f ||
           pos_->pose.differs(last_->pose, 1e-3f); // un stylet incliné sur place continue aussi (PhotoCraft #7747)
}

std::optional<std::pair<SmoothPoint, double>> Smoother::pulledString() const
{
    if (!active() || !s_.pulledString || !pos_) return std::nullopt;
    return std::pair{*pos_, stringLength(s_, zoom_)};
}

std::optional<std::pair<SmoothPoint, SmoothPoint>> Smoother::string() const
{
    if (!active() || !pos_ || !last_ || (pos_->x == last_->x && pos_->y == last_->y)) return std::nullopt;
    return std::pair{*pos_, *last_};
}

void Smoother::finish(std::vector<SmoothPoint>& out)
{
    if (!active() || !s_.catchUpOnEnd || s_.pulledString || !pos_ || !last_) return;
    if (pos_->x != last_->x || pos_->y != last_->y || pos_->pressure != last_->pressure || pos_->pose.differs(last_->pose, 0)) {
        pos_ = last_;
        out.push_back(*last_);
    }
}

// ---------------------------------------------------------------- arrondi des angles

namespace {

constexpr double kCurveStepPx = 2.0;   // longueur d'un morceau d'arc
constexpr int kMaxCurveSteps = 64;     // morceaux d'un arc, au plus
constexpr double kMaxHandle = 1.5;     // poignée la plus longue, en multiple de la plus courte corde du point

double knot(const SmoothPoint& a, const SmoothPoint& b) { return std::sqrt(std::hypot(b.x - a.x, b.y - a.y)); }

// Sens du virage a → b → c en b : 1, -1, ou 0 tout droit
int turnSign(const SmoothPoint& a, const SmoothPoint& b, const SmoothPoint& c)
{
    const double ux = b.x - a.x, uy = b.y - a.y, vx = c.x - b.x, vy = c.y - b.y, cross = ux * vy - uy * vx;
    if (std::abs(cross) <= 1e-9 * std::hypot(ux, uy) * std::hypot(vx, vy)) return 0;
    return cross > 0 ? 1 : -1;
}

} // namespace

void CornerCurve::push(const SmoothPoint& p, std::vector<SmoothPoint>& out)
{
    if (!last_) {
        last_ = p;
        out.push_back(p);
        return;
    }
    const SmoothPoint b = *last_;
    const double len = std::hypot(p.x - b.x, p.y - b.y);
    if (len <= 1e-9) {
        finish(out); // pointeur arrêté : l'arc en attente finit ici
        last_ = p;
        out.push_back(p);
        return;
    }
    if (pending_ && prev_) {
        const SmoothPoint a = *prev_;
        const int atB = turnSign(a, b, p);
        const bool straight = flips_ && (!turnPrev_ || (*turnPrev_ != 0 && atB != 0 && *turnPrev_ != atB));
        turnBefore_ = turnPrev_;
        turnPrev_ = atB;
        const double h0 = knot(a, b), h1 = knot(b, p);
        if (straight) {
            out.push_back(b);
            startVelocity_ = Vec{(b.x - a.x) / h0, (b.y - a.y) / h0};
        } else {
            // La direction en b est maintenant connue : celle de a vers p, pesée par les cordes
            const auto v = [&](double ka, double kb, double kp) { return (kb - ka) / h0 - (kp - ka) / (h0 + h1) + (kp - kb) / h1; };
            startVelocity_ = arc(a, b, std::pair{Vec{v(a.x, b.x, p.x), v(a.y, b.y, p.y)}, len}, out);
        }
        startChord_ = std::hypot(b.x - a.x, b.y - a.y);
    }
    prev_ = b;
    last_ = p;
    pending_ = true;
}

void CornerCurve::finish(std::vector<SmoothPoint>& out)
{
    if (pending_ && prev_ && last_) {
        const SmoothPoint a = *prev_, b = *last_;
        const bool straight = flips_ && (turnBefore_ && turnPrev_ ? *turnBefore_ != 0 && *turnPrev_ != 0 && *turnBefore_ != *turnPrev_ : !turnPrev_);
        if (straight) {
            out.push_back(b);
            const double h = knot(a, b);
            startVelocity_ = Vec{(b.x - a.x) / h, (b.y - a.y) / h};
        } else {
            startVelocity_ = arc(a, b, std::nullopt, out);
        }
        startChord_ = std::hypot(b.x - a.x, b.y - a.y);
    }
    pending_ = false;
}

// L'arc de a à b, en points après a ; end : vitesse à l'arrivée et longueur de la corde qui suit. Un bout sans vitesse
// (premier ou dernier point) est libre : sa courbure y est nulle. Rend la vitesse d'arrivée.
CornerCurve::Vec CornerCurve::arc(const SmoothPoint& a, const SmoothPoint& b, const std::optional<std::pair<Vec, double>>& end, std::vector<SmoothPoint>& out) const
{
    const double dx = b.x - a.x, dy = b.y - a.y, len = std::hypot(dx, dy), h = std::sqrt(len);
    const auto handle = [&](const Vec& v, std::optional<double> other) {
        const double x = v.first * h / 3, y = v.second * h / 3, m = std::hypot(x, y);
        const double cap = (other ? std::min(len, *other) : len) * kMaxHandle / 3;
        return m > cap && std::isfinite(m) ? Vec{x * cap / m, y * cap / m} : Vec{x, y};
    };
    const auto natural = [&](const Vec& other) { return Vec{(dx - other.first) / 2, (dy - other.second) / 2}; };
    Vec s{dx / 3, dy / 3}, e = s;
    if (startVelocity_) s = handle(*startVelocity_, startChord_);
    if (end) e = handle(end->first, end->second);
    if (startVelocity_ && !end) e = natural(s);
    if (!startVelocity_ && end) s = natural(e);
    const Vec c1{a.x + s.first, a.y + s.second}, c2{b.x - e.first, b.y - e.second};
    const auto off = [&](const Vec& c) { return std::abs((c.first - a.x) * dy - (c.second - a.y) * dx) / len; };
    const double bend = std::max(off(c1), off(c2));
    const double reach = std::hypot(s.first, s.second) + std::hypot(c2.first - c1.first, c2.second - c1.second) + std::hypot(e.first, e.second);
    const Vec arrive{e.first * 3 / h, e.second * 3 / h};
    const int n = std::isfinite(reach) ? static_cast<int>(std::clamp(std::ceil(reach / kCurveStepPx), 1.0, static_cast<double>(kMaxCurveSteps))) : 1;
    if (!(bend > 0.05) || n == 1) { // tout droit : un seul morceau
        out.push_back(b);
        return arrive;
    }
    for (int i = 1; i < n; ++i) {
        const double f = static_cast<double>(i) / n, g = 1 - f;
        const double w0 = g * g * g, w1 = 3 * g * g * f, w2 = 3 * g * f * f, w3 = f * f * f;
        SmoothPoint q = b; // pression et temps avancent régulièrement de a à b
        q.x = w0 * a.x + w1 * c1.first + w2 * c2.first + w3 * b.x;
        q.y = w0 * a.y + w1 * c1.second + w2 * c2.second + w3 * b.y;
        q.pressure = a.pressure + (b.pressure - a.pressure) * static_cast<float>(f);
        q.pose = a.pose.toward(b.pose, static_cast<float>(f));
        q.time = a.time + (b.time - a.time) * f;
        out.push_back(q);
    }
    out.push_back(b);
    return arrive;
}

StrokeSmoother::StrokeSmoother(const SmoothingSettings& settings, double zoom) : smoother_(settings, zoom)
{
    const bool active = settings.enabled && settings.amount > 0;
    if (settings.enabled && !(active && settings.pulledString)) curve_.emplace(active);
}

void StrokeSmoother::push(const SmoothPoint& p, std::vector<SmoothPoint>& out)
{
    if (!std::isfinite(p.x) || !std::isfinite(p.y)) return;
    if (!curve_) {
        smoother_.push(p, out);
        return;
    }
    std::vector<SmoothPoint> smoothed;
    smoother_.push(p, smoothed);
    for (const SmoothPoint& q : smoothed) curve_->push(q, out);
    // Pointeur arrêté : l'arc qui attend le point suivant est tracé
    const std::pair<double, double> at{p.x, p.y};
    if (lastInput_ == at) curve_->finish(out);
    lastInput_ = at;
}

void StrokeSmoother::finish(std::vector<SmoothPoint>& out)
{
    if (!curve_) {
        smoother_.finish(out);
        return;
    }
    std::vector<SmoothPoint> smoothed;
    smoother_.finish(smoothed);
    for (const SmoothPoint& q : smoothed) curve_->push(q, out);
    curve_->finish(out);
}

} // namespace img

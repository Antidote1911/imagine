#include "smoothing.h"

#include <algorithm>
#include <cmath>

namespace img {

namespace {

constexpr double kMaxStringPx = 300.0;   // corde à 100 % : 150 px à 50 %, en pixels d'écran
constexpr double kStepMs = 16.0;         // pas de temps du mode exponentiel
constexpr double kTauMs = 314.0;         // constante de temps à 100 %
constexpr double kTauExp = 0.864;
constexpr double kLongRunStart = 200.0;  // au-delà, réponse des longs traits droits
constexpr double kLongRunEnd = 280.0;
constexpr double kStraightRunCos = 0.985; // un virage d'environ 10° commence une nouvelle ligne droite

double smoothRamp(double v, double lo, double hi)
{
    const double t = std::clamp((v - lo) / (hi - lo), 0.0, 1.0);
    return t * t * (3 - 2 * t);
}

double tau(double amount) { return kTauMs * std::pow(std::clamp(amount, 0.0, 1.0), kTauExp); }

SmoothPoint pull(const SmoothPoint& b, const SmoothPoint& p, double f)
{
    return {b.x + (p.x - b.x) * f, b.y + (p.y - b.y) * f, b.pressure + (p.pressure - b.pressure) * static_cast<float>(f), p.time};
}

} // namespace

Smoother::Smoother(const SmoothingSettings& settings, double zoom) : s_(settings), zoom_(std::max(zoom, 0.01)) {}

double Smoother::pullFor(double amount)
{
    const double t = tau(amount);
    return t > 0 ? 1 - std::exp(-kStepMs / t) : 1.0;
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
        pos_ = p;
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
    // Exponentiel : chaque pas de 16 ms rapproche le pinceau d'une fraction du chemin, quelle que soit la fréquence
    // du périphérique ; sans horodatage, un pas par point
    const double dt = prev ? p.time - prev->time : 0.0;
    const bool still = prev && prev->x == p.x && prev->y == p.y;
    if (still && !s_.catchUp) return; // sans Rattrapage, le pinceau s'arrête avec le pointeur
    const bool hasTime = dt > 0 && std::isfinite(dt);
    timed_ = timed_ || hasTime;
    if (timed_ && !hasTime) {
        // Le pinceau reste ; un virage ici compte quand même
        if (!still && prev && runDirection_) {
            const double dx = p.x - prev->x, dy = p.y - prev->y, dist = std::hypot(dx, dy);
            if (!std::isfinite(dist) || runDirection_->first * (dx / dist) + runDirection_->second * (dy / dist) < kStraightRunCos) {
                straightRun_ = 0;
                runDirection_.reset();
            }
        }
        return;
    }
    int iters = 1;
    double step;
    if (hasTime) {
        const double steps = dt / kStepMs;
        iters = static_cast<int>(std::clamp(std::ceil(steps), 1.0, 64.0));
        const double a = timedPull(amount, p, prev, dt);
        step = 1 - std::pow(1 - a, std::min(steps, 64.0) / iters);
    } else {
        step = 1 - std::min(amount, 0.95);
    }
    SmoothPoint cur = *pos_;
    for (int i = 0; i < iters; ++i) {
        cur = pull(cur, p, step);
        out.push_back(cur);
    }
    pos_ = cur;
}

// Les petits mouvements et les virages gardent la réponse étalonnée ; un long trait droit prend le retard mesuré
// selon la vitesse, et le rattrapage à l'arrêt s'étale sur deux secondes environ
double Smoother::timedPull(double amount, const SmoothPoint& p, const std::optional<SmoothPoint>& previous, double dt)
{
    if (!previous) return pullFor(amount);
    const double dx = p.x - previous->x, dy = p.y - previous->y, dist = std::hypot(dx, dy);
    if (!std::isfinite(dist)) {
        straightRun_ = 0;
        runDirection_.reset();
        return pullFor(amount);
    }
    if (dist > 0) {
        const std::pair<double, double> dir{dx / dist, dy / dist};
        if (!runDirection_ || runDirection_->first * dir.first + runDirection_->second * dir.second < kStraightRunCos) {
            straightRun_ = 0;
            runDirection_ = dir;
        }
        straightRun_ = std::min(straightRun_ + dist, kLongRunEnd);
    }
    const double blend = smoothRamp(straightRun_, kLongRunStart, kLongRunEnd);
    if (blend == 0) return pullFor(amount);
    const double base = tau(amount);
    double t;
    if (dist == 0) {
        t = base * 4.4;
    } else {
        const double speed = dist / dt;
        const double gain = 2.53 + 0.52 * smoothRamp(speed, 0.1, 0.2) - 1.65 * smoothRamp(speed, 0.25, 0.75);
        t = std::max(tau(std::min(amount, 0.75)) * gain, base);
    }
    return 1 - std::exp(-kStepMs / (base + blend * (t - base)));
}

bool Smoother::lagging() const
{
    if (!active() || !s_.catchUp || s_.pulledString || !pos_ || !last_) return false;
    return std::abs(pos_->x - last_->x) + std::abs(pos_->y - last_->y) > 0.01 || std::abs(pos_->pressure - last_->pressure) > 1e-3f;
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
    if (pos_->x != last_->x || pos_->y != last_->y || pos_->pressure != last_->pressure) {
        pos_ = last_;
        out.push_back(*last_);
    }
}

} // namespace img

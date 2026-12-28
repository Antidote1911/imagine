#pragma once

#include <QPointF>

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

// L'élan de la Main : une vue lâchée en plein mouvement continue de glisser et ralentit jusqu'à l'arrêt (PhotoCraft FlickPan).
// Les temps sont en secondes, les déplacements en points d'écran.
class FlickPan {
public:
    void press(double now)
    {
        stop();
        last_ = now;
    }

    void drag(double now, QPointF delta)
    {
        const double dt = tick(now);
        speed_ = {};
        samples_.push_back({now, dt, delta});
        std::erase_if(samples_, [now](const Sample& s) { return now - s.at > kWindow; });
    }

    // Vrai si l'élan commence : le pointeur allait encore assez vite dans les dernières 80 ms
    bool release(double now)
    {
        QPointF moved;
        double seconds = 0;
        for (const Sample& s : samples_)
            if (now - s.at <= kWindow) {
                moved += s.delta;
                seconds += s.dt;
            }
        samples_.clear();
        last_ = now;
        if (seconds <= 1e-4) return false;
        QPointF v = moved / seconds;
        const double speed = std::hypot(v.x(), v.y());
        if (!std::isfinite(speed) || speed < kStart) return false;
        speed_ = speed > kFastest ? v * (kFastest / speed) : v;
        return true;
    }

    // Le chemin parcouru depuis l'appel d'avant ; rien : aucun élan
    std::optional<QPointF> advance(double now)
    {
        const double dt = tick(now);
        if (!speed_) return std::nullopt;
        const double decay = std::exp(-dt / kFriction);
        const QPointF moved = *speed_ * (kFriction * (1 - decay));
        *speed_ *= decay;
        if (std::hypot(speed_->x(), speed_->y()) < kSlowest) speed_.reset();
        return moved;
    }

    bool gliding() const { return speed_.has_value(); }

    void stop()
    {
        speed_.reset();
        samples_.clear();
    }

private:
    static constexpr double kWindow = 0.08, kFriction = 0.18, kStart = 150, kSlowest = 15, kFastest = 6000, kLongestStep = 0.1;
    struct Sample {
        double at, dt;
        QPointF delta;
    };

    double tick(double now) { return std::clamp(now - std::exchange(last_, now), 0.0, kLongestStep); }

    std::vector<Sample> samples_;
    std::optional<QPointF> speed_;
    double last_ = 0;
};

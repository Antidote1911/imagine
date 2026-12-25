#include "scaledslider.h"

#include "icons.h"
#include <QWidgetAction>
#include <QSpinBox>
#include <QMenu>
#include <QLineEdit>
#include <QAction>

#include <QMouseEvent>
#include <QStyleOptionSlider>
#include <QStylePainter>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace {
constexpr int kSteps = 10000; // finesse de la piste pour le style
// Piste de la taille des formes (position, taille) : droite entre les points, rapports égaux dans la dernière partie
constexpr std::array<std::pair<double, double>, 9> kSizeTrack{{
    {0, 1}, {0.25, 51}, {0.5, 100}, {0.75, 197}, {0.8, 275}, {0.875, 437}, {0.9, 480}, {0.95, 2165}, {1, 5000}
}};
// Pistes de l'Antipoussière (position, valeur) : droites entre les points
constexpr std::array<std::pair<double, double>, 4> kDustRadius{{{0, 1}, {0.55, 100}, {0.8, 200}, {1, 500}}};
constexpr std::array<std::pair<double, double>, 4> kDustThreshold{{{0, 0}, {0.7, 128}, {0.85, 160}, {1, 255}}};

double pieceValue(const std::array<std::pair<double, double>, 4>& track, double t)
{
    size_t i = 1;
    while (i + 1 < track.size() && t > track[i].first) ++i;
    const auto [t0, v0] = track[i - 1];
    const auto [t1, v1] = track[i];
    return v0 + (t - t0) / (t1 - t0) * (v1 - v0);
}
double piecePosition(const std::array<std::pair<double, double>, 4>& track, double value)
{
    size_t i = 1;
    while (i + 1 < track.size() && value > track[i].second) ++i;
    const auto [t0, v0] = track[i - 1];
    const auto [t1, v1] = track[i];
    return t0 + (value - v0) / (v1 - v0) * (t1 - t0);
}
} // namespace

TrackScale trackScaleFor(double min, double max) { return min > 0 && max / min > 500 ? TrackScale::Log : TrackScale::Linear; }

double trackPosition(TrackScale scale, double value, double min, double max)
{
    if (max <= min) return 0;
    value = std::clamp(value, min, max);
    const double linear = (value - min) / (max - min);
    switch (scale) {
    case TrackScale::Log: return min > 0 ? std::log(value / min) / std::log(max / min) : linear;
    case TrackScale::Cube: return std::cbrt(linear);
    case TrackScale::Radius: return std::pow(linear, .4);
    case TrackScale::DustRadius: return piecePosition(kDustRadius, value);
    case TrackScale::DustThreshold: return piecePosition(kDustThreshold, value);
    case TrackScale::BrushSize:
        for (size_t i = 1; i < kSizeTrack.size(); ++i) {
            const auto [t0, v0] = kSizeTrack[i - 1];
            const auto [t1, v1] = kSizeTrack[i];
            if (value > v1) continue;
            const double f = i + 1 == kSizeTrack.size() ? std::log(value / v0) / std::log(v1 / v0) : (value - v0) / (v1 - v0);
            return t0 + f * (t1 - t0);
        }
        return 1;
    default: return linear;
    }
}

double trackValue(TrackScale scale, double t, double min, double max)
{
    t = std::clamp(t, 0.0, 1.0);
    const double linear = min + t * (max - min);
    switch (scale) {
    case TrackScale::Log: return min > 0 ? min * std::pow(max / min, t) : linear;
    case TrackScale::Cube: return min + t * t * t * (max - min);
    case TrackScale::Radius: return min + std::pow(t, 2.5) * (max - min);
    case TrackScale::DustRadius: return pieceValue(kDustRadius, t);
    case TrackScale::DustThreshold: return pieceValue(kDustThreshold, t);
    case TrackScale::BrushSize:
        for (size_t i = 1; i < kSizeTrack.size(); ++i) {
            const auto [t0, v0] = kSizeTrack[i - 1];
            const auto [t1, v1] = kSizeTrack[i];
            if (t > t1) continue;
            const double f = (t - t0) / (t1 - t0);
            return i + 1 == kSizeTrack.size() ? v0 * std::pow(v1 / v0, f) : v0 + f * (v1 - v0);
        }
        return max;
    default: return linear;
    }
}

void ScaledSlider::initStyleOption(QStyleOptionSlider* option) const
{
    QSlider::initStyleOption(option);
    option->sliderPosition = option->sliderValue = static_cast<int>(std::lround(trackPosition(scale_, sliderPosition(), minimum(), maximum()) * kSteps));
    option->minimum = 0;
    option->maximum = kSteps;
    option->tickInterval = 0;
}

void ScaledSlider::setBlank(bool blank)
{
    if (blank_ == blank) return;
    blank_ = blank;
    update();
}

void ScaledSlider::paintEvent(QPaintEvent* e)
{
    if (!blank_) return QSlider::paintEvent(e);
    QStyleOptionSlider option;
    initStyleOption(&option);
    option.sliderPosition = option.sliderValue = option.minimum; // pas de part remplie
    option.subControls = QStyle::SC_SliderGroove;
    option.activeSubControls = QStyle::SC_None;
    QStylePainter(this).drawComplexControl(QStyle::CC_Slider, option);
}

int ScaledSlider::valueAt(int x) const
{
    QStyleOptionSlider opt;
    initStyleOption(&opt);
    const QRect groove = style()->subControlRect(QStyle::CC_Slider, &opt, QStyle::SC_SliderGroove, this);
    const QRect handle = style()->subControlRect(QStyle::CC_Slider, &opt, QStyle::SC_SliderHandle, this);
    const int span = groove.width() - handle.width();
    const int at = x - grab_ - groove.left() - handle.width() / 2;
    const int step = QStyle::sliderValueFromPosition(0, kSteps, at, span, opt.upsideDown);
    return static_cast<int>(std::lround(trackValue(scale_, static_cast<double>(step) / kSteps, minimum(), maximum())));
}

void ScaledSlider::mousePressEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton || maximum() <= minimum()) return e->ignore();
    e->accept();
    QStyleOptionSlider opt;
    initStyleOption(&opt);
    const QRect handle = style()->subControlRect(QStyle::CC_Slider, &opt, QStyle::SC_SliderHandle, this);
    const int x = e->position().toPoint().x();
    const bool onHandle = handle.contains(e->position().toPoint());
    grab_ = onHandle ? x - handle.center().x() : 0;
    setSliderDown(true);
    if (!onHandle) setSliderPosition(valueAt(x));
}

void ScaledSlider::mouseMoveEvent(QMouseEvent* e)
{
    if (!isSliderDown()) return e->ignore();
    e->accept();
    setSliderPosition(valueAt(e->position().toPoint().x()));
}

void ScaledSlider::mouseReleaseEvent(QMouseEvent* e)
{
    if (!isSliderDown() || e->button() != Qt::LeftButton) return e->ignore();
    e->accept();
    setSliderDown(false);
    update();
}

void addSliderArrow(QSpinBox* field)
{
    auto* line = field->findChild<QLineEdit*>();
    QAction* arrow = line->addAction(icons::get(QStringLiteral("chevron-down")), QLineEdit::TrailingPosition);
    arrow->setObjectName(QStringLiteral("sliderArrow"));
    QObject::connect(arrow, &QAction::triggered, field, [field] {
        auto* menu = new QMenu(field);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        auto* slider = new QSlider(Qt::Horizontal);
        slider->setObjectName(QStringLiteral("popupSlider"));
        slider->setRange(field->minimum(), field->maximum());
        slider->setValue(field->value());
        slider->setMinimumWidth(std::max(160, field->width()));
        slider->setContentsMargins(6, 4, 6, 4);
        QObject::connect(slider, &QSlider::valueChanged, field, &QSpinBox::setValue);
        auto* action = new QWidgetAction(menu);
        action->setDefaultWidget(slider);
        menu->addAction(action);
        menu->popup(field->mapToGlobal(QPoint(0, field->height())));
        slider->setFocus();
    });
}

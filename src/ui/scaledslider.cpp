#include "scaledslider.h"

#include "icons.h"
#include <QWidgetAction>
#include <QSpinBox>
#include <QMenu>
#include <QLineEdit>
#include <QToolButton>
#include <QAction>

#include <QKeyEvent>
#include <QMouseEvent>
#include <QStyleOptionSlider>
#include <QStylePainter>

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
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
// Pistes des autres filtres, relevées par PhotoCraft
constexpr std::array<std::pair<double, double>, 5> kLongBlur{{{0, 1}, {0.25, 46}, {0.5, 190}, {0.75, 654}, {1, 2000}}};
constexpr std::array<std::pair<double, double>, 16> kMeasuredRadius{{{0, 0.1}, {0.05, 1}, {0.125, 2.4}, {0.25, 4.6}, {0.375, 8.9}, {0.4, 10}, {0.5, 36}, {0.625, 90},
                                                                     {0.64, 100}, {0.75, 159}, {0.8, 187}, {0.82, 250}, {0.875, 425}, {0.88, 500}, {0.94, 705}, {1, 1000}}};
constexpr std::array<std::pair<double, double>, 10> kMedianRadius{{{0, 1}, {0.005, 2}, {0.05, 10}, {0.13, 25}, {0.27, 50}, {0.54, 100}, {0.75, 175}, {0.87, 250}, {0.95, 375}, {1, 500}}};
constexpr std::array<std::pair<double, double>, 6> kEmbossAmount{{{0, 1}, {0.25, 48}, {0.5, 94}, {0.75, 178}, {0.88, 261}, {1, 500}}};
constexpr std::array<std::pair<double, double>, 10> kUnsharpAmount{{{0, 1}, {0.125, 23}, {0.25, 46}, {0.5, 92}, {0.625, 130}, {0.75, 175}, {0.8, 194}, {0.875, 252}, {0.94, 338}, {1, 500}}};
constexpr std::array<std::pair<double, double>, 12> kLevels{{{0, 0}, {0.125, 22}, {0.25, 45}, {0.5, 92}, {0.625, 114}, {0.75, 136}, {0.8, 146}, {0.83, 152}, {0.875, 169}, {0.94, 192}, {0.98, 223}, {1, 255}}};

constexpr std::array<std::pair<double, double>, 6> kVectorFeather{{{0, 0}, {0.25, 4.6}, {0.5, 36.2}, {0.75, 159.7}, {0.97, 867.1}, {1, 1000}}};
constexpr std::array<std::pair<double, double>, 3> kPathTaper{{{0, 0}, {0.5, 20}, {1, 100}}};

using Track = std::span<const std::pair<double, double>>;
Track measured(TrackScale scale)
{
    switch (scale) {
    case TrackScale::DustRadius: return kDustRadius;
    case TrackScale::DustThreshold: return kDustThreshold;
    case TrackScale::LongBlur: return kLongBlur;
    case TrackScale::MeasuredRadius:
    case TrackScale::GaussianRadius: return kMeasuredRadius;
    case TrackScale::MedianRadius: return kMedianRadius;
    case TrackScale::EmbossAmount: return kEmbossAmount;
    case TrackScale::UnsharpAmount: return kUnsharpAmount;
    case TrackScale::Levels: return kLevels;
    case TrackScale::VectorFeather: return kVectorFeather;
    case TrackScale::PathTaper: return kPathTaper;
    default: return {};
    }
}

double pieceValue(Track track, double t)
{
    size_t i = 1;
    while (i + 1 < track.size() && t > track[i].first) ++i;
    const auto [t0, v0] = track[i - 1];
    const auto [t1, v1] = track[i];
    return v0 + (t - t0) / (t1 - t0) * (v1 - v0);
}
double piecePosition(Track track, double value)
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
    // Un curseur au dixième compte en dixièmes : ses valeurs sont ramenées à celles de la piste
    if (const Track track = measured(scale); !track.empty()) return piecePosition(track, value * track.back().second / max);
    switch (scale) {
    case TrackScale::Log: return min > 0 ? std::log(value / min) / std::log(max / min) : linear;
    case TrackScale::Cube: return std::cbrt(linear);
    case TrackScale::Radius: return std::pow(linear, .4);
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
    if (const Track track = measured(scale); !track.empty()) {
        const double value = pieceValue(track, t);
        return (scale == TrackScale::GaussianRadius && value > 10 ? std::round(value) : value) * max / track.back().second;
    }
    switch (scale) {
    case TrackScale::Log: return min > 0 ? min * std::pow(max / min, t) : linear;
    case TrackScale::Cube: return min + t * t * t * (max - min);
    case TrackScale::Radius: return min + std::pow(t, 2.5) * (max - min);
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

void colorSliderTrack(QSlider* slider, const QList<QColor>& colors)
{
    const QVariant wanted = QVariant::fromValue(colors);
    if (slider->property("trackColors") == wanted) return;
    slider->setProperty("trackColors", wanted);
    QStringList stops;
    for (qsizetype i = 0; i < colors.size(); ++i) stops << QStringLiteral("stop:%1 %2").arg(double(i) / double(colors.size() - 1), 0, 'f', 3).arg(colors[i].name());
    slider->setStyleSheet(QStringLiteral("QSlider::groove:horizontal { height: 5px; border-radius: 2px; background: qlineargradient(x1:0, y1:0, x2:1, y2:0, %1); }"
                                         "QSlider::handle:horizontal { width: 10px; margin: -4px 0; border: 1px solid #202020; border-radius: 5px; background: #d0d0d0; }"
                                         "QSlider::handle:horizontal:hover, QSlider::handle:horizontal:focus { background: white; }")
                              .arg(stops.join(QStringLiteral(", "))));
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

void setHomeValue(QWidget* field, double value) { field->setProperty("homeValue", value); }

void ScaledSlider::mouseDoubleClickEvent(QMouseEvent* e)
{
    const QVariant home = field_ ? field_->property("homeValue") : QVariant();
    if (!home.isValid() || e->button() != Qt::LeftButton) return mousePressEvent(e);
    e->accept();
    grab_ = 0;
    setSliderDown(true); // le bouton relâché finit le geste, comme après un glissement
    const double low = field_->property("minimum").toDouble(), span = field_->property("maximum").toDouble() - low;
    setValue(minimum() + static_cast<int>(std::lround((home.toDouble() - low) * (maximum() - minimum()) / std::max(span, 1e-9))));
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

namespace {
// Entrée ferme le curseur et garde la valeur ; Échap la remet comme à l'ouverture (PhotoCraft #16810) ou comme avant le dernier
// geste, un glissement ou un pas (#19645). pageKeys faux : Page précédente et Page suivante ne font rien (#19639)
class PopupSlider final : public QSlider {
public:
    PopupSlider(QSpinBox* field, QMenu* menu, SliderEscape escape, bool pageKeys)
        : QSlider(Qt::Horizontal), field_(field), menu_(menu), back_(field->value()), escape_(escape), pageKeys_(pageKeys)
    {
    }
    int knob() // le milieu du bouton
    {
        QStyleOptionSlider opt;
        initStyleOption(&opt);
        return style()->subControlRect(QStyle::CC_Slider, &opt, QStyle::SC_SliderHandle, this).center().x();
    }

protected:
    void mousePressEvent(QMouseEvent* e) override
    {
        if (escape_ == SliderEscape::LastStep) back_ = value();
        QSlider::mousePressEvent(e);
    }
    void keyPressEvent(QKeyEvent* e) override
    {
        if (!pageKeys_ && (e->key() == Qt::Key_PageUp || e->key() == Qt::Key_PageDown)) return e->accept();
        const bool enter = e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter;
        if (escape_ == SliderEscape::Closes || (!enter && e->key() != Qt::Key_Escape)) {
            const int before = value();
            QSlider::keyPressEvent(e);
            if (escape_ == SliderEscape::LastStep && value() != before) back_ = before;
            return;
        }
        if (!enter) field_->setValue(back_);
        menu_->close();
        if (escape_ == SliderEscape::LastStep) { // la boîte reste ouverte (#19644)
            field_->setFocus();
            field_->selectAll();
        }
    }

private:
    QSpinBox* field_;
    QMenu* menu_;
    int back_; // la valeur que rend Échap
    SliderEscape escape_;
    bool pageKeys_;
};
} // namespace

void addSliderArrow(QSpinBox* field, SliderEscape escape, bool pageKeys)
{
    auto* line = field->findChild<QLineEdit*>();
    QAction* arrow = line->addAction(icons::get(QStringLiteral("chevron-down")), QLineEdit::TrailingPosition);
    arrow->setObjectName(QStringLiteral("sliderArrow"));
    QObject::connect(arrow, &QAction::triggered, field, [field, line, arrow, escape, pageKeys] {
        auto* menu = new QMenu(field);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        auto* slider = new PopupSlider(field, menu, escape, pageKeys);
        slider->setObjectName(QStringLiteral("popupSlider"));
        slider->setRange(field->minimum(), field->maximum());
        slider->setValue(field->value());
        slider->setMinimumWidth(std::max(160, field->width()));
        slider->setToolTip(field->property("sliderTip").toString()); // la plage du champ, quand il la donne aussi au curseur
        slider->setContentsMargins(6, 4, 6, 4);
        QObject::connect(slider, &QSlider::valueChanged, field, &QSpinBox::setValue);
        auto* action = new QWidgetAction(menu);
        action->setDefaultWidget(slider);
        menu->addAction(action);
        menu->popup(field->mapToGlobal(QPoint(0, field->height())));
        if (escape == SliderEscape::LastStep) // le bouton du curseur sous la flèche (PhotoCraft #19642)
            for (const auto* b : line->findChildren<QToolButton*>())
                if (b->defaultAction() == arrow)
                    menu->move(menu->x() + b->mapToGlobal(b->rect().center()).x() - slider->mapToGlobal(QPoint(slider->knob(), 0)).x(), menu->y());
        slider->setFocus();
    });
}

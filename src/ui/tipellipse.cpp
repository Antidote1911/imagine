#include "tipellipse.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace {
constexpr double kShare = 0.85;    // grand rayon de l'ellipse sur celui du disque
constexpr double kReach = 7;       // distance à laquelle un appui prend un point
constexpr double kLeast = 0.01;    // arrondi le plus faible
constexpr double kCoarseTurn = 15; // degrés d'une flèche avec Maj

// Le petit axe : le grand tourné d'un quart de tour dans le sens inverse des aiguilles d'une montre
QPointF minorAxis(double degrees)
{
    const double a = degrees * std::numbers::pi / 180;
    return {-std::sin(a), -std::cos(a)};
}
} // namespace

TipEllipse::TipEllipse(QWidget* parent) : QWidget(parent)
{
    setFixedSize(sizeHint());
    setFocusPolicy(Qt::StrongFocus);
    setToolTip(tr("Définir l'angle et l'arrondi de la forme"));
    setAccessibleName(tr("Angle et arrondi"));
}

double TipEllipse::radius() const { return std::min(width(), height()) / 2. * kShare; }

QPointF TipEllipse::handle() const { return minorAxis(angle_) * radius() * roundness_; }

void TipEllipse::setTip(double degrees, double roundness)
{
    angle_ = degrees;
    roundness_ = std::clamp(roundness, 0., 1.);
    update();
}

void TipEllipse::change(double degrees, double roundness)
{
    if (degrees == angle_ && roundness == roundness_) return;
    setTip(degrees, roundness);
    emit edited(angle_, roundness_);
}

void TipEllipse::drag(QPointF position)
{
    const QPointF d = position - QRectF(rect()).center();
    if (*grab_) change(angle_, std::clamp(std::abs(QPointF::dotProduct(d, minorAxis(angle_))) / radius(), kLeast, 1.));
    else if (std::hypot(d.x(), d.y()) > 1) change(std::round(std::atan2(-d.y(), d.x()) * 180 / std::numbers::pi), roundness_);
}

void TipEllipse::mousePressEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton) return QWidget::mousePressEvent(e);
    const QPointF d = e->position() - QRectF(rect()).center(), h = handle();
    grab_ = std::min(std::hypot(d.x() - h.x(), d.y() - h.y()), std::hypot(d.x() + h.x(), d.y() + h.y())) <= kReach;
    if (!*grab_) drag(e->position()); // un point pris ne bouge qu'au glisser
}

void TipEllipse::mouseMoveEvent(QMouseEvent* e)
{
    if (grab_) drag(e->position());
}

void TipEllipse::mouseReleaseEvent(QMouseEvent* e)
{
    if (e->button() == Qt::LeftButton) grab_.reset();
}

// Haut et Droite tournent d'un degré dans le sens inverse des aiguilles d'une montre (Maj : 15), Alt règle l'arrondi de 1 %
void TipEllipse::keyPressEvent(QKeyEvent* e)
{
    if (e->key() == Qt::Key_Alt) return; // laissé au menu, Alt le fermerait
    const bool raise = e->key() == Qt::Key_Up || e->key() == Qt::Key_Right;
    if (!raise && e->key() != Qt::Key_Down && e->key() != Qt::Key_Left) return QWidget::keyPressEvent(e);
    if (grab_) return;
    const double sign = raise ? 1 : -1;
    if (e->modifiers() & Qt::AltModifier) {
        change(angle_, std::clamp(std::round(roundness_ * 100 + sign) / 100, kLeast, 1.));
        return;
    }
    double degrees = angle_ + sign * (e->modifiers() & Qt::ShiftModifier ? kCoarseTurn : 1);
    if (degrees > 180) degrees -= 360;
    else if (degrees < -180) degrees += 360;
    change(std::round(degrees), roundness_);
}

void TipEllipse::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor text = palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::Text);
    const QColor accent = palette().color(QPalette::Highlight);
    p.translate(QRectF(rect()).center());
    const double disc = std::min(width(), height()) / 2. - 1;
    QColor faint = text;
    faint.setAlpha(70);
    p.setPen(QPen(hasFocus() ? accent : faint, hasFocus() ? 2 : 1));
    p.setBrush(palette().color(QPalette::Base));
    p.drawEllipse(QPointF(), disc, disc);
    p.setPen(faint);
    p.drawLine(QPointF(-disc, 0), QPointF(disc, 0));
    p.drawLine(QPointF(0, -disc), QPointF(0, disc));
    p.save();
    p.rotate(-angle_);
    p.setPen(QPen(text, 1.5));
    QColor wash = text;
    wash.setAlphaF(0.18f);
    p.setBrush(wash);
    p.drawEllipse(QPointF(), radius(), radius() * roundness_);
    p.setPen(QPen(accent, 1.5));
    p.drawLine(QPointF(), QPointF(disc, 0));
    p.setBrush(accent);
    p.drawPolygon(QPolygonF{{disc, 0}, {disc - 7, 3.5}, {disc - 7, -3.5}});
    p.restore();
    p.setPen(QPen(accent, 1));
    p.setBrush(Qt::white);
    p.drawEllipse(handle(), 3, 3);
    p.drawEllipse(-handle(), 3, 3);
}

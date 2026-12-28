#include "angledial.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

#include <cmath>
#include <numbers>

namespace {
bool dialKey(int key)
{
    return key == Qt::Key_Left || key == Qt::Key_Right || key == Qt::Key_Up || key == Qt::Key_Down ||
           key == Qt::Key_PageUp || key == Qt::Key_PageDown;
}
} // namespace

AngleDial::AngleDial(QWidget* parent) : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(tr("Angle"));
}

void AngleDial::setAngle(double degrees)
{
    angle_ = std::remainder(degrees, 360.);
    update();
}

void AngleDial::setCompass(bool on)
{
    compass_ = on;
    update();
}

void AngleDial::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(2, 2, -2, -2);
    p.setPen(QPen(palette().color(hasFocus() ? QPalette::Highlight : QPalette::Text), hasFocus() ? 2 : 1));
    p.setBrush(palette().color(QPalette::Base));
    p.drawEllipse(r);
    const double a = (compass_ ? 90 - angle_ : angle_) * std::numbers::pi / 180;
    p.setPen(palette().color(QPalette::Text));
    p.drawLine(r.center(), r.center() + QPointF(std::cos(a), -std::sin(a)) * r.width() / 2);
}

void AngleDial::change(double degrees)
{
    if (degrees == angle_) return;
    setAngle(degrees);
    emit moved(angle_);
}

void AngleDial::point(QMouseEvent* e)
{
    const QPointF d = e->position() - QRectF(rect()).center();
    if (d.isNull()) return;
    const double tick = !compass_ && (e->modifiers() & Qt::ShiftModifier) ? 45. : 1.;
    const double a = (compass_ ? std::atan2(d.x(), -d.y()) : std::atan2(-d.y(), d.x())) * 180 / std::numbers::pi;
    change(std::round(a / tick) * tick);
}

void AngleDial::mousePressEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton) return QWidget::mousePressEvent(e);
    start_ = angle_;
    point(e);
}

void AngleDial::mouseMoveEvent(QMouseEvent* e)
{
    if (dragging()) point(e);
}

void AngleDial::mouseReleaseEvent(QMouseEvent* e)
{
    if (!dragging() || e->button() != Qt::LeftButton) return;
    point(e);
    start_.reset();
    emit finished();
}

void AngleDial::step(double delta, Qt::KeyboardModifiers mods)
{
    const double unit = mods & Qt::ShiftModifier ? 10. : mods & Qt::AltModifier ? 0.1 : 1.;
    const double grid = unit < 1 ? 10. : 1.;
    change(std::round((angle_ + delta * unit) * grid) / grid);
}

bool AngleDial::event(QEvent* e)
{
    if (e->type() == QEvent::ShortcutOverride) {
        const auto* key = static_cast<QKeyEvent*>(e);
        if ((dragging() && key->key() == Qt::Key_Escape) ||
            (dialKey(key->key()) && !(key->modifiers() & (Qt::ControlModifier | Qt::MetaModifier)))) {
            e->accept();
            return true;
        }
    }
    return QWidget::event(e);
}

void AngleDial::keyPressEvent(QKeyEvent* e)
{
    if (dragging() && e->key() == Qt::Key_Escape) {
        change(*start_);
        start_.reset();
        emit finished();
        return;
    }
    if (dragging() || !dialKey(e->key()) || (e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) return QWidget::keyPressEvent(e);
    if (e->key() == Qt::Key_PageUp || e->key() == Qt::Key_PageDown) step(e->key() == Qt::Key_PageUp ? 45 : -45, {});
    else step(e->key() == Qt::Key_Right || e->key() == Qt::Key_Up ? 1 : -1, e->modifiers());
}

void AngleDial::wheelEvent(QWheelEvent* e)
{
    const int delta = e->angleDelta().y() ? e->angleDelta().y() : e->angleDelta().x();
    if (dragging() || !delta || (e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) return e->ignore();
    step(delta / 120., e->modifiers());
    e->accept();
}

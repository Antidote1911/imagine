#include "colorhud.h"

#include <QPainter>

#include <algorithm>

ColorHud::ColorHud(const QColor& start, QPoint at, QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("colorHud"));
    setAttribute(Qt::WA_TransparentForMouseEvents);
    h_ = std::max(0.0f, start.hsvHueF()); // −1 : un gris
    s_ = start.hsvSaturationF();
    v_ = start.valueF();
    resize(2 * kPad + kPlot + kGap + kStrip, 2 * kPad + kPlot);
    // La couleur de départ sous le pointeur, sans sortir de la fenêtre
    const QPoint point = field().topLeft() + QPoint(static_cast<int>(s_ * kPlot), static_cast<int>((1 - v_) * kPlot));
    const QPoint wanted = at - point;
    move(std::clamp(wanted.x(), 0, std::max(0, parent->width() - width())), std::clamp(wanted.y(), 0, std::max(0, parent->height() - height())));
    show();
    raise();
}

std::optional<QColor> ColorHud::pick(QPointF p)
{
    const QPointF q = p - QPointF(pos());
    if (QRectF(field()).contains(q)) {
        s_ = static_cast<float>(std::clamp((q.x() - kPad) / kPlot, 0.0, 1.0));
        v_ = static_cast<float>(std::clamp(1 - (q.y() - kPad) / kPlot, 0.0, 1.0));
    } else if (QRectF(strip()).contains(q)) {
        h_ = static_cast<float>(std::clamp(1 - (q.y() - kPad) / kPlot, 0.0, 1.0));
    } else {
        return std::nullopt;
    }
    update();
    return color();
}

void ColorHud::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(palette().color(QPalette::Mid), 1));
    p.setBrush(palette().window());
    p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 5, 5);
    // Carré : du blanc à la teinte, assombri vers le bas
    const QRect f = field();
    QLinearGradient across(f.topLeft(), f.topRight()), down(f.topLeft(), f.bottomLeft());
    across.setColorAt(0, Qt::white);
    across.setColorAt(1, QColor::fromHsvF(h_, 1, 1));
    down.setColorAt(0, QColor(0, 0, 0, 0));
    down.setColorAt(1, Qt::black);
    p.fillRect(f, across);
    p.fillRect(f, down);
    p.setClipRect(f);
    const QPointF dot(f.left() + s_ * kPlot, f.top() + (1 - v_) * kPlot);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(v_ > 0.6f && s_ < 0.5f ? Qt::black : Qt::white, 1.5));
    p.drawEllipse(dot, 5, 5);
    p.setClipping(false);
    // Bande : 360° en haut, 0° en bas, comme le sélecteur de couleurs
    const QRect s = strip();
    const QRect bar = s.adjusted(6, 0, -6, 0);
    QLinearGradient hues(bar.topLeft(), bar.bottomLeft());
    for (int i = 0; i <= 6; ++i) hues.setColorAt(i / 6.0, QColor::fromHsvF(1 - static_cast<float>(i) / 6, 1, 1));
    p.fillRect(bar, hues);
    const double y = s.top() + (1 - h_) * kPlot;
    p.setPen(Qt::NoPen);
    p.setBrush(palette().windowText());
    p.drawPolygon(QPolygonF{{s.left() + 0.0, y - 4}, {s.left() + 5.0, y}, {s.left() + 0.0, y + 4}});
    p.drawPolygon(QPolygonF{{s.right() + 1.0, y - 4}, {s.right() - 4.0, y}, {s.right() + 1.0, y + 4}});
}

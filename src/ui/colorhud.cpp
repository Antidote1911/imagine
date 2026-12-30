#include "colorhud.h"

#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace {
// Mesures de Photoshop à 100 % (PhotoCraft #25923) : le carré, puis la largeur de la bande ou le diamètre de la roue
struct Size {
    QSize square;
    int hue;
};
constexpr std::array<Size, 7> kSizes{{{{153, 154}, 42}, {{256, 256}, 42}, {{512, 512}, 52}, {{103, 102}, 308}, {{192, 192}, 434}, {{256, 256}, 524}, {{512, 512}, 886}}};
constexpr int kGap = 20; // entre le carré et la bande
} // namespace

ColorHud::ColorHud(const QColor& start, float hue, Shape shape, QPoint at, QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("colorHud"));
    setAttribute(Qt::WA_TransparentForMouseEvents);
    const Size& size = kSizes[static_cast<size_t>(shape)];
    if (shape >= WheelSmall) {
        wheel_ = {0, 0, size.hue, size.hue};
        field_ = {QPoint((size.hue - size.square.width()) / 2, (size.hue - size.square.height()) / 2), size.square};
        resize(size.hue, size.hue);
    } else {
        field_ = {QPoint(kMark, kMark), size.square};
        strip_ = {field_.right() + 1 + kGap, kMark, size.hue, size.square.height()};
        resize(strip_.right() + 1 + kMark, strip_.bottom() + 1 + kMark);
    }
    const bool gray = start.hsvHueF() < 0 || start.hsvSaturationF() <= 0 || start.valueF() <= 0;
    h_ = std::clamp(gray ? hue : start.hsvHueF(), 0.0f, 1.0f);
    s_ = start.hsvSaturationF();
    v_ = start.valueF();
    const QPoint corner = at - field_.topLeft() - QPoint(static_cast<int>(s_ * static_cast<float>(field_.width())), static_cast<int>((1 - v_) * static_cast<float>(field_.height())));
    if (parent->windowType() == Qt::Tool || parent->objectName() == QLatin1String("floatingDocument")) { // une fenêtre flottante, parfois petite : il en sort
        setWindowFlags(Qt::ToolTip | Qt::FramelessWindowHint);
        setAttribute(Qt::WA_TranslucentBackground);
        move(parent->mapToGlobal(corner));
    } else move(corner);
    inside_ = QPointF(at - corner);
    show();
    raise();
}

void ColorHud::pickSquare(QPointF q)
{
    s_ = static_cast<float>(std::clamp((q.x() - field_.left()) / field_.width(), 0.0, 1.0));
    v_ = static_cast<float>(std::clamp(1 - (q.y() - field_.top()) / field_.height(), 0.0, 1.0));
}

std::optional<QColor> ColorHud::pick(QPointF p)
{
    const QPointF q = isWindow() ? mapFromGlobal(parentWidget()->mapToGlobal(p)) : p - QPointF(pos());
    const QRectF square(field_);
    bool picked = true;
    if (square.contains(q)) {
        pickSquare(q);
        inside_ = q;
    } else {
        picked = false;
        if (inside_ && !wheel_.isEmpty()) { // la roue garde la couleur du bord franchi
            const QPointF from = *inside_, d = q - from;
            double t = 1;
            if (d.x() > 0) t = std::min(t, (square.right() - from.x()) / d.x());
            if (d.x() < 0) t = std::min(t, (square.left() - from.x()) / d.x());
            if (d.y() > 0) t = std::min(t, (square.bottom() - from.y()) / d.y());
            if (d.y() < 0) t = std::min(t, (square.top() - from.y()) / d.y());
            pickSquare(from + d * std::max(0.0, t));
            picked = true;
        }
        inside_.reset();
        if (QRectF(strip_).contains(q)) {
            h_ = static_cast<float>(std::clamp(1 - (q.y() - strip_.top()) / strip_.height(), 0.0, 1.0));
            picked = true;
        } else if (!wheel_.isEmpty()) {
            const QPointF c = q - QRectF(wheel_).center();
            const double r = std::hypot(c.x(), c.y()), outer = wheel_.width() / 2.0;
            if (r <= outer && r >= outer - kRing) { // 0° en haut, dans le sens des aiguilles d'une montre
                const double turn = std::atan2(c.x(), -c.y()) / (2 * std::numbers::pi);
                h_ = static_cast<float>(turn < 0 ? turn + 1 : turn);
                picked = true;
            }
        }
    }
    if (!picked) return std::nullopt;
    update();
    return color();
}

void ColorHud::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    // Carré : du blanc à la teinte, assombri vers le bas
    const QRect f = field_;
    QLinearGradient across(f.topLeft(), f.topRight()), down(f.topLeft(), f.bottomLeft());
    across.setColorAt(0, Qt::white);
    across.setColorAt(1, QColor::fromHsvF(h_, 1, 1));
    down.setColorAt(0, QColor(0, 0, 0, 0));
    down.setColorAt(1, Qt::black);
    p.fillRect(f, across);
    p.fillRect(f, down);
    p.setClipRect(f);
    const QPointF dot(f.left() + s_ * static_cast<float>(f.width()), f.top() + (1 - v_) * static_cast<float>(f.height()));
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(v_ > 0.6f && s_ < 0.5f ? Qt::black : Qt::white, 1.5));
    p.drawEllipse(dot, 5, 5);
    p.setClipping(false);
    if (!wheel_.isEmpty()) {
        const QRectF outer(wheel_);
        const QPointF c = outer.center();
        QConicalGradient hues(c, 90); // Qt tourne dans l'autre sens
        for (int i = 0; i <= 6; ++i) hues.setColorAt(i / 6.0, QColor::fromHsvF(1 - static_cast<float>(i) / 6, 1, 1));
        QPainterPath ring;
        ring.addEllipse(outer);
        ring.addEllipse(outer.adjusted(kRing, kRing, -kRing, -kRing));
        p.fillPath(ring, hues);
        const double turn = h_ * 2 * std::numbers::pi;
        const QPointF way(std::sin(turn), -std::cos(turn));
        for (const auto& [color, width] : {std::pair(QColor(0, 0, 0, 160), 3.0), std::pair(QColor(Qt::white), 1.5)}) {
            p.setPen(QPen(color, width));
            p.drawLine(c + way * (outer.width() / 2 - kRing), c + way * (outer.width() / 2));
        }
        return;
    }
    // Bande : 360° en haut, 0° en bas, comme le sélecteur de couleurs
    const QRect s = strip_;
    QLinearGradient hues(s.topLeft(), s.bottomLeft());
    for (int i = 0; i <= 6; ++i) hues.setColorAt(i / 6.0, QColor::fromHsvF(1 - static_cast<float>(i) / 6, 1, 1));
    p.fillRect(s, hues);
    const double y = s.top() + (1 - h_) * static_cast<float>(s.height());
    p.setPen(QPen(QColor(0, 0, 0, 160), 1)); // lisibles sur toute image : le sélecteur n'a pas de cadre
    p.setBrush(Qt::white);
    p.drawPolygon(QPolygonF{{s.left() - 6.0, y - 4}, {s.left() - 1.0, y}, {s.left() - 6.0, y + 4}});
    p.drawPolygon(QPolygonF{{s.right() + 7.0, y - 4}, {s.right() + 2.0, y}, {s.right() + 7.0, y + 4}});
}

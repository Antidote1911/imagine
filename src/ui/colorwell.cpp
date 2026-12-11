#include "colorwell.h"
#include "colorpicker.h"

#include "icons.h"

#include <QMouseEvent>
#include <QPainter>

ColorWell::ColorWell(ToolState* tools, QWidget* parent) : QWidget(parent), tools_(tools)
{
    setFixedSize(sizeHint());
    setToolTip(tr("Couleurs de premier plan et d'arrière-plan\nD : couleurs par défaut — X : permuter"));
}

void ColorWell::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    const auto square = [&](const QRect& r, const QColor& c) {
        p.fillRect(r, QColor(0xe6, 0xe6, 0xe6));
        p.fillRect(r.adjusted(1, 1, -1, -1), Qt::black);
        p.fillRect(r.adjusted(2, 2, -2, -2), c);
    };
    square(backgroundRect(), tools_->background);
    square(foregroundRect(), tools_->foreground);
    p.drawPixmap(swapRect().topLeft(), icons::pixmap(QStringLiteral("corner-up-right"), 14, QColor(0xd2, 0xd2, 0xd6)));
    // Couleurs par défaut : petit carré noir sur carré blanc
    const QRect d = defaultRect();
    p.fillRect(QRect(d.x() + 5, d.y() + 5, 8, 8), Qt::white);
    p.fillRect(QRect(d.x() + 1, d.y() + 1, 8, 8), QColor(0xd2, 0xd2, 0xd6));
    p.fillRect(QRect(d.x() + 2, d.y() + 2, 6, 6), Qt::black);
}

void ColorWell::mousePressEvent(QMouseEvent* e)
{
    const QPoint pos = e->position().toPoint();
    if (swapRect().contains(pos)) {
        std::swap(tools_->foreground, tools_->background);
    } else if (defaultRect().contains(pos)) {
        tools_->foreground = Qt::black;
        tools_->background = Qt::white;
    } else if (foregroundRect().contains(pos) || backgroundRect().contains(pos)) {
        const bool fg = foregroundRect().contains(pos);
        QColor& target = fg ? tools_->foreground : tools_->background;
        const QColor c = ColorPickerDialog::getColor(target, window(),
                                                fg ? tr("Sélecteur de couleurs (couleur de premier plan)")
                                                   : tr("Sélecteur de couleurs (couleur d'arrière-plan)"));
        if (!c.isValid()) return;
        target = c;
    } else {
        return;
    }
    update();
    emit changed();
}

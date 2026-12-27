#include "colorwell.h"
#include "colorpicker.h"

#include "icons.h"

#include <QHelpEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>

ColorWell::ColorWell(ToolState* tools, QWidget* parent) : QWidget(parent), tools_(tools)
{
    setFixedSize(sizeHint());
    setToolTip(tr("Couleurs de premier plan et d'arrière-plan\nD : couleurs par défaut — X : permuter"));
}

void ColorWell::setLarge(bool large)
{
    if (large_ == large) return;
    large_ = large;
    setFixedSize(sizeHint());
    update();
}

void ColorWell::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    const auto square = [&](const QRect& r, const QColor& c) {
        p.fillRect(r, QColor(0xe6, 0xe6, 0xe6));
        p.fillRect(r.adjusted(1, 1, -1, -1), Qt::black);
        p.fillRect(r.adjusted(2, 2, -2, -2), shown ? shown(c) : c);
    };
    square(backgroundRect(), tools_->background);
    square(foregroundRect(), tools_->foreground);
    if (editing) {
        p.setPen(QPen(palette().color(QPalette::Highlight), 2));
        p.drawRect(editing() ? backgroundRect() : foregroundRect());
    }
    p.drawPixmap(swapRect().topLeft(), icons::pixmap(QStringLiteral("corner-up-right"), 14, QColor(0xd2, 0xd2, 0xd6)));
    // Couleurs par défaut : petit carré noir sur carré blanc
    const QRect d = defaultRect();
    p.fillRect(QRect(d.x() + 5, d.y() + 5, 8, 8), Qt::white);
    p.fillRect(QRect(d.x() + 1, d.y() + 1, 8, 8), QColor(0xd2, 0xd2, 0xd6));
    p.fillRect(QRect(d.x() + 2, d.y() + 2, 6, 6), Qt::black);
}

// Avec la Pipette, un clic prélève la couleur du carré au lieu d'ouvrir le sélecteur (PhotoCraft 4a89122baf, #11012)
bool ColorWell::sampling() const { return tools_->tool == Tool::Eyedropper; }

bool ColorWell::event(QEvent* e)
{
    if (e->type() == QEvent::ToolTip) {
        const QPoint pos = static_cast<QHelpEvent*>(e)->pos();
        const bool fg = foregroundRect().contains(pos), bg = !fg && backgroundRect().contains(pos);
        if (fg || bg) {
            QToolTip::showText(static_cast<QHelpEvent*>(e)->globalPos(),
                               sampling() ? (fg ? tr("Prélever la couleur de premier plan") : tr("Prélever la couleur d'arrière-plan"))
                                          : (fg ? tr("Définir la couleur de premier plan") : tr("Définir la couleur d'arrière-plan")),
                               this);
            return true;
        }
    }
    return QWidget::event(e);
}

void ColorWell::mousePressEvent(QMouseEvent* e)
{
    const QPoint pos = e->position().toPoint();
    if (swapRect().contains(pos)) {
        tools_->swapColors();
    } else if (defaultRect().contains(pos)) {
        tools_->resetColors();
    } else if (foregroundRect().contains(pos) || backgroundRect().contains(pos)) {
        const bool fg = foregroundRect().contains(pos);
        if (sampling()) { // prélevée : l'arrière-plan passe au premier plan, et le premier plan à l'arrière-plan
            if (fg) return;
            tools_->swapColors();
            update();
            emit changed();
            return;
        }
        if (editing && editing() == fg) {
            emit editRequested(!fg);
            return;
        }
        QColor& target = fg ? tools_->foreground : tools_->background;
        ColorPickerDialog picker(target, window(), fg ? tr("Sélecteur de couleurs (couleur de premier plan)")
                                                     : tr("Sélecteur de couleurs (couleur d'arrière-plan)"));
        picker.useLight();
        if (preparePicker) preparePicker(picker);
        if (const auto inks = tools_->pickedValues(!fg, img::ColorMode::Cmyk)) picker.setPickedInks(*inks);
        else if (const auto lab = tools_->pickedValues(!fg, img::ColorMode::Lab)) picker.setPickedLab({(*lab)[0] * 100, (*lab)[1] * 255 - 128, (*lab)[2] * 255 - 128});
        if (picker.exec() != QDialog::Accepted) return;
        target = picker.color();
        std::optional<ToolState::PickedValues>& pick = tools_->picks[fg ? 0 : 1];
        pick.reset();
        if (const auto inks = picker.pickedInks()) pick = ToolState::PickedValues{target, img::ColorMode::Cmyk, *inks};
        else if (const auto lab = picker.pickedLab()) pick = ToolState::PickedValues{target, img::ColorMode::Lab, {(*lab)[0] / 100, ((*lab)[1] + 128) / 255, ((*lab)[2] + 128) / 255}};
    } else {
        return;
    }
    update();
    emit changed();
}

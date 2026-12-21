// Pipettes communes à Plage de couleurs et Remplacement de couleur.
#pragma once

#include "icons.h"

#include <QButtonGroup>
#include <QKeyEvent>
#include <QPainter>
#include <QWidget>

#include <functional>

namespace imagepick {

inline QCursor pickCursor(int mode)
{
    QPixmap pm(28, 24);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.drawPixmap(0, 0, icons::pixmap(QStringLiteral("pipette"), 22, Qt::white));
    if (mode != 0) {
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::black);
        p.drawEllipse(15, 11, 12, 12);
        p.drawPixmap(15, 11, icons::pixmap(mode == 1 ? QStringLiteral("plus") : QStringLiteral("minus"), 12, Qt::white));
    }
    p.end();
    return QCursor(pm, 2, 20);
}

// Les touches changent temporairement la vignette ou la pipette sans modifier les boutons choisis.
class SampleTools : public QObject {
public:
    explicit SampleTools(QButtonGroup* group) : group_(group) {}
    void watch(QWidget* dialog)
    {
        dialog->installEventFilter(this);
        for (QWidget* child : dialog->findChildren<QWidget*>()) child->installEventFilter(this);
    }
    int toolFor(Qt::KeyboardModifiers modifiers) const
    {
        if (modifiers & Qt::ShiftModifier) return 1;
        if (modifiers & Qt::AltModifier) return 2;
        return group_->checkedId();
    }
    QCursor cursor() const { return cursors_[toolFor(mods)]; }

    Qt::KeyboardModifiers mods;
    std::function<void()> changed;
protected:
    bool eventFilter(QObject*, QEvent* e) override
    {
        Qt::KeyboardModifiers next = mods;
        if (e->type() == QEvent::WindowDeactivate) next = {};
        else if (e->type() == QEvent::KeyPress || e->type() == QEvent::KeyRelease) {
            const auto* key = static_cast<QKeyEvent*>(e);
            if (key->isAutoRepeat()) return false;
            const bool down = e->type() == QEvent::KeyPress;
            if (key->key() == Qt::Key_Control) next.setFlag(Qt::ControlModifier, down);
            if (key->key() == Qt::Key_Shift) next.setFlag(Qt::ShiftModifier, down);
            if (key->key() == Qt::Key_Alt) next.setFlag(Qt::AltModifier, down);
        }
        if (mods != next) {
            mods = next;
            changed();
        }
        return false;
    }

private:
    QButtonGroup* group_;
    QCursor cursors_[3] = {pickCursor(0), pickCursor(1), pickCursor(2)};
};

} // namespace imagepick

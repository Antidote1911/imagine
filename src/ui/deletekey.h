#pragma once

#include <QKeyEvent>
#include <QWidget>

#include <functional>

// Suppr ou Retour arrière dans une liste de panneau : avant les raccourcis, et seulement quand la liste elle-même a le clavier.
// act(false) dit si la ligne choisie prend la touche, act(true) agit ; faux : la touche garde son rôle
class DeleteKey : public QObject {
public:
    DeleteKey(QWidget* list, std::function<bool(bool press)> act) : QObject(list), act_(std::move(act)) { list->installEventFilter(this); }

protected:
    bool eventFilter(QObject* list, QEvent* event) override
    {
        if (event->type() != QEvent::ShortcutOverride && event->type() != QEvent::KeyPress) return false;
        const auto* e = static_cast<QKeyEvent*>(event);
        if ((e->key() != Qt::Key_Delete && e->key() != Qt::Key_Backspace) || (e->modifiers() & ~Qt::KeypadModifier) || !static_cast<QWidget*>(list)->hasFocus() || !act_(false))
            return false;
        event->accept();
        if (event->type() == QEvent::KeyPress && !e->isAutoRepeat()) act_(true);
        return true;
    }

private:
    std::function<bool(bool)> act_;
};

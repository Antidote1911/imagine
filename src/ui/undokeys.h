// Annuler et Rétablir depuis un champ d'une boîte qui a son propre historique : la frappe en cours d'abord, puis les pas de la
// boîte. Sans lui, un champ garde ces touches même quand il n'a rien à défaire (PhotoCraft #18553).
#pragma once

#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QKeyEvent>
#include <QLineEdit>
#include <QObject>
#include <QWidget>

#include <functional>
#include <utility>

class UndoKeys final : public QObject {
public:
    UndoKeys(QWidget* dialog, std::function<void(bool back)> step) : QObject(dialog), dialog_(dialog), step_(std::move(step))
    {
        qApp->installEventFilter(this); // des champs naissent pendant que la boîte est ouverte
    }

private:
    bool eventFilter(QObject* object, QEvent* e) override
    {
        if (e->type() != QEvent::KeyPress && e->type() != QEvent::ShortcutOverride) return false;
        const auto* key = static_cast<QKeyEvent*>(e);
        const bool back = key->matches(QKeySequence::Undo);
        if (!back && !key->matches(QKeySequence::Redo)) return false;
        auto* field = qobject_cast<QWidget*>(object);
        if (!field || field->window() != dialog_) return false;
        const auto* text = qobject_cast<QLineEdit*>(field);
        const auto* list = qobject_cast<QComboBox*>(field);
        if (!text && !qobject_cast<QAbstractSpinBox*>(field) && !(list && list->isEditable())) return false;
        if (!text) text = field->findChild<QLineEdit*>();
        if (text && !text->isReadOnly() && (back ? text->isUndoAvailable() : text->isRedoAvailable())) return false;
        e->accept();
        if (e->type() == QEvent::KeyPress) step_(back);
        return true;
    }

    QWidget* dialog_;
    std::function<void(bool)> step_;
};

#pragma once

#include <QApplication>
#include <QKeyEvent>

#include <functional>
#include <utility>

// Échap pendant un glisser qui n'a pas forcément le clavier : l'appelle au lieu du canevas et des raccourcis, tant qu'il existe
class EscapeWatch : public QObject {
public:
    explicit EscapeWatch(std::function<void()> run) : run_(std::move(run)) { qApp->installEventFilter(this); }

protected:
    bool eventFilter(QObject*, QEvent* event) override
    {
        const bool press = event->type() == QEvent::KeyPress;
        if ((!press && event->type() != QEvent::ShortcutOverride) || static_cast<QKeyEvent*>(event)->key() != Qt::Key_Escape) return false;
        event->accept();
        if (press) {
            const auto run = run_; // il peut détruire ce filtre
            run();
        }
        return true;
    }

private:
    std::function<void()> run_;
};

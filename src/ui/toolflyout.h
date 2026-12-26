// Volet d'un groupe d'outils ouvert sous le pointeur (PhotoCraft #28430) : les entrées du menu du bouton, dans une petite
// fenêtre qui ne prend ni la souris ni le clavier. Un appui, Échap ou la sortie du pointeur le ferment.
#pragma once

#include <QFrame>
#include <QPointer>
#include <QTimer>

class QKeyEvent;
class QMenu;
class QToolButton;

class ToolFlyout : public QFrame
{
    Q_OBJECT
public:
    static constexpr int kLeaveDelay = 300; // ms hors du bouton et du volet avant de le fermer

    explicit ToolFlyout(QWidget* parent);
    // Le pointeur entre sur un bouton de la barre : son volet s'ouvre aussitôt, à la place d'un autre
    void enter(QToolButton* button, QMenu* menu);
    void leave(QToolButton* button);
    void close(bool untilLeave = false); // untilLeave : pas de réouverture tant que le pointeur n'a pas quitté le bouton
    QToolButton* openedBy() const { return isVisible() ? button_.data() : nullptr; }

protected:
    bool event(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    void step(int by);
    bool takesKey(const QKeyEvent* event) const;
    int row_ = -1; // entrée prise au clavier
    QPointer<QToolButton> button_, closed_;
    QTimer away_;
};

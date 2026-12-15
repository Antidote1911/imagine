#pragma once

// Barre des tâches contextuelle de l'outil Texte (Photoshop, disposition de PhotoCraft) : une petite barre flottante
// sous le texte en cours de saisie. De gauche à droite : la poignée, la famille de polices, le corps, la couleur du
// texte, les trois alignements, Créer un texte déformé, puis le menu « ⋯ » (masquer la barre, réinitialiser ou
// épingler sa position).
//
// La barre est posée sur la vue du document. Elle suit le texte, sous lui (au-dessus s'il n'y a pas la place) ; un
// glisser par la poignée la pose ailleurs jusqu'au prochain texte, ou pour de bon quand sa position est épinglée.

#include <QFrame>
#include <QPoint>
#include <QRectF>

class QDoubleSpinBox;
class QFontComboBox;
class QToolButton;
struct ToolState;

class TypeTaskBar : public QFrame {
    Q_OBJECT
public:
    explicit TypeTaskBar(ToolState* tools, QWidget* parent = nullptr);

    void refresh(); // reprend les réglages du texte (police, corps, couleur, alignement)
    // Place la barre dans la vue (taille view) sous anchor, l'étendue du texte dans la vue. context identifie le texte
    // saisi : un autre texte remet une barre déplacée (mais pas épinglée) à sa place automatique.
    void place(QRectF anchor, QSize view, std::pair<const void*, int> context);
    void resetPosition();
    bool pinned() const { return pinned_; }
    void setPinned(bool on) { pinned_ = on; }
    // Pour les tests : déplace la barre comme un glisser de la poignée
    void dragTo(QPoint p)
    {
        custom_ = true;
        customPos_ = p;
        move(p);
    }
    bool moved() const { return custom_; }

signals:
    void changed();       // un réglage du texte a changé (ToolState::text)
    void warpRequested(); // Créer un texte déformé
    void hideRequested(); // « Masquer la barre » du menu ⋯
    void pinnedChanged(bool on);

protected:
    bool eventFilter(QObject* watched, QEvent* e) override;

private:
    ToolState* tools_;
    QFontComboBox* family_ = nullptr;
    QDoubleSpinBox* size_ = nullptr;
    QToolButton* color_ = nullptr;
    QToolButton* align_[3] = {};
    QWidget* grip_ = nullptr;
    bool syncing_ = false;
    bool pinned_ = false;          // position épinglée : gardée d'un texte à l'autre
    bool custom_ = false;          // déplacée par la poignée
    QPoint customPos_;             // position choisie, dans la vue
    std::pair<const void*, int> context_{nullptr, -2};
    QRectF anchor_; // dernier placement : le texte et la taille de la vue
    QSize view_;
    QPoint dragStart_, dragOrigin_; // glisser de la poignée (coordonnées globales, position de départ)
    bool dragging_ = false;
};

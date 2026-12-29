#pragma once

// Barre des tâches contextuelle d'un calque de texte (Photoshop, disposition de PhotoCraft) : une petite barre flottante
// sous le texte en cours de saisie, ou sous le calque de texte choisi seul. De gauche à droite : la poignée, la famille de polices, le corps, la couleur du
// texte, les trois alignements, Texte dynamique, Plus d'options de texte, puis le menu « ⋯ » (plus de propriétés, masquer la
// barre, réinitialiser ou épingler sa position).
//
// La barre est posée sur la vue du document, sous le texte, alignée sur son bord gauche (ContextTaskBar).

#include "contexttaskbar.h"

class QDoubleSpinBox;
class QFontComboBox;
class QToolButton;
struct ToolState;

class TypeTaskBar : public ContextTaskBar {
    Q_OBJECT
public:
    explicit TypeTaskBar(ToolState* tools, QAction* dynamic, QWidget* parent = nullptr); // dynamic : la bascule Texte dynamique

    void refresh(bool mask = false); // reprend les réglages du texte ; mask : un masque de texte est en saisie

signals:
    void familyHovered(const QString& family);
    void textColorTried(const QColor& color); // sélecteur de couleurs du texte ouvert ; invalide : l'essai finit
    void changed();       // un réglage du texte a changé (ToolState::text)
    void propertiesRequested(); // Plus de propriétés
    void sizesHeld(bool restore); // début d'un glissement sur des corps différents ; restore : Échap, les rendre

private:
    void addTextOptions();

    ToolState* tools_;
    QFontComboBox* family_ = nullptr;
    QDoubleSpinBox* size_ = nullptr;
    QToolButton* color_ = nullptr;
    QToolButton* align_[3] = {};
    QToolButton* options_ = nullptr; // Plus d'options de texte
    QDoubleSpinBox* leading_ = nullptr;
    QDoubleSpinBox* tracking_ = nullptr;
    QToolButton* styles_[3] = {};
    bool syncing_ = false, sizesHeld_ = false;
};

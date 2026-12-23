#pragma once

// Barre des tâches contextuelle de l'outil Texte (Photoshop, disposition de PhotoCraft) : une petite barre flottante
// sous le texte en cours de saisie. De gauche à droite : la poignée, la famille de polices, le corps, la couleur du
// texte, les trois alignements, Texte dynamique, Créer un texte déformé, puis le menu « ⋯ » (plus de propriétés, masquer la
// barre, réinitialiser ou épingler sa position).
//
// La barre est posée sur la vue du document, centrée sous le texte (ContextTaskBar).

#include "contexttaskbar.h"

class QDoubleSpinBox;
class QFontComboBox;
class QToolButton;
struct ToolState;

class TypeTaskBar : public ContextTaskBar {
    Q_OBJECT
public:
    explicit TypeTaskBar(ToolState* tools, QAction* dynamic, QWidget* parent = nullptr); // dynamic : la bascule Texte dynamique

    void refresh(); // reprend les réglages du texte (police, corps, couleur, alignement)

signals:
    void familyHovered(const QString& family);
    void changed();       // un réglage du texte a changé (ToolState::text)
    void warpRequested(); // Créer un texte déformé
    void propertiesRequested(); // Plus de propriétés
    void sizesHeld(bool restore); // début d'un glissement sur des corps différents ; restore : Échap, les rendre

private:
    ToolState* tools_;
    QFontComboBox* family_ = nullptr;
    QDoubleSpinBox* size_ = nullptr;
    QToolButton* color_ = nullptr;
    QToolButton* align_[3] = {};
    bool syncing_ = false, sizesHeld_ = false;
};

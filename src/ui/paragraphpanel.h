// Panneau Paragraphe de Photoshop : sept alignements (gauche, centre, droite, justifier avec la dernière ligne à
// gauche, au centre, à droite, tout justifier), retraits (marge gauche, marge droite, première ligne), espace avant et
// après le paragraphe, Césure. Il montre et change les réglages de l'outil Texte (ToolState::text) ; la fenêtre les
// applique au texte en cours de saisie ou au calque de texte actif.
#pragma once

#include <QWidget>

struct ToolState;
class QCheckBox;
class QDoubleSpinBox;
class QToolButton;

class ParagraphPanel : public QWidget {
    Q_OBJECT
public:
    explicit ParagraphPanel(ToolState* tools, QWidget* parent = nullptr, bool properties = false);
    void setTarget(bool point, bool vertical);
    void refresh();
    QToolButton* alignButton(int k) const { return align_[k]; } // ordre de Photoshop
    QDoubleSpinBox* field(int k) const { return fields_[k]; }   // retraits gauche, droite, première ligne ; espace avant, après

signals:
    void changed();

private:
    void read();
    ToolState* tools_;
    QToolButton* align_[7] = {};
    QDoubleSpinBox* fields_[5] = {};
    QCheckBox* hyphenate_ = nullptr;
    bool syncing_ = false;
};

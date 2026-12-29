// Panneau Paragraphe de Photoshop : sept alignements (gauche, centre, droite, justifier avec la dernière ligne à
// gauche, au centre, à droite, tout justifier), sens du paragraphe, retraits (marge gauche, marge droite, première ligne), espace avant et
// après le paragraphe. Il montre et change les réglages de l'outil Texte (ToolState::text) ; la fenêtre les applique aux
// paragraphes sélectionnés du texte en cours de saisie (à celui du point d'insertion), sinon aux calques de texte choisis.
#pragma once

#include <QWidget>

#include "core/textlayer.h"

#include <functional>

struct ToolState;
class QCheckBox;
class QDoubleSpinBox;
namespace TypeFields {
class LimitSpin;
}
class QMenu;
class QToolButton;

class ParagraphPanel : public QWidget {
    Q_OBJECT
public:
    explicit ParagraphPanel(ToolState* tools, QWidget* parent = nullptr, bool properties = false);
    void setTarget(bool point, bool vertical);
    void refresh();
    void fillMenu(QMenu& menu, bool text = false); // lignes de Photoshop ; text : il y a un texte à réinitialiser
    void editJustification();   // boîte Justification
    void editHyphenation();     // boîte Césure : ce que la césure a le droit de couper
    QToolButton* alignButton(int k) const { return align_[k]; } // ordre de Photoshop
    QToolButton* directionButton(int k) const { return direction_[k]; } // automatique, de gauche à droite, de droite à gauche
    QToolButton* listButton(int k) const { return list_[k]; } // à puces, numérotée ; seul le panneau Paragraphe les a
    QDoubleSpinBox* field(int k) const; // retraits gauche, droite, première ligne ; espace avant, après

    std::function<bool()> editingText; // une saisie de texte est ouverte : les boîtes Justification et Césure ont leur aperçu
    std::function<QString()> refusal;  // pourquoi le texte visé ne peut pas changer (vide : il le peut)

signals:
    void changed();
    void previewRequested(const img::ParaPatch& change); // vide : fin de l'aperçu
    void resetRequested(); // Réinitialiser le paragraphe

protected:
    bool eventFilter(QObject* object, QEvent* event) override;

private:
    void readAlign(int k);
    void readField(int i);
    ToolState* tools_;
    QToolButton* align_[7] = {};
    QToolButton* direction_[3] = {};
    QToolButton* list_[2] = {};
    TypeFields::LimitSpin* fields_[5] = {};
    QCheckBox* hyphenate_ = nullptr;
    bool syncing_ = false;
};

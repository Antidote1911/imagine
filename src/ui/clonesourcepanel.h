// Panneau Source de duplication, comme dans Photoshop : les cinq sources du Tampon de duplication et du Correcteur,
// le décalage, la largeur et la hauteur (liées ou non), l'angle, les symétries, « Réinitialiser la transformation »,
// puis les options de l'incrustation (Afficher l'incrustation, Opacité, mode, Ecrêté, Masquer automatiquement,
// Inverser). Les réglages de vidéo (Décalage d'image, Verrouiller l'image) sont présents et grisés.
#pragma once

#include <QWidget>

#include <array>
#include <functional>

struct ToolState;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QSpinBox;
class QToolButton;

class CloneSourcePanel : public QWidget {
    Q_OBJECT
public:
    explicit CloneSourcePanel(ToolState* tools, QWidget* parent = nullptr);
    std::function<double()> resolution; // du document en cours, pour les longueurs de X et Y ; vide : 72 ppp
    void refresh(); // les champs d'après la source active

signals:
    void changed(); // réglage modifié : la vue redessine l'incrustation

private:
    void apply();

    ToolState* tools_;
    bool syncing_ = false;
    std::array<QToolButton*, 5> buttons_{};
    QLabel* sourceName_ = nullptr;
    QDoubleSpinBox *x_ = nullptr, *y_ = nullptr, *width_ = nullptr, *height_ = nullptr, *angle_ = nullptr;
    QToolButton *link_ = nullptr, *flipH_ = nullptr, *flipV_ = nullptr, *reset_ = nullptr;
    QCheckBox *show_ = nullptr, *clipped_ = nullptr, *autoHide_ = nullptr, *invert_ = nullptr;
    QSpinBox* opacity_ = nullptr;
    QComboBox* blend_ = nullptr;
};

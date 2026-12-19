// Éditeur de dégradé de Photoshop : paramètres prédéfinis, nom, type, lissage, la barre du dégradé avec ses arrêts
// d'opacité (au-dessus) et de couleur (au-dessous) et leurs milieux, puis le groupe Arrêts.
#pragma once

#include "core/gradientpresets.h"

#include <QColor>
#include <QWidget>

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// La barre du dégradé : un clic au-dessus ou au-dessous ajoute un arrêt, on le tire pour le déplacer, loin de la
// barre pour le supprimer ; les losanges entre l'arrêt choisi et ses voisins sont les milieux
class GradientBar : public QWidget {
    Q_OBJECT
public:
    enum class Row { Opacity, Color };
    struct Selection {
        Row row = Row::Color;
        int index = 0;         // l'arrêt
        bool midpoint = false; // le milieu du segment index → index + 1
    };
    GradientBar(img::GradientPreset gradient, QColor foreground, QColor background, QWidget* parent = nullptr);
    const img::GradientPreset& gradient() const { return gradient_; }
    void setGradient(const img::GradientPreset& g);
    void setMethod(img::GradientMethod m);
    Selection selection() const { return selection_; }
    bool dragging() const { return dragging_; }
    void select(Selection s);
    // Pour les champs du groupe Arrêts : la position (0 à 1) de l'arrêt ou du milieu choisi
    float location() const;
    void setLocation(float v);
    float opacity() const;
    void setOpacity(float v);
    img::GradientPreset::ColorStop color() const;
    void setColor(const img::GradientPreset::ColorStop& c);
    bool canDelete() const;
    void deleteSelected();
    // Pour les tests : le point du widget d'un arrêt ou d'un milieu
    QPoint markerPoint(Selection s) const;
    QRect barRect() const;

signals:
    void changed();
    void selectionChanged();
    void dragFinished();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;

private:
    float toT(int x) const;
    int toX(float t) const;
    std::optional<Selection> hit(QPoint p) const;
    void sortKeeping();
    std::vector<float>& mids(Row r);
    int stopCount(Row r) const;
    float stopAt(Row r, int i) const;
    void fitMidpoints();
    img::GradientPreset gradient_;
    QColor foreground_, background_;
    img::GradientMethod method_ = img::GradientMethod::Classic;
    Selection selection_;
    bool dragging_ = false, removing_ = false;
};

// La boîte ; live est appelé à chaque changement (aperçu en direct). Annuler : std::nullopt
// Fichiers .grd de la bibliothèque des dégradés : import par la boîte d'ouverture (erreurs et remarques en boîte de
// message), export des dégradés donnés (chacun avec le chemin de ses groupes) par la boîte d'enregistrement
void importGradientsFile(QWidget* parent);
void exportGradientsFile(QWidget* parent, const std::vector<std::pair<img::GradientPreset, std::vector<std::string>>>& items);

std::optional<img::GradientPreset> editGradient(QWidget* parent, const img::GradientPreset& start, const QColor& foreground, const QColor& background,
                                                img::GradientMethod method = img::GradientMethod::Classic,
                                                const std::function<void(const img::GradientPreset&)>& live = {});

// Curseur dont la piste n'est pas proportionnelle à la valeur, comme ceux de PhotoCraft : value() reste la valeur, seule
// sa place le long de la piste change. Un clic sur la piste y amène la valeur.
#pragma once

#include <QColor>
#include <QList>
#include <QPointer>
#include <QSlider>

enum class TrackScale {
    Linear,
    Log,       // plages où max/min dépasse 500 (règle de PhotoCraft, LOG_SLIDER_RATIO)
    Cube,      // Contour progressif des masques (Power(3))
    Radius,    // Tons foncés/Tons clairs, Rayon : 30 px sur 2500 vers 17 % de la piste (Power(2.5), PhotoCraft #26567)
    DustRadius,    // Antipoussière, Rayon : 1 à 100 px sur plus de la moitié de la piste (PhotoCraft #29536)
    DustThreshold, // Antipoussière, Seuil : 0 à 160 sur 85 % de la piste
    // Pistes relevées par PhotoCraft (#27228, #29760, #30272, #30325, #30813, #31153, #32268, #32358)
    LongBlur,       // Flou directionnel, Distance ; Flou par moyenne, Rayon : 1 à 2000 px
    MeasuredRadius, // Passe-haut et Accentuation, Rayon : 0,1 à 1000 px
    GaussianRadius, // de même pour le Flou gaussien, en pixels entiers au-delà de 10
    MedianRadius,
    EmbossAmount,
    UnsharpAmount,
    Levels, // Seuil de l'Accentuation, Niveau du Tracé du contour : 0 à 255
    VectorFeather, // Contour progressif d'un masque vectoriel : 0 à 1000 px (PhotoCraft)
    PathTaper, // Effilé du Flou de tracé : 20 % au milieu (PhotoCraft #31527)
    BrushSize, // taille des formes de 1 à 5000 px : points relevés par PhotoCraft (SIZE_TRACK)
};

// L'échelle que PhotoCraft donne au curseur d'une plage
TrackScale trackScaleFor(double min, double max);
// Place (0 à 1) d'une valeur le long de la piste, et l'inverse
double trackPosition(TrackScale scale, double value, double min, double max);
double trackValue(TrackScale scale, double position, double min, double max);

class QSpinBox;
// Flèche au bout d'un champ de pourcentage : elle ouvre un curseur sur la même plage, sans arrêt de tabulation (PhotoCraft).
// Échap y ferme seulement (Closes), remet la valeur de l'ouverture (Start), ou défait le dernier geste ; ce dernier cas s'ouvre le
// bouton sous la flèche, et Entrée rend le champ au clavier (LastStep). pageKeys faux : Page précédente et suivante n'y font rien
enum class SliderEscape { Closes, Start, LastStep };
void addSliderArrow(QSpinBox* field, SliderEscape escape = SliderEscape::Closes, bool pageKeys = true);

// La valeur d'origine d'un champ, celle d'un réglage neuf
void setHomeValue(QWidget* field, double value);
// Le rail du curseur prend ces couleurs, de gauche à droite (propriété « trackColors »)
void colorSliderTrack(QSlider* slider, const QList<QColor>& colors);

class ScaledSlider : public QSlider {
    Q_OBJECT
public:
    explicit ScaledSlider(TrackScale scale, QWidget* parent = nullptr) : QSlider(Qt::Horizontal, parent), scale_(scale) {}
    TrackScale scale() const { return scale_; }
    // Aucune valeur à montrer : la piste seule, sans bouton
    void setBlank(bool blank);
    bool blank() const { return blank_; }
    // Un double-clic remet le champ qui va avec lui à sa valeur d'origine, si setHomeValue la lui a donnée (PhotoCraft #3099)
    void bringsHome(QWidget* field) { field_ = field; }

protected:
    void initStyleOption(QStyleOptionSlider* option) const override;
    void paintEvent(QPaintEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;

private:
    int valueAt(int x) const;
    TrackScale scale_;
    bool blank_ = false;
    QPointer<QWidget> field_;
    int grab_ = 0; // écart entre le pointeur et le centre du bouton
};

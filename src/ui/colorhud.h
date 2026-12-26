// Sélecteur de couleurs sur l'image (Maj + Alt + clic droit maintenu, PhotoCraft color_hud.rs) : le carré saturation et
// luminosité de la teinte, avec la bande des teintes à droite ou la roue des teintes autour (Préférences › Général, #25923).
// La couleur de départ est sous le pointeur, quitte à couper le sélecteur au bord de la fenêtre ; la vue garde la souris et
// dit où elle est ; relâcher le bouton ferme le sélecteur.
#pragma once

#include <QColor>
#include <QWidget>

#include <optional>

class ColorHud : public QWidget {
public:
    // Rang dans la liste des préférences
    enum Shape { StripSmall, StripMedium, StripLarge, WheelSmall, Wheel, WheelMedium, WheelLarge };

    // at : point de l'appui, en pixels du parent ; hue : la teinte (0 à 1) que prend un noir, un blanc ou un gris
    ColorHud(const QColor& start, float hue, Shape shape, QPoint at, QWidget* parent);
    // Le pointeur est en p (pixels du parent) : la couleur choisie, vide s'il n'est sur aucune partie
    std::optional<QColor> pick(QPointF p);
    QColor color() const { return QColor::fromHsvF(h_, s_, v_); }
    float hue() const { return h_; }
    QRect field() const { return field_; } // dans le sélecteur
    QRect strip() const { return strip_; } // vide pour une roue
    QRect wheel() const { return wheel_; } // le tour de la roue, vide pour une bande

protected:
    void paintEvent(QPaintEvent*) override;

private:
    static constexpr int kMark = 8, kRing = 60; // place des repères de la bande ; épaisseur de la roue
    void pickSquare(QPointF q);
    QRect field_, strip_, wheel_;
    std::optional<QPointF> inside_; // dernier point dans le carré, tant que le pointeur ne l'a pas quitté
    float h_ = 0, s_ = 0, v_ = 0; // 0 à 1 ; la teinte reste pour un gris
};

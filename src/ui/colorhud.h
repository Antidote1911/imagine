// Sélecteur de couleurs sur l'image (Maj + Alt + clic droit maintenu, PhotoCraft color_hud.rs) : le carré saturation et
// luminosité de la teinte, et la bande des teintes à droite. La couleur de départ est sous le pointeur ; la vue garde la
// souris et dit où elle est ; relâcher le bouton ferme le sélecteur.
#pragma once

#include <QColor>
#include <QWidget>

#include <optional>

class ColorHud : public QWidget {
public:
    // at : point de l'appui, en pixels du parent
    ColorHud(const QColor& start, QPoint at, QWidget* parent);
    // Le pointeur est en p (pixels du parent) : la couleur dessous, vide hors du carré et de la bande
    std::optional<QColor> pick(QPointF p);
    QColor color() const { return QColor::fromHsvF(h_, s_, v_); }
    QRect field() const { return {kPad, kPad, kPlot, kPlot}; } // dans le sélecteur
    QRect strip() const { return {kPad + kPlot + kGap, kPad, kStrip, kPlot}; }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    static constexpr int kPad = 8, kPlot = 240, kGap = 8, kStrip = 28;
    float h_ = 0, s_ = 0, v_ = 0; // 0 à 1 ; la teinte reste pour un gris
};

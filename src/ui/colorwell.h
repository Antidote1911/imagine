// Carrés de couleur de premier plan et d'arrière-plan, comme au bas de la barre d'outils de Photoshop :
// un clic ouvre le sélecteur ; les deux petites icônes rétablissent le noir et blanc (D) et permutent (X).
#pragma once

#include "toolstate.h"

#include <QWidget>

#include <functional>

class ColorPickerDialog;

class ColorWell : public QWidget {
    Q_OBJECT
public:
    explicit ColorWell(ToolState* tools, QWidget* parent = nullptr);
    QSize sizeHint() const override { return {44, 44}; }

    // Panneau Couleur : rend vrai si l'arrière-plan est la couleur modifiée. Le carré modifié est encadré, un clic sur
    // l'autre le choisit, un clic sur le carré modifié ouvre le sélecteur. Vide (barre d'outils) : toujours le sélecteur.
    std::function<bool()> editing;
    std::function<QColor(const QColor&)> shown; // Barre d'outils : la couleur telle que le carré la montre (gris d'un masque…)
    std::function<void(ColorPickerDialog&)> preparePicker; // pipette sur l'image pendant le choix

signals:
    void changed();
    void editRequested(bool background);

protected:
    bool event(QEvent*) override;
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;

private:
    bool sampling() const;
    QRect foregroundRect() const { return {2, 2, 24, 24}; }
    QRect backgroundRect() const { return {16, 16, 24, 24}; }
    QRect swapRect() const { return {28, 0, 14, 14}; }
    QRect defaultRect() const { return {0, 28, 14, 14}; }

    ToolState* tools_;
};

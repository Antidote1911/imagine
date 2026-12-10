// Carrés de couleur de premier plan et d'arrière-plan, comme au bas de la barre d'outils de Photoshop :
// un clic ouvre le sélecteur ; les deux petites icônes rétablissent le noir et blanc (D) et permutent (X).
#pragma once

#include "toolstate.h"

#include <QWidget>

class ColorWell : public QWidget {
    Q_OBJECT
public:
    explicit ColorWell(ToolState* tools, QWidget* parent = nullptr);
    QSize sizeHint() const override { return {44, 44}; }

signals:
    void changed();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;

private:
    QRect foregroundRect() const { return {2, 2, 24, 24}; }
    QRect backgroundRect() const { return {16, 16, 24, 24}; }
    QRect swapRect() const { return {28, 0, 14, 14}; }
    QRect defaultRect() const { return {0, 28, 14, 14}; }

    ToolState* tools_;
};

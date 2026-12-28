#pragma once

#include <QWidget>

#include <optional>

// Angle et arrondi d'une pointe, en haut du sélecteur de formes (PhotoCraft #11821, #25080, #25081) : un disque et sa croix,
// l'ellipse de la pointe, une flèche sur son grand axe et deux points sur le petit.
class TipEllipse : public QWidget {
    Q_OBJECT
public:
    explicit TipEllipse(QWidget* parent = nullptr);
    QSize sizeHint() const override { return {64, 64}; }
    void setTip(double degrees, double roundness);
    double angle() const { return angle_; }
    double roundness() const { return roundness_; }
    QPointF handle() const; // un des deux points de l'arrondi, depuis le centre ; l'autre est à l'opposé

signals:
    void edited(double degrees, double roundness);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    double radius() const; // grand rayon de l'ellipse
    void drag(QPointF position);
    void change(double degrees, double roundness);
    double angle_ = 0, roundness_ = 1;
    std::optional<bool> grab_; // vrai : un point de l'arrondi ; faux : la flèche
};

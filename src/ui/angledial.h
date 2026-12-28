#pragma once

#include <QWidget>

#include <optional>

// Cadran en degrés de l’Éclairage global, des styles de calque et du panneau Propriétés.
// Un glisser publie l’aperçu au fil des mouvements, puis un seul signal de fin.
class AngleDial : public QWidget {
    Q_OBJECT
public:
    explicit AngleDial(QWidget* parent = nullptr);
    QSize sizeHint() const override { return {30, 30}; }
    void setAngle(double degrees);
    void setCompass(bool on); // 0° en haut, dans le sens des aiguilles d'une montre, sans cran de Maj : la rotation de la vue
    bool dragging() const { return start_.has_value(); }

signals:
    void moved(double degrees);
    void finished();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    bool event(QEvent*) override;

private:
    void point(QMouseEvent* e);
    void change(double degrees);
    void step(double delta, Qt::KeyboardModifiers mods);
    double angle_ = 0;
    bool compass_ = false;
    std::optional<double> start_;
};

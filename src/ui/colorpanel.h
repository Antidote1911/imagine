// Panneaux « Couleur » (cube de teinte de Photoshop : carré saturation/luminosité et bande de teinte) et
// « Nuancier ».
#pragma once

#include "toolstate.h"

#include <QImage>
#include <QWidget>

class ColorWell;

class ColorPanel : public QWidget {
    Q_OBJECT
public:
    explicit ColorPanel(ToolState* tools, QWidget* parent = nullptr);
    void refresh(); // la couleur de premier plan a changé ailleurs

signals:
    void changed();

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;

private:
    QRect squareRect() const;
    QRect hueRect() const;
    void pickAt(QPoint pos);

    ToolState* tools_;
    ColorWell* well_;
    double hue_ = 0, sat_ = 0, val_ = 0; // 0 à 1
    QImage square_;                       // carré de la teinte courante
    double squareHue_ = -1;
    enum class Drag { None, Square, Hue } drag_ = Drag::None;
};

// Nuances ajoutées par l'utilisateur (Ajouter au nuancier), gardées dans les réglages et partagées par tous les
// nuanciers ouverts
class SwatchStore : public QObject {
    Q_OBJECT
public:
    static SwatchStore& instance();
    QList<QPair<QColor, QString>> user() const;
    void add(const QColor& color, const QString& name);
    QString nextName() const; // « Nuancier 1 », « Nuancier 2 »…
signals:
    void changed();
};

class SwatchesPanel : public QWidget {
    Q_OBJECT
public:
    explicit SwatchesPanel(ToolState* tools, QWidget* parent = nullptr);

signals:
    void changed();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;

private:
    static constexpr int kCell = 18;
    int columns() const { return std::max(1, (width() - 12) / kCell); }

    ToolState* tools_;
    QList<QColor> colors_;
    QStringList names_;
    void reload();
public:
    int swatchCount() const { return static_cast<int>(colors_.size()); }
    QColor swatch(int i) const { return colors_.value(i); }
};

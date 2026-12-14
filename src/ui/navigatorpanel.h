// Panneau Navigation, comme celui de Photoshop : vignette de l'image avec le cadre rouge de la partie affichée
// (cliquer ou glisser déplace la vue), puis le champ du zoom, les boutons zoom arrière et avant, et le curseur.
#pragma once

#include <QImage>
#include <QPointer>
#include <QWidget>

class CanvasWidget;
class QDoubleSpinBox;
class QSlider;
class QTimer;

class NavigatorPanel : public QWidget {
    Q_OBJECT
public:
    explicit NavigatorPanel(QWidget* parent = nullptr);
    void setCanvas(CanvasWidget* canvas);
    // Pour les tests : rectangle de la vignette dans le panneau, et clic dedans (position dans la vignette)
    QRectF thumbnailRect() const;
    void clickThumbnail(QPointF pos);
    double sliderZoom() const;

    // Curseur du zoom : position (0 à 1000) logarithmique entre le plus petit et le plus grand zoom
    static int sliderFromZoom(double zoom);
    static double zoomFromSlider(int value);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void showEvent(QShowEvent* e) override;

private:
    bool stale_ = false; // vignette à refaire quand le panneau se montrera
    void refreshThumbnail();
    void syncZoom();

    QPointer<CanvasWidget> canvas_;
    QWidget* proxy_;
    QImage thumb_;
    QDoubleSpinBox* field_;
    QSlider* slider_;
    QTimer* timer_;
    bool syncing_ = false;
};

// Panneau Navigation. Dans la vignette, glisser déplace la vue et Ctrl + glisser délimite la zone à afficher.
#pragma once

#include <QImage>
#include <QPointer>
#include <QWidget>

#include <optional>

class CanvasWidget;
class QDoubleSpinBox;
class QMenu;
class QSlider;
class QTimer;

class NavigatorPanel : public QWidget {
    Q_OBJECT
public:
    explicit NavigatorPanel(QWidget* parent = nullptr);
    void setCanvas(CanvasWidget* canvas);
    void fillMenu(QMenu& menu);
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
    void editOptions();
    std::optional<QRectF> zoomBox() const;
    void cancelDrag();

    QPointer<CanvasWidget> canvas_;
    QWidget* proxy_;
    QImage thumb_;
    QImage below_, above_;
    QDoubleSpinBox* field_;
    QSlider* slider_;
    QTimer* timer_;
    bool syncing_ = false;
    int frameIndex_ = 0;
    QColor frameColor_;
    enum class Drag { None, Pan, Zoom };
    Drag drag_ = Drag::None;
    QPointF start_, current_;
};

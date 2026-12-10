// Vue d'un document : affichage zoomé, navigation, et saisie des outils (souris et tablette).
//
// L'image fusionnée est gardée en cache ; seule la zone modifiée est recalculée puis redessinée.
#pragma once

#include "session.h"
#include "toolstate.h"

#include <QImage>
#include <QWidget>

#include <optional>

class CanvasWidget : public QWidget {
    Q_OBJECT
public:
    CanvasWidget(Session* session, ToolState* tools, QWidget* parent = nullptr);

    Session* session() const { return session_; }
    double zoom() const { return zoom_; }
    bool isStroking() const { return stroke_.has_value(); }

    void zoomBy(double factor);
    void zoomTo(double zoom, QPointF anchor); // anchor : point de la vue qui reste fixe
    void zoomActual();
    void fitToWindow();
    void toolChanged();

    QPointF toDoc(QPointF widgetPos) const { return (widgetPos - offset_) / zoom_; }
    QPointF fromDoc(QPointF docPos) const { return docPos * zoom_ + offset_; }

signals:
    void zoomChanged(double zoom);
    void colorPicked(const QColor& color);
    void message(const QString& text);

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void tabletEvent(QTabletEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void keyReleaseEvent(QKeyEvent*) override;
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    enum class Drag { None, Pan, Paint, Pick };

    void pointerPress(QPointF pos, double pressure, Qt::MouseButton button, Qt::KeyboardModifiers mods, bool eraserTip);
    void pointerMove(QPointF pos, double pressure);
    void pointerRelease();
    void pick(QPointF pos);
    void onPixelsChanged(const QRect& r);
    void updateCursorShape();
    void updateBrushOutline(QPointF pos);
    QRectF brushOutline(QPointF pos) const;

    Session* session_;
    ToolState* tools_;
    QImage cache_; // image fusionnée du document, RGBA prémultiplié
    double zoom_ = 1;
    QPointF offset_; // position du coin haut gauche du document dans la vue
    bool fitPending_ = true;

    Drag drag_ = Drag::None;
    QPointF lastPos_;
    bool spaceDown_ = false, hover_ = false;
    bool strokeErases_ = false;
    std::optional<img::BrushStroke> stroke_;
};

// Aperçu dans une boîte de filtre (PhotoCraft #3769), en plus de celui sur l'image : l'image composée, à 100 % et
// centrée à l'ouverture, que l'on déplace et que l'on zoome sans toucher à la vue du document.
//
// Il lit les tuiles déjà composées pour la vue du document : rien n'est filtré ni composé deux fois.
#pragma once

#include "canvaswidget.h"

#include <QPointer>
#include <QTimer>
#include <QWidget>

#include <functional>
#include <memory>

class QDoubleSpinBox;
class QToolButton;
class Session;

class FilterPane : public QWidget {
    Q_OBJECT
public:
    // before : l'image avant le filtre, demandée quand la case Aperçu est tenue
    FilterPane(Session* session, CanvasWidget* canvas, std::function<img::Document()> before);
    ~FilterPane() override;

    double zoom() const { return zoom_; } // 1 : un pixel du document par pixel de l'écran
    QPointF center() const { return center_; }
    img::Rect seen() const; // la partie du document qu'il montre
    void setZoom(double zoom); // autour du centre
    void zoomAt(QPointF at, double zoom);
    void step(bool in);
    void fit();
    void centerOn(QPointF doc);
    void setComparing(bool on);

private:
    class Well;
    friend class Well;
    QRectF picture() const; // le document dans le puits
    QPointF toDoc(QPointF p) const;
    double scale() const;
    void panBy(QPointF d);
    void settle(); // centre gardé dans l'image, commandes à jour
    void documentChanged();

    QPointer<Session> session_;
    QPointer<CanvasWidget> canvas_;
    std::function<img::Document()> before_;
    std::unique_ptr<CanvasWidget::OtherPicture> compared_;
    Well* well_;
    QDoubleSpinBox* field_;
    QToolButton *out_, *in_;
    QTimer idle_;
    double zoom_ = 1;
    QPointF center_; // point du document au milieu du puits
    bool fitted_ = false;
};

// Vue d'un document : affichage zoomé, navigation, et saisie des outils (souris et tablette).
//
// L'image fusionnée vient d'une pyramide de tuiles à plusieurs échelles (core/pyramid.h) : seules les tuiles
// visibles sont calculées, au niveau le plus proche du zoom, et seule la zone modifiée est recalculée.
// L'affichage se fait par la carte graphique (GlView) quand elle est utilisable, sinon par QPainter.
// Le contour de la sélection est dessiné par-dessus, en pointillés animés.
#pragma once

#include "core/pyramid.h"
#include "session.h"
#include "toolstate.h"

#include <QImage>
#include <QTimer>
#include <QWidget>

#include <optional>
#include <vector>

class GlView;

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
    // Outil Recadrage : cadre en cours (tout le document tant qu'il n'a pas été modifié)
    QRect cropRect() const { return cropEdited_ ? crop_ : session_->docRect(); }
    void commitCrop();
    void cancelCrop();
    // Transformation manuelle (Ctrl+T) et ses variantes d'Edition › Transformation. Les valeurs sont dans
    // ToolState::transform ; Entrée ou double-clic dans la boîte valident, Échap annule.
    enum class TransformMode { Free, Scale, Rotate, Skew };
    bool beginTransform(TransformMode mode = TransformMode::Free); // false : rien à transformer
    bool isTransforming() const { return session_->isTransforming(); }
    void commitTransform();
    void cancelTransform();
    // Edition › Transformation › Répéter : la dernière transformation validée, sur les pixels actuels.
    bool repeatTransform(const TransformState& last);

    // Redessiner : la vue OpenGL, quand elle existe, est redessinée en entier
    void update();
    void update(const QRect& r);

    // Ce qu'il faut dessiner pour une zone de la vue : rectangle du document et tuiles visibles.
    struct TileQuad {
        const img::Tile* tile;
        uint64_t key;     // identifie la tuile (niveau et position) pour le cache de textures
        uint64_t version; // change quand la tuile est recalculée
        QRectF source;    // partie utile de la tuile, en pixels de la tuile
        QRectF target;    // où la dessiner, en pixels de la vue
    };
    struct Frame {
        QRectF document; // rectangle du document dans la vue
        std::vector<TileQuad> tiles;
        bool smooth = false; // interpolation (sinon pixels nets : 100 % et forts grossissements)
    };
    Frame frame(const QRect& exposed);
    void paintOverlay(QPainter& p, const QRect& exposed);
    bool usesGpu() const { return gl_ != nullptr; }

    QPointF toDoc(QPointF widgetPos) const { return (widgetPos - offset_) / zoom_; }
    QPointF fromDoc(QPointF docPos) const { return docPos * zoom_ + offset_; }

signals:
    void zoomChanged(double zoom);
    void colorPicked(const QColor& color);
    void message(const QString& text);
    void transformChanged(); // début, fin ou nouvelles valeurs de la transformation manuelle

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void tabletEvent(QTabletEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void keyReleaseEvent(QKeyEvent*) override;
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    enum class Drag { None, Pan, Paint, Pick, Marquee, Lasso, MoveLayer, Gradient, Crop, Transform };

    void pointerPress(QPointF pos, double pressure, Qt::MouseButton button, Qt::KeyboardModifiers mods, bool eraserTip);
    void pointerMove(QPointF pos, double pressure, Qt::KeyboardModifiers mods);
    void pointerRelease();

    // Sélection
    img::Mask::Op opFor(Qt::KeyboardModifiers mods) const;
    QRect marqueeRect() const; // rectangle tracé, en pixels du document
    void finishMarquee();
    void finishLasso();
    void polygonClick(QPointF pos, Qt::KeyboardModifiers mods);
    void closePolygon();
    void cancelPolygon();
    void onSelectionChanged();
    void updateSelectionArea(); // redessine la zone du contour
    void paintSelection(QPainter& p, const QRect& exposed);
    QString selectionLabel() const;
    void nudgeLayer(int dx, int dy);
    QPointF gradientEnd() const; // fin du tracé du dégradé, contrainte à 45° avec Maj
    bool event(QEvent*) override;

    // Recadrage
    enum CropPart { CropNone = -1, CropMove = 8, CropNew = 9 }; // 0 à 7 : poignées, du coin haut gauche dans le sens horaire
    int cropPartAt(QPointF pos) const;
    void dragCrop(QPointF docPos);
    void paintCrop(QPainter& p);
    void onSizeChanged();

    // Transformation : 0 à 7 poignées (même ordre que le recadrage), puis intérieur et extérieur de la boîte
    enum TransformPart { TransformMove = 8, TransformRotate = 9 };
    int transformPartAt(QPointF pos) const;
    void dragTransform(QPointF docPos, Qt::KeyboardModifiers mods);
    void paintTransform(QPainter& p);
    QCursor transformCursor(int part) const;
    void pick(QPointF pos);
    void onPixelsChanged(const QRect& r);
    void updateCursorShape();
    void updateBrushOutline(QPointF pos);
    QRectF brushOutline(QPointF pos) const;

    Session* session_;
    ToolState* tools_;
    img::Pyramid pyramid_; // image fusionnée du document, en tuiles et à plusieurs échelles
    GlView* gl_ = nullptr; // affichage par la carte graphique, nullptr : affichage logiciel
    double zoom_ = 1;
    QPointF offset_; // position du coin haut gauche du document dans la vue
    bool fitPending_ = true;

    Drag drag_ = Drag::None;
    QPointF lastPos_;
    bool spaceDown_ = false, hover_ = false;
    bool strokeErases_ = false;
    std::optional<img::BrushStroke> stroke_;

    // Tracé d'une sélection en cours
    QPointF pressDoc_, currentDoc_;      // début et position actuelle du tracé, en coordonnées du document
    Qt::KeyboardModifiers pressMods_, mods_;
    img::Mask::Op dragOp_ = img::Mask::Op::Replace;
    std::vector<QPointF> path_;          // points du lasso ou du lasso polygonal (document)
    bool polygon_ = false;               // un lasso polygonal est en cours (entre deux clics)
    QPoint moved_;                       // déplacement déjà appliqué au calque (outil Déplacement)

    QRect crop_, cropStart_;             // cadre de recadrage (document) et son état au début du glissement
    bool cropEdited_ = false;
    int cropPart_ = CropNone;

    TransformState transformStart_;      // valeurs au début du glissement
    int transformPart_ = TransformMove;
    TransformMode transformMode_ = TransformMode::Free;

    // Contour de la sélection
    std::vector<img::Edge> ants_;
    QRect antsBounds_;                   // en pixels du document
    QTimer antsTimer_;
    int antsPhase_ = 0;
};

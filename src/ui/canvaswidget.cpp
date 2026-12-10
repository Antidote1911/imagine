#include "canvaswidget.h"

#include "glview.h"
#include "icons.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QPointingDevice>
#include <QTabletEvent>
#include <QWheelEvent>

#include <cmath>

namespace {
constexpr double kMinZoom = 0.01, kMaxZoom = 64;

QBrush checkerBrush()
{
    QPixmap pm(16, 16);
    pm.fill(QColor(0xcc, 0xcc, 0xcc));
    QPainter p(&pm);
    p.fillRect(0, 0, 8, 8, Qt::white);
    p.fillRect(8, 8, 8, 8, Qt::white);
    return QBrush(pm);
}

// Pointillés du contour de sélection : rayures diagonales noires et blanches, décalées pour l'animation.
// Sur un trait d'un pixel, horizontal ou vertical, elles donnent des tirets de quatre pixels.
QBrush antsBrush()
{
    QImage im(8, 8, QImage::Format_RGB32);
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x) im.setPixel(x, y, ((x + y) & 7) < 4 ? 0xff000000u : 0xffffffffu);
    return QBrush(im);
}

img::PointF toPointF(QPointF p)
{
    return {static_cast<float>(p.x()), static_cast<float>(p.y())};
}

constexpr double kCloseDistance = 7; // en pixels de la vue : clic assez près du premier point pour fermer le lasso
} // namespace

CanvasWidget::CanvasWidget(Session* session, ToolState* tools, QWidget* parent)
    : QWidget(parent), session_(session), tools_(tools)
{
    pyramid_.reset(session->doc().width(), session->doc().height());
    if (GlView::available()) gl_ = new GlView(this);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setTabletTracking(true);
    connect(session_, &Session::pixelsChanged, this, &CanvasWidget::onPixelsChanged);
    connect(session_, &Session::selectionChanged, this, &CanvasWidget::onSelectionChanged);
    connect(session_, &Session::sizeChanged, this, &CanvasWidget::onSizeChanged);
    antsTimer_.setInterval(120);
    connect(&antsTimer_, &QTimer::timeout, this, [this] {
        antsPhase_ = (antsPhase_ + 1) & 7;
        if (isVisible()) updateSelectionArea();
    });
    onSelectionChanged();
    updateCursorShape();
}

// ---------------------------------------------------------------- affichage

void CanvasWidget::update()
{
    QWidget::update();
    if (gl_) gl_->update();
}

void CanvasWidget::update(const QRect& r)
{
    QWidget::update(r);
    if (gl_) gl_->update();
}

void CanvasWidget::onPixelsChanged(const QRect& changed)
{
    const QRect r = changed.intersected(session_->docRect());
    if (r.isEmpty()) return;
    pyramid_.invalidate(toRect(r));
    const QRectF view(fromDoc(r.topLeft()), QSizeF(r.width() * zoom_, r.height() * zoom_));
    update(view.toAlignedRect().adjusted(-2, -2, 2, 2));
}

CanvasWidget::Frame CanvasWidget::frame(const QRect& exposed)
{
    Frame f;
    const img::Document& doc = session_->doc();
    f.document = QRectF(offset_, QSizeF(doc.width() * zoom_, doc.height() * zoom_));
    const QRectF visible = f.document.intersected(exposed);
    if (visible.isEmpty()) return f;

    // Niveau de la pyramide le plus proche du zoom : il reste à l'agrandir de 0,5 à 1 fois (ou plus au niveau 0)
    const int level = pyramid_.levelFor(zoom_);
    const double scale = zoom_ * (1 << level);
    f.smooth = !(scale == 1.0 || scale >= 2.0);
    const img::Rect extent = pyramid_.extent(level);
    const QRectF inLevel((visible.topLeft() - offset_) / scale, visible.size() / scale);
    const img::Rect wanted = toRect(inLevel.toAlignedRect()).intersected(extent);
    if (wanted.empty()) return f;
    pyramid_.prepare(doc, level, wanted);

    for (int ty = wanted.y / img::kTile; ty <= (wanted.bottom() - 1) / img::kTile; ++ty) {
        for (int tx = wanted.x / img::kTile; tx <= (wanted.right() - 1) / img::kTile; ++tx) {
            const img::Pyramid::Slot* slot = pyramid_.slot(level, tx, ty);
            if (!slot || !slot->tile) continue; // tuile transparente : le damier suffit
            const img::Rect part = img::Rect{tx * img::kTile, ty * img::kTile, img::kTile, img::kTile}.intersected(extent);
            f.tiles.push_back({slot->tile.get(), (static_cast<uint64_t>(level) << 48) | (static_cast<uint64_t>(ty) << 24) | static_cast<uint64_t>(tx),
                               slot->version, QRectF(0, 0, part.w, part.h),
                               QRectF(offset_.x() + part.x * scale, offset_.y() + part.y * scale, part.w * scale, part.h * scale)});
        }
    }
    return f;
}

void CanvasWidget::paintEvent(QPaintEvent* e)
{
    if (gl_) return; // la vue OpenGL recouvre tout et dessine elle-même
    QPainter p(this);
    const QRect exposed = e->rect();
    p.fillRect(exposed, QColor(0x28, 0x28, 0x28));

    const Frame f = frame(exposed);
    const QRectF visible = f.document.intersected(exposed);
    if (!visible.isEmpty()) {
        // Damier de transparence, aligné sur le document
        static const QBrush checker = checkerBrush();
        p.setBrushOrigin(offset_);
        p.fillRect(visible, checker);
        p.setRenderHint(QPainter::SmoothPixmapTransform, f.smooth);
        for (const TileQuad& q : f.tiles) {
            const QImage image(q.tile->px.data(), img::kTile, img::kTile, img::kTile * 4, QImage::Format_RGBA8888_Premultiplied);
            // Bords arrondis au pixel de l'écran : deux tuiles voisines se touchent sans trou ni recouvrement
            const QRectF t(QPointF(std::round(q.target.left()), std::round(q.target.top())),
                           QPointF(std::round(q.target.right()), std::round(q.target.bottom())));
            p.drawImage(t, image, q.source);
        }
    }
    paintOverlay(p, exposed);
}

void CanvasWidget::paintOverlay(QPainter& p, const QRect& exposed)
{
    if (isTransforming()) {
        paintTransform(p); // comme dans Photoshop, le contour de la sélection est caché pendant la transformation
        return;
    }
    paintSelection(p, exposed);
    if (tools_->tool == Tool::Crop) paintCrop(p);

    if (hover_ && tools_->painting() && drag_ != Drag::Pan && !spaceDown_) {
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF c = brushOutline(lastPos_);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(0, 0, 0, 160), 1));
        p.drawEllipse(c.adjusted(-1, -1, 1, 1));
        p.setPen(QPen(QColor(255, 255, 255, 220), 1));
        p.drawEllipse(c);
    }
}

// Contour de la sélection, puis forme en cours de tracé, dans les mêmes pointillés.
void CanvasWidget::paintSelection(QPainter& p, const QRect& exposed)
{
    static const QBrush brush = antsBrush();
    const bool tracing = drag_ == Drag::Marquee || drag_ == Drag::Lasso || drag_ == Drag::Gradient || polygon_;
    if (ants_.empty() && !tracing) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setBrushOrigin(antsPhase_, 0);
    const QRect clip = exposed.adjusted(-1, -1, 1, 1);
    for (const img::Edge& e : ants_) {
        const int x0 = static_cast<int>(std::floor(e.x0 * zoom_ + offset_.x())), y0 = static_cast<int>(std::floor(e.y0 * zoom_ + offset_.y()));
        const int x1 = static_cast<int>(std::floor(e.x1 * zoom_ + offset_.x())), y1 = static_cast<int>(std::floor(e.y1 * zoom_ + offset_.y()));
        const QRect r(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
        if (r.intersects(clip)) p.fillRect(r, brush);
    }
    if (tracing) {
        p.setPen(QPen(brush, 1));
        p.setBrush(Qt::NoBrush);
        if (drag_ == Drag::Gradient) {
            p.drawLine(fromDoc(pressDoc_), fromDoc(gradientEnd()));
        } else if (drag_ == Drag::Marquee) {
            const QRect d = marqueeRect();
            const QRectF v(fromDoc(d.topLeft()), QSizeF(d.width() * zoom_, d.height() * zoom_));
            if (tools_->tool == Tool::EllipseMarquee) p.drawEllipse(v);
            else p.drawRect(v);
        } else {
            QPolygonF line;
            for (const QPointF& pt : path_) line << fromDoc(pt);
            if (polygon_) line << fromDoc(currentDoc_);
            p.drawPolyline(line);
        }
    }
    p.restore();
}

void CanvasWidget::onSelectionChanged()
{
    updateSelectionArea(); // efface l'ancien contour
    const img::Mask& m = session_->doc().selection();
    ants_ = img::outline(m);
    antsBounds_ = toQRect(m.bounds());
    if (ants_.empty()) antsTimer_.stop();
    else antsTimer_.start();
    updateSelectionArea();
}

void CanvasWidget::updateSelectionArea()
{
    if (antsBounds_.isEmpty()) return;
    const QRectF v(fromDoc(antsBounds_.topLeft()), QSizeF(antsBounds_.width() * zoom_, antsBounds_.height() * zoom_));
    update(v.toAlignedRect().adjusted(-2, -2, 2, 2));
}

void CanvasWidget::resizeEvent(QResizeEvent*)
{
    if (gl_) gl_->setGeometry(rect());
    if (fitPending_ && width() > 50 && height() > 50) {
        fitToWindow();
        fitPending_ = false;
    }
}

QRectF CanvasWidget::brushOutline(QPointF pos) const
{
    const double d = std::max(2.0, tools_->activeBrush().size * zoom_);
    return {pos.x() - d / 2, pos.y() - d / 2, d, d};
}

void CanvasWidget::updateBrushOutline(QPointF pos)
{
    if (!tools_->painting()) return;
    update(brushOutline(lastPos_).toAlignedRect().adjusted(-3, -3, 3, 3));
    update(brushOutline(pos).toAlignedRect().adjusted(-3, -3, 3, 3));
}

void CanvasWidget::updateCursorShape()
{
    if (drag_ == Drag::Pan) setCursor(Qt::ClosedHandCursor);
    else if (spaceDown_ || tools_->tool == Tool::Hand) setCursor(Qt::OpenHandCursor);
    else if (isTransforming()) {
        if (drag_ == Drag::None) setCursor(transformCursor(hover_ ? transformPartAt(lastPos_) : TransformMove));
    } else if (tools_->tool == Tool::Move) setCursor(QCursor(icons::pixmap(QStringLiteral("move"), 22, Qt::white), 11, 11));
    else if (tools_->tool == Tool::Crop && drag_ == Drag::None) {
        // Flèche selon la poignée survolée, main dans le cadre, croix en dehors
        static const Qt::CursorShape shapes[8] = {Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor, Qt::SizeHorCursor,
                                                  Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor, Qt::SizeHorCursor};
        const int part = hover_ ? cropPartAt(lastPos_) : CropNew;
        setCursor(part >= 0 && part < 8 ? shapes[part] : part == CropMove ? Qt::SizeAllCursor : Qt::CrossCursor);
    } else if (tools_->tool == Tool::Crop) {
        // pendant le glissement, le curseur ne change pas
    }
    else if (tools_->tool == Tool::PaintBucket) setCursor(QCursor(icons::pixmap(QStringLiteral("paint-bucket"), 22, Qt::white), 3, 19));
    else if (tools_->tool == Tool::Eyedropper) setCursor(QCursor(icons::pixmap(QStringLiteral("pipette"), 22, Qt::white), 2, 20));
    else if (tools_->tool == Tool::Zoom)
        setCursor(QCursor(icons::pixmap(tools_->zoomOut ? QStringLiteral("zoom-out") : QStringLiteral("zoom-in"), 22, Qt::white), 9, 9));
    else setCursor(Qt::CrossCursor);
}

void CanvasWidget::toolChanged()
{
    if (tools_->tool != Tool::Crop) cropEdited_ = false; // quitter l'outil abandonne le cadre en cours
    if (polygon_ && tools_->tool != Tool::PolygonLasso) cancelPolygon();
    updateCursorShape();
    update();
}

// ---------------------------------------------------------------- zoom

void CanvasWidget::zoomTo(double zoom, QPointF anchor)
{
    zoom = std::clamp(zoom, kMinZoom, kMaxZoom);
    if (qFuzzyCompare(zoom, zoom_)) return;
    const QPointF docPoint = toDoc(anchor);
    zoom_ = zoom;
    offset_ = anchor - docPoint * zoom_;
    update();
    emit zoomChanged(zoom_);
}

void CanvasWidget::zoomBy(double factor)
{
    zoomTo(zoom_ * factor, hover_ ? lastPos_ : QPointF(rect().center()));
}

void CanvasWidget::zoomActual()
{
    zoomTo(1, rect().center());
}

void CanvasWidget::fitToWindow()
{
    const double margin = 24;
    const img::Document& doc = session_->doc();
    const double z = std::min((width() - margin) / doc.width(), (height() - margin) / doc.height());
    zoom_ = std::clamp(std::min(z, 1.0), kMinZoom, kMaxZoom); // jamais agrandi au-delà de 100 %
    // Position entière : à 100 %, les pixels du document tombent sur ceux de l'écran
    offset_ = QPointF(std::round((width() - doc.width() * zoom_) / 2), std::round((height() - doc.height() * zoom_) / 2));
    update();
    emit zoomChanged(zoom_);
}

void CanvasWidget::wheelEvent(QWheelEvent* e)
{
    // Comme dans Photoshop : la molette fait défiler verticalement, avec Ctrl horizontalement, et zoome
    // avec Alt (ou sans Alt, avec la préférence « Zoom avec la molette de défilement »). Avec Alt, Qt range le
    // mouvement dans l'axe horizontal : on prend l'axe qui a bougé.
    const QPoint d = e->angleDelta();
    const int steps = d.y() != 0 ? d.y() : d.x();
    if (steps == 0) return;
    if (bool(e->modifiers() & Qt::AltModifier) != tools_->wheelZooms) {
        zoomTo(zoom_ * std::pow(1.2, steps / 120.0), e->position());
    } else {
        if (e->modifiers() & Qt::ControlModifier) offset_.rx() += steps;
        else offset_ += QPointF(d.x(), d.y());
        update();
    }
    e->accept();
}

// ---------------------------------------------------------------- saisie

void CanvasWidget::pointerPress(QPointF pos, double pressure, Qt::MouseButton button, Qt::KeyboardModifiers mods, bool eraserTip)
{
    if (drag_ != Drag::None) return;
    lastPos_ = pos;
    if (button == Qt::MiddleButton || (button == Qt::LeftButton && (spaceDown_ || tools_->tool == Tool::Hand))) {
        drag_ = Drag::Pan;
        updateCursorShape();
        return;
    }
    if (button != Qt::LeftButton) return;

    if (tools_->tool == Tool::Zoom) {
        // Clic : zoom avant ; avec Alt, ou en mode zoom arrière : zoom arrière
        const bool out = tools_->zoomOut != bool(mods & Qt::AltModifier);
        zoomTo(zoom_ * (out ? 0.5 : 2.0), pos);
        return;
    }
    if (tools_->tool == Tool::Eyedropper || (tools_->tool == Tool::Brush && (mods & Qt::AltModifier))) {
        drag_ = Drag::Pick;
        pick(pos);
        return;
    }
    const QPointF docPos = toDoc(pos);
    pressDoc_ = currentDoc_ = docPos;
    pressMods_ = mods_ = mods;

    if (isTransforming()) {
        transformPart_ = transformPartAt(pos);
        transformStart_ = tools_->transform;
        drag_ = Drag::Transform;
        return;
    }

    if (tools_->marquee()) {
        dragOp_ = opFor(mods);
        if (tools_->tool == Tool::SingleRowMarquee || tools_->tool == Tool::SingleColumnMarquee) {
            // Un clic suffit : une rangée ou une colonne d'un pixel sur tout le document
            const img::Document& doc = session_->doc();
            const int x = static_cast<int>(std::floor(docPos.x())), y = static_cast<int>(std::floor(docPos.y()));
            const img::Rect r = tools_->tool == Tool::SingleRowMarquee ? img::Rect{0, y, doc.width(), 1} : img::Rect{x, 0, 1, doc.height()};
            session_->combineSelection(img::Mask::rect(doc.width(), doc.height(), r), dragOp_, selectionLabel());
            return;
        }
        drag_ = Drag::Marquee;
        return;
    }
    if (tools_->tool == Tool::Crop) {
        cropPart_ = cropPartAt(pos);
        cropStart_ = cropRect();
        drag_ = Drag::Crop;
        return;
    }
    if (tools_->tool == Tool::Lasso) {
        dragOp_ = opFor(mods);
        path_.assign(1, docPos);
        drag_ = Drag::Lasso;
        return;
    }
    if (tools_->tool == Tool::PolygonLasso) {
        polygonClick(pos, mods);
        return;
    }

    img::Layer* layer = session_->doc().activeLayer();
    if (!layer) return;
    // Un groupe n'a pas de pixels à peindre
    if ((tools_->painting() || tools_->tool == Tool::PaintBucket || tools_->tool == Tool::Gradient) && layer->group && !session_->editingMask()) {
        emit message(tr("Impossible d'utiliser cet outil : le calque cible est un groupe."));
        return;
    }
    // Verrous
    if ((tools_->painting() || tools_->tool == Tool::PaintBucket || tools_->tool == Tool::Gradient) && session_->targetLocked()) {
        emit message(tr("Impossible d'utiliser cet outil : les pixels du calque sont verrouillés."));
        return;
    }
    if (tools_->tool == Tool::Move && layer->positionLocked()) {
        emit message(tr("Impossible de déplacer le calque : sa position est verrouillée."));
        return;
    }
    if (tools_->tool == Tool::PaintBucket || tools_->tool == Tool::Gradient) {
        if (!session_->doc().shown(session_->doc().active())) {
            emit message(tr("Le calque actif est masqué : impossible de le remplir."));
            return;
        }
        if (tools_->tool == Tool::Gradient) {
            drag_ = Drag::Gradient;
            return;
        }
        const BucketSettings& b = tools_->bucket;
        img::FillOptions fill;
        fill.opacity = static_cast<float>(b.opacity) / 100.0f;
        fill.mode = b.mode;
        const QPoint at(static_cast<int>(std::floor(docPos.x())), static_cast<int>(std::floor(docPos.y())));
        session_->bucketFill(at, toRgba8(tools_->foreground), b.tolerance, b.contiguous, b.antialias, b.allLayers, fill);
        return;
    }
    if (tools_->tool == Tool::Move) {
        if (!session_->doc().shown(session_->doc().active())) {
            emit message(tr("Le calque actif est masqué : impossible de le déplacer."));
            return;
        }
        moved_ = {};
        drag_ = Drag::MoveLayer;
        return;
    }
    if (!tools_->painting()) return;
    if (!session_->doc().shown(session_->doc().active())) {
        emit message(tr("Le calque actif est masqué : impossible de peindre dessus."));
        return;
    }
    strokeErases_ = eraserTip || tools_->tool == Tool::Eraser;
    // Sur un masque, le pinceau peint le gris de la couleur de premier plan, la gomme celui de l'arrière-plan
    const bool mask = session_->editingMask();
    const img::Rgba8 color = session_->targetColor(toRgba8(strokeErases_ && mask ? tools_->background : tools_->foreground));
    // Pixels transparents verrouillés : l'alpha ne change pas, et la gomme peint l'arrière-plan
    const bool keepAlpha = !mask && layer->transparencyLocked();
    const img::Rgba8 paint = keepAlpha && strokeErases_ ? toRgba8(tools_->background) : color;
    stroke_.emplace(*session_->paintTarget(), eraserTip ? tools_->eraser : tools_->activeBrush(), paint, strokeErases_ && !mask && !keepAlpha,
                    session_->doc().bounds(), session_->doc().selection());
    stroke_->setPreserveTransparency(keepAlpha);
    drag_ = Drag::Paint;
    session_->notifyPixels(toQRect(stroke_->begin(static_cast<float>(docPos.x()), static_cast<float>(docPos.y()), static_cast<float>(pressure))));
}

void CanvasWidget::pointerMove(QPointF pos, double pressure, Qt::KeyboardModifiers mods)
{
    mods_ = mods;
    switch (drag_) {
    case Drag::Pan:
        offset_ += pos - lastPos_;
        update();
        break;
    case Drag::Paint: {
        const QPointF d = toDoc(pos);
        session_->notifyPixels(toQRect(stroke_->lineTo(static_cast<float>(d.x()), static_cast<float>(d.y()), static_cast<float>(pressure))));
        updateBrushOutline(pos);
        break;
    }
    case Drag::Pick:
        pick(pos);
        break;
    case Drag::Marquee:
    case Drag::Gradient:
        currentDoc_ = toDoc(pos);
        update();
        break;
    case Drag::Crop:
        dragCrop(toDoc(pos));
        break;
    case Drag::Transform:
        dragTransform(toDoc(pos), mods);
        break;
    case Drag::Lasso:
        currentDoc_ = toDoc(pos);
        if (path_.empty() || path_.back() != currentDoc_) path_.push_back(currentDoc_);
        update();
        break;
    case Drag::MoveLayer: {
        // Déplacement total depuis l'appui, en pixels entiers ; Maj le contraint à un axe ou à 45°
        QPointF d = toDoc(pos) - pressDoc_;
        if (mods & Qt::ShiftModifier) {
            if (std::abs(d.x()) > 2 * std::abs(d.y())) d.setY(0);
            else if (std::abs(d.y()) > 2 * std::abs(d.x())) d.setX(0);
            else {
                const double m = std::max(std::abs(d.x()), std::abs(d.y()));
                d = QPointF(std::copysign(m, d.x()), std::copysign(m, d.y()));
            }
        }
        const QPoint total(static_cast<int>(std::lround(d.x())), static_cast<int>(std::lround(d.y())));
        session_->moveActiveLayerBy(total.x() - moved_.x(), total.y() - moved_.y());
        moved_ = total;
        break;
    }
    case Drag::None:
        if (tools_->tool == Tool::Crop || isTransforming()) updateCursorShape();
        if (polygon_) {
            currentDoc_ = toDoc(pos);
            update();
        }
        updateBrushOutline(pos);
        break;
    }
    lastPos_ = pos;
}

void CanvasWidget::pointerRelease()
{
    const Drag was = drag_;
    drag_ = Drag::None;
    switch (was) {
    case Drag::Paint:
        stroke_.reset();
        session_->commit(strokeErases_ ? tr("Gomme") : tr("Pinceau"));
        break;
    case Drag::Marquee:
        finishMarquee();
        break;
    case Drag::Lasso:
        finishLasso();
        break;
    case Drag::MoveLayer:
        if (!moved_.isNull()) session_->commit(tr("Déplacement"));
        break;
    case Drag::Gradient: {
        update();
        const GradientSettings& g = tools_->gradient;
        img::GradientOptions o;
        o.type = g.type;
        o.from = toRgba8(tools_->foreground);
        o.to = toRgba8(tools_->background);
        o.reverse = g.reverse;
        o.dither = g.dither;
        o.fill.opacity = static_cast<float>(g.opacity) / 100.0f;
        o.fill.mode = g.mode;
        session_->gradient(pressDoc_, gradientEnd(), o);
        break;
    }
    default:
        break;
    }
    updateCursorShape();
}

// ---------------------------------------------------------------- sélection

// Mode de la forme tracée : celui de la barre d'options, ou celui des touches tenues à l'appui
// (Maj : ajouter, Alt : soustraire, Maj + Alt : intersection), comme dans Photoshop.
img::Mask::Op CanvasWidget::opFor(Qt::KeyboardModifiers mods) const
{
    const bool shift = mods & Qt::ShiftModifier, alt = mods & Qt::AltModifier;
    if (shift && alt) return img::Mask::Op::Intersect;
    if (shift) return img::Mask::Op::Add;
    if (alt) return img::Mask::Op::Subtract;
    return tools_->selectionOp;
}

QString CanvasWidget::selectionLabel() const
{
    QString name = toolName(tools_->tool);
    return name.startsWith(QLatin1String("Outil ")) ? name.mid(6) : name;
}

QRect CanvasWidget::marqueeRect() const
{
    // Les coins s'accrochent aux bords des pixels. Touches enfoncées après le début du tracé :
    // Maj donne un carré (ou un cercle), Alt trace à partir du centre.
    const QPoint a(static_cast<int>(std::lround(pressDoc_.x())), static_cast<int>(std::lround(pressDoc_.y())));
    QPoint d = QPoint(static_cast<int>(std::lround(currentDoc_.x())), static_cast<int>(std::lround(currentDoc_.y()))) - a;
    const Qt::KeyboardModifiers later = mods_ & ~pressMods_;
    if (later & Qt::ShiftModifier) {
        const int side = std::max(std::abs(d.x()), std::abs(d.y()));
        d = QPoint(d.x() < 0 ? -side : side, d.y() < 0 ? -side : side);
    }
    const QPoint from = (later & Qt::AltModifier) ? a - d : a;
    return QRect(QPoint(std::min(from.x(), a.x() + d.x()), std::min(from.y(), a.y() + d.y())),
                 QPoint(std::max(from.x(), a.x() + d.x()) - 1, std::max(from.y(), a.y() + d.y()) - 1));
}

void CanvasWidget::finishMarquee()
{
    update();
    const QRect r = marqueeRect();
    const img::Document& doc = session_->doc();
    if (r.width() <= 0 || r.height() <= 0) {
        // Simple clic : il désélectionne, comme dans Photoshop
        if (dragOp_ == img::Mask::Op::Replace) session_->deselect();
        return;
    }
    const img::Mask shape = tools_->tool == Tool::EllipseMarquee
                                ? img::Mask::ellipse(doc.width(), doc.height(), static_cast<float>(r.x()), static_cast<float>(r.y()),
                                                     static_cast<float>(r.x() + r.width()), static_cast<float>(r.y() + r.height()), tools_->antialias)
                                : img::Mask::rect(doc.width(), doc.height(), toRect(r));
    session_->combineSelection(shape, dragOp_, selectionLabel());
}

void CanvasWidget::finishLasso()
{
    update();
    const img::Document& doc = session_->doc();
    std::vector<img::PointF> pts;
    pts.reserve(path_.size());
    for (const QPointF& p : path_) pts.push_back(toPointF(p));
    path_.clear();
    const img::Mask shape = img::Mask::polygon(doc.width(), doc.height(), pts, tools_->antialias);
    if (shape.empty()) {
        if (dragOp_ == img::Mask::Op::Replace) session_->deselect();
        return;
    }
    session_->combineSelection(shape, dragOp_, selectionLabel());
}

// Lasso polygonal : chaque clic pose un sommet ; un clic sur le premier point, un double-clic ou Entrée
// ferment le polygone ; Échap l'abandonne ; Retour arrière retire le dernier sommet.
void CanvasWidget::polygonClick(QPointF pos, Qt::KeyboardModifiers mods)
{
    const QPointF docPos = toDoc(pos);
    if (!polygon_) {
        polygon_ = true;
        dragOp_ = opFor(mods);
        path_.assign(1, docPos);
    } else if (path_.size() >= 3 && QLineF(fromDoc(path_.front()), pos).length() <= kCloseDistance) {
        closePolygon();
        return;
    } else if (path_.back() != docPos) {
        path_.push_back(docPos);
    }
    currentDoc_ = docPos;
    update();
}

void CanvasWidget::closePolygon()
{
    if (!polygon_) return;
    polygon_ = false;
    finishLasso();
}

void CanvasWidget::cancelPolygon()
{
    polygon_ = false;
    path_.clear();
    update();
}

QPointF CanvasWidget::gradientEnd() const
{
    if (!(mods_ & Qt::ShiftModifier)) return currentDoc_;
    // Angle arrondi au multiple de 45° le plus proche
    const QPointF d = currentDoc_ - pressDoc_;
    const double step = std::atan(1.0), angle = std::round(std::atan2(d.y(), d.x()) / step) * step;
    const double len = std::hypot(d.x(), d.y());
    return pressDoc_ + QPointF(std::cos(angle) * len, std::sin(angle) * len);
}

// ---------------------------------------------------------------- recadrage

namespace {
constexpr double kHandle = 7; // demi-taille de la zone sensible d'une poignée, en pixels de la vue
}

// Poignée sous le curseur (0 à 7), intérieur du cadre (déplacement) ou extérieur (nouveau cadre).
int CanvasWidget::cropPartAt(QPointF pos) const
{
    const QRect c = cropRect();
    const QRectF v(fromDoc(c.topLeft()), QSizeF(c.width() * zoom_, c.height() * zoom_));
    const QPointF handles[8] = {v.topLeft(), {v.center().x(), v.top()}, v.topRight(), {v.right(), v.center().y()},
                                v.bottomRight(), {v.center().x(), v.bottom()}, v.bottomLeft(), {v.left(), v.center().y()}};
    for (int i = 0; i < 8; ++i)
        if (std::abs(pos.x() - handles[i].x()) <= kHandle && std::abs(pos.y() - handles[i].y()) <= kHandle) return i;
    return v.contains(pos) ? CropMove : CropNew;
}

void CanvasWidget::dragCrop(QPointF docPos)
{
    const QPoint now(static_cast<int>(std::lround(docPos.x())), static_cast<int>(std::lround(docPos.y())));
    const QPoint from(static_cast<int>(std::lround(pressDoc_.x())), static_cast<int>(std::lround(pressDoc_.y())));
    int left = cropStart_.left(), top = cropStart_.top(), right = cropStart_.left() + cropStart_.width(), bottom = cropStart_.top() + cropStart_.height();
    switch (cropPart_) {
    case CropMove: {
        const QPoint d = now - from;
        left += d.x(), right += d.x(), top += d.y(), bottom += d.y();
        break;
    }
    case CropNew:
        left = from.x(), top = from.y(), right = now.x(), bottom = now.y();
        break;
    default:
        // Chaque poignée déplace un ou deux bords : 0 1 2 en haut, 2 3 4 à droite, 4 5 6 en bas, 6 7 0 à gauche
        if (cropPart_ <= 2) top = now.y();
        if (cropPart_ >= 2 && cropPart_ <= 4) right = now.x();
        if (cropPart_ >= 4 && cropPart_ <= 6) bottom = now.y();
        if (cropPart_ == 6 || cropPart_ == 7 || cropPart_ == 0) left = now.x();
        break;
    }
    if (left == right || top == bottom) return; // pas de cadre vide
    crop_ = QRect(QPoint(std::min(left, right), std::min(top, bottom)), QPoint(std::max(left, right) - 1, std::max(top, bottom) - 1));
    cropEdited_ = true;
    update();
}

void CanvasWidget::commitCrop()
{
    if (drag_ != Drag::None || tools_->tool != Tool::Crop) return;
    const QRect r = cropRect();
    cropEdited_ = false;
    session_->crop(r, tools_->cropDelete, tr("Recadrer"), toRgba8(tools_->background));
    update();
}

void CanvasWidget::cancelCrop()
{
    cropEdited_ = false;
    update();
}

// Cadre de recadrage : extérieur assombri, tiers, bordure et huit poignées.
void CanvasWidget::paintCrop(QPainter& p)
{
    const QRect c = cropRect();
    const QRectF v(fromDoc(c.topLeft()), QSizeF(c.width() * zoom_, c.height() * zoom_));
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    QPainterPath shade;
    shade.addRect(rect());
    shade.addRect(v);
    p.fillPath(shade, QColor(0, 0, 0, 150)); // pair-impair : tout sauf le cadre
    p.setPen(QPen(QColor(255, 255, 255, 110), 1));
    for (int i = 1; i <= 2; ++i) {
        p.drawLine(QPointF(v.left() + v.width() * i / 3, v.top()), QPointF(v.left() + v.width() * i / 3, v.bottom()));
        p.drawLine(QPointF(v.left(), v.top() + v.height() * i / 3), QPointF(v.right(), v.top() + v.height() * i / 3));
    }
    p.setPen(QPen(Qt::white, 1));
    p.setBrush(Qt::NoBrush);
    p.drawRect(v);
    p.setBrush(Qt::white);
    p.setPen(QPen(QColor(0, 0, 0, 160), 1));
    const QPointF handles[8] = {v.topLeft(), {v.center().x(), v.top()}, v.topRight(), {v.right(), v.center().y()},
                                v.bottomRight(), {v.center().x(), v.bottom()}, v.bottomLeft(), {v.left(), v.center().y()}};
    for (const QPointF& h : handles) p.drawRect(QRectF(h.x() - 3.5, h.y() - 3.5, 7, 7));
    p.restore();
}

void CanvasWidget::onSizeChanged()
{
    pyramid_.reset(session_->doc().width(), session_->doc().height());
    cropEdited_ = false;
    // Le zoom est gardé si le document tient dans la vue ; il y est recentré
    const QSizeF size(session_->doc().width() * zoom_, session_->doc().height() * zoom_);
    if (size.width() <= width() && size.height() <= height()) {
        offset_ = QPointF(std::round((width() - size.width()) / 2), std::round((height() - size.height()) / 2));
        update();
    } else {
        fitToWindow();
    }
    emit zoomChanged(zoom_);
}

// ---------------------------------------------------------------- transformation manuelle

namespace {

constexpr double kPi = 3.14159265358979323846;

// Poignées de la boîte : coins et milieux des côtés, du coin haut gauche dans le sens horaire.
QPointF boxHandle(const QRectF& b, int i)
{
    switch (i) {
    case 0: return b.topLeft();
    case 1: return {b.center().x(), b.top()};
    case 2: return b.topRight();
    case 3: return {b.right(), b.center().y()};
    case 4: return b.bottomRight();
    case 5: return {b.center().x(), b.bottom()};
    case 6: return b.bottomLeft();
    default: return {b.left(), b.center().y()};
    }
}

// Inverse d'une matrice 2 × 2 rangée ligne par ligne, appliquée à v.
QPointF solve(const double m[4], QPointF v)
{
    const double det = m[0] * m[3] - m[1] * m[2];
    if (std::fabs(det) < 1e-12) return {};
    return {(m[3] * v.x() - m[1] * v.y()) / det, (-m[2] * v.x() + m[0] * v.y()) / det};
}

// Une échelle ne s'annule jamais (la transformation resterait inversible).
double safeScale(double v)
{
    return std::fabs(v) < 1e-3 ? (v < 0 ? -1e-3 : 1e-3) : v;
}

} // namespace

bool CanvasWidget::beginTransform(TransformMode mode)
{
    if (isTransforming()) {
        transformMode_ = mode;
        return true;
    }
    if (drag_ != Drag::None || stroke_) return false;
    if (polygon_) cancelPolygon();
    if (!session_->beginTransform()) return false;
    tools_->transform.start(QRectF(session_->floatingRect()));
    transformMode_ = mode;
    cropEdited_ = false;
    updateCursorShape();
    update();
    emit transformChanged();
    return true;
}

void CanvasWidget::commitTransform()
{
    if (!isTransforming()) return;
    if (drag_ == Drag::Transform) drag_ = Drag::None;
    TransformState& t = tools_->transform;
    t.active = false;
    const img::Affine m = t.matrix();
    session_->endTransform(&m, t.method);
    if (!m.isIdentity()) tools_->lastTransform = t;
    updateCursorShape();
    update();
    emit transformChanged();
}

void CanvasWidget::cancelTransform()
{
    if (!isTransforming()) return;
    if (drag_ == Drag::Transform) drag_ = Drag::None;
    tools_->transform.active = false;
    session_->endTransform(nullptr, tools_->transform.method);
    updateCursorShape();
    update();
    emit transformChanged();
}

bool CanvasWidget::repeatTransform(const TransformState& last)
{
    if (isTransforming() || !beginTransform()) return false;
    TransformState& t = tools_->transform;
    // Mêmes échelles, angle et inclinaisons ; le point de référence se déplace d'autant
    t.x = t.box.center().x() + (last.x - last.box.center().x());
    t.y = t.box.center().y() + (last.y - last.box.center().y());
    t.scaleX = last.scaleX;
    t.scaleY = last.scaleY;
    t.angle = last.angle;
    t.skewX = last.skewX;
    t.skewY = last.skewY;
    t.method = last.method;
    commitTransform();
    return true;
}

int CanvasWidget::transformPartAt(QPointF pos) const
{
    const TransformState& t = tools_->transform;
    QPolygonF quad;
    for (int i = 0; i < 8; ++i) {
        const QPointF h = fromDoc(t.map(boxHandle(t.box, i)));
        if (std::abs(pos.x() - h.x()) <= kHandle && std::abs(pos.y() - h.y()) <= kHandle) return i;
        if (i % 2 == 0) quad << h;
    }
    return quad.containsPoint(pos, Qt::OddEvenFill) ? TransformMove : TransformRotate;
}

void CanvasWidget::dragTransform(QPointF mouse, Qt::KeyboardModifiers mods)
{
    TransformState t = transformStart_;
    const bool shift = mods & Qt::ShiftModifier, alt = mods & Qt::AltModifier, ctrl = mods & Qt::ControlModifier;
    int part = transformPart_;
    if (transformMode_ == TransformMode::Rotate && part < 8) part = TransformRotate; // Rotation : toutes les poignées tournent
    if (transformMode_ == TransformMode::Scale && part == TransformRotate) return;  // Homothétie : pas de rotation

    if (part == TransformMove) {
        QPointF d = mouse - pressDoc_;
        if (shift) (std::abs(d.x()) >= std::abs(d.y()) ? d.ry() : d.rx()) = 0; // Maj : horizontal ou vertical
        t.x += d.x();
        t.y += d.y();
    } else if (part == TransformRotate) {
        // Autour du point de référence ; Maj : par pas de 15°
        const QPointF c(t.x, t.y), a = pressDoc_ - c, b = mouse - c;
        double angle = t.angle + (std::atan2(b.y(), b.x()) - std::atan2(a.y(), a.x())) * 180 / kPi;
        if (shift) angle = std::round(angle / 15) * 15;
        t.angle = std::remainder(angle, 360.0);
        if (t.angle == -180) t.angle = 180;
    } else {
        const bool corner = part % 2 == 0;
        // Ctrl sur le milieu d'un côté (ou mode Inclinaison) : inclinaison ; sinon mise à l'échelle.
        // Le point fixe est la poignée opposée, ou le point de référence avec Alt.
        const bool skew = !corner && (ctrl || transformMode_ == TransformMode::Skew);
        const QPointF h = boxHandle(t.box, part), f = alt ? t.reference() : boxHandle(t.box, (part + 4) % 8);
        const QPointF fixed = transformStart_.map(f), dh = h - f;
        if (skew) {
            TransformState r = t; // rotation seule
            r.skewX = r.skewY = 0;
            double rot[4];
            r.linear(rot, false);
            const QPointF u = solve(rot, mouse - fixed);
            constexpr double maxSkew = 80;
            if (part == 1 || part == 5) {
                if (std::fabs(dh.y()) > 1e-9 && std::fabs(u.y()) > 1e-9) {
                    t.scaleY = safeScale(u.y() / dh.y());
                    t.skewX = std::clamp(std::atan(u.x() / u.y()) * 180 / kPi, -maxSkew, maxSkew);
                }
            } else if (std::fabs(dh.x()) > 1e-9 && std::fabs(u.x()) > 1e-9) {
                t.scaleX = safeScale(u.x() / dh.x());
                t.skewY = std::clamp(std::atan(u.y() / u.x()) * 180 / kPi, -maxSkew, maxSkew);
            }
        } else {
            double rk[4];
            t.linear(rk, false);
            const QPointF u = solve(rk, mouse - fixed); // déplacement voulu, avant rotation et inclinaison
            if (corner && std::fabs(dh.x()) > 1e-9 && std::fabs(dh.y()) > 1e-9) {
                if (t.link != shift) { // proportions conservées (Maj inverse le réglage du bouton lien)
                    const QPointF w(t.scaleX * dh.x(), t.scaleY * dh.y());
                    const double k = (u.x() * w.x() + u.y() * w.y()) / (w.x() * w.x() + w.y() * w.y());
                    t.scaleX = safeScale(k * t.scaleX);
                    t.scaleY = safeScale(k * t.scaleY);
                } else {
                    t.scaleX = safeScale(u.x() / dh.x());
                    t.scaleY = safeScale(u.y() / dh.y());
                }
            } else if ((part == 1 || part == 5) && std::fabs(dh.y()) > 1e-9) {
                t.scaleY = safeScale(u.y() / dh.y());
            } else if ((part == 3 || part == 7) && std::fabs(dh.x()) > 1e-9) {
                t.scaleX = safeScale(u.x() / dh.x());
            }
        }
        // Le point fixe reste où il était
        double m[4];
        t.linear(m, true);
        const QPointF v = f - t.reference();
        t.x = fixed.x() - (m[0] * v.x() + m[1] * v.y());
        t.y = fixed.y() - (m[2] * v.x() + m[3] * v.y());
    }
    tools_->transform = t;
    update();
    emit transformChanged();
}

// Curseur d'une poignée : flèche dans la direction de la poignée vue depuis le centre de la boîte.
QCursor CanvasWidget::transformCursor(int part) const
{
    if (part == TransformMove) return QCursor(Qt::SizeAllCursor);
    if (part == TransformRotate || transformMode_ == TransformMode::Rotate)
        return QCursor(icons::pixmap(QStringLiteral("rotate-cw"), 20, Qt::white), 10, 10);
    const TransformState& t = tools_->transform;
    const QPointF d = t.map(boxHandle(t.box, part)) - t.map(t.box.center());
    const double a = std::atan2(d.y(), d.x()) * 180 / kPi; // 0 : à droite, 90 : en bas
    static const Qt::CursorShape shapes[4] = {Qt::SizeHorCursor, Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor};
    const int octant = static_cast<int>(std::lround((a + 360) / 45.0)) % 4;
    return QCursor(shapes[octant]);
}

// Aperçu : les pixels flottants dessinés transformés (par la carte graphique quand la vue l'utilise), puis la
// boîte, ses poignées et le point de référence.
void CanvasWidget::paintTransform(QPainter& p)
{
    const TransformState& t = tools_->transform;
    const img::Affine m = t.matrix();
    const QTransform world(m.a, m.b, m.c, m.d, m.tx, m.ty);
    const QTransform view = QTransform::fromScale(zoom_, zoom_) * QTransform::fromTranslate(offset_.x(), offset_.y());
    const img::Layer& layer = session_->floatingLayer();
    p.save();
    if (layer.visible) {
        p.setTransform(world * view);
        p.setOpacity(layer.opacity / 255.0);
        p.setRenderHint(QPainter::SmoothPixmapTransform, t.method != img::Resample::Nearest);
        p.drawImage(QPointF(session_->floatingRect().topLeft()), session_->floatingImage());
        p.resetTransform();
        p.setOpacity(1);
    }
    QPolygonF quad;
    for (int i = 0; i < 8; i += 2) quad << fromDoc(t.map(boxHandle(t.box, i)));
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(0, 0, 0, 160), 1));
    p.drawPolygon(quad);
    p.setPen(QPen(Qt::white, 1, Qt::DashLine));
    p.drawPolygon(quad);
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setBrush(Qt::white);
    p.setPen(QPen(QColor(0, 0, 0, 160), 1));
    for (int i = 0; i < 8; ++i) {
        const QPointF h = fromDoc(t.map(boxHandle(t.box, i)));
        p.drawRect(QRectF(std::round(h.x()) - 3.5, std::round(h.y()) - 3.5, 7, 7));
    }
    // Point de référence : petit cercle barré d'une croix
    const QPointF c = fromDoc(QPointF(t.x, t.y));
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(Qt::black, 3));
    p.drawEllipse(c, 4, 4);
    p.setPen(QPen(Qt::white, 1));
    p.drawEllipse(c, 4, 4);
    p.drawLine(c - QPointF(6, 0), c + QPointF(6, 0));
    p.drawLine(c - QPointF(0, 6), c + QPointF(0, 6));
    p.restore();
}

// Pendant un lasso polygonal ou un recadrage, Entrée et Échap (et les touches d'effacement pour le lasso)
// vont au tracé et non aux menus.
bool CanvasWidget::event(QEvent* e)
{
    if (e->type() == QEvent::ShortcutOverride && isTransforming()) {
        const int key = static_cast<QKeyEvent*>(e)->key();
        if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Escape || key == Qt::Key_Left || key == Qt::Key_Right ||
            key == Qt::Key_Up || key == Qt::Key_Down) {
            e->accept();
            return true;
        }
    }
    if (e->type() == QEvent::ShortcutOverride && tools_->tool == Tool::Crop) {
        const int key = static_cast<QKeyEvent*>(e)->key();
        if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Escape) {
            e->accept();
            return true;
        }
    }
    if (e->type() == QEvent::ShortcutOverride && polygon_) {
        switch (static_cast<QKeyEvent*>(e)->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Escape:
        case Qt::Key_Backspace:
        case Qt::Key_Delete:
            e->accept();
            return true;
        default: break;
        }
    }
    return QWidget::event(e);
}

void CanvasWidget::nudgeLayer(int dx, int dy)
{
    if (const img::Layer* l = session_->doc().activeLayer(); l && l->positionLocked()) {
        emit message(tr("Impossible de déplacer le calque : sa position est verrouillée."));
        return;
    }
    img::Layer* layer = session_->doc().activeLayer();
    if (!layer || !session_->doc().shown(session_->doc().active()) || drag_ != Drag::None) return;
    session_->moveActiveLayerBy(dx, dy);
    session_->commit(tr("Déplacement"));
}

void CanvasWidget::pick(QPointF pos)
{
    const QPoint d(static_cast<int>(std::floor(toDoc(pos).x())), static_cast<int>(std::floor(toDoc(pos).y())));
    if (!session_->docRect().contains(d)) return;
    uint8_t px[4]; // image fusionnée, alpha prémultiplié
    session_->doc().composite({d.x(), d.y(), 1, 1}, px, 4);
    if (px[3] == 0) return;
    emit colorPicked(QColor(px[0] * 255 / px[3], px[1] * 255 / px[3], px[2] * 255 / px[3]));
}

void CanvasWidget::mousePressEvent(QMouseEvent* e)
{
    pointerPress(e->position(), 1.0, e->button(), e->modifiers(), false);
}

void CanvasWidget::mouseMoveEvent(QMouseEvent* e)
{
    pointerMove(e->position(), 1.0, e->modifiers());
}

void CanvasWidget::mouseDoubleClickEvent(QMouseEvent* e)
{
    if (e->button() == Qt::LeftButton && isTransforming() && transformPartAt(e->position()) == TransformMove) {
        drag_ = Drag::None; // double-clic dans la boîte : valider
        commitTransform();
        return;
    }
    if (e->button() == Qt::LeftButton && tools_->tool == Tool::Crop && cropPartAt(e->position()) == CropMove) {
        drag_ = Drag::None; // le premier clic avait commencé un déplacement du cadre
        commitCrop();       // double-clic dans le cadre : valider
        return;
    }
    // Le premier clic du double-clic a déjà posé le sommet
    if (e->button() == Qt::LeftButton && polygon_) closePolygon();
    else mousePressEvent(e);
}

void CanvasWidget::mouseReleaseEvent(QMouseEvent* e)
{
    if (e->buttons() == Qt::NoButton) pointerRelease();
}

void CanvasWidget::tabletEvent(QTabletEvent* e)
{
    // Événement accepté : Qt n'envoie alors pas le clic de souris équivalent.
    const bool eraser = e->pointerType() == QPointingDevice::PointerType::Eraser;
    switch (e->type()) {
    case QEvent::TabletPress:
        setFocus();
        pointerPress(e->position(), e->pressure(), e->button(), e->modifiers(), eraser);
        break;
    case QEvent::TabletMove:
        pointerMove(e->position(), drag_ == Drag::Paint ? e->pressure() : 1.0, e->modifiers());
        break;
    case QEvent::TabletRelease:
        pointerRelease();
        break;
    default:
        break;
    }
    e->accept();
}

void CanvasWidget::keyPressEvent(QKeyEvent* e)
{
    if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
        spaceDown_ = true;
        updateCursorShape();
        update();
        return;
    }
    if (isTransforming() && drag_ == Drag::None) {
        const double step = (e->modifiers() & Qt::ShiftModifier) ? 10 : 1;
        QPointF d;
        switch (e->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter: commitTransform(); return;
        case Qt::Key_Escape: cancelTransform(); return;
        case Qt::Key_Left: d = {-step, 0}; break;
        case Qt::Key_Right: d = {step, 0}; break;
        case Qt::Key_Up: d = {0, -step}; break;
        case Qt::Key_Down: d = {0, step}; break;
        default: break;
        }
        if (!d.isNull()) { // flèches : la boîte se déplace d'un pixel, dix avec Maj
            tools_->transform.x += d.x();
            tools_->transform.y += d.y();
            update();
            emit transformChanged();
            return;
        }
    }
    if (tools_->tool == Tool::Crop && drag_ == Drag::None) {
        if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
            commitCrop();
            return;
        }
        if (e->key() == Qt::Key_Escape) {
            cancelCrop();
            return;
        }
    }
    if (polygon_) {
        switch (e->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter: closePolygon(); return;
        case Qt::Key_Escape: cancelPolygon(); return;
        case Qt::Key_Backspace:
        case Qt::Key_Delete:
            if (path_.size() > 1) path_.pop_back();
            else cancelPolygon();
            update();
            return;
        default: break;
        }
    }
    if ((drag_ == Drag::Marquee || drag_ == Drag::MoveLayer || drag_ == Drag::Gradient) && (e->key() == Qt::Key_Shift || e->key() == Qt::Key_Alt)) {
        // La contrainte change sans attendre le prochain mouvement de la souris
        pointerMove(lastPos_, 1.0, e->modifiers() | (e->key() == Qt::Key_Shift ? Qt::ShiftModifier : Qt::AltModifier));
        return;
    }
    if (tools_->tool == Tool::Move) {
        // Flèches : un pixel, dix avec Maj
        const int step = (e->modifiers() & Qt::ShiftModifier) ? 10 : 1;
        switch (e->key()) {
        case Qt::Key_Left: nudgeLayer(-step, 0); return;
        case Qt::Key_Right: nudgeLayer(step, 0); return;
        case Qt::Key_Up: nudgeLayer(0, -step); return;
        case Qt::Key_Down: nudgeLayer(0, step); return;
        default: break;
        }
    }
    QWidget::keyPressEvent(e);
}

void CanvasWidget::keyReleaseEvent(QKeyEvent* e)
{
    if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
        spaceDown_ = false;
        updateCursorShape();
        update();
        return;
    }
    if ((drag_ == Drag::Marquee || drag_ == Drag::MoveLayer || drag_ == Drag::Gradient) && (e->key() == Qt::Key_Shift || e->key() == Qt::Key_Alt)) {
        pointerMove(lastPos_, 1.0, e->modifiers() & ~(e->key() == Qt::Key_Shift ? Qt::ShiftModifier : Qt::AltModifier));
        return;
    }
    QWidget::keyReleaseEvent(e);
}

void CanvasWidget::enterEvent(QEnterEvent* e)
{
    hover_ = true;
    lastPos_ = e->position();
    setFocus(); // pour la barre d'espace
    update();
}

void CanvasWidget::leaveEvent(QEvent*)
{
    hover_ = false;
    update();
}

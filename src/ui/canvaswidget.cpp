#include "canvaswidget.h"

#include "icons.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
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
} // namespace

CanvasWidget::CanvasWidget(Session* session, ToolState* tools, QWidget* parent)
    : QWidget(parent), session_(session), tools_(tools), cache_(session->render())
{
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setTabletTracking(true);
    connect(session_, &Session::pixelsChanged, this, &CanvasWidget::onPixelsChanged);
    updateCursorShape();
}

// ---------------------------------------------------------------- affichage

void CanvasWidget::onPixelsChanged(const QRect& changed)
{
    const QRect r = changed.intersected(session_->docRect());
    if (r.isEmpty()) return;
    session_->doc().composite(toRect(r), cache_.scanLine(r.y()) + static_cast<qsizetype>(r.x()) * 4, cache_.bytesPerLine());
    const QRectF view(fromDoc(r.topLeft()), QSizeF(r.width() * zoom_, r.height() * zoom_));
    update(view.toAlignedRect().adjusted(-2, -2, 2, 2));
}

void CanvasWidget::paintEvent(QPaintEvent* e)
{
    QPainter p(this);
    const QRect exposed = e->rect();
    p.fillRect(exposed, QColor(0x28, 0x28, 0x28));

    const QRectF docView(offset_, QSizeF(cache_.width() * zoom_, cache_.height() * zoom_));
    const QRectF visible = docView.intersected(exposed);
    if (!visible.isEmpty()) {
        // Damier de transparence, aligné sur le document
        static const QBrush checker = checkerBrush();
        p.setBrushOrigin(offset_);
        p.fillRect(visible, checker);

        // Partie exposée de l'image seulement, élargie au pixel entier
        const QRectF srcF((visible.topLeft() - offset_) / zoom_, visible.size() / zoom_);
        const QRect src = srcF.toAlignedRect().intersected(cache_.rect());
        const QRectF dst(fromDoc(src.topLeft()), QSizeF(src.width() * zoom_, src.height() * zoom_));
        p.setRenderHint(QPainter::SmoothPixmapTransform, zoom_ < 1);
        p.drawImage(dst, cache_, src);
    }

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

void CanvasWidget::resizeEvent(QResizeEvent*)
{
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
    else if (tools_->tool == Tool::Eyedropper) setCursor(QCursor(icons::pixmap(QStringLiteral("pipette"), 22, Qt::white), 2, 20));
    else if (tools_->tool == Tool::Zoom)
        setCursor(QCursor(icons::pixmap(tools_->zoomOut ? QStringLiteral("zoom-out") : QStringLiteral("zoom-in"), 22, Qt::white), 9, 9));
    else setCursor(Qt::CrossCursor);
}

void CanvasWidget::toolChanged()
{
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
    const double z = std::min((width() - margin) / cache_.width(), (height() - margin) / cache_.height());
    zoom_ = std::clamp(std::min(z, 1.0), kMinZoom, kMaxZoom); // jamais agrandi au-delà de 100 %
    offset_ = QPointF((width() - cache_.width() * zoom_) / 2, (height() - cache_.height() * zoom_) / 2);
    update();
    emit zoomChanged(zoom_);
}

void CanvasWidget::wheelEvent(QWheelEvent* e)
{
    // Comme dans Photoshop : la molette fait défiler verticalement, avec Ctrl horizontalement, et zoome
    // avec Alt. Avec Alt, Qt range le mouvement dans l'axe horizontal : on prend l'axe qui a bougé.
    const QPoint d = e->angleDelta();
    const int steps = d.y() != 0 ? d.y() : d.x();
    if (steps == 0) return;
    if (e->modifiers() & Qt::AltModifier) {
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
    if (!tools_->painting()) return;

    img::Layer* layer = session_->doc().activeLayer();
    if (!layer) return;
    if (!layer->visible) {
        emit message(tr("Le calque actif est masqué : impossible de peindre dessus."));
        return;
    }
    strokeErases_ = eraserTip || tools_->tool == Tool::Eraser;
    const QColor c = tools_->foreground;
    const img::Rgba8 color{static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue()), 255};
    stroke_.emplace(*layer, eraserTip ? tools_->eraser : tools_->activeBrush(), color, strokeErases_);
    drag_ = Drag::Paint;
    const QPointF d = toDoc(pos);
    session_->notifyPixels(toQRect(stroke_->begin(static_cast<float>(d.x()), static_cast<float>(d.y()), static_cast<float>(pressure))));
}

void CanvasWidget::pointerMove(QPointF pos, double pressure)
{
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
    case Drag::None:
        updateBrushOutline(pos);
        break;
    }
    lastPos_ = pos;
}

void CanvasWidget::pointerRelease()
{
    const Drag was = drag_;
    drag_ = Drag::None;
    if (was == Drag::Paint) {
        stroke_.reset();
        session_->commit(strokeErases_ ? tr("Gomme") : tr("Pinceau"));
    }
    updateCursorShape();
}

void CanvasWidget::pick(QPointF pos)
{
    const QPoint d(static_cast<int>(std::floor(toDoc(pos).x())), static_cast<int>(std::floor(toDoc(pos).y())));
    if (!cache_.rect().contains(d)) return;
    const QColor c = cache_.pixelColor(d);
    if (c.alpha() == 0) return;
    emit colorPicked(QColor(c.red(), c.green(), c.blue()));
}

void CanvasWidget::mousePressEvent(QMouseEvent* e)
{
    pointerPress(e->position(), 1.0, e->button(), e->modifiers(), false);
}

void CanvasWidget::mouseMoveEvent(QMouseEvent* e)
{
    pointerMove(e->position(), 1.0);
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
        pointerMove(e->position(), drag_ == Drag::Paint ? e->pressure() : 1.0);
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

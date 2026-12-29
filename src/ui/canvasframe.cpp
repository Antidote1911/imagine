// Outil Image. Le cadre et son contenu ont chacun leurs poignées.
#include "canvaswidget.h"

#include "core/artboard.h"
#include "core/frame.h"

#include <QKeyEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
using Target = Session::FrameTarget;

QRectF outlineBox(const img::Layer& layer)
{
    if (layer.vmask)
        if (const auto b = layer.vmask->path.controlBounds()) return {{(*b)[0], (*b)[1]}, QPointF((*b)[2], (*b)[3])};
    return {};
}

std::array<double, 4> corners(const QRectF& r) { return {r.left(), r.top(), r.right(), r.bottom()}; }

// Le côté opposé reste fixe, ou le centre avec Alt. Maj conserve les proportions sur un coin.
QRectF resized(QRectF box, int part, QPointF delta, Qt::KeyboardModifiers mods)
{
    const int sx = (part == 1 || part == 5) ? 0 : (part >= 2 && part <= 4 ? 1 : -1);
    const int sy = (part == 3 || part == 7) ? 0 : (part <= 2 ? -1 : 1);
    const bool centre = mods & Qt::AltModifier;
    const double factor = centre ? 2 : 1;
    double w = box.width() + sx * delta.x() * factor;
    double h = box.height() + sy * delta.y() * factor;
    if (sx && sy && (mods & Qt::ShiftModifier)) {
        const double ratio = std::max(std::abs(w) / box.width(), std::abs(h) / box.height());
        w = std::copysign(box.width() * ratio, w);
        h = std::copysign(box.height() * ratio, h);
    }
    const auto span = [centre](double a, double b, double size, int side) {
        const double length = std::clamp(std::abs(size), 1.0, 600000.0);
        if (!side) return std::pair{a, b - a};
        if (centre) return std::pair{(a + b - length) / 2, length};
        const double fixed = side < 0 ? b : a;
        return std::pair{side * size < 0 ? fixed - length : fixed, length};
    };
    const auto [x, width] = span(box.left(), box.right(), w, sx);
    const auto [y, height] = span(box.top(), box.bottom(), h, sy);
    return {x, y, width, height};
}
} // namespace

QRectF CanvasWidget::frameBox(int frame) const
{
    const auto& d = session_->doc();
    if (frame < 0 || !d.shown(frame) || img::frameLocked(d, frame)) return {};
    switch (session_->frameTarget(frame)) {
    case Target::Frame: return outlineBox(d.layer(frame));
    case Target::Both: return {};
    case Target::Content:
        const int child = img::frameContent(d, frame);
        if (child < 0 || img::frameLocked(d, child)) return {};
        if (!frameContentBox_) {
            const img::Rect r = img::shownBounds(d, child);
            frameContentBox_ = QRect(r.x, r.y, r.w, r.h);
        }
        return *frameContentBox_;
    }
    return {};
}

int CanvasWidget::framePartAt(QPointF pos) const
{
    const auto& d = session_->doc();
    const QRectF box = frameBox(img::frameOf(d, d.activeOrNone()));
    if (box.isEmpty()) return -1;
    int part = -1;
    double best = 7;
    for (int i = 0; i < 8; ++i) {
        const double distance = QLineF(pos, fromDoc(boxHandle(box, i))).length();
        if (distance < best) best = distance, part = i;
    }
    return part;
}

void CanvasWidget::frameCursor(QPointF pos)
{
    static constexpr Qt::CursorShape cursors[] = {Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor, Qt::SizeHorCursor};
    const int part = drag_ == Drag::FrameEdit ? frameDrag_.part : framePartAt(pos);
    if (part >= 0 && part < 8) return setCursor(cursors[part % 4]);
    const QPointF at = toDoc(pos);
    setCursor(drag_ == Drag::FrameEdit || img::frameAt(session_->doc(), at.x(), at.y(), 5 / zoom_) >= 0 ? Qt::ArrowCursor : Qt::CrossCursor);
}

bool CanvasWidget::frameDoubleClick(QPointF pos)
{
    const QPointF at = toDoc(pos);
    const int f = img::frameAt(session_->doc(), at.x(), at.y(), 5 / zoom_);
    if (f < 0) return false;
    cancelFrameDrag();
    session_->selectFrame(f, session_->frameTarget(f) == Target::Content ? Target::Both : Target::Content);
    update();
    return true;
}

void CanvasWidget::framePress(QPointF pos, Qt::KeyboardModifiers mods)
{
    const auto& d = session_->doc();
    const QPointF at = toDoc(pos);
    const int part = framePartAt(pos);
    bool border = false;
    const int f = part >= 0 ? img::frameOf(d, d.activeOrNone()) : img::frameAt(d, at.x(), at.y(), 5 / zoom_, &border);
    if (f < 0) {
        if (const auto mode = d.color.format.mode; mode == img::ColorMode::Bitmap || mode == img::ColorMode::Indexed) return; // aucun cadre (PhotoCraft #13886)
        shapeStart_ = shapeEnd_ = snapPoint(at);
        shapeMods_ = mods;
        drag_ = Drag::Shape;
        return;
    }
    const int child = img::frameContent(d, f);
    const int above = part < 0 ? img::shapeAboveFrame(d, f, at.x(), at.y()) : -1;
    Target target = Target::Frame;
    if (child >= 0 && !border) {
        if (session_->frameTarget(f) == Target::Content) target = Target::Content;
        else if (part < 0) target = Target::Both;
    }
    const int layer = above >= 0 ? above : target == Target::Frame ? f : child;
    if (img::frameLocked(d, layer)) {
        emit message(tr("Le cadre est verrouillé."));
        return;
    }
    if (above < 0) session_->selectFrame(f, target);
    pressDoc_ = at;
    moveBounds_ = {};
    snapSkipLayer_ = layer;
    auto& g = frameDrag_;
    g = {};
    g.layer = layer;
    g.part = part;
    if (layer == f) {
        g.from = g.preview = outlineBox(d.layer(f));
        if (child < 0 && part < 0) {
            const QRect r = g.from.toRect();
            moveBounds_ = {r.x(), r.y(), r.width(), r.height()};
        }
    } else {
        // L'image choisie se glisse comme l'image et son cadre ; ses poignées et un appui à côté d'elle ouvrent la boîte de
        // transformation (PhotoCraft #33936)
        g.kind = target == Target::Content && (part >= 0 || !frameBox(f).contains(at)) ? FrameDrag::Transform : FrameDrag::Image;
    }
    drag_ = Drag::FrameEdit;
    update();
}

void CanvasWidget::frameDrag(QPointF pos, Qt::KeyboardModifiers mods)
{
    auto& g = frameDrag_;
    const auto& d = session_->doc();
    if (g.layer < 0 || g.layer >= d.layerCount() || img::frameLocked(d, g.layer)) return cancelFrameDrag();
    if (!g.shown && QLineF(pos, fromDoc(pressDoc_)).length() < 2) return;
    if (g.kind == FrameDrag::Transform) {
        const int part = g.part;
        drag_ = Drag::None;
        g = {};
        if (!beginTransform(TransformMode::Free, false, false, {}, true)) return; // l'image garde ses filtres
        frameTransform_ = true;
        transformStart_ = tools_->transform;
        transformPart_ = part >= 0 ? part : TransformMove;
        drag_ = Drag::Transform;
        dragTransform(toDoc(pos), mods);
        return;
    }
    QPointF delta = toDoc(pos) - pressDoc_;
    if (g.part >= 0) {
        g.preview = resized(g.from, g.part, delta, mods);
    } else {
        if (mods & Qt::ShiftModifier) {
            const double x = std::abs(delta.x()), y = std::abs(delta.y());
            if (y < x * 0.41421356) delta.ry() = 0;
            else if (x < y * 0.41421356) delta.rx() = 0;
            else delta = {std::copysign((x + y) / 2, delta.x()), std::copysign((x + y) / 2, delta.y())};
        }
        if (!moveBounds_.empty() && !(mods & Qt::ControlModifier)) {
            // Maj : aimanté le long du seul axe tenu, jamais en diagonale (PhotoCraft #15155)
            const QPointF to = snapMove(delta);
            if (!(mods & Qt::ShiftModifier)) delta = to;
            else if (delta.y() == 0) delta.rx() = to.x();
            else if (delta.x() == 0) delta.ry() = to.y();
        }
        g.delta = delta.toPoint();
        g.preview = g.from.translated(g.delta);
    }
    // L'aperçu repart toujours de l'original. Aucun déplacement intermédiaire n'entre dans l'historique.
    g.shown = std::make_unique<img::Document>(d);
    if (g.kind == FrameDrag::Outline) img::setFrameRect(*g.shown, g.layer, corners(g.preview));
    else g.shown->moveLayerBy(g.layer, g.delta.x(), g.delta.y());
    pyramid_.invalidate(pyramid_.extent(0));
    update();
}

void CanvasWidget::cancelFrameDrag()
{
    if (frameDrag_.shown) pyramid_.invalidate(pyramid_.extent(0));
    frameDrag_ = {};
    drag_ = Drag::None;
    snapSkipLayer_ = -1;
    update();
}

void CanvasWidget::frameRelease()
{
    const FrameDrag g = std::exchange(frameDrag_, {});
    if (!g.shown) return;
    pyramid_.invalidate(pyramid_.extent(0));
    update();
    const auto& d = session_->doc();
    if (g.layer < 0 || g.layer >= d.layerCount() || img::frameLocked(d, g.layer)) return;
    if (g.kind == FrameDrag::Outline) {
        if (g.from == g.preview) return;
        session_->editLayers([&](img::Document& doc) { return img::setFrameRect(doc, g.layer, corners(g.preview)); },
                             g.part >= 0 ? tr("Modifier le cadre") : tr("Déplacement"));
    } else if (!g.delta.isNull()) {
        // Un clic garde les deux cibles. Seul un glisser sélectionne l'image (#13878).
        const int f = img::frameOf(d, g.layer);
        if (f >= 0 && img::frameContent(d, f) == g.layer) session_->selectFrame(f, Target::Content);
        else session_->setLayerSelection({}, g.layer);
        session_->moveActiveLayerBy(g.delta.x(), g.delta.y());
        session_->commit(tr("Déplacement"));
    }
}

bool CanvasWidget::frameKey(QKeyEvent* e, QPoint delta)
{
    if (e->key() == Qt::Key_Escape && drag_ == Drag::Shape) { // le cadre est fait tel qu'il est tracé (PhotoCraft #13866)
        const img::Path drawn = draggedShape();
        cancelFrameDrag();
        commitFrame(drawn);
        updateCursorShape();
        return true;
    }
    if (e->key() == Qt::Key_Escape && drag_ == Drag::FrameEdit) {
        cancelFrameDrag();
        return true;
    }
    if (delta.isNull() || drag_ != Drag::None || (e->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) return false;
    const auto& d = session_->doc();
    const int f = img::frameOf(d, d.activeOrNone());
    if (f < 0) return false;
    const Target target = session_->frameTarget(f);
    if (img::frameLocked(d, d.activeOrNone())) {
        emit message(tr("Le cadre est verrouillé."));
        return true;
    }
    session_->nudge(QStringLiteral("frame/%1/%2").arg(d.layer(f).uid).arg(int(target)), nudgePause(), [&] {
        if (target == Target::Frame) {
            session_->setFrameRect(f, corners(outlineBox(d.layer(f)).translated(delta)));
        } else {
            session_->moveActiveLayerBy(delta.x(), delta.y());
            session_->commit(tr("Déplacement"));
        }
    });
    return true;
}

void CanvasWidget::paintFramePlaceholders(QPainter& p)
{
    paintArtboards(p);
    const auto& d = frameDrag_.shown ? *frameDrag_.shown : session_->doc();
    const int selected = tools_->tool == Tool::Frame && !isTransforming() ? img::frameOf(d, d.activeOrNone()) : -1;
    const QColor accent(0, 120, 215);
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    for (int i = 0; i < d.layerCount(); ++i) {
        const img::Layer& l = d.layer(i);
        if (!l.frame || !l.vmask || !d.shown(i)) continue;
        if (img::frameContent(d, i) < 0) {
            const QRectF box = outlineBox(l);
            const QRectF r(fromDoc(box.topLeft()), fromDoc(box.bottomRight()));
            p.setPen(QPen(QColor(128, 128, 128), 1));
            p.setBrush(Qt::NoBrush);
            p.drawRect(r);
            p.drawLine(r.topLeft(), r.bottomRight());
            p.drawLine(r.topRight(), r.bottomLeft());
        }
        if (i != selected) continue;
        p.setPen(QPen(accent, 1.5));
        p.setBrush(Qt::NoBrush);
        for (const img::Subpath& sub : l.vmask->path.subpaths) {
            QPolygonF poly;
            for (const img::PathPoint& q : img::flatten(sub, 0.25 / std::max(zoom_, 0.01))) poly << fromDoc(QPointF(q.x, q.y));
            p.drawPolygon(poly);
        }
        const QRectF box = frameDrag_.shown && frameDrag_.kind == FrameDrag::Outline ? frameDrag_.preview : frameBox(i);
        if (box.isEmpty()) continue;
        p.setPen(QPen(accent, 1));
        p.drawRect(QRectF(fromDoc(box.topLeft()), fromDoc(box.bottomRight())));
        p.setBrush(Qt::white);
        for (int j = 0; j < 8; ++j) {
            const QPointF h = fromDoc(boxHandle(box, j));
            p.drawRect(QRectF(h.x() - 3.5, h.y() - 3.5, 7, 7));
        }
    }
    p.restore();
}

// Déplacement basé sur le contenu › Transformer en cas de dépôt (case de la barre d'options, comme dans Photoshop ;
// PhotoCraft tools/cam_transform.rs et canvas/cam_preview.rs) : après le dépôt, une boîte se pose sur la pièce déplacée.
// Elle ne fait que déplacer, mettre à l'échelle et faire pivoter (ni inclinaison, ni torsion, ni déformation). Entrée, ✓
// ou un double-clic dans la boîte calculent le déplacement avec la pièce transformée ; Échap ou ⊘ abandonnent tout le
// déplacement. Le document ne change qu'à la validation : le déplacement reste un seul état d'historique. Quand la boîte
// reste immobile un instant, le déplacement se calcule dans un fil à part (marge d'échantillonnage réduite) et l'image le
// montre ; tout changement de la boîte retire cet aperçu et relance l'attente.
#include "canvaswidget.h"

#include "core/colormanage.h"
#include "core/heal.h"

#include <QApplication>
#include <QPainter>
#include <QPolygonF>

#include <cmath>
#include <thread>

struct CanvasWidget::CamWorker {
    std::thread thread;
    std::atomic<bool> cancel{false};
    ~CamWorker()
    {
        cancel = true;
        if (thread.joinable()) thread.join();
    }
};

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kHandle = 7;       // demi-taille de la zone sensible d'une poignée, en pixels de la vue
constexpr int kSettleMs = 150;      // la boîte reste immobile ce temps avant le calcul de l'aperçu (PhotoCraft SETTLE_S)
constexpr int kMovePart = 8, kRotatePart = 9;

// Poignées de la boîte : coins et milieux des côtés, du coin haut gauche dans le sens horaire
QPointF handle(const QRectF& b, int i)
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

// Inverse d'une matrice 2 × 2 rangée ligne par ligne, appliquée à v
QPointF solve(const double m[4], QPointF v)
{
    const double det = m[0] * m[3] - m[1] * m[2];
    if (std::fabs(det) < 1e-12) return {};
    return {(m[3] * v.x() - m[1] * v.y()) / det, (-m[2] * v.x() + m[0] * v.y()) / det};
}

double safeScale(double v)
{
    return std::fabs(v) < 1e-3 ? (v < 0 ? -1e-3 : 1e-3) : v;
}

// La boîte en réglages du déplacement (PhotoCraft placement_of) : le décalage du centre, l'échelle par axe de la boîte et
// la rotation, arrondis comme la référence ; rien pour une boîte écrasée ou démesurée
std::optional<std::pair<QPoint, ContentMoveTransform>> placementOf(QPoint offset, const TransformState& t)
{
    if (!(t.box.width() > 0 && t.box.height() > 0)) return std::nullopt;
    const QPointF origin = t.box.center() - QPointF(offset);
    const double ox = std::round(t.x - origin.x()), oy = std::round(t.y - origin.y());
    const auto round = [](double v) {
        const double r = std::round(v * 1e4) / 1e4;
        return r == 0 ? 0.0 : r;
    };
    ContentMoveTransform c{round(t.scaleX * 100), round(t.scaleY * 100), round(t.angle)};
    const auto sane = [](double s) { return std::fabs(s) >= 1 && std::fabs(s) <= 10000; };
    if (!std::isfinite(c.rotate) || !sane(c.scaleX) || !sane(c.scaleY) || !std::isfinite(ox) || !std::isfinite(oy) || std::fabs(ox) >= 1e7 ||
        std::fabs(oy) >= 1e7)
        return std::nullopt;
    return std::pair{QPoint(static_cast<int>(ox), static_cast<int>(oy)), c};
}

} // namespace

bool CanvasWidget::beginContentMoveBox(QPoint offset)
{
    const img::Document& doc = session_->doc();
    if (!doc.hasSelection() || !doc.hasActive() || !session_->paintTarget() || session_->targetLocked()) return false;
    const img::Rect area = doc.selection().bounds().intersected(doc.bounds());
    if (area.empty()) return false;
    if (!camSettle_.isSingleShot()) {
        camSettle_.setSingleShot(true);
        connect(&camSettle_, &QTimer::timeout, this, &CanvasWidget::startContentMovePreview);
    }
    TransformState t;
    t.start(QRectF(area.x + offset.x(), area.y + offset.y(), area.w, area.h));
    t.link = tools_->transform.link;
    camBox_ = CamBox{offset, t};
    ++camBoxes_;
    emit message(tr("Mettez à l'échelle ou faites pivoter la zone déplacée, puis appuyez sur Entrée"));
    emit contentMoveBoxChanged(true);
    contentMoveBoxEdited();
    updateCursorShape();
    return true;
}

std::optional<std::pair<QPoint, ContentMoveTransform>> CanvasWidget::contentMovePlacement() const
{
    if (!camBox_) return std::nullopt;
    return placementOf(camBox_->offset, camBox_->t);
}

static bool sameBox(const TransformState& a, const TransformState& b)
{
    return a.x == b.x && a.y == b.y && a.scaleX == b.scaleX && a.scaleY == b.scaleY && a.angle == b.angle;
}

void CanvasWidget::turnContentMoveBox(img::Turn turn)
{
    if (!camBox_ || drag_ != Drag::None) return;
    camStart_ = camBox_->t;
    camBox_->t.preset(turn);
    contentMoveBoxEdited();
    keepContentMoveStep();
    updateCursorShape();
}

// Un geste ou un quart de tour est fini : la boîte d'avant devient un pas
void CanvasWidget::keepContentMoveStep()
{
    if (!camBox_ || sameBox(camStart_, camBox_->t)) return;
    camBox_->undo.push_back(camStart_);
    camBox_->redo.clear();
    emit contentMoveBoxChanged(true);
}

void CanvasWidget::stepContentMove(int by)
{
    if (!canStepContentMove(by) || drag_ != Drag::None) return;
    auto& from = by < 0 ? camBox_->undo : camBox_->redo;
    (by < 0 ? camBox_->redo : camBox_->undo).push_back(camBox_->t);
    camBox_->t = from.back();
    from.pop_back();
    contentMoveBoxEdited();
    updateCursorShape();
    emit contentMoveBoxChanged(true);
}

void CanvasWidget::cancelContentMoveBox()
{
    if (!camBox_) return;
    camBox_.reset();
    camSettle_.stop();
    camPending_ = false;
    if (camWorker_) camWorker_->cancel = true;
    ++camSerial_; // un aperçu en cours de calcul ne sera pas montré
    hideContentMovePreview();
    if (drag_ == Drag::ContentMoveBox) drag_ = Drag::None;
    emit message(QString());
    emit contentMoveBoxChanged(false);
    update();
    updateCursorShape();
}

void CanvasWidget::commitContentMoveBox()
{
    const auto place = contentMovePlacement();
    if (!camBox_) return;
    cancelContentMoveBox();
    if (!place) return;
    // La pièce revenue à sa place, sans transformation : rien à faire, l'indication du glisser revient
    if (place->first.isNull() && place->second.plain()) {
        emit message(Session::contentMoveRefusal(img::ContentMoveCheck::NoMove));
        return;
    }
    if (refusedEmptyArea({})) return;
    QString why;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool done = session_->contentAwareMove(place->first, tools_->patch, place->second, &why);
    QApplication::restoreOverrideCursor();
    if (!done && !why.isEmpty()) emit message(why);
}

void CanvasWidget::contentMoveBoxEdited()
{
    if (camWorker_) camWorker_->cancel = true;
    camPending_ = false;
    ++camSerial_;
    hideContentMovePreview();
    update();
    if (camBox_) camSettle_.start(kSettleMs);
}

void CanvasWidget::hideContentMovePreview()
{
    if (!camShown_) return;
    camShown_ = false;
    session_->endContentMovePreview();
}

void CanvasWidget::startContentMovePreview()
{
    if (!camBox_) return;
    if (camWorker_) { // un calcul est en cours : le suivant part dès qu'il finit
        camPending_ = true;
        return;
    }
    const auto place = contentMovePlacement();
    if (!place || (place->first.isNull() && place->second.plain())) return;
    std::optional<Session::ContentMoveInput> in = session_->contentMoveInput(place->first, tools_->patch, place->second);
    camShown_ = false;
    if (!in) return;
    const uint64_t serial = camSerial_;
    camWorker_ = std::make_shared<CamWorker>();
    // Le destructeur du travailleur attend le fil avant de libérer son témoin d'arrêt.
    camWorker_->thread = std::thread(img::withColorSettings([this, serial, cancel = &camWorker_->cancel, in = std::move(*in)] {
        auto draft = std::make_shared<img::Plane>(in.target);
        const auto first = img::previewContentMove(*draft, in.selection, in.canvas, in.move, in.keepAlpha, in.sample, cancel);
        auto move = in.move;
        if (!first.empty() && !*cancel) {
            QMetaObject::invokeMethod(this, [this, serial, draft, first] {
                if (!camBox_ || serial != camSerial_) return;
                session_->showContentMovePreview(*draft, first);
                camShown_ = true;
                update();
            }, Qt::QueuedConnection);
            // Reprendre les pixels d'origine et la marge de la commande de validation.
            move.margin = img::ContentMove{}.margin;
        }
        auto result = std::make_shared<img::Plane>(in.target);
        const img::Rect changed = img::contentAwareMove(*result, in.selection, in.canvas, move, in.keepAlpha, in.sample, cancel);
        QMetaObject::invokeMethod(this, [this, serial, result, changed] { contentMovePreviewDone(serial, result, changed); }, Qt::QueuedConnection);
    }));
}

void CanvasWidget::contentMovePreviewDone(uint64_t serial, std::shared_ptr<img::Plane> result, img::Rect changed)
{
    camWorker_.reset(); // le fil a fini : l'attendre ne prend rien
    if (camPending_) {
        camPending_ = false;
        startContentMovePreview();
        return;
    }
    if (!camBox_ || serial != camSerial_) return;
    if (changed.empty()) {
        hideContentMovePreview();
        return;
    }
    session_->showContentMovePreview(*result, changed);
    camShown_ = true;
    update();
}

int CanvasWidget::contentMovePartAt(QPointF pos) const
{
    if (!camBox_) return kMovePart;
    const TransformState& t = camBox_->t;
    QPolygonF quad;
    for (int i = 0; i < 8; ++i) {
        const QPointF h = fromDoc(t.map(handle(t.box, i)));
        if (std::abs(pos.x() - h.x()) <= kHandle && std::abs(pos.y() - h.y()) <= kHandle) return i;
        if (i % 2 == 0) quad << h;
    }
    return quad.containsPoint(pos, Qt::OddEvenFill) ? kMovePart : kRotatePart;
}

void CanvasWidget::contentMovePress(QPointF pos, Qt::KeyboardModifiers)
{
    camPart_ = contentMovePartAt(pos);
    camStart_ = camBox_->t;
    pressDoc_ = toDoc(pos);
    drag_ = Drag::ContentMoveBox;
}

// La boîte suit le pointeur comme celle de la Transformation manuelle, sans inclinaison : dedans on la déplace (Maj :
// horizontalement ou verticalement), dehors on la fait pivoter autour de son centre (Maj : par pas de 15°), une poignée
// la met à l'échelle (Alt : autour du centre ; Maj inverse « Conserver les proportions » sur un coin)
void CanvasWidget::contentMoveDrag(QPointF mouse, Qt::KeyboardModifiers mods)
{
    if (!camBox_) return;
    TransformState t = camStart_;
    const bool shift = mods & Qt::ShiftModifier, alt = mods & Qt::AltModifier;
    if (camPart_ == kMovePart) {
        QPointF d = mouse - pressDoc_;
        if (shift) (std::abs(d.x()) >= std::abs(d.y()) ? d.ry() : d.rx()) = 0;
        t.x += d.x();
        t.y += d.y();
    } else if (camPart_ == kRotatePart) {
        const QPointF c(t.x, t.y), a = pressDoc_ - c, b = mouse - c;
        double turn = std::remainder((std::atan2(b.y(), b.x()) - std::atan2(a.y(), a.x())) * 180 / kPi, 360.0);
        if (shift) turn = std::round(turn / 15) * 15; // le tour, non l'angle (PhotoCraft #11099)
        t.angle = std::remainder(t.angle + turn, 360.0);
        if (t.angle == -180) t.angle = 180;
    } else {
        const int part = camPart_;
        const bool corner = part % 2 == 0;
        const QPointF h = handle(t.box, part), f = alt ? t.reference() : handle(t.box, (part + 4) % 8);
        const QPointF fixed = camStart_.map(f), dh = h - f;
        double rk[4];
        t.linear(rk, false);
        const QPointF u = solve(rk, mouse - fixed); // déplacement voulu, avant rotation
        if (corner && std::fabs(dh.x()) > 1e-9 && std::fabs(dh.y()) > 1e-9) {
            if (t.link != shift) {
                const QPointF w(t.scaleX * dh.x(), t.scaleY * dh.y());
                const double k = (u.x() * w.x() + u.y() * w.y()) / (w.x() * w.x() + w.y() * w.y());
                t.scaleX = safeScale(k * t.scaleX);
                t.scaleY = safeScale(k * t.scaleY);
            } else {
                t.scaleX = safeScale(u.x() / dh.x());
                t.scaleY = safeScale(u.y() / dh.y());
            }
        } else if (!corner) { // un côté emporte l'autre axe, sauf avec Maj ou sans le lien (PhotoCraft #1873)
            const bool vertical = part == 1 || part == 5;
            double &own = vertical ? t.scaleY : t.scaleX, &other = vertical ? t.scaleX : t.scaleY;
            const double was = own, reach = vertical ? dh.y() : dh.x();
            if (std::fabs(reach) > 1e-9) own = safeScale((vertical ? u.y() : u.x()) / reach);
            if (t.link != shift && std::fabs(was) > 1e-9) other = safeScale(other * std::fabs(own / was));
        }
        // Le point fixe reste où il était
        double m[4];
        t.linear(m, true);
        const QPointF v = f - t.reference();
        t.x = fixed.x() - (m[0] * v.x() + m[1] * v.y());
        t.y = fixed.y() - (m[2] * v.x() + m[3] * v.y());
    }
    // Une boîte démesurée (échelle hors de 1 à 10 000 %) est refusée : la boîte garde celle qu'elle avait (PhotoCraft)
    if (!placementOf(camBox_->offset, t)) return;
    if (sameBox(t, camBox_->t)) return;
    camBox_->t = t;
    contentMoveBoxEdited();
}

QCursor CanvasWidget::contentMoveCursor(QPointF pos) const
{
    const int part = contentMovePartAt(pos);
    if (part == kMovePart) return QCursor(Qt::SizeAllCursor);
    if (part == kRotatePart) return QCursor(Qt::CrossCursor);
    const TransformState& t = camBox_->t;
    return QCursor(resizeShape(t.map(handle(t.box, part)) - t.map(t.box.center())));
}

// Le contour de la sélection là où la boîte le met, puis la boîte et ses poignées ; le contour habituel est caché
void CanvasWidget::paintContentMoveBox(QPainter& p)
{
    if (!camBox_) return;
    const TransformState& t = camBox_->t;
    paintTransformSelection(p);
    p.save();
    QPolygonF quad;
    for (int i = 0; i < 8; i += 2) quad << fromDoc(t.map(handle(t.box, i)));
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
        const QPointF h = fromDoc(t.map(handle(t.box, i)));
        p.drawRect(QRectF(std::round(h.x()) - 3.5, std::round(h.y()) - 3.5, 7, 7));
    }
    p.restore();
}

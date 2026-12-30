// Outils Tranche et Sélection de tranche : tracé, choix, déplacement et redimensionnement des tranches, et leur
// affichage (traits, numéros), comme dans Photoshop. Ctrl passe d'un outil à l'autre le temps du geste.
#include "canvaswidget.h"

#include "session.h"

#include <QKeyEvent>
#include <QPainter>

#include <algorithm>

namespace {

// Couleurs de Photoshop : traits des tranches de la couleur des préférences, numéro sur fond bleu (tranches
// utilisateur) ou gris (tranches automatiques) ; la tranche choisie est entourée de la couleur inverse
// (tranche automatique : d'orange)
const QColor kUserBadge(36, 120, 220);
const QColor kAutoBadge(128, 128, 128);
const QColor kAutoSelected(255, 170, 30);

} // namespace

bool CanvasWidget::sliceToolActive() const
{
    return tools_->tool == Tool::Slice || tools_->tool == Tool::SliceSelect;
}

bool CanvasWidget::sliceSelectMode(Qt::KeyboardModifiers mods) const
{
    // Ctrl échange les deux outils, comme dans Photoshop
    const bool ctrl = mods & Qt::ControlModifier;
    return (tools_->tool == Tool::SliceSelect) != ctrl;
}

QRectF CanvasWidget::sliceScreenRect(const QRect& r) const
{
    return QRectF(fromDoc(QPointF(r.topLeft())), fromDoc(QPointF(r.x() + r.width(), r.y() + r.height())));
}

int CanvasWidget::sliceHandleAt(QPointF pos) const
{
    // Poignées de la tranche choisie (une seule tranche utilisateur) : 0 à 7 dans le sens des aiguilles d'une montre
    // depuis le coin haut gauche ; -1 ailleurs
    const auto& sel = session_->selectedSlices();
    if (sel.size() != 1) return -1;
    const img::Slice* s = session_->slice(sel[0]);
    if (!s) return -1;
    const QRectF r = sliceScreenRect(toQRect(s->rect));
    const QPointF pts[8] = {r.topLeft(), {r.center().x(), r.top()}, r.topRight(), {r.right(), r.center().y()},
                            r.bottomRight(), {r.center().x(), r.bottom()}, r.bottomLeft(), {r.left(), r.center().y()}};
    for (int i = 0; i < 8; ++i)
        if (std::abs(pos.x() - pts[i].x()) <= 5 && std::abs(pos.y() - pts[i].y()) <= 5) return i;
    return -1;
}

std::optional<img::ResolvedSlice> CanvasWidget::sliceUnder(QPointF docPos) const
{
    const QPoint p(static_cast<int>(std::floor(docPos.x())), static_cast<int>(std::floor(docPos.y())));
    for (const img::ResolvedSlice& r : session_->resolvedSlices())
        if (toQRect(r.rect).contains(p)) return r;
    return std::nullopt;
}

// Le pointeur, avant l'aimantation, décide si c'est un clic : 2 pixels de l'image au plus. Une taille fixe se trace d'un clic
// (PhotoCraft #26602)
bool CanvasWidget::sliceClicked() const
{
    return !sliceMoved_ && tools_->slice.style.kind != RectStyle::FixedSize;
}

bool CanvasWidget::slicePress(QPointF pos, Qt::KeyboardModifiers mods)
{
    if (!sliceToolActive()) return false;
    const QPointF d = toDoc(pos);
    sliceStart_ = sliceEnd_ = d;
    sliceMoved_ = false;
    sliceMods_ = mods;
    if (!sliceSelectMode(mods)) {
        // Outil Tranche : une nouvelle tranche utilisateur
        if (session_->slicesLocked()) return true;
        slicePress_ = d;
        sliceStart_ = sliceEnd_ = snapPoint(d);
        sliceDrag_ = SliceDrag::Create;
        drag_ = Drag::Slice;
        update();
        return true;
    }
    if (session_->slicesLocked()) { // l'alerte, et la tranche choisie le reste (PhotoCraft #26589)
        emit refused(tr("Les tranches sont verrouillées. Pour les déverrouiller, désactivez Affichage › Verrouiller les tranches."));
        return true;
    }
    sliceBefore_ = session_->doc().slices;
    if (const int h = sliceHandleAt(pos); h >= 0) {
        sliceDrag_ = SliceDrag::Resize;
        sliceHandle_ = h;
        sliceOrig_ = toQRect(session_->slice(session_->selectedSlices()[0])->rect);
        drag_ = Drag::Slice;
        return true;
    }
    // La tranche sous le pointeur : morceau visible d'une tranche utilisateur, sinon tranche automatique
    const QPoint p(static_cast<int>(std::floor(d.x())), static_cast<int>(std::floor(d.y())));
    for (const img::ResolvedSlice& r : session_->resolvedSlices()) {
        if (!toQRect(r.rect).contains(p)) continue;
        if (!r.id) {
            if (tools_->slice.hideAuto) break;
            session_->selectSlices({}, toQRect(r.rect));
            return true;
        }
        std::vector<uint32_t> sel = session_->selectedSlices();
        const bool already = std::find(sel.begin(), sel.end(), *r.id) != sel.end();
        if (mods & Qt::ShiftModifier) {
            // Maj + clic : ajoute la tranche au choix, ou la retire
            if (already) std::erase(sel, *r.id);
            else sel.push_back(*r.id);
            session_->selectSlices(sel);
            return true;
        }
        if (!already) session_->selectSlices({*r.id});
        if (!session_->slicesLocked()) {
            sliceDrag_ = SliceDrag::Move;
            sliceLast_ = QPoint(static_cast<int>(std::lround(d.x())), static_cast<int>(std::lround(d.y())));
            drag_ = Drag::Slice;
        }
        return true;
    }
    session_->selectSlices({});
    return true;
}

QRect CanvasWidget::sliceDragRect() const
{
    const Qt::KeyboardModifiers m = mods_ | sliceMods_;
    QRect r = styledRect(sliceStart_, sliceEnd_, m & Qt::ShiftModifier, m & Qt::AltModifier, tools_->slice.style);
    return r.intersected(session_->docRect());
}

void CanvasWidget::sliceMove(QPointF pos)
{
    sliceEnd_ = sliceDrag_ == SliceDrag::Create ? snapPoint(toDoc(pos)) : toDoc(pos);
    switch (sliceDrag_) {
    case SliceDrag::Create: {
        const QPointF at = toDoc(pos);
        const auto far = [](double a, double b) { return std::abs(std::round(a) - std::round(b)) > 2; };
        sliceMoved_ = sliceMoved_ || far(at.x(), slicePress_.x()) || far(at.y(), slicePress_.y());
        update();
        break;
    }
    case SliceDrag::Move: {
        const QPoint at(static_cast<int>(std::lround(sliceEnd_.x())), static_cast<int>(std::lround(sliceEnd_.y())));
        if (session_->moveSlicesBy(at - sliceLast_, QString())) sliceMoved_ = true;
        sliceLast_ = at;
        update();
        break;
    }
    case SliceDrag::Resize: {
        // Le bord ou le coin saisi suit le pointeur ; le bord opposé reste
        const int x = static_cast<int>(std::lround(sliceEnd_.x())), y = static_cast<int>(std::lround(sliceEnd_.y()));
        int l = sliceOrig_.x(), t = sliceOrig_.y(), r = sliceOrig_.x() + sliceOrig_.width(), b = sliceOrig_.y() + sliceOrig_.height();
        const int h = sliceHandle_;
        if (h == 0 || h == 6 || h == 7) l = std::min(x, r - 1);
        if (h == 2 || h == 3 || h == 4) r = std::max(x, l + 1);
        if (h == 0 || h == 1 || h == 2) t = std::min(y, b - 1);
        if (h == 4 || h == 5 || h == 6) b = std::max(y, t + 1);
        const QRect next = QRect(l, t, r - l, b - t).intersected(session_->docRect());
        if (!next.isEmpty() && session_->setSliceRect(session_->selectedSlices()[0], next, QString())) sliceMoved_ = true;
        update();
        break;
    }
    case SliceDrag::None: break;
    }
}

void CanvasWidget::sliceRelease()
{
    const SliceDrag kind = sliceDrag_;
    sliceDrag_ = SliceDrag::None;
    drag_ = Drag::None;
    if (kind == SliceDrag::Create) {
        const QRect r = sliceDragRect();
        if (sliceClicked()) { // un clic choisit la tranche sous le pointeur
            const auto s = sliceUnder(slicePress_);
            if (s && s->id) session_->selectSlices({*s->id});
            else if (s && !tools_->slice.hideAuto) session_->selectSlices({}, toQRect(s->rect));
            else session_->selectSlices({});
        } else if (r.width() > 0 && r.height() > 0 && (r.width() > 1 || r.height() > 1 || tools_->slice.style.kind == RectStyle::FixedSize))
            if (const uint32_t id = session_->addSlice(r, tr("Nouvelle tranche"))) session_->selectSlices({id});
    } else if (kind == SliceDrag::Move && sliceMoved_) {
        session_->commitSlices(tr("Déplacer la tranche"));
    } else if (kind == SliceDrag::Resize && sliceMoved_) {
        session_->commitSlices(tr("Redimensionner les tranches"));
    }
    update();
}

bool CanvasWidget::sliceKey(QKeyEvent* e)
{
    if (!sliceToolActive() || drag_ != Drag::None || session_->selectedSlices().empty() || session_->slicesLocked()) return false;
    if (e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) {
        // Suppr : les tranches choisies sont supprimées (les tranches automatiques se recalculent)
        for (const uint32_t id : std::vector<uint32_t>(session_->selectedSlices())) session_->deleteSlice(id);
        session_->selectSlices({});
        return true;
    }
    // Outil Tranche : une flèche tenue ne déplace qu'une fois, et seulement des tranches utilisateur (PhotoCraft #26605)
    const bool cutting = tools_->tool == Tool::Slice;
    if (cutting && ((e->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) || std::ranges::any_of(session_->selectedSlices(), [this](uint32_t id) {
            const img::Slice* s = session_->slice(id);
            return s && s->origin == img::Slice::Origin::Layer;
        })))
        return false;
    const int step = (e->modifiers() & Qt::ShiftModifier) ? 10 : 1;
    QPoint delta;
    switch (e->key()) {
    case Qt::Key_Left: delta = {-step, 0}; break;
    case Qt::Key_Right: delta = {step, 0}; break;
    case Qt::Key_Up: delta = {0, -step}; break;
    case Qt::Key_Down: delta = {0, step}; break;
    default: return false;
    }
    if (cutting && viewTransformed()) { // l'axe du document que la flèche suit à l'écran, dans une vue tournée ou retournée
        const QTransform view = viewRotation().inverted();
        const QPointF along = view.map(QPointF(delta)) - view.map(QPointF());
        delta = (along * (step / std::max(std::hypot(along.x(), along.y()), 1e-9))).toPoint();
    }
    if (!cutting || !e->isAutoRepeat()) session_->moveSlicesBy(delta, tr("Déplacer la tranche"));
    return true;
}

bool CanvasWidget::sliceDoubleClick(QPointF pos)
{
    if (!sliceToolActive() || (!sliceSelectMode(mods_) && tools_->slice.style.kind == RectStyle::FixedSize)) return false;
    const auto r = sliceUnder(toDoc(pos));
    if (!r) return false;
    // Double-clic : Options de tranche ; une tranche automatique n'est promue que si elles changent (PhotoCraft #29408)
    if (!r->id && session_->slicesLocked()) return true;
    if (r->id) session_->selectSlices({*r->id});
    else session_->selectSlices({}, toQRect(r->rect));
    emit sliceOptionsRequested();
    return true;
}

void CanvasWidget::paintSlices(QPainter& p)
{
    const bool tool = sliceToolActive();
    if (!tool && !showSlices_) return;
    const std::vector<img::ResolvedSlice> all = session_->resolvedSlices();
    const auto& sel = session_->selectedSlices();
    const std::optional<QRect> selAuto = session_->selectedAutoSlice();
    // Sans outil de tranche, la tranche automatique ne se voit que seule, sur tout le canevas (PhotoCraft)
    const bool hideAuto = tool ? tools_->slice.hideAuto : !session_->doc().slices.empty();
    p.save();
    // Avec un outil de tranche, les tranches non choisies sont estompées, comme dans Photoshop
    if (tool)
        for (const img::ResolvedSlice& r : all) {
            const bool chosen = r.id ? std::find(sel.begin(), sel.end(), *r.id) != sel.end() : selAuto == toQRect(r.rect);
            if (!chosen && !(hideAuto && !r.id)) p.fillRect(sliceScreenRect(toQRect(r.rect)), QColor(255, 255, 255, 50));
        }
    QFont f = p.font();
    f.setPixelSize(9);
    f.setBold(true);
    p.setFont(f);
    for (const img::ResolvedSlice& r : all) {
        if (hideAuto && !r.id) continue;
        const QRectF sr = sliceScreenRect(toQRect(r.rect));
        QPen pen(extras_.prefs.sliceColor, 1);
        // Tranches automatiques en tirets, tranches utilisateur un pixel sur deux (PhotoCraft)
        pen.setCapStyle(Qt::FlatCap);
        pen.setDashPattern(r.id ? QList<qreal>{1, 1} : QList<qreal>{4, 4});
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawRect(sr.adjusted(0.5, 0.5, -0.5, -0.5));
        // Numéro sur une étiquette, avec un petit repère pour les tranches d'après un calque
        const QString num = QStringLiteral("%1").arg(r.number, 2, 10, QLatin1Char('0'));
        const QRectF badge(sr.topLeft() + QPointF(1, 1), QSizeF(p.fontMetrics().horizontalAdvance(num) + (r.origin == img::Slice::Origin::Layer ? 12 : 6), 12));
        if (extras_.prefs.showSliceNumbers && badge.width() < sr.width() && badge.height() < sr.height()) {
            p.fillRect(badge, r.id ? kUserBadge : kAutoBadge);
            p.setPen(Qt::white);
            p.drawText(badge.adjusted(3, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, num);
            if (r.origin == img::Slice::Origin::Layer) p.fillRect(QRectF(badge.right() - 6, badge.top() + 3, 4, 6), Qt::white);
        }
    }
    // Contour des tranches choisies, et poignées quand une seule est choisie
    const QColor line = extras_.prefs.sliceColor, kSelected(255 - line.red(), 255 - line.green(), 255 - line.blue());
    p.setPen(QPen(kSelected, 1.5));
    for (const uint32_t id : sel)
        if (const img::Slice* s = session_->slice(id)) p.drawRect(sliceScreenRect(toQRect(s->rect)).adjusted(0.5, 0.5, -0.5, -0.5));
    p.setPen(QPen(kAutoSelected, 1.5));
    if (selAuto) p.drawRect(sliceScreenRect(*selAuto).adjusted(0.5, 0.5, -0.5, -0.5));
    if (sel.size() == 1 && tool && !session_->slicesLocked())
        if (const img::Slice* s = session_->slice(sel[0])) {
            const QRectF r = sliceScreenRect(toQRect(s->rect));
            const QPointF pts[8] = {r.topLeft(), {r.center().x(), r.top()}, r.topRight(), {r.right(), r.center().y()},
                                    r.bottomRight(), {r.center().x(), r.bottom()}, r.bottomLeft(), {r.left(), r.center().y()}};
            p.setBrush(kSelected);
            p.setPen(QPen(Qt::black, 1));
            for (const QPointF& pt : pts) p.drawRect(QRectF(pt - QPointF(3, 3), QSizeF(6, 6)));
        }
    // Tranche en cours de tracé
    if (sliceDrag_ == SliceDrag::Create) {
        const QRect r = sliceDragRect();
        if (!r.isEmpty()) {
            p.setPen(QPen(kSelected, 1));
            p.setBrush(Qt::NoBrush);
            p.drawRect(sliceScreenRect(r).adjusted(0.5, 0.5, -0.5, -0.5));
        }
    }
    p.restore();
}

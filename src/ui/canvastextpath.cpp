// Texte sur un tracé et dans une forme fermée, sur l'image (PhotoCraft crates/ui-egui/src/tools/type_tool/pointer.rs et
// type_path_placement.rs) : ce que ferait un clic de l'outil Texte sur le tracé visé, et, avec la Sélection de tracé ou la
// Sélection directe, les repères de début et de fin du texte. Un glisser déplace un repère ou le texte ; de l'autre côté du
// tracé, le texte y passe.
#include "canvaswidget.h"

#include "icons.h"
#include "paintcursors.h"
#include "session.h"
#include "textrender.h"
#include "theme.h"

#include <QKeyEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace {

constexpr double kOutlineReach = 6;  // portée du contour d'un tracé pour l'outil Texte, en pixels d'écran
constexpr double kMarkReach = 9;     // portée d'un repère
constexpr double kFlipDistance = 4;  // écart au tracé à partir duquel le texte change de côté
constexpr double kCoincident = 1, kLapCenter = 1.5;
constexpr size_t kMaxTargetKnots = 4096;

QTransform matrixOf(const img::TextContent& t) { return QTransform(t.m[0], t.m[1], t.m[2], t.m[3], t.m[4], t.m[5]); }

QPointF point(img::PathPoint p) { return {p.x, p.y}; }

} // namespace

std::optional<CanvasWidget::TextPathTarget> CanvasWidget::textPathTarget(QPointF doc) const
{
    if (!showTargetPath_ || !ToolState::typeTool(tools_->tool) || ToolState::typeMaskTool(tools_->tool)) return std::nullopt;
    const bool vertical = tools_->tool == Tool::VerticalType;
    const img::Document& d = session_->doc();
    // La forme du calque actif, puis le tracé choisi dans le panneau Tracés
    std::vector<const img::Path*> paths;
    if (const img::Layer* l = d.activeLayer(); l && l->shape && l->vmask) paths.push_back(&l->vmask->path);
    if (const int i = session_->activePath(); i >= 0 && i < static_cast<int>(d.paths.size()) && (!vertical || d.paths[static_cast<size_t>(i)].work))
        paths.push_back(&d.paths[static_cast<size_t>(i)].path);
    const img::PathPoint p{doc.x(), doc.y()};
    for (const img::Path* path : paths) {
        size_t knots = 0;
        for (const img::Subpath& s : path->subpaths) knots += s.knots.size();
        if (knots > kMaxTargetKnots) continue;
        const img::Subpath* on = nullptr;
        double best = kOutlineReach / std::max(zoom_, 0.01), start = 0;
        for (const img::Subpath& s : path->subpaths)
            if (const auto f = img::PathFrame::make(s))
                if (const double away = f->distance(p); away <= best) {
                    best = away;
                    on = &s;
                    start = f->project(p);
                }
        if (on && !vertical) { // l'outil Texte vertical ne pose rien sur un contour (PhotoCraft)
            TextPathTarget t;
            t.path.subpaths = {*on};
            t.start = start;
            return t;
        }
        if (on) continue;
        if (const auto shape = img::AreaShape::make(*path); shape && shape->contains(p)) return TextPathTarget{true, *path, 0};
    }
    return std::nullopt;
}

QCursor CanvasWidget::typeCursor(QPointF pos) const
{
    // Les outils verticaux couchent la barre en I ; celui du texte y ajoute un cadre pointillé (PhotoCraft #12063)
    const auto plain = [this]() -> QCursor {
        if (tools_->tool == Tool::VerticalType || tools_->tool == Tool::VerticalTypeMask) return paintcursors::verticalType(tools_->tool == Tool::VerticalType, devicePixelRatioF());
        return Qt::IBeamCursor;
    };
    // Les poignées du cadre d'un texte de paragraphe : la flèche de leur côté
    if (const int handle = hover_ && !(QGuiApplication::queryKeyboardModifiers() & Qt::ControlModifier) ? drag_ == Drag::TextFrame ? (textFrame_.part == kTextPivot ? -1 : textFrame_.part - 10) : drag_ == Drag::None ? textBoxHandleAt(pos) : -1 : -1; handle >= 0) {
        static constexpr int xs[8] = {-1, 0, 1, 1, 1, 0, -1, -1}, ys[8] = {-1, -1, -1, 0, 1, 1, 1, 0};
        const auto& a = text_->t.m;
        const double x = xs[handle], y = ys[handle];
        return QCursor(resizeShape(QPointF(a[0] * x + a[2] * y, a[1] * x + a[3] * y)));
    }
    if (text_ || !hover_ || (drag_ != Drag::None && drag_ != Drag::TextBox)) return plain();
    const QPointF doc = toDoc(pos);
    if (drag_ == Drag::None && !(QGuiApplication::queryKeyboardModifiers() & Qt::ShiftModifier) && textLayerAt(doc) >= 0) return plain();
    // Bouton tenu : ce que ferait le relâchement, tant que le glisser ne trace pas un cadre (PhotoCraft #6230)
    const auto target = drag_ == Drag::None ? textPathTarget(doc) : textDragIsClick() ? textPathTarget(textStart_) : std::nullopt;
    if (!target) return tools_->tool == Tool::Type ? paintcursors::newText(devicePixelRatioF()) : plain();
    // La barre en I sur une vague (texte sur le tracé) ou dans un cercle (texte dans la forme)
    const auto marked = [](bool area) {
        QPixmap icon(32, 32);
        icon.fill(Qt::transparent);
        QPainter p(&icon);
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath mark;
        mark.moveTo(12, 6), mark.lineTo(20, 6), mark.moveTo(16, 6), mark.lineTo(16, 22), mark.moveTo(12, 22), mark.lineTo(20, 22);
        if (area) mark.addEllipse(QPointF(16, 14), 11.5, 11.5);
        else mark.moveTo(6, 20), mark.cubicTo(12, 10, 20, 26, 26, 16);
        p.strokePath(mark, QPen(Qt::black, 3));
        p.strokePath(mark, QPen(Qt::white, 1.2));
        p.end();
        return QCursor(icon, 16, 14);
    };
    static const QCursor on = marked(false), in = marked(true);
    return target->area ? in : on;
}

std::optional<CanvasWidget::TextPathMarks> CanvasWidget::textPathMarks() const
{
    if ((tools_->tool != Tool::PathSelection && tools_->tool != Tool::DirectSelection) || !showTargetPath_ || text_ || isTransforming() ||
        isPuppetWarping() || isPerspectiveWarping() || editBox_ || session_->activePath() != -1) return std::nullopt;
    const img::Document& d = session_->doc();
    const int i = d.activeOrNone();
    if (i < 0 || !d.shown(i) || !d.layer(i).text || !d.layer(i).text->onPath()) return std::nullopt;
    const img::TextContent& t = *d.layer(i).text;
    const auto range = img::textPathRange(t);
    bool invertible = false;
    const QTransform m = matrixOf(t), back = m.inverted(&invertible);
    auto track = range ? img::PathFrame::make(t.shape->path.subpaths.front()) : std::nullopt;
    if (!track || !invertible) return std::nullopt;
    return TextPathMarks{i, std::move(*track), *range, m, back, (d.layer(i).allLocks() & (img::LockAll | img::LockPosition)) != 0};
}

double CanvasWidget::TextPathMarks::arc(double s, bool flip) const
{
    if (!flip) return s;
    const double r = std::fmod(track.length() - s, track.length());
    return !track.closed() ? track.length() - s : r < 0 ? r + track.length() : r;
}

// Repère à la longueur s d'une place : son point à l'écran et le sens du texte
std::pair<QPointF, QPointF> CanvasWidget::textPathPoint(const TextPathMarks& k, double s, bool flip) const
{
    const auto [p, t] = k.track.at(k.arc(s, flip));
    const QPointF a = fromDoc(k.toDoc.map(point(p))), b = fromDoc(k.toDoc.map(point(p) + point(t)));
    const double n = std::hypot(b.x() - a.x(), b.y() - a.y());
    const QPointF dir = n > 1e-9 ? (b - a) / n : QPointF(1, 0);
    return {a, flip ? -dir : dir};
}

std::optional<img::TextPathGrab> CanvasWidget::textPathGrabAt(const TextPathMarks& k, QPointF pos, bool* either) const
{
    using Grab = img::TextPathGrab;
    if (either) *either = false;
    const auto [start, tangent] = textPathPoint(k, k.range.start, k.range.flip);
    const QPointF end = textPathPoint(k, k.range.end, k.range.flip).first;
    const double ds = QLineF(start, pos).length(), de = QLineF(end, pos).length();
    if (std::min(ds, de) <= kMarkReach) {
        if (QLineF(start, end).length() >= kCoincident) return ds < de ? Grab::Start : Grab::End;
        // Repères l'un sur l'autre : sur un tour entier, le début devant, la fin derrière, le texte entre les deux ;
        // sinon le premier mouvement choisit
        const bool lap = k.track.closed() && k.range.end - k.range.start >= k.track.length() - 1e-3;
        const double along = QPointF::dotProduct(pos - start, tangent);
        if (lap) return along > kLapCenter ? Grab::Start : along < -kLapCenter ? Grab::End : Grab::Body;
        if (either) *either = true;
        return Grab::End;
    }
    const img::TextContent& t = *session_->doc().layer(k.layer).text;
    const auto info = layoutText(t);
    for (const QPolygonF& q : textRangeShapes(*info, 0, static_cast<int>(info->text.size())))
        if (k.toDoc.map(q).containsPoint(toDoc(pos), Qt::WindingFill)) return Grab::Body;
    return std::nullopt;
}

bool CanvasWidget::textPathPress(QPointF pos, Qt::KeyboardModifiers mods)
{
    textPathHeld_.reset();
    if (mods & Qt::ControlModifier) return false;
    auto marks = textPathMarks();
    if (!marks || marks->locked) return false;
    bool either = false;
    const auto grab = textPathGrabAt(*marks, pos, &either);
    if (!grab) return false;
    // Un point du tracé ou sa tangente, hors des repères : la Sélection directe le déplace (PhotoCraft #9114)
    if (*grab == img::TextPathGrab::Body && tools_->tool == Tool::DirectSelection && session_->editsTypePath())
        if (const int part = pathHit(pos, true).part; part >= 0 && part <= 2) return false;
    const QPointF q = marks->fromDoc.map(toDoc(pos));
    const bool flip = marks->range.flip;
    // Près d'un repère, la branche du tracé où il se trouve
    const double mark = marks->arc(*grab == img::TextPathGrab::Start ? marks->range.start : marks->range.end, flip);
    const double on = *grab == img::TextPathGrab::Body ? marks->track.project({q.x(), q.y()}) : marks->track.project({q.x(), q.y()}, mark);
    const double arc = marks->arc(on, flip);
    TextPathDrag d{std::move(*marks), *grab, either, arc, 0, true, false, false, pos};
    d.side = textPathAcross(d.marks, d.previous, pos) >= 0;
    textPathDrag_ = std::move(d);
    drag_ = Drag::TextPath;
    textPathHeld_ = {session_->doc().layer(textPathDrag_->marks.layer).uid, *grab};
    return true;
}

// Les repères montrés, si l'un d'eux est pris sur leur calque, où qu'il soit à présent dans la pile
std::optional<CanvasWidget::TextPathMarks> CanvasWidget::heldTextPath() const
{
    if (!textPathHeld_) return std::nullopt;
    auto k = textPathMarks();
    if (!k || k->locked || session_->doc().layer(k->layer).uid != textPathHeld_->first) return std::nullopt;
    return k;
}

// Un repère pris : Tab passe au suivant (début, fin, texte), Maj + Tab au précédent, Échap le lâche et rend Tab aux panneaux.
// Rien de pris, la touche garde son rôle
bool CanvasWidget::textPathStep(const QKeyEvent* e, bool apply)
{
    const bool back = e->key() == Qt::Key_Backtab || (e->key() == Qt::Key_Tab && (e->modifiers() & Qt::ShiftModifier));
    if (e->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) return false;
    if ((!back && e->key() != Qt::Key_Tab && e->key() != Qt::Key_Escape) || drag_ != Drag::None || !heldTextPath()) return false;
    if (!apply) return true;
    if (e->key() == Qt::Key_Escape) textPathHeld_.reset();
    else textPathHeld_->second = static_cast<img::TextPathGrab>((static_cast<int>(textPathHeld_->second) + (back ? 2 : 1)) % 3);
    update();
    return true;
}

// Flèches : le repère pris en dernier avance d'une unité le long du tracé, de dix avec Maj ; le texte emmène ses deux repères
// (craft-libs path_text.rs, run_keys). La flèche va du côté où elle pointe à l'écran, et une flèche en travers ne fait rien
bool CanvasWidget::textPathNudge(const QKeyEvent* e, bool apply)
{
    if (!textPathHeld_ || drag_ != Drag::None || !componentArrow(e)) return false;
    const auto k = heldTextPath();
    if (!k) return false;
    if (!apply) return true;
    const img::TextPathGrab grab = textPathHeld_->second;
    const double along = QPointF::dotProduct(arrowDelta(e), textPathPoint(*k, grab == img::TextPathGrab::End ? k->range.end : k->range.start, k->range.flip).second);
    if (std::abs(along) < 1e-9) return true;
    img::TextContent t = *session_->doc().layer(k->layer).text;
    const double step = (e->modifiers() & Qt::ShiftModifier) ? 10 : 1;
    const img::TextPathRange range = img::movedTextPathRange(k->range, grab, std::copysign(step, along), img::textPathAnchor(t), k->track.length(), k->track.closed());
    if (range == k->range) return true;
    img::setTextPathRange(t, range);
    session_->setLayerText(k->layer, t);
    session_->commitText(tr("Placer le texte sur le tracé"));
    update();
    return true;
}

double CanvasWidget::textPathAcross(const TextPathMarks& k, double arc, QPointF pos) const
{
    const auto [at, dir] = textPathPoint(k, arc, k.range.flip);
    const QPointF off = pos - at;
    return dir.x() * off.y() - dir.y() * off.x();
}

void CanvasWidget::textPathMove(QPointF pos)
{
    if (!textPathDrag_) return;
    TextPathDrag& d = *textPathDrag_;
    if (!d.moved && QLineF(d.press, pos).length() < 3) return;
    const TextPathMarks& k = d.marks;
    const double length = k.track.length();
    const QPointF q = k.fromDoc.map(toDoc(pos));
    const double arc = k.arc(k.track.project({q.x(), q.y()}, k.arc(d.previous, k.range.flip)), k.range.flip);
    if (const double across = textPathAcross(k, arc, pos); std::abs(across) > kFlipDistance) d.flipped = (across >= 0) != d.side;
    double by = arc - d.previous;
    if (k.track.closed()) by -= length * std::round(by / length); // par le plus court
    d.by += by;
    d.previous = arc;
    if (d.either && d.by != 0) {
        d.grab = d.by < 0 ? img::TextPathGrab::Start : img::TextPathGrab::End;
        d.either = false;
        if (textPathHeld_) textPathHeld_->second = d.grab;
    }
    img::TextContent t = *session_->doc().layer(k.layer).text;
    img::TextPathRange range = img::movedTextPathRange(k.range, d.grab, d.by, img::textPathAnchor(t), length, k.track.closed());
    if (d.flipped) range = img::mirroredTextPathRange(range, length, k.track.closed());
    img::setTextPathRange(t, range);
    if (!d.moved && range == k.range) return;
    d.moved = true;
    if (t == *session_->doc().layer(k.layer).text) return;
    session_->setLayerText(k.layer, t);
    update();
}

void CanvasWidget::textPathRelease()
{
    const auto d = std::exchange(textPathDrag_, std::nullopt);
    drag_ = Drag::None;
    update();
    if (!d || !d->moved) return; // un clic ne change rien
    if (img::textPathRange(*session_->doc().layer(d->marks.layer).text) == d->marks.range) return session_->cancelText();
    session_->commitText(tr("Placer le texte sur le tracé"));
}

void CanvasWidget::textPathCancel()
{
    if (!textPathDrag_) return;
    const bool moved = std::exchange(textPathDrag_, std::nullopt)->moved;
    if (drag_ == Drag::TextPath) drag_ = Drag::None;
    if (moved) session_->cancelText();
    update();
}

// Le tracé ou la forme du texte en cours, ou du calque de texte actif avec une Sélection de tracé, et ses repères
void CanvasWidget::paintTextPath(QPainter& p)
{
    const auto marks = textPathMarks();
    const img::TextContent* t = text_ ? &text_->t : marks ? session_->doc().layer(marks->layer).text.get() : nullptr;
    if (!t || !t->shape) return;
    syncTextMarks();
    const bool line = t->inArea() || !text_ || !text_->marks; // cachée par Extras pendant la saisie ; le contour d'une zone reste
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setBrush(Qt::NoBrush);
    QPen pen(theme::pathColor(tools_->pathColor), t->inArea() ? 1 : std::clamp(tools_->pathThickness, 0.5, 8.0));
    if (t->inArea()) pen.setStyle(Qt::DashLine);
    p.setPen(pen);
    const QTransform m = matrixOf(*t);
    if (line) for (const img::Subpath& s : t->shape->path.subpaths) {
        QPolygonF poly;
        for (const img::PathPoint& q : img::flatten(s, 0.25 / std::max(zoom_ * t->shownScale(), 0.01))) poly << fromDoc(m.map(point(q)));
        if (s.closed) p.drawPolygon(poly);
        else p.drawPolyline(poly);
    }
    if (marks) {
        // Une croix au début, un rond à la fin, avec un plus quand le texte ne tient pas
        const QPointF a = textPathPoint(*marks, marks->range.start, marks->range.flip).first, b = textPathPoint(*marks, marks->range.end, marks->range.flip).first;
        QPainterPath cross;
        for (const QPointF& v : {QPointF(3.5, 3.5), QPointF(3.5, -3.5)}) cross.moveTo(a - v), cross.lineTo(a + v);
        p.strokePath(cross, QPen(QColor(255, 255, 255, 220), 3.5));
        p.strokePath(cross, QPen(Qt::black, 1.5));
        p.setPen(QPen(Qt::black, 1));
        p.setBrush(Qt::white);
        p.drawEllipse(b, 4, 4);
        if (pathHidesText(*layoutText(*t))) {
            p.drawLine(b - QPointF(2.5, 0), b + QPointF(2.5, 0));
            p.drawLine(b - QPointF(0, 2.5), b + QPointF(0, 2.5));
        }
        // Le repère que les flèches déplacent est cerclé ; le texte, les deux
        if (heldTextPath()) {
            p.setBrush(Qt::NoBrush);
            for (const auto& [at, mine] : {std::pair(a, img::TextPathGrab::Start), std::pair(b, img::TextPathGrab::End)}) {
                if (textPathHeld_->second != mine && textPathHeld_->second != img::TextPathGrab::Body) continue;
                p.setPen(QPen(QColor(255, 255, 255, 220), 3.5));
                p.drawEllipse(at, 7, 7);
                p.setPen(QPen(theme::pathColor(tools_->pathColor), 1.5));
                p.drawEllipse(at, 7, 7);
            }
        }
    }
    p.restore();
}

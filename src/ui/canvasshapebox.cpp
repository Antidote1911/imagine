// Cadre et pastilles de rayon des formes choisies, sur l'image (PhotoCraft crates/ui-egui/src/tools/shape_controls.rs) :
// avec la Sélection de tracé ou un outil de forme, le cadre des calques de forme sélectionnés les met à l'échelle en un
// seul état ; une pastille dans chaque coin d'un rectangle, d'un polygone, d'une étoile ou d'un triangle règle le rayon.
#include "canvaswidget.h"

#include "session.h"
#include "theme.h"
#include "core/liveshape.h"
#include "core/path.h"

#include <QLocale>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace {

constexpr double kReach = 8;     // portée d'une poignée ou d'une pastille, en pixels d'écran
constexpr double kSideBand = 11; // portée d'un côté, en dehors du cadre
constexpr double kInset = 10;    // retrait minimal d'une pastille
constexpr double kMinSide = 30;  // côté le plus court qui montre des pastilles
constexpr double kMinScale = 0.01, kMaxScale = 100;
constexpr int kSides = 8;        // les parties 0 à 7 sont les poignées du cadre, les deux suivantes les côtés gauche et droit d'un trait
constexpr int kCorners = 10;     // puis les pastilles

} // namespace

// Un outil de forme qui peint dans une couche alpha ou le mode Masque : les poignées du calque de forme ne sont ni montrées ni
// prises (PhotoCraft #33437)
bool CanvasWidget::shapePaintsChannel() const
{
    return ToolState::shapeTool(tools_->tool) && tools_->shape.mode != ToolState::ShapeMode::Path && session_->alphaTarget() >= 0;
}

bool CanvasWidget::shapeCornersShown() const
{
    if (shapePaintsChannel()) return false;
    if (tools_->tool == Tool::PathSelection && shapePutAway()) return false; // partis avec le tracé désélectionné (PhotoCraft #27735)
    if (isTransforming() || isPuppetWarping() || isPerspectiveWarping() || editBox_) return false;
    switch (tools_->tool) {
    case Tool::PathSelection:
    case Tool::Rectangle:
    case Tool::Triangle:
    case Tool::Polygon:
    case Tool::Star: return true;
    case Tool::Move: return tools_->move.transformControls;
    default: return false;
    }
}

// L'Ellipse en mode Tracé : le dernier composant du tracé de travail, si c'est une ellipse droite. Un tracé ne garde pas de forme
// dynamique : son contour le dit, après une annulation aussi (PhotoCraft #34025)
std::optional<CanvasWidget::ShapeBox> CanvasWidget::workEllipse() const
{
    if (tools_->tool != Tool::EllipseShape || tools_->shape.mode != ToolState::ShapeMode::Path) return std::nullopt;
    const int at = session_->targetPath();
    if (at < 0 || !session_->paths()[static_cast<size_t>(at)].work) return std::nullopt;
    const img::Path& path = session_->paths()[static_cast<size_t>(at)].path;
    if (path.subpaths.empty()) return std::nullopt;
    const size_t last = path.subpaths.size() - 1;
    const img::Subpath& s = path.subpaths[last];
    if (!s.closed || (last > 0 && s.op == img::PathOp::Join)) return std::nullopt; // un trou, ou une partie du composant d'avant
    const auto b = img::Path{{s}}.controlBounds();
    if (!b) return std::nullopt;
    const auto [x0, y0, x1, y1] = *b;
    if (!(x1 > x0 && y1 > y0)) return std::nullopt;
    const img::Path round = ToolState::shapePath(Tool::EllipseShape, {}, x0, y0, x1 - x0, y1 - y0);
    if (round.subpaths.size() != 1 || round.subpaths.front().knots.size() != s.knots.size()) return std::nullopt;
    const double reach = std::max(std::max(x1 - x0, y1 - y0) * 1e-4, 0.01); // un fichier arrondit les points
    const auto near = [reach](const img::PathPoint& a, const img::PathPoint& c) { return std::abs(a.x - c.x) < reach && std::abs(a.y - c.y) < reach; };
    if (!std::ranges::equal(s.knots, round.subpaths.front().knots, [&](const img::Knot& a, const img::Knot& c) { return near(a.anchor, c.anchor) && near(a.in, c.in) && near(a.out, c.out); }))
        return std::nullopt;
    ShapeBox box;
    box.first = last;
    box.path = at;
    box.bounds = QRectF(QPointF(x0, y0), QPointF(x1, y1));
    return box;
}

// Sur un calque masqué ou tout verrouillé, par lui-même ou par ses groupes, un outil de forme trace par-dessus les poignées.
// Sélection de tracé et Déplacement les gardent (PhotoCraft #33963)
bool CanvasWidget::shapeDrawsOver(int layer) const
{
    if (tools_->tool == Tool::PathSelection || tools_->tool == Tool::Move) return false;
    const img::Document& doc = session_->doc();
    return !doc.shown(layer) || (doc.layer(layer).allLocks() & img::LockAll);
}

std::optional<CanvasWidget::ShapeBox> CanvasWidget::shapeBox() const
{
    if (isTransforming() || isPuppetWarping() || isPerspectiveWarping() || editBox_ || !showTargetPath_) return std::nullopt;
    if (tools_->tool != Tool::PathSelection && !ToolState::shapeTool(tools_->tool)) return std::nullopt;
    if (shapePaintsChannel() || (tools_->tool == Tool::PathSelection && shapePutAway())) return std::nullopt;
    if (auto work = workEllipse()) return work;
    const img::Document& doc = session_->doc();
    ShapeBox box;
    for (int i = 0; i < doc.layerCount(); ++i) {
        if (!doc.isSelected(i)) continue;
        const img::Layer& l = doc.layer(i);
        if (!l.shape || !l.vmask || shapeDrawsOver(i)) return std::nullopt;
        const auto& subpaths = l.vmask->path.subpaths;
        const bool part = ToolState::shapeTool(tools_->tool) && l.uid == addedComponent_.layer && addedComponent_.end == subpaths.size() && doc.selectedLayers().size() <= 1;
        if (part) box.first = addedComponent_.first;
        const auto b = part ? img::Path{{subpaths.begin() + static_cast<std::ptrdiff_t>(box.first), subpaths.end()}}.controlBounds() : l.vmask->path.controlBounds();
        if (!b) return std::nullopt;
        const auto [x0, y0, x1, y1] = *b;
        if (box.layers.empty()) box.bounds = QRectF(QPointF(x0, y0), QPointF(x1, y1));
        else
            box.bounds = QRectF(QPointF(std::min(box.bounds.left(), x0), std::min(box.bounds.top(), y0)),
                                QPointF(std::max(box.bounds.right(), x1), std::max(box.bounds.bottom(), y1)));
        box.layers.push_back(i);
    }
    if (box.layers.empty()) return std::nullopt;
    const img::Layer& only = doc.layer(box.layers.front());
    // Forme personnalisée : seulement la forme que cet outil vient de placer (#13472)
    if (tools_->tool == Tool::CustomShape && (box.layers.size() != 1 || only.uid != placedCustomShape_)) return std::nullopt;
    // Trait dynamique, seul choisi, avec l'outil Trait : ses extrémités et son milieu à la place du cadre
    if (const img::LiveShape* live = box.layers.size() == 1 ? img::liveShape(*only.vmask) : nullptr;
        live && tools_->tool == Tool::Line && live->kind == img::LiveShape::Kind::Line && img::lineFrameSize(*live))
        box.line = *live;
    const double w = box.bounds.width(), h = box.bounds.height();
    if (box.line ? !(w > 0 || h > 0) : !(w > 0 && h > 0)) return std::nullopt;
    return box;
}

// La poignée que représente une extrémité du trait : le coin vers lequel elle pointe, ou le côté d'un trait droit
int CanvasWidget::lineEndPart(const std::array<double, 2>& end, const std::array<double, 2>& other)
{
    const double dx = end[0] - other[0], dy = end[1] - other[1];
    if (dx < 0) return dy < 0 ? 0 : dy > 0 ? 6 : 7;
    if (dx > 0) return dy < 0 ? 2 : dy > 0 ? 4 : 3;
    return dy < 0 ? 1 : 5;
}

std::vector<CanvasWidget::CornerWidget> CanvasWidget::cornerWidgets(bool all) const
{
    std::vector<CornerWidget> out;
    if (!shapeCornersShown()) return out;
    const img::Document& doc = session_->doc();
    for (int i = doc.layerCount() - 1; i >= 0; --i) { // la forme du dessus d'abord
        const img::Layer& l = doc.layer(i);
        if (!doc.isSelected(i) || !l.shape || !l.vmask || (!all && shapeDrawsOver(i))) continue;
        const img::LiveShape* live = img::liveShape(*l.vmask);
        const auto set = live ? img::shapeCorners(*live) : std::nullopt;
        if (!set) continue;
        for (size_t c = 0; c < set->corners.size(); ++c) {
            const img::ShapeCorner& k = set->corners[c];
            const img::PathPoint step = k.step();
            const double len = std::hypot(step.x, step.y), most = k.maxRadius();
            const auto at = [&](img::PathPoint p) { return fromDoc(QPointF(p.x, p.y)); };
            if (len <= 0 || QLineF(at(k.vertex), at(k.prev)).length() < kMinSide || QLineF(at(k.vertex), at(k.next)).length() < kMinSide) continue;
            const double r = std::min(std::max(k.radius, kInset / zoom_ * std::sqrt(2.0) / len), most);
            out.push_back({i, static_cast<int>(c), at({k.vertex.x + step.x * r, k.vertex.y + step.y * r}), {step.x, step.y},
                           std::clamp(k.radius, 0.0, most)});
        }
    }
    return out;
}

// Hors de toute forme ; avec un rectangle dynamique actif, aussi sur une autre forme et sur une de ses pastilles de rayon
bool CanvasWidget::rectangleMenuAt(QPointF docPos) const
{
    const int picked = shapeLayerAt(docPos);
    const img::Document& doc = session_->doc();
    const img::Layer* l = doc.activeLayer();
    const img::LiveShape* live = l && l->shape && l->vmask ? img::liveShape(*l->vmask) : nullptr;
    if (!live || live->kind != img::LiveShape::Kind::Rect) return picked < 0;
    const auto [x, y, w, h] = live->rect;
    const bool inside = QRectF(x, y, w, h).contains(docPos);
    if (picked < 0 && !inside) return true;
    for (const CornerWidget& c : cornerWidgets(true)) // le menu demande où elles seraient
        if (c.layer == doc.active() && QLineF(fromDoc(docPos), c.at).length() <= kReach) return true;
    return !inside && picked != doc.active();
}

int CanvasWidget::shapeBoxPartAt(QPointF pos) const
{
    // Les pastilles l'emportent sur le cadre
    int best = -1;
    double near = kReach;
    const auto consider = [&](int part, QPointF at) {
        const double d = QLineF(pos, at).length();
        if (d <= near && (best < 0 || d < near)) near = d, best = part;
    };
    const auto widgets = cornerWidgets();
    for (size_t i = 0; i < widgets.size(); ++i) consider(kCorners + static_cast<int>(i), widgets[i].at);
    if (best >= 0) return best;
    const auto box = shapeBox();
    if (!box) return -1;
    if (box->line) {
        const auto& [from, to] = std::pair{box->line->from, box->line->to};
        consider(lineEndPart(from, to), fromDoc(QPointF(from[0], from[1])));
        consider(lineEndPart(to, from), fromDoc(QPointF(to[0], to[1])));
        if (const auto sides = img::lineSides(*box->line))
            for (size_t k = 0; k < 2; ++k) consider(kSides + int(k), fromDoc(QPointF((*sides)[k][0], (*sides)[k][1])));
        return best;
    }
    for (int i = 0; i < 8; ++i) consider(i, fromDoc(boxHandle(box->bounds, i)));
    if (best >= 0) return best;
    // Les côtés, en dehors du cadre ; près d'un coin, le côté est à lui
    const QRectF r = QRectF(fromDoc(box->bounds.topLeft()), fromDoc(box->bounds.bottomRight())).normalized();
    if (r.contains(pos) || !r.adjusted(-kSideBand, -kSideBand, kSideBand, kSideBand).contains(pos)) return -1;
    const auto third = [](double v, double lo, double hi) {
        const double share = std::min(kSideBand, (hi - lo) / 4);
        return v < lo + share ? 0 : v > hi - share ? 2 : 1;
    };
    static constexpr int parts[3][3] = {{0, 1, 2}, {7, -1, 3}, {6, 5, 4}};
    return parts[third(pos.y(), r.top(), r.bottom())][third(pos.x(), r.left(), r.right())];
}

bool CanvasWidget::shapeBoxPress(QPointF pos, Qt::KeyboardModifiers mods)
{
    if (mods & Qt::ControlModifier) return false;
    const int part = shapeBoxPartAt(pos);
    if (part < 0) return false;
    shapeDrag_ = {};
    shapeDrag_.part = part;
    shapeDrag_.press = toDoc(pos);
    shapeDrag_.screen = pos;
    const img::Document& doc = session_->doc();
    if (part >= kCorners) {
        shapeDrag_.grabbed = cornerWidgets()[static_cast<size_t>(part - kCorners)];
        for (int i = 0; i < doc.layerCount(); ++i)
            if (const img::Layer& l = doc.layer(i); doc.isSelected(i) && l.shape && l.vmask)
                if (const img::LiveShape* live = img::liveShape(*l.vmask); live && img::shapeCorners(*live)) shapeDrag_.shapes.push_back({i, *live, *live});
    } else {
        shapeDrag_.box = *shapeBox();
        if (shapeDrag_.box.line) snapSkipLayer_ = shapeDrag_.box.layers.front(); // le trait ne s'aimante pas à lui-même
    }
    drag_ = Drag::ShapeBox;
    return true;
}

void CanvasWidget::shapeBoxDrag(QPointF pos, Qt::KeyboardModifiers mods)
{
    ShapeBoxDrag& d = shapeDrag_;
    if (!d.moved && QLineF(d.screen, pos).length() < 3) return;
    d.moved = true;
    const QPointF at = toDoc(pos);
    const bool alt = mods & Qt::AltModifier;
    if (d.part >= kCorners) {
        // Rayon à l'appui plus le trajet projeté sur la bissectrice ; Alt : ce coin seul, pour un rectangle
        const QPointF by = at - d.press, step = d.grabbed.step;
        const double len2 = std::max(QPointF::dotProduct(step, step), 1e-12);
        const double radius = std::max(0.0, d.grabbed.radius + QPointF::dotProduct(by, step) / len2);
        d.radius = radius;
        for (auto& shape : d.shapes) {
            shape.now = shape.was;
            const auto set = img::shapeCorners(shape.was);
            if (!set->individual) {
                shape.now.cornerRadius = img::sharedCornerRadius(shape.was, radius);
                continue;
            }
            for (size_t c = 0; c < 4; ++c)
                if (!alt || static_cast<int>(c) == d.grabbed.corner) shape.now.radii[c] = std::min(radius, set->corners[c].maxRadius());
        }
        update();
        return;
    }
    if (d.box.line) { // une extrémité ne change que la longueur du trait, un côté que son épaisseur ; Alt garde son milieu ou son axe
        const img::LiveShape& line = *d.box.line; // (PhotoCraft #33235, #33981)
        const bool side = d.part >= kSides, end = d.part == lineEndPart(line.to, line.from);
        const auto held = side ? (*img::lineSides(line))[static_cast<size_t>(d.part - kSides)] : end ? line.to : line.from;
        const QPointF start(line.from[0], line.from[1]), along = QPointF(line.to[0], line.to[1]) - start;
        const QPointF from = side ? start + along / 2 : start, axis = side ? QPointF(-along.y(), along.x()) : along;
        const QPointF to = QPointF(held[0], held[1]) + (at - d.press);
        QPointF on = from + axis * (QPointF::dotProduct(to - from, axis) / QPointF::dotProduct(axis, axis));
        if (extras_.snap && !(mods & Qt::ControlModifier)) { // là où le trait croise un repère proche
            std::optional<QPointF> best;
            for (const bool vertical : {true, false}) {
                const double step = vertical ? axis.x() : axis.y(), here = vertical ? on.x() : on.y();
                const auto t = std::abs(step) > 1e-9 ? snapValue(here, vertical, SnapAll) : std::nullopt;
                if (!t) continue;
                const QPointF crossing = on + axis * ((*t - here) / step);
                const double away = QLineF(on, crossing).length();
                if (away * zoom_ <= kReach && (!best || away < QLineF(on, *best).length())) best = crossing;
            }
            on = best.value_or(on);
        }
        if (side) {
            const auto dragged = img::lineSideDragged(line, d.part == kSides + 1, {on.x(), on.y()}, alt);
            d.line = dragged ? std::optional(dragged->line) : std::nullopt;
            d.turned = dragged && dragged->turned;
        } else {
            d.line = img::lineEndDragged(line, end, {on.x(), on.y()}, alt);
        }
        update();
        return;
    }
    // Un côté étire son axe ; Alt : autour du centre. Le coin d'un seul calque de forme suit le pointeur, Maj garde les
    // proportions (PhotoCraft #33299) ; celui de plusieurs calques les garde toujours, le long de sa diagonale
    const QRectF& b = d.box.bounds;
    const QPointF h = boxHandle(b, d.part), a = alt ? b.center() : boxHandle(b, (d.part + 4) % 8), v = h - a;
    const bool snaps = extras_.snap && !(mods & Qt::ControlModifier);
    double sx = 1, sy = 1;
    if (d.part % 2 == 0 && (d.box.layers.size() == 1 || d.box.path >= 0) && !(mods & Qt::ShiftModifier)) {
        const QPointF to = h + (at - d.press);
        const auto stretch = [&](double from, double span, double value, bool vertical) {
            if (std::abs(span) < 1e-9) return 1.0;
            if (const auto t = snaps ? snapValue(value, vertical, SnapAll) : std::nullopt) value = *t;
            return std::clamp((value - from) / span, kMinScale, kMaxScale);
        };
        sx = stretch(a.x(), v.x(), to.x(), true);
        sy = stretch(a.y(), v.y(), to.y(), false);
    } else if (d.part % 2 == 0) {
        const double len2 = QPointF::dotProduct(v, v);
        double k = len2 > 1e-12 ? QPointF::dotProduct(h + (at - d.press) - a, v) / len2 : 1;
        if (snaps) {
            std::optional<double> pull, snapped;
            for (const bool vertical : {true, false}) {
                const double from = vertical ? a.x() : a.y(), span = vertical ? v.x() : v.y();
                if (std::abs(span) < 1e-9) continue;
                if (const auto t = snapValue(from + span * k, vertical, SnapAll); t && (!pull || std::abs(*t - from - span * k) < *pull))
                    pull = std::abs(*t - from - span * k), snapped = (*t - from) / span;
            }
            if (snapped) k = *snapped;
        }
        sx = sy = std::clamp(k, kMinScale, kMaxScale);
    } else {
        const bool horizontal = d.part == 3 || d.part == 7;
        const double from = horizontal ? a.x() : a.y(), span = horizontal ? v.x() : v.y();
        double to = horizontal ? at.x() : at.y();
        if (const auto t = snaps ? snapValue(to, horizontal, SnapAll) : std::nullopt) to = *t;
        (horizontal ? sx : sy) = std::abs(span) > 1e-9 ? std::clamp((to - from) / span, kMinScale, kMaxScale) : 1;
    }
    d.map = {sx, 0, 0, sy, a.x() * (1 - sx), a.y() * (1 - sy)};
    update();
}

void CanvasWidget::shapeBoxRelease()
{
    const ShapeBoxDrag d = std::exchange(shapeDrag_, {});
    drag_ = Drag::None;
    snapSkipLayer_ = -1;
    update();
    if (!d.moved) return; // un clic ne change rien
    if (d.part >= kCorners) {
        std::vector<std::pair<int, img::LiveShape>> edits;
        for (const auto& s : d.shapes)
            if (!(s.now == s.was)) edits.emplace_back(s.layer, s.now);
        if (!session_->editShapeCorners(edits)) emit message(tr("Impossible de modifier la forme : un calque est verrouillé."));
    } else if (d.box.line) {
        if (d.line && !session_->dragLine(d.box.layers.front(), *d.line, d.turned)) emit message(tr("Impossible de transformer le tracé : un calque est verrouillé."));
    } else if (std::abs(d.map.a - 1) > 1e-9 || std::abs(d.map.d - 1) > 1e-9) {
        if (d.box.path >= 0) {
            img::Path* path = session_->pathAt(d.box.path);
            if (!path || d.box.first >= path->subpaths.size()) return;
            img::Path one{{path->subpaths[d.box.first]}};
            img::mapPath(one, [&](double x, double y) { return std::pair{d.map.a * x + d.map.tx, d.map.d * y + d.map.ty}; });
            path->subpaths[d.box.first] = std::move(one.subpaths.front());
            session_->pathEdited(tr("Transformer le tracé"));
            return;
        }
        if (!session_->scaleShapes(d.box.layers, d.map, d.box.first)) emit message(tr("Impossible de transformer le tracé : un calque est verrouillé."));
    }
}

void CanvasWidget::shapeBoxCancel()
{
    if (drag_ != Drag::ShapeBox) return;
    shapeDrag_ = {};
    snapSkipLayer_ = -1;
    drag_ = Drag::None;
    update();
}

std::optional<QCursor> CanvasWidget::shapeBoxCursor(QPointF pos) const
{
    const int part = drag_ == Drag::ShapeBox ? shapeDrag_.part : shapeBoxPartAt(pos);
    if (part < 0) return std::nullopt;
    if (part >= kCorners) return QCursor(Qt::ArrowCursor);
    if (part >= kSides) { // en travers du trait
        const auto box = drag_ == Drag::ShapeBox ? shapeDrag_.box : shapeBox().value_or(ShapeBox());
        if (!box.line) return std::nullopt;
        return QCursor(resizeShape({box.line->from[1] - box.line->to[1], box.line->to[0] - box.line->from[0]}));
    }
    return QCursor(resizeShape(handleDirection(part)));
}

void CanvasWidget::paintShapeBox(QPainter& p)
{
    if (objectControlsHidden_) return;
    const auto box = shapeBox();
    const auto widgets = cornerWidgets();
    if (!box && widgets.empty()) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    const QColor blue(0, 120, 215);
    const auto pt = [&](double x, double y) { return fromDoc(QPointF(x, y)); };
    const auto handle = [&](QPointF at) {
        p.setPen(QPen(blue, 1));
        p.setBrush(Qt::white);
        p.drawRect(QRectF(at - QPointF(3.5, 3.5), QSizeF(7, 7)));
    };
    const auto widget = [&](QPointF at) {
        p.setPen(QPen(blue, 1));
        p.setBrush(Qt::white);
        p.drawEllipse(at, 4, 4);
        p.setPen(Qt::NoPen);
        p.setBrush(blue);
        p.drawEllipse(at, 2, 2);
    };
    const auto outline = [&](const img::Path& path) {
        p.setPen(QPen(theme::pathColor(tools_->pathColor), std::clamp(tools_->pathThickness, 0.5, 8.0)));
        p.setBrush(Qt::NoBrush);
        for (const img::Subpath& s : path.subpaths) {
            QPolygonF poly;
            for (const img::PathPoint& q : img::flatten(s, 0.25 / std::max(zoom_, 0.01))) poly << pt(q.x, q.y);
            if (s.closed) p.drawPolygon(poly);
            else p.drawPolyline(poly);
        }
    };
    const bool dragging = drag_ == Drag::ShapeBox && shapeDrag_.moved;
    if (box && box->line) {
        const img::LiveShape& s = *box->line;
        const QPointF from(s.from[0], s.from[1]), to(s.to[0], s.to[1]);
        if (s.arrows()) { // le cadre du trait et de ses pointes, dans l'axe du trait
            const QPointF u = (to - from) / QLineF(from, to).length(), n(-u.y(), u.x());
            double a0 = 0, a1 = QLineF(from, to).length(), b0 = 0, b1 = 0;
            for (const img::Subpath& sub : session_->doc().layer(box->layers.front()).vmask->path.subpaths)
                for (const img::Knot& k : sub.knots) {
                    const QPointF q = QPointF(k.anchor.x, k.anchor.y) - from;
                    const double a = QPointF::dotProduct(q, u), b = QPointF::dotProduct(q, n);
                    a0 = std::min(a0, a), a1 = std::max(a1, a), b0 = std::min(b0, b), b1 = std::max(b1, b);
                }
            const auto at = [&](double a, double b) { return fromDoc(from + u * a + n * b); };
            const QPolygonF frame{{at(a0, b0), at(a1, b0), at(a1, b1), at(a0, b1)}};
            p.setPen(QPen(blue, 1));
            p.setBrush(Qt::NoBrush);
            p.drawPolygon(frame);
        }
        if (const auto sides = img::lineSides(s))
            for (const auto& side : *sides) handle(fromDoc(QPointF(side[0], side[1])));
        handle(fromDoc(from));
        handle(fromDoc(to));
        widget(fromDoc((from + to) / 2));
    } else if (box) {
        QRectF b = box->bounds;
        if (dragging && shapeDrag_.part < kCorners) {
            const img::Affine& m = shapeDrag_.map;
            b = QRectF(QPointF(m.a * b.left() + m.tx, m.d * b.top() + m.ty), QPointF(m.a * b.right() + m.tx, m.d * b.bottom() + m.ty));
        }
        p.setPen(QPen(blue, 1));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(fromDoc(b.topLeft()), fromDoc(b.bottomRight())));
        if (box->path < 0 && (tools_->tool == Tool::EllipseShape || tools_->tool == Tool::Polygon)) { // repère du centre (#13314)
            const QPointF c = fromDoc(b.center());
            for (const auto& [color, width] : {std::pair{QColor(255, 255, 255, 180), 3.0}, std::pair{blue, 1.0}}) {
                p.setPen(QPen(color, width));
                p.drawEllipse(c, 4, 4);
                p.drawLine(c - QPointF(7, 0), c + QPointF(7, 0));
                p.drawLine(c - QPointF(0, 7), c + QPointF(0, 7));
            }
        }
        for (int i = 0; i < 8; ++i) handle(fromDoc(boxHandle(b, i)));
    }
    if (dragging) {
        if (shapeDrag_.part >= kCorners) {
            for (const auto& s : shapeDrag_.shapes)
                if (!(s.now == s.was)) outline(img::livePath(s.now));
        } else if (shapeDrag_.box.line) {
            if (shapeDrag_.line) outline(img::livePath(*shapeDrag_.line));
        } else {
            const img::Affine m = shapeDrag_.map;
            const auto scaled = [&](img::Path path) {
                path.subpaths.erase(path.subpaths.begin(), path.subpaths.begin() + static_cast<std::ptrdiff_t>(std::min(shapeDrag_.box.first, path.subpaths.size())));
                img::mapPath(path, [&](double x, double y) { return std::pair{m.a * x + m.tx, m.d * y + m.ty}; });
                outline(path);
            };
            for (int i : shapeDrag_.box.layers) scaled(session_->doc().layer(i).vmask->path);
            if (const img::Path* work = shapeDrag_.box.path >= 0 ? session_->pathAt(shapeDrag_.box.path) : nullptr) scaled(*work);
        }
    }
    for (const CornerWidget& w : widgets)
        if (!dragging || shapeDrag_.part >= kCorners) widget(w.at);
    if (dragging && shapeDrag_.part >= kCorners) { // le rayon, près du pointeur
        const QString text = tr("R : %1 px").arg(QLocale().toString(shapeDrag_.radius, 'f', 1));
        const QRectF r = p.fontMetrics().boundingRect(text).toRectF().adjusted(-5, -3, 5, 3);
        const QRectF at = r.translated(lastPos_ + QPointF(16, 24) - r.topLeft());
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(30, 30, 30, 220));
        p.drawRoundedRect(at, 3, 3);
        p.setPen(Qt::white);
        p.drawText(at, Qt::AlignCenter, text);
    }
    p.restore();
}

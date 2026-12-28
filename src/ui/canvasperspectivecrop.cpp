// Correction de perspective par recadrage, d'après le contrôle de PhotoCraft
// (draw/src/ui/crop/perspective_crop.rs). Les poignées restent à taille fixe dans la vue.
#include "canvaswidget.h"
#include "paintcursors.h"

#include "icons.h"
#include "session.h"

#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

std::optional<QSizeF> CanvasWidget::perspectiveInfoSize() const
{
    const img::Quad& q = drag_ != Drag::None && pquadPart_ >= 0 ? pquadStart_ : *pquad_;
    const QSize size = sizeOfPerspective(q);
    if (!img::convexQuadAnyWinding(q) || size.isEmpty()) return std::nullopt;
    return QSizeF(size);
}

QSize CanvasWidget::perspectiveSize() const { return pquad_ ? sizeOfPerspective(*pquad_) : QSize(); }

img::Quad::value_type CanvasWidget::perspectiveCenter() const
{
    return pplay_ && pplay_->center ? *pplay_->center : img::Quad::value_type{session_->doc().width() / 2.0, session_->doc().height() / 2.0};
}

void CanvasWidget::playPerspectiveCrop(const img::Quad& quad, const PerspectivePlayback& with)
{
    cancelCrop();
    pplay_ = with;
    pquad_ = quad;
    emit transformChanged();
    update();
}

QSize CanvasWidget::sizeOfPerspective(const img::Quad& quad) const
{
    // Champs L et H de la barre d'options ; vides, la taille vient de la perspective ; un seul garde les proportions
    const auto [fw, fh] = img::quadFreeSize(quad, perspectiveCenter());
    const CropSettings& size = tools_->perspective;
    const double ppi = size.fieldPpi() > 0 ? size.fieldPpi() : session_->doc().resolution; // une longueur vaut à la résolution tapée
    double w = size.width.pixels(ppi), h = size.height.pixels(ppi);
    if (w > 0 && h <= 0) h = w * fh / fw;
    else if (h > 0 && w <= 0) w = h * fw / fh;
    else if (w <= 0 && h <= 0) w = fw, h = fh;
    const auto px = [](double v) { return static_cast<int>(std::clamp(std::round(v), 1.0, 300000.0)); };
    return {px(w), px(h)};
}

namespace {
using Corners = std::array<QPointF, 4>;

Corners points(const img::Quad& q)
{
    Corners p;
    for (size_t i = 0; i < p.size(); ++i) p[i] = {q[i][0], q[i][1]};
    return p;
}

QPointF middle(const Corners& p, size_t i) { return (p[i % 4] + p[(i + 1) % 4]) / 2; }
double squared(QPointF p) { return QPointF::dotProduct(p, p); }

// Chercher le bord de la zone de travail à huit pixels d'écran, sur chacun des deux axes.
struct Snap {
    QSize size;
    QPointF reach;
    bool enabled;
    std::optional<double> edge(double v, double length, double radius) const
    {
        const double side = v <= length / 2 ? 0 : length;
        if (enabled && std::abs(v - side) <= radius) return side;
        return std::nullopt;
    }
    QPointF point(QPointF p) const
    {
        return {edge(p.x(), size.width(), reach.x()).value_or(p.x()), edge(p.y(), size.height(), reach.y()).value_or(p.y())};
    }
    // Le milieu reste sur sa trajectoire. Ignorer une intersection trop lointaine (côtés presque parallèles au bord).
    double fraction(QPointF mid, QPointF path, QPointF delta) const
    {
        const double free = QPointF::dotProduct(delta, path) / squared(path);
        if (!enabled) return free;
        double best = free, distance = std::numeric_limits<double>::infinity();
        const auto tryEdge = [&](std::optional<double> side, double start, double step) {
            if (!side || std::abs(step) <= 1e-9) return;
            const double t = (*side - start) / step;
            const QPointF adjust = (mid + path * t) - (mid + path * free);
            if (std::abs(adjust.x()) <= reach.x() && std::abs(adjust.y()) <= reach.y() && std::abs(t - free) < distance) {
                best = t;
                distance = std::abs(t - free);
            }
        };
        const QPointF raw = mid + delta;
        tryEdge(edge(raw.x(), size.width(), reach.x()), mid.x(), path.x());
        tryEdge(edge(raw.y(), size.height(), reach.y()), mid.y(), path.y());
        return best;
    }
};

// Les deux extrémités d'un côté avancent d'une même fraction sur les côtés adjacents.
// Maj garde les proportions autour du milieu opposé. Alt déplace le côté opposé en sens inverse.
Corners slide(Corners p, size_t a, QPointF delta, const Snap& snap, Qt::KeyboardModifiers mods)
{
    const size_t b = (a + 1) % 4, c = (a + 2) % 4, d = (a + 3) % 4;
    const QPointF mid = middle(p, a), anchor = middle(p, c), path = anchor - mid;
    const QPointF left = p[d] - p[a], right = p[c] - p[b];
    const bool scale = mods & Qt::ShiftModifier;
    if (squared(path) <= 1e-9 || (!scale && (squared(left) <= 1e-9 || squared(right) <= 1e-9))) {
        if (scale) return p;
        const QPointF by = snap.point(mid + delta) - mid;
        p[a] += by;
        p[b] += by;
        if (mods & Qt::AltModifier) p[c] -= by, p[d] -= by;
        return p;
    }
    const double t = snap.fraction(mid, path, delta);
    if (scale) {
        for (auto& point : p) point = anchor + (point - anchor) * (1 - t);
    } else {
        p[a] += left * t;
        p[b] += right * t;
        if (mods & Qt::AltModifier) p[d] -= left * t, p[c] -= right * t;
    }
    return p;
}
} // namespace

int CanvasWidget::perspectivePartAt(QPointF pos) const
{
    if (!pquad_) return -1;
    const auto p = points(*pquad_);
    // Priorité au coin le plus proche, même si une poignée de côté est à portée.
    for (bool edge : {false, true}) {
        int found = -1;
        double best = 8;
        for (size_t i = 0; i < p.size(); ++i) {
            const QPointF d = fromDoc(edge ? middle(p, i) : p[i]) - pos;
            const double distance = std::hypot(d.x() * viewStretch(), d.y());
            if (distance <= best) found = (edge ? PerspectiveEdge : 0) + static_cast<int>(i), best = distance;
        }
        if (found >= 0) return found;
    }
    QPolygonF poly;
    for (const auto& corner : p) poly << fromDoc(corner);
    return poly.containsPoint(pos, Qt::OddEvenFill) ? PerspectiveMove : PerspectiveTurn;
}

void CanvasWidget::perspectiveCursor(QPointF pos)
{
    const int part = perspectivePartAt(pos);
    if (part < 0) setCursor(paintcursors::crossWithIcon(QLatin1String(toolInfo(Tool::PerspectiveCrop).icon), devicePixelRatioF()));
    else if (part == PerspectiveMove) setCursor(Qt::SizeAllCursor);
    else if (part == PerspectiveTurn) setCursor(QCursor(icons::pixmap(QStringLiteral("rotate-cw"), 20, Qt::white), 10, 10));
    else {
        const auto p = points(*pquad_);
        const bool edge = part >= PerspectiveEdge;
        const size_t i = static_cast<size_t>(edge ? part - PerspectiveEdge : part);
        const QPointF d = edge ? middle(p, i) - middle(p, i + 2) : p[i] - p[(i + 2) % 4];
        const QPointF screen = viewRotation().map(d) - viewRotation().map(QPointF());
        static const Qt::CursorShape shapes[] = {Qt::SizeHorCursor, Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor};
        setCursor(shapes[(4 + static_cast<int>(std::lround(std::atan2(screen.y(), screen.x()) * 4 / std::numbers::pi))) % 4]);
    }
}

// Un cadre tiré commence sur les limites du document et le bord des plans de travail, jamais sur un repère, la grille, un centre
// ou la sélection ; un appui au-delà d'un coin, sur les deux axes, commence à ce coin. Un coin cliqué garde sa place.
QPointF CanvasWidget::perspectiveStart(QPointF press, Qt::KeyboardModifiers mods) const
{
    if (extras_.snap == mods.testFlag(Qt::ControlModifier)) return press;
    const QRectF doc(QPointF(), QSizeF(session_->docRect().size()));
    if (extras_.snapBounds && (press.x() < 0 || press.x() > doc.right()) && (press.y() < 0 || press.y() > doc.bottom()))
        return {std::clamp(press.x(), 0.0, doc.right()), std::clamp(press.y(), 0.0, doc.bottom())};
    std::vector<QRectF> frames;
    if (extras_.snapBounds) frames.push_back(doc);
    if (extras_.snapLayers)
        for (int i = 0; i < session_->doc().layerCount(); ++i)
            if (const img::Layer& l = session_->doc().layer(i); l.artboard && snapsTo(i))
                if (const auto r = snapObject(l)) frames.push_back(*r);
    const auto pull = [&](double v, bool vertical) {
        double best = 7 / zoom_, to = v;
        for (const QRectF& r : frames)
            for (const double t : {vertical ? r.left() : r.top(), vertical ? r.right() : r.bottom()})
                if (std::abs(t - v) <= best) best = std::abs(t - v), to = t;
        return to;
    };
    return {pull(press.x(), true), pull(press.y(), false)};
}

void CanvasWidget::dragPerspective(QPointF docPos, Qt::KeyboardModifiers mods)
{
    const Snap snap{session_->docRect().size(), {8 / (zoom_ * viewStretch()), 8 / zoom_},
                    extras_.snapBounds && extras_.snap != mods.testFlag(Qt::ControlModifier)};
    if (pquadPart_ >= 0 && pquad_) {
        const QPointF delta = docPos - pressDoc_;
        auto p = points(pquadStart_);
        if (pquadPart_ == PerspectiveMove) {
            for (auto& v : p) v += delta;
        } else if (pquadPart_ == PerspectiveTurn) {
            const QPointF mid = (middle(p, 0) + middle(p, 2)) / 2;
            const QPointF a = pressDoc_ - mid, b = docPos - mid;
            const double angle = std::atan2(b.y(), b.x()) - std::atan2(a.y(), a.x());
            const double c = std::cos(angle), s = std::sin(angle);
            for (auto& v : p) {
                const QPointF d = v - mid;
                v = mid + QPointF(c * d.x() - s * d.y(), s * d.x() + c * d.y());
            }
        } else if (pquadPart_ >= PerspectiveEdge) {
            p = slide(p, static_cast<size_t>(pquadPart_ - PerspectiveEdge), delta, snap, mods);
        } else {
            const size_t i = static_cast<size_t>(pquadPart_);
            QPointF target = snap.point(p[i] + delta);
            if (mods & Qt::ShiftModifier) {
                if (std::abs(delta.x()) >= std::abs(delta.y())) target.setY(p[i].y());
                else target.setX(p[i].x());
            }
            const auto eq = [](double a, double b) { return std::abs(a - b) < 1e-6; };
            if ((mods & Qt::AltModifier) && eq(p[0].y(), p[1].y()) && eq(p[1].x(), p[2].x()) && eq(p[2].y(), p[3].y()) && eq(p[3].x(), p[0].x())) {
                p[i ^ 1].setY(target.y());
                p[i ^ 3].setX(target.x());
            }
            p[i] = target;
        }
        for (size_t i = 0; i < p.size(); ++i) (*pquad_)[i] = {p[i].x(), p[i].y()};
    } else if (QLineF(fromDoc(pressDoc_), fromDoc(docPos)).length() >= 3 || pquadPart_ == -2) {
        const QPointF from = perspectiveStart(pressDoc_, mods), to = snap.point(docPos);
        // Maj : un carré du plus long côté ; Alt : depuis le centre ; sans surface, pas de cadre (craft-libs PerspectiveCropTool)
        QPointF d = to - from;
        if (mods & Qt::ShiftModifier) {
            const double side = std::max(std::abs(d.x()), std::abs(d.y()));
            d = {d.x() < 0 ? -side : side, d.y() < 0 ? -side : side};
        }
        const QPointF start = mods & Qt::AltModifier ? from - d : from, end = from + d;
        const double x0 = std::min(start.x(), end.x()), x1 = std::max(start.x(), end.x());
        const double y0 = std::min(start.y(), end.y()), y1 = std::max(start.y(), end.y());
        pquad_.reset();
        if (x1 > x0 && y1 > y0) pquad_ = img::Quad{{{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}};
        if (pquad_) pclicks_.clear(); // un glisser sans cadre garde les coins déjà cliqués
        pquadPart_ = -2; // cadre en cours de tracé (pas un clic)
    }
    update();
    emit transformChanged();
}

// Page suivante et Page précédente parcourent le cadre, ses coins et ses côtés.
bool CanvasWidget::perspectiveKey(QKeyEvent* e)
{
    if (!pquad_ || drag_ != Drag::None || (e->modifiers() & ~Qt::ShiftModifier)) return false;
    const int key = e->key();
    const bool page = key == Qt::Key_PageDown || key == Qt::Key_PageUp;
    if (!page && key != Qt::Key_Left && key != Qt::Key_Right && key != Qt::Key_Up && key != Qt::Key_Down) return false;
    if (e->type() != QEvent::KeyPress) return true;
    if (page) {
        constexpr std::array<int, 9> order{PerspectiveMove, 0, 1, 2, 3, 5, 6, 7, 8};
        const auto i = std::find(order.begin(), order.end(), pquadPicked_) - order.begin();
        pquadPicked_ = order[(static_cast<size_t>(i) + (key == Qt::Key_PageDown ? 1 : 8)) % order.size()];
    } else {
        const double step = e->modifiers() & Qt::ShiftModifier ? 10 : 1;
        const double dx = step * ((key == Qt::Key_Right) - (key == Qt::Key_Left));
        const double dy = step * ((key == Qt::Key_Down) - (key == Qt::Key_Up));
        for (int i = 0; i < 4; ++i) {
            const int edge = pquadPicked_ - PerspectiveEdge;
            if (pquadPicked_ == PerspectiveMove || i == pquadPicked_ || i == edge || (edge >= 0 && i == (edge + 1) % 4)) {
                auto& v = (*pquad_)[static_cast<size_t>(i)];
                v[0] += dx;
                v[1] += dy;
            }
        }
        emit transformChanged();
    }
    update();
    return true;
}

// Correction de perspective : extérieur assombri, grille de perspective, bord et huit poignées ; un
// quadrilatère qu'on ne peut pas appliquer est rouge
void CanvasWidget::paintPerspective(QPainter& p)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    // Deux coins cliqués : le pointeur fait les deux autres ; trois : le quatrième (PhotoCraft #11804)
    std::optional<img::Quad> next;
    if (!pquad_ && pclicks_.size() >= 2 && pclicks_.size() < 4 && (hover_ || drag_ == Drag::Perspective)) {
        const QPointF to = toDoc(lastPos_);
        next = img::Quad{};
        for (size_t i = 0; i < 4; ++i) {
            const QPointF c = i < pclicks_.size() ? pclicks_[i] : to;
            (*next)[i] = {c.x(), c.y()};
        }
    }
    if (!pquad_ && !next) {
        // Coins déjà cliqués
        p.setPen(QPen(Qt::white, 1));
        for (size_t i = 0; i < pclicks_.size(); ++i) {
            const QPointF c = fromDoc(pclicks_[i]);
            if (i > 0) p.drawLine(fromDoc(pclicks_[i - 1]), c);
            p.setBrush(Qt::white);
            p.drawRect(QRectF(c.x() - 3.5, c.y() - 3.5, 7, 7));
        }
        p.restore();
        return;
    }
    const img::Quad& q = pquad_ ? *pquad_ : *next;
    const bool triangle = next && pclicks_.size() == 2;
    const auto at = [&](double u, double v) {
        // Point (u, v) du carré unité, par l'homographie du quadrilatère
        if (triangle) {
            const double x = (q[0][0] + (q[1][0] - q[0][0]) * u) * (1 - v) + q[2][0] * v, y = (q[0][1] + (q[1][1] - q[0][1]) * u) * (1 - v) + q[2][1] * v;
            return fromDoc(QPointF(x, y));
        }
        if (const auto h = img::Homography::rectToQuad({0, 0, 1, 1}, q)) {
            const auto [x, y] = h->apply(u, v);
            return fromDoc(QPointF(x, y));
        }
        return fromDoc(QPointF(q[0][0] + (q[1][0] - q[0][0]) * u, q[0][1] + (q[3][1] - q[0][1]) * v));
    };
    QPolygonF poly;
    for (const auto& c : q) poly << fromDoc(QPointF(c[0], c[1]));
    const bool ok = triangle || img::convexQuadAnyWinding(q);
    QPainterPath shade;
    shade.addRect(rect());
    shade.addPolygon(poly);
    shade.setFillRule(Qt::OddEvenFill);
    p.fillPath(shade, QColor(0, 0, 0, 150));
    const QColor line = ok ? QColor(255, 255, 255) : QColor(230, 40, 40);
    if (ok && tools_->perspectiveGrid) {
        p.setPen(QPen(QColor(line.red(), line.green(), line.blue(), 110), 1));
        for (int i = 1; i < 10; ++i) {
            const double t = i / 10.0;
            p.drawLine(at(t, 0), at(t, 1));
            p.drawLine(at(0, t), at(1, t));
        }
    }
    p.setPen(QPen(line, 1));
    p.setBrush(Qt::NoBrush);
    p.drawPolygon(poly);
    p.setBrush(Qt::white);
    p.setPen(QPen(QColor(0, 0, 0, 160), 1));
    p.setRenderHint(QPainter::Antialiasing, false);
    const auto handle = [&](QPointF at, int part) {
        p.setBrush(pquadPicked_ == part ? QColor(74, 132, 255) : QColor(Qt::white));
        p.drawRect(QRectF(at.x() - 3.5, at.y() - 3.5, 7, 7));
    };
    if (next) {
        for (size_t i = 0; i < pclicks_.size(); ++i) handle(poly[static_cast<int>(i)], -1);
        p.restore();
        return;
    }
    for (int i = 0; i < 4; ++i) handle((poly[i] + poly[(i + 1) % 4]) / 2, PerspectiveEdge + i);
    for (int i = 0; i < 4; ++i) handle(poly[i], i);
    p.restore();
}

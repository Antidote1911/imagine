#include "vanishingdialog.h"

#include "icons.h"
#include "mainwindow_p.h"
#include "screenzoom.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSettings>
#include <QShortcut>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>

#include "core/layer.h"
#include "undokeys.h"
#include "windowplace.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace {
VanishingDialog* gCurrent = nullptr;
using P2 = std::array<double, 2>;

QPointF q(P2 p) { return {p[0], p[1]}; }
P2 p2(QPointF p) { return {p.x(), p.y()}; }

// Les coordonnées (0 à 1, exclues) des lignes de la grille le long de u (ou v) : des cases de size pixels au bord le
// plus proche, carrées dans les mesures réelles du plan (PhotoCraft draw.rs grid_steps)
std::vector<double> gridSteps(const img::VpPlane& plane, double lu, double lv, double size, bool alongU)
{
    const auto& c = plane.corners;
    const auto d = [](P2 a, P2 b) { return std::hypot(a[0] - b[0], a[1] - b[1]); };
    const double k = std::max({d(c[0], c[1]) / lu, d(c[3], c[2]) / lu, d(c[0], c[3]) / lv, d(c[1], c[2]) / lv});
    const double cell = std::max(size, 1.0) / k, len = alongU ? lu : lv;
    std::vector<double> out;
    if (!std::isfinite(cell) || cell <= 0 || !std::isfinite(len)) return out;
    const double step = cell / len;
    for (int j = 1; j < 200; ++j) {
        const double t = j * step;
        if (t >= 1 - 1e-9) break;
        out.push_back(t);
    }
    return out;
}

// Le bord e d'un quadrilatère : ses deux coins
std::pair<int, int> edgeCorners(int e) { return {e, (e + 1) % 4}; }

QColor checkColor(img::VpCheck c)
{
    switch (c) {
    case img::VpCheck::Questionable: return QColor(255, 210, 0);
    case img::VpCheck::Invalid: return QColor(230, 40, 40);
    default: return QColor(40, 140, 255);
    }
}

// La coordonnée du plan détaché qui va de son bord commun (0) à son bord éloigné (1)
double tornDepthCoord(img::VpEdge e, double u, double v)
{
    switch (e) {
    case img::VpEdge::Top: return 1 - v;
    case img::VpEdge::Right: return u;
    case img::VpEdge::Bottom: return v;
    default: return 1 - u;
    }
}
} // namespace

void VanishingSettings::save() const
{
    QSettings s;
    s.beginGroup(QStringLiteral("vanishingPoint"));
    s.setValue(QStringLiteral("gridSize"), gridSize);
    s.setValue(QStringLiteral("paste"), paste);
    s.setValue(QStringLiteral("newLayer"), newLayer);
    s.setValue(QStringLiteral("diameter"), diameter);
    s.setValue(QStringLiteral("hardness"), hardness);
    s.setValue(QStringLiteral("opacity"), opacity);
    s.setValue(QStringLiteral("aligned"), aligned);
}

VanishingSettings VanishingSettings::load()
{
    QSettings s;
    s.beginGroup(QStringLiteral("vanishingPoint"));
    VanishingSettings v;
    v.gridSize = std::clamp(s.value(QStringLiteral("gridSize"), v.gridSize).toDouble(), 2.0, 2000.0);
    v.paste = s.value(QStringLiteral("paste"), v.paste).toBool();
    v.newLayer = s.value(QStringLiteral("newLayer"), v.newLayer).toBool();
    v.diameter = std::clamp(s.value(QStringLiteral("diameter"), v.diameter).toDouble(), 1.0, 2000.0);
    v.hardness = std::clamp(s.value(QStringLiteral("hardness"), v.hardness).toDouble(), 0.0, 100.0);
    v.opacity = std::clamp(s.value(QStringLiteral("opacity"), v.opacity).toDouble(), 0.0, 100.0);
    v.aligned = s.value(QStringLiteral("aligned"), v.aligned).toBool();
    return v;
}

// L'image, les plans et les gestes des outils
class VanishingView : public QWidget {
public:
    explicit VanishingView(VanishingDialog* dlg) : dlg_(dlg)
    {
        setObjectName(QStringLiteral("vanishingView"));
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setMinimumSize(480, 360);
        setAttribute(Qt::WA_OpaquePaintEvent);
        setCursor(Qt::CrossCursor);
    }
    QPointF toView(QPointF doc) const { return origin_ + doc * scale_; }
    QPointF toDoc(QPointF v) const { return (v - origin_) / scale_; }
    double shownZoom() const { return screenzoom::shown(scale_, *this); }
    void fit()
    {
        const QSize doc = dlg_->docSize();
        if (doc.isEmpty() || width() < 10) return;
        scale_ = std::min({(width() - 20.0) / doc.width(), (height() - 20.0) / doc.height(), screenzoom::scale(1, *this)});
        origin_ = QPointF((width() - doc.width() * scale_) / 2, (height() - doc.height() * scale_) / 2);
        update();
    }
    void zoomAt(QPointF at, double factor)
    {
        const QPointF doc = toDoc(at);
        scale_ = screenzoom::scale(std::clamp(screenzoom::shown(scale_ * factor, *this), 0.02, 32.0), *this);
        origin_ = at - doc * scale_;
        moved_ = true;
        dlg_->updateTitle();
        update();
    }
    void dropPending()
    {
        pending_.clear();
        update();
    }
    const std::vector<QPointF>& pending() const { return pending_; }

    // Pour les tests, en pixels du document
    void press(QPointF doc, Qt::KeyboardModifiers m) { pressAt(doc, m); }
    void move(QPointF doc, Qt::KeyboardModifiers m) { moveTo(doc, m); }
    void release(QPointF doc, Qt::KeyboardModifiers m)
    {
        moveTo(doc, m);
        finish();
    }

protected:
    // Un écran d'une autre densité change le pourcentage montré
    bool event(QEvent* e) override
    {
        if (e->type() == QEvent::DevicePixelRatioChange) {
            if (!moved_) fit();
            dlg_->updateTitle();
        }
        return QWidget::event(e);
    }
    void resizeEvent(QResizeEvent*) override
    {
        if (!moved_) fit();
        if (isVisible()) dlg_->updateTitle();
    }
    void showEvent(QShowEvent*) override { dlg_->updateTitle(); }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), palette().color(QPalette::Window).darker(115));
        const QSize doc = dlg_->docSize();
        const QRectF target(origin_, QSizeF(doc) * scale_);
        p.save();
        p.setClipRect(target);
        const int c = 8;
        for (int y = static_cast<int>(target.top()); y < target.bottom(); y += c)
            for (int x = static_cast<int>(target.left()); x < target.right(); x += c)
                p.fillRect(x, y, c, c, ((x / c + y / c) & 1) ? QColor(204, 204, 204) : Qt::white);
        p.restore();
        p.setRenderHint(QPainter::SmoothPixmapTransform, screenzoom::smooth(shownZoom()));
        p.drawImage(target, dlg_->image());
        p.setRenderHint(QPainter::Antialiasing);
        drawPlanes(p);
        // Les coins de Création de plan en attente et l'élastique jusqu'au pointeur
        if (!pending_.empty()) {
            p.setPen(QPen(Qt::white, 1));
            for (size_t i = 1; i < pending_.size(); ++i) p.drawLine(toView(pending_[i - 1]), toView(pending_[i]));
            if (hover_) p.drawLine(toView(pending_.back()), toView(*hover_));
            p.setBrush(Qt::white);
            for (const QPointF& pt : pending_) p.drawRect(QRectF(toView(pt) - QPointF(3, 3), QSizeF(6, 6)));
            p.setBrush(Qt::NoBrush);
        }
        // Le Tampon : l'anneau sous le pointeur et la croix de la source
        if (dlg_->tool() == VanishingDialog::Tool::Stamp) {
            if (hover_) drawRing(p, *hover_);
            std::optional<P2> src = dlg_->state().source;
            if (stroke_ && !stroke_->points.empty())
                if (const auto sc = dlg_->scene()) src = img::vpCloneSource(*sc, stroke_->source, stroke_->points.front(), stroke_->points.back());
            if (src) {
                const QPointF s = toView(q(*src));
                p.setPen(QPen(Qt::black, 3));
                p.drawLine(s - QPointF(7, 0), s + QPointF(7, 0));
                p.drawLine(s - QPointF(0, 7), s + QPointF(0, 7));
                p.setPen(QPen(Qt::white, 1));
                p.drawLine(s - QPointF(7, 0), s + QPointF(7, 0));
                p.drawLine(s - QPointF(0, 7), s + QPointF(0, 7));
            }
        }
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        setFocus();
        if (e->button() != Qt::LeftButton) return;
        const auto tool = dlg_->tool();
        if (space_ || tool == VanishingDialog::Tool::Hand) {
            panFrom_ = e->position();
            return;
        }
        if (tool == VanishingDialog::Tool::Zoom) {
            zoomAt(e->position(), (e->modifiers() & Qt::AltModifier) ? 0.5 : 2.0);
            return;
        }
        pressAt(toDoc(e->position()), e->modifiers());
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (panFrom_) {
            origin_ += e->position() - *panFrom_;
            panFrom_ = e->position();
            moved_ = true;
            update();
            return;
        }
        moveTo(toDoc(e->position()), e->modifiers());
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (panFrom_) {
            panFrom_.reset();
            return;
        }
        if (e->button() == Qt::LeftButton) {
            moveTo(toDoc(e->position()), e->modifiers());
            finish();
        }
    }
    void leaveEvent(QEvent*) override
    {
        hover_.reset();
        update();
    }
    void wheelEvent(QWheelEvent* e) override { zoomAt(e->position(), e->angleDelta().y() > 0 ? 1.25 : 0.8); }
    void keyPressEvent(QKeyEvent* e) override
    {
        if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
            space_ = true;
            setCursor(Qt::OpenHandCursor);
            return;
        }
        if (e->key() == Qt::Key_Escape && (!pending_.empty() || drag_)) {
            // Échap : les coins en attente, ou le geste en cours qui reprend ce que l'appui avait trouvé
            if (drag_) {
                dlg_->state_ = drag_->before;
                dlg_->refresh();
            }
            drag_.reset();
            stroke_.reset();
            dropPending();
            return;
        }
        if ((e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) && dlg_->selectedPlane() >= 0) {
            dlg_->deletePlane(dlg_->selectedPlane());
            return;
        }
        QWidget::keyPressEvent(e);
    }
    void keyReleaseEvent(QKeyEvent* e) override
    {
        if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
            space_ = false;
            setCursor(dlg_->tool() == VanishingDialog::Tool::Hand ? Qt::OpenHandCursor : Qt::CrossCursor);
            return;
        }
        QWidget::keyReleaseEvent(e);
    }

private:
    enum class DragKind { Corner, Edge, Depth, Angle, Paste };
    struct Drag {
        DragKind kind;
        int plane = 0, index = 0;
        VanishingState before;
        img::Homography h0;    // l'homographie du plan à l'appui
        P2 start{}, at0{};     // l'appui (plan) et la position de l'image collée
        double depth0 = 1;
        bool moved = false;
    };

    void drawPlanes(QPainter& p)
    {
        const auto sc = dlg_->scene();
        if (!sc) return;
        const double grid = dlg_->settings().gridSize;
        for (size_t i = 0; i < sc->planes.size(); ++i) {
            const img::VpPlane& pl = sc->planes[i];
            const img::VpCheck check = pl.check(sc->center);
            const QColor col = checkColor(check);
            const bool sel = static_cast<int>(i) == dlg_->selectedPlane();
            QPolygonF poly;
            for (const auto& c : pl.corners) poly << toView(q(c));
            if (check != img::VpCheck::Invalid) {
                if (const auto f = sc->frame(i)) {
                    const auto& [h, lu, lv] = *f;
                    QColor g = col;
                    g.setAlpha(150);
                    p.setPen(QPen(g, 1));
                    for (double u : gridSteps(pl, lu, lv, grid, true)) {
                        const auto [x0, y0] = h.apply(u, 0);
                        const auto [x1, y1] = h.apply(u, 1);
                        p.drawLine(toView({x0, y0}), toView({x1, y1}));
                    }
                    for (double v : gridSteps(pl, lu, lv, grid, false)) {
                        const auto [x0, y0] = h.apply(0, v);
                        const auto [x1, y1] = h.apply(1, v);
                        p.drawLine(toView({x0, y0}), toView({x1, y1}));
                    }
                }
            }
            p.setPen(QPen(col, sel ? 2.5 : 1.5));
            p.drawPolygon(poly);
            if (sel) {
                p.setBrush(Qt::white);
                p.setPen(QPen(Qt::black, 1));
                for (int k = 0; k < 4; ++k) p.drawRect(QRectF(poly[k] - QPointF(3.5, 3.5), QSizeF(7, 7)));
                for (int k = 0; k < 4; ++k) p.drawEllipse((poly[k] + poly[(k + 1) % 4]) / 2, 3.5, 3.5);
                p.setBrush(Qt::NoBrush);
            }
        }
        // L'image collée : son contour
        if (const auto pq = dlg_->pasteQuad()) {
            QPolygonF poly;
            for (const auto& c : *pq) poly << toView(q(c));
            p.setPen(QPen(Qt::white, 1, Qt::DashLine));
            p.drawPolygon(poly);
        }
    }
    void drawRing(QPainter& p, QPointF at)
    {
        const auto sc = dlg_->scene();
        if (!sc) return;
        const auto i = sc->planeAt(p2(at));
        if (!i) return;
        const auto f = sc->frame(*i);
        if (!f) return;
        const auto& [h, lu, lv] = *f;
        const auto inv = h.inverted();
        if (!inv) return;
        const auto metric = [&](QPointF x) {
            const auto [u, v] = inv->apply(x.x(), x.y());
            return P2{u * lu, v * lv};
        };
        // Le cercle réel du diamètre donné à l'ancre du tracé (ou sous le pointeur)
        const QPointF anchor = stroke_ && !stroke_->points.empty() ? q(stroke_->points.front()) : at;
        const P2 m0 = metric(anchor), m1 = metric(anchor + QPointF(dlg_->settings().diameter / 2, 0));
        const double r = std::hypot(m1[0] - m0[0], m1[1] - m0[1]);
        const P2 mc = metric(at);
        QPolygonF ring;
        for (int k = 0; k <= 48; ++k) {
            const double a = k / 48.0 * 2 * std::numbers::pi;
            const auto [x, y] = h.apply((mc[0] + r * std::cos(a)) / lu, (mc[1] + r * std::sin(a)) / lv);
            ring << toView({x, y});
        }
        p.setPen(QPen(QColor(0, 0, 0, 160), 2));
        p.drawPolyline(ring);
        p.setPen(QPen(Qt::white, 1));
        p.drawPolyline(ring);
    }

    double tol() const { return 6 / scale_; }

    void pressAt(QPointF at, Qt::KeyboardModifiers m)
    {
        drag_.reset();
        stroke_.reset();
        const auto tool = dlg_->tool();
        if (tool == VanishingDialog::Tool::CreatePlane) {
            pending_.push_back(at);
            if (pending_.size() == 4) {
                img::Quad c;
                for (int k = 0; k < 4; ++k) c[k] = p2(pending_[k]);
                pending_.clear();
                if (dlg_->addPlane(c)) dlg_->setTool(VanishingDialog::Tool::EditPlane); // comme Photoshop
            }
            update();
            return;
        }
        if (tool == VanishingDialog::Tool::Stamp) {
            if (m & Qt::AltModifier) {
                dlg_->setSource(p2(at));
                update();
                return;
            }
            const auto src = dlg_->strokeSource(p2(at));
            if (!src) {
                dlg_->setStatus(dlg_->state().source ? QString() : tr("Alt-clic sur un plan pour définir la source du tampon"));
                return;
            }
            if (dlg_->state().strokes.size() >= static_cast<size_t>(VanishingDialog::kMaxStrokes)) {
                dlg_->setStatus(tr("Trop de tracés du tampon : appliquez d'abord le Point de fuite"));
                return;
            }
            const VanishingSettings s = dlg_->settings();
            stroke_ = img::VpClone{*src, {p2(at)}, s.diameter, s.hardness / 100, s.opacity / 100};
            update();
            return;
        }
        if (tool != VanishingDialog::Tool::EditPlane) return;
        const auto sc = dlg_->scene();
        if (!sc) {
            dlg_->selectPlane(-1);
            return;
        }
        const VanishingState& st = dlg_->state();
        const int sel = dlg_->selectedPlane();
        if (sel >= 0 && sel < static_cast<int>(sc->planes.size())) {
            const auto& c = sc->planes[sel].corners;
            const auto h = sc->planes[sel].homography();
            // Les coins, puis les nœuds de bord du plan choisi
            for (int k = 0; k < 4; ++k)
                if (QLineF(at, q(c[k])).length() <= tol() && h) {
                    drag_ = Drag{DragKind::Corner, sel, k, st, *h};
                    return;
                }
            for (int k = 0; k < 4; ++k) {
                const auto [a, b] = edgeCorners(k);
                const QPointF mid = (q(c[a]) + q(c[b])) / 2;
                if (QLineF(at, mid).length() > tol() || !h) continue;
                const img::VpPlaneSpec& spec = st.planes[sel];
                if (m & Qt::ControlModifier) {
                    // Ctrl : un plan perpendiculaire détaché de ce bord, dont on tire la profondeur
                    const VanishingState before = st;
                    if (const auto torn = dlg_->tearOff(sel, static_cast<img::VpEdge>(k))) {
                        const auto sc2 = dlg_->scene();
                        if (const auto h2 = sc2 ? sc2->planes[*torn].homography() : std::nullopt)
                            drag_ = Drag{DragKind::Depth, *torn, k, before, *h2, {}, {}, 1};
                    }
                    return;
                }
                if (!spec.corners && static_cast<int>(spec.edge) == k) {
                    // Le bord éloigné d'un plan détaché : sa profondeur (Alt : son angle)
                    drag_ = Drag{(m & Qt::AltModifier) ? DragKind::Angle : DragKind::Depth, sel, k, st, *h, {}, {}, spec.depth};
                    return;
                }
                drag_ = Drag{DragKind::Edge, sel, k, st, *h};
                return;
            }
        }
        // L'image collée se déplace sur son plan
        if (const auto pq = dlg_->pasteQuad(); pq && QPolygonF({q((*pq)[0]), q((*pq)[1]), q((*pq)[2]), q((*pq)[3])}).containsPoint(at, Qt::OddEvenFill)) {
            const int pl = st.pastePlane;
            if (const auto h = sc->planes[pl].homography()) {
                const auto inv = h->inverted();
                if (inv) {
                    const auto [u, v] = inv->apply(at.x(), at.y());
                    drag_ = Drag{DragKind::Paste, pl, 0, st, *h, {u, v}, st.pasteAt};
                    return;
                }
            }
        }
        const auto hit = sc->planeAt(p2(at));
        dlg_->selectPlane(hit ? static_cast<int>(*hit) : -1);
    }

    void moveTo(QPointF at, Qt::KeyboardModifiers)
    {
        hover_ = at;
        if (stroke_) {
            // Des touches espacées d'un quart du diamètre
            const P2 last = stroke_->points.back();
            const double d = std::hypot(at.x() - last[0], at.y() - last[1]);
            const double step = std::max(1.0, stroke_->size / 4);
            for (int k = 1; k <= static_cast<int>(d / step); ++k) {
                const double t = k * step / d;
                stroke_->points.push_back({last[0] + (at.x() - last[0]) * t, last[1] + (at.y() - last[1]) * t});
            }
            update();
            return;
        }
        if (!drag_) {
            update();
            return;
        }
        drag_->moved = true;
        VanishingState s = drag_->before;
        const auto inv = drag_->h0.inverted();
        const auto sc0 = [&] { // la scène d'avant pour les coins d'un plan détaché qui devient tracé
            VanishingDialog* d = dlg_;
            const VanishingState keep = d->state_;
            d->state_ = drag_->before;
            auto out = d->scene();
            d->state_ = keep;
            return out;
        };
        img::VpPlaneSpec& spec = s.planes[drag_->plane];
        switch (drag_->kind) {
        case DragKind::Corner: {
            if (!spec.corners)
                if (const auto sc = sc0()) spec.corners = sc->planes[drag_->plane].corners;
            if (!spec.corners) return;
            (*spec.corners)[drag_->index] = p2(at);
            break;
        }
        case DragKind::Edge: {
            if (!inv) return;
            if (!spec.corners)
                if (const auto sc = sc0()) spec.corners = sc->planes[drag_->plane].corners;
            if (!spec.corners) return;
            // Le bord glisse dans la perspective du plan
            const auto [u, v] = inv->apply(at.x(), at.y());
            const auto put = [&](int k, double x, double y) {
                const auto [px, py] = drag_->h0.apply(x, y);
                (*spec.corners)[k] = {px, py};
            };
            switch (drag_->index) {
            case 0: put(0, 0, v), put(1, 1, v); break;
            case 1: put(1, u, 0), put(2, u, 1); break;
            case 2: put(3, 0, v), put(2, 1, v); break;
            default: put(0, u, 0), put(3, u, 1); break;
            }
            break;
        }
        case DragKind::Depth: {
            if (!inv) return;
            const auto [u, v] = inv->apply(at.x(), at.y());
            const double t = tornDepthCoord(spec.edge, u, v);
            if (!std::isfinite(t)) return;
            spec.depth = std::clamp(drag_->depth0 * t, 0.05, 1000.0);
            break;
        }
        case DragKind::Angle: {
            // L'angle dont le bord éloigné passe au plus près du pointeur
            double best = spec.angle, bestD = 1e300;
            for (int a = 1; a < 360; ++a) {
                VanishingState trial = s;
                trial.planes[drag_->plane].angle = a;
                std::string why;
                const auto sc = img::vpScene(trial.planes, dlg_->bounds_, std::nullopt, &why);
                if (!sc) continue;
                const auto& c = sc->planes[drag_->plane].corners;
                const auto [i0, i1] = edgeCorners(drag_->index);
                const double d = QLineF(at, (q(c[i0]) + q(c[i1])) / 2).length();
                if (d < bestD) bestD = d, best = a;
            }
            spec.angle = best;
            break;
        }
        case DragKind::Paste: {
            if (!inv) return;
            const auto [u, v] = inv->apply(at.x(), at.y());
            s.pasteAt = {drag_->at0[0] + u - drag_->start[0], drag_->at0[1] + v - drag_->start[1]};
            break;
        }
        }
        // Un geste qui rendrait la scène invalide s'arrête là
        std::string why;
        if (!img::vpScene(s.planes, dlg_->bounds_, std::nullopt, &why)) return;
        dlg_->state_ = s;
        dlg_->refresh();
    }

    void finish()
    {
        if (stroke_) {
            img::VpClone s = std::move(*stroke_);
            stroke_.reset();
            dlg_->stamp(s.points);
            return;
        }
        if (!drag_) return;
        const Drag d = std::move(*drag_);
        drag_.reset();
        const VanishingState now = dlg_->state_;
        dlg_->state_ = d.before;
        if (!(now == d.before)) dlg_->commit(now);
        else dlg_->refresh();
    }

    VanishingDialog* dlg_;
    double scale_ = 1;
    QPointF origin_;
    bool moved_ = false, space_ = false;
    std::optional<QPointF> panFrom_, hover_;
    std::vector<QPointF> pending_;
    std::optional<Drag> drag_;
    std::optional<img::VpClone> stroke_;
};

VanishingDialog::VanishingDialog(QWidget* parent, Session* session) : QDialog(parent), session_(session)
{
    gCurrent = this;
    setObjectName(QStringLiteral("vanishingDialog"));
    bounds_ = session->doc().bounds();
    const size_t n = static_cast<size_t>(bounds_.w) * static_cast<size_t>(bounds_.h);
    {
        // Le calque cible (droit) et l'image visible (prémultipliée)
        std::vector<uint8_t> raw(n * 4);
        const img::Plane* target = session->paintTarget();
        target->pixels.readRect(bounds_.translated(-target->x, -target->y), raw.data(), static_cast<std::ptrdiff_t>(bounds_.w) * 4);
        layer_.resize(n * 4);
        for (size_t i = 0; i < n; ++i) {
            const float a = raw[i * 4 + 3] / 255.0f;
            for (int c = 0; c < 3; ++c) layer_[i * 4 + c] = a > 0 ? std::min(raw[i * 4 + c] / 255.0f / a, 1.0f) : 0;
            layer_[i * 4 + 3] = a;
        }
        session->doc().composite(bounds_, raw.data(), static_cast<std::ptrdiff_t>(bounds_.w) * 4);
        visible_.resize(n * 4);
        for (size_t i = 0; i < n * 4; ++i) visible_[i] = raw[i] / 255.0f;
    }
    // Le presse-papiers : l'image que Coller pose sur le plan
    if (const QImage copied = mainwindow::copiedImage(); !copied.isNull()) setPasteImage(copied);

    const VanishingSettings set = VanishingSettings::load();
    auto* root = new QVBoxLayout(this);
    // Barre d'options : celle de l'outil, puis Coller et Largeur, Nouveau calque, OK et Annuler
    auto* top = new QHBoxLayout;
    bar_ = new QStackedWidget;
    const auto spin = [](const char* name, double lo, double hi, double value, const QString& suffix) {
        auto* s = new QDoubleSpinBox;
        s->setObjectName(QLatin1String(name));
        s->setRange(lo, hi);
        s->setDecimals(0);
        s->setValue(value);
        s->setSuffix(suffix);
        return s;
    };
    {
        auto* w = new QWidget;
        auto* l = new QHBoxLayout(w);
        l->setContentsMargins(0, 0, 0, 0);
        l->addWidget(new QLabel(tr("Taille de la grille :")));
        grid_ = spin("vpGridSize", 2, 2000, set.gridSize, QStringLiteral(" px"));
        l->addWidget(grid_);
        l->addStretch();
        bar_->addWidget(w);
    }
    {
        auto* w = new QWidget;
        auto* l = new QHBoxLayout(w);
        l->setContentsMargins(0, 0, 0, 0);
        l->addWidget(new QLabel(tr("Diamètre :")));
        diameter_ = spin("vpDiameter", 1, 2000, set.diameter, QStringLiteral(" px"));
        l->addWidget(diameter_);
        l->addWidget(new QLabel(tr("Dureté :")));
        hardness_ = spin("vpHardness", 0, 100, set.hardness, QStringLiteral(" %"));
        l->addWidget(hardness_);
        l->addWidget(new QLabel(tr("Opacité :")));
        opacity_ = spin("vpOpacity", 0, 100, set.opacity, QStringLiteral(" %"));
        l->addWidget(opacity_);
        aligned_ = new QCheckBox(tr("Aligné"));
        aligned_->setObjectName(QStringLiteral("vpAligned"));
        aligned_->setChecked(set.aligned);
        l->addWidget(aligned_);
        l->addStretch();
        bar_->addWidget(w);
    }
    bar_->addWidget(new QWidget); // Main et Zoom : rien
    top->addWidget(bar_, 1);
    paste_ = new QCheckBox(tr("Coller"));
    paste_->setObjectName(QStringLiteral("vpPaste"));
    paste_->setChecked(pasteLayer_ != nullptr); // coché quand le presse-papiers a une image (PhotoCraft)
    top->addWidget(paste_);
    top->addWidget(new QLabel(tr("Largeur :")));
    width_ = new QDoubleSpinBox;
    width_->setObjectName(QStringLiteral("vpPasteWidth"));
    width_->setRange(1, 1000);
    width_->setDecimals(0);
    width_->setSuffix(QStringLiteral(" %"));
    width_->setValue(state_.pasteWidth * 100);
    top->addWidget(width_);
    newLayer_ = new QCheckBox(tr("Nouveau calque"));
    newLayer_->setObjectName(QStringLiteral("vpNewLayer"));
    newLayer_->setChecked(set.newLayer);
    top->addWidget(newLayer_);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("OK"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
    top->addWidget(buttons);
    root->addLayout(top);
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        settings().save();
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(this, &QDialog::rejected, this, [this] { // Annuler garde aussi le Tampon et la grille (PhotoCraft #28919)
        const VanishingSettings now = settings();
        VanishingSettings kept = VanishingSettings::load();
        kept.gridSize = now.gridSize, kept.diameter = now.diameter, kept.hardness = now.hardness, kept.opacity = now.opacity, kept.aligned = now.aligned;
        kept.save();
    });

    auto* middle = new QHBoxLayout;
    auto* toolCol = new QVBoxLayout;
    tools_ = new QButtonGroup(this);
    struct ToolDef {
        Tool tool;
        const char* name;
        const char* icon;
        const char* key;
        const char* object;
    };
    static const ToolDef defs[] = {
        {Tool::EditPlane, QT_TR_NOOP("Outil Modification de plan"), "mouse-pointer-2", "V", "vpEditPlaneTool"},
        {Tool::CreatePlane, QT_TR_NOOP("Outil Création de plan"), "grid-2x2", "C", "vpCreatePlaneTool"},
        {Tool::Stamp, QT_TR_NOOP("Outil Tampon"), "stamp", "S", "vpStampTool"},
        {Tool::Hand, QT_TR_NOOP("Outil Main"), "hand", "H", "vpHandTool"},
        {Tool::Zoom, QT_TR_NOOP("Outil Zoom"), "zoom-in", "Z", "vpZoomTool"},
    };
    for (const ToolDef& d : defs) {
        auto* b = new QToolButton;
        b->setObjectName(QString::fromLatin1(d.object));
        b->setIcon(icons::get(QString::fromLatin1(d.icon)));
        b->setToolTip(tr(d.name) + QStringLiteral(" (") + QString::fromLatin1(d.key) + QStringLiteral(")"));
        b->setShortcut(QKeySequence(QString::fromLatin1(d.key)));
        b->setCheckable(true);
        b->setAutoRaise(true);
        tools_->addButton(b, static_cast<int>(d.tool));
        toolCol->addWidget(b);
    }
    toolCol->addStretch();
    connect(tools_, &QButtonGroup::idClicked, this, [this](int id) { setTool(static_cast<Tool>(id)); });
    middle->addLayout(toolCol);
    view_ = new VanishingView(this);
    middle->addWidget(view_, 1);
    root->addLayout(middle, 1);
    statusLabel_ = new QLabel;
    statusLabel_->setObjectName(QStringLiteral("vpStatus"));
    root->addWidget(statusLabel_);

    connect(grid_, &QDoubleSpinBox::valueChanged, view_, qOverload<>(&QWidget::update));
    for (QDoubleSpinBox* s : {diameter_, hardness_, opacity_}) connect(s, &QDoubleSpinBox::valueChanged, view_, qOverload<>(&QWidget::update));
    connect(paste_, &QCheckBox::toggled, this, [this](bool on) {
        if (loading_) return;
        if (on && selected_ >= 0) {
            VanishingState s = state_;
            s.pastePlane = selected_; // l'image va sur le plan choisi
            state_ = s;
        }
        refresh();
    });
    connect(width_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (loading_ || std::abs(v / 100 - state_.pasteWidth) < 1e-9) return;
        VanishingState s = state_;
        s.pasteWidth = v / 100;
        commit(s);
    });
    connect(newLayer_, &QCheckBox::toggled, this, [this] { refresh(); });
    new UndoKeys(this, [this](bool back) { back ? undo() : redo(); });
    auto* undoKey = new QShortcut(QKeySequence::Undo, this);
    connect(undoKey, &QShortcut::activated, this, [this] { undo(); });
    auto* redoKey = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+Z")), this);
    connect(redoKey, &QShortcut::activated, this, [this] { redo(); });

    history_ = {state_};
    setTool(Tool::CreatePlane);
    setStatus(tr("Point de fuite : cliquez sur quatre coins pour créer un plan"));
    resize(1100, 760);
    refresh();
}

VanishingDialog::~VanishingDialog()
{
    if (gCurrent == this) gCurrent = nullptr;
}

VanishingSettings VanishingDialog::settings() const
{
    VanishingSettings s;
    s.gridSize = grid_->value();
    s.paste = paste_->isChecked();
    s.newLayer = newLayer_->isChecked();
    s.diameter = diameter_->value();
    s.hardness = hardness_->value();
    s.opacity = opacity_->value();
    s.aligned = aligned_->isChecked();
    return s;
}

std::optional<img::VpScene> VanishingDialog::scene() const
{
    if (state_.planes.empty()) return std::nullopt;
    std::string why;
    return img::vpScene(state_.planes, bounds_, std::nullopt, &why);
}

void VanishingDialog::selectPlane(int i)
{
    selected_ = (i >= 0 && i < static_cast<int>(state_.planes.size())) ? i : -1;
    view_->update();
}

void VanishingDialog::commit(const VanishingState& s)
{
    state_ = s;
    history_.resize(historyAt_ + 1);
    history_.push_back(state_);
    historyAt_ = history_.size() - 1;
    if (selected_ >= static_cast<int>(state_.planes.size())) selected_ = -1;
    refresh();
}

bool VanishingDialog::undo()
{
    if (historyAt_ == 0) return false;
    state_ = history_[--historyAt_];
    if (selected_ >= static_cast<int>(state_.planes.size())) selected_ = static_cast<int>(state_.planes.size()) - 1;
    loading_ = true;
    width_->setValue(state_.pasteWidth * 100);
    loading_ = false;
    refresh();
    return true;
}

bool VanishingDialog::redo()
{
    if (historyAt_ + 1 >= history_.size()) return false;
    state_ = history_[++historyAt_];
    loading_ = true;
    width_->setValue(state_.pasteWidth * 100);
    loading_ = false;
    refresh();
    return true;
}

bool VanishingDialog::addPlane(const img::Quad& corners)
{
    if (state_.planes.size() >= static_cast<size_t>(kMaxPlanes)) return false;
    const img::VpPlane plane = img::VpPlane{corners}.normalized();
    const std::array<double, 2> center{bounds_.x + bounds_.w / 2.0, bounds_.y + bounds_.h / 2.0};
    if (plane.check(center) == img::VpCheck::Invalid) {
        setStatus(tr("La perspective de ce plan n'est pas valide"));
        return false;
    }
    VanishingState s = state_;
    s.planes.push_back({plane.corners});
    selected_ = static_cast<int>(s.planes.size()) - 1;
    if (s.planes.size() == 1) s.pastePlane = 0;
    commit(s);
    setStatus(plane.check(center) == img::VpCheck::Questionable ? tr("La perspective de ce plan est douteuse") : QString());
    return true;
}

std::optional<int> VanishingDialog::tearOff(int from, img::VpEdge edge, double angle, double depth)
{
    if (from < 0 || from >= static_cast<int>(state_.planes.size()) || state_.planes.size() >= static_cast<size_t>(kMaxPlanes)) return std::nullopt;
    VanishingState s = state_;
    s.planes.push_back({std::nullopt, static_cast<size_t>(from), edge, angle, depth});
    std::string why;
    if (!img::vpScene(s.planes, bounds_, std::nullopt, &why)) return std::nullopt;
    selected_ = static_cast<int>(s.planes.size()) - 1;
    commit(s);
    return selected_;
}

void VanishingDialog::deletePlane(int i)
{
    if (i < 0 || i >= static_cast<int>(state_.planes.size())) return;
    // Le plan et ceux qui en sont détachés, de proche en proche ; les autres gardent leur parent renuméroté
    std::vector<bool> gone(state_.planes.size(), false);
    gone[i] = true;
    for (size_t k = 0; k < state_.planes.size(); ++k)
        if (!state_.planes[k].corners && gone[state_.planes[k].from]) gone[k] = true;
    std::vector<int> index(state_.planes.size(), -1);
    VanishingState s = state_;
    s.planes.clear();
    for (size_t k = 0; k < state_.planes.size(); ++k) {
        if (gone[k]) continue;
        img::VpPlaneSpec p = state_.planes[k];
        if (!p.corners) p.from = static_cast<size_t>(index[p.from]);
        index[k] = static_cast<int>(s.planes.size());
        s.planes.push_back(p);
    }
    s.pastePlane = index[std::clamp(state_.pastePlane, 0, static_cast<int>(state_.planes.size()) - 1)];
    if (s.pastePlane < 0) s.pastePlane = 0;
    selected_ = -1;
    // Les tracés et la source qui ne tombent plus sur un plan restent : vpCloneDabs les ignore
    commit(s);
}

bool VanishingDialog::setSource(std::array<double, 2> p)
{
    const auto sc = scene();
    if (!sc || !sc->planeAt(p)) {
        setStatus(tr("Alt-clic sur un plan pour définir la source du tampon"));
        return false;
    }
    VanishingState s = state_;
    s.source = p;
    commit(s);
    setStatus(QString());
    return true;
}

std::optional<std::array<double, 2>> VanishingDialog::strokeSource(std::array<double, 2> start) const
{
    if (!state_.source) return std::nullopt;
    // Aligné : les tracés suivants gardent le décalage réel du premier tracé depuis la source
    if (aligned_->isChecked() && !state_.strokes.empty()) {
        const img::VpClone& first = state_.strokes.front();
        if (const auto sc = scene())
            if (const auto s = img::vpCloneSource(*sc, first.source, first.points.front(), start)) return s;
    }
    return state_.source;
}

bool VanishingDialog::stamp(const std::vector<std::array<double, 2>>& points)
{
    if (points.empty()) return false;
    const auto src = strokeSource(points.front());
    if (!src) {
        setStatus(tr("Alt-clic sur un plan pour définir la source du tampon"));
        return false;
    }
    size_t dabs = points.size();
    for (const img::VpClone& c : state_.strokes) dabs += c.points.size();
    if (state_.strokes.size() >= static_cast<size_t>(kMaxStrokes) || dabs > static_cast<size_t>(kMaxDabs)) {
        setStatus(tr("Trop de tracés du tampon : appliquez d'abord le Point de fuite"));
        return false;
    }
    const VanishingSettings set = settings();
    VanishingState s = state_;
    s.strokes.push_back({*src, points, set.diameter, set.hardness / 100, set.opacity / 100});
    commit(s);
    return true;
}

void VanishingDialog::setPasteImage(const QImage& image)
{
    pasteImage_ = image.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    if (pasteImage_.isNull()) {
        pasteLayer_.reset();
        return;
    }
    auto layer = std::make_shared<img::Layer>();
    for (int y = 0; y < pasteImage_.height(); ++y)
        layer->pixels.writeRect({0, y, pasteImage_.width(), 1}, pasteImage_.constScanLine(y), static_cast<std::ptrdiff_t>(pasteImage_.width()) * 4);
    pasteLayer_ = std::move(layer);
    if (view_) refresh();
}

void VanishingDialog::setPasteAt(std::array<double, 2> at)
{
    VanishingState s = state_;
    s.pasteAt = at;
    commit(s);
}

std::optional<img::Quad> VanishingDialog::pasteQuad() const
{
    if (!paste_ || !paste_->isChecked() || !pasteLayer_) return std::nullopt;
    const auto sc = scene();
    if (!sc || state_.pastePlane >= static_cast<int>(sc->planes.size())) return std::nullopt;
    const auto f = sc->frame(state_.pastePlane);
    if (!f) return std::nullopt;
    const auto& [h, lu, lv] = *f;
    const double w = state_.pasteWidth, hh = w * lu / lv * pasteImage_.height() / std::max(1, pasteImage_.width());
    const auto [a, b] = state_.pasteAt;
    img::Quad out;
    const std::array<P2, 4> uv{{{a, b}, {a + w, b}, {a + w, b + hh}, {a, b + hh}}};
    for (int k = 0; k < 4; ++k) {
        const auto [x, y] = h.apply(uv[k][0], uv[k][1]);
        out[k] = {x, y};
    }
    return out;
}

void VanishingDialog::setTool(Tool t)
{
    tool_ = t;
    if (QAbstractButton* b = tools_->button(static_cast<int>(t))) b->setChecked(true);
    if (t != Tool::CreatePlane && view_) view_->dropPending();
    view_->setCursor(t == Tool::Hand ? Qt::OpenHandCursor : t == Tool::Zoom ? Qt::PointingHandCursor : Qt::CrossCursor);
    updateBar();
    view_->update();
}

void VanishingDialog::updateBar()
{
    bar_->setCurrentIndex(tool_ == Tool::Stamp ? 1 : (tool_ == Tool::Hand || tool_ == Tool::Zoom) ? 2 : 0);
}

void VanishingDialog::setGridSize(double px) { grid_->setValue(px); }
void VanishingDialog::setPaste(bool on) { paste_->setChecked(on); }
void VanishingDialog::setNewLayer(bool on) { newLayer_->setChecked(on); }

void VanishingDialog::setStatus(const QString& text)
{
    status_ = text;
    statusLabel_->setText(text);
}

QString VanishingDialog::status() const { return status_; }

FilterFn VanishingDialog::filter() const
{
    std::string why;
    std::optional<img::VpScene> sc = state_.planes.empty() ? std::nullopt : img::vpScene(state_.planes, bounds_, std::nullopt, &why);
    std::vector<img::VpPasteSpec> pastes;
    if (sc && paste_->isChecked() && pasteLayer_ && state_.pastePlane < static_cast<int>(sc->planes.size()))
        pastes.push_back({static_cast<size_t>(state_.pastePlane), pasteLayer_, img::Rect{0, 0, pasteImage_.width(), pasteImage_.height()}, state_.pasteAt,
                          state_.pasteWidth});
    std::vector<img::VpClone> clones = state_.strokes;
    std::shared_ptr<const std::vector<float>> visible;
    if (newLayer_->isChecked()) visible = std::make_shared<const std::vector<float>>(visible_);
    const auto cut = [sc, pastes, clones, visible](const img::Mask& selection) {
        return [sc, pastes, clones, visible, selection](img::FloatImage& px, int w, int h, int, int) {
            if (sc) img::vpApply(px, w, h, *sc, pastes, clones, visible.get(), &selection);
        };
    };
    // L'aperçu et OK coupent chaque geste à la sélection, qui n'est donc plus à doser à la fin
    img::FilterExact exact;
    exact.wholeCover = true;
    FilterFn fn{cut(session_->doc().selection()), img::FilterReach::Canvas, exact};
    fn.atBounds = [cut](const img::FilterArea&, const img::Mask& selection) { return cut(selection); };
    return fn;
}

void VanishingDialog::refresh()
{
    // Le résultat : le calque (ou un calque vide sur l'image visible avec Nouveau calque)
    const bool fresh = newLayer_->isChecked();
    // L'image collée seule s'y voit comme OK la compose, sous les calques du dessus ; les tracés, eux, prélèvent dans l'image
    // visible (PhotoCraft, Preview::in_layer_order)
    const bool layered = fresh && state_.strokes.empty();
    std::vector<float> px = fresh ? std::vector<float>(layer_.size(), 0.0f) : layer_;
    filter()(px, bounds_.w, bounds_.h, 0, 0);
    QImage im(bounds_.w, bounds_.h, QImage::Format_RGBA8888_Premultiplied);
    for (int y = 0; y < bounds_.h; ++y) {
        uchar* line = im.scanLine(y);
        for (int x = 0; x < bounds_.w; ++x) {
            const size_t i = (static_cast<size_t>(y) * bounds_.w + x) * 4;
            float o[4];
            const float a = px[i + 3];
            for (int c = 0; c < 3; ++c) o[c] = px[i + c] * a;
            o[3] = a;
            if (fresh && !layered)
                for (int c = 0; c < 4; ++c) o[c] += visible_[i + c] * (1 - a);
            for (int c = 0; c < 4; ++c) line[x * 4 + c] = static_cast<uchar>(std::lround(std::clamp(o[c], 0.0f, 1.0f) * 255));
        }
    }
    if (layered) {
        img::Document d = session_->doc();
        img::Layer& made = d.layer(d.addLayer("Point de fuite"));
        made.pixels.writeRect(bounds_.translated(-made.x, -made.y), im.constBits(), im.bytesPerLine());
        d.composite(bounds_, im.bits(), im.bytesPerLine());
    }
    shown_ = im;
    updateTitle();
    view_->update();
}

void VanishingDialog::updateTitle()
{
    // « Point de fuite (calque, 66 %) »
    const img::Layer* layer = session_->doc().activeLayer();
    const QString name = layer ? QString::fromStdString(layer->name) : QString();
    setWindowTitle(tr("Point de fuite (%1, %2 %)").arg(name, QString::number(std::lround(view_->shownZoom() * 100))));
}

VanishingDialog* currentVanishingDialog() { return gCurrent; }

std::optional<LastFilter> runVanishingPoint(QWidget* parent, Session* session)
{
    if (!session->canAdjust()) return std::nullopt;
    VanishingDialog dlg(parent, session);
    keepWindowPlace(dlg, QStringLiteral("vanishingPoint/geometry"));
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    const VanishingSettings set = dlg.settings();
    const bool pasting = set.paste && dlg.pasteQuad().has_value();
    if (!dlg.scene() || (dlg.state().strokes.empty() && !pasting)) return std::nullopt; // rien à faire
    const FilterFn fn = dlg.filter();
    const QString label = QObject::tr("Point de fuite");
    QApplication::setOverrideCursor(Qt::WaitCursor);
    // Nouveau calque : le résultat va sur un calque « Point de fuite » au-dessus de l'actif
    if (set.newLayer) session->addLayerQuiet(label);
    const bool ok = session->applyFilterNow(makeFilter(session, fn), label);
    QApplication::restoreOverrideCursor();
    if (!ok) return std::nullopt;
    return LastFilter{label, fn};
}

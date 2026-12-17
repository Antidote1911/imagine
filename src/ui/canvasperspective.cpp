// Edition › Déformation de perspective sur le canevas (règles de PhotoCraft) :
// - Disposition : glisser sur l'image trace un plan ; ses coins se glissent sur les lignes de fuite de l'image ;
//   un coin lâché près du coin d'un autre plan s'y aimante, ce qui lie les deux plans par cette arête. Glisser
//   dans un plan le déplace ; Suppr retire le plan choisi.
// - Déformation : glisser un coin (les coins liés bougent ensemble) ; l'image suit. Maj + clic sur une arête la
//   redresse ; les boutons de la barre d'options redressent les arêtes presque verticales, presque horizontales,
//   ou les deux.
// Entrée valide, Échap annule ; Ctrl+Z et Ctrl+Maj+Z reprennent les plans. Le calcul est celui du cœur,
// core/perspectivewarp.h.
#include "canvaswidget.h"

#include "session.h"
#include "core/geometry.h"

#include <QPainter>

#include <cmath>

namespace {

constexpr double kCornerHit = 7; // portée d'un coin, en pixels d'écran
constexpr double kSnap = 10;     // aimantation des coins aux coins des autres plans
constexpr double kEdgeHit = 5;   // portée d'une arête (Maj + clic)

QPointF qp(const std::array<double, 2>& p) { return {p[0], p[1]}; }
std::array<double, 2> p2(QPointF p) { return {p.x(), p.y()}; }

double segmentDistance(QPointF p, QPointF a, QPointF b)
{
    const QPointF d = b - a;
    const double l2 = QPointF::dotProduct(d, d);
    const double t = l2 > 0 ? std::clamp(QPointF::dotProduct(p - a, d) / l2, 0.0, 1.0) : 0.0;
    return QLineF(p, a + d * t).length();
}

} // namespace

bool CanvasWidget::isPerspectiveWarping() const { return isTransforming() && tools_->transform.perspective.has_value(); }

bool CanvasWidget::beginPerspectiveWarp()
{
    if (isTransforming() || drag_ != Drag::None || stroke_ || !session_->canPuppetWarp()) return false;
    if (polygon_) cancelPolygon();
    // Le calque entier et son masque lié, quelle que soit la sélection, qui reste (PhotoCraft #25055)
    if (!session_->beginTransform(false, true)) return false;
    TransformState& t = tools_->transform;
    t.start(QRectF(session_->floatingRect()));
    transformMode_ = TransformMode::Free;
    t.perspective = TransformState::PerspectiveWarp{};
    perspectivePreview_ = QImage();
    cropEdited_ = false;
    emit message(tr("Tracez des plans qui suivent les lignes de l'image, puis passez en mode Déformation."));
    updateCursorShape();
    update();
    emit transformChanged();
    return true;
}

void CanvasWidget::perspectiveSetPlanes(std::vector<img::PerspectivePlane> planes, int selected)
{
    if (!isPerspectiveWarping()) return;
    TransformState::PerspectiveWarp& w = *tools_->transform.perspective;
    if (planes != w.planes) {
        w.undo.push_back(w.planes);
        w.redo.clear();
    }
    w.planes = std::move(planes);
    w.selected = selected < static_cast<int>(w.planes.size()) ? selected : -1;
    perspectivePreview_ = QImage();
    update();
    emit transformChanged();
}

void CanvasWidget::perspectiveSetMode(bool warping)
{
    if (!isPerspectiveWarping()) return;
    TransformState::PerspectiveWarp& w = *tools_->transform.perspective;
    if (w.warping == warping) return;
    w.warping = warping;
    perspectivePreview_ = QImage();
    updateCursorShape();
    update();
    emit transformChanged();
}

void CanvasWidget::perspectiveStraighten(img::Straighten how)
{
    if (!isPerspectiveWarping() || tools_->transform.perspective->planes.empty()) return;
    std::vector<img::PerspectivePlane> planes = tools_->transform.perspective->planes;
    img::straightenPlanes(planes, how);
    tools_->transform.perspective->warping = true;
    perspectiveSetPlanes(std::move(planes), tools_->transform.perspective->selected);
}

void CanvasWidget::perspectiveRemoveSelected()
{
    if (!isPerspectiveWarping()) return;
    const TransformState::PerspectiveWarp& w = *tools_->transform.perspective;
    if (w.warping || w.selected < 0) return;
    std::vector<img::PerspectivePlane> planes = w.planes;
    planes.erase(planes.begin() + w.selected);
    perspectiveSetPlanes(std::move(planes), -1);
}

bool CanvasWidget::perspectiveUndo()
{
    if (!isPerspectiveWarping() || tools_->transform.perspective->undo.empty()) return false;
    TransformState::PerspectiveWarp& w = *tools_->transform.perspective;
    w.redo.push_back(w.planes);
    w.planes = std::move(w.undo.back());
    w.undo.pop_back();
    if (w.selected >= static_cast<int>(w.planes.size())) w.selected = -1;
    perspectivePreview_ = QImage();
    update();
    emit transformChanged();
    return true;
}

bool CanvasWidget::perspectiveRedo()
{
    if (!isPerspectiveWarping() || tools_->transform.perspective->redo.empty()) return false;
    TransformState::PerspectiveWarp& w = *tools_->transform.perspective;
    w.undo.push_back(w.planes);
    w.planes = std::move(w.redo.back());
    w.redo.pop_back();
    if (w.selected >= static_cast<int>(w.planes.size())) w.selected = -1;
    perspectivePreview_ = QImage();
    update();
    emit transformChanged();
    return true;
}

// Le coin sous le pointeur : (plan, coin), du plan choisi d'abord
std::pair<int, int> CanvasWidget::perspectiveCornerAt(QPointF pos) const
{
    const TransformState::PerspectiveWarp& w = *tools_->transform.perspective;
    std::pair<int, int> best{-1, -1};
    double bestD = kCornerHit;
    for (int p = 0; p < static_cast<int>(w.planes.size()); ++p) {
        const img::Quad& q = w.warping ? w.planes[static_cast<size_t>(p)].dst : w.planes[static_cast<size_t>(p)].src;
        for (int c = 0; c < 4; ++c) {
            const double d = QLineF(fromDoc(qp(q[static_cast<size_t>(c)])), pos).length() - (p == w.selected ? 0.5 : 0.0);
            if (d <= bestD) best = {p, c}, bestD = d;
        }
    }
    return best;
}

int CanvasWidget::perspectivePlaneAt(QPointF doc) const
{
    const TransformState::PerspectiveWarp& w = *tools_->transform.perspective;
    for (int p = static_cast<int>(w.planes.size()) - 1; p >= 0; --p) {
        const img::Quad& q = w.warping ? w.planes[static_cast<size_t>(p)].dst : w.planes[static_cast<size_t>(p)].src;
        QPolygonF poly;
        for (const auto& c : q) poly << qp(c);
        if (poly.containsPoint(doc, Qt::OddEvenFill)) return p;
    }
    return -1;
}

bool CanvasWidget::perspectivePress(QPointF pos, Qt::KeyboardModifiers mods)
{
    TransformState::PerspectiveWarp& w = *tools_->transform.perspective;
    const QPointF doc = toDoc(pos);
    perspectiveDragStart_ = w.planes;
    perspectiveFrom_ = doc;
    perspectiveCorner_ = perspectiveCornerAt(pos);
    perspectivePlane_ = -1;
    perspectiveNew_ = false;
    if (perspectiveCorner_.first >= 0) {
        w.selected = perspectiveCorner_.first;
        update();
        emit transformChanged();
        return true;
    }
    if (w.warping) {
        // Maj + clic sur une arête : la redresser (horizontale si elle l'est presque, sinon verticale)
        if (mods & Qt::ShiftModifier)
            for (int p = 0; p < static_cast<int>(w.planes.size()); ++p)
                for (int k = 0; k < 4; ++k) {
                    const img::Quad& q = w.planes[static_cast<size_t>(p)].dst;
                    const QPointF a = qp(q[static_cast<size_t>(k)]), b = qp(q[static_cast<size_t>((k + 1) % 4)]);
                    if (segmentDistance(pos, fromDoc(a), fromDoc(b)) > kEdgeHit) continue;
                    std::vector<img::PerspectivePlane> planes = w.planes;
                    img::unifyPlanes(planes);
                    const auto groups = img::linkedCorners(planes);
                    const bool horizontal = std::abs(b.y() - a.y()) <= std::abs(b.x() - a.x());
                    const double value = horizontal ? (a.y() + b.y()) / 2 : (a.x() + b.x()) / 2;
                    for (int c : {k, (k + 1) % 4})
                        for (const auto& g : groups)
                            if (std::find(g.begin(), g.end(), std::pair{p, c}) != g.end())
                                for (const auto& [gp, gc] : g) planes[static_cast<size_t>(gp)].dst[static_cast<size_t>(gc)][horizontal ? 1 : 0] = value;
                    perspectiveSetPlanes(std::move(planes), p);
                    return false;
                }
        return false;
    }
    // Disposition : dans un plan, le déplacer ; ailleurs, en tracer un nouveau
    if (const int p = perspectivePlaneAt(doc); p >= 0) {
        w.selected = p;
        perspectivePlane_ = p;
        update();
        emit transformChanged();
        return true;
    }
    perspectiveNew_ = true;
    w.planes.push_back(img::PerspectivePlane::identity({{p2(doc), p2(doc), p2(doc), p2(doc)}}));
    w.selected = static_cast<int>(w.planes.size()) - 1;
    update();
    return true;
}

void CanvasWidget::perspectiveMove(QPointF pos, Qt::KeyboardModifiers)
{
    TransformState::PerspectiveWarp& w = *tools_->transform.perspective;
    const QPointF doc = toDoc(pos);
    const QPointF d = doc - perspectiveFrom_;
    w.planes = perspectiveDragStart_;
    if (perspectiveNew_) {
        const QPointF a = perspectiveFrom_;
        w.planes.push_back(img::PerspectivePlane::identity({{p2(a), p2({doc.x(), a.y()}), p2(doc), p2({a.x(), doc.y()})}}));
        w.selected = static_cast<int>(w.planes.size()) - 1;
    } else if (perspectiveCorner_.first >= 0) {
        // Le coin et ceux qui lui sont liés ; en Disposition la source bouge (l'arrivée avec elle)
        const auto groups = img::linkedCorners(w.planes);
        for (const auto& g : groups) {
            if (std::find(g.begin(), g.end(), perspectiveCorner_) == g.end()) continue;
            for (const auto& [gp, gc] : g) {
                img::PerspectivePlane& pl = w.planes[static_cast<size_t>(gp)];
                auto& dst = pl.dst[static_cast<size_t>(gc)];
                dst = {dst[0] + d.x(), dst[1] + d.y()};
                if (!w.warping) {
                    auto& src = pl.src[static_cast<size_t>(gc)];
                    src = {src[0] + d.x(), src[1] + d.y()};
                }
            }
        }
    } else if (perspectivePlane_ >= 0) {
        img::PerspectivePlane& pl = w.planes[static_cast<size_t>(perspectivePlane_)];
        for (size_t c = 0; c < 4; ++c) {
            pl.src[c] = {pl.src[c][0] + d.x(), pl.src[c][1] + d.y()};
            pl.dst[c] = {pl.dst[c][0] + d.x(), pl.dst[c][1] + d.y()};
        }
    }
    perspectivePreview_ = QImage();
    update();
    emit transformChanged();
}

void CanvasWidget::perspectiveRelease()
{
    TransformState::PerspectiveWarp& w = *tools_->transform.perspective;
    std::vector<img::PerspectivePlane> planes = w.planes;
    // Un plan trop petit (un simple clic) n'est pas gardé
    if (perspectiveNew_ && !planes.empty()) {
        const img::Quad& q = planes.back().src;
        if (std::abs(q[2][0] - q[0][0]) * zoom_ < 8 || std::abs(q[2][1] - q[0][1]) * zoom_ < 8) planes.pop_back();
    }
    // Disposition : les coins lâchés près du coin d'un autre plan s'y aimantent (et se lient)
    if (!w.warping && !planes.empty()) {
        const int moved = perspectiveNew_ ? static_cast<int>(planes.size()) - 1 : perspectiveCorner_.first >= 0 ? perspectiveCorner_.first : perspectivePlane_;
        if (moved >= 0 && moved < static_cast<int>(planes.size()))
            for (size_t c = 0; c < 4; ++c) {
                if (perspectiveCorner_.first >= 0 && !perspectiveNew_ && static_cast<int>(c) != perspectiveCorner_.second) continue;
                auto& mine = planes[static_cast<size_t>(moved)].src[c];
                double bestD = kSnap;
                std::optional<std::array<double, 2>> to;
                for (int p = 0; p < static_cast<int>(planes.size()); ++p) {
                    if (p == moved) continue;
                    for (const auto& o : planes[static_cast<size_t>(p)].src)
                        if (const double dd = QLineF(fromDoc(qp(o)), fromDoc(qp(mine))).length(); dd < bestD) bestD = dd, to = o;
                }
                if (to) mine = planes[static_cast<size_t>(moved)].dst[c] = *to;
            }
    }
    const std::vector<img::PerspectivePlane> before = perspectiveDragStart_;
    w.planes = before;
    perspectiveSetPlanes(std::move(planes), perspectiveNew_ ? static_cast<int>(before.size()) : w.selected);
    if (perspectiveNew_ && w.planes.size() == before.size()) w.selected = -1;
    perspectiveNew_ = false;
}

// Aperçu : en Disposition, l'image telle quelle et les plans en bleu ; en Déformation, l'image passée par les plans
void CanvasWidget::paintPerspective(QPainter& p, const QTransform& view)
{
    const TransformState::PerspectiveWarp& w = *tools_->transform.perspective;
    const img::Layer& layer = session_->floatingLayer();
    const QRect sr = session_->floatingRect();
    const QImage& src = session_->floatingImage();
    p.save();
    QImage shown = src;
    QRectF shownRect = sr;
    if (w.warping && !w.planes.empty()) {
        double k = std::min(1.0, zoom_);
        if (const double area = double(sr.width()) * sr.height() * k * k; area > 2e6) k *= std::sqrt(2e6 / area);
        k = std::max(k, 1e-3);
        if (perspectivePreview_.isNull() || perspectivePreviewScale_ != k) {
            perspectivePreviewScale_ = k;
            perspectivePreview_ = QImage();
            const auto map = img::PerspectiveMap::make(w.planes);
            if (map && !src.isNull()) {
                const int sw = std::max(1, int(std::lround(sr.width() * k))), sh = std::max(1, int(std::lround(sr.height() * k)));
                const double kx = double(sw) / sr.width(), ky = double(sh) / sr.height();
                const QImage scaled = (k == 1.0 ? src : src.scaled(sw, sh, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)).convertToFormat(QImage::Format_RGBA8888_Premultiplied);
                img::Layer l;
                const int ox = int(std::lround(sr.x() * kx)), oy = int(std::lround(sr.y() * ky));
                l.pixels.writeRect({ox, oy, sw, sh}, scaled.constBits(), scaled.bytesPerLine());
                const img::Layer out = img::forwardWarpedLayer(
                    l, {double(ox), double(oy), double(ox + sw), double(oy + sh)},
                    [&map, kx, ky](double x, double y) {
                        const auto [a, b] = map->map(x / kx, y / ky);
                        return std::pair{a * kx, b * ky};
                    },
                    img::Resample::Bilinear);
                const img::Rect b = out.bounds();
                if (!b.empty()) {
                    perspectivePreview_ = QImage(b.w, b.h, QImage::Format_RGBA8888_Premultiplied);
                    out.pixels.readRect(b.translated(-out.x, -out.y), perspectivePreview_.bits(), perspectivePreview_.bytesPerLine());
                    perspectivePreviewRect_ = QRectF(b.x / kx, b.y / ky, b.w / kx, b.h / ky);
                }
            }
        }
        shown = perspectivePreview_;
        shownRect = perspectivePreviewRect_;
    }
    if (layer.visible && !shown.isNull()) {
        p.setTransform(view);
        p.setOpacity(layer.opacity / 255.0);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        p.drawImage(shownRect, displayed(shown));
        p.resetTransform();
        p.setOpacity(1);
    }
    p.setRenderHint(QPainter::Antialiasing, true);
    // Plans : contour et grille (tiers), en bleu ; le plan choisi plus marqué ; coins en carrés
    for (int i = 0; i < static_cast<int>(w.planes.size()); ++i) {
        const img::PerspectivePlane& pl = w.planes[static_cast<size_t>(i)];
        const bool chosen = i == w.selected;
        const auto at = [&](double u, double v) { return fromDoc(qp(img::planePoint(pl, u, v, w.warping))); };
        p.setPen(QPen(QColor(80, 160, 255, chosen ? 230 : 160), 1));
        for (double t : {1.0 / 3, 2.0 / 3}) {
            p.drawLine(at(t, 0), at(t, 1));
            p.drawLine(at(0, t), at(1, t));
        }
        const img::Quad& q = w.warping ? pl.dst : pl.src;
        QPolygonF outline;
        for (const auto& c : q) outline << fromDoc(qp(c));
        p.setPen(QPen(QColor(40, 120, 255), chosen ? 2 : 1.4));
        p.setBrush(Qt::NoBrush);
        p.drawPolygon(outline);
        p.setPen(QPen(QColor(20, 60, 160), 1));
        p.setBrush(Qt::white);
        for (const QPointF& c : outline) p.drawRect(QRectF(c - QPointF(3.5, 3.5), QSizeF(7, 7)));
    }
    p.restore();
}

// Edition › Déformation de perspective sur le canevas (règles de PhotoCraft) :
// - Disposition : glisser sur l'image trace un plan ; ses coins se glissent sur les lignes de fuite de l'image ;
//   un coin lâché près du coin d'un autre plan s'y aimante, ce qui lie les deux plans par cette arête. Glisser
//   dans un plan le déplace ; Suppr retire le plan choisi.
// - Déformation : glisser un coin (les coins liés bougent ensemble) ; l'image suit. Maj + clic sur une arête la
//   redresse ; les boutons de la barre d'options redressent les arêtes presque verticales, presque horizontales,
//   ou les deux.
// Page suivante et précédente parcourent les coins. Les flèches déplacent la poignée choisie.
// Échap abandonne le glisser en cours ou, entre deux gestes, la déformation. Le calcul est celui du cœur,
// core/perspectivewarp.h.
#include "canvaswidget.h"

#include "session.h"
#include "core/geometry.h"
#include "core/smartwarp.h"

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

bool onHandle(int handle, int corner)
{
    if (handle < 0) return true;
    if (handle < 4) return corner == handle;
    return corner == handle - 4 || corner == (handle - 3) % 4;
}

void moveHandle(std::vector<img::PerspectivePlane>& planes, int selected, int handle, QPointF delta, bool warping)
{
    if (selected < 0 || selected >= static_cast<int>(planes.size())) return;
    const auto move = [&](int p, int c) {
        auto& pl = planes[size_t(p)];
        auto& dst = pl.dst[size_t(c)];
        dst = p2(qp(dst) + delta);
        if (!warping) {
            auto& src = pl.src[size_t(c)];
            src = p2(qp(src) + delta);
        }
    };
    if (handle < 0) {
        // Glisser l'intérieur du plan en Disposition le détache des autres.
        if (!warping)
            for (int c = 0; c < 4; ++c) move(selected, c);
        return;
    }
    for (const auto& group : img::linkedCorners(planes)) {
        const auto chosen = [&](const auto& c) { return c.first == selected && onHandle(handle, c.second); };
        if (std::any_of(group.begin(), group.end(), chosen))
            for (const auto& [p, c] : group) move(p, c);
    }
}

} // namespace

bool CanvasWidget::isPerspectiveWarping() const { return isTransforming() && tools_->transform.perspective.has_value(); }

bool CanvasWidget::beginPerspectiveWarp(int replace)
{
    if (isTransforming() || drag_ != Drag::None || stroke_ || !session_->canPuppetWarp(replace < 0)) return false;
    if (polygon_) cancelPolygon();
    // Le calque entier et son masque lié, quelle que soit la sélection, qui reste (PhotoCraft #25055)
    const img::Layer* active = session_->doc().activeLayer();
    if (active && active->smart ? !session_->beginSmartWarp(QLatin1String(img::kPerspectiveFilter), replace) : !session_->beginTransform(false, true)) return false;
    TransformState& t = tools_->transform;
    t.start(QRectF(session_->floatingRect()));
    transformMode_ = TransformMode::Free;
    t.perspective = TransformState::PerspectiveWarp{};
    if (session_->smartWarping())
        if (auto saved = img::savedPerspective(session_->openedSmartWarp())) {
            t.method = saved->method;
            t.methodPicked = true;
            t.perspective->warping = !saved->planes.empty();
            t.perspective->opened.emplace(saved->planes, transformMethod());
            t.perspective->planes = std::move(saved->planes);
        }
    perspectiveHandle_ = -1;
    perspectivePreview_ = QImage();
    cropEdited_ = false;
    if (!t.perspective->warping) emit message(tr("Tracez des plans qui suivent les lignes de l'image, puis passez en mode Déformation."));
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
    if (w.selected != selected) perspectiveHandle_ = -1;
    w.selected = selected >= 0 && selected < static_cast<int>(w.planes.size()) ? selected : -1;
    if (w.selected < 0) perspectiveHandle_ = -1;
    perspectivePreview_ = QImage();
    update();
    emit transformChanged();
}

void CanvasWidget::perspectiveSetMode(bool warping)
{
    if (!isPerspectiveWarping()) return;
    TransformState::PerspectiveWarp& w = *tools_->transform.perspective;
    if (w.warping == warping) return;
    if (drag_ == Drag::PerspectiveWarp) perspectiveCancelDrag();
    if (warping && w.planes.empty()) return;
    w.warping = warping;
    if (warping && perspectiveHandle_ >= 4) perspectiveHandle_ = -1;
    perspectivePreview_ = QImage();
    updateCursorShape();
    update();
    emit transformChanged();
}

void CanvasWidget::perspectiveStraighten(img::Straighten how)
{
    if (!isPerspectiveWarping()) return;
    if (drag_ == Drag::PerspectiveWarp) perspectiveCancelDrag();
    if (tools_->transform.perspective->planes.empty()) return;
    std::vector<img::PerspectivePlane> planes = tools_->transform.perspective->planes;
    img::straightenPlanes(planes, how);
    tools_->transform.perspective->warping = true;
    if (perspectiveHandle_ >= 4) perspectiveHandle_ = -1;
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
    if (!isPerspectiveWarping()) return false;
    if (drag_ == Drag::PerspectiveWarp) {
        perspectiveCancelDrag();
        return true;
    }
    if (tools_->transform.perspective->undo.empty()) return false;
    TransformState::PerspectiveWarp& w = *tools_->transform.perspective;
    w.redo.push_back(w.planes);
    w.planes = std::move(w.undo.back());
    w.undo.pop_back();
    if (w.selected >= static_cast<int>(w.planes.size())) {
        w.selected = -1;
        perspectiveHandle_ = -1;
    }
    perspectivePreview_ = QImage();
    update();
    emit transformChanged();
    return true;
}

bool CanvasWidget::perspectiveRedo()
{
    if (!isPerspectiveWarping() || tools_->transform.perspective->redo.empty()) return false;
    if (drag_ == Drag::PerspectiveWarp) perspectiveCancelDrag();
    TransformState::PerspectiveWarp& w = *tools_->transform.perspective;
    w.undo.push_back(w.planes);
    w.planes = std::move(w.redo.back());
    w.redo.pop_back();
    if (w.selected >= static_cast<int>(w.planes.size())) {
        w.selected = -1;
        perspectiveHandle_ = -1;
    }
    perspectivePreview_ = QImage();
    update();
    emit transformChanged();
    return true;
}

// Les coins ont priorité sur les poignées des arêtes, même dans un plan très étroit.
std::pair<int, int> CanvasWidget::perspectiveHandleAt(QPointF pos) const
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
    if (!w.warping && best.first < 0)
        for (int p = 0; p < static_cast<int>(w.planes.size()); ++p) {
            const auto& q = w.planes[size_t(p)].src;
            for (int c = 0; c < 4; ++c) {
                const QPointF mid = (qp(q[size_t(c)]) + qp(q[size_t((c + 1) % 4)])) / 2;
                const double d = QLineF(fromDoc(mid), pos).length() - (p == w.selected ? 0.5 : 0.0);
                if (d <= bestD) best = {p, c + 4}, bestD = d;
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

void CanvasWidget::perspectiveNextCorner(int direction)
{
    auto& w = *tools_->transform.perspective;
    const int count = 4 * int(w.planes.size());
    if (!count) return;
    int index;
    if (w.selected < 0) index = direction > 0 ? 0 : count - 1;
    else if (perspectiveHandle_ < 0) index = 4 * w.selected + (direction > 0 ? 0 : 3);
    else index = (4 * w.selected + perspectiveHandle_ % 4 + direction + count) % count;
    w.selected = index / 4;
    perspectiveHandle_ = index % 4;
    update();
    emit transformChanged();
}

void CanvasWidget::perspectiveNudge(QPoint delta)
{
    const auto& w = *tools_->transform.perspective;
    if (w.selected < 0 || (w.warping && perspectiveHandle_ < 0)) return;
    auto planes = w.planes;
    moveHandle(planes, w.selected, perspectiveHandle_, nudgeInView(delta), w.warping);
    perspectiveSetPlanes(std::move(planes), w.selected);
}

void CanvasWidget::perspectiveCancelDrag()
{
    auto& w = *tools_->transform.perspective;
    w.planes = std::move(perspectiveDragStart_);
    w.selected = perspectiveFocusBefore_.first;
    perspectiveHandle_ = perspectiveFocusBefore_.second;
    perspectiveNew_ = false;
    drag_ = Drag::None;
    perspectivePreview_ = {};
    updateCursorShape();
    update();
    emit transformChanged();
}

bool CanvasWidget::perspectivePress(QPointF pos, Qt::KeyboardModifiers mods)
{
    TransformState::PerspectiveWarp& w = *tools_->transform.perspective;
    const QPointF doc = toDoc(pos);
    perspectiveDragStart_ = w.planes;
    perspectiveFrom_ = doc;
    perspectiveFocusBefore_ = {w.selected, perspectiveHandle_};
    perspectiveNew_ = false;
    const auto [plane, handle] = perspectiveHandleAt(pos);
    if (plane >= 0) {
        w.selected = plane;
        perspectiveHandle_ = handle;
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
    perspectiveHandle_ = -1;
    // Disposition : dans un plan, le déplacer ; ailleurs, en tracer un nouveau
    if (const int p = perspectivePlaneAt(doc); p >= 0) {
        w.selected = p;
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
    } else moveHandle(w.planes, w.selected, perspectiveHandle_, d, w.warping);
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
    if (!w.warping && !planes.empty() && planes != perspectiveDragStart_) {
        const int moved = w.selected;
        if (moved >= 0 && moved < static_cast<int>(planes.size()))
            for (size_t c = 0; c < 4; ++c) {
                if (!onHandle(perspectiveHandle_, static_cast<int>(c))) continue;
                auto& mine = planes[static_cast<size_t>(moved)].src[c];
                double bestD = kSnap;
                std::optional<std::pair<int, size_t>> to;
                for (int p = 0; p < static_cast<int>(planes.size()); ++p) {
                    if (p == moved) continue;
                    const auto& q = planes[size_t(p)].src;
                    for (size_t j = 0; j < q.size(); ++j) {
                        const double d = QLineF(fromDoc(qp(q[j])), fromDoc(qp(mine))).length();
                        if (d < bestD) bestD = d, to = {p, j};
                    }
                }
                if (to) {
                    // Au retour en Disposition, garder la déformation du coin auquel on se lie.
                    const auto& other = planes[size_t(to->first)];
                    mine = other.src[to->second];
                    planes[size_t(moved)].dst[c] = other.dst[to->second];
                }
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
                    session_->maskSmartWarp(perspectivePreview_, perspectivePreviewRect_);
                }
            }
        }
        shown = perspectivePreview_;
        shownRect = perspectivePreviewRect_;
    }
    if (layer.visible && !shown.isNull()) {
        p.save();
        p.setTransform(view, true); // la vue tournée garde sa rotation
        p.setClipRect(session_->docRect(), Qt::IntersectClip); // au-delà du document, seules les poignées (PhotoCraft #2027)
        p.setOpacity(layer.opacity / 255.0);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        p.drawImage(shownRect, displayed(shown));
        p.restore();
    }
    // Grille et repères par-dessus l'aperçu, sous la boîte (PhotoCraft #5086, #7781)
    paintGrid(p, rect());
    paintTileBounds(p);
    paintGuides(p);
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
        for (int c = 0; c < 4; ++c) {
            p.drawRect(QRectF(outline[c] - QPointF(3.5, 3.5), QSizeF(7, 7)));
            if (!w.warping) p.drawEllipse((outline[c] + outline[(c + 1) % 4]) / 2, 3.5, 3.5);
        }
    }
    if (w.selected >= 0 && perspectiveHandle_ >= 0) {
        const auto& pl = w.planes[size_t(w.selected)];
        const auto& q = w.warping ? pl.dst : pl.src;
        const int c = perspectiveHandle_ % 4;
        QPointF point = qp(q[size_t(c)]);
        if (perspectiveHandle_ >= 4) point = (point + qp(q[size_t((c + 1) % 4)])) / 2;
        p.setBrush(QColor(35, 115, 245));
        p.setPen(QPen(Qt::white, 1.5));
        p.drawEllipse(fromDoc(point), 5, 5);
    }
    p.restore();
}

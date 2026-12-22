// Contour du tracé. La forme de l’outil choisi suit chaque composant sans lissage à main levée.
// Les sous-tracés forment une seule étape d’historique (PhotoCraft, vector_cmds/paths.rs).
#include "canvaswidget.h"

#include "pathdialogs.h"

#include <QScopedValueRollback>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace {

// Les sommets seuls donneraient une pression nulle aux deux bouts d’un segment droit.
// Échantillonner à peu près tous les pixels, en gardant les sommets et les angles du tracé.
template<class Point>
void followPath(const std::vector<img::PathPoint>& points, bool simulate, Point paint)
{
    const auto length = [](const img::PathPoint& a, const img::PathPoint& b) { return std::hypot(b.x - a.x, b.y - a.y); };
    double total = 0;
    if (simulate)
        for (size_t i = 1; i < points.size(); ++i) total += length(points[i - 1], points[i]);
    if (total <= 0 || !std::isfinite(total)) {
        for (const auto& p : points) paint(QPointF(p.x, p.y), 1.f);
        return;
    }
    constexpr double limit = 200000;
    const double step = std::max(1.0, total / limit);
    double walked = 0;
    for (size_t i = 1; i < points.size(); ++i) {
        const auto& a = points[i - 1];
        const auto& b = points[i];
        const double len = length(a, b);
        const int n = static_cast<int>(std::clamp(std::ceil(len / step), 1.0, limit));
        for (int j = 0; j < n; ++j) {
            const double t = double(j) / n;
            const double u = (walked + t * len) / total;
            paint(QPointF(std::lerp(a.x, b.x, t), std::lerp(a.y, b.y, t)), static_cast<float>(std::sin(std::numbers::pi * u)));
        }
        walked += len;
    }
    paint(QPointF(points.back().x, points.back().y), 0.f);
}

} // namespace

bool CanvasWidget::strokePath(const img::Path& path, Tool tool, bool simulatePressure)
{
    auto* layer = session_->doc().activeLayer();
    if (drag_ != Drag::None || isStroking() || !layer || !session_->paintTarget() || session_->targetLocked() || !PathStrokeChoice::accepts(tool)) return false;
    if (!session_->grayTarget()) {
        const auto reason = formatRefusal(tool, session_->doc().color.format);
        if (!reason.isEmpty() && !(tool == Tool::PatternStamp && ownPalette())) {
            emit refused(reason);
            return false;
        }
    }

    // Les changements de source, de réservoir et de forme restent propres au contour.
    ToolState local = *tools_;
    local.tool = tool;
    local.ignoreSymmetry = true;
    local.autoErase = false;
    local.eraseToHistory = false;
    local.eraserMode = EraserMode::Brush;
    local.activeBrush().smoothing.enabled = false;
    local.activeBrush().smoothing.amount = 0;
    if (tool == Tool::Pencil) local.pencil.hardness = 1;
    const auto before = session_->paintTarget()->pixels;
    const bool background = layer->background;
    const QScopedValueRollback keepEnd(strokeEnd_);
    const QScopedValueRollback keepChain(autoEraseChain_);
    // Chaque point porte sa pression, simulée ou pleine : une Pose du pinceau ne la remplace que si sa case est cochée
    const QScopedValueRollback<img::PenPose> keepPose(pose_, img::PenPose{.pen = true});
    for (const auto& part : path.subpaths) {
        auto points = img::flatten(part, 0.1);
        if (points.empty()) continue;
        if (part.closed) points.push_back(points.front());
        const QScopedValueRollback<ToolState*> keepTool(tools_, &local);
        bool first = true;
        img::Rect changed;
        followPath(points, simulatePressure, [&](QPointF at, float pressure) {
            if (first) {
                first = false;
                beginPaint(layer, at, pressure, Qt::NoModifier, false);
            } else if (drag_ == Drag::Paint) {
                changed = changed.united(paintStep(static_cast<float>(at.x()), static_cast<float>(at.y()), pressure, pose_));
            }
        });
        if (drag_ != Drag::Paint) break; // source de duplication ou d’historique absente
        drag_ = Drag::None;
        if (!changed.empty()) session_->notifyPixels(toQRect(changed));
        finishPaint(false);
    }
    if (background == layer->background && before.sameTiles(session_->paintTarget()->pixels)) return false;
    session_->commit(tr("Contour du tracé"), img::History::Change::PixelEdit);
    return true;
}

// Contour du tracé. La forme de l’outil choisi suit chaque composant sans lissage à main levée.
// Les sous-tracés forment une seule étape d’historique (PhotoCraft, vector_cmds/paths.rs).
#include "canvaswidget.h"

#include "actionrecorder.h"
#include "pathdialogs.h"
#include "toolpresets.h"

#include <QDataStream>
#include <QIODevice>
#include <QScopedValueRollback>

#include <algorithm>
#include <cmath>

namespace {

// Les sommets seuls donneraient une pression nulle aux deux bouts d’un segment droit.
// Échantillonner à peu près tous les pixels, en gardant les sommets et les angles du tracé. La pression monte en ligne droite
// de 0 au début à 1 au milieu, puis redescend de même (PhotoCraft #29320).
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
            paint(QPointF(std::lerp(a.x, b.x, t), std::lerp(a.y, b.y, t)), static_cast<float>(2 * std::min(u, 1 - u)));
        }
        walked += len;
    }
    paint(QPointF(points.back().x, points.back().y), 0.f);
}

} // namespace

bool CanvasWidget::strokePath(const img::Path& path, Tool tool, bool simulatePressure)
{
    if (const QString why = inkRefusal(tool, {}, false); !why.isEmpty()) {
        emit refused(why);
        return false;
    }
    if (session_->allInks() && !session_->inkPass()) return session_->eachInk([&] { return strokePath(path, tool, simulatePressure); });
    auto* layer = session_->doc().activeLayer();
    if (drag_ != Drag::None || isStroking() || !layer || !session_->paintTarget() || session_->targetLocked() || !PathStrokeChoice::accepts(tool) || session_->refusedBeforeClip()) return false;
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
    if (tool == Tool::Pencil) { // les pixels francs du Crayon, à plein flux (PhotoCraft #27179)
        local.pencil.hardness = local.pencil.flow = 1;
        local.pencil.pressureFlow = false;
        local.pencil.transfer.flow = {};
    }
    const auto before = session_->paintTarget()->pixels;
    const bool background = layer->background;
    const QScopedValueRollback keepEnd(strokeEnd_);
    const QScopedValueRollback keepSteps(strokeStepsBack_);
    const QScopedValueRollback keepBreaks(strokeBreaks_);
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

// ---------------------------------------------------------------- traits d'une action

namespace {
constexpr qint32 kTapeVersion = 2; // 1 : sans la graine ni les heures
constexpr int kMaxTape = 1 << 20; // points d'un trait relu
bool taped(Tool t) { return PathStrokeChoice::accepts(t) || t == Tool::ArtHistoryBrush; }
}

// « Permettre l'enregistrement d'outil » : le trait garde ses réglages, ses couleurs et ses points déjà lissés
void CanvasWidget::startTape(QPointF at, double pressure, Qt::KeyboardModifiers mods, bool eraserTip)
{
    tape_.reset();
    tapeKept_ = recorder::strokes() && !eraserTip && taped(tools_->tool);
    if (!tapeKept_ && !session_->allInks()) return;
    tape_.emplace();
    tapeAlt_ = mods & Qt::AltModifier;
    tapeTip_ = eraserTip;
    tape_->push_back({at, static_cast<float>(pressure), pose_, 0, 0});
}

void CanvasWidget::recordTape()
{
    const auto tape = std::exchange(tape_, std::nullopt);
    if (!tape || !tapeKept_ || !recorder::on()) return;
    QByteArray bytes;
    QDataStream out(&bytes, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);
    out << kTapeVersion << qint32(tools_->tool) << tapeAlt_ << captureToolOptions(*tools_, tools_->tool) << tools_->foreground << tools_->background << qint32(tape->size()) << strokeSeed_;
    for (const TapePoint& p : *tape) out << p.at << p.pressure << p.pose.tiltX << p.pose.tiltY << p.pose.rotation << p.pose.wheel << p.pose.pen << p.ms << p.held;
    recorder::add({.kind = recorder::Kind::PaintStroke, .v = {double(tools_->tool)}, .text = qCompress(bytes).toBase64().toStdString()});
}

void CanvasWidget::replayOnInks()
{
    const auto tape = tape_;
    if (!tape || tape->empty()) return;
    img::Layer none, *layer = session_->doc().activeLayer();
    ToolState local = *tools_;
    local.activeBrush().smoothing.enabled = false; // les points le sont déjà
    const QScopedValueRollback keepEnd(strokeEnd_);
    const QScopedValueRollback keepSteps(strokeStepsBack_);
    const QScopedValueRollback keepBreaks(strokeBreaks_);
    const QScopedValueRollback keepPose(pose_);
    const QScopedValueRollback keepLabel(strokeLabel_);
    const QScopedValueRollback keepOffset(cloneOffset_);
    const QScopedValueRollback<ToolState*> keepTool(tools_, &local);
    const QScopedValueRollback<std::optional<double>> keepClock(playedMs_, 0);
    const QScopedValueRollback keepSeed(playedSeed_, std::optional(strokeSeed_));
    tape_.reset();
    session_->otherInks([&] {
        if (inkLoad_) local.mixerState = *inkLoad_;
        for (size_t i = 0; i < tape->size(); ++i) {
            const TapePoint& p = (*tape)[i];
            pose_ = p.pose;
            playedMs_ = p.ms;
            if (i == 0) beginPaint(layer ? layer : &none, p.at, p.pressure, tapeAlt_ ? Qt::AltModifier : Qt::NoModifier, tapeTip_);
            else if (drag_ == Drag::Paint) paintSegment(static_cast<float>(p.at.x()), static_cast<float>(p.at.y()), p.pressure, p.pose);
            if (drag_ != Drag::Paint) return;
            if (p.held > p.ms) holdAirbrush(p.held);
        }
        airTimer_.stop();
        drag_ = Drag::None;
        finishPaint(false);
    });
    drag_ = Drag::None;
    tape_ = tape;
}

bool CanvasWidget::playTape(const std::string& text)
{
    if (session_->allInks() && !session_->inkPass()) return session_->eachInk([&] { return playTape(text); });
    img::Layer* layer = session_->doc().activeLayer();
    if (drag_ != Drag::None || isStroking() || !layer || !session_->paintTarget() || session_->targetLocked() || session_->refusedBeforeClip()) return false;
    const QByteArray bytes = qUncompress(QByteArray::fromBase64(QByteArray::fromStdString(text)));
    QDataStream in(bytes);
    in.setVersion(QDataStream::Qt_6_0);
    qint32 version = 0, tool = 0, count = 0;
    bool alt = false;
    QVariantMap options;
    ToolState local = *tools_;
    in >> version >> tool >> alt >> options >> local.foreground >> local.background >> count;
    if (in.status() != QDataStream::Ok || version < 1 || version > kTapeVersion || count < 1 || count > kMaxTape || !taped(static_cast<Tool>(tool))) return false;
    local.tool = static_cast<Tool>(tool);
    if (!session_->grayTarget() && !formatRefusal(local.tool, session_->doc().color.format).isEmpty()) return false;
    quint64 seed = 0;
    if (version > 1) in >> seed;
    applyToolOptions(local, local.tool, options);
    local.activeBrush().smoothing.enabled = false; // les points le sont déjà
    const QScopedValueRollback keepEnd(strokeEnd_);
    const QScopedValueRollback keepSteps(strokeStepsBack_);
    const QScopedValueRollback keepBreaks(strokeBreaks_);
    const QScopedValueRollback keepPose(pose_);
    const QScopedValueRollback<ToolState*> keepTool(tools_, &local);
    const QScopedValueRollback<std::optional<double>> keepClock(playedMs_, 0);
    const QScopedValueRollback keepSeed(playedSeed_, version > 1 ? std::optional(seed) : std::nullopt);
    for (qint32 i = 0; i < count; ++i) {
        TapePoint p;
        in >> p.at >> p.pressure >> p.pose.tiltX >> p.pose.tiltY >> p.pose.rotation >> p.pose.wheel >> p.pose.pen;
        if (version > 1) in >> p.ms >> p.held;
        if (in.status() != QDataStream::Ok || !std::isfinite(p.at.x()) || !std::isfinite(p.at.y())) break;
        pose_ = p.pose;
        playedMs_ = p.ms;
        if (i == 0) beginPaint(layer, p.at, p.pressure, alt ? Qt::AltModifier : Qt::NoModifier, false);
        else if (drag_ == Drag::Paint) paintSegment(static_cast<float>(p.at.x()), static_cast<float>(p.at.y()), p.pressure, p.pose);
        if (drag_ != Drag::Paint) return false; // source de duplication absente, par exemple
        if (p.held > p.ms) holdAirbrush(p.held); // l'aérographe a continué sur place
    }
    airTimer_.stop();
    drag_ = Drag::None;
    finishPaint(true);
    return true;
}

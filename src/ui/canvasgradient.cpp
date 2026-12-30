// Dégradé dynamique (outil Dégradé, mode Dégradé ; PhotoCraft gradient_ui/{tool,live_overlay}.rs et le GradientOverlay de
// craft) : un tracé pose un calque de remplissage Dégradé, ou redessine le calque Dégradé choisi ; la ligne de ce calque se
// montre sur l'image avec son début, sa fin, ses arrêts de couleur et ses milieux, qui se tirent. Chaque geste montre son
// effet en direct et ne laisse qu'un état d'historique, nommé comme dans la référence.
#include "canvaswidget.h"

#include "actionrecorder.h"
#include "colorpicker.h"
#include "gradientpicker.h"
#include "patternpicker.h"
#include "shapepicker.h"
#include "toolcolor.h"
#include "core/artboard.h"
#include "core/base64.h"
#include "core/document.h"

#include <QCoreApplication>
#include <QDropEvent>
#include <QMimeData>
#include <QKeyEvent>
#include <QLineF>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>

#include <cmath>

namespace {

// Zones de prise, en points d'écran à tout zoom (PhotoCraft #17496, #17497 ; craft gradient_overlay/parts.rs)
constexpr double kEndReach = 22;    // autour de la fin
constexpr double kStartReach = 10;  // autour du début (portée d'une grande marque du thème)
constexpr double kStopReach = 22;   // autour d'un arrêt qui n'est pas à un bout
constexpr double kMarkReach = 8;    // autour d'un arrêt posé sur un bout
constexpr double kLineBand = 7;     // de chaque côté de la ligne
constexpr double kRingReach = 4;    // de chaque côté du cercle du radial (LINE_REACH)
constexpr double kMidOff = 18, kMidNear = 10, kMidFar = 30, kMidHalf = 9; // losange d'un milieu, au-dessus de la ligne
constexpr double kAddReach = 23, kAddBefore = 22; // bande où un clic ajoute un arrêt
constexpr double kTearOff = 100;    // un arrêt tiré à 100 points de la ligne en est arraché (#17498)
constexpr double kAngleEndOffset = 50; // fin d'un angulaire, au-delà de son cercle (#18677)
constexpr double kAngleMidInset = 20, kDiamond = 5; // milieux d'un angulaire : en retrait du cercle, petits losanges
constexpr double kMinDrag = 4;      // le glisser commence à 4 points d'écran de l'appui (#17520)
constexpr double kPi = 3.141592653589793;

double length(QPointF v) { return std::hypot(v.x(), v.y()); }
img::GradientPoint pt(QPointF p) { return {p.x(), p.y()}; }
QPointF qpt(img::GradientPoint p) { return {p[0], p[1]}; }

// Direction de la ligne et normale du côté qui regarde le haut de l'écran (craft, parts::axes)
std::pair<QPointF, QPointF> axes(QPointF s, QPointF e)
{
    const QPointF d = e - s;
    const double len = length(d);
    QPointF dir(1, 0), up(0, -1);
    if (std::isfinite(len) && len > 0) {
        dir = d / len;
        up = QPointF(dir.y(), -dir.x());
    }
    if (up.y() > 0 || (up.y() == 0 && up.x() > 0)) up = -up;
    return {dir, up};
}

// La ligne d'un dégradé à l'écran : son début, sa fin, le point où se tient la fin (au-delà du cercle pour l'angulaire)
struct Screen {
    QPointF s, e, end, ratioHandle;
    double ratio = 1;

    // Ramener la position sur le cercle avant de mesurer le changement de rayon.
    double radiusAt(QPointF p) const
    {
        const double r = length(e - s);
        if (ratio == 1 || r == 0) return length(p - s);
        const QPointF d = (e - s) / r;
        return std::hypot(QPointF::dotProduct(p - s, d), ratio * QPointF::dotProduct(p - s, {d.y(), -d.x()}));
    }

    bool angle = false, reverse = false;
    img::GradientType style = img::GradientType::Linear;
    bool opacity = false;
    std::vector<img::LiveStop> stops;
};

QPointF markerAt(const Screen& v, float location, bool midpoint)
{
    const double t = v.reverse ? 1 - location : location;
    if (!v.angle) return v.s + (v.e - v.s) * t;
    if (!midpoint && t >= 1) return v.end;
    const QPointF ray = v.e - v.s;
    const double len = length(ray);
    const double inset = midpoint ? std::min(kAngleMidInset, std::max(len - (kStartReach + kDiamond), 0.0)) : 0;
    const double r = std::max(len - inset, 0.0), a = std::atan2(ray.y(), ray.x()) + t * 2 * kPi;
    return v.s + QPointF(std::cos(a), std::sin(a)) * r;
}

QPolygonF midpointShape(const Screen& v, QPointF at)
{
    if (v.angle) return QPolygonF({at + QPointF(kDiamond, 0), at + QPointF(0, kDiamond), at - QPointF(kDiamond, 0), at - QPointF(0, kDiamond)});
    const auto [dir, up] = axes(v.s, v.e);
    return QPolygonF({at + up * kMidNear, at + up * kMidOff + dir * kMidHalf, at + up * kMidFar, at + up * kMidOff - dir * kMidHalf});
}

std::optional<float> midpointOf(const Screen& v, int i)
{
    if (v.opacity || i < 0 || i + 1 >= static_cast<int>(v.stops.size())) return std::nullopt;
    const img::LiveStop &a = v.stops[static_cast<size_t>(i)], &b = v.stops[static_cast<size_t>(i + 1)];
    if (b.location - a.location <= 0.001f) return std::nullopt;
    return a.location + a.midpoint * (b.location - a.location);
}

// Position sur le dégradé la plus proche d'un point d'écran, et la distance à la ligne (craft, pointer::located)
std::pair<float, double> located(const Screen& v, QPointF p)
{
    if (v.angle) {
        const QPointF ray = v.e - v.s, at = p - v.s;
        double t = std::atan2(at.y(), at.x()) - std::atan2(ray.y(), ray.x());
        t = std::fmod(t, 2 * kPi);
        if (t < 0) t += 2 * kPi;
        t /= 2 * kPi;
        return {static_cast<float>(v.reverse ? 1 - t : t), std::abs(length(at) - length(ray))};
    }
    const auto [u, d] = img::projectOnLine(pt(v.s), pt(v.e), pt(p));
    return {static_cast<float>(v.reverse ? 1 - u : u), d};
}

QString label(const char* text) { return QCoreApplication::translate("CanvasWidget", text); }

// Ce que garde l'étape d'un geste sur la ligne : la ligne, ses arrêts et son rapport (PhotoCraft, live_overlay::set_params)
constexpr int kLineEdit = recorder::Op::Line | recorder::Op::Stops | recorder::Op::Ratio;

bool sameFill(const img::FillContent& a, const img::FillContent& b) { return img::encodeFill(a) == img::encodeFill(b); }

} // namespace

// ---------------------------------------------------------------- mode et cible

bool CanvasWidget::liveGradientForced() const
{
    const img::Document& d = session_->doc();
    const int i = d.activeOrNone();
    if (i < 0 || session_->alphaTarget() >= 0 || session_->inQuickMask() || session_->editingMask() || session_->editingVectorMask()) return false;
    const img::Layer& l = d.layer(i);
    return l.fill && l.fill->kind == img::FillContent::Kind::Gradient && !l.shape && d.shown(i) && l.allLocks() == 0;
}

bool CanvasWidget::gradientMaskControls() const { return session_->editingMask(); }

bool CanvasWidget::liveGradientMode() const
{
    if (tools_->tool != Tool::Gradient || (tools_->gradient.classic && !liveGradientForced())) return false;
    return session_->alphaTarget() < 0 && !session_->inQuickMask() && !session_->editingMask();
}

int CanvasWidget::liveGradientLayer() const
{
    if (!liveGradientMode()) return -1;
    const img::Document& d = session_->doc();
    const int i = d.activeOrNone();
    if (i < 0) return -1;
    const img::Layer& l = d.layer(i);
    return l.fill && l.fill->kind == img::FillContent::Kind::Gradient && !l.shape && d.shown(i) ? i : -1;
}

CanvasWidget::LiveGradientStop CanvasWidget::liveGradientSelection() const
{
    if (liveGradientLayer() < 0) return {};
    const auto sel = session_->gradientSelection();
    return sel.opacity == gradientOpacityStops() && !(sel.opacity && sel.midpoint) ? sel : LiveGradientStop{};
}

void CanvasWidget::setLiveGradientSelection(LiveGradientStop stop)
{
    stop.opacity = gradientOpacityStops();
    session_->selectGradientStop(stop);
}

void CanvasWidget::setGradientOpacityStops(bool on)
{
    if (on == gradientOpacityStops()) return;
    tools_->gradientOpacityStops = on;
    const int layer = session_->doc().activeOrNone();
    if (layer >= 0 && session_->doc().layer(layer).fill) {
        const auto sel = session_->gradientSelection();
        if (sel.opacity != on || sel.midpoint) {
            // Le changement de rangée garde l'arrêt à la même position, s'il existe.
            const auto& fill = *session_->doc().layer(layer).fill;
            int index = -1;
            if (sel.index >= 0 && !sel.midpoint) {
                const float t = img::liveStops(fill, sel.opacity)[static_cast<size_t>(sel.index)].location;
                const auto row = img::liveStops(fill, on);
                for (size_t i = 0; i < row.size(); ++i)
                    if (std::abs(t - row[i].location) < 1.e-4f) {
                        index = static_cast<int>(i);
                        break;
                    }
            }
            setLiveGradientSelection({false, index});
            liveFocus_ = index < 0 ? LiveHit{} : LiveHit{LivePart::Stop, index};
        }
    }
    update();
}

// ---------------------------------------------------------------- géométrie à l'écran

namespace {
Screen screenOf(const CanvasWidget& c, const img::FillContent& f, img::Rect frame)
{
    const img::GradientLine line = img::gradientHandles(f, frame);
    Screen v;
    v.s = c.fromDoc(qpt(line.start));
    v.e = c.fromDoc(qpt(line.end));
    v.style = f.style;
    if (img::hasGradientRatio(f.style)) {
        v.ratio = img::validGradientRatio(f.aspectRatio);
        v.ratioHandle = c.fromDoc(qpt(img::gradientRatioHandle(line, f.aspectRatio)));
    }
    v.angle = f.style == img::GradientType::Angle;
    v.reverse = f.reverse;
    v.end = v.e;
    if (v.angle) {
        const QPointF ray = v.e - v.s;
        const double len = length(ray);
        v.end = v.s + (len > 0 ? ray / len : QPointF(1, 0)) * (len + kAngleEndOffset);
    }
    v.opacity = c.gradientOpacityStops();
    v.stops = img::liveStops(f, v.opacity);
    return v;
}
} // namespace

QPointF CanvasWidget::liveGradientPoint(int part, int index) const
{
    const int i = liveGradientLayer();
    if (i < 0) return {};
    const img::Layer& l = session_->doc().layer(i);
    const Screen v = screenOf(*this, *l.fill, img::fillFrame(l, session_->doc().bounds()));
    switch (part) {
    case 0: return v.s;
    case 1: return v.end;
    case 4: return v.ratioHandle;
    case 2: return index >= 0 && index < static_cast<int>(v.stops.size()) ? markerAt(v, v.stops[static_cast<size_t>(index)].location, false) : QPointF();
    default:
        if (const auto m = midpointOf(v, index)) {
            const QPolygonF shape = midpointShape(v, markerAt(v, *m, true));
            return shape.boundingRect().center();
        }
        return {};
    }
}

CanvasWidget::LiveHit CanvasWidget::liveHit(QPointF pos) const
{
    const int i = liveGradientLayer();
    if (i < 0) return {};
    const img::Layer& l = session_->doc().layer(i);
    const Screen v = screenOf(*this, *l.fill, img::fillFrame(l, session_->doc().bounds()));
    // Par ordre de priorité : la fin, le début, l'arrêt le plus proche, un milieu, la ligne (et le cercle du radial), la
    // bande où un clic ajoute un arrêt
    if (length(pos - v.end) <= kEndReach) return {LivePart::End};
    // Les deux poignées doivent rester accessibles quand le petit rayon ne fait plus que quelques pixels.
    if (img::hasGradientRatio(v.style) && length(pos - v.ratioHandle) <= kMarkReach &&
        length(pos - v.ratioHandle) < length(pos - v.s)) return {LivePart::Ratio};
    if (length(pos - v.s) <= kStartReach) return {LivePart::Start};
    int best = -1;
    double nearest = 1e300;
    for (size_t k = 0; k < v.stops.size(); ++k) {
        const QPointF at = markerAt(v, v.stops[k].location, false);
        const bool onEnd = length(at - v.s) < 1e-6 || length(at - v.end) < 1e-6;
        const double d = length(pos - at);
        if (d <= (onEnd ? kMarkReach : kStopReach) && d < nearest) nearest = d, best = static_cast<int>(k);
    }
    if (best >= 0) return {LivePart::Stop, best};
    for (int k = 0; k + 1 < static_cast<int>(v.stops.size()); ++k)
        if (const auto m = midpointOf(v, k); m && midpointShape(v, markerAt(v, *m, true)).containsPoint(pos, Qt::OddEvenFill)) return {LivePart::Midpoint, k};
    if (img::projectOnLine(pt(v.s), pt(v.e), pt(pos)).second <= kLineBand) return {LivePart::Line};
    const double radius = length(v.e - v.s);
    if (v.style == img::GradientType::Radial) {
        const double at = v.radiusAt(pos);
        if (at > 0 && std::abs(at - radius) * length(pos - v.s) <= kRingReach * at) return {LivePart::Radius};
    }
    if (v.s == v.e) return {};
    if (v.angle) {
        if (std::abs(length(pos - v.s) - radius) <= kAddReach) return {LivePart::Add};
        return {};
    }
    const auto [dir, up] = axes(v.s, v.e);
    const QPointF before = v.s - dir * kAddBefore;
    if (QPolygonF({before + up * kAddReach, v.e + up * kAddReach, v.e - up * kAddReach, before - up * kAddReach}).containsPoint(pos, Qt::OddEvenFill))
        return {LivePart::Add};
    return {};
}

QCursor CanvasWidget::liveCursor(QPointF pos) const
{
    const LiveHit h = liveHit(pos);
    const img::Layer* l = session_->doc().activeLayer();
    const bool radial = l && l->fill && l->fill->style == img::GradientType::Radial;
    switch (h.part) {
    case LivePart::Line:
    case LivePart::Radius: return QCursor(Qt::SizeAllCursor);
    case LivePart::Start: return QCursor(radial ? Qt::SizeAllCursor : Qt::ArrowCursor); // le centre d'un radial déplace tout (#17502)
    case LivePart::End:
    case LivePart::Stop:
    case LivePart::Ratio:
    case LivePart::Midpoint: return QCursor(Qt::ArrowCursor);
    case LivePart::Add: {
        // Une flèche et un plus, dessinés de même partout (#17504)
        static const QCursor add = [] {
            QPixmap pm(24, 24);
            pm.fill(Qt::transparent);
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing);
            const QPolygonF arrow({{1, 1}, {1, 15}, {4.5, 11.5}, {7, 17}, {9, 16}, {6.5, 10.5}, {11, 10.5}});
            p.setPen(QPen(Qt::black, 1));
            p.setBrush(Qt::white);
            p.drawPolygon(arrow);
            p.setPen(QPen(Qt::black, 4));
            p.drawLine(QPointF(17, 13), QPointF(17, 21));
            p.drawLine(QPointF(13, 17), QPointF(21, 17));
            p.setPen(QPen(Qt::white, 2));
            p.drawLine(QPointF(17, 13.5), QPointF(17, 20.5));
            p.drawLine(QPointF(13.5, 17), QPointF(20.5, 17));
            return QCursor(pm, 1, 1);
        }();
        return add;
    }
    default: return QCursor(Qt::CrossCursor);
    }
}

// ---------------------------------------------------------------- tracé de l'outil

// Appui de l'outil Dégradé en mode Dégradé : une partie de la ligne du calque Dégradé choisi, ou un tracé qui pose un
// calque Dégradé (ou redessine celui-là). Faux : l'appui suit le chemin habituel (Alt prélève, mode Dégradé classique)
bool CanvasWidget::livePress(QPointF pos, Qt::KeyboardModifiers mods)
{
    if (!liveGradientMode() || (mods & Qt::ControlModifier)) return false;
    const img::Document& d = session_->doc();
    const int layer = liveGradientLayer();
    const auto start = [&](LiveHit hit) {
        const img::Layer& l = d.layer(layer);
        liveDrag_ = {};
        liveDrag_.hit = hit;
        liveDrag_.layer = layer;
        liveDrag_.base = *l.fill;
        liveDrag_.frame = img::fillFrame(l, d.bounds());
        liveDrag_.origin = pos;
        drag_ = Drag::LiveGradient;
    };
    if (mods & Qt::AltModifier) {
        // Alt avec un arrêt de couleur choisi : la couleur de l'image sous le relâchement va à l'arrêt (#17501) ; sinon
        // Alt reste la Pipette du premier plan
        if (layer < 0 || gradientOpacityStops() || mods != Qt::AltModifier || liveGradientSelection().midpoint || liveGradientSelection().index < 0) return false;
        start({LivePart::Sample, liveGradientSelection().index});
        return true;
    }
    if (layer >= 0) {
        const LiveHit hit = liveHit(pos);
        if (hit.part != LivePart::None) {
            if (d.layer(layer).pixelsLocked()) {
                refuse(Tool::Gradient, Refusal::Locked);
                return true;
            }
            const bool shift = mods & Qt::ShiftModifier;
            const bool line = hit.part == LivePart::Start || hit.part == LivePart::End || hit.part == LivePart::Line || hit.part == LivePart::Stop;
            if (shift && line) {
                // Maj + glisser depuis la ligne : un nouveau calque Dégradé, pas une retouche de celui-ci (#17500)
                drag_ = Drag::Gradient;
                gradientLive_ = gradientNewLine_ = true;
                gradientRedraw_ = gradientMade_ = -1;
                gradientBase_.reset();
                gradientFirst_.reset();
                gradientStarted_ = false;
                pressDoc_ = currentDoc_ = gradientPointer_ = toDoc(pos);
                pressMods_ = mods_ = mods;
                return true;
            }
            start(hit);
            // Une fin choisit l'arrêt de couleur qui s'y tient ; un arrêt ou un milieu, lui-même
            const Screen v = screenOf(*this, liveDrag_.base, liveDrag_.frame);
            const int last = static_cast<int>(v.stops.size()) - 1;
            if (hit.part == LivePart::Stop) setLiveGradientSelection({false, hit.index});
            else if (hit.part == LivePart::Midpoint) setLiveGradientSelection({true, hit.index});
            else if (hit.part == LivePart::Start) setLiveGradientSelection({false, v.reverse ? last : 0});
            else if (hit.part == LivePart::End) setLiveGradientSelection({false, v.reverse ? 0 : last});
            else if (hit.part == LivePart::Ratio) {
                setLiveGradientSelection({});
                liveRatioLayer_ = d.layer(layer).uid;
            }
            if (hit.part != LivePart::Add && hit.part != LivePart::Radius) liveFocus_ = hit;
            update();
            return true;
        }
    }
    // Un tracé : il redessine le calque Dégradé choisi, sinon il pose un nouveau calque
    if (layer >= 0 && d.layer(layer).pixelsLocked()) {
        refuse(Tool::Gradient, Refusal::Locked);
        return true;
    }
    drag_ = Drag::Gradient;
    gradientLive_ = true;
    gradientNewLine_ = false;
    gradientRedraw_ = layer;
    gradientMade_ = -1;
    gradientBase_ = layer >= 0 ? d.layer(layer).fill : nullptr;
    gradientFirst_.reset();
    gradientStarted_ = false;
    if (layer >= 0) liveDrag_.frame = img::fillFrame(d.layer(layer), d.bounds());
    pressDoc_ = currentDoc_ = gradientPointer_ = toDoc(pos);
    pressMods_ = mods_ = mods;
    return true;
}

// Pourquoi un nouveau calque Dégradé ne peut pas être posé ici (PhotoCraft, create_mode_refusal et LOCK_ALL_REFUSAL)
static QString createRefusal(const img::Document& d, const QString& indexedOrBitmap)
{
    if (!indexedOrBitmap.isEmpty()) return indexedOrBitmap;
    if (d.color.format.mode == img::ColorMode::Multichannel)
        return label("Impossible d'utiliser l'outil Dégradé, car il ne fonctionne pas avec les images en mode Multicouche (convertissez l'image en couleurs RVB).");
    for (int k : d.selectedLayers())
        if ((d.layer(k).allLocks() & img::LockAll) && img::artboardOf(d, k) < 0)
            return label("Impossible d'utiliser l'outil Dégradé, car le calque est verrouillé.");
    return {};
}

void CanvasWidget::liveGradientPreview(QPointF from, QPointF to)
{
    if (QLineF(from, to).length() < 1) return; // une ligne trop courte ne montre rien (PhotoCraft)
    if (gradientRedraw_ >= 0 && !gradientNewLine_) {
        img::FillContent f = *gradientBase_;
        img::placeGradient(f, liveDrag_.frame, pt(from), pt(to));
        session_->setLayerFill(gradientRedraw_, f);
        return;
    }
    const img::Document& d = session_->doc();
    if (!createRefusal(d, formatRefusal(Tool::Gradient, d.color.format)).isEmpty()) return; // le refus vient au relâchement
    const auto rgb = [](const QColor& c) { return std::array<float, 3>{static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF())}; };
    const GradientSettings& g = tools_->gradient;
    const img::FillContent f = img::liveGradientFill(g.preset, rgb(tools_->foreground), rgb(tools_->background), g.type, g.reverse, g.dither, d.bounds(), pt(from), pt(to), g.method);
    if (gradientMade_ < 0) gradientMade_ = session_->liveGradientLayer(f, tr("Dégradé"));
    else session_->setLayerFill(gradientMade_, f);
}

void CanvasWidget::gradientDrawMove(QPointF pos, Qt::KeyboardModifiers mods)
{
    const QPointF at = toDoc(pos), previous = gradientPointer_;
    gradientPointer_ = at;
    // La barre d'espace, une fois le tracé commencé, déplace la ligne entière (PhotoCraft, space_move)
    const bool translate = gradientStarted_ && spaceDown_;
    if (!gradientStarted_) {
        if (QLineF(fromDoc(pressDoc_), pos).length() < kMinDrag) return;
        gradientStarted_ = true;
    }
    if (translate) {
        const QPointF by = at - previous;
        pressDoc_ += by;
        currentDoc_ += by;
    } else {
        mods_ = mods;
        currentDoc_ = at;
    }
    if (!gradientFirst_) gradientFirst_ = {pressDoc_, gradientEnd()};
    liveGradientPreview(pressDoc_, gradientEnd());
    update();
}

void CanvasWidget::gradientDrawRelease()
{
    update();
    const QPointF from = pressDoc_, to = gradientEnd();
    const int made = gradientMade_, redraw = gradientNewLine_ ? -1 : gradientRedraw_;
    gradientLive_ = gradientNewLine_ = false;
    gradientMade_ = gradientRedraw_ = -1;
    // Un tracé non commencé, ou revenu à son point de départ, ne fait rien
    if (!gradientStarted_ || from == to) {
        if (made >= 0) session_->revert();
        if (redraw >= 0 && gradientBase_) session_->setLayerFill(redraw, *gradientBase_);
        return;
    }
    if (redraw >= 0) {
        img::FillContent f = *gradientBase_;
        img::placeGradient(f, liveDrag_.frame, pt(from), pt(to));
        liveGradientCommit(redraw, f, label("Redessiner le dégradé"), true, recorder::Op::Line, &*gradientBase_);
        return;
    }
    const img::Document& d = session_->doc();
    if (made < 0) {
        const QString why = createRefusal(d, formatRefusal(Tool::Gradient, d.color.format));
        if (!why.isEmpty()) {
            emit refused(why);
            return;
        }
    }
    gradientMade_ = made;
    liveGradientPreview(from, to);
    const int now = gradientMade_;
    gradientMade_ = -1;
    if (now < 0) return;
    session_->commit(tr("Nouveau calque %1").arg(tr("Dégradé")));
    if (recorder::on())
        recorder::add({.kind = recorder::Kind::GradientEdit, .v = {0, from.x(), from.y(), to.x(), to.y(), 1}, .text = img::base64Encode(img::encodeFill(*session_->doc().layer(now).fill))});
    // Le dernier arrêt de couleur du calque tracé est choisi, aussi avec Inverser ; aucun quand les arrêts
    // d'opacité sont montrés (PhotoCraft #27169)
    const img::FillContent& drawn = *session_->doc().layer(now).fill;
    session_->selectGradientStop(gradientOpacityStops() ? Session::GradientStop{} : Session::GradientStop{false, static_cast<int>(drawn.stops.size()) - 1, false});
    liveFocus_ = {};
    emit session_->layersChanged();
}

// Échap pendant un tracé commencé (#17522) : un nouveau calque garde la première ligne retenue, un calque redessiné la
// ligne du moment ; en mode Dégradé classique, et pour un tracé non commencé, rien
void CanvasWidget::gradientDrawCancel(bool escape)
{
    drag_ = Drag::None;
    update();
    if (!gradientLive_) {
        gradientStarted_ = false;
        session_->followLinks();
        return;
    }
    const bool keep = escape && gradientStarted_ && gradientFirst_;
    if (keep && !(gradientRedraw_ >= 0 && !gradientNewLine_)) {
        pressDoc_ = gradientFirst_->first;
        currentDoc_ = gradientFirst_->second;
        mods_ = {};
    }
    if (keep) {
        gradientDrawRelease();
        return;
    }
    gradientStarted_ = false;
    gradientDrawRelease();
}

// Clic droit sans touche pendant le tracé (#18703) : le dégradé est fait aussitôt, comme au relâchement ; le reste de
// l'appui gauche ne fait rien, et le menu ne s'ouvre pas
bool CanvasWidget::gradientDrawRight()
{
    if (drag_ != Drag::Gradient) return false;
    rightTaken_ = true;
    pointerRelease();
    return true;
}

// ---------------------------------------------------------------- retouches de la ligne

void CanvasWidget::liveGradientCommit(int layer, const img::FillContent& f, const QString& label, bool always, int parts, const img::FillContent* before)
{
    if (layer < 0 || layer >= session_->doc().layerCount() || !session_->doc().layer(layer).fill) return;
    const img::FillContent was = before ? *before : *session_->doc().layer(layer).fill;
    const bool same = sameFill(was, session_->layerFill(layer, f));
    session_->setLayerFill(layer, f);
    if (!same || always) {
        session_->commit(label);
        recorder::gradient(was, f, img::fillFrame(session_->doc().layer(layer), session_->doc().bounds()), parts);
        emit session_->layersChanged(); // la vignette du panneau Calques
    }
    update();
}

void CanvasWidget::liveMove(QPointF pos, Qt::KeyboardModifiers mods)
{
    LiveDrag& g = liveDrag_;
    if (g.hit.part == LivePart::Sample) return;
    if (!g.moved) {
        if (QLineF(g.origin, pos).length() < kMinDrag) return;
        g.moved = true;
    }
    const LivePart part = g.hit.part;
    if (part == LivePart::Add) {
        // Un glisser depuis la bande : celui de l'outil, qui redessine le dégradé
        drag_ = Drag::Gradient;
        gradientLive_ = true;
        gradientNewLine_ = false;
        gradientRedraw_ = g.layer;
        gradientMade_ = -1;
        gradientBase_ = std::make_shared<const img::FillContent>(g.base);
        gradientFirst_.reset();
        gradientStarted_ = false;
        pressDoc_ = currentDoc_ = gradientPointer_ = toDoc(g.origin);
        pressMods_ = mods_ = mods;
        gradientDrawMove(pos, mods);
        return;
    }
    if ((mods & Qt::ShiftModifier) && (part == LivePart::Start || part == LivePart::End || part == LivePart::Line || part == LivePart::Stop)) {
        // Maj pendant le glisser : la retouche s'efface, une nouvelle ligne part de l'appui (#17500)
        session_->setLayerFill(g.layer, g.base);
        drag_ = Drag::Gradient;
        gradientLive_ = gradientNewLine_ = true;
        gradientRedraw_ = gradientMade_ = -1;
        gradientBase_.reset();
        gradientFirst_.reset();
        gradientStarted_ = true;
        pressDoc_ = currentDoc_ = gradientPointer_ = toDoc(g.origin);
        pressMods_ = mods_ = mods;
        gradientDrawMove(pos, mods);
        return;
    }
    const Screen v = screenOf(*this, g.base, g.frame);
    img::FillContent f = g.base;
    const img::GradientLine line = img::gradientHandles(g.base, g.frame);
    g.torn = false;
    // Le centre d'un radial déplace tout le dégradé, comme la ligne (#17502)
    switch (part == LivePart::Start && v.style == img::GradientType::Radial ? LivePart::Line : part) {
    case LivePart::Start:
    case LivePart::End: {
        QPointF pointer = pos;
        if (v.angle && part == LivePart::End) {
            // La fin d'un angulaire se tient 50 points au-delà de son cercle : le pointeur en est ramené d'autant
            const QPointF ray = pointer - v.s;
            const double len = length(ray);
            pointer = v.s + (len > 0 ? ray / len : QPointF(1, 0)) * std::max(len - kAngleEndOffset, 0.0);
        }
        QPointF to = toDoc(pointer);
        if (v.angle) {
            // Au centre du pixel du pointeur, comme les points du tracé (#13061)
            const QPointF px = toDoc(pos);
            const QPointF centre(std::floor(px.x() + 1e-3) + 0.5, std::floor(px.y() + 1e-3) + 0.5);
            if (part == LivePart::Start) {
                to = centre;
            } else {
                const QPointF c = fromDoc(centre), ray = c - v.s;
                const double len = length(ray);
                to = toDoc(v.s + (len > 0 ? ray / len : QPointF(1, 0)) * std::max(len - kAngleEndOffset, 0.0));
            }
        }
        if (part == LivePart::Start) img::placeGradient(f, g.frame, pt(to), std::nullopt);
        else img::placeGradient(f, g.frame, std::nullopt, pt(to));
        break;
    }
    case LivePart::Ratio:
        f.aspectRatio = img::gradientRatioAt(line, pt(toDoc(pos)));
        break;
    case LivePart::Radius: {
        // Le cercle du radial change le rayon sans tourner (craft, radial_endpoint)
        const double radius = length(v.e - v.s);
        if (radius <= 0) break;
        const double change = v.radiusAt(pos) - v.radiusAt(g.origin);
        const double k = std::max(radius + change, 0.0) / radius;
        const img::GradientPoint end{line.start[0] + (line.end[0] - line.start[0]) * k, line.start[1] + (line.end[1] - line.start[1]) * k};
        img::placeGradient(f, g.frame, std::nullopt, end);
        break;
    }
    case LivePart::Line: {
        const QPointF by = toDoc(pos) - toDoc(g.origin);
        img::placeGradient(f, g.frame, img::GradientPoint{line.start[0] + by.x(), line.start[1] + by.y()},
                           img::GradientPoint{line.end[0] + by.x(), line.end[1] + by.y()});
        break;
    }
    case LivePart::Stop: {
        auto [t, off] = located(v, pos);
        if (v.angle) {
            // La dernière marque se tient hors du cercle : la suivre ne l'arrache pas
            const double toEnd = length(pos - v.end);
            if (toEnd < off) {
                t = v.reverse ? 0.0f : 1.0f;
                off = toEnd;
            }
        }
        if (off >= kTearOff && v.stops.size() > 2) {
            // Arrachée : l'image garde le dégradé d'avant tant que l'arrêt est loin, il disparaît au relâchement
            g.torn = true;
            setLiveGradientSelection({});
            break;
        }
        const int j = img::moveLiveStop(f, g.hit.index, img::roundStopLocation(t), v.opacity);
        setLiveGradientSelection({false, j});
        liveFocus_ = {LivePart::Stop, j};
        break;
    }
    case LivePart::Midpoint: {
        const int i = g.hit.index;
        if (i + 1 >= static_cast<int>(v.stops.size())) break;
        float t = located(v, pos).first;
        if (v.angle) {
            // Déroulée d'un passage à l'autre, pour franchir le rayon sans saut
            const float ref = g.midpointTurn.value_or(img::liveMidpointLocation(g.base, i).value_or(t));
            t += std::round(ref - t);
            g.midpointTurn = t;
        }
        const img::LiveStop &a = v.stops[static_cast<size_t>(i)], &b = v.stops[static_cast<size_t>(i + 1)];
        if (b.location - a.location > 0.001f) img::setLiveMidpoint(f, i, (t - a.location) / (b.location - a.location));
        break;
    }
    default: break;
    }
    session_->setLayerFill(g.layer, f);
    g.edited = f; // le relâchement garde le dernier état montré
    update();
}

void CanvasWidget::liveRelease()
{
    LiveDrag g = liveDrag_;

    liveDrag_ = {};
    update();
    if (g.layer < 0 || g.layer >= session_->doc().layerCount() || !session_->doc().layer(g.layer).fill) return;
    if (g.hit.part == LivePart::Sample) {
        // La couleur fusionnée sous le relâchement va à l'arrêt choisi (#17501), un état « Modifier la couleur de l'arrêt »
        const QPointF at = toDoc(lastPos_);
        const std::optional<QColor> c = session_->sampleColor(QPoint(static_cast<int>(std::floor(at.x())), static_cast<int>(std::floor(at.y()))), 1);
        if (!c) return;
        img::FillContent f = g.base;
        if (!img::setLiveStopColor(f, g.hit.index, {static_cast<float>(c->redF()), static_cast<float>(c->greenF()), static_cast<float>(c->blueF())})) return;
        liveGradientCommit(g.layer, f, label("Modifier la couleur de l'arrêt de couleur"), true, kLineEdit);
        return;
    }
    if (!g.moved) {
        if (g.hit.part != LivePart::Add) return; // un clic sur une partie la choisit seulement
        // Un clic dans la bande ajoute un arrêt en couleur de premier plan, à sa projection sur la ligne, choisi (#17497)
        const Screen v = screenOf(*this, g.base, g.frame);
        const float t = img::roundStopLocation(located(v, g.origin).first);
        img::FillContent f = g.base;
        const QColor fg = tools_->foreground;
        const int i = v.opacity ? img::addLiveOpacityStop(f, t)
                                : img::addLiveStop(f, t, {static_cast<float>(fg.redF()), static_cast<float>(fg.greenF()), static_cast<float>(fg.blueF())});
        if (i < 0) return;
        liveGradientCommit(g.layer, f, v.opacity ? label("Modifier le remplissage en dégradé") : label("Nouvel arrêt de couleur"), true, kLineEdit);
        setLiveGradientSelection({false, i});
        liveFocus_ = {LivePart::Stop, i};
        return;
    }
    img::FillContent f = g.edited.value_or(g.base);
    session_->setLayerFill(g.layer, g.base); // l'aperçu s'efface : l'état compare au dégradé d'avant
    QString name;
    bool always = false;
    switch (g.hit.part) {
    case LivePart::Ratio:
        // Même un geste vers l’extérieur au rapport 1 inscrit un état (#18676).
        liveGradientCommit(g.layer, f, tr("Modifier le rapport elliptique"), true, kLineEdit);
        return;
    case LivePart::Stop:
        // Arrachée à 100 points (#17498) ; un arrêt tiré puis reposé laisse un état lui aussi
        if (g.torn) {
            f = g.base;
            img::removeLiveStop(f, g.hit.index, gradientOpacityStops());
            setLiveGradientSelection({});
            liveFocus_ = {};
        }
        name = label("Déplacer l'arrêt de couleur");
        always = true;
        break;
    case LivePart::Midpoint:
        name = label("Modifier la répartition des couleurs du dégradé");
        always = true;
        break;
    default: {
        const img::GradientLine a = img::gradientHandles(g.base, g.frame), b = img::gradientHandles(f, g.frame);
        const auto moved = [](img::GradientPoint p, img::GradientPoint q) { return std::abs(p[0] - q[0]) > 1e-6 || std::abs(p[1] - q[1]) > 1e-6; };
        const bool start = moved(a.start, b.start), end = moved(a.end, b.end);
        if (!start && !end) {
            session_->setLayerFill(g.layer, g.base);
            return;
        }
        name = start && end ? label("Déplacer le dégradé") : label("Déplacer l'extrémité");
        break;
    }
    }
    liveGradientCommit(g.layer, f, gradientOpacityStops() ? label("Modifier le remplissage en dégradé") : name, always, kLineEdit);
}

// Le calque montre la couleur en cours de choix pour cet arrêt ; invalide : son dégradé revient (PhotoCraft #9886)
std::function<void(const QColor&)> CanvasWidget::stopColorTrial(int layer, int stop) const
{
    const img::Layer& l = session_->doc().layer(layer);
    return [s = QPointer<Session>(session_), layer, stop, uid = l.uid, was = l.fill](const QColor& c) {
        if (!s || layer >= s->doc().layerCount()) return;
        img::Layer& now = s->doc().layer(layer);
        if (now.uid != uid || !now.fill || now.pixelsLocked()) return;
        img::FillContent f = *was;
        if (c.isValid() && img::setLiveStopColor(f, stop, toolRgb(c, true))) return s->setLayerFill(layer, f);
        if (now.fill == was) return;
        now.fill = was;
        emit s->pixelsChanged(s->docRect());
    };
}

// Double-clic sur un arrêt ou une fin : le Sélecteur de couleurs de cet arrêt (#17505), un état « Modifier la couleur de
// l'arrêt de couleur » (#17495)
bool CanvasWidget::liveDoubleClick(QPointF pos)
{
    if (gradientOpacityStops()) return false;
    const int layer = liveGradientLayer();
    if (layer < 0) return false;
    const LiveHit hit = liveHit(pos);
    const img::Layer& l = session_->doc().layer(layer);
    const std::vector<img::LiveStop> stops = img::liveStops(*l.fill);
    const int last = static_cast<int>(stops.size()) - 1;
    int i = -1;
    if (hit.part == LivePart::Stop) i = hit.index;
    else if (hit.part == LivePart::Start) i = l.fill->reverse ? last : 0;
    else if (hit.part == LivePart::End) i = l.fill->reverse ? 0 : last;
    if (i < 0 || i > last) return false;
    drag_ = Drag::None;
    liveDrag_ = {};
    emit gradientGestureChanged();
    const std::array<float, 3> c = stops[static_cast<size_t>(i)].color;
    const auto trial = stopColorTrial(layer, i);
    const QColor picked = ColorPickerDialog::getColor(codedColor(c), this, tr("Sélecteur de couleurs"), trial, ColorPickerDialog::Light::Bounded);
    trial({});
    if (!picked.isValid() || layer >= session_->doc().layerCount() || !session_->doc().layer(layer).fill) return true;
    img::FillContent f = *session_->doc().layer(layer).fill;
    if (img::setLiveStopColor(f, i, toolRgb(picked, true)))
        liveGradientCommit(layer, f, label("Modifier la couleur de l'arrêt de couleur"), false, kLineEdit);
    return true;
}

// Touches sur la ligne : ← et → la tournent autour de son début (1°, 15° avec Maj ; → dans le sens des aiguilles d'une
// montre, #18678) ou déplacent le milieu choisi ; Suppr et Retour arrière retirent l'arrêt choisi, ou le calque quand
// l'arrêt d'une fin est choisi (#17499)
bool CanvasWidget::liveKey(QKeyEvent* e)
{
    const int layer = liveGradientLayer();
    if (layer < 0 || drag_ != Drag::None || (e->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) return false;
    const img::Layer& l = session_->doc().layer(layer);
    if (l.pixelsLocked()) return false;
    img::FillContent f = *l.fill;
    const img::Rect frame = img::fillFrame(l, session_->doc().bounds());
    const bool shift = e->modifiers() & Qt::ShiftModifier;
    const LiveGradientStop sel = liveGradientSelection();
    if (e->key() == Qt::Key_Left || e->key() == Qt::Key_Right) {
        const double sign = e->key() == Qt::Key_Right ? 1 : -1;
        if (liveFocus_.part == LivePart::Ratio && l.uid == liveRatioLayer_ && img::hasGradientRatio(f.style)) {
            f.aspectRatio = std::clamp(f.aspectRatio + static_cast<float>(sign * (shift ? 1 : 0.1)), 1.f, img::kMaxGradientRatio);
            liveGradientCommit(layer, f, tr("Modifier le rapport elliptique"), false, kLineEdit);
            return true;
        }
        if (liveFocus_.part == LivePart::Midpoint && sel.midpoint && sel.index >= 0) {
            const std::vector<img::LiveStop> stops = img::liveStops(f);
            if (sel.index + 1 >= static_cast<int>(stops.size())) return true;
            img::setLiveMidpoint(f, sel.index, stops[static_cast<size_t>(sel.index)].midpoint + static_cast<float>(sign * (shift ? 0.10 : 0.01)));
            liveGradientCommit(layer, f, label("Modifier le remplissage en dégradé"), false, kLineEdit);
            return true;
        }
        const img::GradientLine turned = img::turnGradientLine(img::gradientHandles(f, frame), sign * (shift ? 15 : 1));
        img::placeGradient(f, frame, turned.start, turned.end);
        liveGradientCommit(layer, f, label("Modifier l'angle du dégradé"), true, kLineEdit);
        return true;
    }
    if (e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) {
        const int last = static_cast<int>(img::liveStops(f, gradientOpacityStops()).size()) - 1;
        if ((liveFocus_.part == LivePart::Start || liveFocus_.part == LivePart::End) && !sel.midpoint) {
            const int end = (liveFocus_.part == LivePart::Start) != f.reverse ? 0 : last;
            if (sel.index != end) return false;
            if (gradientOpacityStops()) return true;
            session_->selectGradientStop({});
            liveFocus_ = {};
            session_->removeLayer(); // un état « Supprimer le calque »
            return true;
        }
        if (liveFocus_.part == LivePart::Stop && !sel.midpoint && sel.index >= 0) {
            if (!img::removeLiveStop(f, sel.index, gradientOpacityStops())) return true; // deux arrêts au moins
            liveGradientCommit(layer, f, gradientOpacityStops() ? label("Modifier le remplissage en dégradé") : label("Supprimer l'arrêt de couleur"), true, kLineEdit);
            session_->selectGradientStop({});
            liveFocus_ = {};
            return true;
        }
    }
    return false;
}

// Une étape du panneau Actions : un nouveau calque Dégradé, ou les réglages changés du calque Dégradé actif (PhotoCraft,
// gradient.fill.create et gradient.fill.set)
bool CanvasWidget::playGradient(const img::atn::Op& op)
{
    using Op = img::atn::Op;
    const auto bytes = img::base64Decode(op.text);
    const auto given = bytes ? img::decodeFill(bytes->data(), bytes->size()) : std::nullopt;
    if (!given || given->kind != img::FillContent::Kind::Gradient || drag_ != Drag::None) return false;
    const img::Document& d = session_->doc();
    const img::GradientPoint from{op.v[1], op.v[2]}, to{op.v[3], op.v[4]};
    if (op.v[5] != 0) {
        if (!createRefusal(d, formatRefusal(Tool::Gradient, d.color.format)).isEmpty()) return false;
        img::FillContent f = *given;
        img::placeGradient(f, d.bounds(), from, to);
        session_->liveGradientLayer(f, tr("Dégradé"));
        session_->commit(tr("Nouveau calque %1").arg(tr("Dégradé")));
        emit session_->layersChanged();
        return true;
    }
    const int layer = d.activeOrNone(), parts = static_cast<int>(op.v[0]);
    if (layer < 0 || !d.layer(layer).fill || d.layer(layer).fill->kind != img::FillContent::Kind::Gradient || d.layer(layer).pixelsLocked()) return false;
    img::Layer l = d.layer(layer);
    img::FillContent f = *l.fill;
    const img::GradientLine was = img::gradientHandles(f, img::fillFrame(l, d.bounds()));
    if (parts & Op::Ratio) f.aspectRatio = given->aspectRatio;
    if (parts & Op::Aligned) f.align = given->align;
    if (parts & Op::Style) f.style = given->style;
    if (parts & Op::Angle) f.angle = given->angle;
    if (parts & Op::Scale) f.scale = given->scale;
    if (parts & Op::Offset) f.offsetX = given->offsetX, f.offsetY = given->offsetY;
    if (parts & Op::Reversed) f.reverse = given->reverse;
    if (parts & Op::Dither) f.dither = given->dither;
    if (parts & Op::Stops) f.stops = given->stops, f.midpoints = given->midpoints, f.opacity = given->opacity, f.opacityMidpoints = given->opacityMidpoints, f.smoothness = given->smoothness, f.method = given->method;
    l.fill = std::make_shared<const img::FillContent>(f);
    const img::Rect frame = img::fillFrame(l, d.bounds());
    if (parts & Op::Line) img::placeGradient(f, frame, from, to);
    else if ((parts & Op::Style) && !(parts & (Op::Angle | Op::Scale | Op::Offset))) img::placeGradient(f, frame, was.start, was.end); // un style seul garde ses deux bouts
    liveGradientCommit(layer, f, label("Modifier le remplissage en dégradé"), true);
    return true;
}

// ---------------------------------------------------------------- dessin

void CanvasWidget::paintLiveGradient(QPainter& p)
{
    const int layer = liveGradientLayer();
    if (layer < 0 || (drag_ == Drag::Gradient && gradientNewLine_)) return;
    const img::Layer& l = session_->doc().layer(layer);
    const img::Rect frame = drag_ == Drag::LiveGradient ? liveDrag_.frame : img::fillFrame(l, session_->doc().bounds());
    const Screen v = screenOf(*this, *l.fill, frame);
    const LiveGradientStop sel = liveGradientSelection();
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const QColor halo(0, 0, 0, 150), line(255, 255, 255), picked(0x2f, 0x8c, 0xff);
    const auto outlined = [&](const auto& draw) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(halo, 3));
        draw();
        p.setPen(QPen(line, 1.5));
        draw();
    };
    const QPointF d = v.e - v.s;
    switch (v.style) {
    case img::GradientType::Angle: outlined([&] { p.drawEllipse(v.s, length(d), length(d)); }); break;
    case img::GradientType::Radial:
    case img::GradientType::Diamond: {
        p.save();
        p.translate(v.s);
        p.rotate(std::atan2(d.y(), d.x()) * 180 / kPi);
        outlined([&] { p.drawEllipse(QPointF(), length(d), length(d) / v.ratio); });
        p.restore();
        const bool active = liveFocus_.part == LivePart::Ratio && l.uid == liveRatioLayer_;
        p.setPen(QPen(active ? picked : halo, active ? 2 : 1));
        p.setBrush(line);
        p.drawEllipse(v.ratioHandle, 5, 5);
        break;
    }
    case img::GradientType::Reflected: {
        // Le reflet : la ligne prolongée de l'autre côté du début, en pointillé
        QPen dash(line, 1.5, Qt::DashLine);
        p.setPen(dash);
        p.drawLine(v.s, v.s - d);
        break;
    }
    default: break;
    }
    outlined([&] { p.drawLine(v.s, v.e); });
    // Milieux : un losange au-dessus de la ligne
    for (int k = 0; k + 1 < static_cast<int>(v.stops.size()); ++k) {
        const auto m = midpointOf(v, k);
        if (!m) continue;
        const QPolygonF shape = midpointShape(v, markerAt(v, *m, true));
        p.setBrush(line);
        p.setPen(QPen(sel.midpoint && sel.index == k ? picked : halo, sel.midpoint && sel.index == k ? 2 : 1));
        p.drawPolygon(shape);
    }
    if (v.angle) {
        p.setPen(QPen(halo, 1));
        p.setBrush(line);
        p.drawEllipse(v.s, 4.5, 4.5);
    }
    // Un bout sans arrêt de couleur : une grande marque creuse
    const float startAt = v.reverse ? 1 : 0;
    const bool torn = drag_ == Drag::LiveGradient && liveDrag_.torn;
    for (const auto& [at, location] : {std::pair{v.s, startAt}, std::pair{v.end, 1 - startAt}}) {
        if (v.angle && at == v.s) continue;
        bool stop = false;
        for (size_t k = 0; k < v.stops.size(); ++k)
            if (v.stops[k].location == location && !(torn && static_cast<int>(k) == liveDrag_.hit.index)) stop = true;
        if (stop) continue;
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(halo, 3));
        p.drawEllipse(at, 6, 6);
        p.setPen(QPen(line, 1.5));
        p.drawEllipse(at, 6, 6);
    }
    // Arrêts de couleur : un disque de leur couleur, plus grand quand il est choisi (#18675)
    for (size_t k = 0; k < v.stops.size(); ++k) {
        if (torn && static_cast<int>(k) == liveDrag_.hit.index) continue;
        const QPointF at = markerAt(v, v.stops[k].location, false);
        const auto& c = v.stops[k].color;
        const bool chosen = !sel.midpoint && sel.index == static_cast<int>(k);
        const double r = chosen ? 7.5 : 4.5;
        if (chosen) {
            p.setPen(QPen(picked, 2));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(at, r + 3, r + 3);
        }
        p.setPen(QPen(chosen ? line : line, chosen ? 2 : 1));
        p.setBrush(QColor::fromRgbF(c[0], c[1], c[2]));
        p.drawEllipse(at, r, r);
    }
    p.restore();
}

// ---------------------------------------------------------------- dégradé déposé (PhotoCraft 1a67d02b95)

namespace {
// Le pixel du document sous le point du dépôt
QPoint dropPixel(const CanvasWidget& c, QPointF widgetPos)
{
    const QPointF d = c.toDoc(c.unrotate(widgetPos));
    return {static_cast<int>(std::floor(d.x())), static_cast<int>(std::floor(d.y()))};
}
} // namespace

void CanvasWidget::dragEnterEvent(QDragEnterEvent* e)
{
    if (!ShapePicker::presetFromMime(e->mimeData()) && !e->mimeData()->hasFormat(QLatin1String(GradientPicker::kMime)) &&
        !e->mimeData()->hasFormat(QLatin1String(PatternPicker::kMime))) {
        e->ignore(); // fichiers, calques : la fenêtre les prend
        return;
    }
    e->setDropAction(Qt::CopyAction);
    e->accept();
}

// Un point de la table de montage où une forme déposée va à l'outil ; les plans de travail gardent la leur
bool CanvasWidget::shapeForTool(QPointF pos) const
{
    return !session_->previewing() && !isTransforming() && !rulerAt(unrotate(pos)) && !session_->docRect().contains(dropPixel(*this, pos)) &&
           std::ranges::none_of(session_->doc().layers(), [](const img::Layer& l) { return l.artboard.has_value(); });
}

void CanvasWidget::dragMoveEvent(QDragMoveEvent* e)
{
    if (!ShapePicker::presetFromMime(e->mimeData()) && !e->mimeData()->hasFormat(QLatin1String(GradientPicker::kMime)) &&
        !e->mimeData()->hasFormat(QLatin1String(PatternPicker::kMime))) {
        e->ignore();
        return;
    }
    // Hors du document (table de montage), le dépôt ne fait rien, sauf celui d'une forme, que l'outil prend ; en Couleurs indexées,
    // une forme n'a pas de calque où aller (PhotoCraft 99ccaed182)
    if (ShapePicker::presetFromMime(e->mimeData()) && session_->doc().color.format.mode == img::ColorMode::Indexed) return e->ignore();
    if (ShapePicker::presetFromMime(e->mimeData()) && shapeForTool(e->position())) {
        e->setDropAction(Qt::CopyAction);
        e->accept();
        return;
    }
    if (session_->previewing() || !session_->docRect().contains(dropPixel(*this, e->position())) ||
        (ShapePicker::presetFromMime(e->mimeData()) && (rulerAt(unrotate(e->position())) || isTransforming()))) {
        e->ignore();
        return;
    }
    e->setDropAction(Qt::CopyAction);
    e->accept();
}

void CanvasWidget::dropEvent(QDropEvent* e)
{
    if (const auto* shape = ShapePicker::presetFromMime(e->mimeData())) {
        e->ignore();
        if (session_->doc().color.format.mode == img::ColorMode::Indexed) return;
        if (shapeForTool(e->position())) {
            e->setDropAction(Qt::CopyAction);
            e->accept();
            emit shapeChosen(*shape);
            return;
        }
        const QRect doc = session_->docRect();
        if (session_->previewing() || isTransforming() || rulerAt(unrotate(e->position())) || !doc.contains(dropPixel(*this, e->position()))) return;
        // PhotoCraft (shape_place) : centrer le motif sous le pointeur en gardant ses proportions.
        const QPointF at = toDoc(unrotate(e->position()));
        const double side = std::max(8.0, std::min(doc.width(), doc.height()) * 0.3);
        const auto path = img::fitPath(shape->path, at.x() - side / 2, at.y() - side / 2, side, side, true);
        const QColor fill = tools_->shape.fill.isValid() ? tools_->shape.fill : tools_->foreground;
        if (session_->newShapeLayer(path, session_->docColor(toToolColor(fill)), QString::fromStdString(shape->name), {}, tr("Créer une forme à partir du tracé"), true, {}, // PhotoCraft #31961
                                    tools_->shape.alignEdges) < 0) return;
        e->setDropAction(Qt::CopyAction);
        e->accept();
        return;
    }
    if (const img::Pattern* pattern = PatternPicker::presetFromMime(e->mimeData())) {
        e->setDropAction(Qt::CopyAction);
        e->accept();
        session_->dropPattern(img::Pattern(*pattern), dropPixel(*this, e->position()));
        return;
    }
    const std::optional<img::GradientPreset> preset = GradientPicker::presetFromMime(e->mimeData());
    if (!preset) {
        e->ignore();
        return;
    }
    e->setDropAction(Qt::CopyAction);
    e->accept();
    const auto rgb = [](const QColor& c) { return std::array<float, 3>{static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF())}; };
    const QPoint at = dropPixel(*this, e->position());
    if (session_->dropGradient(*preset, at, rgb(tools_->foreground), rgb(tools_->background)) >= 0)
        recorder::add(img::atn::gradientPresetOp(*preset, std::array{double(at.x()), double(at.y())}));
}

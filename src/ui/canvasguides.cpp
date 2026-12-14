// Règles, repères, grille et magnétisme de la vue, comme dans Photoshop : on tire un repère depuis une règle
// (Alt change son orientation), l'outil Déplacement (ou Ctrl avec un autre outil) le déplace, et le ramener sur une
// règle le supprime. Les tracés de rectangles, de tranches, de recadrage et le déplacement d'un calque s'aimantent
// aux repères, à la grille, aux calques, aux tranches et aux bords du document.
#include "canvaswidget.h"

#include "session.h"
#include "core/artboard.h"
#include "core/geometry.h"

#include <QPainter>

#include <cmath>

namespace {

constexpr int kRuler = 16;      // épaisseur des règles, en pixels d'écran
constexpr double kSnapPx = 8;   // portée du magnétisme, en pixels d'écran
constexpr double kGuideHit = 3; // portée d'un repère sous le pointeur

// Pas des graduations : 1, 2, 5 × 10^n pixels du document, au moins 50 pixels d'écran entre deux chiffres
double rulerStep(double zoom)
{
    double step = 1;
    for (int i = 0; i < 40; ++i) {
        for (const double m : {1.0, 2.0, 5.0})
            if (step * m * zoom >= 50) return step * m;
        step *= 10;
    }
    return step;
}

} // namespace

int CanvasWidget::rulerAt(QPointF pos) const
{
    if (!extras_.rulers) return 0;
    const bool top = pos.y() < kRuler, left = pos.x() < kRuler;
    if (top && left) return 3;
    return top ? 1 : left ? 2 : 0;
}

bool CanvasWidget::guideShown(const img::Guide& g) const
{
    // Repères de la zone de travail ou de plan de travail, selon Affichage › Afficher
    return img::isArtboardGuide(session_->doc(), g) ? extras_.artboardGuides : extras_.canvasGuides;
}

int CanvasWidget::guideAt(QPointF pos) const
{
    if (!extras_.guides) return -1;
    const auto& guides = session_->doc().guides;
    for (int i = static_cast<int>(guides.size()) - 1; i >= 0; --i) {
        const img::Guide& g = guides[static_cast<size_t>(i)];
        if (!guideShown(g)) continue;
        const QPointF s = fromDoc(QPointF(g.position, g.position));
        if (std::abs((g.vertical ? pos.x() - s.x() : pos.y() - s.y())) <= kGuideHit) return i;
    }
    return -1;
}

bool CanvasWidget::guidePress(QPointF pos, Qt::KeyboardModifiers mods)
{
    // Tirer un repère depuis une règle : la règle du haut donne un repère horizontal, celle de gauche un vertical
    if (const int r = rulerAt(pos); r == 1 || r == 2) {
        if (extras_.lockGuides) return true;
        guideDrag_ = -1;
        guideVertical_ = r == 2;
        guideFlip_ = mods & Qt::AltModifier;
        guideAt_ = toDoc(pos);
        drag_ = Drag::Guide;
        update();
        return true;
    }
    if (rulerAt(pos)) return true;
    // Un repère existant : avec l'outil Déplacement, ou Ctrl avec un autre outil
    const bool canGrab = tools_->tool == Tool::Move || (mods & Qt::ControlModifier);
    if (!canGrab || extras_.lockGuides) return false;
    const int hit = guideAt(pos);
    if (hit < 0) {
        if (!selectedGuides_.empty()) {
            selectedGuides_.clear();
            emit guideSelectionChanged();
            update();
        }
        return false;
    }
    // Maj + clic : ajoute le repère au choix ; un clic le choisit seul, puis le glisser le déplace
    if (mods & Qt::ShiftModifier) {
        if (std::erase(selectedGuides_, hit) == 0) selectedGuides_.push_back(hit);
        emit guideSelectionChanged();
        update();
        return true;
    }
    if (std::find(selectedGuides_.begin(), selectedGuides_.end(), hit) == selectedGuides_.end()) {
        selectedGuides_ = {hit};
        emit guideSelectionChanged();
    }
    guideDrag_ = hit;
    guideVertical_ = session_->doc().guides[static_cast<size_t>(hit)].vertical;
    guideFlip_ = false;
    guideMoved_ = false;
    guideAt_ = toDoc(pos);
    drag_ = Drag::Guide;
    update();
    return true;
}

bool CanvasWidget::guideVerticalNow() const
{
    return guideVertical_ != guideFlip_;
}

double CanvasWidget::guidePosition(QPointF docPos, Qt::KeyboardModifiers mods) const
{
    // Le repère suit le pointeur au pixel près ; Maj l'aimante aux graduations de la règle, et le magnétisme aux
    // calques, à la grille et aux bords
    const bool vertical = guideVerticalNow();
    double v = vertical ? docPos.x() : docPos.y();
    if (mods & Qt::ShiftModifier) {
        const double step = rulerStep(zoom_) / 10;
        return std::round(v / step) * step;
    }
    v = std::round(v);
    if (const auto s = snapValue(v, vertical, SnapAll & ~SnapGuides)) v = *s;
    return v;
}

void CanvasWidget::guideMove(QPointF pos, Qt::KeyboardModifiers mods)
{
    guideAt_ = toDoc(pos);
    if (guideDrag_ >= 0) {
        session_->moveGuide(guideDrag_, guidePosition(guideAt_, mods), QString());
        guideMoved_ = true;
    } else {
        guideFlip_ = mods & Qt::AltModifier;
    }
    update();
}

void CanvasWidget::guideRelease(QPointF pos)
{
    drag_ = Drag::None;
    // Ramené sur une règle, ou hors de la vue : supprimé (un nouveau repère n'est pas créé)
    const bool out = rulerAt(pos) || !rect().contains(pos.toPoint());
    if (guideDrag_ >= 0) {
        if (out) {
            selectedGuides_.clear();
            emit guideSelectionChanged();
            session_->removeGuides({guideDrag_}, tr("Supprimer le repère"));
        } else if (guideMoved_) {
            session_->commit(tr("Déplacer le repère"));
        }
    } else if (!out) {
        img::Guide g;
        g.vertical = guideVerticalNow();
        g.position = guidePosition(guideAt_, mods_);
        session_->addGuide(g, tr("Nouveau repère"));
    }
    guideDrag_ = -1;
    update();
}

std::optional<double> CanvasWidget::snapValue(double v, bool vertical, int kinds) const
{
    // La cible la plus proche dans la portée, parmi les sortes demandées et actives
    if (!extras_.snap) return std::nullopt;
    const double reach = kSnapPx / zoom_;
    std::optional<double> best;
    const auto consider = [&](double t) {
        if (std::abs(t - v) <= reach && (!best || std::abs(t - v) < std::abs(*best - v))) best = t;
    };
    const img::Document& doc = session_->doc();
    const double extent = vertical ? doc.width() : doc.height();
    if ((kinds & SnapGuides) && extras_.snapGuides && extras_.guides)
        for (const img::Guide& g : doc.guides)
            if (g.vertical == vertical && guideShown(g)) consider(g.position);
    if ((kinds & SnapGrid) && extras_.snapGrid && extras_.grid) {
        const double step = extras_.prefs.gridPixels(extent) / std::max(1, extras_.prefs.subdivisions);
        consider(std::round(v / step) * step);
    }
    if ((kinds & SnapBounds) && extras_.snapBounds) {
        consider(0);
        consider(extent);
    }
    if ((kinds & SnapLayers) && extras_.snapLayers)
        for (int i = 0; i < doc.layerCount(); ++i) {
            if (i == snapSkipLayer_ || doc.layer(i).group || !doc.shown(i)) continue;
            const img::Rect b = img::contentBounds(doc.layer(i));
            if (b.empty()) continue;
            const double a = vertical ? b.x : b.y, len = vertical ? b.w : b.h;
            consider(a);
            consider(a + len / 2);
            consider(a + len);
        }
    if ((kinds & SnapSlices) && extras_.snapSlices && (showSlices_ || sliceToolActive()))
        for (const img::Slice& s : doc.slices) {
            consider(vertical ? s.rect.x : s.rect.y);
            consider(vertical ? s.rect.x + s.rect.w : s.rect.y + s.rect.h);
        }
    return best;
}

QPointF CanvasWidget::snapPoint(QPointF d) const
{
    if (!extras_.snap) return d;
    if (const auto x = snapValue(d.x(), true, SnapAll)) d.setX(*x);
    if (const auto y = snapValue(d.y(), false, SnapAll)) d.setY(*y);
    return d;
}

QPointF CanvasWidget::snapMove(QPointF delta) const
{
    // Déplacement d'un calque : ses bords et son centre s'aimantent ; le plus petit écart l'emporte sur chaque axe
    if (!extras_.snap || moveBounds_.empty()) return delta;
    for (const bool vertical : {true, false}) {
        const double base = vertical ? moveBounds_.x + delta.x() : moveBounds_.y + delta.y();
        const double len = vertical ? moveBounds_.w : moveBounds_.h;
        std::optional<double> best;
        for (const double edge : {base, base + len / 2, base + len})
            if (const auto t = snapValue(edge, vertical, SnapAll))
                if (!best || std::abs(*t - edge) < std::abs(*best)) best = *t - edge;
        if (best) (vertical ? delta.rx() : delta.ry()) += *best;
    }
    return delta;
}

void CanvasWidget::updateSmartGuides(QPointF delta)
{
    // Comme Photoshop : un trait quand un bord ou le centre du calque déplacé tombe sur un bord ou le centre d'un autre
    // calque visible, ou du document ; le trait relie les deux objets
    smartGuides_.clear();
    if (!extras_.smartGuides || moveBounds_.empty()) return;
    const img::Document& doc = session_->doc();
    const QRectF m(moveBounds_.x + std::round(delta.x()), moveBounds_.y + std::round(delta.y()), moveBounds_.w, moveBounds_.h);
    std::vector<QRectF> targets{QRectF(0, 0, doc.width(), doc.height())};
    const int first = doc.active() >= 0 ? doc.subtreeStart(doc.active()) : 0; // contenu d'un groupe déplacé
    for (int i = 0; i < doc.layerCount(); ++i) {
        if ((i >= first && i <= doc.active()) || doc.isSelected(i) || i == snapSkipLayer_ || doc.layer(i).group || !doc.shown(i)) continue;
        const img::Rect b = img::contentBounds(doc.layer(i));
        if (!b.empty()) targets.emplace_back(b.x, b.y, b.w, b.h);
    }
    for (const QRectF& t : targets)
        for (const bool vertical : {true, false}) {
            const double ms[3] = {vertical ? m.left() : m.top(), vertical ? m.center().x() : m.center().y(), vertical ? m.right() : m.bottom()};
            const double ts[3] = {vertical ? t.left() : t.top(), vertical ? t.center().x() : t.center().y(), vertical ? t.right() : t.bottom()};
            for (double a : ms)
                for (double b : ts) {
                    if (std::abs(a - b) > 0.25) continue;
                    // Trait le long de l'autre axe, des deux objets réunis
                    const double lo = vertical ? std::min(m.top(), t.top()) : std::min(m.left(), t.left());
                    const double hi = vertical ? std::max(m.bottom(), t.bottom()) : std::max(m.right(), t.right());
                    smartGuides_.push_back(vertical ? QLineF(a, lo, a, hi) : QLineF(lo, a, hi, a));
                }
        }
}

void CanvasWidget::paintSmartGuides(QPainter& p)
{
    if (smartGuides_.empty()) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(QPen(extras_.prefs.smartGuideColor, 1));
    for (const QLineF& l : smartGuides_) {
        const QPointF a = fromDoc(l.p1()), b = fromDoc(l.p2());
        p.drawLine(QPointF(std::round(a.x()) + 0.5, std::round(a.y()) + 0.5), QPointF(std::round(b.x()) + 0.5, std::round(b.y()) + 0.5));
    }
    p.restore();
}

void CanvasWidget::paintPixelGrid(QPainter& p, const QRect& exposed)
{
    // Grille de pixels de Photoshop : au-delà de 500 %, un trait gris clair entre les pixels
    if (!extras_.pixelGrid || zoom_ <= 5) return;
    const img::Document& doc = session_->doc();
    const QRectF area = QRectF(fromDoc(QPointF(0, 0)), fromDoc(QPointF(doc.width(), doc.height()))).intersected(QRectF(exposed));
    if (area.isEmpty()) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(QPen(QColor(128, 128, 128, 90), 1));
    const QPointF a = toDoc(area.topLeft()), b = toDoc(area.bottomRight());
    for (int x = std::max(0, static_cast<int>(std::floor(a.x()))); x <= std::min(doc.width(), static_cast<int>(std::ceil(b.x()))); ++x) {
        const double sx = std::round(fromDoc(QPointF(x, 0)).x()) + 0.5;
        p.drawLine(QPointF(sx, area.top()), QPointF(sx, area.bottom()));
    }
    for (int y = std::max(0, static_cast<int>(std::floor(a.y()))); y <= std::min(doc.height(), static_cast<int>(std::ceil(b.y()))); ++y) {
        const double sy = std::round(fromDoc(QPointF(0, y)).y()) + 0.5;
        p.drawLine(QPointF(area.left(), sy), QPointF(area.right(), sy));
    }
    p.restore();
}

void CanvasWidget::paintLayerEdges(QPainter& p)
{
    // Contours du calque : le cadre des pixels du calque actif, en bleu comme dans Photoshop
    if (!extras_.layerEdges) return;
    const img::Layer* l = session_->doc().activeLayer();
    if (!l || !l->hasPixels()) return;
    const img::Rect r = img::contentBounds(*l);
    if (r.empty()) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(QPen(QColor(0, 120, 255), 1));
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(fromDoc(QPointF(r.x, r.y)), fromDoc(QPointF(r.x + r.w, r.y + r.h))).adjusted(0.5, 0.5, -0.5, -0.5));
    p.restore();
}

void CanvasWidget::paintGrid(QPainter& p, const QRect& exposed)
{
    paintPixelGrid(p, exposed);
    paintLayerEdges(p);
    if (!extras_.grid) return;
    const img::Document& doc = session_->doc();
    const QRectF area = QRectF(fromDoc(QPointF(0, 0)), fromDoc(QPointF(doc.width(), doc.height()))).intersected(QRectF(exposed));
    if (area.isEmpty()) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    const int sub = std::max(1, extras_.prefs.subdivisions);
    for (const bool vertical : {true, false}) {
        const double major = extras_.prefs.gridPixels(vertical ? doc.width() : doc.height());
        const double step = major / sub;
        if (step * zoom_ < 4) continue; // trop serré pour être lisible
        const double len = vertical ? doc.width() : doc.height();
        for (int k = 0; k * step <= len + 1e-6; ++k) {
            const bool isMajor = k % sub == 0;
            QColor c = extras_.prefs.gridColor;
            if (!isMajor) c.setAlpha(110); // subdivisions plus discrètes
            QPen pen(c, 1);
            if (extras_.prefs.gridStyle == 1) pen.setStyle(Qt::DashLine);
            if (extras_.prefs.gridStyle == 2) pen.setStyle(Qt::DotLine);
            p.setPen(pen);
            const QPointF s = fromDoc(QPointF(k * step, k * step));
            if (vertical) p.drawLine(QPointF(std::round(s.x()) + 0.5, area.top()), QPointF(std::round(s.x()) + 0.5, area.bottom()));
            else p.drawLine(QPointF(area.left(), std::round(s.y()) + 0.5), QPointF(area.right(), std::round(s.y()) + 0.5));
        }
    }
    p.restore();
}

void CanvasWidget::paintGuides(QPainter& p)
{
    const auto& guides = session_->doc().guides;
    const bool dragging = drag_ == Drag::Guide;
    if ((!extras_.guides || guides.empty()) && !dragging) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    const auto line = [&](bool vertical, double position, QColor color) {
        QPen pen(color, 1);
        if (extras_.prefs.guideStyle == 1) pen.setStyle(Qt::DashLine);
        p.setPen(pen);
        const QPointF s = fromDoc(QPointF(position, position));
        if (vertical) p.drawLine(QPointF(std::round(s.x()) + 0.5, 0), QPointF(std::round(s.x()) + 0.5, height()));
        else p.drawLine(QPointF(0, std::round(s.y()) + 0.5), QPointF(width(), std::round(s.y()) + 0.5));
    };
    if (extras_.guides)
        for (size_t i = 0; i < guides.size(); ++i) {
            const img::Guide& g = guides[i];
            if (!guideShown(g)) continue;
            QColor c = g.color ? QColor(g.color->r, g.color->g, g.color->b) : extras_.prefs.guideColor;
            // Repère choisi : plus sombre, comme dans Photoshop
            if (std::find(selectedGuides_.begin(), selectedGuides_.end(), static_cast<int>(i)) != selectedGuides_.end()) c = c.darker(170);
            line(g.vertical, g.position, c);
        }
    if (dragging && guideDrag_ < 0) line(guideVerticalNow(), guidePosition(guideAt_, mods_), extras_.prefs.guideColor);
    p.restore();
}

void CanvasWidget::paintRulers(QPainter& p)
{
    if (!extras_.rulers) return;
    p.save();
    p.resetTransform();
    p.setRenderHint(QPainter::Antialiasing, false);
    const QColor bg(50, 50, 50), fg(170, 170, 170);
    p.fillRect(QRect(0, 0, width(), kRuler), bg);
    p.fillRect(QRect(0, 0, kRuler, height()), bg);
    QFont f = p.font();
    f.setPixelSize(9);
    p.setFont(f);
    const double step = rulerStep(zoom_);
    for (const bool top : {true, false}) {
        const double lo = top ? toDoc(QPointF(kRuler, 0)).x() : toDoc(QPointF(0, kRuler)).y();
        const double hi = top ? toDoc(QPointF(width(), 0)).x() : toDoc(QPointF(0, height())).y();
        const double minor = step / 10;
        for (double v = std::floor(lo / minor) * minor; v <= hi; v += minor) {
            const double k = std::round(v / minor);
            const bool major = std::fmod(std::abs(k), 10) < 0.5, half = std::fmod(std::abs(k), 5) < 0.5;
            const double s = top ? fromDoc(QPointF(v, 0)).x() : fromDoc(QPointF(0, v)).y();
            const int len = major ? kRuler : half ? 6 : 3;
            p.setPen(fg);
            if (top) p.drawLine(QPointF(std::round(s) + 0.5, kRuler - len), QPointF(std::round(s) + 0.5, kRuler));
            else p.drawLine(QPointF(kRuler - len, std::round(s) + 0.5), QPointF(kRuler, std::round(s) + 0.5));
            if (major) {
                const QString text = QString::number(static_cast<long long>(std::llround(v)));
                if (top) p.drawText(QPointF(std::round(s) + 3, 9), text);
                else {
                    // Règle de gauche : chiffres écrits de haut en bas, comme dans Photoshop
                    for (int c = 0; c < text.size(); ++c) p.drawText(QPointF(2, std::round(s) + 9 + c * 8), text.mid(c, 1));
                }
            }
        }
    }
    // Position du pointeur sur les règles
    if (hover_) {
        p.setPen(QColor(230, 230, 230));
        p.drawLine(QPointF(lastPos_.x(), 0), QPointF(lastPos_.x(), kRuler));
        p.drawLine(QPointF(0, lastPos_.y()), QPointF(kRuler, lastPos_.y()));
    }
    p.fillRect(QRect(0, 0, kRuler, kRuler), bg.darker(120));
    p.setPen(QColor(30, 30, 30));
    p.drawLine(0, kRuler - 1, width(), kRuler - 1);
    p.drawLine(kRuler - 1, 0, kRuler - 1, height());
    p.restore();
}

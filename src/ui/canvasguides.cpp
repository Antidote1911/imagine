// Règles, repères, grille et magnétisme de la vue, comme dans Photoshop : on tire un repère depuis une règle
// (Alt change son orientation), l'outil Déplacement (ou Ctrl avec un autre outil) le déplace, et le ramener sur une
// règle le supprime. Les tracés de rectangles, de tranches, de recadrage et le déplacement d'un calque s'aimantent
// aux repères, à la grille, aux calques, aux tranches et aux bords du document.
#include "canvaswidget.h"

#include "session.h"
#include "core/artboard.h"
#include "core/geometry.h"

#include <QPainter>
#include <QPainterPath>

#include <array>
#include <cmath>
#include <span>

namespace {

constexpr int kRuler = 16;      // épaisseur des règles, en pixels d'écran
constexpr double kSnapPx = 7;   // portée du magnétisme, en pixels d'écran (PhotoCraft #16858)
constexpr double kGapPx = 8;    // celle des espacements égaux, un peu plus longue (#19831)
constexpr double kGuideHit = 3; // portée d'un repère sous le pointeur

// Repérer les voisins sur une rangée. Une colonne se traite en échangeant les axes.
// Les deux intervalles peuvent encadrer le calque déplacé ou se prolonger du même côté.
struct EqualGaps {
    double shift;
    std::vector<QLineF> marks; // tous les intervalles égaux de la rangée (PhotoCraft #28968)
};

std::optional<EqualGaps> equalGaps(QRectF moved, const std::vector<QRectF>& layers, bool horizontal, double reach)
{
    const auto axes = [horizontal](QRectF r) { return horizontal ? r : QRectF(r.y(), r.x(), r.height(), r.width()); };
    const QRectF m = axes(moved);
    const auto neighbour = [&](QRectF from, bool left) {
        std::optional<QRectF> best;
        for (const auto& layer : layers) {
            const QRectF t = axes(layer);
            if (t.top() >= m.bottom() || t.bottom() <= m.top() || t.top() >= from.bottom() || t.bottom() <= from.top()) continue;
            if (left ? t.right() <= from.left() && (!best || t.right() > best->right())
                     : t.left() >= from.right() && (!best || t.left() < best->left())) best = t;
        }
        return best;
    };
    const auto mark = [horizontal](QRectF a, QRectF b) {
        const double centre = (a.center().y() + b.center().y()) / 2;
        return horizontal ? QLineF(a.right(), centre, b.left(), centre) : QLineF(centre, a.right(), centre, b.left());
    };
    std::optional<EqualGaps> best;
    std::pair<QRectF, QRectF> ends; // la rangée trouvée, et son intervalle
    double gap = 0;
    const auto consider = [&](double shift, QRectF a, QRectF b, QRectF c) {
        if (std::abs(shift) > reach || (best && std::abs(shift) >= std::abs(best->shift))) return;
        if (a.right() >= b.left() || b.right() >= c.left()) return;
        best = EqualGaps{shift, {mark(a, b), mark(b, c)}};
        ends = {a, c};
        gap = b.left() - a.right();
    };
    const auto left = neighbour(m, true), right = neighbour(m, false);
    if (left && right) {
        const double shift = (left->right() + right->left() - m.width()) / 2 - m.left();
        consider(shift, *left, m.translated(shift, 0), *right);
    }
    if (left) {
        if (const auto prev = neighbour(*left, true)) {
            const double shift = left->right() + left->left() - prev->right() - m.left();
            consider(shift, *prev, *left, m.translated(shift, 0));
        }
    }
    if (right) {
        if (const auto next = neighbour(*right, false)) {
            const double shift = right->left() - (next->left() - right->right()) - m.right();
            consider(shift, m.translated(shift, 0), *right, *next);
        }
    }
    if (!best) return best;
    // De part et d'autre, tant que l'intervalle suivant est le même
    while (const auto prev = neighbour(ends.first, true)) {
        if (std::abs(ends.first.left() - prev->right() - gap) > 1e-6) break;
        best->marks.insert(best->marks.begin(), mark(*prev, ends.first));
        ends.first = *prev;
    }
    while (const auto next = neighbour(ends.second, false)) {
        if (std::abs(next->left() - ends.second.right() - gap) > 1e-6) break;
        best->marks.push_back(mark(ends.second, *next));
        ends.second = *next;
    }
    return best;
}

} // namespace

namespace {

// Décimales des chiffres d'un pas : aucune pour des unités entières, au moins deux sous 1
int rulerDecimals(double step, bool whole)
{
    if (whole) return 0;
    int d = 0;
    for (double s = step; d < 6 && std::abs(s - std::round(s)) > 1e-6 * std::max(s, 1.0); s *= 10) ++d;
    return step < 1 ? std::max(d, 2) : d;
}

} // namespace

// Pas des graduations (PhotoCraft #26013), au moins 40 pixels d'écran entre deux chiffres : à 100 %, un document à 300 ppp
// est chiffré tous les 50 px, 1 po, 1 cm, 5 mm, 12 pt et 1 pica. Des unités entières (1, 2, 5 × 10^n), et des fractions
// seulement quand une unité dépasse 320 pixels d'écran ; les points vont par multiples de 12.
// La règle de gauche écrit un nombre de haut en bas : ses chiffres s'écartent assez pour qu'il tienne (PhotoCraft #26874).
RulerTicks rulerTicks(int unit, double screenPerUnit, int digits)
{
    enum { Pixels = 0, Points = 4, Picas = 5 };
    if (!std::isfinite(40 / screenPerUnit) || screenPerUnit <= 0) return {1, 10};
    const auto wide = [=](double step) {
        double gap = 40;
        if (digits > 0) {
            const int d = rulerDecimals(step, unit == Pixels);
            gap = std::max(gap, 15.3 + 8.4 * (std::min(digits, 7) + d + (d > 0) - 1));
        }
        return step * screenPerUnit >= gap;
    };
    const auto whole = [wide](double base) {
        for (double e = base; e < 1e14; e *= 10)
            for (const double m : {1.0, 2.0, 5.0})
                if (wide(e * m)) return e * m;
        return base;
    };
    const bool fractions = unit != Pixels && screenPerUnit > 320;
    if (unit == Points && !fractions) {
        for (const double s : {1.0, 2.0, 3.0, 6.0, 12.0, 24.0, 36.0, 72.0})
            if (wide(s)) return {s, s >= 6 ? 6 : 10};
        return {whole(144), 6};
    }
    double step = 0;
    if (fractions)
        for (int e = -6; e < 0 && step == 0; ++e)
            for (const double m : {1.0, 2.0, 2.5, 5.0})
                if (step == 0 && wide(m * std::pow(10, e))) step = m * std::pow(10, e);
    if (step == 0) step = whole(1);
    return {step, unit == Picas && step == 1 ? 6 : 10};
}

// Les graduations de la règle du haut ou de gauche. Celle de gauche compte les chiffres du plus long nombre qu'elle peut
// écrire : au bas du document, ou à un bord de la vue
RulerTicks CanvasWidget::shownTicks(bool top) const
{
    const img::Document& doc = session_->doc();
    const int unit = extras_.prefs.rulerUnit;
    const double px = Preferences::unitPixels(unit, top ? doc.width() : doc.height(), doc.resolution);
    if (top) return rulerTicks(unit, zoom_ * viewStretch() * px);
    const double zero = doc.rulerZero[1];
    const double far = std::max({std::abs(zero), std::abs(doc.height() - zero), std::abs(rulerDoc(0, false) - zero), std::abs(rulerDoc(height(), false) - zero)});
    return rulerTicks(unit, zoom_ * px, static_cast<int>(std::floor(std::log10(std::max(far / px, 1.)))) + 1);
}

// Les règles restent droites sur une vue tournée, à l'échelle de l'image, leur zéro là où elle montre le point zéro ; elles suivent sa
// symétrie et le format de ses pixels (PhotoCraft #1835, #3233)
double CanvasWidget::rulerScreen(double v, bool top) const
{
    const auto& zero = session_->doc().rulerZero;
    const QPointF at = viewRotation().map(fromDoc(QPointF(zero[0], zero[1])));
    return top ? at.x() + (v - zero[0]) * zoom_ * viewStretch() * (viewFlipped_ ? -1 : 1) : at.y() + (v - zero[1]) * zoom_;
}

double CanvasWidget::rulerDoc(double screen, bool top) const
{
    const auto& zero = session_->doc().rulerZero;
    const QPointF at = viewRotation().map(fromDoc(QPointF(zero[0], zero[1])));
    return top ? zero[0] + (screen - at.x()) / (zoom_ * viewStretch() * (viewFlipped_ ? -1 : 1)) : zero[1] + (screen - at.y()) / zoom_;
}

int CanvasWidget::rulerAt(QPointF pos) const
{
    if (!extras_.rulers) return 0;
    pos = viewRotation().map(pos); // elles ne tournent pas avec l'image
    const bool top = pos.y() < kRuler, left = pos.x() < kRuler;
    if (top && left) return 3;
    return top ? 1 : left ? 2 : 0;
}

// Repères de la zone de travail ou de plan de travail, selon Affichage › Afficher. Quand un plan de travail est actif, un
// repère qui tombe dedans ne court que sur lui, et celui d'un autre plan ne se montre qu'avec la préférence (PhotoCraft
// #26787, #27081)
std::optional<CanvasWidget::GuidePlace> CanvasWidget::guidePlace(const img::Guide& g) const
{
    const img::Document& doc = session_->doc();
    if (!(img::isArtboardGuide(doc, g) ? extras_.artboardGuides : extras_.canvasGuides)) return std::nullopt;
    const GuidePlace whole{extras_.prefs.guideColor, extras_.prefs.guideStyle == 1, std::nullopt};
    const int active = img::artboardOf(doc, doc.activeOrNone());
    if (active < 0) return whole;
    const auto on = [&](int i) -> std::optional<Reach> {
        if (!doc.layer(i).artboard) return std::nullopt;
        const img::Rect& r = doc.layer(i).artboard->rect;
        const double at = g.position;
        if (g.vertical ? at <= r.x || at >= r.x + r.w : at <= r.y || at >= r.y + r.h) return std::nullopt;
        return g.vertical ? Reach{double(r.y), double(r.y + r.h)} : Reach{double(r.x), double(r.x + r.w)};
    };
    const GuidePlace board{extras_.prefs.artboardGuideColor, extras_.prefs.artboardGuideStyle == 1, on(active)};
    if (board.span) return board;
    for (int i = doc.layerCount() - 1; i >= 0; --i)
        if (const auto span = on(i)) return extras_.prefs.inactiveArtboardGuides ? std::optional(GuidePlace{board.color, board.dashed, span}) : std::nullopt;
    return whole;
}

int CanvasWidget::guideAt(QPointF pos) const
{
    if (!extras_.guides) return -1;
    const auto& guides = session_->doc().guides;
    for (int i = static_cast<int>(guides.size()) - 1; i >= 0; --i) {
        const img::Guide& g = guides[static_cast<size_t>(i)];
        const auto place = guidePlace(g);
        if (!place) continue;
        const QPointF d = toDoc(pos);
        if (place->span && ((g.vertical ? d.y() : d.x()) < place->span->lo || (g.vertical ? d.y() : d.x()) > place->span->hi)) continue;
        const QPointF s = fromDoc(QPointF(g.position, g.position));
        if (std::abs((g.vertical ? pos.x() - s.x() : pos.y() - s.y())) <= kGuideHit) return i;
    }
    return -1;
}

// Ctrl prend un repère avec les outils à qui il donne l'outil Déplacement ; les plumes, les formes, la sélection de tracé, le
// recadrage et les tranches gardent leur propre Ctrl (PhotoCraft #6294)
bool CanvasWidget::grabsGuides(Qt::KeyboardModifiers mods) const
{
    return tools_->tool == Tool::Move || moveStandIn(mods & ~Qt::AltModifier);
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
    if (rulerAt(pos)) { // leur coin : on en tire le point zéro (PhotoCraft #2955)
        guideAt_ = QPointF(session_->doc().rulerZero[0], session_->doc().rulerZero[1]);
        drag_ = Drag::RulerZero;
        updateCursorShape();
        return true;
    }
    // Un repère existant : avec l'outil Déplacement, ou Ctrl avec un outil dont Ctrl est ce Déplacement
    if (!grabsGuides(mods) || extras_.lockGuides) return false;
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
    // Avec Déplacement, attendre le relâchement pour distinguer Ctrl + clic
    // d'un glisser. Avec un autre outil, Ctrl sert déjà à saisir le repère.
    pressMods_ = tools_->tool == Tool::Move ? mods : Qt::NoModifier;
    if (!(pressMods_ & Qt::ControlModifier) && std::find(selectedGuides_.begin(), selectedGuides_.end(), hit) == selectedGuides_.end()) {
        selectedGuides_ = {hit};
        emit guideSelectionChanged();
    }
    guideDrag_ = hit;
    guideFrom_ = session_->doc().guides[static_cast<size_t>(hit)].position;
    guideVertical_ = session_->doc().guides[static_cast<size_t>(hit)].vertical;
    guideFlip_ = false;
    guideMoved_ = false;
    guideTurn_ = mods & Qt::AltModifier;
    guideAt_ = toDoc(pos);
    drag_ = Drag::Guide;
    update();
    return true;
}

bool CanvasWidget::guideVerticalNow() const
{
    return guideVertical_ != guideFlip_;
}

// La graduation la plus proche, comptée depuis le point zéro des règles
double CanvasWidget::onRulerTick(double v, bool vertical) const
{
    const img::Document& doc = session_->doc();
    const double px = Preferences::unitPixels(extras_.prefs.rulerUnit, vertical ? doc.width() : doc.height(), doc.resolution);
    const RulerTicks ticks = shownTicks(vertical);
    const double step = ticks.step / ticks.parts * px, zero = doc.rulerZero[vertical ? 0 : 1];
    return zero + std::round((v - zero) / step) * step;
}

// Maj : aux graduations, sinon ce qui aimante un repère (craft-libs Rulers::landing)
QPointF CanvasWidget::rulerZeroAt(QPointF pos, Qt::KeyboardModifiers mods) const
{
    const QPointF at = toDoc(pos);
    if (mods & Qt::ShiftModifier) return {onRulerTick(at.x(), true), onRulerTick(at.y(), false)};
    if (mods & Qt::ControlModifier) return at;
    return {snapValue(at.x(), true, SnapAll).value_or(at.x()), snapValue(at.y(), false, SnapAll).value_or(at.y())};
}

std::optional<img::Guide> CanvasWidget::draggedGuide() const
{
    if (drag_ != Drag::Guide) return std::nullopt;
    const auto& guides = session_->doc().guides;
    if (guideDrag_ >= 0) return guideMoved_ && guideDrag_ < static_cast<int>(guides.size()) ? std::optional(guides[static_cast<size_t>(guideDrag_)]) : std::nullopt;
    return img::Guide{.vertical = guideVerticalNow(), .position = guidePosition(guideAt_, mods_)};
}

double CanvasWidget::guidePosition(QPointF docPos, Qt::KeyboardModifiers mods) const
{
    // Le repère suit le pointeur au pixel près ; Maj l'aimante aux graduations de la règle, et le magnétisme aux
    // calques, à la grille et aux bords
    const bool vertical = guideVerticalNow();
    double v = vertical ? docPos.x() : docPos.y();
    if (mods & Qt::ShiftModifier) return onRulerTick(v, vertical);
    v = std::round(v);
    if (const auto s = snapValue(v, vertical, SnapAll & ~SnapGuides)) v = *s;
    return v;
}

void CanvasWidget::guideMove(QPointF pos, Qt::KeyboardModifiers mods)
{
    if (guideDrag_ >= 0 && !guideMoved_ && ((pressMods_ & Qt::ControlModifier) || guideTurn_)) {
        if (QLineF(fromDoc(guideAt_), pos).length() < 3) return;
        if (std::find(selectedGuides_.begin(), selectedGuides_.end(), guideDrag_) == selectedGuides_.end()) {
            selectedGuides_ = {guideDrag_};
            emit guideSelectionChanged();
        }
    }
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
    const bool out = rulerAt(pos) || !rect().contains(viewRotation().map(pos).toPoint());
    if (guideDrag_ >= 0) {
        if (out) {
            selectedGuides_.clear();
            emit guideSelectionChanged();
            session_->removeGuides({guideDrag_}, tr("Supprimer le repère"));
        } else if (guideMoved_) {
            session_->commit(tr("Déplacer le repère"));
            if (guideDrag_ < int(session_->doc().guides.size())) emit guidePlaced(session_->doc().guides[size_t(guideDrag_)], false);
        } else if (guideTurn_) {
            // Alt + clic : le repère change de sens à la même position ; il reste choisi, sauf avec Ctrl et l'outil Déplacement
            // (PhotoCraft #29718)
            std::vector<img::Guide> guides = session_->doc().guides;
            img::Guide& g = guides[size_t(guideDrag_)];
            g.vertical = !g.vertical;
            const img::Guide turned = g;
            if (pressMods_ & Qt::ControlModifier) selectedGuides_.clear();
            else selectedGuides_ = {guideDrag_};
            session_->setGuides(std::move(guides), tr("Déplacer le repère"));
            emit guideSelectionChanged();
            emit guidePlaced(turned, false);
        } else if (pressMods_ & Qt::ControlModifier) {
            if (std::erase(selectedGuides_, guideDrag_) == 0) selectedGuides_.push_back(guideDrag_);
            emit guideSelectionChanged();
        }
    } else if (!out) {
        img::Guide g;
        g.vertical = guideVerticalNow();
        g.position = guidePosition(guideAt_, mods_);
        session_->addGuide(g, tr("Nouveau repère"));
        emit guidePlaced(g, true);
    }
    guideDrag_ = -1;
    update();
}

bool CanvasWidget::snapSkips(int layer) const
{
    if (layer == snapSkipLayer_) return true;
    const img::Document& doc = session_->doc();
    // Des pixels sélectionnés s'aimantent aux repères, à la zone de travail et aux plans de travail, à aucun calque (PhotoCraft #28927)
    if (drag_ == Drag::MoveSelected) return !doc.layer(layer).artboard || doc.isSelected(layer);
    if (drag_ == Drag::BoardMove && std::ranges::count(movedLayers(), layer)) return true;
    // Recadrage en perspective : les plans de travail seuls (PhotoCraft #18087)
    if (tools_->tool == Tool::PerspectiveCrop && !doc.layer(layer).artboard) return true;
    // Tout ce que le glisser déplace : calques choisis ou liés, contenu des groupes
    // Le contour d'une sélection et un tracé du panneau ne sont pas le calque : il reste une cible
    if (drag_ == Drag::Transform && session_->transformingPath()) return session_->transformingPathIndex() == Session::kLayerPath && layer == doc.activeOrNone();
    if (drag_ == Drag::MoveLayer || (drag_ == Drag::Transform && !session_->transformingOutline()))
        for (const int b : session_->movedBlocks())
            if (layer <= b && layer >= doc.subtreeStart(b)) return true;
    if (drag_ == Drag::ShapeBox) return doc.isSelected(layer);
    // Sélection de tracé : ni la forme déplacée, ni les calques entièrement verrouillés (PhotoCraft #20769)
    if (drag_ == Drag::PathEdit && selectingComponents())
        return (session_->editedPath() == Session::kLayerPath && layer == doc.activeOrNone()) || (doc.layer(layer).allLocks() & img::LockAll);
    return false;
}

// Le cadre d'un calque, déplacé ou cible : ce qu'il montre, ou le tracé d'une forme à contour (PhotoCraft #28922).
// Une forme n'a pas de pixels : son cadre se calcule, une fois par état de la forme.
img::Rect CanvasWidget::snapBounds(const img::Layer& l, bool shown) const
{
    if (!l.shape || !l.vmask) {
        if (drag_ == Drag::None || !l.hasPixels()) return img::contentBounds(l);
        const auto [it, fresh] = pixelFrames_.try_emplace(l.uid);
        PixelFrame& f = it->second;
        if (fresh || f.pixels.color() != l.pixels.color() || !f.pixels.sameTiles(l.pixels)) f = {l.pixels, img::contentBounds(l).translated(-l.x, -l.y)};
        return f.frame.empty() ? img::Rect{} : f.frame.translated(l.x, l.y);
    }
    const img::Document& doc = session_->doc();
    ShapeFrames& f = shapeFrames_[l.uid];
    const img::SampleType sample = doc.color.format.sample;
    if (!f.valid || !(f.mask == *l.vmask) || f.stroke != l.stroke || f.aligned != l.alignEdges || f.filled != (l.fill != nullptr) || f.sample != sample ||
        !(f.canvas == doc.bounds())) {
        f = {true, *l.vmask, l.stroke, l.alignEdges, l.fill != nullptr, sample, doc.bounds(), {}, {}};
        f.shown = img::shapeFrame(l, sample, f.canvas);
        f.snaps = img::strokedPathFrame(l, sample, f.canvas).value_or(f.shown);
    }
    return shown ? f.shown : f.snaps;
}

const TypeGuides* CanvasWidget::typeGuidesOf(const img::Layer& l) const
{
    if (!l.text) return nullptr;
    TypeFrame& f = typeFrames_[l.uid];
    if (f.text != l.text) f = {l.text, typeGuides(*l.text)};
    return f.guides ? &*f.guides : nullptr;
}

bool CanvasWidget::snapsTo(int i) const
{
    const img::Document& doc = session_->doc();
    const img::Layer& l = doc.layer(i);
    // Les bords et le centre de l'Arrière-plan sont ceux de la zone de travail : à « Limites du document » (PhotoCraft #27922)
    return !snapSkips(i) && (!l.group || l.artboard) && !(extras_.snap && l.background) && doc.shown(i);
}

// Un cadre et ses arrêts : les bords et le centre. Ceux d'un texte de point sont les bords de ses lettres, en pixels entiers, le
// début de sa ligne de base et le centre du calque (PhotoCraft, add_point_type_targets)
std::optional<QRectF> CanvasWidget::snapObject(const img::Layer& l) const
{
    if (const TypeGuides* t = typeGuidesOf(l)) {
        const QPointF a(std::round(t->glyphs.left()), std::round(t->glyphs.top())), b(std::round(t->glyphs.right()), std::round(t->glyphs.bottom()));
        return QRectF(a, b);
    }
    const img::Rect b = l.artboard ? l.artboard->rect : snapBounds(l);
    return b.empty() ? std::nullopt : std::optional(QRectF(b.x, b.y, b.w, b.h));
}

bool CanvasWidget::fillsCanvas(const img::Layer& l, const QRectF& r) const
{
    return extras_.snap && !l.artboard && r == QRectF(session_->docRect());
}

std::vector<CanvasWidget::SnapStop> CanvasWidget::snapStops(const img::Layer& l, bool vertical) const
{
    const auto object = snapObject(l);
    if (!object) return {};
    const QRectF& r = *object;
    const auto side = [vertical](QRectF q) { return vertical ? std::array{q.left(), q.right(), q.top(), q.bottom()} : std::array{q.top(), q.bottom(), q.left(), q.right()}; };
    const auto [a, b, lo, hi] = side(r);
    const TypeGuides* t = typeGuidesOf(l);
    // Un calque qui remplit le canevas : ses bords sont ceux du canevas, à « Limites du document » (PhotoCraft #32908)
    if (!t && fillsCanvas(l, r)) return {{(a + b) / 2, lo, hi}};
    if (!t) return {{a, lo, hi}, {(a + b) / 2, lo, hi}, {b, lo, hi}};
    std::vector<SnapStop> out{{a, lo, hi}, {b, lo, hi}};
    out.push_back(vertical ? SnapStop{t->origin.x(), t->origin.y(), std::max(r.bottom(), t->origin.y())} : SnapStop{t->origin.y(), t->origin.x(), std::max(r.right(), t->origin.x())});
    if (const img::Rect whole = snapBounds(l); !whole.empty()) {
        const auto [c, d, from, to] = side(QRectF(whole.x, whole.y, whole.w, whole.h));
        out.push_back({(c + d) / 2, from, to});
    }
    return out;
}

// Le cadre commun de ce que le glisser déplace ; un groupe compte en entier, avec ses contours (PhotoCraft)
img::Rect CanvasWidget::movedBounds(bool shown) const
{
    const img::Document& doc = session_->doc();
    img::Rect all;
    for (const int b : session_->movedBlocks())
        for (int k = doc.subtreeStart(b); k <= b; ++k) {
            const img::Layer& l = doc.layer(k);
            const img::Rect r = l.artboard ? l.artboard->rect : l.group ? img::Rect{} : snapBounds(l, shown || k != b);
            if (!r.empty()) all = all.empty() ? r : all.united(r);
        }
    return all;
}

// Les bords et le centre de la sélection attirent, quel que soit Affichage › Magnétisme sur, sauf ce qui la déplace, elle ou ses
// pixels (PhotoCraft #6290), une ellipse, un rectangle, une rangée ou une colonne de sélection en cours de tracé (#28094, #18173),
// et une forme que l'on dessine (#32891)
std::optional<QRectF> CanvasWidget::selectionTarget() const
{
    const img::Document& doc = session_->doc();
    if (!doc.hasSelection() || drag_ == Drag::MoveSelected || drag_ == Drag::MoveOutline || (drag_ == Drag::MoveLayer && moveCarries_) || isTransforming()) return std::nullopt;
    const bool line = tools_->tool == Tool::SingleRowMarquee || tools_->tool == Tool::SingleColumnMarquee;
    if (drag_ != Drag::MoveLayer && (line || (tools_->marquee() && drag_ != Drag::Guide))) return std::nullopt;
    if (ToolState::shapeTool(tools_->tool) && (drag_ == Drag::None || drag_ == Drag::Shape)) return std::nullopt;
    const img::Rect b = doc.selection().bounds();
    return b.empty() ? std::nullopt : std::optional(QRectF(b.x, b.y, b.w, b.h));
}

// along : l'étendue de ce qui bouge le long du repère ; un repère de plan de travail n'attire que sur sa longueur dessinée
std::optional<double> CanvasWidget::snapValue(double v, bool vertical, int kinds, const std::vector<Reach>& along) const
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
            if (g.vertical == vertical)
                if (const auto place = guidePlace(g);
                    place && (!place->span || std::ranges::all_of(along, [&](const Reach& r) { return r.lo <= place->span->hi && r.hi >= place->span->lo; })))
                    consider(g.position);
    if ((kinds & SnapGrid) && extras_.snapGrid && extras_.grid) {
        const double step = extras_.prefs.gridPixels(extent, session_->doc().resolution) / std::max(1, extras_.prefs.subdivisions);
        const double zero = doc.rulerZero[vertical ? 0 : 1]; // la grille part du point zéro des règles
        consider(zero + std::round((v - zero) / step) * step);
    }
    if (kinds & (SnapBounds | SnapCenter) && extras_.snapBounds) {
        consider(extent / 2);
        if (kinds & SnapBounds) {
            consider(0);
            consider(extent);
        }
    }
    if ((kinds & SnapLayers) && extras_.snapLayers)
        for (int i = 0; i < doc.layerCount(); ++i)
            if (snapsTo(i))
                for (const SnapStop& stop : snapStops(doc.layer(i), vertical)) consider(stop.at);
    if ((kinds & SnapSlices) && extras_.snapSlices)
        for (const img::Rect& r : sliceTargets()) {
            consider(vertical ? r.x : r.y);
            consider(vertical ? r.x + r.w : r.y + r.h);
        }
    if (kinds & SnapSelection)
        if (const auto r = selectionTarget()) {
            consider(vertical ? r->left() : r->top());
            consider(vertical ? r->center().x() : r->center().y());
            consider(vertical ? r->right() : r->bottom());
        }
    return best;
}

std::vector<int> CanvasWidget::movedLayers() const
{
    const img::Document& doc = session_->doc();
    std::vector<int> out;
    const auto add = [&](int i) {
        if (i < 0 || i >= doc.layerCount()) return;
        for (int k = doc.subtreeStart(i); k <= i; ++k) out.push_back(k);
    };
    if (drag_ == Drag::BoardMove && !boardMoved_.isNull()) add(doc.activeOrNone());
    else if (drag_ == Drag::BoardMove) add(boardMove_);
    else if (drag_ == Drag::MoveLayer)
        for (const int i : session_->movedBlocks()) add(i);
    else if (snapSkipLayer_ >= 0) add(snapSkipLayer_);
    return out;
}

std::vector<img::Rect> CanvasWidget::sliceTargets() const
{
    const img::Document& doc = session_->doc();
    std::vector<img::Rect> out;
    // Masquées (Affichage › Afficher › Tranches), elles n'attirent aucun outil ; affichées, elles n'attirent pas la Sélection de
    // tranche (PhotoCraft #27954)
    if (!showSlices_ || tools_->tool == Tool::SliceSelect || drag_ == Drag::Guide || isTransforming()) return out;
    const bool moves = tools_->tool == Tool::Move || drag_ == Drag::MoveLayer || drag_ == Drag::MoveSelected || drag_ == Drag::BoardMove;
    // Ceux dont le tracé s'aimante aux tranches, tel que mesuré par PhotoCraft (#27954, #32890, #26602) ; les autres non
    constexpr Tool drawn[] = {Tool::RectMarquee, Tool::EllipseMarquee, Tool::Rectangle, Tool::EllipseShape, Tool::Line, Tool::Crop, Tool::Slice};
    if (!moves && std::ranges::find(drawn, tools_->tool) == std::end(drawn)) return out;
    const std::vector<int> moved = movedLayers();
    // Une tranche qui suit un calque en mouvement, ou un groupe qui en contient un, n'est pas une cible
    const auto follows = [&](uint64_t uid) {
        for (int i = 0; i < doc.layerCount(); ++i)
            if (doc.layer(i).uid == uid)
                return std::ranges::any_of(moved, [&](int m) { return m >= doc.subtreeStart(i) && m <= i; });
        return false;
    };
    for (const img::Slice& s : doc.slices) {
        if (s.origin == img::Slice::Origin::Auto || (s.origin == img::Slice::Origin::Layer && follows(s.layerUid))) continue;
        if (const img::Rect r = s.rect.intersected(doc.bounds()); !r.empty()) out.push_back(r);
    }
    if (!out.empty()) out.push_back(doc.bounds()); // les tranches automatiques vont jusqu'aux bords du canevas
    return out;
}

int CanvasWidget::drawnSnapKinds() const
{
    const bool row = tools_->tool == Tool::SingleRowMarquee || tools_->tool == Tool::SingleColumnMarquee;
    return row ? SnapGuides | SnapGrid : ToolState::shapeTool(tools_->tool) || tools_->marquee() ? SnapGuides | SnapGrid | SnapSlices : SnapAll;
}

QPointF CanvasWidget::snapPoint(QPointF d) const
{
    if (!extras_.snap || snapHeld()) return d;
    // Rangée et Colonne : les repères et la grille seulement (PhotoCraft #28579). Un rectangle ou une ellipse de sélection et une
    // forme que l'on dessine : aussi les tranches ; ni les bords ni le centre du document, ni les autres calques, ni la sélection
    // (#16862, #16864, #19816, #28094, #32904)
    const int kinds = drawnSnapKinds();
    const auto x = snapValue(d.x(), true, kinds, {{d.y(), d.y()}}), y = snapValue(d.y(), false, kinds, {{d.x(), d.x()}});
    return {x.value_or(d.x()), y.value_or(d.y())};
}

bool CanvasWidget::useEqualGaps() const
{
    return drag_ == Drag::MoveLayer && extras_.snap && extras_.snapLayers && extras_.smartGuides && !(mods_ & Qt::ControlModifier);
}

// À 100 %, même sans magnétisme, deux intervalles égaux au pixel près se marquent pour un calque seul (#28342).
bool CanvasWidget::showEqualGaps() const
{
    if (useEqualGaps()) return true;
    if (drag_ != Drag::MoveLayer || !extras_.smartGuides || zoom_ != 1. || session_->movesMaskAlone() || session_->movesVectorMask()) return false;
    const auto moved = session_->movedBlocks();
    return moved.size() == 1 && !session_->doc().layer(moved.front()).group;
}

// Où les autres plans de travail affichés redisent la place d'où part le calque ou le groupe glissé seul : son coin supérieur
// gauche mesuré depuis celui du plan, et son coin inférieur droit depuis le coin inférieur droit du plan. Ces points attirent, à
// 100 % seulement ; ni un texte, ni un plan glissé, ni un calque hors d'un plan n'en ont (PhotoCraft #28347)
std::vector<QPointF> CanvasWidget::boardPoints() const
{
    std::vector<QPointF> out;
    if (drag_ != Drag::MoveLayer || tools_->tool != Tool::Move || !extras_.snapLayers || zoom_ != 1 || moveBounds_.empty() || isTransforming()) return out;
    const img::Document& doc = session_->doc();
    const std::vector<int> blocks = session_->movedBlocks();
    if (blocks.size() != 1 || doc.layer(blocks.front()).text) return out;
    const int home = img::artboardOf(doc, blocks.front());
    if (home < 0 || home == blocks.front()) return out;
    const img::Rect& from = doc.layer(home).artboard->rect;
    const QPointF first(moveBounds_.x - from.x, moveBounds_.y - from.y);
    const QPointF last(moveBounds_.x + moveBounds_.w - from.x - from.w, moveBounds_.y + moveBounds_.h - from.y - from.h);
    for (int i = 0; i < doc.layerCount(); ++i) {
        const img::Layer& l = doc.layer(i);
        if (!l.artboard || i == home || !l.visible) continue;
        const img::Rect& to = l.artboard->rect;
        out.push_back(QPointF(to.x, to.y) + first);
        out.push_back(QPointF(to.x + to.w, to.y + to.h) + last);
    }
    return out;
}

// À l'appui : les cadres qu'ont les calques d'un groupe, ou plusieurs calques, qu'on va glisser à 100 %. Un groupe s'aligne sur
// eux, non sur leur réunion, et eux seuls l'attirent (PhotoCraft #28346). Rien pour un plan de travail, des groupes mêlés à des
// calques ou un calque qui ne suit que par sa liaison, ni pour un texte, un réglage, l'Arrière-plan, un masque ou un effet.
void CanvasWidget::captureStartFrames()
{
    startFrames_.clear();
    startPulls_ = false;
    const img::Document& doc = session_->doc();
    const std::vector<int> blocks = session_->movedBlocks();
    if (tools_->tool != Tool::Move || zoom_ != 1 || blocks.empty() || isTransforming()) return;
    const auto groups = std::ranges::count_if(blocks, [&](int b) { return doc.layer(b).group; });
    if ((groups == 0 && blocks.size() == 1) || (groups != 0 && size_t(groups) != blocks.size())) return;
    if (std::ranges::any_of(blocks, [&](int b) { return doc.layer(b).artboard || !doc.isSelected(b); })) return;
    for (const int b : blocks)
        for (int i = doc.subtreeStart(b); i <= b; ++i) {
            const img::Layer& l = doc.layer(i);
            if (l.group || l.text || l.adjustment || l.background || !doc.shown(i)) continue;
            bool plain = true;
            for (int k = i; k >= 0 && plain; k = k == b ? -1 : doc.parentOf(k)) {
                const img::Layer& at = doc.layer(k);
                plain = !at.mask && !at.vmask && (!at.style || at.style->items.empty());
                if (k == i && at.shape) plain = !at.mask && (!at.style || at.style->items.empty()); // le tracé d'une forme n'est pas un masque
            }
            if (!plain) continue;
            if (const img::Rect r = snapBounds(l, i != b); !r.empty()) startFrames_.emplace_back(r.x, r.y, r.w, r.h);
        }
    startPulls_ = groups != 0;
}

// Les repères commentés du calque glissé sur la place d'où il part, quand un bord ou le centre y tombe juste ; elle n'attire
// pas (PhotoCraft #27204, #28344). Un seul calque, pas un groupe, glissé avec l'outil Déplacement lui-même. Sans magnétisme, et
// pour un plan de travail, à 100 % seulement, sans masque ni effet, ni texte ni Arrière-plan (#28343, #28348). Un trait déjà
// là pour un autre calque reste seul.
void CanvasWidget::appendStartGuides(QPointF delta, size_t others)
{
    if (drag_ != Drag::MoveLayer || tools_->tool != Tool::Move || !extras_.smartGuides || !extras_.snapLayers || (mods_ & Qt::ControlModifier) ||
        moveBounds_.empty() || isTransforming()) return;
    const std::vector<int> blocks = session_->movedBlocks();
    if (!startFrames_.empty() && actualSize()) {
        const QRectF box = QRectF(moveBounds_.x, moveBounds_.y, moveBounds_.w, moveBounds_.h).translated(std::round(delta.x()), std::round(delta.y()));
        const size_t first = smartGuides_.size();
        for (const QRectF& start : startFrames_) appendStartLines(start, box, others, false);
        // Un seul trait par place, aussi long que tous ceux qui y passent
        for (size_t i = first; i < smartGuides_.size(); ++i)
            for (size_t k = smartGuides_.size(); --k > i;) {
                QLineF& a = smartGuides_[i];
                const QLineF& b = smartGuides_[k];
                const bool vertical = a.x1() == a.x2() && b.x1() == b.x2() && a.x1() == b.x1();
                if (!vertical && !(a.y1() == a.y2() && b.y1() == b.y2() && a.y1() == b.y1())) continue;
                a = vertical ? QLineF(a.x1(), std::min(a.y1(), b.y1()), a.x1(), std::max(a.y2(), b.y2())) : QLineF(std::min(a.x1(), b.x1()), a.y1(), std::max(a.x2(), b.x2()), a.y1());
                smartGuides_.erase(smartGuides_.begin() + std::ptrdiff_t(k));
            }
        return;
    }
    if (blocks.size() != 1) return;
    const img::Layer& l = session_->doc().layer(blocks.front());
    if (l.group && !l.artboard) return;
    const bool plain = !l.mask && !l.vmask && (!l.style || l.style->items.empty()) && !l.text && !l.background;
    if ((l.artboard || !extras_.snap) && (!plain || zoom_ != 1)) return;
    const auto shift = QPointF(std::round(delta.x()), std::round(delta.y()));
    QRectF start(moveBounds_.x, moveBounds_.y, moveBounds_.w, moveBounds_.h);
    if (l.artboard) { // le plan a déjà suivi le pointeur, ou suivra : sa place est celle de l'appui
        if (movedBoards_.empty()) return;
        start = movedBoards_.front();
    }
    appendStartLines(start, start.translated(shift), others, extras_.snap); // avec le magnétisme, pas de trait du bas sur le haut du départ (#25408)
}

// Les traits de moved sur les bords et le centre de start, là où ils tombent juste
void CanvasWidget::appendStartLines(const QRectF& start, const QRectF& moved, size_t others, bool notBottomOnTop)
{
    constexpr double kExact = 1e-6;
    const std::vector<QPointF> points = boardPoints();
    for (const bool vertical : {true, false}) {
        const auto stops = [vertical](const QRectF& r) {
            return vertical ? std::array{r.left(), r.center().x(), r.right()} : std::array{r.top(), r.center().y(), r.bottom()};
        };
        const auto ends = [&](const QRectF& r, double at) { // où le trait s'arrête : au centre s'il passe par lui, sinon aux deux côtés
            const double middle = vertical ? r.center().y() : r.center().x();
            if (std::abs(stops(r)[1] - at) < kExact) return std::pair(middle, middle);
            return vertical ? std::pair(r.top(), r.bottom()) : std::pair(r.left(), r.right());
        };
        for (int j = 0; j < 3; ++j) {
            const double at = stops(start)[size_t(j)];
            bool meets = false;
            for (int i = 0; i < 3; ++i)
                meets = meets || (std::abs(stops(moved)[size_t(i)] - at) < kExact && !(notBottomOnTop && !vertical && i == 2 && j == 0));
            if (!meets) continue;
            const bool drawn = std::any_of(smartGuides_.begin(), smartGuides_.begin() + std::ptrdiff_t(std::min(others, smartGuides_.size())), [&](const QLineF& g) {
                return vertical ? g.x1() == g.x2() && std::abs(g.x1() - at) < 0.25 : g.y1() == g.y2() && std::abs(g.y1() - at) < 0.25;
            });
            // Le trait du départ continue jusqu'au point qu'un autre plan de travail en redit
            const bool repeated = std::ranges::any_of(points, [&](QPointF p) { return std::abs((vertical ? p.x() : p.y()) - at) < kExact; });
            if (drawn && !repeated) continue;
            const auto a = ends(moved, at), b = ends(start, at);
            double from = std::min(a.first, b.first), to = std::max(a.second, b.second);
            for (const auto& [one, other] : {std::pair(a, b), std::pair(b, a)}) {
                const double side = (other.first + other.second) / 2 - one.first;
                if (one.first == one.second && side > kExact) from = one.first;
                else if (one.first == one.second && side < -kExact) to = one.first;
            }
            if (to - from <= kExact) from = std::min(vertical ? moved.top() : moved.left(), vertical ? start.top() : start.left()), to = std::max(vertical ? moved.bottom() : moved.right(), vertical ? start.bottom() : start.right());
            smartGuides_.push_back(vertical ? QLineF(at, from, at, to) : QLineF(from, at, to, at));
        }
    }
}

// Les traits d'un bord ou du centre de ce qui bouge jusqu'aux points des autres plans de travail
void CanvasWidget::appendBoardGuides(const QRectF& m)
{
    if (mods_ & Qt::ControlModifier) return;
    constexpr double kExact = 1e-6;
    for (const QPointF p : boardPoints())
        for (const bool vertical : {true, false}) {
            const double at = vertical ? p.x() : p.y(), along = vertical ? p.y() : p.x();
            const double middle = vertical ? m.center().x() : m.center().y(), half = vertical ? m.center().y() : m.center().x();
            double lo = vertical ? m.top() : m.left(), hi = vertical ? m.bottom() : m.right();
            if (std::abs(middle - at) < kExact) lo = hi = half; // par le centre, le trait s'y arrête
            else if (std::abs((vertical ? m.left() : m.top()) - at) >= kExact && std::abs((vertical ? m.right() : m.bottom()) - at) >= kExact) continue;
            lo = std::min(lo, along);
            hi = std::max(hi, along);
            smartGuides_.push_back(vertical ? QLineF(at, lo, at, hi) : QLineF(lo, at, hi, at));
        }
}

// Les deux corrections d'un déplacement. Celle d'un repère ne tient que si le cadre l'atteint encore une fois les deux faites
// (PhotoCraft #27081) : la plus grande cède d'abord. pull(vertical, by) : la correction d'un axe quand l'autre est by.
template <class Pull, class By>
static auto settledPulls(const Pull& pull, const By& by)
{
    auto x = pull(true, std::nullopt), y = pull(false, std::nullopt);
    for (int pass = 0; pass < 4; ++pass) {
        const auto x2 = pull(true, std::optional(by(y))), y2 = pull(false, std::optional(by(x)));
        const bool lostX = std::abs(by(x2) - by(x)) > 1e-9 || bool(x2) != bool(x), lostY = std::abs(by(y2) - by(y)) > 1e-9 || bool(y2) != bool(y);
        if (!lostX && !lostY) break;
        if (lostX && (!lostY || std::abs(by(x)) >= std::abs(by(y)))) x = x2;
        else y = y2;
    }
    return std::pair(x, y);
}

// Un texte de point déplacé seul : sur chaque axe, le plus proche alignement des bords de ses lettres, du centre du calque ou
// du début de sa ligne de base (PhotoCraft, snap_moving_type)
QPointF CanvasWidget::snapMovedType(QPointF delta) const
{
    typeLines_.clear();
    if ((tools_->tool == Tool::Move && (mods_ & Qt::ControlModifier)) || (!extras_.snap && !extras_.smartGuides)) return delta;
    const double reach = extras_.snap ? kSnapPx / zoom_ : 1e-6; // sans magnétisme, un trait marque seulement la coïncidence
    if (!extras_.snap) delta = {std::round(delta.x()), std::round(delta.y())};
    const img::Document& doc = session_->doc();
    const QRectF glyphs = moveType_->glyphs.translated(delta), whole = QRectF(moveBounds_.x, moveBounds_.y, moveBounds_.w, moveBounds_.h).translated(delta);
    const QPointF origin = moveType_->origin + delta;
    std::vector<QRectF> neighbours;
    if (useEqualGaps()) appendLayerTargets(neighbours, true);
    struct Pull {
        double by;
        std::optional<QLineF> line; // rien pour un intervalle égal
    };
    std::array gapsPull{true, true};
    const auto pull = [&](bool vertical, std::optional<double> other) {
        const bool gaps = gapsPull[vertical ? 0 : 1];
        std::vector<SnapStop> stops;
        for (int i = 0; extras_.snapLayers && i < doc.layerCount(); ++i)
            if (snapsTo(i)) std::ranges::copy(snapStops(doc.layer(i), vertical), std::back_inserter(stops));
        const double along = vertical ? doc.height() : doc.width();
        const double low = vertical ? glyphs.left() : glyphs.top(), high = vertical ? glyphs.right() : glyphs.bottom();
        const double lo = vertical ? glyphs.top() : glyphs.left(), hi = vertical ? glyphs.bottom() : glyphs.right();
        const double middle = vertical ? whole.center().x() : whole.center().y();
        const double from = vertical ? whole.top() : whole.left(), to = vertical ? whole.bottom() : whole.right();
        const double foot = vertical ? origin.x() : origin.y(), side = vertical ? origin.y() : origin.x();
        std::optional<Pull> best;
        const auto consider = [&](double at, double a, double b, std::optional<SnapStop> stop) {
            if (!stop) return;
            const double by = stop->at - at;
            if (std::abs(by) > reach || (best && std::abs(by) >= std::abs(best->by) - 1e-9)) return; // à égalité, les bords d'abord
            const double t0 = std::min(a, stop->lo), t1 = std::max(b, stop->hi);
            best = Pull{by, vertical ? QLineF(stop->at, t0, stop->at, t1) : QLineF(t0, stop->at, t1, stop->at)};
        };
        // Par sorte de cible : les calques, puis les repères, la grille, le document et les tranches
        const auto nearest = [&](double at, double a, double b) -> std::optional<SnapStop> {
            std::optional<SnapStop> near;
            for (const SnapStop& stop : stops)
                if (!near || std::abs(stop.at - at) < std::abs(near->at - at)) near = stop;
            std::vector<Reach> reaches{{a, b}};
            if (other) reaches.push_back({a + *other, b + *other});
            if (const auto v = extras_.snap ? snapValue(at, vertical, SnapAll & ~SnapLayers, reaches) : std::nullopt; v && (!near || std::abs(*v - at) < std::abs(near->at - at)))
                near = SnapStop{*v, 0, along};
            return near;
        };
        consider(low, lo, hi, nearest(low, lo, hi));
        consider(high, lo, hi, nearest(high, lo, hi));
        consider(middle, from, to, nearest(middle, from, to));
        consider(foot, side, side, nearest(foot, side, side));
        if (gaps && neighbours.size() >= 2)
            if (const auto g = equalGaps(glyphs, neighbours, vertical, kGapPx / zoom_); g && (!best || std::abs(g->shift) < std::abs(best->by) - 1e-9)) best = Pull{g->shift, {}};
        return best;
    };
    const auto by = [](const std::optional<Pull>& p) { return p ? p->by : 0; };
    const auto settle = [&] {
        const auto [x, y] = settledPulls(pull, by);
        return std::array{x, y};
    };
    std::array<std::optional<Pull>, 2> pulls = settle();
    // Un intervalle égal ne compte que s'il tient encore, les deux corrections faites
    const QRectF landed = glyphs.translated(pulls[0] ? pulls[0]->by : 0, pulls[1] ? pulls[1]->by : 0);
    for (const bool vertical : {true, false})
        if (const auto& p = pulls[vertical ? 0 : 1]; p && !p->line && !equalGaps(landed, neighbours, vertical, 1e-6)) gapsPull[vertical ? 0 : 1] = false;
    if (!gapsPull[0] || !gapsPull[1]) pulls = settle();
    for (const auto& p : pulls)
        if (p && p->line && extras_.smartGuides) typeLines_.push_back(*p->line);
    if (!extras_.snap) return delta;
    return delta + QPointF(pulls[0] ? pulls[0]->by : 0, pulls[1] ? pulls[1]->by : 0);
}

QPointF CanvasWidget::snapBox(const QRectF& box, QPointF by, int kinds) const
{
    const QRectF r = box.translated(by);
    const auto pull = [&](bool vertical) {
        const double lo = vertical ? r.left() : r.top(), hi = vertical ? r.right() : r.bottom();
        const std::vector<Reach> along{vertical ? Reach{r.top(), r.bottom()} : Reach{r.left(), r.right()}};
        std::optional<double> best;
        for (const double edge : {lo, hi, (lo + hi) / 2}) // à distance égale, un bord l'emporte sur le centre
            if (const auto t = snapValue(edge, vertical, kinds, along); t && (!best || std::abs(*t - edge) < std::abs(*best))) best = *t - edge;
        return best.value_or(0);
    };
    return by + QPointF(pull(true), pull(false));
}

// Un clic sur la boîte ne l'aimante pas ; Ctrl arrête le magnétisme le temps du glisser
bool CanvasWidget::transformSnaps(Qt::KeyboardModifiers mods) const
{
    return extras_.snap && !(mods & Qt::ControlModifier) && drag_ == Drag::Transform && (transformDragged_ || frameTransform_);
}

// La boîte déplacée se pose par ses bords ou son centre, Torsion exceptée ; Maj ne garde qu'un axe (PhotoCraft)
QPointF CanvasWidget::snapTransformMove(QPointF by, Qt::KeyboardModifiers mods) const
{
    const bool shift = mods & Qt::ShiftModifier, across = std::abs(by.x()) >= std::abs(by.y());
    const auto oneAxis = [&](QPointF d) {
        if (shift) (across ? d.ry() : d.rx()) = 0;
        return d;
    };
    by = oneAxis(by);
    if (!transformSnaps(mods) || transformMode_ == TransformMode::Distort) return by;
    const QRectF& b = transformStart_.box;
    QPolygonF quad;
    for (const QPointF c : {b.topLeft(), b.topRight(), b.bottomRight(), b.bottomLeft()}) quad << transformStart_.map(c);
    return oneAxis(snapBox(quad.boundingRect(), by, SnapAll));
}

// Proportions libres : le coin se pose sur chaque axe. Liées, ou le milieu d'un côté : il reste sur sa droite et tombe
// exactement sur la ligne la plus proche (PhotoCraft #27062)
QPointF CanvasWidget::snapTransformHandle(QPointF at, QPointF fixed, QPointF path, bool edge) const
{
    const auto target = [&](QPointF p, bool vertical) {
        const double across = vertical ? p.y() : p.x();
        return snapValue(vertical ? p.x() : p.y(), vertical, SnapAll, {{across, across}});
    };
    if (path.isNull()) return {target(at, true).value_or(at.x()), target(at, false).value_or(at.y())};
    at = fixed + path * (QPointF::dotProduct(at - fixed, path) / QPointF::dotProduct(path, path));
    std::optional<double> best;
    QPointF to = at;
    for (const bool vertical : {true, false}) {
        const double along = vertical ? path.x() : path.y(), other = vertical ? path.y() : path.x();
        if (std::abs(along) < 1e-6 || (edge && std::abs(along) < std::abs(other))) continue;
        const double here = vertical ? at.x() : at.y();
        if (const auto t = target(at, vertical); t && (!best || std::abs(*t - here) < *best)) {
            best = std::abs(*t - here);
            to = fixed + path * ((*t - (vertical ? fixed.x() : fixed.y())) / along);
        }
    }
    return to;
}

// Une boîte droite d'au moins un pixel de côté tombe sur des pixels entiers ; tournée d'autre chose que d'un quart de tour,
// inclinée ou tordue, elle reste où on l'a mise (PhotoCraft #5751, on_pixel_grid)
static void onPixelGrid(TransformState& t)
{
    std::array<QPointF, 4> q;
    const std::array<QPointF, 4> corners{t.box.topLeft(), t.box.topRight(), t.box.bottomRight(), t.box.bottomLeft()};
    std::ranges::transform(corners, q.begin(), [&](QPointF p) { return t.map(p); });
    std::array<QPointF, 4> r;
    std::ranges::transform(q, r.begin(), [](QPointF p) { return QPointF(std::round(p.x()), std::round(p.y())); });
    const auto near = [](double a, double b) { return std::abs(a - b) < 1e-6; };
    const auto along = [](QPointF p) { return std::abs(p.x()) + std::abs(p.y()); }; // la longueur d'un bord droit
    const bool flat = near(q[0].y(), q[1].y()) && near(q[2].y(), q[3].y()) && near(q[0].x(), q[3].x()) && near(q[1].x(), q[2].x());
    const bool turned = near(q[0].x(), q[1].x()) && near(q[2].x(), q[3].x()) && near(q[0].y(), q[3].y()) && near(q[1].y(), q[2].y());
    const double w = along(r[1] - r[0]), h = along(r[3] - r[0]);
    if ((!flat && !turned) || w < 1 || h < 1 || t.box.isEmpty()) return;
    if (t.quad) {
        t.quad = r;
        return;
    }
    t.scaleX = std::copysign(w / t.box.width(), t.scaleX);
    t.scaleY = std::copysign(h / t.box.height(), t.scaleY);
    const QPointF by = r[0] - t.map(corners[0]);
    t.x += by.x();
    t.y += by.y();
}

bool CanvasWidget::transformOnPixels() const
{
    const TransformState& t = tools_->transform;
    if (!extras_.prefs.vectorsOnPixels || t.warp || t.contentAware || t.puppet || t.perspective || frameTransform_ || session_->transformingSelection() ||
        session_->transformingOutline() || session_->transformingSymmetry() || session_->maskTransformTarget() || session_->alphaTarget() >= 0 || session_->inQuickMask())
        return false;
    if (session_->transformingPath()) return true;
    const std::vector<int> moved = session_->doc().selectedLayers();
    return !moved.empty() && std::ranges::all_of(moved, [&](int i) { return session_->doc().layer(i).shape; });
}

void CanvasWidget::setDraggedTransform(TransformState t)
{
    if (transformOnPixels()) onPixelGrid(t);
    tools_->transform = std::move(t);
    update();
    emit transformChanged();
}

// Barre d'espace pendant le tracé d'un cadre : il suit le pointeur en entier, et ce sont ses bords et son centre qui
// s'aimantent, pas le coin tenu (PhotoCraft #5748)
bool CanvasWidget::moveDrawn(QPointF to, QPointF& start, QPointF& end, const std::function<QRectF()>& box)
{
    if (!spaceDown_) {
        spaceMove_.reset();
        return false;
    }
    if (!spaceMove_) spaceMove_ = SpaceMove{end, start, end, box()};
    const QPointF by = snapBox(spaceMove_->box, to - spaceMove_->pointer, drawnSnapKinds());
    start = spaceMove_->start + by;
    end = spaceMove_->end + by;
    return true;
}

QPointF CanvasWidget::snapMove(QPointF delta) const
{
    if (drag_ == Drag::MoveLayer && moveType_ && !moveBounds_.empty()) return snapMovedType(delta);
    // Déplacement d'un calque : ses bords et son centre s'aimantent ; le plus petit écart l'emporte sur chaque axe
    if (!extras_.snap || moveBounds_.empty()) return delta;
    if (drag_ == Drag::MoveLayer && tools_->tool == Tool::Move && (mods_ & Qt::ControlModifier)) return delta;
    std::vector<QRectF> neighbours;
    if (useEqualGaps()) appendLayerTargets(neighbours, true);
    const std::vector<QPointF> points = boardPoints();
    // Un cadre vide s'aligne par ses bords seulement (PhotoCraft #15155)
    const size_t marks = drag_ == Drag::FrameEdit ? 2 : 3;
    double corrected = 0; // l'écart en largeur déjà trouvé, pour les intervalles égaux de la hauteur
    const auto pull = [&](bool vertical, std::optional<double> other) {
        const double base = vertical ? moveBounds_.x + delta.x() : moveBounds_.y + delta.y();
        const double len = vertical ? moveBounds_.w : moveBounds_.h;
        const double lo = vertical ? moveBounds_.y + delta.y() : moveBounds_.x + delta.x(), hi = lo + (vertical ? moveBounds_.h : moveBounds_.w);
        std::vector<Reach> reaches{{lo, hi}};
        if (other) reaches.push_back({lo + *other, hi + *other});
        const std::array at{base, base + len, base + len / 2};
        const std::span edges(at.data(), marks);
        std::optional<double> best;
        for (const double edge : edges) // à distance égale, un bord l'emporte sur le centre
            if (const auto t = snapValue(edge, vertical, SnapAll, reaches))
                if (!best || std::abs(*t - edge) < std::abs(*best)) best = *t - edge;
        for (const double edge : edges)
            for (const QPointF p : points)
                if (const double by = (vertical ? p.x() : p.y()) - edge; std::abs(by) <= kSnapPx / zoom_ && (!best || std::abs(by) < std::abs(*best))) best = by;
        // Un groupe est attiré par les places d'où partent ses calques (PhotoCraft #28346)
        if (drag_ == Drag::MoveLayer && startPulls_ && extras_.snapLayers && actualSize())
            for (const double edge : edges)
                for (const QRectF& r : startFrames_)
                    for (const double place : vertical ? std::array{r.left(), r.right(), r.center().x()} : std::array{r.top(), r.bottom(), r.center().y()})
                        if (const double by = place - edge; std::abs(by) <= kSnapPx / zoom_ && (!best || std::abs(by) < std::abs(*best))) best = by;
        if (neighbours.size() >= 2) {
            const QRectF m(moveBounds_.x + delta.x() + (vertical ? 0 : corrected), moveBounds_.y + delta.y(), moveBounds_.w, moveBounds_.h);
            const auto gaps = equalGaps(m, neighbours, vertical, kGapPx / zoom_);
            if (gaps && (!best || std::abs(gaps->shift) < std::abs(*best))) best = gaps->shift;
        }
        if (vertical) corrected = best.value_or(0);
        return best;
    };
    const auto [x, y] = settledPulls(pull, [](const std::optional<double>& v) { return v.value_or(0); });
    return delta + QPointF(x.value_or(0), y.value_or(0));
}

void CanvasWidget::updateSmartGuides(QPointF delta)
{
    const QRectF moved(moveBounds_.x + std::round(delta.x()), moveBounds_.y + std::round(delta.y()), moveBounds_.w, moveBounds_.h);
    if (drag_ == Drag::MoveLayer && moveType_) {
        update();
        smartGuides_ = extras_.smartGuides ? typeLines_ : std::vector<QLineF>{};
        appendStartGuides(delta, smartGuides_.size());
        smartGaps_.clear();
        std::vector<QRectF> neighbours;
        if (showEqualGaps()) appendLayerTargets(neighbours, true);
        const QRectF glyphs = moveType_->glyphs.translated(std::round(delta.x()), std::round(delta.y()));
        for (const bool horizontal : {true, false})
            if (const auto gaps = neighbours.size() >= 2 ? equalGaps(glyphs, neighbours, horizontal, 0) : std::nullopt)
                smartGaps_.insert(smartGaps_.end(), gaps->marks.begin(), gaps->marks.end());
        return;
    }
    showAlignmentGuides(moved, drag_ != Drag::MoveOutline);
    if (const size_t before = smartGuides_.size(); extras_.smartGuides) {
        // Un bord de la zone de travail ne cache pas le trait du départ (#28348) : ses traits passent après ceux des calques
        appendStartGuides(delta, before - std::min(before, boundsGuides_));
        appendBoardGuides(moved);
        if (smartGuides_.size() != before) update();
    }
    alignBoards(delta);
}

// Un plan de travail déplacé à la hauteur d'un autre, par un bord ou par le centre : les deux sont entourés (PhotoCraft #25459)
void CanvasWidget::alignBoards(QPointF delta)
{
    alignedBoards_.clear();
    if (!extras_.snap || !extras_.smartGuides || (drag_ != Drag::MoveLayer && drag_ != Drag::BoardMove) || (mods_ & Qt::ControlModifier)) return;
    const img::Document& doc = session_->doc();
    const std::vector<int> moved = movedLayers();
    std::vector<QRectF> dragged, still;
    if (drag_ == Drag::MoveLayer)
        for (const QRectF& r : movedBoards_) dragged.push_back(r.translated(std::round(delta.x()), std::round(delta.y())));
    for (int i = 0; i < doc.layerCount(); ++i) {
        const img::Layer& l = doc.layer(i);
        if (!l.artboard) continue;
        const QRectF r(l.artboard->rect.x, l.artboard->rect.y, l.artboard->rect.w, l.artboard->rect.h);
        if (!std::ranges::count(moved, i)) {
            if (l.visible) still.push_back(r);
        } else if (drag_ == Drag::BoardMove) dragged.push_back(r); // il a déjà suivi le pointeur
    }
    const auto stops = [](const QRectF& r, bool vertical) {
        return vertical ? std::array{r.left(), r.center().x(), r.right()} : std::array{r.top(), r.center().y(), r.bottom()};
    };
    const auto lined = [&](const QRectF& a, const QRectF& b) {
        for (const bool vertical : {true, false})
            for (const double p : stops(a, vertical))
                for (const double q : stops(b, vertical))
                    if (std::abs(p - q) < 0.5) return true;
        return false;
    };
    for (const QRectF& a : dragged)
        for (const QRectF& b : still)
            if (lined(a, b))
                for (const QRectF& r : {a, b})
                    if (!std::ranges::count(alignedBoards_, r)) alignedBoards_.push_back(r);
    if (!alignedBoards_.empty()) update();
}

void CanvasWidget::pathAlignmentGuides(const img::Path& path, bool editing)
{
    // Les composants entiers suivent les limites des courbes. Avec la flèche blanche,
    // les points sélectionnés se déplacent indépendamment de leurs tangentes.
    std::optional<QRectF> bounds;
    const auto include = [&](QRectF r) {
        if (!bounds) bounds = r;
        else bounds = QRectF(QPointF(std::min(bounds->left(), r.left()), std::min(bounds->top(), r.top())),
                             QPointF(std::max(bounds->right(), r.right()), std::max(bounds->bottom(), r.bottom())));
    };
    std::vector<QRectF> targets;
    for (int i = 0; i < int(path.subpaths.size()); ++i) {
        const auto& sub = path.subpaths[size_t(i)];
        if (sub.knots.empty()) continue;
        const auto [x0, y0, x1, y1] = img::subpathBounds(sub);
        const QRectF box(x0, y0, x1 - x0, y1 - y0);
        const auto selected = pathSel_.lower_bound({i, 0});
        if (editing && (selected == pathSel_.end() || selected->first != i)) targets.push_back(box);
        else if (editing && tools_->tool == Tool::DirectSelection) {
            for (auto it = selected; it != pathSel_.end() && it->first == i; ++it) {
                if (size_t(it->second) >= sub.knots.size()) continue;
                const auto& point = sub.knots[size_t(it->second)].anchor;
                include({point.x, point.y, 0, 0});
            }
        } else include(box);
    }
    if (bounds) showAlignmentGuides(*bounds, editing && session_->editedPath() == Session::kLayerPath, std::move(targets));
    else smartGuides_.clear();
}

// Déplacée, la boîte montre toutes les lignes où elle se pose ; étirée, celles de la poignée tenue (craft-libs, TransformBox)
void CanvasWidget::transformAlignmentGuides(Qt::KeyboardModifiers mods, QPointF grabbed)
{
    const bool layers = !session_->transformingPath() && !session_->transformingOutline();
    const TransformState& t = tools_->transform;
    const bool moved = transformPart_ == TransformMove, distort = transformMode_ == TransformMode::Distort;
    if (!transformSnaps(mods) || transformPart_ == TransformRotate || distort || t.warp) {
        if (!smartGuides_.empty()) update();
        smartGuides_.clear();
        return;
    }
    if (moved) {
        QPolygonF quad;
        for (const QPointF c : {t.box.topLeft(), t.box.topRight(), t.box.bottomRight(), t.box.bottomLeft()}) quad << t.map(c);
        return showAlignmentGuides(quad.boundingRect(), layers, {});
    }
    showAlignmentGuides(QRectF(grabbed, QSizeF()), layers, {}, true);
}

void CanvasWidget::appendLayerTargets(std::vector<QRectF>& targets, bool movingLayer) const
{
    const auto& doc = session_->doc();
    const int first = doc.active() >= 0 ? doc.subtreeStart(doc.active()) : 0; // contenu d'un groupe déplacé
    for (int i = 0; i < doc.layerCount(); ++i) {
        const img::Layer& l = doc.layer(i);
        if ((l.group && !l.artboard) || !doc.shown(i) || (extras_.snap && l.background)) continue;
        if (movingLayer && ((i >= first && i <= doc.active()) || doc.isSelected(i) || snapSkips(i))) continue;
        if (const auto r = snapObject(l)) targets.push_back(*r);
    }
}

void CanvasWidget::showAlignmentGuides(QRectF m, bool movingLayer, std::vector<QRectF> targets, bool point)
{
    // Repeindre aussi l’ancien trait hors de la zone de pixels modifiée.
    if (!smartGuides_.empty() || !smartGaps_.empty() || moveDuplicated_) update();
    smartGuides_.clear();
    smartGaps_.clear();
    boundsGuides_ = 0;
    if (!extras_.smartGuides || (m.isNull() && !point && drag_ != Drag::PathEdit)) return;
    const img::Document& doc = session_->doc();
    appendLayerTargets(targets, movingLayer);
    if (showEqualGaps()) {
        for (const bool horizontal : {true, false})
            if (const auto gaps = equalGaps(m, targets, horizontal, 0)) smartGaps_.insert(smartGaps_.end(), gaps->marks.begin(), gaps->marks.end());
    }
    const size_t layersEnd = targets.size();
    if (const auto r = selectionTarget()) targets.push_back(*r);
    std::vector<QLineF> bounds;
    const size_t boundsAt = targets.size();
    if (!extras_.snap || extras_.snapBounds) targets.emplace_back(0, 0, doc.width(), doc.height());
    for (size_t n = 0; n < targets.size(); ++n) {
        const QRectF& t = targets[n];
        const bool whole = extras_.snap && n < layersEnd && t == QRectF(session_->docRect()); // ses bords ne sont pas des cibles
        for (const bool vertical : {true, false}) {
            const double ms[3] = {vertical ? m.left() : m.top(), vertical ? m.center().x() : m.center().y(), vertical ? m.right() : m.bottom()};
            const double ts[3] = {vertical ? t.left() : t.top(), vertical ? t.center().x() : t.center().y(), vertical ? t.right() : t.bottom()};
            for (int i = 0; i < (ms[0] == ms[2] ? 1 : 3); ++i)
                for (int j = 0; j < (ts[0] == ts[2] ? 1 : 3); ++j) {
                    const double a = ms[i], b = ts[j];
                    if (std::abs(a - b) > 0.25 || (whole && j != 1)) continue;
                    // Trait le long de l'autre axe, des deux objets réunis
                    const double lo = vertical ? std::min(m.top(), t.top()) : std::min(m.left(), t.left());
                    const double hi = vertical ? std::max(m.bottom(), t.bottom()) : std::max(m.right(), t.right());
                    // Le centre d'un calque, à l'écart le long du trait : d'un centre à l'autre seulement (PhotoCraft #16856)
                    if (i == 1 && j == 1 && n < layersEnd && ms[0] != ms[2] &&
                        (vertical ? m.bottom() <= t.top() || t.bottom() <= m.top() : m.right() <= t.left() || t.right() <= m.left())) {
                        smartGuides_.push_back(vertical ? QLineF(a, std::min(m.center().y(), t.center().y()), a, std::max(m.center().y(), t.center().y()))
                                                        : QLineF(std::min(m.center().x(), t.center().x()), a, std::max(m.center().x(), t.center().x()), a));
                        continue;
                    }
                    (n == boundsAt ? bounds : smartGuides_).push_back(vertical ? QLineF(a, lo, a, hi) : QLineF(lo, a, hi, a));
                }
        }
    }
    // Un texte de point : le début de sa ligne de base et le centre du calque, en plus du cadre de ses lettres
    const int first = doc.active() >= 0 ? doc.subtreeStart(doc.active()) : 0;
    for (int i = 0; i < doc.layerCount(); ++i) {
        const img::Layer& l = doc.layer(i);
        if (!doc.shown(i) || !typeGuidesOf(l) || (movingLayer && ((i >= first && i <= doc.active()) || doc.isSelected(i) || snapSkips(i)))) continue;
        for (const bool vertical : {true, false}) {
            const auto stops = snapStops(l, vertical);
            for (size_t k = 2; k < stops.size(); ++k)
                for (const double a : vertical ? std::array{m.left(), m.center().x(), m.right()} : std::array{m.top(), m.center().y(), m.bottom()}) {
                    if (std::abs(a - stops[k].at) > 0.25) continue;
                    const double lo = std::min(vertical ? m.top() : m.left(), stops[k].lo), hi = std::max(vertical ? m.bottom() : m.right(), stops[k].hi);
                    smartGuides_.push_back(vertical ? QLineF(stops[k].at, lo, stops[k].at, hi) : QLineF(lo, stops[k].at, hi, stops[k].at));
                }
        }
    }
    boundsGuides_ = bounds.size();
    smartGuides_.insert(smartGuides_.end(), bounds.begin(), bounds.end());
    if (!smartGuides_.empty() || !smartGaps_.empty()) update();
}

// Les distances du cadre a au cadre b, dans le document (craft-libs, box_distances) : sur chaque axe l'écart entre bords qui
// se font face, sinon ceux des bords de même côté. Un trait qui finit à côté de b prolonge son bord en pointillé (dots).
static void boxDistances(QRectF ra, QRectF rb, std::vector<QLineF>& lines, std::vector<QLineF>& dots)
{
    const double a[4] = {ra.left(), ra.top(), ra.right(), ra.bottom()}, b[4] = {rb.left(), rb.top(), rb.right(), rb.bottom()};
    const auto overlap = [&](int k) { return std::max(a[k], b[k]) < std::min(a[k + 2], b[k + 2]); };
    const auto apart = [&](int k) { return a[k + 2] < b[k] || b[k + 2] < a[k]; };
    const auto within = [&](int k) { return a[k] <= b[k] && b[k + 2] <= a[k + 2]; };
    // b au-dessus de a, qui n'en partage qu'une partie de la largeur ou n'est pas centré sur lui : l'écart seul. Des
    // pointillés partent du seul coin bas de b du côté du centre de a (PhotoCraft #28969)
    if (b[3] < a[1] && overlap(0) && std::abs(a[0] + a[2] - b[0] - b[2]) >= 1e-9) {
        const int side = a[0] + a[2] > b[0] + b[2] ? 2 : 0;
        const double across = (std::max(a[0], b[0]) + std::min(a[2], b[2])) / 2, x = b[side];
        lines.emplace_back(across, b[3], across, a[1]);
        dots.emplace_back(x, b[3], x, a[3]);
        if (side ? a[2] > x : a[0] < x) dots.emplace_back(x, b[3], a[side], b[3]);
        return;
    }
    const bool overlaps = overlap(0) && overlap(1) && !(within(0) && within(1));
    // b à côté de a sur un seul axe, sans le dépasser sur l'autre : l'écart seul
    const bool oneAxis = (apart(1) && !apart(0) && within(0)) || (apart(0) && !apart(1) && within(1));
    const bool centred = oneAxis && b[3] < a[1] && a[0] < b[0] && b[2] < a[2] && std::abs(a[0] + a[2] - b[0] - b[2]) < 1e-9;
    for (const int k : {0, 1}) {
        const int o = 1 - k;
        const double lo = std::max(a[o], b[o]), hi = std::min(a[o + 2], b[o + 2]);
        const double at = !overlaps && (lo < hi || (oneAxis && lo == hi)) ? (lo + hi) / 2 : (a[o] + a[o + 2]) / 2;
        struct Pair { double from, to, edge; };
        std::vector<Pair> pairs;
        if (a[k + 2] <= b[k]) pairs = {{a[k + 2], b[k], b[k]}};
        else if (b[k + 2] <= a[k]) pairs = {{b[k + 2], a[k], b[k + 2]}};
        else pairs = {{std::min(a[k], b[k]), std::max(a[k], b[k]), b[k]}, {std::min(a[k + 2], b[k + 2]), std::max(a[k + 2], b[k + 2]), b[k + 2]}};
        const auto point = [k](double s, double across) { return k == 0 ? QPointF(s, across) : QPointF(across, s); };
        const double near = at < b[o] ? b[o] : b[o + 2], far = at < b[o] ? a[o] : a[o + 2];
        if (oneAxis && !apart(k)) {
            if (centred || b[k] == b[k + 2]) dots.emplace_back(point(b[k], near), point(b[k], far));
            else
                for (const Pair& p : pairs)
                    if (p.to > p.from) dots.emplace_back(point(p.edge, near), point(p.edge, far));
            continue;
        }
        for (const Pair& p : pairs) {
            if (p.to <= p.from) continue;
            lines.emplace_back(point(p.from, at), point(p.to, at));
            if (!overlaps && (at < b[o] || at > b[o + 2])) dots.emplace_back(point(p.edge, near), point(p.edge, far));
            if (centred && a[o] < b[o]) dots.emplace_back(point(p.edge, b[o]), point(p.edge, a[o]));
        }
    }
}

// Ctrl avec Déplacement au repos : les calques choisis et ce qui est sous le pointeur. Un glisser avec Alt : l'original
// et sa copie, là où elle est.
CanvasWidget::SmartMeasure CanvasWidget::smartMeasure() const
{
    SmartMeasure m;
    if (!extras_.smartGuides || tools_->tool != Tool::Move || isTransforming() || spaceDown_) return m;
    const QRectF canvas(session_->docRect());
    if (drag_ == Drag::MoveLayer && moveDuplicated_ && !moveShown_.empty()) {
        const QRectF from(moveShown_.x, moveShown_.y, moveShown_.w, moveShown_.h);
        const QRectF copy = from.translated(moved_);
        boxDistances(from, copy, m.lines, m.dots);
        m.outlines = {from, copy};
        return m;
    }
    if (!hover_ || !(mods_ & Qt::ControlModifier) || (mods_ & Qt::AltModifier) || drag_ != Drag::None) return m;
    const auto& doc = session_->doc();
    // Tous les calques choisis, en entier : une sélection de pixels ne limite pas la mesure (PhotoCraft #28920)
    QRect chosen;
    for (const int i : doc.selectedLayers()) chosen = chosen.united(session_->wholeBounds(i));
    const QRectF a(chosen);
    if (a.isEmpty()) return m;
    // Leur cadre commun, même sur l'un d'eux (PhotoCraft #28932) ; mesuré à 100 % dans une vue droite seulement
    if (actualSize() && !viewTransformed()) m.selected = a;
    const auto d = toDoc(lastPos_);
    const QPoint at(int(std::floor(d.x())), int(std::floor(d.y())));
    const int hit = session_->layerAt(at, tools_->move.autoGroup, Session::LayerPick::Movable);
    for (int i = hit; i >= 0; i = doc.parentOf(i)) // la sélection elle-même, ou un calque d'un groupe choisi
        if (i == doc.activeOrNone() || doc.isSelected(i)) return m;
    const QRectF b = session_->wholeBounds(hit);
    m.toCanvas = b.isEmpty();
    m.outlines = {m.toCanvas ? canvas : b};
    boxDistances(a, m.outlines.front(), m.lines, m.dots);
    return m;
}

// Un repère commenté : avec la carte graphique, le trait est centré sur le bord, à demi sur les pixels de chaque côté
// (PhotoCraft #25436) ; l'affichage logiciel garde un trait plein sur le pixel du bord
void CanvasWidget::drawSmartGuide(QPainter& p, QPointF a, QPointF b, QColor color, bool centred)
{
    a = QPointF(std::round(a.x()), std::round(a.y()));
    b = QPointF(std::round(b.x()), std::round(b.y()));
    if (centred) color.setAlphaF(color.alphaF() / 2);
    p.setPen(QPen(color, 1));
    p.drawLine(a + QPointF(0.5, 0.5), b + QPointF(0.5, 0.5));
    if (centred) p.drawLine(a + (a.x() == b.x() ? QPointF(-0.5, 0.5) : QPointF(0.5, -0.5)), b + (a.x() == b.x() ? QPointF(-0.5, 0.5) : QPointF(0.5, -0.5)));
}

void CanvasWidget::paintSmartGuides(QPainter& p)
{
    // Préférences › Interface : le cadre du calque glissé et une flèche depuis sa place, au lieu de ses pixels (PhotoCraft #484)
    if (drag_ == Drag::MoveLayer && tools_->outlineLayerDrags && lockedDrag_ == LockedDrag::None && !moved_.isNull() && !moveShown_.empty()) {
        const QRectF from(moveShown_.x, moveShown_.y, moveShown_.w, moveShown_.h), to = from.translated(moved_);
        const QPointF a = fromDoc(from.center()), b = fromDoc(to.center());
        QLineF head(b, a);
        head.setLength(9);
        const double angle = head.angle();
        p.save();
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(Qt::NoBrush);
        for (const auto& pen : {QPen(Qt::black, 3), QPen(Qt::white, 1)}) {
            p.setPen(pen);
            p.drawPolygon(QPolygonF{fromDoc(to.topLeft()), fromDoc(to.topRight()), fromDoc(to.bottomRight()), fromDoc(to.bottomLeft())});
            p.drawLine(a, b);
            for (const double side : {-25., 25.}) {
                head.setAngle(angle + side);
                p.drawLine(head);
            }
        }
        p.restore();
    }
    const SmartMeasure measured = smartMeasure();
    std::vector<QLineF> measures = smartGaps_;
    measures.insert(measures.end(), measured.lines.begin(), measured.lines.end());
    if (smartGuides_.empty() && measures.empty() && measured.selected.isEmpty() && alignedBoards_.empty()) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(QPen(extras_.prefs.smartGuideColor, 2));
    p.setBrush(Qt::NoBrush);
    for (const QRectF& r : alignedBoards_) p.drawRect(QRectF(fromDoc(r.topLeft()), fromDoc(r.bottomRight())));
    for (const QLineF& l : smartGuides_) drawSmartGuide(p, fromDoc(l.p1()), fromDoc(l.p2()), extras_.prefs.smartGuideColor, usesGpu());
    p.setPen(QPen(extras_.prefs.smartGuideColor, 1));
    if (!measured.dots.empty()) {
        QPen dotted(extras_.prefs.smartGuideColor, 1);
        dotted.setCapStyle(Qt::FlatCap);
        dotted.setDashPattern({1, 1});
        p.setPen(dotted);
        for (const QLineF& l : measured.dots) {
            const QPointF a = fromDoc(l.p1()), b = fromDoc(l.p2());
            p.drawLine(QPointF(std::floor(a.x()) + 0.5, std::floor(a.y()) + 0.5), QPointF(std::floor(b.x()) + 0.5, std::floor(b.y()) + 0.5));
        }
        p.setPen(QPen(extras_.prefs.smartGuideColor, 1));
    }
    // Les contours de ce qui est mesuré : un trait sur les pixels où tombent les bords, donc au-delà à droite et en bas ;
    // celui des calques choisis est sur les pixels juste au-dehors (PhotoCraft #16860)
    p.setBrush(Qt::NoBrush);
    for (const QRectF& r : measured.outlines) {
        const QPointF a = fromDoc(r.topLeft()), b = fromDoc(r.bottomRight());
        p.drawRect(QRectF(QPointF(std::floor(a.x()) + 0.5, std::floor(a.y()) + 0.5), QPointF(std::floor(b.x()) + 0.5, std::floor(b.y()) + 0.5)));
    }
    if (!measured.selected.isEmpty()) {
        const QPointF a = fromDoc(measured.selected.topLeft()), b = fromDoc(measured.selected.bottomRight());
        p.drawRect(QRectF(QPointF(std::round(a.x()) - 0.5, std::round(a.y()) - 0.5), QPointF(std::round(b.x()) + 0.5, std::round(b.y()) + 0.5)));
    }
    if (!measures.empty()) {
        // Les libellés restent lisibles même avec une vue tournée ou des pixels étirés.
        const auto view = p.worldTransform();
        p.resetTransform();
        const QColor color = extras_.prefs.smartGuideColor;
        QFont font = p.font();
        font.setPixelSize(11);
        font.setBold(true);
        p.setFont(font);
        const QFontMetricsF metrics(font);
        for (size_t n = 0; n < measures.size(); ++n) {
            const QLineF& gap = measures[n];
            const bool equal = n < smartGaps_.size(); // un intervalle égal : une flèche ouverte aux deux bouts (PhotoCraft #19830)
            const QLineF line(view.map(fromDoc(gap.p1())), view.map(fromDoc(gap.p2())));
            if (line.length() < 1) continue;
            const auto normal = line.normalVector().unitVector();
            const QPointF tick = 4 * (normal.p2() - normal.p1());
            p.setPen(QPen(color, 1));
            p.drawLine(line);
            // Une distance au canevas finit sur son bord par une pointe ouverte (PhotoCraft #19848)
            const auto onEdge = [&](QPointF q) {
                const auto& doc = session_->doc();
                return measured.toCanvas && (gap.dy() == 0 ? q.x() == 0 || q.x() == doc.width() : q.y() == 0 || q.y() == doc.height());
            };
            const double reach = equal ? 4 : 6;
            const QPointF along = reach * (line.unitVector().p2() - line.p1()), across = reach / 4 * tick;
            for (const bool first : {true, false}) {
                const QPointF tip = first ? line.p1() : line.p2(), inward = first ? along : -along;
                if (equal || onEdge(first ? gap.p1() : gap.p2())) {
                    p.drawLine(tip, tip + inward + across);
                    p.drawLine(tip, tip + inward - across);
                } else p.drawLine(tip - tick, tip + tick);
            }
            const QString text = smartLabel(gap);
            QRectF label(0, 0, metrics.horizontalAdvance(text) + 10, metrics.height() + 4);
            // Au milieu d'une distance, à 9 pixels à droite de lui et centrée sur sa ligne ; sous un intervalle égal en largeur, à
            // gauche d'un intervalle en hauteur (PhotoCraft #16860)
            if (!equal) label.setRect(std::floor(line.center().x()) + 9, std::floor(line.center().y()) - 9, std::ceil(label.width()), 19);
            else if (std::abs(line.dx()) >= std::abs(line.dy())) label.moveCenter(line.center() + QPointF(0, 9 + label.height() / 2));
            else label.moveCenter(line.center() - QPointF(9 + label.width() / 2, 0));
            // Un carré sans ses quatre coins (#19847)
            p.setPen(Qt::NoPen);
            p.fillRect(label.adjusted(1, 0, -1, 0), color);
            p.fillRect(label.adjusted(0, 1, 0, -1), color);
            p.setPen(color.lightnessF() > .55 ? Qt::black : Qt::white);
            p.drawText(label, Qt::AlignCenter, text);
        }
    }
    p.restore();
}

// Le trait de la grille sur un pixel (RVBA prémultiplié, 0 à 1) : blanc sur un pixel sombre, noir sur un clair, en passant de l'un à
// l'autre entre deux clartés ; rien sur un pixel vide (PhotoCraft #1491, #2990)
static QRgb pixelGridInk(const uint8_t* px)
{
    if (!px[3]) return 0;
    const double a = px[3] / 255., shown = (0.299 * px[0] + 0.587 * px[1] + 0.114 * px[2]) / 255 + 0.9 * (1 - a);
    const double x = std::clamp((shown - 0.35) / 0.4, 0., 1.), light = std::round(x * x * (3 - 2 * x) * 8) / 8;
    const double white = 0.25 * a * (1 - light), black = 0.16 * a * light;
    const int w = static_cast<int>(std::lround(white * 255));
    return qRgba(w, w, w, static_cast<int>(std::lround((white + black) * 255)));
}

void CanvasWidget::paintPixelGrid(QPainter& p, const QRect& exposed)
{
    // Grille de pixels de Photoshop : au-delà de 500 %, un trait entre les pixels
    if (!extras_.pixelGrid || shownZoom() <= 5 * (1 + 1e-9) || !gridPicture_) return;
    const img::Document& doc = session_->doc();
    const QRectF area = QRectF(fromDoc(QPointF(0, 0)), fromDoc(QPointF(doc.width(), doc.height()))).intersected(QRectF(exposed));
    if (area.isEmpty()) return;
    const QPointF a = toDoc(area.topLeft()), b = toDoc(area.bottomRight());
    const QRect cells = QRect(QPoint(static_cast<int>(std::floor(a.x())), static_cast<int>(std::floor(a.y()))), QPoint(static_cast<int>(std::ceil(b.x())) - 1, static_cast<int>(std::ceil(b.y())) - 1)).intersected(QRect(0, 0, doc.width(), doc.height()));
    if (cells.isEmpty()) return;
    QImage ink(cells.size(), QImage::Format_ARGB32_Premultiplied); // un point par pixel du document
    ink.fill(Qt::transparent);
    for (const TileQuad& q : gridPicture_->tiles) {
        if (!q.tile || q.tile->px.empty()) continue;
        const QPointF at = toDoc(q.target.topLeft()); // une répétition du motif tombe hors du document
        const QRect part = QRect(QPoint(qRound(at.x()), qRound(at.y())), q.source.size().toSize()), seen = part.intersected(cells);
        for (int y = seen.top(); y <= seen.bottom(); ++y) {
            auto* row = reinterpret_cast<QRgb*>(ink.scanLine(y - cells.y()));
            const uint8_t* px = q.tile->px.data() + (static_cast<size_t>(y - part.y()) * img::kTile + static_cast<size_t>(seen.left() - part.x())) * 4;
            for (int x = seen.left(); x <= seen.right(); ++x, px += 4) row[x - cells.x()] = pixelGridInk(px);
        }
    }
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setRenderHint(QPainter::SmoothPixmapTransform, false);
    // Chaque pixel porte son bord gauche et son bord haut, d'un pixel de l'écran
    const double line = 1 / devicePixelRatioF();
    const QRectF whole(fromDoc(cells.topLeft()), fromDoc(QPointF(cells.right() + 1, cells.bottom() + 1)));
    for (int x = 0; x < cells.width(); ++x)
        p.drawImage(QRectF(onScreenPixel(fromDoc(QPointF(cells.x() + x, 0))).x(), whole.top(), line, whole.height()), ink, QRectF(x, 0, 1, cells.height()));
    for (int y = 0; y < cells.height(); ++y)
        p.drawImage(QRectF(whole.left(), onScreenPixel(fromDoc(QPointF(0, cells.y() + y))).y(), whole.width(), line), ink, QRectF(0, y, cells.width(), 1));
    p.restore();
}

// Le contenu d'un calque : la zone de travail d'un remplissage, le plan de travail, ou les calques visibles d'un groupe
static img::Rect edgesOf(const img::Document& doc, int i)
{
    const img::Layer& l = doc.layer(i);
    if (l.artboard) return l.artboard->rect;
    if (l.group) {
        img::Rect r;
        for (const int k : doc.childrenOf(i))
            if (doc.layer(k).visible) r = r.united(edgesOf(doc, k));
        return r;
    }
    if (l.hasPixels()) return img::contentBounds(l);
    if (l.shape) return img::layerFrame(l);
    return l.fill || l.filterLayer ? doc.bounds() : img::Rect{};
}

std::vector<img::Rect> CanvasWidget::layerEdges() const
{
    // Le cadre du contenu de chaque calque choisi, sauf l'arrière-plan. Un calque masqué n'a que celui de ses pixels
    // (PhotoCraft layer_edges, #2413)
    std::vector<img::Rect> out;
    if (!extras_.layerEdges || isTransforming()) return out; // la boîte de transformation montre le calque où il est
    const img::Document& doc = session_->doc();
    for (const int i : doc.selectedLayers()) {
        const img::Layer& l = doc.layer(i);
        if (l.background || (!l.visible && !l.hasPixels())) continue;
        if (const img::Rect r = edgesOf(doc, i); !r.empty()) out.push_back(r);
    }
    return out;
}

void CanvasWidget::paintLayerEdges(QPainter& p)
{
    // Contours du calque, en bleu comme dans Photoshop
    const std::vector<img::Rect> edges = layerEdges();
    if (edges.empty()) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(QPen(QColor(0, 120, 255), 1));
    p.setBrush(Qt::NoBrush);
    for (const img::Rect& r : edges) p.drawRect(QRectF(fromDoc(QPointF(r.x, r.y)), fromDoc(QPointF(r.x + r.w, r.y + r.h))).adjusted(0.5, 0.5, -0.5, -0.5));
    p.restore();
}

void CanvasWidget::paintTileBounds(QPainter& p)
{
    // Aperçu du motif : un cadre plein d'un pixel d'écran autour du document lui-même, pas de ses copies ; ses côtés
    // gauche et haut sur la première colonne et la première ligne, droit et bas sur le premier pixel au-delà (PhotoCraft)
    if (!patternPreview_ || !extras_.tileBounds) return;
    const img::Document& doc = session_->doc();
    const double px = 1 / devicePixelRatioF();
    QPointF a = fromDoc(QPointF(0, 0)), c = fromDoc(QPointF(doc.width(), doc.height()));
    if (!viewTransformed()) {
        const auto snap = [px](QPointF q) { return QPointF(std::round(q.x() / px) * px, std::round(q.y() / px) * px); };
        // Un document plus petit qu'un pixel d'écran garde ses propres bords
        if (const QPointF sa = snap(a), sc = snap(c); sa.x() != sc.x() && sa.y() != sc.y()) a = sa, c = sc;
    }
    if (c.x() <= a.x() || c.y() <= a.y()) return;
    QPainterPath ring;
    ring.setFillRule(Qt::OddEvenFill);
    ring.addRect(QRectF(a, c + QPointF(px, px)));
    ring.addRect(QRectF(a + QPointF(px, px), c));
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.fillPath(ring, QColor(85, 142, 240)); // bleu clair de Photoshop (PhotoCraft #18315)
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
    // Traits d'un pixel d'écran (PhotoCraft) : Lignes, les principales pleines et les subdivisions un pixel sur deux ;
    // Tirets, toutes un pixel sur deux ; Points, un pixel à chaque croisement d'une ligne principale. Avec le gris
    // d'origine, subdivisions plus claires et bords haut et gauche du document plus sombres.
    const int sub = std::max(1, extras_.prefs.subdivisions), style = extras_.prefs.gridStyle;
    const bool factory = extras_.prefs.gridColor == Preferences().gridColor;
    QColor minor = extras_.prefs.gridColor;
    if (factory && style != 2) minor = QColor(195, 195, 195);
    else minor.setAlpha(110);
    const QPointF zero = fromDoc(QPointF(0, 0));
    const auto cell = [](double origin, double at) { return static_cast<int>(std::lround(origin) + std::floor(at + 1e-6)); };
    const int left = static_cast<int>(std::floor(area.left())), right = static_cast<int>(std::ceil(area.right())),
              top = static_cast<int>(std::floor(area.top())), bottom = static_cast<int>(std::ceil(area.bottom()));
    std::vector<std::pair<int, bool>> at[2]; // verticales puis horizontales : pixel d'écran, ligne principale
    for (const int axis : {0, 1}) {
        const double len = axis == 0 ? doc.width() : doc.height();
        const double step = extras_.prefs.gridPixels(len, doc.resolution) / sub;
        if (step * sub * zoom_ < 6) continue; // trop serré pour être lisible
        const bool fine = step * zoom_ >= 6;
        const double from = doc.rulerZero[static_cast<size_t>(axis)]; // elle part du point zéro des règles
        for (int k = static_cast<int>(std::ceil(-from / step - 1e-9)); from + k * step < len; ++k)
            if (fine || k % sub == 0) at[axis].emplace_back(cell(axis == 0 ? zero.x() : zero.y(), (from + k * step) * zoom_), k % sub == 0);
    }
    if (style == 2) {
        for (const auto& [x, mx] : at[0])
            for (const auto& [y, my] : at[1])
                if ((mx || my) && x >= left && x < right && y >= top && y < bottom) p.fillRect(x, y, 1, 1, extras_.prefs.gridColor);
    } else {
        const auto line = [&](int axis, int pixel, const QColor& c, bool dashed) {
            if (axis == 0 ? pixel < left || pixel >= right : pixel < top || pixel >= bottom) return;
            const int from = axis == 0 ? top : left, to = axis == 0 ? bottom : right;
            if (!dashed) {
                p.fillRect(axis == 0 ? QRect(pixel, from, 1, to - from) : QRect(from, pixel, to - from, 1), c);
                return;
            }
            QPen pen(c, 1);
            pen.setDashPattern({1, 1});
            pen.setCapStyle(Qt::FlatCap);
            p.setPen(pen);
            const double start = from - (from & 1); // calé sur les pixels pairs : le défilement ne le décale pas
            if (axis == 0) p.drawLine(QPointF(pixel + 0.5, start), QPointF(pixel + 0.5, to));
            else p.drawLine(QPointF(start, pixel + 0.5), QPointF(to, pixel + 0.5));
        };
        for (const bool major : {false, true})
            for (const int axis : {0, 1})
                for (const auto& [pixel, isMajor] : at[axis])
                    if (isMajor == major) line(axis, pixel, major ? extras_.prefs.gridColor : minor, !major || style == 1);
        if (factory && style == 0)
            for (const int axis : {0, 1})
                if (!at[axis].empty() && at[axis].front().first == static_cast<int>(std::lround(axis == 0 ? zero.x() : zero.y()))) line(axis, at[axis].front().first, QColor(86, 86, 86), false);
    }
    p.restore();
}

void CanvasWidget::paintGuides(QPainter& p)
{
    const auto& guides = session_->doc().guides;
    const bool dragging = drag_ == Drag::Guide;
    if ((!extras_.guides || guides.empty()) && !dragging && drag_ != Drag::RulerZero) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    const auto line = [&](bool vertical, double position, QColor color, bool dashed, std::optional<Reach> span) {
        const QPointF s = fromDoc(QPointF(position, position));
        if (dashed && drag_ != Drag::RulerZero) {
            // Un pixel de l'écran sur deux ; les vides montrent l'image et sont noirs sur la table de montage (PhotoCraft #18989)
            const double step = 1 / devicePixelRatioF(), end = vertical ? height() : width();
            const auto along = [&](double v) { const QPointF q = fromDoc(QPointF(v, v)); return vertical ? q.y() : q.x(); };
            const double from = span ? std::max(0., along(span->lo)) : 0, to = span ? std::min(end, along(span->hi)) : end;
            const img::Document& doc = session_->doc();
            const bool crosses = position >= 0 && position <= (vertical ? doc.width() : doc.height());
            const auto [low, high] = std::minmax<double>({along(0), along(vertical ? doc.height() : doc.width())});
            const double across = std::round(vertical ? s.x() : s.y());
            const auto cell = [&](double at, double length) { return vertical ? QRectF(across, at, 1, length) : QRectF(at, across, length, 1); };
            const long first = std::lround(std::ceil(from / step)), last = std::lround(std::floor(to / step));
            QList<QRectF> ink, gaps;
            for (long k = first; k < last; ++k)
                if (k % 2 == 0) ink << cell(k * step, step);
                else if (const double mid = (k + 0.5) * step; !crosses || mid < low || mid > high) gaps << cell(k * step, step);
            p.setPen(Qt::NoPen);
            p.setBrush(Qt::black);
            p.drawRects(gaps);
            p.setBrush(color);
            p.drawRects(ink);
            return;
        }
        QPen pen(color, 1);
        if (dashed) pen.setStyle(Qt::DashLine);
        p.setPen(pen);
        const QPointF a = span ? fromDoc(QPointF(span->lo, span->lo)) : QPointF(0, 0), b = span ? fromDoc(QPointF(span->hi, span->hi)) : QPointF(width(), height());
        if (vertical) p.drawLine(QPointF(std::round(s.x()) + 0.5, std::max(0., a.y())), QPointF(std::round(s.x()) + 0.5, std::min<double>(height(), b.y())));
        else p.drawLine(QPointF(std::max(0., a.x()), std::round(s.y()) + 0.5), QPointF(std::min<double>(width(), b.x()), std::round(s.y()) + 0.5));
    };
    if (extras_.guides)
        for (size_t i = 0; i < guides.size(); ++i) {
            const img::Guide& g = guides[i];
            const auto place = guidePlace(g);
            if (!place) continue;
            QColor c = g.color ? QColor(g.color->r, g.color->g, g.color->b) : place->color;
            // Repère choisi : plus sombre, comme dans Photoshop
            if (std::find(selectedGuides_.begin(), selectedGuides_.end(), static_cast<int>(i)) != selectedGuides_.end()) c = c.darker(170);
            line(g.vertical, g.position, c, place->dashed, place->span);
        }
    if (drag_ == Drag::RulerZero) // les fils croisés du point zéro, lisibles sur tout fond
        for (const bool vertical : {true, false}) {
            line(vertical, vertical ? guideAt_.x() : guideAt_.y(), Qt::white, false, std::nullopt);
            line(vertical, vertical ? guideAt_.x() : guideAt_.y(), Qt::black, true, std::nullopt);
        }
    if (dragging && guideDrag_ < 0) line(guideVerticalNow(), guidePosition(guideAt_, mods_), extras_.prefs.guideColor, extras_.prefs.guideStyle == 1, std::nullopt);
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
    const int unit = extras_.prefs.rulerUnit;
    for (const bool top : {true, false}) {
        const double a = rulerDoc(kRuler, top), b = rulerDoc(top ? width() : height(), top), lo = std::min(a, b), hi = std::max(a, b);
        const double px = Preferences::unitPixels(unit, top ? session_->doc().width() : session_->doc().height(), session_->doc().resolution);
        const auto [step, parts] = shownTicks(top);
        const double minor = step / parts;
        const int decimals = rulerDecimals(step, unit == 0);
        const double zero = session_->doc().rulerZero[top ? 0 : 1];
        for (double k = std::floor((lo - zero) / px / minor); zero + k * minor * px <= hi; ++k) {
            const double v = zero + k * minor * px;
            const bool major = std::fmod(std::abs(k), parts) < 0.5, half = std::fmod(std::abs(k), parts / 2) < 0.5;
            const double s = rulerScreen(v, top);
            const int len = major ? kRuler : half ? 6 : 3;
            p.setPen(fg);
            if (top) p.drawLine(QPointF(std::round(s) + 0.5, kRuler - len), QPointF(std::round(s) + 0.5, kRuler));
            else p.drawLine(QPointF(kRuler - len, std::round(s) + 0.5), QPointF(kRuler, std::round(s) + 0.5));
            if (major) {
                const QString text = QString::number(std::abs(k * minor), 'f', decimals); // une distance à l'origine, sans signe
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
        const QPointF at = viewRotation().map(lastPos_);
        p.drawLine(QPointF(at.x(), 0), QPointF(at.x(), kRuler));
        p.drawLine(QPointF(0, at.y()), QPointF(kRuler, at.y()));
    }
    p.fillRect(QRect(0, 0, kRuler, kRuler), bg.darker(120));
    p.setPen(fg); // un « + » marque le point zéro que l'on tire de là
    p.drawLine(kRuler / 2 - 4, kRuler / 2 - 1, kRuler / 2 + 2, kRuler / 2 - 1);
    p.drawLine(kRuler / 2 - 1, kRuler / 2 - 4, kRuler / 2 - 1, kRuler / 2 + 2);
    p.setPen(QColor(30, 30, 30));
    p.drawLine(0, kRuler - 1, width(), kRuler - 1);
    p.drawLine(kRuler - 1, 0, kRuler - 1, height());
    p.restore();
}

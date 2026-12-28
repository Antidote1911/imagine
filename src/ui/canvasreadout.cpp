// Valeurs près du pointeur pendant un geste : le chemin parcouru, la taille ou l'angle (PhotoCraft, readout du craft-ui ;
// Préférences › Outils › « Afficher les valeurs de transformation », #18999).
#include "canvaswidget.h"

#include "preferences.h"

#include <QLocale>
#include <QPainter>
#include <QPointerEvent>

#include <cmath>

namespace {
constexpr int kGap = 16; // du pointeur au coin de la boîte le plus proche

QString number(double v, int decimals)
{
    const double scale = std::pow(10.0, decimals);
    v = std::round(v * scale) / scale + 0.0; // jamais -0
    QLocale l;
    l.setNumberOptions(QLocale::OmitGroupSeparator);
    QString s = l.toString(v, 'f', decimals);
    if (decimals > 0) {
        while (s.endsWith(l.zeroDigit())) s.chop(1);
        if (s.endsWith(l.decimalPoint())) s.chop(l.decimalPoint().size());
    }
    return s;
}

QString pixels(double v) { return number(v, 2) + QStringLiteral(" px"); }
} // namespace

// La boîte, au-dessus de la vue et des panneaux ; elle ne prend aucun clic
class DragReadout : public QWidget {
public:
    explicit DragReadout(QWidget* parent) : QWidget(parent)
    {
        setObjectName(QStringLiteral("dragReadout"));
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setFocusPolicy(Qt::NoFocus);
        hide();
    }
    // at : le pointeur dans le parent ; corner : 1 haut gauche, 2 haut droite, 3 bas gauche, 4 bas droite
    void showAt(QPoint at, const CanvasWidget::ReadoutRows& rows, int corner)
    {
        if (rows_ != rows) {
            rows_ = rows;
            update();
        }
        int label = 0, value = 0;
        for (const auto& [name, text] : rows) {
            label = std::max(label, fontMetrics().horizontalAdvance(name));
            value = std::max(value, fontMetrics().horizontalAdvance(text));
        }
        const QSize size(label + value + 8 + 12, static_cast<int>(rows.size()) * fontMetrics().height() + 8);
        const bool above = corner <= 2, right = corner % 2 == 0;
        const auto left = [&](bool toRight) { return toRight ? at.x() + kGap : at.x() - kGap - size.width(); };
        const auto fits = [&](bool toRight) { return left(toRight) >= 0 && left(toRight) + size.width() <= parentWidget()->width(); };
        QPoint to(left(fits(right) || !fits(!right) ? right : !right), above ? at.y() - kGap - size.height() : at.y() + kGap);
        to.setX(std::max(0, std::min(to.x(), parentWidget()->width() - size.width())));
        to.setY(std::max(0, std::min(to.y(), parentWidget()->height() - size.height())));
        setGeometry(QRect(to, size));
        if (!isVisible()) {
            raise();
            show();
        }
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(30, 30, 30, 230));
        p.drawRoundedRect(rect(), 4, 4);
        QRect line(6, 4, width() - 12, fontMetrics().height());
        for (const auto& [name, text] : rows_) {
            p.setPen(QColor(255, 255, 255, 160));
            p.drawText(line, Qt::AlignLeading | Qt::AlignVCenter, name);
            p.setPen(Qt::white);
            p.drawText(line, Qt::AlignTrailing | Qt::AlignVCenter, text);
            line.translate(0, line.height());
        }
    }

private:
    CanvasWidget::ReadoutRows rows_;
};

QString CanvasWidget::rulerLength(double px, bool vertical, int moreDecimals) const
{
    const int unit = extras_.prefs.rulerUnit;
    const img::Document& d = session_->doc();
    const double v = px / Preferences::unitPixels(unit, vertical ? d.height() : d.width(), d.resolution);
    return number(v, std::max(Preferences::unitDecimals(unit), moreDecimals)) + (unit == 6 ? QStringLiteral(" %") : CropSettings::unitSuffix(unit));
}

CanvasWidget::ReadoutRows CanvasWidget::readoutRows() const
{
    if (!session_ || !tools_) return {};
    const auto by = [](double dx, double dy) {
        return ReadoutRows{{dx < 0 ? QStringLiteral("←") : QStringLiteral("→"), pixels(std::abs(dx))},
                           {dy < 0 ? QStringLiteral("↑") : QStringLiteral("↓"), pixels(std::abs(dy))}};
    };
    // Déplacement : la distance dans l'unité des règles, le pourcentage de la zone de travail sur chaque axe (PhotoCraft #28921)
    const auto moved = [&](QPoint d) {
        ReadoutRows rows = by(d.x(), d.y());
        const int decimals = extras_.prefs.rulerUnit == 3 ? 2 : 0; // au centième de millimètre
        rows[0].second = rulerLength(std::abs(d.x()), false, decimals);
        rows[1].second = rulerLength(std::abs(d.y()), true, decimals);
        return rows;
    };
    const auto size = [](double w, double h) { return ReadoutRows{{tr("L :"), pixels(w)}, {tr("H :"), pixels(h)}}; };
    const auto lengths = [this](double w, double h) { return ReadoutRows{{tr("L :"), rulerLength(w, false, 2)}, {tr("H :"), rulerLength(h, true, 2)}}; };
    const auto turned = [](double degrees) {
        QLocale l;
        const double v = std::round(degrees * 10) / 10 + 0.0;
        return ReadoutRows{{tr("Angle :"), l.toString(v, 'f', 1) + QStringLiteral("°")}};
    };
    switch (drag_) {
    case Drag::MoveLayer:
    case Drag::MoveSelected:
        return readoutMoved_ ? moved(moved_) : ReadoutRows{};
    case Drag::BoardMove: return readoutMoved_ ? moved(boardMoved_) : ReadoutRows{}; // la distance aimantée (#25458)
    case Drag::Patch: return tools_->tool == Tool::ContentAwareMove && readoutMoved_ ? by(patchOffset_.x(), patchOffset_.y()) : ReadoutRows{};
    case Drag::PathEdit: {
        if (!selectingComponents() || pathGrab_.part != 3 || !pathMoved_) return {};
        ReadoutRows rows = by(pathShift_.x(), pathShift_.y());
        QLocale l;
        l.setNumberOptions(QLocale::OmitGroupSeparator);
        rows[0].second = l.toString(std::abs(pathShift_.x()), 'f', 1) + QStringLiteral(" px");
        rows[1].second = l.toString(std::abs(pathShift_.y()), 'f', 1) + QStringLiteral(" px");
        return rows;
    }
    case Drag::Marquee: {
        const QRect r = marqueeRect();
        return size(std::max(0, r.width()), std::max(0, r.height()));
    }
    case Drag::LayerMarquee: {
        const QSizeF box = layerMarqueeSize().value_or(QSizeF());
        return size(box.width(), box.height());
    }
    case Drag::AdjustObject: {
        const double w = std::abs(objEnd_.x() - objStart_.x()), h = std::abs(objEnd_.y() - objStart_.y());
        return w >= 2 && h >= 2 ? size(w, h) : ReadoutRows{};
    }
    case Drag::Zoom: {
        if (zoomGesture_ != ZoomGesture::Marquee || zoomOutGesture_) return {};
        // Les côtés tels que la vue les montre, même tournée
        const QRectF r = QRectF(fromDoc(zoomStartDoc_), fromDoc(zoomEndDoc_)).normalized();
        return size(std::round(QLineF(toDoc(r.topLeft()), toDoc(r.topRight())).length()), std::round(QLineF(toDoc(r.topLeft()), toDoc(r.bottomLeft())).length()));
    }
    case Drag::Shape: {
        if (!readoutMoved_) return {};
        const auto b = draggedShape().controlBounds();
        return b ? size((*b)[2] - (*b)[0], (*b)[3] - (*b)[1]) : ReadoutRows{};
    }
    case Drag::Rotate: return turned(viewAngle_);
    case Drag::Guide: {
        const bool vertical = guideVerticalNow();
        const auto& guides = session_->doc().guides;
        const double v = guideDrag_ >= 0 && guideDrag_ < static_cast<int>(guides.size()) ? guides[static_cast<size_t>(guideDrag_)].position : guidePosition(guideAt_, mods_);
        if (guideDrag_ >= 0 && !guideMoved_) return {};
        return {{vertical ? QStringLiteral("X :") : QStringLiteral("Y :"), rulerLength(v - session_->doc().rulerZero[vertical ? 0 : 1], !vertical, 1)}}; // depuis le point zéro des règles
    }
    case Drag::Crop: {
        if (cropPart_ == CropLine) {
            const QPointF a = fromDoc(cropPress_), b = fromDoc(cropTo_), d = viewRotation().map(b) - viewRotation().map(a);
            if (d.isNull()) return {};
            const double degrees = qRadiansToDegrees(std::atan2(-d.y(), d.x()));
            return turned(degrees <= -179.95 ? 180 : degrees);
        }
        if (cropPart_ == CropTurn) return turned(img::normalizedAngle(crop_.angle));
        return cropPart_ == CropMove || cropPart_ == CropNone || !readoutMoved_ ? ReadoutRows{} : lengths(crop_.width(), crop_.height());
    }
    case Drag::Transform:
    case Drag::ContentMoveBox: {
        if (drag_ == Drag::ContentMoveBox || !transformDragged_ || transformStart_.warp || transformPart_ == TransformPivot) return {};
        const TransformState& t = tools_->transform;
        const int boxDecimals = extras_.prefs.rulerUnit == 0 ? 0 : 2; // des pixels entiers, la boîte gardant ses fractions
        const auto corners = [](const TransformState& s) -> std::array<QPointF, 4> {
            if (s.quad) return *s.quad;
            return {s.map(s.box.topLeft()), s.map(s.box.topRight()), s.map(s.box.bottomRight()), s.map(s.box.bottomLeft())};
        };
        if (transformPart_ == TransformRotate || (transformMode_ == TransformMode::Rotate && transformPart_ < 8)) {
            const auto q = corners(t);
            ReadoutRows row = turned(t.quad ? qRadiansToDegrees(std::atan2(q[1].y() - q[0].y(), q[1].x() - q[0].x())) : t.angle);
            row[0].first.clear(); // l'angle seul (PhotoCraft #28336)
            return row;
        }
        if (transformPart_ == TransformMove) {
            const QPointF d = corners(t)[0] - corners(transformStart_)[0];
            ReadoutRows rows = by(d.x(), d.y());
            rows[0].second = rulerLength(std::abs(d.x()), false, boxDecimals);
            rows[1].second = rulerLength(std::abs(d.y()), true, boxDecimals);
            return rows;
        }
        // Une boîte en coins libres n'a plus de largeur ni de hauteur
        if (transformPart_ < 0 || transformPart_ >= 8 || t.quad) return {};
        // Règles en pourcentage : l'échelle de la boîte de départ, un pourcentage du document ne disant rien d'elle (PhotoCraft #9400)
        if (extras_.prefs.rulerUnit == 6)
            return {{tr("L :"), number(t.scaleX * 100, boxDecimals) + QStringLiteral(" %")}, {tr("H :"), number(t.scaleY * 100, boxDecimals) + QStringLiteral(" %")}};
        return {{tr("L :"), rulerLength(t.box.width() * t.scaleX, false, boxDecimals)}, {tr("H :"), rulerLength(t.box.height() * t.scaleY, true, boxDecimals)}};
    }
    default: return {};
    }
}

void CanvasWidget::followReadout(QEvent* e)
{
    switch (e->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::TabletPress:
        readoutPress_ = static_cast<QSinglePointEvent*>(e)->position();
        readoutPos_ = readoutPress_;
        readoutMoved_ = false;
        break;
    case QEvent::MouseMove:
    case QEvent::TabletMove:
        readoutPos_ = static_cast<QSinglePointEvent*>(e)->position();
        readoutMoved_ = readoutMoved_ || QLineF(readoutPress_, readoutPos_).length() >= 2;
        break;
    case QEvent::MouseButtonRelease:
    case QEvent::TabletRelease:
    case QEvent::KeyPress:
    case QEvent::KeyRelease:
    case QEvent::FocusOut:
    case QEvent::Hide: break;
    default: return;
    }
    const int corner = extras_.prefs.transformationValues;
    const ReadoutRows rows = drag_ == Drag::None || corner == 0 || !isVisible() || e->type() == QEvent::Hide ? ReadoutRows{} : readoutRows();
    if (rows.empty()) {
        if (readout_) readout_->hide();
        return;
    }
    if (!readout_ || readout_->parentWidget() != window()) { // le document a pu changer de fenêtre
        delete readout_;
        readout_ = new DragReadout(window());
    }
    static_cast<DragReadout*>(readout_.data())->showAt(mapTo(window(), readoutPos_.toPoint()), rows, corner);
}

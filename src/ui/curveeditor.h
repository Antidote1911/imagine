// Éditeur de courbe des Courbes (et de la courbe de Camera Raw), et l'histogramme dessiné sous lui
#pragma once

#include "core/adjust.h"

#include <QColor>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QWidget>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>

void paintHistogram(QPainter& p, const QRect& r, const std::array<int, 256>& hist, const QColor& color);

// Éditeur de Courbes : quadrillage 4 × 4, histogramme, diagonale, courbe ; un clic ajoute un point, on le
// glisse ; tiré hors du cadre ou Suppr, il disparaît (sauf les deux extrémités)
class CurveEditor : public QWidget {
public:
    explicit CurveEditor(std::function<void()> changed) : changed_(std::move(changed))
    {
        setFixedSize(258, 258);
        setFocusPolicy(Qt::ClickFocus);
    }
    // La courbe grandit avec sa boîte ou, byWidth, avec la largeur du panneau, toujours carrée (PhotoCraft #8984)
    void grow(bool byWidth)
    {
        setMinimumSize(258, 258);
        setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
        QSizePolicy policy(QSizePolicy::Expanding, byWidth ? QSizePolicy::Preferred : QSizePolicy::Expanding);
        policy.setHeightForWidth(byWidth);
        setSizePolicy(policy);
    }
    QSize sizeHint() const override { return {258, 258}; }
    int heightForWidth(int w) const override { return std::clamp(w, 258, 600); }
    void setPoints(const img::CurvePoints& pts)
    {
        corners_.clear();
        points_ = pts.empty() ? (pencil_ ? identityMap() : img::CurvePoints{{0, 0}, {1, 1}}) : pts;
        if (pencil_ && points_.size() != 256) points_ = img::curveToMap(points_.size() >= 2 ? img::mapToCurve(points_) : points_);
        if (points_.empty()) points_ = identityMap();
        selected_ = -1;
        lastDrawn_ = -1;
        update();
    }
    // Dessin au crayon : la courbe est une table de 256 niveaux, tracée à la souris
    void setPencil(bool on)
    {
        pencil_ = on;
        selected_ = -1;
        update();
    }
    bool pencil() const { return pencil_; }
    const img::CurvePoints& points() const { return points_; }
    // Virage HDR : une rupture de tangente par sommet. Les autres éditeurs
    // conservent une spline continue et ne stockent aucun indicateur.
    void setCorners(const std::vector<uint8_t>& values)
    {
        corners_ = values;
        corners_.resize(points_.size());
        update();
    }
    const std::vector<uint8_t>& corners() const { return corners_; }
    void setSelectedCorner(bool value)
    {
        if (selected_ < 1 || selected_ + 1 >= static_cast<int>(corners_.size())) return;
        corners_[selected_] = value;
        update();
        changed_();
    }
    const std::array<int, 256>& histogram() const { return hist_; }
    void setHistogram(const std::array<int, 256>& h, const QColor& c)
    {
        hist_ = h;
        color_ = c;
        update();
    }
    int selected() const { return selected_; }
    void select(int point)
    {
        selected_ = !pencil_ && point < static_cast<int>(points_.size()) ? point : -1;
        if (selectionChanged) selectionChanged();
        update();
    }
    // Un point sur la courbe à cette entrée (0 à 255), à sa sortie au niveau entier ; celui qui s'y trouve reste. Son rang
    static int addPoint(img::CurvePoints& points, int input)
    {
        if (points.empty()) points = {{0, 0}, {1, 1}};
        const auto at = [&] { return std::ranges::find_if(points, [&](const auto& p) { return std::lround(p.first * 255) == input; }); };
        if (at() == points.end()) {
            const float out = std::round(img::curveOutputs(points, false)[static_cast<size_t>(input)] * 255) / 255;
            points.push_back({static_cast<float>(input) / 255, out});
            std::ranges::sort(points);
        }
        return static_cast<int>(at() - points.begin());
    }
    void setSelectedValue(float in, float out)
    {
        if (selected_ < 0) return;
        points_[selected_] = {in, out};
        std::sort(points_.begin(), points_.end());
        update();
        changed_();
    }
    // Courbe de réponse du pinceau : tracée par response(points, entrée), points au pas de 1 % et count au plus ; la sortie
    // reste entre celles des voisins
    using Response = std::function<float(const img::CurvePoints&, float)>;
    void setResponse(Response response, size_t count)
    {
        response_ = std::move(response);
        maxPoints_ = count;
        levels_ = 100;
        update();
    }
    // Courbe de fusion (core/blendcurves.h) : lines, des lignes droites entre les points ; pas de diagonale, le neutre est en haut
    void setWeights(bool lines)
    {
        weights_ = true;
        lines_ = lines;
        maxPoints_ = 256;
        update();
    }
    void setMaxPoints(size_t count) { maxPoints_ = count; }
    std::function<void()> selectionChanged;

protected:
    QRectF box() const
    {
        const int side = std::min(width(), height());
        return QRectF((width() - side) / 2 + 1, (height() - side) / 2 + 1, side - 2, side - 2);
    }
    QPointF toWidget(float in, float out) const { return {box().left() + in * box().width(), box().bottom() - out * box().height()}; }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(box().adjusted(-1, -1, 1, 1), QColor(36, 36, 36));
        paintHistogram(p, box().toRect(), hist_, QColor(90, 90, 90));
        p.setPen(QColor(70, 70, 70));
        for (int i = 1; i < 4; ++i) {
            p.drawLine(QPointF(box().left() + box().width() * i / 4, box().top()), QPointF(box().left() + box().width() * i / 4, box().bottom()));
            p.drawLine(QPointF(box().left(), box().top() + box().height() * i / 4), QPointF(box().right(), box().top() + box().height() * i / 4));
        }
        p.drawRect(box());
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QColor(110, 110, 110));
        if (!weights_) p.drawLine(toWidget(0, 0), toWidget(1, 1));
        QPolygonF line;
        if (response_) {
            for (int i = 0; i < 256; ++i) line << toWidget(i / 255.0f, response_(points_, i / 255.0f));
        } else {
            const auto s = corners_.empty() ? img::curveOutputs(points_, pencil_ || lines_) : img::hdrCurveSamples(points_, corners_);
            for (int i = 0; i < 256; ++i) line << toWidget(i / 255.0f, s[i]);
        }
        p.setPen(QPen(color_, 1.5));
        p.drawPolyline(line);
        for (int i = 0; i < static_cast<int>(points_.size()) && !pencil_; ++i) {
            const QPointF c = toWidget(points_[i].first, points_[i].second);
            p.setPen(QColor(230, 230, 230));
            p.setBrush(i == selected_ ? QBrush(QColor(230, 230, 230)) : Qt::NoBrush);
            p.drawRect(QRectF(c.x() - 3.5, c.y() - 3.5, 7, 7));
        }
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        const QPointF pos = e->position();
        if (pencil_) {
            // Maj : un segment droit depuis le dernier niveau dessiné, comme Photoshop
            const auto [k, y] = levelAt(pos);
            if ((e->modifiers() & Qt::ShiftModifier) && lastDrawn_ >= 0)
                drawSegment(lastDrawn_, lastValue_, k, y);
            else
                drawSegment(k, y, k, y);
            return;
        }
        selected_ = -1;
        for (int i = 0; i < static_cast<int>(points_.size()); ++i)
            if (QLineF(pos, toWidget(points_[i].first, points_[i].second)).length() < 6) selected_ = i;
        if (selected_ < 0 && points_.size() < maxPoints_) {
            // Nouveau point sur la courbe, à l'abscisse du clic
            float in = std::clamp(static_cast<float>((pos.x() - box().left()) / box().width()), 0.0f, 1.0f);
            if (response_) {
                in = level(in);
                if (std::any_of(points_.begin(), points_.end(), [&](const auto& p) { return p.first == in; })) return;
                points_.push_back({in, level(response_(points_, in))});
            } else {
                const auto s = lines_ ? img::curveOutputs(points_, true) : img::hdrCurveSamples(points_, corners_);
                points_.push_back({in, s[std::clamp(static_cast<int>(std::lround(in * 255)), 0, 255)]});
            }
            std::sort(points_.begin(), points_.end());
            for (int i = 0; i < static_cast<int>(points_.size()); ++i)
                if (points_[i].first == in) selected_ = i;
            if (!corners_.empty()) corners_.insert(corners_.begin() + selected_, 0);
            changed_();
        }
        if (selectionChanged) selectionChanged();
        update();
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (pencil_) {
            if (!(e->buttons() & Qt::LeftButton) || lastDrawn_ < 0) return;
            const auto [k, y] = levelAt(e->position());
            drawSegment(lastDrawn_, lastValue_, k, y);
            return;
        }
        if (selected_ < 0 || !(e->buttons() & Qt::LeftButton)) return;
        const QPointF pos = e->position();
        const bool end = selected_ == 0 || selected_ == static_cast<int>(points_.size()) - 1;
        // Tiré loin du cadre, un point intérieur s'en va
        if (!end && !box().adjusted(-20, -20, 20, 20).contains(pos)) {
            points_.erase(points_.begin() + selected_);
            if (!corners_.empty()) corners_.erase(corners_.begin() + selected_);
            selected_ = -1;
            if (selectionChanged) selectionChanged();
            update();
            changed_();
            return;
        }
        // Entre ses voisins, au niveau entier
        const bool last = selected_ + 1 == static_cast<int>(points_.size());
        const float lo = selected_ > 0 ? points_[selected_ - 1].first + 1 / static_cast<float>(levels_) : 0.0f;
        const float hi = !last ? points_[selected_ + 1].first - 1 / static_cast<float>(levels_) : 1.0f;
        if (hi < lo) return;
        const float in = std::clamp(level((pos.x() - box().left()) / box().width()), lo, hi);
        float out = level((box().bottom() - pos.y()) / box().height());
        if (response_) out = std::clamp(out, selected_ > 0 ? points_[selected_ - 1].second : 0.0f, !last ? points_[selected_ + 1].second : 1.0f);
        points_[selected_] = {in, out};
        if (selectionChanged) selectionChanged();
        update();
        changed_();
    }
    // Ctrl + Tab et Ctrl + Maj + Tab passent d'un point au suivant, au lieu de changer de document (PhotoCraft #14438)
    static bool steps(const QKeyEvent& e)
    {
        return (e.modifiers() & Qt::ControlModifier) && !(e.modifiers() & (Qt::AltModifier | Qt::MetaModifier)) && (e.key() == Qt::Key_Tab || e.key() == Qt::Key_Backtab);
    }
    bool event(QEvent* e) override
    {
        if (e->type() == QEvent::ShortcutOverride && selected_ >= 0 && !pencil_ && steps(*static_cast<QKeyEvent*>(e))) {
            e->accept();
            return true;
        }
        return QWidget::event(e);
    }
    void keyPressEvent(QKeyEvent* e) override
    {
        if (selected_ >= 0 && !pencil_ && steps(*e)) {
            const int n = static_cast<int>(points_.size());
            const bool back = e->key() == Qt::Key_Backtab || (e->modifiers() & Qt::ShiftModifier);
            selected_ = (selected_ + (back ? n - 1 : 1)) % n;
            if (selectionChanged) selectionChanged();
            update();
            return;
        }
        const bool end = selected_ == 0 || selected_ == static_cast<int>(points_.size()) - 1;
        if ((e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) && selected_ >= 0 && end) {
            selected_ = -1; // un bout reste, sans être choisi (PhotoCraft #14438)
            if (selectionChanged) selectionChanged();
            update();
            return;
        }
        if ((e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) && selected_ >= 0) {
            points_.erase(points_.begin() + selected_);
            if (!corners_.empty()) corners_.erase(corners_.begin() + selected_);
            selected_ = -1;
            if (selectionChanged) selectionChanged();
            update();
            changed_();
            return;
        }
        QWidget::keyPressEvent(e);
    }

private:
    float level(double v) const { return static_cast<float>(std::round(std::clamp(v, 0.0, 1.0) * levels_) / levels_); }
    static img::CurvePoints identityMap()
    {
        img::CurvePoints m(256);
        for (int k = 0; k < 256; ++k) m[static_cast<size_t>(k)] = {k / 255.0f, k / 255.0f};
        return m;
    }
    std::pair<int, float> levelAt(QPointF pos) const
    {
        const int k = std::clamp(static_cast<int>(std::lround((pos.x() - box().left()) / box().width() * 255)), 0, 255);
        const float y = std::clamp(static_cast<float>((box().bottom() - pos.y()) / box().height()), 0.0f, 1.0f);
        return {k, y};
    }
    // Les niveaux de k0 à k1 sur le segment (k0, y0)–(k1, y1)
    void drawSegment(int k0, float y0, int k1, float y1)
    {
        if (points_.size() != 256) points_ = identityMap();
        const int lo = std::min(k0, k1), hi = std::max(k0, k1);
        for (int k = lo; k <= hi; ++k) {
            const float t = hi > lo ? static_cast<float>(k - k0) / static_cast<float>(k1 - k0) : 1.0f;
            points_[static_cast<size_t>(k)].second = std::round((y0 + (y1 - y0) * t) * 255) / 255;
        }
        lastDrawn_ = k1;
        lastValue_ = y1;
        update();
        changed_();
    }
    std::function<void()> changed_;
    img::CurvePoints points_{{0, 0}, {1, 1}};
    std::vector<uint8_t> corners_;
    Response response_;
    size_t maxPoints_ = SIZE_MAX;
    int levels_ = 255;
    std::array<int, 256> hist_{};
    QColor color_{220, 220, 220};
    int selected_ = -1;
    bool pencil_ = false, weights_ = false, lines_ = false;
    int lastDrawn_ = -1;
    float lastValue_ = 0;
};

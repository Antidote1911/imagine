// Aperçus synchronisés d’Exporter sous et d’Enregistrer pour le web.
#pragma once

#include "screenzoom.h"

#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

namespace exportui {

struct ViewState {
    bool fit = true;
    double zoom = 1, cx = 0, cy = 0; // zoom : celui qui est montré
};

inline constexpr double kZooms[] = {0.125, 0.25, 0.333, 0.5, 0.667, 1, 2, 3, 4, 8, 16};

// Un aperçu : l'image (réduite au besoin) à la taille du fichier, sous le zoom et le défilement communs, et deux lignes
// de légende
class Pane : public QWidget {
public:
    Pane(ViewState& state, std::function<void()> changed, std::function<void()> select = {})
        : state_(state), changed_(std::move(changed)), select_(std::move(select))
    {
        setMinimumSize(160, 120);
        setMouseTracking(false);
        setCursor(Qt::OpenHandCursor);
        setFocusPolicy(Qt::ClickFocus);
    }
    void setPicture(const QImage& picture, QSize output)
    {
        picture_ = picture;
        output_ = output;
        update();
    }
    void setCaption(const QString& first, const QString& second)
    {
        first_ = first, second_ = second;
        update();
    }
    void setSelected(bool on)
    {
        selected_ = on;
        update();
    }
    QString caption() const { return first_ + QLatin1Char('\n') + second_; }
    QSize output() const { return output_; }

    double scale() const // points de Qt par pixel de l'image
    {
        const ViewState& v = state_;
        if (!v.fit || output_.isEmpty()) return screenzoom::scale(v.zoom, *this);
        const QRect area = imageArea();
        return std::min({screenzoom::scale(1, *this), double(area.width()) / output_.width(), double(area.height()) / output_.height()});
    }

protected:
    QRect imageArea() const { return rect().adjusted(1, 1, -1, -captionHeight() - 1); }
    int captionHeight() const { return fontMetrics().height() * 2 + 8; }

    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), palette().color(QPalette::Mid));
        const QRect area = imageArea();
        p.save();
        p.setClipRect(area);
        if (!output_.isEmpty()) {
            const ViewState& v = state_;
            const double k = scale();
            const double cx = v.fit ? output_.width() / 2.0 : v.cx, cy = v.fit ? output_.height() / 2.0 : v.cy;
            const QRectF target(std::round(area.center().x() + 0.5 - cx * k), std::round(area.center().y() + 0.5 - cy * k),
                                output_.width() * k, output_.height() * k);
            // Damier sous la transparence
            const QRect board = target.toAlignedRect().intersected(area);
            for (int y = board.top() - board.top() % 8; y <= board.bottom(); y += 8)
                for (int x = board.left() - board.left() % 8; x <= board.right(); x += 8)
                    p.fillRect(QRect(x, y, 8, 8).intersected(board), ((x / 8 + y / 8) % 2) ? QColor(204, 204, 204) : QColor(255, 255, 255));
            if (!picture_.isNull()) {
                p.setRenderHint(QPainter::SmoothPixmapTransform, screenzoom::shown(k, *this) * output_.width() / std::max(1, picture_.width()) < 1 - 1e-8);
                p.drawImage(target, picture_);
            }
        }
        p.restore();
        // Légende
        const QRect cap = rect().adjusted(6, rect().height() - captionHeight(), -6, -2);
        p.setPen(palette().color(QPalette::WindowText));
        p.drawText(cap, Qt::AlignLeft | Qt::AlignTop, caption());
        if (selected_) {
            p.setPen(QPen(palette().color(QPalette::Highlight), 2));
            p.drawRect(rect().adjusted(1, 1, -1, -1));
        }
    }

    void mousePressEvent(QMouseEvent* e) override
    {
        if (select_) select_();
        last_ = e->position();
        dragging_ = e->button() == Qt::LeftButton;
        if (dragging_) setCursor(Qt::ClosedHandCursor);
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (!dragging_ || output_.isEmpty()) return;
        ViewState& v = state_;
        const double k = scale();
        if (v.fit) v = {false, screenzoom::shown(k, *this), output_.width() / 2.0, output_.height() / 2.0};
        const QPointF d = e->position() - last_;
        last_ = e->position();
        v.cx = std::clamp(v.cx - d.x() / k, 0., double(output_.width()));
        v.cy = std::clamp(v.cy - d.y() / k, 0., double(output_.height()));
        changed_();
    }
    void mouseReleaseEvent(QMouseEvent*) override
    {
        dragging_ = false;
        setCursor(Qt::OpenHandCursor);
    }
    void mouseDoubleClickEvent(QMouseEvent*) override
    {
        state_.fit = true;
        changed_();
    }
    void wheelEvent(QWheelEvent* e) override
    {
        if ((select_ && !(e->modifiers() & Qt::ControlModifier)) || output_.isEmpty() || !e->angleDelta().y()) return QWidget::wheelEvent(e);
        ViewState& v = state_;
        const double k = scale();
        if (v.fit) v = {false, screenzoom::shown(k, *this), output_.width() / 2.0, output_.height() / 2.0};
        // Zoom autour du pointeur
        const QRect area = imageArea();
        const QPointF at = e->position();
        const double ox = v.cx + (at.x() - area.center().x()) / k, oy = v.cy + (at.y() - area.center().y()) / k;
        v.zoom = std::clamp(screenzoom::shown(k, *this) * (e->angleDelta().y() > 0 ? 1.25 : 0.8), 0.01, 32.0);
        const double nk = scale();
        v.cx = std::clamp(ox - (at.x() - area.center().x()) / nk, 0., double(output_.width()));
        v.cy = std::clamp(oy - (at.y() - area.center().y()) / nk, 0., double(output_.height()));
        changed_();
    }

private:
    ViewState& state_;
    std::function<void()> changed_, select_;
    QImage picture_;
    QSize output_;
    QString first_, second_;
    bool selected_ = false, dragging_ = false;
    QPointF last_;
};

} // namespace exportui

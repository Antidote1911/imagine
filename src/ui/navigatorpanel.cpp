#include "navigatorpanel.h"

#include "canvaswidget.h"
#include "icons.h"
#include "session.h"

#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QSlider>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <cmath>

namespace {
constexpr double kMinZoom = 0.01, kMaxZoom = 64; // ceux de la vue
constexpr int kSliderMax = 1000;
constexpr int kThumbSide = 256;
} // namespace

int NavigatorPanel::sliderFromZoom(double zoom)
{
    const double t = std::log(std::clamp(zoom, kMinZoom, kMaxZoom) / kMinZoom) / std::log(kMaxZoom / kMinZoom);
    return static_cast<int>(std::lround(t * kSliderMax));
}

double NavigatorPanel::zoomFromSlider(int value)
{
    return kMinZoom * std::pow(kMaxZoom / kMinZoom, static_cast<double>(value) / kSliderMax);
}

NavigatorPanel::NavigatorPanel(QWidget* parent) : QWidget(parent)
{
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(6, 6, 6, 6);
    proxy_ = new QWidget;
    proxy_->setMinimumHeight(150);
    proxy_->installEventFilter(this);
    proxy_->setMouseTracking(false);
    v->addWidget(proxy_, 1);
    auto* row = new QHBoxLayout;
    field_ = new QDoubleSpinBox;
    field_->setRange(kMinZoom * 100, kMaxZoom * 100);
    field_->setDecimals(2);
    field_->setSuffix(QStringLiteral(" %"));
    field_->setKeyboardTracking(false);
    field_->setButtonSymbols(QAbstractSpinBox::NoButtons);
    field_->setFixedWidth(72);
    row->addWidget(field_);
    const auto button = [](const char* icon, const QString& tip, int size) {
        auto* b = new QToolButton;
        b->setIcon(icons::get(QLatin1String(icon)));
        b->setIconSize(QSize(size, size));
        b->setToolTip(tip);
        b->setAutoRaise(true);
        return b;
    };
    auto* out = button("mountain", tr("Zoom arrière"), 12);
    auto* in = button("mountain", tr("Zoom avant"), 18);
    slider_ = new QSlider(Qt::Horizontal);
    slider_->setRange(0, kSliderMax);
    row->addWidget(out);
    row->addWidget(slider_, 1);
    row->addWidget(in);
    v->addLayout(row);
    timer_ = new QTimer(this);
    timer_->setSingleShot(true);
    timer_->setInterval(150);
    // Panneau caché : la vignette attend qu'il se montre
    connect(timer_, &QTimer::timeout, this, [this] {
        if (canvas_ && !isVisible()) stale_ = true;
        else refreshThumbnail();
    });
    connect(slider_, &QSlider::valueChanged, this, [this](int value) {
        if (syncing_ || !canvas_) return;
        canvas_->zoomTo(zoomFromSlider(value), QRectF(canvas_->rect()).center());
    });
    connect(field_, &QDoubleSpinBox::valueChanged, this, [this](double percent) {
        if (syncing_ || !canvas_) return;
        canvas_->zoomTo(percent / 100.0, QRectF(canvas_->rect()).center());
    });
    // Comme les boutons de Photoshop : un cran de zoom
    connect(out, &QToolButton::clicked, this, [this] {
        if (canvas_) canvas_->zoomStep(false, QRectF(canvas_->rect()).center());
    });
    connect(in, &QToolButton::clicked, this, [this] {
        if (canvas_) canvas_->zoomStep(true, QRectF(canvas_->rect()).center());
    });
    setEnabled(false);
}

void NavigatorPanel::setCanvas(CanvasWidget* canvas)
{
    if (canvas_ == canvas) return;
    if (canvas_) {
        disconnect(canvas_, nullptr, this, nullptr);
        disconnect(canvas_->session(), nullptr, this, nullptr);
    }
    canvas_ = canvas;
    setEnabled(canvas != nullptr);
    thumb_ = {};
    if (canvas) {
        connect(canvas, &CanvasWidget::viewChanged, this, [this] {
            syncZoom();
            proxy_->update();
        });
        connect(canvas->session(), &Session::pixelsChanged, timer_, qOverload<>(&QTimer::start));
        connect(canvas->session(), &Session::sizeChanged, timer_, qOverload<>(&QTimer::start));
        refreshThumbnail();
    }
    syncZoom();
    proxy_->update();
}

void NavigatorPanel::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    if (stale_) refreshThumbnail();
}

void NavigatorPanel::refreshThumbnail()
{
    stale_ = false;
    thumb_ = canvas_ ? canvas_->session()->thumbnail(kThumbSide) : QImage();
    proxy_->update();
}

void NavigatorPanel::syncZoom()
{
    syncing_ = true;
    const double z = canvas_ ? canvas_->zoom() : 1;
    field_->setValue(z * 100);
    slider_->setValue(sliderFromZoom(z));
    syncing_ = false;
}

double NavigatorPanel::sliderZoom() const
{
    return zoomFromSlider(slider_->value());
}

QRectF NavigatorPanel::thumbnailRect() const
{
    if (!canvas_) return {};
    const QSizeF doc(canvas_->session()->doc().width(), canvas_->session()->doc().height());
    const QRectF area = QRectF(proxy_->rect()).adjusted(4, 4, -4, -4);
    const double s = std::min(area.width() / doc.width(), area.height() / doc.height());
    const QSizeF size = doc * s;
    return QRectF(area.center() - QPointF(size.width() / 2, size.height() / 2), size);
}

void NavigatorPanel::clickThumbnail(QPointF pos)
{
    if (!canvas_) return;
    const QRectF t = thumbnailRect();
    if (t.isEmpty()) return;
    const double s = t.width() / canvas_->session()->doc().width();
    canvas_->centerOn((pos - t.topLeft()) / s);
}

bool NavigatorPanel::eventFilter(QObject* watched, QEvent* event)
{
    if (watched != proxy_) return QWidget::eventFilter(watched, event);
    switch (event->type()) {
    case QEvent::Paint: {
        QPainter p(proxy_);
        p.fillRect(proxy_->rect(), palette().color(QPalette::Base).darker(115));
        if (!canvas_) return true;
        const QRectF t = thumbnailRect();
        // Damier sous la vignette, puis l'image, puis le cadre rouge de la partie affichée
        p.fillRect(t, QColor(255, 255, 255));
        const double cell = 4;
        for (double y = t.top(); y < t.bottom(); y += cell)
            for (double x = t.left() + (static_cast<int>((y - t.top()) / cell) % 2) * cell; x < t.right(); x += 2 * cell)
                p.fillRect(QRectF(x, y, cell, cell).intersected(t), QColor(204, 204, 204));
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        if (!thumb_.isNull()) p.drawImage(t, thumb_);
        const double s = t.width() / canvas_->session()->doc().width();
        QPolygonF view = canvas_->visibleDocArea();
        for (QPointF& q : view) q = t.topLeft() + q * s;
        p.setRenderHint(QPainter::Antialiasing);
        p.setClipRect(proxy_->rect());
        p.setPen(QPen(QColor(255, 0, 0), 2));
        p.setBrush(Qt::NoBrush);
        p.drawPolygon(view);
        return true;
    }
    case QEvent::MouseButtonPress:
    case QEvent::MouseMove: {
        auto* e = static_cast<QMouseEvent*>(event);
        if (event->type() == QEvent::MouseMove && !(e->buttons() & Qt::LeftButton)) return false;
        clickThumbnail(e->position());
        return true;
    }
    default:
        return QWidget::eventFilter(watched, event);
    }
}

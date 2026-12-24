#include "filterpane.h"

#include "session.h"

#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>

namespace {
constexpr std::array kSteps{0.125, 0.25, 0.5, 0.75, 1.0, 1.5, 2.0, 3.0, 4.0, 6.0, 8.0};
constexpr int kIdleMs = 150;
}

class FilterPane::Well final : public QWidget {
public:
    explicit Well(FilterPane* pane) : pane_(pane)
    {
        setObjectName(QStringLiteral("filterPane"));
        setAccessibleName(FilterPane::tr("Aperçu"));
        setToolTip(FilterPane::tr("Glisser déplace l'aperçu, un clic le centre, un double clic montre toute l'image"));
        setMinimumSize(240, 160);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::OpenHandCursor);
        setAttribute(Qt::WA_OpaquePaintEvent);
    }
    QSize sizeHint() const override { return {320, 200}; }

protected:
    void paintEvent(QPaintEvent* e) override
    {
        QPainter p(this);
        p.fillRect(e->rect(), palette().brush(QPalette::Dark));
        if (pane_->canvas_ && pane_->session_) pane_->canvas_->paintPictureAt(p, pane_->picture().topLeft(), pane_->scale(), rect(), pane_->compared_.get());
        p.setPen(palette().color(hasFocus() ? QPalette::Highlight : QPalette::Mid));
        p.drawRect(rect().adjusted(0, 0, -1, -1));
    }
    void resizeEvent(QResizeEvent*) override { pane_->settle(); }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton) return;
        from_ = last_ = e->position();
        held_ = true;
        dragged_ = false;
        setCursor(Qt::ClosedHandCursor);
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (!held_) return;
        if (!dragged_ && (e->position() - from_).manhattanLength() < 4) return; // un clic tremblé reste un clic
        dragged_ = true;
        pane_->panBy(e->position() - last_);
        last_ = e->position();
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton || !held_) return;
        held_ = false;
        setCursor(Qt::OpenHandCursor);
        if (!dragged_ && pane_->picture().contains(from_)) pane_->centerOn(pane_->toDoc(from_));
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton) pane_->fit();
    }
    void wheelEvent(QWheelEvent* e) override
    {
        const QPointF d = e->pixelDelta().isNull() ? QPointF(e->angleDelta()) / 120.0 * 40.0 : QPointF(e->pixelDelta());
        if (e->modifiers() & Qt::ControlModifier) pane_->zoomAt(e->position(), pane_->zoom_ * std::pow(2.0, (e->pixelDelta().isNull() ? d.y() / 80 : d.y() / 200)));
        else pane_->panBy(e->modifiers() & Qt::ShiftModifier ? d.transposed() : d);
        e->accept();
    }
    void keyPressEvent(QKeyEvent* e) override
    {
        const double x = width() * 0.1, y = height() * 0.1;
        switch (e->key()) {
        case Qt::Key_Left: pane_->panBy({x, 0}); break;
        case Qt::Key_Right: pane_->panBy({-x, 0}); break;
        case Qt::Key_Up: pane_->panBy({0, y}); break;
        case Qt::Key_Down: pane_->panBy({0, -y}); break;
        case Qt::Key_Plus: pane_->step(true); break;
        case Qt::Key_Minus: pane_->step(false); break;
        default: QWidget::keyPressEvent(e);
        }
    }

private:
    FilterPane* pane_;
    QPointF from_, last_;
    bool held_ = false, dragged_ = false;
};

FilterPane::FilterPane(Session* session, CanvasWidget* canvas, std::function<img::Document()> before)
    : session_(session), canvas_(canvas), before_(std::move(before)), well_(new Well(this)), field_(new QDoubleSpinBox), out_(new QToolButton), in_(new QToolButton),
      center_(session->doc().width() / 2.0, session->doc().height() / 2.0)
{
    setProperty("actionSkip", true); // le cadrage n'est pas un réglage du filtre
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(4);
    column->addWidget(well_, 1);
    auto* row = new QHBoxLayout;
    row->addStretch(1);
    row->addWidget(out_);
    row->addWidget(field_);
    row->addWidget(in_);
    row->addStretch(1);
    column->addLayout(row);

    out_->setText(QStringLiteral("−"));
    out_->setObjectName(QStringLiteral("filterPaneOut"));
    out_->setToolTip(tr("Zoom arrière"));
    out_->setAccessibleName(out_->toolTip());
    in_->setText(QStringLiteral("+"));
    in_->setObjectName(QStringLiteral("filterPaneIn"));
    in_->setToolTip(tr("Zoom avant"));
    in_->setAccessibleName(in_->toolTip());
    field_->setObjectName(QStringLiteral("filterPaneZoom"));
    field_->setAccessibleName(tr("Zoom de l'aperçu"));
    field_->setRange(100 * kSteps.front(), 100 * kSteps.back());
    field_->setDecimals(1);
    field_->setSuffix(QStringLiteral(" %"));
    field_->setButtonSymbols(QAbstractSpinBox::NoButtons);
    field_->setKeyboardTracking(false);
    field_->setAlignment(Qt::AlignCenter);
    field_->setValue(100);
    connect(out_, &QToolButton::clicked, this, [this] { step(false); });
    connect(in_, &QToolButton::clicked, this, [this] { step(true); });
    connect(field_, &QDoubleSpinBox::valueChanged, this, [this](double v) { setZoom(v / 100); });

    idle_.setSingleShot(true);
    idle_.setInterval(kIdleMs);
    connect(&idle_, &QTimer::timeout, well_, qOverload<>(&QWidget::update));
    connect(session, &Session::pixelsChanged, this, &FilterPane::documentChanged);
    connect(session, &Session::layersChanged, this, &FilterPane::documentChanged);
    connect(canvas, &CanvasWidget::pictureChanged, this, &FilterPane::documentChanged);
}

FilterPane::~FilterPane() = default;

// Dézoomé plus que la vue du document, l'aperçu compose des tuiles qu'elle n'a pas : il attend une pause des réglages.
void FilterPane::documentChanged()
{
    if (canvas_ && zoom_ < canvas_->zoom() * canvas_->devicePixelRatioF() * 0.99) idle_.start();
    else well_->update();
}

double FilterPane::scale() const { return zoom_ / well_->devicePixelRatioF(); }

QRectF FilterPane::picture() const
{
    if (!session_) return {};
    const double s = scale(), ratio = well_->devicePixelRatioF();
    const QPointF origin = QPointF(well_->width(), well_->height()) / 2 - center_ * s;
    return {QPointF(std::round(origin.x() * ratio), std::round(origin.y() * ratio)) / ratio, QSizeF(session_->doc().width(), session_->doc().height()) * s};
}

img::Rect FilterPane::seen() const
{
    const QPointF a = toDoc({0, 0}), b = toDoc(QPointF(well_->width(), well_->height()));
    const int x = static_cast<int>(std::floor(a.x())), y = static_cast<int>(std::floor(a.y()));
    return {x, y, static_cast<int>(std::ceil(b.x())) - x, static_cast<int>(std::ceil(b.y())) - y};
}

QPointF FilterPane::toDoc(QPointF p) const { return (p - picture().topLeft()) / scale(); }

void FilterPane::settle()
{
    if (!session_) return;
    const QSizeF doc(session_->doc().width(), session_->doc().height()), well(well_->size());
    if (fitted_) zoom_ = std::clamp(std::min(well.width() / doc.width(), well.height() / doc.height()) * well_->devicePixelRatioF(), kSteps.front(), 1.0);
    // Plus petite que le puits, l'image reste au milieu ; plus grande, elle le couvre toujours
    const double s = scale();
    const auto keep = [s](double c, double size, double room) { return size * s <= room ? size / 2 : std::clamp(c, room / 2 / s, size - room / 2 / s); };
    center_ = {keep(center_.x(), doc.width(), well.width()), keep(center_.y(), doc.height(), well.height())};
    const QSignalBlocker block(field_);
    field_->setValue(100 * zoom_);
    out_->setEnabled(zoom_ > kSteps.front() * 1.0001);
    in_->setEnabled(zoom_ < kSteps.back() * 0.9999);
    well_->update();
}

void FilterPane::setZoom(double zoom) { zoomAt(QPointF(well_->width(), well_->height()) / 2, zoom); }

void FilterPane::zoomAt(QPointF at, double zoom)
{
    const QPointF middle = QPointF(well_->width(), well_->height()) / 2, under = center_ + (at - middle) / scale();
    zoom_ = std::clamp(zoom, kSteps.front(), kSteps.back());
    fitted_ = false;
    center_ = under - (at - middle) / scale();
    settle();
}

void FilterPane::step(bool in)
{
    double to = in ? kSteps.back() : kSteps.front();
    if (in) {
        for (auto z = kSteps.rbegin(); z != kSteps.rend(); ++z)
            if (*z > zoom_ * 1.0001) to = *z;
    } else {
        for (const double z : kSteps)
            if (z < zoom_ * 0.9999) to = z;
    }
    setZoom(to);
}

void FilterPane::fit()
{
    fitted_ = true;
    settle();
}

void FilterPane::centerOn(QPointF doc)
{
    center_ = doc;
    settle();
}

void FilterPane::panBy(QPointF d) { centerOn(center_ - d / scale()); }

void FilterPane::setComparing(bool on)
{
    if (on == bool(compared_)) return;
    compared_.reset();
    if (on && canvas_ && session_) compared_ = canvas_->otherPicture(before_ ? before_() : session_->documentBeforePreview());
    well_->update();
}

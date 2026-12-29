#include "navigatorpanel.h"

#include "adjustdialogs.h"
#include "canvaswidget.h"
#include "colorpicker.h"
#include "icons.h"
#include "session.h"

#include <QApplication>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <QSlider>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

namespace {
constexpr double kMinZoom = 0.001, kMaxZoom = 128; // ceux de la vue
constexpr int kSliderMax = 1000;
constexpr int kThumbSide = 512; // net dans un panneau large ou sur un écran fin, comme PhotoCraft
// « Par défaut » et « Rouge » ont la même teinte, mais restent deux choix distincts.
const QColor kColors[] = {{255, 84, 84}, {255, 84, 84}, {255, 160, 60}, {255, 214, 64},
                          {92, 214, 110}, {84, 160, 255}, {176, 124, 255}, {200, 200, 200}};
constexpr int kCustom = std::size(kColors);

QIcon colorIcon(const QColor& color)
{
    QPixmap swatch(16, 16);
    swatch.fill(color);
    return QIcon(swatch);
}

QPointF centerOf(const CanvasWidget& canvas)
{
    const QPolygonF view = canvas.visibleDocArea();
    return (view[0] + view[2]) / 2;
}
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
    QSettings settings;
    frameIndex_ = settings.value(QStringLiteral("navigator/frame"), 0).toInt();
    if (frameIndex_ == kCustom) frameColor_ = settings.value(QStringLiteral("navigator/custom")).value<QColor>();
    if (frameIndex_ < 0 || frameIndex_ > kCustom || (frameIndex_ == kCustom && !frameColor_.isValid())) frameIndex_ = 0;
    if (frameIndex_ != kCustom) frameColor_ = kColors[frameIndex_];

    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(6, 6, 6, 6);
    proxy_ = new QWidget;
    proxy_->setObjectName(QStringLiteral("navigatorPreview"));
    proxy_->setToolTip(tr("Glisser pour déplacer la vue. Ctrl + glisser pour agrandir une zone."));
    proxy_->setMinimumHeight(150);
    proxy_->installEventFilter(this);
    proxy_->setMouseTracking(true);
    proxy_->setFocusPolicy(Qt::TabFocus); // après un clic, les touches restent au canevas
    proxy_->setAccessibleName(QCoreApplication::translate("MainWindow", "Navigation"));
    proxy_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(proxy_, &QWidget::customContextMenuRequested, this, [this](QPoint pos) {
        QMenu menu(proxy_);
        fillMenu(menu);
        menu.exec(proxy_->mapToGlobal(pos));
    });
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
    connect(timer_, &QTimer::timeout, this, &NavigatorPanel::refreshThumbnail);
    connect(slider_, &QSlider::valueChanged, this, [this](int value) {
        if (syncing_ || !canvas_) return;
        canvas_->zoomToShown(zoomFromSlider(value), QRectF(canvas_->viewRect()).center());
    });
    connect(field_, &QDoubleSpinBox::valueChanged, this, [this](double percent) {
        if (syncing_ || !canvas_) return;
        canvas_->zoomToShown(percent / 100.0, QRectF(canvas_->viewRect()).center());
    });
    // Comme les boutons de Photoshop : un cran de zoom
    connect(out, &QToolButton::clicked, this, [this] {
        if (canvas_) canvas_->zoomStep(false, QRectF(canvas_->viewRect()).center());
    });
    connect(in, &QToolButton::clicked, this, [this] {
        if (canvas_) canvas_->zoomStep(true, QRectF(canvas_->viewRect()).center());
    });
    setEnabled(false);
}

void NavigatorPanel::fillMenu(QMenu& menu)
{
    menu.addAction(tr("Options de panneau…"), this, &NavigatorPanel::editOptions);
}

void NavigatorPanel::editOptions()
{
    QDialog dialog(window());
    dialog.setWindowTitle(tr("Options du panneau Navigation"));
    auto* layout = new QFormLayout(&dialog);
    auto* combo = new QComboBox;
    combo->setMinimumContentsLength(16);
    const QStringList names = {tr("Par défaut"), tr("Rouge"), tr("Orange"), tr("Jaune"), tr("Vert"), tr("Bleu"), tr("Violet"), tr("Gris")};
    for (int i = 0; i < kCustom; ++i) combo->addItem(colorIcon(kColors[i]), names[i]);
    combo->addItem(tr("Personnalisée…"));
    layout->addRow(tr("Couleur"), combo);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addRow(buttons);

    const QColor initial = frameColor_;
    int previous = frameIndex_;
    const auto reset = [&] {
        previous = frameIndex_;
        frameColor_ = initial;
        combo->setItemIcon(kCustom, frameIndex_ == kCustom ? colorIcon(initial) : QIcon());
        combo->setCurrentIndex(frameIndex_);
        proxy_->update();
    };
    reset();
    connect(combo, &QComboBox::currentIndexChanged, &dialog, [&](int index) {
        if (index >= 0 && index < kCustom) {
            previous = index;
            frameColor_ = kColors[index];
            proxy_->update();
        }
    });
    // « Personnalisée… » rouvre le sélecteur même si la couleur est déjà personnalisée.
    connect(combo, &QComboBox::activated, &dialog, [&](int index) {
        if (index == kCustom) {
            const QColor chosen = ColorPickerDialog::getColor(frameColor_, &dialog, tr("Sélecteur de couleurs (couleur du cadre)"));
            if (!chosen.isValid()) {
                combo->setCurrentIndex(previous);
                return;
            }
            frameColor_ = chosen;
            combo->setItemIcon(kCustom, colorIcon(chosen));
            proxy_->update();
        }
        previous = index;
    });
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    bindResetButton(&dialog, buttons->button(QDialogButtonBox::Cancel), reset);
    if (dialog.exec() != QDialog::Accepted) {
        reset();
        return;
    }
    frameIndex_ = combo->currentIndex();
    QSettings settings;
    settings.setValue(QStringLiteral("navigator/frame"), frameIndex_);
    if (frameIndex_ == kCustom) settings.setValue(QStringLiteral("navigator/custom"), frameColor_);
}

void NavigatorPanel::setCanvas(CanvasWidget* canvas)
{
    if (canvas_ == canvas) return;
    cancelDrag();
    timer_->stop();
    if (canvas_) {
        disconnect(canvas_, nullptr, this, nullptr);
        disconnect(canvas_->session(), nullptr, this, nullptr);
    }
    canvas_ = canvas;
    setEnabled(canvas != nullptr);
    thumb_ = below_ = above_ = {};
    stale_ = false;
    if (canvas) {
        connect(canvas, &CanvasWidget::viewChanged, this, [this] {
            syncZoom();
            proxy_->update();
        });
        const auto invalidate = [this] {
            below_ = above_ = {};
            timer_->start(150);
        };
        connect(canvas->session(), &Session::pixelsChanged, this, invalidate);
        connect(canvas->session(), &Session::activeLayerOnlyChanged, this, invalidate);
        connect(canvas->session(), &Session::layersChanged, this, [this, invalidate] { // un autre calque actif
            if (canvas_->session()->activeLayerOnly()) invalidate();
        });
        connect(canvas->session(), &Session::sizeChanged, this, [this] { cancelDrag(); });
        connect(canvas->session(), &Session::sizeChanged, this, invalidate);
        connect(canvas, &CanvasWidget::transformChanged, this, [this] {
            // Un mouvement continu ne doit pas repousser indéfiniment l'affichage.
            if (!canvas_->isTransforming() && !timer_->isActive()) return;
            if (!timer_->isActive() || timer_->remainingTime() > 16) timer_->start(16);
        });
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
    if (canvas_ && !isVisible()) {
        stale_ = true;
        return;
    }
    // Un trait ou un déplacement en cours garde l'image, qui le rattrape une fois lâché : la refaire à chaque pas ralentirait le
    // geste sur un grand document (PhotoCraft #1631)
    if (canvas_ && canvas_->movesPixels() && !thumb_.isNull()) return timer_->start(150);
    stale_ = false;
    thumb_ = canvas_ ? canvas_->navigatorThumbnail(kThumbSide, below_, above_) : QImage();
    proxy_->update();
}

void NavigatorPanel::syncZoom()
{
    syncing_ = true;
    const double z = canvas_ ? canvas_->shownZoom() : 1;
    field_->setMinimum((canvas_ ? canvas_->minZoom() : kMinZoom) * 100);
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
    const QRectF t = thumbnailRect();
    if (t.isEmpty()) return;
    pos.setX(std::clamp(pos.x(), t.left(), t.right()));
    pos.setY(std::clamp(pos.y(), t.top(), t.bottom()));
    const double s = t.width() / canvas_->session()->doc().width();
    canvas_->centerOn((pos - t.topLeft()) / s);
}

void NavigatorPanel::pan()
{
    if (!onFrame_) return clickThumbnail(current_);
    const QSizeF doc(canvas_->session()->doc().width(), canvas_->session()->doc().height());
    if (current_ == start_) return canvas_->centerOn(from_);
    const QPointF to = from_ + (current_ - start_) * doc.width() / thumbnailRect().width();
    canvas_->centerOn({std::clamp(to.x(), 0., doc.width()), std::clamp(to.y(), 0., doc.height())});
}

std::optional<QRectF> NavigatorPanel::zoomBox() const
{
    const QRectF t = thumbnailRect();
    if (t.isEmpty()) return {};
    // QRectF::intersected perdrait la position d'un simple Ctrl + clic (largeur et hauteur nulles).
    const QRectF r = QRectF(start_, current_).normalized();
    const QRectF clipped(QPointF(std::max(t.left(), r.left()), std::max(t.top(), r.top())),
                         QPointF(std::min(t.right(), r.right()), std::min(t.bottom(), r.bottom())));
    if (clipped.width() < 0 || clipped.height() < 0) return {};
    return clipped;
}

void NavigatorPanel::cancelDrag(bool restore)
{
    if (drag_ == Drag::None) return;
    qApp->removeEventFilter(this);
    proxy_->installEventFilter(this);
    if (std::exchange(drag_, Drag::None) == Drag::Pan && restore && canvas_) canvas_->centerOn(from_);
    proxy_->unsetCursor();
    proxy_->update();
}

// Au clavier : un dixième de la vue, la moitié avec Maj ; Début centre le document (PhotoCraft)
bool NavigatorPanel::key(int key, bool shift)
{
    const QPolygonF view = canvas_->visibleDocArea();
    const double share = shift ? 0.5 : 0.1;
    const QPointF across = (view[1] - view[0]) * share, down = (view[3] - view[0]) * share;
    switch (key) {
    case Qt::Key_Left: canvas_->centerOn(centerOf(*canvas_) - across); return true;
    case Qt::Key_Right: canvas_->centerOn(centerOf(*canvas_) + across); return true;
    case Qt::Key_Up: canvas_->centerOn(centerOf(*canvas_) - down); return true;
    case Qt::Key_Down: canvas_->centerOn(centerOf(*canvas_) + down); return true;
    case Qt::Key_Home: canvas_->centerOn(QPointF(canvas_->session()->doc().width(), canvas_->session()->doc().height()) / 2); return true;
    case Qt::Key_Plus:
    case Qt::Key_Equal: canvas_->zoomStep(true, QRectF(canvas_->viewRect()).center()); return true;
    case Qt::Key_Minus: canvas_->zoomStep(false, QRectF(canvas_->viewRect()).center()); return true;
    default: return false;
    }
}

bool NavigatorPanel::eventFilter(QObject* watched, QEvent* event)
{
    if (drag_ != Drag::None && (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)
        && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        event->accept();
        if (event->type() == QEvent::KeyPress) cancelDrag(true);
        return true;
    }
    if (watched != proxy_) return QWidget::eventFilter(watched, event);
    switch (event->type()) {
    case QEvent::Paint: {
        QPainter p(proxy_);
        p.fillRect(proxy_->rect(), palette().color(QPalette::Base).darker(115));
        if (!canvas_) return true;
        const QRectF t = thumbnailRect();
        // Damier sous la vignette, puis l'image et le cadre de la partie affichée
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
        p.setClipRect(t);
        p.setPen(QPen(frameColor_, 2));
        p.setBrush(Qt::NoBrush);
        // À chaque quart de tour, le cadre suit les bords de la vignette même en vue ajustée.
        const QTransform transform = canvas_->viewRotation();
        if (transform.type() <= QTransform::TxScale || (qFuzzyIsNull(transform.m11()) && qFuzzyIsNull(transform.m22()))) {
            const QRectF frame = view.boundingRect().intersected(t);
            if (frame.width() > 2 && frame.height() > 2) p.drawRect(frame.adjusted(1, 1, -1, -1));
            else if (!frame.isEmpty()) p.fillRect(frame, frameColor_);
        } else p.drawPolygon(view);
        if (drag_ == Drag::Zoom) {
            if (const auto box = zoomBox(); box && !box->isEmpty()) {
                p.setRenderHint(QPainter::Antialiasing, false);
                p.setPen(QPen(Qt::white, 1));
                p.drawRect(*box);
                p.setPen(QPen(Qt::black, 1, Qt::DashLine));
                p.drawRect(*box);
            }
        }
        if (proxy_->hasFocus()) {
            p.setClipping(false);
            p.setPen(palette().color(QPalette::Highlight));
            p.drawRect(proxy_->rect().adjusted(0, 0, -1, -1));
        }
        return true;
    }
    case QEvent::FocusIn:
    case QEvent::FocusOut:
        proxy_->update();
        return false;
    // La molette zoome autour du centre de la vue, avec ou sans Ctrl (PhotoCraft #2724)
    case QEvent::Wheel: {
        const auto* e = static_cast<QWheelEvent*>(event);
        const int steps = e->angleDelta().y() ? e->angleDelta().y() : e->angleDelta().x();
        if (canvas_ && steps && drag_ == Drag::None)
            canvas_->zoomTo(canvas_->zoom() * std::pow(1.1, steps / 120.0), QRectF(canvas_->viewRect()).center());
        event->accept();
        return true;
    }
    case QEvent::ShortcutOverride:
    case QEvent::KeyPress: {
        const auto* e = static_cast<QKeyEvent*>(event);
        static constexpr int kKeys[] = {Qt::Key_Left, Qt::Key_Right, Qt::Key_Up, Qt::Key_Down, Qt::Key_Home, Qt::Key_Plus, Qt::Key_Equal, Qt::Key_Minus};
        if (!canvas_ || (e->modifiers() & ~(Qt::ShiftModifier | Qt::KeypadModifier)) || std::ranges::find(kKeys, e->key()) == std::end(kKeys)) return false;
        event->accept();
        if (event->type() == QEvent::KeyPress && drag_ == Drag::None) key(e->key(), e->modifiers() & Qt::ShiftModifier);
        return true;
    }
    case QEvent::MouseButtonPress: {
        const auto* e = static_cast<QMouseEvent*>(event);
        if (!canvas_ || e->button() != Qt::LeftButton) return false;
        // Le choix du geste se fait à l'appui, même si Ctrl est relâchée avant la souris.
        start_ = current_ = e->position();
        drag_ = e->modifiers().testFlag(Qt::ControlModifier) ? Drag::Zoom : Drag::Pan;
        from_ = centerOf(*canvas_);
        // Pendant le geste seulement, intercepter Échap avant le volet et l'outil qui garde le clavier.
        proxy_->removeEventFilter(this);
        qApp->installEventFilter(this);
        if (drag_ == Drag::Pan) {
            proxy_->setCursor(Qt::ClosedHandCursor);
            // Un appui sur le cadre le prend où il est ; ailleurs, la vue vient sous le pointeur (PhotoCraft)
            const QRectF t = thumbnailRect();
            onFrame_ = canvas_->visibleDocArea().containsPoint((start_ - t.topLeft()) * canvas_->session()->doc().width() / t.width(), Qt::OddEvenFill);
            if (!onFrame_) clickThumbnail(start_);
        } else {
            proxy_->setCursor(Qt::CrossCursor);
        }
        return true;
    }
    case QEvent::MouseMove: {
        const auto* e = static_cast<QMouseEvent*>(event);
        if (drag_ == Drag::None || !(e->buttons() & Qt::LeftButton)) {
            if (e->modifiers().testFlag(Qt::ControlModifier)) {
                static const QCursor zoom(icons::pixmap(QStringLiteral("zoom-in"), 22, Qt::white), 9, 9);
                proxy_->setCursor(zoom);
            } else proxy_->setCursor(Qt::OpenHandCursor);
            return false;
        }
        current_ = e->position();
        if (drag_ == Drag::Zoom) proxy_->update();
        else pan();
        return true;
    }
    case QEvent::MouseButtonRelease: {
        const auto* e = static_cast<QMouseEvent*>(event);
        if (e->button() != Qt::LeftButton || drag_ == Drag::None) return false;
        current_ = e->position();
        if (drag_ == Drag::Zoom) {
            if (const auto box = zoomBox()) {
                const QRectF t = thumbnailRect();
                const double s = t.width() / canvas_->session()->doc().width();
                QRectF doc((box->topLeft() - t.topLeft()) / s, box->size() / s);
                if (doc.width() < 2 || doc.height() < 2) doc = QRectF(doc.center(), QSizeF(0, 0));
                canvas_->zoomToRect(doc);
            }
        } else pan();
        cancelDrag();
        return true;
    }
    case QEvent::Hide:
    case QEvent::Resize:
    case QEvent::WindowDeactivate:
        cancelDrag();
        return false;
    default:
        return QWidget::eventFilter(watched, event);
    }
}

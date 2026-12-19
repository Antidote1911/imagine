#include "imagepick.h"

#include "icons.h"

#include <QCloseEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QRegion>
#include <QScreen>
#include <QShowEvent>
#include <QTimer>
#include <QWheelEvent>
#include <QApplication>
#include <QWidget>

#include <algorithm>

namespace imagepick {
namespace {

Source& source()
{
    static Source s;
    return s;
}

class Overlay : public QWidget {
public:
    Overlay(QWidget* owner, std::function<void(QPoint)> picked, std::function<void()> ended)
        : QWidget(owner, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint), picked_(std::move(picked)), ended_(std::move(ended))
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_DeleteOnClose);
        setCursor(QCursor(icons::pixmap(QStringLiteral("pipette"), 22, Qt::white), 2, 20));
        setGeometry(source().viewRect ? source().viewRect() : QRect());
    }
    ~Overlay() override { end(); }
    void end()
    {
        // Une seule fois : à la fermeture (la destruction vient plus tard), ou avec la boîte qui la porte
        if (!ended_) return;
        const auto e = std::move(ended_);
        ended_ = nullptr;
        e();
    }
    void pickAt(QPoint global)
    {
        // La vue a pu bouger (panneau ouvert, fenêtre redimensionnée) : la fenêtre de prise la suit
        const QRect view = source().viewRect ? source().viewRect() : QRect();
        if (view != geometry() && !view.isEmpty()) setGeometry(view);
        if (!view.contains(global)) {
            close();
            return;
        }
        if (const auto p = source().docPoint ? source().docPoint(global) : std::nullopt) picked_(*p);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        // Presque transparente : certains gestionnaires de fenêtres ne donnent pas les clics aux pixels vides
        QPainter(this).fillRect(rect(), QColor(0, 0, 0, 1));
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton) pickAt(e->globalPosition().toPoint());
        else close();
    }
    void closeEvent(QCloseEvent* e) override
    {
        end();
        QWidget::closeEvent(e);
    }
    void keyPressEvent(QKeyEvent* e) override
    {
        if (e->key() == Qt::Key_Escape) close();
        else QWidget::keyPressEvent(e);
    }

private:
    std::function<void(QPoint)> picked_;
    std::function<void()> ended_;
};

QPointer<Overlay>& current()
{
    static QPointer<Overlay> o;
    return o;
}

class DialogOverlay : public QWidget {
public:
    DialogOverlay(QWidget* dialog, Drag d, Pick picked)
        : QWidget(dialog, Qt::ToolTip | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint | Qt::WindowDoesNotAcceptFocus),
          drag_(std::move(d)), picked_(std::move(picked))
    {
        setObjectName(picked_ ? QStringLiteral("canvasPick") : QStringLiteral("canvasDrag"));
        if (picked_) setCursor(QCursor(icons::pixmap(QStringLiteral("pipette"), 22, Qt::white), 2, 20));
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setMouseTracking(true);
        // La vue peut bouger (panneau ouvert, fenêtre redimensionnée) : la fenêtre la suit
        auto* follow = new QTimer(this);
        connect(follow, &QTimer::timeout, this, &DialogOverlay::place);
        follow->start(250);
        place();
    }
    void place()
    {
        const QRect view = source().viewRect ? source().viewRect() : QRect();
        if (view.isEmpty()) {
            hide();
            return;
        }
        if (view != geometry()) setGeometry(view);
        // La boîte reste cliquable là où elle couvre la vue : la fenêtre n'a pas de forme sous elle
        if (QWidget* dlg = parentWidget()) {
            const QRegion shape = QRegion(QRect(QPoint(0, 0), view.size())) - QRegion(dlg->frameGeometry().translated(-view.topLeft()));
            if (shape != mask()) setMask(shape);
        }
        if (!isVisible() && parentWidget() && parentWidget()->isVisible()) show();
        if (!picked_) {
            Qt::CursorShape cursor = Qt::ArrowCursor;
            if (drag_.enabled && drag_.enabled()) {
                const auto point = at(QCursor::pos());
                cursor = drag_.cursor && point ? drag_.cursor(*point) : Qt::SizeAllCursor;
            }
            setCursor(cursor);
        }
    }
    std::optional<QPointF> at(QPoint global) const { return source().docPointF ? source().docPointF(global) : std::nullopt; }
    void pressAt(QPoint global, Qt::KeyboardModifiers mods = {})
    {
        held_ = false;
        if (picked_) {
            if (const auto p = source().docPoint ? source().docPoint(global) : std::nullopt) picked_(*p, mods);
            return;
        }
        if (!drag_.enabled || !drag_.enabled()) return;
        if (const auto p = at(global)) {
            held_ = true;
            drag_.press(*p);
        }
    }
    void moveAt(QPoint global)
    {
        if (!held_) return;
        if (const auto p = at(global)) drag_.move(*p);
    }
    void releaseAt(QPoint global)
    {
        if (!held_) return;
        held_ = false;
        // Le bouton remonte : le dernier mouvement s'applique, puis le glisser finit
        if (const auto p = at(global)) {
            drag_.move(*p);
            if (drag_.release) drag_.release(*p);
        }
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(rect(), QColor(0, 0, 0, 1));
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        if (drag_.paint) drag_.paint(p);
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton) pressAt(e->globalPosition().toPoint(), e->modifiers());
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (e->buttons() & Qt::LeftButton) moveAt(e->globalPosition().toPoint());
        else place();
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton) releaseAt(e->globalPosition().toPoint());
    }
    void wheelEvent(QWheelEvent* e) override
    {
        // Défilement et zoom de la vue, comme sans la boîte
        QWidget* v = source().view ? source().view() : nullptr;
        if (!v) return;
        QWheelEvent copy(QPointF(v->mapFromGlobal(e->globalPosition().toPoint())), e->globalPosition(), e->pixelDelta(), e->angleDelta(), e->buttons(),
                         e->modifiers(), e->phase(), e->inverted());
        QApplication::sendEvent(v, &copy);
    }

private:
    Drag drag_;
    Pick picked_;
    bool held_ = false;
};

QWidget* attach(QWidget* dialog, Drag d, Pick picked)
{
    if (!dialog || !source().viewRect) return nullptr;
    auto* o = new DialogOverlay(dialog, std::move(d), std::move(picked));
    // Montrée avec la boîte, partie avec elle
    struct Shown : QObject {
        DialogOverlay* overlay;
        explicit Shown(DialogOverlay* o) : QObject(o), overlay(o) {}
        bool eventFilter(QObject*, QEvent* e) override
        {
            if (e->type() == QEvent::Show || e->type() == QEvent::Move || e->type() == QEvent::Resize)
                QTimer::singleShot(0, overlay, [o = overlay] { o->place(); });
            else if (e->type() == QEvent::Hide) overlay->hide();
            return false;
        }
    };
    dialog->installEventFilter(new Shown(o));
    return o;
}

} // namespace

void placeBeside(QWidget* dialog, QWidget* view)
{
    // Garder le centre de l'image accessible, même à la première ouverture.
    dialog->adjustSize();
    if (view && view->screen()) {
        const QRect screen = view->screen()->availableGeometry();
        const int right = view->window()->frameGeometry().right();
        dialog->move(std::max(screen.left(), std::min(right, screen.right()) - dialog->width() - 12),
                     std::clamp(view->mapToGlobal(QPoint()).y(), screen.top(), std::max(screen.top(), screen.bottom() - dialog->height() - 36)));
    }
}

QWidget* attachDrag(QWidget* dialog, Drag d) { return attach(dialog, std::move(d), {}); }

QWidget* attachPick(QWidget* dialog, Pick picked) { return attach(dialog, {}, std::move(picked)); }

void dragAt(QWidget* dialog, QPoint from, QPoint to)
{
    auto* o = dialog ? static_cast<DialogOverlay*>(dialog->findChild<QWidget*>(QStringLiteral("canvasDrag"), Qt::FindDirectChildrenOnly)) : nullptr;
    if (!o) return;
    o->pressAt(from);
    o->moveAt((from + to) / 2);
    o->moveAt(to);
    o->releaseAt(to);
}

void setSource(Source s) { source() = std::move(s); }

int sampleSize() { return source().sampleSize ? std::max(1, source().sampleSize()) : 1; }

void start(QWidget* owner, std::function<void(QPoint)> picked, std::function<void()> ended)
{
    stop();
    if (!source().viewRect || source().viewRect().isEmpty()) {
        if (ended) ended();
        return;
    }
    auto* o = new Overlay(owner, std::move(picked), std::move(ended));
    current() = o;
    o->show();
}

void stop()
{
    if (Overlay* o = current()) o->close();
    current() = nullptr;
}

bool active() { return current() != nullptr; }

void clickAt(QPoint global)
{
    if (Overlay* o = current()) o->pickAt(global);
}

} // namespace imagepick

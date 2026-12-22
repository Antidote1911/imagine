#include "imagepick.h"

#include "icons.h"

#include <QCloseEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QOpenGLWidget>
#include <QPainter>
#include <QPointer>
#include <QRegion>
#include <QScreen>
#include <QShowEvent>
#include <QTimer>
#include <QWheelEvent>
#include <QApplication>
#include <QWidget>
#if defined(QT_FEATURE_xcb) && QT_FEATURE_xcb == 1 && __has_include(<QtGui/private/qtx11extras_p.h>)
#include <QtGui/private/qtx11extras_p.h>
#define IMAGINE_X11_INFO
#endif

#include <algorithm>
#include <utility>
#include <vector>

namespace imagepick {
namespace {

// Une par fenêtre principale ouverte ; la dernière ouverte sert
std::vector<std::pair<QObject*, Source>>& sources()
{
    static std::vector<std::pair<QObject*, Source>> s;
    return s;
}

const Source& source()
{
    static const Source none;
    return sources().empty() ? none : sources().back().second;
}

// Sur X11 sans compositeur, une fenêtre transparente est noire. Reprendre alors le
// contenu de la vue sous la pipette et l'invalider quand l'aperçu change.
class PickSurface : public QWidget {
public:
    PickSurface(QWidget* parent, Qt::WindowFlags flags) : QWidget(parent, flags)
    {
#ifdef IMAGINE_X11_INFO
        if (QX11Info::isPlatformX11() && !QX11Info::isCompositingManagerRunning() && source().view)
            view_ = source().view();
#endif
        if (view_) {
            // Le rendu OpenGL est fait par un enfant, sans événement de peinture sur la vue.
            gl_ = view_->findChild<QOpenGLWidget*>();
            if (gl_) connect(gl_, &QOpenGLWidget::frameSwapped, this, &PickSurface::invalidate);
            else view_->installEventFilter(this);
        } else setAttribute(Qt::WA_TranslucentBackground);
    }

protected:
    bool eventFilter(QObject* object, QEvent* e) override
    {
        if (object == view_ && e->type() == QEvent::Paint) invalidate();
        return QWidget::eventFilter(object, e);
    }
    void paintBackground(QPainter& painter)
    {
        if (view_) {
            if (background_.isNull()) {
                grabbing_ = true;
                background_ = gl_ ? QPixmap::fromImage(gl_->grabFramebuffer()) : view_->grab();
                grabbing_ = false;
            }
            painter.drawPixmap(0, 0, background_);
        } else {
            // Certains gestionnaires de fenêtres ne donnent pas les clics aux pixels vides.
            painter.setCompositionMode(QPainter::CompositionMode_Source);
            painter.fillRect(rect(), QColor(0, 0, 0, 1));
            painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
        }
    }

private:
    void invalidate()
    {
        if (grabbing_) return;
        background_ = {};
        update();
    }
    QPointer<QWidget> view_;
    QPointer<QOpenGLWidget> gl_;
    QPixmap background_;
    bool grabbing_ = false;
};

class Overlay : public PickSurface {
public:
    Overlay(QWidget* owner, Pick picked, std::function<void()> ended)
        : PickSurface(owner, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint), picked_(std::move(picked)), ended_(std::move(ended))
    {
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
    void pickAt(QPoint global, Qt::KeyboardModifiers mods)
    {
        // La vue a pu bouger (panneau ouvert, fenêtre redimensionnée) : la fenêtre de prise la suit
        const QRect view = source().viewRect ? source().viewRect() : QRect();
        if (view != geometry() && !view.isEmpty()) setGeometry(view);
        if (!view.contains(global)) {
            close();
            return;
        }
        if (const auto p = source().docPoint ? source().docPoint(global) : std::nullopt) picked_(*p, mods);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        paintBackground(p);
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton) pickAt(e->globalPosition().toPoint(), e->modifiers());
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
    Pick picked_;
    std::function<void()> ended_;
};

QPointer<Overlay>& current()
{
    static QPointer<Overlay> o;
    return o;
}

class DialogOverlay : public PickSurface {
public:
    DialogOverlay(QWidget* dialog, Drag d, Pick picked)
        : PickSurface(dialog, Qt::ToolTip | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint | Qt::WindowDoesNotAcceptFocus),
          drag_(std::move(d)), picked_(std::move(picked))
    {
        setObjectName(picked_ ? QStringLiteral("canvasPick") : QStringLiteral("canvasDrag"));
        if (picked_) setCursor(QCursor(icons::pixmap(QStringLiteral("pipette"), 22, Qt::white), 2, 20));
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
        // Une alerte ou une autre boîte ouverte depuis la boîte passe devant : la fenêtre la recouvrirait sur l'image
        const QWidget* modal = QApplication::activeModalWidget();
        if (view.isEmpty() || (modal && parentWidget() && modal != parentWidget()->window())) {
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
            QCursor cursor = Qt::ArrowCursor;
            if (drag_.enabled && drag_.enabled()) {
                const auto point = at(QCursor::pos());
                cursor = drag_.cursor && point ? drag_.cursor(*point) : QCursor(Qt::SizeAllCursor);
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
            drag_.press(*p, mods);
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
        paintBackground(p);
        if (drag_.paint) drag_.paint(p);
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton && !panning_) pressAt(e->globalPosition().toPoint(), e->modifiers());
        else if (e->button() == Qt::MiddleButton && !held_) {
            panning_ = true;
            forward(e);
        }
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (panning_) forward(e);
        else if (e->buttons() & Qt::LeftButton) moveAt(e->globalPosition().toPoint());
        else {
            place();
            if (drag_.paint) update();
        }
    }
    void leaveEvent(QEvent* e) override
    {
        if (drag_.paint) update();
        QWidget::leaveEvent(e);
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (panning_ && e->button() == Qt::MiddleButton) {
            forward(e);
            panning_ = false;
        } else if (e->button() == Qt::LeftButton) releaseAt(e->globalPosition().toPoint());
    }
    // Le bouton du milieu déplace la vue, comme sans la boîte
    void forward(QMouseEvent* e)
    {
        QWidget* v = source().view ? source().view() : nullptr;
        if (!v) return;
        QMouseEvent copy(e->type(), v->mapFromGlobal(e->globalPosition()), e->globalPosition(), e->button(), e->buttons(), e->modifiers());
        QApplication::sendEvent(v, &copy);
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
    bool held_ = false, panning_ = false;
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
            else if (e->type() == QEvent::Hide || e->type() == QEvent::WindowBlocked) overlay->hide();
            else if (e->type() == QEvent::WindowUnblocked) QTimer::singleShot(0, overlay, [o = overlay] { o->place(); });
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

void dragAt(QWidget* dialog, QPoint from, QPoint to, Qt::KeyboardModifiers mods)
{
    auto* o = dialog ? static_cast<DialogOverlay*>(dialog->findChild<QWidget*>(QStringLiteral("canvasDrag"), Qt::FindDirectChildrenOnly)) : nullptr;
    if (!o) return;
    o->pressAt(from, mods);
    o->moveAt((from + to) / 2);
    o->moveAt(to);
    o->releaseAt(to);
}

void setSource(QObject* owner, Source s)
{
    sources().emplace_back(owner, std::move(s));
    QObject::connect(owner, &QObject::destroyed, [owner] { std::erase_if(sources(), [owner](const auto& entry) { return entry.first == owner; }); });
}

QWidget* view() { return source().view ? source().view() : nullptr; }

int sampleSize() { return source().sampleSize ? std::max(1, source().sampleSize()) : 1; }

void start(QWidget* owner, Pick picked, std::function<void()> ended)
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

void clickAt(QPoint global, Qt::KeyboardModifiers mods)
{
    if (Overlay* o = current()) o->pickAt(global, mods);
}

} // namespace imagepick

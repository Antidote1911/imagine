#include "imagepick.h"
#include "screenfit.h"

#include "icons.h"
#include "paintcursors.h"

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
#include <QWindow>
#include <QWheelEvent>
#include <QApplication>
#include <QDialog>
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

bool forcedEmbedded = false;

// X11 sans gestionnaire de composition, ou XWayland : tous les compositeurs Wayland n'y suivent pas la découpe des fenêtres
bool plainX11()
{
#ifdef IMAGINE_X11_INFO
    return QX11Info::isPlatformX11() && (!QX11Info::isCompositingManagerRunning() || !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY"));
#else
    return false;
#endif
}

// La fenêtre de prise est-elle une fille de celle de l'image ? Sous Wayland, une fenêtre à part passerait toujours devant
// la boîte, à une place que le programme ignore ; sous XWayland, sa partie découpée sous la boîte serait noire.
bool embedded() { return forcedEmbedded || QGuiApplication::platformName().startsWith(QLatin1String("wayland")) || plainX11(); }

// Le curseur de la fenêtre de prise : celui que la boîte a donné, ou la croix (setPipette)
void showPipette(QWidget* w)
{
    const QVariant own = w->property("pipette");
    if (!own.isValid()) return;
    const bool precise = (source().precise && source().precise()) != CapsLock::instance().on();
    w->setCursor(precise ? paintcursors::cross(w->devicePixelRatioF()) : own.value<QCursor>());
}

void startPipette(QWidget* w)
{
    setPipette(w, QCursor(icons::pixmap(QStringLiteral("pipette"), 22, Qt::white), 2, 20));
    QObject::connect(&CapsLock::instance(), &CapsLock::changed, w, [w] { showPipette(w); });
}

// Pose w sur la vue, dans la fenêtre qui la contient : elle reste sous la boîte. La boîte modale ne la bloque pas, car elle
// en est la fenêtre parente au sens de Qt (transientParent).
void embed(QWidget* w, QWidget* owner)
{
    QWidget* v = source().view ? source().view() : nullptr;
    if (!v || !owner) return;
    w->winId();
    v->window()->winId();
    QWindow *mine = w->windowHandle(), *host = v->window()->windowHandle(), *box = owner->window()->windowHandle();
    if (!mine || !host) return;
    if (mine->parent() != host) mine->setParent(host);
    if (box && mine->transientParent() != box) mine->setTransientParent(box);
    const QRect r(v->mapTo(v->window(), QPoint()), v->size());
    if (w->geometry() != r) w->setGeometry(r);
}

// Sur X11 sans compositeur, une fenêtre transparente est noire, et une fenêtre fille l'est toujours. Reprendre alors le
// contenu de la vue sous la pipette et l'invalider quand l'aperçu change.
class PickSurface : public QWidget {
public:
    PickSurface(QWidget* parent, Qt::WindowFlags flags) : QWidget(parent, flags)
    {
        if (plainX11() && source().view) view_ = source().view();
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
            painter.drawPixmap(gl_ ? gl_->pos() : QPoint(), background_); // la vue OpenGL peut déborder du canevas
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
    Overlay(QWidget* owner, Pick picked, std::function<void()> ended, std::function<void(QPoint, Qt::KeyboardModifiers)> dragged)
        : PickSurface(owner, (embedded() ? Qt::Window | Qt::WindowDoesNotAcceptFocus : Qt::WindowFlags(Qt::Popup)) | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint),
          picked_(std::move(picked)), ended_(std::move(ended)), dragged_(std::move(dragged)), embedded_(embedded())
    {
        setAttribute(Qt::WA_DeleteOnClose);
        if (dragged_) setCursor(Qt::PointingHandCursor);
        else startPipette(this);
        if (embedded_) {
            setAttribute(Qt::WA_ShowWithoutActivating);
            embed(this, owner);
            qApp->installEventFilter(this); // ce que la fenêtre surgissante ferait d'elle-même
        } else setGeometry(source().viewRect ? source().viewRect() : QRect());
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
        if (embedded_) embed(this, parentWidget());
        else if (view != geometry() && !view.isEmpty()) setGeometry(view);
        if (!view.contains(global)) {
            close();
            return;
        }
        held_ = false;
        if (const auto p = source().docPoint ? source().docPoint(global) : std::nullopt) {
            held_ = true;
            from_ = global;
            picked_(*p, mods);
        }
    }
    void dragTo(QPoint global, Qt::KeyboardModifiers mods)
    {
        if (held_ && dragged_) dragged_(global - from_, mods);
    }

protected:
    // Échap et un clic ailleurs arrêtent la prise, sans atteindre la boîte
    bool eventFilter(QObject* object, QEvent* e) override
    {
        if (embedded_ && isVisible() && object->isWidgetType() && object != this) {
            const bool escape = (e->type() == QEvent::KeyPress || e->type() == QEvent::ShortcutOverride) && static_cast<QKeyEvent*>(e)->key() == Qt::Key_Escape;
            if (escape && e->type() == QEvent::ShortcutOverride) {
                e->accept();
                return true;
            }
            if (escape || e->type() == QEvent::MouseButtonPress) {
                close();
                return true;
            }
        }
        return PickSurface::eventFilter(object, e);
    }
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
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (e->buttons() & Qt::LeftButton) dragTo(e->globalPosition().toPoint(), e->modifiers());
    }
    void mouseReleaseEvent(QMouseEvent*) override { held_ = false; }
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
    std::function<void(QPoint, Qt::KeyboardModifiers)> dragged_;
    QPoint from_;
    bool embedded_ = false, held_ = false;
};

QPointer<Overlay>& current()
{
    static QPointer<Overlay> o;
    return o;
}

class DialogOverlay : public PickSurface {
public:
    std::function<void(QPoint, QPoint)> menu; // clic droit
    std::function<void(QPoint, QPoint)> follow; // pipette qui suit le bouton tenu
    DialogOverlay(QWidget* dialog, Drag d, Pick picked)
        : PickSurface(dialog, (embedded() ? Qt::Window : Qt::ToolTip) | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint | Qt::WindowDoesNotAcceptFocus),
          drag_(std::move(d)), picked_(std::move(picked)), embedded_(embedded())
    {
        setObjectName(picked_ ? QStringLiteral("canvasPick") : QStringLiteral("canvasDrag"));
        if (picked_) startPipette(this);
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
        // Fille de la fenêtre de l'image, elle est déjà sous la boîte ; la boîte n'a sa fenêtre qu'une fois montrée
        if (embedded_) {
            if (parentWidget() && parentWidget()->window()->windowHandle()) embed(this, parentWidget());
        } else if (view != geometry()) setGeometry(view);
        // La boîte reste cliquable là où elle couvre la vue : la fenêtre n'a pas de forme sous elle
        // Ni sous celles d'où elle est ouverte (le Style de calque d'un sélecteur de couleurs) : on n'y prélève pas l'image cachée
        if (parentWidget()) {
            const auto box = [&](const QWidget* w) { return w->frameGeometry().translated(-view.topLeft()); };
            QRegion open(QRect(QPoint(0, 0), view.size())), shape = open - QRegion(box(parentWidget()->window()));
            for (const QWidget* w = parentWidget()->window(); w->parentWidget();) {
                w = w->parentWidget()->window();
                if (!qobject_cast<const QDialog*>(w)) continue;
                open -= QRegion(box(w));
                shape -= QRegion(box(w));
            }
            if (open.isEmpty()) { // un espace de travail en pleine fenêtre : rien de l'image ne se voit
                hide();
                return;
            }
            if (!embedded_ && shape != mask()) setMask(shape);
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
        if (follow) {
            held_ = true;
            moveAt(global);
            return;
        }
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
        if (follow) {
            if (const auto p = source().docPoint ? source().docPoint(global) : std::nullopt) follow(*p, global);
            return;
        }
        if (const auto p = at(global)) drag_.move(*p);
    }
    void releaseAt(QPoint global)
    {
        if (!held_) return;
        held_ = false;
        if (follow) return;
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
        } else if (e->button() == Qt::RightButton && menu && !panning_ && !held_) {
            const QPoint global = e->globalPosition().toPoint();
            if (const auto p = source().docPoint ? source().docPoint(global) : std::nullopt) menu(*p, global);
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
        // Le clic a pu donner le clavier à la fenêtre de l'image, bloquée : la boîte le reprend
        if (embedded_ && parentWidget()) parentWidget()->window()->activateWindow();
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
    bool held_ = false, panning_ = false, embedded_ = false;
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
    takeViewKeys(dialog);
    return o;
}

} // namespace

void takeViewKeys(QWidget* dialog)
{
    struct Keys : QObject {
        using QObject::QObject;
        bool eventFilter(QObject*, QEvent* e) override
        {
            return e->type() == QEvent::KeyPress && source().viewKey && source().viewKey(*static_cast<QKeyEvent*>(e));
        }
    };
    if (dialog->findChild<QObject*>(QStringLiteral("viewKeys"), Qt::FindDirectChildrenOnly)) return;
    auto* keys = new Keys(dialog);
    keys->setObjectName(QStringLiteral("viewKeys"));
    dialog->installEventFilter(keys);
}

void placeBeside(QWidget* dialog, QWidget* view)
{
    // Garder le centre de l'image accessible, même à la première ouverture.
    // Les champs cachés depuis la mise en place comptaient encore : la boîte s'ouvrait deux fois trop haute
    for (QWidget* w : dialog->findChildren<QWidget*>()) w->updateGeometry();
    dialog->adjustSize();
    dialog->resize(dialog->size().boundedTo(screenfit::room(dialog)));
    if (view && view->screen()) {
        const QRect screen = view->screen()->availableGeometry();
        const int right = view->window()->frameGeometry().right();
        dialog->move(std::max(screen.left(), std::min(right, screen.right()) - dialog->width() - 12),
                     std::clamp(view->mapToGlobal(QPoint()).y(), screen.top(), std::max(screen.top(), screen.bottom() - dialog->height() - 36)));
    }
}

QWidget* attachDrag(QWidget* dialog, Drag d) { return attach(dialog, std::move(d), {}); }

QWidget* attachPick(QWidget* dialog, Pick picked, std::function<void(QPoint, QPoint)> menu)
{
    QWidget* o = attach(dialog, {}, std::move(picked));
    if (o) static_cast<DialogOverlay*>(o)->menu = std::move(menu);
    return o;
}

QWidget* attachEyedropper(QWidget* dialog, std::function<void(QPoint, QPoint)> picked, std::function<void(QPoint, QPoint)> menu)
{
    QWidget* o = attachPick(dialog, [picked](QPoint p, Qt::KeyboardModifiers) { picked(p, {}); }, std::move(menu));
    if (o) static_cast<DialogOverlay*>(o)->follow = std::move(picked);
    return o;
}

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

void setPipette(QWidget* pick, const QCursor& own)
{
    pick->setProperty("pipette", own);
    showPipette(pick);
}

void setPlainCursor(QWidget* pick, const QCursor& cursor)
{
    pick->setProperty("pipette", QVariant());
    pick->setCursor(cursor);
}

void samplesImage(ColorPickerDialog& picker)
{
    if (source().colorPicker) source().colorPicker(picker);
}

int sampleSize() { return source().sampleSize ? std::max(1, source().sampleSize()) : 1; }

void start(QWidget* owner, Pick picked, std::function<void()> ended, std::function<void(QPoint, Qt::KeyboardModifiers)> dragged)
{
    stop();
    if (!source().viewRect || source().viewRect().isEmpty()) {
        if (ended) ended();
        return;
    }
    auto* o = new Overlay(owner, std::move(picked), std::move(ended), std::move(dragged));
    current() = o;
    o->show();
}

void stop()
{
    if (Overlay* o = current()) o->close();
    current() = nullptr;
}

void setEmbedded(bool on) { forcedEmbedded = on; }

bool active() { return current() && current()->isVisible(); } // fermée, elle disparaît un peu plus tard

void clickAt(QPoint global, Qt::KeyboardModifiers mods, QPoint dragged)
{
    Overlay* o = current();
    if (!o) return;
    o->pickAt(global, mods);
    if (dragged.isNull()) return;
    o->dragTo(global + dragged / 2, mods);
    o->dragTo(global + dragged, mods);
}

} // namespace imagepick

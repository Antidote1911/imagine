#include "documentarea.h"

#include "icons.h"

#include <QHash>
#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QScreen>
#include <QScopeGuard>
#include <QSet>
#include <QSizeGrip>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabBar>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>

namespace {
// Grands onglets : la hauteur d'une barre de titre (PhotoCraft, size.bar.tab_large)
const QString kLargeTabs = QStringLiteral("QTabBar::tab { padding: 9px 14px 9px 16px; }");

const QString kFrameStyle = QStringLiteral("#floatingDocument { border: %1; background: #191919; }#floatingTitle { background: #3a3a3a; }");

constexpr QPoint kCascadeStep(11, 24); // Toutes les fenêtres flottantes et Cascade (PhotoCraft #16892, #28370)
constexpr QPoint kFloatStep(32, 32);   // une fenêtre de plus (PhotoCraft, size.window.cascade)

// Une fenêtre flottante peut-elle être une fenêtre du système, posée où l'on veut ?
bool apart()
{
    static const bool can = !QGuiApplication::platformName().startsWith(QLatin1String("wayland"));
    return can;
}

// Un clic du milieu ferme l'onglet, aussi dans une fenêtre flottante (PhotoCraft #2570)
class DocumentTabBar : public QTabBar {
protected:
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::MiddleButton) return QTabBar::mousePressEvent(e);
        middle_ = tabAt(e->position().toPoint());
        e->accept();
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::MiddleButton) return QTabBar::mouseReleaseEvent(e);
        e->accept();
        if (const int tab = std::exchange(middle_, -1); tab >= 0 && tab == tabAt(e->position().toPoint())) emit tabCloseRequested(tab);
    }

private:
    int middle_ = -1; // l'onglet sous l'appui du milieu
};
class DocumentTabs : public QTabWidget {
public:
    DocumentTabs() { setTabBar(new DocumentTabBar); }
};

// Onglets des documents : faute de place, ceux de derrière raccourcissent leur titre et gardent leur bouton de fermeture ;
// l'actif garde le sien entier. Aux fenêtres flottantes, tous le gardent (PhotoCraft #27806)
class ShrinkingTabBar : public DocumentTabBar {
public:
    ShrinkingTabBar() { setElideMode(Qt::ElideRight); }

protected:
    QSize minimumTabSizeHint(int index) const override
    {
        const QSize whole = tabSizeHint(index);
        if (index == currentIndex()) return whole;
        return {std::min(whole.width(), kLeast), whole.height()};
    }

private:
    static constexpr int kLeast = 96;
};
class ShrinkingTabs : public QTabWidget {
public:
    ShrinkingTabs() { setTabBar(new ShrinkingTabBar); }
};

// Au bout d'une barre d'onglets trop étroite pour ses onglets : la liste de tous ses documents (PhotoCraft #27808)
class OverflowButton : public QToolButton {
public:
    OverflowButton(QTabWidget* tabs, std::function<void(QMenu*)> fill) : tabs_(tabs)
    {
        setObjectName(QStringLiteral("documentOverflow"));
        setIcon(icons::get(QStringLiteral("chevron-down")));
        setIconSize({12, 12});
        setAutoRaise(true);
        setFocusPolicy(Qt::NoFocus);
        setPopupMode(QToolButton::InstantPopup);
        setStyleSheet(QStringLiteral("QToolButton::menu-indicator { image: none; }"));
        setToolTip(DocumentArea::tr("Liste des documents"));
        auto* menu = new QMenu(this);
        menu->setObjectName(QStringLiteral("documentOverflowMenu"));
        setMenu(menu);
        connect(menu, &QMenu::aboutToShow, this, [menu, fill = std::move(fill)] {
            menu->clear();
            fill(menu);
        });
        hide();
        tabs->setCornerWidget(this, Qt::TopRightCorner);
        tabs->tabBar()->installEventFilter(this);
        tabs->installEventFilter(this);
    }
    QSize sizeHint() const override { return isHidden() ? QSize(0, 0) : QSize(22, 20); }
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    bool eventFilter(QObject*, QEvent* e) override
    {
        if (e->type() == QEvent::Paint || e->type() == QEvent::Resize || e->type() == QEvent::LayoutRequest || e->type() == QEvent::Show)
            if (overflows() == isHidden() && !std::exchange(waiting_, true)) QTimer::singleShot(0, this, [this] { fit(); });
        return false;
    }

private:
    bool overflows() const
    {
        const QTabBar* bar = tabs_->tabBar();
        int width = 0, shown = 0;
        for (int i = 0; i < bar->count(); ++i)
            if (bar->isTabVisible(i)) width += bar->tabRect(i).width(), ++shown;
        return shown > 1 && !bar->isHidden() && width > tabs_->width(); // la largeur sans ce bouton : il ne crée pas le débordement
    }
    void fit()
    {
        waiting_ = false;
        if (overflows() != isHidden()) return;
        setVisible(isHidden());
        QCoreApplication::postEvent(tabs_, new QEvent(QEvent::LayoutRequest)); // la barre lui laisse ou reprend sa place
    }
    QTabWidget* tabs_;
    bool waiting_ = false;
};
} // namespace

// Page d'onglet : accueille la vue du document quand elle est en onglet
class DocumentArea::Page : public QWidget {
public:
    explicit Page(QWidget* view) : view(view)
    {
        auto* l = new QVBoxLayout(this);
        l->setContentsMargins(0, 0, 0, 0);
        l->addWidget(view);
    }
    QPointer<QWidget> view;
};

// Fenêtre flottante : barre de titre (déplacement, fermeture), rangée d'onglets dès le deuxième document (PhotoCraft
// #19797), poignée de redimensionnement. Une fenêtre du système, qui sort de la fenêtre principale et reste devant elle
// (PhotoCraft, document_windows) ; dans la zone des documents là où un programme ne place pas ses fenêtres (Wayland), et
// le temps du plein écran
class DocumentArea::FloatFrame : public QFrame {
public:
    explicit FloatFrame(DocumentArea* area) : QFrame(area), area(area)
    {
        setObjectName(QStringLiteral("floatingDocument"));
        setAttribute(Qt::WA_ShowWithoutActivating); // plusieurs s'ouvrent à la suite : seule l'active prend le clavier
        setAcceptDrops(true);
        setWindowFlags(kind());
        setAttribute(Qt::WA_X11NetWmWindowTypeDialog); // KDE cache les fenêtres d'outils quand une autre application est devant
        setFrameShape(QFrame::Box);
        setStyleSheet(kFrameStyle.arg(QStringLiteral("1px solid #1e1e1e")));
        auto* l = new QVBoxLayout(this);
        l->setContentsMargins(1, 1, 1, 1);
        l->setSpacing(0);
        bar = new QWidget;
        bar->setObjectName(QStringLiteral("floatingTitle"));
        bar->setAttribute(Qt::WA_StyledBackground);
        bar->setFixedHeight(24);
        auto* bl = new QHBoxLayout(bar);
        bl->setContentsMargins(8, 0, 2, 0);
        title = new QLabel;
        bl->addWidget(title, 1);
        close = new QToolButton;
        close->setObjectName(QStringLiteral("floatingClose"));
        close->setIcon(icons::get(QStringLiteral("x")));
        close->setIconSize({12, 12});
        close->setAutoRaise(true);
        close->setToolTip(tr("Fermer"));
        bl->addWidget(close);
        l->addWidget(bar);
        pane = new DocumentTabs;
        pane->setObjectName(QStringLiteral("floatingTabs"));
        pane->setDocumentMode(true);
        pane->setTabsClosable(true);
        pane->setMovable(true);
        pane->setTabBarAutoHide(true);
        area->addOverflow(pane);
        if (area->largeTabs_) pane->tabBar()->setStyleSheet(kLargeTabs);
        l->addWidget(pane, 1);
        grip = new QSizeGrip(this);
        auto* gl = new QHBoxLayout;
        gl->setContentsMargins(0, 0, 0, 0);
        gl->addStretch();
        gl->addWidget(grip);
        l->addLayout(gl);
        bar->installEventFilter(this);
        title->installEventFilter(this);
        setMinimumSize(160, 120);
    }
    bool eventFilter(QObject*, QEvent* e) override
    {
        // Déplacement par la barre de titre
        if (e->type() == QEvent::MouseButtonPress) {
            auto* m = static_cast<QMouseEvent*>(e);
            if (m->button() != Qt::LeftButton) return false;
            grab = m->globalPosition().toPoint() - pos();
            start = pos();
            dragging = true;
            lift();
            return false;
        }
        if (e->type() == QEvent::MouseMove && dragging) {
            const QPoint at = static_cast<QMouseEvent*>(e)->globalPosition().toPoint();
            place(at - grab);
            area->showDropMark(area->dockSlot(at, this, static_cast<QMouseEvent*>(e)->modifiers() & Qt::ControlModifier));
            return true;
        }
        if (e->type() == QEvent::MouseButtonRelease && std::exchange(dragging, false)) {
            // Lâchée sur une barre d'onglets, selon la préférence, ou sur une autre fenêtre flottante, elle s'y joint
            // (PhotoCraft #16415) ; un simple clic ne joint rien
            area->showDropMark({});
            const QPoint at = static_cast<QMouseEvent*>(e)->globalPosition().toPoint();
            if (const Slot slot = area->dockSlot(at, this, static_cast<QMouseEvent*>(e)->modifiers() & Qt::ControlModifier); pos() != start && slot.bar) area->dropFrame(this, slot);
        }
        return false;
    }
    // La fenêtre principale d'abord : ses touches, et ce qu'on y dépose, valent aussi ici
    bool event(QEvent* e) override
    {
        QWidget* main = area->window();
        switch (e->type()) {
        case QEvent::KeyPress:
        case QEvent::KeyRelease:
            if (!isWindow()) break;
            QFrame::event(e);
            return e->isAccepted() || QCoreApplication::sendEvent(main, e);
        case QEvent::DragEnter:
        case QEvent::DragMove:
        case QEvent::Drop: {
            if (!isWindow()) break;
            auto* d = static_cast<QDropEvent*>(e);
            const QPointF at = main->mapFromGlobal(mapToGlobal(d->position()));
            const auto pass = [&](QDropEvent&& there) {
                there.setAccepted(false);
                static_cast<QObject*>(main)->event(&there); // Qt enverrait un glisser à celle qu'il survole : ici, de nouveau
                d->setDropAction(there.dropAction());
                d->setAccepted(there.isAccepted());
            };
            if (e->type() == QEvent::DragEnter) pass(QDragEnterEvent(at.toPoint(), d->possibleActions(), d->mimeData(), d->buttons(), d->modifiers()));
            else if (e->type() == QEvent::DragMove) pass(QDragMoveEvent(at.toPoint(), d->possibleActions(), d->mimeData(), d->buttons(), d->modifiers()));
            else pass(QDropEvent(at, d->possibleActions(), d->mimeData(), d->buttons(), d->modifiers()));
            return true;
        }
        case QEvent::DragLeave:
            if (isWindow()) area->showDropMark({});
            break;
        case QEvent::WindowActivate: // par le système : ce document devient l'actif. Une réponse à une demande d'Imagine n'y change rien
            if (isWindow() && isVisible() && view() && area->moved_.hasExpired(500) && area->indexOf(view()) != area->tabs_->currentIndex()) area->activate(view());
            break;
        case QEvent::Close: // Alt + F4 : son document seulement
            if (isWindow() && e->spontaneous()) {
                e->ignore();
                emit area->closeRequested(area->indexOf(view()));
                return true;
            }
            break;
        default: break;
        }
        return QFrame::event(e);
    }
    // Qt::Tool : les raccourcis de la fenêtre principale y répondent aussi
    static Qt::WindowFlags kind() { return apart() ? Qt::Tool | Qt::FramelessWindowHint : Qt::SubWindow; }
    // Sa place, vue de la zone des documents
    QRect place() const { return isWindow() ? geometry().translated(-area->mapToGlobal(QPoint())) : geometry(); }
    void setPlace(const QRect& r) { setGeometry(isWindow() ? r.translated(area->mapToGlobal(QPoint())) : r); }
    void reveal() // une fenêtre du système attend la principale (showEvent)
    {
        area->moved_.start();
        if (!isWindow() || area->isVisible()) show();
    }
    void lift() // devant les autres ; le document actif prend le clavier s'il est déjà à Imagine
    {
        raise();
        area->top(this);
        const bool active = area->indexOf(view()) == area->tabs_->currentIndex();
        if (isWindow() && isVisible() && active && area->holdsKeyboard()) activateWindow();
    }
    void place(QPoint p) // sa barre de titre reste à portée : dans la zone des documents, ou sur un écran
    {
        if (isWindow()) {
            const QScreen* on = QGuiApplication::screenAt(p + grab);
            if (!on) on = screen();
            const QRect r = on->availableGeometry();
            p.setX(std::clamp(p.x(), std::min(r.left() - width() + 60, r.right() - 60), r.right() - 60));
            p.setY(std::clamp(p.y(), r.top(), std::max(r.top(), r.bottom() - bar->height())));
            return move(p);
        }
        const QRect r = area->rect();
        p.setX(std::clamp(p.x(), std::min(r.left() - width() + 60, r.right() - 60), r.right() - 60));
        p.setY(std::clamp(p.y(), r.top(), std::max(r.top(), r.bottom() - bar->height())));
        move(p);
    }
    QWidget* view() const { return pane->currentWidget(); }
    std::vector<QWidget*> views() const
    {
        std::vector<QWidget*> out;
        for (int i = 0; i < pane->count(); ++i) out.push_back(pane->widget(i));
        return out;
    }
    void sync() // le titre de la vue montrée, et la hauteur selon la rangée d'onglets
    {
        title->setText(pane->tabToolTip(pane->currentIndex()));
        setToolTip(pane->tabToolTip(pane->currentIndex()));
        setWindowTitle(title->text()); // la liste des fenêtres du système (PhotoCraft #24803)
        fitRow();
    }
    // La fenêtre s'agrandit de sa rangée d'onglets et rétrécit quand elle part : l'image garde sa place (PhotoCraft
    // #20664, fit_tab_row). Jamais sous sa hauteur minimale ; ce que celle-ci retient quand la rangée change seulement de
    // hauteur (Grands onglets) est rendu au retour (#26017).
    void fitRow()
    {
        if (alone) return; // à la sortie du plein écran
        const int row = pane->count() > 1 ? pane->tabBar()->sizeHint().height() : 0;
        if (height() != left) owed = 0;
        if (row == fitted) return;
        const bool resized = fitted > 0 && row > 0;
        if (!resized) owed = 0;
        int grow = row - fitted;
        if (grow > 0) {
            const int repaid = std::min(owed, grow);
            owed -= repaid;
            grow -= repaid;
        }
        const int wanted = height() + grow, placed = std::max(wanted, minimumHeight());
        if (resized) owed += placed - wanted;
        fitted = row;
        resize(width(), placed);
        left = height();
    }
    // Plein écran : la vue seule, sur toute la zone ; puis la fenêtre telle qu'elle était
    void fill(bool on, QSize area)
    {
        if (on != alone) {
            if (on) kept = geometry(), least = minimumSize();
            alone = on;
            if (apart()) setWindowFlags(on ? Qt::Widget : kind()); // le plein écran la prend dans la zone, puis elle en ressort
            bar->setVisible(!on);
            grip->setVisible(!on);
            setFrameShape(on ? QFrame::NoFrame : QFrame::Box);
            layout()->setContentsMargins(on ? QMargins() : QMargins(1, 1, 1, 1));
            setStyleSheet(on ? kFrameStyle.arg(QStringLiteral("none")) : kFrameStyle.arg(QStringLiteral("1px solid #1e1e1e")));
            pane->setTabBarAutoHide(!on);
            if (on) pane->tabBar()->hide();
            setMinimumSize(on ? QSize(0, 0) : least);
            if (!on) {
                setGeometry(kept);
                fitRow(); // des documents ont pu s'ouvrir ou se fermer entre-temps
            }
        }
        if (on) setGeometry(QRect(QPoint(), area));
    }
    QSize chrome() const // sans la rangée d'onglets
    {
        ensurePolished(); // le trait vient de la feuille de style
        const QMargins m = layout()->contentsMargins();
        return size() - contentsRect().size() + QSize(m.left() + m.right(), m.top() + m.bottom() + bar->height() + grip->sizeHint().height());
    }
    // Sa taille, ou celle d'avant Mosaïque tant qu'elle garde celle que Mosaïque lui a donnée
    QSize sizeBeforeTile() const { return tiled.isValid() && size() == tiled ? before : size(); }
    DocumentArea* area;
    QWidget* bar = nullptr;
    QLabel* title = nullptr;
    QToolButton* close = nullptr;
    QTabWidget* pane = nullptr;
    QSizeGrip* grip = nullptr;
    QPoint grab, start;
    bool dragging = false;
    QSize before, tiled;
    int fitted = 0, owed = 0, left = 0;
    bool alone = false;
    QRect kept;
    QSize least;
};

DocumentArea::DocumentArea(QWidget* parent) : QWidget(parent)
{
    tabs_ = new ShrinkingTabs;
    tabs_->setObjectName(QStringLiteral("documentTabs"));
    tabs_->setDocumentMode(true);
    tabs_->setTabsClosable(true);
    tabs_->setMovable(true);
    addOverflow(tabs_);
    welcome_ = new QLabel(tr("Créez un document (Ctrl+N), ouvrez une image (Ctrl+O)\nou déposez un fichier dans la fenêtre."));
    welcome_->setAlignment(Qt::AlignCenter);
    welcome_->setEnabled(false);
    tiles_ = new QWidget;
    tiles_->setObjectName(QStringLiteral("documentTiles"));
    auto* tl = new QVBoxLayout(tiles_);
    tl->setContentsMargins(0, 0, 0, 0);
    stack_ = new QStackedWidget;
    stack_->addWidget(welcome_);
    stack_->addWidget(tabs_);
    stack_->addWidget(tiles_);
    auto* l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(stack_);
    connect(tabs_, &QTabWidget::currentChanged, this, [this](int index) {
        // Le document actif se montre là où il est : dans son cadre, ou sa fenêtre flottante au premier plan
        QWidget* view = documentAt(index);
        moved_.start();
        if (!view || rebuilding_) return;
        noteUsed(view);
        for (QTabWidget* pane : panes_)
            if (pane->indexOf(view) >= 0) pane->setCurrentWidget(view);
        if (FloatFrame* f = frameOf(view)) {
            f->pane->setCurrentWidget(view);
            f->lift();
        }
        putAwayFrames();
        showBehindFloat();
    });
    connect(tabs_, &QTabWidget::tabCloseRequested, this, &DocumentArea::closeRequested);
    qApp->installEventFilter(this); // un clic dans une vue la rend active
    showCurrent();
}

// Les documents de cette barre, dans l'ordre des onglets : le nom seul, ou le titre entier quand deux vues du même document
// y sont côte à côte ; le document montré est coché
void DocumentArea::addOverflow(QTabWidget* tabs)
{
    new OverflowButton(tabs, [this, tabs](QMenu* menu) {
        QHash<const void*, int> views;
        const auto keyOf = [this](const QWidget* view) { return documentOf ? documentOf(view) : static_cast<const void*>(view); };
        for (int i = 0; i < tabs->count(); ++i)
            if (const QWidget* view = viewOfTab(tabs->tabBar(), i); view && tabs->isTabVisible(i)) ++views[keyOf(view)];
        for (int i = 0; i < tabs->count(); ++i) {
            QWidget* view = viewOfTab(tabs->tabBar(), i);
            if (!view || !tabs->isTabVisible(i)) continue;
            QString text = views.value(keyOf(view)) > 1 || !nameOf ? tabs->tabToolTip(i) : nameOf(view);
            text.replace(QLatin1Char('&'), QLatin1String("&&"));
            auto* action = menu->addAction(text, this, [this, view = QPointer<QWidget>(view)] {
                if (!view || indexOf(view) < 0) return;
                for (QTabWidget* pane : panes_)
                    if (pane->indexOf(view) >= 0) pane->setCurrentWidget(view);
                activate(view);
                view->setFocus();
            });
            action->setCheckable(true);
            action->setChecked(i == tabs->currentIndex());
        }
    });
}

void DocumentArea::setLargeTabs(bool on)
{
    if (std::exchange(largeTabs_, on) == on) return;
    tabs_->tabBar()->setStyleSheet(on ? kLargeTabs : QString());
    for (auto* p : panes_) p->tabBar()->setStyleSheet(on ? kLargeTabs : QString());
    for (const QPointer<FloatFrame>& f : floats_) {
        f->pane->tabBar()->setStyleSheet(on ? kLargeTabs : QString());
        f->fitRow();
    }
}

QWidget* DocumentArea::documentAt(int index) const
{
    auto* page = static_cast<Page*>(tabs_->widget(index));
    return page ? page->view.data() : nullptr;
}

int DocumentArea::indexOf(const QWidget* view) const
{
    if (!view) return -1;
    for (int i = 0; i < tabs_->count(); ++i)
        if (documentAt(i) == view) return i;
    return -1;
}

int DocumentArea::count() const
{
    return tabs_->count();
}

int DocumentArea::frameCount() const
{
    return static_cast<int>(panes_.size());
}

bool DocumentArea::isFloating(const QWidget* view) const
{
    return frameOf(view) != nullptr;
}

QWidget* DocumentArea::floatingFrame(const QWidget* view) const
{
    return putAway_ ? nullptr : frameOf(view);
}

DocumentArea::FloatFrame* DocumentArea::frameOf(const QWidget* view) const
{
    if (view)
        for (const QPointer<FloatFrame>& f : floats_)
            if (f->pane->indexOf(const_cast<QWidget*>(view)) >= 0) return f;
    return nullptr;
}

int DocumentArea::floatingCount() const
{
    int n = 0;
    for (const QPointer<FloatFrame>& f : floats_) n += f->pane->count();
    return n;
}

QWidget* DocumentArea::viewOfTab(const QTabBar* bar, int index) const
{
    if (!bar || index < 0) return nullptr;
    if (bar == tabs_->tabBar()) return documentAt(index);
    for (QTabWidget* pane : panes_)
        if (bar == pane->tabBar()) return pane->widget(index);
    for (const QPointer<FloatFrame>& f : floats_)
        if (bar == f->pane->tabBar()) return f->pane->widget(index);
    return nullptr;
}

void DocumentArea::addDocument(QWidget* view, const QWidget* after, bool floating)
{
    auto* current = const_cast<QWidget*>(after ? after : documentAt(tabs_->currentIndex()));
    const int index = tabs_->insertTab(after ? indexOf(after) + 1 : tabs_->count(), new Page(view), QString());
    restoreFrames(); // showCurrent les range de nouveau
    if (floating) {
        FloatFrame* f = newFrame(view);
        showFrame(f, nextPlace(imageFrameSize(viewSize ? viewSize(view).image : QSizeF(), documentsRect().size())));
    } else {
        // Le nouveau document rejoint la fenêtre flottante (PhotoCraft #19797) ou le cadre du document actif, le premier
        // cadre de la mosaïque sinon
        FloatFrame* window = frameOf(current);
        QTabWidget* target = window ? window->pane : panes_.empty() ? nullptr : panes_.front();
        if (!window)
            for (QTabWidget* pane : panes_)
                if (current && pane->indexOf(current) >= 0) target = pane;
        if (target) target->insertTab(after ? target->indexOf(current) + 1 : target->count(), view, QString());
        if (window) {
            tabs_->setTabVisible(index, false);
            window->pane->setCurrentWidget(view);
            window->sync();
        }
    }
    tabs_->setCurrentIndex(index);
    showCurrent();
}

void DocumentArea::removeDocument(int index)
{
    auto* page = static_cast<Page*>(tabs_->widget(index));
    if (!page) return;
    QWidget* view = page->view;
    const bool active = index == tabs_->currentIndex();
    const FloatFrame* window = frameOf(view);
    detach(view);
    const bool emptyPane = std::ranges::any_of(panes_, [](const QTabWidget* pane) { return pane->count() == 0; });
    // Une fenêtre à onglets reste au premier plan : le document qu'elle montre alors devient actif (PhotoCraft #16893)
    if (active && window && window->pane->count() > 0) tabs_->setCurrentIndex(indexOf(window->view()));
    // De simples onglets : le document utilisé juste avant ; les cadres et les fenêtres montrent leur onglet voisin
    else if (active && !window && panes_.empty())
        if (const int last = indexOf(lastUsed(view)); last >= 0) tabs_->setCurrentIndex(last);
    tabs_->removeTab(index);
    if (view) {
        view->hide();
        view->setParent(nullptr);
        // La vue sort aussitôt des documents de la fenêtre. La page reste son propriétaire
        // jusqu'à la suppression différée, même si la fenêtre est détruite avant le prochain
        // tour de boucle. La vue ne doit jamais survivre aux outils de cette fenêtre.
        connect(page, &QObject::destroyed, view, [view] { delete view; });
    }
    page->deleteLater();
    // Les onglets restants peuvent tous être masqués (fenêtres flottantes) : la barre ne choisit alors aucun document
    if (tabs_->currentIndex() < 0 && tabs_->count() > 0) tabs_->setCurrentIndex(std::min(index, tabs_->count() - 1));
    if (emptyPane) { // les autres cadres prennent la place, sans changer de documents (PhotoCraft #28409)
        customTiles_ = true;
        dropEmptyPanes();
    }
    showCurrent();
}

std::vector<DocumentArea::Foot> DocumentArea::feet() const
{
    std::vector<Foot> out;
    if (rebuilding_) return out; // ils vont disparaître
    for (QTabWidget* pane : panes_) out.push_back({pane->parentWidget()->findChild<QWidget*>(QStringLiteral("documentFoot"), Qt::FindDirectChildrenOnly), pane->currentWidget()});
    return out;
}

void DocumentArea::noteUsed(QWidget* view)
{
    if (visits_ > 0 || !view) return;
    used_.removeAll(view);
    used_.removeAll(nullptr);
    used_.append(view);
}

QWidget* DocumentArea::lastUsed(const QWidget* except) const
{
    for (auto it = used_.crbegin(); it != used_.crend(); ++it)
        if (*it && *it != except && indexOf(*it) >= 0) return *it;
    return nullptr;
}

DocumentArea::Visit::Visit(DocumentArea* area) : area_(area), from_(area->documentAt(area->tabs_->currentIndex())) { ++area->visits_; }

DocumentArea::Visit::~Visit()
{
    if (!area_ || --area_->visits_ > 0) return;
    QWidget* back = from_ && area_->indexOf(from_) >= 0 ? from_.data() : area_->lastUsed();
    if (const int at = area_->indexOf(back); back && at >= 0) area_->tabs_->setCurrentIndex(at);
    area_->noteUsed(area_->documentAt(area_->tabs_->currentIndex()));
}

void DocumentArea::dropEmptyPanes()
{
    emit panesAboutToGo();
    for (QTabWidget* pane : std::vector(panes_)) {
        if (pane->count() > 0) continue;
        std::erase(panes_, pane);
        QWidget* gone = pane->parentWidget(); // le cadre et son pied
        // Un séparateur qui ne sépare plus rien s'en va avec lui
        while (auto* s = qobject_cast<QSplitter*>(gone->parentWidget())) {
            if (s->count() > 1) break;
            gone = s;
        }
        gone->hide();
        gone->setParent(nullptr);
        gone->deleteLater();
    }
    if (panes_.size() > 1) return void(emit panesChanged());
    // Un seul cadre : de simples onglets, dans son ordre
    int to = 0;
    for (QTabWidget* pane : panes_)
        for (int i = 0; i < pane->count(); ++i)
            if (const int from = indexOf(pane->widget(i)); from >= 0) {
                if (from != to) tabs_->tabBar()->moveTab(from, to);
                ++to;
            }
    layout_ = Layout::Tabs;
    buildTiles();
}

DocumentArea::Slot DocumentArea::slotAt(QPoint global, const QWidget* except) const
{
    const auto in = [global](QTabWidget* t) -> Slot {
        const QTabBar* bar = t->tabBar();
        // Toute la largeur du cadre, à la hauteur de sa barre
        const int height = bar->isVisible() && bar->height() > 0 ? bar->height() : 30;
        if (!QRect(0, 0, t->width(), height).contains(t->mapFromGlobal(global))) return {};
        const QPoint p(bar->mapFromGlobal(global).x(), bar->height() / 2);
        const int i = bar->tabAt(p);
        return {t, i < 0 ? t->count() : i + (p.x() > bar->tabRect(i).center().x())};
    };
    // La fenêtre flottante sous le pointeur, la plus haute d'abord : elle couvre les barres de dessous
    if (FloatFrame* f = frameUnder(global, except)) {
        if (f->mapFromGlobal(global).y() <= f->bar->geometry().bottom()) return {f->pane, f->pane->count()};
        return f->pane->count() > 1 ? in(f->pane) : Slot{};
    }
    if (panes_.empty()) return tabs_->count() > 0 ? in(tabs_) : Slot{};
    for (QTabWidget* pane : panes_)
        if (const Slot s = in(pane); s.bar) return s;
    return {};
}

// Dans les onglets ancrés, la fenêtre va à leur fin ; sur une autre fenêtre flottante, à la place du pointeur
DocumentArea::Slot DocumentArea::dockSlot(QPoint global, const FloatFrame* moved, bool reversed) const
{
    Slot slot = slotAt(global, moved);
    if (!slot.bar) return {};
    for (const QPointer<FloatFrame>& f : floats_)
        if (f->pane == slot.bar) return slot;
    if (docking_ == reversed) return {};
    slot.index = slot.bar->count();
    return slot;
}

void DocumentArea::detach(QWidget* view)
{
    const bool kept = std::exchange(rebuilding_, true);
    for (QTabWidget* pane : panes_)
        if (const int i = pane->indexOf(view); i >= 0) pane->removeTab(i);
    if (FloatFrame* f = frameOf(view)) {
        f->pane->removeTab(f->pane->indexOf(view));
        if (f->pane->count() > 0) {
            f->sync();
        } else {
            f->hide();
            f->deleteLater();
            std::erase(stacked_, f);
            std::erase_if(floats_, [f](const QPointer<FloatFrame>& p) { return p.data() == f; });
        }
    }
    rebuilding_ = kept;
}

void DocumentArea::insertAt(Slot slot, const std::vector<QWidget*>& views)
{
    if (slot.bar == tabs_) {
        for (QWidget* view : views) {
            detach(view);
            dock(view);
            const int from = indexOf(view), to = std::clamp(slot.index - (slot.index > from), 0, tabs_->count() - 1);
            tabs_->tabBar()->moveTab(from, to);
            slot.index = to + 1;
        }
        return;
    }
    const bool kept = std::exchange(rebuilding_, true);
    const bool tile = std::ranges::find(panes_, slot.bar) != panes_.end();
    customTiles_ = !panes_.empty();
    for (QWidget* view : views) {
        if (const int i = slot.bar->indexOf(view); i >= 0 && i < slot.index) --slot.index;
        detach(view);
        const int from = indexOf(view), t = slot.bar->insertTab(slot.index++, view, tabs_->tabText(from));
        slot.bar->setTabToolTip(t, tabs_->tabToolTip(from));
        tabs_->setTabVisible(from, tile);
    }
    rebuilding_ = kept;
    if (!panes_.empty()) dropEmptyPanes();
}

void DocumentArea::settle(QWidget* view)
{
    tabs_->setCurrentIndex(indexOf(view));
    const bool kept = std::exchange(rebuilding_, true);
    for (QTabWidget* pane : panes_)
        if (pane->indexOf(view) >= 0) pane->setCurrentWidget(view);
    if (FloatFrame* f = frameOf(view)) {
        f->pane->setCurrentWidget(view);
        f->sync();
    }
    rebuilding_ = kept;
    activate(view);
    showCurrent();
    view->setFocus();
    emit documentMoved();
}

void DocumentArea::dropFrame(FloatFrame* f, const Slot& slot)
{
    QWidget* shown = f->view();
    // Un document qui a déjà une vue dans cette barre garde sa place : les deux vues restent côte à côte (PhotoCraft #26018)
    std::vector<QWidget*> last;
    const bool docked = std::ranges::none_of(floats_, [&](const QPointer<FloatFrame>& p) { return p->pane == slot.bar; });
    for (QWidget* view : f->views()) {
        int twin = -1;
        for (int i = 0; docked && documentOf && i < slot.bar->count(); ++i) {
            const QWidget* other = slot.bar == tabs_ ? documentAt(i) : slot.bar->widget(i);
            if (other && other != view && frameOf(other) != f && !(slot.bar == tabs_ && isFloating(other)) && documentOf(other) == documentOf(view)) twin = i;
        }
        if (twin < 0) last.push_back(view);
        else insertAt({slot.bar, twin + 1}, {view});
    }
    if (!last.empty()) insertAt(docked ? Slot{slot.bar, slot.bar->count()} : slot, last);
    settle(shown);
}

void DocumentArea::dropDocument(QWidget* view, QPoint global)
{
    if (indexOf(view) < 0) return;
    if (const Slot slot = slotAt(global); slot.bar) {
        insertAt(slot, {view});
    } else if (const FloatFrame* alone = frameOf(view); !alone || alone->pane->count() > 1) {
        customTiles_ = !panes_.empty(); // les autres documents restent dans leurs cadres
        FloatFrame* f = newFrame(view);
        showFrame(f, QRect(QPoint(), floatSize(f)));
        // Le pointeur tient la barre de titre
        f->grab = {};
        f->place((f->isWindow() ? global : mapFromGlobal(global)) - QPoint(std::min(60, f->width() / 2), f->bar->height() / 2));
        // La barre d'onglets revient à son premier onglet (PhotoCraft)
        behind_ = nullptr;
        for (int i = tabs_->count() - 1; i >= 0; --i)
            if (!isFloating(documentAt(i))) behind_ = documentAt(i);
        if (!panes_.empty()) dropEmptyPanes();
    }
    settle(view);
}

void DocumentArea::placeDocuments(const Slot& slot, const std::vector<QWidget*>& views)
{
    if (!slot.bar || views.empty()) return;
    insertAt(slot, views);
    settle(views.back());
}

void DocumentArea::showDropMark(const Slot& slot)
{
    if (!slot.bar) {
        if (mark_) mark_->hide();
        return;
    }
    if (!mark_) {
        mark_ = new QWidget(this);
        mark_->setObjectName(QStringLiteral("tabDropMark"));
        mark_->setAttribute(Qt::WA_TransparentForMouseEvents);
        mark_->setStyleSheet(QStringLiteral("background: #3b8eea;"));
    }
    const QTabBar* bar = slot.bar->tabBar();
    QWidget* const over = slot.bar->window() == window() ? this : slot.bar->window(); // dans la fenêtre qui le reçoit
    if (mark_->parentWidget() != over) mark_->setParent(over);
    for (const QPointer<FloatFrame>& f : floats_)
        if (slot.bar == f->pane && f->pane->count() < 2) { // sans rangée d'onglets : le bas de sa barre de titre
            const QRect r = f->bar->geometry();
            mark_->setGeometry(QRect((over == this ? f->pos() : QPoint()) + r.bottomLeft() - QPoint(0, 2), QSize(r.width(), 3)));
            mark_->show();
            mark_->raise();
            return;
        }
    int last = -1; // l'onglet visible avant la place
    for (int i = 0; i < std::min(slot.index, bar->count()); ++i)
        if (bar->isTabVisible(i)) last = i;
    const QPoint at = slot.bar->mapTo(over, QPoint(0, 0)) + QPoint(last < 0 ? 0 : bar->tabRect(last).right() - 1, 0);
    mark_->setGeometry(QRect(at, QSize(3, bar->isVisible() && bar->height() > 0 ? bar->height() : 30)));
    mark_->show();
    mark_->raise();
}

void DocumentArea::endTabDrag()
{
    drag_ = {};
    showDropMark({});
    if (ghost_) ghost_->hide();
}

bool DocumentArea::tabDragEvent(QObject* watched, QEvent* event)
{
    const auto type = event->type();
    if (type == QEvent::MouseButtonPress) {
        if (drag_.view) endTabDrag();
        const auto* m = static_cast<QMouseEvent*>(event);
        auto* bar = qobject_cast<QTabBar*>(watched);
        if (!bar || m->button() != Qt::LeftButton) return false;
        if (QWidget* view = viewOfTab(bar, bar->tabAt(m->position().toPoint()))) drag_ = {bar, view, m->globalPosition().toPoint(), m->position().toPoint()};
        return false;
    }
    if (!drag_.view) return false;
    if (drag_.torn && (type == QEvent::ShortcutOverride || type == QEvent::KeyPress) && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        event->accept(); // Échap : l'onglet reste où il était
        if (type == QEvent::KeyPress) endTabDrag();
        return true;
    }
    if (type == QEvent::MouseMove && (drag_.torn || watched == drag_.bar)) {
        const auto* m = static_cast<QMouseEvent*>(event);
        const QPoint at = m->globalPosition().toPoint();
        if (!(m->buttons() & Qt::LeftButton)) { // le relâchement s'est perdu
            endTabDrag();
            return false;
        }
        if (!drag_.torn) {
            // Dans la barre, l'onglet change de rang ; il en sort à 20 pixels au-dessus ou au-dessous, ou sur une autre
            const int y = drag_.bar->mapFromGlobal(at).y();
            const QTabWidget* other = slotAt(at).bar;
            if (y > -20 && y < drag_.bar->height() + 20 && (!other || other == drag_.bar->parentWidget())) return false;
            const QPointer<QTabBar> bar = drag_.bar;
            const TabDrag kept = std::exchange(drag_, {});
            QMouseEvent done(QEvent::MouseButtonRelease, kept.inBar, kept.press, Qt::LeftButton, Qt::NoButton, m->modifiers());
            QCoreApplication::sendEvent(bar, &done); // la barre finit son propre glisser
            drag_ = kept;
            if (!drag_.view || !drag_.bar) return false;
            drag_.torn = true;
            if (!ghost_) {
                ghost_ = new QLabel(window(), apart() ? Qt::ToolTip : Qt::Widget); // il suit le pointeur hors de la fenêtre
                ghost_->setObjectName(QStringLiteral("documentTabGhost"));
                ghost_->setAttribute(Qt::WA_TransparentForMouseEvents);
                ghost_->setStyleSheet(QStringLiteral("background: #3a3a3a; border: 1px solid #1e1e1e; padding: 4px 10px;"));
            }
            ghost_->setText(tabs_->tabToolTip(indexOf(drag_.view)));
            ghost_->adjustSize();
        }
        ghost_->move((ghost_->isWindow() ? at : window()->mapFromGlobal(at)) + QPoint(12, 6));
        ghost_->show();
        ghost_->raise();
        showDropMark(slotAt(at));
        return true;
    }
    if (type == QEvent::MouseButtonRelease && static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton) {
        const TabDrag held = drag_;
        endTabDrag();
        if (!held.torn) return false;
        if (held.view) dropDocument(held.view, static_cast<QMouseEvent*>(event)->globalPosition().toPoint());
        return true;
    }
    return false;
}

void DocumentArea::setTitle(QWidget* view, const QString& title)
{
    const QString& toolTip = title; // le titre tel quel ; dans l'onglet, une esperluette soulignerait le caractère suivant
    const QString label = QString(title).replace(QLatin1Char('&'), QLatin1String("&&"));
    const int i = indexOf(view);
    if (i < 0) return;
    tabs_->setTabText(i, label);
    tabs_->setTabToolTip(i, toolTip);
    for (QTabWidget* pane : panes_)
        if (const int k = pane->indexOf(view); k >= 0) {
            pane->setTabText(k, label);
            pane->setTabToolTip(k, toolTip);
        }
    for (const QPointer<FloatFrame>& f : floats_)
        if (const int k = f->pane->indexOf(view); k >= 0) {
            f->pane->setTabText(k, label);
            f->pane->setTabToolTip(k, toolTip);
            f->sync();
        }
}

int DocumentArea::frames(Layout layout)
{
    switch (layout) {
    case Layout::TwoUpHorizontal:
    case Layout::TwoUpVertical: return 2;
    case Layout::ThreeUpHorizontal:
    case Layout::ThreeUpVertical:
    case Layout::ThreeUpStacked: return 3;
    case Layout::FourUp: return 4;
    case Layout::SixUp: return 6;
    default: return 0;
    }
}

void DocumentArea::dock(QWidget* view)
{
    for (int i = 0; i < tabs_->count(); ++i) {
        auto* page = static_cast<Page*>(tabs_->widget(i));
        if (page->view != view) continue;
        page->layout()->addWidget(view);
        view->show();
        tabs_->setTabVisible(i, true);
    }
}

std::vector<QWidget*> DocumentArea::tiledDocuments() const
{
    std::vector<QWidget*> out;
    QWidget* current = documentAt(tabs_->currentIndex());
    if (current && !isFloating(current)) out.push_back(current);
    for (int i = 0; i < tabs_->count(); ++i)
        if (QWidget* v = documentAt(i); v && v != current && !isFloating(v)) out.push_back(v);
    return out;
}

std::vector<QTabWidget*> DocumentArea::readingOrder() const
{
    if (customized() || (layout_ != Layout::FourUp && layout_ != Layout::SixUp) || panes_.size() < 2) return panes_;
    const size_t perRow = panes_.size() / 2; // grilles construites rangée par rangée
    std::vector<QTabWidget*> out;
    for (size_t c = 0; c < perRow; ++c) {
        out.push_back(panes_[c]);
        out.push_back(panes_[perRow + c]);
    }
    return out;
}

std::vector<DocumentArea::Group> DocumentArea::currentGroups(bool stored) const
{
    std::vector<Group> out;
    QWidget* active = documentAt(tabs_->currentIndex());
    if (panes_.empty()) { // la barre d'onglets est un cadre
        Group g;
        for (int i = 0; i < tabs_->count(); ++i)
            if (QWidget* v = documentAt(i); v && !isFloating(v)) g.docs.push_back(v);
        if (!g.docs.empty()) {
            g.shown = std::ranges::find(g.docs, active) != g.docs.end() ? active : g.docs.back();
            out.push_back(g);
        }
    }
    for (QTabWidget* pane : stored ? panes_ : readingOrder()) {
        Group g;
        for (int i = 0; i < pane->count(); ++i) g.docs.push_back(pane->widget(i));
        g.shown = pane->currentWidget();
        if (!g.docs.empty()) out.push_back(g);
    }
    // Fenêtres flottantes : un cadre chacune, dans l'ordre d'empilement (de l'arrière vers l'avant)
    std::vector<FloatFrame*> windows(floats_.begin(), floats_.end());
    if (!stored) std::ranges::sort(windows, {}, [this](FloatFrame* f) { return std::ranges::find(stacked_, f) - stacked_.begin(); });
    for (FloatFrame* f : windows) out.push_back({f->views(), f->view()});
    return out;
}

std::vector<DocumentArea::Group> DocumentArea::regroup(std::vector<Group> g, int n, QWidget* active)
{
    const auto holds = [active](const Group& x) { return std::ranges::find(x.docs, active) != x.docs.end(); };
    if (static_cast<int>(g.size()) > n) {
        // Plus de cadres que la disposition n'en demande : le cadre du document actif en tête, les suivants dans
        // l'ordre, le reste rejoint le cadre du document actif
        const auto lead = std::ranges::find_if(g, holds);
        const size_t first = lead == g.end() ? 0 : static_cast<size_t>(lead - g.begin());
        std::vector<Group> out{g[first]};
        for (size_t i = 0; i < g.size(); ++i) {
            if (i == first) continue;
            if (static_cast<int>(out.size()) < n) out.push_back(g[i]);
            else out.front().docs.insert(out.front().docs.end(), g[i].docs.begin(), g[i].docs.end());
        }
        g = std::move(out);
    }
    // Moins de cadres : chacun garde sa place ; chaque nouveau cadre prend le dernier onglet qui n'est pas le
    // document actif dans le dernier cadre qui a plus d'un onglet
    while (static_cast<int>(g.size()) < n) {
        auto from = std::find_if(g.rbegin(), g.rend(), [](const Group& x) { return x.docs.size() > 1; });
        if (from == g.rend()) {
            g.push_back({}); // pas assez de documents : cadre vide
            continue;
        }
        auto& d = from->docs;
        auto k = std::find_if(d.rbegin(), d.rend(), [active](QWidget* v) { return v != active; });
        QWidget* v = *k;
        d.erase(std::next(k).base());
        if (from->shown == v) from->shown = d.back();
        g.push_back({{v}, v});
    }
    for (Group& x : g)
        if (holds(x)) x.shown = active; // le document actif reste affiché
    return g;
}

void DocumentArea::buildTiles(const std::vector<Group>* preset, bool byRows)
{
    rebuilding_ = true;
    emit panesAboutToGo();
    customTiles_ = false;
    const int current = tabs_->currentIndex();
    // Les vues reviennent dans leurs pages avant que les cadres soient supprimés
    for (QTabWidget* pane : panes_)
        while (pane->count() > 0) {
            QWidget* v = pane->widget(0);
            pane->removeTab(0);
            dock(v);
        }
    panes_.clear();
    while (QLayoutItem* item = tiles_->layout()->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    const std::vector<QWidget*> docs = tiledDocuments();
    if (layout_ != Layout::Tabs && !docs.empty()) {
        const int n = static_cast<int>(docs.size());
        int nFrames = frames(layout_);
        if (nFrames == 0) nFrames = n; // Tout en mosaïque, Mosaïque : un cadre par document
        const auto pane = [this] {
            auto* p = new ShrinkingTabs;
            p->setDocumentMode(true);
            p->setTabsClosable(true);
            p->setMovable(true);
            p->setObjectName(QStringLiteral("documentFrame"));
            addOverflow(p);
            if (largeTabs_) p->tabBar()->setStyleSheet(kLargeTabs);
            connect(p, &QTabWidget::currentChanged, this, [this, p](int i) {
                if (!rebuilding_ && i >= 0) activate(p->widget(i));
            });
            connect(p, &QTabWidget::tabCloseRequested, this, [this, p](int i) { emit closeRequested(indexOf(p->widget(i))); });
            offerMenu(p);
            panes_.push_back(p);
            auto* cell = new QWidget;
            cell->setMinimumWidth(80);
            auto* foot = new QWidget;
            foot->setObjectName(QStringLiteral("documentFoot"));
            auto* fl = new QVBoxLayout(foot);
            fl->setContentsMargins(0, 0, 0, 0);
            auto* cl = new QVBoxLayout(cell);
            cl->setContentsMargins(0, 0, 0, 0);
            cl->setSpacing(0);
            cl->addWidget(p, 1);
            cl->addWidget(foot);
            return cell;
        };
        const auto line = [&](Qt::Orientation o, int k) {
            auto* s = new QSplitter(o);
            s->setChildrenCollapsible(false);
            s->setHandleWidth(3);
            for (int i = 0; i < k; ++i) s->addWidget(pane());
            return s;
        };
        QSplitter* root = nullptr;
        switch (layout_) {
        case Layout::TileAllVertically:
        case Layout::TwoUpVertical:
        case Layout::ThreeUpVertical: root = line(Qt::Horizontal, nFrames); break; // côte à côte
        case Layout::TileAllHorizontally:
        case Layout::TwoUpHorizontal:
        case Layout::ThreeUpHorizontal: root = line(Qt::Vertical, nFrames); break; // les uns sous les autres
        case Layout::ThreeUpStacked: // un grand cadre à gauche, deux empilés à droite
            root = line(Qt::Horizontal, 1);
            root->addWidget(line(Qt::Vertical, 2));
            break;
        case Layout::FourUp:
        case Layout::SixUp: { // deux rangées de deux ou trois cadres
            root = new QSplitter(Qt::Vertical);
            root->setChildrenCollapsible(false);
            root->setHandleWidth(3);
            const int perRow = nFrames / 2;
            root->addWidget(line(Qt::Horizontal, perRow));
            root->addWidget(line(Qt::Horizontal, perRow));
            break;
        }
        default: { // Mosaïque : grille presque carrée, remplie colonne par colonne (PhotoCraft #16887)
            const int cols = static_cast<int>(std::ceil(std::sqrt(static_cast<double>(n))));
            const int rows = (n + cols - 1) / cols;
            root = new QSplitter(Qt::Horizontal);
            root->setChildrenCollapsible(false);
            root->setHandleWidth(3);
            for (int c = 0; c * rows < n; ++c) root->addWidget(line(Qt::Vertical, std::min(rows, n - c * rows)));
            break;
        }
        }
        // Cadres de taille égale
        const std::function<void(QSplitter*)> even = [&](QSplitter* s) {
            s->setSizes(QList<int>(s->count(), 1000));
            for (int i = 0; i < s->count(); ++i)
                if (auto* sub = qobject_cast<QSplitter*>(s->widget(i))) even(sub);
        };
        even(root);
        tiles_->layout()->addWidget(root);
        if (preset) {
            // Cadres donnés : par regroup() (PhotoCraft #19780), placés colonne par colonne
            const std::vector<QTabWidget*> frames = byRows ? panes_ : readingOrder();
            for (size_t i = 0; i < preset->size() && i < frames.size(); ++i) {
                for (QWidget* v : (*preset)[i].docs) {
                    const int t = frames[i]->addTab(v, tabs_->tabText(indexOf(v)));
                    frames[i]->setTabToolTip(t, tabs_->tabToolTip(indexOf(v)));
                    v->show();
                }
                if ((*preset)[i].shown) frames[i]->setCurrentWidget((*preset)[i].shown);
            }
        } else if (frames(layout_) > 0) {
            // 2, 3, 4 et 6 vues (PhotoCraft #16884, placements mesurés) : chaque autre cadre prend un document depuis la
            // fin de la barre d'onglets, le document actif sauté ; le cadre du document actif garde celui-ci et tous les
            // autres, dans l'ordre des onglets. Dans les grilles, les cadres se remplissent colonne par colonne.
            std::vector<QTabWidget*> order;
            if (layout_ == Layout::FourUp || layout_ == Layout::SixUp) {
                const int perRow = nFrames / 2;
                for (int k = 1; k < nFrames; ++k) order.push_back(panes_[static_cast<size_t>((k % 2) * perRow + k / 2)]);
            } else {
                order.assign(panes_.begin() + 1, panes_.end());
            }
            std::vector<QWidget*> strip; // la barre d'onglets, dans son ordre
            for (int i = 0; i < tabs_->count(); ++i)
                if (QWidget* v = documentAt(i); v && !isFloating(v)) strip.push_back(v);
            QHash<QWidget*, QTabWidget*> home;
            size_t next = strip.size();
            for (QTabWidget* pane : order) {
                while (next > 0 && strip[next - 1] == docs.front()) --next;
                if (next == 0) break;
                home.insert(strip[--next], pane);
            }
            for (QWidget* v : strip) {
                QTabWidget* p = home.value(v, panes_.front());
                const int t = p->addTab(v, tabs_->tabText(indexOf(v)));
                p->setTabToolTip(t, tabs_->tabToolTip(indexOf(v)));
                v->show();
            }
            for (QTabWidget* p : panes_) p->setCurrentIndex(0);
            panes_.front()->setCurrentWidget(docs.front());
        } else {
            // Mosaïque et Tout en mosaïque : un document par cadre, dans l'ordre de la barre d'onglets (PhotoCraft #16887)
            std::vector<QWidget*> strip;
            for (int i = 0; i < tabs_->count(); ++i)
                if (QWidget* v = documentAt(i); v && !isFloating(v)) strip.push_back(v);
            for (int i = 0; i < n && i < static_cast<int>(strip.size()); ++i) {
                QTabWidget* p = panes_[static_cast<size_t>(std::min(i, static_cast<int>(panes_.size()) - 1))];
                const int t = p->addTab(strip[static_cast<size_t>(i)], tabs_->tabText(indexOf(strip[static_cast<size_t>(i)])));
                p->setTabToolTip(t, tabs_->tabToolTip(indexOf(strip[static_cast<size_t>(i)])));
                strip[static_cast<size_t>(i)]->show();
            }
            for (QTabWidget* p : panes_) p->setCurrentIndex(0);
        }
    }
    // Un cadre ne montre que son document affiché : un autre laissé visible garderait une taille périmée sous celui-ci
    for (QTabWidget* p : panes_)
        for (int i = 0; i < p->count(); ++i) p->widget(i)->setVisible(i == p->currentIndex());
    tabs_->setCurrentIndex(current);
    rebuilding_ = false;
    showCurrent();
    emit panesChanged();
}

void DocumentArea::showCurrent()
{
    if (tabs_->count() == 0) stack_->setCurrentWidget(welcome_);
    else if (!panes_.empty()) stack_->setCurrentWidget(tiles_);
    else stack_->setCurrentWidget(tabs_);
    if (FloatFrame* f = frameOf(documentAt(tabs_->currentIndex()))) f->raise(); // l'empilement des autres reste
    putAwayFrames();
    showBehindFloat();
}

void DocumentArea::setFullScreen(bool on)
{
    fullScreen_ = on;
    putAwayFrames();
}

void DocumentArea::putAwayFrames()
{
    if (rebuilding_) return;
    const FloatFrame* active = frameOf(documentAt(tabs_->currentIndex()));
    // Un document ancré : les fenêtres restent (PhotoCraft)
    if (!fullScreen_ || !active || floatingCount() != tabs_->count()) return restoreFrames();
    putAway_ = true;
    for (const QPointer<FloatFrame>& f : floats_) {
        f->fill(f == active, size());
        if (f == active) f->show(), f->raise();
        else f->hide();
    }
}

void DocumentArea::restoreFrames()
{
    if (!std::exchange(putAway_, false)) return;
    for (const QPointer<FloatFrame>& f : floats_) f->fill(false, {});
    revealFrames();
}

// Dans leur empilement : montrées dans un autre ordre, le document actif restait derrière sous X11
void DocumentArea::revealFrames()
{
    const std::vector<QPointer<FloatFrame>> order(stacked_.begin(), stacked_.end());
    for (const QPointer<FloatFrame>& f : order) f->reveal();
    if (!isVisible()) return;
    const auto stack = [this, order] {
        for (const QPointer<FloatFrame>& f : order)
            if (f && f->isVisible()) f->raise();
    };
    stack();
    if (!apart()) return;
    // Le gestionnaire de fenêtres place et active à son idée celles qu'il vient de recevoir : la fenêtre active revient ensuite devant
    QTimer::singleShot(150, this, [this, stack] {
        if (putAway_) return;
        stack();
        if (FloatFrame* f = frameOf(documentAt(tabs_->currentIndex()))) f->lift();
    });
}

void DocumentArea::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    if (!putAway_) revealFrames();
}

void DocumentArea::hideEvent(QHideEvent* event)
{
    QWidget::hideEvent(event);
    if (!event->spontaneous())
        for (const QPointer<FloatFrame>& f : floats_)
            if (f && f->isWindow()) f->hide();
}

DocumentArea::FloatFrame* DocumentArea::frameUnder(QPoint global, const QWidget* except) const
{
    for (auto f = stacked_.rbegin(); f != stacked_.rend(); ++f)
        if (*f != except && !(*f)->isHidden() && QRect((*f)->mapToGlobal(QPoint()), (*f)->size()).contains(global)) return *f;
    return nullptr;
}

QWidget* DocumentArea::floatingAt(QPoint global) const
{
    FloatFrame* f = frameUnder(global, nullptr);
    if (!f || !f->isWindow()) return nullptr;
    QWidget* in = f->childAt(f->mapFromGlobal(global));
    return in ? in : f;
}

void DocumentArea::top(FloatFrame* f)
{
    std::erase(stacked_, f);
    stacked_.push_back(f);
}

bool DocumentArea::holdsKeyboard() const
{
    const QWidget* active = QApplication::activeWindow();
    return active && (active == window() || std::ranges::any_of(floats_, [active](const QPointer<FloatFrame>& f) { return f == active; }));
}

QRect DocumentArea::placeOf(const QWidget* frame) const { return static_cast<const FloatFrame*>(frame)->place(); }
void DocumentArea::setPlace(QWidget* frame, const QRect& place) { static_cast<FloatFrame*>(frame)->setPlace(place); }

void DocumentArea::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    if (putAway_) putAwayFrames();
}

QWidget* DocumentArea::frontTab() const
{
    const int current = tabs_->currentIndex();
    QWidget* view = documentAt(current);
    if (!view || !panes_.empty()) return nullptr;
    if (!isFloating(view)) return view;
    int shown = behind_ && !isFloating(behind_) ? indexOf(behind_) : -1;
    for (int d = 1; shown < 0 && d < tabs_->count(); ++d) // sinon le plus proche
        for (const int i : {current - d, current + d})
            if (shown < 0 && documentAt(i) && !isFloating(documentAt(i))) shown = i;
    return shown < 0 ? nullptr : documentAt(shown);
}

void DocumentArea::showBehindFloat()
{
    if (rebuilding_ || !panes_.empty()) return;
    QWidget* front = frontTab();
    if (front && front == documentAt(tabs_->currentIndex())) behind_ = front;
    // La pile seule : l'onglet courant reste celui du document actif. Aussi quand il revient en onglet : l'autre était devant
    auto* pages = tabs_->findChild<QStackedWidget*>(QString(), Qt::FindDirectChildrenOnly);
    if (front && pages) pages->setCurrentWidget(tabs_->widget(indexOf(front)));
}

void DocumentArea::activate(QWidget* view)
{
    const int i = indexOf(view);
    if (i >= 0 && i != tabs_->currentIndex()) tabs_->setCurrentIndex(i);
    if (putAway_) return;
    if (FloatFrame* f = frameOf(view)) f->lift();
    else if (holdsKeyboard()) window()->activateWindow(); // d'une fenêtre flottante à un onglet
}

void DocumentArea::arrange(Layout layout)
{
    // 2, 3, 4 et 6 vues depuis des documents déjà répartis (plusieurs cadres ou fenêtres
    // flottantes) : les cadres existants sont gardés (PhotoCraft #19780, #28394). Les autres dispositions repartent de la
    // barre d'onglets, ou des documents ancrés puis flottants.
    // Tout regrouper dans des onglets les réunit dans l'ordre des cadres, celui du document actif d'abord, et la barre
    // d'onglets prend cet ordre. Hors de ces cas (plusieurs cadres à côté de plusieurs fenêtres flottantes, une
    // fenêtre flottante à plusieurs onglets, un document dans deux vues), l'ordre de la barre reste.
    restoreFrames();
    const auto again = qScopeGuard([this] { putAwayFrames(); });
    if (layout == Layout::Tile && tileFloating()) return;
    QWidget* active = documentAt(tabs_->currentIndex());
    std::vector<Group> preset = currentGroups();
    const bool mixed = panes_.size() > 1 && floats_.size() > 1;
    const bool grouped = std::ranges::any_of(floats_, [](const QPointer<FloatFrame>& f) { return f->pane->count() > 1; });
    QSet<const void*> seen;
    bool twice = false; // un document dans deux vues
    for (int i = 0; documentOf && i < tabs_->count(); ++i) {
        const void* document = documentOf(documentAt(i));
        twice = twice || seen.contains(document);
        seen.insert(document);
    }
    const bool inPaneOrder = preset.size() > 1 && !mixed && !grouped && !twice && std::ranges::any_of(preset, [active](const Group& g) {
        return std::ranges::find(g.docs, active) != g.docs.end();
    });
    const bool keep = frames(layout) > 1;
    if (inPaneOrder && layout == Layout::Tabs) {
        std::vector<Group> joined = regroup(std::move(preset), 1, active);
        int to = 0;
        for (QWidget* v : joined.front().docs)
            if (const int from = indexOf(v); from >= 0) {
                if (from != to) tabs_->tabBar()->moveTab(from, to);
                ++to;
            }
    }
    const bool byRuns = layout != Layout::Tabs && !(keep && inPaneOrder) && (panes_.size() > 1 || !floats_.empty());
    if (byRuns) {
        // Les documents ancrés puis les flottants, en parts égales, les premières d'un document de plus (PhotoCraft, split_into)
        std::vector<QWidget*> docs;
        for (const Group& g : currentGroups(true)) docs.insert(docs.end(), g.docs.begin(), g.docs.end());
        const size_t n = frames(layout) > 0 ? std::min(static_cast<size_t>(frames(layout)), docs.size()) : docs.size();
        preset.clear();
        for (size_t i = 0, at = 0; i < n; ++i) {
            const size_t take = docs.size() / n + (i < docs.size() % n);
            Group g{std::vector<QWidget*>(docs.begin() + static_cast<std::ptrdiff_t>(at), docs.begin() + static_cast<std::ptrdiff_t>(at + take))};
            g.shown = std::ranges::find(g.docs, active) != g.docs.end() ? active : g.docs.front();
            preset.push_back(std::move(g));
            at += take;
        }
    } else if (!keep || !inPaneOrder) preset.clear();
    else preset = regroup(std::move(preset), frames(layout), active);
    // Les fenêtres flottantes reviennent dans la disposition
    for (const Group& g : currentGroups())
        for (QWidget* v : g.docs)
            if (isFloating(v)) {
                detach(v);
                dock(v);
            }
    layout_ = layout;
    buildTiles(preset.empty() ? nullptr : &preset, byRuns);
    // Le document actif reste l'onglet affiché
    if (QWidget* v = documentAt(tabs_->currentIndex())) activate(v);
}

QSize DocumentArea::imageFrameSize(QSizeF image, QSize available)
{
    const QSize least(240, 160); // place des commandes de la fenêtre
    available = available.expandedTo(least);
    image = image.expandedTo({0.01, 0.01});
    const double up = std::max(least.width() / image.width(), least.height() / image.height());
    const double down = std::min(available.width() / image.width(), available.height() / image.height());
    const double scale = std::min(std::max(1.0, up), down);
    return QSize(static_cast<int>(std::ceil(image.width() * scale)), static_cast<int>(std::ceil(image.height() * scale))).expandedTo(least).boundedTo(available);
}

QRect DocumentArea::documentsRect() const
{
    QRect r = rect();
    if (panes_.empty() && floatingCount() < tabs_->count() && !tabs_->tabBar()->isHidden()) r.setTop(tabs_->tabBar()->sizeHint().height());
    return r;
}

QSize DocumentArea::floatSize(const FloatFrame* f) const
{
    const QSize area = documentsRect().size();
    const ViewSize v = viewSize ? viewSize(f->view()) : ViewSize{};
    const QSize chrome = f->chrome() + v.chrome;
    const QSize picture = imageFrameSize(v.image * v.zoom, (area - chrome).expandedTo({0, 0}));
    return (picture + chrome).boundedTo(area.expandedTo(picture));
}

// Un pas à droite et vers le bas ; sur un axe où la fenêtre sortirait de la zone, elle repart du bord (PhotoCraft, cascade)
QPoint DocumentArea::cascadeAt(QPoint previous, QSize size, const QRect& area, QPoint step)
{
    const auto axis = [](int at, int length, int low, int extent) { return at < low || at + length > low + extent ? low : at; };
    return {axis(previous.x() + step.x(), size.width(), area.x(), area.width()), axis(previous.y() + step.y(), size.height(), area.y(), area.height())};
}

QRect DocumentArea::nextPlace(QSize size) const
{
    const QRect area = documentsRect();
    QPoint at = area.topLeft();
    for (size_t i = 1; i < floats_.size(); ++i) at = cascadeAt(at, size, area, kFloatStep); // floats_ compte déjà la nouvelle
    return {at, size};
}

void DocumentArea::cascadeFrames(const std::function<QSize(FloatFrame*)>& size)
{
    const QRect area = documentsRect();
    const FloatFrame* previous = nullptr;
    for (const QPointer<FloatFrame>& f : floats_) {
        const QSize s = size(f);
        f->tiled = {};
        f->setPlace(QRect(previous ? cascadeAt(previous->place().topLeft(), s, area, kCascadeStep) : area.topLeft(), s));
        previous = f;
    }
}

DocumentArea::FloatFrame* DocumentArea::newFrame(QWidget* view)
{
    const int index = indexOf(view);
    detach(view);
    auto* f = new FloatFrame(this);
    f->pane->addTab(view, tabs_->tabText(index));
    f->pane->setTabToolTip(0, tabs_->tabToolTip(index));
    f->sync();
    connect(f->close, &QToolButton::clicked, this, [this, f] { emit closeRequested(indexOf(f->view())); });
    connect(f->pane, &QTabWidget::tabCloseRequested, this, [this, f](int i) { emit closeRequested(indexOf(f->pane->widget(i))); });
    offerMenu(f->pane);
    f->bar->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(f->bar, &QWidget::customContextMenuRequested, this, [this, f](QPoint pos) {
        if (f->bar->childAt(pos) != f->close) emit titleMenuRequested(f->view(), f->bar->mapToGlobal(pos));
    });
    connect(f->pane, &QTabWidget::currentChanged, this, [this, f](int i) {
        if (rebuilding_ || i < 0) return;
        f->sync();
        activate(f->pane->widget(i));
    });
    floats_.push_back(f);
    top(f);
    return f;
}

void DocumentArea::showFrame(FloatFrame* f, const QRect& place)
{
    f->setPlace(place);
    f->reveal();
    f->lift();
    // L'onglet disparaît de la barre ; le document reste actif
    const int index = indexOf(f->view());
    const bool active = index == tabs_->currentIndex();
    tabs_->setTabVisible(index, false);
    if (active) tabs_->setCurrentIndex(index);
}

// Fenêtre flottante laisse la barre d'onglets, ou le cadre, sur son dernier onglet (PhotoCraft #16892)
void DocumentArea::showLastTab()
{
    for (int i = tabs_->count() - 1; i >= 0; --i) {
        QWidget* last = documentAt(i);
        if (isFloating(last)) continue;
        behind_ = last;
        const bool kept = std::exchange(rebuilding_, true);
        for (QTabWidget* pane : panes_)
            if (pane->indexOf(last) >= 0) pane->setCurrentWidget(last);
        rebuilding_ = kept;
        return;
    }
}

void DocumentArea::floatDocument(QWidget* view)
{
    const int index = indexOf(view);
    if (index < 0) return;
    restoreFrames();
    const auto again = qScopeGuard([this] { putAwayFrames(); });
    if (FloatFrame* f = frameOf(view); f && f->pane->count() == 1) { // seul dans sa fenêtre : il la garde
        f->lift();
        return;
    }
    FloatFrame* f = newFrame(view);
    showFrame(f, nextPlace(floatSize(f)));
    tabs_->setCurrentIndex(index);
    if (!panes_.empty()) { // les autres cadres restent, avec l'onglet qu'ils montrent (PhotoCraft #28418)
        customTiles_ = true;
        dropEmptyPanes();
    }
    if (panes_.empty()) showLastTab();
    showCurrent();
}

// Un onglet d'une fenêtre flottante ou d'un cadre a le même menu que ceux de la barre principale (PhotoCraft #20773)
void DocumentArea::offerMenu(QTabWidget* pane)
{
    QTabBar* bar = pane->tabBar();
    bar->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(bar, &QWidget::customContextMenuRequested, this, [this, pane, bar](QPoint pos) {
        if (const int i = bar->tabAt(pos); i >= 0) emit tabMenuRequested(pane->widget(i), bar->mapToGlobal(pos));
    });
}

// Tout regrouper ici, depuis un onglet d'une fenêtre flottante : tous les documents y entrent, les ancrés d'abord puis ceux des
// autres fenêtres, qui se ferment ; l'actif reste montré (PhotoCraft #20773)
bool DocumentArea::gatherInto(QWidget* view, QWidget* shown)
{
    if (!frameOf(view)) return false;
    std::vector<QWidget*> order;
    for (const Group& g : currentGroups(true)) order.insert(order.end(), g.docs.begin(), g.docs.end());
    layout_ = Layout::Tabs;
    buildTiles();
    const QPointer<FloatFrame> f = frameOf(view);
    for (int i = 0; f && i < static_cast<int>(order.size()); ++i) {
        QWidget* const v = order[static_cast<size_t>(i)];
        if (const int from = f->pane->indexOf(v); from >= 0) f->pane->tabBar()->moveTab(from, std::min(i, f->pane->count() - 1));
        else insertAt({f->pane, std::min(i, f->pane->count())}, {v});
    }
    settle(shown && indexOf(shown) >= 0 ? shown : view);
    return true;
}

void DocumentArea::floatAll()
{
    QWidget* current = documentAt(tabs_->currentIndex());
    if (!current) return;
    restoreFrames();
    const auto again = qScopeGuard([this] { putAwayFrames(); });
    // Les documents ancrés puis les flottants ; l'actif finit l'escalier au premier plan, même si sa fenêtre flottait déjà
    // (PhotoCraft #28371). Chacun a sa fenêtre
    std::vector<QWidget*> order;
    for (const Group& g : currentGroups(true)) order.insert(order.end(), g.docs.begin(), g.docs.end());
    std::erase(order, current);
    order.push_back(current);
    layout_ = Layout::Tabs;
    buildTiles();
    for (QWidget* v : order)
        if (const FloatFrame* f = frameOf(v); !f || f->pane->count() > 1) newFrame(v);
    std::vector<QPointer<FloatFrame>> windows;
    for (QWidget* v : order) windows.push_back(frameOf(v));
    floats_ = std::move(windows);
    cascadeFrames([this](FloatFrame* f) { return floatSize(f); });
    const bool keyboard = holdsKeyboard();
    for (const QPointer<FloatFrame>& f : floats_) showFrame(f, f->place());
    tabs_->setCurrentIndex(indexOf(current));
    activate(current);
    if (FloatFrame* f = frameOf(current); keyboard && f->isWindow()) f->activateWindow(); // une fenêtre ouverte a pu prendre le clavier
}

void DocumentArea::cascade()
{
    restoreFrames();
    const auto again = qScopeGuard([this] { putAwayFrames(); });
    // Les fenêtres déjà flottantes, dans leur ordre et à leur taille (PhotoCraft #28370)
    cascadeFrames([](FloatFrame* f) { return f->sizeBeforeTile(); });
}

// Mosaïque quand rien n'est ancré et que chaque document a sa fenêtre flottante : elles restent flottantes, une par case de
// la grille remplie colonne par colonne, le document actif dans la dernière (PhotoCraft #16887)
bool DocumentArea::tileFloating()
{
    const int n = static_cast<int>(floats_.size());
    if (n < 2 || floatingCount() != n || tabs_->count() != n) return false;
    const FloatFrame* active = frameOf(documentAt(tabs_->currentIndex()));
    const int cols = static_cast<int>(std::ceil(std::sqrt(static_cast<double>(n)))), rows = (n + cols - 1) / cols;
    int next = 0;
    for (const QPointer<FloatFrame>& f : floats_) {
        const int cell = f == active ? n - 1 : next++;
        const auto edge = [](int extent, int k, int of) { return extent * k / of; };
        const int c = cell / rows, r = cell % rows;
        const QPoint from(edge(width(), c, cols), edge(height(), r, rows)), to(edge(width(), c + 1, cols), edge(height(), r + 1, rows));
        const QSize before = f->sizeBeforeTile();
        f->setPlace(QRect(from, QSize(to.x() - from.x(), to.y() - from.y())));
        f->before = before;
        f->tiled = f->size();
    }
    layout_ = Layout::Tabs;
    return true;
}

bool DocumentArea::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == welcome_ && event->type() == QEvent::MouseButtonDblClick && static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton) {
        emit openRequested();
        return true;
    }
    if (watched->isWidgetType() && tabDragEvent(watched, event)) return true;
    if (event->type() != QEvent::MouseButtonPress || !watched->isWidgetType()) return false;
    // Clic dans une vue de document (ou dans une fenêtre flottante) : elle devient active
    for (auto* w = static_cast<QWidget*>(watched); w && w != this; w = w->parentWidget()) {
        if (auto* f = dynamic_cast<FloatFrame*>(w)) {
            if (f->view()) activate(f->view());
            return false;
        }
        if (w->parentWidget() && (dynamic_cast<Page*>(w->parentWidget()) || qobject_cast<QStackedWidget*>(w->parentWidget())) && indexOf(w) >= 0) {
            if (indexOf(w) != tabs_->currentIndex() && isFloating(w)) emit floatingPressed(w);
            activate(w);
            return false;
        }
    }
    return false;
}

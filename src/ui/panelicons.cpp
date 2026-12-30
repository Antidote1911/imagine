#include "panelicons.h"

#include "canvaswidget.h"
#include "icons.h"

#include <FloatingDockContainer.h>

#include <QAbstractItemView>
#include <QApplication>
#include <QContextMenuEvent>
#include <QDropEvent>
#include <algorithm>
#include <QFrame>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QMimeData>
#include <QMouseEvent>
#include <QStackedWidget>
#include <QTabBar>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
const QString kFloatingMime = QStringLiteral("application/x-ads-floating-dock-container"); // glisser d'ADS sous Wayland
constexpr int kHeader = 14; // hauteur de la bande de tête, la même que celle des colonnes développées
}

PanelIcons::PanelIcons(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("panelIcons"));
    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet(QStringLiteral(
        "PanelIcons { background: #323232; }"
        "PanelIcons QToolButton { border: none; border-radius: 4px; padding: 0; }"
        "PanelIcons QToolButton:hover { background: #424242; }"
        "PanelIcons QToolButton:checked { background: #525252; }"
        "PanelIcons #expandColumn { border-radius: 2px; }"));
    setFixedWidth(36);
    setAcceptDrops(true);
    auto* l = new QVBoxLayout(this);
    l->setContentsMargins(3, kHeader, 3, 4);
    l->setSpacing(2);
    l->addStretch(1);
    expand_ = new QToolButton(this);
    expand_->setObjectName(QStringLiteral("expandColumn"));
    expand_->setToolTip(tr("Développer les panneaux"));
    expand_->setAccessibleName(expand_->toolTip());
    expand_->setIconSize(QSize(12, 12));
    expand_->setFixedSize(18, kHeader);
    expand_->setFocusPolicy(Qt::NoFocus);
    connect(expand_, &QToolButton::clicked, this, &PanelIcons::expandRequested);
    mark_ = new QFrame(this);
    mark_->setObjectName(QStringLiteral("dropMark"));
    mark_->setStyleSheet(QStringLiteral("background: #378ef0;"));
    mark_->setAttribute(Qt::WA_TransparentForMouseEvents);
    mark_->hide();
    setLeftSide(false);
}

// La double flèche est au bord extérieur de la bande et montre où la colonne va s'étendre
void PanelIcons::setLeftSide(bool left)
{
    left_ = left;
    expand_->setIcon(icons::get(left ? QStringLiteral("chevrons-right") : QStringLiteral("chevrons-left")));
    expand_->move(left ? 0 : width() - expand_->width(), 0);
}

PanelIcons::Entry PanelIcons::makeEntry(const Panel& p)
{
    auto* b = new QToolButton(this);
    b->setIcon(icons::get(p.icon));
    b->setIconSize(QSize(18, 18));
    b->setFixedSize(30, 30);
    b->setCheckable(true);
    b->setToolTip(p.title);
    b->setAccessibleName(p.title);
    const QString id = p.id;
    connect(b, &QToolButton::clicked, this, [this, id] { toggle(id); });
    b->installEventFilter(this); // glisser l'icône hors de la colonne
    p.content->hide();
    p.content->setParent(this); // gardé ici tant que le volet n'est pas ouvert
    return {p, b};
}

void PanelIcons::insertGroup(int at, const std::vector<Panel>& panels)
{
    if (panels.empty()) return;
    // Poignée du groupe, comme les traits au-dessus de chaque groupe d'icônes de Photoshop
    auto* grip = new QLabel(this);
    grip->setPixmap(icons::pixmap(QStringLiteral("grip-horizontal"), 14, QColor(100, 100, 100)));
    grip->setAlignment(Qt::AlignCenter);
    Group group{grip, {}};
    for (const Panel& p : panels) group.entries.push_back(makeEntry(p));
    at = std::clamp(at, 0, static_cast<int>(groups_.size()));
    groups_.insert(groups_.begin() + at, std::move(group));
    relayout();
}

void PanelIcons::insert(Place place, const std::vector<Panel>& panels)
{
    close();
    if (place.newGroup || place.group < 0 || place.group >= static_cast<int>(groups_.size())) {
        insertGroup(place.group, panels);
        return;
    }
    Group& g = groups_[static_cast<size_t>(place.group)];
    int at = std::clamp(place.index, 0, static_cast<int>(g.entries.size()));
    for (const Panel& p : panels) g.entries.insert(g.entries.begin() + at++, makeEntry(p));
    g.shown = true;
    relayout();
}

PanelIcons::Panel PanelIcons::remove(const QString& id)
{
    int group = -1;
    Entry* entry = find(id, &group);
    if (!entry) return {};
    if (!entry->detached) {
        close();
        if (stack_) stack_->removeWidget(entry->panel.content);
        entry->panel.content->hide();
    }
    const Panel panel = entry->panel;
    entry->button->hide();
    entry->button->deleteLater(); // l'icône tirée reçoit encore la souris
    Group& g = groups_[static_cast<size_t>(group)];
    std::erase_if(g.entries, [&](const Entry& e) { return e.panel.id == id; });
    if (g.entries.empty()) {
        delete g.grip;
        groups_.erase(groups_.begin() + group);
    }
    relayout();
    return panel;
}

void PanelIcons::relayout()
{
    auto* l = static_cast<QVBoxLayout*>(layout());
    while (QLayoutItem* item = l->takeAt(0)) delete item;
    for (size_t g = 0; g < groups_.size(); ++g) {
        groups_[g].grip->setFixedHeight(g ? 16 : 12);
        l->addWidget(groups_[g].grip);
        for (const Entry& e : groups_[g].entries) l->addWidget(e.button, 0, Qt::AlignHCenter);
    }
    l->addStretch(1);
    updateVisibility();
}

const PanelIcons::Entry* PanelIcons::find(const QString& id, int* group) const
{
    for (size_t g = 0; g < groups_.size(); ++g)
        for (const Entry& e : groups_[g].entries)
            if (e.panel.id == id) {
                if (group) *group = static_cast<int>(g);
                return &e;
            }
    return nullptr;
}

std::vector<QStringList> PanelIcons::groups() const
{
    std::vector<QStringList> out;
    for (const Group& g : groups_) {
        out.emplace_back();
        for (const Entry& e : g.entries) out.back() << e.panel.id;
    }
    return out;
}

// Sur les icônes d'un groupe : dans ce groupe, avant ou après l'icône ; sur une poignée ou sous le dernier
// groupe : un nouveau groupe
PanelIcons::Place PanelIcons::placeAt(QPoint global) const
{
    const int y = mapFromGlobal(global).y();
    for (size_t g = 0; g < groups_.size(); ++g) {
        const Group& group = groups_[g];
        if (group.grip->isHidden()) continue;
        if (y <= group.grip->geometry().bottom()) return {static_cast<int>(g), 0, true};
        for (size_t i = 0; i < group.entries.size(); ++i) {
            const QToolButton* b = group.entries[i].button;
            if (b->isHidden()) continue;
            if (y < b->geometry().center().y()) return {static_cast<int>(g), static_cast<int>(i), false};
            if (y <= b->geometry().bottom() + 1) return {static_cast<int>(g), static_cast<int>(i) + 1, false};
        }
    }
    return {static_cast<int>(groups_.size()), 0, true};
}

void PanelIcons::showMark(QPoint global)
{
    const Place at = placeAt(global);
    int y = kHeader; // colonne vide
    for (size_t g = 0; g < groups_.size(); ++g) {
        const Group& group = groups_[g];
        if (group.grip->isHidden() || static_cast<int>(g) > at.group) continue;
        if (static_cast<int>(g) == at.group) y = group.grip->y();
        if (static_cast<int>(g) == at.group && at.newGroup) break;
        for (size_t i = 0; i < group.entries.size(); ++i)
            if (!group.entries[i].button->isHidden() && (static_cast<int>(g) < at.group || static_cast<int>(i) < at.index))
                y = group.entries[i].button->geometry().bottom() + 1;
            else if (static_cast<int>(g) == at.group && static_cast<int>(i) == at.index && !group.entries[i].button->isHidden())
                y = group.entries[i].button->y() - 1;
    }
    mark_->setGeometry(2, y, width() - 4, 2);
    mark_->show();
    mark_->raise();
}

void PanelIcons::hideMark() { mark_->hide(); }

void PanelIcons::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && event->position().y() < kHeader) emit expandRequested();
}

void PanelIcons::contextMenuEvent(QContextMenuEvent* event)
{
    if (event->pos().y() < kHeader) {
        emit headerMenuRequested(event->globalPos());
        return;
    }
    const QWidget* under = childAt(event->pos());
    if (std::ranges::any_of(groups_, [under](const Group& g) { return g.grip == under; })) { // la poignée d'un groupe (PhotoCraft #27822)
        emit headerMenuRequested(event->globalPos());
        return;
    }
    for (const Group& g : groups_)
        for (const Entry& e : g.entries)
            if (e.button == under) {
                emit iconMenuRequested(QString(e.panel.id), event->globalPos());
                return;
            }
}

void PanelIcons::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasFormat(kFloatingMime)) event->acceptProposedAction();
}

void PanelIcons::dragMoveEvent(QDragMoveEvent* event)
{
    if (!event->mimeData()->hasFormat(kFloatingMime)) return;
    showMark(mapToGlobal(event->position().toPoint()));
    event->acceptProposedAction();
}

void PanelIcons::dragLeaveEvent(QDragLeaveEvent*) { hideMark(); }

void PanelIcons::dropEvent(QDropEvent* event)
{
    hideMark();
    if (!event->mimeData()->hasFormat(kFloatingMime)) return;
    emit floatingDropped(event->mimeData()->data(kFloatingMime), mapToGlobal(event->position().toPoint()));
    event->acceptProposedAction();
}

QWidget* PanelIcons::flyout() const
{
    return flyout_ && flyout_->isVisible() ? flyout_ : nullptr;
}

void PanelIcons::toggle(const QString& id)
{
    if (open_ == id) close();
    else open(id);
}

void PanelIcons::open(const QString& id)
{
    int group = -1;
    const Entry* entry = find(id, &group);
    if (!entry || entry->detached) return;
    if (flyout_ && ((flyout_->isWindow() && flyout_->isHidden()) || flyout_->parentWidget() != window())) flyout_->setParent(window(), Qt::Widget);
    if (!flyout_) {
        // Volet posé sur la fenêtre, au-dessus des panneaux : bande d'onglets, puis le contenu du panneau
        flyout_ = new QFrame(window());
        flyout_->setObjectName(QStringLiteral("panelFlyout"));
        flyout_->setStyleSheet(QStringLiteral(
            "#panelFlyout { background: #323232; border: 1px solid #1e1e1e; }"
            "#panelFlyout QTabBar { background: #262626; }"
            "#panelFlyout QTabBar::tab { background: #262626; color: #808080; padding: 5px 10px; margin: 0; }"
            "#panelFlyout QTabBar::tab:selected { background: #323232; color: #dedede; }"));
        auto* l = new QVBoxLayout(flyout_);
        l->setContentsMargins(1, 1, 1, 1);
        l->setSpacing(0);
        tabs_ = new QTabBar;
        tabs_->setExpanding(false);
        tabs_->setDrawBase(false);
        tabs_->installEventFilter(this); // glisser un onglet hors du volet
        stack_ = new QStackedWidget;
        l->addWidget(tabs_);
        l->addWidget(stack_, 1);
        connect(tabs_, &QTabBar::currentChanged, this, [this](int i) {
            if (i < 0) return;
            const QString tabId = tabs_->tabData(i).toString();
            if (const Entry* e = find(tabId)) {
                stack_->setCurrentWidget(e->panel.content);
                open_ = tabId;
                place();
                for (const Group& g : groups_)
                    for (const Entry& other : g.entries) other.button->setChecked(other.panel.id == tabId);
                emit openChanged(tabId);
            }
        });
    }
    // Les onglets du groupe de ce panneau
    const QSignalBlocker block(tabs_);
    while (tabs_->count()) tabs_->removeTab(0);
    for (const Entry& e : groups_[static_cast<size_t>(group)].entries) {
        if (e.detached) continue;
        if (stack_->indexOf(e.panel.content) < 0) stack_->addWidget(e.panel.content);
        const int i = tabs_->addTab(e.panel.title);
        tabs_->setTabData(i, e.panel.id);
        if (e.panel.id == id) tabs_->setCurrentIndex(i);
    }
    stack_->setCurrentWidget(entry->panel.content);
    entry->panel.content->show();
    open_ = id;
    for (const Group& g : groups_)
        for (const Entry& e : g.entries) e.button->setChecked(e.panel.id == id);
    place();
    flyout_->show();
    flyout_->raise();
    lift();
    qApp->installEventFilter(this);
    emit openChanged(id);
}

// Le volet s'ouvre à côté de la colonne, vers l'image, son haut à la hauteur de l'icône, sans sortir de la fenêtre
void PanelIcons::place()
{
    if (!flyout_ || !find(open_)) return;
    QRect at = placeInWindow();
    if (flyout_->isWindow()) at.moveTopLeft(window()->mapToGlobal(at.topLeft()));
    flyout_->setGeometry(at);
}

// Posé dans la fenêtre, le volet passerait sous une image ou un panneau flottant : il devient alors une fenêtre à son tour.
// Wayland ne laisse pas placer une fenêtre : le volet y reste dans la sienne.
void PanelIcons::lift()
{
    if (!flyout() || qobject_cast<ads::CFloatingDockContainer*>(window()) || QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) return;
    if (!flyout_->isWindow()) {
        const QRect at(flyout_->mapToGlobal(QPoint(0, 0)), flyout_->size());
        const QWidgetList tops = QApplication::topLevelWidgets();
        if (std::none_of(tops.begin(), tops.end(), [&](const QWidget* t) {
                return t->isVisible() && t->parentWidget() && t->parentWidget()->window() == window()
                       && (t->windowType() == Qt::Tool || qobject_cast<const ads::CFloatingDockContainer*>(t)) && t->frameGeometry().intersects(at);
            }))
            return;
        flyout_->setParent(window(), Qt::Tool | Qt::FramelessWindowHint);
        flyout_->setWindowTitle(find(open_)->panel.title);
        flyout_->setAttribute(Qt::WA_ShowWithoutActivating);
        flyout_->setAttribute(Qt::WA_X11NetWmWindowTypeDialog);
        place();
        flyout_->show();
    }
    flyout_->raise();
}

QRect PanelIcons::placeInWindow()
{
    const Entry* entry = find(open_);
    QWidget* w = window();
    const QSize hint = entry->panel.content->sizeHint().expandedTo(entry->panel.content->minimumSize()); // un panneau peut demander plus
    int tabsWidth = 0; // tous les onglets visibles, sans flèches de défilement
    for (int i = 0; i < tabs_->count(); ++i) tabsWidth += tabs_->tabRect(i).width();
    const int margin = 2 + 2 * flyout_->frameWidth();
    const int width = std::max({260, hint.width() + margin, tabsWidth + margin});
    const int height = std::clamp(hint.height() + tabs_->sizeHint().height() + margin, 240, std::max(240, w->height() - 40));
    const QPoint column = mapTo(w, QPoint(0, 0));
    // Une fenêtre flottante n'a que la largeur des icônes : elle s'élargit le temps du volet, qui la remplit
    if (qobject_cast<ads::CFloatingDockContainer*>(w)) {
        if (grown_ != w) {
            grown_ = w;
            grownFrom_ = w->size();
        }
        const int x = column.x() + this->width() + 1;
        w->resize(w->size().expandedTo(QSize(x + width, column.y() + height)));
        return {x, column.y(), w->width() - x, w->height() - column.y()};
    }
    int top = entry->button->mapTo(w, QPoint(0, 0)).y();
    top = std::max(0, std::min(top, w->height() - height - 4));
    // Fenêtre étroite : le volet recouvre la colonne plutôt que de sortir par le bord
    const int x = left_ ? column.x() + this->width() + 1 : column.x() - width - 1;
    return {std::max(0, std::min(x, w->width() - width)), top, std::min(width, w->width()), height};
}

void PanelIcons::setShown(const QStringList& ids)
{
    for (Group& g : groups_) {
        g.shown = std::any_of(g.entries.begin(), g.entries.end(), [&](const Entry& e) { return ids.contains(e.panel.id); });
        for (Entry& e : g.entries) e.closed = false;
        if (!g.shown && std::any_of(g.entries.begin(), g.entries.end(), [&](const Entry& e) { return e.panel.id == open_; })) close();
    }
    updateVisibility();
}

// Une icône est visible si son groupe est montré et que le panneau n'est pas sorti de la colonne ; la poignée
// d'un groupe, s'il lui reste une icône
void PanelIcons::updateVisibility()
{
    for (const Group& g : groups_) {
        bool any = false;
        for (const Entry& e : g.entries) {
            const bool visible = g.shown && !e.detached && !e.closed;
            e.button->setVisible(visible);
            any |= visible;
        }
        g.grip->setVisible(any);
    }
}

QString PanelIcons::title(const QString& id) const
{
    const Entry* e = find(id);
    return e ? e->panel.title : QString();
}

QWidget* PanelIcons::content(const QString& id) const
{
    const Entry* e = find(id);
    return e ? e->panel.content : nullptr;
}

bool PanelIcons::isDetached(const QString& id) const
{
    const Entry* e = find(id);
    return e && e->detached;
}

QWidget* PanelIcons::take(const QString& id)
{
    Entry* e = find(id);
    if (!e) return nullptr;
    if (e->detached) return e->panel.content;
    close();
    e->detached = true;
    if (stack_) stack_->removeWidget(e->panel.content);
    updateVisibility();
    return e->panel.content;
}

void PanelIcons::restore(const QString& id)
{
    int group = -1;
    Entry* e = find(id, &group);
    if (!e || !e->detached) return;
    e->detached = e->closed = false;
    e->panel.content->hide();
    e->panel.content->setParent(this);
    groups_[static_cast<size_t>(group)].shown = true; // revenu dans la colonne : son icône s'y voit
    updateVisibility();
}

void PanelIcons::reveal(const QString& id)
{
    int group = -1;
    Entry* e = find(id, &group);
    if (!e || e->detached) return;
    Group& g = groups_[static_cast<size_t>(group)];
    // Un groupe qui revient revient entier
    if (!g.shown)
        for (Entry& other : g.entries) other.closed = false;
    g.shown = true;
    e->closed = false;
    updateVisibility();
}

void PanelIcons::closePanels(const QStringList& ids)
{
    if (ids.contains(open_)) close();
    for (Group& g : groups_) {
        for (Entry& e : g.entries) e.closed = e.closed || ids.contains(e.panel.id);
        // Toutes ses icônes fermées : le groupe est masqué, comme par l'espace de travail
        if (std::ranges::all_of(g.entries, [](const Entry& e) { return e.closed; })) g.shown = false;
    }
    updateVisibility();
}

QStringList PanelIcons::closedPanels() const
{
    QStringList out;
    for (const Group& g : groups_)
        for (const Entry& e : g.entries)
            if (!e.detached && (e.closed || !g.shown)) out << e.panel.id;
    return out;
}

bool PanelIcons::isRevealed(const QString& id) const
{
    int group = -1;
    const Entry* e = find(id, &group);
    return e && !e->detached && !e->closed && groups_[static_cast<size_t>(group)].shown;
}

// Un appui sur une icône ou un onglet du volet, puis un déplacement de plus de la distance de glisser : le
// panneau sort de la colonne
bool PanelIcons::trackDrag(QObject* watched, QEvent* event)
{
    const auto type = event->type();
    if (type != QEvent::MouseButtonPress && type != QEvent::MouseMove && type != QEvent::MouseButtonRelease) return false;
    QWidget* source = nullptr;
    QString id;
    if (tabs_ && watched == tabs_) {
        source = tabs_;
    } else {
        for (const Group& g : groups_)
            for (const Entry& e : g.entries)
                if (watched == e.button) {
                    source = e.button;
                    id = e.panel.id;
                }
    }
    if (!source) return false;
    auto* m = static_cast<QMouseEvent*>(event);
    if (type == QEvent::MouseButtonPress) {
        pressed_.clear();
        if (m->button() != Qt::LeftButton || !dragEnabled_) return false;
        if (source == tabs_) {
            const int i = tabs_->tabAt(m->position().toPoint());
            if (i < 0) return false;
            id = tabs_->tabData(i).toString();
        }
        pressed_ = id;
        pressPos_ = m->globalPosition().toPoint();
        return false;
    }
    if (type == QEvent::MouseButtonRelease) {
        pressed_.clear();
        return false;
    }
    if (pressed_.isEmpty() || !(m->buttons() & Qt::LeftButton)) return false;
    if ((m->globalPosition().toPoint() - pressPos_).manhattanLength() < QApplication::startDragDistance()) return false;
    id = pressed_;
    pressed_.clear();
    if (auto* b = qobject_cast<QToolButton*>(source)) b->setDown(false);
    emit dragOut(id, pressPos_);
    return true;
}

QStringList PanelIcons::shown() const
{
    QStringList out;
    for (const Group& g : groups_)
        for (const Entry& e : g.entries)
            if (!e.button->isHidden()) out << e.panel.id;
    return out;
}

QStringList PanelIcons::allPanels() const
{
    QStringList out;
    for (const Group& g : groups_)
        for (const Entry& e : g.entries) out << e.panel.id;
    return out;
}

void PanelIcons::close()
{
    if (open_.isEmpty()) return;
    open_.clear();
    if (flyout_) flyout_->hide();
    if (grown_ && grown_ == window()) grown_->resize(grownFrom_);
    grown_ = nullptr;
    for (const Group& g : groups_)
        for (const Entry& e : g.entries) e.button->setChecked(false);
    qApp->removeEventFilter(this);
    emit openChanged(QString());
}

// Un nom saisi dans une liste : Échap y abandonne la saisie et laisse le volet ouvert
static bool namesInPlace(const QWidget* w)
{
    const QWidget* view = w->parentWidget() ? w->parentWidget()->parentWidget() : nullptr;
    const auto* list = qobject_cast<const QAbstractItemView*>(view);
    return list && list->viewport() == w->parentWidget();
}

// Volet ouvert : un clic hors du volet et de la colonne, ou Échap, le referme
// Échap pendant un geste dans l'image abandonne le geste, pas le volet (PhotoCraft #11729 : poser un échantillonnage ouvre Infos)
static bool gestureOn(const QObject* watched)
{
    const auto* canvas = qobject_cast<const CanvasWidget*>(watched);
    return canvas && canvas->pointerBusy();
}

bool PanelIcons::eventFilter(QObject* watched, QEvent* event)
{
    if (trackDrag(watched, event)) return true;
    if (event->type() == QEvent::MouseButtonPress && watched->isWidgetType()) {
        auto* w = static_cast<QWidget*>(watched);
        const bool inside = w == flyout_ || w == this || (flyout_ && flyout_->isAncestorOf(w)) || isAncestorOf(w);
        // Dans une fenêtre flottante, un clic dans la fenêtre principale le referme aussi
        const QWidget* host = window()->parentWidget() ? window()->parentWidget()->window() : nullptr;
        if (autoCollapse_ && !inside && (w->window() == window() || w->window() == host)) close();
    } else if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape && flyout()
               && watched->isWidgetType() && (static_cast<QWidget*>(watched)->window() == window() || static_cast<QWidget*>(watched)->window() == flyout_)
               && !namesInPlace(static_cast<QWidget*>(watched)) && !gestureOn(watched)) {
        close();
        return true;
    } else if (event->type() == QEvent::Close && watched == flyout_) {
        close();
        return true;
    } else if ((event->type() == QEvent::WindowActivate || event->type() == QEvent::Show) && watched != flyout_ && watched->isWidgetType()
               && static_cast<QWidget*>(watched)->windowType() == Qt::Tool && !lifting_) {
        // Une fenêtre flottante vient devant : le volet repasse au-dessus
        lifting_ = true;
        QTimer::singleShot(0, this, [this] {
            lifting_ = false;
            lift();
        });
    } else if (((event->type() == QEvent::Resize || (event->type() == QEvent::Move && flyout_ && flyout_->isWindow())) && watched == window()) ||
               (event->type() == QEvent::LayoutRequest && stack_ && watched == stack_->currentWidget())) {
        // Le contenu peut grandir une fois ouvert, par exemple en vue étendue de l'histogramme.
        place();
    }
    return QWidget::eventFilter(watched, event);
}

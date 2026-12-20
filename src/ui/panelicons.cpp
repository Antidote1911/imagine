#include "panelicons.h"

#include "icons.h"

#include <QApplication>
#include <algorithm>
#include <QFrame>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QStackedWidget>
#include <QTabBar>
#include <QToolButton>
#include <QVBoxLayout>

PanelIcons::PanelIcons(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("panelIcons"));
    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet(QStringLiteral(
        "#panelIcons { background: #323232; }"
        "#panelIcons QToolButton { border: none; border-radius: 4px; padding: 0; }"
        "#panelIcons QToolButton:hover { background: #424242; }"
        "#panelIcons QToolButton:checked { background: #525252; }"));
    setFixedWidth(36);
    auto* l = new QVBoxLayout(this);
    l->setContentsMargins(3, 4, 3, 4);
    l->setSpacing(2);
    l->addStretch(1);
}

void PanelIcons::addGroup(const std::vector<Panel>& panels)
{
    auto* l = static_cast<QVBoxLayout*>(layout());
    int at = l->count() - 1; // avant le ressort
    // Poignée du groupe, comme les traits au-dessus de chaque groupe d'icônes de Photoshop
    auto* grip = new QLabel;
    grip->setPixmap(icons::pixmap(QStringLiteral("grip-horizontal"), 14, QColor(100, 100, 100)));
    grip->setAlignment(Qt::AlignCenter);
    grip->setFixedHeight(groups_ ? 16 : 12);
    l->insertWidget(at++, grip);
    grips_.push_back(grip);
    for (const Panel& p : panels) {
        auto* b = new QToolButton;
        b->setIcon(icons::get(p.icon));
        b->setIconSize(QSize(18, 18));
        b->setFixedSize(30, 30);
        b->setCheckable(true);
        b->setToolTip(p.title);
        b->setAccessibleName(p.title);
        const QString id = p.id;
        connect(b, &QToolButton::clicked, this, [this, id] { toggle(id); });
        b->installEventFilter(this); // glisser l'icône hors de la colonne
        l->insertWidget(at++, b, 0, Qt::AlignHCenter);
        entries_.push_back({p, groups_, b});
        p.content->hide();
        p.content->setParent(this); // gardé ici tant que le volet n'est pas ouvert
    }
    ++groups_;
    groupShown_.push_back(true);
}

const PanelIcons::Entry* PanelIcons::find(const QString& id) const
{
    for (const Entry& e : entries_)
        if (e.panel.id == id) return &e;
    return nullptr;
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
    const Entry* entry = find(id);
    if (!entry || entry->detached) return;
    if (!flyout_) {
        // Volet posé sur la fenêtre, au-dessus des panneaux : bande d'onglets, puis le contenu du panneau
        flyout_ = new QFrame(window());
        flyout_->setObjectName(QStringLiteral("panelFlyout"));
        flyout_->setStyleSheet(QStringLiteral(
            "#panelFlyout { background: #323232; border: 1px solid #1e1e1e; }"
            "#panelFlyout QTabBar { background: #1e1e1e; }"
            "#panelFlyout QTabBar::tab { background: #1e1e1e; color: #808080; padding: 5px 10px; margin: 0; }"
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
                for (const Entry& other : entries_) other.button->setChecked(other.panel.id == tabId);
                emit openChanged(tabId);
            }
        });
    }
    // Les onglets du groupe de ce panneau
    const QSignalBlocker block(tabs_);
    while (tabs_->count()) tabs_->removeTab(0);
    for (const Entry& e : entries_) {
        if (e.group != entry->group || e.detached) continue;
        if (stack_->indexOf(e.panel.content) < 0) stack_->addWidget(e.panel.content);
        const int i = tabs_->addTab(e.panel.title);
        tabs_->setTabData(i, e.panel.id);
        if (e.panel.id == id) tabs_->setCurrentIndex(i);
    }
    stack_->setCurrentWidget(entry->panel.content);
    entry->panel.content->show();
    open_ = id;
    for (const Entry& e : entries_) e.button->setChecked(e.panel.id == id);
    place();
    flyout_->show();
    flyout_->raise();
    qApp->installEventFilter(this);
    emit openChanged(id);
}

// Le volet s'ouvre à gauche de la colonne, son haut à la hauteur de l'icône, sans sortir de la fenêtre
void PanelIcons::place()
{
    const Entry* entry = find(open_);
    if (!flyout_ || !entry) return;
    QWidget* w = window();
    const QSize hint = entry->panel.content->sizeHint().expandedTo(entry->panel.content->minimumSize()); // un panneau peut demander plus
    int tabsWidth = 0; // tous les onglets visibles, sans flèches de défilement
    for (int i = 0; i < tabs_->count(); ++i) tabsWidth += tabs_->tabRect(i).width();
    const int margin = 2 + 2 * flyout_->frameWidth();
    const int width = std::max({260, hint.width() + margin, tabsWidth + margin});
    const int height = std::clamp(hint.height() + tabs_->sizeHint().height() + margin, 240, std::max(240, w->height() - 40));
    const QPoint column = mapTo(w, QPoint(0, 0));
    int top = entry->button->mapTo(w, QPoint(0, 0)).y();
    top = std::max(0, std::min(top, w->height() - height - 4));
    flyout_->setGeometry(column.x() - width - 1, top, width, height);
}

void PanelIcons::setShown(const QStringList& ids)
{
    std::vector<bool> groups(static_cast<size_t>(groups_), false);
    for (const Entry& e : entries_)
        if (ids.contains(e.panel.id)) groups[static_cast<size_t>(e.group)] = true;
    if (!open_.isEmpty())
        if (const Entry* e = find(open_); e && !groups[static_cast<size_t>(e->group)]) close();
    groupShown_ = groups;
    updateVisibility();
}

// Une icône est visible si son groupe est montré et que le panneau n'est pas sorti de la colonne ; la poignée
// d'un groupe, s'il lui reste une icône
void PanelIcons::updateVisibility()
{
    std::vector<bool> any(static_cast<size_t>(groups_), false);
    for (const Entry& e : entries_) {
        const bool visible = groupShown_[static_cast<size_t>(e.group)] && !e.detached;
        e.button->setVisible(visible);
        if (visible) any[static_cast<size_t>(e.group)] = true;
    }
    for (int g = 0; g < groups_; ++g) grips_[static_cast<size_t>(g)]->setVisible(any[static_cast<size_t>(g)]);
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
    auto it = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& e) { return e.panel.id == id; });
    if (it == entries_.end()) return nullptr;
    if (it->detached) return it->panel.content;
    close();
    it->detached = true;
    if (stack_) stack_->removeWidget(it->panel.content);
    updateVisibility();
    return it->panel.content;
}

void PanelIcons::restore(const QString& id)
{
    auto it = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& e) { return e.panel.id == id; });
    if (it == entries_.end() || !it->detached) return;
    it->detached = false;
    it->panel.content->hide();
    it->panel.content->setParent(this);
    groupShown_[static_cast<size_t>(it->group)] = true; // revenu dans la colonne : son icône s'y voit
    updateVisibility();
}

void PanelIcons::reveal(const QString& id)
{
    const Entry* e = find(id);
    if (!e || e->detached) return;
    groupShown_[static_cast<size_t>(e->group)] = true;
    updateVisibility();
}

bool PanelIcons::isRevealed(const QString& id) const
{
    const Entry* e = find(id);
    return e && !e->detached && groupShown_[static_cast<size_t>(e->group)];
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
        for (const Entry& e : entries_)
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
    for (const Entry& e : entries_)
        if (!e.button->isHidden()) out << e.panel.id;
    return out;
}

QStringList PanelIcons::allPanels() const
{
    QStringList out;
    for (const Entry& e : entries_) out << e.panel.id;
    return out;
}

void PanelIcons::close()
{
    if (open_.isEmpty()) return;
    open_.clear();
    if (flyout_) flyout_->hide();
    for (const Entry& e : entries_) e.button->setChecked(false);
    qApp->removeEventFilter(this);
    emit openChanged(QString());
}

// Volet ouvert : un clic hors du volet et de la colonne, ou Échap, le referme
bool PanelIcons::eventFilter(QObject* watched, QEvent* event)
{
    if (trackDrag(watched, event)) return true;
    if (event->type() == QEvent::MouseButtonPress && watched->isWidgetType()) {
        auto* w = static_cast<QWidget*>(watched);
        const bool inside = w == flyout_ || w == this || (flyout_ && flyout_->isAncestorOf(w)) || isAncestorOf(w);
        if (autoCollapse_ && !inside && w->window() == window()) close();
    } else if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape && flyout()
               && watched->isWidgetType() && static_cast<QWidget*>(watched)->window() == window()) {
        close();
        return true;
    } else if ((event->type() == QEvent::Resize && watched == window()) ||
               (event->type() == QEvent::LayoutRequest && stack_ && watched == stack_->currentWidget())) {
        // Le contenu peut grandir une fois ouvert, par exemple en vue étendue de l'histogramme.
        place();
    }
    return QWidget::eventFilter(watched, event);
}

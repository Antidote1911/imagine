#include "panelicons.h"

#include "icons.h"

#include <QApplication>
#include <QFrame>
#include <QKeyEvent>
#include <QLabel>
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
        l->insertWidget(at++, b, 0, Qt::AlignHCenter);
        entries_.push_back({p, groups_, b});
        p.content->hide();
        p.content->setParent(this); // gardé ici tant que le volet n'est pas ouvert
    }
    ++groups_;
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
    if (!entry) return;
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
        stack_ = new QStackedWidget;
        l->addWidget(tabs_);
        l->addWidget(stack_, 1);
        connect(tabs_, &QTabBar::currentChanged, this, [this](int i) {
            if (i < 0) return;
            const QString tabId = tabs_->tabData(i).toString();
            if (const Entry* e = find(tabId)) {
                stack_->setCurrentWidget(e->panel.content);
                open_ = tabId;
                for (const Entry& other : entries_) other.button->setChecked(other.panel.id == tabId);
                emit openChanged(tabId);
            }
        });
    }
    // Les onglets du groupe de ce panneau
    const QSignalBlocker block(tabs_);
    while (tabs_->count()) tabs_->removeTab(0);
    for (const Entry& e : entries_) {
        if (e.group != entry->group) continue;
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
    const int width = std::max({260, hint.width() + 2, tabsWidth + 4});
    const int height = std::clamp(hint.height() + tabs_->sizeHint().height() + 2, 240, std::max(240, w->height() - 40));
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
    for (const Entry& e : entries_) e.button->setVisible(groups[static_cast<size_t>(e.group)]);
    for (int g = 0; g < groups_; ++g) grips_[static_cast<size_t>(g)]->setVisible(groups[static_cast<size_t>(g)]);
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
    if (event->type() == QEvent::MouseButtonPress && watched->isWidgetType()) {
        auto* w = static_cast<QWidget*>(watched);
        const bool inside = w == flyout_ || w == this || (flyout_ && flyout_->isAncestorOf(w)) || isAncestorOf(w);
        if (!inside && w->window() == window()) close();
    } else if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape && flyout()) {
        close();
        return true;
    } else if (event->type() == QEvent::Resize && watched == window()) {
        place();
    }
    return QWidget::eventFilter(watched, event);
}

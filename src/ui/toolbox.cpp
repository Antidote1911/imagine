#include "toolbox.h"

#include "toolflyout.h"
#include "colorwell.h"
#include "icons.h"

#include <QActionGroup>
#include <QApplication>
#include <QButtonGroup>
#include <QFrame>
#include <QSettings>
#include <QResizeEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>

#include <algorithm>
#include <set>

// ---------------------------------------------------------------- disposition

ToolbarLayout ToolbarLayout::defaults()
{
    ToolbarLayout l;
    l.groups = toolGroups();
    return l;
}

void ToolBox::showOneColumn()
{
    if (preferredColumns_ == 2) columnsButton_->click();
}

ToolbarLayout ToolbarLayout::load()
{
    const QSettings s;
    if (!s.contains(QStringLiteral("toolbar/groups"))) return defaults();
    ToolbarLayout l;
    std::set<Tool> seen, known;
    for (const auto& group : toolGroups()) known.insert(group.begin(), group.end());
    const auto take = [&](const QString& text) {
        std::vector<Tool> out;
        for (const QString& part : text.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
            bool ok = false;
            const int v = part.toInt(&ok);
            const Tool t = static_cast<Tool>(v);
            if (!ok || !known.count(t)) continue;
            if (seen.insert(t).second) out.push_back(t);
        }
        return out;
    };
    for (const QString& g : s.value(QStringLiteral("toolbar/groups")).toStringList())
        if (auto tools = take(g); !tools.empty()) l.groups.push_back(std::move(tools));
    l.extras = take(s.value(QStringLiteral("toolbar/extras")).toString());
    l.extrasKeysOff = s.value(QStringLiteral("toolbar/extrasKeysOff")).toBool();
    const QStringList hidden = s.value(QStringLiteral("toolbar/hidden")).toStringList();
    l.shown = {!hidden.contains(QLatin1String("more")), !hidden.contains(QLatin1String("colors")), !hidden.contains(QLatin1String("quickMask")),
               !hidden.contains(QLatin1String("screenMode"))};
    // Un outil que la disposition enregistrée ne connaît pas (nouvelle version) rejoint son groupe d'origine
    for (const auto& group : toolGroups())
        for (Tool t : group)
            if (!seen.count(t)) {
                bool placed = false;
                for (auto& g : l.groups)
                    for (Tool other : group)
                        if (!placed && std::find(g.begin(), g.end(), other) != g.end()) {
                            g.push_back(t);
                            placed = true;
                        }
                if (!placed) l.groups.push_back({t});
            }
    return l;
}

void ToolbarLayout::save() const
{
    QSettings s;
    if (*this == defaults()) {
        s.remove(QStringLiteral("toolbar/groups")); // les lettres des outils restent
        s.remove(QStringLiteral("toolbar/extras"));
        s.remove(QStringLiteral("toolbar/extrasKeysOff"));
        s.remove(QStringLiteral("toolbar/hidden"));
        return;
    }
    const auto text = [](const std::vector<Tool>& tools) {
        QStringList parts;
        for (Tool t : tools) parts << QString::number(static_cast<int>(t));
        return parts.join(QLatin1Char(','));
    };
    QStringList groups;
    for (const auto& g : this->groups) groups << text(g);
    s.setValue(QStringLiteral("toolbar/groups"), groups);
    s.setValue(QStringLiteral("toolbar/extras"), text(extras));
    if (extrasKeysOff) s.setValue(QStringLiteral("toolbar/extrasKeysOff"), true);
    else s.remove(QStringLiteral("toolbar/extrasKeysOff"));
    QStringList hidden;
    if (!shown.more) hidden << QStringLiteral("more");
    if (!shown.colors) hidden << QStringLiteral("colors");
    if (!shown.quickMask) hidden << QStringLiteral("quickMask");
    if (!shown.screenMode) hidden << QStringLiteral("screenMode");
    if (hidden.isEmpty()) s.remove(QStringLiteral("toolbar/hidden"));
    else s.setValue(QStringLiteral("toolbar/hidden"), hidden);
}

// ---------------------------------------------------------------- barre

namespace {
QFrame* toolDivider(QWidget* parent)
{
    auto* line = new QFrame(parent);
    line->setFrameShape(QFrame::HLine);
    line->setFixedHeight(5);
    line->setStyleSheet(QStringLiteral("color: #3c3c3c;"));
    return line;
}

// Petit triangle au coin d'une case qui a un volet
class CornerMark : public QWidget {
public:
    CornerMark(QToolButton* button, bool shown) : QWidget(button)
    {
        setObjectName(QStringLiteral("cornerMark"));
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setGeometry(button->width() - 8, button->height() - 8, 5, 5);
        setVisible(shown);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::ButtonText));
        p.drawPolygon(QPolygonF{QPointF(width(), 0), QPointF(width(), height()), QPointF(0, height())});
    }
};
} // namespace

ToolBox::ToolBox(ToolState* tools, QWidget* parent) : QToolBar(tr("Outils"), parent), tools_(tools)
{
    setObjectName(QStringLiteral("toolbox"));
    setMovable(false);
    setOrientation(Qt::Vertical);
    setIconSize({20, 20});

    // Une seule action extensible : la barre réorganise ses outils avant que Qt ne les envoie dans le débordement.
    groupsBox_ = new QWidget;
    groupsBox_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    groupButtons_ = new QButtonGroup(groupsBox_);
    addWidget(groupsBox_);
    preferredColumns_ = std::clamp(QSettings().value(QStringLiteral("toolbar/columns"), 1).toInt(), 1, 2);
    columnsButton_ = new QToolButton(groupsBox_);
    columnsButton_->setObjectName(QStringLiteral("toolbarColumns"));
    columnsButton_->setAutoRaise(true);
    columnsButton_->setFixedSize(32, 17);
    columnsButton_->setIconSize({14, 14});
    columnsButton_->setStyleSheet(QStringLiteral("QToolButton { padding: 0; }"));
    const auto refreshArrow = [this] {
        const bool one = preferredColumns_ == 1;
        columnsButton_->setIcon(icons::get(one ? QStringLiteral("chevron-right") : QStringLiteral("chevron-left")));
        columnsButton_->setToolTip(one ? tr("Afficher sur deux colonnes") : tr("Afficher sur une colonne"));
        columnsButton_->setAccessibleName(columnsButton_->toolTip());
    };
    refreshArrow();
    connect(columnsButton_, &QToolButton::clicked, this, [this, refreshArrow] {
        preferredColumns_ = preferredColumns_ == 1 ? 2 : 1;
        QSettings().setValue(QStringLiteral("toolbar/columns"), preferredColumns_);
        refreshArrow();
        arrange();
    });
    // « … » : Modifier la barre d'outils, puis les outils supplémentaires
    extras_ = new QToolButton(groupsBox_);
    extras_->setObjectName(QStringLiteral("toolbarExtras"));
    extras_->setAutoRaise(true);
    extras_->setFixedSize(32, 28);
    extras_->setStyleSheet(QStringLiteral("QToolButton::menu-indicator { image: none; }"));
    extras_->setIconSize(iconSize());
    extras_->setMenu(new QMenu(extras_));
    // Un clic prend le dernier outil supplémentaire employé, sinon le premier ; le clic droit ouvre aussi la liste ; sans outil
    // supplémentaire, le clic ouvre Modifier la barre d'outils (PhotoCraft #14620)
    extras_->setPopupMode(QToolButton::DelayedPopup);
    connect(extras_, &QToolButton::clicked, this, [this] {
        if (layout_.extras.empty()) emit customizeRequested();
        else takeExtra();
    });
    extras_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(extras_, &QToolButton::customContextMenuRequested, this, [this] {
        if (!layout_.extras.empty()) takeExtra();
        extras_->showMenu();
    });
    extras_->installEventFilter(this);
    flyout_ = new ToolFlyout(this);
    new CornerMark(extras_, !groupsOnHover_);
    footerDivider_ = toolDivider(groupsBox_);
    well_ = new ColorWell(tools_, groupsBox_);
    const auto mode = [this](const char* icon, const QString& tip) {
        auto* b = new QToolButton(groupsBox_);
        b->setIcon(icons::get(QLatin1String(icon)));
        b->setToolTip(tip);
        b->setAutoRaise(true);
        b->setFixedSize(32, 30);
        return b;
    };
    quickMask_ = mode("circle-dot", {});
    quickMask_->installEventFilter(this);
    cardTimer_ = new QTimer(this);
    cardTimer_->setObjectName(QStringLiteral("toolCardTimer"));
    cardTimer_->setSingleShot(true);
    connect(cardTimer_, &QTimer::timeout, this, [this] {
        if (cardButton_ && cardButton_->isVisible() && cardButton_->isEnabled()) QToolTip::showText(QCursor::pos(), cardButton_->toolTip(), cardButton_);
    });
    quickMask_->setObjectName(QStringLiteral("quickMask"));
    quickMask_->setCheckable(true); // l'état et le clic passent par la commande Sélection › Mode Masque
    screenMode_ = mode("app-window", tr("Mode d'affichage (F)"));
    screenMode_->setObjectName(QStringLiteral("screenMode"));
    // Un clic passe au mode suivant, Maj + clic au précédent (PhotoCraft)
    connect(screenMode_, &QToolButton::clicked, this, [this] { emit screenModeClicked(QApplication::keyboardModifiers() & Qt::ShiftModifier); });
    // Son volet, au survol, au clic droit ou à l'appui prolongé : les trois modes, leur icône et la touche F (PhotoCraft #32154)
    {
        auto* menu = new QMenu(screenMode_);
        auto* one = new QActionGroup(menu);
        const std::pair<const char*, QString> modes[] = {{"app-window", tr("Mode d'affichage standard")},
                                                         {"panel-top", tr("Mode plein écran avec barre de menus")},
                                                         {"maximize", tr("Mode plein écran")}};
        for (int k = 0; k < 3; ++k) {
            QAction* a = menu->addAction(icons::get(QLatin1String(modes[k].first)), modes[k].second + QStringLiteral("\tF"));
            a->setCheckable(true);
            a->setChecked(k == 0);
            one->addAction(a);
            connect(a, &QAction::triggered, this, [this, k] { emit screenModeChosen(k); });
        }
        screenMode_->setMenu(menu);
        screenMode_->setPopupMode(QToolButton::DelayedPopup);
        screenMode_->setStyleSheet(QStringLiteral("QToolButton::menu-indicator { image: none; }"));
        screenMode_->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(screenMode_, &QToolButton::customContextMenuRequested, screenMode_, &QToolButton::showMenu);
        screenMode_->installEventFilter(this);
        new CornerMark(screenMode_, !groupsOnHover_);
    }
    groupsBox_->installEventFilter(this);
    layout_ = ToolbarLayout::load();
    rebuild();
}

void ToolBox::setToolbarLayout(const ToolbarLayout& layout)
{
    layout_ = layout;
    rebuild();
}

void ToolBox::setShown(ToolbarLayout::Shown shown)
{
    layout_.shown = shown;
    flyout_->close();
    arrange();
}

void ToolBox::setGroupsOnHover(bool on)
{
    groupsOnHover_ = on;
    // Les triangles des cases ne servent que si le survol n'ouvre pas les volets (PhotoCraft #28431)
    for (auto* mark : groupsBox_->findChildren<QWidget*>(QStringLiteral("cornerMark"))) mark->setVisible(!on);
    if (!on) flyout_->close();
}

void ToolBox::setScreenMode(int mode)
{
    QAction* now = screenMode_->menu()->actions().value(mode);
    now->setChecked(true);
    screenMode_->setIcon(now->icon()); // le mode en cours (PhotoCraft #32060)
}

void ToolBox::rebuild()
{
    flyout_->close();
    for (Group& g : groups_) {
        delete g.button;
        delete g.divider;
    }
    groups_.clear();
    groups_.reserve(layout_.groups.size());
    for (const std::vector<Tool>& members : layout_.groups) {
        // Outil montré : le premier du groupe, ou le premier qui fonctionne s'il y en a un
        const auto firstDone = std::find_if(members.begin(), members.end(), [](Tool t) { return toolInfo(t).done; });
        const bool anyDone = firstDone != members.end();
        auto* button = new QToolButton(groupsBox_);
        button->setCheckable(true);
        button->setAutoRaise(true);
        button->setEnabled(anyDone);
        button->setFixedSize(32, 28);
        button->setIconSize(iconSize());
        groupButtons_->addButton(button);
        groups_.push_back({members, anyDone ? *firstDone : members.front(), button});
        const size_t index = groups_.size() - 1;

        if (members.size() > 1) {
            auto* menu = new QMenu(button);
            for (Tool t : members) {
                const ToolInfo& info = toolInfo(t);
                QString text = toolName(t);
                if (const auto keys = toolBindings(t); !keys.isEmpty()) text += u'\t' + keys.join(QStringLiteral(" · "));
                QAction* a = menu->addAction(icons::get(QLatin1String(info.icon)), text);
                a->setEnabled(info.done);
                a->setCheckable(true);
                connect(a, &QAction::triggered, this, [this, t] { emit toolClicked(t); });
            }
            // La coche suit l'outil de la case, et non le dernier clic
            connect(menu, &QMenu::aboutToShow, this, [this, index, menu] {
                for (size_t k = 0; k < groups_[index].tools.size(); ++k) menu->actions()[static_cast<int>(k)]->setChecked(groups_[index].tools[k] == groups_[index].current);
            });
            button->setMenu(menu);
            button->setPopupMode(QToolButton::DelayedPopup);
        }
        button->setStyleSheet(QStringLiteral("QToolButton::menu-indicator { image: none; }"));
        new CornerMark(button, !groupsOnHover_); // même sur une case d'un seul outil
        // Un clic droit choisit aussi l'outil de la case (PhotoCraft #28433), puis ouvre sa liste
        button->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(button, &QToolButton::customContextMenuRequested, this, [this, index, button = QPointer(button)] {
            emit toolClicked(groups_[index].current);
            if (button && button->menu()) button->showMenu();
        });
        connect(button, &QToolButton::clicked, this, [this, index] {
            // Alt + clic : l'outil suivant de la case, en boucle (PhotoCraft #10301)
            const Group& g = groups_[index];
            Tool next = g.current;
            if (std::exchange(altClick_, false))
                for (size_t n = 0, i = static_cast<size_t>(std::ranges::find(g.tools, next) - g.tools.begin()); n < g.tools.size(); ++n)
                    if (next = g.tools[(i + n + 1) % g.tools.size()]; toolInfo(next).done) break;
            emit toolClicked(next);
        });
        button->installEventFilter(this);
        showGroupTool(groups_[index], groups_[index].current);
        if (QMenu* menu = button->menu()) {
            // Le bouton maintenu choisit son outil en ouvrant la liste (PhotoCraft #4453)
            connect(menu, &QMenu::aboutToShow, this, [this, index, button] {
                if (button->isDown()) emit toolClicked(groups_[index].current);
            });
            menu->setToolTipsVisible(richTooltips);
            for (int i = 0; i < static_cast<int>(members.size()); ++i) menu->actions()[i]->setToolTip(toolTip(members[static_cast<size_t>(i)]));
        }
        button->show();
        // La fin d'une section coupe la rangée, même quand sa dernière case est libre.
        if (std::find(members.begin(), members.end(), Tool::Move) != members.end() ||
            std::find(members.begin(), members.end(), Tool::Eyedropper) != members.end() ||
            std::find(members.begin(), members.end(), Tool::Dodge) != members.end() ||
            std::find(members.begin(), members.end(), Tool::Rectangle) != members.end())
            groups_.back().divider = toolDivider(groupsBox_);
    }
    // Le menu « … » : Modifier la barre d'outils…, puis les outils supplémentaires
    QMenu* menu = extras_->menu();
    menu->clear();
    connect(menu->addAction(tr("Modifier la barre d'outils…")), &QAction::triggered, this, &ToolBox::customizeRequested);
    if (!layout_.extras.empty()) {
        menu->addSection(tr("Outils supplémentaires"));
        for (Tool t : layout_.extras) {
            const ToolInfo& info = toolInfo(t);
            QString text = toolName(t);
            if (const auto keys = toolBindings(t); !keys.isEmpty()) text += u'\t' + keys.join(QStringLiteral(" · "));
            QAction* a = menu->addAction(icons::get(QLatin1String(info.icon)), text);
            a->setEnabled(info.done);
            connect(a, &QAction::triggered, this, [this, t] { emit toolClicked(t); });
        }
    }
    setCurrent(tools_->tool);
    arrange();
}

void ToolBox::arrange()
{
    // Mesurer et placer avec la même grille, de gauche à droite puis de haut en bas.
    // Les colonnes de plus ne changent jamais la préférence, même si la fenêtre est enregistrée ainsi.
    const int pitch = extras_->width() + 1;
    const auto grid = [&](int columns, bool dividers, bool place) {
        const QSize well = ColorWell::sizeFor(columns > 1);
        if (place) well_->setLarge(columns > 1);
        const int width = std::max(well.width(), columns * pitch - 1);
        const int left = (width - (columns * pitch - 1)) / 2;
        int y = 0, column = 0;
        const auto center = [&](QWidget* w) {
            if (place) w->move((width - w->width()) / 2, y);
            y += w->height() + 1;
        };
        const auto cell = [&](QToolButton* button) {
            if (place) button->move(left + column * pitch, y);
            if (++column == columns) {
                column = 0;
                y += button->height() + 1;
            }
        };
        const auto divider = [&](QWidget* line) {
            if (column) y += extras_->height() + 1;
            column = 0;
            if (place) line->setGeometry(0, y, width, line->height());
            y += line->height() + 1;
        };
        center(columnsButton_);
        for (const Group& g : groups_) {
            cell(g.button);
            if (!g.divider) continue;
            if (place) g.divider->setVisible(dividers);
            if (dividers) divider(g.divider);
        }
        const ToolbarLayout::Shown& shown = layout_.shown;
        if (place) {
            extras_->setVisible(shown.more);
            footerDivider_->setVisible(shown.colors || shown.quickMask || shown.screenMode);
            well_->setVisible(shown.colors);
            quickMask_->setVisible(shown.quickMask);
            screenMode_->setVisible(shown.screenMode);
        }
        if (shown.more) cell(extras_);
        if (shown.colors || shown.quickMask || shown.screenMode) divider(footerDivider_);
        if (shown.colors) {
            if (place) well_->move((width - well.width()) / 2, y);
            y += well.height() + 1;
        }
        if (columns == 1) {
            if (shown.quickMask) center(quickMask_);
            if (shown.screenMode) center(screenMode_);
        } else {
            // Le mode Masque a sa rangée, le mode d'affichage la suivante, au début des colonnes d'outils (PhotoCraft #32153)
            for (QToolButton* button : {quickMask_, screenMode_}) {
                if (button == quickMask_ ? !shown.quickMask : !shown.screenMode) continue;
                if (place) button->move(left, y);
                y += button->height() + 1;
            }
        }
        if (place && groupsBox_->width() != width) groupsBox_->setFixedWidth(width);
        return y - 1;
    };
    const int available = groupsBox_->height();
    const int limit = std::max(2, groupCount() + 1);
    // Fenêtre très basse : si même une rangée par section ne tient pas, rapprocher les sections.
    const bool dividers = grid(limit, true, false) <= available;
    int columns = preferredColumns_;
    while (columns < limit && grid(columns, dividers, false) > available) ++columns;
    grid(columns, dividers, true);
}

bool ToolBox::eventFilter(QObject* watched, QEvent* event)
{
    // Le volet du groupe s'ouvre dès que le pointeur arrive sur son bouton
    if (auto* button = qobject_cast<QToolButton*>(watched)) {
        if (event->type() == QEvent::Enter && groupsOnHover_ && button->menu()) emit button->menu()->aboutToShow(); // la coche de l'outil montré
        if (event->type() == QEvent::Enter && groupsOnHover_) flyout_->enter(button, button->menu());
        else if (event->type() == QEvent::Leave) flyout_->leave(button);
        if (flyout_->openedBy() == button && (event->type() == QEvent::ToolTip || event->type() == QEvent::HoverMove || event->type() == QEvent::Enter)) {
            cardTimer_->stop(); // ni carte ni libellé par-dessus le volet
            return event->type() == QEvent::ToolTip;
        }
    }
    // Bouton d'un groupe tenu puis quitté : sa liste s'ouvre sans attendre, et le relâchement sur une ligne choisit l'outil (PhotoCraft #2301)
    if (auto* button = qobject_cast<QToolButton*>(watched); button && event->type() == QEvent::MouseMove && button->isDown() && button->menu()) {
        const auto* e = static_cast<QMouseEvent*>(event);
        if ((e->buttons() & Qt::LeftButton) && !button->rect().contains(e->position().toPoint()) &&
            std::ranges::any_of(groups_, [&](const Group& g) { return g.button == button; })) {
            flyout_->close(true);
            cardTimer_->stop();
            button->setDown(false);
            button->menu()->popup(button->mapToGlobal(QPoint(button->width() + 1, 0)));
            return true;
        }
    }
    // La carte d'un outil attend que le pointeur s'arrête un moment ; un appui ou la sortie du bouton l'annule
    if (auto* button = qobject_cast<QToolButton*>(watched); button && richTooltips) {
        const auto type = event->type();
        const bool tool = std::ranges::any_of(groups_, [&](const Group& g) { return g.button == button; });
        if (tool && type == QEvent::ToolTip) return true;
        if (tool && (type == QEvent::Enter || type == QEvent::HoverMove)) {
            cardButton_ = button;
            if (!QToolTip::isVisible()) cardTimer_->start(kCardDelay);
        } else if (type == QEvent::Leave || type == QEvent::MouseButtonPress || type == QEvent::Hide) {
            cardTimer_->stop();
        }
    }
    if (watched == groupsBox_ && event->type() == QEvent::Resize &&
        static_cast<QResizeEvent*>(event)->oldSize().height() != groupsBox_->height())
        arrange();
    // Le second de deux clics rapides avec Alt passe aussi à l'outil suivant : ce n'est pas un double-clic
    if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonRelease || event->type() == QEvent::MouseButtonDblClick)
        altClick_ = static_cast<QMouseEvent*>(event)->modifiers() == Qt::AltModifier;
    if (event->type() == QEvent::MouseButtonDblClick && !altClick_ && static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton) {
        if (watched == quickMask_) {
            emit quickMaskDoubleClicked();
            return true;
        }
        for (const Group& g : groups_)
            if (g.button == watched && toolInfo(g.current).done) {
                emit toolDoubleClicked(g.current);
                // Hors de ceux qui changent la vue, le double-clic ouvre la liste de la case, l'outil coché (PhotoCraft #17745)
                if (QMenu* menu = g.button->menu(); menu && g.current != Tool::Hand && g.current != Tool::Zoom && g.current != Tool::RotateView) {
                    flyout_->close(true);
                    menu->popup(g.button->mapToGlobal(QPoint(g.button->width() + 1, 0)));
                }
                return true;
            }
    }
    return QToolBar::eventFilter(watched, event);
}

void ToolBox::showGroupTool(Group& g, Tool tool)
{
    g.current = tool;
    const ToolInfo& info = toolInfo(tool);
    g.button->setIcon(icons::get(QLatin1String(info.icon)));
    g.button->setToolTip(toolTip(tool));
}

QString ToolBox::toolTip(Tool tool)
{
    const auto keys = toolBindings(tool);
    if (!richTooltips) return keys.isEmpty() ? toolName(tool) : QStringLiteral("%1 (%2)").arg(toolName(tool), keys.join(QStringLiteral(" · ")));
    // Carte : le nom, la lettre dans une pastille, puis une ligne sur ce que fait l'outil
    QString card = QStringLiteral("<p style='white-space:pre'><b>%1</b>").arg(toolName(tool).toHtmlEscaped());
    for (const auto& key : keys) card += QStringLiteral("&nbsp;&nbsp;<span style='background-color:#5a5a5a; color:#ffffff'>&nbsp;%1&nbsp;</span>").arg(key);
    return card + QStringLiteral("</p><p>%1</p>").arg(toolAbout(tool).toHtmlEscaped());
}

void ToolBox::refreshTips()
{
    for (Group& g : groups_) {
        showGroupTool(g, g.current);
        if (QMenu* menu = g.button->menu()) {
            // Les lignes du menu déroulant montrent aussi la carte
            menu->setToolTipsVisible(richTooltips);
            const QList<QAction*> actions = menu->actions();
            for (int i = 0; i < actions.size() && i < static_cast<int>(g.tools.size()); ++i) actions[i]->setToolTip(toolTip(g.tools[static_cast<size_t>(i)]));
        }
    }
}

QToolButton* ToolBox::buttonOf(Tool tool, bool& front) const
{
    for (const Group& g : groups_)
        if (std::find(g.tools.begin(), g.tools.end(), tool) != g.tools.end()) {
            front = g.current == tool;
            return g.button;
        }
    if (std::ranges::find(layout_.extras, tool) != layout_.extras.end()) {
        front = tools_->tool == tool;
        return extras_;
    }
    return nullptr;
}

void ToolBox::setCurrent(Tool tool)
{
    std::erase(recent_, tool);
    recent_.insert(recent_.begin(), tool);
    for (Group& g : groups_) {
        if (std::find(g.tools.begin(), g.tools.end(), tool) == g.tools.end()) continue;
        showGroupTool(g, tool);
        g.button->setChecked(true);
    }
    // « … » montre l'outil supplémentaire en main, enfoncé ; aucune autre case ne l'est
    const bool extra = std::ranges::find(layout_.extras, tool) != layout_.extras.end();
    extras_->setCheckable(extra);
    extras_->setChecked(extra);
    extras_->setIcon(icons::get(extra ? QLatin1String(toolInfo(tool).icon) : QLatin1String("ellipsis")));
    extras_->setToolTip(extra ? toolTip(tool) : tr("Modifier la barre d'outils"));
    if (extra)
        if (QAbstractButton* on = groupButtons_->checkedButton()) {
            groupButtons_->setExclusive(false);
            on->setChecked(false);
            groupButtons_->setExclusive(true);
        }
}

void ToolBox::takeExtra()
{
    const auto extra = [this](Tool t) { return toolInfo(t).done && std::ranges::find(layout_.extras, t) != layout_.extras.end(); };
    auto t = std::ranges::find_if(recent_, extra);
    if (t == recent_.end()) {
        t = std::ranges::find_if(layout_.extras, extra);
        if (t == layout_.extras.end()) return;
    }
    emit toolClicked(*t);
    extras_->setChecked(extras_->isCheckable()); // un second clic ne le relève pas
}

void ToolBox::setRecentTools(const std::vector<Tool>& recent)
{
    recent_ = recent;
    for (Group& g : groups_)
        if (const auto t = std::ranges::find_if(recent_, [&](Tool r) { return toolInfo(r).done && std::ranges::find(g.tools, r) != g.tools.end(); }); t != recent_.end())
            showGroupTool(g, *t);
    setCurrent(tools_->tool);
}

void ToolBox::lend(std::optional<Tool> shown)
{
    const auto with = [this](Tool t) { return std::ranges::find_if(groups_, [t](const Group& g) { return std::ranges::count(g.tools, t) > 0; }); };
    if (const auto g = lentOver_ ? with(*lentOver_) : groups_.end(); g != groups_.end()) showGroupTool(*g, *lentOver_);
    lentOver_.reset();
    if (const auto g = shown ? with(*shown) : groups_.end(); g != groups_.end()) {
        lentOver_ = g->current;
        showGroupTool(*g, *shown);
        g->button->setChecked(true);
    } else if (!shown) setCurrent(tools_->tool); // l'outil en main peut être un outil supplémentaire, montré par « … »
}

void ToolBox::showDefaults()
{
    recent_.clear();
    for (Group& g : groups_) showGroupTool(g, g.tools.front());
    setCurrent(tools_->tool); // l'outil en main reste montré
}

void ToolBox::selectByKey(char key, bool cycle)
{
    // Tous les outils de la lettre, dans l'ordre de la barre puis des outils supplémentaires
    std::vector<Tool> usable;
    std::optional<Tool> last;
    const auto take = [&](const std::vector<Tool>& tools) {
        for (Tool t : tools)
            if (toolInfo(t).done && toolBindings(t).contains(QString(QLatin1Char(key)))) usable.push_back(t);
    };
    for (const Group& g : groups_) {
        take(g.tools);
        if (!last && std::find(usable.begin(), usable.end(), g.current) != usable.end()) last = g.current;
    }
    const size_t visible = usable.size();
    take(layout_.extras);
    const auto of = [&usable](Tool t) { return std::find(usable.begin(), usable.end(), t); };
    const auto newest = [&](size_t count) -> std::optional<Tool> { // le dernier employé des count premiers
        for (Tool t : recent_)
            if (of(t) < usable.begin() + static_cast<std::ptrdiff_t>(count)) return t;
        return {};
    };
    if (layout_.extrasKeysOff || !layout_.shown.more) {
        const auto shown = usable.begin() + static_cast<std::ptrdiff_t>(visible);
        const auto now = of(tools_->tool), remembered = [&] { const auto t = newest(usable.size()); return t ? of(*t) : usable.end(); }();
        // D'un outil d'une autre lettre : rien quand le dernier employé est masqué
        if (!cycle && now == usable.end() && remembered >= shown && remembered != usable.end()) return;
        // D'un outil masqué de cette lettre : le dernier outil montré, ou le premier avec Maj
        if (visible && now != usable.end() && now >= shown) {
            emit toolSelected(cycle ? usable.front() : newest(visible).value_or(last.value_or(usable.front())));
            return;
        }
        usable.resize(visible);
    }
    if (usable.empty()) return;
    if (const auto t = newest(usable.size())) last = t;
    const auto it = of(tools_->tool);
    Tool next = last.value_or(usable.front());
    if (it != usable.end()) next = cycle || !shiftKeyForSwitch ? *(it + 1 == usable.end() ? usable.begin() : it + 1) : *it;
    emit toolSelected(next);
}

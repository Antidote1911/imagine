#include "toolbox.h"

#include "colorwell.h"
#include "icons.h"

#include <QButtonGroup>
#include <QFrame>
#include <QSettings>
#include <QVBoxLayout>
#include <QMenu>
#include <QMouseEvent>
#include <QToolButton>

#include <algorithm>
#include <set>

// ---------------------------------------------------------------- disposition

ToolbarLayout ToolbarLayout::defaults()
{
    return {toolGroups(), {}};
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
}

// ---------------------------------------------------------------- barre

ToolBox::ToolBox(ToolState* tools, QWidget* parent) : QToolBar(tr("Outils"), parent), tools_(tools)
{
    setObjectName(QStringLiteral("toolbox"));
    setMovable(false);
    setOrientation(Qt::Vertical);
    setIconSize({20, 20});

    // Les groupes dans une boîte reconstruite quand la disposition change
    groupsBox_ = new QWidget;
    groupsLayout_ = new QVBoxLayout(groupsBox_);
    groupsLayout_->setContentsMargins(0, 0, 0, 0);
    groupsLayout_->setSpacing(1);
    addWidget(groupsBox_);
    // « … » : Modifier la barre d'outils, puis les outils supplémentaires
    extras_ = new QToolButton;
    extras_->setObjectName(QStringLiteral("toolbarExtras"));
    extras_->setIcon(icons::get(QStringLiteral("ellipsis")));
    extras_->setToolTip(tr("Modifier la barre d'outils"));
    extras_->setAutoRaise(true);
    extras_->setFixedSize(32, 28);
    extras_->setPopupMode(QToolButton::InstantPopup);
    extras_->setStyleSheet(QStringLiteral("QToolButton::menu-indicator { image: none; }"));
    extras_->setMenu(new QMenu(extras_));
    addWidget(extras_);

    addSeparator();
    well_ = new ColorWell(tools_);
    addWidget(well_);
    addSeparator();
    const auto mode = [this](const char* icon, const QString& tip) {
        auto* b = new QToolButton;
        b->setIcon(icons::get(QLatin1String(icon)));
        b->setToolTip(tip);
        b->setAutoRaise(true);
        b->setFixedSize(32, 30);
        addWidget(b);
        return b;
    };
    quickMask_ = mode("circle-dot", {});
    quickMask_->installEventFilter(this);
    quickMask_->setObjectName(QStringLiteral("quickMask"));
    quickMask_->setCheckable(true); // l'état et le clic passent par la commande Sélection › Mode Masque
    mode("monitor", tr("Mode d'affichage (F)"))->setEnabled(false); // pas encore fait
    layout_ = ToolbarLayout::load();
    rebuild();
}

void ToolBox::setToolbarLayout(const ToolbarLayout& layout)
{
    layout_ = layout;
    rebuild();
}

void ToolBox::rebuild()
{
    for (Group& g : groups_) delete g.button;
    groups_.clear();
    while (QLayoutItem* item = groupsLayout_->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    auto* exclusive = new QButtonGroup(groupsBox_);
    groups_.reserve(layout_.groups.size());
    for (const std::vector<Tool>& members : layout_.groups) {
        // Outil montré : le premier du groupe, ou le premier qui fonctionne s'il y en a un
        const auto firstDone = std::find_if(members.begin(), members.end(), [](Tool t) { return toolInfo(t).done; });
        const bool anyDone = firstDone != members.end();
        auto* button = new QToolButton;
        button->setCheckable(true);
        button->setAutoRaise(true);
        button->setEnabled(anyDone);
        button->setFixedSize(32, 28);
        button->setIconSize(iconSize());
        exclusive->addButton(button);
        groups_.push_back({members, anyDone ? *firstDone : members.front(), button});
        const size_t index = groups_.size() - 1;

        if (members.size() > 1) {
            auto* menu = new QMenu(button);
            for (Tool t : members) {
                const ToolInfo& info = toolInfo(t);
                QString text = toolName(t);
                if (const char key = toolKey(t)) text += QStringLiteral("\t%1").arg(QLatin1Char(key));
                QAction* a = menu->addAction(icons::get(QLatin1String(info.icon)), text);
                a->setEnabled(info.done);
                connect(a, &QAction::triggered, this, [this, t] { emit toolClicked(t); });
            }
            button->setMenu(menu);
            button->setPopupMode(QToolButton::DelayedPopup);
            button->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(button, &QToolButton::customContextMenuRequested, button, &QToolButton::showMenu);
        }
        connect(button, &QToolButton::clicked, this, [this, index] { emit toolClicked(groups_[index].current); });
        button->installEventFilter(this);
        showGroupTool(groups_[index], groups_[index].current);
        if (QMenu* menu = button->menu()) {
            menu->setToolTipsVisible(richTooltips);
            for (int i = 0; i < static_cast<int>(members.size()); ++i) menu->actions()[i]->setToolTip(toolTip(members[static_cast<size_t>(i)]));
        }
        groupsLayout_->addWidget(button);
        // Séparateurs de Photoshop : après la sélection et le recadrage, la retouche et la peinture, le vectoriel
        if (std::find(members.begin(), members.end(), Tool::Eyedropper) != members.end() ||
            std::find(members.begin(), members.end(), Tool::Dodge) != members.end() ||
            std::find(members.begin(), members.end(), Tool::Rectangle) != members.end()) {
            auto* line = new QFrame;
            line->setFrameShape(QFrame::HLine);
            line->setFixedHeight(5);
            line->setStyleSheet(QStringLiteral("color: #3c3c3c;"));
            groupsLayout_->addWidget(line);
        }
    }
    // Le menu « … » : Modifier la barre d'outils…, puis les outils supplémentaires
    QMenu* menu = extras_->menu();
    menu->clear();
    connect(menu->addAction(tr("Modifier la barre d'outils…")), &QAction::triggered, this, &ToolBox::customizeRequested);
    if (!layout_.extras.empty()) {
        menu->addSection(tr("Outils supplémentaires"));
        for (Tool t : layout_.extras) {
            const ToolInfo& info = toolInfo(t);
            QAction* a = menu->addAction(icons::get(QLatin1String(info.icon)), toolName(t));
            a->setEnabled(info.done);
            connect(a, &QAction::triggered, this, [this, t] { emit toolClicked(t); });
        }
    }
    setCurrent(tools_->tool);
}

bool ToolBox::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::MouseButtonDblClick && static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton) {
        if (watched == quickMask_) {
            emit quickMaskDoubleClicked();
            return true;
        }
        for (const Group& g : groups_)
            if (g.button == watched && toolInfo(g.current).done) {
                emit toolDoubleClicked(g.current);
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
    const char key = toolKey(tool);
    if (!richTooltips) return key ? QStringLiteral("%1 (%2)").arg(toolName(tool)).arg(QLatin1Char(key)) : toolName(tool);
    // Carte : le nom, la lettre dans une pastille, puis une ligne sur ce que fait l'outil
    QString card = QStringLiteral("<p style='white-space:pre'><b>%1</b>").arg(toolName(tool).toHtmlEscaped());
    if (key) card += QStringLiteral("&nbsp;&nbsp;<span style='background-color:#5a5a5a; color:#ffffff'>&nbsp;%1&nbsp;</span>").arg(QLatin1Char(key));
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

void ToolBox::setCurrent(Tool tool)
{
    for (Group& g : groups_) {
        if (std::find(g.tools.begin(), g.tools.end(), tool) == g.tools.end()) continue;
        showGroupTool(g, tool);
        g.button->setChecked(true);
    }
}

void ToolBox::selectByKey(char key, bool cycle)
{
    // Tous les outils de la lettre, dans l'ordre de la barre puis des outils supplémentaires
    std::vector<Tool> usable;
    std::optional<Tool> last;
    const auto take = [&](const std::vector<Tool>& tools) {
        for (Tool t : tools)
            if (toolInfo(t).done && toolKey(t) == key) usable.push_back(t);
    };
    for (const Group& g : groups_) {
        take(g.tools);
        if (!last && std::find(usable.begin(), usable.end(), g.current) != usable.end()) last = g.current;
    }
    take(layout_.extras);
    if (usable.empty()) return;
    const auto it = std::find(usable.begin(), usable.end(), tools_->tool);
    Tool next = last.value_or(usable.front());
    if (it != usable.end()) next = cycle || !shiftKeyForSwitch ? *(it + 1 == usable.end() ? usable.begin() : it + 1) : *it;
    emit toolSelected(next);
}

#include "toolbox.h"

#include "colorwell.h"
#include "icons.h"

#include <QButtonGroup>
#include <QMenu>
#include <QToolButton>

#include <algorithm>

ToolBox::ToolBox(ToolState* tools, QWidget* parent) : QToolBar(tr("Outils"), parent), tools_(tools)
{
    setObjectName(QStringLiteral("toolbox"));
    setMovable(false);
    setOrientation(Qt::Vertical);
    setIconSize({20, 20});

    auto* exclusive = new QButtonGroup(this);
    groups_.reserve(toolGroups().size());
    for (const std::vector<Tool>& members : toolGroups()) {
        // Outil montré : le premier du groupe, ou le premier qui fonctionne s'il y en a un
        const auto firstDone = std::find_if(members.begin(), members.end(), [](Tool t) { return toolInfo(t).done; });
        const bool anyDone = firstDone != members.end();
        auto* button = new QToolButton;
        button->setCheckable(true);
        button->setAutoRaise(true);
        button->setEnabled(anyDone);
        button->setFixedSize(32, 28);
        exclusive->addButton(button);
        groups_.push_back({members, anyDone ? *firstDone : members.front(), button});
        const size_t index = groups_.size() - 1;

        if (members.size() > 1) {
            auto* menu = new QMenu(button);
            for (Tool t : members) {
                const ToolInfo& info = toolInfo(t);
                QString text = toolName(t);
                if (info.key) text += QStringLiteral("\t%1").arg(QLatin1Char(info.key));
                QAction* a = menu->addAction(icons::get(QLatin1String(info.icon)), text);
                a->setEnabled(info.done);
                connect(a, &QAction::triggered, this, [this, t] { emit toolSelected(t); });
            }
            button->setMenu(menu);
            button->setPopupMode(QToolButton::DelayedPopup);
            button->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(button, &QToolButton::customContextMenuRequested, button, &QToolButton::showMenu);
        }
        connect(button, &QToolButton::clicked, this, [this, index] { emit toolSelected(groups_[index].current); });
        showGroupTool(groups_[index], groups_[index].current);
        addWidget(button);
        // Séparateurs de Photoshop : après la sélection et le recadrage, la retouche et la peinture, le vectoriel
        if (members.front() == Tool::Eyedropper || members.front() == Tool::Dodge || members.front() == Tool::Rectangle) addSeparator();
    }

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
        b->setEnabled(false); // pas encore fait
        addWidget(b);
    };
    mode("circle-dot", tr("Mode Masque (Q)"));
    mode("monitor", tr("Mode d'affichage (F)"));
    setCurrent(tools_->tool);
}

void ToolBox::showGroupTool(Group& g, Tool tool)
{
    g.current = tool;
    const ToolInfo& info = toolInfo(tool);
    g.button->setIcon(icons::get(QLatin1String(info.icon)));
    g.button->setToolTip(info.key ? QStringLiteral("%1 (%2)").arg(toolName(tool)).arg(QLatin1Char(info.key)) : toolName(tool));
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
    for (Group& g : groups_) {
        std::vector<Tool> usable;
        for (Tool t : g.tools)
            if (toolInfo(t).done && toolInfo(t).key == key) usable.push_back(t);
        if (usable.empty()) continue;
        auto it = std::find(usable.begin(), usable.end(), g.current);
        Tool next = it == usable.end() ? usable.front() : *it;
        if (it != usable.end() && (cycle || tools_->tool == g.current)) next = *(it + 1 == usable.end() ? usable.begin() : it + 1);
        emit toolSelected(next);
        return;
    }
}

#include "toolbardialog.h"

#include "icons.h"

#include <QDropEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {

// Liste qui accepte les outils de l'autre liste et se remet en forme après chaque dépôt
class ToolTree : public QTreeWidget {
public:
    explicit ToolTree(std::function<void()> dropped) : dropped_(std::move(dropped))
    {
        setHeaderHidden(true);
        setDragDropMode(QAbstractItemView::DragDrop);
        setDefaultDropAction(Qt::MoveAction);
        setSelectionMode(QAbstractItemView::ExtendedSelection);
        setIndentation(18);
        setIconSize({18, 18});
    }

protected:
    void dropEvent(QDropEvent* e) override
    {
        QTreeWidget::dropEvent(e);
        QTimer::singleShot(0, this, dropped_); // après que la liste source a retiré les éléments
    }

private:
    std::function<void()> dropped_;
};

QTreeWidgetItem* toolItem(Tool t)
{
    auto* item = new QTreeWidgetItem({toolName(t)});
    const ToolInfo& info = toolInfo(t);
    item->setIcon(0, icons::get(QLatin1String(info.icon)));
    if (info.key) item->setText(0, QStringLiteral("%1    %2").arg(toolName(t)).arg(QLatin1Char(info.key)));
    item->setData(0, Qt::UserRole, static_cast<int>(t));
    item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled);
    return item;
}

void collect(QTreeWidgetItem* item, std::vector<Tool>& out)
{
    out.push_back(static_cast<Tool>(item->data(0, Qt::UserRole).toInt()));
    for (int i = 0; i < item->childCount(); ++i) collect(item->child(i), out);
}

} // namespace

ToolbarDialog::ToolbarDialog(const ToolbarLayout& layout, QWidget* parent) : QDialog(parent)
{
    setWindowTitle(tr("Personnaliser la barre d'outils"));
    auto* main = new QVBoxLayout(this);
    auto* note = new QLabel(tr("Glissez les outils ou les groupes d'outils dans la liste Outils supplémentaires pour les retirer de la barre d'outils. "
                               "Les outils supplémentaires restent accessibles par le bouton « … » de la barre d'outils."));
    note->setWordWrap(true);
    main->addWidget(note);
    auto* row = new QHBoxLayout;
    main->addLayout(row, 1);
    auto* left = new QVBoxLayout;
    left->addWidget(new QLabel(tr("Barre d'outils")));
    bar_ = new ToolTree([this] { normalize(); });
    bar_->setObjectName(QStringLiteral("toolbarTools"));
    left->addWidget(bar_, 1);
    row->addLayout(left, 3);
    auto* middle = new QVBoxLayout;
    middle->addWidget(new QLabel(tr("Outils supplémentaires")));
    extras_ = new ToolTree([this] { normalize(); });
    extras_->setObjectName(QStringLiteral("toolbarExtrasList"));
    middle->addWidget(extras_, 1);
    row->addLayout(middle, 3);
    auto* buttons = new QVBoxLayout;
    auto* done = new QPushButton(tr("Terminé"));
    done->setDefault(true);
    auto* cancel = new QPushButton(tr("Annuler"));
    auto* restore = new QPushButton(tr("Restaurer les valeurs par défaut"));
    restore->setObjectName(QStringLiteral("toolbarRestore"));
    auto* clear = new QPushButton(tr("Effacer les outils"));
    clear->setObjectName(QStringLiteral("toolbarClear"));
    auto* savePreset = new QPushButton(tr("Enregistrer le paramètre prédéfini…"));
    auto* loadPreset = new QPushButton(tr("Charger le paramètre prédéfini…"));
    savePreset->setEnabled(false); // pas encore fait
    loadPreset->setEnabled(false);
    for (QPushButton* b : {done, cancel, restore, clear, savePreset, loadPreset}) buttons->addWidget(b);
    buttons->addStretch();
    row->addLayout(buttons);
    connect(done, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(restore, &QPushButton::clicked, this, [this] { setToolbarLayout(ToolbarLayout::defaults()); });
    connect(clear, &QPushButton::clicked, this, [this] {
        // Effacer les outils : tous dans les outils supplémentaires
        ToolbarLayout l = toolbarLayout();
        for (const auto& g : l.groups) l.extras.insert(l.extras.end(), g.begin(), g.end());
        l.groups.clear();
        setToolbarLayout(l);
    });
    setToolbarLayout(layout);
    resize(980, 600);
}

void ToolbarDialog::setToolbarLayout(const ToolbarLayout& layout)
{
    bar_->clear();
    extras_->clear();
    for (const auto& group : layout.groups) {
        if (group.empty()) continue;
        QTreeWidgetItem* top = toolItem(group.front());
        for (size_t i = 1; i < group.size(); ++i) top->addChild(toolItem(group[i]));
        bar_->addTopLevelItem(top);
        top->setExpanded(true);
    }
    for (Tool t : layout.extras) extras_->addTopLevelItem(toolItem(t));
}

ToolbarLayout ToolbarDialog::toolbarLayout() const
{
    ToolbarLayout l;
    for (int i = 0; i < bar_->topLevelItemCount(); ++i) {
        std::vector<Tool> group;
        collect(bar_->topLevelItem(i), group);
        l.groups.push_back(std::move(group));
    }
    for (int i = 0; i < extras_->topLevelItemCount(); ++i) collect(extras_->topLevelItem(i), l.extras);
    return l;
}

void ToolbarDialog::normalize() { setToolbarLayout(toolbarLayout()); }

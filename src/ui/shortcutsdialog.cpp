#include "shortcutsdialog.h"

#include "colormenu.h"

#include <QComboBox>
#include <algorithm>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QKeySequence>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QPushButton>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {


constexpr int kEntryRole = Qt::UserRole + 1; // index de l'entrée ; -1 pour un menu

QString shown(const QString& keys)
{
    return QKeySequence(keys).toString(QKeySequence::NativeText);
}

// La colonne « Raccourci » se modifie en tapant la combinaison
class KeyDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem&, const QModelIndex& index) const override
    {
        if (index.column() != 1 || index.siblingAtColumn(0).data(kEntryRole).toInt() < 0) return nullptr;
        auto* e = new QKeySequenceEdit(parent);
        e->setMaximumSequenceLength(1);
        return e;
    }
    void setEditorData(QWidget* editor, const QModelIndex& index) const override
    {
        static_cast<QKeySequenceEdit*>(editor)->setKeySequence(QKeySequence(index.data().toString(), QKeySequence::NativeText));
    }
    void setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const override
    {
        model->setData(index, static_cast<QKeySequenceEdit*>(editor)->keySequence().toString(QKeySequence::NativeText));
    }
};

// La colonne « Couleur » de l'onglet Menus : une liste des couleurs de Photoshop
class ColorDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem&, const QModelIndex& index) const override
    {
        if (index.column() != 2 || index.siblingAtColumn(0).data(kEntryRole).toInt() < 0) return nullptr;
        auto* c = new QComboBox(parent);
        c->addItems(ColorMenu::colorNames());
        return c;
    }
    void setEditorData(QWidget* editor, const QModelIndex& index) const override
    {
        static_cast<QComboBox*>(editor)->setCurrentText(index.data().toString());
    }
    void setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const override
    {
        model->setData(index, static_cast<QComboBox*>(editor)->currentText());
    }
};

} // namespace

std::optional<std::vector<ShortcutEntry>> askShortcuts(QWidget* parent, std::vector<ShortcutEntry> entries, int tab)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(QCoreApplication::translate("ShortcutsDialog", "Raccourcis clavier et menus"));
    dlg.resize(860, 600);
    auto* tabs = new QTabWidget;
    auto* keysTab = new QWidget;
    tabs->addTab(keysTab, QCoreApplication::translate("ShortcutsDialog", "Raccourcis clavier"));
    auto* menusTab = new QWidget;
    menusTab->setObjectName(QStringLiteral("menusTab"));
    tabs->addTab(menusTab, QCoreApplication::translate("ShortcutsDialog", "Menus"));

    // Haut : ensemble et type de raccourcis (seuls les menus de l'application sont faits)
    auto* set = new QComboBox;
    set->addItem(QCoreApplication::translate("ShortcutsDialog", "Imagine par défaut"));
    set->setEnabled(false);
    auto* kind = new QComboBox;
    kind->addItems({QCoreApplication::translate("ShortcutsDialog", "Menus de l'application"), QCoreApplication::translate("ShortcutsDialog", "Menus des panneaux"), QCoreApplication::translate("ShortcutsDialog", "Outils"), QCoreApplication::translate("ShortcutsDialog", "Espaces de travail")});
    for (int k = 1; k < kind->count(); ++k)
        if (auto* m = qobject_cast<QStandardItemModel*>(kind->model())) m->item(k)->setEnabled(false);
    auto* top = new QFormLayout;
    top->addRow(QCoreApplication::translate("ShortcutsDialog", "Ensemble :"), set);
    top->addRow(QCoreApplication::translate("ShortcutsDialog", "Raccourcis pour :"), kind);

    auto* tree = new QTreeWidget;
    tree->setObjectName(QStringLiteral("shortcutsTree"));
    tree->setColumnCount(2);
    tree->setHeaderLabels({QCoreApplication::translate("ShortcutsDialog", "Commande de l'application"), QCoreApplication::translate("ShortcutsDialog", "Raccourci")});
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree->header()->resizeSection(1, 200);
    tree->setItemDelegate(new KeyDelegate(tree));
    tree->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::SelectedClicked | QAbstractItemView::EditKeyPressed);

    // Arbre des menus ; une commande présente dans deux menus n'apparaît qu'une fois
    QHash<QString, QTreeWidgetItem*> menus;
    QHash<QString, QTreeWidgetItem*> items; // par identifiant
    for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
        const ShortcutEntry& e = entries[static_cast<size_t>(i)];
        if (items.contains(e.id)) continue;
        QTreeWidgetItem* parentItem = nullptr;
        QString sofar;
        for (const QString& part : e.path.split(QLatin1Char('/'))) {
            sofar += QLatin1Char('/') + part;
            QTreeWidgetItem*& slot = menus[sofar];
            if (!slot) {
                slot = parentItem ? new QTreeWidgetItem(parentItem, {part}) : new QTreeWidgetItem(tree, {part});
                slot->setData(0, kEntryRole, -1);
            }
            parentItem = slot;
        }
        auto* item = new QTreeWidgetItem(parentItem, {e.label, shown(e.keys)});
        item->setData(0, kEntryRole, i);
        item->setFlags(item->flags() | Qt::ItemIsEditable);
        items.insert(e.id, item);
    }

    auto* warning = new QLabel;
    warning->setWordWrap(true);
    const auto where = [&](const ShortcutEntry& e) { return QString(e.path).replace(QLatin1Char('/'), QStringLiteral(" > ")) + QStringLiteral(" > ") + e.label; };

    // Un raccourci changé : il est retiré à la commande qui l'avait
    QObject::connect(tree, &QTreeWidget::itemChanged, &dlg, [&](QTreeWidgetItem* item, int column) {
        const int i = item->data(0, kEntryRole).toInt();
        if (column != 1 || i < 0) return;
        ShortcutEntry& e = entries[static_cast<size_t>(i)];
        const QString keys = QKeySequence(item->text(1), QKeySequence::NativeText).toString(QKeySequence::PortableText);
        if (keys == e.keys) return;
        e.keys = keys;
        warning->clear();
        if (keys.isEmpty()) return;
        for (ShortcutEntry& other : entries) {
            if (other.id == e.id || other.keys != keys) continue;
            other.keys.clear();
            if (QTreeWidgetItem* o = items.value(other.id)) {
                const QSignalBlocker b(tree);
                o->setText(1, QString());
            }
            warning->setText(QCoreApplication::translate("ShortcutsDialog", "« %1 » était déjà utilisé par %2 : il lui a été retiré.").arg(shown(keys), where(other)));
        }
        for (ShortcutEntry& same : entries) // même commande dans un autre menu
            if (same.id == e.id) same.keys = keys;
    });

    // Boutons de droite
    auto* buttons = new QDialogButtonBox(Qt::Vertical);
    buttons->addButton(QDialogButtonBox::Ok)->setText(QCoreApplication::translate("ShortcutsDialog", "OK"));
    buttons->addButton(QDialogButtonBox::Cancel)->setText(QCoreApplication::translate("ShortcutsDialog", "Annuler"));
    auto* side = new QVBoxLayout;
    auto* useDefault = new QPushButton(QCoreApplication::translate("ShortcutsDialog", "Utiliser par défaut"));
    auto* add = new QPushButton(QCoreApplication::translate("ShortcutsDialog", "Ajouter un raccourci"));
    add->setEnabled(false); // un seul raccourci par commande pour l'instant
    auto* remove = new QPushButton(QCoreApplication::translate("ShortcutsDialog", "Supprimer le raccourci"));
    auto* summarize = new QPushButton(QCoreApplication::translate("ShortcutsDialog", "Résumer…"));
    summarize->setEnabled(false);
    for (QPushButton* b : {useDefault, add, remove, summarize}) side->addWidget(b);
    side->addStretch();
    const auto selectedEntry = [&]() -> QTreeWidgetItem* {
        QTreeWidgetItem* item = tree->currentItem();
        return item && item->data(0, kEntryRole).toInt() >= 0 ? item : nullptr;
    };
    QObject::connect(useDefault, &QPushButton::clicked, &dlg, [&] {
        if (QTreeWidgetItem* item = selectedEntry()) item->setText(1, shown(entries[static_cast<size_t>(item->data(0, kEntryRole).toInt())].defaults));
    });
    QObject::connect(remove, &QPushButton::clicked, &dlg, [&] {
        if (QTreeWidgetItem* item = selectedEntry()) item->setText(1, QString());
    });

    auto* keysLayout = new QVBoxLayout(keysTab);
    keysLayout->addLayout(top);
    auto* middle = new QHBoxLayout;
    middle->addWidget(tree, 1);
    middle->addLayout(side);
    keysLayout->addLayout(middle, 1);
    keysLayout->addWidget(warning);

    // Onglet Menus : visibilité et couleur de chaque commande
    auto* menuSet = new QComboBox;
    menuSet->addItem(QCoreApplication::translate("ShortcutsDialog", "Imagine par défaut"));
    menuSet->setEnabled(false);
    auto* menuKind = new QComboBox;
    menuKind->addItems({QCoreApplication::translate("ShortcutsDialog", "Menus de l'application"), QCoreApplication::translate("ShortcutsDialog", "Menus des panneaux")});
    if (auto* m = qobject_cast<QStandardItemModel*>(menuKind->model())) m->item(1)->setEnabled(false);
    auto* menuTop = new QFormLayout;
    menuTop->addRow(QCoreApplication::translate("ShortcutsDialog", "Ensemble :"), menuSet);
    menuTop->addRow(QCoreApplication::translate("ShortcutsDialog", "Menu pour :"), menuKind);
    auto* menuTree = new QTreeWidget;
    menuTree->setObjectName(QStringLiteral("menusTree"));
    menuTree->setColumnCount(3);
    menuTree->setHeaderLabels({QCoreApplication::translate("ShortcutsDialog", "Commande de menu de l'application"), QCoreApplication::translate("ShortcutsDialog", "Visibilité"), QCoreApplication::translate("ShortcutsDialog", "Couleur")});
    menuTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    menuTree->header()->resizeSection(1, 90);
    menuTree->header()->resizeSection(2, 140);
    menuTree->setItemDelegate(new ColorDelegate(menuTree));
    menuTree->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::SelectedClicked | QAbstractItemView::EditKeyPressed);
    {
        QHash<QString, QTreeWidgetItem*> menuItems, seen;
        for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
            const ShortcutEntry& e = entries[static_cast<size_t>(i)];
            if (seen.contains(e.id)) continue;
            QTreeWidgetItem* parentItem = nullptr;
            QString sofar;
            for (const QString& part : e.path.split(QLatin1Char('/'))) {
                sofar += QLatin1Char('/') + part;
                QTreeWidgetItem*& slot = menuItems[sofar];
                if (!slot) {
                    slot = parentItem ? new QTreeWidgetItem(parentItem, {part}) : new QTreeWidgetItem(menuTree, {part});
                    slot->setData(0, kEntryRole, -1);
                }
                parentItem = slot;
            }
            auto* item = new QTreeWidgetItem(parentItem, {e.label, QString(), ColorMenu::colorNames().value(e.color)});
            item->setData(0, kEntryRole, i);
            item->setFlags(item->flags() | Qt::ItemIsEditable | Qt::ItemIsUserCheckable);
            item->setCheckState(1, e.hidden ? Qt::Unchecked : Qt::Checked);
            seen.insert(e.id, item);
        }
    }
    QObject::connect(menuTree, &QTreeWidget::itemChanged, &dlg, [&](QTreeWidgetItem* item, int column) {
        const int i = item->data(0, kEntryRole).toInt();
        if (i < 0) return;
        const QString id = entries[static_cast<size_t>(i)].id;
        for (ShortcutEntry& e : entries) { // la même commande dans un autre menu
            if (e.id != id) continue;
            if (column == 1) e.hidden = item->checkState(1) != Qt::Checked;
            if (column == 2) e.color = std::max<int>(0, static_cast<int>(ColorMenu::colorNames().indexOf(item->text(2))));
        }
    });
    auto* menusLayout = new QVBoxLayout(menusTab);
    menusLayout->addLayout(menuTop);
    menusLayout->addWidget(menuTree, 1);
    auto* menusNote = new QLabel(QCoreApplication::translate("ShortcutsDialog", "Pour masquer une commande, décochez sa case Visibilité. Les commandes masquées réapparaissent par "
                                    "« Afficher tous les éléments de menu » au bas de leur menu."));
    menusNote->setWordWrap(true);
    menusLayout->addWidget(menusNote);
    tabs->setCurrentIndex(std::clamp(tab, 0, 1));

    auto* root = new QHBoxLayout(&dlg);
    root->addWidget(tabs, 1);
    root->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    return entries;
}

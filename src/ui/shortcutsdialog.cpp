#include "shortcutsdialog.h"

#include "colormenu.h"
#include "toolstate.h"

#include <QCheckBox>
#include <QComboBox>
#include <algorithm>
#include <functional>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QKeySequence>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSaveFile>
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

bool menuKeysAllowed(const QString& keys)
{
    const QKeySequence seq(keys, QKeySequence::PortableText);
    if (seq.isEmpty()) return true;
    const QKeyCombination c = seq[0];
    return c.keyboardModifiers().testFlag(Qt::ControlModifier) || (c.key() >= Qt::Key_F1 && c.key() <= Qt::Key_F35);
}

QString shortcutsSummary(const std::vector<ShortcutEntry>& entries)
{
    const QString title = QCoreApplication::translate("ShortcutsDialog", "Imagine par défaut").toHtmlEscaped();
    QString out = QStringLiteral("<!DOCTYPE html>\n<html><head><meta charset=\"utf-8\"><title>%1</title>\n<style>body{font-family:sans-serif;margin:2em}"
                                 "table{border-collapse:collapse;margin-bottom:2em}th,td{border:1px solid #bbb;padding:4px 10px;text-align:left}"
                                 "</style>\n</head><body>\n<h1>%1</h1>\n").arg(title);
    QStringList menus;
    QHash<QString, QString> rows; // par menu principal
    QStringList seen;
    for (const ShortcutEntry& e : entries) {
        if (e.keys.isEmpty() || seen.contains(e.id)) continue;
        seen << e.id;
        const QString menu = e.path.section(QLatin1Char('/'), 0, 0);
        if (!menus.contains(menu)) menus << menu;
        rows[menu] += QStringLiteral("<tr><td>%1</td><td>%2</td></tr>\n").arg(e.label.toHtmlEscaped(), shown(e.keys).toHtmlEscaped());
    }
    for (const QString& m : menus)
        out += QStringLiteral("<h2>%1</h2>\n<table><tr><th>%2</th><th>%3</th></tr>\n").arg(m.toHtmlEscaped(),
                   QCoreApplication::translate("ShortcutsDialog", "Commande"), QCoreApplication::translate("ShortcutsDialog", "Raccourci")) +
               rows.value(m) + QStringLiteral("</table>\n");
    return out + QStringLiteral("</body></html>\n");
}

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
    kind->setObjectName(QStringLiteral("shortcutsKind"));
    for (int k : {1, 3})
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
        if (e.tool >= 0) {
            auto* item = new QTreeWidgetItem(tree, {e.label, shown(e.keys)});
            item->setData(0, kEntryRole, i);
            item->setFlags(item->flags() | Qt::ItemIsEditable);
            item->setHidden(true);
            items.insert(e.id, item);
            continue;
        }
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

    QObject::connect(kind, &QComboBox::currentIndexChanged, &dlg, [tree, &entries](int k) {
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            const int e = tree->topLevelItem(i)->data(0, kEntryRole).toInt();
            tree->topLevelItem(i)->setHidden((e >= 0 && entries[static_cast<size_t>(e)].tool >= 0) != (k == 2));
        }
    });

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
        if (e.tool >= 0 && !keys.isEmpty()) {
            const bool letter = keys.size() == 1 && keys[0] >= QLatin1Char('A') && keys[0] <= QLatin1Char('Z');
            const QString holder = letter ? fixedLetterCommand(keys[0].toLatin1()) : QString();
            if (!letter || !holder.isEmpty()) {
                const QSignalBlocker b(tree);
                item->setText(1, shown(e.keys));
                warning->setText(letter ? QCoreApplication::translate("ShortcutsDialog", "Le raccourci « %1 » est déjà utilisé par %2.").arg(keys, holder)
                                        : QCoreApplication::translate("ShortcutsDialog", "« %1 » n'est pas un raccourci valable. Seules les lettres de A à Z servent aux outils.").arg(shown(keys)));
                return;
            }
        }
        // Les touches d'origine de la commande restent permises (Q, Maj+Retour arrière)
        if (e.tool < 0 && !menuKeysAllowed(keys) && keys != QKeySequence(e.defaults).toString(QKeySequence::PortableText)) {
            const QSignalBlocker b(tree);
            item->setText(1, shown(e.keys));
            warning->setText(QCoreApplication::translate("ShortcutsDialog", "« %1 » n'est pas un raccourci valable. Les commandes de menu doivent avoir Ctrl ou une touche F dans leur raccourci.").arg(shown(keys)));
            return;
        }
        e.keys = keys;
        warning->clear();
        if (keys.isEmpty()) return;
        for (ShortcutEntry& other : entries) {
            if (other.id == e.id || other.keys != keys) continue;
            // Les outils d'un même groupe partagent leur lettre (PhotoCraft #14208)
            if (e.tool >= 0 && other.tool >= 0 && sameToolGroup(static_cast<Tool>(e.tool), static_cast<Tool>(other.tool))) continue;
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
    QObject::connect(summarize, &QPushButton::clicked, &dlg, [&] {
        const QString path = QFileDialog::getSaveFileName(&dlg, QCoreApplication::translate("ShortcutsDialog", "Résumer"),
                                                          QCoreApplication::translate("ShortcutsDialog", "Imagine par défaut") + QStringLiteral(".htm"),
                                                          QStringLiteral("HTML (*.htm *.html)"));
        if (path.isEmpty()) return;
        QSaveFile f(path);
        const QByteArray page = shortcutsSummary(entries).toUtf8();
        if (!f.open(QIODevice::WriteOnly) || f.write(page) != page.size() || !f.commit())
            warning->setText(QCoreApplication::translate("ShortcutsDialog", "Impossible d'écrire « %1 ».").arg(path));
    });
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
            if (e.tool >= 0 || seen.contains(e.id)) continue;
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
    // Recherche : les commandes dont le menu et le nom contiennent tous les mots, dans n'importe quel ordre
    auto* search = new QLineEdit;
    search->setObjectName(QStringLiteral("menusSearch"));
    search->setClearButtonEnabled(true);
    search->setPlaceholderText(QCoreApplication::translate("ShortcutsDialog", "Rechercher dans les menus de l'application"));
    auto* matchCase = new QCheckBox(QCoreApplication::translate("ShortcutsDialog", "Respecter la casse"));
    matchCase->setObjectName(QStringLiteral("menusMatchCase"));
    const auto find = [menuTree, search, matchCase] {
        const QString text = search->text();
        const Qt::CaseSensitivity cs = matchCase->isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive;
        const QStringList words = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        const std::function<bool(QTreeWidgetItem*, const QString&)> filter = [&](QTreeWidgetItem* item, const QString& path) {
            const QString full = path + QLatin1Char(' ') + item->text(0);
            bool any = false;
            for (int k = 0; k < item->childCount(); ++k) any = filter(item->child(k), full) || any;
            if (item->childCount() == 0)
                any = std::all_of(words.begin(), words.end(), [&](const QString& w) { return full.contains(w, cs); });
            item->setHidden(!any);
            item->setExpanded(any && !words.isEmpty());
            return any;
        };
        for (int k = 0; k < menuTree->topLevelItemCount(); ++k) filter(menuTree->topLevelItem(k), QString());
    };
    QObject::connect(search, &QLineEdit::textChanged, &dlg, find);
    QObject::connect(matchCase, &QCheckBox::toggled, &dlg, find);
    auto* searchRow = new QHBoxLayout;
    searchRow->addWidget(search, 1);
    searchRow->addWidget(matchCase);
    menusLayout->addLayout(searchRow);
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

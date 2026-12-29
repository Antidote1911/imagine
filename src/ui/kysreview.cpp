#include "kys.h"

#include "shortcutsdialog.h"
#include "theme.h"

#include <QComboBox>
#include <QCompleter>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSet>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace kys {
namespace {

QString nativeKeys(QStringList keys)
{
    if (keys.isEmpty()) return QStringLiteral("—");
    for (auto& key : keys) key = theme::shownKeys(QKeySequence(key));
    return keys.join(QStringLiteral(" · "));
}

QString path(const ShortcutEntry& e)
{
    return QString(e.path).replace(u'/', QStringLiteral(" › ")) + QStringLiteral(" › ") + e.label;
}

QTreeWidget* table(const QString& name, const QStringList& headings)
{
    auto* tree = new QTreeWidget;
    tree->setObjectName(name);
    tree->setHeaderLabels(headings);
    tree->setRootIsDecorated(false);
    tree->setUniformRowHeights(true);
    tree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    return tree;
}

void addLine(QTreeWidget* tree, const QStringList& text, const QVariant& value = {})
{
    auto* item = new QTreeWidgetItem(tree, text);
    for (int i = 0; i < text.size(); ++i) item->setToolTip(i, text[i]);
    if (value.isValid()) item->setData(0, Qt::UserRole, value);
}

} // namespace

// Les choix restent dans l'aperçu. La boîte principale les reçoit en un seul pas d'historique.
bool reviewShortcuts(QWidget* parent, const Set& set, std::vector<ShortcutEntry>& entries)
{
    const auto initial = plan(set, entries);
    const auto picks = suggestions(set, entries, initial);
    Targets targets;
    auto result = initial;
    QDialog review(parent);
    review.setObjectName(QStringLiteral("shortcutImportReview"));
    review.setWindowTitle(QObject::tr("Importer des raccourcis clavier"));
    review.resize(780, 460);
    auto* layout = new QVBoxLayout(&review);
    auto* summary = new QLabel(QObject::tr("Ensemble « %1 »").arg(set.name));
    summary->setTextFormat(Qt::PlainText);
    summary->setWordWrap(true);
    layout->addWidget(summary);
    auto* tabs = new QTabWidget;
    layout->addWidget(tabs, 1);
    auto* changes = table(QStringLiteral("shortcutImportChanges"), {QObject::tr("Commande"), QObject::tr("Actuel"), QObject::tr("Après importation")});
    changes->header()->setStretchLastSection(false);
    changes->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    changes->header()->resizeSection(1, 150);
    changes->header()->resizeSection(2, 170);
    tabs->addTab(changes, QString());
    auto* mappings = new QWidget;
    auto* form = new QVBoxLayout(mappings);
    auto* search = new QLineEdit;
    search->setObjectName(QStringLiteral("shortcutMatchSearch"));
    search->setPlaceholderText(QObject::tr("Rechercher une commande ou une touche"));
    search->setClearButtonEnabled(true);
    form->addWidget(search);
    auto* rows = table(QStringLiteral("shortcutImportRows"), {QObject::tr("Nom dans le fichier"), QObject::tr("Raccourcis"), QObject::tr("Commande dans Imagine")});
    rows->header()->resizeSection(0, 250);
    rows->header()->resizeSection(1, 145);
    form->addWidget(rows, 1);
    auto* selector = new QComboBox;
    selector->setObjectName(QStringLiteral("shortcutMatchTarget"));
    selector->setEditable(true);
    selector->setInsertPolicy(QComboBox::NoInsert);
    selector->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    selector->setMinimumContentsLength(25);
    selector->lineEdit()->setClearButtonEnabled(true);
    selector->completer()->setCaseSensitivity(Qt::CaseInsensitive);
    selector->completer()->setFilterMode(Qt::MatchContains);
    auto* assign = new QFormLayout;
    assign->addRow(QObject::tr("Associer à"), selector);
    form->addLayout(assign);
    tabs->addTab(mappings, QObject::tr("Correspondances"));
    auto* notes = table(QStringLiteral("shortcutImportNotes"), {QObject::tr("Ligne"), QObject::tr("Nom dans le fichier"), QObject::tr("Raison")});
    notes->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    notes->header()->resizeSection(1, 220);
    tabs->addTab(notes, QString());
    auto* info = new QLabel;
    info->setWordWrap(true);
    layout->addWidget(info);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Cancel)->setText(QCoreApplication::translate("ShortcutsDialog", "Annuler"));
    auto* apply = buttons->addButton(QObject::tr("Importer"), QDialogButtonBox::AcceptRole);
    apply->setObjectName(QStringLiteral("shortcutImportApply"));
    apply->setDefault(true);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &review, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &review, &QDialog::reject);
    layout->addWidget(buttons);

    QHash<QString, QString> labels;
    QStringList tools, commands;
    for (const auto& e : entries) {
        if (labels.contains(e.id) || !e.scope.isEmpty()) continue;
        labels.insert(e.id, path(e));
        (e.tool >= 0 ? tools : commands) << e.id;
    }
    const auto update = [&] {
        changes->clear();
        notes->clear();
        QSet<QString> seen;
        for (const auto& e : entries) {
            const auto found = result.changes.constFind(e.id);
            if (found == result.changes.cend() || seen.contains(e.id)) continue;
            seen.insert(e.id);
            addLine(changes, {labels.value(e.id), nativeKeys(e.bindings()), nativeKeys(*found)}, e.id);
        }
        for (const auto& n : result.notices)
            addLine(notes, {n.line ? QString::number(n.line) : QString(), n.name, n.message});
        tabs->setTabText(0, QObject::tr("Modifications (%1)").arg(seen.size()));
        tabs->setTabText(2, QObject::tr("Ignorés (%1)").arg(result.notices.size()));
        tabs->setTabVisible(2, !result.notices.empty());
        info->setText(seen.isEmpty() ? QObject::tr("Aucun raccourci à modifier.")
                                     : QObject::tr("Les changements prendront effet après validation de la boîte Raccourcis clavier et menus."));
        apply->setEnabled(!seen.isEmpty());
    };
    const auto rowIndex = [](QTreeWidgetItem* item) { return size_t(item->data(0, Qt::UserRole).toULongLong()); };
    const auto unresolved = QObject::tr("Choisir une commande…");
    QTreeWidgetItem* firstUnknown = nullptr;
    for (size_t i = 0; i < std::min(maxRows, set.rows.size()); ++i) {
        const auto& row = set.rows[i];
        if (row.shortcuts.empty()) continue;
        QStringList keys;
        for (const auto& key : row.shortcuts) keys << key.text;
        const auto id = initial.matched.value(i);
        auto* item = new QTreeWidgetItem(rows, {row.name, keys.join(QStringLiteral(" · ")), labels.value(id, unresolved)});
        item->setData(0, Qt::UserRole, qulonglong(i));
        item->setCheckState(0, Qt::Checked);
        for (int c = 0; c < 3; ++c) item->setToolTip(c, item->text(c));
        if (id.isEmpty() && !firstUnknown) firstUnknown = item;
    }
    // Un sélecteur commun à la ligne active évite une liste de milliers de commandes par ligne.
    const auto select = [&] {
        const QSignalBlocker block(selector);
        selector->clear();
        auto* item = rows->currentItem();
        selector->setEnabled(item && !item->isHidden() && item->checkState(0) == Qt::Checked);
        if (!selector->isEnabled()) return;
        const size_t i = rowIndex(item);
        const auto& ids = set.rows[i].tool ? tools : commands;
        const auto suggested = picks.value(i);
        if (!initial.matched.contains(i)) selector->addItem(unresolved, QString());
        for (const auto& id : suggested) selector->addItem(QObject::tr("Suggestion · %1").arg(labels.value(id)), id);
        if (!suggested.isEmpty()) selector->insertSeparator(selector->count());
        for (const auto& id : ids)
            if (!suggested.contains(id)) selector->addItem(labels.value(id), id);
        selector->setCurrentIndex(std::max(0, selector->findData(result.matched.value(i))));
    };
    QObject::connect(rows, &QTreeWidget::currentItemChanged, &review, select);
    const auto recalculate = [&](QTreeWidgetItem* item) {
        result = plan(set, entries, targets);
        const QSignalBlocker block(rows);
        item->setText(2, item->checkState(0) == Qt::Unchecked ? QStringLiteral("—") : labels.value(result.matched.value(rowIndex(item)), unresolved));
        item->setToolTip(2, item->text(2));
        update();
    };
    QObject::connect(selector, &QComboBox::activated, &review, [&](int index) {
        auto* item = rows->currentItem();
        if (!item || index < 0 || !selector->isEnabled()) return;
        const auto i = rowIndex(item);
        const auto id = selector->itemData(index).toString();
        if (id.isEmpty() && !initial.matched.contains(i)) targets.remove(i);
        else targets.insert(i, id);
        item->setData(1, Qt::UserRole, id);
        recalculate(item);
    });
    QObject::connect(rows, &QTreeWidget::itemChanged, &review, [&](QTreeWidgetItem* item, int column) {
        if (column != 0) return;
        const auto i = rowIndex(item);
        if (item->checkState(0) == Qt::Unchecked) targets.insert(i, {});
        else if (item->data(1, Qt::UserRole).isValid() && !item->data(1, Qt::UserRole).toString().isEmpty())
            targets.insert(i, item->data(1, Qt::UserRole).toString());
        else targets.remove(i);
        recalculate(item);
        if (item == rows->currentItem()) select();
    });
    QObject::connect(search, &QLineEdit::textChanged, &review, [&](const QString& text) {
        QTreeWidgetItem* first = nullptr;
        for (int n = 0; n < rows->topLevelItemCount(); ++n) {
            auto* item = rows->topLevelItem(n);
            const bool show = item->text(0).contains(text, Qt::CaseInsensitive) || item->text(1).contains(text, Qt::CaseInsensitive)
                           || item->text(2).contains(text, Qt::CaseInsensitive);
            item->setHidden(!show);
            if (show && !first) first = item;
        }
        if (!rows->currentItem() || rows->currentItem()->isHidden()) rows->setCurrentItem(first);
    });

    update();
    selector->setEnabled(false);
    rows->setCurrentItem(firstUnknown ? firstUnknown : rows->topLevelItem(0));
    if (firstUnknown) {
        if (!picks.isEmpty()) tabs->setTabText(1, QObject::tr("Correspondances et suggestions (%1)").arg(picks.size()));
        if (result.changes.isEmpty()) tabs->setCurrentWidget(mappings);
    } else if (result.changes.isEmpty() && !result.notices.empty()) tabs->setCurrentWidget(notes);
    if (review.exec() != QDialog::Accepted || result.changes.isEmpty()) return false;
    result.apply(entries);
    return true;
}

} // namespace kys

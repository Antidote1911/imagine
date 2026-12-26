#include "scratchtable.h"

#include "scratchdisk.h"

#include <QCoreApplication>
#include <QDir>
#include <QHeaderView>
#include <QLocale>
#include <QPainter>
#include <QScopedValueRollback>

#include <algorithm>

namespace {

std::filesystem::path pathOf(const QString& s) { return s.trimmed().toStdU16String(); }

QString textOf(const std::filesystem::path& p) { return QDir::fromNativeSeparators(QString::fromStdU16String(p.u16string())); }

bool samePath(const QString& a, const QString& b)
{
#ifdef Q_OS_WIN
    constexpr Qt::CaseSensitivity cs = Qt::CaseInsensitive;
#else
    constexpr Qt::CaseSensitivity cs = Qt::CaseSensitive;
#endif
    const auto clean = [](const QString& s) { return QDir::cleanPath(QDir::fromNativeSeparators(s.trimmed())); };
    return !b.trimmed().isEmpty() && clean(a).compare(clean(b), cs) == 0;
}

} // namespace

std::function<img::DriveSurvey(const std::filesystem::path&, const std::vector<std::filesystem::path>&)> ScratchTable::survey = img::surveyDrives;

bool ScratchTable::Row::named(const QString& path) const
{
    return std::any_of(names.begin(), names.end(), [&](const QString& n) { return samePath(n, path); });
}

ScratchTable::ScratchTable(const QList<Preferences::ScratchFolder>& folders, QWidget* parent) : QTreeWidget(parent), received_(folders)
{
    setObjectName(QStringLiteral("scratchDisks"));
    setAccessibleName(QCoreApplication::translate("Preferences", "Disques de travail"));
    setRootIsDecorated(false);
    setUniformRowHeights(true);
    setAllColumnsShowFocus(true);
    setHeaderLabels({QString(), QCoreApplication::translate("Preferences", "Actif ?"), QCoreApplication::translate("Preferences", "Lecteur"),
                     QCoreApplication::translate("Preferences", "Espace disponible"), QCoreApplication::translate("Preferences", "Informations")});
    header()->setSectionsMovable(false);
    header()->setStretchLastSection(false);
    for (const int c : {Rank, Active, Free, Information}) header()->setSectionResizeMode(c, QHeaderView::ResizeToContents);
    header()->setSectionResizeMode(Disk, QHeaderView::Stretch);

    std::vector<std::filesystem::path> stored;
    for (const auto& f : folders) stored.push_back(pathOf(f.path));
    const img::DriveSurvey found = survey(pathOf(ScratchDisk::systemFolder()), stored);
    for (const img::Drive& d : found.drives) {
        Row r{textOf(d.root), {}, {}, QCoreApplication::translate("Preferences", "%1 Go").arg(QLocale().toString(static_cast<double>(d.free) / (1u << 30), 'f', 2)), d.startup};
        const QString own = textOf(d.root / img::kScratchFolder);
        r.stored = d.usesTemp ? Preferences::kSystemTemp : own;
        r.names = {r.stored, own, r.root};
        if (d.startup) r.names << Preferences::kSystemTemp;
        drives_ << r;
    }

    // Le dossier qui tient lieu de chaque disque : un coché avant un autre
    const auto entryOf = [&](const Row& r) {
        int off = -1;
        for (int i = 0; i < folders.size(); ++i)
            if (r.named(folders[i].path)) {
                if (folders[i].on) return i;
                if (off < 0) off = i;
            }
        return off;
    };
    QList<int> entries;
    for (const Row& r : drives_) {
        entries << entryOf(r);
        startupActive_ = startupActive_ || (r.startup && entries.last() >= 0 && folders[entries.last()].on);
    }
    for (int i = 0; i < folders.size(); ++i) {
        const int drive = static_cast<int>(entries.indexOf(i));
        if (drive >= 0) {
            if (folders[i].on) append(folders[i].path, true, drive); // les autres suivent, dans l'ordre du système
        } else if (!drives_.isEmpty() && i < static_cast<int>(found.missing.size()) && found.missing[static_cast<size_t>(i)]) missing_ << folders[i];
        else append(folders[i].path, folders[i].on, -1);
    }
    for (int d = 0; d < drives_.size(); ++d)
        if (entries[d] < 0 || !folders[entries[d]].on) append(entries[d] < 0 ? drives_[d].stored : folders[entries[d]].path, false, d);
    renumber();
    connect(this, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item, int column) {
        if (column == Active && !busy_) ticked(item);
    });
}

QTreeWidgetItem* ScratchTable::append(const QString& path, bool on, int drive)
{
    const QScopedValueRollback busy(busy_, true);
    auto* item = new QTreeWidgetItem(this);
    item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
    item->setCheckState(Active, on ? Qt::Checked : Qt::Unchecked);
    item->setTextAlignment(Free, Qt::AlignRight | Qt::AlignVCenter);
    item->setData(Disk, kDrive, drive);
    if (drive >= 0) {
        item->setText(Free, drives_[drive].free);
        if (drives_[drive].startup && startupActive_) item->setText(Information, QCoreApplication::translate("Preferences", "Démarrage"));
    }
    item->setData(Disk, kPath, path);
    item->setText(Disk, drive >= 0 ? QDir::toNativeSeparators(drives_[drive].root)
                        : path == Preferences::kSystemTemp ? QCoreApplication::translate("Preferences", "Dossier temporaire du système") : QDir::toNativeSeparators(path));
    item->setToolTip(Disk, item->text(Disk));
    item->setData(Active, Qt::AccessibleTextRole, QCoreApplication::translate("Preferences", "Actif ?") + QLatin1Char(' ') + item->text(Disk));
    return item;
}

void ScratchTable::ticked(QTreeWidgetItem* item)
{
    const QScopedValueRollback busy(busy_, true);
    if (item->checkState(Active) != Qt::Checked) {
        // Un disque décoché l'est sous tous ses noms ; il en faut un autre de coché
        const int d = item->data(Disk, kDrive).toInt();
        const auto same = [&](const QTreeWidgetItem* other) { return other == item || (d >= 0 && drives_[d].named(other->data(Disk, kPath).toString())); };
        bool left = false;
        for (int i = 0; i < topLevelItemCount(); ++i) left = left || (isOn(i) && !same(topLevelItem(i)));
        if (!left) return item->setCheckState(Active, Qt::Checked);
        for (int i = 0; i < topLevelItemCount(); ++i)
            if (same(topLevelItem(i))) topLevelItem(i)->setCheckState(Active, Qt::Unchecked);
    }
    edited_ = true;
}

void ScratchTable::renumber()
{
    const QScopedValueRollback busy(busy_, true);
    for (int i = 0; i < topLevelItemCount(); ++i) topLevelItem(i)->setText(Rank, QLocale().toString(i + 1));
}

void ScratchTable::add(const QString& folder)
{
    setCurrentItem(append(folder, true, -1));
    renumber();
    edited_ = true;
}

void ScratchTable::setFolder(QTreeWidgetItem* item, const QString& folder)
{
    const QScopedValueRollback busy(busy_, true);
    item->setData(Disk, kPath, folder);
    item->setText(Disk, QDir::toNativeSeparators(folder));
    item->setToolTip(Disk, item->text(Disk));
    item->setData(Active, Qt::AccessibleTextRole, QCoreApplication::translate("Preferences", "Actif ?") + QLatin1Char(' ') + item->text(Disk));
    edited_ = true;
}

void ScratchTable::move(int by)
{
    const int row = indexOfTopLevelItem(currentItem()), to = row + by;
    if (row < 0 || to < 0 || to >= topLevelItemCount()) return;
    auto* item = takeTopLevelItem(row);
    insertTopLevelItem(to, item);
    setCurrentItem(item);
    renumber();
    edited_ = true;
}

QList<Preferences::ScratchFolder> ScratchTable::folders() const
{
    if (!edited_) return received_;
    QList<Preferences::ScratchFolder> out;
    for (int i = 0; i < topLevelItemCount(); ++i) out.append({topLevelItem(i)->data(Disk, kPath).toString(), isOn(i)});
    return out + missing_;
}

QSize ScratchTable::sizeHint() const
{
    // Au moins quatre lignes, comme PhotoCraft, et huit au plus
    const int line = std::max(sizeHintForRow(0), fontMetrics().height() + 4);
    return {QTreeWidget::sizeHint().width(), header()->sizeHint().height() + line * std::clamp(topLevelItemCount(), 4, 8) + 2 * frameWidth()};
}

void ScratchTable::drawRow(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    QTreeWidget::drawRow(p, option, index);
    // Le tour de la case : le style ne le montre presque pas sur le fond d'une liste, et un disque décoché n'aurait rien à cliquer
    QStyleOptionViewItem o = option;
    o.rect = visualRect(index.siblingAtColumn(Active));
    o.features |= QStyleOptionViewItem::HasCheckIndicator;
    p->setPen(palette().color(QPalette::PlaceholderText));
    p->drawRect(style()->subElementRect(QStyle::SE_ItemViewItemCheckIndicator, &o, this).adjusted(0, 0, -1, -1));
}

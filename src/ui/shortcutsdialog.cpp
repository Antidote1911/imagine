#include "shortcutsdialog.h"
#include "appfolders.h"
#include "taskspacekeys.h"
#include "theme.h"
#include "kys.h"

#include <QTimer>
#include <QPainter>
#include <QMouseEvent>
#include <QStackedWidget>
#include <QScopedValueRollback>

#include "colormenu.h"
#include "toolstate.h"

#include "icons.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QSettings>
#include <QStandardPaths>
#include <QToolButton>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <algorithm>
#include <deque>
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
#include <QSet>
#include <QTreeWidgetItemIterator>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {


constexpr int kEntryRole = Qt::UserRole + 1; // index de l'entrée ; -1 pour un menu
constexpr int kPanelRole = Qt::UserRole + 2; // le menu d'un panneau
constexpr int kSubmenuRole = Qt::UserRole + 3; // onglet Menus : index du sous-menu, plus un ; 0 : ce n'en est pas un
constexpr int kSpaceRole = Qt::UserRole + 5; // les touches d'un espace de travail
constexpr int kInHiddenRole = Qt::UserRole + 4; // onglet Menus : la ligne est dans un sous-menu masqué

// Un genre d'ensembles : menus ou raccourcis clavier
struct SetKind {
    const char* dir;      // dossier des réglages
    const char* ext;      // extension des fichiers
    const char* root;     // élément racine des fichiers
    const char* settings; // réglage de l'ensemble en usage
    const char* filter;   // type de fichier de la boîte Enregistrer
    const char* saveTip;
    const char* newTip;
    const char* deleteTip;
    const char* refused; // « L'ensemble … n'a pas été enregistré : un ensemble nommé %1 existe déjà. »
    QString folder() const { return QDir(appfolders::writable(QStandardPaths::AppConfigLocation)).filePath(QLatin1String(dir)); }
};
const SetKind kMenuSets{"menu-sets", "mnu", "imagine-menu-settings", "menus/set", QT_TRANSLATE_NOOP("ShortcutsDialog", "Personnalisation des menus (*.mnu)"),
                        QT_TRANSLATE_NOOP("ShortcutsDialog", "Enregistrer toutes les modifications dans l'ensemble de menus actuel"),
                        QT_TRANSLATE_NOOP("ShortcutsDialog", "Créer un ensemble d'après l'ensemble de menus actuel"),
                        QT_TRANSLATE_NOOP("ShortcutsDialog", "Supprimer l'ensemble de menus actuel"),
                        QT_TRANSLATE_NOOP("ShortcutsDialog", "L'ensemble de menus n'a pas été enregistré : un ensemble nommé %1 existe déjà.")};
const SetKind kShortcutSets{"shortcut-sets", "kys", "imagine-keyboard-shortcuts", "keyboard/set", QT_TRANSLATE_NOOP("ShortcutsDialog", "Raccourcis clavier (*.kys)"),
                            QT_TRANSLATE_NOOP("ShortcutsDialog", "Enregistrer toutes les modifications dans l'ensemble de raccourcis actuel"),
                            QT_TRANSLATE_NOOP("ShortcutsDialog", "Créer un ensemble d'après l'ensemble de raccourcis actuel"),
                            QT_TRANSLATE_NOOP("ShortcutsDialog", "Supprimer l'ensemble de raccourcis actuel"),
                            QT_TRANSLATE_NOOP("ShortcutsDialog", "L'ensemble de raccourcis n'a pas été enregistré : un ensemble nommé %1 existe déjà.")};

QString tr(const char* text)
{
    return QCoreApplication::translate("ShortcutsDialog", text);
}

// La ligne Ensemble d'un onglet (PhotoCraft) : la liste, « Imagine par défaut » en tête et « (modifié) » sur l'ensemble en
// usage quand les réglages en diffèrent, puis Enregistrer, Nouveau et Supprimer. Changer d'ensemble avec des modifications
// pose la question Oui / Non / Annuler. Les fichiers ne s'écrivent et ne partent à la corbeille qu'avec OK (commit).
class SetRow {
public:
    QString activeName() const { return active_.isEmpty() ? menuSetsDefaultsName() : active_; }
    std::function<SetRows()> current;          // les réglages de la boîte, en ensemble
    std::function<void(const SetRows&)> apply; // charge un ensemble dans la boîte
    std::function<void()> settle;              // avant tout geste sur les ensembles : la touche en attente est prise
    QWidget* row = new QWidget;

    SetRow(QDialog* dlg, const SetKind& kind, const QString& name) : dlg_(dlg), kind_(kind)
    {
        combo_->setObjectName(name);
        const auto button = [&](const char* icon, const QString& suffix, const char* tip) {
            auto* b = new QToolButton;
            b->setIcon(icons::get(QLatin1String(icon)));
            b->setObjectName(name + suffix);
            b->setToolTip(tr(tip));
            b->setAutoRaise(true);
            return b;
        };
        save_ = button("save", QStringLiteral("Save"), kind.saveTip);
        new_ = button("plus", QStringLiteral("New"), kind.newTip);
        delete_ = button("trash-2", QStringLiteral("Delete"), kind.deleteTip);
        auto* layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->addWidget(combo_, 1);
        for (QToolButton* b : {save_, new_, delete_}) layout->addWidget(b);
        const QFileInfoList list = QDir(kind.folder()).entryInfoList({QStringLiteral("*.") + QLatin1String(kind.ext)}, QDir::Files, QDir::Name);
        for (const QFileInfo& fi : list)
            if (auto rows = readSetFile(fi.filePath(), QLatin1String(kind.root)); rows && fi.completeBaseName().compare(menuSetsDefaultsName(), Qt::CaseInsensitive) != 0) {
                sets_[fi.completeBaseName()] = *rows;
                files_.insert(fi.completeBaseName(), fi.filePath());
            }
        active_ = QSettings().value(QLatin1String(kind.settings)).toString();
        if (!sets_.count(active_)) {
            if (QFileInfo::exists(fileOf(active_))) unread_ = active_;
            active_.clear();
        }
        QObject::connect(combo_, &QComboBox::activated, dlg, [this](int i) {
            const QString target = combo_->itemData(i).toString(); // la liste se refait quand la touche en attente est prise
            before();
            pick(target);
        });
        QObject::connect(save_, &QToolButton::clicked, dlg, [this] { before(), save(); });
        QObject::connect(new_, &QToolButton::clicked, dlg, [this] { before(), askName(); });
        QObject::connect(delete_, &QToolButton::clicked, dlg, [this] { before(), remove(); });
    }

    bool modified() const { return current() != (active_.isEmpty() ? SetRows{} : sets_.at(active_)); }

    void refresh()
    {
        if (!current) return;
        const QSignalBlocker block(combo_);
        combo_->clear();
        const bool changed = modified();
        const QString suffix = tr(" (modifié)");
        combo_->addItem(menuSetsDefaultsName() + (active_.isEmpty() && changed ? suffix : QString()), QString());
        for (const auto& [name, rows] : sets_) combo_->addItem(name + (name == active_ && changed ? suffix : QString()), name);
        combo_->setCurrentIndex(std::max(0, combo_->findData(active_)));
        save_->setEnabled(changed);
        delete_->setEnabled(!active_.isEmpty());
    }

    void commit()
    {
        QStringList refused;
        for (auto it = toDelete_.begin(); it != toDelete_.end(); ++it)
            if (QFile::exists(it.value()) && !QFile::moveToTrash(it.value())) QFile::remove(it.value());
        for (const QString& name : toWrite_)
            if (sets_.count(name)) {
                QDir().mkpath(QFileInfo(fileOf(name)).absolutePath());
                if (!writeSetFile(fileOf(name), QLatin1String(kind_.root), sets_[name])) refused << QDir::toNativeSeparators(fileOf(name));
            }
        if (!refused.isEmpty()) QMessageBox::warning(dlg_, QStringLiteral("Imagine"), tr("L'ensemble n'a pas pu être enregistré : %1").arg(refused.join(QStringLiteral(", "))));
        // Un ensemble au fichier illisible reste celui en usage : son fichier peut revenir (PhotoCraft #25089)
        if (active_.isEmpty() && !unread_.isEmpty()) return;
        if (active_.isEmpty()) QSettings().remove(QLatin1String(kind_.settings));
        else QSettings().setValue(QLatin1String(kind_.settings), active_);
    }

private:
    void before() const
    {
        if (settle) settle();
    }
    QString fileOf(const QString& name) const { return files_.value(name, QDir(kind_.folder()).filePath(name + QLatin1Char('.') + QLatin1String(kind_.ext))); }

    void choose(const QString& name)
    {
        apply(name.isEmpty() ? SetRows{} : sets_[name]);
        active_ = name;
        unread_.clear(); // un autre choix
        refresh();
    }

    void store(const QString& name, const QString& file)
    {
        sets_[name] = current();
        active_ = name;
        if (!file.isEmpty()) files_.insert(name, file);
        toWrite_.insert(name);
        toDelete_.remove(name);
        refresh();
    }

    // Un nom : la boîte Enregistrer, dans le dossier des ensembles, « <ensemble> copie » proposé
    bool askName()
    {
        QDir().mkpath(kind_.folder());
        const QString suggested = QDir(kind_.folder()).filePath((active_.isEmpty() ? menuSetsDefaultsName() : active_) + tr(" copie") + QLatin1Char('.') + QLatin1String(kind_.ext));
        const QString path = askSetFile ? askSetFile(dlg_, suggested) : QFileDialog::getSaveFileName(dlg_, tr("Enregistrer"), suggested, tr(kind_.filter));
        if (path.isEmpty()) return false;
        const QString name = QFileInfo(path).completeBaseName().trimmed();
        if (name.isEmpty() || name.compare(menuSetsDefaultsName(), Qt::CaseInsensitive) == 0) return false;
        if (sets_.count(name) && QFileInfo(fileOf(name)).absoluteFilePath() != QFileInfo(path).absoluteFilePath()) {
            QMessageBox::warning(dlg_, QStringLiteral("Imagine"), tr(kind_.refused).arg(name));
            return false;
        }
        store(name, path);
        return true;
    }

    bool save()
    {
        if (active_.isEmpty()) return askName(); // l'ensemble par défaut n'a pas de copie : un nom est demandé
        store(active_, QString());
        return true;
    }

    void pick(const QString& target)
    {
        if (target == active_) return;
        refresh(); // la ligne reste sur son ensemble tant que la question attend
        const QString skipKey = QStringLiteral("dialogs/setSwitchSkip/") + QLatin1String(kind_.dir);
        if (modified() && !QSettings().value(skipKey).toBool()) {
            QMessageBox box(QMessageBox::Warning, QStringLiteral("Imagine"),
                            tr("Choisir un autre ensemble fera perdre tous les raccourcis non enregistrés. Enregistrer les modifications avant de changer d'ensemble ?"),
                            QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, dlg_);
            box.setObjectName(QStringLiteral("setSwitchBox"));
            box.button(QMessageBox::Yes)->setText(tr("Oui"));
            box.button(QMessageBox::No)->setText(tr("Non"));
            box.button(QMessageBox::Cancel)->setText(tr("Annuler"));
            box.setDefaultButton(QMessageBox::Yes);
            auto* skip = new QCheckBox(tr("Ne plus afficher"));
            box.setCheckBox(skip);
            const int answer = box.exec();
            if (answer == QMessageBox::Cancel) return;
            if (skip->isChecked() && answer == QMessageBox::Yes) QSettings().setValue(skipKey, true);
            if (answer == QMessageBox::Yes && !save()) return;
        }
        choose(target);
    }

    void remove()
    {
        if (active_.isEmpty()) return;
        QMessageBox box(QMessageBox::Question, QStringLiteral("Imagine"), tr("Voulez-vous vraiment placer %1 dans la corbeille ?").arg(active_), QMessageBox::Yes | QMessageBox::No, dlg_);
        box.setObjectName(QStringLiteral("setDeleteBox"));
        box.button(QMessageBox::Yes)->setText(tr("Oui"));
        box.button(QMessageBox::No)->setText(tr("Non"));
        if (box.exec() != QMessageBox::Yes) return;
        toDelete_.insert(active_, fileOf(active_));
        toWrite_.remove(active_);
        sets_.erase(active_);
        active_.clear(); // les réglages restent : l'ensemble par défaut, modifié
        refresh();
    }

    QDialog* dlg_;
    const SetKind& kind_;
    QComboBox* combo_ = new QComboBox;
    QToolButton *save_ = nullptr, *new_ = nullptr, *delete_ = nullptr;
    std::map<QString, SetRows> sets_;
    QString active_;
    QSet<QString> toWrite_;
    QString unread_; // l'ensemble en usage, au fichier illisible
    QHash<QString, QString> files_, toDelete_; // nom → fichier
};

// Une édition porte sur toutes les commandes qui changent ensemble (réaffectation,
// import ou réinitialisation). Comme craft-keymap, on ne garde que les écarts aux valeurs par défaut.
class ShortcutHistory {
public:
    explicit ShortcutHistory(const std::vector<ShortcutEntry>& entries) : current_(snapshot(entries)) {}

    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }

    void record(const std::vector<ShortcutEntry>& entries)
    {
        auto after = snapshot(entries);
        if (after.keys == current_.keys) return;
        pushUndo(std::move(current_));
        redo_.clear();
        current_ = std::move(after);
    }

    void step(std::vector<ShortcutEntry>& entries, bool back)
    {
        if (back) {
            if (!canUndo()) return;
            redo_.push_back(std::move(current_));
            current_ = std::move(undo_.back());
            undo_.pop_back();
            bytes_ -= current_.bytes;
        } else {
            if (!canRedo()) return;
            pushUndo(std::move(current_));
            current_ = std::move(redo_.back());
            redo_.pop_back();
        }
        for (auto& e : entries) e.setBindings(current_.keys.value(e.id, e.defaultBindings()));
    }

private:
    struct Snapshot {
        QHash<QString, QStringList> keys;
        qsizetype bytes = 0;
    };

    static Snapshot snapshot(const std::vector<ShortcutEntry>& entries)
    {
        Snapshot state;
        for (const auto& e : entries) {
            if (state.keys.contains(e.id)) continue;
            const auto keys = e.bindings();
            if (keys == e.defaultBindings()) continue;
            state.keys.insert(e.id, keys);
            state.bytes += 64 + sizeof(QStringList) + e.id.size() * sizeof(QChar);
            for (const auto& k : keys) state.bytes += 16 + sizeof(QString) + k.size() * sizeof(QChar);
        }
        return state;
    }

    void pushUndo(Snapshot state)
    {
        bytes_ += state.bytes;
        undo_.push_back(std::move(state));
        while (undo_.size() > 1 && (undo_.size() > 500 || bytes_ > (64 << 20))) {
            bytes_ -= undo_.front().bytes;
            undo_.pop_front();
        }
    }

    Snapshot current_;
    std::deque<Snapshot> undo_;
    std::vector<Snapshot> redo_;
    qsizetype bytes_ = 0;
};

QString shown(const QString& keys) { return theme::shownKeys(QKeySequence(keys)); }

QString shownList(QStringList keys)
{
    for (auto& key : keys) key = shown(key);
    return keys.join(QStringLiteral(" · "));
}

constexpr int kBindingsRole = Qt::UserRole + 2;

void showKeys(QTreeWidgetItem* item, const ShortcutEntry& e)
{
    item->setText(1, shown(e.keys));
    item->setData(1, kBindingsRole, e.bindings());
    item->setToolTip(1, shownList(e.bindings()));
}

// Dans la colonne Raccourci, chaque combinaison se choisit et se modifie séparément.
class KeyDelegate : public QStyledItemDelegate {
public:
    explicit KeyDelegate(QTreeWidget* tree) : QStyledItemDelegate(tree), tree_(tree) {}
    std::function<void(QTreeWidgetItem*, int, const QString&)> change;

    int selected(const QTreeWidgetItem* item) const
    {
        const auto count = item->data(1, kBindingsRole).toStringList().size();
        return item == current_ && slot_ < count ? slot_ : 0;
    }
    void add(QTreeWidgetItem* item)
    {
        tree_->setCurrentItem(item, 1);
        const QScopedValueRollback guard(adding_, true);
        tree_->editItem(item, 1);
    }
    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem&, const QModelIndex& index) const override
    {
        if (index.column() != 1 || index.siblingAtColumn(0).data(kEntryRole).toInt() < 0) return nullptr;
        auto* e = new QKeySequenceEdit(parent);
        e->setObjectName(QStringLiteral("shortcutEditor"));
        e->setMaximumSequenceLength(1);
        e->setProperty("binding", adding_ ? int(index.data(kBindingsRole).toStringList().size()) : selected(tree_->itemFromIndex(index)));
        return e;
    }
    void setEditorData(QWidget* editor, const QModelIndex& index) const override
    {
        const auto keys = index.data(kBindingsRole).toStringList().value(editor->property("binding").toInt());
        static_cast<QKeySequenceEdit*>(editor)->setKeySequence(QKeySequence(keys, QKeySequence::PortableText));
    }
    void setModelData(QWidget* editor, QAbstractItemModel*, const QModelIndex& index) const override
    {
        change(tree_->itemFromIndex(index), editor->property("binding").toInt(),
               static_cast<QKeySequenceEdit*>(editor)->keySequence().toString(QKeySequence::PortableText));
    }
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        auto size = QStyledItemDelegate::sizeHint(option, index);
        const auto rects = chips(option, index);
        if (!rects.isEmpty()) size.setHeight(rects.back().bottom() + 3);
        return size;
    }
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const auto rects = chips(option, index);
        if (rects.isEmpty()) return QStyledItemDelegate::paint(painter, option, index);
        QStyleOptionViewItem opt(option);
        initStyleOption(&opt, index);
        opt.text.clear();
        tree_->style()->drawControl(QStyle::CE_ItemViewItem, &opt, painter, tree_);
        painter->save();
        painter->setClipRect(opt.rect);
        painter->setRenderHint(QPainter::Antialiasing);
        const auto keys = index.data(kBindingsRole).toStringList();
        const int chosen = selected(tree_->itemFromIndex(index));
        for (int i = 0; i < rects.size(); ++i) {
            const QRect rect = rects[i].translated(opt.rect.topLeft());
            const bool active = opt.state.testFlag(QStyle::State_Selected) && chosen == i;
            painter->setPen(active ? opt.palette.highlightedText().color() : opt.palette.mid().color());
            painter->setBrush(active ? opt.palette.highlight() : opt.palette.button());
            painter->drawRoundedRect(rect.adjusted(0, 0, -1, -1), 3, 3);
            painter->setPen(active ? opt.palette.highlightedText().color() : opt.palette.buttonText().color());
            painter->drawText(rect, Qt::AlignCenter, shown(keys[i]));
        }
        painter->restore();
    }
    bool editorEvent(QEvent* event, QAbstractItemModel* model, const QStyleOptionViewItem& option, const QModelIndex& index) override
    {
        if (event->type() == QEvent::MouseButtonPress) {
            current_ = tree_->itemFromIndex(index);
            slot_ = 0;
            const auto pt = static_cast<QMouseEvent*>(event)->position().toPoint() - option.rect.topLeft();
            const auto rects = chips(option, index);
            for (int i = 0; i < rects.size(); ++i)
                if (rects[i].contains(pt)) slot_ = i;
            tree_->viewport()->update(option.rect);
        }
        return QStyledItemDelegate::editorEvent(event, model, option, index);
    }

private:
    QList<QRect> chips(const QStyleOptionViewItem& option, const QModelIndex& index) const
    {
        if (index.column() != 1) return {};
        const auto keys = index.data(kBindingsRole).toStringList();
        if (keys.size() < 2) return {};
        const int h = option.fontMetrics.height() + 4, limit = tree_->columnWidth(1) - 3;
        int x = 3, y = 2;
        QList<QRect> result;
        for (const auto& k : keys) {
            const int w = option.fontMetrics.horizontalAdvance(shown(k)) + 12;
            if (x > 3 && x + w > limit) {
                x = 3;
                y += h + 3;
            }
            result.append(QRect(x, y, w, h));
            x += w + 4;
        }
        return result;
    }

    QTreeWidget* tree_;
    QTreeWidgetItem* current_ = nullptr;
    int slot_ = 0;
    bool adding_ = false;
};

// Les colonnes « Visibilité » et « Couleur » de l'onglet Menus (une liste des couleurs de Photoshop) ; dans un sous-menu masqué,
// elles sont grisées et ne changent plus (PhotoCraft #14338)
class ColorDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem&, const QModelIndex& index) const override
    {
        const QModelIndex row = index.siblingAtColumn(0);
        if (index.column() != 2 || (row.data(kEntryRole).toInt() < 0 && !row.data(kSubmenuRole).toInt()) || row.data(kInHiddenRole).toBool()) return nullptr;
        auto* c = new QComboBox(parent);
        c->setObjectName(QStringLiteral("menuColorList"));
        for (const int i : ColorMenu::colorOrder()) {
            QPixmap swatch(14, 14);
            swatch.fill(i ? ColorMenu::swatch(i) : Qt::transparent);
            c->addItem(QIcon(swatch), ColorMenu::colorNames().at(i));
            if (i == 0) c->insertSeparator(1);
        }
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
    bool editorEvent(QEvent* event, QAbstractItemModel* model, const QStyleOptionViewItem& option, const QModelIndex& index) override
    {
        if (index.column() > 0 && index.siblingAtColumn(0).data(kInHiddenRole).toBool()) return false;
        return QStyledItemDelegate::editorEvent(event, model, option, index);
    }

protected:
    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override
    {
        QStyledItemDelegate::initStyleOption(option, index);
        const QVariant check = index.siblingAtColumn(1).data(Qt::CheckStateRole);
        const bool hidden = check.isValid() && check.toInt() == Qt::Unchecked;
        // Une ligne masquée garde sa couleur, montrée grisée
        if (index.column() > 0 && (index.siblingAtColumn(0).data(kInHiddenRole).toBool() || (index.column() == 2 && hidden))) option->state &= ~QStyle::State_Enabled;
    }
};

// Entrée et Échap dans la boîte, avant ses boutons ; key rend vrai si la touche a servi
class DialogKeys : public QObject {
public:
    DialogKeys(QObject* parent, std::function<bool(int)> key) : QObject(parent), key_(std::move(key)) {}
    bool eventFilter(QObject* o, QEvent* e) override
    {
        return (e->type() == QEvent::KeyPress && key_(static_cast<QKeyEvent*>(e)->key())) || QObject::eventFilter(o, e);
    }

private:
    std::function<bool(int)> key_;
};

// Un chemin recopié se cherche avec ses « › », qui ne font que séparer ses parties (PhotoCraft #27030)
QStringList searchWords(const QString& text)
{
    QStringList words = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    words.removeAll(QStringLiteral("›"));
    return words;
}

// Onglet Menus : les lignes d'un sous-menu masqué, à tous les niveaux
void markInHidden(QTreeWidgetItem* item, bool inHidden)
{
    if (item->data(0, kInHiddenRole).toBool() != inHidden) {
        item->setData(0, kInHiddenRole, inHidden);
        item->setToolTip(2, inHidden ? QCoreApplication::translate("ShortcutsDialog", "Les éléments du sous-menu sont masqués : aucune couleur ne peut leur être attribuée") : QString());
    }
    const bool hides = inHidden || (item->data(0, kSubmenuRole).toInt() && item->data(1, Qt::CheckStateRole).isValid() && item->checkState(1) == Qt::Unchecked);
    for (int k = 0; k < item->childCount(); ++k) markInHidden(item->child(k), hides);
}

// Recherche dans les deux onglets : chaque mot doit figurer dans le chemin ou le libellé de la commande.
bool filterCommands(QTreeWidgetItem* item, const QString& path, const QStringList& words, Qt::CaseSensitivity cs)
{
    const QString full = path + QLatin1Char(' ') + item->text(0);
    bool any = false;
    for (int k = 0; k < item->childCount(); ++k) any = filterCommands(item->child(k), full, words, cs) || any;
    if (item->childCount() == 0)
        any = std::all_of(words.begin(), words.end(), [&](const QString& w) { return full.contains(w, cs); });
    item->setHidden(!any);
    item->setExpanded(any && !words.isEmpty());
    return any;
}

} // namespace

QStringList defaultAlternateKeys(const QString& id)
{
    static const QHash<QString, QString> defaults{
        {"edit.cut", "F2"}, {"edit.fill", "Shift+Backspace"},
#ifdef Q_OS_MACOS
        {"edit.copy", "F3"}, {"edit.paste", "F4"},
#else
        {"edit.copy", "F3|Ctrl+Ins"}, {"edit.paste", "F4|Shift+Ins"}, // les touches d'avant Ctrl + C (PhotoCraft #531)
#endif
        // Selon le clavier, le système donne { pour Maj + [
        {"tools.decreaseBrushHardness", "{"}, {"tools.increaseBrushHardness", "}"}, {"tools.firstBrush", "<"}, {"tools.lastBrush", ">"},
        {"select.inverse", "Shift+F7"}, {"view.zoomIn", "Ctrl++"}, {"view.actualPixels", "Ctrl+Alt+0"}, {"window.panel.actions", "F9"},
        {"layer.lockLayers", "Ctrl+Shift+/"}, // ouvre la boîte (PhotoCraft #28590)
#ifndef Q_OS_MACOS
        {"file.close", "Ctrl+F4"},
#endif
    };
    if (const auto* own = taskspaces::find(id)) return taskspaces::defaults(*own).mid(1);
    const auto key = defaults.value(id);
    return key.split(QLatin1Char('|'), Qt::SkipEmptyParts);
}

QStringList ShortcutEntry::bindings() const
{
    return keys.isEmpty() ? alternates : QStringList{keys} + alternates;
}

QStringList ShortcutEntry::defaultBindings() const
{
    QStringList list = defaultAlternateKeys(id);
    if (!defaults.isEmpty()) list.prepend(QKeySequence(defaults).toString(QKeySequence::PortableText));
    return list;
}

void ShortcutEntry::setBindings(QStringList list)
{
    list.removeAll(QString());
    list.removeDuplicates();
    keys = list.isEmpty() ? QString() : list.takeFirst();
    alternates = list.mid(0, maxShortcutAlternates);
}

bool menuKeysAllowed(const QString& keys)
{
    const QKeySequence seq(keys, QKeySequence::PortableText);
    if (seq.isEmpty()) return true;
    const QKeyCombination c = seq[0];
    return c.keyboardModifiers().testFlag(Qt::ControlModifier) || (c.key() >= Qt::Key_F1 && c.key() <= Qt::Key_F35);
}

QString reservedShortcutWarning(const QString& keys)
{
    const QKeySequence seq(keys, QKeySequence::PortableText);
    if (seq.isEmpty()) return {};
    const auto key = seq[0].key();
    const auto mods = seq[0].keyboardModifiers();
    // PhotoCraft, prefs/shortcuts.rs. Qt représente Commande par ControlModifier sur Mac.
#ifdef Q_OS_MACOS
    constexpr auto switcher = Qt::ControlModifier;
    const bool reserved = (key == Qt::Key_Escape && mods == (Qt::ControlModifier | Qt::AltModifier))
                       || (key == Qt::Key_QuoteLeft && mods == Qt::ControlModifier);
#else
    constexpr auto switcher = Qt::AltModifier;
    const bool reserved = (key == Qt::Key_F4 && mods == Qt::AltModifier)
                       || (key == Qt::Key_Delete && mods == (Qt::ControlModifier | Qt::AltModifier))
#ifdef Q_OS_WIN
                       || (key == Qt::Key_Escape && (mods & ~Qt::ShiftModifier) == Qt::ControlModifier);
#else
                       || (key >= Qt::Key_F1 && key <= Qt::Key_F12 && mods == (Qt::ControlModifier | Qt::AltModifier));
#endif
#endif
    if (!reserved && !((key == Qt::Key_Tab || key == Qt::Key_Backtab) && (mods & ~Qt::ShiftModifier) == switcher)) return {};
    return QObject::tr("Le système réserve le raccourci « %1 ».").arg(shown(keys));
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
        const QString menu = e.scope.isEmpty() ? e.path.section(QLatin1Char('/'), 0, 0) : e.path.section(QLatin1Char('/'), 0, 1).replace(u'/', QLatin1String(" > "));
        if (!menus.contains(menu)) menus << menu;
        QStringList keys = e.bindings();
        for (QString& key : keys) key = shown(key);
        rows[menu] += QStringLiteral("<tr><td>%1</td><td>%2</td></tr>\n").arg(e.label.toHtmlEscaped(), keys.join(QStringLiteral(" · ")).toHtmlEscaped());
    }
    for (const QString& m : menus)
        out += QStringLiteral("<h2>%1</h2>\n<table><tr><th>%2</th><th>%3</th></tr>\n").arg(m.toHtmlEscaped(),
                   QCoreApplication::translate("ShortcutsDialog", "Commande"), QCoreApplication::translate("ShortcutsDialog", "Raccourci")) +
               rows.value(m) + QStringLiteral("</table>\n");
    return out + QStringLiteral("</body></html>\n");
}

std::optional<std::vector<ShortcutEntry>> askShortcuts(QWidget* parent, std::vector<ShortcutEntry> entries, int tab, int& category, const kys::Set* incoming,
                                                        bool legacyUndoActive, PanelMenuRows* panelMenus)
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

    // Haut : ensemble (PhotoCraft #14326) et catégorie de raccourcis (#14315)
    SetRow keySets(&dlg, kShortcutSets, QStringLiteral("shortcutSet"));
    auto* kind = new QComboBox;
    kind->addItems({QCoreApplication::translate("ShortcutsDialog", "Menus de l'application"), QCoreApplication::translate("ShortcutsDialog", "Menus des panneaux"), QCoreApplication::translate("ShortcutsDialog", "Outils"), QCoreApplication::translate("ShortcutsDialog", "Espaces de travail")});
    kind->setObjectName(QStringLiteral("shortcutsKind"));
    kind->setCurrentIndex(std::clamp(category, 0, kind->count() - 1));
    auto* top = new QFormLayout;
    top->addRow(QCoreApplication::translate("ShortcutsDialog", "Ensemble :"), keySets.row);
    top->addRow(QCoreApplication::translate("ShortcutsDialog", "Raccourcis pour :"), kind);
    // Outils et Espaces de travail : la touche d'un outil va aussi au même outil de chaque espace (PhotoCraft #25170)
    auto* applyAll = new QCheckBox(QCoreApplication::translate("ShortcutsDialog", "Appliquer à toutes les commandes"));
    applyAll->setObjectName(QStringLiteral("shortcutsApplyToAll"));
    applyAll->setToolTip(QCoreApplication::translate("ShortcutsDialog", "Mettre à jour les raccourcis des commandes communes aux outils et aux espaces de travail"));
    applyAll->setChecked(panelMenus && panelMenus->applyToAll);
    QObject::connect(applyAll, &QCheckBox::toggled, &dlg, [panelMenus](bool on) {
        if (panelMenus) panelMenus->applyToAll = on;
    });
    top->addRow(QString(), applyAll);

    auto* tree = new QTreeWidget;
    tree->setObjectName(QStringLiteral("shortcutsTree"));
    tree->setColumnCount(2);
    tree->headerItem()->setText(1, QCoreApplication::translate("ShortcutsDialog", "Raccourci"));
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree->header()->resizeSection(1, 200);
    auto* keyDelegate = new KeyDelegate(tree);
    tree->setItemDelegate(keyDelegate);
    QObject::connect(tree->header(), &QHeaderView::sectionResized, tree, [tree](int column) {
        if (column == 1) tree->doItemsLayout();
    });
    tree->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::SelectedClicked | QAbstractItemView::EditKeyPressed);

    // Arbre des menus ; une commande présente dans deux menus n'apparaît qu'une fois
    QHash<QString, QTreeWidgetItem*> menus;
    QHash<QString, QTreeWidgetItem*> items; // par identifiant
    QList<QTreeWidgetItem*> otherKeys;
    for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
        const ShortcutEntry& e = entries[static_cast<size_t>(i)];
        if (items.contains(e.id)) continue;
        QTreeWidgetItem* parentItem = nullptr;
        QString sofar;
        if (e.inTools()) {
            auto* item = new QTreeWidgetItem(tree, {e.label, shown(e.keys)});
            item->setData(0, kEntryRole, i);
            item->setFlags(item->flags() | Qt::ItemIsEditable);
            item->setHidden(true);
            if (e.tool >= 0) item->setIcon(0, icons::get(QLatin1String(toolInfo(static_cast<Tool>(e.tool)).icon)));
            else otherKeys << item;
            items.insert(e.id, item);
            continue;
        }
        if (!e.panel.isEmpty()) sofar = QStringLiteral("panneau");
        if (!e.scope.isEmpty()) sofar = QStringLiteral("espace");
        const QStringList parts = e.panel.isEmpty() ? e.path.split(QLatin1Char('/')) : QStringList{e.panel};
        for (const QString& part : e.scope.isEmpty() ? parts : parts.mid(1)) {
            sofar += QLatin1Char('/') + part;
            QTreeWidgetItem*& slot = menus[sofar];
            if (!slot) {
                slot = parentItem ? new QTreeWidgetItem(parentItem, {part}) : new QTreeWidgetItem(tree, {part});
                slot->setData(0, kEntryRole, -1);
                slot->setData(0, kPanelRole, !e.panel.isEmpty());
                slot->setData(0, kSpaceRole, !e.scope.isEmpty());
            }
            parentItem = slot;
        }
        auto* item = new QTreeWidgetItem(parentItem, {e.label, shown(e.keys)});
        item->setData(0, kEntryRole, i);
        item->setFlags(item->flags() | Qt::ItemIsEditable);
        items.insert(e.id, item);
    }

    // Outils : ceux de la barre dans son ordre d'origine, puis les autres touches (PhotoCraft #25168)
    for (QTreeWidgetItem* item : std::as_const(otherKeys)) {
        tree->takeTopLevelItem(tree->indexOfTopLevelItem(item));
        tree->addTopLevelItem(item);
        item->setHidden(true);
    }

    // Les panneaux dans l'ordre alphabétique (PhotoCraft)
    QList<QTreeWidgetItem*> panels;
    for (int k = tree->topLevelItemCount() - 1; k >= 0; --k)
        if (tree->topLevelItem(k)->data(0, kPanelRole).toBool()) panels << tree->takeTopLevelItem(k);
    std::ranges::sort(panels, [](const auto* a, const auto* b) { return QString::localeAwareCompare(a->text(0), b->text(0)) < 0; });
    tree->addTopLevelItems(panels);

    for (const auto& e : entries)
        if (auto* item = items.value(e.id)) showKeys(item, e);
    auto* keySearch = new QLineEdit;
    keySearch->setObjectName(QStringLiteral("shortcutsSearch"));
    keySearch->setClearButtonEnabled(true);
    auto* keyCase = new QCheckBox(QCoreApplication::translate("ShortcutsDialog", "Respecter la casse"));
    keyCase->setObjectName(QStringLiteral("shortcutsMatchCase"));
    auto* empty = new QLabel(tree->viewport());
    empty->setObjectName(QStringLiteral("shortcutsEmpty"));
    empty->setAlignment(Qt::AlignCenter);
    empty->setWordWrap(true);
    empty->setAttribute(Qt::WA_TransparentForMouseEvents);
    (new QVBoxLayout(tree->viewport()))->addWidget(empty);
    const auto filterKeys = [tree, keySearch, keyCase, kind, empty, &entries] {
        const int area = kind->currentIndex();
        tree->setCurrentItem(nullptr); // une commande filtrée ne reçoit plus les boutons de modification
        const auto words = searchWords(keySearch->text());
        const auto cs = keyCase->isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive;
        bool any = false;
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            auto* item = tree->topLevelItem(i);
            const int e = item->data(0, kEntryRole).toInt();
            const bool tool = e >= 0 && entries[static_cast<size_t>(e)].inTools();
            if (area != (tool ? 2 : item->data(0, kSpaceRole).toBool() ? 3 : item->data(0, kPanelRole).toBool() ? 1 : 0)) item->setHidden(true);
            else any = filterCommands(item, {}, words, cs) || any;
        }
        // Comme dans PhotoCraft, les commandes qui ouvrent un panneau ou un espace restent dans les menus.
        if (!any) empty->setText(area == 1 || area == 3 ? QCoreApplication::translate("ShortcutsDialog", "Aucune commande dans cette catégorie.")
                                                        : QCoreApplication::translate("ShortcutsDialog", "Aucune commande trouvée."));
        empty->setVisible(!any);
    };
    const auto changeCategory = [tree, keySearch, filterKeys, applyAll, top, &category](int area) {
        const QStringList headings = {QCoreApplication::translate("ShortcutsDialog", "Commande de menu de l'application"),
                                      QCoreApplication::translate("ShortcutsDialog", "Commande de menu de panneau"),
                                      QCoreApplication::translate("ShortcutsDialog", "Commande du panneau Outils"),
                                      QCoreApplication::translate("ShortcutsDialog", "Commande d'espace de travail")};
        const QStringList hints = {QCoreApplication::translate("ShortcutsDialog", "Rechercher dans les menus de l'application"),
                                   QCoreApplication::translate("ShortcutsDialog", "Rechercher dans les menus des panneaux"),
                                   QCoreApplication::translate("ShortcutsDialog", "Rechercher dans les outils"),
                                   QCoreApplication::translate("ShortcutsDialog", "Rechercher dans les espaces de travail")};
        category = area;
        top->setRowVisible(applyAll, area >= 2);
        tree->headerItem()->setText(0, headings.at(area));
        keySearch->setPlaceholderText(hints.at(area));
        filterKeys();
    };
    QObject::connect(keySearch, &QLineEdit::textChanged, &dlg, filterKeys);
    QObject::connect(keyCase, &QCheckBox::toggled, &dlg, filterKeys);
    QObject::connect(kind, &QComboBox::currentIndexChanged, &dlg, changeCategory);
    changeCategory(kind->currentIndex());

    auto* warning = new QLabel;
    warning->setObjectName(QStringLiteral("shortcutWarning"));
    warning->setWordWrap(true);
    const auto where = [&](const ShortcutEntry& e) { return QString(e.scope.isEmpty() ? e.path : e.path.section(u'/', 0, 1)).replace(QLatin1Char('/'), QStringLiteral(" > ")) + QStringLiteral(" > ") + e.label; };

    // Une touche déjà prise, tapée ou rendue par « Utiliser par défaut », attend dans sa case (PhotoCraft #14310, #14309) :
    // Accepter, Entrée, OK ou une autre ligne la prend ; Échap ou « Annuler les modifications » rend la case
    struct Pending {
        ShortcutEntry* entry;
        QStringList keys;
        QString conflict; // la première commande qui perd sa touche
    };
    std::optional<Pending> pending;
    auto* pendingRow = new QWidget;
    pendingRow->setObjectName(QStringLiteral("shortcutPending"));
    auto* accept = new QPushButton(QCoreApplication::translate("ShortcutsDialog", "Accepter"));
    auto* acceptGo = new QPushButton(QCoreApplication::translate("ShortcutsDialog", "Accepter et aller au conflit"));
    auto* revert = new QPushButton(QCoreApplication::translate("ShortcutsDialog", "Annuler les modifications"));
    accept->setObjectName(QStringLiteral("shortcutAccept"));
    acceptGo->setObjectName(QStringLiteral("shortcutAcceptGo"));
    revert->setObjectName(QStringLiteral("shortcutRevert"));
    auto* pendingLayout = new QHBoxLayout(pendingRow);
    pendingLayout->setContentsMargins(0, 0, 0, 0);
    for (QPushButton* b : {accept, acceptGo, revert}) {
        b->setAutoDefault(false);
        pendingLayout->addWidget(b);
    }
    pendingLayout->addStretch();
    pendingRow->hide();

    ShortcutHistory history(entries);
    auto* undo = new QPushButton(icons::get(QStringLiteral("rotate-ccw")), QObject::tr("Annuler la modification"));
    auto* redo = new QPushButton(icons::get(QStringLiteral("rotate-cw")), QObject::tr("Rétablir la modification"));
    auto* resetAll = new QPushButton(QObject::tr("Tout réinitialiser…"));
    undo->setObjectName(QStringLiteral("shortcutUndo"));
    redo->setObjectName(QStringLiteral("shortcutRedo"));
    resetAll->setObjectName(QStringLiteral("shortcutResetAll"));
    undo->setEnabled(false);
    redo->setEnabled(false);
    const auto refreshKeys = [&] {
        undo->setEnabled(history.canUndo());
        redo->setEnabled(history.canRedo());
        const QSignalBlocker block(tree);
        for (const auto& e : entries)
            if (auto* item = items.value(e.id)) showKeys(item, e);
        if (pending)
            if (auto* item = items.value(pending->entry->id)) {
                ShortcutEntry shownEntry = *pending->entry;
                shownEntry.setBindings(pending->keys);
                showKeys(item, shownEntry);
            }
        pendingRow->setVisible(pending.has_value());
        keySets.refresh();
    };

    const auto step = [&](bool back) {
        if (std::exchange(pending, std::nullopt) && back) { // la touche en attente est la dernière modification
            warning->clear();
            return refreshKeys();
        }
        history.step(entries, back);
        warning->clear();
        refreshKeys();
    };
    QObject::connect(undo, &QPushButton::clicked, &dlg, [&] { step(true); });
    QObject::connect(redo, &QPushButton::clicked, &dlg, [&] { step(false); });
    QObject::connect(resetAll, &QPushButton::clicked, &dlg, [&] {
        QMessageBox box(QMessageBox::Question, QObject::tr("Raccourcis clavier"),
                        QObject::tr("Rétablir tous les raccourcis par défaut dans cet ensemble ?"),
                        QMessageBox::Ok | QMessageBox::Cancel, &dlg);
        box.setObjectName(QStringLiteral("shortcutResetConfirm"));
        box.button(QMessageBox::Ok)->setText(QObject::tr("Tout réinitialiser"));
        if (box.exec() != QMessageBox::Ok) return;
        pending.reset();
        for (auto& e : entries) e.setBindings(e.defaultBindings());
        history.record(entries);
        warning->clear();
        refreshKeys();
    });

    // Des outils peuvent partager une lettre, même de groupes différents (PhotoCraft #21295) ; une touche d'espace de travail
    // ne vaut que dans cet espace
    const auto apart = [](const ShortcutEntry& a, const ShortcutEntry& b) {
        return a.scope != b.scope || (a.tool >= 0 && b.tool >= 0) || (a.scopeTool && b.scopeTool);
    };
    // « Appliquer à toutes les commandes » : le même outil de chaque espace, et ce que sa touche y prend
    const auto twins = [&](const ShortcutEntry& e, const ShortcutEntry& other) { return applyAll->isChecked() && e.tool >= 0 && other.same == e.tool; };
    const auto spares = [&](const ShortcutEntry& e, const ShortcutEntry& other, const QStringList& keys) {
        return !other.scope.isEmpty() && !other.scopeTool && std::ranges::any_of(keys, [&](const QString& k) { return other.bindings().contains(k); }) &&
               std::ranges::any_of(entries, [&](const ShortcutEntry& t) { return t.scope == other.scope && twins(e, t); });
    };
    // Retirer seulement la combinaison réattribuée. La première touche restante prend la
    // place de la touche principale, comme dans le menu et au prochain démarrage.
    const auto commit = [&](ShortcutEntry& e, const QStringList& keys) {
        const bool changed = keys != e.bindings();
        pending.reset();
        warning->clear();
        for (auto& other : entries) {
            if (other.id == e.id) {
                other.setBindings(keys);
                continue;
            }
            if (changed && twins(e, other)) {
                other.setBindings(keys);
                continue;
            }
            if (apart(e, other) && !spares(e, other, keys)) continue;
            auto held = other.bindings();
            for (const auto& key : keys)
                if (held.removeAll(key)) other.setBindings(held);
        }
        history.record(entries);
        refreshKeys();
    };
    const auto assign = [&](ShortcutEntry& e, const QStringList& keys) {
        QStringList taken, losers;
        QString conflict, inUse;
        QSet<QString> seen;
        for (const auto& other : entries) {
            if (other.id == e.id || seen.contains(other.id)) continue;
            seen.insert(other.id);
            if (spares(e, other, keys)) {
                inUse += QStringLiteral("\n- ") + where(other);
                if (conflict.isEmpty()) conflict = other.id;
            }
            if (apart(e, other)) continue;
            const auto held = other.bindings();
            for (const auto& key : keys) {
                if (!held.contains(key)) continue;
                if (!taken.contains(shown(key))) taken << shown(key);
                if (!losers.contains(where(other))) losers << where(other);
                if (conflict.isEmpty()) conflict = other.id;
            }
        }
        if (conflict.isEmpty()) return commit(e, keys);
        pending = Pending{&e, keys, conflict};
        refreshKeys();
        QStringList told;
        if (!losers.isEmpty())
            told << QCoreApplication::translate("ShortcutsDialog", "« %1 » est déjà utilisé et sera retiré de %2 si vous l'acceptez.")
                        .arg(taken.join(QStringLiteral(" », « ")), losers.join(QStringLiteral(", ")));
        if (!inUse.isEmpty()) told << QCoreApplication::translate("ShortcutsDialog", "Si vous continuez, vous modifierez ces raccourcis déjà utilisés :") + inUse;
        warning->setText(told.join(u'\n'));
    };
    const auto settle = [&](bool take) {
        if (!pending) return;
        const Pending p = *std::exchange(pending, std::nullopt);
        if (take) return commit(*p.entry, p.keys);
        warning->clear();
        refreshKeys();
    };
    keySets.settle = [&] { settle(true); };
    QObject::connect(accept, &QPushButton::clicked, &dlg, [&] { settle(true); });
    QObject::connect(revert, &QPushButton::clicked, &dlg, [&] { settle(false); });
    QObject::connect(acceptGo, &QPushButton::clicked, &dlg, [&] {
        if (!pending) return;
        const QString id = pending->conflict;
        settle(true);
        const auto other = std::ranges::find(entries, id, &ShortcutEntry::id);
        QTreeWidgetItem* item = items.value(id);
        if (other == entries.end() || !item) return;
        kind->setCurrentIndex(!other->scope.isEmpty() ? 3 : other->inTools() ? 2 : other->panel.isEmpty() ? 0 : 1);
        if (item->isHidden()) keySearch->clear();
        for (auto* up = item->parent(); up; up = up->parent()) up->setExpanded(true);
        tree->setCurrentItem(item, 1);
        tree->scrollToItem(item);
        tree->setFocus();
    });
    QObject::connect(tree, &QTreeWidget::currentItemChanged, &dlg, [&](QTreeWidgetItem* item) {
        if (pending && item != items.value(pending->entry->id)) settle(true);
    });
    dlg.installEventFilter(new DialogKeys(&dlg, [&](int key) {
        const bool enter = key == Qt::Key_Return || key == Qt::Key_Enter;
        if (!pending || (!enter && key != Qt::Key_Escape)) return false;
        settle(enter);
        return true;
    }));
    keyDelegate->change = [&](QTreeWidgetItem* item, int slot, QString keys) {
        const int i = item->data(0, kEntryRole).toInt();
        if (i < 0) return;
        auto& e = entries[static_cast<size_t>(i)];
        settle(pending && pending->entry->id != e.id); // retapée dans la même case, la nouvelle touche remplace celle qui attend
        auto list = e.bindings();
        if (slot < 0 || slot > list.size() || list.value(slot) == keys) return;
        // Maj sert à parcourir les outils qui partagent une lettre (#14308).
        if ((e.tool >= 0 || e.scopeTool) && keys.startsWith("Shift+") && keys.size() == 7 && keys.back() >= u'A' && keys.back() <= u'Z')
            keys = keys.right(1);
        if (const auto reason = reservedShortcutWarning(keys); !reason.isEmpty()) {
            refreshKeys();
            warning->setText(reason);
            return;
        }
        if (!e.scope.isEmpty()) {
            // Un outil prend une lettre, une autre commande de l'espace la touche qu'on veut
            if (e.scopeTool && !keys.isEmpty() && (keys.size() != 1 || keys[0] < u'A' || keys[0] > u'Z')) {
                refreshKeys();
                warning->setText(QCoreApplication::translate("ShortcutsDialog", "« %1 » n'est pas un raccourci valable. Seules les lettres de A à Z servent aux outils.").arg(shown(keys)));
                return;
            }
        } else if (e.inTools() && !e.toolCommand && !keys.isEmpty()) {
            const bool letter = keys.size() == 1 && keys[0] >= QLatin1Char('A') && keys[0] <= QLatin1Char('Z');
            const QString holder = letter ? fixedLetterCommand(keys[0].toLatin1()) : QString();
            if ((!letter && !(e.held && menuKeysAllowed(keys))) || !holder.isEmpty()) {
                refreshKeys();
                warning->setText(letter ? QCoreApplication::translate("ShortcutsDialog", "Le raccourci « %1 » est déjà utilisé par %2.").arg(keys, holder)
                                        : QCoreApplication::translate("ShortcutsDialog", "« %1 » n'est pas un raccourci valable. Seules les lettres de A à Z servent aux outils.").arg(shown(keys)));
                return;
            }
        }
        if (e.scope.isEmpty() && (!e.inTools() || e.toolCommand) && !menuKeysAllowed(keys) && !e.defaultBindings().contains(keys)) {
            refreshKeys();
            warning->setText(QCoreApplication::translate("ShortcutsDialog", "« %1 » n'est pas un raccourci valable. Les commandes de menu doivent avoir Ctrl ou une touche F dans leur raccourci.").arg(shown(keys)));
            return;
        }
        if (list.contains(keys)) {
            refreshKeys();
            return;
        }
        if (slot < list.size()) list.removeAt(slot);
        if (!keys.isEmpty()) list.insert(slot, keys);
        assign(e, list);
        // Une action peut recevoir la même touche de fonction, et passe alors avant la commande (PhotoCraft #14310)
        if (const QKeySequence seq(keys, QKeySequence::PortableText); !pending && e.scope.isEmpty() && !seq.isEmpty() && seq[0].key() >= Qt::Key_F1 && seq[0].key() <= Qt::Key_F35 && seq[0].keyboardModifiers())
            warning->setText(QCoreApplication::translate("ShortcutsDialog", "Cette touche est libre, mais une action peut aussi la recevoir : l'action s'exécute alors à la place de cette commande."));
    };
    QObject::connect(tree, &QTreeWidget::itemChanged, &dlg, [&](QTreeWidgetItem* item, int column) {
        if (column == 1) keyDelegate->change(item, 0, QKeySequence(item->text(1), QKeySequence::NativeText).toString(QKeySequence::PortableText));
    });

    // Chaque touche est un attribut distinct. Une ancienne ligne « keys » n'a pas de touches secondaires.
    keySets.current = [&entries] {
        SetRows rows;
        for (const auto& e : entries) {
            if (e.bindings() == e.defaultBindings()) continue;
            auto& row = rows[e.id];
            row[QStringLiteral("keys")] = e.keys;
            for (int i = 0; i < e.alternates.size(); ++i) row[QStringLiteral("alt%1").arg(i + 1)] = e.alternates[i];
        }
        return rows;
    };
    keySets.apply = [&](const SetRows& rows) {
        pending.reset();
        warning->clear();
        for (auto& e : entries) {
            const auto it = rows.find(e.id);
            auto list = e.defaultBindings();
            if (it != rows.end() && it->second.contains(QStringLiteral("keys"))) {
                list = {it->second.at(QStringLiteral("keys"))};
                for (int n = 1; n <= maxShortcutAlternates; ++n) {
                    const auto alt = it->second.find(QStringLiteral("alt%1").arg(n));
                    if (alt != it->second.end()) list << alt->second;
                }
                list.removeIf([&](const QString& key) {
                    const auto reason = reservedShortcutWarning(key);
                    if (reason.isEmpty()) return false;
                    warning->setText(reason);
                    return true;
                });
            }
            e.setBindings(list);
        }
        history = ShortcutHistory(entries);
        refreshKeys();
    };

    // Boutons de droite
    auto* buttons = new QDialogButtonBox(Qt::Vertical);
    buttons->addButton(QDialogButtonBox::Ok)->setText(QCoreApplication::translate("ShortcutsDialog", "OK"));
    buttons->addButton(QDialogButtonBox::Cancel)->setText(QCoreApplication::translate("ShortcutsDialog", "Annuler"));
    auto* side = new QVBoxLayout;
    auto* useDefault = new QPushButton(QCoreApplication::translate("ShortcutsDialog", "Utiliser par défaut"));
    auto* add = new QPushButton(QCoreApplication::translate("ShortcutsDialog", "Ajouter un raccourci"));
    add->setObjectName(QStringLiteral("shortcutAdd"));
    auto* remove = new QPushButton(QCoreApplication::translate("ShortcutsDialog", "Supprimer le raccourci"));
    auto* summarize = new QPushButton(QCoreApplication::translate("ShortcutsDialog", "Résumer…"));
    QObject::connect(summarize, &QPushButton::clicked, &dlg, [&] {
        settle(true);
        const QString path = QFileDialog::getSaveFileName(&dlg, QCoreApplication::translate("ShortcutsDialog", "Résumer"),
                                                          QCoreApplication::translate("ShortcutsDialog", "Imagine par défaut") + QStringLiteral(".htm"),
                                                          QStringLiteral("HTML (*.htm *.html)"));
        if (path.isEmpty()) return;
        QSaveFile f(path);
        const QByteArray page = shortcutsSummary(entries).toUtf8();
        if (!f.open(QIODevice::WriteOnly) || f.write(page) != page.size() || !f.commit())
            warning->setText(QCoreApplication::translate("ShortcutsDialog", "Impossible d'écrire « %1 ».").arg(path));
    });
    const auto review = [&](const kys::Set& set) {
        if (!set.error.isEmpty()) {
            QMessageBox::warning(&dlg, QObject::tr("Importer des raccourcis clavier"), set.error);
            return;
        }
        settle(true);
        if (!kys::reviewShortcuts(&dlg, set, entries)) return;
        history.record(entries);
        warning->clear();
        refreshKeys();
    };
    auto* importButton = new QPushButton(QObject::tr("Importer…"));
    importButton->setObjectName(QStringLiteral("shortcutImport"));
    QObject::connect(importButton, &QPushButton::clicked, &dlg, [&] {
        const auto path = QFileDialog::getOpenFileName(&dlg, QObject::tr("Importer des raccourcis clavier"), {},
                                                       QObject::tr("Raccourcis Photoshop (*.kys *.KYS *.psp *.PSP)"));
        if (!path.isEmpty()) review(kys::readFile(path));
    });
    if (incoming) QTimer::singleShot(0, &dlg, [&] { review(*incoming); });
    auto* exportButton = new QPushButton(QObject::tr("Exporter au format .kys…"));
    exportButton->setObjectName(QStringLiteral("shortcutExport"));
    QObject::connect(exportButton, &QPushButton::clicked, &dlg, [&] {
        settle(true);
        QFileDialog picker(&dlg, QObject::tr("Exporter les raccourcis clavier"), keySets.activeName() + QStringLiteral(".kys"),
                           QObject::tr("Raccourcis Photoshop (*.kys)"));
        picker.setAcceptMode(QFileDialog::AcceptSave);
        picker.setDefaultSuffix(QStringLiteral("kys"));
        if (picker.exec() != QDialog::Accepted || picker.selectedFiles().isEmpty()) return;
        const QString path = picker.selectedFiles().first();
        const auto result = kys::write(QFileInfo(path).completeBaseName(), entries);
        QSaveFile file(path);
        if (result.data.isEmpty() || !file.open(QIODevice::WriteOnly) || file.write(result.data) != result.data.size() || !file.commit()) {
            QMessageBox::warning(&dlg, QObject::tr("Exporter les raccourcis clavier"), QObject::tr("Impossible d'écrire « %1 ».").arg(path));
            return;
        }
        warning->setText(result.skipped.isEmpty() ? QObject::tr("Ensemble exporté dans « %1 ».").arg(path)
                                                  : QObject::tr("Touches non exportées pour %1.").arg(result.skipped.join(QStringLiteral(", "))));
    });
    for (QPushButton* b : {useDefault, add, remove, importButton, exportButton, summarize}) side->addWidget(b);
    side->addStretch();
    for (QPushButton* b : {undo, redo, resetAll}) side->addWidget(b);
    const auto selectedEntry = [&]() -> QTreeWidgetItem* {
        QTreeWidgetItem* item = tree->currentItem();
        return item && item->data(0, kEntryRole).toInt() >= 0 ? item : nullptr;
    };
    useDefault->setObjectName(QStringLiteral("shortcutDefault"));
    remove->setObjectName(QStringLiteral("shortcutRemove"));
    const auto updateButtons = [&] {
        const auto* item = selectedEntry();
        const auto* e = item ? &entries[static_cast<size_t>(item->data(0, kEntryRole).toInt())] : nullptr;
        add->setEnabled(e && e->alternates.size() < maxShortcutAlternates);
        useDefault->setEnabled(e && e->bindings() != e->defaultBindings());
        remove->setEnabled(e && !e->bindings().isEmpty());
    };
    QObject::connect(tree, &QTreeWidget::currentItemChanged, &dlg, updateButtons);
    QObject::connect(tree->model(), &QAbstractItemModel::dataChanged, &dlg, updateButtons);
    updateButtons();
    QObject::connect(add, &QPushButton::clicked, &dlg, [&] {
        settle(true);
        if (auto* item = selectedEntry()) keyDelegate->add(item);
    });
    QObject::connect(useDefault, &QPushButton::clicked, &dlg, [&] {
        settle(false);
        if (auto* item = selectedEntry()) {
            auto& e = entries[static_cast<size_t>(item->data(0, kEntryRole).toInt())];
            assign(e, e.defaultBindings());
        }
    });
    QObject::connect(remove, &QPushButton::clicked, &dlg, [&] {
        if (pending) return settle(false); // la touche en attente s'en va, l'ancienne revient
        if (auto* item = selectedEntry()) keyDelegate->change(item, keyDelegate->selected(item), {});
    });

    auto* keysLayout = new QVBoxLayout(keysTab);
    keysLayout->addLayout(top);
    // Ce choix est indépendant du brouillon et ne modifie les touches qu'au lancement suivant (#18435).
    auto* legacyUndo = new QCheckBox(QObject::tr("Utiliser les anciens raccourcis d’annulation"));
    legacyUndo->setObjectName(QStringLiteral("legacyUndoShortcuts"));
    const auto legacyKey = QStringLiteral("prefs/useLegacyUndoShortcuts");
    legacyUndo->setChecked(QSettings().value(legacyKey).toBool());
    QObject::connect(legacyUndo, &QCheckBox::toggled, &dlg, [&, legacyKey, legacyUndoActive](bool on) {
        QSettings().setValue(legacyKey, on);
        if (on || legacyUndoActive)
            QMessageBox::information(&dlg, QObject::tr("Raccourcis clavier"), QObject::tr("Cette modification prendra effet au prochain lancement d’Imagine."));
    });
    keysLayout->addWidget(legacyUndo);
    auto* legacyChannels = new QCheckBox(QObject::tr("Utiliser les anciens raccourcis des couches"));
    legacyChannels->setObjectName(QStringLiteral("legacyChannelShortcuts"));
    const auto channelKey = QStringLiteral("prefs/useLegacyChannelShortcuts");
    legacyChannels->setChecked(QSettings().value(channelKey).toBool());
    keysLayout->addWidget(legacyChannels);
    auto* keySearchRow = new QHBoxLayout;
    keySearchRow->addWidget(keySearch, 1);
    keySearchRow->addWidget(keyCase);
    keysLayout->addLayout(keySearchRow);
    auto* middle = new QHBoxLayout;
    middle->addWidget(tree, 1);
    middle->addLayout(side);
    keysLayout->addLayout(middle, 1);
    keysLayout->addWidget(warning);
    keysLayout->addWidget(pendingRow);
    auto* instructions = new QLabel(QCoreApplication::translate("ShortcutsDialog", "Pour modifier un raccourci : choisissez l'ensemble à modifier, ou copiez-le avec le bouton Nouveau. Sélectionnez la commande, cliquez sur son raccourci et appuyez sur les touches. OK garde les modifications."));
    instructions->setObjectName(QStringLiteral("shortcutInstructions"));
    instructions->setWordWrap(true);
    keysLayout->addWidget(instructions);

    // Onglet Menus : visibilité et couleur de chaque commande ; ligne Ensemble avec Enregistrer, Nouveau et Supprimer
    SetRow menuSets(&dlg, kMenuSets, QStringLiteral("menuSet"));
    auto* menuKind = new QComboBox;
    menuKind->addItems({QCoreApplication::translate("ShortcutsDialog", "Menus de l'application"), QCoreApplication::translate("ShortcutsDialog", "Menus des panneaux")});
    menuKind->setObjectName(QStringLiteral("menusKind"));
    if (auto* m = qobject_cast<QStandardItemModel*>(menuKind->model())) m->item(1)->setEnabled(panelMenus);
    std::vector<ShortcutEntry> panelRows = panelMenus ? panelMenus->rows : std::vector<ShortcutEntry>();
    std::vector<ShortcutEntry> submenus = panelMenus ? panelMenus->submenus : std::vector<ShortcutEntry>();
    auto* menuTop = new QFormLayout;
    menuTop->addRow(QCoreApplication::translate("ShortcutsDialog", "Ensemble :"), menuSets.row);
    menuTop->addRow(QCoreApplication::translate("ShortcutsDialog", "Menu pour :"), menuKind);
    const auto treeOf = [&dlg, &entries, &submenus](std::vector<ShortcutEntry>& list, const QString& name, const QString& heading) {
        auto* menuTree = new QTreeWidget;
        menuTree->setObjectName(name);
        menuTree->setColumnCount(3);
        menuTree->setHeaderLabels({heading, QCoreApplication::translate("ShortcutsDialog", "Visibilité"), QCoreApplication::translate("ShortcutsDialog", "Couleur")});
        menuTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        menuTree->header()->resizeSection(1, 90);
        menuTree->header()->resizeSection(2, 140);
        menuTree->setItemDelegate(new ColorDelegate(menuTree));
        menuTree->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::SelectedClicked | QAbstractItemView::EditKeyPressed);
        QHash<QString, QTreeWidgetItem*> menuItems, seen;
        for (int i = 0; i < static_cast<int>(list.size()); ++i) {
            const ShortcutEntry& e = list[static_cast<size_t>(i)];
            if (e.inTools() || e.panelOnly || seen.contains(e.id)) continue;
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
            if (ColorMenu::hideable(e.id)) item->setCheckState(1, e.hidden ? Qt::Unchecked : Qt::Checked); // PhotoCraft #14335
            seen.insert(e.id, item);
        }
        if (&list == &entries)
            for (size_t i = 0; i < submenus.size(); ++i) {
                const ShortcutEntry& e = submenus[i];
                QTreeWidgetItem* item = menuItems.value(QLatin1Char('/') + e.path);
                if (!item) continue;
                item->setData(0, kSubmenuRole, int(i) + 1);
                item->setText(2, ColorMenu::colorNames().value(e.color));
                item->setFlags(item->flags() | Qt::ItemIsEditable | Qt::ItemIsUserCheckable);
                if (ColorMenu::hideable(e.id)) item->setCheckState(1, e.hidden ? Qt::Unchecked : Qt::Checked);
            }
        for (int k = 0; k < menuTree->topLevelItemCount(); ++k) markInHidden(menuTree->topLevelItem(k), false);
        QObject::connect(menuTree, &QTreeWidget::itemChanged, &dlg, [&list, &submenus, menuTree](QTreeWidgetItem* item, int column) {
            if (const int sub = item->data(0, kSubmenuRole).toInt(); sub > 0 && column > 0) {
                ShortcutEntry& e = submenus[static_cast<size_t>(sub - 1)];
                if (column == 1) {
                    e.hidden = ColorMenu::hideable(e.id) && item->checkState(1) != Qt::Checked;
                    const QSignalBlocker block(menuTree);
                    markInHidden(item, item->data(0, kInHiddenRole).toBool());
                    menuTree->viewport()->update();
                }
                if (column == 2) e.color = std::max<int>(0, static_cast<int>(ColorMenu::colorNames().indexOf(item->text(2))));
                return;
            }
            const int i = item->data(0, kEntryRole).toInt();
            if (i < 0) return;
            const QString id = list[static_cast<size_t>(i)].id;
            for (ShortcutEntry& e : list) { // la même commande dans un autre menu
                if (e.id != id) continue;
                if (column == 1) e.hidden = ColorMenu::hideable(id) && item->checkState(1) != Qt::Checked;
                if (column == 2) e.color = std::max<int>(0, static_cast<int>(ColorMenu::colorNames().indexOf(item->text(2))));
            }
        });
        return menuTree;
    };
    auto* menuTree = treeOf(entries, QStringLiteral("menusTree"), QCoreApplication::translate("ShortcutsDialog", "Commande de menu de l'application"));
    auto* panelTree = treeOf(panelRows, QStringLiteral("panelMenusTree"), QCoreApplication::translate("ShortcutsDialog", "Commande de menu de panneau"));
    auto* menuTrees = new QStackedWidget;
    menuTrees->addWidget(menuTree);
    menuTrees->addWidget(panelTree);
    // Les ensembles de menus (PhotoCraft #14450) : commandes masquées et couleurs
    menuSets.current = [&entries, &panelRows, &submenus] {
        SetRows rows;
        for (const auto* list : {&entries, &panelRows, &submenus})
            for (const ShortcutEntry& e : *list) {
                if (e.inTools()) continue;
                if (e.hidden && ColorMenu::hideable(e.id)) rows[e.id][QStringLiteral("visible")] = QStringLiteral("false");
                if (e.color > 0) rows[e.id][QStringLiteral("color")] = QString::number(e.color);
            }
        return rows;
    };
    menuSets.apply = [&entries, &panelRows, &submenus, menuTree, panelTree](const SetRows& rows) {
        for (auto* list : {&entries, &panelRows, &submenus})
            for (ShortcutEntry& e : *list) {
                if (e.inTools()) continue;
                const auto it = rows.find(e.id);
                e.hidden = ColorMenu::hideable(e.id) && it != rows.end() && it->second.count(QStringLiteral("visible")) && it->second.at(QStringLiteral("visible")) == QLatin1String("false");
                e.color = it != rows.end() && it->second.count(QStringLiteral("color")) ? std::clamp(it->second.at(QStringLiteral("color")).toInt(), 0, static_cast<int>(ColorMenu::colorNames().size()) - 1) : 0;
            }
        for (const auto& [list, shown] : {std::pair{&entries, menuTree}, std::pair{&panelRows, panelTree}}) {
            const QSignalBlocker block(shown);
            for (QTreeWidgetItemIterator it(shown); *it; ++it) {
                const int i = (*it)->data(0, kEntryRole).toInt(), sub = (*it)->data(0, kSubmenuRole).toInt();
                if (i < 0 && sub <= 0) continue;
                const ShortcutEntry& e = sub > 0 ? submenus[static_cast<size_t>(sub - 1)] : (*list)[static_cast<size_t>(i)];
                if (ColorMenu::hideable(e.id)) (*it)->setCheckState(1, e.hidden ? Qt::Unchecked : Qt::Checked);
                (*it)->setText(2, ColorMenu::colorNames().value(e.color));
            }
            for (int k = 0; k < shown->topLevelItemCount(); ++k) markInHidden(shown->topLevelItem(k), false);
            shown->viewport()->update();
        }
    };
    for (QTreeWidget* t : {menuTree, panelTree}) QObject::connect(t, &QTreeWidget::itemChanged, &dlg, [&menuSets] { menuSets.refresh(); });
    menuSets.refresh();

    auto* menusLayout = new QVBoxLayout(menusTab);
    menusLayout->addLayout(menuTop);
    // Recherche : les commandes dont le menu et le nom contiennent tous les mots, dans n'importe quel ordre
    auto* search = new QLineEdit;
    search->setObjectName(QStringLiteral("menusSearch"));
    search->setClearButtonEnabled(true);
    const auto showKind = [menuTrees, search, panelMenus](int kind) {
        menuTrees->setCurrentIndex(kind);
        search->setPlaceholderText(kind ? QCoreApplication::translate("ShortcutsDialog", "Rechercher dans les menus des panneaux")
                                        : QCoreApplication::translate("ShortcutsDialog", "Rechercher dans les menus de l'application"));
        if (panelMenus) panelMenus->shown = kind;
    };
    QObject::connect(menuKind, &QComboBox::currentIndexChanged, &dlg, showKind);
    menuKind->setCurrentIndex(panelMenus ? std::clamp(panelMenus->shown, 0, 1) : 0);
    showKind(menuKind->currentIndex());
    auto* matchCase = new QCheckBox(QCoreApplication::translate("ShortcutsDialog", "Respecter la casse"));
    matchCase->setObjectName(QStringLiteral("menusMatchCase"));
    const auto find = [menuTree, panelTree, search, matchCase] {
        const Qt::CaseSensitivity cs = matchCase->isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive;
        const QStringList words = searchWords(search->text());
        for (QTreeWidget* t : {menuTree, panelTree})
            for (int k = 0; k < t->topLevelItemCount(); ++k) filterCommands(t->topLevelItem(k), {}, words, cs);
    };
    QObject::connect(search, &QLineEdit::textChanged, &dlg, find);
    QObject::connect(matchCase, &QCheckBox::toggled, &dlg, find);
    auto* searchRow = new QHBoxLayout;
    searchRow->addWidget(search, 1);
    searchRow->addWidget(matchCase);
    menusLayout->addLayout(searchRow);
    // Toutes les commandes et tous les sous-menus, des deux listes, redeviennent visibles ; les couleurs restent
    auto* showAll = new QPushButton(QCoreApplication::translate("ShortcutsDialog", "Afficher tous les éléments de menu"));
    showAll->setObjectName(QStringLiteral("menusShowAll"));
    QObject::connect(showAll, &QPushButton::clicked, &dlg, [&menuSets] {
        SetRows rows = menuSets.current();
        for (auto& [id, attributes] : rows) attributes.erase(QStringLiteral("visible"));
        menuSets.apply(rows);
        menuSets.refresh();
    });
    menusLayout->addWidget(showAll, 0, Qt::AlignLeft);
    menusLayout->addWidget(menuTrees, 1);
    auto* menusNote = new QLabel(QCoreApplication::translate("ShortcutsDialog", "Pour masquer une commande, décochez sa case Visibilité. Les commandes masquées réapparaissent par "
                                    "« Afficher tous les éléments de menu » au bas de leur menu."));
    menusNote->setWordWrap(true);
    menusLayout->addWidget(menusNote);
    auto* colorsNote = new QLabel(QCoreApplication::translate("ShortcutsDialog", "Pour ne plus montrer les couleurs des menus, décochez « Afficher les couleurs des menus » dans Préférences › Interface."));
    colorsNote->setObjectName(QStringLiteral("menuColorsNote"));
    colorsNote->setWordWrap(true);
    menusLayout->addWidget(colorsNote);
    tabs->setCurrentIndex(std::clamp(tab, 0, 1));

    auto* root = new QHBoxLayout(&dlg);
    root->addWidget(tabs, 1);
    root->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    keySets.refresh();
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    settle(true);
    QSettings().setValue(channelKey, legacyChannels->isChecked());
    menuSets.commit();
    keySets.commit();
    if (panelMenus) panelMenus->rows = std::move(panelRows), panelMenus->submenus = std::move(submenus);
    return entries;
}

QString menuSetsFolder()
{
    return kMenuSets.folder();
}

QString shortcutSetsFolder()
{
    return kShortcutSets.folder();
}

QString menuSetsDefaultsName()
{
    return QCoreApplication::translate("ShortcutsDialog", "Imagine par défaut");
}

bool writeSetFile(const QString& path, const QString& root, const SetRows& rows)
{
    // Une ligne <command> par commande changée, comme les fichiers .mnu et .kys de Photoshop, mais nommée par son
    // identifiant d'Imagine
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    QXmlStreamWriter x(&f);
    x.setAutoFormatting(true);
    x.writeStartDocument();
    x.writeStartElement(root);
    x.writeAttribute(QStringLiteral("version"), QStringLiteral("1"));
    for (const auto& [id, attributes] : rows) {
        x.writeEmptyElement(QStringLiteral("command"));
        x.writeAttribute(QStringLiteral("id"), id);
        for (const auto& [k, v] : attributes) x.writeAttribute(k, v);
    }
    x.writeEndElement();
    x.writeEndDocument();
    return f.commit();
}

std::optional<SetRows> readSetFile(const QString& path, const QString& root)
{
    QFile f(path);
    if (f.size() > (1 << 20) || !f.open(QIODevice::ReadOnly)) return std::nullopt; // un ensemble tient en peu d'octets
    QXmlStreamReader x(&f);
    SetRows rows;
    bool inRoot = false;
    while (x.readNextStartElement()) {
        if (!inRoot) {
            if (x.name() != root) return std::nullopt;
            inRoot = true;
            continue;
        }
        if (x.name() == QLatin1String("command"))
            if (const QString id = x.attributes().value(QStringLiteral("id")).toString(); !id.isEmpty())
                for (const QXmlStreamAttribute& a : x.attributes())
                    if (a.name() != QLatin1String("id")) rows[id][a.name().toString()] = a.value().toString();
        x.skipCurrentElement();
    }
    if (x.hasError() || !inRoot) return std::nullopt;
    return rows;
}

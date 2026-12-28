#include "toolbardialog.h"

#include "icons.h"
#include "core/toolbarpreset.h"
#include "startfolder.h"

#include <QCheckBox>
#include <QDir>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {

// Liste qui accepte les outils de l'autre liste et se remet en forme après chaque dépôt
class ToolTree : public QTreeWidget {
public:
    explicit ToolTree(std::function<void()> dropped) : dropped_(std::move(dropped))
    {
        setColumnCount(2); // l'outil, sa lettre
        setHeaderHidden(true);
        header()->setStretchLastSection(false);
        header()->setSectionResizeMode(0, QHeaderView::Stretch);
        header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        setEditTriggers(QAbstractItemView::NoEditTriggers);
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

QTreeWidgetItem* toolItem(Tool t, char key)
{
    auto* item = new QTreeWidgetItem({toolName(t), QString(QLatin1Char(key ? key : '-'))}); // « - » : outil sans lettre
    item->setIcon(0, icons::get(QLatin1String(toolInfo(t).icon)));
    item->setToolTip(1, ToolbarDialog::tr("Double-cliquez pour modifier la lettre"));
    item->setData(0, Qt::UserRole, static_cast<int>(t));
    item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled | Qt::ItemIsEditable);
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
    keysOff_ = new QCheckBox(tr("Désactiver les raccourcis des outils supplémentaires masqués"));
    keysOff_->setObjectName(QStringLiteral("toolbarExtrasKeysOff"));
    keysOff_->setToolTip(tr("Les outils supplémentaires ne répondent plus à leur touche"));
    main->addWidget(keysOff_);
    connect(keysOff_, &QCheckBox::clicked, this, [this](bool on) { ownKeysOff_ = on; });
    auto* show = new QHBoxLayout;
    show->addWidget(new QLabel(tr("Afficher :")));
    const std::pair<const char*, QString> toggles[] = {{"ellipsis", tr("Afficher les outils supplémentaires dans le dernier emplacement de la barre d'outils")},
                                                       {"fg-bg-colors", tr("Afficher les couleurs de premier plan et d'arrière-plan")},
                                                       {"circle-dot", tr("Afficher le mode Masque")},
                                                       {"app-window", tr("Afficher le mode d'affichage")}};
    for (size_t k = 0; k < show_.size(); ++k) {
        auto* b = show_[k] = new QToolButton;
        b->setObjectName(QStringLiteral("toolbarShow%1").arg(k));
        b->setIcon(icons::get(QLatin1String(toggles[k].first)));
        b->setToolTip(toggles[k].second);
        b->setAccessibleName(toggles[k].second);
        b->setCheckable(true);
        b->setChecked(true);
        connect(b, &QToolButton::clicked, this, [this] {
            setShown(shown());
            emit shownChanged(shown());
        });
        show->addWidget(b);
    }
    show->addStretch();
    main->addLayout(show);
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
    connect(savePreset, &QPushButton::clicked, this, [this] {
        const QString dir = QSettings().value(QStringLiteral("toolbar/presetDir")).toString();
        QString file = QFileDialog::getSaveFileName(this, tr("Enregistrer le paramètre prédéfini"), QDir(dir).filePath(tr("Barre d'outils") + QStringLiteral(".tbr")),
                                                    tr("Barre d'outils (*.tbr)"));
        if (file.isEmpty()) return;
        const QString chosen = file;
        if (!file.endsWith(QLatin1String(".tbr"), Qt::CaseInsensitive)) file += QStringLiteral(".tbr");
        if (!mayReplace(this, chosen, file)) return;
        QSettings().setValue(QStringLiteral("toolbar/presetDir"), QFileInfo(file).path());
        if (!this->savePreset(file)) QMessageBox::warning(this, windowTitle(), tr("Impossible d'enregistrer « %1 ».").arg(QFileInfo(file).fileName()));
    });
    connect(loadPreset, &QPushButton::clicked, this, [this] {
        const QString file = QFileDialog::getOpenFileName(this, tr("Charger le paramètre prédéfini"), QSettings().value(QStringLiteral("toolbar/presetDir")).toString(),
                                                          tr("Barre d'outils (*.tbr)"));
        if (file.isEmpty()) return;
        QSettings().setValue(QStringLiteral("toolbar/presetDir"), QFileInfo(file).path());
        if (!this->loadPreset(file)) QMessageBox::warning(this, windowTitle(), tr("Impossible de lire « %1 ».").arg(QFileInfo(file).fileName()));
    });
    for (const auto& group : toolGroups())
        for (Tool t : group) letters_[t] = toolKey(t);
    for (QTreeWidget* list : {bar_, extras_}) {
        connect(list, &QTreeWidget::itemDoubleClicked, list, [list](QTreeWidgetItem* item, int column) {
            if (column == 1) list->editItem(item, 1);
        });
        connect(list, &QTreeWidget::itemChanged, this, [this, list](QTreeWidgetItem* item, int column) {
            if (column != 1) return;
            const Tool t = static_cast<Tool>(item->data(0, Qt::UserRole).toInt());
            const QString text = item->text(1).trimmed();
            const QString error = text == QLatin1String("-") ? QString() : setLetter(t, text);
            const QSignalBlocker b(list);
            item->setText(1, QString(QLatin1Char(letters_[t] ? letters_[t] : '-')));
            if (!error.isEmpty()) QMessageBox::warning(this, windowTitle(), error);
        });
    }
    for (QPushButton* b : {done, cancel, restore, clear, savePreset, loadPreset}) buttons->addWidget(b);
    buttons->addStretch();
    row->addLayout(buttons);
    connect(done, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(restore, &QPushButton::clicked, this, [this] {
        setToolbarLayout(ToolbarLayout::defaults());
        emit shownChanged(shown());
    });
    connect(clear, &QPushButton::clicked, this, [this] {
        // Effacer les outils : tous dans les outils supplémentaires
        ToolbarLayout l = toolbarLayout();
        l.extrasKeysOff = ownKeysOff_;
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
        QTreeWidgetItem* top = toolItem(group.front(), letters_.at(group.front()));
        for (size_t i = 1; i < group.size(); ++i) top->addChild(toolItem(group[i], letters_.at(group[i])));
        bar_->addTopLevelItem(top);
        top->setExpanded(true);
    }
    for (Tool t : layout.extras) extras_->addTopLevelItem(toolItem(t, letters_.at(t)));
    ownKeysOff_ = layout.extrasKeysOff;
    setShown(layout.shown);
}

ToolbarLayout::Shown ToolbarDialog::shown() const
{
    return {show_[0]->isChecked(), show_[1]->isChecked(), show_[2]->isChecked(), show_[3]->isChecked()};
}

// Sans le bouton « … », les outils supplémentaires ne répondent plus à leur touche : la case est cochée et grisée
void ToolbarDialog::setShown(ToolbarLayout::Shown shown)
{
    const bool on[] = {shown.more, shown.colors, shown.quickMask, shown.screenMode};
    for (size_t k = 0; k < show_.size(); ++k) show_[k]->setChecked(on[k]);
    keysOff_->setEnabled(shown.more);
    keysOff_->setChecked(ownKeysOff_ || !shown.more);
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
    l.extrasKeysOff = keysOff_->isChecked();
    l.shown = shown();
    return l;
}

void ToolbarDialog::normalize()
{
    ToolbarLayout l = toolbarLayout();
    l.extrasKeysOff = ownKeysOff_;
    setToolbarLayout(l);
}

QString ToolbarDialog::setLetter(Tool tool, const QString& text)
{
    if (text.isEmpty()) {
        letters_[tool] = 0;
        return {};
    }
    const QChar c = text[0].toUpper();
    if (text.size() != 1 || c < QLatin1Char('A') || c > QLatin1Char('Z'))
        return tr("« %1 » n'est pas un raccourci valable. Seules les lettres de A à Z servent aux outils.").arg(text);
    const char key = c.toLatin1();
    const QString holder = taken.contains(key) ? taken.value(key) : fixedLetterCommand(key);
    if (!holder.isEmpty()) return tr("Le raccourci « %1 » est déjà utilisé par %2.").arg(c).arg(holder);
    letters_[tool] = key;
    return {};
}

bool ToolbarDialog::savePreset(const QString& file) const
{
    const ToolbarLayout l = toolbarLayout();
    const auto tool = [this](Tool t) {
        img::ToolbarPreset::Tool out;
        std::copy_n(toolFileKey(t), 4, out.key.begin());
        if (const char key = letters_.at(t)) out.letter = std::string(1, key);
        return out;
    };
    img::ToolbarPreset p;
    for (const auto& g : l.groups) {
        auto& group = p.toolbar.emplace_back();
        for (Tool t : g) group.push_back(tool(t));
    }
    for (Tool t : l.extras) p.extras.push_back({tool(t)});
    p.extrasKeysOff = l.extrasKeysOff;
    p.showMore = l.shown.more;
    p.showColors = l.shown.colors;
    p.showQuickMask = l.shown.quickMask;
    p.showScreenMode = l.shown.screenMode;
    const std::vector<uint8_t> bytes = img::encodeToolbarPreset(p);
    QSaveFile f(file);
    return f.open(QIODevice::WriteOnly) && f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<qint64>(bytes.size())) == static_cast<qint64>(bytes.size()) && f.commit();
}

bool ToolbarDialog::loadPreset(const QString& file)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly) || f.size() > static_cast<qint64>(img::kToolbarPresetMax)) return false;
    const QByteArray bytes = f.readAll();
    img::ToolbarPreset p;
    if (!img::decodeToolbarPreset(reinterpret_cast<const uint8_t*>(bytes.constData()), static_cast<size_t>(bytes.size()), p)) return false;
    // Un outil inconnu est passé, un outil répété garde sa première place ; un raccourci qui n'est pas une lettre laisse
    // la lettre de l'outil. Les outils que le fichier ne nomme pas vont dans les outils supplémentaires (PhotoCraft)
    ToolbarLayout l;
    l.extrasKeysOff = p.extrasKeysOff;
    l.shown = {p.showMore, p.showColors, p.showQuickMask, p.showScreenMode};
    std::map<Tool, bool> seen;
    const auto take = [&](const img::ToolbarPreset::Tool& entry, std::vector<Tool>& out) {
        const auto t = toolOfFileKey(std::string(entry.key.data(), 4));
        if (!t || seen[*t]) return;
        seen[*t] = true;
        out.push_back(*t);
        if (!entry.letter || entry.letter->empty()) letters_[*t] = 0;
        else if (const QChar c = QLatin1Char((*entry.letter)[0]); entry.letter->size() == 1 && c.toUpper() >= QLatin1Char('A') && c.toUpper() <= QLatin1Char('Z'))
            letters_[*t] = c.toUpper().toLatin1();
    };
    for (const auto& g : p.toolbar) {
        std::vector<Tool> group;
        for (const auto& t : g) take(t, group);
        if (!group.empty()) l.groups.push_back(std::move(group));
    }
    for (const auto& g : p.extras)
        for (const auto& t : g) take(t, l.extras);
    for (const auto& group : toolGroups())
        for (Tool t : group)
            if (!seen[t]) l.extras.push_back(t);
    setToolbarLayout(l);
    return true;
}

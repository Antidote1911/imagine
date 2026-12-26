#include "presetmanager.h"

#include "brushespanel.h"
#include "contourlibrary.h"
#include "icons.h"
#include "patternpicker.h"
#include "shapepicker.h"
#include "toolpresets.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QShortcut>
#include <QToolButton>

#include <algorithm>
#include <QVBoxLayout>

PresetManagerDialog::PresetManagerDialog(QWidget* parent) : QDialog(parent)
{
    setWindowTitle(tr("Gestionnaire des paramètres prédéfinis"));
    setObjectName(QStringLiteral("presetManager"));
    auto* v = new QVBoxLayout(this);
    auto* form = new QFormLayout;
    kind_ = new QComboBox;
    kind_->setObjectName(QStringLiteral("presetKind"));
    kind_->addItems({tr("Formes"), tr("Formes personnalisées"), tr("Motifs"), tr("Contours"), tr("Outils")}); // Contours et Outils : PhotoCraft #26023
    for (int i = 0; i < kind_->count(); ++i)
        connect(new QShortcut(QKeySequence(Qt::CTRL | static_cast<Qt::Key>(Qt::Key_1 + i)), this), &QShortcut::activated, this, [this, i] { kind_->setCurrentIndex(i); });
    form->addRow(tr("Type de paramètre prédéfini :"), kind_);
    v->addLayout(form);

    list_ = new QListWidget;
    list_->setObjectName(QStringLiteral("presetList"));
    list_->setIconSize(QSize(32, 32));
    list_->setMinimumSize(320, 360);
    list_->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    list_->setContextMenuPolicy(Qt::CustomContextMenu);
    v->addWidget(list_, 1);

    // Corbeille sous la liste, comme le pied des listes de paramètres prédéfinis de PhotoCraft
    auto* foot = new QHBoxLayout;
    foot->addStretch();
    auto* trash = new QToolButton;
    trash->setObjectName(QStringLiteral("presetDelete"));
    trash->setIcon(icons::get(QStringLiteral("trash-2")));
    trash->setToolTip(tr("Supprimer"));
    trash->setAutoRaise(true);
    foot->addWidget(trash);
    v->addLayout(foot);

    auto* buttons = new QDialogButtonBox;
    load_ = buttons->addButton(tr("Charger…"), QDialogButtonBox::ActionRole);
    connect(load_, &QPushButton::clicked, this, [this] {
        if (kind() == Brushes && BrushLibrary::instance().askImport(this)) reload();
        if (kind() == Patterns && PatternLibrary::instance().askImport(this)) reload();
        if (kind() == Contours && ContourLibrary::instance().askImport(this)) reload();
    });
    QPushButton* done = buttons->addButton(tr("Terminé"), QDialogButtonBox::AcceptRole);
    done->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    v->addWidget(buttons);

    connect(kind_, &QComboBox::currentIndexChanged, this, [this] { reload(); });
    connect(trash, &QToolButton::clicked, this, [this] {
        if (list_->currentRow() >= 0) removeAt(list_->currentRow());
    });
    connect(list_, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        if (filling_) return;
        const int row = list_->row(item);
        const QString text = item->text();
        // Après la saisie (la liste est refaite) ; un nom refusé (vide, ou forme déjà nommée ainsi) revient à l'ancien
        QMetaObject::invokeMethod(this, [this, row, text] { renameAt(row, text); }, Qt::QueuedConnection);
    });
    connect(list_, &QWidget::customContextMenuRequested, this, [this](const QPoint& at) {
        QListWidgetItem* item = list_->itemAt(at);
        if (!item || !(item->flags() & Qt::ItemIsEditable)) return;
        list_->setCurrentItem(item);
        QMenu menu(this);
        menu.addAction(tr("Renommer…"), this, [this, item] { list_->editItem(item); });
        menu.addAction(tr("Supprimer"), this, [this, item] { removeAt(list_->row(item)); });
        menu.exec(list_->viewport()->mapToGlobal(at));
    });
    list_->installEventFilter(this);
    reload();
}

bool PresetManagerDialog::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == list_ && event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent*>(event)->key();
        if ((key == Qt::Key_Delete || key == Qt::Key_Backspace) && list_->currentRow() >= 0) {
            removeAt(list_->currentRow());
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}

PresetManagerDialog::Kind PresetManagerDialog::kind() const { return static_cast<Kind>(kind_->currentIndex()); }

void PresetManagerDialog::setKind(Kind kind) { kind_->setCurrentIndex(static_cast<int>(kind)); }

void PresetManagerDialog::reload()
{
    const int row = list_->currentRow();
    filling_ = true;
    list_->clear();
    const QSize icon = list_->iconSize();
    const auto addItem = [&](const QString& name, const QIcon& ic) {
        auto* item = new QListWidgetItem(ic, name, list_);
        item->setFlags(item->flags() | Qt::ItemIsEditable);
    };
    switch (kind()) {
    case Brushes: {
        const BrushLibrary& lib = BrushLibrary::instance();
        for (int i = 0; i < lib.count(); ++i)
            addItem(QString::fromStdString(lib.at(i)->name), QIcon(brushPresetThumbnail(lib.at(i)->brush, icon.width(), icon.height())));
        break;
    }
    case CustomShapes:
        for (const img::ShapeGroup& g : ShapeLibrary::instance().groups())
            for (const img::ShapePreset& s : g.items) addItem(QString::fromStdString(s.name), shapeIcon(s.path, icon));
        break;
    case Patterns:
        for (const img::PatternGroup& g : PatternLibrary::instance().groups())
            for (const img::Pattern& p : g.items) addItem(QString::fromStdString(p.name), patternIcon(p, icon));
        break;
    case Contours: {
        // Les contours standard ne se renomment pas et ne se suppriment pas
        const size_t standard = img::builtinContours().size();
        const std::vector<img::FxContour> contours = ContourLibrary::instance().all();
        for (size_t i = 0; i < contours.size(); ++i) {
            addItem(QString::fromStdString(contours[i].name), contourIcon(contours[i]));
            if (i < standard) list_->item(list_->count() - 1)->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        }
        break;
    }
    case Tools:
        for (const ToolPreset& p : ToolPresetLibrary::instance().presets()) addItem(p.name, icons::get(QLatin1String(toolInfo(p.tool).icon)));
        break;
    }
    if (list_->count() == 0) {
        auto* empty = new QListWidgetItem(tr("Aucun paramètre prédéfini de ce type."), list_);
        empty->setFlags(Qt::NoItemFlags);
    } else list_->setCurrentRow(std::clamp(row, 0, list_->count() - 1));
    load_->setVisible(kind() != CustomShapes && kind() != Tools);
    load_->setObjectName(kind() == Contours ? QStringLiteral("presetLoadContours") : kind() == Patterns ? QStringLiteral("presetLoadPatterns") : QStringLiteral("presetLoadBrushes"));
    load_->setToolTip(kind() == Contours ? tr("Importer des contours (.shc)") : kind() == Patterns ? tr("Importer des motifs (.pat)") : tr("Importer des formes (.abr)"));
    filling_ = false;
}

bool PresetManagerDialog::renameAt(int index, const QString& name)
{
    bool ok = !name.trimmed().isEmpty();
    switch (kind()) {
    case Brushes: ok = BrushLibrary::instance().rename(index, name); break;
    case CustomShapes:
        if (ok) ShapeLibrary::instance().rename(index, name);
        break;
    case Patterns:
        if (ok) PatternLibrary::instance().rename(index, name);
        break;
    case Contours: ok = ContourLibrary::instance().rename(index - static_cast<int>(img::builtinContours().size()), name); break;
    case Tools:
        if (ok) ToolPresetLibrary::instance().rename(index, name);
        break;
    }
    reload();
    return ok;
}

void PresetManagerDialog::removeAt(int index)
{
    switch (kind()) {
    case Brushes: BrushLibrary::instance().remove(index); break;
    case CustomShapes: ShapeLibrary::instance().remove(index); break;
    case Patterns: PatternLibrary::instance().remove(index); break;
    case Contours: ContourLibrary::instance().remove(index - static_cast<int>(img::builtinContours().size())); break;
    case Tools: ToolPresetLibrary::instance().remove(index); break;
    }
    reload();
}

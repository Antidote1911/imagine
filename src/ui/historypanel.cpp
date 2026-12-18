#include "historypanel.h"

#include "icons.h"
#include "session.h"

#include <QApplication>
#include <QBoxLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <QToolButton>

namespace {

enum Role { KindRole = Qt::UserRole, IndexRole };
enum Kind { SnapshotKind, StateKind };
constexpr int kSourceWidth = 24; // colonne de la source, à gauche de chaque ligne

QToolButton* button(const char* icon, const QString& tip, const char* name)
{
    auto* b = new QToolButton;
    b->setIcon(icons::get(QLatin1String(icon)));
    b->setIconSize({16, 16});
    b->setToolTip(tip);
    b->setAutoRaise(true);
    b->setObjectName(QLatin1String(name));
    return b;
}

// Icône de la colonne source : la forme d'historique sur la ligne source, un emplacement vide ailleurs
QIcon sourceIcon(bool on)
{
    if (on) return icons::get(QStringLiteral("brush"));
    QPixmap empty(16, 16);
    empty.fill(Qt::transparent);
    return QIcon(empty);
}

} // namespace

HistoryPanel::HistoryPanel(QWidget* parent) : QWidget(parent)
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(6, 6, 6, 6);
    list_ = new QListWidget;
    list_->setObjectName(QStringLiteral("historyList"));
    list_->setIconSize({16, 16});
    list_->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed); // nom d'un instantané
    list_->viewport()->installEventFilter(this);
    root->addWidget(list_);
    connect(list_, &QListWidget::currentRowChanged, this, [this](int row) { rowClicked(row); });
    // Double-clic sur le nom d'un instantané : il est renommé
    connect(list_, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        if (!session_ || item->data(KindRole).toInt() != SnapshotKind) return;
        const int i = item->data(IndexRole).toInt();
        if (!session_->renameSnapshot(i, item->text())) rebuild(); // nom vide : l'ancien revient
    });
    // Clic droit : le menu de Photoshop
    list_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(list_, &QWidget::customContextMenuRequested, this, [this](QPoint pos) {
        if (!session_) return;
        QMenu menu;
        fillMenu(menu, list_->indexAt(pos).row());
        if (contextChoice_ >= 0) { // tests : sans ouvrir le menu
            QAction* a = menu.actions().value(contextChoice_);
            contextChoice_ = -1;
            if (a && a->isEnabled()) a->trigger();
            return;
        }
        menu.exec(list_->viewport()->mapToGlobal(pos));
    });
    // Boutons du bas, dans l'ordre de Photoshop
    auto* foot = new QHBoxLayout;
    foot->setContentsMargins(6, 2, 6, 4);
    foot->addStretch();
    newDocument_ = button("file-plus", tr("Créer un document à partir d'un état de l'historique"), "historyNewDocument");
    newSnapshot_ = button("camera", tr("Créer un instantané"), "historyNewSnapshot");
    delete_ = button("trash-2", tr("Supprimer l'état actuel"), "historyDelete");
    for (QToolButton* b : {newDocument_, newSnapshot_, delete_}) foot->addWidget(b);
    root->addLayout(foot);
    connect(newDocument_, &QToolButton::clicked, this, [this] {
        if (session_) emit copyRequested(-1, false);
    });
    // Alt + clic ouvre la boîte « Nouvel instantané », comme un clic simple avec l'option de l'historique
    connect(newSnapshot_, &QToolButton::clicked, this, [this] { newSnapshotClicked(QApplication::keyboardModifiers() & Qt::AltModifier); });
    connect(delete_, &QToolButton::clicked, this, [this] { deleteClicked(); });
}

int HistoryPanel::stateRow(int i) const
{
    return (session_ ? session_->history().snapshotCount() : 0) + i;
}

bool HistoryPanel::isSnapshotRow(int row) const
{
    const QListWidgetItem* item = list_->item(row);
    return item && item->data(KindRole).toInt() == SnapshotKind;
}

int HistoryPanel::indexOfRow(int row) const
{
    const QListWidgetItem* item = list_->item(row);
    return item ? item->data(IndexRole).toInt() : -1;
}

int HistoryPanel::selectedSnapshot() const
{
    if (!session_ || !picked_.on) return -1;
    const img::History& h = session_->history();
    if (h.count() != picked_.count || h.stateId(h.index()) != picked_.state) return -1;
    for (int i = 0; i < h.snapshotCount(); ++i)
        if (h.snapshotId(i) == picked_.snapshot) return i;
    return -1;
}

void HistoryPanel::rowClicked(int row)
{
    if (!session_ || row < 0) return;
    const int i = indexOfRow(row);
    if (isSnapshotRow(row)) {
        // Le document revient à l'instantané en un nouvel état nommé d'après lui ; la ligne reste choisie
        const uint64_t id = session_->history().snapshotId(i);
        if (!session_->selectSnapshot(i)) {
            rebuild();
            return;
        }
        const img::History& h = session_->history();
        picked_ = {id, h.stateId(h.index()), h.count(), true};
        return;
    }
    if (i == session_->history().index()) { // l'état actuel : seulement le choisir
        picked_.on = false;
        rebuild();
        return;
    }
    picked_.on = false;
    session_->jumpTo(i);
}

void HistoryPanel::setSourceAt(int row)
{
    if (!session_ || row < 0) return;
    if (isSnapshotRow(row)) session_->setHistorySourceSnapshot(indexOfRow(row));
    else session_->setHistorySource(indexOfRow(row));
}

bool HistoryPanel::eventFilter(QObject* watched, QEvent* event)
{
    // Clic dans la colonne de gauche : la ligne devient la source, sans changer d'état
    if (watched == list_->viewport() && (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick)) {
        const auto* e = static_cast<QMouseEvent*>(event);
        const QPoint at = e->position().toPoint();
        const QModelIndex index = list_->indexAt(at);
        if (e->button() == Qt::LeftButton && index.isValid() && at.x() - list_->visualRect(index).left() < kSourceWidth) {
            if (event->type() == QEvent::MouseButtonPress) setSourceAt(index.row());
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void HistoryPanel::newSnapshotClicked(bool alt)
{
    if (!session_) return;
    if (alt || Session::historyOption(Session::HistoryOption::NewSnapshotDialog)) newSnapshotDialog();
    else session_->newSnapshot({});
}

void HistoryPanel::deleteClicked()
{
    if (!session_) return;
    // Un instantané choisi part ; sinon l'état actuel (jamais le plus ancien) et ceux qui le suivent
    if (const int snap = selectedSnapshot(); snap >= 0) {
        picked_.on = false;
        session_->deleteSnapshot(snap);
        return;
    }
    session_->deleteHistoryFrom(session_->history().index());
}

int HistoryPanel::chooseState(int initial)
{
    if (!session_) return -1;
    const auto& h = session_->history();
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Ouvrir une copie non enregistrée de l'historique"));
    auto* form = new QFormLayout(&dlg);
    auto* state = new QComboBox;
    state->setObjectName(QStringLiteral("historyState"));
    for (int i = 0; i < h.count(); ++i) {
        const QString label = i == h.index() ? tr("%1. %2 (actuel)") : tr("%1. %2");
        state->addItem(label.arg(i + 1).arg(QString::fromStdString(h.label(i))), QVariant::fromValue(h.stateId(i)));
    }
    state->setCurrentIndex(initial < 0 ? h.index() : initial);
    form->addRow(tr("État de l'historique :"), state);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Ouvrir la copie"));
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    // Un changement de l'historique pendant la boîte peut avoir remplacé la ligne proposée.
    const QPointer<Session> source = session_;
    connect(source, &Session::historyChanged, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted || !source || source != session_) return -1;
    const int i = state->currentIndex();
    return i >= 0 && i < h.count() && h.stateId(i) == state->currentData().toULongLong() ? i : -1;
}

bool HistoryPanel::newSnapshotDialog()
{
    if (!session_) return false;
    QDialog dlg(this);
    dlg.setObjectName(QStringLiteral("newSnapshotDialog"));
    dlg.setWindowTitle(tr("Nouvel instantané"));
    auto* form = new QFormLayout(&dlg);
    auto* name = new QLineEdit(session_->nextSnapshotName());
    name->setObjectName(QStringLiteral("snapshotName"));
    auto* from = new QComboBox;
    from->setObjectName(QStringLiteral("snapshotFrom"));
    from->addItem(tr("Document entier"), int(img::History::SnapshotFrom::Document));
    from->addItem(tr("Calques fusionnés"), int(img::History::SnapshotFrom::MergedLayers));
    from->addItem(tr("Calque actif"), int(img::History::SnapshotFrom::ActiveLayer));
    if (auto* model = qobject_cast<QStandardItemModel*>(from->model()); model && !session_->doc().activeLayer()) model->item(2)->setEnabled(false);
    form->addRow(tr("Nom :"), name);
    form->addRow(tr("De :"), from);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted || !session_) return false;
    return session_->newSnapshot(name->text(), static_cast<img::History::SnapshotFrom>(from->currentData().toInt())) >= 0;
}

bool HistoryPanel::historyOptionsDialog()
{
    using O = Session::HistoryOption;
    QDialog dlg(this);
    dlg.setObjectName(QStringLiteral("historyOptionsDialog"));
    dlg.setWindowTitle(tr("Options d'historique"));
    auto* root = new QVBoxLayout(&dlg);
    const std::pair<O, QString> rows[] = {
        {O::FirstSnapshot, tr("Créer automatiquement le premier instantané")},
        {O::SnapshotOnSave, tr("Créer automatiquement un nouvel instantané lors de l'enregistrement")},
        {O::NonLinear, tr("Autoriser l'historique non linéaire")},
        {O::NewSnapshotDialog, tr("Afficher la boîte de dialogue Nouvel instantané par défaut")},
        {O::VisibilityUndoable, tr("Rendre les modifications de visibilité des calques annulables")},
    };
    std::vector<std::pair<O, QCheckBox*>> boxes;
    for (const auto& [o, text] : rows) {
        auto* box = new QCheckBox(text);
        box->setChecked(Session::historyOption(o));
        // Pas encore faits : l'historique non linéaire, et la visibilité des calques toujours annulable
        box->setEnabled(o != O::NonLinear && o != O::VisibilityUndoable);
        root->addWidget(box);
        boxes.emplace_back(o, box);
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    root->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return false;
    for (const auto& [o, box] : boxes)
        if (box->isEnabled()) Session::setHistoryOption(o, box->isChecked());
    return true;
}

void HistoryPanel::fillPanelMenu(QMenu& menu)
{
    // Menu du panneau, ordre de Photoshop (PhotoCraft history_menu_ui.rs)
    if (session_) {
        const img::History& h = session_->history();
        menu.addAction(tr("Avancer d'un pas"), this, [this] { session_->redo(); })->setEnabled(h.canRedo());
        menu.addAction(tr("Reculer d'un pas"), this, [this] { session_->undo(); })->setEnabled(h.index() > 0);
        menu.addSeparator();
        menu.addAction(tr("Nouvel instantané…"), this, [this] { newSnapshotDialog(); });
        // Un instantané choisi part ; sinon l'état actuel
        menu.addAction(tr("Supprimer"), this, [this] { deleteClicked(); })->setEnabled(selectedSnapshot() >= 0 || h.index() > 0);
        menu.addAction(tr("Effacer l'historique"), this, [this] { session_->purgeHistory(true); })->setEnabled(h.count() > 1);
        menu.addAction(tr("Nouveau document"), this, [this] { emit copyRequested(-1, false); });
        menu.addSeparator();
    }
    menu.addAction(tr("Options d'historique…"), this, [this] { historyOptionsDialog(); });
}

void HistoryPanel::fillMenu(QMenu& menu, int row)
{
    const img::History& h = session_->history();
    const bool snapshot = isSnapshotRow(row);
    menu.addAction(tr("Avancer d'un pas"), this, [this] { session_->redo(); })->setEnabled(h.canRedo());
    menu.addAction(tr("Reculer d'un pas"), this, [this] { session_->undo(); })->setEnabled(h.index() > 0);
    menu.addSeparator();
    menu.addAction(tr("Nouveau document"), this, [this, row, snapshot] { emit copyRequested(indexOfRow(row), snapshot); });
    menu.addAction(tr("Nouvel instantané…"), this, [this] { newSnapshotDialog(); });
    // Sur un instantané : il part ; sur un état : lui et ceux qui le suivent (jamais le plus ancien)
    const int index = indexOfRow(row);
    menu.addAction(tr("Supprimer"), this, [this, snapshot, index] {
            if (snapshot) session_->deleteSnapshot(index);
            else session_->deleteHistoryFrom(index);
        })->setEnabled(snapshot || index > 0);
    menu.addAction(tr("Effacer l'historique"), this, [this] { session_->purgeHistory(true); })->setEnabled(h.count() > 1);
}

void HistoryPanel::setSession(Session* session)
{
    if (session_ == session) return;
    if (session_) disconnect(session_, nullptr, this, nullptr);
    session_ = session;
    picked_.on = false;
    if (session_) connect(session_, &Session::historyChanged, this, &HistoryPanel::rebuild, Qt::QueuedConnection); // jamais pendant un signal de la liste
    rebuild();
}

void HistoryPanel::rebuild()
{
    const QSignalBlocker block(list_);
    list_->clear();
    const bool on = session_;
    newDocument_->setEnabled(on);
    newSnapshot_->setEnabled(on);
    if (!session_) {
        delete_->setEnabled(false);
        return;
    }
    const img::History& h = session_->history();
    const int sourceSnapshot = h.sourceSnapshotIndex(), sourceState = h.sourceStateIndex();
    const QColor dim = palette().color(QPalette::Disabled, QPalette::Text);
    for (int i = 0; i < h.snapshotCount(); ++i) {
        auto* item = new QListWidgetItem(sourceIcon(i == sourceSnapshot), QString::fromStdString(h.snapshotName(i)), list_);
        item->setData(KindRole, SnapshotKind);
        item->setData(IndexRole, i);
        item->setFlags(item->flags() | Qt::ItemIsEditable);
        item->setToolTip(h.isOpenSnapshot(i) ? tr("Instantané d'ouverture") : QString());
    }
    for (int i = 0; i < h.count(); ++i) {
        auto* item = new QListWidgetItem(sourceIcon(i == sourceState), QString::fromStdString(h.label(i)), list_);
        item->setData(KindRole, StateKind);
        item->setData(IndexRole, i);
        if (i > h.index()) item->setForeground(dim); // états rétablissables
        if (h.isKeptSource(i)) { // gardé parce qu'il est la source (#12844) : en italique
            QFont f = item->font();
            f.setItalic(true);
            item->setFont(f);
        }
    }
    const int snap = selectedSnapshot();
    if (snap < 0) picked_.on = false;
    list_->setCurrentRow(snap >= 0 ? snapshotRow(snap) : stateRow(h.index()));
    list_->scrollToItem(list_->currentItem());
    delete_->setEnabled(snap >= 0 || h.index() > 0);
}

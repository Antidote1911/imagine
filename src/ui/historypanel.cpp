#include "historypanel.h"

#include "actionrecorder.h"

#include "i18n.h"
#include "icons.h"
#include "imageio.h"
#include "samerows.h"
#include "session.h"

#include "core/colormanage.h"
#include <QApplication>
#include <QBoxLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLocale>
#include <QMessageBox>
#include <QSpinBox>
#include <QPromise>
#include <QStyledItemDelegate>
#include <QThreadPool>

#include <algorithm>
#include <memory>
#include <utility>
#include <QLineEdit>
#include <QListWidget>
#include <optional>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <QToolButton>

namespace {

enum Role { KindRole = Qt::UserRole, IndexRole, IdRole, PreviewRole, RatioRole };
enum Kind { SnapshotKind, StateKind, BranchKind }; // une branche : IndexRole est son rang, −1 pour la courante
constexpr int kSourceWidth = 24; // colonne de la source, à gauche de chaque ligne

constexpr int kThumbSide = 32; // largeur en points du panneau de PhotoCraft
constexpr QSize kSnapshotIcon(kSourceWidth + kThumbSide, kThumbSide);
constexpr QSize kStateIcon(kSourceWidth + 16, 16); // la source, puis l'icône de l'étape

class HistoryDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override
    {
        QStyledItemDelegate::initStyleOption(option, index);
        if (index.data(KindRole).toInt() == SnapshotKind) option->decorationSize = kSnapshotIcon;
        else if (index.data(KindRole).toInt() == StateKind) option->decorationSize = kStateIcon;
    }
};

// La colonne source garde sa largeur et sa zone de clic, même à côté d'une vignette.
QIcon snapshotIcon(bool source, const QImage& image, qreal ratio)
{
    QPixmap pixmap(kSnapshotIcon * ratio);
    pixmap.setDevicePixelRatio(ratio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    if (source) icons::get(QStringLiteral("brush")).paint(&painter, QRect(0, 8, 16, 16));
    if (!image.isNull()) {
        const QSize size = image.size().scaled(kThumbSide, kThumbSide, Qt::KeepAspectRatio).expandedTo({1, 1});
        const QRect rect(kSourceWidth + (kThumbSide - size.width()) / 2, (kThumbSide - size.height()) / 2, size.width(), size.height());
        painter.save();
        painter.setClipRect(rect);
        for (int y = 0; y < rect.height(); y += 4)
            for (int x = 0; x < rect.width(); x += 4)
                painter.fillRect(rect.x() + x, rect.y() + y, 4, 4, (x + y) % 8 ? QColor(195, 195, 195) : Qt::white);
        painter.drawImage(rect, image);
        painter.restore();
        painter.setPen(QColor(0, 0, 0, 135));
        painter.drawRect(rect.adjusted(0, 0, -1, -1));
    }
    painter.end();
    QIcon result(pixmap);
    result.addPixmap(pixmap, QIcon::Selected); // ne pas teinter les couleurs de l'instantané sélectionné
    return result;
}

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

// L'icône d'une étape, d'après son nom
QString stepIcon(const QString& step)
{
    // Dans une autre langue que le français et l'anglais, le nom anglais du catalogue (PhotoCraft step_icon)
    const QString english = i18n::englishOf(step);
    const QString& label = english.isEmpty() ? step : english;
    const auto has = [&label](std::initializer_list<const char*> words) {
        return std::ranges::any_of(words, [&label](const char* w) { return label.contains(QString::fromUtf8(w), Qt::CaseInsensitive); });
    };
    if (has({"Pinceau", "Gomme", "Forme d'historique", "Brush", "Eraser"})) return QStringLiteral("brush");
    if (has({"Calque", "Opacité", "Layer", "Opacity"})) return QStringLiteral("layers");
    if (has({"Sélection", "Désélection", "Lasso", "Contour progressif", "Select", "Marquee", "Feather"})) return QStringLiteral("square-dashed");
    if (has({"Remplir", "Remplissage", "Pot de peinture", "Fill", "Paint Bucket"})) return QStringLiteral("paint-bucket");
    if (step == QCoreApplication::translate("MainWindow", "Ouvrir") || step == QCoreApplication::translate("MainWindow", "Nouveau")) return QStringLiteral("image");
    return QStringLiteral("sliders-horizontal");
}

QIcon stateIcon(bool source, const QString& name, qreal ratio)
{
    QPixmap pixmap(kStateIcon * ratio);
    pixmap.setDevicePixelRatio(ratio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    if (source) icons::get(QStringLiteral("brush")).paint(&painter, QRect(0, 0, 16, 16));
    icons::get(name).paint(&painter, QRect(kSourceWidth, 0, 16, 16));
    painter.end();
    return QIcon(pixmap);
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

// Les touches de toute l'application, le temps que le pointeur est sur la liste
class HistoryPanel::HoverKeys final : public QObject {
public:
    explicit HoverKeys(std::function<bool(QEvent*)> key) : key_(std::move(key)) { qApp->installEventFilter(this); }

protected:
    bool eventFilter(QObject*, QEvent* e) override { return key_(e); }

private:
    std::function<bool(QEvent*)> key_;
};

HistoryPanel::~HistoryPanel() = default;

HistoryPanel::HistoryPanel(QWidget* parent) : QWidget(parent)
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(6, 6, 6, 6);
    list_ = new QListWidget;
    list_->setObjectName(QStringLiteral("historyList"));
    list_->setIconSize({16, 16});
    list_->setItemDelegate(new HistoryDelegate(list_));
    list_->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed); // nom d'un instantané
    list_->viewport()->installEventFilter(this);
    list_->installEventFilter(this);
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

int HistoryPanel::branchRow(int i) const
{
    for (int row = 0; row < list_->count(); ++row)
        if (isBranchRow(row) && indexOfRow(row) == i) return row;
    return -1;
}

bool HistoryPanel::isSnapshotRow(int row) const
{
    const QListWidgetItem* item = list_->item(row);
    return item && item->data(KindRole).toInt() == SnapshotKind;
}

bool HistoryPanel::isBranchRow(int row) const
{
    const QListWidgetItem* item = list_->item(row);
    return item && item->data(KindRole).toInt() == BranchKind;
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
    if (held && held()) return rebuild();
    const int i = indexOfRow(row);
    if (isBranchRow(row)) {
        picked_.on = false;
        if (i < 0 || !session_->switchBranch(i)) rebuild(); // la courante : la ligne de l'état redevient choisie
        return;
    }
    if (isSnapshotRow(row)) {
        // Le document revient à l'instantané en un nouvel état nommé d'après lui ; la ligne reste choisie
        const uint64_t id = session_->history().snapshotId(i);
        if (!session_->selectSnapshot(i)) {
            rebuild();
            return;
        }
        const img::History& h = session_->history();
        recorder::add({.kind = recorder::Kind::SelectSnapshot, .text = h.snapshotName(i)});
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

// Suppr ou Retour arrière, le pointeur sur la liste ou la liste atteinte par Tab : la ligne choisie part, comme avec la corbeille
// (PhotoCraft, clavier des listes). Ailleurs, et pendant une saisie, la touche garde son rôle
bool HistoryPanel::deleteKey(QEvent* event)
{
    if (event->type() != QEvent::ShortcutOverride && event->type() != QEvent::KeyPress) return false;
    auto* e = static_cast<QKeyEvent*>(event);
    if ((e->key() != Qt::Key_Delete && e->key() != Qt::Key_Backspace) || (e->modifiers() & ~Qt::KeypadModifier)) return false;
    const QWidget* focus = QApplication::focusWidget();
    if (!session_ || QApplication::activePopupWidget() || QApplication::activeModalWidget() || !(hoverKeys_ || (tabbed_ && focus == list_))) return false;
    if (focus && focus != list_ && focus->testAttribute(Qt::WA_InputMethodEnabled)) return false; // une saisie de texte
    e->accept();
    if (event->type() == QEvent::KeyPress && !e->isAutoRepeat()) deleteRow(list_->currentRow());
    return true;
}

bool HistoryPanel::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == list_ && event->type() == QEvent::FocusIn) {
        const auto reason = static_cast<QFocusEvent*>(event)->reason();
        tabbed_ = reason == Qt::TabFocusReason || reason == Qt::BacktabFocusReason;
    }
    if (watched == list_->viewport()) {
        if (event->type() == QEvent::Enter && !hoverKeys_) hoverKeys_.reset(new HoverKeys([this](QEvent* e) { return deleteKey(e); }));
        else if (event->type() == QEvent::Leave || event->type() == QEvent::Hide) hoverKeys_.reset();
    }
    if (watched == list_ && deleteKey(event)) return true;
    if (watched == list_->viewport() && event->type() == QEvent::Paint) requestThumbnail();
    // Clic dans la colonne de gauche : la ligne devient la source, sans changer d'état
    if (watched == list_->viewport() && (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick)) {
        const auto* e = static_cast<QMouseEvent*>(event);
        // Le menu vise la ligne sous le pointeur sans l'activer (notamment une étape rétablissable).
        if (e->button() == Qt::RightButton) return true;
        const QPoint at = e->position().toPoint();
        const QModelIndex index = list_->indexAt(at);
        if (e->button() == Qt::LeftButton && index.isValid() && !isBranchRow(index.row()) && at.x() - list_->visualRect(index).left() < kSourceWidth) {
            if (event->type() == QEvent::MouseButtonPress) setSourceAt(index.row());
            return true;
        }
        // Un appui attend de savoir s'il glisse : la ligne se choisit au relâchement (PhotoCraft #5324)
        if (!passing_ && e->button() == Qt::LeftButton && event->type() == QEvent::MouseButtonPress && canDelete(index.row())) {
            pressed_ = index;
            pressedAt_ = at;
            if (std::exchange(dragging_, false)) list_->viewport()->unsetCursor(); // la liste s'est refaite pendant un glisser
            return true;
        }
    }
    if (watched == list_->viewport() && pressed_.isValid() && !passing_) {
        if (event->type() == QEvent::MouseMove) {
            if (!dragging_ && (static_cast<QMouseEvent*>(event)->position().toPoint() - pressedAt_).manhattanLength() >= QApplication::startDragDistance()) {
                dragging_ = true;
                list_->viewport()->setCursor(Qt::ClosedHandCursor);
            }
            return true;
        }
        if (event->type() == QEvent::MouseButtonRelease) {
            const auto* e = static_cast<QMouseEvent*>(event);
            const int row = pressed_.row();
            pressed_ = QPersistentModelIndex();
            if (std::exchange(dragging_, false)) {
                list_->viewport()->unsetCursor();
                const QPoint on = delete_->mapFromGlobal(list_->viewport()->mapToGlobal(e->position().toPoint()));
                if (delete_->isVisible() && delete_->rect().contains(on)) deleteRow(row);
                return true;
            }
            passing_ = true;
            QMouseEvent press(QEvent::MouseButtonPress, pressedAt_, list_->viewport()->mapToGlobal(pressedAt_), Qt::LeftButton, Qt::LeftButton, e->modifiers());
            QApplication::sendEvent(list_->viewport(), &press);
            passing_ = false;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void HistoryPanel::newSnapshotClicked(bool alt)
{
    if (!session_ || (held && held())) return;
    if (alt || Session::historyOption(Session::HistoryOption::NewSnapshotDialog)) newSnapshotDialog();
    else if (session_->newSnapshot({}) >= 0) recorder::add({.kind = recorder::Kind::Snapshot});
}

void HistoryPanel::deleteSnapshot(int i)
{
    if (session_->isTransforming()) return;
    const std::string name = session_->history().snapshotName(i);
    if (session_->deleteSnapshot(i)) recorder::add({.kind = recorder::Kind::DeleteSnapshot, .text = name});
}

void HistoryPanel::purge()
{
    if (held && held()) return;
    if (session_->purgeHistory(true)) recorder::add({.kind = recorder::Kind::ClearHistory});
}

void HistoryPanel::deleteClicked()
{
    if (!session_) return;
    // Un instantané choisi part, sinon l'état actuel (jamais le plus ancien).
    if (const int snap = selectedSnapshot(); snap >= 0) {
        picked_.on = false;
        deleteSnapshot(snap);
        return;
    }
    if (held && held()) return;
    if (session_->deleteHistoryFrom(session_->history().index())) recorder::add({.kind = recorder::Kind::DeleteState});
}

bool HistoryPanel::canDelete(int row) const
{
    return session_ && !isBranchRow(row) && (isSnapshotRow(row) || (indexOfRow(row) >= 0 && session_->history().canDrop(indexOfRow(row))));
}

void HistoryPanel::deleteRow(int row)
{
    if (!canDelete(row)) return;
    const int index = indexOfRow(row);
    if (isSnapshotRow(row)) return deleteSnapshot(index);
    if (held && held()) return;
    const double offset = index - session_->history().index();
    if (session_->deleteHistoryFrom(index)) recorder::add({.kind = recorder::Kind::DeleteState, .v = {offset}});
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
    if (session_->newSnapshot(name->text(), static_cast<img::History::SnapshotFrom>(from->currentData().toInt())) < 0) return false;
    recorder::add({.kind = recorder::Kind::Snapshot, .v = {from->currentData().toDouble()}, .text = name->text().toStdString()});
    return true;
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
        root->addWidget(box);
        boxes.emplace_back(o, box);
    }
    auto* limit = new QSpinBox;
    limit->setObjectName(QStringLiteral("historyFileLimit"));
    limit->setRange(1, Session::kMaxHistoryFile);
    limit->setValue(Session::historyFileLimit());
    limit->setSuffix(tr(" Mo"));
    limit->setToolTip(tr("Au-delà, les états les plus éloignés de l'état actuel ne vont pas dans le fichier. La source de la Forme d'historique et les instantanés passent avant eux."));
    auto* file = new QFormLayout;
    file->addRow(tr("Historique enregistré avec un document, au plus :"), limit);
    root->addLayout(file);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    root->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return false;
    for (const auto& [o, box] : boxes) Session::setHistoryOption(o, box->isChecked());
    Session::setHistoryFileLimit(limit->value());
    return true;
}

// Ce que le fichier gardera se dit avant, à chaque fois : un document envoyé emporte tout son passé
void HistoryPanel::setStored(bool on)
{
    if (!session_ || session_->historyStored() == on) return;
    if (on) {
        QMessageBox box(QMessageBox::Information, tr("Enregistrer l'historique avec le document"),
                        tr("Le fichier .imagine gardera tous les états, les branches et les instantanés de ce document, dans la limite de %1 Mo.").arg(QLocale().toString(Session::historyFileLimit())) +
                            QStringLiteral("\n\n") +
                            tr("Attention : ce que vous avez supprimé reste alors dans le fichier (calques effacés, zones recadrées, anciens textes). Avant de le donner, choisissez « Purger l'historique du fichier… » dans le menu du panneau Historique, ou envoyez une copie dans un autre format : elle n'a jamais d'historique."),
                        QMessageBox::Ok | QMessageBox::Cancel, this);
        box.setObjectName(QStringLiteral("historyStoredNotice"));
        const QPointer<Session> kept = session_;
        if (box.exec() != QMessageBox::Ok || !kept || kept != session_) return;
    }
    session_->setHistoryStored(on);
}

void HistoryPanel::renameBranch(int i)
{
    const img::History& h = session_->history();
    const uint64_t id = i < 0 ? h.currentBranchId() : h.branchId(i);
    const std::string& name = i < 0 ? h.currentBranchName() : h.branchName(i);
    QInputDialog dlg(this);
    dlg.setObjectName(QStringLiteral("renameBranch"));
    dlg.setWindowTitle(tr("Renommer la branche"));
    dlg.setLabelText(tr("Nom :"));
    dlg.setTextValue(Session::branchTitle(id, name));
    const QPointer<Session> kept = session_;
    if (dlg.exec() != QDialog::Accepted || !kept || kept != session_) return;
    const QString text = dlg.textValue().trimmed();
    session_->renameBranch(id, text == Session::branchTitle(id, {}) ? QString() : text);
}

void HistoryPanel::addFileRows(QMenu& menu)
{
    auto* stored = menu.addAction(tr("Enregistrer l'historique avec le document"));
    stored->setObjectName(QStringLiteral("historyStored"));
    stored->setCheckable(true);
    stored->setChecked(session_->historyStored());
    connect(stored, &QAction::triggered, this, [this] { if (session_) setStored(!session_->historyStored()); });
    menu.addAction(tr("Purger l'historique du fichier…"), this, [this] { emit purgeFileRequested(); })->setEnabled(session_->historyStored() || session_->history().branchCount() > 0);
}

void HistoryPanel::fillPanelMenu(QMenu& menu)
{
    // Menu du panneau, ordre de Photoshop (PhotoCraft history_menu_ui.rs)
    if (session_) {
        const img::History& h = session_->history();
        menu.addAction(tr("Avancer d'un pas"), this, [this] { if (!held || !held()) session_->stepForward(); })->setEnabled(h.canRedo());
        menu.addAction(tr("Reculer d'un pas"), this, [this] { if (!held || !held()) session_->stepBack(); })->setEnabled(h.canUndo());
        menu.addSeparator();
        menu.addAction(tr("Nouvel instantané…"), this, [this] { if (!held || !held()) newSnapshotDialog(); });
        // Un instantané choisi part ; sinon l'état actuel
        menu.addAction(tr("Supprimer"), this, [this] { deleteClicked(); })->setEnabled(selectedSnapshot() >= 0 || h.index() > 0);
        menu.addAction(tr("Effacer l'historique"), this, &HistoryPanel::purge)->setEnabled(h.count() > 1 || h.branchCount() > 0);
        menu.addAction(tr("Nouveau document"), this, [this] { emit copyRequested(-1, false); });
        menu.addSeparator();
        addFileRows(menu);
        menu.addSeparator();
    }
    menu.addAction(tr("Options d'historique…"), this, [this] { historyOptionsDialog(); });
}

void HistoryPanel::fillMenu(QMenu& menu, int row)
{
    const img::History& h = session_->history();
    if (isBranchRow(row)) {
        const int i = indexOfRow(row);
        menu.addAction(tr("Passer à cette branche"), this, [this, i] { if (!held || !held()) session_->switchBranch(i); })->setEnabled(i >= 0);
        menu.addAction(tr("Renommer la branche…"), this, [this, i] { renameBranch(i); });
        menu.addAction(tr("Supprimer la branche"), this, [this, i] { if (!held || !held()) session_->deleteBranch(i); })->setEnabled(i >= 0);
        return;
    }
    const bool snapshot = isSnapshotRow(row);
    menu.addAction(tr("Avancer d'un pas"), this, [this] { if (!held || !held()) session_->stepForward(); })->setEnabled(h.canRedo());
    menu.addAction(tr("Reculer d'un pas"), this, [this] { if (!held || !held()) session_->stepBack(); })->setEnabled(h.canUndo());
    menu.addSeparator();
    menu.addAction(tr("Nouveau document"), this, [this, row, snapshot] { emit copyRequested(indexOfRow(row), snapshot); });
    menu.addAction(tr("Nouvel instantané…"), this, [this] { if (!held || !held()) newSnapshotDialog(); });
    if (snapshot) menu.addAction(tr("Renommer"), this, [this, row] { if (QListWidgetItem* item = list_->item(row)) list_->editItem(item); }); // sur la ligne
    // Seul le mode non linéaire autorise à supprimer une ligne grisée.
    menu.addAction(tr("Supprimer"), this, [this, row] { deleteRow(row); })->setEnabled(canDelete(row));
    menu.addAction(tr("Effacer l'historique"), this, &HistoryPanel::purge)->setEnabled(h.count() > 1 || h.branchCount() > 0);
}

void HistoryPanel::setSession(Session* session)
{
    if (session_ == session) return;
    if (session_) disconnect(session_, nullptr, this, nullptr);
    {
        const QSignalBlocker block(list_);
        list_->clear(); // deux documents peuvent avoir les mêmes numéros d’instantanés
    }
    session_ = session;
    picked_.on = false;
    if (session_) connect(session_, &Session::historyChanged, this, &HistoryPanel::rebuild, Qt::QueuedConnection); // jamais pendant un signal de la liste
    rebuild();
}

// Lancer une seule composition à la fois, uniquement pour les lignes visibles. Les tuiles
// de la copie sont partagées. Le fil de calcul ne touche ni à la session ni aux widgets.
void HistoryPanel::requestThumbnail()
{
    if (!session_ || thumbnailPending_) return;
    const auto& h = session_->history();
    const qreal ratio = list_->devicePixelRatioF();
    for (int i = std::max(0, list_->indexAt({1, 1}).row()); i < h.snapshotCount(); ++i) {
        auto* item = list_->item(i);
        if (!item || !isSnapshotRow(i) || list_->visualItemRect(item).top() >= list_->viewport()->height()) break;
        const auto id = h.snapshotId(i);
        if (item->data(IdRole).toULongLong() != id) continue; // reconstruction déjà en attente
        if (item->data(PreviewRole).isValid() && item->data(RatioRole).toReal() == ratio) continue;
        auto doc = std::make_shared<img::Document>();
        if (!h.restoreSnapshot(i, *doc)) continue;
        thumbnailPending_ = true;
        auto* watcher = new QFutureWatcher<QImage>(this);
        connect(watcher, &QFutureWatcher<QImage>::finished, this, [this, watcher, session = session_, id, ratio] {
            thumbnailPending_ = false;
            watcher->deleteLater();
            if (session && session == session_ && ratio == list_->devicePixelRatioF()) {
                const auto& history = session->history();
                for (int row = 0; row < history.snapshotCount(); ++row) {
                    if (history.snapshotId(row) != id || !isSnapshotRow(row)) continue;
                    auto* target = list_->item(row);
                    if (target->data(IdRole).toULongLong() != id) break;
                    const QSignalBlocker block(list_); // la vignette n'est pas un renommage
                    const QImage image = watcher->result();
                    target->setData(PreviewRole, image);
                    target->setData(RatioRole, ratio);
                    target->setIcon(snapshotIcon(row == history.sourceSnapshotIndex(), image, ratio));
                    break;
                }
            }
            list_->viewport()->update(); // ligne suivante ou document choisi pendant le calcul
        });
        auto job = std::make_shared<QPromise<QImage>>();
        watcher->setFuture(job->future());
        QThreadPool::globalInstance()->start(img::withColorSettings([job, doc, side = qRound(kThumbSide * ratio)] {
            job->start();
            job->addResult(imageio::filePreview(*doc, side));
            job->finish();
        }));
        break;
    }
}

void HistoryPanel::rebuild()
{
    const QSignalBlocker block(list_);
    const qreal ratio = list_->devicePixelRatioF();
    const int scrolled = list_->verticalScrollBar()->value();
    QHash<quint64, QImage> previews;
    for (int row = 0; row < list_->count() && isSnapshotRow(row); ++row) {
        const auto* item = list_->item(row);
        if (item->data(RatioRole).toReal() == ratio)
            previews.insert(item->data(IdRole).toULongLong(), item->data(PreviewRole).value<QImage>());
    }
    const bool on = session_;
    newDocument_->setEnabled(on);
    newSnapshot_->setEnabled(on);
    if (!session_) {
        list_->clear();
        delete_->setEnabled(false);
        return;
    }
    std::optional<SameRows> same(list_);
    const img::History& h = session_->history();
    const int sourceSnapshot = h.sourceSnapshotIndex(), sourceState = h.sourceStateIndex();
    const QColor dim = palette().color(QPalette::Disabled, QPalette::Text);
    for (int i = 0; i < h.snapshotCount(); ++i) {
        const quint64 id = h.snapshotId(i);
        const auto preview = previews.value(id);
        auto* item = same->next(QString::fromStdString(h.snapshotName(i)), snapshotIcon(i == sourceSnapshot, preview, ratio));
        item->setData(IdRole, id);
        if (previews.contains(id)) {
            item->setData(PreviewRole, preview);
            item->setData(RatioRole, ratio);
        }
        item->setData(KindRole, SnapshotKind);
        item->setData(IndexRole, i);
        item->setFlags(item->flags() | Qt::ItemIsEditable);
        item->setToolTip(h.isOpenSnapshot(i) ? tr("Instantané d'ouverture") : QString());
    }
    QHash<QString, QIcon> steps; // une image par sorte d'étape, pas par ligne
    for (int i = 0; i < h.count(); ++i) {
        const QString label = QString::fromStdString(h.label(i)), step = stepIcon(label);
        QIcon icon = i == sourceState ? stateIcon(true, step, ratio) : steps.value(step);
        if (icon.isNull()) steps.insert(step, icon = stateIcon(false, step, ratio));
        auto* item = same->next(label, icon);
        item->setData(KindRole, StateKind);
        item->setData(IndexRole, i);
        if (i > h.index()) item->setForeground(dim); // états rétablissables
        if (h.isKeptSource(i)) { // gardé parce qu'il est la source (#12844) : en italique
            QFont f = item->font();
            f.setItalic(true);
            item->setFont(f);
        }
    }
    // Les branches, dans l'ordre de leurs numéros ; aucune tant que l'historique n'est pas enregistré avec le document
    if (h.branchCount() > 0) {
        std::vector<int> order{-1};
        for (int i = 0; i < h.branchCount(); ++i) order.push_back(i);
        const auto id = [&h](int i) { return i < 0 ? h.currentBranchId() : h.branchId(i); };
        std::ranges::sort(order, {}, id);
        for (const int i : order) {
            const QString title = Session::branchTitle(id(i), i < 0 ? h.currentBranchName() : h.branchName(i));
            const auto start = i < 0 ? std::nullopt : h.branchStart(i);
            const QString text = i < 0   ? tr("%1 (actuelle)").arg(title)
                                 : start ? tr("%1 : %n état(s) depuis « %2 »", nullptr, h.branchSize(i)).arg(title, QString::fromStdString(*start))
                                         : tr("%1 : %n état(s)", nullptr, h.branchSize(i)).arg(title);
            auto* item = same->next(text, i >= 0 && h.branchHasSource(i) ? sourceIcon(true) : icons::get(QStringLiteral("git-branch")));
            item->setData(KindRole, BranchKind);
            item->setData(IndexRole, i);
            if (i >= 0) item->setToolTip(QString::fromStdString(h.branchLabel(i, h.branchSize(i) - 1)));
            else {
                QFont f = item->font();
                f.setBold(true);
                item->setFont(f);
            }
        }
    }
    same.reset();
    const int snap = selectedSnapshot();
    if (snap < 0) picked_.on = false;
    list_->setCurrentRow(snap >= 0 ? snapshotRow(snap) : stateRow(h.index()));
    // Une source, un nom ou un instantané qui change laisse la liste où elle est (PhotoCraft #5909)
    const Mark now{session_, h.stateId(h.index()), h.index(), h.count()};
    list_->doItemsLayout();
    list_->verticalScrollBar()->setValue(scrolled);
    if (std::exchange(mark_, now) != now && snap < 0) list_->scrollToItem(list_->currentItem());
    delete_->setEnabled(snap >= 0 || h.index() > 0);
}

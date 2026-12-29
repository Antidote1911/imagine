#include "layercompspanel.h"

#include "core/document.h"
#include "core/layercomps.h"
#include "actionrecorder.h"
#include "escapewatch.h"
#include "icons.h"
#include "session.h"

#include <QCheckBox>
#include <algorithm>
#include <functional>
#include <memory>
#include <ranges>
#include <vector>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHelpEvent>
#include <QPainter>
#include <QToolTip>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPixmap>
#include <QSettings>
#include <QPushButton>
#include <QPointer>
#include <QPlainTextEdit>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

constexpr int kIdRole = Qt::UserRole + 1;
constexpr int kOptionsRole = Qt::UserRole + 2; // un bit par marque : visibilité, position, apparence
constexpr int kApplyZone = 26; // la case de gauche, qui applique la composition
constexpr int kOptions = 3, kOptionWidth = 20;

QRect optionBox(const QRect& row, int k) { return {row.right() - 2 - (kOptions - k) * kOptionWidth, row.top(), kOptionWidth, row.height()}; }
int optionAt(const QRect& row, QPoint pos)
{
    for (int k = 0; k < kOptions; ++k)
        if (optionBox(row, k).contains(pos)) return k;
    return -1;
}

// La case de gauche d'une ligne applique la composition, comme dans Photoshop
class CompList : public QListWidget {
public:
    std::function<void(uint32_t)> applyClicked;
    std::function<void(uint32_t)> optionsAsked;
    std::function<void(uint32_t, int, bool)> optionChanged;
    enum class Sweep { Begin, End, Drop };
    std::function<void(Sweep)> sweeping; // glisser sur les marques ; Drop : Échap
    // Le document change pendant un glisser : le glisser finit dans le sien
    void stop()
    {
        if (option_ < 0) return;
        endSweep();
        dropped_ = true;
    }

protected:
    // Clic sur une marque, puis glisser : chaque composition passée prend l'état donné à la première, en un seul état
    // d'historique ; Échap rend les états d'avant (PhotoCraft LayerCompsEvent::SetOption)
    bool pressOption(QMouseEvent* e)
    {
        const QModelIndex at = indexAt(e->position().toPoint());
        const int k = e->button() == Qt::LeftButton && at.data(kIdRole).toUInt() ? optionAt(visualRect(at), e->position().toPoint()) : -1;
        dropped_ = false;
        if (k < 0 || !optionChanged) return false;
        option_ = k;
        on_ = !(at.data(kOptionsRole).toInt() >> k & 1);
        row_ = at.row();
        passed_.clear();
        sweeping(Sweep::Begin);
        escape_ = std::make_unique<EscapeWatch>([this] {
            for (const uint32_t id : passed_ | std::views::reverse) optionChanged(id, option_, !on_);
            dropped_ = true;
            endSweep(Sweep::Drop);
        });
        passRow();
        return true;
    }
    void passRow()
    {
        const QModelIndex at = model()->index(row_, 0);
        const uint32_t id = at.data(kIdRole).toUInt();
        if (!id || (at.data(kOptionsRole).toInt() >> option_ & 1) == on_) return;
        passed_.push_back(id);
        optionChanged(id, option_, on_); // refait la liste
    }
    void endSweep(Sweep how = Sweep::End)
    {
        if (option_ < 0) return;
        option_ = -1;
        escape_.reset();
        sweeping(how);
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (!(e->buttons() & Qt::LeftButton)) endSweep();
        else if (dropped_) return;
        if (option_ < 0) return QListWidget::mouseMoveEvent(e);
        const int y = e->position().toPoint().y();
        const QModelIndex at = indexAt({viewport()->rect().center().x(), std::clamp(y, 0, viewport()->height() - 1)});
        const int to = at.isValid() ? at.row() : y < 0 ? 0 : count() - 1;
        while (row_ != to) {
            row_ += to > row_ ? 1 : -1;
            passRow();
        }
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton && (option_ >= 0 || dropped_)) {
            dropped_ = false;
            return endSweep();
        }
        QListWidget::mouseReleaseEvent(e);
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (pressOption(e)) return;
        QListWidgetItem* item = itemAt(e->position().toPoint());
        if (item && e->button() == Qt::LeftButton && e->position().x() < kApplyZone && applyClicked) {
            // L'identifiant d'abord : choisir la ligne rafraîchit la liste, qui refait ses éléments
            const uint32_t id = item->data(kIdRole).toUInt();
            const int row = this->row(item);
            setCurrentRow(row);
            applyClicked(id);
            return;
        }
        QListWidget::mousePressEvent(e);
    }
    // Double-clic sur le nom : il se change sur place (PhotoCraft #6496) ; ailleurs sur la ligne, la boîte des options
    void mouseDoubleClickEvent(QMouseEvent* e) override
    {
        if (pressOption(e)) return;
        const QPoint pos = e->position().toPoint();
        QListWidgetItem* item = itemAt(pos);
        const uint32_t id = item ? item->data(kIdRole).toUInt() : 0;
        if (e->button() != Qt::LeftButton || !id || pos.x() < kApplyZone) return QListWidget::mouseDoubleClickEvent(e);
        const int end = kApplyZone + fontMetrics().horizontalAdvance(item->text()) + 8;
        if (pos.x() - visualItemRect(item).left() < end) edit(indexFromItem(item));
        else if (optionsAsked) optionsAsked(id);
    }

private:
    int option_ = -1, row_ = 0;
    bool on_ = false, dropped_ = false;
    std::vector<uint32_t> passed_;
    std::unique_ptr<EscapeWatch> escape_;
};

// Le champ du nom : 64 caractères comme dans la boîte (PhotoCraft #30505) ; un nom vide ne change rien
class CompNameDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    std::function<void(uint32_t, const QString&)> renamed;

    // Le nom s'arrête avant les marques
    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override
    {
        QStyledItemDelegate::initStyleOption(option, index);
        if (!index.data(kIdRole).toUInt()) return;
        const int room = optionBox(option->rect, 0).left() - option->rect.left() - kApplyZone - 4;
        option->text = option->fontMetrics.elidedText(option->text, Qt::ElideRight, std::max(room, 0));
    }
    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QStyledItemDelegate::paint(p, option, index);
        if (!index.data(kIdRole).toUInt()) return;
        const int on = index.data(kOptionsRole).toInt();
        static const char* const names[kOptions] = {"eye", "move", "sparkles"};
        for (int k = 0; k < kOptions; ++k) {
            const QRect box = optionBox(option.rect, k);
            p->setOpacity(on >> k & 1 ? 1 : 0.25);
            icons::get(QLatin1String(names[k])).paint(p, {box.center().x() - 6, box.center().y() - 6, 13, 13});
        }
        p->setOpacity(1);
    }
    bool helpEvent(QHelpEvent* e, QAbstractItemView* view, const QStyleOptionViewItem& option, const QModelIndex& index) override
    {
        const int k = e->type() == QEvent::ToolTip && index.data(kIdRole).toUInt() ? optionAt(option.rect, e->pos()) : -1;
        if (k < 0) return QStyledItemDelegate::helpEvent(e, view, option, index);
        const QString names[kOptions] = {LayerCompsPanel::tr("Visibilité"), LayerCompsPanel::tr("Position"), LayerCompsPanel::tr("Apparence (style de calque)")};
        QToolTip::showText(e->globalPos(), names[k], view);
        return true;
    }
    void updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QStyledItemDelegate::updateEditorGeometry(editor, option, index);
        QRect r = editor->geometry();
        r.setRight(optionBox(option.rect, 0).left() - 2);
        editor->setGeometry(r);
    }
    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem&, const QModelIndex&) const override
    {
        auto* field = new QLineEdit(parent);
        field->setObjectName(QStringLiteral("compRename"));
        field->setMaxLength(64);
        return field;
    }
    void setModelData(QWidget* editor, QAbstractItemModel*, const QModelIndex& index) const override
    {
        const QString name = static_cast<QLineEdit*>(editor)->text().trimmed();
        if (!name.isEmpty() && name != index.data().toString() && renamed) renamed(index.data(kIdRole).toUInt(), name);
    }
};

} // namespace

LayerCompsPanel::LayerCompsPanel(QWidget* parent) : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    auto* list = new CompList;
    list_ = list;
    list_->setObjectName(QStringLiteral("layerCompsList"));
    list_->setContextMenuPolicy(Qt::CustomContextMenu);
    list_->setIconSize(QSize(16, 16));
    layout->addWidget(list_, 1);
    list->applyClicked = [this](uint32_t id) { applyComp(id); };
    list->optionsAsked = [this](uint32_t id) { editOptions(id); };
    list->optionChanged = [this](uint32_t id, int option, bool on) { setOption(id, option, on); };
    list->sweeping = [this](CompList::Sweep how) {
        if (!session_) return;
        if (how == CompList::Sweep::Begin) session_->beginEyeSweep();
        else if (how == CompList::Sweep::End) session_->endEyeSweep();
        else session_->dropEyeSweep();
    };
    list_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    auto* names = new CompNameDelegate(list_);
    list_->setItemDelegate(names);
    // Après la fermeture du champ : renommer refait la liste
    names->renamed = [this](uint32_t id, const QString& name) { QTimer::singleShot(0, this, [this, id, name] { rename(id, name); }); };
    connect(list_, &QListWidget::customContextMenuRequested, this, &LayerCompsPanel::showMenu);
    connect(list_, &QListWidget::currentRowChanged, this, [this] {
        if (!refreshing_) refresh();
    });

    auto* row = new QHBoxLayout;
    row->setSpacing(0);
    const auto button = [this, row](const char* name, const char* icon, const QString& tip) {
        auto* b = new QToolButton;
        b->setObjectName(QLatin1String(name));
        b->setIcon(icons::get(QLatin1String(icon)));
        b->setToolTip(tip);
        b->setAutoRaise(true);
        row->addWidget(b);
        return b;
    };
    updateVisibility_ = button("compUpdateVisibility", "eye", tr("Mettre à jour la visibilité"));
    updatePosition_ = button("compUpdatePosition", "move", tr("Mettre à jour la position"));
    updateAppearance_ = button("compUpdateAppearance", "sparkles", tr("Mettre à jour l'apparence (style de calque)"));
    row->addStretch();
    previous_ = button("compPrevious", "chevron-left", tr("Appliquer la composition de calques précédente"));
    next_ = button("compNext", "chevron-right", tr("Appliquer la composition de calques suivante"));
    update_ = button("compUpdate", "refresh-cw", tr("Mettre à jour la composition de calques"));
    new_ = button("compNew", "square-plus", tr("Créer une composition de calques"));
    delete_ = button("compDelete", "trash-2", tr("Supprimer la composition de calques"));
    layout->addLayout(row);
    connect(updateVisibility_, &QToolButton::clicked, this, [this] { update(1); });
    connect(updatePosition_, &QToolButton::clicked, this, [this] { update(2); });
    connect(updateAppearance_, &QToolButton::clicked, this, [this] { update(3); });
    connect(previous_, &QToolButton::clicked, this, [this] { step(-1); });
    connect(next_, &QToolButton::clicked, this, [this] { step(1); });
    connect(update_, &QToolButton::clicked, this, [this] { update(0); });
    connect(new_, &QToolButton::clicked, this, &LayerCompsPanel::newComp);
    connect(delete_, &QToolButton::clicked, this, &LayerCompsPanel::deleteSelected);
    refresh();
}

void LayerCompsPanel::setSession(Session* session)
{
    if (session_ != session) static_cast<CompList*>(list_)->stop();
    if (session_) disconnect(session_, nullptr, this, nullptr);
    if (session_ != session) { // la composition choisie l'est dans son document : les numéros se répètent d'un document à l'autre
        const QSignalBlocker block(list_);
        list_->clear();
    }
    session_ = session;
    if (session_) {
        connect(session_, &Session::layersChanged, this, &LayerCompsPanel::refresh);
        connect(session_, &Session::historyChanged, this, &LayerCompsPanel::refresh);
    }
    refresh();
}

uint32_t LayerCompsPanel::selectedComp() const
{
    const QListWidgetItem* item = list_->currentItem();
    return item ? item->data(kIdRole).toUInt() : 0;
}

void LayerCompsPanel::refresh()
{
    refreshing_ = true;
    const uint32_t keep = selectedComp();
    const int keepRow = list_->currentRow();
    {
        const QSignalBlocker block(list_);
        list_->clear();
        if (session_) {
            const img::Document& doc = session_->doc();
            const img::LayerComps& comps = doc.comps;
            const auto add = [&](uint32_t id, const QString& name, bool applied, int missing, const QString& comment, int options = 0) {
                auto* item = new QListWidgetItem(name, list_);
                item->setData(kIdRole, id);
                item->setData(kOptionsRole, options);
                if (id) item->setFlags(item->flags() | Qt::ItemIsEditable);
                // La marque de la composition appliquée dans la case de gauche ; le triangle d'avertissement
                static const QIcon blank = [] {
                    QPixmap empty(16, 16);
                    empty.fill(Qt::transparent);
                    return QIcon(empty);
                }();
                item->setIcon(missing ? icons::get(QStringLiteral("triangle-alert")) : applied ? icons::get(QStringLiteral("check")) : blank);
                QString tip = comment;
                if (missing)
                    tip = (tip.isEmpty() ? QString() : tip + QLatin1Char('\n')) +
                          tr("Cette composition ne peut pas être entièrement rétablie : des calques ont été supprimés.");
                item->setToolTip(tip);
            };
            add(0, tr("Dernier état du document"), comps.lastApplied == 0, 0, QString());
            for (const img::LayerComp& c : comps.list)
                add(c.id, QString::fromStdString(c.name), comps.lastApplied == c.id, img::missingLayers(doc, c), QString::fromStdString(c.comment),
                    int(c.visibility) | int(c.position) << 1 | int(c.appearance) << 2);
            int row = -1;
            for (int k = 0; k < list_->count(); ++k)
                if (keep && list_->item(k)->data(kIdRole).toUInt() == keep) row = k;
            if (row < 0 && !keep && keepRow == 0) row = 0;
            if (row >= 0) cleared_.reset();
            // Après une suppression, la composition appliquée n'est pas choisie à la place (PhotoCraft #30484)
            if (row < 0 && comps.lastApplied && cleared_ != std::pair{static_cast<const void*>(session_), comps.lastApplied}) row = comps.indexOf(comps.lastApplied) + 1;
            list_->setCurrentRow(row);
        }
    }
    const bool doc = session_ != nullptr;
    const bool any = doc && !session_->doc().comps.list.empty();
    const bool chosen = selectedComp() != 0;
    for (QToolButton* b : {updateVisibility_, updatePosition_, updateAppearance_, update_, delete_}) b->setEnabled(chosen);
    previous_->setEnabled(any);
    next_->setEnabled(any);
    new_->setEnabled(doc);
    refreshing_ = false;
}

bool LayerCompsPanel::askOptions(QWidget* parent, const QString& title, img::LayerComp& comp)
{
    // La boîte de Photoshop : Nom ; Appliquer aux calques : Visibilité, Position, Apparence (style de calque),
    // Sélection de compositions de calques d'objets dynamiques ; Commentaire
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("layerCompOptionsDialog"));
    dlg.setWindowTitle(title);
    auto* form = new QFormLayout(&dlg);
    auto* name = new QLineEdit(QString::fromStdString(comp.name));
    name->setObjectName(QStringLiteral("compName"));
    name->setMaxLength(64); // comme PhotoCraft (#30505)
    form->addRow(tr("Nom :"), name);
    auto* apply = new QGroupBox(tr("Appliquer aux calques :"));
    auto* box = new QVBoxLayout(apply);
    auto* visibility = new QCheckBox(tr("Visibilité"));
    visibility->setObjectName(QStringLiteral("compVisibility"));
    visibility->setChecked(comp.visibility);
    auto* position = new QCheckBox(tr("Position"));
    position->setObjectName(QStringLiteral("compPosition"));
    position->setChecked(comp.position);
    auto* appearance = new QCheckBox(tr("Apparence (style de calque)"));
    appearance->setObjectName(QStringLiteral("compAppearance"));
    appearance->setChecked(comp.appearance);
    auto* smart = new QCheckBox(tr("Sélection de compositions de calques d'objets dynamiques"));
    smart->setEnabled(false); // pas d'objets dynamiques
    for (QCheckBox* c : {visibility, position, appearance, smart}) box->addWidget(c);
    form->addRow(apply);
    auto* comment = new QPlainTextEdit(QString::fromStdString(comp.comment));
    comment->setObjectName(QStringLiteral("compComment"));
    comment->setMaximumHeight(80);
    form->addRow(tr("Commentaire :"), comment);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return false;
    comp.name = name->text().toStdString();
    comp.comment = comment->toPlainText().toStdString();
    comp.visibility = visibility->isChecked();
    comp.position = position->isChecked();
    comp.appearance = appearance->isChecked();
    return true;
}

void LayerCompsPanel::newComp()
{
    if (!session_) return;
    img::LayerComp comp;
    comp.name = img::nextLayerCompName(session_->doc(), tr("Composition de calques").toStdString());
    if (!askOptions(this, tr("Nouvelle composition de calques"), comp)) return;
    session_->editLayers(
        [&](img::Document& d) {
            img::newLayerComp(d, comp.name, comp.comment, comp.visibility, comp.position, comp.appearance);
            return true;
        },
        tr("Nouvelle composition de calques"));
    if (const int k = session_->doc().comps.indexOf(session_->doc().comps.lastApplied); k >= 0) list_->setCurrentRow(k + 1);
}

// L'étape d'une action dit la composition par son nom : elle se rejoue dans un autre document (PhotoCraft #7181)
void LayerCompsPanel::recordApplied(uint32_t id)
{
    const img::LayerComp* comp = session_->doc().comps.find(id);
    if (comp || id == 0) recorder::add({.kind = recorder::Kind::ApplyComp, .text = comp ? comp->name : std::string()});
}

void LayerCompsPanel::applyComp(uint32_t id)
{
    if (!session_) return;
    if (id == 0) {
        session_->editLayers(img::restoreLastDocumentState, tr("Rétablir le dernier état du document"), true);
        recordApplied(0);
        list_->setCurrentRow(0);
        return;
    }
    session_->editLayers([id](img::Document& d) { return img::applyLayerComp(d, id); }, tr("Appliquer la composition de calques"), true);
    recordApplied(id);
    if (const int k = session_->doc().comps.indexOf(id); k >= 0 && session_->doc().comps.lastApplied == id) list_->setCurrentRow(k + 1);
}

void LayerCompsPanel::step(int delta)
{
    if (!session_) return;
    session_->editLayers([delta](img::Document& d) { return img::stepLayerComp(d, delta); }, tr("Appliquer la composition de calques"), true);
    if (const uint32_t id = session_->doc().comps.lastApplied) recordApplied(id);
    if (const int k = session_->doc().comps.indexOf(session_->doc().comps.lastApplied); k >= 0) list_->setCurrentRow(k + 1);
}

void LayerCompsPanel::update(int what)
{
    const uint32_t id = selectedComp();
    if (!session_ || !id) return;
    static const char* const labels[] = {QT_TR_NOOP("Mettre à jour la composition de calques"), QT_TR_NOOP("Mettre à jour la visibilité"),
                                         QT_TR_NOOP("Mettre à jour la position"), QT_TR_NOOP("Mettre à jour l'apparence")};
    session_->editLayers([id, what](img::Document& d) { return img::updateLayerComp(d, id, what); }, tr(labels[std::clamp(what, 0, 3)]));
}

void LayerCompsPanel::deleteSelected()
{
    const uint32_t id = selectedComp();
    if (!session_ || !id) return;
    // La question se passe avec « Ne plus afficher », qui ne compte qu'avec Oui (PhotoCraft #30484)
    const QString key = QStringLiteral("dialogs/deleteLayerCompSkip");
    if (!QSettings().value(key).toBool()) {
        const auto& comps = session_->doc().comps.list;
        const auto comp = std::ranges::find(comps, id, &img::LayerComp::id);
        if (comp == comps.end()) return;
        QMessageBox box(QMessageBox::Information, QStringLiteral("Imagine"), tr("Supprimer la composition « %1 » ?").arg(QString::fromStdString(comp->name)), QMessageBox::Yes | QMessageBox::No, this);
        box.setTextFormat(Qt::PlainText);
        box.setObjectName(QStringLiteral("deleteCompPrompt"));
        box.button(QMessageBox::Yes)->setText(tr("Oui"));
        box.button(QMessageBox::No)->setText(tr("Non"));
        box.setDefaultButton(QMessageBox::Yes);
        auto* skip = new QCheckBox(tr("Ne plus afficher"));
        box.setCheckBox(skip);
        const QPointer<Session> asked = session_;
        if (box.exec() != QMessageBox::Yes || !asked || session_ != asked) return;
        if (skip->isChecked()) QSettings().setValue(key, true);
    }
    const uint32_t applied = session_->doc().comps.lastApplied;
    cleared_ = std::pair{static_cast<const void*>(session_), applied == id ? 0u : applied};
    session_->editLayers([id](img::Document& d) { return img::deleteLayerComp(d, id); }, tr("Supprimer la composition de calques"));
}

void LayerCompsPanel::duplicateSelected()
{
    const uint32_t id = selectedComp();
    if (!session_ || !id) return;
    const std::string suffix = tr(" copie").toStdString();
    uint32_t made = 0;
    session_->editLayers(
        [&](img::Document& d) {
            made = img::duplicateLayerComp(d, id, suffix);
            return made != 0;
        },
        tr("Dupliquer la composition de calques"));
    if (const int k = session_->doc().comps.indexOf(made); k >= 0) list_->setCurrentRow(k + 1);
}

void LayerCompsPanel::editOptions(uint32_t id)
{
    if (!session_ || !session_->doc().comps.find(id)) return;
    img::LayerComp comp = *session_->doc().comps.find(id);
    if (!askOptions(this, tr("Options de composition de calques"), comp)) return;
    session_->editLayers(
        [&](img::Document& d) {
            img::LayerComp* c = d.comps.find(id);
            if (!c || (c->name == comp.name && c->comment == comp.comment && c->visibility == comp.visibility && c->position == comp.position &&
                       c->appearance == comp.appearance))
                return false;
            c->name = comp.name;
            c->comment = comp.comment;
            c->visibility = comp.visibility;
            c->position = comp.position;
            c->appearance = comp.appearance;
            return true;
        },
        tr("Options de composition de calques"));
}

void LayerCompsPanel::rename(uint32_t id, const QString& name)
{
    if (!session_) return;
    session_->editLayers(
        [&](img::Document& d) {
            img::LayerComp* c = d.comps.find(id);
            if (!c) return false;
            c->name = name.toStdString();
            return true;
        },
        tr("Renommer la composition de calques"));
}

void LayerCompsPanel::setOption(uint32_t id, int option, bool on)
{
    if (!session_) return;
    session_->editLayers(
        [&](img::Document& d) {
            img::LayerComp* c = d.comps.find(id);
            if (!c) return false;
            bool& mark = option == 0 ? c->visibility : option == 1 ? c->position : c->appearance;
            return std::exchange(mark, on) != on;
        },
        tr("Options de composition de calques"));
}

void LayerCompsPanel::clearWarning(uint32_t id)
{
    if (!session_) return;
    session_->editLayers([id](img::Document& d) { return img::clearCompWarnings(d, id); },
                         id ? tr("Effacer l'avertissement de composition de calques") : tr("Effacer tous les avertissements de composition de calques"));
}

void LayerCompsPanel::showMenu(const QPoint& pos)
{
    if (!session_) return;
    // Le menu du panneau de Photoshop, dans son ordre
    const uint32_t id = selectedComp();
    const img::LayerComps& comps = session_->doc().comps;
    const img::LayerComp* comp = comps.find(id);
    const bool warning = comp && img::missingLayers(session_->doc(), *comp) > 0;
    bool anyWarning = false;
    for (const img::LayerComp& c : comps.list) anyWarning = anyWarning || img::missingLayers(session_->doc(), c) > 0;
    QMenu menu(this);
    menu.addAction(tr("Nouvelle composition de calques…"), this, &LayerCompsPanel::newComp);
    menu.addAction(tr("Dupliquer la composition de calques"), this, &LayerCompsPanel::duplicateSelected)->setEnabled(comp);
    menu.addAction(tr("Supprimer la composition de calques"), this, &LayerCompsPanel::deleteSelected)->setEnabled(comp);
    menu.addAction(tr("Mettre à jour la composition de calques"), this, [this] { update(0); })->setEnabled(comp);
    menu.addAction(tr("Appliquer la composition de calques"), this, [this, id] { applyComp(id); })->setEnabled(comp);
    menu.addAction(tr("Composition de calques suivante"), this, [this] { step(1); })->setEnabled(!comps.list.empty());
    menu.addAction(tr("Composition de calques précédente"), this, [this] { step(-1); })->setEnabled(!comps.list.empty());
    menu.addAction(tr("Rétablir le dernier état du document"), this, [this] { applyComp(0); })->setEnabled(comps.lastState.has_value());
    menu.addSeparator();
    menu.addAction(tr("Options de composition de calques…"), this, [this, id] { editOptions(id); })->setEnabled(comp);
    menu.addAction(tr("Effacer l'avertissement de composition de calques"), this, [this, id] { clearWarning(id); })->setEnabled(warning);
    menu.addAction(tr("Effacer tous les avertissements de composition de calques"), this, [this] { clearWarning(0); })->setEnabled(anyWarning);
    menu.exec(list_->viewport()->mapToGlobal(pos));
}

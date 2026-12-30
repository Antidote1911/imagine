#include "actionspanel.h"
#include "adjustdialogs.h"
#include "core/smartadjustment.h"
#include "deletekey.h"
#include "filterdialogs.h"
#include "icons.h"
#include "recordedstate.h"
#include "lensdialog.h"
#include "startfolder.h"
#include "presetguard.h"

#include <QCoreApplication>
#include <QAbstractSpinBox>
#include <algorithm>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {

constexpr int kSetRole = Qt::UserRole + 1, kActionRole = Qt::UserRole + 2, kStepRole = Qt::UserRole + 3, kNameRole = Qt::UserRole + 4;
constexpr int kColCheck = 0, kColDialog = 1, kColName = 2;
constexpr int kMaxKey = 12; // touches de fonction F2 à F12, comme Photoshop

QString fromStd(const std::string& s) { return QString::fromStdString(s); }
std::string toStd(const QString& s) { return s.toStdString(); }

// Couleurs du mode Bouton (Options d'action › Couleur), dans l'ordre de Photoshop
QColor buttonColor(int c)
{
    static const QColor colors[] = {QColor(), QColor(0xd2, 0x5b, 0x5b), QColor(0xe0, 0x8f, 0x4a), QColor(0xd8, 0xc4, 0x4a),
                                    QColor(0x6a, 0xb0, 0x5f), QColor(0x5a, 0x8f, 0xd0), QColor(0x9a, 0x6c, 0xc8), QColor(0x8c, 0x8c, 0x8c)};
    return c > 0 && c < 8 ? colors[c] : QColor();
}

QStringList colorNames()
{
    return {ActionsPanel::tr("Aucune"), ActionsPanel::tr("Rouge"), ActionsPanel::tr("Orange"), ActionsPanel::tr("Jaune"),
            ActionsPanel::tr("Vert"),   ActionsPanel::tr("Bleu"),  ActionsPanel::tr("Violet"), ActionsPanel::tr("Gris")};
}

QString keyText(const img::Action& a)
{
    if (a.functionKey <= 0) return {};
    QString k;
    if (a.ctrl) k += QStringLiteral("Ctrl+");
    if (a.shift) k += QStringLiteral("Maj+");
    return k + QStringLiteral("F%1").arg(a.functionKey);
}

// Libellé d'un champ de boîte : étiquette d'un formulaire, compagnon d'une étiquette, ou étiquette à sa gauche dans
// une grille
QString labelFor(QDialog* d, QWidget* w)
{
    for (QLabel* l : d->findChildren<QLabel*>())
        if (l->buddy() == w) return l->text();
    const std::function<QString(QLayout*)> search = [&](QLayout* layout) -> QString {
        if (!layout) return {};
        if (auto* form = qobject_cast<QFormLayout*>(layout))
            if (QWidget* label = form->labelForField(w))
                if (auto* l = qobject_cast<QLabel*>(label)) return l->text();
        if (auto* grid = qobject_cast<QGridLayout*>(layout)) {
            const int i = grid->indexOf(w);
            if (i >= 0) {
                int row, col, rs, cs;
                grid->getItemPosition(i, &row, &col, &rs, &cs);
                for (int c = col - 1; c >= 0; --c)
                    if (QLayoutItem* it = grid->itemAtPosition(row, c))
                        if (auto* l = qobject_cast<QLabel*>(it->widget())) return l->text();
            }
        }
        for (int i = 0; i < layout->count(); ++i)
            if (QLayout* sub = layout->itemAt(i)->layout())
                if (QString t = search(sub); !t.isEmpty()) return t;
        return {};
    };
    for (QWidget* p = w->parentWidget(); p; p = p == d ? nullptr : p->parentWidget())
        if (QString t = search(p->layout()); !t.isEmpty()) return t;
    return {};
}

QString cleanLabel(QString t)
{
    t.remove(QLatin1Char('&'));
    t = t.trimmed();
    while (t.endsWith(QLatin1Char(':'))) t.chop(1);
    return t.trimmed();
}

// Les champs relevés d'une boîte, dans l'ordre de leur création
QList<QWidget*> dialogFields(QDialog* d)
{
    QList<QWidget*> out;
    // Commandes refaites d'après un champ caché qui garde tout l'état (Galerie de filtres) : pas des champs
    const auto skipped = [d](QWidget* w) {
        for (QWidget* p = w; p && p != d; p = p->parentWidget())
            if (p->property("actionSkip").toBool()) return true;
        return false;
    };
    for (QWidget* w : d->findChildren<QWidget*>()) {
        if (skipped(w)) continue;
        if (qobject_cast<QAbstractSpinBox*>(w)) {
            if (w->property("value").isValid()) out << w;
        } else if (qobject_cast<QComboBox*>(w) || qobject_cast<QSlider*>(w) || qobject_cast<QPlainTextEdit*>(w)) {
            out << w;
        } else if (auto* b = qobject_cast<QAbstractButton*>(w)) {
            if (b->isCheckable() && !qobject_cast<QToolButton*>(b)) out << w;
        } else if (auto* l = qobject_cast<QLineEdit*>(w)) {
            if (!qobject_cast<QAbstractSpinBox*>(l->parentWidget()) && !qobject_cast<QComboBox*>(l->parentWidget())) out << w;
        }
    }
    // Une boîte qui a changé de parent ses champs dit leur ordre de départ (AdjustDialog::fitScreen)
    if (const QVariantList order = d->property("fieldOrder").toList(); !order.isEmpty()) {
        QHash<const QObject*, qsizetype> rank;
        for (const QVariant& o : order) rank.insert(o.value<QObject*>(), rank.size());
        std::ranges::stable_sort(out, {}, [&](const QWidget* w) { return rank.value(w, order.size()); });
    }
    return out;
}

// Le bouton OK d'une boîte (sinon accept)
void acceptDialog(QDialog* d)
{
    for (QDialogButtonBox* box : d->findChildren<QDialogButtonBox*>())
        if (QPushButton* ok = box->button(QDialogButtonBox::Ok)) {
            if (ok->isEnabled()) ok->click();
            return;
        }
    d->accept();
}

// Une icône teintée (colonne de gauche : rouge quand une partie seulement est active)
QIcon tinted(const QString& name, const QColor& color) { return QIcon(icons::pixmap(name, 16, color)); }

class ActionTree : public QTreeWidget {
public:
    std::function<void(QTreeWidgetItem*, int)> toggled;
    // Une ligne glissée : over la suit, la dépose quand done, et rend l'ordonnée du trait à montrer (-1 : aucun)
    std::function<bool()> mayDrag;
    std::function<int(const QPoint& at, bool done)> over;
    std::function<bool(QTreeWidgetItem*)> rename; // double clic sur le nom d'une ligne ; faux : le double clic ordinaire

    // La place du nom affiché, sans son raccourci
    QRect nameRect(const QTreeWidgetItem* item, const QString& name) const
    {
        const QRect cell = visualRect(indexFromItem(item, kColName));
        return cell.intersected(QRect(cell.topLeft(), QSize(fontMetrics().horizontalAdvance(name) + 8, cell.height())));
    }

protected:
    void mouseDoubleClickEvent(QMouseEvent* e) override
    {
        QTreeWidgetItem* item = itemAt(e->position().toPoint());
        const QString name = item ? item->data(kColName, kNameRole).toString() : QString();
        if (e->button() == Qt::LeftButton && !name.isEmpty() && nameRect(item, name).contains(e->position().toPoint()) && rename(item)) return;
        QTreeWidget::mouseDoubleClickEvent(e);
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        QTreeWidgetItem* item = itemAt(e->position().toPoint());
        const int col = columnAt(static_cast<int>(e->position().x()));
        if (item && e->button() == Qt::LeftButton && (col == kColCheck || col == kColDialog) && toggled) {
            setCurrentItem(item);
            toggled(item, col);
            return;
        }
        QTreeWidget::mousePressEvent(e);
        pressed_ = item && e->button() == Qt::LeftButton && col == kColName;
        at_ = e->position().toPoint();
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (!pressed_ || !(e->buttons() & Qt::LeftButton)) return QTreeWidget::mouseMoveEvent(e);
        if (!dragging_ && ((e->position().toPoint() - at_).manhattanLength() < QApplication::startDragDistance() || !mayDrag())) return;
        dragging_ = true;
        viewport()->setCursor(Qt::ClosedHandCursor);
        mark(over(e->globalPosition().toPoint(), false));
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        pressed_ = false;
        if (!std::exchange(dragging_, false)) return QTreeWidget::mouseReleaseEvent(e);
        setState(NoState);
        viewport()->unsetCursor();
        mark(-1);
        over(e->globalPosition().toPoint(), true);
    }
    void paintEvent(QPaintEvent* e) override
    {
        QTreeWidget::paintEvent(e);
        if (line_ >= 0) QPainter(viewport()).fillRect(QRect(0, std::max(0, line_ - 1), viewport()->width(), 2), palette().highlight());
    }

private:
    void mark(int line)
    {
        if (std::exchange(line_, line) != line) viewport()->update();
    }
    bool pressed_ = false, dragging_ = false;
    int line_ = -1;
    QPoint at_;
};

// Le nom d'une action, à sa place dans la liste : Entrée, Tab ou un clic ailleurs le prend, Échap le laisse
class NameField : public QLineEdit {
public:
    using QLineEdit::QLineEdit;
    std::function<void(bool taken)> done;

protected:
    bool event(QEvent* e) override
    {
        const int key = e->type() == QEvent::KeyPress || e->type() == QEvent::ShortcutOverride ? static_cast<QKeyEvent*>(e)->key() : 0;
        const bool take = key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Tab;
        if (!take && key != Qt::Key_Escape) return QLineEdit::event(e);
        e->accept();
        if (e->type() == QEvent::KeyPress) end(take);
        return true;
    }
    void focusOutEvent(QFocusEvent* e) override
    {
        QLineEdit::focusOutEvent(e);
        if (e->reason() != Qt::PopupFocusReason) end(true);
    }

private:
    void end(bool take)
    {
        if (std::exchange(ended_, true)) return;
        hide();
        deleteLater();
        done(take);
    }
    bool ended_ = false;
};

} // namespace

ActionsPanel::ActionsPanel(QWidget* parent) : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    pages_ = new QStackedWidget;
    layout->addWidget(pages_, 1);

    auto* tree = new ActionTree;
    tree_ = tree;
    tree_->setObjectName(QStringLiteral("actionsTree"));
    tree_->setColumnCount(3);
    tree_->setHeaderHidden(true);
    tree_->setTreePosition(kColName);
    tree_->setRootIsDecorated(true);
    tree_->setIconSize(QSize(14, 14));
    tree_->header()->setStretchLastSection(true);
    tree_->header()->setSectionResizeMode(kColCheck, QHeaderView::Fixed);
    tree_->header()->setSectionResizeMode(kColDialog, QHeaderView::Fixed);
    tree_->header()->resizeSection(kColCheck, 22);
    tree_->header()->resizeSection(kColDialog, 22);
    tree_->setContextMenuPolicy(Qt::CustomContextMenu);
    tree_->setSelectionMode(QAbstractItemView::SingleSelection);
    pages_->addWidget(tree_);
    tree->toggled = [this](QTreeWidgetItem* item, int col) {
        const Pos p{item->data(0, kSetRole).toInt(), item->data(0, kActionRole).toInt(), item->data(0, kStepRole).toInt()};
        if (col == kColCheck) toggleEnabled(p);
        else toggleDialog(p);
    };
    // Une ligne glissée sur la corbeille est supprimée, sur Créer une action dupliquée ; ailleurs elle change de place. La cible
    // n'est qu'entourée : son icône reste visible (PhotoCraft #12373)
    tree->mayDrag = [this] { return !recording_ && !playing_ && selected().set >= 0; };
    tree->over = [this](const QPoint& at, bool done) {
        const Drop drop = dropAt(at);
        for (QToolButton* b : {newAction_, delete_}) b->setStyleSheet(b == drop.on && !done ? QStringLiteral("QToolButton { border: 1px solid palette(highlight); }") : QString());
        if (!done) return drop.line;
        if (recording_ || playing_) return -1;
        if (drop.on == delete_) deleteSelected();
        else if (drop.on) duplicateSelected();
        else if (drop.line >= 0) moveSelected(drop.to);
        return -1;
    };
    // Double clic sur le nom d'une action : il se modifie sur place, comme dans Photoshop (PhotoCraft #2769)
    tree->rename = [this, tree](QTreeWidgetItem* item) {
        const Pos p{item->data(0, kSetRole).toInt(), item->data(0, kActionRole).toInt(), item->data(0, kStepRole).toInt()};
        if (recording_ || playing_ || p.action < 0 || p.step >= 0) return false;
        const std::string old = sets_[static_cast<size_t>(p.set)].actions[static_cast<size_t>(p.action)].name;
        auto* field = new NameField(fromStd(old), tree->viewport());
        field->setObjectName(QStringLiteral("actionNameField"));
        const QRect cell = tree->visualRect(tree->indexFromItem(item, kColName));
        field->setGeometry(cell.adjusted(0, 0, 0, 2));
        field->done = [this, p, old, field](bool taken) {
            const std::string name = toStd(field->text());
            if (!taken || field->text().trimmed().isEmpty() || name == old || recording_ || playing_) return;
            // La liste a pu changer pendant la saisie
            if (p.set >= static_cast<int>(sets_.size()) || p.action >= static_cast<int>(sets_[static_cast<size_t>(p.set)].actions.size())) return;
            if (sets_[static_cast<size_t>(p.set)].actions[static_cast<size_t>(p.action)].name != old) return;
            img::atn::renameAction(sets_, {static_cast<size_t>(p.set), static_cast<size_t>(p.action)}, name);
            save();
            refresh();
        };
        field->show();
        field->setFocus();
        field->selectAll();
        return true;
    };
    connect(tree_, &QTreeWidget::customContextMenuRequested, this, &ActionsPanel::showMenu);
    connect(tree_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item, int) {
        // Double clic sur une action : ses options ; sur un ensemble : son nom
        const Pos p = selected();
        if (item->data(0, kStepRole).toInt() >= 0) return;
        if (p.action >= 0) {
            actionOptions();
        } else if (p.set >= 0) {
            QDialog dlg(this);
            dlg.setObjectName(QStringLiteral("actionSetOptionsDialog"));
            dlg.setWindowTitle(tr("Options d'ensemble"));
            auto* form = new QFormLayout(&dlg);
            auto* name = new QLineEdit(fromStd(sets_[static_cast<size_t>(p.set)].name));
            name->setObjectName(QStringLiteral("actionSetName"));
            form->addRow(tr("Nom :"), name);
            auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
            form->addRow(box);
            connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
            connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
            if (dlg.exec() == QDialog::Accepted && !name->text().trimmed().isEmpty()) {
                const bool closed = collapsed_.removeAll(fromStd(sets_[static_cast<size_t>(p.set)].name)) > 0;
                img::atn::renameSet(sets_, static_cast<size_t>(p.set), toStd(name->text().trimmed()));
                save();
                rememberSet(p.set, closed);
                refresh();
            }
        }
    });
    connect(tree_, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem* item) {
        if (!item->parent()) return rememberSet(item->data(0, kSetRole).toInt(), false);
        expanded_.insert(QStringLiteral("%1:%2").arg(item->data(0, kSetRole).toInt()).arg(item->data(0, kActionRole).toInt()));
    });
    connect(tree_, &QTreeWidget::itemCollapsed, this, [this](QTreeWidgetItem* item) {
        if (!item->parent()) return rememberSet(item->data(0, kSetRole).toInt(), true);
        expanded_.remove(QStringLiteral("%1:%2").arg(item->data(0, kSetRole).toInt()).arg(item->data(0, kActionRole).toInt()));
    });
    connect(tree_, &QTreeWidget::currentItemChanged, this, [this] { refreshButtons(); });

    // Mode Bouton : une grille de boutons, un par action
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    buttonsPage_ = new QWidget;
    buttonsPage_->setObjectName(QStringLiteral("actionsButtons"));
    buttonsGrid_ = new QGridLayout(buttonsPage_);
    buttonsGrid_->setContentsMargins(2, 2, 2, 2);
    buttonsGrid_->setSpacing(2);
    scroll->setWidget(buttonsPage_);
    scroll->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(scroll, &QScrollArea::customContextMenuRequested, this, [this, scroll](const QPoint& pos) { showMenu(tree_->mapFromGlobal(scroll->mapToGlobal(pos))); });
    pages_->addWidget(scroll);

    bottom_ = new QWidget;
    auto* row = new QHBoxLayout(bottom_);
    row->setContentsMargins(0, 0, 0, 0);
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
    row->addStretch();
    stop_ = button("actionStop", "square", tr("Arrêter l'exécution/l'enregistrement"));
    record_ = button("actionRecord", "circle", tr("Commencer l'enregistrement"));
    play_ = button("actionPlay", "play", tr("Exécuter la sélection"));
    newSet_ = button("actionNewSet", "folder-plus", tr("Créer un ensemble"));
    newAction_ = button("actionNew", "plus", tr("Créer une action"));
    delete_ = button("actionDelete", "trash-2", tr("Supprimer"));
    connect(stop_, &QToolButton::clicked, this, &ActionsPanel::stop);
    connect(record_, &QToolButton::clicked, this, &ActionsPanel::startRecording);
    connect(play_, &QToolButton::clicked, this, &ActionsPanel::play);
    connect(newSet_, &QToolButton::clicked, this, &ActionsPanel::newSet);
    connect(newAction_, &QToolButton::clicked, this, &ActionsPanel::newAction);
    connect(delete_, &QToolButton::clicked, this, &ActionsPanel::deleteSelected);
    // Suppr et Retour arrière : l'action ou l'étape choisie, jamais un ensemble entier (PhotoCraft)
    new DeleteKey(tree_, [this](bool press) {
        if (press && selected().action >= 0) deleteSelected();
        return selected().set >= 0 || press;
    });
    layout->addWidget(bottom_);

    QSettings st;
    const QByteArray data = st.value(QStringLiteral("actions/sets")).toByteArray();
    if (auto loaded = data.isEmpty() ? std::nullopt : img::actionsFromJson(data.toStdString())) sets_ = std::move(*loaded);
    else {
        if (!data.isEmpty()) presetguard::keep(QStringLiteral("actions/sets"), QCoreApplication::translate("PresetGuard", "Actions"), true);
        sets_ = defaultSets();
    }
    speed_ = static_cast<Speed>(std::clamp(st.value(QStringLiteral("actions/speed"), 0).toInt(), 0, 2));
    pauseSeconds_ = std::clamp(st.value(QStringLiteral("actions/pause"), 1).toInt(), 1, 60);
    buttonMode_ = st.value(QStringLiteral("actions/buttonMode"), false).toBool();
    collapsed_ = st.value(QStringLiteral("actions/collapsedSets")).toStringList(); // les ensembles repliés, d'une session à l'autre
    refresh();
    setButtonMode(buttonMode_);
    qApp->installEventFilter(this);
}

ActionsPanel::~ActionsPanel()
{
    if (recording_) recorder::attach(nullptr);
    if (qApp) qApp->removeEventFilter(this);
}

std::vector<img::ActionSet> ActionsPanel::defaultSets()
{
    return {img::ActionSet{toStd(tr("Actions par défaut")), {}}};
}

std::vector<img::ActionSet> ActionsPanel::libraryDefaults() const
{
    struct Entry {
        QString name;
        std::vector<const char*> commands;
    };
    const std::vector<std::pair<QString, std::vector<Entry>>> library = {
        {tr("Bases"),
         {{tr("Inverser les couleurs"), {"image.adjustments.invert"}},
          {tr("Désaturer"), {"image.adjustments.desaturate"}},
          {tr("Égaliser l'histogramme"), {"image.adjustments.equalize"}},
          {tr("Tons automatiques"), {"image.autoTone"}},
          {tr("Contraste automatique"), {"image.autoContrast"}},
          {tr("Couleur automatique"), {"image.autoColor"}}}},
        {tr("Symétries et zone de travail"),
         {{tr("Symétrie gauche-droite de la zone"), {"image.imageRotation.flipCanvasHorizontal"}},
          {tr("Symétrie haut-bas de la zone"), {"image.imageRotation.flipCanvasVertical"}},
          {tr("Double symétrie de la zone"), {"image.imageRotation.flipCanvasHorizontal", "image.imageRotation.flipCanvasVertical"}},
          {tr("Symétrie gauche-droite du calque"), {"edit.transform.flipHorizontal"}},
          {tr("Symétrie haut-bas du calque"), {"edit.transform.flipVertical"}},
          {tr("Montrer la zone masquée"), {"image.revealAll"}}}},
        {tr("Modes de couleurs"),
         {{tr("En niveaux de gris"), {"image.mode.grayscale"}},
          {tr("En RVB"), {"image.mode.rgb"}},
          {tr("En CMJN"), {"image.mode.cmyk"}},
          {tr("En Lab"), {"image.mode.lab"}},
          {tr("Aller-retour par Lab"), {"image.mode.lab", "image.mode.rgb"}},
          {tr("Aller-retour par les niveaux de gris"), {"image.mode.grayscale", "image.mode.rgb"}}}},
        {tr("Filtres rapides"),
         {{tr("Adoucir"), {"filter.blur.blur"}},
          {tr("Adoucir davantage"), {"filter.blur.blurMore"}},
          {tr("Net"), {"filter.sharpen.sharpen"}},
          {tr("Très net"), {"filter.sharpen.sharpenMore"}},
          {tr("Contours nets seulement"), {"filter.sharpen.sharpenEdges"}},
          {tr("Nettoyer les poussières"), {"filter.noise.despeckle"}}}},
        {tr("Aspects"),
         {{tr("Tracé des bords"), {"filter.stylize.findEdges"}},
          {tr("Tracé des bords inversé"), {"filter.stylize.findEdges", "image.adjustments.invert"}},
          {tr("Relief"), {"filter.stylize.emboss"}},
          {tr("Solariser"), {"filter.stylize.solarize"}},
          {tr("Texture de nuages"), {"filter.render.clouds"}},
          {tr("Nuages par différence"), {"filter.render.differenceClouds"}}}},
        {tr("Entretien des calques"),
         {{tr("Copie du calque"), {"layer.duplicate"}},
          {tr("Nouveau calque vide"), {"layer.new.layer"}},
          {tr("Nouveau groupe vide"), {"layer.new.group"}},
          {tr("Fusionner les calques visibles"), {"layer.mergeVisible"}},
          {tr("Tout aplatir"), {"layer.flattenImage"}},
          {tr("Ajouter un masque qui montre tout"), {"layer.layerMask.revealAll"}}}},
    };
    const auto opensDialog = [](const std::string& id) {
        return id == "filter.stylize.emboss" || id == "layer.duplicate" || id == "layer.new.layer" || id == "layer.new.group";
    };
    std::vector<img::ActionSet> out;
    for (const auto& [setName, entries] : library) {
        img::ActionSet set{toStd(setName), {}};
        for (const Entry& e : entries) {
            img::Action a;
            a.name = toStd(e.name);
            for (const char* id : e.commands) {
                img::ActionStep step;
                step.command = id;
                const QString label = commandLabel ? commandLabel(QLatin1String(id)) : QString();
                step.label = label.isEmpty() ? a.name : toStd(QString(label).remove(QStringLiteral("…")));
                step.hasDialog = opensDialog(step.command); // validée telle quelle à la lecture
                a.steps.push_back(std::move(step));
            }
            set.actions.push_back(std::move(a));
        }
        out.push_back(std::move(set));
    }
    return out;
}

void ActionsPanel::save() const
{
    if (!presetguard::mayWrite(QStringLiteral("actions/sets"))) return;
    QSettings().setValue(QStringLiteral("actions/sets"), QByteArray::fromStdString(img::actionsToJson(sets_)));
}

ActionsPanel::Pos ActionsPanel::selected() const
{
    const QTreeWidgetItem* item = tree_->currentItem();
    if (!item) return {};
    return {item->data(0, kSetRole).toInt(), item->data(0, kActionRole).toInt(), item->data(0, kStepRole).toInt()};
}

QTreeWidgetItem* ActionsPanel::itemFor(Pos p) const
{
    if (p.set < 0 || p.set >= tree_->topLevelItemCount()) return nullptr;
    QTreeWidgetItem* item = tree_->topLevelItem(p.set);
    if (p.action < 0) return item;
    if (p.action >= item->childCount()) return nullptr;
    item = item->child(p.action);
    if (p.step < 0) return item;
    return p.step < item->childCount() ? item->child(p.step) : nullptr;
}

void ActionsPanel::rememberSet(int set, bool collapsed)
{
    const QString name = fromStd(sets_[static_cast<size_t>(set)].name);
    collapsed_.removeAll(name);
    if (collapsed) collapsed_ << name;
    QStringList kept; // sans les ensembles supprimés
    for (const img::ActionSet& s : sets_)
        if (const QString n = fromStd(s.name); collapsed_.contains(n) && !kept.contains(n)) kept << n;
    QSettings().setValue(QStringLiteral("actions/collapsedSets"), kept);
}

void ActionsPanel::select(Pos p)
{
    if (QTreeWidgetItem* item = itemFor(p)) {
        for (QTreeWidgetItem* up = item->parent(); up; up = up->parent()) up->setExpanded(true);
        tree_->setCurrentItem(item);
    }
}

void ActionsPanel::refresh()
{
    const Pos keep = selected();
    const QSignalBlocker block(tree_);
    tree_->clear();
    const QColor normal = palette().color(QPalette::WindowText), red(0xd0, 0x40, 0x40);
    const auto checkIcon = [&](int on, int total) {
        if (on == 0) return QIcon();
        return tinted(QStringLiteral("check"), on == total ? normal : red);
    };
    const auto dialogIcon = [&](int on, int total) {
        if (on == 0) return QIcon();
        return tinted(QStringLiteral("app-window"), on == total ? normal : red);
    };
    for (size_t si = 0; si < sets_.size(); ++si) {
        const img::ActionSet& set = sets_[si];
        auto* setItem = new QTreeWidgetItem(tree_);
        setItem->setText(kColName, fromStd(img::atn::shownName(set.name)));
        setItem->setIcon(kColName, icons::get(QStringLiteral("folder")));
        setItem->setData(0, kSetRole, static_cast<int>(si));
        setItem->setData(0, kActionRole, -1);
        setItem->setData(0, kStepRole, -1);
        int setOn = 0, setTotal = 0, setDlgOn = 0, setDlgTotal = 0;
        for (size_t ai = 0; ai < set.actions.size(); ++ai) {
            const img::Action& a = set.actions[ai];
            auto* actionItem = new QTreeWidgetItem(setItem);
            QString name = fromStd(img::atn::shownName(a.name));
            if (const QString k = keyText(a); !k.isEmpty()) name += QStringLiteral("  ") + k;
            actionItem->setData(kColName, kNameRole, fromStd(img::atn::shownName(a.name)));
            actionItem->setText(kColName, name);
            actionItem->setData(0, kSetRole, static_cast<int>(si));
            actionItem->setData(0, kActionRole, static_cast<int>(ai));
            actionItem->setData(0, kStepRole, -1);
            int on = 0, dlgOn = 0, dlgTotal = 0;
            for (size_t k = 0; k < a.steps.size(); ++k) {
                const img::ActionStep& s = a.steps[k];
                auto* stepItem = new QTreeWidgetItem(actionItem);
                stepItem->setText(kColName, fromStd(s.label));
                stepItem->setData(0, kSetRole, static_cast<int>(si));
                stepItem->setData(0, kActionRole, static_cast<int>(ai));
                stepItem->setData(0, kStepRole, static_cast<int>(k));
                stepItem->setIcon(kColCheck, checkIcon(s.enabled ? 1 : 0, 1));
                if (s.hasDialog) stepItem->setIcon(kColDialog, dialogIcon(s.dialog ? 1 : 0, 1));
                for (const std::string& d : s.details) {
                    auto* detail = new QTreeWidgetItem(stepItem);
                    detail->setText(kColName, fromStd(d));
                    detail->setFlags(Qt::ItemIsEnabled);
                    detail->setData(0, kSetRole, static_cast<int>(si));
                    detail->setData(0, kActionRole, static_cast<int>(ai));
                    detail->setData(0, kStepRole, static_cast<int>(k));
                }
                on += s.enabled;
                if (s.hasDialog) {
                    ++dlgTotal;
                    dlgOn += s.dialog;
                }
            }
            actionItem->setIcon(kColCheck, checkIcon(a.steps.empty() ? 1 : on, a.steps.empty() ? 1 : static_cast<int>(a.steps.size())));
            actionItem->setIcon(kColDialog, dialogIcon(dlgOn, dlgTotal));
            actionItem->setExpanded(expanded_.contains(QStringLiteral("%1:%2").arg(si).arg(ai)));
            setOn += a.steps.empty() || on == static_cast<int>(a.steps.size());
            ++setTotal;
            setDlgOn += dlgOn;
            setDlgTotal += dlgTotal;
        }
        setItem->setIcon(kColCheck, checkIcon(set.actions.empty() ? 1 : setOn, set.actions.empty() ? 1 : setTotal));
        setItem->setIcon(kColDialog, dialogIcon(setDlgOn, setDlgTotal));
        setItem->setExpanded(!collapsed_.contains(fromStd(set.name)));
    }
    select(keep);

    // Mode Bouton : deux colonnes de boutons, aux couleurs des actions
    while (QLayoutItem* it = buttonsGrid_->takeAt(0)) {
        delete it->widget();
        delete it;
    }
    int n = 0;
    for (size_t si = 0; si < sets_.size(); ++si)
        for (size_t ai = 0; ai < sets_[si].actions.size(); ++ai) {
            const img::Action& a = sets_[si].actions[ai];
            auto* b = new QPushButton(fromStd(img::atn::shownName(a.name)) + (keyText(a).isEmpty() ? QString() : QStringLiteral("  ") + keyText(a)));
            b->setObjectName(QStringLiteral("actionButton"));
            if (const QColor c = buttonColor(a.color); c.isValid())
                b->setStyleSheet(QStringLiteral("QPushButton { background: %1; color: black; }").arg(c.name()));
            connect(b, &QPushButton::clicked, this, [this, si, ai] { playAction(static_cast<int>(si), static_cast<int>(ai)); });
            buttonsGrid_->addWidget(b, n / 2, n % 2);
            ++n;
        }
    buttonsGrid_->setRowStretch(n / 2 + 1, 1);
    refreshButtons();
}

void ActionsPanel::refreshButtons()
{
    const Pos p = selected();
    stop_->setEnabled(recording_ || playing_);
    record_->setEnabled(!recording_ && !playing_ && p.action >= 0);
    record_->setIcon(recording_ ? QIcon(icons::pixmap(QStringLiteral("circle-dot"), 16, QColor(0xe0, 0x30, 0x30))) : icons::get(QStringLiteral("circle")));
    play_->setEnabled(!recording_ && !playing_ && p.set >= 0);
    newSet_->setEnabled(!recording_ && !playing_);
    newAction_->setEnabled(!recording_ && !playing_);
    delete_->setEnabled(!recording_ && !playing_ && p.set >= 0);
}

void ActionsPanel::setButtonMode(bool on)
{
    buttonMode_ = on;
    QSettings().setValue(QStringLiteral("actions/buttonMode"), on);
    pages_->setCurrentIndex(on ? 1 : 0);
    bottom_->setVisible(!on);
}

// ---------------------------------------------------------------- création et options

bool ActionsPanel::newSet()
{
    std::vector<std::string> names;
    for (const img::ActionSet& s : sets_) names.push_back(s.name);
    QDialog dlg(this);
    dlg.setObjectName(QStringLiteral("newActionSetDialog"));
    dlg.setWindowTitle(tr("Nouvel ensemble"));
    auto* form = new QFormLayout(&dlg);
    auto* name = new QLineEdit(fromStd(img::nextActionName(names, toStd(tr("Ensemble")))));
    name->setObjectName(QStringLiteral("actionSetName"));
    form->addRow(tr("Nom :"), name);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(box);
    connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return false;
    sets_.push_back({toStd(name->text().trimmed().isEmpty() ? tr("Ensemble") : name->text().trimmed()), {}});
    save();
    refresh();
    select({static_cast<int>(sets_.size()) - 1, -1, -1});
    return true;
}

bool ActionsPanel::editAction(img::Action& a, int* set, bool isNew)
{
    QDialog dlg(this);
    dlg.setObjectName(isNew ? QStringLiteral("newActionDialog") : QStringLiteral("actionOptionsDialog"));
    dlg.setWindowTitle(isNew ? tr("Nouvelle action") : tr("Options d'action"));
    auto* form = new QFormLayout(&dlg);
    auto* name = new QLineEdit(fromStd(a.name));
    name->setObjectName(QStringLiteral("actionName"));
    form->addRow(tr("Nom :"), name);
    QComboBox* setBox = nullptr;
    if (set) {
        setBox = new QComboBox;
        setBox->setObjectName(QStringLiteral("actionSet"));
        for (const img::ActionSet& s : sets_) setBox->addItem(fromStd(s.name));
        setBox->setCurrentIndex(std::max(*set, 0));
        form->addRow(tr("Ensemble :"), setBox);
    }
    auto* keys = new QHBoxLayout;
    auto* key = new QComboBox;
    key->setObjectName(QStringLiteral("actionKey"));
    key->addItem(tr("Aucune"), 0);
    for (int f = 2; f <= kMaxKey; ++f) key->addItem(QStringLiteral("F%1").arg(f), f);
    key->setCurrentIndex(std::max(0, key->findData(a.functionKey)));
    auto* shift = new QCheckBox(tr("Maj"));
    shift->setObjectName(QStringLiteral("actionShift"));
    shift->setChecked(a.shift);
    auto* ctrl = new QCheckBox(tr("Ctrl"));
    ctrl->setObjectName(QStringLiteral("actionCtrl"));
    ctrl->setChecked(a.ctrl);
    keys->addWidget(key);
    keys->addWidget(shift);
    keys->addWidget(ctrl);
    // Ce que la touche fait déjà : l'action passe avant une commande de menu, et la première action avant les autres
    auto* taken = new QLabel;
    taken->setObjectName(QStringLiteral("actionKeyTaken"));
    taken->setWordWrap(true);
    const auto keyChanged = [this, &dlg, key, shift, ctrl, taken, own = selected(), isNew] {
        const int f = key->currentData().toInt();
        shift->setEnabled(f > 0);
        ctrl->setEnabled(f > 0);
        QString text;
        if (f > 0) {
            const bool withShift = shift->isChecked(), withCtrl = ctrl->isChecked();
            const QKeySequence keys(QKeyCombination((withShift ? Qt::ShiftModifier : Qt::NoModifier) | (withCtrl ? Qt::ControlModifier : Qt::NoModifier), Qt::Key(Qt::Key_F1 + f - 1)));
            for (const QAction* command : window()->findChildren<QAction*>())
                if (text.isEmpty() && command->shortcuts().contains(keys))
                    text = tr("Cette touche est aussi celle de la commande « %1 » : elle lancera l'action à la place.").arg(command->text().remove(QLatin1Char('&')).remove(QStringLiteral("…")));
            for (size_t si = 0; si < sets_.size(); ++si)
                for (size_t ai = 0; ai < sets_[si].actions.size(); ++ai) {
                    const img::Action& other = sets_[si].actions[ai];
                    if (other.functionKey != f || other.shift != withShift || other.ctrl != withCtrl || (!isNew && own.set == int(si) && own.action == int(ai))) continue;
                    text = tr("Cette touche est aussi celle de l'action « %1 » : seule la première de la liste sera lancée.").arg(fromStd(other.name));
                }
        }
        taken->setText(text);
        taken->setVisible(!text.isEmpty());
        // Un texte à la ligne n'agrandit pas la boîte de lui-même
        const int width = std::max(dlg.width(), dlg.sizeHint().width());
        dlg.resize(width, dlg.layout()->hasHeightForWidth() ? dlg.layout()->totalHeightForWidth(width) : dlg.sizeHint().height());
    };
    connect(key, &QComboBox::currentIndexChanged, &dlg, keyChanged);
    connect(shift, &QCheckBox::toggled, &dlg, keyChanged);
    connect(ctrl, &QCheckBox::toggled, &dlg, keyChanged);
    form->addRow(tr("Touche de fonction :"), keys);
    form->addRow(taken);
    taken->hide();
    auto* color = new QComboBox;
    color->setObjectName(QStringLiteral("actionColor"));
    const QStringList colors = colorNames();
    for (int c = 0; c < colors.size(); ++c) {
        QPixmap swatch(12, 12);
        swatch.fill(c == 0 ? Qt::transparent : buttonColor(c));
        color->addItem(QIcon(swatch), colors[c]);
    }
    color->setCurrentIndex(std::clamp(a.color, 0, 7));
    form->addRow(tr("Couleur :"), color);
    auto* box = new QDialogButtonBox;
    box->addButton(isNew ? tr("Enregistrer") : tr("OK"), QDialogButtonBox::AcceptRole)->setObjectName(QStringLiteral("actionDialogOk"));
    box->addButton(QDialogButtonBox::Cancel);
    form->addRow(box);
    keyChanged();
    connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return false;
    a.name = toStd(name->text().trimmed().isEmpty() ? tr("Action") : name->text().trimmed());
    a.functionKey = key->currentData().toInt();
    a.shift = a.functionKey > 0 && shift->isChecked();
    a.ctrl = a.functionKey > 0 && ctrl->isChecked();
    a.color = color->currentIndex();
    if (set && setBox) *set = setBox->currentIndex();
    return true;
}

bool ActionsPanel::newAction()
{
    if (sets_.empty()) sets_ = defaultSets();
    Pos p = selected();
    int set = std::clamp(p.set, 0, static_cast<int>(sets_.size()) - 1);
    std::vector<std::string> names;
    for (const img::Action& a : sets_[static_cast<size_t>(set)].actions) names.push_back(a.name);
    img::Action a;
    a.name = img::nextActionName(names, toStd(tr("Action")));
    if (!editAction(a, &set, true)) return false;
    auto& actions = sets_[static_cast<size_t>(set)].actions;
    // Sous l'action choisie, sinon à la fin de l'ensemble
    const int at = p.set == set && p.action >= 0 ? p.action + 1 : static_cast<int>(actions.size());
    actions.insert(actions.begin() + at, std::move(a));
    rememberSet(set, false);
    expanded_.insert(QStringLiteral("%1:%2").arg(set).arg(at));
    save();
    refresh();
    select({set, at, -1});
    startRecording();
    return true;
}

bool ActionsPanel::actionOptions()
{
    const Pos p = selected();
    if (p.action < 0) return false;
    img::Action a = sets_[static_cast<size_t>(p.set)].actions[static_cast<size_t>(p.action)];
    if (!editAction(a, nullptr, false)) return false;
    // Le nom d'abord : une action qui s'appelle elle-même a ses étapes réécrites aussi
    img::atn::renameAction(sets_, {static_cast<size_t>(p.set), static_cast<size_t>(p.action)}, a.name);
    img::Action& now = sets_[static_cast<size_t>(p.set)].actions[static_cast<size_t>(p.action)];
    a.steps = std::move(now.steps);
    now = std::move(a);
    save();
    refresh();
    return true;
}

bool ActionsPanel::playbackOptions()
{
    QDialog dlg(this);
    dlg.setObjectName(QStringLiteral("playbackOptionsDialog"));
    dlg.setWindowTitle(tr("Options d'exécution"));
    auto* v = new QVBoxLayout(&dlg);
    auto* group = new QGroupBox(tr("Performances"));
    auto* g = new QVBoxLayout(group);
    auto* fast = new QRadioButton(tr("Accélérée"));
    fast->setObjectName(QStringLiteral("playbackAccelerated"));
    auto* step = new QRadioButton(tr("Pas à pas"));
    step->setObjectName(QStringLiteral("playbackStep"));
    auto* pauseRow = new QHBoxLayout;
    auto* pause = new QRadioButton(tr("Pause de :"));
    pause->setObjectName(QStringLiteral("playbackPause"));
    auto* secs = new QSpinBox;
    secs->setObjectName(QStringLiteral("playbackSeconds"));
    secs->setRange(1, 60);
    secs->setValue(pauseSeconds_);
    pauseRow->addWidget(pause);
    pauseRow->addWidget(secs);
    pauseRow->addWidget(new QLabel(tr("secondes")));
    pauseRow->addStretch();
    g->addWidget(fast);
    g->addWidget(step);
    g->addLayout(pauseRow);
    (speed_ == Speed::Accelerated ? fast : speed_ == Speed::StepByStep ? step : pause)->setChecked(true);
    v->addWidget(group);
    auto* audio = new QCheckBox(tr("Interrompre pour l'annotation audio"));
    audio->setEnabled(false); // Imagine n'a pas d'annotations audio
    v->addWidget(audio);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    v->addWidget(box);
    connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return false;
    speed_ = fast->isChecked() ? Speed::Accelerated : step->isChecked() ? Speed::StepByStep : Speed::Pause;
    pauseSeconds_ = secs->value();
    QSettings st;
    st.setValue(QStringLiteral("actions/speed"), static_cast<int>(speed_));
    st.setValue(QStringLiteral("actions/pause"), pauseSeconds_);
    return true;
}

// ---------------------------------------------------------------- enregistrement

void ActionsPanel::startRecording()
{
    const Pos p = selected();
    if (p.action < 0 || recording_ || playing_) return;
    recordAt_ = p;
    recording_ = true;
    mergeable_ = false;
    recorder::attach(this);
    collapsed_.removeAll(fromStd(sets_[static_cast<size_t>(p.set)].name)); // ouvert le temps de l'enregistrement
    refreshButtons();
    emit recordingChanged(true);
}

void ActionsPanel::stop()
{
    if (playing_) stopRequested_ = true;
    if (recording_) {
        recording_ = false;
        recorder::attach(nullptr);
        collapsed_ = QSettings().value(QStringLiteral("actions/collapsedSets")).toStringList();
        emit recordingChanged(false);
    }
    refreshButtons();
}

bool ActionsPanel::beginCommand(const QString& id, const QString& label)
{
    if (insertDialog_ && depth_ == 0) {
        // Insérer une commande de menu… : la commande est relevée, pas exécutée
        insertId_ = id;
        insertText_ = label;
        if (insertLabel_) insertLabel_->setText(tr("Commande : %1").arg(label));
        return false;
    }
    ++depth_;
    if (depth_ == 1 && ((recording_ && !playing_) || rerecord_ || (noting_ && !playing_))) {
        pendingRecord_ = true;
        pending_ = img::ActionStep{};
        pending_.command = toStd(id);
        pending_.label = toStd(label);
        pendingCancelled_ = false;
    }
    return true;
}

void ActionsPanel::endCommand()
{
    if (depth_ == 0) return;
    if (--depth_ > 0 || !pendingRecord_) return;
    pendingRecord_ = false;
    watchedDialog_.clear();
    if (pendingCancelled_ || !recording_ || rerecord_) return;
    img::Action& a = sets_[static_cast<size_t>(recordAt_.set)].actions[static_cast<size_t>(recordAt_.action)];
    const int at = recordAt_.step >= 0 ? std::min(recordAt_.step + 1, static_cast<int>(a.steps.size())) : static_cast<int>(a.steps.size());
    a.steps.insert(a.steps.begin() + at, pending_);
    if (recordAt_.step >= 0) recordAt_.step = at;
    mergeable_ = false;
    stepAdded();
}

void ActionsPanel::setToolRecording(bool on) { QSettings().setValue(QStringLiteral("actions/toolRecording"), on); }
bool ActionsPanel::toolRecording() { return QSettings().value(QStringLiteral("actions/toolRecording"), false).toBool(); }

void ActionsPanel::replaceCommand(const img::ActionStep& step)
{
    if (pendingRecord_ && depth_ == 1) pending_ = step;
}

// La même étape dans l'état « et encore » : dernière valeur d'un réglage, ou déplacements ajoutés
static bool mergeStep(img::ActionStep& last, const img::ActionStep& step, recorder::Merge merge)
{
    const auto a = img::atn::ops(last.values), b = img::atn::ops(step.values);
    if (last.command != step.command || a.size() != 1 || b.size() != 1 || a[0].kind != b[0].kind) return false;
    // Le même calque de réglage : la valeur est dans le texte
    const auto adjustment = [](const img::atn::Op& o) { return o.kind == recorder::Kind::SetAdjustment ? img::storedSmartAdjustment({o.text}) : std::nullopt; };
    const auto was = adjustment(a[0]), now = adjustment(b[0]);
    // Les réglages d'un masque dynamique aussi
    const auto dynamic = [](const img::atn::Op& o) { return o.kind == recorder::Kind::MaskEdit && o.v[0] == recorder::Op::MaskDynamic; };
    if (dynamic(a[0]) != dynamic(b[0])) return false;
    // Des réglages de texte : les mêmes, avec d'autres valeurs
    if (b[0].kind == recorder::Kind::TextOptions) {
        const auto x = img::atn::textOptions(a[0]), y = img::atn::textOptions(b[0]);
        if (merge != recorder::Merge::Replace || !x || !y || !x->list != !y->list || !x->antialias != !y->antialias) return false;
        const auto same = [](const img::CharPatch& p, const img::CharPatch& q) { return p.fields == q.fields && p.styles == q.styles && p.openType == q.openType && p.stylisticSets == q.stylisticSets && p.axes == q.axes && p.everyAxis == q.everyAxis; };
        if (!same(x->chars, y->chars) || x->paras.fields != y->paras.fields) return false;
        last = step;
        return true;
    }
    if (was && now ? was->kind != now->kind : !dynamic(b[0]) && a[0].text != b[0].text) return false;
    img::atn::Op op = b[0];
    if (merge == recorder::Merge::Replace) {
        if ((a[0].v[0] >= 0) != (op.v[0] >= 0) || (a[0].v[1] >= 0) != (op.v[1] >= 0)) return false;
    } else if (op.kind == recorder::Kind::CopySelected) {
        if (a[0].v[2] != op.v[2]) return false;
        op.v[0] += a[0].v[0];
        op.v[1] += a[0].v[1];
    } else {
        for (const size_t k : {0, 1, 2, 5})
            if (a[0].v[k] != op.v[k]) return false;
        op.v[3] += a[0].v[3];
        op.v[4] += a[0].v[4];
    }
    last = step;
    last.values = {img::atn::value(op)};
    last.details.clear();
    for (const QString& d : recorder::details(op)) last.details.push_back(toStd(d));
    return true;
}

void ActionsPanel::addStep(const img::ActionStep& step, recorder::Merge merge)
{
    if (!listening()) return;
    auto& steps = sets_[static_cast<size_t>(recordAt_.set)].actions[static_cast<size_t>(recordAt_.action)].steps;
    const int count = static_cast<int>(steps.size()), at = recordAt_.step >= 0 ? std::min(recordAt_.step + 1, count) : count;
    const bool merged = merge != recorder::Merge::None && merge != recorder::Merge::Start && mergeable_ && at > 0 && mergeStep(steps[static_cast<size_t>(at - 1)], step, merge);
    if (!merged) {
        steps.insert(steps.begin() + at, step);
        if (recordAt_.step >= 0) recordAt_.step = at;
    }
    mergeable_ = merge != recorder::Merge::None;
    stepAdded();
}

void ActionsPanel::stepAdded()
{
    expanded_.insert(QStringLiteral("%1:%2").arg(recordAt_.set).arg(recordAt_.action));
    save();
    refresh();
}

bool ActionsPanel::keepsProposed(const QWidget* field)
{
    const QVariant proposed = field->property(kProposedValue);
    return proposed.isValid() && proposed == field->property("value");
}

namespace {
// Rang d'une entrée dans une liste dont les traits ne comptent pas : une action enregistrée avant l'ajout d'un trait reste juste
bool isSeparator(const QComboBox* c, int i) { return c->itemData(i, Qt::AccessibleDescriptionRole).toString() == QLatin1String("separator"); }

// Une liste dont le premier élément est passé en dernier garde ses rangs dans les actions déjà enregistrées
constexpr const char* kLastRankIsFirst = "actionLastIsFirst";

int storedRank(const QComboBox* c)
{
    if (c->property(kRankIsData).toBool()) return c->currentData().toInt();
    if (c->property(kLastRankIsFirst).toBool()) return c->currentIndex() == c->count() - 1 ? 0 : c->currentIndex() + 1;
    int rank = c->currentIndex();
    if (c->property(kRankWithoutSeparators).toBool())
        for (int i = c->currentIndex() - 1; i >= 0; --i) rank -= isSeparator(c, i);
    return rank;
}

int rowOfRank(const QComboBox* c, int rank)
{
    if (c->property(kRankIsData).toBool()) return c->findData(rank);
    if (c->property(kLastRankIsFirst).toBool()) return rank == 0 ? c->count() - 1 : rank < c->count() ? rank - 1 : -1;
    if (!c->property(kRankWithoutSeparators).toBool()) return rank;
    for (int i = 0; i < c->count(); ++i)
        if (!isSeparator(c, i) && rank-- == 0) return i;
    return -1;
}
} // namespace

void ActionsPanel::captureDialog(QDialog* d, std::vector<std::string>& values, std::vector<std::string>& details)
{
    values.clear();
    details.clear();
    const QString yes = tr("activé"), no = tr("désactivé");
    for (QWidget* w : dialogFields(d)) {
        QString value, shown;
        if (keepsProposed(w)) {
            values.push_back("-");
            continue;
        }
        QString label = cleanLabel(labelFor(d, w));
        if (auto* s = qobject_cast<QAbstractSpinBox*>(w)) {
            value = QStringLiteral("s:") + s->property("value").toString();
            shown = s->text().trimmed();
        } else if (auto* c = qobject_cast<QComboBox*>(w)) {
            value = QStringLiteral("c:%1").arg(storedRank(c));
            if (c->isEditable()) value += QLatin1Char('\n') + c->currentText();
            // Un élément du document (un calque) se retrouve par sa clé, pas par son rang
            else if (const QString key = c->currentData(kRecordedKeyRole).toString(); !key.isEmpty()) value += QLatin1Char('\n') + key;
            shown = c->currentText().trimmed();
        } else if (auto* sl = qobject_cast<QSlider*>(w)) {
            value = QStringLiteral("r:%1").arg(sl->value());
            shown = QString::number(sl->value());
        } else if (auto* p = qobject_cast<QPlainTextEdit*>(w)) {
            value = QStringLiteral("p:") + p->toPlainText();
            shown = p->toPlainText();
        } else if (auto* b = qobject_cast<QAbstractButton*>(w)) {
            value = QStringLiteral("b:") + (b->isChecked() ? QLatin1Char('1') : QLatin1Char('0'));
            if (label.isEmpty()) label = cleanLabel(b->text());
            shown = qobject_cast<QRadioButton*>(b) ? QString() : b->isChecked() ? yes : no;
            if (qobject_cast<QRadioButton*>(b) && !b->isChecked()) label.clear(); // seul le bouton choisi se lit
        } else if (auto* l = qobject_cast<QLineEdit*>(w)) {
            value = QStringLiteral("l:") + l->text();
            shown = l->text();
        }
        values.push_back(toStd(value));
        // Le détail lisible : champs visibles et actifs, avec un libellé
        if (!w->isVisibleTo(d) || !w->isEnabled() || label.isEmpty()) continue;
        // La case Aperçu des boîtes n'est pas un réglage (Photoshop ne la montre pas)
        if (qobject_cast<QCheckBox*>(w) && (label == QStringLiteral("Aperçu") || label == QLatin1String("Preview"))) continue;
        details.push_back(toStd(shown.isEmpty() ? label : label + QStringLiteral(" : ") + shown));
    }
    // Un réglage d'Image › Réglages : le réglage entier, encodé (couleur, dégradé, table… hors des champs)
    if (auto* adjust = qobject_cast<AdjustDialog*>(d))
        if (const auto a = adjust->adjustment()) values.push_back(img::smartAdjustmentValue(*a));
    if (d == currentLensDialog()) values = {captureLensCorrection()};
    if (const auto* whole = dynamic_cast<const RecordedState*>(d)) values = {"l:" + whole->recordedState()};
}

void ActionsPanel::accept(QDialog* d) { acceptDialog(d); }

void ActionsPanel::setRecorded(QSpinBox* field, int value)
{
    if (const int limit = field->property(kRecordedLimit).toInt(); value >= -limit && value <= limit && limit > 0) {
        field->setProperty(kRecordedValue, value);
        field->setRange(std::min(field->minimum(), value), std::max(field->maximum(), value));
    }
    field->setValue(value);
}

void ActionsPanel::applyDialog(QDialog* d, const std::vector<std::string>& values)
{
    d->setProperty("recordedValues", true);
    if (d == currentLensDialog() && restoreLensCorrection(values)) return;
    if (auto* whole = dynamic_cast<RecordedState*>(d); whole && whole->restoreState(values)) return;
    if (!values.empty() && values[0].starts_with("x:")) { // réglages d'un évènement .atn : les champs les suivent
        applyDialog(d, std::vector<std::string>(values.begin() + 1, values.end()));
        return;
    }
    // Une boîte aux champs variables (Exporter sous) garde tout son état dans un seul
    if (auto* state = d->findChild<QLineEdit*>(QStringLiteral("recordedState")))
        if (const auto all = std::ranges::find_if(values, [](const std::string& v) { return v.starts_with("l:{\""); }); all != values.end()) {
            state->setText(fromStd(all->substr(2)));
            return;
        }
    const QList<QWidget*> fields = dialogFields(d);
    // Un .atn ne dit que le nom : où que soit son champ (une graine ou d'autres réglages « x: » peuvent le suivre)
    if (!values.empty() && values[0].starts_with("l:") && std::all_of(values.begin() + 1, values.end(), [](const std::string& v) { return v.starts_with("x:"); })) {
        const auto name = std::ranges::find_if(fields, [](QWidget* w) { return qobject_cast<QLineEdit*>(w) != nullptr; });
        if (name != fields.end()) static_cast<QLineEdit*>(*name)->setText(fromStd(values[0].substr(2)));
        return;
    }
    for (int i = 0; i < fields.size() && i < static_cast<int>(values.size()); ++i) {
        QWidget* w = fields[i];
        const QString v = fromStd(values[static_cast<size_t>(i)]);
        if (v == QLatin1String("-")) continue; // réglage que le fichier ne dit pas (filtre venu d'un PSD) : le champ reste
        if (v.size() < 2 || v[1] != QLatin1Char(':')) return;
        const QChar kind = v[0];
        const QString x = v.mid(2);
        if (auto* s = qobject_cast<QAbstractSpinBox*>(w)) {
            if (kind != QLatin1Char('s')) return;
            s->setProperty(kProposedValue, QVariant()); // une valeur enregistrée vaut telle quelle
            if (auto* real = qobject_cast<QDoubleSpinBox*>(s)) {
                // De même qu'un entier, mais d'un seul côté de zéro
                if (const double limit = real->property(kRecordedLimit).toDouble(); limit > 0)
                    real->setRange(std::min(real->minimum(), std::max(0.0, x.toDouble())), std::max(real->maximum(), std::min(limit, x.toDouble())));
                // Un pourcentage à décimales d'un .atn, dans un champ qui n'en montre pas d'habitude
                if (const int most = real->property(kRecordedDecimals).toInt(); most > real->decimals() && x.toDouble() != std::floor(x.toDouble())) real->setDecimals(most);
                real->setValue(x.toDouble());
            }
            else if (auto* whole = qobject_cast<QSpinBox*>(s)) setRecorded(whole, qRound(x.toDouble())); // Recouvrement de Photoshop peut avoir une fraction
            else s->setProperty("value", x.toInt());
        } else if (auto* c = qobject_cast<QComboBox*>(w)) {
            if (kind != QLatin1Char('c')) return;
            const int nl = x.indexOf(QLatin1Char('\n'));
            if (nl >= 0 && !c->isEditable()) {
                const QString key = x.mid(nl + 1);
                const int at = c->findData(key, kRecordedKeyRole);
                if (at < 0) c->setProperty(kRecordedMissing, key); // la boîte dit ce qui manque
                c->setCurrentIndex(at);
                continue;
            }
            int last = c->count() - 1; // un rang ne désigne pas un élément à clé
            while (last > 0 && !c->itemData(last, kRecordedKeyRole).toString().isEmpty()) --last;
            c->setCurrentIndex(std::clamp(rowOfRank(c, (nl < 0 ? x : x.left(nl)).toInt()), -1, last));
            if (nl >= 0 && c->isEditable()) c->setCurrentText(x.mid(nl + 1));
        } else if (auto* sl = qobject_cast<QSlider*>(w)) {
            if (kind != QLatin1Char('r')) return;
            sl->setValue(x.toInt());
        } else if (auto* p = qobject_cast<QPlainTextEdit*>(w)) {
            if (kind != QLatin1Char('p')) return;
            p->setPlainText(x);
        } else if (auto* b = qobject_cast<QAbstractButton*>(w)) {
            if (kind != QLatin1Char('b')) return;
            if (x == QLatin1String("1") && !b->isEnabled() && !b->isChecked()) b->setProperty(kRecordedMissing, true); // la boîte refuse l'étape
            // Un bouton d'un groupe exclusif ne se décoche pas seul : on coche celui qui l'était
            if (x == QLatin1String("1") && !b->isChecked()) b->click();
            else if (x == QLatin1String("0") && b->isChecked() && !(b->autoExclusive() || b->group())) b->click();
        } else if (auto* l = qobject_cast<QLineEdit*>(w)) {
            if (kind != QLatin1Char('l')) return;
            l->setText(x);
        }
    }
    // Sélection › Modifier d'un .atn qui ne dit pas ce choix : décoché, quel que soit le dernier
    if (values.size() == 1)
        if (auto* bounds = d->findChild<QCheckBox*>(QStringLiteral("atCanvasBounds"))) bounds->setChecked(false);
}

bool ActionsPanel::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::Show) {
        auto* d = qobject_cast<QDialog*>(watched);
        if (d && d != insertDialog_ && !qobject_cast<QFileDialog*>(d) && !qobject_cast<QMessageBox*>(d) && !isAncestorOf(d)) {
            if (pendingRecord_ && depth_ == 1 && !watchedDialog_) {
                // Enregistrement : la boîte de la commande, relevée quand on la valide
                watchedDialog_ = d;
                pending_.hasDialog = true;
                pending_.values.clear();
                pending_.details.clear();
                connect(d, &QDialog::accepted, this, [this, d] {
                    if (pendingRecord_ && watchedDialog_ == d) captureDialog(d, pending_.values, pending_.details);
                });
                connect(d, &QDialog::rejected, this, [this, d] {
                    if (pendingRecord_ && watchedDialog_ == d) pendingCancelled_ = true;
                });
            }
            if (applyPending_) {
                // Lecture : la boîte reçoit les réglages enregistrés, puis se valide seule
                applyPending_ = false;
                const std::vector<std::string> values = applyValues_;
                const bool interactive = applyInteractive_;
                QPointer<QDialog> dp(d);
                QTimer::singleShot(0, d, [dp, values, interactive] {
                    if (!dp) return;
                    applyDialog(dp, values);
                    if (interactive) return;
                    dp->setProperty("playedValues", true); // la boîte n'a plus rien à demander
                    acceptDialog(dp);
                });
            }
        }
    }
    // Touches de fonction des actions (avant les raccourcis des menus, comme dans Photoshop)
    if ((event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) && !playing_ && !recording_ && !QApplication::activeModalWidget() &&
        QApplication::activeWindow()) {
        auto* k = static_cast<QKeyEvent*>(event);
        const int key = k->key();
        if (key >= Qt::Key_F2 && key <= Qt::Key_F12) {
            const int f = key - Qt::Key_F1 + 1;
            const bool shift = k->modifiers() & Qt::ShiftModifier, ctrl = k->modifiers() & Qt::ControlModifier;
            for (size_t si = 0; si < sets_.size(); ++si)
                for (size_t ai = 0; ai < sets_[si].actions.size(); ++ai) {
                    const img::Action& a = sets_[si].actions[ai];
                    if (a.functionKey != f || a.shift != shift || a.ctrl != ctrl) continue;
                    event->accept();
                    if (event->type() == QEvent::KeyPress && !k->isAutoRepeat()) {
                        const int s = static_cast<int>(si), ac = static_cast<int>(ai);
                        QTimer::singleShot(0, this, [this, s, ac] { playAction(s, ac); });
                    }
                    return true;
                }
        }
    }
    return QWidget::eventFilter(watched, event);
}

// ---------------------------------------------------------------- lecture

std::optional<std::pair<std::string, img::Action>> ActionsPanel::actionNamed(const std::string& target) const
{
    for (const std::vector<img::ActionSet>* sets : {&library, &sets_})
        if (const auto at = img::atn::called(*sets, target, callingSet_)) return std::pair{(*sets)[at->set].name, (*sets)[at->set].actions[at->action]};
    return std::nullopt;
}

void ActionsPanel::playingFrom(const std::string& set, const std::function<void()>& what)
{
    const std::string caller = std::exchange(callingSet_, set);
    what();
    callingSet_ = caller;
}

std::optional<int> ActionsPanel::playOther(const std::string& target)
{
    // Les actions d'un droplet passent avant celles du panneau
    const std::vector<img::ActionSet>* sets = &library;
    const auto [name, where] = img::atn::parted(target);
    const bool ranked = img::atn::rankOf(name) || img::atn::rankOf(where); // un rang est celui du panneau
    auto found = ranked ? std::nullopt : img::atn::called(library, target, callingSet_);
    if (!found) found = img::atn::called(*(sets = &sets_), target, callingSet_);
    if (!found || calls_ >= 32) return std::nullopt; // 32 : une action qui se rappelle elle-même
    const img::ActionSet& from = (*sets)[found->set];
    const std::vector<img::ActionStep> steps = from.actions[found->action].steps; // copie : une étape peut modifier le panneau
    const std::string caller = std::exchange(callingSet_, from.name);
    ++calls_;
    const bool complete = playSteps(steps);
    --calls_;
    callingSet_ = caller;
    return complete ? 0 : 1; // la raison a déjà été montrée
}

int ActionsPanel::playStep(const img::ActionStep& s)
{
    if (s.command == img::kActionStopCommand) {
        const bool allow = !s.values.empty() && s.values[0] == "1";
        const QString message = s.values.size() > 1 ? fromStd(s.values[1]) : QString();
        if (stopMessage) return stopMessage(message, allow) ? 0 : 1;
        QMessageBox box(QMessageBox::Information, tr("Actions"), message, QMessageBox::NoButton, this);
        box.setObjectName(QStringLiteral("actionStopMessage"));
        QPushButton* cont = allow ? box.addButton(tr("Continuer"), QMessageBox::AcceptRole) : nullptr;
        box.addButton(tr("Arrêter"), QMessageBox::RejectRole);
        box.exec();
        return cont && box.clickedButton() == cont ? 0 : 1;
    }
    const bool kept = s.command == img::kActionPhotoshopStep && s.values.empty();
    stepRefusal_ = stepHeld ? stepHeld(s) : QString();
    if (!kept && stepRefusal_.isEmpty()) {
        // Les réglages d'un évènement de Photoshop s'appliquent sans passer par les champs d'une boîte
        std::optional<bool> ran;
        if (stepStopped) stepStopped(); // un abandon d'avant l'action ne compte pas
        if (const auto call = s.command == img::kActionPhotoshopStep ? img::atn::op(s.values) : std::nullopt; call && call->kind == img::atn::Op::Kind::Play) {
            if (const auto done = playOther(call->text)) return *done;
            ran = false;
        } else if (const auto branch = call ? img::atn::conditional(*call) : std::nullopt) {
            const std::string& target = conditionHolds && conditionHolds(branch->condition) ? branch->then : branch->otherwise;
            if (target.empty()) return 0; // rien à jouer de ce côté
            if (const auto done = playOther(target)) return *done;
            ran = false;
        } else if (runRecorded) ran = runRecorded(s);
        if (!ran) {
            applyPending_ = s.hasDialog || s.dialog;
            valuesTaken_ = false;
            applyValues_ = stepValues ? stepValues(s) : s.values;
            applyInteractive_ = s.dialog;
            // La boîte d'un réglage part du réglage de l'étape : ses champs n'en disent pas toujours tout
            std::optional<AdjustDialog::SmartEdit> from;
            if (const auto a = s.command.starts_with("image.adjustments.") ? img::storedSmartAdjustment(applyValues_) : std::nullopt) {
                from.emplace(*a);
                applyValues_ = {img::smartAdjustmentValue(*a)};
            }
            ran = runCommand && runCommand(fromStd(s.command));
            applyPending_ = false;
        }
        if (stepStopped && stepStopped()) return 1;
        if (*ran) return 0;
    }
    const QString message = kept ? tr("L'étape de Photoshop « %1 » n'a pas d'équivalent dans Imagine.").arg(fromStd(s.label))
                         : !stepRefusal_.isEmpty() ? stepRefusal_
                                 : tr("La commande « %1 » n'est pas disponible actuellement.").arg(fromStd(s.label));
    if (askContinue) return askContinue(message) ? 0 : 2;
    QMessageBox box(QMessageBox::Warning, tr("Actions"), message, QMessageBox::NoButton, this);
    box.setObjectName(QStringLiteral("actionErrorMessage"));
    QPushButton* cont = box.addButton(tr("Continuer"), QMessageBox::AcceptRole);
    box.addButton(tr("Arrêter"), QMessageBox::RejectRole);
    box.exec();
    return box.clickedButton() == cont ? 0 : 2;
}

bool ActionsPanel::playAction(int set, int action, int fromStep)
{
    if (playing_ || recording_ || set < 0 || set >= static_cast<int>(sets_.size())) return false;
    const img::ActionSet& st = sets_[static_cast<size_t>(set)];
    if (action < 0 || action >= static_cast<int>(st.actions.size())) return false;
    if (playHeld && playHeld()) return false;
    bool complete = true;
    const img::Action a = st.actions[static_cast<size_t>(action)]; // copie : une étape peut modifier le panneau
    callingSet_ = st.name;
    playing_ = true;
    stopRequested_ = false;
    refreshButtons();
    for (size_t k = static_cast<size_t>(std::max(fromStep, 0)); k < a.steps.size() && !stopRequested_; ++k) {
        const auto resolved = resolveStep ? resolveStep(a.steps[k]) : std::nullopt;
        const img::ActionStep& s = resolved ? *resolved : a.steps[k];
        if (!s.enabled || (skipStep && skipStep(s))) continue;
        if (speed_ != Speed::Accelerated) {
            // Pas à pas : l'étape en cours est choisie dans le panneau, et l'écran se redessine entre deux étapes
            select({set, action, static_cast<int>(k)});
            QElapsedTimer t;
            t.start();
            const int wait = speed_ == Speed::Pause ? pauseSeconds_ * 1000 : 0;
            do QApplication::processEvents(QEventLoop::AllEvents, 50);
            while (t.elapsed() < wait && !stopRequested_);
            if (stopRequested_) break;
        }
        if (playStep(s) != 0) {
            complete = false;
            // Arrêt : l'étape suivante est choisie, pour reprendre de là avec Exécuter
            select({set, action, static_cast<int>(std::min(k + 1, a.steps.size() - 1))});
            break;
        }
    }
    complete = complete && !stopRequested_;
    playing_ = false;
    stopRequested_ = false;
    refreshButtons();
    return complete;
}

bool ActionsPanel::playSteps(const std::vector<img::ActionStep>& steps)
{
    if (recording_ && !playing_) {
        // Pendant un enregistrement, le script est une seule étape (Parcourir…) : ses commandes ne sont pas relevées
        playing_ = true;
        const bool ok = playSteps(steps);
        playing_ = false;
        return ok;
    }
    const bool outer = !playing_;
    if (outer) {
        playing_ = true;
        stopRequested_ = false;
        refreshButtons();
    }
    bool complete = true;
    for (const img::ActionStep& given : steps) {
        const auto resolved = resolveStep ? resolveStep(given) : std::nullopt;
        const img::ActionStep& s = resolved ? *resolved : given;
        if (!s.enabled || (skipStep && skipStep(s))) continue;
        if (stopRequested_ || playStep(s) != 0) {
            complete = false;
            break;
        }
    }
    complete = complete && !stopRequested_;
    if (outer) {
        playing_ = false;
        stopRequested_ = false;
        refreshButtons();
    }
    return complete;
}

void ActionsPanel::recordValues(std::vector<std::string> values, std::vector<std::string> details)
{
    if (!pendingRecord_ || depth_ != 1) return;
    pending_.values = std::move(values);
    pending_.details = std::move(details);
    pending_.hasDialog = true;
}

std::optional<std::vector<std::string>> ActionsPanel::takeStepValues()
{
    if (!applyPending_) return std::nullopt;
    applyPending_ = false;
    valuesTaken_ = true;
    return applyValues_;
}

void ActionsPanel::recordSettings(std::vector<std::string> values)
{
    if (pendingRecord_ && depth_ == 1) pending_.values = std::move(values);
}

std::vector<std::string> ActionsPanel::takeSettings()
{
    if (!applyPending_ || !applyInteractive_ || applyValues_.empty() || !applyValues_[0].starts_with("x:")) return {};
    applyPending_ = false;
    return applyValues_;
}

void ActionsPanel::play()
{
    const Pos p = selected();
    if (p.set < 0) return;
    if (p.action < 0) {
        // Un ensemble : toutes ses actions
        for (int a = 0; a < static_cast<int>(sets_[static_cast<size_t>(p.set)].actions.size()); ++a) playAction(p.set, a);
        return;
    }
    playAction(p.set, p.action, std::max(p.step, 0));
}

// ---------------------------------------------------------------- modifications

void ActionsPanel::toggleEnabled(Pos p)
{
    if (p.set < 0) return;
    img::ActionSet& set = sets_[static_cast<size_t>(p.set)];
    if (p.action < 0) {
        bool all = true;
        for (const img::Action& a : set.actions)
            for (const img::ActionStep& s : a.steps) all = all && s.enabled;
        for (img::Action& a : set.actions)
            for (img::ActionStep& s : a.steps) s.enabled = !all;
    } else if (p.step < 0) {
        img::Action& a = set.actions[static_cast<size_t>(p.action)];
        const bool all = std::all_of(a.steps.begin(), a.steps.end(), [](const img::ActionStep& s) { return s.enabled; });
        for (img::ActionStep& s : a.steps) s.enabled = !all;
    } else {
        img::ActionStep& s = set.actions[static_cast<size_t>(p.action)].steps[static_cast<size_t>(p.step)];
        s.enabled = !s.enabled;
    }
    save();
    refresh();
}

void ActionsPanel::toggleDialog(Pos p)
{
    if (p.set < 0) return;
    img::ActionSet& set = sets_[static_cast<size_t>(p.set)];
    std::vector<img::ActionStep*> steps;
    if (p.action < 0) {
        for (img::Action& a : set.actions)
            for (img::ActionStep& s : a.steps) steps.push_back(&s);
    } else if (p.step < 0) {
        for (img::ActionStep& s : set.actions[static_cast<size_t>(p.action)].steps) steps.push_back(&s);
    } else {
        steps.push_back(&set.actions[static_cast<size_t>(p.action)].steps[static_cast<size_t>(p.step)]);
    }
    std::erase_if(steps, [](const img::ActionStep* s) { return !s->hasDialog; });
    if (steps.empty()) return;
    const bool all = std::all_of(steps.begin(), steps.end(), [](const img::ActionStep* s) { return s->dialog; });
    for (img::ActionStep* s : steps) s->dialog = !all;
    save();
    refresh();
}

ActionsPanel::Drop ActionsPanel::dropAt(const QPoint& at) const
{
    for (QToolButton* b : {newAction_, delete_})
        if (b->isVisible() && b->rect().contains(b->mapFromGlobal(at))) return {b, {}, -1};
    const Pos from = selected();
    const QPoint local = tree_->viewport()->mapFromGlobal(at);
    if (from.action < 0 || !tree_->viewport()->rect().contains(local)) return {};
    const QTreeWidgetItem* item = tree_->itemAt(local);
    bool below = true;
    if (item) below = local.y() > tree_->visualItemRect(item).center().y();
    else // sous la dernière ligne
        for (item = tree_->topLevelItem(tree_->topLevelItemCount() - 1); item && item->isExpanded() && item->childCount();) item = item->child(item->childCount() - 1);
    if (!item) return {};
    const Pos on{item->data(0, kSetRole).toInt(), item->data(0, kActionRole).toInt(), item->data(0, kStepRole).toInt()};
    const QRect row = tree_->visualItemRect(item);
    const int line = below ? row.bottom() + 1 : row.top();
    if (from.step >= 0) { // une étape reste dans son action
        const int count = static_cast<int>(sets_[static_cast<size_t>(from.set)].actions[static_cast<size_t>(from.action)].steps.size());
        if (on.set == from.set && on.action == from.action && (on.step >= 0 || below)) return {nullptr, {from.set, from.action, on.step + (on.step < 0 || below)}, line};
        const bool next = on.step < 0 && !below && (on.set == from.set ? on.action == from.action + 1 : on.set == from.set + 1 && on.action < 0);
        return next ? Drop{nullptr, {from.set, from.action, count}, line} : Drop{};
    }
    if (on.action >= 0) return {nullptr, {on.set, on.action + (on.step >= 0 || below), -1}, line};
    const auto end = [this](int set) { return static_cast<int>(sets_[static_cast<size_t>(set)].actions.size()); };
    if (!below && on.set > 0) return {nullptr, {on.set - 1, end(on.set - 1), -1}, line};
    return {nullptr, {on.set, below && !item->isExpanded() ? end(on.set) : 0, -1}, line};
}

void ActionsPanel::moveSelected(Pos to)
{
    const Pos p = selected();
    if (p.action < 0 || recording_ || playing_) return;
    auto& from = sets_[static_cast<size_t>(p.set)].actions;
    if (p.step >= 0) {
        auto& steps = from[static_cast<size_t>(p.action)].steps;
        if (to.step == p.step || to.step == p.step + 1) return;
        if (to.step > p.step) std::rotate(steps.begin() + p.step, steps.begin() + p.step + 1, steps.begin() + to.step);
        else std::rotate(steps.begin() + to.step, steps.begin() + p.step, steps.begin() + p.step + 1);
        save();
        refresh();
        return select({p.set, p.action, to.step > p.step ? to.step - 1 : to.step});
    }
    if (to.set == p.set && (to.action == p.action || to.action == p.action + 1)) return;
    // Les actions dépliées le restent : leurs rangs changent avec elles
    std::vector<std::vector<bool>> open;
    for (size_t s = 0; s < sets_.size(); ++s) {
        open.emplace_back();
        for (size_t a = 0; a < sets_[s].actions.size(); ++a) open.back().push_back(expanded_.contains(QStringLiteral("%1:%2").arg(s).arg(a)));
    }
    const auto take = [](auto& list, int i) {
        auto moved = std::move(list[static_cast<size_t>(i)]);
        list.erase(list.begin() + i);
        return moved;
    };
    if (to.set == p.set && to.action > p.action) --to.action;
    img::Action moved = take(from, p.action);
    const bool shown = open[static_cast<size_t>(p.set)][static_cast<size_t>(p.action)];
    open[static_cast<size_t>(p.set)].erase(open[static_cast<size_t>(p.set)].begin() + p.action);
    auto& into = sets_[static_cast<size_t>(to.set)].actions;
    into.insert(into.begin() + to.action, std::move(moved));
    open[static_cast<size_t>(to.set)].insert(open[static_cast<size_t>(to.set)].begin() + to.action, shown);
    expanded_.clear();
    for (size_t s = 0; s < open.size(); ++s)
        for (size_t a = 0; a < open[s].size(); ++a)
            if (open[s][a]) expanded_.insert(QStringLiteral("%1:%2").arg(s).arg(a));
    save();
    refresh();
    select({to.set, to.action, -1});
}

void ActionsPanel::deleteSelected()
{
    const Pos p = selected();
    if (p.set < 0 || recording_ || playing_) return;
    img::ActionSet& set = sets_[static_cast<size_t>(p.set)];
    if (p.action < 0) {
        sets_.erase(sets_.begin() + p.set);
        select({std::min(p.set, static_cast<int>(sets_.size()) - 1), -1, -1});
    } else if (p.step < 0) {
        set.actions.erase(set.actions.begin() + p.action);
    } else {
        auto& steps = set.actions[static_cast<size_t>(p.action)].steps;
        steps.erase(steps.begin() + p.step);
    }
    save();
    refresh();
}

void ActionsPanel::duplicateSelected()
{
    const Pos p = selected();
    if (p.set < 0 || recording_ || playing_) return;
    if (p.action < 0) {
        img::ActionSet copy = sets_[static_cast<size_t>(p.set)];
        copy.name += toStd(tr(" copie"));
        sets_.insert(sets_.begin() + p.set + 1, std::move(copy));
        save();
        refresh();
        select({p.set + 1, -1, -1});
        return;
    }
    img::ActionSet& set = sets_[static_cast<size_t>(p.set)];
    if (p.step < 0) {
        img::Action copy = set.actions[static_cast<size_t>(p.action)];
        copy.name += toStd(tr(" copie"));
        copy.functionKey = 0; // une touche ne lance qu'une action
        copy.shift = copy.ctrl = false;
        set.actions.insert(set.actions.begin() + p.action + 1, std::move(copy));
        save();
        refresh();
        select({p.set, p.action + 1, -1});
        return;
    }
    auto& steps = set.actions[static_cast<size_t>(p.action)].steps;
    steps.insert(steps.begin() + p.step + 1, steps[static_cast<size_t>(p.step)]);
    save();
    refresh();
    select({p.set, p.action, p.step + 1});
}

void ActionsPanel::insertMenuItem()
{
    const Pos p = selected();
    if (p.action < 0 || insertDialog_) return;
    auto* dlg = new QDialog(this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setObjectName(QStringLiteral("insertMenuItemDialog"));
    dlg->setWindowTitle(tr("Insérer une commande de menu"));
    auto* v = new QVBoxLayout(dlg);
    insertLabel_ = new QLabel(tr("Commande : Aucune sélection"));
    insertLabel_->setObjectName(QStringLiteral("insertMenuItemLabel"));
    v->addWidget(insertLabel_);
    v->addWidget(new QLabel(tr("Pour enregistrer une commande de menu, choisissez-la à l'aide de la souris.")));
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    v->addWidget(box);
    insertId_.clear();
    insertText_.clear();
    connect(box, &QDialogButtonBox::rejected, dlg, &QDialog::reject);
    connect(box, &QDialogButtonBox::accepted, dlg, [this, dlg, p] {
        if (!insertId_.isEmpty()) {
            img::ActionStep s;
            s.command = toStd(insertId_);
            s.label = toStd(insertText_);
            // Une commande insérée ouvre sa boîte à la lecture, comme dans Photoshop
            s.hasDialog = true;
            s.dialog = true;
            auto& steps = sets_[static_cast<size_t>(p.set)].actions[static_cast<size_t>(p.action)].steps;
            const int at = p.step >= 0 ? p.step + 1 : static_cast<int>(steps.size());
            steps.insert(steps.begin() + at, s);
            recordAt_ = p;
            stepAdded();
            select({p.set, p.action, at});
        }
        dlg->accept();
    });
    // Fermée, la boîte ne relève plus les commandes (elle n'est détruite qu'ensuite)
    connect(dlg, &QDialog::finished, this, [this] {
        insertDialog_.clear();
        insertLabel_ = nullptr;
    });
    insertDialog_ = dlg;
    dlg->show();
}

bool ActionsPanel::insertStop()
{
    const Pos p = selected();
    if (p.action < 0) return false;
    QDialog dlg(this);
    dlg.setObjectName(QStringLiteral("insertStopDialog"));
    dlg.setWindowTitle(tr("Enregistrer un point d'arrêt"));
    auto* v = new QVBoxLayout(&dlg);
    v->addWidget(new QLabel(tr("Message :")));
    auto* message = new QPlainTextEdit;
    message->setObjectName(QStringLiteral("stopMessage"));
    v->addWidget(message);
    auto* allow = new QCheckBox(tr("Autoriser la poursuite"));
    allow->setObjectName(QStringLiteral("stopAllowContinue"));
    v->addWidget(allow);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    v->addWidget(box);
    connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return false;
    img::ActionStep s;
    s.command = img::kActionStopCommand;
    s.label = toStd(tr("Arrêter"));
    s.values = {allow->isChecked() ? "1" : "0", toStd(message->toPlainText())};
    s.details = {toStd(tr("Message : %1").arg(message->toPlainText()))};
    if (allow->isChecked()) s.details.push_back(toStd(tr("Avec poursuite")));
    insertStep(s);
    return true;
}

bool ActionsPanel::insertPath()
{
    const img::Path* path = selected().action >= 0 && chosenPath ? chosenPath() : nullptr;
    if (!path) return false;
    const recorder::Op op = img::atn::pathOp(*path);
    img::ActionStep s;
    s.command = img::kActionPhotoshopStep;
    s.label = toStd(recorder::label(op));
    s.values = {img::atn::value(op)};
    for (const QString& line : recorder::details(op)) s.details.push_back(toStd(line));
    insertStep(s);
    return true;
}

void ActionsPanel::insertStep(const img::ActionStep& step)
{
    const Pos p = selected();
    if (p.action < 0) return;
    auto& steps = sets_[static_cast<size_t>(p.set)].actions[static_cast<size_t>(p.action)].steps;
    const int at = p.step >= 0 ? p.step + 1 : static_cast<int>(steps.size());
    steps.insert(steps.begin() + at, step);
    recordAt_ = p;
    stepAdded();
    select({p.set, p.action, at});
}

void ActionsPanel::clearAll()
{
    sets_.clear();
    save();
    refresh();
}

void ActionsPanel::resetActions(bool append)
{
    std::vector<img::ActionSet> all = append ? sets_ : std::vector<img::ActionSet>();
    for (img::ActionSet& set : libraryDefaults()) {
        // Nom déjà pris : « Aspects 2 »
        const std::string base = set.name;
        const auto taken = [&](const std::string& name) { return std::ranges::any_of(all, [&](const img::ActionSet& s) { return s.name == name; }); };
        for (int n = 2; taken(set.name); ++n) set.name = base + " " + std::to_string(n);
        all.push_back(std::move(set));
    }
    setSets(std::move(all));
}

void ActionsPanel::setSets(std::vector<img::ActionSet> sets)
{
    sets_ = std::move(sets);
    save();
    refresh();
}

bool ActionsPanel::loadActions(const QString& path, bool replace, img::atn::Report* report)
{
    constexpr qint64 kMaxFile = 256 * 1024 * 1024;
    const QFileInfo info(path);
    QFile f(path);
    if (!info.isFile() || info.size() > kMaxFile || !f.open(QIODevice::ReadOnly)) return false;
    const QByteArray bytes = f.readAll();
    const std::span data(reinterpret_cast<const uint8_t*>(bytes.constData()), static_cast<size_t>(bytes.size()));
    std::vector<img::ActionSet> loaded;
    if (img::atn::matches(data)) {
        img::atn::Report found;
        loaded = img::atn::read(data, found);
        if (loaded.empty()) return false;
        // Les étapes traduites portent le nom de leur commande ; les autres gardent celui de Photoshop
        for (img::ActionSet& set : loaded)
            for (img::Action& a : set.actions)
                for (img::ActionStep& s : a.steps) {
                    if (s.command == img::kActionStopCommand) s.label = toStd(tr("Arrêter"));
                    else if (const QString label = commandLabel ? commandLabel(fromStd(s.command)) : QString(); !label.isEmpty()) s.label = toStd(label);
                }
        if (report) *report = std::move(found);
    } else {
        auto read = img::actionsFromJson(bytes.toStdString());
        if (!read) return false;
        loaded = std::move(*read);
    }
    if (replace) sets_.clear();
    sets_.insert(sets_.end(), loaded.begin(), loaded.end());
    save();
    refresh();
    return true;
}

bool ActionsPanel::saveActions(const QString& path, int set, img::atn::Report* report) const
{
    if (set < 0 || set >= static_cast<int>(sets_.size())) return false;
    QByteArray bytes;
    if (path.endsWith(QLatin1String(".atn"), Qt::CaseInsensitive)) {
        img::atn::Report found;
        const std::vector<uint8_t> data = img::atn::write({sets_[static_cast<size_t>(set)]}, found);
        if (data.empty()) return false;
        bytes = QByteArray(reinterpret_cast<const char*>(data.data()), static_cast<qsizetype>(data.size()));
        if (report) *report = std::move(found);
    } else {
        bytes = QByteArray::fromStdString(img::actionsToJson({sets_[static_cast<size_t>(set)]}));
    }
    QSaveFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() && f.commit();
}

bool ActionsPanel::loadFile(const QString& path, bool replace)
{
    img::atn::Report report;
    if (!loadActions(path, replace, &report)) {
        QMessageBox::warning(this, tr("Actions"), tr("Ce fichier ne contient pas d'actions lisibles."));
        return false;
    }
    if (report.kept.empty()) return true;
    QStringList steps;
    for (const auto& k : report.kept) steps << fromStd(k.action) + QStringLiteral(" › ") + fromStd(k.step);
    showSteps(tr("%n étape(s) n'ont pas d'équivalent dans Imagine. Elles sont conservées, et la lecture s'y arrêtera tant qu'elles sont activées.", nullptr,
                 static_cast<int>(steps.size())), steps);
    return true;
}

bool ActionsPanel::saveFile(const QString& path, int set)
{
    img::atn::Report report;
    if (!saveActions(path, set, &report)) {
        QMessageBox::warning(this, tr("Actions"), tr("Impossible d'enregistrer les actions."));
        return false;
    }
    if (report.own.empty()) return true;
    QStringList steps;
    for (const std::string& s : report.own) steps << fromStd(s);
    showSteps(tr("%n étape(s) sont propres à Imagine : Photoshop ne saura pas les exécuter.", nullptr, static_cast<int>(steps.size())), steps);
    return true;
}

void ActionsPanel::showSteps(const QString& message, QStringList steps)
{
    constexpr int kShown = 12;
    const int more = static_cast<int>(steps.size()) - kShown;
    if (more > 0) {
        steps.resize(kShown);
        steps << tr("… et %n autre(s)", nullptr, more);
    }
    QMessageBox box(QMessageBox::Information, tr("Actions"), message, QMessageBox::Ok, this);
    box.setObjectName(QStringLiteral("actionFileReport"));
    box.setTextFormat(Qt::PlainText);
    box.setInformativeText(steps.join(QLatin1Char('\n')));
    box.exec();
}

// ---------------------------------------------------------------- menu du panneau

void ActionsPanel::showMenu(const QPoint& pos)
{
    QMenu menu(this);
    menu.setObjectName(QStringLiteral("actionsMenu"));
    fillMenu(menu);
    menu.exec(tree_->viewport()->mapToGlobal(pos));
}

void ActionsPanel::fillMenu(QMenu& menu)
{
    const Pos p = selected();
    const bool idle = !recording_ && !playing_;
    QAction* mode = menu.addAction(tr("Mode Bouton"), this, [this] { setButtonMode(!buttonMode_); });
    mode->setCheckable(true);
    mode->setChecked(buttonMode_);
    menu.addSeparator();
    menu.addAction(tr("Nouvelle action…"), this, &ActionsPanel::newAction)->setEnabled(idle);
    menu.addAction(tr("Nouvel ensemble…"), this, &ActionsPanel::newSet)->setEnabled(idle);
    menu.addAction(tr("Dupliquer"), this, &ActionsPanel::duplicateSelected)->setEnabled(idle && p.set >= 0);
    menu.addAction(tr("Supprimer"), this, &ActionsPanel::deleteSelected)->setEnabled(idle && p.set >= 0);
    menu.addAction(tr("Exécuter"), this, &ActionsPanel::play)->setEnabled(idle && p.set >= 0);
    menu.addSeparator();
    menu.addAction(tr("Commencer l'enregistrement"), this, &ActionsPanel::startRecording)->setEnabled(idle && p.action >= 0);
    // Enregistrer à nouveau… : rejoue l'action en ouvrant chaque boîte, et garde les nouveaux réglages
    menu.addAction(tr("Enregistrer à nouveau…"), this, [this, p] {
        if (p.action < 0) return;
        img::Action& a = sets_[static_cast<size_t>(p.set)].actions[static_cast<size_t>(p.action)];
        playing_ = rerecord_ = true;
        refreshButtons();
        for (img::ActionStep& s : a.steps) {
            if (!s.enabled || !s.hasDialog || s.command == img::kActionStopCommand) continue;
            stepRefusal_.clear();
            // La boîte s'ouvre avec les anciens réglages et attend ; ses nouveaux réglages remplacent les anciens
            applyPending_ = true;
            applyInteractive_ = true;
            applyValues_ = stepValues ? stepValues(s) : s.values;
            const bool ran = runCommand && runCommand(fromStd(s.command));
            applyPending_ = false;
            if (!ran || pendingCancelled_) break;
            if (!pending_.values.empty()) {
                s.values = pending_.values;
                s.details = pending_.details;
                s.photoshop = img::atn::rewrittenEvent(s); // l'évènement d'origine ne dit plus ces réglages
            }
        }
        playing_ = rerecord_ = false;
        save();
        refresh();
    })->setEnabled(idle && p.action >= 0);
    menu.addAction(tr("Insérer une commande de menu…"), this, &ActionsPanel::insertMenuItem)->setEnabled(p.action >= 0 && !playing_);
    menu.addAction(tr("Insérer un point d'arrêt…"), this, &ActionsPanel::insertStop)->setEnabled(p.action >= 0 && !playing_);
    menu.addAction(tr("Insérer des tracés"), this, &ActionsPanel::insertPath)->setEnabled(p.action >= 0 && !playing_ && chosenPath && chosenPath());
    menu.addSeparator();
    menu.addAction(tr("Options d'action…"), this, &ActionsPanel::actionOptions)->setEnabled(idle && p.action >= 0);
    menu.addAction(tr("Options d'exécution…"), this, &ActionsPanel::playbackOptions);
    menu.addSeparator();
    // Les traits des outils de peinture et de retouche ; Photoshop les laisse de côté par défaut
    QAction* tools = menu.addAction(tr("Permettre l'enregistrement d'outil"), this, [] { setToolRecording(!toolRecording()); });
    tools->setCheckable(true);
    tools->setChecked(toolRecording());
    tools->setEnabled(!playing_);
    menu.addSeparator();
    menu.addAction(tr("Effacer toutes les actions"), this, [this] {
        if (QMessageBox::question(this, tr("Actions"), tr("Supprimer toutes les actions ?"), QMessageBox::Ok | QMessageBox::Cancel) == QMessageBox::Ok) clearAll();
    })->setEnabled(idle);
    menu.addAction(tr("Réinitialiser les actions"), this, [this] {
        QMessageBox box(QMessageBox::Question, tr("Actions"), tr("Remplacer les actions actuelles par les actions par défaut ?"), QMessageBox::NoButton, this);
        QPushButton* ok = box.addButton(tr("OK"), QMessageBox::AcceptRole);
        box.addButton(QMessageBox::Cancel);
        QPushButton* add = box.addButton(tr("Ajouter"), QMessageBox::ActionRole);
        box.exec();
        if (box.clickedButton() == ok) resetActions(false);
        else if (box.clickedButton() == add) resetActions(true);
    })->setEnabled(idle);
    const QString json = tr("Actions Imagine (*.json)"), atn = tr("Actions Photoshop (*.atn)");
    const QString any = tr("Actions (*.atn *.json)");
    menu.addAction(tr("Charger des actions…"), this, [this, any] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Charger"), {}, any);
        if (!path.isEmpty()) loadFile(path, false);
    })->setEnabled(idle);
    menu.addAction(tr("Remplacer les actions…"), this, [this, any] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Remplacer"), {}, any);
        if (!path.isEmpty()) loadFile(path, true);
    })->setEnabled(idle);
    menu.addAction(tr("Enregistrer des actions…"), this, [this, p, json, atn] {
        QString chosen;
        QString path = QFileDialog::getSaveFileName(this, tr("Enregistrer"), fromStd(sets_[static_cast<size_t>(p.set)].name) + QStringLiteral(".atn"),
                                                    atn + QStringLiteral(";;") + json, &chosen);
        if (path.isEmpty()) return;
        const QString answered = path;
        if (chosen == json && path.endsWith(QLatin1String(".atn"), Qt::CaseInsensitive)) path = path.chopped(4) + QStringLiteral(".json");
        else if (QFileInfo(path).suffix().isEmpty()) path += chosen == json ? QStringLiteral(".json") : QStringLiteral(".atn");
        if (mayReplace(this, answered, path)) saveFile(path, p.set);
    })->setEnabled(idle && p.set >= 0 && p.action < 0);
    menu.addSeparator();
    // Bibliothèques d'actions de Photoshop : ses fichiers ne sont pas libres, et PhotoCraft n'en a pas d'équivalent
    for (const QString& lib : {tr("Commandes"), tr("Cadres"), tr("Effets d'image"), tr("Effets de texte"), tr("Production"), tr("Textures"), tr("Actions vidéo")})
        menu.addAction(lib)->setEnabled(false);
}

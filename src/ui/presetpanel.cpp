#include "presetpanel.h"

#include "gradienteditor.h"
#include "gradientpicker.h"
#include "icons.h"
#include "patternpicker.h"

#include <QActionGroup>
#include <QApplication>
#include <QKeyEvent>
#include <QDragMoveEvent>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QPointer>
#include <QScrollBar>
#include <QSettings>
#include <QSlider>
#include <QStackedLayout>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

// Le champ du nom doit tenir même sur une vignette de 20 px.
class GridDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& option, const QModelIndex&) const override
    {
        QRect r = option.rect;
        r.setWidth(std::min(editor->parentWidget()->width(), std::max(160, r.width())));
        r.moveLeft(std::max(0, std::min(r.left(), editor->parentWidget()->width() - r.width())));
        r.setHeight(editor->sizeHint().height());
        editor->setGeometry(r);
    }
};

// La grille et la liste se partagent le modèle, la sélection et les dossiers ouverts. Qt garde ainsi
// ses gestionnaires pour le glisser, l'édition du nom et la sélection multiple, même entre dossiers.
class PresetGrid : public QAbstractItemView {
public:
    explicit PresetGrid(QTreeWidget* list) : list_(list)
    {
        setObjectName(QStringLiteral("presetGrid"));
        setModel(list->model());
        setSelectionModel(list->selectionModel());
        setSelectionMode(list->selectionMode());
        setVerticalScrollMode(ScrollPerPixel);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setDragDropMode(list->dragDropMode());
        setDefaultDropAction(list->defaultDropAction());
        setItemDelegate(new GridDelegate(this));
        setEditTriggers(DoubleClicked | EditKeyPressed);
        connect(list, &QTreeWidget::itemExpanded, this, &PresetGrid::doItemsLayout);
        connect(list, &QTreeWidget::itemCollapsed, this, &PresetGrid::doItemsLayout);
        connect(this, &QAbstractItemView::clicked, this, [this](const QModelIndex& idx) {
            auto* item = list_->itemFromIndex(idx);
            if (!item) return;
            if (item->icon(0).isNull()) item->setExpanded(!item->isExpanded());
            else emit list_->itemClicked(item, 0);
        });
        // Un nom modifiable sur place (dégradés) s'ouvre par setEditTriggers ; un motif se renomme par sa liste
        connect(this, &QAbstractItemView::doubleClicked, this, [this](const QModelIndex& idx) {
            auto* item = list_->itemFromIndex(idx);
            if (item && !item->icon(0).isNull() && !(item->flags() & Qt::ItemIsEditable)) emit list_->itemDoubleClicked(item, 0);
        });
    }

    void reset() override
    {
        cells_.clear();
        QAbstractItemView::reset();
    }

    void doItemsLayout() override
    {
        cells_.clear();
        int y = 0;
        appendFolder(list_->invisibleRootItem(), 0, y);
        verticalScrollBar()->setRange(0, std::max(0, y - viewport()->height()));
        verticalScrollBar()->setPageStep(viewport()->height());
        verticalScrollBar()->setSingleStep(std::max(1, iconSize().height() / 2));
        QAbstractItemView::doItemsLayout();
        viewport()->update();
    }

    QModelIndex indexAt(const QPoint& pos) const override
    {
        const auto at = pos + QPoint(0, verticalOffset());
        for (const Cell& c : cells_) {
            if (c.rect.top() > at.y()) break;
            if (c.rect.contains(at)) return c.index;
        }
        return {};
    }

    QRect visualRect(const QModelIndex& index) const override
    {
        for (const Cell& c : cells_)
            if (c.index == index) return c.rect.translated(0, -verticalOffset());
        return {};
    }

    void scrollTo(const QModelIndex& index, ScrollHint hint) override
    {
        const QRect r = visualRect(index);
        if (r.isEmpty()) return;
        auto* bar = verticalScrollBar();
        const int h = viewport()->height();
        if (hint == PositionAtCenter) bar->setValue(bar->value() + r.center().y() - h / 2);
        else if (hint == PositionAtTop || (hint == EnsureVisible && r.top() < 0)) bar->setValue(bar->value() + r.top());
        else if (hint == PositionAtBottom || r.bottom() >= h) bar->setValue(bar->value() + r.bottom() + 1 - h);
    }

private:
    struct Cell {
        QPersistentModelIndex index;
        QRect rect;
        bool folder;
    };
    QTreeWidget* list_;
    QList<Cell> cells_;
    QPersistentModelIndex dropsAt_;

    void appendFolder(QTreeWidgetItem* parent, int indent, int& y)
    {
        const int edge = std::max(20, iconSize().width()) + 6;
        const int first = std::min(indent, std::max(0, viewport()->width() - edge));
        int x = first;
        for (int i = 0; i < parent->childCount(); ++i) {
            auto* item = parent->child(i);
            const auto idx = list_->indexFromItem(item);
            if (item->icon(0).isNull()) {
                if (x != first) y += edge;
                x = first;
                const int h = std::max(22, fontMetrics().height() + 6);
                cells_.append({idx, {first, y, viewport()->width() - first, h}, true});
                y += h;
                if (item->isExpanded()) appendFolder(item, indent + list_->indentation(), y);
            } else {
                if (x != first && x + edge > viewport()->width()) {
                    x = first;
                    y += edge;
                }
                cells_.append({idx, {x, y, edge, edge}, false});
                x += edge;
            }
        }
        if (x != first) y += edge;
    }

    int horizontalOffset() const override { return 0; }
    int verticalOffset() const override { return verticalScrollBar()->value(); }
    bool isIndexHidden(const QModelIndex& idx) const override { return visualRect(idx).isEmpty(); }

    void resizeEvent(QResizeEvent* e) override
    {
        QAbstractItemView::resizeEvent(e);
        doItemsLayout();
    }

    void paintEvent(QPaintEvent* e) override
    {
        QPainter p(viewport());
        for (const auto& c : cells_) {
            const QRect r = c.rect.translated(0, -verticalOffset());
            if (r.top() > e->rect().bottom()) break;
            if (!c.index.isValid() || !e->rect().intersects(r)) continue;
            const bool selected = selectionModel()->isSelected(c.index);
            const QColor accent = palette().color(QPalette::Highlight);
            if (c.folder) {
                if (selected) p.fillRect(r, accent);
                QStyleOption opt;
                opt.initFrom(this);
                opt.rect = QRect(r.x(), r.center().y() - 7, 14, 14);
                const bool open = list_->isExpanded(c.index);
                style()->drawPrimitive(open ? QStyle::PE_IndicatorArrowDown : QStyle::PE_IndicatorArrowRight, &opt, &p, this);
                p.setPen(palette().color(selected ? QPalette::HighlightedText : QPalette::Text));
                p.drawText(r.adjusted(18, 0, -2, 0), Qt::AlignVCenter | Qt::AlignLeft, c.index.data().toString());
            } else {
                const auto icon = qvariant_cast<QIcon>(c.index.data(Qt::DecorationRole));
                icon.paint(&p, r.adjusted(3, 3, -3, -3));
                if (selected) {
                    p.setPen(QPen(accent, 2));
                    p.drawRect(r.adjusted(1, 1, -1, -1));
                }
            }
            if (hasFocus() && currentIndex() == c.index) {
                p.setPen(QPen(palette().color(QPalette::Text), 1, Qt::DotLine));
                p.drawRect(r.adjusted(2, 2, -2, -2));
            }
        }
        // Où tombera le dossier glissé
        if (state() != DraggingState || !dropsAt_.isValid() || dropIndicatorPosition() == OnViewport) return;
        const QRect r = visualRect(dropsAt_);
        const int y = dropIndicatorPosition() == BelowItem ? r.bottom() : r.top();
        p.setPen(QPen(palette().color(QPalette::Highlight), 2));
        p.drawLine(r.left(), y, viewport()->width(), y);
    }

    void dragMoveEvent(QDragMoveEvent* e) override
    {
        QAbstractItemView::dragMoveEvent(e);
        dropsAt_ = e->isAccepted() ? indexAt(e->position().toPoint()) : QModelIndex();
        viewport()->update();
    }

    QModelIndex moveCursor(CursorAction action, Qt::KeyboardModifiers) override
    {
        if (cells_.empty()) return {};
        const auto idx = currentIndex();
        const int n = static_cast<int>(cells_.size());
        int i = 0;
        while (i < n && cells_[i].index != idx) ++i;
        if (i == n || action == MoveHome) return cells_.first().index;
        if (action == MoveEnd) return cells_.last().index;
        const bool back = action == MoveLeft || action == MovePrevious || action == MoveUp || action == MovePageUp;
        const int step = back ? -1 : 1;
        const Cell& c = cells_[i];
        if (action == MoveLeft || action == MoveRight) {
            if (c.folder && list_->isExpanded(idx) == back) {
                list_->setExpanded(idx, !back);
                return idx;
            }
        } else if (action != MoveNext && action != MovePrevious) {
            const int distance = action == MovePageUp || action == MovePageDown ? viewport()->height() : 1;
            const int target = c.rect.top() + step * distance;
            int candidate = i;
            for (int j = i + step; j >= 0 && j < n; j += step) {
                const auto& r = cells_[j].rect;
                if (r.top() == c.rect.top()) continue;
                if (candidate == i || r.top() != cells_[candidate].rect.top() ||
                    std::abs(r.center().x() - c.rect.center().x()) < std::abs(cells_[candidate].rect.center().x() - c.rect.center().x())) candidate = j;
                if ((r.top() - target) * step >= 0 && (j + step < 0 || j + step >= n || cells_[j + step].rect.top() != r.top())) break;
            }
            return cells_[candidate].index;
        }
        return cells_[std::clamp(i + step, 0, n - 1)].index;
    }

    void setSelection(const QRect& rect, QItemSelectionModel::SelectionFlags flags) override
    {
        const auto area = rect.normalized().translated(0, verticalOffset());
        QItemSelection selection;
        for (const auto& cell : cells_)
            if (area.intersects(cell.rect) && (cell.index.flags() & Qt::ItemIsSelectable)) selection.select(cell.index, cell.index);
        selectionModel()->select(selection, flags);
    }

    QRegion visualRegionForSelection(const QItemSelection& selection) const override
    {
        QRegion area;
        for (const Cell& c : cells_)
            if (selection.contains(c.index)) area += c.rect.translated(0, -verticalOffset());
        return area;
    }

    bool event(QEvent* e) override
    {
        if (state() != EditingState && (e->type() == QEvent::ShortcutOverride || e->type() == QEvent::KeyPress)) {
            const auto* key = static_cast<QKeyEvent*>(e);
            if (!key->modifiers() && (key->key() == Qt::Key_F2 || key->key() == Qt::Key_Delete || key->key() == Qt::Key_Backspace)) {
                if (key->key() == Qt::Key_F2 && (currentIndex().flags() & Qt::ItemIsEditable)) {
                    e->accept();
                    if (e->type() == QEvent::KeyPress && !key->isAutoRepeat()) edit(currentIndex());
                    return true;
                }
                return QApplication::sendEvent(list_, e);
            }
        }
        return QAbstractItemView::event(e);
    }
};
} // namespace

QMimeData* presetFolderMime(const char* type, int from)
{
    auto* data = new QMimeData;
    data->setData(QLatin1String(type), QByteArray::number(from));
    return data;
}

int presetFolderFrom(const char* type, const QMimeData* data)
{
    bool ok = false;
    const int from = data ? data->data(QLatin1String(type)).toInt(&ok) : -1;
    return ok ? from : -1;
}

int presetFolderPlace(const QTreeWidget* list, QTreeWidgetItem* parent, int index)
{
    if (!parent) return index < 0 ? list->topLevelItemCount() : index;
    const bool inside = parent->parent() || index >= 0;
    while (parent->parent()) parent = parent->parent();
    return list->indexOfTopLevelItem(parent) + (inside ? 1 : 0);
}

PresetPanel::PresetPanel(GradientPicker* gradients) : PresetPanel(gradients, true) {}
PresetPanel::PresetPanel(PatternPicker* patterns) : PresetPanel(patterns, false) {}

void PresetPanel::fillMenu(QMenu& menu)
{
    if (auto* gradients = qobject_cast<GradientPicker*>(list_)) gradients->fillMenu(menu, active_);
    else static_cast<PatternPicker*>(list_)->fillMenu(menu);
}

PresetPanel::PresetPanel(QTreeWidget* list, bool gradients) : list_(list)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);
    auto* views = new QStackedLayout;
    auto* grid = new PresetGrid(list);
    views->addWidget(grid);
    views->addWidget(list);
    layout->addLayout(views, 1);
    grid->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(grid, &QWidget::customContextMenuRequested, this, [=, this](QPoint at) {
        const auto idx = grid->indexAt(at);
        if (!idx.isValid() && !qobject_cast<GradientPicker*>(list_)) return; // sous les motifs : aucun menu (PhotoCraft #31575)
        if (idx.isValid() && !grid->selectionModel()->isSelected(idx)) grid->setCurrentIndex(idx);
        QMenu menu(this);
        fillMenu(menu);
        menu.exec(grid->viewport()->mapToGlobal(at));
    });

    auto* footer = footer_ = new QHBoxLayout;
    footer->setContentsMargins(4, 0, 4, 2);
    footer->setSpacing(2);
    layout->addLayout(footer);
    const auto button = [footer](const QString& name, const QString& icon, const QString& title) {
        auto* b = new QToolButton;
        b->setObjectName(name);
        b->setIcon(icons::get(icon));
        b->setText(title);
        b->setToolTip(title);
        b->setAutoRaise(true);
        b->setCheckable(true);
        b->setAutoExclusive(true);
        footer->addWidget(b);
        return b;
    };
    auto* tiles = button(QStringLiteral("presetGridMode"), QStringLiteral("layout-grid"), tr("Grille"));
    auto* rows = button(QStringLiteral("presetListMode"), QStringLiteral("list"), tr("Liste"));
    tiles->setChecked(true);
    auto* size = new QSlider(Qt::Horizontal);
    size->setObjectName(QStringLiteral("presetSize"));
    size->setToolTip(tr("Taille des vignettes"));
    size->setAccessibleName(size->toolTip());
    size->setRange(20, 96);
    size->setSingleStep(6);
    size->setPageStep(6);
    size->setValue(40);
    footer->addWidget(size, 1);
    const auto updateView = [=, this] {
        const bool asList = rows->isChecked();
        const int edge = size->value();
        // Dégradés horizontaux au format 32 × 18 en liste, diagonaux en grille.
        list->setIconSize({edge, asList && gradients ? qRound(edge * 18.0 / 32.0) : edge});
        grid->setIconSize({edge, edge});
        active_ = asList ? static_cast<QAbstractItemView*>(list) : grid;
        views->setCurrentWidget(active_);
        setFocusProxy(active_);
        if (!asList) grid->doItemsLayout();
        if (active_->currentIndex().isValid()) active_->scrollTo(active_->currentIndex());
    };
    connect(rows, &QToolButton::toggled, this, updateView);
    connect(size, &QSlider::valueChanged, this, updateView);
    updateView();
}

QToolButton* PresetPanel::footerButton(const QString& name, const QString& icon, const QString& title)
{
    auto* b = new QToolButton;
    b->setObjectName(name);
    b->setIcon(icons::get(icon));
    b->setToolTip(title);
    b->setAccessibleName(title);
    b->setAutoRaise(true);
    footer_->addWidget(b);
    return b;
}

void PresetPanel::addGradientButtons(std::function<img::GradientPreset()> current)
{
    auto* gradients = static_cast<GradientPicker*>(list_);
    findChild<QSlider*>(QStringLiteral("presetSize"))->setMinimumWidth(30);
    connect(footerButton(QStringLiteral("presetNewGroup"), QStringLiteral("folder"), tr("Créer un groupe")), &QToolButton::clicked, this, [=, this] {
        GradientStore::instance().append({{tr("Groupe").toStdString(), {}, {}}});
        gradients->setCurrentItem(gradients->topLevelItem(gradients->topLevelItemCount() - 1));
        active_->scrollTo(active_->currentIndex());
    });
    connect(footerButton(QStringLiteral("presetNew"), QStringLiteral("square-plus"), tr("Créer un dégradé")), &QToolButton::clicked, this, [=, this] {
        gradients->showPreset(GradientStore::instance().add(current(), {}));
        active_->scrollTo(active_->currentIndex());
        active_->edit(active_->currentIndex());
    });
    auto* remove = footerButton(QStringLiteral("presetDelete"), QStringLiteral("trash-2"), tr("Supprimer"));
    connect(remove, &QToolButton::clicked, this, [gradients] { gradients->deleteRow(); });
    // Un dégradé, pas un groupe
    const auto refresh = [=] { remove->setEnabled(gradients->selectedPreset().has_value()); };
    connect(gradients, &QTreeWidget::currentItemChanged, this, refresh);
    connect(&GradientStore::instance(), &GradientStore::changed, this, refresh);
    refresh();
}

QToolButton* PresetPanel::addPatternButtons()
{
    auto* patterns = static_cast<PatternPicker*>(list_);
    findChild<QSlider*>(QStringLiteral("presetSize"))->setMinimumWidth(30);
    connect(footerButton(QStringLiteral("presetNewGroup"), QStringLiteral("folder"), tr("Créer un groupe")), &QToolButton::clicked, this, [=, this] {
        patterns->setCurrentItem(patterns->topLevelItem(PatternLibrary::instance().newGroup()));
        active_->scrollTo(active_->currentIndex());
    });
    auto* create = footerButton(QStringLiteral("presetNew"), QStringLiteral("square-plus"), tr("Créer un motif"));
    connect(create, &QToolButton::clicked, patterns, &PatternPicker::newRequested);
    auto* remove = footerButton(QStringLiteral("presetDelete"), QStringLiteral("trash-2"), tr("Supprimer"));
    connect(remove, &QToolButton::clicked, patterns, &PatternPicker::deleteSelected);
    const auto refresh = [=] { remove->setEnabled(patterns->hasSelectedPatterns() || patterns->selectedGroup() >= 0); };
    connect(patterns, &QTreeWidget::itemSelectionChanged, this, refresh);
    connect(&PatternLibrary::instance(), &PatternLibrary::changed, this, refresh);
    refresh();
    return create;
}

void PresetPanel::setLook(int look)
{
    auto* tiles = findChild<QToolButton*>(QStringLiteral("presetGridMode"));
    auto* rows = findChild<QToolButton*>(QStringLiteral("presetListMode"));
    auto* size = findChild<QSlider*>(QStringLiteral("presetSize"));
    for (QWidget* w : std::initializer_list<QWidget*>{tiles, rows, size}) w->hide();
    const bool grid = look == 1 || look == 2;
    size->setValue(look == 2 ? 80 : 40);
    (grid ? tiles : rows)->setChecked(true);
    if (!grid) list_->setIconSize(look == 0 ? QSize(0, 0) : look == 4 ? QSize(128, 36) : QSize(96, 18));
}

GradientPickerBox::GradientPickerBox(GradientPicker* picker, QMenu* popup, const QString& key, const QString& prefix, const std::function<void()>& create)
{
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(4, 4, 4, 4);
    column->setSpacing(4);
    auto* bar = new QHBoxLayout;
    bar->addStretch();
    column->addLayout(bar);
    auto* gear = new QToolButton;
    gear->setObjectName(prefix + QStringLiteral("Gear"));
    gear->setIcon(icons::get(QStringLiteral("settings")));
    gear->setToolTip(tr("Options de dégradé"));
    gear->setAccessibleName(gear->toolTip());
    gear->setAutoRaise(true);
    gear->setPopupMode(QToolButton::InstantPopup);
    bar->addWidget(gear);
    auto* add = new QToolButton;
    add->setObjectName(prefix + QStringLiteral("New"));
    add->setIcon(icons::get(QStringLiteral("plus")));
    add->setToolTip(tr("Nouveau dégradé prédéfini…"));
    add->setAccessibleName(add->toolTip());
    add->setAutoRaise(true);
    bar->addWidget(add);
    connect(add, &QToolButton::clicked, this, create);
    auto* presets = new PresetPanel(picker);
    column->addWidget(presets, 1);
    setFocusProxy(presets);
    const int look = std::clamp(QSettings().value(key, 3).toInt(), 0, 4);
    presets->setLook(look);

    auto* menu = new QMenu(gear);
    gear->setMenu(menu);
    // La question se pose sur la fenêtre : la liste, une fenêtre surgissante, se ferme d'abord
    const auto row = [=, this](const QString& text, const char* name, const std::function<void(QWidget*)>& run) {
        auto* a = menu->addAction(text, this, [popup, run] {
            const QPointer<QWidget> owner = popup->parentWidget() ? popup->parentWidget()->window() : nullptr;
            popup->close();
            run(owner);
        });
        a->setObjectName(prefix + QLatin1String(name));
        return a;
    };
    menu->addAction(tr("Nouveau dégradé prédéfini…"), this, create)->setObjectName(prefix + QStringLiteral("NewRow"));
    menu->addSeparator();
    auto* rename = row(tr("Renommer le dégradé…"), "Rename", [picker](QWidget* owner) { picker->renameSelected(owner); });
    auto* remove = row(tr("Supprimer le dégradé…"), "Delete", [picker](QWidget* owner) { picker->deleteRow(owner); });
    menu->addSeparator();
    auto* looks = new QActionGroup(menu);
    const QString names[] = {tr("Texte seul"), tr("Petite vignette"), tr("Grande vignette"), tr("Petite liste"), tr("Grande liste")};
    for (int k = 0; k < 5; ++k) {
        auto* a = menu->addAction(names[k], this, [presets, key, k] {
            QSettings().setValue(key, k);
            presets->setLook(k);
        });
        a->setObjectName(prefix + QStringLiteral("View%1").arg(k));
        a->setCheckable(true);
        a->setChecked(k == look);
        looks->addAction(a);
    }
    menu->addSeparator();
    row(tr("Ajouter les dégradés par défaut…"), "Defaults", [](QWidget* owner) { GradientPicker::askAppendDefaults(owner); });
    row(tr("Importer des dégradés…"), "Import", [](QWidget* owner) { importGradientsFile(owner); });
    auto* save = row(tr("Exporter les dégradés sélectionnés…"), "Export", [picker](QWidget* owner) { picker->exportSelected(owner); });
    connect(menu, &QMenu::aboutToShow, this, [=] {
        const bool chosen = picker->selectedPreset().has_value();
        for (QAction* a : {rename, remove, save}) a->setEnabled(chosen);
    });
}

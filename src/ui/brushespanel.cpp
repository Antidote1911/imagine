#include "brushespanel.h"

#include "scaledslider.h"
#include "icons.h"
#include "newbrushdialog.h"
#include "presetnames.h"
#include "toolstate.h"
#include "toolsettings.h"
#include "brushsettingspanel.h"
#include "core/psd/abr.h"
#include "presetguard.h"

#include <QActionGroup>
#include <QCoreApplication>
#include <QContextMenuEvent>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QSaveFile>
#include <QSet>

#include <QHBoxLayout>
#include <QHeaderView>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QSettings>
#include <QPixmap>
#include <QPushButton>
#include <QScrollBar>
#include <QSlider>
#include <QSpinBox>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <cmath>

// Vignette d'une forme : la pointe (réduite à la vignette), puis un court trait en S, gris clair sur transparent
QPixmap brushPresetThumbnail(const img::BrushSettings& preset, int w, int h)
{
    img::BrushSettings b = preset;
    b.seed = 7;
    b.opacity = 1;
    b.flow = std::max(b.flow, 0.3f);
    b.mode = img::BlendMode::Normal;
    b.buildUp = false;
    b.smoothing.amount = 0;
    img::Plane plane;
    // La pointe, à gauche
    img::BrushSettings tip = b;
    tip.size = std::min(b.size, static_cast<float>(h - 4));
    tip.shapeDynamics.enabled = tip.scattering.enabled = tip.transfer.enabled = tip.colorDynamics.enabled = false;
    tip.texture.enabled = tip.dualBrush.enabled = tip.pose.enabled = false;
    {
        img::BrushStroke s(plane, tip, {220, 220, 220, 255}, false, {0, 0, h, h});
        s.begin(static_cast<float>(h) / 2, static_cast<float>(h) / 2, 1);
    }
    // Le trait, à droite : pression croissante puis décroissante
    b.resizeWithDual(std::min(b.size, static_cast<float>(h) * 0.6f));
    b.dualBrush.size = std::max(b.dualBrush.size, 1.0f);
    img::BrushStroke stroke(plane, b, {220, 220, 220, 255}, false, {h + 4, 0, w - h - 4, h});
    const int n = 40;
    const auto at = [&](int i) {
        const float t = static_cast<float>(i) / n;
        return std::pair{static_cast<float>(h + 10) + t * static_cast<float>(w - h - 20), static_cast<float>(h) / 2 + std::sin(t * 6.2832f) * static_cast<float>(h) / 5};
    };
    const auto pressure = [&](int i) { return std::sin(static_cast<float>(i) / n * 3.1416f) * 0.9f + 0.1f; };
    stroke.aimFirst(); // le trait bouge : son premier tampon est déjà tourné
    stroke.begin(at(0).first, at(0).second, pressure(0));
    const std::vector<double> times = b.spacingEnabled ? std::vector<double>() : [&] {
        std::vector<std::array<float, 2>> points;
        for (int i = 0; i <= n; ++i) points.push_back({at(i).first, at(i).second});
        return img::previewTimes(points, b.size);
    }();
    for (int i = 1; i <= n; ++i) {
        img::PenPose pose;
        if (!times.empty()) pose.ms = times[static_cast<size_t>(i)];
        stroke.lineTo(at(i).first, at(i).second, pressure(i), pose);
    }
    QImage image(w, h, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < h; ++y) {
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const img::Rgba8 p = plane.pixels.pixel(x, y);
            line[x] = qRgba(p.r, p.g, p.b, p.a);
        }
    }
    return QPixmap::fromImage(image);
}

QPixmap brushTipThumbnail(const img::BrushSettings& preset, int side, const QColor& ink)
{
    img::BrushSettings tip = preset;
    tip.seed = 7;
    tip.opacity = tip.flow = 1;
    tip.mode = img::BlendMode::Normal;
    tip.buildUp = false;
    tip.smoothing.amount = 0;
    tip.size = std::min(tip.size, static_cast<float>(side - 4));
    tip.shapeDynamics.enabled = tip.scattering.enabled = tip.transfer.enabled = tip.colorDynamics.enabled = false;
    tip.texture.enabled = tip.dualBrush.enabled = tip.pose.enabled = false;
    img::Plane plane;
    img::BrushStroke(plane, tip, {static_cast<uint8_t>(ink.red()), static_cast<uint8_t>(ink.green()), static_cast<uint8_t>(ink.blue()), 255}, false, {0, 0, side, side})
        .begin(static_cast<float>(side) / 2, static_cast<float>(side) / 2, 1);
    QImage image(side, side, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x) {
            const img::Rgba8 p = plane.pixels.pixel(x, y);
            reinterpret_cast<QRgb*>(image.scanLine(y))[x] = qRgba(p.r, p.g, p.b, p.a);
        }
    return QPixmap::fromImage(image);
}

namespace {
const auto kGridView = QStringLiteral("brushes/gridView"), kGridSide = QStringLiteral("brushes/gridThumbnail");
constexpr int kSmallTip = 32, kLargeTip = 96;
constexpr int kFolderPath = Qt::UserRole + 1;
constexpr int kChip = Qt::UserRole + 2; // la couleur enregistrée avec la forme

// Une forme faite avec « Inclure la couleur » finit sa ligne par un carré de cette couleur (PhotoCraft #28238)
class ColorChipDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QStyledItemDelegate::paint(p, option, index);
        const auto color = index.data(kChip).value<QColor>();
        if (!color.isValid()) return;
        const QRect chip = QStyle::alignedRect(option.direction, Qt::AlignRight | Qt::AlignVCenter, {14, 14}, option.rect.adjusted(4, 0, -4, 0));
        p->save();
        p->setPen(option.palette.color(QPalette::Mid));
        p->setBrush(color);
        p->drawRect(chip.adjusted(0, 0, -1, -1));
        p->restore();
    }
};

// Les dossiers fermés de cette liste, gardés d'une séance à l'autre ; au départ, les quatre groupes intégrés (PhotoCraft #27093)
QString foldersKey(const QTreeWidget* list) { return QStringLiteral("brushes/closed/") + list->objectName(); }

QStringList closedFolders(const QTreeWidget* list)
{
    const QSettings settings;
    if (settings.contains(foldersKey(list))) return settings.value(foldersKey(list)).toStringList();
    QStringList out;
    for (const std::string& group : img::brushPresetGroups()) out << QString::fromStdString(group);
    return out;
}

// La première forme sous une ligne, ou elle-même
int firstBrush(const QTreeWidgetItem* item)
{
    while (item && !item->data(0, Qt::UserRole).isValid()) item = item->child(0);
    return item ? item->data(0, Qt::UserRole).toInt() : -1;
}

QString folderKey(const QTreeWidgetItem* item) { return item->data(0, kFolderPath).toStringList().join(QChar(0x1f)); }

class BrushList final : public QTreeWidget {
public:
    std::function<void(QTreeWidgetItem*, QPoint)> menu; // clic droit sur une ligne, ou touche Menu ; rien sous les lignes (PhotoCraft #27165)

    // Glisser-déposer (PhotoCraft #17658) : ranger les formes et les dossiers
    void allowMoves()
    {
        setDragEnabled(true);
        viewport()->setAcceptDrops(true);
        setDragDropMode(QAbstractItemView::DragDrop);
        setDefaultDropAction(Qt::CopyAction);
        setDropIndicatorShown(true);
    }

    // Vue en grille (PhotoCraft, PresetView::Grid) : les en-têtes des groupes sur toute la largeur, et sous chacun une case par
    // forme, sa pointe au-dessus de sa taille. Les lignes, leur choix, leurs menus et leur recherche restent ceux de l'arbre
    static constexpr int kHeader = 26, kArrow = 22;
    bool grid() const { return grid_; }
    int side() const { return side_; }
    void setGrid(bool on, int side)
    {
        if (on == grid_ && side == side_) return;
        grid_ = on;
        side_ = side;
        tips_.clear();
        setVerticalScrollMode(on ? ScrollPerPixel : ScrollPerItem);
        doItemsLayout();
        if (currentIndex().isValid()) scrollTo(currentIndex());
    }
    QPixmap tip(int brush) const
    {
        QPixmap& kept = tips_[brush];
        if (const img::BrushPreset* p = kept.isNull() ? BrushLibrary::instance().at(brush) : nullptr) kept = brushTipThumbnail(p->brush, side_);
        return kept;
    }

    QRect visualRect(const QModelIndex& index) const override
    {
        if (!grid_) return QTreeWidget::visualRect(index);
        const int at = cellOf(index);
        return at < 0 ? QRect() : shown(at);
    }
    QModelIndex indexAt(const QPoint& p) const override
    {
        if (!grid_) return QTreeWidget::indexAt(p);
        layOut();
        for (size_t i = 0; i < cells_.size(); ++i)
            if (shown(static_cast<int>(i)).contains(p)) return cells_[i].index;
        return {};
    }
    void scrollTo(const QModelIndex& index, ScrollHint hint = EnsureVisible) override
    {
        if (!grid_) return QTreeWidget::scrollTo(index, hint);
        for (QModelIndex up = index.parent(); up.isValid(); up = up.parent())
            if (!isExpanded(up)) expand(up);
        const int at = cellOf(index);
        if (at < 0) return;
        const QRect r = cells_[static_cast<size_t>(at)].rect;
        const int page = viewport()->height(), now = verticalScrollBar()->value();
        int to = now;
        if (hint == PositionAtTop) to = r.top();
        else if (hint == PositionAtBottom) to = r.bottom() + 1 - page;
        else if (hint == PositionAtCenter) to = r.center().y() - page / 2;
        else if (r.top() < now) to = r.top();
        else if (r.bottom() >= now + page) to = std::min(r.top(), r.bottom() + 1 - page);
        verticalScrollBar()->setValue(to);
    }
    void doItemsLayout() override
    {
        dirty_ = true;
        QTreeWidget::doItemsLayout();
    }
    void reset() override
    {
        dirty_ = true;
        tips_.clear();
        QTreeWidget::reset();
    }

protected:
    struct Cell {
        QModelIndex index;
        QRect rect; // sans le défilement
        bool header;
    };
    void layOut() const
    {
        const_cast<BrushList*>(this)->executeDelayedItemsLayout(); // une recherche vient de masquer des lignes
        if (!dirty_) return;
        dirty_ = false;
        cells_.clear();
        places_.clear();
        const int width = viewport()->width(), w = side_ + 8, h = side_ + fontMetrics().height() + 6;
        int y = 0, x = 0, left = 0;
        bool row = false;
        const auto close = [&] {
            if (std::exchange(row, false)) y += h;
        };
        const auto add = [&](const QTreeWidgetItem* item, QRect rect, bool header) {
            const QModelIndex index = indexFromItem(item);
            places_.insert(index, static_cast<int>(cells_.size()));
            cells_.push_back({index, rect, header});
        };
        const auto walk = [&](const auto& self, const QTreeWidgetItem* parent, int depth) -> void {
            for (int i = 0; i < parent->childCount(); ++i) {
                const QTreeWidgetItem* item = parent->child(i);
                if (item->isHidden()) continue;
                if (isFolder(item)) {
                    close();
                    add(item, {12 * depth, y, std::max(1, width - 12 * depth), kHeader}, true);
                    y += kHeader;
                    if (item->isExpanded()) self(self, item, depth + 1);
                    close();
                    continue;
                }
                if (row && x + w > width) close();
                if (!row) row = true, x = left = 12 * std::max(0, depth - 1) + 2;
                add(item, {x, y, w, h}, false);
                x += w;
            }
        };
        walk(walk, invisibleRootItem(), 0);
        close();
        height_ = y;
    }
    QRect shown(int at) const { return cells_[static_cast<size_t>(at)].rect.translated(0, -verticalScrollBar()->value()); }
    int cellOf(const QModelIndex& index) const
    {
        layOut();
        return places_.value(index, -1);
    }

    int horizontalOffset() const override { return grid_ ? 0 : QTreeWidget::horizontalOffset(); }
    int verticalOffset() const override { return grid_ ? verticalScrollBar()->value() : QTreeWidget::verticalOffset(); }
    void rowsInserted(const QModelIndex& parent, int first, int last) override
    {
        dirty_ = true;
        QTreeWidget::rowsInserted(parent, first, last);
        dirty_ = true;
    }
    void rowsAboutToBeRemoved(const QModelIndex& parent, int first, int last) override
    {
        QTreeWidget::rowsAboutToBeRemoved(parent, first, last);
        dirty_ = true;
    }
    void updateGeometries() override
    {
        if (!grid_) return QTreeWidget::updateGeometries();
        dirty_ = true;
        if (measuring_) return; // la barre qui apparaît rétrécit la vue
        measuring_ = true;
        for (int pass = 0; pass < 2; ++pass) { // avec sa barre, puis à la largeur qui reste
            dirty_ = true;
            layOut();
            verticalScrollBar()->setPageStep(viewport()->height());
            verticalScrollBar()->setSingleStep(24);
            verticalScrollBar()->setRange(0, std::max(0, height_ - viewport()->height()));
        }
        horizontalScrollBar()->setRange(0, 0);
        measuring_ = false;
        QAbstractItemView::updateGeometries();
    }
    void scrollContentsBy(int dx, int dy) override
    {
        if (!grid_) return QTreeWidget::scrollContentsBy(dx, dy);
        viewport()->update();
    }
    void paintEvent(QPaintEvent* event) override
    {
        if (!grid_) return QTreeWidget::paintEvent(event);
        layOut();
        QPainter p(viewport());
        QStyleOptionViewItem base;
        initViewItemOption(&base);
        for (size_t i = 0; i < cells_.size(); ++i) {
            const QRect r = shown(static_cast<int>(i));
            if (!r.intersects(event->rect())) continue;
            QStyleOptionViewItem option = base;
            option.rect = r;
            option.state.setFlag(QStyle::State_Selected, selectionModel()->isSelected(cells_[i].index));
            option.state.setFlag(QStyle::State_HasFocus, hasFocus() && cells_[i].index == currentIndex());
            option.state.setFlag(QStyle::State_Open, cells_[i].header && isExpanded(cells_[i].index));
            itemDelegate()->paint(&p, option, cells_[i].index);
        }
        if (dropOn_.isValid()) { // un trait de ce côté de la case, un cadre autour d'un en-tête
            const QRect r = visualRect(dropOn_);
            p.setPen(QPen(palette().color(QPalette::Text), 2));
            if (dropWhere_ == OnItem) p.drawRect(r.adjusted(1, 1, -1, -1));
            else p.drawLine(dropWhere_ == AboveItem ? r.topLeft() + QPoint(1, 2) : r.topRight() + QPoint(0, 2), dropWhere_ == AboveItem ? r.bottomLeft() + QPoint(1, -2) : r.bottomRight() + QPoint(0, -2));
        }
    }
    // Les places de QTreeView ne connaissent que des lignes : la grille va droit à la vue de base
    bool viewportEvent(QEvent* event) override { return grid_ ? QAbstractItemView::viewportEvent(event) : QTreeWidget::viewportEvent(event); }
    void mousePressEvent(QMouseEvent* event) override
    {
        if (!grid_) return QTreeWidget::mousePressEvent(event);
        const QModelIndex on = indexAt(event->position().toPoint());
        const int at = on.isValid() ? cellOf(on) : -1;
        if (event->button() == Qt::LeftButton && at >= 0 && cells_[static_cast<size_t>(at)].header && event->position().x() < shown(at).left() + kArrow) {
            setExpanded(on, !isExpanded(on));
            return event->accept();
        }
        QAbstractItemView::mousePressEvent(event);
    }
    void mouseMoveEvent(QMouseEvent* event) override { grid_ ? QAbstractItemView::mouseMoveEvent(event) : QTreeWidget::mouseMoveEvent(event); }
    void mouseReleaseEvent(QMouseEvent* event) override { grid_ ? QAbstractItemView::mouseReleaseEvent(event) : QTreeWidget::mouseReleaseEvent(event); }
    void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        if (!grid_) return QTreeWidget::mouseDoubleClickEvent(event);
        const QModelIndex on = indexAt(event->position().toPoint());
        if (const int at = on.isValid() ? cellOf(on) : -1; at >= 0 && cells_[static_cast<size_t>(at)].header && event->position().x() < shown(at).left() + kArrow) return mousePressEvent(event);
        QAbstractItemView::mouseDoubleClickEvent(event);
    }
    void setSelection(const QRect& rect, QItemSelectionModel::SelectionFlags command) override
    {
        if (!grid_) return QTreeWidget::setSelection(rect, command);
        // De la case du départ à celle de l'arrivée, dans l'ordre des formes ; sans l'une d'elles, celles que le cadre touche
        const QModelIndex from = indexAt(rect.topLeft()), to = indexAt(rect.bottomRight());
        QItemSelection picked;
        if (from.isValid() && to.isValid()) {
            const auto [a, b] = std::minmax({cellOf(from), cellOf(to)});
            for (int i = a; i <= b; ++i) picked.select(cells_[static_cast<size_t>(i)].index, cells_[static_cast<size_t>(i)].index);
        } else {
            layOut();
            for (size_t i = 0; i < cells_.size(); ++i)
                if (shown(static_cast<int>(i)).intersects(rect.normalized())) picked.select(cells_[i].index, cells_[i].index);
        }
        selectionModel()->select(picked, command);
    }
    QRegion visualRegionForSelection(const QItemSelection& selection) const override
    {
        if (!grid_) return QTreeWidget::visualRegionForSelection(selection);
        QRegion out;
        for (const QModelIndex& index : selection.indexes()) out += visualRect(index);
        return out & viewport()->rect();
    }
    QModelIndex moveCursor(CursorAction action, Qt::KeyboardModifiers modifiers) override
    {
        if (!grid_) return QTreeWidget::moveCursor(action, modifiers);
        layOut();
        if (cells_.empty()) return {};
        const int last = static_cast<int>(cells_.size()) - 1, now = cellOf(currentIndex());
        if (now < 0) return cells_.front().index;
        const Cell cell = cells_[static_cast<size_t>(now)];
        const auto at = [&](int i) { return cells_[static_cast<size_t>(std::clamp(i, 0, last))].index; };
        // La case la plus proche de la même colonne, à cette distance au-dessus ou en dessous
        const auto across = [&](int distance) {
            int found = now;
            double best = 1e9;
            for (int i = 0; i <= last; ++i) {
                const QRect r = cells_[static_cast<size_t>(i)].rect;
                if (distance < 0 ? r.bottom() >= cell.rect.top() : r.top() <= cell.rect.bottom()) continue;
                const double dy = std::abs(r.center().y() - cell.rect.center().y() - distance);
                const double dx = r.contains(cell.rect.center().x(), r.center().y()) ? 0 : std::abs(r.center().x() - cell.rect.center().x());
                if (const double d = dy * 4096 + dx; d < best) best = d, found = i;
            }
            return cells_[static_cast<size_t>(found)].index;
        };
        switch (action) {
        case MoveLeft:
            if (cell.header && isExpanded(cell.index)) return collapse(cell.index), cell.index;
            return at(now - 1);
        case MoveRight:
            if (cell.header && !isExpanded(cell.index)) return expand(cell.index), cell.index;
            return at(now + 1);
        case MovePrevious: return at(now - 1);
        case MoveNext: return at(now + 1);
        case MoveHome: return at(0);
        case MoveEnd: return at(last);
        case MoveUp: return across(-1);
        case MoveDown: return across(1);
        case MovePageUp: return across(-viewport()->height());
        case MovePageDown: return across(viewport()->height());
        }
        return cell.index;
    }
    // Dans la grille, la moitié gauche d'une case range devant elle, la droite derrière, un en-tête dans son groupe
    DropIndicatorPosition gridPlace(QPoint p, const QModelIndex& on) const
    {
        if (cells_[static_cast<size_t>(cellOf(on))].header) return OnItem;
        return p.x() < visualRect(on).center().x() ? AboveItem : BelowItem;
    }
    void showDrop(const QModelIndex& on, DropIndicatorPosition where)
    {
        dropOn_ = on;
        dropWhere_ = where;
        viewport()->update();
    }
    void dragLeaveEvent(QDragLeaveEvent* event) override
    {
        showDrop({}, OnViewport);
        QTreeWidget::dragLeaveEvent(event);
    }

    QStringList mimeTypes() const override { return {QStringLiteral("application/x-imagine-brush-rows")}; }
    QMimeData* mimeData(const QList<QTreeWidgetItem*>& items) const override
    {
        if (items.isEmpty()) return nullptr;
        auto* data = new QMimeData;
        data->setData(mimeTypes().first(), QByteArray::number(reinterpret_cast<quintptr>(this)));
        return data;
    }
    // La bibliothèque range et refait la liste : la vue n'enlève jamais ses lignes elle-même
    void startDrag(Qt::DropActions) override { QTreeWidget::startDrag(Qt::CopyAction); }
    bool own(const QDropEvent* event) const { return event->mimeData()->data(mimeTypes().first()) == QByteArray::number(reinterpret_cast<quintptr>(this)); }
    void dragEnterEvent(QDragEnterEvent* event) override { own(event) ? QTreeWidget::dragEnterEvent(event) : event->ignore(); }
    void dragMoveEvent(QDragMoveEvent* event) override
    {
        if (!own(event)) return event->ignore();
        QTreeWidget::dragMoveEvent(event);
        const QPoint p = event->position().toPoint();
        if (!itemAt(p)) event->ignore(); // sous les lignes, rien ne bouge
        if (!grid_) return;
        const QModelIndex on = event->isAccepted() ? indexAt(p) : QModelIndex();
        showDrop(on, on.isValid() ? gridPlace(p, on) : OnViewport);
    }
    void dropEvent(QDropEvent* event) override
    {
        QTreeWidgetItem* on = itemAt(event->position().toPoint());
        const DropIndicatorPosition where = grid_ && on ? gridPlace(event->position().toPoint(), indexFromItem(on)) : dropIndicatorPosition();
        showDrop({}, OnViewport);
        const bool taken = own(event) && on && currentItem();
        stopAutoScroll();
        setState(NoState);
        viewport()->update();
        if (!taken) return event->ignore();
        event->setDropAction(Qt::CopyAction);
        event->accept();
        // changed() refait les lignes : après la fin du glissement
        QTimer::singleShot(0, this, [this, row = QPersistentModelIndex(indexFromItem(on)), where] {
            if (row.isValid() && currentItem()) drop(itemFromIndex(row), where);
        });
    }
    static QStringList folderOf(const QTreeWidgetItem* item) { return item && item->parent() ? item->parent()->data(0, kFolderPath).toStringList() : QStringList(); }
    static bool isFolder(const QTreeWidgetItem* item) { return !item->data(0, Qt::UserRole).isValid(); }
    // La ligne prise est la courante ; plusieurs formes choisies vont ensemble, un dossier va seul
    void drop(QTreeWidgetItem* on, DropIndicatorPosition where)
    {
        BrushLibrary& lib = BrushLibrary::instance();
        const QTreeWidgetItem* taken = currentItem();
        if (isFolder(taken)) return dropFolder(taken->data(0, kFolderPath).toStringList(), on, where);
        QSet<int> indices{taken->data(0, Qt::UserRole).toInt()};
        for (const QTreeWidgetItem* item : selectedItems())
            if (taken->isSelected() && !isFolder(item)) indices.insert(item->data(0, Qt::UserRole).toInt());
        // Au-dessus d'un en-tête : la ligne montrée avant lui décide
        bool after = where != AboveItem;
        if (isFolder(on) && !after) {
            on = itemAbove(on);
            after = true;
            if (!on) return;
        }
        if (isFolder(on)) { // la première du dossier, ouvert ou fermé
            lib.place(indices, on->data(0, kFolderPath).toStringList(), firstBrush(on));
            return;
        }
        const int row = on->data(0, Qt::UserRole).toInt();
        if (!after) lib.place(indices, folderOf(on), row);
        else lib.placeAfter(indices, folderOf(on), row);
    }
    void dropFolder(const QStringList& folder, QTreeWidgetItem* on, DropIndicatorPosition where)
    {
        const QSet<int> indices = BrushLibrary::instance().under(folder);
        QTreeWidgetItem* parent = on->parent() ? on->parent() : invisibleRootItem();
        int next = parent->indexOfChild(on) + (where == AboveItem ? 0 : 1);
        if (isFolder(on) && (where == OnItem || (where == BelowItem && on->isExpanded()))) {
            parent = on;
            next = 0;
        }
        // Devant le dossier suivant du même niveau, ou à la fin
        const auto movedRow = [&](const QTreeWidgetItem* item) { return item->data(0, kFolderPath).toStringList() == folder; };
        while (next < parent->childCount() && (!isFolder(parent->child(next)) || movedRow(parent->child(next)))) ++next;
        const int before = next < parent->childCount() ? firstBrush(parent->child(next)) : -1;
        const QStringList into = parent == invisibleRootItem() ? QStringList() : parent->data(0, kFolderPath).toStringList();
        if (!BrushLibrary::instance().place(indices, into, before, folder) && into.first(std::min(into.size(), folder.size())) != folder)
            QMessageBox::warning(this, BrushesPanel::tr("Formes"), BrushesPanel::tr("Ce nom de groupe est vide ou déjà pris."));
    }
    void contextMenuEvent(QContextMenuEvent* event) override
    {
        const bool key = event->reason() == QContextMenuEvent::Keyboard;
        auto* item = key ? currentItem() : itemAt(event->pos());
        if (item && menu) menu(item, key ? viewport()->mapToGlobal(visualItemRect(item).bottomLeft()) : event->globalPos());
        event->accept();
    }
    bool edit(const QModelIndex& index, EditTrigger trigger, QEvent* event) override
    {
        // Le double-clic dans la vignette ou le blanc de la ligne choisit simplement la forme.
        if (grid_ && trigger == DoubleClicked && index.data(Qt::UserRole).isValid()) return false; // une case ne montre pas son nom
        if (!grid_ && trigger == DoubleClicked && event && event->isPointerEvent()) {
            QStyleOptionViewItem option;
            initViewItemOption(&option);
            option.rect = visualRect(index);
            option.text = index.data().toString();
            option.features |= QStyleOptionViewItem::HasDisplay | QStyleOptionViewItem::HasDecoration;
            const QRect label = style()->subElementRect(QStyle::SE_ItemViewItemText, &option, this);
            const QRect text = style()->itemTextRect(option.fontMetrics, label, Qt::AlignLeft | Qt::AlignVCenter, true, option.text);
            if (!text.intersected(label).contains(static_cast<QPointerEvent*>(event)->point(0).position().toPoint())) return false;
        }
        return QTreeWidget::edit(index, trigger, event);
    }

private:
    bool grid_ = false, measuring_ = false;
    int side_ = 48;
    mutable bool dirty_ = true;
    mutable int height_ = 0;
    mutable std::vector<Cell> cells_; // dans l'ordre où elles se lisent
    mutable QHash<QModelIndex, int> places_;
    mutable QHash<int, QPixmap> tips_;
    QPersistentModelIndex dropOn_;
    DropIndicatorPosition dropWhere_ = OnViewport;
};

// Qt gère Entrée et Échap. La bibliothèque valide le nom avant toute modification
// de la liste. Attendre la fermeture de l'éditeur car changed() recrée les lignes.
class BrushNameDelegate final : public ColorChipDelegate {
public:
    using ColorChipDelegate::ColorChipDelegate;

    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const auto* list = dynamic_cast<const BrushList*>(option.widget);
        if (!list || !list->grid()) return ColorChipDelegate::paint(p, option, index);
        const QVariant brush = index.data(Qt::UserRole);
        QStyleOptionViewItem back = option;
        back.text.clear();
        list->style()->drawPrimitive(QStyle::PE_PanelItemViewItem, &back, p, list);
        const auto role = option.state & QStyle::State_Selected ? QPalette::HighlightedText : QPalette::Text;
        p->save();
        p->setPen(option.palette.color(role));
        const QRect r = option.rect;
        if (!brush.isValid()) {
            QStyleOption arrow(option);
            arrow.rect = QRect(r.left() + 5, r.center().y() - 5, 12, 12);
            list->style()->drawPrimitive(option.state & QStyle::State_Open ? QStyle::PE_IndicatorArrowDown : QStyle::PE_IndicatorArrowRight, &arrow, p, list);
            icons::get(QStringLiteral("folder")).paint(p, QRect(r.left() + BrushList::kArrow, r.center().y() - 7, 16, 16));
            const QRect text = nameRect(r);
            p->drawText(text, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, option.fontMetrics.elidedText(index.data().toString(), Qt::ElideRight, text.width()));
        } else {
            p->drawPixmap(r.left() + (r.width() - list->side()) / 2, r.top() + 2, list->tip(brush.toInt()));
            const img::BrushPreset* preset = BrushLibrary::instance().at(brush.toInt());
            if (preset) p->drawText(r.adjusted(0, list->side() + 2, 0, -2), Qt::AlignCenter | Qt::TextSingleLine, QString::number(std::lround(preset->brush.size)));
            if (const auto color = index.data(kChip).value<QColor>(); color.isValid()) {
                p->setPen(option.palette.color(QPalette::Mid));
                p->setBrush(color);
                p->drawRect(r.right() - 13, r.top() + 3, 9, 9);
            }
        }
        if (option.state & QStyle::State_HasFocus) {
            QStyleOptionFocusRect focus;
            focus.QStyleOption::operator=(option);
            list->style()->drawPrimitive(QStyle::PE_FrameFocusRect, &focus, p, list);
        }
        p->restore();
    }
    // Une case est trop étroite pour un nom : le champ déborde, sans quitter la vue
    void updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const auto* list = dynamic_cast<const BrushList*>(option.widget);
        if (!list || !list->grid()) return ColorChipDelegate::updateEditorGeometry(editor, option, index);
        if (!index.data(Qt::UserRole).isValid()) return editor->setGeometry(nameRect(option.rect));
        const int wide = std::min(list->viewport()->width(), std::max(180, option.rect.width())), high = editor->sizeHint().height();
        editor->setGeometry(std::clamp(option.rect.left(), 0, list->viewport()->width() - wide), option.rect.bottom() + 1 - high, wide, high);
    }
    static QRect nameRect(const QRect& header) { return header.adjusted(BrushList::kArrow + 22, 0, -4, 0); }

    void setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const override
    {
        const auto* line = qobject_cast<QLineEdit*>(editor);
        if (!line) return;
        const QString name = line->text().trimmed();
        if (name.isEmpty() || name == index.data().toString()) return;
        QTimer::singleShot(0, model, [row = QPersistentModelIndex(index), name] {
            if (!row.isValid()) return;
            const QVariant preset = row.data(Qt::UserRole);
            if (preset.isValid()) BrushLibrary::instance().rename(preset.toInt(), name);
            else BrushLibrary::instance().renameGroup(row.data(kFolderPath).toStringList(), name);
        });
    }
};

// Les formes choisies dans la liste, celles des groupes et dossiers choisis comprises
QSet<int> selectedBrushes(const QTreeWidget* list)
{
    QSet<int> out;
    for (const QTreeWidgetItem* item : list->selectedItems()) {
        const QVariant index = item->data(0, Qt::UserRole);
        if (index.isValid()) out.insert(index.toInt());
        else out.unite(BrushLibrary::instance().under(item->data(0, kFolderPath).toStringList()));
    }
    return out;
}

// Une forme ou un dossier partent aussitôt ; un groupe entier, ou plusieurs formes en une fois (#27161), demandent confirmation,
// comme dans PhotoCraft
void removeSelected(QTreeWidget* list, QWidget* parent)
{
    BrushLibrary& lib = BrushLibrary::instance();
    const QSet<int> indices = selectedBrushes(list);
    QStringList groups;
    int several = 0;
    for (const QTreeWidgetItem* item : list->selectedItems()) {
        if (item->data(0, Qt::UserRole).isValid()) ++several;
        else if (!item->parent()) groups << item->text(0);
    }
    if (!groups.isEmpty() || several > 1) {
        QMessageBox box(QMessageBox::Question, groups.isEmpty() ? BrushesPanel::tr("Supprimer les formes prédéfinies") : BrushesPanel::tr("Supprimer le groupe"),
                        groups.isEmpty()   ? BrushesPanel::tr("Supprimer les %1 formes prédéfinies sélectionnées ?").arg(several)
                        : groups.size() == 1 ? BrushesPanel::tr("Supprimer le groupe « %1 » et ses formes ?").arg(groups.first())
                                           : BrushesPanel::tr("Supprimer ces groupes et leurs formes : %1 ?").arg(groups.join(QStringLiteral(", "))),
                        QMessageBox::Ok | QMessageBox::Cancel, parent);
        box.setDefaultButton(QMessageBox::Ok);
        bool changed = false;
        QObject::connect(&lib, &BrushLibrary::changed, &box, [&changed] { changed = true; });
        if (box.exec() != QMessageBox::Ok) return;
        if (changed) {
            QMessageBox::warning(parent, box.windowTitle(), BrushesPanel::tr("Les formes prédéfinies ont changé. Recommencez la suppression."));
            return;
        }
    }
    lib.remove(indices);
}
} // namespace

BrushesPanel::BrushesPanel(ToolState* tools, QWidget* parent) : QWidget(parent), tools_(tools)
{
    setObjectName(QStringLiteral("brushesPanel"));
    setMinimumSize(440, 480); // la liste montre les noms en entier
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(6, 6, 6, 6);
    // Taille, comme en haut du panneau de Photoshop
    auto* row = new QHBoxLayout;
    row->addWidget(new QLabel(tr("Taille :")));
    sizeSlider_ = new ScaledSlider(TrackScale::BrushSize);
    sizeSlider_->setRange(1, 5000);
    row->addWidget(sizeSlider_, 1);
    size_ = newBrushNumber(); // hors de la plage ou sans nombre : une alerte (PhotoCraft #17656)
    size_->setObjectName(QStringLiteral("brushesSize"));
    size_->setRange(1, 5000);
    size_->setSuffix(tr(" px"));
    row->addWidget(size_);
    auto* options = new QToolButton;
    options->setObjectName(QStringLiteral("brushesMenu"));
    options->setAutoRaise(true);
    options->setToolTip(tr("Menu du panneau Formes"));
    options->setIcon(icons::get(QStringLiteral("ellipsis")));
    options->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(options);
    options->setMenu(menu);
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        menu->clear();
        fillMenu(*menu);
    });
    row->addWidget(options);
    v->addLayout(row);
    connect(sizeSlider_, &QSlider::valueChanged, size_, &QSpinBox::setValue);
    connect(size_, &QSpinBox::valueChanged, sizeSlider_, &QSlider::setValue);
    connect(size_, &QSpinBox::valueChanged, this, [this](int value) {
        if (syncing_) return;
        tools_->activeBrush().resizeWithDual(static_cast<float>(value));
        emit changed();
    });

    // Rechercher (PhotoCraft #17657) : écrire efface le surlignage, sans changer la forme de l'outil
    search_ = new QLineEdit;
    search_->setObjectName(QStringLiteral("brushesSearch"));
    search_->setPlaceholderText(tr("Rechercher une forme"));
    search_->setClearButtonEnabled(true);
    v->addWidget(search_);
    auto* list = new BrushList;
    list->menu = [this](QTreeWidgetItem* item, QPoint at) { rowMenu(item, at); };
    list->allowMoves();
    list_ = list;
    connect(search_, &QLineEdit::textChanged, this, [this](const QString& text) {
        searchBrushList(list_, text, false);
        unmarked_ = {static_cast<int>(tools_->tool), {tools_->brushPreset(), tools_->brushPresetRank(tools_->tool)}};
        list_->setCurrentItem(nullptr);
        list_->clearSelection();
    });
    list_->setObjectName(QStringLiteral("brushesList"));
    list_->setHeaderHidden(true);
    list_->setIconSize(QSize(120, 30));
    list_->setRootIsDecorated(true);
    list_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    list_->setExpandsOnDoubleClick(false);
    list_->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    list_->setItemDelegate(new BrushNameDelegate(list_));
    fillBrushPresetList(list_, 120, 30, true);
    // La vue et la taille des vignettes se gardent, comme les dossiers fermés (PhotoCraft #23603)
    const QSettings kept;
    list->setGrid(kept.value(kGridView, false).toBool(), std::clamp(kept.value(kGridSide, 48).toInt(), kSmallTip, kLargeTip));
    connect(&BrushLibrary::instance(), &BrushLibrary::rearranged, this, [this](const std::function<std::optional<BrushRef>(const BrushRef&)>& now) {
        // Chaque outil garde la forme qu'il avait choisie, même si un autre outil est actif. Une forme de même nom ne
        // remplace pas une forme supprimée.
        for (auto it = tools_->brushPresets.begin(); it != tools_->brushPresets.end();) {
            const Tool tool = it->first;
            const auto next = now({it->second, tools_->brushPresetRank(tool)});
            if (!next) {
                tools_->brushRanks.erase(tool);
                it = tools_->brushPresets.erase(it);
                continue;
            }
            it->second = next->name;
            tools_->brushRanks[tool] = next->rank;
            ++it;
        }
        // Les formes récentes suivent aussi ; celles qui sont parties quittent la rangée (PhotoCraft #25077)
        for (auto* recents : {&tools_->recentBrushes, &tools_->waitingBrushes})
            std::erase_if(*recents, [&](ToolState::RecentBrush& r) {
                const auto next = now({r.name, r.rank});
                if (!next) return true;
                r.name = next->name;
                r.rank = next->rank;
                return false;
            });
    });
    connect(&BrushLibrary::instance(), &BrushLibrary::changed, list_, [this] {
        fillBrushPresetList(list_, 120, 30, true);
        if (!search_->text().trimmed().isEmpty()) searchBrushList(list_, search_->text(), false);
        refresh();
    });
    v->addWidget(list_, 1);
    connect(list_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item) {
        const QVariant index = item->data(0, Qt::UserRole);
        if (!index.isValid()) return;
        apply(index.toInt());
    });

    // Boutons du bas, dans l'ordre de Photoshop
    auto* bottom = new QHBoxLayout;
    const auto button = [&](const char* icon, const QString& tip, bool enabled) {
        auto* b = new QToolButton;
        b->setIcon(icons::get(QLatin1String(icon)));
        b->setToolTip(tip);
        b->setAutoRaise(true);
        b->setEnabled(enabled);
        bottom->addWidget(b);
        return b;
    };
    QToolButton* settings = button("settings", tr("Afficher ou masquer le panneau Paramètres de forme"), true);
    settings->setObjectName(QStringLiteral("brushesSettings"));
    connect(settings, &QToolButton::clicked, this, &BrushesPanel::brushSettingsRequested);
    thumbs_ = new QSlider(Qt::Horizontal);
    thumbs_->setObjectName(QStringLiteral("brushesThumbnails"));
    thumbs_->setRange(kSmallTip, kLargeTip);
    thumbs_->setValue(list->side());
    thumbs_->setMaximumWidth(110);
    thumbs_->setToolTip(tr("Taille des vignettes"));
    thumbs_->setAccessibleName(tr("Taille des vignettes"));
    thumbs_->setVisible(list->grid());
    connect(thumbs_, &QSlider::valueChanged, this, [list](int side) {
        list->setGrid(list->grid(), side);
        QSettings().setValue(kGridSide, side);
    });
    bottom->addWidget(thumbs_);
    bottom->addStretch(1);
    group_ = button("folder-plus", tr("Créer un groupe avec les formes sélectionnées"), false);
    group_->setObjectName(QStringLiteral("brushesGroup"));
    connect(group_, &QToolButton::clicked, this, &BrushesPanel::createGroup);
    create_ = button("square-plus", tr("Créer une forme"), true);
    create_->setObjectName(QStringLiteral("brushesCreate"));
    connect(create_, &QToolButton::clicked, this, [this] {
        if (NewBrushDialog::ask(*tools_, this)) emit changed();
    });
    remove_ = button("trash-2", tr("Supprimer la sélection"), false);
    remove_->setObjectName(QStringLiteral("brushesRemove"));
    connect(remove_, &QToolButton::clicked, this, [this] { removeSelected(list_, this); });
    v->addLayout(bottom);
    connect(list_, &QTreeWidget::itemSelectionChanged, this, &BrushesPanel::enableButtons);
    refresh();
}

void BrushesPanel::enableButtons()
{
    const auto selected = list_->selectedItems();
    remove_->setEnabled(!selected.isEmpty());
    // Une forme déjà choisie par l'outil suffit ; un groupe choisi, lui, existe déjà
    group_->setEnabled(std::any_of(selected.begin(), selected.end(), [](const QTreeWidgetItem* i) { return i->data(0, Qt::UserRole).isValid(); }));
    create_->setEnabled(tools_->hasBrushPreset());
}

// Le menu d'une ligne : celle du clic, déjà surlignée, sans que l'outil prenne sa forme
void BrushesPanel::rowMenu(QTreeWidgetItem* item, QPoint globalPos)
{
    const bool group = !item->data(0, Qt::UserRole).isValid();
    QMenu menu(this);
    menu.setObjectName(QStringLiteral("brushesRowMenu"));
    QAction* rename = menu.addAction(group ? tr("Renommer le groupe…") : tr("Renommer…"));
    QAction* remove = menu.addAction(group ? tr("Supprimer le groupe") : tr("Supprimer"));
    const QPersistentModelIndex row(list_->indexAt(list_->visualItemRect(item).center()));
    QAction* chosen = menu.exec(globalPos);
    if (!chosen || !row.isValid()) return;
    if (chosen == rename) list_->edit(row);
    else if (chosen == remove) removeSelected(list_, this);
}

void BrushesPanel::createGroup()
{
    const BrushLibrary& lib = BrushLibrary::instance();
    const QSet<int> indices = selectedBrushes(list_);
    QString proposed = tr("Groupe 1");
    for (int n = 2; lib.hasGroup(proposed); ++n) proposed = tr("Groupe %1").arg(n);
    QInputDialog dialog(this);
    dialog.setObjectName(QStringLiteral("newBrushGroup"));
    dialog.setWindowTitle(tr("Nouveau groupe"));
    dialog.setLabelText(tr("Nom :"));
    dialog.setTextValue(proposed);
    bool changed = false;
    connect(&lib, &BrushLibrary::changed, &dialog, [&changed] { changed = true; });
    if (dialog.exec() != QDialog::Accepted || changed) return;
    if (!BrushLibrary::instance().group(indices, dialog.textValue()))
        QMessageBox::warning(this, dialog.windowTitle(), tr("Ce nom de groupe est vide ou déjà pris."));
}

void BrushesPanel::showGrid(bool on)
{
    static_cast<BrushList*>(list_)->setGrid(on, thumbs_->value());
    thumbs_->setVisible(on);
    QSettings().setValue(kGridView, on);
}

void BrushesPanel::fillMenu(QMenu& menu)
{
    const bool grid = static_cast<BrushList*>(list_)->grid();
    auto* views = new QActionGroup(&menu);
    const auto view = [&](const QString& name, const char* id, bool on) {
        QAction* a = menu.addAction(name, this, [this, on] { showGrid(on); });
        a->setObjectName(QLatin1String(id));
        a->setCheckable(true);
        a->setChecked(on == grid);
        views->addAction(a);
    };
    view(tr("Vue en grille"), "brushesGridView", true);
    view(tr("Vue en liste"), "brushesListView", false);
    menu.addSeparator();
    fillLibraryMenu(menu, list_, tools_, this);
}

void BrushesPanel::fillLibraryMenu(QMenu& menu, QTreeWidget* list, ToolState* tools, QWidget* parent)
{
    auto* create = menu.addAction(tr("Nouvelle forme prédéfinie…"), parent, [tools, parent] { NewBrushDialog::ask(*tools, parent); });
    create->setObjectName(QStringLiteral("brushesNew"));
    create->setEnabled(tools->hasBrushPreset());
    auto* remove = menu.addAction(tr("Supprimer la sélection"), parent, [list, parent] { removeSelected(list, parent); });
    remove->setObjectName(QStringLiteral("brushesDelete"));
    remove->setEnabled(!list->selectedItems().isEmpty());
    menu.addSeparator();
    auto* load = menu.addAction(tr("Importer des formes…"), parent, [parent] { BrushLibrary::instance().askImport(parent); });
    load->setObjectName(QStringLiteral("brushesImport"));
    QList<int> indices;
    for (QTreeWidgetItemIterator it(list, QTreeWidgetItemIterator::Selected); *it; ++it) {
        const auto index = (*it)->data(0, Qt::UserRole);
        if (index.isValid()) indices.append(index.toInt());
    }
    auto* save = menu.addAction(tr("Exporter les formes sélectionnées…"), parent, [parent, indices] {
        BrushLibrary::instance().askExport(parent, indices);
    });
    save->setObjectName(QStringLiteral("brushesExport"));
    save->setEnabled(!indices.isEmpty());
}

void BrushesPanel::refresh()
{
    syncing_ = true;
    // Un outil sans forme n'a pas de taille : la rangée est vide et grisée (PhotoCraft #17652)
    const bool sized = tools_->hasBrush();
    size_->setSpecialValueText(sized ? QString() : QStringLiteral(" "));
    size_->setValue(sized ? static_cast<int>(std::lround(tools_->activeBrush().size)) : size_->minimum());
    size_->setEnabled(sized);
    sizeSlider_->setEnabled(sized);
    sizeSlider_->setBlank(!sized);
    syncing_ = false;
    const BrushRef now{sized ? tools_->brushPreset() : std::string(), tools_->brushPresetRank(tools_->tool)};
    if (!unmarked_ || unmarked_->first != static_cast<int>(tools_->tool) || unmarked_->second.name != now.name || unmarked_->second.rank != now.rank) {
        unmarked_.reset();
        markBrushPreset(list_, now.name, now.rank);
    }
    enableButtons();
}

void BrushesPanel::apply(int index)
{
    const BrushLibrary& lib = BrushLibrary::instance();
    const img::BrushPreset* preset = lib.at(index);
    if (!preset) return;
    unmarked_.reset();
    if (!tools_->hasBrush()) emit brushToolNeeded();
    tools_->pickBrushPreset(*preset, lib.rankOf(index));
    if (preset->foreground) emit foregroundChanged();
    refresh();
    emit changed();
}

bool BrushesPanel::choose(const QString& name)
{
    const BrushLibrary& lib = BrushLibrary::instance();
    for (int i = 0; i < lib.count(); ++i)
        if (QString::fromStdString(lib.at(i)->name) == name) {
            apply(i);
            return true;
        }
    return false;
}

// ------------------------------------------------------------------ bibliothèque

BrushLibrary& BrushLibrary::instance()
{
    static BrushLibrary lib;
    return lib;
}

namespace {

img::BrushPreset readUserBrush(const QVariantMap& m, bool* ok)
{
    img::BrushPreset p;
    const int w = m.value(QStringLiteral("w")).toInt(), h = m.value(QStringLiteral("h")).toInt();
    auto tip = unpackTip(w, h, m.value(QStringLiteral("tip")).toByteArray());
    *ok = tip != nullptr;
    if (!*ok) return p;
    p.name = m.value(QStringLiteral("name")).toString().toStdString();
    p.brush.tip = std::move(tip);
    p.brush.size = m.value(QStringLiteral("size"), std::max(w, h)).toFloat();
    p.brush.spacing = m.value(QStringLiteral("spacing"), 0.25).toFloat();
    p.brush.pressureSize = false;
    p.capturesSize = true;
    return p;
}

// Formes intégrées qu'une liste enregistrée connaît : 2, les quatre groupes
constexpr int kBuiltinSet = 2;

const img::BrushPreset* builtinBrush(const std::string& name)
{
    for (const img::BrushPreset& p : img::builtinBrushPresets())
        if (p.name == name) return &p;
    return nullptr;
}

} // namespace

BrushLibrary::BrushLibrary() { readSettings(); }

quint64 BrushLibrary::nextId()
{
    static quint64 next = 0;
    return ++next;
}

bool BrushLibrary::edit(const std::function<bool()>& change)
{
    const auto key = [](const std::string& name) { return QString::fromStdString(name).toCaseFolded(); };
    QHash<QString, QList<quint64>> before;
    for (const Entry& e : all_) before[key(e.preset.name)].append(e.id);
    if (!change()) return false;
    save();
    QHash<quint64, BrushRef> after;
    QHash<QString, int> ranks;
    for (const Entry& e : all_) after.insert(e.id, {e.preset.name, ranks[key(e.preset.name)]++});
    emit rearranged([&](const BrushRef& old) -> std::optional<BrushRef> {
        const QList<quint64> same = before.value(key(old.name));
        if (old.rank < 0 || old.rank >= same.size()) return old; // inconnue de la liste : laissée telle quelle
        const auto it = after.constFind(same[old.rank]);
        if (it == after.constEnd()) return std::nullopt;
        return *it;
    });
    emit changed();
    return true;
}

void BrushLibrary::reload()
{
    all_.clear();
    readSettings();
    emit changed();
}

void BrushLibrary::readSettings()
{
    QSettings settings;
    bool lost = false; // des formes illisibles : l'original est gardé avant tout enregistrement
    const auto guard = [&lost](const QString& key) {
        if (lost) presetguard::keep(key, QCoreApplication::translate("PresetGuard", "Formes"));
    };
    if (settings.contains(QStringLiteral("brushes/library"))) {
        // Liste retouchée par le Gestionnaire : formes intégrées par leur nom d'origine, formes de l'utilisateur entières
        QHash<int, std::shared_ptr<const img::BrushTip>> tips;
        for (const QVariant& v : settings.value(QStringLiteral("brushes/library")).toList()) {
            const QVariantMap m = v.toMap();
            const std::string origin = m.value(QStringLiteral("builtin")).toString().toStdString();
            if (!origin.empty()) {
                if (const img::BrushPreset* b = builtinBrush(origin)) {
                    Entry e{*b, origin};
                    e.preset.name = m.value(QStringLiteral("name"), QString::fromStdString(origin)).toString().toStdString();
                    if (m.contains(QStringLiteral("group"))) e.preset.group = m.value(QStringLiteral("group")).toString().toStdString();
                    if (m.contains(QStringLiteral("folder"))) {
                        e.preset.folder.clear();
                        for (const QString& name : m.value(QStringLiteral("folder")).toStringList()) e.preset.folder.push_back(name.toStdString());
                    }
                    all_.push_back(std::move(e));
                } else if (settings.value(QStringLiteral("brushes/builtinSet")).toInt() > kBuiltinSet) lost = true; // d'une version plus récente
                continue;
            }
            if (m.contains(QStringLiteral("brush"))) {
                img::BrushPreset p;
                p.name = m.value(QStringLiteral("name")).toString().toStdString();
                if (p.name.empty()) {
                    lost = true;
                    continue;
                }
                p.group = m.value(QStringLiteral("group")).toString().toStdString();
                for (const QString& name : m.value(QStringLiteral("folder")).toStringList()) p.folder.push_back(name.toStdString());
                p.capturesSize = m.value(QStringLiteral("capturesSize"), true).toBool();
                p.capturesToolSettings = m.value(QStringLiteral("capturesTool")).toBool();
                const QColor foreground(m.value(QStringLiteral("foreground")).toString());
                if (foreground.isValid()) p.foreground = toRgba8(foreground);
                p.pattern = m.value(QStringLiteral("pattern")).toString().toStdString();
                if (m.contains(QStringLiteral("eraserPencil"))) p.eraserPencil = m.value(QStringLiteral("eraserPencil")).toBool();
                const auto brush = m.value(QStringLiteral("brush")).toMap();
                brushFromMap(brush, p.brush);
                p.brush.aliased = m.value(QStringLiteral("aliased")).toBool();
                const auto shared = [&](const QString& key, std::shared_ptr<const img::BrushTip>& tip) {
                    if (!m.contains(key)) return true;
                    const int id = m.value(key).toInt();
                    if (tip) tips.insert(id, tip);
                    else tip = tips.value(id);
                    return tip != nullptr;
                };
                const bool whole = shared(QStringLiteral("tipId"), p.brush.tip);
                const bool dual = shared(QStringLiteral("dualTipId"), p.brush.dualBrush.tip);
                const bool tile = shared(QStringLiteral("textureTileId"), p.brush.texture.pattern.tile);
                lost |= !whole || !dual || !tile;
                if (!whole) continue;
                all_.push_back({std::move(p), {}});
                continue;
            }
            bool ok = false;
            img::BrushPreset p = readUserBrush(m, &ok);
            if (ok) all_.push_back({std::move(p), {}});
            else lost = true;
        }
        guard(QStringLiteral("brushes/library"));
        // Une liste retouchée avant l'arrivée des Formes sèches, humides et à effets spéciaux les reçoit une fois, après
        // ses autres formes intégrées
        if (settings.value(QStringLiteral("brushes/builtinSet")).toInt() < kBuiltinSet) {
            const auto last = std::find_if(all_.rbegin(), all_.rend(), [](const Entry& e) { return !e.builtin.empty(); });
            std::vector<Entry> added;
            for (const img::BrushPreset& p : img::builtinBrushPresets())
                if (p.group != img::brushPresetGroups().front()) added.push_back({p, p.name});
            all_.insert(last.base(), std::make_move_iterator(added.begin()), std::make_move_iterator(added.end()));
        }
        return;
    }
    for (const img::BrushPreset& p : img::builtinBrushPresets()) all_.push_back({p, p.name});
    // Formes des séances précédentes : nom, taille, pas, largeur, hauteur, pointe compressée
    for (const QVariant& v : settings.value(QStringLiteral("brushes/custom")).toList()) {
        bool ok = false;
        img::BrushPreset p = readUserBrush(v.toMap(), &ok);
        if (ok) all_.push_back({std::move(p), {}});
        else lost = true;
    }
    guard(QStringLiteral("brushes/custom"));
}

void BrushLibrary::save() const
{
    if (!presetguard::mayWrite(QStringLiteral("brushes/library")) || !presetguard::mayWrite(QStringLiteral("brushes/custom"))) return;
    QVariantList out;
    QHash<const img::BrushTip*, int> tips;
    for (const Entry& e : all_) {
        const img::BrushPreset& p = e.preset;
        QVariantMap m;
        m.insert(QStringLiteral("name"), QString::fromStdString(p.name));
        if (!e.builtin.empty()) {
            m.insert(QStringLiteral("builtin"), QString::fromStdString(e.builtin));
            // Garder les noms traduits des dossiers d'origine tant qu'ils n'ont pas été renommés.
            if (const auto* original = builtinBrush(e.builtin); original && p.group == original->group && p.folder == original->folder) {
                out << m;
                continue;
            }
        }
        m.insert(QStringLiteral("group"), QString::fromStdString(p.group));
        QStringList folder;
        for (const auto& name : p.folder) folder.append(QString::fromStdString(name));
        m.insert(QStringLiteral("folder"), folder);
        if (!e.builtin.empty()) {
            out << m;
            continue;
        }
        m.insert(QStringLiteral("capturesSize"), p.capturesSize);
        m.insert(QStringLiteral("capturesTool"), p.capturesToolSettings);
        if (const auto& c = p.foreground)
            m.insert(QStringLiteral("foreground"), QColor(c->r, c->g, c->b, c->a).name(QColor::HexArgb));
        if (!p.pattern.empty()) m.insert(QStringLiteral("pattern"), QString::fromStdString(p.pattern));
        if (p.eraserPencil) m.insert(QStringLiteral("eraserPencil"), *p.eraserPencil);
        m.insert(QStringLiteral("aliased"), p.brush.aliased);
        img::BrushSettings brush = p.brush;
        // Les formes d’une même bibliothèque partagent souvent une grande pointe. Seule la première en garde les octets.
        const auto shared = [&](const QString& key, std::shared_ptr<const img::BrushTip>& tip) {
            const auto* data = tip.get();
            if (!data) return;
            if (tips.contains(data)) tip.reset();
            else tips.insert(data, static_cast<int>(tips.size()));
            m.insert(key, tips.value(data));
        };
        shared(QStringLiteral("tipId"), brush.tip);
        shared(QStringLiteral("dualTipId"), brush.dualBrush.tip);
        shared(QStringLiteral("textureTileId"), brush.texture.pattern.tile);
        m.insert(QStringLiteral("brush"), brushToMap(brush));
        out << m;
    }
    QSettings settings;
    settings.setValue(QStringLiteral("brushes/library"), out);
    settings.setValue(QStringLiteral("brushes/builtinSet"), kBuiltinSet);
    settings.remove(QStringLiteral("brushes/custom"));
}

PresetImport BrushLibrary::importAbr(const QString& path, QWidget* parent)
{
    if (const QFileInfo info(path); info.exists() && !info.isFile()) return {{}, 0, tr("« %1 » n'est pas un fichier ordinaire.").arg(info.fileName()), {}};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {{}, 0, file.errorString(), {}};
    const auto bytes = file.read(static_cast<qint64>(img::abr::kMaxFileBytes) + 1);
    if (file.error() != QFileDevice::NoError || !file.atEnd() || bytes.size() > static_cast<qsizetype>(img::abr::kMaxFileBytes))
        return {{}, 0, tr("Impossible de lire la bibliothèque de formes. La taille maximale est de 512 Mio."), {}};
    QString group = QFileInfo(path).completeBaseName().trimmed();
    if (group.isEmpty()) group = tr("Formes importées");
    img::abr::Report report;
    auto presets = img::abr::read({reinterpret_cast<const uint8_t*>(bytes.constData()), static_cast<size_t>(bytes.size())}, group.toStdString(), report);
    QStringList warnings;
    const std::array tips{tr("Pointes à poils"), tr("Pointes érodables"), tr("Pointes d'aérographe")};
    for (size_t k = 0; k < tips.size(); ++k) {
        QStringList skipped;
        for (const std::string& name : report.unsupportedTips[k]) skipped << tr("« %1 »").arg(QString::fromStdString(name));
        if (!skipped.isEmpty())
            warnings << tr("%1 non prises en charge, %n forme(s) ignorée(s) : %2.", nullptr, static_cast<int>(skipped.size())).arg(tips[k], skipped.join(QStringLiteral(", ")));
    }
    if (presets.empty()) {
        warnings.prepend(tr("Ce fichier ne contient aucune forme lisible."));
        return {{}, 0, warnings.join(QLatin1Char('\n')), {}};
    }

    QSet<QString> groups, names;
    int replaced = 0;
    for (const Entry& e : all_) groups.insert(QString::fromStdString(e.preset.group));
    // Une ancienne bibliothèque peut encore contenir le nom complet.
    if (!groups.contains(group)) group = presetGroupName(PresetKind::Brushes, group);
    const auto replaceable = [original = group.toStdString()](const Entry& e) { return e.builtin.empty() && e.preset.group == original; };
    for (const Entry& e : all_) replaced += replaceable(e);
    const auto target = choosePresetGroup(parent, PresetKind::Brushes, group, groups, replaced);
    if (target.name.isEmpty()) return {};
    if (target.replace) {
        if (target.name != group && groups.contains(target.name))
            return {{}, 0, tr("Le nom raccourci de ce groupe est déjà utilisé."), {}};
    }
    const auto kept = [&](const Entry& e) { return !target.replace || !replaceable(e); };
    for (const Entry& e : all_)
        if (kept(e)) names.insert(QString::fromStdString(e.preset.name).toCaseFolded());
    QHash<QString, int> suffixes;
    const auto unique = [&suffixes](QSet<QString>& used, const QString& base) {
        QString name = base;
        int& n = suffixes[base.toCaseFolded()];
        if (!n) n = 1;
        while (used.contains(name.toCaseFolded())) name = QStringLiteral("%1 %2").arg(base, QString::number(++n));
        used.insert(name.toCaseFolded());
        return name;
    };
    edit([&] {
        if (target.replace) std::erase_if(all_, replaceable);
        for (auto& p : presets) {
            p.group = target.name.toStdString();
            p.name = unique(names, QString::fromStdString(p.name)).toStdString();
            all_.push_back({std::move(p), {}});
        }
        return true;
    });
    if (report.skipped) warnings << tr("%n forme(s) sans pointe lisible ignorée(s).", nullptr, static_cast<int>(report.skipped));
    if (report.reduced) warnings << tr("Les pointes sont ramenées à 2 500 pixels de côté au maximum, les motifs à 1 024.");
    for (const auto& name : report.missingTextures)
        warnings << tr("Le motif de texture « %1 » n'est pas dans le fichier : la texture Papier le remplace.").arg(QString::fromStdString(name));
    if (report.missingDual) warnings << tr("Une pointe de Forme double manque dans le fichier : une pointe ronde la remplace.");
    if (report.textureScale) warnings << tr("Un grand motif est dessiné plus petit que dans le fichier : son échelle dépasse 1 000 %.");
    if (report.unsupportedTool) warnings << tr("Réglages ignorés : %1.").arg(tr("Mode de fusion"));
    return {target.name, int(presets.size()), {}, warnings};
}

bool BrushLibrary::exportAbr(const QString& path, const QList<int>& indices, QString& message) const
{
    message.clear();
    std::vector<img::BrushPreset> presets;
    for (int index : indices) {
        const auto* preset = at(index);
        if (!preset) {
            message = tr("La forme sélectionnée n’est plus disponible.");
            return false;
        }
        auto& p = presets.emplace_back(*preset);
        if (!p.group.empty()) p.folder.insert(p.folder.begin(), p.group);
    }
    img::abr::Report report;
    const auto bytes = img::abr::write(presets, report);
    if (bytes.empty()) {
        message = tr("Impossible de convertir les formes sélectionnées au format ABR.");
        return false;
    }
    QSaveFile file(path);
    const auto size = static_cast<qint64>(bytes.size());
    if (!file.open(QIODevice::WriteOnly) || file.write(reinterpret_cast<const char*>(bytes.data()), size) != size || !file.commit()) {
        message = file.errorString();
        return false;
    }
    QStringList lost;
    if (report.unsupportedTool) lost << tr("Le fichier ABR ne conserve pas tous les réglages de l’outil.");
    if (report.responseCurves) lost << tr("Le fichier ABR ne conserve pas les courbes de réponse.");
    if (report.capturedFlow) lost << tr("Le Flux gardé par une forme pâle change : le fichier ABR n'a qu'un Flux pour les deux.");
    if (report.faint) lost << tr("D'autres logiciels peuvent changer les réglages de l'outil en choisissant une forme pâle.");
    message = lost.join(QLatin1Char('\n'));
    return true;
}

bool BrushLibrary::askImport(QWidget* parent)
{
    const QString title = tr("Importer des formes");
    static const QString images = [] {
        QString all;
        for (const char* e : {"png", "jpg", "jpeg", "tif", "tiff", "psd", "psb", "bmp", "gif", "webp", "tga"})
            all += QStringLiteral("*.%1 *.%2 ").arg(QLatin1String(e), QString::fromLatin1(e).toUpper());
        return all;
    }();
    const auto path = QFileDialog::getOpenFileName(parent, title, QSettings().value(QStringLiteral("brushes/lastDir")).toString(),
                                                   importImage ? tr("Formes et images (%1);;Formes Photoshop (*.abr *.ABR);;Images (%2)").arg(QStringLiteral("*.abr *.ABR ") + images, images)
                                                               : tr("Formes Photoshop (*.abr *.ABR)"));
    if (path.isEmpty()) return false;
    if (importImage && QFileInfo(path).suffix().compare(QLatin1String("abr"), Qt::CaseInsensitive) != 0 && images.contains(QLatin1String("*.") + QFileInfo(path).suffix().toLower() + QLatin1Char(' '))) {
        const QString error = importImage(path);
        if (!error.isEmpty()) QMessageBox::warning(parent, title, error);
        else QSettings().setValue(QStringLiteral("brushes/lastDir"), QFileInfo(path).absolutePath());
        return error.isEmpty();
    }
    const auto result = importAbr(path, parent);
    if (result.count) QSettings().setValue(QStringLiteral("brushes/lastDir"), QFileInfo(path).absolutePath());
    if (!result.error.isEmpty()) QMessageBox::warning(parent, title, result.error);
    else if (!result.notes.isEmpty()) QMessageBox::warning(parent, title, result.notes.join(QLatin1Char('\n')));
    return result.count > 0;
}

void BrushLibrary::askExport(QWidget* parent, const QList<int>& indices) const
{
    if (indices.isEmpty()) return;
    const QString title = tr("Exporter les formes sélectionnées");
    const auto start = QDir(QSettings().value(QStringLiteral("brushes/lastDir")).toString()).filePath(tr("Formes.abr"));
    QFileDialog dialog(parent, title, start, tr("Formes Photoshop (*.abr)"));
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix(QStringLiteral("abr")); // confirmation du remplacement sur le chemin complet
    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty()) return;
    const QString path = dialog.selectedFiles().first();
    QString message;
    if (exportAbr(path, indices, message)) QSettings().setValue(QStringLiteral("brushes/lastDir"), QFileInfo(path).absolutePath());
    if (!message.isEmpty()) QMessageBox::warning(parent, title, message);
}

QIcon BrushLibrary::thumbnail(int index, int width, int height) const
{
    const auto* p = at(index);
    if (!p) return {};
    if (width != 120 || height != 30) return QIcon(brushPresetThumbnail(p->brush, width, height));
    // Le panneau et les sélecteurs de la barre d’options partagent la même vignette.
    auto& preview = all_[static_cast<size_t>(index)].preview;
    if (preview.isNull()) preview = QIcon(brushPresetThumbnail(p->brush, width, height));
    return preview;
}

void BrushLibrary::add(img::BrushPreset preset)
{
    preset.group.clear();
    all_.push_back({std::move(preset), {}});
    save();
    emit changed();
}

void BrushLibrary::addConverted(std::vector<img::BrushPreset> presets, const QString& group)
{
    if (presets.empty()) return;
    QSet<QString> groups, names;
    for (const Entry& e : all_) {
        groups.insert(QString::fromStdString(e.preset.group).toCaseFolded());
        names.insert(QString::fromStdString(e.preset.name).toCaseFolded());
    }
    const auto folder = group.isEmpty() ? std::string{} : uniquePresetName(groups, group).toStdString();
    for (auto& p : presets) {
        if (group.isEmpty()) p.name = uniquePresetName(names, QString::fromStdString(p.name)).toStdString();
        p.group = folder;
        all_.push_back({std::move(p), {}});
    }
    save();
    emit changed();
}

bool BrushLibrary::rename(int index, const QString& name)
{
    const QString text = name.trimmed();
    if (index < 0 || index >= count() || text.isEmpty() || text.toUcs4().size() > 255) return false;
    img::BrushPreset& p = all_[static_cast<size_t>(index)].preset;
    if (p.name == text.toStdString()) return true;
    if (QString::fromStdString(p.name).compare(text, Qt::CaseInsensitive) != 0 && indexOf(text.toStdString()) >= 0) return false;
    // Une forme intégrée renommée est une forme de l'utilisateur : elle garde sa place, sa pointe et son groupe
    return edit([&] {
        p.name = text.toStdString();
        return true;
    });
}

bool BrushLibrary::renameGroup(const QStringList& path, const QString& name)
{
    const QString text = name.trimmed();
    if (path.isEmpty() || path.last().isEmpty() || text.isEmpty() || text.toUcs4().size() > 255) return false;
    if (text == path.last()) return true;
    // Un dossier est le préfixe commun des chemins de ses formes, même si elles
    // ne sont pas contiguës. Vérifier les noms voisins avant de le modifier.
    const auto group = path.first().toStdString(), old = path.last().toStdString(), next = text.toStdString();
    std::vector<std::string> parent;
    for (qsizetype i = 1; i + 1 < path.size(); ++i) parent.push_back(path[i].toStdString());
    std::vector<std::string*> targets;
    for (auto& e : all_) {
        auto& p = e.preset;
        if (path.size() > 1 && (p.group != group || p.folder.size() <= parent.size() || !std::equal(parent.begin(), parent.end(), p.folder.begin()))) continue;
        auto& leaf = path.size() == 1 ? p.group : p.folder[parent.size()];
        if (leaf == next) return false;
        if (leaf == old) targets.push_back(&leaf);
    }
    if (targets.empty()) return false;
    for (auto* target : targets) *target = next;
    save();
    emit changed();
    return true;
}

void BrushLibrary::remove(int index) { remove(QSet<int>{index}); }

void BrushLibrary::remove(QSet<int> indices)
{
    edit([&] {
        std::vector<Entry> kept;
        for (int i = 0; i < count(); ++i)
            if (!indices.contains(i)) kept.push_back(std::move(all_[static_cast<size_t>(i)]));
        const bool any = kept.size() != all_.size();
        all_ = std::move(kept);
        return any;
    });
}

QSet<int> BrushLibrary::under(const QStringList& path) const
{
    QSet<int> out;
    if (path.isEmpty()) return out;
    for (int i = 0; i < count(); ++i) {
        const img::BrushPreset& p = *at(i);
        if (p.group != path.first().toStdString() || p.folder.size() + 1 < static_cast<size_t>(path.size())) continue;
        if (std::equal(path.begin() + 1, path.end(), p.folder.begin(), [](const QString& a, const std::string& b) { return a.toStdString() == b; })) out.insert(i);
    }
    return out;
}

bool BrushLibrary::hasGroup(const QString& name) const
{
    return std::any_of(all_.begin(), all_.end(), [&](const Entry& e) { return QString::fromStdString(e.preset.group).compare(name, Qt::CaseInsensitive) == 0; });
}

bool BrushLibrary::group(const QSet<int>& indices, const QString& name)
{
    const QString text = name.trimmed();
    if (indices.isEmpty() || text.isEmpty() || text.toUcs4().size() > 255 || hasGroup(text)) return false;
    return edit([&] {
        std::vector<Entry> kept, moved;
        for (int i = 0; i < count(); ++i) {
            Entry& e = all_[static_cast<size_t>(i)];
            if (!indices.contains(i)) {
                kept.push_back(std::move(e));
                continue;
            }
            e.preset.group = text.toStdString();
            e.preset.folder.clear();
            moved.push_back(std::move(e));
        }
        kept.insert(kept.end(), std::make_move_iterator(moved.begin()), std::make_move_iterator(moved.end()));
        all_ = std::move(kept);
        return true;
    });
}

bool BrushLibrary::place(const QSet<int>& indices, const QStringList& into, int before, const QStringList& folder)
{
    if (indices.isEmpty()) return false;
    QStringList target = into;
    if (!folder.isEmpty()) {
        if (into.size() >= folder.size() && into.first(folder.size()) == folder) return false;
        target << folder.last();
        if (target != folder && !(under(target) - indices).isEmpty()) return false;
    }
    if (into.isEmpty() && !folder.isEmpty() && folder.last().isEmpty()) return false;
    // La place, comptée sans les formes déplacées
    const QSet<int> inside = under(into);
    int to = -1, kept = 0, last = -1, first = -1;
    for (int i = 0; i < count(); ++i) {
        if (i == before) to = kept;
        if (first < 0 && inside.contains(i)) first = kept;
        if (indices.contains(i)) continue;
        ++kept;
        if (into.isEmpty() || inside.contains(i)) last = kept;
    }
    if (to < 0) to = before == count() ? kept : last >= 0 ? last : first >= 0 ? first : kept;
    std::vector<int> order;
    std::vector<QStringList> paths;
    for (int i = 0; i < count(); ++i) {
        if (!indices.contains(i)) continue;
        const img::BrushPreset& p = *at(i);
        QStringList path = target;
        for (size_t k = static_cast<size_t>(std::max<qsizetype>(folder.size(), 1)) - 1; !folder.isEmpty() && k < p.folder.size(); ++k) path << QString::fromStdString(p.folder[k]);
        order.push_back(i);
        paths.push_back(path);
    }
    const auto same = [&] { // rien ne bouge
        for (size_t k = 0; k < order.size(); ++k) {
            const img::BrushPreset& p = *at(order[k]);
            QStringList now;
            if (!p.group.empty() || !p.folder.empty()) now << QString::fromStdString(p.group);
            for (const std::string& name : p.folder) now << QString::fromStdString(name);
            if (order[k] != to + static_cast<int>(k) || now != paths[k]) return false;
        }
        return true;
    };
    if (same()) return true;
    return edit([&] {
        std::vector<Entry> rest, moved;
        for (int i = 0; i < count(); ++i) {
            Entry& e = all_[static_cast<size_t>(i)];
            if (!indices.contains(i)) {
                rest.push_back(std::move(e));
                continue;
            }
            const QStringList& path = paths[moved.size()];
            e.preset.group = path.value(0).toStdString();
            e.preset.folder.clear();
            for (qsizetype k = 1; k < path.size(); ++k) e.preset.folder.push_back(path[k].toStdString());
            moved.push_back(std::move(e));
        }
        rest.insert(rest.begin() + to, std::make_move_iterator(moved.begin()), std::make_move_iterator(moved.end()));
        all_ = std::move(rest);
        return true;
    });
}

bool BrushLibrary::placeAfter(const QSet<int>& indices, const QStringList& into, int after)
{
    int before = after + 1;
    while (indices.contains(before)) ++before;
    return place(indices, into, before < count() ? before : count());
}

int BrushLibrary::indexOf(const std::string& name, int rank) const
{
    const QString text = QString::fromStdString(name);
    for (int i = 0; !text.isEmpty() && i < count(); ++i)
        if (QString::fromStdString(at(i)->name).compare(text, Qt::CaseInsensitive) == 0 && rank-- <= 0) return i;
    return -1;
}

int BrushLibrary::rankOf(int index) const
{
    int rank = 0;
    if (const img::BrushPreset* p = at(index))
        for (int i = 0; i < index; ++i) rank += QString::fromStdString(at(i)->name).compare(QString::fromStdString(p->name), Qt::CaseInsensitive) == 0;
    return rank;
}

bool BrushLibrary::update(int index, const img::BrushSettings& brush, std::optional<bool> toolSettings)
{
    if (index < 0 || index >= count()) return false;
    Entry& e = all_[static_cast<size_t>(index)];
    e.preset.brush = brush;
    e.preset.capturesToolSettings = toolSettings.value_or(e.preset.capturesToolSettings);
    e.builtin.clear();
    e.preview = {};
    save();
    emit changed();
    return true;
}

void BrushLibrary::move(int index, int to)
{
    if (index < 0 || index >= count() || to < 0 || to >= count() || to == index) return;
    edit([&] {
        Entry e = std::move(all_[static_cast<size_t>(index)]);
        all_.erase(all_.begin() + index);
        all_.insert(all_.begin() + to, std::move(e));
        return true;
    });
}

void BrushLibrary::reset()
{
    all_.clear();
    for (const img::BrushPreset& p : img::builtinBrushPresets()) all_.push_back({p, p.name});
    QSettings().remove(QStringLiteral("brushes/library"));
    emit changed();
}

QString BrushLibrary::nextName(const QString& document) const
{
    if (!document.isEmpty()) {
        const auto taken = [this](const QString& name) {
            for (int i = 0; i < count(); ++i)
                if (QString::fromStdString(at(i)->name).compare(name, Qt::CaseInsensitive) == 0) return true;
            return false;
        };
        QString name = document;
        for (int n = 2; taken(name); ++n) name = QStringLiteral("%1 %2").arg(document, QString::number(n));
        return name;
    }
    // Compté depuis l'ouverture d'Imagine, quels que soient les noms de la bibliothèque (PhotoCraft #18228)
    return tr("Forme échantillon %1").arg(sampled_ + 1);
}

int BrushLibrary::count() const { return static_cast<int>(all_.size()); }

const img::BrushPreset* BrushLibrary::at(int index) const
{
    return index >= 0 && index < count() ? &all_[static_cast<size_t>(index)].preset : nullptr;
}

void markBrushPreset(QTreeWidget* list, const std::string& name, int rank)
{
    const int index = BrushLibrary::instance().indexOf(name, rank);
    QTreeWidgetItem* found = nullptr;
    if (index >= 0)
        for (QTreeWidgetItemIterator it(list); *it && !found; ++it)
            if (const QVariant i = (*it)->data(0, Qt::UserRole); i.isValid() && i.toInt() == index) found = *it;
    if (found == list->currentItem() && (found || list->selectedItems().isEmpty())) return;
    list->setCurrentItem(found);
    if (!found) list->clearSelection();
}

// Une recherche garde les dossiers qui contiennent une correspondance
static bool filterPresets(QTreeWidgetItem* parent, const QString& text, bool contents)
{
    bool any = false;
    for (int i = 0; i < parent->childCount(); ++i) {
        auto* item = parent->child(i);
        const bool match = text.isEmpty() || item->text(0).contains(text, Qt::CaseInsensitive);
        const bool child = filterPresets(item, match && contents ? QString() : text, contents);
        item->setHidden(!match && !child);
        if (!text.isEmpty() && (child || (match && !contents))) item->setExpanded(true);
        any |= match || child;
    }
    return any;
}

void searchBrushList(QTreeWidget* list, const QString& text, bool groupContents)
{
    const bool was = list->property("searching").toBool();
    list->setProperty("searching", true);
    filterPresets(list->invisibleRootItem(), text.trimmed(), groupContents);
    if (!text.trimmed().isEmpty()) return;
    list->setProperty("searching", false);
    if (was) restoreBrushFolders(list);
}

void restoreBrushFolders(QTreeWidget* list)
{
    const QSignalBlocker quiet(list);
    const QStringList closed = closedFolders(list);
    for (QTreeWidgetItemIterator it(list); *it; ++it)
        if ((*it)->data(0, kFolderPath).isValid()) (*it)->setExpanded(!closed.contains(folderKey(*it)));
    list->doItemsLayout(); // la grille n'a pas vu passer ces signaux
}

void fillBrushPresetList(QTreeWidget* list, int iconWidth, int iconHeight, bool editable)
{
    if (!list->property("foldersKept").toBool()) {
        list->setProperty("foldersKept", true);
        if (!editable) list->setItemDelegate(new ColorChipDelegate(list));
        // Une recherche ouvre les dossiers qui répondent : elle ne change pas ce qui est gardé
        const auto keep = [list](bool closed) {
            return [list, closed](const QTreeWidgetItem* item) {
                if (list->property("searching").toBool()) return;
                QStringList folders = closedFolders(list);
                folders.removeAll(folderKey(item));
                if (closed) folders << folderKey(item);
                QSettings().setValue(foldersKey(list), folders);
            };
        };
        QObject::connect(list, &QTreeWidget::itemCollapsed, list, keep(true));
        QObject::connect(list, &QTreeWidget::itemExpanded, list, keep(false));
    }
    const QSignalBlocker quiet(list);
    const QStringList closed = closedFolders(list);
    list->clear();
    const BrushLibrary& lib = BrushLibrary::instance();
    QPixmap pad(iconWidth, iconHeight);
    pad.fill(Qt::transparent);
    QPainter painter(&pad);
    icons::get(QStringLiteral("folder")).paint(&painter, QRect(2, (iconHeight - 16) / 2, 16, 16));
    painter.end();
    const QIcon icon(pad);
    // L’ordre des formes est celui de la bibliothèque. Une suite de chemins voisins partage ses dossiers parents.
    for (int i = 0; i < lib.count(); ++i) {
        const img::BrushPreset& p = *lib.at(i);
        auto* folder = list->invisibleRootItem();
        QStringList path;
        if (p.group.empty()) path.append(QString());
        const auto enter = [&](const std::string& name) {
            const QString label = QString::fromStdString(name);
            path.append(label);
            auto* last = folder->childCount() ? folder->child(folder->childCount() - 1) : nullptr;
            if (last && last->data(0, kFolderPath).toStringList() == path) folder = last;
            else {
                folder = new QTreeWidgetItem(folder, {label});
                folder->setData(0, kFolderPath, path);
                folder->setFlags(editable ? Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable | Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled : Qt::ItemIsEnabled);
                folder->setIcon(0, icon);
                folder->setExpanded(!closed.contains(folderKey(folder)));
            }
        };
        if (!p.group.empty()) enter(p.group);
        for (const auto& name : p.folder) enter(name);
        auto* item = new QTreeWidgetItem(folder, {QString::fromStdString(p.name)});
        if (editable) item->setFlags((item->flags() | Qt::ItemIsEditable) & ~Qt::ItemIsDropEnabled); // une forme se dépose à côté, pas dedans
        item->setIcon(0, lib.thumbnail(i, iconWidth, iconHeight));
        item->setData(0, Qt::UserRole, i);
        item->setToolTip(0, item->text(0));
        if (const auto& c = p.foreground) {
            const QColor color(c->r, c->g, c->b);
            item->setData(0, kChip, color);
            item->setData(0, Qt::AccessibleDescriptionRole, BrushesPanel::tr("Couleur enregistrée : %1").arg(color.name()));
        }
    }
}

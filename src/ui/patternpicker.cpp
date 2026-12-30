#include "patternpicker.h"

#include "presetpanel.h"
#include "colordialogs.h"
#include "core/pixelsource.h"

#include <QInputDialog>
#include <QKeyEvent>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>

QIcon patternIcon(const img::Pattern& pattern, QSize size, bool tiled)
{
    const auto shown = [](const img::Rgba8& c, int x, int y) { // sur damier pour la transparence
        const int checker = ((x / 4 + y / 4) % 2) ? 255 : 204;
        const auto ch = [&](uint8_t v) { return v + checker * (255 - c.a) / 255; };
        return qRgb(ch(c.r), ch(c.g), ch(c.b));
    };
    if (!tiled) {
        const int side = std::min(size.width(), size.height());
        const qint64 pw = std::max(pattern.width, 1), ph = std::max(pattern.height, 1), longer = std::max(pw, ph);
        const auto fit = [&](qint64 n) { return static_cast<int>(std::clamp<qint64>((n * side + longer / 2) / longer, 1, side)); };
        const auto source = [](int at, qint64 n, int over) { return static_cast<int>((2 * qint64{at} + 1) * n / (2 * qint64{over})); };
        const int w = fit(pw), h = fit(ph), left = (size.width() - w) / 2, top = (size.height() - h) / 2;
        QImage im(size, QImage::Format_ARGB32);
        im.fill(Qt::transparent);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) im.setPixel(left + x, top + y, shown(pattern.at(source(x, pw, w), source(y, ph, h)), left + x, top + y));
        return QIcon(QPixmap::fromImage(im));
    }
    QImage im(size, QImage::Format_RGB32);
    // Motif à l'échelle 1 (grands motifs : réduits pour tenir dans la vignette)
    const double scale = std::max({1.0, static_cast<double>(pattern.width) / size.width(), static_cast<double>(pattern.height) / size.height()});
    for (int y = 0; y < size.height(); ++y)
        for (int x = 0; x < size.width(); ++x) {
            im.setPixel(x, y, shown(pattern.at(static_cast<int>(x * scale), static_cast<int>(y * scale)), x, y));
        }
    QPainter p(&im);
    p.setPen(QColor(30, 30, 30));
    p.drawRect(0, 0, size.width() - 1, size.height() - 1);
    return QIcon(QPixmap::fromImage(im));
}

static constexpr const char* kFolderMime = "application/x-imagine-pattern-folder";
static constexpr Qt::ItemFlags kFolderFlags = Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled;

PatternPicker::PatternPicker(QWidget* parent) : QTreeWidget(parent)
{
    setHeaderHidden(true);
    setIconSize(QSize(32, 32));
    setIndentation(14);
    rebuild();
    connect(&PatternLibrary::instance(), &PatternLibrary::changed, this, &PatternPicker::rebuild);
    connect(this, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item) {
        const QVariant v = item->data(0, Qt::UserRole);
        if (v.isValid()) choose(v.toPoint().x(), v.toPoint().y());
    });
}

void PatternPicker::rebuild()
{
    // Garde les groupes ouverts d'une reconstruction à l'autre
    QSet<QString> open;
    for (int g = 0; g < topLevelItemCount(); ++g)
        if (topLevelItem(g)->isExpanded()) open.insert(topLevelItem(g)->text(0));
    QSet<QByteArray> selected;
    for (auto* item : selectedItems()) selected.insert(item->data(0, Qt::UserRole + 1).toByteArray());
    selected.remove({}); // un groupe
    const bool first = topLevelItemCount() == 0;
    clear();
    const auto& groups = PatternLibrary::instance().groups();
    for (size_t g = 0; g < groups.size(); ++g) {
        auto* group = new QTreeWidgetItem(this, {QString::fromStdString(groups[g].name)});
        group->setFlags(libraryActions_ ? kFolderFlags : Qt::ItemFlags(Qt::ItemIsEnabled));
        for (size_t i = 0; i < groups[g].items.size(); ++i) {
            const img::Pattern& p = groups[g].items[i];
            auto* item = new QTreeWidgetItem(group, {QString::fromStdString(p.name)});
            item->setIcon(0, patternIcon(p, iconSize()));
            // Le mode du document d'où il vient, quand le motif le garde
            const QString mode = p.table ? colorui::modeName(img::ColorMode::Indexed) : p.exact ? colorui::modeName(p.exact->plane.pixels.color()->format.mode) : QString();
            item->setToolTip(0, item->text(0) + QLatin1Char(' ') + (mode.isEmpty() ? tr("(%1 × %2 pixels)").arg(p.width).arg(p.height) : tr("(%1 × %2 pixels, mode %3)").arg(p.width).arg(p.height).arg(mode)));
            item->setData(0, Qt::UserRole, QPoint(static_cast<int>(g), static_cast<int>(i)));
            const auto id = QByteArray::fromStdString(p.id);
            item->setData(0, Qt::UserRole + 1, id);
            if (selected.contains(id)) item->setSelected(true);
        }
        group->setExpanded(first ? g == 0 : open.contains(group->text(0)) || g + 1 == groups.size());
    }
}

void PatternPicker::choose(int group, int index)
{
    const auto& groups = PatternLibrary::instance().groups();
    if (group < 0 || group >= static_cast<int>(groups.size())) return;
    const auto& items = groups[static_cast<size_t>(group)].items;
    if (index < 0 || index >= static_cast<int>(items.size())) return;
    emit chosen(items[static_cast<size_t>(index)]);
}

void PatternPicker::showPattern(const img::Pattern& pattern)
{
    const auto& groups = PatternLibrary::instance().groups();
    for (size_t g = 0; g < groups.size(); ++g)
        for (size_t i = 0; i < groups[g].items.size(); ++i) {
            const img::Pattern& p = groups[g].items[i];
            if (p.id != pattern.id || p.name != pattern.name || p.width != pattern.width || p.height != pattern.height || p.rgba != pattern.rgba) continue;
            QTreeWidgetItem* group = topLevelItem(static_cast<int>(g));
            group->setExpanded(true);
            setCurrentItem(group->child(static_cast<int>(i)));
            scrollToItem(currentItem());
            return;
        }
}

QList<int> PatternPicker::selectedPatterns() const
{
    QList<int> indices;
    int offset = 0;
    for (int i = 0; i < topLevelItemCount(); ++i) {
        const auto* group = topLevelItem(i);
        for (int j = 0; j < group->childCount(); ++j)
            if (group->child(j)->isSelected()) indices.push_back(offset + j);
        offset += group->childCount();
    }
    return indices;
}

std::string PatternPicker::selectedId() const
{
    const auto items = selectedItems();
    return items.size() == 1 ? items.front()->data(0, Qt::UserRole + 1).toByteArray().toStdString() : std::string();
}

int PatternPicker::selectedGroup() const
{
    const auto items = selectedItems();
    return items.size() == 1 ? indexOfTopLevelItem(items.front()) : -1;
}

QMimeData* PatternPicker::mimeData(const QList<QTreeWidgetItem*>& items) const
{
    if (items.isEmpty()) return nullptr;
    if (!items.front()->parent()) return presetFolderMime(kFolderMime, indexOfTopLevelItem(items.front()));
    auto* data = new QMimeData; // l'identifiant, puis le nom
    data->setData(QLatin1String(kMime), items.front()->data(0, Qt::UserRole + 1).toByteArray() + '\n' + items.front()->text(0).toUtf8());
    return data;
}

// Ce que la liste accepte : un de ses dossiers
QStringList PatternPicker::mimeTypes() const { return {QLatin1String(kFolderMime)}; }

bool PatternPicker::dropMimeData(QTreeWidgetItem* parent, int index, const QMimeData* data, Qt::DropAction)
{
    const int at = libraryActions_ ? PatternLibrary::instance().moveGroup(presetFolderFrom(kFolderMime, data), presetFolderPlace(this, parent, index)) : -1;
    if (at < 0) return false;
    setCurrentItem(topLevelItem(at));
    return true;
}

const img::Pattern* PatternPicker::presetFromMime(const QMimeData* data)
{
    if (!data || !data->hasFormat(QLatin1String(kMime))) return nullptr;
    const QByteArray bytes = data->data(QLatin1String(kMime));
    const qsizetype cut = bytes.indexOf('\n');
    const std::string id = bytes.left(std::max<qsizetype>(cut, 0)).toStdString();
    if (!id.empty())
        for (const img::PatternGroup& g : PatternLibrary::instance().groups())
            for (const img::Pattern& p : g.items)
                if (p.id == id) return &p;
    return PatternLibrary::instance().find(bytes.mid(cut + 1).toStdString());
}

void PatternPicker::enableLibraryActions()
{
    libraryActions_ = true;
    for (int g = 0; g < topLevelItemCount(); ++g) topLevelItem(g)->setFlags(kFolderFlags);
    connect(this, &QAbstractItemView::iconSizeChanged, this, [this](QSize size) {
        const auto& groups = PatternLibrary::instance().groups();
        for (int g = 0; g < topLevelItemCount(); ++g) {
            auto* group = topLevelItem(g);
            for (int i = 0; i < group->childCount(); ++i)
                group->child(i)->setIcon(0, patternIcon(groups[static_cast<size_t>(g)].items[static_cast<size_t>(i)], size));
        }
    });
    // Double-clic sur un motif : le renommer ; sur un groupe, l'ouvrir ou le fermer (PhotoCraft)
    connect(this, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) {
        if (item->parent() && item->isSelected()) renameSelected();
    }, Qt::QueuedConnection);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setDragEnabled(true);
    setDragDropMode(QAbstractItemView::DragDrop);
    setDefaultDropAction(Qt::CopyAction);
    setContextMenuPolicy(Qt::CustomContextMenu);
    connect(this, &QWidget::customContextMenuRequested, this, [this](QPoint at) {
        auto* item = itemAt(at);
        if (!item) return; // sous les motifs : aucun menu (PhotoCraft #31575)
        if (item->parent() && !item->isSelected()) setCurrentItem(item);
        QMenu menu(this);
        fillMenu(menu);
        menu.exec(viewport()->mapToGlobal(at));
    });
}

void PatternPicker::fillMenu(QMenu& menu)
{
    const auto indices = selectedPatterns();
    if (canDefine_) {
        auto* create = menu.addAction(tr("Nouveau motif…"), this, &PatternPicker::newRequested);
        create->setObjectName(QStringLiteral("patternsNew"));
        create->setEnabled(canDefine_());
        menu.addSeparator();
    }
    auto* load = menu.addAction(tr("Importer des motifs…"), this, [this] { PatternLibrary::instance().askImport(this); });
    load->setObjectName(QStringLiteral("patternsImport"));
    auto* save = menu.addAction(tr("Exporter les motifs sélectionnés…"), this, [this] { PatternLibrary::instance().askExport(this, selectedPatterns()); });
    save->setObjectName(QStringLiteral("patternsExport"));
    save->setEnabled(!indices.isEmpty());
    menu.addSeparator();
    const bool group = selectedGroup() >= 0;
    auto* rename = menu.addAction(group ? tr("Renommer le groupe…") : tr("Renommer le motif…"), this, &PatternPicker::renameSelected);
    rename->setObjectName(QStringLiteral("patternsRename"));
    rename->setEnabled(group || indices.size() == 1);
    auto* remove = menu.addAction(group ? tr("Supprimer le groupe…") : tr("Supprimer les motifs sélectionnés…"), this, &PatternPicker::deleteSelected);
    remove->setObjectName(QStringLiteral("patternsDelete"));
    remove->setEnabled(group || !indices.isEmpty());
}

void PatternPicker::renameSelected()
{
    bool ok = false;
    if (const int group = selectedGroup(); group >= 0) {
        const auto name = QInputDialog::getText(this, tr("Renommer le groupe"), tr("Nom :"), QLineEdit::Normal, topLevelItem(group)->text(0), &ok);
        if (ok && PatternLibrary::instance().renameGroup(group, name)) setCurrentItem(topLevelItem(group));
        return;
    }
    const auto indices = selectedPatterns();
    if (indices.size() != 1) return;
    const auto name = QInputDialog::getText(this, tr("Renommer le motif"), tr("Nom :"), QLineEdit::Normal, PatternLibrary::instance().names().at(indices.front()), &ok);
    if (ok) PatternLibrary::instance().rename(indices.front(), name);
}

void PatternPicker::deleteSelected()
{
    if (const int group = selectedGroup(); group >= 0) {
        const auto* item = topLevelItem(group);
        if (!item->childCount() || QMessageBox::question(this, tr("Motifs"), tr("Supprimer le groupe « %1 » et ses motifs ?").arg(item->text(0)),
                                                         QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
            PatternLibrary::instance().removeGroup(group);
        return;
    }
    const auto indices = selectedPatterns();
    if (indices.isEmpty()) return;
    const auto question = indices.size() == 1 ? tr("Supprimer le motif « %1 » ?").arg(PatternLibrary::instance().names().at(indices.front()))
                                              : tr("Supprimer les %1 motifs sélectionnés ?").arg(indices.size());
    if (QMessageBox::question(this, tr("Motifs"), question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
        PatternLibrary::instance().removeSelected(indices);
}

bool PatternPicker::event(QEvent* e)
{
    if (libraryActions_ && (e->type() == QEvent::ShortcutOverride || e->type() == QEvent::KeyPress)) {
        const auto* key = static_cast<QKeyEvent*>(e);
        const bool rename = key->key() == Qt::Key_F2;
        if (!key->modifiers() && (rename || key->key() == Qt::Key_Delete || key->key() == Qt::Key_Backspace)) {
            e->accept();
            if (e->type() == QEvent::KeyPress && !key->isAutoRepeat()) {
                if (rename) renameSelected();
                else deleteSelected();
            }
            return true;
        }
    }
    return QTreeWidget::event(e);
}

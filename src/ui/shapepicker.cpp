#include "shapepicker.h"
#include "core/psd/csh.h"
#include "presetguard.h"

#include <QCoreApplication>
#include <QFileDialog>
#include <QFileInfo>
#include <QKeyEvent>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QSignalBlocker>
#include <QPainter>
#include <QSet>
#include <QSettings>

#include <algorithm>

namespace {

// Le glisser reste dans Imagine. Garder une copie exacte de la forme, indépendante du classement
// de la bibliothèque et sans arrondir les coordonnées des points lors d’une conversion en texte.
constexpr auto kShapeMime = "application/x-imagine-shape";
class ShapeMimeData final : public QMimeData {
public:
    explicit ShapeMimeData(const QModelIndex& index) : source(index) { setData(QLatin1String(kShapeMime), {}); }
    QPersistentModelIndex source;
    std::optional<img::ShapePreset> shape;
};

QString mineName() { return QObject::tr("Mes formes"); }

} // namespace

ShapeLibrary& ShapeLibrary::instance()
{
    static ShapeLibrary library;
    return library;
}

namespace {

// Formes gardées dans des réglages : toute la liste retouchée (« groupe », « nom », « tracé », et l'identifiant d'un .csh), ou
// les seules formes créées (« nom », « tracé »), dans « Mes formes ». edited : la liste entière a été lue ; lost : des lignes
// sont illisibles
std::vector<img::ShapeGroup> readShapes(const QSettings& settings, bool* edited, bool* lost = nullptr)
{
    const auto skip = [lost] {
        if (lost) *lost = true;
    };
    std::vector<img::ShapeGroup> groups;
    *edited = settings.contains(QStringLiteral("shapes/library"));
    if (*edited) {
        for (const QString& line : settings.value(QStringLiteral("shapes/library")).toStringList()) {
            const QStringList f = line.split(QLatin1Char('\t'));
            if (f.size() != 3 && f.size() != 4) {
                skip();
                continue;
            }
            if (f[1].isEmpty() && f[2].isEmpty() && !f[0].isEmpty()) {
                groups.push_back({f[0].toStdString(), {}}); // dossier vide
                continue;
            }
            auto path = img::parseShape(f[2].toStdString());
            if (!path) {
                skip();
                continue;
            }
            if (groups.empty() || groups.back().name != f[0].toStdString()) groups.push_back({f[0].toStdString(), {}});
            groups.back().items.push_back({f[1].toStdString(), std::move(*path), f.value(3).toStdString()});
        }
        return groups;
    }
    img::ShapeGroup mine{mineName().toStdString(), {}};
    for (const QString& line : settings.value(QStringLiteral("shapes/custom")).toStringList()) {
        const qsizetype tab = line.indexOf(QLatin1Char('\t'));
        auto p = tab > 0 ? img::parseShape(line.mid(tab + 1).toStdString()) : std::nullopt;
        if (p) mine.items.push_back({line.left(tab).toStdString(), std::move(*p)});
        else skip();
    }
    if (!mine.items.empty()) groups.push_back(std::move(mine));
    return groups;
}

} // namespace

void ShapeLibrary::reload()
{
    groups_ = img::builtinShapes();
    edited_ = false;
    bool edited = false, lost = false;
    std::vector<img::ShapeGroup> saved = readShapes(QSettings(), &edited, &lost);
    if (lost) presetguard::keep(edited ? QStringLiteral("shapes/library") : QStringLiteral("shapes/custom"), QCoreApplication::translate("PresetGuard", "Formes personnalisées"));
    if (edited) {
        groups_ = std::move(saved);
        edited_ = true;
    } else
        for (img::ShapeGroup& g : saved) groups_.push_back(std::move(g));
    emit changed();
}

int ShapeLibrary::migrateFrom(QSettings& other)
{
    bool edited = false;
    int added = 0;
    for (img::ShapeGroup& g : readShapes(other, &edited)) {
        if (std::any_of(groups_.begin(), groups_.end(), [&](const img::ShapeGroup& e) { return e.name == g.name; })) continue;
        groups_.push_back(std::move(g));
        ++added;
    }
    if (added) {
        edited_ = true;
        save();
        emit changed();
    }
    return added;
}

void ShapeLibrary::add(img::ShapePreset shape)
{
    const std::string mine = mineName().toStdString();
    const auto target = std::find_if(groups_.begin(), groups_.end(), [&](const auto& g) { return g.name == mine; });
    if (target == groups_.end()) groups_.push_back({mine, {std::move(shape)}});
    else target->items.push_back(std::move(shape));
    save();
    emit changed();
}

void ShapeLibrary::save() const
{
    if (!presetguard::mayWrite(QStringLiteral("shapes/library")) || !presetguard::mayWrite(QStringLiteral("shapes/custom"))) return;
    QSettings settings;
    if (edited_) {
        QStringList lines;
        for (const img::ShapeGroup& g : groups_) {
            if (g.items.empty()) lines << QString::fromStdString(g.name) + QStringLiteral("\t\t");
            for (const img::ShapePreset& s : g.items)
                lines << QString::fromStdString(g.name) + QLatin1Char('\t') + QString::fromStdString(s.name) + QLatin1Char('\t') +
                             QString::fromStdString(img::shapeToText(s.path)) + (s.id.empty() ? QString() : QLatin1Char('\t') + QString::fromStdString(s.id));
        }
        settings.setValue(QStringLiteral("shapes/library"), lines);
        settings.remove(QStringLiteral("shapes/custom"));
        return;
    }
    QStringList lines;
    if (!groups_.empty() && groups_.back().name == mineName().toStdString())
        for (const img::ShapePreset& s : groups_.back().items)
            lines << QString::fromStdString(s.name) + QLatin1Char('\t') + QString::fromStdString(img::shapeToText(s.path));
    settings.setValue(QStringLiteral("shapes/custom"), lines);
}

// Un fichier entier ou rien ; les noms déjà pris reçoivent un numéro (PhotoCraft #5493)
QString ShapeLibrary::importFile(const QString& path, QString* group)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return file.errorString();
    const QByteArray data = file.readAll();
    auto read = img::psd::readCsh({reinterpret_cast<const uint8_t*>(data.constData()), static_cast<size_t>(data.size())});
    if (!read.error.empty()) return QString::fromStdString(read.error);
    const auto single = [](const std::string& text) { return QString::fromStdString(text).simplified(); }; // une ligne des réglages
    const auto free = [](QSet<QString>& taken, const QString& base) {
        QString name = base;
        for (int n = 2; taken.contains(name); ++n) name = QStringLiteral("%1 %2").arg(base).arg(n);
        taken.insert(name);
        return name;
    };
    QSet<QString> folders, taken;
    for (const img::ShapeGroup& g : groups_) {
        folders.insert(QString::fromStdString(g.name));
        for (const img::ShapePreset& s : g.items) taken.insert(QString::fromStdString(s.name));
    }
    const QString stem = QFileInfo(path).completeBaseName().simplified();
    const QString folder = free(folders, stem.isEmpty() ? tr("Formes importées") : stem);
    for (img::ShapePreset& s : read.shapes) {
        const QString name = single(s.name);
        s.name = free(taken, name.isEmpty() ? tr("Forme") : name).toStdString();
        if (single(s.id).toStdString() != s.id) s.id.clear();
    }
    groups_.push_back({folder.toStdString(), std::move(read.shapes)});
    if (group) *group = folder;
    saveLibrary();
    return {};
}

void ShapeLibrary::askImport(QWidget* parent)
{
    const QString path = QFileDialog::getOpenFileName(parent, tr("Importer des formes"), {}, tr("Formes personnalisées (*.csh *.CSH)"));
    if (path.isEmpty()) return;
    if (const QString error = importFile(path); !error.isEmpty()) QMessageBox::warning(parent, tr("Importer des formes"), error);
}

// Jamais d'après le nom. Un fichier importé deux fois donne la même forme ; des tracés différents ne se départagent pas
const img::ShapePreset* ShapeLibrary::withId(const std::string& id) const
{
    const img::ShapePreset* found = nullptr;
    for (const img::ShapeGroup& g : groups_)
        for (const img::ShapePreset& s : g.items) {
            if (id.empty() || s.id != id) continue;
            if (found && img::shapeToText(found->path) != img::shapeToText(s.path)) return nullptr;
            if (!found) found = &s;
        }
    return found;
}

QStringList ShapeLibrary::names() const
{
    QStringList out;
    for (const img::ShapeGroup& g : groups_)
        for (const img::ShapePreset& s : g.items) out << QString::fromStdString(s.name);
    return out;
}

void ShapeLibrary::rename(int index, const QString& name)
{
    const QString text = name.trimmed();
    if (text.isEmpty() || text.contains(QLatin1Char('\t'))) return;
    for (img::ShapeGroup& g : groups_) {
        if (index < static_cast<int>(g.items.size())) {
            if (index < 0) return;
            auto& shape = g.items[static_cast<size_t>(index)];
            if (shape.name == text.toStdString()) return;
            const auto previous = shape;
            shape.name = text.toStdString();
            emit renamed(previous, text);
            saveLibrary();
            return;
        }
        index -= static_cast<int>(g.items.size());
    }
}

void ShapeLibrary::remove(int index)
{
    for (size_t gi = 0; gi < groups_.size(); ++gi) {
        img::ShapeGroup& g = groups_[gi];
        if (index < static_cast<int>(g.items.size())) {
            if (index < 0) return;
            g.items.erase(g.items.begin() + index);
            if (g.items.empty()) groups_.erase(groups_.begin() + static_cast<std::ptrdiff_t>(gi));
            saveLibrary();
            return;
        }
        index -= static_cast<int>(g.items.size());
    }
}

void ShapeLibrary::saveLibrary()
{
    edited_ = true;
    save();
    emit changed();
}

int ShapeLibrary::addGroup()
{
    for (int n = 1;; ++n) {
        const auto label = tr("Groupe %1").arg(n).toStdString();
        if (std::any_of(groups_.begin(), groups_.end(), [&](const auto& g) { return g.name == label; })) continue;
        groups_.push_back({label, {}});
        saveLibrary();
        return int(groups_.size()) - 1;
    }
}

// Les positions d’insertion proviennent du modèle avant le déplacement. Une ligne avant
// la destination décale donc celle-ci d’une place quand elle quitte la même liste.
int ShapeLibrary::moveGroup(int group, int before)
{
    const int count = int(groups_.size());
    if (group < 0 || group >= count || before < 0 || before > count) return -1;
    const int at = before > group ? before - 1 : before;
    if (group == at) return group;
    auto folder = std::move(groups_[group]);
    groups_.erase(groups_.begin() + group);
    groups_.insert(groups_.begin() + at, std::move(folder));
    saveLibrary();
    return at;
}

int ShapeLibrary::moveShape(int group, int index, int toGroup, int before)
{
    if (group < 0 || group >= int(groups_.size()) || toGroup < 0 || toGroup >= int(groups_.size())) return -1;
    auto& from = groups_[group].items;
    auto& to = groups_[toGroup].items;
    if (index < 0 || index >= int(from.size()) || before < 0 || before > int(to.size())) return -1;
    const int at = group == toGroup && before > index ? before - 1 : before;
    if (group == toGroup && at == index) return index;
    auto shape = std::move(from[index]);
    from.erase(from.begin() + index);
    to.insert(to.begin() + at, std::move(shape));
    saveLibrary();
    return at;
}

void ShapeLibrary::renameGroup(int group, const QString& name)
{
    const QString text = name.trimmed();
    if (group < 0 || group >= int(groups_.size()) || text.isEmpty() || text.contains(QLatin1Char('\t'))) return;
    // Le format de réglages identifie les groupes par leur nom. Ne pas en fusionner deux au redémarrage.
    if (std::any_of(groups_.begin(), groups_.end(), [&](const auto& g) { return g.name == text.toStdString(); })) return;
    groups_[group].name = text.toStdString();
    saveLibrary();
}

void ShapeLibrary::removeGroup(int group)
{
    if (group < 0 || group >= int(groups_.size())) return;
    groups_.erase(groups_.begin() + group);
    saveLibrary();
}

void ShapeLibrary::reset()
{
    groups_ = img::builtinShapes();
    edited_ = false;
    QSettings settings;
    settings.remove(QStringLiteral("shapes/library"));
    settings.remove(QStringLiteral("shapes/custom"));
    emit changed();
}

QString ShapeLibrary::nextName() const
{
    for (int n = 1;; ++n) {
        const std::string name = tr("Forme %1").arg(n).toStdString();
        bool used = false;
        for (const auto& g : groups_)
            for (const auto& s : g.items) used = used || s.name == name;
        if (!used) return QString::fromStdString(name);
    }
}

QIcon shapeIcon(const img::Path& path, QSize size)
{
    // La forme en gris foncé sur fond clair, avec une petite marge
    const int w = size.width(), h = size.height();
    const double m = std::max(1.0, w * 0.08);
    const img::Path fitted = img::fitPath(path, m, m, w - 2 * m, h - 2 * m, true);
    const std::vector<float> cov = img::pathCoverage(fitted, {0, 0, w, h});
    QImage im(w, h, QImage::Format_RGB32);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int v = 230 - static_cast<int>(std::lround(cov[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] * 190));
            im.setPixel(x, y, qRgb(v, v, v));
        }
    QPainter p(&im);
    p.setPen(QColor(30, 30, 30));
    p.drawRect(0, 0, w - 1, h - 1);
    return QIcon(QPixmap::fromImage(im));
}

ShapePicker::ShapePicker(QWidget* parent, bool folded) : QTreeWidget(parent), foldedAtFirst_(folded)
{
    setHeaderHidden(true);
    setIconSize(QSize(32, 32));
    setIndentation(14);
    rebuild();
    connect(&ShapeLibrary::instance(), &ShapeLibrary::changed, this, &ShapePicker::rebuild);
    connect(this, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item) {
        const QVariant v = item->data(0, Qt::UserRole);
        if (v.isValid()) choose(v.toPoint().x(), v.toPoint().y());
    });
}

void ShapePicker::enablePanelActions()
{
    setDragEnabled(true);
    setDragDropMode(QAbstractItemView::DragDrop);
    setDropIndicatorShown(true);
    setDefaultDropAction(Qt::CopyAction);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setExpandsOnDoubleClick(false);
    setContextMenuPolicy(Qt::CustomContextMenu);
    rebuild();
    connect(this, &QWidget::customContextMenuRequested, this, [this](QPoint at) {
        auto* item = itemAt(at);
        setCurrentItem(item);
        QMenu menu(this);
        fillMenu(menu);
        menu.exec(viewport()->mapToGlobal(at));
    });
    connect(this, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) { editItem(item); });
    connect(this, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item) {
        // Fermer l’éditeur avant que le changement de bibliothèque ne reconstruise toutes les listes.
        const QPersistentModelIndex index = indexFromItem(item);
        QMetaObject::invokeMethod(this, [this, index] {
            if (index.isValid()) renameRow(itemFromIndex(index));
        }, Qt::QueuedConnection);
    });
}

void ShapePicker::newGroup()
{
    const int row = ShapeLibrary::instance().addGroup();
    if (auto* folder = topLevelItem(row)) {
        setCurrentItem(folder);
        editItem(folder);
    }
}

void ShapePicker::fillMenu(QMenu& menu)
{
    if (!dragEnabled()) return;
    menu.addAction(tr("Nouveau groupe…"), this, &ShapePicker::newGroup)->setObjectName(QStringLiteral("newShapeGroup"));
    menu.addAction(tr("Importer des formes…"), this, [this] { ShapeLibrary::instance().askImport(this); })->setObjectName(QStringLiteral("importShapes"));
    const auto* item = currentItem();
    if (!item) return;
    const bool group = !item->parent();
    if (!group) {
        auto* move = menu.addMenu(tr("Déplacer vers"));
        move->setObjectName(QStringLiteral("moveShapeToGroup"));
        const QPersistentModelIndex source = currentIndex();
        for (int i = 0; i < topLevelItemCount(); ++i) {
            auto* target = topLevelItem(i);
            auto* action = move->addAction(QString(target->text(0)).replace(QLatin1Char('&'), QStringLiteral("&&")), this, [this, source, i] {
                if (source.isValid()) moveShape(source, i, -1);
            });
            action->setEnabled(target != item->parent());
        }
    }
    menu.addSeparator();
    menu.addAction(group ? tr("Renommer le groupe…") : tr("Renommer la forme…"), this, [this] {
        if (currentItem()) editItem(currentItem());
    })->setObjectName(QStringLiteral("renameShapePreset"));
    menu.addAction(group ? tr("Supprimer le groupe…") : tr("Supprimer la forme…"), this, &ShapePicker::deleteRow)
        ->setObjectName(QStringLiteral("deleteShapePreset"));
}

namespace {

int flatIndex(QTreeWidgetItem* item)
{
    const auto* tree = item->treeWidget();
    auto* parent = item->parent();
    int index = parent->indexOfChild(item);
    for (int i = 0; i < tree->indexOfTopLevelItem(parent); ++i)
        index += tree->topLevelItem(i)->childCount();
    return index;
}

} // namespace

void ShapePicker::renameRow(QTreeWidgetItem* item)
{
    const QString text = item->text(0).trimmed();
    auto& library = ShapeLibrary::instance();
    const QPersistentModelIndex index = indexFromItem(item);
    const int group = indexOfTopLevelItem(item->parent() ? item->parent() : item);
    const int row = item->parent() ? item->parent()->indexOfChild(item) : -1;
    if (row < 0) library.renameGroup(group, text);
    else library.rename(flatIndex(item), QString::fromStdU32String(text.toStdU32String().substr(0, 240))); // PhotoCraft #31963
    if (index.isValid()) rebuild(); // nom vide, inchangé ou déjà pris
    if (auto* folder = topLevelItem(group)) setCurrentItem(row < 0 ? folder : folder->child(row));
}

void ShapePicker::deleteRow()
{
    auto* item = currentItem();
    if (!item) return;
    const QPersistentModelIndex index = currentIndex();
    const QString question = item->parent() ? tr("Supprimer la forme « %1 » ?") : tr("Supprimer le groupe « %1 » et ses formes ?");
    if (QMessageBox::question(this, tr("Formes"), question.arg(item->text(0)), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes ||
        !index.isValid()) return;
    if (item->parent()) ShapeLibrary::instance().remove(flatIndex(item));
    else ShapeLibrary::instance().removeGroup(indexOfTopLevelItem(item));
}

bool ShapePicker::event(QEvent* e)
{
    if (dragEnabled() && state() != QAbstractItemView::EditingState && (e->type() == QEvent::ShortcutOverride || e->type() == QEvent::KeyPress)) {
        const auto* key = static_cast<QKeyEvent*>(e);
        const bool rename = key->key() == Qt::Key_F2;
        if (!key->modifiers() && (rename || key->key() == Qt::Key_Delete || key->key() == Qt::Key_Backspace)) {
            e->accept();
            if (e->type() == QEvent::KeyPress && !key->isAutoRepeat() && currentItem()) {
                if (rename) editItem(currentItem());
                else deleteRow();
            }
            return true;
        }
    }
    return QTreeWidget::event(e);
}

QStringList ShapePicker::mimeTypes() const { return {QLatin1String(kShapeMime)}; }

QMimeData* ShapePicker::mimeData(const QList<QTreeWidgetItem*>& items) const
{
    if (!dragEnabled() || items.size() != 1) return nullptr;
    const QModelIndex source = indexFromItem(items.front());
    if (!items.front()->parent()) return new ShapeMimeData(source);
    const auto& groups = ShapeLibrary::instance().groups();
    const QPoint pos = items.front()->data(0, Qt::UserRole).toPoint();
    if (pos.x() < 0 || pos.x() >= int(groups.size())) return nullptr;
    const auto& shapes = groups[pos.x()].items;
    if (pos.y() < 0 || pos.y() >= int(shapes.size())) return nullptr;
    auto* data = new ShapeMimeData(source);
    data->shape = shapes[pos.y()];
    return data;
}

const img::ShapePreset* ShapePicker::presetFromMime(const QMimeData* data)
{
    const auto* payload = dynamic_cast<const ShapeMimeData*>(data);
    return payload && payload->shape ? &*payload->shape : nullptr;
}

bool ShapePicker::moveShape(QModelIndex source, int destination, int before)
{
    auto* folder = topLevelItem(destination);
    if (!folder || !source.isValid() || !source.parent().isValid()) return false;
    const int at = ShapeLibrary::instance().moveShape(source.parent().row(), source.row(), destination, before < 0 ? folder->childCount() : before);
    if (at < 0) return false;
    folder = topLevelItem(destination);
    folder->setExpanded(true);
    setCurrentItem(folder->child(at));
    return true;
}

bool ShapePicker::dropMimeData(QTreeWidgetItem* parent, int index, const QMimeData* data, Qt::DropAction action)
{
    const auto* payload = dynamic_cast<const ShapeMimeData*>(data);
    if (!dragEnabled() || action != Qt::CopyAction || !payload || !payload->source.isValid()) return false;
    // Le même glisser copie le tracé sur le canevas ou déplace sa ligne dans la bibliothèque.
    // La bibliothèque reconstruit les vues. Qt ne doit pas supprimer une deuxième fois la source.
    if (!payload->shape) {
        if (parent && parent->parent()) return false;
        const int before = parent ? indexOfTopLevelItem(parent) : index < 0 ? topLevelItemCount() : index;
        const int at = ShapeLibrary::instance().moveGroup(payload->source.row(), before);
        if (at < 0) return false;
        setCurrentItem(topLevelItem(at));
        return true;
    }
    if (!parent) return false;
    if (parent->parent()) {
        index = parent->parent()->indexOfChild(parent);
        parent = parent->parent();
    }
    return moveShape(payload->source, indexOfTopLevelItem(parent), index);
}

void ShapePicker::rebuild()
{
    const QSignalBlocker block(this);
    QSet<QString> open;
    for (int g = 0; g < topLevelItemCount(); ++g)
        if (topLevelItem(g)->isExpanded()) open.insert(topLevelItem(g)->text(0));
    const bool first = topLevelItemCount() == 0;
    clear();
    const auto& groups = ShapeLibrary::instance().groups();
    std::vector<QTreeWidgetItem*> mine;
    for (size_t g = 0; g < groups.size(); ++g) {
        // Barre d'options : les formes créées, après le dernier groupe et hors d'un groupe ; le panneau Formes garde le leur
        // (PhotoCraft #14296)
        const bool loose = foldedAtFirst_ && !dragEnabled() && groups[g].name == mineName().toStdString();
        auto* group = loose ? nullptr : new QTreeWidgetItem(this, {QString::fromStdString(groups[g].name)});
        if (group) group->setFlags(dragEnabled() ? Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable | Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled : Qt::ItemFlags(Qt::ItemIsEnabled));
        for (size_t i = 0; i < groups[g].items.size(); ++i) {
            const img::ShapePreset& s = groups[g].items[i];
            auto* item = new QTreeWidgetItem(group, {QString::fromStdString(s.name)});
            if (dragEnabled()) item->setFlags(item->flags() | Qt::ItemIsEditable);
            item->setIcon(0, shapeIcon(s.path, iconSize()));
            item->setData(0, Qt::UserRole, QPoint(static_cast<int>(g), static_cast<int>(i)));
            if (loose) mine.push_back(item);
        }
        if (group) group->setExpanded(first ? (foldedAtFirst_ ? false : g == 0) : open.contains(group->text(0)) || (!foldedAtFirst_ && g + 1 == groups.size()));
    }
    for (QTreeWidgetItem* item : mine) addTopLevelItem(item);
}

void ShapePicker::choose(int group, int index)
{
    const auto& groups = ShapeLibrary::instance().groups();
    if (group < 0 || group >= static_cast<int>(groups.size())) return;
    const auto& items = groups[static_cast<size_t>(group)].items;
    if (index < 0 || index >= static_cast<int>(items.size())) return;
    emit chosen(items[static_cast<size_t>(index)]);
}

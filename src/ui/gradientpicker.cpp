#include "gradientpicker.h"

#include "core/psd/grd.h"
#include "gradienteditor.h"
#include "presetguard.h"
#include "presetpanel.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QHeaderView>
#include <QKeyEvent>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QSaveFile>
#include <QScopedValueRollback>
#include <QPainter>
#include <QPixmapCache>
#include <QSettings>

#include <algorithm>
#include <QTreeWidgetItemIterator>

#include <set>

namespace {
std::array<float, 3> rgbOf(const QColor& c)
{
    return {static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF())};
}
} // namespace

static QIcon gradientThumbnail(const img::GradientStops& stops, QSize size, bool diagonal)
{
    // La barre des tâches contextuelle refait sa liste à chaque étape : les vignettes déjà dessinées resservent
    static_assert(sizeof(img::GradientStops::value_type) == 5 * sizeof(float));
    const QString key = QStringLiteral("gradient/%1x%2/%3/").arg(size.width()).arg(size.height()).arg(diagonal) +
                        QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(stops.data()), static_cast<qsizetype>(stops.size() * sizeof(stops[0]))).toBase64());
    QPixmap drawn;
    if (QPixmapCache::find(key, &drawn)) return QIcon(drawn);
    QImage im(size, QImage::Format_RGB32);
    // Chaque anti-diagonale partage une couleur, de l'angle supérieur gauche à l'angle inférieur droit.
    const int steps = size.width() - 1 + (diagonal ? size.height() - 1 : 0);
    for (int i = 0; i <= steps; ++i) {
        const auto c = img::sampleGradient(stops, steps > 0 ? static_cast<float>(i) / static_cast<float>(steps) : 0.0f);
        const int start = diagonal ? std::max(0, i - size.width() + 1) : 0;
        const int end = diagonal ? std::min(size.height(), i + 1) : size.height();
        for (int y = start; y < end; ++y) {
            const int x = diagonal ? i - y : i;
            const float checker = ((x / 4 + y / 4) % 2) ? 1.0f : 0.8f;
            const auto ch = [&](int k) { return std::clamp(c[static_cast<size_t>(k)] * c[3] + checker * (1 - c[3]), 0.0f, 1.0f); };
            im.setPixelColor(x, y, QColor::fromRgbF(ch(0), ch(1), ch(2)));
        }
    }
    QPainter p(&im);
    p.setPen(QColor(30, 30, 30));
    p.drawRect(0, 0, size.width() - 1, size.height() - 1);
    drawn = QPixmap::fromImage(im);
    QPixmapCache::insert(key, drawn);
    return QIcon(drawn);
}

QIcon gradientPresetIcon(const img::GradientStops& stops, QSize size)
{
    return gradientThumbnail(stops, size, false);
}

GradientStore& GradientStore::instance()
{
    static GradientStore store;
    return store;
}

namespace {

std::vector<img::GradientGroup> readGradients(const QSettings& settings, bool* lost = nullptr)
{
    const auto saved = QByteArray::fromBase64(settings.value(QStringLiteral("gradientLibrary")).toByteArray());
    std::vector<img::GradientGroup> groups;
    if (!saved.isEmpty()) {
        groups = img::grd::readLibrary({reinterpret_cast<const uint8_t*>(saved.data()), static_cast<size_t>(saved.size())});
        if (groups.empty()) { // bibliothèque illisible
            if (lost) *lost = true;
            return {};
        }
    }
    // Un .grd ne décrit que les dossiers traversés par un dégradé. Réinsérer les dossiers vides à leur rang.
    for (const auto& entry : settings.value(QStringLiteral("gradientEmptyFolders")).toList()) {
        const auto row = entry.toList();
        if (row.size() != 3 || row[2].toString().isEmpty()) continue;
        const int parent = row[0].toInt(), index = row[1].toInt();
        if (parent < -1 || parent >= static_cast<int>(groups.size())) continue;
        auto& folders = parent < 0 ? groups : groups[static_cast<size_t>(parent)].subgroups;
        if (index >= 0 && index <= static_cast<int>(folders.size()))
            folders.insert(folders.begin() + index, img::GradientGroup{row[2].toString().toStdString(), {}});
    }
    // Un .grd réunit les dossiers de même nom : le second y est numéroté, et retrouve ici le sien
    for (const auto& entry : settings.value(QStringLiteral("gradientSameNames")).toList()) {
        const auto row = entry.toList();
        const int index = row.size() == 3 ? row[0].toInt() : -1;
        if (index >= 0 && index < static_cast<int>(groups.size()) && groups[static_cast<size_t>(index)].name == row[1].toString().toStdString())
            groups[static_cast<size_t>(index)].name = row[2].toString().toStdString();
    }
    return groups;
}

} // namespace

GradientStore::GradientStore() { reload(); }

void GradientStore::reload()
{
    const QSettings settings;
    bool lost = false;
    groups_ = readGradients(settings, &lost);
    if (lost) presetguard::keep(QStringLiteral("gradientLibrary"), QCoreApplication::translate("PresetGuard", "Dégradés"));
    if (groups_.empty() && (lost || !settings.contains(QStringLiteral("gradientLibrary")))) groups_ = img::builtinGradients();
    emit changed();
}

int GradientStore::migrateFrom(QSettings& other)
{
    int added = 0;
    for (img::GradientGroup& g : readGradients(other)) {
        if (std::any_of(groups_.begin(), groups_.end(), [&](const img::GradientGroup& e) { return e.name == g.name; })) continue;
        groups_.push_back(std::move(g));
        ++added;
    }
    if (added) {
        save();
        emit changed();
    }
    return added;
}

void GradientStore::save()
{
    if (!presetguard::mayWrite(QStringLiteral("gradientLibrary"))) return;
    // Les dégradés par défaut ne sont pas écrits : ils suivent la langue de l'interface
    QSettings settings;
    if (groups_ == img::builtinGradients()) {
        settings.remove(QStringLiteral("gradientLibrary"));
        settings.remove(QStringLiteral("gradientEmptyFolders"));
        settings.remove(QStringLiteral("gradientSameNames"));
        return;
    }
    QVariantList empty, same;
    bool any = false;
    std::vector<img::GradientGroup> written = groups_;
    for (size_t i = 1; i < written.size(); ++i) {
        const std::string name = written[i].name;
        const auto taken = [&] {
            for (size_t k = 0; k < written.size(); ++k)
                if (k != i && (k < i ? written[k].name : groups_[k].name) == written[i].name) return true;
            return false;
        };
        if (std::none_of(written.begin(), written.begin() + static_cast<std::ptrdiff_t>(i), [&](const auto& g) { return g.name == name; })) continue;
        for (int n = 1; taken(); ++n) written[i].name = name + " " + std::to_string(n);
        same.push_back(QVariantList{static_cast<int>(i), QString::fromStdString(written[i].name), QString::fromStdString(name)});
    }
    for (int i = 0; i < static_cast<int>(written.size()); ++i) {
        const auto& group = written[static_cast<size_t>(i)];
        const bool hasItems = !group.items.empty() || std::any_of(group.subgroups.begin(), group.subgroups.end(), [](const auto& sub) { return !sub.items.empty(); });
        if (!hasItems) empty.push_back(QVariantList{-1, i, QString::fromStdString(group.name)});
        any |= hasItems;
        for (int j = 0; j < static_cast<int>(group.subgroups.size()); ++j) {
            const auto& sub = group.subgroups[static_cast<size_t>(j)];
            if (sub.items.empty()) empty.push_back(QVariantList{i, j, QString::fromStdString(sub.name)});
        }
    }
    QByteArray data;
    if (any) {
        const auto bytes = img::grd::writeLibrary(written);
        if (!bytes) return;
        data = QByteArray(reinterpret_cast<const char*>(bytes->data()), static_cast<qsizetype>(bytes->size())).toBase64();
    }
    settings.setValue(QStringLiteral("gradientLibrary"), data);
    if (empty.isEmpty()) settings.remove(QStringLiteral("gradientEmptyFolders"));
    else settings.setValue(QStringLiteral("gradientEmptyFolders"), empty);
    if (same.isEmpty()) settings.remove(QStringLiteral("gradientSameNames"));
    else settings.setValue(QStringLiteral("gradientSameNames"), same);
}

void GradientStore::setGroups(std::vector<img::GradientGroup> groups)
{
    groups_ = std::move(groups);
    save();
    emit changed();
}

int GradientStore::moveGroup(int group, int before)
{
    const int count = static_cast<int>(groups_.size());
    const int at = before > group ? before - 1 : before;
    if (group < 0 || group >= count || before < 0 || before > count || at == group) return -1;
    auto groups = groups_;
    auto folder = std::move(groups[static_cast<size_t>(group)]);
    groups.erase(groups.begin() + group);
    groups.insert(groups.begin() + at, std::move(folder));
    setGroups(std::move(groups));
    return at;
}

void GradientStore::reset()
{
    setGroups(img::builtinGradients());
}

void GradientStore::append(std::vector<img::GradientGroup> groups, bool sameName)
{
    auto lib = groups_;
    for (img::GradientGroup& g : groups) {
        if (sameName) {
            lib.push_back(std::move(g));
            continue;
        }
        const std::string base = g.name;
        const auto taken = [&] { return std::ranges::any_of(lib, [&](const img::GradientGroup& e) { return e.name == g.name; }); };
        for (int k = 1; taken(); ++k) g.name = base + " " + std::to_string(k);
        lib.push_back(std::move(g));
    }
    setGroups(std::move(lib));
}

namespace {
void names(const img::GradientGroup& g, std::vector<std::string>& out)
{
    for (const auto& s : g.subgroups) names(s, out);
    for (const auto& p : g.items) out.push_back(p.name);
}
} // namespace

QString GradientStore::add(img::GradientPreset preset, const QString& name)
{
    std::vector<std::string> taken;
    for (const auto& g : groups_) names(g, taken);
    const QString base = name.trimmed().isEmpty() ? tr("Personnalisé") : name.trimmed();
    QString unique = base;
    for (int k = 2; std::find(taken.begin(), taken.end(), unique.toStdString()) != taken.end(); ++k) unique = base + QLatin1Char(' ') + QString::number(k);
    preset.name = unique.toStdString();
    preset.folder.clear();
    auto lib = groups_;
    if (lib.empty()) lib.push_back({tr("Paramètres prédéfinis").toStdString(), {}, {}});
    lib.front().items.push_back(std::move(preset));
    setGroups(std::move(lib));
    return unique;
}

PresetImport GradientStore::importFile(const QString& path, QWidget* parent)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {{}, 0, tr("Impossible de lire le fichier."), {}};
    const QByteArray data = f.readAll();
    if (f.error() != QFileDevice::NoError) return {{}, 0, f.errorString(), {}};
    QString group = QFileInfo(path).completeBaseName().trimmed();
    if (group.isEmpty()) group = tr("Dégradés importés");
    QSet<QString> groups;
    std::vector<std::string> taken, existing;
    for (const auto& g : groups_) {
        const QString name = QString::fromStdString(g.name);
        groups.insert(name);
        names(g, name == group ? existing : taken);
    }
    const auto target = choosePresetGroup(parent, PresetKind::Gradients, group, groups, int(existing.size()));
    if (target.name.isEmpty()) return {};
    if (!target.replace) taken.insert(taken.end(), existing.begin(), existing.end());
    std::string error;
    auto imported = img::grd::importGradients(img::grd::View(reinterpret_cast<const uint8_t*>(data.data()), static_cast<size_t>(data.size())),
                                              target.name.toStdString(), taken, &error);
    if (!imported) return {{}, 0, QString::fromStdString(error), {}};
    PresetImport result{target.name, int(imported->names.size()), {}, {}};
    for (const auto& w : imported->warnings) result.notes.append(QString::fromStdString(w));
    // Le groupe reste intact si la lecture échoue.
    auto lib = groups_;
    if (target.replace) std::erase_if(lib, [&](const auto& g) { return g.name == imported->group.name; });
    lib.push_back(std::move(imported->group));
    setGroups(std::move(lib));
    return result;
}

QString GradientStore::exportFile(const QString& path, const std::vector<std::pair<img::GradientPreset, std::vector<std::string>>>& items)
{
    std::vector<img::grd::ExportItem> list;
    for (const auto& [preset, groups] : items) list.push_back({&preset, groups});
    std::string error;
    const auto bytes = img::grd::exportGradients(list, &error);
    if (!bytes) return QString::fromStdString(error);
    QSaveFile f(path);
    const auto size = static_cast<qint64>(bytes->size());
    if (!f.open(QIODevice::WriteOnly) || f.write(reinterpret_cast<const char*>(bytes->data()), size) != size || !f.commit())
        return tr("Impossible d'écrire le fichier.");
    return {};
}

GradientPicker::GradientPicker(QWidget* parent) : QTreeWidget(parent)
{
    setHeaderHidden(true);
    setIconSize(QSize(96, 18));
    setRootIsDecorated(true);
    setIndentation(14);
    rebuild();
    if (topLevelItemCount() > 0) topLevelItem(0)->setExpanded(true); // Basiques ouvert, comme dans Photoshop
    connect(&GradientStore::instance(), &GradientStore::changed, this, [this] {
        // Les groupes ouverts le restent ; deux groupes du même nom se distinguent par leur ordre
        std::multiset<QString> seen;
        std::set<std::pair<QString, size_t>> open;
        const auto place = [&](int g) {
            const QString name = topLevelItem(g)->text(0);
            seen.insert(name);
            return std::pair(name, seen.count(name));
        };
        for (int g = 0; g < topLevelItemCount(); ++g)
            if (const auto at = place(g); topLevelItem(g)->isExpanded()) open.insert(at);
        rebuild();
        seen.clear();
        for (int g = 0; g < topLevelItemCount(); ++g)
            if (open.contains(place(g))) topLevelItem(g)->setExpanded(true);
    });
    connect(this, &QAbstractItemView::iconSizeChanged, this, &GradientPicker::rebuildIcons);
    connect(this, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item) {
        if (const img::GradientPreset* p = presetAt(item)) emit chosen(*p);
    });
}

static constexpr const char* kFolderMime = "application/x-imagine-gradient-folder";
static constexpr Qt::ItemFlags kFolderFlags = Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable | Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled;

// Place d'un dégradé : groupe, sous-groupe (−1 : aucun), rang
void GradientPicker::rebuild()
{
    const QScopedValueRollback guard(rebuilding_, true);
    clear();
    groups_ = GradientStore::instance().groups();
    const auto add = [this](QTreeWidgetItem* parent, const std::vector<img::GradientPreset>& items, int g, int s) {
        for (size_t i = 0; i < items.size(); ++i) {
            auto* item = new QTreeWidgetItem(parent, {QString::fromStdString(items[i].name)});
            if (panel_) item->setFlags(item->flags() | Qt::ItemIsEditable);
            item->setData(0, Qt::UserRole, QVariantList{g, s, static_cast<int>(i)});
            item->setToolTip(0, item->text(0));
        }
    };
    for (size_t g = 0; g < groups_.size(); ++g) {
        auto* group = new QTreeWidgetItem(this, {QString::fromStdString(groups_[g].name)});
        group->setFlags(panel_ ? kFolderFlags : Qt::ItemFlags(Qt::ItemIsEnabled));
        group->setData(0, Qt::UserRole, QVariantList{static_cast<int>(g), -1, -1});
        // Les sous-groupes avant les dégradés du groupe, comme PhotoCraft
        for (size_t s = 0; s < groups_[g].subgroups.size(); ++s) {
            auto* sub = new QTreeWidgetItem(group, {QString::fromStdString(groups_[g].subgroups[s].name)});
            sub->setFlags(panel_ ? Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable : Qt::ItemIsEnabled);
            sub->setData(0, Qt::UserRole, QVariantList{static_cast<int>(g), static_cast<int>(s), -1});
            add(sub, groups_[g].subgroups[s].items, static_cast<int>(g), static_cast<int>(s));
        }
        add(group, groups_[g].items, static_cast<int>(g), -1);
    }
    rebuildIcons();
}

const img::GradientPreset* GradientPicker::presetAt(const QTreeWidgetItem* item) const
{
    if (!item) return nullptr;
    const QVariantList v = item->data(0, Qt::UserRole).toList();
    if (v.size() != 3) return nullptr;
    const int g = v[0].toInt(), s = v[1].toInt(), i = v[2].toInt();
    if (g < 0 || g >= static_cast<int>(groups_.size())) return nullptr;
    const img::GradientGroup& group = groups_[static_cast<size_t>(g)];
    if (s >= static_cast<int>(group.subgroups.size())) return nullptr;
    const auto& items = s < 0 ? group.items : group.subgroups[static_cast<size_t>(s)].items;
    return i >= 0 && i < static_cast<int>(items.size()) ? &items[static_cast<size_t>(i)] : nullptr;
}

std::optional<std::pair<img::GradientPreset, std::vector<std::string>>> GradientPicker::selectedPreset() const
{
    const QTreeWidgetItem* item = currentItem();
    const img::GradientPreset* p = presetAt(item);
    if (!p) return std::nullopt;
    const QVariantList v = item->data(0, Qt::UserRole).toList();
    const img::GradientGroup& group = groups_[static_cast<size_t>(v[0].toInt())];
    std::vector<std::string> path{group.name};
    if (v[1].toInt() >= 0) path.push_back(group.subgroups[static_cast<size_t>(v[1].toInt())].name);
    return std::make_pair(*p, path);
}

void GradientPicker::setColors(const QColor& foreground, const QColor& background)
{
    if (foreground == foreground_ && background == background_) return;
    foreground_ = foreground;
    background_ = background;
    rebuildIcons();
}

void GradientPicker::rebuildIcons()
{
    const QScopedValueRollback guard(rebuilding_, true);
    for (QTreeWidgetItemIterator it(this); *it; ++it)
        if (const img::GradientPreset* p = presetAt(*it))
            (*it)->setIcon(0, iconSize().isEmpty() ? QIcon() // Texte seul
                                                   : gradientThumbnail(img::resolveGradient(*p, rgbOf(foreground_), rgbOf(background_)), iconSize(),
                                                                       iconSize().width() == iconSize().height()));
}

void GradientPicker::choose(int group, int index)
{
    if (group < 0 || group >= topLevelItemCount()) return;
    QTreeWidgetItem* g = topLevelItem(group);
    const int subs = static_cast<int>(groups_[static_cast<size_t>(group)].subgroups.size());
    if (index < 0 || subs + index >= g->childCount()) return;
    QTreeWidgetItem* item = g->child(subs + index);
    setCurrentItem(item);
    if (const img::GradientPreset* p = presetAt(item)) emit chosen(*p);
}

void GradientPicker::showPreset(const QString& name)
{
    for (QTreeWidgetItemIterator it(this); *it; ++it)
        if (const img::GradientPreset* p = presetAt(*it); p && p->name == name.toStdString()) {
            setCurrentItem(*it);
            scrollToItem(*it);
            return;
        }
}

// Ce que la liste accepte : un de ses dossiers
QStringList GradientPicker::mimeTypes() const { return {QLatin1String(kFolderMime)}; }

bool GradientPicker::dropMimeData(QTreeWidgetItem* parent, int index, const QMimeData* data, Qt::DropAction)
{
    const int at = panel_ ? GradientStore::instance().moveGroup(presetFolderFrom(kFolderMime, data), presetFolderPlace(this, parent, index)) : -1;
    if (at < 0) return false;
    setCurrentItem(topLevelItem(at));
    return true;
}

QMimeData* GradientPicker::mimeData(const QList<QTreeWidgetItem*>& items) const
{
    // Le dégradé lui-même, comme un .grd d'un seul dégradé : la liste peut changer pendant le glisser
    const img::GradientPreset* p = items.isEmpty() ? nullptr : presetAt(items.front());
    if (!p) return items.isEmpty() || items.front()->parent() ? nullptr : presetFolderMime(kFolderMime, indexOfTopLevelItem(items.front()));
    const auto bytes = img::grd::writeLibrary({img::GradientGroup{"Dégradés", {*p}}});
    if (!bytes) return nullptr;
    auto* data = new QMimeData;
    data->setData(QLatin1String(kMime), QByteArray(reinterpret_cast<const char*>(bytes->data()), static_cast<qsizetype>(bytes->size())));
    return data;
}

std::optional<img::GradientPreset> GradientPicker::presetFromMime(const QMimeData* data)
{
    if (!data || !data->hasFormat(QLatin1String(kMime))) return std::nullopt;
    const QByteArray bytes = data->data(QLatin1String(kMime));
    const std::vector<img::GradientGroup> groups = img::grd::readLibrary(img::grd::View(reinterpret_cast<const uint8_t*>(bytes.data()), static_cast<size_t>(bytes.size())));
    for (const img::GradientGroup& g : groups)
        if (!g.items.empty()) return g.items.front();
    return std::nullopt;
}

// Seul le panneau gère la bibliothèque. Les sélecteurs des outils et des boîtes restent à choix simple.
void GradientPicker::enablePanelActions()
{
    panel_ = true;
    setDragEnabled(true);
    setDragDropMode(QAbstractItemView::DragDrop);
    setDefaultDropAction(Qt::CopyAction);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setExpandsOnDoubleClick(false);
    setContextMenuPolicy(Qt::CustomContextMenu);
    for (QTreeWidgetItemIterator it(this); *it; ++it) (*it)->setFlags((*it)->flags() | Qt::ItemIsEditable | Qt::ItemIsSelectable);
    for (int g = 0; g < topLevelItemCount(); ++g) topLevelItem(g)->setFlags(kFolderFlags);
    connect(this, &QWidget::customContextMenuRequested, this, [this](QPoint at) {
        if (auto* item = itemAt(at)) setCurrentItem(item);
        QMenu menu(this);
        fillMenu(menu);
        menu.exec(viewport()->mapToGlobal(at));
    });
    connect(this, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) { editItem(item); });
    connect(this, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item) {
        if (rebuilding_) return;
        // La mise à jour reconstruit toutes les listes. Attendre la fermeture de l'éditeur de la ligne.
        const QPersistentModelIndex index = indexFromItem(item);
        QMetaObject::invokeMethod(this, [this, index] {
            if (index.isValid()) renameRow(itemFromIndex(index));
        }, Qt::QueuedConnection);
    });
}

void GradientPicker::renameRow(QTreeWidgetItem* item)
{
    const auto row = item->data(0, Qt::UserRole).toList();
    const int g = row[0].toInt(), s = row[1].toInt(), i = row[2].toInt();
    auto groups = groups_;
    auto& top = groups[static_cast<size_t>(g)];
    auto& folder = s < 0 ? top : top.subgroups[static_cast<size_t>(s)];
    auto& label = i < 0 ? folder.name : folder.items[static_cast<size_t>(i)].name;
    const auto text = item->text(0).trimmed();
    const auto name = text.toStdString();
    if (name == label && text == item->text(0)) return;
    bool valid = !text.isEmpty();
    if (i < 0) {
        const auto& siblings = s < 0 ? groups : top.subgroups;
        valid = valid && static_cast<size_t>(text.toUcs4().size()) <= img::grd::kMaxFolderName &&
                std::none_of(siblings.begin(), siblings.end(), [&](const auto& other) { return &other != &folder && other.name == name; });
    } else {
        std::vector<std::string> taken;
        for (const auto& group : groups) names(group, taken);
        valid = valid && std::find(taken.begin(), taken.end(), name) == taken.end();
    }
    if (!valid || name == label) {
        const QScopedValueRollback guard(rebuilding_, true);
        item->setText(0, QString::fromStdString(label));
        return;
    }
    label = name;
    const bool open = item->isExpanded();
    GradientStore::instance().setGroups(std::move(groups));
    auto* renamed = topLevelItem(g);
    if (s >= 0) renamed = renamed->child(s);
    if (i >= 0) renamed = renamed->child((s < 0 ? int(groups_[static_cast<size_t>(g)].subgroups.size()) : 0) + i);
    for (auto* parent = renamed->parent(); parent; parent = parent->parent()) parent->setExpanded(true);
    if (open) renamed->setExpanded(true);
    setCurrentItem(renamed);
}

void GradientPicker::renameSelected(QWidget* owner)
{
    if (!selectedPreset()) return;
    const QPersistentModelIndex index = currentIndex();
    bool ok = false;
    const QString name = QInputDialog::getText(owner, tr("Renommer le dégradé"), tr("Nom :"), QLineEdit::Normal, currentItem()->text(0), &ok).trimmed();
    if (!ok || name.isEmpty() || !index.isValid()) return;
    auto* item = itemFromIndex(index);
    {
        const QScopedValueRollback guard(rebuilding_, true);
        item->setText(0, name);
    }
    renameRow(item);
}

void GradientPicker::exportSelected(QWidget* owner)
{
    if (const auto preset = selectedPreset()) exportGradientsFile(owner, {*preset});
}

void GradientPicker::askAppendDefaults(QWidget* owner)
{
    if (QMessageBox::question(owner, tr("Ajouter les dégradés par défaut"), tr("Ajouter les dégradés par défaut à la fin des dégradés prédéfinis ?"),
                              QMessageBox::Ok | QMessageBox::Cancel, QMessageBox::Ok) == QMessageBox::Ok)
        GradientStore::instance().append(img::builtinGradients());
}

void GradientPicker::deleteRow(QWidget* owner)
{
    const auto* item = currentItem();
    if (!item) return;
    const QPersistentModelIndex index = currentIndex();
    const auto row = item->data(0, Qt::UserRole).toList();
    const int g = row[0].toInt(), s = row[1].toInt(), i = row[2].toInt();
    const auto question = i < 0 ? tr("Supprimer le groupe « %1 » et ses dégradés ?") : tr("Supprimer le dégradé « %1 » ?");
    if (QMessageBox::question(owner ? owner : this, tr("Dégradés"), question.arg(item->text(0)), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes ||
        !index.isValid()) return;

    auto groups = groups_;
    if (i >= 0) {
        auto& top = groups[static_cast<size_t>(g)];
        auto& folder = s < 0 ? top : top.subgroups[static_cast<size_t>(s)];
        folder.items.erase(folder.items.begin() + i);
    } else if (s >= 0) {
        auto& sub = groups[static_cast<size_t>(g)].subgroups;
        sub.erase(sub.begin() + s);
    } else groups.erase(groups.begin() + g);
    GradientStore::instance().setGroups(std::move(groups));
}

std::vector<std::pair<img::GradientPreset, std::vector<std::string>>> GradientPicker::selectedGradients() const
{
    std::vector<std::pair<img::GradientPreset, std::vector<std::string>>> out;
    if (const auto preset = selectedPreset()) {
        out.push_back(*preset);
        return out;
    }
    if (!currentItem()) return out;
    const auto row = currentItem()->data(0, Qt::UserRole).toList();
    const auto& group = groups_[static_cast<size_t>(row[0].toInt())];
    const int s = row[1].toInt();
    for (int j = 0; j < static_cast<int>(group.subgroups.size()); ++j) {
        if (s >= 0 && s != j) continue;
        const auto& sub = group.subgroups[static_cast<size_t>(j)];
        for (const auto& preset : sub.items) out.push_back({preset, {group.name, sub.name}});
    }
    if (s < 0)
        for (const auto& preset : group.items) out.push_back({preset, {group.name}});
    return out;
}

void GradientPicker::fillMenu(QMenu& menu, QAbstractItemView* view)
{
    const bool group = currentItem() && !presetAt(currentItem());
    auto* rename = menu.addAction(group ? tr("Renommer le groupe…") : tr("Renommer le dégradé…"), this, [this, view] {
        if (currentItem()) (view ? view : this)->edit(currentIndex());
    });
    rename->setObjectName(QStringLiteral("gradientsRename"));
    rename->setEnabled(currentItem());
    auto* remove = menu.addAction(group ? tr("Supprimer le groupe…") : tr("Supprimer le dégradé…"), this, [this] { deleteRow(); });
    remove->setObjectName(QStringLiteral("gradientsDelete"));
    remove->setEnabled(currentItem());
    menu.addSeparator();
    auto* load = menu.addAction(tr("Importer des dégradés…"), this, [this] { importGradientsFile(this); });
    load->setObjectName(QStringLiteral("gradientsImport"));
    auto* save = menu.addAction(tr("Exporter les dégradés sélectionnés…"), this, [this] { exportGradientsFile(this, selectedGradients()); });
    save->setObjectName(QStringLiteral("gradientsExport"));
    save->setEnabled(!selectedGradients().empty());
    menu.addSeparator();
    // Ajouté à la suite, encore une fois et sous le même nom s'il y est déjà (PhotoCraft #17550)
    auto* legacy = menu.addAction(tr("Dégradés hérités"), this, [] { GradientStore::instance().append({img::legacyGradients()}, true); });
    legacy->setObjectName(QStringLiteral("gradientsAppendLegacy"));
}

bool GradientPicker::event(QEvent* e)
{
    if (panel_ && state() != QAbstractItemView::EditingState && (e->type() == QEvent::ShortcutOverride || e->type() == QEvent::KeyPress)) {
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

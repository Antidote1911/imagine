#include "gradientpicker.h"

#include "core/psd/grd.h"

#include <QFile>
#include <QFileInfo>
#include <QHeaderView>
#include <QMimeData>
#include <QPainter>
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

QIcon gradientPresetIcon(const img::GradientStops& stops, QSize size)
{
    QImage im(size, QImage::Format_RGB32);
    for (int x = 0; x < size.width(); ++x) {
        const auto c = img::sampleGradient(stops, size.width() > 1 ? static_cast<float>(x) / static_cast<float>(size.width() - 1) : 0.0f);
        for (int y = 0; y < size.height(); ++y) {
            const float checker = ((x / 4 + y / 4) % 2) ? 1.0f : 0.8f;
            const auto ch = [&](int k) { return std::clamp(c[static_cast<size_t>(k)] * c[3] + checker * (1 - c[3]), 0.0f, 1.0f); };
            im.setPixelColor(x, y, QColor::fromRgbF(ch(0), ch(1), ch(2)));
        }
    }
    QPainter p(&im);
    p.setPen(QColor(30, 30, 30));
    p.drawRect(0, 0, size.width() - 1, size.height() - 1);
    return QIcon(QPixmap::fromImage(im));
}

GradientStore& GradientStore::instance()
{
    static GradientStore store;
    return store;
}

namespace {

std::vector<img::GradientGroup> readGradients(const QSettings& settings)
{
    const QByteArray saved = QByteArray::fromBase64(settings.value(QStringLiteral("gradientLibrary")).toByteArray());
    if (saved.isEmpty()) return {};
    return img::grd::readLibrary(img::grd::View(reinterpret_cast<const uint8_t*>(saved.data()), static_cast<size_t>(saved.size())));
}

} // namespace

GradientStore::GradientStore()
{
    groups_ = readGradients(QSettings());
    if (groups_.empty()) groups_ = img::builtinGradients();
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
    // Les dégradés par défaut ne sont pas écrits : ils suivent la langue de l'interface
    QSettings settings;
    if (groups_.empty() || [this] {
            const auto builtin = img::builtinGradients();
            if (builtin.size() != groups_.size()) return false;
            for (size_t g = 0; g < builtin.size(); ++g)
                if (builtin[g].name != groups_[g].name || builtin[g].items.size() != groups_[g].items.size() || !groups_[g].subgroups.empty()) return false;
            return true;
        }()) {
        settings.remove(QStringLiteral("gradientLibrary"));
        return;
    }
    if (const auto bytes = img::grd::writeLibrary(groups_))
        settings.setValue(QStringLiteral("gradientLibrary"), QByteArray(reinterpret_cast<const char*>(bytes->data()), static_cast<qsizetype>(bytes->size())).toBase64());
}

void GradientStore::setGroups(std::vector<img::GradientGroup> groups)
{
    groups_ = std::move(groups);
    save();
    emit changed();
}

void GradientStore::reset()
{
    setGroups(img::builtinGradients());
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

QString GradientStore::importFile(const QString& path, QStringList* notes)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return tr("Impossible de lire le fichier.");
    const QByteArray data = f.readAll();
    std::vector<std::string> taken;
    for (const auto& g : groups_) names(g, taken);
    QString group = QFileInfo(path).completeBaseName().trimmed();
    if (group.isEmpty()) group = tr("Dégradés importés");
    // Un nouveau groupe à côté d'un groupe du même nom (« nom 2 »…), comme les formes
    const auto groupTaken = [this](const QString& n) {
        return std::any_of(groups_.begin(), groups_.end(), [&](const img::GradientGroup& g) { return g.name == n.toStdString(); });
    };
    if (groupTaken(group)) {
        int k = 2;
        while (groupTaken(group + QLatin1Char(' ') + QString::number(k))) ++k;
        group += QLatin1Char(' ') + QString::number(k);
    }
    std::string error;
    auto imported = img::grd::importGradients(img::grd::View(reinterpret_cast<const uint8_t*>(data.data()), static_cast<size_t>(data.size())),
                                              group.toStdString(), taken, &error);
    if (!imported) return QString::fromStdString(error);
    if (notes) {
        notes->clear();
        for (const auto& w : imported->warnings) notes->append(QString::fromStdString(w));
    }
    auto lib = groups_;
    lib.push_back(std::move(imported->group));
    setGroups(std::move(lib));
    return {};
}

QString GradientStore::exportFile(const QString& path, const std::vector<std::pair<img::GradientPreset, std::vector<std::string>>>& items)
{
    std::vector<img::grd::ExportItem> list;
    for (const auto& [preset, groups] : items) list.push_back({&preset, groups});
    std::string error;
    const auto bytes = img::grd::exportGradients(list, &error);
    if (!bytes) return QString::fromStdString(error);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return tr("Impossible d'écrire le fichier.");
    f.write(reinterpret_cast<const char*>(bytes->data()), static_cast<qint64>(bytes->size()));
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
        // Les groupes ouverts le restent
        std::set<QString> open;
        for (int g = 0; g < topLevelItemCount(); ++g)
            if (topLevelItem(g)->isExpanded()) open.insert(topLevelItem(g)->text(0));
        rebuild();
        for (int g = 0; g < topLevelItemCount(); ++g)
            if (open.count(topLevelItem(g)->text(0))) topLevelItem(g)->setExpanded(true);
    });
    connect(this, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item) {
        if (const img::GradientPreset* p = presetAt(item)) emit chosen(*p);
    });
}

// Place d'un dégradé : groupe, sous-groupe (−1 : aucun), rang
void GradientPicker::rebuild()
{
    clear();
    groups_ = GradientStore::instance().groups();
    const auto add = [](QTreeWidgetItem* parent, const std::vector<img::GradientPreset>& items, int g, int s) {
        for (size_t i = 0; i < items.size(); ++i) {
            auto* item = new QTreeWidgetItem(parent, {QString::fromStdString(items[i].name)});
            item->setData(0, Qt::UserRole, QVariantList{g, s, static_cast<int>(i)});
            item->setToolTip(0, item->text(0));
        }
    };
    for (size_t g = 0; g < groups_.size(); ++g) {
        auto* group = new QTreeWidgetItem(this, {QString::fromStdString(groups_[g].name)});
        group->setFlags(Qt::ItemIsEnabled);
        // Les sous-groupes avant les dégradés du groupe, comme PhotoCraft
        for (size_t s = 0; s < groups_[g].subgroups.size(); ++s) {
            auto* sub = new QTreeWidgetItem(group, {QString::fromStdString(groups_[g].subgroups[s].name)});
            sub->setFlags(Qt::ItemIsEnabled);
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
    for (QTreeWidgetItemIterator it(this); *it; ++it)
        if (const img::GradientPreset* p = presetAt(*it))
            (*it)->setIcon(0, gradientPresetIcon(img::resolveGradient(*p, rgbOf(foreground_), rgbOf(background_)), iconSize()));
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

void GradientPicker::enableCanvasDrag()
{
    setDragEnabled(true);
    setDragDropMode(QAbstractItemView::DragOnly);
    setDefaultDropAction(Qt::CopyAction);
}

QStringList GradientPicker::mimeTypes() const { return {QLatin1String(kMime)}; }

QMimeData* GradientPicker::mimeData(const QList<QTreeWidgetItem*>& items) const
{
    // Le dégradé lui-même, comme un .grd d'un seul dégradé : la liste peut changer pendant le glisser
    const img::GradientPreset* p = items.isEmpty() ? nullptr : presetAt(items.front());
    if (!p) return nullptr;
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

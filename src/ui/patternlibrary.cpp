#include "patternpicker.h"
#include "appfolders.h"

#include "core/nativepixels.h"
#include "core/pixelsource.h"
#include "core/psd/pat.h"
#include "presetguard.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QFileDialog>
#include <QMessageBox>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>
#include <unordered_map>

namespace {

constexpr qint64 kMaxLibraryBytes = qint64{1} << 30;

QString libraryPath()
{
    return appfolders::writable(QStandardPaths::AppDataLocation) + QStringLiteral("/patterns.bin");
}

std::vector<img::PatternGroup> defaults()
{
    auto groups = img::builtinPatterns();
    // Identifiants indépendants de la langue, y compris si un motif intégré a été renommé.
    const QUuid ns(QStringLiteral("31a0847c-34db-4359-911f-8dc74dca7f22"));
    int n = 0;
    for (auto& g : groups)
        for (auto& p : g.items) p.id = QUuid::createUuidV5(ns, QByteArray::number(n++)).toString(QUuid::WithoutBraces).toStdString();
    return groups;
}

const img::Pattern* builtin(const std::vector<img::PatternGroup>& groups, const std::string& id)
{
    for (const auto& g : groups)
        for (const auto& p : g.items)
            if (p.id == id) return &p;
    return nullptr;
}

QByteArray bytes(const std::vector<uint8_t>& v)
{
    return QByteArray::fromRawData(reinterpret_cast<const char*>(v.data()), static_cast<qsizetype>(v.size()));
}

// La bibliothèque locale garde aussi les profils, les valeurs natives et la palette d'origine.
// Un .pat ne conserverait notamment pas l'identité de la palette d'un document en couleurs indexées.
// IMPT1 range chaque motif par le rang de son groupe livré (au-delà : « Mes motifs ») ; IMPT2 écrit d'abord la liste des
// groupes, rang, nom et nombre de motifs, pour ceux de l'utilisateur et ceux qui sont vides (PhotoCraft #10656)
bool readLibrary(QFile& file, std::vector<img::PatternGroup>& groups)
{
    if (!file.open(QIODevice::ReadOnly) || file.size() > kMaxLibraryBytes || file.size() < 5) return false;
    const QByteArray version = file.read(5);
    if (version != QByteArrayLiteral("IMPT1") && version != QByteArrayLiteral("IMPT2")) return false;
    QDataStream in(&file);
    in.setVersion(QDataStream::Qt_6_0);
    const auto factory = defaults();
    const auto titleOf = [&](quint32 group) { return group < factory.size() ? factory[group].name : PatternLibrary::tr("Mes motifs").toStdString(); };
    std::vector<quint32> places; // le groupe de chaque motif
    if (version == QByteArrayLiteral("IMPT2")) {
        quint32 folders = 0;
        in >> folders;
        if (folders > img::psd::kMaxPatPatterns) return false;
        for (quint32 g = 0; g < folders; ++g) {
            quint32 group = 0, held = 0;
            QByteArray name;
            in >> group >> name >> held;
            if (in.status() != QDataStream::Ok || group > factory.size() || held > img::psd::kMaxPatPatterns - places.size()) return false;
            groups.push_back({name.isEmpty() ? titleOf(group) : name.toStdString(), {}});
            places.insert(places.end(), held, g);
        }
    }
    quint32 count = 0;
    in >> count;
    if (version == QByteArrayLiteral("IMPT2") && count != places.size()) return false;
    if (count > img::psd::kMaxPatPatterns) return false;
    for (quint32 i = 0; i < count; ++i) {
        quint32 group = 0;
        QByteArray id, name, rgba, clip;
        qint32 w = 0, h = 0;
        in >> group >> id >> name >> w >> h >> rgba >> clip;
        if (in.status() != QDataStream::Ok || group > factory.size() || id.isEmpty() || id.size() > 255 ||
            w <= 0 || h <= 0 || qint64(w) * h > kMaxLibraryBytes / 4 || rgba.size() != qint64(w) * h * 4) return false;
        img::Pattern p;
        p.id = id.toStdString();
        p.name = name.toStdString();
        if (p.name.empty())
            if (const auto* original = builtin(factory, p.id)) p.name = original->name;
        p.width = w;
        p.height = h;
        p.rgba.assign(rgba.begin(), rgba.end());
        if (!clip.isEmpty()) {
            p.exact = img::decodeClip(reinterpret_cast<const uint8_t*>(clip.constData()), static_cast<size_t>(clip.size()));
            if (!p.exact || p.exact->size != img::Rect{0, 0, w, h}) return false;
        }
        quint32 colors = 0;
        in >> colors;
        if (colors > 256) return false;
        if (colors) {
            auto table = std::make_shared<img::ColorTable>();
            qint32 transparent = -1;
            in >> transparent;
            table->transparent = transparent;
            table->colors.resize(colors);
            for (auto& c : table->colors) in >> c[0] >> c[1] >> c[2];
            p.table = std::move(table);
        }
        if (!places.empty()) {
            groups[places[i]].items.push_back(std::move(p));
            continue;
        }
        const auto title = titleOf(group);
        if (groups.empty() || groups.back().name != title) groups.push_back({title, {}});
        groups.back().items.push_back(std::move(p));
    }
    return in.status() == QDataStream::Ok && in.atEnd();
}

} // namespace

bool PatternLibrary::save() const
{
    const QString path = libraryPath();
    if (!presetguard::mayWrite(path) || !QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    const auto factory = defaults();
    const std::string mine = tr("Mes motifs").toStdString();
    const auto place = [&](const std::string& name) { return quint32(std::ranges::find(factory, name, &img::PatternGroup::name) - factory.begin()); };
    // Sans groupe vide ni groupe à soi, le fichier reste lisible par une version d'avant
    const bool listed = std::ranges::any_of(groups_, [&](const img::PatternGroup& g) { return g.items.empty() || (place(g.name) == factory.size() && g.name != mine); });
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(listed ? "IMPT2" : "IMPT1", 5) != 5) return false;
    QDataStream out(&file);
    out.setVersion(QDataStream::Qt_6_0);
    size_t count = 0;
    for (const auto& group : groups_) count += group.items.size();
    if (count > img::psd::kMaxPatPatterns) return false;
    if (listed) {
        out << quint32(groups_.size());
        for (const auto& group : groups_) {
            const quint32 index = place(group.name);
            const bool known = index < factory.size() || group.name == mine; // son nom suit la langue
            out << index << (known ? QByteArray{} : QByteArray::fromStdString(group.name)) << quint32(group.items.size());
        }
    }
    out << quint32(count);
    for (const auto& group : groups_) {
        const quint32 index = place(group.name);
        for (const auto& p : group.items) {
            const auto* original = builtin(factory, p.id);
            const auto name = original && original->name == p.name ? QByteArray{} : QByteArray::fromStdString(p.name);
            out << index << QByteArray::fromStdString(p.id) << name << qint32(p.width) << qint32(p.height) << bytes(p.rgba);
            if (p.exact) {
                const auto clip = img::encodeClip(*p.exact);
                if (clip.empty()) return false;
                out << bytes(clip);
            } else out << QByteArray{};
            out << quint32(p.table ? p.table->colors.size() : 0);
            if (p.table && !p.table->colors.empty()) {
                out << qint32(p.table->transparent);
                for (const auto& c : p.table->colors) out << c[0] << c[1] << c[2];
            }
            if (out.status() != QDataStream::Ok || file.pos() > kMaxLibraryBytes) return false;
        }
    }
    return out.status() == QDataStream::Ok && file.commit();
}

void PatternLibrary::reload()
{
    QFile file(libraryPath());
    std::vector<img::PatternGroup> groups;
    const bool read = readLibrary(file, groups);
    if (!read && file.exists()) presetguard::keepFile(file.fileName(), QCoreApplication::translate("PresetGuard", "Motifs"));
    groups_ = read ? std::move(groups) : defaults();
}

PatternLibrary& PatternLibrary::instance()
{
    static PatternLibrary library;
    return library;
}

PatternLibrary::PatternLibrary()
{
    reload();
    connect(this, &PatternLibrary::changed, this, [this] {
        if (!save()) emit storageError(tr("Les modifications des motifs ne seront pas conservées au prochain démarrage."));
    });
}

const img::Pattern* PatternLibrary::find(const std::string& name) const
{
    for (const auto& g : groups_)
        for (const auto& p : g.items)
            if (p.name == name) return &p;
    return nullptr;
}

img::PatternGroup& PatternLibrary::mine()
{
    const std::string name = tr("Mes motifs").toStdString();
    const auto at = std::ranges::find(groups_, name, &img::PatternGroup::name);
    return at != groups_.end() ? *at : groups_.emplace_back(name, std::vector<img::Pattern>{});
}

std::string PatternLibrary::add(img::Pattern pattern, const std::string& after, int group)
{
    if (!pattern.valid()) return {};
    const std::string id = pattern.id = QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
    // Après le motif choisi dans le panneau (PhotoCraft #31578)
    if (!after.empty())
        for (img::PatternGroup& g : groups_)
            if (const auto at = std::ranges::find(g.items, after, &img::Pattern::id); at != g.items.end()) {
                g.items.insert(at + 1, std::move(pattern));
                emit changed();
                return id;
            }
    auto& folder = group >= 0 && group < static_cast<int>(groups_.size()) ? groups_[static_cast<size_t>(group)] : mine();
    folder.items.push_back(std::move(pattern));
    emit changed();
    return id;
}

int PatternLibrary::newGroup()
{
    const QString base = tr("Groupe");
    QString name = base;
    for (int k = 1; std::ranges::find(groups_, name.toStdString(), &img::PatternGroup::name) != groups_.end(); ++k) name = base + QLatin1Char(' ') + QString::number(k);
    groups_.push_back({name.toStdString(), {}});
    emit changed();
    return static_cast<int>(groups_.size()) - 1;
}

bool PatternLibrary::renameGroup(int group, const QString& name)
{
    const std::string base = name.trimmed().toStdString();
    if (group < 0 || group >= static_cast<int>(groups_.size()) || base.empty() || groups_[static_cast<size_t>(group)].name == base) return false;
    // Comme les groupes de styles, un nom déjà pris est numéroté
    auto& own = groups_[static_cast<size_t>(group)];
    const auto taken = [&](const std::string& n) { return std::ranges::any_of(groups_, [&](const img::PatternGroup& g) { return &g != &own && g.name == n; }); };
    std::string unique = base;
    for (int k = 2; taken(unique); ++k) unique = base + " " + std::to_string(k);
    if (own.name == unique) return false;
    own.name = std::move(unique);
    emit changed();
    return true;
}

void PatternLibrary::removeGroup(int group)
{
    if (group < 0 || group >= static_cast<int>(groups_.size())) return;
    groups_.erase(groups_.begin() + group);
    emit changed();
}

QStringList PatternLibrary::names() const
{
    QStringList out;
    for (const img::PatternGroup& g : groups_)
        for (const img::Pattern& p : g.items) out << QString::fromStdString(p.name);
    return out;
}

void PatternLibrary::rename(int index, const QString& name)
{
    // 240 caractères au plus, sans couper un caractère en deux (PhotoCraft #31613)
    const QList<uint> chars = name.trimmed().toUcs4();
    const QString text = QString::fromUcs4(reinterpret_cast<const char32_t*>(chars.constData()), std::min<qsizetype>(240, chars.size()));
    if (text.isEmpty()) return;
    for (img::PatternGroup& g : groups_) {
        if (index < static_cast<int>(g.items.size())) {
            if (index < 0) return;
            const img::Pattern previous = g.items[static_cast<size_t>(index)];
            g.items[static_cast<size_t>(index)].name = text.toStdString();
            emit changed();
            emit renamed(previous, text);
            return;
        }
        index -= static_cast<int>(g.items.size());
    }
}

void PatternLibrary::remove(int index) { removeSelected({index}); }

int PatternLibrary::moveGroup(int group, int before)
{
    const int count = static_cast<int>(groups_.size());
    const int at = before > group ? before - 1 : before;
    if (group < 0 || group >= count || before < 0 || before > count || at == group) return -1;
    auto folder = std::move(groups_[static_cast<size_t>(group)]);
    groups_.erase(groups_.begin() + group);
    groups_.insert(groups_.begin() + at, std::move(folder));
    emit changed();
    return at;
}

void PatternLibrary::removeSelected(const QList<int>& indices)
{
    const QSet<int> selected(indices.begin(), indices.end());
    int index = 0;
    size_t removed = 0;
    for (auto& g : groups_) removed += std::erase_if(g.items, [&](const img::Pattern&) { return selected.contains(index++); });
    if (!removed) return;
    emit changed();
}

void PatternLibrary::reset()
{
    groups_ = defaults();
    emit changed();
}

void PatternLibrary::appendDefaults()
{
    std::vector<std::string> held;
    for (const img::PatternGroup& g : groups_)
        for (const img::Pattern& p : g.items) held.push_back(p.id);
    const std::string mine = tr("Mes motifs").toStdString();
    bool added = false;
    for (img::PatternGroup& g : defaults()) {
        std::erase_if(g.items, [&](const img::Pattern& p) { return std::ranges::find(held, p.id) != held.end(); });
        if (g.items.empty()) continue;
        added = true;
        const auto at = std::ranges::find(groups_, g.name, &img::PatternGroup::name);
        if (at != groups_.end()) at->items.insert(at->items.end(), g.items.begin(), g.items.end());
        else groups_.insert(!groups_.empty() && groups_.back().name == mine ? groups_.end() - 1 : groups_.end(), std::move(g));
    }
    if (added) emit changed();
}

bool PatternLibrary::importFile(const QString& path, QString& error)
{
    error.clear();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) error = file.errorString();
    else if (file.size() > kMaxLibraryBytes)
        error = tr("La bibliothèque de motifs est trop volumineuse : %1 octets, pour %2 octets au plus.").arg(QLocale().toString(file.size()), QLocale().toString(kMaxLibraryBytes));
    if (!error.isEmpty()) return false;
    const auto data = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        error = file.errorString();
        return false;
    }
    auto read = img::psd::readPat({reinterpret_cast<const uint8_t*>(data.constData()), static_cast<size_t>(data.size())});
    if (read.patterns.empty()) {
        error = read.error.empty() ? tr("Ce fichier ne contient aucun motif.") : QString::fromStdString(read.error);
        return false;
    }
    // Une réimportation remplace un identifiant à sa place. Deux noms identiques peuvent désigner deux motifs.
    std::unordered_map<std::string, std::pair<size_t, size_t>> positions;
    for (size_t g = 0; g < groups_.size(); ++g)
        for (size_t i = 0; i < groups_[g].items.size(); ++i) positions[groups_[g].items[i].id] = {g, i};
    int index = 0;
    for (auto& p : read.patterns) {
        ++index;
        if (p.name.empty()) p.name = tr("Motif %1").arg(index).toStdString();
        if (const auto it = positions.find(p.id); it != positions.end()) {
            const auto [g, i] = it->second;
            groups_[g].items[i] = std::move(p);
        } else {
            img::PatternGroup& own = mine();
            positions[p.id] = {static_cast<size_t>(&own - groups_.data()), own.items.size()};
            own.items.push_back(std::move(p));
        }
    }
    emit changed();
    return true;
}

bool PatternLibrary::exportFile(const QString& path, const QList<int>& indices, QString& error) const
{
    error.clear();
    std::vector<const img::Pattern*> all, chosen;
    for (const auto& g : groups_)
        for (const auto& item : g.items) all.push_back(&item);
    for (int i : indices) {
        if (i < 0 || static_cast<size_t>(i) >= all.size()) {
            error = tr("Le motif sélectionné n'existe plus.");
            return false;
        }
        chosen.push_back(all[static_cast<size_t>(i)]);
    }
    if (chosen.empty()) {
        error = tr("Sélectionnez au moins un motif.");
        return false;
    }
    const auto result = img::psd::writePat(chosen);
    if (!result.error.empty()) {
        error = QString::fromStdString(result.error);
        return false;
    }
    QSaveFile file(path);
    const auto size = static_cast<qint64>(result.bytes.size());
    if (!file.open(QIODevice::WriteOnly) || file.write(reinterpret_cast<const char*>(result.bytes.data()), size) != size || !file.commit()) {
        error = file.errorString();
        return false;
    }
    return true;
}

bool PatternLibrary::askImport(QWidget* parent)
{
    const auto path = QFileDialog::getOpenFileName(parent, tr("Importer des motifs"), {}, tr("Bibliothèque de motifs (*.pat *.PAT)"));
    if (path.isEmpty()) return false;
    QString error;
    if (importFile(path, error)) return true;
    QMessageBox::warning(parent, tr("Importer des motifs"), error);
    return false;
}

void PatternLibrary::askExport(QWidget* parent, const QList<int>& indices) const
{
    QFileDialog dialog(parent, tr("Exporter les motifs sélectionnés"), {}, tr("Bibliothèque de motifs (*.pat)"));
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix(QStringLiteral("pat"));
    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty()) return;
    QString error;
    if (!exportFile(dialog.selectedFiles().front(), indices, error))
        QMessageBox::warning(parent, tr("Exporter les motifs sélectionnés"), error);
}

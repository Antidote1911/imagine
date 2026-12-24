#include "documentfonts.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHash>

#include <algorithm>
#include <map>
#include <set>

#ifdef Q_OS_UNIX
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace documentfonts {
namespace {

constexpr int kMaxFiles = 512;
constexpr qint64 kMaxFile = qint64(256) << 20, kMaxFolder = qint64(1) << 30, kMaxSession = qint64(2) << 30;

// Ce qu'était un fichier quand il a été chargé : remplacé sous le même nom, il est relu à la prochaine ouverture
struct Stamp {
    qint64 size = 0, modified = 0;
    quint64 device = 0, node = 0; // 0 : inconnu
    bool operator==(const Stamp&) const = default;
};

struct Known {
    Stamp stamp;
    int id = -1; // -1 : illisible, gardé pour ne pas être relu à chaque ouverture
    QStringList families;
};

std::map<QString, Known>& registry()
{
    static std::map<QString, Known> known;
    return known;
}

QString tr(const char* text) { return QCoreApplication::translate("DocumentFonts", text); }

// Le fichier path, ordinaire, et ce qui le reconnaît
bool stampOf(QFile& file, Stamp& out)
{
#ifdef Q_OS_UNIX
    struct stat st = {};
    if (fstat(file.handle(), &st) != 0 || !S_ISREG(st.st_mode)) return false;
    out.device = static_cast<quint64>(st.st_dev);
    out.node = static_cast<quint64>(st.st_ino);
#endif
    out.size = file.size();
    out.modified = file.fileTime(QFileDevice::FileModificationTime).toMSecsSinceEpoch();
    return true;
}

// Sans suivre un lien mis à la place du fichier après l'examen du dossier, ni attendre au bout d'un tube
bool openFont(QFile& file, const QString& path)
{
#ifdef Q_OS_UNIX
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return false;
    if (file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) return true;
    ::close(fd);
    return false;
#else
    file.setFileName(path);
    return file.open(QIODevice::ReadOnly);
#endif
}

} // namespace

Loaded load(const QString& path)
{
    Loaded out;
    const QString folder = QStringLiteral("Document Fonts");
    const QString base = QFileInfo(QFileInfo(path).absolutePath()).canonicalFilePath();
    const QFileInfo beside(base + QLatin1Char('/') + folder);
    if (base.isEmpty() || !beside.exists()) return out;
    const auto inside = [&](const QString& file) { return file.startsWith(base.endsWith(QLatin1Char('/')) ? base : base + QLatin1Char('/')); };
    const QString real = beside.canonicalFilePath();
    if (inside(real) && !QFileInfo(real).isDir()) return out;
    if (!inside(real) || !QFileInfo(real).isReadable() || !QFileInfo(real).isExecutable()) {
        out.notes << tr("Le dossier « Document Fonts » n'a pas pu être lu : ses polices ne sont pas chargées.");
        return out;
    }
    int many = 0, large = 0, budget = 0, unreadable = 0, taken = 0;
    qint64 bytes = 0, session = 0;
    for (const auto& [file, known] : registry())
        if (known.id >= 0) session += known.stamp.size;
    std::set<QString> seen;
    std::set<std::pair<quint64, quint64>> nodes;
    const QStringList names = QDir(real).entryList({QStringLiteral("*.ttf"), QStringLiteral("*.otf"), QStringLiteral("*.ttc"), QStringLiteral("*.otc")},
                                                   QDir::Files | QDir::System | QDir::Hidden, QDir::Name);
    for (const QString& name : names) {
        const QString file = QFileInfo(real + QLatin1Char('/') + name).canonicalFilePath();
        if (file.isEmpty() || !inside(file)) {
            ++unreadable;
            continue;
        }
        if (!QFileInfo(file).isFile() || !seen.insert(file).second) continue;
        QFile in;
        Stamp stamp;
        if (!openFont(in, file) || !stampOf(in, stamp)) {
            ++unreadable;
            continue;
        }
        if (stamp.node && !nodes.insert({stamp.device, stamp.node}).second) continue; // le même fichier sous un autre nom
        if (stamp.size > kMaxFile) {
            ++large;
            continue;
        }
        if (taken >= kMaxFiles) {
            ++many;
            continue;
        }
        if (bytes + stamp.size > kMaxFolder) {
            ++budget;
            continue;
        }
        ++taken;
        bytes += stamp.size;
        auto it = registry().find(file);
        if (it == registry().end() || it->second.stamp != stamp) {
            const qint64 before = it != registry().end() && it->second.id >= 0 ? it->second.stamp.size : 0;
            if (session - before + stamp.size > kMaxSession) {
                ++budget;
                continue;
            }
            const QByteArray data = in.read(stamp.size + 1); // un octet de plus : le fichier a grandi entre-temps
            if (data.size() != stamp.size) {
                ++unreadable;
                continue;
            }
            if (before) QFontDatabase::removeApplicationFont(it->second.id);
            Known known{stamp, QFontDatabase::addApplicationFontFromData(data), {}};
            if (known.id >= 0) known.families = QFontDatabase::applicationFontFamilies(known.id);
            session += (known.id >= 0 ? stamp.size : 0) - before;
            it = registry().insert_or_assign(file, std::move(known)).first;
        }
        if (it->second.families.isEmpty()) ++unreadable;
        out.families << it->second.families;
    }
    out.families.sort(Qt::CaseInsensitive);
    out.families.removeDuplicates();
    const auto note = [&](int n, const QString& why) {
        if (n) out.notes << tr("Dossier « Document Fonts », fichiers de police non chargés : %1 (%2).").arg(n).arg(why);
    };
    note(many, tr("plus de %1 fichiers").arg(kMaxFiles));
    note(large, tr("plus de %1 Mo").arg(kMaxFile >> 20));
    note(budget, tr("limite de taille des polices de documents dépassée"));
    note(unreadable, tr("illisibles, hors du dossier du document ou sans police"));
    return out;
}

} // namespace documentfonts

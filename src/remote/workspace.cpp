#include "workspace.h"

#include "args.h"
#include "files.h"
#include "imageio.h"
#include "rawopen.h"

#include <QDir>
#include <QFileInfo>
#include <QImageReader>

namespace remote {

using cli::text;

namespace {

#ifdef Q_OS_WIN
constexpr Qt::CaseSensitivity kCase = Qt::CaseInsensitive;
#else
constexpr Qt::CaseSensitivity kCase = Qt::CaseSensitive;
#endif

Refusal rejected(const QString& path, const QString& why)
{
    return {kPath, text(QT_TRANSLATE_NOOP("cli", "chemin refusé : %1 : « %2 »")).arg(why, path)};
}
Refusal notGranted(bool write)
{
    return {kPath, write ? text(QT_TRANSLATE_NOOP("cli", "aucun dossier d'écriture n'est accordé au pilotage")) : text(QT_TRANSLATE_NOOP("cli", "aucun dossier de lecture n'est accordé au pilotage"))};
}
Refusal missing(const QString& path) { return {kNotFound, text(QT_TRANSLATE_NOOP("cli", "« %1 » n'existe pas")).arg(path)}; }

QString under(const QString& root, const QString& rest) { return root.endsWith(u'/') ? root + rest : root + u'/' + rest; }
bool within(const QString& root, const QString& file) { return file.compare(root, kCase) == 0 || file.startsWith(under(root, {}), kCase); }

// Les noms que Windows garde pour ses périphériques, sur tous les systèmes : le même dossier se lit partout
bool deviceName(const QString& component)
{
    const QString stem = component.section(u'.', 0, 0).trimmed().toUpper();
    for (const char* n : {"CON", "PRN", "AUX", "NUL", "CLOCK$", "CONIN$", "CONOUT$"})
        if (stem == QLatin1String(n)) return true;
    return stem.size() == 4 && (stem.startsWith(QLatin1String("COM")) || stem.startsWith(QLatin1String("LPT"))) && QStringLiteral("0123456789¹²³").contains(stem[3]);
}

// path tel que demandé, ramené sous le dossier root (résolu) ou shown (tel que donné) ; nul : il est absolu, ailleurs
QString relativeTo(const QString& given, const QString& root, const QString& shown)
{
    QString path = given;
#ifdef Q_OS_WIN
    if (path.size() > 2 && path[1] == u':') path = QDir::fromNativeSeparators(path);
#endif
    if (path.isEmpty()) throw rejected(given, text(QT_TRANSLATE_NOOP("cli", "il est vide")));
    if (QDir::isAbsolutePath(path)) {
        QString rest;
        for (const QString& r : {root, shown})
            if (rest.isNull() && path.startsWith(under(r, {}), kCase)) rest = path.mid(under(r, {}).size());
        if (rest.isEmpty()) return {};
        path = rest;
    }
    for (const QChar c : path) {
        if (c == u'\\') throw rejected(given, text(QT_TRANSLATE_NOOP("cli", "les dossiers se séparent par « / »")));
        if (c == u':') throw rejected(given, text(QT_TRANSLATE_NOOP("cli", "« : » n'est pas admis")));
        if (c.unicode() < 32) throw rejected(given, text(QT_TRANSLATE_NOOP("cli", "un caractère de contrôle n'est pas admis")));
    }
    for (const QString& part : path.split(u'/')) {
        if (part.isEmpty()) throw rejected(given, text(QT_TRANSLATE_NOOP("cli", "un nom y est vide")));
        if (part == QLatin1String(".") || part == QLatin1String("..")) throw rejected(given, text(QT_TRANSLATE_NOOP("cli", "« . » et « .. » ne sont pas admis")));
        if (part.endsWith(u'.') || part.endsWith(u' ')) throw rejected(given, text(QT_TRANSLATE_NOOP("cli", "un nom y finit par un point ou une espace")));
        if (deviceName(part)) throw rejected(given, text(QT_TRANSLATE_NOOP("cli", "ce nom est réservé à un périphérique")));
    }
    return path;
}

Refusal outside(const QString& path) { return rejected(path, text(QT_TRANSLATE_NOOP("cli", "il sort des dossiers accordés"))); }

// Une image, d'après son contenu : le SVG n'en est pas une ici, n'importe quel XML lui ressemble
bool holdsImage(const QString& file)
{
    QImageReader reader(file);
    reader.setDecideFormatFromContent(true);
    const QByteArray format = reader.canRead() ? reader.format() : QByteArray();
    return !format.isEmpty() && !format.startsWith("svg");
}

} // namespace

bool Workspace::setRoots(const QStringList& read, const QString& write, QString& error)
{
    const auto resolved = [&](const QString& dir) {
        const QFileInfo info(dir);
        const QString real = dir.isEmpty() || !info.isDir() ? QString() : info.canonicalFilePath();
        if (real.isEmpty()) error = text(QT_TRANSLATE_NOOP("cli", "le dossier de pilotage « %1 » n'existe pas")).arg(dir);
        return real;
    };
    Workspace w;
    for (const QString& dir : read) {
        const QString real = resolved(dir);
        if (real.isEmpty()) return false;
        w.read_ << real;
        w.readShown_ << QDir::cleanPath(QFileInfo(dir).absoluteFilePath());
    }
    if (!write.isNull()) {
        w.write_ = resolved(write);
        if (w.write_.isEmpty()) return false;
        w.writeShown_ = QDir::cleanPath(QFileInfo(write).absoluteFilePath());
    }
    *this = w;
    return true;
}

QString Workspace::readable(const QString& path, bool* writeBack) const
{
    if (read_.isEmpty()) throw notGranted(false);
    bool named = false; // au moins un dossier contient ce nom
    for (qsizetype i = 0; i < read_.size(); ++i) {
        const QString rest = relativeTo(path, read_[i], readShown_[i]);
        if (rest.isEmpty()) continue;
        named = true;
        const QString file = QFileInfo(under(read_[i], rest)).canonicalFilePath(); // les liens suivis
        if (file.isEmpty()) continue;
        if (!within(read_[i], file)) throw outside(path);
        if (!QFileInfo(file).isFile()) throw rejected(path, text(QT_TRANSLATE_NOOP("cli", "ce n'est pas un fichier ordinaire"))); // un tube bloquerait la lecture
        if (writeBack) *writeBack = read_[i] == write_;
        return file;
    }
    if (named) throw missing(path);
    throw outside(path);
}

QString Workspace::writable(const QString& path) const
{
    if (write_.isEmpty()) throw notGranted(true);
    const QString rest = relativeTo(path, write_, writeShown_);
    if (rest.isEmpty()) throw outside(path);
    const QFileInfo target(under(write_, rest));
    const QString dir = QFileInfo(target.path()).canonicalFilePath();
    if (dir.isEmpty()) throw missing(QFileInfo(path).path());
    if (!within(write_, dir)) throw outside(path);
    QString file = under(dir, target.fileName());
    const QFileInfo there(file);
    if (!there.exists() && !there.isSymLink()) return file;
    file = there.canonicalFilePath();
    if (file.isEmpty() || !within(write_, file)) throw outside(path); // un lien vers rien écrirait ailleurs
    if (!QFileInfo(file).isFile()) throw rejected(path, text(QT_TRANSLATE_NOOP("cli", "ce n'est pas un fichier ordinaire")));
    // Un fichier que le programme n'aurait pas écrit n'est pas remplacé : le code et les réglages d'un projet, un raw
    const QString suffix = cli::suffixOf(file);
    if (rawio::isRawFile(file)) throw rejected(path, text(QT_TRANSLATE_NOOP("cli", "c'est une photo RAW, qu'Imagine ne remplace pas : choisissez un autre fichier")));
    if (cli::canWrite(suffix) || (!imageio::readableSuffixes().contains(suffix) && holdsImage(file))) return file;
    throw rejected(path, text(QT_TRANSLATE_NOOP("cli", "ce fichier existe et n'est ni une image ni un document ; enregistrez sous un autre nom")));
}

QString Workspace::exportDir(const QString& path) const
{
    if (write_.isEmpty()) throw notGranted(true);
    const QString rest = relativeTo(path, write_, writeShown_);
    if (rest.isEmpty()) throw outside(path);
    QString at = write_;
    for (const QString& part : rest.split(u'/')) {
        const QString next = under(at, part);
        if (!QFileInfo::exists(next) && !QFileInfo(next).isSymLink()) QDir().mkdir(next);
        at = QFileInfo(next).canonicalFilePath();
        if (at.isEmpty() || !within(write_, at)) throw outside(path);
        if (!QFileInfo(at).isDir()) throw rejected(path, text(QT_TRANSLATE_NOOP("cli", "ce n'est pas un dossier")));
    }
    return at;
}

} // namespace remote

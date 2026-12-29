#include "appfolders.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QTemporaryFile>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace appfolders {

static QString root;

Place resolve(const QString& programDir)
{
    const QDir beside(programDir);
    if (programDir.isEmpty() || (!QFileInfo(beside.filePath(QStringLiteral("portable.txt"))).isFile() && !QFileInfo(beside.filePath(QStringLiteral("Imagine.portable"))).isFile())) return {};
    const QString dir = beside.filePath(QStringLiteral("ImagineData"));
    // Un dossier peut exister sans qu'on puisse y écrire : clé protégée, Program Files
    QTemporaryFile probe(dir + QStringLiteral("/.write-test-XXXXXX"));
    if (QDir().mkpath(dir) && probe.open()) return {dir, {}};
    return {{}, dir};
}

QString programDir(const char* argv0)
{
#ifdef Q_OS_WIN
    Q_UNUSED(argv0)
    wchar_t name[32768];
    const DWORD n = GetModuleFileNameW(nullptr, name, 32768);
    return n > 0 && n < 32768 ? QFileInfo(QString::fromWCharArray(name, static_cast<int>(n))).absolutePath() : QString();
#else
    const QString own = QFile::symLinkTarget(QStringLiteral("/proc/self/exe"));
    return QFileInfo(own.isEmpty() ? QFileInfo(QFile::decodeName(argv0)).canonicalFilePath() : own).absolutePath();
#endif
}

void use(const QString& dir)
{
    root = dir;
    if (dir.isEmpty()) return;
    QSettings::setDefaultFormat(QSettings::IniFormat); // ni base de registre, ni dossier personnel
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir);
}

QString writable(QStandardPaths::StandardLocation where)
{
    const char* name = where == QStandardPaths::AppConfigLocation     ? "Config"
                       : where == QStandardPaths::AppDataLocation      ? "Data"
                       : where == QStandardPaths::AppLocalDataLocation ? "Local"
                       : where == QStandardPaths::CacheLocation        ? "Cache"
                                                                       : nullptr;
    return root.isEmpty() || !name ? QStandardPaths::writableLocation(where) : root + QLatin1Char('/') + QLatin1String(name);
}

} // namespace appfolders

#include "filebands.h"

#include "core/parallel.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QSaveFile>
#include <QSet>
#include <QThreadPool>

#include <cerrno>
#include <cstring>
#include <memory>
#include <utility>
#ifdef Q_OS_WIN
#include <io.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
#include <sys/xattr.h>

#include <vector>
#endif

namespace filebands {

void keepAttributes(const QString& path, int to)
{
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
#ifdef Q_OS_MACOS
    const auto list = [](int f, char* out, size_t n) { return ::flistxattr(f, out, n, 0); };
    const auto get = [](int f, const char* name, void* out, size_t n) { return ::fgetxattr(f, name, out, n, 0, 0); };
    const auto set = [](int f, const char* name, const void* v, size_t n) { return ::fsetxattr(f, name, v, n, 0, 0); };
#else
    const auto list = [](int f, char* out, size_t n) { return ::flistxattr(f, out, n); };
    const auto get = [](int f, const char* name, void* out, size_t n) { return ::fgetxattr(f, name, out, n); };
    const auto set = [](int f, const char* name, const void* v, size_t n) { return ::fsetxattr(f, name, v, n, 0); };
#endif
    const int from = to < 0 ? -1 : ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (from < 0) return;
    if (const auto size = list(from, nullptr, 0); size > 0) {
        std::vector<char> names(static_cast<size_t>(size) + 1, 0), value;
        const auto got = list(from, names.data(), static_cast<size_t>(size));
        for (const char* name = names.data(); got > 0 && name < names.data() + got; name += std::strlen(name) + 1) {
            if (std::strcmp(name, "com.apple.decmpfs") == 0) continue; // dit comment les anciens octets étaient compressés
            const auto n = get(from, name, nullptr, 0);
            if (n < 0) continue;
            value.resize(static_cast<size_t>(n) + 1);
            if (const auto read = get(from, name, value.data(), static_cast<size_t>(n)); read >= 0) set(to, name, value.data(), static_cast<size_t>(read));
        }
    }
    ::close(from);
#else
    Q_UNUSED(path)
    Q_UNUSED(to)
#endif
}

bool Input::open(QString& error)
{
    if (file.open(QIODevice::ReadOnly)) return true;
    error = file.errorString();
    return false;
}

img::FileSource Input::source()
{
    return {static_cast<uint64_t>(file.size()), [this, cancel = img::detail::cancelFlag](uint64_t at, std::span<uint8_t> out) {
                if (cancel && *cancel) return false; // une lecture arrêtée, d'un fil qui peut ne pas connaître l'arrêt
                const std::lock_guard lock(mutex_);
                const auto size = static_cast<qint64>(out.size());
                if (file.seek(static_cast<qint64>(at)) && file.read(reinterpret_cast<char*>(out.data()), size) == size) return true;
                if (failure_.isEmpty()) failure_ = file.errorString();
                return false;
            }};
}

// Un dossier qui ne s'ouvre pas en lecture ne se met pas sur disque : ce n'est pas un échec. Sous Windows, rien à faire
static int syncedFolder(const QString& dir)
{
#ifdef Q_OS_WIN
    Q_UNUSED(dir)
    return 0;
#else
    const int f = ::open(QFile::encodeName(dir).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (f < 0) return 0;
    int status = 0;
    do status = ::fsync(f) == 0 ? 0 : errno;
    while (status == EINTR);
    ::close(f);
    return status;
#endif
}

QString folderNotice(const QString& path)
{
    const QString dir = QFileInfo(path).absolutePath();
    const int status = syncFolder ? syncFolder(dir) : syncedFolder(dir);
    // Un système de fichiers, souvent un partage de réseau, qui ne sait pas le faire
    if (status == 0 || status == EINVAL || status == ENOTSUP || status == EOPNOTSUPP || status == ENOSYS) return {};
    return QCoreApplication::translate("MainWindow", "Le fichier est enregistré, mais le système n'a pas pu mettre son dossier sur disque (%1) : une coupure de courant maintenant pourrait rendre l'ancien.")
        .arg(QString::fromLocal8Bit(std::strerror(status)));
}

void exportNoticed(const QString& notice)
{
    if (notice.isEmpty() || !qApp) return;
    QMetaObject::invokeMethod(qApp, [notice] {
        if (showExportNotice) showExportNotice(notice);
    }, Qt::QueuedConnection);
}

void exported(const QString& path)
{
    static std::mutex mutex;
    static QSet<QString> folders; // un seul passage par dossier, si nombreux que soient les fichiers
    if (!qApp) return;
    const std::lock_guard lock(mutex);
    const bool first = folders.isEmpty();
    folders.insert(QFileInfo(path).absolutePath());
    if (!first) return;
    QMetaObject::invokeMethod(qApp, [] {
        const auto sync = [] {
            QSet<QString> now;
            {
                const std::lock_guard taken(mutex);
                now.swap(folders);
            }
            for (const QString& dir : std::as_const(now))
                if (const QString notice = folderNotice(dir + QStringLiteral("/x")); !notice.isEmpty()) return exportNoticed(notice);
        };
        if (noticesAtOnce) sync();
        else QThreadPool::globalInstance()->start(sync);
    }, Qt::QueuedConnection);
}

static thread_local Replacing* replacing = nullptr;
ReplaceScope::ReplaceScope(Replacing* r) : was_(std::exchange(replacing, r)) {}
ReplaceScope::~ReplaceScope() { replacing = was_; }

bool save(const QString& path, QString& error, const std::function<bool(const img::FileSink&)>& fill, bool ownerOnly)
{
    error.clear();
    const auto file = std::make_shared<QSaveFile>(path);
    QSaveFile& out = *file;
    if (!out.open(QIODevice::WriteOnly)) {
        error = out.errorString();
        return false;
    }
    if (ownerOnly) out.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    const img::FileSink sink{[&](uint64_t at, std::span<const uint8_t> bytes) {
                                 const auto size = static_cast<qint64>(bytes.size());
                                 if (static_cast<uint64_t>(out.pos()) != at && !out.seek(static_cast<qint64>(at))) return false;
                                 return out.write(reinterpret_cast<const char*>(bytes.data()), size) == size;
                             },
                             [&](uint64_t size) { return out.flush() && out.resize(static_cast<qint64>(size)); }};
    if (fill(sink)) {
        if (replacing && beforeReplacing) beforeReplacing(path);
        img::cancellationPoint(); // le dernier moment où abandonner : ensuite, le fichier change
        const auto finish = [file, path, ownerOnly](QString& why) {
            if (!ownerOnly) keepAttributes(path, file->handle());
            const bool done = file->commit();
            why = done ? folderNotice(path) : file->errorString();
            return done;
        };
        if (replacing && !replacing->unchanged()) {
            if (out.flush()) {
                out.moveToThread(QCoreApplication::instance()->thread());
                replacing->finish = finish;
                return true;
            }
        } else if (finish(error)) return true;
    }
    if (error.isEmpty()) error = out.errorString();
    return false;
}

bool edit(const QString& path, QString& error, const std::function<bool(const img::FileSource&, const img::FileSink&, const std::function<bool()>&)>& use)
{
    error.clear();
    QFile f(path);
    if (!f.open(QIODevice::ReadWrite | QIODevice::ExistingOnly | QIODevice::Unbuffered)) {
        error = f.errorString();
        return false;
    }
    const auto at = [&f](uint64_t pos) { return static_cast<uint64_t>(f.pos()) == pos || f.seek(static_cast<qint64>(pos)); };
    const img::FileSource source{static_cast<uint64_t>(f.size()), [&](uint64_t pos, std::span<uint8_t> out) {
                                     const auto size = static_cast<qint64>(out.size());
                                     return at(pos) && f.read(reinterpret_cast<char*>(out.data()), size) == size;
                                 }};
    const img::FileSink sink{[&](uint64_t pos, std::span<const uint8_t> bytes) {
                                 const auto size = static_cast<qint64>(bytes.size());
                                 return at(pos) && f.write(reinterpret_cast<const char*>(bytes.data()), size) == size;
                             },
                             [&](uint64_t size) { return f.resize(static_cast<qint64>(size)); }};
    QString unsynced;
    const auto sync = [&] {
#ifdef Q_OS_WIN
        if (::_commit(f.handle()) == 0) return true;
#else
        if (::fsync(f.handle()) == 0) return true;
#endif
        unsynced = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    };
    if (use(source, sink, sync)) return true;
    if (error.isEmpty()) error = unsynced.isEmpty() ? f.errorString() : unsynced;
    return false;
}

img::FileSink memorySink(QByteArray& to)
{
    return {[&to](uint64_t at, std::span<const uint8_t> v) {
                if (at > static_cast<uint64_t>(to.size())) return false;
                to.replace(static_cast<qsizetype>(at), static_cast<qsizetype>(v.size()), reinterpret_cast<const char*>(v.data()), static_cast<qsizetype>(v.size()));
                return true;
            },
            [&to](uint64_t size) {
                to.truncate(static_cast<qsizetype>(size));
                return true;
            }};
}

img::FileSink HeadEditor::sink()
{
    return {[this](uint64_t at, std::span<const uint8_t> v) {
                if (done_) return at >= static_cast<uint64_t>(size_) && to_.write(at + shift_, v);
                if (at > static_cast<uint64_t>(head_.size())) return false;
                head_.replace(static_cast<qsizetype>(at), static_cast<qsizetype>(v.size()), reinterpret_cast<const char*>(v.data()), static_cast<qsizetype>(v.size()));
                return head_.size() < size_ || flush();
            },
            [this](uint64_t size) {
                if (done_) return size >= static_cast<uint64_t>(size_) && to_.resize(size + shift_);
                head_.truncate(static_cast<qsizetype>(size));
                return true;
            }};
}

bool HeadEditor::flush()
{
    done_ = true;
    const QByteArray start = edit_(head_.first(std::min(size_, head_.size())));
    if (start.isEmpty()) return false;
    const auto put = [&](uint64_t at, QByteArrayView v) { return v.isEmpty() || to_.write(at, {reinterpret_cast<const uint8_t*>(v.data()), static_cast<size_t>(v.size())}); };
    const QByteArrayView rest = QByteArrayView(head_).sliced(std::min(size_, head_.size()));
    shift_ = static_cast<uint64_t>(start.size()) - static_cast<uint64_t>(std::min(size_, head_.size()));
    const bool ok = put(0, start) && put(static_cast<uint64_t>(start.size()), rest);
    head_ = {};
    return ok;
}

} // namespace filebands

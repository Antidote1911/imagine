#include "singleinstance.h"

#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <utility>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
constexpr const char* kTaken = "ok\n";
}

QString SingleInstance::folder()
{
    // Dans un Flatpak, seul ce dossier est commun à deux lancements (PhotoCraft #1540)
#ifdef Q_OS_WIN
    const QString own = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    return QDir().mkpath(own) ? own : QString();
#else
    const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation), sandbox = qEnvironmentVariable("FLATPAK_ID");
    if (!runtime.isEmpty() && !sandbox.isEmpty()) return QDir(runtime).filePath(QStringLiteral("app/") + sandbox);
    return runtime;
#endif
}

SingleInstance::SingleInstance(QString dir, QObject* parent) : QObject(parent), dir_(std::move(dir))
{
#ifdef Q_OS_WIN
    // Un tube nommé, commun à la machine : son nom vient du dossier de l'utilisateur
    name_ = QStringLiteral("imagine-") + QString::fromLatin1(QCryptographicHash::hash(QDir(dir_).absolutePath().toLower().toUtf8(), QCryptographicHash::Sha256).toHex().first(32));
#else
    name_ = QDir(dir_).absoluteFilePath(QStringLiteral("imagine.sock"));
#endif
}

SingleInstance::~SingleInstance()
{
    server_.reset(); // avant le verrou : le suivant n'écoute pas tant que celui-ci répond
}

SingleInstance::Launch SingleInstance::claim(const QStringList& files, int waitMs)
{
    if (dir_.isEmpty() || !QFileInfo(dir_).isDir()) return Launch::Alone;
    QElapsedTimer clock;
    clock.start();
    // Le verrou tranche entre des lancements simultanés : un gestionnaire de fichiers en fait un par fichier
    lock_ = std::make_unique<QLockFile>(QDir(dir_).filePath(QStringLiteral("imagine.lock")));
    lock_->setStaleLockTime(0); // seul un exemplaire disparu le perd
    do {
        if (lock_->tryLock(0)) {
            QLocalServer::removeServer(name_); // laissé par un arrêt brutal
            server_ = std::make_unique<QLocalServer>();
            server_->setSocketOptions(QLocalServer::UserAccessOption);
            connect(server_.get(), &QLocalServer::newConnection, this, &SingleInstance::accept);
            if (server_->listen(name_)) return Launch::First;
            server_.reset();
            lock_->unlock();
            return Launch::Alone;
        }
        if (lock_->error() != QLockFile::LockFailedError) return Launch::Alone;
        bool sent = false;
        if (hand(files, waitMs - int(clock.elapsed()), sent)) return Launch::Forwarded;
        if (sent) return Launch::Alone;
        QThread::msleep(50); // il démarre, ou se ferme
    } while (clock.elapsed() < waitMs);
    return Launch::Alone;
}

// Faux avec sent : l'autre a disparu avant de répondre, ou la demande est trop longue pour lui
bool SingleInstance::hand(const QStringList& files, int waitMs, bool& sent)
{
    QJsonArray list;
    for (const QString& f : files) list.append(QFileInfo(f).absoluteFilePath());
    // Le jeton d'activation de ce lancement laisse un bureau Wayland mettre l'autre fenêtre devant
    const QJsonObject request{{QStringLiteral("open"), list}, {QStringLiteral("activation"), qEnvironmentVariable("XDG_ACTIVATION_TOKEN")}};
    const QByteArray line = QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n';
    if (list.size() > kMaxFiles || line.size() > kMaxBytes) { // l'autre refuserait la demande : ce lancement ouvre lui-même ses fichiers
        sent = true;
        return false;
    }
    QLocalSocket socket;
    socket.connectToServer(name_);
    if (!socket.waitForConnected(std::clamp(waitMs, 1, 1000))) return false;
#ifdef Q_OS_WIN
    AllowSetForegroundWindow(ASFW_ANY); // l'autre fenêtre peut alors passer devant
#endif
    socket.write(line);
    sent = socket.waitForBytesWritten(std::max(waitMs, 1)) || socket.bytesToWrite() == 0;
    if (!sent) return false;
    QByteArray answer;
    while (!answer.contains('\n') && socket.waitForReadyRead(std::max(waitMs, 1))) answer += socket.readAll();
    // Sans réponse mais toujours là, il est occupé : il ouvrira ce qu'il a reçu, une seconde ouverture ici serait de trop
    return answer.startsWith("ok") || socket.state() == QLocalSocket::ConnectedState;
}

void SingleInstance::accept()
{
    while (QLocalSocket* from = server_->nextPendingConnection()) {
        connect(from, &QLocalSocket::disconnected, from, &QObject::deleteLater);
        if (clients_ >= kMaxClients) {
            from->abort();
            from->deleteLater();
            continue;
        }
        ++clients_;
        connect(from, &QObject::destroyed, this, [this] { --clients_; });
        connect(from, &QLocalSocket::readyRead, this, [this, from] { read(from); });
        QTimer::singleShot(kRequestMs, from, [from] { from->abort(), from->deleteLater(); });
        read(from);
    }
}

void SingleInstance::read(QLocalSocket* from)
{
    if (from->property("taken").toBool()) return;
    if (!from->canReadLine()) {
        if (from->bytesAvailable() > kMaxBytes) from->abort();
        return;
    }
    const QByteArray line = from->readLine(kMaxBytes + 1);
    from->setProperty("taken", true);
    const QJsonObject request = QJsonDocument::fromJson(line).object();
    const QJsonArray list = request.value(QLatin1String("open")).toArray();
    if (!request.value(QLatin1String("open")).isArray() || list.size() > kMaxFiles) return from->abort();
    QStringList files;
    for (const QJsonValue& v : list)
        if (const QString path = v.toString(); QDir::isAbsolutePath(path)) files << path;
    if (const QString token = request.value(QLatin1String("activation")).toString(); !token.isEmpty() && token.size() < 1024) qputenv("XDG_ACTIVATION_TOKEN", token.toUtf8());
    if (open_) QTimer::singleShot(0, this, [this, files] { open_(files); });
    else waiting_ << files;
    from->write(kTaken);
    from->flush();
    from->disconnectFromServer();
}

void SingleInstance::setOpener(std::function<void(const QStringList&)> open)
{
    open_ = std::move(open);
    for (const QStringList& files : std::exchange(waiting_, {})) open_(files);
}

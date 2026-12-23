#include "security.h"

#include "args.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMessageAuthenticationCode>
#include <QRandomGenerator>
#include <QThread>

namespace remote {

using cli::text;

QString newToken()
{
    QByteArray bytes(32, Qt::Uninitialized);
    for (char& b : bytes) b = static_cast<char>(QRandomGenerator::system()->generate() & 0xff);
    return QString::fromLatin1(bytes.toHex());
}

bool isToken(const QString& s)
{
    return s.size() == 64 && std::ranges::all_of(s, [](QChar c) { return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f') || (c >= u'A' && c <= u'F'); });
}

bool sameSecret(QByteArray a, QByteArray b)
{
    const auto fold = [](char c) { return static_cast<unsigned char>(c >= 'A' && c <= 'Z' ? c + 32 : c); };
    unsigned different = a.size() == b.size() ? 0 : 1;
    const qsizetype n = std::min(a.size(), b.size());
    for (qsizetype i = 0; i < n; ++i) different |= static_cast<unsigned>(fold(a[i]) ^ fold(b[i]));
    return different == 0;
}

QString tokenFile(const QString& path, bool create, QString& error)
{
    const auto fail = [&](const QString& why) {
        error = QStringLiteral("%1: %2").arg(QDir::toNativeSeparators(path), why);
        return QString();
    };
    const QFileInfo info(path);
    bool made = false;
    if (!info.exists()) {
        if (!create || info.isSymLink()) return fail(text(QT_TRANSLATE_NOOP("cli", "ce fichier n'existe pas")));
        if (!QDir().mkpath(info.absolutePath())) return fail(text(QT_TRANSLATE_NOOP("cli", "le dossier n'a pas pu être créé")));
        // Créé d'un coup avec ses droits : jamais lisible par d'autres, et jamais par-dessus celui d'un autre lancement
        QFile fresh(path);
        if (fresh.open(QIODevice::NewOnly | QIODevice::WriteOnly, QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
            const QString token = newToken();
            if (fresh.write(token.toLatin1() + '\n') == 65 && fresh.flush()) return token;
            fresh.close();
            QFile::remove(path);
            return fail(fresh.errorString());
        }
        if (!QFileInfo::exists(path)) return fail(fresh.errorString());
        made = true; // un autre lancement vient de le créer
    }
    for (int tries = made ? 20 : 1;; QThread::msleep(50)) {
        if (!QFileInfo(path).isFile()) return fail(text(QT_TRANSLATE_NOOP("cli", "ce n'est pas un fichier ordinaire")));
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) return fail(f.errorString());
#ifndef Q_OS_WIN
        constexpr auto others = QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther;
        if (f.permissions() & others)
            return fail(text(QT_TRANSLATE_NOOP("cli", "d'autres utilisateurs ont des droits sur ce fichier de jeton ; retirez-les avec « chmod 600 »")));
#endif
        const QByteArray bytes = f.read(4097);
        if (bytes.size() > 4096) return fail(text(QT_TRANSLATE_NOOP("cli", "ce fichier de jeton dépasse 4096 octets")));
        const QString token = QString::fromLatin1(bytes.trimmed());
        if (isToken(token)) return token.toLower();
        if (--tries <= 0) return fail(text(QT_TRANSLATE_NOOP("cli", "un jeton est fait de 64 chiffres hexadécimaux")));
    }
}

QByteArray proof(const QString& token, Side side, const QString& clientNonce, const QString& serverNonce)
{
    const QByteArray message = QByteArray(side == Side::Server ? "imagine-control-v1 server" : "imagine-control-v1 client") + '\n' + clientNonce.toUtf8() + '\n' + serverNonce.toUtf8();
    return QMessageAuthenticationCode::hash(message, token.toLower().toLatin1(), QCryptographicHash::Sha256).toHex();
}

Handshake::Step Handshake::answer(const QByteArray& line, const QString& token, Value& reply)
{
    const auto request = img::json::parse(std::string_view(line.constData(), static_cast<size_t>(line.size())));
    reply = Value::object();
    const Value* id = request ? request->find("id") : nullptr;
    reply.set("id", id ? *id : Value());
    const Value* method = request ? request->find("method") : nullptr;
    const Value* params = request ? request->find("params") : nullptr;
    const auto field = [&](const char* name) {
        const Value* v = params ? params->find(name) : nullptr;
        return v && v->isString() ? QString::fromStdString(v->toString()) : QString();
    };
    const std::string name = method && method->isString() ? method->toString() : std::string();
    Value result = Value::object();
    const bool challenged = !serverNonce_.isEmpty();
    if (name == "auth.challenge" && !challenged && isToken(field("clientNonce"))) {
        clientNonce_ = field("clientNonce");
        serverNonce_ = newToken();
        result.set("serverNonce", serverNonce_.toStdString());
        result.set("serverProof", proof(token, Side::Server, clientNonce_, serverNonce_).toStdString());
        reply.set("ok", true);
        reply.set("result", result);
        return Step::Challenged;
    }
    const bool known = name == "auth" && !token.isEmpty() &&
                       (challenged ? !field("proof").isEmpty() && sameSecret(field("proof").toUtf8(), proof(token, Side::Client, clientNonce_, serverNonce_))
                                   : isToken(field("token")) && sameSecret(field("token").toUtf8(), token.toUtf8()));
    if (!known) {
        reply.set("ok", false);
        reply.set("error", "authentication required");
        return Step::Refused;
    }
    result.set("authenticated", true);
    reply.set("ok", true);
    reply.set("result", result);
    return Step::Accepted;
}

} // namespace remote

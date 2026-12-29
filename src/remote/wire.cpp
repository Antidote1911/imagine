#include "wire.h"

#include "args.h"

#include <QDateTime>
#include <QStringDecoder>
#include <QTcpSocket>
#include <QTimer>

namespace remote {

using cli::text;

namespace {

constexpr int kLingerMs = 250;       // le temps de lire la dernière réponse
constexpr int kConnectMs = 5000, kFreshMs = 25000;

Value failure(const Value& id, const QString& message, const char* code = nullptr)
{
    Value v = Value::object();
    v.set("id", id);
    v.set("ok", false);
    v.set("error", message.toStdString());
    if (code) v.set("errorCode", code);
    return v;
}
QString tooLong(qint64 limit) { return QStringLiteral("request exceeds %1 bytes").arg(limit); }

} // namespace

Value number(double n) { return Value(n); }

QByteArray encoded(const Value& reply, qint64 limit)
{
    QByteArray bytes = QByteArray::fromStdString(reply.dump());
    if (bytes.size() >= limit) {
        const Value* id = reply.find("id");
        bytes = QByteArray::fromStdString(failure(id ? *id : Value(), QStringLiteral("response exceeds %1 bytes; operation may have completed").arg(limit), kBudget).dump());
        if (bytes.size() >= limit) bytes = "{\"id\":null,\"ok\":false,\"error\":\"response budget exceeded\"}";
    }
    return bytes + '\n';
}

std::optional<Refusal> attempt(const std::function<void()>& work)
{
    try {
        work();
        return std::nullopt;
    } catch (const Refusal& r) {
        return r;
    } catch (const cli::Error& e) {
        return Refusal{kInvalid, e.message};
    } catch (const std::bad_alloc&) {
        return Refusal{kBudget, text(QT_TRANSLATE_NOOP("cli", "mémoire insuffisante"))};
    } catch (const std::exception& e) {
        return Refusal{kInternal, QString::fromUtf8(e.what())};
    }
}

QByteArray answer(const QByteArray& line, const Handler& handler, qint64 limit)
{
    std::string why;
    const auto request = img::json::parse(std::string_view(line.constData(), static_cast<size_t>(line.size())), &why);
    if (!request) return encoded(failure({}, QStringLiteral("bad JSON: ") + QString::fromStdString(why)), limit);
    const Value *id = request->find("id"), *method = request->find("method"), *params = request->find("params");
    const Value own = id ? *id : Value();
    if (!method || !method->isString()) return encoded(failure(own, QStringLiteral("missing `method`")), limit);
    Value reply = Value::object();
    reply.set("id", own);
    reply.set("ok", true);
    if (const auto refused = attempt([&] { reply.set("result", handler(method->toString(), params ? *params : Value())); })) reply = failure(own, refused->message, refused->code);
    return encoded(reply, limit);
}

bool Budget::charge(const Value& result)
{
    const std::string s = result.dump();
    const qint64 size = static_cast<qint64>(s.size()) + (escaped_ ? std::ranges::count_if(s, [](char c) { return c == '"' || c == '\\'; }) : 0);
    if (size > left_ - 1) return false;
    left_ -= size + 1;
    return true;
}

bool validUtf8(const QByteArray& bytes)
{
    QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    const QString s = decoder(bytes);
    Q_UNUSED(s)
    return !decoder.hasError();
}

Line readLine(FILE* in, QByteArray& line, qint64 limit)
{
    line.clear();
    qint64 size = 0;
    for (int c = 0;;) {
        c = std::getc(in);
        if (c == EOF) {
            if (size == 0) return Line::End;
            break;
        }
        ++size;
        if (c == '\n') break;
        if (size <= limit) line.append(static_cast<char>(c)); // le reste d'une ligne trop longue est lu et oublié
    }
    if (size > limit) {
        line.clear();
        return Line::TooLong;
    }
    return validUtf8(line) ? Line::Read : Line::NotUtf8;
}

// ---------------------------------------------------------------- le port

struct Server::Client : QObject {
    Client(QTcpSocket* s, QObject* parent) : QObject(parent), socket(s), idle(new QTimer(this)), deadline(new QTimer(this)) { s->setParent(this); }
    QTcpSocket* socket;
    QTimer *idle, *deadline;
    QByteArray pending;
    Handshake handshake;
    bool known = false, closing = false, counted = true;
};

Server::~Server()
{
    server_.close();
    for (const auto& c : std::as_const(clients_))
        if (c) c->socket->abort();
}

bool Server::listen(quint16 port, QString& error)
{
    connect(&server_, &QTcpServer::newConnection, this, &Server::accept, Qt::UniqueConnection);
    if (!isToken(token_)) error = text(QT_TRANSLATE_NOOP("cli", "un jeton est fait de 64 chiffres hexadécimaux"));
    else if (!server_.listen(QHostAddress(QHostAddress::LocalHost), port)) error = server_.errorString(); // jamais une autre adresse
    else return true;
    return false;
}

void Server::accept()
{
    while (QTcpSocket* socket = server_.nextPendingConnection()) {
        clients_.removeIf([](const QPointer<Client>& c) { return !c; });
        const auto count = std::ranges::count_if(clients_, [](const auto& c) { return c->counted; });
        auto* c = new Client(socket, this);
        clients_ << c;
        socket->setReadBufferSize(limits.request);
        connect(socket, &QTcpSocket::disconnected, c, [this, c] {
            c->counted = false;
            c->deleteLater();
            emit connectionsChanged(static_cast<int>(std::ranges::count_if(clients_, [](const auto& x) { return x && x->counted; })));
        });
        if (count >= limits.connections) {
            c->counted = false;
            send(c, encoded(failure({}, QStringLiteral("connection limit reached"))));
            close(c);
            continue;
        }
        c->idle->setSingleShot(true);
        c->idle->setInterval(limits.idleMs);
        connect(c->idle, &QTimer::timeout, c, [this, c] {
            if (!busy_) c->socket->abort();
            else c->idle->start(); // elle attend la fin d'une commande : ce n'est pas son silence
        });
        c->idle->start();
        // Le délai pour s'identifier part de la connexion : écrire sans cesse ne le prolonge pas
        c->deadline->setSingleShot(true);
        connect(c->deadline, &QTimer::timeout, c, [c] {
            if (!c->known) c->socket->abort();
        });
        c->deadline->start(limits.authMs);
        connect(socket, &QTcpSocket::readyRead, c, [this, c] {
            c->idle->start();
            pump(c);
        });
        connect(socket, &QTcpSocket::bytesWritten, c, [this, c] {
            c->idle->start();
            pump(c);
        });
        emit connectionsChanged(static_cast<int>(count) + 1);
        pump(c);
    }
}

void Server::send(Client* c, const QByteArray& bytes) { c->socket->write(bytes); }

void Server::close(Client* c)
{
    if (c->closing) return;
    c->closing = true;
    // Ce qui arrive encore est lu et oublié : une fermeture sur des octets non lus effacerait la réponse chez le client
    connect(c->socket, &QTcpSocket::readyRead, c, [c] { c->socket->readAll(); });
    c->socket->readAll();
    QTimer::singleShot(kLingerMs, c, [c] { c->socket->disconnectFromHost(); });
    QTimer::singleShot(4 * kLingerMs, c, [c] { c->socket->abort(); });
}

void Server::later()
{
    QTimer::singleShot(0, this, [this] {
        const auto all = clients_;
        for (const auto& c : all)
            if (c) pump(c);
    });
}

void Server::pump(Client* c)
{
    const QPointer<Client> alive(c);
    // Une demande à la fois, et la suivante seulement quand la réponse est partie : rien ne s'accumule
    while (alive && !c->closing && !busy_ && c->socket->bytesToWrite() == 0) {
        qsizetype end = c->pending.indexOf('\n');
        if (end < 0) {
            const QByteArray more = c->socket->read(limits.request - c->pending.size());
            c->pending += more;
            end = c->pending.indexOf('\n');
            if (end < 0) {
                if (c->pending.size() < limits.request) {
                    if (more.isEmpty()) return;
                    continue;
                }
                send(c, encoded(failure({}, tooLong(limits.request))));
                close(c);
                return;
            }
        }
        const QByteArray line = c->pending.left(end);
        c->pending.remove(0, end + 1);
        if (line.trimmed().isEmpty()) continue;
        if (!validUtf8(line)) {
            send(c, encoded(failure({}, QStringLiteral("request is not valid UTF-8"))));
            close(c);
            return;
        }
        if (!c->known) {
            Value reply;
            const Handshake::Step step = c->handshake.answer(line, token_, reply);
            send(c, encoded(reply));
            if (step == Handshake::Step::Accepted) c->known = true, c->deadline->stop();
            if (step != Handshake::Step::Refused) continue;
            close(c);
            return;
        }
        busy_ = true;
        const QByteArray reply = answer(line, [this](const std::string& method, const Value& params) {
            if (method == "auth" || method == "auth.challenge") throw Refusal{kInvalid, QStringLiteral("already authenticated")};
            return handler_(method, params);
        }, limits.response);
        busy_ = false;
        if (alive) {
            c->idle->start();
            send(c, reply);
        }
        later();
    }
}

// ---------------------------------------------------------------- le client

Bridge::Bridge(quint16 port, QString token) : port_(port), token_(std::move(token)) {}
Bridge::~Bridge() = default;

std::optional<quint16> Bridge::address(const QString& given)
{
    QString s = given;
    for (const char* host : {"127.0.0.1:", "localhost:"})
        if (s.startsWith(QLatin1String(host))) {
            s = s.mid(qstrlen(host));
            break;
        }
    bool ok = false;
    const uint port = s.toUInt(&ok);
    return ok && port > 0 && port < 65536 && s[0].isDigit() ? std::optional(static_cast<quint16>(port)) : std::nullopt;
}

QByteArray Bridge::exchange(const Value& request, int timeoutMs)
{
    const auto lost = [&](const QString& why) {
        socket_.reset();
        return Refusal{kInternal, text(QT_TRANSLATE_NOOP("cli", "la connexion avec Imagine a échoué : %1")).arg(why)};
    };
    const QByteArray line = QByteArray::fromStdString(request.dump()) + '\n';
    if (line.size() > kMaxRequest) throw Refusal{kBudget, tooLong(kMaxRequest)};
    const qint64 end = QDateTime::currentMSecsSinceEpoch() + timeoutMs;
    const auto left = [&] { return static_cast<int>(std::max<qint64>(0, end - QDateTime::currentMSecsSinceEpoch())); };
    socket_->write(line);
    while (socket_->bytesToWrite() > 0)
        if (!socket_->waitForBytesWritten(left())) throw lost(socket_->errorString());
    QByteArray reply;
    while (!reply.endsWith('\n')) {
        if (!socket_->canReadLine() && socket_->bytesAvailable() == 0 && !socket_->waitForReadyRead(left())) throw lost(socket_->errorString());
        reply += socket_->readLine(kMaxResponse + 1 - reply.size());
        if (reply.size() > kMaxResponse) throw lost(QStringLiteral("response exceeds %1 bytes").arg(kMaxResponse));
    }
    return reply;
}

void Bridge::connect()
{
    socket_ = std::make_unique<QTcpSocket>();
    socket_->connectToHost(QHostAddress(QHostAddress::LocalHost), port_);
    const auto fail = [&](const QString& why) {
        socket_.reset();
        return Refusal{kInternal, why};
    };
    const auto refused = [&](const QString& why) {
        fate_ = Fate::TokenRefused;
        return fail(why);
    };
    if (!socket_->waitForConnected(kConnectMs)) throw fail(text(QT_TRANSLATE_NOOP("cli", "Imagine n'écoute pas sur le port %1 : lancez-le avec --control")).arg(port_));
    const auto ask = [&](const char* method, const char* name, const QString& value) {
        Value request = Value::object(), params = Value::object();
        params.set(name, value.toStdString());
        request.set("id", 0);
        request.set("method", method);
        request.set("params", params);
        const auto reply = img::json::parse(exchange(request, kConnectMs).toStdString());
        const Value *ok = reply ? reply->find("ok") : nullptr, *result = reply ? reply->find("result") : nullptr;
        if (!ok || !ok->toBool() || !result) throw refused(text(QT_TRANSLATE_NOOP("cli", "ce programme a refusé le jeton")));
        return *result;
    };
    const QString nonce = newToken();
    const Value challenge = ask("auth.challenge", "clientNonce", nonce);
    const auto field = [&](const char* name) {
        const Value* v = challenge.find(name);
        return v && v->isString() ? QString::fromStdString(v->toString()) : QString();
    };
    const QString server = field("serverNonce");
    if (!isToken(server) || !sameSecret(field("serverProof").toUtf8(), proof(token_, Side::Server, nonce, server)))
        throw refused(text(QT_TRANSLATE_NOOP("cli", "le programme qui écoute sur ce port ne connaît pas le jeton : rien ne lui est envoyé")));
    ask("auth", "proof", QString::fromLatin1(proof(token_, Side::Client, nonce, server)));
}

Value Bridge::call(const std::string& method, const Value& params)
{
    fate_ = Fate::Unsent;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    // Le programme ferme une connexion silencieuse : une neuve avant qu'il ne le fasse
    if (!socket_ || now - used_ > kFreshMs || socket_->state() != QAbstractSocket::ConnectedState) connect();
    Value request = Value::object();
    const int id = next_++;
    request.set("id", id);
    request.set("method", method);
    request.set("params", params);
    if (static_cast<qint64>(request.dump().size()) >= kMaxRequest) throw Refusal{kBudget, tooLong(kMaxRequest)};
    fate_ = Fate::Uncertain;
    const auto reply = img::json::parse(exchange(request, callMs).toStdString());
    used_ = QDateTime::currentMSecsSinceEpoch();
    const Value* ok = reply ? reply->find("ok") : nullptr;
    const Value* same = reply ? reply->find("id") : nullptr;
    if (!ok || !same || same->toNumber() != id) {
        socket_.reset();
        throw Refusal{kInternal, text(QT_TRANSLATE_NOOP("cli", "réponse illisible du programme"))};
    }
    fate_ = Fate::Answered;
    const Value* result = reply->find("result");
    if (ok->toBool()) return result ? *result : Value();
    const Value *why = reply->find("error"), *code = reply->find("errorCode");
    static constexpr const char* codes[] = {kUnknownCommand, kDisabled, kNoDocument, kInvalid, kPath, kNotFound, kBudget};
    const auto known = std::ranges::find_if(codes, [&](const char* c) { return code && code->toString() == c; });
    throw Refusal{known == std::end(codes) ? kInternal : *known, why ? QString::fromStdString(why->toString()) : QString()};
}

} // namespace remote

// Le protocole du pilotage externe : une demande JSON par ligne, « {id, method, params} », une réponse par ligne,
// « {id, ok, result} » ou « {id, ok, error, errorCode} » (PhotoCraft docs/control-protocol.md). Sur l'entrée standard, ou par un
// port de 127.0.0.1 où chaque connexion s'identifie d'abord (security.h).
#pragma once

#include "security.h"

#include <QObject>
#include <QPointer>
#include <QTcpServer>

#include <cstdio>
#include <functional>

class QTcpSocket;
class QTimer;

namespace remote {

// Une méthode ; elle refuse par Refusal ou cli::Error
using Handler = std::function<Value(const std::string& method, const Value& params)>;

Value number(double n);
// Ce que coûte une réponse : l'enveloppe entière est écrite avant d'être envoyée, et une réponse trop longue devient une erreur
QByteArray encoded(const Value& reply, qint64 limit = kMaxResponse); // avec son retour
QByteArray answer(const QByteArray& line, const Handler& handler, qint64 limit = kMaxResponse);
// L'échec de work, sous la forme d'un refus
std::optional<Refusal> attempt(const std::function<void()>& work);

// Les réponses d'un lot gardées ensemble : chacune est comptée avant la suivante. escaped : comptée comme elle s'écrit
// dans un texte JSON (MCP)
class Budget {
public:
    explicit Budget(bool escaped = false, qint64 bytes = kMaxResponse - kMaxRequest - 4096) : left_(bytes), escaped_(escaped) {}
    bool charge(const Value& result);

private:
    qint64 left_;
    bool escaped_;
};

// Une ligne de l'entrée standard, sans en garder plus de la limite
enum class Line { Read, End, TooLong, NotUtf8 };
Line readLine(FILE* in, QByteArray& line, qint64 limit = kMaxRequest);
bool validUtf8(const QByteArray& bytes);

class Server : public QObject {
    Q_OBJECT
public:
    struct Limits {
        int connections = kMaxConnections, idleMs = kIdleMs, authMs = kAuthMs;
        qint64 request = kMaxRequest, response = kMaxResponse;
    };
    Server(QString token, Handler handler, QObject* parent = nullptr) : QObject(parent), token_(std::move(token)), handler_(std::move(handler)) {}
    ~Server() override;
    bool listen(quint16 port, QString& error); // 0 : un port libre
    quint16 port() const { return server_.serverPort(); }
    QHostAddress address() const { return server_.serverAddress(); }
    Limits limits;

signals:
    void connectionsChanged(int count);

private:
    struct Client;
    void accept();
    void pump(Client* c);
    void later(); // les lignes en attente, une fois la demande en cours finie
    void send(Client* c, const QByteArray& bytes);
    void close(Client* c);

    QTcpServer server_;
    QString token_;
    Handler handler_;
    QList<QPointer<Client>> clients_;
    bool busy_ = false; // une commande peut traiter des évènements : les autres demandes attendent
};

// Le client de « mcp --bridge » : il vérifie que le programme connaît le jeton avant de prouver qu'il le connaît aussi
class Bridge {
public:
    Bridge(quint16 port, QString token);
    ~Bridge();
    Value call(const std::string& method, const Value& params); // Refusal
    // Ce qu'il est advenu de la dernière demande quand call lève un refus : seul Uncertain laisse un doute sur son exécution
    enum class Fate { Unsent, TokenRefused, Uncertain, Answered };
    Fate fate() const { return fate_; }
    int callMs = 55000; // l'attente d'une réponse
    static std::optional<quint16> address(const QString& text); // « port », 127.0.0.1:port ou localhost:port

private:
    void connect();
    QByteArray exchange(const Value& request, int timeoutMs);
    std::unique_ptr<QTcpSocket> socket_;
    quint16 port_;
    QString token_;
    qint64 used_ = 0;
    int next_ = 1;
    Fate fate_ = Fate::Unsent;
};

} // namespace remote

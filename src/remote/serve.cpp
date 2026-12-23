#include "commands.h"
#include "desk.h"
#include "files.h"
#include "wire.h"

#include <QCoreApplication>
#include <QTimer>

namespace remote {

using cli::text;

namespace {

constexpr int kAloneMs = 30 * 60 * 1000; // un serveur sur un port, sans aucune connexion
constexpr const char* kPortVariable = "IMAGINE_CONTROL_PORT";

int usage(const cli::Args& args, const QString& message)
{
    std::fputs(cli::usageError(args.command, message).toUtf8().constData(), stderr);
    return 2;
}

} // namespace

Access access(const cli::Args& args)
{
    Access a;
    const auto from = [&](const char* option, const char* variable) {
        if (args.has(option)) return args.value(option);
        // Une option donnée l'emporte sur les deux variables
        const QString v = args.has("control-token") || args.has("control-token-file") ? QString() : qEnvironmentVariable(variable).trimmed();
        return v.isEmpty() ? QString() : v;
    };
    a.token = from("control-token", "IMAGINE_CONTROL_TOKEN");
    a.tokenPath = from("control-token-file", "IMAGINE_CONTROL_TOKEN_FILE");
    for (const auto& [name, value] : args.steps)
        if (name == QLatin1String("automation-read-root")) a.readRoots << value;
    if (args.has("automation-write-root")) a.writeRoot = args.value("automation-write-root");
    return a;
}

int serve(const cli::Args& args)
{
    QString port = args.value("port");
    if (!args.has("port") && !(port = qEnvironmentVariable(kPortVariable).trimmed()).isEmpty()) cli::complain(QStringLiteral("%1=%2").arg(QLatin1String(kPortVariable), port));
    const bool tcp = !port.isEmpty();
    if (!tcp && (args.has("control-token") || args.has("control-token-file"))) return usage(args, text(QT_TRANSLATE_NOOP("cli", "un jeton demande --port")));
    bool ok = true;
    const uint number = tcp ? port.toUInt(&ok) : 0;
    if (!ok || number > 65535) return usage(args, text(QT_TRANSLATE_NOOP("cli", "un port est un nombre de 0 à 65535 (0 : un port libre)")));
    const Access a = access(args);
    QString error, announce, token;
    Workspace files;
    if (!files.setRoots(a.readRoots, a.writeRoot, error)) throw cli::Error{error};
    if (tcp && (token = a.serverToken(announce, error)).isEmpty()) return usage(args, error);

    cli::Player player;
    Desk desk(player, files);
    const Handler handler = [&](const std::string& method, const Value& params) { return desk.handle(method, params); };
    if (tcp) {
        Server server(token, handler);
        if (!server.listen(static_cast<quint16>(number), error)) throw cli::Error{error};
        if (!announce.isEmpty()) cli::complain(announce);
        cli::complain(QStringLiteral("serving on 127.0.0.1:%1").arg(server.port()));
        QTimer alone;
        alone.setSingleShot(true);
        alone.setInterval(kAloneMs);
        QObject::connect(&alone, &QTimer::timeout, qApp, &QCoreApplication::quit);
        QObject::connect(&server, &Server::connectionsChanged, &alone, [&](int n) { n ? alone.stop() : alone.start(); });
        alone.start();
        return QCoreApplication::exec();
    }
    QByteArray line;
    for (;;) {
        const Line got = readLine(stdin, line);
        if (got == Line::End) return 0;
        if (got == Line::Read && line.trimmed().isEmpty()) continue;
        QByteArray reply;
        if (got == Line::Read) {
            QCoreApplication::processEvents();
            reply = answer(line, handler);
        } else {
            Value v = Value::object();
            v.set("id", Value());
            v.set("ok", false);
            v.set("error", got == Line::TooLong ? QStringLiteral("request exceeds %1 bytes").arg(kMaxRequest).toStdString() : std::string("request is not valid UTF-8"));
            reply = encoded(v);
        }
        std::fwrite(reply.constData(), 1, static_cast<size_t>(reply.size()), stdout);
        if (std::fflush(stdout) != 0) return 1; // personne ne lit plus
    }
}

} // namespace remote

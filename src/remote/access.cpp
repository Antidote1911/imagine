#include "access.h"

#include "args.h"

namespace remote {

using cli::text;

QString Access::serverToken(QString& announce, QString& error) const
{
    if (!token.isNull() && !tokenPath.isNull()) {
        error = text(QT_TRANSLATE_NOOP("cli", "donnez --control-token ou --control-token-file, pas les deux"));
        return {};
    }
    if (!token.isNull()) {
        if (isToken(token)) return token.toLower();
        error = text(QT_TRANSLATE_NOOP("cli", "un jeton est fait de 64 chiffres hexadécimaux"));
        return {};
    }
    if (!tokenPath.isNull()) {
        const QString t = tokenFile(tokenPath, true, error);
        if (!t.isEmpty()) announce = QStringLiteral("control token file: ") + tokenPath;
        return t;
    }
    const QString t = newToken();
    announce = QStringLiteral("control token: ") + t;
    return t;
}

QString Access::clientToken(QString& error) const
{
    if (token.isNull() == tokenPath.isNull()) {
        error = token.isNull() ? text(QT_TRANSLATE_NOOP("cli", "donnez --control-token ou --control-token-file")) : text(QT_TRANSLATE_NOOP("cli", "donnez --control-token ou --control-token-file, pas les deux"));
        return {};
    }
    if (!tokenPath.isNull()) return tokenFile(tokenPath, false, error);
    if (isToken(token)) return token.toLower();
    error = text(QT_TRANSLATE_NOOP("cli", "un jeton est fait de 64 chiffres hexadécimaux"));
    return {};
}

} // namespace remote

#pragma once

#include <QSet>
#include <QString>

#include <algorithm>

// Réserver un nom de préréglage dans une liste insensible à la casse. Le numéro en cas de doublon
// fait partie des 255 caractères de PhotoCraft, sans couper les paires de substitution UTF-16.
inline QString uniquePresetName(QSet<QString>& used, const QString& base)
{
    const auto chars = base.toStdU32String();
    for (int n = 1; ; ++n) {
        const QString suffix = n == 1 ? QString() : QStringLiteral(" %1").arg(n);
        const QString name = QString::fromUcs4(chars.data(), std::min(qsizetype(chars.size()), 255 - suffix.size())) + suffix;
        if (used.contains(name.toCaseFolded())) continue;
        used.insert(name.toCaseFolded());
        return name;
    }
}

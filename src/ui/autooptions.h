#pragma once

#include "core/adjust.h"

#include <QColor>
#include <QSettings>

#include <algorithm>
#include <cmath>
#include <optional>

// « Options de correction automatique des couleurs » enregistrées (« Enregistrer comme valeurs par défaut »)
// levels : le bouton de Niveaux sur un document RVB 8 bits, qui améliore la luminosité et le contraste tant que rien n'est enregistré
inline img::AutoOptions savedAutoOptions(std::optional<img::AutoLevels> command = {}, bool levels = false)
{
    img::AutoOptions o;
    QSettings settings;
    settings.beginGroup(QStringLiteral("adjust"));
    // Les trois commandes d'Image gardent leur algorithme. Seule Couleur reprend l'alignement des tons moyens.
    if (command) {
        o.algorithm = *command;
        o.snapNeutral = *command == img::AutoLevels::Color && settings.value(QStringLiteral("autoSnapNeutral"), true).toBool();
    } else {
        if (levels) o.algorithm = img::AutoLevels::BrightnessContrast;
        const int algorithm = settings.value(QStringLiteral("autoAlgorithm"), static_cast<int>(o.algorithm)).toInt();
        o.algorithm = static_cast<img::AutoLevels>(std::clamp(algorithm, 0, 4));
        // Ce choix de la boîte a d'abord été enregistré comme celui de Couleur automatique
        if (o.algorithm == img::AutoLevels::Color) o.algorithm = img::AutoLevels::DarkLight;
        o.snapNeutral = settings.value(QStringLiteral("autoSnapNeutral"), o.snapNeutral).toBool();
    }
    const auto clip = [&](const QString& key, float fallback) {
        bool ok = false;
        const float value = settings.value(key).toFloat(&ok);
        return ok && std::isfinite(value) ? std::clamp(value, 0.f, 9.99f) : fallback;
    };
    o.shadowClip = clip(QStringLiteral("autoShadowClip"), o.shadowClip);
    o.highlightClip = clip(QStringLiteral("autoHighlightClip"), o.highlightClip);
    const auto color = [&](const QString& key, const std::array<float, 3>& fallback) {
        const QColor c(settings.value(key).toString());
        return c.isValid() ? std::array<float, 3>{static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF())} : fallback;
    };
    o.shadow = color(QStringLiteral("autoShadow"), o.shadow);
    o.midtone = color(QStringLiteral("autoMidtone"), o.midtone);
    o.highlight = color(QStringLiteral("autoHighlight"), o.highlight);
    return o;
}

inline void saveAutoOptions(const img::AutoOptions& o)
{
    QSettings settings;
    settings.beginGroup(QStringLiteral("adjust"));
    settings.setValue(QStringLiteral("autoAlgorithm"), static_cast<int>(o.algorithm));
    settings.setValue(QStringLiteral("autoSnapNeutral"), o.snapNeutral);
    settings.setValue(QStringLiteral("autoShadowClip"), o.shadowClip);
    settings.setValue(QStringLiteral("autoHighlightClip"), o.highlightClip);
    settings.setValue(QStringLiteral("autoShadow"), QColor::fromRgbF(o.shadow[0], o.shadow[1], o.shadow[2]).name());
    settings.setValue(QStringLiteral("autoMidtone"), QColor::fromRgbF(o.midtone[0], o.midtone[1], o.midtone[2]).name());
    settings.setValue(QStringLiteral("autoHighlight"), QColor::fromRgbF(o.highlight[0], o.highlight[1], o.highlight[2]).name());
}

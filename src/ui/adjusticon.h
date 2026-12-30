// Icône de chaque réglage : boutons du panneau Réglages, vignette du calque de réglage, en-tête de Propriétés
#pragma once

#include "core/adjust.h"

#include <QString>

inline QString adjustmentIcon(img::Adjustment::Kind kind)
{
    using K = img::Adjustment::Kind;
    switch (kind) {
    case K::Light:
    case K::BrightnessContrast: return QStringLiteral("sun");
    case K::Levels: return QStringLiteral("chart-column");
    case K::Curves: return QStringLiteral("spline");
    case K::Exposure: return QStringLiteral("aperture");
    case K::ClarityDehaze: return QStringLiteral("sparkles");
    case K::Grain: return QStringLiteral("spray-can");
    case K::CameraRaw: return QStringLiteral("camera");
    case K::Vibrance: return QStringLiteral("triangle");
    case K::HueSaturation: return QStringLiteral("palette");
    case K::ColorBalance: return QStringLiteral("sliders-horizontal");
    case K::BlackWhite: return QStringLiteral("contrast");
    case K::PhotoFilter: return QStringLiteral("camera");
    case K::ChannelMixer: return QStringLiteral("blend");
    case K::ColorLookup: return QStringLiteral("grid-2x2");
    case K::Invert: return QStringLiteral("flip-horizontal-2");
    case K::Posterize: return QStringLiteral("layers");
    case K::Threshold: return QStringLiteral("slash");
    case K::GradientMap: return QStringLiteral("droplets");
    case K::SelectiveColor: return QStringLiteral("target");
    default: return QStringLiteral("contrast");
    }
}

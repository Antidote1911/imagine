// Réglages des outils gardés d'un lancement à l'autre, comme dans Photoshop : outil actif, couleurs de premier plan
// et d'arrière-plan, formes des outils de peinture (taille, dureté, opacité, flux, mode, pression, lissage, pointe
// et dynamiques), et les options simples de la barre d'options.
#pragma once

#include "core/brush.h"

#include <QVariantMap>

class QSettings;
struct ToolState;
struct OutlineFillSettings;

QVariantMap outlineToMap(const OutlineFillSettings& o);
void outlineFromMap(const QVariantMap& m, OutlineFillSettings& o);

QVariantMap brushToMap(const img::BrushSettings& b);
void brushFromMap(const QVariantMap& m, img::BrushSettings& b); // les clés absentes gardent la valeur de b

void saveToolSettings(QSettings& settings, const ToolState& tools);
void loadToolSettings(const QSettings& settings, ToolState& tools);

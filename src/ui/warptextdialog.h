// Boîte « Déformer le texte » de Photoshop (Texte › Déformer le texte…, bouton de la barre d'options de l'outil
// Texte) : style, orientation Horizontal ou Vertical, Inflexion, Distorsion horizontale et verticale.
#pragma once

#include "core/textlayer.h"
#include "core/warp.h"

#include <QIcon>

#include <functional>

class QWidget;

// Une grille déformée par style, pour les listes de styles (optionsbar.cpp)
QIcon warpIcon(img::WarpStyle style);

// Change les réglages de déformation de t ; preview reçoit chaque essai (aperçu en direct). Faux si annulé.
bool askWarpText(QWidget* parent, img::TextContent& t, const std::function<void(const img::TextContent&)>& preview);

// Couleurs d'outil d'un document 32 bits par couche : les valeurs mêmes de ses pixels, en lumière linéaire, y compris
// négatives ou au-delà du blanc. Une QColor les porte partout dans l'interface, codées en sRVB (étendu au besoin) ; ses
// composantes n'ont pas assez de chiffres, les valeurs exactes sont donc gardées à côté pour les dernières couleurs.
#pragma once

#include "core/paintnative.h"

#include <QColor>

#include <array>

// La couleur d'outil de ces valeurs, et ces valeurs pour n'importe quelle couleur
QColor lightColor(const std::array<float, 3>& light);
std::array<float, 3> lightOf(const QColor& c);
// Plus claire que le blanc ou négative : seul un document 32 bits la garde
bool beyondWhite(const QColor& c);
// Ses valeurs codées en sRVB : sans borne pour un document 32 bits, de 0 à 1 sinon
std::array<float, 3> toolRgb(const QColor& c, bool light);
// Le chemin inverse : la couleur du sélecteur pour ces valeurs codées, celles d'un calque
QColor codedColor(const std::array<float, 3>& rgb);
img::ToolColor toToolColor(const QColor& c);
QColor toolColor(const img::ToolColor& c);

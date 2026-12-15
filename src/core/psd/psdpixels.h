#pragma once

#include "psdfile.h"

#include "../document.h"

// Plans d'un PSD (gros-boutistes, une couche à la fois) ↔ tuiles d'imagine.
namespace img::psd {

int sampleDepth(SampleType s); // 8, 16 ou 32

// Plans d'une image width × height, dans l'ordre du fichier : les couleurs, puis l'alpha. Une couche absente (vide) vaut
// zéro, l'alpha absent l'opacité. CMJN : le fichier range l'encre à l'envers. unmatte : les couleurs ont été posées
// sur du blanc (image fusionnée).
void fillTiles(TileBuffer& out, const DocumentColor& color, int width, int height, std::span<const View> planes, bool unmatte = false);
// Pixels exacts du rectangle r (coordonnées du tampon) : couleurs puis alpha, une Bytes par couche.
std::vector<Bytes> takePlanes(const TileBuffer& in, const DocumentColor& color, Rect r);

// Plan de gris (masque, couche alpha) de profondeur depth.
// exact : les valeurs de 16 ou 32 bits du fichier sont gardées telles quelles
void fillMask(TileBuffer& out, int width, int height, View plane, int depth, bool invert = false, bool exact = false);
Bytes takeMask(const TileBuffer& in, Rect r, int depth, bool invert = false);
// Plus petit rectangle qui contient tout ce qui n'est pas la valeur de remplissage.
Rect maskBounds(const TileBuffer& in);

} // namespace img::psd

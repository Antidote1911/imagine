#pragma once

#include "psdfile.h"

#include "../document.h"

#include <map>
#include <memory>

// Plans d'un PSD (gros-boutistes, une couche à la fois) ↔ tuiles d'imagine.
namespace img::psd {

int sampleDepth(SampleType s); // 8, 16 ou 32

// Plans d'une image width × height, dans l'ordre du fichier : les couleurs, puis l'alpha. Une couche absente (vide) vaut
// zéro, l'alpha absent l'opacité. CMJN : le fichier range l'encre à l'envers. unmatte : les couleurs ont été posées
// sur du blanc (image fusionnée). top : première rangée, multiple de kTile, quand planes n'est qu'une bande de l'image.
// flat : tuiles d'une seule couleur déjà faites, d'une bande à l'autre ; elles ne prennent la mémoire que d'une seule
using FlatTiles = std::map<Bytes, std::shared_ptr<Tile>>;
void fillTiles(TileBuffer& out, const DocumentColor& color, int width, int height, std::span<const View> planes, bool unmatte = false, int top = 0,
               FlatTiles* flat = nullptr);
// Pixels exacts du rectangle r (coordonnées du tampon) : couleurs puis alpha, une Bytes par couche.
std::vector<Bytes> takePlanes(const TileBuffer& in, const DocumentColor& color, Rect r);
// Un seul de ces plans (l'alpha après les couleurs), écrit dans out
void takePlane(const TileBuffer& in, const DocumentColor& color, Rect r, int channel, uint8_t* out);
// L'alpha est-il plein partout ? En octets du fichier, ou dans ce rectangle
bool opaquePlane(View alpha, SampleType s);
bool opaque(const TileBuffer& in, const DocumentColor& color, Rect r);

// Plan de gris (masque, couche alpha) de profondeur depth.
// exact : les valeurs de 16 ou 32 bits du fichier sont gardées telles quelles
// top : comme pour fillTiles
void fillMask(TileBuffer& out, int width, int height, View plane, int depth, bool invert = false, bool exact = false, int top = 0);
Bytes takeMask(const TileBuffer& in, Rect r, int depth, bool invert = false);
void takeMask(const TileBuffer& in, Rect r, int depth, bool invert, uint8_t* out);
// Plus petit rectangle qui contient tout ce qui n'est pas la valeur de remplissage.
Rect maskBounds(const TileBuffer& in);

} // namespace img::psd

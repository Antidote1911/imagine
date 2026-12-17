// Image › Recouvrement… (PhotoCraft, algo/trap.rs) : préparation à l'impression d'un document CMJN. Chaque encre
// s'étale de width pixels (dilatation carrée), mais seulement sous des pixels déjà encrés : les bords entre deux
// couleurs gagnent une bande de recouvrement, le bord de l'objet sur le papier ne bouge pas. L'alpha ne change pas.
#pragma once

#include "layer.h"

namespace img {

// Les encres d'un tampon entrelacé (ch valeurs par pixel, les 4 premières sont C, M, J, N), en place
void trapInks(float* px, int w, int h, int ch, int width);
// Le calque (document CMJN) dans la zone canvas ; rend la zone modifiée (vide hors du CMJN)
Rect trap(Plane& layer, Rect canvas, int width);

} // namespace img

// Masques de fusion : création (Calque › Masque de fusion), application, conversion en sélection, et passage
// par un calque « d'écart » pour les changements de géométrie.
#pragma once

#include "layer.h"
#include "mask.h"

namespace img {

// Masque d'après la sélection du document : reveal, la sélection reste visible et le reste est caché
// (« Faire apparaître la sélection ») ; sinon l'inverse (« Masquer la sélection »).
LayerMask maskFromSelection(const Mask& selection, bool reveal);
// « D'après la transparence » : le masque prend l'alpha du calque, dont les pixels deviennent opaques.
LayerMask maskFromTransparency(Layer& layer);

// Applique le masque aux pixels du calque puis le retire ; un masque désactivé est seulement retiré.
void applyLayerMask(Layer& layer);

// Ctrl + clic sur une vignette : sélection d'après le masque, ou d'après la transparence du calque.
Mask selectionFromMask(const LayerMask& mask, int width, int height);
Mask selectionFromLayer(const Layer& layer, int width, int height);

// Valeurs du masque sur n pixels de la ligne y du document, à partir de x.
void readMaskRow(const LayerMask& mask, int x, int y, int n, uint8_t* out);

// Calque d'écart : son alpha vaut l'écart entre le masque et sa valeur hors masque, nul hors du contenu.
// Les fonctions de géométrie des calques s'appliquent ainsi aux masques ; setMaskFromLayer() revient au masque.
Layer maskAsLayer(const LayerMask& mask);
void setMaskFromLayer(LayerMask& mask, const Layer& diff);

// Couleur peinte sur un masque : le gris de même luminosité, opaque.
Rgba8 maskGray(Rgba8 straight);

} // namespace img

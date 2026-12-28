// Masques de fusion : création (Calque › Masque de fusion), application, conversion en sélection, et passage
// par un calque « d'écart » pour les changements de géométrie.
#pragma once

#include "layer.h"
#include "mask.h"

#include <optional>
#include <vector>

namespace img {

// Masque d'après la sélection du document : reveal, la sélection reste visible et le reste est caché
// (« Faire apparaître la sélection ») ; sinon l'inverse (« Masquer la sélection »).
LayerMask maskFromSelection(const Mask& selection, bool reveal);
// « D'après la transparence » : le masque prend l'alpha du calque, dont les pixels deviennent opaques.
LayerMask maskFromTransparency(Layer& layer);

// La commande Appliquer demande les pixels du calque lui-même. Supprimer reste possible sur un groupe.
inline bool canApplyLayerMask(const Layer& layer)
{
    return layer.mask && layer.hasPixels() && !layer.text && !layer.smart && !layer.shape;
}

// Applique le masque (avec sa densité et son contour progressif, bornés par canvas s'il n'est pas vide) aux pixels
// du calque puis le retire ; un masque désactivé est seulement retiré.
void applyLayerMask(Layer& layer, Rect canvas = {});
// Le masque vectoriel appliqué aux pixels du calque puis retiré (le calque cesse d'être un calque de forme)
void applyVectorMask(Layer& layer);
// Un calque de pixels dont le masque vectoriel peut entrer dans les pixels sans changer l'image (PhotoCraft #31380) : ni cadre, ni
// vidéo, ni masque désactivé, ni calque verrouillé, ni effets dont le masque fait la forme
bool canApplyVectorMask(const Layer& layer);

// Ctrl + clic sur une vignette : sélection d'après ce seul masque (inversion comprise), ou d'après la transparence du calque.
Mask selectionFromMask(const LayerMask& mask, int width, int height);
Mask selectionFromLayer(const Layer& layer, int width, int height);

// Valeurs du masque sur n pixels de la ligne y du document, à partir de x.
void readMaskRow(const LayerMask& mask, int x, int y, int n, uint8_t* out);
void readMaskRow(const LayerMask& mask, int x, int y, int n, float* out); // de 0 à 1, exactes en 16 et 32 bits

// Masque inversé, densité ou contour progressif réglés (panneau Propriétés)
inline bool maskAdjusted(const LayerMask& m) { return m.inverted || m.density < 1.f || m.feather > 0.f; }
// Écart type du flou d'un contour progressif de px pixels : celui de Photoshop s'étale plus que σ = px pour les
// petits rayons, σ² = px² + min(px, 1)/6 (mesures de PhotoCraft) ; plafonné à 1000
float featherSigma(float px);
// Flou gaussien approché d'un plan w × h : trois passes de boîte « étendue » par axe dont la variance vaut
// exactement σ² ; au-delà de ses bords, le plan continue avec ses valeurs de bord (PhotoCraft, feather::gaussian)
void featherPlane(std::vector<float>& v, int w, int h, float sigma);
// Valeurs effectives de ce seul masque (inversion, densité, puis contour progressif) sur n pixels de la ligne y, à partir
// de x ; canvas borne le flou (le masque continue au-delà avec ses valeurs de bord, comme dans Photoshop). Sans réglage,
// mêmes valeurs que readMaskRow.
void readOwnMaskRow(const LayerMask& mask, Rect canvas, int x, int y, int n, uint8_t* out);
void readOwnMaskRow(const LayerMask& mask, Rect canvas, int x, int y, int n, float* out);

// Masques composés : ce que le calque applique vraiment. C'est par ici que passe tout le rendu. mask est Layer::mask, avec
// les masques de sa liste ; un masque désactivé est ignoré, et tout se voit si aucun n'est actif. Un masque seul donne
// readOwnMaskRow.
void composeMaskRow(MaskOp op, float* a, const float* b, int n); // a, le résultat courant, combiné au masque suivant b
void readEffectiveMaskRow(const LayerMask& mask, Rect canvas, int x, int y, int n, uint8_t* out);
// Les mêmes de 0 à 1, sans l'arrondi à 8 bits de la densité et du flou
void readEffectiveMaskRow(const LayerMask& mask, Rect canvas, int x, int y, int n, float* out);
float effectiveMaskValue(const LayerMask& mask, Rect canvas, int x, int y);
// Sa valeur loin de toute tuile
float effectiveMaskOutside(const LayerMask& mask);
// Tous les masques actifs sont sans pixels et laissent tout voir
bool maskRevealsAll(const LayerMask& mask);
// Cadre de ce que montrent les masques, sans densité ni contour progressif ; rien si loin d'eux tout se voit, ou s'ils
// cachent tout
std::optional<Rect> maskShapeBounds(const LayerMask& mask);
// Un seul masque ordinaire qui fait la même chose, à la même profondeur : le masque lui-même s'il n'a rien de composé, ses
// pixels inversés s'il est seulement inversé (densité et contour restent réglables) ; sinon tout est calculé dans ses pixels
LayerMask mergedMask(const LayerMask& mask, Rect canvas);

// Calque d'écart : son alpha vaut l'écart entre le masque et sa valeur hors masque, nul hors du contenu.
// Les fonctions de géométrie des calques s'appliquent ainsi aux masques ; setMaskFromLayer() revient au masque.
Layer maskAsLayer(const LayerMask& mask);
void setMaskFromLayer(LayerMask& mask, const Layer& diff);

// Couleur peinte sur un masque : le gris de même luminosité, opaque.
Rgba8 maskGray(Rgba8 straight);

} // namespace img

// Calque › Cache : Retirer le cache noir, Retirer le cache blanc, Supprimer la frange (règles de PhotoCraft,
// crates/engine-core/src/cmd/layer_menu_cmds.rs).
// - cache noir / blanc : les pixels à demi transparents, composés sur du noir ou du blanc, sont « décomposés »
//   (couleur droite c / a, ou (c − (1 − a)) / a), bornée à 0..1 ; l'alpha ne change pas ;
// - frange : les pixels à moins de width pixels de la transparence prennent la couleur moyenne des voisins
//   plus à l'intérieur, de proche en proche ; l'alpha ne change pas.
// Avec une sélection, le résultat est dosé par elle. Rend la zone modifiée.
#pragma once

#include "layer.h"
#include "mask.h"

namespace img {

enum class Matte { Black, White };
Rect removeMatte(Plane& layer, Matte matte, const Mask& selection);
Rect defringe(Plane& layer, int width, const Mask& selection);

} // namespace img

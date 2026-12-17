// Bloc vogk des calques de forme : l'origine d'une forme dynamique (« live shape ») de Photoshop, d'après PhotoCraft
// (photocraft-io vector_map.rs : live_from_vogk, vogk_bytes).
//
// u32 1, puis un descripteur versionné : keyDescriptorList, une liste d'origines (classe null) : keyOriginType
// (1 rectangle, 2 rectangle arrondi, 4 trait, 5 ellipse), keyOriginResolution, keyOriginShapeBBox (unitRect : Top ,
// Left, Btom, Rght en pixels), keyOriginRRectRadii (radii : topLeft, topRight, bottomRight, bottomLeft), pour un trait
// keyOriginLineStart et keyOriginLineEnd (Pnt  : Hrzn, Vrtc), keyOriginLineWeight, keyOriginLineArrowSt,
// keyOriginLineArrowEnd, keyOriginLineArrWdth, keyOriginLineArrLngth, keyOriginLineArrConc ; Trnf (transformation
// subie depuis le tracé), keyOriginBoxCorners, keyShapeInvalidated, keyOriginIndex.
#pragma once

#include "psdio.h"

#include "../liveshape.h"

#include <optional>

namespace img::psd {

// La forme dynamique d'un bloc vogk : une seule origine, valide ; un rectangle ou une ellipse déplacés ou mis à
// l'échelle sur leurs axes, un trait sans transformation. Rien sinon
std::optional<LiveShape> liveFromVogk(View data);
// Le bloc vogk d'une forme dynamique ; rien pour un triangle ou un polygone (pas d'origine de Photoshop connue ici)
std::optional<Bytes> vogkBytes(const LiveShape& s, double dpi);

} // namespace img::psd

// Outil Déplacement avec une sélection (comme Photoshop) : les pixels sélectionnés du calque se déplacent, la
// sélection les suit ; à leur place, la transparence (sur l'arrière-plan : la couleur d'arrière-plan). Alt :
// les pixels sont dupliqués et l'original reste.
#pragma once

#include "layer.h"
#include "mask.h"

#include <optional>

namespace img {

struct LiftedPixels {
    Plane rest;     // le calque (ou le masque) sans les pixels soulevés, ou intact s'ils sont dupliqués
    Plane lifted;   // les pixels soulevés, dans le repère du document
    Mask selection; // la sélection de départ
    Rect bounds;    // étendue des pixels soulevés
};

// Les pixels d'un calque dans r (repère du document), dosés par la sélection (vide : tous), à leurs valeurs exactes
// coverage : la sélection prend sa part de l'alpha, ce que clearPixels(…, true) retire (PhotoCraft #7655) ; sinon elle le multiplie.
Plane selectedPixels(const Plane& layer, const Mask& selection, Rect r, bool coverage = true);
// hole : couleur posée à la place des pixels (arrière-plan, masque, couche alpha) ; sinon ils deviennent
// transparents
LiftedPixels liftSelection(const Plane& layer, const Mask& selection, bool duplicate, std::optional<Rgba8> hole, Rect docBounds);
// Le calque : le reste, puis les pixels soulevés décalés de (dx, dy) posés par-dessus. Renvoie la zone touchée.
Rect placeLifted(Plane& out, const LiftedPixels& l, int dx, int dy);
// Les mêmes en Aperçu du motif : ce qui sort de canvas y revient par le bord opposé
Rect placeLiftedWrapped(Plane& out, const LiftedPixels& l, int dx, int dy, Rect canvas);
Mask wrapMask(const Mask& m, int dx, int dy);
// La sélection décalée (ce qui sort du document est perdu)
Mask translateMask(const Mask& m, int dx, int dy);
// Le même déplacement vers un masque d'une autre taille
Mask placeMask(const Mask& m, int dx, int dy, int w, int h);

} // namespace img

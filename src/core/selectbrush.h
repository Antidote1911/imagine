// Outil Pinceau de sélection (règles de PhotoCraft, select.brush) : un trait de forme ronde peint directement la
// sélection. La couverture est celle de la forme du pinceau (tampons tous les 10 % de la taille, qui s'accumulent),
// l'opacité est appliquée une fois au trait, puis le trait se compose sur l'ancienne sélection
// (Ajouter : ancien + o·c·(1 − ancien) ; Soustraire : ancien · (1 − o·c)). En mode Ajouter, un trait qui finit près
// de son départ sélectionne aussi ce qu'il entoure. Le résultat ne dépend pas de l'image.
#pragma once

#include "brush.h"
#include "mask.h"
#include "types.h"

#include <vector>

namespace img {

// Le trait finit-il assez près de son départ pour se fermer ? (ajustement de PhotoCraft sur les mesures :
// la moitié du rayon de la boucle plus 0,7 taille de forme, moins 6 px)
bool selectionBrushCloses(const std::vector<PointF>& points, float size);

// Trait en cours. Seules les tuiles atteintes par les nouveaux tampons sont recalculées.
// La forme pointe dans cover_, qui doit rester à la même adresse jusqu'au relâchement.
class SelectionBrushStroke {
public:
    SelectionBrushStroke(const Mask& old, int width, int height, float size, float hardness, float opacity, bool subtract);
    SelectionBrushStroke(const SelectionBrushStroke&) = delete;
    SelectionBrushStroke& operator=(const SelectionBrushStroke&) = delete;
    Rect add(PointF p, bool includeEndpoint = false);
    const Mask& preview() const { return shown_; }
    Mask finish();

private:
    void compose(Rect area, const Mask* inside = nullptr);
    Rect endpoint();
    Mask base_, shown_;
    float opacity_;
    bool subtract_, endpointAdded_ = false;
    Plane cover_;
    BrushStroke stroke_;
    std::vector<PointF> points_;
};

// Sélection après un trait le long de points, sur un document width × height
Mask selectionBrushStroke(const Mask& old, int width, int height, const std::vector<PointF>& points, float size, float hardness, float opacity,
                          bool subtract);

} // namespace img

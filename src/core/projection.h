// Rééchantillonnage d'un calque par une homographie (règles de PhotoCraft, crates/algo/src/transform.rs et
// resample.rs) : c'est le calcul commun de la transformation manuelle, des objets dynamiques et de la correction de
// perspective par recadrage.
// - Bicubique : cubique de Keys à a = −0,75 (celle de Photoshop) ; une réduction ramène d'abord la source à
//   l'échelle d'arrivée par le même filtre élargi, comme Taille de l'image.
// - Les échantillons hors de la source répètent son bord ; le contour est adouci par la part du pixel d'arrivée
//   qu'il couvre. Rien ne déborde donc du quadrilatère transformé.
#pragma once

#include "geometry.h"
#include "perspective.h"

#include <optional>

namespace img {

struct ProjectionOptions {
    std::optional<Rect> clip;   // zone d'arrivée voulue (recadrage) ; sans elle, toute l'image du contenu
    std::optional<Rect> source; // bords de la source (zone de travail d'un objet dynamique), sinon le cadre du contenu
    // Bords répétés par le filtre de réduction : un calque opaque jusqu'au bord de la zone de travail y reste opaque
    std::optional<Rect> canvas;
    bool crop = false; // la correction de perspective conserve son propre traitement des bords
    // Filtre de l'interpolation « Bicubique automatique » d'un recadrage droit : plus lisse ou plus net
    enum class Keys : uint8_t { None, Smoother, Sharper } keys = Keys::None;
};

// Image du contenu du calque par forward (coordonnées du document). Le masque n'est pas transformé.
Layer projectPixels(const Layer& source, const Homography& forward, Resample method, const ProjectionOptions& options = {});

} // namespace img

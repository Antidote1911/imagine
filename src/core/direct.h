// Recalage par intensité d'Alignement automatique des calques, pour des calques qui se superposent presque (mises au
// point ou expositions étagées, rafale) : rien ne s'y apparie par points. On cherche la pose qui rend le calque le plus
// semblable à la référence, du plus petit niveau d'une pyramide au plus grand, par la méthode de Nelder et Mead.
// Règles de PhotoCraft (crates/algo/src/direct.rs). Déterministe.
#pragma once

#include "panorama.h"

#include <array>
#include <cstdint>
#include <vector>

namespace img::pano {

// Pose d'un calque sur la référence, autour de son centre : décalages (en part de la largeur et de la hauteur),
// échelle, rotation (radians), rapport vertical sur horizontal, inclinaison, deux termes de perspective
struct Pose {
    std::array<double, 8> v{0, 0, 1, 0, 1, 0, 0, 0};
    Homography matrix(int w, int h) const;
};
struct Registration {
    Pose pose;
    double rms = 1e9;        // écart moyen, sans la différence d'exposition
    size_t overlap = 0;      // pixels couverts par les deux
    double correlation = 0;  // de -1 à 1 : 1 pour la même vue, quelle que soit l'exposition
};
Registration registerDirect(const Gray& reference, const Gray& target, Motion motion, const Pose& init);
// target amené par la pose sur un plan de même taille, avec sa couverture
Gray warpGray(const Gray& target, const Pose& pose);

} // namespace img::pano

// Calque › Arrondir les angles… : édition ponctuelle d'un tracé, hors des formes dynamiques.
#pragma once

#include "path.h"

namespace img {

// Chaque sommet non lisse devient un arc tangent aux deux segments. Rend le nombre d'angles modifiés.
size_t roundPathCorners(Path& path, double radius);

} // namespace img

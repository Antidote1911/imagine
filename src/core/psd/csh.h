// Formes personnalisées de Photoshop (.csh, version 2 ; PhotoCraft #5493). Chaque forme donne son nom, son identifiant, un
// rectangle de référence et ses enregistrements de tracé, en fractions de ce rectangle.
#pragma once

#include "../shapelibrary.h"
#include "psdio.h"

namespace img::psd {

struct CshRead {
    std::vector<ShapePreset> shapes; // dans le carré de 100 × 100 des formes prédéfinies, proportions gardées
    std::string error;               // rien n'est rendu si une forme est illisible
};
CshRead readCsh(View data);

} // namespace img::psd

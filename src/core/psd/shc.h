// Contours de Photoshop (.shc), courbes des effets de calque. Chaque entrée donne sa version, son nom, puis la version de la
// courbe, ses points (sortie avant entrée, 0 à 255), en version 2 le caractère lisse de chacun, et la plage d'entrée.
#pragma once

#include "../effects.h"
#include "psdio.h"

namespace img::psd {

struct ShcRead {
    std::vector<FxContour> contours;
    std::string error; // rien n'est rendu si un contour est illisible
};
ShcRead readShc(View data);
Bytes writeShc(const std::vector<FxContour>& contours); // 256 points au plus par contour

} // namespace img::psd

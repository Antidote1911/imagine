// Galerie de filtres › Artistiques › Découpage. La fenêtre sRGB complète est traitée
// d'un seul tenant pour conserver les zones et leurs contours communs.
#pragma once

#include <array>
#include <vector>

namespace img::gallery {

void cutout(std::vector<std::array<float, 3>>& pixels, int width, int height, int levels, float simplicity, float fidelity);

} // namespace img::gallery

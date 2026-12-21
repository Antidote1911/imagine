// Contour de la pointe et contraste du pointeur de peinture (PhotoCraft, outline.rs et brush_cursor.rs).
#pragma once

#include "magnetic.h"

#include <vector>

namespace img {

struct BrushTip;
class Pyramid;

// Contours fermés à 50 % de couverture, centrés sur la pointe, en unités du rayon.
std::vector<std::vector<Point2>> sampledTipOutline(const BrushTip& tip);

// Lit uniquement les tuiles d'affichage déjà préparées. Le gris du damier est donné de 0 à 255.
bool darkBrushCursor(const Pyramid& view, int x, int y, double zoom, double checkerGray);

} // namespace img

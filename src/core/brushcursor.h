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

// Rayon de l'anneau d'une pointe ronde, en pixels du document. Droite : largeurs mesurées, un peu en dedans du bord nominal,
// avec une part de plus pour les grandes pointes (PhotoCraft #16831, #25362). Ovale ou tournée : contour à 50 % de couverture.
double brushRingRadius(double size, double hardness, bool upright);

} // namespace img

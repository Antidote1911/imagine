// Lasso et contour progressif sur une fenêtre, sans arrondi intermédiaire à 8 bits.
#pragma once

#include "mask.h"

namespace img {

std::vector<float> polygonCoverage(Rect window, const std::vector<PointF>& points, bool antialias);
int featherSelectionReach(float radius);
void featherCoverage(std::vector<float>& coverage, Rect window, float radius);

} // namespace img

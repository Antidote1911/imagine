// Contour des formes. Les longueurs et le décalage sont exprimés en multiples de l’épaisseur.
#pragma once

#include "core/stroke.h"

class QWidget;

int strokeDashIndex(const img::ShapeStroke& stroke);
bool editStrokeDashes(QWidget* parent, std::vector<float>& dashes, float& offset, img::LineCap cap);

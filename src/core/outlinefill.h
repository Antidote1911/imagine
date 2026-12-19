// Remplissage de contour (PhotoCraft #22322). Le contour est indépendant de la sélection du document.
#pragma once

#include "fill.h"

namespace img {

class Document;

struct OutlineFillOptions {
    enum class Style { Fill, Stroke, FillStroke };
    Style style = Style::Fill;
    int width = 3;
    int location = 1; // intérieur, centre, extérieur
    float feather = 0;
    bool antialias = true, average = false, allLayers = false;
    FillOptions paint;
};

struct OutlineResult {
    Rect changed;
    enum Error { None, TooLarge, NoSample } error = None;
};

// La cible peut être un calque encore vide, à insérer seulement si l'opération a peint.
// La moyenne se lit dans le document d'origine, avant toute modification.
OutlineResult outlineFill(Plane& target, const Document& doc, const std::vector<PointF>& points, Rgba8 foreground,
                          Rgba8 background, const OutlineFillOptions& options);

} // namespace img

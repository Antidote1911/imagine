// Remplissages d'un calque : couleur unie, effacement, pot de peinture, dégradé ; extraction de pixels pour
// le presse-papiers. Tous respectent la sélection (masque vide = pas de sélection) et la position du calque.
#pragma once

#include "layer.h"
#include "mask.h"

#include <functional>
#include <vector>

namespace img {

// Remplit le rectangle r du document « par-dessous » : chaque pixel est posé sur la couleur (opaque). Sert
// au calque Arrière-plan, qui n'a pas de transparence.
void fillBehind(Plane& plane, Rect r, Rgba8 color);

struct FillOptions {
    float opacity = 1;
    BlendMode mode = BlendMode::Normal;
    bool preserveTransparency = false; // « Conserver les zones transparentes »
};

// Source d'un remplissage : écrit n pixels RGBA prémultipliés de la ligne y, à partir de l'abscisse x (document).
using RowSource = std::function<void(int y, int x, int n, uint8_t* premultiplied)>;

// Fusionne la source dans le calque sur la zone area du document. Renvoie le rectangle modifié.
Rect paintRows(Plane& layer, Rect area, const Mask& selection, const FillOptions& options, const RowSource& source);

// color : alpha droit (non prémultiplié).
Rect fillColor(Plane& layer, Rect area, Rgba8 color, const Mask& selection, const FillOptions& options);

// Efface les pixels du calque dans la sélection (« Effacer »).
Rect clearPixels(Plane& layer, Rect area, const Mask& selection);

// Région du pot de peinture dans une image RGBA prémultipliée de w × h : les pixels dont la couleur est à
// moins de tolerance (0 à 255, plus grand écart d'une composante) de celle du point de départ ; contiguous :
// seulement ceux qui touchent le point de départ ; antialias : le bord de la région est adouci.
Mask floodRegion(const uint8_t* rgba, int w, int h, std::ptrdiff_t stride, int seedX, int seedY, int tolerance, bool contiguous, bool antialias);

enum class GradientType : uint8_t { Linear, Radial, Angle, Reflected, Diamond };

struct GradientOptions {
    GradientType type = GradientType::Linear;
    Rgba8 from, to; // alpha droit
    bool reverse = false;
    bool dither = true; // « Simuler » : un peu de bruit contre les bandes
    FillOptions fill;
};

// Position dans le dégradé (0 à 1) du point (x, y) pour un tracé de p0 à p1.
float gradientPosition(GradientType type, PointF p0, PointF p1, float x, float y);
Rect fillGradient(Plane& layer, Rect area, PointF p0, PointF p1, const GradientOptions& options, const Mask& selection);

// Multiplie les pixels (RGBA prémultiplié, rectangle r du document) par la sélection.
void maskPixels(uint8_t* rgba, Rect r, std::ptrdiff_t stride, const Mask& selection);

} // namespace img

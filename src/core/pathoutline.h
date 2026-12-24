#pragma once

#include "path.h"

namespace img {

// Détermine le remplissage d'après les nombres d'enroulements des sous-tracés,
// dans l'ordre des opérations du document.
inline bool pathInterior(const Path& path, const std::vector<int>& winding)
{
    bool inside = false;
    for (size_t i = 0; i < winding.size();) {
        const PathOp op = i == 0 ? PathOp::Combine : path.subpaths[i].op;
        int w = winding[i];
        while (++i < winding.size() && path.subpaths[i].op == PathOp::Join) w += winding[i];
        const bool v = path.rule == FillRule::NonZero ? w != 0 : (w & 1) != 0;
        switch (op) {
        case PathOp::Join:
        case PathOp::Combine: inside = inside || v; break;
        case PathOp::Subtract: inside = inside && !v; break;
        case PathOp::Intersect: inside = inside && v; break;
        case PathOp::Exclude: inside = inside != v; break;
        }
    }
    return inside;
}

// Frontières du remplissage d'un tracé composé fermé. Un résultat vide est
// distinct d'un calcul hors limites, pour lequel l'appelant garde son rendu usuel.
std::optional<Path> pathOutline(const Path& path, bool forStroke);

// Fusion exacte des composants, courbes comprises (pathcurves.cpp) : les morceaux gardés sont ceux du tracé, et ses points
// restent hors des intersections. Rien si le découpage n'est pas sûr, si un sous-tracé est ouvert ou au-delà de 20 000 segments.
std::optional<Path> cutCurves(const Path& path);

// Le contour et le masque d'un calque utilisent la même grille de couverture.
// Les polygones du contour sont orientés dans le même sens et se réunissent.
std::vector<PathPoint> flattenMask8(const Subpath& sub);
std::vector<float> strokePolygons(const std::vector<std::vector<PathPoint>>& polys, Rect r, bool eightBit);

} // namespace img

// Outil Sélection rapide, porté de PhotoCraft (qui l'a mesuré sur Photoshop) : la trace de la forme est
// sélectionnée, puis la sélection s'étend jusqu'aux bords de l'image par une coupe minimale où chaque pixel
// ajouté coûte un peu ; un clic ne prend un objet entier que s'il est assez petit pour la taille de la forme.
#pragma once

#include "mask.h"
#include "types.h"

#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace img {

// Pixels lus pour la coupe : couleur droite (0 à 1) et alpha, sur un rectangle du document
using QuickSampler = std::function<void(Rect r, std::vector<std::array<float, 4>>& out)>;

struct QuickRegion {
    Rect bounds;               // rectangle du document couvert par coverage
    std::vector<uint8_t> coverage; // 0 à 255, bounds.w × bounds.h
};

// layerAlpha fait de la transparence un bord (pixels du calque RVB 8 bits). Sur l'image fusionnée
// et aux autres profondeurs, le fond est le gris moyen de PhotoCraft.
// Trace points (pixels du document), forme de diamètre size, document de width × height : la zone à ajouter à la
// sélection (ou à en retirer), vide si la trace manque le document
std::optional<QuickRegion> quickSelect(const QuickSampler& sampler, int width, int height, const std::vector<std::pair<float, float>>& points,
                                       float size, bool layerAlpha = true);

// Sélection d'objet sans « Contour net » : l'objet trouvé avec un bord adouci (un pixel de plus à gauche et en haut, deux à
// droite et en bas), plus large sur les bords en pente. Au bord du document, l'objet reste plein (PhotoCraft).
QuickRegion softenObjectEdge(const QuickRegion& region, int width, int height);

// Distance euclidienne de chaque pixel au pixel vrai le plus proche (transformée exacte)
std::vector<float> distanceTransform(const std::vector<bool>& seeds, int w, int h);

} // namespace img

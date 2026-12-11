// Motifs : les motifs intégrés (générés, repris de PhotoCraft), « Utiliser comme motif » et le remplissage par un
// motif répété depuis l'origine du document, comme dans Photoshop.
#pragma once

#include "fill.h"

#include <string>
#include <vector>

namespace img {

struct Pattern {
    std::string name;
    int width = 0, height = 0;
    std::vector<uint8_t> rgba; // prémultiplié, width × height
    Rgba8 at(int x, int y) const; // répété à l'infini
    bool valid() const { return width > 0 && height > 0 && rgba.size() == static_cast<size_t>(width) * height * 4; }
};

struct PatternGroup {
    std::string name;
    std::vector<Pattern> items;
};

// Groupes de PhotoCraft : Géométriques (Damier, Lignes diagonales, Points, Grille), Textures (Briques, Tissage,
// Grain de papier)
std::vector<PatternGroup> builtinPatterns();

// Remplit area avec le motif répété depuis (0, 0) du document ; gray : en niveaux de gris (masque de fusion)
Rect fillPattern(Plane& layer, Rect area, const Pattern& pattern, const Mask& selection, const FillOptions& options, bool gray = false);

} // namespace img

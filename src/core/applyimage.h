// Image › Appliquer une image (règle de PhotoCraft, crates/engine-core/src/cmd/channel_cmds/calc.rs) : une
// source (couleurs droites, 0 à 1, de la taille du document) fondue sur le calque, comme un coup de pinceau :
// là où le calque est transparent la source apparaît telle quelle et l'alpha croît par superposition ; avec
// « Conserver la transparence », l'alpha du calque reste. Ajout et Soustraction : (cible ± source) / échelle
// + décalage.
#pragma once

#include "blend.h"
#include "layer.h"
#include "mask.h"

#include <array>
#include <vector>

namespace img {

struct ApplyBlend {
    enum class Kind { Mode, Add, Subtract };
    Kind kind = Kind::Mode;
    BlendMode mode = BlendMode::Multiply; // mode par défaut de Photoshop
    float scale = 1;                      // 1 à 2
    float offset = 0;                     // -255 à 255
};

// Couleurs (0 à 1) de la cible base et de la source top mêlées par b
std::array<float, 3> applyBlend(const ApplyBlend& b, const std::array<float, 3>& base, const std::array<float, 3>& top);

// source : width × height pixels (le document), ligne par ligne. Rend la zone modifiée.
Rect applyImage(Plane& layer, const Rect& area, const Mask& selection, const std::vector<std::array<float, 3>>& source, int width,
                const ApplyBlend& b, float opacity, bool preserveTransparency);

// Couche « Gris » d'une couleur sRGB (0 à 1) : luminance Y (sRGB adapté D50, comme le profil Gris gamma 2,2 de
// Photoshop et la conversion de PhotoCraft) encodée en gamma 2,2
float grayOf(const std::array<float, 3>& rgb);

// Image › Opérations : source 1 fondue sur la source 2 (deux couches grises de même taille), avec l'opacité ;
// rend la couche résultat (0 à 1)
std::vector<float> calculations(const std::vector<float>& source1, const std::vector<float>& source2, const ApplyBlend& b, float opacity);

} // namespace img

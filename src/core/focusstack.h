// Empilement d'images d'Alignement et fusion automatiques : netteté étendue à partir de mises au point étagées. Règles
// de PhotoCraft (crates/algo/src/pyramid.rs), d'après Adelson et al., « Pyramid methods in image processing » (1984), et
// Wang et Chang, « A Multi-focus Image Fusion Method Based on Laplacian Pyramid » (2011).
#pragma once

#include <cstdint>
#include <vector>

namespace img {

// Poids (0 ou 1) de chaque image : au pixel, la plus nette l'emporte (laplacien de la luminance, lissé). luma et alpha :
// un plan w × h par image.
std::vector<std::vector<float>> stackWeights(int w, int h, const std::vector<std::vector<float>>& luma, const std::vector<std::vector<float>>& alpha);

// Image fusionnée (w × h × ch, de 0 à 1) : à chaque échelle d'une pyramide laplacienne, l'image qui a le plus d'énergie
// locale ; les niveaux plus grossiers que le guide suivent celles qu'il a trouvées nettes, ce qui évite les halos
// autour des objets clairs.
std::vector<float> fuseStack(int w, int h, int ch, const std::vector<std::vector<float>>& images, const std::vector<std::vector<float>>& luma,
                             const std::vector<std::vector<float>>& alpha);

} // namespace img

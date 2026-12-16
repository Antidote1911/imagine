// Statistiques d'une pile d'images (Fichier › Scripts › Statistiques, modes d'empilement) : pour chaque pixel et
// chaque couche, une statistique sur les images de la pile. Règles de PhotoCraft (crates/algo/src/stack.rs) :
// seuls les échantillons visibles comptent, le résultat est opaque là où l'un d'eux l'est ; variance, écart type,
// asymétrie et aplatissement d'échantillon (diviseur N − 1) et entropie de Shannon des valeurs 8 bits (en bits),
// bornés à 0..1 puis codés par la courbe sRGB.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace img {

enum class StackStat : uint8_t { Entropy, Kurtosis, Maximum, Mean, Median, Minimum, Range, Skewness, StandardDeviation, Summation, Variance };

// frames : images RVBA prémultipliées de pixels × 4 octets chacune ; résultat RVBA prémultiplié, mêmes dimensions
std::vector<uint8_t> stackCombine(const std::vector<std::vector<uint8_t>>& frames, size_t pixels, StackStat stat);
// La même chose sur des images flottantes, couleurs droites. real : document 32 bits, dont les statistiques ne sont ni bornées
// ni codées (variance et écart type de la population, asymétrie et aplatissement ramenés à 0..1, entropie sur log2 N)
std::vector<float> stackCombine(const std::vector<std::vector<float>>& frames, size_t pixels, StackStat stat, bool real);
// La statistique d'un échantillon (valeurs 0..1), sans bornage
float stackValue(std::vector<float>& values, StackStat stat, bool real = false);

} // namespace img

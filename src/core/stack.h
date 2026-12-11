// Statistiques d'une pile d'images (Fichier › Scripts › Statistiques, modes d'empilement) : pour chaque pixel et
// chaque couche, une statistique sur les images de la pile. Règles de PhotoCraft (crates/algo/src/stack.rs) :
// seuls les échantillons visibles comptent, le résultat est opaque là où l'un d'eux l'est ; moments de population ;
// asymétrie ramenée de −2..2 à 0..1, aplatissement de 0..10 à 0..1 ; entropie de Shannon des valeurs 8 bits
// rapportée à log2(N).
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace img {

enum class StackStat : uint8_t { Entropy, Kurtosis, Maximum, Mean, Median, Minimum, Range, Skewness, StandardDeviation, Summation, Variance };

// frames : images RVBA prémultipliées de pixels × 4 octets chacune ; résultat RVBA prémultiplié, mêmes dimensions
std::vector<uint8_t> stackCombine(const std::vector<std::vector<uint8_t>>& frames, size_t pixels, StackStat stat);
// La statistique d'un échantillon (valeurs 0..1), sans bornage
float stackValue(std::vector<float>& values, StackStat stat);

} // namespace img

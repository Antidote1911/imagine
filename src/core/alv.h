// Paramètres de Niveaux Photoshop. La première entrée est la composite, les quatre
// suivantes sont les couches du document. Le fichier ne précise pas le mode de couleur.
#pragma once

#include "adjust.h"

#include <span>

namespace img {

using LevelRecords = std::array<LevelsChannel, 5>;
constexpr size_t kMaxAlvBytes = 2 + 62 * 10 + 8;
std::optional<LevelRecords> readAlv(std::span<const uint8_t> bytes);
std::vector<uint8_t> writeAlv(const LevelRecords& levels);

} // namespace img

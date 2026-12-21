// Paramètres Photoshop autonomes du Mélangeur de couches et d'Exposition.
#pragma once

#include "adjust.h"

#include <span>

namespace img {

// Le format CHA a quatre emplacements d'encre même dans un document à trois composantes.
constexpr size_t kChaBytes = 44, kEapBytes = 14;
std::optional<Adjustment> readCha(std::span<const uint8_t> bytes, Adjustment::ToneSpace space);
std::vector<uint8_t> writeCha(const Adjustment& adjustment);
std::optional<Adjustment> readEap(std::span<const uint8_t> bytes);
std::vector<uint8_t> writeEap(const Adjustment& adjustment);

} // namespace img

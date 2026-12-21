// Paramètres Photoshop autonomes de réglage des couleurs.
#pragma once

#include "adjust.h"

#include <span>

namespace img {

// Le format CHA a quatre emplacements d'encre même dans un document à trois composantes.
constexpr size_t kChaBytes = 44, kEapBytes = 14, kAsvBytes = 84;
constexpr size_t kAhuBytes = 100, kMaxAhuBytes = 192;
constexpr size_t kMaxBlwBytes = 64 * 1024;
std::optional<Adjustment> readCha(std::span<const uint8_t> bytes, Adjustment::ToneSpace space);
std::vector<uint8_t> writeCha(const Adjustment& adjustment);
std::optional<Adjustment> readEap(std::span<const uint8_t> bytes);
std::vector<uint8_t> writeEap(const Adjustment& adjustment);
std::optional<Adjustment> readAsv(std::span<const uint8_t> bytes);
std::vector<uint8_t> writeAsv(const Adjustment& adjustment);
std::optional<Adjustment> readAhu(std::span<const uint8_t> bytes);
std::vector<uint8_t> writeAhu(const Adjustment& adjustment);
std::optional<Adjustment> readBlw(std::span<const uint8_t> bytes);
std::vector<uint8_t> writeBlw(const Adjustment& adjustment);

} // namespace img

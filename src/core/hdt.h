// Paramètres de Virage HDR (.hdt). Les couples exposition/gamma des méthodes
// Adaptation locale et Exposition et gamma sont indépendants dans le fichier.
#pragma once

#include "adjust.h"

#include <span>

namespace img {

struct HdrPreset {
    HdrToning tone;
    float globalExposure = 0, globalGamma = 1;
    uint8_t reserved = 0;
};

constexpr int kMaxHdtBytes = 64 * 1024;
std::optional<HdrPreset> readHdt(std::span<const uint8_t> bytes);
std::vector<uint8_t> writeHdt(const HdrPreset& preset);

} // namespace img

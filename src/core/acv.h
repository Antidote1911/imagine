// Courbes Photoshop par points. Les coordonnées du fichier sont des octets
// écrits sur 16 bits, dans l'ordre sortie puis entrée.
#pragma once

#include "adjust.h"

#include <span>

namespace img {

using CurveRecords = std::array<CurvePoints, 5>;
constexpr size_t kMaxAcvBytes = 8192;
std::optional<CurveRecords> readAcv(std::span<const uint8_t> bytes);
std::vector<uint8_t> writeAcv(const CurveRecords& curves);

} // namespace img

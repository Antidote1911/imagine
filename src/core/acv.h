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

enum class AmpTarget { Single, Rgb, Cmyk, Lab };
constexpr size_t kMaxAmpBytes = 62 * 256;
std::optional<CurveRecords> readAmp(std::span<const uint8_t> bytes, AmpTarget target);
std::vector<uint8_t> writeAmp(const CurveRecords& curves, AmpTarget target);

} // namespace img

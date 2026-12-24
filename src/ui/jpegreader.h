// Grands JPEG, progressifs compris, lus directement dans les tuiles.
#pragma once

#include "core/document.h"

#include <QByteArray>

namespace imageio {
enum class JpegRead { UseQt, Read, TooLarge, Invalid };
// Mémoire encore disponible pour les tuiles et la bande de travail, en octets.
JpegRead readJpegBands(const QByteArray& data, img::Document& doc, const std::string& background, const img::IccProfilePtr& profile, uint64_t budget);
uint64_t availableMemory(); // 0 si inconnue
} // namespace imageio

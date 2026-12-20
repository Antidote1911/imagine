#pragma once
#include "imagefile.h"
#include "exif.h"

namespace img
{
// Image principale d'un conteneur HEIF (HEVC ou AV1), transformations du conteneur déjà appliquées.
bool isHeif(std::span<const uint8_t> data);
bool decodeHeif(std::span<const uint8_t> data, FlatImage& out, std::string& error);
CameraInfo heifCameraInfo(std::span<const uint8_t> data);
} // namespace img

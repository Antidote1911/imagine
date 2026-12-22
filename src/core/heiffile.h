#pragma once
#include "imagefile.h"
#include "exif.h"

namespace img
{
// Image principale d'un conteneur HEIF (HEVC ou AV1), transformations du conteneur déjà appliquées.
bool isHeif(std::span<const uint8_t> data);
bool decodeHeif(std::span<const uint8_t> data, FlatImage& out, std::string& error);
bool canEncodeAvif();
// RVB ou gris sGray avec alpha droit. Profil de sortie RVB. Les images 16 bits sont écrites sur 10 bits.
std::vector<uint8_t> encodeAvif(const FlatImage& image, int quality, std::string& error);
// Le bloc TIFF des données EXIF ; vide sans elles
std::vector<uint8_t> heifExif(std::span<const uint8_t> data);
CameraInfo heifCameraInfo(std::span<const uint8_t> data);
} // namespace img

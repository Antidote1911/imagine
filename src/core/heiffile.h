#pragma once
#include "imagefile.h"
#include "exif.h"

namespace img
{
// Image principale d'un conteneur HEIF (HEVC ou AV1), transformations du conteneur déjà appliquées.
bool isHeif(std::span<const uint8_t> data);
bool decodeHeif(std::span<const uint8_t> data, FlatImage& out, std::string& error);
// Une image en grille est décodée et donnée par rangées de tuiles, les mêmes pixels ; une autre, d'un bloc rendu bande par bande. begin peut revenir une
// seconde fois : tout reprend alors du haut
bool decodeHeif(std::span<const uint8_t> data, const FlatSink& to, std::string& error);
bool canEncodeAvif();
// RVB ou gris sGray avec alpha droit. Profil de sortie RVB. Les images 16 bits sont écrites sur 10 bits.
std::vector<uint8_t> encodeAvif(const FlatImage& image, int quality, std::string& error);
std::vector<uint8_t> encodeAvifBands(const FlatBands& image, int quality, std::string& error); // l'image va par bandes à celle que libheif encode
// Le bloc TIFF des données EXIF ; vide sans elles
std::vector<uint8_t> heifExif(std::span<const uint8_t> data);
// Le paquet XMP ; vide sans lui
std::string heifXmp(std::span<const uint8_t> data);
CameraInfo heifCameraInfo(std::span<const uint8_t> data);
} // namespace img

#pragma once

#include "imagefile.h"

namespace img {

// Images fixes JPEG XL, flux nu ou conteneur. Gris et RVB, alpha droit, profil des pixels décodés.
bool isJxl(std::span<const uint8_t> data);
// Le contenu d'une boîte compressée (« brob ») de ce type, « xml  » ou « Exif » ; vide : aucune, ou illisible
std::vector<uint8_t> jxlPackedBox(std::span<const uint8_t> data, const char* type);
bool decodeJxl(std::span<const uint8_t> data, FlatImage& out, std::string& error);
bool decodeJxl(std::span<const uint8_t> data, const FlatSink& to, std::string& error); // par bandes, les mêmes pixels
// Une qualité de 100 conserve exactement les échantillons, y compris les couleurs sous l'alpha.
std::vector<uint8_t> encodeJxl(const FlatImage& image, int quality, std::string& error);
std::vector<uint8_t> encodeJxlBands(const FlatBands& image, int quality, std::string& error); // sans jamais avoir l'image entière, depuis libjxl 0.10

} // namespace img

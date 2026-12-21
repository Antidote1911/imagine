#pragma once

#include "imagefile.h"

namespace img {

// JPEG 2000 à plat. Le conteneur JP2 indique la couleur et l'alpha, le flux J2K nu ne les décrit pas.
bool isJp2(std::span<const uint8_t> data);
bool decodeJp2(std::span<const uint8_t> data, FlatImage& out, std::string& error);
std::vector<uint8_t> encodeJp2(const FlatImage& image, int quality, std::string& error);

} // namespace img

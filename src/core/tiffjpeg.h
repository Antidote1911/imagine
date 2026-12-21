#pragma once

#include <cstdint>
#include <span>

namespace img {

// Une bande ou tuile JPEG de TIFF (compression 7). Les tables peuvent venir de l'étiquette 347.
bool decodeTiffJpeg(std::span<const uint8_t> data, std::span<const uint8_t> tables, int width, int height,
                    int channels, bool ycbcr, std::span<uint8_t> pixels);

} // namespace img

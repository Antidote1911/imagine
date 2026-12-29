#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace img {

struct RasterImage;

// Une image DICOM JPEG de base, répartie au besoin sur plusieurs fragments.
bool decodeDicomJpeg(std::span<const uint8_t> data, int width, int height, int channels, bool ycbcr,
                     RasterImage& frame);

// Une bande ou tuile JPEG de TIFF (compression 7). Les tables peuvent venir de l'étiquette 347.
bool decodeTiffJpeg(std::span<const uint8_t> data, std::span<const uint8_t> tables, int width, int height,
                    int channels, bool ycbcr, std::span<uint8_t> pixels);
std::vector<uint8_t> encodeTiffJpeg(std::span<const uint8_t> pixels, int width, int height,
                                    int channels, int quality);

// Un JPEG en couleurs, réduit de 2, 4 ou 8 fois tant que son grand côté garde longSide pixels : trois
// octets par pixel, et son profil. Faux s'il n'est pas lisible ou pas en couleurs (grey : ou en niveaux de gris)
struct SmallJpeg {
    int width = 0, height = 0;
    std::vector<uint8_t> rgb, icc;
    bool grey = false;
};
bool decodeSmallJpeg(std::span<const uint8_t> data, int longSide, SmallJpeg& out, bool grey = false);

} // namespace img

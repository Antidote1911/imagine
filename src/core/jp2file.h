#pragma once

#include "imagefile.h"

namespace img {

struct RasterImage;

// Le conteneur DICOM décrit la taille et la précision de chaque flux J2K nu.
struct DicomJ2k {
    uint32_t width, height, channels;
    unsigned bits, stored;
    bool isSigned, inverted;
};
bool decodeDicomJ2k(std::span<const uint8_t> data, const DicomJ2k& format, RasterImage& out, std::string& error);

// JPEG 2000 à plat. Le conteneur JP2 indique la couleur et l'alpha, le flux J2K nu ne les décrit pas.
bool isJp2(std::span<const uint8_t> data);
bool decodeJp2(std::span<const uint8_t> data, FlatImage& out, std::string& error);
// Par bandes. free : les octets libres, 0 pour les mesurer ; une grande tuile unique s'y décode d'un coup quand ils suffisent
bool decodeJp2(std::span<const uint8_t> data, const FlatSink& to, std::string& error, uint64_t free = 0);
// free : les octets libres, 0 pour les mesurer. Une seule tuile, comme toujours ; en tuiles de 2 048 quand la moitié n'y suffit pas
std::vector<uint8_t> encodeJp2(const FlatImage& image, int quality, std::string& error);
std::vector<uint8_t> encodeJp2Bands(const FlatBands& image, int quality, std::string& error, uint64_t free = 0);

} // namespace img

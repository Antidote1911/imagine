// Lecture des données EXIF utiles aux corrections d'objectif : focale et focale équivalente 24 × 36, dans un
// fichier JPEG (segment APP1 « Exif ») ou TIFF.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace img {

struct CameraInfo {
    double focal = 0;   // FocalLength (mm), 0 : absente
    double focal35 = 0; // FocalLengthIn35mmFilm (mm), 0 : absente
    std::string make, model;
    // La focale équivalente 24 × 36 si elle est connue, sinon la focale réelle, sinon 0 (règle de PhotoCraft)
    double bestFocal() const { return focal35 > 0 ? focal35 : focal; }
};

CameraInfo readCameraInfo(const uint8_t* data, size_t size);
inline CameraInfo readCameraInfo(const std::vector<uint8_t>& file) { return readCameraInfo(file.data(), file.size()); }

} // namespace img

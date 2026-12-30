// Lecture des données EXIF utiles aux corrections d'objectif : focale et focale équivalente 24 × 36, dans un
// fichier JPEG (segment APP1 « Exif ») ou TIFF.
#pragma once

#include <cstddef>
#include <cstdint>
#include <algorithm>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace img {

struct CameraInfo {
    double focal = 0;   // FocalLength (mm), 0 : absente
    double focal35 = 0; // FocalLengthIn35mmFilm (mm), 0 : absente
    double exposureTime = 0, fNumber = 0, iso = 0; // ExposureTime (s), FNumber, ISOSpeedRatings ; 0 : absents
    std::string make, model, lensMake, lensModel;
    double subjectDistance = 0; // distance du sujet en mètres, 0 si inconnue
    int orientation = 1; // orientation EXIF du premier répertoire
    // Fusion HDR Pro : t × ISO/100 / N² (N = 1, ISO 100 s'ils manquent) ; 0 sans durée d'exposition (PhotoCraft)
    double exposureFactor() const
    {
        if (exposureTime <= 0) return 0;
        const double n = fNumber > 0 ? std::max(fNumber, 0.1) : 1;
        return exposureTime * (iso > 0 ? iso : 100) / 100 / (n * n);
    }
    // La focale équivalente 24 × 36 si elle est connue, sinon la focale réelle, sinon 0 (règle de PhotoCraft)
    double bestFocal() const { return focal35 > 0 ? focal35 : focal; }
};

// La densité dite par des métadonnées, en pixels par pouce ; 0 : non dite. Elle ne vaut qu'avec ses deux sens, chacun entre 0
// et un million (PhotoCraft)
struct Density {
    double x = 0, y = 0;
    explicit operator bool() const { return x > 0; }
};
Density checkedDensity(double x, double y);
// Un bloc TIFF, avec ou sans l'en-tête « Exif\0\0 » : XResolution, YResolution et ResolutionUnit de son premier répertoire
Density exifDensity(std::span<const uint8_t> exif);
// Le plus petit bloc EXIF qui dit cette densité, pour un format qui n'a pas d'autre champ
std::vector<uint8_t> densityExif(double ppi);
// Le bloc EXIF d'une photo, tel qu'il s'écrit dans un autre fichier (PhotoCraft #7436) : image droite, à cette résolution et à
// cette taille, sans la vignette d'origine, qui montrerait l'image d'avant les retouches. addDensity : ajoute la résolution
// absente, pour un format qui n'a pas d'autre champ. Vide si le bloc est illisible
std::vector<uint8_t> exportExif(std::span<const uint8_t> exif, double ppi, int width, int height, bool addDensity = false);

// Le bloc EXIF en morceaux : ce qu'un TIFF en garde dans ses propres répertoires (PhotoCraft #4876)
struct ExifField {
    uint16_t tag = 0, type = 0;
    uint32_t count = 0;
    std::vector<uint8_t> value; // dans l'ordre d'octets du bloc
};
struct ExifFields {
    bool little = true;
    std::vector<ExifField> main; // appareil, logiciel, date, auteur… : le reste du premier répertoire décrit l'image
    std::vector<ExifField> photo, gps;
};
// D'un bloc EXIF ou d'un fichier de forme TIFF (TIFF classique, BigTIFF, RAW) ; vide sans répertoire EXIF ni GPS
// alone : le premier répertoire est à lui seul celui des prises de vue (34665), du lieu (34853) ou de l'appareil (0), comme dans un CR3
ExifFields exifFields(std::span<const uint8_t> tiff, std::optional<uint16_t> alone = {});
// ColorSpace vaut 1 (sRVB), ce qu'écrivent les appareils photo
bool exifSaysSrgb(std::span<const uint8_t> exif);
std::vector<uint8_t> exifBlock(const ExifFields& fields);
// Les données de prise de vue d'un RAW qui n'a pas la forme d'un TIFF : RW2 et ORF, dont seul l'en-tête diffère, RAF, qui les tient
// de son JPEG, CR3, qui les range dans des boîtes. Vide pour tout autre fichier (PhotoCraft #7791 pour RW2)
std::vector<uint8_t> rawExif(std::span<const uint8_t> file);
// Une valeur de ce type, dans l'autre ordre d'octets
void swapExifValue(uint16_t type, std::vector<uint8_t>& value);

CameraInfo readCameraInfo(const uint8_t* data, size_t size);
inline CameraInfo readCameraInfo(const std::vector<uint8_t>& file) { return readCameraInfo(file.data(), file.size()); }

} // namespace img

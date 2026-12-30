// Fichier › Informations, page « Données GPS » (PhotoCraft #13834) : position de l'appareil et du sujet, lues dans le
// répertoire GPS du bloc EXIF, complétées ligne par ligne par les propriétés exif:GPS* du paquet XMP.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace img {

// Position, Altitude, Direction de l'image, Destination, Relèvement, Distance, Horodatage (GMT), Déplacement du
// récepteur, Méthode de traitement, Système géodésique, Informations sur la zone, Correction différentielle, Version des
// balises. Une valeur absente ou qui ne convient pas à sa balise laisse sa ligne vide.
using GpsRows = std::array<std::string, 13>;

// exif : un bloc TIFF, avec ou sans l'en-tête « Exif\0\0 » ; xmp : un paquet XMP. L'un comme l'autre peut être vide.
GpsRows readGps(std::span<const uint8_t> exif, const std::string& xmp);

// Page « Données de l'appareil photo » : Marque, Modèle, Propriétaire, Objectif ; Focale, Exposition, Taille de l'image,
// Orientation, Résolution, Flash ; puis Date de prise de vue, Ouverture, Sensibilité ISO, Focale (35 mm), que PhotoCraft
// n'ajoute que si le fichier les a. EXIF d'abord, puis les propriétés tiff:, exif:, exifEX: et aux: du paquet XMP.
using CameraRows = std::array<std::string, 14>;
CameraRows readCamera(std::span<const uint8_t> exif, const std::string& xmp);

// Les blocs d'un fichier JPEG, PNG, WebP, TIFF ou RAW
struct MetadataBlocks {
    std::span<const uint8_t> exif;
    std::string xmp;
    std::vector<uint8_t> unpacked = {}; // ce qu'exif lit quand le fichier l'a compressé : l'ensemble se déplace, il ne se copie pas
};
MetadataBlocks metadataBlocks(std::span<const uint8_t> file);

} // namespace img

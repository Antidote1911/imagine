// GIMP XCF (.xcf, .xcf.gz, .xcfgz), en lecture seule (PhotoCraft crates/io/src/xcf.rs et craft-xcf). Disposition de la
// spécification publique (versions 0 à 26) : un en-tête, les propriétés de l'image, puis des pointeurs vers les calques,
// les couches et les tracés ; les pixels de chaque élément sont rangés en tuiles de 64 × 64, brutes, RLE ou zlib.
// Lecture : images RVB, niveaux de gris et indexées (ouvertes en RVB) ; entiers 8, 16 et 32 bits (ouverts en 16 bits),
// flottants 16, 32 et 64 bits (ouverts en 32 bits) ; calques, groupes (arbre des chemins d'éléments, passe-transmission,
// repliés), masques de calque, modes de GIMP, opacité, visibilité, verrous, couleurs d'étiquette, masques d'écrêtage
// (parasite gimphoto-clipped), couches alpha, sélection, repères, résolution, profil ICC et commentaire. Les calques de
// texte, vectoriels et liés s'ouvrent en pixels ; la sélection flottante, les effets et les tracés sont signalés.
#pragma once

#include "document.h"

#include <cstdint>
#include <string>
#include <vector>

namespace img {

bool isXcf(const std::vector<uint8_t>& bytes); // par la signature « gimp xcf »
// Un flux gzip nommé « .xcf.gz » ou « .xcfgz » (GIMP écrit et lit des XCF compressés)
bool isGzippedXcf(const std::string& name, const std::vector<uint8_t>& bytes);
// Décompresse un XCF gzip, au plus 1 Gio ; faux et error si le flux est abîmé ou trop gros
bool gunzipXcf(const std::vector<uint8_t>& bytes, std::vector<uint8_t>& out, std::string& error);
// Lit un fichier XCF (décompressé d'abord s'il commence par un flux gzip) ; warnings : ce que le portage ne reproduit
// pas, regroupé par calque
bool readXcf(const std::vector<uint8_t>& bytes, Document& doc, std::string& error, std::vector<std::string>* warnings = nullptr);

} // namespace img

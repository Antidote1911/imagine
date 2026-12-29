// Bloc de texte international (iTXt) d'un fichier PNG : le paquet XMP de Fichier › Informations est rangé sous la
// clé « XML:com.adobe.xmp », que l'écriture de Qt ne sait pas produire (elle coupe les clés au deux-points).
#pragma once

#include "document.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace img {

// Le PNG avec un bloc iTXt (non compressé) ajouté après l'en-tête IHDR ; vide si les octets ne sont pas un PNG
std::vector<uint8_t> pngWithText(const std::vector<uint8_t>& png, const std::string& key, const std::string& utf8);
// De même, un bloc eXIf : un bloc TIFF sans l'en-tête « Exif\0\0 »
std::vector<uint8_t> pngWithExif(const std::vector<uint8_t>& png, const std::vector<uint8_t>& exif);
// De même, un bloc sTER : les deux vues d'une image en relief, 0 côte à côte, 1 l'une sur l'autre
std::vector<uint8_t> pngWithStereo(const std::vector<uint8_t>& png, int mode);
// Le texte d'un bloc iTXt (non compressé ou compressé), tEXt ou zTXt de clé key
std::optional<std::string> pngText(std::span<const uint8_t> png, const std::string& key);

// Les autres textes du fichier (Software, Comment, réglages d'un générateur…), dans leur ordre et avec leurs doublons, sauf le
// paquet XMP. Un bloc abîmé est passé. Au-delà de most octets une fois décompressés, le reste est laissé et cut le dit
// (PhotoCraft #1684)
struct PngTexts {
    TextMetadata entries;
    bool cut = false;
};
PngTexts pngTexts(std::span<const uint8_t> png, size_t most = size_t{16} << 20);
// Le PNG avec ces textes après l'en-tête : tEXt si le texte est en latin-1, iTXt sinon. Une clé qu'un PNG n'admet pas est passée
std::vector<uint8_t> pngWithTexts(const std::vector<uint8_t>& png, const TextMetadata& texts);
// Titre, auteur, description et copyright suivent Fichier › Informations, où ils se lisent et se changent
void fillFileInfo(Document::FileInfo& info, const TextMetadata& texts);
TextMetadata textsWithFileInfo(TextMetadata texts, const Document::FileInfo& info);

} // namespace img

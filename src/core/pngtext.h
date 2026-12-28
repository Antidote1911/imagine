// Bloc de texte international (iTXt) d'un fichier PNG : le paquet XMP de Fichier › Informations est rangé sous la
// clé « XML:com.adobe.xmp », que l'écriture de Qt ne sait pas produire (elle coupe les clés au deux-points).
#pragma once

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
// Le texte d'un bloc iTXt (non compressé ou compressé) ou tEXt de clé key
std::optional<std::string> pngText(std::span<const uint8_t> png, const std::string& key);

} // namespace img

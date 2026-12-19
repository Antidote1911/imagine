#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace img {

// Métadonnées de l'image (PhotoCraft metadata.text). L'ordre et les doublons comptent, en particulier
// pour les cartes COMMENT et HISTORY d'un fichier FITS.
using TextMetadata = std::vector<std::pair<std::string, std::string>>;

// Les champs FITS et DPX sont en ASCII imprimable. Un seul « ? » par caractère UTF-8 non représentable.
inline std::string headerAscii(std::string_view text)
{
    std::string out;
    for (unsigned char c : text) {
        if ((c & 0xC0) == 0x80) continue;
        out += c >= 32 && c <= 126 ? static_cast<char>(c) : '?';
    }
    return out;
}

} // namespace img

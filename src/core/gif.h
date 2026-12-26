// Écriture d'une image GIF89a (Fichier › Exportation › Exporter sous, format GIF) : une image fixe à 256 couleurs
// au plus, compressée en LZW, avec une couleur transparente facultative.
#pragma once

#include "types.h"

#include <cstdint>
#include <vector>

namespace img {

// indices : w × h entrées dans palette (256 au plus) ; transparent : l'indice transparent, ou -1 ; interlaced : lignes
// rangées en quatre passes (Enregistrer pour le web)
std::vector<uint8_t> encodeGif(int w, int h, const std::vector<uint8_t>& indices, const std::vector<Rgba8>& palette, int transparent, bool interlaced = false);

// Le rectangle de la première image dans son écran ; faux : ce n'est pas un GIF, ou il n'en a pas
bool gifFirstFrame(const std::vector<uint8_t>& data, int& x, int& y, int& w, int& h);

// Lecture minimale (pour les tests) : la première image, en indices et palette
bool decodeGif(const std::vector<uint8_t>& data, int& w, int& h, std::vector<uint8_t>& indices, std::vector<Rgba8>& palette, int& transparent);

} // namespace img

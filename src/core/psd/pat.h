// Bibliothèques de motifs Photoshop (.pat). Après « 8BPT », version et nombre,
// les motifs se suivent sans les longueurs ni le bourrage des blocs Patt du PSD.
#pragma once

#include "../pattern.h"
#include "psdio.h"

namespace img::psd {

constexpr size_t kMaxPatPatterns = 100000;

struct PatRead {
    std::vector<Pattern> patterns;
    std::string error; // aucun motif n'est rendu si un enregistrement est illisible
};

struct PatWrite {
    Bytes bytes;
    std::string error;
};

PatRead readPat(View data);
PatWrite writePat(std::span<const Pattern* const> patterns);

} // namespace img::psd

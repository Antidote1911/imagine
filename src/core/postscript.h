// Ouverture des EPS et des fichiers Illustrator enregistrés sans PDF : un interpréteur PostScript exécute le programme et
// écrit ce qu'il peint dans un PDF d'une page, de la taille de sa boîte englobante, que core/pdfimport.h ouvre. Porté de
// PhotoCraft (craft-libs, crates/ps, partie read, et crates/eps ; crates/io/src/eps_import.rs).
//
// Les tracés restent vectoriels et les couleurs gardent leur mode ; ce qui n'est pas peint reste transparent. Le programme
// n'atteint aucun fichier du disque, et s'arrête aux limites de PsLimits quand il ne finit pas de lui-même.
#pragma once

#include "pdfimport.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace img {

namespace ps {
// Les anciennes polices de remplacement, telle D050000L, indexent encore leurs symboles par cet octet.
uint8_t dingbatsCode(char32_t character); // 0 si le caractère ne fait pas partie de ZapfDingbats
}

struct PsLimits {
    uint64_t steps = 50'000'000;      // quelques secondes au plus ; un vrai fichier Illustrator en demande moins d'un million
    size_t memory = size_t{1} << 30;  // tout ce que le programme crée, gardé ou non
};

// Appelé de temps en temps avec l'avancement de 0 à 1 ; faux : annuler
using PsProgress = std::function<bool(float)>;

struct PsConverted {
    std::vector<uint8_t> pdf;        // une page
    std::array<double, 4> box{};     // boîte englobante, en points
    std::vector<std::string> warnings;
    std::string error;               // vide : converti
    bool cancelled = false;
    uint64_t steps = 0;              // travail et mémoire employés, comme PsLimits les compte
    size_t memory = 0;
};

// Le début d'un fichier est-il un programme PostScript (« %! », ou l'en-tête binaire d'un EPS du DOS) ?
bool isPostScript(const uint8_t* data, size_t size);
// Est-ce un EPS (l'en-tête du DOS, ou « %!PS-Adobe-… EPSF-… »), ou le PostScript d'Illustrator ?
bool isEps(const uint8_t* data, size_t size);

// La partie PostScript d'un fichier, sans l'en-tête du DOS et son aperçu ; vide si cet en-tête est abîmé
std::string_view postScriptSection(std::string_view file);
// La boîte englobante des commentaires, en points : la version précise d'abord
std::optional<std::array<double, 4>> epsBoundingBox(std::string_view program);

// Exécute le programme. Une erreur avant d'avoir rien peint le refuse ; après, la page garde ce qui a été peint
// fonts : les glyphes des polices que le fichier ne contient pas
PsConverted epsToPdf(const uint8_t* data, size_t size, const PsLimits& limits = {}, const PsProgress& progress = {}, const ReplacementFont& fonts = {});

} // namespace img

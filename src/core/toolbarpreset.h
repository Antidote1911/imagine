// Fichier .tbr de « Personnaliser la barre d'outils » : un descripteur d'action sans en-tête, qui porte les groupes
// d'outils et leurs lettres (format relevé par PhotoCraft, #14624). Quel outil porte une clé, l'appelant le sait.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace img {

struct ToolbarPreset {
    struct Tool {
        std::array<char, 4> key{};
        std::optional<std::string> letter; // absent : pas de raccourci ; une valeur qui n'est pas un texte se lit « ? »
        bool operator==(const Tool&) const = default;
    };
    std::vector<std::vector<Tool>> toolbar, extras;
    bool extrasKeysOff = false; // « ddkb » : les outils supplémentaires ne répondent à aucune touche
    // Ce que le bas de la barre montre : le bouton « … », les couleurs, le mode Masque, le mode d'affichage
    bool showMore = true, showColors = true, showQuickMask = true, showScreenMode = true;
    bool operator==(const ToolbarPreset&) const = default;
};

constexpr size_t kToolbarPresetMax = 64 * 1024; // taille du plus grand fichier lu

std::vector<uint8_t> encodeToolbarPreset(const ToolbarPreset& preset);
bool decodeToolbarPreset(const uint8_t* data, size_t size, ToolbarPreset& out);

} // namespace img

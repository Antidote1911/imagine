// Réponses mesurées de Vibrance (PhotoCraft #18836, #18837, #28967) : Température et Teinte, puis Vibrance ou Saturation
// par la méthode actuelle. Chaque réglage donne une table de 33 niveaux par couche, lue par tétraèdres. Ce qui n'a pas été
// mesuré (32 bits, autres modes, Vibrance et Saturation ensemble) garde l'ancien calcul.
#pragma once

#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace img {
struct Adjustment;
}

namespace img::vibrancetable {

// Données de resources/tables, mises en tableaux par cmake/embed-tables.cmake
struct Packed {
    const unsigned char* data;
    size_t size;
};
extern const Packed kModernPacked, kBalancePacked;

using Rgb = std::array<float, 3>;
using Table = std::shared_ptr<const std::vector<float>>;

// Ce que lit un calque Vibrance d'un document RVB 8 ou 16 bits ; legacy : l'ancienne méthode, quoi que dise le réglage
struct Plan {
    Table table;        // nulle : aucune table à lire
    bool whole = false; // la table fait tout ; sinon l'ancien calcul suit
};
Plan plan(const Adjustment& a, bool legacy);

// Une couleur codée (0 à 1) lue dans une table de plan()
Rgb sample(const std::vector<float>& table, const Rgb& c);

// Pipette Balance des blancs (#18838) : la Température et la Teinte entières qui rendent c la plus proche d'un gris à
// travers le réglage ; à gris égal, les plus proches de 0
std::optional<std::pair<int, int>> whiteBalance(const Rgb& c, const Adjustment& a);

} // namespace img::vibrancetable

// Fichier › Exportation › Tables de correspondance des couleurs. Comme bake_cube_layers de PhotoCraft,
// les calques de réglage visibles du niveau supérieur s'appliquent à une grille identité, sans masques.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace img {

class Document;
using LutColor = std::array<float, 3>;
using LutTable = std::vector<LutColor>;

enum class LutExportFormat { ThreeDl, Cube, Csp, Icc };
struct LutMetadata {
    std::string title, copyright;
};

// Les calques que la table reprend (indices, du bas vers le haut)
std::vector<int> lutLayers(const Document& doc);
// Les n³ couleurs de sortie, rouge le plus rapide, puis vert, puis bleu (ordre du format CUBE), valeurs 0..1
LutTable bakeLut(const Document& doc, int n);

// Écriture par blocs pour les grandes grilles. Le destinataire renvoie false en cas d'erreur.
bool writeLut(LutExportFormat format, const LutTable& table, int n, const LutMetadata& info,
              const std::function<bool(std::string_view)>& write);
std::string cubeText(const LutTable& table, int n, const std::string& title, const std::string& copyright);

// Lien RVB → RVB, indices r, g, b de 0 à n-1 (n ≤ 255). Sans métadonnées, conserve le profil
// v2.1 du réglage Correspondance de couleurs incorporé aux PSD et PSB.
std::vector<uint8_t> lutLinkProfile(int n, const std::function<LutColor(int, int, int)>& sample, const LutMetadata* info = nullptr);

} // namespace img

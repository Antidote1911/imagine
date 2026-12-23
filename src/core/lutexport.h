// Fichier › Exportation › Tables de correspondance des couleurs. Portage de PhotoCraft
// (file_cmds/export.rs, bake_cube_stack et bake_cube_layers).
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

enum class LutScope { All, Selected };
enum class LutExportFormat { ThreeDl, Cube, Csp, Icc };
struct LutMetadata {
    std::string title, copyright;
};

// Réglages visibles du premier niveau, du bas vers le haut. Une sélection mixte ne convient pas.
std::vector<int> lutLayers(const Document& doc, LutScope scope = LutScope::All);
// Calques Grain laissés hors de la table (PhotoCraft : une table ne peut pas garder le grain).
std::vector<std::string> lutGrainLayers(const Document& doc, LutScope scope = LutScope::All);
std::string lutExportError(const Document& doc);
// Un calque Clarté et correction du voile visible et réglé serait dans la table : il lit les pixels voisins, et les
// voisins d'une couleur dans la grille sont des couleurs sans rapport (PhotoCraft refuse_spatial, #22746). Toute la
// pile en RVB, les réglages du premier niveau pour la sélection ou les autres modes ; masqué, il ne gêne pas.
bool lutReadsNeighbours(const Document& doc, LutScope scope = LutScope::All);
bool lutGridFits(const Document& doc, int n, LutScope scope);
// Les n³ couleurs de sortie, rouge le plus rapide, puis vert, puis bleu (ordre du format CUBE), valeurs 0..1.
// Toute la pile en RVB, les seuls réglages sans masque pour la sélection ou les autres modes.
LutTable bakeLut(const Document& doc, int n, LutScope scope = LutScope::All);

// Fusion en virgule flottante sur une ligne de la grille à la place du fond (compositenative.cpp).
void compositeLutRow(const Document& doc, int y, std::vector<std::array<float, 4>>& row);

// Écriture par blocs pour les grandes grilles. Le destinataire renvoie false en cas d'erreur.
bool writeLut(LutExportFormat format, const LutTable& table, int n, const LutMetadata& info,
              const std::function<bool(std::string_view)>& write);
std::string cubeText(const LutTable& table, int n, const std::string& title, const std::string& copyright);

// Lien RVB → RVB, indices r, g, b de 0 à n-1 (n ≤ 255). Sans métadonnées, conserve le profil
// v2.1 du réglage Correspondance de couleurs incorporé aux PSD et PSB.
std::vector<uint8_t> lutLinkProfile(int n, const std::function<LutColor(int, int, int)>& sample, const LutMetadata* info = nullptr);

} // namespace img

// Fichier › Exportation › Tables de correspondance des couleurs : les calques de réglage visibles du niveau
// supérieur, cuits sur une grille identité de n × n × n couleurs (sans leurs masques : une table n'a pas de
// position), écrits en .CUBE. Règle de PhotoCraft (crates/engine-core/src/cmd/file_cmds/export.rs, lut_layers et
// bake_cube_layers).
#pragma once

#include <array>
#include <string>
#include <vector>

namespace img {

class Document;

// Les calques que la table reprend (indices, du bas vers le haut)
std::vector<int> lutLayers(const Document& doc);
// Les n³ couleurs de sortie, rouge le plus rapide, puis vert, puis bleu (ordre du format CUBE), valeurs 0..1
std::vector<std::array<float, 3>> bakeLut(const Document& doc, int n);
std::string cubeText(const std::vector<std::array<float, 3>>& table, int n, const std::string& title, const std::string& copyright);

} // namespace img

// Fichier › Exportation › Tracés vers Illustrator : les tracés en fichier Illustrator 3 (PostScript), comme
// PhotoCraft (crates/engine-core/src/cmd/print_cmds.rs) : coordonnées en points (pixels à la résolution du
// document), y vers le haut, un bloc par tracé, un groupe par sous-tracé avec son opération.
#pragma once

#include "path.h"

#include <string>
#include <vector>

namespace img {

// title : nom du document ; width, height : taille en pixels ; resolution en ppp. Sans tracé : le cadre seul
// (« Limites du document »)
std::string pathsToIllustrator(const std::vector<const Path*>& paths, const std::string& title, int width, int height, double resolution);

} // namespace img

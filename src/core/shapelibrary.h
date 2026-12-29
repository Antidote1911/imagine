// Formes prédéfinies (outil Forme personnalisée, panneau Formes) : groupes de formes dans un carré de 100 × 100,
// dessinées pour PhotoCraft (crates/engine-core/src/presets/shapes.rs, licence MIT ou Apache 2.0), et formes
// créées par Edition › Créer une forme personnalisée.
//
// Petit langage de tracé (le même que PhotoCraft) : « M x y », « L x y… », « C x1 y1 x2 y2 x y… », « Q x1 y1 x y… »,
// « Z », « O cx cy r » (un cercle), et « ! » devant M ou O pour soustraire ce sous-tracé (les trous).
// Imagine y ajoute « & » (intersection), « ^ » (exclusion) et « + » (contour joint au composant qui précède).
#pragma once

#include "path.h"

#include <optional>
#include <string>
#include <vector>

namespace img {

struct ShapePreset {
    std::string name;
    Path path;
    std::string id = {}; // celui d'un fichier .csh, par lequel une action de Photoshop la désigne
};

struct ShapeGroup {
    std::string name;
    std::vector<ShapePreset> items;
};

std::optional<Path> parseShape(const std::string& source);
// Le tracé écrit dans le même langage (sauvegarde des formes personnalisées)
std::string shapeToText(const Path& path);
std::vector<ShapeGroup> builtinShapes();
// Ce qu'Edition › Créer une forme personnalisée refuse : un tracé sans surface (un point, une droite), avec une
// alerte, et un tracé qui ne fait que soustraire, sans rien dire
enum class ShapeRefusal { None, Empty, SubtractOnly };
ShapeRefusal shapeRefusal(const Path& path);
// Ce qu'Edition › Créer une forme personnalisée enregistre (PhotoCraft #14294) : les opérations appliquées, des contours
// simples en un seul composant. Un sous-tracé seul, des courbes, un tracé ouvert ou sans surface restent tels quels.
Path plainOutlines(const Path& path);
// Le tracé choisi enregistré avec celui du calque actif, à leur place : la forme couvre la surface de chacun (PhotoCraft
// #14284). nullopt quand aucun ordre ne garde les deux : tous deux découpent, ou leurs règles de remplissage diffèrent.
std::optional<Path> withLayerPath(const Path& layer, const Path& targeted);
// Le tracé (son cadre de contrôle) posé sur le rectangle (x, y, w, h) ; keep : proportions gardées, centré
Path fitPath(const Path& path, double x, double y, double w, double h, bool keep);

} // namespace img

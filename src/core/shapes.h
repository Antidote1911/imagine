// Formes paramétriques des outils Rectangle, Ellipse, Triangle, Polygone et Trait, en tracés (règles et géométrie
// de PhotoCraft, crates/vector/src/shapes.rs) : points dans le sens des aiguilles d'une montre à l'écran (y vers le
// bas), en commençant par le haut.
#pragma once

#include "path.h"

namespace img {

// Longueur des tangentes d'un quart de cercle en courbe cubique, 4/3·(√2 − 1)
inline constexpr double kKappa = 0.5522847498307934;

// Sous-tracé fermé de sommets
Subpath polygonSubpath(const std::vector<PathPoint>& points);

Path rectShape(double x, double y, double w, double h);
// Rayons ramenés à ce que les côtés portent
std::array<double, 4> clampRadii(double w, double h, std::array<double, 4> radii);
// Rectangle aux coins arrondis [haut gauche, haut droit, bas droit, bas gauche], rayons réduits ensemble pour ne
// jamais dépasser un côté ; une taille négative s'étend vers la gauche ou le haut
Path roundedRectShape(double x, double y, double w, double h, std::array<double, 4> radii);
// Ellipse inscrite dans le rectangle
Path ellipseShape(double x, double y, double w, double h);
// Polygone régulier inscrit dans l'ellipse du rectangle, premier sommet en haut ; étoile si 0 < starRatio < 1
// (sommets intérieurs à starRatio du rayon)
Path polygonShape(double x, double y, double w, double h, int sides, double starRatio);
// Polygone (ou étoile) étiré pour que son cadre exact soit le rectangle : un sommet au milieu du haut pour un nombre
// impair de côtés, un côté plat en haut pour un nombre pair (outil Polygone de Photoshop)
Path polygonInBox(double x, double y, double w, double h, int sides, double starRatio);
// Triangle dans le rectangle : sommet au milieu du haut, puis les coins du bas
Path triangleShape(double x, double y, double w, double h);
// Coins arrondis par des arcs de rayon r tangents aux deux côtés (réduits pour rester dans la moitié de chaque
// côté) ; rounds choisit les sommets par leur indice
Path roundCorners(Path p, double r, const std::function<bool(size_t)>& rounds = {});
// Creux lissés d'une étoile : chaque point de creux devient une courbe entre ses voisins, dont il est le point de contrôle
// (courbe quadratique : les poignées vont aux 2/3 du chemin), après l'arrondi des pointes (PhotoCraft #33935)
Path smoothIndents(Path p, const std::vector<PathPoint>& indents);
// Trait : une barre pleine de weight pixels de a à b ; flèches au début ou à la fin, de largeur et longueur en
// pixels, concavité de −50 à 50 % de la longueur ; trait et têtes forment un seul contour fermé
Path lineShape(PathPoint a, PathPoint b, double weight, bool startArrow = false, bool endArrow = false, double width = 0, double length = 0,
               double concavity = 0);

} // namespace img

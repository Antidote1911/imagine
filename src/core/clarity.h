// Calque de réglage Clarté et correction du voile (PhotoCraft #22746, crates/compose/src/adjust/clarity.rs) : le seul
// réglage dont le résultat en un pixel lit d'autres pixels.
//
// La Correction du voile passe d'abord. Elle travaille contre la couleur du voile : la couleur la plus claire de
// toute l'image (par couche, en lumière linéaire), si bien que la partie la plus claire d'une scène reste telle
// quelle. L'écart de chaque couche à cette couleur est élevé à une puissance et dosé (1 - q · (1 - x)^e) : une valeur
// positive éloigne les couleurs du voile, une valeur négative les en rapproche. La force dépend de la couche la plus
// sombre du pixel : les gris, qui ressemblent au voile, bougent plus que les couleurs saturées.
//
// La Clarté travaille ensuite sur la luminance de chaque pixel face à son voisinage, à trois échelles : une fine
// (tente de 8 px) qui raidit un bord franc sur quelques pixels, une moyenne (tente de 50 px) dont une Clarté négative
// se sert pour adoucir les bords, et le niveau typique autour du pixel (médiane de sa ligne puis de sa colonne sur
// 128 px de chaque côté). Une marche laisse la médiane au niveau du pixel des deux côtés : l'échelle large n'y change
// rien, alors qu'une petite zone dans une plus grande (un carré sur un fond) bouge en entier.
//
// Les courbes et les gains sont ajustés sur des mesures de Photoshop (niveaux 8 bits, voir tests/core_test.cpp).
//
// Les voisinages sont bornés (clarityReach) et les sommes comme les médianes sont exactes (entiers, classes
// d'histogramme) : le résultat d'un pixel est le même quel que soit le tampon où il est calculé, pourvu que ce tampon
// contienne tous les pixels à moins de clarityReach de lui (ou s'arrête là où finit la zone de travail). Le
// compositeur donne cette marge à chaque tuile ; la couleur du voile est cherchée une fois pour tout le document
// (Document::hazeColors).
#pragma once

#include <array>
#include <cstddef>

namespace img {

// Portée de la Clarté autour d'un pixel, en pixels : 0 quand elle est à zéro. reduced : l'image est réduite de moitié autant de
// fois (aperçu), les voisinages aussi
int clarityReach(float clarity, int reduced = 0);
// La Correction du voile lit-elle toute l'image ? (sa couleur du voile en est la plus claire)
bool dehazeReadsImage(float dehaze);

// Couleur du voile de count pixels RVBA droits : par couche, la valeur couverte la plus claire, en lumière linéaire.
// linear : les valeurs sont déjà en lumière linéaire (document 32 bits), sinon codées en sRVB.
std::array<float, 3> hazeColor(const std::array<float, 4>* px, size_t count, bool linear);

// Applique Clarté et Correction du voile (-100 à 100 chacune) à w × h pixels RVBA droits ; l'alpha est gardé. hdr :
// document 32 bits, rien n'est écrêté à 1 (mais rien ne descend sous 0). linear : valeurs en lumière linéaire.
// haze : la couleur du voile à utiliser (lumière linéaire) ; sans elle, celle du tampon.
void clarityDehaze(std::array<float, 4>* px, int w, int h, float clarity, float dehaze, bool hdr, bool linear,
                   const std::array<float, 3>* haze = nullptr, int reduced = 0);

} // namespace img

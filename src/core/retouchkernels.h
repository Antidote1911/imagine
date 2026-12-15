// Calculs communs aux deux versions des tampons de retouche : image RVBA 8 bits (retouch.cpp) et valeurs exactes du
// document (retouchnative.cpp).
#pragma once

#include <vector>

namespace img::retouch {

inline constexpr float kProtectSigma = 2.5f;          // Netteté, « Protéger les détails » : flou de référence
inline constexpr float kProtectLimit = 6.0f / 255.0f; // écart maximal d'un passage, approché en douceur
inline constexpr float kProtectSpacing = 0.25f;       // espacement des tampons mesurés de Photoshop

float luma(const float c[3]);
// Ramène une couleur dans 0..1 en gardant sa luma (mélange vers le gris) au lieu d'écrêter chaque couche
void compressGamut(float c[3], float l);
// Gomme d'arrière-plan : poids d'un tampon pour un écart d de l'échantillon
float gradedWeight(float d, float tol);
// Garde les poids reliés (voisins à 4) au départ ; barrier : chaque poids devient la force du chemin le plus fort
// jusqu'à lui (le plus petit poids du chemin), le départ valant l'infini
void connectedWeights(std::vector<float>& w, int bw, int bh, int sx, int sy, bool barrier);
// Le poids des pixels courants, borné par ce que reach laisse passer jusqu'à eux (Contigu, Rechercher les contours)
void limitWeights(std::vector<float>& weight, std::vector<float>& reach, int bw, int bh, int sx, int sy, bool barrier);
// Ne garde que les poids reliés au départ
void keepConnected(std::vector<float>& weight, int bw, int bh, int sx, int sy);

} // namespace img::retouch

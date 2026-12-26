// Calculs communs aux deux versions des tampons de retouche : image RVBA 8 bits (retouch.cpp) et valeurs exactes du
// document (retouchnative.cpp).
#pragma once

#include "tilebuffer.h"

#include <memory>
#include <unordered_map>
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
// Remplacement de couleur, Rechercher les contours avec Lissage (PhotoCraft #33286). replaceStrength : la force pour un écart d de
// l'échantillon, pleine jusqu'au dixième de la tolérance (8 niveaux au plus), nulle à la tolérance. limitByEdges borne ces forces
// à ce qui arrive du départ : chaque marche de couleur traversée affaiblit d'autant ce qui est derrière elle. px : RVBA droit,
// de 0 à 1, d'avant le trait
float replaceStrength(float d, float tol);
void limitByEdges(std::vector<float>& weight, const std::vector<float>& px, int bw, int bh, int sx, int sy, float tol);
// Rechercher les contours (PhotoCraft #18062) : les pixels atteints depuis le départ par les poids reach sans passer une
// marche de couleur (un saut nettement plus grand que celui d'avant : d'un aplat vers un contour) ni du bruit (petit
// saut, pixel loin de la moyenne de ses voisins). colors : nc couches par pixel, alpha : un par pixel, d'avant le trait
std::vector<uint8_t> nearSideOfEdges(const std::vector<float>& reach, const std::vector<float>& colors, const std::vector<float>& alpha, int nc, int bw,
                                     int bh, int sx, int sy);
// Au-delà d'un contour (hors du côté proche et sans voisin à 4 qui y soit), le poids d'un pixel d'écart d (fonction de
// l'indice) devient celui de d + 0,3 × tolérance : ce qui est derrière un contour est mieux gardé
template <class Distance>
void weakenBeyondEdges(std::vector<float>& weight, const std::vector<uint8_t>& near, int bw, int bh, float tol, Distance distance)
{
    for (size_t i = 0; i < weight.size(); ++i) {
        if (near[i] || weight[i] <= 0) continue;
        const int x = static_cast<int>(i % static_cast<size_t>(bw)), y = static_cast<int>(i / static_cast<size_t>(bw));
        const bool edge = (x > 0 && near[i - 1]) || (x + 1 < bw && near[i + 1]) || (y > 0 && near[i - static_cast<size_t>(bw)]) ||
                          (y + 1 < bh && near[i + static_cast<size_t>(bw)]);
        if (!edge) weight[i] = gradedWeight(distance(i) + tol * 0.3f, tol);
    }
}

// La couverture du trait sous un tampon : ses tuiles créées d'avance, pour que chaque ligne y écrive sans attendre les autres
class StrokeCells {
public:
    using Map = std::unordered_map<uint64_t, std::unique_ptr<std::vector<float>>>;
    StrokeCells(Map& all, Rect local) : tx_(floorDiv(local.x, kTile)), ty_(floorDiv(local.y, kTile)), across_(floorDiv(local.right() - 1, kTile) - tx_ + 1)
    {
        for (int ty = ty_; ty <= floorDiv(local.bottom() - 1, kTile); ++ty)
            for (int tx = tx_; tx < tx_ + across_; ++tx) {
                auto& cell = all[tileKey(tx, ty)];
                if (!cell) cell = std::make_unique<std::vector<float>>(kTile * kTile, 0.0f);
                cells_.push_back(cell->data());
            }
    }
    float& at(int lx, int ly) const
    {
        const int tx = floorDiv(lx, kTile), ty = floorDiv(ly, kTile);
        return cells_[static_cast<size_t>(ty - ty_) * static_cast<size_t>(across_) + static_cast<size_t>(tx - tx_)][static_cast<size_t>(ly - ty * kTile) * kTile + static_cast<size_t>(lx - tx * kTile)];
    }

private:
    int tx_, ty_, across_;
    std::vector<float*> cells_;
};

} // namespace img::retouch

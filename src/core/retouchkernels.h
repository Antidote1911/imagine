// Calculs communs aux deux versions des tampons de retouche : image RVBA 8 bits (retouch.cpp) et valeurs exactes du
// document (retouchnative.cpp).
#pragma once

#include "tilebuffer.h"

#include <algorithm>
#include <cmath>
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
// Remplacement de couleur, Contigu (PhotoCraft #33309) : chaque pixel est remplacé au plus aussi fort que le plus faible du meilleur
// chemin qui y mène. Le pixel sous le pointeur garde son poids et n'affaiblit rien
void limitByWeakest(std::vector<float>& weight, int bw, int bh, int sx, int sy);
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

// Densité − et + (PhotoCraft #12681, #12664) : l'Exposition est ce que fait chaque tampon, et les tampons d'un même trait
// s'accumulent. Le premier donne la courbe de l'outil ; chacun rapproche le pixel, d'une même fraction du reste, de la limite du
// trait : ce qu'un seul tampon à 100 % fait de la couleur d'origine. Un nouveau trait repart des pixels tels qu'ils sont.
struct TonePixel {
    float cov = -1; // couverture du trait ; -1 : aucun tampon encore
    float now[3]{}, limit[3]{}, step[3]{}; // couleur RVB gardée ici : relue du document, elle dériverait d'un arrondi par tampon
};
struct ToneDab {
    bool repeat = false;    // même centre que le tampon d'avant, sans l'aérographe : il n'ajoute que la couverture qui manque
    bool pastLimit = false; // aérographe de Densité −, pointeur immobile : le pixel repart de ce qu'il est, au-delà de la limite (#12682)
    bool real = false;      // valeurs flottantes : rien n'est assez près de la limite pour y être
    float least = 0;        // part minimale des tampons suivants, pour une couche proche de 0 que seule la limite éclaircit
};
// De combien un tampon plein rapproche une couche de la limite (rendue corrigée) : un tampon qui fait autant qu'elle, ou l'inverse,
// est lui-même la limite. Une couche infinie reste comme elle est et laisse les autres sans limite : là aussi le tampon l'est
inline float buildUpStep(float o, float toned, float& limit)
{
    const float d = toned - o, full = limit - o;
    if (!std::isfinite(d)) return limit = o, 0.0f;
    if (!std::isfinite(full)) return limit = toned, 1.0f;
    if (d == 0) return 0;
    if (d * full > 0 && std::abs(d) < std::abs(full)) return d / full;
    return limit = toned, 1.0f;
}
// Densité −, tons clairs avec Protéger les tons, pointeur immobile : chaque couche reste entre la couleur du début du trait et le
// blanc, ou ce qu'un tampon à 100 % en laisse là où il l'assombrit (PhotoCraft #12680)
void boundHeldDodge(float now[3], const float start[3]);
// Un tampon de couverture add sur le pixel p, de couleur o ; toned, limit et later changent une couleur sur place (later : la courbe
// qui règle la part des tampons suivants là où elle est plus forte). Vrai si p.now a changé
// held borne la couleur d'un pointeur immobile, aérographe activé
template <class Toned, class Limit, class Later, class Held>
bool buildUpTone(TonePixel& p, const float o[3], float add, const ToneDab& dab, Toned toned, Limit limit, Later later, Held bound)
{
    add = std::min(add, 1.0f);
    float step[3];
    const bool first = p.cov < 0;
    if (first) {
        float t[3] = {o[0], o[1], o[2]}, next[3] = {o[0], o[1], o[2]};
        std::copy_n(o, 3, p.now);
        std::copy_n(o, 3, p.limit);
        toned(t);
        limit(p.limit);
        const bool share = later(next);
        p.cov = 0;
        for (int c = 0; c < 3; ++c) {
            float bound = p.limit[c];
            step[c] = buildUpStep(o[c], t[c], p.limit[c]);
            p.step[c] = std::max(share ? std::max(buildUpStep(o[c], next[c], bound), step[c]) : step[c], dab.least);
        }
    } else {
        std::copy_n(p.step, 3, step);
    }
    const float cov = p.cov;
    p.cov += add * (1 - cov);
    const float from[3] = {p.now[0], p.now[1], p.now[2]};
    const bool held = dab.pastLimit && !first;
    float t[3] = {from[0], from[1], from[2]};
    if (held) toned(t);
    bool changed = false;
    if (held) {
        for (int c = 0; c < 3; ++c) t[c] = from[c] + (t[c] - from[c]) * add;
        bound(t);
    }
    for (int c = 0; c < 3; ++c) {
        if (held) {
            const float d = t[c] - from[c], left = p.limit[c] - from[c];
            if (!std::isfinite(d) || d == 0) continue;
            p.now[c] = t[c];
            if (d * left <= 0 || std::abs(d) > std::abs(left)) p.limit[c] = p.now[c]; // la suite du trait n'y revient pas
        } else {
            if (from[c] == p.limit[c]) continue; // une couche infinie aussi
            const float share = dab.repeat ? step[c] * (p.cov - cov) / std::max(1 - step[c] * cov, 1e-6f) : step[c] * add;
            p.now[c] = from[c] + (p.limit[c] - from[c]) * share;
            if (share >= 1 || std::abs(p.limit[c] - p.now[c]) < (dab.real ? 0.0f : 1e-5f)) p.now[c] = p.limit[c];
        }
        changed = changed || p.now[c] != from[c];
    }
    return changed;
}

// L'état du trait sous un tampon : ses cases créées d'avance, pour que chaque ligne y écrive sans attendre les autres
class StrokeCells {
    static constexpr int kCell = 64; // petites : elles gardent 40 octets par pixel

public:
    using Map = std::unordered_map<uint64_t, std::unique_ptr<std::vector<TonePixel>>>;
    StrokeCells(Map& all, Rect local) : tx_(floorDiv(local.x, kCell)), ty_(floorDiv(local.y, kCell)), across_(floorDiv(local.right() - 1, kCell) - tx_ + 1)
    {
        for (int ty = ty_; ty <= floorDiv(local.bottom() - 1, kCell); ++ty)
            for (int tx = tx_; tx < tx_ + across_; ++tx) {
                auto& cell = all[tileKey(tx, ty)];
                if (!cell) cell = std::make_unique<std::vector<TonePixel>>(kCell * kCell);
                cells_.push_back(cell->data());
            }
    }
    TonePixel& at(int lx, int ly) const
    {
        const int tx = floorDiv(lx, kCell), ty = floorDiv(ly, kCell);
        return cells_[static_cast<size_t>(ty - ty_) * static_cast<size_t>(across_) + static_cast<size_t>(tx - tx_)][static_cast<size_t>(ly - ty * kCell) * kCell + static_cast<size_t>(lx - tx * kCell)];
    }

private:
    int tx_, ty_, across_;
    std::vector<TonePixel*> cells_;
};

} // namespace img::retouch

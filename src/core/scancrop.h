// Fichier › Automatisation › Rogner et redresser les photos (portage de PhotoCraft, crates/algo/src/scancrop.rs) :
// trouver les photos posées sur un scan, mesurer l'inclinaison de chacune et les découper droites.
//  1. Fond : la médiane des couleurs du bord de l'image (le couvercle d'un scanner est uniforme).
//  2. Premier plan : l'écart de couleur au fond au-delà d'un seuil d'Otsu, sur une copie réduite, fermé puis
//     ouvert (bouche les trous, retire les poussières), découpé en composantes 8-connexes ; les petites tombent.
//  3. Inclinaison : le rectangle d'aire minimale autour de l'enveloppe convexe de chaque composante.
//  4. Le rectangle perd un pixel de chaque côté (le bord adouci).
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace img {

class Mask;

struct FoundPhoto {
    std::array<double, 2> center{};
    double width = 0, height = 0;
    double angle = 0; // degrés, -45 … 45 : axe x de la photo dans le scan
    double area = 0;  // part du scan
    std::array<std::array<double, 2>, 4> corners() const; // dans le sens horaire depuis le haut gauche de la photo
};

// rgba : pixels non prémultipliés en 0 … 1, w × h ; les photos dans l'ordre de lecture
std::vector<FoundPhoto> findPhotos(int w, int h, const std::vector<std::array<float, 4>>& rgba);

// Les photos de l'image fusionnée (premultipliée, 8 bits) dans le rectangle de la sélection, ou de tout le document ;
// hors sélection, les pixels prennent la couleur du bord de la sélection. Chaque photo est rendue droite et
// opaque. Rien si aucun pixel n'est sélectionné à plus de 50 %.
struct CroppedPhoto {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba; // prémultipliés (opaques)
    FoundPhoto photo;
};
std::vector<CroppedPhoto> cropAndStraighten(const std::vector<uint8_t>& merged, int w, int h, const Mask* selection, bool* noneSelected = nullptr);

} // namespace img

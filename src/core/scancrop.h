// Fichier › Automatisation › Rogner et redresser les photos (portage de PhotoCraft, crates/algo/src/scancrop.rs) :
// trouver les photos posées sur un scan, mesurer l'inclinaison de chacune et les découper droites.
//  1. Fond : la médiane des couleurs du bord de l'image (le couvercle d'un scanner est uniforme).
//  2. Premier plan : l'écart de couleur au fond au-delà d'un seuil d'Otsu, sur une copie réduite, fermé puis
//     ouvert (bouche les trous, retire les poussières), découpé en composantes 8-connexes ; les petites tombent.
//  3. Inclinaison : le rectangle d'aire minimale autour de l'enveloppe convexe de chaque composante.
//  4. Le rectangle est mesuré de nouveau sur les pixels du scan, au plus extérieur de chaque côté : la photo garde ses bords.
// Une ligne sombre au bord du scan, comme l'ombre du couvercle, est ôtée avant la fermeture (PhotoCraft #29943).
#pragma once

#include <array>
#include <string>
#include <vector>

namespace img {

class Document;

struct FoundPhoto {
    std::array<double, 2> center{};
    double width = 0, height = 0;
    double angle = 0; // degrés, -45 … 45 : axe x de la photo dans le scan
    double area = 0;  // part du scan
    std::array<std::array<double, 2>, 4> corners() const; // dans le sens horaire depuis le haut gauche de la photo
};

// rgba : pixels non prémultipliés en 0 … 1, w × h ; les photos dans l'ordre de lecture
std::vector<FoundPhoto> findPhotos(int w, int h, const std::vector<std::array<float, 4>>& rgba);

// Le calque actif doit être visible et ses pixels déverrouillés, groupes compris.
bool canCropAndStraighten(const Document& doc);

// Sur l'image fusionnée, la sélection limite la recherche. Chaque photo redressée
// garde le format, le profil et la résolution du scan, avec un arrière-plan opaque.
// noneSelected : une sélection existe mais aucun pixel n'est couvert à 50 %.
std::vector<Document> cropAndStraighten(const Document& doc, const std::string& background, bool* noneSelected = nullptr);

} // namespace img

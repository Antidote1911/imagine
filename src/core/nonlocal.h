// Complétion d'un trou par pièces non locales, celle de l'outil Retirer (règles de PhotoCraft, nonlocal.rs et remove.rs ;
// Newson, Almansa, Gousseau et Pérez, « Non-Local Patch-Based Image Inpainting », IPOL 2017). Tampons entrelacés
// w × h × ch de flottants (0 à 1), trou de w × h octets.
#pragma once

#include <cstdint>
#include <vector>

namespace img {

// L'épaisseur du trou : la plus grande distance (en échiquier) d'un de ses pixels au plus proche pixel hors du trou. Le bord de
// l'image ne compte pas comme un dehors
int holeRadius(int w, int h, const std::vector<uint8_t>& hole);

// Remplit hole. À la distance des couleurs s'ajoutent des descripteurs de texture (moyennes locales de |∂x| et |∂y|) : ils
// distinguent l'herbe d'un fond flou de même couleur. Vide si aucune pièce entière n'est connue
std::vector<float> completeNonLocal(int w, int h, int ch, const std::vector<float>& img, const std::vector<uint8_t>& hole, uint64_t seed = 1);

// La même, par morceaux quand le trou est long et mince ou dispersé, et par une membrane là où rien ne se recopie
std::vector<float> completeRemoval(int w, int h, int ch, const std::vector<float>& img, const std::vector<uint8_t>& hole, uint64_t seed = 1);

} // namespace img

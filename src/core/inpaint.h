// Remplissage d'après le contenu (« Contenu pris en compte ») : complétion par correspondance de pièces à plusieurs
// échelles (PatchMatch et vote, Wexler, Shechtman et Irani ; Barnes et al.), sur le modèle de PhotoCraft
// (crates/algo/src/inpaint.rs) : pièces de 7 × 7, pyramide réduite jusqu'à ce que le trou fasse environ quatre
// pièces, départ par pelures d'oignon au niveau le plus grossier, dix itérations EM puis moins aux niveaux fins.
#pragma once

#include <cstdint>
#include <vector>

namespace img {

// Remplit le trou de img (w × h × ch, flottants) à partir des pixels hors du trou. Vide s'il n'y a aucune pièce
// entièrement connue à recopier (l'appelant passe alors à un remplissage par membrane).
std::vector<float> completeContent(int w, int h, int ch, const std::vector<float>& img, const std::vector<uint8_t>& hole, uint64_t seed = 1);

} // namespace img

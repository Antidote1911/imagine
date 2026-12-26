// Remplissage d'après le contenu (« Contenu pris en compte ») : complétion par correspondance de pièces à plusieurs
// échelles (PatchMatch et vote, Wexler, Shechtman et Irani ; Barnes et al.), sur le modèle de PhotoCraft
// (crates/algo/src/inpaint.rs) : pièces de 7 × 7, pyramide réduite jusqu'à ce que le trou fasse environ quatre
// pièces (deux pour l'épaisseur d'un trou mince), départ par pelures d'oignon au niveau le plus grossier, dix itérations EM puis moins aux niveaux fins.
#pragma once

#include "types.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <vector>

namespace img {

// Adaptation des couleurs d'une pièce recopiée (Image Melding, Darabi et al.) : gain · source + décalage par canal, dans
// ces limites. Les niveaux sont ceux de PhotoCraft.
struct ColorFit {
    float gainLo = 1, gainHi = 1, bias = 0;
    bool none() const { return gainLo == 1 && gainHi == 1 && bias == 0; }
    static ColorFit standard() { return {0.9f, 1.1f, 0.04f}; }
    // « Couleur » de 0 à 10 (Pièce, Déplacement basé sur le contenu) ; 0 : le niveau par défaut
    static ColorFit amount(int color);
};
struct CompleteOptions {
    uint64_t seed = 1;
    int radius = 3; // pièces de (2 · rayon + 1)²
    ColorFit fit;
    const std::vector<uint8_t>* source = nullptr; // pixels qu'on peut recopier (sinon tout ce qui n'est pas le trou)
    // Pixels qui ne sont pas de l'image (les intervalles entre les copies tournées du Remplissage d'après le contenu) :
    // ni recopiés, ni comparés
    const std::vector<uint8_t>* voids = nullptr;
    int unadapted = -1;                        // canal recopié sans gain ni décalage (l'alpha)
    const std::atomic<bool>* cancel = nullptr; // annulé : le résultat est vide
};

// Recopie un motif opaque exactement périodique autour de bounds, alpha en dernier. Vide en cas de doute.
std::vector<float> repeatingPatch(int w, int h, int ch, const std::vector<float>& pixels, const std::vector<uint8_t>& hole, Rect bounds);

// Remplit le trou de img (w × h × ch, flottants) à partir des pixels hors du trou. Vide s'il n'y a aucune pièce
// entièrement connue à recopier (l'appelant passe alors à un remplissage par membrane).
std::vector<float> completeContent(int w, int h, int ch, const std::vector<float>& img, const std::vector<uint8_t>& hole, uint64_t seed = 1);
// Pourcentage des passes de recherche et de vote terminées, émis depuis le fil appelant.
using FillProgress = std::function<void(int)>;
std::vector<float> completeContent(int w, int h, int ch, const std::vector<float>& img, const std::vector<uint8_t>& hole,
                                   const CompleteOptions& options, const FillProgress& progress = {});

// Le remplissage d'après le contenu des commandes : avec l'adaptation par défaut et toute la fenêtre pour source, des
// pièces de 11 × 11 (elles gardent la phase des bandes) ; membrane s'il n'y a rien à recopier. alpha : la couche de couverture
// quand source écarte des pixels transparents ; elle n'est pas adaptée, et la moyenne des pixels permis remplace la membrane.
std::vector<float> fillFromContent(int w, int h, int ch, const std::vector<float>& img, const std::vector<uint8_t>& hole, ColorFit fit, uint64_t seed,
                                   const std::vector<uint8_t>* source = nullptr, const std::atomic<bool>* cancel = nullptr, int alpha = -1);

} // namespace img

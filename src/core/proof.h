// Affichage › Format d'épreuve et Couleurs d'épreuve (Ctrl+Y) : ce que la vue simule, appliqué à l'affichage seulement
// (règles de PhotoCraft, crates/engine-core/src/proof_sim.rs). Imagine n'a pas de gestion des couleurs : le document et
// l'écran sont en sRGB, et le CMJN de travail est la séparation simple du panneau Informations (pas le profil de
// Photoshop).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace img {

enum class ProofKind {
    WorkingCmyk,   // Espace de travail CMJN
    CyanPlate,     // Plaque cyan de travail : la plaque seule, imprimée en encre noire
    MagentaPlate,
    YellowPlate,
    BlackPlate,
    CmyPlate,      // Plaques CMJ de travail : cyan, magenta et jaune, sans la plaque noire
    LegacyMacRgb,  // RVB Macintosh hérité (Gamma 1.8) : les mêmes nombres sur un écran de gamma 1,8
    InternetSrgb,  // RVB standard Internet (sRGB)
    MonitorRgb,    // RVB moniteur
    Protanopia,    // Daltonisme (Viénot, Brettel et Mollon 1999)
    Deuteranopia,
};

// Une couleur droite (0 à 255) telle que l'épreuve la montre
std::array<uint8_t, 3> proofColor(ProofKind kind, uint8_t r, uint8_t g, uint8_t b);
// Pixels RVBA prémultipliés, w × h, réécrits par l'épreuve
void proofPixels(ProofKind kind, uint8_t* rgba, int w, int h, std::ptrdiff_t stride);

} // namespace img

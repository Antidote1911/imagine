// Affichage › Format d'épreuve : les simulations qui ne sont pas une simple conversion de profil (règles de PhotoCraft,
// crates/engine-core/src/proof_sim.rs). core/colormanage.h les compose avec les profils du document et de l'écran.
#pragma once

#include <array>

namespace img {

enum class ProofKind {
    WorkingCmyk,   // Espace de travail CMJN
    CyanPlate,     // Plaque cyan de travail : la plaque seule, en niveaux de gris neutres (sans encre : blanc ; pleine encre : noir)
    MagentaPlate,
    YellowPlate,
    BlackPlate,
    CmyPlate,      // Plaques CMJ de travail : cyan, magenta et jaune, sans la plaque noire
    LegacyMacRgb,  // RVB Macintosh hérité (Gamma 1.8) : les mêmes nombres sur un écran de gamma 1,8
    InternetSrgb,  // RVB standard Internet (sRGB)
    MonitorRgb,    // RVB moniteur
    Protanopia,    // Daltonisme (Viénot, Brettel et Mollon 1999)
    Deuteranopia,
    Custom,        // Personnalisé… : un profil au choix
};

// Une couleur sRVB (0 à 1) telle que la voit un dichromate, ou telle qu'un écran Macintosh de gamma 1,8 la montrait
std::array<float, 3> dichromat(const std::array<float, 3>& rgb, bool protanopia);
std::array<float, 3> legacyMac(const std::array<float, 3>& rgb);
// De même avec les primaires de cet écran (Apple RGB : 0,625 0,340 ; 0,280 0,595 ; 0,155 0,070, blanc D65), en sRVB coupé
std::array<float, 3> appleRgb(const std::array<float, 3>& rgb);

} // namespace img

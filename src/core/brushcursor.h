// Contour de la pointe et contraste du pointeur de peinture (PhotoCraft, outline.rs et brush_cursor.rs).
#pragma once

#include "magnetic.h"
#include "color.h"

#include <array>
#include <memory>
#include <vector>

namespace img {

struct BrushSettings;
struct BrushTip;
struct DocumentColor;
class Pyramid;

// Contours fermés centrés sur la pointe, en unités du rayon : à 50 % de couverture (Pointe normale), ou autour de tout
// ce qui dépasse 1/255 (full : Pointe pleine taille).
std::vector<std::vector<Point2>> sampledTipOutline(const BrushTip& tip, bool full = false);

// Où se pose le contour d'une pointe échantillonnée : diamètre peint (une pointe binaire réduite l'est en pixels entiers) et
// décalage en unités du rayon, un demi-pixel de la pointe sur chaque côté pair (PhotoCraft, outline.rs, #19337 et #19087)
struct SampledTipPlace {
    float size = 0;
    double dx = 0, dy = 0;
};
SampledTipPlace sampledTipPlace(const BrushSettings& b, SampleType sample);

// Les pixels entiers qu'un tampon du Crayon remplit (PhotoCraft #27044), autour de l'origine : anneaux fermés de coins de pixel,
// les pixels remplis à droite. Posé en (x, y), le tampon remplit les mêmes, décalés de pencilCenter(x) - pencilCenter(0).
// La forme vient du trait lui-même : pointe, taille, arrondi, angle, retournements et bords mesurés ; ce qui change d'un tampon à
// l'autre (dynamique, dispersion, texture, forme double) n'y est pas. Vide pour une pointe qui ne remplit rien, de plus de
// 500 pixels ou trop découpée. color : le format des pixels peints, nul en RVB 8 bits.
std::vector<std::vector<std::array<int, 2>>> pencilOutline(const BrushSettings& b, const std::shared_ptr<const DocumentColor>& color);

// Lit uniquement les tuiles d'affichage déjà préparées. Le gris du damier est donné de 0 à 255.
bool darkBrushCursor(const Pyramid& view, int x, int y, double zoom, double checkerGray);

// Rayon de l'anneau d'une pointe ronde, en pixels du document. Droite : largeurs mesurées, un peu en dedans du bord nominal,
// avec une part de plus pour les grandes pointes (PhotoCraft #16831, #25362). Ovale ou tournée : contour à 50 % de couverture.
double brushRingRadius(double size, double hardness, bool upright);
// Rayon de l'anneau « Pointe pleine taille ». Droite : presque tout le dégradé d'une pointe douce, le bord nominal d'une
// pointe nette, jamais en dedans de l'anneau normal (PhotoCraft #25431). Ovale ou tournée : le bord nominal.
double brushFullRingRadius(double size, double hardness, bool upright);

// Préférences › Curseurs › Curseurs de peinture, dans l'ordre de la page (PhotoCraft, prefs.rs)
enum class PaintingCursor { Standard, Precise, NormalTip, FullSizeTip };
// Contour de la pointe : largeur du halo de l'anneau en points d'écran ; la ligne du milieu en fait le tiers
// (PhotoCraft, OutlineWeight : Fin 1, Normal 2, Gras 2,5, Très gras 3)
double brushOutlineWidth(int weight);

// Ce que montre le pointeur d'un outil de peinture : l'icône de l'outil, la croix précise, la croix simple, l'anneau de la
// pointe normale ou pleine taille, ou rien
enum class BrushPointer { Icon, Precise, Cross, NormalRing, FullRing, Hidden };
struct BrushPointerState {
    PaintingCursor cursor = PaintingCursor::NormalTip;
    bool onlyCrosshairWhilePainting = false;
    bool noCursorWhilePainting = false;
    bool capsLock = false;
    bool stroking = false; // un trait est en cours
    bool aliased = false;  // Crayon, ou Gomme en mode Crayon
    bool block = false;    // Gomme en mode Carré
    bool centre = false;   // la croix au centre de la pointe est demandée
};
// Règles de PhotoCraft (brush_cursor.rs et BrushCursor::painted), dans l'ordre : pas de curseur pendant la peinture ;
// Verr. maj échange Précis et Pointe normale, et donne la croix précise aux autres réglages, sauf au Carré de la Gomme
// et, sous Précis, au Crayon et à la Gomme en mode Crayon (#17697) ; seulement la croix pendant la peinture  ; le Carré
// dont la croix centrale est demandée ne montre que la croix, le Crayon garde son contour (#27044).
BrushPointer brushPointer(const BrushPointerState& s);

} // namespace img

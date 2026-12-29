// Modes de fusion des calques : les 27 modes de Photoshop et les modes importés de Paint.NET
// (formules de la spécification W3C Compositing et de PhotoCraft, crates/color/src/blend.rs).
#pragma once

#include "types.h"

#include <array>

namespace img {

enum class BlendMode : uint8_t {
    Normal,
    Multiply,
    Screen,
    Overlay,
    Darken,
    Lighten,
    ColorDodge,
    ColorBurn,
    HardLight,
    SoftLight,
    Difference,
    Exclusion,
    Add,
    PassThrough, // « Passe-transmission » : groupes seulement (le groupe ne s'isole pas)
    Dissolve,
    LinearBurn,
    DarkerColor,
    LighterColor,
    VividLight,
    LinearLight,
    PinLight,
    HardMix,
    Subtract,
    Divide,
    Hue,
    Saturation,
    Color,
    Luminosity,
    Behind, // « Derrière » : outils de peinture et remplissages seulement (peint sous les pixels existants)
    Clear,  // « Effacer » : outils de peinture et remplissages seulement (rend transparent selon la couverture)
    // Modes importés, absents de la liste de Photoshop. Les identifiants précédents restent ceux des anciens fichiers.
    Reflect,
    Glow,
    Negation,
    Xor,
    PaintNetColorBurn,
    PaintNetColorDodge,
    Count
};

constexpr bool isPaintNetBlend(BlendMode m) { return m >= BlendMode::Reflect && m <= BlendMode::PaintNetColorDodge; }

// Fusionne n pixels source (prémultipliés) sur dst (prémultiplié), avec l'opacité du calque source.
// (x, y) : position du premier pixel dans le document, pour le bruit du mode Fondu (stable par tuiles).
void blendRow(uint8_t* dst, const uint8_t* src, int n, uint8_t opacity, BlendMode mode, int x = 0, int y = 0);

// Comme blendRow, l'alpha de dst gardé (pixels transparents verrouillés) : un pixel à demi transparent prend la couleur que
// prendrait un pixel opaque ; Derrière et Effacer n'y font rien (PhotoCraft #5783)
void blendRowKeep(uint8_t* dst, const uint8_t* src, int n, uint8_t opacity, BlendMode mode, int x = 0, int y = 0);

// Comme blendRow, avec l'opacité de fond (Fond du panneau Calques) en plus de l'opacité : elle se multiplie à
// l'opacité, sauf pour les huit modes spéciaux de Photoshop (densité couleur + et linéaire +, densité couleur -
// et linéaire -, lumière vive et linéaire, mélange maximal, différence) dont elle change le mélange (PhotoCraft,
// psblend::composite_fill)
void blendRowFill(uint8_t* dst, const uint8_t* src, int n, uint8_t opacity, uint8_t fill, BlendMode mode, int x = 0, int y = 0);
bool fillIsSpecial(BlendMode mode);

// « Fondre le texte avec un gamma » (Couleurs…, PhotoCraft psblend::composite_gamma) : un calque de texte se mélange à ce
// qui est dessous en lumière linéaire élevée à 1 / gamma, ce qui éclaircit ses bords crénelés ; 1 mélange les valeurs codées
inline constexpr float kTextGamma = 1.45f, kMaxTextGamma = 3.f;
// Le gamma de Couleurs… (1 : case décochée)
float textBlendGamma();
float textEncode(float v, float gamma);
float textDecode(float v, float gamma);
// blendRowFill pour un calque de texte, dosé par ses masques (cover, n valeurs, ou nullptr)
void blendTextRow(uint8_t* dst, const uint8_t* src, int n, uint8_t opacity, uint8_t fill, BlendMode mode, int x, int y, float gamma, const uint8_t* cover = nullptr);
// Un pixel source (prémultiplié) posé dans un des huit modes spéciaux avec leur règle de Fond : fill (entre 0 et 1) agit
// dans le mélange au lieu d'atténuer le résultat ; keepAlpha : l'alpha du dessous reste, la couleur est celle que
// prendrait un pixel opaque (Remplir et Contour de PhotoCraft, #27894)
void blendPixelFill(uint8_t* dst, const uint8_t* src, float fill, BlendMode mode, bool keepAlpha);

// Les modes qui demandent de la transparence ou de la couleur, refusés sur un masque de fusion (PhotoCraft).
bool needsColorOrTransparency(BlendMode mode);

// Couleur mélangée B(cb, cs) d'un mode (couleurs non prémultipliées, 0 à 1) ; Normal rend cs
std::array<float, 3> blendColors(BlendMode m, const std::array<float, 3>& cb, const std::array<float, 3>& cs);

// Bruit du mode Fondu dans [0, 1), fonction de la position dans le document (repris de PhotoCraft).
float dissolveNoise(int x, int y);

} // namespace img

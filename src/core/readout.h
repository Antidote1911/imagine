// Valeurs montrées d'une couleur du document (panneaux Informations, Couleur, Sélecteur) : RVB, encres par profil, Lab,
// gris, et les deux alertes du sélecteur, hors de l'impression et hors du Web (règles de PhotoCraft).
#pragma once

#include "nativepixels.h"

#include <array>
#include <optional>

namespace img {

// Encres d'un document qui n'est pas en CMJN : l'espace de travail CMJN des Couleurs… ; nullptr : le profil couché
// intégré de color.h
const CmykSpace* workingCmyk();
// Celles d'un document : les siennes en CMJN, sinon l'espace de travail
const CmykSpace* cmykOf(const DocumentColor& c);

// Écarts ΔE (CIE76, Lab D50) au-delà desquels une couleur est hors de l'impression : PICKER_GAMUT_DE du sélecteur de
// PhotoCraft, et le seuil de l'avertissement de couleurs non imprimables employé pour le « ! » du panneau Informations
inline constexpr float kPickerGamut = 3.f, kInfoGamut = 4.f;
// Couleur imprimable la plus proche (aller et retour par les encres) ; vide si rgb s'imprime déjà
std::optional<std::array<float, 3>> nearestPrintable(const std::array<float, 3>& rgb, const CmykSpace* space, float threshold = kPickerGamut);
// Alerte du sélecteur et du panneau Couleur : seulement si la couleur proche s'en écarte de plus d'un pas de 8 bits
std::optional<std::array<float, 3>> printableWarning(const std::array<float, 3>& rgb, const CmykSpace* space);
// Couleur Web : chaque couche sur 0, 51, 102… ; notWebSafe : la plus proche, vide pour une couleur Web
std::array<float, 3> webSafe(const std::array<float, 3>& rgb);
std::optional<std::array<float, 3>> notWebSafe(const std::array<float, 3>& rgb);

// Une couleur du document dans tous les modèles
struct Readout {
    PixelFormat format;
    std::array<float, 3> rgb{};    // nombres RVB, 0 à 1 (document 32 bits : codés en sRVB)
    std::array<float, 3> linear{}; // document 32 bits : lumière linéaire, telle que gardée ; sinon rgb
    std::array<float, 4> cmyk{};   // encre, 0 à 1
    std::array<float, 3> lab{};    // L 0 à 100, a et b signés
    float gray = 0;                // luminosité, 0 noir à 1 blanc ; la valeur même d'un document en gris
    float alpha = 1;
    bool printable = true;         // faux : le « ! » de Photoshop à côté des encres
};
// px : valeurs normalisées du format du document (format.channels() par pixel)
Readout readoutOf(const DocumentColor& c, const float* px);
Readout readoutOfRgb(const std::array<float, 3>& rgb, float alpha = 1, const CmykSpace* space = workingCmyk());
// Moyenne de n pixels, pesée par leur alpha ; vide si tout est transparent
std::optional<Readout> averageReadout(const DocumentColor& c, const float* px, size_t n);

class Document;
// Pipette › Échantillon : les calques qu'elle lit. L'ordre est celui des réglages enregistrés
enum class SampleLayers { All, Current, CurrentAndBelow, CurrentAndBelowNoAdjustments, AllNoAdjustments };
// Le document qui montre ces calques ; vide sans calque actif quand il en faut un. « Calque actif » le montre seul, comme
// s'il était l'unique calque : la couleur sous son masque, sans son opacité ni son mode, même masqué ; un groupe garde son
// masque et, masqué, ne donne rien (PhotoCraft #32943, #32953)
std::optional<Document> sampledDocument(const Document& doc, SampleLayers which);

} // namespace img

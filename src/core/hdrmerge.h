// Fichier › Automatisation › Fusion HDR Pro… (règles de PhotoCraft, crates/algo/src/hdr.rs) : estimation des
// expositions, alignement (bitmaps à seuil médian de Ward), courbe de réponse de l'appareil (Debevec et Malik),
// fusion en radiance linéaire, suppression des fantômes, et conversion en 16 ou 8 bits.
// Pixels RVBA droits dans 0..1 (valeurs encodées d'affichage) ; la radiance est linéaire.
#pragma once

#include "adjust.h"

#include <array>
#include <optional>
#include <utility>
#include <vector>

namespace img::hdr {

using Px = std::array<float, 4>;

// Expositions relatives (facteurs linéaires, la plus sombre vaut 1) estimées sur les images elles-mêmes
std::vector<double> estimateExposures(const std::vector<const std::vector<Px>*>& images);
// Décalage (dx, dy) qui aligne l'image grise img sur reference, cherché jusqu'à 2^levels pixels
std::pair<int, int> mtbOffset(int w, int h, const std::vector<float>& reference, const std::vector<float>& img, int levels);
// Pixels d'échantillon de la courbe de réponse : grille, voisinage uni dans l'exposition moyenne, par intensité
std::vector<size_t> samplePixels(int w, int h, const std::vector<Px>& middle, size_t count);
// Courbe de réponse g(0..255) (log de l'exposition par valeur, g(128) = 0), lissée par lambda ; z[j][i] : valeur de
// l'échantillon i dans l'exposition j
std::vector<double> responseCurve(const std::vector<std::vector<uint8_t>>& z, const std::vector<double>& logDt, double lambda);

struct MergeOptions {
    std::vector<double> exposures; // facteurs linéaires, un par image
    bool removeGhosts = false;
    std::optional<size_t> ghostBase; // l'exposition gardée là où sont les fantômes (vide : la mieux exposée)
};
struct Merged {
    std::vector<Px> px; // radiance linéaire, RVBA droit
    std::array<std::vector<double>, 3> response;
    size_t ghostBase = 0;
    double ghostFraction = 0;
    double stops = 0; // étendue dynamique (centile 1 à 99,9 de la luminance), en IL
};
Merged merge(int w, int h, const std::vector<const std::vector<Px>*>& images, const MergeOptions& options);

// Conversion 16 ou 8 bits de la radiance (valeurs encodées sRVB dans 0..1) : Adaptation locale (base ramenée vers sa
// moyenne), Exposition et gamma, Compression des tons clairs, Égaliser l'histogramme
void toneMap(std::vector<Px>& px, int w, int h, const HdrToning& method);

// Décale une image (les bords libérés sont transparents)
std::vector<Px> shift(const std::vector<Px>& px, int w, int h, int dx, int dy);

} // namespace img::hdr

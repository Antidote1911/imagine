// Rendu de l'appareil photo : une matrice et une courbe des tons calées sur le JPEG que l'appareil a mis dans le fichier RAW
// (PhotoCraft #17780, crates/raw/src/look.rs). C'est une estimation propre à chaque photo, non un profil mesuré.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace img
{
using Rgb3 = std::array<double, 3>;
using Matrix3 = std::array<Rgb3, 3>;

// La courbe des tons d'un décodage : racines carrées de l'entrée et de la sortie, de (0, 0) à (1, 1) ; rien sans courbe
using ToneKnots = std::vector<std::pair<double, double>>;
double toneCurve(const ToneKnots& knots, double linear);
double toneCurveInverse(const ToneKnots& knots, double linear); // la plus basse entrée là où un plat répète la valeur

struct CameraLook {
    Matrix3 matrix{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}}; // du ProPhoto linéaire du développement d'usine à celui de l'appareil
    ToneKnots knots;                                   // racines carrées de l'entrée et de la sortie, de (0, 0) à (1, 1)
    double error = 0, factoryError = 0;                // ΔE moyen avec le JPEG de l'appareil, avec ce rendu puis sans
    Rgb3 apply(const Rgb3& linear) const;
};

// Le JPEG de l'appareil, à l'endroit : w × h × 3 octets sRVB
struct CameraReference {
    int w = 0, h = 0;
    std::span<const uint8_t> rgb;
};
// photo rend un pixel du développement d'usine en ProPhoto linéaire, gain compris. Rien quand le JPEG ne montre pas la même
// image, est en noir et blanc, ou quand le rendu calé ne s'en approche pas assez mieux
std::optional<CameraLook> fitCameraLook(int w, int h, const std::function<Rgb3(int x, int y)>& photo, const CameraReference& reference);
} // namespace img

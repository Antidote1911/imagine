// Interpolation des dégradés de Photoshop (règles de PhotoCraft, crates/io/src/gradient_bake.rs, ajustées sur les
// rendus de Photoshop) : le lissage (0 à 1) mêle l'interpolation linéaire et une spline de Catmull-Rom passant
// par les arrêts ; la méthode choisit l'espace (Classique : sRVB, Linéaire : lumière linéaire, Perceptive :
// Oklab, Lisse : Oklab avec la courbe mesurée de Photoshop 27.11) ; les milieux déplacent le point à 50 % de
// chaque segment. Le résultat : des arrêts serrés à interpoler linéairement.
#pragma once

#include <array>
#include <utility>
#include <vector>

namespace img {

enum class GradientMethod { Perceptual, Linear, Classic, Smooth };

// Couleurs (position 0 à 1, RVB 0 à 1) → arrêts serrés ; rendus tels quels s'ils s'interpolent déjà linéairement
std::vector<std::pair<float, std::array<float, 3>>> bakeGradientColors(std::vector<std::pair<float, std::array<float, 3>>> stops,
                                                                      const std::vector<float>& midpoints, float smoothness,
                                                                      GradientMethod method);
// Opacités (position, 0 à 1) → arrêts serrés
std::vector<std::pair<float, float>> bakeGradientOpacity(std::vector<std::pair<float, float>> stops, const std::vector<float>& midpoints,
                                                        float smoothness, GradientMethod method);

} // namespace img

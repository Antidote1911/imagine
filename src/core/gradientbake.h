// Interpolation des dégradés de Photoshop (règles de PhotoCraft, crates/io/src/gradient_bake.rs, ajustées sur les
// rendus de Photoshop) : le lissage (0 à 1) mêle l'interpolation linéaire et une spline de Catmull-Rom passant
// par les arrêts ; la méthode choisit l'espace (Classique : sRVB, Linéaire : lumière linéaire, Perceptive :
// Oklab, Lisse : Oklab avec la courbe mesurée de Photoshop 27.11) ; les milieux déplacent le point à 50 % de
// chaque segment. Le résultat : des arrêts serrés à interpoler linéairement.
#pragma once

#include <array>
#include <utility>
#include <algorithm>
#include <cmath>
#include <vector>

namespace img {

// Bandes (outil Dégradé seulement, sans code PSD) : chaque arrêt garde sa couleur, alpha compris, jusqu'au suivant
enum class GradientMethod { Perceptual, Linear, Classic, Smooth, Stripes };

// Couleurs (position 0 à 1, RVB 0 à 1) → arrêts serrés ; rendus tels quels s'ils s'interpolent déjà linéairement
std::vector<std::pair<float, std::array<float, 3>>> bakeGradientColors(std::vector<std::pair<float, std::array<float, 3>>> stops,
                                                                      const std::vector<float>& midpoints, float smoothness,
                                                                      GradientMethod method);
// Opacités (position, 0 à 1) → arrêts serrés
std::vector<std::pair<float, float>> bakeGradientOpacity(std::vector<std::pair<float, float>> stops, const std::vector<float>& midpoints,
                                                        float smoothness, GradientMethod method);


// Bandes : chaque arrêt garde sa valeur jusqu'au suivant, en marches franches. De combien la marche tombe avant l'arrêt suivant ; au-delà de tous les pixels du segment (le dernier pixel
// d'un tracé de 600 px est à t = 0,9992), la couleur suivante commence après la fin du segment (PhotoCraft, #12004)
inline constexpr float kStripeStep = 1e-4f;

template <class T> std::vector<std::pair<float, T>> stripeStops(std::vector<std::pair<float, T>> stops)
{
    std::erase_if(stops, [](const auto& s) { return !std::isfinite(s.first); });
    std::stable_sort(stops.begin(), stops.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    if (stops.size() < 2) return stops;
    std::vector<std::pair<float, T>> out;
    for (size_t i = 0; i + 1 < stops.size(); ++i) {
        out.push_back(stops[i]);
        out.emplace_back(std::max(stops[i + 1].first - kStripeStep, stops[i].first), stops[i].second);
    }
    out.emplace_back(std::max(stops.back().first - kStripeStep, 0.0f), stops.back().second);
    return out;
}

} // namespace img

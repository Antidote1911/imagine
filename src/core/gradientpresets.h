// Dégradés prédéfinis (panneau Dégradés, sélecteur de l'outil Dégradé), repris de PhotoCraft : groupes dans
// l'ordre de Photoshop (Basiques, puis les familles de teintes, Nuages, Irisés, Pastels, Neutres) ; les couleurs
// sont celles de PhotoCraft, pas celles des fichiers de Photoshop.
#pragma once

#include "gradientbake.h"

#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace img {

// Dégradé de bruit de l'éditeur : des bandes de couleur au hasard, entre deux bornes par composante. Photoshop ne publie pas son
// calcul ; celui d'Imagine donne d'autres couleurs pour les mêmes réglages.
struct NoiseGradient {
    enum class Model { Rgb, Hsb, Lab };
    float roughness = 0.5f; // Rugosité, 0 à 1
    Model model = Model::Rgb;
    bool restrictColors = false; // pas de couleur trop vive
    bool transparency = false;   // l'opacité varie aussi
    int seed = 0;
    std::array<float, 3> low{0, 0, 0}, high{1, 1, 1}; // bornes de chaque composante, 0 à 1
    bool operator==(const NoiseGradient&) const = default;
};

struct GradientPreset {
    enum class Source { Foreground, Background, Rgb };
    struct ColorStop {
        float location = 0; // 0 à 1
        Source source = Source::Rgb;
        bool operator==(const ColorStop&) const = default;
        std::array<float, 3> rgb{}; // 0 à 1, pour Source::Rgb
    };
    std::string name;
    std::vector<ColorStop> colors;                 // triés par position
    std::vector<std::pair<float, float>> opacity;  // (position, opacité 0 à 1) ; vide : opaque
    // Éditeur de dégradé : milieu de chaque segment (0,05 à 0,95 ; absent : au milieu) et Lissage (0 à 1 ; 0, comme
    // les dégradés de PhotoCraft : interpolation linéaire)
    std::vector<float> colorMidpoints{}, opacityMidpoints{};
    float smoothness = 0;
    // Dossiers d'un .grd importé sous le sous-groupe (le plus extérieur d'abord) : gardés pour l'export
    std::vector<std::string> folder{};
    std::optional<NoiseGradient> noise{}; // les arrêts en viennent (drawNoise)
    bool operator==(const GradientPreset&) const = default;
};

class ColorTransform;

struct GradientGroup {
    bool operator==(const GradientGroup&) const = default;
    std::string name;
    std::vector<GradientPreset> items;
    std::vector<GradientGroup> subgroups{}; // dessinés avant les dégradés du groupe (dossiers d'un .grd importé)
};

// Les arrêts de g.noise : les mêmes pour les mêmes réglages
void drawNoise(GradientPreset& g);

std::vector<GradientGroup> builtinGradients();
// Le groupe « Dégradés hérités » et ses onze sous-groupes, dans l'ordre et aux tailles de Photoshop (PhotoCraft #17550) ; le
// menu du panneau l'ajoute à la fin de la bibliothèque
GradientGroup legacyGradients();

// Arrêts prêts à peindre : (position, couleur droite RVBA de 0 à 1), avec les couleurs de premier plan et
// d'arrière-plan données (RVB de 0 à 1)
using GradientStops = std::vector<std::pair<float, std::array<float, 4>>>;
// Comment l'opacité avance entre deux arrêts : celle d'un calque ou d'un effet, celle de l'outil Dégradé (la courbe mesurée
// de Lisse, en ligne droite pour les autres méthodes ; PhotoCraft #12010), ou celle de l'outil sur un masque (#18670)
enum class GradientFade { Layer, Tool, ToolMask };
// method : la méthode d'interpolation (Classique, sans lissage ni milieux : les arrêts tels quels)
GradientStops resolveGradient(const GradientPreset& g, std::array<float, 3> foreground, std::array<float, 3> background,
                              GradientMethod method = GradientMethod::Classic, GradientFade fade = GradientFade::Layer);
// Dégradé de l'outil (cuit à Lissage 100 %) dans la couche Gris d'un document en niveaux de gris 8 ou 16 bits, arrêts
// opaques en mode Normal (PhotoCraft #17542) : les couleurs deviennent d'abord des gris (tones : ceux d'Édition › Remplir,
// #32934 ; sans lui, Rec. 601, comme une couleur peinte), puis Lisse et Perceptive suivent les courbes mesurées sur Photoshop entre ces gris
GradientStops grayToolGradient(const GradientPreset& g, std::array<float, 3> foreground, std::array<float, 3> background, GradientMethod method,
                               const ColorTransform* tones = nullptr);
// Dégradé de l'outil sur les pixels d'un document en gris (PhotoCraft #32934). Classique et Rayures mélangent les gris des
// couleurs ; Lisse, Perceptive et Linéaire mélangent les couleurs, dont chacune prend ensuite son gris. grayChannel : les
// courbes mesurées de grayToolGradient, pour des arrêts gris ou une méthode qui mélange les gris
GradientStops tonedToolGradient(const GradientPreset& g, std::array<float, 3> foreground, std::array<float, 3> background, GradientMethod method,
                                const ColorTransform& tones, bool grayChannel);
// Couleur du dégradé à la position t (0 à 1)
std::array<float, 4> sampleGradient(const GradientStops& stops, float t);

} // namespace img

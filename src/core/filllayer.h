// Calques de remplissage de Photoshop : couleur unie, dégradé, motif. Le calque n'a pas de
// pixels ; son contenu est calculé à la fusion, sur tout le document, puis dosé par son masque.
#pragma once

#include "exactinks.h"
#include "gradientbake.h"
#include "gradientpresets.h"

#include "types.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace img {

struct Layer;

struct DocumentColor;
struct PixelClip;

enum class GradientType : uint8_t { Linear, Radial, Angle, Reflected, Diamond };

constexpr bool hasGradientRatio(GradientType style) { return style == GradientType::Radial || style == GradientType::Diamond; }
constexpr float kMaxGradientRatio = 20;
constexpr float validGradientRatio(double ratio) { return ratio >= 1 && ratio <= kMaxGradientRatio ? static_cast<float>(ratio) : 1.f; }

struct FillContent {
    enum class Kind : uint8_t { Solid, Gradient, Pattern };
    Kind kind = Kind::Solid;
    std::array<float, 3> color{};                                     // couleur unie (0 à 1)
    std::vector<std::pair<float, std::array<float, 3>>> stops{};      // dégradé : arrêts de couleur
    ExactInks inks{};                                                 // celles de color et des arrêts, quand ils en ont
    // Éditeur de dégradé : milieux, Lissage, Méthode (par défaut : Classique sans lissage, comme PhotoCraft)
    std::vector<float> midpoints{};
    // Arrêts de transparence (position, opacité de 0 à 1) et leurs milieux ; vide : opaque
    std::vector<std::pair<float, float>> opacity{};
    std::vector<float> opacityMidpoints{};
    float smoothness = 0;
    GradientMethod method = GradientMethod::Classic;
    GradientType style = GradientType::Linear;
    float angle = 90; // degrés, sens inverse des aiguilles d'une montre (Photoshop : 90°)
    float scale = 1;  // Échelle (1 = 100 %)
    float aspectRatio = 1; // rapport des rayons du dégradé radial ou en losange (1 à 20)
    float offsetX = 0, offsetY = 0; // dégradé : son centre, écarté de celui du cadre (fraction de la largeur, de la hauteur)
    bool reverse = false;
    bool dither = false;
    bool align = true; // « Aligner sur le calque » : le cadre est la zone que montre le masque
    // Motif : ses pixels (prémultipliés), à l'échelle scale, répétés depuis le coin du calque (align : « Lier au
    // calque ») ou l'origine du document, décalés de patternX, patternY et tournés de patternAngle degrés (sens inverse
    // des aiguilles d'une montre)
    float patternAngle = 0, patternX = 0, patternY = 0;
    std::string patternName{};
    int patternWidth = 0, patternHeight = 0; // NOLINT
    std::vector<uint8_t> patternPixels{};
    std::shared_ptr<const PixelClip> patternExact{}; // ses valeurs exactes (Pattern::exact)
};

// Le dégradé prend les arrêts, la transparence et le lissage d'un dégradé prédéfini, et l'inverse
void setFillGradient(FillContent& f, const GradientPreset& preset, std::array<float, 3> foreground, std::array<float, 3> background);
GradientPreset fillGradientPreset(const FillContent& f);
// Un calque Dégradé d'un document en gris 8 ou 16 bits prend, pour chaque couleur, le gris qu'Édition › Remplir pose, au
// niveau entier ; before : le dégradé modifié, dont les couleurs gardent leur gris (PhotoCraft #32934). Rien ailleurs
void toneFillGradient(FillContent& f, const DocumentColor& c, const FillContent* before = nullptr);

// L'image entière tourne, se retourne ou change de proportions (partie linéaire a, b, c, d) : l'angle et le centre des dégradés d'un
// calque, fond et contour de forme compris, la suivent (PhotoCraft #9239)
void turnGradients(Layer& l, double a, double b, double c, double d);

// Calque de motif non lié, à 100 %, sans décalage et tourné d'un quart de tour (±90°) : le pixel du motif que montre le
// pixel (x, y) du document. La grille tourne autour de son premier pixel ; selon la parité des côtés, un axe de longueur
// paire montre deux fois le premier pixel du motif et jamais le dernier (PhotoCraft #25836, #26332). Rien pour les autres
std::optional<std::array<int, 2>> quarterTurnTexel(const FillContent& f, int x, int y);

// Position (0 à 1) d'un dégradé de remplissage au centre du pixel (x, y), cadre frame (règles de PhotoCraft,
// mesurées sur Photoshop : extrémités du linéaire et du réfléchi calées sur des pixels entiers)
// overlay : celle d'une Incrustation en dégradé, dont le centre tombe sur un pixel quand la largeur et la hauteur du
// cadre sont paires
float fillGradientPosition(const FillContent& f, Rect frame, float x, float y, bool overlay = false);
// Simuler : l'écart ajouté au pixel (x, y), en niveaux (−0,5 à 0,5)
float fillDither(int x, int y);
// Pixels prémultipliés opaques du remplissage sur une ligne du document (count pixels depuis x, y)
// shape : fond ou contour d'une forme, dont la transparence garde la courbe partagée (bakeFillOpacity)
void renderFillRow(const FillContent& f, Rect frame, int x, int y, int count, uint8_t* out, bool shape = false);

// Arrêts d'un dégradé Classique sans lissage, chaque milieu devenu un arrêt : l'interpolation reste celle des valeurs données
template <class T> void splitMidpoints(std::vector<std::pair<float, T>>& stops, const std::vector<float>& midpoints)
{
    std::stable_sort(stops.begin(), stops.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<std::pair<float, T>> out;
    for (size_t i = 0; i < stops.size(); ++i) {
        if (const float m = i && i <= midpoints.size() ? std::clamp(midpoints[i - 1], 0.05f, 0.95f) : 0.5f; std::abs(m - 0.5f) >= 1e-6f) {
            const auto& [p0, c0] = stops[i - 1];
            const auto& [p1, c1] = stops[i];
            T half{};
            for (size_t k = 0; k < half.size(); ++k) half[k] = (c0[k] + c1[k]) / 2;
            out.emplace_back(p0 + (p1 - p0) * m, half);
        }
        out.push_back(stops[i]);
    }
    stops = std::move(out);
}

std::vector<uint8_t> encodeFill(const FillContent& f);
std::optional<FillContent> decodeFill(const uint8_t* data, size_t size);

} // namespace img

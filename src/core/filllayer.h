// Calques de remplissage de Photoshop : couleur unie, dégradé, motif. Le calque n'a pas de
// pixels ; son contenu est calculé à la fusion, sur tout le document, puis dosé par son masque.
#pragma once

#include "gradientbake.h"

#include "types.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace img {

enum class GradientType : uint8_t { Linear, Radial, Angle, Reflected, Diamond };

struct FillContent {
    enum class Kind : uint8_t { Solid, Gradient, Pattern };
    Kind kind = Kind::Solid;
    std::array<float, 3> color{};                                     // couleur unie (0 à 1)
    std::vector<std::pair<float, std::array<float, 3>>> stops{};      // dégradé : arrêts de couleur
    // Éditeur de dégradé : milieux, Lissage, Méthode (par défaut : Classique sans lissage, comme PhotoCraft)
    std::vector<float> midpoints{};
    float smoothness = 0;
    GradientMethod method = GradientMethod::Classic;
    GradientType style = GradientType::Linear;
    float angle = 90; // degrés, sens inverse des aiguilles d'une montre (Photoshop : 90°)
    float scale = 1;  // Échelle (1 = 100 %)
    bool reverse = false;
    bool dither = false;
    bool align = true; // « Aligner sur le calque » : le cadre est la zone que montre le masque
    // Motif : ses pixels (prémultipliés), répétés depuis l'origine du document, à l'échelle scale
    std::string patternName{};
    int patternWidth = 0, patternHeight = 0; // NOLINT
    std::vector<uint8_t> patternPixels{};
};

// Position (0 à 1) d'un dégradé de remplissage au centre du pixel (x, y), cadre frame (règles de PhotoCraft,
// mesurées sur Photoshop : extrémités du linéaire et du réfléchi calées sur des pixels entiers)
float fillGradientPosition(const FillContent& f, Rect frame, float x, float y);
// Pixels prémultipliés opaques du remplissage sur une ligne du document (count pixels depuis x, y)
void renderFillRow(const FillContent& f, Rect frame, int x, int y, int count, uint8_t* out);

std::vector<uint8_t> encodeFill(const FillContent& f);
std::optional<FillContent> decodeFill(const uint8_t* data, size_t size);

} // namespace img

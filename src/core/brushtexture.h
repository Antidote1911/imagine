// Texture et Forme double du pinceau : motifs en gris, modes qui les combinent à la couverture (règles et mesures de
// PhotoCraft, crates/paint/src/render.rs, procedural.rs et brush.rs).
#pragma once

#include "brushtip.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace img {

struct Pattern;

// Modes des pages Texture et Forme double, dans l'ordre de Photoshop
enum class MaskMode : uint8_t { Multiply, Subtract, Darken, Overlay, ColorDodge, ColorBurn, LinearBurn, HardMix, LinearHeight, Height };
// Motifs calculés
enum class BrushPatternStyle : uint8_t { Paper, Canvas, Noise, Dots, Wash };

// Motif d'une texture : calculé (style, côté, graine), ou les gris d'un motif de la bibliothèque
struct BrushPattern {
    BrushPatternStyle style = BrushPatternStyle::Paper;
    int size = 128;
    uint32_t seed = 1;
    std::shared_ptr<const BrushTip> tile{}; // non nul : ces gris-là
    std::string id{};                       // identifiant du motif de la bibliothèque d'où ils viennent
    std::string name{};
    bool operator==(const BrushPattern&) const = default;
};

// Couverture v (0 à 1) combinée à la valeur t du motif ou de la seconde pointe, à la profondeur d. Un masque n'ajoute
// jamais de peinture là où il n'y en a pas.
float maskCombine(MaskMode mode, float v, float t, float d);
// Forme double : Mélange maximal et Hauteur linéaire suivent les mesures de Photoshop
float dualCombine(MaskMode mode, float v, float t);
// Texture : Soustraction, Densité couleur −, Densité couleur +, hauteurs et Mélange maximal suivent Photoshop.
// plainTip : pointe nette, crénelée ou échantillonnée
float textureCombine(MaskMode mode, float v, float t, float d, bool plainTip);
// Valeur v du motif après Luminosité (−1 à 1 pour −150 à 150), Contraste (−1 à 1) et Inverser
float textureLevel(float v, float brightness, float contrast, bool invert);

// Bruit de valeurs, périodique sur period mailles, et sa somme sur plusieurs octaves (cells mailles sur size pixels à la
// première) ; 0 à 1
float valueNoise(float x, float y, int period, uint64_t salt);
float fractalNoise(float x, float y, float size, int cells, int octaves, uint64_t salt);
// Un motif calculé, size × size valeurs de 0 à 1 (size ramené entre 8 et 1024)
std::vector<float> proceduralPattern(BrushPatternStyle style, int size, uint32_t seed);
// Les gris d'un motif de la bibliothèque : luminance, 256 pixels de côté au plus
BrushPattern brushPatternFrom(const Pattern& pattern);

// Le motif prêt à lire, répété depuis l'origine du document
class TextureImage {
public:
    TextureImage(const BrushPattern& pattern, float scale, float brightness, float contrast, bool invert);
    bool empty() const { return w_ <= 0; }
    float at(int x, int y) const
    {
        const auto wrap = [](int v, int n) {
            v %= n;
            return v < 0 ? v + n : v;
        };
        if (scale_ == 1) return data_[static_cast<size_t>(wrap(y, h_)) * static_cast<size_t>(w_) + static_cast<size_t>(wrap(x, w_))];
        const float fx = (static_cast<float>(x) + 0.5f) / scale_ - 0.5f, fy = (static_cast<float>(y) + 0.5f) / scale_ - 0.5f;
        int x0 = static_cast<int>(fx), y0 = static_cast<int>(fy);
        x0 -= static_cast<float>(x0) > fx;
        y0 -= static_cast<float>(y0) > fy;
        const float tx = fx - static_cast<float>(x0), ty = fy - static_cast<float>(y0);
        const int xa = wrap(x0, w_), xb = xa + 1 == w_ ? 0 : xa + 1, ya = wrap(y0, h_), yb = ya + 1 == h_ ? 0 : ya + 1;
        const float* r0 = &data_[static_cast<size_t>(ya) * static_cast<size_t>(w_)];
        const float* r1 = &data_[static_cast<size_t>(yb) * static_cast<size_t>(w_)];
        const float a = r0[xa] + (r0[xb] - r0[xa]) * tx, b = r1[xa] + (r1[xb] - r1[xa]) * tx;
        return a + (b - a) * ty;
    }

private:
    int w_ = 0, h_ = 0;
    float scale_;
    std::vector<float> data_;
};

} // namespace img

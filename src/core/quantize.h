// Réduction des couleurs pour Image › Mode › Couleurs indexées et Bitmap : palettes (exacte, système, Web, uniforme,
// perceptive, sélective, adaptative), couleurs imposées, tramage (diffusion, motif, bruit) et passage au noir et blanc.
// Mêmes calculs que PhotoCraft (crates/algo/src/quantize.rs), en simple précision, pour donner les mêmes pixels.
// Pixels RVBA droits de 0 à 1, ligne par ligne.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace img {

using Rgb8 = std::array<uint8_t, 3>;
using RgbaF = std::array<float, 4>;

enum class PaletteKind : uint8_t { Exact, SystemMac, SystemWindows, Web, Uniform, Perceptual, Selective, Adaptive };
enum class ForcedColors : uint8_t { None, BlackWhite, Primaries, Web };
enum class DitherKind : uint8_t { None, Diffusion, Pattern, Noise };

std::vector<Rgb8> webPalette();     // les 216 couleurs Web
std::vector<Rgb8> macPalette();     // palette système de Mac OS
std::vector<Rgb8> windowsPalette(); // palette système de Windows
std::vector<Rgb8> uniformPalette(size_t n);

// Palette de colors couleurs (2 à 256), couleurs imposées d'abord. Vide, avec error, si Exacte ne suffit pas.
std::vector<Rgb8> buildPalette(const std::vector<RgbaF>& px, PaletteKind kind, int colors, ForcedColors forced, std::string* error = nullptr);
// Donne à chaque pixel son entrée de la palette (px réécrit) et rend les index. transparent (−1 : aucune) : entrée des
// pixels dont l'alpha est sous 0,5. amount (0 à 1) : force du tramage.
std::vector<uint8_t> quantize(std::vector<RgbaF>& px, int w, const std::vector<Rgb8>& palette, DitherKind dither, float amount, int transparent);

// Seuil de la matrice de Bayer 8 × 8, de −0,5 à 0,5
float bayer8(int x, int y);
// Bruit de tramage d'une position, de 0 à 1 (1 exclu)
float ditherNoise(int x, int y);

enum class BitmapMethod : uint8_t { Threshold, Pattern, Diffusion, Halftone, CustomPattern };
enum class HalftoneShape : uint8_t { Round, Diamond, Ellipse, Line, Square, Cross };
struct BitmapScreen {
    BitmapMethod method = BitmapMethod::Diffusion;
    float cell = 5.6f; // trame : côté d'une cellule en pixels
    float angle = 45;  // en degrés
    HalftoneShape shape = HalftoneShape::Round;
    std::vector<float> thresholds; // motif personnalisé (patternThresholds), pw × ph
    int pw = 0, ph = 0;
    // Diffusion : un bruit ajouté aux gris, comme Image › Mode › Bitmap, pour un aplat grenu plutôt que des damiers et des
    // chenilles ; le noir et le blanc n'en prennent pas (#28984)
    bool grain = false;
    uint32_t seed = 11; // du bruit ; un tirage neuf à chaque conversion faite au menu (PhotoCraft #31666)
};
// Gris (0 à 1) vers 0 ou 1
void toBitmap(std::vector<float>& gray, int w, const BitmapScreen& s);
// Seuils d'un motif personnalisé d'après sa clarté : ses pixels classés, le plus clair blanchit en premier
std::vector<float> patternThresholds(const std::vector<float>& lightness);

} // namespace img

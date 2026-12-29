// Peinture dans les valeurs exactes d'un document 16 ou 32 bits, CMJN, Lab ou gris : remplissages, dégradé, pinceau,
// gomme (règles de PhotoCraft : pixel_fill::blend_tile, paint::composite_area, retouch::over_native).
#pragma once

#include "blend.h"
#include "nativepixels.h"

#include <mutex>
#include <optional>

namespace img {

// Ce qui change d'un outil à l'autre dans le mélange d'un pixel
enum class PaintMix : uint8_t {
    Fill,     // Remplir, Contour, Pot de peinture : le mélange passe par le RVB, sauf une couleur pleine, posée telle quelle, et Normal en Lab
    Gradient, // Dégradé : comme Fill, mais sur les encres en CMJN, et sans borne en RVB 32 bits
    Brush,    // Pinceau : Normal se mélange sur les couches mêmes du document
};

// Les valeurs de cette couleur codées en sRVB, celles que garde un calque : sans borne si elle porte les siennes
std::array<float, 3> codedRgb(const ToolColor& c);

// Une couleur à peindre, alpha droit : en RVB du document (un mode de fusion la mélange telle que choisie, même hors des
// encres) et en valeurs de ses couches
struct PaintColor {
    std::array<float, 4> rgba{}; // linéaire dans un document linéaire
    std::array<float, 5> native{};
    // Ce que prend un pixel couvert en entier, quand ce n'est pas native : les niveaux d'un document Lab 8 bits (lab8Levels)
    std::optional<std::array<float, 3>> covered{};
    bool picked = false; // encres choisies par l'outil (keepInk) : Normal se mélange alors sur elles
    static PaintColor of(const DocumentColor& c, const std::array<float, 4>& documentRgba);
    static PaintColor fromSrgb(const DocumentColor& c, const std::array<float, 4>& srgb);
    static PaintColor fromTool(const DocumentColor& c, const ToolColor& color);
    static PaintColor fromProxy(const DocumentColor& c, Rgba8 premultiplied);
};
// Un pixel Lab 8 bits que couvrent le Crayon ou Edition › Remplir à 100 % (#28550) : la couleur passe par 15 bits, puis son
// niveau est coupé dans la moitié haute et arrondi au-dessous. Sans effet dans les autres documents.
void lab8Levels(const DocumentColor& c, PaintColor& color);
// Le niveau que doit avoir un pixel pour que l'Effacement automatique du Crayon y reconnaisse la couleur : le plus proche
std::array<uint8_t, 3> lab8Nearest(const PaintColor& color);
// Un pixel Lab 8 ou 16 bits a-t-il ces niveaux ? En 16 bits, environ 128 pas en partagent un (#32220)
bool lab8Matches(SampleType sample, const float* px, const std::array<uint8_t, 3>& levels);
// Les couches ciblées (un bit chacune) du pixel px portent-elles la couleur, telle que le document la garde ? (PhotoCraft #28558)
bool componentsMatch(const DocumentColor& c, const float* px, const PaintColor& color, unsigned components);
// src peint sur px (valeurs du document, alpha droit) à la couverture k ; Fondu se décide avant
void paintPixel(const DocumentColor& c, float* px, const PaintColor& src, float k, BlendMode mode, bool keepAlpha, PaintMix mix);
// Remplir et Contour dans un des huit modes à règle de Fond : fill (opacité × couverture, sous 1) entre dans le mélange ;
// keepAlpha : l'alpha de px reste, la couleur est celle que prendrait un pixel opaque (PhotoCraft #27894)
void paintPixelFill(const DocumentColor& c, float* px, const PaintColor& src, float fill, BlendMode mode, bool keepAlpha, PaintMix mix = PaintMix::Fill);
// Produit du Crayon dans un document CMJN ou Lab : les valeurs mêmes des couches se mélangent, sans passer par le RVB, sur l'image
// ou des couches ciblées (PhotoCraft #28564, #32735). one : une seule couche, où a et b sont aussi de simples produits
void paintPixelMultiply(const DocumentColor& c, float* px, const PaintColor& src, float k, bool keepAlpha, bool one = false);
// px va vers to (alpha compris), en prémultiplié
void mixPixel(const DocumentColor& c, float* px, const float* to, float k);

// Écriture pixel par pixel dans une tuile, valeurs exactes et image affichable ensemble : le pinceau n'a ainsi pas à
// refaire la tuile à chaque tampon. La tuile est créée si elle manque.
class NativeTileWriter {
public:
    // lock : d'autres fils préparent en même temps d'autres tuiles de b
    NativeTileWriter(TileBuffer& b, const DocumentColor& c, int tx, int ty, std::mutex* lock = nullptr);
    void set(int x, int y, const float* px); // (x, y) dans la tuile
    void setRow(int x, int y, int n, const float* px); // n pixels vers la droite
    const NativePixels& pixels() const { return *native_; }

private:
    const DocumentColor& c_;
    Tile* tile_;
    NativePixels* native_;
};

// Mélange sur les encres (v = 1 − encre) : les modes séparables couche par couche ; Teinte, Saturation et Couleur gardent
// le noir du dessous, Luminosité celui de la source (PhotoCraft, blend_inks)
std::array<float, 4> blendInks(BlendMode m, const std::array<float, 4>& cb, const std::array<float, 4>& cs);

} // namespace img

// Peinture dans les valeurs exactes d'un document 16 ou 32 bits, CMJN, Lab ou gris : remplissages, dégradé, pinceau,
// gomme (règles de PhotoCraft : pixel_fill::blend_tile, paint::composite_area, retouch::over_native).
#pragma once

#include "blend.h"
#include "nativepixels.h"

#include <optional>

namespace img {

// Ce qui change d'un outil à l'autre dans le mélange d'un pixel
enum class PaintMix : uint8_t {
    Fill,     // Remplir, Contour, Pot de peinture : le mélange passe par le RVB, sauf une couleur pleine, posée telle quelle
    Gradient, // Dégradé : comme Fill, mais sur les encres en CMJN, et sans borne en RVB 32 bits
    Brush,    // Pinceau : Normal se mélange sur les couches mêmes du document
};

// Une couleur d'outil : l'image 8 bits qu'en montre le document et, dans un document en lumière linéaire, ses valeurs
// mêmes, sans borne (sélecteur de couleurs d'un document 32 bits, PhotoCraft exactRgb)
struct ToolColor : Rgba8 {
    std::optional<std::array<float, 3>> light;
    ToolColor(Rgba8 c = {}, std::optional<std::array<float, 3>> values = {}) : Rgba8(c), light(values) {}
    ToolColor(uint8_t red, uint8_t green, uint8_t blue, uint8_t alpha) : Rgba8{red, green, blue, alpha} {}
};

// Une couleur à peindre, alpha droit : en RVB du document (un mode de fusion la mélange telle que choisie, même hors des
// encres) et en valeurs de ses couches
struct PaintColor {
    std::array<float, 4> rgba{}; // linéaire dans un document linéaire
    std::array<float, 5> native{};
    bool picked = false; // encres choisies par l'outil (keepInk) : Normal se mélange alors sur elles
    static PaintColor of(const DocumentColor& c, const std::array<float, 4>& documentRgba);
    static PaintColor fromSrgb(const DocumentColor& c, const std::array<float, 4>& srgb);
    static PaintColor fromTool(const DocumentColor& c, const ToolColor& color);
    static PaintColor fromProxy(const DocumentColor& c, Rgba8 premultiplied);
};
// src peint sur px (valeurs du document, alpha droit) à la couverture k ; Fondu se décide avant
void paintPixel(const DocumentColor& c, float* px, const PaintColor& src, float k, BlendMode mode, bool keepAlpha, PaintMix mix);
// px va vers to (alpha compris), en prémultiplié
void mixPixel(const DocumentColor& c, float* px, const float* to, float k);

// Écriture pixel par pixel dans une tuile, valeurs exactes et image affichable ensemble : le pinceau n'a ainsi pas à
// refaire la tuile à chaque tampon. La tuile est créée si elle manque.
class NativeTileWriter {
public:
    NativeTileWriter(TileBuffer& b, const DocumentColor& c, int tx, int ty);
    void set(int x, int y, const float* px); // (x, y) dans la tuile

private:
    const DocumentColor& c_;
    Tile* tile_;
    NativePixels* native_;
};

} // namespace img

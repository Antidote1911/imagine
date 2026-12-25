// Contour des calques de forme (barre d'options des outils de forme : Contour, épaisseur, Options de contour), comme
// Photoshop ; modèle de PhotoCraft (crates/doc/src/vector.rs, ShapeStroke). Le contour est peint par-dessus le fond
// de la forme ; Intérieur et Extérieur le placent d'un seul côté du tracé.
#pragma once

#include "exactinks.h"
#include "path.h"
#include "types.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace img {

enum class StrokeAlign : uint8_t { Inside, Center, Outside };
enum class LineCap : uint8_t { Butt, Round, Square };
enum class LineJoin : uint8_t { Miter, Round, Bevel };

struct FillContent;

struct ShapeStroke {
    float width = 1;                        // px
    std::array<float, 3> color{0, 0, 0};    // 0..1
    ExactInks inks;                         // celles de color, quand elle en a
    float opacity = 1;
    StrokeAlign align = StrokeAlign::Inside; // Photoshop : Intérieur par défaut
    LineCap cap = LineCap::Butt;
    LineJoin join = LineJoin::Miter;
    float miterLimit = 100;   // multiple de la demi-épaisseur (Photoshop : 100, toujours en onglet en pratique)
    std::vector<float> dashes; // tirets et espaces, en multiples de l'épaisseur ; vide : trait plein
    float dashOffset = 0;
    std::shared_ptr<const FillContent> paint; // dégradé ou motif, sinon color
    bool operator==(const ShapeStroke&) const = default;
};

// Le fond d'un nouveau calque de forme : un dégradé, rien, ou à défaut une couleur unie
struct ShapeFill {
    std::shared_ptr<const FillContent> paint;
    bool none = false;
};

// Les pointillés de la liste de Photoshop : trait plein, tirets, points
std::vector<float> strokeDashes(int preset);

// Couverture (0..1) du contour de path sur le rectangle r, ligne par ligne
std::vector<float> strokeCoverage(const Path& path, const ShapeStroke& s, Rect r);
// Même grille de 255 échantillons par pixel que le masque vectoriel en RVB 8 bits.
std::vector<float> strokeCoverage8(const Path& path, const ShapeStroke& s, Rect r);
// Les polygones, tous dans le même sens, dont la réunion est le trait d'une ligne brisée (extrémités, angles et épaisseur de
// s) ; pattern : tirets et espaces en longueurs, en nombre pair, ou vide pour un trait plein
std::vector<std::vector<PathPoint>> strokePieces(const std::vector<PathPoint>& line, bool closed, const ShapeStroke& s, const std::vector<double>& pattern, double offset);
// Rectangle (x0, y0, x1, y1) hors duquel cette couverture est nulle ; rien pour un contour sans surface ou des points infinis.
// far : sans tracer le contour, d'après les points du tracé et la limite des onglets ; plus vite, mais plus large
std::optional<std::array<double, 4>> strokeBounds(const Path& path, const ShapeStroke& s, bool eightBit, bool far);
// Distance au tracé que le contour peut atteindre
float strokeReach(const ShapeStroke& s);

std::vector<uint8_t> encodeStroke(const ShapeStroke& s);
std::optional<ShapeStroke> decodeStroke(const uint8_t* data, size_t size);

} // namespace img

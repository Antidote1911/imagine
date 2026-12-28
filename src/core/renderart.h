// Filtre › Rendu › Flamme, Cadre photo et Arbre (portage de PhotoCraft, crates/algo/src/render2.rs) : chaque
// rendu change ses réglages en une liste de primitives vectorielles adoucies (capsules effilées et ellipses
// dégradées, fusionnées en mode normal, additif ou éclaircir), que composite() pose sur un calque, mêlées par la
// sélection. Les formes sont celles de PhotoCraft (branches récursives pour les arbres, brins de flamme
// turbulents, ornements le long du bord du cadre).
#pragma once

#include "filter.h"
#include "types.h"

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace img {

class Mask;
struct Layer;

namespace art {

using Pt = std::pair<float, float>;
using Rgba = std::array<float, 4>; // sRGB non prémultiplié, 0..1

enum class PrimBlend : uint8_t { Normal, Add, Lighten };

struct Prim {
    bool capsule = true;
    // Capsule : segment de a à b, rayon de ra à rb ; ellipse : centre a, rayons ra × rb, tournée de angle
    Pt a, b;
    float ra = 0, rb = 0, angle = 0;
    Rgba c0{}, c1{}; // couleur au début et à la fin (capsule), au centre et au bord (ellipse)
    float soft = 1;  // flou du bord en pixels
    PrimBlend blend = PrimBlend::Normal;
    bool operator==(const Prim&) const = default;
};

// Lignes brisées d'un tracé, en pixels du document
using Polylines = std::vector<std::vector<Pt>>;

// ------------------------------------------------------------------ Flamme
enum class FlameType : uint8_t { OneAlongPath, MultipleAlongPath, MultiplePathDirections, MultipleVariousLength, CandleLight, MultipleOneDirection };
enum class FlameStyle : uint8_t { Normal, Violent, Flat };
enum class FlameShape : uint8_t { Parallel, ToCenter, Spread, Oval, Pointed };

struct FlameSpec {
    FlameType type = FlameType::OneAlongPath;
    float length = 150;
    bool randomizeLength = false;
    float width = 40;
    float angle = 0; // degrés, 0 : vers le haut, sens horaire
    float interval = 60;
    bool adjustIntervalForLoops = true;
    bool customColor = false;
    Rgba color{1, 0.5f, 0, 1};
    float turbulent = 25, jag = 25, opacity = 75, flameLines = 20, bottomAlignment = 20;
    FlameStyle style = FlameStyle::Normal;
    FlameShape shape = FlameShape::Parallel;
    bool randomizeShapes = false;
    uint32_t seed = 0;
    uint32_t quality = 2; // 0 brouillon … 4 très élevée
};
std::vector<Prim> flame(const FlameSpec& spec, const Polylines& paths);
// Tracé suivi quand le document n'en a pas : un arc doux en bas de la zone de travail
std::vector<Pt> defaultFlamePath(Rect canvas);

// ------------------------------------------------------------------ Arbre
struct TreeSpec {
    uint32_t type = 1;           // 1..34
    uint32_t lightDirection = 3; // 1 (gauche) … 3 (dessus) … 5 (droite)
    float leavesAmount = 50, leavesSize = 100, branchesHeight = 100, branchesThickness = 100;
    bool defaultLeaves = true;
    Rgba leavesColor{0.24f, 0.52f, 0.16f, 1};
    bool customBranchColor = false;
    Rgba branchesColor{0.36f, 0.25f, 0.16f, 1};
    bool flatShading = false;
    uint32_t seed = 0;
    // Le milieu de son pied, en fractions de la zone, et sa taille, en fraction du plus petit côté : à 0,8, l'arbre entier en
    // prend 0,89
    float x = 0.5f, y = 0.95f, size = 0.8f;
};
std::vector<Prim> tree(const TreeSpec& spec, Rect area); // area : la zone de travail, ou le cadre de la sélection
constexpr int kTreeTypes = 34;

// ------------------------------------------------------------------ Cadre photo
constexpr int kFrameStyles = 16;
struct FrameSpec {
    uint32_t frame = 1; // 1..16
    float margin = 4, size = 50, arrangement = 50;
    uint32_t lines = 1;
    float thickness = 30, fade = 0;
    Rgba vineColor{64 / 255.0f, 84 / 255.0f, 35 / 255.0f, 1}, flowerColor{0, 88 / 255.0f, 220 / 255.0f, 1}, leafColor{128 / 255.0f, 215 / 255.0f, 72 / 255.0f, 1};
    uint32_t seed = 0;
};
std::vector<Prim> pictureFrame(const FrameSpec& spec, Rect canvas);

// Pose les primitives sur le calque dans clip, mêlées par la sélection (ou partout sans) ; rend le rectangle
// touché (vide si rien n'est dessiné)
Rect composite(Layer& layer, const std::vector<Prim>& prims, Rect clip, const Mask* selection);
// Les mêmes primitives, dans clip, sur une image de flottants non prémultipliés (son coin en x0, y0 du document)
void compositeStraight(FloatImage& px, int w, int h, int x0, int y0, const std::vector<Prim>& prims, Rect clip);

} // namespace art
} // namespace img

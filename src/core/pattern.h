// Motifs : les motifs intégrés (générés, repris de PhotoCraft), « Utiliser comme motif » et le remplissage par un
// motif répété depuis l'origine du document, comme dans Photoshop.
#pragma once

#include "fill.h"

#include <array>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace img {

struct Pattern {
    std::string name;
    int width = 0, height = 0;
    std::vector<uint8_t> rgba; // prémultiplié, width × height
    Rgba8 at(int x, int y) const; // répété à l'infini
    bool valid() const { return width > 0 && height > 0 && rgba.size() == static_cast<size_t>(width) * height * 4; }
};

struct PatternGroup {
    std::string name;
    std::vector<Pattern> items;
};

// Lecture d'un motif réduit ou agrandi : bilinéaire, répétée à l'infini, sur des couleurs prémultipliées. Sous 100 %,
// la moyenne de n × n prises sur l'étendue du pixel (8 × 8 au plus) ; sous 12,5 %, les prises lisent une copie floutée
// du motif, pour que chacun de ses pixels compte (PhotoCraft, compose/pattern.rs). angle : en degrés, autour de
// l'origine, dans le sens inverse des aiguilles d'une montre
class PatternTile {
public:
    PatternTile(const std::vector<uint8_t>& rgba, int width, int height, double scale, double angle = 0);
    // Couleur prémultipliée (0 à 1) au point (x, y) compté depuis l'origine du motif, en pixels du document
    std::array<float, 4> at(double x, double y) const;
    std::pair<double, double> map(double x, double y) const; // du document au motif

private:
    std::array<float, 4> tap(double x, double y) const;
    const std::vector<uint8_t>& rgba_; // gardé par l'appelant
    int w_, h_, taps_ = 1;
    double inverse_ = 1, cos_ = 1, sin_ = 0;
    std::shared_ptr<const std::vector<float>> blurred_;
};

// Placement d'un motif : origine dans le document, échelle (1 : 100 %) et angle (degrés, sens inverse des aiguilles
// d'une montre) autour d'elle. Lecture bilinéaire, moyennée sous chaque pixel quand le motif est réduit ; à 100 % et
// 0°, l'exacte répétition du motif (règles de PhotoCraft, compose/src/pattern.rs).
struct PatternPlacement {
    double x = 0, y = 0, scale = 1, angle = 0;
};
class PatternSampler {
public:
    PatternSampler(Pattern pattern, const PatternPlacement& place);
    PatternSampler(const PatternSampler&) = delete;
    PatternSampler& operator=(const PatternSampler&) = delete;
    Rgba8 at(int x, int y) const;            // pixel (x, y) du document
    Rgba8 dabColor(float cx, float cy) const; // Impressionniste : le pixel du motif en haut à gauche du centre d'un tampon
private:
    Pattern pattern_;
    PatternTile tile_; // lit pattern_
    PatternPlacement place_;
    bool exact_ = false;
};
// Origine d'un trait non aligné du Tampon de motif, d'après son premier point et la taille du motif (mesure de PhotoCraft)
double patternStrokeOrigin(double first, int edge);

// Groupes de PhotoCraft : Géométriques (Damier, Lignes diagonales, Points, Grille), Textures (Briques, Tissage,
// Grain de papier)
std::vector<PatternGroup> builtinPatterns();

// Remplit area avec le motif répété depuis (0, 0) du document ; gray : en niveaux de gris (masque de fusion)
Rect fillPattern(Plane& layer, Rect area, const Pattern& pattern, const Mask& selection, const FillOptions& options, bool gray = false);

} // namespace img

// Motifs : les motifs intégrés (générés, repris de PhotoCraft), « Utiliser comme motif » et le remplissage par un
// motif répété depuis l'origine du document, comme dans Photoshop.
#pragma once

#include "fill.h"

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace img {

class PixelSource;
struct PixelClip;
struct DocumentColor;
struct ColorTable;

struct Pattern {
    std::string name;
    int width = 0, height = 0;
    std::vector<uint8_t> rgba; // prémultiplié, width × height
    std::shared_ptr<const PixelClip> exact{};  // ses valeurs, pris dans un document d'un autre format que le RVB 8 bits
    std::shared_ptr<const ColorTable> table{}; // palette du document en couleurs indexées d'où il vient
    std::string id{}; // identifiant du préréglage, conservé par les fichiers .pat même après renommage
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
    // Le même sur ch couches flottantes prémultipliées (alpha en dernier)
    PatternTile(std::shared_ptr<const std::vector<float>> px, int ch, int width, int height, double scale, double angle = 0);
    // Le motif tel qu'il se peint dans un document (nullptr : RVB 8 bits) : ses valeurs exactes s'il en a. rgba est gardé par l'appelant
    static PatternTile in(const DocumentColor* to, const std::vector<uint8_t>& rgba, const std::shared_ptr<const PixelClip>& exact, int width, int height, double scale,
                          double angle = 0);
    // Les couleurs lues sont-elles déjà celles du document (documentRgb) ? Sinon, ce sont celles de rgba, en sRVB
    bool converted() const { return deep_ != nullptr; }
    // Couleur prémultipliée (0 à 1) au point (x, y) compté depuis l'origine du motif, en pixels du document
    std::array<float, 4> at(double x, double y) const;
    void sample(double x, double y, float* out) const; // toutes les couches
    std::array<float, 4> texel(int u, int v) const;    // le pixel (u, v) du motif, qui se répète
    std::pair<double, double> map(double x, double y) const; // du document au motif
    void turn(double angle);                                 // un autre angle, à la même échelle

private:
    void tap(double x, double y, float* out) const;
    int prepare(double scale, double angle); // côté du flou à appliquer avant lecture, 0 : aucun
    const std::vector<uint8_t>* rgba_ = nullptr; // gardé par l'appelant
    std::shared_ptr<const std::vector<float>> deep_;
    int ch_ = 4, w_, h_, taps_ = 1;
    double inverse_ = 1, cos_ = 1, sin_ = 0;
    std::shared_ptr<const std::vector<float>> blurred_;
};

// Placement d'un motif : origine dans le document, échelle (1 : 100 %) et angle (degrés, sens inverse des aiguilles
// d'une montre) autour d'elle. Lecture bilinéaire, moyennée sous chaque pixel quand le motif est réduit ; à 100 % et
// 0°, l'exacte répétition du motif (règles de PhotoCraft, compose/src/pattern.rs).
struct PatternPlacement {
    double x = 0, y = 0, scale = 1, angle = 0;
};
// Les couleurs du motif dans les tampons du document to (nullptr : sRVB), prémultipliées, gardées pour les lectures suivantes ;
// rgba sert à un motif sans valeurs exactes. Les encres d'un document CMJN et le gris d'un document en gris y sont déjà pris
std::shared_ptr<const std::vector<float>> patternColors(const std::vector<uint8_t>& rgba, const std::shared_ptr<const PixelClip>& exact, int width, int height,
                                                        const DocumentColor* to);
class PatternSampler {
public:
    // c : format du document peint ; read() y donne le motif, en valeurs exactes s'il en a
    PatternSampler(Pattern pattern, const PatternPlacement& place, const DocumentColor* c = nullptr);
    PatternSampler(const PatternSampler&) = delete;
    PatternSampler& operator=(const PatternSampler&) = delete;
    Rgba8 at(int x, int y) const;            // pixel (x, y) du document
    void read(int x, int y, float* px) const; // couches de c, alpha droit
    void dabRead(float cx, float cy, float* px) const;
    Rgba8 dabColor(float cx, float cy) const; // Impressionniste : le pixel du motif en haut à gauche du centre d'un tampon
private:
    Pattern pattern_;
    PatternTile tile_; // lit pattern_
    PatternPlacement place_;
    bool exact_ = false;
    std::shared_ptr<const std::vector<float>> deep_; // dans le format de c, prémultiplié
    int ch_ = 0;
    std::optional<PatternTile> deepTile_;
    void pixel(int x, int y, float* px) const;
};
// Le motif comme source d'un pinceau ou d'une correction ; gray : sur un masque, son gris, opaque
PixelSource patternSource(const Pattern& pattern, const PatternPlacement& place, const std::shared_ptr<const DocumentColor>& c, bool gray = false);
// Origine d'un trait non aligné du Tampon de motif, d'après son premier point et la taille du motif (mesure de PhotoCraft)
double patternStrokeOrigin(double first, int edge);

// Groupes de PhotoCraft : Géométriques (Damier, Lignes diagonales, Points, Grille), Textures (Briques, Tissage,
// Grain de papier)
std::vector<PatternGroup> builtinPatterns();

// Remplit area avec le motif répété depuis (0, 0) du document ; gray : en niveaux de gris (masque de fusion)
Rect fillPattern(Plane& layer, Rect area, const Pattern& pattern, const Mask& selection, const FillOptions& options, bool gray = false);

} // namespace img

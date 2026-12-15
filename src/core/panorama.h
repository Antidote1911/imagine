// Assemblage de panoramas : le calcul commun de Photomerge, d'Alignement automatique et de Fusion automatique des
// calques. Règles de PhotoCraft (crates/algo/src/panorama.rs, panorama/blend.rs et features.rs), d'après Brown et Lowe,
// « Automatic Panoramic Image Stitching using Invariant Features » (2007) :
// - coins de Harris et descripteurs BRIEF orientés, paires d'images vérifiées par RANSAC ;
// - projection plane, cylindrique ou sphérique, puis un mouvement du plan ; arbre couvrant depuis l'image de référence,
//   ajustement de faisceaux (Levenberg-Marquardt) ;
// - gains d'exposition et vignetage estimés sur les recouvrements ;
// - raccords par le chemin où les images diffèrent le moins, fusion multibande (pyramides de Burt et Adelson).
// Tout est déterministe.
#pragma once

#include "perspective.h"
#include "types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace img::pano {

using Point = std::array<double, 2>;

// Projections de Photomerge et d'Alignement automatique
enum class Layout : uint8_t { Auto, Perspective, Collage, Cylindrical, Spherical, Reposition };
enum class Projection : uint8_t { Plane, Cylinder, Sphere };
enum class Motion : uint8_t { Translation, Euclidean, Similarity, Homography };

// Générateur SplitMix64 de PhotoCraft
struct Random {
    uint64_t state;
    uint64_t next();
    size_t below(size_t n) { return static_cast<size_t>(next() % (n ? n : 1)); }
};

// Système dense n × n par élimination de Gauss ; vide s'il est singulier
std::vector<double> solveDense(size_t n, std::vector<double> a, std::vector<double> b);

// Mouvement par moindres carrés qui envoie src[i] sur dst[i]
std::optional<Homography> fitMotion(Motion motion, const std::vector<Point>& src, const std::vector<Point>& dst);

// Place d'une image dans le panorama : pixel → (distorsion) → projection → mouvement du plan
struct Placement {
    Projection projection = Projection::Plane;
    double focal = 1;       // en pixels (rayon du cylindre ou de la sphère)
    Point center{0, 0};     // centre de l'image
    double k1 = 0;          // distorsion radiale, sur les rayons divisés par la focale
    Homography h;

    Point project(double x, double y) const;
    std::optional<Point> unproject(double a, double b) const;
    std::pair<double, double> forward(double x, double y) const;
    Placement scaled(double k) const;                    // pour des images k fois plus grandes
    Placement translated(double dx, double dy) const;    // déplacée dans le panorama
    std::array<double, 4> bounds(double w, double h) const;
    // La matrice d'un placement plan sans distorsion (pixel de l'image → panorama)
    std::optional<Homography> matrix() const;
};
// L'application inverse d'un placement, préparée une fois
class Inverse {
public:
    explicit Inverse(const Placement& p) : p_(p), inv_(p.h.inverted()) {}
    std::optional<Point> operator()(double u, double v) const;

private:
    Placement p_;
    std::optional<Homography> inv_;
};

// Image à recaler : luminance de 0 à 1, et les pixels couverts (vide : tous)
struct Gray {
    int w = 0, h = 0;
    std::vector<float> luma;
    std::vector<uint8_t> valid;
};
struct Features {
    int w = 0, h = 0;
    std::vector<Point> points;
    std::vector<std::array<uint64_t, 4>> desc;
};
Features detect(const Gray& image, size_t max);

// Paire vérifiée : points qui se correspondent, et l'homographie de b vers a
struct PairMatch {
    size_t a = 0, b = 0;
    std::vector<Point> ptsA, ptsB;
    Homography homography;
};
std::vector<PairMatch> matchPairs(const std::vector<Features>& feats);
// Focale d'un appareil qui tourne, d'après l'homographie entre deux de ses images (centrées en ca et cb)
std::optional<double> focalFromHomography(const Homography& h, Point ca, Point cb);

struct AlignOptions {
    Layout layout = Layout::Auto;
    std::optional<double> focal;      // connue (EXIF), en pixels des images recalées
    std::optional<size_t> reference;  // image qui ne bouge pas ; sinon la mieux reliée
    bool geometric = false;           // Distorsion géométrique
};
struct Alignment {
    Layout layout = Layout::Auto; // la projection employée (Auto résolue)
    size_t reference = 0;
    std::vector<std::optional<Placement>> placements; // vide : image non reliée
    double focal = 0, k1 = 0, rms = 0;
};
std::optional<Alignment> align(const std::vector<Features>& feats, const std::vector<PairMatch>& matches, const AlignOptions& options);

// ---------------------------------------------------------------- fusion

// Une image posée dans le panorama : couleurs (ch valeurs par pixel) et couverture
struct Region {
    int x0 = 0, y0 = 0, w = 0, h = 0, ch = 3;
    std::vector<float> px, alpha;
    size_t count() const { return static_cast<size_t>(w) * static_cast<size_t>(h); }
};
struct Photometric {
    std::vector<std::vector<float>> gains; // par image et par couche
    std::array<double, 2> vignette{0, 0};  // log V(r) = a r² + b r⁴, r : distance au centre sur la demi-diagonale
    float factor(size_t image, size_t channel, double r2) const;
};
// Placements et tailles des images d'origine (rayon du vignetage)
struct Geometry {
    std::vector<Placement> placements;
    std::vector<std::pair<int, int>> sizes;
};
// Carré du rayon d'un point du panorama dans l'image placée (0 : aucun point de l'image n'y arrive)
double sourceRadius2(const Inverse& inverse, std::pair<int, int> size, double u, double v);
Photometric photometric(const std::vector<Region>& images, const Geometry* geometry, bool gain, bool vignette);

// Image qui garde chaque case d'une grille w × h (-1 : aucune) ; les images s'ajoutent dans l'ordre order
std::vector<int> seamLabels(int w, int h, const std::vector<std::vector<float>>& luma, const std::vector<std::vector<uint8_t>>& cover,
                            const std::vector<size_t>& order);
int blendLevels(int w, int h);
// Fusion multibande des images dans un panorama w × h (origine 0, 0), weights[i] sur la grille de l'image i.
// Rend les couleurs (ch par pixel) et la couverture.
std::pair<std::vector<float>, std::vector<float>> multiband(int w, int h, const std::vector<Region>& images, const std::vector<std::vector<float>>& weights,
                                                            int levels);

} // namespace img::pano

// Calque de filtre : le filtre lit le composite des calques précédents de la même pile.
#pragma once

#include "types.h"

#include <array>
#include <memory>
#include <vector>

namespace img {

struct Displacement; // filter.h
struct DepthLink;    // depthlink.h
enum class SampleType : uint8_t;

enum class SharpenBlur : uint8_t { Gaussian, Lens, Motion };

struct SharpenTone {
    int fade = 0, width = 50, radius = 1; // %, %, px
    bool operator==(const SharpenTone&) const = default;
    bool valid() const { return fade >= 0 && fade <= 100 && width >= 0 && width <= 100 && radius >= 1 && radius <= 100; }
};
using SharpenTones = std::array<SharpenTone, 2>; // tons foncés, tons clairs

struct FilterLayer {
    // Identifiants persistants du bloc LFTR, dans l'ordre des familles du menu.
    enum class Kind : uint8_t {
        Blur, BlurMore, GaussianBlur, BoxBlur, MotionBlur, SurfaceBlur,
        Sharpen, SharpenMore, SharpenEdges, UnsharpMask, SmartSharpen,
        AddNoise, Despeckle, Median, DustAndScratches, Mosaic,
        Emboss, FindEdges, Solarize, HighPass, Minimum, Maximum,
        Displace,
        Facet, Fragment, Crystallize, Mezzotint, Diffuse, TraceContour, Wind, HsbHsl, NtscColors,
        SmartBlur, Custom, ColorHalftone, Pointillize, ReduceNoise, OilPaint, LensBlur,
        Count
    };
    Kind kind = Kind::Blur;
    std::array<float, 3> params{}; // champs du dialogue dans l'ordre, dont les options (0 ou 1)
    uint32_t seed = 0;            // un bruit stable, même après réouverture

    SharpenTones tones{}; // Netteté optimisée
    SharpenBlur remove = SharpenBlur::Gaussian;
    int angle = 0;

    // Dispersion : la carte et son lien vers un calque (échelles dans params) ; vide : ce qui se trouve sous le calque. La
    // place de la carte se compte depuis celle du calque.
    std::shared_ptr<const Displacement> displacement;
    // Flou de l'objectif : sa carte de profondeur, une couche alpha ou un masque du document
    std::shared_ptr<const DepthLink> depth;

    // La suite de params, pour les filtres de plus de trois réglages (moreCount), dans l'ordre :
    // Flou optimisé : rayon, seuil, qualité, mode ; Personnalisé : échelle, décalage, 25 coefficients par lignes
    // Demi-teintes couleur : rayon, angles des quatre couches (la dernière ne sert pas en RVB)
    // Pointillisme : cellule, couleur du fond (RVB affiché, de 0 à 1)
    // Réduction du bruit : intensité, détails, couleur, accentuation, JPEG, Avancé, puis intensité et détails de chaque couche
    // Peinture à l'huile : stylisation, propreté, échelle, poils, éclairage, angle, brillance
    // Flou de l'objectif : rayon, forme (0 : triangle), courbure, rotation, source (1 : transparence, 2 : depth), distance focale,
    // inverser, luminosité, seuil, bruit, gaussien, monochromatique
    std::vector<float> more{};
    static size_t moreCount(Kind kind);
    float& setting(size_t i) { return i < params.size() ? params[i] : more.at(i - params.size()); }
    float setting(size_t i) const { return i < params.size() ? params[i] : more.at(i - params.size()); }

    bool operator==(const FilterLayer&) const = default;
    bool configurable() const;
    bool seeded() const; // un motif tiré au hasard, gardé par seed
    bool valid() const;
    int reach() const;
    // Chaque pixel se calcule seul, d'après ceux de sa portée : le même au bit près sur un rectangle plus petit. Faux quand une
    // somme glisse d'un pixel au suivant, ou que le calcul choisi dépend de toute l'image
    bool local() const;
    // Ce qu'il faut lire de whole pour rendre part au même bit près : whole lui-même quand rien de moins ne suffit
    Rect source(Rect part, Rect whole) const;
    // Le même effet sur une image réduite de scale (0,5 : deux fois plus petite), pour un aperçu
    FilterLayer reduced(double scale) const;
    // La Dispersion lit la profondeur du document et la place (x, y) du calque. whole : l'image dont area est la partie donnée par
    // source, pour y rendre les mêmes pixels ; vide : area
    void apply(std::vector<float>& rgba, Rect area, SampleType sample, int x = 0, int y = 0, Rect whole = {}) const;
};

} // namespace img

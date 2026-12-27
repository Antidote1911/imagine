// Filtre › Correction de l'objectif (règles de PhotoCraft, crates/algo/src/lens.rs) : déformation géométrique,
// aberration chromatique, vignetage, perspective, angle et échelle, avec les modes de contour de Photoshop.
//
//  - Déformation : termes radiaux de Brown–Conrady (Brown 1966, Conrady 1919) ; un point de sortie au rayon
//    normalisé r (1 = demi-diagonale du cadre) lit la source en r·(1 + k1·r² + k2·r⁴), plus les termes tangentiels
//    p1, p2. « Supprimer la déformation » ajoute d·(1 − r²) au facteur (positif : corrige le barillet) : le milieu change
//    d'échelle et les coins restent en place (PhotoCraft #30697).
//  - Aberration chromatique latérale : le rouge et le bleu sont mis à l'échelle autour du centre par rapport au vert.
//  - Vignetage : la chute 1 + v1·r² + v2·r⁴ + v3·r⁶ du profil est divisée, puis Quantité et Milieu changent
//    l'exposition en rampe depuis le milieu.
//  - Transformer : perspectives verticale et horizontale (homographie autour du centre), puis angle et échelle.
// Chaque pixel de sortie lit la source en bicubique, sur des pixels prémultipliés.
#pragma once

#include "filter.h"
#include "types.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace img {

// Ce qui remplit la sortie là où l'image corrigée n'arrive pas
enum class LensEdge { Extension, Transparency, Black, White };

// Modèle LCP rectilinéaire ou fisheye. Le centre est une fraction de chaque côté, la focale une
// fraction du plus grand côté. Index des modèles dans LensProfile, comme PhotoCraft lcp.rs.
struct LensModel {
    std::array<double, 2> focal{}, center{.5, .5}, tangential{};
    std::array<double, 3> radial{};
    double scale = 1;
    bool fisheye = false;
    // Lensfun fournit aussi des termes en r et r³. Ses mesures sont ramenées à
    // la demi-diagonale, puis converties dans le repère du cadre par LensMap.
    std::array<double, 2> oddRadial{};
    bool halfDiagonal = false;
    double radiusSquared(std::array<double, 2> p, Rect frame) const;
    std::array<double, 2> map(std::array<double, 2> p, Rect frame) const;
};
enum LensModelIndex { GeometryModel, GreenModel, RedModel, BlueModel, VignetteModel, LensModelCount };

struct LensProfile {
    std::string name;
    std::string make, model, lens; // critères de recherche du profil LCP
    std::array<std::optional<LensModel>, LensModelCount> models{};
    double k1 = 0, k2 = 0, p1 = 0, p2 = 0;
    std::array<double, 3> vignette{}; // chute 1 + v1 r² + v2 r⁴ + v3 r⁶
    double caRed = 0, caBlue = 0;     // échelle radiale du rouge et du bleu par rapport au vert (1 + ca)
};

// Focale réelle en mm et valeur d’ouverture APEX (2 log₂ N). Les mesures manquantes
// utilisent la première calibration disponible, sans extrapolation hors du zoom.
struct LensCalibration {
    LensProfile profile;
    double focal = 0;
    std::optional<double> aperture;
    double distance = 0;
};
using LensCalibrations = std::vector<LensCalibration>;
std::optional<LensProfile> interpolateLens(const LensCalibrations& data, double focal, double fNumber, double distance = 0);

// Profil générique pour une focale équivalente 24 × 36 (comportement typique d'un zoom : barillet et fort vignetage au
// grand-angle, léger coussinet au téléobjectif) ; les données des fabricants sont propriétaires
LensProfile genericLensProfile(double focal35mm);

// Réglages de la boîte, dans les unités de Photoshop
struct LensCorrection {
    std::optional<LensProfile> profile; // onglet Correction automatique
    bool correctDistortion = true, correctCa = true, correctVignette = true;
    double distortion = 0;                          // Supprimer la déformation, −100 à 100
    double redCyan = 0, greenMagenta = 0, blueYellow = 0; // corrections des franges, −100 à 100
    double vignetteAmount = 0;                      // −100 à 100 (positif éclaircit les coins)
    double vignetteMidpoint = 50;                   // 0 à 100
    double vertical = 0, horizontal = 0;            // perspectives, −100 à 100
    double angle = 0;                               // degrés (positif : sens horaire)
    double scale = 100;                             // pourcentage
    LensEdge edge = LensEdge::Transparency;
    bool identity() const;
};

// Où un pixel de sortie lit la source : vert (et alpha) en p, rouge en pr, bleu en pb, puis la couleur est
// multipliée par gain
struct LensSample {
    std::array<double, 2> p, pr, pb;
    float gain = 1;
};

class LensMap {
public:
    LensMap(const LensCorrection& lc, Rect frame);
    std::optional<LensSample> sample(double x, double y) const; // rien si la perspective l'envoie à l'infini

private:
    std::array<double, 2> c_;
    Rect frame_;
    std::array<std::optional<LensModel>, LensModelCount> models_{};
    double r_, slider_, k1_, k2_, p1_, p2_, caR_, caB_, vigAmount_, vigMid_, h_, g_, sin_, cos_, scale_;
    std::array<double, 3> vig_;
};

// Plus petite échelle (%) où chaque pixel de sortie lit dans le cadre (Mise à l'échelle auto de l'image)
double lensAutoScale(const LensCorrection& lc, Rect frame);
// Angle qui rend la ligne a → b horizontale ou verticale, la plus proche (outil Redressement)
double straightenAngle(std::array<double, 2> a, std::array<double, 2> b);

// Corrige une image RVBA prémultipliée de w × h (le cadre est l'image entière) ; dst a la même taille
// Ce que sont les trois couches (PhotoCraft, lens::remap) : les franges de couleur n'existent qu'en RVB, le vignetage du Lab
// ne touche que la clarté, et les valeurs 32 bits ne sont pas bornées
struct LensPixels {
    bool fringes = true, lightnessOnly = false, unbounded = false;
    std::optional<std::array<float, 3>> edge; // noir ou blanc du contour dans ces couches ; rien : en RVB
};
void lensCorrectPremul(const float* src, int w, int h, const LensCorrection& lc, float* dst, const LensPixels& pixels = {});
void lensCorrect(const uint8_t* src, int w, int h, const LensCorrection& lc, uint8_t* dst);
// La même sur une image RVBA non prémultipliée (FloatImage des filtres), réécrite en place
void lensCorrectStraight(std::vector<float>& px, int w, int h, const LensCorrection& lc, const LensPixels& pixels = {});
// Sur les couches exactes du document
FilterExact lensExact(const LensCorrection& lc);

} // namespace img

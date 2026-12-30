// Filtre › Filtre Camera Raw… : le développement de PhotoCraft (craft-libs crates/develop/src/camera_raw), sur des
// pixels RVB flottants. Étapes, dans l'ordre (chacune sautée quand ses réglages sont neutres : les réglages par défaut
// ne changent rien) : balance des blancs et exposition en lumière linéaire ; Calibrage (primaires et teinte des ombres,
// en lumière linéaire) ; Correction du voile (canal sombre de He, Sun et Tang) ; tons (Tons clairs et Ombres par un
// filtre laplacien local sur le log de la luminance, puis Clarté par filtre guidé, Texture et Contraste ; Blancs et
// Noirs, courbes mesurées sur Photoshop et adaptées aux points noir et blanc de l'image) ; Vibrance et Saturation ;
// Courbe des tonalités (paramétrique, puis courbes par points) ; Mélangeur de couleurs (huit plages de teintes) ;
// Étalonnage des couleurs ; Détail (réduction du bruit et netteté) ; Effets (vignetage après recadrage, grain).
#pragma once

#include "types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace img {

class IccProfile;

// Mesures sur les flottants droits. Les six bits d'écrêtage ne dépendent pas de l'arrondi à 8 bits.
struct CrHistogram {
    std::array<std::array<unsigned, 256>, 3> bins{};
    unsigned clipped = 0;
    void count(const std::vector<float>& pixels);
    // Courbes lissées de 0 à 1. Les colonnes ordinaires donnent l'échelle, une pointe déborde en haut (PhotoCraft #7419)
    std::array<std::array<float, 256>, 3> curves() const;
};
uint8_t crClipping(const float* rgba);
int crVectorBin(float r, float g, float b);

// Une roue de l'étalonnage des couleurs
struct CrWheel {
    float hue = 0; // degrés, 0 à 360
    float sat = 0; // 0 à 100
    float lum = 0; // -100 à 100
    bool operator==(const CrWheel&) const = default;
};

enum class CrVignetteStyle : uint8_t { HighlightPriority, ColorPriority, PaintOverlay };

// Les réglages (noms et valeurs par défaut de PhotoCraft, RawDevelopSettings)
struct CameraRaw {
    float temperature = 0, tint = 0, exposure = 0, contrast = 0, highlights = 0, shadows = 0, whites = 0, blacks = 0;
    float texture = 0, clarity = 0, dehaze = 0, vibrance = 0, saturation = 0;
    float curveHighlights = 0, curveLights = 0, curveDarks = 0, curveShadows = 0;
    std::array<float, 3> curveSplits{25, 50, 75};
    // Courbes par points (0 à 255) : vides ou de 2 à 16 points
    std::vector<std::array<float, 2>> pointCurve, pointCurveRed, pointCurveGreen, pointCurveBlue;
    std::array<float, 8> hslHue{}, hslSat{}, hslLum{}; // rouges, oranges, jaunes, verts, bleu-vert, bleus, violets, magentas
    CrWheel gradeShadows, gradeMidtones, gradeHighlights, gradeGlobal;
    float gradeBlending = 50, gradeBalance = 0;
    float sharpenAmount = 0, sharpenRadius = 1, sharpenDetail = 25, sharpenMasking = 0;
    float noiseLuminance = 0, noiseLuminanceDetail = 50, noiseColor = 0, noiseColorDetail = 50;
    float grainAmount = 0, grainSize = 25, grainRoughness = 50;
    float vignetteAmount = 0, vignetteMidpoint = 50, vignetteRoundness = 0, vignetteFeather = 50, vignetteHighlights = 0;
    CrVignetteStyle vignetteStyle = CrVignetteStyle::HighlightPriority;
    float shadowTint = 0;
    std::array<float, 3> calibrationHue{}, calibrationSat{};
    // Courbe du document quand le filtre a été appliqué, gardée avec lui (CrInputs) ; ce n'est pas un réglage
    float encodingGamma = 0;

    bool operator==(const CameraRaw&) const = default;
    bool isIdentity() const; // tous les réglages neutres
    std::string validate() const; // vide si les courbes sont valides, sinon la raison
};

// La courbe des tons posée au décodage d'une photo RAW (cameralook.h) ; rien sans courbe
using RawCurve = std::shared_ptr<const std::vector<std::pair<double, double>>>;

// Ce qu'un développement lit en plus des réglages (PhotoCraft DevelopInputs)
struct CrInputs {
    uint32_t seed = 0;        // graine du grain
    float pixelScale = 1;     // aperçu sur une image réduite : les rayons en pixels sont multipliés par lui
    float encodingGamma = 0;  // courbe du document : 0 pour celle du sRVB, sinon le gamma d'une loi de puissance
    int originX = 0, originY = 0; // coordonnées du grain dans un rendu par tuiles
    Rect shown{};             // la partie de l'image qui servira ; ailleurs, le résultat est quelconque. Vide : toute l'image
    RawCurve rawCurve; // avec raw : la courbe que son décodage a posée
    bool raw = false; // une photo RAW qu'on ouvre : Ombres, Hautes lumières, Clarté, Texture et Voile par rawtone.h
};

// Le gamma des valeurs d'un document, d'après les couleurs de son profil : ProPhoto 1,8 ; Adobe RVB 563/256 ; sRVB
// linéaire 1 ; sinon 0, la courbe du sRVB
float cameraRawGamma(const std::shared_ptr<const IccProfile>& profile);

// Une courbe par points venue de l'extérieur : vide, ou de 2 à 16 points finis de 0 à 255, entrées croissantes d'au
// moins un niveau. Vide si elle est valide, sinon la raison
std::string crValidateCurve(const std::vector<std::array<float, 2>>& points);

// Développe px (RVBA droit, non prémultiplié, w × h × 4 flottants, dans l'encodage du document, 0 à 1 ; au-delà avec
// floatDoc, sinon le RVB est borné à 0 … 1 à la fin), comme develop() de PhotoCraft. L'alpha n'est ni lu ni touché
void cameraRawDevelop(std::vector<float>& px, int w, int h, const CameraRaw& p, const CrInputs& in = {}, bool floatDoc = false);

// Les réglages en deux : ceux des étapes jusqu'à Blancs et Noirs, puis ceux des étapes d'après. Développer avec les premiers
// (en flottants, sans borner), puis avec les seconds, donne l'image d'un seul développement (PhotoCraft #32312)
std::pair<CameraRaw, CameraRaw> cameraRawSplit(const CameraRaw& p);

// Auto du panneau Lumière : Exposition, Contraste, Tons clairs, Ombres, Blancs et Noirs d'après l'histogramme de la
// luminance (px dans l'encodage du document)
void cameraRawAutoTone(const std::vector<float>& px, CameraRaw& p);

// Gains RVB de la balance des blancs pour Température et Teinte (-100 à 100)
std::array<float, 3> cameraRawWhiteBalanceGains(float temperature, float tint);

// Détails exposés pour les tests
std::vector<float> crCurveLut(const std::vector<std::array<float, 2>>& points, size_t n); // courbe monotone, n entrées
std::array<float, 8> crBandWeights(float hue);                                           // plages du Mélangeur
std::array<float, 3> crCalibrationWeights(float hue);                                    // part de chaque primaire
std::vector<size_t> crGaussRadii(float sigma);                                           // rayons des trois boîtes
float crHash01(int64_t x, int64_t y, uint64_t seed);                                     // hachage du grain
float crWhitesCurve(float level, float amount);  // courbe Blancs à la quantité interne amount
float crBlacksCurve(float level, float amount);  // courbe Noirs
std::pair<float, float> crWhitesBlacksAmounts(float whites, float blacks, float bp, float wp); // quantités internes

} // namespace img

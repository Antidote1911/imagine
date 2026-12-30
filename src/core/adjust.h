// Réglages d'Image › Réglages, appliqués aux pixels d'un calque ou d'un masque (formules de PhotoCraft,
// calquées sur Photoshop). Le calcul se fait sur les couleurs non prémultipliées, en 8 bits ; la sélection
// dose le résultat.
#pragma once

#include "color.h"
#include "colorrange.h"
#include "gradientbake.h"
#include "lutfile.h"

#include "mask.h"
#include "tilebuffer.h"
#include "types.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace img {

struct Plane;
struct CameraRaw;

// Une plage de teintes de Teinte/Saturation (Rouges… Magentas) : réglages propres et ses quatre bornes en
// degrés (début du fondu, début et fin de la pleine prise, fin du fondu)
struct HueRange {
    float hue = 0, saturation = 0, lightness = 0;
    std::array<float, 4> bounds{};
    static HueRange neutral(int i); // 0 = rouges … 5 = magentas, étendue par défaut de Photoshop
    bool isNeutral() const { return hue == 0 && saturation == 0 && lightness == 0; }
    float weight(float degrees) const; // 0..1, sur la rampe des bornes
    float weight8(float degrees) const; // dans un document 8 bits, où l'application de référence entre et sort un peu plus loin
    enum class Pick { Center, Add, Subtract };
    void sample(float degrees, Pick mode);
    void slide(int handle, float delta); // 0..3 ; -1 déplace toute la plage, 4 et 5 le fondu de gauche ou de droite avec ses deux poignées
};

// Bornes rangées sur un tour, y compris les rouges qui passent par zéro.
std::array<float, 4> canonicalHueBounds(const std::array<float, 4>& bounds);

// Une couche de Niveaux, en fractions de 0..1 : niveaux d'entrée (noir, blanc), gamma des tons moyens,
// niveaux de sortie
struct LevelsChannel {
    float inBlack = 0, inWhite = 1, gamma = 1, outBlack = 0, outWhite = 1;
    bool isIdentity() const { return inBlack == 0 && inWhite == 1 && gamma == 1 && outBlack == 0 && outWhite == 1; }
};

// Une courbe de Courbes : points (entrée, sortie) en fractions de 0..1 ; vide = la diagonale
using CurvePoints = std::vector<std::pair<float, float>>;

// Réglages des six plages selon la teinte (4096 valeurs, 0 à 1 tour) : teinte en degrés, saturation et luminosité en
// fractions. Là où des plages se recouvrent, leurs saturations ajoutent ce qu'elles changent au facteur, pas leurs
// valeurs ; en 32 bits les valeurs s'ajoutent, et en 8 bits les bords sont ceux de weight8 (PhotoCraft, hue_range_tables).
std::array<std::vector<float>, 3> hueRangeTables(const std::array<HueRange, 6>& ranges, std::optional<SampleType> depth);

struct Adjustment {
    enum class Kind { Invert, Desaturate, Posterize, Threshold, BrightnessContrast, Exposure, HueSaturation, Levels, Curves, Vibrance, ColorBalance, BlackWhite, PhotoFilter, ChannelMixer,
                      GradientMap, SelectiveColor, ColorLookup, ReplaceColor, ClarityDehaze, Grain, Light, CameraRaw };
    Kind kind = Kind::Invert;
    int levels = 4;      // Isohélie : 2..255
    int threshold = 128; // Seuil : 1..255
    // Luminosité/Contraste : -150..150 et -50..100 (ancienne version : -100..100 et -100..100)
    float brightness = 0, contrast = 0;
    bool legacy = false;
    // Exposition : en IL, décalage, gamma
    float exposure = 0, offset = 0, gamma = 1;
    // Teinte/Saturation : -180..180, -100..100, -100..100 ; « Redéfinir » ; plages de teintes
    float hue = 0, saturation = 0, lightness = 0;
    bool colorize = false;
    std::optional<std::array<float, 3>> hueHidden{}; // le jeu caché : celui de « Redéfinir », ou le global quand elle est cochée
    std::array<HueRange, 6> ranges = {HueRange::neutral(0), HueRange::neutral(1), HueRange::neutral(2),
                                      HueRange::neutral(3), HueRange::neutral(4), HueRange::neutral(5)};
    // Niveaux et Courbes : le composite RVB, puis rouge, vert, bleu (chaque couche s'applique avant le composite)
    LevelsChannel levelsMaster{};
    std::array<LevelsChannel, 3> levelsChannels{};
    CurvePoints curveMaster{};
    std::array<CurvePoints, 3> curveChannels{};
    // Courbes dessinées au crayon (« Dessiner pour modifier la courbe ») : chaque courbe est alors une table de 256
    // niveaux, lue en segments droits (PhotoCraft)
    bool curvePencil = false;
    // Vibrance : -100..100 (Vibrance, puis Saturation) ; legacy : « Utiliser l'ancienne version » (core/vibrancetables.h)
    float vibrance = 0, vibranceSaturation = 0;
    // Balance des couleurs : tons foncés, moyens, clairs ; chacun Cyan–Rouge, Magenta–Vert, Jaune–Bleu (-100..100)
    std::array<std::array<float, 3>, 3> balance{};
    bool preserveLuminosity = true; // Balance des couleurs et Filtre photo
    // Noir et blanc : Rouges, Jaunes, Verts, Cyans, Bleus, Magentas (%) ; Teinte et sa couleur (0..1)
    std::array<float, 6> bwWeights = {40, 60, 40, 60, 20, 80};
    bool bwTint = false;
    std::array<float, 3> tintColor = {225 / 255.0f, 211 / 255.0f, 179 / 255.0f}; // e1d3b3, défaut de Photoshop
    // Filtre photo : couleur (0..1) et densité (0..1)
    std::array<float, 3> filterColor = {236 / 255.0f, 138 / 255.0f, 0};
    float density = 0.25f;
    // Mélangeur de couches : pour chaque couche de sortie, part du rouge, du vert, du bleu et constante (0..1 = 0..100 %)
    std::array<std::array<float, 4>, 3> mixer = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}};
    bool monochrome = false;
    // Courbe de transfert de dégradé : arrêts (position 0..1, couleur 0..1), Inverser, Simuler (tramage)
    std::vector<std::pair<float, std::array<float, 3>>> gradientStops = {{0, {0, 0, 0}}, {1, {1, 1, 1}}};
    // L'éditeur de dégradé : milieux des segments (0,05 à 0,95 ; vide : au milieu), Lissage (0 à 1), Méthode (par
    // défaut, comme PhotoCraft : Classique sans lissage, le dégradé tel quel)
    std::vector<float> gradientMidpoints{};
    float gradientSmoothness = 0;
    GradientMethod gradientMethod = GradientMethod::Classic;
    bool reverse = false, dither = false;
    // Correction sélective : Rouges, Jaunes, Verts, Cyans, Bleus, Magentas, Blancs, Neutres, Noirs ; chacun
    // Cyan, Magenta, Jaune, Noir (-100..100 %) ; méthode relative ou absolue
    std::array<std::array<float, 4>, 9> selective{};
    bool relative = true;
    // Correspondance de couleurs : table 3D (size³ triplets, rouge le plus rapide), interpolation tétraédrique
    // ou trilinéaire ; « dither » sert aussi de tramage
    std::shared_ptr<const std::vector<float>> lut{};
    int lutSize = 0;
    std::string lutName{}; // nom du fichier chargé ou titre du look intégré (montré par la boîte)
    bool tetrahedral = true;
    // Fichier .cube 3D uniquement. Par défaut : données RVB, table BVR (rouge le plus rapide).
    bool lutDataBgr = false, lutTableRgb = false;
    // Le fichier de la table tel qu'il a été chargé (.cube, .3dl, .look ou profil ICC) : un PSD le range tel quel, comme
    // Photoshop ; vide pour un look intégré ou une table faite dans Imagine
    std::shared_ptr<const std::vector<uint8_t>> lutSource{};
    LutFormat lutFormat = LutFormat::Cube;
    std::shared_ptr<const LookupProfile> lutProfile{};
    // Remplacement de couleur : couleur choisie (0..1) et tolérance (0..200 niveaux) ; le déplacement réutilise
    // hue, saturation, lightness
    std::array<float, 3> replaceColor = {0, 0, 0};
    float fuzziness = 40;
    // Clarté et correction du voile (PhotoCraft #22746) : -100..100 chacune, 0 au départ (core/clarity.h)
    float clarity = 0, dehaze = 0;
    // Calques calculés sur la pile, avec les paramètres et les valeurs initiales de Camera Raw.
    float grainAmount = 0, grainSize = 25, grainRoughness = 50;
    int grainSeed = 0;
    float highlights = 0, shadows = 0, whites = 0, blacks = 0;
    float temperature = 0, tint = 0;
    // Développement RAW : les réglages du filtre ; vide : tous neutres. Son grain a grainSeed pour graine (core/developlayer.h)
    std::shared_ptr<const struct CameraRaw> develop{};
    // Aperçu sur une image réduite de moitié autant de fois : les longueurs de la Clarté et du Grain suivent. Jamais enregistré
    int reduced = 0;
    // Niveaux, Courbes et Mélangeur. Les trois premières composantes sont RVB, CMJ ou Lab.
    enum class ToneSpace { Rgb, Cmyk, Lab };
    ToneSpace toneSpace = ToneSpace::Rgb;
    LevelsChannel levelsBlack{};
    CurvePoints curveBlack{};
    std::array<std::array<float, 5>, 4> inkMixer = {{{1, 0, 0, 0, 0}, {0, 1, 0, 0, 0}, {0, 0, 1, 0, 0}, {0, 0, 0, 1, 0}}};
    bool spatial() const
    {
        return kind == Kind::ClarityDehaze || kind == Kind::Grain || kind == Kind::Light || kind == Kind::CameraRaw;
    }
    // Lumière lit toute l'image, comme une partie des réglages du Développement RAW. Clarté et correction du voile se contente d'une marge autour de chaque tuile
    // (clarityReach) et d'une couleur du voile cherchée une fois (Document::hazeColors).
    bool needsFullFrame() const
    {
        return kind == Kind::Light ? highlights != 0 || shadows != 0 || whites != 0 || blacks != 0 : kind == Kind::CameraRaw && developNeedsFrame();
    }
    // Du grain à une place donnée : il lui faut une graine
    bool needsGrainSeed() const;

private:
    bool developNeedsFrame() const;
};

// « Redéfinir » cochée ou décochée : le global et « Redéfinir » gardent chacun leurs valeurs (PhotoCraft). La
// première fois, « Redéfinir » reprend le global : teinte ramenée à 0..360, saturation d'au moins 25.
void setColorize(Adjustment& a, bool on);
// Courbe de transfert de dégradé telle qu'elle s'ouvre : d'une couleur à l'autre, Classique, Lissage 100 %
void setGradientMapColors(Adjustment& a, std::array<float, 3> from, std::array<float, 3> to);

// Fichier .cube (3D, ou 1D étalé sur 33³) : la table, rouge le plus rapide ; rend un message d'erreur sinon (un
// domaine autre que 0..1 est refusé, comme par la Correspondance de couleurs)
struct Lut3d {
    int size = 0;
    std::vector<float> data;
};
std::optional<Lut3d> parseCube(const std::string& text, std::string* error = nullptr);

// Correspondance de couleurs (PhotoCraft, lookup_from_params) : charge dans a la table d'un fichier .cube, .3dl ou
// .look (format tiré du nom, sinon du contenu, ou donné) et garde le fichier tel quel. Une table dont le domaine
// d'entrée n'est pas 0..1 est refusée : le look serait décalé. Rend faux et le message sinon, a inchangé.
bool loadColorLookup(Adjustment& a, const std::string& fileName, const std::string& bytes, std::string* error = nullptr,
                     std::optional<LutFormat> format = std::nullopt, const IccProfile* space = nullptr);
// Une correspondance par profil ICC, refaite pour l'espace d'un autre document ; les autres réglages, tels quels
Adjustment lookupInSpace(const Adjustment& a, const IccProfile* space);
// Permuter les composantes d'une ligne ou les axes de la grille sans relire le fichier.
bool canOrderColorLookup(const Adjustment& a);
bool setColorLookupOrder(Adjustment& a, bool bgrData, bool rgbTable);
// Un look intégré (identifiant de kBuiltinLooks) ; « none » ou vide retire la table. Faux pour un identifiant inconnu.
bool setColorLookupLook(Adjustment& a, std::string_view id);
void sampleColorLookup(const Adjustment& a, const float c[3], float out[3]);
void lut3dSample(const std::vector<float>& lut, int n, const float c[3], bool tetrahedral, float out[3]);

// Correspondance de la couleur : moyennes et écarts types Lab (D50) des pixels, pondérés par l'alpha et la sélection
struct LabStats {
    std::array<float, 3> mean{}, std{};
    // Les mêmes sur les axes de matchColor() avec une source : achromatique, jaune-bleu, rouge-vert. exact8 : pixels 8 bits,
    // les seuls où Photoshop a été mesuré (PhotoCraft #25763) ; sans lui, ces deux tableaux ne servent pas
    std::array<float, 3> opponentMean{}, opponentStd{};
    bool exact8 = false;
    std::array<float, 3> tint{}; // teinte moyenne pour l'Intensité : log des cônes, moins leur moyenne ; avec exact8
    bool rgb8 = false;           // pixels RVB 8 bits, les seuls où l'Intensité, Neutraliser et la Luminance seule ont été mesurés (#25759, #25762, #25758)
};
struct MatchColor {
    float luminance = 100, intensity = 100, fade = 0; // 1..200, 1..200, 0..100
    bool neutralize = false;
    bool partial = false; // une sélection compte, ou une seule couche change : l'Intensité, non mesurée là, multiplie a et b
};
// Avec une source, à Intensité 100 et sans Neutraliser, en 8 bits des deux côtés : transfert sur les axes opposés ; sinon en Lab.
// En RVB 8 bits, Neutraliser, l'Intensité et la Luminance seuls suivent aussi l'application de référence
std::optional<LabStats> labStats(const Plane& layer, const Rect& docBounds, const Mask* selection);
Rect matchColor(Plane& layer, const Rect& docBounds, const LabStats& target, const std::optional<LabStats>& source, const MatchColor& o,
                const Mask& selection);
std::array<float, 3> srgbToLab(const float c[3]);
std::array<float, 3> labToSrgb(const float lab[3]);

// « Simuler » d'une Courbe de transfert de dégradé 8 bits (PhotoCraft #14700) : bruit fixe de -0,69 à 0,69 par pixel du
// document, et son amplitude en niveaux selon la pente du dégradé (niveaux de sortie par niveau d'entrée)
float gradientMapNoise(int x, int y);
float gradientMapNoiseAmplitude(float slope);

// Le réglage préparé une fois (tables), puis appliqué à des lignes de pixels prémultipliés en place ; docX, docY :
// position du premier pixel dans le document (tramage)
struct PreparedAdjustment;
class AdjustmentRows {
public:
    explicit AdjustmentRows(const Adjustment& adj);
    ~AdjustmentRows();
    AdjustmentRows(const AdjustmentRows&) = delete;
    AdjustmentRows& operator=(const AdjustmentRows&) = delete;
    void apply(uint8_t* premultiplied, int count, int docX, int docY) const;

private:
    Adjustment adj_;
    std::unique_ptr<PreparedAdjustment> prepared_;
};

// Le réglage en octets (format natif) et retour ; nullopt si les octets sont illisibles
std::vector<uint8_t> encodeAdjustment(const Adjustment& adj);
std::optional<Adjustment> decodeAdjustment(const uint8_t* data, size_t size);

// La couleur (non prémultipliée) que donne le réglage
Rgba8 adjustColor(const Adjustment& adj, Rgba8 straight);

// Applique le réglage aux pixels de layer (position du calque comprise), dosé par la sélection si elle n'est
// pas vide. docBounds : zone du document, où un masque (fond gris) est rendu concret avant d'être réglé.
// Rend la zone modifiée, dans le document.
Rect applyAdjustment(Plane& layer, const Rect& docBounds, const Adjustment& adj, const Mask& selection);

// Image › Ton automatique, Contraste automatique, Couleur automatique (règles de PhotoCraft : 0,1 % écrêté de
// chaque côté, valeurs par défaut de Photoshop). Rend les Niveaux à appliquer, calculés sur les pixels du
// calque dans area. Ton : chaque couche étirée seule ; Contraste : les mêmes points pour les trois couches (la
// couleur reste) ; Couleur : comme Ton, puis le gamma de chaque couche amène sa médiane sur la médiane moyenne.
// BrightnessContrast (Auto de Niveaux par défaut, PhotoCraft #25741) : la ligne composite seule, la dominante reste.
// DarkLight (« Rechercher les couleurs claires et foncées », PhotoCraft #28043) : la couleur la plus foncée et la plus claire
// deviennent neutres, sans couper aucune couche.
enum class AutoLevels { Tone, Contrast, Color, BrightnessContrast, DarkLight };
Adjustment autoLevels(const Plane& layer, const Rect& area, AutoLevels kind);
// « Options de correction automatique des couleurs » de Photoshop (boutons Auto de Niveaux et de Courbes) :
// l'algorithme (Contrast : contraste monochrome, Tone : contraste par couche, DarkLight : couleurs claires et
// foncées), « Aligner les tons moyens neutres », l'écrêtage des ombres et des tons clairs (en %) et les couleurs
// cibles (0 à 1)
struct AutoOptions {
    AutoLevels algorithm = AutoLevels::Tone;
    bool snapNeutral = false;
    float shadowClip = 0.1f, highlightClip = 0.1f;
    std::array<float, 3> shadow{0, 0, 0}, midtone{0.5f, 0.5f, 0.5f}, highlight{1, 1, 1};
};
struct ChannelHistograms : std::array<std::array<uint64_t, 256>, 3> {
    struct Luma {
        uint64_t count = 0;
        std::array<uint64_t, 3> sums{};
    };
    std::array<Luma, 256> lumas{}; // par niveau de luminance : les pixels et la somme de leurs couleurs
    void add(uint8_t r, uint8_t g, uint8_t b);
};
ChannelHistograms layerHistograms(const Plane& layer, const Rect& area);
Adjustment autoLevels(const ChannelHistograms& h, const AutoOptions& o);
LevelsChannel autoBrightnessContrast(const ChannelHistograms& h);
// Bouton Auto de Niveaux en CMJN et en Lab : la couche affichée seule, 0,1 % des pixels écrêtés à chaque bout, gamma 1, sorties
// gardées (PhotoCraft Levels::auto). Un histogramme vide ne change rien
LevelsChannel autoLevelsChannel(LevelsChannel c, const std::array<int, 256>& histogram);
// Le même réglage en Courbes : par couche, les deux extrémités et, si le gamma bouge, le point du milieu
Adjustment levelsToCurves(const Adjustment& levels);
// Outil Pinceau de réglage : le réglage d'un calque qu'il crée, déjà visible (valeurs relevées par PhotoCraft sur
// Photoshop, pas les valeurs neutres de Calque › Nouveau calque de réglage). La Correspondance de la couleur part sans
// table : le look intégré de Photoshop n'est pas à nous
Adjustment adjustmentBrushStart(Adjustment::Kind kind);
// Graines du Grain : chacune suit la précédente, depuis un départ tiré au lancement ; 0 reste aux calques qui n'en ont pas
// encore reçu (PhotoCraft #25442)
int nextGrainSeed();
// Donne la graine suivante à un grain visible qui n'en a pas
void assignGrainSeed(Adjustment& a);

// Egaliser : histogramme des trois couches (pondéré par la sélection si fromSelection), courbe cumulée
// appliquée à toute la zone choisie (la sélection, ou tout le calque si wholeLayer)
Rect equalize(Plane& layer, const Rect& docBounds, const Mask& selection, bool wholeLayer);

// Tons foncés/Tons clairs (Photoshop 25.4 mesuré par PhotoCraft) : un filtre de voisinage, pas un réglage par pixel
struct ShadowsHighlights {
    float shadowAmount = 35, shadowTone = 50, shadowRadius = 30;          // %, %, px
    float highlightAmount = 0, highlightTone = 50, highlightRadius = 30;  // %, %, px
    float color = 20, midtone = 0;                                        // -100..100
    float blackClip = 0.01f, whiteClip = 0.01f;                           // % de pixels écrêtés
};
Rect shadowsHighlights(Plane& layer, const Rect& docBounds, const ShadowsHighlights& p, const Mask& selection);
// Sur une image RVBA non prémultipliée (0..1), pour les tests
void shadowsHighlightsPixels(std::vector<std::array<float, 4>>& px, int w, int h, const ShadowsHighlights& p);

// Virage HDR, méthode Adaptation locale (PhotoCraft) : base floue de la luminance logarithmique compressée vers
// sa valeur la plus claire (qui devient blanche), détail renforcé, puis exposition, gamma, tons foncés et clairs,
// courbe de tonalité, vibrance et saturation. Valeurs par défaut de Photoshop.
// Les autres méthodes : Exposition et gamma (ces deux réglages seulement), Compression des tons clairs et Égaliser
// l'histogramme (sans réglage).
struct HdrToning {
    enum class Method : uint8_t { LocalAdaptation, EqualizeHistogram, ExposureGamma, HighlightCompression };
    Method method = Method::LocalAdaptation;
    bool smoothEdges = false;
    float radius = 7.68f, strength = 0.5296f;            // Lueur des contours : 1..500 px, 0,1..4
    float gamma = 1, exposure = 0, detail = 30;          // 0,01..9,99 ; -5..5 IL ; -100..300 %
    float shadow = 0, highlight = 0;                     // -100..100 %
    float vibrance = 0, saturation = 20;                 // -100..100 %
    CurvePoints curve{};                                 // courbe de tonalité sur la luminance ; vide = diagonale
    std::vector<uint8_t> corners{};                       // 1 pour un sommet sans tangente commune
};
void hdrToningPixels(std::vector<std::array<float, 4>>& px, int w, int h, const HdrToning& p);
// L'Adaptation locale seule ; meanAnchor : la base ramenée vers sa moyenne visible (Fusion HDR Pro)
void hdrLocalAdaptation(std::vector<std::array<float, 4>>& px, int w, int h, const HdrToning& p, bool meanAnchor);
// Flou gaussien approché (trois passes de boîte) d'un tampon w × h à n couches entrelacées
void gaussBlur(std::vector<float>& buf, int w, int h, int n, float sigma);
// Part de l'accentuation à retrancher selon la luminosité et le contraste de voisinage.
struct ToneFadeMask {
    std::array<float, 256> level, contrast;
};
ToneFadeMask toneFadeMask(int fade, int width);
Rect hdrToning(Plane& layer, const Rect& docBounds, const HdrToning& p);

// Courbes de PhotoCraft, exposées pour les tests
// Luminosité/Contraste, ancienne version : {avant, k, pivot, après} de (v + avant - pivot) × k + pivot + après. layer : la
// profondeur du document pour un calque de réglage, dont le pivot est 127 et le Contraste 100 une coupure nette en 8 et 16
// bits (#25569) ; vide pour la commande, dont le pivot est 128. wholeLevels : un calque RVB ou gris 8 bits prend le contraste
// en niveaux entiers.
std::array<float, 4> legacyBrightnessLine(float brightness, float contrast, std::optional<SampleType> layer, bool wholeLevels = true);
float modernBrightness(float v, float brightness);
float modernContrast(float v, float contrast);
int posterizeLevel(int v, int levels);
float levelsGamma(float u, float gamma);
// Point noir d'entrée, dans une grille de q niveaux. Une plage vide ou inversée est un seuil : la marche se place à
// mi-chemin entre le dernier échantillon noir et le suivant (PhotoCraft #25750).
float levelsBlackPoint(const LevelsChannel& c, float q);
// Saturation TSV (en lumière linéaire) après Vibrance, au-dessus et au-dessous de 0 ; v de -1 à 1, mx : maximum du pixel
float vibranceBoost(float v, float t, float mx, float skinShare);
float vibranceReduced(float v, float t, float mx);
// Vibrance puis Saturation (-100 à 100) d'une couleur sRVB, par l'ancienne méthode
std::array<float, 3> legacyVibrance(const std::array<float, 3>& c, float vibrance, float saturation);
float colorBalanceChannel(const std::array<std::array<float, 3>, 3>& tones, bool preserveLuminosity, int channel, float v);
float blackWhiteGray(const float c[3], const std::array<float, 6>& weights);
// Bouton Auto de Noir et blanc (recherche de PhotoCraft, pas celle de Photoshop) : les poids qui étalent les
// gris de l'image sur le plus de niveaux, en s'éloignant le moins des poids par défaut. pixels : sRGB 0 à 1
std::array<float, 6> autoBlackWhite(const std::vector<std::array<float, 3>>& pixels);
// Au plus 65 536 pixels pris régulièrement (une position qui varie d'une série à l'autre, pour ne pas suivre un
// motif périodique) ; count : le nombre de pixels, at(i) : le i-ième
std::vector<std::array<float, 3>> autoBlackWhiteSample(size_t count, const std::function<std::array<float, 3>(size_t)>& at);
void selectiveColor(float c[3], bool relative, const std::array<std::array<float, 4>, 9>& adjustments);
int levelsLevel(const LevelsChannel& ch, int v);

// Pipettes de Niveaux et de Courbes (« Définir le point noir / gris / blanc », règles de PhotoCraft) ; sample : la
// couleur de l'image sous le clic, 0..1 par couche. Noir et blanc : l'entrée de chaque couche vient sur la
// valeur prélevée ; gris : chaque couche est menée sur la luminance (Rec. 709) du prélèvement, qui perd sa
// dominante sans changer de clarté.
enum class PointPicker { Black, Gray, White };

// Remplacement de couleur (règles de PhotoCraft) avec plusieurs échantillons (« Ajouter à l'échantillon »,
// « Soustraire de l'échantillon ») ou des couleurs localisées : la couverture vient du comparateur de Plage de
// couleurs, puis le déplacement teinte (±180), saturation et luminosité (±100) dosé par elle
Rect replaceColorRange(Plane& layer, const Rect& docBounds, const Mask& selection, const ColorRangeOptions& range, float hue,
                       float saturation, float lightness);
// Le déplacement (teinte, saturation, luminosité) qui fait de from la couleur to, comme le sélecteur de la case
// Résultat de Photoshop ; hors de portée des curseurs, il va aussi loin qu'eux
std::array<float, 3> replaceColorShift(const std::array<float, 3>& from, const std::array<float, 3>& to);
// sample : la couleur dans l'espace des lignes du réglage, 0..1 (RVB ; clarté 1 − encre du cyan, du magenta et du jaune en
// CMJN, où le noir ne bouge jamais ; L, a, b en Lab, où seule la Luminosité bouge et le point gris n'existe pas, PhotoCraft #25748)
void levelsEyedropper(Adjustment& a, PointPicker picker, const std::array<float, 3>& sample);
void curvesEyedropper(Adjustment& a, PointPicker picker, const std::array<float, 3>& sample);
// La courbe échantillonnée aux 256 niveaux (spline cubique naturelle, constante hors des points extrêmes)
std::array<float, 256> curveSamples(const CurvePoints& points);
std::array<float, 256> hdrCurveSamples(const CurvePoints& points, const std::vector<uint8_t>& corners);
// La même chose pour une courbe au crayon : segments droits entre les points (identité sans deux points)
std::array<float, 256> curveMapSamples(const CurvePoints& map);
std::array<float, 256> curveOutputs(const CurvePoints& c, bool pencil);
// Passage au crayon : la courbe dessinée dans une table de 256 niveaux (vide pour une courbe neutre)
CurvePoints curveToMap(const CurvePoints& points);
// Retour aux points (« Modifier les points pour modifier la courbe ») : les extrémités, puis le niveau le plus
// éloigné de la spline, jusqu'à un niveau d'écart ou 16 points (PhotoCraft)
CurvePoints mapToCurve(const CurvePoints& map);
// Bouton Lisser : chaque niveau devient la moyenne de ses voisins, jusqu'à trois de chaque côté ; les extrémités
// restent (PhotoCraft)
void smoothCurveMap(CurvePoints& map);
// Tout le réglage au crayon, ou tout en points
void setCurvesPencil(Adjustment& a, bool pencil);

} // namespace img

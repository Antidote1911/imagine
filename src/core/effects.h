// Styles de calque de Photoshop (Calque › Style de calque) : ombre portée, ombre interne, lueurs externe et
// interne, contour, incrustations couleur, dégradé et motif, satin, biseautage et estampage. Les règles de rendu
// sont reprises de PhotoCraft (crates/compose/src/effects), qui les a mesurées sur Photoshop.
//
// Ordre de rendu, du bas vers le haut : ombres portées, lueurs externes, biseau externe, puis le calque (son
// contenu à l'opacité de fond) avec ses incrustations de motif, de dégradé et de couleur, le satin, les lueurs
// internes, les ombres internes, les contours et le biseau interne. Les effets extérieurs se fusionnent sur ce
// qui est dessous avec leur propre mode ; l'opacité du calque s'applique à l'ensemble.
#pragma once

#include "adjust.h"
#include "blend.h"
#include "blendnative.h"
#include "filllayer.h"
#include "pattern.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace img {

// Contour (courbe de transfert de la couverture d'un effet) : vide = Linéaire
struct FxContour {
    std::string name = "Linéaire";
    CurvePoints points{}; // entrée → sortie, 0 à 1
    bool corners = false; // segments droits entre les points (contours prédéfinis), sinon courbe lissée
    std::vector<uint8_t> mixed{}; // un drapeau par point quand seuls certains sont des angles (corners est alors vrai), sinon vide
    void setCorners(const std::vector<uint8_t>& flags); // un par point
    bool corner(size_t i) const { return i < mixed.size() ? mixed[i] != 0 : corners; }
    bool sameCurve(const FxContour& o) const { return points == o.points && corners == o.corners && mixed == o.mixed; }
    bool linear() const { return points.size() < 2 || (points.size() == 2 && points[0] == std::pair{0.f, 0.f} && points[1] == std::pair{1.f, 1.f}); }
};
std::vector<float> contourSamples(const FxContour& c); // la courbe tracée, à pas égaux de 0 à 1 ; vide : linéaire
// Contours prédéfinis de Photoshop, dans l'ordre de son sélecteur
std::vector<FxContour> builtinContours();

enum class FxKind : uint8_t { DropShadow, InnerShadow, OuterGlow, InnerGlow, Stroke, ColorOverlay, GradientOverlay, PatternOverlay, Satin, BevelEmboss, Count };
enum class StrokePosition : uint8_t { Outside, Inside, Center };
enum class BevelStyle : uint8_t { OuterBevel, InnerBevel, Emboss, PillowEmboss, StrokeEmboss };
enum class BevelTechnique : uint8_t { Smooth, ChiselHard, ChiselSoft };
enum class FxFill : uint8_t { Color, Gradient, Pattern }; // Type de remplissage (contour, lueurs)

struct Effect {
    FxKind kind = FxKind::DropShadow;
    bool enabled = true;
    BlendMode blend = BlendMode::Normal;
    float opacity = 1;                 // 0 à 1
    std::array<float, 3> color{};      // ombre, lueur, contour, incrustation, satin ; biseau : les tons clairs
    ExactInks inks{};                  // celles de color et shadowColor, quand elles en ont
    // Ombres, satin, biseau : lumière
    float angle = 120;                 // degrés, d'où vient la lumière (sens inverse des aiguilles d'une montre)
    float altitude = 30;               // biseau
    bool globalLight = true;           // « Utiliser l'éclairage global »
    float distance = 5;                // ombres, satin (pixels)
    float spread = 0;                  // Grossi (ombre portée, lueur externe) / Maigri (ombre et lueur internes), 0 à 1
    float size = 5;                    // pixels
    FxContour contour{};
    bool antiAlias = false;
    float noise = 0;                   // 0 à 1
    bool knocksOut = true;             // ombre portée : « Le calque masque l'ombre portée »
    // Lueurs
    bool precise = false;              // Technique : Précise (sinon Plus flou)
    float range = 0.5f;                // Étendue, 0,01 à 1
    float jitter = 0;                  // Variation, 0 à 1
    bool center = false;               // lueur interne : Source Centre (sinon Contour)
    FxFill fill = FxFill::Color;
    FillContent gradient{};            // dégradé (kind Gradient) : incrustation, contour, lueurs
    Pattern pattern{};                 // motif : incrustation, contour, texture du biseau
    float patternScale = 1;            // Échelle du motif (1 = 100 %)
    float patternAngle = 0;            // Incrustation de motif : angle du motif, en degrés
    bool link = true;                  // « Lier au calque »
    // Incrustation de motif : décalage du motif, depuis le coin du calque (lié) ou celui du document
    float phaseX = 0, phaseY = 0;
    bool loaded = false;               // boîte Style de calque : effet déjà en place, pas enregistré
    // Contour
    StrokePosition position = StrokePosition::Outside;
    // Satin
    bool invert = true;
    // Biseautage et estampage
    BevelStyle style = BevelStyle::InnerBevel;
    BevelTechnique technique = BevelTechnique::Smooth;
    float depth = 1;                   // Profondeur, 0,01 à 10 (1 = 100 %)
    bool up = true;                    // Direction : Haut
    float soften = 0;                  // Flou (pixels)
    FxContour gloss{};                 // Contour de brillance
    bool glossAntiAlias = false;
    BlendMode shadowBlend = BlendMode::Multiply; // Mode des tons foncés
    float shadowOpacity = 0.75f;
    std::array<float, 3> shadowColor{};
    bool bevelContour = false;         // élément Contour du biseau
    FxContour bevelContourCurve{};
    float bevelRange = 0.5f;
    bool texture = false;              // élément Texture du biseau
    float textureDepth = 1;            // -10 à 10 (1 = +100 %)
    bool textureInvert = false;
    bool dither = false;               // incrustation en dégradé : Simuler
    bool shapeBurst = false;           // contour en dégradé : Style « Forme éclatée »
};

struct LayerStyle;
// Valeurs par défaut de Photoshop pour chaque effet
Effect defaultEffect(FxKind kind);
// Ordre de la liste de Photoshop, celui d'un style qui a reçu un effet
inline constexpr FxKind kEffectOrder[] = {FxKind::BevelEmboss,  FxKind::Stroke,          FxKind::InnerShadow,    FxKind::InnerGlow, FxKind::Satin,
                                          FxKind::ColorOverlay, FxKind::GradientOverlay, FxKind::PatternOverlay, FxKind::OuterGlow, FxKind::DropShadow};
bool severalEffects(FxKind kind); // un style peut en avoir plusieurs de ce genre
// Dix contours et dix ombres portées au plus (PhotoCraft #15140, #14891) ; un style qui en a déjà plus les garde
bool fullOfEffects(const LayerStyle& style, FxKind kind);
// Un effet glissé d'un autre calque s'ajoute au style, ou y remplace le seul de son genre (PhotoCraft #1719, #16909).
// Faux : dix effets de ce genre déjà
bool receiveEffect(LayerStyle& style, const Effect& effect);
std::string effectName(FxKind kind); // nom du panneau Style de calque, traduit (UTF-8)

// Style d'un calque : ses effets dans l'ordre du panneau (le premier d'un même type est au-dessus), et
// l'interrupteur général (« Masquer tous les effets »)
struct LayerStyle {
    bool enabled = true;
    std::vector<Effect> items;
    bool active() const;
};

// Éclairage global du document (Calque › Style de calque › Éclairage global…)
struct GlobalLight {
    float angle = 120, altitude = 30;
};

// Pixels qu'un style peut atteindre au-delà de la forme du calque
int effectsMargin(const LayerStyle& s);

// Fusionne dans out (rectangle r du document, prémultiplié) le calque et ses effets. content : les pixels
// prémultipliés du calque (masques appliqués) sur big, qui contient r agrandi de deux fois la marge ; frame :
// le cadre du calque (ses pixels non transparents) pour les dégradés alignés sur le calque, canvas le document.
// shape (big.w × big.h valeurs, ou nullptr) : la forme des effets quand elle n'est pas l'alpha du contenu (« Les
// calques transparents définissent la forme » décochée : les masques seuls ; l'alpha du contenu agit alors comme
// l'opacité de fond). blendInterior : « Fusionner les effets intérieurs en tant que groupe » (règles de PhotoCraft).
void compositeWithEffects(const LayerStyle& style, const GlobalLight& light, BlendMode layerBlend, uint8_t opacity, uint8_t fill, const uint8_t* content,
                          Rect big, Rect frame, Rect canvas, uint8_t* out, std::ptrdiff_t stride, Rect r, const uint8_t* shape = nullptr,
                          bool blendInterior = false);

// D'où vient la forme des effets d'un calque (PhotoCraft effect_outline). Celle d'un calque de forme rempli est son tracé, pas ses
// pixels : un contour suit tout le tracé, même là où un dégradé s'efface, et passe le bord du document avec lui
enum class EffectShape {
    Content, // l'alpha du contenu
    Path,    // le tracé : pathEffectShape
    Line,    // l'alpha d'une forme sans fond, au tracé adouci ou au trait qui en déborde : un contour ne se voit pas à travers elle
    Layer    // tout le calque, quand ses parties transparentes ne définissent pas la forme
};

// Le même calcul en deux temps, pour les tuiles : les cartes des effets (forme, ombres, lueurs, biseaux, distances des
// contours), coûteuses, calculées une fois sur une zone (le calque et la portée de ses effets), puis découpées au
// rectangle d'une tuile et peintes sur lui ; content (et shape) sur la zone des cartes passées à paintEffects.
// gradientBox : le cadre d'une Incrustation en dégradé alignée sur le calque (frame sans lui)
struct EffectMaps {
    virtual ~EffectMaps() = default;
};
// strokesEnd : la forme vue par les contours s'arrête à ce rectangle (calque de remplissage : la zone de travail, PhotoCraft #16209)
std::shared_ptr<const EffectMaps> computeEffectMaps(const LayerStyle& style, const GlobalLight& light, const uint8_t* content, Rect area, Rect frame,
                                                    const uint8_t* shape = nullptr, std::optional<Rect> strokesEnd = std::nullopt);
// À passer à paintEffects. from : le même qu'à lui ; soft : la forme n'a pas de bord net à deviner (contour progressif, masque…)
std::shared_ptr<const EffectMaps> cropEffectMaps(const EffectMaps& maps, Rect r, EffectShape from = EffectShape::Content, bool soft = false);
// Les cartes de before après un changement de la forme : changed, les rectangles à relire, et values, ce qu'elle y vaut
// maintenant. Rien n'est refait au-delà de la portée des effets. La zone peut changer avec le cadre du calque : hors d'elle, la
// forme est vide. Rend before si rien ne change, et rien si tout est à recalculer
std::shared_ptr<const EffectMaps> updateEffectMaps(const std::shared_ptr<const EffectMaps>& before, Rect area, Rect frame, const std::vector<Rect>& changed,
                                                   const std::vector<std::vector<float>>& values);
// De combien agrandir la partie non vide de la forme pour que les cartes calculées sur cette seule zone soient, au bit près,
// celles qu'elles seraient sur area ; rien : il les faut sur area entière
std::optional<int> effectMapsAround(const LayerStyle& style, Rect area);
// from : d'où vient la forme. Dans Path et Layer, la transparence du contenu y agit comme une opacité de fond.
// vectorStroke : le contour d'un calque de forme (RVBA droit sur la zone des cartes), peint par-dessus les effets intérieurs
// et sous l'effet Contour ; textGamma : le gamma où se fond un calque de texte (blend.h) ; quand le calque se fond d'abord dans ce qui est dessous, il prend le mode du calque (PhotoCraft
// paint_vector_stroke, #21901)
void paintEffects(const EffectMaps& maps, const LayerStyle& style, BlendMode layerBlend, uint8_t opacity, uint8_t fill, const uint8_t* content, Rect frame,
                  Rect canvas, uint8_t* out, std::ptrdiff_t stride, Rect r, EffectShape from = EffectShape::Content, bool blendInterior = false,
                  std::optional<Rect> gradientBox = std::nullopt, const float* vectorStroke = nullptr, bool strokeOnCanvas = false, float textGamma = 1);
// Les mêmes en virgule flottante, couleurs droites (documents 16 et 32 bits, CMJN, Lab, gris). shape : la forme sur area ;
// color : une couleur sRVB des effets vers les tampons ; quantum : niveaux d'un dégradé tramé (0 : aucun arrondi) ;
// raster : calque de pixels (le contour prend aussi son intérieur translucide) ; content : le calque sur r, out : ce qui est dessous sur r, puis le résultat.
using EffectColor = std::function<std::array<float, 3>(const std::array<float, 3>& srgb, const ExactInks* held)>; // held : ses encres exactes
struct EffectPaint {
    BlendSpace space;
    float quantum = 0;
    EffectColor color;
    const DocumentColor* document = nullptr; // celui où se peignent les motifs
    float textGamma = 1; // calque de texte : le gamma où il se fond (les effets, eux, n'en ont pas)
};
std::shared_ptr<const EffectMaps> computeEffectMaps(const LayerStyle& style, const GlobalLight& light, std::vector<float> shape, Rect area, Rect frame,
                                                    const EffectColor& color, bool raster = true, std::optional<Rect> strokesEnd = std::nullopt,
                                                    bool cmyk = false); // cmyk : les dégradés vont d'un arrêt à l'autre dans les encres
void paintEffects(const EffectMaps& maps, const LayerStyle& style, BlendMode layerBlend, float opacity, float fill, const PxF* content, Rect frame, Rect canvas,
                  PxF* out, Rect r, EffectShape from, bool blendInterior, std::optional<Rect> gradientBox, const EffectPaint& exact,
                  const float* vectorStroke = nullptr, bool strokeOnCanvas = false);

// Enregistrement dans le fichier natif
std::vector<uint8_t> encodeStyle(const LayerStyle& s, const GlobalLight* light = nullptr);
std::optional<LayerStyle> decodeStyle(const uint8_t* data, size_t size);
std::vector<uint8_t> encodeLight(const GlobalLight& l);
std::optional<GlobalLight> decodeLight(const uint8_t* data, size_t size);

// Mise à l'échelle des effets (Calque › Style de calque › Mise à l'échelle des effets…) : tailles et distances
LayerStyle scaleStyle(LayerStyle s, float factor);
// Mise à l'échelle des effets : tailles et distances arrondies au pixel et tenues dans la plage de leur champ ; 100 % ne
// change rien (PhotoCraft #14989).
LayerStyle scaleStyleRounded(LayerStyle s, double percent);
// Pourcentage qui garde la taille imprimée d'un style copié à from ppp et collé à to ppp ; 100 pour l'arrondi d'un fichier
// (72 relu 72,009) et pour une résolution nulle (PhotoCraft #30534)
double printedPercent(double from, double to);

} // namespace img

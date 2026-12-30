// Filtres du menu Filtre (Flou, Netteté, Bruit…). Les règles et les noyaux viennent de PhotoCraft
// (crates/algo/src/blur.rs, sharpen/exact.rs, noise.rs), qui les a mesurés sur Photoshop.
//
// Les calculs travaillent sur une image RGBA en flottants non prémultipliés (0 à 1), w × h, rangée par lignes ;
// les filtres de voisinage prolongent les bords de l'image (comme Photoshop au bord du document) et mélangent
// les couleurs en prémultiplié.
#pragma once

#include "color.h"
#include "layer.h"
#include "mask.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace img {

using FloatImage = std::vector<float>; // RGBA non prémultiplié, 4 flottants par pixel

// Applique fn aux pixels du calque dans le document (zone docBounds), puis garde le résultat dosé par la
// sélection ; keepAlpha (pixels transparents verrouillés, masque de fusion) garde l'alpha d'avant. Rend la
// zone modifiée (dans le document). Avec skipUnchanged, un résultat identique en 8 bits conserve les tuiles
// originales et rend une zone vide.
// reach : ce que fn lit et change du calque qui dépasse du document (PhotoCraft) ; px commence en (x0, y0) du
// document, négatif quand le calque dépasse à gauche ou en haut.
enum class FilterReach {
    Canvas, // rien : le document seul (déformations, rendus)
    Source, // lu, pas changé (Dispersion)
    Layer,  // lu et changé sans sélection (flous, netteté, bruit…) ; avec une sélection, seulement lu
};
// samples : ce que le filtre reçoit d'un document 16 ou 32 bits, CMJN, Lab ou gris (sans objet en RVB 8 bits)
enum class FilterSamples {
    Image,    // son image RVB 8 bits ; settle() refait ensuite les valeurs exactes des pixels changés
    Rgb,      // ses couleurs exactes en RVB (linéaires en 32 bits)
    Channels, // ses couches mêmes, trois par trois : fn est rappelée pour le noir du CMJN (R = V = B)
    Together, // ses couches mêmes, toutes à la fois, par FilterExact::together
};
struct FilterExact {
    FilterSamples samples = FilterSamples::Image;
    // black : l'encre noire (R = V = B, même alpha), vide hors du CMJN
    // Réglée avec Rgb, elle remplace fn : px en RVB du document, sans black
    std::function<void(FloatImage& px, FloatImage& black, const DocumentColor& c, int w, int h, int x0, int y0)> together;
    std::optional<ColorMode> viaRgb{}; // le mode où il se calcule en RVB malgré samples
    // Réglée, elle remplace fn : les couches du document (RVB et alpha avec Rgb) entrelacées, alpha en dernier, format le leur
    std::function<void(std::vector<float>& px, PixelFormat format, int w, int h, int x0, int y0)> native{};
    bool wholeCover = false; // un pixel sélectionné, même à peine, prend le résultat entier (Antipoussière)
    bool fadesColor = false; // en RVB, le long d'une sélection progressive, la couleur change moins que la luminosité (Réduction du bruit)
};
// Un filtre qui traite chaque couche seule : fn(px, w, h, x0, y0, first), first le numéro de la première des trois couches de
// px (0, ou 3 pour l'encre noire). light : en CMJN, il reçoit la clarté (1 − encre), comme en RVB
FilterExact perChannel(std::function<void(FloatImage& px, int w, int h, int x0, int y0, int first)> fn, bool light, std::optional<ColorMode> viaRgb = {});
// Un filtre qui choisit des pixels selon leur luminance : fn(px, luma, w, h, x0, y0), la même luminance pour toutes les couches
FilterExact byLuma(std::function<void(FloatImage& px, const std::vector<float>& luma, int w, int h, int x0, int y0)> fn);
// Une couleur sRVB dans les couches du document (R = V = B en gris ; la quatrième est l'encre noire)
std::array<float, 4> filterColor(const DocumentColor& c, const std::array<float, 3>& srgb);
// Luminance de chaque pixel (Rec. 601) : d'une image RVB, ou des couches d'un document
std::vector<float> filterLuma(const FloatImage& px);
std::vector<float> filterLuma(const FloatImage& px, const FloatImage& black, const DocumentColor& c);

Rect applyFilter(Plane& layer, const Rect& docBounds, const Mask& selection, bool keepAlpha,
                 const std::function<void(FloatImage& px, int w, int h, int x0, int y0)>& fn, bool skipUnchanged = false,
                 FilterReach reach = FilterReach::Canvas, const FilterExact& exact = {});

// Un filtre sur un masque ou une couche alpha, à sa profondeur : native reçoit une seule couche (format.coverage)
Rect applyCoverageFilter(Plane& mask, const Rect& docBounds, const Mask& selection,
                         const std::function<void(std::vector<float>& px, PixelFormat format, int w, int h, int x0, int y0)>& native,
                         FilterReach reach = FilterReach::Canvas);

// Noyau du flou gaussien de rayon radius (son écart type) : en dessous de 1, la largeur est choisie pour que
// la variance soit exactement radius² (PhotoCraft, gaussian_blur_kernel)
std::vector<float> gaussianBlurKernel(float radius);
// Largeurs (impaires) de n flous par moyenne successifs qui font un flou gaussien d'écart type sigma (Kovesi)
std::vector<int> boxesForGauss(float sigma, int n);

void gaussianBlur(FloatImage& px, int w, int h, float radius);  // Flou gaussien
void boxBlur(FloatImage& px, int w, int h, int radius);         // Flou par moyenne
// Flou : noyau fixe [0 1 0 ; 1 4 1 ; 0 1 0] / 8, la couleur pondérée par l'alpha ; locked (pixels transparents verrouillés) : la
// couleur seule, l'alpha reste. Sur 8 bits, en nombres entiers. black : l'encre noire du CMJN
void basicBlur(FloatImage& px, FloatImage* black, int w, int h, PixelFormat format, bool locked);
void blurMore(FloatImage& px, int w, int h);                    // Plus flou : [1 2 1 ; 2 2 2 ; 1 2 1] / 14
void averageColor(FloatImage& px, int w, int h, const std::vector<uint8_t>* weights); // Moyenne
// Accentuation : quantité en %, rayon en pixels, seuil en niveaux (Netteté : 60 %, 0,5 ; Plus net : 150 %, 0,6 ;
// Contours plus nets : 100 %, 0,8, seuil 6)
void unsharpMask(FloatImage& px, int w, int h, float amount, float radius, float threshold, bool unbounded = false);
// Ajout de bruit : quantité en %, uniforme ou gaussien, monochromatique ; bruit fonction de la position dans le
// document (x0, y0 : coin de l'image) et de la graine. lightness : monochromatique, il ne touche que la première couche (L du Lab)
void addNoise(FloatImage& px, int w, int h, int x0, int y0, float amount, bool gaussian, bool monochromatic, uint32_t seed, int first = 0,
              bool lightness = false);
// Médiane d'un carré de 2 × radius + 1 pixels de côté, coins compris (chaque couche à part, PhotoCraft #30809). Avec un seuil
// (Antipoussière), un pixel prend la médiane de toutes ses couches si l'une s'en écarte de plus de threshold niveaux, sinon il les garde toutes.
// black : l'encre noire du CMJN, qui compte avec les autres ; separate : chaque couche décide seule (Multicouche)
// exact : sans arrondir à 256 niveaux (document 16 ou 32 bits)
// visible (sans threshold) : seuls les pixels visibles comptent, l'alpha et les pixels vides restent (transparence verrouillée, PhotoCraft #30812)
void median(FloatImage& px, int w, int h, int radius, float threshold = -1, bool exact = false, FloatImage* black = nullptr, bool separate = false,
            bool visible = false);
// Flou de surface : moyenne sur un carré de rayon radius, pondérée par max(0, 1 - |v - v0| / t), t = seuil × 2,5
// (Flou intérieur : rayon 2, seuil 12)
// exact : sans ranger les valeurs en 256 niveaux (couches 16 et 32 bits)
constexpr int kSurfaceTile = 256; // côté des carreaux du calcul exact aux grands rayons
void surfaceBlur(FloatImage& px, int w, int h, int radius, float threshold, bool exact = false);

// Passe-haut : 0,5 + (pixel - flou gaussien de rayon radius). middle remplace ce 0,5 pour la deuxième et la troisième couche : les
// couches a et b d'un document Lab 16 bits sont neutres à 128/255 (PhotoCraft #30324)
void highPass(FloatImage& px, int w, int h, float radius, float middle = 0.5f);
// Minimum ou Maximum sur un carré (Conserver : Équerrage) ou un disque (Arrondi), couches à part
void minMax(FloatImage& px, int w, int h, float radius, bool maximum, bool round);
// Translation de dx, dy pixels dans l'image ; zones indéfinies : remplies de fill (transparent, ou la couleur
// d'arrière-plan), répétition des pixels du bord, ou bouclage
enum class Undefined { Fill, Repeat, Wrap };
void offset(FloatImage& px, int w, int h, int dx, int dy, Undefined undefined, const float fill[4]);
// Mosaïque : moyenne de cellules carrées de cell pixels, alignées sur le coin du document (x0, y0 : coin de l'image)
void mosaic(FloatImage& px, int w, int h, int x0, int y0, int cell);
// Estampage : relief gris d'après l'écart de luminosité le long de l'angle (degrés), hauteur en pixels, gain en %
void emboss(FloatImage& px, int w, int h, float angle, float height, float amount);
void findEdges(FloatImage& px, int w, int h); // Tracé des contours : Sobel par couche, contours sombres sur blanc
void solarize(FloatImage& px, int w, int h);  // Solarisation : les valeurs au-dessus de 0,5 sont inversées

// Flou directionnel : moyenne d'échantillons sur un segment centré, angle en degrés, distance en pixels
void motionBlur(FloatImage& px, int w, int h, float angle, float distance);
// Flou radial dans le cadre (centre en fraction du cadre) : Rotation (arc de amount degrés) ou Zoom ; qualité
// Brouillon, Bonne, Supérieure (au plus 64, 256, 4096 intervalles)
enum class RadialMethod { Spin, Zoom };
void radialBlur(FloatImage& px, int w, int h, Rect frame, float amount, RadialMethod method, int quality, float cx, float cy);

// Torsions, dans le cadre (zone de la sélection, sinon l'image) : correspondance inverse et échantillonnage
// bilinéaire, bords du cadre répétés
void twirl(FloatImage& px, int w, int h, Rect frame, float angle);        // Tourbillon (degrés)
void pinch(FloatImage& px, int w, int h, Rect frame, float amount);       // Contraction (-100 à 100 %)
enum class SpherizeMode { Normal, Horizontal, Vertical };
void spherize(FloatImage& px, int w, int h, Rect frame, float amount, SpherizeMode mode); // Sphérisation
enum class RippleSize { Small, Medium, Large };
// scale : ici et plus bas, px est l'image réduite d'autant (l'aperçu pendant un geste) et les longueurs du motif suivent
void ripple(FloatImage& px, int w, int h, Rect frame, float amount, RippleSize size, float scale = 1); // Ondulation
float rippleReach(float amount, RippleSize size); // le plus grand déplacement, en pixels
enum class WaveType { Sine, Triangle, Square };
struct WaveSpec {
    int generators = 5;
    float wavelengthMin = 10, wavelengthMax = 120, amplitudeMin = 5, amplitudeMax = 35;
    WaveType type = WaveType::Sine;
    bool wrap = false; // zones non définies : boucler, sinon répéter les pixels du bord
    uint32_t seed = 0;
    int scaleH = 100, scaleV = 100; // amplitude du déplacement par axe, en pourcentage
};
void wave(FloatImage& px, int w, int h, Rect frame, const WaveSpec& spec);              // Onde
void polarCoordinates(FloatImage& px, int w, int h, Rect frame, bool toPolar);          // Coordonnées polaires

// Nuages entre la couleur de premier plan et celle d'arrière-plan (opaques) ; par différence, soustraits des
// pixels (alpha gardé). Taille des nuages : le quart du plus grand côté de l'image
// frame : le cadre du motif (le document) dans px, quand px en dépasse ; vide, px entier
void clouds(FloatImage& px, int w, int h, uint32_t seed, bool difference, const float fg[3], const float bg[3], Rect frame = {});
// luma : luminance de chaque pixel (filterLuma)
void facet(FloatImage& px, const std::vector<float>& luma, int w, int h); // Facettes : moyenne du quadrant 3 × 3 le plus uni
inline void facet(FloatImage& px, int w, int h) { facet(px, filterLuma(px), w, h); }
void fragment(FloatImage& px, int w, int h); // Fragmentation : moyenne de quatre copies décalées de 4 pixels
enum class DiffuseMode { Normal, DarkenOnly, LightenOnly, Anisotropic };
// Diffusion. byChannel : Obscurcir et Eclaircir gardent le plus sombre ou le plus clair des deux pixels, couche par couche (RVB et
// gris, PhotoCraft #29464) ; ailleurs, le voisin entier s'il est plus sombre ou plus clair
void diffuse(FloatImage& px, const std::vector<float>& luma, int w, int h, int x0, int y0, DiffuseMode mode, uint32_t seed, bool byChannel);
inline void diffuse(FloatImage& px, int w, int h, int x0, int y0, DiffuseMode mode, uint32_t seed) { diffuse(px, filterLuma(px), w, h, x0, y0, mode, seed, true); }
// Courbes de niveau : lignes noires sur blanc là où chaque couche franchit le niveau. Inférieur les pose sur les pixels au niveau ou
// au-dessus qui en touchent un plus bas, Supérieur sur ceux au niveau ou en dessous qui en touchent un plus haut ; en 8 bits, aussi
// sur le blanc pur à côté d'un pixel plus sombre (PhotoCraft #32261, #32262). channels : couches tracées ; ink : clarté d'une encre
void traceContour(FloatImage& px, int w, int h, float level, bool upper, SampleType sample = SampleType::U8, int channels = 3, bool ink = false);
void traceContour(FloatImage& px, FloatImage& black, const DocumentColor& c, int w, int h, float level, bool upper); // sur les couches d'un document
enum class WindMethod { Wind, Blast, Stagger };
// Soufflerie : d'une image RVB, ou sur les couches d'un document. frame : le cadre de Décalage (la sélection), qui tourne des lignes
// entières ; vide, px entier
void wind(FloatImage& px, int w, int h, int x0, int y0, WindMethod method, bool fromRight, uint32_t seed, Rect frame = {});
void wind(FloatImage& px, FloatImage& black, const DocumentColor& c, int w, int h, int x0, int y0, WindMethod method, bool fromRight, uint32_t seed, Rect frame = {});

// Filtre › Esthétiques › Peinture à l'huile (PhotoCraft, crates/algo/src/oil.rs) : lissage le long du champ de
// directions du tenseur de structure (convolution intégrale de ligne), stries de poils, relief éclairé
struct OilSpec {
    float stylization = 4;  // 0,1 à 10
    float cleanliness = 5;  // 0 à 10
    float scale = 1;        // 0,1 à 10
    float bristleDetail = 5; // 0 à 10
    bool lighting = true;
    float angle = -60;      // degrés
    float shine = 1;        // 0 à 10
};
void oilPaint(FloatImage& px, int w, int h, int x0, int y0, const OilSpec& spec);
void oilPaint(FloatImage& px, FloatImage& black, const DocumentColor& c, int w, int h, int x0, int y0, const OilSpec& spec);

// Filtre › Esthétiques › Extrusion (PhotoCraft, stylize2.rs) : la zone est découpée en cases carrées, poussées
// vers l'observateur en blocs (faces avant décalées loin du centre, côtés ombrés) ou en pyramides
struct ExtrudeSpec {
    bool pyramids = false;
    float size = 30;  // 2 à 255
    float depth = 30; // 1 à 255
    bool levelBased = false; // hauteur d'après la luminosité de la case, sinon au hasard
    bool solidFront = false;
    bool maskIncomplete = false;
    uint32_t seed = 0;
    float scale = 1; // l'image est réduite d'autant ; taille et profondeur restent celles de la pleine résolution
};
void extrude(FloatImage& px, int w, int h, const ExtrudeSpec& spec);
void extrude(FloatImage& px, FloatImage& black, const DocumentColor& c, int w, int h, const ExtrudeSpec& spec);

// Filtre › Bruit › Réduction du bruit (PhotoCraft, denoise.rs) : lissage de la luminance qui respecte les bords
// (filtre guidé), lissage de la chrominance guidé par la luminance nettoyée, accentuation des détails
struct DenoiseSpec {
    float strength = 6;      // Intensité, 0 à 10
    float preserve = 60;     // Conserver les détails, %
    float color = 45;        // Réduire le bruit de la couleur, %
    float sharpen = 25;      // Accentuer les détails, %
    bool jpeg = false;       // Supprimer l'artefact JPEG
    // Le mode Avancé effectue d’abord une passe indépendante sur chaque couche RVB.
    struct Channel {
        float strength = 0, preserve = 60;
        bool operator==(const Channel&) const = default;
    };
    bool advanced = false;
    std::array<Channel, 3> rgb{};
    bool operator==(const DenoiseSpec&) const = default;
};
// lab : px est en Lab, la clarté et les deux chrominances sont déjà séparées
void reduceNoise(FloatImage& px, int w, int h, int x0, int y0, const DenoiseSpec& spec, bool lab = false);

// Filtre › Rendu › Halo (PhotoCraft, lens_flare.rs, tables mesurées sur Photoshop) : disques, traînées et
// rayons d'un reflet d'objectif, éclaircissant l'image ; centre en fraction de la zone (0..1), luminosité
// 10 à 300 %
enum class FlareLens { Zoom, Prime35, Prime105, Movie };
struct Path;

// Filtre › Rendu › Eclairage (PhotoCraft, render.rs) : lumières spot, point ou infinie sur la surface de l'image,
// éventuellement en relief d'après une couche de texture. Positions en fraction de la zone (0..1).
struct LightSpec {
    enum class Kind { Spot, Point, Infinite } kind = Kind::Spot;
    float x = 0.25f, y = 0.2f, z = 0.6f;            // position ; z en fraction du petit côté
    float targetX = 0.5f, targetY = 0.55f;          // spot : point visé
    float angle = 135, elevation = 45;              // infinie : direction (degrés)
    float color[3] = {1, 1, 1};
    float intensity = 75;                           // -100 à 100
    float cone = 45;                                // spot : demi-angle du cône (1 à 89)
    float hotspot = 50;                             // spot : ton direct, % du cône
    float radius = 0.8f;                            // point : portée en fraction du petit côté
};
struct LightingSpec {
    std::vector<LightSpec> lights{LightSpec{}};
    float gloss = 0, metallic = 0, exposure = 0, ambience = 8; // -100 à 100
    float ambient[3] = {1, 1, 1}; // couleur de la lumière ambiante (Photoshop ; PhotoCraft n'a que le blanc)
    enum class Texture { None, Red, Green, Blue, Alpha, Luminance } texture = Texture::None;
    float height = 50; // 0 à 100
    bool whiteIsHigh = true;
};
// canvas : le document dans px, repère des positions (vide : toute l'image)
void lightingEffects(FloatImage& px, int w, int h, const LightingSpec& spec, Rect canvas = {});

// Filtre › Galerie d'effets de flou (PhotoCraft, gallery.rs) : flou gaussien variable d'un pixel à l'autre,
// mélange de niveaux de flou. Positions en fraction de la zone, distances en fraction du petit côté ; flou en
// pixels (0 à 500).
// Ce qu'un ou plusieurs flous de la galerie ont fait à chaque pixel : la part de l'image restée nette, et à quel point elle a
// perdu son grain (0 net, 1 dès GalleryTrace::full pixels de flou)
struct GalleryTrace {
    std::vector<float> sharp, soft;
    float full = 2;
    void add(size_t pixel, float keep, float spread)
    {
        sharp[pixel] *= keep;
        soft[pixel] = std::max(soft[pixel], std::min(spread / full, 1.f));
    }
};
void tiltShift(FloatImage& px, int w, int h, float blur, float centerX, float centerY, float angle, float focus, float transition, Rect canvas = {}, GalleryTrace* trace = nullptr);
struct IrisPin {
    float x = 0.5f, y = 0.5f;
    float radiusX = 0.35f, radiusY = 0.25f;
    float angle = 0;
    float roundness = 0; // 0 (ellipse) à 100 (rectangle arrondi)
    float feather = 0.5f; // cœur net, fraction de l'ellipse
    float blur = 15;
};
void irisBlur(FloatImage& px, int w, int h, const std::vector<IrisPin>& pins, Rect canvas = {}, GalleryTrace* trace = nullptr);
struct FieldPin {
    float x = 0.5f, y = 0.5f;
    float blur = 15;
};
void fieldBlur(FloatImage& px, int w, int h, const std::vector<FieldPin>& pins, Rect canvas = {}, GalleryTrace* trace = nullptr);
// Effets de mouvement (stroboscope) de Flou de tracé et Flou de rotation, que PhotoCraft n'a pas : à 0 % le flou est continu, à
// 100 % il ne reste que les flashs, répartis également dans le mouvement ; entre les deux, les deux images se mêlent (Adobe)
struct Strobe {
    float strength = 0; // 0 à 100
    float flashes = 4;  // 1 à 100
    float duration = 2; // Flou de rotation : longueur de chaque flash, en degrés
    bool operator==(const Strobe&) const = default;
};
// Flou de rotation : dans chaque ellipse, flou le long d'arcs autour de son centre (blurAngle degrés)
struct SpinPin {
    float x = 0.5f, y = 0.5f;
    float radiusX = 0.3f, radiusY = 0.3f;
    float angle = 0;
    float blurAngle = 15; // 0 à 360
    float turnX = 0, turnY = 0; // point de rotation, dans l'ellipse : 0 au centre, 1 au bout de chaque axe
};
void spinBlur(FloatImage& px, int w, int h, const std::vector<SpinPin>& pins, Rect canvas = {}, GalleryTrace* trace = nullptr, const Strobe& strobe = {});
// Flou de tracé : flou directionnel qui suit les tracés (tangentes pondérées par l'inverse de la distance), de
// longueur Vitesse ; Effilé (%) fait baisser la lumière de chaque traînée vers ses deux bouts
struct BlurPath {
    std::vector<std::array<float, 2>> points{{0.2f, 0.5f}, {0.8f, 0.5f}};
    float speed = 50;
    float taper = 0;
    // Ce qui suit manque à PhotoCraft. Flou centré : les pixels des deux côtés ; sinon ceux d'un seul, et la traînée
    // reste derrière l'image. Formes de flou : à chaque bout, sa vitesse (% de Vitesse) et sa direction (degrés, par
    // rapport au tracé), qui passent de l'une à l'autre le long du tracé
    bool centered = true;
    struct End {
        float speed = 100, angle = 0; // 0 à 200, -180 à 180
        float bend = 0; // courbure : l'angle dont tourne l'arc de la traînée d'un bout à l'autre, -180 à 180 ; sa corde a la longueur du flou
        bool operator==(const End&) const = default;
    };
    std::array<End, 2> ends{};
    bool shaped() const { return ends != std::array<End, 2>{}; }
};
void pathBlur(FloatImage& px, int w, int h, const std::vector<BlurPath>& paths, Rect canvas = {}, GalleryTrace* trace = nullptr, const Strobe& strobe = {});

// Les effets de la galerie que PhotoCraft n'a pas. Les réglages sont ceux de Photoshop, les formules d'Imagine : Adobe ne
// publie pas les siennes. Le bokeh éclaircit, avant le flou, les tons de la gamme de lumières, là seulement où l'image devient
// floue (Champ, Diaphragme, Inclinaison-Décalage) ; le bruit rend du grain à ce que n'importe quel flou de la galerie a lissé
struct GalleryEffects {
    float light = 0, color = 0;              // Lumière bokeh, Couleur bokeh : 0 à 100
    float rangeLow = 191, rangeHigh = 255;   // Gamme de lumières : 0 à 255
    float noise = 0;                         // Quantité : 0 à 100
    float size = 25, roughness = 50;         // Taille et Rugosité du grain : 0 à 100
    float tint = 0;                          // Couleur : 0 (gris) à 100
    float highlights = 100;                  // Tons clairs : ce qu'ils reçoivent du bruit, 0 à 100
    // Grain : Taille et Rugosité ; Gaussien et Uniforme : une valeur par pixel, comme Filtre › Bruit › Ajout de bruit
    enum class Noise { Grain, Gaussian, Uniform } kind = Noise::Grain;
    bool bokeh() const { return light > 0 || color > 0; }
    bool any() const { return bokeh() || noise > 0; }
    bool operator==(const GalleryEffects&) const = default;
};
using GalleryBlur = std::function<void(FloatImage& px, GalleryTrace* trace)>;
// focus puis motion (l'un ou l'autre peut manquer), avec les effets, sur les couches du document (black : l'encre noire, vide
// hors du CMJN). canvas : repère du grain ; scale : réduction de l'aperçu
void blurGallery(FloatImage& px, FloatImage& black, const DocumentColor& c, int w, int h, Rect canvas, const GalleryEffects& fx, const GalleryBlur& focus,
                 const GalleryBlur& motion, float scale = 1);

// Filtre › Flou › Flou de l'objectif (PhotoCraft, blur2.rs) : noyau en forme de diaphragme (polygone arrondi
// par la courbure), spéculaires éclaircies avant le flou, rayon selon l'écart à la distance focale dans la
// carte de profondeur, puis bruit
struct LensSpec {
    float radius = 15;     // 0 à 100
    int blades = 6;        // 3 à 8
    float curvature = 0;   // 0 à 100
    float rotation = 0;    // degrés
    enum class Depth { None, Transparency, Map } depth = Depth::None;
    float focal = 0;       // 0 à 255
    bool invert = false;
    float brightness = 0;  // 0 à 100
    float threshold = 255; // 0 à 255
    float noise = 0;       // 0 à 100
    bool gaussian = false;
    bool mono = false;
    uint32_t seed = 0;
    int previewStep = 1; // 1 pour le résultat final et l'aperçu précis
    bool fullNoise = false; // document RVB 8 bits : le bruit entier ; lensBlur le règle elle-même sur ses couleurs
};
// Réduction du seul aperçu rapide, limitée par le zoom en pixels physiques.
int lensPreviewStep(int width, int height, double zoom);
// depthMap : w × h valeurs 0..1 (Depth::Map)
void lensBlur(FloatImage& px, int w, int h, int x0, int y0, const LensSpec& spec, const std::vector<float>* depthMap = nullptr);
// Sur les couches du document (FilterSamples::Together)
void lensBlur(FloatImage& px, FloatImage& black, PixelFormat format, int w, int h, int x0, int y0, const LensSpec& spec, const std::vector<float>* depthMap = nullptr);
// Filtre › Flou › Flou de forme. Masque analytique de côté 2 × plafond(rayon) + 1 ou couverture
// du tracé personnalisé de la bibliothèque, avec la même orientation que la vignette.
enum class BlurShape { Circle, Ring, Square, Diamond, Triangle, Hexagon, Star, Heart, Cross };
std::vector<float> blurShapeMask(float radius, BlurShape shape);
void shapeBlur(FloatImage& px, int w, int h, float radius, BlurShape shape);
void shapeBlur(FloatImage& px, int w, int h, float radius, const Path& shape);
void lensFlare(FloatImage& px, int w, int h, float brightness, float centerX, float centerY, FlareLens lens, Rect canvas = {}, float scale = 1);

// Désentrelacement : les lignes paires ou impaires (comptées à partir de 1 en haut de bounds, toute l'image si elle est vide)
// sont remplacées par interpolation (quatre lignes voisines en 8 et 16 bits, la moyenne de deux en 32 bits) ou par duplication
// (ligne du dessus)
void deinterlace(FloatImage& px, int w, int h, bool eliminateEven, bool interpolate, Rect bounds = {}, SampleType sample = SampleType::U8);
void ntscColors(FloatImage& px, int w, int h); // Couleurs NTSC : les couleurs très saturées sont assombries
// Personnalisé : noyau 5 × 5 (25 valeurs par lignes, 0 = sans effet), échelle et décalage
void customKernel(FloatImage& px, int w, int h, const std::array<float, 25>& kernel, float scale, float offset, bool whole = false); // whole : document RVB 8 bits
enum class HsbModel { Rgb, Hsb, Hsl };
// TSL/TSI. byteHue : document RVB 8 bits, où la teinte compte 256 pas par tour au lieu de 255 (PhotoCraft #30236)
void hsbHsl(FloatImage& px, int w, int h, HsbModel input, HsbModel output, bool byteHue = false);
// Couleur en transparence : retire key des pixels, qui deviennent d'autant plus transparents qu'ils en sont proches ; posés sur
// un fond de cette couleur, ils redonnent l'image. Par couche, un écart d'au plus transparency s'efface, à partir d'opacity il
// reste opaque (0 à 1, PhotoCraft #1576, #13433)
void colorToAlpha(FloatImage& px, const std::array<float, 3>& key, float transparency = 0, float opacity = 1);
// Rééclairage : l'ombrage de l'image (sa luminance floutée) laisse la place à celui d'une lampe (PhotoCraft #735). side : le petit
// côté du document, dont dépend le flou
struct RelightSpec {
    float angle = 45;     // degrés, 0 à droite, 90 en haut
    float elevation = 40; // 0 à 90
    float intensity = 40; // 0 à 100 ; 0 ne change rien
    float ambient = 55;   // 0 à 100
    float warmth = 0;     // -100 (froide) à 100 (chaude)
    float softness = 25;  // 1 à 100
};
void relight(FloatImage& px, int w, int h, const RelightSpec& spec, int side);
// Cristallisation : cellules de Voronoï autour de points tirés, chacune de la couleur de son point
void crystallize(FloatImage& px, int w, int h, int x0, int y0, float cell, uint32_t seed);
// Pointillisme : points de taille variable sur un fond de la couleur d'arrière-plan
void pointillize(FloatImage& px, int w, int h, int x0, int y0, float cell, uint32_t seed, const float background[3], bool ink = false);
enum class MezzotintType { FineDots, MediumDots, GrainyDots, CoarseDots, ShortLines, MediumLines, LongLines, ShortStrokes, MediumStrokes, LongStrokes };
void mezzotint(FloatImage& px, int w, int h, int x0, int y0, MezzotintType type, uint32_t seed, int first = 0);
// Demi-teintes couleur : trames tournées (angles des couches en degrés), rayon maximal des points en pixels
void colorHalftone(FloatImage& px, PixelFormat format, int w, int h, float maxRadius, const std::array<float, 4>& angles, int x0 = 0, int y0 = 0);
void colorHalftone(FloatImage& px, int w, int h, float maxRadius, const float angles[3], int x0 = 0, int y0 = 0);

// Cisaillement : chaque ligne glisse de la courbe, une spline cubique naturelle passant par points (t de la première ligne à la
// dernière, 0 à 1 ; décalage en demi-hauteurs, -1 à 1), mesurée dans Photoshop (PhotoCraft #31925, #31926) ; zones non
// définies : boucler, sinon répéter les pixels du bord
void shear(FloatImage& px, int w, int h, Rect frame, std::vector<std::array<float, 2>> points, bool wrap);
// Filtre › Torsion › Dispersion (PhotoCraft, distort2.rs) : la première couche de la carte (rouge) décale
// horizontalement, la deuxième (vert) verticalement ; le gris moyen ne décale pas ; 100 % et un contraste
// plein décalent de 128 px. La carte (mw × mh, RGBA non prémultiplié) est étirée sur le cadre ou juxtaposée.
void displace(FloatImage& px, int w, int h, Rect frame, float scaleX, float scaleY, bool stretch, bool wrap, const FloatImage& map, int mw, int mh,
              bool levels = true, float scale = 1); // levels : carte 8 bits, dont le zéro est le niveau 128 ; sinon la moitié
// Une Dispersion dynamique emporte deux couches de 8 bits (PhotoCraft, displace_map.rs).
// La carte est partagée entre les états d’historique et les réglages successifs du filtre.
struct DisplaceMap {
    static constexpr int64_t maxPixels = int64_t{1} << 24;
    static constexpr int64_t maxReadPixels = int64_t{1} << 26; // cartes déjà incorporées dans un PSD
    int w = 0, h = 0;
    std::array<std::vector<uint8_t>, 2> planes;
    static bool fits(int w, int h, int64_t limit = maxPixels) { return w > 0 && h > 0 && int64_t(w) * h <= limit; }
    // Carte prise dans un document de 16 ou de 32 bits, à sa précision : planes est alors vide
    std::array<std::vector<uint16_t>, 2> words;
    std::array<std::vector<float>, 2> floats; // de 0 à 1
    int bits() const { return !floats[0].empty() ? 32 : !words[0].empty() ? 16 : 8; }
    bool valid() const
    {
        if (!fits(w, h, maxReadPixels)) return false;
        const size_t n = size_t(w) * h;
        const auto full = [n](const auto& a) { return a[0].size() == n && a[1].size() == n; };
        const auto none = [](const auto& a) { return a[0].empty() && a[1].empty(); };
        return (full(planes) && none(words) && none(floats)) || (none(planes) && full(words) && none(floats)) || (none(planes) && none(words) && full(floats));
    }
    // Décalage que demande la case i de la couche c, en pixels à 100 %. Le zéro est le niveau 128 en 8 bits, 32 768 en
    // 16 bits et la moitié en 32 bits
    float shift(size_t i, int c) const
    {
        const auto k = static_cast<size_t>(c);
        if (!planes[k].empty()) return static_cast<float>(planes[k][i]) - 128;
        if (!words[k].empty()) return (static_cast<float>(words[k][i]) - 32768) / 256;
        return (std::clamp(floats[k][i], 0.f, 1.f) - 0.5f) * 256;
    }
    bool operator==(const DisplaceMap&) const = default;
};
class Document;
// Carte prise dans le document même (displacelink.h) : elle est posée sur frame, une partie du document, au lieu de
// s'étirer sur ce que lit le filtre. Un filtre sans ce lien garde la carte incorporée d'un autre document.
struct DisplaceLink {
    enum class Source : uint8_t {
        Frozen, // plus rien à suivre : la carte reste celle qu'on a
        Layer,  // un calque ou un groupe, par son uid
        Below   // tout ce qui se trouve sous le calque ; layer est alors son propre uid
    };
    Source source = Source::Frozen;
    uint64_t layer = 0;
    Rect frame;
    // Les seuls calques que montre la carte, tels qu'ils étaient (tuiles partagées avec le document) : la carte en est
    // tirée à la demande. Pas enregistré : le fichier garde la carte elle-même.
    std::shared_ptr<const Document> seen;
    bool pending = false; // la carte lue dans le fichier attendait encore son calcul
    bool operator==(const DisplaceLink&) const = default;
};
struct Displacement {
    std::shared_ptr<const DisplaceMap> map; // vide avec un lien : à tirer de link->seen (displacementMap)
    int horizontal = 10, vertical = 10;
    bool stretch = true, wrap = false; // stretch : sans effet avec un lien
    std::optional<DisplaceLink> link = {};
    bool operator==(const Displacement& o) const
    {
        return horizontal == o.horizontal && vertical == o.vertical && stretch == o.stretch && wrap == o.wrap && link == o.link &&
               (map == o.map || (map && o.map && *map == *o.map));
    }
};
void displace(FloatImage& px, int w, int h, Rect frame, const Displacement& settings, float scale = 1);
// La carte posée sur place (dans l'image, à l'échelle scale), ses bords prolongés autour ; les pixels déplacés sont ceux de
// extent, où joue aussi Boucler
void displacePlaced(FloatImage& px, int w, int h, Rect extent, Rect place, const DisplaceMap& map, float scaleX, float scaleY, bool wrap, float scale = 1, int left = 0, int top = 0);
// L'image est sa propre carte (calque de filtre Dispersion, « ce qui se trouve sous le calque »)
void displaceBySelf(FloatImage& px, int w, int h, SampleType sample, float scaleX, float scaleY, int left = 0, int top = 0);
// Ce que retient la carte d'une couche v de couverture a : la valeur du document, ramenée vers « aucun décalage » là où il
// est transparent
inline uint8_t mapLevel8(float v, float a) { return static_cast<uint8_t>(std::lround(128 + (std::isfinite(v) ? std::clamp(v, 0.f, 1.f) * 255 - 128 : 0.f) * std::clamp(a, 0.f, 1.f))); }
inline uint16_t mapLevel16(float v, float a) { return static_cast<uint16_t>(std::lround(32768 + (std::isfinite(v) ? std::clamp(v, 0.f, 1.f) * 65535 - 32768 : 0.f) * std::clamp(a, 0.f, 1.f))); }
inline float mapValue(float v, float a) { return 0.5f + (std::isfinite(v) ? std::clamp(v, 0.f, 1.f) - 0.5f : 0.f) * std::clamp(a, 0.f, 1.f); }
float shearCurveAt(std::vector<std::array<float, 2>> points, float t); // la courbe du Cisaillement (pour l'afficher)
enum class ZigZagStyle { AroundCenter, OutFromCenter, PondRipples };
void zigzag(FloatImage& px, int w, int h, Rect frame, float amount, float ridges, ZigZagStyle style); // Zigzag
// Flou optimisé : moyenne des voisins (disque de rayon radius) proches de la couleur du pixel (seuil en niveaux) ;
// qualité Basse, Moyenne, Elevée ; modes Normal, Contour seul, Contour en incrustation
enum class SmartBlurMode { Normal, EdgeOnly, OverlayEdge };
void smartBlur(FloatImage& px, int w, int h, float radius, float threshold, int quality, SmartBlurMode mode);
// Sur les couches du document (FilterSamples::Together) : l'écart se juge sur toutes ses couches, noir compris
void smartBlur(FloatImage& px, FloatImage& black, PixelFormat format, int w, int h, float radius, float threshold, int quality, SmartBlurMode mode);
// Fibres entre la couleur de premier plan et celle d'arrière-plan (variance, intensité 1 à 64)
void fibers(FloatImage& px, int w, int h, float variance, float strength, uint32_t seed, const float fg[3], const float bg[3], float scale = 1);
// Netteté optimisée : réduction du bruit et estompage séparé dans les tons foncés et clairs.
void smartSharpen(FloatImage& px, int w, int h, float amount, float radius, float reduceNoise, const SharpenTones& tones = {},
                  SharpenBlur remove = SharpenBlur::Gaussian, int angle = 0);
// Carrelage : count cases sur le plus petit côté, en pixels entiers, dont l'image sans ses deux dernières lignes et colonnes
// glisse au hasard vers la droite et le bas jusqu'à maxOffset % (PhotoCraft #32164 à #32168) ; les vides prennent
// l'arrière-plan, le premier plan, l'image inversée ou l'image d'origine
enum class TileFill { Background, Foreground, Inverse, Unaltered };
void tiles(FloatImage& px, int w, int h, int count, float maxOffset, TileFill fill, const float fg[3], const float bg[3], uint32_t seed);

} // namespace img

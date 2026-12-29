// Remplissages d'un calque : couleur unie, effacement, pot de peinture, dégradé ; extraction de pixels pour
// le presse-papiers. Tous respectent la sélection (masque vide = pas de sélection) et la position du calque.
#pragma once

#include "filllayer.h"
#include "gradientpresets.h"
#include "layer.h"
#include "mask.h"
#include "paintnative.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace img {

// Remplit le rectangle r du document « par-dessous » : chaque pixel est posé sur la couleur (opaque). Sert
// au calque Arrière-plan, qui n'a pas de transparence.
void fillBehind(Plane& plane, Rect r, Rgba8 color);

struct FillOptions {
    float opacity = 1;
    BlendMode mode = BlendMode::Normal;
    bool preserveTransparency = false; // « Conserver les zones transparentes »
    // Remplir et Contour : dans les huit modes qui ont leur règle de Fond, l'opacité et la couverture de la sélection
    // entrent dans le mélange, comme le Fond d'un calque, sauf en 32 bits (PhotoCraft #27894)
    bool fillRule = false;
    // Remplir avec l'historique, en Normal : le pixel va vers celui de la source, transparence comprise ; là où elle est vide,
    // il s'efface (PhotoCraft, Blend::restore)
    bool restore = false;
    bool belowZero = false; // mode Masque d'un document RVB 32 bits : Soustraction garde les valeurs négatives (PhotoCraft #28221)
    bool halfGray = false; // Edition › Remplir, « 50 % gris » : la valeur du milieu, sans la convertir dans l'espace de gris
    // Remplir par la couleur choisie : ses valeurs mêmes, L, a et b ou encres ramenés de 0 à 1, dans un document de ce mode ;
    // la couleur donnée n'en est que l'approche à l'écran (PhotoCraft #25356)
    std::optional<std::array<float, 4>> exact{};
    // Couleurs indexées : la table du document, d'où les pixels remplis ne sortent pas ; chacun est rempli ou laissé, au seuil de
    // 50 % (PhotoCraft #17472)
    std::shared_ptr<const ColorTable> table{};
    bool lab8 = false; // Edition › Remplir : les niveaux d'un document Lab 8 bits que couvre la couleur (lab8Levels)
};

// Source d'un remplissage : écrit n pixels RGBA prémultipliés de la ligne y, à partir de l'abscisse x (document).
using RowSource = std::function<void(int y, int x, int n, uint8_t* premultiplied)>;

// Fusionne la source dans le calque sur la zone area du document. Renvoie le rectangle modifié.
Rect paintRows(Plane& layer, Rect area, const Mask& selection, const FillOptions& options, const RowSource& source);

// La même chose sur les valeurs exactes d'un calque (layer.pixels.color() posée) ; la source est appelée de plusieurs fils à la
// fois. solid : toute la source vaut cette couleur.
using ExactSource = std::function<void(int y, int x, int n, PaintColor* out)>;
Rect paintRowsExact(Plane& layer, Rect area, const Mask& selection, const FillOptions& options, PaintMix mix, const ExactSource& source,
                    const PaintColor* solid = nullptr);

// color : alpha droit (non prémultiplié).
Rect fillColor(Plane& layer, Rect area, const ToolColor& color, const Mask& selection, const FillOptions& options);

// Edition › Remplir, contenu « Historique » : chaque pixel prend celui de source à la même place du document (un état
// d'historique ou un instantané, dans le format du document : valeurs exactes hors du RVB 8 bits).
Rect fillFromPlane(Plane& layer, Rect area, const Plane& source, const Mask& selection, const FillOptions& options);

// Edition › Atténuer : le calque après (after) dosé sur le calque avant (before), comme Photoshop : en Normal,
// un mélange des deux (transparence comprise) ; dans les autres modes, after fondu sur before avec ce mode.
// selection : celle de l'opération, qui dose alors le mode ; les pixels qu'elle n'a pas touchés restent tels quels.
// Écrit dans out (position de before) ; rend la zone modifiée.
Rect fadePixels(Plane& out, const Plane& before, const Plane& after, uint8_t opacity, BlendMode mode, const Mask& selection = {});

// Même opération sur un masque de fusion ou une couche, à la profondeur du document.
Rect fadeCoverage(Plane& out, const Plane& before, const Plane& after, Rect canvas, SampleType depth, float opacity,
                  BlendMode mode, const Mask& selection = {});

// Efface les pixels du calque dans la sélection (« Effacer »).
// coverage : chaque pixel perd la valeur de la sélection, jusqu'à tout son alpha (Effacer, Couper, Déplacer et
// Transformation manuelle de PhotoCraft : une sélection faite des pixels les prend entiers).
Rect clearPixels(Plane& layer, Rect area, const Mask& selection, bool coverage = false);

// Région du pot de peinture dans une image RGBA prémultipliée de w × h : les pixels dont la couleur est à
// moins de tolerance (0 à 255, plus grand écart d'une composante) de celle du point de départ ; contiguous :
// seulement ceux qui touchent le point de départ ; antialias : le bord de la région est adouci.
// reference : couleur de comparaison à la place de celle du point de départ (baguette magique : moyenne de la
// « Taille d'échantillonnage ») ; avec pixels contigus, rien n'est pris si le point de départ en est trop loin.
Mask floodRegion(const uint8_t* rgba, int w, int h, std::ptrdiff_t stride, int seedX, int seedY, int tolerance, bool contiguous, bool antialias,
                 const uint8_t* reference = nullptr);

// Région du pot de peinture (règle de PhotoCraft, mesurée sur Photoshop) : un clic sur un pixel transparent ne
// prend que les pixels transparents ; sinon, les pixels visibles dont la couleur (non prémultipliée) est proche,
// sans tenir compte de leur alpha. transparencyLocked : l'alpha compte aussi (dans la tolérance).
Mask bucketRegion(const uint8_t* rgba, int w, int h, std::ptrdiff_t stride, int seedX, int seedY, int tolerance, bool contiguous, bool antialias,
                  bool transparencyLocked = false);

// Pot de peinture par tuiles. La source fournit un rectangle du document en RVBA prémultiplié.
// Clear : comme Color, sans toucher au bord doux d'une région transparente (mode Effacer).
// Band, BandClear : Color et Clear hors du RVB 8 et 16 bits, l'alpha dans la tolérance et l'écart d'une seule couche.
// antialias (PhotoCraft #11776, #11354) : la région reste entière et ses 8 voisins sont pris en partie.
enum class BucketRule { Color, Locked, Wand, Clear, Band, BandClear };
using BucketSource = std::function<void(Rect, uint8_t*, std::ptrdiff_t)>;
Mask bucketRegion(int w, int h, int seedX, int seedY, int tolerance, bool contiguous, bool antialias, BucketRule rule, const BucketSource& read);

// Région de la baguette magique (règle de PhotoCraft) : couleurs non prémultipliées, la composante RGB qui diffère
// le plus et l'alpha chacun à moins de tolerance de reference (ou du pixel cliqué) ; deux pixels entièrement
// transparents se valent. within (soustraire, intersection) : la région contiguë ne passe que par les pixels
// sélectionnés à 50 % au moins ; un clic hors de within ne trouve rien.
// distance (Gomme magique, mesurée par PhotoCraft), entre deux couleurs opaques : Spread, l'étendue de {0, dR, dG, dB}
// (des écarts de même sens comptent une fois, des écarts opposés s'ajoutent ; RVB 32 bits, CMJN 8 bits) ; HalvedPairs,
// chaque composante dans la tolérance et chaque demi-écart (R − G) / 2, (G − B) / 2, (B − R) / 2 (division entière vers
// le bas) à moins de sa moitié (RVB 8 et 16 bits, #18064) ; HalvedPairsVisible, la même règle entre couleurs à demi transparentes
// aussi (Baguette magique en RVB 8 et 16 bits et en Couleurs indexées, #33313).
// anyOpacity (Baguette sur les pixels d'un calque, PhotoCraft #33312) : un pixel visible prend tout pixel visible de sa couleur,
// quelle que soit l'opacité, et un pixel transparent seulement des pixels transparents.
enum class WandDistance : uint8_t { LargestChannel, Spread, HalvedPairs, HalvedPairsVisible };
Mask wandRegion(const uint8_t* rgba, int w, int h, std::ptrdiff_t stride, int seedX, int seedY, int tolerance, bool contiguous, bool antialias,
                const uint8_t* reference = nullptr, const Mask* within = nullptr, WandDistance distance = WandDistance::LargestChannel,
                bool anyOpacity = false);
// Baguette magique sur un calque Lab ou CMJN 8 bits (PhotoCraft #11785, mesuré) : la plus grande différence d'une couche du
// document, strictement sous la tolérance (0 et 1 : la même couleur). levels : channels octets par pixel, l'alpha en dernier,
// couleurs droites ; colors : les couches comparées (bit 0 : la première) ; sampleSize : côté du carré moyenné dans ces couches.
// L'opacité compte comme avec anyOpacity.
Mask wandRegionStored(const uint8_t* levels, int channels, int w, int h, int seedX, int seedY, int sampleSize, unsigned colors, int tolerance,
                      bool contiguous, bool antialias, const Mask* within = nullptr);
// Gomme magique en 32 bits (PhotoCraft #18065, #20165) : levels, quatre niveaux par pixel (rouge, vert, bleu droits, sans plafond
// au-delà du blanc, et l'alpha de 0 à 255), comparés comme wandRegion. spread : l'étendue des écarts entre deux couleurs opaques.
Mask wandRegionLevels(const int* levels, int w, int h, int seedX, int seedY, int tolerance, bool contiguous, bool antialias, bool spread);
// Le niveau d'une composante linéaire 32 bits : gamma 2,2 en RVB, linéaire en Niveaux de gris
int floatWandLevel(float v, bool gray);
// Lissage de la Gomme magique en RVB 8 bits (PhotoCraft #11996) : la région (sans lissage) garde ses pixels ; chaque
// pixel hors région voisin (8 voisins) d'un pixel de la région est pris en partie, d'après son écart à la couleur cliquée
void magicEraserFringe(const uint8_t* rgba, int w, int h, std::ptrdiff_t stride, int seedX, int seedY, int tolerance, Mask& region);

// Gomme magique : efface region (dosée par la sélection) à amount ; avec lockColor (pixels transparents
// verrouillés), peint cette couleur à la place et garde l'alpha. Renvoie le rectangle modifié du document.
Rect magicErase(Plane& layer, Rect docBounds, const Mask& region, float amount, const Mask& selection, const Rgba8* lockColor);

// Couleur moyenne (RGBA prémultiplié) du carré de size × size centré sur (x, y), limité à l'image.
void averageSample(const uint8_t* rgba, int w, int h, std::ptrdiff_t stride, int x, int y, int size, uint8_t out[4]);


struct GradientOptions {
    GradientType type = GradientType::Linear;
    Rgba8 from, to; // alpha droit ; servent quand stops est vide
    GradientStops stops; // dégradé prédéfini : couleurs droites de 0 à 1
    bool reverse = false;
    bool dither = true; // « Simuler » : un peu de bruit contre les bandes
    FillOptions fill;
    GradientStops inkStops{}; // les mêmes arrêts en encres (setInkToolGradient) : ce que prend un pixel couvert en entier, ou vide
    bool linearStops = false; // les arrêts sont déjà en lumière linéaire (pixels RVB ou gris 32 bits)
};

// Prépare une rampe noir et blanc en lumière linéaire. Les autres dégradés laissent options intact.
bool setLinearToolGradient(GradientOptions& options, PixelFormat format, const GradientPreset& preset, std::array<float, 3> foreground,
                           std::array<float, 3> background, GradientMethod method, bool transparency);

// Outil Classique, méthode Classique, en mode Normal dans un document CMJN 8 ou 16 bits qui a son profil : deux arrêts opaques
// deviennent des encres, et chaque encre avance seule de l'un à l'autre (PhotoCraft #28532). Le premier et l'arrière-plan
// gardent les encres choisies dans le Sélecteur. Avec des encres choisies, tout autre dégradé Classique passe aussi par les encres :
// tramé, à plusieurs couleurs, transparent ou dans un autre mode (non mesuré). Le reste laisse options intact. Couleurs en sRVB du document.
bool setInkToolGradient(GradientOptions& options, const DocumentColor& color, const GradientPreset& preset, std::array<float, 3> foreground,
                        std::array<float, 3> background, GradientMethod method, bool transparency);

// Peint l'encre d'un ton direct, qui garde une densité, comme si elle était son ton : inverse chaque bande, paint(bande) la
// peint, puis les pixels qu'il a laissés reprennent leur valeur exacte.
Rect paintInkTone(Plane& ink, Rect area, const Mask& selection, SampleType sample, const std::function<Rect(const Rect& band)>& paint);

// Position dans le dégradé (0 à 1) du point (x, y) pour un tracé de p0 à p1.
float gradientPosition(GradientType type, PointF p0, PointF p1, float x, float y);
Rect fillGradient(Plane& layer, Rect area, PointF p0, PointF p1, const GradientOptions& options, const Mask& selection);
// Le même sur une couche de ton direct, qui garde de l'encre : le dégradé (ses couleurs en gris, le noir pour l'encre pleine)
// se pose sur le ton de l'encre, puis redevient de l'encre. Une valeur qu'il laisse reste telle quelle (PhotoCraft #27163)
Rect fillGradientInk(Plane& ink, Rect area, PointF p0, PointF p1, const GradientOptions& options, const Mask& selection, SampleType sample);

// Multiplie les pixels (RGBA prémultiplié, rectangle r du document) par la sélection.
// coverage : l'alpha devient min(alpha, sélection), ce que clearPixels(…, true) retire.
void maskPixels(uint8_t* rgba, Rect r, std::ptrdiff_t stride, const Mask& selection, bool coverage = false);

} // namespace img

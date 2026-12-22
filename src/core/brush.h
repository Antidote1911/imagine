// Pinceau rond et gomme.
//
// Un trait accumule une couverture (16 bits) par pixel, puis recalcule chaque pixel touché à partir du
// calque tel qu'il était au début du trait : l'opacité plafonne ainsi sur tout le trait, et seul le flux
// s'accumule d'un tampon à l'autre, comme dans Photoshop.
#pragma once

#include "blend.h"
#include "layer.h"
#include "mask.h"
#include "paintnative.h"
#include "pixelsource.h"
#include "smoothing.h"
#include "symmetry.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

namespace img {

// Touches [ et ] : la taille arrondie au pixel, puis la suivante de la suite mesurée par PhotoCraft (1 à 10, de 5 en 5,
// de 10 en 10… puis de 100 en 100 jusqu'à 5000). Maj + [ et Maj + ] : la dureté, au quart suivant.
float brushSizeStep(float size, bool larger);
float brushHardnessStep(float hardness, bool harder);

// Pilotage d'un réglage dynamique (panneau Paramètres de forme), comme Photoshop. Sans stylet, l'inclinaison
// est nulle (valeur pleine), la molette à 1 et la rotation à 0 (règle de PhotoCraft).
enum class BrushControl : uint8_t { Off, Fade, PenPressure, PenTilt, StylusWheel, Rotation, InitialDirection, Direction };

// Un réglage dynamique : variation aléatoire par tampon (0..1 ; pour la diffusion, la quantité, qui peut
// dépasser 1), pilotage, nombre de pas du fondu, plancher (diamètre ou arrondi minimal…)
struct BrushDynamic {
    float jitter = 0;
    BrushControl control = BrushControl::Off;
    int fadeSteps = 25;
    float minimum = 0;
    bool active() const { return jitter > 0 || control != BrushControl::Off; }
    bool operator==(const BrushDynamic&) const = default;
};

struct ShapeDynamics {
    bool enabled = false;
    BrushDynamic size;      // minimum : Diamètre minimal
    BrushDynamic angle;     // gigue : fraction de ±180°
    BrushDynamic roundness; // minimum : Arrondi minimal
    bool flipXJitter = false, flipYJitter = false;
    bool operator==(const ShapeDynamics&) const = default;
};

struct Scattering {
    bool enabled = false;
    BrushDynamic scatter; // gigue : quantité (1 : jusqu'à un rayon)
    bool bothAxes = false;
    int count = 1; // tampons par pas (1 à 16)
    BrushDynamic countJitter;
    bool operator==(const Scattering&) const = default;
};

struct BrushTransfer {
    bool enabled = false;
    BrushDynamic opacity, flow;
    bool operator==(const BrushTransfer&) const = default;
};

struct ColorDynamics {
    bool enabled = false;
    bool perTip = true; // « Appliquer par pointe » : chaque tampon, sinon une fois par trait
    BrushDynamic fgBg;  // premier plan / arrière-plan
    float hueJitter = 0, saturationJitter = 0, brightnessJitter = 0;
    float purity = 0; // -1 (désaturé) à 1
    bool operator==(const ColorDynamics&) const = default;
};

// Pointe échantillonnée (Edition › Définir une forme prédéfinie…) : quantité de peinture par pixel, 255 = pleine
struct BrushTip {
    int width = 0, height = 0;
    std::vector<uint8_t> data;
    float at(float x, float y) const; // bilinéaire, 0 hors de la pointe
};

// La pointe tirée d'une carte de quantité de peinture (largeur × hauteur, 0..1), recadrée sur ce qui est peint ;
// nullptr si rien n'est peint (règle de PhotoCraft, sampled_brush)
std::shared_ptr<const BrushTip> makeBrushTip(const std::vector<float>& amount, int width, int height);
// Gris d'une couleur sRVB dans l'espace de travail gris de PhotoCraft (gain de point de 20 %, gamma 1,732)
float workingGray(const std::array<float, 3>& rgb);
constexpr int kMaxDefinedTip = 5000; // côté maximal, comme Photoshop

struct BrushSettings {
    float size = 24;        // diamètre en pixels
    float hardness = 0.8f;  // 0 (flou) à 1 (net)
    float opacity = 1;      // plafond du trait
    float flow = 1;         // dépôt par tampon
    float spacing = 0.1f;   // distance entre tampons, en fraction du diamètre
    bool pressureSize = true;
    bool pressureFlow = false;
    // « Toujours utiliser la pression pour l'opacité » : l'opacité de chaque tampon suit la pression ; elle remplace le
    // pilotage et le minimum de l'opacité du Transfert (la gigue reste), règle de PhotoCraft
    bool pressureOpacity = false;
    BlendMode mode = BlendMode::Normal; // « Mode » de la barre d'options (la gomme n'en a pas)
    // Crayon (et gomme en mode Crayon) : chaque pixel est peint en entier ou pas du tout, tampons centrés sur la
    // grille des pixels, flux ignoré. En RVB 8 bits, la dureté modifie quelques pixels du bord.
    bool aliased = false;
    // Gomme en mode Pavé : carré net de size pixels du document (16 pixels d'écran), du 7/16e avant le point aux
    // 9/16e après, bords arrondis au pixel ; taille, opacité, flux et pression ignorés (PhotoCraft, block_square)
    bool square = false;
    // Crayon sur les pixels d'un document en Couleurs indexées ou Bitmap : couverture × opacité × sélection est un
    // interrupteur ; sous 50 % le pixel ne change pas, à partir de 50 % il prend toute la couleur (PhotoCraft #25530)
    bool opacitySwitch = false;
    std::shared_ptr<const BrushTip> tip{}; // pointe échantillonnée ; nulle : pointe ronde
    // Forme de la pointe (panneau Paramètres de forme) : angle en degrés (sens inverse des aiguilles d'une montre),
    // arrondi (1 : cercle), retournements
    float angle = 0;
    float roundness = 1;
    bool flipX = false, flipY = false;
    bool spacingEnabled = true; // case Pas
    ShapeDynamics shapeDynamics{};
    Scattering scattering{};
    BrushTransfer transfer{};
    ColorDynamics colorDynamics{};
    Rgba8 background{255, 255, 255, 255}; // couleur d'arrière-plan (Dynamique de la couleur)
    uint64_t seed = 0;                    // graine des variations (un trait se rejoue à l'identique)
    SmoothingSettings smoothing{};        // Lissage de la barre d'options (appliqué par la vue, avant le trait)
    bool buildUp = false;                 // Aérographe : des tampons continuent de tomber avec le temps
    bool noise = false;                   // Bruit : grain léger sur les bords adoucis (règle de PhotoCraft)
    bool wetEdges = false;                // Bords humides : intérieur plus clair, bord du trait plus foncé
    float buildUpRate = 10;               // tampons par seconde, pointeur immobile (mesure de PhotoCraft)
};

// Taille et dureté (ou opacité) réglées en glissant sur l'image, règles de PhotoCraft (BrushResize) : 2 pixels de diamètre
// par pixel du document vers la droite, 0,25 % par point d'écran vers le bas. byAxis (Pinceau) : chaque mouvement compte
// seul et seulement sur son axe dominant ; sinon tout se mesure depuis l'appui.
class BrushResize {
public:
    BrushResize(double diameter, double level, bool byAxis);
    void move(double x, double y, double zoom); // points d'écran depuis l'appui
    double diameter() const { return diameter_; }
    double level() const { return level_; } // pour-cent entiers, 0 à 1
    bool levelMoved() const { return level_ != startLevel_; }

private:
    double startDiameter_, startLevel_, diameter_, level_, rawDiameter_, rawLevel_, x_ = 0, y_ = 0;
    bool byAxis_;
};

// Hasard des variations (règle de PhotoCraft, rng.rs) : uniforme dans [0, 1), une suite par grandeur
float brushRandom(uint64_t seed, uint64_t index, uint64_t stream);
float brushNoise(int x, int y, uint64_t salt);
// Menu du panneau Paramètres de forme › Effacer les commandes de forme (PhotoCraft, clear_brush_controls) : les sections
// reviennent à leurs réglages par défaut, sauf la pointe et le Lissage. Imagine n'a ni verrous de section, ni Texture,
// Forme double, Pose du pinceau ou Protéger la texture : toutes les sections faites sont effacées.
BrushSettings clearBrushControls(const BrushSettings& current);

// Pointe ronde mesurée par PhotoCraft (paint/src/lib.rs, tip_shape) : un cœur plein, puis une épaule gaussienne qui
// dépasse du rayon nominal quand la forme est douce ; à 100 %, un disque au bord d'un pixel environ
struct TipProfile {
    float core = 0, shoulder = 1, reach = 0, power = 2;
    TipProfile(float radius, float hardness);
    // Gomme douce à l'aérographe : épaule plus raide (mesure de PhotoCraft), seulement à dureté nulle
    static TipProfile eraserBuildUp(float radius, float hardness);
    float falloff(float d) const;
};

// Couverture d'une pointe ronde ou elliptique, pixel par pixel (PhotoCraft, rasterize_into). Une pointe de moins de
// trois pixels de rayon prend l'aire couverte (grille 4 × 4 dans le pixel) au lieu du seul centre.
class RoundTip {
public:
    // angle en radians (y vers le haut), roundness : petit axe / grand axe
    RoundTip(float cx, float cy, float radius, float hardness, float angle = 0, float roundness = 1, bool eraserBuildUp = false);
    float at(int x, int y) const;    // 0 à 1
    float depth(int x, int y) const; // distance au centre rapportée au bord : 0 au centre, 1 au bord
    Rect box() const;                // pixels que la pointe peut toucher

private:
    float distance(float dx, float dy) const;
    float cx_, cy_, cs_, sn_, ro_, rm_;
    TipProfile profile_;
    bool small_;
    bool hardEllipse_; // ellipse nette : bord d'un pixel le long des deux axes (PhotoCraft #18101)
};

class BrushStroke {
public:
    // color : alpha droit (non prémultiplié). erase : le trait efface au lieu de peindre.
    // clip : zone du document où le trait peut peindre. selection : si elle n'est pas vide, le trait est
    // limité à la sélection. La surface (calque ou masque) doit rester en place pendant toute la durée du trait.
    BrushStroke(Plane& layer, const BrushSettings& settings, const ToolColor& color, bool erase, Rect clip, Mask selection = {});

    // Coordonnées du document. Les deux renvoient le rectangle modifié. pressure dans [0, 1].
    Rect begin(float x, float y, float pressure);
    Rect lineTo(float x, float y, float pressure);
    // Aérographe : le temps passe (ms depuis le début du trait), des tampons tombent au point courant
    Rect advanceTime(double ms);
    // Fin du trait : la gomme Pavé pose un dernier carré sous le pointeur si l'espacement l'a laissé avant
    Rect finish();
    const BrushSettings& settings() const { return s_; }
    // Ce que le trait a couvert jusqu'ici : les tuiles touchées, et la part peinte d'un pixel, même sans changement de
    // couleur (coordonnées du document)
    Rect touched() const;
    float covered(int x, int y) const;
    // Symétrie : chaque tampon est aussi posé à travers ces copies, dans la même couverture (un seul trait)
    void setMirrors(std::vector<Mirror> mirrors) { mirrors_ = std::move(mirrors); }
    // Symétrie d'après un tracé : la copie de chaque tampon par la réflexion que donne sa position (Symmetry::localMirror) ;
    // un tampon sur le tracé lui-même n'est pas posé deux fois (PhotoCraft has_distinct_mirror)
    void setLocalMirror(std::function<std::optional<Mirror>(double x, double y)> mirror) { localMirror_ = std::move(mirror); }
    // « Verrouiller les pixels transparents » : le trait change les couleurs, jamais l'alpha. Une gomme
    // peint alors la couleur donnée au constructeur, comme dans Photoshop.
    void setPreserveTransparency(bool on) { preserve_ = on; }
    // Tampon de duplication, Forme d'historique : la couleur de chaque pixel vient de source (RGBA prémultiplié,
    // lu aux coordonnées du document du pixel peint) au lieu de la couleur donnée au constructeur
    // replace (Forme d'historique) : le pixel va vers la source, alpha compris (une source transparente efface)
    // au lieu de recevoir la source par-dessus (Tampon de duplication).
    void setSource(PixelSource source, bool replace = false)
    {
        source_ = std::move(source);
        replace_ = replace;
    }
    // Tampon de motif, « Impressionniste » : chaque tampon est d'une seule couleur (prémultipliée, d'après son centre),
    // posé par-dessus les précédents ; l'opacité s'applique au trait entier
    // exact : la même couleur dans les couches du document peint
    using ExactDabColor = std::function<void(float cx, float cy, float* px)>;
    void setDabColor(std::function<Rgba8(float cx, float cy)> color, ExactDabColor exact = {});

private:
    using Coverage = std::array<uint16_t, kTile * kTile>;

public:
    // Un tampon : centre, rayon, angle (radians), arrondi, flux, plafond d'opacité, couleur (alpha droit)
    struct Dab {
        float x = 0, y = 0, radius = 0.5f, angle = 0, roundness = 1, flow = 1, opacity = 1;
        Rgba8 color{};
        bool enlarged = false; // Crayon : la pression donnait moins que la largeur minimale
        bool pressureSized = false; // la taille réduite par la pression garde le disque ordinaire
    };
    // Les tampons d'un pas (Dynamique de forme, Diffusion, Transfert, Dynamique de la couleur), règle de PhotoCraft
    std::vector<Dab> dabsAt(float x, float y, float pressure, float direction);
    // Le pinceau et les outils de retouche avancent du même pas, indépendamment du nombre de tampons.
    void setDirection(float dx, float dy);
    std::vector<Dab> nextDabs(float x, float y, float pressure);
    float stepFor(float pressure) const;

private:
    Rect dab(const Dab& d);
    Rect step(float x, float y, float pressure);
    float radiusFor(float pressure) const;
    float baseDiameter(float pressure) const;
    float unflooredDiameter(float pressure) const;
    float smallDabCeiling(float pressure, float baseDiameter, float diameter) const;
    bool pixelGrid() const;
    Rect gridTo(float x, float y, float pressure);
    float controlValue(const BrushDynamic& d, float pressure) const;
    float controlAngle(const BrushDynamic& d, float pressure, float direction) const;
    float scalar(const BrushDynamic& d, float pressure, float r) const;

    Plane& layer_;
    TileBuffer base_; // calque au début du trait
    BrushSettings s_;
    ToolColor color_;
    bool erase_;
    bool preserve_ = false;
    Rect clip_;
    Mask selection_;
    PixelSource source_;
    bool replace_ = false;
    std::function<Rgba8(float, float)> dabColor_;
    ExactDabColor exactDab_;
    TileBuffer work_; // Impressionniste : le calque avec les tampons à pleine opacité
    std::unordered_map<uint64_t, std::vector<float>> exactWork_; // le même en valeurs exactes
    std::unordered_map<uint64_t, std::unique_ptr<Coverage>> cov_; // par tuile du calque
    // Bords humides : la plus grande profondeur atteinte par un tampon en chaque pixel (1 au centre, 0 au bord)
    std::unordered_map<uint64_t, std::unique_ptr<Coverage>> depth_;
    std::optional<float> wetHardness() const;
    float x_ = 0, y_ = 0, p_ = 1;
    float next_ = 0; // distance restante avant le prochain tampon
    std::optional<std::array<float, 3>> cell_; // Crayon fin : dernier pixel posé (centre du tampon, pression)
    float steppedX_ = 0, steppedY_ = 0;        // dernier pas du trait
    uint64_t step_ = 0, index_ = 0; // pas du trait (fondu), numéro du tampon (hasard)
    double time_ = 0, timeAcc_ = 0;  // aérographe : temps du trait, temps accumulé depuis le dernier tampon
    float direction_ = 0, initialDirection_ = 0; // direction du trait (radians, y vers le haut)
    bool hasDirection_ = false;
    std::optional<Rgba8> strokeColor_; // Dynamique de la couleur appliquée une fois par trait
    std::vector<Mirror> mirrors_;
    std::function<std::optional<Mirror>(double, double)> localMirror_;
    std::shared_ptr<const DocumentColor> exact_; // document 16 ou 32 bits, CMJN, Lab ou gris : le trait se calcule dans ses valeurs
    std::unordered_map<uint64_t, std::shared_ptr<const NativePixels>> exactBase_; // valeurs du calque au début du trait
    PaintColor paint_;                                                             // dernière couleur convertie
    std::optional<Rgba8> painted_;
    void paintExact(float* px, int x, int y, float k, const Rgba8& color);
};

} // namespace img

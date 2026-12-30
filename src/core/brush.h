// Pinceau rond et gomme.
//
// Un trait accumule une couverture (16 bits) par pixel, puis recalcule chaque pixel touché à partir du
// calque tel qu'il était au début du trait : l'opacité plafonne ainsi sur tout le trait, et seul le flux
// s'accumule d'un tampon à l'autre, comme dans Photoshop.
#pragma once

#include "blend.h"
#include "brushtexture.h"
#include "brushtip.h"
#include "layer.h"
#include "mask.h"
#include "paintnative.h"
#include "pixelsource.h"
#include "responsecurve.h"
#include "smoothing.h"
#include "symmetry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace img {

// Touches [ et ] : la taille arrondie au pixel, puis la suivante de la suite mesurée par PhotoCraft (1 à 10, de 5 en 5,
// de 10 en 10… puis de 100 en 100 jusqu'à 5000). Maj + [ et Maj + ] : la dureté, au quart suivant.
float brushSizeStep(float size, bool larger);
float brushHardnessStep(float hardness, bool harder);

// Pilotage d'un réglage dynamique (panneau Paramètres de forme), comme Photoshop. Sans stylet, l'inclinaison
// est nulle (valeur pleine), la molette à 1 et la rotation à 0, sauf Pose du pinceau (règle de PhotoCraft).
enum class BrushControl : uint8_t { Off, Fade, PenPressure, PenTilt, StylusWheel, Rotation, InitialDirection, Direction };

// Un réglage dynamique : variation aléatoire par tampon (0..1 ; pour la diffusion, la quantité, qui peut
// dépasser 1), pilotage, nombre de pas du fondu, plancher (diamètre ou arrondi minimal…)
struct BrushDynamic {
    float jitter = 0;
    BrushControl control = BrushControl::Off;
    int fadeSteps = 25;
    float minimum = 0;
    ResponseCurve curve{}; // du pilotage à sa valeur ; sans effet sur l'angle et les directions
    bool active() const { return jitter > 0 || control != BrushControl::Off; }
    bool operator==(const BrushDynamic&) const = default;
};

struct ShapeDynamics {
    bool enabled = false;
    BrushDynamic size;      // minimum : Diamètre minimal
    BrushDynamic angle;     // gigue : fraction de ±180°
    BrushDynamic roundness; // minimum : Arrondi minimal
    bool flipXJitter = false, flipYJitter = false;
    float tiltScale = 0;          // Échelle d'inclinaison (0 à 2) : l'inclinaison qui pilote la taille allonge la hauteur de la pointe
    bool brushProjection = false; // Projection du pinceau : l'inclinaison écrase la pointe, la rotation la tourne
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
    BrushDynamic wetness{}, mix{}; // Humidité et Mélange du Pinceau mélangeur ; sans effet sur les autres outils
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

// Texture : un motif répété depuis l'origine du document, combiné au trait ou à chaque pointe
struct BrushTexture {
    bool enabled = false;
    BrushPattern pattern{};
    bool invert = false;
    float scale = 1;
    float brightness = 0, contrast = 0; // -1 à 1
    bool eachTip = false;               // « Appliquer la texture à chaque pointe »
    MaskMode mode = MaskMode::Multiply;
    float depth = 1;
    BrushDynamic depthJitter; // minimum : Profondeur minimale ; seulement avec eachTip
    bool operator==(const BrushTexture&) const = default;
};

// Forme double : une seconde pointe suit le même trait et masque la première
struct DualBrush {
    bool enabled = false;
    MaskMode mode = MaskMode::Multiply;
    std::shared_ptr<const BrushTip> tip{}; // nulle : pointe ronde
    float size = 20, hardness = 1, roundness = 1, angle = 0, spacing = 0.25f;
    float scatter = 0;
    bool bothAxes = false;
    int count = 1;
    bool flip = false; // « Symétrie » : une pointe sur deux, au hasard, est retournée
    bool operator==(const DualBrush&) const = default;
};

// Pose du pinceau : inclinaison, rotation et pression données à une souris, ou imposées au stylet (degrés, 0 à 1)
struct BrushPose {
    bool enabled = false;
    float tiltX = 0, tiltY = 0, rotation = 0, pressure = 1;
    bool overrideTiltX = false, overrideTiltY = false, overrideRotation = false, overridePressure = false;
    bool operator==(const BrushPose&) const = default;
};

// Sections de Paramètres de forme, dans l'ordre du panneau (Forme de la pointe exclue) : un bit de BrushSettings::locks
// chacune. Une section verrouillée garde ses réglages quand une autre forme est choisie.
enum class BrushSection : uint8_t { Shape, Scattering, Texture, Dual, Color, Transfer, Pose, Noise, WetEdges, BuildUp, Smoothing, ProtectTexture };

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
    // Avec aliased, les points du trait sont ceux du pointeur (pencilPointer) ; faux pour un tracé. Ni gardé ni enregistré.
    bool pointerGrid = false;
    // Gomme en mode Pavé : carré net de size pixels du document (16 pixels d'écran), du 7/16e avant le point aux
    // 9/16e après, bords arrondis au pixel ; taille, opacité, flux et pression ignorés (PhotoCraft, block_square) ;
    // côté : blockEdge
    bool square = false;
    // Crayon sur les pixels d'un document en Couleurs indexées ou Bitmap : couverture × opacité × sélection est un
    // interrupteur ; sous 50 % le pixel ne change pas, à partir de 50 % il prend toute la couleur (PhotoCraft #25530)
    bool opacitySwitch = false;
    // Cette opacité × la sélection est un interrupteur à 50 % : dessous, le pixel ne change pas, à partir de là il se peint à sa
    // seule couverture, comme à pleine opacité sans sélection. Pour les pointes que thresholdBrush laisse sans opacitySwitch et
    // la Gomme en Couleurs indexées (PhotoCraft #27097)
    std::optional<float> selectionSwitch{};
    // Un trait net dont la pression règle la taille garde une largeur minimale (Crayon) ; coupé par thresholdBrush
    bool pressureFloor = true;
    std::shared_ptr<const BrushTip> tip{}; // pointe échantillonnée ; nulle : pointe ronde
    // Le nom de la pointe échantillonnée elle-même, distinct de celui de la forme prédéfinie (PhotoCraft #20184) ; vide pour une
    // pointe ronde, nommée d'après ses réglages, et pour une pointe sans nom
    std::string tipName{};
    // Forme de la pointe (panneau Paramètres de forme) : angle en degrés (sens inverse des aiguilles d'une montre),
    // arrondi (1 : cercle), retournements
    float angle = 0;
    float roundness = 1;
    bool flipX = false, flipY = false;
    // Rotation de la vue à l'appui (degrés, sens horaire à l'écran) : une pointe qui suit l'écran (tipFollowsScreen) y garde son
    // angle (PhotoCraft #28481). Posée par la vue pour un trait, ni gardée ni enregistrée.
    float viewAngle = 0;
    bool spacingEnabled = true; // case Pas ; décochée, les tampons suivent le temps (SpeedSpacing)
    ShapeDynamics shapeDynamics{};
    Scattering scattering{};
    BrushTransfer transfer{};
    ColorDynamics colorDynamics{};
    ToolColor background{255, 255, 255, 255}; // couleur d'arrière-plan (Dynamique de la couleur)
    uint64_t seed = 0;                    // graine des variations (un trait se rejoue à l'identique)
    SmoothingSettings smoothing{};        // Lissage de la barre d'options (appliqué par la vue, avant le trait)
    bool buildUp = false;                 // Aérographe : des tampons continuent de tomber avec le temps
    bool noise = false;                   // Bruit : grain léger sur les bords adoucis (règle de PhotoCraft)
    bool wetEdges = false;                // Bords humides : intérieur plus clair, bord du trait plus foncé
    float buildUpRate = 10;               // tampons par seconde, pointeur immobile (mesure de PhotoCraft)
    BrushTexture texture{};
    DualBrush dualBrush{};
    BrushPose pose{};
    bool protectTexture = false; // Protéger la texture : le motif et son échelle restent quand une autre forme est choisie
    uint16_t locks = 0;          // sections verrouillées, réglage de l'outil
    bool locked(BrushSection s) const { return locks >> static_cast<int>(s) & 1; }
    void setLocked(BrushSection s, bool on)
    {
        const auto bit = static_cast<uint16_t>(1u << static_cast<int>(s));
        locks = static_cast<uint16_t>(on ? locks | bit : locks & ~bit);
    }
    // La Forme double garde sa proportion avec la pointe principale
    void resizeWithDual(float newSize);
    bool operator==(const BrushSettings&) const = default;
};

// Gomme en mode Pavé : côté du carré à 33,33 % du zoom, 47 pixels mesurés au lieu de 48. La fraction, trop petite pour
// changer un pixel, le distingue d'un côté ordinaire de 47 pixels : ce carré a sa propre place (PhotoCraft #21054).
constexpr float kBlockEdgeAtOneThird = 47.0f + 1.0f / 1024.0f;
// Côté du carré à un zoom donné (points d'écran par pixel du document) : 16 / zoom, sauf aux 33,33 % et 66,67 % d'un écran
// sans mise à l'échelle, où il suit la mesure (47, puis 23 ou 24 pixels selon la position)
float blockEdge(double zoom, double displayScale);
// Le centre sur la grille d'un tampon du Crayon posé en v : le milieu du pixel pour un diamètre impair, un coin pour un pair
float pencilCenter(double v, float diameter);
// Le point du trait pour un pointeur en v : une pointe de taille paire se pose toujours au coin d'avant du pixel sous le
// pointeur, et le trait entier se décale d'autant (PhotoCraft #33053, pointer_on_grid)
double pencilPointer(double v, float diameter);

// La forme suit la mesure des Bords humides de PhotoCraft (#17316, #17439) : pointe ronde simple, sans dynamique ni réglage
// qui change sa couverture
bool measuredWetEdges(const BrushSettings& b, bool erase);
// Ces réglages laissent une pointe échantillonnée binaire et droite suivre les mesures de Photoshop (voir SampledTip) :
// ni bord net du Crayon, ni pression sur la taille, ni dynamique de forme, hors des documents 32 bits
bool measuredSampledTip(const BrushSettings& b, SampleType sample);
// Bords humides : measured, une courbe de la couverture sèche (une fois et demie la peinture jusqu'à la moitié, puis une
// descente à 59 %) ; sinon un gain selon rn, la distance au centre du tampon le plus proche (0 au centre, 1 au bord)
float wetCoverage(float coverage, float rn, bool measured);

// Pinceau sur les pixels d'un document en Couleurs indexées ou Bitmap : l'opacité est un interrupteur à 50 %, la pointe est
// dure et le flux ignoré. Un disque rond simple devient net, à la largeur demandée où qu'il tombe ; pointe échantillonnée,
// ovale, Forme double, Texture et Bords humides gardent leur couverture. Fondu n'est pas changé (PhotoCraft #17602, #19259)
void thresholdBrush(BrushSettings& b);

// Pression et pose d'un point une fois Pose du pinceau appliquée : une souris prend toute la pose, un stylet garde ses
// mesures sauf les composantes imposées
void applyPose(const BrushSettings& b, float& pressure, PenPose& pen);

// Ce que la pose du stylet fait à l'anneau du pointeur (PhotoCraft, brush_cursor.rs, pose) : l'angle ajouté à celui de la pointe,
// en degrés, et sa Projection. Rien pour une souris, ni sans Dynamique de forme
struct TipLean {
    float angle = 0;
    TipProjection projection{};
};
TipLean penTipLean(const BrushSettings& b, PenPose pen);

// Taille et dureté (ou opacité) réglées en glissant sur l'image, règles de PhotoCraft (BrushResize) : 2 pixels de diamètre
// par pixel du document vers la droite, 0,25 % par point d'écran vers le bas. byAxis (Pinceau) : chaque mouvement compte
// seul et seulement sur son axe dominant ; sinon tout se mesure depuis l'appui.
class BrushResize {
public:
    BrushResize(double diameter, double level, bool byAxis);
    void move(double x, double y, double zoom); // points d'écran depuis l'appui
    double diameter() const { return diameter_; } // avec sa fraction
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
// reviennent à leurs réglages par défaut, sauf la pointe, le Lissage et les sections verrouillées.
// La pointe garde-t-elle son angle à l'écran dans une vue tournée ? Une pointe ronde à 100 % d'arrondi reste avec le document, et
// celle dont l'angle suit la direction du trait reste le long du trait (PhotoCraft #28481)
bool tipFollowsScreen(const BrushSettings& b);
BrushSettings clearBrushControls(const BrushSettings& current);
// Réinitialiser tous les paramètres verrouillés : les cadenas s'ouvrent, et chaque section qui l'était, sauf le Lissage,
// reprend les réglages de preset, la forme prédéfinie choisie (nullptr : ils restent) (PhotoCraft #27457)
BrushSettings resetLockedSections(const BrushSettings& current, const BrushSettings* preset);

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
    RoundTip(float cx, float cy, float radius, float hardness, float angle = 0, float roundness = 1, bool eraserBuildUp = false,
             const TipProjection& projection = {});
    float at(int x, int y) const;    // 0 à 1
    float depth(int x, int y) const; // distance au centre rapportée au bord : 0 au centre, 1 au bord
    Rect box() const;                // pixels que la pointe peut toucher
    void makeSquare() { square_ = true; } // onePixelTip : un carré d'un pixel, partagé selon l'aire entre les pixels qu'il touche

private:
    friend class BrushStroke;
    float value(int x, int y) const; // at, dans la boucle du pinceau
    float distance(float dx, float dy) const;
    float framedDistance(float dx, float dy) const; // pointe tournée, aplatie ou projetée
    float cx_, cy_, ro_, rm_;
    TipFrame frame_;
    bool plain_; // cercle : la rotation ne change rien
    TipProfile profile_;
    bool small_;
    bool square_ = false;
    bool hardEllipse_; // ellipse nette : bord d'un pixel le long des deux axes (PhotoCraft #18101)
};

// Pointe ronde lissée réglée sur 1 px : à toute dureté, chaque tampon est un carré d'un pixel, et les tampons sont à un pixel au moins
// l'un de l'autre. La taille réglée décide, pas celle que la pression amincit ; une pointe projetée, ou que l'inclinaison étire,
// reste ronde (PhotoCraft #31954)
bool onePixelTip(const BrushSettings& b);

// Morceau de l'état d'un trait, partagé avec ses copies jusqu'à sa prochaine écriture : copier un trait ne copie pas ses
// tuiles
template <class T> class SharedPart {
public:
    explicit operator bool() const { return part_ != nullptr; }
    const T& operator*() const { return *part_; }
    T& own() // à demander avant d'écrire ; mis à zéro à la première demande
    {
        if (!part_) part_ = std::make_shared<T>();
        else if (part_.use_count() > 1) part_ = std::make_shared<T>(*part_);
        return *part_;
    }

private:
    std::shared_ptr<T> part_;
};

// Case Pas décochée : un tampon toutes les 8 ms du trait, quelle que soit la distance, sans jamais en poser deux à moins d'un
// demi-pixel en moyenne (PhotoCraft, SPEED_SPACING_MS). Un segment sans horodatage garde l'espacement en distance.
class SpeedSpacing {
public:
    static constexpr double kMs = 8;
    // Un segment de longueur dist finit à l'instant ms : place(t) pour chaque tampon, t dans [0, 1]. false : pas d'horodatage
    template <typename Place> bool segment(double ms, double dist, const Place& place)
    {
        const double dt = ms - at_;
        if (!(ms > 0) || !std::isfinite(ms)) return false;
        at_ = std::max(at_, ms);
        if (!(dist > 0)) return true; // sans bouger, le temps passe
        if (!(dt > 0)) return false;
        acc_ += dt;
        const double most = std::max(1.0, std::ceil(dist / 0.5));
        double n = 0;
        for (; acc_ >= kMs && n < most; ++n) {
            acc_ -= kMs;
            place(static_cast<float>(std::clamp((dt - acc_) / dt, 0.0, 1.0)));
        }
        if (n >= most) acc_ = std::fmod(acc_, kMs);
        return true;
    }

private:
    double at_ = 0, acc_ = 0;
};

// Les temps (ms) d'un aperçu de trait, qui part lentement puis accélère : ses tampons, à 8 ms l'un de l'autre, vont du
// recouvrement à l'écart, comme dans Photoshop (PhotoCraft #9916)
std::vector<double> previewTimes(const std::vector<std::array<float, 2>>& points, double size);

// Un passage du trait : son chemin, et ce qu'il a couvert. La symétrie en ajoute un par copie
struct BrushPass {
protected:
    using Coverage = std::array<uint16_t, kTile * kTile>;

    std::unordered_map<uint64_t, SharedPart<Coverage>> cov_; // par tuile du calque
    // Bords humides : la plus grande profondeur atteinte par un tampon en chaque pixel (1 au centre, 0 au bord)
    std::unordered_map<uint64_t, SharedPart<Coverage>> depth_;
    // Forme double : la couverture de la seconde pointe et, par tuile, ce qui reste à recomposer
    std::unordered_map<uint64_t, SharedPart<Coverage>> dualCov_;
    std::unordered_map<uint64_t, Rect> dualDirty_;
    float dualNext_ = 0;
    uint64_t dualIndex_ = 0;
    // Dynamique de la couleur par pointe : la couleur de chaque pixel, selon la force de chaque tampon
    std::unordered_map<uint64_t, SharedPart<std::vector<float>>> mix_;
    PenPose pen_{}, penLast_{}, penTo_{}; // stylet du tampon en cours, et des deux bouts du segment
    float x_ = 0, y_ = 0, p_ = 1;
    float next_ = 0; // distance restante avant le prochain tampon
    SpeedSpacing speed_;
    std::optional<std::array<float, 3>> cell_; // Crayon fin : dernier pixel posé (centre du tampon, pression)
    float steppedX_ = 0, steppedY_ = 0;        // dernier pas du trait
    struct First {
        float x, y, pressure;
        PenPose pen;
    };
    std::optional<First> first_; // le premier tampon, qui attend la direction du trait (aimFirst)
    uint64_t step_ = 0, index_ = 0; // pas du trait (fondu), numéro du tampon (hasard)
    double time_ = 0, timeAcc_ = 0;  // aérographe : temps du trait, temps accumulé depuis le dernier tampon
    float direction_ = 0, initialDirection_ = 0; // direction du trait (radians, y vers le haut)
    bool hasDirection_ = false;
    friend class BrushStroke;
};

// Copiable : la copie peint sur le même calque et continue le trait à part (fin provisoire montrée en direct)
class BrushStroke : private BrushPass {
public:
    // color : alpha droit (non prémultiplié). erase : le trait efface au lieu de peindre.
    // clip : zone du document où le trait peut peindre. selection : si elle n'est pas vide, le trait est
    // limité à la sélection. La surface (calque ou masque) doit rester en place pendant toute la durée du trait.
    BrushStroke(Plane& layer, const BrushSettings& settings, const ToolColor& color, bool erase, Rect clip, Mask selection = {});

    // Coordonnées du document. Les deux renvoient le rectangle modifié. pressure dans [0, 1] ; pen : inclinaison, rotation
    // et molette du stylet
    Rect begin(float x, float y, float pressure, PenPose pen = {});
    Rect lineTo(float x, float y, float pressure, PenPose pen = {});
    // Aérographe : le temps passe (ms depuis le début du trait), des tampons tombent au point courant
    Rect advanceTime(double ms);
    // Fin du trait : la gomme Pavé pose un dernier carré sous le pointeur si l'espacement l'a laissé avant
    Rect finish();
    // Une pointe qui suit le trait attend que le pointeur bouge pour poser son premier tampon, déjà tourné ; un clic le pose à
    // finish, à l'angle de la pointe. L'Aérographe pose dans le temps, dès l'appui (PhotoCraft #35266). À donner avant begin,
    // par qui appelle finish ; holdsFirst : le tampon attend encore, à montrer sur une copie du trait
    void aimFirst();
    bool holdsFirst() const { return first_.has_value(); }
    const BrushSettings& settings() const { return s_; }
    // Ce que le trait a couvert jusqu'ici : les tuiles touchées, et la part peinte d'un pixel, même sans changement de
    // couleur (coordonnées du document)
    Rect touched() const;
    float covered(int x, int y) const;
    // Symétrie (PhotoCraft) : chaque copie est un passage de la même brosse sur les points du trait placés par elle, avec le
    // même hasard ; l'angle de la pointe ne change donc pas. Le trait garde en chaque pixel la plus forte couverture de ses
    // passages. À donner avant begin.
    void setMirrors(std::vector<Mirror> mirrors) { mirrors_ = std::move(mirrors); }
    // Symétrie d'après un tracé : une copie, dont chaque point suit la réflexion que donne sa position (Symmetry::localMirror)
    void setLocalMirror(std::function<std::optional<Mirror>(double x, double y)> mirror) { localMirror_ = std::move(mirror); }
    // La copie d'après un tracé avance à part, par mirrorTo, avec des points déjà reflétés : ceux du pointeur le sont avant
    // le lissage, qui n'arrondit pas de la même façon des deux côtés d'un tracé courbe
    void setMirrorApart(bool on) { mirrorApart_ = on; }
    Rect mirrorTo(float x, float y, float pressure, PenPose pen = {});
    void onPointerGrid(float& x, float& y) const; // BrushSettings::pointerGrid
    // « Verrouiller les pixels transparents » : le trait change les couleurs, jamais l'alpha. Une gomme
    // peint alors la couleur donnée au constructeur, comme dans Photoshop.
    void setPreserveTransparency(bool on) { preserve_ = on; }
    // Crayon sur les pixels d'un document Lab 8 bits : ceux qu'il couvre en entier prennent les niveaux de lab8Levels
    void setLab8Levels(bool on) { lab8_ = on; }
    // La couleur donnée au constructeur, telle qu'elle a été choisie dans le mode du document, que le sRVB couperait (PhotoCraft #28551)
    void setPicked(std::optional<std::array<float, 4>> values) { picked_ = values; }
    // Crayon dans un document CMJN ou Lab de 8 ou 16 bits : Produit mélange les valeurs mêmes des couches (PhotoCraft #32735)
    void setChannelMultiply(bool on) { channelMultiply_ = on; }
    // Un ton direct ou une encre Multicouche garde l'encre : les modes de fusion se posent sur son ton. La couleur donnée est déjà
    // de l'encre ; toneSource : la source (un motif) est, elle, un ton (PhotoCraft #28466)
    void setInk(bool on, bool toneSource) { ink_ = on, toneSource_ = on && toneSource; }
    // Dynamique de la couleur : la couleur tirée des deux couleurs choisies passe par target, comme le gris que le Crayon
    // écrit sur un masque
    void setTargetColor(std::function<ToolColor(const ToolColor&)> target) { targetColor_ = std::move(target); }
    // Crayon sur une seule couche de couleur : la valeur que toutes les couches prennent à la place de la couleur, en Normal
    // et en Fondu, et en Produit avec setChannelMultiply (pencilComponentLevel) ; l'appelant rend ensuite les autres couches
    void setComponentLevel(std::function<std::optional<float>(const ToolColor&)> level) { componentLevel_ = std::move(level); }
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

    // Un tampon : centre, rayon, angle (radians), arrondi, flux, plafond d'opacité, couleur (alpha droit)
    struct Dab {
        float x = 0, y = 0, radius = 0.5f, angle = 0, roundness = 1, flow = 1, opacity = 1;
        ToolColor color{};
        bool enlarged = false; // Crayon : la pression donnait moins que la largeur minimale
        bool pressureSized = false; // la taille réduite par la pression garde le disque ordinaire
        bool tall = false; // hauteur allongée par l'inclinaison : l'arrondi peut dépasser 1 (forme échantillonnée)
        bool turned = false; // ellipse plus haute que large, rendue couchée : grand axe d'abord, angle tourné d'un quart de tour
        bool flipX = false, flipY = false; // retournements de la pointe, gigue comprise
        float depth = 1;                   // Texture à chaque pointe : sa profondeur
        TipProjection projection{};
        // Pointe ronde que la Projection allonge : une ellipse couchée (tall et turned). Sa projection et son angle propre, pour la
        // charge du Pinceau mélangeur, qui suit la pointe d'origine
        TipProjection lengthened{};
        float ownAngle = 0;
        // Gomme nette dont la pression ne laisse que quelques pixels : cœur plein, puis épaule de cette largeur (0 : pointe
        // ordinaire). Ces tampons ne s'ajoutent pas, chaque pixel garde le plus fort (PhotoCraft #19086)
        float core = 0, shoulder = 0;
        float wet = 1, mix = 1; // Transfert : parts de l'Humidité et du Mélange (Pinceau mélangeur)
    };
    // Les tampons d'un pas (Dynamique de forme, Diffusion, Transfert, Dynamique de la couleur), règle de PhotoCraft
    std::vector<Dab> dabsAt(float x, float y, float pressure, float direction);
    // Le pinceau et les outils de retouche avancent du même pas, indépendamment du nombre de tampons.
    void setDirection(float dx, float dy);
    void setPen(const PenPose& pen) { pen_ = pen; } // stylet des prochains tampons (dabsAt, nextDabs, stepFor)
    std::vector<Dab> nextDabs(float x, float y, float pressure);
    float stepFor(float pressure) const;

private:
    struct TilePaint; // une tuile du calque pendant sa peinture
    Rect dab(const Dab& d);
    Rect stepFirst();
    void prepare(); // au premier point : ce qui ne change pas pendant le trait
    // Pixel (x, y) du calque à la couverture k du trait, avant Texture, opacité et sélection
    void compose(TilePaint& t, int x, int y, float k, unsigned sel, const ToolColor& color, const float* mixed);
    template<bool wet, class Tip> void plainRows(TilePaint& t, Rect part, const Tip& tip, float flow, float top, const ToolColor& color);
    void mixColor(float* under, const ToolColor& color, float covered, float value, float ceiling);
    void dualStep(float x, float y);
    void dualDab(const Dab& d);
    float dualSpacing() const { return std::max(0.5f, std::max(s_.dualBrush.size, 1.0f) * std::max(s_.dualBrush.spacing, 0.01f)); }
    Rect flushDual();
    Rect flushed(Rect dirty) { return dual_ ? flushDual() : dirty; } // fin d'un appel : ce que la Forme double a retardé
    Rect start(float x, float y, float pressure, const PenPose& pen);
    Rect advance(float x, float y, float pressure, const PenPose& pen);
    Rect wait(double ms);
    // step(passage) sur le trait, puis sur chaque copie ; pendant qu'une copie avance, copies_ tient les autres passages
    template<class Step> Rect eachPass(Step step);
    std::array<float, 2> placed(size_t pass, float x, float y) const; // le point du trait (0) ou d'une copie
    Rect step(float x, float y, float pressure);
    float radiusFor(float pressure) const;
    float baseDiameter(float pressure) const;
    float unflooredDiameter(float pressure) const;
    float tiltHeight() const;
    bool lightEraser(float pressure) const;
    bool fineEraserDab(float pressure, float baseDiameter, Dab& d) const;
    float smallDabCeiling(float pressure, float baseDiameter, float diameter) const;
    bool pixelGrid() const;
    Rect gridTo(float x, float y, float pressure);
    float rawControl(const BrushDynamic& d, float pressure) const;
    float controlValue(const BrushDynamic& d, float pressure) const; // courbe de réponse comprise
    float controlAngle(const BrushDynamic& d, float pressure, float direction) const;
    float scalar(const BrushDynamic& d, float pressure, float r) const;
    float mixerScalar(const BrushDynamic& d, float pressure, float r) const;

    Plane& layer_;
    TileBuffer base_; // calque au début du trait
    BrushSettings s_;
    ToolColor color_;
    bool erase_;
    bool lab8_ = false, channelMultiply_ = false, ink_ = false, toneSource_ = false;
    std::optional<std::array<float, 4>> picked_; // setPicked
    std::function<ToolColor(const ToolColor&)> targetColor_;
    std::function<std::optional<float>(const ToolColor&)> componentLevel_;
    bool preserve_ = false;
    Rect clip_;
    Mask selection_;
    PixelSource source_;
    bool replace_ = false;
    std::function<Rgba8(float, float)> dabColor_;
    ExactDabColor exactDab_;
    TileBuffer work_; // Impressionniste : le calque avec les tampons à pleine opacité
    std::unordered_map<uint64_t, SharedPart<std::vector<float>>> exactWork_; // le même en valeurs exactes
    bool wetMeasured_ = false; // measuredWetEdges
    bool measuredTip_ = false;         // la pointe échantillonnée suit les mesures de Photoshop (voir SampledTip)
    std::shared_ptr<const TextureImage> texture_;
    bool plainTip_ = false;            // pour textureCombine
    bool strokeTexture_ = false;       // texture combinée au trait entier
    float opacity_ = 1;                // celle du trait
    bool dual_ = false, dualMeasured_ = false; // Forme double
    bool mixing_ = false;                      // Dynamique de la couleur par pointe
    std::optional<ToolColor> strokeColor_; // Dynamique de la couleur appliquée une fois par trait
    std::vector<Mirror> mirrors_;
    std::function<std::optional<Mirror>(double, double)> localMirror_;
    std::vector<BrushPass> copies_; // une par copie de mirrors_, puis celle de localMirror_
    size_t pass_ = 0;               // passage en cours : 0 le trait, sinon la copie pass_ - 1
    bool aimFirst_ = false;
    bool mirrorApart_ = false;
    std::shared_ptr<const DocumentColor> exact_; // document 16 ou 32 bits, CMJN, Lab ou gris : le trait se calcule dans ses valeurs
    std::unordered_map<uint64_t, std::shared_ptr<const NativePixels>> exactBase_; // valeurs du calque au début du trait
    PaintColor paint_;                                                             // dernière couleur convertie
    std::optional<ToolColor> painted_;
    void paintExact(float* px, int x, int y, float k, const PaintColor& color);
    void convertColor(const ToolColor& color);
};

} // namespace img

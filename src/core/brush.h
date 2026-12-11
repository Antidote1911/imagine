// Pinceau rond et gomme.
//
// Un trait accumule une couverture (16 bits) par pixel, puis recalcule chaque pixel touché à partir du
// calque tel qu'il était au début du trait : l'opacité plafonne ainsi sur tout le trait, et seul le flux
// s'accumule d'un tampon à l'autre, comme dans Photoshop.
#pragma once

#include "blend.h"
#include "layer.h"
#include "mask.h"
#include "smoothing.h"
#include "symmetry.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

namespace img {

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
    // grille des pixels, dureté et flux ignorés (règle de PhotoCraft, pencil_shape)
    bool aliased = false;
    // Gomme en mode Pavé : carré net de size pixels du document (16 pixels d'écran), du 7/16e avant le point aux
    // 9/16e après, bords arrondis au pixel ; taille, opacité, flux et pression ignorés (PhotoCraft, block_square)
    bool square = false;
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

// Hasard des variations (règle de PhotoCraft, rng.rs) : uniforme dans [0, 1), une suite par grandeur
float brushRandom(uint64_t seed, uint64_t index, uint64_t stream);
float brushNoise(int x, int y, uint64_t salt);

class BrushStroke {
public:
    // color : alpha droit (non prémultiplié). erase : le trait efface au lieu de peindre.
    // clip : zone du document où le trait peut peindre. selection : si elle n'est pas vide, le trait est
    // limité à la sélection. La surface (calque ou masque) doit rester en place pendant toute la durée du trait.
    BrushStroke(Plane& layer, const BrushSettings& settings, Rgba8 color, bool erase, Rect clip, Mask selection = {});

    // Coordonnées du document. Les deux renvoient le rectangle modifié. pressure dans [0, 1].
    Rect begin(float x, float y, float pressure);
    Rect lineTo(float x, float y, float pressure);
    // Aérographe : le temps passe (ms depuis le début du trait), des tampons tombent au point courant
    Rect advanceTime(double ms);
    const BrushSettings& settings() const { return s_; }
    // Symétrie : chaque tampon est aussi posé à travers ces copies, dans la même couverture (un seul trait)
    void setMirrors(std::vector<Mirror> mirrors) { mirrors_ = std::move(mirrors); }
    // « Verrouiller les pixels transparents » : le trait change les couleurs, jamais l'alpha. Une gomme
    // peint alors la couleur donnée au constructeur, comme dans Photoshop.
    void setPreserveTransparency(bool on) { preserve_ = on; }
    // Tampon de duplication, Forme d'historique : la couleur de chaque pixel vient de source (RGBA prémultiplié,
    // lu aux coordonnées du document du pixel peint) au lieu de la couleur donnée au constructeur
    // replace (Forme d'historique) : le pixel va vers la source, alpha compris (une source transparente efface)
    // au lieu de recevoir la source par-dessus (Tampon de duplication).
    void setSource(std::function<Rgba8(int x, int y)> source, bool replace = false)
    {
        source_ = std::move(source);
        replace_ = replace;
    }

private:
    using Coverage = std::array<uint16_t, kTile * kTile>;

public:
    // Un tampon : centre, rayon, angle (radians), arrondi, flux, plafond d'opacité, couleur (alpha droit)
    struct Dab {
        float x = 0, y = 0, radius = 0.5f, angle = 0, roundness = 1, flow = 1, opacity = 1;
        Rgba8 color{};
    };
    // Les tampons d'un pas (Dynamique de forme, Diffusion, Transfert, Dynamique de la couleur), règle de PhotoCraft
    std::vector<Dab> dabsAt(float x, float y, float pressure, float direction);

private:
    Rect dab(const Dab& d);
    Rect step(float x, float y, float pressure);
    float stepFor(float pressure) const;
    float radiusFor(float pressure) const;
    float baseDiameter(float pressure) const;
    float controlValue(const BrushDynamic& d, float pressure) const;
    float controlAngle(const BrushDynamic& d, float pressure, float direction) const;
    float scalar(const BrushDynamic& d, float pressure, float r) const;

    Plane& layer_;
    TileBuffer base_; // calque au début du trait
    BrushSettings s_;
    Rgba8 color_;
    bool erase_;
    bool preserve_ = false;
    Rect clip_;
    Mask selection_;
    std::function<Rgba8(int, int)> source_;
    bool replace_ = false;
    std::unordered_map<uint64_t, std::unique_ptr<Coverage>> cov_; // par tuile du calque
    // Bords humides : la plus grande profondeur atteinte par un tampon en chaque pixel (1 au centre, 0 au bord)
    std::unordered_map<uint64_t, std::unique_ptr<Coverage>> depth_;
    std::optional<float> wetHardness() const;
    float x_ = 0, y_ = 0, p_ = 1;
    float next_ = 0; // distance restante avant le prochain tampon
    uint64_t step_ = 0, index_ = 0; // pas du trait (fondu), numéro du tampon (hasard)
    double time_ = 0, timeAcc_ = 0;  // aérographe : temps du trait, temps accumulé depuis le dernier tampon
    float direction_ = 0, initialDirection_ = 0; // direction du trait (radians, y vers le haut)
    bool hasDirection_ = false;
    std::optional<Rgba8> strokeColor_; // Dynamique de la couleur appliquée une fois par trait
    std::vector<Mirror> mirrors_;
};

} // namespace img

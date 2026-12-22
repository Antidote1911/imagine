#pragma once

#include "../actions.h"
#include "../geometry.h"

#include <array>
#include <cstdint>
#include <span>

// Actions de Photoshop (.atn), versions 12 et 16 (d'après PhotoCraft, craft-psd atn et atn_cmds). Un évènement qui a un
// équivalent devient une étape d'Imagine ; les autres sont gardés tels quels (kActionPhotoshopStep), arrêtent la lecture
// tant qu'ils sont activés et sont réécrits à l'identique.
namespace img::atn {

struct Report {
    struct Kept {
        std::string action, step;
    };
    std::vector<Kept> kept;        // lecture : étapes sans équivalent (sélections d'outil et autres étapes sans effet non comprises)
    std::vector<std::string> own;  // écriture : commandes que Photoshop ne connaît pas, écrites pour Imagine seulement
    std::string error;
};

bool matches(std::span<const uint8_t> data);
std::vector<ActionSet> read(std::span<const uint8_t> data, Report& report); // vide : fichier illisible (report.error)
std::vector<uint8_t> write(const std::vector<ActionSet>& sets, Report& report); // toujours en version 16 ; vide : impossible

// Masque d'écrêtage : la commande d'Imagine bascule, les évènements de Photoshop non
inline constexpr const char* kClippingOn = "x:clipping=1";
inline constexpr const char* kClippingOff = "x:clipping=0";

// Taille de l'image et Taille de la zone de travail dépendent du document où l'action se joue : leurs réglages sont gardés
// dans les valeurs de l'étape.
struct ImageSize {
    double width = 0, height = 0; // 0 : d'après l'autre côté
    bool percent = false;
    double resolution = 0;        // 0 : inchangée
    std::optional<Resample> method; // vide : pas de rééchantillonnage
    bool scaleStyles = false;     // les effets de calque suivent la taille
    bool operator==(const ImageSize&) const = default;
};
struct CanvasSize {
    double width = 0, height = 0; // côté absent : has* faux
    bool hasWidth = false, hasHeight = false, percent = false, relative = false;
    int anchorX = 0, anchorY = 0; // −1 à gauche ou en haut, 0 au centre, 1 à droite ou en bas
    char color = 'b';             // arrière-plan, « f » premier plan, « w » blanc, « k » noir, « g » gris
    bool operator==(const CanvasSize&) const = default;
};
std::string value(const ImageSize& s);
std::string value(const CanvasSize& s);
std::optional<ImageSize> imageSize(const std::vector<std::string>& values);
std::optional<CanvasSize> canvasSize(const std::vector<std::string>& values);
// Évènement sans commande de menu dans Imagine, mais qu'il sait jouer : son étape reste kActionPhotoshopStep, avec ces
// réglages pour valeur
struct Op {
    enum class Kind : uint8_t {
        SetLayer,    // calque actif : text (nom, vide : inchangé), v[0] opacité en % (−1 : inchangée), v[1] mode (−1 : inchangé)
        SelectLayer, // v[0] : Pick ; text : nom
        ShowLayer,   // v[0] : 1 affiché, 0 masqué
        SetAdjustment, // calque de réglage actif : text, valeur « x:adj= »
        Fill,        // v[0] contenu (« f » premier plan, « b » arrière-plan, « w », « k », « g »), v[1] opacité, v[2] mode, v[3] zones transparentes gardées
        Color,       // v[0] : 0 premier plan, 1 arrière-plan ; v[1..3] : rouge, vert, bleu (0 à 1)
        DefaultColors,
        SwapColors,
        Select,      // v[0] : 1 pour une ellipse ; v[1..4] : haut, gauche, bas, droite ; v[5] : 1 en pourcentage
        Snapshot,    // text : nom ; v[0] : History::SnapshotFrom
        Last = Snapshot
    };
    enum Pick { Named, Front, Back, Above, Below };
    Kind kind = Kind::SetLayer;
    std::array<double, 6> v{};
    std::string text;
    bool operator==(const Op&) const = default;
};
std::string value(const Op& o);
std::optional<Op> op(const std::vector<std::string>& values);

// Taille du document après l'étape, et sa résolution
struct Sized {
    int width = 0, height = 0;
    double resolution = 0;
};
Sized resolve(const ImageSize& s, int width, int height, double resolution);
Rect resolve(const CanvasSize& s, int width, int height);

} // namespace img::atn

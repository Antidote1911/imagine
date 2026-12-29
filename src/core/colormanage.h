// Gestion des couleurs : Edition › Couleurs… (espaces de travail, règles à l'ouverture, options de conversion), profil
// d'un document, et affichage géré (du profil du document à celui de l'écran, épreuve, couleurs non imprimables, aperçu
// 32 bits). Règles de PhotoCraft (crates/engine-core : cmd/color_cmds.rs, display_color.rs, proof_sim.rs).
#pragma once

#include "blend.h"
#include "nativepixels.h"
#include "parallel.h"
#include "proof.h"

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace img {

// Règle pour un document dont le profil n'est pas celui de l'espace de travail
enum class ColorPolicy : uint8_t { Preserve, Convert, Off };

struct ColorSettings {
    // Espaces de travail : nom d'un profil intégré (IccProfile::builtin), ou chemin d'un fichier .icc
    std::string rgb = "srgb", cmyk = "coated-cmyk", gray = "dot-gain-20-compat";
    float spotDotGain = 20; // engraissement des tons directs (0 à 49 %)
    ColorPolicy policyRgb = ColorPolicy::Preserve, policyCmyk = ColorPolicy::Preserve, policyGray = ColorPolicy::Preserve;
    bool askMismatch = true, askPaste = true, askMissing = false;
    RenderingIntent intent = RenderingIntent::RelativeColorimetric;
    bool blackPoint = true, dither = true;
    std::string monitor = "auto"; // profil de l'écran ; « auto » : celui du bureau (screenProfile), sinon sRVB
    // « Fondre le texte avec un gamma » : le champ (1,00 à 3,00) garde sa valeur quand la case est décochée
    float textGamma = kTextGamma;
    bool textGammaOn = true;
    // « Désaturer les couleurs du moniteur de » : l'affichage seul ; le champ garde sa valeur case décochée (PhotoCraft #14244)
    int desaturate = 20; // en pourcentage, 0 à 100
    bool desaturateOn = false;
    bool operator==(const ColorSettings&) const = default;
};
// Réglages de l'application (posés par l'interface depuis ses préférences)
ColorSettings& colorSettings();
// Le temps de sa portée, ce fil et ceux de ses boucles lisent ces réglages-ci : un calcul de fond garde ceux de son départ pendant
// que l'utilisateur change les siens
class ColorSettingsScope {
public:
    explicit ColorSettingsScope(const ColorSettings& s) : own_(s), was_(std::exchange(detail::frozenColors, &own_)) {}
    ~ColorSettingsScope() { detail::frozenColors = was_; }
    ColorSettingsScope(const ColorSettingsScope&) = delete;
    ColorSettingsScope& operator=(const ColorSettingsScope&) = delete;

private:
    const ColorSettings own_;
    const ColorSettings* const was_;
};
// fn, à lancer dans un autre fil, avec les réglages de couleur de maintenant
template <class F> auto withColorSettings(F fn)
{
    return [colors = colorSettings(), fn = std::move(fn)]() mutable {
        const ColorSettingsScope scope(colors);
        return fn();
    };
}
// Les 13 jeux de réglages nommés, dans l'ordre du menu ; un jeu garde le profil de l'écran
const std::vector<std::string>& colorPresets();
ColorSettings colorPreset(const ColorSettings& from, const std::string& name);
std::string colorPresetOf(const ColorSettings& s); // « Custom » si aucun ne correspond ; le gamma du texte n'en fait pas partie

IccSpace spaceOf(ColorMode m);
// Profil intégré ou fichier (gardé en mémoire) ; nullptr s'il est illisible
IccProfilePtr resolveProfile(const std::string& spec);
IccProfilePtr workingProfile(ColorMode m);
// Le profil du document s'il convient à son mode (nullptr sinon), et celui dans lequel il est pris
IccProfilePtr embeddedProfile(const DocumentColor& c);
IccProfilePtr documentProfile(const DocumentColor& c);
// Profil des valeurs de l'image affichable (Document::composite) : sRVB en CMJN, Lab et bichromie
IccProfilePtr compositeProfile(const DocumentColor& c);
// Le profil du document diffère en couleur de l'espace de travail (« * » de l'onglet)
bool differsFromWorking(const DocumentColor& c);
// Une couleur sRVB dans l'espace de l'image affichable du document
std::array<float, 3> fromSrgb(const DocumentColor& c, const std::array<float, 3>& rgb);
// Couleur de premier plan ou d'arrière-plan telle qu'un document la peint : sa couleur imprimable (gris, CMJN, Lab)
Rgba8 swatchInDocument(const DocumentColor& c, Rgba8 color);
// La même, choisie en CMJN : la couleur d'écran de ces encres dans un document CMJN, que la peinture y pose telles quelles
// (keepInk ; PhotoCraft #4344, #4351)
Rgba8 inksInDocument(const DocumentColor& c, const std::array<float, 4>& inks, uint8_t alpha);
// Le gris (0 à 1) que le Crayon écrit sur un masque, une couche alpha ou en mode Masque d'un document c : en RVB,
// 0,30 R + 0,59 V + 0,11 B, au niveau entier en 8 bits (#28555) ; en gris, dans le profil du document ; en CMJN et en Lab,
// dans l'espace de travail de gris (#28556). Vide où ce n'est pas mesuré : CMJN et Lab 32 bits, autres modes
std::optional<float> pencilMaskGray(const DocumentColor& c, const ToolColor& color);
// Le gris, au niveau entier, que le Pinceau écrit en mode Masque d'un document Multicouche 8 bits : celui de la couleur dans
// l'espace de travail de gris (#28476). Vide ailleurs
std::optional<float> brushQuickMaskGray(const DocumentColor& c, Rgba8 color);
// Le gris que le Crayon écrit sur les pixels d'un document en niveaux de gris ou monochrome 8 bits : la couleur passe dans le
// profil du document (en 32 bits, le gris linéaire), et non au gris de sa luminance (PhotoCraft #17559, #27177). Vide hors de
// l'espace de gris par défaut, non mesuré
std::optional<float> pencilDocumentGray(const DocumentColor& c, const ToolColor& color);
// Ce que le Crayon écrit dans la seule couche de couleur ciblée, component, d'un document CMJN ou Lab, en valeur du document :
// le gris de pencilMaskGray en encre, par pas de 1/255 à toute profondeur, en CMJN ; en Lab, celui du RVB, tel quel dans L,
// et à l'échelle de 65280 dans a et b en 16 bits (PhotoCraft #28557). Vide ailleurs, et en 32 bits, non mesuré
// factor : en Produit, le niveau multiplie et ne passe pas à l'échelle de a et b en 16 bits (#32735)
std::optional<float> pencilComponentLevel(const DocumentColor& c, const ToolColor& color, int component, bool factor = false);
// La couleur d'arrière-plan telle que la Gomme la peint là où elle ne peut pas retirer d'opacité : dans un document 8 bits en
// gris, ou bichromie d'une ou deux encres, son gris dans le profil du document (0, 200, 0 : 171 en Gamma 2,2, 153 en Dot Gain
// 20 % ; PhotoCraft #28504, #28503). Vide ailleurs : la couleur de swatchInDocument
std::optional<Rgba8> eraserSwatch(const DocumentColor& c, Rgba8 color);
// Le gris (0 à 1) que la Gomme écrit sur le masque d'un document 8 bits en gris, bichromie, CMJN ou Lab : celui de la couleur
// d'arrière-plan dans l'espace de travail de gris (PhotoCraft #28505). Vide où ce n'est pas mesuré
std::optional<float> eraserMaskGray(const DocumentColor& c, Rgba8 color);
// Le gris d'une couleur que Remplir pose dans le mode Masque d'un document RVB 16 bits : 0,30 R + 0,59 V + 0,11 B sur la grille de
// 0 à 32768 (mesuré) ; le rouge pur y vaut 9830/32768, un peu sous 76,5/255, et sélectionne 76 (PhotoCraft #28220)
float quickMaskGray16(const std::array<float, 3>& srgb);
// Le même gris d'un document en gris, CMJN ou Lab de 8 ou 16 bits : celui de la couleur à la courbe du sRVB, comme une couleur de
// premier plan dans un document en gris (200, 30, 30 donne 104 ; PhotoCraft #17487). Vide ailleurs et hors du gris par défaut
std::optional<float> quickMaskFillGray(const DocumentColor& c, const ToolColor& color);
// Toutes les encres d'un document Multicouche ensemble. Edition › Remplir y écrit un seul gris, celui de la couleur dans l'espace de
// gris des Couleurs (200, 30, 30 donne 82 ; PhotoCraft #17479, #25358) ; le Pinceau, le Crayon et la Gomme aussi, en 8 bits
// (#17684, #27178, #28467). Rien : la conversion a échoué
std::optional<float> inkFillGray(Rgba8 color);
// Le ton (0 à 1) qu'une couleur pose sur un ton direct ou sur une encre Multicouche : les poids du RVB dans un document RVB ou en
// Couleurs indexées, l'espace de gris des Couleurs dans les autres modes (PhotoCraft #28466, #28467). Vide où ce n'est pas mesuré :
// Bichromie, CMJN et Lab au-delà de 8 bits, Niveaux de gris et Multicouche en 32 bits
std::optional<float> spotTone(const DocumentColor& c, const ToolColor& color);
// Le gris (0 à 1, en sRVB) que montrent les pastilles de couleur : le niveau 8 bits de la couleur dans l'espace de travail
// de gris, ou celui qu'elle écrit dans une seule couche de couleur (channel), vu en sRVB (PhotoCraft #18311, #17567).
// Vide si le profil ne se relie pas au sRVB
std::optional<float> swatchGray(const std::array<float, 3>& srgb, bool channel);
// La couleur (sRVB) telle que les encres d'une Bichromie l'impriment : son niveau 8 bits dans le profil de gris du document,
// puis les encres (PhotoCraft #28507). Vide sans encre
std::optional<std::array<float, 3>> swatchInks(const DocumentColor& c, const std::array<float, 3>& srgb);
// Du sRVB au gris d'un document 8 ou 16 bits dans l'espace de gris par défaut, à la courbe du sRVB : ce que prennent les
// motifs en couleur (PhotoCraft, PatternSpace::ProfileGray) ; nullptr ailleurs
std::shared_ptr<const ColorTransform> patternGrayTransform(const DocumentColor& c);
// Une couleur (sRVB) passée au gris d'Édition › Remplir par ce transfert ; un gris garde son niveau (PhotoCraft #32934)
std::array<float, 3> grayTone(const ColorTransform& t, const std::array<float, 3>& rgb);

// ---------------------------------------------------------------- ouverture
enum class OpenAction : uint8_t { Preserve, Convert, Discard, AssignWorking };
struct OpenQuestion {
    bool missing = false; // pas de profil ; sinon il diffère de l'espace de travail
    std::string embedded, working;
    OpenAction suggested = OpenAction::Preserve;
};
std::optional<OpenQuestion> openQuestion(const DocumentColor& c); // vide : rien à demander
class Document;
void resolveOpen(Document& doc, OpenAction a);
// Un fichier RVB sans profil dont les données EXIF disent sRVB est en sRVB, pas dans l'espace de travail (PhotoCraft #204) ; à
// appeler avant la règle de Couleurs…
bool tagExifSrgb(Document& doc);
void applyOpenPolicy(Document& doc); // sans question : la règle de Couleurs…

// ---------------------------------------------------------------- affichage
// Affichage › Format d'épreuve
struct ProofSetup {
    ProofKind kind = ProofKind::WorkingCmyk;
    std::string profile; // Personnalisé… ; vide : l'espace de travail du genre d'épreuve
    RenderingIntent intent = RenderingIntent::RelativeColorimetric;
    bool blackPoint = true, paper = false; // Simuler la couleur du papier
    bool operator==(const ProofSetup&) const = default;
};
// Affichage › Options d'aperçu 32 bits…
struct HdrPreview {
    bool highlights = false; // Compression des tons clairs
    float exposure = 0, gamma = 1;
    bool identity() const { return highlights || (exposure == 0.f && gamma == 1.f); }
    bool operator==(const HdrPreview&) const = default;
};
// Ce qu'une vue applique à l'image, en plus de la gestion des couleurs
struct ViewColor {
    ProofSetup setup;
    bool proof = false;        // Couleurs d'épreuve
    bool gamutWarning = false; // Couleurs non imprimables
    std::array<uint8_t, 3> gamutColor{128, 128, 128};
    float gamutOpacity = 1;
    HdrPreview hdr;
    bool operator==(const ViewColor&) const = default;
};
// Profil de l'écran (Couleurs… › Profil de l'écran)
IccProfilePtr monitorProfile();
// Le profil que le bureau donne à l'écran, celui de « Automatique » ; nul : sRVB (PhotoCraft #569). Faux si rien ne change
bool setScreenProfile(IccProfilePtr profile);
IccProfilePtr screenProfile();
// Réécrit des pixels RVBA prémultipliés pour l'écran. Vide : rien à faire (document et écran en sRVB), l'image va à
// l'écran telle quelle.
using DisplayFilter = std::function<void(uint8_t* rgba, int w, int h, std::ptrdiff_t stride)>;
DisplayFilter displayFilter(const DocumentColor& c, const ViewColor& view = {});

// L'image du document 32 bits à l'exposition et au gamma de l'aperçu, calculée sur ses valeurs exactes : ce qui dépasse 1
// redevient visible quand l'exposition baisse. out : comme Document::composite, à passer ensuite au filtre d'une vue sans
// aperçu 32 bits
void compositeExposed(const Document& doc, const HdrPreview& hdr, Rect r, uint8_t* out, std::ptrdiff_t stride);

// Alerte temporaire des points noir et blanc de Courbes et Niveaux, avant conversion vers l'écran.
enum class ClippingPreview { None, Shadows, Highlights };
void compositeClipping(const Document& doc, ClippingPreview mode, Rect r, uint8_t* out, std::ptrdiff_t stride);

// Valeurs du composite affichable vers Lab D50, avec le profil de travail si le document est sans profil.
std::shared_ptr<const ColorTransform> compositeToLab(const DocumentColor& c);

// Écart (ΔE) d'une couleur du document avec ce que le profil CMJN peut en imprimer ; au-delà de kGamutThreshold, elle
// n'est pas imprimable
constexpr float kGamutThreshold = 4;
std::function<float(const std::array<float, 3>&)> gamutDelta(const DocumentColor& c, const ProofSetup& setup);

} // namespace img

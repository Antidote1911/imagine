// Image › Mode : conversion d'un document d'un mode ou d'une profondeur à l'autre, couleurs indexées, bitmap, bichromie,
// multicouche, et Edition › Attribuer un profil et Convertir en profil. Règles de PhotoCraft (crates/engine-core/src/cmd :
// color_cmds.rs, image_cmds.rs, mode_cmds.rs, multichannel_cmds.rs). Les couleurs des calques (remplissages, dégradés,
// effets, texte, contours) et celles des styles de texte suivent ; masques et couches alpha ne changent pas.
#pragma once

#include "document.h"
#include "quantize.h"

#include <functional>
#include <optional>
#include <string>
#include <unordered_map>

namespace img {

// Nom de l'arrière-plan que crée une conversion qui aplatit (posé par l'interface, traduit)
struct ConvertOptions {
    RenderingIntent intent = RenderingIntent::RelativeColorimetric;
    bool blackPoint = true;
    bool dither = false; // Simulation : seulement vers 8 bits, depuis 8 bits
    bool printed = false; // une bichromie qui passe en gris donne le gris de ses couleurs imprimées, et non celui sous les encres
};
// Pixels et couleurs convertis du profil du document vers profile ; le document prend son mode et ce profil
bool convertToProfile(Document& doc, const IccProfilePtr& profile, const ConvertOptions& o);
// Les calques d'un autre document, dans ses couleurs from, passent dans celles de to : profil, mode et profondeur (PhotoCraft
// copy_to_document). size : la taille de leur document. Faux si l'un des deux n'a pas de calques (Bitmap, Couleurs indexées,
// Multicouche, Bichromie) ou si la conversion est impossible ; les calques ne changent alors pas.
bool convertLayers(std::vector<Layer>& layers, std::pair<int, int> size, const DocumentColor& from, const DocumentColor& to);
// Calques de réglage sans équivalent en gris (Teinte/Saturation, Balance des couleurs, Vibrance, Noir et blanc) :
// Convertir en profil demande avant de les supprimer
bool hasColorAdjustments(const Document& doc);
void discardColorAdjustments(Document& doc);

// Image › Mode › Niveaux de gris, RVB, CMJN, Lab. flatten (vers le gris, le CMJN et le Lab) : aplatit d'abord, même dans un
// document déjà dans ce mode. Faux si rien ne change. background : nom de l'arrière-plan créé.
// dither : du RVB 8 bits vers le gris, simule les tons perdus (Couleurs › Utiliser la simulation, PhotoCraft #30401)
bool convertMode(Document& doc, ColorMode mode, bool flatten, const std::string& background, bool dither = false);
// Un document RVB 8 bits perd certains calques de réglage en passant en gris, CMJN, Lab ou 32 bits ; lesquels dépend du mode
// d'arrivée (mesuré, PhotoCraft #28454). Dans un groupe, seule la Vibrance part.
enum class LossyMode : uint8_t { Grayscale, Cmyk, Lab, Bits32 };
bool losesAdjustments(const Document& doc, LossyMode to);
// Image › Mode › 8, 16, 32 bits par couche ; merged : nom du calque où se fondent les réglages que le 32 bits ne garde pas.
// discard (OK de la question) : ces réglages partent et les autres calques restent, sauf une Vibrance dans un groupe
// (PhotoCraft #28452)
bool convertDepth(Document& doc, SampleType depth, bool flatten, const std::string& background, const std::string& merged, bool discard = false);

// Image › Mode › Couleurs indexées
struct IndexedOptions {
    PaletteKind palette = PaletteKind::Selective;
    int colors = 256;
    ForcedColors forced = ForcedColors::BlackWhite;
    bool transparency = true;
    std::optional<std::array<float, 3>> matte; // Cache : couleur posée sous les pixels semi-transparents
    bool documentMatte = false; // le cache est une couleur du nuancier en valeurs d'un document gris : converti avec les pixels
    DitherKind dither = DitherKind::Diffusion;
    float amount = 0.75f;
};
// Faux, avec error (le nombre de couleurs demandé), si la palette Exacte ne suffit pas ; le document ne change pas
bool convertToIndexed(Document& doc, const IndexedOptions& o, const std::string& index, const std::string& background, std::string* error = nullptr);
// Le calque « Index » d'une palette Exacte à entrée transparente : comme un arrière-plan, sa transparence, sa position et son plan
// de travail sont verrouillés, et il ne se masque pas (PhotoCraft #20026). Déverrouillé à la main, c'est un calque ordinaire
bool isIndexLayer(const Document& doc, int layer);
// Forme d'historique en Couleurs indexées (PhotoCraft #17840, #22247) : la source rend l'entrée de chacun de ses pixels, et
// sa couleur dans la table du document peint
class IndexedSource {
public:
    // to : la table du document peint ; nullptr, les couleurs de la source telles quelles (le même calque)
    IndexedSource(Plane layer, const DocumentColor& from, std::shared_ptr<const ColorTable> to);
    std::optional<int> entry(int x, int y) const; // coordonnées du document ; rien pour un pixel transparent
    Rgba8 at(int x, int y) const;

private:
    Plane layer_;
    std::shared_ptr<const ColorTable> from_, to_;
    std::shared_ptr<const Mask> known_;
    mutable std::unordered_map<uint32_t, uint8_t> nearest_, replaced_; // d'après la table de la source, d'après celle du document peint
};
// Garde dans color les entrées des pixels peints depuis source sur layer, qui était before : peint où covered le dit, même
// sans changement de couleur. Seules les tuiles de la zone r (document) sont refaites.
void recordPaintedIndices(DocumentColor& color, Rect document, const Plane& layer, const Plane& before, const IndexedSource& source,
                          const std::function<bool(int x, int y)>& covered, Rect r);
// L'entrée connue du pixel (x, y), si elle montre encore la couleur c (alpha droit)
std::optional<int> knownEntry(const DocumentColor& color, int x, int y, const Rgb8& c);
// La couleur de la table la plus proche de c, hors de son entrée transparente ; rien sans autre entrée
std::optional<Rgb8> opaqueEntry(const ColorTable& table, const Rgb8& c);
// L'entrée de la table que montre le pixel (x, y) : celle que le document a notée, sinon la plus proche ; l'entrée
// transparente pour un pixel vide. Rien hors du document, sans table, ou sans entrée transparente (PhotoCraft #17538).
std::optional<int> entryAt(const Document& doc, int x, int y);

// Image › Mode › Table des couleurs : les pixels gardent leur entrée. Faux si la table est la même.
bool setColorTable(Document& doc, const ColorTable& table);
enum class TablePreset : uint8_t { BlackBody, Grayscale, Spectrum, SystemMac, SystemWindows, Web };
std::vector<Rgb8> presetTable(TablePreset p);

// Image › Mode › Bitmap, depuis les niveaux de gris : un seul arrière-plan noir et blanc. Le document est déjà à la
// résolution voulue.
void convertToBitmap(Document& doc, const BitmapScreen& screen, const std::string& background);
// Image › Mode › Bichromie, depuis les niveaux de gris ou une bichromie : les pixels restent en gris
std::vector<DuotoneInk> defaultInks(int count);
bool setDuotone(Document& doc, std::vector<DuotoneInk> inks);
// Image › Mode › Multicouche : chaque couche de couleur devient une encre (ton direct) ; names : Cyan, Magenta, Jaune,
// Noir, « Alpha %1 » traduits
struct InkNames {
    std::string cyan, magenta, yellow, black, alpha; // alpha : le nom sans son numéro (« Alpha »)
};
void convertToMultichannel(Document& doc, const InkNames& names, const std::string& background);

// Edition › Attribuer un profil (nullptr : aucun) ; sur 32 bits, sa variante linéaire. Faux si le profil ne convient pas.
bool assignProfile(Document& doc, const IccProfilePtr& profile);
// « <description> (Linear RGB Profile) » ; nullptr pour un profil à tables
IccProfilePtr linearVariant(const IccProfilePtr& p);

// Image aplatie en valeurs droites (0 à 1) ; un document d'un seul calque simple garde ses valeurs exactes
std::vector<RgbaF> flattenedPixels(const Document& doc);
// Aplatit dans le format du document, sur du blanc, sans perdre les valeurs d'un document d'un seul calque simple
void flattenNative(Document& doc, const std::string& background);

} // namespace img

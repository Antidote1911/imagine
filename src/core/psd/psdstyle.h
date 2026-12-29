#pragma once

#include "descriptor.h"
#include "psdfile.h"

#include "../document.h"

#include <map>

// Couleurs, remplissages, motifs, styles de calque, réglages et tracés : leurs blocs PSD ↔ les types d'imagine.
namespace img::psd {

using Rgb = std::array<float, 3>;

struct NamedPattern {
    std::string id;
    Pattern pattern;
};

// Ce que les blocs d'un calque ne disent pas d'eux-mêmes.
struct Context {
    int width = 1, height = 1;
    double dpi = 72;
    ColorMode mode = ColorMode::Rgb;
    std::shared_ptr<const CmykSpace> cmyk;
    IccProfilePtr profile; // du document
    std::vector<NamedPattern> patterns; // motifs du fichier ; à l'écriture, ceux déjà écrits ou à écrire
    size_t patternsInFile = 0; // à l'écriture : les premiers sont déjà dans les blocs gardés
    std::vector<std::string>* warnings = nullptr;
    void warn(std::string s) const
    {
        if (warnings) warnings->push_back(std::move(s));
    }
};

BlendMode blendFromKey(std::string_view key, bool* known = nullptr);
const char* blendKey(BlendMode m);
// Valeur d'énumération d'un descripteur : court (« Mltp ») ou long (« multiply »).
std::optional<BlendMode> blendFromId(std::string_view id);
Value blendValue(BlendMode m, bool longName = false);
GradientMethod methodFrom(const std::string& code);
const char* methodCode(GradientMethod m);

// Couleur d'une structure ancienne : espace (0 RVB, 1 TSL, 2 CMJN, 7 Lab, 8 gris) et quatre mots.
std::optional<Rgb> legacyColor(int space, const std::array<uint16_t, 4>& c, const CmykSpace* cmyk);
// inks : où garder les encres exactes d'une couleur CMJN ; à l'écriture, une couleur qui a les siennes les rend
std::optional<Rgb> colorFromDesc(const Descriptor& d, const CmykSpace* cmyk, ExactInks* inks = nullptr);
Descriptor colorToDesc(const Rgb& c, const ExactInks* inks = nullptr);

// key : SoCo, GdFl ou PtFl
std::optional<FillContent> fillFromDesc(std::string_view key, const Descriptor& d, const Context& c);
std::optional<FillContent> parseFill(std::string_view key, View data, const Context& c);
// Dégradé de bruit à plusieurs couleurs : lu comme un dégradé du noir au blanc, faute d'arrêts
bool variableNoise(const Descriptor& fill);
std::pair<std::string, Descriptor> fillToDesc(const FillContent& f, Context& c);
Bytes versionedBytes(const Descriptor& d);
std::optional<Descriptor> versionedPrefix(View data); // rien si illisible

std::vector<NamedPattern> parsePatterns(View data, const Context& c); // Patt, Pat2, Pat3 ; s'arrête au premier illisible
Bytes writePatterns(std::span<const NamedPattern> patterns);

// lfx2, lmfx et lfxs ; l'ancien lrFX.
std::optional<LayerStyle> parseEffects(View data, const Context& c);
std::optional<LayerStyle> parseLegacyEffects(View data);
Bytes writeEffects(const LayerStyle& s, Context& c);
LayerStyle effectsFromDesc(const Descriptor& d, const Context& c);
Descriptor effectsToDesc(const LayerStyle& s, Context& c);

extern const std::array<std::string_view, 17> kAdjustmentKeys;
// Rien : réglage qu'imagine ne sait pas représenter (bloc gardé tel quel).
std::optional<Adjustment> parseAdjustment(std::string_view key, View data, const Bytes* cged, const Context& c);
std::optional<Bytes> completeLookupProfile(View block, const Adjustment& adjustment);
std::vector<Block> writeAdjustment(const Adjustment& a, const Context& c);
// L'évènement « colorLookup » d'une action (PhotoCraft : la table, son nom et Simuler). Rien : à garder tel quel
std::optional<Adjustment> lookupFromAction(const Descriptor& d);
std::optional<Descriptor> lookupToAction(const Adjustment& a);

// Tracés : positions en fractions du document, sur 26 octets par enregistrement.
Path parsePath(View records, int width, int height, bool* initialFill = nullptr);
Bytes writePath(const Path& p, int width, int height, bool initialFill = false);
std::optional<VectorMask> parseVectorMask(View data, int width, int height);
Bytes writeVectorMask(const VectorMask& m, int width, int height);
// Contour de forme (vstk) ; fillEnabled : la forme est aussi remplie.
struct StrokeInfo {
    std::optional<ShapeStroke> stroke;
    bool fillEnabled = true;
};
std::optional<StrokeInfo> parseStroke(View data, const Context& c);
Bytes writeStroke(const ShapeStroke* s, bool fillEnabled, Context& ctx);

} // namespace img::psd

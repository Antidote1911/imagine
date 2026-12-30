// Disponibilité des commandes Texte › OpenType pour les plages de texte visées.
#pragma once

#include "core/textlayer.h"

#include <functional>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

using OpenTypeTarget = std::tuple<const img::TextContent*, size_t, size_t>; // bornes en octets UTF-8

struct OpenTypeFeatures {
    uint32_t bits = 0; // fonctions de CharStyle::OpenType
    uint32_t sets = 0; // ss01 à ss20
};

// Un glyphe d'une police : celui d'un caractère, ou l'une de ses variantes
struct FontGlyph {
    char32_t ch = 0;
    uint8_t feature = 0; // 0 : le caractère lui-même ; sinon le rang de la fonction, de aalt à ss20
    uint16_t value = 0;  // rang de la variante parmi celles de la fonction, depuis 1
    uint32_t unencoded = 0; // sans caractère : identifiant du glyphe dans cette face
    uint32_t base = 0;      // identifiant du glyphe du caractère, le même pour ses variantes ; 0 : inconnu
    std::optional<img::GlyphAlternate> alternate() const;
};

class QFont;
class QRawFont;
class QString;
// Bornes des axes d'une face variable et coordonnées du style nommé, si la face le propose.
struct FontAxisRange {
    std::string tag;
    float minimum, normal, maximum;
    std::optional<float> instance;
};
std::vector<FontAxisRange> fontAxisRanges(const QRawFont& font, const QString& style);

// Les caractères que wanted retient, dans l'ordre d'Unicode, chacun suivi de ses variantes (aalt, salt puis ss01 à ss20), chaque forme une
// seule fois ; lu dans les tables de la police, sans rien mettre en forme
// « Police entière » ajoute les espaces ayant leur propre glyphe, puis les glyphes sans caractère, par identifiant.
std::vector<FontGlyph> fontGlyphs(const QRawFont& font, const std::function<bool(char32_t)>& wanted, bool entire = false);
// Range les glyphes par identifiant (GID/CID), chaque variante à la suite de son caractère ; à égalité, l'ordre Unicode reste
void sortByGlyphId(std::vector<FontGlyph>& glyphs);
// Les variantes d'un seul caractère
std::vector<FontGlyph> characterAlternates(const QRawFont& font, char32_t ch);

// Le nom PostScript du fichier de police pour ce style, instance d'une police variable comprise ; vide : inconnu. D'un fil quelconque
std::string installedPostScriptName(const std::string& family, const std::string& style);

// La police dessine-t-elle autrement certains caractères dans cette langue (BCP 47) ? Pas dans celle que Qt demande toujours, celle
// du système. D'un fil quelconque
bool hasLocalForms(const QRawFont& font, const std::string& language);
struct LocalGlyph {
    uint32_t glyph = 0;
    double x = 0, y = 0; // depuis la place du glyphe remplacé, en cadratins, y vers le bas
};
struct LocalForm {
    int index = 0; // indice UTF-16 dans le texte
    uint32_t glyph = 0;
    std::vector<LocalGlyph> local; // plusieurs : une lettre et ses accents
};
// Les glyphes de [from, to[ que cette langue remplace sans changer, à un vingtième de cadratin près, la largeur de leur caractère
std::vector<LocalForm> localForms(const QRawFont& font, const QString& text, int from, int to, const std::string& language);
// Les caractères de [from, to[ que cette langue ne lie pas au précédent (« fi » en turc), quand Qt en ferait une ligature
std::vector<int> unboundLetters(const QRawFont& font, const QString& text, int from, int to, const std::string& language);
// La police a-t-elle en catalan un dessin pour « l·l » en index : un « ŀ » et un « l » ?
bool geminate(const QRawFont& font, const QString& text, int index, const std::string& language);

// La police a ses propres petites capitales (fonction smcp)
bool hasSmallCaps(const QFont& font);

// Sans langue, police manquante ou caractère dessiné par une police de repli : garder les commandes habituelles.
std::optional<OpenTypeFeatures> offeredOpenType(const std::vector<OpenTypeTarget>& targets);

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
    std::optional<img::GlyphAlternate> alternate() const;
};

class QRawFont;
// Les caractères que wanted retient, dans l'ordre d'Unicode, chacun suivi de ses variantes (aalt, salt puis ss01 à ss20), chaque forme une
// seule fois ; lu dans les tables de la police, sans rien mettre en forme
std::vector<FontGlyph> fontGlyphs(const QRawFont& font, const std::function<bool(char32_t)>& wanted);
// Les variantes d'un seul caractère
std::vector<FontGlyph> characterAlternates(const QRawFont& font, char32_t ch);

// Sans langue, police manquante ou caractère dessiné par une police de repli : garder les commandes habituelles.
std::optional<OpenTypeFeatures> offeredOpenType(const std::vector<OpenTypeTarget>& targets);

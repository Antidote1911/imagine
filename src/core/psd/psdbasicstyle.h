#pragma once

#include "enginedata.h"

#include "../textstyles.h"

namespace img {
struct CmykSpace;
}

namespace img::psd {

// Le style de paragraphe de base dans EngineData (PhotoCraft #31482) : une feuille normale décrit le premier texte du calque, elle
// ne dit pas ce que ce style fixe. PhotoCraft le range dans une entrée à lui des ressources, que nous lisons et écrivons : un
// dictionnaire des réglages de paragraphe et un de caractère, chaque valeur en texte JSON, les longueurs en points.
inline constexpr const char* kBasicParagraph = "PhotoCraftBasicParagraph";
// Rien si basic ne fixe rien. L'entrée garde aussi le style exact d'Imagine, que PhotoCraft ignore et retire en la réécrivant
std::optional<EngineValue> basicParagraphEntry(const TextStyle& basic, double dpi);
// Une valeur inconnue ou du mauvais type est laissée de côté
TextStyle readBasicParagraph(const EngineValue& entry, double dpi, const CmykSpace* cmyk);

} // namespace img::psd

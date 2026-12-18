// Disponibilité des commandes Texte › OpenType pour les plages de texte visées.
#pragma once

#include "core/textlayer.h"

#include <optional>
#include <tuple>
#include <vector>

using OpenTypeTarget = std::tuple<const img::TextContent*, size_t, size_t>; // bornes en octets UTF-8

struct OpenTypeFeatures {
    uint32_t bits = 0; // fonctions de CharStyle::OpenType
    uint32_t sets = 0; // ss01 à ss20
};

// Sans langue, police manquante ou caractère dessiné par une police de repli : garder les commandes habituelles.
std::optional<OpenTypeFeatures> offeredOpenType(const std::vector<OpenTypeTarget>& targets);

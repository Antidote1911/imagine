// Styles prédéfinis (panneau Styles) : une liste d'effets et, au besoin, les options de fusion enregistrées avec
// eux (mode, opacité de fond). Appliquer un style remplace les effets des calques ; Maj + clic les ajoute.
// Les groupes prédéfinis sont ceux de PhotoCraft (ses propres dessins), avec des noms français.
#pragma once

#include "effects.h"

#include <optional>
#include <string>
#include <vector>

namespace img {

struct StylePreset {
    std::string name;
    LayerStyle style;
    std::optional<BlendMode> blend;  // « Inclure les options de fusion de calque »
    std::optional<uint8_t> fill;     // opacité de fond (0..255)
    std::optional<uint8_t> opacity;  // opacité du calque (0..255)
};

struct StyleGroup {
    std::string name;
    std::vector<StylePreset> items;
    int builtin = -1; // rang du groupe livré, −1 pour un groupe de l'utilisateur
};

std::vector<StyleGroup> builtinStyles();

// Applique le style au calque (règle de PhotoCraft) : add garde les effets du calque et ajoute ceux du style ;
// sinon les effets sont remplacés et l'opacité de fond revient à 100 % si le style n'en porte pas.
void applyStylePreset(Layer& layer, const StylePreset& preset, bool add);

// Enregistrement d'un style de l'utilisateur (réglages de l'application) : octets, puis lecture
std::vector<uint8_t> encodeStylePreset(const StylePreset& p);
std::optional<StylePreset> decodeStylePreset(const uint8_t* data, size_t size);

} // namespace img

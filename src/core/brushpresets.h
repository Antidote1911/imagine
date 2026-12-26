// Formes prédéfinies (panneau Formes), celles de PhotoCraft (crates/paint/src/presets.rs) : Formes générales, dont les
// paires Rond flou / Rond dur reprennent celles de Photoshop, puis Formes sèches, humides et à effets spéciaux, dont les
// pointes et les textures sont calculées.
#pragma once

#include "brush.h"

#include <optional>
#include <string>
#include <vector>

namespace img {

struct BrushPreset {
    std::string name;
    std::string group;
    BrushSettings brush;
    bool capturesSize = true;          // « Inclure la taille de la forme » ; sinon la taille de l'outil reste
    bool capturesToolSettings = false; // mode, opacité, flux et pression de la barre d'options
    std::vector<std::string> folder{};  // sous-dossiers de la bibliothèque, du parent vers l’enfant
    std::string pattern{};              // « Inclure le motif » : celui du Tampon de motif, par identifiant ou par nom (PhotoCraft #28230)
    std::optional<Rgba8> foreground{};  // couleur droite d'un outil prédéfini converti avec sa couleur
    std::optional<bool> eraserPencil{}; // faite avec la Gomme et ses réglages : son mode, Crayon ou Pinceau (PhotoCraft #28241)
};

const std::vector<BrushPreset>& builtinBrushPresets();
const std::vector<std::string>& brushPresetGroups();

// La forme de l'outil une fois la forme prédéfinie choisie : celle de la forme prédéfinie, avec la taille et les
// réglages de la barre d'options qu'elle ne contient pas laissés tels quels (règle de PhotoCraft, picked_over)
BrushSettings pickPreset(const BrushPreset& preset, const BrushSettings& current);

} // namespace img

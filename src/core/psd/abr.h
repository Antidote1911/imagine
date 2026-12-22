// Bibliothèques de formes Photoshop (.abr). Les valeurs de la pointe sont des quantités de peinture.
#pragma once

#include "../brushpresets.h"

#include <array>
#include <span>

namespace img::abr {

constexpr size_t kMaxBrushes = 20000;
constexpr size_t kMaxFileBytes = 512u << 20;

// Bilan commun à l’import et à l’export. Une pointe introuvable ne devient jamais une forme ronde.
struct Report {
    size_t skipped = 0;
    // Pointes à poils, érodables et d’aérographe : les noms des formes ignorées (PhotoCraft #25339).
    enum Tip { Bristle, Erodible, Airbrush, TipCount };
    std::array<std::vector<std::string>, TipCount> unsupportedTips{};
    bool texture = false, dual = false, pose = false, reduced = false, unsupportedTool = false;
};

// Lecture des versions 1, 2 et 6 à 10. Un résultat vide indique un échec.
std::vector<BrushPreset> read(std::span<const uint8_t> data, const std::string& group, Report& report);
// Écriture en version 6.2 avec les dossiers et les pointes partagées. Aucun fichier partiel en cas d’erreur.
std::vector<uint8_t> write(std::span<const BrushPreset> presets, Report& report);

} // namespace img::abr

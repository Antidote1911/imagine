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
    std::vector<std::string> missingTextures{}; // motifs cités mais absents du fichier : le papier calculé les remplace
    bool missingDual = false;                   // pointe de Forme double absente : une pointe ronde la remplace
    bool reduced = false;                       // pointe de plus de 2 500 pixels ou motif de plus de 1 024 pixels de côté
    bool textureScale = false;                  // motif réduit dont l'échelle dépasserait 1 000 %
    bool unsupportedTool = false;
    bool responseCurves = false; // à l'export : le format n'a pas de courbes de réponse
    bool capturedFlow = false;   // à l'export : la pâleur du Transfert est passée dans le Flux des réglages d'outil gardés
    bool faint = false;          // à l'export : une forme pâle sans réglages d'outil reçoit un Flux seul, que d'autres logiciels prennent pour eux
};

// Lecture des versions 1, 2 et 6 à 10. Un résultat vide indique un échec.
std::vector<BrushPreset> read(std::span<const uint8_t> data, const std::string& group, Report& report);
// Écriture en version 6.2 avec les dossiers et les pointes partagées. Aucun fichier partiel en cas d’erreur.
std::vector<uint8_t> write(std::span<const BrushPreset> presets, Report& report);

} // namespace img::abr

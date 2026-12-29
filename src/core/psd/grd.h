// Fichiers de dégradés de Photoshop (.grd, version 5 : Photoshop 6 et suivants), repris de craft-psd (grd.rs) :
// « 8BGR », version 5, puis un descripteur versionné dont la liste GrdL tient les dégradés ; à la suite, en option,
// la hiérarchie des dossiers (« 8BIMphry »). Les couleurs sont lues dans le modèle où elles sont rangées.
#pragma once

#include "../gradientpresets.h"
#include "presetfolders.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace img::grd {

constexpr size_t kMaxGradients = 10000; // dégradés lus au plus dans un fichier
constexpr size_t kMaxStops = 1000;      // arrêts lus au plus par dégradé
using psd::kMaxFolderDepth;
using psd::kMaxFolderName;
using psd::kMaxFolderBytes;

// Couleur d'un arrêt telle qu'elle est rangée
struct Color {
    enum class Model { Rgb, Hsb, Cmyk, Lab, Gray, Foreground, Background };
    Model model = Model::Rgb;
    // Rgb : 0 à 1 ; Hsb : teinte en degrés, saturation et luminosité de 0 à 1 ; Cmyk : encres de 0 à 1 ;
    // Lab : L de 0 à 100, a, b ; Gray : encre de 0 à 1 (0 : blanc) dans v[0]
    std::array<float, 4> v{};
    bool operator==(const Color&) const = default;
};

struct Stop {
    float location = 0; // 0 à 1
    float midpoint = 0.5f; // 0 à 1
    Color color;
    bool operator==(const Stop&) const = default;
};

struct Gradient {
    std::string name;
    bool noise = false; // dégradé de bruit (ClNs) : sans arrêts
    std::vector<Stop> stops;
    std::vector<std::array<float, 3>> opacity; // (position, opacité, milieu), de 0 à 1
    std::optional<NoiseGradient> settings{}; // dégradé de bruit : ses réglages, quand le fichier les a
    bool operator==(const Gradient&) const = default;
};

struct File {
    std::vector<Gradient> gradients;
    // Vide pour un fichier sans dossiers, sinon un chemin par dégradé (le plus extérieur d'abord ; vide : à la racine)
    std::vector<std::vector<std::string>> folders;
    bool operator==(const File&) const = default;
};

using Bytes = std::vector<uint8_t>;
using View = std::span<const uint8_t>;

// Liste à plat ; error reçoit la raison d'un échec
std::optional<std::vector<Gradient>> parse(View data, std::string* error = nullptr);
// Liste et dossiers ; une hiérarchie illisible est une erreur (parse lit encore la liste)
std::optional<File> parseWithFolders(View data, std::string* error = nullptr);
Bytes write(const std::vector<Gradient>& gradients);
// folders : vide, ou un chemin par dégradé
std::optional<Bytes> writeWithFolders(const std::vector<Gradient>& gradients, const std::vector<std::vector<std::string>>& folders,
                                      std::string* error = nullptr);

// Couleur d'un arrêt pour un préréglage : RVB de 0 à 1 (sans profil pour le CMJN), ou premier plan et arrière-plan
GradientPreset::ColorStop presetColor(const Color& c, float location);

// Préréglage tiré d'un dégradé du fichier (arrêts triés, milieux et opacités gardés seulement s'ils comptent)
GradientPreset presetOf(const Gradient& g);

// Import dans le panneau Dégradés (gradient.presets.importGrd de PhotoCraft) : le fichier devient un groupe nommé
// group, ses dossiers du premier niveau des sous-groupes (les plus profonds restent dans GradientPreset::folder).
// Les dégradés de bruit sont sautés ; taken : noms déjà pris dans la bibliothèque (un doublon reçoit « nom 2 »…).
struct Import {
    GradientGroup group;
    std::vector<std::string> names;    // noms retenus, dans l'ordre du fichier
    std::vector<std::string> warnings; // remarques en français
};
std::optional<Import> importGradients(View data, const std::string& group, const std::vector<std::string>& taken,
                                      std::string* error = nullptr);

// Export (gradient.presets.exportGrd) : chaque préréglage avec le chemin de son groupe (et sous-groupe), suivi
// de son propre dossier
struct ExportItem {
    const GradientPreset* preset = nullptr;
    std::vector<std::string> path;
};
std::optional<Bytes> exportGradients(const std::vector<ExportItem>& items, std::string* error = nullptr);

// Toute la bibliothèque du panneau Dégradés en un .grd (chemin : groupe, sous-groupe, dossier), et retour ; un
// groupe vide n'est pas gardé
std::optional<Bytes> writeLibrary(const std::vector<GradientGroup>& groups, std::string* error = nullptr);
std::vector<GradientGroup> readLibrary(View data);

} // namespace img::grd

// Tranches (outils Tranche et Sélection de tranche, Calque › Nouvelle tranche d'après un calque), comme dans
// Photoshop et PhotoCraft (crates/doc/src/slices.rs). Le document garde ses tranches utilisateur (tracées) et
// d'après un calque (elles suivent le contenu du calque) ; les tranches automatiques ne sont pas gardées : ce sont
// les rectangles qui remplissent le reste de la zone de travail, recalculés à chaque fois, comme Photoshop.
#pragma once

#include "types.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace img {

class Document;

struct Slice {
    enum class Origin : uint8_t { Auto, Layer, User };
    enum class Kind : uint8_t { Image, NoImage, Table }; // Options de tranche › Type
    uint32_t id = 0;
    Origin origin = Origin::User;
    uint64_t layerUid = 0; // tranche d'après un calque : le calque suivi
    std::string name;      // vide : le nom formé « <document>_<NN> »
    Rect rect;
    Kind kind = Kind::Image;
    std::string url, target, message, alt;
    // Tranche « Aucune image » : texte de la cellule (HTML ou non), alignement horizontal (0 par défaut, 1 gauche,
    // 2 centre, 3 droite) et vertical (0 par défaut, 1 haut, 2 ligne de base, 3 milieu, 4 bas)
    std::string cellText;
    bool cellHtml = false;
    uint8_t hAlign = 0, vAlign = 0;
    // Couleur d'arrière-plan de la tranche : 0 aucune, 1 cache, 2 couleur (background)
    uint8_t backgroundKind = 0;
    Rgba8 background{255, 255, 255, 255};
    bool operator==(const Slice&) const = default;
};

// Une tranche telle qu'affichée et exportée : numérotée de haut en bas puis de gauche à droite, à partir de 1
struct ResolvedSlice {
    int number = 0;
    std::optional<uint32_t> id; // vide : tranche automatique
    Slice::Origin origin = Slice::Origin::Auto;
    Rect rect;
    std::string name;
};

// Rectangles qui pavent canvas moins taken : grille le long des bords des tranches, cases libres réunies en
// bandes horizontales, puis bandes de mêmes colonnes réunies vers le bas
std::vector<Rect> autoSlices(Rect canvas, const std::vector<Rect>& taken);
// Toutes les tranches de la liste (les dernières au-dessus) et les tranches automatiques, dans l'ordre d'affichage.
// Une tranche recouverte en partie apparaît une fois par morceau visible
std::vector<ResolvedSlice> resolveSlices(Rect canvas, const std::vector<Slice>& list, const std::string& base);
// Coupures intérieures d'une longueur len en n parts égales (chaque bord au pixel le plus proche, à la moitié celui d'avant, PhotoCraft #28142), ou en
// parts de px pixels (la dernière prend le reste)
std::vector<int> evenCuts(int len, int n);
std::vector<int> pixelCuts(int len, int px);
// Les tranches d'après un calque suivent le contenu de leur calque (à appeler après un changement de pixels)
void updateLayerSlices(Document& doc);

} // namespace img

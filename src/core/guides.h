// Affichage › Repères › Nouvelle disposition de repères… : calcul des repères, règle de Photoshop telle que
// PhotoCraft l'a reprise (crates/engine-core/src/guide_layout.rs)
#pragma once

#include "types.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace img {

class Document;
struct Guide;

struct GuideLayout {
    int columns = 0, rows = 0;              // 0 : pas de colonnes (de rangées)
    double width = 0, height = 0;           // taille fixe d'une colonne (rangée), 0 : la place disponible partagée
    double gutter = 0, rowGutter = 0;       // gouttières
    double top = 0, left = 0, bottom = 0, right = 0; // marges
    bool center = false;                    // centrer les colonnes de taille fixe
    bool clear = false;                     // effacer les repères existants
    bool artboards = false;                 // sur chaque plan de travail choisi, au lieu de la zone de travail
    // Longueurs données en % de la cible, chacune de la sienne : largeur, gouttière, hauteur, gouttière des rangées, puis les
    // marges haut, gauche, bas et droite (PhotoCraft guide_layout.rs)
    std::array<bool, 8> percent{};
    std::optional<Rgba8> color; // des repères ajoutés ; vide : celle des préférences
};

// Les repères de la disposition dans le rectangle target, ajoutés à existing (sans doublon) ; error reçoit la raison
// d'un refus (marges trop grandes, colonnes qui ne tiennent pas, rien demandé)
std::optional<std::vector<Guide>> layoutGuides(const GuideLayout& l, Rect target, const std::vector<Guide>& existing, std::string& error);

// La même disposition sur chaque plan de travail. « Effacer » n'y retire que les repères qui passent sur l'un d'eux
std::optional<std::vector<Guide>> layoutGuidesOn(const GuideLayout& l, const std::vector<Rect>& boards, const std::vector<Guide>& existing, std::string& error);

} // namespace img

// Plans de travail (outil Plan de travail de Photoshop, touche V) : groupes de premier niveau qui découpent leurs
// calques à leur rectangle et peignent leur fond ; le canevas s'agrandit pour les contenir tous (modèle de PhotoCraft,
// crates/engine-core/src/cmd/artboard_cmds.rs).
#pragma once

#include "layer.h"

#include <string>
#include <utility>

namespace img {

class Document;

// Tailles prédéfinies de la barre d'options (celles de PhotoCraft) : nom, largeur, hauteur
struct ArtboardPreset {
    const char* name;
    int width, height;
};
const std::vector<ArtboardPreset>& artboardPresets();

// Nouveau plan de travail en haut de la pile ; takeBackground : le premier plan prend l'Arrière-plan (devenu calque
// ordinaire) s'il le touche. Le canevas s'agrandit ensuite pour le contenir. Rend son rang.
int makeArtboard(Document& doc, Rect rect, Artboard board, std::string name, bool takeBackground);
// Agrandit le canevas pour contenir tous les plans de travail ; un plan à gauche ou au-dessus décale tout le document
// d'autant. Rend le décalage.
std::pair<int, int> fitCanvasToArtboards(Document& doc);
// Le plan de travail le plus haut qui contient le point, ou -1 ; celui qui contient le calque i (lui-même), ou -1
int artboardAt(const Document& doc, double x, double y);
int artboardOf(const Document& doc, int i);
// « Plan de travail n » : le premier numéro libre
std::string nextArtboardName(const Document& doc, const std::string& base);

} // namespace img

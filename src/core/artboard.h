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
// Étendue de ce que montre le calque i (un groupe : ses enfants visibles ; un calque de forme ou de remplissage sans
// forme : son tracé ou le canevas), vide s'il ne montre rien
Rect shownBounds(const Document& doc, int i);
// Calque › Nouveau › Plan de travail… : la place d'un nouveau plan de w × h, à droite du plan le plus à droite (100 px
// plus loin, au haut du plan le plus haut), ou à l'origine s'il n'y en a pas (PhotoCraft)
Rect newArtboardRect(const Document& doc, int w, int h);
// Calque › Nouveau › Plan de travail d'après un groupe : le groupe g devient un plan de travail de premier niveau, à
// l'étendue de ses calques visibles (ou du canevas, ou à droite du dernier plan), en mode Normal à 100 % ; -1 si g
// n'est pas un groupe ordinaire
int artboardFromGroup(Document& doc, int g, Artboard board);
// Calque › Nouveau › Plan de travail d'après des calques… : les calques choisis (hors plans de travail) vont dans un
// nouveau plan, à leur étendue ou de la taille w × h centrée sur eux (0 : leur étendue) ; -1 en cas d'échec
int artboardFromLayers(Document& doc, std::string name, int w, int h, Artboard board);
// « Plan de travail n » : le premier numéro libre
std::string nextArtboardName(const Document& doc, const std::string& base);

} // namespace img

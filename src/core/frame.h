// Cadres (outil Image de Photoshop, touche K) : un cadre est un groupe fermé dont le masque vectoriel est la forme
// du cadre ; son image est son seul enfant (modèle de PhotoCraft, crates/engine-core/src/cmd/frame_cmds.rs). Un
// contour facultatif est peint le long de la forme, par-dessus l'image.
#pragma once

#include "path.h"
#include "stroke.h"

#include <optional>
#include <string>

namespace img {

class Document;

// Crée le cadre de forme outline, au-dessus du calque content qu'il prend comme image (-1 : cadre vide, placé au-dessus
// du calque actif) ; le cadre devient le calque actif. Rend son rang.
int makeFrame(Document& doc, Path outline, std::optional<ShapeStroke> stroke, std::string name, int content = -1);
// Calque › Nouveau › Cadre d'après des calques… : les calques choisis deviennent l'image d'un cadre rectangulaire à leur
// étendue, ou de w × h centré sur elle (0 : leur étendue). Plusieurs calques sont d'abord associés en un groupe ; un
// Arrière-plan seul devient un calque ordinaire, un calque vide prend un cadre de 1920 × 1080 (PhotoCraft). -1 en cas
// d'échec.
int frameFromLayers(Document& doc, std::string name, double w, double h);
// Calque › Nouveau › Convertir en cadre : le calque de forme ou de texte i devient un cadre vide, de sa forme (un
// texte : son rectangle) mise à w × h autour de son centre. -1 si ce n'est pas un calque de forme ou de texte.
int convertToFrame(Document& doc, int i, std::string name, double w, double h);
// L'image du cadre frame (rang de son enfant), ou -1 s'il est vide
int frameContent(const Document& doc, int frame);
// Le cadre visible le plus haut dont la forme contient le point (x, y) du document, ou -1
int frameAt(const Document& doc, double x, double y);
// Le cadre qui contient le calque i (lui-même s'il est un cadre), ou -1
int frameOf(const Document& doc, int i);

} // namespace img

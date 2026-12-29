// Cadres (outil Image de Photoshop, touche K) : un cadre est un groupe fermé dont le masque vectoriel est la forme
// du cadre ; son image est son seul enfant (modèle de PhotoCraft, crates/engine-core/src/cmd/frame_cmds.rs). Un
// contour facultatif est peint le long de la forme, par-dessus l'image.
#pragma once

#include "geometry.h"
#include "path.h"
#include "stroke.h"

#include <array>
#include <optional>
#include <string>

namespace img {

class Document;
struct Layer;
struct Affine;

// Crée le cadre de forme outline, au-dessus du calque content qu'il prend comme image (-1 : cadre vide, placé au-dessus
// du calque actif) ; le cadre devient le calque actif. Rend son rang.
int makeFrame(Document& doc, Path outline, std::optional<ShapeStroke> stroke, std::string name, int content = -1);
// Calque › Nouveau › Cadre d'après des calques… : les calques choisis deviennent l'image d'un cadre rectangulaire à leur
// étendue, ou de w × h centré sur elle (0 : leur étendue). Plusieurs calques sont d'abord associés en un groupe ; un
// Arrière-plan seul devient un calque ordinaire, un calque vide prend un cadre de 1920 × 1080 (PhotoCraft). -1 en cas
// d'échec.
int frameFromLayers(Document& doc, std::string name, double w, double h);
// Calque › Nouveau › Convertir en cadre : le calque de forme ou de texte i devient un cadre vide, de sa forme (un
// texte : le contour de ses lettres, letters) mise à w × h autour de son centre. -1 si ce n'est pas un calque de forme ou de
// texte, ou si son contour est vide.
int convertToFrame(Document& doc, int i, std::string name, double w, double h, const Path& letters = {});
// Largeur et hauteur du contour dont Convertir en cadre part ; nullopt s'il n'en a pas
std::optional<std::array<double, 2>> convertSize(const Layer& layer, const Path& letters = {});
// L'image du cadre frame (rang de son enfant), ou -1 s'il est vide
int frameContent(const Document& doc, int frame);
// Le cadre visible le plus haut sous le point, ou -1. Une portée positive inclut le voisinage
// du contour, des deux côtés du tracé. Toutes les distances sont en pixels du document.
int frameAt(const Document& doc, double x, double y, double reach = 0, bool* border = nullptr);
// Le calque de forme visible et déplaçable dont le fond couvre (x, y) au-dessus du cadre vide frame, ou -1 : l'outil
// Image le déplace alors, pas le cadre (PhotoCraft)
int shapeAboveFrame(const Document& doc, int frame, double x, double y);
// Un cadre tracé de la taille box prend le calque i comme image : il le touche et fait au moins le tiers de sa largeur
// et de sa hauteur (PhotoCraft)
bool frameTakesLayer(const Document& doc, int i, Rect box);
// Le calque qu'un cadre tracé dans box prend comme image, ou -1 : le calque de pixels ou l'objet dynamique le plus haut sous sa
// forme, quel que soit le calque actif. Un calque masqué, verrouillé, déjà dans un cadre ou l'arrière-plan laisse celui de
// dessous ; une sélection limite un calque de pixels, pas un objet dynamique (PhotoCraft #13860)
int frameContentUnder(const Document& doc, Rect box);
// Le cadre qui contient le calque i (lui-même s'il est un cadre), ou -1
int frameOf(const Document& doc, int i);

// Ajustements d'un cadre et de son image (PhotoCraft) : l'image remplit le cadre en gardant ses proportions ; le cadre prend
// l'étendue de l'image ; l'image se centre dans le cadre. Faux si le cadre est vide ou son image sans étendue.
enum class FrameFit { Fill, FrameToContent, Center };
// method : le rééchantillonnage d'un contenu qui n'est pas un objet dynamique
bool fitFrame(Document& doc, int frame, FrameFit how, Resample method = Resample::Bicubic);
// Placement initial dans un cadre. Une image incorporée qui tient dans les deux sens reste à 100 %.
// Une image liée ou trop grande couvre le cadre, sauf si le redimensionnement est désactivé.
Affine frameImagePlacement(const Document& doc, int frame, int width, int height, bool linked, bool resize);
// Insère le contenu déjà placé dans le cadre, remplace son ancienne image et rend le rang de la nouvelle.
int putInFrame(Document& doc, int frame, Layer content);
// Le cadre, ou un groupe qui le contient, a sa position ou tout verrouillé
bool frameLocked(const Document& doc, int frame);
// Le cadre et son image passent par l'application affine m (largeur, hauteur et position du cadre seul)
bool setFrameRect(Document& doc, int frame, std::array<double, 4> rect);

} // namespace img

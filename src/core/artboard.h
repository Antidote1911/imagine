// Plans de travail (outil Plan de travail de Photoshop, touche V) : groupes de premier niveau qui découpent leurs
// calques à leur rectangle et peignent leur fond ; le canevas s'agrandit pour les contenir tous (modèle de PhotoCraft,
// crates/engine-core/src/cmd/artboard_cmds.rs).
#pragma once

#include "layer.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace img {

class Document;
struct Guide;

// Tailles prédéfinies de la barre d'options (celles de PhotoCraft) : nom, largeur, hauteur
struct ArtboardPreset {
    const char* name;
    int width, height;
};
const std::vector<ArtboardPreset>& artboardPresets();

// Nouveau plan de travail en haut de la pile ; takeBackground : le premier plan prend l'Arrière-plan (devenu calque
// ordinaire) s'il le touche. Le canevas s'agrandit ensuite pour le contenir (bySteps, la commande : growCanvasBySteps, au-dessus du calque actif). Rend son rang.
int makeArtboard(Document& doc, Rect rect, Artboard board, std::string name, bool takeBackground, bool bySteps = false);
// Boutons « + » du plan choisi. Insère un plan vide ou une copie complète juste au-dessus dans la pile.
// Renvoie son rang, ou −1 sans toucher au document si le nouveau canevas serait trop grand.
enum class ArtboardSide { Top, Right, Bottom, Left };
int addArtboardBeside(Document& doc, int index, ArtboardSide side, bool copy, std::string name);
// Agrandit le canevas pour contenir tous les plans de travail ; un plan à gauche ou au-dessus décale tout le document
// d'autant. Rend le décalage.
std::pair<int, int> fitCanvasToArtboards(Document& doc);
// Dupliquer le calque… vers un autre document (PhotoCraft #28103). De combien se déplace chaque plan copié seul, dont
// boards donne les rectangles : sans plan dans dest, à 100 px à droite de sa place d'origine ; sinon tous ensemble, à
// 100 px à droite de tout ce qui se voit dans dest, plans et calques libres sauf l'Arrière-plan, et centrés en hauteur.
// Vide s'ils sortiraient des coordonnées permises.
std::optional<std::vector<std::pair<int, int>>> duplicatedBoardShifts(const Document& dest, const std::vector<Rect>& boards);
// Déplace le plan i et tout son contenu, masques non liés compris : le plan garde son aspect
void moveArtboard(Document& doc, int i, int dx, int dy);
// fitCanvasToArtboards après cette copie : du côté où un plan dépasse, le canevas grandit de zones de travail entières
// jusqu'à le contenir, une de plus s'il finit juste sur un pas (400 px et un plan qui finit à 710 : 800 ; à 800 : 1200)
std::pair<int, int> fitCanvasToDuplicatedBoards(Document& doc);
// Ce qu'Exporter sous écrit d'un document à plans de travail : leur réunion, dans le canevas (qui ne rétrécit jamais) ;
// vide sans plan, ou s'ils couvrent déjà le canevas
Rect artboardArea(const Document& doc);
// Nouveau plan de travail, plan d'après un groupe et calques déplacés hors des plans (layers, leur étendue) : le canevas
// s'agrandit, du côté où un plan ou un calque dépasse, d'un canevas entier au moins (PhotoCraft)
std::pair<int, int> growCanvasBySteps(Document& doc, const std::vector<Rect>& layers = {});
// Plusieurs groupes sélectionnés grisent Plan de travail d'après un groupe (PhotoCraft)
bool canMakeArtboardFromGroup(const Document& doc);
// D'après des calques : ni plan de travail ni Arrière-plan, et des calques d'un seul plan de travail au plus
bool canMakeArtboardFromLayers(const Document& doc);
// Le plan de travail le plus haut qui contient le point, ou -1 ; celui qui contient le calque i (lui-même), ou -1
int artboardAt(const Document& doc, double x, double y);
int artboardOf(const Document& doc, int i);
// Après un glisser de l'outil Déplacement (PhotoCraft) : chaque calque déplacé (moved, rangs des blocs) rejoint, en haut de
// sa pile, le plan visible sous son centre ; sinon il reste dans le sien tant qu'il le touche ; sinon il rejoint celui qui
// tient plus d'un dixième de sa surface, ou le premier niveau. Un plan déplacé prend les calques libres qu'il couvre de plus
// d'un dixième. Les calques écrêtés suivent leur base ; Tout verrouiller garde un calque, ou ferme un plan. Vrai si un
// calque a changé de place.
bool autoNest(Document& doc, const std::vector<int>& moved);
// Un nouveau calque du premier niveau, rempli sur filled : en haut du plan le plus haut qu'il couvre, sauf écrêté ou plan
// verrouillé (PhotoCraft #19649). Rend son rang
int nestFilled(Document& doc, int at, const Rect& filled);
// Contenu neuf (importé, collé, forme) que sa place met hors de son plan de travail, le centre comptant : il passe au premier niveau,
// juste au-dessus de ce plan, ou en haut du plan visible plus haut dans la pile qui le couvrirait, juste au-dessus de celui-ci s'il
// est verrouillé (PhotoCraft off_board, above_board, #22471). Rend son nouveau rang. ink : sa place, quand le calque ne montre
// encore rien (un texte posé d'un clic) ; with : dernier des calques neufs posés au-dessus de lui, qui le suivent
int settleContent(Document& doc, int at, const Rect& ink = {}, int with = -1);
// Plusieurs calques neufs posés d'un coup, du bas vers le haut (PhotoCraft AboveNew) : le premier que sa place met hors du plan en
// sort avec ceux du dessus ; un calque écrêté reste sur sa base
void settleContents(Document& doc, const std::vector<int>& blocks);
// Étendue de ce que montre le calque i (un groupe : ses enfants visibles ; un calque de forme ou de remplissage sans
// forme : son tracé ou le canevas), vide s'il ne montre rien
Rect shownBounds(const Document& doc, int i);
// Calque › Nouveau › Plan de travail… : la place d'un nouveau plan de w × h, à droite du plan le plus à droite (100 px
// plus loin, au haut du plan le plus haut), ou à l'origine s'il n'y en a pas (PhotoCraft)
Rect newArtboardRect(const Document& doc, int w, int h);
// Calque › Nouveau › Plan de travail d'après un groupe : le groupe g devient un plan de travail de premier niveau, à
// l'étendue de ses calques visibles (ou du canevas, ou à droite du dernier plan), en mode Normal à 100 % ; les autres
// calques de premier niveau sélectionnés y entrent, au-dessus ou au-dessous des siens, et comptent dans l'étendue
// (PhotoCraft) ; -1 si g n'est pas un groupe ordinaire
int artboardFromGroup(Document& doc, int g, Artboard board);
// Calque › Nouveau › Plan de travail d'après des calques… : les calques choisis (hors plans de travail) vont dans un
// nouveau plan, à leur étendue ou de la taille w × h centrée sur eux (0 : leur étendue) ; -1 en cas d'échec
int artboardFromLayers(Document& doc, std::string name, int w, int h, Artboard board);
// Fichier › Exportation › Plans de travail vers fichiers… et en PDF : le plan b seul, à sa taille. overlapping :
// avec les plans visibles au-dessus de lui qui le chevauchent, et les calques hors des plans qui le changent (sinon son seul contenu) ; background faux : un fond
// blanc est laissé de côté (le reste du plan est alors transparent), comme PhotoCraft. Pixels RVBA prémultipliés,
// ligne après ligne, à la taille du plan
std::vector<uint8_t> renderArtboard(const Document& doc, int b, bool overlapping, bool background);
// Le document que cette fonction rend, et la place du plan dans celui-ci
std::pair<Document, Rect> artboardAlone(const Document& doc, int b, bool overlapping, bool background);
// Le plan b en document à calques, pour un export en PSD (PhotoCraft) : son groupe seul, à l'origine, sans couche, ni
// sélection, ni composition. overlapping : chaque plan visible au-dessus qui le chevauche devient un groupe ordinaire
// découpé à son rectangle, sur un calque de son fond (backgroundName, « %1 » : le nom du plan), et chaque calque hors des
// plans qui le change sur le canevas l'accompagne, coupé au plan (PhotoCraft #22400)
Document artboardDocument(const Document& doc, int b, bool overlapping, const std::string& backgroundName);
// Les noms des fichiers d'export des plans boards (dans cet ordre) : « <préfixe><nom du plan> », sans séparateur ni
// numéro (PhotoCraft) ; spaceToDash : les espaces deviennent « - » (PNG, JPEG, BMP, Targa, TIFF) ; les caractères
// qu'un nom de fichier ne peut pas porter deviennent « _ » ; un nom déjà pris par un plan précédent, sans tenir
// compte de la casse, reçoit « -2 », « -3 »…
std::vector<std::string> artboardFileNames(const Document& doc, const std::vector<int>& boards, const std::string& prefix, bool spaceToDash);
// Repère de plan de travail (PhotoCraft) : un repère qui passe à l'intérieur d'un plan (strictement entre ses bords)
bool isArtboardGuide(const Document& doc, const Guide& g);
// Effacer les repères du plan de travail sélectionné : les repères du document sans ceux du plan b
std::vector<Guide> withoutArtboardGuides(const Document& doc, int b);
// « Plan de travail n » : un de plus que le plus grand numéro du document (PhotoCraft)
std::string nextArtboardName(const Document& doc, const std::string& base);

} // namespace img

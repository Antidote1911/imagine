// Changements de géométrie : recadrage, taille de la zone de travail, taille de l'image (rééchantillonnage),
// rotations et symétries du document ou d'un calque, rognage.
#pragma once

#include "document.h"

#include <atomic>

namespace img {

// Les trois derniers ne servent qu'à la taille de l'image (Automatique : plus lisse en agrandissant, plus net en réduisant) ;
// les transformations les prennent pour Bicubique
// PreserveDetails : Lanczos puis une accentuation si l'image grandit, sinon Bicubique plus net ; Automatic (Taille de l'image) :
// PreserveDetails si un côté grandit, sinon Bicubique plus net
enum class Resample : uint8_t { Nearest, Bilinear, Bicubic, BicubicSmoother, BicubicSharper, BicubicAutomatic, PreserveDetails, Automatic };
enum class Turn : uint8_t { Rotate180, Rotate90Cw, Rotate90Ccw, FlipHorizontal, FlipVertical };

// Rectangle exact des pixels non transparents du calque, dans le document (vide si le calque est vide).
Rect contentBounds(const Plane& layer);
// Un pixel non transparent dans area (du document) ? S'arrête au premier trouvé
bool hasContent(const Plane& layer, Rect area);
bool hasContent(const Plane& layer); // où que ce soit : contentBounds n'est pas vide
// Pour un masque ou une couche alpha : rectangle des valeurs qui diffèrent de celle du fond.
Rect coverageBounds(const Plane& mask);
// Ce que montrent des calques copiés, dans doc : leurs pixels sous leurs masques, un groupe par ses enfants visibles. Une
// copie glissée se centre sur lui ; la zone de travail si rien ne se voit
Rect copiedBounds(const Document& doc, const std::vector<int>& blocks, bool orCanvas = true); // orCanvas : le canevas s'il n'y a rien à voir
// Le plan de travail le plus haut qui prend plus d'un dixième de la largeur et de la hauteur de bounds, et pas verrouillé ; les
// plans masqués ne comptent pas. -1 : aucun (PhotoCraft #27138)
int artboardTaking(const Document& doc, const Rect& bounds);
// Copie des calques blocks (chacun avec son contenu, dans doc) vers un autre document de zone target : le déplacement qui les
// centre si rien n'en tomberait sur elle, sinon nul. Un calque de remplissage ou de réglage a la place que lui donnent les
// masques qui le limitent (PhotoCraft #22431). origin : l'origine du plan de travail qui les reçoit, ajoutée au déplacement ;
// chosen : ce plan est désigné par son nom, l'arrondi va alors toujours vers le haut et la gauche.
// from : l'origine du plan de travail d'où viennent tous les calques (sharedArtboardOrigin) : ils y gardent leur place.
std::pair<int, int> copyOffset(const Document& doc, const std::vector<int>& blocks, Rect target, std::pair<int, int> origin = {0, 0}, bool chosen = false,
                               std::pair<int, int> from = {0, 0});
// L'origine du plan de travail qui contient tous les calques blocks, sinon 0,0 : des calques de plans différents, ou l'un
// hors des plans, gardent leur place dans la zone de travail (PhotoCraft #28104). Un plan n'est pas dans lui-même.
std::pair<int, int> sharedArtboardOrigin(const Document& doc, const std::vector<int>& blocks);
// Dupliquer le calque i dans le plan de travail board du même document (PhotoCraft #27140) : le déplacement de la copie, à
// sa place comptée depuis son propre plan (ou la zone de travail hors des plans), ou centrée quand elle tomberait toute
// hors du plan. Rien : elle sortirait des coordonnées possibles.
std::optional<std::pair<int, int>> boardCopyOffset(const Document& doc, int i, int board);
// Tout ce que porte le bloc i (pixels, masques) garde des coordonnées possibles après ce déplacement
bool canShift(const Document& doc, int i, int64_t dx, int64_t dy);

// Le document devient le rectangle r (qui peut dépasser du document : la zone de travail s'agrandit).
// deletePixels : ce qui sort du nouveau document est supprimé des calques, sinon gardé hors champ.
void cropDocument(Document& doc, Rect r, bool deletePixels);
// Un document où le calque i (avec son contenu) est seul, réduit à ses pixels ; un calque vide garde la zone de travail
Document layerAlone(const Document& doc, int i);
// Image › Taille de la zone de travail : les calques gardent leurs pixels hors de la nouvelle zone ; l'arrière-plan y est
// coupé quand elle est plus petite, sauf dans un document à plans de travail (PhotoCraft).
void resizeCanvas(Document& doc, Rect r);

// Le document et tous ses calques sont rééchantillonnés à la nouvelle taille. scaleStyles : « Mettre à l'échelle les
// styles », les tailles et distances des effets suivent aussi. noise : « Réduire le bruit », de 0 à 100, pour un agrandissement
// en PreserveDetails seulement.
void resizeDocument(Document& doc, int width, int height, Resample method, bool scaleStyles = true, int noise = 0);

// Le document réduit level fois de moitié, pour l'aperçu d'un réglage de sa pile : filtres, styles, masques, Clarté et Grain
// suivent, textes et objets dynamiques n'y sont que leurs pixels
Document reducedForPreview(const Document& doc, int level);

// Aperçu de Taille de l’image dans les coordonnées d’arrivée. La copie partage les tuiles
// originales. Comme Document::composite, écrit du RVBA prémultiplié, avec un pas en octets.
bool previewImageSize(Document doc, int width, int height, Resample method, Rect area, uint8_t* out, std::ptrdiff_t stride,
                      const std::atomic_bool* cancel = nullptr, bool scaleStyles = true, int noise = 0);

// Taille d'une image de width × height ajustée pour tenir dans boxW × boxH en gardant ses proportions
// (Fichier › Automatisation › Ajuster l'image, Processeur d'images ; règles de PhotoCraft). enlarge faux : une
// image déjà plus petite que la boîte garde sa taille.
std::pair<int, int> fitSize(int width, int height, int boxW, int boxH, bool enlarge);

// Rotation ou symétrie de tout le document.
void turnDocument(Document& doc, Turn turn);
// Rotation ou symétrie d'un calque autour du centre de son contenu.
// about : le cadre commun autour duquel tourner (plusieurs calques, ou le contenu d'un groupe, tournent ensemble
// comme dans Photoshop) ; sans lui, le cadre du contenu du calque
// preference : Interpolation de l'image, avec laquelle un objet dynamique est redessiné
void turnLayer(Layer& layer, Turn turn, const Rect* about = nullptr, std::optional<Resample> preference = {});
// Le cadre de transformation d'un calque : ses pixels, sinon le tracé d'un calque de forme, sinon le masque d'un calque
// de réglage (vide s'il n'y a rien). Son masque de fusion ne le coupe pas : la boîte contient aussi les pixels cachés
// (PhotoCraft #28490)
Rect layerFrame(const Layer& layer);
// bounds réduit à ce que montre le masque de fusion du calque, pour adapter un cadre à son contenu (PhotoCraft #12724,
// #28490). Seul compte un masque lié, actif et de densité pleine ; un objet dynamique
// garde sa zone. Un masque qui cache tout laisse bounds tel quel.
Rect shownThroughMask(const Layer& layer, Rect bounds);

// Les pixels qu'un calque de forme peint dans la zone de travail, fond et contour, sans sa densité ni son contour progressif.
// Vide pour un autre calque. sample : la profondeur du document, qui décide des pixels les plus faibles.
Rect shapeFrame(const Layer& layer, SampleType sample, Rect canvas);
// Le cadre par lequel un calque de forme à contour visible s'aimante : son tracé, sans le contour (PhotoCraft #28922).
// Rien pour un autre calque, un tracé inversé ou un tracé sans surface (un trait) : ils s'aimantent par ce qu'ils montrent.
std::optional<Rect> strokedPathFrame(const Layer& layer, SampleType sample, Rect canvas);

// Calque › Nouveau › Arrière-plan d'après un calque : le calque i (pas un groupe) descend en bas de la pile,
// son masque est appliqué, il passe en mode Normal et opaque, et sa transparence prend la couleur color.
// Refusé s'il y a déjà un arrière-plan.
bool makeBackground(Document& doc, int i, Rgba8 color);

// Rognage : rectangle du document qui reste quand on retire les bords uniformes.
enum class TrimBasis : uint8_t { Transparent, TopLeftColor, BottomRightColor };
struct TrimSides {
    bool top = true, bottom = true, left = true, right = true;
};
Rect trimBounds(const Document& doc, TrimBasis basis, TrimSides sides);

// Rectangle qui montre tout le contenu des calques (« Tout faire apparaître »).
Rect revealAllBounds(const Document& doc);

} // namespace img

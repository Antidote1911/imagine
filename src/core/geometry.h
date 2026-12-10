// Changements de géométrie : recadrage, taille de la zone de travail, taille de l'image (rééchantillonnage),
// rotations et symétries du document ou d'un calque, rognage.
#pragma once

#include "document.h"

namespace img {

enum class Resample : uint8_t { Nearest, Bilinear, Bicubic };
enum class Turn : uint8_t { Rotate180, Rotate90Cw, Rotate90Ccw, FlipHorizontal, FlipVertical };

// Rectangle exact des pixels non transparents du calque, dans le document (vide si le calque est vide).
Rect contentBounds(const Layer& layer);

// Le document devient le rectangle r (qui peut dépasser du document : la zone de travail s'agrandit).
// deletePixels : ce qui sort du nouveau document est supprimé des calques, sinon gardé hors champ.
void cropDocument(Document& doc, Rect r, bool deletePixels);

// Le document et tous ses calques sont rééchantillonnés à la nouvelle taille.
void resizeDocument(Document& doc, int width, int height, Resample method);

// Rotation ou symétrie de tout le document.
void turnDocument(Document& doc, Turn turn);
// Rotation ou symétrie d'un calque autour du centre de son contenu.
void turnLayer(Layer& layer, Turn turn);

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

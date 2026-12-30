// Transformation affine d'un calque ou d'une sélection (échelle, rotation, inclinaison, déplacement) :
// base de la transformation manuelle.
#pragma once

#include "geometry.h"
#include "mask.h"

#include <array>
#include <functional>
#include <utility>

namespace img {

// x' = a x + c y + tx ; y' = b x + d y + ty (mêmes rôles que QTransform : m11, m12, m21, m22, dx, dy).
struct Affine {
    double a = 1, b = 0, c = 0, d = 1, tx = 0, ty = 0;

    PointF map(double x, double y) const
    {
        return {static_cast<float>(a * x + c * y + tx), static_cast<float>(b * x + d * y + ty)};
    }
    double determinant() const { return a * d - b * c; }
    bool invertible() const;
    Affine inverted() const;
    bool isIdentity() const;
    // (this * o)(p) = this(o(p)) : o d'abord, puis this.
    Affine operator*(const Affine& o) const;

    static Affine translation(double dx, double dy) { return {1, 0, 0, 1, dx, dy}; }
};

// Rectangle entier qui contient l'image du rectangle r.
Rect mappedBounds(Rect r, const Affine& m);

// Image du contenu du calque par m, rééchantillonnée ; le calque garde ses propriétés (nom, mode…) mais pas
// son masque, qui se transforme avec transformMask().
// Le pixel (i, j) du document est l'image du carré [i, i + 1] × [j, j + 1] : m agit sur ces coordonnées.
// canvas : la zone de travail d'où vient le calque (contenu d'un objet dynamique) ; un bord opaque qui la touche reste
// opaque une fois réduit.
Layer transformedLayer(const Layer& source, const Affine& m, Resample method, const Rect& canvas = {});
// Transformation manuelle : le filtre qui sert à ces pixels. En RVB 32 bits, les filtres bicubiques donnent le bilinéaire.
Resample freeTransformMethod(const TileBuffer& pixels, Resample method);
// Document RVB 32 bits dont le calque actif porte des pixels : le menu Interpolation de la Transformation manuelle grise
// Bicubique, Bicubique plus lisse et Bicubique plus net. Texte, forme et objet dynamique gardent toutes les entrées
// (PhotoCraft #17881, #15898).
bool limitsTransformMethods(const Document& doc);
// La méthode que la Transformation manuelle montre et applique dans ce document pour le choix method : Bilinéaire à la
// place d'une méthode grisée, sans que le choix soit remplacé.
Resample offeredTransformMethod(const Document& doc, Resample method);
// Les masques transformés avec les calques : en RVB 32 bits, toute méthode autre qu'Au plus proche donne le bilinéaire.
Resample freeTransformMaskMethod(const Document& doc, Resample method);
// La méthode sans ses variantes : Au plus proche, Bilinéaire, et Bicubique pour toutes les autres (PhotoCraft
// Interp::without_variants). C'est ce que garde un objet dynamique, et ce que suit la rotation de l'image.
Resample withoutVariants(Resample method);
// La préférence Interpolation de l'image, telle qu'un objet dynamique s'en souvient : ses variantes du bicubique comprises
Resample drawnWith(Resample preference);
// La même chose pour une sélection, dans un document de width × height.
Mask transformedMask(const Mask& mask, const Affine& m, Resample method, int width, int height);
// Image › Rotation de l'image › Paramétrée : tout le document tourne de degrees (sens horaire) autour de son
// centre, et la zone de travail s'agrandit pour contenir l'image entière.
// flush : l'image part du coin de sa boîte non arrondie, et le pixel de l'arrondi va à droite et en bas (PhotoCraft #14471)
void rotateDocument(Document& doc, double degrees, Resample method, bool flush = false);
// Transforme un masque de fusion (même convention que transformedLayer).
void transformMask(LayerMask& mask, const Affine& m, Resample method, const Rect& canvas = {});
// Seule la partie sélectionnée du masque se transforme ; le reste reste en place, et la place quittée prend la valeur
// du masque hors de ses tuiles (règle de PhotoCraft)
void transformMaskPart(LayerMask& mask, const Mask& selection, const Affine& m, Resample method);
// La même chose par une application de calque quelconque. Tout ce que la sélection couvre part, les valeurs par défaut
// comprises : une partie blanche posée sur du noir le recouvre (PhotoCraft split_gray_selected). Sans sélection, tout.
void moveMaskPart(LayerMask& mask, const Mask& selection, const std::function<Layer(const Layer&)>& map);
// Le masque d'écart (maskAsLayer) de la partie sélectionnée seulement
Layer maskPartAsLayer(const LayerMask& mask, const Mask& selection);
// Le masque vectoriel lié suit la transformation du calque
void transformVectorMask(Layer& layer, const Affine& m);
// Le texte d'un calque de texte suit aussi (sa matrice ; l'interface le redessine)
void transformText(Layer& layer, const Affine& m);
// Image d'un calque par une application quelconque : le pixel (i, j) de la zone dst prend l'échantillon de la
// source au point inverse(i + 0,5, j + 0,5) (coordonnées du document). Le masque n'est pas transformé.
Layer warpedLayer(const Layer& source, Rect dst, const std::function<std::pair<double, double>(double, double)>& inverse, Resample method);
// Image d'un calque par une application en avant f (point source → point du document), définie sur la boîte
// (x0, y0, x1, y1) des pixels source et un peu au-delà : la boîte, agrandie d'un pixel pour le bord adouci, est
// découpée en triangles d'environ cell pixels à l'arrivée ; chaque triangle est rempli en échantillonnant la
// source (interpolation affine des coordonnées dans le triangle). Les plis se recouvrent dans l'ordre des rangées.
// hard : contour net. Seuls les pixels dont le centre tombe dans la boîte sont remplis, et aucun ne lit au-delà d'elle ;
// l'intérieur ne change pas (PhotoCraft Outline::Hard).
Layer forwardWarpedLayer(const Layer& source, std::array<double, 4> box, const std::function<std::pair<double, double>(double, double)>& f,
                         Resample method, double cell = 4, bool hard = false);
// La boîte (x0, y0, x1, y1) où forwardWarpedLayer pose ce contenu, sans le calculer ; x1 < x0 : rien
std::array<double, 4> forwardWarpReach(const Rect& content, std::array<double, 4> box, const std::function<std::pair<double, double>(double, double)>& f, double cell = 4);
// Image d'un calque par un maillage de triangles : chaque sommet va de (x, y) source à (x, y) d'arrivée
// (verts : sx, sy, dx, dy, coordonnées du document) ; les triangles sont remplis dans l'ordre donné, les suivants
// par-dessus, en échantillonnant la source. Hors des triangles, rien.
Layer meshWarpedLayer(const Layer& source, const std::vector<std::array<double, 4>>& verts, const std::vector<std::array<int, 3>>& tris,
                      Resample method);
// Fusionne source sur dest en mode Normal (alpha prémultiplié), à leurs positions dans le document.
void compositeOver(Plane& dest, const Plane& source);

} // namespace img

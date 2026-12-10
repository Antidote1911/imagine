// Transformation affine d'un calque ou d'une sélection (échelle, rotation, inclinaison, déplacement) :
// base de la transformation manuelle.
#pragma once

#include "geometry.h"
#include "mask.h"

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
Layer transformedLayer(const Layer& source, const Affine& m, Resample method);
// La même chose pour une sélection, dans un document de width × height.
Mask transformedMask(const Mask& mask, const Affine& m, Resample method, int width, int height);
// Image › Rotation de l'image › Paramétrée : tout le document tourne de degrees (sens horaire) autour de son
// centre, et la zone de travail s'agrandit pour contenir l'image entière.
void rotateDocument(Document& doc, double degrees, Resample method);
// Transforme un masque de fusion (même convention que transformedLayer).
void transformMask(LayerMask& mask, const Affine& m, Resample method);
// Fusionne source sur dest en mode Normal (alpha prémultiplié), à leurs positions dans le document.
void compositeOver(Layer& dest, const Layer& source);

} // namespace img

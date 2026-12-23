// Correction de perspective par recadrage (règles de PhotoCraft, crates/algo/src/transform.rs et
// crates/engine-core/src/cmd/perspective_crop_cmds.rs) : quatre coins (haut gauche, haut droit, bas droit, bas
// gauche) marquent un rectangle vu en perspective ; tout le document passe par l'homographie qui envoie ce
// quadrilatère sur un rectangle droit, qui devient la zone de travail. Ce qui sort du quadrilatère est supprimé.
#pragma once

#include "geometry.h"

#include <array>
#include <optional>
#include <utility>

namespace img {

using Quad = std::array<std::array<double, 2>, 4>;

struct Homography {
    std::array<double, 9> m{1, 0, 0, 0, 1, 0, 0, 0, 1};
    std::pair<double, double> apply(double x, double y) const
    {
        const double w = m[6] * x + m[7] * y + m[8];
        return {(m[0] * x + m[1] * y + m[2]) / w, (m[3] * x + m[4] * y + m[5]) / w};
    }
    Homography operator*(const Homography& o) const;
    std::optional<Homography> inverted() const;
    // Rectangle (x0, y0, x1, y1) → quadrilatère, coin pour coin
    static std::optional<Homography> rectToQuad(std::array<double, 4> r, const Quad& q);
};

// Quadrilatère convexe tourné dans le sens horaire à l'écran, d'au moins 1 px² et sans angle plat
bool convexQuad(const Quad& q);
// Convexe dans un sens ou dans l'autre (tourné dans le sens antihoraire, il recadre en miroir)
bool convexQuadAnyWinding(const Quad& q);
// Taille libre du résultat : le rectangle que le quadrilatère montre en perspective (centre optique au centre de
// l'image), ou ses plus longs côtés quand la perspective ne se laisse pas retrouver
std::pair<double, double> quadFreeSize(const Quad& q, std::array<double, 2> center);

// Edition › Transformation › Torsion et Perspective : image du contenu du calque, d'une sélection (document de
// width × height) ou d'un masque de fusion par l'homographie forward (coordonnées du document)
Layer projectedLayer(const Layer& source, const Homography& forward, Resample method);
Mask projectedMask(const Mask& mask, const Homography& forward, Resample method, int width, int height);
void projectMask(LayerMask& mask, const Homography& forward, Resample method);

// Applique la correction : le document devient width × height. Refusé (false) pour un quadrilatère invalide.
// method vide ou Bicubique automatique : Bicubique plus lisse si l'image grandit, sinon plus net. Les deux variantes ne servent
// qu'à un cadre droit d'un document 8 bits ; ailleurs, et pour le document entier à sa taille, c'est le Bicubique (PhotoCraft).
bool perspectiveCrop(Document& doc, const Quad& q, int width, int height, std::optional<Resample> method = {});

} // namespace img

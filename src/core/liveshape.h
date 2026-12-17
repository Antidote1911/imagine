// Formes dynamiques (« live shapes » de Photoshop et de PhotoCraft, crates/doc/src/vector.rs LiveShape et
// crates/engine-core/src/cmd/vector_cmds/shape.rs) : les paramètres d'où vient le tracé d'un calque de forme, gardés
// pour le modifier ensuite (panneau Propriétés, barre des tâches). Rectangle aux rayons par coin et ellipse.
//
// La forme dynamique vaut tant que le tracé est celui qu'elle a donné (ou sa transformation suivie par
// mapVectorMask) : toute autre retouche du tracé (outils de tracé, combinaison, déformation) en fait un tracé ordinaire.
#pragma once

#include "path.h"

#include <array>
#include <functional>
#include <optional>

namespace img {

struct LiveShape {
    enum class Kind : uint8_t { Rect, Ellipse };
    Kind kind = Kind::Rect;
    std::array<double, 4> rect{};  // x, y, largeur, hauteur (positives)
    std::array<double, 4> radii{}; // rectangle : haut gauche, haut droit, bas droit, bas gauche
    bool operator==(const LiveShape&) const = default;
};

// Le tracé de la forme
Path livePath(const LiveShape& s);
// Rectangle (x, y, l, h, l ou h négatifs : vers la gauche ou le haut) rangé en taille positive
LiveShape liveRect(double x, double y, double w, double h, std::array<double, 4> radii);
LiveShape liveEllipse(double x, double y, double w, double h);
// La forme dynamique de l'outil Rectangle (rayons radii) ou Ellipse qui a donné path : nullopt si path n'est pas
// exactement (à tol près) celui qu'elle donne
std::optional<LiveShape> liveFromPath(LiveShape::Kind kind, const Path& path, std::array<double, 4> radii = {}, double tol = 1e-9);
// Par une transformation affine (a, b, c, d, tx, ty : x' = a·x + c·y + tx, y' = b·x + d·y + ty), règle de PhotoCraft
// (transform_shape) : translation et échelle positive sur les axes gardent la forme (rayons multipliés par la plus
// petite échelle) ; symétries et quarts de tour gardent l'ellipse et le rectangle aux rayons égaux ; le reste non
std::optional<LiveShape> transformLive(const LiveShape& s, const std::array<double, 6>& m);

} // namespace img

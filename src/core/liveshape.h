// Formes dynamiques (« live shapes » de Photoshop et de PhotoCraft, crates/doc/src/vector.rs LiveShape et
// crates/engine-core/src/cmd/vector_cmds/shape.rs) : les paramètres d'où vient le tracé d'un calque de forme, gardés
// pour le modifier ensuite (panneau Propriétés, barre des tâches). Rectangle aux rayons par coin, ellipse, triangle,
// polygone ou étoile, trait avec ou sans pointes de flèche.
//
// La forme dynamique vaut tant que le tracé est celui qu'elle a donné (ou sa transformation suivie par
// mapVectorMask) : toute autre retouche du tracé (outils de tracé, combinaison, déformation) en fait un tracé ordinaire.
#pragma once

#include "path.h"

#include <array>
#include <functional>
#include <optional>
#include <vector>

namespace img {

struct LiveShape {
    // Valeurs gardées dans le format natif (genre + 1)
    enum class Kind : uint8_t { Rect, Ellipse, Triangle, Polygon, Line };
    Kind kind = Kind::Rect;
    std::array<double, 4> rect{};  // x, y, largeur, hauteur (positives) ; pas pour le Trait
    std::array<double, 4> radii{}; // rectangle : haut gauche, haut droit, bas droit, bas gauche
    // Triangle et polygone : rayon de chaque sommet (étoile : de ses pointes)
    double cornerRadius = 0;
    // Polygone ou étoile : côtés (ou branches), rapport du rayon intérieur au rayon extérieur (1 : polygone) ;
    // fillsBox : étiré pour remplir le cadre (outil Polygone), sinon inscrit dans son ellipse (Étoile, outil Image)
    int sides = 5;
    double starRatio = 1;
    bool fillsBox = true;
    // Trait : extrémités, épaisseur, pointes de flèche (largeur et longueur en pixels, concavité en %)
    std::array<double, 2> from{}, to{};
    double weight = 1;
    bool arrowStart = false, arrowEnd = false;
    double arrowWidth = 0, arrowLength = 0, arrowConcavity = 0;
    bool arrows() const { return kind == Kind::Line && (arrowStart || arrowEnd); }
    bool operator==(const LiveShape&) const = default;
};

// Le tracé de la forme
Path livePath(const LiveShape& s);
// (x, y) dans un rectangle ou une ellipse, bord compris : les coins arrondis n'en sont pas. false pour les autres genres
bool liveShapeHolds(const LiveShape& s, double x, double y);
// Rectangle (x, y, l, h, l ou h négatifs : vers la gauche ou le haut) rangé en taille positive
LiveShape liveRect(double x, double y, double w, double h, std::array<double, 4> radii);
LiveShape liveEllipse(double x, double y, double w, double h);
// La forme dynamique de l'outil Rectangle (rayons radii) ou Ellipse qui a donné path : nullopt si path n'est pas
// exactement (à tol près) celui qu'elle donne
std::optional<LiveShape> liveFromPath(LiveShape::Kind kind, const Path& path, std::array<double, 4> radii = {}, double tol = 1e-9);
// s si son tracé est path (à tol près), sinon nullopt
std::optional<LiveShape> liveIfMatches(const LiveShape& s, const Path& path, double tol = 1e-6);
// Les autres genres d'après les paramètres de leurs outils (cadre x, y, l, h tel que tracé)
LiveShape liveTriangle(double x, double y, double w, double h, double cornerRadius);
LiveShape livePolygon(double x, double y, double w, double h, int sides, double starRatio, double cornerRadius, bool fillsBox);
LiveShape liveLine(std::array<double, 2> from, std::array<double, 2> to, double weight, bool arrowStart = false, bool arrowEnd = false,
                   double arrowWidth = 0, double arrowLength = 0, double arrowConcavity = 0);
// Par une transformation affine (a, b, c, d, tx, ty : x' = a·x + c·y + tx, y' = b·x + d·y + ty), règle de PhotoCraft
// (transform_shape) : translation et échelle positive sur les axes gardent la forme (rayons multipliés par la plus
// petite échelle, épaisseur d'un trait par l'échelle perpendiculaire) ; symétries et quarts de tour gardent l'ellipse,
// le rectangle aux rayons égaux et le trait ; une rotation quelconque garde le trait (axes restés perpendiculaires) ; le reste non
std::optional<LiveShape> transformLive(const LiveShape& s, const std::array<double, 6>& m);

// Trait dans son propre repère tourné (PhotoCraft line_frame_size, #13250) : longueur (L) et épaisseur (H : le poids,
// ou la largeur des pointes si elles sont plus larges) ; rien pour une autre forme ou un trait de longueur nulle
std::optional<std::pair<double, double>> lineFrameSize(const LiveShape& s);
// La transformation qui met le trait à la longueur length et à l'épaisseur thickness (line_frame_scale) : le long du
// trait depuis son départ (l'angle est gardé), en travers depuis le bord de son cadre du côté opposé à la normale
// (-u.y, u.x). Rien pour une taille qui n'est pas finie et positive, ni sous lineFrameMinSize
std::optional<std::array<double, 6>> lineFrameScale(const LiveShape& s, double length, double thickness);
// Plus petites L et H qui gardent le trait dynamique (PhotoCraft line_frame_min_size, #23414) : avec une pointe, 1 px de
// long et des pointes de 0,1 px ; zéro sans pointe
std::optional<std::pair<double, double>> lineFrameMinSize(const LiveShape& s);
// Le trait dont une extrémité (to, sinon from) est tirée vers at : il s'allonge ou se raccourcit seulement, le long de son
// axe, l'autre extrémité en place (centred : le milieu en place). L'épaisseur et la largeur des pointes restent, leur longueur
// suit celle du trait. Rien si l'extrémité ne bouge pas (PhotoCraft #33235)
std::optional<LiveShape> lineEndDragged(const LiveShape& s, bool end, std::array<double, 2> at, bool centred);
// Les poignées de côté d'un trait : le milieu de son bord gauche et de son bord droit, vus de son départ vers son arrivée,
// largeur des pointes comprise. Rien sans épaisseur
std::optional<std::array<std::array<double, 2>, 2>> lineSides(const LiveShape& s);
// Le trait dont un côté (le droit, sinon le gauche) est tiré vers at : seules son épaisseur et la largeur de ses pointes
// changent, l'autre côté en place (centred : l'axe en place), 0,1 px au moins. turned : tiré au-delà du côté en place, le trait
// est retourné. Rien si le côté ne bouge pas (PhotoCraft #33981)
struct SideDrag {
    LiveShape line;
    double factor = 1; // de l'épaisseur
    bool turned = false;
};
std::optional<SideDrag> lineSideDragged(const LiveShape& s, bool right, std::array<double, 2> at, bool centred);
// L'application affine qui mène le trait from à to, le même tiré par une extrémité ou un côté : ses masques liés la suivent
std::optional<std::array<double, 6>> lineResizeMap(const LiveShape& from, const LiveShape& to, bool turned);
// Angle du trait en degrés, de son départ à son arrivée, positif dans le sens des aiguilles d'une montre à l'écran
// (comme l'angle de la transformation manuelle)
double lineAngle(const LiveShape& s);

// Pastilles de rayon sur l'image (PhotoCraft shape_controls::corner_target, craft corner::geometry) : un sommet entre ses
// deux voisins, et son rayon
struct ShapeCorner {
    PathPoint vertex, prev, next;
    double radius = 0;
    // Déplacement du centre de l'arc par unité de rayon : bissectrice / sin(demi-angle) ; nul pour un sommet plat
    PathPoint step() const;
    // Le plus grand rayon du sommet : les arcs voisins ne se recouvrent jamais
    double maxRadius() const;
};
struct ShapeCorners {
    std::vector<ShapeCorner> corners; // rectangle : 4, étoile : ses pointes, triangle : 3, polygone : le premier sommet seul (#13314)
    bool individual = false;          // chaque sommet a son rayon (rectangle)
};
std::optional<ShapeCorners> shapeCorners(const LiveShape& s);
// Rayon commun au plus égal au maximum du sommet le plus serré, y compris ceux sans pastille
double sharedCornerRadius(const LiveShape& s, double radius);

} // namespace img

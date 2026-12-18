// Filtre › Grand-angle adaptatif… (portage de PhotoCraft, crates/algo/src/wideangle.rs) : redresse les lignes qu'un
// objectif grand-angle ou fisheye courbe.
//
// Chaque contrainte est donnée par ses deux extrémités ; le modèle d'objectif (fisheye équidistant r = f·θ, perspective
// rectiligne r = f·tan θ, ou sphère équirectangulaire 2:1) en fait des rayons, et la ligne de la scène entre eux est le
// grand cercle qui passe par les deux, rééchantillonné dans l'image : la courbe que l'on voit. Une déformation par
// maillage qui préserve le contenu rend ensuite chaque courbe droite (horizontale ou verticale si demandé) en gardant
// chaque triangle aussi semblable que possible à sa forme d'origine (Igarashi et al., As-Rigid-As-Possible, 2005 ;
// Carroll et al., Optimizing Content-Preserving Projections for Wide-Angle Images, 2009).
#pragma once

#include "geometry.h"
#include "types.h"

#include <array>
#include <optional>
#include <vector>

namespace img {

struct Layer;

enum class WideModel : uint8_t { Auto, Fisheye, Perspective, FullSpherical };
enum class WideOrientation : uint8_t { Free, Horizontal, Vertical };

struct WideConstraint {
    std::array<double, 2> a{}, b{}; // pixels du document
    WideOrientation orientation = WideOrientation::Free;
    bool operator==(const WideConstraint&) const = default;
};
// Un tracé de a à b : Maj le rend horizontal ou vertical selon le plus grand des deux écarts (horizontal à égalité)
WideConstraint wideConstraintFromDrag(std::array<double, 2> a, std::array<double, 2> b, bool shift);

struct WideAngle {
    WideModel model = WideModel::Auto;
    double focalLength = 0; // 0 à 200 mm (cadre 24 × 36 après le facteur de recadrage) ; 0 : d'après le fichier
    double cropFactor = 1;  // 0,1 à 10
    double scale = 100;     // 50 à 150 %
    std::vector<WideConstraint> constraints;
    bool operator==(const WideAngle&) const = default;
};

// Le modèle d'objectif sur un cadre
struct WideCamera {
    WideModel model = WideModel::Perspective;
    double f = 1; // focale en pixels
    std::array<double, 2> c{}, size{};
    // Auto et la focale résolus : focal_mm × recadrage sur un grand côté de 36 mm ; 0 : un fisheye de 12 mm ou une
    // perspective de 24 mm
    WideCamera(const WideAngle& p, Rect frame);
    std::array<double, 3> ray(double x, double y) const;
    std::optional<std::array<double, 2>> pixel(std::array<double, 3> d) const;
    // n + 1 points de l'image le long de la ligne de la scène de a à b
    std::vector<std::array<double, 2>> arc(std::array<double, 2> a, std::array<double, 2> b, int n) const;
};

struct WideMesh {
    int nx = 0, ny = 0;
    std::vector<std::array<double, 4>> verts; // (sx, sy, dx, dy) par sommet, (nx + 1) × (ny + 1) en rangées
    std::vector<std::vector<std::array<double, 2>>> curves; // la courbe de chaque contrainte dans la source
    double residual = 0; // plus grand écart à la droite des courbes après la déformation (px)
    std::vector<std::array<int, 3>> triangles() const;
    std::array<double, 2> map(Rect frame, std::array<double, 2> p) const; // où va un point source
};

// Complète la focale et le recadrage d'après l'EXIF (focal : focale réelle, focal35 : équivalent 24 × 36) quand la
// focale vaut 0 ; borne l'échelle et le recadrage
WideAngle wideAngleWithCamera(WideAngle p, double focal, double focal35);
WideMesh solveWideAngle(const WideAngle& p, Rect frame, double cells = 48);
// Le calque déformé sur le cadre ; hors de l'image déformée, transparent
Layer wideAngleLayer(const Layer& source, Rect frame, const WideAngle& p, Resample method);
// La même déformation sur une image RVBA flottante non prémultipliée de w × h (le cadre), en bicubique ; unbounded :
// valeurs sans borne (32 bits)
void wideAngleStraight(std::vector<float>& px, int w, int h, const WideAngle& p, bool unbounded = false);
void wideAngleStraight(std::vector<float>& px, int w, int h, const WideMesh& mesh, bool unbounded = false);

} // namespace img

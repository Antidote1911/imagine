// Edition › Transformation › Déformation (portage de PhotoCraft, crates/geom/src/warp.rs et
// crates/engine-core/src/cmd/warp_cmds.rs) : une grille de carreaux de Bézier bicubiques (déformation
// personnalisée, fractionnable exactement par de Casteljau) ou l'un des quinze styles de Photoshop, chacun un seul
// carreau mesuré sur ses rendus, ou le Cylindre (sept valeurs dont PhotoCraft tire une grille de 4 × 1 carreaux,
// mesurée sur les rendus de Photoshop). Les pixels sont posés en avant : la boîte source est découpée en triangles dont
// les sommets passent par la déformation, puis chaque triangle est rempli par échantillonnage.
#pragma once

#include "geometry.h"

#include <array>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace img {

class Mask;
struct Layer;
struct LayerMask;

using P2 = std::array<double, 2>;
using Box = std::array<double, 4>; // x0, y0, x1, y1

struct BezierMesh {
    std::vector<double> us, vs; // bornes des carreaux en coordonnées normalisées (0 … 1)
    std::vector<P2> points;     // (3·colonnes + 1) × (3·rangées + 1) points de contrôle, ligne par ligne
    bool operator==(const BezierMesh&) const = default;

    static BezierMesh identity(Box bounds, size_t cols, size_t rows);
    static BezierMesh fit(const std::function<P2(double, double)>& f, std::vector<double> us, std::vector<double> vs);
    // Cette grille, ses points déplacés pour envoyer la position normalisée de chaque échantillon sur sa cible, aux moindres
    // carrés ; un point que les échantillons ne tiennent pas reste où il est. Rien si aucune grille finie n'en sort
    std::optional<BezierMesh> fittedTo(const std::vector<std::pair<P2, P2>>& samples) const;
    size_t nx() const { return 3 * (us.size() - 1) + 1; }
    size_t ny() const { return 3 * (vs.size() - 1) + 1; }
    bool valid() const;
    P2 eval(double s, double t) const;
    bool splitU(double s);
    bool splitV(double t);
    bool removeSplitU(size_t k);
    bool removeSplitV(size_t k);
    std::pair<double, double> paramAt(P2 p) const;
    // Glisser dans un carreau (base : la grille au début du geste) et glisser un point de contrôle
    void pull(const std::vector<P2>& base, double s, double t, P2 d);
    // Une poignée d'un point de fractionnement fait tourner du même angle celle d'en face et, dans la grille, les deux de
    // la ligne qui la croise, longueurs gardées ; à un point d'angle (corner), les autres restent (PhotoCraft #28381, #28872)
    void dragPoint(const std::vector<P2>& base, size_t index, P2 d, bool corner = false);
    // Ancre d'une ligne de fractionnement, dans la grille ou sur son bord ; les quatre coins n'en sont pas
    bool isSplitPoint(size_t index) const;
    // Le point de fractionnement de cette poignée et la poignée d'en face, quand une ligne passe par lui
    std::optional<std::pair<size_t, size_t>> handlePair(size_t index) const;
    void alignHandles(size_t index); // les paires de poignées de ce point sur une droite qui passe par lui
    // Glisser plusieurs ancres choisies : chacune bouge comme seule depuis la même grille, les déplacements s'ajoutent
    void dragPoints(const std::vector<P2>& base, const std::vector<size_t>& anchors, size_t index, P2 d);
    Box controlBounds() const;

private:
    void transpose();
    void shiftHandle(size_t index, P2 d); // avec ses deux voisins en travers de sa ligne
    void smoothLines(size_t i0, size_t i1, size_t j0, size_t j1);
};

// Styles du menu Déformation de la barre d'options, dans l'ordre de Photoshop. Cylindre (warpCylinder) vient après
// les quinze styles : il n'a pas d'inflexion mais sept valeurs, et Déformer le texte ne l'a pas
enum class WarpStyle : uint8_t { None, Custom, Arc, ArcLower, ArcUpper, Arch, Bulge, ShellLower, ShellUpper, Flag, Wave, Fish, Rise, Fisheye, Inflate, Squeeze, Twist, Cylinder };

// Cylindre (PhotoCraft, crates/geom/src/warp.rs, mesuré sur Photoshop 2026, #4112) : à partir des sept valeurs
// warpValues [gauche, bas, droite, haut, profondeur haute, profondeur basse, enroulement], une grille de 4 × 1
// carreaux (us = 0, uL, 0,5, 1 − uL, 1 : dos, face gauche, face droite, dos). Rien si les valeurs ne disent pas un
// cylindre (pas sept, pas finies, silhouette droite pas à droite de la gauche)
std::optional<BezierMesh> cylinderMesh(const std::vector<double>& v);
// [uL, kx, ky, my] pour l'enroulement g (0 … 1) : interpolation linéaire des 41 rangées mesurées
std::array<double, 4> cylinderShape(double g);
// Les sept valeurs relues sur la grille d'un cylindre (fichier natif, qui ne garde que la grille)
std::optional<std::vector<double>> cylinderValuesOf(const BezierMesh& m);

// Poignées du Cylindre (craft-libs, imaging/src/ui/warp/cylinder.rs), dans l'ordre du clavier, puis la surface
enum class CylinderHandle : uint8_t { TopRight, BottomLeft, Bend, Bottom, Wrap, Surface };

struct CylinderValues {
    double left = 0, bottom = 0, right = 0, top = 0, topDepth = 0, bottomDepth = 0, wrap = 0;
    bool operator==(const CylinderValues&) const = default;

    // Le cylindre de départ du menu sur la boîte : coins sur la boîte, arcs d'une demi-largeur de profondeur, poignée
    // d'enroulement à 10 % de sa course (enroulement 0,9)
    static CylinderValues forBox(Box b);
    static CylinderValues fromValues(const std::vector<double>& v);
    std::vector<double> values() const;
    // Les cinq poignées (ordre de CylinderHandle)
    std::array<P2, 5> handlePoints() const;
    // Les valeurs après un glisser de la poignée de by depuis l'appui (règles de PhotoCraft)
    CylinderValues moved(CylinderHandle handle, P2 by) const;
};

struct Warp {
    WarpStyle style = WarpStyle::Custom;
    double bend = 0, hDistort = 0, vDistort = 0; // pourcentages, -100 … 100 (styles)
    bool vertical = false;
    Box bounds{0, 0, 1, 1};
    std::optional<BezierMesh> mesh; // déformation personnalisée, grille du cylindre
    std::vector<double> values;     // les sept valeurs du cylindre ; vide pour les autres styles
    P2 moved{0, 0};                 // un style déplacé tout entier garde sa forme et sa courbure (PhotoCraft #27831) ; nul pour une grille
    std::vector<P2> corners;        // points de fractionnement d'angle, par leurs nœuds (u, v) ; les autres sont lisses (PhotoCraft #28381)
    bool operator==(const Warp&) const = default;

    // Garde parmi kept ceux qui sont encore des points de fractionnement de la grille
    void keepCorners(const std::vector<P2>& kept);
    bool isCorner(size_t index) const;
    // Convertir le point d'ancrage : lisse à angle ne bouge rien, angle à lisse réaligne les poignées ; faux pour tout autre point
    bool convertAnchor(size_t index);
    // Glisser les points choisis (ou le seul index) depuis base, aux règles de leurs points lisses ou d'angle
    void dragPoint(const std::vector<P2>& base, size_t index, P2 d);
    std::pair<double, double> map(double x, double y) const;
    // Le point de la boîte que map() pose au plus près de (x, y) : l'inverse là où la déformation dessine, sinon le point
    // atteint le plus proche. Rien pour un point ou une boîte sans valeur finie
    std::optional<std::pair<double, double>> unmap(double x, double y) const;
    bool isIdentity() const;
    // La déformation en grille (un style devient son carreau, fractionné en cols × rangées)
    BezierMesh toMesh(size_t cols = 1, size_t rows = 1) const;
    Warp settled() const;            // à appliquer : un style déplacé devient la grille de sa forme, seule à dire sa place
    void moveBy(double dx, double dy); // toute la déformation, son style gardé
    // Poignée d'inflexion d'un style (image du point de la boîte), et l'inflexion qui l'amène au plus près de target
    std::optional<P2> bendHandle() const;
    double bendForHandle(P2 target) const;
    // Remplace la géométrie seule. Un cylindre conserve les réglages génériques du PSD sans les appliquer.
    bool setCylinder(std::vector<double> parameters, Box box);
    // Un cylindre sur la boîte, de ses sept valeurs ; rien si elles ne disent pas un cylindre
    static std::optional<Warp> cylinder(const std::vector<double>& values, Box bounds);
    // Le cylindre du menu sur la boîte ; rien pour une boîte trop mince
    static std::optional<Warp> cylinderFor(Box bounds);
};

// La même déformation, au bruit des flottants près : des flèches opposées ramènent la grille où elle était
bool sameWarp(const Warp& a, const Warp& b);

// Fractionnements (règles de PhotoCraft) : au point at du document, ou au milieu ; rend la déformation devenue
// personnalisée, ou rien s'il n'y a rien à fractionner ou à retirer là.
// picked (Remove, grille personnalisée) : l'indice dans mesh->points de l'ancre choisie, qui désigne la ligne à retirer
// par ses nœuds ; à un croisement, ses deux lignes (PhotoCraft #27818). Une poignée ne désigne rien : at décide.
enum class WarpSplit : uint8_t { Horizontal, Vertical, Crosswise, Remove };
std::optional<Warp> splitWarp(const Warp& w, std::optional<P2> at, WarpSplit how, std::optional<size_t> picked = {});

// Grille n × n (Grille 3 × 3 à 5 × 5 de la barre d'options) : la surface du moment, réajustée (PhotoCraft)
Warp resizeWarp(const Warp& w, size_t n);
// Grille Personnalisée… : colonnes × rangées régulières (1 … 50, boîte Taille de grille personnalisée)
Warp resizeWarp(const Warp& w, size_t columns, size_t rows);

// Pixels du calque (sa boîte bounds) passés par la déformation ; masque de sélection et masque de fusion
// hard : contour net, sans pixel à moitié transparent (Préférences › Général › Interpolation de l'image sur Au plus proche,
// PhotoCraft #17578) ; sans effet hors du RVB 8 et 16 bits
Layer warpedLayerMesh(const Layer& source, const Warp& w, Resample method, bool hard = false);
Mask warpedMask(const Mask& mask, const Warp& w, Resample method, int width, int height);
void warpLayerMask(LayerMask& mask, const Warp& w, Resample method);

} // namespace img

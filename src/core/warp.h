// Edition › Transformation › Déformation (portage de PhotoCraft, crates/geom/src/warp.rs et
// crates/engine-core/src/cmd/warp_cmds.rs) : une grille de carreaux de Bézier bicubiques (déformation
// personnalisée, fractionnable exactement par de Casteljau) ou l'un des quinze styles de Photoshop, chacun un seul
// carreau mesuré sur ses rendus. Les pixels sont posés en avant : la boîte source est découpée en triangles dont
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
    void dragPoint(const std::vector<P2>& base, size_t index, P2 d);
    Box controlBounds() const;

private:
    void transpose();
    void smoothLines(size_t i0, size_t i1, size_t j0, size_t j1);
};

// Styles du menu Déformation de la barre d'options, dans l'ordre de Photoshop
enum class WarpStyle : uint8_t { None, Custom, Arc, ArcLower, ArcUpper, Arch, Bulge, ShellLower, ShellUpper, Flag, Wave, Fish, Rise, Fisheye, Inflate, Squeeze, Twist };

struct Warp {
    WarpStyle style = WarpStyle::Custom;
    double bend = 0, hDistort = 0, vDistort = 0; // pourcentages, -100 … 100 (styles)
    bool vertical = false;
    Box bounds{0, 0, 1, 1};
    std::optional<BezierMesh> mesh; // déformation personnalisée
    bool operator==(const Warp&) const = default;

    std::pair<double, double> map(double x, double y) const;
    bool isIdentity() const;
    // La déformation en grille (un style devient son carreau, fractionné en cols × rangées)
    BezierMesh toMesh(size_t cols = 1, size_t rows = 1) const;
    // Poignée d'inflexion d'un style (image du point de la boîte), et l'inflexion qui l'amène au plus près de target
    std::optional<P2> bendHandle() const;
    double bendForHandle(P2 target) const;
};

// Fractionnements (règles de PhotoCraft) : au point at du document, ou au milieu ; rend la déformation devenue
// personnalisée, ou rien s'il n'y a rien à fractionner ou à retirer là
enum class WarpSplit : uint8_t { Horizontal, Vertical, Crosswise, Remove };
std::optional<Warp> splitWarp(const Warp& w, std::optional<P2> at, WarpSplit how);

// Grille n × n (Grille 3 × 3 à 5 × 5 de la barre d'options) : la surface du moment, réajustée (PhotoCraft)
Warp resizeWarp(const Warp& w, size_t n);

// Pixels du calque (sa boîte bounds) passés par la déformation ; masque de sélection et masque de fusion
Layer warpedLayerMesh(const Layer& source, const Warp& w, Resample method);
Mask warpedMask(const Mask& mask, const Warp& w, Resample method, int width, int height);
void warpLayerMask(LayerMask& mask, const Warp& w, Resample method);

} // namespace img

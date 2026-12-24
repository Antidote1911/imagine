// Edition › Déformation de la marionnette (portage de PhotoCraft, crates/algo/src/puppet.rs) : des épingles sur un
// maillage de triangles posé sur la partie opaque du calque, déformé « aussi rigide que possible » (ARAP).
//
// - Maillage : le contour de la zone opaque (alpha au-dessus de 5 %), agrandi ou réduit de l'extension, est suivi
//   sur un champ de distance, simplifié puis découpé en côtés de la longueur du pas ; un réseau triangulaire au même
//   pas remplit l'intérieur. Les parties minces reçoivent des points plus serrés. Le maillage est la triangulation de Delaunay de ces points, côtés du contour retrouvés,
//   sans les triangles du dehors.
// - Déformation : énergie ARAP par triangle (Liu et al. 2008) à poids cotangents, minimisée en alternant l'étape
//   locale (meilleure rotation de chaque triangle) et l'étape globale (un système creux par axe, factorisé une fois
//   par Cholesky en bande). Les épingles sont des contraintes fortes ; Rigide cherche des rotations, Distorsion des
//   similitudes, Normal entre les deux. Une épingle à rotation fixe impose sa rotation aux triangles qui l'entourent.
//   Les morceaux sans épingle restent en place.
// - Rendu : les triangles déformés, de l'arrière vers l'avant selon la profondeur de leur épingle la plus proche.
#pragma once

#include "transform.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace img {

struct Layer;
struct LayerMask;

enum class PuppetMode : uint8_t { Rigid, Normal, Distort };
enum class PuppetDensity : uint8_t { Fewer, Normal, More };

struct PuppetPin {
    std::array<double, 2> src{}, dst{}; // où l'épingle a été posée, où elle est maintenant (pixels du document)
    std::optional<double> rotate;        // rotation fixe du maillage autour d'elle (degrés) ; rien : automatique
    int depth = 0;                       // où le maillage se recouvre, l'épingle la plus haute passe devant
    bool operator==(const PuppetPin&) const = default;
};

struct PuppetWarp {
    std::vector<PuppetPin> pins;
    PuppetMode mode = PuppetMode::Normal;
    PuppetDensity density = PuppetDensity::Normal;
    double expansion = 2; // agrandit (ou, négative, réduit) le maillage autour de la zone opaque, en pixels
    bool operator==(const PuppetWarp&) const = default;
    bool isIdentity() const;
};

struct PuppetMesh {
    std::vector<std::array<double, 2>> verts;
    std::vector<std::array<int, 3>> tris;
    double spacing = 0; // pas du réseau (pixels)
};

// Maillage sur la partie opaque du calque
PuppetMesh buildPuppetMesh(const Layer& source, PuppetDensity density, double expansion);

// Résolution préparée pour un maillage et des épingles posées (src) ; fixedRotation : les épingles à rotation fixe
class PuppetSolver {
public:
    PuppetSolver(PuppetMesh mesh, const std::vector<std::array<double, 2>>& pinSrc, const std::vector<bool>& fixedRotation);
    ~PuppetSolver();
    PuppetSolver(PuppetSolver&&) noexcept;
    PuppetSolver& operator=(PuppetSolver&&) noexcept;
    const PuppetMesh& mesh() const { return mesh_; }
    // Sommets déformés : épingles à pinDst, rotations fixes (degrés), iterations tours local/global
    std::vector<std::array<double, 2>> solve(const std::vector<std::array<double, 2>>& pinDst, const std::vector<std::optional<double>>& rotations,
                                             PuppetMode mode, int iterations) const;
    // Ordre de dessin des triangles (de l'arrière vers l'avant) selon les profondeurs des épingles
    std::vector<int> drawOrder(const std::vector<int>& depths, const std::vector<std::array<double, 2>>& pinSrc) const;

private:
    struct Impl;
    PuppetMesh mesh_;
    std::unique_ptr<Impl> d_;
};

constexpr int kPuppetIterations = 40;

// Les triangles déformés dans l'ordre de dessin, pour meshWarpedLayer (sx, sy, dx, dy)
std::vector<std::array<double, 4>> puppetVertices(const PuppetMesh& mesh, const std::vector<std::array<double, 2>>& deformed);
std::vector<std::array<int, 3>> puppetTriangles(const PuppetMesh& mesh, const std::vector<int>& order);

// Le maillage d'un calque, déformé par les épingles (sans triangle : aucun pixel assez opaque)
struct PuppetSolution {
    PuppetMesh mesh;
    std::vector<std::array<double, 2>> deformed;
    std::vector<int> order; // ordre de dessin
};
PuppetSolution solvePuppet(const Layer& source, const PuppetWarp& w);
// La déformation complète d'un calque (rien si son maillage est vide : le calque est rendu tel quel)
Layer puppetWarpedLayer(const Layer& source, const PuppetWarp& w, Resample method);
// Le masque de fusion lié suit, sur le même maillage déformé ; hors du maillage, il garde ses valeurs
void puppetWarpLayerMask(LayerMask& mask, const PuppetMesh& mesh, const std::vector<std::array<double, 2>>& deformed, const std::vector<int>& order,
                         Resample method);
// Le même déplacement, point par point, pour un masque vectoriel lié : dans le maillage, celui de son triangle ; dehors, celui
// du point le plus proche du bord, prolongé selon la déformation autour de lui, pour que le tracé reste autour des pixels
std::function<std::pair<double, double>(double, double)> puppetPointMap(const PuppetMesh& mesh, const std::vector<std::array<double, 2>>& deformed);

} // namespace img

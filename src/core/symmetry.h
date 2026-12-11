// Symétrie de peinture (bouton papillon de la barre d'options du pinceau, du crayon et de la gomme), comme
// Photoshop : axe vertical, horizontal, double axe, diagonal, radial et mandala. Géométrie et nombres de segments
// de PhotoCraft (crates/paint/src/symmetry.rs), mesurés sur Photoshop.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace img {

enum class SymmetryMode : uint8_t { Vertical, Horizontal, Dual, Diagonal, Radial, Mandala };

// Copie d'un point : x' = a x + b y + tx, y' = c x + d y + ty (document, y vers le bas)
struct Mirror {
    double a = 1, b = 0, c = 0, d = 1, tx = 0, ty = 0;
    std::array<double, 2> map(double x, double y) const { return {a * x + b * y + tx, c * x + d * y + ty}; }
    bool reflects() const { return a * d - b * c < 0; }
};

struct Symmetry {
    SymmetryMode mode = SymmetryMode::Vertical;
    double cx = 0, cy = 0; // centre, en pixels du document
    double rotation = 0;   // degrés, sens des aiguilles d'une montre, par rapport à la direction de départ du mode
    int axes = 1;          // segments du radial (2 à 12, 5 par défaut) et du mandala (3 à 10, 3 par défaut)

    // Le mode pour un document : centré ; le diagonal suit la diagonale du document
    static Symmetry forDocument(SymmetryMode mode, int width, int height);
    static int defaultAxes(SymmetryMode mode);
    static std::array<int, 2> axesRange(SymmetryMode mode); // {1, 1} : nombre fixe
    // Directions des axes (radial : rayons depuis le centre, le premier vers le haut)
    std::vector<std::array<double, 2>> directions() const;
    // Les copies du trait, en plus du trait lui-même
    std::vector<Mirror> mirrors() const;
    // Les axes, coupés au document (pour les dessiner)
    std::vector<std::array<double, 4>> segments(double width, double height) const;
};

} // namespace img

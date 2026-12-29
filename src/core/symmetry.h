// Symétrie de peinture (bouton papillon de la barre d'options du pinceau, du crayon et de la gomme), comme
// Photoshop : axe vertical, horizontal, double axe, diagonal, radial et mandala. Géométrie et nombres de segments
// de PhotoCraft (crates/paint/src/symmetry.rs), mesurés sur Photoshop.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace img {

struct Path;

// Path : la symétrie d'après un tracé du panneau Tracés (« Créer un tracé de symétrie », PhotoCraft symmetry_cmds) ;
// chaque point se reflète par rapport au segment le plus proche du tracé aplati, courbes comprises
enum class SymmetryMode : uint8_t { Vertical, Horizontal, Dual, Diagonal, Radial, Mandala, Path };

// Les axes courbes du papillon. Ni Photoshop ni PhotoCraft n'en donnent le dessin : ceux d'Imagine, un tracé ordinaire (mode Path)
enum class SymmetryCurve : uint8_t { Wavy, Circle, Spiral, Parallel };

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
    // Mode Path : le nom du tracé d'où vient l'axe, et ce tracé aplati en segments (x0, y0, x1, y1)
    std::string source;
    uint64_t layer = 0; // numéro du calque de forme ou du masque vectoriel d'où vient l'axe ; 0 : un tracé du panneau
    std::vector<std::array<double, 4>> axis;
    std::optional<SymmetryCurve> curve; // mode Path : le type courbe qui a fait ce tracé

    // Le mode pour un document : centré ; le diagonal suit la diagonale du document
    static Symmetry forDocument(SymmetryMode mode, int width, int height);
    static int defaultAxes(SymmetryMode mode);
    static std::array<int, 2> axesRange(SymmetryMode mode); // {1, 1} : nombre fixe
    // Directions des axes (radial : rayons depuis le centre, le premier vers le haut)
    std::vector<std::array<double, 2>> directions() const;
    // Les copies du trait, en plus du trait lui-même (aucune en mode Path : voir localMirror)
    std::vector<Mirror> mirrors() const;
    // Mode Path (règles de PhotoCraft, SymmetryAxis) : chaque courbe coupée en 12 segments droits, une ligne droite en
    // un seul ; 1024 segments au plus, coordonnées finies et à moins d'un million de pixels. Rien, avec la raison dans
    // why, pour un tracé trop complexe, aux coordonnées hors limites ou sans segment de longueur non nulle.
    static std::optional<Symmetry> fromPath(const Path& path, const std::string& source, std::string* why = nullptr);
    // Mode Path : la réflexion par rapport à la droite du segment le plus proche de (x, y) ; rien sans segment
    std::optional<Mirror> localMirror(double x, double y) const;
    // Les axes, coupés au document (pour les dessiner) ; en mode Path, les segments du tracé
    std::vector<std::array<double, 4>> segments(double width, double height) const;
    bool operator==(const Symmetry&) const = default;
};

} // namespace img

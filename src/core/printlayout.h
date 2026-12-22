// Mise en page d'une impression (Fichier › Imprimer) : place de l'image sur la feuille et repères d'impression.
// Règles de PhotoCraft (crates/engine-core/src/cmd/print_cmds.rs) ; les mesures sont en points (1/72 de pouce),
// l'origine en haut à gauche de la feuille.
#pragma once

#include <array>
#include <optional>
#include <vector>

namespace img {

struct PrintMarks {
    bool cornerCrop = false;   // repères de coupe aux angles
    bool centerCrop = false;   // repères de coupe au centre
    bool registration = false; // repères de montage
    double bleed = 0;          // Fond perdu, en points : les repères aux angles passent à cette distance dans l'image
    bool any() const { return cornerCrop || centerCrop || registration; }
};

struct PrintSettings {
    bool center = true;            // Position : Centrer
    double top = 0, left = 0;      // Position manuelle, en pouces depuis le coin haut gauche
    double scale = 100;            // Echelle, en %
    bool scaleToFit = false;       // Mise à l'échelle du support
    PrintMarks marks;
    double border = 0; // Contour : épaisseur en points, à cheval sur le bord de l'image
};
inline constexpr double kMaxPrintBorder = 0.15 * 72; // points

struct PrintRect {
    double x = 0, y = 0, w = 0, h = 0;
};

struct PrintLayout {
    PrintRect image;  // place de l'image sur la feuille
    double scale = 1; // 1 = 100 %
};

// Feuille de paperW × paperH points ; printable : zone imprimable du pilote (sinon la feuille moins 18 pt, ou
// 36 pt avec des repères). Vide si la mise en page est impossible (fond perdu plus grand que l'image…).
std::optional<PrintLayout> printLayout(int pixelsW, int pixelsH, double dpi, double paperW, double paperH, const PrintSettings& s,
                                       std::optional<PrintRect> printable = std::nullopt);

// Distance entre le bord de l'image et un repère, et longueur d'un repère (points)
inline constexpr double kMarkGap = 6, kMarkLen = 18;

struct PrintSegment {
    double x0, y0, x1, y1;
};

// Traits des repères de coupe (aux angles et au centre) et croix des repères de montage
std::vector<PrintSegment> printMarkSegments(const PrintMarks& m, const PrintRect& r);
// Centres des cercles des repères de montage (rayon 5 pt)
std::vector<std::array<double, 2>> registrationCenters(const PrintMarks& m, const PrintRect& r);
// Les deux mires en étoile des repères de montage, en haut à gauche et en bas à droite : douze secteurs noirs chacune
std::vector<std::array<std::array<double, 2>, 4>> registrationStars(const PrintMarks& m, const PrintRect& r);

} // namespace img

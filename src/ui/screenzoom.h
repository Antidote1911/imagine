// Le zoom montré à l'utilisateur, où 1 (100 %) pose un pixel de l'image sur un pixel de l'écran, et l'échelle d'une vue, en
// points de Qt par pixel de l'image : égaux sur un écran à 100 %, ils diffèrent sur un écran dense (PhotoCraft #1978, #5089).
// Tout pourcentage montré ou choisi passe par ces deux fonctions.
#pragma once

#include <QPaintDevice>

#include <cmath>

namespace screenzoom {

inline double shown(double scale, const QPaintDevice& view) { return scale * view.devicePixelRatioF(); }
inline double scale(double shown, const QPaintDevice& view) { return shown / view.devicePixelRatioF(); }

// Une image agrandie entre 100 et 200 % s'interpole, comme dans le canevas : au plus proche, un pixel sur deux ou trois se
// double et les traits fins font des marches. À 100 % et dès 200 %, ses pixels restent nets
inline bool smooth(double shown) { return shown < 2 && std::abs(shown - 1) > 1e-6; }

} // namespace screenzoom

// Cadre de l'outil Recadrage (portage de PhotoCraft) : poignées, proportions tenues, rotation, redressement, lignes de
// composition et remplissage d'après le contenu de ce que le recadrage découvre. Unité : le pixel du document.
#pragma once

#include "geometry.h"
#include "transform.h"

#include <optional>
#include <vector>

namespace img {

struct PointD {
    double x = 0, y = 0;
    bool operator==(const PointD&) const = default;
};

struct CropFrame {
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    double angle = 0; // degrés, sens horaire à l'écran, autour du centre

    double width() const { return x1 - x0; }
    double height() const { return y1 - y0; }
    PointD center() const { return {(x0 + x1) / 2, (y0 + y1) / 2}; }
    PointD corner(int part) const; // poignée 0 à 7, du coin haut gauche dans le sens horaire
    CropFrame moved(double dx, double dy) const { return {x0 + dx, y0 + dy, x1 + dx, y1 + dy, angle}; }
    CropFrame swapped() const; // largeur et hauteur permutées autour du centre
    Rect rounded() const;      // cadre droit, en pixels entiers (au moins 1 × 1)
    bool operator==(const CropFrame&) const = default;
};

// Angle ramené dans ]-180, 180]
double normalizedAngle(double degrees);
PointD turnedAbout(PointD p, PointD center, double degrees);

// Poignée 0 à 7 tirée de (dx, dy) dans le document. ratio (largeur / hauteur, 0 : libre) : au coin, la plus grande étendue
// l'emporte ; au bord, l'autre côté suit, centré. diagonal (Maj, sans ratio) : le coin suit sa diagonale. centered (Alt) :
// autour du centre.
CropFrame resizedCrop(const CropFrame& f, int part, double dx, double dy, double ratio, bool diagonal, bool centered);
// Nouveau cadre de a à b : ratio tenu (il couvre le glissement), sinon carré avec square, autour de a avec centered
CropFrame drawnCrop(PointD a, PointD b, double ratio, bool square, bool centered);
// Cadre tourné selon le mouvement du pointeur autour du centre ; step (15° avec Maj) accroche l'angle
CropFrame turnedCrop(const CropFrame& f, PointD from, PointD to, double step);
// Plus grand rectangle du ratio contenu dans le cadre, même centre ; keepWidth : la largeur reste, la hauteur suit
CropFrame cropAtRatio(const CropFrame& f, double ratio, bool keepWidth = false);
// Angle (-45 à 45°) du cadre qui met la ligne a–b à l'horizontale, ou à la verticale si elle en est plus proche
std::optional<double> levelAngle(PointD a, PointD b);
// Le plus grand cadre aux mêmes proportions qui tient dans une image w × h à cet angle, centré dessus
std::optional<CropFrame> fittedCrop(const CropFrame& f, double w, double h, double angle);
// Pendant une rotation de l'image, ramène le cadre dans le document en le déplaçant au minimum.
// Il ne rétrécit que si le déplacement ne suffit pas, et garde ses proportions.
CropFrame cropKeptInside(const CropFrame& f, double w, double h);

// Lignes de composition, dans l'ordre du menu. L'orientation (Maj+O) est un compteur de 0 à 7 partagé par le Triangle (2) et
// la Spirale d'or (8).
enum class CropGuide : uint8_t { Thirds, Grid, Diagonal, Triangle, GoldenRatio, GoldenSpiral };
int cropGuideOrientations(CropGuide guide);
// Lignes brisées dans le carré unité d'un cadre de w × h pixels d'écran ; gridStep : côté des cases de la Grille
std::vector<std::vector<PointD>> cropGuideLines(CropGuide guide, int orientation, double w, double h, double gridStep = 48);

// Le document devient le cadre : tourné d'abord s'il est incliné, puis coupé ; la sélection disparaît. contentAware remplit
// ce que l'image ne couvrait pas : sur le calque de pixels actif seul, de ses propres pixels, s'il se voit tel quel au-dessus
// de l'arrière-plan ; sinon sur l'arrière-plan et sur lui. Ailleurs, ce qui s'ajoute est transparent (l'appelant y pose la
// couleur d'arrière-plan). layer0 : l'arrière-plan que l'appelant vient de déverrouiller, traité comme lui (PhotoCraft #28487).
struct CropResult {
    Affine map;          // de l'ancien document au nouveau
    bool filled = false; // le remplissage d'après le contenu a eu quelque chose à remplir
};
CropResult cropToFrame(Document& doc, const CropFrame& frame, bool deletePixels, bool contentAware, int layer0 = -1,
                       size_t sampleBytes = size_t{512} << 20); // ce que le prolongement du calque actif lit au plus au-delà de la fenêtre ordinaire

} // namespace img

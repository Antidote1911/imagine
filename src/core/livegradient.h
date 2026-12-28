// Dégradé dynamique (outil Dégradé, mode « Dégradé » de Photoshop 2023, PhotoCraft #12015) : un tracé pose un calque de
// remplissage Dégradé dont la ligne, les arrêts de couleur et les milieux restent modifiables sur l'image. Géométrie et
// règles des arrêts de PhotoCraft (gradient_fill::handles et from_handles, gradient_fill_cmds, stops de craft).
#pragma once

#include "filllayer.h"
#include "gradientpresets.h"
#include "types.h"

#include <array>
#include <optional>
#include <vector>

namespace img {

class Document;

using GradientPoint = std::array<double, 2>;

// Ligne d'un dégradé : son début et sa fin, en pixels du document
struct GradientLine {
    GradientPoint start{}, end{};
    bool operator==(const GradientLine&) const = default;
};

// La poignée est à 90° du rayon principal dans le sens inverse des aiguilles d’une montre.
GradientPoint gradientRatioHandle(GradientLine line, float ratio);
float gradientRatioAt(GradientLine line, GradientPoint pointer);

// Échelle d'un calque de remplissage Dégradé (fraction) : 1 à 1000 %, comme Photoshop
inline constexpr float kLiveGradientScaleMin = 0.01f, kLiveGradientScaleMax = 10.0f;

// Début et fin d'un dégradé de remplissage dans son cadre (le linéaire autour de son centre, les autres depuis le centre)
GradientLine gradientHandles(const FillContent& f, Rect frame);
// Angle, échelle et centre qui posent le début et la fin en from et to dans frame (inverse de gradientHandles) ;
// une ligne sans longueur garde l'angle du dégradé. L'échelle est bornée à 1–1000 % ; au-delà, l'extrémité tirée s'arrête
// et l'autre reste en place (from seul ou to seul : l'autre est celle d'avant)
void placeGradient(FillContent& f, Rect frame, std::optional<GradientPoint> from, std::optional<GradientPoint> to);
// La même place, à l'échelle qu'il faut, même au-delà de 1000 % (dégradé d'un fichier importé)
void placeGradientExactly(FillContent& f, Rect frame, GradientPoint from, GradientPoint to);

// Le dégradé d'un tracé en mode Dégradé : le dégradé choisi (premier plan et arrière-plan devenus des couleurs fixes),
// posé sur la zone de travail (« Aligner sur le calque » décoché). La méthode Lisse est sans lissage (#12006), les autres le
// prennent en entier (#32926). Les points d'un
// dégradé angulaire vont au centre de leur pixel (#13061)
FillContent liveGradientFill(const GradientPreset& preset, std::array<float, 3> foreground, std::array<float, 3> background, GradientType style,
                             bool reverse, bool dither, Rect canvas, GradientPoint from, GradientPoint to, GradientMethod method = GradientMethod::Smooth);

// Le calque de pixels vide que le tracé change en calque Dégradé, à sa place et sous son nom (cd8bca4341 et suivants) :
// le calque actif, seul choisi, visible ainsi que ses groupes, sans verrou (ni les siens ni ceux de ses groupes), sans
// masque ni masque vectoriel, sans aucun pixel ; -1 sinon (un nouveau calque va alors au-dessus)
int liveGradientConvertTarget(const Document& d);

// Arrêts de couleur d'un dégradé, du premier au dernier, chacun avec le milieu du segment qui le suit
struct LiveStop {
    float location = 0;
    std::array<float, 3> color{};
    float midpoint = 0.5f;
    float opacity = 1.f; // valeur exacte, avant conversion en gris pour la poignée
};
// En mode opacité, les poignées sont grises. Un dégradé sans arrêts explicites en a deux à 100 %.
std::vector<LiveStop> liveStops(const FillContent& f, bool opacity = false);
void setLiveStops(FillContent& f, std::vector<LiveStop> stops, bool opacity = false);
// Position d'un arrêt arrondie au millième, entre 0 et 1
float roundStopLocation(float t);
// Ajoute un arrêt en t (le segment coupé reprend son milieu à 50 %) ; son rang, ou -1 (1024 arrêts au plus)
int addLiveStop(FillContent& f, float t, std::array<float, 3> color);
// Déplace l'arrêt i en t ; son nouveau rang (il garde le milieu du segment qui le suit)
int moveLiveStop(FillContent& f, int i, float t, bool opacity = false);
// Retire l'arrêt i ; faux s'il ne reste que deux arrêts
bool removeLiveStop(FillContent& f, int i, bool opacity = false);
// Un arrêt ajouté reprend l'opacité du dégradé à cet endroit, avant l'inversion.
int addLiveOpacityStop(FillContent& f, float t);
bool setLiveStopOpacity(FillContent& f, int i, float value);
// Milieu du segment i (0,05 à 0,95 du segment)
bool setLiveMidpoint(FillContent& f, int i, float m);
// Position du milieu du segment i sur le dégradé ; aucune si ses deux arrêts sont confondus
std::optional<float> liveMidpointLocation(const FillContent& f, int i);
// Couleur de l'arrêt i
bool setLiveStopColor(FillContent& f, int i, std::array<float, 3> color);

// La ligne tournée autour de son début, en degrés dans le sens des aiguilles d'une montre à l'écran (#18678)
GradientLine turnGradientLine(GradientLine line, double degrees);
// Point le plus proche de p sur le segment [a, b] : sa position (0 à 1 de a vers b) et la distance
std::pair<double, double> projectOnLine(GradientPoint a, GradientPoint b, GradientPoint p);

} // namespace img

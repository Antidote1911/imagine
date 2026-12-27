// Filtre › Point de fuite… (portage de PhotoCraft, crates/algo/src/vanishing.rs et cmd/vp_cmds.rs) : plans en
// perspective, collage sur un plan et tampon de duplication en perspective.
//
// Un plan est un quadrilatère que l'on aligne sur une surface plane de la photo. Ses deux points de fuite (où se coupent
// les côtés opposés) donnent la focale de l'appareil pour un centre optique au milieu, f² = −(v₁ − c)·(v₂ − c) (Hartley
// et Zisserman, Multiple View Geometry, §8.8), ce qui relève le quadrilatère en 3D : ses proportions réelles (une image
// collée garde les siennes), et des plans perpendiculaires détachés d'un bord en tournant autour de lui.
// Coller envoie le rectangle de l'image dans les coordonnées réelles du plan, découpé au plan. Le tampon copie, pour
// chaque touche, les pixels au même décalage réel du point source : la texture rapetisse avec la distance.
#pragma once

#include "perspective.h"
#include "types.h"

#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

namespace img {

struct Layer;
class Mask;

enum class VpEdge : uint8_t { Top, Right, Bottom, Left };
// Comme Photoshop colore la grille : bleu (valide), jaune (douteux), rouge (invalide)
enum class VpCheck : uint8_t { Valid, Questionable, Invalid };

struct VpLifted {
    double focal = 1;
    std::array<double, 2> center{};
    std::array<std::array<double, 3>, 4> pts{}; // coins en 3D (repère de l'appareil)
    std::optional<std::array<double, 2>> project(std::array<double, 3> x) const;
    std::pair<double, double> lengths() const; // longueurs réelles (u le long du haut, v le long de la gauche)
};

// Un plan : coins en pixels de l'image, dans le sens horaire depuis le haut gauche du plan
struct VpPlane {
    Quad corners{};
    std::optional<Homography> homography() const; // carré unité (u, v) → image
    std::optional<double> focal(std::array<double, 2> c) const;
    VpLifted lift(double f, std::array<double, 2> c) const;
    VpCheck check(std::array<double, 2> center) const;
    VpPlane normalized() const; // coins dans le sens horaire, depuis le haut gauche, quel que soit l'ordre des clics
};

struct VpScene {
    std::vector<VpPlane> planes;
    double focal = 1;
    std::array<double, 2> center{};
    // Focale du premier plan (fallback pixels s'il est vu de face)
    static VpScene make(const VpPlane& first, std::array<double, 2> center, std::optional<double> focal, double fallback);
    VpLifted lifted(size_t i) const { return planes[i].lift(focal, center); }
    // Détache un plan du bord edge du plan from, tourné de angle degrés autour de ce bord (90 : perpendiculaire), profond
    // de depth fois le côté voisin du parent ; vide s'il serait derrière l'appareil
    std::optional<size_t> tearOff(size_t from, VpEdge edge, double angle, double depth);
    // (homographie carré unité → image, largeur réelle, hauteur réelle)
    std::optional<std::tuple<Homography, double, double>> frame(size_t i) const;
    std::optional<size_t> planeAt(std::array<double, 2> p) const; // le plus haut qui contient p
};

// Un plan tel que l'utilisateur le donne : tracé (corners), ou détaché d'un plan précédent
struct VpPlaneSpec {
    std::optional<Quad> corners;
    size_t from = 0;
    VpEdge edge = VpEdge::Top;
    double angle = 90, depth = 1;
    bool operator==(const VpPlaneSpec&) const = default;
};
// La scène des plans (au plus 64) ; vide avec la raison pour un plan tracé non convexe ou un plan détaché derrière
// l'appareil
std::optional<VpScene> vpScene(const std::vector<VpPlaneSpec>& planes, Rect canvas, std::optional<double> focal, std::string* error);

// Colle source (contenu dans srcRect, coordonnées du document) sur le plan i : son coin haut gauche en at (coordonnées du
// plan, 0 à 1), sa largeur width (part de la largeur du plan), ses proportions gardées dans les mesures réelles du plan.
// L'image déformée, découpée au plan (transparente ailleurs)
std::optional<Layer> vpPaste(const VpScene& scene, size_t i, const Layer& source, Rect srcRect, std::array<double, 2> at, double width);

// Où une touche en p d'un tracé ancré en anchor (sa première touche) prend ses pixels quand il copie depuis source : le même
// décalage réel. Vide si source ou anchor est hors des plans
std::optional<std::array<double, 2>> vpCloneSource(const VpScene& scene, std::array<double, 2> source, std::array<double, 2> anchor, std::array<double, 2> p);

// Un tracé du tampon : touches en points, copiées depuis source ; size : diamètre en pixels à la première touche ;
// hardness et opacity de 0 à 1
struct VpClone {
    std::array<double, 2> source{};
    std::vector<std::array<double, 2>> points;
    double size = 40, hardness = 0.5, opacity = 1;
    bool operator==(const VpClone&) const = default;
};
// Peint un tracé sur px (RVBA prémultiplié, w × h flottants, origine (x0, y0) dans le document), en lisant src (même
// forme : l'image avant le tracé). Rend le rectangle changé (coordonnées du document) ; clip : la zone permise
Rect vpCloneDabs(const VpScene& scene, std::vector<float>& px, const std::vector<float>& src, Rect area, const VpClone& stroke,
                 std::array<double, 2> anchor, Rect clip);

// Une image collée : sur le plan plane, coin haut gauche en at, largeur width (part du plan)
struct VpPasteSpec {
    size_t plane = 0;
    std::shared_ptr<const Layer> image;
    Rect rect; // contenu de l'image
    std::array<double, 2> at{0.25, 0.25};
    double width = 0.5;
};
// Ce que fait OK, sur px (RVBA droit, w × h flottants, la zone de travail) : les collages, puis les tracés du tampon.
// visible (RVBA prémultiplié 0 à 1, même forme ; Nouveau calque) : les tracés copient depuis l'image visible (avec les
// collages par-dessus) et seuls les pixels qu'ils changent vont sur px ; sinon ils copient depuis px.
// selection (si elle n'est pas vide) coupe chaque collage et chaque tracé : le suivant ne copie que ce qu'elle a laissé
// (PhotoCraft #32370). Le résultat est donc déjà dosé
void vpApply(std::vector<float>& px, int w, int h, const VpScene& scene, const std::vector<VpPasteSpec>& pastes,
             const std::vector<VpClone>& clones, const std::vector<float>* visible, const Mask* selection = nullptr);

} // namespace img

// Tracés (outils Plume, panneau Tracés), comme dans Photoshop et PhotoCraft (crates/doc/src/vector.rs,
// crates/vector/src) : des sous-tracés de courbes de Bézier cubiques, en pixels du document (y vers le bas).
// Le segment i va de l'ancrage du point i, par sa tangente de sortie et la tangente d'entrée du point i + 1, à
// l'ancrage du point i + 1 ; un sous-tracé fermé ajoute le segment qui revient au premier point. Un point dont
// les tangentes sont sur l'ancrage est un sommet entre segments droits.
// Remplissage : chaque composant est rempli seul (règle du tracé), puis combiné dans l'ordre au résultat par
// l'opération de son premier sous-tracé ; le premier composant agit toujours comme « Combiner » (règle de Photoshop).
// Un composant est un sous-tracé et ceux qui le suivent avec PathOp::Join : leurs enroulements s'ajoutent, un contour
// tourné dans l'autre sens y perce un trou (formes personnalisées, opération -1 des PSD).
#pragma once

#include "mask.h"
#include "symmetry.h"
#include "types.h"

#include <array>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace img {

struct PathPoint {
    double x = 0, y = 0;
    bool operator==(const PathPoint&) const = default;
};

struct Knot {
    PathPoint anchor, in, out; // ancrage, tangente du segment qui arrive, tangente du segment qui part
    bool smooth = false;       // point lisse : la Plume garde les deux tangentes alignées
    static Knot corner(double x, double y) { return {{x, y}, {x, y}, {x, y}, false}; }
    bool operator==(const Knot&) const = default;
};

enum class PathOp : uint8_t { Combine, Subtract, Intersect, Exclude, Join }; // rangs enregistrés dans les fichiers
enum class FillRule : uint8_t { NonZero, EvenOdd };

struct Subpath {
    bool closed = false;
    std::vector<Knot> knots;
    PathOp op = PathOp::Combine;
    bool operator==(const Subpath&) const = default;
};

struct Path {
    std::vector<Subpath> subpaths;
    FillRule rule = FillRule::NonZero;
    bool empty() const;
    // Composants : les sous-tracés [début, fin) remplis ensemble
    std::vector<std::pair<size_t, size_t>> components() const;
    std::pair<size_t, size_t> componentOf(size_t sub) const;
    // L'opération qu'applique un sous-tracé : le premier en Exclure (tracé d'après une sélection) combine
    PathOp appliedOp(size_t sub) const { return sub == 0 && subpaths[0].op == PathOp::Exclude ? PathOp::Combine : subpaths[sub].op; }
    // Rectangle des ancrages et des tangentes (x0, y0, x1, y1), qui contient la courbe
    std::optional<std::array<double, 4>> controlBounds() const;
    // Rectangle exact des courbes, sans les tangentes qui en dépassent
    std::optional<std::array<double, 4>> curveBounds() const;
    bool operator==(const Path&) const = default;
};

// Un tracé de symétrie de peinture, créé par le menu papillon ou par « Créer un tracé de symétrie » (PhotoCraft
// PathSymmetry) : preset est la symétrie droite que ses axes dessinent (absente : les traits se reflètent par rapport au
// tracé lui-même), count le nombre de segments lu dans le fichier (absent : le nombre de sous-tracés), active la symétrie
// en vigueur (au plus un tracé). Désactivé, il reste dans le panneau comme un tracé ordinaire. curve : le type courbe choisi
// dans le menu, propre à Imagine ; les traits se reflètent par rapport au tracé.
struct PathSymmetry {
    std::optional<SymmetryMode> preset;
    std::optional<int> count;
    bool active = false;
    std::optional<SymmetryCurve> curve = {};
    bool operator==(const PathSymmetry&) const = default;
};

// Un tracé du panneau Tracés ; work : le « Tracé de travail » (au plus un, provisoire, en italique)
// clipping : le tracé de détourage du document (au plus un, un tracé enregistré ; ressource 2999 des PSD), avec sa
// flèche en pixels de périphérique (0 : celle de l'imprimante ; 0 à 100), comme Photoshop et PhotoCraft (ClippingPath)
struct NamedPath {
    std::string name;
    Path path;
    bool work = false;
    bool clipping = false;
    double flatness = 0;
    std::optional<PathSymmetry> symmetry;
    bool operator==(const NamedPath&) const = default;
};

// Déplacement et transformation de tous les points d'un tracé (f donne la nouvelle position d'un point)
void translatePath(Path& p, double dx, double dy);
void moveSubpath(Subpath& s, double dx, double dy);

// Retire les sous-tracés choisis (drop) ; ceux qui étaient joints au premier d'un composant gardent son opération
void eraseSubpaths(Path& p, const std::function<bool(size_t)>& drop);
void dropEmptySubpaths(Path& p);
// Copie des sous-tracés à la fin du tracé (Alt + glisser), dans l'ordre ; rend le rang de chaque copie. Un sous-tracé
// joint copié sans le précédent prend l'opération de son composant (PhotoCraft duplicate_subpaths, #13280)
std::vector<size_t> duplicateSubpaths(Path& p, std::vector<size_t> subs);
// Une forme à plusieurs contours en un seul composant (PhotoCraft as_one_component) : les suivants sont joints au
// premier, les trous tournés à l'envers. Rien pour un seul contour, une forme qui coupe ou exclut, ou quand la surface
// changerait (la soustraction du croissant de lune dépasse la forme).
std::optional<Path> asOneComponent(const Path& outline, FillRule rule);

// Alignement et disposition des composants d'un tracé (barre d'options des plumes, des formes et de la Sélection de
// tracé, comme Photoshop). subs : les sous-tracés choisis, chacun pour son composant ; leurs cadres sont ceux de la courbe (x0, y0, x1, y1).
enum class PathAlign : uint8_t { Left, HCenter, Right, Top, VCenter, Bottom };
std::array<double, 4> subpathBounds(const Subpath& s);
// Alignés sur frame (la zone de travail), sinon sur le cadre commun des composants (il en faut deux) ; faux : rien
bool alignSubpaths(Path& p, const std::vector<size_t>& subs, PathAlign how, const std::array<double, 4>* frame = nullptr);
// Bords ou centres répartis à intervalles égaux entre les deux extrêmes (il faut trois composants)
bool distributeSubpaths(Path& p, const std::vector<size_t>& subs, PathAlign how);
// Espaces égaux entre les composants, horizontalement ou verticalement (il en faut trois)
bool distributeSpacing(Path& p, const std::vector<size_t>& subs, bool horizontal);
// 0 Mettre la forme au premier plan (en fin de liste), 1 Avancer, 2 Reculer, 3 Mettre à l'arrière-plan ;
// rend les nouveaux indices des composants choisis (dans l'ordre de subs)
// (les sous-tracés d'un composant restent ensemble)
std::vector<size_t> arrangeSubpaths(Path& p, const std::vector<size_t>& subs, int how);
// Transformation manuelle des points : les nœuds choisis (sous-tracé, nœud), chacun seul dans un sous-tracé, avec ses
// tangentes ; putKnots les remet à leur place dans p
Path pickKnots(const Path& p, const std::vector<std::pair<int, int>>& knots);
void putKnots(Path& p, const std::vector<std::pair<int, int>>& knots, const Path& moved);
void mapPath(Path& p, const std::function<std::pair<double, double>(double, double)>& f);
// Par une application courbe (déformation) : chaque segment se coupe en deux, six fois au plus, tant que l'image de ses
// points de contrôle s'écarte de plus de tol de l'image de la courbe ; un segment droit qui le reste n'est pas coupé
void bendPath(Path& p, const std::function<std::pair<double, double>(double, double)>& f, double tol = 0.1);

// Points d'un sous-tracé aplati en segments droits (écart à la courbe au plus tol pixels)
std::vector<PathPoint> flatten(const Subpath& s, double tol = 0.05);
// Couverture du remplissage (0..1) de chaque pixel du rectangle r, ligne par ligne ; les sous-tracés ouverts
// sont fermés implicitement. antialias faux : chaque pixel est dedans ou dehors (par son centre).
std::vector<float> pathCoverage(const Path& p, Rect r, bool antialias = true);
// Couverture sur la grille du masque vectoriel 8 bits, avant densité et contour progressif.
std::vector<float> maskPathCoverage8(const Path& p, Rect r);
// La même chose en masque de width × height (sélection d'après un tracé)
Mask pathMask(const Path& p, int width, int height, bool antialias = true);
// Avec un contour progressif : le flou voit aussi la partie du tracé hors du document. Un tracé qui ne couvre aucun pixel du
// document ne sélectionne rien (PhotoCraft #29268). Sans lissage, un centre de pixel posé sur le tracé est pris par ses bords de
// droite et du bas, pas par ceux de gauche et du haut (#29291)
Mask featheredPathMask(const Path& p, int width, int height, float feather, bool antialias = true);
// Édition des points (Plume, Ajout et Suppression de point d'ancrage)
// Point de la courbe du segment seg (de knots[seg] à knots[seg + 1]) au paramètre t
PathPoint segmentPoint(const Subpath& s, size_t seg, double t);
// Maj sur une tangente tirée seule : l'axe ou la diagonale le plus proche de l'ancrage, en gardant le x de p (règle
// mesurée de PhotoCraft), ou son y sur la verticale
PathPoint lockHandle(PathPoint anchor, PathPoint p);
// Un segment tiré par son point de paramètre t : droit, ses deux ancrages suivent ; courbe, ses deux tangentes, de sorte que ce point
// suive la souris. constrained, « Contraindre le déplacement du tracé » : les tangentes gardent leur direction et ne changent que de
// longueur, où que la courbe soit saisie (règles mesurées de PhotoCraft, #13214). Faux, sans rien changer : hors de portée
bool dragSegment(Subpath& s, size_t seg, double t, double dx, double dy, bool constrained = false);
PathPoint lockPulledHandle(PathPoint anchor, PathPoint p); // tirée du point lui-même
// Segment le plus proche de p à moins de tol pixels : son numéro et le paramètre t du point le plus proche
std::optional<std::pair<size_t, double>> hitSegment(const Subpath& s, PathPoint p, double tol);
// Où Ajouter un point d'ancrage coupe le tracé quand le clic p tombe sur le point k (PhotoCraft split_beside_anchor,
// #25563) : le segment voisin le plus proche de p, celui qui arrive à égalité, et le paramètre de son point le plus proche,
// à gap au moins de l'ancrage. Rien si aucun segment ne va jusque-là.
std::optional<std::pair<size_t, double>> splitBesideAnchor(const Subpath& s, size_t k, PathPoint p, double gap);
// Le composant dont l'intérieur contient p, le dernier d'abord, selon la règle de remplissage du tracé : un trou n'en est
// pas. openToo : les sous-tracés ouverts comptent comme fermés, tels qu'un calque les remplit (PhotoCraft component_at, #25464)
std::optional<std::pair<size_t, size_t>> componentInside(const Path& path, PathPoint p, bool openToo);
// Ajoute un point lisse sur le segment seg au paramètre t, sans changer la courbe (de Casteljau) ; rend son indice
size_t insertKnot(Subpath& s, size_t seg, double t);
// Retire le point i ; ses voisins gardent leurs tangentes extérieures, et celles qui se font face gardent à peu près la courbe
void deleteKnot(Subpath& s, size_t i);
// Suppr sur des points choisis (PhotoCraft delete_anchor_and_segments, #12703) : chacun s'en va avec les deux segments qui
// s'y rejoignent, là où l'outil Suppression de point d'ancrage joint ses voisins. Un sous-tracé fermé s'ouvre là et commence
// au point suivant ; un sous-tracé ouvert perd un segment du bout, ou se coupe en deux. Les autres points gardent leurs
// tangentes. Un sous-tracé qui perd tous ses points disparaît.
// Rend les sous-tracés (rang après) où il reste des points de ceux qui en ont perdu, moitiés comprises.
std::vector<int> deleteKnotsAndSegments(Path& p, const std::set<std::pair<int, int>>& knots);
// Suppr sur un segment choisi avec la Sélection directe (PhotoCraft delete_segment) : retire le segment qui part du
// point k du sous-tracé sub et garde tous les points. Un sous-tracé fermé s'ouvre là (il commence à la fin du segment
// et finit au point k) ; un sous-tracé ouvert se coupe en deux, sauf s'il agit par une autre opération que Combiner
// ou si ses deux moitiés se chevauchent (le remplissage changerait ; PhotoCraft le refuse aussi). Faux, avec la raison
// dans why, sans rien changer.
bool deleteSegment(Path& p, size_t sub, size_t k, std::string* why = nullptr);
// Ajustement d'un tracé à main levée (Plume libre) : courbes à tolerance pixels près, sommets aux virages de
// plus de 80° (pathtrace.cpp)
Subpath fitFreehand(const std::vector<PathPoint>& points, double tolerance, bool closed);
// Tracé d'après une sélection (« Créer un tracé de travail ») : les contours à 50 %, ajustés en courbes à
// tolerance pixels près (pathtrace.cpp)
Path traceSelection(const Mask& selection, double tolerance);
// Le même pour un tracé de travail : peu de points d'ancrage, sur des pixels entiers, un côté à peu près droit est un trait et
// les marches d'un bord franc ne sont pas des sommets (PhotoCraft #29302). Tous ses sous-tracés sont en Exclure, sauf celui d'une
// sélection en un seul rectangle (#29303)
Path traceOutline(const Mask& selection, double tolerance);
// Calque › Combiner les formes › Fusionner les composants de forme. Découpe exacte des polygones et des courbes aux
// intersections. Quand elle n'est pas sûre, ajustement à tolerance pixels d'après la couverture à 4 × (PhotoCraft).
// Une zone vide donne un tracé vide.
Path bakePath(const Path& path, double tolerance = 0.1);
// Faux si un sous-tracé est ouvert : le fondre le fermerait, ou ferait disparaître un trait droit ou un point seul. La
// commande le refuse alors (PhotoCraft bake_path)
bool canBakePath(const Path& path);

} // namespace img

// La symétrie de peinture gardée dans le document : un tracé du panneau Tracés marqué « tracé de symétrie », ou le tracé
// d'un calque. Règles de PhotoCraft (crates/engine-core/src/cmd/symmetry_cmds.rs) : la symétrie se lit toujours dans le
// tracé, elle le suit donc dans ses modifications, son nouveau nom, sa suppression et l'historique.
#pragma once

#include "path.h"
#include "symmetry.h"
#include "transform.h"

#include <functional>
#include <optional>
#include <string>

namespace img {

class Document;

// La symétrie que donne un tracé enregistré. Un tracé créé par le papillon vaut pour les droites entières de ses axes : le
// premier donne le centre (son milieu ; pour le radial, le départ du rayon) et la rotation. Tout autre tracé reflète par
// rapport à lui-même. Rien, avec la raison dans why, s'il ne donne aucun axe.
std::optional<Symmetry> symmetryOfPath(const NamedPath& path, std::string* why = nullptr);
// La symétrie en vigueur dans le document
std::optional<Symmetry> activeSymmetry(const Document& doc);
int activeSymmetryPath(const Document& doc); // le rang de son tracé, ou -1 (aucune, ou celle d'un calque)
// Plus aucune symétrie en vigueur ; les tracés de symétrie restent
void deactivateSymmetry(Document& doc);
// Une symétrie dont le tracé ne donne plus d'axe, ou dont le calque a perdu le sien, prend fin
void dropLostSymmetry(Document& doc);

// Le tracé d'une symétrie droite : chaque axe passe par le centre, coupé à un cadre des trois quarts de la zone de
// travail centré sur lui. Vide si aucun axe ne traverse le cadre.
Path presetPath(const Symmetry& s, int width, int height);
// Le tracé d'un axe courbe, dans le même cadre au centre de la zone de travail : une onde verticale, un cercle, une spirale de
// trois tours, deux droites verticales
Path curvePath(SymmetryCurve curve, int width, int height);
// Le tracé dessine-t-il les axes de cette symétrie droite, dans n'importe quel ordre ?
bool drawsSymmetry(const Symmetry& s, const NamedPath& path);
// La symétrie droite déplacée par m : son centre, et la direction de son premier axe. Les deux axes d'une symétrie à deux
// axes qui ne sont plus d'équerre se partagent l'écart. Rien si un axe s'écrase ou sort des limites.
std::optional<Symmetry> transformedSymmetry(const Symmetry& s, const Affine& m);
// La symétrie droite que dessine un tracé sans courbe d'un PSD : une ligne verticale, horizontale ou diagonale, ou deux
// lignes d'équerre par leur milieu commun
std::optional<SymmetryMode> straightPreset(const Path& path);
// L'application affine que f est au voisinage immédiat du point (x, y) : f elle-même si elle est affine
Affine affineAt(const std::function<std::pair<double, double>(double, double)>& f, double x, double y);
// Après un changement de géométrie du document (f), le tracé de la symétrie before est redessiné si ses axes ne sont plus
// ceux d'une symétrie (taille d'image non proportionnelle)
void redrawSymmetryPath(Document& doc, const std::optional<Symmetry>& before,
                        const std::function<std::pair<double, double>(double, double)>& f, int width, int height);

} // namespace img

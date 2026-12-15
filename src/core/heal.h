// Correction par le domaine des gradients (« Poisson », Pérez, Gangnet et Blake, 2003) : base du Correcteur, du
// Correcteur localisé et de la Pièce (règles de PhotoCraft). Tampons entrelacés w × h × ch de flottants.
#pragma once

#include "blend.h"
#include "layer.h"
#include "mask.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace img {

// Résout Δv = 0 sur les pixels inconnus, avec pour bord les pixels connus de v (multigrille en cascade et
// sur-relaxation). v contient les valeurs connues à l'entrée et la solution à la sortie.
void solveMembrane(int w, int h, const std::vector<uint8_t>& unknown, std::vector<float>& v);

// Clonage sans raccord : hors du masque, dst ; dedans, src plus la membrane qui efface l'écart au bord. Le
// résultat garde la texture de la source et prend la couleur et l'éclairage de la destination.
std::vector<float> seamlessClone(int w, int h, int ch, const std::vector<float>& src, const std::vector<float>& dst, const std::vector<uint8_t>& mask);

// Remplissage par membrane (sans texture) : interpolation harmonique des pixels connus dans le trou.
std::vector<float> membraneFill(int w, int h, int ch, const std::vector<float>& img, const std::vector<uint8_t>& hole);

// Fenêtre d'échantillonnage de Photoshop pour une zone hole : le carré de côté 4·√(max(w, 50)·max(h, 50)) centré
// sur elle, glissé dans canvas (règle de PhotoCraft)
Rect samplingWindow(Rect hole, Rect canvas);

// Proximité : le décalage (dx, dy) dont la couronne autour du trou ressemble le plus à celle du trou (somme des
// carrés des écarts, préférence légère pour les sources proches). Faux si aucune source ne convient.
bool bestOffset(int w, int h, int ch, const std::vector<float>& img, const std::vector<uint8_t>& hole, int ring, int maxRadius, int& dx, int& dy);

// Création de texture : le trou est rempli de blocs pris autour (raccords par coupe minimale)
std::vector<float> synthesize(int w, int h, int ch, const std::vector<float>& img, const std::vector<uint8_t>& hole, int block, uint64_t seed);

// Correcteur localisé (règles de PhotoCraft) : la zone couverte par le trait est remplie sans source (proximité ou
// création de texture), puis fusionnée à son entourage par Poisson. sample : l'image lue (calque d'avant le
// trait, ou toute l'image avec « Échantillonner tous les calques »). Rend la zone modifiée.
enum class SpotType { ContentAware, CreateTexture, ProximityMatch };
Rect spotHeal(Plane& layer, const Plane& before, const Plane& coverage, const std::function<Rgba8(int, int)>& sample, SpotType type, float size,
              BlendMode mode, bool replace, bool keepAlpha, Rect canvas);

// Edition › Remplir › Contenu pris en compte : la sélection est remplie d'après son entourage (fenêtre
// d'échantillonnage de Photoshop), puis posée selon sa couverture, mode et opacité. Rend la zone modifiée.
// adapt : « Adaptation de la couleur » (sinon les pièces sont recopiées telles quelles). alsoSample : zone
// ajoutée à la fenêtre. unusable : pixels où ne rien
// prélever, sans les remplir.
Rect contentAwareFill(Plane& layer, const Mask& selection, Rect canvas, BlendMode mode, float opacity, bool keepAlpha, bool adapt = true,
                      Rect alsoSample = {}, const Mask* unusable = nullptr);

// Pièce d'après le contenu (règles de PhotoCraft) : la sélection est entièrement remplacée d'après son entourage ;
// color (0 à 10) : adaptation des couleurs. sample : l'image lue (vide : le calque). Rend la zone modifiée.
Rect patchFromContent(Plane& layer, const Mask& selection, Rect canvas, int color, bool keepAlpha, const std::function<Rgba8(int, int)>& sample = {});

// Déplacement basé sur le contenu (règles de PhotoCraft) : le contenu de la sélection est posé à (dx, dy) ; une bande
// au bord de la sélection est refaite d'après le nouvel entourage, puis (sauf extend) l'ancienne place est remplie.
// structure (1 à 7) : largeur de la bande (3 et plus : étroite) ; color (0 à 10) : adaptation des couleurs, et
// au-dessus de 5 le milieu suit la luminosité du nouvel entourage. Rend la zone modifiée (vide : rien sur l'image).
struct ContentMove {
    int dx = 0, dy = 0;
    bool extend = false;
    int structure = 4, color = 0;
};
Rect contentAwareMove(Plane& layer, const Mask& selection, Rect canvas, const ContentMove& move, bool keepAlpha,
                      const std::function<Rgba8(int, int)>& sample = {});
int contentMoveBand(int structure, int side); // largeur de la bande pour un contenu de side pixels de côté

// Outil Retirer (règles de PhotoCraft) : la zone peinte (et ce qu'un trait refermé entoure), élargie de deux pixels,
// est remplacée d'après son entourage (fenêtre : les traits plus les trois quarts de leur plus grand côté, 32 à 512
// pixels). Plusieurs traits partent ensemble ; un trait soustrait rend ses pixels à l'image. La sélection limite ce qui
// change, selon sa couverture. layer peut être vide (résultat sur un nouveau calque). Rend la zone modifiée.
struct RemoveArea {
    Plane mask; // alpha du trait
    bool subtract = false;
};
Rect removeStrokes(Plane& layer, const std::vector<RemoveArea>& strokes, const std::function<Rgba8(int, int)>& sample, const Mask& selection,
                   bool keepAlpha, Rect canvas);

// Outil Pièce (règle de PhotoCraft) : la sélection, glissée de (dx, dy). Source : la zone sélectionnée est réparée
// avec la texture de l'endroit où elle a été glissée ; destination : la sélection est dupliquée là et y répare.
// La texture est clonée sans raccord ; une sélection adoucie fond le résultat selon sa couverture. Rend la zone.
Rect patchSelection(Plane& layer, const Mask& selection, Rect canvas, int dx, int dy, bool destination, bool keepAlpha);
// Pièce, « Utiliser le motif » : la sélection est réparée avec source (le motif, lu aux coordonnées du document),
// clonée sans raccord comme une pièce
Rect patchFromSource(Plane& layer, const Mask& selection, Rect canvas, const std::function<Rgba8(int, int)>& source, bool keepAlpha);

// Correcteur (règle de PhotoCraft) : sur la zone couverte par le trait (coverage : alpha du trait peint en blanc,
// opacité et sélection comprises), la source est clonée sans raccord sur before (le calque d'avant le trait), puis
// composée sur before selon mode et la couverture. replace : la source telle quelle, sans correction (mode
// « Remplacer »). keepAlpha : pixels transparents verrouillés. Le résultat est écrit dans layer ; rend la zone.
Rect healStroke(Plane& layer, const Plane& before, const Plane& coverage, const std::function<Rgba8(int, int)>& source, BlendMode mode, bool replace,
                bool keepAlpha, Rect clip);

} // namespace img

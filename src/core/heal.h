// Correction par le domaine des gradients (« Poisson », Pérez, Gangnet et Blake, 2003) : base du Correcteur, du
// Correcteur localisé et de la Pièce (règles de PhotoCraft). Tampons entrelacés w × h × ch de flottants.
#pragma once

#include "blend.h"
#include "contentfill.h"
#include "layer.h"
#include "mask.h"
#include "pixelsource.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace img {

// Résout Δv = 0 sur les pixels inconnus, avec pour bord les pixels connus de v (multigrille en cascade et
// sur-relaxation). v contient les valeurs connues à l'entrée et la solution à la sortie.
void solveMembrane(int w, int h, const std::vector<uint8_t>& unknown, std::vector<float>& v);

// Clonage sans raccord : hors du masque, dst ; dedans, src plus la membrane qui efface l'écart au bord. Le
// résultat garde la texture de la source et prend la couleur et l'éclairage de la destination.
std::vector<float> seamlessClone(int w, int h, int ch, const std::vector<float>& src, const std::vector<float>& dst, const std::vector<uint8_t>& mask);
// La même, pour une source fausse sur une partie du bord : là où elle s'écarte bien plus qu'ailleurs, la destination la remplace
std::vector<float> seamlessCloneTrimmed(int w, int h, int ch, const std::vector<float>& src, const std::vector<float>& dst, const std::vector<uint8_t>& mask);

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
Rect spotHeal(Plane& layer, const Plane& before, const Plane& coverage, const PixelSource& sample, SpotType type, float size,
              BlendMode mode, bool replace, bool keepAlpha, Rect canvas, bool singlePoint = false);

// Edition › Remplir › Contenu pris en compte : la sélection est remplie d'après son entourage (fenêtre
// d'échantillonnage de Photoshop), puis posée selon sa couverture, mode et opacité. Rend la zone modifiée.
// adapt : « Adaptation de la couleur » (sinon les pièces sont recopiées telles quelles). alsoSample : zone
// ajoutée à la fenêtre. unusable : pixels où ne rien
// prélever, sans les remplir. opaque : la zone remplie l'est entièrement, sans rien prendre de la transparence voisine.
Rect contentAwareFill(Plane& layer, const Mask& selection, Rect canvas, BlendMode mode, float opacity, bool keepAlpha, bool adapt = true,
                      Rect alsoSample = {}, const Mask* unusable = nullptr, bool opaque = false, const TurnedSources& turned = {});

// Pièce d'après le contenu (règles de PhotoCraft) : la sélection est entièrement remplacée d'après son entourage ;
// color (0 à 10) : adaptation des couleurs. sample : l'image lue (vide : le calque). Rend la zone modifiée.
Rect patchFromContent(Plane& layer, const Mask& selection, Rect canvas, int color, bool keepAlpha, const PixelSource& sample = {});

// Déplacement basé sur le contenu (règles de PhotoCraft) : le contenu de la sélection est posé à (dx, dy) ; une bande
// au bord de la sélection est refaite d'après le nouvel entourage, puis (sauf extend) l'ancienne place est remplie.
// structure (1 à 7) : largeur de la bande (3 et plus : étroite) ; color (0 à 10) : adaptation des couleurs, et
// au-dessus de 5 le milieu suit la luminosité du nouvel entourage. Rend la zone modifiée (vide : rien sur l'image).
// « Transformer en cas de dépôt » : scaleX et scaleY (%, 1 à 10 000 dans un sens ou dans l'autre ; négatif : symétrie)
// et rotate (degrés, sens horaire, −36 000 à 36 000) mettent le contenu à l'échelle et le tournent autour du centre du
// rectangle de la zone, avant le décalage. Une pièce peut dépasser du bord de l'image : ce qui tombe dehors est perdu.
// margin : ce que les remplissages lisent au plus autour du contenu (512 ; un aperçu en prend moins).
struct ContentMove {
    int dx = 0, dy = 0;
    bool extend = false;
    int structure = 4, color = 0;
    double scaleX = 100, scaleY = 100, rotate = 0;
    int margin = 512;
};
// Pourquoi un déplacement est refusé (PhotoCraft : plan_unchecked, landing, check_lands)
enum class ContentMoveCheck {
    Ok,
    Empty,           // rien de sélectionné sur l'image
    TooLarge,        // rectangle de la zone au-delà de kContentMovePixels
    TransformTooLarge, // rectangle de la zone transformée au-delà de kContentMovePixels
    BadScale,        // échelle hors de 1 à 10 000 % (dans un sens ou dans l'autre)
    BadRotate,       // rotation hors de −36 000 à 36 000 degrés
    NoMove,          // ni décalage ni transformation
    OffCanvas,       // aucun pixel sélectionné ne tombe sur l'image
};
constexpr uint64_t kContentMovePixels = uint64_t{16} << 20; // la plus grande zone (pixels de son rectangle)
ContentMoveCheck checkContentMove(const Mask& selection, Rect canvas, const ContentMove& move);
// En cas d'annulation, la cible reste intacte, même pendant le remplissage de l'ancienne place.
Rect contentAwareMove(Plane& layer, const Mask& selection, Rect canvas, const ContentMove& move, bool keepAlpha,
                      const PixelSource& sample = {}, const std::atomic<bool>* cancel = nullptr);
// Aperçu sur une grille réduite. Vide si les zones de départ et d'arrivée tiennent déjà
// dans le budget ou si la réduction fait disparaître la sélection ou le déplacement.
Rect previewContentMove(Plane& layer, const Mask& selection, Rect canvas, const ContentMove& move, bool keepAlpha,
                        const PixelSource& sample = {}, const std::atomic<bool>* cancel = nullptr, uint64_t maxPixels = 256 * 256);
// La sélection après le déplacement : elle suit le contenu (décalée, ou transformée comme par Sélection ›
// Transformer la sélection), seulement là où il est tombé sur l'image. Vide si rien n'y tombe.
Mask contentMoveSelection(const Mask& selection, Rect canvas, const ContentMove& move);
int contentMoveBand(int structure, int side); // largeur de la bande pour un contenu de side pixels de côté

// Outil Retirer (règles de PhotoCraft) : la zone peinte (et ce qu'un trait refermé entoure), élargie de deux pixels,
// est remplacée d'après son entourage (fenêtre : les traits plus les trois quarts de leur plus grand côté, 32 à 512
// pixels). Plusieurs traits partent ensemble ; un trait soustrait rend ses pixels à l'image. La sélection limite ce qui
// change, selon sa couverture. layer peut être vide (résultat sur un nouveau calque). Rend la zone modifiée.
struct RemoveArea {
    Plane mask; // alpha du trait
    bool subtract = false;
};
Rect removeStrokes(Plane& layer, const std::vector<RemoveArea>& strokes, const PixelSource& sample, const Mask& selection,
                   bool keepAlpha, Rect canvas);
// Le calque a-t-il des pixels à lui partout dans ce que ces traits remplissent et 8 pixels autour ? Sinon le remplissage
// copierait du transparent (PhotoCraft #32979)
bool removalSeesOwnPixels(const Plane& layer, const std::vector<RemoveArea>& strokes, const Mask& selection, Rect canvas);

// Outil Pièce (règle de PhotoCraft) : la sélection, glissée de (dx, dy). Source : la zone sélectionnée est réparée
// avec la texture de l'endroit où elle a été glissée ; destination : la sélection est dupliquée là et y répare.
// La texture est clonée sans raccord ; une sélection adoucie fond le résultat selon sa couverture. Rend la zone.
// previewCells : nombre de cellules visé pour l'aperçu. Zéro donne la réparation exacte.
Rect patchSelection(Plane& layer, const Mask& selection, Rect canvas, int dx, int dy, bool destination, bool keepAlpha, int previewCells = 0);
// Pièce, « Utiliser le motif » : la sélection est réparée avec source (le motif, lu aux coordonnées du document),
// clonée sans raccord comme une pièce
Rect patchFromSource(Plane& layer, const Mask& selection, Rect canvas, const PixelSource& source, bool keepAlpha);

// Correcteur (règle de PhotoCraft) : sur la zone couverte par le trait (coverage : alpha du trait peint en blanc,
// opacité et sélection comprises), la source est clonée sans raccord sur before (le calque d'avant le trait), puis
// composée sur before selon mode et la couverture. replace : la source telle quelle, sans correction (mode
// « Remplacer »). keepAlpha : pixels transparents verrouillés. Le résultat est écrit dans layer ; rend la zone.
// previewCells borne la grille du raccord pendant le geste. Zéro donne la réparation exacte.
Rect healStroke(Plane& layer, const Plane& before, const Plane& coverage, const PixelSource& source, BlendMode mode, bool replace,
                bool keepAlpha, Rect clip, int previewCells = 0);
// Aperçu du motif : une zone qui passe d'un bord de canvas à l'autre se raccorde d'un seul tenant (PhotoCraft #8883)
Rect healStrokeWrapped(Plane& layer, const Plane& before, const Plane& coverage, const PixelSource& source, BlendMode mode, bool replace,
                       bool keepAlpha, Rect canvas, Rect clip, int previewCells = 0);

// Edition › Remplissage d'après le contenu… (règles de PhotoCraft, cmd/edit_menu_cmds/content_aware.rs) : ce que
// l'espace de travail demande. La zone de remplissage est la sélection, puis les retouches du Lasso dans l'ordre ; la zone
// d'échantillonnage part de l'option (Automatique : ce qui ressemble à l'entourage dans la fenêtre d'échantillonnage ;
// Rectangulaire : toute la fenêtre ; Personnalisée : rien), puis les traits de la Brosse d'échantillonnage, sans les
// pixels transparents de l'image lue.
enum class CafSampling : uint8_t { Auto, Rectangular, Custom };
struct CafFillEdit {
    enum class Op : uint8_t { New, Add, Subtract, Intersect, Expand, Contract };
    Op op = Op::Add;
    std::vector<std::array<double, 2>> points; // le polygone du Lasso
    int by = 0;                                // Dilater, Contracter : 1 à 100 pixels
    float feather = 0;                         // Lasso : rayon du contour progressif, en pixels
    bool antialias = false;
    bool operator==(const CafFillEdit&) const = default;
};
struct CafRequest {
    CafSampling sampling = CafSampling::Auto;
    ColorAdaptation color = ColorAdaptation::Default;
    RotationAdaptation rotation = RotationAdaptation::None;
    bool scale = false, mirror = false;
    std::vector<CafFillEdit> edits;
    std::vector<SamplingStroke> strokes;
};
// Le plan d'un remplissage, sur le rectangle rect (la fenêtre, plus les traits qui ajoutent au-delà)
struct CafPlan {
    Rect rect, window;
    int ch = 4;
    std::vector<float> img;     // ce qui est lu : le calque, ou l'image visible avec Échantillonner tous les calques
    std::vector<float> layerPx; // les pixels du calque quand ils diffèrent de img (sinon vide)
    std::vector<float> cover;   // couverture du remplissage, lissage et contour progressif compris
    std::vector<uint8_t> hole, base, source; // zone de remplissage ; zone de l'option ; zone d'échantillonnage finale
    ContentFillOptions opts;
    const std::vector<float>& layerPixels() const { return layerPx.empty() ? img : layerPx; }
    bool hasSource() const;
};
// La phrase de PhotoCraft quand la zone d'échantillonnage n'a rien hors de la zone de remplissage
extern const char* const kCafNothingToSample;
// sample : l'image visible (Échantillonner tous les calques), sinon vide ; strokes : faux pour la zone de l'option seule
std::optional<CafPlan> contentAwarePlan(const Plane& layer, const PixelSource& sample, const Mask& selection, Rect canvas, const CafRequest& request,
                                        std::string* error = nullptr, const std::atomic<bool>* cancel = nullptr, bool strokes = true);
// Le remplissage du plan (vide : annulé), puis son écriture sur target, dosée par la couverture ; rend la zone modifiée
std::vector<float> contentAwareFilled(const CafPlan& plan, const std::atomic<bool>* cancel = nullptr, const FillProgress& progress = {});
Rect writeContentAwareFill(Plane& target, const CafPlan& plan, const std::vector<float>& filled, bool keepAlpha = false);
// Supprimer et remplir la sélection : les pixels vides ne servent pas de source (faux s'il n'en reste aucun), et le
// remplissage garde l'opacité de l'entourage quand plus de 7/8 des pixels à 8 px du trou la partagent (PhotoCraft #20157)
bool prepareDeleteAndFill(CafPlan& plan, std::optional<float>& alpha);
void setFilledAlpha(const CafPlan& plan, std::vector<float>& filled, float alpha);

} // namespace img

// Objets dynamiques (Calque › Objets dynamiques) : un calque dont les pixels sont le rendu d'un document imbriqué,
// son contenu, placé dans le document par une suite de transformations. Le contenu ne change pas quand on
// transforme le calque : chaque transformation est refaite depuis lui, sans perte (modèle de PhotoCraft,
// crates/doc/src/lib.rs SmartObject et crates/engine-core/src/cmd/smart_cmds).
//
// Le contenu est partagé entre les copies du calque (Dupliquer le calque) : modifier le contenu change toutes les
// occurrences qui ont le même contentsId ; Nouvel objet dynamique par Copier en donne un nouveau.
#pragma once

#include "document.h"
#include "filter.h"
#include "mockup.h"
#include "perspective.h"
#include "stack.h"
#include "transform.h"
#include "warp.h"

#include <array>
#include <concepts>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace img {

uint64_t newContentsId();

// Le filtre lit les pixels dans toute la zone de travail. Les épingles se rapportent au contenu
// de l’objet placé avant le premier filtre, même quand les filtres précédents en étendent les bords.
struct FilterArea : Rect {
    Rect content;
    Rect canvas; // les lumières restent relatives au document, même si le calque en dépasse
    FilterArea(Rect extent, Rect placed = {}, Rect page = {}) : Rect(extent), content(placed), canvas(page.empty() ? extent : page) {}
};
using PlaneFilter = std::function<Rect(Plane&, const FilterArea&, const Mask&)>;

// Le calcul d'un filtre dynamique. Son numéro, neuf à chaque calcul posé, suit ses copies : le même numéro, c'est le même calcul
class SmartCalculation : public PlaneFilter {
public:
    SmartCalculation() = default;
    template <class F>
        requires(std::constructible_from<PlaneFilter, F> && !std::derived_from<std::remove_cvref_t<F>, SmartCalculation>)
    SmartCalculation(F&& f) : PlaneFilter(std::forward<F>(f)), id_(*this ? newId() : 0)
    {
    }
    uint64_t id() const { return id_; } // 0 : aucun

private:
    static uint64_t newId();
    uint64_t id_ = 0;
};

// Filtre dynamique : un filtre du menu Filtre posé sur un objet dynamique, refait à chaque rendu (Photoshop). Les
// réglages sont ceux de sa boîte de dialogue, relevés dans l'ordre des champs : l'interface reconstruit le calcul
// (fn) d'après la commande et ces réglages. Options de fusion : le résultat du filtre fondu sur ce qu'il a reçu.
struct SmartFilter {
    std::string command;             // commande de menu (« filter.blur.gaussianBlur »)
    std::string name;                // nom affiché (« Flou gaussien »)
    std::vector<std::string> values; // réglages de la boîte de dialogue (vide : filtre sans réglage)
    BlendMode blend = BlendMode::Normal;
    uint8_t opacity = 255;
    bool visible = true;
    // Le calcul, comme une commande du menu Filtre sur un calque : pixels, zone de travail, sélection (vide : tout) ;
    // vide : filtre ignoré au rendu
    SmartCalculation fn;
    // Calque › Convertir en maquette : la Dispersion de la maquette et son ombrage (core/mockup.h), calculés ici sans fn
    std::shared_ptr<const Mockup> mockup;
    std::optional<Displacement> displacement; // carte incorporée, indépendante du fichier ou du document d’origine
    bool sameSettings(const SmartFilter& o) const
    {
        const bool sameMockup = mockup == o.mockup || (mockup && o.mockup && mockup->sameSettings(*o.mockup));
        return command == o.command && name == o.name && values == o.values && blend == o.blend && opacity == o.opacity && visible == o.visible &&
               sameMockup && displacement == o.displacement;
    }
};

// Fluidité, Grand-angle adaptatif, les rendus Flamme, Cadre et Arbre, la marionnette et la perspective se règlent à une place du document : ils suivent l'objet
// quand il se déplace, sans quoi le prochain rendu les ferait sauter. Ce déplacement (pixels entiers) depuis le réglage est
// gardé avec leurs réglages (« x:moved=dx,dy »)
bool followsMoves(const SmartFilter& f);
std::array<int, 2> filterMove(const std::vector<std::string>& values);
void moveFilter(std::vector<std::string>& values, int dx, int dy); // un déplacement de plus
// La boîte d'un de ces filtres peut s'ouvrir à la place gardée : pas un cadre démesuré d'un fichier abîmé ou d'un objet emmené très
// loin, qui remplirait la mémoire
bool workableFrame(const Rect& frame, const Rect& canvas);
// Les réglages du filtre index de l'objet l, déplacement en cours compris
std::vector<std::string> smartFilterValues(const Layer& l, int index);

// Lors de la dernière lecture du fichier. Les anciens documents ne gardent que les millisecondes.
struct LinkedFileStamp {
    int64_t milliseconds = 0;
    int64_t size = -1;
    uint32_t nanosecondsWithinMs = 0;

    bool operator==(const LinkedFileStamp&) const = default;
    bool matches(const LinkedFileStamp& disk) const
    {
        return size < 0 ? milliseconds == disk.milliseconds : *this == disk;
    }
};

struct RawSource;
struct SmartObject {
    // Le contenu est le rendu courant. La source RAW incorporée reste indépendante du fichier sur disque.
    std::shared_ptr<const RawSource> raw;
    std::shared_ptr<const Document> contents;
    uint64_t contentsId = newContentsId();
    std::string fileName; // nom du contenu (« Calque 1.imagine ») : titre de Modifier le contenu, nom proposé à l'export
    // Objet lié (Importer et lier, Convertir en objet lié) : le fichier dont le contenu est relu ; vide : incorporé
    std::string linkedPath;
    LinkedFileStamp linkedStamp;
    // Un lien lu dans un PSD n'est jamais surveillé ni ouvert avant la réédition du lien.
    bool pendingLink = false;
    bool linked() const { return pendingLink || !linkedPath.empty(); }
    // Du contenu (son pixel (0, 0) à l'origine) vers le document, dans l'ordre : homographies (une transformation
    // affine en est une) et déformations (coordonnées du document au moment où elles ont été faites)
    std::vector<std::variant<Homography, Warp>> steps;
    // Le profil du document qui porte l'objet : le contenu y est converti à chaque rendu (PhotoCraft #23742). nullptr : inconnu, les
    // valeurs du contenu servent telles quelles
    IccProfilePtr hostProfile;
    // Position du calque au dernier rendu : un déplacement entier du calque (outil Déplacement, recadrage…) décale
    // le placement d'autant sans rien recalculer
    int originX = 0, originY = 0;
    std::optional<Resample> method; // choix explicite (Propriétés) : il l'emporte sur la préférence Interpolation de l'image
    // La préférence (drawnWith) avec laquelle l'objet a été dessiné à neuf (transformé, contenu enregistré) pour la dernière fois. Les autres
    // rendus la reprennent : la changer ensuite ne touche pas aux pixels (PhotoCraft #28338).
    std::optional<Resample> drawn;
    Resample sampling() const { return method ? *method : drawn.value_or(Resample::Bicubic); }
    std::optional<StackStat> stackMode; // Mode d'empilement : les calques du contenu combinés pixel par pixel
    // Filtres dynamiques, du premier appliqué au dernier ; tous désactivés par Désactiver les filtres dynamiques
    std::vector<SmartFilter> filters;
    bool filtersEnabled = true;
    // Masque filtrant (coordonnées du document, comme un masque de fusion) : là où il est noir, les filtres ne
    // s'appliquent pas. Il suit les déplacements entiers de l'objet.
    std::optional<LayerMask> filterMask;
    // Zone de travail du document : les filtres travaillent sur elle et sur l'objet (les bords de l'image se
    // prolongent au-delà, comme pour un calque ; règle de PhotoCraft)
    Rect filterCanvas;
};

// Les pixels du contenu (sa zone de travail, l'origine en (0, 0)), ou leur combinaison par le mode d'empilement ;
// gardés en cache pour les rendus suivants
// host : le format du document qui porte l'objet (nullptr : RVB 8 bits) ; l'image y est convertie
Layer smartContentsImage(const SmartObject& sm, const std::shared_ptr<const DocumentColor>& host = nullptr);
// Dit à chaque objet dynamique le profil de doc, qui a pu changer ; à appeler avant qu'un rendu en dépende
void adoptSmartProfiles(Document& doc);
// Oublie l'image gardée d'un contenu : la prochaine demande la recalcule. Rend ce qu'elle tenait, à libérer
std::vector<std::shared_ptr<const void>> forgetSmartContents(const std::vector<const Document*>& contents);
// L'objet placé et le résultat de chacun de ses filtres sont gardés : changer un filtre ne refait que lui et les suivants (PhotoCraft,
// stack_cache). Les plus anciens partent au-delà de smartStageBudget, ou avec leur contenu
size_t smartStageBytes();
size_t smartStageBudget(std::optional<size_t> set = {}); // set : pour les essais ; rend l'ancien
uint64_t smartFiltersRun(); // combien de filtres dynamiques ont été calculés
// Oublie ces résultats, ou seulement (unused) ceux dont l'objet n'existe plus. Rend ce qu'ils tenaient, à libérer
std::vector<std::shared_ptr<const void>> forgetSmartStages(bool unused = false);
// Les calques que combine un Mode d'empilement : les visibles du niveau supérieur, ou de l'unique groupe (PhotoCraft #770)
std::vector<int> stackFrames(const Document& doc);
// L'image d'un document entier, au format host
TileBuffer flattenedFor(const Document& doc, const std::shared_ptr<const DocumentColor>& host);
// Recalcule les pixels du calque, au format que porte leur tampon, depuis son contenu et son placement (le décalage entier depuis le dernier rendu
// est ajouté au placement)
void renderSmartObject(Layer& l);
// L'objet dynamique sans ses filtres dynamiques, tel que l'aperçu de Transformation manuelle le montre (PhotoCraft #21137) ;
// rien s'il n'en montre aucun, ou si sa source est vide
std::optional<Layer> withoutSmartFilters(const Layer& l);
// Propriétés › Objet dynamique : seuls les trois modes du placement sont admis. Un filtre visible
// impossible à recalculer doit conserver son rendu en cache.
bool canSetSmartInterpolation(const Layer& l);
// Les filtres visibles que le rendu ignore, faute de savoir les calculer : leurs noms
std::vector<std::string> skippedSmartFilters(const Layer& l);
bool setSmartInterpolation(Layer& l, Resample method);
// Ajoute une transformation au placement et refait le rendu ; faux si le calque n'est pas un objet dynamique
// preference : l'interpolation de l'image des Préférences, avec laquelle il est dessiné à neuf sauf choix explicite (vide :
// il garde celle de son dernier dessin). Celui qu'un filtre non pris en charge empêche de refaire garde ses pixels, transformés
// (PhotoCraft, transform_by_map)
// Un filtre visible que seul le fichier d'origine savait calculer : son effet n'est que dans les pixels gardés
const SmartFilter* keptFilter(const SmartObject& sm);
bool transformSmartObject(Layer& l, const Homography& h, std::optional<Rect> clip = {}, std::optional<Resample> preference = {});
bool warpSmartObject(Layer& l, const Warp& w, Resample masks = Resample::Bicubic); // masks : celle du masque filtrant, qui suit
// La dernière déformation enregistrée de l'objet, rouverte pour être modifiée (PhotoCraft, smart_warp_doc_space) : la
// grille est dans le document. Sous un placement qui ne fait qu'agrandir et déplacer, un style et un cylindre gardent
// leurs réglages, et warp.bounds est la boîte placée. Sous un autre (overSource), la grille est une grille libre et
// warp.bounds reste la boîte d'avant le placement ; box est alors le cadre droit de la boîte placée. Mais la grille fine
// qu'un PSD garde d'une déformation faite sur l'objet tourné redevient la grille régulière d'origine, jusqu'à 5 × 5, sur
// la boîte droite où elle a été faite, retrouvée par le cadre que le fichier en garde, ou à défaut celle de ses pixels
// (PhotoCraft even_grid et warped_box, #10325, #27072).
struct StoredWarp {
    Warp warp;
    Box box{};
    bool overSource = false;
    Layer flat; // l'objet sans cette déformation : les pixels que warp déforme
    BezierMesh plain; // la grille sans modification, aux carreaux de warp, là où le placement la pose (PhotoCraft #27835)
};
std::optional<StoredWarp> storedWarp(const Layer& l);
// Remplace cette déformation par w, ou la retire si w est plane ; le placement reste (PhotoCraft #27783)
bool replaceStoredWarp(Layer& l, const Warp& w, bool overSource);
// Calque › Objets dynamiques › Réinitialiser la transformation : le contenu à 100 %, sans rotation, inclinaison,
// torsion, perspective ni déformation, centré sur le centre des quatre coins de l'objet (règle de PhotoCraft)
bool resetSmartTransform(Layer& l);
// Le placement est-il déjà à 100 % (un simple déplacement) ?
bool smartTransformIsIdentity(const Layer& l);
// Le placement du contenu dans le document en une homographie ; vide s'il passe par une déformation
std::optional<Homography> smartPose(const Layer& l);
// Du placement de from à celui de to, quand ce n'est qu'un déplacement en pixels entiers ; vide si l'échelle, la rotation ou une
// déformation diffèrent
std::optional<std::array<int, 2>> smartShift(const Layer& from, const Layer& to);
// La méthode avec laquelle un objet dynamique se dessine dans un document de ce format (nul : RVB 8 bits) : les variantes du
// bicubique n'y sont connues qu'en RVB à 8 et 16 bits, ailleurs elles valent le Bicubique (PhotoCraft #28339)
Resample placementMethod(Resample method, const DocumentColor* host);
// Le placement avec lequel une variante du bicubique dessine un objet seulement agrandi, réduit et déplacé par h : les bords de
// source arrondis aux pixels entiers, l'image remplissant exactement cette boîte. Vide pour les autres méthodes, une rotation, une
// symétrie, un simple déplacement ou une boîte plus mince qu'un pixel
std::optional<Homography> snappedPlacement(const Rect& source, const Homography& h, Resample method);
// Transformation manuelle de tout un objet dynamique : son placement, puis ses masques (de fusion et vectoriel liés, masque
// filtrant), avec la méthode qui le dessine et jusque sur la boîte de pixels entiers où il se dessine. Faux si ce n'en est pas un
bool transformSmartLayer(Layer& l, const Homography& h, std::optional<Resample> preference);
// L'homographie d'une application affine donnée par l'image de trois points
Homography homographyOf(const Affine& m);

// Change les filtres dynamiques (et le masque filtrant) de l'objet dynamique du calque l par edit, puis refait le
// rendu ; canvas : la zone de travail du document. Faux si le calque n'est pas un objet dynamique.
bool editSmartFilters(Layer& l, const Rect& canvas, const std::function<void(SmartObject&)>& edit);
// La même chose sans refaire le rendu, qui reste à demander à renderSmartObject
bool changeSmartFilters(Layer& l, const Rect& canvas, const std::function<void(SmartObject&)>& edit);
// Les filtres dynamiques de l'objet appliqués aux pixels placés (placed), dosés par le masque filtrant
void applySmartFilters(Layer& placed, const SmartObject& sm);
// Le masque filtrant (présent) de l'objet là où il est à présent : il suit un déplacement que le rendu n'a pas encore repris
LayerMask placedFilterMask(const Layer& l);
// Taille de l'image, rotation, symétrie et recadrage en perspective emportent le masque filtrant, qui est dans les coordonnées du
// document (PhotoCraft #3195) : map le change, avant que l'objet soit transformé. Sans nouveau rendu
void mapFilterMask(Layer& l, const std::function<void(LayerMask&)>& map);
// L'objet dynamique du calque l et le résultat de ses filtres, gardés pendant qu'on peint son masque filtrant : chaque trait ne
// dose alors que ce qu'il a changé, sans refaire les filtres. Les pixels rendus sont ceux d'editSmartFilters
class FilterMaskRender {
public:
    FilterMaskRender(const Layer& l, const Rect& canvas); // prend l'objet sans rien calculer
    // l porte le même objet, au même endroit, avec les mêmes filtres : seul son masque filtrant a pu changer
    bool fits(const Layer& l, const Rect& canvas) const;
    void prepare(); // le calcul des filtres : une fois, dans n'importe quel fil, avant tout appel à render
    // Le calque l, son masque filtrant remplacé par mask. Les tuiles que mask ne change pas sont celles du rendu précédent. Un appel à la fois
    Layer render(Layer l, LayerMask mask);
    // Pendant un trait : la partie area du calque l, dont l'image est un rendu de cet objet, dosée par mask. Le prochain render n'en
    // dépend pas. Rend la partie refaite
    Rect show(Layer& l, const LayerMask& mask, const Rect& area) const;

private:
    Layer object_;                 // l'objet, placement replié ; jusqu'à prepare, avec son image et son masque
    std::optional<Plane> without_; // avant les filtres ; rien si aucun ne s'applique
    Plane with_;                   // après tous les filtres, sans masque
    Rect area_;
    LayerMask mask_{255}; // dernier masque rendu, et son image
    TileBuffer shown_;
    void mix(const LayerMask& mask);
};
// Calcul d'un filtre dynamique lu dans un fichier (sans fn), donné par l'interface d'après sa commande et ses réglages
void setSmartFilterResolver(std::function<PlaneFilter(const SmartFilter&)> resolver);
// Demande une fois pour toutes le calcul des filtres visibles qui n'en ont pas : le rendu peut ensuite se faire dans un autre
// fil, sans interroger l'interface. Faux si l'un d'eux reste sans calcul
bool resolveSmartFilters(SmartObject& sm);

// Calque › Objets dynamiques › Convertir en objet dynamique : les blocs sélectionnés (ou le calque actif) deviennent
// un objet dynamique, à la place du plus haut. Un calque seul garde dans le contenu son masque, son style et son
// fond ; l'objet prend sa visibilité, son opacité, son mode, son écrêtage, sa couleur et ses verrous. L'arrière-plan
// devient « Calque 0 ». Le contenu est recadré sur ce qui est visible. Faux si rien n'est visible (règle de
// PhotoCraft : « le calque est vide »). foldPresentation (la commande du menu) : l'opacité et le mode d'un calque seul
// restent dans le contenu et l'objet passe à 100 % avec ce mode (PhotoCraft #18463) ; les cadres gardent l'ancienne règle.
// keepEmpty : des calques sans rien de visible font un objet vide au contenu du canevas, à peindre plus tard (PhotoCraft #19479).
bool convertToSmartObject(Document& doc, const std::string& backgroundName = "Calque 0", bool foldPresentation = false, bool keepEmpty = false);
// Calque › Objets dynamiques › Convertir en calques : les calques du contenu reviennent dans le document à la place
// de l'objet, au placement de l'objet ; plusieurs calques vont dans un groupe du nom de l'objet. Un placement
// autre qu'un déplacement transforme chaque calque. Rend l'index du calque (ou groupe) obtenu, -1 sinon. keepFilters :
// les filtres dynamiques entrent dans les pixels quand le contenu n'a qu'un calque ; discarded compte les filtres perdus.
// retainTransform faux (PhotoCraft #18468) : le contenu d'un objet mis à l'échelle, tourné, incliné ou déformé garde sa
// taille, droit, centré sur la moyenne des quatre coins placés. Objet déformé, que PhotoCraft refuse : avec retainTransform,
// un contenu d'un seul calque devient ses pixels déformés, sans les filtres, et plusieurs calques sont refusés (-1) ; sans,
// les calques reviennent droits, centrés sur l'objet (Adobe : les transformations sont abandonnées).
// groupName : le nom du groupe, où « %1 » est celui de l'objet (PhotoCraft #18467).
int convertSmartToLayers(Document& doc, int i, bool keepFilters = false, int* discarded = nullptr, bool retainTransform = true, const std::string& groupName = "%1");
// Convertir en profil › « Aplatir les objets dynamiques » : chacun devient ses pixels affichés ; faux s'il n'y en a pas
bool rasterizeSmartObjects(Document& doc);
// La même chose pour tous les objets dynamiques sélectionnés (ou le calque actif), d'un coup ; faux : rien n'a changé.
// dropWarp : un objet déformé de plusieurs calques se convertit sans sa déformation au lieu d'être refusé
bool convertSelectedSmartToLayers(Document& doc, bool keepFilters, int* discarded = nullptr, bool retainTransform = true, bool dropWarp = false,
                                  const std::string& groupName = "%1");
// Le placement de l'objet fait plus que le déplacer (échelle, rotation, inclinaison, perspective) : Convertir en calques
// demande s'il faut garder la transformation. Faux pour un objet déformé ou sans contenu.
bool placementTransforms(const Layer& l);
bool placementWarps(const Layer& l);   // l'objet est déformé
bool loneSmartContents(const Layer& l); // le contenu n'a qu'un calque
// Le contenu c remplace celui de toutes les occurrences de contentsId (Modifier le contenu puis Enregistrer,
// Remplacer le contenu) ; keepPlacement : le placement est gardé tel quel (sinon, un nouveau contenu d'une autre taille
// est étiré au cadre de l'ancien, qui garde sa position, sa rotation et sa taille). Rend le nombre d'occurrences changées.
int replaceSmartContents(Document& doc, uint64_t contentsId, std::shared_ptr<const Document> c, bool keepPlacement = true, std::optional<Resample> preference = {});
// Un objet dynamique du document entier contents (Ouvrir en tant qu'objet dynamique, Importer et incorporer), nommé
// name, pour un document au format host (nullptr : RVB 8 bits), placé par placement (identité : à 100 %, en (0, 0)) ; linkedPath : objet lié à ce fichier
Layer smartLayerFromDocument(Document contents, const std::string& name, const std::string& fileName, const Homography& placement = {},
                             const std::string& linkedPath = {}, LinkedFileStamp linkedStamp = {}, const DocumentColor* host = nullptr);
// Les objets dynamiques liés au fichier path reprennent le contenu c, lu à la date stamp
int relinkSmartObjects(Document& doc, const std::string& path, std::shared_ptr<const Document> c, LinkedFileStamp stamp = {});

} // namespace img

// Document : une pile de calques (index 0 = calque du bas) et le calque actif.
//
// Les groupes restent dans la pile plate, comme dans un PSD : un groupe est une entrée sans pixels dont les
// enfants sont les entrées juste en dessous, d'une profondeur de plus (Layer::depth). Un calque et ses
// descendants forment un bloc contigu [subtreeStart(i), i].
#pragma once

#include "measure.h"
#include "nativepixels.h"
#include "channels.h"
#include "effects.h"
#include "gps.h"
#include "layer.h"
#include "layercomps.h"
#include "textmetadata.h"
#include "textstyles.h"
#include "slices.h"
#include "variables.h"
#include "video.h"

#include <optional>
#include "path.h"
#include "mask.h"

#include <array>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace img {

namespace psd {
struct DocumentData; // psd/psddata.h
}

// Cadre d'un calque de remplissage (le document, ou la zone que montre son masque avec « Aligner sur le
// calque ») ; pixellisation : le calque devient un calque de pixels sur tout le document
Rect fillFrame(const Layer& l, Rect canvas);
// Calque de remplissage Motif : le coin d'où partent ses carreaux (celui du cadre avec « Lier au calque », sinon
// l'origine du document) ; vide pour un autre calque
std::optional<std::array<int, 2>> patternAnchor(const Layer& l, Rect canvas);
// Ce que le masque de fusion qui cache tout ailleurs déplace le coin du cadre d'un remplissage de motif lié : un PSD mesure
// la phase sans ce masque (PhotoCraft #19990)
std::array<float, 2> maskPhaseShift(const Layer& l, Rect canvas);
// Après un changement du cadre sans déplacement (masque supprimé, désactivé ou réactivé, « Lier au calque »), la phase
// passe de l'ancien coin before au nouveau : les carreaux restent en place (PhotoCraft #19912)
void keepPatternTiles(Layer& l, std::optional<std::array<int, 2>> before, Rect canvas);
void rasterizeFill(Layer& l, Rect canvas, std::optional<Rect> area = {}); // area : cette partie seule, dans le même cadre
// Le contenu d'un calque de remplissage sur r, en valeurs normalisées du document (couleurs, puis alpha droit)
void fillNative(const Layer& l, Rect canvas, const DocumentColor& c, Rect r, float* out);
// Le masque vectoriel appliqué aux pixels (applyVectorMask), puis le contour d'un calque de forme peint par-dessus.
// Un contour de plus de 64 millions de pixels se limite à canvas
void rasterizeShapeStroke(Layer& l, Rect canvas);

class Document;
// Fichier › Scripts (règles de PhotoCraft). « Supprimer tous les calques vides » : calques de pixels sans pixel
// visible ni masque, groupes dont tout le contenu est vide ; la pile garde au moins un calque, les calques
// écrêtés sur un calque supprimé sont libérés. Rend le nombre de calques supprimés.
int deleteEmptyLayers(Document& doc);
// Les tracés, les annotations et les repères de comptage suivent un changement de géométrie du document : f donne
// la nouvelle position d'un point du document. f est affine, sinon projection en donne l'homographie (Document::fromOpened)
void mapDocumentPoints(Document& doc, const std::function<std::pair<double, double>(double, double)>& f,
                       const std::optional<std::array<double, 9>>& projection = {});
// « Aplatir tous les masques » : le masque activé de chaque calque de pixels est appliqué à ses pixels (les
// masques désactivés et ceux des autres calques restent). Rend le nombre de masques aplatis.
int flattenAllMasks(Document& doc);

// Outil Comptage : un groupe de repères numérotés (couleur, taille du repère 1 à 10 et de l'étiquette 8 à 72, en
// pixels d'écran), gardé dans le document et dans l'historique, comme dans Photoshop. Les valeurs de départ sont celles du premier groupe ; un
// nouveau groupe reprend ensuite celles de la dernière modification
struct CountGroup {
    std::string name;
    ToolColor color{151, 251, 253, 255};
    int markerSize = 2, labelSize = 8;
    bool visible = true;
    std::vector<PointF> points;
    bool operator==(const CountGroup&) const = default;
};

// Repère de règle (Affichage › Repères), en pixels du document ; une couleur propre (Nouveau repère… › Couleur),
// sinon celle des préférences
struct Guide {
    bool vertical = false;
    double position = 0;
    std::optional<Rgba8> color;
    bool operator==(const Guide&) const = default;
};

// Outil Annotation : une note (auteur, couleur de l'icône, texte), posée par le coin haut gauche de son icône
struct Note {
    std::string author;
    Rgba8 color{255, 255, 130, 255}; // jaune pâle de Photoshop
    std::string text;
    PointF position{};
    bool operator==(const Note&) const = default;
};
// Fichier › Importation › Annotations… (règle de PhotoCraft) : les positions sont multipliées par hauteur de la zone de
// travail / hauteur de la source (un seul facteur, sans bornage ni arrondi). Rend vrai si une annotation tombe hors de la
// zone de travail ; faux et rien de changé si la source n'a pas de hauteur.
bool placeNotes(std::vector<Note>& notes, int width, int height, double sourceHeight, bool& outside);

class Document {
public:
    Document() = default;
    // Fichier › Informations, catégorie Élémentaire. Hors de l'historique, comme dans Photoshop.
    struct FileInfo {
        std::string title, author, authorTitle, description, keywords; // mots-clés séparés par « ; »
        int copyrightStatus = 0;                                       // 0 : inconnu, 1 : protégé, 2 : domaine public
        std::string copyright, copyrightUrl;
        bool empty() const
        {
            return title.empty() && author.empty() && authorTitle.empty() && description.empty() && keywords.empty() && copyrightStatus == 0 &&
                   copyright.empty() && copyrightUrl.empty();
        }
        bool operator==(const FileInfo&) const = default;
    };
    FileInfo info;
    std::string xmp;   // le paquet XMP du fichier, gardé tel quel ; info y est réécrit à l'enregistrement (xmp.h)
    std::shared_ptr<const std::vector<uint8_t>> exif; // le bloc EXIF de la photo, tel quel ; remis dans le fichier enregistré (exif.h)
    GpsRows gps;       // Fichier › Informations, Données GPS : lues à l'ouverture, seulement montrées
    CameraRows camera; // de même, Données de l'appareil photo
    TextMetadata textMetadata; // en-têtes FITS et DPX, textes d'un PNG (pngtext.h)
    // Qualité estimée du JPEG à l'ouverture, sur l'échelle 1 à 100 du codeur. Zéro si elle est inconnue.
    int sourceJpegQuality = 0;
    int sourceWebpQuality = -1; // de même pour un WebP : 0 à 99 avec perte, 100 sans perte ; -1 : pas un WebP
    // PSD ouvert ou enregistré : son fichier a la vraie image fusionnée ; Fichier › Enregistrer la garde ou s'en passe comme lui, quelle
    // que soit la préférence, que suit un fichier inconnu ou un PSB (PhotoCraft #28449)
    std::optional<bool> psdMerged;
    int pngStereo = -1; // bloc sTER du PNG ouvert : 0 vues côte à côte, 1 l'une sur l'autre ; -1 : aucun
    std::vector<Note> notes;
    // Panneau Tracés : les tracés enregistrés et le tracé de travail ; activePath : le tracé choisi (-1 : aucun)
    std::vector<NamedPath> paths;
    int activePath = -1;
    // Le calque dont le tracé (forme ou masque vectoriel) est la symétrie de peinture ; 0 : aucun. Comme dans PhotoCraft,
    // elle suit l'historique ; propre à Imagine, elle est aussi gardée dans le .imagine, comme celle d'un tracé du panneau
    uint64_t symmetryLayer = 0;
    std::vector<CountGroup> countGroups;
    // Tranches utilisateur et d'après un calque, dans l'ordre d'empilement (les dernières au-dessus)
    std::vector<Slice> slices;
    std::vector<Guide> guides;
    LayerComps comps; // panneau Compositions de calques
    TextStyles textStyles; // panneaux Styles de caractères et de paragraphes
    std::vector<AlphaChannel> channels;              // couches alpha (panneau Couches)
    std::array<bool, 4> colorShown{true, true, true, true}; // œil des couches de couleur (Rouge, Vert, Bleu ; CMJN : quatre)
    // Masque de fusion du calque actif à l'affichage (Photoshop) : 0 l'image, 1 le masque seul en gris (Alt + clic
    // sur sa vignette), 2 en surimpression (touche « \ », Alt + Maj + clic)
    int maskView = 0;
    // Masques composés : l'identifiant de celui que visent la peinture, les commandes et l'affichage sur le calque actif ; le
    // premier si le calque n'a pas ce masque. Hors de l'historique et du fichier, comme maskView
    uint64_t maskChoice = 0;
    // Multicouche à une seule couche alpha, en mode Masque : elle est la cible, donc montrée en gris et non en couleur. Hors de
    // l'historique et du fichier
    bool alphaPicture = false;
    int chosenMaskIndex() const;           // 0 sans masque
    const LayerMask* chosenMask() const;   // nullptr sans masque
    LayerMask* chosenMask();
    // Points de l'outil Échantillonnage de couleur (pixels du document) : gardés dans le fichier comme dans
    // Photoshop (ressource des PSD), hors de l'historique
    // x, y, lecture du panneau Informations : le mode, plus kSamplerRange fois l'échelle (0 : 8 bits, 1 : 16 bits, 2 : 32 bits)
    std::vector<std::array<int, 3>> samplers;
    static constexpr int kSamplerRange = 16, kSamplerModes = 11, kSamplerRanges = 3;
    // Ligne de l'outil Règle (pixels du document) : début, fin et, avec un rapporteur, le bout du second bras.
    // Gardée dans le fichier ; la poser ou la déplacer ne fait pas d'étape (règle de PhotoCraft)
    struct RulerLine {
        double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
        bool protractor = false;
        double px = 0, py = 0;
        bool operator==(const RulerLine&) const = default;
    };
    std::optional<RulerLine> ruler;
    // Le repère où la règle est placée : il change avec la géométrie du document. Les états d'un même repère ont tous la même
    // règle (History::updateRuler), et Annuler n'en rend une autre qu'en changeant de repère
    uint64_t rulerFrame = 0;
    void newRulerFrame();
    // Point zéro des règles, en pixels du document : les règles, la grille et les positions du panneau Informations comptent
    // depuis lui. Gardé dans le fichier, hors de l'historique (PhotoCraft #2955, #19589)
    static constexpr double kMaxRulerZero = 1e7;
    std::array<double, 2> rulerZero{0, 0};
    // « Options d'affichage du masque de fusion » : couleur et opacité (%) de cette surimpression, une seule pour tous
    // les masques du document (règle de PhotoCraft ; gardées dans le fichier, hors de l'historique)
    std::array<uint8_t, 3> maskOverlayColor{255, 0, 0};
    uint8_t maskOverlayOpacity = 50;
    // Outil Pinceau de réglage, « Incrustation » : les zones que le masque du calque de réglage actif révèle, teintées
    // de magenta à 50 % (règle de PhotoCraft) ; affichage seulement, hors du fichier
    bool maskTint = false;
    GlobalLight light; // Éclairage global des styles de calque
    DocumentColor color;      // mode, profondeur, profil ICC (Image › Mode) ; dans l'historique et le fichier
    // Largeur d’un pixel pour une hauteur de 1. La correction d’affichage reste propre à la vue.
    struct PixelAspect {
        double ratio = 1;
        std::string name; // nom du format personnalisé, si présent
        static bool valid(double value) { return value >= 0.1 && value <= 10; }
        bool operator==(const PixelAspect&) const = default;
    };
    PixelAspect pixelAspect;
    double resolution = 72.0; // pixels par pouce (Taille de l'image, Nouveau document)
    MeasurementScale scale;   // Image › Analyse › Définir l'échelle de mesure (dans l'historique et le fichier)
    Variables variables;      // Image › Variables : variables et ensembles de données (dans l'historique et le fichier)
    // Affichage › Comparer avec l'original : l'homographie qui mène du document ouvert au canevas courant (rotations, tailles,
    // recadrages) ; dans l'historique, enregistré ou non, pas avec le document. Vide : inconnue (état d'un ancien fichier)
    std::optional<std::array<double, 9>> fromOpened = std::array<double, 9>{1, 0, 0, 0, 1, 0, 0, 0, 1};
    // La taille donnée à l'image ouverte par les changements de taille faits depuis, le long de ses propres axes, et leurs
    // réglages : Comparer refait ainsi ses styles et ses textes au lieu de l'étirer (PhotoCraft #28255). method : un Resample
    struct OpenedSize {
        double x = 1, y = 1;
        uint8_t method = 0;
        bool scaleStyles = true;
        int noise = 0;
        bool operator==(const OpenedSize&) const = default;
    };
    OpenedSize openedSize;
    std::optional<Timeline> timeline; // Fenêtre › Montage (dans l'historique et le fichier)
    int activeCountGroup = 0;
    // Lu dans un format qu'Imagine n'écrit pas (Affinity) : Enregistrer demande un autre fichier ; previewOnly : seul son
    // aperçu incorporé a pu être lu. Le temps de l'ouverture seulement, hors du fichier et de l'historique
    bool sourceReadOnly = false, previewOnly = false;
    std::shared_ptr<const psd::DocumentData> psd; // document lu dans un PSD : ce qu'imagine n'en comprend pas, réécrit tel quel
    Document(int width, int height) : w_(width), h_(height) {}

    int width() const { return w_; }
    int height() const { return h_; }
    // Plus grande portée des styles de calque visibles : une modification redessine autant autour d'elle
    int styleMargin() const;
    // Calques dont un effet s'étire sur leur cadre ou se cale sur son coin (dégradé, motif, texture) : identifiant et cadres de
    // styleFrame. Quand l'un change, l'effet change partout, pas seulement près des pixels retouchés
    struct EffectFrame {
        uint64_t uid = 0;
        Rect visible, opaque;
        bool operator==(const EffectFrame&) const = default;
    };
    std::vector<EffectFrame> effectFrames() const;
    Rect bounds() const { return {0, 0, w_, h_}; }
    // Change la taille de la zone de travail sans toucher aux calques ; la sélection est retirée.
    void setSize(int width, int height);

    const std::vector<Layer>& layers() const { return layers_; }
    // Le calque avec la couleur du document posée sur son tampon (TileBuffer::color)
    Layer& tagged(Layer& l) const;
    Layer& layer(int i) { return tagged(layers_[static_cast<size_t>(i)]); }
    const Layer& layer(int i) const { return layers_[static_cast<size_t>(i)]; }
    int layerCount() const { return static_cast<int>(layers_.size()); }
    // Calque actif. Sélection › Désélectionner les calques (PhotoCraft) n'en laisse aucun : hasActive() est faux,
    // activeLayer() nul, aucun calque n'est sélectionné, et active() garde l'index du dernier calque actif, qui ne
    // sert plus que de repère. Tout ce qui rend un calque actif (setActive, nouveau calque, déplacement…) en cible un.
    int active() const { return active_; }
    bool hasActive() const { return !layers_.empty() && !active_.none; }
    int activeOrNone() const { return hasActive() ? active_.index : -1; } // -1 : aucun calque actif
    int indexOfUid(uint64_t uid) const; // -1 : aucun
    void setActive(int i, bool keepSelection = false); // sans keepSelection, seul ce calque est sélectionné
    void deselectLayers();                             // aucun calque actif ni sélectionné
    Layer* activeLayer() { return hasActive() ? &layer(active_) : nullptr; }
    const Layer* activeLayer() const { return hasActive() ? &layers_[static_cast<size_t>(active_.index)] : nullptr; }

    // Nouveau calque transparent au-dessus du calque actif (en haut du groupe si c'est un groupe ; en haut de la pile
    // sans calque actif) ; il devient actif. Renvoie son index.
    enum Place : unsigned {
        InGroup = 0,
        ClosedBoard = 1, // un plan de travail actif le prend aussi replié (réglage, remplissage, groupe ; PhotoCraft #9147)
        Edited = 2,      // retouché dès sa création (texte, forme, collage) : au-dessus d'un groupe qui a son propre verrou (PhotoCraft #4329)
        Above = 4,       // jamais dans le groupe actif, même ouvert (tampon ; PhotoCraft #4329)
    };
    int addLayer(std::string name, std::shared_ptr<const FilterLayer> filter = {}, unsigned place = InGroup);
    int insertNewLayer(Layer layer, unsigned place = InGroup); // au-dessus du calque actif, dans le groupe ouvert actif
    int insertLayerBelow(Layer layer); // sous lui, au-dessus de l'arrière-plan
    // Groupe vide au-dessus de la sélection, sans couper le masque d'écrêtage.
    int addGroup(std::string name, bool below = false); // below : sous le calque actif, sauf l'arrière-plan
    // Calque › Style de calque › Créer un calque : chaque effet visible du calque i devient un calque de pixels
    // (« Ombre portée de Calque 1 »), avec le mode et l'opacité de l'effet. Ombre portée, lueur externe, contour
    // extérieur et biseaux externes passent sous le calque ; les autres au-dessus, écrêtés (règle de PhotoCraft).
    // Le calque perd son style. Renvoie le nombre de calques créés.
    int createStyleLayers(int i);
    // Masque d'écrêtage : peut-on écrêter le calque i sur celui du dessous (pas le plus bas de son groupe, pas
    // l'arrière-plan) ; Annuler le masque d'écrêtage libère aussi les calques écrêtés au-dessus de lui
    bool canClip(int i) const;
    bool setClipped(int i, bool on);
    // Le calque i ne se déplace pas : son verrou ou celui d'un groupe. L'arrière-plan se déplace en Couleurs indexées, en
    // Bitmap et en Multicouche, sauf avec Tout verrouiller (PhotoCraft #19857, #25413)
    bool moveLocked(int i) const;
    // L'image d'un document Multicouche est dans ses encres : déplacer son arrière-plan, sans pixels à lui, les déplace, et
    // ce qu'elles découvrent est sans encre. Les couches alpha restent.
    bool movesInks(int i) const;
    bool removeLayer(int i);         // un groupe part avec son contenu ; refuse de vider la pile
    int duplicateLayer(int i);       // un groupe est copié avec son contenu ; renvoie l'index de la copie
    bool moveLayer(int from, int to); // ancienne forme (pile sans groupe) : le bloc de from arrive en to
    // Déplace le bloc du calque i : son bas arrive à l'index at (compté sans le bloc), son sommet à la
    // profondeur depth. Les masques d'écrêtage suivent les règles de PhotoCraft (#2203) : le calque rejoint le groupe
    // d'écrêtage où il tombe, reste écrêté tant qu'il est posé sur un tel groupe, et une base partie libère les siens ;
    // ajouter ou supprimer un calque suit les mêmes règles. Renvoie le nouvel index du calque, -1 si rien n'a changé ou si la pile serait invalide.
    int moveSubtree(int i, int at, int depth);
    // Plusieurs blocs glissés ensemble (panneau Calques) : les blocs des sommets tops arrivent l'un sur l'autre, dans
    // leur ordre, à l'index at (compté avec les blocs en place ; pas dans l'un d'eux), leurs sommets à la profondeur
    // depth, avec les règles d'écrêtage de moveSubtree. Faux si rien ne change ou si la pile serait invalide.
    bool moveBlocks(std::vector<int> tops, int at, int depth);
    // Calque › Disposition : les calques sélectionnés se déplacent comme un seul bloc (+1, -1, INT_MAX devant, INT_MIN
    // derrière) ; faux : rien ne peut bouger
    bool arrange(int delta);
    bool arrangeOne(int i, int delta);
    bool canArrange(int delta) const;
    // En avant (+1) ou en arrière (-1) d'une rangée du panneau : le calque entre dans un groupe ouvert et sort du sien au bout.
    bool stepLayer(int i, int delta);
    bool moveLayerToEdge(int i, bool top); // premier ou arrière-plan, dans son groupe
    bool canMergeDown(int i) const;  // le calque du dessous est un calque de pixels frère
    // Fusionner avec le calque inférieur grisé : l'un des deux masqué ou à Tout verrouiller, ou un texte sur une forme
    bool mergeDownRefused(int i) const;
    // Fusionner le masque d'écrêtage : une base et les calques qui lui sont écrêtés deviennent un calque
    bool canMergeClipping(int i) const;
    bool mergeClipping(int i);
    bool mergeDown(int i);           // fusionne le calque i dans le calque i - 1 ; un groupe devient un calque
    // Un seul calque : l'arrière-plan, blanc là où l'image était transparente ; transparent : la transparence reste, en un
    // calque ordinaire si le document n'a pas d'arrière-plan visible
    void flatten(std::string name, bool transparent = false);
    // Fusionner les calques visibles (règle de PhotoCraft) : l'image des calques visibles va dans le plus bas
    // d'entre eux (son nom, sa place, ses verrous) ; les calques masqués restent. Faux s'il y a moins de deux
    // calques visibles.
    bool mergeVisible();
    // Un seul calque visible, hors de tout groupe, parmi des calques masqués : la commande n'a rien à changer (PhotoCraft #30583)
    bool mergedVisible() const;
    // Le calque actif, s'il est un calque de pixels vide et simple : affiché, sans verrou, masque ni écrêtage. Le Tampon des calques
    // visibles et un remplissage de motif le prennent au lieu d'en ajouter un. Sinon -1
    int emptyPixelLayer() const;
    // Tampon des calques visibles : leur image dans le calque actif s'il est vide, sinon dans un calque neuf au-dessus
    bool stampVisible(std::string name);
    // Estampiller vers le bas : une copie du calque i fusionnée dans le calque de pixels du dessous, i reste tel quel. Celui du dessous
    // garde son nom, son mode, son écrêtage, son lien et son œil
    enum class Stamp { Done, NoneBelow, NotPixels, Locked, Hidden };
    Stamp stampDown(int i);

    // Groupes
    bool isGroup(int i) const { return layers_[static_cast<size_t>(i)].group; }
    int depth(int i) const { return layers_[static_cast<size_t>(i)].depth; }
    int parentOf(int i) const;         // -1 : niveau supérieur
    bool inArtboard(int i) const; // dans un plan de travail, ou pris dans un plan avec le calque de premier niveau qui le contient
    // Les réglages et filtres placés plus haut qui agissent sur un calque inséré juste au-dessus de i : ceux de sa pile et des
    // piles qui la contiennent, non écrêtés ou écrêtés avec lui, et ceux des groupes en passe-transmission
    std::vector<int> actingAbove(int i) const;
    int subtreeStart(int i) const;     // index le plus bas du bloc du calque i
    int siblingBelow(int i) const; // le voisin du dessous dans le même groupe, -1 sans
    std::vector<int> childrenOf(int group) const; // enfants directs, du bas vers le haut ; -1 : niveau supérieur
    bool shown(int i) const;           // le calque et tous ses groupes sont visibles
    // Pour le rendu d'une copie du document, sans toucher à la pile d'origine.
    void hideLayersAbove(int i); // garde la visibilité du calque et des groupes qui le contiennent
    // Affichage › Afficher le calque actif seul : masque les calques de known sauf active, ses groupes et la base de son écrêtage.
    // Rien n'est montré de plus ; un calque que known n'a pas (celui d'un aperçu) reste. Rend les calques masqués.
    std::vector<uint64_t> hideBeside(uint64_t active, const Document& known);
    void isolateLayer(int i);    // montre le calque seul, avec son contenu et ses groupes parents
    // Montre le masque d'écrêtage entier dont le calque i est la base ou un membre : sa base et lui visibles, la base en Normal, les autres
    // tels quels. Rend faux, sans rien changer, quand il n'en a pas (PhotoCraft #14813)
    bool isolateClipping(int i);
    int groupLayers(int lo, int hi, std::string name); // regroupe les blocs frères [lo, hi] ; renvoie le groupe
    bool ungroup(int group);
    bool validTree() const; // imbrication des groupes, et arrière-plan seulement en bas de la pile
    bool hasBackground() const { return !layers_.empty() && layers_.front().background; }

    // Sélection de plusieurs calques (panneau Calques) ; le calque actif en fait toujours partie.
    bool isSelected(int i) const { return (i == active_.index && !active_.none) || layers_[static_cast<size_t>(i)].selected; }
    void setLayerSelected(int i, bool on) { layers_[static_cast<size_t>(i)].selected = on; }
    std::vector<int> selectedLayers() const; // du bas vers le haut
    // Sommets des blocs sélectionnés, sans ceux qui sont dans un groupe déjà sélectionné ; du bas vers le haut.
    std::vector<int> selectedBlocks() const;
    // Calque › Disposition › Inverser (règle de PhotoCraft) : les blocs sélectionnés (sauf l'arrière-plan)
    // échangent leurs places, le plus haut prenant celle du plus bas ; chacun prend la profondeur de sa place.
    // Faux s'il y a moins de deux blocs.
    bool reverseSelected();
    bool selectedShareParent() const; // Inverser ne mêle pas des calques de groupes différents (PhotoCraft #30466)
    // Rassemble les blocs sélectionnés sous le plus haut, à sa profondeur, et les met dans un nouveau groupe
    // (Calque › Associer les calques). Renvoie l'index du groupe, -1 en cas d'échec (pile inchangée).
    // Les calques écrêtés suivent leur base dans le groupe ; un calque écrêté qui y entre sans sa base est libéré. keepLocks
    // (Groupe d'après des calques) : un calque qui quitte un groupe verrouillé en garde les verrous (PhotoCraft)
    int groupSelected(std::string name, bool keepLocks = false);
    void refreshGroupLocks();
    // « Calque 1 copie », puis « Calque 1 copie 2 » : le premier nom libre ; copy : le mot « copie », ou vide pour garder le nom
    std::string copyName(const std::string& name, const std::string& copy) const;
    std::string channelCopyName(const std::string& name, const std::string& copy) const; // de même parmi les couches (PhotoCraft #29522)
    // Copie les calques sélectionnés en un bloc au-dessus du plus haut ; les copies deviennent la sélection
    bool duplicateSelected(const std::string& copy, bool withLinks = false);
    int siblingAbove(int i) const; // -1 : le plus haut de son groupe
    // Dupliquer le calque libère les calques écrêtés juste au-dessus de la copie i, qui garde son propre écrêtage : ils
    // s'écrêteraient à elle (PhotoCraft #32898). La copie d'un plan de travail n'y change rien
    void releaseAbove(int i);
    // Pose des blocs de calques (profondeur comptée depuis 0) au-dessus du calque actif, et les sélectionne ; les liens
    // des calques deviennent les leurs. into : le groupe ou plan de travail qui les reçoit, en haut de son contenu
    bool insertLayers(std::vector<Layer> layers, int into = -1);

    // Déplace un calque dans le document (ses pixels ne sont pas copiés).
    void moveLayerBy(int i, int dx, int dy); // le masque lié suit
    void moveMaskBy(int i, int dx, int dy); // sur le calque actif, le masque choisi ; ailleurs, le premier
    // Affichage › Aperçu du motif (règle de PhotoCraft) : les pixels d'un calque de pixels qui sont dans la zone de
    // travail se décalent en revenant par le bord opposé ; ceux hors de la zone restent en place. Le texte et les
    // formes se déplacent du décalage brut. Rend vrai si quelque chose a changé.
    bool moveLayerWrapped(int i, int dx, int dy);
    bool moveMaskWrapped(int i, int dx, int dy);

    // Sélection : masque de la taille du document, vide s'il n'y a pas de sélection.
    const Mask& selection() const { return selection_; }
    bool hasSelection() const { return !selection_.empty(); }
    void setSelection(Mask mask);
    void clearSelection() { selection_ = Mask(); }

    // Un calque visible a-t-il des pixels dans le rectangle r ? (faux : l'image fusionnée y est transparente)
    bool hasContent(Rect r) const;
    // Image fusionnée du rectangle r (limité au document), écrite en RGBA prémultiplié dans out.
    // Un document qui n'est pas en RVB 8 bits est fusionné en virgule flottante (compositeNative), puis arrondi.
    void composite(Rect r, uint8_t* out, std::ptrdiff_t stride) const;
    // Image fusionnée du rectangle r en RVBA flottant : 4 valeurs par pixel, r.w × r.h pixels qui se suivent, alpha NON
    // prémultiplié ; transparent hors du document. Espace des couleurs : celui des tampons du document (documentRgb),
    // c'est-à-dire ses propres valeurs RVB, en lumière linéaire et sans borne en 32 bits ; un gris en R = V = B ; CMJN et
    // Lab lus en sRVB (0 à 1). Mêmes règles que composite(), aux arrondis près (compositenative.cpp).
    // Portée cumulée des filtres visibles, ou -1 si aucun ne participe au rendu. below : les seuls calques sous ce rang.
    // Les Clartés empilées n'y comptent que pour kMaxClarityMargin au plus, sauf avec whole : jusqu'où un changement se voit.
    static constexpr int kMaxClarityMargin = 512;
    int filterMargin(int below = -1, bool whole = false) const;
    // Jusqu'où une retouche se voit autour d'elle à travers les réglages qui lisent leurs voisins ; -1 : partout (calque de filtre,
    // Lumière, Développement RAW qui lit l'image, couleur du voile)
    int retouchReach() const;
    bool readsWholeImage() const; // un réglage visible lit toute l'image (Lumière, une partie du Développement RAW)
    // Celle qui suffit à r, au plus margin : les Clartés dont le masque ne va pas jusque-là n'y comptent pas
    int filterMarginAt(Rect r, int margin) const;
    // Couleurs du voile des calques Correction du voile visibles (PhotoCraft prepare_haze) : pour chacun, la couleur la
    // plus claire de tout ce qu'il reçoit dans la zone de travail, par couche et en lumière linéaire. Clé : l'uid du
    // calque et la passe où il est dessiné (0, ou celle d'un groupe redessiné seul pour ses calques écrêtés). Cherchées
    // une fois et gardées tant que rien ne change sous le plus haut de ces calques ; ses propres curseurs n'y changent rien.
    using HazeColors = std::map<std::pair<uint64_t, uint64_t>, std::array<float, 3>>;
    std::shared_ptr<const HazeColors> hazeColors() const;
    void compositeNative(Rect r, float* out) const;
    // La même image dans les couches du document (format.channels() valeurs normalisées par pixel, alpha droit en dernier) :
    // ce que garde un calque fusionné ou aplati. Les encres CMJN et L, a, b se mélangent sans passer par le RVB quand
    // PhotoCraft le fait. paper : posée sur du blanc, opaque.
    void compositeChannels(Rect r, float* out, bool paper) const;
    // Pixels d'un calque fusionné à partir de ce document (qui n'est pas en RVB 8 bits), au-delà du document compris
    TileBuffer nativePixels(Rect area, bool paper) const;
    TileBuffer visiblePixels(bool paper) const; // l'image des calques visibles, dans les limites du document
    // Contenu d'un calque en RVBA flottant (comme compositeNative), ses masques compris (maskUse : 1 de fusion, 2
    // vectoriel), sans son mode, son opacité ni ses effets ; un groupe : ses enfants seuls
    void layerNative(int i, Rect r, float* out, int maskUse = 3) const;
    // Ce que ses courbes de fusion (blendcurves.h) gardent du calque i en chaque pixel de r, là où il est, même caché ; out, à 1
    // au départ, n'est pas touché ailleurs
    void blendCurveWeights(int i, Rect r, float* out) const;
    // Le calque seul sur du transparent, effets et opacité de fond compris.
    bool layerPaintsAt(int i, int x, int y) const;

    // Remplace toute la pile et la sélection (historique, lecture d'un fichier). repair : une imbrication
    // de groupes invalide est mise à plat (sinon elle est gardée, et validTree() la signale).
    void restore(std::vector<Layer> layers, int active, Mask selection = {}, bool repair = true);

    // Cadre des pixels non transparents d'un calque (ou des calques d'un groupe), pour les styles de calque
    Rect styleFrame(int i, bool opaque = false) const; // opaque : ses pixels d'au moins 50 % d'opacité

    // À tenir le temps de composer ce document morceau par morceau : sous un calque Lumière, l'image entière qui sert à chaque
    // morceau n'est pas recalculée si un autre document se compose entre-temps. Vide s'il n'y en a pas
    std::shared_ptr<const void> spatialHold() const;

private:
    bool moveInks(int dx, int dy, bool wrap);
    friend class NativeCompositor;
    bool buildingEffectShape() const;
    using CompositePixels = std::vector<std::array<float, 4>>;
    struct SpatialEntry;
    std::shared_ptr<SpatialEntry> spatialEntry() const;
    std::shared_ptr<const CompositePixels> spatialComposite(const std::function<CompositePixels()>& render) const;
    HazeColors findHazeColors() const; // une fusion de toute la zone de travail par calque cherché (compositenative.cpp)
    HazeColors findHazeColorsHere() const;
    std::vector<int> dehazeLayers() const; // les calques Correction du voile visibles
    Document reduced(int k) const; // un pixel sur k, pour cette recherche seule
    // composite() d'un document qui n'est pas en RVB 8 bits
    void compositeProxy(Rect r, uint8_t* out, std::ptrdiff_t stride) const;
    void compositeInks(Rect r, float* out) const; // image multicouche
    // compositeChannels sans la limite du document : in, dans r, est fusionné, le reste est transparent
    void channelsAt(Rect r, Rect in, float* out, bool paper) const;
    bool mergeDownNative(int i);
    // Un document de même taille et de mêmes couleurs, avec ces seuls calques
    Document with(std::vector<Layer> layers) const;
    // Cartes des effets du calque i (ses calques écrêtés compris), gardées d'une tuile à l'autre ; nullptr loin de la forme.
    // kind : 0 en RVB 8 bits, sinon ce dont dépendent les couleurs ; shapeOf(zone, valeurs) écrit la forme, make(forme, zone,
    // cadre) calcule les cartes. around : les rendre, nulles, jusqu'à la portée des effets autour du cadre du calque
    std::shared_ptr<const EffectMaps> styleMaps(int i, const std::vector<int>& clipRun, Rect frame, Rect r, uint64_t kind, bool around,
                                                const std::function<void(Rect, float*)>& shapeOf,
                                                const std::function<std::shared_ptr<const EffectMaps>(std::vector<float>, Rect, Rect)>& make) const;
    bool strokeOnCanvas(int i) const; // le dégradé du contour d'un groupe ordinaire couvre le document
    std::optional<Rect> styleGradientBox(int i) const; // cadre d'une Incrustation en dégradé alignée sur un calque de pixels
    void clearSelected();
    // Groupe d'écrêtage d'un calque avant un déplacement ou une suppression : la base puis ses calques écrêtés (uid)
    struct ClipGroup {
        bool wasClipped = false; // le calque est l'un des écrêtés (sinon c'est la base)
        std::vector<uint64_t> members;
    };
    ClipGroup clipGroupOf(int i) const;
    void settleClipped(int i, const ClipGroup& before); // i : le calque posé, -1 après une suppression
    int moveBlock(int i, int at, int newDepth);         // moveSubtree sans les règles d'écrêtage
    // De même pour plusieurs calques déplacés ensemble (PhotoCraft clip_group::Before et settle)
    struct MovingClips {
        std::vector<uint64_t> moving, clipped, left; // déplacés ; ceux d'entre eux écrêtés ; ceux qui perdent leur base
        std::vector<std::pair<uint64_t, std::vector<uint64_t>>> groups;
    };
    MovingClips movingClips(const std::vector<uint64_t>& moving) const;
    void settleMoved(const std::vector<uint64_t>& placed, const MovingClips& before);
    std::vector<uint64_t> liftPastClipped(uint64_t uid, const std::vector<uint64_t>& placed);
    struct RowSlot { // une rangée plus loin : où poser le bloc (entrée de la pile d'avant) et à quelle profondeur
        enum class Kind { To, AtEnd, Refused } kind = Kind::AtEnd;
        int at = 0, depth = 0;
    };
    RowSlot oneRowSlot(const std::vector<int>& blocks, bool up) const; // blocks : du bas vers le haut
    bool gathered(const std::vector<int>& blocks) const;               // posés l'un sur l'autre, rien à rassembler
    enum class Placing { Refused, Same, Moved };
    Placing placeBlocks(std::vector<int> tops, int at, int newDepth);
    void compositeInto(int parent, Rect r, uint8_t* out, std::ptrdiff_t stride) const;
    // La partie de r que peut changer un enfant de la pile (children[k]) avec ses calques écrêtés (jusqu'à end) : dessiner
    // cette partie seule, ou rien si elle est vide, donne exactement les mêmes pixels. native : dans le compositeur flottant
    Rect childReach(const std::vector<int>& children, size_t k, size_t end, Rect r, bool native) const;
    // De même pour le calque i seul ; alone : posé à part sur du transparent, où un réglage ne peint rien
    Rect paintReach(int i, Rect r, bool native, bool alone, bool top = false) const; // top : un calque de la pile même, pas d'un de ses groupes
    Rect contentReach(int i, Rect r, bool native, bool alone) const; // sans regarder ses effets ni ses options de fusion
    Rect effectsSource(int i, Rect frame) const;
    Rect styleMapsArea(int i, const std::vector<int>& clipRun, Rect all, bool native) const; // la partie de all où calculer les cartes de ses effets
    // La partie de r qu'un calque de réglage peut changer, avec ce qu'il lit autour
    Rect adjustReach(const Layer& l, Rect r, bool native) const;
    Rect shownReach(const Layer& l, Rect r, bool native) const; // la partie de r que montrent les masques du calque
    bool readsAround(int i) const; // le résultat du calque i, ou d'un calque de ce groupe, dépend du rectangle où il se calcule
    bool plainGround() const;      // l'arrière-plan n'a ni masque ni style, ou il n'y en a pas
    size_t compositeChild(const std::vector<int>& children, size_t k, Rect r, uint8_t* out, std::ptrdiff_t stride) const;
    void finishAdvanced(int i, Rect r, const uint8_t* before, uint8_t* out, std::ptrdiff_t stride) const;
    std::vector<uint8_t> knockoutTarget(Rect r) const;
    void knockout(int i, Rect r, const uint8_t* target, uint8_t* out, std::ptrdiff_t stride, const std::function<void()>& draw) const;
    // maskUse : masques appliqués (1 : de fusion, 2 : vectoriel)
    void drawLayer(int i, Rect r, uint8_t* out, std::ptrdiff_t stride, uint8_t opacity, BlendMode blend, bool withStyle = true,
                   int maskUse = 3) const;
    // Le calque i (contenu déjà dessiné sur big, sans les masques qui masquent les effets) et ses effets dans out
    // Calque i avec son style dans out sur r ; render(zone, tampon) donne son contenu (masques compris, sauf ceux
    // qui masquent les effets ; clipRun, ses calques écrêtés, compris pour une base d'écrêtage) sur une zone
    void compositeStyled(int i, const std::function<void(Rect, uint8_t*)>& render, const std::vector<int>& clipRun, BlendMode blend, uint8_t opacity,
                         uint8_t* out, std::ptrdiff_t stride, Rect r) const;
    bool clippedGroupPassesThrough(int i) const;
    int hiddenMasks(const Layer& l) const; // masques qui masquent les effets (1 : de fusion, 2 : vectoriel)
    static void applyAdjustmentLayer(const Layer& l, Rect r, uint8_t* out, std::ptrdiff_t stride, Rect canvas = {});

    // Index du calque actif ; none : aucun calque actif (index gardé comme repère). Affecter un index cible ce calque.
    struct ActiveIndex {
        int index = 0;
        bool none = false;
        ActiveIndex& operator=(int i)
        {
            index = i;
            none = false;
            return *this;
        }
        operator int() const { return index; }
    };
    int w_ = 0, h_ = 0;
    std::vector<Layer> layers_;
    ActiveIndex active_;
    Mask selection_;
};

// Les réglages de deux calques, sans leurs pixels, leur masque de fusion ni leur place
bool sameLayerSettings(const Layer& a, const Layer& b);

} // namespace img

// Document : une pile de calques (index 0 = calque du bas) et le calque actif.
//
// Les groupes restent dans la pile plate, comme dans un PSD : un groupe est une entrée sans pixels dont les
// enfants sont les entrées juste en dessous, d'une profondeur de plus (Layer::depth). Un calque et ses
// descendants forment un bloc contigu [subtreeStart(i), i].
#pragma once

#include "measure.h"
#include "channels.h"
#include "effects.h"
#include "layer.h"
#include "layercomps.h"
#include "textstyles.h"
#include "slices.h"

#include <optional>
#include "path.h"
#include "mask.h"

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace img {

// Cadre d'un calque de remplissage (le document, ou la zone que montre son masque avec « Aligner sur le
// calque ») ; pixellisation : le calque devient un calque de pixels sur tout le document
Rect fillFrame(const Layer& l, Rect canvas);
void rasterizeFill(Layer& l, Rect canvas);
// Le masque vectoriel appliqué aux pixels (applyVectorMask), puis le contour d'un calque de forme peint par-dessus
void rasterizeShapeStroke(Layer& l);

class Document;
// Fichier › Scripts (règles de PhotoCraft). « Supprimer tous les calques vides » : calques de pixels sans pixel
// visible ni masque, groupes dont tout le contenu est vide ; la pile garde au moins un calque, les calques
// écrêtés sur un calque supprimé sont libérés. Rend le nombre de calques supprimés.
int deleteEmptyLayers(Document& doc);
// Les tracés, les annotations et les repères de comptage suivent un changement de géométrie du document : f donne
// la nouvelle position d'un point du document
void mapDocumentPoints(Document& doc, const std::function<std::pair<double, double>(double, double)>& f);
// « Aplatir tous les masques » : le masque activé de chaque calque de pixels est appliqué à ses pixels (les
// masques désactivés et ceux des autres calques restent). Rend le nombre de masques aplatis.
int flattenAllMasks(Document& doc);

// Outil Comptage : un groupe de repères numérotés (couleur, taille du repère 1 à 10 et de l'étiquette 8 à 72, en
// pixels d'écran), gardé dans le document et dans l'historique, comme dans Photoshop
struct CountGroup {
    std::string name;
    Rgba8 color{255, 0, 0, 255};
    int markerSize = 1, labelSize = 8;
    bool visible = true;
    std::vector<PointF> points;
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
};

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
    std::vector<Note> notes;
    // Panneau Tracés : les tracés enregistrés et le tracé de travail ; activePath : le tracé choisi (-1 : aucun)
    std::vector<NamedPath> paths;
    int activePath = -1;
    std::vector<CountGroup> countGroups;
    // Tranches utilisateur et d'après un calque, dans l'ordre d'empilement (les dernières au-dessus)
    std::vector<Slice> slices;
    std::vector<Guide> guides;
    LayerComps comps; // panneau Compositions de calques
    TextStyles textStyles; // panneaux Styles de caractères et de paragraphes
    std::vector<AlphaChannel> channels;              // couches alpha (panneau Couches)
    std::array<bool, 3> colorShown{true, true, true}; // œil des couches Rouge, Vert, Bleu (affichage seulement)
    // Masque de fusion du calque actif à l'affichage (Photoshop) : 0 l'image, 1 le masque seul en gris (Alt + clic
    // sur sa vignette), 2 en surimpression (touche « \ », Alt + Maj + clic)
    int maskView = 0;
    // Points de l'outil Échantillonnage de couleur (pixels du document) : gardés dans le fichier comme dans
    // Photoshop (ressource des PSD), hors de l'historique
    std::vector<std::array<int, 3>> samplers; // x, y, mode d'affichage (panneau Informations)
    // Ligne de l'outil Règle (pixels du document) : début, fin et, avec un rapporteur, le bout du second bras.
    // Gardée dans le fichier, hors de l'historique (règle de PhotoCraft)
    struct RulerLine {
        double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
        bool protractor = false;
        double px = 0, py = 0;
        bool operator==(const RulerLine&) const = default;
    };
    std::optional<RulerLine> ruler;
    // « Options d'affichage du masque de fusion » : couleur et opacité (%) de cette surimpression, une seule pour tous
    // les masques du document (règle de PhotoCraft ; gardées dans le fichier, hors de l'historique)
    std::array<uint8_t, 3> maskOverlayColor{255, 0, 0};
    uint8_t maskOverlayOpacity = 50;
    // Outil Pinceau de réglage, « Incrustation » : les zones que le masque du calque de réglage actif révèle, teintées
    // de magenta à 50 % (règle de PhotoCraft) ; affichage seulement, hors du fichier
    bool maskTint = false;
    GlobalLight light; // Éclairage global des styles de calque
    double resolution = 72.0; // pixels par pouce (Taille de l'image, Nouveau document)
    MeasurementScale scale;   // Image › Analyse › Définir l'échelle de mesure (dans l'historique et le fichier)
    int activeCountGroup = 0;
    Document(int width, int height) : w_(width), h_(height) {}

    int width() const { return w_; }
    int height() const { return h_; }
    // Plus grande portée des styles de calque visibles : une modification redessine autant autour d'elle
    int styleMargin() const;
    Rect bounds() const { return {0, 0, w_, h_}; }
    // Change la taille de la zone de travail sans toucher aux calques ; la sélection est retirée.
    void setSize(int width, int height);

    const std::vector<Layer>& layers() const { return layers_; }
    Layer& layer(int i) { return layers_[static_cast<size_t>(i)]; }
    const Layer& layer(int i) const { return layers_[static_cast<size_t>(i)]; }
    int layerCount() const { return static_cast<int>(layers_.size()); }
    int active() const { return active_; }
    void setActive(int i, bool keepSelection = false); // sans keepSelection, seul ce calque est sélectionné
    Layer* activeLayer() { return layers_.empty() ? nullptr : &layers_[static_cast<size_t>(active_)]; }
    const Layer* activeLayer() const { return layers_.empty() ? nullptr : &layers_[static_cast<size_t>(active_)]; }

    // Nouveau calque transparent au-dessus du calque actif (en haut du groupe si c'est un groupe) ; il devient
    // actif. Renvoie son index.
    int addLayer(std::string name);
    int addGroup(std::string name);
    // Calque › Style de calque › Créer un calque : chaque effet visible du calque i devient un calque de pixels
    // (« Ombre portée de Calque 1 »), avec le mode et l'opacité de l'effet. Ombre portée, lueur externe, contour
    // extérieur et biseaux externes passent sous le calque ; les autres au-dessus, écrêtés (règle de PhotoCraft).
    // Le calque perd son style. Renvoie le nombre de calques créés.
    int createStyleLayers(int i);
    // Masque d'écrêtage : peut-on écrêter le calque i sur celui du dessous (pas le plus bas de son groupe, pas
    // l'arrière-plan) ; Annuler le masque d'écrêtage libère aussi les calques écrêtés au-dessus de lui
    bool canClip(int i) const;
    bool setClipped(int i, bool on);  // groupe vide, placé comme un nouveau calque
    bool removeLayer(int i);         // un groupe part avec son contenu ; refuse de vider la pile
    int duplicateLayer(int i);       // un groupe est copié avec son contenu ; renvoie l'index de la copie
    bool moveLayer(int from, int to); // ancienne forme (pile sans groupe) : le bloc de from arrive en to
    // Déplace le bloc du calque i : son bas arrive à l'index at (compté sans le bloc), son sommet à la
    // profondeur depth. Renvoie le nouvel index du calque, -1 si rien n'a changé ou si la pile serait invalide.
    int moveSubtree(int i, int at, int depth);
    // En avant (+1) ou en arrière (-1) d'un niveau parmi ses frères ; au bord d'un groupe, le calque en sort.
    bool stepLayer(int i, int delta);
    bool moveLayerToEdge(int i, bool top); // premier ou arrière-plan, dans son groupe
    bool canMergeDown(int i) const;  // le calque du dessous est un calque de pixels frère
    bool mergeDown(int i);           // fusionne le calque i dans le calque i - 1 ; un groupe devient un calque
    void flatten(std::string name); // un seul calque : l'arrière-plan, blanc là où l'image était transparente
    // Fusionner les calques visibles (règle de PhotoCraft) : l'image des calques visibles va dans le plus bas
    // d'entre eux (son nom, sa place, ses verrous) ; les calques masqués restent. Faux s'il y a moins de deux
    // calques visibles.
    bool mergeVisible();

    // Groupes
    bool isGroup(int i) const { return layers_[static_cast<size_t>(i)].group; }
    int depth(int i) const { return layers_[static_cast<size_t>(i)].depth; }
    int parentOf(int i) const;         // -1 : niveau supérieur
    int subtreeStart(int i) const;     // index le plus bas du bloc du calque i
    std::vector<int> childrenOf(int group) const; // enfants directs, du bas vers le haut ; -1 : niveau supérieur
    bool shown(int i) const;           // le calque et tous ses groupes sont visibles
    int groupLayers(int lo, int hi, std::string name); // regroupe les blocs frères [lo, hi] ; renvoie le groupe
    bool ungroup(int group);
    bool validTree() const; // imbrication des groupes, et arrière-plan seulement en bas de la pile
    bool hasBackground() const { return !layers_.empty() && layers_.front().background; }

    // Sélection de plusieurs calques (panneau Calques) ; le calque actif en fait toujours partie.
    bool isSelected(int i) const { return i == active_ || layers_[static_cast<size_t>(i)].selected; }
    void setLayerSelected(int i, bool on) { layers_[static_cast<size_t>(i)].selected = on; }
    std::vector<int> selectedLayers() const; // du bas vers le haut
    // Sommets des blocs sélectionnés, sans ceux qui sont dans un groupe déjà sélectionné ; du bas vers le haut.
    std::vector<int> selectedBlocks() const;
    // Calque › Disposition › Inverser (règle de PhotoCraft) : les blocs sélectionnés (sauf l'arrière-plan)
    // échangent leurs places, le plus haut prenant celle du plus bas ; chacun prend la profondeur de sa place.
    // Faux s'il y a moins de deux blocs.
    bool reverseSelected();
    // Rassemble les blocs sélectionnés sous le plus haut, à sa profondeur, et les met dans un nouveau groupe
    // (Calque › Associer les calques). Renvoie l'index du groupe, -1 en cas d'échec (pile inchangée).
    int groupSelected(std::string name);

    // Déplace un calque dans le document (ses pixels ne sont pas copiés).
    void moveLayerBy(int i, int dx, int dy); // le masque lié suit
    void moveMaskBy(int i, int dx, int dy);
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
    void composite(Rect r, uint8_t* out, std::ptrdiff_t stride) const;

    // Remplace toute la pile et la sélection (historique, lecture d'un fichier). repair : une imbrication
    // de groupes invalide est mise à plat (sinon elle est gardée, et validTree() la signale).
    void restore(std::vector<Layer> layers, int active, Mask selection = {}, bool repair = true);

private:
    void clearSelected();
    void compositeInto(int parent, Rect r, uint8_t* out, std::ptrdiff_t stride) const;
    size_t compositeChild(const std::vector<int>& children, size_t k, Rect r, uint8_t* out, std::ptrdiff_t stride) const;
    void finishAdvanced(int i, Rect r, const uint8_t* before, uint8_t* out, std::ptrdiff_t stride) const;
    std::vector<uint8_t> knockoutTarget(Rect r) const;
    void knockout(int i, Rect r, const uint8_t* target, uint8_t* out, std::ptrdiff_t stride, const std::function<void()>& draw) const;
    // maskUse : masques appliqués (1 : de fusion, 2 : vectoriel)
    void drawLayer(int i, Rect r, uint8_t* out, std::ptrdiff_t stride, uint8_t opacity, BlendMode blend, bool withStyle = true, int maskUse = 3) const;
    // Le calque i (contenu déjà dessiné sur big, sans les masques qui masquent les effets) et ses effets dans out
    // Calque i avec son style dans out sur r ; render(zone, tampon) donne son contenu (masques compris, sauf ceux
    // qui masquent les effets ; clipRun, ses calques écrêtés, compris pour une base d'écrêtage) sur une zone
    void compositeStyled(int i, const std::function<void(Rect, uint8_t*)>& render, const std::vector<int>& clipRun, BlendMode blend, uint8_t opacity,
                         uint8_t* out, std::ptrdiff_t stride, Rect r) const;
    int hiddenMasks(const Layer& l) const; // masques qui masquent les effets (1 : de fusion, 2 : vectoriel)
    // Cadre des pixels non transparents d'un calque (ou des calques d'un groupe), pour les styles de calque
    Rect styleFrame(int i) const;
    static void applyAdjustmentLayer(const Layer& l, Rect r, uint8_t* out, std::ptrdiff_t stride, Rect canvas = {});

    int w_ = 0, h_ = 0;
    std::vector<Layer> layers_;
    int active_ = 0;
    Mask selection_;
};

} // namespace img

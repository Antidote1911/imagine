#pragma once

#include "../actions.h"
#include "../document.h"
#include "../geometry.h"
#include "../heal.h"
#include "../perspectivewarp.h"
#include "../puppet.h"
#include "../refineedge.h"
#include "../scriptedpattern.h"
#include "../warp.h"
#include "../webexport.h"

#include <array>
#include <cstdint>
#include <span>

// Actions de Photoshop (.atn), versions 12 et 16 (d'après PhotoCraft, craft-psd atn et atn_cmds). Un évènement qui a un
// équivalent devient une étape d'Imagine ; les autres sont gardés tels quels (kActionPhotoshopStep), arrêtent la lecture
// tant qu'ils sont activés et sont réécrits à l'identique.
namespace img::atn {

struct Report {
    struct Kept {
        std::string action, step;
    };
    std::vector<Kept> kept;        // lecture : étapes sans équivalent (sélections d'outil et autres étapes sans effet non comprises)
    std::vector<std::string> own;  // écriture : commandes que Photoshop ne connaît pas, écrites pour Imagine seulement
    std::string error;
};

bool matches(std::span<const uint8_t> data);
std::vector<ActionSet> read(std::span<const uint8_t> data, Report& report); // vide : fichier illisible (report.error)
std::vector<uint8_t> write(const std::vector<ActionSet>& sets, Report& report); // toujours en version 16 ; vide : impossible

// Une étape venue d'un .atn dont les réglages viennent de changer : son évènement (ActionStep::photoshop) avec les nouvelles valeurs,
// ou vide s'il ne peut pas les tenir
std::string rewrittenEvent(const ActionStep& s);

// Masque d'écrêtage : la commande d'Imagine bascule, les évènements de Photoshop non
inline constexpr const char* kClippingOn = "x:clipping=1";
inline constexpr const char* kClippingOff = "x:clipping=0";
// Supprimer un groupe : avec son contenu, ou en gardant ses calques
inline constexpr const char* kGroupAndContents = "x:group=1";
inline constexpr const char* kGroupOnly = "x:group=0";
// Nouveau groupe posé sous le calque actif (Ctrl + clic sur le bouton du panneau)
inline constexpr const char* kGroupBelow = "x:below";
// Calque par Copier qui prend les pixels sélectionnés d'une forme au lieu de la forme entière (PhotoCraft #27743)
// Suivi, là et sur Calque par Couper, d'une opération NewLayer : le nom, l'opacité, le mode et la couleur donnés au calque
// (-1 : non donné)
inline constexpr const char* kSelectedPixels = "x:pixels";
inline constexpr const char* kModeFlatten = "x:flatten"; // changer de mode en aplatissant l'image
inline constexpr const char* kModeDiscard = "x:discard"; // 32 bits/couche : les réglages que ce mode ne garde pas partent, les autres calques restent

// Taille de l'image et Taille de la zone de travail dépendent du document où l'action se joue : leurs réglages sont gardés
// dans les valeurs de l'étape.
struct ImageSize {
    double width = 0, height = 0; // 0 : d'après l'autre côté
    bool percent = false, points = false; // ni l'un ni l'autre : en pixels ; points : à la résolution du document
    double resolution = 0;        // 0 : inchangée
    std::optional<Resample> method; // vide : pas de rééchantillonnage
    bool scaleStyles = false;     // les effets de calque suivent la taille
    int noise = 0;                // « Réduire le bruit », 0 à 100, avec Conserver les détails
    bool operator==(const ImageSize&) const = default;
};
struct CanvasSize {
    double width = 0, height = 0; // côté absent : has* faux
    bool hasWidth = false, hasHeight = false, percent = false, relative = false;
    bool points = false;          // à la résolution du document ; sinon percent, ou en pixels
    int anchorX = 0, anchorY = 0; // −1 à gauche ou en haut, 0 au centre, 1 à droite ou en bas
    char color = 'b';             // arrière-plan, « f » premier plan, « w » blanc, « k » noir, « g » gris, « c » custom
    std::array<float, 3> custom{};
    bool operator==(const CanvasSize&) const = default;
};
std::string value(const ImageSize& s);
std::string value(const CanvasSize& s);
std::optional<ImageSize> imageSize(const std::vector<std::string>& values);
std::optional<CanvasSize> canvasSize(const std::vector<std::string>& values);
// Évènement sans commande de menu dans Imagine, mais qu'il sait jouer : son étape reste kActionPhotoshopStep, avec ces
// réglages pour valeur
struct Op {
    enum class Kind : uint8_t {
        SetLayer,    // calque actif : text (nom, vide : inchangé), v[0] opacité en % (−1 : inchangée), v[1] mode (−1 : inchangé)
        SelectLayer, // v[0] : Pick ; v[1] : 1 ajouté à la sélection, 2 avec les calques entre les deux, 3 retiré ; text : nom ; v[2] : son rang parmi les calques de ce nom, du haut (0)
        ShowLayer,   // v[0] : 1 affiché, 0 masqué ; text : nom, vide : le calque actif ; v[1] : son rang, comme SelectLayer
        SetAdjustment, // calque de réglage actif : text, valeur « x:adj= »
        Fill,        // v[0] contenu (« f » premier plan, « b » arrière-plan, « w », « k », « g », « c » couleur et « p » motif de text, « a » contenu pris en compte), v[1] opacité, v[2] mode, v[3] zones transparentes gardées, v[4] : FillColor… du contenu pris en compte
        Color,       // v[0] : 0 premier plan, 1 arrière-plan ; v[1..3] : rouge, vert, bleu (0 à 1)
        DefaultColors,
        SwapColors,
        Select,      // v[0] : 1 pour une ellipse, 2 sans lissage, + 10 × Combine ; v[1..4] : haut, gauche, bas, droite ; v[5] : Unit ; text : contour progressif en pixels
        Snapshot,    // text : nom ; v[0] : History::SnapshotFrom
        Play,        // text : l'action, puis son ensemble (joined) ; jouée par le panneau Actions
        LoadChannel, // v[0] : Combine ; v[1] : Source ; text : nom de la couche ou du calque (vide : la cible) ; v[2] : son rang, comme SelectLayer
                     // v[3] : 1 + rang de la couleur (Composite) ou du masque composé (LayerMask, 0 : masque choisi)
        SaveSelection,    // nouvelle couche ; text : nom
        DuplicateChannel, // la couche ciblée ; text : nom, vide : proposé
        DeleteChannel,    // text : nom, vide : la couche ou le masque ciblé
        RenameChannel,    // la couche ciblée ; text : nom
        SelectChannel,    // text : nom d'une couche alpha ; sinon v[0] : rang de la couleur, −1 composite, v[1] : ColorMode ; v[2] : 1 ajoutée à la cible
        ShowChannel,      // text : nom ; v[0] : 1 affichée, 0 masquée
        NewChannel,       // text : nom ; v[0] : 1 zones sélectionnées ; v[1..3] couleur ; v[4] opacité en %
        DeleteLayer,      // text : nom
        NewLayer,         // text : nom ; v[0] mode, v[1] opacité, v[2] écrêté, v[3] couleur neutre, v[4] couleur d'étiquette
        NewFill,          // comme NewLayer, v[5] : 1 dégradé, 2 motif ; text : nom, puis le descripteur du contenu (joined, base 64), ou « i: » et encodeFill
        NewDocument,      // text : nom ; v[0], v[1] : taille ; v[2] résolution ; v[3] fond (« w », « b », « t ») ; v[4] : Unit
        Guide,            // v[0] : 1 vertical ; v[1] position ; v[2] : Unit
        GuideLayout,      // v[0], v[1] : colonnes et gouttière ; v[2], v[3] : rangées ; v[4] : 1 remplace ; v[5] : Unit
        Group,            // Associer les calques ; text : nom
        Crop,             // v[0..3] : haut, gauche, bas, droite ; v[4] angle du cadre ; v[5] : 1 supprime les pixels rognés, 2 remplit d'après le contenu ; text : largeur;hauteur;résolution demandées
        Transform,        // v[0], v[1] échelles en % ; v[2] angle ; v[3], v[4] décalage ; v[5] : TransformFlags ; text : « h;v », perspective en % par point
        Style,            // effets du calque actif ; text : leur descripteur en base 64 ; éclairage global : angle v[1] si v[0], altitude v[3] si v[2]
        LayerFill,        // v[0] : opacité du fond en %
        Lock,             // v[0] : verrous concernés ; v[1] : leur valeur (img::Lock)
        Stroke,           // v[0] épaisseur, v[1] 0 intérieur, 1 centre, 2 extérieur, v[2] opacité, v[3] mode, v[4] transparence gardée ; text : couleur
        Fade,             // v[0] opacité, v[1] mode
        Polygon,          // sélection ; v[0] : Combine, v[1] : Unit, v[2] : 1 lissée, v[3] : contour progressif ; text : x;y;x;y…
        Wand,             // v[0], v[1] : point ; v[2] : Unit ; v[3] tolérance ; v[4] : 1 lissée ; v[5] : 0 les réglages de l'outil, sinon WandFlags + Combine
        Grow,             // v[0] : tolérance
        StampVisible,
        ShowOnly,         // Afficher ce calque seulement, ou rendre les autres
        MoveTo,           // v[0] : rang de Photoshop dans la pile
        Subject,          // Sélectionner le sujet, ou le ciel si v[0], sur le calque actif seul
        ConvertProfile,   // text : profil ; v[0] : RenderingIntent, v[1] point noir, v[2] simulation, v[3] aplatir
        Close,            // v[0] : 1 enregistre d'abord, 0 abandonne les modifications
        ClearHistory,
        PixelAspect,      // text : nom ; v[0] : proportions
        TextWarp,         // v[0] : WarpStyle, v[1] : 1 vertical, v[2..4] : inflexion et distorsions
        NewText,          // text : le contenu (base 64 du descripteur)
        Save,             // v[0] : 1 une copie ; v[1] : 1 text est un dossier ; v[2] : qualité JPEG (−1 : absente) ; v[3] : 1 la copie peut remplacer le fichier du document ; v[4] : la copie laisse les calques (1), les couches alpha (2) ; text : chemin, puis extension (joined), suivie de « ; » et des réglages du format que l'interface relit
        ScreenView,       // text : commande d'affichage, ou panneau à montrer ou masquer
        CopySelected,     // les pixels sélectionnés, copiés dans leur calque ; v[0], v[1] : décalage ; v[2] : Unit
        // text : nom, vide : proposé ; v[0] : 1 dans un plan de travail du document, text : nom de la copie puis du plan (joined),
        // v[1] : rang du plan, du haut, parmi ceux de ce nom ; 2 dans un autre document ouvert, text : les mêmes puis son titre (joined),
        // v[1] : −1 la zone de travail ; 3 dans un document neuf, text : nom de la copie puis du document. Étapes propres à Imagine,
        // Photoshop n'a que 0
        DuplicateLayer,
        ApplyMerged,      // Appliquer une image : la composite fusionnée remplace le calque
        Calculation,      // Opérations ; v[0] : BlendMode, -1 Ajout ; v[1] : 1 une sélection, 0 une couche ; v[2] échelle, v[3] décalage ; text : les deux sources (joined, voir calculationSource)
        Gradient,         // v[0..3] : début et fin (x, y) ; v[4] : Unit + 10 × GradientType ; v[5] : 1 tramé, 2 inversé ; text : vide du premier plan à l'arrière-plan, sinon GradientLook (gradientLook)
        BlendIf,          // v[0] : 0 gris, 1 à 3 rouge, vert, bleu ; text : les huit bornes (ce calque, puis dessous : noir et blanc)
        LinkLayers,       // le calque actif et celui de text
        IndexedExact,     // Couleurs indexées, palette Exacte
        LayerColor,       // v[0] : couleur d'étiquette des calques choisis
        Reorder,          // calques choisis posés au-dessus de celui de text (vide : en bas) ; v[0] son rang, v[1] : 1 dans ce groupe, v[2] profondeur, v[3] : 1 des copies
        EffectVisible,    // œil d'un effet du calque de text (vide : l'actif ; v[3] : son rang) ; v[0] : FxKind (−1 : tous), v[1] son rang parmi ceux de ce genre, v[2] : 1 affiché
        TargetMask,       // v[0] : 1 le masque de fusion devient la cible, 2 le masque vectoriel (Imagine seul), 0 le calque
        ChannelOptions,   // la couche ciblée ; comme NewChannel
        ColorChannel,     // œil d'une couche de couleur ; v[0] : rang, v[1] : 1 affichée
        MoveChannel,      // text : nom ; v[0] : rang d'arrivée parmi les couches alpha
        SelectPath,       // text : nom ; vide : v[0] : 0 le tracé de travail, 1 aucun, 2 celui du calque
        NewPath,          // text : nom, vide : proposé
        SavePath,         // le tracé de travail devient un tracé enregistré ; text : nom
        RenamePath,       // le tracé choisi ; text : nom
        DuplicatePath,    // le tracé choisi ; text : nom
        DeletePath,       // le tracé choisi
        ClippingPath,     // text : nom, vide : aucun ; v[0] : flèche
        PathSelection,    // sélection d'après le tracé choisi ; v[0] : Combine, v[1] contour progressif, v[2] : 1 lissée
        WorkPath,         // tracé de travail d'après la sélection ; v[0] : tolérance
        FillPath,         // le tracé choisi, comme Fill ; v[4] contour progressif, v[5] : 1 lissé
        StrokePath,       // le tracé choisi ; v[0] : outil d'Imagine, v[1] : 1 pression simulée
        SetPath,          // Insérer des tracés : le tracé de travail (path) ; v[0] : 1 règle « non nul »
        SelectSnapshot,   // text : nom
        DeleteSnapshot,   // text : nom
        DeleteState,      // l'état actuel de l'historique ; v[0] : ou un autre, à cet écart
        Bucket,           // v[0], v[1] : point ; v[2] : Unit ; v[3] tolérance ; v[4] : BucketFlags ; v[5] opacité ; text : mode, puis le motif (joined)
        PerspectiveCrop,  // v[0], v[1] : taille (0 : d'après la perspective) ; v[2] : résolution (0 : gardée) ; v[3] : 1 coins en points ; text : les quatre coins, puis le centre optique (x;y…)
        Distort,          // transformation projective ; v[0] : comme Transform::v[5] ; text : ses neuf nombres, depuis le centre du cadre
        PaintStroke,      // trait d'un outil de peinture ; text : ses réglages et ses points, lus par l'interface
        AddText,          // calque de texte que NewText ne dit pas ; text : un document d'Imagine (base 64) qui n'a que lui ; v[0], v[1] : place en % ; v[2] : 1 remplace le texte actif
        ContentFill,      // Remplissage d'après le contenu ; v[0] CafSampling (−1 : les réglages retenus du dernier remplissage), v[1] : 1 tous les calques, v[2] ColorAdaptation, v[3] RotationAdaptation, v[4] : 1 échelle, 2 miroir, v[5] : 0 calque actif, 1 nouveau, 2 copie ; text : retouches et traits (contentFillOp)
        Warp,             // Déformation ; v[0] : WarpStyle, v[1] : 1 vertical, v[2..4] : inflexion et distorsions, v[5] : comme Transform ; text : cadre et grille (warpOp)
        PuppetWarp,       // marionnette ; v[0] : PuppetMode, v[1] : PuppetDensity, v[2] : extension, v[5] : comme Transform ; text : les épingles (puppetOp)
        PerspectiveWarp,  // déformation de perspective ; v[5] : comme Transform ; text : les seize nombres de chaque plan, source puis arrivée
        PathTransform,    // un tracé, en pixels du document ; v[0..4] : comme Warp, ou v[0] = −1 (une matrice) ; v[5] : PathTarget ; text : voir pathTransformOp
        GradientEdit,     // calque Dégradé modifié sur l'image ou par ses panneaux ; v[0] : GradientParts ; v[1..4] : début et fin, en pixels du document ; v[5] : 1 un nouveau calque ; text : le dégradé (encodeFill, base 64)
        FilterVisible,    // œil d'un filtre dynamique du calque de text (vide : l'actif ; v[3] : son rang) ; v[0] : son rang depuis le bas (−1 : tous), v[2] : 1 affiché
        QuickSelect,      // Sélection rapide ; v[0] : Combine, v[1] : diamètre, v[2] : 1 tous les calques, 2 contour amélioré ; text : les points (x;y…)
        ObjectSelect,     // Sélection d'objet ; v[0] : Combine, v[1] : ObjectFlags ; text : le point, le rectangle (gauche;haut;droite;bas) ou le lasso (x;y…)
        BlendOptions,     // options de fusion avancées du calque actif ; v[0] : couches décochées, v[1] masquage, v[2] : BlendFlags ; text : Fusion si, quarante nombres, puis les courbes de fusion s'il y en a (blendOptionsOp, blendCurveNumbers)
        ScriptFill,       // Remplir, Motif avec un script ; v[0] : PatternScript, v[1] opacité, v[2] mode, v[3] zones transparentes gardées ; text : le motif, puis ses réglages (scriptFillOp)
        EditPath,         // le tracé après une retouche (points, composants, dessin) ; v[0] : PathTarget ; text : son nom et celui de l'état, puis le tracé (editPathOp)
        GradientPreset,   // dégradé prédéfini choisi dans le panneau (v[0] = 0), ou déposé au point v[1], v[2] (v[0] = 1) ; text : gradientPresetOp
        Symmetry,         // symétrie de peinture ; v[0] : SymmetryAction ; v[1] : SymmetryMode, v[2] ses segments, ou v[1] : 1 cachée
        EditFill,         // calque Couleur unie ou Motif actif ; v[0] : 0 couleur, text : son descripteur (base 64) ; 1 motif, v[1] échelle et v[2] angle, v[3] : 1 lié au calque, v[4], v[5] : phase depuis l'origine du document (kKept : inchangés), text : son nom, vide : inchangé
        TextPath,         // place du texte actif sur son tracé, dans l'espace du texte ; v[0] début, v[1] fin, v[2] : 1 sans fin ; v[3] : 1 de l'autre côté, v[4] : 1 lignes suivantes sur la moitié opposée (kKept : inchangés)
        // Dupliquer la couche hors de ce que dit l'évènement de Photoshop (DuplicateChannel, dans ce document) ; v[0] :
        // ChannelFrom ; v[1] : rang parmi les couches de ce nom, ou de la couleur (−1 : le gris), v[2] : ColorMode ; v[3] :
        // 1 inversée ; v[4] : ChannelTo ; text : nom de la copie, couche d'origine, document ouvert (joined)
        CopyChannel,
        // Masques composés d'Imagine, sur le calque actif : v[0] : MaskPart, v[1] sa valeur, v[2] : rang du masque (−1 : le masque
        // choisi) ; text : le nom, pour MaskNamed
        MaskEdit,
        FillFrame, // le calque actif devient l'image du cadre de text ; v[0] : son rang, comme SelectLayer, v[1] : 1 une copie
        // Calques liés par propriété, d'après les calques sélectionnés : v[0] : les propriétés (SharedProperty), 0 : tout délier,
        // −1 : les calques sélectionnés quittent le lien
        PropertyLink,
        StylePreset, // style prédéfini de la bibliothèque, sur les calques choisis ; text : son nom ; v[0] : 1 ajouté aux effets
        SelectAndMask, // Sélectionner et masquer (Amélioration du contour) ; text : selectAndMaskOp
        // Masque déplacé d'un calque à l'autre (PhotoCraft layerMask.moveTo) ; text : les deux noms (joined), le premier vide pour le
        // calque actif ; v[0] : 1 le masque vectoriel, + 2 une copie ; v[1], v[2] : leurs rangs, comme SelectLayer
        MoveMask,
        Open, // Ouvrir ; text : le chemin, puis le format d'Ouvrir sous (joined), vide : celui du fichier
        AlignCanvas, // calques choisis alignés sur le canevas ; v[0] : le bord, dans l'ordre d'AlignEdge
        Batch, // Traitement par lots ; text : batchOp
        // Appliquer la composition de calques ; v[0] : 0 text est son nom, vide : le dernier état du document ; 1 v[1] est son rang
        // dans le panneau, depuis 1 ; 2 v[1] est son identifiant ; 3 text est « Trgt », « Nxt », « Prvs », « Frst », « Lst » ou « Al »
        ApplyComp,
        SplitChannels, // Diviser les couches
        MergeSpot, // Fusionner la couche de ton direct ; text : son nom, vide : la couche ciblée
        LinkState, // calques choisis ; v[0] : 1 liés, 0 déliés
        AlteredVideo, // v[0] : 1 la vidéo modifiée se montre, 0 le métrage
        VideoFile, // text : chemin ; v[0] : 0 un nouveau calque vidéo, 1 le métrage du calque actif
        TextList, // calques de texte choisis ; v[0] : la liste de tous leurs paragraphes (TextContent::List)
        AssignProfile, // Attribuer un profil ; text : un des profils livrés
        // Importer un fichier ; text : son chemin ; v[0] : 1 lié, + 2 l'écart en points ; v[1], v[2] : échelles en %, 0 celle de la
        // commande ; v[3], v[4] : l'écart au centre ; v[5] : l'angle
        PlaceFile,
        SmartFile, // le contenu de l'objet dynamique actif ; text : un chemin ; v[0] : SmartFileAction
        // Plan de travail d'après un groupe, et le fond du plan actif ; v[0] : Artboard::Background, v[1] à v[3] : sa couleur, de 0 à
        // 255 ; v[4] : 1 tous les plans choisis (Imagine seulement) ; text : la taille prédéfinie, puis pour BoardBackground le cadre du plan, haut;gauche;bas;droite (joined)
        BoardFromGroup,
        BoardBackground,
        CollapseGroups, // Réduire tous les groupes
        TextOptions, // les mêmes calques ; v[0] : la liste, v[1] : le lissage, −1 : gardés ; text : les réglages choisis (textOptions)
        StampDown, // Estampiller vers le bas, ou les calques choisis dans un nouveau calque
        Conditional, // Insérer une condition ; text : conditionalOp
        WebFile, // Exportation › Enregistrer pour le web ; text : webOp
        PasteAs, // Coller un dessin vectoriel venu d'ailleurs ; v[0] : PasteForm, sauf les pixels, qui sont edit.paste
        Last = PasteAs
    };
    static constexpr double kKept = 5e8;
    enum MaskPart { MaskChosen, MaskOperation, MaskInverted, MaskMoved, MaskNamed, MaskEnabled, MaskLinked, MaskDynamic }; // MaskMoved : le décalage ; MaskDynamic : ses réglages dans text (writeDynamicSettings)
    enum SmartFileAction { ReplaceContents, RelinkToFile, ExportContents, ConvertToLinked };
    enum PasteForm { PasteSmart, PastePixels, PastePath, PasteShape };
    enum Pick { Named, Front, Back, Above, Below, Background };
    enum Combine { Replace, Add, Subtract, Intersect };
    enum Unit { Pixels, Percent, Points };
    enum Source { Channel, Transparency, Target, Composite, LayerMask, VectorMask };
    enum WandFlags { AnyPlace = 4, AllLayers = 8, Recorded = 64 };             // pixels non contigus, tous les calques
    enum BucketFlags { Smooth = 1, Scattered = 2, Merged = 4, WithPattern = 8 }; // lissé, non contigus, tous les calques, motif
    enum FillSources { FillColor = 1, FillRotation = 2, FillScale = 4, FillMirror = 8 }; // les cases du contenu pris en compte
    enum ChannelFrom { NamedChannel, QuickMask, ColorOf, MaskOfLayer };
    enum ChannelTo { ThisDocument, OpenDocument, FreshDocument };
    // Transform : point de référence (0 centre, 1 à 4 les coins depuis le haut gauche, 5 à 8 les côtés depuis le haut), puis
    enum PathTarget { WorkPath, SavedPath, LayerPath, SymmetryAxes }; // SymmetryAxes : PathTransform seulement
    static constexpr int SymmetryCurves = 16; // v[1] de SymmetryPreset : un axe courbe (SymmetryCurve) à partir de ce rang
    enum SymmetryAction { SymmetryOff, SymmetryPreset, SymmetryOfPath, SymmetryLast, SymmetryHide };
    enum GradientParts { Line = 1, Stops = 2, Ratio = 4, Style = 8, Reversed = 16, Dither = 32, Angle = 64, Scale = 128, Aligned = 256, Offset = 512 };
    enum ObjectFlags { SampleAll = 1, HardEdge = 2, ObjectSubtract = 4, AtPoint = 8, Lassoed = 16 };
    enum BlendFlags { Interior = 1, Clipped = 2, Shapes = 4, MaskHides = 8, VectorMaskHides = 16 };
    // WithSelection, à la place du point de référence : des calques entiers malgré la sélection, qui les suit (Imagine seulement)
    enum TransformFlags { WithSelection = 9, InPoints = 16, Copy = 32, Outline = 64, MethodShift = 128 }; // ≥ 128 : 1 + Resample
    Kind kind = Kind::SetLayer;
    std::array<double, 6> v{};
    std::string text{};
    bool operator==(const Op&) const = default;
};
std::string value(const Op& o);
// Les cases du contenu pris en compte d'un Op::Fill : ses v[4]
int fillSources(bool color, const TurnedSources& turned);
TurnedSources turnedSources(int bits);
std::string colorText(const std::array<float, 3>& rgb); // la couleur d'un Op::Fill ou Stroke, de 0 à 1
std::optional<Op> op(const std::vector<std::string>& values);
std::vector<Op> ops(const std::vector<std::string>& values); // une étape peut en compter plusieurs ; vide : illisibles
// Deux textes dans un seul, et leur séparation
std::string joined(const std::string& a, const std::string& b);
// Dans le texte d'un Op::Play, une action ou un ensemble peut être dit par son rang dans le panneau, à partir de 1, au lieu de son
// nom : cette marque, puis le rang. Rien : c'est un nom
inline constexpr char kRankMark = '\x01';
std::optional<size_t> rankOf(const std::string& part);
std::pair<std::string, std::string> parted(const std::string& text);
// Traitement par lots d'un dossier, arrêté à la première erreur (PhotoCraft #17198)
struct BatchStep {
    enum class To { None, SaveAndClose, Folder };
    std::string input, output, action, set; // set vide : l'action se cherche dans l'ensemble qui joue, puis partout
    bool subfolders = false, overrideOpen = false, overrideSave = false, quietOpen = false, quietProfiles = false;
    To to = To::Folder;
    std::vector<BatchNamePart> naming{{BatchName::DocName, {}}, {BatchName::Extension, {}}};
    int startSerial = 1;
    BatchCompat compat;
    bool operator==(const BatchStep&) const = default;
};
Op batchOp(const BatchStep& b);
std::optional<BatchStep> batch(const Op& o);
// Insérer une condition : l'action jouée si elle est vraie, et sinon, comme le texte d'un Op::Play ; vide : aucune
struct Conditional {
    std::string condition, then, otherwise;
    bool operator==(const Conditional&) const = default;
};
Op conditionalOp(const Conditional& c);
std::optional<Conditional> conditional(const Op& o);
// La condition, vue du document actif (nullptr : aucun) ; unsaved : il a des modifications à enregistrer (PhotoCraft evaluate)
bool holds(std::string_view condition, const Document* doc, bool unsaved);
// Enregistrer pour le web : le fichier, ou le dossier où chaque document garde son nom (PhotoCraft #5305), et les réglages
struct WebExport {
    std::string path;
    bool folder = false;
    web::Settings settings{.matte = std::nullopt};
    int width = 0, height = 0, resample = 2; // 0 : la taille du document
    int slices = -1;                         // −1 l'image entière ; 0 toutes, 1 celles de l'utilisateur, 2 celles choisies
    bool html = false;
    std::vector<std::pair<Rgb8, Rgb8>> shifted; // couleurs décalées de la table
    bool operator==(const WebExport&) const = default;
};
Op webOp(const WebExport& w);
std::optional<WebExport> webExport(const Op& o);
// Une action du panneau : le rang de son ensemble, puis le sien
struct ActionPlace {
    size_t set = 0, action = 0;
    bool operator==(const ActionPlace&) const = default;
};
// Celle que nomme une étape Exécuter (le texte d'un Op::Play) lue dans l'ensemble from : dans l'ensemble qu'elle nomme ; sans
// lui, dans from, puis la seule de ce nom ailleurs. Rien : introuvable, ou plusieurs
std::optional<ActionPlace> called(const std::vector<ActionSet>& sets, const std::string& target, const std::string& from);
// Renommer une action ou un ensemble : les étapes Exécuter qui jouent cette action suivent (PhotoCraft #6772)
void renameAction(std::vector<ActionSet>& sets, ActionPlace at, const std::string& name);
void renameSet(std::vector<ActionSet>& sets, size_t set, const std::string& name);
// Une action à emporter seule (un droplet) : celles qu'elle appelle, de proche en proche, chacune dans son ensemble, et toutes
// leurs étapes Exécuter qui le nomment (PhotoCraft #6804)
struct CarriedAction {
    Action action;
    std::vector<ActionSet> library;
};
CarriedAction carried(const std::vector<ActionSet>& sets, ActionPlace at);
// Ce que disent les descripteurs gardés dans une valeur
std::optional<LayerStyle> style(const Op& o);
std::optional<FillContent> fill(const Op& o);
// Une boîte Couleur unie ou Motif (Op::EditFill) : ce qu'elle a changé, comme layer.fill.solidColor.set et layer.fill.pattern.set
// de PhotoCraft ; from, to : l'ancrage du motif avant et après. Rien : rien n'a changé
std::optional<Op> editFillOp(const FillContent& before, std::array<int, 2> from, const FillContent& after, std::array<int, 2> to);
// Un calque de remplissage de couleur unie (Op::NewFill) ; nom vide : numéroté ; sans couleur : celle de premier plan
struct LayerOptions;
Op newColorFillOp(const std::string& name, const std::optional<std::array<float, 3>>& rgb, const LayerOptions& options);
// Le même avec son contenu, un motif placé dans le document ; library : ce motif est dans la bibliothèque, son nom suffit
Op newFillOp(const std::string& name, const FillContent& content, const LayerOptions& options, bool library);
std::optional<FillContent> editedColor(const Op& o, std::shared_ptr<const CmykSpace> cmyk); // couleur, et encres exactes
struct NewText {
    TextContent text;       // tailles en points, matrice à poser
    double x = 0, y = 0;    // ancre, en pourcentage du document
    double scaleX = 1, scaleY = 1;
};
std::optional<NewText> newText(const Op& o);
// Les mêmes, dans l'autre sens. Un style à motifs garde ceux d'Imagine ; newTextOp : rien si l'évènement de Photoshop
// ne dit pas tout le texte
Op styleOp(const LayerStyle& s, const std::optional<GlobalLight>& light = {}); // light : l'éclairage global change aussi
std::optional<Op> newTextOp(const TextContent& t, int width, int height, double resolution);
// Réglages posés sur tout le texte des calques choisis, hors saisie. Corps et interligne en points : l'appelant les met à la
// résolution du document. Écrits « set textStyle » ou « set paragraphStyle » quand un de ces évènements les dit tous
struct TextOptions {
    CharPatch chars;
    ParaPatch paras;
    std::optional<TextContent::List> list;
    std::optional<TextContent::AntiAlias> antialias;
    bool empty() const { return chars.empty() && !paras.fields && !list && !antialias; }
};
Op textOptionsOp(const TextOptions& t);
std::optional<TextOptions> textOptions(const Op& o);
// Le dégradé d'un Op::Gradient enregistré avec ses couleurs
struct GradientLook {
    FillContent fill; // arrêts, transparence, lissage et méthode
    int opacity = 100, mode = 0;
    bool transparency = true;
};
std::optional<GradientLook> gradientLook(const Op& o);
std::string gradientText(const GradientLook& look);
// Remplissage d'après le contenu : les sept réglages, avec les retouches du Lasso et les traits de la Brosse d'échantillonnage,
// que Photoshop n'enregistre pas (une étape qui en a reste à Imagine)
Op contentFillOp(const CafRequest& request, bool sampleAll, int output);
std::optional<CafRequest> contentFill(const Op& o); // rien : illisible, ou des réglages retenus
// Déformation, marionnette et perspective, en pixels du document comme dans PhotoCraft ; flags : TransformFlags. Rien : illisible
Op warpOp(const img::Warp& w, int flags);
std::optional<img::Warp> warp(const Op& o);
Op puppetOp(const img::PuppetWarp& w, int flags);
std::optional<img::PuppetWarp> puppet(const Op& o);
Op planesOp(const std::vector<PerspectivePlane>& planes, int flags);
std::optional<std::vector<PerspectivePlane>> planes(const Op& o);
Op pathOp(const Path& p); // Op::SetPath
// Transformation d'un tracé (PhotoCraft, path.transform) : la matrice, ou la grille warp ; knots : ces points seulement
struct PathTransform {
    int target = Op::WorkPath; // Op::PathTarget
    std::string name;           // celui d'un tracé enregistré
    std::vector<std::pair<int, int>> knots;
    std::optional<Homography> matrix;
    std::optional<img::Warp> warp;
};
Op pathTransformOp(const PathTransform& t);
std::optional<PathTransform> pathTransform(const Op& o); // rien : illisible
// Un tracé retouché, entier : PhotoCraft le garde de même (path.set)
Op editPathOp(int target, const std::string& name, const std::string& label, const Path& path);
struct PathEdit {
    int target = Op::WorkPath;
    std::string name, label;
    Path path;
};
std::optional<PathEdit> pathEdit(const Op& o); // rien : illisible
Op gradientPresetOp(const img::GradientPreset& g, const std::optional<std::array<double, 2>>& at);
std::optional<img::GradientPreset> gradientPreset(const Op& o);
// Des suites de points (x;y…), comme en gardent Op::QuickSelect et Op::ObjectSelect
std::string pointsText(const std::vector<std::array<double, 2>>& points);
std::vector<std::array<double, 2>> points(const std::string& text); // vide : illisible
Op blendOptionsOp(const AdvancedBlending& a);
std::optional<AdvancedBlending> blendOptions(const Op& o);
Op scriptFillOp(const ScriptedPattern& fill, const std::string& pattern, double opacity, double mode, bool preserve);
std::optional<ScriptedPattern> scriptFill(const Op& o); // ses réglages ; le motif : parted(text).first
std::optional<Path> path(const Op& o);
// Sélectionner et masquer (PhotoCraft select.refineEdge, #31892) ; output : le rang de Session::RefineOutput, −1 : non dite
struct SelectAndMask {
    RefineParams params;
    bool decontaminate = false, allLayers = false;
    float amount = 100;
    int output = -1;
    // Étape propre à Imagine si le masque est explicitement ciblé ou si l'espace de travail a servi à peindre.
    bool targetMask = false;
    std::vector<EdgeStroke> strokes;
    std::vector<SelectionEdit> edits;
};
Op selectAndMaskOp(const SelectAndMask& s);
std::optional<SelectAndMask> selectAndMask(const Op& o); // rien : illisible
// Source d'une opération : « t » la couche ciblée, « m » et son rang une couleur de l'image fusionnée, « c » et son nom une
// couche alpha
struct CalculationInput {
    enum class Kind { Target, Merged, Channel } kind = Kind::Target;
    int color = 0;
    std::string name;
};
std::optional<CalculationInput> calculationSource(const std::string& text);
// Nom d'un ensemble ou d'une action livrés par Adobe : « $$$/chemin=Nom » se montre « Nom »
std::string shownName(const std::string& name);
// Rang de Photoshop (0 : l'arrière-plan) → place d'arrivée du calque i, -1 : impossible
struct Place {
    int at = -1, depth = 0; // pour Document::moveSubtree
};
Place moveTarget(const Document& doc, int i, int index);
int moveRank(const Document& doc, int i, Place to); // l'inverse ; −1 : aucun rang ne le dit

// Réglages du calque créé avec un réglage (« x:layer=mode;opacité;écrêté;étiquette »), après celui-ci
struct LayerOptions {
    int mode = 0, opacity = 100;
    bool clip = false;
    int color = 0;
    bool operator==(const LayerOptions&) const = default;
};
std::string value(const LayerOptions& o);
std::optional<LayerOptions> layerOptions(const std::vector<std::string>& values);

// Taille du document après l'étape, et sa résolution
struct Sized {
    int width = 0, height = 0;
    double resolution = 0;
};
Sized resolve(const ImageSize& s, int width, int height, double resolution);
Rect resolve(const CanvasSize& s, int width, int height, double resolution = 72);

} // namespace img::atn

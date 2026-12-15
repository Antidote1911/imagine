// Outils (ceux de Photoshop, dans l'ordre de sa barre d'outils) et leur état, partagé par tous les documents.
#pragma once

#include "core/translate.h"
#include "core/stroke.h"
#include "core/arthistory.h"
#include "core/heal.h"
#include "core/mixer.h"
#include "core/path.h"
#include "core/shapelibrary.h"
#include "core/brush.h"
#include "core/transform.h"
#include "core/perspective.h"
#include "core/warp.h"
#include "core/puppet.h"
#include "core/perspectivewarp.h"
#include "core/fill.h"
#include "core/pattern.h"
#include "core/retouch.h"
#include "core/adjust.h"

#include <QColor>
#include <QPointer>

#include <algorithm>
#include <cmath>

#include <array>
#include <QRectF>
#include <QString>

#include <map>
#include <optional>

#include <vector>

enum class Tool {
    Move, Artboard,
    RectMarquee, EllipseMarquee, SingleRowMarquee, SingleColumnMarquee,
    Lasso, PolygonLasso, MagneticLasso, SelectionBrush,
    ObjectSelection, QuickSelection, MagicWand,
    Crop, PerspectiveCrop, Slice, SliceSelect,
    Frame,
    Eyedropper, ColorSampler, Ruler, Note, Count,
    SpotHealing, Remove, Healing, Patch, ContentAwareMove, RedEye,
    Brush, Pencil, ColorReplacement, MixerBrush, AdjustmentBrush,
    CloneStamp, PatternStamp,
    HistoryBrush, ArtHistoryBrush,
    Eraser, BackgroundEraser, MagicEraser,
    Gradient, PaintBucket,
    Blur, Sharpen, Smudge,
    Dodge, Burn, Sponge,
    Pen, FreeformPen, CurvaturePen, AddAnchorPoint, DeleteAnchorPoint, ConvertPoint,
    Type, VerticalType, VerticalTypeMask, HorizontalTypeMask,
    PathSelection, DirectSelection,
    Rectangle, EllipseShape, Triangle, Polygon, Star, Line, CustomShape,
    Hand, RotateView,
    Zoom,
};

struct ToolInfo {
    Tool tool;
    const char* name; // nom de la version française de Photoshop
    const char* icon; // fichier de resources/icons, sans extension
    char key;         // raccourci du groupe, 0 si aucun
    bool done;        // l'outil fonctionne dans Imagine
};

const ToolInfo& toolInfo(Tool tool);
// Liste « Réglage » du Pinceau de réglage, dans l'ordre de Photoshop (séparateurs après Grain, Exposition et
// Correction sélective) ; sans réglage d'Imagine, l'entrée est grisée (Lumière, Couleur et vibrance par la Vibrance)
struct AdjustmentBrushEntry {
    const char* label; // à traduire dans le contexte « Tools »
    std::optional<img::Adjustment::Kind> kind;
    bool separatorAfter = false;
};
const std::vector<AdjustmentBrushEntry>& adjustmentBrushEntries();
// Rang de l'entrée d'un réglage, ou -1
int adjustmentBrushEntryOf(img::Adjustment::Kind kind);
// Un calque de réglage de la liste devenu actif y choisit son réglage, une fois par calque (règle de PhotoCraft) ;
// rend vrai si l'entrée a changé
struct ToolState;
namespace img {
struct Layer;
}
bool followAdjustmentLayer(ToolState& tools, const img::Layer* active);
QString toolName(Tool tool);
// Groupes de la barre d'outils : un bouton par groupe, les autres outils du groupe dans son menu.
const std::vector<std::vector<Tool>>& toolGroups();

// Réglages du pot de peinture et du dégradé (leurs barres d'options).
struct BucketSettings {
    bool usePattern = false; // source « Motif » au lieu de « Premier plan »
    int tolerance = 32; // 0 à 255
    bool antialias = true, contiguous = true, allLayers = false;
    int opacity = 100; // %
    img::BlendMode mode = img::BlendMode::Normal;
};
// Tampon de duplication : la source se pose par Alt + clic ; « Aligné » garde le décalage d'un trait à l'autre
enum class CloneSample { Current, CurrentAndBelow, All };
// Une des cinq sources du panneau Source de duplication (Tampon de duplication et Correcteur) : point source, document
// et calque où il a été posé, transformation (règles de PhotoCraft, clone_source.rs)
struct CloneSlot {
    std::optional<QPointF> source;     // point source, en pixels du document source
    QPointer<QObject> owner;           // session du document source (nulle s'il est fermé)
    QString document, layer;           // noms montrés par le panneau
    std::optional<QPointF> offset;     // destination − source du trait de départ, gardé avec « Aligné »
    double width = 100, height = 100;  // L et H, en %
    double rotation = 0;               // degrés, sens inverse des aiguilles d'une montre à l'écran
    bool flipH = false, flipV = false;
    bool linked = false;               // « Conserver les proportions »
    bool identity() const { return std::abs(width - 100) < 1e-9 && std::abs(height - 100) < 1e-9 && std::abs(std::remainder(rotation, 360.0)) < 1e-9 && !flipH && !flipV; }
    // Matrice destination → source (2 × 2, par lignes) : l'inverse de « échelle puis rotation »
    std::array<double, 4> matrix() const;
};
// Incrustation : la source montrée sous la forme (ou sur toute l'image) avant de peindre
struct CloneOverlay {
    bool show = true;
    int opacity = 100;      // %
    bool clipped = true;    // « Écrêté » : seulement dans la forme
    bool autoHide = true;   // masquée pendant le trait
    bool invert = false;
    int blend = 0;          // Normal, Obscurcir, Eclaircir, Différence
};
struct CloneSettings {
    img::BrushSettings brush{.size = 50, .hardness = 0};
    bool aligned = true;
    CloneSample sample = CloneSample::Current;
    bool ignoreAdjustments = false; // « Ignorer les calques de réglage lors de la duplication »
    std::array<CloneSlot, 5> sources;
    int active = 0;
    CloneOverlay overlay;
    CloneSlot& slot() { return sources[static_cast<size_t>(std::clamp(active, 0, 4))]; }
    const CloneSlot& slot() const { return sources[static_cast<size_t>(std::clamp(active, 0, 4))]; }
};
// Correcteur : le point source est celui du Tampon de duplication (panneau Source de duplication commun)
struct HealSettings {
    img::BrushSettings brush{.size = 19, .hardness = 1};
    bool replace = false; // mode « Remplacer » : la source sans correction
    bool aligned = false;
    bool usePattern = false; // Source : « Motif » (sinon « Echantillonnée »)
    CloneSample sample = CloneSample::Current;
    bool ignoreAdjustments = false;
    std::optional<QPointF> offset;
};
// Outil Pièce : « Source » (la sélection est réparée) ou « Destination » (la sélection répare l'endroit visé)
struct PatchSettings {
    bool extend = false;       // Déplacement basé sur le contenu : « Etendre » (sinon « Déplacer »)
    bool contentAware = false; // « Pièce : Contenu pris en compte »
    bool destination = false;
    bool transparent = false;
};
// Outil Supprimer
struct RemoveSettings {
    img::BrushSettings brush{.size = 50, .hardness = 1};
    bool allLayers = true;
};
// Correcteur localisé
struct SpotHealSettings {
    img::BrushSettings brush{.size = 19, .hardness = 1};
    bool replace = false;
    img::SpotType type = img::SpotType::ContentAware;
    bool allLayers = false;
};
struct MagicEraserSettings {
    int tolerance = 32; // 0 à 255
    bool antialias = true, contiguous = true, allLayers = false;
    int opacity = 100; // %
};
// Outil Œil rouge : « Taille de la pupille » et « Quantité d'obscurcissement », en %
struct RedEyeSettings {
    int pupil = 50, darken = 50;
};
// « Mode » de la gomme : pinceau (bord adouci), crayon (bord net), pavé (carré de 16 pixels d'écran)
enum class EraserMode { Brush, Pencil, Block };

// Style d'un rectangle tracé (Rectangle et Ellipse de sélection, outil Tranche) : Normal, Proportions fixes
// (L : H, 1 : 1 par défaut) ou Taille fixe (64 × 64 px par défaut), comme dans Photoshop
struct RectStyle {
    enum Kind { Normal, FixedRatio, FixedSize };
    int kind = Normal;
    double ratioW = 1, ratioH = 1;
    int sizeW = 64, sizeH = 64;
};
struct SelectionToolSettings {
    int feather = 0; // px
    bool antialias = true;
    RectStyle style;
};
// Outils Tranche et Sélection de tranche
struct SliceSettings {
    RectStyle style;
    bool hideAuto = false; // « Masquer les tranches automatiques »
};
// Sélection rapide : forme de 30 px (Photoshop) ; « Nouvelle sélection » passe à « Ajouter » après le premier trait
struct QuickSelectSettings {
    img::BrushSettings brush{.size = 30, .hardness = 1};
    bool allLayers = false;
    img::Mask::Op op = img::Mask::Op::Replace;
};
// Sélection d'objet : outil de recherche d'objets (un clic prend l'objet sous le pointeur), mode Rectangle ou
// Lasso, échantillonner tous les calques, soustraction d'objet (Alt : l'objet trouvé dans la forme est retiré)
struct ObjectSelectSettings {
    bool finder = true;
    bool lasso = false;
    bool allLayers = false;
    bool subtract = true;
};
struct WandSettings {
    int sampleSize = 1; // « Taille d'échantillonnage » : côté du carré moyenné (1 : échantillon ponctuel)
    int tolerance = 32; // 0 à 255
    bool antialias = true, contiguous = true, allLayers = false;
};
struct GradientSettings {
    // Dégradé choisi : par défaut « Premier plan vers arrière-plan », comme dans Photoshop
    img::GradientPreset preset{img::translate("core", "Premier plan vers arrière-plan"), {{0, img::GradientPreset::Source::Foreground, {}}, {1, img::GradientPreset::Source::Background, {}}}, {}};
    img::GradientType type = img::GradientType::Linear;
    bool reverse = false, dither = true;
    bool transparency = true; // décochée : les arrêts d'opacité sont ignorés
    int opacity = 100; // %
    img::BlendMode mode = img::BlendMode::Normal;
};

// Outils de retouche (Goutte d'eau, Netteté, Doigt, Densité −, Densité +, Eponge) : chacun garde sa forme et ses
// réglages, avec les valeurs par défaut de Photoshop
struct RetouchToolSettings {
    img::BrushSettings brush{.size = 50, .hardness = 0, .spacing = 0.25f};
    img::RetouchSettings retouch;
};
RetouchToolSettings defaultRetouch(Tool tool);

inline img::Rgba8 toRgba8(const QColor& c)
{
    return {static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue()), static_cast<uint8_t>(c.alpha())};
}

// Transformation manuelle en cours. Le point de référence (centre de la boîte de départ) arrive en (x, y),
// puis la boîte est mise à l'échelle, inclinée et tournée autour de lui. La barre d'options montre ces valeurs.
struct TransformState {
    bool active = false;
    QRectF box;          // pixels de départ, en coordonnées du document
    double x = 0, y = 0; // position du point de référence après transformation
    double scaleX = 1, scaleY = 1;
    double angle = 0;            // degrés, sens horaire
    double skewX = 0, skewY = 0; // degrés
    bool link = true;            // « Conserver les proportions » pour les poignées d'angle
    img::Resample method = img::Resample::Bicubic;

    // Torsion et Perspective : les quatre coins (haut gauche, haut droit, bas droit, bas gauche) posés librement,
    // en coordonnées du document ; la transformation devient l'homographie de la boîte sur ces coins
    std::optional<std::array<QPointF, 4>> quad;
    void makeQuad(); // passe en coins libres, depuis la transformation affine du moment
    std::optional<img::Homography> homography() const;

    // Déformation : la grille de Bézier (ou l'un des styles de Photoshop) posée sur la boîte, en coordonnées du
    // document. Grille : 0 par défaut, 3 à 5 pour 3 × 3 à 5 × 5. Un fractionnement armé (bouton de la barre
    // d'options ou commande du menu) se place au clic suivant.
    std::optional<img::Warp> warp;
    int warpGrid = 0;
    std::optional<img::WarpSplit> pendingSplit;
    void makeWarp(); // passe en déformation, depuis la transformation du moment

    // Edition › Déformation de la marionnette : les épingles et les options de la barre ; épingles choisies ; pas
    // annulables propres à la déformation (Ctrl+Z et Ctrl+Maj+Z pendant qu'elle est ouverte, comme dans Photoshop)
    struct Puppet {
        img::PuppetWarp warp;
        bool showMesh = true;
        std::vector<int> selected;
        std::vector<std::vector<img::PuppetPin>> undo, redo;
    };
    std::optional<Puppet> puppet;
    // Edition › Déformation de perspective : les plans, le mode (Disposition ou Déformation), le plan choisi, et les
    // pas annulables propres à la déformation
    struct PerspectiveWarp {
        std::vector<img::PerspectivePlane> planes;
        bool warping = false;
        int selected = -1;
        std::vector<std::vector<img::PerspectivePlane>> undo, redo;
    };
    std::optional<PerspectiveWarp> perspective;

    // Echelle basée sur le contenu : seules la taille et la position changent ; Quantité (%), Protéger (couche
    // alpha, -1 : Sans), Protéger les tons chair
    bool contentAware = false;
    double casAmount = 100;
    int casProtect = -1;
    bool casSkin = false;

    void start(const QRectF& sourceBox);
    QPointF reference() const { return box.center(); }
    // Matrices : rotation × inclinaison (2 × 2, sans échelle) et transformation complète.
    void linear(double m[4], bool withScale) const;
    img::Affine matrix() const;
    QPointF map(QPointF p) const;
    bool isIdentity() const;
};

struct ToolState {
    Tool tool = Tool::Brush;
    // Arrêts du dégradé de l'outil Dégradé, avec les couleurs de premier plan et d'arrière-plan du moment
    img::GradientStops gradientStops() const
    {
        const auto rgb = [](const QColor& c) { return std::array<float, 3>{static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF())}; };
        img::GradientStops stops = img::resolveGradient(gradient.preset, rgb(foreground), rgb(background));
        if (!gradient.transparency)
            for (auto& s : stops) s.second[3] = 1.0f;
        return stops;
    }
    img::Pattern pattern = img::builtinPatterns()[0].items[0]; // motif choisi (panneau Motifs, sélecteurs)
    img::BrushSettings patternStamp{.size = 50, .hardness = 0}; // Tampon de motif
    bool patternAligned = true;
    img::BrushSettings brush; // chaque outil garde ses réglages, comme dans Photoshop
    img::BrushSettings eraser{.smoothing = {.amount = 0}}; // gomme : sans lissage au départ (règle de PhotoCraft)
    img::BrushSettings pencil{.size = 1, .hardness = 1, .aliased = true}; // crayon : 1 px par défaut, comme Photoshop
    bool autoErase = false;            // crayon : « Effacement automatique »
    // Symétrie de peinture (pinceau, crayon, gomme) : active si présente
    std::optional<img::Symmetry> symmetry;
    bool symmetryTool() const { return tool == Tool::Brush || tool == Tool::Pencil || tool == Tool::Eraser; }
    img::BrushSettings historyBrush{.size = 50, .hardness = 0}; // Forme d'historique
    // Pinceau mélangeur : forme, réglages (valeurs de départ de PhotoCraft) et peinture portée entre les traits
    img::BrushSettings mixerBrush{.size = 30, .hardness = 1};
    img::MixerSettings mixer;
    img::MixerState mixerState;
    bool mixerSampleAll = false;
    // Forme d'historique artistique : forme, Style, Zone (px), Tolérance (%)
    img::BrushSettings artHistoryBrush{.size = 20, .hardness = 0};
    img::ArtStyle artStyle = img::ArtStyle::TightShort;
    int artArea = 50, artTolerance = 0;
    bool eraseToHistory = false;       // gomme : « Effacer de l'historique »
    EraserMode eraserMode = EraserMode::Brush;
    QColor foreground = Qt::black;
    QColor background = Qt::white;
    bool zoomOut = false; // outil Zoom : mode zoom arrière
    bool zoomScrubby = true;      // outil Zoom : « Zoom dynamique » (glisser à gauche ou à droite zoome)
    bool zoomAllWindows = false;  // outil Zoom : « Zoom toutes fenêtres »
    bool zoomResizeWindows = false; // outil Zoom : « Redimensionner les fenêtres » (fenêtres flottantes)
    bool handScrollAll = false;   // outil Main : « Défilement de toutes les fenêtres » (Maj fait de même)
    bool animatedZoom = true;     // Préférences › Outils › « Zoom animé » : bouton maintenu, zoom continu
    bool zoomResizesWindows = false; // Préférences › Outils › « Le zoom redimensionne les fenêtres » (clavier)
    bool zoomClickedToCenter = false; // Préférences › Outils › « Zoomer sur le point cliqué » : il vient au centre
    bool rotateAll = false; // outil Rotation de l'affichage : « Pivoter toutes les fenêtres »
    bool wheelZooms = false; // Préférences › Outils › « Zoom avec la molette de défilement »
    img::Mask::Op selectionOp = img::Mask::Op::Replace; // nouvelle sélection, ajouter, soustraire, intersection
    // « Contour progressif » et « Lissage » : chaque outil de sélection garde les siens, comme dans Photoshop
    std::map<Tool, SelectionToolSettings> selectionTools;
    SelectionToolSettings& selectionSettings() { return selectionTools[tool]; }
    bool cropDelete = true; // recadrage : « Supprimer les pixels rognés »
    // Correction de perspective par recadrage : L et H du résultat (0 : vides, la taille vient de la perspective),
    // « Afficher la grille »
    int perspectiveWidth = 0, perspectiveHeight = 0;
    // Outils de tracé : opération des nouveaux sous-tracés, « Ajout/suppression auto » (Plume), « Courbe
    // d'ajustement » de la Plume libre (pixels)
    img::PathOp pathOp = img::PathOp::Combine;
    bool autoAddDelete = true;
    double curveFit = 2;
    // Options de tracé (engrenage des plumes et des formes) : épaisseur (1 à 10 px) et couleur d'affichage des tracés
    int pathThickness = 1;
    bool pathAlignToCanvas = false; // Alignement des tracés › Aligner sur : Sélection (faux) ou Zone de travail
    bool rubberBand = false;
    bool penShape = false; // mode des plumes : Forme (vrai : un calque de forme) ou Tracé // Plume › Élastique : le segment suivant suit le pointeur (désactivé, comme Photoshop)
    QColor pathColor{0, 120, 215}; // « Par défaut »
    static bool pathTool(Tool t)
    {
        return t == Tool::Pen || t == Tool::FreeformPen || t == Tool::CurvaturePen || t == Tool::AddAnchorPoint || t == Tool::DeleteAnchorPoint ||
               t == Tool::ConvertPoint || t == Tool::PathSelection || t == Tool::DirectSelection;
    }
    bool perspectiveGrid = true;
    // Outils de forme (Rectangle, Ellipse, Triangle, Polygone, Trait), réglages de la barre d'options de Photoshop
    enum class ShapeMode { Shape, Path, Pixels };
    struct ShapeSettings {
        ShapeMode mode = ShapeMode::Shape;
        bool newLayer = true;     // opération « Nouveau calque » (mode Forme) ; sinon pathOp sur le calque de forme actif
        QColor fill;              // Fond des calques de forme ; non valide : la couleur de premier plan
        // Contour des calques de forme (Photoshop : aucun par défaut, 1 px, à l'intérieur, extrémités plates,
        // angles en onglet) ; stroke non valide : pas de contour
        QColor stroke;
        double strokeWidth = 1;
        img::StrokeAlign strokeAlign = img::StrokeAlign::Inside;
        img::LineCap strokeCap = img::LineCap::Butt;
        img::LineJoin strokeJoin = img::LineJoin::Miter;
        int strokeDash = 0; // trait plein, tirets, points
        std::array<double, 4> radii{0, 0, 0, 0}; // rayons des coins du rectangle (px)
        double triangleRadius = 0, polygonRadius = 0;
        int sides = 5;            // Polygone : nombre de côtés
        int starPoints = 5;       // Étoile : nombre de branches (3 à 20), sommets intérieurs à la moitié du rayon
        std::optional<img::ShapePreset> custom; // Forme personnalisée choisie ; vide : la première forme prédéfinie
        double starIndent = 0;    // « Indentation des côtés en étoile » (%) ; 0 : polygone
        double weight = 1;        // Trait : épaisseur (px)
        bool arrowStart = false, arrowEnd = false;
        double arrowWidth = 500, arrowLength = 1000, arrowConcavity = 0; // % de l'épaisseur, concavité en %
        // Mode Pixels
        img::BlendMode blend = img::BlendMode::Normal;
        int opacity = 100;
        bool antialias = true;
    } shape;
    static bool shapeTool(Tool t)
    {
        return t == Tool::Rectangle || t == Tool::EllipseShape || t == Tool::Triangle || t == Tool::Polygon || t == Tool::Star || t == Tool::Line ||
               t == Tool::CustomShape;
    }
    // Outil Image (cadres), réglages de la barre d'options (ordre et valeurs de PhotoCraft) : forme des nouveaux cadres
    // (0 Rectangle, 1 Ellipse, 2 Triangle, 3 Polygone, 4 Forme personnalisée), rayon des coins, côtés et étoile du
    // polygone, forme personnalisée et contour (aucun par défaut ; 1 px, centré)
    struct FrameSettings {
        int shape = 0;
        double radius = 0;
        ShapeSettings s = [] {
            ShapeSettings t;
            t.strokeAlign = img::StrokeAlign::Center;
            return t;
        }();
    } frame;
    static Tool frameShapeTool(int shape);
    // Outil Plan de travail : taille du prochain plan (celle de « iPhone 8/7/6 » au départ, comme PhotoCraft), mode
    // « Ajouter un nouveau plan de travail » (un clic pose un plan), et la taille du plan choisi, que la barre montre
    struct ArtboardSettings {
        int width = 750, height = 1334;
        bool adding = false;
        std::optional<QSize> board;
    } artboard;
    ShapeSettings frameShapeSettings() const; // réglages de forme du cadre, rayon compris
    // Forme de l'outil tool dans le rectangle (x, y, w, h) ; le Trait va de (x, y) à (x + w, y + h)
    static img::Path shapePath(Tool tool, const ShapeSettings& s, double x, double y, double w, double h);
    // Outils Texte : réglages de la barre d'options (police, style, taille, lissage, alignement) pour le texte
    // suivant ; la couleur est celle de premier plan
    img::TextContent text;
    static bool typeTool(Tool t) { return t == Tool::Type || t == Tool::VerticalType || t == Tool::HorizontalTypeMask || t == Tool::VerticalTypeMask; }
    static bool typeMaskTool(Tool t) { return t == Tool::HorizontalTypeMask || t == Tool::VerticalTypeMask; }
    static QString shapeBaseName(Tool tool); // « Rectangle », « Ellipse »… (nom des calques de forme)
    static img::ShapePreset customShape(const ShapeSettings& s); // la forme personnalisée en cours
    static std::optional<img::ShapeStroke> shapeStroke(const ShapeSettings& s); // le contour réglé (vide : aucun)
    BucketSettings bucket;
    MagicEraserSettings magicEraser;
    HealSettings heal;
    SpotHealSettings spotHeal;
    PatchSettings patch;
    RemoveSettings remove;
    RedEyeSettings redEye;
    CloneSettings clone;
    WandSettings wand;
    QuickSelectSettings quick;
    ObjectSelectSettings object;
    SliceSettings slice;
    // Outil Déplacement : « Sélection automatique » (Calque ou Groupe : le groupe le plus extérieur) et « Options de
    // transf. » (cadre de sélection du calque, dont les poignées lancent la transformation manuelle)
    struct MoveSettings {
        bool autoSelect = false;
        bool autoGroup = false;
        bool transformControls = false;
    } move;
    // Pinceau de sélection : sa propre forme (200 px, nette, opacité 100 %, comme PhotoCraft) et Ajouter/Soustraire
    // Outil Pinceau de réglage (Photoshop 2025) : le réglage choisi (rang dans adjustmentBrushEntries()), Ajouter ou
    // Soustraire, la forme (100 px, dureté 0 %, relevés par PhotoCraft), « Choisir un objet » (une fois), Incrustation
    struct AdjustmentBrushSettings {
        img::BrushSettings brush{.size = 100, .hardness = 0};
        int entry = 4; // Niveaux : Lumière, que Photoshop choisit d'abord, n'est pas fait
        bool subtract = false, chooseObject = false, overlay = false;
        uint64_t followed = 0; // calque déjà suivi par la liste (identifiant), pour qu'un choix fait ensuite tienne
    } adjustmentBrush;
    struct SelectionBrushSettings {
        img::BrushSettings brush{.size = 200, .hardness = 1};
        bool subtract = false;
    } selectionBrush;
    // Lasso magnétique : Largeur (px), Contraste (%), Fréquence, valeurs par défaut de Photoshop
    struct MagneticLassoSettings {
        int width = 10, contrast = 10, frequency = 57;
    } magnetic;
    // Outil Annotation : auteur et couleur des nouvelles notes (jaune pâle de Photoshop)
    QString noteAuthor;
    QColor noteColor{255, 255, 130};
    GradientSettings gradient;
    TransformState transform;
    std::optional<TransformState> lastTransform; // pour Edition › Transformation › Répéter

    std::map<Tool, RetouchToolSettings> retouchTools;
    RetouchToolSettings& retouchSettings(Tool t)
    {
        auto it = retouchTools.find(t);
        if (it == retouchTools.end()) it = retouchTools.emplace(t, defaultRetouch(t)).first;
        return it->second;
    }

    bool retouching() const
    {
        return tool == Tool::Blur || tool == Tool::Sharpen || tool == Tool::Smudge || tool == Tool::Dodge || tool == Tool::Burn || tool == Tool::Sponge ||
               tool == Tool::ColorReplacement || tool == Tool::BackgroundEraser;
    }
    bool painting() const
    {
        return tool == Tool::Brush || tool == Tool::Pencil || tool == Tool::Eraser || tool == Tool::CloneStamp || tool == Tool::PatternStamp || tool == Tool::HistoryBrush ||
               tool == Tool::AdjustmentBrush ||
               tool == Tool::ArtHistoryBrush || tool == Tool::MixerBrush ||
               tool == Tool::Healing || tool == Tool::SpotHealing || tool == Tool::Remove ||
               retouching();
    }
    bool marquee() const
    {
        return tool == Tool::RectMarquee || tool == Tool::EllipseMarquee || tool == Tool::SingleRowMarquee || tool == Tool::SingleColumnMarquee;
    }
    bool lasso() const { return tool == Tool::Lasso || tool == Tool::PolygonLasso; }
    img::BrushSettings& activeBrush()
    {
        if (retouching()) return retouchSettings(tool).brush;
        if (tool == Tool::CloneStamp) return clone.brush;
        if (tool == Tool::Healing) return heal.brush;
        if (tool == Tool::SpotHealing) return spotHeal.brush;
        if (tool == Tool::Remove) return remove.brush;
        if (tool == Tool::HistoryBrush) return historyBrush;
        if (tool == Tool::ArtHistoryBrush) return artHistoryBrush;
        if (tool == Tool::MixerBrush) return mixerBrush;
        if (tool == Tool::PatternStamp) return patternStamp;
        if (tool == Tool::QuickSelection) return quick.brush;
        if (tool == Tool::SelectionBrush) return selectionBrush.brush;
        if (tool == Tool::AdjustmentBrush) return adjustmentBrush.brush;
        return tool == Tool::Eraser ? eraser : tool == Tool::Pencil ? pencil : brush;
    }
};

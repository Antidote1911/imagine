// Outils (noms, groupes et réglages de départ de PhotoCraft) et leur état, partagé par tous les documents.
#pragma once

#include "core/translate.h"
#include "core/channels.h"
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
#include "core/cropframe.h"
#include "core/puppet.h"
#include "core/perspectivewarp.h"
#include "core/fill.h"
#include "core/outlinefill.h"
#include "core/brushpresets.h"
#include "core/pattern.h"
#include "core/readout.h"
#include "core/retouch.h"
#include "core/adjust.h"
#include "toolcolor.h"
#include "typefields.h"

#include <QColor>
#include <QPointer>

#include <algorithm>
#include <cmath>

#include <array>
#include <QRectF>
#include <QSize>
#include <QStringList>
#include <QSet>
#include <QString>

#include <functional>
#include <map>
#include <optional>
#include <utility>

#include <vector>

namespace img::atn {
struct TextOptions;
}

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
    OutlineFill, // ajouté à la fin pour garder les numéros enregistrés des outils
};

struct ToolInfo {
    Tool tool;
    const char* name; // nom du catalogue français de PhotoCraft
    const char* icon; // fichier de resources/icons, sans extension
    char key;         // raccourci du groupe, 0 si aucun
    bool done;        // l'outil fonctionne dans Imagine
};

const ToolInfo& toolInfo(Tool tool);
namespace img {
struct Layer;
struct PixelFormat;
}
// Liste « Réglage » du Pinceau de réglage, dans l'ordre de Photoshop (séparateurs après Grain, Exposition et
// Correction sélective). Couleur et vibrance s’appuie sur le calque Vibrance.
struct AdjustmentBrushEntry {
    const char* label; // à traduire dans le contexte « Tools »
    std::optional<img::Adjustment::Kind> kind;
    bool separatorAfter = false;
};
const std::vector<AdjustmentBrushEntry>& adjustmentBrushEntries();
// Le calque que crée une entrée dans un document de format f : hors du RVB 8 et 16 bits, Lumière fait un calque
// Luminosité/Contraste (PhotoCraft #25441)
// Lumière n'existe qu'en RVB 8 et 16 bits : ailleurs, un calque Luminosité/Contraste en tient lieu (PhotoCraft #6543)
img::Adjustment::Kind heldAdjustment(img::Adjustment::Kind kind, const img::PixelFormat& f);
img::Adjustment adjustmentBrushLayer(const AdjustmentBrushEntry& entry, const img::PixelFormat& f);
// Un trait peint-il dans le masque du calque actif au lieu d'en créer un ? Lumière prend aussi, dans tout document, un calque
// Luminosité/Contraste, dont les valeurs restent
bool adjustmentBrushPaints(const AdjustmentBrushEntry& entry, const img::Layer* active);
// Le calque actif est de ce réglage mais sans masque : un second au-dessus l'appliquerait deux fois, le trait est refusé
// (PhotoCraft #31669)
bool adjustmentBrushNeedsMask(const AdjustmentBrushEntry& entry, const img::Layer* active);
// Rang de l'entrée d'un réglage, ou -1
int adjustmentBrushEntryOf(img::Adjustment::Kind kind);
// L'entrée est-elle proposée (non grisée) dans un document de format f ? Relevés de PhotoCraft (enabled_in) : Couleur et
// vibrance hors du RVB 8 et 16 bits, les réglages de couleur en niveaux de gris, ceux que le CMJN et le Lab n'ont pas, et en
// 32 bits les quatre derniers. Bitmap, Couleurs indexées, Bichromie et Multicouche ne grisent rien de plus.
bool adjustmentBrushOffered(const AdjustmentBrushEntry& entry, const img::PixelFormat& f);
// Le choix reste affiché bien que grisé, et l'outil refuse de peindre : Couleur et vibrance ou Grain en niveaux de gris,
// Couleur et vibrance en RVB 32 bits et en Lab (PhotoCraft #25443, #28455)
bool adjustmentBrushUnavailable(const AdjustmentBrushEntry& entry, const img::PixelFormat& f);
// Rang de l'entrée dont l'outil se sert dans un document de format f : le choix s'il est proposé, sinon la première entrée
// proposée (le choix, lui, reste)
int adjustmentBrushEntryIn(int entry, const img::PixelFormat& f);
// Un calque de réglage de la liste devenu actif y choisit son réglage, une fois par calque (règle de PhotoCraft) ;
// rend vrai si l'entrée a changé
struct ToolState;
bool followAdjustmentLayer(ToolState& tools, const img::Layer* active, const img::PixelFormat& format);
// Un trait peint-il dans le masque du calque actif ? Sinon, il crée son propre calque
bool adjustmentBrushInto(const ToolState& tools, const img::Layer* active, const img::PixelFormat& format);
// Un préréglage d'outil ou Réinitialiser change le mode : sur le masque du réglage actif, ses couleurs le suivent (PhotoCraft #31172)
bool adjustmentBrushMode(ToolState& tools, bool subtract, const img::Layer* active, const img::PixelFormat& format);
// La couleur de premier plan a changé (X, D, nuancier…) pendant le Pinceau de réglage
void adjustmentBrushColor(ToolState& tools, const img::Layer* active);
QString toolName(Tool tool);
QString toolAbout(Tool tool); // une ligne sur ce que fait l'outil (info-bulles enrichies)
// Lettre de l'outil : celle que l'utilisateur lui a donnée (0 : aucune), sinon celle d'origine. Les outils d'une même
// lettre forment un groupe que Maj + lettre parcourt (règle de PhotoCraft)
char toolKey(Tool tool);
QStringList toolBindings(Tool tool); // lettre principale, suivie des autres lettres dans l'ordre de saisie
bool defaultToolLetter(char key); // un outil a cette lettre, et ses lettres sont celles d'origine
void setToolBindings(const std::map<Tool, QStringList>& changes);
// Enregistre des lettres ; celles d'origine ne sont pas gardées
void setToolKeys(const std::map<Tool, char>& keys);
// Commande hors des menus qui tient une lettre (D, F, X), ou vide : un outil ne peut pas la prendre
QString fixedLetterCommand(char key);
// Fichiers .tbr (Personnaliser la barre d'outils) : la clé de quatre lettres d'un outil, et l'outil d'une clé
const char* toolFileKey(Tool tool);
std::optional<Tool> toolOfFileKey(const std::string& key);
// Le nom sans « Outil » (historique, barre d'état)
QString toolShortName(Tool tool);
// Groupes de la barre d'outils : un bouton par groupe, les autres outils du groupe dans son menu.
const std::vector<std::vector<Tool>>& toolGroups();

// Formes de départ des outils (PhotoCraft, tool_options.rs) : pas de 25 %, et la pression du stylet n'est pas imposée
// par la barre d'options. penBrush : la taille suit la pression par la dynamique de forme
inline img::BrushSettings startBrush(float size, float hardness, float smoothing = 0.1f)
{
    img::BrushSettings b{.size = size, .hardness = hardness, .spacing = 0.25f, .pressureSize = false};
    b.smoothing.amount = smoothing;
    return b;
}
inline img::BrushSettings penBrush(float size, float hardness, float smoothing = 0.1f)
{
    img::BrushSettings b = startBrush(size, hardness, smoothing);
    b.shapeDynamics.enabled = true;
    b.shapeDynamics.size.control = img::BrushControl::PenPressure;
    b.shapeDynamics.roundness.minimum = 0.25f;
    return b;
}
// Le Pinceau et la Gomme partent aussi d'une Échelle d'inclinaison de 200 % (PhotoCraft #28527)
inline img::BrushSettings tiltBrush(float size, float hardness, float smoothing = 0.1f)
{
    img::BrushSettings b = penBrush(size, hardness, smoothing);
    b.shapeDynamics.tiltScale = 2;
    return b;
}
// Le Pinceau : ses sections éteintes ont leurs propres valeurs, celles qu'elles montrent une fois cochées (PhotoCraft #27447)
inline img::BrushSettings brushStartBrush()
{
    img::BrushSettings b = tiltBrush(13, 0);
    b.scattering.scatter.jitter = 0.3f;
    b.texture.eachTip = true;
    b.texture.mode = img::MaskMode::Height;
    b.dualBrush.mode = img::MaskMode::ColorBurn;
    b.dualBrush.flip = true;
    b.dualBrush.size = 25;
    b.colorDynamics.perTip = false;
    return b;
}
inline img::BrushSettings mixerStartBrush()
{
    img::BrushSettings b = startBrush(35, 0);
    b.transfer.enabled = true;
    b.transfer.flow.control = img::BrushControl::PenPressure;
    return b;
}
inline img::BrushSettings pencilStartBrush()
{
    img::BrushSettings b = penBrush(1, 1);
    b.aliased = true;
    return b;
}
// Formes nettes au pas de 10 % (Retirer, pinceaux de sélection et de réglage)
inline img::BrushSettings denseBrush(float size, float hardness)
{
    img::BrushSettings b = startBrush(size, hardness);
    b.spacing = 0.1f;
    return b;
}

// Réglages du pot de peinture et du dégradé (leurs barres d'options).
struct OutlineFillSettings {
    enum class Shape { Freehand, Rectangle, Ellipse };
    Shape shape = Shape::Freehand;
    img::OutlineFillOptions::Style style = img::OutlineFillOptions::Style::Fill;
    int width = 3, location = 1, opacity = 100;
    double feather = 0;
    img::BlendMode mode = img::BlendMode::Normal;
    bool antialias = true, average = false, allLayers = false, newLayer = false;
    bool makesLayer() const { return newLayer && mode != img::BlendMode::Clear; }
};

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
    bool linked = true;                // « Conserver les proportions » : L et H égales (PhotoCraft #27606)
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
    img::BrushSettings brush = startBrush(21, 0, 0);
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
    img::BrushSettings brush = penBrush(19, 1);
    bool replace = false; // mode « Remplacer » : la source sans correction
    bool aligned = false;
    bool usePattern = false; // Source : « Motif » (sinon « Echantillonnée »)
    CloneSample sample = CloneSample::Current;
    bool ignoreAdjustments = false;
    std::optional<QPointF> offset;
};
// Outil Pièce : « Source » (la sélection est réparée) ou « Destination » (la sélection répare l'endroit visé)
struct PatchSettings {
    // Déplacement basé sur le contenu : « Etendre » (sinon « Déplacer »), Structure (1 à 7), Couleur (0 à 10)
    bool extend = false;
    int structure = 4, color = 0;
    bool moveAllLayers = false;
    bool transformOnDrop = true; // « Transformer en cas de dépôt » : une boîte sur la pièce déposée (cochée au départ)
    bool contentAware = false; // « Pièce : Contenu pris en compte »
    bool destination = false;
    // Réglages de la Pièce normale que PhotoCraft garde sans qu'ils changent encore le résultat
    bool transparent = false;
    int diffusion = 5; // 1 à 7
    // Pièce selon le contenu : Structure, Couleur, « Échantillonner tous les calques »
    int patchStructure = 4, patchColor = 0;
    bool patchAllLayers = true;
};
// Outil Retirer
struct RemoveSettings {
    img::BrushSettings brush = denseBrush(19, 1);
    bool allLayers = false;
    bool afterEach = true;  // « Supprimer après chaque trait » ; sinon les traits attendent Entrée
    bool newLayer = false;  // « Créer un nouveau calque »
    bool subtract = false;  // « Soustraire de la zone peinte » (Alt fait de même)
    QColor overlay{236, 90, 170}; // Incrustation : couleur et opacité (%) de la zone peinte
    int overlayOpacity = 50;
};
// Correcteur localisé
struct SpotHealSettings {
    img::BrushSettings brush = startBrush(19, 1);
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
    double sizeW = 64, sizeH = 64; // pixels, arrondis seulement au moment de tracer
    int unitW = 0, unitH = 0;      // unités affichées, dans l'ordre de Preferences::unitPixels
};
struct SelectionToolSettings {
    double feather = 0; // px, au dixième (PhotoCraft #27212)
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
    img::BrushSettings brush = startBrush(30, 1);
    bool allLayers = false, enhanceEdge = false;
    img::Mask::Op op = img::Mask::Op::Replace;
};
// Sélection d'objet : outil de recherche d'objets (un clic prend l'objet sous le pointeur), mode Rectangle ou
// Lasso, échantillonner tous les calques, soustraction d'objet (Alt : l'objet trouvé dans la forme est retiré)
struct ObjectSelectSettings {
    bool finder = true;
    bool manualRefresh = false;
    bool showAll = false; // transitoire, jusqu'au changement d'outil
    int overlayColor = 6, overlayOpacity = 32, overlayOutline = 0;
    int overlayShow = 0; // automatique, toujours, jamais
    static constexpr std::array<QRgb, 13> colors{
        0x78adf6, 0x85dc6a, 0xb5dc6a, 0xdcd64b, 0xf79744, 0xfc5d5b, 0xcc1a7e,
        0xa96adc, 0x544be7, 0xb014c0, 0x1c8488, 0xf2f2f2, 0x1a1a1a};
    bool lasso = false;
    bool allLayers = false;
    bool subtract = true;
    bool hardEdge = true; // « Contour net » ; sinon le bord de l'objet est adouci
};
// Outil Recadrage (PhotoCraft) : proportions ou L x H x Résolution, incrustation, masque, remplissage
struct CropLength {
    double value = 0; // 0 : champ vide
    int unit = 0;     // px, in, cm, mm, pt, pc (Preferences::unitPixels) ; Columns, pour L et H du Recadrage
    static constexpr int Columns = 6; // de la taille des Préférences, gouttières comprises (PhotoCraft #16812)
    double pixels(double ppi) const;
    CropLength in(int other, double ppi) const; // la même longueur
    std::pair<double, double> limits(double ppi) const; // bornes de saisie dans l'unité du champ ; ppi 0 : 72
    bool operator==(const CropLength&) const = default;
};
struct CropSettings {
    enum Ratio { Free, Original, Sides, Size };
    enum Show { ShowAuto, ShowAlways, ShowNever };
    struct Target {
        double width = 0, height = 0; // pixels
        double resolution = 0;        // 0 : inchangée
    };
    Ratio ratio = Free;
    double sideWidth = 0, sideHeight = 0; // champs des proportions ; un seul rempli : sans contrainte
    CropLength width, height;             // L x H x Résolution
    double resolution = 0;                // 0 : celle du document
    bool perCentimeter = false;
    bool contentAware = false;
    img::CropGuide guide = img::CropGuide::Thirds;
    Show guideShow = ShowAlways;
    int orientation = 0; // 0 à 7, partagé par le Triangle et la Spirale d'or
    bool classic = false, autoCenter = true;
    bool showCropped = true, shield = true, autoOpacity = true;
    QColor shieldColor; // non valide : la couleur de la zone de travail
    int shieldOpacity = 75;
    bool straighten = false; // bouton Redresser enfoncé, le temps d'une ligne

    double ratioOf(QSize document, double dpi) const; // largeur / hauteur tenue par le cadre, 0 : libre
    std::optional<Target> target(double dpi) const;
    void setSide(int side, double value);
    void clear();
    void swapFields();          // bouton entre les champs
    bool swap(QSize document);  // touche X ; faux sans proportions
    void frontImage(QSize document, double dpi);
    QString presetName() const; // « 4 x 5 in 300 ppp », « 2 : 3 » ; vide s'il n'y a rien à garder
    double fieldPpi() const; // le champ Résolution en px/in, 0 : vide
    void setPerCentimeter(bool on, double high = 1e9, int decimals = 2); // la même résolution dans l'autre unité, high en px/in au plus
    static CropLength parseLength(const QString& text, int unit); // valeur NaN : saisie illisible
    static CropLength parseSize(const QString& text, int unit);   // de même, « 2 col » compris
    static QString unitSuffix(int unit);
    static QString lengthText(const CropLength& length);
    QStringList save() const; // réglage prédéfini : proportions et champs
    void load(const QStringList& fields);
    static const std::vector<CropSettings>& presets(); // réglages prédéfinis de Photoshop, dans l'ordre du menu
    bool samePreset(const CropSettings& o) const;
};
inline img::SampleLayers validSampleLayers(int which)
{
    return which >= 0 && which <= static_cast<int>(img::SampleLayers::AllNoAdjustments) ? static_cast<img::SampleLayers>(which) : img::SampleLayers::All;
}
inline int validSampleSize(int size, int fallback = 1)
{
    switch (size) {
    case 1: case 3: case 5: case 11: case 31: case 51: case 101: return size;
    default: return fallback;
    }
}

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
    img::GradientMethod method = img::GradientMethod::Smooth; // « Méthode », Lisse par défaut comme PhotoCraft (#12004)
    int opacity = 100; // %
    img::BlendMode mode = img::BlendMode::Normal;
    // Mode : Dégradé (faux, par défaut comme PhotoCraft : un calque de remplissage retouché sur l'image, #12015) ou
    // Dégradé classique (vrai : les pixels sont peints)
    bool classic = false;
};

// Outils de retouche (Goutte d'eau, Netteté, Doigt, Densité −, Densité +, Eponge) : chacun garde sa forme et ses
// réglages, avec les valeurs par défaut de Photoshop
struct RetouchToolSettings {
    img::BrushSettings brush = startBrush(65, 0);
    img::RetouchSettings retouch;
    bool allLayers = false; // « Échantillonner tous les calques » (Goutte d'eau, Netteté, Doigt)
};
RetouchToolSettings defaultRetouch(Tool tool);

inline img::Rgba8 toRgba8(const QColor& c)
{
    return {static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue()), static_cast<uint8_t>(c.alpha())};
}

// Lignes de repère de la grille de déformation (PhotoCraft #12501, #28970) : le bouton Paramètres de la barre d'options, et
// Édition › Transformation › Afficher/masquer les repères, qui passe de Toujours au dernier autre choix et retour
struct WarpGuides {
    enum class Show : uint8_t { Auto, Always, Never }; // Auto : pendant un glissement de la grille seulement
    int color = 1;    // rang dans colors() ; 0, Classique : le trait de la grille
    int opacity = 70; // %
    int density = 2;  // lignes par carreau, dans chaque sens
    Show show = Show::Always, other = Show::Auto; // other : le dernier choix qui n'est pas Toujours
    bool operator==(const WarpGuides&) const = default;

    static const std::vector<std::pair<const char*, QColor>>& colors(); // nom à traduire (contexte OptionsBar), couleur
    void setShow(Show s);
    void toggle() { setShow(show == Show::Always ? other : Show::Always); }
    static WarpGuides load();
    void save() const;
};

// Transformation manuelle en cours. Le point de référence (au départ le centre de la boîte) arrive en (x, y),
// puis la boîte est mise à l'échelle, inclinée et tournée autour de lui. La barre d'options montre ces valeurs.
struct TransformState {
    bool active = false;
    QRectF box;          // pixels de départ, en coordonnées du document
    double x = 0, y = 0; // position du point de référence après transformation
    double scaleX = 1, scaleY = 1;
    double angle = 0;            // degrés, sens horaire
    double skewX = 0, skewY = 0; // degrés
    // Quarts de tour de suite dans le même sens, et les valeurs que le dernier a laissées : au deuxième, la boîte se lit
    // L et H à −100 %, 0° (PhotoCraft #19623)
    int quarterTurns = 0;
    std::array<double, 3> quarterLeft{};
    bool link = true;            // « Conserver les proportions » pour les poignées d'angle
    // Interpolation choisie dans la barre d'options ; tant que rien n'y est choisi, celle de Préférences › Général ›
    // Interpolation de l'image (ToolState::followInterpolation, PhotoCraft #15898)
    img::Resample method = img::Resample::BicubicAutomatic;
    bool methodPicked = false;

    // Torsion et Perspective : les quatre coins (haut gauche, haut droit, bas droit, bas gauche) posés librement,
    // en coordonnées du document ; la transformation devient l'homographie de la boîte sur ces coins
    std::optional<std::array<QPointF, 4>> quad;
    void makeQuad(); // passe en coins libres, depuis la transformation affine du moment
    std::optional<img::Homography> homography() const;

    // Déformation : la grille de Bézier (ou l'un des styles de Photoshop) posée sur la boîte, en coordonnées du
    // document. Un fractionnement armé (bouton de la barre d'options ou commande du menu) se place au clic suivant.
    std::optional<img::Warp> warp;
    // Sur un calque de texte, warp ne tient qu'un style de Déformer le texte : le texte reste modifiable, sans grille ni poignée,
    // et ne se déplace que de pixels entiers (PhotoCraft #3004, #12499, #27831). Un Cylindre garde les siennes (#28577)
    bool typeWarp = false;
    bool typeStyle() const { return typeWarp && warp && warp->style != img::WarpStyle::Cylinder; }
    img::Warp typeWarpAtRest() const; // la déformation du texte avant son déplacement aux flèches
    void warpType(const img::TextContent& t); // celui du texte, ou Arc à 0
    QPointF typeShift() const { return {std::round(nudged[0]), std::round(nudged[1])}; }
    // La grille sans modification, là où la boîte ou le placement d'un objet dynamique la pose (PhotoCraft #27835) ; ses
    // carreaux peuvent différer de ceux de warp
    std::optional<img::BezierMesh> flat;
    // Déplacement de toute la déformation aux flèches : flat le suit, et un autre style le garde (PhotoCraft, SessionWarp::nudged)
    img::P2 nudged{0, 0};
    void nudgeWarp(double dx, double dy);
    void setWarpStyle(img::WarpStyle style); // un style de la liste ou Cylindre, sur la boîte ; seul Réinitialiser perd nudged
    bool hasWarpGrid(size_t columns, size_t rows) const; // la grille est déjà la régulière columns × rows
    // Une grille personnalisée de plusieurs carreaux repart à plat à une autre taille ; celle d'un carreau et un style
    // gardent leur forme. warpGridLoses : des points ont été déplacés, le changement les perd.
    bool warpStartsFlat(size_t columns, size_t rows) const;
    bool warpGridLoses(size_t columns, size_t rows) const;
    void setWarpGrid(size_t columns, size_t rows);
    std::optional<img::WarpSplit> pendingSplit;
    struct HeldWarp {
        img::Warp grid;
        img::BezierMesh flat; // sans modification, aux mêmes carreaux
        std::array<double, 9> start; // boîte au moment de quitter la grille
        bool operator==(const HeldWarp&) const = default;
    };
    std::optional<HeldWarp> held; // déformation conservée sous les poignées de la boîte
    std::optional<img::Homography> boxProjection() const;
    std::optional<img::Warp> carriedWarp() const;
    std::optional<img::BezierMesh> carriedMesh(const img::BezierMesh& mesh) const; // au dernier mouvement de la boîte
    img::BezierMesh flatGrid() const; // flat aux carreaux de warp
    // Déformation enregistrée d'un objet dynamique, rouverte : la grille d'ouverture, et le cadre droit que prennent un
    // style ou Réinitialiser. overSource : la grille part encore de la boîte d'avant le placement (img::StoredWarp).
    // edited : Réinitialiser compte comme une modification, même sur une grille ouverte plane (PhotoCraft #27783).
    struct StoredWarp {
        img::Warp opened;
        img::Box box{};
        bool overSource = false, edited = false;
        bool operator==(const StoredWarp&) const = default;
    };
    std::optional<StoredWarp> stored;
    void warpFromBox(); // avant un style ou Réinitialiser : la boîte de la grille est le cadre droit
    void resetWarp();   // la grille plane d'un carreau sur la boîte
    bool leaveWarp();
    bool makeWarp(); // passe en déformation, depuis la transformation du moment
    // Les pixels qui dépassent d'une boîte plus petite qu'eux (calque vidéo encadré par le canevas) : la grille les prend aussi
    QRectF content;
    QRectF warpFrame() const { return placed ? placed->frame : content.united(box); }

    // Edition › Déformation de la marionnette : les épingles et les options de la barre ; épingles choisies ; pas
    // annulables propres à la déformation (Ctrl+Z et Ctrl+Maj+Z pendant qu'elle est ouverte, comme dans Photoshop)
    struct Puppet {
        img::PuppetWarp warp;
        bool showMesh = true;
        double autoAngle = 0; // angle du maillage sous la première épingle choisie en rotation automatique
        std::vector<int> selected;
        std::vector<std::vector<img::PuppetPin>> undo, redo;
        std::optional<std::pair<img::PuppetWarp, img::Resample>> opened; // le filtre dynamique qu'on modifie, tel qu'ouvert
    };
    std::optional<Puppet> puppet;
    // Edition › Déformation de perspective : les plans, le mode (Disposition ou Déformation), le plan choisi, et les
    // pas annulables propres à la déformation
    struct PerspectiveWarp {
        std::vector<img::PerspectivePlane> planes;
        bool warping = false;
        int selected = -1;
        std::vector<std::vector<img::PerspectivePlane>> undo, redo;
        std::optional<std::pair<std::vector<img::PerspectivePlane>, img::Resample>> opened;
    };
    std::optional<PerspectiveWarp> perspective;

    // Echelle basée sur le contenu : seules la taille et la position changent ; Quantité (%), Protéger (couche
    // alpha, -1 : Sans), Protéger les tons chair
    bool contentAware = false;
    bool casLink = true; // son lien L et H, remis à chaque ouverture, à part de celui de la transformation (PhotoCraft #30922)
    bool linked() const { return contentAware ? casLink : link; }
    double casAmount = 100;
    int casProtect = -1;
    bool casSkin = false;

    void start(const QRectF& sourceBox);
    // La boîte d'un tracé (gauche, haut, droite, bas) : un côté de moins d'un pixel s'ouvre sur les pixels entiers autour de
    // lui, avec le point de référence au milieu du tracé, pour qu'il tourne et se reflète sur sa ligne (PhotoCraft #27075)
    void startPath(const std::array<double, 4>& bounds);
    QPointF zero; // d'où comptent X et Y dans la barre : le coin du plan de travail actif pour un tracé (PhotoCraft #28379)
    // Objet dynamique seul : la boîte est le cadre de son contenu (box, en pixels du contenu) et la transformation son
    // placement. Elle s'ouvre donc tournée avec l'objet, échelle et angle comptés depuis le contenu (PhotoCraft, Placed).
    struct Placed {
        img::Homography inverse;        // du document vers le contenu, à l'ouverture
        QRectF frame;                   // les pixels de l'objet à l'ouverture, dans le document
        std::array<QPointF, 4> corners; // la boîte à l'ouverture
    };
    std::optional<Placed> placed;
    bool place(const QRectF& source, const img::Homography& pose); // après start(cadre) ; faux : la boîte reste droite
    // Ce que la boîte fait aux pixels du document depuis l'ouverture (boxProjection hors d'un objet dynamique)
    std::optional<img::Homography> docProjection() const;
    QPointF referenceStart() const; // la place du point de référence à l'ouverture
    TransformState overDocument() const; // la même transformation sur une boîte droite, pour la répéter ailleurs
    // Edition › Transformation › Rotation et Symétrie pendant la boîte (PhotoCraft) : elles changent la boîte, pas le
    // calque. Une symétrie suit les axes de la boîte ; tournée d'un quart de tour, sans inclinaison, elle suit l'écran
    // (#19621). En coins libres aussi : l'écran quand les quatre côtés sont droits, sinon les axes de la boîte (#20787).
    void preset(img::Turn turn);
    // Point de référence dans la boîte de départ (vide : le centre). La rotation et l'échelle avec Alt se font autour de
    // lui ; il suit la boîte. Le déplacer ne change pas les pixels.
    std::optional<QPointF> ref;
    QPointF reference() const { return ref.value_or(box.center()); }
    // Sa place dans l'image. Au centre d'une boîte en coins libres : le milieu des quatre coins (PhotoCraft #27205)
    QPointF pivot() const
    {
        if (!quad) return {x, y};
        const QPointF off = reference() - box.center();
        return !warp && std::hypot(off.x(), off.y()) < 1e-6 ? ((*quad)[0] + (*quad)[1] + (*quad)[2] + (*quad)[3]) / 4 : map(reference());
    }
    void setReference(QPointF source);                                        // dans la boîte de départ
    void setPivot(QPointF to);                                                // dans l'image
    // Les neuf places de la grille (0 en haut à gauche, 4 le centre, 8 en bas à droite) ; -1 : ailleurs
    QPointF anchorPoint(int i) const { return {box.left() + box.width() * (i % 3) / 2, box.top() + box.height() * (i / 3) / 2}; }
    int anchor() const;
    // Taille (facteurs), angle et inclinaisons montrés par la barre. En coins libres, lus sur les côtés les plus longs (PhotoCraft
    // #28330) ; la saisie agit alors sur les coins, autour du point de référence (PhotoCraft, BoxState::parts)
    struct Readout {
        double scaleX = 1, scaleY = 1, angle = 0, skewX = 0, skewY = 0;
    };
    Readout readout() const;
    // Des coins libres venus des champs montrent ce qui a été saisi, jusqu'à ce qu'on les déforme (kept)
    void keepReadout(const Readout& shown);
    std::optional<std::pair<Readout, std::array<QPointF, 3>>> kept; // la lecture, et les trois autres coins depuis le premier
    void scaleAlongSides(double kx, double ky); // coins libres : le long des axes de la boîte, à travers sa perspective
    void resize(bool horizontal, double factor, bool linked); // lié, une boîte déformée garde sa forme (#28334)
    void turnTo(double degrees);
    void skewTo(double x, double y);
    void movePivotTo(QPointF to); // X et Y de la barre d'options : la boîte se déplace, le point arrive là
    // Matrices : rotation × inclinaison (2 × 2, sans échelle) et transformation complète.
    void linear(double m[4], bool withScale) const;
    img::Affine matrix() const;
    QPointF map(QPointF p) const;
    bool isIdentity() const;
};

class ColorPickerDialog;

struct ToolState {
    Tool tool = Tool::Brush;
    img::AlphaChannel quickMaskOptions; // options du mode Masque, aussi utilisées par les deux masques de texte
    // Menu du panneau Informations › Échantillonnages de couleur décoché : points cachés dans la vue et le panneau ;
    // poser un point les remontre (PhotoCraft, analysis.hide_color_samplers). État de la vue, pas enregistré.
    bool hideColorSamplers = false;
    // Arrêts du dégradé de l'outil Dégradé, avec les couleurs de premier plan et d'arrière-plan du moment.
    // light : document 32 bits, sans borne. grayChannel : peint sur les pixels d'un document en niveaux de gris 8 ou 16 bits (PhotoCraft #17542)
    // tones : les gris d'Édition › Remplir, que ces pixels prennent (PhotoCraft #32934)
    img::GradientStops gradientStops(bool grayChannel = false, bool light = false, const img::ColorTransform* tones = nullptr) const
    {
        const auto rgb = [light](const QColor& c) { return toolRgb(c, light); };
        // Cuits selon la Méthode à Lissage 100 %, comme le tracé de PhotoCraft (paint.gradient, #12004)
        img::GradientPreset preset = gradient.preset;
        preset.smoothness = 1;
        const bool opaque = !gradient.transparency || std::all_of(preset.opacity.begin(), preset.opacity.end(), [](const auto& o) { return o.second >= 1; });
        if (tones) {
            img::GradientStops grey = img::tonedToolGradient(preset, rgb(foreground), rgb(background), gradient.method, *tones,
                                                             grayChannel && opaque && gradient.mode == img::BlendMode::Normal);
            if (!gradient.transparency)
                for (auto& s : grey) s.second[3] = 1.0f;
            return grey;
        }
        if (grayChannel && opaque && gradient.mode == img::BlendMode::Normal && gradient.method != img::GradientMethod::Stripes) {
            img::GradientStops grey = img::grayToolGradient(preset, rgb(foreground), rgb(background), gradient.method);
            for (auto& s : grey) s.second[3] = 1.0f;
            return grey;
        }
        img::GradientStops stops = img::resolveGradient(preset, rgb(foreground), rgb(background), gradient.method, img::GradientFade::Tool);
        if (!gradient.transparency)
            for (auto& s : stops) s.second[3] = 1.0f;
        return stops;
    }
    img::Pattern pattern = img::builtinPatterns()[0].items[0]; // motif choisi (panneau Motifs, sélecteurs)
    img::BrushSettings patternStamp = startBrush(21, 0, 0); // Tampon de motif
    // Son motif à lui une fois choisi ou réinitialisé ; sinon le motif commun (PhotoCraft, pattern_stamp_pattern)
    std::optional<img::Pattern> patternStampPattern;
    const img::Pattern& stampPattern() const { return patternStampPattern ? *patternStampPattern : pattern; }
    bool patternAligned = true, patternImpressionist = false;
    int patternScale = 100, patternAngle = 0; // % (1 à 1000) et degrés (−180 à 180)
    img::BrushSettings brush = brushStartBrush(); // chaque outil garde ses réglages
    img::BrushSettings eraser = tiltBrush(13, 1, 0); // gomme : sans lissage au départ
    img::BrushSettings pencil = pencilStartBrush();
    bool autoErase = false;            // crayon : « Effacement automatique »
    int autoEraseTurns = 0;            // combien de fois il a changé : la suite de Maj + clics s'arrête là (PhotoCraft #20512)
    void setAutoErase(bool on) { autoEraseTurns += on != std::exchange(autoErase, on); }
    bool typePathMoves = false;  // la Sélection de tracé tient le tracé d'un texte, le temps d'un geste
    bool ignoreSymmetry = false; // Contour du tracé : sans la symétrie de peinture du document (Session::symmetry)
    bool mixerSymmetryWarned = false; // une alerte par session, tous documents confondus
    bool symmetryTool() const { return tool == Tool::Brush || tool == Tool::Pencil || tool == Tool::Eraser; }
    img::BrushSettings historyBrush = penBrush(21, 0, 0); // Pinceau d'historique
    // Pinceau mélangeur : forme, réglages (valeurs de départ de PhotoCraft) et peinture portée entre les traits
    img::BrushSettings mixerBrush = mixerStartBrush();
    img::MixerSettings mixer{.wet = 0.8f, .load = 0.75f, .mix = 0.9f};
    img::MixerState mixerState;
    bool mixerSampleAll = false, mixerSolidOnly = false; // « Charger uniquement les couleurs unies »
    int mixerCombination = 0;                            // rang dans mixerCombinations() ; 0 : Personnalisé
    // Pinceau d'historique artistique : forme, Style, Aire (px), Tolérance (%)
    img::BrushSettings artHistoryBrush = penBrush(21, 0, 0);
    img::ArtStyle artStyle = img::ArtStyle::TightShort;
    int artArea = 50, artTolerance = 0;
    bool eraseToHistory = false;       // gomme : « Effacer de l'historique »
    EraserMode eraserMode = EraserMode::Brush;
    // Compte ce qui fait oublier la fin du dernier trait (Maj + clic) : un autre mode de Gomme, « Effacer de l'historique »
    // changé en mode Carré, un autre document montré avec la Gomme (PhotoCraft #28494, #28525), un autre outil (#17669)
    quint64 lineBreaks = 0;
    // Les deux couleurs montrées, celles de la cible du moment. Chaque sorte de cible a les siennes, communes à tous les
    // documents (PhotoCraft #2166, #17490, #28469) : l'image et ses couches de couleur ; un masque, une couche alpha, un ton
    // direct ou une encre ; le mode Masque ; toutes les encres d'un document Multicouche ensemble (noir sur blanc au départ, et non
    // gardées d'une fois à l'autre). Les autres attendent dans asideColors
    QColor foreground = Qt::black;
    QColor background = Qt::white;
    enum class ColorPair { Pixels, Mask, QuickMask, Inks };
    using Colors = std::array<QColor, 2>; // premier plan, arrière-plan
    // Valeurs dans lesquelles une couleur a été choisie, quand l'écran ne les montre qu'à peu près : L, a et b ou encres, ramenés
    // de 0 à 1. Elles ne comptent que tant que la couleur est encore shown (PhotoCraft #4196, #25356)
    struct PickedValues {
        QColor shown;
        img::ColorMode mode = img::ColorMode::Lab;
        std::array<float, 4> v{};
        static std::optional<PickedValues> of(const ColorPickerDialog& picker);
        void showIn(ColorPickerDialog& picker) const; // rouvert, il montre ces valeurs
    };
    using Picks = std::array<std::optional<PickedValues>, 2>;
    Picks picks;                     // de foreground et de background
    std::array<Picks, 4> asidePicks; // des autres paires
    std::optional<std::array<float, 4>> pickedValues(bool background, img::ColorMode mode) const;
    void swapColors(); // touche X
    ColorPair colorPair = ColorPair::Pixels;
    std::array<Colors, 4> asideColors{Colors{Qt::black, Qt::white}, Colors{Qt::white, Qt::black}, Colors{Qt::white, Qt::black}, Colors{Qt::black, Qt::white}};
    Colors pairColors(ColorPair pair) const { return pair == colorPair ? Colors{foreground, background} : asideColors[static_cast<size_t>(pair)]; }
    void setPairColors(ColorPair pair, const Colors& colors);
    const Picks& pairPicks(ColorPair pair) const { return pair == colorPair ? picks : asidePicks[static_cast<size_t>(pair)]; }
    Picks& pairPicks(ColorPair pair) { return pair == colorPair ? picks : asidePicks[static_cast<size_t>(pair)]; }
    bool showColorPair(ColorPair pair); // faux : elle y était déjà
    void resetColors();                 // touche D : noir et blanc ; blanc et noir pour un masque ou une couche
    bool zoomOut = false; // outil Zoom : mode zoom arrière
    bool zoomScrubby = true;      // outil Zoom : « Zoom dynamique » (glisser à gauche ou à droite zoome)
    bool zoomAllWindows = false;  // outil Zoom : « Zoom toutes fenêtres »
    bool zoomResizeWindows = false; // outil Zoom : « Redimensionner les fenêtres » (fenêtres flottantes)
    bool handKeyHeld = false;     // la touche de l'outil Main est tenue : appuyer montre la vue d'ensemble (PhotoCraft #18847)
    bool handScrollAll = false;   // outil Main : « Défilement de toutes les fenêtres » (Maj fait de même)
    // Transformation manuelle : point de référence montré et saisissable (barre d'options et Préférences › Outils), X et Y
    // comptés depuis sa place de départ
    bool showReferencePoint = false;
    WarpGuides warpGuides = WarpGuides::load();
    bool transformRelative = false;
    bool flickPanning = true;     // Préférences › Outils : l'élan de la Main
    bool overscroll = false;      // Préférences › Outils › « Défilement au-delà des bords » : une image entière se déplace aussi
    bool outlineLayerDrags = false; // Préférences › Interface : un calque glissé ne montre que son cadre
    bool animatedZoom = true;     // Préférences › Outils › « Zoom animé » : bouton maintenu, zoom continu
    bool zoomResizesWindows = false; // Préférences › Outils › « Le zoom redimensionne les fenêtres » (clavier)
    bool bundleNudges = true;
    int nudgeBundlePauseMs = 5000;
    bool penSeen = false; // un stylet a déjà donné une position
    bool createNewLayerWhenBrushing = false; // sur un texte ou un objet dynamique
    bool arrowsRotateTip = true;      // Préférences › Outils : ← et → tournent la pointe des outils de peinture
    // Préférences › Outils : le glissement vertical d'Alt + clic droit règle la dureté d'une forme ronde (sinon l'opacité), ou
    // laisse l'opacité (PhotoCraft, varyRoundBrushHardnessOnHud et disableBrushOpacityOnHud)
    bool hudVariesHardness = true, hudKeepsOpacity = false;
    // Préférences › Outils : stylet. Sans la pression, il peint comme une souris ; la courbe la corrige avant toute forme
    bool tabletPressure = true;
    img::ResponseCurve pressureCurve;
    bool eraserTipFromBrush = false; // le bout gomme du stylet garde la pointe de l'outil qu'il remplace
    bool penEraser = false;          // bout du stylet vu en dernier : vrai, la gomme
    std::optional<Tool> penTool;     // l'outil que rendra la pointe, quand le bout gomme a choisi la Gomme
    bool zoomClickedToCenter = false; // Préférences › Outils › « Zoomer sur le point cliqué » : il vient au centre
    bool rotateAll = false; // outil Rotation de l'affichage : « Pivoter toutes les fenêtres »
    bool wheelZooms = false; // Préférences › Outils › « Zoom avec la molette de défilement »
    img::Mask::Op selectionOp = img::Mask::Op::Replace; // nouvelle sélection, ajouter, soustraire, intersection
    // « Contour progressif » et « Lissage » : chaque outil de sélection garde les siens, comme dans Photoshop
    std::map<Tool, SelectionToolSettings> selectionTools;
    SelectionToolSettings& selectionSettings() { return selectionTools[tool]; }
    bool cropDelete = true; // recadrage : « Supprimer les pixels rognés »
    CropSettings crop;
    // Recadrage de perspective : L, H (vides, la taille vient de la perspective) et Résolution ; « Afficher la grille »
    CropSettings perspective = [] {
        CropSettings c;
        c.ratio = CropSettings::Size;
        return c;
    }();
    static constexpr double kPerspectivePpi = 29999.999; // PhotoCraft #11977
    // Outils de tracé : opération des nouveaux sous-tracés, « Ajout/suppression auto » (Plume), « Courbe
    // d'ajustement » de la Plume libre (pixels)
    img::PathOp pathOp = img::PathOp::Exclude; // PhotoCraft : « Exclure les formes superposées » au départ
    bool autoAddDelete = true;
    bool constrainPathDragging = false; // Sélection de tracé et Sélection directe : « Contraindre les dimensions du tracé »
    bool pathAllLayers = true; // Sélection de tracé et directe, « Sélection : » : tous les calques, ou les calques choisis (PhotoCraft #13272, #33164)
    double curveFit = 2;
    // Options de tracé (engrenage des plumes et des formes, et Préférences › Repères, grille et tranches › Tracé) :
    // épaisseur (0,5 à 8 px, plage de PhotoCraft) et couleur d'affichage des tracés
    double pathThickness = 1;
    bool pathAlignToCanvas = false; // Alignement des tracés › Aligner sur : Sélection (faux) ou Zone de travail
    bool rubberBand = false;
    bool penShape = false; // mode des plumes : Forme (vrai : un calque de forme) ou Tracé // Plume › Élastique : le segment suivant suit le pointeur (désactivé, comme Photoshop)
    QColor pathColor; // sans couleur choisie, celle du thème
    static bool pathTool(Tool t)
    {
        return t == Tool::Pen || t == Tool::FreeformPen || t == Tool::CurvaturePen || t == Tool::AddAnchorPoint || t == Tool::DeleteAnchorPoint ||
               t == Tool::ConvertPoint || t == Tool::PathSelection || t == Tool::DirectSelection;
    }
    bool perspectiveGrid = true;
    // Outils de forme (Rectangle, Ellipse, Triangle, Polygone, Trait), réglages de la barre d'options de Photoshop
    enum class ShapeMode { Shape, Path, Pixels };
    // Contour des calques de forme : noir, 1 px, à l'intérieur, extrémités plates, angles en onglet ; stroke non valide : aucun
    struct ShapeStroke {
        QColor stroke = Qt::black;
        std::shared_ptr<const img::FillContent> strokePaint = nullptr; // dégradé du contour, ou motif lu du calque choisi
        double strokeWidth = 1;
        img::StrokeAlign strokeAlign = img::StrokeAlign::Inside;
        img::LineCap strokeCap = img::LineCap::Butt;
        img::LineJoin strokeJoin = img::LineJoin::Miter;
        int strokeDash = 0; // trait plein, tirets, points, personnalisé
        std::vector<float> customDashes{4, 2};
        float dashOffset = 0;
    };
    static constexpr double kMaxRadius = 150000; // rayon des angles (px)
    // Roue dentée du Rectangle et de l'Ellipse (PhotoCraft #13343, #13233) : sans contrainte, carré ou cercle, taille fixe
    // (px), proportionnel ; 0 : champ vide, sans effet. Maj et Alt inversent Carré et À partir du centre
    struct ShapeGear {
        enum Constraint { Unconstrained, Square, FixedSize, Proportional } constraint = Unconstrained;
        double fixedWidth = 0, fixedHeight = 0, ratioWidth = 1, ratioHeight = 1;
        bool fromCenter = false;
    };
    struct ShapeSettings : ShapeStroke, ShapeGear {
        ShapeGear ellipse; // celle de l'Ellipse ; l'autre est celle du Rectangle
        ShapeGear& gear(Tool tool) { return tool == Tool::EllipseShape ? ellipse : static_cast<ShapeGear&>(*this); }
        const ShapeGear& gear(Tool tool) const { return const_cast<ShapeSettings*>(this)->gear(tool); }
        int strokeWidthUnit = 0, radiusUnit = 0; // unités montrées dans la barre ; les valeurs restent en pixels (PhotoCraft #16812)
        ShapeMode mode = ShapeMode::Shape;
        bool newLayer = true;     // opération « Nouveau calque » (mode Forme) ; sinon pathOp sur le calque de forme actif
        bool alignEdges = true; // Aligner les bords sur la grille des pixels à l’affichage
        QColor fill = Qt::black;  // Fond des calques de forme ; non valide : la couleur de premier plan
        bool noFill = false;      // « Aucune couleur » : la forme suivante n'a pas de fond
        std::shared_ptr<const img::FillContent> fillPaint; // dégradé du fond ; « Aucune couleur » le garde (PhotoCraft)
        std::array<double, 4> radii{0, 0, 0, 0}; // rayons des coins du rectangle (px)
        double triangleRadius = 0, polygonRadius = 0;
        bool polygonInscribed = false; // polygone inscrit dans l'ellipse (outil Image), au lieu de remplir le cadre tracé
        int sides = 5;            // Polygone : nombre de côtés
        int starPoints = 5;       // Étoile : nombre de branches (3 à 20), sommets intérieurs à la moitié du rayon
        std::optional<img::ShapePreset> custom; // Forme personnalisée choisie ; vide : la première forme prédéfinie
        double starIndent = 0;    // « Indentation des côtés en étoile » (%) ; 0 : polygone
        bool smoothIndents = false; // « Lisser les indentations en étoile », pour les cadres (PhotoCraft #33935)
        bool starOfApothem = false; // proportion de l'étoile comptée sur l'apothème du polygone, pour les cadres (#13876)
        double weight = 1;        // Trait : épaisseur (px)
        bool arrowStart = false, arrowEnd = false;
        double arrowWidth = 5, arrowLength = 10, arrowConcavity = 0; // px, concavité en %
        // Mode Pixels
        img::BlendMode blend = img::BlendMode::Normal;
        int opacity = 100;
        bool antialias = true;
    } shape;
    // Les plumes ont leur propre contour, éteint au départ, que les autres outils ne changent pas (PhotoCraft #31020) : shape porte
    // celui de l'outil en main, otherStroke l'autre
    ShapeStroke otherStroke{.stroke = Qt::white, .strokeWidth = 0};
    bool penStroke = false; // shape porte celui des plumes
    void syncShapeStroke()
    {
        if (penStroke == (tool == Tool::Pen || tool == Tool::FreeformPen || tool == Tool::CurvaturePen)) return;
        penStroke = !penStroke;
        std::swap(static_cast<ShapeStroke&>(shape), otherStroke);
    }
    static bool shapeTool(Tool t)
    {
        return t == Tool::Rectangle || t == Tool::EllipseShape || t == Tool::Triangle || t == Tool::Polygon || t == Tool::Star || t == Tool::Line ||
               t == Tool::CustomShape;
    }
    // Outil Cadre, réglages de la barre d'options (ordre et valeurs de PhotoCraft) : forme des nouveaux cadres
    // (0 Rectangle, 1 Ellipse, 2 Triangle, 3 Polygone, 4 Forme personnalisée), rayon des coins, côtés et étoile du
    // polygone, forme personnalisée et contour (aucun par défaut ; 1 px, centré)
    struct FrameSettings {
        int shape = 0;
        double radius = 0;
        QColor keptStroke = Qt::black; // celle du contour, gardée pendant « Aucune couleur » (PhotoCraft #33951)
        ShapeSettings s = [] {
            ShapeSettings t;
            t.stroke = QColor(); // aucun contour
            t.strokeWidth = 1;
            t.fill = QColor();
            t.strokeAlign = img::StrokeAlign::Center;
            return t;
        }();
    } frame;
    static Tool frameShapeTool(int shape);
    // Outil Plan de travail : taille du prochain plan (celle de « iPhone 8/7/6 » au départ, comme PhotoCraft), mode
    // « Ajouter un nouveau plan de travail » (un clic pose un plan), et la taille du plan choisi, que la barre montre
    struct ArtboardSettings {
        int width = 750, height = 1334;
        bool adding = false, autoNest = true;
        img::Artboard next; // fond du prochain plan, y compris la dernière couleur personnalisée
        std::optional<QSize> board;
        std::optional<img::Artboard> firstSelected; // fond commun affiché pour la sélection
    } artboard;
    ShapeSettings frameShapeSettings() const; // réglages de forme du cadre, rayon compris
    // Forme de l'outil tool dans le rectangle (x, y, w, h) ; le Trait va de (x, y) à (x + w, y + h)
    static img::Path shapePath(Tool tool, const ShapeSettings& s, double x, double y, double w, double h);
    // La forme dynamique que donne shapePath (PhotoCraft) : rien pour la Forme personnalisée
    static std::optional<img::LiveShape> shapeLive(Tool tool, const ShapeSettings& s, double x, double y, double w, double h);
    // Outils Texte : réglages que montrent la barre d'options et les panneaux, ceux des caractères sélectionnés, du calque
    // de texte ou de l'outil. Une commande change text ; ce qui diffère alors de textShown est ce que l'utilisateur a choisi
    img::TextContent text = startText();
    img::TextContent textShown = text;
    TypeFields::Units textUnits;
    img::CharPatch textMixed;  // réglages différents d'un caractère montré à l'autre : leur champ reste vide
    bool textMask = false; // un masque de texte est en cours de saisie : aucune couleur ne s'y applique (PhotoCraft #12081)
    bool resetText = false;    // Réinitialiser les caractères : tous les réglages, même ceux que text montrait déjà
    uint32_t textChosen = 0;   // champs de textMixed choisis depuis, même à la valeur du premier caractère
    uint32_t paraMixed = 0, paraChosen = 0; // de même pour les paragraphes (ParaPatch::Field)
    // La liste du texte montré, dans text.lists : vide si ses paragraphes n'ont pas tous des puces ou tous des numéros. Celle de
    // textDefault est pour le prochain texte (PhotoCraft #26175)
    img::TextContent::List textList() const { return text.listAt(0); }
    void setTextList(img::TextContent::List list);
    bool listChosen = false;
    bool mixedParagraph(uint32_t fields) const { return paraMixed & ~paraChosen & fields; }
    // Bouton k du panneau Paragraphe : gauche, centre, droite, puis les quatre justifications ; -1 : aucun enfoncé
    void setTextAlign(int k);
    int textAlign() const;
    img::ParaPatch paraChange() const; // ce que l'utilisateur a choisi depuis showText
    std::vector<std::string> textChosenAxes; // de même pour les axes de police variable
    img::TextContent textDefault = text; // réglages de l'outil, pour un nouveau texte (la couleur est celle de premier plan)
    bool textIsDefault = true;           // text montre textDefault
    // Couleur d'un nouveau texte posée par un outil prédéfini Texte : la couleur de premier plan ne change pas, et la prochaine
    // la remplace (PhotoCraft #31825)
    // Réinitialiser les caractères sans texte choisi : les réglages du prochain texte, sauf le corps et la langue ; le paragraphe et
    // la couleur restent (PhotoCraft #32336)
    void resetNextCharacters();
    std::optional<QColor> presetTextColor;
    QColor newTextColor() const { return presetTextColor.value_or(foreground); }
    // Outil prédéfini Texte choisi avec un calque de texte actif : il décrit le prochain texte, pas ce calque. Les réglages
    // montrés restent ceux de l'outil tant que le calque actif et sa mise en forme ne changent pas (PhotoCraft #31404)
    struct ChosenType {
        const void* session = nullptr;
        uint64_t layer = 0;
        std::vector<int> selected;
        img::TextContent text;
    };
    std::optional<ChosenType> chosenType;
    // Les réglages des caractères [from, to[ de t (octets) ; ceux de l'outil, au corps size
    // others : les autres calques de texte choisis ; bottom : le plus bas de tous
    // points : ceux d'un pixel du document (img::pointsPerPixel) ; text donne ses longueurs en points
    // paragraphs : les octets des paragraphes visés, quand ce ne sont pas ceux des caractères (point d'insertion)
    using Range = std::pair<size_t, size_t>;
    void showText(const img::TextContent& t, size_t from, size_t to, double points, const std::vector<const img::TextContent*>& others = {}, const img::TextContent* bottom = nullptr,
                  std::optional<Range> paragraphs = std::nullopt);
    std::optional<std::array<double, 4>> textBox; // partie linéaire de la boîte de transformation ouverte sur plusieurs calques
    void showTextDefaults(float size);
    bool mixedText(img::CharPatch::Field f) const { return textMixed.fields & ~textChosen & f; }
    void chooseText(uint32_t fields) { textChosen |= fields; } // CharPatch::Field
    // La famille choisie ; le style garde son nom s'il y existe, sinon Regular
    void setTextFamily(const QString& family);
    void dropShapeAxes(); // les axes de largeur et d'inclinaison choisis
    void previewTextFamily(img::TextContent& t, size_t from, size_t to, const QString& family) const;
    void previewTextColor(img::TextContent& t, size_t from, size_t to, const QColor& color) const;
    void setTextStyle(const QString& style); // retire l'axe de graisse choisi : le style donne la sienne (PhotoCraft)
    void setTextAxis(const std::string& tag, double value);
    bool mixedAxis(const std::string& tag) const;
    void setTextSize(double size);
    QColor textColor() const; // blanc pour des couleurs différentes (départ du sélecteur, PhotoCraft)
    void setTextColor(const QColor& c);
    img::CharPatch textChange() const; // ce que l'utilisateur a choisi depuis showText
    void applyTextChange(img::TextContent& t, size_t from, size_t to, double points, std::optional<Range> paragraphs = std::nullopt) const;
    img::atn::TextOptions chosenTextOptions() const; // tout ce que l'utilisateur a choisi, longueurs en points
    static void applyTextOptions(img::TextContent& t, size_t from, size_t to, const img::atn::TextOptions& o, double points, std::optional<Range> paragraphs = std::nullopt);
    void keepTextChange(uint32_t fields = ~0u); // ces réglages choisis deviennent aussi ceux de l'outil
    // Préférences › Texte (valeurs de départ de PhotoCraft)
    struct TextPrefs {
        bool autoSize = true, escCommits = true, placeholder = true, alternates = false, spelling = true, autoLists = true;
    } textPrefs;
    QSet<QString> ignoredSpelling; // « Tout ignorer » du menu contextuel, pour la durée de cette session
    static img::TextContent startText(); // Inter Regular 50 pt (PhotoCraft) ; police absente : celle du système
    static bool typeTool(Tool t) { return t == Tool::Type || t == Tool::VerticalType || t == Tool::HorizontalTypeMask || t == Tool::VerticalTypeMask; }
    static bool typeMaskTool(Tool t) { return t == Tool::HorizontalTypeMask || t == Tool::VerticalTypeMask; }
    static QString shapeBaseName(Tool tool); // « Rectangle », « Ellipse »… (nom des calques de forme)
    static img::ShapePreset customShape(const ShapeSettings& s); // la forme personnalisée en cours
    static std::optional<img::ShapeStroke> shapeStroke(const ShapeSettings& s); // le contour réglé (vide : aucun)
    static img::ShapeFill shapeFill(const ShapeSettings& s) { return {s.fillPaint, s.noFill}; }
    BucketSettings bucket;
    OutlineFillSettings outlineFill;
    MagicEraserSettings magicEraser;
    HealSettings heal;
    SpotHealSettings spotHeal;
    PatchSettings patch;
    RemoveSettings remove;
    RedEyeSettings redEye;
    CloneSettings clone;
    WandSettings wand;
    bool samplingRing = true; // Pipette › Afficher l'anneau d'échantillonnage
    img::SampleLayers eyedropperLayers = img::SampleLayers::All; // Pipette › Échantillon, et l'Alt + clic des outils de peinture
    int eyedropperSize = 1; // pipette, panneau Informations et points d’échantillonnage
    QuickSelectSettings quick;
    ObjectSelectSettings object;
    SliceSettings slice;
    // Outil Déplacement : « Sélection auto » (active au départ comme PhotoCraft ; Calque ou Groupe : le groupe le plus extérieur) et « Afficher
    // les contrôles de transformation » (cadre de sélection du calque, dont les poignées lancent la transformation manuelle)
    struct MoveSettings {
        bool autoSelect = true;
        bool autoGroup = false;
        bool transformControls = false;
        // Roue dentée : limites du calque au survol, groupe fermé ouvert au clic, limites au survol du panneau Calques
        bool hoverBounds = true, expandGroup = true, layersHover = true;
        bool alignToCanvas = false; // Aligner sur : Sélection (faux) ou Canevas, réglage commun avec le panneau Propriétés
    } move;
    // Pinceau de sélection : sa propre forme (200 px, nette, opacité 100 %, comme PhotoCraft) et Ajouter/Soustraire
    // Outil Pinceau de réglage (Photoshop 2025) : le réglage choisi (rang dans adjustmentBrushEntries()), Ajouter ou
    // Soustraire, la forme (100 px, dureté 0 %, relevés par PhotoCraft), « Choisir un objet » (une fois), Incrustation
    struct AdjustmentBrushSettings {
        img::BrushSettings brush = denseBrush(100, 0);
        int entry = 0; // Lumière
        bool subtract = false, chooseObject = false, overlay = false;
        // Sur le masque d'un calque existant, le trait peint la couleur de premier plan ; noire, elle vaut Soustraire (PhotoCraft
        // #31172). ownColor : une couleur choisie depuis, ni noire ni blanche ; seen : la dernière vue
        bool ownColor = false;
        QColor seen;
        uint64_t followed = 0; // calque déjà suivi par la liste (identifiant), pour qu'un choix fait ensuite tienne
    } adjustmentBrush;
    struct SelectionBrushSettings {
        img::BrushSettings brush = denseBrush(200, 1);
        bool subtract = false;
        int overlayColor = 6;
        // Les couleurs du Pinceau de sélection mesurées par PhotoCraft (#16849).
        static constexpr std::array<QRgb, 13> colors{
            qRgb(86, 142, 240), qRgb(56, 186, 144), qRgb(155, 237, 84), qRgb(250, 217, 0), qRgb(250, 164, 64),
            qRgb(248, 109, 117), qRgb(237, 89, 169), qRgb(168, 115, 233), qRgb(129, 129, 246), qRgb(228, 102, 239),
            qRgb(33, 208, 213), qRgb(244, 244, 244), qRgb(0, 0, 0)};
    } selectionBrush;
    // Lasso magnétique : Largeur (px), Contraste (%), Fréquence, valeurs par défaut de Photoshop
    struct MagneticLassoSettings {
        int width = 10, contrast = 10, frequency = 57;
        bool pressureWidth = false;
    } magnetic, magneticPen;
    bool penMagnetic = false;
    bool usingMagneticPen() const { return tool == Tool::FreeformPen && penMagnetic; }
    MagneticLassoSettings& magneticSettings() { return usingMagneticPen() ? magneticPen : magnetic; }
    // Outil Annotation : auteur et couleur des nouvelles notes (jaune pâle)
    QString noteAuthor;
    QColor noteColor{255, 255, 131};
    // Auteur et couleur de la note choisie, tant qu'elle l'est : la barre les montre et les nouvelles notes les
    // prennent ; les deux réglages ci-dessus restent à part
    struct ShownNote {
        QString author;
        QColor color;
    };
    std::optional<ShownNote> noteShown;
    GradientSettings gradient;
    bool gradientOpacityStops = false; // la ligne édite les opacités, même après un changement d'outil
    TransformState transform;
    std::optional<TransformState> lastTransform; // pour Edition › Transformation › Répéter
    // Echelle basée sur le contenu : ses derniers réglages, jusqu'à la fermeture d'Imagine ; la couche par son nom (PhotoCraft #30921)
    struct ContentScaleMemory {
        double amount = 100;
        QString protect; // vide : Aucun
        bool skin = false;
    } contentScale;
    // Les rotations et symétries de calques faites depuis lastTransform : À nouveau les reprend autour du même point, dans
    // leur document ou dans un autre de la même taille (PhotoCraft #29730)
    struct Turn {
        TransformState state;
        QPointer<QObject> session;
        QSize canvas;
    };
    std::vector<Turn> lastTurns;
    void remember(TransformState state) { lastTransform = std::move(state), lastTurns.clear(); }
    void rememberTurn(img::Turn turn, QPointF center, QPointF to, QObject* session, QSize canvas);
    std::optional<Turn> turnFor(const QObject* session, QSize canvas) const;
    // Préférences › Général › Interpolation de l'image, et la même pour ce qui ne connaît pas Conserver les détails :
    // le Bicubique (PhotoCraft Interp::parse_all)
    img::Resample imageInterpolation = img::Resample::BicubicAutomatic;
    int hudColorPicker = 0; // Préférences › Général : ColorHud::Shape
    bool heldErase = false; // la touche à gauche du 1 est tenue : le Pinceau et le Crayon effacent (PhotoCraft #3439)
    float hudHue = 0; // la teinte (0 à 1) que montrait le sélecteur de couleurs sur l'image, pour un noir, un blanc ou un gris
    img::Resample transformInterpolation() const { return imageInterpolation == img::Resample::PreserveDetails ? img::Resample::Bicubic : imageInterpolation; }
    // La Transformation manuelle repart de la préférence, sauf si une méthode a été choisie dans sa barre
    void followInterpolation()
    {
        if (!transform.methodPicked) transform.method = transformInterpolation();
    }

    std::map<Tool, RetouchToolSettings> retouchTools;
    RetouchToolSettings& retouchSettings(Tool t)
    {
        auto it = retouchTools.find(t);
        if (it == retouchTools.end()) it = retouchTools.emplace(t, defaultRetouch(t)).first;
        return it->second;
    }

    bool erasesByKey() const { return heldErase && (tool == Tool::Brush || tool == Tool::Pencil); }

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
    // L'outil a une forme dans la barre d'options (choisir une forme avec un autre outil passe au Pinceau)
    bool hasBrush() const { return painting() || tool == Tool::QuickSelection || tool == Tool::SelectionBrush; }
    // Une forme prédéfinie peut naître de l'outil (PhotoCraft #28237) : ni la Gomme en Pavé, un carré fixe, ni les outils à
    // forme ronde de la barre
    bool hasBrushPreset() const
    {
        if (tool == Tool::Eraser) return eraserMode != EraserMode::Block;
        return painting() && tool != Tool::Healing && tool != Tool::SpotHealing && tool != Tool::BackgroundEraser && tool != Tool::ColorReplacement && tool != Tool::Remove;
    }
    // Une pointe échantillonnée sert à l'outil ; sinon Définir une forme passe au Pinceau (PhotoCraft #18237)
    bool takesSampledTip() const
    {
        return painting() && tool != Tool::ColorReplacement && tool != Tool::BackgroundEraser && tool != Tool::SpotHealing && tool != Tool::Healing &&
               tool != Tool::Remove && tool != Tool::AdjustmentBrush;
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
    // La forme de chaque outil qui en a une
    template<class F> void eachBrush(F&& f)
    {
        for (img::BrushSettings* b : {&brush, &pencil, &eraser, &clone.brush, &heal.brush, &spotHeal.brush, &remove.brush, &historyBrush, &artHistoryBrush,
                                      &mixerBrush, &patternStamp, &quick.brush, &selectionBrush.brush, &adjustmentBrush.brush}) f(*b);
        for (Tool t : {Tool::Blur, Tool::Sharpen, Tool::Smudge, Tool::Dodge, Tool::Burn, Tool::Sponge, Tool::ColorReplacement, Tool::BackgroundEraser})
            f(retouchSettings(t).brush);
    }
    // Le Crayon force le Transfert quand le bouton de pression d’opacité est enfoncé.
    // Le réglage mémorisé revient dès que le bouton est relâché (PhotoCraft #23682).
    img::BrushSettings strokeBrush()
    {
        auto b = activeBrush();
        if (tool == Tool::Pencil) {
            b.aliased = true;
            if (b.pressureOpacity) b.transfer.enabled = true;
        }
        if (tool == Tool::Eraser && eraserTipFromBrush && penTool) {
            // La géométrie seule : la Gomme garde son espacement, ses dynamiques et ses réglages (PhotoCraft #19007)
            const Tool own = std::exchange(tool, *penTool);
            if (painting()) {
                const img::BrushSettings& from = activeBrush();
                b.size = from.size;
                b.hardness = from.hardness;
                b.tip = from.tip;
                b.angle = from.angle;
                b.roundness = from.roundness;
                b.flipX = from.flipX;
                b.flipY = from.flipY;
            }
            tool = own;
        }
        return b;
    }
    // Forme prédéfinie dont vient la forme de chaque outil : le panneau Formes et le sélecteur la marquent (PhotoCraft #9014)
    std::map<Tool, std::string> brushPresets;
    std::map<Tool, int> brushRanks; // laquelle des formes de ce nom (BrushRef::rank) ; absente : la première
    int brushPresetRank(Tool t) const
    {
        const auto it = brushRanks.find(t);
        return it == brushRanks.end() ? 0 : it->second;
    }
    // Formes récentes du sélecteur, la dernière d'abord : une entrée par forme et outil, avec la taille employée ; elles durent
    // la séance (PhotoCraft #25077)
    struct RecentBrush {
        std::string name;
        int rank = 0;
        Tool tool = Tool::Brush;
        float size = 0;
    };
    static constexpr size_t kRecentBrushes = 7;
    std::vector<RecentBrush> recentBrushes;
    std::vector<RecentBrush> waitingBrushes; // employées pendant que la rangée garde son ordre, la plus ancienne d'abord
    bool holdRecentBrushes = false;          // le pointeur est sur la rangée
    void noteRecentBrush();                  // la forme de l'outil actif, à sa taille du moment
    void releaseRecentBrushes();
    std::string brushPreset() const
    {
        const auto it = brushPresets.find(tool);
        return it == brushPresets.end() ? std::string() : it->second;
    }
    // Outil prédéfini choisi en dernier, que ses listes surlignent ; une autre forme de pinceau l'efface (PhotoCraft #25428)
    QString toolPreset;
    quint64 toolPresetId = 0; // son numéro dans la bibliothèque (ToolPreset::id) ; ne sert que si toolPreset n'est pas vide
    void takeStampPattern(const std::string& key); // le motif de la bibliothèque de cet identifiant ou de ce nom, s'il y est encore
    void pickBrushPreset(const img::BrushPreset& preset, int rank = 0)
    {
        if (brushPreset() != preset.name || brushPresetRank(tool) != rank || activeBrush().tip != preset.brush.tip) toolPreset.clear();
        img::BrushSettings& b = activeBrush();
        const bool pressure = b.pressureSize;
        b = img::pickPreset(preset, b);
        if (tool == Tool::Pencil) b.aliased = true; // toute forme est nette avec le Crayon
        if (tool == Tool::PatternStamp && !preset.pattern.empty()) takeStampPattern(preset.pattern);
        if (const auto& c = preset.foreground) foreground = QColor(c->r, c->g, c->b, c->a);
        if (tool == Tool::Eraser && preset.eraserPencil && preset.capturesToolSettings) {
            const EraserMode mode = *preset.eraserPencil ? EraserMode::Pencil : EraserMode::Brush;
            if (mode != std::exchange(eraserMode, mode)) ++lineBreaks;
        }
        if (tool == Tool::Remove) {
            b.shapeDynamics.size.control = img::BrushControl::Off;
            b.pressureSize = pressure; // seul le bouton de la barre d’options pilote la taille sur cet outil
        }
        brushPresets[tool] = preset.name;
        brushRanks[tool] = rank;
    }

private:
    bool keepAllCaps_ = false; // « Tout en capitales » montré pour le calque du bas, sur des calques mélangés
};

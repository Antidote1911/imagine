// Boîtes de dialogue du panneau Tracés, avec les réglages et l'ordre de Photoshop.
#pragma once

#include "core/blend.h"
#include "core/mask.h"
#include "toolstate.h"

#include <QColor>
#include <QString>
#include <QStringList>
#include <algorithm>
#include <array>
#include <optional>

class QWidget;
class Session;

// Calque › Arrondir les angles… : toutes les formes tracées de la sélection, hors formes dynamiques.
bool canRoundCorners(const Session* session);
void roundCornersDialog(QWidget* parent, Session* session);

// « Nouveau tracé », « Enregistrer le tracé », « Dupliquer le tracé », renommer : le nom
std::optional<QString> askPathName(QWidget* parent, const QString& title, const QString& name);

// Nom d'une forme personnalisée : gardé tel quel, espaces compris, coupé à 240 caractères ; vide, il est refusé et la
// boîte reste ouverte
std::optional<QString> askShapeName(QWidget* parent, const QString& name, const img::Path& path = {}); // path : montré en vignette

// « Définir une sélection » : Rendu (contour progressif, lissage), Opération
struct PathSelectionChoice {
    double feather = 0;
    bool antialias = true;
    img::Mask::Op op = img::Mask::Op::Replace;
};
std::optional<PathSelectionChoice> askPathSelection(QWidget* parent, const PathSelectionChoice& last, bool hasSelection);

// « Fond du tracé » : Contenu, Fusion (mode, opacité, zones transparentes), Rendu
struct PathFillChoice {
    enum Contents { Foreground, Background, Custom, ContentAware, Pattern, History, Black, Gray, White };
    int contents = Foreground;
    QColor custom = Qt::white;
    std::optional<ToolState::PickedValues> pick{}; // les valeurs Lab ou CMJN dans lesquelles « Couleur… » a été choisie
    img::BlendMode mode = img::BlendMode::Normal;
    int opacity = 100;
    bool preserve = false;
    double feather = 0;
    bool antialias = true;
};
struct PathFillLimits {
    bool transparency = true; // la cible a une transparence
    bool history = false;     // l'état source du panneau Historique peut remplir
    bool hardEdges = false;   // Couleurs indexées, Bitmap : pas de bord lissé (PhotoCraft #29249)
    bool gray = true;         // « 50 % gris », grisé en Bitmap (#17476)
    bool forced = false;      // pixels transparents verrouillés : case cochée et grisée
    bool single = false;      // un masque ou une seule couche : pas de mode de couleur (#17488, #27910)
    img::PixelFormat format{}; // celui du document : ses modes grisés, comme Édition › Remplir
    QColor foreground = Qt::black; // d'où part « Couleur… » quand le dernier remplissage prenait autre chose (#29250)
    bool subpath = false;     // un seul composant : « Fond du sous-tracé » (#29254)
};
std::optional<PathFillChoice> askPathFill(QWidget* parent, const PathFillChoice& last, const PathFillLimits& limits);

// « Contour du tracé » : Outil, Simuler la pression
struct PathStrokeChoice {
    // Dans l'ordre de PhotoCraft (#29351)
    static constexpr std::array tools = {Tool::Pencil, Tool::Brush, Tool::Eraser, Tool::BackgroundEraser, Tool::CloneStamp, Tool::PatternStamp,
                                         Tool::MixerBrush, Tool::Healing, Tool::SpotHealing, Tool::HistoryBrush, Tool::Smudge, Tool::Blur,
                                         Tool::Sharpen, Tool::Dodge, Tool::Burn, Tool::Sponge, Tool::ColorReplacement};
    static bool accepts(Tool t) { return std::find(tools.begin(), tools.end(), t) != tools.end(); }
    Tool tool = Tool::Brush;
    bool simulatePressure = false;
};
std::optional<PathStrokeChoice> askPathStroke(QWidget* parent, const PathStrokeChoice& last, bool oneSubpath = false);

// « Créer un tracé de travail » : Tolérance (0,5 à 10 pixels, 2 par défaut) ; title : le titre d'une autre commande
std::optional<double> askWorkPathTolerance(QWidget* parent, double last, const QString& title = {});

// « Tracé de détourage » (Photoshop) : Tracé (Aucun, puis les tracés enregistrés), Flèche en pixels de périphérique (0 à
// 100, une décimale ; 0 : celle de l'imprimante, PhotoCraft clipping_params). names : les tracés enregistrés ; chosen :
// le rang dans names du tracé montré d'abord (-1 : Aucun). Rend le rang choisi (-1 : Aucun) et la flèche.
struct ClippingPathChoice {
    int index = -1;
    double flatness = 0;
};
std::optional<ClippingPathChoice> askClippingPath(QWidget* parent, const QStringList& names, int chosen, double flatness);

// Clic sans glisser avec un outil de forme : « Créer un rectangle », « Créer une ellipse », « Créer un triangle »,
// « Créer un polygone » (largeur, hauteur, rayon, côtés, étoile, à partir du centre)
struct ShapeSizeChoice {
    double width = 100, height = 100, radius = 0, starIndent = 0;
    int sides = 5;
    bool fromCenter = false;
    int unit = -1; // choisie au clic droit (Preferences::unitNames) ; -1 : celle des règles
};
// kind : 0 rectangle, 1 ellipse, 2 triangle, 3 polygone, 4 étoile. La largeur et la hauteur s'écrivent dans rulerUnit, ou
// dans l'unité choisie au clic droit (PhotoCraft #7786) ; les tailles restent en pixels
std::optional<ShapeSizeChoice> askShapeSize(QWidget* parent, int kind, const ShapeSizeChoice& last, QSize document, double dpi, int rulerUnit);

// Le Trait se définit par sa longueur et sa direction, indépendamment de la taille des autres formes.
struct LineSizeChoice {
    double length = 100, angle = 0, weight = 1;
    bool fromCenter = false;
};
std::optional<LineSizeChoice> askLineSize(QWidget* parent, const LineSizeChoice& initial);

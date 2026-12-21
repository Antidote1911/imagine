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
std::optional<QString> askShapeName(QWidget* parent, const QString& name);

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
    img::BlendMode mode = img::BlendMode::Normal;
    int opacity = 100;
    bool preserve = false;
    double feather = 0;
    bool antialias = true;
};
std::optional<PathFillChoice> askPathFill(QWidget* parent, const PathFillChoice& last, bool transparency);

// « Contour du tracé » : Outil, Simuler la pression
struct PathStrokeChoice {
    static constexpr std::array tools = {Tool::Brush, Tool::Pencil, Tool::Eraser, Tool::BackgroundEraser, Tool::CloneStamp,
                                         Tool::PatternStamp, Tool::Healing, Tool::SpotHealing, Tool::HistoryBrush, Tool::Blur, Tool::Sharpen,
                                         Tool::Smudge, Tool::Dodge, Tool::Burn, Tool::Sponge, Tool::ColorReplacement, Tool::MixerBrush};
    static bool accepts(Tool t) { return std::find(tools.begin(), tools.end(), t) != tools.end(); }
    Tool tool = Tool::Brush;
    bool simulatePressure = false;
};
std::optional<PathStrokeChoice> askPathStroke(QWidget* parent, const PathStrokeChoice& last);

// « Créer un tracé de travail » : Tolérance (0,5 à 10 pixels, 2 par défaut)
std::optional<double> askWorkPathTolerance(QWidget* parent, double last);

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
};
// kind : 0 rectangle, 1 ellipse, 2 triangle, 3 polygone, 4 étoile
std::optional<ShapeSizeChoice> askShapeSize(QWidget* parent, int kind, const ShapeSizeChoice& last);

// Le Trait se définit par sa longueur et sa direction, indépendamment de la taille des autres formes.
struct LineSizeChoice {
    double length = 100, angle = 0, weight = 1;
    bool fromCenter = false;
};
std::optional<LineSizeChoice> askLineSize(QWidget* parent, const LineSizeChoice& initial);

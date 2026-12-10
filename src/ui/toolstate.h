// Outils (ceux de Photoshop, dans l'ordre de sa barre d'outils) et leur état, partagé par tous les documents.
#pragma once

#include "core/brush.h"

#include <QColor>
#include <QString>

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
QString toolName(Tool tool);
// Groupes de la barre d'outils : un bouton par groupe, les autres outils du groupe dans son menu.
const std::vector<std::vector<Tool>>& toolGroups();

struct ToolState {
    Tool tool = Tool::Brush;
    img::BrushSettings brush, eraser; // chaque outil garde ses réglages, comme dans Photoshop
    QColor foreground = Qt::black;
    QColor background = Qt::white;
    bool zoomOut = false; // outil Zoom : mode zoom arrière

    bool painting() const { return tool == Tool::Brush || tool == Tool::Eraser; }
    img::BrushSettings& activeBrush() { return tool == Tool::Eraser ? eraser : brush; }
};

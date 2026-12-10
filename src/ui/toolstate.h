// Outils (ceux de Photoshop, dans l'ordre de sa barre d'outils) et leur état, partagé par tous les documents.
#pragma once

#include "core/brush.h"
#include "core/transform.h"
#include "core/fill.h"

#include <QColor>
#include <QRectF>
#include <QString>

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
QString toolName(Tool tool);
// Groupes de la barre d'outils : un bouton par groupe, les autres outils du groupe dans son menu.
const std::vector<std::vector<Tool>>& toolGroups();

// Réglages du pot de peinture et du dégradé (leurs barres d'options).
struct BucketSettings {
    int tolerance = 32; // 0 à 255
    bool antialias = true, contiguous = true, allLayers = false;
    int opacity = 100; // %
    img::BlendMode mode = img::BlendMode::Normal;
};
struct GradientSettings {
    img::GradientType type = img::GradientType::Linear;
    bool reverse = false, dither = true;
    int opacity = 100; // %
    img::BlendMode mode = img::BlendMode::Normal;
};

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

    void start(const QRectF& sourceBox);
    QPointF reference() const { return box.center(); }
    // Matrices : rotation × inclinaison (2 × 2, sans échelle) et transformation complète.
    void linear(double m[4], bool withScale) const;
    img::Affine matrix() const;
    QPointF map(QPointF p) const;
    bool isIdentity() const { return matrix().isIdentity(); }
};

struct ToolState {
    Tool tool = Tool::Brush;
    img::BrushSettings brush, eraser; // chaque outil garde ses réglages, comme dans Photoshop
    QColor foreground = Qt::black;
    QColor background = Qt::white;
    bool zoomOut = false; // outil Zoom : mode zoom arrière
    bool wheelZooms = false; // Préférences › Outils › « Zoom avec la molette de défilement »
    img::Mask::Op selectionOp = img::Mask::Op::Replace; // nouvelle sélection, ajouter, soustraire, intersection
    bool antialias = true;                              // « Lissage » de l'ellipse et des lassos
    bool cropDelete = true; // recadrage : « Supprimer les pixels rognés »
    BucketSettings bucket;
    GradientSettings gradient;
    TransformState transform;
    std::optional<TransformState> lastTransform; // pour Edition › Transformation › Répéter

    bool painting() const { return tool == Tool::Brush || tool == Tool::Eraser; }
    bool marquee() const
    {
        return tool == Tool::RectMarquee || tool == Tool::EllipseMarquee || tool == Tool::SingleRowMarquee || tool == Tool::SingleColumnMarquee;
    }
    bool lasso() const { return tool == Tool::Lasso || tool == Tool::PolygonLasso; }
    img::BrushSettings& activeBrush() { return tool == Tool::Eraser ? eraser : brush; }
};

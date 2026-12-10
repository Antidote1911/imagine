#include "toolstate.h"

#include <cmath>

#include <QCoreApplication>

#include <algorithm>
#include <array>

namespace {

#define T(text) QT_TRANSLATE_NOOP("Tools", text)
const std::array kTools{
    ToolInfo{Tool::Move, T("Outil Déplacement"), "move", 'V', true},
    ToolInfo{Tool::Artboard, T("Outil Plan de travail"), "frame", 'V', false},
    ToolInfo{Tool::RectMarquee, T("Outil Rectangle de sélection"), "square-dashed", 'M', true},
    ToolInfo{Tool::EllipseMarquee, T("Outil Ellipse de sélection"), "circle-dashed", 'M', true},
    ToolInfo{Tool::SingleRowMarquee, T("Outil Rectangle de sélection 1 rangée"), "grip-horizontal", 0, true},
    ToolInfo{Tool::SingleColumnMarquee, T("Outil Rectangle de sélection 1 colonne"), "grip-vertical", 0, true},
    ToolInfo{Tool::Lasso, T("Outil Lasso"), "lasso", 'L', true},
    ToolInfo{Tool::PolygonLasso, T("Outil Lasso polygonal"), "pentagon", 'L', true},
    ToolInfo{Tool::MagneticLasso, T("Outil Lasso magnétique"), "magnet", 'L', false},
    ToolInfo{Tool::SelectionBrush, T("Outil Pinceau de sélection"), "lasso-select", 'L', false},
    ToolInfo{Tool::ObjectSelection, T("Outil Sélection d'objet"), "square-dashed-mouse-pointer", 'W', false},
    ToolInfo{Tool::QuickSelection, T("Outil Sélection rapide"), "scan", 'W', false},
    ToolInfo{Tool::MagicWand, T("Outil Baguette magique"), "wand", 'W', false},
    ToolInfo{Tool::Crop, T("Outil Recadrage"), "crop", 'C', true},
    ToolInfo{Tool::PerspectiveCrop, T("Outil Correction de perspective par recadrage"), "ratio", 'C', false},
    ToolInfo{Tool::Slice, T("Outil Tranche"), "slice", 'C', false},
    ToolInfo{Tool::SliceSelect, T("Outil Sélection de tranche"), "slice", 'C', false},
    ToolInfo{Tool::Frame, T("Outil Image"), "frame", 'K', false},
    ToolInfo{Tool::Eyedropper, T("Outil Pipette"), "pipette", 'I', true},
    ToolInfo{Tool::ColorSampler, T("Outil Echantillonnage de couleur"), "crosshair", 'I', false},
    ToolInfo{Tool::Ruler, T("Outil Règle"), "ruler", 'I', false},
    ToolInfo{Tool::Note, T("Outil Annotation"), "sticky-note", 'I', false},
    ToolInfo{Tool::Count, T("Outil Comptage"), "hash", 'I', false},
    ToolInfo{Tool::SpotHealing, T("Outil Correcteur localisé"), "bandage", 'J', false},
    ToolInfo{Tool::Remove, T("Outil Supprimer"), "sparkles", 'J', false},
    ToolInfo{Tool::Healing, T("Outil Correcteur"), "bandage", 'J', false},
    ToolInfo{Tool::Patch, T("Outil Pièce"), "puzzle", 'J', false},
    ToolInfo{Tool::ContentAwareMove, T("Outil Déplacement basé sur le contenu"), "move-diagonal", 'J', false},
    ToolInfo{Tool::RedEye, T("Outil Œil rouge"), "eye", 'J', false},
    ToolInfo{Tool::Brush, T("Outil Pinceau"), "brush", 'B', true},
    ToolInfo{Tool::Pencil, T("Outil Crayon"), "pencil", 'B', false},
    ToolInfo{Tool::ColorReplacement, T("Outil Remplacement de couleur"), "palette", 'B', false},
    ToolInfo{Tool::MixerBrush, T("Outil Pinceau mélangeur"), "paintbrush", 'B', false},
    ToolInfo{Tool::AdjustmentBrush, T("Outil Pinceau de réglage"), "sliders-horizontal", 'B', false},
    ToolInfo{Tool::CloneStamp, T("Outil Tampon de duplication"), "stamp", 'S', false},
    ToolInfo{Tool::PatternStamp, T("Outil Tampon de motif"), "stamp", 'S', false},
    ToolInfo{Tool::HistoryBrush, T("Outil Forme d'historique"), "history", 'Y', false},
    ToolInfo{Tool::ArtHistoryBrush, T("Outil Forme d'historique artistique"), "history", 'Y', false},
    ToolInfo{Tool::Eraser, T("Outil Gomme"), "eraser", 'E', true},
    ToolInfo{Tool::BackgroundEraser, T("Outil Gomme d'arrière-plan"), "eraser", 'E', false},
    ToolInfo{Tool::MagicEraser, T("Outil Gomme magique"), "eraser", 'E', false},
    ToolInfo{Tool::Gradient, T("Outil Dégradé"), "blend", 'G', true},
    ToolInfo{Tool::PaintBucket, T("Outil Pot de peinture"), "paint-bucket", 'G', true},
    ToolInfo{Tool::Blur, T("Outil Goutte d'eau"), "droplet", 0, false},
    ToolInfo{Tool::Sharpen, T("Outil Netteté"), "triangle", 0, false},
    ToolInfo{Tool::Smudge, T("Outil Doigt"), "pointer", 0, false},
    ToolInfo{Tool::Dodge, T("Outil Densité -"), "sun", 'O', false},
    ToolInfo{Tool::Burn, T("Outil Densité +"), "flame", 'O', false},
    ToolInfo{Tool::Sponge, T("Outil Eponge"), "droplets", 'O', false},
    ToolInfo{Tool::Pen, T("Outil Plume"), "pen-tool", 'P', false},
    ToolInfo{Tool::FreeformPen, T("Outil Plume libre"), "pen-line", 'P', false},
    ToolInfo{Tool::CurvaturePen, T("Outil Plume de courbure"), "spline", 'P', false},
    ToolInfo{Tool::AddAnchorPoint, T("Outil Ajout de point d'ancrage"), "plus", 0, false},
    ToolInfo{Tool::DeleteAnchorPoint, T("Outil Suppression de point d'ancrage"), "minus", 0, false},
    ToolInfo{Tool::ConvertPoint, T("Outil Conversion de point"), "chevron-up", 0, false},
    ToolInfo{Tool::Type, T("Outil Texte horizontal"), "type", 'T', false},
    ToolInfo{Tool::VerticalType, T("Outil Texte vertical"), "type", 'T', false},
    ToolInfo{Tool::VerticalTypeMask, T("Outil Masque de texte vertical"), "type-outline", 'T', false},
    ToolInfo{Tool::HorizontalTypeMask, T("Outil Masque de texte horizontal"), "type-outline", 'T', false},
    ToolInfo{Tool::PathSelection, T("Outil Sélection de tracé"), "mouse-pointer-2", 'A', false},
    ToolInfo{Tool::DirectSelection, T("Outil Sélection directe"), "mouse-pointer", 'A', false},
    ToolInfo{Tool::Rectangle, T("Outil Rectangle"), "square", 'U', false},
    ToolInfo{Tool::EllipseShape, T("Outil Ellipse"), "circle", 'U', false},
    ToolInfo{Tool::Triangle, T("Outil Triangle"), "triangle", 'U', false},
    ToolInfo{Tool::Polygon, T("Outil Polygone"), "hexagon", 'U', false},
    ToolInfo{Tool::Star, T("Outil Etoile"), "star", 'U', false},
    ToolInfo{Tool::Line, T("Outil Trait"), "slash", 'U', false},
    ToolInfo{Tool::CustomShape, T("Outil Forme personnalisée"), "shapes", 'U', false},
    ToolInfo{Tool::Hand, T("Outil Main"), "hand", 'H', true},
    ToolInfo{Tool::RotateView, T("Outil Rotation de l'affichage"), "rotate-cw", 'R', false},
    ToolInfo{Tool::Zoom, T("Outil Zoom"), "search", 'Z', true},
};
#undef T

} // namespace

const ToolInfo& toolInfo(Tool tool)
{
    return *std::find_if(kTools.begin(), kTools.end(), [tool](const ToolInfo& i) { return i.tool == tool; });
}

QString toolName(Tool tool)
{
    return QCoreApplication::translate("Tools", toolInfo(tool).name);
}

const std::vector<std::vector<Tool>>& toolGroups()
{
    using enum Tool;
    static const std::vector<std::vector<Tool>> groups{
        {Move, Artboard},
        {RectMarquee, EllipseMarquee, SingleRowMarquee, SingleColumnMarquee},
        {Lasso, PolygonLasso, MagneticLasso, SelectionBrush},
        {ObjectSelection, QuickSelection, MagicWand},
        {Crop, PerspectiveCrop, Slice, SliceSelect},
        {Frame},
        {Eyedropper, ColorSampler, Ruler, Note, Count},
        {SpotHealing, Remove, Healing, Patch, ContentAwareMove, RedEye},
        {Brush, Pencil, ColorReplacement, MixerBrush, AdjustmentBrush},
        {CloneStamp, PatternStamp},
        {HistoryBrush, ArtHistoryBrush},
        {Eraser, BackgroundEraser, MagicEraser},
        {Gradient, PaintBucket},
        {Blur, Sharpen, Smudge},
        {Dodge, Burn, Sponge},
        {Pen, FreeformPen, CurvaturePen, AddAnchorPoint, DeleteAnchorPoint, ConvertPoint},
        {Type, VerticalType, VerticalTypeMask, HorizontalTypeMask},
        {PathSelection, DirectSelection},
        {Rectangle, EllipseShape, Triangle, Polygon, Star, Line, CustomShape},
        {Hand, RotateView},
        {Zoom},
    };
    return groups;
}

// ---------------------------------------------------------------- transformation manuelle

void TransformState::start(const QRectF& sourceBox)
{
    const bool keepLink = link;
    const img::Resample keepMethod = method;
    *this = TransformState();
    link = keepLink;
    method = keepMethod;
    active = true;
    box = sourceBox;
    x = box.center().x();
    y = box.center().y();
}

void TransformState::linear(double m[4], bool withScale) const
{
    constexpr double toRad = 3.14159265358979323846 / 180;
    const double cs = std::cos(angle * toRad), sn = std::sin(angle * toRad);
    const double kx = std::tan(skewX * toRad), ky = std::tan(skewY * toRad);
    // R = [cs -sn; sn cs], K = [1 kx; ky 1] ; m = R K (S), rangé ligne par ligne
    const double k[4] = {cs - sn * ky, cs * kx - sn, sn + cs * ky, sn * kx + cs};
    const double sx = withScale ? scaleX : 1, sy = withScale ? scaleY : 1;
    m[0] = k[0] * sx, m[1] = k[1] * sy, m[2] = k[2] * sx, m[3] = k[3] * sy;
}

img::Affine TransformState::matrix() const
{
    double m[4];
    linear(m, true);
    const QPointF p0 = reference();
    img::Affine a{m[0], m[2], m[1], m[3], 0, 0};
    a.tx = x - (a.a * p0.x() + a.c * p0.y());
    a.ty = y - (a.b * p0.x() + a.d * p0.y());
    return a;
}

QPointF TransformState::map(QPointF p) const
{
    const img::Affine a = matrix();
    return {a.a * p.x() + a.c * p.y() + a.tx, a.b * p.x() + a.d * p.y() + a.ty};
}

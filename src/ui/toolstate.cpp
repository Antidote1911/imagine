#include "toolstate.h"

#include "core/layer.h"
#include "core/shapes.h"

#include <cmath>

#include <QCoreApplication>

#include <algorithm>
#include <array>

namespace {

#define T(text) QT_TRANSLATE_NOOP("Tools", text)
const std::array kTools{
    ToolInfo{Tool::Move, T("Outil Déplacement"), "move", 'V', true},
    ToolInfo{Tool::Artboard, T("Outil Plan de travail"), "frame", 'V', true},
    ToolInfo{Tool::RectMarquee, T("Outil Rectangle de sélection"), "square-dashed", 'M', true},
    ToolInfo{Tool::EllipseMarquee, T("Outil Ellipse de sélection"), "circle-dashed", 'M', true},
    ToolInfo{Tool::SingleRowMarquee, T("Outil Rectangle de sélection 1 rangée"), "grip-horizontal", 0, true},
    ToolInfo{Tool::SingleColumnMarquee, T("Outil Rectangle de sélection 1 colonne"), "grip-vertical", 0, true},
    ToolInfo{Tool::Lasso, T("Outil Lasso"), "lasso", 'L', true},
    ToolInfo{Tool::PolygonLasso, T("Outil Lasso polygonal"), "pentagon", 'L', true},
    ToolInfo{Tool::MagneticLasso, T("Outil Lasso magnétique"), "magnet", 'L', true},
    ToolInfo{Tool::SelectionBrush, T("Outil Pinceau de sélection"), "lasso-select", 'L', true},
    ToolInfo{Tool::ObjectSelection, T("Outil Sélection d'objet"), "square-dashed-mouse-pointer", 'W', true},
    ToolInfo{Tool::QuickSelection, T("Outil Sélection rapide"), "scan", 'W', true},
    ToolInfo{Tool::MagicWand, T("Outil Baguette magique"), "wand", 'W', true},
    ToolInfo{Tool::Crop, T("Outil Recadrage"), "crop", 'C', true},
    ToolInfo{Tool::PerspectiveCrop, T("Outil Correction de perspective par recadrage"), "ratio", 'C', true},
    ToolInfo{Tool::Slice, T("Outil Tranche"), "slice", 'C', true},
    ToolInfo{Tool::SliceSelect, T("Outil Sélection de tranche"), "slice", 'C', true},
    ToolInfo{Tool::Frame, T("Outil Image"), "frame", 'K', true},
    ToolInfo{Tool::Eyedropper, T("Outil Pipette"), "pipette", 'I', true},
    ToolInfo{Tool::ColorSampler, T("Outil Echantillonnage de couleur"), "crosshair", 'I', true},
    ToolInfo{Tool::Ruler, T("Outil Règle"), "ruler", 'I', true},
    ToolInfo{Tool::Note, T("Outil Annotation"), "sticky-note", 'I', true},
    ToolInfo{Tool::Count, T("Outil Comptage"), "hash", 'I', true},
    ToolInfo{Tool::SpotHealing, T("Outil Correcteur localisé"), "bandage", 'J', true},
    ToolInfo{Tool::Remove, T("Outil Supprimer"), "sparkles", 'J', true},
    ToolInfo{Tool::Healing, T("Outil Correcteur"), "bandage", 'J', true},
    ToolInfo{Tool::Patch, T("Outil Pièce"), "puzzle", 'J', true},
    ToolInfo{Tool::ContentAwareMove, T("Outil Déplacement basé sur le contenu"), "move-diagonal", 'J', true},
    ToolInfo{Tool::RedEye, T("Outil Œil rouge"), "eye", 'J', true},
    ToolInfo{Tool::Brush, T("Outil Pinceau"), "brush", 'B', true},
    ToolInfo{Tool::Pencil, T("Outil Crayon"), "pencil", 'B', true},
    ToolInfo{Tool::ColorReplacement, T("Outil Remplacement de couleur"), "palette", 'B', true},
    ToolInfo{Tool::MixerBrush, T("Outil Pinceau mélangeur"), "paintbrush", 'B', true},
    ToolInfo{Tool::AdjustmentBrush, T("Outil Pinceau de réglage"), "sliders-horizontal", 'B', true},
    ToolInfo{Tool::CloneStamp, T("Outil Tampon de duplication"), "stamp", 'S', true},
    ToolInfo{Tool::PatternStamp, T("Outil Tampon de motif"), "stamp", 'S', true},
    ToolInfo{Tool::HistoryBrush, T("Outil Forme d'historique"), "history", 'Y', true},
    ToolInfo{Tool::ArtHistoryBrush, T("Outil Forme d'historique artistique"), "history", 'Y', true},
    ToolInfo{Tool::Eraser, T("Outil Gomme"), "eraser", 'E', true},
    ToolInfo{Tool::BackgroundEraser, T("Outil Gomme d'arrière-plan"), "eraser", 'E', true},
    ToolInfo{Tool::MagicEraser, T("Outil Gomme magique"), "eraser", 'E', true},
    ToolInfo{Tool::Gradient, T("Outil Dégradé"), "blend", 'G', true},
    ToolInfo{Tool::PaintBucket, T("Outil Pot de peinture"), "paint-bucket", 'G', true},
    ToolInfo{Tool::Blur, T("Outil Goutte d'eau"), "droplet", 0, true},
    ToolInfo{Tool::Sharpen, T("Outil Netteté"), "triangle", 0, true},
    ToolInfo{Tool::Smudge, T("Outil Doigt"), "pointer", 0, true},
    ToolInfo{Tool::Dodge, T("Outil Densité -"), "sun", 'O', true},
    ToolInfo{Tool::Burn, T("Outil Densité +"), "flame", 'O', true},
    ToolInfo{Tool::Sponge, T("Outil Eponge"), "droplets", 'O', true},
    ToolInfo{Tool::Pen, T("Outil Plume"), "pen-tool", 'P', true},
    ToolInfo{Tool::FreeformPen, T("Outil Plume libre"), "pen-line", 'P', true},
    ToolInfo{Tool::CurvaturePen, T("Outil Plume de courbure"), "spline", 'P', true},
    ToolInfo{Tool::AddAnchorPoint, T("Outil Ajout de point d'ancrage"), "plus", 0, true},
    ToolInfo{Tool::DeleteAnchorPoint, T("Outil Suppression de point d'ancrage"), "minus", 0, true},
    ToolInfo{Tool::ConvertPoint, T("Outil Conversion de point"), "chevron-up", 0, true},
    ToolInfo{Tool::Type, T("Outil Texte horizontal"), "type", 'T', true},
    ToolInfo{Tool::VerticalType, T("Outil Texte vertical"), "type", 'T', true},
    ToolInfo{Tool::VerticalTypeMask, T("Outil Masque de texte vertical"), "type-outline", 'T', true},
    ToolInfo{Tool::HorizontalTypeMask, T("Outil Masque de texte horizontal"), "type-outline", 'T', true},
    ToolInfo{Tool::PathSelection, T("Outil Sélection de tracé"), "mouse-pointer-2", 'A', true},
    ToolInfo{Tool::DirectSelection, T("Outil Sélection directe"), "mouse-pointer", 'A', true},
    ToolInfo{Tool::Rectangle, T("Outil Rectangle"), "square", 'U', true},
    ToolInfo{Tool::EllipseShape, T("Outil Ellipse"), "circle", 'U', true},
    ToolInfo{Tool::Triangle, T("Outil Triangle"), "triangle", 'U', true},
    ToolInfo{Tool::Polygon, T("Outil Polygone"), "hexagon", 'U', true},
    ToolInfo{Tool::Star, T("Outil Etoile"), "star", 'U', true},
    ToolInfo{Tool::Line, T("Outil Trait"), "slash", 'U', true},
    ToolInfo{Tool::CustomShape, T("Outil Forme personnalisée"), "shapes", 'U', true},
    ToolInfo{Tool::Hand, T("Outil Main"), "hand", 'H', true},
    ToolInfo{Tool::RotateView, T("Outil Rotation de l'affichage"), "rotate-cw", 'R', true},
    ToolInfo{Tool::Zoom, T("Outil Zoom"), "search", 'Z', true},
};
#undef T

} // namespace

const ToolInfo& toolInfo(Tool tool)
{
    return *std::find_if(kTools.begin(), kTools.end(), [tool](const ToolInfo& i) { return i.tool == tool; });
}

const std::vector<AdjustmentBrushEntry>& adjustmentBrushEntries()
{
    using K = img::Adjustment::Kind;
    static const std::vector<AdjustmentBrushEntry> entries = {
        {QT_TRANSLATE_NOOP("Tools", "Lumière"), std::nullopt},
        {QT_TRANSLATE_NOOP("Tools", "Couleur et vibrance"), K::Vibrance},
        {QT_TRANSLATE_NOOP("Tools", "Clarté et suppression de la brume"), std::nullopt},
        {QT_TRANSLATE_NOOP("Tools", "Grain"), std::nullopt, true},
        {QT_TRANSLATE_NOOP("Tools", "Niveaux"), K::Levels},
        {QT_TRANSLATE_NOOP("Tools", "Courbes"), K::Curves},
        {QT_TRANSLATE_NOOP("Tools", "Exposition"), K::Exposure, true},
        {QT_TRANSLATE_NOOP("Tools", "Teinte/Saturation"), K::HueSaturation},
        {QT_TRANSLATE_NOOP("Tools", "Balance des couleurs"), K::ColorBalance},
        {QT_TRANSLATE_NOOP("Tools", "Noir et blanc"), K::BlackWhite},
        {QT_TRANSLATE_NOOP("Tools", "Filtre photo"), K::PhotoFilter},
        {QT_TRANSLATE_NOOP("Tools", "Mélangeur de couches"), K::ChannelMixer},
        {QT_TRANSLATE_NOOP("Tools", "Correspondance de couleurs"), K::ColorLookup},
        {QT_TRANSLATE_NOOP("Tools", "Correction sélective"), K::SelectiveColor, true},
        {QT_TRANSLATE_NOOP("Tools", "Négatif"), K::Invert},
        {QT_TRANSLATE_NOOP("Tools", "Isohélie"), K::Posterize},
        {QT_TRANSLATE_NOOP("Tools", "Seuil"), K::Threshold},
        {QT_TRANSLATE_NOOP("Tools", "Courbe de transfert de dégradé"), K::GradientMap},
    };
    return entries;
}

int adjustmentBrushEntryOf(img::Adjustment::Kind kind)
{
    const auto& e = adjustmentBrushEntries();
    for (size_t i = 0; i < e.size(); ++i)
        if (e[i].kind == kind) return static_cast<int>(i);
    return -1;
}

bool followAdjustmentLayer(ToolState& tools, const img::Layer* active)
{
    const uint64_t uid = active ? active->uid : 0;
    auto& ab = tools.adjustmentBrush;
    if (ab.followed == uid) return false;
    ab.followed = uid;
    if (!active || !active->adjustment) return false;
    const int entry = adjustmentBrushEntryOf(active->adjustment->kind);
    if (entry < 0 || entry == ab.entry) return false;
    ab.entry = entry;
    return true;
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
        {SelectionBrush, Lasso, PolygonLasso, MagneticLasso},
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

void TransformState::makeQuad()
{
    if (quad) return;
    quad = std::array<QPointF, 4>{map(box.topLeft()), map(box.topRight()), map(box.bottomRight()), map(box.bottomLeft())};
}

void TransformState::makeWarp()
{
    if (warp) return;
    img::Warp w;
    w.bounds = {box.left(), box.top(), box.right(), box.bottom()};
    const QRectF b = box;
    w.mesh = img::BezierMesh::fit(
        [this, b](double s, double t) {
            const QPointF p = map(QPointF(b.left() + s * b.width(), b.top() + t * b.height()));
            return img::P2{p.x(), p.y()};
        },
        {0, 1}, {0, 1});
    warp = std::move(w);
    warpGrid = 0;
}

std::optional<img::Homography> TransformState::homography() const
{
    if (!quad) return std::nullopt;
    img::Quad q;
    for (size_t i = 0; i < 4; ++i) q[i] = {(*quad)[i].x(), (*quad)[i].y()};
    return img::Homography::rectToQuad({box.left(), box.top(), box.right(), box.bottom()}, q);
}

bool TransformState::isIdentity() const
{
    if (warp) return warp->isIdentity();
    if (!quad) return matrix().isIdentity();
    const std::array<QPointF, 4> corners{box.topLeft(), box.topRight(), box.bottomRight(), box.bottomLeft()};
    for (size_t i = 0; i < 4; ++i)
        if (std::abs((*quad)[i].x() - corners[i].x()) > 1e-9 || std::abs((*quad)[i].y() - corners[i].y()) > 1e-9) return false;
    return true;
}

QPointF TransformState::map(QPointF p) const
{
    if (warp) {
        const auto [x, y] = warp->map(p.x(), p.y());
        return {x, y};
    }
    if (quad) {
        if (const auto h = homography()) {
            const auto [x, y] = h->apply(p.x(), p.y());
            return {x, y};
        }
    }
    const img::Affine a = matrix();
    return {a.a * p.x() + a.c * p.y() + a.tx, a.b * p.x() + a.d * p.y() + a.ty};
}

RetouchToolSettings defaultRetouch(Tool tool)
{
    RetouchToolSettings r;
    switch (tool) {
    case Tool::Blur: r.retouch.kind = img::RetouchKind::Blur; break;
    case Tool::Sharpen: r.retouch.kind = img::RetouchKind::Sharpen; break;
    case Tool::Smudge: r.retouch.kind = img::RetouchKind::Smudge; break;
    case Tool::Dodge: r.retouch.kind = img::RetouchKind::Dodge; break;
    case Tool::Burn: r.retouch.kind = img::RetouchKind::Burn; break;
    case Tool::BackgroundEraser:
        r.retouch.kind = img::RetouchKind::BackgroundErase;
        r.retouch.tolerance = 0.5f;
        r.brush.hardness = 1;
        break;
    case Tool::ColorReplacement:
        r.retouch.kind = img::RetouchKind::ColorReplace;
        r.retouch.mode = img::BlendMode::Color; // « Couleur », comme dans Photoshop
        break;
    case Tool::Sponge:
        r.retouch.kind = img::RetouchKind::Sponge;
        r.brush.flow = 0.5f; // « Flux » 50 %, comme dans Photoshop
        break;
    default: break;
    }
    return r;
}

img::Path ToolState::shapePath(Tool tool, const ShapeSettings& s, double x, double y, double w, double h)
{
    switch (tool) {
    case Tool::Rectangle: return img::roundedRectShape(x, y, w, h, s.radii);
    case Tool::EllipseShape: return img::ellipseShape(std::min(x, x + w), std::min(y, y + h), std::abs(w), std::abs(h));
    case Tool::Triangle: return img::roundCorners(img::triangleShape(x, y, w, h), s.triangleRadius);
    case Tool::Polygon: {
        const double ratio = s.starIndent > 0 ? 1 - std::clamp(s.starIndent, 1.0, 99.0) / 100 : 1;
        const bool star = ratio < 1;
        // Une étoile n'arrondit que ses pointes, comme dans Photoshop (règle de PhotoCraft)
        return img::roundCorners(img::polygonShape(std::min(x, x + w), std::min(y, y + h), std::abs(w), std::abs(h), s.sides, ratio), s.polygonRadius,
                                 [star](size_t i) { return !star || i % 2 == 0; });
    }
    case Tool::Star: // règle de PhotoCraft : rayon intérieur à 0,5, seules les pointes s'arrondissent
        return img::roundCorners(img::polygonShape(std::min(x, x + w), std::min(y, y + h), std::abs(w), std::abs(h), std::clamp(s.starPoints, 3, 20), 0.5),
                                 s.radii[0], [](size_t i) { return i % 2 == 0; });
    case Tool::CustomShape: return img::fitPath(customShape(s).path, std::min(x, x + w), std::min(y, y + h), std::abs(w), std::abs(h), false);
    case Tool::Line:
        return img::lineShape({x, y}, {x + w, y + h}, s.weight, s.arrowStart, s.arrowEnd, s.arrowWidth / 100 * s.weight, s.arrowLength / 100 * s.weight,
                              s.arrowConcavity);
    default: return {};
    }
}

Tool ToolState::frameShapeTool(int shape)
{
    switch (shape) {
    case 1: return Tool::EllipseShape;
    case 2: return Tool::Triangle;
    case 3: return Tool::Polygon;
    case 4: return Tool::CustomShape;
    default: return Tool::Rectangle;
    }
}

ToolState::ShapeSettings ToolState::frameShapeSettings() const
{
    // Un seul rayon pour les trois formes qui s'arrondissent (Rectangle, Triangle, Polygone), comme PhotoCraft
    ShapeSettings s = frame.s;
    s.radii = {frame.radius, frame.radius, frame.radius, frame.radius};
    s.triangleRadius = s.polygonRadius = frame.radius;
    return s;
}

QString ToolState::shapeBaseName(Tool tool)
{
    switch (tool) {
    case Tool::Rectangle: return QCoreApplication::translate("ToolState", "Rectangle");
    case Tool::EllipseShape: return QCoreApplication::translate("ToolState", "Ellipse");
    case Tool::Triangle: return QCoreApplication::translate("ToolState", "Triangle");
    case Tool::Polygon: return QCoreApplication::translate("ToolState", "Polygone");
    case Tool::Star: return QCoreApplication::translate("ToolState", "Etoile");
    case Tool::Line: return QCoreApplication::translate("ToolState", "Trait");
    default: return QCoreApplication::translate("ToolState", "Forme");
    }
}

img::ShapePreset ToolState::customShape(const ShapeSettings& s)
{
    if (s.custom) return *s.custom;
    static const img::ShapePreset first = img::builtinShapes().front().items.front();
    return first;
}

std::optional<img::ShapeStroke> ToolState::shapeStroke(const ShapeSettings& s)
{
    if (!s.stroke.isValid() || s.strokeWidth <= 0) return std::nullopt;
    img::ShapeStroke st;
    st.width = static_cast<float>(s.strokeWidth);
    st.color = {static_cast<float>(s.stroke.redF()), static_cast<float>(s.stroke.greenF()), static_cast<float>(s.stroke.blueF())};
    st.align = s.strokeAlign;
    st.cap = s.strokeCap;
    st.join = s.strokeJoin;
    st.dashes = img::strokeDashes(s.strokeDash);
    return st;
}

std::array<double, 4> CloneSlot::matrix() const
{
    // Source → destination : échelle (avec les symétries), puis rotation ; la rotation est dans le sens inverse des
    // aiguilles d'une montre à l'écran (sens horaire en y vers le bas). La matrice voulue est l'inverse.
    const double sx = std::max(width / 100.0, 1e-3) * (flipH ? -1.0 : 1.0);
    const double sy = std::max(height / 100.0, 1e-3) * (flipV ? -1.0 : 1.0);
    const double a = -rotation * M_PI / 180.0;
    const double s = std::sin(a), c = std::cos(a);
    const double f[4] = {c * sx, -s * sy, s * sx, c * sy};
    const double det = f[0] * f[3] - f[1] * f[2];
    return {f[3] / det, -f[1] / det, -f[2] / det, f[0] / det};
}

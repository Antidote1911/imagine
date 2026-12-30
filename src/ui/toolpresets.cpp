#include "toolpresets.h"

#include "brushespanel.h"
#include "i18n.h"
#include "icons.h"
#include "patternpicker.h"
#include "popupresize.h"
#include "shapepicker.h"
#include "toolsettings.h"
#include "presetguard.h"

#include <QCheckBox>
#include <QDialog>
#include <QDir>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLineEdit>
#include <QPersistentModelIndex>
#include <QLabel>
#include <QListWidget>
#include <QKeyEvent>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QSettings>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <tuple>

namespace {

// Seuls ces huit outils se convertissent en formes dans PhotoCraft (#19841).
bool convertible(Tool t)
{
    return t == Tool::Brush || t == Tool::Pencil || t == Tool::Eraser || t == Tool::MixerBrush ||
           t == Tool::CloneStamp || t == Tool::HistoryBrush || t == Tool::Blur || t == Tool::Dodge;
}

void applyPresetBrush(const QVariantMap& options, img::BrushSettings& brush)
{
    const auto patch = options.value(QStringLiteral("brush")).toMap();
    // Un préréglage partiel peut ne changer que la taille et la dureté. Une forme complète d'Imagine
    // enregistre toujours la rondeur et l'absence de « tip » y désigne une pointe ronde.
    const auto tip = brush.tip;
    const auto tipName = brush.tipName;
    const auto locks = brush.locks; // réglage de l'outil, pas de la forme
    brushFromMap(patch, brush);
    brush.locks = locks;
    if (!patch.contains(QStringLiteral("tip")) && !patch.contains(QStringLiteral("roundness")) &&
        !patch.value(QStringLiteral("roundTip")).toBool()) {
        brush.tip = tip;
        brush.tipName = tipName;
    }
}

// Le dégradé de l'outil, gardé en entier : il reste même effacé du panneau Dégradés
QVariantList numbers(const auto& values)
{
    QVariantList out;
    for (const float v : values) out.append(double(v));
    return out;
}

QVariantMap gradientToMap(const img::GradientPreset& g)
{
    QVariantList colors, opacity;
    for (const auto& c : g.colors) colors.append(QVariant(QVariantList{double(c.location), int(c.source), double(c.rgb[0]), double(c.rgb[1]), double(c.rgb[2])}));
    for (const auto& [at, alpha] : g.opacity) opacity.append(QVariant(QVariantList{double(at), double(alpha)}));
    QVariantList noise; // rugosité, modèle, couleurs restreintes, transparence, départ, puis les bornes
    if (const auto& n = g.noise) {
        noise = {double(n->roughness), int(n->model), n->restrictColors, n->transparency, n->seed};
        noise << numbers(n->low) << numbers(n->high);
    }
    return {{QStringLiteral("noise"), noise}, {QStringLiteral("name"), QString::fromStdString(g.name)}, {QStringLiteral("colors"), colors}, {QStringLiteral("opacity"), opacity},
            {QStringLiteral("colorMidpoints"), numbers(g.colorMidpoints)}, {QStringLiteral("opacityMidpoints"), numbers(g.opacityMidpoints)},
            {QStringLiteral("smoothness"), double(g.smoothness)}};
}

// Rien pour un dégradé absent ou abîmé : celui de l'outil reste
std::optional<img::GradientPreset> gradientFromMap(const QVariantMap& m)
{
    img::GradientPreset g;
    g.name = m.value(QStringLiteral("name")).toString().toStdString();
    bool sound = true;
    const auto share = [&](const QVariant& v) {
        bool ok = false;
        const double d = v.toDouble(&ok);
        sound = sound && ok && std::isfinite(d) && d >= 0 && d <= 1;
        return static_cast<float>(d);
    };
    for (const QVariant& v : m.value(QStringLiteral("colors")).toList()) {
        const auto c = v.toList();
        const int source = c.size() == 5 ? c[1].toInt() : -1;
        if (source < 0 || source > int(img::GradientPreset::Source::Rgb)) return std::nullopt;
        g.colors.push_back({share(c[0]), static_cast<img::GradientPreset::Source>(source), {share(c[2]), share(c[3]), share(c[4])}});
    }
    for (const QVariant& v : m.value(QStringLiteral("opacity")).toList()) {
        const auto o = v.toList();
        if (o.size() != 2) return std::nullopt;
        g.opacity.emplace_back(share(o[0]), share(o[1]));
    }
    for (const QVariant& v : m.value(QStringLiteral("colorMidpoints")).toList()) g.colorMidpoints.push_back(share(v));
    for (const QVariant& v : m.value(QStringLiteral("opacityMidpoints")).toList()) g.opacityMidpoints.push_back(share(v));
    g.smoothness = share(m.value(QStringLiteral("smoothness")));
    if (const QVariantList v = m.value(QStringLiteral("noise")).toList(); v.size() == 11 && v[1].toInt() >= 0 && v[1].toInt() <= int(img::NoiseGradient::Model::Lab))
        g.noise = img::NoiseGradient{share(v[0]), static_cast<img::NoiseGradient::Model>(v[1].toInt()), v[2].toBool(), v[3].toBool(), v[4].toInt(),
                                     {share(v[5]), share(v[6]), share(v[7])}, {share(v[8]), share(v[9]), share(v[10])}};
    if (!sound || g.colors.size() < 2) return std::nullopt;
    return g;
}

// Outils dont la forme fait partie des options
bool hasBrush(Tool t)
{
    switch (t) {
    case Tool::Brush: case Tool::Pencil: case Tool::Eraser: case Tool::CloneStamp: case Tool::Healing: case Tool::SpotHealing:
    case Tool::Remove: case Tool::HistoryBrush: case Tool::ArtHistoryBrush: case Tool::MixerBrush: case Tool::PatternStamp:
    case Tool::QuickSelection: case Tool::SelectionBrush: case Tool::Blur: case Tool::Sharpen: case Tool::Smudge: case Tool::Dodge:
    case Tool::Burn: case Tool::Sponge: case Tool::ColorReplacement: case Tool::BackgroundEraser: case Tool::AdjustmentBrush:
        return true;
    default:
        return false;
    }
}

img::BrushSettings& brushOf(ToolState& s, Tool t)
{
    const Tool keep = s.tool;
    s.tool = t;
    img::BrushSettings& b = s.activeBrush();
    s.tool = keep;
    return b;
}

} // namespace

bool toolPaintsColor(Tool t)
{
    return t == Tool::Brush || t == Tool::Pencil || t == Tool::MixerBrush || t == Tool::ColorReplacement || t == Tool::PaintBucket || t == Tool::OutlineFill ||
           t == Tool::Gradient || ToolState::shapeTool(t) || t == Tool::Type || t == Tool::VerticalType;
}

QVariantMap captureToolOptions(const ToolState& tools, Tool tool)
{
    ToolState& s = const_cast<ToolState&>(tools); // brushOf ne fait que lire
    QVariantMap m;
    if (hasBrush(tool)) m.insert(QStringLiteral("brush"), brushToMap(brushOf(s, tool)));
    switch (tool) {
    case Tool::Eraser:
        m.insert(QStringLiteral("eraserMode"), static_cast<int>(tools.eraserMode));
        m.insert(QStringLiteral("eraseToHistory"), tools.eraseToHistory);
        break;
    case Tool::Pencil: m.insert(QStringLiteral("autoErase"), tools.autoErase); break;
    case Tool::AdjustmentBrush: m.insert(QStringLiteral("subtract"), tools.adjustmentBrush.subtract); break;
    case Tool::ArtHistoryBrush:
        m.insert(QStringLiteral("artStyle"), static_cast<int>(tools.artStyle));
        m.insert(QStringLiteral("artArea"), tools.artArea);
        m.insert(QStringLiteral("artTolerance"), tools.artTolerance);
        break;
    case Tool::CloneStamp:
        m.insert(QStringLiteral("aligned"), tools.clone.aligned);
        m.insert(QStringLiteral("sample"), static_cast<int>(tools.clone.sample));
        break;
    case Tool::OutlineFill: return outlineToMap(tools.outlineFill);
    case Tool::PaintBucket:
        m.insert(QStringLiteral("tolerance"), tools.bucket.tolerance);
        m.insert(QStringLiteral("contiguous"), tools.bucket.contiguous);
        m.insert(QStringLiteral("antialias"), tools.bucket.antialias);
        m.insert(QStringLiteral("allLayers"), tools.bucket.allLayers);
        m.insert(QStringLiteral("opacity"), tools.bucket.opacity);
        m.insert(QStringLiteral("mode"), static_cast<int>(tools.bucket.mode));
        m.insert(QStringLiteral("usePattern"), tools.bucket.usePattern);
        if (tools.bucket.usePattern) m.insert(QStringLiteral("pattern"), QString::fromStdString(tools.pattern.name)); // PhotoCraft #31827
        break;
    case Tool::Eyedropper:
    case Tool::ColorSampler:
        m.insert(QStringLiteral("sampleSize"), tools.eyedropperSize);
        if (tool == Tool::Eyedropper) {
            m.insert(QStringLiteral("ring"), tools.samplingRing);
            m.insert(QStringLiteral("layers"), static_cast<int>(tools.eyedropperLayers));
        }
        break;
    case Tool::MagicWand:
        m.insert(QStringLiteral("tolerance"), tools.wand.tolerance);
        m.insert(QStringLiteral("contiguous"), tools.wand.contiguous);
        m.insert(QStringLiteral("antialias"), tools.wand.antialias);
        m.insert(QStringLiteral("allLayers"), tools.wand.allLayers);
        m.insert(QStringLiteral("sampleSize"), tools.wand.sampleSize);
        break;
    case Tool::Crop:
        m.insert(QStringLiteral("cropDelete"), tools.cropDelete);
        m.insert(QStringLiteral("cropFields"), tools.crop.save());
        break;
    case Tool::RectMarquee:
    case Tool::EllipseMarquee:
    case Tool::MagneticLasso: {
        const auto it = tools.selectionTools.find(tool);
        const auto selection = it == tools.selectionTools.end() ? SelectionToolSettings{} : it->second;
        m.insert(QStringLiteral("feather"), selection.feather);
        if (tool == Tool::MagneticLasso) break;
        const auto& style = selection.style;
        m.insert(QStringLiteral("style"), style.kind);
        if (style.kind == RectStyle::FixedRatio) {
            m.insert(QStringLiteral("ratioW"), style.ratioW);
            m.insert(QStringLiteral("ratioH"), style.ratioH);
        } else if (style.kind == RectStyle::FixedSize) {
            m.insert(QStringLiteral("sizeW"), style.sizeW);
            m.insert(QStringLiteral("sizeH"), style.sizeH);
            m.insert(QStringLiteral("unitW"), style.unitW);
            m.insert(QStringLiteral("unitH"), style.unitH);
        }
        break;
    }
    case Tool::Pen: m.insert(QStringLiteral("penShape"), tools.penShape); break;
    case Tool::Type:
    case Tool::VerticalType:
        m.insert(QStringLiteral("textSize"), tools.text.size);
        m.insert(QStringLiteral("textFamily"), QString::fromStdString(tools.text.family));
        m.insert(QStringLiteral("textStyle"), QString::fromStdString(tools.text.style));
        {
            const QColor c = tools.newTextColor(); // PhotoCraft #31825
            m.insert(QStringLiteral("textColor"), QVariantList{c.redF(), c.greenF(), c.blueF(), c.alphaF()});
        }
        break;
    case Tool::Rectangle:
    case Tool::EllipseShape:
    case Tool::Polygon:
    case Tool::Line:
    case Tool::CustomShape:
        m.insert(QStringLiteral("shapeMode"), static_cast<int>(tools.shape.mode));
        if (tool == Tool::Rectangle) {
            QVariantList radii;
            for (double r : tools.shape.radii) radii.append(r);
            m.insert(QStringLiteral("radii"), radii);
        }
        if (tool == Tool::Rectangle || tool == Tool::EllipseShape) {
            const ToolState::ShapeGear& g = tools.shape.gear(tool);
            m.insert(QStringLiteral("constraint"), static_cast<int>(g.constraint));
            m.insert(QStringLiteral("fixedSize"), QVariantList{g.fixedWidth, g.fixedHeight});
            m.insert(QStringLiteral("ratio"), QVariantList{g.ratioWidth, g.ratioHeight});
            m.insert(QStringLiteral("fromCenter"), g.fromCenter);
        }
        if (tool == Tool::Polygon) m.insert(QStringLiteral("sides"), tools.shape.sides);
        if (tool == Tool::CustomShape) { // la forme elle-même (PhotoCraft #31830)
            const img::ShapePreset shape = ToolState::customShape(tools.shape);
            m.insert(QStringLiteral("shapeName"), QString::fromStdString(shape.name));
            m.insert(QStringLiteral("shapePath"), QString::fromStdString(img::shapeToText(shape.path)));
        }
        if (tool == Tool::Line) {
            m.insert(QStringLiteral("weight"), tools.shape.weight);
            m.insert(QStringLiteral("arrowStart"), tools.shape.arrowStart);
            m.insert(QStringLiteral("arrowEnd"), tools.shape.arrowEnd);
        }
        break;
    case Tool::Blur: case Tool::Sharpen: case Tool::Smudge:
        m.insert(QStringLiteral("strength"), std::round(s.retouchSettings(tool).retouch.strength * 10000.) / 100);
        break;
    case Tool::Gradient:
        m.insert(QStringLiteral("gradientType"), static_cast<int>(tools.gradient.type));
        m.insert(QStringLiteral("gradient"), gradientToMap(tools.gradient.preset)); // PhotoCraft #31170
        break;
    case Tool::BackgroundEraser: m.insert(QStringLiteral("sampling"), static_cast<int>(s.retouchSettings(tool).retouch.sampling)); break;
    default: break;
    }
    return m;
}

QString applyToolOptions(ToolState& tools, Tool tool, const QVariantMap& m)
{
    QString notice;
    if (hasBrush(tool) && m.contains(QStringLiteral("brush"))) {
        auto& brush = brushOf(tools, tool);
        applyPresetBrush(m, brush);
        if (tool == Tool::Remove) brush.shapeDynamics.size.control = img::BrushControl::Off;
    }
    const auto flag = [&](const char* key, bool& v) {
        if (m.contains(QLatin1String(key))) v = m.value(QLatin1String(key)).toBool();
    };
    const auto number = [&](const char* key, int& v, int lo, int hi) {
        if (m.contains(QLatin1String(key))) v = std::clamp(m.value(QLatin1String(key)).toInt(), lo, hi);
    };
    const auto real = [](const QVariant& value, double& target, double lo, double hi) {
        bool ok = false;
        const double v = value.toDouble(&ok);
        if (ok && std::isfinite(v)) target = std::clamp(v, lo, hi);
    };
    const auto choice = [&](const char* key, auto& v, auto last) {
        int index = static_cast<int>(v);
        number(key, index, 0, static_cast<int>(last));
        v = static_cast<decltype(last)>(index);
    };
    switch (tool) {
    case Tool::Eraser: {
        int mode = static_cast<int>(tools.eraserMode);
        number("eraserMode", mode, 0, 2);
        tools.eraserMode = static_cast<EraserMode>(mode);
        flag("eraseToHistory", tools.eraseToHistory);
        break;
    }
    case Tool::Pencil: {
        bool on = tools.autoErase;
        flag("autoErase", on);
        tools.setAutoErase(on);
        break;
    }
    case Tool::AdjustmentBrush: flag("subtract", tools.adjustmentBrush.subtract); break;
    case Tool::ArtHistoryBrush:
        choice("artStyle", tools.artStyle, img::ArtStyle::LooseCurlLong);
        number("artArea", tools.artArea, 0, 500);
        number("artTolerance", tools.artTolerance, 0, 100);
        break;
    case Tool::CloneStamp: {
        flag("aligned", tools.clone.aligned);
        int sample = static_cast<int>(tools.clone.sample);
        number("sample", sample, 0, 2);
        tools.clone.sample = static_cast<CloneSample>(sample);
        break;
    }
    case Tool::OutlineFill: outlineFromMap(m, tools.outlineFill); break;
    case Tool::PaintBucket: {
        number("tolerance", tools.bucket.tolerance, 0, 255);
        flag("contiguous", tools.bucket.contiguous);
        flag("antialias", tools.bucket.antialias);
        flag("allLayers", tools.bucket.allLayers);
        number("opacity", tools.bucket.opacity, 1, 100);
        int mode = static_cast<int>(tools.bucket.mode);
        number("mode", mode, 0, static_cast<int>(img::BlendMode::Clear));
        tools.bucket.mode = static_cast<img::BlendMode>(mode);
        flag("usePattern", tools.bucket.usePattern);
        // Un motif qui n'est plus dans la bibliothèque laisse celui en cours
        if (const auto* pattern = m.contains(QStringLiteral("pattern")) ? PatternLibrary::instance().find(m.value(QStringLiteral("pattern")).toString().toStdString()) : nullptr)
            tools.pattern = *pattern;
        break;
    }
    case Tool::Eyedropper:
    case Tool::ColorSampler:
        tools.eyedropperSize = validSampleSize(m.value("sampleSize").toInt(), tools.eyedropperSize);
        if (m.contains(QStringLiteral("ring"))) tools.samplingRing = m.value("ring").toBool();
        if (m.contains(QStringLiteral("layers"))) tools.eyedropperLayers = validSampleLayers(m.value("layers").toInt());
        break;
    case Tool::MagicWand:
        number("tolerance", tools.wand.tolerance, 0, 255);
        flag("contiguous", tools.wand.contiguous);
        flag("antialias", tools.wand.antialias);
        flag("allLayers", tools.wand.allLayers);
        tools.wand.sampleSize = validSampleSize(m.value("sampleSize").toInt(), tools.wand.sampleSize);
        break;
    case Tool::Crop:
        flag("cropDelete", tools.cropDelete);
        if (m.contains("cropFields")) tools.crop.load(m.value("cropFields").toStringList());
        break;
    case Tool::RectMarquee:
    case Tool::EllipseMarquee:
    case Tool::MagneticLasso: {
        auto& selection = tools.selectionTools[tool];
        real(m.value(QStringLiteral("feather")), selection.feather, 0, 1000);
        if (tool == Tool::MagneticLasso) break;
        auto& style = selection.style;
        number("style", style.kind, RectStyle::Normal, RectStyle::FixedSize);
        real(m.value(QStringLiteral("ratioW")), style.ratioW, 0.001, 999);
        real(m.value(QStringLiteral("ratioH")), style.ratioH, 0.001, 999);
        real(m.value("sizeW"), style.sizeW, 1, 30000);
        real(m.value("sizeH"), style.sizeH, 1, 30000);
        number("unitW", style.unitW, 0, 6);
        number("unitH", style.unitH, 0, 6);
        break;
    }
    case Tool::Pen: flag("penShape", tools.penShape); break;
    case Tool::Type:
    case Tool::VerticalType:
        if (m.contains("textFamily")) tools.setTextFamily(m.value("textFamily").toString());
        if (m.contains("textStyle")) tools.setTextStyle(m.value("textStyle").toString());
        if (m.contains(QStringLiteral("textSize"))) {
            double size = tools.text.size;
            real(m.value(QStringLiteral("textSize")), size, 0.01, 1296);
            tools.setTextSize(size);
        }
        // Un outil prédéfini d'avant, sans couleur, ou une couleur abîmée laissent celle du prochain texte
        if (const auto c = m.value(QStringLiteral("textColor")).toList();
            c.size() == 4 && std::ranges::all_of(c, [](const QVariant& v) { return v.canConvert<double>() && std::abs(v.toDouble()) <= 1000; }))
            tools.presetTextColor = QColor::fromRgbF(c[0].toFloat(), c[1].toFloat(), c[2].toFloat(), std::clamp(c[3].toFloat(), 0.f, 1.f));
        break;
    case Tool::Rectangle:
    case Tool::EllipseShape:
    case Tool::Polygon:
    case Tool::Line:
    case Tool::CustomShape:
        choice("shapeMode", tools.shape.mode, ToolState::ShapeMode::Pixels);
        if (tool == Tool::Rectangle) {
            const auto radii = m.value(QStringLiteral("radii")).toList();
            for (int i = 0; i < 4; ++i)
                real(radii.size() == 4 ? radii[i] : m.value(QStringLiteral("radius")), tools.shape.radii[static_cast<size_t>(i)], 0, ToolState::kMaxRadius);
        }
        if (tool == Tool::Rectangle || tool == Tool::EllipseShape) {
            ToolState::ShapeGear& g = tools.shape.gear(tool);
            choice("constraint", g.constraint, ToolState::ShapeGear::Proportional);
            const auto pair = [&](const char* key, double& w, double& h, double most) {
                if (const auto v = m.value(QLatin1String(key)).toList(); v.size() == 2) real(v[0], w, 0, most), real(v[1], h, 0, most);
            };
            pair("fixedSize", g.fixedWidth, g.fixedHeight, 300000);
            pair("ratio", g.ratioWidth, g.ratioHeight, 99999);
            flag("fromCenter", g.fromCenter);
        }
        if (tool == Tool::Polygon) number("sides", tools.shape.sides, 3, 100);
        if (tool == Tool::CustomShape && m.contains(QStringLiteral("shapePath"))) {
            // Trouvée par son tracé : elle a pu changer de nom, et une autre avoir pris le sien ; de plusieurs, celle du nom gardé
            const QString name = m.value(QStringLiteral("shapeName")).toString();
            const std::string path = m.value(QStringLiteral("shapePath")).toString().toStdString();
            const img::ShapePreset* found = nullptr;
            for (const auto& group : ShapeLibrary::instance().groups())
                for (const auto& shape : group.items)
                    if (img::shapeToText(shape.path) == path && (!found || (found->name != name.toStdString() && shape.name == name.toStdString()))) found = &shape;
            if (found) tools.shape.custom = *found;
            else notice = QCoreApplication::translate("ToolPresetList", "La forme personnalisée « %1 » de cet outil prédéfini n'est plus dans la bibliothèque. L'outil garde sa forme actuelle.").arg(name);
        }
        if (tool == Tool::Line) {
            real(m.value(QStringLiteral("weight")), tools.shape.weight, 1, 1000);
            flag("arrowStart", tools.shape.arrowStart);
            flag("arrowEnd", tools.shape.arrowEnd);
        }
        break;
    case Tool::Blur: case Tool::Sharpen: case Tool::Smudge: {
        float& strength = tools.retouchSettings(tool).retouch.strength;
        double percent = strength * 100.;
        real(m.value(QStringLiteral("strength")), percent, 1, 100);
        strength = static_cast<float>(percent / 100);
        break;
    }
    case Tool::Gradient:
        choice("gradientType", tools.gradient.type, img::GradientType::Diamond);
        if (auto gradient = gradientFromMap(m.value(QStringLiteral("gradient")).toMap())) tools.gradient.preset = std::move(*gradient);
        break;
    case Tool::BackgroundEraser:
        choice("sampling", tools.retouchSettings(tool).retouch.sampling, img::ReplaceSampling::BackgroundSwatch);
        break;
    default: break;
    }
    return notice;
}

void resetTool(ToolState& t, Tool tool)
{
    const ToolState d;
    if (hasBrush(tool)) {
        // La pression de la barre reste aux outils où PhotoCraft la garde (#17700, #17768, #17825, #18335, #18058)
        img::BrushSettings& b = brushOf(t, tool);
        const bool size = b.pressureSize, opacity = b.pressureOpacity;
        b = brushOf(const_cast<ToolState&>(d), tool);
        const bool both = tool == Tool::Eraser || tool == Tool::Pencil || tool == Tool::HistoryBrush || tool == Tool::ArtHistoryBrush;
        if (both || tool == Tool::BackgroundEraser) b.pressureSize = size;
        if (both) b.pressureOpacity = opacity;
        // La texture du Pinceau repart du premier motif de la bibliothèque (PhotoCraft #27447)
        if (tool == Tool::Brush)
            for (const img::PatternGroup& g : PatternLibrary::instance().groups())
                if (!g.items.empty()) {
                    b.texture.pattern = img::brushPatternFrom(g.items.front());
                    break;
                }
        t.brushPresets.erase(tool);
        t.brushRanks.erase(tool);
    }
    const auto selection = [&] {
        t.selectionTools.erase(tool);
        t.selectionOp = d.selectionOp;
    };
    const auto path = [&] {
        t.penShape = d.penShape;
        t.pathOp = d.pathOp;
    };
    switch (tool) {
    case Tool::Move:
        t.move = d.move;
        // La Transformation manuelle reprend la méthode des Préférences (PhotoCraft)
        t.transform.methodPicked = false;
        t.followInterpolation();
        t.warpGuides = {}; // les lignes de repère de la Déformation, enregistrées comme le bouton Paramètres les enregistre
        t.warpGuides.save();
        break;
    case Tool::Artboard:
        t.artboard.width = d.artboard.width;
        t.artboard.height = d.artboard.height;
        t.artboard.adding = false;
        t.artboard.autoNest = d.artboard.autoNest;
        t.artboard.next = d.artboard.next;
        break;
    case Tool::RectMarquee: case Tool::EllipseMarquee: case Tool::SingleRowMarquee: case Tool::SingleColumnMarquee:
    case Tool::Lasso: case Tool::PolygonLasso: selection(); break;
    case Tool::MagneticLasso: selection(), t.magnetic = d.magnetic; break;
    case Tool::SelectionBrush: t.selectionBrush = d.selectionBrush; break;
    case Tool::ObjectSelection: selection(), t.object = d.object; break;
    case Tool::QuickSelection: t.quick = d.quick; break;
    case Tool::Eyedropper: t.samplingRing = d.samplingRing, t.eyedropperLayers = d.eyedropperLayers; [[fallthrough]];
    case Tool::ColorSampler: t.eyedropperSize = d.eyedropperSize; break;
    case Tool::MagicWand: selection(), t.wand = d.wand; break;
    case Tool::Crop: t.cropDelete = d.cropDelete, t.crop = d.crop; break;
    case Tool::PerspectiveCrop:
        t.perspective = d.perspective, t.perspectiveGrid = d.perspectiveGrid;
        break;
    case Tool::Slice: case Tool::SliceSelect: t.slice = d.slice; break;
    case Tool::Frame: t.frame = d.frame; break;
    case Tool::SpotHealing: t.spotHeal = d.spotHeal; break;
    case Tool::Remove: t.remove = d.remove; break;
    case Tool::Healing: {
        HealSettings h = d.heal;
        h.offset = t.heal.offset;
        t.heal = h;
        break;
    }
    case Tool::Patch:
        t.patch.contentAware = d.patch.contentAware, t.patch.destination = d.patch.destination, t.patch.transparent = d.patch.transparent;
        t.patch.diffusion = d.patch.diffusion, t.patch.patchAllLayers = d.patch.patchAllLayers; // Structure et Couleur restent (#12127)
        break;
    case Tool::ContentAwareMove: // le Mode reste (#12183)
        t.patch.structure = d.patch.structure, t.patch.color = d.patch.color, t.patch.moveAllLayers = d.patch.moveAllLayers;
        t.patch.transformOnDrop = d.patch.transformOnDrop;
        break;
    case Tool::RedEye: t.redEye = d.redEye; break;
    case Tool::Pencil: t.setAutoErase(d.autoErase); break;
    case Tool::MixerBrush:
        t.mixer = d.mixer;
        t.mixerSampleAll = d.mixerSampleAll;
        t.mixerSolidOnly = d.mixerSolidOnly;
        t.mixerCombination = d.mixerCombination;
        break;
    case Tool::AdjustmentBrush: {
        const uint64_t followed = t.adjustmentBrush.followed;
        t.adjustmentBrush = d.adjustmentBrush;
        t.adjustmentBrush.followed = followed;
        break;
    }
    case Tool::CloneStamp: t.clone.aligned = d.clone.aligned, t.clone.sample = d.clone.sample; break; // les points sources restent
    case Tool::PatternStamp: t.patternAligned = d.patternAligned; t.patternImpressionist = d.patternImpressionist; t.patternScale = d.patternScale; t.patternAngle = d.patternAngle;
        t.patternStampPattern = d.pattern; // le premier motif ; celui du Pot et de Remplir reste (#12868)
        break;
    case Tool::ArtHistoryBrush: t.artStyle = d.artStyle, t.artArea = d.artArea, t.artTolerance = d.artTolerance; break;
    case Tool::Eraser: t.eraserMode = d.eraserMode, t.eraseToHistory = d.eraseToHistory; break;
    case Tool::MagicEraser: t.magicEraser = d.magicEraser; break;
    case Tool::Gradient: {
        const img::GradientPreset chosen = t.gradient.preset;
        t.gradient = d.gradient;
        t.gradient.preset = chosen;
        break;
    }
    case Tool::PaintBucket: t.bucket = d.bucket; break;
    case Tool::OutlineFill: t.outlineFill = d.outlineFill; break;
    case Tool::Blur: case Tool::Sharpen: case Tool::Smudge:
    case Tool::Dodge: case Tool::Burn: case Tool::Sponge:
    case Tool::ColorReplacement: case Tool::BackgroundEraser: t.retouchTools.erase(tool); break;
    case Tool::Pen: path(), t.autoAddDelete = d.autoAddDelete, t.rubberBand = d.rubberBand, t.pathThickness = d.pathThickness, t.pathColor = d.pathColor; break;
    case Tool::FreeformPen: path(), t.curveFit = d.curveFit; break;
    case Tool::CurvaturePen: path(), t.rubberBand = d.rubberBand, t.pathThickness = d.pathThickness, t.pathColor = d.pathColor; break; // PhotoCraft #33411
    case Tool::PathSelection: case Tool::DirectSelection: t.constrainPathDragging = d.constrainPathDragging, t.pathAllLayers = d.pathAllLayers; break;
    case Tool::Type: case Tool::VerticalType: case Tool::VerticalTypeMask: case Tool::HorizontalTypeMask:
        t.text = d.text;
        t.presetTextColor.reset();
        t.chosenType.reset();
        break;
    case Tool::Rectangle: case Tool::EllipseShape: case Tool::Triangle: case Tool::Polygon: case Tool::Star: case Tool::Line: case Tool::CustomShape: {
        const auto custom = t.shape.custom;
        const ToolState::ShapeStroke live = t.shape;
        const auto units = std::pair(t.shape.strokeWidthUnit, t.shape.radiusUnit); // gardées (PhotoCraft #16812)
        // La roue dentée du Rectangle et celle de l'Ellipse ne repartent qu'avec leur outil (PhotoCraft #13233)
        const ToolState::ShapeGear gears[2] = {t.shape.gear(Tool::Rectangle), t.shape.gear(Tool::EllipseShape)};
        t.shape = d.shape;
        if (tool != Tool::Rectangle) t.shape.gear(Tool::Rectangle) = gears[0];
        if (tool != Tool::EllipseShape) t.shape.gear(Tool::EllipseShape) = gears[1];
        std::tie(t.shape.strokeWidthUnit, t.shape.radiusUnit) = units;
        t.shape.custom = custom;
        if (t.penStroke) { // une plume en main garde son contour
            t.otherStroke = d.shape;
            static_cast<ToolState::ShapeStroke&>(t.shape) = live;
        }
        break;
    }
    case Tool::Hand: t.handScrollAll = d.handScrollAll; break;
    case Tool::RotateView: t.rotateAll = d.rotateAll; break;
    // Zoom avant ou arrière reste, « Réinitialiser tous les outils » compris (PhotoCraft #12066, #18191)
    case Tool::Zoom: t.zoomScrubby = d.zoomScrubby, t.zoomAllWindows = d.zoomAllWindows, t.zoomResizeWindows = d.zoomResizeWindows; break;
    default: break;
    }
}

void resetAllTools(ToolState& tools)
{
    for (const auto& group : toolGroups())
        for (Tool t : group) resetTool(tools, t);
    // « Réinitialiser tous les outils » remet aussi ce que « Réinitialiser l'outil » garde
    const ToolState d;
    tools.patch = d.patch;
    tools.transformRelative = d.transformRelative;
    tools.patternStampPattern.reset();
    for (const auto& group : toolGroups())
        for (Tool t : group)
            if (hasBrush(t)) brushOf(tools, t) = brushOf(const_cast<ToolState&>(d), t);
}

// ------------------------------------------------------------------ bibliothèque

ToolPresetLibrary& ToolPresetLibrary::instance()
{
    static ToolPresetLibrary lib;
    return lib;
}

// L'ordre mesuré de Photoshop pour les outils de sa liste, puis celui de la barre d'outils
static int toolRank(Tool tool)
{
    static const Tool measured[] = {Tool::Healing, Tool::RectMarquee, Tool::MagneticLasso, Tool::Crop, Tool::PaintBucket, Tool::Pen,
                                    Tool::Type, Tool::VerticalType, Tool::Rectangle, Tool::EllipseShape, Tool::Polygon, Tool::Line,
                                    Tool::CustomShape, Tool::Gradient, Tool::Brush, Tool::BackgroundEraser};
    const auto at = std::ranges::find(measured, tool);
    return at != std::end(measured) ? static_cast<int>(at - std::begin(measured)) : 100 + static_cast<int>(tool);
}

static std::tuple<int, QString, QString> sortKey(const ToolPreset& p) { return {toolRank(p.tool), p.name.toLower(), p.name}; }

void ToolPresetLibrary::sort()
{
    if (sorted_) std::ranges::stable_sort(presets_, {}, sortKey);
}

void ToolPresetLibrary::setSortByTool(bool on)
{
    if (on == sorted_) return;
    sorted_ = on;
    sort();
    save();
    emit changed();
}

namespace {

std::vector<ToolPreset> readToolPresets(const QSettings& settings, bool* lost = nullptr)
{
    std::vector<ToolPreset> presets;
    for (const QVariant& v : settings.value(QStringLiteral("toolPresets/list")).toList()) {
        const QVariantMap m = v.toMap();
        const int tool = m.value(QStringLiteral("tool"), -1).toInt();
        const QString name = m.value(QStringLiteral("name")).toString().trimmed();
        if (tool < 0 || tool > static_cast<int>(Tool::OutlineFill) || name.isEmpty()) {
            if (lost) *lost = true;
            continue;
        }
        ToolPreset p{name, static_cast<Tool>(tool), m.value(QStringLiteral("options")).toMap(), std::nullopt};
        p.sourceOptions = m.value(QStringLiteral("sourceOptions")).toByteArray();
        if (const QColor c(m.value(QStringLiteral("color")).toString()); c.isValid()) p.color = c;
        presets.push_back(std::move(p));
    }
    return presets;
}

} // namespace

// Les 21 outils de départ de PhotoCraft (presets/tools.rs). Un réglage absent reste celui
// de l'outil actif. En particulier, le recadrage ne fixe ni rapport ni dimensions.
std::vector<ToolPreset> ToolPresetLibrary::defaults()
{
    using enum Tool;
    const auto brush = [](int size) { return QVariantMap{{"size", size}, {"hardness", 1.0}}; };
    const int path = static_cast<int>(ToolState::ShapeMode::Path);
    return {
        {tr("Correcteur 30 px"), Healing, {{"brush", brush(30)}}, {}},
        {tr("Sélection carrée"), RectMarquee, {{"style", int(RectStyle::FixedRatio)}, {"ratioW", 1.0}, {"ratioH", 1.0}}, {}},
        {tr("Sélection 1920 x 1080 px"), RectMarquee, {{"style", int(RectStyle::FixedSize)}, {"sizeW", 1920}, {"sizeH", 1080}, {"unitW", 0}, {"unitH", 0}}, {}},
        {tr("Lasso magnétique avec contour progressif de 2 px"), MagneticLasso, {{"feather", 2}}, {}},
        {tr("Recadrage en conservant les pixels"), Crop, {{"cropDelete", false}}, {}},
        {tr("Remplir la couleur exacte"), PaintBucket, {{"tolerance", 0}, {"antialias", false}}, {}},
        {tr("Remplir tous les pixels similaires"), PaintBucket, {{"contiguous", false}}, {}},
        {tr("Plume en mode Forme"), Pen, {{"penShape", true}}, {}},
        {tr("Corps de texte 12 pt"), Type, {{"textSize", 12}}, {}},
        {tr("Titre 36 pt"), Type, {{"textSize", 36}}, {}},
        {tr("Texte vertical 24 pt"), VerticalType, {{"textSize", 24}}, {}},
        {tr("Rectangle arrondi 16 px"), Rectangle, {{"radius", 16}}, {}},
        {tr("Tracé de travail elliptique"), EllipseShape, {{"shapeMode", path}}, {}},
        {tr("Hexagone"), Polygon, {{"sides", 6}}, {}},
        {tr("Octogone"), Polygon, {{"sides", 8}}, {}},
        {tr("Flèche 3 px"), Line, {{"weight", 3}, {"arrowEnd", true}}, {}},
        {tr("Trait 8 px"), Line, {{"weight", 8}}, {}},
        {tr("Tracé de travail de forme personnalisée"), CustomShape, {{"shapeMode", path}}, {}},
        {tr("Dégradé radial"), Gradient, {{"gradientType", static_cast<int>(img::GradientType::Radial)}}, {}},
        {tr("Dégradé réfléchi"), Gradient, {{"gradientType", static_cast<int>(img::GradientType::Reflected)}}, {}},
        {tr("Gomme d'arrière-plan, une fois, 40 px"), BackgroundEraser,
         {{"brush", brush(40)}, {"sampling", static_cast<int>(img::ReplaceSampling::Once)}}, {}},
    };
}

void ToolPresetLibrary::reload()
{
    const QSettings settings;
    sorted_ = settings.value(QStringLiteral("toolPresets/sortByTool"), false).toBool();
    // Une liste enregistrée vide est le choix de l'utilisateur. Seule l'absence de liste donne le jeu de départ.
    bool lost = false;
    presets_ = settings.contains(QStringLiteral("toolPresets/list")) ? readToolPresets(settings, &lost) : defaults();
    if (lost) presetguard::keep(QStringLiteral("toolPresets/list"), QCoreApplication::translate("PresetGuard", "Outils prédéfinis"));
    for (ToolPreset& p : presets_) p.id = ++lastId_;
    sort();
    emit changed();
}

const ToolPreset* ToolPresetLibrary::find(quint64 id) const
{
    const auto at = std::ranges::find(presets_, id, &ToolPreset::id);
    return id && at != presets_.end() ? &*at : nullptr;
}

int ToolPresetLibrary::migrateFrom(QSettings& other)
{
    // Chacun d'ici tient lieu d'un seul de l'autre liste, de même nom et de même outil : d'abord aux mêmes options, puis
    // aux autres. Le reste s'ajoute, même deux du même nom (PhotoCraft #28405)
    std::vector<ToolPreset> next = readToolPresets(other);
    std::vector<bool> taken(presets_.size()), held(next.size());
    for (const bool sameOptions : {true, false})
        for (size_t i = 0; i < next.size(); ++i)
            for (size_t k = 0; !held[i] && k < taken.size(); ++k) {
                const ToolPreset& e = presets_[k];
                if (taken[k] || e.name != next[i].name || e.tool != next[i].tool || (sameOptions && e.options != next[i].options)) continue;
                taken[k] = held[i] = true;
            }
    int added = 0;
    for (size_t i = 0; i < next.size() && presets_.size() < MaxPresets; ++i) {
        if (held[i]) continue;
        next[i].id = ++lastId_;
        presets_.push_back(std::move(next[i]));
        ++added;
    }
    if (added) {
        sort();
        save();
        emit changed();
    }
    return added;
}

void ToolPresetLibrary::save() const
{
    QVariantList out;
    for (const ToolPreset& p : presets_) {
        QVariantMap m{{QStringLiteral("name"), p.name}, {QStringLiteral("tool"), static_cast<int>(p.tool)}, {QStringLiteral("options"), p.options}};
        if (p.color) m.insert(QStringLiteral("color"), p.color->name(QColor::HexArgb));
        if (!p.sourceOptions.isEmpty()) m.insert(QStringLiteral("sourceOptions"), p.sourceOptions);
        out << m;
    }
    if (presetguard::mayWrite(QStringLiteral("toolPresets/list"))) QSettings().setValue(QStringLiteral("toolPresets/list"), out);
    QSettings().setValue(QStringLiteral("toolPresets/sortByTool"), sorted_);
}

void ToolPresetLibrary::add(ToolPreset preset)
{
    if (presets_.size() >= MaxPresets) return;
    preset.id = ++lastId_;
    presets_.push_back(std::move(preset));
    sort();
    save();
    emit changed();
}

void ToolPresetLibrary::remove(int index)
{
    if (index < 0 || index >= static_cast<int>(presets_.size())) return;
    presets_.erase(presets_.begin() + index);
    save();
    emit changed();
}

void ToolPresetLibrary::rename(int index, const QString& name)
{
    if (index < 0 || index >= static_cast<int>(presets_.size()) || name.trimmed().isEmpty()) return;
    const auto at = presets_.begin() + index;
    const bool renamed = at->name != name.trimmed();
    at->name = name.trimmed();
    if (sorted_) {
        sort();
    } else if (renamed) {
        // Sans tri, lui seul change de place, parmi ses voisins du même outil (PhotoCraft #26038)
        const auto other = [&](const ToolPreset& p) { return p.tool != at->tool; };
        const auto first = std::find_if(std::make_reverse_iterator(at), presets_.rend(), other).base();
        const auto last = std::find_if(at, presets_.end(), other);
        const auto key = [](const ToolPreset& p) { return std::pair(p.name.toLower(), p.name); };
        // Avant le premier voisin plus grand que lui
        auto to = first;
        while (to != last && (to == at || key(*to) <= key(*at))) ++to;
        if (to > at) std::rotate(at, at + 1, to);
        else std::rotate(to, at, at + 1);
    }
    save();
    emit changed();
}

bool ToolPresetLibrary::canConvert(int index) const
{
    return index >= 0 && index < static_cast<int>(presets_.size()) && convertible(presets_[static_cast<size_t>(index)].tool);
}

static QString nextBrushName(const QString& base, const std::vector<img::BrushPreset>& made)
{
    const auto taken = [&](const QString& name) {
        return BrushLibrary::instance().indexOf(name.toStdString()) >= 0 ||
               std::any_of(made.begin(), made.end(), [&](const img::BrushPreset& p) { return QString::fromStdString(p.name).compare(name, Qt::CaseInsensitive) == 0; });
    };
    QString name = base;
    for (int n = 2; taken(name); ++n) name = QStringLiteral("%1 %2").arg(base, QString::number(n));
    return name;
}

int ToolPresetLibrary::convertToBrushes(const img::BrushSettings& base, std::optional<int> index, bool remove)
{
    if (index && !canConvert(*index)) return 0;
    std::vector<img::BrushPreset> made;
    for (size_t i = 0; i < presets_.size(); ++i) {
        const auto& p = presets_[i];
        if ((index && *index != static_cast<int>(i)) || !convertible(p.tool)) continue;
        auto& next = made.emplace_back();
        // Une forme a toujours un nom : celui de l'outil, numéroté s'il est pris
        next.name = (p.name.isEmpty() ? nextBrushName(toolName(p.tool), made) : p.name).toStdString();
        next.brush = base;
        applyPresetBrush(p.options, next.brush);
        const auto brush = p.options.value(QStringLiteral("brush")).toMap();
        next.capturesSize = brush.contains(QStringLiteral("size"));
        for (const char* key : {"mode", "opacity", "flow", "pressureSize", "pressureOpacity"})
            if (brush.contains(QLatin1String(key))) next.capturesToolSettings = true;
        if (p.color) next.foreground = toRgba8(*p.color);
    }
    const int count = static_cast<int>(made.size());
    if (!count) return 0;
    BrushLibrary::instance().addConverted(std::move(made), index ? QString() : tr("Outils prédéfinis convertis"));
    if (!index && remove) {
        std::erase_if(presets_, [](const ToolPreset& p) { return convertible(p.tool); });
        save();
        emit changed();
    }
    return count;
}

QString ToolPresetLibrary::nextName(const ToolState& tools, Tool tool) const
{
    QString base = toolName(tool), size;
    if (hasBrush(tool) && tool != Tool::PatternStamp && tool != Tool::Remove && tool != Tool::AdjustmentBrush) {
        const img::BrushSettings& b = brushOf(const_cast<ToolState&>(tools), tool); // brushOf ne fait que lire
        QString tip;
        if (b.tip) { // une pointe échantillonnée porte le nom de sa forme, sans la taille
            const auto it = tools.brushPresets.find(tool);
            tip = it == tools.brushPresets.end() || it->second.empty() ? tr("Forme échantillonnée") : QString::fromStdString(it->second);
        } else {
            const bool hard = b.hardness >= 0.5f, round = b.roundness >= 1;
            tip = round ? hard ? tr("Rond dur") : tr("Rond flou") : hard ? tr("Elliptique dur") : tr("Elliptique flou");
            size = QLatin1Char(' ') + QString::number(b.size);
        }
        base += QLatin1Char(' ') + tip;
    }
    for (int n = 1;; ++n) {
        const QString suffix = size + QLatin1Char(' ') + QString::number(n);
        const QString name = base.left(255 - suffix.size()).trimmed() + suffix; // la taille et le numéro restent lisibles
        if (std::none_of(presets_.begin(), presets_.end(), [&](const ToolPreset& p) { return !p.name.compare(name, Qt::CaseInsensitive); })) return name;
    }
}

// ------------------------------------------------------------------ liste

namespace {

const QSize kPickerLeast(267, 169); // sa taille de départ aussi (PhotoCraft #19786)

// Le coin du sélecteur : le glisser change sa taille, gardée pour tous les outils, sans sortir de l'écran (PhotoCraft 5380983500,
// 7b8e063176). QSizeGrip ne convient pas : c'est le menu qui suit la taille de son contenu
class Grip : public QWidget {
public:
    explicit Grip(ToolPresetList* list) : QWidget(list), list_(list)
    {
        setObjectName(QStringLiteral("toolPresetGrip"));
        setFixedSize(14, 14);
        setCursor(Qt::SizeFDiagCursor);
    }

protected:
    void mousePressEvent(QMouseEvent* e) override { from_ = e->globalPosition().toPoint(), size_ = list_->size(); }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        const QPoint d = e->globalPosition().toPoint() - from_;
        const QPoint corner = list_->mapToGlobal(QPoint(0, 0));
        const QRect screen = list_->screen()->availableGeometry();
        const QSize room(screen.right() - corner.x(), screen.bottom() - corner.y());
        list_->setFixedSize((size_ + QSize(d.x(), d.y())).boundedTo(room).expandedTo(kPickerLeast));
        emit list_->resized();
    }
    void mouseReleaseEvent(QMouseEvent*) override { QSettings().setValue(QStringLiteral("toolPresets/pickerSize"), list_->size()); }
    void paintEvent(QPaintEvent*) override { paintResizeCorner(this); }

private:
    ToolPresetList* list_;
    QPoint from_;
    QSize size_;
};

} // namespace

namespace {
// Assez large pour deux colonnes, la liste du panneau range ses lignes, de largeur fixe, en colonnes de sa hauteur ; plus
// étroite, une seule colonne prend toute la largeur (PhotoCraft #19844)
class PresetRows final : public QListWidget {
public:
    int view = 1; // 0 : texte seulement ; 1 : petite liste ; 2 : grande liste
    bool columns = false;

    void arrange()
    {
        static constexpr int cells[] = {175, 191, 245}, gaps[] = {1, 1, 2};
        const int cell = cells[view] + gaps[view], height = std::max(1, sizeHintForRow(0));
        const bool wide = columns && count() && contentsRect().width() >= 2 * cell - gaps[view];
        const QSize grid = wide ? QSize(cell, height) : QSize();
        if (isWrapping() == wide && gridSize() == grid) return;
        setWrapping(wide);
        setResizeMode(wide ? Adjust : Fixed);
        setGridSize(grid);
    }

protected:
    void resizeEvent(QResizeEvent* event) override
    {
        QListWidget::resizeEvent(event);
        arrange();
    }
    QModelIndex moveCursor(CursorAction action, Qt::KeyboardModifiers mods) override
    {
        if (!isWrapping() || (action != MoveUp && action != MoveDown) || currentRow() < 0) return QListWidget::moveCursor(action, mods);
        return model()->index(std::clamp(currentRow() + (action == MoveDown ? 1 : -1), 0, count() - 1), 0); // d'une colonne à la suivante
    }
};
} // namespace

ToolPresetList::ToolPresetList(ToolState* tools, bool compact, QWidget* parent)
    : QWidget(parent), tools_(tools), viewKey_(compact ? QStringLiteral("toolPresets/pickerView") : QStringLiteral("toolPresets/view"))
{
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(compact ? 6 : 4, compact ? 6 : 4, compact ? 6 : 4, compact ? 6 : 4);
    v->setSpacing(4);
    auto* rows = new PresetRows;
    rows->columns = !compact;
    list_ = rows;
    list_->setObjectName(QStringLiteral("toolPresetList"));
    // Renommer, comme Photoshop ; dans le sélecteur, le double-clic choisit et ferme
    list_->setEditTriggers(compact ? QAbstractItemView::NoEditTriggers : QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    currentOnly_ = new QCheckBox(tr("Outil actif seulement"));
    currentOnly_->setObjectName(QStringLiteral("toolPresetCurrentOnly"));
    auto* create = new QToolButton;
    create->setIcon(icons::get(QStringLiteral("square-plus")));
    create->setToolTip(tr("Créer un outil prédéfini"));
    create->setObjectName(QStringLiteral("toolPresetCreate"));
    create->setAutoRaise(true);
    delete_ = new QToolButton(this); // parent ici : le mode compact ne le place dans aucune mise en page
    delete_->setIcon(icons::get(QStringLiteral("trash-2")));
    delete_->setToolTip(tr("Supprimer l'outil prédéfini"));
    delete_->setObjectName(QStringLiteral("toolPresetDelete"));
    delete_->setAutoRaise(true);
    if (compact) {
        // Sélecteur de la barre d'options : la liste, puis la case
        auto* top = new QHBoxLayout;
        top->addStretch();
        top->addWidget(create);
        // Le menu du panneau, « Convertir en forme prédéfinie » compris (PhotoCraft #16797)
        auto* gear = new QToolButton;
        gear->setObjectName(QStringLiteral("toolPresetGear"));
        gear->setIcon(icons::get(QStringLiteral("settings")));
        gear->setToolTip(tr("Options des outils prédéfinis"));
        gear->setAccessibleName(gear->toolTip());
        gear->setAutoRaise(true);
        gear->setPopupMode(QToolButton::InstantPopup);
        auto* options = new QMenu(gear);
        gear->setMenu(options);
        connect(options, &QMenu::aboutToShow, this, [this, options] {
            options->clear();
            fillMenu(*options);
        });
        connect(options, &QMenu::triggered, this, &ToolPresetList::menuUsed);
        top->addWidget(gear);
        v->addLayout(top);
        v->addWidget(list_, 1);
        auto* foot = new QHBoxLayout;
        foot->addWidget(currentOnly_, 1);
        foot->addWidget(new Grip(this), 0, Qt::AlignRight | Qt::AlignBottom);
        v->addLayout(foot);
        delete_->hide();
        setFixedSize(QSettings().value(QStringLiteral("toolPresets/pickerSize"), kPickerLeast).toSize().expandedTo(kPickerLeast));
    } else {
        // Panneau : la liste, puis la case et les boutons en bas
        v->addWidget(list_, 1);
        auto* bottom = new QHBoxLayout;
        bottom->addWidget(currentOnly_);
        bottom->addStretch();
        bottom->addWidget(create);
        bottom->addWidget(delete_);
        v->addLayout(bottom);
    }
    connect(currentOnly_, &QCheckBox::toggled, this, &ToolPresetList::refresh);
    connect(create, &QToolButton::clicked, this, &ToolPresetList::createRequested);
    connect(list_, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* now) { delete_->setEnabled(now); });
    connect(delete_, &QToolButton::clicked, this, [this] {
        if (QListWidgetItem* item = list_->currentItem()) ToolPresetLibrary::instance().remove(item->data(Qt::UserRole).toInt());
    });
    if (compact) {
        list_->viewport()->installEventFilter(this);
        list_->installEventFilter(this);
        connect(list_, &QListWidget::itemDoubleClicked, this, &ToolPresetList::closeRequested); // le premier clic l'a appliqué (PhotoCraft #16796)
        list_->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(list_, &QListWidget::customContextMenuRequested, this, &ToolPresetList::rowMenu);
    }
    connect(list_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) { emit chosen(item->data(Qt::UserRole).toInt()); });
    connect(list_, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        const int index = item->data(Qt::UserRole).toInt();
        const auto& presets = ToolPresetLibrary::instance().presets();
        if (index < 0 || index >= static_cast<int>(presets.size()) || presets[static_cast<size_t>(index)].name == item->text()) return;
        if (!tools_->toolPreset.isEmpty() && tools_->toolPresetId == presets[static_cast<size_t>(index)].id) tools_->toolPreset = item->text();
        ToolPresetLibrary::instance().rename(index, item->text());
    });
    if (!compact) {
        list_->setFocusPolicy(Qt::TabFocus); // après un clic, les touches restent au canevas (PhotoCraft #31171)
        list_->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(list_, &QListWidget::customContextMenuRequested, this, [this](QPoint p) {
            // Sur une ligne, le clic droit la choisit comme un clic (PhotoCraft #31474)
            const QListWidgetItem* row = list_->itemAt(p);
            const QPersistentModelIndex kept = row ? list_->indexFromItem(row) : QModelIndex();
            if (row) emit chosen(row->data(Qt::UserRole).toInt());
            if (kept.isValid()) list_->setCurrentRow(kept.row());
            QMenu menu(this);
            fillMenu(menu);
            menu.exec(list_->viewport()->mapToGlobal(p));
        });
    }
    connect(&ToolPresetLibrary::instance(), &ToolPresetLibrary::changed, this, &ToolPresetList::refresh);
    refresh();
}

void ToolPresetList::askConvertAll()
{
    // PhotoCraft garde pour la séance la dernière réponse validée, commune au panneau et au sélecteur.
    static bool removeAfter = false;
    QDialog box(this);
    box.setObjectName(QStringLiteral("convertToolPresets"));
    box.setWindowTitle(tr("Convertir les outils prédéfinis"));
    auto* layout = new QVBoxLayout(&box);
    auto* question = new QLabel(tr("Créer des formes prédéfinies à partir de tous les outils prédéfinis compatibles ?"));
    question->setWordWrap(true);
    layout->addWidget(question);
    auto* detail = new QLabel(tr("Les formes sont réunies dans un nouveau groupe du panneau Formes, avec un aperçu du trait."));
    detail->setWordWrap(true);
    layout->addWidget(detail);
    const QString site = QStringLiteral("https://antidote1911.github.io/imagine/") + (i18n::english() ? QString() : QStringLiteral("fr/"));
    auto* help = new QLabel(QStringLiteral("<a href=\"%1features.html\">%2</a>").arg(site, tr("Documentation d'Imagine").toHtmlEscaped()));
    help->setOpenExternalLinks(true);
    layout->addWidget(help);
    auto* remove = new QCheckBox(tr("Supprimer les outils prédéfinis après conversion"));
    remove->setChecked(removeAfter);
    layout->addWidget(remove);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, &box, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &box, &QDialog::reject);
    layout->addWidget(buttons);
    if (box.exec() != QDialog::Accepted) return;
    removeAfter = remove->isChecked();
    if (!ToolPresetLibrary::instance().convertToBrushes(tools_->activeBrush(), std::nullopt, removeAfter))
        QMessageBox::information(this, tr("Convertir les outils prédéfinis"), tr("Aucun outil prédéfini ne peut être converti en forme prédéfinie."));
}

// Charger, Remplacer et Enregistrer s'ouvrent dans le dossier des jeux, créé au besoin (PhotoCraft #28404)
static QString dialogFolder()
{
    const QString folder = ToolPresetLibrary::setsFolder();
    return QDir().mkpath(folder) ? folder : QString();
}

bool ToolPresetList::askSaveSet()
{
    QFileDialog file(this, tr("Enregistrer les outils prédéfinis"), dialogFolder(),
                     tr("Jeux d'outils prédéfinis (*.pcpresets)"));
    file.setAcceptMode(QFileDialog::AcceptSave);
    file.setDefaultSuffix(QStringLiteral("pcpresets"));
    file.selectFile(tr("Outils prédéfinis sans titre") + QStringLiteral(".pcpresets"));
    if (file.exec() != QDialog::Accepted || file.selectedFiles().isEmpty()) return false;
    const auto path = file.selectedFiles().first();
    QString error;
    if (!ToolPresetLibrary::instance().saveSet(path, error)) {
        QMessageBox::warning(this, tr("Enregistrer les outils prédéfinis"), error);
        return false;
    }
    return true;
}

bool ToolPresetList::confirmReplacement()
{
    if (ToolPresetLibrary::instance().presets().empty()) return true;
    const auto choice = QMessageBox::question(this, tr("Outils prédéfinis"),
        tr("Enregistrer les outils prédéfinis actuels avant de les remplacer ?"),
        QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::Yes);
    return choice == QMessageBox::No || (choice == QMessageBox::Yes && askSaveSet());
}

// Un jeu refusé : l'alerte le nomme, puis dit pourquoi (PhotoCraft #28406)
void ToolPresetList::refuse(const QString& title, const QString& path, bool saved, const QString& error)
{
    const QString text = saved && !QFileInfo::exists(path)
        ? tr("Le jeu « %1 » n'a pas pu être chargé : son fichier est introuvable.").arg(QFileInfo(path).completeBaseName())
        : tr("« %1 » n'a pas pu être chargé.").arg(QFileInfo(path).fileName()) + QLatin1Char('\n') + error;
    QMessageBox box(QMessageBox::Warning, title, text, QMessageBox::Ok, this);
    box.setTextFormat(Qt::PlainText);
    box.exec();
}

// Le jeu est chargé, sauf ces outils prédéfinis (dix noms au plus)
void ToolPresetList::tellSkipped(const QString& title, const QStringList& names)
{
    if (names.isEmpty()) return;
    QStringList shown = names.mid(0, 10);
    if (names.size() > shown.size()) shown << QStringLiteral("…");
    QMessageBox box(QMessageBox::Warning, title,
                    tr("Outils prédéfinis laissés de côté, car Imagine ne connaît pas leur outil :") + QLatin1Char('\n') + shown.join(QLatin1Char('\n')), QMessageBox::Ok, this);
    box.setTextFormat(Qt::PlainText);
    box.exec();
}

void ToolPresetList::askLoadSet(bool replace)
{
    if (replace && !confirmReplacement()) return;
    const auto title = replace ? tr("Remplacer les outils prédéfinis") : tr("Charger des outils prédéfinis");
    const auto path = QFileDialog::getOpenFileName(this, title, dialogFolder(),
                                                   tr("Jeux d'outils prédéfinis (*.pcpresets)"));
    if (path.isEmpty()) return;
    using Mode = ToolPresetLibrary::Mode;
    QString error;
    QStringList skipped;
    const QString chosenName = tools_->toolPreset;
    if (!ToolPresetLibrary::instance().loadSet(path, replace ? Mode::Replace : Mode::Append, error, &skipped)) {
        refuse(title, path, false, error);
        return;
    }
    if (replace) chooseAgain(chosenName);
    tellSkipped(title, skipped);
}

// Le jeu qui remplace les outils prédéfinis en porte un du nom de celui qui était choisi : il le reste (PhotoCraft #32217)
void ToolPresetList::chooseAgain(const QString& name)
{
    if (name.isEmpty() || !tools_->toolPreset.isEmpty()) return;
    for (const ToolPreset& p : ToolPresetLibrary::instance().presets())
        if (p.name == name) {
            tools_->toolPreset = name;
            tools_->toolPresetId = p.id;
            return mark();
        }
}

void ToolPresetList::askResetSet(ToolPresetLibrary::Set set, const QString& path)
{
    const QString title = tr("Outils prédéfinis");
    const auto name = path.isEmpty() ? ToolPresetLibrary::setName(set) : QFileInfo(path).completeBaseName();
    QMessageBox box(QMessageBox::Question, title, name.isEmpty()
        ? tr("Remplacer les outils prédéfinis actuels par ceux d'origine ?")
        : tr("Remplacer les outils prédéfinis actuels par le jeu « %1 » ?").arg(name),
        QMessageBox::Ok | QMessageBox::Cancel, this);
    box.setTextFormat(Qt::PlainText);
    box.setInformativeText(tr("Ajouter place le jeu à la suite des outils prédéfinis actuels."));
    auto* append = box.addButton(tr("Ajouter"), QMessageBox::ActionRole);
    box.exec();
    using Mode = ToolPresetLibrary::Mode;
    Mode mode = Mode::Append;
    if (box.clickedButton() != append) {
        if (box.clickedButton() != box.button(QMessageBox::Ok) || !confirmReplacement()) return;
        mode = Mode::Replace;
    }
    auto& lib = ToolPresetLibrary::instance();
    QString error;
    QStringList skipped;
    const QString chosenName = tools_->toolPreset;
    const bool ok = path.isEmpty() ? lib.resetSet(mode, error, set) : lib.loadSet(path, mode, error, &skipped);
    if (ok && mode == Mode::Replace) chooseAgain(chosenName);
    if (ok) return tellSkipped(title, skipped);
    if (path.isEmpty()) QMessageBox::warning(this, title, error);
    else refuse(title, path, true, error);
}

void ToolPresetList::fillMenu(QMenu& menu)
{
    QAction* create = menu.addAction(tr("Créer un outil prédéfini…"));
    create->setObjectName(QStringLiteral("createToolPreset"));
    connect(create, &QAction::triggered, this, &ToolPresetList::createRequested);
    menu.addSeparator();
    QAction* remove = menu.addAction(tr("Supprimer l'outil prédéfini"));
    remove->setObjectName(QStringLiteral("deleteToolPreset"));
    remove->setEnabled(list_->currentItem());
    connect(remove, &QAction::triggered, delete_, &QToolButton::click);
    QAction* rename = menu.addAction(tr("Renommer l'outil prédéfini…"));
    rename->setObjectName(QStringLiteral("renameToolPreset"));
    rename->setEnabled(list_->currentItem());
    connect(rename, &QAction::triggered, this, [this] {
        const QListWidgetItem* item = list_->currentItem();
        if (!item) return;
        const int index = item->data(Qt::UserRole).toInt();
        bool ok = false;
        const QString name = QInputDialog::getText(this, tr("Nom de l'outil prédéfini"), tr("Nom :"), QLineEdit::Normal, item->text(), &ok).trimmed();
        if (!ok || name.isEmpty() || name == item->text()) return;
        if (!tools_->toolPreset.isEmpty() && tools_->toolPresetId == ToolPresetLibrary::instance().presets()[static_cast<size_t>(index)].id) tools_->toolPreset = name;
        ToolPresetLibrary::instance().rename(index, name);
    });
    menu.addSeparator();
    auto* reset = menu.addAction(tr("Réinitialiser les outils prédéfinis…"));
    reset->setObjectName(QStringLiteral("resetToolPresets"));
    using Set = ToolPresetLibrary::Set;
    connect(reset, &QAction::triggered, this, [this] { askResetSet(Set::Defaults); });
    connect(menu.addAction(tr("Charger des outils prédéfinis…")), &QAction::triggered, this, [this] { askLoadSet(false); });
    auto* save = menu.addAction(tr("Enregistrer les outils prédéfinis…"));
    save->setEnabled(!ToolPresetLibrary::instance().presets().empty());
    connect(save, &QAction::triggered, this, &ToolPresetList::askSaveSet);
    connect(menu.addAction(tr("Remplacer les outils prédéfinis…")), &QAction::triggered, this, [this] { askLoadSet(true); });
    menu.addSeparator();
    const int index = list_->currentItem() ? list_->currentItem()->data(Qt::UserRole).toInt() : -1;
    auto* convert = menu.addAction(tr("Convertir en forme prédéfinie"));
    convert->setObjectName(QStringLiteral("convertToolPreset"));
    convert->setEnabled(ToolPresetLibrary::instance().canConvert(index));
    connect(convert, &QAction::triggered, this, [this, index] {
        ToolPresetLibrary::instance().convertToBrushes(tools_->activeBrush(), index);
    });
    auto* convertAll = menu.addAction(tr("Tout convertir en formes prédéfinies…"));
    convertAll->setObjectName(QStringLiteral("convertAllToolPresets"));
    connect(convertAll, &QAction::triggered, this, &ToolPresetList::askConvertAll);
    menu.addSeparator();
    QAction* sort = menu.addAction(tr("Trier par outil"));
    sort->setCheckable(true);
    sort->setChecked(ToolPresetLibrary::instance().sortByTool());
    connect(sort, &QAction::toggled, this, [](bool on) { ToolPresetLibrary::instance().setSortByTool(on); });
    QAction* all = menu.addAction(tr("Afficher tous les outils prédéfinis"));
    QAction* current = menu.addAction(tr("Afficher les outils prédéfinis de l'outil actif"));
    for (QAction* a : {all, current}) a->setCheckable(true);
    (currentOnly_->isChecked() ? current : all)->setChecked(true);
    connect(all, &QAction::triggered, this, [this] { currentOnly_->setChecked(false); });
    connect(current, &QAction::triggered, this, [this] { currentOnly_->setChecked(true); });
    menu.addSeparator();
    const int view = static_cast<PresetRows*>(list_)->view;
    const QString views[] = {tr("Texte seulement"), tr("Petite liste"), tr("Grande liste")};
    for (int i = 0; i < 3; ++i) {
        QAction* a = menu.addAction(views[i]);
        a->setObjectName(QStringLiteral("toolPresetView%1").arg(i));
        a->setCheckable(true);
        a->setChecked(i == view);
        connect(a, &QAction::triggered, this, [this, i] {
            QSettings().setValue(viewKey_, i);
            refresh();
        });
    }
    menu.addSeparator();
    connect(menu.addAction(tr("Réinitialiser l'outil")), &QAction::triggered, this, [this] { emit resetRequested(false); });
    connect(menu.addAction(tr("Réinitialiser tous les outils")), &QAction::triggered, this, [this] { emit resetRequested(true); });
    menu.addSeparator();
    auto* manager = menu.addAction(tr("Gestionnaire des paramètres prédéfinis…")); // ouvert sur les outils (PhotoCraft #26023)
    manager->setObjectName(QStringLiteral("toolPresetManager"));
    connect(manager, &QAction::triggered, this, &ToolPresetList::managerRequested);
    menu.addSeparator();
    for (const auto set : {Set::PrintSize, Set::TypeSize}) {
        auto* entry = menu.addAction(ToolPresetLibrary::setName(set));
        entry->setObjectName(set == Set::PrintSize ? QStringLiteral("printSizeSet") : QStringLiteral("typeSizeSet"));
        connect(entry, &QAction::triggered, this, [this, set] { askResetSet(set); });
    }
    const auto paths = ToolPresetLibrary::savedSets();
    if (!paths.isEmpty()) menu.addSeparator();
    for (const QString& path : paths) {
        auto* entry = menu.addAction(QFileInfo(path).completeBaseName().replace('&', QStringLiteral("&&")));
        entry->setData(path);
        entry->setToolTip(path);
        connect(entry, &QAction::triggered, this, [this, path] { askResetSet(Set::Defaults, path); });
    }
}

void ToolPresetList::refresh()
{
    const QSignalBlocker block(list_);
    list_->clear();
    auto* rows = static_cast<PresetRows*>(list_);
    rows->view = std::clamp(QSettings().value(viewKey_, 1).toInt(), 0, 2);
    list_->setIconSize(rows->view == 2 ? QSize(32, 32) : QSize(20, 20));
    const auto& presets = ToolPresetLibrary::instance().presets();
    for (size_t i = 0; i < presets.size(); ++i) {
        const ToolPreset& p = presets[i];
        if (currentOnly_->isChecked() && p.tool != tools_->tool) continue;
        auto* item = new QListWidgetItem(rows->view ? icons::get(QLatin1String(toolInfo(p.tool).icon)) : QIcon(), p.name, list_);
        item->setData(Qt::UserRole, static_cast<int>(i));
        item->setToolTip(p.name); // en entier, même coupé (PhotoCraft #19788)
        item->setFlags(item->flags() | Qt::ItemIsEditable);
    }
    rows->arrange();
    // L'outil prédéfini choisi a quitté la bibliothèque : plus rien n'est choisi (PhotoCraft #32217)
    if (!tools_->toolPreset.isEmpty() && !ToolPresetLibrary::instance().find(tools_->toolPresetId)) tools_->toolPreset.clear();
    marked_ = 0;
    mark();
    delete_->setEnabled(list_->currentItem());
}

// Les touches du sélecteur (PhotoCraft #19790) : Haut et Bas choisissent et appliquent le voisin, sans boucler ; Entrée et Echap
// ferment ; une lettre ferme et prend son outil ; Espace, les chiffres, Début, Fin et les pages ne font rien. Tab passe aux boutons
bool ToolPresetList::pickerKey(QKeyEvent* event)
{
    const auto mods = event->modifiers() & ~Qt::KeypadModifier;
    const int key = event->key();
    if (key == Qt::Key_Tab || key == Qt::Key_Backtab || (mods & ~Qt::ShiftModifier)) return false;
    if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Escape) {
        emit closeRequested();
    } else if ((key == Qt::Key_Up || key == Qt::Key_Down) && list_->count() > 0) {
        const int now = list_->currentItem() ? list_->currentRow() : -1, to = now < 0 ? 0 : std::clamp(now + (key == Qt::Key_Down ? 1 : -1), 0, list_->count() - 1);
        if (to == now) return true;
        list_->setCurrentRow(to);
        if (now >= 0 || key == Qt::Key_Down) emit chosen(list_->item(to)->data(Qt::UserRole).toInt()); // Haut, sans ligne choisie, surligne seulement
    } else if (key >= Qt::Key_A && key <= Qt::Key_Z) {
        emit closeRequested();
        emit toolLetter(static_cast<char>('A' + key - Qt::Key_A), mods & Qt::ShiftModifier);
    }
    return true;
}

// Clic droit sur une ligne du sélecteur : elle s'applique, puis son menu s'ouvre sans fermer le sélecteur ; dessous, rien
// (PhotoCraft #19787)
void ToolPresetList::rowMenu(QPoint at)
{
    const QListWidgetItem* row = list_->itemAt(at);
    if (!row) return;
    const QPersistentModelIndex kept = list_->indexFromItem(row);
    emit chosen(row->data(Qt::UserRole).toInt());
    if (!kept.isValid()) return;
    list_->setCurrentRow(kept.row());
    auto* menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("toolPresetRowMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    fillMenu(*menu);
    for (QAction* a : menu->actions()) menu->removeAction(a);
    for (const char* name : {"createToolPreset", "renameToolPreset", "deleteToolPreset", "convertToolPreset"})
        if (auto* a = menu->findChild<QAction*>(QLatin1String(name))) menu->addAction(a);
    menu->popup(list_->viewport()->mapToGlobal(at));
}

// Dans le sélecteur, un clic sous les lignes retire le surlignage sans rien appliquer, et la liste reste ouverte (PhotoCraft #19788)
bool ToolPresetList::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == list_) return (event->type() == QEvent::KeyPress && pickerKey(static_cast<QKeyEvent*>(event))) || QWidget::eventFilter(watched, event);
    if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonRelease) {
        const auto* e = static_cast<QMouseEvent*>(event);
        const QPoint at = e->position().toPoint();
        if (e->button() == Qt::LeftButton && !list_->itemAt(at)) {
            if (event->type() == QEvent::MouseButtonPress) emptyPress_ = at;
            else if (emptyPress_ && (at - *emptyPress_).manhattanLength() <= 6) {
                tools_->toolPreset.clear();
                mark();
                list_->setCurrentItem(nullptr);
            }
        }
        if (event->type() == QEvent::MouseButtonRelease || list_->itemAt(at)) emptyPress_.reset();
    }
    return QWidget::eventFilter(watched, event);
}

void ToolPresetList::mark()
{
    // Par son numéro, pas par son nom : deux outils prédéfinis peuvent porter le même (PhotoCraft #28405)
    const quint64 id = tools_->toolPreset.isEmpty() ? 0 : tools_->toolPresetId;
    if (marked_ == id) return;
    marked_ = id;
    const auto& presets = ToolPresetLibrary::instance().presets();
    for (int i = 0; id && i < list_->count(); ++i)
        if (presets[static_cast<size_t>(list_->item(i)->data(Qt::UserRole).toInt())].id == id) return list_->setCurrentRow(i);
    list_->setCurrentItem(nullptr);
}

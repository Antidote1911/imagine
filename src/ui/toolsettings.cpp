#include "toolsettings.h"

#include "toolcolor.h"
#include "toolstate.h"
#include "patternpicker.h"
#include "core/filllayer.h"

#include <QByteArray>
#include <QSettings>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <type_traits>

namespace {

QVariantMap dynamicToMap(const img::BrushDynamic& d)
{
    QVariantMap m{{QStringLiteral("jitter"), d.jitter},
                  {QStringLiteral("control"), static_cast<int>(d.control)},
                  {QStringLiteral("fadeSteps"), d.fadeSteps},
                  {QStringLiteral("minimum"), d.minimum}};
    if (!d.curve.linear()) {
        QVariantList points;
        for (const auto& [x, y] : d.curve.points()) points << QVariant(QVariantList{x, y});
        m.insert(QStringLiteral("curve"), points);
    }
    return m;
}

void dynamicFromMap(const QVariant& v, img::BrushDynamic& d)
{
    const QVariantMap m = v.toMap();
    if (m.isEmpty()) return;
    d.jitter = std::clamp(m.value(QStringLiteral("jitter"), d.jitter).toFloat(), 0.0f, 10.0f);
    d.control = static_cast<img::BrushControl>(std::clamp(m.value(QStringLiteral("control"), static_cast<int>(d.control)).toInt(), 0,
                                                          static_cast<int>(img::BrushControl::Direction)));
    d.fadeSteps = std::clamp(m.value(QStringLiteral("fadeSteps"), d.fadeSteps).toInt(), 1, 9999);
    d.minimum = std::clamp(m.value(QStringLiteral("minimum"), d.minimum).toFloat(), 0.0f, 1.0f);
    std::vector<std::pair<float, float>> points; // absente : la diagonale
    for (const QVariant& p : m.value(QStringLiteral("curve")).toList())
        if (const QVariantList xy = p.toList(); xy.size() == 2) points.emplace_back(xy[0].toFloat(), xy[1].toFloat());
    d.curve = img::ResponseCurve(points);
}

template<typename T> void read(const QVariantMap& m, const char* key, T& value)
{
    const auto it = m.find(QLatin1String(key));
    if (it != m.end() && it->canConvert<T>()) value = it->value<T>();
}

QString colorName(const QColor& c) { return c.name(QColor::HexArgb); }

// Les autres options des barres, une ligne chacune, pour les deux sens : f(clé, valeur) écrit ou relit ; les bornes
// servent à la relecture. PhotoCraft garde ainsi toute sa structure ToolOptions d'une session à l'autre
template<typename F> void eachOption(ToolState& t, F&& f)
{
    const auto stroke = [&](const QString& p, ToolState::ShapeStroke& s) {
        f(p + QLatin1String("StrokePaint"), s.strokePaint);
        f(p + QLatin1String("Stroke"), s.stroke);
        f(p + QLatin1String("StrokeWidth"), s.strokeWidth, 0.0, 1000.0);
        f(p + QLatin1String("StrokeAlign"), s.strokeAlign, img::StrokeAlign::Inside, img::StrokeAlign::Outside);
        f(p + QLatin1String("StrokeDash"), s.strokeDash, 0, 3);
        f(p + QLatin1String("StrokeCap"), s.strokeCap, img::LineCap::Butt, img::LineCap::Square);
        f(p + QLatin1String("StrokeJoin"), s.strokeJoin, img::LineJoin::Miter, img::LineJoin::Bevel);
        f(p + QLatin1String("CustomDashes"), s.customDashes);
        f(p + QLatin1String("DashOffset"), s.dashOffset, -1000.f, 1000.f);
    };
    const auto shape = [&](const QString& p, ToolState::ShapeSettings& s) {
        stroke(p, s);
        f(p + QLatin1String("Mode"), s.mode, ToolState::ShapeMode::Shape, ToolState::ShapeMode::Pixels);
        f(p + QLatin1String("Fill"), s.fill);
        f(p + QLatin1String("NoFill"), s.noFill);
        f(p + QLatin1String("FillPaint"), s.fillPaint);
        f(p + QLatin1String("AlignEdges"), s.alignEdges);
        for (size_t i = 0; i < s.radii.size(); ++i) f(p + QStringLiteral("Radius%1").arg(i), s.radii[i], 0.0, ToolState::kMaxRadius);
        f(p + QLatin1String("TriangleRadius"), s.triangleRadius, 0.0, ToolState::kMaxRadius);
        f(p + QLatin1String("PolygonRadius"), s.polygonRadius, 0.0, ToolState::kMaxRadius);
        f(p + QLatin1String("StrokeWidthUnit"), s.strokeWidthUnit, 0, 5);
        f(p + QLatin1String("RadiusUnit"), s.radiusUnit, 0, 5);
        f(p + QLatin1String("Sides"), s.sides, 3, 100);
        f(p + QLatin1String("StarPoints"), s.starPoints, 3, 20);
        f(p + QLatin1String("StarIndent"), s.starIndent, 0.0, 100.0);
        f(p + QLatin1String("SmoothIndents"), s.smoothIndents);
        f(p + QLatin1String("Weight"), s.weight, 0.0, 10000.0);
        f(p + QLatin1String("ArrowStart"), s.arrowStart);
        f(p + QLatin1String("ArrowEnd"), s.arrowEnd);
        f(p + QLatin1String("ArrowWidth"), s.arrowWidth, 0.0, 10000.0);
        f(p + QLatin1String("ArrowLength"), s.arrowLength, 0.0, 10000.0);
        f(p + QLatin1String("ArrowConcavity"), s.arrowConcavity, -100.0, 100.0);
        f(p + QLatin1String("Opacity"), s.opacity, 1, 100);
        f(p + QLatin1String("Antialias"), s.antialias);
    };
    const auto rect = [&](const QString& p, RectStyle& r) {
        f(p + QLatin1String("Style"), r.kind, 0, 2);
        f(p + QLatin1String("RatioW"), r.ratioW, 0.001, 1000.0);
        f(p + QLatin1String("RatioH"), r.ratioH, 0.001, 1000.0);
        f(p + QLatin1String("SizeW"), r.sizeW, 1., 300000.);
        f(p + QLatin1String("SizeH"), r.sizeH, 1., 300000.);
        f(p + QLatin1String("UnitW"), r.unitW, 0, 6);
        f(p + QLatin1String("UnitH"), r.unitH, 0, 6);
    };
#define OPTION(key, ...) f(QStringLiteral(key), __VA_ARGS__)
    const auto mode = [&](const QString& key, img::BlendMode& m) { f(key, m, img::BlendMode::Normal, img::BlendMode::Clear); };
    OPTION("eraseToHistory", t.eraseToHistory);
    // Outils de retouche, Remplacement de couleur et Gomme d'arrière-plan
    const std::pair<Tool, const char*> retouch[] = {
        {Tool::Blur, "blur"}, {Tool::Sharpen, "sharpen"}, {Tool::Smudge, "smudge"}, {Tool::Dodge, "dodge"}, {Tool::Burn, "burn"},
        {Tool::Sponge, "sponge"}, {Tool::ColorReplacement, "colorReplacement"}, {Tool::BackgroundEraser, "backgroundEraser"}};
    for (const auto& [tool, name] : retouch) {
        const QString p = QLatin1String(name);
        RetouchToolSettings& s = t.retouchSettings(tool);
        img::RetouchSettings& r = s.retouch;
        f(p, s.brush);
        f(p + QLatin1String("AllLayers"), s.allLayers);
        mode(p + QLatin1String("Mode"), r.mode);
        f(p + QLatin1String("ProtectDetail"), r.protectDetail);
        f(p + QLatin1String("FingerPainting"), r.fingerPainting);
        if (tool == Tool::Blur || tool == Tool::Sharpen || tool == Tool::Smudge) f(p + QLatin1String("Strength"), r.strength, 0.01f, 1.0f);
        f(p + QLatin1String("Range"), r.range, img::ToneRange::Shadows, img::ToneRange::Highlights);
        f(p + QLatin1String("Exposure"), r.exposure, 0.01f, 1.0f);
        f(p + QLatin1String("ProtectTones"), r.protectTones);
        f(p + QLatin1String("Saturate"), r.saturate);
        f(p + QLatin1String("Vibrance"), r.vibrance);
        f(p + QLatin1String("Sampling"), r.sampling, img::ReplaceSampling::Continuous, img::ReplaceSampling::BackgroundSwatch);
        f(p + QLatin1String("Limits"), r.limits, img::ReplaceLimits::Discontiguous, img::ReplaceLimits::FindEdges);
        f(p + QLatin1String("Tolerance"), r.tolerance, 0.0f, 1.0f);
        f(p + QLatin1String("Antialias"), r.antialias);
        f(p + QLatin1String("ProtectForeground"), r.protectForeground);
        f(p + QLatin1String("PressureTolerance"), r.pressureTolerance);
    }
    // Tampons, correcteurs, Pièce, Retirer, Yeux rouges
    OPTION("cloneIgnoreAdjustments", t.clone.ignoreAdjustments);
    OPTION("cloneOverlay", t.clone.overlay.show);
    OPTION("cloneOverlayOpacity", t.clone.overlay.opacity, 0, 100);
    OPTION("cloneOverlayClipped", t.clone.overlay.clipped);
    OPTION("cloneOverlayAutoHide", t.clone.overlay.autoHide);
    OPTION("cloneOverlayInvert", t.clone.overlay.invert);
    OPTION("cloneOverlayBlend", t.clone.overlay.blend, 0, 3);
    OPTION("patternAligned", t.patternAligned);
    OPTION("patternImpressionist", t.patternImpressionist);
    OPTION("patternScale", t.patternScale, 1, 1000);
    OPTION("patternAngle", t.patternAngle, -180, 180);
    OPTION("healReplace", t.heal.replace);
    OPTION("healAligned", t.heal.aligned);
    OPTION("healPattern", t.heal.usePattern);
    OPTION("healSample", t.heal.sample, CloneSample::Current, CloneSample::All);
    OPTION("healIgnoreAdjustments", t.heal.ignoreAdjustments);
    OPTION("spotHealing", t.spotHeal.brush);
    OPTION("spotReplace", t.spotHeal.replace);
    OPTION("spotType", t.spotHeal.type, img::SpotType::ContentAware, img::SpotType::ProximityMatch);
    OPTION("spotAllLayers", t.spotHeal.allLayers);
    OPTION("patchContentAware", t.patch.contentAware);
    OPTION("patchDestination", t.patch.destination);
    OPTION("patchTransparent", t.patch.transparent);
    OPTION("patchDiffusion", t.patch.diffusion, 1, 7);
    OPTION("patchStructure", t.patch.patchStructure, 1, 7);
    OPTION("patchColor", t.patch.patchColor, 0, 10);
    OPTION("patchAllLayers", t.patch.patchAllLayers);
    OPTION("contentMoveExtend", t.patch.extend);
    OPTION("contentMoveStructure", t.patch.structure, 1, 7);
    OPTION("contentMoveColor", t.patch.color, 0, 10);
    OPTION("contentMoveAllLayers", t.patch.moveAllLayers);
    OPTION("contentMoveTransformOnDrop", t.patch.transformOnDrop);
    OPTION("remove", t.remove.brush);
    OPTION("removeAllLayers", t.remove.allLayers);
    OPTION("removeAfterEach", t.remove.afterEach);
    OPTION("removeNewLayer", t.remove.newLayer);
    OPTION("removeSubtract", t.remove.subtract);
    OPTION("removeOverlay", t.remove.overlay);
    OPTION("removeOverlayOpacity", t.remove.overlayOpacity, 0, 100);
    OPTION("redEyePupil", t.redEye.pupil, 1, 100);
    OPTION("redEyeDarken", t.redEye.darken, 1, 100);
    // Gomme magique, Pot de peinture, Dégradé
    OPTION("magicEraserTolerance", t.magicEraser.tolerance, 0, 255);
    OPTION("magicEraserAntialias", t.magicEraser.antialias);
    OPTION("magicEraserContiguous", t.magicEraser.contiguous);
    OPTION("magicEraserAllLayers", t.magicEraser.allLayers);
    OPTION("magicEraserOpacity", t.magicEraser.opacity, 1, 100);
    OPTION("bucketPattern", t.bucket.usePattern);
    OPTION("bucketAllLayers", t.bucket.allLayers);
    OPTION("bucketOpacity", t.bucket.opacity, 1, 100);
    mode(QStringLiteral("bucketMode"), t.bucket.mode);
    OPTION("gradientType", t.gradient.type, img::GradientType::Linear, img::GradientType::Diamond);
    OPTION("gradientReverse", t.gradient.reverse);
    OPTION("gradientDither", t.gradient.dither);
    OPTION("gradientClassic", t.gradient.classic);
    OPTION("gradientTransparency", t.gradient.transparency);
    OPTION("gradientMethod", t.gradient.method, img::GradientMethod::Perceptual, img::GradientMethod::Stripes);
    OPTION("gradientOpacity", t.gradient.opacity, 1, 100);
    mode(QStringLiteral("gradientMode"), t.gradient.mode);
    // Pinceau mélangeur et Pinceau d'historique artistique
    OPTION("mixerWet", t.mixer.wet, 0.0f, 1.0f);
    OPTION("mixerLoad", t.mixer.load, 0.01f, 1.0f);
    OPTION("mixerMix", t.mixer.mix, 0.0f, 1.0f);
    OPTION("mixerFlow", t.mixer.flow, 0.01f, 1.0f);
    OPTION("mixerLoadAfter", t.mixer.loadAfterStroke);
    OPTION("mixerCleanAfter", t.mixer.cleanAfterStroke);
    OPTION("mixerSampleAll", t.mixerSampleAll);
    OPTION("mixerSolidOnly", t.mixerSolidOnly);
    OPTION("mixerCombination", t.mixerCombination, 0, 12);
    OPTION("artStyle", t.artStyle, img::ArtStyle::TightShort, img::ArtStyle::LooseCurlLong);
    OPTION("artArea", t.artArea, 0, 500);
    OPTION("artTolerance", t.artTolerance, 0, 100);
    // Sélection
    OPTION("wandAntialias", t.wand.antialias);
    OPTION("wandAllLayers", t.wand.allLayers);
    OPTION("quickSelection", t.quick.brush);
    OPTION("quickAllLayers", t.quick.allLayers);
    OPTION("quickEnhanceEdge", t.quick.enhanceEdge);
    OPTION("selectionBrush", t.selectionBrush.brush);
    OPTION("selectionBrushSubtract", t.selectionBrush.subtract);
    OPTION("selectionBrushOverlay", t.selectionBrush.overlayColor, 0, static_cast<int>(t.selectionBrush.colors.size()) - 1);
    OPTION("adjustmentBrush", t.adjustmentBrush.brush);
    OPTION("adjustmentBrushSubtract", t.adjustmentBrush.subtract);
    OPTION("adjustmentBrushOverlay", t.adjustmentBrush.overlay);
    OPTION("objectFinder", t.object.finder);
    OPTION("objectLasso", t.object.lasso);
    OPTION("objectAllLayers", t.object.allLayers);
    OPTION("objectSubtract", t.object.subtract);
    OPTION("objectHardEdge", t.object.hardEdge);
    OPTION("objectManualRefresh", t.object.manualRefresh);
    OPTION("objectOverlayColor", t.object.overlayColor, 0, static_cast<int>(ObjectSelectSettings::colors.size()) - 1);
    OPTION("objectOverlayOpacity", t.object.overlayOpacity, 0, 100);
    OPTION("objectOverlayOutline", t.object.overlayOutline, 0, 50);
    OPTION("objectOverlayShow", t.object.overlayShow, 0, 2);
    OPTION("magneticWidth", t.magnetic.width, 1, 256);
    OPTION("magneticContrast", t.magnetic.contrast, 1, 100);
    OPTION("magneticFrequency", t.magnetic.frequency, 0, 100);
    OPTION("magneticPressureWidth", t.magnetic.pressureWidth);
    for (const auto& [tool, name] : {std::pair{Tool::RectMarquee, "rectMarquee"}, std::pair{Tool::EllipseMarquee, "ellipseMarquee"}, std::pair{Tool::Lasso, "lasso"},
                                     std::pair{Tool::PolygonLasso, "polygonLasso"}, std::pair{Tool::MagneticLasso, "magneticLasso"}}) {
        const QString p = QLatin1String(name);
        SelectionToolSettings& s = t.selectionTools[tool];
        f(p + QLatin1String("Feather"), s.feather, 0.0, 1000.0);
        f(p + QLatin1String("Antialias"), s.antialias);
        rect(p, s.style);
    }
    rect(QStringLiteral("slice"), t.slice.style);
    // Déplacement, recadrage, plumes et formes
    OPTION("moveAutoSelect", t.move.autoSelect);
    OPTION("moveAutoGroup", t.move.autoGroup);
    OPTION("moveTransformControls", t.move.transformControls);
    OPTION("moveAlignToCanvas", t.move.alignToCanvas);
    OPTION("transformRelative", t.transformRelative);
    OPTION("perspectiveGrid", t.perspectiveGrid);
    OPTION("penShape", t.penShape);
    OPTION("penAutoAddDelete", t.autoAddDelete);
    OPTION("pathConstrainDragging", t.constrainPathDragging);
    OPTION("pathSelectAllLayers", t.pathAllLayers);
    OPTION("penCurveFit", t.curveFit, 0.5, 10.0);
    OPTION("penMagnetic", t.penMagnetic);
    OPTION("penMagneticWidth", t.magneticPen.width, 1, 256);
    OPTION("penMagneticContrast", t.magneticPen.contrast, 1, 100);
    OPTION("penMagneticFrequency", t.magneticPen.frequency, 0, 100);
    OPTION("penMagneticPressureWidth", t.magneticPen.pressureWidth);
    OPTION("penRubberBand", t.rubberBand);
    OPTION("pathThickness", t.pathThickness, 0.5, 8.0);
    OPTION("pathColor", t.pathColor);
    shape(QStringLiteral("shape"), t.shape);
    stroke(QStringLiteral("other"), t.otherStroke);
    OPTION("penStroke", t.penStroke);
    shape(QStringLiteral("frame"), t.frame.s);
#undef OPTION
}

struct OptionWriter {
    QSettings& s;
    void operator()(const QString& key, const img::BrushSettings& b) { s.setValue(key, brushToMap(b)); }
    void operator()(const QString& key, const QColor& c) { s.setValue(key, c.isValid() ? colorName(c) : QStringLiteral("none")); }
    void operator()(const QString& key, const std::vector<float>& lengths)
    {
        QVariantList values;
        for (float length : lengths) values.push_back(double(length));
        s.setValue(key, values);
    }
    void operator()(const QString& key, const std::shared_ptr<const img::FillContent>& paint)
    {
        // Seuls les dégradés : un motif n'est pas un réglage de l'outil
        const auto bytes = paint && paint->kind == img::FillContent::Kind::Gradient ? img::encodeFill(*paint) : std::vector<uint8_t>();
        s.setValue(key, QByteArray(reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size())));
    }
    void operator()(const QString& key, bool b) { s.setValue(key, b); }
    template<typename T> void operator()(const QString& key, T v, T, T)
    {
        if constexpr (std::is_enum_v<T>) s.setValue(key, static_cast<int>(v));
        else s.setValue(key, v);
    }
};

struct OptionReader {
    const QSettings& s;
    QVariant value(const QString& key) const { return s.value(QLatin1String("tools/") + key); }
    void operator()(const QString& key, img::BrushSettings& b) { brushFromMap(value(key).toMap(), b); }
    void operator()(const QString& key, QColor& c)
    {
        const QString name = value(key).toString();
        if (name == QLatin1String("none")) c = QColor();
        else if (const QColor read(name); read.isValid()) c = read;
    }
    void operator()(const QString& key, std::vector<float>& lengths)
    {
        const auto values = value(key).toList();
        if (values.isEmpty() || values.size() > 64) return;
        std::vector<float> pattern;
        for (const auto& entry : values) {
            bool ok = false;
            const float length = entry.toFloat(&ok);
            if (!ok || !std::isfinite(length) || length < 0 || length > 1000) return;
            pattern.push_back(length);
        }
        if (std::ranges::any_of(pattern, [](float x) { return x >= 0.1f; })) lengths = std::move(pattern);
    }
    void operator()(const QString& key, std::shared_ptr<const img::FillContent>& paint)
    {
        const QByteArray bytes = value(key).toByteArray();
        paint.reset();
        if (auto f = img::decodeFill(reinterpret_cast<const uint8_t*>(bytes.constData()), static_cast<size_t>(bytes.size())); f && f->kind == img::FillContent::Kind::Gradient)
            paint = std::make_shared<const img::FillContent>(std::move(*f));
    }
    void operator()(const QString& key, bool& b)
    {
        if (const QVariant v = value(key); v.isValid()) b = v.toBool();
    }
    template<typename T> void operator()(const QString& key, T& v, T low, T high)
    {
        const QVariant got = value(key);
        bool ok = false;
        const double d = got.toDouble(&ok);
        if (ok && std::isfinite(d)) v = static_cast<T>(std::clamp(d, static_cast<double>(low), static_cast<double>(high)));
    }
};

} // namespace

QVariantMap outlineToMap(const OutlineFillSettings& o)
{
    return {{QStringLiteral("shape"), int(o.shape)}, {QStringLiteral("style"), int(o.style)}, {QStringLiteral("width"), o.width},
            {QStringLiteral("location"), o.location}, {QStringLiteral("opacity"), o.opacity}, {QStringLiteral("feather"), o.feather},
            {QStringLiteral("mode"), int(o.mode)}, {QStringLiteral("antialias"), o.antialias}, {QStringLiteral("average"), o.average},
            {QStringLiteral("allLayers"), o.allLayers}, {QStringLiteral("newLayer"), o.newLayer}};
}

void outlineFromMap(const QVariantMap& m, OutlineFillSettings& o)
{
    const auto number = [&](const char* key, auto& v, int lo, int hi) {
        bool ok = false;
        const int n = m.value(QLatin1String(key)).toInt(&ok);
        if (ok) v = static_cast<std::decay_t<decltype(v)>>(std::clamp(n, lo, hi));
    };
    number("shape", o.shape, 0, 2);
    number("style", o.style, 0, 2);
    number("width", o.width, 1, 250);
    number("location", o.location, 0, 2);
    number("opacity", o.opacity, 1, 100);
    number("mode", o.mode, 0, int(img::BlendMode::Clear));
    const double r = m.value(QStringLiteral("feather"), o.feather).toDouble();
    if (std::isfinite(r)) o.feather = std::clamp(r, 0., 250.);
    read(m, "antialias", o.antialias);
    read(m, "average", o.average);
    read(m, "allLayers", o.allLayers);
    read(m, "newLayer", o.newLayer);
}

QByteArray packTip(const img::BrushTip& tip)
{
    const bool bytes = tip.eightBit();
    const auto n = static_cast<qsizetype>(tip.data.size());
    QByteArray raw(bytes ? n : 2 * n, Qt::Uninitialized);
    if (bytes)
        for (qsizetype i = 0; i < n; ++i) raw[i] = static_cast<char>(tip.byte(static_cast<size_t>(i)));
    else qToLittleEndian<quint16>(tip.data.data(), n, raw.data());
    return qCompress(raw);
}

std::shared_ptr<const img::BrushTip> unpackTip(int width, int height, const QByteArray& packed)
{
    if (width <= 0 || height <= 0 || width > img::kMaxDefinedTip || height > img::kMaxDefinedTip) return nullptr;
    const auto n = static_cast<qsizetype>(width) * height;
    const QByteArray raw = qUncompress(packed);
    if (raw.size() == n) return img::BrushTip::from8(width, height, reinterpret_cast<const uint8_t*>(raw.constData()));
    if (raw.size() != 2 * n) return nullptr;
    auto tip = std::make_shared<img::BrushTip>();
    tip->width = width;
    tip->height = height;
    tip->data.resize(static_cast<size_t>(n));
    qFromLittleEndian<quint16>(raw.constData(), n, tip->data.data());
    return tip;
}

QVariantMap brushToMap(const img::BrushSettings& b)
{
    QVariantMap m{
        {QStringLiteral("size"), b.size},
        {QStringLiteral("hardness"), b.hardness},
        {QStringLiteral("opacity"), b.opacity},
        {QStringLiteral("flow"), b.flow},
        {QStringLiteral("spacing"), b.spacing},
        {QStringLiteral("pressureSize"), b.pressureSize},
        {QStringLiteral("pressureFlow"), b.pressureFlow},
        {QStringLiteral("pressureOpacity"), b.pressureOpacity},
        {QStringLiteral("mode"), static_cast<int>(b.mode)},
        {QStringLiteral("angle"), b.angle},
        {QStringLiteral("roundness"), b.roundness},
        {QStringLiteral("flipX"), b.flipX},
        {QStringLiteral("flipY"), b.flipY},
        {QStringLiteral("spacingEnabled"), b.spacingEnabled},
        {QStringLiteral("buildUp"), b.buildUp},
        {QStringLiteral("buildUpRate"), b.buildUpRate},
        {QStringLiteral("noise"), b.noise},
        {QStringLiteral("wetEdges"), b.wetEdges},
        {QStringLiteral("aliased"), b.aliased},
        // Lissage
        {QStringLiteral("smoothingEnabled"), b.smoothing.enabled},
        {QStringLiteral("smoothing"), b.smoothing.amount},
        {QStringLiteral("pulledString"), b.smoothing.pulledString},
        {QStringLiteral("catchUp"), b.smoothing.catchUp},
        {QStringLiteral("catchUpOnEnd"), b.smoothing.catchUpOnEnd},
        {QStringLiteral("adjustForZoom"), b.smoothing.adjustForZoom},
        // Dynamique de forme
        {QStringLiteral("shapeEnabled"), b.shapeDynamics.enabled},
        {QStringLiteral("shapeSize"), dynamicToMap(b.shapeDynamics.size)},
        {QStringLiteral("shapeAngle"), dynamicToMap(b.shapeDynamics.angle)},
        {QStringLiteral("shapeRoundness"), dynamicToMap(b.shapeDynamics.roundness)},
        {QStringLiteral("flipXJitter"), b.shapeDynamics.flipXJitter},
        {QStringLiteral("flipYJitter"), b.shapeDynamics.flipYJitter},
        {QStringLiteral("tiltScale"), b.shapeDynamics.tiltScale},
        {QStringLiteral("brushProjection"), b.shapeDynamics.brushProjection},
        // Diffusion
        {QStringLiteral("scatterEnabled"), b.scattering.enabled},
        {QStringLiteral("scatter"), dynamicToMap(b.scattering.scatter)},
        {QStringLiteral("scatterBothAxes"), b.scattering.bothAxes},
        {QStringLiteral("scatterCount"), b.scattering.count},
        {QStringLiteral("scatterCountJitter"), dynamicToMap(b.scattering.countJitter)},
        // Transfert
        {QStringLiteral("transferEnabled"), b.transfer.enabled},
        {QStringLiteral("transferOpacity"), dynamicToMap(b.transfer.opacity)},
        {QStringLiteral("transferFlow"), dynamicToMap(b.transfer.flow)},
        {QStringLiteral("transferWetness"), dynamicToMap(b.transfer.wetness)},
        {QStringLiteral("transferMix"), dynamicToMap(b.transfer.mix)},
        // Dynamique de la couleur
        {QStringLiteral("colorEnabled"), b.colorDynamics.enabled},
        {QStringLiteral("colorPerTip"), b.colorDynamics.perTip},
        {QStringLiteral("colorFgBg"), dynamicToMap(b.colorDynamics.fgBg)},
        {QStringLiteral("hueJitter"), b.colorDynamics.hueJitter},
        {QStringLiteral("saturationJitter"), b.colorDynamics.saturationJitter},
        {QStringLiteral("brightnessJitter"), b.colorDynamics.brightnessJitter},
        {QStringLiteral("purity"), b.colorDynamics.purity},
        // Texture
        {QStringLiteral("textureEnabled"), b.texture.enabled},
        {QStringLiteral("textureStyle"), static_cast<int>(b.texture.pattern.style)},
        {QStringLiteral("textureSize"), b.texture.pattern.size},
        {QStringLiteral("textureSeed"), b.texture.pattern.seed},
        {QStringLiteral("textureInvert"), b.texture.invert},
        {QStringLiteral("textureScale"), b.texture.scale},
        {QStringLiteral("textureBrightness"), b.texture.brightness},
        {QStringLiteral("textureContrast"), b.texture.contrast},
        {QStringLiteral("textureEachTip"), b.texture.eachTip},
        {QStringLiteral("textureMode"), static_cast<int>(b.texture.mode)},
        {QStringLiteral("textureDepth"), b.texture.depth},
        {QStringLiteral("textureDepthJitter"), dynamicToMap(b.texture.depthJitter)},
        // Forme double
        {QStringLiteral("dualEnabled"), b.dualBrush.enabled},
        {QStringLiteral("dualMode"), static_cast<int>(b.dualBrush.mode)},
        {QStringLiteral("dualSize"), b.dualBrush.size},
        {QStringLiteral("dualHardness"), b.dualBrush.hardness},
        {QStringLiteral("dualRoundness"), b.dualBrush.roundness},
        {QStringLiteral("dualAngle"), b.dualBrush.angle},
        {QStringLiteral("dualSpacing"), b.dualBrush.spacing},
        {QStringLiteral("dualScatter"), b.dualBrush.scatter},
        {QStringLiteral("dualBothAxes"), b.dualBrush.bothAxes},
        {QStringLiteral("dualCount"), b.dualBrush.count},
        {QStringLiteral("dualFlip"), b.dualBrush.flip},
        // Pose du pinceau
        {QStringLiteral("poseEnabled"), b.pose.enabled},
        {QStringLiteral("poseTiltX"), b.pose.tiltX},
        {QStringLiteral("poseTiltY"), b.pose.tiltY},
        {QStringLiteral("poseRotation"), b.pose.rotation},
        {QStringLiteral("posePressure"), b.pose.pressure},
        {QStringLiteral("poseOverrideTiltX"), b.pose.overrideTiltX},
        {QStringLiteral("poseOverrideTiltY"), b.pose.overrideTiltY},
        {QStringLiteral("poseOverrideRotation"), b.pose.overrideRotation},
        {QStringLiteral("poseOverridePressure"), b.pose.overridePressure},
        {QStringLiteral("protectTexture"), b.protectTexture},
        {QStringLiteral("locks"), static_cast<int>(b.locks)},
    };
    const auto tip = [&m](const QString& key, const std::shared_ptr<const img::BrushTip>& t) {
        if (!t) return;
        m.insert(key + QStringLiteral("Width"), t->width);
        m.insert(key + QStringLiteral("Height"), t->height);
        m.insert(key, packTip(*t));
    };
    tip(QStringLiteral("tip"), b.tip);
    if (!b.tipName.empty()) m.insert(QStringLiteral("tipName"), QString::fromStdString(b.tipName));
    tip(QStringLiteral("dualTip"), b.dualBrush.tip);
    tip(QStringLiteral("textureTile"), b.texture.pattern.tile);
    if (b.texture.pattern.tile || !b.texture.pattern.id.empty()) {
        m.insert(QStringLiteral("texturePatternId"), QString::fromStdString(b.texture.pattern.id));
        m.insert(QStringLiteral("texturePatternName"), QString::fromStdString(b.texture.pattern.name));
    }
    return m;
}

void brushFromMap(const QVariantMap& m, img::BrushSettings& b)
{
    if (m.isEmpty()) return;
    read(m, "size", b.size);
    b.size = std::clamp(b.size, 1.0f, 5000.0f);
    read(m, "hardness", b.hardness);
    b.hardness = std::clamp(b.hardness, 0.0f, 1.0f);
    read(m, "opacity", b.opacity);
    b.opacity = std::clamp(b.opacity, 0.01f, 1.0f);
    read(m, "flow", b.flow);
    b.flow = std::clamp(b.flow, 0.01f, 1.0f);
    read(m, "spacing", b.spacing);
    b.spacing = std::clamp(b.spacing, 0.01f, 10.0f);
    read(m, "pressureSize", b.pressureSize);
    read(m, "pressureFlow", b.pressureFlow);
    read(m, "pressureOpacity", b.pressureOpacity);
    if (m.contains(QStringLiteral("mode")))
        b.mode = static_cast<img::BlendMode>(std::clamp(m.value(QStringLiteral("mode")).toInt(), 0, static_cast<int>(img::BlendMode::Clear)));
    read(m, "angle", b.angle);
    read(m, "roundness", b.roundness);
    b.roundness = std::clamp(b.roundness, 0.0f, 1.0f);
    read(m, "flipX", b.flipX);
    read(m, "flipY", b.flipY);
    read(m, "spacingEnabled", b.spacingEnabled);
    read(m, "buildUp", b.buildUp);
    read(m, "buildUpRate", b.buildUpRate);
    read(m, "noise", b.noise);
    read(m, "wetEdges", b.wetEdges);
    read(m, "aliased", b.aliased);
    read(m, "smoothingEnabled", b.smoothing.enabled);
    read(m, "smoothing", b.smoothing.amount);
    b.smoothing.amount = std::clamp(b.smoothing.amount, 0.0f, 1.0f);
    read(m, "pulledString", b.smoothing.pulledString);
    read(m, "catchUp", b.smoothing.catchUp);
    read(m, "catchUpOnEnd", b.smoothing.catchUpOnEnd);
    read(m, "adjustForZoom", b.smoothing.adjustForZoom);
    read(m, "shapeEnabled", b.shapeDynamics.enabled);
    dynamicFromMap(m.value(QStringLiteral("shapeSize")), b.shapeDynamics.size);
    dynamicFromMap(m.value(QStringLiteral("shapeAngle")), b.shapeDynamics.angle);
    dynamicFromMap(m.value(QStringLiteral("shapeRoundness")), b.shapeDynamics.roundness);
    read(m, "flipXJitter", b.shapeDynamics.flipXJitter);
    read(m, "flipYJitter", b.shapeDynamics.flipYJitter);
    read(m, "scatterEnabled", b.scattering.enabled);
    dynamicFromMap(m.value(QStringLiteral("scatter")), b.scattering.scatter);
    read(m, "scatterBothAxes", b.scattering.bothAxes);
    read(m, "scatterCount", b.scattering.count);
    b.scattering.count = std::clamp(b.scattering.count, 1, 16);
    dynamicFromMap(m.value(QStringLiteral("scatterCountJitter")), b.scattering.countJitter);
    read(m, "transferEnabled", b.transfer.enabled);
    dynamicFromMap(m.value(QStringLiteral("transferOpacity")), b.transfer.opacity);
    dynamicFromMap(m.value(QStringLiteral("transferFlow")), b.transfer.flow);
    dynamicFromMap(m.value(QStringLiteral("transferWetness")), b.transfer.wetness);
    dynamicFromMap(m.value(QStringLiteral("transferMix")), b.transfer.mix);
    read(m, "colorEnabled", b.colorDynamics.enabled);
    read(m, "colorPerTip", b.colorDynamics.perTip);
    dynamicFromMap(m.value(QStringLiteral("colorFgBg")), b.colorDynamics.fgBg);
    read(m, "hueJitter", b.colorDynamics.hueJitter);
    read(m, "saturationJitter", b.colorDynamics.saturationJitter);
    read(m, "brightnessJitter", b.colorDynamics.brightnessJitter);
    read(m, "purity", b.colorDynamics.purity);
    const auto fraction = [&m](const char* key, float& v, float lo, float hi) {
        read(m, key, v);
        v = std::isfinite(v) ? std::clamp(v, lo, hi) : lo;
    };
    fraction("tiltScale", b.shapeDynamics.tiltScale, 0, 2);
    read(m, "brushProjection", b.shapeDynamics.brushProjection);
    const auto mode = [&m](const char* key, img::MaskMode& v) {
        int i = static_cast<int>(v);
        read(m, key, i);
        v = static_cast<img::MaskMode>(std::clamp(i, 0, static_cast<int>(img::MaskMode::Height)));
    };
    const auto tip = [&m](const QString& key) {
        return unpackTip(m.value(key + QStringLiteral("Width")).toInt(), m.value(key + QStringLiteral("Height")).toInt(), m.value(key).toByteArray());
    };
    img::BrushTexture& tx = b.texture;
    read(m, "textureEnabled", tx.enabled);
    if (m.contains(QStringLiteral("textureStyle"))) {
        tx.pattern = {};
        tx.pattern.style = static_cast<img::BrushPatternStyle>(std::clamp(m.value(QStringLiteral("textureStyle")).toInt(), 0, static_cast<int>(img::BrushPatternStyle::Wash)));
        read(m, "textureSize", tx.pattern.size);
        tx.pattern.size = std::clamp(tx.pattern.size, 8, 1024);
        tx.pattern.seed = m.value(QStringLiteral("textureSeed"), 1).toUInt();
        if (m.contains(QStringLiteral("texturePatternId"))) {
            tx.pattern.tile = tip(QStringLiteral("textureTile"));
            tx.pattern.id = m.value(QStringLiteral("texturePatternId")).toString().toStdString();
            tx.pattern.name = m.value(QStringLiteral("texturePatternName")).toString().toStdString();
        }
    }
    read(m, "textureInvert", tx.invert);
    fraction("textureScale", tx.scale, 0, 10);
    fraction("textureBrightness", tx.brightness, -1, 1);
    fraction("textureContrast", tx.contrast, -1, 1);
    read(m, "textureEachTip", tx.eachTip);
    mode("textureMode", tx.mode);
    fraction("textureDepth", tx.depth, 0, 1);
    dynamicFromMap(m.value(QStringLiteral("textureDepthJitter")), tx.depthJitter);
    img::DualBrush& db = b.dualBrush;
    read(m, "dualEnabled", db.enabled);
    mode("dualMode", db.mode);
    if (m.contains(QStringLiteral("dualSize"))) db.tip = tip(QStringLiteral("dualTip"));
    fraction("dualSize", db.size, 0, 5000);
    fraction("dualHardness", db.hardness, 0, 1);
    fraction("dualRoundness", db.roundness, 0, 1);
    fraction("dualAngle", db.angle, -360, 360);
    fraction("dualSpacing", db.spacing, 0.01f, 10);
    fraction("dualScatter", db.scatter, 0, 10);
    read(m, "dualBothAxes", db.bothAxes);
    read(m, "dualCount", db.count);
    db.count = std::clamp(db.count, 1, 16);
    read(m, "dualFlip", db.flip);
    img::BrushPose& pose = b.pose;
    read(m, "poseEnabled", pose.enabled);
    fraction("poseTiltX", pose.tiltX, -90, 90);
    fraction("poseTiltY", pose.tiltY, -90, 90);
    fraction("poseRotation", pose.rotation, 0, 360);
    fraction("posePressure", pose.pressure, 0, 1);
    read(m, "poseOverrideTiltX", pose.overrideTiltX);
    read(m, "poseOverrideTiltY", pose.overrideTiltY);
    read(m, "poseOverrideRotation", pose.overrideRotation);
    read(m, "poseOverridePressure", pose.overridePressure);
    read(m, "protectTexture", b.protectTexture);
    b.locks = static_cast<uint16_t>(m.value(QStringLiteral("locks"), static_cast<int>(b.locks)).toUInt() & 0xfff);
    if (m.contains(QStringLiteral("tip"))) {
        if (auto t = tip(QStringLiteral("tip"))) b.tip = std::move(t);
    } else {
        b.tip.reset();
    }
    b.tipName = m.value(QStringLiteral("tipName")).toString().trimmed().toStdString(); // une pointe sans nom ne garde pas l'ancien
}

void saveToolSettings(QSettings& settings, const ToolState& t)
{
    settings.beginGroup(QStringLiteral("tools"));
    settings.remove(QStringLiteral("retouchStrength")); // l'Intensité commune d'une version antérieure
    settings.setValue(QStringLiteral("version"), 3); // 3 : couleur de tracé par défaut distincte du bleu personnalisé
    settings.setValue(QStringLiteral("tool"), static_cast<int>(t.penTool.value_or(t.tool))); // le stylet retourné ne choisit la Gomme qu'un moment
    // Les couleurs de l'image et celles des masques ; celles du mode Masque ne durent que la session (PhotoCraft)
    const auto pixelColors = t.pairColors(ToolState::ColorPair::Pixels), maskColors = t.pairColors(ToolState::ColorPair::Mask);
    settings.setValue(QStringLiteral("foreground"), colorName(pixelColors[0]));
    settings.setValue(QStringLiteral("background"), colorName(pixelColors[1]));
    settings.setValue(QStringLiteral("maskForeground"), colorName(maskColors[0]));
    settings.setValue(QStringLiteral("maskBackground"), colorName(maskColors[1]));
    // Au-delà du blanc : ses valeurs aussi (PhotoCraft les garde d'un lancement à l'autre)
    const auto light = [&](const QString& key, const QColor& c) {
        if (!beyondWhite(c)) return settings.remove(key);
        const auto v = lightOf(c);
        settings.setValue(key, QVariantList{double(v[0]), double(v[1]), double(v[2])});
    };
    light(QStringLiteral("foregroundLight"), pixelColors[0]);
    light(QStringLiteral("backgroundLight"), pixelColors[1]);
    light(QStringLiteral("maskForegroundLight"), maskColors[0]);
    light(QStringLiteral("maskBackgroundLight"), maskColors[1]);
    // Et ses encres ou ses valeurs Lab, tant que la couleur est encore celle qu'elles ont donnée
    const auto pick = [&](const QString& key, const QColor& c, const std::optional<ToolState::PickedValues>& p) {
        if (!p || p->shown != c) return settings.remove(key);
        settings.setValue(key, QVariantList{p->mode == img::ColorMode::Cmyk ? QStringLiteral("cmyk") : QStringLiteral("lab"), double(p->v[0]), double(p->v[1]), double(p->v[2]), double(p->v[3])});
    };
    const auto pixelPicks = t.pairPicks(ToolState::ColorPair::Pixels), maskPicks = t.pairPicks(ToolState::ColorPair::Mask);
    pick(QStringLiteral("foregroundPick"), pixelColors[0], pixelPicks[0]);
    pick(QStringLiteral("backgroundPick"), pixelColors[1], pixelPicks[1]);
    pick(QStringLiteral("maskForegroundPick"), maskColors[0], maskPicks[0]);
    pick(QStringLiteral("maskBackgroundPick"), maskColors[1], maskPicks[1]);
    settings.setValue(QStringLiteral("brush"), brushToMap(t.brush));
    settings.setValue(QStringLiteral("pencil"), brushToMap(t.pencil));
    settings.setValue(QStringLiteral("eraser"), brushToMap(t.eraser));
    settings.setValue(QStringLiteral("eraserMode"), static_cast<int>(t.eraserMode));
    settings.setValue(QStringLiteral("autoErase"), t.autoErase);
    settings.setValue(QStringLiteral("cloneStamp"), brushToMap(t.clone.brush));
    settings.setValue(QStringLiteral("cloneAligned"), t.clone.aligned);
    settings.setValue(QStringLiteral("cloneSample"), static_cast<int>(t.clone.sample));
    settings.setValue(QStringLiteral("patternStamp"), brushToMap(t.patternStamp));
    settings.setValue(QStringLiteral("healing"), brushToMap(t.heal.brush));
    settings.setValue(QStringLiteral("historyBrush"), brushToMap(t.historyBrush));
    settings.setValue(QStringLiteral("artHistoryBrush"), brushToMap(t.artHistoryBrush));
    settings.setValue(QStringLiteral("mixerBrush"), brushToMap(t.mixerBrush));
    settings.setValue(QStringLiteral("outlineFill"), outlineToMap(t.outlineFill));
    settings.setValue(QStringLiteral("bucketTolerance"), t.bucket.tolerance);
    settings.setValue(QStringLiteral("pattern"), QString::fromStdString(t.pattern.id));
    settings.setValue(QStringLiteral("bucketContiguous"), t.bucket.contiguous);
    settings.setValue(QStringLiteral("bucketAntialias"), t.bucket.antialias);
    settings.setValue(QStringLiteral("wandTolerance"), t.wand.tolerance);
    settings.setValue(QStringLiteral("wandContiguous"), t.wand.contiguous);
    settings.setValue(QStringLiteral("wandSampleSize"), t.wand.sampleSize);
    settings.setValue(QStringLiteral("eyedropperSize"), t.eyedropperSize);
    settings.setValue(QStringLiteral("eyedropperLayers"), static_cast<int>(t.eyedropperLayers));
    settings.setValue(QStringLiteral("samplingRing"), t.samplingRing);
    settings.setValue(QStringLiteral("cropDelete"), t.cropDelete);
    settings.setValue(QStringLiteral("cropPreset"), t.crop.save());
    settings.setValue(QStringLiteral("perspectiveSize"), t.perspective.save());
    settings.setValue(QStringLiteral("cropView"), QVariant::fromValue(QList<int>{static_cast<int>(t.crop.guide), t.crop.guideShow, t.crop.orientation, t.crop.showCropped,
                                                                                 t.crop.shield, t.crop.autoOpacity, t.crop.shieldOpacity, t.crop.contentAware,
                                                                                 t.crop.classic, t.crop.autoCenter}));
    settings.setValue(QStringLiteral("cropShieldColor"), t.crop.shieldColor.isValid() ? t.crop.shieldColor.name() : QString());
    settings.setValue(QStringLiteral("zoomScrubby"), t.zoomScrubby);
    settings.setValue(QStringLiteral("zoomAllWindows"), t.zoomAllWindows);
    settings.setValue(QStringLiteral("zoomResizeWindows"), t.zoomResizeWindows);
    settings.setValue(QStringLiteral("handScrollAll"), t.handScrollAll);
    settings.setValue(QStringLiteral("rotateAll"), t.rotateAll);
    QVariantMap presets;
    for (const auto& [tool, name] : t.brushPresets) presets.insert(QString::number(static_cast<int>(tool)), QString::fromStdString(name));
    settings.setValue(QStringLiteral("brushPresets"), presets);
    QVariantMap ranks;
    for (const auto& [tool, rank] : t.brushRanks)
        if (rank > 0) ranks.insert(QString::number(static_cast<int>(tool)), rank);
    settings.setValue(QStringLiteral("brushRanks"), ranks);
    ToolState copy = t; // la table sert dans les deux sens ; un outil de retouche jamais choisi y prend ses départs
    eachOption(copy, OptionWriter{settings});
    settings.endGroup();
}

void loadToolSettings(const QSettings& settings, ToolState& t)
{
    const QString g = QStringLiteral("tools/");
    const auto value = [&](const char* key) { return settings.value(g + QLatin1String(key)); };
    if (!settings.contains(g + QStringLiteral("tool"))) return; // premier lancement : réglages de départ
    // Réglages d'avant la version 2 : une forme restée à l'ancien réglage de départ prend le nouveau
    const bool old = value("version").toInt() < 2;
    const auto brush = [&](const char* key, img::BrushSettings& b, const img::BrushSettings& before) {
        const QVariantMap m = value(key).toMap();
        img::BrushSettings saved = before;
        brushFromMap(m, saved);
        if (!old || brushToMap(saved) != brushToMap(before)) brushFromMap(m, b);
    };
    const int tool = value("tool").toInt();
    if (tool >= 0 && tool <= static_cast<int>(Tool::OutlineFill)) t.tool = static_cast<Tool>(tool);
    auto pixelColors = t.pairColors(ToolState::ColorPair::Pixels), maskColors = t.pairColors(ToolState::ColorPair::Mask);
    const auto named = [&](const char* key, QColor& to) {
        if (const QColor c(value(key).toString()); c.isValid()) to = c;
    };
    named("foreground", pixelColors[0]);
    named("background", pixelColors[1]);
    named("maskForeground", maskColors[0]);
    named("maskBackground", maskColors[1]);
    const auto light = [&](const char* key, QColor& c) {
        const QVariantList v = value(key).toList();
        if (v.size() != 3) return;
        const std::array<float, 3> rgb{v[0].toFloat(), v[1].toFloat(), v[2].toFloat()};
        if (std::all_of(rgb.begin(), rgb.end(), [](float x) { return std::isfinite(x); })) c = lightColor(rgb);
    };
    light("foregroundLight", pixelColors[0]);
    light("backgroundLight", pixelColors[1]);
    light("maskForegroundLight", maskColors[0]);
    light("maskBackgroundLight", maskColors[1]);
    // La couleur relue, arrondie en l'écrivant, est celle que ces valeurs montrent
    const auto pick = [&](const char* key, const QColor& c) -> std::optional<ToolState::PickedValues> {
        const QVariantList v = value(key).toList();
        if (v.size() != 5) return std::nullopt;
        const QString mode = v[0].toString();
        if (mode != QLatin1String("cmyk") && mode != QLatin1String("lab")) return std::nullopt;
        ToolState::PickedValues out{c, mode == QLatin1String("cmyk") ? img::ColorMode::Cmyk : img::ColorMode::Lab};
        for (size_t i = 0; i < 4; ++i) {
            out.v[i] = v[static_cast<qsizetype>(i + 1)].toFloat();
            if (!(out.v[i] >= 0 && out.v[i] <= 1)) return std::nullopt;
        }
        return out;
    };
    t.setPairColors(ToolState::ColorPair::Pixels, pixelColors);
    t.setPairColors(ToolState::ColorPair::Mask, maskColors);
    t.pairPicks(ToolState::ColorPair::Pixels) = {pick("foregroundPick", pixelColors[0]), pick("backgroundPick", pixelColors[1])};
    t.pairPicks(ToolState::ColorPair::Mask) = {pick("maskForegroundPick", maskColors[0]), pick("maskBackgroundPick", maskColors[1])};
    brush("brush", t.brush, {});
    brush("pencil", t.pencil, {.size = 1, .hardness = 1, .aliased = true});
    brush("eraser", t.eraser, {.smoothing = {.amount = 0}});
    t.eraserMode = static_cast<EraserMode>(std::clamp(value("eraserMode").toInt(), 0, 2));
    t.autoErase = value("autoErase").toBool();
    brush("cloneStamp", t.clone.brush, {.size = 50, .hardness = 0});
    t.clone.aligned = value("cloneAligned").toBool();
    t.clone.sample = static_cast<CloneSample>(std::clamp(value("cloneSample").toInt(), 0, 2));
    brush("patternStamp", t.patternStamp, {.size = 50, .hardness = 0});
    brush("healing", t.heal.brush, {.size = 19, .hardness = 1});
    brush("historyBrush", t.historyBrush, {.size = 50, .hardness = 0});
    brush("artHistoryBrush", t.artHistoryBrush, {.size = 20, .hardness = 0});
    brush("mixerBrush", t.mixerBrush, {.size = 30, .hardness = 1});
    outlineFromMap(value("outlineFill").toMap(), t.outlineFill);
    t.bucket.tolerance = std::clamp(value("bucketTolerance").toInt(), 0, 255);
    // Le motif choisi, s'il est encore dans la bibliothèque (PhotoCraft #17753)
    if (const std::string id = value("pattern").toString().toStdString(); !id.empty())
        for (const img::PatternGroup& group : PatternLibrary::instance().groups())
            for (const img::Pattern& p : group.items)
                if (p.id == id) t.pattern = p;
    t.bucket.contiguous = value("bucketContiguous").toBool();
    t.bucket.antialias = value("bucketAntialias").toBool();
    t.wand.tolerance = std::clamp(value("wandTolerance").toInt(), 0, 255);
    t.wand.contiguous = value("wandContiguous").toBool();
    t.wand.sampleSize = validSampleSize(value("wandSampleSize").toInt());
    // Les versions antérieures gardaient une seule taille pour ces outils.
    t.eyedropperSize = validSampleSize(settings.value(g + QStringLiteral("eyedropperSize"), t.wand.sampleSize).toInt());
    t.eyedropperLayers = validSampleLayers(settings.value(g + QStringLiteral("eyedropperLayers"), 0).toInt());
    t.samplingRing = settings.value(g + QStringLiteral("samplingRing"), t.samplingRing).toBool();
    t.zoomScrubby = settings.value(g + QStringLiteral("zoomScrubby"), t.zoomScrubby).toBool();
    t.zoomAllWindows = value("zoomAllWindows").toBool();
    t.zoomResizeWindows = value("zoomResizeWindows").toBool();
    t.handScrollAll = value("handScrollAll").toBool();
    t.rotateAll = value("rotateAll").toBool();
    t.cropDelete = value("cropDelete").toBool();
    const QVariantMap presets = value("brushPresets").toMap();
    for (auto it = presets.begin(); it != presets.end(); ++it)
        if (const int n = it.key().toInt(); n >= 0 && n <= static_cast<int>(Tool::OutlineFill)) t.brushPresets[static_cast<Tool>(n)] = it.value().toString().toStdString();
    const QVariantMap ranks = value("brushRanks").toMap();
    for (auto it = ranks.begin(); it != ranks.end(); ++it)
        if (const int n = it.key().toInt(); t.brushPresets.contains(static_cast<Tool>(n))) t.brushRanks[static_cast<Tool>(n)] = std::max(0, it.value().toInt());
    eachOption(t, OptionReader{settings});
    // Une version antérieure gardait une seule Intensité pour ces trois outils : chacun la reprend (PhotoCraft #33405)
    if (value("retouchStrength").isValid())
        for (const Tool tool : {Tool::Blur, Tool::Sharpen, Tool::Smudge}) OptionReader{settings}(QStringLiteral("retouchStrength"), t.retouchSettings(tool).retouch.strength, 0.01f, 1.0f);
    // L'ancienne liste enregistrait ce bleu même pour « Par défaut ».
    if (value("version").toInt() < 3 && t.pathColor == QColor(0, 120, 215)) t.pathColor = QColor();
    // Une ancienne forme ne doit pas activer la pression à l’insu du bouton de l’outil Retirer.
    t.remove.brush.shapeDynamics.size.control = img::BrushControl::Off;
    t.crop.load(value("cropPreset").toStringList());
    if (const QStringList f = value("perspectiveSize").toStringList(); !f.isEmpty()) t.perspective.load(f);
    else { // une version antérieure gardait des pixels entiers
        t.perspective.width.value = std::clamp(value("perspectiveWidth").toInt(), 0, 300000);
        t.perspective.height.value = std::clamp(value("perspectiveHeight").toInt(), 0, 300000);
    }
    t.perspective.ratio = CropSettings::Size;
    if (const QList<int> o = value("cropView").value<QList<int>>(); o.size() >= 8) {
        t.crop.guide = static_cast<img::CropGuide>(std::clamp(o[0], 0, 5));
        t.crop.guideShow = static_cast<CropSettings::Show>(std::clamp(o[1], 0, 2));
        t.crop.orientation = std::clamp(o[2], 0, 7);
        t.crop.showCropped = o[3], t.crop.shield = o[4], t.crop.autoOpacity = o[5];
        t.crop.shieldOpacity = std::clamp(o[6], 0, 100);
        t.crop.contentAware = o[7];
        t.crop.classic = o.size() >= 10 && o[8];
        t.crop.autoCenter = o.size() < 10 || o[9];
    }
    t.crop.shieldColor = QColor(value("cropShieldColor").toString());
}

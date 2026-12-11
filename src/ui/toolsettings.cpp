#include "toolsettings.h"

#include "toolstate.h"

#include <QByteArray>
#include <QSettings>

#include <algorithm>

namespace {

QVariantMap dynamicToMap(const img::BrushDynamic& d)
{
    return {{QStringLiteral("jitter"), d.jitter},
            {QStringLiteral("control"), static_cast<int>(d.control)},
            {QStringLiteral("fadeSteps"), d.fadeSteps},
            {QStringLiteral("minimum"), d.minimum}};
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
}

template<typename T> void read(const QVariantMap& m, const char* key, T& value)
{
    const auto it = m.find(QLatin1String(key));
    if (it != m.end() && it->canConvert<T>()) value = it->value<T>();
}

QString colorName(const QColor& c) { return c.name(QColor::HexArgb); }

} // namespace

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
        // Dynamique de la couleur
        {QStringLiteral("colorEnabled"), b.colorDynamics.enabled},
        {QStringLiteral("colorPerTip"), b.colorDynamics.perTip},
        {QStringLiteral("colorFgBg"), dynamicToMap(b.colorDynamics.fgBg)},
        {QStringLiteral("hueJitter"), b.colorDynamics.hueJitter},
        {QStringLiteral("saturationJitter"), b.colorDynamics.saturationJitter},
        {QStringLiteral("brightnessJitter"), b.colorDynamics.brightnessJitter},
        {QStringLiteral("purity"), b.colorDynamics.purity},
    };
    if (b.tip) {
        // Pointe échantillonnée : compressée
        m.insert(QStringLiteral("tipWidth"), b.tip->width);
        m.insert(QStringLiteral("tipHeight"), b.tip->height);
        m.insert(QStringLiteral("tip"), qCompress(QByteArray(reinterpret_cast<const char*>(b.tip->data.data()), static_cast<qsizetype>(b.tip->data.size()))));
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
    b.roundness = std::clamp(b.roundness, 0.01f, 1.0f);
    read(m, "flipX", b.flipX);
    read(m, "flipY", b.flipY);
    read(m, "spacingEnabled", b.spacingEnabled);
    read(m, "buildUp", b.buildUp);
    read(m, "buildUpRate", b.buildUpRate);
    read(m, "noise", b.noise);
    read(m, "wetEdges", b.wetEdges);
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
    read(m, "colorEnabled", b.colorDynamics.enabled);
    read(m, "colorPerTip", b.colorDynamics.perTip);
    dynamicFromMap(m.value(QStringLiteral("colorFgBg")), b.colorDynamics.fgBg);
    read(m, "hueJitter", b.colorDynamics.hueJitter);
    read(m, "saturationJitter", b.colorDynamics.saturationJitter);
    read(m, "brightnessJitter", b.colorDynamics.brightnessJitter);
    read(m, "purity", b.colorDynamics.purity);
    if (m.contains(QStringLiteral("tip"))) {
        const int w = m.value(QStringLiteral("tipWidth")).toInt(), h = m.value(QStringLiteral("tipHeight")).toInt();
        const QByteArray data = qUncompress(m.value(QStringLiteral("tip")).toByteArray());
        if (w > 0 && h > 0 && w <= img::kMaxDefinedTip && h <= img::kMaxDefinedTip && data.size() == static_cast<qsizetype>(w) * h) {
            auto tip = std::make_shared<img::BrushTip>();
            tip->width = w;
            tip->height = h;
            tip->data.assign(data.begin(), data.end());
            b.tip = std::move(tip);
        }
    } else {
        b.tip.reset();
    }
}

void saveToolSettings(QSettings& settings, const ToolState& t)
{
    settings.beginGroup(QStringLiteral("tools"));
    settings.setValue(QStringLiteral("tool"), static_cast<int>(t.tool));
    settings.setValue(QStringLiteral("foreground"), colorName(t.foreground));
    settings.setValue(QStringLiteral("background"), colorName(t.background));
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
    settings.setValue(QStringLiteral("bucketTolerance"), t.bucket.tolerance);
    settings.setValue(QStringLiteral("bucketContiguous"), t.bucket.contiguous);
    settings.setValue(QStringLiteral("bucketAntialias"), t.bucket.antialias);
    settings.setValue(QStringLiteral("wandTolerance"), t.wand.tolerance);
    settings.setValue(QStringLiteral("wandContiguous"), t.wand.contiguous);
    settings.setValue(QStringLiteral("wandSampleSize"), t.wand.sampleSize);
    settings.setValue(QStringLiteral("cropDelete"), t.cropDelete);
    settings.setValue(QStringLiteral("zoomScrubby"), t.zoomScrubby);
    settings.setValue(QStringLiteral("zoomAllWindows"), t.zoomAllWindows);
    settings.setValue(QStringLiteral("zoomResizeWindows"), t.zoomResizeWindows);
    settings.setValue(QStringLiteral("handScrollAll"), t.handScrollAll);
    settings.setValue(QStringLiteral("rotateAll"), t.rotateAll);
    settings.endGroup();
}

void loadToolSettings(const QSettings& settings, ToolState& t)
{
    const QString g = QStringLiteral("tools/");
    const auto value = [&](const char* key) { return settings.value(g + QLatin1String(key)); };
    if (!settings.contains(g + QStringLiteral("tool"))) return; // premier lancement : réglages de Photoshop
    const int tool = value("tool").toInt();
    if (tool >= 0 && tool <= static_cast<int>(Tool::Zoom)) t.tool = static_cast<Tool>(tool);
    if (const QColor c(value("foreground").toString()); c.isValid()) t.foreground = c;
    if (const QColor c(value("background").toString()); c.isValid()) t.background = c;
    brushFromMap(value("brush").toMap(), t.brush);
    brushFromMap(value("pencil").toMap(), t.pencil);
    brushFromMap(value("eraser").toMap(), t.eraser);
    t.eraserMode = static_cast<EraserMode>(std::clamp(value("eraserMode").toInt(), 0, 2));
    t.autoErase = value("autoErase").toBool();
    brushFromMap(value("cloneStamp").toMap(), t.clone.brush);
    t.clone.aligned = value("cloneAligned").toBool();
    t.clone.sample = static_cast<CloneSample>(std::clamp(value("cloneSample").toInt(), 0, 2));
    brushFromMap(value("patternStamp").toMap(), t.patternStamp);
    brushFromMap(value("healing").toMap(), t.heal.brush);
    brushFromMap(value("historyBrush").toMap(), t.historyBrush);
    brushFromMap(value("artHistoryBrush").toMap(), t.artHistoryBrush);
    brushFromMap(value("mixerBrush").toMap(), t.mixerBrush);
    t.bucket.tolerance = std::clamp(value("bucketTolerance").toInt(), 0, 255);
    t.bucket.contiguous = value("bucketContiguous").toBool();
    t.bucket.antialias = value("bucketAntialias").toBool();
    t.wand.tolerance = std::clamp(value("wandTolerance").toInt(), 0, 255);
    t.wand.contiguous = value("wandContiguous").toBool();
    t.wand.sampleSize = std::clamp(value("wandSampleSize").toInt(), 1, 101);
    t.zoomScrubby = settings.value(g + QStringLiteral("zoomScrubby"), t.zoomScrubby).toBool();
    t.zoomAllWindows = value("zoomAllWindows").toBool();
    t.zoomResizeWindows = value("zoomResizeWindows").toBool();
    t.handScrollAll = value("handScrollAll").toBool();
    t.rotateAll = value("rotateAll").toBool();
    t.cropDelete = value("cropDelete").toBool();
}

// Jeux d'outils de PhotoCraft (.pcpresets, presets/tools.rs et edit_menu_cmds/presets.rs).
#include "toolpresets.h"
#include "appfolders.h"
#include "toolcatalog.h"
#include "toolsettings.h"
#include "preferences.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <tuple>

namespace {

constexpr qint64 maxFileSize = 16 * 1024 * 1024;
constexpr int maxSavedSets = 100, maxFolderSets = 1000;
constexpr auto savedKey = "toolPresets/sets";

const QStringList modes{"Normal", "Multiply", "Screen", "Overlay", "Darken", "Lighten", "ColorDodge", "ColorBurn",
                        "HardLight", "SoftLight", "Difference", "Exclusion", "LinearDodge", "PassThrough", "Dissolve",
                        "LinearBurn", "DarkerColor", "LighterColor", "VividLight", "LinearLight", "PinLight", "HardMix",
                        "Subtract", "Divide", "Hue", "Saturation", "Color", "Luminosity"};

// Un préréglage n'est souvent qu'une partie des réglages. Ne jamais compléter des clés absentes
// avec les valeurs par défaut de l'outil au moment d'enregistrer ou de relire un jeu.
struct Fields {
    QVariantMap& local;
    QJsonObject& file;
    bool reading;
    bool valid = true;

    void text(const QString& key, const QString& name)
    {
        if (reading && file.contains(name)) {
            if (!file.value(name).isString()) valid = false;
            else local.insert(key, file.value(name).toString());
        } else if (!reading && local.contains(key)) file.insert(name, local.value(key).toString());
    }

    void field(const QString& key, const QString& name = {}, const QStringList& choices = {})
    {
        const QString& id = name.isEmpty() ? key : name;
        if (reading) {
            if (!file.contains(id)) return;
            const auto v = file.value(id);
            if (!choices.isEmpty()) {
                const auto i = choices.indexOf(v.toString());
                if (i < 0) valid = false;
                else local.insert(key, int(i));
            } else if (v.isDouble() || v.isBool()) local.insert(key, v.toVariant());
            else valid = false;
        } else if (local.contains(key)) {
            const auto v = local.value(key);
            if (choices.isEmpty()) file.insert(id, QJsonValue::fromVariant(v));
            else if (v.toInt() >= 0 && v.toInt() < choices.size()) file.insert(id, choices[v.toInt()]);
            else valid = false;
        }
    }

    // Courbe de réponse : [[entrée, sortie], …]
    void curve(const QString& key)
    {
        if (!reading) {
            if (local.contains(key)) file.insert(key, QJsonArray::fromVariantList(local.value(key).toList()));
            return;
        }
        if (!file.contains(key)) return;
        const QJsonArray points = file.value(key).toArray();
        valid &= file.value(key).isArray();
        for (const auto& p : points) valid &= p.toArray().size() == 2 && p.toArray()[0].isDouble() && p.toArray()[1].isDouble();
        if (valid) local.insert(key, points.toVariantList());
    }

    template<class F> void group(const QString& key, F transfer)
    {
        if (reading && !file.contains(key)) return;
        if (reading && !file.value(key).isObject()) { valid = false; return; }
        auto object = file.value(key).toObject();
        Fields nested{local, object, reading};
        transfer(nested);
        valid &= nested.valid;
        if (!reading && !object.isEmpty()) file.insert(key, object);
    }

    void dynamic(const QString& key, const QString& name)
    {
        if (reading ? !file.contains(name) : !local.contains(key)) return;
        auto settings = local.value(key).toMap();
        group(name, [&](Fields& sub) {
            Fields d{settings, sub.file, reading};
            d.field("jitter");
            d.field("minimum");
            d.field("fadeSteps");
            d.curve("curve");
            d.field("control", {}, {"off", "fade", "penPressure", "penTilt", "stylusWheel", "rotation", "initialDirection", "direction"});
            sub.valid &= d.valid;
        });
        if (reading) local.insert(key, settings);
    }

    // Derrière et Effacer sont deux options de l'outil dans PhotoCraft.
    void mode(const QString& key, const QString& behind, const QString& clear)
    {
        if (reading && (file.value(behind).toBool() || file.value(clear).toBool())) {
            local.insert("mode", int(file.value(clear).toBool() ? img::BlendMode::Clear : img::BlendMode::Behind));
        } else if (!reading && local.contains("mode")) {
            const auto m = static_cast<img::BlendMode>(local.value("mode").toInt());
            file.insert(behind, m == img::BlendMode::Behind);
            file.insert(clear, m == img::BlendMode::Clear);
            if (m == img::BlendMode::Behind || m == img::BlendMode::Clear) file.insert(key, "Normal");
            else field("mode", key, modes);
        } else field("mode", key, modes);
    }
};

// Les pointes échantillonnées sont des gris 16 bits en petit-boutiste dans PhotoCraft. Accepter
// aussi ses anciens tableaux de flottants. Vérifier les dimensions avant toute allocation.
QJsonObject tileToFile(int w, int h, const QByteArray& packed)
{
    const auto tip = unpackTip(w, h, packed);
    if (!tip || qint64(w) * h * 2 > maxFileSize) return {};
    QByteArray raw(static_cast<qsizetype>(2 * tip->data.size()), Qt::Uninitialized);
    qToLittleEndian<quint16>(tip->data.data(), static_cast<qsizetype>(tip->data.size()), raw.data());
    return {{"width", w}, {"height", h}, {"data", QString::fromLatin1(raw.toBase64())}};
}

std::shared_ptr<const img::BrushTip> tileFromFile(const QJsonObject& sample)
{
    const int w = sample.value("width").toInt(), h = sample.value("height").toInt();
    if (w <= 0 || h <= 0 || w > img::kMaxDefinedTip || h > img::kMaxDefinedTip || qint64(w) * h * 2 > maxFileSize) return nullptr;
    const int count = w * h;
    auto tip = std::make_shared<img::BrushTip>();
    tip->width = w;
    tip->height = h;
    tip->data.resize(static_cast<size_t>(count));
    const auto data = sample.value("data");
    if (data.isArray()) {
        const auto values = data.toArray();
        if (values.size() != count) return nullptr;
        for (int i = 0; i < count; ++i) {
            if (!values[i].isDouble()) return nullptr;
            tip->data[static_cast<size_t>(i)] = static_cast<uint16_t>(std::lround(65535 * std::clamp(values[i].toDouble(), 0., 1.)));
        }
    } else {
        const auto raw = QByteArray::fromBase64(data.toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
        if (raw.size() != 2 * count) return nullptr;
        qFromLittleEndian<quint16>(raw.constData(), count, tip->data.data());
    }
    return tip;
}

// tip : « round » ou {sampled}. key : tip ou dualTip dans les réglages d'Imagine.
bool transferTip(Fields& b, const QString& key)
{
    const bool main = key == QLatin1String("tip");
    if (b.reading) {
        if (!b.file.contains("tip")) return true;
        if (b.file.value("tip") == QJsonValue("round")) {
            if (main) b.local.insert("roundTip", true);
            return true;
        }
        const auto tip = tileFromFile(b.file.value("tip").toObject().value("sampled").toObject());
        if (!tip) return false;
        b.local.insert(key + "Width", tip->width);
        b.local.insert(key + "Height", tip->height);
        b.local.insert(key, packTip(*tip));
        if (main) b.text("tipName", "tipName");
        return true;
    }
    if (!b.local.contains(key)) {
        if (main ? b.local.contains("roundness") || b.local.value("roundTip").toBool() : b.local.contains("dualSize")) b.file.insert("tip", "round");
        return true;
    }
    const auto tile = tileToFile(b.local.value(key + "Width").toInt(), b.local.value(key + "Height").toInt(), b.local.value(key).toByteArray());
    if (tile.isEmpty()) return false;
    b.file.insert("tip", QJsonObject{{"sampled", tile}});
    if (main) b.text("tipName", "tipName");
    return true;
}

const QStringList maskModes{"multiply", "subtract", "darken", "overlay", "colorDodge", "colorBurn", "linearBurn", "hardMix", "linearHeight", "height"};
const QStringList patternStyles{"paper", "canvas", "noise", "dots", "wash"};

bool transferPattern(Fields& s)
{
    if (s.reading) {
        const auto pattern = s.file.value("pattern").toObject();
        if (pattern.isEmpty()) return true;
        if (pattern.contains("procedural")) {
            const auto p = pattern.value("procedural").toObject();
            const auto style = patternStyles.indexOf(p.value("style").toString());
            if (style < 0) return false;
            s.local.insert("textureStyle", int(style));
            s.local.insert("textureSize", p.value("size").toInt(128));
            s.local.insert("textureSeed", static_cast<quint32>(p.value("seed").toDouble(1)));
            return true;
        }
        const auto tile = tileFromFile(pattern.value("tile").toObject());
        if (!tile) return false;
        s.local.insert("textureStyle", 0);
        s.local.insert("textureTileWidth", tile->width);
        s.local.insert("textureTileHeight", tile->height);
        s.local.insert("textureTile", packTip(*tile));
        s.local.insert("texturePatternId", s.file.value("patternId").toString());
        return true;
    }
    if (s.local.contains("textureTile")) {
        const auto tile = tileToFile(s.local.value("textureTileWidth").toInt(), s.local.value("textureTileHeight").toInt(), s.local.value("textureTile").toByteArray());
        if (tile.isEmpty()) return false;
        s.file.insert("pattern", QJsonObject{{"tile", tile}});
        if (const auto id = s.local.value("texturePatternId").toString(); !id.isEmpty()) s.file.insert("patternId", id);
    } else if (s.local.contains("textureStyle")) {
        s.file.insert("pattern", QJsonObject{{"procedural", QJsonObject{{"style", patternStyles.value(s.local.value("textureStyle").toInt(), patternStyles[0])},
                                                                        {"size", s.local.value("textureSize", 128).toInt()},
                                                                        {"seed", s.local.value("textureSeed", 1).toDouble()}}}});
    }
    return true;
}

bool transferBrush(Fields& b)
{
    for (const char* key : {"size", "hardness", "opacity", "flow", "spacing", "pressureSize", "pressureFlow", "pressureOpacity",
                            "angle", "roundness", "flipX", "flipY", "spacingEnabled", "buildUp", "buildUpRate", "noise", "wetEdges", "aliased"})
        b.field(QLatin1String(key));
    b.mode("mode", "behind", "erase");
    b.group("smoothing", [](Fields& s) {
        s.field("smoothingEnabled", "enabled");
        s.field("smoothing", "amount");
        for (const char* key : {"pulledString", "catchUp", "catchUpOnEnd", "adjustForZoom"}) s.field(QLatin1String(key));
    });
    b.group("shapeDynamics", [](Fields& s) {
        s.field("shapeEnabled", "enabled");
        s.dynamic("shapeSize", "size");
        s.dynamic("shapeAngle", "angle");
        s.dynamic("shapeRoundness", "roundness");
        s.field("flipXJitter");
        s.field("flipYJitter");
        s.field("tiltScale");
        s.field("brushProjection");
    });
    b.group("scattering", [](Fields& s) {
        s.field("scatterEnabled", "enabled");
        s.field("scatterBothAxes", "bothAxes");
        s.field("scatterCount", "count");
        s.dynamic("scatter", "scatter");
        s.dynamic("scatterCountJitter", "countJitter");
    });
    b.group("transfer", [](Fields& s) {
        s.field("transferEnabled", "enabled");
        s.dynamic("transferOpacity", "opacity");
        s.dynamic("transferFlow", "flow");
        s.dynamic("transferWetness", "wetness");
        s.dynamic("transferMix", "mix");
    });
    b.group("colorDynamics", [](Fields& s) {
        s.field("colorEnabled", "enabled");
        s.field("colorPerTip", "perTip");
        s.dynamic("colorFgBg", "fgBg");
        for (const char* key : {"hueJitter", "saturationJitter", "brightnessJitter", "purity"}) s.field(QLatin1String(key));
    });
    b.group("texture", [](Fields& s) {
        s.field("textureEnabled", "enabled");
        s.field("textureInvert", "invert");
        s.field("textureScale", "scale");
        s.field("textureBrightness", "brightness");
        s.field("textureContrast", "contrast");
        s.field("textureEachTip", "eachTip");
        s.field("textureMode", "mode", maskModes);
        s.field("textureDepth", "depth");
        s.dynamic("textureDepthJitter", "depthJitter");
        s.valid &= transferPattern(s);
    });
    b.group("dualBrush", [](Fields& s) {
        s.field("dualEnabled", "enabled");
        s.field("dualMode", "mode", maskModes);
        for (const char* key : {"size", "hardness", "roundness", "angle", "spacing", "scatter", "bothAxes", "count", "flip"}) {
            QString local = QLatin1String(key);
            local[0] = local[0].toUpper();
            s.field("dual" + local, QLatin1String(key));
        }
        s.valid &= transferTip(s, "dualTip");
    });
    b.group("pose", [](Fields& s) {
        for (const char* key : {"enabled", "tiltX", "tiltY", "rotation", "pressure", "overrideTiltX", "overrideTiltY", "overrideRotation", "overridePressure"}) {
            QString local = QLatin1String(key);
            local[0] = local[0].toUpper();
            s.field("pose" + local, QLatin1String(key));
        }
    });
    b.field("protectTexture");
    return b.valid && transferTip(b, "tip");
}

// Forme textuelle des dimensions de PhotoCraft, utilisée par le jeu Formats d'impression.
void transferCrop(Fields& o)
{
    o.group("crop", [](Fields& c) { c.field("cropDelete", "deletePixels"); });
    CropSettings crop;
    if (o.reading) {
        if (!o.file.contains("crop_ratio")) return;
        const QString ratio = o.file.value("crop_ratio").toString();
        if (ratio == "whr") {
            crop.ratio = CropSettings::Size;
            const auto length = [&](const char* key) {
                const CropLength l = CropSettings::parseSize(o.file.value(key).toString(), 0);
                return l.value > 0 && l.value <= 1e9 ? l : CropLength{};
            };
            crop.width = length("crop_width");
            crop.height = length("crop_height");
            crop.resolution = o.file.value("crop_resolution").toString().replace(',', '.').toDouble();
            if (!std::isfinite(crop.resolution) || crop.resolution < 0 || crop.resolution > 1e9) o.valid = false;
            crop.perCentimeter = o.file.value("crop_resolution_unit").toString() == "px/cm";
        } else if (ratio == "original") crop.ratio = CropSettings::Original;
        else if (ratio.contains(':')) {
            crop.setSide(0, ratio.section(':', 0, 0).toDouble());
            crop.setSide(1, ratio.section(':', 1, 1).toDouble());
        }
        o.local.insert("cropFields", crop.save());
    } else if (o.local.contains("cropFields")) {
        crop.load(o.local.value("cropFields").toStringList());
        if (crop.ratio == CropSettings::Size) {
            o.file.insert("crop_ratio", "whr");
            o.file.insert("crop_width", CropSettings::lengthText(crop.width));
            o.file.insert("crop_height", CropSettings::lengthText(crop.height));
            if (crop.resolution > 0) o.file.insert("crop_resolution", QString::number(crop.resolution, 'g', 12));
            o.file.insert("crop_resolution_unit", crop.perCentimeter ? "px/cm" : "px/in");
        } else if (crop.ratio == CropSettings::Sides) {
            o.file.insert("crop_ratio", QStringLiteral("%1:%2").arg(crop.sideWidth, 0, 'g', 12).arg(crop.sideHeight, 0, 'g', 12));
        } else o.file.insert("crop_ratio", crop.ratio == CropSettings::Original ? "original" : "");
    }
}

void transferOptions(Fields& o, Tool tool)
{
    switch (tool) {
    case Tool::Eraser:
        o.field("eraserMode", "eraser_mode", {"brush", "pencil", "block"});
        o.field("eraseToHistory", "erase_to_history");
        break;
    case Tool::Pencil: o.field("autoErase", "pencil_auto_erase"); break;
    case Tool::AdjustmentBrush: o.field("subtract", "adjustment_brush_subtract"); break;
    case Tool::CloneStamp:
        o.field("aligned", "clone_aligned");
        o.field("sample", "clone_sample", {"current", "currentAndBelow", "all"});
        break;
    case Tool::Eyedropper:
    case Tool::ColorSampler:
        // Champ numérique historique que lit également PhotoCraft (tool_memory.rs).
        o.field("sampleSize", "eyedropper_size");
        break;
    case Tool::PaintBucket:
    case Tool::MagicWand:
        o.field("tolerance");
        o.field("contiguous");
        o.field("antialias", "anti_alias");
        o.group("sample_all", [tool](Fields& s) { s.field("allLayers", tool == Tool::PaintBucket ? "paint_bucket" : "magic_wand"); });
        if (tool == Tool::MagicWand) o.field("sampleSize", "magic_wand_sample_size");
        else {
            o.field("opacity", "fill_opacity");
            o.mode("bucket_blend_mode", "bucket_behind", "bucket_clear");
        }
        break;
    case Tool::OutlineFill:
        o.field("shape", "outline_fill_shape", {"freehand", "rectangle", "ellipse"});
        o.field("style", "outline_fill_style", {"fill", "stroke", "fillStroke"});
        o.field("width", "outline_fill_stroke_width");
        o.field("location", "outline_fill_stroke_location", {"inside", "center", "outside"});
        o.field("opacity", "outline_fill_opacity");
        o.field("feather", "outline_fill_feather");
        o.field("newLayer", "outline_fill_new_layer");
        o.field("antialias", "anti_alias");
        o.field("average", "outline_fill_average");
        o.field("allLayers", "outline_fill_all_layers");
        o.mode("outline_fill_blend_mode", "outline_fill_behind", "outline_fill_clear");
        break;
    case Tool::Crop: transferCrop(o); break;
    case Tool::RectMarquee:
    case Tool::EllipseMarquee:
        o.field("style", "marquee_style", {"normal", "fixedRatio", "fixedSize"});
        if (o.local.value("style").toInt() == RectStyle::FixedRatio) {
            o.field("ratioW", "marquee_width");
            o.field("ratioH", "marquee_height");
        } else if (o.local.value("style").toInt() == RectStyle::FixedSize) {
            o.field("sizeW", "marquee_width");
            o.field("sizeH", "marquee_height");
            const QStringList units{"pixels", "inches", "cm", "mm", "points", "picas", "percent"};
            o.field("unitW", "marquee_unit", units);
            if (o.reading && !o.file.value("marquee_height_unit").isString())
                o.local.insert("unitH", o.local.value("unitW", 0));
            else o.field("unitH", "marquee_height_unit", units);
        }
        [[fallthrough]];
    case Tool::MagneticLasso: o.field("feather"); break;
    case Tool::Pen:
        if (o.reading && o.file.contains("vector_mode")) o.local.insert("penShape", o.file.value("vector_mode").toString() == "shape");
        if (!o.reading && o.local.contains("penShape")) o.file.insert("vector_mode", o.local.value("penShape").toBool() ? "shape" : "path");
        break;
    case Tool::Type:
    case Tool::VerticalType:
        o.field("textSize", "type_size");
        o.text("textFamily", "type_font");
        o.text("textStyle", "type_style");
        if (o.reading) {
            // Une couleur absente ou abîmée laisse celle du prochain texte (PhotoCraft #31825)
            const auto color = o.file.value("type_color").toArray();
            if (color.size() == 4 && std::ranges::all_of(color, [](const QJsonValue& v) { return v.isDouble() && std::abs(v.toDouble()) <= 1000; }))
                o.local.insert("textColor", color.toVariantList());
        } else if (o.local.contains("textColor")) {
            o.file.insert("type_color", QJsonArray::fromVariantList(o.local.value("textColor").toList()));
        }
        break;
    case Tool::Rectangle:
    case Tool::EllipseShape:
    case Tool::Polygon:
    case Tool::Line:
    case Tool::CustomShape:
        o.field("shapeMode", "shape_mode", {"shape", "path", "pixels"});
        if (tool == Tool::Rectangle) {
            o.field("radius", "corner_radius");
            // PhotoCraft n'a qu'un rayon. Les quatre rayons restent disponibles pour Imagine.
            if (o.reading && o.file.contains("imagineCornerRadii")) {
                const auto radii = o.file.value("imagineCornerRadii").toArray();
                if (radii.size() != 4 || !std::ranges::all_of(radii, [](const QJsonValue& r) { return r.isDouble(); })) o.valid = false;
                else o.local.insert("radii", radii.toVariantList());
            } else if (!o.reading && o.local.contains("radii")) {
                const auto radii = o.local.value("radii").toList();
                if (radii.size() != 4) { o.valid = false; break; }
                o.file.insert("corner_radius", radii.first().toDouble());
                o.file.insert("imagineCornerRadii", QJsonArray::fromVariantList(radii));
            }
        }
        if (tool == Tool::Polygon) o.field("sides", "polygon_sides");
        if (tool == Tool::Line) {
            o.field("weight", "line_weight");
            o.field("arrowStart", "arrow_start");
            o.field("arrowEnd", "arrow_end");
        }
        break;
    case Tool::Gradient: o.field("gradientType", "gradient_style", {"linear", "radial", "angle", "reflected", "diamond"}); break;
    case Tool::Blur: case Tool::Sharpen: case Tool::Smudge: o.field("strength"); break;
    case Tool::BackgroundEraser: o.field("sampling", "bg_sampling", {"continuous", "once", "backgroundSwatch"}); break;
    default: break;
    }
}

bool transfer(ToolPreset& p, QJsonObject& options, bool reading)
{
    if (reading && options.contains("foreground")) {
        const auto color = options.value("foreground").toArray();
        if (color.size() != 3 && color.size() != 4) return false;
        int channels[4] = {0, 0, 0, 255};
        for (int i = 0; i < color.size(); ++i) {
            if (!color[i].isDouble()) return false;
            channels[i] = static_cast<int>(std::lround(255 * std::clamp(color[i].toDouble(), 0., 1.)));
        }
        p.color = QColor(channels[0], channels[1], channels[2], channels[3]);
    } else if (!reading && p.color) {
        const auto& c = *p.color;
        options.insert("foreground", QJsonArray{c.redF(), c.greenF(), c.blueF(), c.alphaF()});
    }
    if (reading ? options.contains("brush") : p.options.contains("brush")) {
        if (reading && !options.value("brush").isObject()) return false;
        auto settings = p.options.value("brush").toMap();
        auto brush = options.value("brush").toObject();
        Fields b{settings, brush, reading};
        if (!transferBrush(b)) return false;
        if (reading) p.options.insert("brush", settings);
        else options.insert("brush", brush);
    }
    Fields root{p.options, options, reading};
    root.group("toolOptions", [&p](Fields& o) { transferOptions(o, p.tool); });
    return root.valid;
}

} // namespace

static bool isSetFile(const QString& path) { return QFileInfo(path).suffix().compare(QLatin1String("pcpresets"), Qt::CaseInsensitive) == 0; }

// La lecture du dossier donne-t-elle déjà ce fichier, même si son dossier s'écrit autrement (lien) ?
static bool inSetsFolder(const QString& path)
{
    if (!isSetFile(path)) return false;
    const QString parent = QFileInfo(path).absolutePath(), folder = ToolPresetLibrary::setsFolder();
    const QString real = QFileInfo(folder).canonicalFilePath();
    return parent == QFileInfo(folder).absoluteFilePath() || (!real.isEmpty() && QFileInfo(parent).canonicalFilePath() == real);
}

QStringList ToolPresetLibrary::savedSets()
{
    const auto order = [](const QString& path) {
        const auto name = QFileInfo(path).completeBaseName();
        return std::tuple(name.toLower(), name, path);
    };
    // Tous les jeux du dossier, qui que ce soit qui les y ait mis, les mille premiers par nom (PhotoCraft #28404)
    static QStringList known;
    static QString knownFolder;
    const QDir folder(setsFolder());
    if (knownFolder != folder.path()) known.clear();
    knownFolder = folder.path();
    if (!folder.exists()) known.clear();
    else if (folder.isReadable()) { // illisible : la dernière liste reste
        known.clear();
        for (const QFileInfo& file : folder.entryInfoList(QDir::Files | QDir::Hidden, QDir::NoSort))
            if (isSetFile(file.filePath())) known << file.filePath();
        std::ranges::sort(known, {}, order);
        known = known.mid(0, maxFolderSets);
    }
    QStringList paths = known;
    // Et ceux enregistrés ailleurs, tant que leur fichier existe
    for (const QString& path : QSettings().value(QLatin1String(savedKey)).toStringList())
        if (!inSetsFolder(path) && QFileInfo(path).isFile()) paths << path;
    std::ranges::sort(paths, {}, order);
    return paths;
}

QString ToolPresetLibrary::setsFolder() { return appfolders::writable(QStandardPaths::AppDataLocation) + QStringLiteral("/ToolPresets"); }

bool ToolPresetLibrary::saveSet(const QString& path, QString& error) const
{
    error.clear();
    QJsonArray entries;
    qsizetype size = 0;
    for (auto p : presets_) {
        // Dans le panneau, un outil enregistré peut être renommé, mais ses options ne sont pas
        // réécrites. Rendre à PhotoCraft ses réglages d'origine, y compris les fonctions absentes ici.
        auto options = QJsonDocument::fromJson(p.sourceOptions).object();
        if (p.sourceOptions.isEmpty() && !transfer(p, options, false)) {
            error = tr("Impossible d'enregistrer l'outil prédéfini « %1 ».").arg(p.name);
            return false;
        }
        const QJsonObject row{{"name", p.name}, {"tool", catalogTools[static_cast<size_t>(p.tool)].id}, {"options", options}};
        size += QJsonDocument(row).toJson(QJsonDocument::Compact).size();
        if (size > maxFileSize) break;
        entries.append(row);
    }
    const QJsonObject file{{"format", "photocraft-presets"}, {"version", 1}, {"toolPresets", entries}};
    const auto bytes = QJsonDocument(file).toJson(QJsonDocument::Compact);
    if (size > maxFileSize || bytes.size() > maxFileSize) {
        error = tr("Un jeu d'outils ne peut pas dépasser 16 Mio.");
        return false;
    }
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit()) {
        error = out.errorString();
        return false;
    }
    if (inSetsFolder(path)) return true; // la liste le trouve dans le dossier
    QSettings settings;
    auto paths = settings.value(QLatin1String(savedKey)).toStringList();
    const auto absolute = QFileInfo(path).absoluteFilePath();
    paths.removeAll(absolute);
    paths.append(absolute);
    while (paths.size() > maxSavedSets) paths.removeFirst();
    settings.setValue(QLatin1String(savedKey), paths);
    return true;
}

// Identifiant comparé comme dans PhotoCraft (norm) : sans la casse, les espaces, les tirets ni le mot « tool » à la fin
static QString toolKey(const QString& id)
{
    QString key = id.toLower();
    key.remove(u' ').remove(u'_').remove(u'-');
    while (key.endsWith(QLatin1String("tool"))) key.chop(4);
    return key;
}

bool ToolPresetLibrary::loadSet(const QString& path, Mode mode, QString& error, QStringList* skipped)
{
    error.clear();
    QFile in(path);
    if (!in.open(QIODevice::ReadOnly)) { error = in.errorString(); return false; }
    const auto bytes = in.read(maxFileSize + 1);
    if (in.error() != QFileDevice::NoError) { error = in.errorString(); return false; }
    if (bytes.size() > maxFileSize) {
        error = tr("Un jeu d'outils ne peut pas dépasser 16 Mio.");
        return false;
    }
    const auto file = QJsonDocument::fromJson(bytes).object();
    if (file.value("format").toString() != "photocraft-presets" || !file.value("toolPresets").isArray()) {
        error = tr("Ce fichier n'est pas un jeu d'outils prédéfinis.");
        return false;
    }
    const auto entries = file.value("toolPresets").toArray();
    if (entries.isEmpty()) { error = tr("Ce fichier ne contient aucun outil prédéfini."); return false; }
    if (entries.size() > MaxPresets) { error = tr("La bibliothèque est limitée à 1 000 outils prédéfinis."); return false; }
    std::vector<ToolPreset> next;
    QStringList unknown;
    int number = 0;
    for (const auto& entry : entries) {
        ++number;
        const auto row = entry.toObject();
        ToolPreset p;
        p.name = row.value("name").toString().trimmed();
        const auto id = row.value("tool").toString();
        const auto it = std::ranges::find_if(catalogTools, [key = toolKey(id)](const CatalogTool& tool) { return key == toolKey(QString::fromLatin1(tool.id)); });
        auto options = row.value("options").toObject();
        // Un PhotoCraft récent garde ses préférences ainsi pour les anciens, qui refusaient deux fois le même nom (#28405)
        if (const auto mark = options.take("sameNamePreset").toObject(); mark.value("as").toString() == row.value("name").toString() && mark.value("name").isString())
            p.name = mark.value("name").toString().trimmed();
        if (p.name.isEmpty() || p.name.toUcs4().size() > 255 || id.trimmed().isEmpty() || !row.value("options").isObject()) {
            error = tr("L'outil prédéfini n° %1 est invalide ou inconnu.").arg(number);
            return false;
        }
        // PhotoCraft prend le jeu, avec un outil prédéfini qui ne sert pas : ici il est laissé de côté, et nommé
        if (it == std::end(catalogTools)) {
            unknown << p.name;
            continue;
        }
        p.tool = static_cast<Tool>(it - std::begin(catalogTools));
        if (!transfer(p, options, true)) {
            error = tr("Les réglages de l'outil prédéfini « %1 » sont invalides.").arg(p.name);
            return false;
        }
        p.sourceOptions = QJsonDocument(options).toJson(QJsonDocument::Compact);
        next.push_back(std::move(p));
    }
    if (next.empty()) { error = tr("Ce fichier ne contient que des outils inconnus d'Imagine."); return false; }
    if (!installSet(std::move(next), mode, error)) return false;
    if (skipped) *skipped = unknown;
    return true;
}

QString ToolPresetLibrary::setName(Set set)
{
    if (set == Set::PrintSize) return tr("Formats d'impression");
    if (set == Set::TypeSize) return tr("Tailles de texte");
    return {};
}

bool ToolPresetLibrary::resetSet(Mode mode, QString& error, Set set) { return installSet(bundled(set), mode, error); }

// Les mêmes options, à la dernière décimale près
static bool sameOptions(const QVariant& a, const QVariant& b)
{
    if (a.typeId() == QMetaType::QVariantMap && b.typeId() == QMetaType::QVariantMap) {
        const QVariantMap x = a.toMap(), y = b.toMap();
        return x.size() == y.size() && std::ranges::all_of(x.keys(), [&](const QString& key) { return y.contains(key) && sameOptions(x.value(key), y.value(key)); });
    }
    const auto number = [](const QVariant& v) { return v.typeId() == QMetaType::Int || v.typeId() == QMetaType::Double || v.typeId() == QMetaType::Float || v.typeId() == QMetaType::LongLong; };
    if (number(a) && number(b)) return std::abs(a.toDouble() - b.toDouble()) <= 1e-9 * std::max(1.0, std::abs(a.toDouble()));
    return a == b;
}

bool ToolPresetLibrary::isBundled(const ToolPreset& preset)
{
    for (const Set set : {Set::Defaults, Set::PrintSize, Set::TypeSize})
        for (const ToolPreset& p : bundled(set))
            if (p.tool == preset.tool && !preset.color && sameOptions(p.options, preset.options)) return true;
    return false;
}

std::vector<ToolPreset> ToolPresetLibrary::bundled(Set set)
{
    if (set == Set::Defaults) return defaults();
    std::vector<ToolPreset> next;
    if (set == Set::PrintSize) {
        // Le rectangle mémorise les pixels à 300 ppp. Le recadrage garde les dimensions physiques
        // sans résolution imposée, donc suit celle du document (PhotoCraft #19810).
        static constexpr struct {
            const char* name;
            double w, h;
            int unit;
        } sizes[] = {{"4 x 6 in", 4, 6, 1}, {"5 x 7 in", 5, 7, 1}, {"8 x 10 in", 8, 10, 1},
                     {"A3 297 x 420 mm", 297, 420, 3}, {"A4 210 x 297 mm", 210, 297, 3}};
        for (const auto& [name, w, h, unit] : sizes) {
            const double scale = Preferences::unitPixels(unit, 0, 300);
            next.push_back({tr("Sélection %1").arg(QLatin1String(name)), Tool::RectMarquee,
                            {{"style", int(RectStyle::FixedSize)}, {"sizeW", w * scale}, {"sizeH", h * scale},
                             {"unitW", unit}, {"unitH", unit}}, {}});
        }
        for (const auto& [name, w, h, unit] : sizes) {
            CropSettings crop;
            crop.ratio = CropSettings::Size;
            crop.width = {w, unit};
            crop.height = {h, unit};
            next.push_back({tr("Recadrage %1").arg(QLatin1String(name)), Tool::Crop, {{"cropFields", crop.save()}}, {}});
        }
    } else {
        for (const auto& [family, style] : {std::pair{"Inter", "Regular"}, std::pair{"Inter", "Medium"},
                                           std::pair{"Inter", "SemiBold"}, std::pair{"JetBrains Mono", "Regular"}})
            for (int size : {9, 12, 24, 48})
                next.push_back({tr("Texte %1 %2 %3 pt").arg(QLatin1String(family), QLatin1String(style)).arg(size), Tool::Type,
                                {{"textFamily", QString::fromLatin1(family)}, {"textStyle", QString::fromLatin1(style)}, {"textSize", size}}, {}});
    }
    return next;
}

bool ToolPresetLibrary::installSet(std::vector<ToolPreset> next, Mode mode, QString& error)
{
    error.clear();
    const auto keep = mode == Mode::Append ? presets_.size() : 0;
    if (keep + next.size() > MaxPresets) {
        error = tr("La bibliothèque est limitée à 1 000 outils prédéfinis.");
        return false;
    }
    // Ne toucher à la liste courante qu'après la lecture et la validation de toutes les entrées.
    // Chacun garde son nom, même déjà pris (PhotoCraft #28405).
    for (auto& p : next) p.id = ++lastId_;
    if (mode == Mode::Replace) {
        // L'outil prédéfini choisi reste surligné si le nouveau jeu l'a aussi, seul de son espèce
        const auto count = [](const std::vector<ToolPreset>& all, const ToolPreset& p) { return std::ranges::count_if(all, [&](const ToolPreset& o) { return o.same(p); }); };
        for (auto& p : next) {
            const auto old = std::ranges::find_if(presets_, [&](const ToolPreset& o) { return o.same(p); });
            if (old != presets_.end() && count(presets_, p) == 1 && count(next, p) == 1) p.id = old->id;
        }
        presets_.clear();
    }
    std::ranges::move(next, std::back_inserter(presets_));
    sort();
    save();
    emit changed();
    return true;
}

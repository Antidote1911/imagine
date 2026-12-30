#include "info.h"

#include "core/adjust.h"
#include "core/camerasettings.h"
#include "core/dynamicmask.h"
#include "core/filter.h"
#include "core/filterlayer.h"
#include "core/geometry.h"
#include "core/propertylink.h"
#include "core/smartobject.h"
#include "core/textlayer.h"
#include "mainwindow.h"
#include "textrender.h"

#include <QFileInfo>

#include <charconv>
#include <cmath>
#include <map>

namespace cli {

namespace {

using img::json::Value;
using Array = Value::Array;
using Object = Value::Object;

// La plus courte écriture d'un float (0,7 et non 0,699999988)
Value num(float f)
{
    char text[64];
    const auto end = std::to_chars(text, text + sizeof text, f).ptr;
    double d = f;
    std::from_chars(text, end, d);
    return Value(d);
}
Value rounded(double v, int decimals)
{
    const double k = std::pow(10.0, decimals);
    return Value(std::round(v * k) / k);
}
Value whole(uint64_t v) { return Value(static_cast<double>(v)); }
// Dispersion : la carte prise dans le document, sous le nom que lui donne la commande
void setDisplaceMap(Value& to, const std::optional<img::DisplaceLink>& link)
{
    if (link && link->source == img::DisplaceLink::Source::Layer) to.set("mapLayer", whole(link->layer));
    if (link && link->source == img::DisplaceLink::Source::Below) to.set("mapBelow", true);
}
Value rect(const img::Rect& r) { return Value::array({r.x, r.y, r.w, r.h}); }
Value point(double x, double y) { return Value::array({x, y}); }
Value rgb(const std::array<float, 3>& c) { return Value::array({num(c[0]), num(c[1]), num(c[2])}); }
Value hex(const std::array<float, 3>& c)
{
    const auto byte = [](float v) { return static_cast<int>(std::lround(std::clamp(v, 0.f, 1.f) * 255)); };
    return Value(QStringLiteral("#%1%2%3").arg(byte(c[0]), 2, 16, QLatin1Char('0')).arg(byte(c[1]), 2, 16, QLatin1Char('0')).arg(byte(c[2]), 2, 16, QLatin1Char('0')).toStdString());
}
template <size_t N> const char* named(const char* const (&names)[N], size_t i) { return i < N ? names[i] : ""; }

const char* modeName(img::ColorMode m)
{
    using M = img::ColorMode;
    switch (m) {
    case M::Bitmap: return "Bitmap";
    case M::Grayscale: return "Grayscale";
    case M::Indexed: return "Indexed";
    case M::Rgb: return "Rgb";
    case M::Cmyk: return "Cmyk";
    case M::Lab: return "Lab";
    case M::Multichannel: return "Multichannel";
    case M::Duotone: return "Duotone";
    }
    return "Rgb";
}
int depthBits(const img::Document& doc)
{
    if (doc.color.format.mode == img::ColorMode::Bitmap) return 1;
    return doc.color.format.sample == img::SampleType::F32 ? 32 : doc.color.format.sample == img::SampleType::U16 ? 16 : 8;
}

const char* blendName(img::BlendMode m)
{
    static const char* const names[] = {"Normal", "Multiply", "Screen", "Overlay", "Darken", "Lighten", "Color Dodge", "Color Burn", "Hard Light", "Soft Light",
                                        "Difference", "Exclusion", "Linear Dodge (Add)", "Pass Through", "Dissolve", "Linear Burn", "Darker Color", "Lighter Color",
                                        "Vivid Light", "Linear Light", "Pin Light", "Hard Mix", "Subtract", "Divide", "Hue", "Saturation", "Color", "Luminosity",
                                        "Behind", "Clear", "Reflect", "Glow", "Negation", "XOR", "Color Burn (Paint.NET)", "Color Dodge (Paint.NET)"};
    static_assert(std::size(names) == static_cast<size_t>(img::BlendMode::Count));
    return named(names, static_cast<size_t>(m));
}
const char* effectId(img::FxKind k)
{
    static const char* const names[] = {"Drop Shadow", "Inner Shadow", "Outer Glow", "Inner Glow", "Stroke", "Color Overlay", "Gradient Overlay", "Pattern Overlay", "Satin", "Bevel & Emboss"};
    static_assert(std::size(names) == static_cast<size_t>(img::FxKind::Count));
    return named(names, static_cast<size_t>(k));
}
const char* layerKind(const img::Layer& l)
{
    return l.group ? "Group" : l.adjustment ? "Adjustment" : l.filterLayer ? "Filter" : l.text ? "Type" : l.smart ? "Smart Object" : l.shape ? "Shape" : l.fill ? "Fill" : "Pixel";
}

// Les réglages d'un calque de réglage, sous les noms et dans les unités des commandes de PhotoCraft (adjust_params.rs)
const char* adjustmentKind(img::Adjustment::Kind k)
{
    using K = img::Adjustment::Kind;
    switch (k) {
    case K::Invert: return "invert";
    case K::Desaturate: return "desaturate";
    case K::Posterize: return "posterize";
    case K::Threshold: return "threshold";
    case K::BrightnessContrast: return "brightnessContrast";
    case K::Exposure: return "exposure";
    case K::HueSaturation: return "hueSaturation";
    case K::Levels: return "levels";
    case K::Curves: return "curves";
    case K::Vibrance: return "vibrance";
    case K::ColorBalance: return "colorBalance";
    case K::BlackWhite: return "blackWhite";
    case K::PhotoFilter: return "photoFilter";
    case K::ChannelMixer: return "channelMixer";
    case K::GradientMap: return "gradientMap";
    case K::SelectiveColor: return "selectiveColor";
    case K::ColorLookup: return "colorLookup";
    case K::ReplaceColor: return "replaceColor";
    case K::ClarityDehaze: return "clarityDehaze";
    case K::Grain: return "grain";
    case K::Light: return "light";
    case K::CameraRaw: return "rawDevelop";
    }
    return "invert";
}
const char* const kHues[] = {"reds", "yellows", "greens", "cyans", "blues", "magentas", "whites", "neutrals", "blacks"};

// Les réglages d'un calque Développement RAW, sous les noms qui les posent ; ceux qui sont neutres manquent
Value developParams(const img::Adjustment& a)
{
    Value p = Value::object();
    if (!a.develop) return p;
    img::CameraRaw now = *a.develop, neutral;
    const auto fields = img::crFields(now), base = img::crFields(neutral);
    const auto changed = [&](std::string_view prefix) {
        for (size_t i = 0; i < fields.size(); ++i)
            if (fields[i].name.starts_with(prefix) && *fields[i].value != *base[i].value) return true;
        return false;
    };
    const auto list = [&](const char* name, const auto& values, std::string_view prefix) {
        if (!changed(prefix)) return;
        Value v = Value::array();
        for (const float x : values) v.items().push_back(num(x));
        p.set(name, v);
    };
    const std::string_view parts[] = {"curveSplit", "calibrationHue", "calibrationSat", "hslHue", "hslSat", "hslLum", "gradeShadows", "gradeMidtones", "gradeHighlights", "gradeGlobal", "encodingGamma"};
    for (size_t i = 0; i < fields.size(); ++i)
        if (*fields[i].value != *base[i].value && std::ranges::none_of(parts, [&](std::string_view part) { return fields[i].name.starts_with(part); }))
            p.set(fields[i].name, num(*fields[i].value));
    list("curveSplits", now.curveSplits, "curveSplit");
    list("hslHue", now.hslHue, "hslHue");
    list("hslSat", now.hslSat, "hslSat");
    list("hslLum", now.hslLum, "hslLum");
    list("calibrationHue", now.calibrationHue, "calibrationHue");
    list("calibrationSat", now.calibrationSat, "calibrationSat");
    for (const auto& [name, wheel] : {std::pair{"gradeShadows", &now.gradeShadows}, {"gradeMidtones", &now.gradeMidtones}, {"gradeHighlights", &now.gradeHighlights}, {"gradeGlobal", &now.gradeGlobal}}) {
        if (!changed(name)) continue;
        Value v = Value::object();
        v.set("hue", num(wheel->hue));
        v.set("sat", num(wheel->sat));
        v.set("lum", num(wheel->lum));
        p.set(name, v);
    }
    for (const img::CrCurve& c : img::crCurves(now)) {
        if (c.points->empty()) continue;
        Value v = Value::array();
        for (const auto& q : *c.points) {
            Value point = Value::array();
            point.items().push_back(num(q[0]));
            point.items().push_back(num(q[1]));
            v.items().push_back(point);
        }
        p.set(std::string(c.name), v);
    }
    static constexpr const char* styles[] = {"highlightPriority", "colorPriority", "paintOverlay"};
    if (now.vignetteStyle != neutral.vignetteStyle) p.set("vignetteStyle", styles[static_cast<size_t>(now.vignetteStyle)]);
    if (a.needsGrainSeed()) p.set("seed", static_cast<double>(static_cast<uint32_t>(a.grainSeed)));
    return p;
}

Value adjustmentParams(const img::Adjustment& a)
{
    using K = img::Adjustment::Kind;
    using Space = img::Adjustment::ToneSpace;
    Value p = Value::object();
    static const char* const rgbNames[] = {"red", "green", "blue", "black"};
    static const char* const inkNames[] = {"cyan", "magenta", "yellow", "black"};
    const auto channel = [&](size_t i) { return a.toneSpace == Space::Cmyk ? inkNames[i] : rgbNames[i]; };
    switch (a.kind) {
    case K::Invert:
    case K::Desaturate: break;
    case K::Posterize: p.set("levels", a.levels); break;
    case K::Threshold: p.set("level", a.threshold); break;
    case K::BrightnessContrast:
        p.set("brightness", num(a.brightness));
        p.set("contrast", num(a.contrast));
        p.set("legacy", a.legacy);
        break;
    case K::Exposure:
        p.set("exposure", num(a.exposure));
        p.set("offset", num(a.offset));
        p.set("gamma", num(a.gamma));
        break;
    case K::Vibrance:
        p.set("vibrance", num(a.vibrance));
        p.set("saturation", num(a.vibranceSaturation));
        p.set("temperature", num(a.temperature));
        p.set("tint", num(a.tint));
        p.set("useLegacy", a.legacy);
        break;
    case K::HueSaturation: {
        const auto set = [](float h, float s, float l) {
            Value v = Value::object();
            v.set("hue", num(h));
            v.set("saturation", num(s));
            v.set("lightness", num(l));
            return v;
        };
        p = set(a.hue, a.saturation, a.lightness);
        p.set("colorize", a.colorize);
        p.set(a.colorize ? "colorizeValues" : "masterValues", set(a.hue, a.saturation, a.lightness));
        if (a.hueHidden) p.set(a.colorize ? "masterValues" : "colorizeValues", set((*a.hueHidden)[0], (*a.hueHidden)[1], (*a.hueHidden)[2]));
        for (size_t i = 0; i < a.ranges.size(); ++i) {
            const img::HueRange& r = a.ranges[i];
            Value v = set(r.hue, r.saturation, r.lightness);
            v.set("range", Value::array({num(r.bounds[0]), num(r.bounds[1]), num(r.bounds[2]), num(r.bounds[3])}));
            p.set(kHues[i], v);
        }
        break;
    }
    case K::Levels: {
        const auto set = [](const img::LevelsChannel& c) {
            Value v = Value::object();
            v.set("inBlack", rounded(c.inBlack * 255.0, 3));
            v.set("inWhite", rounded(c.inWhite * 255.0, 3));
            v.set("gamma", num(c.gamma));
            v.set("outBlack", rounded(c.outBlack * 255.0, 3));
            v.set("outWhite", rounded(c.outWhite * 255.0, 3));
            return v;
        };
        if (a.toneSpace == Space::Lab) { // le composite est la clarté
            p = set(a.levelsChannels[0]);
            p.set("lightness", set(a.levelsChannels[0]));
            p.set("a", set(a.levelsChannels[1]));
            p.set("b", set(a.levelsChannels[2]));
            break;
        }
        p = set(a.levelsMaster);
        for (size_t i = 0; i < 3; ++i) p.set(channel(i), set(a.levelsChannels[i]));
        if (a.toneSpace == Space::Cmyk) p.set("black", set(a.levelsBlack));
        break;
    }
    case K::Curves: {
        const auto set = [](const img::CurvePoints& c) {
            Array out;
            for (const auto& [in, to] : c) out.push_back(Value::array({rounded(in * 255.0, 3), rounded(to * 255.0, 3)}));
            if (out.empty()) out = {Value::array({0, 0}), Value::array({255, 255})};
            return Value::array(std::move(out));
        };
        if (a.toneSpace == Space::Lab) {
            p.set("points", set(a.curveChannels[0]));
            p.set("a", set(a.curveChannels[1]));
            p.set("b", set(a.curveChannels[2]));
        } else {
            p.set("points", set(a.curveMaster));
            for (size_t i = 0; i < 3; ++i) p.set(channel(i), set(a.curveChannels[i]));
            if (a.toneSpace == Space::Cmyk) p.set("black", set(a.curveBlack));
        }
        if (a.curvePencil) p.set("pencil", true);
        break;
    }
    case K::ColorBalance: {
        static const char* const tones[] = {"shadows", "midtones", "highlights"};
        for (size_t i = 0; i < 3; ++i) p.set(tones[i], rgb(a.balance[i]));
        p.set("preserveLuminosity", a.preserveLuminosity);
        break;
    }
    case K::BlackWhite:
        for (size_t i = 0; i < 6; ++i) p.set(kHues[i], num(a.bwWeights[i]));
        p.set("tint", a.bwTint);
        p.set("tintColor", hex(a.tintColor));
        break;
    case K::PhotoFilter:
        p.set("color", hex(a.filterColor));
        p.set("density", rounded(a.density * 100.0, 1));
        p.set("preserveLuminosity", a.preserveLuminosity);
        break;
    case K::ChannelMixer: {
        p.set("monochrome", a.monochrome);
        const auto row = [](const auto& values) {
            Array out;
            for (float v : values) out.push_back(rounded(v * 100.0, 1));
            return Value::array(std::move(out));
        };
        if (a.toneSpace == Space::Cmyk)
            for (size_t i = 0; i < 4; ++i) p.set(inkNames[i], row(a.inkMixer[i]));
        else {
            for (size_t i = 0; i < 3; ++i) p.set(rgbNames[i], row(a.mixer[i]));
            if (a.monochrome) p.set("gray", row(a.mixer[0]));
        }
        break;
    }
    case K::GradientMap: {
        Array stops;
        for (const auto& [t, c] : a.gradientStops) stops.push_back(Value::array({num(t), hex(c)}));
        p.set("stops", Value::array(std::move(stops)));
        p.set("reverse", a.reverse);
        p.set("dither", a.dither);
        break;
    }
    case K::SelectiveColor:
        p.set("method", a.relative ? "relative" : "absolute");
        for (size_t i = 0; i < a.selective.size(); ++i) {
            const auto& s = a.selective[i];
            p.set(kHues[i], Value::array({num(s[0]), num(s[1]), num(s[2]), num(s[3])}));
        }
        break;
    case K::ColorLookup:
        if (!a.lutName.empty()) p.set("name", a.lutName);
        p.set("interpolation", a.tetrahedral ? "tetrahedral" : "trilinear");
        p.set("dither", a.dither);
        break;
    case K::ReplaceColor:
        p.set("color", hex(a.replaceColor));
        p.set("fuzziness", num(a.fuzziness));
        p.set("hue", num(a.hue));
        p.set("saturation", num(a.saturation));
        p.set("lightness", num(a.lightness));
        break;
    case K::ClarityDehaze:
        p.set("clarity", num(a.clarity));
        p.set("dehaze", num(a.dehaze));
        break;
    case K::Grain:
        p.set("amount", num(a.grainAmount));
        p.set("size", num(a.grainSize));
        p.set("roughness", num(a.grainRoughness));
        p.set("seed", a.grainSeed);
        break;
    case K::Light:
        p.set("exposure", num(a.exposure));
        p.set("contrast", num(a.contrast));
        p.set("highlights", num(a.highlights));
        p.set("shadows", num(a.shadows));
        p.set("whites", num(a.whites));
        p.set("blacks", num(a.blacks));
        break;
    case K::CameraRaw: return developParams(a);
    }
    return p;
}

Value effectData(const img::Effect& e)
{
    Value v = Value::object();
    v.set("kind", effectId(e.kind));
    v.set("enabled", e.enabled);
    v.set("blend", blendName(e.blend));
    v.set("opacity", num(e.opacity));
    v.set("color", rgb(e.color));
    v.set("angle", num(e.angle));
    v.set("altitude", num(e.altitude));
    v.set("useGlobalLight", e.globalLight);
    v.set("distance", num(e.distance));
    v.set("spread", num(e.spread));
    v.set("size", num(e.size));
    v.set("antiAlias", e.antiAlias);
    v.set("noise", num(e.noise));
    switch (e.kind) {
    case img::FxKind::DropShadow: v.set("layerKnocksOut", e.knocksOut); break;
    case img::FxKind::OuterGlow:
    case img::FxKind::InnerGlow:
        v.set("precise", e.precise);
        v.set("range", num(e.range));
        v.set("jitter", num(e.jitter));
        if (e.kind == img::FxKind::InnerGlow) v.set("center", e.center);
        break;
    case img::FxKind::Stroke: {
        static const char* const places[] = {"outside", "inside", "center"};
        v.set("position", named(places, static_cast<size_t>(e.position)));
        break;
    }
    case img::FxKind::PatternOverlay:
        v.set("scale", num(e.patternScale));
        v.set("patternAngle", num(e.patternAngle));
        v.set("link", e.link);
        v.set("phase", point(e.phaseX, e.phaseY));
        break;
    case img::FxKind::Satin: v.set("invert", e.invert); break;
    case img::FxKind::BevelEmboss: {
        static const char* const styles[] = {"outerBevel", "innerBevel", "emboss", "pillowEmboss", "strokeEmboss"};
        static const char* const techniques[] = {"smooth", "chiselHard", "chiselSoft"};
        v.set("style", named(styles, static_cast<size_t>(e.style)));
        v.set("technique", named(techniques, static_cast<size_t>(e.technique)));
        v.set("depth", num(e.depth));
        v.set("up", e.up);
        v.set("soften", num(e.soften));
        v.set("shadowBlend", blendName(e.shadowBlend));
        v.set("shadowOpacity", num(e.shadowOpacity));
        v.set("shadowColor", rgb(e.shadowColor));
        break;
    }
    default: break;
    }
    if (e.fill != img::FxFill::Color || e.kind == img::FxKind::GradientOverlay) {
        v.set("fill", e.kind == img::FxKind::GradientOverlay || e.fill == img::FxFill::Gradient ? "gradient" : "pattern");
        Array stops;
        for (const auto& [t, c] : e.gradient.stops) stops.push_back(Value::array({num(t), hex(c)}));
        v.set("stops", Value::array(std::move(stops)));
    }
    return v;
}

// Longueurs en points à la résolution du document, comme les panneaux ; la zone de césure reste en pixels
Value textDetail(img::TextContent t, Value v, double points)
{
    t.scaleLengths(points);
    static const char* const smoothing[] = {"None", "Sharp", "Crisp", "Strong", "Smooth", "WindowsLcd", "Windows"};
    v.set("antialias", named(smoothing, static_cast<size_t>(t.antialias)));
    v.set("fractionalWidths", t.fractionalWidths);
    Array runs;
    const std::vector<img::CharRun> all = t.charRuns();
    for (size_t i = 0; i < all.size(); ++i) {
        const img::CharStyle& s = all[i].style;
        const size_t end = i + 1 < all.size() ? all[i + 1].start : t.text.size();
        Value r = Value::object();
        r.set("start", whole(all[i].start)); // en octets UTF-8
        r.set("len", whole(end - std::min(end, all[i].start)));
        r.set("font", s.family);
        r.set("style", s.style);
        r.set("sizePt", num(s.size));
        r.set("color", rgb(s.color));
        r.set("leading", s.leading > 0 ? num(s.leading) : Value());
        r.set("tracking", s.tracking);
        if (s.tsume != 0) r.set("tsume", num(s.tsume));
        r.set("horizontalScale", num(s.hscale));
        r.set("verticalScale", num(s.vscale));
        r.set("baselineShift", num(s.baselineShift));
        static const std::pair<img::CharStyle::Style, const char*> flags[] = {
            {img::CharStyle::FauxBold, "fauxBold"}, {img::CharStyle::FauxItalic, "fauxItalic"}, {img::CharStyle::AllCaps, "allCaps"}, {img::CharStyle::SmallCaps, "smallCaps"},
            {img::CharStyle::Superscript, "superscript"}, {img::CharStyle::Subscript, "subscript"}, {img::CharStyle::Underline, "underline"}, {img::CharStyle::Strikethrough, "strikethrough"}};
        for (const auto& [flag, name] : flags) r.set(name, s.has(flag));
        if (!s.language.empty()) r.set("language", s.language);
        runs.push_back(std::move(r));
    }
    v.set("runs", Value::array(std::move(runs)));
    Array paragraphs;
    for (const img::ParaStyle& s : t.paraStyles()) {
        static const char* const aligns[] = {"left", "center", "right"};
        static const char* const justifies[] = {"none", "lastLeft", "lastCenter", "lastRight", "all"};
        Value r = Value::object();
        r.set("align", named(aligns, static_cast<size_t>(s.align)));
        r.set("justify", named(justifies, static_cast<size_t>(s.justify)));
        r.set("indentLeft", num(s.indentLeft));
        r.set("indentRight", num(s.indentRight));
        r.set("indentFirst", num(s.indentFirst));
        r.set("spaceBefore", num(s.spaceBefore));
        r.set("spaceAfter", num(s.spaceAfter));
        r.set("hyphenate", s.hyphenate);
        r.set("hangingPunctuation", s.hangingPunctuation);
        Value h = Value::object();
        h.set("wordSize", s.hyphenation.wordSize);
        h.set("afterFirst", s.hyphenation.afterFirst);
        h.set("beforeLast", s.hyphenation.beforeLast);
        h.set("limit", s.hyphenation.limit);
        h.set("zone", num(s.hyphenation.zone));
        h.set("capitalized", s.hyphenation.capitalized);
        r.set("hyphenation", std::move(h));
        // En pourcentages, comme la boîte Justification
        for (const auto& [name, range] : {std::pair{"wordSpacing", s.spacing.word}, {"letterSpacing", s.spacing.letter}, {"glyphScaling", s.spacing.glyph}}) {
            Value o = Value::object();
            o.set("minimum", num(range.least * 100));
            o.set("desired", num(range.ideal * 100));
            o.set("maximum", num(range.most * 100));
            r.set(name, std::move(o));
        }
        paragraphs.push_back(std::move(r));
    }
    v.set("paragraphs", Value::array(std::move(paragraphs)));
    if (Value cut = cutTextReport(t); !cut.isNull()) v.set("textCut", std::move(cut));
    return v;
}

Value masks(const img::LayerMask& first)
{
    static const char* const ops[] = {"add", "subtract", "intersect", "exclude"};
    static const char* const kinds[] = {"luminosity", "hue", "frequencyBand"};
    static const char* const sources[] = {"layer", "below"};
    std::vector<Value> out;
    first.each([&](const img::LayerMask& m) {
        Value v = Value::object();
        v.set("name", m.name.empty() ? Value() : Value(m.name));
        v.set("operation", named(ops, static_cast<size_t>(m.op)));
        v.set("enabled", m.enabled);
        v.set("inverted", m.inverted);
        v.set("linked", m.linked);
        v.set("density", rounded(m.density, 4));
        v.set("feather", rounded(m.feather, 4));
        v.set("dynamic", m.dynamic ? named(kinds, static_cast<size_t>(m.dynamic->kind)) : Value());
        if (m.dynamic) v.set("source", named(sources, static_cast<size_t>(m.dynamic->source)));
        out.push_back(std::move(v));
    });
    return Value::array(std::move(out));
}

struct Tree {
    const img::Document& doc;
    bool detail;
    std::map<uint64_t, int> instances; // contenus d'objets dynamiques

    Value layer(int i) const
    {
        const img::Layer& l = doc.layer(i);
        static const char* const labels[] = {"none", "red", "orange", "yellow", "green", "seafoam", "blue", "indigo", "magenta", "fuchsia", "violet", "gray"};
        Value v = Value::object();
        v.set("id", whole(l.uid));
        v.set("name", l.name);
        v.set("kind", layerKind(l));
        v.set("visible", l.visible);
        v.set("labelColor", named(labels, l.color));
        v.set("opacity", rounded(l.opacity / 255.0, 4));
        v.set("fill", rounded(l.fillOpacity / 255.0, 4));
        v.set("blend", blendName(l.blend));
        v.set("clipped", l.clipped);
        v.set("hasMask", l.mask.has_value());
        v.set("hasVectorMask", l.vmask.has_value());
        // Masques composés ou dynamiques, propres à Imagine : absent pour un masque ordinaire
        if (l.mask && (l.mask->count() > 1 || l.mask->inverted || l.mask->dynamic || l.mask->op != img::MaskOp::Intersect)) v.set("masks", masks(*l.mask));
        v.set("vectorMaskEnabled", l.vmask ? Value(l.vmask->enabled) : Value());
        v.set("bounds", l.hasPixels() ? rect(img::contentBounds(l)) : Value());
        v.set("selected", doc.isSelected(i) && doc.hasActive());
        v.set("linkGroup", l.link ? Value(static_cast<double>(l.link)) : Value());
        if (l.shared) { // propre à Imagine : absent sans lien
            static constexpr std::pair<uint16_t, const char*> parts[] = {{img::SharePixels, "pixels"}, {img::ShareTransform, "transform"}, {img::ShareOpacity, "opacity"},
                                                                         {img::ShareBlend, "blend"}, {img::ShareSettings, "settings"}, {img::ShareFilters, "smartFilters"},
                                                                         {img::ShareFilterMask, "smartFilterMask"}, {img::ShareStyle, "style"}, {img::ShareMasks, "masks"}};
            Value shared = Value::array();
            for (const auto& [bit, name] : parts)
                if (l.shared.parts & bit) shared.items().push_back(name);
            Value link = Value::object();
            link.set("group", static_cast<double>(l.shared.group));
            link.set("properties", std::move(shared));
            v.set("propertyLink", std::move(link));
        }
        v.set("hasXmp", false); // Imagine garde l'XMP d'un calque dans ses blocs PSD, sans le lire
        if (l.group) {
            v.set("children", children(i));
            v.set("expanded", l.expanded);
            if (l.artboard) {
                static const char* const grounds[] = {"white", "black", "transparent", "custom"};
                Value a = Value::object();
                a.set("rect", rect(l.artboard->rect));
                a.set("background", named(grounds, static_cast<size_t>(l.artboard->background)));
                v.set("artboard", a);
            }
        } else if (l.adjustment) {
            Value a = Value::object();
            a.set("kind", adjustmentKind(l.adjustment->kind));
            a.set("params", adjustmentParams(*l.adjustment));
            v.set("adjustment", a);
        } else if (l.filterLayer) {
            Value f = Value::object(), values = Value::array();
            f.set("command", MainWindow::filterLayerCommand(l.filterLayer->kind).toStdString());
            for (float x : l.filterLayer->params) values.items().push_back(num(x));
            for (float x : l.filterLayer->more) values.items().push_back(num(x));
            f.set("params", values); // les champs de sa boîte, dans l'ordre
            if (l.filterLayer->displacement) setDisplaceMap(f, l.filterLayer->displacement->link);
            else if (l.filterLayer->kind == img::FilterLayer::Kind::Displace) f.set("mapBelow", true);
            v.set("filterLayer", f);
        } else if (l.smart) {
            const img::SmartObject& s = *l.smart;
            Value filters = Value::array();
            for (const img::SmartFilter& f : s.filters) {
                Value one = Value::object(), values = Value::array();
                one.set("command", f.command);
                for (const std::string& x : f.values) values.items().push_back(Value(x));
                one.set("params", values);
                if (f.displacement) setDisplaceMap(one, f.displacement->link);
                one.set("visible", f.visible);
                one.set("opacity", rounded(f.opacity / 255.0, 4));
                one.set("blend", blendName(f.blend));
                filters.items().push_back(std::move(one));
            }
            v.set("smartFilters", filters);
            v.set("smartFiltersEnabled", s.filtersEnabled);
            Value source = Value::object(), contents = Value::object();
            source.set("kind", s.linked() ? "linked" : "embedded");
            source.set(s.linked() ? "path" : "fileName", s.linked() ? s.linkedPath : s.fileName);
            v.set("smartSource", source);
            contents.set("id", whole(s.contentsId));
            contents.set("instances", instances.at(s.contentsId));
            v.set("smartContents", contents);
        } else if (l.text) {
            Value t = Value::object();
            t.set("text", l.text->text);
            t.set("font", l.text->family);
            const double points = img::pointsPerPixel(doc.resolution);
            t.set("sizePt", num(l.text->size * points));
            v.set("text", detail ? textDetail(*l.text, t, points) : t);
        }
        const img::AdvancedBlending& b = l.advanced;
        if (b.excluded) {
            Value c = Value::array();
            for (int k = 0; k < 4; ++k) c.items().push_back(Value((b.excluded & (1 << k)) == 0));
            v.set("channels", c);
        }
        img::AdvancedBlending switches = b;
        switches.excluded = 0;
        switches.blendIf = {};
        switches.curves = {};
        if (!switches.isDefault()) {
            static const char* const knockouts[] = {"none", "shallow", "deep"};
            Value a = Value::object();
            a.set("knockout", named(knockouts, b.knockout));
            a.set("blendInteriorEffects", b.blendInterior);
            a.set("blendClippedLayers", b.blendClipped);
            a.set("transparencyShapesLayer", b.transparencyShapes);
            a.set("layerMaskHidesEffects", b.maskHidesEffects);
            a.set("vectorMaskHidesEffects", b.vmaskHidesEffects);
            v.set("advancedBlending", a);
        }
        Value ranges = Value::array();
        for (size_t k = 0; k < b.blendIf.size(); ++k) {
            if (b.blendIf[k][0].full() && b.blendIf[k][1].full()) continue;
            const auto bytes = [](const img::BlendRange& r) { return Value::array({r.black[0], r.black[1], r.white[0], r.white[1]}); };
            Value r = Value::object();
            r.set("channel", static_cast<int>(k));
            r.set("thisLayer", bytes(b.blendIf[k][0]));
            r.set("underlying", bytes(b.blendIf[k][1]));
            ranges.items().push_back(std::move(r));
        }
        if (!ranges.items().empty()) v.set("blendIf", ranges);
        if (b.curves) {
            Value curves = Value::array();
            for (size_t k = 0; k < img::BlendCurveSet::kChannels; ++k)
                for (size_t side = 0; side < 2; ++side) {
                    const img::BlendCurve& curve = b.curves.set().curves[k][side];
                    if (curve.points.empty()) continue;
                    Value points = Value::array(), one = Value::object();
                    for (const auto& [in, out] : curve.points) points.items().push_back(Value::array({num(in), num(out)}));
                    one.set("channel", static_cast<int>(k));
                    one.set("source", side == img::BlendCurveSet::ThisLayer ? "thisLayer" : "underlying");
                    one.set("linear", curve.linear);
                    one.set("points", points);
                    curves.items().push_back(std::move(one));
                }
            v.set("blendCurves", curves);
        }
        if (l.style && !l.style->items.empty()) {
            Value fx = Value::object(), items = Value::array(), data = Value::array();
            for (const img::Effect& e : l.style->items) {
                Value one = Value::object();
                one.set("kind", effectId(e.kind));
                one.set("enabled", e.enabled);
                items.items().push_back(std::move(one));
                if (detail) data.items().push_back(effectData(e));
            }
            fx.set("enabled", l.style->enabled);
            fx.set("items", items);
            if (detail) fx.set("data", data);
            v.set("effects", fx);
        }
        if (img::isVideo(l)) {
            Value video = Value::object(), source("blank");
            if (!l.video->path.empty()) {
                source = Value::object();
                source.set("file", l.video->path);
            }
            video.set("frames", l.video->count());
            video.set("fps", num(l.video->fps));
            video.set("showAltered", l.video->showAltered);
            if (l.video->start) video.set("start", l.video->start);
            video.set("source", source);
            v.set("video", video);
        }
        return v;
    }

    Value children(int group) const
    {
        Value out = Value::array();
        const std::vector<int> all = doc.childrenOf(group);
        for (auto it = all.rbegin(); it != all.rend(); ++it) out.items().push_back(layer(*it));
        return out;
    }
};

Value channels(const img::Document& doc)
{
    using M = img::ColorMode;
    const M mode = doc.color.format.mode;
    std::vector<const char*> names{"Red", "Green", "Blue"};
    const char* composite = "RGB";
    if (mode == M::Cmyk) names = {"Cyan", "Magenta", "Yellow", "Black"}, composite = "CMYK";
    else if (mode == M::Lab) names = {"Lightness", "a", "b"}, composite = "Lab";
    else if (mode == M::Indexed) names = {"Index"}, composite = "Index";
    else if (mode == M::Multichannel) names.clear(), composite = "Multichannel";
    else if (mode != M::Rgb) names = {"Gray"}, composite = mode == M::Bitmap ? "Bitmap" : mode == M::Duotone ? "Duotone" : "Gray";
    Value v = Value::object(), colors = Value::array(), alpha = Value::array(), quick;
    for (size_t i = 0; i < names.size(); ++i) {
        Value c = Value::object();
        c.set("name", names[i]);
        c.set("visible", static_cast<bool>(doc.colorShown[i]));
        colors.items().push_back(std::move(c));
    }
    int index = 0;
    for (const img::AlphaChannel& c : doc.channels) {
        Value one = Value::object();
        if (!c.quickMask) {
            one.set("index", index++);
            one.set("name", c.name);
        }
        one.set("visible", c.visible);
        if (!c.quickMask) {
            Value spot;
            if (c.spot) {
                spot = Value::object();
                spot.set("color", rgb(c.color));
                spot.set("solidity", num(c.opacity));
            }
            one.set("spot", spot);
        }
        one.set("color", rgb(c.color));
        one.set("opacity", num(c.opacity));
        one.set("indicates", c.selectedAreas ? "selectedAreas" : "maskedAreas");
        if (c.quickMask) quick = std::move(one);
        else alpha.items().push_back(std::move(one));
    }
    v.set("composite", composite);
    v.set("colors", colors);
    v.set("alpha", alpha);
    v.set("quickMask", quick);
    v.set("target", "composite");
    v.set("selectedColors", Value());
    v.set("compositeVisible", img::allColorsShown(doc));
    v.set("layerMaskView", Value());
    return v;
}

void indent(std::string& out, const Value& v, int level)
{
    const std::string inner(static_cast<size_t>(level + 1) * 2, ' '), outer(static_cast<size_t>(level) * 2, ' ');
    if (v.isArray() && !v.items().empty()) {
        out += "[\n";
        for (size_t i = 0; i < v.items().size(); ++i) {
            out += inner;
            indent(out, v.items()[i], level + 1);
            out += i + 1 < v.items().size() ? ",\n" : "\n";
        }
        out += outer + "]";
    } else if (v.isObject() && !v.members().empty()) {
        out += "{\n";
        for (size_t i = 0; i < v.members().size(); ++i) {
            out += inner + Value(v.members()[i].first).dump() + ": ";
            indent(out, v.members()[i].second, level + 1);
            out += i + 1 < v.members().size() ? ",\n" : "\n";
        }
        out += outer + "}";
    } else {
        out += v.dump();
    }
}

} // namespace

std::optional<img::BlendMode> blendModeNamed(const QString& name)
{
    const auto plain = [](QString s) {
        s = s.toLower();
        s.removeIf([](QChar c) { return c.isSpace() || QStringLiteral("_-()").contains(c); });
        return s;
    };
    const QString wanted = plain(name);
    if (wanted == QLatin1String("lineardodge")) return img::BlendMode::Add;
    for (int m = 0; m < static_cast<int>(img::BlendMode::Count); ++m)
        if (plain(QLatin1String(blendName(static_cast<img::BlendMode>(m)))) == wanted) return static_cast<img::BlendMode>(m);
    return std::nullopt;
}

Value describe(const img::Document& doc, const QString& path, bool detail, const QString& title)
{
    Tree tree{doc, detail, {}};
    for (const img::Layer& l : doc.layers())
        if (l.smart) ++tree.instances[l.smart->contentsId];
    const std::string name = (path.isEmpty() ? title : QFileInfo(path).fileName()).toStdString();
    const auto uid = [&](int i) { return whole(doc.layer(i).uid); };
    Value v = Value::object();
    v.set("name", name);
    v.set("path", path.isEmpty() ? Value() : Value(path.toStdString()));
    v.set("width", doc.width());
    v.set("height", doc.height());
    v.set("mode", modeName(doc.color.format.mode));
    v.set("depth", depthBits(doc));
    v.set("resolution", doc.resolution);
    v.set("activeLayer", doc.hasActive() ? uid(doc.active()) : Value());
    Value selected = Value::array();
    if (doc.hasActive())
        for (int i : doc.selectedLayers()) selected.items().push_back(uid(i));
    v.set("selectedLayers", selected);
    v.set("isolatedLayers", Value::array());
    v.set("hasSelection", doc.hasSelection());
    v.set("selectionBounds", doc.hasSelection() ? rect(doc.selection().bounds()) : Value());
    v.set("layers", tree.children(-1));
    Value source = Value::object(), snapshot = Value::object();
    source.set("snapshot", 1);
    source.set("name", name);
    snapshot.set("id", 1);
    snapshot.set("name", name);
    v.set("historySource", source);
    v.set("snapshots", Value::array({snapshot}));
    v.set("channels", channels(doc));
    v.set("quickMask", std::ranges::any_of(doc.channels, [](const img::AlphaChannel& c) { return c.quickMask; }));
    v.set("symmetry", Value());
    v.set("layerMaskView", Value());
    Value comps = Value::array();
    for (const img::LayerComp& c : doc.comps.list) {
        Value one = Value::object();
        one.set("id", static_cast<double>(c.id));
        one.set("name", c.name);
        comps.items().push_back(std::move(one));
    }
    v.set("layerComps", comps);
    v.set("lastAppliedComp", doc.comps.lastApplied ? Value(static_cast<double>(doc.comps.lastApplied)) : Value());
    Value measurement = Value::object(), ruler;
    if (doc.ruler) {
        ruler = Value::object();
        ruler.set("start", point(doc.ruler->x1, doc.ruler->y1));
        ruler.set("end", point(doc.ruler->x2, doc.ruler->y2));
        ruler.set("protractor", doc.ruler->protractor ? point(doc.ruler->px, doc.ruler->py) : Value());
    }
    size_t counted = 0;
    for (const img::CountGroup& g : doc.countGroups) counted += g.points.size();
    measurement.set("scale", doc.scale.describe());
    measurement.set("ruler", ruler);
    measurement.set("count", whole(counted));
    measurement.set("countGroups", whole(doc.countGroups.size()));
    v.set("measurement", measurement);
    Value notes = Value::array();
    for (const img::Note& n : doc.notes) {
        Value one = Value::object();
        one.set("author", n.author);
        one.set("text", n.text);
        one.set("position", point(n.position.x, n.position.y));
        notes.items().push_back(std::move(one));
    }
    v.set("notes", notes);
    Value timeline;
    if (doc.timeline) {
        timeline = Value::object();
        timeline.set("fps", num(doc.timeline->fps));
        timeline.set("duration", doc.timeline->duration);
        timeline.set("current", doc.timeline->current);
    }
    v.set("timeline", timeline);
    Value variables;
    if (!doc.variables.empty()) {
        Value defs = Value::array(), sets = Value::array();
        for (const img::VariableDef& d : doc.variables.defs) {
            Value one = Value::object();
            one.set("name", d.name);
            one.set("layer", whole(d.layer));
            defs.items().push_back(std::move(one));
        }
        for (const img::DataSet& s : doc.variables.dataSets) sets.items().push_back(Value(s.name));
        variables = Value::object();
        variables.set("defs", defs);
        variables.set("dataSets", sets);
        variables.set("active", doc.variables.active >= 0 ? Value(doc.variables.active) : Value());
    }
    v.set("variables", variables);
    return v;
}

Value cutTextReport(const img::TextContent& t)
{
    const auto cut = cutText(t);
    if (!cut) return {};
    Value v = Value::object();
    v.set("drawn", cut->drawn);
    v.set("characters", cut->characters);
    v.set(cut->vertical ? "widthNeeded" : "heightNeeded", cut->needed);
    return v;
}

QString pretty(const Value& v)
{
    std::string out;
    indent(out, v, 0);
    return QString::fromStdString(out);
}

} // namespace cli

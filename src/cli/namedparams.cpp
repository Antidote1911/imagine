#include "namedparams.h"

#include "args.h"
#include "info.h"

#include "core/adjust.h"
#include "core/base64.h"
#include "core/psd/atn.h"
#include "core/smartadjustment.h"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringList>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <string>
#include <vector>

namespace cli {

namespace {

using img::Adjustment;
using img::json::Value;
using Op = img::atn::Op;

constexpr const char* kSeed = "x:seed=";

// Une commande dont la boîte reçoit chaque réglage dans un champ. fields les nomme dans l'ordre des champs, après la case
// Aperçu : « s:nom » nombre entier et son curseur, « d:nom » nombre décimal et son curseur, « n:nom » nombre seul,
// « r:nom » un bouton radio par choix, « c:nom » liste, « b:nom » case, « centre » le point centerX, centerY,
// « noyau » les 25 poids, « -3 » champs laissés tels quels, « =c:0 » valeur fixe. Les choix sont ceux du schéma, sauf
// quand la boîte les range autrement (« c:nom=a|b|c »).
struct Dialog {
    const char* id;
    const char* schema;
    const char* fields;
    bool preview = true;
};
constexpr Dialog kDialogs[] = {
    {"filter.blur.gaussianBlur", R"({"radius":0.1..1000=1})", "d:radius"},
    {"filter.blur.boxBlur", R"({"radius":1..2000=1})", "s:radius"},
    {"filter.blur.motionBlur", R"({"angle":-360..360=0,"distance":1..2000=10})", "s:angle s:distance"},
    {"filter.blur.radialBlur", R"({"amount":1..100=10,"method":"spin|zoom","quality":"draft|good|best"="good","centerX":0..1=0.5,"centerY":0..1=0.5})",
     "s:amount r:method r:quality centre"},
    {"filter.blur.surfaceBlur", R"({"radius":1..100=5,"threshold":2..255=15})", "s:radius s:threshold"},
    {"filter.blur.smartBlur", R"({"radius":0.1..100=3,"threshold":0.1..100=25,"quality":"high|medium|low","mode":"normal|edgeOnly|overlayEdge"})",
     "d:radius d:threshold c:quality=low|medium|high c:mode"},
    {"filter.blur.lensBlur",
     R"({"radius":0..100=15,"shape":"hexagon|triangle|square|pentagon|heptagon|octagon","bladeCurvature":0..100=0,"rotation":0..360=0,"depthMap":"none|transparency|layerMask","focalDistance":0..255=0,"invert":bool,"brightness":0..100=0,"threshold":0..255=255,"noise":0..100=0,"distribution":"uniform|gaussian","monochromatic":bool,"seed":u32=0})",
     "=b:1 =b:0 c:depthMap s:focalDistance b:invert c:shape=triangle|square|pentagon|hexagon|heptagon|octagon s:radius s:bladeCurvature s:rotation s:brightness s:threshold s:noise "
     "r:distribution b:monochromatic"},
    {"filter.sharpen.unsharpMask", R"({"amount":1..500=50,"radius":0.1..1000=1,"threshold":0..255=0})", "s:amount d:radius s:threshold"},
    {"filter.sharpen.smartSharpen", R"({"amount":1..500=100,"radius":0.1..64=1,"reduceNoise":0..100=10})",
     "s:amount d:radius s:reduceNoise =c:0 =s:0 =- =s:50 =- =s:1 =- =s:0 =- =s:50 =- =s:1 =-"},
    {"filter.noise.addNoise", R"({"amount":0.1..400=12.5,"distribution":"uniform|gaussian","monochromatic":bool,"seed":u32=0})", "d:amount r:distribution b:monochromatic"},
    {"filter.noise.median", R"({"radius":1..500=1})", "s:radius"},
    {"filter.noise.dustAndScratches", R"({"radius":1..500=1,"threshold":0..255=0})", "s:radius s:threshold"},
    {"filter.noise.reduceNoise", R"({"strength":0..10=6,"preserveDetails":0..100=60,"reduceColorNoise":0..100=45,"sharpenDetails":0..100=25,"removeJpegArtifact":bool})",
     "=b:1 =b:0 s:strength s:preserveDetails s:reduceColorNoise s:sharpenDetails b:removeJpegArtifact"},
    {"filter.pixelate.colorHalftone",
     R"({"maxRadius":4..127=8,"channel1":-10000..10000=108,"channel2":-10000..10000=162,"channel3":-10000..10000=90,"channel4":-10000..10000=45})",
     "n:maxRadius n:channel1 n:channel2 n:channel3 n:channel4"},
    {"filter.pixelate.crystallize", R"({"cellSize":3..300=10,"seed":u32=0})", "s:cellSize"},
    {"filter.pixelate.mezzotint",
     R"({"type":"fineDots|mediumDots|grainyDots|coarseDots|shortLines|mediumLines|longLines|shortStrokes|mediumStrokes|longStrokes","seed":u32=0})", "c:type"},
    {"filter.pixelate.mosaic", R"({"cellSize":2..200=10})", "s:cellSize"},
    {"filter.pixelate.pointillize", R"({"cellSize":3..300=5,"seed":u32=0})", "s:cellSize"},
    {"filter.stylize.diffuse", R"({"mode":"normal|darkenOnly|lightenOnly|anisotropic","seed":u32=0})", "r:mode"},
    {"filter.stylize.emboss", R"({"angle":-180..180=135,"height":1..100=3,"amount":1..500=100})", "s:angle s:height s:amount"},
    {"filter.stylize.extrude",
     R"({"type":"blocks|pyramids","size":2..255=30,"depth":1..255=30,"depthMode":"random|levelBased","solidFrontFaces":bool,"maskIncompleteBlocks":bool,"seed":u32=0})",
     "r:type s:size s:depth r:depthMode b:solidFrontFaces b:maskIncompleteBlocks"},
    {"filter.stylize.oilPaint",
     R"({"stylization":0.1..10=4,"cleanliness":0..10=5,"scale":0.1..10=1,"bristleDetail":0..10=5,"lighting":bool=true,"angle":-180..180=-60,"shine":0..10=1})",
     "d:stylization d:cleanliness d:scale d:bristleDetail b:lighting s:angle d:shine"},
    {"filter.stylize.tiles", R"({"count":1..99=10,"maxOffset":1..99=10,"fill":"background|foreground|inverse|unaltered","seed":u32=0})", "n:count n:maxOffset r:fill"},
    {"filter.stylize.traceContour", R"({"level":0..255=128,"edge":"lower|upper"})", "s:level r:edge"},
    {"filter.stylize.wind", R"({"method":"wind|blast|stagger","direction":"fromRight|fromLeft","seed":u32=0})", "r:method r:direction"},
    {"filter.distort.pinch", R"({"amount":-100..100=50})", "s:amount"},
    {"filter.distort.polarCoordinates", R"({"mode":"rectangularToPolar|polarToRectangular"})", "r:mode"},
    {"filter.distort.ripple", R"({"amount":-999..999=100,"size":"small|medium|large"="medium"})", "s:amount c:size"},
    {"filter.distort.spherize", R"({"amount":-100..100=100,"mode":"normal|horizontalOnly|verticalOnly"})", "s:amount c:mode"},
    {"filter.distort.twirl", R"({"angle":-999..999=50})", "s:angle"},
    {"filter.distort.wave",
     R"({"generators":1..999=5,"wavelengthMin":1..998=10,"wavelengthMax":2..999=120,"amplitudeMin":1..998=5,"amplitudeMax":1..999=35,"type":"sine|triangle|square","undefinedAreas":"wrap|repeat","seed":u32=0})",
     "n:generators n:wavelengthMin n:wavelengthMax n:amplitudeMin n:amplitudeMax =s:100 =s:100 r:type r:undefinedAreas"},
    {"filter.distort.zigZag", R"({"amount":-100..100=10,"ridges":0..20=5,"style":"pondRipples|outFromCenter|aroundCenter"})",
     "s:amount s:ridges c:style=aroundCenter|outFromCenter|pondRipples"},
    {"filter.render.fibers", R"({"variance":1..64=16,"strength":1..64=4,"seed":u32=0})", "s:variance s:strength"},
    {"filter.render.lensFlare", R"({"brightness":10..300=100,"centerX":0..1=0.5,"centerY":0..1=0.5,"lens":"zoom|prime35|prime105|moviePrime"})", "s:brightness r:lens centre"},
    {"filter.other.highPass", R"({"radius":0.1..1000=10})", "d:radius"},
    {"filter.other.minimum", R"({"radius":0.2..500=1,"preserve":"squareness|roundness"})", "d:radius c:preserve"},
    {"filter.other.maximum", R"({"radius":0.2..500=1,"preserve":"squareness|roundness"})", "d:radius c:preserve"},
    {"filter.other.offset", R"({"horizontal":px=0,"vertical":px=0,"undefinedAreas":"wrap|repeat|transparent"})", "n:horizontal n:vertical r:undefinedAreas=transparent|repeat|wrap"},
    {"filter.other.custom", R"({"kernel":int[25],"scale":1..9999=1,"offset":-9999..9999=0})", "noyau n:scale n:offset"},
    {"filter.video.deInterlace", R"({"eliminate":"oddFields|evenFields","createBy":"interpolation|duplication"})", "r:eliminate r:createBy=duplication|interpolation"},
    {"image.adjustments.shadowsHighlights",
     R"({"shadowAmount":0..100=35,"shadowTone":0..100=50,"shadowRadius":0..2500=30,"highlightAmount":0..100=0,"highlightTone":0..100=50,"highlightRadius":0..2500=30,"color":-100..100=20,"midtone":-100..100=0,"blackClip":0..50=0.01,"whiteClip":0..50=0.01})",
     "s:shadowAmount s:shadowTone s:shadowRadius s:highlightAmount s:highlightTone s:highlightRadius s:color s:midtone d:blackClip d:whiteClip"},
    {"image.trim", R"({"basedOn":"transparent|topLeft|bottomRight"="transparent","top":bool=true,"bottom":bool=true,"left":bool=true,"right":bool=true})",
     "r:basedOn b:top b:left b:bottom b:right", false},
    {"select.modify.border", R"({"radius":1..200=1})", "n:radius", false},
    {"select.modify.smooth", R"({"radius":1..500=1,"applyAtCanvasBounds":bool=false})", "n:radius b:applyAtCanvasBounds", false},
    {"select.modify.expand", R"({"radius":1..500=1,"applyAtCanvasBounds":bool=false})", "n:radius b:applyAtCanvasBounds", false},
    {"select.modify.contract", R"({"radius":1..500=1,"applyAtCanvasBounds":bool=false})", "n:radius b:applyAtCanvasBounds", false},
    {"select.modify.feather", R"({"radius":0.1..1000=1,"applyAtCanvasBounds":bool=false})", "e:radius b:applyAtCanvasBounds", false},
};

// Les réglages : Image › Réglages et Calque › Nouveau calque de réglage
constexpr std::pair<const char*, const char*> kAdjustments[] = {
    {"brightnessContrast", R"({"brightness":-150..150=0,"contrast":-50..100=0,"legacy":bool=false})"},
    {"levels",
     R"({"inBlack":0..253=0,"gamma":0.01..9.99=1,"inWhite":2..255=255,"outBlack":0..255=0,"outWhite":0..255=255,"red":json,"green":json,"blue":json,"gray":json,"cyan":json,"magenta":json,"yellow":json,"black":json,"lightness":json,"a":json,"b":json})"},
    {"curves",
     R"({"points":json,"red":json,"green":json,"blue":json,"gray":json,"cyan":json,"magenta":json,"yellow":json,"black":json,"lightness":json,"a":json,"b":json,"pencil":bool=false,"smooth":0..10=0})"},
    {"exposure", R"({"exposure":-20..20=0,"offset":-0.5..0.5=0,"gamma":0.01..9.99=1})"},
    {"vibrance", R"({"vibrance":-100..100=0,"saturation":-100..100=0,"temperature":-100..100=0,"tint":-100..100=0})"},
    {"hueSaturation",
     R"({"hue":-180..180|0..360=0,"saturation":-100..100=0,"lightness":-100..100=0,"colorize":bool=false,"reds":json,"yellows":json,"greens":json,"cyans":json,"blues":json,"magentas":json,"masterValues":json,"colorizeValues":json})"},
    {"colorBalance", R"({"shadows":json,"midtones":json,"highlights":json,"preserveLuminosity":bool=true})"},
    {"blackWhite",
     R"({"reds":-200..300=40,"yellows":-200..300=60,"greens":-200..300=40,"cyans":-200..300=60,"blues":-200..300=20,"magentas":-200..300=80,"tint":bool=false,"tintColor":color})"},
    {"photoFilter",
     R"({"filter":"warming85|warmingLBA|warming81|cooling80|coolingLBB|cooling82|red|orange|yellow|green|cyan|blue|violet|magenta|sepia|deepRed|deepBlue|deepEmerald|deepYellow|underwater","color":color,"density":0..100=25,"preserveLuminosity":bool=true})"},
    {"channelMixer", R"({"red":json,"green":json,"blue":json,"cyan":json,"magenta":json,"yellow":json,"black":json,"gray":json,"monochrome":bool=false})"},
    {"invert", "{}"},
    {"posterize", R"({"levels":2..255=4})"},
    {"threshold", R"({"level":1..255=128})"},
    {"gradientMap", R"({"stops":json,"source":json,"reverse":bool=false,"dither":bool=false})"},
    {"selectiveColor",
     R"({"method":"relative|absolute"="relative","relative":bool,"colors":"reds|yellows|greens|cyans|blues|magentas|whites|neutrals|blacks"="reds","cyan":number=0,"magenta":number=0,"yellow":number=0,"black":number=0,"reds":json,"yellows":json,"greens":json,"cyans":json,"blues":json,"magentas":json,"whites":json,"neutrals":json,"blacks":json})"},
    {"colorLookup",
     R"({"lut":"none|warm|cool|tealOrange|bleachBypass|fadedFilm|dayForNight|monoContrast|crossProcess"="none","file":str,"dataOrder":"rgb|bgr"="rgb","tableOrder":"rgb|bgr"="bgr","interpolation":"trilinear|tetrahedral"="tetrahedral","dither":bool=true,"data":str,"dataEncoding":"text|base64"="text","fileName":str,"lutFormat":"auto|cube|3dl|look"="auto","tetrahedral":bool})"},
    {"clarityDehaze", R"({"clarity":-100..100=0,"dehaze":-100..100=0})"},
    {"grain", R"({"amount":0..100=0,"size":0..100=25,"roughness":0..100=50,"seed":number})"},
};
constexpr const char* kLayerOptions =
    R"("opacity":0..1=1,"name":str,"mode":str="normal","clipToPrevious":bool=false,"layerColor":"none|red|orange|yellow|green|seafoam|blue|indigo|magenta|fuchsia|violet|gray"="none"})";

// Les autres commandes, chacune avec sa fonction (made)
constexpr std::pair<const char*, const char*> kOthers[] = {
    {"select.rect",
     R"({"x":int,"y":int,"width":int,"height":int,"mode":"replace|add|subtract|intersect"="replace","ellipse":bool=false,"line":"row|column","antiAlias":bool=true,"feather":px=0})"},
    {"select.grow", R"({"tolerance":0..255=32})"},
    {"image.imageSize",
     R"({"width":px,"height":px,"units":"px|pt"="px","percent":px,"resolution":1..30000,"keepPrintSize":bool=false,"scaleStyles":bool=true,"resample":"automatic|preserveDetails|bicubicSmoother|bicubicSharper|bicubicAutomatic|bicubic|nearest|bilinear|none"="bicubic"})"},
    {"image.canvasSize",
     R"({"width":px,"height":px,"units":"px|percent"="px","relative":bool=false,"anchor":"topLeft|top|topRight|left|center|right|bottomLeft|bottom|bottomRight"="center","extensionColor":str="background"})"},
    {"image.crop",
     R"({"x":px,"y":px,"width":px,"height":px,"angle":-3600..3600=0,"deleteCroppedPixels":bool=true,"contentAware":bool=false,"targetWidth":1..300000,"targetHeight":1..300000,"resolution":1..30000})"},
    {"image.rotation.arbitrary", R"({"angle":-359.99..359.99=0,"direction":"cw|ccw"="cw"})"},
    {"image.duplicate", R"({"name":str,"mergedOnly":bool=false})"},
    {"edit.fill",
     R"({"contents":"foreground|background|color|pattern|black|gray|white"="color","color":color,"pattern":str,"mode":str="normal","opacity":0..100=100,"preserveTransparency":bool=false})"},
    {"edit.stroke",
     R"({"width":1..250=1,"color":color,"location":"inside|center|outside"="center","mode":str="normal","opacity":0..100=100,"preserveTransparency":bool=false})"},
    {"layer.new.layer",
     R"({"name":str,"clipToPrevious":bool=false,"color":"none|red|orange|yellow|green|seafoam|blue|indigo|magenta|fuchsia|violet|gray"="none","mode":str="normal","opacity":0..1=1,"fillNeutral":bool=false})"},
    {"layer.newFillLayer.solidColor", R"({"color":color,)"},
    {"view.newGuide", R"({"orientation":"horizontal|vertical","position":px or "<number><unit>"})"},
    {"filter.render.clouds", R"({"seed":u32=0})"},
    {"filter.render.differenceClouds", R"({"seed":u32=0})"},
};

QString str(std::string_view s) { return QString::fromUtf8(s.data(), static_cast<qsizetype>(s.size())); }

QString numberText(double v)
{
    if (v == std::floor(v) && std::abs(v) < 1e15) return QString::number(v, 'f', 0);
    return QString::number(v, 'g', 12);
}

// Un réglage du schéma
struct Param {
    QString name;
    enum Kind { Number, Integer, Seed, Flag, Choice, Text, Color, Json, Kernel, Position } kind = Json;
    double min = -std::numeric_limits<double>::infinity(), max = std::numeric_limits<double>::infinity();
    QStringList choices;
    QString other; // valeur de départ
    bool loose = false; // tout nombre convient : ramené à sa plage par le réglage lui-même
};

std::vector<Param> parseSchema(const QString& schema)
{
    static const QRegularExpression each(QStringLiteral(R"re("(\w+)":((?:"[^"]*"|px or "[^"]*"|[^",=}])+)(?:=("[^"]*"|[^,}]*))?)re"));
    static const QRegularExpression range(QStringLiteral(R"((-?[\d.]+?)\.\.(-?[\d.]+))"));
    std::vector<Param> out;
    for (auto at = each.globalMatch(schema); at.hasNext();) {
        const auto m = at.next();
        Param p;
        p.name = m.captured(1);
        const QString spec = m.captured(2);
        p.other = m.captured(3).remove(QLatin1Char('"'));
        if (spec.startsWith(QLatin1Char('"'))) {
            p.kind = Param::Choice;
            p.choices = spec.mid(1, spec.size() - 2).split(QLatin1Char('|'));
            if (!m.hasCaptured(3)) p.other = p.choices.front();
        } else if (const auto r = range.match(spec); r.hasMatch()) {
            p.kind = Param::Number;
            p.min = r.captured(1).toDouble();
            p.max = r.captured(2).toDouble();
            p.loose = p.name == QLatin1String("hue") || p.name == QLatin1String("inBlack") || p.name == QLatin1String("inWhite") ||
                      (p.name.startsWith(QLatin1String("center")) && schema.contains(QLatin1String("\"lens\"")));
        } else if (spec.startsWith(QLatin1String("px or"))) p.kind = Param::Position;
        else if (spec == QLatin1String("px") || spec == QLatin1String("number")) p.kind = Param::Number;
        else if (spec == QLatin1String("int")) p.kind = Param::Integer;
        else if (spec == QLatin1String("u32")) p.kind = Param::Seed;
        else if (spec == QLatin1String("bool")) p.kind = Param::Flag;
        else if (spec == QLatin1String("str")) p.kind = Param::Text;
        else if (spec == QLatin1String("color")) p.kind = Param::Color;
        else if (spec.startsWith(QLatin1String("int["))) p.kind = Param::Kernel;
        out.push_back(std::move(p));
    }
    return out;
}

using Rgb = std::array<float, 3>;

// « #rrggbb » ou [r, g, b] de 0 à 1
std::optional<Rgb> colorOf(const Value& v)
{
    if (v.isString()) {
        static const QRegularExpression hex(QStringLiteral("^#?([0-9a-fA-F]{6})(?:[0-9a-fA-F]{2})?$"));
        const auto m = hex.match(str(v.toString()));
        if (!m.hasMatch()) return std::nullopt;
        const uint n = m.captured(1).toUInt(nullptr, 16);
        return Rgb{static_cast<float>(n >> 16) / 255, static_cast<float>(n >> 8 & 255) / 255, static_cast<float>(n & 255) / 255};
    }
    if (!v.isArray() || v.items().size() < 3) return std::nullopt;
    Rgb c{};
    for (size_t i = 0; i < 3; ++i) {
        if (!v.items()[i].isNumber()) return std::nullopt;
        c[i] = static_cast<float>(std::clamp(v.items()[i].toNumber(), 0.0, 1.0));
    }
    return c;
}

Error refused(const QString& name, const QString& expected) { return {text(QT_TRANSLATE_NOOP("cli", "« %1 » demande %2")).arg(name, expected)}; }

// Les réglages donnés, vérifiés d'après le schéma ; un réglage nul n'est pas donné
class Given {
public:
    // held : un nombre hors de sa plage est ramené à son bord (calque de réglage), au lieu d'être refusé
    Given(const QString& schema, const Value& values, bool held = false) : params_(parseSchema(schema)), values_(values)
    {
        if (!values.isObject() && !values.isNull()) throw Error{text(QT_TRANSLATE_NOOP("cli", "les réglages nommés sont un objet JSON"))};
        for (const auto& [key, value] : values.members()) {
            const auto p = std::ranges::find(params_, str(key), &Param::name);
            if (p == params_.end()) {
                QStringList names;
                for (const Param& known : params_) names << known.name;
                throw Error{names.isEmpty() ? text(QT_TRANSLATE_NOOP("cli", "réglage inconnu « %1 » : cette commande n'en prend pas")).arg(str(key))
                                            : text(QT_TRANSLATE_NOOP("cli", "réglage inconnu « %1 » (attendus : %2)")).arg(str(key), names.join(QStringLiteral(", ")))};
            }
            if (!value.isNull()) check(*p, value, held);
        }
    }

    const Value* get(const QString& name) const
    {
        const Value* v = values_.find(name.toStdString());
        return v && !v->isNull() ? v : nullptr;
    }
    bool has(const char* name) const { return get(QLatin1String(name)); }
    bool empty() const { return std::ranges::none_of(values_.members(), [](const auto& m) { return !m.second.isNull(); }); }
    double number(const QString& name) const
    {
        const Param& p = param(name);
        const Value* v = get(name);
        return std::clamp(v ? v->toNumber() : p.other.toDouble(), p.min, p.max);
    }
    double number(const char* name) const { return number(QString(QLatin1String(name))); }
    bool flag(const QString& name) const
    {
        const Value* v = get(name);
        return v ? v->toBool() : param(name).other == QLatin1String("true");
    }
    bool flag(const char* name) const { return flag(QString(QLatin1String(name))); }
    QString string(const QString& name) const
    {
        const Value* v = get(name);
        return v ? str(v->toString()) : param(name).other;
    }
    QString string(const char* name) const { return string(QString(QLatin1String(name))); }
    std::optional<Rgb> color(const char* name) const
    {
        const Value* v = get(QLatin1String(name));
        return v ? colorOf(*v) : std::nullopt;
    }
    bool knows(const char* name) const { return std::ranges::find(params_, QLatin1String(name), &Param::name) != params_.end(); }
    const Param& param(const QString& name) const { return *std::ranges::find(params_, name, &Param::name); }
    // Le rang du mode de fusion
    int mode(const char* name) const
    {
        const auto m = blendModeNamed(string(name));
        if (!m) throw Error{text(QT_TRANSLATE_NOOP("cli", "mode de fusion inconnu « %1 »")).arg(string(name))};
        return static_cast<int>(*m);
    }

private:
    static void check(const Param& p, const Value& v, bool held)
    {
        const bool bounded = std::isfinite(p.min);
        switch (p.kind) {
        case Param::Number:
            if (!v.isNumber() || !std::isfinite(v.toNumber())) throw refused(p.name, text(QT_TRANSLATE_NOOP("cli", "un nombre")));
            if (bounded && !held && !p.loose && (v.toNumber() < p.min || v.toNumber() > p.max))
                throw refused(p.name, text(QT_TRANSLATE_NOOP("cli", "un nombre de %1 à %2, et non %3")).arg(numberText(p.min), numberText(p.max), numberText(v.toNumber())));
            break;
        case Param::Integer:
            if (!v.isNumber() || v.toNumber() != std::floor(v.toNumber()) || std::abs(v.toNumber()) > 2147483647) throw refused(p.name, text(QT_TRANSLATE_NOOP("cli", "un nombre entier")));
            break;
        case Param::Seed:
            if (!v.isNumber() || v.toNumber() != std::floor(v.toNumber()) || v.toNumber() < 0 || v.toNumber() > 4294967295.0)
                throw refused(p.name, text(QT_TRANSLATE_NOOP("cli", "un nombre entier de 0 à 4294967295")));
            break;
        case Param::Flag:
            if (!v.isBool()) throw refused(p.name, QStringLiteral("true|false"));
            break;
        case Param::Choice:
            if (!v.isString() || !p.choices.contains(str(v.toString()))) throw refused(p.name, p.choices.join(QLatin1Char('|')));
            break;
        case Param::Text:
            if (!v.isString()) throw refused(p.name, text(QT_TRANSLATE_NOOP("cli", "un texte")));
            break;
        case Param::Color:
            if (!colorOf(v)) throw refused(p.name, text(QT_TRANSLATE_NOOP("cli", "\"#rrggbb\" ou [r, v, b] de 0 à 1")));
            break;
        case Param::Kernel:
            if (!v.isArray() || v.items().size() > 25 || std::ranges::any_of(v.items(), [](const Value& x) { return !x.isNumber(); }))
                throw refused(p.name, text(QT_TRANSLATE_NOOP("cli", "une liste d'au plus 25 nombres")));
            break;
        case Param::Position:
        case Param::Json: break;
        }
    }

    std::vector<Param> params_;
    const Value& values_;
};

img::ActionStep stepOf(const QString& id, std::vector<std::string> values)
{
    img::ActionStep s;
    s.command = id.toStdString();
    s.label = s.command;
    s.hasDialog = !values.empty();
    s.values = std::move(values);
    return s;
}
img::ActionStep opStep(const QString& id, const Op& op)
{
    img::ActionStep s = stepOf(id, {img::atn::value(op)});
    s.command = img::kActionPhotoshopStep;
    s.hasDialog = false;
    return s;
}

std::vector<std::string> dialogValues(const Dialog& d, const Given& g)
{
    std::vector<std::string> out;
    if (d.preview) out.push_back("-");
    const auto put = [&](const QString& s) { out.push_back(s.toStdString()); };
    for (const QString& field : QString::fromLatin1(d.fields).split(QLatin1Char(' '))) {
        if (field.startsWith(QLatin1Char('='))) {
            put(field.mid(1));
            continue;
        }
        if (field == QLatin1String("centre")) {
            put(QStringLiteral("l:[%1,%2]").arg(numberText(g.number("centerX")), numberText(g.number("centerY"))));
            continue;
        }
        if (field == QLatin1String("noyau")) {
            const Value* kernel = g.get(QStringLiteral("kernel"));
            for (size_t i = 0; i < 25; ++i)
                put(QStringLiteral("s:%1").arg(!kernel ? (i == 12 ? 1 : 0) : i < kernel->items().size() ? std::clamp(static_cast<int>(std::lround(kernel->items()[i].toNumber())), -999, 999) : 0));
            continue;
        }
        const QChar kind = field[0];
        const QString name = field.mid(2).section(QLatin1Char('='), 0, 0);
        if (kind == QLatin1Char('b')) put(g.flag(name) ? QStringLiteral("b:1") : QStringLiteral("b:0"));
        else if (kind == QLatin1Char('r') || kind == QLatin1Char('c')) {
            const QStringList order = field.contains(QLatin1Char('=')) ? field.section(QLatin1Char('='), 1).split(QLatin1Char('|')) : g.param(name).choices;
            const qsizetype at = order.indexOf(g.string(name));
            if (kind == QLatin1Char('c')) put(QStringLiteral("c:%1").arg(at));
            else
                for (qsizetype i = 0; i < order.size(); ++i) put(i == at ? QStringLiteral("b:1") : QStringLiteral("b:0"));
        } else {
            const double v = g.number(name);
            put(QStringLiteral("s:") + (kind == QLatin1Char('d') || kind == QLatin1Char('e') ? numberText(v) : QString::number(std::lround(v))));
            if (kind == QLatin1Char('s') || kind == QLatin1Char('d')) put(QStringLiteral("-")); // son curseur suit
        }
    }
    if (g.knows("seed")) put(QLatin1String(kSeed) + QString::number(static_cast<uint32_t>(g.number("seed"))));
    return out;
}

// ---------------------------------------------------------------------------- réglages (engine-core/src/adjust_params.rs)

constexpr const char* kHues[] = {"reds", "yellows", "greens", "cyans", "blues", "magentas", "whites", "neutrals", "blacks"};

// Un nombre d'un objet du réglage, ramené à sa plage
float part(const Value& o, const char* key, float other, double lo, double hi)
{
    const Value* v = o.find(key);
    if (!v || v->isNull()) return other;
    if (!v->isNumber() || !std::isfinite(v->toNumber())) throw refused(QLatin1String(key), text(QT_TRANSLATE_NOOP("cli", "un nombre")));
    return static_cast<float>(std::clamp(v->toNumber(), lo, hi));
}
const Value* objectOf(const Given& g, const char* key)
{
    const Value* v = g.get(QLatin1String(key));
    if (v && !v->isObject()) throw refused(QLatin1String(key), text(QT_TRANSLATE_NOOP("cli", "un objet")));
    return v;
}
std::optional<std::vector<float>> numbersOf(const Value* v, const char* key, size_t count)
{
    if (!v) return std::nullopt;
    if (!v->isArray() || v->items().size() != count || std::ranges::any_of(v->items(), [](const Value& x) { return !x.isNumber() || !std::isfinite(x.toNumber()); }))
        throw refused(QLatin1String(key), text(QT_TRANSLATE_NOOP("cli", "une liste de %1 nombres")).arg(count));
    std::vector<float> out;
    for (const Value& x : v->items()) out.push_back(static_cast<float>(x.toNumber()));
    return out;
}

using Space = Adjustment::ToneSpace;
std::vector<const char*> channelKeys(Space s)
{
    if (s == Space::Cmyk) return {"cyan", "magenta", "yellow", "black"};
    if (s == Space::Lab) return {"lightness", "a", "b"};
    return {"red", "green", "blue"};
}
// L'espace que nomment les couches, sinon celui du document
Space spaceOf(const Given& g, const img::Document* doc)
{
    const auto any = [&](std::initializer_list<const char*> keys) { return std::ranges::any_of(keys, [&](const char* k) { return g.knows(k) && g.has(k); }); };
    if (any({"cyan", "magenta", "yellow", "black"})) return Space::Cmyk;
    const bool rgb = any({"red", "green", "blue"});
    if (any({"a", "b"}) || (any({"lightness"}) && !rgb)) return Space::Lab;
    if (rgb || !doc) return Space::Rgb;
    return doc->color.format.mode == img::ColorMode::Cmyk ? Space::Cmyk : doc->color.format.mode == img::ColorMode::Lab ? Space::Lab : Space::Rgb;
}

img::LevelsChannel levelsOf(const Value& o, img::LevelsChannel c)
{
    constexpr double kAny = std::numeric_limits<float>::max();
    // Le point noir au point blanc ou au-delà, qu'un script seul peut demander : un seuil au point blanc (#25750)
    float black = part(o, "inBlack", c.inBlack * 255, -kAny, kAny), white = part(o, "inWhite", c.inWhite * 255, -kAny, kAny);
    const auto named = [&](const char* k) { return o.find(k) && !o.find(k)->isNull(); };
    if (black >= white && (named("inBlack") || named("inWhite") || c.inBlack == c.inWhite)) black = white = std::clamp(white, -255.f, 510.f);
    else {
        black = std::clamp(black, 0.f, 253.f);
        white = std::max(std::clamp(white, 2.f, 255.f), black + 2);
    }
    return {.inBlack = black / 255, .inWhite = white / 255, .gamma = part(o, "gamma", c.gamma, 0.01, 9.99), .outBlack = part(o, "outBlack", c.outBlack * 255, 0, 255) / 255,
            .outWhite = part(o, "outWhite", c.outWhite * 255, 0, 255) / 255};
}

// Des points [[entrée, sortie], …], ou les 256 niveaux d'une courbe au crayon
img::CurvePoints curveOf(const Value& v, const char* key, bool pencil)
{
    if (v.isArray() && !v.items().empty() && v.items()[0].isNumber()) {
        const auto levels = numbersOf(&v, key, 256);
        img::CurvePoints map;
        for (size_t i = 0; i < 256; ++i) map.emplace_back(static_cast<float>(i) / 255, std::clamp((*levels)[i], 0.f, 255.f) / 255);
        return pencil ? map : img::mapToCurve(map);
    }
    const auto bad = [&] { return refused(QLatin1String(key), text(QT_TRANSLATE_NOOP("cli", "de 2 à 16 points [entrée, sortie] de 0 à 255"))); };
    if (!v.isArray() || v.items().size() < 2 || v.items().size() > 16) throw bad();
    std::vector<std::array<double, 2>> given;
    for (const Value& q : v.items()) {
        if (!q.isArray() || q.items().size() != 2) throw bad();
        std::array<double, 2> p{};
        for (size_t i = 0; i < 2; ++i) {
            const Value& x = q.items()[i];
            if (!x.isNumber() || !(x.toNumber() >= -1e-6 && x.toNumber() <= 255 + 1e-6)) throw bad();
            p[i] = std::trunc(x.toNumber()); // des niveaux entiers
        }
        given.push_back(p);
    }
    std::ranges::stable_sort(given, {}, [](const auto& p) { return p[0]; });
    img::CurvePoints out;
    for (const auto& p : given) {
        const std::pair<float, float> at{static_cast<float>(p[0] / 255), static_cast<float>(p[1] / 255)};
        if (!out.empty() && at.first == out.back().first) out.back() = at; // à la même entrée, le dernier l'emporte
        else out.push_back(at);
    }
    if (out.size() < 2) throw bad();
    return pencil ? img::curveToMap(out) : out;
}

std::vector<std::pair<float, Rgb>> stopsOf(const Value& v)
{
    const auto bad = [] { return refused(QStringLiteral("stops"), text(QT_TRANSLATE_NOOP("cli", "de 1 à 64 arrêts [position de 0 à 1, couleur]"))); };
    if (!v.isArray() || v.items().empty() || v.items().size() > 64) throw bad();
    std::vector<std::pair<float, Rgb>> out;
    for (const Value& s : v.items()) {
        const bool pair = s.isArray() && s.items().size() == 2;
        const Value* at = pair ? &s.items()[0] : s.find("location");
        const Value* color = pair ? &s.items()[1] : s.find("color");
        if (!at || !at->isNumber() || !color || !colorOf(*color)) throw bad();
        out.emplace_back(static_cast<float>(std::clamp(at->toNumber(), 0.0, 1.0)), *colorOf(*color));
    }
    std::ranges::stable_sort(out, {}, [](const auto& s) { return s.first; });
    return out;
}

void gradientMap(const Given& g, Adjustment& a)
{
    const Value* source = g.get(QStringLiteral("source"));
    if (!source) {
        if (const Value* stops = g.get(QStringLiteral("stops"))) {
            a.gradientStops = stopsOf(*stops);
            a.gradientMidpoints.clear();
        } else img::setGradientMapColors(a, {0, 0, 0}, {1, 1, 1}); // les couleurs de départ
    } else {
        const Value* stops = source->find("stops");
        if (!stops) throw refused(QStringLiteral("source"), QStringLiteral("{\"stops\", \"midpoints\", \"smoothness\", \"method\"}"));
        a.gradientStops = stopsOf(*stops);
        a.gradientMidpoints.assign(a.gradientStops.size() - 1, 0.5f);
        if (const Value* mids = source->find("midpoints"); mids && !mids->isNull()) {
            a.gradientMidpoints = *numbersOf(mids, "midpoints", a.gradientStops.size() - 1);
            for (float& m : a.gradientMidpoints) {
                if (m > 0.95f) throw refused(QStringLiteral("midpoints"), text(QT_TRANSLATE_NOOP("cli", "un nombre de %1 à %2, et non %3")).arg(0.05).arg(0.95).arg(m));
                m = std::max(m, 0.05f);
            }
        }
        if (const Value* s = source->find("smoothness"); s && !s->isNull()) {
            if (!s->isNumber() || s->toNumber() < 0 || s->toNumber() > 1)
                throw refused(QStringLiteral("smoothness"), text(QT_TRANSLATE_NOOP("cli", "un nombre de %1 à %2, et non %3")).arg(0).arg(1).arg(str(s->dump())));
            a.gradientSmoothness = static_cast<float>(s->toNumber());
        }
        const Value* method = source->find("method");
        const QString name = method ? str(method->toString()).toLower() : QString();
        a.gradientMethod = name == QLatin1String("perceptual") ? img::GradientMethod::Perceptual : name == QLatin1String("linear") ? img::GradientMethod::Linear
                           : name == QLatin1String("smooth")   ? img::GradientMethod::Smooth
                                                               : img::GradientMethod::Classic;
    }
    if (a.gradientStops.size() == 1) { // une couleur unie
        a.gradientStops = {{0.f, a.gradientStops[0].second}, {1.f, a.gradientStops[0].second}};
        if (!a.gradientMidpoints.empty() || source) a.gradientMidpoints = {0.5f};
    }
    a.reverse = g.flag("reverse");
    a.dither = g.flag("dither");
}

void colorLookup(const Given& g, Adjustment& a)
{
    if (const QString look = g.string("lut"); !img::setColorLookupLook(a, look.toStdString())) throw refused(QStringLiteral("lut"), g.param(QStringLiteral("lut")).choices.join(QLatin1Char('|')));
    std::optional<img::LutFormat> format;
    const QString asked = g.string("lutFormat");
    if (asked == QLatin1String("cube")) format = img::LutFormat::Cube;
    else if (asked == QLatin1String("3dl")) format = img::LutFormat::ThreeDl;
    else if (asked == QLatin1String("look")) format = img::LutFormat::Look;
    const auto load = [&](const QString& name, const std::string& bytes) {
        std::string why;
        if (!img::loadColorLookup(a, name.toStdString(), bytes, &why, format)) throw Error{QStringLiteral("%1: %2").arg(name, QString::fromStdString(why))};
        img::setColorLookupOrder(a, g.string("dataOrder") == QLatin1String("bgr"), g.string("tableOrder") == QLatin1String("rgb"));
    };
    if (const QString data = g.string("data"); !data.isEmpty()) {
        std::string bytes = data.toStdString();
        if (g.string("dataEncoding") == QLatin1String("base64")) {
            const auto raw = img::base64Decode(bytes);
            if (!raw) throw refused(QStringLiteral("data"), QStringLiteral("base64"));
            bytes.assign(raw->begin(), raw->end());
        }
        const QString name = g.string("fileName");
        load(name.isEmpty() ? QStringLiteral("lut.cube") : QFileInfo(name).fileName(), bytes);
    }
    if (const QString path = g.string("file"); !path.isEmpty()) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) throw Error{QStringLiteral("%1: %2").arg(path, f.errorString())};
        load(QFileInfo(path).fileName(), f.readAll().toStdString());
    }
    a.tetrahedral = g.has("tetrahedral") ? g.flag("tetrahedral") : g.string("interpolation") == QLatin1String("tetrahedral");
    a.dither = g.flag("dither");
}

void hueSaturation(const Given& g, Adjustment& a, bool held)
{
    const bool colorize = g.flag("colorize");
    // Le global et Redéfinir gardent chacun leurs valeurs
    const auto set = [&](const char* key, bool absolute) -> std::optional<Rgb> {
        const Value* o = objectOf(g, key);
        if (!o) return std::nullopt;
        return Rgb{part(*o, "hue", 0, absolute ? 0 : -180, absolute ? 360 : 180), part(*o, "saturation", absolute ? 25 : 0, absolute ? 0 : -100, 100), part(*o, "lightness", 0, -100, 100)};
    };
    const auto master = set("masterValues", false), colorized = set("colorizeValues", true);
    if (master) a.hue = (*master)[0], a.saturation = (*master)[1], a.lightness = (*master)[2];
    if (colorized) a.hueHidden = colorized;
    img::setColorize(a, colorize);
    const double lo = colorize ? 0 : -180, hi = colorize ? 360 : 180;
    if (g.has("hue")) {
        const double hue = g.get(QStringLiteral("hue"))->toNumber();
        if (!held && (hue < lo || hue > hi)) throw refused(QStringLiteral("hue"), text(QT_TRANSLATE_NOOP("cli", "un nombre de %1 à %2, et non %3")).arg(lo).arg(hi).arg(hue));
        a.hue = static_cast<float>(std::clamp(hue, lo, hi));
    }
    if (g.has("saturation")) a.saturation = static_cast<float>(std::max(g.number("saturation"), colorize ? 0.0 : -100.0));
    if (g.has("lightness")) a.lightness = static_cast<float>(g.number("lightness"));
    for (size_t i = 0; i < 6; ++i) {
        const Value* o = objectOf(g, kHues[i]);
        if (!o) continue;
        img::HueRange& r = a.ranges[i];
        r.hue = part(*o, "hue", 0, -180, 180);
        r.saturation = part(*o, "saturation", 0, -100, 100);
        r.lightness = part(*o, "lightness", 0, -100, 100);
        if (const Value* bounds = o->find("range"); bounds && !bounds->isNull()) {
            const auto b = *numbersOf(bounds, "range", 4);
            r.bounds = img::canonicalHueBounds({b[0], b[1], b[2], b[3]});
        }
    }
}

void channelMixer(const Given& g, Adjustment& a, const img::Document* doc)
{
    const auto row = [&](const char* key, auto& out) {
        const auto v = numbersOf(g.get(QLatin1String(key)), key, out.size());
        if (v)
            for (size_t i = 0; i < out.size(); ++i) out[i] = std::clamp(std::round((*v)[i]), -200.f, 200.f) / 100;
    };
    a.monochrome = g.flag("monochrome");
    if (spaceOf(g, doc) == Space::Cmyk) {
        if (a.monochrome) throw Error{text(QT_TRANSLATE_NOOP("cli", "« monochrome » n'existe pas pour un mélangeur CMJN"))};
        a.toneSpace = Space::Cmyk;
        const auto keys = channelKeys(Space::Cmyk);
        for (size_t i = 0; i < 4; ++i) row(keys[i], a.inkMixer[i]);
        row("gray", a.inkMixer[0]);
        return;
    }
    if (a.monochrome && !g.has("gray")) a.mixer[0] = {0.4f, 0.4f, 0.2f, 0};
    row("red", a.mixer[0]);
    row("green", a.mixer[1]);
    row("blue", a.mixer[2]);
    row("gray", a.mixer[0]);
}

struct PhotoFilter {
    const char* id;
    std::array<int, 3> color;
};
constexpr PhotoFilter kPhotoFilters[] = {
    {"warming85", {236, 138, 0}},  {"warmingLBA", {250, 150, 0}}, {"warming81", {235, 177, 19}}, {"cooling80", {0, 109, 255}}, {"coolingLBB", {0, 93, 255}},
    {"cooling82", {0, 181, 255}},  {"red", {234, 26, 26}},        {"orange", {243, 132, 23}},    {"yellow", {249, 227, 28}},   {"green", {25, 201, 25}},
    {"cyan", {29, 203, 234}},      {"blue", {29, 53, 234}},       {"violet", {155, 29, 234}},    {"magenta", {227, 24, 227}},  {"sepia", {172, 122, 51}},
    {"deepRed", {255, 0, 0}},      {"deepBlue", {0, 34, 205}},    {"deepEmerald", {0, 140, 0}},  {"deepYellow", {255, 213, 0}}, {"underwater", {0, 194, 177}},
};

Adjustment adjustmentOf(const QString& name, const Given& g, const img::Document* doc, bool held)
{
    using K = Adjustment::Kind;
    static const std::map<QString, K> kinds{
        {QStringLiteral("brightnessContrast"), K::BrightnessContrast}, {QStringLiteral("levels"), K::Levels}, {QStringLiteral("curves"), K::Curves},
        {QStringLiteral("exposure"), K::Exposure}, {QStringLiteral("vibrance"), K::Vibrance}, {QStringLiteral("hueSaturation"), K::HueSaturation},
        {QStringLiteral("colorBalance"), K::ColorBalance}, {QStringLiteral("blackWhite"), K::BlackWhite}, {QStringLiteral("photoFilter"), K::PhotoFilter},
        {QStringLiteral("channelMixer"), K::ChannelMixer}, {QStringLiteral("invert"), K::Invert}, {QStringLiteral("posterize"), K::Posterize},
        {QStringLiteral("threshold"), K::Threshold}, {QStringLiteral("gradientMap"), K::GradientMap}, {QStringLiteral("selectiveColor"), K::SelectiveColor},
        {QStringLiteral("colorLookup"), K::ColorLookup}, {QStringLiteral("clarityDehaze"), K::ClarityDehaze}, {QStringLiteral("grain"), K::Grain}};
    Adjustment a;
    a.kind = kinds.at(name);
    const auto number = [&](const char* key) { return static_cast<float>(g.number(key)); };
    switch (a.kind) {
    case K::BrightnessContrast:
        a.legacy = g.flag("legacy"); // l'ancienne version resserre la luminosité et élargit le contraste
        a.brightness = a.legacy ? std::clamp(number("brightness"), -100.f, 100.f) : number("brightness");
        a.contrast = a.legacy && g.has("contrast") ? static_cast<float>(std::clamp(g.get(QStringLiteral("contrast"))->toNumber(), -100.0, 100.0)) : number("contrast");
        break;
    case K::Levels: {
        a.toneSpace = spaceOf(g, doc);
        Value all = Value::object();
        for (const char* key : {"inBlack", "inWhite", "gamma", "outBlack", "outWhite"})
            if (const Value* v = g.get(QLatin1String(key))) all.set(key, *v);
        (a.toneSpace == Space::Lab ? a.levelsChannels[0] : a.levelsMaster) = levelsOf(all, {});
        if (const Value* gray = objectOf(g, "gray"); gray && a.toneSpace != Space::Lab) a.levelsMaster = levelsOf(*gray, a.levelsMaster);
        const auto keys = channelKeys(a.toneSpace);
        for (size_t i = 0; i < keys.size(); ++i)
            if (const Value* o = objectOf(g, keys[i])) {
                img::LevelsChannel& c = i < 3 ? a.levelsChannels[i] : a.levelsBlack;
                c = levelsOf(*o, c);
            }
        break;
    }
    case K::Curves: {
        a.toneSpace = spaceOf(g, doc);
        const bool pencil = g.flag("pencil");
        const Value* all = g.get(QStringLiteral("points"));
        if (!all) all = g.get(QStringLiteral("gray"));
        if (all) (a.toneSpace == Space::Lab ? a.curveChannels[0] : a.curveMaster) = curveOf(*all, "points", pencil);
        const auto keys = channelKeys(a.toneSpace);
        for (size_t i = 0; i < keys.size(); ++i)
            if (const Value* v = g.get(QLatin1String(keys[i]))) (i < 3 ? a.curveChannels[i] : a.curveBlack) = curveOf(*v, keys[i], pencil);
        a.curvePencil = pencil;
        if (pencil)
            for (int pass = 0; pass < static_cast<int>(std::lround(g.number("smooth"))); ++pass)
                for (img::CurvePoints* c : {&a.curveMaster, &a.curveChannels[0], &a.curveChannels[1], &a.curveChannels[2], &a.curveBlack}) img::smoothCurveMap(*c);
        break;
    }
    case K::Exposure:
        a.exposure = number("exposure");
        a.offset = number("offset");
        a.gamma = number("gamma");
        break;
    case K::Vibrance:
        a.vibrance = number("vibrance");
        a.vibranceSaturation = number("saturation");
        a.temperature = number("temperature");
        a.tint = number("tint");
        break;
    case K::HueSaturation: hueSaturation(g, a, held); break;
    case K::ColorBalance: {
        size_t i = 0;
        for (const char* key : {"shadows", "midtones", "highlights"}) {
            if (const auto v = numbersOf(g.get(QLatin1String(key)), key, 3))
                for (size_t c = 0; c < 3; ++c) a.balance[i][c] = std::clamp(std::round((*v)[c]), -100.f, 100.f);
            ++i;
        }
        a.preserveLuminosity = g.flag("preserveLuminosity");
        break;
    }
    case K::BlackWhite:
        for (size_t i = 0; i < 6; ++i) a.bwWeights[i] = number(kHues[i]);
        a.bwTint = g.flag("tint");
        if (const auto c = g.color("tintColor")) a.tintColor = *c;
        break;
    case K::PhotoFilter: {
        const auto preset = std::ranges::find(kPhotoFilters, g.string("filter"), [](const PhotoFilter& f) { return QString(QLatin1String(f.id)); });
        for (size_t i = 0; i < 3; ++i) a.filterColor[i] = static_cast<float>(preset->color[i]) / 255;
        if (const auto c = g.color("color")) a.filterColor = *c;
        a.density = number("density") / 100;
        a.preserveLuminosity = g.flag("preserveLuminosity");
        break;
    }
    case K::ChannelMixer: channelMixer(g, a, doc); break;
    case K::Posterize: a.levels = static_cast<int>(std::lround(g.number("levels"))); break;
    case K::Threshold: a.threshold = static_cast<int>(std::lround(g.number("level"))); break;
    case K::GradientMap: gradientMap(g, a); break;
    case K::SelectiveColor: {
        a.relative = g.has("relative") ? g.flag("relative") : g.string("method") == QLatin1String("relative");
        for (size_t i = 0; i < 9; ++i)
            if (const auto v = numbersOf(g.get(QLatin1String(kHues[i])), kHues[i], 4))
                for (size_t c = 0; c < 4; ++c) a.selective[i][c] = std::clamp((*v)[c], -100.f, 100.f);
        if (g.has("colors")) {
            const auto at = static_cast<size_t>(g.param(QStringLiteral("colors")).choices.indexOf(g.string("colors")));
            size_t c = 0;
            for (const char* ink : {"cyan", "magenta", "yellow", "black"}) {
                if (g.has(ink)) a.selective[at][c] = std::clamp(number(ink), -100.f, 100.f);
                ++c;
            }
        }
        break;
    }
    case K::ColorLookup: colorLookup(g, a); break;
    case K::ClarityDehaze:
        a.clarity = number("clarity");
        a.dehaze = number("dehaze");
        break;
    case K::Grain:
        a.grainAmount = number("amount");
        a.grainSize = number("size");
        a.grainRoughness = number("roughness");
        a.grainSeed = static_cast<int>(std::clamp(g.number("seed"), -2147483648.0, 2147483647.0));
        break;
    default: break;
    }
    return a;
}

// ---------------------------------------------------------------------------- les autres commandes

// Couleur d'étiquette d'un calque : son nombre dans Imagine
int layerColor(const QString& name)
{
    static const QStringList names{QStringLiteral("none"), QStringLiteral("red"),    QStringLiteral("orange"),  QStringLiteral("yellow"),  QStringLiteral("green"), QStringLiteral("blue"),
                                   QStringLiteral("violet"), QStringLiteral("gray"), QStringLiteral("seafoam"), QStringLiteral("indigo"), QStringLiteral("magenta"), QStringLiteral("fuchsia")};
    return std::max(0, static_cast<int>(names.indexOf(name)));
}

img::atn::LayerOptions layerOptions(const Given& g)
{
    return {.mode = g.mode("mode"), .opacity = static_cast<int>(std::lround(g.number("opacity") * 100)), .clip = g.flag("clipToPrevious"), .color = layerColor(g.string("layerColor"))};
}

img::ActionStep imageSize(const QString& id, const Given& g, const img::Document* doc)
{
    static const std::map<QString, img::Resample> methods{
        {QStringLiteral("automatic"), img::Resample::Automatic}, {QStringLiteral("preserveDetails"), img::Resample::PreserveDetails},
        {QStringLiteral("bicubicSmoother"), img::Resample::BicubicSmoother}, {QStringLiteral("bicubicSharper"), img::Resample::BicubicSharper},
        {QStringLiteral("bicubicAutomatic"), img::Resample::BicubicAutomatic}, {QStringLiteral("bicubic"), img::Resample::Bicubic},
        {QStringLiteral("nearest"), img::Resample::Nearest}, {QStringLiteral("bilinear"), img::Resample::Bilinear}};
    img::atn::ImageSize s;
    s.scaleStyles = g.flag("scaleStyles");
    if (g.has("resolution")) s.resolution = g.number("resolution");
    for (const char* key : {"width", "height", "percent"})
        if (g.has(key) && !(g.number(key) > 0)) throw refused(QLatin1String(key), text(QT_TRANSLATE_NOOP("cli", "un nombre positif")));
    const auto method = methods.find(g.string("resample"));
    // Une couleur indexée ou un bitmap n'ont que leurs couleurs : au plus proche
    const auto mode = doc ? doc->color.format.mode : img::ColorMode::Rgb;
    if (method != methods.end()) s.method = mode == img::ColorMode::Indexed || mode == img::ColorMode::Bitmap ? img::Resample::Nearest : method->second;
    s.width = g.number("width");
    s.height = g.number("height");
    s.points = g.string("units") == QLatin1String("pt");
    if (g.has("percent")) {
        const double percent = g.number("percent");
        if (s.width == 0 && s.height == 0) {
            s.width = s.height = percent;
            s.percent = true;
            s.points = false;
        } else { // un côté donné l'emporte
            if (!doc) throw Error{text(QT_TRANSLATE_NOOP("cli", "« percent » ne se donne pas avec « width » ou « height » dans un traitement par lots"))};
            const double unit = s.points ? doc->resolution / 72 : 1;
            s.width = s.width == 0 ? doc->width() * percent / 100 : s.width * unit;
            s.height = s.height == 0 ? doc->height() * percent / 100 : s.height * unit;
            s.points = false;
        }
    }
    // Une résolution seule garde les pixels, sauf keepPrintSize
    if (s.width == 0 && s.height == 0 && !g.flag("keepPrintSize")) s.method.reset();
    return stepOf(id, {img::atn::value(s)});
}

img::ActionStep canvasSize(const QString& id, const Given& g)
{
    img::atn::CanvasSize s;
    s.percent = g.string("units") == QLatin1String("percent");
    s.relative = g.flag("relative");
    s.hasWidth = g.has("width");
    s.hasHeight = g.has("height");
    s.width = g.number("width");
    s.height = g.number("height");
    if (s.percent && !s.relative)
        for (const char* key : {"width", "height"})
            if (g.has(key) && !(g.number(key) > 0)) throw refused(QLatin1String(key), text(QT_TRANSLATE_NOOP("cli", "un nombre positif")));
    const auto at = static_cast<int>(g.param(QStringLiteral("anchor")).choices.indexOf(g.string("anchor")));
    s.anchorX = at % 3 - 1;
    s.anchorY = at / 3 - 1;
    static const std::map<QString, char> colors{{QStringLiteral("background"), 'b'}, {QStringLiteral("foreground"), 'f'}, {QStringLiteral("white"), 'w'}, {QStringLiteral("black"), 'k'}, {QStringLiteral("gray"), 'g'}};
    const QString color = g.string("extensionColor");
    if (const auto known = colors.find(color); known != colors.end()) s.color = known->second;
    else if (const auto rgb = color.startsWith(QLatin1Char('#')) ? colorOf(Value(color.toStdString())) : std::nullopt) {
        s.color = 'c';
        s.custom = *rgb;
    } else throw refused(QStringLiteral("extensionColor"), QStringLiteral("background|foreground|white|black|gray|#rrggbb"));
    return stepOf(id, {img::atn::value(s)});
}

// Un nombre de pixels, ou « 2.5cm »
std::pair<double, Op::Unit> positionOf(const Given& g)
{
    const Value* v = g.get(QStringLiteral("position"));
    const auto bad = [] { return refused(QStringLiteral("position"), text(QT_TRANSLATE_NOOP("cli", "un nombre de pixels, ou un texte comme \"2.5cm\" (px, in, cm, mm, pt, pc, %)"))); };
    if (!v) throw bad();
    if (v->isNumber()) return {v->toNumber(), Op::Pixels};
    static const QRegularExpression each(QStringLiteral(R"(^\s*(-?[\d.]+)\s*(px|in|cm|mm|pt|pc|%)?\s*$)"));
    const auto m = v->isString() ? each.match(str(v->toString())) : QRegularExpressionMatch();
    bool ok = false;
    const double n = m.captured(1).toDouble(&ok);
    if (!m.hasMatch() || !ok) throw bad();
    const QString unit = m.captured(2);
    if (unit.isEmpty() || unit == QLatin1String("px")) return {n, Op::Pixels};
    if (unit == QLatin1String("%")) return {n, Op::Percent};
    const double points = unit == QLatin1String("in") ? 72 : unit == QLatin1String("cm") ? 72 / 2.54 : unit == QLatin1String("mm") ? 72 / 25.4 : unit == QLatin1String("pc") ? 12 : 1;
    return {n * points, Op::Points};
}

std::optional<img::ActionStep> made(const QString& id, const Given& g, const img::Document* doc)
{
    const auto needs = [&](std::initializer_list<const char*> names) {
        for (const char* n : names)
            if (!g.has(n)) throw Error{text(QT_TRANSLATE_NOOP("cli", "le réglage « %1 » manque")).arg(QLatin1String(n))};
    };
    if (id == QLatin1String("select.rect")) {
        needs({"x", "y", "width", "height"});
        const double x = g.number("x"), y = g.number("y"), w = std::max(0.0, g.number("width")), h = std::max(0.0, g.number("height"));
        const auto how = g.param(QStringLiteral("mode")).choices.indexOf(g.string("mode")); // l'ordre d'Op::Combine
        const double shape = g.flag("ellipse") ? (g.flag("antiAlias") ? 1 : 2) : 0, feather = std::clamp(g.number("feather"), 0.0, 1000.0);
        return opStep(id, {.kind = Op::Kind::Select, .v = {shape + 10 * static_cast<double>(how), y, x, y + h, x + w, Op::Pixels}, .text = feather > 0 ? numberText(feather).toStdString() : std::string()});
    }
    if (id == QLatin1String("layer.newFillLayer.solidColor")) return opStep(id, img::atn::newColorFillOp(g.string("name").toStdString(), g.color("color"), layerOptions(g))); // sans la boîte de la couleur
    if (g.empty()) return std::nullopt; // la commande telle quelle
    if (id == QLatin1String("select.grow")) return opStep(id, {.kind = Op::Kind::Grow, .v = {g.number("tolerance")}});
    if (id == QLatin1String("image.imageSize")) return imageSize(id, g, doc);
    if (id == QLatin1String("image.canvasSize")) return canvasSize(id, g);
    if (id == QLatin1String("image.crop")) {
        needs({"x", "y", "width", "height"});
        if (!(g.number("width") >= 1) || !(g.number("height") >= 1)) throw refused(QStringLiteral("width, height"), text(QT_TRANSLATE_NOOP("cli", "un nombre positif")));
        Op o{.kind = Op::Kind::Crop, .v = {g.number("y"), g.number("x"), g.number("y") + g.number("height"), g.number("x") + g.number("width"), g.number("angle"),
                                           double(4 + g.flag("deleteCroppedPixels") + 2 * g.flag("contentAware"))}};
        if (g.has("targetWidth") != g.has("targetHeight")) needs({"targetWidth", "targetHeight"});
        const double resolution = g.has("resolution") ? g.number("resolution") : doc ? doc->resolution : 0;
        if (g.has("targetWidth")) o.text = QStringLiteral("%1;%2;%3").arg(std::lround(g.number("targetWidth"))).arg(std::lround(g.number("targetHeight"))).arg(resolution).toStdString();
        else if (g.has("resolution")) // la taille du cadre, à une autre résolution
            o.text = QStringLiteral("%1;%2;%3").arg(std::lround(g.number("width"))).arg(std::lround(g.number("height"))).arg(resolution).toStdString();
        return opStep(id, o);
    }
    if (id == QLatin1String("image.rotation.arbitrary")) {
        const double angle = g.number("angle") * (g.string("direction") == QLatin1String("ccw") ? -1 : 1);
        return stepOf(id, {"s:" + numberText(std::abs(angle)).toStdString(), angle < 0 ? "b:0" : "b:1", angle < 0 ? "b:1" : "b:0"});
    }
    if (id == QLatin1String("image.duplicate")) return stepOf(id, {g.has("name") ? "l:" + g.string("name").toStdString() : "-", g.flag("mergedOnly") ? "b:1" : "b:0"});
    if (id == QLatin1String("edit.fill")) {
        static const std::map<QString, char> contents{{QStringLiteral("foreground"), 'f'}, {QStringLiteral("background"), 'b'}, {QStringLiteral("color"), 'c'}, {QStringLiteral("pattern"), 'p'},
                                                      {QStringLiteral("black"), 'k'}, {QStringLiteral("gray"), 'g'}, {QStringLiteral("white"), 'w'}};
        const char what = contents.at(g.string("contents"));
        Op o{.kind = Op::Kind::Fill, .v = {double(what), g.number("opacity"), double(g.mode("mode")), double(g.flag("preserveTransparency"))}};
        if (what == 'p') o.text = g.string("pattern").toStdString();
        else if (const auto c = g.color("color"); c && what == 'c') o.text = img::atn::colorText(*c);
        return opStep(id, o);
    }
    if (id == QLatin1String("edit.stroke")) {
        const auto where = g.param(QStringLiteral("location")).choices.indexOf(g.string("location"));
        Op o{.kind = Op::Kind::Stroke, .v = {g.number("width"), double(where), g.number("opacity"), double(g.mode("mode")), double(g.flag("preserveTransparency"))}};
        if (const auto c = g.color("color")) o.text = img::atn::colorText(*c);
        return opStep(id, o);
    }
    if (id == QLatin1String("layer.new.layer"))
        return opStep(id, {.kind = Op::Kind::NewLayer, .v = {double(g.mode("mode")), std::round(g.number("opacity") * 100), double(g.flag("clipToPrevious")), double(g.flag("fillNeutral")), double(layerColor(g.string("color")))},
                           .text = g.string("name").toStdString()});
    if (id == QLatin1String("view.newGuide")) {
        const auto [at, unit] = positionOf(g);
        return opStep(id, {.kind = Op::Kind::Guide, .v = {double(g.string("orientation") == QLatin1String("vertical")), at, double(unit)}});
    }
    // Nuages : 0 en tire de nouveaux
    const auto seed = static_cast<uint32_t>(g.number("seed"));
    return seed ? stepOf(id, {kSeed + std::to_string(seed)}) : std::optional<img::ActionStep>();
}

const char* adjustmentSchema(const QString& kind)
{
    const auto a = std::ranges::find(kAdjustments, kind, [](const auto& p) { return QString(QLatin1String(p.first)); });
    return a == std::end(kAdjustments) ? nullptr : a->second;
}
constexpr QLatin1String kImage("image.adjustments."), kLayer("layer.newAdjustmentLayer.");

// « {…} » et les options d'un nouveau calque
QString withLayerOptions(QString schema)
{
    if (schema.endsWith(QLatin1Char('}'))) schema.chop(1);
    if (schema.size() > 1 && !schema.endsWith(QLatin1Char(','))) schema += QLatin1Char(',');
    return schema + QLatin1String(kLayerOptions);
}

} // namespace

QString namedSchema(const QString& id)
{
    for (const Dialog& d : kDialogs)
        if (id == QLatin1String(d.id)) return QLatin1String(d.schema);
    if (id == QLatin1String("layer.newFillLayer.solidColor")) return withLayerOptions(QLatin1String(std::ranges::find(kOthers, std::string_view("layer.newFillLayer.solidColor"), [](const auto& o) { return std::string_view(o.first); })->second));
    for (const auto& [other, schema] : kOthers)
        if (id == QLatin1String(other)) return QLatin1String(schema);
    const bool image = id.startsWith(kImage), layer = id.startsWith(kLayer);
    const char* schema = image || layer ? adjustmentSchema(id.section(QLatin1Char('.'), 2)) : nullptr;
    if (!schema) return {};
    return layer ? withLayerOptions(QLatin1String(schema)) : QLatin1String(schema);
}

std::optional<img::ActionStep> namedStep(const QString& id, const Value& params, const img::Document* doc)
{
    const QString schema = namedSchema(id);
    if (schema.isEmpty()) return std::nullopt;
    const bool layer = id.startsWith(kLayer);
    const Given g(schema, params, layer);
    for (const Dialog& d : kDialogs)
        if (id == QLatin1String(d.id)) return stepOf(id, dialogValues(d, g));
    if (!layer && !id.startsWith(kImage)) return made(id, g, doc);
    const QString kind = id.section(QLatin1Char('.'), 2);
    if (g.empty()) return std::nullopt;
    const Adjustment a = adjustmentOf(kind, g, doc, layer);
    if (kind == QLatin1String("invert") && !layer) return std::nullopt;
    std::vector<std::string> values{img::smartAdjustmentValue(a)};
    if (layer) {
        values.push_back(img::atn::value(layerOptions(g)));
        if (g.has("name")) values.push_back("l:" + g.string("name").toStdString());
    }
    return stepOf(id, std::move(values));
}

std::optional<uint32_t> stepSeed(const img::ActionStep& step)
{
    if (step.values.empty() || !step.values.back().starts_with(kSeed)) return std::nullopt;
    return QString::fromStdString(step.values.back().substr(std::char_traits<char>::length(kSeed))).toUInt();
}

} // namespace cli

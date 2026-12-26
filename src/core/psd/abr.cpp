#include "abr.h"

#include "../nativepixels.h"
#include "../pixelsource.h"
#include "descriptor.h"
#include "presetfolders.h"
#include "psdfile.h"
#include "psdpixels.h"
#include "psdstyle.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <unordered_map>

namespace img::abr {
namespace {

using namespace psd;

constexpr int kMaxEdge = 8192;
constexpr int kMaxImportedEdge = 2500;
constexpr int kMaxTextureEdge = 1024;
constexpr size_t kMaxDescriptorBytes = 64u << 20;
constexpr size_t kMaxDecoded = 512u << 20;

struct Sample {
    std::shared_ptr<const BrushTip> tip;
    float diameter;
};

struct InvalidFile {};

void require(bool ok)
{
    if (!ok) throw InvalidFile{};
}

// La pointe ou le motif ramené à maxEdge pixels de côté, chaque pixel étant la moyenne de ceux qu'il remplace
std::shared_ptr<const BrushTip> reduced(std::shared_ptr<const BrushTip> tip, int maxEdge, Report& report)
{
    const int w = tip->width, h = tip->height, side = std::max(w, h);
    if (side <= maxEdge) return tip;
    report.reduced = true;
    const double scale = static_cast<double>(maxEdge) / side;
    auto out = std::make_shared<BrushTip>();
    const int nw = out->width = std::max(1, static_cast<int>(std::lround(w * scale)));
    const int nh = out->height = std::max(1, static_cast<int>(std::lround(h * scale)));
    const auto start = [](int i, int from, int to) { return static_cast<int>(static_cast<int64_t>(i) * from / to); };
    out->data.reserve(static_cast<size_t>(nw) * static_cast<size_t>(nh));
    for (int y = 0; y < nh; ++y)
        for (int x = 0; x < nw; ++x) {
            uint64_t total = 0, count = 0;
            for (int j = start(y, h, nh); j < start(y + 1, h, nh); ++j)
                for (int i = start(x, w, nw); i < start(x + 1, w, nw); ++i, ++count)
                    total += tip->data[static_cast<size_t>(j) * static_cast<size_t>(w) + static_cast<size_t>(i)];
            out->data.push_back(static_cast<uint16_t>((total + count / 2) / count));
        }
    return out;
}

// Les pointes et les plans d’un PSD emploient le même PackBits. Le budget porte sur les dimensions avant réduction.
Sample readSample(Reader& r, size_t& budget, Report& report)
{
    const int64_t top = r.i32(), left = r.i32(), bottom = r.i32(), right = r.i32();
    require(bottom > top && right > left && bottom - top <= kMaxEdge && right - left <= kMaxEdge);
    const int w = static_cast<int>(right - left), h = static_cast<int>(bottom - top);
    const int depth = r.u16();
    const uint16_t compression = r.u8();
    require((depth == 8 || depth == 16) && compression <= 1);
    const size_t bytes = static_cast<size_t>(w * h * (depth / 8));
    require(bytes <= budget);
    budget -= bytes;
    Bytes raw = decodePlanes(compression, r.rest(), w, h, 1, depth, false);
    std::shared_ptr<const BrushTip> tip;
    if (depth == 8) tip = BrushTip::from8(w, h, raw.data());
    else {
        auto deep = std::make_shared<BrushTip>();
        deep->width = w;
        deep->height = h;
        deep->data.resize(static_cast<size_t>(w) * static_cast<size_t>(h));
        for (size_t i = 0; i < deep->data.size(); ++i) deep->data[i] = static_cast<uint16_t>(raw[2 * i] << 8 | raw[2 * i + 1]);
        tip = std::move(deep);
    }
    return {reduced(std::move(tip), kMaxImportedEdge, report), static_cast<float>(std::min(std::max(w, h), kMaxDefinedTip))};
}

// Les gris d'un motif du fichier, dans ses couches (luminance ; transparent : blanc), règle de PhotoCraft (pattern_tile)
std::shared_ptr<const BrushTip> textureTile(const Pattern& p)
{
    auto tile = std::make_shared<BrushTip>();
    tile->width = p.width;
    tile->height = p.height;
    tile->data.reserve(static_cast<size_t>(p.width) * static_cast<size_t>(p.height));
    const auto put = [&](float v, float alpha) {
        tile->data.push_back(static_cast<uint16_t>(std::clamp(alpha > 0 ? v : 1.0f, 0.0f, 1.0f) * 65535 + 0.5f));
    };
    const auto light = [](float r, float g, float b) { return 0.299f * r + 0.587f * g + 0.114f * b; };
    if (p.exact) {
        const DocumentColor& c = *p.exact->plane.pixels.color();
        const auto n = static_cast<size_t>(c.format.channels());
        std::vector<float> row(static_cast<size_t>(p.width) * n);
        for (int y = 0; y < p.height; ++y) {
            readNative(p.exact->plane.pixels, c, {0, y, p.width, 1}, row.data());
            for (size_t x = 0; x < row.size(); x += n) {
                const float* px = &row[x];
                const float v = c.format.mode == ColorMode::Rgb ? light(px[0], px[1], px[2]) : c.format.mode == ColorMode::Cmyk ? (1 - px[0]) * (1 - px[3]) : px[0];
                put(v, px[n - 1]);
            }
        }
        return tile;
    }
    for (size_t i = 0; i < p.rgba.size(); i += 4) {
        const auto alpha = static_cast<float>(p.rgba[i + 3]);
        put(light(p.rgba[i], p.rgba[i + 1], p.rgba[i + 2]) / std::max(alpha, 1.0f), alpha);
    }
    return tile;
}

float number(const Descriptor& d, const char* key, float fallback, float low, float high)
{
    const double value = d.number(key, fallback);
    return std::isfinite(value) ? static_cast<float>(std::clamp<double>(value, low, high)) : fallback;
}

float fraction(const Descriptor& d, const char* key, float fallback = 0, float low = 0, float high = 1)
{
    return number(d, key, fallback * 100, low * 100, high * 100) / 100;
}

constexpr BrushControl controls[] = {BrushControl::Off, BrushControl::Fade, BrushControl::PenPressure, BrushControl::PenTilt,
                                     BrushControl::StylusWheel, BrushControl::InitialDirection, BrushControl::Direction,
                                     BrushControl::Rotation, BrushControl::Rotation};

BrushDynamic dynamic(const Descriptor& d, const char* key, float maxJitter = 1)
{
    const Descriptor* v = d.obj(key);
    if (!v) return {};
    BrushDynamic result;
    result.control = controls[static_cast<int>(number(*v, "bVTy", 0, 0, 8))];
    result.jitter = fraction(*v, "jitter", 0, 0, maxJitter);
    result.fadeSteps = static_cast<int>(number(*v, "fStp", 25, 1, 9999));
    result.minimum = fraction(*v, "Mnm ");
    return result;
}

constexpr const char* kMaskCodes[] = {"Mltp", "Sbtr", "Drkn", "Ovrl", "CDdg", "CBrn", "linearBurn", "hardMix", "linearHeight", "Hght"};

MaskMode maskMode(const std::string& code)
{
    if (code == "height") return MaskMode::Height;
    for (size_t i = 0; i < std::size(kMaskCodes); ++i)
        if (code == kMaskCodes[i]) return static_cast<MaskMode>(i);
    return MaskMode::Multiply;
}

// Pointes et motifs du fichier. Les motifs ne sont lus que si une forme en cite un.
class Bitmaps {
public:
    Bitmaps(Report& report) : report_(report) {}
    std::vector<Sample> samples;
    std::unordered_map<std::string, size_t> byId;
    std::vector<View> patt;

    static bool sampled(const Descriptor& tip) { return tip.classId == "sampledBrush" || tip.get("sampledData"); }
    const Sample* sample(const Descriptor& tip) const
    {
        const auto it = byId.find(tip.text("sampledData").value_or(""));
        if (it != byId.end()) return &samples[it->second];
        return samples.size() == 1 ? &samples[0] : nullptr;
    }

    // Le motif d'une texture, et de combien il a été réduit ; absent du fichier : le papier calculé
    BrushPattern pattern(const Descriptor& d, float& times)
    {
        if (!read_) {
            read_ = true;
            for (const View section : patt)
                for (NamedPattern& p : parsePatterns(section, {})) patterns_.push_back({std::move(p), {}, 1});
        }
        const std::string id = d.text("Idnt").value_or(""), name = d.text("Nm  ").value_or("");
        auto found = std::ranges::find_if(patterns_, [&](const Texture& t) { return !id.empty() && t.source.id == id; });
        if (found == patterns_.end()) found = std::ranges::find_if(patterns_, [&](const Texture& t) { return !name.empty() && t.source.pattern.name == name; });
        times = 1;
        if (found == patterns_.end()) {
            const std::string& label = name.empty() ? id : name;
            if (std::ranges::find(report_.missingTextures, label) == report_.missingTextures.end()) report_.missingTextures.push_back(label);
            return {};
        }
        if (!found->tile) {
            Pattern& p = found->source.pattern;
            found->tile = reduced(textureTile(p), kMaxTextureEdge, report_);
            found->times = static_cast<float>(std::max(p.width, p.height)) / static_cast<float>(std::max(found->tile->width, found->tile->height));
            p.rgba = {};
            p.exact.reset();
        }
        times = found->times;
        return {.tile = found->tile, .name = found->source.pattern.name};
    }

private:
    struct Texture {
        NamedPattern source;
        std::shared_ptr<const BrushTip> tile;
        float times;
    };
    Report& report_;
    std::vector<Texture> patterns_;
    bool read_ = false;
};

void readTexture(const Descriptor& d, BrushTexture& t, Bitmaps& bitmaps, Report& report)
{
    t.enabled = true;
    t.eachTip = d.flag("TxtC", false);
    t.invert = d.flag("InvT", false);
    t.scale = fraction(d, "textureScale", 1, 0.01f, 10);
    t.brightness = number(d, "textureBrightness", 0, -150, 150) / 150;
    const float contrast = number(d, "textureContrast", 0, -50, 100);
    t.contrast = contrast < 0 ? contrast / 50 : contrast / 100;
    t.mode = maskMode(d.enumValue("textureBlendMode"));
    t.depth = fraction(d, "textureDepth", 1);
    t.depthJitter = dynamic(d, "textureDepthDynamics");
    t.depthJitter.minimum = fraction(d, "minimumDepth", t.depthJitter.minimum);
    if (const Descriptor* p = d.obj("Txtr")) {
        float times = 1;
        t.pattern = bitmaps.pattern(*p, times);
        // Un motif réduit se répète aussi souvent que l'entier s'il est dessiné plus grand
        report.textureScale |= t.scale * times > 10;
        t.scale = std::min(t.scale * times, 10.0f);
    }
}

void readDual(const Descriptor& d, DualBrush& dual, const Bitmaps& bitmaps, Report& report)
{
    dual.enabled = true;
    dual.mode = maskMode(d.enumValue("BlnM"));
    dual.flip = d.flag("Flip", false);
    const Descriptor* t = d.obj("Brsh");
    if (t) {
        const Sample* s = bitmaps.sampled(*t) ? bitmaps.sample(*t) : nullptr;
        if (s) {
            dual.tip = s->tip;
            dual.size = s->diameter;
        }
        if (!s && bitmaps.sampled(*t)) report.missingDual = true;
        else dual.size = number(*t, "Dmtr", dual.size, 0.01f, kMaxDefinedTip);
        dual.hardness = fraction(*t, "Hrdn", 1);
        dual.roundness = fraction(*t, "Rndn", 1, 0.01f);
        dual.angle = number(*t, "Angl", 0, -360, 360);
        dual.spacing = fraction(*t, "Spcn", dual.spacing, 0.01f, 10);
    }
    // Le pas du panneau est celui de la pointe ; celui d'à côté vaut 100 % dans les fichiers de Photoshop CC (PhotoCraft)
    if (!t || !t->get("Spcn")) dual.spacing = fraction(d, "Spcn", dual.spacing, 0.01f, 10);
    dual.scatter = dynamic(d, "scatterDynamics", 10).jitter;
    dual.bothAxes = d.flag("bothAxes", false);
    dual.count = static_cast<int>(number(d, "Cnt ", 1, 1, 16));
}

void readPose(const Descriptor& d, BrushPose& p)
{
    p.enabled = true;
    p.tiltX = number(d, "brushPoseTiltX", 0, -100, 100) * 0.9f; // ±100 % pour ±90°
    p.tiltY = number(d, "brushPoseTiltY", 0, -100, 100) * 0.9f;
    p.rotation = std::fmod(number(d, "brushPoseAngle", 0, -360, 360) + 360, 360.0f);
    p.pressure = fraction(d, "brushPosePressure", 1);
    p.overrideTiltX = d.flag("overridePoseTiltX", false);
    p.overrideTiltY = d.flag("overridePoseTiltY", false);
    p.overrideRotation = d.flag("overridePoseAngle", false);
    p.overridePressure = d.flag("overridePosePressure", false);
}

// Le Flux et la dynamique de flux que le fichier reçoit. Il n'a pas de courbes de réponse : une courbe qui ne fait que pâlir la
// forme passe dans le Flux. C'est celle qui donne la même quantité à chaque touche, et la droite partie de zéro selon la
// pression qui finit sous 100 % (PhotoCraft file_flow)
struct FileFlow {
    float flow = 1;
    BrushDynamic dynamic;
};
FileFlow fileFlow(const BrushPreset& p)
{
    // Une forme sans réglages d'outil garde le Flux de l'outil : celui qu'elle contient ne sert pas
    const float base = p.capturesToolSettings ? p.brush.flow : 1;
    const BrushDynamic& d = p.brush.transfer.flow;
    const auto points = d.curve.points();
    const bool curved = d.control != BrushControl::Off && d.control != BrushControl::InitialDirection && d.control != BrushControl::Direction;
    if (!p.brush.transfer.enabled || !curved || points.size() < 2) return {base, d};
    const auto [x0, y0] = points.front();
    const auto [x1, y1] = points.back();
    const float minimum = std::clamp(d.minimum, 0.0f, 1.0f), top = minimum + (1 - minimum) * y1;
    // Un pour-cent entier : une forme pâle ne doit pas s'arrondir à une forme qui ne peint rien
    const float scaled = base * top > 0 ? std::max(base * top, 0.01f) : 0;
    // La gigue ne descend pas sous le Minimum, qui est tout ce qu'une courbe nulle laisse
    if (y0 == y1 && (y1 == 0 || d.jitter <= 0)) return {scaled, {}};
    const float end = y1;
    const bool straight = x0 == 0 && y0 == 0 && x1 == 1 && std::ranges::all_of(points, [end](const auto& q) { return std::abs(q.second - q.first * end) < 1e-4f; });
    if (d.control != BrushControl::PenPressure || !straight || y1 >= 1) return {base, d};
    BrushDynamic out = d;
    out.curve = {};
    out.minimum = minimum / top; // une part du Flux : elle grandit quand il baisse
    return {scaled, out};
}
int wholePercent(float v) { return static_cast<int>(std::lround(v * 100)); }

// L'inverse, pour une forme sans réglages d'outil : la dynamique qui peint à strength du Flux de l'outil
std::optional<BrushDynamic> faintDynamic(BrushDynamic d, float strength)
{
    using Points = std::vector<std::pair<float, float>>;
    if (d.control == BrushControl::Off && d.jitter <= 0) {
        // Un Fondu dont la réponse reste nulle tient le Minimum dès la première touche
        d.control = BrushControl::Fade;
        d.fadeSteps = 1;
        d.minimum = strength;
        d.curve = ResponseCurve(Points{{0.f, 0.f}, {1.f, 0.f}});
        return d;
    }
    if (d.control != BrushControl::PenPressure) return std::nullopt;
    d.minimum = std::clamp(d.minimum, 0.0f, 1.0f) * strength;
    d.curve = ResponseCurve(Points{{0.f, 0.f}, {1.f, d.minimum < 1 ? (strength - d.minimum) / (1 - d.minimum) : 1.f}});
    return d;
}

// Le Flux d'options d'outil qui ne contiennent que lui, sous 100 %
std::optional<float> loneFlow(const Descriptor& o)
{
    if (o.classId != "PbTl" || o.items.size() != 2 || !o.get("brushPreset") || !o.get("flow")) return std::nullopt;
    const double flow = o.number("flow", 100);
    if (!(flow >= 0 && flow < 100)) return std::nullopt;
    return static_cast<float>(flow / 100);
}

void readSettings(const Descriptor& d, BrushPreset& p, Bitmaps& bitmaps, Report& report)
{
    BrushSettings& b = p.brush;
    p.capturesSize = d.flag("useBrushSize", true);
    b.shapeDynamics.enabled = d.flag("useTipDynamics", false);
    auto& shape = b.shapeDynamics;
    shape.size = dynamic(d, "szVr");
    shape.angle = dynamic(d, "angleDynamics");
    shape.roundness = dynamic(d, "roundnessDynamics");
    shape.size.minimum = fraction(d, "minimumDiameter", shape.size.minimum);
    shape.roundness.minimum = fraction(d, "minimumRoundness", shape.roundness.minimum);
    shape.flipXJitter = d.flag("flipX", false);
    shape.flipYJitter = d.flag("flipY", false);
    shape.tiltScale = fraction(d, "tiltScale", 0, 0, 2);
    shape.brushProjection = d.flag("brushProjection", false);
    auto& scatter = b.scattering;
    scatter.enabled = d.flag("useScatter", false);
    scatter.bothAxes = d.flag("bothAxes", false);
    scatter.count = static_cast<int>(number(d, "Cnt ", 1, 1, 16));
    scatter.scatter = dynamic(d, "scatterDynamics", 10);
    scatter.countJitter = dynamic(d, "countDynamics");
    b.transfer.enabled = d.flag("usePaintDynamics", false);
    b.transfer.flow = dynamic(d, "prVr");
    b.transfer.opacity = dynamic(d, "opVr");
    b.transfer.wetness = dynamic(d, "wtVr");
    b.transfer.mix = dynamic(d, "mxVr");
    auto& c = b.colorDynamics;
    c.enabled = d.flag("useColorDynamics", false);
    c.perTip = d.flag("colorDynamicsPerTip", true);
    c.fgBg = dynamic(d, "clVr");
    c.hueJitter = fraction(d, "H   ");
    c.saturationJitter = fraction(d, "Strt");
    c.brightnessJitter = fraction(d, "Brgh");
    c.purity = fraction(d, "purity", 0, -1);
    b.noise = d.flag("Nose", false);
    b.wetEdges = d.flag("Wtdg", false);
    b.buildUp = d.flag("Rpt ", false);
    // Un Flux seul est la pâleur d'une forme sans réglages d'outil : elle retourne dans le Transfert, et la barre d'options reste
    const Descriptor* o = d.obj("toolOptions");
    if (const auto strength = o ? loneFlow(*o) : std::nullopt)
        if (const auto faint = faintDynamic(b.transfer.flow, *strength)) b.transfer.enabled = true, b.transfer.flow = *faint, o = nullptr;
    if (o) {
        p.capturesToolSettings = true;
        b.opacity = fraction(*o, "Opct", 1);
        b.flow = fraction(*o, "flow", 1);
        b.pressureSize = o->flag("usePressureOverridesSize", false);
        b.pressureOpacity = o->flag("usePressureOverridesOpacity", false);
        auto& s = b.smoothing;
        s.enabled = o->flag("smoothing", s.enabled);
        s.amount = fraction(*o, "smoothingValue", s.amount);
        s.pulledString = o->flag("smoothingRadiusMode", s.pulledString);
        s.catchUp = o->flag("smoothingCatchup", s.catchUp);
        s.catchUpOnEnd = o->flag("smoothingCatchupAtEnd", s.catchUpOnEnd);
        s.adjustForZoom = o->flag("smoothingZoomCompensation", s.adjustForZoom);
        if (o->get("Md  ")) {
            const auto mode = blendFromId(o->enumValue("Md  "));
            if (mode && *mode != BlendMode::PassThrough) b.mode = *mode;
            else report.unsupportedTool = true;
        }
    }
    b.protectTexture = d.flag("protectTexture", false);
    if (d.flag("useTexture", false)) readTexture(d, b.texture, bitmaps, report);
    if (const auto* dual = d.obj("dualBrush"); dual && dual->flag("useDualBrush", false)) readDual(*dual, b.dualBrush, bitmaps, report);
    if (d.flag("useBrushPose", false)) readPose(d, b.pose);
}

BrushPreset basePreset(const std::string& group)
{
    BrushPreset p;
    p.group = group;
    p.brush.pressureSize = false;
    p.brush.spacing = 0.25f;
    return p;
}

std::vector<BrushPreset> legacy(Reader& r, int version, const std::string& group, Report& report)
{
    size_t budget = kMaxDecoded;
    const size_t count = r.u16();
    require(count <= kMaxBrushes);
    std::vector<BrushPreset> out;
    for (size_t i = 0; i < count; ++i) {
        const int type = r.u16();
        Reader body(r.bytes(r.u32()));
        if (type != 1 && type != 2) {
            ++report.skipped;
            continue;
        }
        BrushPreset p = basePreset(group);
        body.skip(4);
        const int spacing = body.u16();
        if (spacing) p.brush.spacing = std::min(10.0f, static_cast<float>(spacing) / 100);
        if (type == 1) {
            const int diameter = std::clamp<int>(body.u16(), 1, kMaxDefinedTip);
            p.name = std::to_string(diameter) + " px Round";
            p.brush.size = static_cast<float>(diameter);
            p.brush.roundness = std::clamp(body.u16() / 100.0f, 0.01f, 1.0f);
            p.brush.angle = body.i16();
            p.brush.hardness = std::min(1.0f, body.u16() / 100.0f);
        } else {
            if (version == 2) {
                const size_t start = body.pos();
                require(body.u32() <= 65536);
                body.seek(start);
                p.name = trim(readUnicode(body));
            }
            p.brush.tipName = p.name; // le nom inventé ci-dessous est celui de la forme, pas de la pointe
            if (p.name.empty()) p.name = "Sampled Brush " + std::to_string(i + 1);
            p.brush.aliased = !body.u8();
            body.skip(8);
            const Sample s = readSample(body, budget, report);
            p.brush.tip = s.tip;
            p.brush.size = s.diameter;
        }
        out.push_back(std::move(p));
    }
    return out;
}

} // namespace

namespace {

// dBrush : pointe à poils ; dTips : érodable ou aérographe, selon dtipsType ou, à défaut, les clés présentes.
std::optional<Report::Tip> unsupportedTip(const Descriptor& t)
{
    if (t.classId == "dBrush") return Report::Bristle;
    if (t.classId != "dTips") return std::nullopt;
    if (const auto type = t.number("dtipsType")) {
        if (static_cast<int64_t>(*type) == 1) return Report::Airbrush;
        if (static_cast<int64_t>(*type) == 0) return Report::Erodible;
    }
    if (t.get("dtipsErodibleTipHeightMap") || t.get("dtipsErodibleTipCustomized")) return Report::Erodible;
    for (const char* key : {"dtipsAirbrushCutoffAngle", "dtipsAirbrushGranularity", "dtipsAirbrushStreakiness", "dtipsAirbrushSplatSize",
                            "dtipsAirbrushSplatCount"})
        if (t.get(key)) return Report::Airbrush;
    return Report::Erodible;
}

} // namespace

std::vector<BrushPreset> read(std::span<const uint8_t> data, const std::string& group, Report& report)
{
    report = {};
    try {
        require(data.size() <= kMaxFileBytes);
        Reader r(data);
        const int version = r.u16();
        const auto library = utf8Prefix(group, 255);
        if (version == 1 || version == 2) return legacy(r, version, library, report);
        const int sub = r.u16();
        require(version >= 6 && version <= 10 && (sub == 1 || sub == 2));
        size_t budget = kMaxDecoded;
        Bitmaps bitmaps(report);
        auto& samples = bitmaps.samples;
        View desc, phry;
        while (!r.atEnd()) {
            require(r.tag() == "8BIM");
            const auto key = r.tag();
            const auto section = r.bytes(r.u32());
            // Certains producteurs incluent l’alignement dans la longueur, d’autres l’omettent.
            const size_t pad = (4 - section.size() % 4) % 4;
            if (pad && r.remaining() >= pad && r.rest().front() == 0) r.skip(pad);
            if (key == "desc") desc = section;
            if (key == "phry") phry = section;
            if (key == "patt") bitmaps.patt.push_back(section);
            if (key != "samp") continue;
            Reader table(section);
            while (table.remaining() >= 4) {
                const size_t length = table.u32();
                if (length == 0) break;
                require(samples.size() < kMaxBrushes);
                Reader entry(table.bytes(length));
                table.skip(std::min(table.remaining(), (4 - length % 4) % 4));
                const auto id = entry.bytes(entry.u8());
                entry.skip(sub == 1 ? 10 : 264);
                bitmaps.byId.emplace(std::string(id.begin(), id.end()), samples.size());
                samples.push_back(readSample(entry, budget, report));
            }
        }
        std::vector<BrushPreset> out;
        Descriptor root;
        require(desc.size() <= kMaxDescriptorBytes && phry.size() <= kMaxDescriptorBytes);
        if (!desc.empty()) {
            Reader block(desc);
            root = readVersioned(block);
        }
        const auto* brushes = root.list("Brsh");
        if (!brushes || brushes->empty()) {
            for (const Sample& s : samples) {
                BrushPreset p = basePreset(library);
                p.name = "Sampled Brush " + std::to_string(out.size() + 1);
                p.brush.tip = s.tip;
                p.brush.size = s.diameter;
                out.push_back(std::move(p));
            }
            return out;
        }
        require(brushes->size() <= kMaxBrushes);
        const auto folders = phry.empty() ? std::nullopt : readPhry(phry, brushes->size(), brushes->size());
        for (size_t i = 0; i < brushes->size(); ++i) {
            const Descriptor* d = (*brushes)[i].desc();
            const auto* t = d ? d->obj("Brsh") : nullptr;
            if (!t) {
                ++report.skipped;
                continue;
            }
            BrushPreset p = basePreset(library);
            p.name = trim(d->text("Nm  ").value_or(""));
            if (p.name.empty()) p.name = "Brush " + std::to_string(i + 1);
            if (const auto kind = unsupportedTip(*t)) {
                report.unsupportedTips[*kind].push_back(p.name);
                continue;
            }
            if (folders) p.folder = (*folders)[i];
            auto& b = p.brush;
            if (bitmaps.sampled(*t)) {
                const Sample* s = bitmaps.sample(*t);
                if (!s) {
                    ++report.skipped;
                    continue;
                }
                b.tip = s->tip;
                b.tipName = trim(t->text("Nm  ").value_or(""));
                if (b.tipName == "Sampled Tip") b.tipName.clear(); // écrit par Imagine avant que les pointes aient un nom
                b.size = s->diameter;
            }
            b.size = number(*t, "Dmtr", b.size, 0.5f, kMaxDefinedTip);
            b.hardness = fraction(*t, "Hrdn", b.hardness);
            b.angle = number(*t, "Angl", 0, -360, 360);
            b.roundness = fraction(*t, "Rndn", 1, 0.01f);
            b.spacing = fraction(*t, "Spcn", 0.25f, 0.01f, 10);
            b.spacingEnabled = t->flag("Intr", true);
            b.flipX = t->flag("flipX", false);
            b.flipY = t->flag("flipY", false);
            readSettings(*d, p, bitmaps, report);
            out.push_back(std::move(p));
        }
        return out;
    } catch (const InvalidFile&) {
        return {};
    } catch (const PsdError&) {
        return {};
    }
}

namespace {

Value percent(float value) { return Value::unit("#Prc", value * 100.0); }

Value encodeDynamic(const BrushDynamic& d)
{
    const int control = d.control == BrushControl::Rotation ? 8 :
        static_cast<int>(std::find(std::begin(controls), std::end(controls), d.control) - std::begin(controls));
    return Value::obj(Descriptor("brVr").with("bVTy", Value::integer(control))
                          .with("fStp", Value::integer(std::clamp(d.fadeSteps, 1, 9999)))
                          .with("jitter", percent(d.jitter)).with("Mnm ", percent(d.minimum)));
}

Value whole(float value) { return Value::integer(static_cast<int>(std::lround(value))); }

Value encodeMask(MaskMode m) { return Value::enumeration("BlnM", kMaskCodes[static_cast<size_t>(m)]); }

// ids : identifiants des bitmaps de la forme dans le fichier
struct BitmapIds {
    std::string tip, dual, texture, textureName;
};

Descriptor encodeDual(const DualBrush& b, const std::string& id)
{
    Descriptor d("dualBrush");
    d.with("useDualBrush", Value::boolean(b.enabled));
    if (!b.enabled) return d;
    Descriptor tip(b.tip ? "sampledBrush" : "computedBrush");
    if (b.tip) tip.with("Nm  ", Value::str("Sampled Tip")).with("sampledData", Value::str(id));
    tip.with("Dmtr", Value::unit("#Pxl", b.size)).with("Hrdn", percent(b.hardness)).with("Angl", Value::unit("#Ang", b.angle))
        .with("Rndn", percent(b.roundness)).with("Spcn", percent(b.spacing)).with("Intr", Value::boolean(true))
        .with("flipX", Value::boolean(false)).with("flipY", Value::boolean(false));
    d.with("Flip", Value::boolean(b.flip)).with("Brsh", Value::obj(std::move(tip))).with("BlnM", encodeMask(b.mode))
        .with("useScatter", Value::boolean(b.scatter > 0 || b.count > 1)).with("Spcn", percent(1)).with("Cnt ", Value::dbl(std::clamp(b.count, 1, 16)))
        .with("bothAxes", Value::boolean(b.bothAxes)).with("countDynamics", encodeDynamic({})).with("scatterDynamics", encodeDynamic({.jitter = b.scatter}));
    return d;
}

void encodeTexture(Descriptor& d, const BrushTexture& t, const BitmapIds& ids)
{
    d.with("useTexture", Value::boolean(t.enabled));
    if (!t.enabled) return;
    d.with("TxtC", Value::boolean(t.eachTip)).with("interpretation", Value::boolean(true)).with("textureBlendMode", encodeMask(t.mode))
        .with("textureDepth", percent(t.depth)).with("minimumDepth", percent(t.depthJitter.minimum)).with("textureDepthDynamics", encodeDynamic(t.depthJitter))
        .with("Txtr", Value::obj(Descriptor("Ptrn").with("Nm  ", Value::str(ids.textureName)).with("Idnt", Value::str(ids.texture))))
        .with("textureScale", percent(t.scale)).with("InvT", Value::boolean(t.invert)).with("textureBrightness", whole(t.brightness * 150))
        .with("textureContrast", whole(t.contrast * (t.contrast < 0 ? 50 : 100)));
}

void encodePose(Descriptor& d, const BrushPose& p)
{
    d.with("useBrushPose", Value::boolean(p.enabled));
    if (!p.enabled) return;
    d.with("overridePoseAngle", Value::boolean(p.overrideRotation)).with("overridePoseTiltX", Value::boolean(p.overrideTiltX))
        .with("overridePoseTiltY", Value::boolean(p.overrideTiltY)).with("overridePosePressure", Value::boolean(p.overridePressure))
        .with("brushPosePressure", percent(p.pressure)).with("brushPoseTiltX", whole(p.tiltX / 0.9f)).with("brushPoseTiltY", whole(p.tiltY / 0.9f))
        .with("brushPoseAngle", whole(p.rotation));
}

Descriptor encodeBrush(const BrushPreset& p, const BitmapIds& ids, Report& report)
{
    const auto& b = p.brush;
    Descriptor tip(b.tip ? "sampledBrush" : "computedBrush");
    if (b.tip) tip.with("Nm  ", Value::str(trim(b.tipName))).with("sampledData", Value::str(ids.tip));
    else tip.with("Hrdn", percent(b.hardness));
    tip.with("Dmtr", Value::unit("#Pxl", b.size)).with("Angl", Value::unit("#Ang", b.angle))
        .with("Rndn", percent(b.roundness)).with("Spcn", percent(b.spacing)).with("Intr", Value::boolean(b.spacingEnabled))
        .with("flipX", Value::boolean(b.flipX)).with("flipY", Value::boolean(b.flipY));
    Descriptor d("brushPreset");
    d.with("Nm  ", Value::str(p.name)).with("Brsh", Value::obj(std::move(tip))).with("useBrushSize", Value::boolean(p.capturesSize));
    const auto& shape = b.shapeDynamics;
    d.with("useTipDynamics", Value::boolean(shape.enabled));
    if (shape.enabled) {
        d.with("flipX", Value::boolean(shape.flipXJitter)).with("flipY", Value::boolean(shape.flipYJitter))
            .with("brushProjection", Value::boolean(shape.brushProjection)).with("tiltScale", percent(shape.tiltScale))
            .with("minimumDiameter", percent(shape.size.minimum)).with("minimumRoundness", percent(shape.roundness.minimum))
            .with("szVr", encodeDynamic(shape.size)).with("angleDynamics", encodeDynamic(shape.angle))
            .with("roundnessDynamics", encodeDynamic(shape.roundness));
    }
    const auto& scatter = b.scattering;
    d.with("useScatter", Value::boolean(scatter.enabled));
    if (scatter.enabled) {
        d.with("Cnt ", Value::integer(scatter.count)).with("bothAxes", Value::boolean(scatter.bothAxes))
            .with("countDynamics", encodeDynamic(scatter.countJitter)).with("scatterDynamics", encodeDynamic(scatter.scatter));
    }
    d.with("dualBrush", Value::obj(encodeDual(b.dualBrush, ids.dual)));
    encodeTexture(d, b.texture, ids);
    d.with("protectTexture", Value::boolean(b.protectTexture));
    encodePose(d, b.pose);
    const FileFlow paint = fileFlow(p);
    d.with("usePaintDynamics", Value::boolean(b.transfer.enabled));
    if (b.transfer.enabled) {
        d.with("prVr", encodeDynamic(paint.dynamic)).with("opVr", encodeDynamic(b.transfer.opacity))
            .with("wtVr", encodeDynamic(b.transfer.wetness)).with("mxVr", encodeDynamic(b.transfer.mix));
    }
    const auto& c = b.colorDynamics;
    d.with("useColorDynamics", Value::boolean(c.enabled));
    if (c.enabled) {
        d.with("clVr", encodeDynamic(c.fgBg)).with("H   ", percent(c.hueJitter)).with("Strt", percent(c.saturationJitter))
            .with("Brgh", percent(c.brightnessJitter)).with("purity", percent(c.purity)).with("colorDynamicsPerTip", Value::boolean(c.perTip));
    }
    d.with("Nose", Value::boolean(b.noise)).with("Wtdg", Value::boolean(b.wetEdges)).with("Rpt ", Value::boolean(b.buildUp));
    if (p.capturesToolSettings) {
        const auto& s = b.smoothing;
        Descriptor o("PbTl");
        o.with("brushPreset", Value::boolean(true)).with("flow", Value::integer(wholePercent(paint.flow)))
            .with("Md  ", blendValue(b.mode)).with("Opct", Value::integer(static_cast<int>(std::lround(b.opacity * 100))))
            .with("smoothing", Value::boolean(s.enabled)).with("smoothingValue", Value::dbl(s.amount * 100.0))
            .with("smoothingRadiusMode", Value::boolean(s.pulledString)).with("smoothingCatchup", Value::boolean(s.catchUp))
            .with("smoothingCatchupAtEnd", Value::boolean(s.catchUpOnEnd)).with("smoothingZoomCompensation", Value::boolean(s.adjustForZoom))
            .with("usePressureOverridesSize", Value::boolean(b.pressureSize)).with("usePressureOverridesOpacity", Value::boolean(b.pressureOpacity));
        if (blendFromId(o.enumValue("Md  ")) != b.mode || b.pressureFlow) report.unsupportedTool = true;
        d.with("toolOptions", Value::obj(std::move(o)));
        report.capturedFlow |= wholePercent(paint.flow) != wholePercent(b.flow);
    } else if (wholePercent(paint.flow) < 100) {
        // Le fichier n'a pas d'autre place pour la pâleur ; la lecture la remet dans le Transfert
        d.with("toolOptions", Value::obj(Descriptor("PbTl").with("brushPreset", Value::boolean(true)).with("flow", Value::integer(wholePercent(paint.flow)))));
        report.faint = true;
    }
    report.unsupportedTool |= b.aliased || b.square || (b.buildUp && b.buildUpRate != 10) || p.eraserPencil;
    const auto curved = [](bool on, std::initializer_list<const BrushDynamic*> all) {
        return on && std::any_of(all.begin(), all.end(), [](const BrushDynamic* v) { return v->control != BrushControl::Off && !v->curve.linear(); });
    };
    report.responseCurves |= curved(shape.enabled, {&shape.size, &shape.roundness}) || curved(scatter.enabled, {&scatter.scatter, &scatter.countJitter}) ||
                             curved(b.texture.enabled, {&b.texture.depthJitter}) || curved(c.enabled, {&c.fgBg}) ||
                             curved(b.transfer.enabled, {&b.transfer.opacity, &paint.dynamic, &b.transfer.wetness, &b.transfer.mix});
    return d;
}

// Un même bitmap ne paraît qu’une fois, même si plusieurs formes l’utilisent à des diamètres différents.
std::string sampleId(const BrushTip& tip)
{
    uint64_t hash = 0xcbf29ce484222325ull;
    const bool bytes = tip.eightBit();
    for (size_t i = 0; i < tip.data.size(); ++i) {
        if (!bytes) hash = (hash ^ (tip.data[i] >> 8)) * 0x100000001b3ull;
        hash = (hash ^ (bytes ? tip.byte(i) : tip.data[i] & 0xff)) * 0x100000001b3ull;
    }
    char buf[40];
    std::snprintf(buf, sizeof buf, "%08x-%04x-%04x-%04x-%012llx", static_cast<unsigned>(hash >> 32),
                  static_cast<unsigned>(tip.width), static_cast<unsigned>(tip.height), static_cast<unsigned>((hash >> 16) & 0xffff),
                  static_cast<unsigned long long>(hash & 0xffffffffffffull));
    return buf;
}

// Octets d'un bitmap : 8 bits quand toutes ses valeurs y tiennent, sinon 16 bits gros-boutistes
Bytes encodeGrays(const BrushTip& tip, int& depth)
{
    const size_t n = tip.data.size();
    depth = tip.eightBit() ? 8 : 16;
    Bytes raw(depth == 8 ? n : 2 * n);
    for (size_t i = 0; i < n; ++i) {
        if (depth == 8) raw[i] = tip.byte(i);
        else {
            raw[2 * i] = static_cast<uint8_t>(tip.data[i] >> 8);
            raw[2 * i + 1] = static_cast<uint8_t>(tip.data[i]);
        }
    }
    return raw;
}

// Un motif en gris, à l'écriture du bloc patt
Pattern grayPattern(const BrushTip& tile, std::string name)
{
    Pattern p;
    p.name = std::move(name);
    p.width = tile.width;
    p.height = tile.height;
    int depth = 8;
    const Bytes raw = encodeGrays(tile, depth);
    auto color = std::make_shared<DocumentColor>();
    color->format = {ColorMode::Grayscale, depth == 16 ? SampleType::U16 : SampleType::U8};
    PixelClip clip;
    clip.size = {0, 0, tile.width, tile.height};
    clip.plane.pixels.setColor(color);
    const std::array<View, 2> planes{View(raw), View()};
    fillTiles(clip.plane.pixels, *color, tile.width, tile.height, planes);
    p.rgba.resize(tile.data.size() * 4);
    clip.plane.pixels.readRect(clip.size, p.rgba.data(), static_cast<std::ptrdiff_t>(tile.width) * 4);
    p.exact = std::make_shared<const PixelClip>(std::move(clip));
    return p;
}

void writeSample(Writer& w, const BrushTip& tip, const std::string& id)
{
    const size_t start = w.begin();
    w.u8(static_cast<uint8_t>(id.size()));
    w.tag(id);
    const auto bounds = [&] {
        w.u32(0);
        w.u32(0);
        w.i32(tip.height);
        w.i32(tip.width);
    };
    int depth = 8;
    const Bytes raw = encodeGrays(tip, depth);
    const Bytes rle = encodePlanes(Compression::Rle, raw, tip.width, tip.height, 1, depth, false);
    const bool packed = rle.size() < raw.size();
    const Bytes& data = packed ? rle : raw;
    // Liste de plans de la version 6.2. Seul le dernier des 56 plans est présent.
    constexpr uint32_t channels = 56;
    const auto length = static_cast<uint32_t>(4 + 16 + 2 + 1 + data.size());
    w.u16(1);
    w.u16(0);
    w.u32(3);
    w.u32(16 + 4 + (channels - 1) * 4 + 8 + length + 8);
    bounds();
    w.u32(channels);
    for (unsigned i = 1; i < channels; ++i) w.u32(0);
    w.u32(1);
    w.u32(length);
    w.u32(static_cast<uint32_t>(depth));
    bounds();
    w.u16(static_cast<uint16_t>(depth));
    w.u8(packed ? 1 : 0);
    w.bytes(data);
    w.u64(0); // masques absents
    w.end(start);
    w.pad(4, start);
}

} // namespace

std::vector<uint8_t> write(std::span<const BrushPreset> presets, Report& report)
{
    report = {};
    try {
        require(!presets.empty() && presets.size() <= kMaxBrushes);
        Writer w;
        w.u16(6);
        w.u16(2);
        w.tag("8BIMsamp");
        const auto start = w.begin();
        std::unordered_map<std::string, const BrushTip*> samples;
        std::unordered_map<const BrushTip*, std::string> ids;
        std::vector<std::vector<std::string>> folders;
        std::vector<Value> items;
        std::vector<NamedPattern> textures;
        std::unordered_map<std::string, std::pair<std::string, std::shared_ptr<const BrushTip>>> textureNames; // par identifiant
        size_t decoded = 0, paths = 0;
        const auto check = [&](const BrushTip& t) { require(t.valid() && t.width <= kMaxEdge && t.height <= kMaxEdge); };
        const auto charge = [&](const BrushTip& t) {
            decoded += t.data.size() * (t.eightBit() ? 1 : 2);
            require(decoded <= kMaxDecoded);
        };
        const auto sampleOf = [&](const BrushTip* t) -> std::string {
            if (!t) return {};
            check(*t);
            if (const auto it = ids.find(t); it != ids.end()) return it->second;
            const std::string id = sampleId(*t);
            ids.emplace(t, id);
            const auto [same, added] = samples.emplace(id, t);
            if (added) {
                charge(*t);
                writeSample(w, *t, id);
            } else require(same->second->data == t->data);
            return id;
        };
        // Un motif calculé est dessiné : le format ne tient que des images
        const auto textureOf = [&](const BrushPattern& pattern, BitmapIds& to) {
            std::shared_ptr<const BrushTip> tile = pattern.tile;
            if (!tile) {
                const auto grays = proceduralPattern(pattern.style, pattern.size, pattern.seed);
                auto drawn = std::make_shared<BrushTip>();
                drawn->width = drawn->height = static_cast<int>(std::lround(std::sqrt(static_cast<double>(grays.size()))));
                drawn->data.reserve(grays.size());
                for (float v : grays) drawn->data.push_back(static_cast<uint16_t>(std::clamp(v, 0.0f, 1.0f) * 65535 + 0.5f));
                tile = std::move(drawn);
            }
            check(*tile);
            to.texture = sampleId(*tile);
            const auto [it, added] = textureNames.try_emplace(to.texture);
            if (added) {
                charge(*tile);
                it->second = {"Brush Texture " + std::to_string(textures.size() + 1), tile};
                textures.push_back({to.texture, grayPattern(*tile, it->second.first)});
            } else require(it->second.second->data == tile->data);
            to.textureName = it->second.first;
        };
        for (const BrushPreset& p : presets) {
            require(!trim(p.name).empty() && p.folder.size() <= kMaxFolderDepth);
            for (const auto& name : p.folder) {
                require(!name.empty() && trim(name) == name && utf8Length(name) <= kMaxFolderName);
                paths += name.size() + kFolderNameOverhead;
                require(paths <= kMaxFolderBytes);
            }
            folders.push_back(p.folder);
            BitmapIds bitmaps;
            bitmaps.tip = sampleOf(p.brush.tip.get());
            if (p.brush.dualBrush.enabled) bitmaps.dual = sampleOf(p.brush.dualBrush.tip.get());
            if (p.brush.texture.enabled) textureOf(p.brush.texture.pattern, bitmaps);
            items.push_back(Value::obj(encodeBrush(p, bitmaps, report)));
        }
        w.end(start);
        if (!textures.empty()) {
            const Bytes block = writePatterns(textures);
            w.tag("8BIMpatt");
            const size_t pos = w.begin();
            w.bytes(block);
            w.pad(4, pos);
            require(w.out.size() <= kMaxFileBytes);
            w.end(pos);
        }
        const auto section = [&](const char* key, const Descriptor& descriptor) {
            w.tag("8BIM");
            w.tag(key);
            const size_t pos = w.begin();
            writeVersioned(w, descriptor);
            w.pad(4, pos);
            require(w.out.size() - pos <= kMaxDescriptorBytes && w.out.size() <= kMaxFileBytes);
            w.end(pos);
        };
        section("desc", Descriptor().with("Brsh", Value::listOf(std::move(items))));
        if (paths) section("phry", hierarchyDescriptor(folders));
        return std::move(w.out);
    } catch (const InvalidFile&) {
        return {};
    } catch (const PsdError&) {
        return {};
    }
}

} // namespace img::abr

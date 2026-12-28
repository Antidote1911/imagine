#include "psdstyle.h"

#include "pat.h"

#include "psdpixels.h"

#include "../pixelsource.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace img::psd {
namespace {

struct BlendName {
    BlendMode mode;
    const char *key, *id, *longId;
};
constexpr BlendName kBlends[] = {
    {BlendMode::Normal, "norm", "Nrml", "normal"},
    {BlendMode::Dissolve, "diss", "Dslv", "dissolve"},
    {BlendMode::Darken, "dark", "Drkn", "darken"},
    {BlendMode::Multiply, "mul ", "Mltp", "multiply"},
    {BlendMode::ColorBurn, "idiv", "CBrn", "colorBurn"},
    {BlendMode::LinearBurn, "lbrn", "linearBurn", "linearBurn"},
    {BlendMode::DarkerColor, "dkCl", "darkerColor", "darkerColor"},
    {BlendMode::Lighten, "lite", "Lghn", "lighten"},
    {BlendMode::Screen, "scrn", "Scrn", "screen"},
    {BlendMode::ColorDodge, "div ", "CDdg", "colorDodge"},
    {BlendMode::Add, "lddg", "linearDodge", "linearDodge"},
    {BlendMode::LighterColor, "lgCl", "lighterColor", "lighterColor"},
    {BlendMode::Overlay, "over", "Ovrl", "overlay"},
    {BlendMode::SoftLight, "sLit", "SftL", "softLight"},
    {BlendMode::HardLight, "hLit", "HrdL", "hardLight"},
    {BlendMode::VividLight, "vLit", "vividLight", "vividLight"},
    {BlendMode::LinearLight, "lLit", "linearLight", "linearLight"},
    {BlendMode::PinLight, "pLit", "pinLight", "pinLight"},
    {BlendMode::HardMix, "hMix", "hardMix", "hardMix"},
    {BlendMode::Difference, "diff", "Dfrn", "difference"},
    {BlendMode::Exclusion, "smud", "Xclu", "exclusion"},
    {BlendMode::Subtract, "fsub", "blendSubtraction", "blendSubtraction"},
    {BlendMode::Divide, "fdiv", "blendDivide", "blendDivide"},
    {BlendMode::Hue, "hue ", "H   ", "hue"},
    {BlendMode::Saturation, "sat ", "Strt", "saturation"},
    {BlendMode::Color, "colr", "Clr ", "color"},
    {BlendMode::Luminosity, "lum ", "Lmns", "luminosity"},
    {BlendMode::PassThrough, "pass", "passThrough", "passThrough"},
};

float num(const Descriptor& d, std::string_view key, float fallback)
{
    return static_cast<float>(d.number(key, fallback));
}

float percent(const Descriptor& d, std::string_view key, float fallback)
{
    return num(d, key, fallback * 100) / 100;
}

Rgb hsbToRgb(float h, float s, float v)
{
    h = std::isfinite(h) ? h - 360 * std::floor(h / 360) : 0;
    h /= 60;
    s = std::clamp(s, 0.f, 1.f);
    v = std::clamp(v, 0.f, 1.f);
    const float f = h - std::floor(h);
    const float p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    switch (static_cast<int>(h)) {
    case 0: return {v, t, p};
    case 1: return {q, v, p};
    case 2: return {p, v, t};
    case 3: return {p, q, v};
    case 4: return {t, p, v};
    default: return {v, p, q};
    }
}

Value prc(double v) { return Value::unit("#Prc", v); }
Value pxl(double v) { return Value::unit("#Pxl", v); }
Value ang(double v) { return Value::unit("#Ang", v); }

// Arrêts triés et leurs milieux : le milieu d'un segment est écrit sur son arrêt de droite.
template <typename T>
void sortStops(std::vector<std::pair<float, T>>& stops, std::vector<float>& mids)
{
    std::vector<size_t> order(stops.size());
    std::iota(order.begin(), order.end(), size_t{0});
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return stops[a].first < stops[b].first; });
    std::vector<std::pair<float, T>> s;
    std::vector<float> m;
    for (size_t i = 0; i < order.size(); ++i) {
        s.push_back(stops[order[i]]);
        if (i) m.push_back(mids[order[i]]);
    }
    stops = std::move(s);
    mids = std::move(m);
    if (std::all_of(mids.begin(), mids.end(), [](float v) { return std::abs(v - 0.5f) < 1e-3f; })) mids.clear();
}

// Un dégradé « Bruit » d'une seule couleur reste lisible ; les autres n'ont pas d'arrêts.
std::optional<Rgb> constantNoise(const Descriptor& g)
{
    if (g.enumValue("GrdF") != "ClNs" || g.enumValue("ClrS") != "RGBC" || g.flag("ShTr", false)) return std::nullopt;
    const auto *lo = g.list("Mnm "), *hi = g.list("Mxm ");
    if (!lo || !hi || lo->size() != 4 || hi->size() != 4) return std::nullopt;
    Rgb c{};
    for (size_t i = 0; i < 3; ++i) {
        const Value &a = (*lo)[i], &b = (*hi)[i];
        if (!a.isNumber() || a.number != b.number || a.number < 0 || a.number > 100) return std::nullopt;
        c[i] = static_cast<float>(a.number / 100);
    }
    return c;
}

FillContent gradientFrom(const Descriptor& d, const CmykSpace* cmyk, bool* burst = nullptr)
{
    FillContent f;
    f.kind = FillContent::Kind::Gradient;
    if (const Descriptor* g = d.obj("Grad")) {
        if (const auto* l = g->list("Clrs"))
            for (const Value& v : *l)
                if (const Descriptor* s = v.desc())
                    if (const Descriptor* c = s->obj("Clr "))
                        if (const auto rgb = colorFromDesc(*c, cmyk, &f.inks)) {
                            f.stops.emplace_back(num(*s, "Lctn", 0) / 4096, *rgb);
                            f.midpoints.push_back(num(*s, "Mdpn", 50) / 100);
                        }
        if (const auto* l = g->list("Trns"))
            for (const Value& v : *l)
                if (const Descriptor* s = v.desc()) {
                    f.opacity.emplace_back(num(*s, "Lctn", 0) / 4096, num(*s, "Opct", 100) / 100);
                    f.opacityMidpoints.push_back(num(*s, "Mdpn", 50) / 100);
                }
        f.smoothness = std::clamp(num(*g, "Intr", 0) / 4096, 0.f, 1.f);
        if (f.stops.empty())
            if (const auto c = constantNoise(*g)) {
                f.stops = {{0.f, *c}, {1.f, *c}};
                f.midpoints = {0.5f, 0.5f};
            }
    }
    if (f.stops.empty()) {
        f.stops = {{0.f, {0, 0, 0}}, {1.f, {1, 1, 1}}};
        f.midpoints = {0.5f, 0.5f};
    }
    sortStops(f.stops, f.midpoints);
    sortStops(f.opacity, f.opacityMidpoints);
    // Une rangée entièrement opaque peut contenir des poignées éditables, même si les pixels restent identiques.
    if (f.opacity.size() == 2 && f.opacity.front().first == 0 && f.opacity.back().first == 1 &&
        f.opacity.front().second == 1 && f.opacity.back().second == 1 && f.opacityMidpoints.empty()) {
        f.opacity.clear();
        f.opacityMidpoints.clear();
    }
    std::string method = d.enumValue("gradientsInterpolationMethod");
    if (method.empty()) method = d.enumValue("gs99");
    f.method = methodFrom(method);
    const std::string style = d.enumValue("Type");
    f.style = style == "Rdl " ? GradientType::Radial
              : style == "Angl" ? GradientType::Angle
              : style == "Rflc" ? GradientType::Reflected
              : style == "Dmnd" ? GradientType::Diamond
                                : GradientType::Linear;
    if (burst) *burst = style == "shapeburst";
    f.angle = num(d, "Angl", 90);
    f.scale = percent(d, "Scl ", 1);
    if (const Descriptor* o = d.obj("Ofst")) {
        f.offsetX = std::clamp(percent(*o, "Hrzn", 0), -100.f, 100.f);
        f.offsetY = std::clamp(percent(*o, "Vrtc", 0), -100.f, 100.f);
    }
    f.reverse = d.flag("Rvrs", false);
    f.dither = d.flag("Dthr", false);
    f.align = d.flag("Algn", true);
    return f;
}

int midpoint(const std::vector<float>& mids, size_t stop)
{
    const float m = stop && stop - 1 < mids.size() ? mids[stop - 1] : 0.5f;
    return static_cast<int>(std::lround(std::clamp(m, 0.05f, 0.95f) * 100));
}

// Les arrêts s'écrivent dans l'ordre des positions, comme le rendu les lit ; les milieux vont déjà par rang (PhotoCraft #24795)
Descriptor gradientDesc(const FillContent& given)
{
    FillContent f = given;
    std::ranges::stable_sort(f.stops, {}, &decltype(f.stops)::value_type::first);
    std::ranges::stable_sort(f.opacity, {}, &decltype(f.opacity)::value_type::first);
    std::vector<Value> colors, opacities;
    for (size_t i = 0; i < f.stops.size(); ++i)
        colors.push_back(Value::obj(Descriptor("Clrt")
                                        .with("Clr ", Value::obj(colorToDesc(f.stops[i].second, &f.inks)))
                                        .with("Type", Value::enumeration("Clry", "UsrS"))
                                        .with("Lctn", Value::integer(static_cast<int>(std::lround(f.stops[i].first * 4096))))
                                        .with("Mdpn", Value::integer(midpoint(f.midpoints, i)))));
    std::vector<std::pair<float, float>> op = f.opacity;
    if (op.empty()) op = {{0.f, 1.f}, {1.f, 1.f}};
    else if (op.size() == 1) op = {{0.f, op[0].second}, {1.f, op[0].second}};
    for (size_t i = 0; i < op.size(); ++i)
        opacities.push_back(Value::obj(Descriptor("TrnS")
                                           .with("Opct", prc(op[i].second * 100))
                                           .with("Lctn", Value::integer(static_cast<int>(std::lround(op[i].first * 4096))))
                                           .with("Mdpn", Value::integer(midpoint(f.opacityMidpoints, i)))));
    return Descriptor("Grdn")
        .with("Nm  ", Value::str("Custom"))
        .with("GrdF", Value::enumeration("GrdF", "CstS"))
        .with("Intr", Value::dbl(std::round(std::clamp(f.smoothness, 0.f, 1.f) * 4096)))
        .with("Clrs", Value::listOf(std::move(colors)))
        .with("Trns", Value::listOf(std::move(opacities)));
}

const char* gradientStyle(GradientType t)
{
    switch (t) {
    case GradientType::Radial: return "Rdl ";
    case GradientType::Angle: return "Angl";
    case GradientType::Reflected: return "Rflc";
    case GradientType::Diamond: return "Dmnd";
    case GradientType::Linear: break;
    }
    return "Lnr ";
}

bool needsMethod(const FillContent& f)
{
    return f.method != GradientMethod::Classic || f.smoothness > 0;
}

// Le motif nommé par un descripteur « Ptrn » : par identifiant d'abord, puis par nom.
Pattern findPattern(const Descriptor& d, const Context& c)
{
    Pattern p;
    const Descriptor* r = d.obj("Ptrn");
    if (!r) return p;
    p.name = r->text("Nm  ").value_or("");
    const std::string id = r->text("Idnt").value_or("");
    for (const NamedPattern& n : c.patterns)
        if (!id.empty() && n.id == id) return {p.name.empty() ? n.pattern.name : p.name, n.pattern.width, n.pattern.height, n.pattern.rgba, n.pattern.exact};
    for (const NamedPattern& n : c.patterns)
        if (!p.name.empty() && n.pattern.name == p.name) return n.pattern;
    c.warn("Motif « " + p.name + " » absent du fichier.");
    return p;
}

// Identifiant du motif dans le fichier écrit : le sien s'il y est déjà, sinon un nouveau, tiré de ses pixels.
std::string patternUuid(const Pattern& p)
{
    uint64_t h[2] = {0xcbf29ce484222325ull, 0x84222325cbf29ce4ull};
    const auto mix = [&](uint8_t b) {
        h[0] = (h[0] ^ b) * 0x100000001b3ull;
        h[1] = (h[1] ^ static_cast<uint8_t>(b + 89)) * 0x100000001b3ull;
    };
    for (const char ch : p.name) mix(static_cast<uint8_t>(ch));
    mix(static_cast<uint8_t>(p.width));
    for (const uint8_t b : p.rgba) mix(b);
    if (p.exact)
        for (const uint8_t b : clipBytes(*p.exact)) mix(b);
    char id[40];
    std::snprintf(id, sizeof id, "%08x-%04x-%04x-%04x-%012llx", static_cast<unsigned>(h[0] >> 32), static_cast<unsigned>(h[0] >> 16 & 0xffff),
                  static_cast<unsigned>(0x4000 | (h[0] & 0x0fff)), static_cast<unsigned>(0x8000 | (h[1] >> 48 & 0x3fff)),
                  static_cast<unsigned long long>(h[1] & 0xffffffffffffull));
    return id;
}

std::string patternId(const Pattern& p, Context& c)
{
    for (const NamedPattern& n : c.patterns)
        if (n.pattern.name == p.name && n.pattern.width == p.width && n.pattern.height == p.height && n.pattern.rgba == p.rgba && sameClip(n.pattern.exact, p.exact)) return n.id;
    const auto id = patternUuid(p);
    if (p.valid()) c.patterns.push_back({id, p});
    return id;
}

Descriptor patternDesc(const Pattern& p, Context& c)
{
    return Descriptor("Ptrn").with("Nm  ", Value::str(p.name)).with("Idnt", Value::str(patternId(p, c)));
}

void placePattern(Descriptor& d, float angle, bool link, float x, float y)
{
    if (angle != 0) d.with("Angl", ang(angle));
    d.with("Algn", Value::boolean(link));
    d.with("phase", Value::obj(Descriptor("Pnt ").with("Hrzn", Value::dbl(x)).with("Vrtc", Value::dbl(y))));
}

Pattern fillPatternOf(const FillContent& f)
{
    return {f.patternName, f.patternWidth, f.patternHeight, f.patternPixels, f.patternExact};
}

} // namespace

GradientMethod methodFrom(const std::string& code)
{
    return code == "Perc" ? GradientMethod::Perceptual : code == "Lnr " ? GradientMethod::Linear : code == "Smoo" ? GradientMethod::Smooth : GradientMethod::Classic;
}

const char* methodCode(GradientMethod m)
{
    switch (m) {
    case GradientMethod::Perceptual: return "Perc";
    case GradientMethod::Linear: return "Lnr ";
    case GradientMethod::Smooth: return "Smoo";
    case GradientMethod::Classic:
    case GradientMethod::Stripes: break; // Bandes : pas de code connu, gardé en Classique
    }
    return "Gcls";
}

BlendMode blendFromKey(std::string_view key, bool* known)
{
    for (const BlendName& b : kBlends)
        if (key == b.key) {
            if (known) *known = true;
            return b.mode;
        }
    if (known) *known = false;
    return BlendMode::Normal;
}

const char* blendKey(BlendMode m)
{
    for (const BlendName& b : kBlends)
        if (m == b.mode) return b.key;
    return "norm";
}

std::optional<BlendMode> blendFromId(std::string_view id)
{
    for (const BlendName& b : kBlends)
        if (id == b.id || id == b.longId || id == b.key) return b.mode;
    return std::nullopt;
}

Value blendValue(BlendMode m, bool longName)
{
    for (const BlendName& b : kBlends)
        if (m == b.mode) return Value::enumeration("BlnM", longName ? b.longId : b.id);
    return Value::enumeration("BlnM", longName ? "normal" : "Nrml");
}

std::optional<Rgb> legacyColor(int space, const std::array<uint16_t, 4>& c, const CmykSpace* cmyk)
{
    const auto n = [&](size_t i) { return static_cast<float>(c[i]) / 65535; };
    switch (space) {
    case 0: return Rgb{n(0), n(1), n(2)};
    case 1: return hsbToRgb(n(0) * 360, n(1), n(2));
    case 2: return cmykToRgb({1 - n(0), 1 - n(1), 1 - n(2), 1 - n(3)}, cmyk);
    case 7:
        return labToSrgb({static_cast<float>(std::min<uint16_t>(c[0], 10000)) / 100, static_cast<float>(static_cast<int16_t>(c[1])) / 100,
                          static_cast<float>(static_cast<int16_t>(c[2])) / 100});
    case 8: {
        const float v = 1 - static_cast<float>(std::min<uint16_t>(c[0], 10000)) / 10000;
        return Rgb{v, v, v};
    }
    default: return std::nullopt;
    }
}

std::optional<Rgb> colorFromDesc(const Descriptor& d, const CmykSpace* cmyk, ExactInks* inks)
{
    const auto all = [&](std::initializer_list<const char*> keys) -> std::optional<std::array<float, 4>> {
        std::array<float, 4> out{};
        size_t i = 0;
        for (const char* k : keys) {
            const auto v = d.number(k);
            if (!v) return std::nullopt;
            out[i++] = static_cast<float>(*v);
        }
        return out;
    };
    if (d.classId == "CMYC") {
        const auto v = all({"Cyn ", "Mgnt", "Ylw ", "Blck"});
        if (!v) return std::nullopt;
        const ExactInks::Cmyk k{(*v)[0] / 100, (*v)[1] / 100, (*v)[2] / 100, (*v)[3] / 100};
        const Rgb shown = cmykToRgb(k, cmyk);
        if (!inks || !std::ranges::all_of(k, [](float x) { return std::isfinite(x); })) return shown;
        return inks->add(shown, {std::clamp(k[0], 0.f, 1.f), std::clamp(k[1], 0.f, 1.f), std::clamp(k[2], 0.f, 1.f), std::clamp(k[3], 0.f, 1.f)});
    }
    if (d.classId == "Grsc") {
        const auto v = all({"Gry "});
        if (!v) return std::nullopt;
        const float g = 1 - (*v)[0] / 100;
        return Rgb{g, g, g};
    }
    if (d.classId == "LbCl") {
        const auto v = all({"Lmnc", "A   ", "B   "});
        if (!v) return std::nullopt;
        return labToSrgb({(*v)[0], (*v)[1], (*v)[2]});
    }
    if (d.classId == "HSBC") {
        const auto v = all({"H   ", "Strt", "Brgh"});
        if (!v) return std::nullopt;
        return hsbToRgb((*v)[0], (*v)[1] / 100, (*v)[2] / 100);
    }
    if (d.get("redFloat")) {
        const auto v = all({"redFloat", "greenFloat", "blueFloat"});
        if (!v) return std::nullopt;
        return Rgb{fromPsdComponent((*v)[0]), fromPsdComponent((*v)[1]), fromPsdComponent((*v)[2])};
    }
    const auto v = all({"Rd  ", "Grn ", "Bl  "});
    if (!v) return std::nullopt;
    return Rgb{fromPsdComponent((*v)[0] / 255), fromPsdComponent((*v)[1] / 255), fromPsdComponent((*v)[2] / 255)};
}

Descriptor colorToDesc(const Rgb& c, const ExactInks* inks)
{
    if (const auto* k = inks ? inks->find(c) : nullptr) {
        const auto ink = [&](size_t i) { return Value::dbl((*k)[i] * 100.f); };
        return Descriptor("CMYC").with("Cyn ", ink(0)).with("Mgnt", ink(1)).with("Ylw ", ink(2)).with("Blck", ink(3));
    }
    const auto v = [&](size_t i) { return Value::dbl(toPsdComponent(c[i]) * 255); };
    return Descriptor("RGBC").with("Rd  ", v(0)).with("Grn ", v(1)).with("Bl  ", v(2));
}

Bytes versionedBytes(const Descriptor& d)
{
    Writer w;
    writeVersioned(w, d);
    return std::move(w.out);
}

std::optional<Descriptor> versionedPrefix(View data)
{
    try {
        Reader r(data);
        return readVersioned(r);
    } catch (const PsdError&) {
        return std::nullopt;
    }
}

std::optional<FillContent> fillFromDesc(std::string_view key, const Descriptor& d, const Context& c)
{
    if (key == "SoCo") {
        const Descriptor* color = d.obj("Clr ");
        FillContent f;
        const auto rgb = color ? colorFromDesc(*color, c.cmyk.get(), &f.inks) : std::nullopt;
        if (!rgb) return std::nullopt;
        f.color = *rgb;
        return f;
    }
    if (key == "GdFl") {
        auto f = gradientFrom(d, c.cmyk.get());
        // Photoshop stocke un double sans unité, même dans un PSB.
        if (const auto* v = d.get("gradientAspectRatio"); v && v->type == Value::Type::Double)
            f.aspectRatio = validGradientRatio(v->number);
        return f;
    }
    if (key == "PtFl") {
        FillContent f;
        f.kind = FillContent::Kind::Pattern;
        Pattern p = findPattern(d, c);
        f.patternName = p.name;
        f.patternWidth = p.width;
        f.patternHeight = p.height;
        f.patternPixels = std::move(p.rgba);
        f.patternExact = std::move(p.exact);
        f.scale = percent(d, "Scl ", 1);
        f.patternAngle = num(d, "Angl", 0);
        f.align = d.flag("Algn", true);
        if (const Descriptor* o = d.obj("phase")) {
            f.patternX = num(*o, "Hrzn", 0);
            f.patternY = num(*o, "Vrtc", 0);
        }
        return f;
    }
    return std::nullopt;
}

bool variableNoise(const Descriptor& fill)
{
    const Descriptor* g = fill.obj("Grad");
    const auto* stops = g ? g->list("Clrs") : nullptr;
    return g && g->enumValue("GrdF") == "ClNs" && (!stops || stops->empty()) && !constantNoise(*g);
}

std::optional<FillContent> parseFill(std::string_view key, View data, const Context& c)
{
    const auto d = versionedPrefix(data);
    return d ? fillFromDesc(key, *d, c) : std::nullopt;
}

std::pair<std::string, Descriptor> fillToDesc(const FillContent& f, Context& c)
{
    Descriptor d;
    switch (f.kind) {
    case FillContent::Kind::Solid: d.with("Clr ", Value::obj(colorToDesc(f.color, &f.inks))); return {"SoCo", d};
    case FillContent::Kind::Gradient:
        d.with("Angl", ang(f.angle)).with("Type", Value::enumeration("GrdT", gradientStyle(f.style))).with("Scl ", prc(f.scale * 100)).with("Grad", Value::obj(gradientDesc(f)));
        if (const float ratio = validGradientRatio(f.aspectRatio); ratio != 1) d.with("gradientAspectRatio", Value::dbl(ratio));
        if (needsMethod(f)) d.with("gradientsInterpolationMethod", Value::enumeration("gradientInterpolationMethodType", methodCode(f.method)));
        if (f.reverse) d.with("Rvrs", Value::boolean(true));
        if (f.dither) d.with("Dthr", Value::boolean(true));
        if (!f.align) d.with("Algn", Value::boolean(false));
        if (f.offsetX != 0 || f.offsetY != 0) d.with("Ofst", Value::obj(Descriptor("Pnt ").with("Hrzn", prc(f.offsetX * 100)).with("Vrtc", prc(f.offsetY * 100))));
        return {"GdFl", d};
    case FillContent::Kind::Pattern: break;
    }
    d.with("Scl ", prc(f.scale * 100)).with("Ptrn", Value::obj(patternDesc(fillPatternOf(f), c)));
    placePattern(d, f.patternAngle, f.align, f.patternX, f.patternY);
    return {"PtFl", d};
}

// ---------------------------------------------------------------- motifs

namespace {

NamedPattern parsePattern(Reader& r, const Context& c, uint64_t& budget)
{
    if (r.u32() != 1) throw PsdError(translate("core", "version de motif inconnue"));
    const uint32_t mode = r.u32();
    r.skip(4);
    NamedPattern out;
    out.pattern.name = readUnicode(r);
    const View id = r.bytes(r.u8());
    out.id.assign(id.begin(), id.end());
    Bytes palette;
    if (mode == 2) {
        const View p = r.bytes(768);
        palette.assign(p.begin(), p.end());
        if (const View next = r.rest(); next.size() >= 4 && !(next[0] == 0 && next[1] == 0 && next[2] == 0 && next[3] == 3)) r.skip(4);
    }
    if (r.u32() != 3) throw PsdError(translate("core", "motif illisible"));
    Reader v(r.bytes(r.u32()));
    const int64_t top = v.i32(), left = v.i32(), bottom = v.i32(), right = v.i32();
    const int64_t w = right - left, h = bottom - top;
    if (w <= 0 || h <= 0 || w > 30000 || h > 30000) throw PsdError(translate("core", "motif de taille refusée"));
    const uint32_t slots = v.u32();
    if (slots > 64) throw PsdError(translate("core", "motif illisible"));
    const auto width = static_cast<int>(w), height = static_cast<int>(h);
    const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
    const size_t colors = mode == 3 || mode == 9 ? 3 : mode == 4 ? 4 : 1;
    int depth = 0;
    std::vector<Bytes> planes; // une valeur par pixel, dans l'ordre d'octets du fichier ; 1 bit : en 8 bits
    for (uint32_t i = 0; i < slots + 2 && v.remaining() >= 4; ++i) {
        if (v.u32() == 0) continue;
        const uint32_t len = v.u32();
        if (len == 0) continue;
        if (len < 23) throw PsdError(translate("core", "motif illisible"));
        const uint32_t d32 = v.u32();
        const int64_t ct = v.i32(), cl = v.i32(), cb = v.i32(), cr = v.i32();
        const uint16_t d16 = v.u16();
        const uint8_t compression = v.u8();
        const View bytes = v.bytes(len - 23);
        const int d = d16 == 1 || d16 == 8 || d16 == 16 || d16 == 32 ? d16 : static_cast<int>(d32);
        if ((d != 1 && d != 8 && d != 16 && d != 32) || (depth && depth != d) || compression > 1) throw PsdError(translate("core", "motif illisible"));
        depth = d;
        if (ct < top || cl < left || cb > bottom || cr > right || cb < ct || cr < cl) throw PsdError(translate("core", "motif illisible"));
        if (n * 4 > budget) throw PsdError(translate("core", "motifs trop grands"));
        budget -= n * 4;
        const int cw = static_cast<int>(cr - cl), ch = static_cast<int>(cb - ct);
        const Bytes raw = decodePlanes(compression, bytes, cw, ch, 1, d, false);
        const auto bytes1 = static_cast<size_t>(d == 1 ? 1 : d / 8);
        Bytes plane(n * bytes1, 0);
        Header hd;
        hd.depth = d;
        const size_t row = hd.rowBytes(cw);
        for (int y = 0; y < ch; ++y) {
            const uint8_t* p = raw.data() + static_cast<size_t>(y) * row;
            uint8_t* o = plane.data() + (static_cast<size_t>(y + ct - top) * static_cast<size_t>(w) + static_cast<size_t>(cl - left)) * bytes1;
            if (d != 1) std::copy_n(p, static_cast<size_t>(cw) * bytes1, o);
            else
                for (int x = 0; x < cw; ++x) o[x] = p[x / 8] >> (7 - x % 8) & 1 ? 0 : 255;
        }
        planes.push_back(std::move(plane));
    }
    if (planes.size() < colors) throw PsdError(translate("core", "motif incomplet"));
    out.pattern.width = width;
    out.pattern.height = height;
    // Les valeurs du fichier, dans leur mode et leur profondeur ; une palette devient du RVB (PhotoCraft)
    DocumentColor color;
    color.format = {mode == 4 ? ColorMode::Cmyk : mode == 9 ? ColorMode::Lab : mode == 3 || mode == 2 ? ColorMode::Rgb : ColorMode::Grayscale,
                    depth == 16 ? SampleType::U16 : depth == 32 ? SampleType::F32 : SampleType::U8};
    if (mode == 4) {
        color.profile = c.profile;
        color.cmyk = c.cmyk;
    }
    std::vector<View> views(colors + 1);
    for (size_t k = 0; k < views.size() && k < planes.size(); ++k) views[k] = planes[k];
    std::array<Bytes, 3> looked;
    if (mode == 2) {
        if (color.format.sample != SampleType::U8) throw PsdError(translate("core", "motif illisible"));
        views.resize(4);
        views[3] = views[1];
        for (size_t k = 0; k < 3; ++k) {
            looked[k].resize(n);
            for (size_t i = 0; i < n; ++i) looked[k][i] = palette[static_cast<size_t>(planes[0][i]) * 3 + k];
            views[k] = looked[k];
        }
    }
    PixelClip clip;
    clip.size = {0, 0, width, height};
    const bool plain = color.format.plainRgb8();
    const auto shared = std::make_shared<const DocumentColor>(std::move(color));
    if (!plain) clip.plane.pixels.setColor(shared);
    fillTiles(clip.plane.pixels, *shared, width, height, views);
    out.pattern.rgba.resize(n * 4);
    clip.plane.pixels.readRect(clip.size, out.pattern.rgba.data(), static_cast<std::ptrdiff_t>(width) * 4);
    if (!plain) out.pattern.exact = std::make_shared<const PixelClip>(std::move(clip));
    return out;
}

} // namespace

std::vector<NamedPattern> parsePatterns(View data, const Context& c)
{
    std::vector<NamedPattern> out;
    uint64_t budget = uint64_t(1) << 30;
    try {
        Reader r(data);
        while (r.remaining() >= 4) {
            const uint32_t len = r.u32();
            if (!len) break;
            Reader pattern(r.bytes(len));
            out.push_back(parsePattern(pattern, c, budget));
            r.skip(std::min<size_t>((4 - len % 4) % 4, r.remaining()));
        }
    } catch (const PsdError&) {
    }
    return out;
}

namespace {

void writePattern(Writer& w, const Pattern& p, std::string_view id)
{
    w.u32(1);
    // Dans son mode et sa profondeur ; un autre mode que gris, RVB, CMJN ou Lab s'écrit en RVB (PhotoCraft)
    PixelClip rgb;
    const PixelClip* exact = p.exact.get();
    std::shared_ptr<const DocumentColor> color = exact ? exact->plane.pixels.color() : nullptr;
    if (color && color->format.mode != ColorMode::Grayscale && color->format.mode != ColorMode::Rgb && color->format.mode != ColorMode::Cmyk && color->format.mode != ColorMode::Lab) {
        DocumentColor to;
        to.format = {ColorMode::Rgb, color->format.sample};
        color = to.format.plainRgb8() ? nullptr : std::make_shared<const DocumentColor>(std::move(to));
        if (color) {
            rgb.plane.pixels.setColor(color);
            rgb.size = exact->size;
            pastePixels(rgb.plane, *color, *exact);
        }
        exact = color ? &rgb : nullptr;
    }
    const ColorMode mode = color ? color->format.mode : ColorMode::Rgb;
    const int depth = color ? sampleDepth(color->format.sample) : 8;
    w.u32(mode == ColorMode::Grayscale ? 1 : mode == ColorMode::Cmyk ? 4 : mode == ColorMode::Lab ? 9 : 3);
    w.u16(static_cast<uint16_t>(p.height));
    w.u16(static_cast<uint16_t>(p.width));
    writeUnicode(w, p.name, true);
    w.u8(static_cast<uint8_t>(std::min<size_t>(id.size(), 255)));
    w.tag(id.substr(0, 255));
    w.u32(3);
    const size_t body = w.begin();
    const auto rect = [&] {
        w.i32(0);
        w.i32(0);
        w.i32(p.height);
        w.i32(p.width);
    };
    rect();
    constexpr int kSlots = 24;
    w.u32(kSlots);
    std::vector<Bytes> planes;
    if (exact) {
        planes = takePlanes(exact->plane.pixels, *color, exact->size);
    } else {
        const size_t count = p.rgba.size() / 4;
        planes.assign(4, Bytes(count));
        for (size_t i = 0; i < count; ++i) {
            const unsigned a = p.rgba[i * 4 + 3];
            for (size_t c = 0; c < 3; ++c) planes[c][i] = static_cast<uint8_t>(a ? std::min(255u, (p.rgba[i * 4 + c] * 255u + a / 2) / a) : 0);
            planes[3][i] = static_cast<uint8_t>(a);
        }
    }
    const auto plane = [&](const Bytes& v) {
        // Compressé en 8 bits seulement (PhotoCraft)
        const bool rle = depth == 8;
        const Bytes packed = encodePlanes(rle ? Compression::Rle : Compression::Raw, v, p.width, p.height, 1, depth, false);
        w.u32(1);
        w.u32(static_cast<uint32_t>(packed.size() + 23));
        w.u32(static_cast<uint32_t>(depth));
        rect();
        w.u16(static_cast<uint16_t>(depth));
        w.u8(rle ? 1 : 0);
        w.bytes(packed);
    };
    const size_t colors = planes.size() - 1;
    for (size_t c = 0; c < colors; ++c) plane(planes[c]);
    for (size_t i = colors; i < static_cast<size_t>(kSlots); ++i) w.u32(0);
    w.u32(0); // pas de masque d'utilisateur
    plane(planes[colors]);
    w.end(body);
}

} // namespace

Bytes writePatterns(std::span<const NamedPattern> patterns)
{
    Writer w;
    for (const NamedPattern& n : patterns) {
        const Pattern& p = n.pattern;
        if (!p.valid() || p.width > 32767 || p.height > 32767) continue;
        const size_t start = w.begin();
        writePattern(w, p, n.id);
        w.end(start);
        w.pad(4, start);
    }
    return std::move(w.out);
}

PatRead readPat(View data)
{
    try {
        Reader r(data);
        if (r.tag() != "8BPT" || r.u16() != 1) throw PsdError(translate("core", "format de bibliothèque de motifs inconnu"));
        const uint32_t count = r.u32();
        if (count > kMaxPatPatterns) throw PsdError(translate("core", "trop de motifs"));
        uint64_t budget = uint64_t(1) << 30;
        const Context context;
        PatRead out;
        for (uint32_t i = 0; i < count; ++i) {
            NamedPattern n = parsePattern(r, context, budget);
            n.pattern.id = n.id.empty() ? patternUuid(n.pattern) : std::move(n.id);
            out.patterns.push_back(std::move(n.pattern));
        }
        return out;
    } catch (const std::exception& e) {
        return {{}, e.what()};
    }
}

PatWrite writePat(std::span<const Pattern* const> patterns)
{
    try {
        if (patterns.size() > kMaxPatPatterns) throw PsdError(translate("core", "trop de motifs"));
        Writer w;
        w.tag("8BPT");
        w.u16(1);
        w.u32(static_cast<uint32_t>(patterns.size()));
        uint64_t budget = uint64_t(1) << 30;
        for (const Pattern* p : patterns) {
            if (!p || !p->valid() || p->id.size() > 255) throw PsdError(translate("core", "motif illisible"));
            if (p->width > 30000 || p->height > 30000) throw PsdError(translate("core", "motif de taille refusée"));
            if (p->exact && (p->exact->size != Rect{0, 0, p->width, p->height} || !p->exact->plane.pixels.color()))
                throw PsdError(translate("core", "motif incomplet"));
            const uint64_t planes = p->exact ? p->exact->plane.pixels.color()->format.channels() : 4;
            const uint64_t size = p->rgba.size() * planes;
            if (size > budget) throw PsdError(translate("core", "motifs trop grands"));
            budget -= size;
            if (p->id.empty()) writePattern(w, *p, patternUuid(*p));
            else writePattern(w, *p, p->id);
        }
        return {std::move(w.out), {}};
    } catch (const std::exception& e) {
        return {{}, e.what()};
    }
}

// ---------------------------------------------------------------- styles de calque

namespace {

FxContour contourFrom(const Descriptor& d, std::string_view key)
{
    FxContour c;
    const Descriptor* s = d.obj(key);
    if (!s) return c;
    if (auto name = s->text("Nm  ")) {
        // Nom d'un préréglage d'Adobe : « $$$/Contours/Defaults/Linear=Linear »
        if (name->starts_with("$$$/"))
            if (const size_t at = name->rfind('='); at != std::string::npos) name->erase(0, at + 1);
        if (!name->empty() && *name != "Linear") c.name = *name;
    }
    std::vector<uint8_t> corners;
    if (const auto* l = s->list("Crv "))
        for (const Value& v : *l)
            if (const Descriptor* p = v.desc()) {
                c.points.emplace_back(num(*p, "Hrzn", 0) / 255, num(*p, "Vrtc", 0) / 255);
                corners.push_back(!p->flag("Cnty", true));
            }
    if (c.linear()) c.points.clear(), corners.clear();
    c.setCorners(corners);
    return c;
}

// Photoshop refuse plus de 16 points : on garde ceux qui s'écartent le plus de la corde (PhotoCraft).
std::vector<size_t> contourPoints(const CurvePoints& p)
{
    std::vector<size_t> kept;
    if (p.size() <= 16) {
        kept.resize(p.size());
        std::iota(kept.begin(), kept.end(), size_t{0});
        return kept;
    }
    kept = {0, p.size() - 1};
    while (kept.size() < 16) {
        float best = -1;
        size_t at = 0;
        for (size_t k = 0; k + 1 < kept.size(); ++k) {
            const auto &a = p[kept[k]], &b = p[kept[k + 1]];
            const float span = b.first - a.first;
            for (size_t i = kept[k] + 1; i < kept[k + 1]; ++i) {
                const float t = span != 0 ? (p[i].first - a.first) / span : 0;
                const float off = std::abs(p[i].second - (a.second + t * (b.second - a.second)));
                if (off > best) {
                    best = off;
                    at = i;
                }
            }
        }
        if (best < 0) break;
        kept.insert(std::lower_bound(kept.begin(), kept.end(), at), at);
    }
    return kept;
}

Value contourValue(const FxContour& c)
{
    const CurvePoints points = c.linear() ? CurvePoints{{0.f, 0.f}, {1.f, 1.f}} : c.points;
    std::vector<Value> list;
    for (const size_t i : contourPoints(points)) {
        Descriptor p("CrPt");
        p.with("Hrzn", Value::dbl(points[i].first * 255)).with("Vrtc", Value::dbl(points[i].second * 255));
        if (c.corner(i) && !c.linear()) p.with("Cnty", Value::boolean(false));
        list.push_back(Value::obj(std::move(p)));
    }
    return Value::obj(Descriptor("ShpC").with("Nm  ", Value::str(c.linear() ? "Linear" : c.name)).with("Crv ", Value::listOf(std::move(list))));
}

Rgb colorOf(const Descriptor& d, std::string_view key, const Context& c, ExactInks& inks, Rgb fallback = {})
{
    const Descriptor* x = d.obj(key);
    return x ? colorFromDesc(*x, c.cmyk.get(), &inks).value_or(fallback) : fallback;
}

BlendMode blendOf(const Descriptor& d, std::string_view key, BlendMode fallback)
{
    return blendFromId(d.enumValue(key)).value_or(fallback);
}

struct FxName {
    FxKind kind;
    const char *single, *multi;
};
// Dans l'ordre où Photoshop les écrit
constexpr FxName kEffects[] = {
    {FxKind::DropShadow, "DrSh", "dropShadowMulti"}, {FxKind::InnerShadow, "IrSh", "innerShadowMulti"}, {FxKind::OuterGlow, "OrGl", ""},
    {FxKind::InnerGlow, "IrGl", ""},                 {FxKind::BevelEmboss, "ebbl", ""},                 {FxKind::Satin, "ChFX", ""},
    {FxKind::ColorOverlay, "SoFi", "solidFillMulti"}, {FxKind::GradientOverlay, "GrFl", "gradientFillMulti"}, {FxKind::PatternOverlay, "patternFill", ""},
    {FxKind::Stroke, "FrFX", "frameFXMulti"},
};

int rank(FxKind k)
{
    switch (k) {
    case FxKind::BevelEmboss: return 0;
    case FxKind::Stroke: return 1;
    case FxKind::InnerShadow: return 2;
    case FxKind::InnerGlow: return 3;
    case FxKind::Satin: return 4;
    case FxKind::ColorOverlay: return 5;
    case FxKind::GradientOverlay: return 6;
    case FxKind::PatternOverlay: return 7;
    case FxKind::OuterGlow: return 8;
    default: return 9;
    }
}

std::optional<Effect> parseEffect(FxKind kind, const Descriptor& d, const Context& c)
{
    if (!d.flag("present", true)) return std::nullopt;
    Effect e;
    e.kind = kind;
    e.enabled = d.flag("enab", true);
    const auto common = [&](BlendMode blend, float opacity) {
        e.blend = blendOf(d, "Md  ", blend);
        e.opacity = std::clamp(percent(d, "Opct", opacity), 0.f, 1.f);
    };
    const auto light = [&](float angle) {
        e.angle = num(d, "lagl", angle);
        e.globalLight = d.flag("uglg", true);
    };
    const auto gradient = [&] {
        e.fill = FxFill::Gradient;
        e.gradient = gradientFrom(d, c.cmyk.get(), &e.shapeBurst);
    };
    switch (kind) {
    case FxKind::DropShadow:
    case FxKind::InnerShadow:
        common(BlendMode::Multiply, 0.75f);
        e.color = colorOf(d, "Clr ", c, e.inks);
        light(120);
        e.distance = num(d, "Dstn", 5);
        e.spread = percent(d, "Ckmt", 0);
        e.size = num(d, "blur", 5);
        e.contour = contourFrom(d, "TrnS");
        e.antiAlias = d.flag("AntA", false);
        e.noise = percent(d, "Nose", 0);
        e.knocksOut = kind == FxKind::DropShadow && d.flag("layerConceals", true);
        break;
    case FxKind::OuterGlow:
    case FxKind::InnerGlow:
        common(BlendMode::Screen, 0.75f);
        if (d.get("Grad")) gradient();
        else e.color = colorOf(d, "Clr ", c, e.inks);
        e.precise = d.enumValue("GlwT") == "PrBL";
        e.spread = percent(d, "Ckmt", 0);
        e.size = num(d, "blur", 5);
        e.contour = contourFrom(d, "TrnS");
        e.antiAlias = d.flag("AntA", false);
        e.range = percent(d, "Inpr", 0.5f);
        e.jitter = percent(d, "ShdN", 0);
        e.noise = percent(d, "Nose", 0);
        e.center = kind == FxKind::InnerGlow && d.enumValue("glwS") == "SrcC";
        break;
    case FxKind::Stroke: {
        common(BlendMode::Normal, 1);
        e.size = num(d, "Sz  ", 3);
        const std::string at = d.enumValue("Styl"), paint = d.enumValue("PntT");
        e.position = at == "InsF" ? StrokePosition::Inside : at == "CtrF" ? StrokePosition::Center : StrokePosition::Outside;
        if (paint == "GrFl") gradient();
        else if (paint == "Ptrn") {
            e.fill = FxFill::Pattern;
            e.pattern = findPattern(d, c);
            e.patternScale = percent(d, "Scl ", 1);
        } else e.color = colorOf(d, "Clr ", c, e.inks);
        break;
    }
    case FxKind::ColorOverlay:
        common(BlendMode::Normal, 1);
        e.color = colorOf(d, "Clr ", c, e.inks);
        break;
    case FxKind::GradientOverlay:
        common(BlendMode::Normal, 1);
        gradient();
        e.dither = e.gradient.dither;
        break;
    case FxKind::PatternOverlay:
        common(BlendMode::Normal, 1);
        e.fill = FxFill::Pattern;
        e.pattern = findPattern(d, c);
        e.patternScale = percent(d, "Scl ", 1);
        e.patternAngle = num(d, "Angl", 0);
        e.link = d.flag("Algn", true);
        if (const Descriptor* o = d.obj("phase")) {
            e.phaseX = num(*o, "Hrzn", 0);
            e.phaseY = num(*o, "Vrtc", 0);
        }
        break;
    case FxKind::Satin:
        common(BlendMode::Multiply, 0.5f);
        e.color = colorOf(d, "Clr ", c, e.inks);
        e.angle = num(d, "lagl", 19);
        e.distance = num(d, "Dstn", 11);
        e.size = num(d, "blur", 14);
        e.contour = contourFrom(d, "MpgS");
        e.antiAlias = d.flag("AntA", false);
        e.invert = d.flag("Invr", false);
        break;
    case FxKind::BevelEmboss: {
        const std::string style = d.enumValue("bvlS"), technique = d.enumValue("bvlT");
        e.style = style == "OtrB" ? BevelStyle::OuterBevel
                  : style == "Embs" ? BevelStyle::Emboss
                  : style == "PlEb" ? BevelStyle::PillowEmboss
                  : style == "strokeEmboss" ? BevelStyle::StrokeEmboss
                                            : BevelStyle::InnerBevel;
        e.technique = technique == "PrBL" ? BevelTechnique::ChiselHard : technique == "Slmt" ? BevelTechnique::ChiselSoft : BevelTechnique::Smooth;
        e.depth = percent(d, "srgR", 1);
        e.up = d.enumValue("bvlD") != "Out ";
        e.size = num(d, "blur", 5);
        e.soften = num(d, "Sftn", 0);
        light(120);
        e.altitude = num(d, "Lald", 30);
        e.gloss = contourFrom(d, "TrnS");
        e.glossAntiAlias = d.flag("antialiasGloss", false);
        e.blend = blendOf(d, "hglM", BlendMode::Screen);
        e.opacity = percent(d, "hglO", 0.75f);
        e.color = colorOf(d, "hglC", c, e.inks, {1, 1, 1});
        e.shadowBlend = blendOf(d, "sdwM", BlendMode::Multiply);
        e.shadowOpacity = percent(d, "sdwO", 0.75f);
        e.shadowColor = colorOf(d, "sdwC", c, e.inks);
        if ((e.bevelContour = d.flag("useShape", false))) {
            e.bevelContourCurve = contourFrom(d, "MpgS");
            e.bevelRange = percent(d, "Inpr", 0.5f);
            e.antiAlias = d.flag("AntA", false);
        }
        if ((e.texture = d.flag("useTexture", false))) {
            e.pattern = findPattern(d, c);
            e.patternScale = percent(d, "Scl ", 1);
            e.textureDepth = percent(d, "textureDepth", 1);
            e.textureInvert = d.flag("InvT", false);
            e.link = d.flag("Algn", true);
            if (const Descriptor* o = d.obj("phase")) {
                e.phaseX = num(*o, "Hrzn", 0);
                e.phaseY = num(*o, "Vrtc", 0);
            }
        }
        break;
    }
    case FxKind::Count: return std::nullopt;
    }
    return e;
}

Descriptor writeEffect(const Effect& e, Context& c)
{
    const char* cls = "null";
    for (const FxName& n : kEffects)
        if (n.kind == e.kind) cls = n.single;
    Descriptor d(cls);
    d.with("enab", Value::boolean(e.enabled)).with("present", Value::boolean(true)).with("showInDialog", Value::boolean(true));
    if (e.kind != FxKind::BevelEmboss) d.with("Md  ", blendValue(e.blend)).with("Opct", prc(e.opacity * 100));
    const auto gradient = [&] {
        const FillContent& g = e.gradient;
        d.with("Grad", Value::obj(gradientDesc(g)));
        if (needsMethod(g)) d.with("gs99", Value::enumeration("gradientInterpolationMethodType", methodCode(g.method)));
        d.with("Angl", ang(g.angle))
            .with("Type", Value::enumeration("GrdT", e.shapeBurst ? "shapeburst" : gradientStyle(g.style)))
            .with("Rvrs", Value::boolean(g.reverse))
            .with("Algn", Value::boolean(g.align))
            .with("Scl ", prc(g.scale * 100))
            .with("Ofst", Value::obj(Descriptor("Pnt ").with("Hrzn", prc(g.offsetX * 100)).with("Vrtc", prc(g.offsetY * 100))));
    };
    switch (e.kind) {
    case FxKind::DropShadow:
    case FxKind::InnerShadow:
        d.with("Clr ", Value::obj(colorToDesc(e.color, &e.inks)))
            .with("uglg", Value::boolean(e.globalLight))
            .with("lagl", ang(e.angle))
            .with("Dstn", pxl(e.distance))
            .with("Ckmt", pxl(e.spread * 100))
            .with("blur", pxl(e.size))
            .with("Nose", prc(e.noise * 100))
            .with("AntA", Value::boolean(e.antiAlias))
            .with("TrnS", contourValue(e.contour));
        if (e.kind == FxKind::DropShadow) d.with("layerConceals", Value::boolean(e.knocksOut));
        break;
    case FxKind::OuterGlow:
    case FxKind::InnerGlow:
        if (e.fill == FxFill::Gradient) gradient();
        else d.with("Clr ", Value::obj(colorToDesc(e.fill == FxFill::Color ? e.color : Rgb{1, 1, 1}, &e.inks)));
        d.with("GlwT", Value::enumeration("BETE", e.precise ? "PrBL" : "SfBL"))
            .with("Ckmt", pxl(e.spread * 100))
            .with("blur", pxl(e.size))
            .with("Nose", prc(e.noise * 100))
            .with("ShdN", prc(e.jitter * 100))
            .with("AntA", Value::boolean(e.antiAlias))
            .with("TrnS", contourValue(e.contour))
            .with("Inpr", prc(e.range * 100));
        if (e.kind == FxKind::InnerGlow) d.with("glwS", Value::enumeration("IGSr", e.center ? "SrcC" : "SrcE"));
        break;
    case FxKind::Stroke:
        d.with("Styl", Value::enumeration("FStl", e.position == StrokePosition::Inside ? "InsF" : e.position == StrokePosition::Center ? "CtrF" : "OutF"))
            .with("Sz  ", pxl(e.size))
            .with("overprint", Value::boolean(false))
            .with("PntT", Value::enumeration("FrFl", e.fill == FxFill::Gradient ? "GrFl" : e.fill == FxFill::Pattern ? "Ptrn" : "SClr"));
        if (e.fill == FxFill::Gradient) {
            gradient();
            d.with("Dthr", Value::boolean(e.gradient.dither));
        } else if (e.fill == FxFill::Pattern) d.with("Ptrn", Value::obj(patternDesc(e.pattern, c))).with("Scl ", prc(e.patternScale * 100));
        else d.with("Clr ", Value::obj(colorToDesc(e.color, &e.inks)));
        break;
    case FxKind::ColorOverlay: d.with("Clr ", Value::obj(colorToDesc(e.color, &e.inks))); break;
    case FxKind::GradientOverlay:
        gradient();
        d.with("Dthr", Value::boolean(e.gradient.dither));
        break;
    case FxKind::PatternOverlay:
        d.with("Ptrn", Value::obj(patternDesc(e.pattern, c))).with("Scl ", prc(e.patternScale * 100));
        placePattern(d, e.patternAngle, e.link, e.phaseX, e.phaseY);
        break;
    case FxKind::Satin:
        d.with("Clr ", Value::obj(colorToDesc(e.color, &e.inks)))
            .with("AntA", Value::boolean(e.antiAlias))
            .with("Invr", Value::boolean(e.invert))
            .with("lagl", ang(e.angle))
            .with("Dstn", pxl(e.distance))
            .with("blur", pxl(e.size))
            .with("MpgS", contourValue(e.contour));
        break;
    case FxKind::BevelEmboss: {
        static constexpr const char* kStyles[] = {"OtrB", "InrB", "Embs", "PlEb", "strokeEmboss"};
        static constexpr const char* kTechniques[] = {"SfBL", "PrBL", "Slmt"};
        d.with("hglM", blendValue(e.blend))
            .with("hglC", Value::obj(colorToDesc(e.color, &e.inks)))
            .with("hglO", prc(e.opacity * 100))
            .with("sdwM", blendValue(e.shadowBlend))
            .with("sdwC", Value::obj(colorToDesc(e.shadowColor, &e.inks)))
            .with("sdwO", prc(e.shadowOpacity * 100))
            .with("bvlT", Value::enumeration("bvlT", kTechniques[static_cast<size_t>(e.technique)]))
            .with("bvlS", Value::enumeration("BESl", kStyles[static_cast<size_t>(e.style)]))
            .with("uglg", Value::boolean(e.globalLight))
            .with("lagl", ang(e.angle))
            .with("Lald", ang(e.altitude))
            .with("srgR", prc(e.depth * 100))
            .with("blur", pxl(e.size))
            .with("bvlD", Value::enumeration("BESs", e.up ? "In  " : "Out "))
            .with("TrnS", contourValue(e.gloss))
            .with("antialiasGloss", Value::boolean(e.glossAntiAlias))
            .with("Sftn", pxl(e.soften))
            .with("useShape", Value::boolean(e.bevelContour));
        if (e.bevelContour)
            d.with("MpgS", contourValue(e.bevelContourCurve)).with("AntA", Value::boolean(e.antiAlias)).with("Inpr", prc(e.bevelRange * 100));
        d.with("useTexture", Value::boolean(e.texture));
        if (e.texture) {
            d.with("InvT", Value::boolean(e.textureInvert))
                .with("Scl ", prc(e.patternScale * 100))
                .with("textureDepth", prc(e.textureDepth * 100))
                .with("Ptrn", Value::obj(patternDesc(e.pattern, c)));
            placePattern(d, 0, e.link, e.phaseX, e.phaseY);
        }
        break;
    }
    case FxKind::Count: break;
    }
    return d;
}

} // namespace

LayerStyle effectsFromDesc(const Descriptor& d, const Context& c)
{
    LayerStyle s;
    s.enabled = d.flag("masterFXSwitch", true);
    for (const FxName& n : kEffects) {
        const auto* multi = *n.multi ? d.list(n.multi) : nullptr;
        if (multi) {
            for (const Value& v : *multi)
                if (const Descriptor* x = v.desc())
                    if (auto e = parseEffect(n.kind, *x, c)) s.items.push_back(std::move(*e));
        } else if (const Descriptor* x = d.obj(n.single))
            if (auto e = parseEffect(n.kind, *x, c)) s.items.push_back(std::move(*e));
    }
    std::stable_sort(s.items.begin(), s.items.end(), [](const Effect& a, const Effect& b) { return rank(a.kind) < rank(b.kind); });
    return s;
}

Descriptor effectsToDesc(const LayerStyle& s, Context& c)
{
    Descriptor d;
    d.with("Scl ", prc(100)).with("masterFXSwitch", Value::boolean(s.enabled));
    for (const FxName& n : kEffects) {
        std::vector<Value> of;
        for (const Effect& e : s.items)
            if (e.kind == n.kind) of.push_back(Value::obj(writeEffect(e, c)));
        if (of.empty()) continue;
        if (of.size() > 1 && *n.multi) d.with(n.multi, Value::listOf(std::move(of)));
        else d.with(n.single, std::move(of.front()));
    }
    return d;
}

std::optional<LayerStyle> parseEffects(View data, const Context& c)
{
    if (data.size() < 4) return std::nullopt;
    const auto d = versionedPrefix(data.subspan(4));
    if (!d) return std::nullopt;
    return effectsFromDesc(*d, c);
}

Bytes writeEffects(const LayerStyle& s, Context& c)
{
    Writer w;
    w.u32(0);
    writeVersioned(w, effectsToDesc(s, c));
    return std::move(w.out);
}

std::optional<LayerStyle> parseLegacyEffects(View data)
{
    LayerStyle s;
    try {
        Reader r(data);
        r.skip(2);
        const int n = r.u16();
        for (int i = 0; i < n; ++i) {
            if (r.tag() != "8BIM") return std::nullopt;
            const std::string key = r.tag();
            Reader b(r.bytes(r.u32()));
            const auto fixed = [&] { return static_cast<float>(b.i32()) / 65536; };
            const auto color = [&] {
                b.skip(2);
                Rgb c{};
                for (float& v : c) v = static_cast<float>(b.u16() >> 8) / 255;
                b.skip(2);
                return c;
            };
            Effect e;
            const auto tail = [&](bool light) {
                b.skip(4);
                e.blend = blendFromKey(b.tag());
                e.enabled = b.u8() != 0;
                if (light) e.globalLight = b.u8() != 0;
                e.opacity = static_cast<float>(b.u8()) / 255;
            };
            if (key == "dsdw" || key == "isdw") {
                e.kind = key == "dsdw" ? FxKind::DropShadow : FxKind::InnerShadow;
                b.skip(4);
                e.size = fixed();
                b.skip(4);
                e.angle = fixed();
                e.distance = fixed();
                e.color = color();
                tail(true);
                e.knocksOut = key == "dsdw";
            } else if (key == "oglw" || key == "iglw") {
                e.kind = key == "oglw" ? FxKind::OuterGlow : FxKind::InnerGlow;
                b.skip(4);
                e.size = fixed();
                b.skip(4);
                e.color = color();
                tail(false);
            } else if (key == "sofi") {
                e.kind = FxKind::ColorOverlay;
                b.skip(8);
                e.blend = blendFromKey(b.tag());
                e.color = color();
                e.opacity = static_cast<float>(b.u8()) / 255;
                e.enabled = b.u8() != 0;
            } else continue;
            s.items.push_back(std::move(e));
        }
    } catch (const PsdError&) {
        return std::nullopt;
    }
    std::stable_sort(s.items.begin(), s.items.end(), [](const Effect& a, const Effect& b) { return rank(a.kind) < rank(b.kind); });
    return s;
}

} // namespace img::psd

#include "psdstyle.h"

#include "../adjust.h"
#include "../lutexport.h"
#include "../lutfile.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <numeric>
#include <span>

// Calques de réglage : un bloc par réglage, tous de formes différentes.
namespace img::psd {

const std::array<std::string_view, 17> kAdjustmentKeys = {"levl", "curv", "hue2", "brit", "nvrt", "thrs", "post", "expA",
                                                          "vibA", "blnc", "mixr", "grdm", "phfl", "selc", "blwh", "clrL", "imAd"};

namespace {

using Kind = Adjustment::Kind;

constexpr std::array<float, 3> kColorizeDefaults = {30, 25, 0};
constexpr std::array<const char*, 6> kBwKeys = {"Rd  ", "Yllw", "Grn ", "Cyn ", "Bl  ", "Mgnt"};

LevelsChannel readLevels(Reader& r)
{
    LevelsChannel l;
    l.inBlack = r.u16() / 255.f;
    l.inWhite = r.u16() / 255.f;
    l.outBlack = r.u16() / 255.f;
    l.outWhite = r.u16() / 255.f;
    l.gamma = r.u16() / 100.f;
    return l;
}

bool straight(const CurvePoints& c)
{
    return std::all_of(c.begin(), c.end(), [](const auto& p) { return p.first == p.second; });
}

std::optional<Adjustment> readCurves(View data, bool gray)
{
    Reader r(data);
    Adjustment a;
    a.kind = Kind::Curves;
    a.curvePencil = r.u8() != 0;
    const int version = r.u16();
    if (version != 1 && version != 4) return std::nullopt;
    const uint32_t bits = r.u32();
    std::array<CurvePoints, 5> curves;
    for (size_t bit = 0; bit < 32; ++bit) {
        if (!(bits >> bit & 1)) continue;
        CurvePoints c;
        if (a.curvePencil) {
            const View map = r.bytes(256);
            for (size_t i = 0; i < 256; ++i) c.emplace_back(i / 255.f, map[i] / 255.f);
        } else {
            const size_t n = r.count(r.u16(), 4);
            for (size_t i = 0; i < n; ++i) {
                const float out = r.u16() / 255.f, in = r.u16() / 255.f;
                c.emplace_back(in, out);
            }
        }
        // La diagonale s'écrit « vide » chez nous.
        if (straight(c) && (a.curvePencil || (!c.empty() && c.front().first == 0 && c.back().first == 1))) c.clear();
        if (bit < curves.size()) curves[bit] = std::move(c);
    }
    a.curveBlack = std::move(curves[4]);
    a.curveMaster = curves[0];
    for (size_t i = 0; i < 3; ++i) a.curveChannels[i] = curves[i + 1];
    if (gray) {
        // Image en niveaux de gris : la courbe du gris est rangée dans la première couche.
        const CurvePoints g = a.curveChannels[0];
        const bool alone = a.curveMaster.empty();
        if (alone) a.curveMaster = g;
        for (CurvePoints& c : a.curveChannels) c = alone ? CurvePoints{} : g;
    }
    return a;
}

std::optional<Adjustment> readGradientMap(View data, const Context& ctx)
{
    Reader r(data);
    const int version = r.u16();
    if (version != 1 && version != 3) return std::nullopt;
    Adjustment a;
    a.kind = Kind::GradientMap;
    a.reverse = r.u8() != 0;
    a.dither = r.u8() != 0;
    if (version == 3) a.gradientMethod = methodFrom(r.tag());
    r.skip(uint64_t{r.u32()} * 2); // nom
    const size_t n = r.count(r.u16(), 20);
    struct Stop {
        float at, mid;
        Rgb color;
    };
    std::vector<Stop> stops;
    for (size_t i = 0; i < n; ++i) {
        const float at = std::clamp(r.u32() / 4096.f, 0.f, 1.f), mid = r.u32() / 100.f;
        const int space = r.u16();
        std::array<uint16_t, 4> c;
        for (uint16_t& v : c) v = r.u16();
        r.skip(2);
        const auto rgb = legacyColor(space, c, ctx.cmyk.get());
        if (!rgb) return std::nullopt;
        stops.push_back({at, mid, *rgb});
    }
    if (stops.size() < 2) return std::nullopt;
    const size_t opacities = r.u16();
    r.skip(opacities * 10 + 2);
    a.gradientSmoothness = std::clamp(r.u16() / 4096.f, 0.f, 1.f);
    std::stable_sort(stops.begin(), stops.end(), [](const Stop& x, const Stop& y) { return x.at < y.at; });
    a.gradientStops.clear();
    for (size_t i = 0; i < stops.size(); ++i) {
        a.gradientStops.emplace_back(stops[i].at, stops[i].color);
        if (i) a.gradientMidpoints.push_back(stops[i].mid);
    }
    if (std::all_of(a.gradientMidpoints.begin(), a.gradientMidpoints.end(), [](float m) { return std::abs(m - 0.5f) < 1e-3f; }))
        a.gradientMidpoints.clear();
    return a;
}

// Photoshop utilise le lien ICC RVB → RVB pour le rendu et le fichier de table pour l'édition.
// Un profil vide lui fait perdre le calque de réglage. Sans profil il perd l'effet au réenregistrement.
bool validTable(const Adjustment& a)
{
    const int n = a.lutSize;
    return a.lut && n >= 2 && n <= 256 && a.lut->size() >= size_t(n) * n * n * 3;
}

Bytes lookupProfile(const Adjustment& a)
{
    // La taille d'une arête est codée sur un octet dans le profil. Le fichier 256³ reste intact.
    const int n = validTable(a) ? a.lutSize : 0;
    const int side = std::clamp(n, 2, 255);
    auto bytes = lutLinkProfile(side, [&](int r, int g, int b) -> LutColor {
        if (!n) return {float(r), float(g), float(b)};
        LutColor color;
        if (n == side) {
            std::copy_n(a.lut->data() + 3 * ((b * n + g) * n + r), 3, color.data());
        } else {
            const auto coord = [side](int i) { return std::lround(65535.0 * i / (side - 1)) / 65535.f; };
            const float c[] = {coord(r), coord(g), coord(b)};
            lut3dSample(*a.lut, n, c, a.tetrahedral, color.data());
        }
        return color;
    });
    if (bytes.empty()) throw PsdError(translate("core", "Impossible de créer le profil ICC de la table de couleurs."));
    return bytes;
}

constexpr std::string_view kLookupKeys[] = {"lookupType", "Nm  ", "Dthr", "profile", "LUTFormat", "dataOrder", "tableOrder", "LUT3DFileData", "LUT3DFileName"};
constexpr std::string_view kLutFormats[] = {"LUTFormatCUBE", "LUTFormat3DL", "LUTFormatLOOK"};

// Le fichier d'une table 3D, tel qu'un PSD ou une action le range
struct LutRecord {
    LutFormat format = LutFormat::Cube;
    std::string data, name;
    bool bgrData = false, rgbTable = false, dither = false;
};
LutRecord lutRecord(const Adjustment& a)
{
    // Comme Photoshop, le fichier est rangé tel qu'il a été chargé, dans son format, tant qu'il donne encore la
    // table du calque ; une table faite ou changée dans Imagine s'écrit en .cube, nommé en conséquence. Sans
    // table, une table identité 2³ : Photoshop refuse un bloc vide.
    const int n = a.lutSize;
    LutRecord out;
    out.name = a.lutName;
    out.dither = a.dither;
    const auto cubeName = [](std::string s) {
        std::string lower = s;
        for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        for (const char* ext : {".3dl", ".look"})
            if (lower.ends_with(ext)) return s.substr(0, s.size() - std::strlen(ext)) + ".cube";
        return s;
    };
    if (validTable(a)) {
        const size_t len = static_cast<size_t>(n) * n * n * 3;
        std::optional<LutFile> source;
        if (a.lutSource && !isLookupProfile(a.lutFormat))
            source = parseLutFile(std::string("x.") + lutFormatExtension(a.lutFormat), std::string_view(reinterpret_cast<const char*>(a.lutSource->data()), a.lutSource->size()));
        Adjustment original = a;
        if (source && source->size == n && source->data.size() == len && setColorLookupOrder(original, false, false) &&
            std::equal(source->data.begin(), source->data.end(), original.lut->begin())) {
            out.bgrData = a.lutDataBgr;
            out.rgbTable = a.lutTableRgb;
            out.format = a.lutFormat;
            out.data.assign(a.lutSource->begin(), a.lutSource->end());
        } else {
            LutFile file;
            file.size = n;
            file.data.assign(a.lut->begin(), a.lut->begin() + static_cast<std::ptrdiff_t>(len));
            out.data = writeCube(file);
            out.name = cubeName(out.name);
        }
    } else {
        LutFile id = *identityLut(2);
        id.title.clear();
        out.data = writeCube(id);
        out.name = cubeName(out.name);
        out.dither = false;
    }
    return out;
}

void writeLookup(Writer& w, const Descriptor& desc)
{
    w.u16(1);
    writeVersioned(w, desc);
    // Photoshop exige que la longueur déclarée de clrL comprenne l'alignement à quatre octets.
    w.pad(4);
}

// Une table 3D : le fichier chargé, son nom, son format et l'ordre de ses valeurs
std::optional<Adjustment> lutFrom(const Descriptor& d)
{
    const Value* file = d.get("LUT3DFileData");
    if (!file || file->type != Value::Type::Raw || file->raw.empty()) return std::nullopt;
    const std::string tag = d.enumValue("LUTFormat");
    const LutFormat format = tag == "LUTFormat3DL" ? LutFormat::ThreeDl : tag == "LUTFormatLOOK" ? LutFormat::Look : LutFormat::Cube;
    const std::string bytes(file->raw.begin(), file->raw.end());
    // Lu comme PhotoCraft : d'après l'extension du format, un XML marqué .cube étant lu comme .look
    auto lut = parseLutFile(std::string("x.") + lutFormatExtension(format), bytes);
    if (!lut || !lut->domainIsDefault()) return std::nullopt;
    Adjustment a;
    a.kind = Kind::ColorLookup;
    a.lutSize = lut->size;
    a.lut = std::make_shared<const std::vector<float>>(std::move(lut->data));
    a.lutName = d.text("LUT3DFileName").value_or(d.text("NM  ").value_or(""));
    // Gardé pour qu'un enregistrement range le fichier tel qu'il a été lu (Photoshop ne le convertit jamais)
    a.lutSource = std::make_shared<const std::vector<uint8_t>>(file->raw.begin(), file->raw.end());
    a.lutFormat = format;
    setColorLookupOrder(a, d.enumValue("dataOrder") == "bgrOrder", d.enumValue("tableOrder") == "rgbOrder");
    a.tetrahedral = false;
    a.dither = d.flag("Dthr", false);
    return a;
}

// Un profil ICC abstrait ou de liaison, chargé pour l'espace d'un document
bool namesProfile(const Descriptor& d)
{
    const auto type = d.enumValue("lookupType");
    return type == "abstractProfile" || type == "deviceLinkProfile";
}
std::optional<Adjustment> profileFrom(const Descriptor& d, const IccProfile* space)
{
    const auto* profile = d.get("profile");
    if (!profile || profile->type != Value::Type::Raw || profile->raw.empty() || profile->raw.size() > kLookupProfileLimit) return std::nullopt;
    const LutFormat fmt = d.enumValue("lookupType") == "abstractProfile" ? LutFormat::Abstract : LutFormat::DeviceLink;
    const auto name = d.text("Nm  ").value_or(d.text("NM  ").value_or("Profil.icc"));
    Adjustment a{.kind = Kind::ColorLookup};
    if (!loadColorLookup(a, name, std::string(profile->raw.begin(), profile->raw.end()), nullptr, fmt, space)) return std::nullopt;
    a.dither = d.flag("Dthr", false);
    return a;
}
Descriptor profileRecord(const Adjustment& a)
{
    const auto* type = a.lutFormat == LutFormat::Abstract ? "abstractProfile" : "deviceLinkProfile";
    Descriptor d;
    d.with("lookupType", Value::enumeration("colorLookupType", type)).with("Nm  ", Value::str(a.lutName)).with("Dthr", Value::boolean(a.dither));
    return std::move(d.with("profile", Value::rawData(*a.lutSource)));
}
bool holdsProfile(const Adjustment& a) { return validTable(a) && isLookupProfile(a.lutFormat) && a.lutSource && !a.lutSource->empty(); }

// Le profil de liaison que Photoshop range à côté d'une table : la table même, à deux niveaux près
bool sameTable(const Bytes& profile, const Adjustment& a)
{
    const auto link = openLookupProfile(LutFormat::DeviceLink, std::string_view(reinterpret_cast<const char*>(profile.data()), profile.size()), nullptr, nullptr);
    if (!link || !validTable(a)) return false;
    const int n = a.lutSize, step = std::max(1, (n - 1) / 16);
    const auto at = [n](int i) { return static_cast<float>(i) / static_cast<float>(n - 1); };
    for (int b = 0; b < n; b += step)
        for (int g = 0; g < n; g += step)
            for (int r = 0; r < n; r += step) {
                const float in[] = {at(r), at(g), at(b)};
                float out[3];
                link->apply(in, out);
                const float* want = a.lut->data() + 3 * ((static_cast<size_t>(b) * n + g) * n + r);
                for (int i = 0; i < 3; ++i)
                    if (!(std::abs(out[i] - std::clamp(want[i], 0.f, 1.f)) <= 2.5f / 255)) return false;
            }
    return true;
}

std::optional<Adjustment> readLookup(View data, const Context& ctx)
{
    Reader r(data);
    if (r.u16() != 1) return std::nullopt;
    const auto d = versionedPrefix(r.rest());
    if (!d) return std::nullopt;
    return namesProfile(*d) ? profileFrom(*d, ctx.profile.get()) : lutFrom(*d);
}

std::optional<Adjustment> readPhotoFilter(View data, const Context& ctx)
{
    Reader r(data);
    const int version = r.u16();
    Adjustment a;
    a.kind = Kind::PhotoFilter;
    Rgb color;
    if (version == 2) {
        const int space = r.u16();
        std::array<uint16_t, 4> c;
        for (uint16_t& v : c) v = r.u16();
        const auto rgb = space == 1 ? std::nullopt : legacyColor(space, c, ctx.cmyk.get());
        if (!rgb) return std::nullopt;
        color = *rgb;
    } else if (version == 3) {
        // XYZ (D50), rapporté au blanc
        constexpr float kD50[3] = {0.96422f, 1, 0.82521f};
        constexpr float m[3][3] = {{3.133856f, -1.616867f, -0.490615f}, {-0.978768f, 1.916142f, 0.033454f}, {0.071945f, -0.228991f, 1.405243f}};
        float xyz[3];
        for (size_t i = 0; i < 3; ++i) {
            xyz[i] = r.u32() / 32768.f;
            if (xyz[i] > 2) return std::nullopt;
            xyz[i] *= kD50[i];
        }
        for (size_t i = 0; i < 3; ++i) {
            const float v = std::clamp(m[i][0] * xyz[0] + m[i][1] * xyz[1] + m[i][2] * xyz[2], 0.f, 1.f);
            color[i] = v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1 / 2.4f) - 0.055f;
        }
    } else {
        return std::nullopt;
    }
    for (size_t i = 0; i < 3; ++i) a.filterColor[i] = std::clamp(color[i], 0.f, 1.f);
    a.density = std::clamp(r.u32() / 100.f, 0.f, 1.f);
    a.preserveLuminosity = r.u8() != 0;
    return a;
}

std::optional<Adjustment> read(std::string_view key, View data, const Bytes* cged, const Context& ctx)
{
    const bool ink = ctx.mode == ColorMode::Cmyk, lab = ctx.mode == ColorMode::Lab;
    const bool gray = ctx.mode == ColorMode::Grayscale || ctx.mode == ColorMode::Duotone || ctx.mode == ColorMode::Bitmap;
    Reader r(data);
    Adjustment a;
    using Space = Adjustment::ToneSpace;
    const auto toneSpace = ink ? Space::Cmyk : lab ? Space::Lab : Space::Rgb;
    if (key == "imAd") {
        if (data.empty()) return std::nullopt;
        auto native = decodeAdjustment(data.data(), data.size());
        if (native && (native->kind == Kind::Light || native->kind == Kind::ClarityDehaze || native->kind == Kind::Grain || native->kind == Kind::CameraRaw)) return native;
        return std::nullopt;
    }
    if (key == "nvrt") return a;
    if (key == "thrs") {
        a.kind = Kind::Threshold;
        a.threshold = std::clamp<int>(r.u16(), 1, 255);
        return a;
    }
    if (key == "post") {
        a.kind = Kind::Posterize;
        a.levels = std::clamp<int>(r.u16(), 2, 255);
        return a;
    }
    if (key == "brit") {
        a.kind = Kind::BrightnessContrast;
        if (const auto d = cged ? versionedPrefix(*cged) : std::nullopt) {
            // Une version étendue du réglage (Camera Raw) : d'autres clés que les siennes.
            constexpr std::string_view known[] = {"Vrsn", "Brgh", "Cntr", "means", "Lab ", "useLegacy", "Auto", "presetKind", "presetFileName"};
            bool extended = false;
            for (const auto& [name, value] : d->items) {
                float* field = nullptr;
                if (name == "Exps" || name == "Ex12" || name == "exposure") field = &a.exposure;
                else if (name == "Hghl" || name == "Hi12" || name == "highlights") field = &a.highlights;
                else if (name == "Shdw" || name == "Sh12" || name == "shadows") field = &a.shadows;
                else if (name == "Wh12" || name == "whites") field = &a.whites;
                else if (name == "Bk12" || name == "blacks") field = &a.blacks;
                else if (std::find(std::begin(known), std::end(known), name) == std::end(known)) return std::nullopt;
                if (field) {
                    const auto n = d->number(name);
                    if (!n || !(std::abs(*n) <= (field == &a.exposure ? 5 : 100))) return std::nullopt;
                    *field = static_cast<float>(*n);
                    extended = true;
                }
            }
            const auto b = d->number("Brgh"), c = d->number("Cntr");
            if (extended) {
                if (!b || *b != 0 || !c || !(std::abs(*c) <= 100) || d->flag("useLegacy", false)) return std::nullopt;
                a.kind = Kind::Light;
                a.contrast = static_cast<float>(*c);
                return a;
            }
            if (b && c) {
                a.brightness = static_cast<float>(*b);
                a.contrast = static_cast<float>(*c);
                a.legacy = d->flag("useLegacy", false);
                return a;
            }
        }
        a.brightness = r.i16();
        a.contrast = r.i16();
        a.legacy = true;
        return a;
    }
    if (key == "hue2") {
        a.kind = Kind::HueSaturation;
        r.skip(2);
        a.colorize = r.u8() != 0;
        r.skip(1);
        std::array<float, 3> tint, master;
        for (float& v : tint) v = r.i16();
        for (float& v : master) v = r.i16();
        if (tint[0] < 0) tint[0] += 360;
        const auto& shown = a.colorize ? tint : master;
        const auto& hidden = a.colorize ? master : tint;
        a.hue = shown[0], a.saturation = shown[1], a.lightness = shown[2];
        if (hidden != (a.colorize ? std::array<float, 3>{} : kColorizeDefaults)) a.hueHidden = hidden;
        for (HueRange& h : a.ranges) {
            if (r.remaining() < 14) break;
            std::array<float, 4> b;
            for (float& v : b) v = r.i16();
            h.bounds = canonicalHueBounds(b);
            h.hue = r.i16();
            h.saturation = r.i16();
            h.lightness = r.i16();
        }
        return a;
    }
    if (key == "expA") {
        a.kind = Kind::Exposure;
        r.skip(2);
        a.exposure = r.f32();
        a.offset = r.f32();
        a.gamma = r.f32();
        if (!std::isfinite(a.exposure) || !std::isfinite(a.offset) || !std::isfinite(a.gamma)) return std::nullopt;
        return a;
    }
    if (key == "levl") {
        a.kind = Kind::Levels;
        r.skip(2);
        a.levelsMaster = readLevels(r);
        for (LevelsChannel& c : a.levelsChannels) c = readLevels(r);
        a.toneSpace = toneSpace;
        if (ink && r.remaining() >= 10) a.levelsBlack = readLevels(r);
        if (gray) {
            const LevelsChannel g = a.levelsChannels[0];
            const bool alone = a.levelsMaster.isIdentity();
            if (alone) a.levelsMaster = g;
            a.levelsChannels.fill(alone ? LevelsChannel{} : g);
        }
        return a;
    }
    if (key == "curv") {
        auto c = readCurves(data, gray);
        if (c) {
            c->toneSpace = toneSpace;
            if (!ink) c->curveBlack.clear();
        }
        return c;
    }
    if (key == "selc") {
        a.kind = Kind::SelectiveColor;
        if (r.u16() != 1) return std::nullopt;
        a.relative = r.u16() == 0;
        r.skip(8);
        for (auto& range : a.selective)
            for (float& v : range) v = r.i16();
        return a;
    }
    if (key == "clrL") return readLookup(data, ctx);
    if (key == "grdm") return readGradientMap(data, ctx);
    if (key == "phfl") return readPhotoFilter(data, ctx);
    if (key == "vibA" || key == "blwh") {
        const auto d = versionedPrefix(data);
        if (!d) return std::nullopt;
        if (key == "vibA") {
            a.kind = Kind::Vibrance;
            a.vibrance = static_cast<float>(std::clamp(d->number("vibrance", 0), -100., 100.));
            a.temperature = static_cast<float>(std::clamp(d->number("temperature", 0), -100., 100.));
            a.tint = static_cast<float>(std::clamp(d->number("tint", 0), -100., 100.));
            a.vibranceSaturation = static_cast<float>(std::clamp(d->number("Strt", 0), -100., 100.));
            a.legacy = d->flag("useLegacy", true); // écrite seulement à faux, par la méthode actuelle
            return a;
        }
        a.kind = Kind::BlackWhite;
        // Un calque garde ses pondérations hors de -200 à 300, la plage du panneau (PhotoCraft #25567)
        for (size_t i = 0; i < 6; ++i) a.bwWeights[i] = static_cast<float>(std::clamp(d->number(kBwKeys[i], a.bwWeights[i]), -1e6, 1e6));
        a.bwTint = d->flag("useTint", false);
        if (const Descriptor* t = d->obj("tintColor"))
            if (const auto c = colorFromDesc(*t, ctx.cmyk.get()))
                for (size_t i = 0; i < 3; ++i) a.tintColor[i] = std::clamp((*c)[i], 0.f, 1.f);
        return a;
    }
    if (key == "blnc") {
        a.kind = Kind::ColorBalance;
        for (auto& tone : a.balance)
            for (float& v : tone) v = std::clamp<float>(r.i16(), -100, 100);
        a.preserveLuminosity = r.u8() != 0;
        return a;
    }
    if (key == "mixr") {
        a.kind = Kind::ChannelMixer;
        if (r.u16() != 1) return std::nullopt;
        a.monochrome = r.u16() != 0;
        // Les anciens exports RVB répètent la première sortie et n'utilisent aucune entrée noire.
        bool rgb = data.size() == 44 && std::equal(data.begin() + 4, data.begin() + 14, data.begin() + 34);
        for (size_t i = 0; rgb && i < 4; ++i) rgb = !data[10 + i * 10] && !data[11 + i * 10];
        if (ink && !rgb) {
            a.toneSpace = Space::Cmyk;
            for (size_t i = 0; i < 4; ++i) {
                if (i && a.monochrome && !r.remaining()) break;
                for (float& v : a.inkMixer[i]) v = std::clamp<int>(r.i16(), -200, 200) / 100.f;
            }
            return a;
        }
        if (lab) a.toneSpace = Space::Lab;
        for (size_t i = 0; i < 3; ++i) {
            if (i && a.monochrome && r.remaining() < 10) {
                a.mixer[i] = {};
                continue;
            }
            for (size_t k = 0; k < 5; ++k) {
                const int v = std::clamp<int>(r.i16(), -200, 200);
                if (k == 3 && v) return std::nullopt;
                if (k != 3) a.mixer[i][k == 4 ? 3 : k] = v / 100.f;
            }
        }
        return a;
    }
    return std::nullopt;
}

uint16_t q255(float v) { return static_cast<uint16_t>(std::lround(std::clamp(v, 0.f, 1.f) * 255)); }
int word(float v, float lo = -32768, float hi = 32767) { return static_cast<int>(std::lround(std::clamp(v, lo, hi))); }
Value whole(float v, float lo, float hi) { return Value::integer(word(v, lo, hi)); }

void writeLevels(Writer& w, const LevelsChannel& c)
{
    w.u16(q255(c.inBlack));
    w.u16(q255(c.inWhite));
    w.u16(q255(c.outBlack));
    w.u16(q255(c.outWhite));
    w.u16(static_cast<uint16_t>(word(c.gamma * 100, 1, 999)));
}

void writeGradientMap(Writer& w, const Adjustment& a)
{
    auto stops = a.gradientStops;
    if (stops.empty()) stops = {{0.f, {0, 0, 0}}, {1.f, {1, 1, 1}}};
    if (stops.size() == 1) stops = {{0.f, stops[0].second}, {1.f, stops[0].second}};
    const bool classic = a.gradientMethod == GradientMethod::Classic;
    w.u16(classic ? 1 : 3);
    w.u8(a.reverse);
    w.u8(a.dither);
    if (!classic) w.tag(methodCode(a.gradientMethod));
    writeUnicode(w, "Custom", true);
    w.u16(static_cast<uint16_t>(stops.size()));
    for (size_t i = 0; i < stops.size(); ++i) {
        const float mid = i && i - 1 < a.gradientMidpoints.size() ? std::clamp(a.gradientMidpoints[i - 1], 0.05f, 0.95f) : 0.5f;
        w.u32(static_cast<uint32_t>(std::lround(std::clamp(stops[i].first, 0.f, 1.f) * 4096)));
        w.u32(static_cast<uint32_t>(std::lround(mid * 100)));
        w.u16(0);
        for (const float c : stops[i].second) w.u16(static_cast<uint16_t>(std::lround(std::clamp(c, 0.f, 1.f) * 65535)));
        w.u32(0);
    }
    w.u16(2);
    for (const uint32_t t : {0u, 4096u}) {
        w.u32(t);
        w.u32(50);
        w.u16(255);
    }
    w.u16(2);
    w.u16(static_cast<uint16_t>(std::lround(std::clamp(a.gradientSmoothness, 0.f, 1.f) * 4096)));
    w.u16(32); // longueur du reste : réglages d'un dégradé « Bruit », à leurs valeurs par défaut
    w.u16(0);
    w.u32(0);
    w.u16(0);
    w.u16(0);
    w.u32(2048);
    w.u16(3);
    for (int i = 0; i < 8; ++i) w.u16(i < 4 ? 0 : 0x8000);
    w.u16(0);
    w.pad(4);
}

} // namespace

std::optional<Adjustment> parseAdjustment(std::string_view key, View data, const Bytes* cged, const Context& c)
{
    try {
        return read(key, data, cged, c);
    } catch (const PsdError&) {
        return std::nullopt;
    }
}

// L'évènement « colorLookup » d'une action : une table 3D, ou un profil, lu pour sRVB et repris pour l'espace du document où
// l'étape se joue (lookupInSpace). Un profil rangé avec une table et qui dit autre chose qu'elle garde l'étape
std::optional<Adjustment> lookupFromAction(const Descriptor& d)
{
    for (const auto& [key, v] : d.items)
        if (std::ranges::find(kLookupKeys, key) == std::end(kLookupKeys) || std::ranges::count(d.items, key, [](const auto& i) { return i.first; }) > 1) return std::nullopt;
    const Value *profile = d.get("profile"), *dither = d.get("Dthr");
    if ((profile && profile->type != Value::Type::Raw) || !dither || dither->type != Value::Type::Boolean) return std::nullopt;
    if (namesProfile(d)) return d.items.size() == 4 && d.text("Nm  ") ? profileFrom(d, nullptr) : std::nullopt;
    if (d.enumValue("lookupType") != "3DLUT" || !d.text("LUT3DFileName") || std::ranges::find(kLutFormats, d.enumValue("LUTFormat")) == std::end(kLutFormats)) return std::nullopt;
    auto a = lutFrom(d);
    return a && profile && !profile->raw.empty() && !sameTable(profile->raw, *a) ? std::nullopt : std::move(a);
}

std::optional<Descriptor> lookupToAction(const Adjustment& a)
{
    if (holdsProfile(a)) return profileRecord(a);
    if (!validTable(a) || isLookupProfile(a.lutFormat)) return std::nullopt;
    const LutRecord lut = lutRecord(a);
    Descriptor d;
    d.with("lookupType", Value::enumeration("colorLookupType", "3DLUT")).with("Nm  ", Value::str(lut.name)).with("Dthr", Value::boolean(lut.dither));
    d.with("LUTFormat", Value::enumeration("LUTFormatType", std::string(kLutFormats[static_cast<int>(lut.format)])));
    if (lut.bgrData) d.with("dataOrder", Value::enumeration("colorLookupOrder", "bgrOrder"));
    if (lut.rgbTable) d.with("tableOrder", Value::enumeration("colorLookupOrder", "rgbOrder"));
    return std::move(d.with("LUT3DFileData", Value::rawData(Bytes(lut.data.begin(), lut.data.end()))).with("LUT3DFileName", Value::str(lut.name)));
}

std::optional<Bytes> completeLookupProfile(View block, const Adjustment& adjustment)
{
    if (!validTable(adjustment) || block.size() < 2) return {};
    auto desc = versionedPrefix(block.subspan(2));
    if (!desc) return {};
    const Value* profile = desc->get("profile");
    if (profile && (profile->type != Value::Type::Raw || !profile->raw.empty())) return {};
    // Ancien export d'Imagine : compléter le seul champ manquant sans remplacer le fichier ni ses options.
    desc->set("profile", Value::rawData(lookupProfile(adjustment)));
    Writer w;
    writeLookup(w, *desc);
    return std::move(w.out);
}

std::vector<Block> writeAdjustment(const Adjustment& a, const Context&)
{
    Writer w;
    const auto one = [&](const char* key) { return std::vector<Block>{{"8BIM", key, share(std::move(w.out))}}; };
    const auto described = [](const Descriptor& d) { return share(versionedBytes(d)); };
    switch (a.kind) {
    case Kind::Invert: return one("nvrt");
    case Kind::Threshold:
        w.u16(static_cast<uint16_t>(std::clamp(a.threshold, 1, 255)));
        w.u16(0);
        return one("thrs");
    case Kind::Posterize:
        w.u16(static_cast<uint16_t>(std::clamp(a.levels, 2, 255)));
        w.u16(0);
        return one("post");
    case Kind::BrightnessContrast: {
        w.i16(word(a.brightness));
        w.i16(word(a.contrast));
        w.u16(127);
        w.u8(0);
        const Descriptor d = Descriptor()
                                 .with("Vrsn", Value::integer(1))
                                 .with("Brgh", Value::integer(word(a.brightness)))
                                 .with("Cntr", Value::integer(word(a.contrast)))
                                 .with("means", Value::integer(127))
                                 .with("Lab ", Value::boolean(false))
                                 .with("useLegacy", Value::boolean(a.legacy))
                                 .with("Auto", Value::boolean(false));
        auto blocks = one("brit");
        blocks.push_back({"8BIM", "CgEd", described(d)});
        return blocks;
    }
    case Kind::HueSaturation: {
        w.u16(2);
        w.u8(a.colorize);
        w.u8(0);
        const std::array<float, 3> shown = {a.hue, a.saturation, a.lightness};
        std::array<float, 3> tint = a.colorize ? shown : a.hueHidden.value_or(kColorizeDefaults);
        const std::array<float, 3> master = a.colorize ? a.hueHidden.value_or(std::array<float, 3>{}) : shown;
        tint[0] -= 360 * std::floor(tint[0] / 360);
        if (tint[0] > 180) tint[0] -= 360;
        for (const float v : tint) w.i16(word(v));
        for (const float v : master) w.i16(word(v));
        for (const HueRange& h : a.ranges) {
            for (const float b : h.bounds) w.u16(static_cast<uint16_t>(std::lround(b - 360 * std::floor(b / 360)) % 360));
            for (const float v : {h.hue, h.saturation, h.lightness}) w.i16(word(v));
        }
        return one("hue2");
    }
    case Kind::Exposure:
        w.u16(1);
        w.f32(a.exposure);
        w.f32(a.offset);
        w.f32(a.gamma);
        w.u8(1);
        return one("expA");
    case Kind::Levels:
        w.u16(2);
        writeLevels(w, a.levelsMaster);
        for (const LevelsChannel& c : a.levelsChannels) writeLevels(w, c);
        writeLevels(w, a.toneSpace == Adjustment::ToneSpace::Cmyk ? a.levelsBlack : LevelsChannel{});
        for (int i = 5; i < 29; ++i) writeLevels(w, {});
        return one("levl");
    case Kind::Curves: {
        w.u8(a.curvePencil);
        w.u16(1);
        const bool ink = a.toneSpace == Adjustment::ToneSpace::Cmyk;
        w.u32(ink ? 0b11111 : 0b1111);
        const CurvePoints* all[] = {&a.curveMaster, &a.curveChannels[0], &a.curveChannels[1], &a.curveChannels[2], &a.curveBlack};
        const auto points = [&w](const CurvePoints* c) {
            const CurvePoints line = {{0.f, 0.f}, {1.f, 1.f}};
            const CurvePoints& pts = c->empty() ? line : *c;
            const size_t n = std::min<size_t>(pts.size(), 19);
            w.u16(static_cast<uint16_t>(n));
            for (size_t i = 0; i < n; ++i) {
                w.u16(q255(pts[i].second));
                w.u16(q255(pts[i].first));
            }
        };
        const std::span curves = std::span(all).first(ink ? 5 : 4);
        for (const CurvePoints* c : curves) {
            if (!a.curvePencil) points(c);
            else for (const float v : curveMapSamples(*c)) w.u8(static_cast<uint8_t>(q255(v)));
        }
        // Photoshop répète chaque courbe après le numéro de sa couche ; des lecteurs refusent le bloc sans cette partie
        // (PhotoCraft #16448). La forme d'une courbe au crayon n'y est pas connue : rien pour elle
        if (!a.curvePencil) {
            for (const char c : std::string_view("Crv ")) w.u8(static_cast<uint8_t>(c));
            w.u16(4);
            w.u32(static_cast<uint32_t>(curves.size()));
            for (size_t i = 0; i < curves.size(); ++i) {
                w.u16(static_cast<uint16_t>(i));
                points(curves[i]);
            }
        }
        return one("curv");
    }
    case Kind::Vibrance: {
        // Dans l'ordre de Photoshop, sans les valeurs nulles une fois arrondies (PhotoCraft #28978)
        Descriptor d;
        // Comme Photoshop (PhotoCraft #28978) : un curseur à 0 n'est pas écrit, et l'ancienne méthode n'a pas de clé
        const auto put = [&d](const char* key, float v) {
            if (std::round(std::clamp(v, -100.f, 100.f)) != 0) d.with(key, whole(v, -100, 100));
        };
        put("temperature", a.temperature);
        put("tint", a.tint);
        if (!a.legacy) d.with("useLegacy", Value::boolean(false));
        put("vibrance", a.vibrance);
        put("Strt", a.vibranceSaturation);
        return {{"8BIM", "vibA", described(d)}};
    }
    case Kind::ColorBalance:
        for (const auto& tone : a.balance)
            for (const float v : tone) w.i16(word(v, -100, 100));
        w.u8(a.preserveLuminosity);
        w.u8(0);
        return one("blnc");
    case Kind::BlackWhite: {
        Descriptor d;
        for (size_t i = 0; i < 6; ++i) d.with(kBwKeys[i], whole(a.bwWeights[i], -1000000, 1000000));
        d.with("useTint", Value::boolean(a.bwTint))
            .with("tintColor", Value::obj(colorToDesc(a.tintColor)))
            .with("bwPresetKind", Value::integer(1))
            .with("blackAndWhitePresetFileName", Value::str(""));
        return {{"8BIM", "blwh", described(d)}};
    }
    case Kind::PhotoFilter:
        w.u16(2);
        w.u16(0);
        for (const float v : a.filterColor) w.u16(static_cast<uint16_t>(std::lround(std::clamp(v, 0.f, 1.f) * 65535)));
        w.u16(0);
        w.u32(static_cast<uint32_t>(std::lround(std::clamp(a.density, 0.f, 1.f) * 100)));
        w.u8(a.preserveLuminosity);
        w.pad(4);
        return one("phfl");
    case Kind::ChannelMixer:
        w.u16(1);
        w.u16(a.monochrome);
        if (a.toneSpace == Adjustment::ToneSpace::Cmyk) {
            for (const auto& row : a.inkMixer)
                for (float v : row) w.i16(word(v * 100, -200, 200));
            return one("mixr");
        }
        for (const size_t i : {0, 1, 2, 0}) {
            const auto& row = a.mixer[i];
            for (size_t k = 0; k < 3; ++k) w.i16(word(row[k] * 100, -200, 200));
            w.u16(0);
            w.i16(word(row[3] * 100, -200, 200));
        }
        return one("mixr");
    case Kind::GradientMap: writeGradientMap(w, a); return one("grdm");
    case Kind::SelectiveColor:
        w.u16(1);
        w.u16(!a.relative);
        w.u64(0);
        for (const auto& range : a.selective)
            for (const float v : range) w.i16(word(v, -100, 100));
        return one("selc");
    case Kind::ColorLookup: {
        if (holdsProfile(a)) {
            writeLookup(w, profileRecord(a));
            return one("clrL");
        }
        const LutRecord lut = lutRecord(a);
        writeLookup(w, Descriptor()
                              .with("lookupType", Value::enumeration("colorLookupType", "3DLUT"))
                              .with("NM  ", Value::str(lut.name))
                              .with("Dthr", Value::boolean(lut.dither))
                              .with("profile", Value::rawData(lookupProfile(a)))
                              .with("LUTFormat", Value::enumeration("LUTFormatType", std::string(kLutFormats[static_cast<int>(lut.format)])))
                              .with("dataOrder", Value::enumeration("colorLookupOrder", lut.bgrData ? "bgrOrder" : "rgbOrder"))
                              .with("tableOrder", Value::enumeration("colorLookupOrder", lut.rgbTable ? "rgbOrder" : "bgrOrder"))
                              .with("LUT3DFileData", Value::rawData(Bytes(lut.data.begin(), lut.data.end())))
                              .with("LUT3DFileName", Value::str(lut.name)));
        return one("clrL");
    }
    case Kind::Light:
    case Kind::ClarityDehaze:
    case Kind::CameraRaw:
    case Kind::Grain: return {{"8BIM", "imAd", share(encodeAdjustment(a))}};
    case Kind::Desaturate:
    case Kind::ReplaceColor: break; // jamais des calques
    }
    return {};
}

} // namespace img::psd

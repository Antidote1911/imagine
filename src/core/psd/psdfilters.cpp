// Filtres dynamiques : l'élément « filterFX » d'un objet dynamique ↔ une commande du menu Filtre et les champs de sa
// boîte de dialogue, d'après PhotoCraft (crates/io/src/smart_map). Un filtre inconnu garde son élément tel quel.
// Niveaux, Courbes et Teinte/Saturation (Image › Réglages sur un objet dynamique) gardent le réglage entier en
// « x:adj= » (img::encodeAdjustment en base64), comme le fait l'interface.
#include "psdmap.h"

#include "../adjust.h"
#include "../camerasettings.h"
#include "../smartadjustment.h"
#include "../smartwarp.h"
#include "../json.h"
#include "../filtergallery.h"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <utility>

namespace img::psd {

namespace {

constexpr const char* kUnsupported = "psd.unsupportedFilter";
constexpr const char* kAutoTone = "image.autoTone";
constexpr const char* kAutoContrast = "image.autoContrast";
constexpr const char* kRaw = "x:psd=";

// Un champ de la boîte, dans l'ordre où ActionsPanel les relève (après la case Aperçu) :
// s nombre et son curseur (pas : k), n nombre seul, c liste, r boutons radio, b case à cocher, p point relatif, t plage de tons, a angle de correction.
// type : « int », « dbl » ou l'unité du nombre ; le type de l'énumération pour c et r.
struct Field {
    char kind;
    const char* key;
    const char* type = "";
    double k = 1;
    std::vector<std::string_view> codes = {};
};

struct Known {
    const char* classId;
    int id; // 0 : les quatre lettres de la classe
    const char* name;
    const char* command;
    std::vector<Field> fields = {};
    const char* seed = nullptr; // réglage qui garde la graine
    bool colors = false;        // le premier plan et l'arrière-plan comptent
    bool strict = false;        // une clé de plus en change le sens
};

const std::vector<Known>& table()
{
    static const std::vector<Known> known = {
        {"GsnB", 0, "Gaussian Blur...", "filter.blur.gaussianBlur", {{'s', "Rds ", "#Pxl", 10}}},
        {"boxblur", 840, "Box Blur...", "filter.blur.boxBlur", {{'s', "Rds ", "#Pxl", 1}}},
        {"MtnB", 0, "Motion Blur...", "filter.blur.motionBlur", {{'s', "Angl", "int", 1}, {'s', "Dstn", "#Pxl", 1}}},
        {"surfaceBlur", 1135, "Surface Blur...", "filter.blur.surfaceBlur", {{'s', "Rds ", "#Pxl", 1}, {'s', "Thsh", "int", 1}}, nullptr, false, true},
        {"SmrB", 0, "Smart Blur...", "filter.blur.smartBlur",
         {{'s', "Rds ", "dbl", 10}, {'s', "Thsh", "dbl", 10}, {'c', "SmBQ", "SmBQ", 1, {"SBQL", "SBQM", "SBQH"}}, {'c', "SmBM", "SmBM", 1, {"SBMN", "SBME", "SBMO"}}},
         nullptr, false, true},
        {"RdlB", 0, "Radial Blur...", "filter.blur.radialBlur",
         {{'s', "Amnt", "int", 1}, {'r', "BlrM", "BlrM", 1, {"Spn ", "Zm  "}}, {'r', "BlrQ", "BlrQ", 1, {"Drft", "Gd  ", "Bst "}},
          {'p', "Cntr"}}, nullptr, false, true},
        {"UnsM", 0, "Unsharp Mask...", "filter.sharpen.unsharpMask", {{'s', "Amnt", "#Prc", 1}, {'s', "Rds ", "#Pxl", 10}, {'s', "Thsh", "int", 1}}},
        {"AdNs", 0, "Add Noise...", "filter.noise.addNoise",
         {{'s', "Nose", "#Prc", 100}, {'r', "Dstr", "Dstr", 1, {"Unfr", "Gsn "}}, {'b', "Mnch"}}, "FlRs"},
        {"Mdn ", 0, "Median...", "filter.noise.median", {{'s', "Rds ", "#Pxl", 1}}},
        {"DstS", 0, "Dust & Scratches...", "filter.noise.dustAndScratches", {{'s', "Rds ", "int", 1}, {'s', "Thsh", "int", 1}}, nullptr, false, true},
        {"HghP", 0, "High Pass...", "filter.other.highPass", {{'s', "Rds ", "#Pxl", 10}}},
        {"Mxm ", 0, "Maximum...", "filter.other.maximum", {{'s', "Rds ", "#Pxl", 10}}},
        {"Mnm ", 0, "Minimum...", "filter.other.minimum", {{'s', "Rds ", "#Pxl", 10}}},
        {"Ofst", 0, "Offset...", "filter.other.offset",
         {{'n', "Hrzn", "int"}, {'n', "Vrtc", "int"}, {'r', "Fl  ", "FlMd", 1, {"Bckg", "Rpt ", "Wrp "}}}, nullptr, false, true},
        {"Msc ", 0, "Mosaic...", "filter.pixelate.mosaic", {{'s', "ClSz", "#Pxl", 1}}},
        {"Mztn", 0, "Mezzotint...", "filter.pixelate.mezzotint",
         {{'c', "MztT", "MztT", 1, {"FnDt", "MdmD", "GrnD", "CrsD", "ShrL", "MdmL", "LngL", "ShSt", "MdmS", "LngS"}}}, nullptr, false, true},
        {"ClrH", 0, "Color Halftone...", "filter.pixelate.colorHalftone",
         {{'n', "Rds ", "int"}, {'n', "Ang1", "int"}, {'n', "Ang2", "int"}, {'n', "Ang3", "int"}, {'n', "Ang4", "int"}}, nullptr, false, true},
        {"Crst", 0, "Crystallize...", "filter.pixelate.crystallize", {{'s', "ClSz", "int", 1}}},
        {"Pntl", 0, "Pointillize...", "filter.pixelate.pointillize", {{'s', "ClSz", "int", 1}}, nullptr, true},
        {"Embs", 0, "Emboss...", "filter.stylize.emboss", {{'s', "Angl", "int", 1}, {'s', "Hght", "int", 1}, {'s', "Amnt", "int", 1}}},
        {"Dfs ", 0, "Diffuse...", "filter.stylize.diffuse", {{'r', "Md  ", "DfsM", 1, {"Nrml", "DrkO", "LghO", "anisotropic"}}}},
        {"TrcC", 0, "Trace Contour...", "filter.stylize.traceContour", {{'s', "Lvl ", "int", 1}, {'r', "Edg ", "CntE", 1, {"Lwr ", "Upr "}}}},
        {"Wnd ", 0, "Wind...", "filter.stylize.wind", {{'r', "WndM", "WndM", 1, {"Wnd ", "Blst", "Stgr"}}, {'r', "Drct", "Drct", 1, {"Left", "Rght"}}}},
        {"Extr", 0, "Extrude...", "filter.stylize.extrude",
         {{'r', "ExtT", "ExtT", 1, {"Blks", "Pyrm"}},
          {'s', "ExtS", "int", 1},
          {'s', "ExtD", "int", 1},
          {'r', "ExtR", "ExtR", 1, {"Rndm", "LvlB"}},
          {'b', "ExtF"},
          {'b', "ExtM"}}},
        {"Tls ", 0, "Tiles...", "filter.stylize.tiles", {{'n', "TlNm", "int"}, {'n', "TlOf", "int"}, {'r', "FlCl", "FlCl", 1, {"FlBc", "FlFr", "FlIn", "FlSm"}}}, nullptr, true},
        {"smartSharpen", 1131, "Smart Sharpen...", "filter.sharpen.smartSharpen",
         {{'s', "Amnt", "#Prc", 1}, {'s', "Rds ", "#Pxl", 10}, {'s', "noiseReduction", "#Prc", 1}, {'c', "blur", "blurType", 1, {"GsnB", "lensBlur", "MtnB"}},
          {'t', "sdwM"}, {'t', "hglM"}, {'a', "Angl"}}, nullptr, false, true},
        {"Pnch", 0, "Pinch...", "filter.distort.pinch", {{'s', "Amnt", "int", 1}}, nullptr, false, true},
        {"Twrl", 0, "Twirl...", "filter.distort.twirl", {{'s', "Angl", "int", 1}}, nullptr, false, true},
        {"Rple", 0, "Ripple...", "filter.distort.ripple", {{'s', "Amnt", "int", 1}, {'c', "RplS", "RplS", 1, {"Sml ", "Mdm ", "Lrg "}}}, nullptr, false, true},
        {"Sphr", 0, "Spherize...", "filter.distort.spherize", {{'s', "Amnt", "int", 1}, {'c', "SphM", "SphM", 1, {"Nrml", "HrzO", "VrtO"}}}, nullptr, false, true},
        {"Plr ", 0, "Polar Coordinates...", "filter.distort.polarCoordinates", {{'r', "Cnvr", "Cnvr", 1, {"RctP", "PlrR"}}}, nullptr, false, true},
        {"ZgZg", 0, "ZigZag...", "filter.distort.zigZag",
         {{'s', "Amnt", "int", 1}, {'s', "NmbR", "int", 1}, {'c', "ZZTy", "ZZTy", 1, {"ArnC", "OtFr", "PndR"}}}, nullptr, false, true},
        {"Wave", 0, "Wave...", "filter.distort.wave",
         {{'n', "NmbG", "int"}, {'n', "WLMn", "int"}, {'n', "WLMx", "int"}, {'n', "AmMn", "int"}, {'n', "AmMx", "int"}, {'n', "SclH", "int"}, {'n', "SclV", "int"},
          {'r', "Wvtp", "Wvtp", 1, {"WvSn", "WvTr", "WvSq"}}, {'r', "UndA", "UndA", 1, {"WrpA", "RptE"}}},
         "RndS", false, true},
        {"Fbrs", 0, "Fibers...", "filter.render.fibers", {{'s', "Vrnc", "int", 1}, {'s', "Strg", "int", 1}}, "RndS", true, true},
        {"Clds", 0, "Clouds", "filter.render.clouds", {}, "FlRs", true, true},
        {"DfrC", 0, "Difference Clouds", "filter.render.differenceClouds", {}, "FlRs", true, true},
        {"Blr ", 0, "Blur", "filter.blur.blur"},
        {"BlrM", 0, "Blur More", "filter.blur.blurMore"},
        {"Avrg", 0, "Average", "filter.blur.average"},
        {"Dspc", 0, "Despeckle", "filter.noise.despeckle"},
        {"FndE", 0, "Find Edges", "filter.stylize.findEdges"},
        {"Fct ", 0, "Facet", "filter.pixelate.facet"},
        {"Frgm", 0, "Fragment", "filter.pixelate.fragment"},
        {"Shrp", 0, "Sharpen", "filter.sharpen.sharpen"},
        {"ShrM", 0, "Sharpen More", "filter.sharpen.sharpenMore"},
        {"ShrE", 0, "Sharpen Edges", "filter.sharpen.sharpenEdges"},
        {"Slrz", 0, "Solarize", "filter.stylize.solarize"},
        {"NTSC", 0, "NTSC Colors", "filter.video.ntscColors"}, // PhotoCraft #30258
        // Image › Réglages › Négatif : pas de réglage, pas de Fltr
        {"Invr", 0, "Invert", "image.adjustments.invert", {}, nullptr, false, true},
    };
    return known;
}

// Évènements d'action de Désentrelacement et de TSL/TSI (PhotoCraft steps_other.rs), chaque clé avec la valeur que Photoshop
// prend quand elle manque
struct Listed {
    Known known;
    std::vector<const char*> defaults;
};
const std::vector<Listed>& listedFilters()
{
    static const std::vector<Listed> all = {
        {{"Dntr", 0, "De-Interlace...", "filter.video.deInterlace", {{'r', "IntE", "IntE", 1, {"ElmO", "ElmE"}}, {'r', "IntC", "IntC", 1, {"CrtD", "CrtI"}}}, nullptr, false, true},
         {"ElmO", "CrtI"}},
        {{"HsbP", 0, "HSB/HSL...", "filter.other.hsbHsl",
          {{'r', "Inpt", "ClrS", 1, {"RGBC", "HSBl", "HSLC"}}, {'r', "Otpt", "ClrS", 1, {"RGBC", "HSBl", "HSLC"}}}, nullptr, false, true},
         {"RGBC", "HSBl"}},
    };
    return all;
}

// Un code de quatre lettres comme l'entier gros-boutiste que Photoshop écrit
int codeOf(const char* code)
{
    const auto* c = reinterpret_cast<const uint8_t*>(code);
    return static_cast<int>(uint32_t{c[0]} << 24 | uint32_t{c[1]} << 16 | uint32_t{c[2]} << 8 | c[3]);
}

int idOf(const Known& k) { return k.id ? k.id : codeOf(k.classId); }

std::string numberText(double v)
{
    char b[32];
    const auto r = std::to_chars(b, b + sizeof b, v);
    return std::string(b, r.ptr);
}

std::string hex(View b)
{
    static constexpr char digits[] = "0123456789abcdef";
    std::string s;
    s.reserve(b.size() * 2);
    for (const uint8_t v : b) s += digits[v >> 4], s += digits[v & 15];
    return s;
}

std::optional<Bytes> unhex(std::string_view s)
{
    if (s.size() % 2) return std::nullopt;
    Bytes out(s.size() / 2);
    for (size_t i = 0; i < out.size(); ++i)
        if (const auto r = std::from_chars(s.data() + i * 2, s.data() + i * 2 + 2, out[i], 16); r.ec != std::errc() || r.ptr != s.data() + i * 2 + 2) return std::nullopt;
    return out;
}

std::optional<std::string> extra(const SmartFilter& f, std::string_view key)
{
    for (const std::string& v : f.values)
        if (v.starts_with(key)) return v.substr(key.size());
    return std::nullopt;
}

// « #aarrggbb » ↔ RGBC
std::string rgbText(const Rgb& c)
{
    char b[16];
    std::snprintf(b, sizeof b, "#ff%02x%02x%02x", static_cast<unsigned>(std::lround(std::clamp(c[0], 0.f, 1.f) * 255)),
                  static_cast<unsigned>(std::lround(std::clamp(c[1], 0.f, 1.f) * 255)), static_cast<unsigned>(std::lround(std::clamp(c[2], 0.f, 1.f) * 255)));
    return b;
}

std::optional<std::string> colorText(const Descriptor& item, const char* key, bool strict)
{
    const Descriptor* d = item.obj(key);
    if (!d) return std::nullopt;
    if (strict) {
        if (d->classId != "RGBC" || d->items.size() != 3) return {};
        for (const char* channel : {"Rd  ", "Grn ", "Bl  "}) {
            const auto* v = d->get(channel);
            if (!v || v->type != Value::Type::Double || !(v->number >= 0 && v->number <= 255)) return {};
        }
    }
    const auto c = colorFromDesc(*d, nullptr);
    if (!c) return std::nullopt;
    return rgbText(*c);
}

Value colorValue(const std::optional<std::string>& text, float usual)
{
    Rgb c{usual, usual, usual};
    if (text && text->size() == 9)
        if (const auto b = unhex(std::string_view(*text).substr(1)))
            for (size_t i = 0; i < 3; ++i) c[i] = (*b)[i + 1] / 255.f;
    return Value::obj(colorToDesc(c));
}

// Les réglages du filtre k comme champs de sa boîte ; rien s'il y manque ou s'y ajoute quelque chose
std::optional<std::vector<std::string>> fieldsOf(const Known& k, const Descriptor& d)
{
    if (k.colors && k.seed) {
        // Les textures PSD ne sont éditables que si tous les réglages sont reconnus et entiers.
        if (d.items.size() != k.fields.size() + 1) return {};
        for (const auto& entry : d.items)
            if (entry.second.type != Value::Type::Integer) return {};
    }
    if (k.strict)
        for (const auto& [key, v] : d.items) {
            const auto is = [&key](const char* x) { return x && key == x; };
            if (!is(k.seed) && !is("presetKind") && !is("useLegacy") && std::none_of(k.fields.begin(), k.fields.end(), [&](const Field& f) { return is(f.key); })) return std::nullopt;
        }
    if (d.flag("useLegacy", false)) return std::nullopt; // Netteté optimisée, ancien calcul
    std::vector<std::string> out{"-"}; // Aperçu
    for (const Field& f : k.fields) {
        if (f.kind == 's' || f.kind == 'n') {
            const auto v = d.number(f.key);
            if (!v || !std::isfinite(*v)) return std::nullopt;
            out.push_back("s:" + numberText(*v));
            if (f.kind == 's') out.push_back("r:" + std::to_string(std::lround(std::clamp(*v * f.k, -1e9, 1e9))));
        } else if (f.kind == 't') {
            if (!d.get("sdwM") && !d.get("hglM")) {
                if (d.get("Angl")) out.insert(out.end(), {"s:0", "r:0", "s:50", "r:50", "s:1", "r:1"});
                continue;
            }
            const auto* tone = d.obj(f.key);
            if (!tone || tone->classId != "adaptCorrectTones" || tone->items.size() != 3) return {};
            for (const char* key : {"Amnt", "Wdth", "Rds "}) {
                const auto* v = tone->get(key);
                const bool radius = std::string_view(key) == "Rds ";
                if (!v || !(v->number >= (radius ? 1 : 0) && v->number <= 100) || std::floor(v->number) != v->number) return {};
                if (radius ? v->type != Value::Type::Integer : (v->type != Value::Type::Unit || v->text != "#Prc")) return {};
                out.push_back("s:" + numberText(v->number));
                out.push_back("r:" + numberText(v->number));
            }
        } else if (f.kind == 'a') {
            // Un angle peut subsister avec lensBlur dans un PSD de Photoshop 28.1.
            // Seul le mode MtnB l'applique au rendu.
            const auto* kind = d.get("blur");
            if (!kind || kind->type != Value::Type::Enum || kind->text != "blurType") return {};
            const auto* angle = d.get(f.key);
            if (!angle && kind->id != "MtnB") continue;
            if (kind->id == "GsnB" || !angle || angle->type != Value::Type::Integer || angle->number < -180 || angle->number > 180) return {};
            out.push_back("s:" + numberText(angle->number));
        } else if (f.kind == 'p') {
            if (!d.get(f.key)) continue; // anciens fichiers Imagine, centre par défaut
            const auto* pos = d.obj(f.key);
            if (!pos || pos->classId != "Pnt " || pos->items.size() != 2) return {};
            const auto* x = pos->get("Hrzn");
            const auto* y = pos->get("Vrtc");
            const auto valid = [](const Value* v) { return v && v->type == Value::Type::Double && std::isfinite(v->number); };
            if (!valid(x) || !valid(y)) return {};
            // Un centre hors de l'image rend flou depuis le point le plus proche au-dedans (PhotoCraft #30154)
            const auto inside = [](const Value* v) { return numberText(std::clamp(v->number, 0.0, 1.0)); };
            out.push_back("l:[" + inside(x) + "," + inside(y) + "]");
        } else if (f.kind == 'b') {
            const Value* v = d.get(f.key);
            if (!v || v->type != Value::Type::Boolean) return std::nullopt;
            out.push_back(v->number != 0 ? "b:1" : "b:0");
        } else {
            const std::string code = d.enumValue(f.key);
            const auto at = std::find(f.codes.begin(), f.codes.end(), code);
            if (at == f.codes.end()) return std::nullopt;
            const auto n = at - f.codes.begin();
            if (f.kind == 'c') out.push_back("c:" + std::to_string(n));
            else
                for (std::ptrdiff_t i = 0; i < std::ssize(f.codes); ++i) out.push_back(i == n ? "b:1" : "b:0");
        }
    }
    if (k.seed) {
        const auto seed = d.number(k.seed);
        if (!seed && k.colors) return std::nullopt;
        if (seed && (!std::isfinite(*seed) || *seed < -2147483648. || *seed > 4294967295.)) return {};
        out.push_back("x:seed=" + std::to_string(static_cast<uint32_t>(static_cast<int64_t>(seed.value_or(0)))));
    }
    return out;
}

// Noyau du filtre Autre : 25 cases, l'échelle et le décalage
std::optional<std::vector<std::string>> customFields(const Descriptor& d)
{
    const auto* m = d.list("Mtrx");
    const auto scale = d.number("Scl "), offset = d.number("Ofst");
    if (!m || m->size() != 25 || !scale || !offset || d.items.size() != 3) return std::nullopt;
    std::vector<std::string> out{"-"};
    for (const Value& v : *m) {
        // Des cases décimales mais entières se lisent aussi (PhotoCraft #27929)
        if ((v.type != Value::Type::Integer && v.type != Value::Type::Double) || !(std::abs(v.number) <= 999) || v.number != std::floor(v.number)) return std::nullopt;
        out.push_back("s:" + numberText(v.number));
    }
    out.push_back("s:" + numberText(*scale));
    out.push_back("s:" + numberText(*offset));
    return out;
}

// Lit les valeurs d'une boîte, l'une après l'autre
class Cursor {
public:
    explicit Cursor(const std::vector<std::string>& v) : v_(v) {}
    std::optional<double> number(char kind)
    {
        if (at_ >= v_.size() || v_[at_].size() < 3 || v_[at_][0] != kind || v_[at_][1] != ':') return std::nullopt;
        double out = 0;
        const std::string& s = v_[at_++];
        if (std::from_chars(s.data() + 2, s.data() + s.size(), out).ec != std::errc() || !std::isfinite(out)) return std::nullopt;
        return out;
    }
    std::optional<Descriptor> point()
    {
        if (ended() || !v_[at_].starts_with("l:")) return {};
        const auto xy = json::parse(std::string_view(v_[at_++]).substr(2));
        if (!xy || !xy->isArray() || xy->items().size() != 2) return {};
        for (const auto& value : xy->items())
            if (!value.isNumber() || !(value.toNumber() >= 0 && value.toNumber() <= 1)) return {};
        Descriptor p("Pnt ");
        p.with("Hrzn", Value::dbl(xy->items()[0].toNumber())).with("Vrtc", Value::dbl(xy->items()[1].toNumber()));
        return p;
    }
    void skip() { ++at_; }
    bool ended() const { return at_ >= v_.size() || v_[at_].starts_with("x:"); }

private:
    const std::vector<std::string>& v_;
    size_t at_ = 0;
};

std::optional<Descriptor> descOf(const Known& k, const SmartFilter& f)
{
    Descriptor d(k.classId);
    Cursor c(f.values);
    c.skip(); // Aperçu
    for (const Field& x : k.fields) {
        if (x.kind == 's' || x.kind == 'n') {
            const auto v = c.number('s');
            if (!v) return std::nullopt;
            if (x.kind == 's') c.skip();
            const std::string_view type = x.type;
            d.with(x.key, type == "int" ? Value::integer(static_cast<int32_t>(std::lround(std::clamp(*v, -1e9, 1e9)))) : type == "dbl" ? Value::dbl(*v) : Value::unit(x.type, *v));
        } else if (x.kind == 't') {
            if (c.ended() && !d.get("sdwM")) continue;
            Descriptor tone("adaptCorrectTones");
            tone.name = "Parameters";
            for (const char* key : {"Amnt", "Wdth", "Rds "}) {
                const auto v = c.number('s');
                const auto slider = c.number('r');
                const bool radius = std::string_view(key) == "Rds ";
                if (!v || !slider || *v != *slider || *v < (radius ? 1 : 0) || *v > 100 || std::floor(*v) != *v) return {};
                tone.with(key, radius ? Value::integer(static_cast<int>(*v)) : Value::unit("#Prc", *v));
            }
            d.with(x.key, Value::obj(std::move(tone)));
        } else if (x.kind == 'a') {
            const auto mode = d.enumValue("blur");
            if (c.ended() && mode != "MtnB") continue;
            const auto angle = c.number('s');
            if (!angle || *angle < -180 || *angle > 180 || std::floor(*angle) != *angle) return {};
            if (mode != "GsnB") d.with(x.key, Value::integer(static_cast<int>(*angle)));
        } else if (x.kind == 'p') {
            if (c.ended()) continue;
            auto p = c.point();
            if (!p) return {};
            d.with(x.key, Value::obj(std::move(*p)));
        } else if (x.kind == 'b') {
            const auto v = c.number('b');
            if (!v) return std::nullopt;
            d.with(x.key, Value::boolean(*v != 0));
        } else {
            size_t n = x.codes.size();
            if (x.kind == 'c') {
                const auto v = c.number('c');
                if (!v || *v < 0) return std::nullopt;
                n = static_cast<size_t>(*v);
            } else {
                for (size_t i = 0; i < x.codes.size(); ++i) {
                    const auto v = c.number('b');
                    if (!v) return std::nullopt;
                    if (*v != 0) n = i;
                }
            }
            if (n >= x.codes.size()) return std::nullopt;
            d.with(x.key, Value::enumeration(x.type, x.codes[n]));
        }
    }
    // Maximum et Minimum « Arrondi » : rien ne le dit dans un PSD
    if (std::string_view(k.classId) == "Mxm " || std::string_view(k.classId) == "Mnm ")
        if (!c.ended())
            if (const auto round = c.number('c'); round && *round != 0) return std::nullopt;
    if (k.seed) {
        uint32_t seed = 0;
        if (const auto s = extra(f, "x:seed=")) std::from_chars(s->data(), s->data() + s->size(), seed);
        d.with(k.seed, Value::integer(static_cast<int32_t>(seed)));
    }
    if (std::string_view(k.classId) == "smartSharpen") d.with("useLegacy", Value::boolean(false));
    return d;
}

std::optional<Descriptor> customDesc(const SmartFilter& f)
{
    Cursor c(f.values);
    c.skip();
    std::vector<Value> m;
    for (int i = 0; i < 25; ++i) {
        const auto v = c.number('s');
        if (!v) return std::nullopt;
        m.push_back(Value::integer(static_cast<int32_t>(*v)));
    }
    const auto scale = c.number('s'), offset = c.number('s');
    if (!scale || !offset) return std::nullopt;
    Descriptor d("Cstm");
    d.with("Scl ", Value::integer(static_cast<int32_t>(*scale))).with("Ofst", Value::integer(static_cast<int32_t>(*offset))).with("Mtrx", Value::listOf(std::move(m)));
    return d;
}

// ---------- Réglages d'Image › Réglages (PhotoCraft : smart_map, hue_sat_filter_map) ----------
//
// Fltr = Lvls { Adjs = [ LvlA { Chnl, Inpt = [noir, blanc] long, Gmm  doub, Otpt = [noir, blanc] long } … ] }
// Fltr = Crvs { Adjs = [ CrvA { Chnl, Crv  = [ Pnt  { Hrzn, Vrtc } … ] } ou CrvA { Chnl, Mpng = 256 long } … ] }
// Fltr = HStr { presetKind, Clrz bool, Adjs = [ Hst2 { H   , Strt, Lght } (global),
//                                             Hst2 { LclR 1..6, BgnR, BgnS, EndS, EndR, H   , Strt, Lght } … ] }
// Chnl : référence énumérée à la couche (Cmps composite, Rd  , Grn , Bl  ; Cyn , Mgnt, Yllw, Blck ; Lght, A   , B   ).

constexpr const char* kLevels = "image.adjustments.levels";
constexpr const char* kCurves = "image.adjustments.curves";
constexpr const char* kHueSat = "image.adjustments.hueSaturation";
constexpr const char* kShadows = "image.adjustments.shadowsHighlights";
constexpr int kShadowsId = 781;
constexpr std::array<const char*, 5> kChannels = {"Cmps", "Rd  ", "Grn ", "Bl  ", ""};
constexpr std::array<const char*, 5> kInkChannels = {"Cmps", "Cyn ", "Mgnt", "Yllw", "Blck"};
constexpr std::array<const char*, 5> kLabChannels = {"Cmps", "Lght", "A   ", "B   ", ""};

const std::array<const char*, 5>& toneChannels(Adjustment::ToneSpace space)
{
    return space == Adjustment::ToneSpace::Cmyk ? kInkChannels : space == Adjustment::ToneSpace::Lab ? kLabChannels : kChannels;
}
constexpr std::array<const char*, 4> kBounds = {"BgnR", "BgnS", "EndS", "EndR"};
constexpr std::array<const char*, 3> kHueKeys = {"H   ", "Strt", "Lght"};
constexpr size_t kMaxCurvePoints = 16; // ce que la commande Courbes accepte (PhotoCraft MAX_CURVE_PARAM_POINTS)

std::string readId(Reader& r)
{
    const uint32_t n = r.u32();
    const View v = r.bytes(n ? n : 4);
    return std::string(v.begin(), v.end());
}

// La couche d'une entrée : 0 composite, 1 à 4 celles de l'espace, que la première couche nommée fixe ; rien pour une autre
std::optional<size_t> channelOf(const Descriptor& a, std::optional<Adjustment::ToneSpace>& space)
{
    const Value* v = a.get("Chnl");
    if (!v || v->type != Value::Type::Reference) return std::nullopt;
    try {
        Reader r(v->raw);
        if (r.u32() < 1 || r.tag() != "Enmr") return std::nullopt;
        readUnicode(r);
        readId(r);
        readId(r);
        const std::string code = readId(r);
        if (code == kChannels[0]) return 0;
        using Space = Adjustment::ToneSpace;
        for (const Space s : {Space::Rgb, Space::Cmyk, Space::Lab})
            for (size_t i = 1; i < kChannels.size(); ++i)
                if (code == toneChannels(s)[i] && (!space || *space == s)) {
                    space = s;
                    return i;
                }
    } catch (const PsdError&) {
    }
    return std::nullopt;
}

Value channelRef(size_t i, Adjustment::ToneSpace space)
{
    Writer w;
    w.u32(1);
    w.tag("Enmr");
    writeUnicode(w, "", true);
    for (const char* id : {"Chnl", "Chnl", toneChannels(space)[i]}) {
        w.u32(0);
        w.tag(id);
    }
    Value v;
    v.type = Value::Type::Reference;
    v.raw = std::move(w.out);
    return v;
}

std::optional<double> numberOf(const Value* v)
{
    if (!v || (v->type != Value::Type::Double && v->type != Value::Type::Unit && v->type != Value::Type::Integer) || !std::isfinite(v->number)) return std::nullopt;
    return v->number;
}

// Un nombre entier dans lo..hi
std::optional<double> wholeIn(const Value* v, double lo, double hi)
{
    const auto n = numberOf(v);
    if (!n || *n != std::trunc(*n) || *n < lo || *n > hi) return std::nullopt;
    return n;
}

const Descriptor* entryOf(const Value& v)
{
    return v.type == Value::Type::Object || v.type == Value::Type::GlobalObject ? v.desc() : nullptr;
}

// Niveaux : chaque entrée part de sa couche telle qu'elle est, puis les limites de la commande de PhotoCraft
std::optional<Adjustment> levelsOf(const Descriptor& d)
{
    const auto* adjs = d.list("Adjs");
    if (!adjs) return std::nullopt;
    Adjustment a;
    a.kind = Adjustment::Kind::Levels;
    std::optional<Adjustment::ToneSpace> space;
    for (const Value& v : *adjs) {
        const Descriptor* e = entryOf(v);
        const auto ch = e ? channelOf(*e, space) : std::nullopt;
        if (!ch) return std::nullopt;
        LevelsChannel& c = *ch == 4 ? a.levelsBlack : *ch ? a.levelsChannels[*ch - 1] : a.levelsMaster;
        double inBlack = c.inBlack * 255.0, inWhite = c.inWhite * 255.0, gamma = c.gamma, outBlack = c.outBlack * 255.0, outWhite = c.outWhite * 255.0;
        // Une paire qui n'est pas de deux entiers est ignorée, comme chez PhotoCraft
        const auto pair = [e](const char* key, double& lo, double& hi) {
            const auto* l = e->list(key);
            if (!l || l->size() != 2 || (*l)[0].type != Value::Type::Integer || (*l)[1].type != Value::Type::Integer) return;
            lo = (*l)[0].number;
            hi = (*l)[1].number;
        };
        const bool equal = c.inBlack == c.inWhite;
        pair("Inpt", inBlack, inWhite);
        if (const auto g = numberOf(e->get("Gmm "))) gamma = *g;
        pair("Otpt", outBlack, outWhite);
        // Noir d'entrée au niveau du blanc ou au-delà : un seuil au point blanc (PhotoCraft #25750)
        if (inBlack >= inWhite && (equal || e->list("Inpt"))) {
            inBlack = inWhite = std::clamp(inWhite, -255.0, 510.0);
        } else {
            inBlack = std::clamp(inBlack, 0.0, 253.0);
            inWhite = std::max(std::clamp(inWhite, 2.0, 255.0), inBlack + 2);
        }
        c.inBlack = static_cast<float>(inBlack) / 255.f;
        c.inWhite = static_cast<float>(inWhite) / 255.f;
        c.gamma = static_cast<float>(std::clamp(gamma, 0.01, 9.99));
        c.outBlack = static_cast<float>(std::clamp(outBlack, 0.0, 255.0)) / 255.f;
        c.outWhite = static_cast<float>(std::clamp(outWhite, 0.0, 255.0)) / 255.f;
    }
    a.toneSpace = space.value_or(Adjustment::ToneSpace::Rgb);
    return a;
}

bool straight(const CurvePoints& c)
{
    return std::all_of(c.begin(), c.end(), [](const auto& p) { return p.first == p.second; });
}

// Courbes : des points (2 à 16, dans 0..255, tronqués aux niveaux entiers, un seul par entrée : le dernier donné,
// règles de la commande de PhotoCraft) ou une table de 256 niveaux dessinée au crayon ; une courbe à points avec
// une table passe elle aussi au crayon
std::optional<Adjustment> curvesOf(const Descriptor& d)
{
    const auto* adjs = d.list("Adjs");
    if (!adjs) return std::nullopt;
    std::array<CurvePoints, 5> curves;
    std::array<bool, 5> map{};
    std::optional<Adjustment::ToneSpace> space;
    bool pencil = false;
    for (const Value& v : *adjs) {
        const Descriptor* e = entryOf(v);
        const auto ch = e ? channelOf(*e, space) : std::nullopt;
        if (!ch) return std::nullopt;
        CurvePoints c;
        if (const auto* m = e->list("Mpng")) {
            if (m->size() != 256) return std::nullopt;
            for (size_t k = 0; k < 256; ++k) {
                if ((*m)[k].type != Value::Type::Integer) return std::nullopt;
                c.emplace_back(static_cast<float>(k) / 255.f, static_cast<float>(std::clamp((*m)[k].number, 0.0, 255.0)) / 255.f);
            }
            pencil = map[*ch] = true;
            curves[*ch] = std::move(c);
            continue;
        }
        const auto* pts = e->list("Crv ");
        if (!pts || pts->size() < 2 || pts->size() > kMaxCurvePoints) return std::nullopt;
        std::vector<std::pair<double, double>> given;
        for (const Value& p : *pts) {
            const Descriptor* q = entryOf(p);
            const auto x = q ? numberOf(q->get("Hrzn")) : std::nullopt, y = q ? numberOf(q->get("Vrtc")) : std::nullopt;
            const auto level = [](double t) { return t >= -1e-6 && t <= 255 + 1e-6; };
            if (!x || !y || !level(*x) || !level(*y)) return std::nullopt;
            given.emplace_back(std::trunc(std::clamp(*x, 0.0, 255.0)), std::trunc(std::clamp(*y, 0.0, 255.0)));
        }
        std::stable_sort(given.begin(), given.end(), [](const auto& l, const auto& r) { return l.first < r.first; });
        for (const auto& [x, y] : given) {
            const float in = static_cast<float>(x) / 255.f, out = static_cast<float>(y) / 255.f;
            if (!c.empty() && c.back().first == in) c.back().second = out;
            else c.emplace_back(in, out);
        }
        if (c.size() < 2) return std::nullopt;
        map[*ch] = false;
        curves[*ch] = std::move(c);
    }
    Adjustment a;
    a.kind = Adjustment::Kind::Curves;
    a.curvePencil = pencil;
    a.toneSpace = space.value_or(Adjustment::ToneSpace::Rgb);
    for (size_t i = 0; i < 5; ++i) {
        CurvePoints& c = curves[i];
        if (pencil && !map[i] && !c.empty()) c = curveToMap(c);
        // La diagonale s'écrit « vide » chez nous
        if (straight(c) && (pencil || (!c.empty() && c.front().first == 0 && c.back().first == 1))) c.clear();
    }
    a.curveMaster = std::move(curves[0]);
    for (size_t i = 0; i < 3; ++i) a.curveChannels[i] = std::move(curves[i + 1]);
    a.curveBlack = std::move(curves[4]);
    return a;
}

// Teinte/Saturation : la disposition relevée dans Photoshop, sinon rien (clé inconnue, plage répétée ou inconnue,
// valeur que la boîte ne peut pas tenir)
std::optional<Adjustment> hueSatOf(const Descriptor& d)
{
    for (const auto& [key, v] : d.items)
        if (key != "presetKind" && key != "Clrz" && key != "Adjs") return std::nullopt;
    bool colorize = false;
    if (const Value* c = d.get("Clrz")) {
        if (c->type != Value::Type::Boolean) return std::nullopt;
        colorize = c->number != 0;
    }
    const auto* adjs = d.list("Adjs");
    if (!adjs || adjs->size() > 7) return std::nullopt;
    Adjustment a;
    a.kind = Adjustment::Kind::HueSaturation;
    a.colorize = colorize;
    // Sans entrée globale : les valeurs par défaut de la commande (Redéfinir : saturation de 25)
    a.saturation = colorize ? 25.f : 0.f;
    bool master = false;
    std::array<bool, 6> seen{};
    for (const Value& v : *adjs) {
        const Descriptor* e = entryOf(v);
        if (!e) return std::nullopt;
        for (const auto& [key, x] : e->items)
            if (key != "LclR" && std::find(kBounds.begin(), kBounds.end(), key) == kBounds.end() && std::find(kHueKeys.begin(), kHueKeys.end(), key) == kHueKeys.end())
                return std::nullopt;
        if (!e->get("LclR")) {
            if (std::exchange(master, true)) return std::nullopt;
            const auto h = colorize ? wholeIn(e->get("H   "), 0, 360) : wholeIn(e->get("H   "), -180, 180);
            const auto s = colorize ? wholeIn(e->get("Strt"), 0, 100) : wholeIn(e->get("Strt"), -100, 100);
            const auto l = wholeIn(e->get("Lght"), -100, 100);
            if (!h || !s || !l) return std::nullopt;
            a.hue = static_cast<float>(*h);
            a.saturation = static_cast<float>(*s);
            a.lightness = static_cast<float>(*l);
            continue;
        }
        const auto range = wholeIn(e->get("LclR"), 1, 6);
        if (!range) return std::nullopt;
        const auto i = static_cast<size_t>(*range) - 1;
        if (std::exchange(seen[i], true)) return std::nullopt;
        const auto h = wholeIn(e->get("H   "), -180, 180), s = wholeIn(e->get("Strt"), -100, 100), l = wholeIn(e->get("Lght"), -100, 100);
        if (!h || !s || !l) return std::nullopt;
        std::array<float, 4> b{};
        for (size_t k = 0; k < 4; ++k) {
            const auto x = wholeIn(e->get(kBounds[k]), -720, 720);
            if (!x) return std::nullopt;
            b[k] = static_cast<float>(*x);
        }
        a.ranges[i] = {static_cast<float>(*h), static_cast<float>(*s), static_cast<float>(*l), canonicalHueBounds(b)};
    }
    return a;
}

// Le réglage d'un Fltr de Niveaux, Courbes ou Teinte/Saturation, et sa commande
std::optional<std::pair<const char*, Adjustment>> adjustmentOf(const Descriptor& d)
{
    std::optional<Adjustment> a;
    const char* command = nullptr;
    if (d.classId == "Lvls") a = levelsOf(d), command = kLevels;
    else if (d.classId == "Crvs") a = curvesOf(d), command = kCurves;
    else if (d.classId == "HStr") a = hueSatOf(d), command = kHueSat;
    if (!a) return std::nullopt;
    return std::pair{command, std::move(*a)};
}

int level(float v) { return static_cast<int>(std::lround(std::clamp(v, 0.f, 1.f) * 255)); }

Descriptor levelsDesc(const Adjustment& a)
{
    std::vector<Value> adjs;
    for (size_t i = 0; i < (a.toneSpace == Adjustment::ToneSpace::Cmyk ? 5 : 4); ++i) {
        const LevelsChannel& c = i == 4 ? a.levelsBlack : i ? a.levelsChannels[i - 1] : a.levelsMaster;
        // Le composite toujours, les couches réglées seulement
        if (i && c.isIdentity()) continue;
        Descriptor e("LvlA");
        e.with("Chnl", channelRef(i, a.toneSpace))
            .with("Inpt", Value::listOf({Value::integer(level(c.inBlack)), Value::integer(level(c.inWhite))}))
            .with("Gmm ", Value::dbl(std::isfinite(c.gamma) ? c.gamma : 1.0));
        if (c.outBlack != 0 || c.outWhite != 1) e.with("Otpt", Value::listOf({Value::integer(level(c.outBlack)), Value::integer(level(c.outWhite))}));
        adjs.push_back(Value::obj(std::move(e)));
    }
    Descriptor d("Lvls");
    d.with("Adjs", Value::listOf(std::move(adjs)));
    return d;
}

// Points en niveaux entiers, comme Photoshop les garde ; au crayon, la table de 256 niveaux
Descriptor curvesDesc(const Adjustment& a)
{
    std::vector<Value> adjs;
    for (size_t i = 0; i < (a.toneSpace == Adjustment::ToneSpace::Cmyk ? 5 : 4); ++i) {
        const CurvePoints& c = i == 4 ? a.curveBlack : i ? a.curveChannels[i - 1] : a.curveMaster;
        if (i && c.empty()) continue;
        Descriptor e("CrvA");
        e.with("Chnl", channelRef(i, a.toneSpace));
        if (a.curvePencil) {
            const std::array<float, 256> s = curveMapSamples(c);
            std::vector<Value> m;
            for (const float v : s) m.push_back(Value::integer(level(v)));
            e.with("Mpng", Value::listOf(std::move(m)));
        } else {
            const CurvePoints pts = c.size() >= 2 ? c : CurvePoints{{0.f, 0.f}, {1.f, 1.f}};
            std::vector<Value> list;
            for (const auto& [x, y] : pts) {
                Descriptor p("Pnt ");
                p.with("Hrzn", Value::dbl(level(x))).with("Vrtc", Value::dbl(level(y)));
                list.push_back(Value::obj(std::move(p)));
            }
            e.with("Crv ", Value::listOf(std::move(list)));
        }
        adjs.push_back(Value::obj(std::move(e)));
    }
    Descriptor d("Crvs");
    d.with("Adjs", Value::listOf(std::move(adjs)));
    return d;
}

Value roundedIn(double v, double lo, double hi) { return Value::integer(static_cast<int32_t>(std::clamp(std::round(std::isfinite(v) ? v : 0), lo, hi))); }

double turn(double v) { return v - 360 * std::floor(v / 360); }

// Le jeu affiché seulement (l'autre, celui de « Redéfinir », n'a pas de place dans HStr) ; les plages neutres à leur
// étendue par défaut ne s'écrivent pas
Descriptor hueSatDesc(const Adjustment& a)
{
    std::vector<Value> adjs;
    Descriptor m("Hst2");
    if (a.colorize) m.with("H   ", roundedIn(turn(std::clamp(static_cast<double>(a.hue), 0.0, 360.0)), 0, 360)).with("Strt", roundedIn(a.saturation, 0, 100));
    else m.with("H   ", roundedIn(a.hue, -180, 180)).with("Strt", roundedIn(a.saturation, -100, 100));
    m.with("Lght", roundedIn(a.lightness, -100, 100));
    adjs.push_back(Value::obj(std::move(m)));
    for (size_t i = 0; i < a.ranges.size(); ++i) {
        const HueRange& r = a.ranges[i];
        const HueRange neutral = HueRange::neutral(static_cast<int>(i));
        std::array<float, 4> b = r.bounds;
        b = std::all_of(b.begin(), b.end(), [](float v) { return std::isfinite(v); }) ? canonicalHueBounds(b) : neutral.bounds;
        const Value h = roundedIn(r.hue, -180, 180), s = roundedIn(r.saturation, -100, 100), l = roundedIn(r.lightness, -100, 100);
        if (h.number == 0 && s.number == 0 && l.number == 0 && b == neutral.bounds) continue;
        Descriptor e("Hst2");
        e.with("LclR", Value::integer(static_cast<int32_t>(i + 1)));
        for (size_t k = 0; k < 4; ++k) e.with(kBounds[k], Value::integer(static_cast<int32_t>(turn(std::round(b[k])))));
        e.with("H   ", h).with("Strt", s).with("Lght", l);
        adjs.push_back(Value::obj(std::move(e)));
    }
    Descriptor d("HStr");
    d.name = "Hue/Saturation";
    d.with("presetKind", Value::enumeration("presetKindType", "presetKindCustom")).with("Clrz", Value::boolean(a.colorize)).with("Adjs", Value::listOf(std::move(adjs)));
    return d;
}

void readBlendOptions(const Descriptor& item, SmartFilter& f)
{
    f.visible = item.flag("enab", true);
    if (const Descriptor* o = item.obj("blendOptions")) {
        f.opacity = static_cast<uint8_t>(std::lround(std::clamp(o->number("Opct", 100), 0.0, 100.0) * 2.55));
        f.blend = blendFromId(o->enumValue("Md  ")).value_or(BlendMode::Normal);
    }
}

Value blendOptions(const SmartFilter& f)
{
    Descriptor d("blendOptions");
    d.nul = false;
    d.with("Opct", Value::unit("#Prc", f.opacity * 100.0 / 255)).with("Md  ", blendValue(f.blend, true));
    return Value::obj(std::move(d));
}

const Known kCustom{"Cstm", 0, "Custom...", "filter.other.custom"};

Descriptor itemFor(const SmartFilter& f, const char* name, std::optional<Descriptor> fltr, int id)
{
    Descriptor item("filterFX");
    item.with("Nm  ", Value::str(name)).with("blendOptions", blendOptions(f)).with("enab", Value::boolean(f.visible)).with("hasoptions", Value::boolean(fltr.has_value()));
    item.with("FrgC", colorValue(std::nullopt, 0)).with("BckC", colorValue(std::nullopt, 1));
    if (fltr) item.with("Fltr", Value::obj(std::move(*fltr)));
    item.with("filterID", Value::integer(id));
    return item;
}

// Adaptation des tons. Seuls les descripteurs complets et bornés sont recalculables.
std::optional<std::vector<std::string>> shadowFields(const Descriptor& d)
{
    using T = Value::Type;
    if (d.classId != "adaptCorrect" || d.items.size() != 6) return {};
    SmartFilter trial;
    trial.values = {"-"};
    const auto add = [&](const Descriptor& obj, const char* name, T type, int factor = 1) {
        const auto* v = obj.get(name);
        if (!v || v->type != type || (type == T::Unit && v->text != "#Prc") || !(std::abs(v->number) <= 2500)) return false;
        trial.values.push_back("s:" + numberText(v->number));
        trial.values.push_back("r:" + std::to_string(std::lround(v->number * factor)));
        return true;
    };
    for (const char* key : {"sdwM", "hglM"}) {
        const auto* tone = d.obj(key);
        if (!tone || tone->classId != "adaptCorrectTones" || tone->items.size() != 3 || !add(*tone, "Amnt", T::Unit) ||
            !add(*tone, "Wdth", T::Unit) || !add(*tone, "Rds ", T::Integer)) return {};
    }
    if (!add(d, "ClrC", T::Integer) || !add(d, "Cntr", T::Integer) || !add(d, "BlcC", T::Double, 1000) ||
        !add(d, "WhtC", T::Double, 1000) || !smartShadows(trial)) return {};
    trial.values.push_back("b:1");
    return trial.values;
}

std::optional<Descriptor> shadowItem(const SmartFilter& filter)
{
    const auto p = smartShadows(filter);
    if (!p) return {};
    if (defaultSmartShadows(filter)) return itemFor(filter, "Shado&ws/Highlights...", std::nullopt, kShadowsId);
    const auto tone = [](float amount, float width, float radius) {
        return Value::obj(Descriptor("adaptCorrectTones").with("Amnt", Value::unit("#Prc", amount))
                              .with("Wdth", Value::unit("#Prc", width)).with("Rds ", Value::integer(int(std::lround(radius)))));
    };
    Descriptor d("adaptCorrect");
    d.with("sdwM", tone(p->shadowAmount, p->shadowTone, p->shadowRadius))
        .with("hglM", tone(p->highlightAmount, p->highlightTone, p->highlightRadius))
        .with("BlcC", Value::dbl(p->blackClip)).with("WhtC", Value::dbl(p->whiteClip))
        .with("Cntr", Value::integer(int(std::lround(p->midtone)))).with("ClrC", Value::integer(int(std::lround(p->color))));
    return itemFor(filter, "Shado&ws/Highlights...", std::move(d), kShadowsId);
}

// Camera Raw, versions de processus et champs observés par PhotoCraft (camera_raw_map.rs).
// Une opération inconnue (masque local, HDR, profil...) doit rester entière et opaque.
constexpr auto kCameraRaw = "filter.cameraRaw";
constexpr auto kCameraClass = "Adobe Camera Raw Filter";
constexpr auto kCameraSource = "x:crPsd=";
constexpr int kCameraId = 2783;

bool orderedSplits(const CameraRaw& p)
{
    const auto& s = p.curveSplits;
    return s[0] < s[1] && s[1] < s[2];
}

// Le paramètre prédéfini qu'une étape d'action joint à ses réglages (« Pset », un paquet XMP) : seulement s'il redit les siens, à
// pleine force. Un autre changerait des réglages que l'étape ne dit pas
bool presetAgrees(const std::string& xmp, const Descriptor& d)
{
    static const std::map<std::string, const char*> said{{"PostCropVignetteAmount", "PCVA"},   {"PostCropVignetteMidpoint", "PCVM"}, {"PostCropVignetteFeather", "PCVF"},
                                                         {"PostCropVignetteRoundness", "PCVR"}, {"PostCropVignetteStyle", "PCVS"},   {"PostCropVignetteHighlightContrast", "PCVH"}};
    constexpr std::string_view open = "<crs:Parameters", blanks = " \t\r\n";
    const size_t start = xmp.find(open), end = start == std::string::npos ? start : xmp.find('>', start);
    if (end == std::string::npos || xmp[end - 1] != '/' || xmp.find(open, end) != std::string::npos || xmp.find("crs:Amount=\"1\"") == std::string::npos) return false;
    std::string_view rest = std::string_view(xmp).substr(start + open.size(), end - 1 - start - open.size());
    for (;;) {
        const size_t from = rest.find_first_not_of(blanks);
        if (from == std::string_view::npos) return true;
        rest.remove_prefix(from);
        const size_t equal = rest.find("=\""), close = equal == std::string_view::npos ? equal : rest.find('"', equal + 2);
        if (close == std::string_view::npos || !rest.starts_with("crs:")) return false;
        const std::string name(rest.substr(4, equal - 4)), value(rest.substr(equal + 2, close - equal - 2));
        rest.remove_prefix(close + 1);
        if (name == "Version" || name == "ProcessVersion" || (name == "OverrideLookVignette" && value == "True")) continue;
        const auto key = said.find(name);
        const auto now = key == said.end() ? std::nullopt : d.number(key->second);
        if (!now || numberText(*now) != value) return false;
    }
}

// step : l'étape d'une action, qui a en plus deux clés du vignettage et son paramètre prédéfini (PhotoCraft #6745)
std::optional<CameraRaw> cameraFields(const Descriptor& d, bool step);

std::optional<CameraRaw> cameraParams(const Descriptor& item)
{
    const Descriptor* d = item.obj("Fltr");
    const Value* id = item.get("filterID");
    if (!d || d->classId != kCameraClass || !id || id->type != Value::Type::Integer || id->number != kCameraId) return {};
    return cameraFields(*d, false);
}

std::optional<CameraRaw> cameraFields(const Descriptor& fields, bool step)
{
    using T = Value::Type;
    const auto* const d = &fields;
    const auto integer = [](const Descriptor& obj, const char* key) {
        const auto* v = obj.get(key);
        return v && v->type == T::Integer ? v->number : -1.;
    };
    if (!d->text("CrVe")) return {};
    const auto version = integer(*d, "PrVN"), process = integer(*d, "PrVe");
    if (!((version == 5 && process == 184549376) || (version == 6 && process == 251920384))) return {};
    static const std::map<std::string, int> neutral{{"LNRC", 0},   {"CNRS", 50}, {"MDis", 0}, {"VigA", 0}, {"VigM", 50},
                                                    {"crfs", 100}, {"TMMs", 0},  {"PGTM", 0}, {"RGBt", 0}};
    CameraRaw p;
    auto sliders = crFields(p);
    auto curves = crCurves(p);
    for (const auto& [key, v] : d->items) {
        if (key.empty() || d->get(key) != &v) return {};
        if (key == "CrVe" || key == "PrVN" || key == "PrVe") continue;
        if (key == "imagineCameraRaw") {
            // Les primaires et le style de vignettage ne disposent pas de clés Adobe vérifiées.
            if (v.type != T::Text) return {};
            auto extension = crDecode(v.text);
            if (!extension) return {};
            p.vignetteStyle = extension->vignetteStyle;
            for (const auto& field : crFields(*extension)) {
                if (!field.key.empty()) continue;
                if (!(*field.value >= field.min && *field.value <= field.max)) return {};
                const auto at = std::ranges::find(sliders, field.name, &CrField::name);
                *at->value = *field.value;
            }
        } else if (key == "WBal") {
            if (v.type != T::Enum || v.text != "WBal" || v.id != "Cst ") return {};
        } else if (auto match = neutral.find(key); match != neutral.end()) {
            if (v.type != T::Integer || v.number != match->second) return {};
        } else if (step && key == "PCVH") {
            if (v.type != T::Integer || !(v.number >= 0 && v.number <= 100)) return {};
            p.vignetteHighlights = static_cast<float>(v.number);
        } else if (step && key == "PCVS") {
            if (v.type != T::Integer || !(v.number >= 1 && v.number <= 3)) return {};
            p.vignetteStyle = std::array{CrVignetteStyle::HighlightPriority, CrVignetteStyle::ColorPriority, CrVignetteStyle::PaintOverlay}[static_cast<size_t>(v.number) - 1];
        } else if (step && key == "Pset") {
            if (v.type != T::Text || !presetAgrees(v.text, *d)) return {};
        } else if (auto field = std::ranges::find(sliders, key, &CrField::key); field != sliders.end()) {
            if (v.type != (field->decimal ? T::Double : T::Integer) || !(v.number >= field->min && v.number <= field->max)) return {};
            *field->value = static_cast<float>(v.number);
        } else if (auto curve = std::ranges::find(curves, key, &CrCurve::key); curve != curves.end()) {
            if (v.type != T::List || v.list.size() < 4 || v.list.size() > 32 || v.list.size() % 2) return {};
            for (size_t i = 0; i < v.list.size(); i += 2) {
                if (v.list[i].type != T::Integer || v.list[i + 1].type != T::Integer) return {};
                curve->points->push_back({float(v.list[i].number), float(v.list[i + 1].number)});
            }
            if (!crValidateCurve(*curve->points).empty()) return {};
            if (*curve->points == CrPoints{{0, 0}, {255, 255}}) curve->points->clear();
        } else
            return {};
    }
    if (!orderedSplits(p)) return {};
    return p;
}

std::optional<Descriptor> cameraItem(const SmartFilter& f)
{
    const auto text = extra(f, "l:");
    auto p = text ? crDecode(*text) : std::nullopt;
    if (!p || !orderedSplits(*p)) return {};
    CameraRaw original;
    Descriptor d(kCameraClass), item;
    if (auto source = extra(f, kCameraSource)) {
        if (source->size() > 2 * 1024 * 1024) return {};
        auto bytes = unhex(*source);
        if (!bytes) return {};
        try {
            Reader r(*bytes);
            item = readDescriptor(r);
            const auto prior = cameraParams(item);
            if (!prior || r.remaining() || item.classId != "filterFX") return {};
            original = *prior;
            d = *item.obj("Fltr");
            SmartFilter before;
            readBlendOptions(item, before);
            if (f.visible != before.visible) item.set("enab", Value::boolean(f.visible));
            if (f.blend != before.blend || f.opacity != before.opacity) item.set("blendOptions", blendOptions(f));
        } catch (const PsdError&) {
            return {};
        }
    } else {
        d.with("CrVe", Value::str("18.4")).with("PrVN", Value::integer(6)).with("PrVe", Value::integer(251920384));
        item = itemFor(f, "Camera Raw Filter", d, kCameraId);
    }
    CameraRaw extension;
    extension.vignetteStyle = p->vignetteStyle;
    const auto fields = crFields(*p), base = crFields(original), extraFields = crFields(extension);
    for (size_t i = 0; i < fields.size(); ++i) {
        const auto& field = fields[i];
        const float v = *field.value;
        if (!(v >= field.min && v <= field.max)) return {};
        if (field.key.empty()) {
            *extraFields[i].value = v;
            continue;
        }
        if (v == *base[i].value) continue;
        d.set(field.key, field.decimal ? Value::dbl(v) : Value::integer(int32_t(std::lround(v))));
        if (field.key == "Temp" || field.key == "Tint") d.set("WBal", Value::enumeration("WBal", "Cst "));
    }
    const auto additional = crEncode(extension);
    if (additional.empty()) d.erase("imagineCameraRaw");
    else d.set("imagineCameraRaw", Value::str(additional));
    const auto curves = crCurves(*p), old = crCurves(original);
    for (size_t i = 0; i < curves.size(); ++i) {
        auto points = *curves[i].points;
        if (points == *old[i].points) continue;
        if (points.empty()) points = {{0, 0}, {255, 255}};
        std::vector<Value> values;
        for (auto& pt : points)
            for (auto& x : pt) {
                x = std::round(x);
                values.push_back(Value::integer(int32_t(x)));
            }
        if (!crValidateCurve(points).empty()) return {};
        d.set(curves[i].key, Value::listOf(std::move(values)));
    }
    item.set("Fltr", Value::obj(std::move(d)));
    if (!cameraParams(item)) return {};
    return item;
}

// GEfc contient un effet seul ou une liste GEfs dans l’ordre du calcul. On ne décompose
// une pile que si chaque effet peut être reconstruit (PhotoCraft, smart_map/import.rs).
constexpr const char* kGallery = "filter.filterGallery";
// Les champs suivent les paramètres de gallery::filters. Les mêmes noms (notamment
// « texture » et « light ») ont des types différents selon l'effet.
struct GallerySpec {
    const char* name;
    const char* code;
    std::vector<std::string_view> fields;
};

const GallerySpec kGallerySpecs[] = {
    {"coloredPencil", "ClrP", {"Pncl", "StrP", "PprB"}},
    {"cutout", "Ct  ", {"NmbL", "EdgS", "EdgF"}},
    {"dryBrush", "DryB", {"BrsS", "BrsD", "Txtr"}},
    {"filmGrain", "FlmG", {"Grn ", "HghA", "Intn"}},
    {"fresco", "Frsc", {"BrsS", "BrsD", "Txtr"}},
    {"neonGlow", "NGlw", {"Sz  ", "Brgh"}},
    {"paintDaubs", "PntD", {"Sz  ", "Shrp", "BrsT"}},
    {"paletteKnife", "PltK", {"StrS", "StDt", "Sftn"}},
    {"plasticWrap", "PlsW", {"HghS", "Dtl ", "Smth"}},
    {"posterEdges", "PstE", {"EdgT", "EdgI", "Pstr"}},
    {"roughPastels", "RghP", {"StrL", "StDt", "TxtT", "Scln", "Rlf ", "LghD", "InvT"}},
    {"smudgeStick", "SmdS", {"StrL", "HghA", "Intn"}},
    {"sponge", "Spng", {"BrsS", "Dfnt", "Smth"}},
    {"underpainting", "Undr", {"BrsS", "TxtC", "TxtT", "Scln", "Rlf ", "LghD", "InvT"}},
    {"watercolor", "Wtrc", {"BrsD", "ShdI", "Txtr"}},
    {"accentedEdges", "AccE", {"EdgW", "EdgB", "Smth"}},
    {"angledStrokes", "AngS", {"DrcB", "StrL", "Shrp"}},
    {"crosshatch", "Crsh", {"StrL", "Shrp", "Strg"}},
    {"darkStrokes", "DrkS", {"Blnc", "BlcI", "WhtI"}},
    {"inkOutlines", "InkO", {"StrL", "DrkI", "LghI"}},
    {"spatter", "Spt ", {"SprR", "Smth"}},
    {"sprayedStrokes", "SprS", {"StrL", "SprR", "SDir"}},
    {"sumiE", "Smie", {"StrW", "StrP", "Cntr"}},
    {"diffuseGlow", "DfsG", {"Grns", "GlwA", "ClrA"}},
    {"glass", "Gls ", {"Dstr", "Smth", "TxtT", "Scln", "InvT"}},
    {"oceanRipple", "OcnR", {"RplS", "RplM"}},
    {"basRelief", "BsRl", {"Dtl ", "Smth", "LghD"}},
    {"chalkCharcoal", "ChlC", {"ChrA", "ChlA", "StrP"}},
    {"charcoal", "Chrc", {"ChAm", "Dtl ", "LgDr"}},
    {"chrome", "Chrm", {"Dtl ", "Smth"}},
    {"conteCrayon", "CntC", {"FrgL", "BckL", "TxtT", "Scln", "Rlf ", "LghD", "InvT"}},
    {"graphicPen", "GraP", {"StrL", "LgDr", "SDir"}},
    {"halftonePattern", "HlfS", {"HlSz", "Cntr", "ScrT"}},
    {"notePaper", "NtPr", {"ImgB", "Grns", "Rlf "}},
    {"photocopy", "Phtc", {"Dtl ", "Drkn"}},
    {"plaster", "Plst", {"ImgB", "Smth", "LghP"}},
    {"reticulation", "Rtcl", {"Dnst", "BlcL", "WhtL"}},
    {"stamp", "Stmp", {"LgDr", "Smth"}},
    {"tornEdges", "TrnE", {"ImgB", "Smth", "Cntr"}},
    {"waterPaper", "WtrP", {"FbrL", "Brgh", "Cntr"}},
    {"glowingEdges", "GlwE", {"EdgW", "EdgB", "Smth"}},
    {"craquelure", "Crql", {"CrcS", "CrcD", "CrcB"}},
    {"grain", "Grn ", {"Intn", "Cntr", "Grnt"}},
    {"mosaicTiles", "MscT", {"TlSz", "GrtW", "LghG"}},
    {"patchwork", "Ptch", {"SqrS", "Rlf "}},
    {"stainedGlass", "StnG", {"ClSz", "BrdT", "LghI"}},
    {"texturizer", "Txtz", {"TxtT", "Scln", "Rlf ", "LghD", "InvT"}},
};

// Les noms longs renvoyés par Photoshop 28.1 sont parfois ceux d'une autre
// commande (ClrP, ScrD…). Ne les interpréter que dans leur champ de la
// Galerie. Les noms identiques aux clés d'Imagine sont déjà lus directement.
std::string_view galleryAlias(std::string_view code)
{
    static constexpr std::pair<std::string_view, std::string_view> aliases[] = {
        {"BckC", "backgroundColor"}, {"BckL", "backgroundLayer"}, {"Bl  ", "blue"}, {"BlcL", "blackLevel"},
        {"BrDR", "brushDarkRough"}, {"BrSm", "brushSimple"}, {"BrSp", "brushSparkle"}, {"BrbW", "brushWideBlurry"},
        {"Brgh", "brightness"}, {"BrsL", "brushLightRough"}, {"BrsT", "brushType"}, {"BrsW", "brushWideSharp"},
        {"ChAm", "charcoalAmount"}, {"Drkn", "darken"},
        {"Clr ", "color"}, {"ClrP", "colorPalette"}, {"CntC", "centerCropMarks"}, {"Cntr", "center"},
        {"Dstr", "distort"}, {"Fltr", "filter"}, {"FrgC", "foregroundColor"}, {"GrCn", "grainContrasty"},
        {"GrSf", "grainSoft"}, {"GrSp", "grainSpeckle"}, {"GrSr", "grainSprinkles"}, {"GrSt", "grainStippled"},
        {"Grn ", "grain"}, {"GrnC", "grainClumped"}, {"GrnE", "grainEnlarged"}, {"GrnH", "grainHorizontal"},
        {"GrnR", "grainRegular"}, {"GrnV", "grainVertical"}, {"Grnt", "grainType"}, {"HlSz", "halftoneSize"},
        {"HlfS", "halftoneScreen"}, {"Intn", "intensity"}, {"InvT", "invertTexture"},
        {"LDBL", "lightDirBottomLeft"}, {"LDBR", "lightDirBottomRight"}, {"LDBt", "lightDirBottom"},
        {"LDLf", "lightDirLeft"}, {"LDRg", "lightDirRight"}, {"LDTL", "lightDirTopLeft"},
        {"LDTR", "lightDirTopRight"}, {"LDTp", "lightDirTop"}, {"LPBL", "lightPosBottomLeft"},
        {"LPBr", "lightPosBottomRight"}, {"LPBt", "lightPosBottom"}, {"LPLf", "lightPosLeft"},
        {"LPRg", "lightPosRight"}, {"LPTL", "lightPosTopLeft"}, {"LPTR", "lightPosTopRight"},
        {"LPTp", "lightPosTop"}, {"LgDr", "lightDark"}, {"LghD", "lightDirection"}, {"LghP", "lightPosition"},
        {"MscT", "mosaicPlugin"}, {"NmbL", "numberOfLayers"}, {"Pncl", "pencilEraser"}, {"RGBC", "RGBColor"},
        {"Rd  ", "red"}, {"SDHz", "strokeDirHorizontal"}, {"SDLD", "strokeDirLeftDiag"},
        {"SDRD", "strokeDirRightDiag"}, {"SDVt", "strokeDirVertical"}, {"SDir", "strokeDirection"},
        {"ScrC", "screenCircle"}, {"ScrD", "scratchDisks"}, {"ScrL", "screenLine"}, {"ScrT", "screenType"},
        {"ShdI", "shadingIntensity"}, {"Shrp", "sharpen"}, {"Smie", "sumie"}, {"SprS", "separationSetup"},
        {"StrD", "strokeDirectionType"}, {"Strg", "strengthPlugin"}, {"Sz  ", "size"}, {"TxBl", "texTypeBlocks"},
        {"TxBr", "texTypeBrick"}, {"TxBu", "texTypeBurlap"}, {"TxCa", "texTypeCanvas"}, {"TxFr", "texTypeFrosted"},
        {"TxSt", "texTypeSandstone"}, {"TxTL", "texTypeTinyLens"}, {"TxtC", "textClickPoint"},
        {"TxtT", "textureType"}, {"WhtL", "whiteLevel"},
    };
    for (const auto& [key, name] : aliases)
        if (key == code) return name;
    return {};
}

bool galleryId(std::string_view id, std::string_view code)
{
    return id == code || (!id.empty() && id == galleryAlias(code));
}

const Value* galleryValue(const Descriptor& d, std::string_view code)
{
    if (const auto* v = d.get(code)) return v;
    const auto alias = galleryAlias(code);
    return alias.empty() ? nullptr : d.get(alias);
}

std::optional<Rgb> galleryColor(const Descriptor& d)
{
    if (!galleryId(d.classId, "RGBC") || d.get("redFloat")) return colorFromDesc(d, nullptr);
    Rgb rgb{};
    size_t i = 0;
    for (const auto code : {"Rd  ", "Grn ", "Bl  "}) {
        const auto* v = galleryValue(d, code);
        if (!v || !v->isNumber() || (d.get(code) && d.get(galleryAlias(code)))) return {};
        const float value = static_cast<float>(v->number / 255);
        if (!std::isfinite(value)) return {};
        rgb[i++] = value;
    }
    return rgb;
}

struct GalleryChoices {
    const char* type;
    std::vector<std::string_view> codes;
};

GalleryChoices galleryChoices(std::string_view code, const gallery::Param& p)
{
    if (code == "ScrT") return {"ScrT", {"ScrD", "ScrC", "ScrL"}};
    if (code == "BrsT") return {"BrsT", {"BrSm", "BrsL", "BrDR", "BrsW", "BrbW", "BrSp"}};
    if (code == "Grnt") return {"Grnt", {"GrnR", "GrSf", "GrSr", "GrnC", "GrCn", "GrnE", "GrSt", "GrnH", "GrnV", "GrSp"}};
    if (code == "SDir") return {"StrD", {"SDRD", "SDHz", "SDLD", "SDVt"}};
    if (code == "TxtT") {
        if (p.choices.front() == "frosted") return {"TxtT", {"TxFr", "TxBl", "TxCa", "TxTL"}};
        return {"TxtT", {"TxCa", "TxBr", "TxBu", "TxSt"}};
    }
    const bool pos = code == "LghP";
    GalleryChoices c = pos ? GalleryChoices{"LghP", {"LPTp", "LPTR", "LPRg", "LPBr", "LPBt", "LPBL", "LPLf", "LPTL"}}
                           : GalleryChoices{"LghD", {"LDTp", "LDTR", "LDRg", "LDBR", "LDBt", "LDBL", "LDLf", "LDTL"}};
    if (p.choices.front() == "bottom") std::rotate(c.codes.begin(), c.codes.begin() + 4, c.codes.end());
    return c;
}

// Photoshop Windows écrit TxtT comme un chemin Pth de type txtu.
// Les deux longueurs et les unités UTF-16 y sont en petit-boutiste.
// Aucun répertoire du document ne doit parvenir au sélecteur de fichiers.
std::string textureName(const Bytes& data)
{
    if (data.size() < 16 || data.size() % 2 || data.size() > 12 + 2 * 32768 ||
        !std::equal(data.begin(), data.begin() + 4, "txtu")) return {};
    const auto length = [&](size_t i) {
        return uint32_t(data[i]) | (uint32_t(data[i + 1]) << 8) | (uint32_t(data[i + 2]) << 16) | (uint32_t(data[i + 3]) << 24);
    };
    if (length(4) != data.size() || length(8) != (data.size() - 12) / 2 || data.back() || data[data.size() - 2]) return {};
    std::vector<uint16_t> name;
    for (size_t i = 12; i + 2 < data.size(); i += 2) {
        const auto ch = static_cast<uint16_t>(data[i] | data[i + 1] << 8);
        if (ch < 32) return {};
        if (ch == '/' || ch == '\\' || ch == ':') name.clear();
        else name.push_back(ch);
    }
    const auto text = fromUtf16(name);
    if (text == "." || text == ".." || toUtf16(text) != name) return {};
    return text;
}

std::optional<gallery::Effect> galleryEffect(const Descriptor& d, std::string* linked)
{
    const auto* filter = d.get("GEfk");
    const auto* visible = d.get("GELv");
    if (d.classId != "GEfc" || !filter || filter->type != Value::Type::Enum || filter->text != "GEft" ||
        (visible && visible->type != Value::Type::Boolean)) return {};
    const auto* spec = std::find_if(std::begin(kGallerySpecs), std::end(kGallerySpecs), [&](const auto& s) {
        return filter->id == s.name || galleryId(filter->id, s.code);
    });
    if (spec == std::end(kGallerySpecs)) return {};
    const int index = gallery::find(spec->name);
    if (index < 0) return {};
    auto e = gallery::makeEffect(index);
    e.visible = d.flag("GELv", true);
    const auto& params = gallery::filters()[size_t(index)].params;
    if (params.size() != spec->fields.size()) return {};
    size_t read = 1 + bool(visible);
    // Chaque Néon possède sa couleur, même dans une pile qui partage
    // l'encre et le papier. Les anciens fichiers Imagine ne la précisent pas.
    if (const auto* ink = galleryValue(d, "Clr "); gallery::filters()[size_t(index)].glow && ink) {
        const auto* color = ink->desc();
        if (!color || !galleryId(color->classId, "RGBC") || color->items.size() != 3) return {};
        const auto rgb = galleryColor(*color);
        if (!rgb || !std::all_of(rgb->begin(), rgb->end(), [](float v) { return v >= 0 && v <= 1; })) return {};
        e.color = *rgb;
        ++read;
    }
    for (size_t i = 0; i < params.size(); ++i) {
        const auto& p = params[i];
        auto key = spec->fields[i];
        // Photoshop ignore LghP pour Bas-relief. Les anciens fichiers Imagine
        // utilisent pourtant cette clé de Plâtre et les valeurs LP correspondantes.
        if (key == "LghD" && e.filter == gallery::find("basRelief") && !galleryValue(d, key) && galleryValue(d, "LghP"))
            key = "LghP";
        const Value* v = galleryValue(d, key);
        // Les anciens PSD d'Imagine ont repris les clés de Pinceau à sec
        // et de Crayon Conté. Ne les accepter que pour les effets concernés.
        if (!v && key == "Sz  " && std::string_view(spec->code) == "PntD") v = d.get("BrsS");
        if (!v && std::string_view(spec->code) == "Rtcl") {
            if (key == "BlcL") v = d.get("FrgL");
            if (key == "WhtL") v = d.get("BckL");
        }
        if (!v) v = d.get(p.key);
        if (!v && std::string_view(spec->code) == "Chrm") continue;
        if (!v) return {};
        ++read;
        if (p.kind == gallery::ParamKind::Choice) {
            if (linked && key == "TxtT" && v == galleryValue(d, "TxtT") && v->type == Value::Type::Path) {
                *linked = textureName(v->raw);
                if (linked->empty() || d.get("imagineTexture")) return {};
                continue;
            }
            const auto choices = galleryChoices(key, p);
            // Plume calligraphique et Aérographe acceptent les types StrD
            // et SDir pour la même série de quatre directions.
            if (v->type != Value::Type::Enum || choices.codes.size() != p.choices.size()) return {};
            if (!galleryId(v->text, choices.type) && !(key == "SDir" && galleryId(v->text, "SDir"))) return {};
            const auto at = std::find_if(choices.codes.begin(), choices.codes.end(), [&](auto code) { return galleryId(v->id, code); });
            if (at == choices.codes.end()) return {};
            e.set(p.key, float(at - choices.codes.begin()));
        } else {
            if (v->type != (p.kind == gallery::ParamKind::Bool ? Value::Type::Boolean : Value::Type::Integer)) return {};
            e.set(p.key, float(v->number));
            if (e.get(p.key) != v->number) return {};
        }
    }
    // Extension d'Imagine. TxtT reste le dernier motif standard choisi
    // pour les lecteurs qui ignorent la tuile de niveaux de gris.
    if (const auto* surface = d.get("imagineTexture")) {
        if (surface->type != Value::Type::Raw || surface->raw.size() < 4) return {};
        Reader r(surface->raw);
        const int w = r.u16(), h = r.u16();
        if (w < 1 || h < 1 || w > gallery::Texture::maxSide || h > gallery::Texture::maxSide ||
            r.remaining() != static_cast<size_t>(w * h)) return {};
        if (!e.setTexture(w, h, Bytes(r.rest().begin(), r.rest().end()))) return {};
        ++read;
    }
    if (d.items.size() != read) return {};
    return e;
}

std::optional<std::vector<std::string>> galleryFields(const Descriptor& item, PendingGallery* pending = nullptr)
{
    const auto* filterField = galleryValue(item, "Fltr");
    if (!filterField || !filterField->desc() || filterField->desc()->classId != "GEfc") return {};
    if (item.get("Fltr") && item.get("filter")) return {};
    const auto& d = *filterField->desc();
    std::vector<gallery::Effect> stack;
    const auto append = [&](const Descriptor& effect) {
        std::string name;
        auto e = galleryEffect(effect, pending ? &name : nullptr);
        if (!e) return false;
        if (pending && !name.empty()) pending->textures.emplace_back(stack.size(), std::move(name));
        stack.push_back(std::move(*e));
        return true;
    };
    if (const auto* list = d.list("GEfs")) {
        if (d.items.size() != 1 || list->empty()) return {};
        for (const auto& v : *list)
            if (v.type != Value::Type::Object || !v.desc() || !append(*v.desc())) return {};
    } else if (!append(d)) {
        return {};
    }
    std::vector<std::string> values{"-", {}};
    for (const auto key : {"FrgC", "BckC"}) {
        const auto* field = galleryValue(item, key);
        if (!field) continue;
        if (!field->desc() || (item.get(key) && item.get(galleryAlias(key)))) return {};
        const auto rgb = galleryColor(*field->desc());
        if (!rgb) return {};
        const bool fg = std::string_view(key) == "FrgC";
        for (auto& e : stack) (fg ? e.foreground : e.background) = *rgb;
        values.push_back((fg ? "x:fg=" : "x:bg=") + rgbText(*rgb));
    }
    values[1] = "l:" + std::to_string(stack.size() - 1) + "#" + gallery::encode(stack);
    return values;
}

std::optional<Descriptor> galleryItem(const SmartFilter& f)
{
    const auto stack = gallery::recorded(f.values);
    if (stack.empty()) return {};
    const bool single = stack.size() == 1 && stack.front().visible;
    const auto galleryDesc = [] {
        Descriptor d("GEfc");
        d.name = "Filter Gallery";
        return d;
    };
    Descriptor filter = galleryDesc();
    std::vector<Value> list;
    for (const auto& e : stack) {
        const auto& def = gallery::filters()[size_t(e.filter)];
        const auto* spec = std::find_if(std::begin(kGallerySpecs), std::end(kGallerySpecs), [&](const auto& s) { return def.key == s.name; });
        if (spec == std::end(kGallerySpecs) || def.params.size() != spec->fields.size()) return {};
        const auto type = Value::enumeration("GEft", spec->code);
        Descriptor effect = galleryDesc();
        if (single) effect.with("GEfk", type);
        for (size_t i = 0; i < def.params.size(); ++i) {
            const auto& p = def.params[i];
            const std::string key(spec->fields[i]);
            const float value = e.get(p.key);
            if (value != std::round(value)) return {};
            if (p.kind == gallery::ParamKind::Choice) {
                const auto choices = galleryChoices(key, p);
                if (choices.codes.size() != p.choices.size()) return {};
                effect.with(key, Value::enumeration(choices.type, choices.codes[size_t(value)]));
            } else if (p.kind == gallery::ParamKind::Bool) {
                effect.with(key, Value::boolean(value != 0));
            } else {
                effect.with(key, Value::integer(int(value)));
            }
        }
        if (def.glow) effect.with("Clr ", Value::obj(colorToDesc(e.color)));
        if (const auto* texture = e.texture()) {
            Writer data;
            data.u16(static_cast<uint16_t>(texture->w));
            data.u16(static_cast<uint16_t>(texture->h));
            data.bytes(texture->pixels);
            effect.with("imagineTexture", Value::rawData(std::move(data.out)));
        }
        if (single) filter = std::move(effect);
        else {
            effect.with("GEfk", type).with("GELv", Value::boolean(e.visible));
            list.push_back(Value::obj(std::move(effect)));
        }
    }
    if (!single) filter.with("GEfs", Value::listOf(std::move(list)));
    Descriptor item = itemFor(f, "Filter Gallery...", std::move(filter), codeOf("GEfc"));
    item.set("FrgC", Value::obj(colorToDesc(stack.front().foreground)));
    item.set("BckC", Value::obj(colorToDesc(stack.front().background)));
    return item;
}

// Halo (PhotoCraft, smart_map/import.rs et export.rs). FlrC est une fraction de la
// largeur et de la hauteur du contenu placé. Les quatre codes sont ceux des anciens objectifs.
constexpr const char* kFlare = "filter.render.lensFlare";
constexpr std::array<std::string_view, 4> kLenses{"Zm  ", "Nkn ", "Nkn1", "PnVs"};

std::optional<std::vector<std::string>> flareFields(const Descriptor& d)
{
    const auto* brightness = d.get("Brgh");
    const auto* lens = d.get("Lns ");
    const auto* pos = d.obj("FlrC");
    if (d.items.size() != 3 || !brightness || brightness->type != Value::Type::Integer || !lens ||
        lens->type != Value::Type::Enum || lens->text != "Lns " || !pos || pos->classId != "Pnt " || pos->items.size() != 2) return {};
    const auto* x = pos->get("Hrzn");
    const auto* y = pos->get("Vrtc");
    if (!x || x->type != Value::Type::Double || !std::isfinite(x->number) ||
        !y || y->type != Value::Type::Double || !std::isfinite(y->number)) return {};
    if (std::find(kLenses.begin(), kLenses.end(), lens->id) == kLenses.end()) return {};
    const std::string light = numberText(brightness->number);
    std::vector<std::string> values{"-", "s:" + light, "r:" + light};
    for (const auto code : kLenses) values.push_back(lens->id == code ? "b:1" : "b:0");
    values.push_back("l:[" + numberText(x->number) + "," + numberText(y->number) + "]");
    return values;
}

std::optional<Descriptor> flareItem(const SmartFilter& f)
{
    Cursor c(f.values);
    c.skip(); // Aperçu
    const auto light = c.number('s');
    if (!light || *light < 10 || *light > 300) return {};
    c.skip(); // le curseur répète la luminosité
    std::string_view lens;
    for (const auto code : kLenses) {
        const auto on = c.number('b');
        if (!on || (*on != 0 && *on != 1) || (*on && !lens.empty())) return {};
        if (*on) lens = code;
    }
    if (lens.empty()) return {};
    double x = 0.5, y = 0.5; // les premiers fichiers Imagine ne gardaient pas la position
    if (!c.ended()) {
        const std::string_view field = f.values[7];
        if (!field.starts_with("l:")) return {};
        const auto point = json::parse(field.substr(2));
        if (!point || !point->isArray() || point->items().size() != 2 || !point->items()[0].isNumber() || !point->items()[1].isNumber()) return {};
        x = point->items()[0].toNumber();
        y = point->items()[1].toNumber();
    }
    Descriptor center("Pnt ");
    center.with("Hrzn", Value::dbl(x)).with("Vrtc", Value::dbl(y));
    Descriptor d("LnsF");
    d.name = "Lens Flare";
    d.with("Brgh", Value::integer(int(std::lround(*light)))).with("FlrC", Value::obj(std::move(center)));
    d.with("Lns ", Value::enumeration("Lns ", lens));
    return itemFor(f, "Lens Flare...", std::move(d), codeOf("LnsF"));
}

// DspD est en petit-boutiste dans le descripteur PSD. Les deux couches de 8 bits
// se suivent, sans pas de ligne (PhotoCraft, io/displace_map.rs et craft-psd).
std::optional<Displacement> displacementOf(const Descriptor& d, bool settingsOnly = false)
{
    const auto x = d.number("HrzS"), y = d.number("VrtS");
    const auto scale = [](std::optional<double> v) { return v && *v >= -999 && *v <= 999; };
    const auto fit = d.enumValue("DspM"), undefined = d.enumValue("UndA");
    if (!scale(x) || !scale(y) || (fit != "StrF" && fit != "Tile") || (undefined != "RptE" && undefined != "WrpA")) return {};
    if (settingsOnly) return Displacement{nullptr, int(std::lround(*x)), int(std::lround(*y)), fit == "StrF", undefined == "WrpA"};
    const auto* data = d.get("DspD");
    if (!data || data->type != Value::Type::Raw || data->raw.size() < 10) return {};
    const Bytes& raw = data->raw;
    if (raw[8] != 3 || raw[9] != 0) return {};
    const auto u32 = [&](size_t i) {
        return uint32_t(raw[i]) | (uint32_t(raw[i + 1]) << 8) | (uint32_t(raw[i + 2]) << 16) | (uint32_t(raw[i + 3]) << 24);
    };
    const uint32_t h = u32(0), w = u32(4);
    const uint64_t count = uint64_t(w) * h;
    if (!count || count > DisplaceMap::maxReadPixels || raw.size() < 10 + count * 2) return {};
    auto map = std::make_shared<DisplaceMap>();
    map->w = int(w);
    map->h = int(h);
    const uint8_t* src = raw.data() + 10;
    for (auto& plane : map->planes) {
        plane.assign(src, src + count);
        src += count;
    }
    return Displacement{std::move(map), int(std::lround(*x)), int(std::lround(*y)), fit == "StrF", undefined == "WrpA"};
}

std::optional<Descriptor> displaceItem(const SmartFilter& f)
{
    if (!f.displacement || !f.displacement->map || !f.displacement->map->valid()) return {};
    const auto& v = *f.displacement;
    const auto& map = *v.map;
    Bytes data;
    data.reserve(10 + map.planes[0].size() * 2);
    for (int n : {map.h, map.w})
        for (int shift = 0; shift < 32; shift += 8) data.push_back(uint8_t(n >> shift));
    data.push_back(3);
    data.push_back(0);
    for (const auto& plane : map.planes) data.insert(data.end(), plane.begin(), plane.end());
    Descriptor d("Dspl");
    d.with("HrzS", Value::integer(v.horizontal)).with("VrtS", Value::integer(v.vertical));
    d.with("DspM", Value::enumeration("DspM", v.stretch ? "StrF" : "Tile"));
    d.with("UndA", Value::enumeration("UndA", v.wrap ? "WrpA" : "RptE"));
    d.with("EmbF", Value::boolean(true)).with("DspD", Value::rawData(std::move(data)));
    return itemFor(f, "Displace...", std::move(d), codeOf("Dspl"));
}

// ---- Déformation de la marionnette et de perspective (PhotoCraft, crates/io/src/puppet_map.rs et perspective_warp_map.rs)

constexpr const char *kPuppetClass = "rigidTransform", *kPerspectiveClass = "perspectiveWarpTransform";
constexpr const char* kSolve = "x:solve"; // le maillage du fichier ne va pas à la place de l'objet
constexpr size_t kMaxVerts = 1 << 16, kMaxQuads = 256, kMaxTemplate = 1 << 20;
using Points = std::vector<std::array<double, 2>>;

std::optional<Descriptor> templateOf(const SmartFilter& f)
{
    const auto text = extra(f, kRaw);
    const auto raw = text ? unhex(*text) : std::nullopt;
    if (!raw) return std::nullopt;
    try {
        Reader r(*raw);
        return readDescriptor(r);
    } catch (const PsdError&) {
        return std::nullopt;
    }
}

// L'élément d'origine doit retrouver son descripteur exact, y compris les clés inconnues et la terminaison des noms. Ne
// remplacer que les options réellement modifiées.
void updateBlendOptions(Descriptor& d, const SmartFilter& f)
{
    SmartFilter before;
    readBlendOptions(d, before);
    if (f.opacity != before.opacity || f.blend != before.blend) {
        Descriptor options = d.obj("blendOptions") ? *d.obj("blendOptions") : Descriptor("blendOptions");
        if (f.opacity != before.opacity) options.set("Opct", Value::unit("#Prc", f.opacity * 100.0 / 255));
        if (f.blend != before.blend) options.set("Md  ", blendValue(f.blend, true));
        d.set("blendOptions", Value::obj(std::move(options)));
    }
    if (f.visible != before.visible) d.set("enab", Value::boolean(f.visible));
}

uint32_t littleWord(const uint8_t* p) { return uint32_t{p[0]} | uint32_t{p[1]} << 8 | uint32_t{p[2]} << 16 | uint32_t{p[3]} << 24; }

// Des x, y en flottants petit-boutistes
std::optional<Points> meshPoints(const Descriptor& d, const char* key)
{
    const Value* v = d.get(key);
    if (!v || v->type != Value::Type::Raw || v->raw.size() % 8 || v->raw.size() / 8 > kMaxVerts) return {};
    Points out(v->raw.size() / 8);
    for (size_t i = 0; i < out.size() * 2; ++i) {
        const float x = std::bit_cast<float>(littleWord(v->raw.data() + i * 4));
        if (!std::isfinite(x)) return {};
        out[i / 2][i % 2] = x;
    }
    return out;
}

std::optional<std::vector<double>> finiteList(const Descriptor& d, const char* key)
{
    const auto* list = d.list(key);
    if (!list) return {};
    std::vector<double> out;
    for (const Value& v : *list) {
        if (!v.isNumber()) return {};
        const double x = v.type == Value::Type::Large ? static_cast<double>(v.large) : v.number;
        if (!std::isfinite(x)) return {};
        out.push_back(x);
    }
    return out;
}

// Les épingles et le maillage de toutes les formes, réunis. Le mode, la densité et l'extension ne sont pas identifiés dans le
// fichier : ils restent ceux d'origine
std::optional<std::pair<SavedPuppet, PuppetMeshData>> puppetOf(const Descriptor& item)
{
    const Descriptor* f = item.obj("Fltr");
    const auto* shapes = f && f->classId == kPuppetClass ? f->list("puppetShapeList") : nullptr;
    if (!shapes) return {};
    std::pair<SavedPuppet, PuppetMeshData> out;
    auto& [pins, data] = out;
    for (const Value& v : *shapes) {
        const Descriptor* s = v.desc();
        if (!s) return {};
        const auto from = finiteList(*s, "PinP"), to = finiteList(*s, "posFinalPins");
        const auto verts = meshPoints(*s, "originalVertexArray"), deformed = meshPoints(*s, "deformedVertexArray");
        const Value* index = s->get("indexArray");
        if (!from || !to || from->size() != to->size() || from->size() % 2 || !verts || !deformed || verts->size() != deformed->size() || !index ||
            index->type != Value::Type::Raw || index->raw.size() % 12 || index->raw.size() / 12 > 2 * kMaxVerts)
            return {};
        for (size_t i = 0; i < from->size(); i += 2)
            pins.warp.pins.push_back({{(*from)[i], (*from)[i + 1]}, {(*to)[i], (*to)[i + 1]}, std::nullopt, 0});
        const auto base = static_cast<int>(data.mesh.verts.size());
        for (size_t i = 0; i < index->raw.size(); i += 12) {
            std::array<int, 3> t{};
            for (size_t k = 0; k < 3; ++k) {
                const uint32_t n = littleWord(index->raw.data() + i + k * 4);
                if (n >= verts->size()) return {};
                t[k] = base + static_cast<int>(n);
            }
            data.mesh.tris.push_back(t);
        }
        data.mesh.verts.insert(data.mesh.verts.end(), verts->begin(), verts->end());
        data.deformed.insert(data.deformed.end(), deformed->begin(), deformed->end());
        if (data.mesh.verts.size() > kMaxVerts || data.mesh.tris.size() > 2 * kMaxVerts) return {};
    }
    if (data.mesh.tris.empty()) return {};
    return out;
}

std::optional<Points> cornerPoints(const Descriptor& f, const char* key)
{
    const auto* list = f.list(key);
    if (!list || list->empty() || list->size() > 4 * kMaxQuads) return {};
    Points out;
    for (const Value& v : *list) {
        const Descriptor* p = v.desc();
        std::array<double, 2> at{};
        for (size_t i = 0; i < 2; ++i) {
            const Value* c = p ? p->get(i ? "Vrtc" : "Hrzn") : nullptr;
            if (!c || !(c->type == Value::Type::Double || (c->type == Value::Type::Unit && c->text == "#Pxl")) || !std::isfinite(c->number)) return {};
            at[i] = c->number;
        }
        out.push_back(at);
    }
    return out;
}

std::optional<std::vector<PerspectivePlane>> planesOf(const Descriptor& item)
{
    const Descriptor* f = item.obj("Fltr");
    if (!f || f->classId != kPerspectiveClass) return {};
    const auto src = cornerPoints(*f, "vertices"), dst = cornerPoints(*f, "warpedVertices");
    const auto* quads = f->list("quads");
    if (!src || !dst || src->size() != dst->size() || !quads || quads->empty() || quads->size() > kMaxQuads) return {};
    std::vector<PerspectivePlane> out;
    for (const Value& v : *quads) {
        const Descriptor* q = v.desc();
        const auto* at = q ? q->list("indices") : nullptr;
        if (!at || at->size() != 4) return {};
        PerspectivePlane p;
        for (size_t i = 0; i < 4; ++i) {
            const Value& n = (*at)[i];
            if (n.type != Value::Type::Integer || n.number < 0 || n.number >= static_cast<double>(src->size())) return {};
            p.src[i] = (*src)[static_cast<size_t>(n.number)];
            p.dst[i] = (*dst)[static_cast<size_t>(n.number)];
        }
        out.push_back(p);
    }
    if (!PerspectiveMap::make(out)) return {};
    return out;
}

// Un coin partagé par plusieurs plans (même place, même arrivée) n'est écrit qu'une fois
void writePlanes(Descriptor& f, const std::vector<PerspectivePlane>& planes)
{
    const auto point = [](const std::array<double, 2>& p) {
        return Value::obj(Descriptor("Pnt ").with("Hrzn", Value::unit("#Pxl", p[0])).with("Vrtc", Value::unit("#Pxl", p[1])));
    };
    std::vector<std::pair<std::array<double, 2>, std::array<double, 2>>> corners;
    std::vector<Value> src, dst, quads;
    for (const PerspectivePlane& p : planes) {
        std::vector<Value> at;
        for (size_t i = 0; i < 4; ++i) {
            const std::pair c(p.src[i], p.dst[i]);
            const auto found = std::find(corners.begin(), corners.end(), c);
            at.push_back(Value::integer(static_cast<int32_t>(found - corners.begin())));
            if (found != corners.end()) continue;
            corners.push_back(c);
            src.push_back(point(c.first));
            dst.push_back(point(c.second));
        }
        quads.push_back(Value::obj(Descriptor("perspectiveWarpQuad").with("indices", Value::listOf(std::move(at)))));
    }
    f.set("vertices", Value::listOf(std::move(src)));
    f.set("warpedVertices", Value::listOf(std::move(dst)));
    f.set("quads", Value::listOf(std::move(quads)));
}

std::optional<Descriptor> perspectiveItem(const SmartFilter& f)
{
    const auto s = savedPerspective(f.values);
    if (!s || s->planes.empty() || s->planes.size() > kMaxQuads) return {};
    if (auto item = templateOf(f)) {
        const auto was = planesOf(*item);
        if (!was) return {};
        if (*was != s->planes) { // l'ordre des sommets d'origine ne reste que si rien n'a bougé
            Descriptor d = *item->obj("Fltr");
            writePlanes(d, s->planes);
            item->set("Fltr", Value::obj(std::move(d)));
        }
        updateBlendOptions(*item, f);
        return item;
    }
    double x0 = s->planes[0].src[0][0], y0 = s->planes[0].src[0][1], x1 = x0, y1 = y0;
    for (const PerspectivePlane& p : s->planes)
        for (const auto& c : p.src) x0 = std::min(x0, c[0]), y0 = std::min(y0, c[1]), x1 = std::max(x1, c[0]), y1 = std::max(y1, c[1]);
    Writer target; // le calque visé par l'action
    target.u32(1);
    target.tag("Enmr");
    writeUnicode(target, "", true);
    for (const char* id : {"Lyr ", "Ordn", "Trgt"}) target.u32(0), target.tag(id);
    Value reference;
    reference.type = Value::Type::Reference;
    reference.raw = std::move(target.out);
    Descriptor d(kPerspectiveClass);
    d.with("null", std::move(reference))
        .with("referenceRect", Value::obj(Descriptor("Rctn")
                                              .with("Top ", Value::unit("#Pxl", y0))
                                              .with("Left", Value::unit("#Pxl", x0))
                                              .with("Btom", Value::unit("#Pxl", y1))
                                              .with("Rght", Value::unit("#Pxl", x1))));
    writePlanes(d, s->planes);
    return itemFor(f, "Perspective Warp...", std::move(d), 1023);
}

// PhotoCraft n'écrit pas une marionnette faite ou changée ici : les réglages de Photoshop ne sont pas tous identifiés. Celle du
// fichier repart telle quelle tant que rien n'a bougé
std::optional<Descriptor> puppetItem(const SmartFilter& f)
{
    const auto s = savedPuppet(f.values);
    auto item = s ? templateOf(f) : std::nullopt;
    const auto was = item ? puppetOf(*item) : std::nullopt;
    if (!was || was->first.warp != s->warp) return {};
    updateBlendOptions(*item, f);
    return item;
}

} // namespace

std::shared_ptr<const PuppetMeshData> storedPuppetMesh(const SmartFilter& f)
{
    if (f.command != kPuppetFilter || extra(f, kSolve)) return {};
    const auto item = templateOf(f);
    auto was = item ? puppetOf(*item) : std::nullopt;
    // Les épingles telles que réglées : l'objet a pu se déplacer depuis
    auto values = f.values;
    std::erase_if(values, [](const std::string& v) { return v.starts_with("x:moved="); });
    const auto s = savedPuppet(values);
    if (!was || !s || was->first.warp != s->warp) return {};
    return std::make_shared<const PuppetMeshData>(std::move(was->second));
}

void keepPuppetMesh(SmartFilter& f, const std::optional<std::array<double, 8>>& corners)
{
    if (f.command != kPuppetFilter) return;
    const auto item = templateOf(f);
    const Descriptor* d = item ? item->obj("Fltr") : nullptr;
    bool fits = d && corners;
    for (size_t i = 0; fits && i < 8; ++i) {
        const auto v = d->number((i % 2 ? "PuY" : "PuX") + std::to_string(i / 2));
        fits = v && std::abs(*v - (*corners)[i]) < 0.01;
    }
    if (!fits) f.values.push_back(kSolve);
}

SmartFilter filterFromItem(const Descriptor& item)
{
    SmartFilter f;
    readBlendOptions(item, f);
    const Descriptor* d = item.obj("Fltr");
    const int id = static_cast<int>(item.number("filterID", 0));
    if (id == kCameraId && d && d->classId == kCameraClass) {
        if (auto p = cameraParams(item)) {
            Writer w;
            writeDescriptor(w, item);
            if (w.out.size() <= 1024 * 1024) {
                f.command = kCameraRaw;
                f.values = {"l:" + crEncode(*p), kCameraSource + hex(w.out)};
                return f;
            }
        }
    }
    if (auto fields = galleryFields(item)) {
        f.command = kGallery;
        f.values = std::move(*fields);
        return f;
    }
    if (d && d->classId == "LnsF") {
        if (auto fields = flareFields(*d)) {
            f.command = kFlare;
            f.values = std::move(*fields);
            return f;
        }
    }
    if (d && d->classId == "Dspl") {
        if (const auto displacement = displacementOf(*d)) {
            f.command = "filter.distort.displace";
            f.displacement = displacement;
            return f;
        }
        // Une référence externe ou une carte inconnue reste intacte dans le filtre opaque.
    }
    // Niveaux, Courbes, Teinte/Saturation : le réglage entier ; Tons foncés/Tons clairs sans réglage : ses valeurs par
    // défaut (« - » : la boîte garde ses champs)
    const auto autoLevels = d && d->classId == "Lvls" ? autoLevelsEntry(*d, true) : std::nullopt;
    if (autoLevels && autoLevels->command) {
        f.command = autoLevels->command;
        return f;
    }
    if (d && !autoLevels)
        if (auto adj = adjustmentOf(*d)) {
            f.command = adj->first;
            f.values = {"-", smartAdjustmentValue(adj->second)};
            return f;
        }
    if (id == kShadowsId && d)
        if (auto fields = shadowFields(*d)) {
            f.command = kShadows;
            f.values = std::move(*fields);
            return f;
        }
    if (!item.get("Fltr") && id == kShadowsId) {
        f.command = kShadows;
        f.values = {"-"};
        return f;
    }
    if (d || !item.get("Fltr"))
        for (const Known& k : table()) {
            if (d ? d->classId != k.classId : idOf(k) != id) continue;
            if (!d && !k.fields.empty()) break;
            // Couleurs NTSC qui annonce des réglages sans les donner : pas la forme sans réglage, gardé tel quel (PhotoCraft)
            if (!d && std::string_view(k.classId) == "NTSC" && item.flag("hasoptions", false)) break;
            const Descriptor none(k.classId);
            auto values = fieldsOf(k, d ? *d : none);
            if (!values) break;
            if (k.fields.empty()) values->erase(values->begin()); // sans boîte de dialogue
            if (k.colors) {
                const auto fg = colorText(item, "FrgC", k.seed != nullptr), bg = colorText(item, "BckC", k.seed != nullptr);
                if (k.seed && (!fg || !bg)) break; // Nuages et Fibres : rien à supposer
                if (fg) values->push_back("x:fg=" + *fg);
                if (bg) values->push_back("x:bg=" + *bg);
            }
            f.command = k.command;
            f.values = std::move(*values);
            return f;
        }
    if (d && d->classId == kCustom.classId)
        if (auto values = customFields(*d)) {
            f.command = kCustom.command;
            f.values = std::move(*values);
            return f;
        }
    if (d && (d->classId == kPuppetClass || d->classId == kPerspectiveClass)) {
        Writer w;
        writeDescriptor(w, item);
        const std::string raw = kRaw + hex(w.out);
        if (const auto p = puppetOf(item)) {
            f.values = {puppetValue(p->first), raw};
            if (savedPuppet(f.values)) {
                f.command = kPuppetFilter;
                return f;
            }
        } else if (const auto planes = planesOf(item); planes && w.out.size() <= kMaxTemplate) {
            f.values = {perspectiveValue({*planes}), raw};
            if (savedPerspective(f.values)) {
                f.command = kPerspectiveFilter;
                return f;
            }
        }
    }
    // Inconnu : l'élément entier, gardé avec ses options de fusion neutres
    f.command = kUnsupported;
    f.name = item.text("Nm  ").value_or(std::string());
    std::erase(f.name, '&');
    if (f.name.ends_with("...")) f.name.resize(f.name.size() - 3);
    Writer w;
    writeDescriptor(w, item);
    f.values = {kRaw + hex(w.out)};
    return f;
}

std::optional<Descriptor> filterToItem(const SmartFilter& f)
{
    if (f.command == kCameraRaw) return cameraItem(f);
    if (f.command == kGallery) return galleryItem(f);
    if (f.command == kFlare) return flareItem(f);
    if (f.command == "filter.distort.displace") return displaceItem(f);
    if (f.command == kPuppetFilter) return puppetItem(f);
    if (f.command == kPerspectiveFilter) return perspectiveItem(f);
    if (f.command == kUnsupported) {
        auto d = templateOf(f);
        if (d) updateBlendOptions(*d, f);
        return d;
    }
    if (f.command == kLevels || f.command == kCurves || f.command == kHueSat) {
        const auto a = storedSmartAdjustment(f.values);
        if (f.command == kLevels && a && a->kind == Adjustment::Kind::Levels) return itemFor(f, "Levels...", levelsDesc(*a), codeOf("Lvls"));
        if (f.command == kCurves && a && a->kind == Adjustment::Kind::Curves) return itemFor(f, "Curves...", curvesDesc(*a), codeOf("Crvs"));
        if (f.command == kHueSat && a && a->kind == Adjustment::Kind::HueSaturation) return itemFor(f, "Hue/Saturation...", hueSatDesc(*a), codeOf("HStr"));
        return std::nullopt;
    }
    if (f.command == kAutoTone || f.command == kAutoContrast) {
        Descriptor e("LvlA"), levels("Lvls");
        e.with("Chnl", channelRef(0, Adjustment::ToneSpace::Rgb)).with(f.command == kAutoTone ? "auto" : "autoContrast", Value::boolean(true));
        levels.with("Adjs", Value::listOf({Value::obj(std::move(e))}));
        return itemFor(f, "Levels...", std::move(levels), codeOf("Lvls"));
    }
    if (f.command == kShadows) return shadowItem(f);
    const auto& all = table();
    const auto at = std::find_if(all.begin(), all.end(), [&](const Known& k) { return f.command == k.command; });
    const Known* k = at != all.end() ? &*at : f.command == kCustom.command ? &kCustom : nullptr;
    if (!k) return std::nullopt;
    auto d = k == &kCustom ? customDesc(f) : descOf(*k, f);
    if (!d) return std::nullopt;
    if (k->colors && k->seed) {
        d->name = k->name;
        if (d->name.ends_with("...")) d->name.resize(d->name.size() - 3);
    }
    const bool options = !d->items.empty();
    Descriptor item("filterFX");
    item.with("Nm  ", Value::str(k->name)).with("blendOptions", blendOptions(f)).with("enab", Value::boolean(f.visible)).with("hasoptions", Value::boolean(options));
    item.with("FrgC", colorValue(k->colors ? extra(f, "x:fg=") : std::nullopt, 0)).with("BckC", colorValue(k->colors ? extra(f, "x:bg=") : std::nullopt, 1));
    if (options) item.with("Fltr", Value::obj(std::move(*d)));
    item.with("filterID", Value::integer(idOf(*k)));
    return item;
}

std::optional<PendingGallery> pendingGallery(const SmartFilter& f)
{
    if (f.command != kUnsupported) return {};
    const auto item = filterToItem(f);
    if (!item) return {};
    PendingGallery result;
    auto fields = galleryFields(*item, &result);
    if (!fields || result.textures.empty()) return {};
    result.fields = std::move(*fields);
    return result;
}

std::optional<Displacement> pendingDisplacement(const SmartFilter& f)
{
    if (f.command != kUnsupported) return {};
    const auto item = filterToItem(f);
    const auto* d = item ? item->obj("Fltr") : nullptr;
    if (!d || d->classId != "Dspl") return {};
    return displacementOf(*d, true);
}

// ---------- évènements d'action ----------

// Cisaillement : des points (Hrzn, Vrtc) sur une grille de 128, le premier en haut et le dernier en bas quoi qu'ils disent.
// Leur position et la courbe (img::shear) sont mesurées dans Photoshop 28.1.
static std::optional<std::vector<std::string>> shearFields(const Descriptor& d)
{
    const auto* points = d.list("ShrP");
    const std::string edges = d.enumValue("UndA");
    if (!points || points->size() < 2 || points->size() > 4096 || (edges != "WrpA" && edges != "RptE")) return std::nullopt;
    for (const auto& [key, v] : d.items)
        if (key != "ShrP" && key != "UndA" && key != "ShrS" && key != "ShrE") return std::nullopt;
    const size_t last = points->size() - 1;
    if (d.number("ShrS").value_or(0) != 0 || d.number("ShrE").value_or(1) != static_cast<double>(last)) return std::nullopt;
    std::string text = "l:n";
    double before = -1;
    for (size_t i = 0; i <= last; ++i) {
        const Descriptor* p = (*points)[i].desc();
        const auto x = p ? p->number("Hrzn") : std::nullopt, y = p ? p->number("Vrtc") : std::nullopt;
        if (!x || !y || p->items.size() != 2 || !(*x >= -64 && *x <= 64) || !(*y >= 0 && *y <= 128) || *y <= before) return std::nullopt;
        before = *y;
        const double t = i == 0 ? 0 : i == last ? 1 : std::clamp((*y - 0.5) / 128, 0.0, 1.0);
        text += ";" + numberText(t) + ";" + numberText(*x / 64);
    }
    return std::vector<std::string>{"-", text, edges == "WrpA" ? "b:1" : "b:0", edges == "RptE" ? "b:1" : "b:0"};
}

// ---------- Réduction du bruit (évènement « denoise », PhotoCraft #31790) ----------
//
// channelDenoise = [ channelDenoiseParams { Chnl, Amnt long, EdgF long } … ], ClNs #Prc, Shrp #Prc, removeJPEGArtifact bool,
// preset texte. Seuls les réglages de l'image entière se rejouent : tout le reste garde l'étape telle quelle.

constexpr const char* kDenoise = "filter.noise.reduceNoise";

// Chaque réglage, sous l'un de ses deux noms et une seule fois ; rien s'il s'en trouve un autre
template <size_t N> static std::optional<std::array<const Value*, N>> onlyKeys(const Descriptor& d, const std::array<std::array<const char*, 2>, N>& names)
{
    std::array<const Value*, N> out{};
    for (const auto& [key, v] : d.items) {
        const auto at = std::ranges::find_if(names, [&](const auto& n) { return key == n[0] || key == n[1]; });
        if (at == names.end() || std::exchange(out[static_cast<size_t>(at - names.begin())], &v)) return std::nullopt;
    }
    return out;
}

// 0 : l'image entière ; 1 à 3 : rouge, vert, bleu
static std::optional<size_t> denoiseChannel(const Value& v)
{
    static constexpr std::array<std::array<const char*, 2>, 4> names = {{{"Cmps", "composite"}, {"Rd  ", "red"}, {"Grn ", "grain"}, {"Bl  ", "blue"}}};
    if (v.type != Value::Type::Reference) return std::nullopt;
    try {
        Reader r(v.raw);
        if (r.u32() != 1 || r.tag() != "Enmr") return std::nullopt;
        readUnicode(r);
        // Un nom de quatre lettres n'est pas le code des mêmes lettres : seul « blue » est un nom
        const auto name = [&]() -> std::string {
            const uint32_t n = r.u32();
            const View v = r.bytes(n ? n : 4);
            std::string id(v.begin(), v.end());
            return id.size() != 4 || (n == 0) == (id != "blue") ? id : std::string();
        };
        for (int i = 0; i < 2; ++i)
            if (const std::string id = name(); id != "Chnl" && id != "channel") return std::nullopt;
        const std::string id = name();
        const auto at = std::ranges::find_if(names, [&](const auto& n) { return id == n[0] || id == n[1]; });
        return at == names.end() ? std::nullopt : std::optional(static_cast<size_t>(at - names.begin()));
    } catch (const PsdError&) {
        return std::nullopt;
    }
}

static std::optional<std::vector<std::string>> denoiseFields(const Descriptor& d)
{
    using T = Value::Type;
    const auto all = onlyKeys<5>(d, {{{"channelDenoise", "channelDenoise"}, {"ClNs", "colorNoise"}, {"Shrp", "sharpen"}, {"removeJPEGArtifact", "removeJPEGArtifact"}, {"preset", "preset"}}});
    if (!all) return std::nullopt;
    const auto [channels, color, sharpen, jpeg, preset] = *all;
    const auto percent = [](const Value* v) { return v->type == T::Unit && v->text == "#Prc" && std::isfinite(v->number) && v->number <= 100; };
    if (!color || !percent(color) || (sharpen && (!percent(sharpen) || sharpen->number < 0))) return std::nullopt;
    if ((jpeg && jpeg->type != T::Boolean) || (preset && preset->type != T::Text) || (channels && channels->type != T::List)) return std::nullopt;
    double strength = 6, details = 60;
    std::array<bool, 4> seen{};
    if (channels)
        for (const Value& v : *d.list("channelDenoise")) {
            const Descriptor* e = v.desc();
            if (!e || e->classId != "channelDenoiseParams") return std::nullopt;
            const auto entry = onlyKeys<3>(*e, {{{"Chnl", "channel"}, {"Amnt", "amount"}, {"EdgF", "edgeFidelity"}}});
            if (!entry) return std::nullopt;
            const auto [source, amount, edge] = *entry;
            const auto at = source ? denoiseChannel(*source) : std::nullopt;
            if (!at || !amount || amount->type != T::Integer || (edge && (edge->type != T::Integer || edge->number < 0))) return std::nullopt;
            if (std::exchange(seen[*at], true) || (*at && amount->number > 0)) return std::nullopt;
            if (!*at) strength = std::clamp(amount->number, 0., 10.), details = edge ? std::min(edge->number, 100.) : 60;
        }
    std::vector<std::string> out{"-", "b:1", "b:0"}; // Aperçu, De base
    for (const double v : {strength, details, std::max(color->number, 0.), sharpen ? sharpen->number : 25}) {
        out.push_back("s:" + numberText(v));
        out.push_back("r:" + std::to_string(std::lround(v)));
    }
    out.push_back(jpeg && jpeg->number != 0 ? "b:1" : "b:0");
    return out;
}

// Rien quand l'évènement ne peut pas le dire : le mode Avancé, ou une intensité et des détails à décimales
static std::optional<Descriptor> denoiseDesc(const SmartFilter& f)
{
    std::array<double, 4> v{6, 60, 45, 25};
    bool jpeg = false;
    if (!f.values.empty()) { // sans réglage, le filtre s'applique avec ceux d'origine
        Cursor c(f.values);
        c.skip(); // Aperçu
        const auto basic = c.number('b'), advanced = c.number('b');
        if (!basic || !advanced || *advanced != 0) return std::nullopt;
        for (size_t i = 0; i < 4; ++i) {
            const auto n = c.number('s');
            c.skip();
            if (!n || *n < 0 || *n > (i ? 100 : 10) || (i < 2 && *n != std::floor(*n))) return std::nullopt;
            v[i] = *n;
        }
        const auto on = c.number('b');
        if (!on) return std::nullopt;
        jpeg = *on != 0;
    }
    Descriptor entry("channelDenoiseParams"), d("null");
    entry.with("Chnl", channelRef(0, Adjustment::ToneSpace::Rgb)).with("Amnt", Value::integer(static_cast<int32_t>(v[0]))).with("EdgF", Value::integer(static_cast<int32_t>(v[1])));
    d.with("channelDenoise", Value::listOf({Value::obj(std::move(entry))})).with("ClNs", Value::unit("#Prc", v[2])).with("Shrp", Value::unit("#Prc", v[3]));
    d.with("removeJPEGArtifact", Value::boolean(jpeg));
    return d;
}

std::optional<FilterCommand> filterCommand(std::string_view classId, const Descriptor& d)
{
    if (classId == "denoise") {
        auto values = denoiseFields(d);
        return values ? std::optional(FilterCommand{kDenoise, std::move(*values), true}) : std::nullopt;
    }
    // Deux centres : lequel suivre ? L'étape reste telle quelle (PhotoCraft #30156)
    if (classId == "RdlB" && std::ranges::count_if(d.items, [](const auto& item) { return item.first == "Cntr"; }) > 1) return std::nullopt;
    if (classId == "Shr ") {
        if (d.items.empty()) return FilterCommand{"filter.distort.shear", {}, true};
        auto values = shearFields(d);
        return values ? std::optional(FilterCommand{"filter.distort.shear", std::move(*values), true}) : std::nullopt;
    }
    // Ajout de bruit des anciennes actions : la quantité sur 255, au lieu d'un pourcentage (mesuré dans Photoshop 28.1)
    if (const auto old = d.number("Amnt"); classId == "AdNs" && old && !d.get("Nose")) {
        Descriptor now = d;
        std::erase_if(now.items, [](const auto& item) { return item.first == "Amnt"; });
        return filterCommand(classId, now.with("Nose", Value::unit("#Prc", std::clamp(std::round(*old / 2.55 * 100) / 100, 0.1, 400.0))));
    }
    if (classId == kCameraClass) {
        if (d.items.empty()) return FilterCommand{kCameraRaw, {}, true};
        const auto p = cameraFields(d, true);
        return p ? std::optional(FilterCommand{kCameraRaw, {"l:" + crEncode(*p)}, true}) : std::nullopt;
    }
    if (classId == kCustom.classId) {
        auto values = customFields(d);
        if (!values) return std::nullopt;
        return FilterCommand{kCustom.command, std::move(*values), true};
    }
    for (const Listed& l : listedFilters()) {
        if (classId != l.known.classId) continue;
        Descriptor whole = d;
        // TSL/TSI sans aucune clé laisse l'image telle quelle : de RVB à RVB (PhotoCraft)
        const bool same = classId == "HsbP" && d.items.empty();
        for (size_t i = 0; i < l.defaults.size(); ++i)
            if (const Field& f = l.known.fields[i]; !d.get(f.key)) whole.with(f.key, Value::enumeration(f.type, same ? "RGBC" : l.defaults[i]));
        auto values = fieldsOf(l.known, whole);
        return values ? std::optional(FilterCommand{l.known.command, std::move(*values), true}) : std::nullopt;
    }
    for (const Known& k : table()) {
        if (classId != k.classId) continue;
        if (d.items.empty()) return FilterCommand{k.command, {}, !k.fields.empty()}; // sans réglage : la boîte les demandera
        auto values = fieldsOf(k, d);
        if (!values) return std::nullopt;
        if (k.fields.empty()) values->erase(values->begin()); // pas de boîte, donc pas d'Aperçu
        return FilterCommand{k.command, std::move(*values), !k.fields.empty()};
    }
    return std::nullopt;
}

std::optional<FilterCommand> galleryCommand(const std::string& id, const Descriptor& d)
{
    Descriptor item;
    if (id == "GEfc") {
        Descriptor whole = d;
        whole.classId = "GEfc";
        item.with("Fltr", Value::obj(std::move(whole)));
    } else {
        const auto spec = std::ranges::find_if(kGallerySpecs, [&](const GallerySpec& s) { return id == s.name || galleryId(id, s.code); });
        if (spec == std::end(kGallerySpecs)) return std::nullopt;
        const int index = gallery::find(spec->name);
        if (index < 0) return std::nullopt;
        if (d.items.empty()) // choisi dans le menu sans réglage : la galerie s'ouvre sur cet effet
            return FilterCommand{kGallery, {"-", "l:0#" + gallery::encode({gallery::makeEffect(index)}), kGalleryColors}, true};
        const auto& params = gallery::filters()[size_t(index)].params;
        Descriptor effect("GEfc");
        effect.with("GEfk", Value::enumeration("GEft", spec->code));
        for (const auto& [key, v] : d.items) {
            Value to = v;
            // Photoshop ramène un nombre dans les bornes de l'effet
            for (size_t i = 0; i < std::min(params.size(), spec->fields.size()); ++i)
                if (galleryId(key, spec->fields[i]) && params[i].kind == gallery::ParamKind::Range && v.type == Value::Type::Integer)
                    to.number = std::clamp(v.number, double(params[i].min), double(params[i].max));
            effect.with(key, std::move(to));
        }
        item.with("Fltr", Value::obj(std::move(effect)));
    }
    auto values = galleryFields(item);
    if (!values) return std::nullopt;
    values->push_back(kGalleryColors);
    return FilterCommand{kGallery, std::move(*values), true};
}

std::optional<FilterEvent> filterEvent(const std::string& command, const std::vector<std::string>& values)
{
    SmartFilter f;
    f.command = command;
    f.values = values;
    const auto named = [](std::string name) {
        if (name.ends_with("...")) name.resize(name.size() - 3);
        return name;
    };
    if (command == kDenoise) {
        auto d = denoiseDesc(f);
        return d ? std::optional(FilterEvent{"denoise", "Reduce Noise", std::move(*d)}) : std::nullopt;
    }
    if (command == kCustom.command) {
        auto d = customDesc(f);
        if (!d) return std::nullopt;
        d->classId = "null";
        return FilterEvent{kCustom.classId, named(kCustom.name), std::move(*d)};
    }
    for (const Listed& l : listedFilters()) {
        if (command != l.known.command) continue;
        auto d = descOf(l.known, f);
        if (!d) return std::nullopt;
        d->classId = "null";
        return FilterEvent{l.known.classId, named(l.known.name), std::move(*d)};
    }
    for (const Known& k : table()) {
        if (command != k.command) continue;
        if (k.fields.empty()) return FilterEvent{k.classId, named(k.name), std::nullopt};
        auto d = descOf(k, f);
        if (!d) return std::nullopt;
        // 359,6° serait écrit 360, que l'Estampage dessine comme 180 : l'étape n'est pas exportée (PhotoCraft #29756)
        if (k.classId == std::string_view("Embs") && std::abs(d->number("Angl").value_or(0)) == 360 && values.size() > 1 && values[1] != "s:360" && values[1] != "s:-360") return std::nullopt;
        // La quantité du Flou radial y est un entier : arrondie, l'étape rejouerait un autre flou (PhotoCraft #30156)
        if (k.classId == std::string_view("RdlB"))
            if (Cursor c(values); c.skip(), std::fmod(c.number('s').value_or(0), 1) != 0) return std::nullopt;
        d->classId = "null";
        return FilterEvent{k.classId, named(k.name), std::move(*d)};
    }
    return std::nullopt;
}

std::optional<AutoLevelsEntry> autoLevelsEntry(const Descriptor& d, bool stored)
{
    static constexpr std::array<std::pair<const char*, const char*>, 8> flags{{{"auto", kAutoTone}, {"Auto", kAutoTone}, {"autoContrast", kAutoContrast}, {"AuCo", kAutoContrast},
                                                                                 {"autoNeutrals", nullptr}, {"autoBlackWhite", nullptr}, {"autoMachineLearning", nullptr}, {"autoFaces", nullptr}}};
    const auto* adjs = d.list("Adjs");
    if (!adjs) return std::nullopt;
    const Descriptor* entry = nullptr;
    int on = 0;
    AutoLevelsEntry found;
    for (const Value& v : *adjs) {
        const Descriptor* e = entryOf(v);
        if (!e || e->get("Inpt") || e->get("Gmm ") || e->get("Otpt")) continue; // des valeurs à côté sont le résultat d'Auto
        for (const auto& [key, command] : flags)
            if (e->flag(key, false)) entry = e, found.command = command, ++on;
    }
    if (!on) return std::nullopt;
    std::optional<Adjustment::ToneSpace> space;
    bool known = adjs->size() == 1 && on == 1 && channelOf(*entry, space) == size_t(0);
    if (stored) // relue sous les deux seuls noms que filterToItem écrit, et rien d'autre ne serait perdu
        for (const auto& [key, value] : entry->items)
            known = known && (key == "Chnl" || (key != "Auto" && key != "AuCo" && std::ranges::any_of(flags, [&](const auto& f) { return key == f.first; })));
    if (!known) found.command = nullptr;
    return found;
}

std::optional<Adjustment> toneAdjustment(const Descriptor& d)
{
    auto a = adjustmentOf(d);
    if (!a) return std::nullopt;
    return std::move(a->second);
}

std::optional<Descriptor> toneDescriptor(const Adjustment& a)
{
    if (a.kind == Adjustment::Kind::Levels) return levelsDesc(a);
    if (a.kind == Adjustment::Kind::Curves) return curvesDesc(a);
    if (a.kind == Adjustment::Kind::HueSaturation) return hueSatDesc(a);
    return std::nullopt;
}

} // namespace img::psd

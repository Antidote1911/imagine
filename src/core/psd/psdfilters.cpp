// Filtres dynamiques : l'élément « filterFX » d'un objet dynamique ↔ une commande du menu Filtre et les champs de sa
// boîte de dialogue, d'après PhotoCraft (crates/io/src/smart_map). Un filtre inconnu garde son élément tel quel.
#include "psdmap.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>

namespace img::psd {

namespace {

constexpr const char* kUnsupported = "psd.unsupportedFilter";
constexpr const char* kRaw = "x:psd=";

// Un champ de la boîte, dans l'ordre où ActionsPanel les relève (après la case Aperçu) :
// s nombre et son curseur (pas : k), n nombre seul, c liste, r boutons radio, b case à cocher.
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
         {{'s', "Amnt", "int", 1}, {'r', "BlrM", "BlrM", 1, {"Spn ", "Zm  "}}, {'r', "BlrQ", "BlrQ", 1, {"Drft", "Gd  ", "Bst "}}}, nullptr, false, true},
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
         {{'s', "Amnt", "#Prc", 1}, {'s', "Rds ", "#Pxl", 10}, {'s', "noiseReduction", "#Prc", 1}, {'c', "blur", "blurType", 1, {"GsnB"}}}, nullptr, false, true},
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
    };
    return known;
}

int idOf(const Known& k)
{
    if (k.id) return k.id;
    const auto* c = reinterpret_cast<const uint8_t*>(k.classId);
    return static_cast<int>(uint32_t{c[0]} << 24 | uint32_t{c[1]} << 16 | uint32_t{c[2]} << 8 | c[3]);
}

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
std::optional<std::string> colorText(const Descriptor& item, const char* key)
{
    const Descriptor* d = item.obj(key);
    if (!d) return std::nullopt;
    const auto c = colorFromDesc(*d, nullptr);
    if (!c) return std::nullopt;
    char b[16];
    std::snprintf(b, sizeof b, "#ff%02x%02x%02x", static_cast<unsigned>(std::lround(std::clamp((*c)[0], 0.f, 1.f) * 255)),
                  static_cast<unsigned>(std::lround(std::clamp((*c)[1], 0.f, 1.f) * 255)), static_cast<unsigned>(std::lround(std::clamp((*c)[2], 0.f, 1.f) * 255)));
    return b;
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
        if (v.type != Value::Type::Integer || std::abs(v.number) > 999) return std::nullopt;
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

Value blendOptions(const SmartFilter& f)
{
    return Value::obj(Descriptor("blendOptions").with("Opct", Value::unit("#Prc", f.opacity * 100.0 / 255)).with("Md  ", blendValue(f.blend, true)));
}

const Known kCustom{"Cstm", 0, "Custom...", "filter.other.custom"};

} // namespace

SmartFilter filterFromItem(const Descriptor& item)
{
    SmartFilter f;
    f.visible = item.flag("enab", true);
    if (const Descriptor* o = item.obj("blendOptions")) {
        f.opacity = static_cast<uint8_t>(std::lround(std::clamp(o->number("Opct", 100), 0.0, 100.0) * 2.55));
        f.blend = blendFromId(o->enumValue("Md  ")).value_or(BlendMode::Normal);
    }
    const Descriptor* d = item.obj("Fltr");
    const int id = static_cast<int>(item.number("filterID", 0));
    if (d || !item.get("Fltr"))
        for (const Known& k : table()) {
            if (d ? d->classId != k.classId : idOf(k) != id) continue;
            if (!d && !k.fields.empty()) break;
            const Descriptor none(k.classId);
            auto values = fieldsOf(k, d ? *d : none);
            if (!values) break;
            if (k.fields.empty()) values->erase(values->begin()); // sans boîte de dialogue
            if (k.colors) {
                const auto fg = colorText(item, "FrgC"), bg = colorText(item, "BckC");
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
    if (f.command == kUnsupported) {
        const auto text = extra(f, kRaw);
        const auto raw = text ? unhex(*text) : std::nullopt;
        if (!raw) return std::nullopt;
        try {
            Reader r(*raw);
            Descriptor d = readDescriptor(r);
            d.set("blendOptions", blendOptions(f));
            d.set("enab", Value::boolean(f.visible));
            return d;
        } catch (const PsdError&) {
            return std::nullopt;
        }
    }
    const auto& all = table();
    const auto at = std::find_if(all.begin(), all.end(), [&](const Known& k) { return f.command == k.command; });
    const Known* k = at != all.end() ? &*at : f.command == kCustom.command ? &kCustom : nullptr;
    if (!k) return std::nullopt;
    auto d = k == &kCustom ? customDesc(f) : descOf(*k, f);
    if (!d) return std::nullopt;
    const bool options = !d->items.empty();
    Descriptor item("filterFX");
    item.with("Nm  ", Value::str(k->name)).with("blendOptions", blendOptions(f)).with("enab", Value::boolean(f.visible)).with("hasoptions", Value::boolean(options));
    item.with("FrgC", colorValue(k->colors ? extra(f, "x:fg=") : std::nullopt, 0)).with("BckC", colorValue(k->colors ? extra(f, "x:bg=") : std::nullopt, 1));
    if (options) item.with("Fltr", Value::obj(std::move(*d)));
    item.with("filterID", Value::integer(idOf(*k)));
    return item;
}

} // namespace img::psd

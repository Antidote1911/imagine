#include "atn.h"

#include "../base64.h"
#include "../smartadjustment.h"
#include "../translate.h"
#include "psdmap.h"
#include "psdstyle.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace img::atn {

using namespace psd;

namespace {

constexpr uint32_t kVersion = 16;
constexpr size_t kMaxActions = 10000, kMaxSteps = 100000, kMaxName = 1024;
constexpr int kMaxDepth = 32;
constexpr int kMaxSide = 300000;
constexpr const char* kFitEvent = "3caa3434-cb67-11d1-bc43-0060b0a13dc4"; // script Adapter l'image
constexpr const char* kOwnEvent = "imagineCommand"; // étape propre à Imagine, dans un .atn

void require(bool ok)
{
    if (!ok) throw PsdError(translate("core", "Fichier d'actions illisible."));
}

// ---------- fichier ----------

struct Item {
    bool enabled = true, dialog = false;
    std::string event; // code de quatre lettres ou nom
    bool code = false;
    std::string label; // nom montré par Photoshop
    std::optional<Descriptor> descriptor;
    Bytes raw; // l'étape entière, en version 16
};

bool validUtf8(std::string_view s)
{
    for (size_t i = 0; i < s.size();) {
        const auto c = static_cast<uint8_t>(s[i]);
        const size_t n = c < 0x80 ? 1 : c >= 0xc2 && c < 0xe0 ? 2 : c >= 0xe0 && c < 0xf0 ? 3 : c >= 0xf0 && c < 0xf5 ? 4 : 0;
        if (!n || i + n > s.size()) return false;
        for (size_t k = 1; k < n; ++k)
            if ((static_cast<uint8_t>(s[i + k]) & 0xc0) != 0x80) return false;
        i += n;
    }
    return true;
}

// Noms sur 8 bits : UTF-8, sinon la page de code de l'ordinateur, que le fichier ne dit pas ; Latin-1 à défaut
std::string text8(View bytes)
{
    const std::string s(bytes.begin(), bytes.end());
    if (validUtf8(s)) return s;
    std::string out;
    for (const uint8_t c : bytes) {
        if (c < 0x80) out += static_cast<char>(c);
        else out += static_cast<char>(0xc0 | c >> 6), out += static_cast<char>(0x80 | (c & 0x3f));
    }
    return out;
}

std::string clip(std::string s)
{
    if (s.size() <= kMaxName) return s;
    size_t n = kMaxName;
    while (n && (static_cast<uint8_t>(s[n]) & 0xc0) == 0x80) --n;
    s.resize(n);
    return s;
}

// Descripteurs de la version 12 : codes de quatre lettres seuls, ni nom ni classe à la racine
struct Legacy {
    Reader& r;
    void id(Writer& w) const
    {
        w.u32(0);
        w.tag(r.tag());
    }
    // La référence, réécrite comme en version 16
    Value reference() const
    {
        Writer w;
        const size_t n = r.count(r.u32(), 8);
        w.u32(static_cast<uint32_t>(n));
        for (size_t i = 0; i < n; ++i) {
            const std::string kind = r.tag();
            w.tag(kind);
            writeUnicode(w, "", true);
            id(w);
            if (kind == "prop") id(w);
            else if (kind == "Enmr") id(w), id(w);
            else if (kind == "rele" || kind == "Idnt" || kind == "indx") w.u32(r.u32());
            else if (kind == "name") writeUnicode(w, readUnicode(r), true);
            else require(kind == "Clss");
        }
        Value v;
        v.type = Value::Type::Reference;
        v.raw = std::move(w.out);
        return v;
    }
    Descriptor items(std::string classId, int depth) const
    {
        require(depth <= kMaxDepth);
        Descriptor d(std::move(classId));
        const size_t n = r.count(r.u32(), 9);
        for (size_t i = 0; i < n; ++i) {
            std::string key = r.tag();
            d.items.emplace_back(std::move(key), value(depth + 1));
        }
        return d;
    }
    Value value(int depth) const
    {
        require(depth <= kMaxDepth);
        using T = Value::Type;
        const std::string t = r.tag();
        Value v;
        if (t == "obj ") return reference();
        if (t == "Objc" || t == "GlbO") {
            v.type = t == "Objc" ? T::Object : T::GlobalObject;
            std::string cls = r.tag();
            v.object.push_back(items(std::move(cls), depth + 1));
        } else if (t == "VlLs") {
            v.type = T::List;
            const size_t n = r.count(r.u32(), 4);
            for (size_t i = 0; i < n; ++i) v.list.push_back(value(depth + 1));
        } else if (t == "doub") v.type = T::Double, v.number = r.f64();
        else if (t == "UntF") v.type = T::Unit, v.text = r.tag(), v.number = r.f64();
        else if (t == "UnFl") {
            v.type = T::Units;
            v.text = r.tag();
            v.numbers.resize(r.count(r.u32(), 8));
            for (double& x : v.numbers) x = r.f64();
        } else if (t == "TEXT") v.type = T::Text, v.text = readUnicode(r);
        else if (t == "enum") v.type = T::Enum, v.text = r.tag(), v.id = r.tag();
        else if (t == "long") v.type = T::Integer, v.number = r.i32();
        else if (t == "comp") v.type = T::Large, v.large = static_cast<int64_t>(r.u64()), v.number = static_cast<double>(v.large);
        else if (t == "bool") v.type = T::Boolean, v.number = r.u8() != 0;
        else if (t == "type" || t == "GlbC") v.type = t == "type" ? T::Class : T::GlobalClass, v.id = r.tag();
        else if (t == "alis" || t == "Pth " || t == "tdta") {
            v.type = t == "alis" ? T::Alias : t == "Pth " ? T::Path : T::Raw;
            const View b = r.bytes(r.u32());
            v.raw.assign(b.begin(), b.end());
        } else if (t == "ObAr") {
            v.type = T::ObjectArray;
            std::string cls = r.tag();
            v.large = r.u32();
            v.object.push_back(items(std::move(cls), depth + 1));
        } else require(false);
        return v;
    }
};

Item readItem(Reader& r, bool legacy)
{
    Item it;
    const View from = r.rest();
    const size_t start = r.pos();
    r.u8(); // développée dans le panneau
    it.enabled = r.u8() != 0;
    it.dialog = r.u8() != 0;
    r.u8();
    const std::string kind = r.tag();
    require(kind == "long" || kind == "TEXT");
    it.code = kind == "long";
    if (it.code) it.event = r.tag();
    else {
        const View name = r.bytes(r.u32());
        it.event.assign(name.begin(), name.end());
    }
    it.label = text8(r.bytes(r.u32()));
    const int32_t has = r.i32();
    require(has == 0 || has == -1);
    const size_t head = r.pos() - start;
    if (has) it.descriptor = legacy ? Legacy{r}.items("null", 0) : readDescriptor(r);
    if (legacy && has) {
        Writer w;
        w.bytes(from.first(head));
        writeDescriptor(w, *it.descriptor);
        it.raw = std::move(w.out);
    } else {
        const View b = from.first(r.pos() - start);
        it.raw.assign(b.begin(), b.end());
    }
    // Le nom de classe est en Unicode : c'est celui qui garde les accents
    if (it.descriptor && !it.descriptor->name.empty()) it.label = it.descriptor->name;
    if (it.label.empty()) it.label = text8(View(reinterpret_cast<const uint8_t*>(it.event.data()), it.event.size()));
    it.label = clip(std::move(it.label));
    return it;
}

// ---------- références ----------

struct Ref {
    std::string kind, classId, type, value; // « Enmr » : type et valeur ; « prop », « name » : value est la propriété, le nom
};

std::string refId(Reader& r)
{
    const uint32_t n = r.u32();
    const View v = r.bytes(n ? n : 4);
    return std::string(v.begin(), v.end());
}

// La référence d'une clé quand elle n'a qu'un élément
std::optional<Ref> refOf(const Descriptor& d, std::string_view key)
{
    const Value* v = d.get(key);
    if (!v || v->type != Value::Type::Reference) return std::nullopt;
    try {
        Reader r(v->raw);
        if (r.u32() != 1) return std::nullopt;
        Ref out;
        out.kind = r.tag();
        readUnicode(r);
        out.classId = refId(r);
        if (out.kind == "Enmr") out.type = refId(r), out.value = refId(r);
        else if (out.kind == "prop") out.value = refId(r);
        else if (out.kind == "name") out.value = readUnicode(r);
        return out;
    } catch (const PsdError&) {
        return std::nullopt;
    }
}

Value enumRef(const char* classId, const char* type, const char* value)
{
    Writer w;
    w.u32(1);
    w.tag("Enmr");
    writeUnicode(w, "", true);
    for (const char* id : {classId, type, value}) w.u32(0), w.tag(id);
    Value v;
    v.type = Value::Type::Reference;
    v.raw = std::move(w.out);
    return v;
}
Value targetRef(const char* classId) { return enumRef(classId, "Ordn", "Trgt"); }

bool is(const std::optional<Ref>& r, std::string_view classId, std::string_view value = "Trgt")
{
    return r && r->kind == "Enmr" && r->classId == classId && r->value == value;
}

// Rien d'autre que ces clés ; LyrI, les numéros des calques le jour de l'enregistrement, ne dit rien ailleurs
bool only(const Descriptor& d, std::initializer_list<std::string_view> keys)
{
    return std::ranges::all_of(d.items, [&](const auto& item) { return item.first == "LyrI" || std::ranges::find(keys, item.first) != keys.end(); });
}

// ---------- évènements sans réglage ----------

struct Plain {
    const char* code;
    const char* name;
    const char* label;
    const char* command;
    bool target = false; // Photoshop y joint le calque actif
};
constexpr Plain kPlain[] = {
    {"Invr", "invert", "Invert", "image.adjustments.invert"},
    {"Dstt", "desaturate", "Desaturate", "image.adjustments.desaturate"},
    {"Eqlz", "equalize", "Equalize", "image.adjustments.equalize"},
    {"", "autoColor", "Auto Color", "image.autoColor"},
    {"Invs", "inverse", "Inverse", "select.inverse"},
    {"Grow", "grow", "Grow", "select.grow"},
    {"Smlr", "similar", "Similar", "select.similar"},
    {"", "selectAllLayers", "Select All Layers", "select.allLayers", true},
    {"", "selectNoLayers", "Deselect Layers", "select.deselectLayers", true},
    {"copy", "copyEvent", "Copy", "edit.copy"},
    {"cut ", "cut", "Cut", "edit.cut"},
    {"CpyM", "copyMerged", "Copy Merged", "edit.copyMerged"},
    {"PstI", "pasteInto", "Paste Into", "edit.pasteSpecial.pasteInto"},
    {"PstO", "pasteOutside", "Paste Outside", "edit.pasteSpecial.pasteOutside"},
    {"FltI", "flattenImage", "Flatten Image", "layer.flattenImage"},
    {"MrgV", "mergeVisible", "Merge Visible", "layer.mergeVisible"},
    {"Mrg2", "mergeLayersNew", "Merge Layers", "layer.mergeLayers"},
    {"MrgL", "mergeLayers", "Merge Layers", "layer.mergeLayers"},
    {"CpTL", "copyToLayer", "Layer Via Copy", "layer.new.layerViaCopy"},
    {"CtTL", "cutToLayer", "Layer Via Cut", "layer.new.layerViaCut"},
    {"", "ungroupLayersEvent", "Ungroup Layers", "layer.ungroupLayers", true},
    {"", "copyEffects", "Copy Layer Style", "layer.layerStyle.copyLayerStyle", true},
    {"", "pasteEffects", "Paste Layer Style", "layer.layerStyle.pasteLayerStyle", true},
    {"", "disableLayerStyle", "Clear Layer Style", "layer.layerStyle.clear", true},
    {"", "rasterizeTypeLayer", "Rasterize Type Layer", "layer.rasterize.type"},
    {"", "rasterizeAll", "Rasterize All Layers", "layer.rasterize.allLayers", true},
    {"", "newPlacedLayer", "Convert to Smart Object", "layer.smartObjects.convertToSmartObject"},
    {"", "placedLayerMakeCopy", "New Smart Object via Copy", "layer.smartObjects.newSmartObjectViaCopy", true},
    {"", "placedLayerConvertToLayers", "Convert to Layers", "layer.smartObjects.convertToLayers", true},
    {"", "reverse", "Reverse", "layer.arrange.reverse", true},
    {"", "selectLinkedLayers", "Select Linked Layers", "layer.selectLinkedLayers", true},
    {"RmvB", "removeBlackMatte", "Remove Black Matte", "layer.matting.removeBlackMatte"},
    {"RmvW", "removeWhiteMatte", "Remove White Matte", "layer.matting.removeWhiteMatte"},
    {"RvlA", "revealAll", "Reveal All", "image.revealAll"},
    {"Rvrt", "revert", "Revert", "file.revert"},
    {"save", "save", "Save", "file.save"},
    {"NTSC", "NTSC", "NTSC Colors", "filter.video.ntscColors"},
};

// Les noms des évènements dont le code est aussi la classe d'un filtre ou d'un réglage, ou lu plus bas
constexpr std::pair<const char*, const char*> kNames[] = {
    {"GsnB", "gaussianBlur"}, {"MtnB", "motionBlur"}, {"SmrB", "smartBlur"}, {"RdlB", "radialBlur"}, {"UnsM", "unsharpMask"},
    {"AdNs", "addNoise"}, {"Mdn ", "median"}, {"DstS", "dustAndScratches"}, {"HghP", "highPass"}, {"Mxm ", "maximum"},
    {"Mnm ", "minimum"}, {"Ofst", "offset"}, {"Msc ", "mosaic"}, {"Mztn", "mezzotint"}, {"ClrH", "colorHalftone"},
    {"Crst", "crystallize"}, {"Pntl", "pointillize"}, {"Embs", "emboss"}, {"Dfs ", "diffuse"}, {"TrcC", "traceContour"},
    {"Wnd ", "wind"}, {"Extr", "extrude"}, {"Tls ", "tiles"}, {"Pnch", "pinch"}, {"Twrl", "twirl"}, {"Rple", "ripple"},
    {"Sphr", "spherize"}, {"Plr ", "polar"}, {"ZgZg", "zigZag"}, {"Wave", "wave"}, {"Clds", "clouds"}, {"DfrC", "differenceClouds"},
    {"Blr ", "blur"}, {"BlrM", "blurMore"}, {"Dspc", "despeckle"}, {"FndE", "findEdges"}, {"Fct ", "facet"}, {"Frgm", "fragment"},
    {"Shrp", "sharpen"}, {"ShrM", "sharpenMore"}, {"ShrE", "sharpenEdges"}, {"Slrz", "solarize"}, {"Cstm", "custom"},
    {"Lvls", "levels"}, {"Crvs", "curves"}, {"HStr", "hueSaturation"}, {"BrgC", "brightnessEvent"}, {"Thrs", "thresholdClassEvent"},
    {"Pstr", "posterize"}, {"ClrB", "colorBalance"}, {"Exps", "exposure"}, {"PhtF", "photoFilter"}, {"BanW", "blackAndWhite"},
    {"ChnM", "channelMixer"}, {"SlcC", "selectiveColor"},
    {"Stop", "stop"}, {"past", "paste"}, {"Dlt ", "delete"}, {"Dplc", "duplicate"}, {"Mk  ", "make"}, {"setd", "set"}, {"slct", "select"},
    {"move", "move"}, {"Rtte", "rotateEventEnum"}, {"Flip", "flip"}, {"Algn", "align"}, {"Dstr", "distribute"}, {"CnvM", "convertMode"},
    {"Prge", "purge"}, {"Rset", "reset"}, {"GrpL", "groupEvent"}, {"Ungr", "ungroup"}, {"Fthr", "feather"}, {"Cntc", "contract"},
    {"Expn", "expand"}, {"Smth", "smoothness"}, {"Brdr", "border"}, {"ImgS", "imageSize"}, {"CnvS", "canvasSize"},
    {"Fl  ", "fill"}, {"Hd  ", "hide"}, {"Shw ", "show"}, {"Exch", "exchange"},
};

std::string codeOf(const Item& it)
{
    if (it.code) return it.event;
    for (const auto& [code, name] : kNames)
        if (it.event == name) return code;
    return it.event;
}

// ---------- réglages ----------

double num(const Descriptor& d, const char* key, double fallback) { return d.number(key).value_or(fallback); }

bool finite(const Descriptor& d)
{
    return std::ranges::all_of(d.items, [](const auto& item) { return !item.second.isNumber() || std::isfinite(item.second.number); });
}

constexpr std::pair<Adjustment::Kind, const char*> kAdjustments[] = {
    {Adjustment::Kind::Levels, "Lvls"},         {Adjustment::Kind::Curves, "Crvs"},       {Adjustment::Kind::HueSaturation, "HStr"},
    {Adjustment::Kind::BrightnessContrast, "BrgC"}, {Adjustment::Kind::Threshold, "Thrs"},    {Adjustment::Kind::Posterize, "Pstr"},
    {Adjustment::Kind::ColorBalance, "ClrB"},   {Adjustment::Kind::Vibrance, "vibrance"}, {Adjustment::Kind::Exposure, "Exps"},
    {Adjustment::Kind::PhotoFilter, "PhtF"},    {Adjustment::Kind::BlackWhite, "BanW"},   {Adjustment::Kind::ChannelMixer, "ChnM"},
    {Adjustment::Kind::SelectiveColor, "SlcC"},
};
constexpr std::pair<const char*, const char*> kAdjustmentCommands[] = {
    {"Lvls", "levels"},       {"Crvs", "curves"},   {"HStr", "hueSaturation"}, {"BrgC", "brightnessContrast"}, {"Thrs", "threshold"},
    {"Pstr", "posterize"},    {"ClrB", "colorBalance"}, {"vibrance", "vibrance"}, {"Exps", "exposure"},           {"PhtF", "photoFilter"},
    {"BanW", "blackWhite"},   {"ChnM", "channelMixer"}, {"SlcC", "selectiveColor"},
};
constexpr const char* kTones[] = {"ShdL", "MdtL", "HghL"};
constexpr const char* kInks[] = {"Rd  ", "Yllw", "Grn ", "Cyn ", "Bl  ", "Mgnt"};
constexpr const char* kRgb[] = {"Rd  ", "Grn ", "Bl  "};
constexpr const char* kRanges[] = {"Rds ", "Ylws", "Grns", "Cyns", "Bls ", "Mgnt", "Whts", "Ntrl", "Blks"};
constexpr const char* kCmyk[] = {"Cyn ", "Mgnt", "Yllw", "Blck"};

std::optional<Adjustment> adjustmentFrom(const std::string& cls, Descriptor d)
{
    if (!finite(d)) return std::nullopt;
    if (cls == "Lvls" || cls == "Crvs" || cls == "HStr") {
        d.classId = cls;
        return toneAdjustment(d);
    }
    const auto within = [](double v, double lo, double hi) { return static_cast<float>(std::clamp(v, lo, hi)); };
    Adjustment a;
    if (cls == "BrgC") {
        a.kind = Adjustment::Kind::BrightnessContrast;
        a.legacy = d.flag("useLegacy", false);
        a.brightness = a.legacy ? within(num(d, "Brgh", 0), -100, 100) : within(num(d, "Brgh", 0), -150, 150);
        a.contrast = a.legacy ? within(num(d, "Cntr", 0), -100, 100) : within(num(d, "Cntr", 0), -50, 100);
    } else if (cls == "Thrs") {
        a.kind = Adjustment::Kind::Threshold;
        a.threshold = static_cast<int>(within(num(d, "Lvl ", 128), 1, 255));
    } else if (cls == "Pstr") {
        a.kind = Adjustment::Kind::Posterize;
        a.levels = static_cast<int>(within(num(d, "Lvls", 4), 2, 255));
    } else if (cls == "ClrB") {
        a.kind = Adjustment::Kind::ColorBalance;
        for (size_t t = 0; t < 3; ++t) {
            const auto* l = d.list(kTones[t]);
            if (!l) continue;
            if (l->size() != 3) return std::nullopt;
            for (size_t k = 0; k < 3; ++k) {
                if (!(*l)[k].isNumber()) return std::nullopt;
                a.balance[t][k] = within((*l)[k].number, -100, 100);
            }
        }
        a.preserveLuminosity = d.flag("PrsL", false); // absente, elle est éteinte (mesuré par PhotoCraft)
    } else if (cls == "vibrance") {
        if (num(d, "temperature", 0) != 0 || num(d, "tint", 0) != 0) return std::nullopt;
        a.kind = Adjustment::Kind::Vibrance;
        a.vibrance = within(num(d, "vibrance", 0), -100, 100);
        a.vibranceSaturation = within(num(d, "Strt", 0), -100, 100);
    } else if (cls == "Exps") {
        a.kind = Adjustment::Kind::Exposure;
        a.exposure = within(num(d, "Exps", 0), -20, 20);
        a.offset = within(num(d, "Ofst", 0), -0.5, 0.5);
        a.gamma = within(num(d, "gammaCorrection", 1), 0.01, 9.99);
    } else if (cls == "PhtF") {
        a.kind = Adjustment::Kind::PhotoFilter;
        if (const auto* c = d.obj("Clr ")) {
            const auto rgb = colorFromDesc(*c, nullptr);
            if (!rgb) return std::nullopt;
            a.filterColor = *rgb;
        }
        a.density = within(num(d, "Dnst", 25), 1, 100) / 100;
        a.preserveLuminosity = d.flag("PrsL", true);
    } else if (cls == "BanW") {
        a.kind = Adjustment::Kind::BlackWhite;
        for (size_t k = 0; k < 6; ++k) a.bwWeights[k] = within(num(d, kInks[k], a.bwWeights[k]), -200, 300);
        a.bwTint = d.flag("useTint", false);
        if (const auto* c = d.obj("tintColor")) {
            const auto rgb = colorFromDesc(*c, nullptr);
            if (!rgb) return std::nullopt;
            a.tintColor = *rgb;
        }
    } else if (cls == "ChnM") {
        a.kind = Adjustment::Kind::ChannelMixer;
        a.monochrome = d.flag("Mnch", false);
        const auto row = [&](const Descriptor& e, std::array<float, 4>& out) {
            for (size_t k = 0; k < 3; ++k) out[k] = within(num(e, kRgb[k], 0), -200, 200) / 100;
            out[3] = within(num(e, "Cnst", 0), -200, 200) / 100;
        };
        if (a.monochrome) {
            const auto* e = d.obj("Gry ");
            if (!e) return std::nullopt;
            row(*e, a.mixer[0]);
            a.mixer[1] = a.mixer[2] = a.mixer[0];
        } else
            for (size_t k = 0; k < 3; ++k)
                if (const auto* e = d.obj(kRgb[k])) row(*e, a.mixer[k]);
        for (const char* key : {"Cyn ", "Mgnt", "Yllw", "Blck", "Lght"})
            if (d.get(key)) return std::nullopt; // couches d'un autre mode
    } else if (cls == "SlcC") {
        a.kind = Adjustment::Kind::SelectiveColor;
        a.relative = d.enumValue("Mthd") != "Absl";
        if (const auto* list = d.list("ClrC"))
            for (const Value& v : *list) {
                const auto* e = v.desc();
                if (!e) return std::nullopt;
                std::string range = e->enumValue("Clrs");
                if (range == "Yllw") range = "Ylws";
                const auto at = std::ranges::find(kRanges, range);
                if (at == std::end(kRanges)) return std::nullopt;
                for (size_t k = 0; k < 4; ++k) a.selective[static_cast<size_t>(at - std::begin(kRanges))][k] = within(num(*e, kCmyk[k], 0), -100, 100);
            }
    } else return std::nullopt;
    return a;
}

std::optional<Descriptor> adjustmentTo(const Adjustment& a)
{
    using K = Adjustment::Kind;
    const auto whole = [](double v) { return Value::integer(static_cast<int32_t>(std::lround(v))); };
    const auto percent = [](double v) { return Value::unit("#Prc", v); };
    Descriptor d;
    switch (a.kind) {
    case K::Levels:
    case K::Curves:
    case K::HueSaturation: return toneDescriptor(a);
    case K::BrightnessContrast: d.with("Brgh", whole(a.brightness)).with("Cntr", whole(a.contrast)).with("useLegacy", Value::boolean(a.legacy)); break;
    case K::Threshold: d.with("Lvl ", whole(a.threshold)); break;
    case K::Posterize: d.with("Lvls", whole(a.levels)); break;
    case K::ColorBalance:
        for (size_t t = 0; t < 3; ++t) d.with(kTones[t], Value::listOf({whole(a.balance[t][0]), whole(a.balance[t][1]), whole(a.balance[t][2])}));
        d.with("PrsL", Value::boolean(a.preserveLuminosity));
        break;
    case K::Vibrance: d.with("vibrance", whole(a.vibrance)).with("Strt", whole(a.vibranceSaturation)); break;
    case K::Exposure: d.with("Exps", Value::dbl(a.exposure)).with("Ofst", Value::dbl(a.offset)).with("gammaCorrection", Value::dbl(a.gamma)); break;
    case K::PhotoFilter: d.with("Clr ", Value::obj(colorToDesc(a.filterColor))).with("Dnst", whole(a.density * 100)).with("PrsL", Value::boolean(a.preserveLuminosity)); break;
    case K::BlackWhite:
        for (size_t k = 0; k < 6; ++k) d.with(kInks[k], whole(a.bwWeights[k]));
        d.with("useTint", Value::boolean(a.bwTint)).with("tintColor", Value::obj(colorToDesc(a.tintColor)));
        break;
    case K::ChannelMixer: {
        if (a.toneSpace != Adjustment::ToneSpace::Rgb) return std::nullopt;
        const auto row = [&](const std::array<float, 4>& m) {
            Descriptor e("ChMx");
            for (size_t k = 0; k < 3; ++k) e.with(kRgb[k], percent(std::round(m[k] * 100)));
            return Value::obj(std::move(e.with("Cnst", percent(std::round(m[3] * 100)))));
        };
        if (a.monochrome) d.with("Gry ", row(a.mixer[0]));
        else
            for (size_t k = 0; k < 3; ++k) d.with(kRgb[k], row(a.mixer[k]));
        d.with("Mnch", Value::boolean(a.monochrome));
        break;
    }
    case K::SelectiveColor: {
        std::vector<Value> list;
        for (size_t i = 0; i < 9; ++i) {
            if (std::ranges::all_of(a.selective[i], [](float v) { return v == 0; })) continue;
            Descriptor e("ClrC");
            e.with("Clrs", Value::enumeration("Clrs", kRanges[i]));
            for (size_t k = 0; k < 4; ++k) e.with(kCmyk[k], percent(a.selective[i][k]));
            list.push_back(Value::obj(std::move(e)));
        }
        d.with("Mthd", Value::enumeration("CrcM", a.relative ? "Rltv" : "Absl")).with("ClrC", Value::listOf(std::move(list)));
        break;
    }
    default: return std::nullopt;
    }
    return d;
}

const char* adjustmentCommand(const std::string& cls)
{
    for (const auto& [c, command] : kAdjustmentCommands)
        if (cls == c) return command;
    return nullptr;
}

// ---------- évènement → étape ----------

constexpr std::pair<const char*, const char*> kEdges[] = {
    {"AdLf", "leftEdges"}, {"AdCH", "horizontalCenters"}, {"AdRg", "rightEdges"},
    {"AdTp", "topEdges"},  {"AdCV", "verticalCenters"},   {"AdBt", "bottomEdges"},
};
constexpr std::pair<const char*, const char*> kModes[] = {
    {"RGBM", "rgb"}, {"RGBC", "rgb"}, {"Grys", "grayscale"}, {"CMYM", "cmyk"}, {"CMYC", "cmyk"}, {"ECMY", "cmyk"}, {"LbCM", "lab"}, {"LbCl", "lab"}, {"Mltc", "multichannel"},
};
constexpr std::pair<const char*, const char*> kMasks[] = {
    {"RvlA", "revealAll"}, {"HdAl", "hideAll"}, {"RvlS", "revealSelection"}, {"HdSl", "hideSelection"},
};
constexpr std::pair<const char*, const char*> kPurges[] = {{"Al  ", "all"}, {"Clpb", "clipboard"}, {"Hsty", "histories"}, {"Undo", "undo"}};
constexpr std::pair<const char*, const char*> kOrders[] = {
    {"Frnt", "bringToFront"}, {"Back", "sendToBack"}, {"Nxt ", "bringForward"}, {"Prvs", "sendBackward"},
    {"Frwr", "bringForward"}, {"Bckw", "sendBackward"}, // anciennes versions de Photoshop
};
// Sélection › Modifier : la clé et l'unité de la valeur
struct Modify {
    const char* code;
    const char* key;
    const char* command;
    const char* label;
};
constexpr Modify kModify[] = {
    {"Fthr", "Rds ", "select.modify.feather", "Feather"}, {"Cntc", "By  ", "select.modify.contract", "Contract"},
    {"Expn", "By  ", "select.modify.expand", "Expand"},   {"Smth", "Rds ", "select.modify.smooth", "Smooth"},
    {"Brdr", "Wdth", "select.modify.border", "Border"},
};

template<size_t N> const char* lookup(const std::pair<const char*, const char*> (&table)[N], std::string_view key)
{
    for (const auto& [k, v] : table)
        if (key == k) return v;
    return nullptr;
}
template<size_t N> const char* lookupBack(const std::pair<const char*, const char*> (&table)[N], std::string_view value)
{
    for (const auto& [k, v] : table)
        if (value == v) return k;
    return nullptr;
}

struct Mapped {
    std::optional<ActionStep> step;
    bool harmless = false; // sans effet sur le document : l'étape est gardée éteinte
};

ActionStep stepOf(std::string command, std::vector<std::string> values = {}, bool dialog = false)
{
    ActionStep s;
    s.command = std::move(command);
    s.values = std::move(values);
    s.hasDialog = dialog;
    return s;
}

std::string numberText(double v)
{
    char b[32];
    const auto r = std::to_chars(b, b + sizeof b, v);
    return std::string(b, r.ptr);
}

const Value* enumOf(const Descriptor& d, const char* key)
{
    const Value* v = d.get(key);
    return v && v->type == Value::Type::Enum ? v : nullptr;
}

// L'étape garde l'évènement de Photoshop et le joue
Mapped playable(const Op& o) { return {stepOf(kActionPhotoshopStep, {value(o)})}; }

int modeOf(const Descriptor& d, int absent)
{
    const std::string id = d.enumValue("Md  ");
    if (id.empty()) return d.get("Md  ") ? -2 : absent;
    const auto m = blendFromId(id);
    return m ? static_cast<int>(*m) : -2;
}

Mapped makeStep(const Descriptor& d)
{
    if (const Value* fresh = d.get("Nw  ")) { // masque de fusion
        if (fresh->type != Value::Type::Class || fresh->id != "Chnl" || !is(refOf(d, "At  "), "Chnl", "Msk ") || !only(d, {"Nw  ", "At  ", "Usng"})) return {};
        const char* how = lookup(kMasks, d.enumValue("Usng"));
        return how ? Mapped{stepOf(std::string("layer.layerMask.") + how)} : Mapped{};
    }
    const auto r = refOf(d, "null");
    if (!r || r->kind != "Clss") return {};
    const Descriptor* with = d.obj("Usng");
    const auto name = [](const Descriptor* from) {
        std::vector<std::string> v;
        if (const auto n = from ? from->text("Nm  ") : std::nullopt) v.push_back("l:" + *n);
        return v;
    };
    if (r->classId == "Lyr ") {
        if (!only(d, {"null", "Usng"}) || (with && !only(*with, {"Nm  "}))) return {};
        return {stepOf("layer.new.layer", name(with), true)};
    }
    if (r->classId == "layerSection") {
        if (!only(d, {"null", "Usng", "Nm  ", "layerSectionStart", "layerSectionEnd", "From"}) || (with && !only(*with, {"Nm  "}))) return {};
        if (d.get("From")) return is(refOf(d, "From"), "Lyr ") && !with && !d.get("Nm  ") ? Mapped{stepOf("layer.groupLayers")} : Mapped{};
        return {stepOf("layer.new.group", name(with ? with : &d), true)};
    }
    if (r->classId == "SnpS") {
        const std::string from = d.enumValue("Usng");
        const int what = from.empty() || from == "FllD" ? 0 : from == "MrgL" ? 1 : from == "CrnL" ? 2 : -1;
        if (what < 0 || !only(d, {"null", "From", "Usng", "Nm  "})) return {};
        return playable({.kind = Op::Kind::Snapshot, .v = {double(what)}, .text = d.text("Nm  ").value_or("")});
    }
    if (r->classId == "AdjL" && with && only(d, {"null", "Usng", "_options"}) && only(*with, {"Type", "Nm  "})) {
        const Value* type = with->get("Type");
        const bool plain = type && type->type == Value::Type::Class;
        const Descriptor* t = type ? type->desc() : nullptr;
        if (!plain && !t) return {};
        const std::string cls = plain ? type->id : t->classId;
        const auto named = [&](const Adjustment& adj) {
            std::vector<std::string> v{smartAdjustmentValue(adj)};
            for (std::string& n : name(with)) v.push_back(std::move(n));
            return v;
        };
        if (cls == "Invr") return {stepOf("layer.newAdjustmentLayer.invert", named({.kind = Adjustment::Kind::Invert}))};
        const char* command = adjustmentCommand(cls);
        if (!command) return {};
        std::optional<Adjustment> a;
        if (plain || t->enumValue("presetKind") == "presetKindDefault") {
            const auto at = std::ranges::find(kAdjustments, cls, [](const auto& p) { return std::string_view(p.second); });
            a = Adjustment{.kind = at->first};
        } else a = adjustmentFrom(cls, *t);
        return a ? Mapped{stepOf(std::string("layer.newAdjustmentLayer.") + command, named(*a))} : Mapped{};
    }
    return {};
}

Mapped setStep(const Descriptor& d)
{
    const auto r = refOf(d, "null");
    if (!r || !only(d, {"null", "T   "})) return {};
    const Descriptor* to = d.obj("T   ");
    if (is(r, "Lyr ") && to) {
        const int mode = modeOf(*to, -1);
        const double opacity = num(*to, "Opct", -1);
        const std::string name = to->text("Nm  ").value_or("");
        if (!only(*to, {"Nm  ", "Opct", "Md  "}) || mode < -1 || !std::isfinite(opacity) || opacity > 100) return {};
        if (mode < 0 && opacity < 0 && name.empty()) return {};
        return playable({.kind = Op::Kind::SetLayer, .v = {opacity, double(mode)}, .text = name});
    }
    if (is(r, "AdjL") && to && adjustmentCommand(to->classId)) {
        const auto a = adjustmentFrom(to->classId, *to);
        return a ? playable({.kind = Op::Kind::SetAdjustment, .text = smartAdjustmentValue(*a)}) : Mapped{};
    }
    if (r->kind != "prop") return {};
    if (r->classId == "Clr " && (r->value == "FrgC" || r->value == "BckC") && to) {
        const auto rgb = colorFromDesc(*to, nullptr);
        if (!rgb || !std::ranges::all_of(*rgb, [](float c) { return std::isfinite(c); })) return {};
        return playable({.kind = Op::Kind::Color, .v = {r->value == "BckC" ? 1.0 : 0.0, (*rgb)[0], (*rgb)[1], (*rgb)[2]}});
    }
    if (r->classId == "Chnl" && r->value == "fsel" && to && (to->classId == "Rctn" || to->classId == "Elps")) {
        Op o{.kind = Op::Kind::Select};
        o.v[0] = to->classId == "Elps";
        size_t k = 1;
        for (const char* key : {"Top ", "Left", "Btom", "Rght"}) {
            const Value* v = to->get(key);
            if (!v || v->type != Value::Type::Unit || (v->text != "#Pxl" && v->text != "#Prc") || !std::isfinite(v->number)) return {};
            const double percent = v->text == "#Prc";
            if (k > 1 && percent != o.v[5]) return {};
            o.v[5] = percent;
            o.v[k++] = v->number;
        }
        return only(*to, {"Top ", "Left", "Btom", "Rght"}) ? playable(o) : Mapped{};
    }
    if (r->classId == "Chnl" && r->value == "fsel") {
        const Value* how = enumOf(d, "T   ");
        if (!how || how->text != "Ordn") return {};
        const char* what = how->id == "Al  " ? "select.all" : how->id == "None" ? "select.deselect" : how->id == "Prvs" ? "select.reselect" : nullptr;
        return what ? Mapped{stepOf(what)} : Mapped{};
    }
    if (r->classId == "Lyr " && r->value == "Bckg") { // Calque › Nouveau › Calque d'après l'arrière-plan
        const Descriptor* t = d.obj("T   ");
        if (!t || !only(*t, {"Nm  ", "Opct", "Md  "}) || num(*t, "Opct", 100) != 100) return {};
        if (const std::string mode = t->enumValue("Md  "); !mode.empty() && mode != "Nrml") return {};
        std::vector<std::string> values;
        if (const auto n = t->text("Nm  ")) values.push_back("l:" + *n);
        return {stepOf("layer.new.layerFromBackground", std::move(values), true)};
    }
    return {};
}

std::optional<ImageSize> imageSizeFrom(const Descriptor& d)
{
    if (!only(d, {"Wdth", "Hght", "Rslt", "Intr", "scaleStyles", "CnsP", "preserveDetailsNoiseReduction"}) || !finite(d)) return std::nullopt;
    if (const Value* v = d.get("scaleStyles"); v && v->type != Value::Type::Boolean) return std::nullopt;
    ImageSize s;
    s.scaleStyles = d.flag("scaleStyles", false); // absent : les styles gardent leurs tailles
    bool any = false;
    for (const auto& [key, side] : {std::pair{"Wdth", &s.width}, std::pair{"Hght", &s.height}}) {
        const Value* v = d.get(key);
        if (!v) continue;
        if (v->type != Value::Type::Unit || (v->text != "#Pxl" && v->text != "#Prc") || !(v->number > 0)) return std::nullopt;
        const bool percent = v->text == "#Prc";
        if (any && percent != s.percent) return std::nullopt;
        s.percent = percent;
        *side = v->number;
        any = true;
    }
    if (const Value* v = d.get("Rslt")) {
        if (!v->isNumber() || !(v->number > 0)) return std::nullopt;
        s.resolution = v->number;
    }
    if (d.get("Intr")) {
        static constexpr std::pair<const char*, Resample> methods[] = {
            {"Bcbc", Resample::Bicubic},          {"Blnr", Resample::Bilinear},
            {"Nrst", Resample::Nearest},          {"bicubicSharper", Resample::BicubicSharper},
            {"bicubicSmoother", Resample::BicubicSmoother}, {"bicubicAutomatic", Resample::BicubicAutomatic},
            {"automaticInterpolation", Resample::Automatic}, {"preserveDetailsUpscale", Resample::PreserveDetails},
            {"deepUpscale", Resample::PreserveDetails},
        };
        const std::string how = d.enumValue("Intr");
        const auto at = std::ranges::find(methods, how, [](const auto& m) { return std::string_view(m.first); });
        if (at == std::end(methods)) return std::nullopt;
        s.method = at->second;
    } else if (any) s.method = Resample::Bicubic;
    if (!any && s.resolution <= 0) return std::nullopt;
    return s;
}

std::optional<CanvasSize> canvasSizeFrom(const Descriptor& d)
{
    if (!only(d, {"Wdth", "Hght", "Rltv", "Hrzn", "Vrtc", "canvasExtensionColorType"}) || !finite(d)) return std::nullopt;
    CanvasSize s;
    s.relative = d.flag("Rltv", false);
    for (const auto& [key, side, has] : {std::tuple{"Wdth", &s.width, &s.hasWidth}, std::tuple{"Hght", &s.height, &s.hasHeight}}) {
        const Value* v = d.get(key);
        if (!v) continue;
        if (v->type != Value::Type::Unit || (v->text != "#Pxl" && v->text != "#Prc")) return std::nullopt;
        const bool percent = v->text == "#Prc";
        if ((s.hasWidth && percent != s.percent) || (!s.relative && v->number <= 0)) return std::nullopt;
        s.percent = percent;
        *side = v->number;
        *has = true;
    }
    if (!s.hasWidth && !s.hasHeight) return std::nullopt;
    const std::string h = d.enumValue("Hrzn"), v = d.enumValue("Vrtc");
    // Aucune des deux : en haut à gauche ; une seule : l'autre axe au centre (mesuré par PhotoCraft)
    s.anchorX = h == "Left" ? -1 : h == "Rght" ? 1 : 0;
    s.anchorY = v == "Top " ? -1 : v == "Bttm" ? 1 : 0;
    if (h.empty() && v.empty()) s.anchorX = s.anchorY = -1;
    if ((!h.empty() && s.anchorX == 0 && h != "Cntr") || (!v.empty() && s.anchorY == 0 && v != "Cntr")) return std::nullopt;
    if (const std::string c = d.enumValue("canvasExtensionColorType"); !c.empty()) {
        s.color = c == "Bckg" || c == "BckC" ? 'b' : c == "FrgC" || c == "Frgd" ? 'f' : c == "Wht " ? 'w' : c == "Blck" ? 'k' : c == "Gry " ? 'g' : 0;
        if (!s.color) return std::nullopt;
    }
    return s;
}

Mapped map(const Item& it)
{
    static const Descriptor none;
    const Descriptor& d = it.descriptor ? *it.descriptor : none;
    if (it.event == kOwnEvent) {
        const auto text = d.text("step");
        const auto sets = text ? actionsFromJson(*text) : std::nullopt;
        if (!sets || sets->size() != 1 || sets->front().actions.size() != 1 || sets->front().actions.front().steps.size() != 1) return {};
        ActionStep s = sets->front().actions.front().steps.front();
        s.photoshop.clear();
        return {std::move(s)};
    }
    const std::string code = codeOf(it);
    for (const Plain& p : kPlain) {
        if (it.code ? it.event != p.code : it.event != p.name) continue;
        if (!d.items.empty() && !(p.target && only(d, {"null"}) && (!d.get("null") || is(refOf(d, "null"), "Lyr ")))) return {};
        return {stepOf(p.command)};
    }
    if (code == "Stop") {
        const std::string message = d.text("Msge").value_or("");
        return {stepOf(kActionStopCommand, {d.flag("Cntn", false) ? "1" : "0", message})};
    }
    if (code == "autoCutout" && only(d, {"sampleAllLayers"}) && !d.flag("sampleAllLayers", false)) return {stepOf("select.subject")};
    if (code == "Lvls" && (d.flag("Auto", false) || d.flag("AuCo", false))) return {stepOf(d.flag("Auto", false) ? "image.autoTone" : "image.autoContrast")};
    if (const char* command = adjustmentCommand(code)) {
        // Sans réglage : Photoshop ouvre la boîte
        if (d.items.empty()) {
            ActionStep s = stepOf(std::string("image.adjustments.") + command, {}, true);
            s.dialog = true;
            return {std::move(s)};
        }
        const auto a = adjustmentFrom(code, d);
        return a ? Mapped{stepOf(std::string("image.adjustments.") + command, {smartAdjustmentValue(*a)}, true)} : Mapped{};
    }
    for (const Modify& m : kModify) {
        if (code != m.code) continue;
        const auto v = d.number(m.key);
        if (!v || !std::isfinite(*v) || !only(d, {m.key, "selectionModifyEffectAtCanvasBounds"})) return {};
        return {stepOf(m.command, {"s:" + numberText(*v)}, true)};
    }
    if (code == "past") {
        if (!only(d, {"inPlace", "AntA", "As  "})) return {};
        if (const Value* as = d.get("As  "); as && (as->type != Value::Type::Class || as->id != "Pxel")) return {};
        if (const Value* anti = d.get("AntA"); anti && (anti->type != Value::Type::Enum || anti->id != "Anno")) return {};
        return {stepOf(d.flag("inPlace", false) ? "edit.pasteSpecial.pasteInPlace" : "edit.paste")};
    }
    if (code == "Dlt ") {
        if (d.items.empty()) return {stepOf("edit.clear")};
        const auto r = refOf(d, "null");
        if (is(r, "Lyr ") && only(d, {"null"})) return {stepOf("layer.delete")};
        if ((is(r, "Chnl", "Msk ") || is(r, "Chnl")) && only(d, {"null", "Aply"})) return {stepOf(d.flag("Aply", false) ? "layer.layerMask.apply" : "layer.layerMask.delete")};
        return {{}, r && r->classId == "animationClass"};
    }
    if (code == "Dplc") {
        if (!is(refOf(d, "null"), "Lyr ") || !only(d, {"null", "Nm  ", "Vrsn", "Idnt"})) return {};
        std::vector<std::string> values;
        if (const auto n = d.text("Nm  ")) values.push_back("l:" + *n);
        return {stepOf("layer.duplicate", std::move(values), true)};
    }
    if (code == "GrpL" || code == "Ungr") {
        if (!only(d, {"null"}) || (d.get("null") && !is(refOf(d, "null"), "Lyr "))) return {};
        return {stepOf("layer.createClippingMask", {code == "GrpL" ? kClippingOn : kClippingOff})}; // la commande d'Imagine bascule
    }
    if (code == "Mk  ") return makeStep(d);
    if (code == "setd") return setStep(d);
    if (code == "slct") {
        const auto r = refOf(d, "null");
        if (!r) return {};
        if (r->kind == "Enmr" && r->classId == "HstS" && (r->value == "Prvs" || r->value == "Nxt ")) return {stepOf(r->value == "Prvs" ? "edit.undo" : "edit.redo")};
        if (only(d, {"null", "MkVs"}) && !d.flag("MkVs", false) && r->classId == "Lyr ") {
            if (r->kind == "name") return playable({.kind = Op::Kind::SelectLayer, .v = {Op::Named}, .text = r->value});
            const int pick = r->kind != "Enmr" ? 0 : r->value == "Frnt" ? Op::Front : r->value == "Back" ? Op::Back : r->value == "Frwr" ? Op::Above : r->value == "Bckw" ? Op::Below : 0;
            if (pick) return playable({.kind = Op::Kind::SelectLayer, .v = {double(pick)}});
        }
        // Le choix d'un outil ne change pas le document
        return {{}, (r->kind == "Clss" && r->classId.ends_with("Tool")) || (r->kind == "Clss" && r->classId.ends_with("Tl")) || is(r, "Chnl")};
    }
    if (code == "move") {
        const auto to = refOf(d, "T   ");
        if (!is(refOf(d, "null"), "Lyr ") || !only(d, {"null", "T   ", "Adjs", "Vrsn"}) || !to || to->kind != "Enmr" || to->classId != "Lyr ") return {};
        const char* order = lookup(kOrders, to->value);
        return order ? Mapped{stepOf(std::string("layer.arrange.") + order)} : Mapped{};
    }
    if (code == "Rtte" || code == "Flip") {
        const auto r = refOf(d, "null");
        if (d.get("null") && !is(r, "Lyr ") && !is(r, "Dcmn") && !is(r, "Dcmn", "Frst")) return {};
        const bool layer = r && r->classId == "Lyr ";
        if (code == "Flip") {
            const std::string axis = d.enumValue("Axis");
            if ((axis != "Hrzn" && axis != "Vrtc") || !only(d, {"null", "Axis"})) return {};
            return {stepOf(std::string(layer ? "edit.transform.flip" : "image.imageRotation.flipCanvas") + (axis == "Hrzn" ? "Horizontal" : "Vertical"))};
        }
        const double angle = num(d, "Angl", 0), turn = angle - 360 * std::floor(angle / 360);
        const char* how = std::abs(turn - 90) < 1e-6 ? "90Cw" : std::abs(turn - 180) < 1e-6 ? "180" : std::abs(turn - 270) < 1e-6 ? "90Ccw" : nullptr;
        if (!how || !only(d, {"null", "Angl"})) return {};
        if (layer) return {stepOf(std::string("edit.transform.rotate") + how)};
        return {stepOf(turn < 100 ? "image.imageRotation.90cw" : turn < 200 ? "image.imageRotation.180" : "image.imageRotation.90ccw")};
    }
    if (code == "Algn" || code == "Dstr") {
        const char* edge = lookup(kEdges, d.enumValue("Usng"));
        if (!edge || !is(refOf(d, "null"), "Lyr ") || !only(d, {"null", "Usng", "alignToCanvas"}) || d.flag("alignToCanvas", false)) return {};
        return {stepOf(std::string(code == "Algn" ? "layer.align." : "layer.distribute.") + edge)};
    }
    if (code == "CnvM") {
        if (!only(d, {"T   ", "Dpth", "Fltt", "Mrge", "Rstr"}) || d.flag("Fltt", false) || d.flag("Mrge", false) || d.flag("Rstr", false)) return {};
        if (d.get("Dpth")) {
            const double depth = num(d, "Dpth", 0);
            if (depth != 8 && depth != 16 && depth != 32) return {};
            return {stepOf("image.mode.bits" + std::to_string(static_cast<int>(depth)))};
        }
        const Value* to = d.get("T   ");
        const char* mode = to && (to->type == Value::Type::Enum || to->type == Value::Type::Class) ? lookup(kModes, to->id) : nullptr;
        return mode ? Mapped{stepOf(std::string("image.mode.") + mode)} : Mapped{};
    }
    if (it.event == kFitEvent) { // Fichier › Automatisation › Adapter l'image
        const Value *w = d.get("Wdth"), *h = d.get("Hght"), *limit = d.get("limit");
        if (!only(d, {"Msge", "Wdth", "Hght", "limit"}) || !w || !h || (limit && limit->type != Value::Type::Boolean)) return {};
        for (const Value* v : {w, h})
            if (v->type != Value::Type::Unit || v->text != "#Pxl" || !(v->number >= 1 && v->number <= kMaxSide)) return {};
        return {stepOf("file.automate.fitImage", {"s:" + numberText(std::round(w->number)), "s:" + numberText(std::round(h->number)), d.flag("limit", false) ? "b:1" : "b:0"}, true)};
    }
    if (code == "rasterizeLayer") {
        const std::string what = d.enumValue("What");
        if ((!what.empty() && what != "Type") || !only(d, {"null", "What"}) || (d.get("null") && !is(refOf(d, "null"), "Lyr "))) return {};
        return {stepOf(what.empty() ? "layer.rasterize.layer" : "layer.rasterize.type")};
    }
    if (code == "Fl  ") {
        const std::string what = d.enumValue("Usng");
        const char content = what == "FrgC" ? 'f' : what == "BckC" ? 'b' : what == "Wht " ? 'w' : what == "Blck" ? 'k' : what == "Gry " ? 'g' : 0;
        const int mode = modeOf(d, static_cast<int>(BlendMode::Normal));
        const double opacity = num(d, "Opct", 100);
        if (!content || mode < 0 || !(opacity >= 1 && opacity <= 100) || !only(d, {"Usng", "Opct", "Md  ", "PrsT"})) return {};
        return playable({.kind = Op::Kind::Fill, .v = {double(content), opacity, double(mode), double(d.flag("PrsT", false))}});
    }
    if ((code == "Rset" || code == "Exch") && only(d, {"null"})) {
        const auto r = refOf(d, "null");
        if (r && r->kind == "prop" && r->classId == "Clr " && r->value == "Clrs")
            return playable({.kind = code == "Rset" ? Op::Kind::DefaultColors : Op::Kind::SwapColors});
    }
    if ((code == "Hd  " || code == "Shw ") && only(d, {"null"})) {
        const auto* list = d.list("null");
        Descriptor one;
        if (list && list->size() == 1) one.with("null", list->front());
        if (is(refOf(list ? one : d, "null"), "Lyr ")) return playable({.kind = Op::Kind::ShowLayer, .v = {code == "Shw " ? 1.0 : 0.0}});
        return {};
    }
    if (code == "Prge") {
        const Value* what = enumOf(d, "null");
        const char* purge = what ? lookup(kPurges, what->id) : nullptr;
        return purge ? Mapped{stepOf(std::string("edit.purge.") + purge)} : Mapped{{}, true};
    }
    if (code == "ImgS") {
        const auto s = imageSizeFrom(d);
        return s ? Mapped{stepOf("image.imageSize", {value(*s)}, true)} : Mapped{};
    }
    if (code == "CnvS") {
        const auto s = canvasSizeFrom(d);
        return s ? Mapped{stepOf("image.canvasSize", {value(*s)}, true)} : Mapped{};
    }
    if (auto f = filterCommand(code, d)) {
        ActionStep s = stepOf(std::move(f->command), std::move(f->values), f->dialog);
        s.dialog = f->dialog && d.items.empty(); // choisi dans le menu sans réglage : sa boîte s'ouvre
        if (s.dialog) s.values.clear();
        return {std::move(s)};
    }
    return {};
}

// ---------- étape → évènement ----------

struct Event {
    std::string code, name, label;
    std::optional<Descriptor> descriptor;
};

Descriptor onLayer() { return std::move(Descriptor().with("null", targetRef("Lyr "))); }

std::optional<Event> eventOf(const ActionStep& s)
{
    for (const Plain& p : kPlain)
        if (s.command == p.command) return Event{p.code, p.name, p.label, p.target ? std::optional(onLayer()) : std::nullopt};
    if (s.command == kActionStopCommand) {
        Descriptor d;
        d.with("Msge", Value::str(s.values.size() > 1 ? s.values[1] : "")).with("Cntn", Value::boolean(!s.values.empty() && s.values[0] == "1"));
        return Event{"Stop", "stop", "Stop", std::move(d)};
    }
    if (s.command == "image.autoTone" || s.command == "image.autoContrast") {
        Descriptor d;
        d.with(s.command == "image.autoTone" ? "Auto" : "AuCo", Value::boolean(true));
        return Event{"Lvls", "levels", "Levels", std::move(d)};
    }
    if (const auto a = storedSmartAdjustment(s.values)) {
        const auto at = std::ranges::find(kAdjustments, a->kind, [](const auto& p) { return p.first; });
        const std::string cls = at == std::end(kAdjustments) ? a->kind == Adjustment::Kind::Invert ? "Invr" : "" : at->second;
        auto d = cls == "Invr" ? std::optional(Descriptor()) : cls.empty() ? std::nullopt : adjustmentTo(*a);
        if (!d) return std::nullopt;
        std::string name = cls;
        for (const auto& [code, n] : kNames)
            if (cls == code) name = n;
        if (s.command.starts_with("layer.newAdjustmentLayer.")) {
            Writer w; // la classe AdjL
            w.u32(1);
            w.tag("Clss");
            writeUnicode(w, "", true);
            w.u32(0);
            w.tag("AdjL");
            Value ref;
            ref.type = Value::Type::Reference;
            ref.raw = std::move(w.out);
            d->classId = cls;
            Descriptor make;
            Descriptor layer("AdjL");
            if (s.values.size() > 1 && s.values[1].starts_with("l:")) layer.with("Nm  ", Value::str(s.values[1].substr(2)));
            make.with("null", std::move(ref)).with("Usng", Value::obj(std::move(layer.with("Type", Value::obj(std::move(*d))))));
            return Event{"Mk  ", "make", "Make", std::move(make)};
        }
        d->classId = "null";
        d->name.clear();
        // « photoFilter », « blackAndWhite » et « vibrance » n'ont pas de code
        const bool named = cls == "PhtF" || cls == "BanW" || cls == "vibrance";
        return Event{named ? "" : cls, name, name, std::move(*d)};
    }
    for (const Modify& m : kModify) {
        if (s.command != m.command || s.values.empty() || !s.values[0].starts_with("s:")) continue;
        if (std::ranges::find(s.values, "b:1") != s.values.end()) return std::nullopt; // « au bord de la zone de travail » : pas de clé connue
        double v = 0;
        if (std::from_chars(s.values[0].data() + 2, s.values[0].data() + s.values[0].size(), v).ec != std::errc()) return std::nullopt;
        std::string name;
        for (const auto& [code, n] : kNames)
            if (m.code == std::string_view(code)) name = n;
        return Event{m.code, name, m.label, std::move(Descriptor().with(m.key, Value::unit("#Pxl", v)))};
    }
    const auto selection = [](const char* to) {
        Writer w;
        w.u32(1);
        w.tag("prop");
        writeUnicode(w, "", true);
        for (const char* id : {"Chnl", "fsel"}) w.u32(0), w.tag(id);
        Value ref;
        ref.type = Value::Type::Reference;
        ref.raw = std::move(w.out);
        return std::move(Descriptor().with("null", std::move(ref)).with("T   ", Value::enumeration("Ordn", to)));
    };
    if (s.command == "layer.rasterize.layer") return Event{"", "rasterizeLayer", "Rasterize", onLayer()};
    if (s.command == "file.automate.fitImage") {
        const auto side = [&](size_t k) {
            double v = 0;
            if (k < s.values.size() && s.values[k].starts_with("s:")) std::from_chars(s.values[k].data() + 2, s.values[k].data() + s.values[k].size(), v);
            return v;
        };
        if (!(side(0) >= 1) || !(side(1) >= 1) || s.values.size() < 3) return std::nullopt;
        Descriptor d("cjsp");
        d.with("Msge", Value::str("")).with("Hght", Value::unit("#Pxl", side(1))).with("Wdth", Value::unit("#Pxl", side(0))).with("limit", Value::boolean(s.values[2] == "b:1"));
        return Event{"", kFitEvent, "Fit Image", std::move(d)};
    }
    if (s.command == "select.subject") return Event{"", "autoCutout", "Select Subject", std::move(Descriptor().with("sampleAllLayers", Value::boolean(false)))};
    if (s.command == "layer.createClippingMask" && !s.values.empty()) {
        if (s.values[0] == kClippingOff) return Event{"Ungr", "ungroup", "Release Clipping Mask", onLayer()};
        return Event{"GrpL", "groupEvent", "Create Clipping Mask", onLayer()};
    }
    if (s.command == "select.all") return Event{"setd", "set", "Set", selection("Al  ")};
    if (s.command == "select.deselect") return Event{"setd", "set", "Set", selection("None")};
    if (s.command == "select.reselect") return Event{"setd", "set", "Set", selection("Prvs")};
    if (s.command == "edit.paste") return Event{"past", "paste", "Paste", std::nullopt};
    if (s.command == "edit.pasteSpecial.pasteInPlace") return Event{"past", "paste", "Paste", std::move(Descriptor().with("inPlace", Value::boolean(true)))};
    if (s.command == "edit.clear") return Event{"Dlt ", "delete", "Delete", std::nullopt};
    if (s.command == "layer.delete") return Event{"Dlt ", "delete", "Delete", onLayer()};
    if (s.command == "layer.layerMask.delete" || s.command == "layer.layerMask.apply") {
        Descriptor d;
        d.with("null", enumRef("Chnl", "Chnl", "Msk ")).with("Aply", Value::boolean(s.command == "layer.layerMask.apply"));
        return Event{"Dlt ", "delete", "Delete", std::move(d)};
    }
    const auto after = [&](std::string_view prefix) { return s.command.starts_with(prefix) ? std::string_view(s.command).substr(prefix.size()) : std::string_view(); };
    if (const char* order = lookupBack(kOrders, after("layer.arrange.")))
        return Event{"move", "move", "Move", std::move(onLayer().with("T   ", enumRef("Lyr ", "Ordn", order)))};
    if (const char* edge = lookupBack(kEdges, after("layer.align.")))
        return Event{"Algn", "align", "Align", std::move(onLayer().with("Usng", Value::enumeration("ADSt", edge)).with("alignToCanvas", Value::boolean(false)))};
    if (const char* edge = lookupBack(kEdges, after("layer.distribute.")))
        return Event{"Dstr", "distribute", "Distribute", std::move(onLayer().with("Usng", Value::enumeration("ADSt", edge)))};
    if (const char* mask = lookupBack(kMasks, after("layer.layerMask."))) {
        Value cls;
        cls.type = Value::Type::Class;
        cls.id = "Chnl";
        Descriptor d;
        d.with("Nw  ", std::move(cls)).with("At  ", enumRef("Chnl", "Chnl", "Msk ")).with("Usng", Value::enumeration("UsrM", mask));
        return Event{"Mk  ", "make", "Make", std::move(d)};
    }
    if (const char* what = lookupBack(kPurges, after("edit.purge."))) return Event{"Prge", "purge", "Purge", std::move(Descriptor().with("null", Value::enumeration("PrgI", what)))};
    if (const auto mode = after("image.mode."); !mode.empty()) {
        if (mode.starts_with("bits")) {
            int depth = 0;
            std::from_chars(mode.data() + 4, mode.data() + mode.size(), depth);
            return Event{"CnvM", "convertMode", "Convert Mode", std::move(Descriptor().with("Dpth", Value::integer(depth)))};
        }
        static constexpr std::pair<const char*, const char*> classes[] = {{"RGBM", "rgb"}, {"Grys", "grayscale"}, {"CMYM", "cmyk"}, {"LbCM", "lab"}, {"Mltc", "multichannel"}};
        const char* to = lookupBack(classes, mode);
        if (!to) return std::nullopt;
        Value cls;
        cls.type = Value::Type::Class;
        cls.id = to;
        return Event{"CnvM", "convertMode", "Convert Mode", std::move(Descriptor().with("T   ", std::move(cls)))};
    }
    for (const bool layer : {true, false}) {
        const auto turn = after(layer ? "edit.transform.rotate" : "image.imageRotation.");
        const auto flip = after(layer ? "edit.transform.flip" : "image.imageRotation.flipCanvas");
        const char* target = layer ? "Lyr " : "Dcmn";
        if (const int angle = turn == "90Cw" || turn == "90cw" ? 90 : turn == "90Ccw" || turn == "90ccw" ? 270 : turn == "180" ? 180 : 0)
            return Event{"Rtte", "rotateEventEnum", "Rotate", std::move(Descriptor().with("null", targetRef(target)).with("Angl", Value::unit("#Ang", angle == 270 ? -90 : angle)))};
        if (flip == "Horizontal" || flip == "Vertical")
            return Event{"Flip", "flip", "Flip", std::move(Descriptor().with("null", targetRef(target)).with("Axis", Value::enumeration("Ornt", flip == "Horizontal" ? "Hrzn" : "Vrtc")))};
    }
    if (auto f = filterEvent(s.command, s.values)) return Event{f->classId, f->classId, f->name, std::move(f->descriptor)};
    return std::nullopt;
}

void writeName(Writer& w, std::string_view s)
{
    w.u32(static_cast<uint32_t>(s.size()));
    w.tag(s);
}

void writeStep(Writer& w, const ActionStep& s, const std::string& action, Report& report)
{
    if (!s.photoshop.empty())
        if (auto raw = base64Decode(s.photoshop); raw && raw->size() > 8) {
            (*raw)[1] = s.enabled;
            (*raw)[2] = s.dialog;
            w.bytes(*raw);
            return;
        }
    auto e = eventOf(s);
    if (!e) {
        ActionStep plain = s;
        plain.photoshop.clear();
        Action one;
        one.steps.push_back(std::move(plain));
        e = Event{"", kOwnEvent, s.label.empty() ? s.command : s.label, std::move(Descriptor().with("step", Value::str(actionsToJson({ActionSet{"", {one}}}))))};
        report.own.push_back(action + " › " + e->label);
    }
    w.u8(0);
    w.u8(s.enabled);
    w.u8(s.dialog);
    w.u8(0);
    if (e->code.size() == 4) w.tag("long"), w.tag(e->code);
    else w.tag("TEXT"), writeName(w, e->name);
    writeName(w, e->label);
    w.i32(e->descriptor ? -1 : 0);
    if (e->descriptor) writeDescriptor(w, *e->descriptor);
}

std::vector<std::string> split(std::string_view s, char by)
{
    std::vector<std::string> out;
    for (size_t at = 0;;) {
        const size_t next = s.find(by, at);
        out.emplace_back(s.substr(at, next == std::string_view::npos ? next : next - at));
        if (next == std::string_view::npos) return out;
        at = next + 1;
    }
}

// Les nombres d'une valeur « x:clé=a;b;c »
std::optional<std::vector<double>> numbers(const std::vector<std::string>& values, std::string_view key, size_t count)
{
    if (values.empty() || !values[0].starts_with(key)) return std::nullopt;
    std::vector<double> out;
    for (const std::string& part : split(std::string_view(values[0]).substr(key.size()), ';')) {
        double v = 0;
        const auto r = std::from_chars(part.data(), part.data() + part.size(), v);
        if (r.ec != std::errc() || r.ptr != part.data() + part.size() || !std::isfinite(v)) return std::nullopt;
        out.push_back(v);
    }
    if (out.size() != count) return std::nullopt;
    return out;
}
constexpr const char* kImageKey = "x:imageSize=";
constexpr const char* kCanvasKey = "x:canvasSize=";
constexpr const char* kOpKey = "x:op=";

} // namespace

bool matches(std::span<const uint8_t> data)
{
    return data.size() >= 13 && data[0] == 0 && data[1] == 0 && data[2] == 0 && (data[3] == 12 || data[3] == 16);
}

std::vector<ActionSet> read(std::span<const uint8_t> data, Report& report)
{
    report = {};
    try {
        Reader r(data);
        const uint32_t version = r.u32();
        require(version == 12 || version == kVersion);
        const bool legacy = version == 12;
        std::vector<ActionSet> out;
        size_t actions = 0, steps = 0;
        do {
            ActionSet set;
            set.name = clip(readUnicode(r));
            if (set.name.find_first_not_of(" \t") == std::string::npos) set.name = translate("core", "Actions Photoshop");
            r.u8();
            const size_t n = r.count(r.u32(), 15);
            require((actions += n) <= kMaxActions);
            for (size_t i = 0; i < n; ++i) {
                Action a;
                const int key = r.u16();
                a.functionKey = key <= 15 ? key : 0;
                a.shift = r.u8() != 0;
                a.ctrl = r.u8() != 0;
                const int color = r.u16();
                a.color = color <= 7 ? color : 0;
                a.name = clip(readUnicode(r));
                r.u8();
                const size_t count = r.count(r.u32(), 20);
                require((steps += count) <= kMaxSteps);
                for (size_t k = 0; k < count; ++k) {
                    Item it = readItem(r, legacy);
                    Mapped m = map(it);
                    const bool own = it.event == kOwnEvent && m.step;
                    ActionStep s = m.step ? std::move(*m.step) : stepOf(kActionPhotoshopStep);
                    if (!own) s.label = it.label;
                    s.enabled = it.enabled && !m.harmless;
                    s.dialog = s.dialog || it.dialog;
                    // Les marques « activée » et « boîte » sont celles de l'étape : l'écriture les remet dans les octets gardés
                    if (!own) it.raw[1] = it.raw[2] = 0, s.photoshop = base64Encode(it.raw);
                    if (!m.step && !m.harmless) report.kept.push_back({a.name, it.label});
                    a.steps.push_back(std::move(s));
                }
                set.actions.push_back(std::move(a));
            }
            out.push_back(std::move(set));
        } while (!legacy && !r.atEnd());
        return out;
    } catch (const PsdError& e) {
        report = {};
        report.error = e.what();
    }
    return {};
}

std::vector<uint8_t> write(const std::vector<ActionSet>& sets, Report& report)
{
    report = {};
    if (sets.empty()) return {};
    try {
        Writer w;
        w.u32(kVersion);
        for (const ActionSet& set : sets) {
            writeUnicode(w, set.name, true);
            w.u8(1);
            w.u32(static_cast<uint32_t>(set.actions.size()));
            for (const Action& a : set.actions) {
                w.u16(static_cast<uint16_t>(a.functionKey));
                w.u8(a.shift);
                w.u8(a.ctrl);
                w.u16(static_cast<uint16_t>(a.color));
                writeUnicode(w, a.name, true);
                w.u8(0);
                w.u32(static_cast<uint32_t>(a.steps.size()));
                for (const ActionStep& s : a.steps) writeStep(w, s, a.name, report);
            }
        }
        return std::move(w.out);
    } catch (const PsdError& e) {
        report.error = e.what();
    }
    return {};
}

std::string value(const ImageSize& s)
{
    std::string out = kImageKey;
    for (const double v : {s.width, s.height, s.percent ? 1.0 : 0.0, s.resolution}) out += numberText(v) + ";";
    out += std::to_string(s.method ? static_cast<int>(*s.method) : -1);
    return s.scaleStyles ? out + ";1" : out;
}

std::string value(const CanvasSize& s)
{
    std::string out = kCanvasKey;
    for (const double v : {s.width, s.height, double(s.hasWidth), double(s.hasHeight), double(s.percent), double(s.relative), double(s.anchorX), double(s.anchorY)})
        out += numberText(v) + ";";
    return out + std::to_string(int(s.color));
}

std::optional<ImageSize> imageSize(const std::vector<std::string>& values)
{
    auto v = numbers(values, kImageKey, 5);
    const bool scaled = !v && (v = numbers(values, kImageKey, 6)); // le sixième nombre : « Mettre à l'échelle les styles »
    if (!v || (*v)[0] < 0 || (*v)[1] < 0 || (*v)[3] < 0 || (*v)[4] < -1 || (*v)[4] > static_cast<int>(Resample::Automatic)) return std::nullopt;
    ImageSize s{(*v)[0], (*v)[1], (*v)[2] != 0, (*v)[3], {}, scaled && (*v)[5] != 0};
    if ((*v)[4] >= 0) s.method = static_cast<Resample>(static_cast<int>((*v)[4]));
    return s;
}

std::optional<CanvasSize> canvasSize(const std::vector<std::string>& values)
{
    const auto v = numbers(values, kCanvasKey, 9);
    if (!v || std::abs((*v)[6]) > 1 || std::abs((*v)[7]) > 1 || (*v)[8] < 0 || (*v)[8] > 127) return std::nullopt;
    return CanvasSize{(*v)[0], (*v)[1], (*v)[2] != 0, (*v)[3] != 0, (*v)[4] != 0, (*v)[5] != 0, static_cast<int>((*v)[6]), static_cast<int>((*v)[7]), static_cast<char>((*v)[8])};
}

std::string value(const Op& o)
{
    std::string out = kOpKey + std::to_string(int(o.kind));
    for (const double v : o.v) out += ";" + numberText(v);
    return out + "|" + o.text;
}

std::optional<Op> op(const std::vector<std::string>& values)
{
    if (values.empty() || !values[0].starts_with(kOpKey)) return std::nullopt;
    const size_t bar = values[0].find('|');
    if (bar == std::string::npos) return std::nullopt;
    const auto v = numbers({values[0].substr(0, bar)}, kOpKey, 7);
    if (!v || (*v)[0] < 0 || (*v)[0] > int(Op::Kind::Last)) return std::nullopt;
    Op o{.kind = static_cast<Op::Kind>(int((*v)[0])), .text = values[0].substr(bar + 1)};
    std::copy(v->begin() + 1, v->end(), o.v.begin());
    // Un mode de fusion lu dans des actions modifiées à la main
    const double mode = o.kind == Op::Kind::SetLayer ? o.v[1] : o.kind == Op::Kind::Fill ? o.v[2] : 0;
    if (mode < -1 || mode > static_cast<int>(BlendMode::Clear) || !std::ranges::all_of(o.v, [](double x) { return std::abs(x) < 1e9; })) return std::nullopt;
    return o;
}

Sized resolve(const ImageSize& s, int width, int height, double resolution)
{
    Sized out{width, height, s.resolution > 0 ? s.resolution : resolution};
    if (!s.method) return out;
    double kx = 1, ky = 1;
    if (s.width <= 0 && s.height <= 0) kx = ky = s.resolution > 0 && resolution > 0 ? s.resolution / resolution : 1; // même taille d'impression
    else {
        const double wx = s.percent ? s.width / 100 : s.width / width, wy = s.percent ? s.height / 100 : s.height / height;
        kx = s.width > 0 ? wx : wy;
        ky = s.height > 0 ? wy : wx;
    }
    const auto side = [](double v) { return static_cast<int>(std::clamp(std::round(v), 1.0, double(kMaxSide))); };
    out.width = side(width * kx);
    out.height = side(height * ky);
    return out;
}

Rect resolve(const CanvasSize& s, int width, int height)
{
    const auto side = [&](double v, bool has, int now) {
        if (!has) return now;
        const double px = s.percent ? now * v / 100 : v;
        return static_cast<int>(std::clamp(std::round(s.relative ? now + px : px), 1.0, double(kMaxSide)));
    };
    const int w = side(s.width, s.hasWidth, width), h = side(s.height, s.hasHeight, height);
    const auto start = [](int anchor, int now, int next) { return anchor < 0 ? 0 : anchor > 0 ? now - next : static_cast<int>(std::floor((now - next) / 2.0)); };
    return {start(s.anchorX, width, w), start(s.anchorY, height, h), w, h};
}

} // namespace img::atn

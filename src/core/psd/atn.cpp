#include "atn.h"

#include "codepage.h"

#include "../base64.h"
#include "../fileformat.h"
#include "../json.h"
#include "../renderart.h"
#include "../smartadjustment.h"
#include "../textstyles.h"
#include "../translate.h"
#include "psdmap.h"
#include "psdstyle.h"
#include "../channels.h"
#include "../warp.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <span>
#include <sstream>
#include <utility>

namespace img::atn {

using namespace psd;

namespace {

constexpr uint32_t kVersion = 16;
constexpr size_t kMaxActions = 10000, kMaxSteps = 100000, kMaxName = 1024;
constexpr int kMaxDepth = 32;
constexpr int kMaxSide = 300000;
constexpr const char* kModeEvent = "8cba8cd6-cb66-11d1-bc43-0060b0a13dc4"; // script Changement de mode conditionnel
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
    std::string bytes; // le nom tel que le fichier le garde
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

// Noms sur 8 bits : UTF-8, sinon Latin-1 en attendant que nameSteps trouve la page de code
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
    const View shown = r.bytes(r.u32());
    it.bytes.assign(shown.begin(), shown.end());
    it.label = text8(shown);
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
    uint32_t number = 0;                    // « indx », « Idnt », « rele »
};
using Refs = std::vector<Ref>; // de l'élément visé vers ce qui le contient

std::string refId(Reader& r)
{
    const uint32_t n = r.u32();
    const View v = r.bytes(n ? n : 4);
    return std::string(v.begin(), v.end());
}

Refs refsIn(const Value* v)
{
    if (!v || v->type != Value::Type::Reference) return {};
    try {
        Reader r(v->raw);
        Refs refs(r.count(r.u32(), 8));
        for (Ref& out : refs) {
            out.kind = r.tag();
            readUnicode(r);
            out.classId = refId(r);
            if (out.kind == "Enmr") out.type = refId(r), out.value = refId(r);
            else if (out.kind == "prop") out.value = refId(r);
            else if (out.kind == "name") out.value = readUnicode(r);
            else if (out.kind == "indx" || out.kind == "Idnt" || out.kind == "rele") out.number = r.u32();
            else if (out.kind != "Clss") return {};
        }
        return refs;
    } catch (const PsdError&) {
        return {};
    }
}
Refs refsOf(const Descriptor& d, std::string_view key) { return refsIn(d.get(key)); }

// La référence d'une clé quand elle n'a qu'un élément
std::optional<Ref> refOf(const Descriptor& d, std::string_view key)
{
    Refs refs = refsOf(d, key);
    return refs.size() == 1 ? std::optional(std::move(refs[0])) : std::nullopt;
}

Value enumRef(const char* classId, const char* type, const char* value)
{
    Writer w;
    w.u32(1);
    w.tag("Enmr");
    writeUnicode(w, "", true);
    for (const std::string_view id : {classId, type, value}) w.u32(id.size() == 4 ? 0 : static_cast<uint32_t>(id.size())), w.tag(id);
    Value v;
    v.type = Value::Type::Reference;
    v.raw = std::move(w.out);
    return v;
}
Value targetRef(const char* classId) { return enumRef(classId, "Ordn", "Trgt"); }
Value classRef(const char* classId)
{
    Writer w;
    w.u32(1);
    w.tag("Clss");
    writeUnicode(w, "", true);
    const std::string id = classId;
    w.u32(id.size() == 4 ? 0 : static_cast<uint32_t>(id.size()));
    w.tag(id);
    Value v;
    v.type = Value::Type::Reference;
    v.raw = std::move(w.out);
    return v;
}

// Une référence, de l'élément visé vers ce qui le contient
Value reference(const Refs& refs)
{
    Writer w;
    w.u32(static_cast<uint32_t>(refs.size()));
    const auto id = [&w](const std::string& s) { w.u32(s.size() == 4 ? 0 : static_cast<uint32_t>(s.size())), w.tag(s); };
    for (const Ref& r : refs) {
        w.tag(r.kind);
        writeUnicode(w, "", true);
        id(r.classId);
        if (r.kind == "Enmr") id(r.type), id(r.value);
        else if (r.kind == "prop") id(r.value);
        else if (r.kind == "name") writeUnicode(w, r.value, true);
        else if (r.kind != "Clss") w.u32(r.number);
    }
    Value v;
    v.type = Value::Type::Reference;
    v.raw = std::move(w.out);
    return v;
}
Value propRef(const char* classId, const char* property) { return reference({{"prop", classId, "", property}}); }
Value nameRef(const char* classId, const std::string& name) { return reference({{"name", classId, "", name}}); }

bool is(const std::optional<Ref>& r, std::string_view classId, std::string_view value = "Trgt")
{
    return r && r->kind == "Enmr" && r->classId == classId && r->value == value;
}
bool isProp(const std::optional<Ref>& r, std::string_view classId, std::string_view value) { return r && r->kind == "prop" && r->classId == classId && r->value == value; }
bool isSelection(const std::optional<Ref>& r) { return isProp(r, "Chnl", "fsel"); }
// [une propriété, la cible] : « Prpr.Lefx » du calque actif
bool isPropOf(const Refs& r, std::string_view key, std::string_view owner)
{
    return r.size() == 2 && isProp(r[0], "Prpr", key) && is(r[1], owner);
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
    bool described = false; // écrit avec un descripteur vide, au lieu d'aucun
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
    {"", "clearAllGuides", "Clear Guides", "view.clearGuides"},
    {"Crop", "crop", "Crop", "image.crop"}, // sans cadre : d'après la sélection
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
    {"", "addBlankVideoLayer", "New Blank Video Layer", "layer.videoLayers.newBlankVideoLayer", true},
    {"", "insertBlankFrame", "Insert Blank Frame", "layer.videoLayers.insertBlankFrame", false, true},
    {"", "duplicateFrame", "Duplicate Frame", "layer.videoLayers.duplicateFrame", false, true},
    {"", "deleteFrame", "Delete Frame", "layer.videoLayers.deleteFrame", false, true},
    {"", "restoreFrame", "Restore Frame", "layer.videoLayers.restoreFrame", false, true},
    {"", "restoreAllFrames", "Restore All Frames", "layer.videoLayers.restoreAllFrames", false, true},
    {"", "reloadFrame", "Reload Frame", "layer.videoLayers.reloadFrame", false, true},
    {"", "textLoadDefaultTypeStyles", "Load Default Type Styles", "type.loadDefaultTypeStyles", true},
    {"", "textSaveDefaultTypeStyles", "Save Default Type Styles", "type.saveDefaultTypeStyles", true},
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
    {"", "removeBackground", "Remove Background", "layer.removeBackground", false, true}, // PhotoCraft #10610
    {"", "isolateLayers", "Isolate Layers", "select.isolateLayers", true},
    {"", "CropPhotosAuto0001", "Crop and Straighten Photos", "file.automate.cropAndStraightenPhotos", true},
    {"", "placedLayerEditContents", "Edit Contents", "layer.smartObjects.editContents"},
    {"", "updatePlacedLayer", "Update Smart Objects", "layer.smartObjects.updateModifiedContent"},
    {"", "placedLayerUpdateAllModified", "Update All Modified Content", "layer.smartObjects.updateAllModifiedContent", true},
    {"", "placedLayerConvertToEmbedded", "Convert to Embedded", "layer.smartObjects.convertToEmbedded", true},
    {"", "imageStackConvertSmartObject", "Stack Mode", "layer.smartObjects.stackMode.none"},
    {"", "artboardFromLayerGroupEvent", "Artboard from Group", "layer.new.artboardFromGroup", true},
    {"", "recordMeasurements", "Record Measurements", "image.analysis.recordMeasurements", true},
};

// Mode d'empilement d'un objet dynamique : la classe du module et le nom que Photoshop écrit à côté (PhotoCraft 05d3c0bf27)
struct StackEvent {
    const char* id;
    const char* label;
    const char* mode;
};
constexpr StackEvent kStackModes[] = {
    {"entr", "Entropy", "entropy"}, {"kurt", "Kurtosis", "kurtosis"}, {"maxx", "Maximum", "maximum"}, {"avrg", "Mean", "mean"},
    {"medn", "Median", "median"}, {"minn", "Minimum", "minimum"}, {"rang", "Range", "range"}, {"skew", "Skewness", "skewness"},
    {"stdv", "Standard Deviation", "standardDeviation"}, {"summ", "Summation", "summation"}, {"vari", "Variance", "variance"},
};
// Les étapes qui prennent un fichier pour l'objet dynamique actif, dans l'ordre de SmartFileAction
constexpr std::pair<const char*, const char*> kSmartFiles[] = {
    {"placedLayerReplaceContents", "Replace Contents"}, {"placedLayerRelinkToFile", "Relink to File"},
    {"placedLayerExportContents", "Export Contents"}, {"placedLayerConvertToLinked", "Convert to Linked"},
};
constexpr std::string_view kCompOrders[] = {"Trgt", "Nxt", "Prvs", "Frst", "Lst", "Al"};
constexpr std::pair<const char*, const char*> kProfiles[] = {
    {"sRGB IEC61966-2.1", "srgb"}, {"Display P3", "display-p3"}, {"Adobe RGB (1998)", "adobe-rgb-compat"}, {"ProPhoto RGB", "prophoto-compat"}};
constexpr std::string_view kStackCommand = "layer.smartObjects.stackMode.";
// Rogner : les trois choix, puis les côtés, dans l'ordre de la boîte
constexpr const char* kTrimBasis[] = {"Trns", "topLeftPixelColor", "bottomRightPixelColor"};
constexpr const char* kTrimSides[] = {"Top ", "Left", "Btom", "Rght"};

// Les noms des évènements dont le code est aussi la classe d'un filtre ou d'un réglage, ou lu plus bas
constexpr std::pair<const char*, const char*> kNames[] = {
    {"Expr", "export"},
    {"GsnB", "gaussianBlur"}, {"MtnB", "motionBlur"}, {"SmrB", "smartBlur"}, {"RdlB", "radialBlur"}, {"UnsM", "unsharpMask"},
    {"AdNs", "addNoise"}, {"Mdn ", "median"}, {"DstS", "dustAndScratches"}, {"HghP", "highPass"}, {"Mxm ", "maximum"},
    {"Mnm ", "minimum"}, {"Ofst", "offset"}, {"Msc ", "mosaic"}, {"Mztn", "mezzotint"}, {"ClrH", "colorHalftone"},
    {"Crst", "crystallize"}, {"Pntl", "pointillize"}, {"Embs", "emboss"}, {"Dfs ", "diffuse"}, {"TrcC", "traceContour"},
    {"Wnd ", "wind"}, {"Extr", "extrude"}, {"Tls ", "tiles"}, {"Pnch", "pinch"}, {"Twrl", "twirl"}, {"Rple", "ripple"},
    {"Sphr", "spherize"}, {"Plr ", "polar"}, {"ZgZg", "zigZag"}, {"Wave", "wave"}, {"Clds", "clouds"}, {"DfrC", "differenceClouds"},
    {"Blr ", "blur"}, {"BlrM", "blurMore"}, {"Dspc", "despeckle"}, {"FndE", "findEdges"}, {"Fct ", "facet"}, {"Frgm", "fragment"},
    {"Shr ", "shear"}, {"Shrp", "sharpen"}, {"ShrM", "sharpenMore"}, {"ShrE", "sharpenEdges"}, {"Slrz", "solarize"}, {"Cstm", "custom"}, {"Dntr", "deInterlace"},
    {"Lvls", "levels"}, {"Crvs", "curves"}, {"HStr", "hueSaturation"}, {"BrgC", "brightnessEvent"}, {"Thrs", "thresholdClassEvent"},
    {"Pstr", "posterize"}, {"ClrB", "colorBalance"}, {"Exps", "exposure"}, {"PhtF", "photoFilter"}, {"BanW", "blackAndWhite"},
    {"ChnM", "channelMixer"}, {"SlcC", "selectiveColor"},
    {"Opn ", "open"}, {"Stop", "stop"}, {"past", "paste"}, {"Dlt ", "delete"}, {"Dplc", "duplicate"}, {"Mk  ", "make"}, {"setd", "set"}, {"slct", "select"},
    {"move", "move"}, {"Rtte", "rotateEventEnum"}, {"Flip", "flip"}, {"Algn", "align"}, {"Dstr", "distribute"}, {"CnvM", "convertMode"},
    {"Prge", "purge"}, {"Rset", "reset"}, {"GrpL", "groupEvent"}, {"Ungr", "ungroup"}, {"Fthr", "feather"}, {"Cntc", "contract"},
    {"Expn", "expand"}, {"Smth", "smoothness"}, {"Brdr", "border"}, {"ImgS", "imageSize"}, {"CnvS", "canvasSize"},
    {"Fl  ", "fill"}, {"copy", "copyEvent"}, {"Lnk ", "link"}, {"Grdn", "gradientClassEvent"}, {"Hd  ", "hide"}, {"Shw ", "show"}, {"Exch", "exchange"},
    {"Add ", "add"}, {"Sbtr", "subtract"}, {"Intr", "intersect"}, {"AddT", "addTo"}, {"SbtF", "subtractFrom"}, {"IntW", "intersectWith"}, {"IntW", "interfaceWhite"},
    {"Crop", "crop"}, {"Trnf", "transform"}, {"Ply ", "play"}, {"Strk", "stroke"}, {"Fade", "fade"}, {"Cls ", "close"}, {"Cler", "clearEvent"},
    {"Btch", "batch"}, {"ASty", "applyStyle"}, {"GdMp", "gradientMapEvent"}, {"MrgV", "mergeVisible"}, {"Grow", "grow"}, {"Dslc", "deselect"}, {"RplC", "replaceColor"}, {"Trap", "trap"}, {"Plc ", "placeEvent"}, {"SplC", "splitChannels"}, {"MSpt", "mergeSpotChannel"}, {"Dfrg", "defringe"}, {"RmvL", "removeLayerMask"},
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
    {Adjustment::Kind::SelectiveColor, "SlcC"}, {Adjustment::Kind::GradientMap, "GdMp"}, {Adjustment::Kind::ClarityDehaze, "clarity"},
    {Adjustment::Kind::Grain, "grainAdjustment"}, {Adjustment::Kind::ColorLookup, "colorLookup"},
};
constexpr std::pair<const char*, const char*> kAdjustmentCommands[] = {
    {"Lvls", "levels"},       {"Crvs", "curves"},   {"HStr", "hueSaturation"}, {"BrgC", "brightnessContrast"}, {"Thrs", "threshold"},
    {"Pstr", "posterize"},    {"ClrB", "colorBalance"}, {"vibrance", "vibrance"}, {"Exps", "exposure"},           {"PhtF", "photoFilter"},
    {"BanW", "blackWhite"},   {"ChnM", "channelMixer"}, {"SlcC", "selectiveColor"}, {"GdMp", "gradientMap"},
    {"clarity", "clarityDehaze"}, {"grainAdjustment", "grain"}, {"colorLookup", "colorLookup"},
};
constexpr const char* kTones[] = {"ShdL", "MdtL", "HghL"};
constexpr const char* kInks[] = {"Rd  ", "Yllw", "Grn ", "Cyn ", "Bl  ", "Mgnt"};
constexpr const char* kRgb[] = {"Rd  ", "Grn ", "Bl  "};
constexpr const char* kRanges[] = {"Rds ", "Ylws", "Grns", "Cyns", "Bls ", "Mgnt", "Whts", "Ntrl", "Blks"};
constexpr const char* kCmyk[] = {"Cyn ", "Mgnt", "Yllw", "Blck"};

// Un dégradé d'arrêts dont toutes les couleurs se lisent : ni bruit, ni couleur de premier plan ou d'arrière-plan
bool plainGradient(const Descriptor& owner)
{
    const Descriptor* g = owner.obj("Grad");
    const auto* stops = g ? g->list("Clrs") : nullptr;
    if (!stops || stops->size() < 2 || g->enumValue("GrdF") == "ClNs") return false;
    return std::ranges::all_of(*stops, [](const Value& v) {
        const Descriptor* s = v.desc();
        const Descriptor* c = s ? s->obj("Clr ") : nullptr;
        return c && colorFromDesc(*c, nullptr);
    });
}

std::optional<Adjustment> adjustmentFrom(const std::string& cls, Descriptor d)
{
    if (!finite(d)) return std::nullopt;
    if (cls == "Lvls" || cls == "Crvs" || cls == "HStr") {
        // Réglages par défaut : l'image ne change pas (mesuré dans Photoshop 28.1)
        if (d.enumValue("presetKind") == "presetKindDefault" && only(d, {"presetKind", "Clrz"}) && !d.flag("Clrz", false))
            return Adjustment{.kind = cls == "Lvls" ? Adjustment::Kind::Levels : cls == "Crvs" ? Adjustment::Kind::Curves : Adjustment::Kind::HueSaturation};
        d.classId = cls;
        return toneAdjustment(d);
    }
    if (cls == "colorLookup") return psd::lookupFromAction(d);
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
        a.kind = Adjustment::Kind::Vibrance;
        a.temperature = within(num(d, "temperature", 0), -100, 100);
        a.tint = within(num(d, "tint", 0), -100, 100);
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
        if (d.get("Lght")) return std::nullopt; // composantes Lab
        // Un document CMJN : ses quatre encres, chacune faite des quatre autres. PhotoCraft ne lit que les couleurs ; les clés
        // des encres sont celles de Niveaux et de Correction sélective (à vérifier dans Photoshop)
        const auto* gray = d.obj("Gry ");
        const auto inks = [](const Descriptor& e) { return std::ranges::any_of(kCmyk, [&](const char* k) { return e.get(k) != nullptr; }); };
        if (a.monochrome ? gray && inks(*gray) : inks(d)) {
            if (std::ranges::any_of(kRgb, [&](const char* k) { return d.get(k) != nullptr; })) return std::nullopt;
            a.toneSpace = Adjustment::ToneSpace::Cmyk;
            const auto row = [&](const Descriptor& e, std::array<float, 5>& out) {
                for (size_t k = 0; k < 4; ++k) out[k] = within(num(e, kCmyk[k], 0), -200, 200) / 100;
                out[4] = within(num(e, "Cnst", 0), -200, 200) / 100;
            };
            if (a.monochrome) row(*gray, a.inkMixer[0]);
            else
                for (size_t k = 0; k < 4; ++k)
                    if (const auto* e = d.obj(kCmyk[k])) row(*e, a.inkMixer[k]);
            return a;
        }
        const auto row = [&](const Descriptor& e, std::array<float, 4>& out) {
            for (size_t k = 0; k < 3; ++k) out[k] = within(num(e, kRgb[k], 0), -200, 200) / 100;
            out[3] = within(num(e, "Cnst", 0), -200, 200) / 100;
        };
        if (a.monochrome) {
            if (!gray) return std::nullopt;
            row(*gray, a.mixer[0]);
            a.mixer[1] = a.mixer[2] = a.mixer[0];
        } else
            for (size_t k = 0; k < 3; ++k)
                if (const auto* e = d.obj(kRgb[k])) row(*e, a.mixer[k]);
        if (d.get("Cyn ") || d.get("Mgnt") || d.get("Yllw") || d.get("Blck")) return std::nullopt; // couches d'un autre mode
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
    } else if (cls == "GdMp") {
        if (!plainGradient(d) || !only(d, {"Grad", "Rvrs", "Dthr", "gradientsInterpolationMethod", "gs99"})) return std::nullopt;
        const auto f = fillFromDesc("GdFl", d, Context{});
        if (!f) return std::nullopt;
        a.kind = Adjustment::Kind::GradientMap;
        a.gradientStops = f->stops;
        a.gradientMidpoints = f->midpoints;
        a.gradientSmoothness = f->smoothness;
        a.gradientMethod = f->method;
        a.reverse = f->reverse;
        a.dither = f->dither;
    } else if (cls == "clarity") {
        // Le grain du même panneau est un autre réglage dans Imagine : seulement s'il est nul
        if (!only(d, {"clarity", "dehaze", "Grn ", "Sz  ", "roughness", "grainseed"}) || num(d, "Grn ", 0) != 0) return std::nullopt;
        a.kind = Adjustment::Kind::ClarityDehaze;
        a.clarity = within(num(d, "clarity", 0), -100, 100);
        a.dehaze = within(num(d, "dehaze", 0), -100, 100);
    } else if (cls == "grainAdjustment") {
        if (!only(d, {"grainAmount", "grainSize", "grainRoughness", "grainSeed"})) return std::nullopt;
        a.kind = Adjustment::Kind::Grain;
        a.grainAmount = within(num(d, "grainAmount", 0), 0, 100);
        a.grainSize = within(num(d, "grainSize", 25), 0, 100);
        a.grainRoughness = within(num(d, "grainRoughness", 50), 0, 100);
        a.grainSeed = static_cast<int>(std::clamp(num(d, "grainSeed", 0), 0.0, 2147483647.0));
    } else return std::nullopt;
    return a;
}

// Des points médians tous au milieu ne disent rien de plus que leur absence, ni l'espace où un profil a été chargé
Adjustment plain(const Adjustment& held)
{
    Adjustment a = lookupInSpace(held, nullptr);
    if (std::ranges::all_of(a.gradientMidpoints, [](float m) { return m == 0.5f; })) a.gradientMidpoints.clear();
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
    case K::ColorLookup: return psd::lookupToAction(a);
    case K::GradientMap: {
        FillContent f;
        f.kind = FillContent::Kind::Gradient;
        f.stops = a.gradientStops;
        f.midpoints = a.gradientMidpoints;
        f.smoothness = a.gradientSmoothness;
        f.method = a.gradientMethod;
        f.reverse = a.reverse;
        f.dither = a.dither;
        Context c;
        const Descriptor fill = fillToDesc(f, c).second;
        for (const char* key : {"gradientsInterpolationMethod", "Grad", "Rvrs", "Dthr"})
            if (const Value* v = fill.get(key)) d.with(key, *v);
        break;
    }
    case K::BrightnessContrast: d.with("Brgh", whole(a.brightness)).with("Cntr", whole(a.contrast)).with("useLegacy", Value::boolean(a.legacy)); break;
    case K::Threshold: d.with("Lvl ", whole(a.threshold)); break;
    case K::Posterize: d.with("Lvls", whole(a.levels)); break;
    case K::ColorBalance:
        for (size_t t = 0; t < 3; ++t) d.with(kTones[t], Value::listOf({whole(a.balance[t][0]), whole(a.balance[t][1]), whole(a.balance[t][2])}));
        d.with("PrsL", Value::boolean(a.preserveLuminosity));
        break;
    case K::Vibrance:
        if (a.temperature != 0 || a.tint != 0) d.with("temperature", whole(a.temperature)).with("tint", whole(a.tint));
        d.with("vibrance", whole(a.vibrance)).with("Strt", whole(a.vibranceSaturation));
        break;
    case K::ClarityDehaze: d.with("clarity", whole(a.clarity)).with("dehaze", whole(a.dehaze)); break;
    case K::Grain: d.with("grainAmount", whole(a.grainAmount)).with("grainSize", whole(a.grainSize)).with("grainRoughness", whole(a.grainRoughness)).with("grainSeed", whole(a.grainSeed)); break;
    case K::Exposure: d.with("Exps", Value::dbl(a.exposure)).with("Ofst", Value::dbl(a.offset)).with("gammaCorrection", Value::dbl(a.gamma)); break;
    case K::PhotoFilter: d.with("Clr ", Value::obj(colorToDesc(a.filterColor))).with("Dnst", whole(a.density * 100)).with("PrsL", Value::boolean(a.preserveLuminosity)); break;
    case K::BlackWhite:
        for (size_t k = 0; k < 6; ++k) d.with(kInks[k], whole(a.bwWeights[k]));
        d.with("useTint", Value::boolean(a.bwTint)).with("tintColor", Value::obj(colorToDesc(a.tintColor)));
        break;
    case K::ChannelMixer: {
        if (a.toneSpace == Adjustment::ToneSpace::Lab) return std::nullopt;
        if (a.toneSpace == Adjustment::ToneSpace::Cmyk) {
            const auto row = [&](const std::array<float, 5>& m) {
                Descriptor e("ChMx");
                for (size_t k = 0; k < 4; ++k) e.with(kCmyk[k], percent(std::round(m[k] * 100)));
                return Value::obj(std::move(e.with("Cnst", percent(std::round(m[4] * 100)))));
            };
            if (a.monochrome) d.with("Gry ", row(a.inkMixer[0]));
            else
                for (size_t k = 0; k < 4; ++k) d.with(kCmyk[k], row(a.inkMixer[k]));
            d.with("Mnch", Value::boolean(a.monochrome));
            break;
        }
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
constexpr std::string_view kAlignEdges[] = {"topEdges", "verticalCenters", "bottomEdges", "leftEdges", "horizontalCenters", "rightEdges"}; // AlignEdge
constexpr std::string_view kAutoAlign[] = {"auto", "perspective", "sceneCollage", "cylindrical", "spherical", "translation"}; // pano::Layout
constexpr std::pair<const char*, const char*> kModes[] = {
    {"RGBM", "rgb"}, {"RGBC", "rgb"}, {"Grys", "grayscale"}, {"CMYM", "cmyk"}, {"CMYC", "cmyk"}, {"ECMY", "cmyk"}, {"LbCM", "lab"}, {"LbCl", "lab"}, {"Mltc", "multichannel"},
};
constexpr std::pair<const char*, const char*> kMasks[] = {
    {"RvlA", "revealAll"}, {"HdAl", "hideAll"}, {"RvlS", "revealSelection"}, {"HdSl", "hideSelection"},
};
constexpr std::pair<const char*, const char*> kPurges[] = {{"Al  ", "all"}, {"Clpb", "clipboard"}, {"Hsty", "histories"}, {"Undo", "undo"}};
constexpr std::pair<const char*, const char*> kPasteForms[] = {{"smartObject", "0"}, {"Path", "2"}, {"shapeClass", "3"}}; // Op::PasteForm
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

// Les verrous que dit un évènement, les autres laissés tels quels
std::optional<Op> lockOp(const Descriptor* locks, const Value* transparency)
{
    static constexpr std::pair<const char*, int> bits[] = {{"protectAll", LockAll}, {"protectTransparency", LockTransparency}, {"protectComposite", LockPixels}, {"protectPosition", LockPosition}};
    int mask = 0, on = 0;
    const auto set = [&](const Value& v, int bit) {
        if (v.type != Value::Type::Boolean) return false;
        mask |= bit;
        if (v.number != 0) on |= bit;
        return true;
    };
    if (transparency && !set(*transparency, LockTransparency)) return std::nullopt;
    if (locks)
        for (const auto& [key, v] : locks->items) {
            const auto at = std::ranges::find(bits, key, [](const auto& b) { return std::string_view(b.first); });
            if (at == std::end(bits) || !set(v, at->second)) return std::nullopt;
        }
    return Op{.kind = Op::Kind::Lock, .v = {double(mask), double(on)}};
}

// L'étape garde l'évènement de Photoshop et le joue
Mapped playable(const Op& o) { return {stepOf(kActionPhotoshopStep, {value(o)})}; }

constexpr std::pair<const char*, Resample> kMethods[] = {
    {"Bcbc", Resample::Bicubic},          {"Blnr", Resample::Bilinear},
    {"Nrst", Resample::Nearest},          {"bicubicSharper", Resample::BicubicSharper},
    {"bicubicSmoother", Resample::BicubicSmoother}, {"bicubicAutomatic", Resample::BicubicAutomatic},
    {"automaticInterpolation", Resample::Automatic}, {"preserveDetailsUpscale", Resample::PreserveDetails},
    {"deepUpscale", Resample::PreserveDetails},
};
std::optional<Resample> resampleOf(std::string_view id)
{
    const auto at = std::ranges::find(kMethods, id, [](const auto& m) { return std::string_view(m.first); });
    return at == std::end(kMethods) ? std::nullopt : std::optional(at->second);
}

int modeOf(const Descriptor& d, int absent)
{
    const std::string id = d.enumValue("Md  ");
    if (id.empty()) return d.get("Md  ") ? -2 : absent;
    const auto m = blendFromId(id);
    return m ? static_cast<int>(*m) : -2;
}

// Sélectionner et masquer : les noms récents des sorties, en dernier, se lisent seulement (PhotoCraft #31892)
constexpr std::pair<const char*, int> kRefineOutputs[] = {
    {"refineEdgeOutputSelection", 0}, {"refineEdgeOutputUserMask", 1}, {"refineEdgeOutputNewLayer", 2}, {"refineEdgeOutputNewLayerWithMask", 3},
    {"refineEdgeOutputNewDocument", 4}, {"refineEdgeOutputNewDocumentWithMask", 5},
    {"selectionOutputToSelection", 0}, {"selectionOutputToUserMask", 1}, {"selectionOutputToNewDocument", 4}};
// Les clés de l'ancien évènement (refineSelectionEdge), puis de celui d'aujourd'hui (smartBrushWorkspace)
constexpr const char* kRefineKeys[2][8] = {
    {"refineEdgeBorderRadius", "refineEdgeSmooth", "refineEdgeFeatherRadius", "refineEdgeBorderContrast", "refineEdgeChoke", "refineEdgeDeconAmount", "refineEdgeAutoRadius", "refineEdgeDecontaminate"},
    {"smartBrushRadius", "smartBrushSmooth", "smartBrushFeather", "smartBrushContrast", "smartBrushShiftEdge", "smartBrushDeconAmount", "smartBrushUseSmartRadius", "smartBrushDecontaminate"}};

Mapped playable(const std::vector<Op>& all)
{
    std::vector<std::string> values;
    for (const Op& o : all) values.push_back(value(o));
    return values.empty() ? Mapped{} : Mapped{stepOf(kActionPhotoshopStep, std::move(values))};
}

// Une longueur et son unité (Op::Unit) ; rien : autre chose, ou une unité inconnue
struct Length {
    double value = 0;
    int unit = Op::Pixels;
};
std::optional<Length> lengthOf(const Value* v)
{
    if (!v || !std::isfinite(v->number) || v->type != Value::Type::Unit) return std::nullopt;
    if (v->text == "#Pxl") return Length{v->number, Op::Pixels};
    if (v->text == "#Prc") return Length{v->number, Op::Percent};
    if (v->text == "#Rlt" || v->text == "#Pnt") return Length{v->number, Op::Points};
    return std::nullopt;
}
// Plusieurs longueurs de même unité
std::optional<std::vector<double>> lengths(const Descriptor& d, std::initializer_list<const char*> keys, int& unit)
{
    std::vector<double> out;
    for (const char* key : keys) {
        const auto l = lengthOf(d.get(key));
        if (!l || (!out.empty() && l->unit != unit)) return std::nullopt;
        unit = l->unit;
        out.push_back(l->value);
    }
    return out;
}

// Pourcentage de 0 à 100 ; −1 : illisible
double percentOf(const Descriptor& d, const char* key, double absent)
{
    const Value* v = d.get(key);
    if (!v) return absent;
    return v->isNumber() && v->number >= 0 && v->number <= 100 ? v->number : -1;
}

std::string rgbText(const Rgb& c) { return numberText(c[0]) + ";" + numberText(c[1]) + ";" + numberText(c[2]); }
std::string packed(const Descriptor& d)
{
    Writer w;
    writeDescriptor(w, d);
    return base64Encode(w.out);
}
std::optional<Descriptor> unpacked(const std::string& text)
{
    const auto raw = base64Decode(text);
    if (!raw) return std::nullopt;
    try {
        Reader r(*raw);
        return readDescriptor(r);
    } catch (const PsdError&) {
        return std::nullopt;
    }
}

constexpr const char* kLabels[] = {"None", "Rd  ", "Orng", "Ylw ", "Grn ", "Bl  ", "Vlt ", "Gry "}; // couleurs des calques, dans l'ordre d'Imagine

// Réglages d'un calque créé : mode, opacité, écrêtage et couleur d'étiquette
std::optional<LayerOptions> optionsOf(const Descriptor& d)
{
    LayerOptions o;
    o.mode = modeOf(d, static_cast<int>(BlendMode::Normal));
    const double opacity = percentOf(d, "Opct", 100);
    if (o.mode < 0 || o.mode == static_cast<int>(BlendMode::PassThrough) || opacity < 0) return std::nullopt;
    o.opacity = static_cast<int>(std::lround(opacity));
    if (const Value* v = d.get("Grup"); v && v->type != Value::Type::Boolean) return std::nullopt;
    o.clip = d.flag("Grup", false);
    if (d.get("Clr ")) {
        const auto at = std::ranges::find(kLabels, d.enumValue("Clr "), [](const char* c) { return std::string_view(c); });
        if (at == std::end(kLabels)) return std::nullopt;
        o.color = static_cast<int>(at - std::begin(kLabels));
    }
    return o;
}

// Les effets d'un descripteur « Lefx », quand Imagine les relit tous comme ils sont enregistrés (règles de PhotoCraft,
// steps_layer_style.rs)
bool readableEffects(const Descriptor& fx)
{
    static constexpr std::pair<const char*, const char*> kinds[] = {
        {"DrSh", "dropShadowMulti"}, {"IrSh", "innerShadowMulti"}, {"SoFi", "solidFillMulti"}, {"GrFl", "gradientFillMulti"}, {"FrFX", "frameFXMulti"},
        {"OrGl", ""}, {"IrGl", ""}, {"ebbl", ""}, {"ChFX", ""},
    };
    const Value *scale = fx.get("Scl "), *on = fx.get("masterFXSwitch");
    if ((scale && (scale->type != Value::Type::Unit || scale->text != "#Prc" || scale->number != 100)) || (on && !fx.flag("masterFXSwitch", false))) return false;
    const auto readable = [](std::string_view kind, const Value& v) {
        const Descriptor* e = v.desc();
        if (!e || !finite(*e)) return false;
        if (!e->flag("present", true)) return true;
        const std::string paint = e->enumValue("PntT");
        if (e->get("Ptrn") || paint == "Ptrn" || e->flag("useTexture", false)) return false; // le motif n'est pas dans le fichier
        const bool gradient = kind == "GrFl" || ((kind == "OrGl" || kind == "IrGl") && e->get("Grad")) || (kind == "FrFX" && paint == "GrFl");
        if (gradient) return plainGradient(*e);
        for (const char* key : {"Clr ", "hglC", "sdwC"})
            if (const Value* c = e->get(key); c && (!c->desc() || !colorFromDesc(*c->desc(), nullptr))) return false;
        for (const char* key : {"Md  ", "hglM", "sdwM"})
            if (e->get(key) && !blendFromId(e->enumValue(key))) return false;
        return true;
    };
    std::vector<std::string_view> seen;
    size_t count = 0;
    for (const auto& [key, v] : fx.items) {
        if (std::ranges::find(seen, key) != seen.end()) return false;
        seen.push_back(key);
        if (key == "Scl " || key == "masterFXSwitch" || key == "numModifyingFX") continue;
        const auto at = std::ranges::find_if(kinds, [&](const auto& k) { return key == k.first || (*k.second && key == k.second); });
        if (at == std::end(kinds)) return false;
        if (key == at->second) {
            if (v.type != Value::Type::List || !std::ranges::all_of(v.list, [&](const Value& e) { return readable(at->first, e); })) return false;
            count += v.list.size();
        } else {
            if (*at->second && fx.get(at->second)) return false;
            if (!readable(key, v)) return false;
            ++count;
        }
    }
    return count > 0;
}

// Une action peut ne dire que quelques réglages d'un effet : les autres prennent les valeurs de Photoshop, qu'elles n'aient
// pas la même valeur dans un fichier (mesurées dans Photoshop 28.1, le style relu après l'étape)
Descriptor completeEffects(const Descriptor& fx)
{
    Descriptor out(fx.classId);
    const auto color = [](float v) { return Value::obj(colorToDesc({v, v, v})); };
    const auto prc = [](double v) { return Value::unit("#Prc", v); };
    for (const auto& [key, v] : fx.items) {
        if (key == "gagl" || key == "globalAltitude") continue; // éclairage global du document
        const Descriptor* e = v.desc();
        if (!e || (key != "DrSh" && key != "ebbl")) {
            out.with(key, v);
            continue;
        }
        Descriptor full = *e;
        const auto add = [&](const char* name, Value value) {
            if (!full.get(name)) full.with(name, std::move(value));
        };
        if (key == "DrSh") {
            std::erase_if(full.items, [](const auto& item) { return item.first == "Intn"; }); // Photoshop l'ignore
            add("Md  ", Value::enumeration("BlnM", "Mltp"));
            add("Clr ", color(0));
            add("Opct", prc(75));
            add("AntA", Value::boolean(true));
        } else {
            const double size = num(full, "blur", 5);
            // Ancien réglage : la hauteur du biseau en pixels, au lieu de sa profondeur
            if (const auto height = full.number("srgh"); height && !full.get("srgR") && size > 0) add("srgR", prc(*height / size * 100));
            std::erase_if(full.items, [](const auto& item) { return item.first == "srgh"; });
            add("bvlS", Value::enumeration("BESl", "OtrB"));
        }
        out.with(key, Value::obj(std::move(full)));
    }
    return out;
}

// Les effets d'un calque, avec l'éclairage global du document s'ils le disent
std::optional<Op> styleOp(const Descriptor& fx)
{
    Op o{.kind = Op::Kind::Style};
    for (const auto& [key, at, limit] : {std::tuple{"gagl", size_t{0}, 360.0}, std::tuple{"globalAltitude", size_t{2}, 90.0}}) {
        const Value* v = fx.get(key);
        if (!v) continue;
        if (v->type != Value::Type::Unit || v->text != "#Ang" || !(std::abs(v->number) <= limit)) return std::nullopt;
        o.v[at] = 1;
        o.v[at + 1] = v->number;
    }
    const Descriptor all = completeEffects(fx);
    if (!readableEffects(all)) return std::nullopt;
    o.text = packed(all);
    return o;
}

// Une source d'Opérations
std::string calculationCode(const Refs& r)
{
    static constexpr std::string_view colors[] = {"Rd  ", "Grn ", "Bl  "};
    if (r.size() == 1 && is(r[0], "Chnl")) return "t";
    if (r.size() == 1 && r[0].kind == "name" && r[0].classId == "Chnl" && !r[0].value.empty()) return "c" + r[0].value;
    if (r.size() == 2 && r[0].kind == "Enmr" && r[0].classId == "Chnl" && is(r[1], "Lyr ", "Mrgd"))
        if (const auto at = std::ranges::find(colors, r[0].value); at != std::end(colors)) return "m" + std::to_string(at - std::begin(colors));
    return {};
}

// Opérations. Seulement les modes où l'ordre des deux sources ne compte pas : l'autre n'est pas mesuré.
std::optional<Op> calculationOp(const Descriptor& d, bool selection)
{
    static constexpr std::pair<const char*, int> modes[] = {
        {"Add ", -1}, {"Dfrn", int(BlendMode::Difference)}, {"Mltp", int(BlendMode::Multiply)}, {"Scrn", int(BlendMode::Screen)}, {"Drkn", int(BlendMode::Darken)}, {"Lghn", int(BlendMode::Lighten)}};
    const std::string how = d.enumValue("Clcl");
    const auto mode = std::ranges::find(modes, how, [](const auto& m) { return std::string_view(m.first); });
    const std::string first = calculationCode(refsOf(d, "T   ")), second = calculationCode(refsOf(d, "Src2"));
    const double scale = num(d, "Scl ", 1), offset = num(d, "Ofst", 0);
    if (d.classId != "Clcl" || !only(d, {"T   ", "Clcl", "Src2", "Scl ", "Ofst"}) || mode == std::end(modes) || first.empty() || second.empty()) return std::nullopt;
    if (!(scale >= 1 && scale <= 2) || !(std::abs(offset) <= 255) || (mode->second >= 0 && (scale != 1 || offset != 0))) return std::nullopt;
    return Op{.kind = Op::Kind::Calculation, .v = {double(mode->second), double(selection), scale, offset}, .text = joined(first, second)};
}

// D'où vient une sélection chargée
std::optional<Op> channelSource(const Refs& r)
{
    if (r.empty() || r.size() > 2) return std::nullopt;
    Op o{.kind = Op::Kind::LoadChannel};
    if (r[0].kind == "name" && r[0].classId == "Chnl" && r.size() == 1) {
        o.v[1] = Op::Channel;
        o.text = r[0].value;
        return o;
    }
    if (r[0].kind != "Enmr" || r[0].classId != "Chnl") return std::nullopt;
    const std::string& what = r[0].value;
    if (what == "Trgt" && r.size() == 1) o.v[1] = Op::Target;
    else if (what == "Trsp" || what == "Msk ") {
        o.v[1] = what == "Trsp" ? Op::Transparency : Op::LayerMask;
        if (r.size() == 2) {
            if (r[1].kind == "name" && r[1].classId == "Lyr ") o.text = r[1].value;
            else if (!is(r[1], "Lyr ")) return std::nullopt;
        }
    } else if ((what == "RGB " || what == "Cmps") && r.size() == 1) o.v[1] = Op::Composite;
    else return std::nullopt;
    return o;
}

int combineOf(std::string_view code)
{
    return code == "Add " || code == "AddT" ? Op::Add : code == "Sbtr" || code == "SbtF" ? Op::Subtract : code == "Intr" || code == "IntW" ? Op::Intersect : Op::Replace;
}

// Une forme de sélection tracée : rectangle, ellipse, polygone ou point de baguette magique
Mapped shapeStep(const Descriptor& d, int combine)
{
    const Descriptor* to = d.obj("T   ");
    if (!to || !isSelection(refOf(d, "null"))) return {};
    if (const Value* anti = d.get("AntA"); anti && anti->type != Value::Type::Boolean) return {};
    const bool antialias = d.flag("AntA", true);
    double feather = 0; // « Contour progressif » de la barre d'options
    if (const Value* f = d.get("Fthr")) {
        if (f->type != Value::Type::Unit || f->text != "#Pxl" || !(f->number >= 0 && f->number <= 1000)) return {};
        feather = f->number;
    }
    if (to->classId == "Rctn" || to->classId == "Elps") {
        int unit = 0;
        const auto v = lengths(*to, {"Top ", "Left", "Btom", "Rght"}, unit);
        if (!v || !only(*to, {"Top ", "Left", "Btom", "Rght"}) || !only(d, {"null", "T   ", "AntA", "Fthr"})) return {};
        const int shape = to->classId == "Rctn" ? 0 : antialias ? 1 : 2;
        return playable({.kind = Op::Kind::Select, .v = {double(shape + 10 * combine), (*v)[0], (*v)[1], (*v)[2], (*v)[3], double(unit)}, .text = feather > 0 ? numberText(feather) : std::string()});
    }
    if (to->classId == "Plgn" && only(*to, {"Pts "}) && only(d, {"null", "T   ", "AntA", "Fthr"})) {
        const Value* pts = to->get("Pts ");
        Op o{.kind = Op::Kind::Polygon, .v = {double(combine), 0, double(antialias), feather}};
        size_t count = 0;
        int unit = -1;
        const auto add = [&](double x, double y) { o.text += (count++ ? ";" : "") + numberText(x) + ";" + numberText(y); };
        if (pts && pts->type == Value::Type::ObjectArray && !pts->object.empty()) {
            const Value *x = pts->object[0].get("Hrzn"), *y = pts->object[0].get("Vrtc");
            if (!x || !y || x->type != Value::Type::Units || y->type != Value::Type::Units || x->text != y->text || x->numbers.size() != y->numbers.size()) return {};
            unit = x->text == "#Pxl" ? Op::Pixels : x->text == "#Prc" ? Op::Percent : x->text == "#Rlt" ? Op::Points : -1;
            for (size_t k = 0; k < x->numbers.size(); ++k) {
                if (!std::isfinite(x->numbers[k]) || !std::isfinite(y->numbers[k])) return {};
                add(x->numbers[k], y->numbers[k]);
            }
        } else if (pts && pts->type == Value::Type::List) {
            for (const Value& p : pts->list) {
                int here = 0;
                const auto v = p.desc() ? lengths(*p.desc(), {"Hrzn", "Vrtc"}, here) : std::nullopt;
                if (!v || (count && here != unit)) return {};
                unit = here;
                add((*v)[0], (*v)[1]);
            }
        }
        if (unit < 0 || count < 3 || count > 100000) return {};
        o.v[1] = unit;
        return playable(o);
    }
    if (to->classId == "Pnt " && only(*to, {"Hrzn", "Vrtc"}) && only(d, {"null", "T   ", "Tlrn", "AntA", "Cntg", "Mrgd"})) {
        int unit = 0;
        const auto v = lengths(*to, {"Hrzn", "Vrtc"}, unit);
        const double tolerance = num(d, "Tlrn", 32);
        if (!v || !(tolerance >= 0 && tolerance <= 255)) return {};
        for (const char* key : {"Cntg", "Mrgd"})
            if (const Value* b = d.get(key); b && b->type != Value::Type::Boolean) return {};
        const bool told = combine != Op::Replace || d.get("Cntg") || d.get("Mrgd");
        const int flags = told ? Op::Recorded | combine | (d.flag("Cntg", true) ? 0 : Op::AnyPlace) | (d.flag("Mrgd", false) ? Op::AllLayers : 0) : 0;
        return playable({.kind = Op::Kind::Wand, .v = {(*v)[0], (*v)[1], double(unit), tolerance, double(antialias), double(flags)}});
    }
    return {};
}

// « Pth  » : un fichier, son chemin en UTF-16 (« txtu » et deux longueurs, en petit-boutiste). Seuls les chemins absolus
// de ce système se jouent : un chemin Windows ou un alias Macintosh ne désigne rien ici.
std::string pathOf(const Value* v)
{
    if (!v || v->type != Value::Type::Path) return {};
    const Bytes& data = v->raw;
    if (data.size() < 14 || data.size() % 2 || data.size() > 65536 || !std::equal(data.begin(), data.begin() + 4, "txtu")) return {};
    std::vector<uint16_t> name;
    for (size_t i = 12; i + 1 < data.size(); i += 2) {
        const auto ch = static_cast<uint16_t>(data[i] | data[i + 1] << 8);
        if (!ch) break;
        name.push_back(ch);
    }
    std::string text = fromUtf16(name);
    return text.starts_with('/') && text.find_first_of("\n\r\x1f") == std::string::npos ? text : std::string();
}

// Un fichier, comme pathOf le lit
Value pathValue(const std::string& path)
{
    const auto name = toUtf16(path);
    const auto count = static_cast<uint32_t>(name.size() + 1);
    Value v;
    v.type = Value::Type::Path;
    v.raw.assign({'t', 'x', 't', 'u'});
    for (const uint32_t n : {12 + 2 * count, count})
        for (int k = 0; k < 4; ++k) v.raw.push_back(static_cast<uint8_t>(n >> 8 * k));
    for (const uint16_t c : name) v.raw.push_back(static_cast<uint8_t>(c)), v.raw.push_back(static_cast<uint8_t>(c >> 8));
    v.raw.insert(v.raw.end(), {0, 0});
    return v;
}

// Un fichier d'action se partage : seul un fichier local, par son chemin entier ; ni partage de réseau, ni chemin coupé par un zéro
// (PhotoCraft 118b18fbc6)
std::string localPath(const Value* v)
{
    std::string path = pathOf(v);
    return path.empty() || path.starts_with("//") || path.starts_with("\\\\") || pathValue(path).raw != v->raw ? std::string() : path;
}

struct SaveFormat {
    const char* cls;
    std::vector<std::string_view> suffixes;
};
const SaveFormat kSaveFormats[] = {
    {"Pht3", {"psd"}}, {"Pht8", {"psb"}}, {"PNGF", {"png"}}, {"JPEG", {"jpg", "jpeg"}}, {"TIFF", {"tif", "tiff"}}, {"BMPF", {"bmp"}}, {"WebPFormat", {"webp"}},
    {"PhtP", {"pdf"}},  {"GFFr", {"gif"}},
};

// Photoshop PDF : le préréglage « High Quality Print », le seul que montrent ses propres actions. Les pixels d'un PDF d'Imagine
// n'y perdent rien ; un mot de passe, une autre compression ou la modification dans Photoshop restent à Photoshop
bool plainPdf(const Descriptor& as)
{
    return only(as, {"pdfPresetFilename", "description", "pdfCompressionType", "pdfDownsampleResolution", "pdfThresholdResolution", "pdfRegistryName"}) &&
           as.text("pdfPresetFilename").value_or("") == "High Quality Print" && (!as.get("pdfCompressionType") || num(as, "pdfCompressionType", -1) == 7);
}

// GIF non entrelacé. Un document à plus de 256 couleurs y passe par les couleurs indexées (« T   ») : seule la palette exacte,
// sans tramage, ne laisse rien à l'appréciation de Photoshop
bool plainGif(const Descriptor& as, const Descriptor& d)
{
    if (!only(as, {"Intr"}) || as.flag("Intr", false)) return false;
    const Value* colors = d.get("T   ");
    const Descriptor* table = d.obj("T   ");
    return !colors || (table && table->classId == "IndC" && only(*table, {"Plt ", "FrcC", "Trns", "MttC"}) && table->enumValue("Plt ") == "Exct" && table->flag("Trns", true) &&
                       (!table->get("MttC") || table->enumValue("MttC") == "None"));
}

Mapped saveStep(const Descriptor& d)
{
    if (!d.get("As  ") && !d.get("In  ") && only(d, {"DocI"})) return {stepOf("file.save")};
    const Descriptor* format = d.obj("As  ");
    std::string path = pathOf(d.get("In  "));
    if (!format || path.empty() || !only(d, {"As  ", "In  ", "T   ", "DocI", "Cpy ", "LwCs", "DIDr", "saveStage"}) || d.get("saveStage")) return {};
    const auto known = std::ranges::find(kSaveFormats, format->classId, [](const SaveFormat& f) { return std::string_view(f.cls); });
    if (known == std::end(kSaveFormats)) return {};
    if (d.get("T   ") && format->classId != "GFFr") return {};
    // Les réglages du format : la qualité d'un JPEG, et ceux qui sont déjà les siens
    double quality = -1;
    if (format->classId == "JPEG") {
        quality = num(*format, "EQlt", 8);
        if (!only(*format, {"EQlt", "MttC"}) || !(quality >= 0 && quality <= 12) || (format->get("MttC") && format->enumValue("MttC") != "None")) return {};
    } else if (format->classId == "PhtP") {
        if (!plainPdf(*format)) return {};
    } else if (format->classId == "GFFr") {
        if (!plainGif(*format, d)) return {};
    } else if (!format->items.empty()) return {};
    const bool folder = d.flag("DIDr", path.ends_with('/')), copy = d.flag("Cpy ", false);
    if (!folder) {
        const size_t dot = path.rfind('.');
        if (dot == std::string::npos || dot < path.rfind('/') + 2) return {};
        std::string suffix = path.substr(dot + 1);
        std::ranges::transform(suffix, suffix.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
        if (std::ranges::find(known->suffixes, suffix) == known->suffixes.end()) return {};
    }
    return playable({.kind = Op::Kind::Save, .v = {double(copy), double(folder), quality}, .text = joined(path, std::string(known->suffixes[0]))});
}

// Ouvrir : un chemin de ce système, sans autre réglage. CS6 donne au descripteur la classe de l'évènement (PhotoCraft #17196)
Mapped openStep(const Descriptor& d)
{
    const std::string path = pathOf(d.get("null"));
    if (path.empty() || !only(d, {"null"}) || (!d.classId.empty() && d.classId != "null" && d.classId != "Opn ")) return {};
    return playable({.kind = Op::Kind::Open, .text = joined(path, "")});
}

// Recadrage de perspective : les coins et le centre optique, en pixels (un pourcentage en est aussi) ou en points, lus à la
// résolution du document pendant la lecture (PhotoCraft #18088)
Mapped perspectiveCropStep(const Descriptor& d)
{
    const Descriptor* quad = d.obj("T   ");
    if ((d.classId != "null" && d.classId != "perspectiveCrop") || !only(d, {"T   ", "Wdth", "Hght", "Rslt"}) || !quad || quad->classId != "quadrilateral" ||
        !only(*quad, {"Cntr", "quadCorner0", "quadCorner1", "quadCorner2", "quadCorner3"}))
        return {};
    Op o{.kind = Op::Kind::PerspectiveCrop};
    int points = 0;
    for (const char* key : {"quadCorner0", "quadCorner1", "quadCorner2", "quadCorner3", "Cntr"}) {
        const Descriptor* p = quad->obj(key);
        if (!p || p->classId != (key[0] == 'C' ? "Pnt " : "Ofst") || !only(*p, {"Hrzn", "Vrtc"})) return {};
        for (const char* axis : {"Hrzn", "Vrtc"}) {
            const Value* v = p->get(axis);
            if (!v || !std::isfinite(v->number) || (v->type != Value::Type::Double && v->type != Value::Type::Unit)) return {};
            const bool inPoints = v->type == Value::Type::Unit && v->text == "#Pnt";
            if (v->type == Value::Type::Unit && !inPoints && v->text != "#Pxl" && v->text != "#Prc") return {};
            points += inPoints;
            o.text += (o.text.empty() ? "" : ";") + numberText(v->number);
        }
    }
    if (points != 0 && points != 10) return {}; // deux unités dans le même cadre
    o.v[3] = points != 0;
    if (const Value* v = d.get("Rslt")) {
        if ((v->type != Value::Type::Double && !(v->type == Value::Type::Unit && v->text == "#Rsl")) || !(v->number == 0 || v->number >= 1)) return {};
        o.v[2] = std::min(v->number, 32768.0);
    }
    for (const size_t k : {size_t(0), size_t(1)}) {
        const Value* v = d.get(k == 0 ? "Wdth" : "Hght");
        if (!v) continue;
        const bool inPoints = v->type == Value::Type::Unit && v->text == "#Pnt";
        if (!std::isfinite(v->number) || (v->type != Value::Type::Double && !(v->type == Value::Type::Unit && (inPoints || v->text == "#Pxl")))) return {};
        if (inPoints && o.v[2] == 0) return {}; // rien ne dit combien de pixels
        const double size = inPoints ? v->number * o.v[2] / 72 : v->number;
        o.v[k] = v->number == 0 ? 0 : std::max(1.0, std::round(size));
        if (o.v[k] > 300000) return {};
    }
    return {stepOf(kActionPhotoshopStep, {value(o)}, true)}; // sa boîte ouvre l'outil sur le cadre
}

// Les éléments de la dénomination, dans l'ordre de BatchName
constexpr const char* kBatchNames[] = {"Nm  ", "lowerCase", "upperCase", "oneDigit", "twoDigit", "threeDigit", "fourDigit", "lowerCaseSerial", "upperCaseSerial",
                                       "ddmmyy", "mmdd", "mmddyy", "yymmdd", "yyyymmdd", "yyddmm", "ddmm", "lowerCaseExtension", "upperCaseExtension"};
static_assert(std::size(kBatchNames) == static_cast<size_t>(BatchName::None));

// Traitement par lots d'un dossier vers un dossier, ou Enregistrer et fermer (PhotoCraft #17198)
Mapped batchStep(const Descriptor& d)
{
    if (!only(d, {"null", "OvrO", "Fldr", "suppressWarnings", "suppressOpenOptions", "Usng", "T   ", "SvAn", "Ovrd", "fileNamingRules"})) return {};
    BatchStep b;
    bool save = false;
    for (const auto& [key, to] : std::initializer_list<std::pair<const char*, bool*>>{
             {"OvrO", &b.overrideOpen}, {"Fldr", &b.subfolders}, {"suppressWarnings", &b.quietProfiles}, {"suppressOpenOptions", &b.quietOpen}, {"SvAn", &save}, {"Ovrd", &b.overrideSave}}) {
        const Value* v = d.get(key);
        if (v && v->type != Value::Type::Boolean) return {};
        *to = v && v->number != 0;
    }
    b.input = pathOf(d.get("null"));
    b.output = pathOf(d.get("T   "));
    b.to = save ? BatchStep::To::SaveAndClose : BatchStep::To::Folder;
    if (b.input.empty() || (save ? d.get("T   ") != nullptr || b.overrideSave : b.output.empty())) return {};
    const Refs r = refsOf(d, "Usng");
    const auto named = [](const Ref& f, std::string_view cls) { return f.kind == "name" && f.classId == cls && !f.value.empty() && f.value.find('\x1f') == std::string::npos; };
    if (r.empty() || r.size() > 2 || !named(r[0], "Actn") || (r.size() == 2 && !named(r[1], "ASet"))) return {};
    b.action = r[0].value;
    if (r.size() == 2) b.set = r[1].value;
    if (d.get("fileNamingRules")) {
        const Descriptor* rules = d.obj("fileNamingRules");
        if (!rules || rules->classId != "fileNamingRules" || !only(*rules, {"fileNamingComponents", "Strt", "Mcnt", "Win ", "unix"})) return {};
        const auto* items = rules->list("fileNamingComponents");
        if (!items || items->empty() || items->size() > 6) return {};
        b.naming.clear();
        for (const Value& item : *items) {
            const Descriptor* c = item.desc();
            // Photoshop CS6 nomme chaque élément comme la liste
            if (!c || (c->classId != "fileNamingComponent" && c->classId != "fileNamingComponents") || c->items.size() != 1) return {};
            if (const auto text = c->text("Txt ")) {
                if (text->size() > 255 || text->find_first_of("\x1e\x1f") != std::string::npos) return {};
                b.naming.push_back({BatchName::Text, *text});
                continue;
            }
            const Value* v = c->get("component");
            if (!v || v->type != Value::Type::Enum || v->text != "fileNamingComponent") return {};
            const auto at = std::ranges::find(kBatchNames, v->id, [](const char* n) { return std::string_view(n); });
            if (at == std::end(kBatchNames)) return {};
            b.naming.push_back({static_cast<BatchName>(at - std::begin(kBatchNames)), {}});
        }
        if (const Value* v = rules->get("Strt")) {
            if (v->type != Value::Type::Integer || v->number < 1) return {};
            b.startSerial = static_cast<int>(v->number);
        }
        for (const auto& [key, to] : std::initializer_list<std::pair<const char*, bool*>>{{"Win ", &b.compat.windows}, {"Mcnt", &b.compat.mac}, {"unix", &b.compat.unixLike}}) {
            const Value* v = rules->get(key);
            if (v && v->type != Value::Type::Boolean) return {};
            if (v) *to = v->number != 0;
        }
    }
    return {stepOf("file.automate.batch", {value(batchOp(b))}, true)};
}

// Transformation manuelle
Mapped transformStep(const Descriptor& d)
{
    const auto r = refOf(d, "null");
    const bool outline = isSelection(r);
    if ((d.get("null") && !outline && !is(r, "Lyr ")) || !finite(d)) return {};
    if (!only(d, {"null", "FTcs", "Ofst", "Pstn", "Rltv", "Wdth", "Hght", "Angl", "Intr", "Cpy ", "Lnkd", "Usng"}) || (d.get("Ofst") && d.get("Pstn"))) return {};
    if (d.get("Pstn") && !d.flag("Rltv", false)) return {}; // une position absolue dépend du cadre d'origine
    int flags = outline ? Op::Outline : 0;
    static constexpr const char* corners[] = {"Qcsa", "Qcs0", "Qcs1", "Qcs2", "Qcs3", "Qcs4", "Qcs5", "Qcs6", "Qcs7"};
    if (d.get("FTcs")) {
        const auto at = std::ranges::find(corners, d.enumValue("FTcs"), [](const char* c) { return std::string_view(c); });
        if (at == std::end(corners)) return {};
        flags |= static_cast<int>(at - std::begin(corners));
    }
    Op o{.kind = Op::Kind::Transform, .v = {100, 100}};
    if (const Value* by = d.get("Ofst") ? d.get("Ofst") : d.get("Pstn")) {
        int unit = 0;
        const auto v = by->desc() ? lengths(*by->desc(), {"Hrzn", "Vrtc"}, unit) : std::nullopt;
        if (!v || unit == Op::Percent || !only(*by->desc(), {"Hrzn", "Vrtc"})) return {};
        for (size_t k = 0; k < 2; ++k) o.v[3 + k] = std::abs((*v)[k]) < 1e-6 ? 0 : (*v)[k];
        if (unit == Op::Points) flags |= Op::InPoints;
    }
    size_t k = 0;
    for (const char* key : {"Wdth", "Hght"}) {
        const Value* v = d.get(key);
        if (v && (v->type != Value::Type::Unit || v->text != "#Prc" || std::abs(v->number) < 0.01 || std::abs(v->number) > 30000)) return {};
        if (v) o.v[k] = v->number;
        ++k;
    }
    o.v[2] = num(d, "Angl", 0);
    if (d.get("Usng")) { // perspective, en pourcentage par point autour du point de référence (mesurée dans Photoshop 28.1)
        const Descriptor* p = d.obj("Usng");
        int unit = 0;
        const auto v = p && only(*p, {"Hrzn", "Vrtc"}) ? lengths(*p, {"Hrzn", "Vrtc"}, unit) : std::nullopt;
        if (!v || unit != Op::Percent) return {};
        if ((*v)[0] != 0 || (*v)[1] != 0) o.text = numberText((*v)[0]) + ";" + numberText((*v)[1]);
    }
    if (d.get("Intr")) {
        const auto how = resampleOf(d.enumValue("Intr"));
        if (!how) return {};
        const Resample method = *how == Resample::Automatic ? Resample::BicubicAutomatic : *how == Resample::PreserveDetails ? Resample::Bicubic : *how;
        flags += Op::MethodShift * (1 + static_cast<int>(method));
    }
    if (d.flag("Cpy ", false)) {
        if (outline) return {};
        flags |= Op::Copy;
    }
    o.v[5] = flags;
    return playable(o);
}

// Un texte de point, d'un seul style, dont tous les réglages ont un équivalent (voir newText)
bool readableText(const Descriptor& t);

// Un calque de remplissage de motif ; ses pixels sont ceux de la bibliothèque
std::optional<FillContent> namedPattern(const Descriptor& d)
{
    const Descriptor* p = d.obj("Ptrn");
    FillContent f{.kind = FillContent::Kind::Pattern};
    f.patternName = p ? p->text("Nm  ").value_or("") : std::string(); // les bibliothèques d'Imagine nomment leurs motifs, sans identifiant
    const double scale = num(d, "Scl ", 100), angle = num(d, "Angl", 0);
    if ((d.get("Ptrn") && f.patternName.empty()) || !(scale >= 1 && scale <= 1000) || !(std::abs(angle) <= 180)) return std::nullopt;
    f.scale = static_cast<float>(scale / 100);
    f.patternAngle = static_cast<float>(angle);
    f.align = d.flag("Algn", true);
    return f;
}

// Un calque de réglage ; with : son objet AdjL
Mapped adjustmentLayerStep(const Descriptor& with)
{
    if (!only(with, {"Type", "Nm  ", "Opct", "Md  ", "Grup", "Clr "})) return {};
    const auto options = optionsOf(with);
    const Value* type = with.get("Type");
    const bool plain = type && type->type == Value::Type::Class;
    const Descriptor* t = type ? type->desc() : nullptr;
    if (!options || (!plain && !t)) return {};
    const std::string cls = plain ? type->id : t->classId;
    const auto named = [&](const Adjustment& adj) {
        std::vector<std::string> v{smartAdjustmentValue(adj)};
        if (*options != LayerOptions{}) v.push_back(value(*options));
        if (const auto n = with.text("Nm  ")) v.push_back("l:" + *n);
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

Mapped newLayerStep(const Descriptor& with)
{
    if (!only(with, {"Nm  ", "Opct", "Md  ", "Grup", "Clr ", "FlNt"})) return {};
    const auto o = optionsOf(with);
    if (!o) return {};
    const std::string name = with.text("Nm  ").value_or("");
    std::vector<std::string> values{value(Op{.kind = Op::Kind::NewLayer, .v = {double(o->mode), double(o->opacity), double(o->clip), double(with.flag("FlNt", false)), double(o->color)}, .text = name})};
    if (!name.empty()) values.push_back("l:" + name); // la boîte, si l'étape la demande
    return {stepOf("layer.new.layer", std::move(values), true)};
}

Mapped newDocumentStep(const Descriptor& d)
{
    const Value* mode = d.get("Md  ");
    int unit = 0;
    const auto size = lengths(d, {"Wdth", "Hght"}, unit);
    const double resolution = num(d, "Rslt", 72);
    const std::string fill = d.enumValue("Fl  ");
    const char background = fill == "Wht " ? 'w' : fill == "BckC" ? 'b' : fill == "Trns" ? 't' : 0;
    if (!only(d, {"Nm  ", "Md  ", "Wdth", "Hght", "Rslt", "Fl  ", "Dpth", "pixelScaleFactor"}) || !mode || mode->type != Value::Type::Class || mode->id != "RGBM") return {};
    if (!size || unit == Op::Percent || !((*size)[0] > 0) || !((*size)[1] > 0) || !(resolution > 0 && resolution < 30000) || !background) return {};
    if (num(d, "Dpth", 8) != 8 || num(d, "pixelScaleFactor", 1) != 1) return {};
    return playable({.kind = Op::Kind::NewDocument, .v = {(*size)[0], (*size)[1], resolution, double(background), double(unit)}, .text = d.text("Nm  ").value_or("")});
}

Mapped newObjectStep(const Descriptor& d, const Descriptor& fresh)
{
    if (fresh.classId == "Lyr " && only(d, {"Nw  "})) return newLayerStep(fresh);
    // L'évènement nomme les pixels sélectionnés : la copie les prend aussi à une forme (PhotoCraft #27743)
    if (fresh.classId == "Lyr " && only(d, {"Nw  ", "Usng", "Cpy "}) && d.enumValue("Usng") == "Slct") {
        const char* command = d.flag("Cpy ", false) ? "layer.new.layerViaCopy" : "layer.new.layerViaCut";
        if (fresh.items.empty()) return d.flag("Cpy ", false) ? Mapped{stepOf(command, {kSelectedPixels})} : Mapped{stepOf(command)};
        // Le nom, l'opacité, le mode et la couleur donnés au nouveau calque ; -1 : celui d'une copie sans réglage
        const auto o = optionsOf(fresh);
        if (!only(fresh, {"Nm  ", "Opct", "Md  ", "Clr "}) || !o) return {};
        const Op look{.kind = Op::Kind::NewLayer, .v = {fresh.get("Md  ") ? double(o->mode) : -1., fresh.get("Opct") ? percentOf(fresh, "Opct", 100) : -1., 0, 0, fresh.get("Clr ") ? double(o->color) : -1.},
                      .text = fresh.text("Nm  ").value_or("")};
        return {stepOf(command, {kSelectedPixels, value(look)})};
    }
    if (fresh.classId == "AdjL" && only(d, {"Nw  "})) return adjustmentLayerStep(fresh);
    if (fresh.classId == "Dcmn" && only(d, {"Nw  ", "DocI"})) return newDocumentStep(fresh);
    if (fresh.classId == "Chnl" && only(d, {"Nw  "})) {
        const std::string shown = fresh.enumValue("ClrI");
        const double opacity = percentOf(fresh, "Opct", 50);
        const Descriptor* c = fresh.obj("Clr ");
        const auto rgb = c ? colorFromDesc(*c, nullptr) : std::optional<Rgb>({1, 0, 0});
        if (!only(fresh, {"Nm  ", "ClrI", "Clr ", "Opct"}) || (!shown.empty() && shown != "MskA" && shown != "SlcA") || opacity < 0 || !rgb) return {};
        return playable({.kind = Op::Kind::NewChannel, .v = {double(shown == "SlcA"), (*rgb)[0], (*rgb)[1], (*rgb)[2], opacity}, .text = fresh.text("Nm  ").value_or("")});
    }
    if (fresh.classId == "Gd  " && only(d, {"Nw  ", "null", "guideTarget"}) && (!d.get("guideTarget") || d.enumValue("guideTarget") == "guideTargetCanvas")) {
        const auto at = lengthOf(fresh.get("Pstn"));
        const std::string way = fresh.enumValue("Ornt"), kind = fresh.enumValue("Knd ");
        if (!at || (way != "Hrzn" && way != "Vrtc") || (!kind.empty() && kind != "Dcmn")) return {};
        if (!only(fresh, {"Pstn", "Ornt", "Knd ", "null", "GdCA", "GdCR", "GdCG", "GdCB"})) return {};
        return playable({.kind = Op::Kind::Guide, .v = {double(way == "Vrtc"), at->value, double(at->unit)}});
    }
    return {};
}

Mapped makeStep(const Descriptor& d)
{
    if (const Descriptor* fresh = d.obj("Nw  ")) return newObjectStep(d, *fresh);
    if (const Value* fresh = d.get("Nw  ")) { // masque de fusion
        if (const Descriptor* from = d.obj("Usng"); from && fresh->type == Value::Type::Class && fresh->id == "Chnl" && only(d, {"Nw  ", "Usng"})) { // Opérations
            const auto o = calculationOp(*from, false);
            return o ? playable(*o) : Mapped{};
        }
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
        return only(d, {"null", "Usng"}) ? newLayerStep(with ? *with : Descriptor()) : Mapped{};
    }
    if (r->classId == "layerSection") {
        if (!only(d, {"null", "Usng", "Nm  ", "layerSectionStart", "layerSectionEnd", "From"}) || (with && !only(*with, {"Nm  "}))) return {};
        if (d.get("From")) {
            if (!is(refOf(d, "From"), "Lyr ")) return {};
            const auto title = with ? with->text("Nm  ") : d.text("Nm  ");
            return title ? playable({.kind = Op::Kind::Group, .text = *title}) : Mapped{stepOf("layer.groupLayers")};
        }
        return {stepOf("layer.new.group", name(with ? with : &d), true)};
    }
    if (r->classId == "SnpS") {
        const std::string from = d.enumValue("Usng");
        const int what = from.empty() || from == "FllD" ? 0 : from == "MrgL" ? 1 : from == "CrnL" ? 2 : -1;
        if (what < 0 || !only(d, {"null", "From", "Usng", "Nm  "})) return {};
        return playable({.kind = Op::Kind::Snapshot, .v = {double(what)}, .text = d.text("Nm  ").value_or("")});
    }
    if (r->classId == "AdjL" && with && only(d, {"null", "Usng", "_options"})) return adjustmentLayerStep(*with);
    if (r->classId == "contentLayer" && with && only(d, {"null", "Usng"}) && only(*with, {"Nm  ", "Opct", "Md  ", "Grup", "Clr ", "Type"})) {
        const auto options = optionsOf(*with);
        const Descriptor* type = with->obj("Type");
        if (!options || !type) return {};
        if (type->classId == "patternLayer") { // le motif, l'échelle, l'angle et le lien ; un motif sans nom ni identifiant : rien (PhotoCraft)
            if (!only(*type, {"Ptrn", "Scl ", "Angl", "Algn"}) || !namedPattern(*type)) return {};
            return playable({.kind = Op::Kind::NewFill, .v = {double(options->mode), double(options->opacity), double(options->clip), 0, double(options->color), 2},
                             .text = joined(with->text("Nm  ").value_or(""), packed(*type))});
        }
        const bool gradient = type->classId == "gradientLayer";
        if (gradient ? !plainGradient(*type) || !only(*type, {"Grad", "Angl", "Type", "Scl ", "Rvrs", "Dthr", "Algn", "Ofst", "gradientsInterpolationMethod"})
                     : type->classId != "solidColorLayer" || !only(*type, {"Clr "}) || !fillFromDesc("SoCo", *type, Context{}))
            return {};
        return playable({.kind = Op::Kind::NewFill, .v = {double(options->mode), double(options->opacity), double(options->clip), 0, double(options->color), double(gradient)},
                         .text = joined(with->text("Nm  ").value_or(""), packed(*type))});
    }
    if (r->classId == "TxLr" && with && only(d, {"null", "Usng"}) && readableText(*with)) return playable({.kind = Op::Kind::NewText, .text = packed(*with)});
    if (r->classId == "Path" && only(d, {"null", "From"}) && is(refOf(d, "From"), "TxLr")) return {stepOf("type.createWorkPath")};
    if (r->classId == "Path" && only(d, {"null", "Nm  "})) return playable({.kind = Op::Kind::NewPath, .text = d.text("Nm  ").value_or("")});
    if (r->classId == "Path" && only(d, {"null", "From", "Nm  "}) && isProp(refOf(d, "From"), "Path", "WrPt")) return playable({.kind = Op::Kind::SavePath, .text = d.text("Nm  ").value_or("")});
    if (r->classId == "Path" && only(d, {"null", "From", "Tlrn"}) && isSelection(refOf(d, "From"))) {
        const Value* t = d.get("Tlrn");
        if (!t || t->type != Value::Type::Unit || t->text != "#Pxl" || !(t->number >= 0.5 && t->number <= 10)) return {};
        return playable({.kind = Op::Kind::WorkPath, .v = {t->number}});
    }
    return {};
}

// « T    » d'une affectation du tracé de travail : ses composants, chacun rempli en pair-impair (mesuré par PhotoCraft,
// steps_path.rs)
constexpr size_t kMaxKnots = 4096;
std::optional<Path> pathFromList(const Descriptor& d)
{
    const auto* components = d.list("T   ");
    if (!components || components->empty() || components->size() > kMaxKnots) return std::nullopt;
    const auto point = [](const Value* v) -> std::optional<PathPoint> {
        const Descriptor* p = v ? v->desc() : nullptr;
        int unit = 0;
        const auto at = p && p->classId == "Pnt " && only(*p, {"Hrzn", "Vrtc"}) ? lengths(*p, {"Hrzn", "Vrtc"}, unit) : std::nullopt;
        return at && unit == Op::Pixels ? std::optional(PathPoint{(*at)[0], (*at)[1]}) : std::nullopt;
    };
    Path out;
    out.rule = FillRule::EvenOdd;
    size_t knots = 0;
    for (const Value& v : *components) {
        const Descriptor* c = v.desc();
        const std::string how = c ? c->enumValue("shapeOperation") : std::string();
        const auto* subs = c && c->classId == "PaCm" && only(*c, {"shapeOperation", "SbpL"}) ? c->list("SbpL") : nullptr;
        if (!subs || subs->empty() || (how != "Add " && how != "Sbtr" && how != "xor") || (out.subpaths.empty() && how != "Add ")) return std::nullopt;
        for (size_t i = 0; i < subs->size(); ++i) {
            const Descriptor* sub = (*subs)[i].desc();
            const auto* points = sub && sub->classId == "Sbpl" && only(*sub, {"Clsp", "Pts "}) ? sub->list("Pts ") : nullptr;
            const Value* closed = sub ? sub->get("Clsp") : nullptr;
            if (!points || !closed || closed->type != Value::Type::Boolean || (knots += points->size() + 1) > 2 * kMaxKnots) return std::nullopt;
            Subpath s{closed->number != 0, {}, i ? PathOp::Join : how == "Add " ? PathOp::Combine : how == "Sbtr" ? PathOp::Subtract : PathOp::Exclude};
            for (const Value& k : *points) {
                const Descriptor* p = k.desc();
                const auto anchor = p && p->classId == "Pthp" && only(*p, {"Anch", "Fwd ", "Bwd ", "Smoo"}) ? point(p->get("Anch")) : std::nullopt;
                if (!anchor) return std::nullopt;
                Knot knot = Knot::corner(anchor->x, anchor->y);
                if (p->get("Fwd ") || p->get("Bwd ") || p->get("Smoo")) {
                    const auto out = point(p->get("Fwd ")), in = point(p->get("Bwd "));
                    if (!out || !in) return std::nullopt;
                    knot = {*anchor, *in, *out, p->flag("Smoo", false)};
                }
                s.knots.push_back(knot);
            }
            out.subpaths.push_back(std::move(s));
        }
    }
    return out;
}

Descriptor listFromPath(const Path& p)
{
    const auto point = [](const PathPoint& a) { return Value::obj(std::move(Descriptor("Pnt ").with("Hrzn", Value::unit("#Pxl", a.x)).with("Vrtc", Value::unit("#Pxl", a.y)))); };
    std::vector<Value> components;
    for (const auto& [from, to] : p.components()) {
        std::vector<Value> subs;
        for (size_t i = from; i < to; ++i) {
            std::vector<Value> points;
            for (const Knot& k : p.subpaths[i].knots) {
                Descriptor d("Pthp");
                d.with("Anch", point(k.anchor));
                if (k.in != k.anchor || k.out != k.anchor || k.smooth) d.with("Fwd ", point(k.out)).with("Bwd ", point(k.in)).with("Smoo", Value::boolean(k.smooth));
                points.push_back(Value::obj(std::move(d)));
            }
            subs.push_back(Value::obj(std::move(Descriptor("Sbpl").with("Clsp", Value::boolean(p.subpaths[i].closed)).with("Pts ", Value::listOf(std::move(points))))));
        }
        const PathOp op = p.subpaths[from].op;
        const char* how = op == PathOp::Subtract ? "Sbtr" : op == PathOp::Exclude ? "xor" : op == PathOp::Intersect ? "Intr" : "Add ";
        components.push_back(Value::obj(std::move(Descriptor("PaCm").with("shapeOperation", Value::enumeration("shapeOperation", how)).with("SbpL", Value::listOf(std::move(subs))))));
    }
    return std::move(Descriptor().with("T   ", Value::listOf(std::move(components))));
}

// Le tracé choisi, chargé comme sélection
Mapped pathSelection(const Descriptor& d, int combine)
{
    double feather = 0;
    if (const Value* f = d.get("Fthr")) {
        if (f->type != Value::Type::Unit || f->text != "#Pxl" || !(f->number >= 0 && f->number <= 1000)) return {};
        feather = f->number;
    }
    if (!only(d, {"null", "T   ", "From", "With", "AntA", "Fthr", "Vrsn", "vectorMaskParams"})) return {};
    return playable({.kind = Op::Kind::PathSelection, .v = {double(combine), feather, double(d.flag("AntA", true))}});
}

// « set textStyle » et « set paragraphStyle » du calque de texte ciblé : une seule propriété, ou plusieurs
constexpr std::pair<const char*, uint8_t> kFontCaps[] = {{"Nrml", 0}, {"allCaps", CharStyle::AllCaps}, {"smallCaps", CharStyle::SmallCaps}};
constexpr std::pair<const char*, uint8_t> kBaseline[] = {{"Nrml", 0}, {"superScript", CharStyle::Superscript}, {"subScript", CharStyle::Subscript}};
struct AlignId {
    const char* id;
    ParaStyle::Align align;
    ParaStyle::Justify justify;
};
constexpr AlignId kAlign[] = {{"Left", ParaStyle::Align::Left, ParaStyle::Justify::None}, {"Cntr", ParaStyle::Align::Center, ParaStyle::Justify::None},
                              {"Rght", ParaStyle::Align::Right, ParaStyle::Justify::None}, {"justifyLeft", ParaStyle::Align::Left, ParaStyle::Justify::LastLeft},
                              {"justifyCenter", ParaStyle::Align::Center, ParaStyle::Justify::LastCenter}, {"justifyRight", ParaStyle::Align::Right, ParaStyle::Justify::LastRight},
                              {"justifyAll", ParaStyle::Align::Left, ParaStyle::Justify::All}};
constexpr struct {
    const char* key;
    ParaPatch::Field field;
    float ParaStyle::*at;
} kParaPoints[] = {{"firstLineIndent", ParaPatch::IndentFirst, &ParaStyle::indentFirst}, {"startIndent", ParaPatch::IndentLeft, &ParaStyle::indentLeft}, {"endIndent", ParaPatch::IndentRight, &ParaStyle::indentRight},
                   {"spaceBefore", ParaPatch::SpaceBefore, &ParaStyle::spaceBefore}, {"spaceAfter", ParaPatch::SpaceAfter, &ParaStyle::spaceAfter}};
// Ce que Photoshop y ajoute pour lui-même : le rang du réglage changé et la portée, toujours tout le texte
constexpr std::string_view kStyleHints[] = {"textOverrideFeatureName", "typeStyleOperationType"};

// Le Tsume d'une étape, en pour cent
std::optional<float> tsumeOf(const Value& v)
{
    if (!v.isNumber() || !(v.number >= 0 && v.number <= 100) || (v.number != 0 && (v.type != Value::Type::Unit || v.text != "#Prc"))) return std::nullopt;
    return static_cast<float>(v.number / 100);
}

std::optional<TextOptions> styleChange(const Descriptor& d, bool paragraph)
{
    using P = CharPatch;
    TextOptions out;
    CharStyle& c = out.chars.value;
    ParaStyle& p = out.paras.value;
    std::optional<bool> automatic;
    for (const auto& [key, v] : d.items) {
        if (std::ranges::find(kStyleHints, key) != std::end(kStyleHints)) continue;
        const auto points = [&](double lo, double hi) -> std::optional<float> {
            if (!v.isNumber() || (v.type == Value::Type::Unit && v.text != "#Pnt") || !(v.number >= lo && v.number <= hi)) return std::nullopt;
            return static_cast<float>(v.number);
        };
        const auto plain = [&](double lo, double hi) -> std::optional<float> {
            if (!v.isNumber() || (v.type == Value::Type::Unit && v.text != "#Prc") || !(v.number >= lo && v.number <= hi)) return std::nullopt;
            return static_cast<float>(v.number);
        };
        if (paragraph) {
            if (key == "Algn") {
                const auto at = std::ranges::find(kAlign, d.enumValue(key), [](const AlignId& a) { return std::string_view(a.id); });
                if (at == std::end(kAlign)) return std::nullopt;
                p.align = at->align, p.justify = at->justify;
                out.paras.fields |= ParaPatch::Alignment;
            } else if (key == "autoLeadingPercentage") {
                const double most = double(ParaStyle::kMaxAutoLeading) / 100;
                const auto n = plain(0, most);
                if (!n) return std::nullopt;
                p.autoLeading = static_cast<float>(v.number * 100);
                out.paras.fields |= ParaPatch::AutoLeading;
            } else if (key == "hyphenate") {
                if (v.type != Value::Type::Boolean) return std::nullopt;
                p.hyphenate = v.number != 0;
                out.paras.fields |= ParaPatch::Hyphenate;
            } else {
                const auto at = std::ranges::find_if(kParaPoints, [&](const auto& k) { return key == k.key; });
                const auto n = at == std::end(kParaPoints) ? std::nullopt : points(-1296, 1296);
                if (!n) return std::nullopt;
                p.*at->at = *n;
                out.paras.fields |= at->field;
            }
            continue;
        }
        const auto flag = [&](uint8_t bit) {
            if (v.type != Value::Type::Boolean) return false;
            out.chars.styles |= bit;
            if (v.number != 0) c.styles |= bit;
            return true;
        };
        const auto feature = [&](uint32_t bit) {
            if (v.type != Value::Type::Boolean) return false;
            out.chars.openType |= bit;
            c.openType = v.number != 0 ? c.openType | bit : c.openType & ~bit;
            return true;
        };
        const auto line = [&](uint8_t bit, std::initializer_list<std::string_view> on, std::string_view off) {
            if (v.type != Value::Type::Enum) return flag(bit);
            const bool set = std::ranges::find(on, v.id) != on.end();
            if (!set && v.id != off) return false;
            out.chars.styles |= bit;
            if (set) c.styles |= bit;
            return true;
        };
        const auto choice = [&](const auto& ids) {
            const auto at = std::ranges::find(ids, d.enumValue(key), [](const auto& k) { return std::string_view(k.first); });
            if (at == std::end(ids)) return false;
            for (const auto& [id, bit] : ids) out.chars.styles |= bit;
            c.styles |= at->second;
            return true;
        };
        std::optional<float> n;
        bool ok = true;
        const auto number = [&](std::optional<float> read, float& to, P::Field field) {
            ok = read.has_value();
            if (ok) to = *read, out.chars.fields |= field;
        };
        if (key == "FntN" || key == "FntS") {
            if (v.type != Value::Type::Text || v.text.empty()) return std::nullopt;
            (key == "FntN" ? c.family : c.style) = v.text;
            out.chars.fields |= key == "FntN" ? P::Family : P::FontStyle;
        } else if (key == "Sz  ") number(points(0.01, 1296), c.size, P::Size);
        else if (key == "HrzS") number(plain(1, 1000), c.hscale, P::HScale);
        else if (key == "VrtS") number(plain(1, 1000), c.vscale, P::VScale);
        else if (key == "Bsln") number(points(-1296, 1296), c.baselineShift, P::Shift);
        else if (key == "mojiZume") number(tsumeOf(v), c.tsume, P::Tsume);
        else if (key == "Trck") {
            const auto t = plain(-1000, 10000);
            if (!t) return std::nullopt;
            c.tracking = static_cast<int>(*t);
            out.chars.fields |= P::Tracking;
        } else if (key == "autoLeading") {
            if (v.type != Value::Type::Boolean) return std::nullopt;
            automatic = v.number != 0;
        } else if (key == "Ldng") number(points(0, 5000), c.leading, P::Leading);
        else if (key == "Clr ") {
            const auto rgb = v.desc() ? colorFromDesc(*v.desc(), nullptr, nullptr) : std::nullopt;
            if (!rgb) return std::nullopt;
            c.color = *rgb;
            out.chars.fields |= P::Color;
        } else if (key == "syntheticBold") ok = flag(CharStyle::FauxBold);
        else if (key == "syntheticItalic") ok = flag(CharStyle::FauxItalic);
        else if (key == "Undl") ok = line(CharStyle::Underline, {"underlineOnLeftInVertical", "underlineOnRightInVertical"}, "underlineOff");
        else if (key == "strikethrough") ok = line(CharStyle::Strikethrough, {"xHeightStrikethroughOn", "eMBoxStrikethroughOn"}, "strikethroughOff");
        else if (key == "fontCaps") ok = choice(kFontCaps);
        else if (key == "baseline") ok = choice(kBaseline);
        else if (key == "ligature") ok = feature(CharStyle::Liga);
        else if (key == "contextualLigatures") ok = feature(CharStyle::Calt);
        else if (key == "AtKr" && v.type == Value::Type::Enum && (v.id == "metricsKern" || v.id == "opticalKern")) {
            c.kerning = v.id == "opticalKern" ? CharStyle::Kerning::Optical : CharStyle::Kerning::Metrics;
            out.chars.fields |= P::Kern;
        } else if (key != "fontPostScriptName" && key != "FntT" && key != "Scrp") return std::nullopt;
        if (!ok) return std::nullopt;
    }
    if (automatic == true) c.leading = 0, out.chars.fields |= P::Leading;
    if (automatic == false && !(out.chars.fields & P::Leading)) return std::nullopt;
    if (out.empty()) return std::nullopt;
    return out;
}

Mapped setStep(const Descriptor& d)
{
    const Refs refs = refsOf(d, "null");
    const auto r = refOf(d, "null");
    const Descriptor* to = d.obj("T   ");
    if (isSelection(r) && to && to->classId == "Clcl") {
        const auto o = calculationOp(*to, true);
        return o && only(d, {"null", "T   "}) ? playable(*o) : Mapped{};
    }
    if (isSelection(r) && to) return shapeStep(d, Op::Replace);
    if (isSelection(r) && is(refOf(d, "T   "), "Path")) return pathSelection(d, Op::Replace);
    if (!only(d, {"null", "T   "})) return {};
    if (isProp(r, "Path", "WrPt")) { // Insérer des tracés
        const auto shape = pathFromList(d);
        return shape ? playable(pathOp(*shape)) : Mapped{};
    }
    if (is(r, "Path")) {
        const auto name = d.text("T   ");
        return name && !name->empty() ? playable({.kind = Op::Kind::RenamePath, .text = *name}) : Mapped{};
    }
    if (isSelection(r) && !refsOf(d, "T   ").empty()) {
        const auto o = channelSource(refsOf(d, "T   "));
        return o ? playable(*o) : Mapped{};
    }
    if (to && isPropOf(refs, "Lefx", "Lyr ")) {
        const auto o = styleOp(*to);
        return o ? playable(*o) : Mapped{};
    }
    if (to && isPropOf(refs, "pixelScaleFactor", "Dcmn")) {
        const double ratio = num(*to, "Vl  ", 0);
        if (!only(*to, {"Vl  ", "Nm  "}) || !Document::PixelAspect::valid(ratio)) return {};
        return playable({.kind = Op::Kind::PixelAspect, .v = {ratio}, .text = to->text("Nm  ").value_or("")});
    }
    for (const char* key : {"TxtS", "paragraphStyle"})
        if (to && isPropOf(refs, key, "TxLr")) {
            const auto t = styleChange(*to, key[0] == 'p');
            return t ? playable(textOptionsOp(*t)) : Mapped{};
        }
    if (to && isPropOf(refs, "warp", "TxLr")) {
        static constexpr std::pair<const char*, WarpStyle> styles[] = {
            {"warpNone", WarpStyle::None}, {"warpArc", WarpStyle::Arc}, {"warpArcLower", WarpStyle::ArcLower}, {"warpArcUpper", WarpStyle::ArcUpper}, {"warpArch", WarpStyle::Arch},
            {"warpBulge", WarpStyle::Bulge}, {"warpShellLower", WarpStyle::ShellLower}, {"warpShellUpper", WarpStyle::ShellUpper}, {"warpFlag", WarpStyle::Flag},
            {"warpWave", WarpStyle::Wave}, {"warpFish", WarpStyle::Fish}, {"warpRise", WarpStyle::Rise}, {"warpFisheye", WarpStyle::Fisheye}, {"warpInflate", WarpStyle::Inflate},
            {"warpSqueeze", WarpStyle::Squeeze}, {"warpTwist", WarpStyle::Twist},
        };
        const auto at = std::ranges::find(styles, to->enumValue("warpStyle"), [](const auto& p) { return std::string_view(p.first); });
        const std::string way = to->enumValue("warpRotate");
        const double v[] = {num(*to, "warpValue", 0), num(*to, "warpPerspective", 0), num(*to, "warpPerspectiveOther", 0)};
        if (at == std::end(styles) || !only(*to, {"warpStyle", "warpValue", "warpPerspective", "warpPerspectiveOther", "warpRotate"}) || (way != "Hrzn" && way != "Vrtc")) return {};
        if (!std::ranges::all_of(v, [](double x) { return std::abs(x) <= 100; })) return {};
        return playable({.kind = Op::Kind::TextWarp, .v = {double(static_cast<int>(at->second)), double(way == "Vrtc"), v[0], v[1], v[2]}});
    }
    if (!r) return {};
    if (is(r, "Chnl") && to) {
        const auto name = to->text("Nm  ");
        return name && to->classId == "Chnl" && only(*to, {"Nm  "}) ? playable({.kind = Op::Kind::RenameChannel, .text = *name}) : Mapped{};
    }
    if (is(r, "contentLayer") && to) { // double-clic sur la vignette d'un calque de remplissage
        if (to->classId == "solidColorLayer" && only(*to, {"Clr "}) && fillFromDesc("SoCo", *to, Context{})) return playable({.kind = Op::Kind::EditFill, .text = packed(*to)});
        if (to->classId != "patternLayer" || !only(*to, {"Ptrn", "Scl ", "Angl", "Algn"}) || to->items.empty()) return {};
        const Descriptor* pattern = to->obj("Ptrn");
        const std::string name = pattern ? pattern->text("Nm  ").value_or("") : std::string(); // les bibliothèques d'Imagine nomment leurs motifs, sans identifiant
        const double scale = num(*to, "Scl ", Op::kKept), angle = num(*to, "Angl", Op::kKept);
        if ((to->get("Ptrn") && name.empty()) || (scale != Op::kKept && !(scale >= 1 && scale <= 1000)) || (angle != Op::kKept && !(std::abs(angle) <= 180))) return {};
        return playable({.kind = Op::Kind::EditFill, .v = {1, scale, angle, to->get("Algn") ? double(to->flag("Algn", true)) : Op::kKept, Op::kKept, Op::kKept}, .text = name});
    }
    if (is(r, "Lyr ") && to) {
        const int mode = modeOf(*to, -1);
        const double opacity = num(*to, "Opct", -1);
        const std::string name = to->text("Nm  ").value_or("");
        if (const auto* ranges = to->list("Blnd"); ranges && only(*to, {"Blnd"})) { // Fusion conditionnelle
            static constexpr std::pair<const char*, int> sources[] = {{"Gry ", 0}, {"Blck", 0}, {"Rd  ", 1}, {"Grn ", 2}, {"Bl  ", 3}};
            std::vector<Op> all;
            for (const Value& v : *ranges) {
                const Descriptor* b = v.desc();
                const auto from = b ? refOf(*b, "Chnl") : std::nullopt;
                const auto at = std::ranges::find(sources, from ? from->value : std::string(), [](const auto& p) { return std::string_view(p.first); });
                if (!b || !from || from->kind != "Enmr" || from->classId != "Chnl" || at == std::end(sources)) return {};
                if (!only(*b, {"Chnl", "SrcB", "Srcl", "SrcW", "Srcm", "DstB", "Dstl", "DstW", "Dstt"})) return {};
                Op o{.kind = Op::Kind::BlendIf, .v = {double(at->second)}};
                double last = 0;
                for (const char* key : {"SrcB", "Srcl", "SrcW", "Srcm", "DstB", "Dstl", "DstW", "Dstt"}) {
                    const auto n = b->number(key);
                    if (std::string_view(key) == "DstB") last = 0;
                    if (!n || !(*n >= last && *n <= 255)) return {};
                    last = *n;
                    o.text += (o.text.empty() ? "" : ";") + numberText(*n);
                }
                all.push_back(std::move(o));
            }
            return all.empty() ? Mapped{} : playable(all);
        }
        if (!only(*to, {"Nm  ", "Opct", "Md  ", "fillOpacity", "layerLocking", "PrsT", "Lefx", "Clr "}) || mode < -1 || !std::isfinite(opacity) || opacity > 100) return {};
        std::vector<Op> all;
        if (mode >= 0 || opacity >= 0 || !name.empty()) all.push_back({.kind = Op::Kind::SetLayer, .v = {opacity, double(mode)}, .text = name});
        if (to->get("fillOpacity")) {
            const double fill = percentOf(*to, "fillOpacity", -1);
            if (fill < 0) return {};
            all.push_back({.kind = Op::Kind::LayerFill, .v = {fill}});
        }
        if (const Value* fx = to->get("Lefx")) {
            // L'échelle seule laisse les effets du calque tels quels (mesuré dans Photoshop 28.1)
            const bool scaleOnly = fx->desc() && fx->desc()->items.size() == 1 && fx->desc()->get("Scl ") && fx->desc()->get("Scl ")->isNumber();
            const auto style = fx->desc() && !scaleOnly ? styleOp(*fx->desc()) : std::nullopt;
            if (style) all.push_back(*style);
            else if (!scaleOnly) return {};
        }
        if (to->get("Clr ")) {
            const auto at = std::ranges::find(kLabels, to->enumValue("Clr "), [](const char* c) { return std::string_view(c); });
            if (at == std::end(kLabels)) return {};
            all.push_back({.kind = Op::Kind::LayerColor, .v = {double(at - std::begin(kLabels))}});
        }
        // Les verrous en dernier : « Tout verrouiller » refuse la suite
        if (const Value* locks = to->get("layerLocking"); locks || to->get("PrsT")) {
            const auto o = locks && !locks->desc() ? std::nullopt : lockOp(locks ? locks->desc() : nullptr, to->get("PrsT"));
            if (!o) return {};
            all.push_back(*o);
        }
        return playable(all);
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
    if (!only(d, {"Wdth", "Hght", "Rslt", "Intr", "scaleStyles", "CnsP", "Nose", "preserveDetailsNoiseReduction"}) || !finite(d)) return std::nullopt;
    if (const Value* v = d.get("scaleStyles"); v && v->type != Value::Type::Boolean) return std::nullopt;
    ImageSize s;
    s.scaleStyles = d.flag("scaleStyles", false); // absent : les styles gardent leurs tailles
    bool any = false;
    for (const auto& [key, side] : {std::pair{"Wdth", &s.width}, std::pair{"Hght", &s.height}}) {
        const Value* v = d.get(key);
        if (!v) continue;
        if (v->type != Value::Type::Unit || (v->text != "#Pxl" && v->text != "#Prc" && v->text != "#Rlt") || !(v->number > 0)) return std::nullopt;
        const bool percent = v->text == "#Prc", points = v->text == "#Rlt";
        if (any && (percent != s.percent || points != s.points)) return std::nullopt;
        s.percent = percent;
        s.points = points;
        *side = v->number;
        any = true;
    }
    if (const Value* v = d.get("Rslt")) {
        if (!v->isNumber() || !(v->number > 0)) return std::nullopt;
        s.resolution = v->number;
    }
    if (d.get("Intr")) {
        s.method = resampleOf(d.enumValue("Intr"));
        if (!s.method) return std::nullopt;
    } else if (any) s.method = Resample::Bicubic;
    if (const Value* v = d.get("Nose")) { // un pourcentage entier, sinon l'étape reste telle quelle (PhotoCraft)
        if (v->type != Value::Type::Unit || v->text != "#Prc" || !(v->number >= 0 && v->number <= 100) || v->number != std::floor(v->number)) return std::nullopt;
        s.noise = static_cast<int>(v->number);
    }
    if (!any && s.resolution <= 0) {
        if (!s.method || s.scaleStyles) return std::nullopt;
        s.percent = true; // l'interpolation seule : la taille reste (mesuré dans Photoshop 28.1)
        s.width = s.height = 100;
    }
    return s;
}

std::optional<CanvasSize> canvasSizeFrom(const Descriptor& d)
{
    if (!only(d, {"Wdth", "Hght", "Rltv", "Hrzn", "Vrtc", "canvasExtensionColorType", "canvasExtensionColor"}) || !finite(d)) return std::nullopt;
    CanvasSize s;
    s.relative = d.flag("Rltv", false);
    for (const auto& [key, side, has] : {std::tuple{"Wdth", &s.width, &s.hasWidth}, std::tuple{"Hght", &s.height, &s.hasHeight}}) {
        const Value* v = d.get(key);
        if (!v) continue;
        if (v->type != Value::Type::Unit || (v->text != "#Pxl" && v->text != "#Prc" && v->text != "#Rlt")) return std::nullopt;
        const bool percent = v->text == "#Prc", points = v->text == "#Rlt";
        if ((s.hasWidth && (percent != s.percent || points != s.points)) || (!s.relative && v->number <= 0)) return std::nullopt;
        s.percent = percent;
        s.points = points;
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
        s.color = c == "Bckg" || c == "BckC" ? 'b' : c == "FrgC" || c == "Frgd" ? 'f' : c == "Wht " ? 'w' : c == "Blck" ? 'k' : c == "Gry " ? 'g' : c == "Clr " ? 'c' : 0;
        if (!s.color) return std::nullopt;
        if (s.color == 'c') {
            const Descriptor* to = d.obj("canvasExtensionColor");
            const auto rgb = to ? colorFromDesc(*to, nullptr) : std::nullopt;
            if (!rgb) return std::nullopt;
            s.custom = *rgb;
        }
    }
    return s;
}

// ---------- texte ----------

// Les réglages d'un caractère ou d'un paragraphe qu'Imagine n'a pas : l'étape n'est jouée que s'ils ont leur valeur neutre
struct Neutral {
    const char* key;
    double number;    // nombre ou booléen neutre
    const char* id;   // valeur d'énumération neutre
};
constexpr Neutral kNeutralChar[] = {
    {"Scrp", 0, ""}, {"Krng", 0, ""}, {"oldStyle", 0, ""}, {"proportionalNumbers", 0, ""}, {"Rtt ", 1, ""}, {"baselineDirection", 0, "withStream"},
    {"gridAlignment", 0, "roman"}, {"noBreak", 0, ""}, {"Fl  ", 1, ""}, {"Strk", 0, ""}, {"characterRotation", 0, ""}, {"otbaseline", 0, "Nrml"},
    {"baseline", 0, "Nrml"}, {"altligature", 0, ""}, {"alternateLigatures", 0, ""}, {"fractions", 0, ""}, {"ordinals", 0, ""}, {"swash", 0, ""}, {"titling", 0, ""},
    {"stylisticAlternates", 0, ""}, {"ornaments", 0, ""}, {"figureStyle", 0, "Nrml"}, {"proportionalMetrics", 0, ""}, {"kana", 0, ""}, {"italics", 0, ""}, {"ruby", 0, ""},
    {"japaneseAlternate", 0, "defaultForm"}, {"enableWariChu", 0, ""}, {"jiDori", 0, ""}, {"fontCaps", 0, "Nrml"},
};
// Sans effet sur un texte de point d'une ligne romaine : langue de césure, contour éteint, mise en forme japonaise
constexpr const char* kIdleChar[] = {
    "fontPostScriptName", "FntT", "hyphenationLanguage", "textLanguage", "strokeColor", "fillFirst", "fillOverPrint", "strokeOverPrint", "verticalUnderlinePosition", "lineCap", "lineJoin", "lineWidth",
    "miterLimit", "lineDashoffset", "underlineOffset", "wariChuCount", "wariChuScale", "wariChuWidow", "wariChuOrphan", "wariChuLineGap", "wariChuJustification", "tcyUpDown",
    "tcyLeftRight", "leftAki", "rightAki", "connectionForms", "AtKr",
};

std::optional<CharStyle> charOf(const Descriptor& d)
{
    CharStyle c;
    const auto family = d.text("FntN"), face = d.text("FntS");
    const Descriptor* color = d.obj("Clr ");
    const auto rgb = color ? colorFromDesc(*color, nullptr) : std::optional<Rgb>(Rgb{0, 0, 0});
    const Value *size = d.get("Sz  ");
    // Un corps sans unité est en points (typeUnits)
    if (!family || !rgb || !size || !size->isNumber() || !(size->number >= 0.1 && size->number <= 1296)) return std::nullopt;
    if (size->type == Value::Type::Unit && size->text != "#Pnt") return std::nullopt;
    c.family = *family;
    c.style = face.value_or("");
    c.size = static_cast<float>(size->number);
    c.color = *rgb;
    c.hscale = static_cast<float>(num(d, "HrzS", 100));
    c.vscale = static_cast<float>(num(d, "VrtS", 100));
    c.tracking = static_cast<int>(num(d, "Trck", 0));
    c.baselineShift = static_cast<float>(num(d, "Bsln", 0));
    if (!d.flag("autoLeading", true)) c.leading = static_cast<float>(num(d, "Ldng", 0));
    if (const Value* v = d.get("mojiZume")) {
        const auto tsume = tsumeOf(*v);
        if (!tsume) return std::nullopt;
        c.tsume = *tsume;
    }
    if (!(c.hscale > 0) || !(c.vscale > 0)) return std::nullopt;
    if (d.flag("syntheticBold", false)) c.styles |= CharStyle::FauxBold;
    if (d.flag("syntheticItalic", false)) c.styles |= CharStyle::FauxItalic;
    const auto line = [&](const char* key, const char* off, uint8_t bit) {
        const Value* v = d.get(key);
        if (!v || (v->type == Value::Type::Boolean && v->number == 0) || (v->type == Value::Type::Enum && v->id == off)) return true;
        if (v->type != Value::Type::Boolean) return false;
        c.styles |= bit;
        return true;
    };
    if (!line("Undl", "underlineOff", CharStyle::Underline) || !line("strikethrough", "strikethroughOff", CharStyle::Strikethrough)) return std::nullopt;
    c.openType = d.flag("ligature", true) ? uint32_t(CharStyle::Liga) : uint32_t(0);
    if (d.flag("contextualLigatures", true)) c.openType |= CharStyle::Calt;
    if (const Value* v = d.get("AtKr"); v && v->type == Value::Type::Enum && v->id != "metricsKern") return std::nullopt;
    if (const Value* v = d.get("AtKr"); v && v->type == Value::Type::Boolean && v->number == 0) return std::nullopt;
    for (const auto& [key, v] : d.items) {
        static constexpr std::string_view read[] = {"FntN", "FntS", "Sz  ", "Clr ", "HrzS", "VrtS", "Trck", "Bsln", "autoLeading", "Ldng", "syntheticBold", "syntheticItalic", "Undl", "strikethrough", "ligature", "contextualLigatures", "mojiZume"};
        if (std::ranges::find(read, key) != std::end(read) || std::ranges::find(kIdleChar, key, [](const char* k) { return std::string_view(k); }) != std::end(kIdleChar)) continue;
        const auto at = std::ranges::find(kNeutralChar, key, [](const Neutral& n) { return std::string_view(n.key); });
        if (at == std::end(kNeutralChar)) return std::nullopt;
        if (v.type == Value::Type::Enum ? v.id != at->id : v.number != at->number) return std::nullopt;
    }
    return c;
}

std::optional<NewText> textOf(const Descriptor& t)
{
    NewText out;
    const auto text = t.text("Txt ");
    const auto *runs = t.list("Txtt"), *paragraphs = t.list("paragraphStyleRange"), *shapes = t.list("textShape");
    const Descriptor* at = t.obj("TxtC");
    int unit = 0;
    const auto where = at ? lengths(*at, {"Hrzn", "Vrtc"}, unit) : std::nullopt;
    if (!only(t, {"Txt ", "warp", "TxtC", "typeUnits", "textGridding", "Ornt", "AntA", "textShape", "Txtt", "paragraphStyleRange", "kerningRange", "Trnf"})) return std::nullopt;
    if (t.get("Trnf")) { // le texte étiré, sans rotation
        const Descriptor* m = t.obj("Trnf");
        if (!m || !finite(*m) || !only(*m, {"xx", "xy", "yx", "yy", "tx", "ty"}) || num(*m, "xy", 0) != 0 || num(*m, "yx", 0) != 0 || num(*m, "tx", 0) != 0 || num(*m, "ty", 0) != 0) return std::nullopt;
        out.scaleX = num(*m, "xx", 1);
        out.scaleY = num(*m, "yy", 1);
        if (!(out.scaleX > 0.01 && out.scaleX < 100) || !(out.scaleY > 0.01 && out.scaleY < 100)) return std::nullopt;
    }
    if (!text || text->empty() || text->find_first_of("\r\n\x03") != std::string::npos || !where || unit != Op::Percent || t.enumValue("Ornt") != "Hrzn") return std::nullopt;
    if (const Descriptor* w = t.obj("warp"); w && w->enumValue("warpStyle") != "warpNone") return std::nullopt;
    if (const Descriptor* u = t.obj("typeUnits"); u && u->enumValue("typeUnits") != "RrPt") return std::nullopt;
    if (const auto* k = t.list("kerningRange"); k && !k->empty()) return std::nullopt;
    if (!runs || runs->size() != 1 || !paragraphs || paragraphs->size() != 1 || (shapes && shapes->size() != 1)) return std::nullopt;
    if (shapes) {
        const Descriptor* shape = shapes->front().desc();
        if (!shape || shape->enumValue("TEXT") != "Pnt ") return std::nullopt;
        if (const Descriptor* m = shape->obj("Trnf"); m && (num(*m, "xx", 1) != 1 || num(*m, "xy", 0) != 0 || num(*m, "yx", 0) != 0 || num(*m, "yy", 1) != 1 || num(*m, "tx", 0) != 0 || num(*m, "ty", 0) != 0))
            return std::nullopt;
    }
    const Descriptor *run = runs->front().desc(), *para = paragraphs->front().desc();
    const Descriptor *style = run ? run->obj("TxtS") : nullptr, *p = para ? para->obj("paragraphStyle") : nullptr;
    const auto c = style ? charOf(*style) : std::nullopt;
    if (!c || !p) return std::nullopt;
    static_cast<CharStyle&>(out.text) = *c;
    out.text.text = *text;
    const std::string align = p->enumValue("Algn");
    if (align != "Left" && align != "Cntr" && align != "Rght" && !align.empty()) return std::nullopt;
    out.text.align = align == "Cntr" ? TextContent::Align::Center : align == "Rght" ? TextContent::Align::Right : TextContent::Align::Left;
    for (const char* key : {"firstLineIndent", "startIndent", "endIndent", "spaceBefore", "spaceAfter"})
        if (num(*p, key, 0) != 0) return std::nullopt;
    // 1,2 pour 120 % ; absent, la valeur de départ
    const double lead = num(*p, "autoLeadingPercentage", 1.2) * 100;
    if (!std::isfinite(lead) || lead < 0 || lead > ParaStyle::kMaxAutoLeading) return std::nullopt;
    out.text.autoLeading = static_cast<float>(lead);
    static constexpr std::pair<const char*, TextContent::AntiAlias> anti[] = {
        {"Anno", TextContent::AntiAlias::None}, {"antiAliasSharp", TextContent::AntiAlias::Sharp}, {"AnCr", TextContent::AntiAlias::Crisp}, {"AnSt", TextContent::AntiAlias::Strong}, {"AnSm", TextContent::AntiAlias::Smooth}};
    const auto smooth = std::ranges::find(anti, t.enumValue("AntA"), [](const auto& a) { return std::string_view(a.first); });
    if (smooth == std::end(anti)) return std::nullopt;
    out.text.antialias = smooth->second;
    out.x = (*where)[0];
    out.y = (*where)[1];
    return out;
}
bool readableText(const Descriptor& t) { return textOf(t).has_value(); }

// Edition › Remplissage d'après le contenu (PhotoCraft #14254, steps_content_aware.rs) : ses sept réglages, tous ou aucun. Une
// étape vide se joue avec les réglages retenus du dernier remplissage.
constexpr const char* kContentFillEvent = "cafWorkspace";
constexpr const char* kFillSources[] = {"contentAwareColorAdaptationFill", "contentAwareRotateFill", "contentAwareScaleFill", "contentAwareMirrorFill"}; // Op::FillSources
constexpr const char* kCafSampling[] = {"cafSamplingRegionAuto", "cafSamplingRegionRectangular", "cafSamplingRegionCustom"};
constexpr const char* kCafColor[] = {"cafColorAdaptationNone", "cafColorAdaptationDefault", "cafColorAdaptationHigh", "cafColorAdaptationVeryHigh"};
constexpr const char* kCafRotation[] = {"cafRotationAmountNone", "cafRotationAmountLow", "cafRotationAmountMedium", "cafRotationAmountHigh", "cafRotationAmountFull"};
constexpr const char* kCafOutput[] = {"cafOutputToCurrentLayer", "cafOutputToNewLayer", "cafOutputToDuplicateLayer"};

// Dispersion (PhotoCraft #10603, qui ne joue qu'Adapter et Répéter les pixels de bord). Juxtaposer et Boucler s'écrivent comme dans
// le filtre dynamique d'un PSD (psdfilters.cpp). Les réglages de la boîte, puis la carte, comme les écrit imagine-cli
constexpr std::string_view kMapKey = "x:map=";
std::vector<std::string> displaceValues(int across, int down, bool tile, bool wrap, const std::string& path)
{
    const auto choice = [](bool on) { return on ? "b:1" : "b:0"; };
    json::Value map = json::Value::object();
    map.set("path", path);
    return {"-", "s:" + std::to_string(across), "-", "s:" + std::to_string(down), "-", choice(!tile), choice(tile), choice(wrap), choice(!wrap), "c:0", std::string(kMapKey) + map.dump()};
}
Mapped displaceStep(const Descriptor& d)
{
    const Value *across = d.get("HrzS"), *down = d.get("VrtS");
    const auto whole = [](const Value* v) { return v && v->type == Value::Type::Integer && std::abs(v->number) <= 999; };
    const std::string path = localPath(d.get("DspF"));
    if (!only(d, {"HrzS", "VrtS", "DspM", "UndA", "DspF"}) || !whole(across) || !whole(down) || path.empty()) return {};
    const std::string fit = d.enumValue("DspM"), edges = d.enumValue("UndA");
    if ((fit != "StrF" && fit != "Tile") || (edges != "RptE" && edges != "WrpA")) return {};
    return {stepOf("filter.distort.displace", displaceValues(static_cast<int>(across->number), static_cast<int>(down->number), fit == "Tile", edges == "WrpA", path), true)};
}

// Importer et incorporer, Importer et lier : le fichier, et sa place autour du centre (PhotoCraft #10603)
Mapped placeStep(const Descriptor& d)
{
    const std::string path = localPath(d.get("null"));
    if (path.empty() || !only(d, {"null", "Idnt", "FTcs", "Ofst", "Wdth", "Hght", "Angl", "Lnkd", "Antl"}) || (d.get("FTcs") && d.enumValue("FTcs") != "Qcsa")) return {};
    Op o{.kind = Op::Kind::PlaceFile, .v = {double(d.flag("Lnkd", false))}, .text = path};
    if (const Value* by = d.get("Ofst")) {
        int unit = 0;
        const auto v = by->desc() && only(*by->desc(), {"Hrzn", "Vrtc"}) ? lengths(*by->desc(), {"Hrzn", "Vrtc"}, unit) : std::nullopt;
        if (!v || unit == Op::Percent) return {};
        for (size_t k = 0; k < 2; ++k) o.v[3 + k] = std::abs((*v)[k]) < 1e-6 ? 0 : (*v)[k];
        if (unit == Op::Points && (o.v[3] != 0 || o.v[4] != 0)) o.v[0] += 2;
    }
    for (const auto& [key, at] : {std::pair{"Wdth", 1}, std::pair{"Hght", 2}})
        if (const Value* v = d.get(key)) {
            if (v->type != Value::Type::Unit || v->text != "#Prc" || !(v->number >= 0.01 && v->number <= 30000)) return {};
            o.v[static_cast<size_t>(at)] = v->number;
        }
    if (o.v[1] == 0) o.v[1] = o.v[2];
    if (o.v[2] == 0) o.v[2] = o.v[1];
    o.v[5] = num(d, "Angl", 0);
    return std::isfinite(o.v[5]) && std::abs(o.v[5]) <= 360 ? playable(o) : Mapped{};
}

// Une action par son nom, seule ou dans son ensemble, ou par son rang dans un ensemble : le texte d'un Op::Play ; vide : autre
// chose, dont un identifiant, que Photoshop redonne à chaque séance
std::string actionTarget(const Refs& r)
{
    const auto part = [](const Ref& f, std::string_view cls) {
        if (f.classId != cls || (f.kind == "name" && f.value.starts_with(kRankMark))) return std::string();
        return f.kind == "name" ? f.value : f.kind == "indx" && f.number > 0 ? kRankMark + std::to_string(f.number) : std::string();
    };
    if (r.empty() || r.size() > 2) return {};
    const std::string action = part(r[0], "Actn"), set = r.size() == 2 ? part(r[1], "ASet") : std::string();
    if (action.empty() || (r.size() == 2 && set.empty()) || (set.empty() && rankOf(action))) return {};
    return joined(action, set);
}

// Insérer une condition. Photoshop n'a qu'un code à quatre lettres (PhotoCraft CONDITION_CODES)
constexpr const char* kConditions[] = {"always", "never", "isOpen", "landscape", "square", "portrait", "modeIsRGB", "modeIsCMYK", "modeIsGrayscale", "modeIsLab", "modeIsBitmap",
                                       "modeIsIndexed", "modeIsDuotone", "modeIsMultichannel", "depth8", "depth16", "depth32", "unsaved", "hasSelection", "hasLayers",
                                       "hasAlphaChannels", "isBackground", "isPixelLayer", "isAdjustmentLayer", "isShapeLayer", "isTypeLayer", "isSmartObject", "isLayerGroup",
                                       "isLocked", "isVisible", "hasPixelMask", "hasVectorMask", "hasEffects"};
constexpr const char* kHasLayers = "Lyrs";
Mapped conditionalStep(const Descriptor& d)
{
    Conditional c{.condition = d.enumValue("null") == kHasLayers ? std::string("hasLayers") : d.enumValue("null"), .then = {}, .otherwise = {}};
    if (!only(d, {"null", "then", "else"}) || std::ranges::find(kConditions, c.condition, [](const char* s) { return std::string_view(s); }) == std::end(kConditions)) return {};
    for (const auto& [key, to] : {std::pair{"then", &c.then}, std::pair{"else", &c.otherwise}})
        if (d.get(key) && (*to = actionTarget(refsOf(d, key))).empty()) return {};
    return playable(conditionalOp(c));
}

// Enregistrer pour le web (Expr) : le fichier, ou le dossier où chaque document garde son nom, et ce que Photoshop dit des
// réglages ; le reste est celui de départ (PhotoCraft export_from)
constexpr std::pair<const char*, web::Format> kWebFormats[] = {{"PN24", web::Format::Png24}, {"PN8 ", web::Format::Png8}, {"JPEG", web::Format::Jpeg}, {"GIFf", web::Format::Gif}, {"WBMP", web::Format::Wbmp}};
constexpr std::pair<const char*, bool web::Settings::*> kWebFlags[] = {{"Intr", &web::Settings::interlaced}, {"Trns", &web::Settings::transparency}, {"EICC", &web::Settings::embedIcc},
                                                                       {"Prgr", &web::Settings::progressive}, {"Optm", &web::Settings::optimized}};
constexpr const char* kWebMatte[] = {"MttR", "MttG", "MttB"};
Mapped webStep(const Descriptor& d)
{
    const Descriptor* u = d.obj("Usng");
    if (!u) return {};
    WebExport w;
    w.path = localPath(d.get("In  ") ? d.get("In  ") : u->get("In  "));
    w.folder = u->flag("DIDr", false);
    if (w.path.empty()) return {};
    web::Settings& s = w.settings;
    if (u->get("Fmt ")) {
        std::string code = u->enumValue("Fmt ");
        code.resize(4, ' ');
        const auto at = std::ranges::find(kWebFormats, code, [](const auto& f) { return std::string_view(f.first); });
        if (at == std::end(kWebFormats)) return {};
        s.format = at->second;
    }
    for (const auto& [key, field] : kWebFlags) s.*field = u->flag(key, s.*field);
    const auto whole = [&](const char* key, int now, int from, int to) {
        const double v = num(*u, key, now);
        return std::isfinite(v) ? static_cast<int>(std::lround(std::clamp(v, double(from), double(to)))) : now;
    };
    s.quality = whole("Qlty", s.quality, 0, 100);
    if (whole("NCol", 0, 0, 256) > 0) s.colors = whole("NCol", 256, 2, 256);
    if (u->flag("Mtt ", true) && std::ranges::all_of(kWebMatte, [&](const char* key) { return u->get(key); })) {
        Rgb8 matte{};
        for (size_t k = 0; k < 3; ++k) matte[k] = static_cast<uint8_t>(whole(kWebMatte[k], 255, 0, 255));
        s.matte = matte;
    }
    return playable(webOp(w));
}

// Vérifier l'orthographe : la propriété de tous les calques de texte, et « Vérifier tous les calques » (PhotoCraft spell_check_from)
constexpr const char* kSpelling[] = {"x:allLayers=0", "x:allLayers=1"};
Mapped spellingStep(const Descriptor& d)
{
    const Refs r = refsOf(d, "null");
    const Descriptor* u = d.obj("Usng");
    const Value* all = u ? u->get("checkAll") : nullptr;
    if (d.items.size() != 2 || r.size() != 2 || r[0].kind != "prop" || r[0].classId != "Prpr" || r[0].value != "spellCheck" || !is(r[1], "TxLr", "Al  ")) return {};
    if (!all || u->classId != "spellCheck" || u->items.size() != 1 || all->type != Value::Type::Boolean) return {};
    return {stepOf("edit.checkSpelling", {kSpelling[all->number != 0]}, true)};
}

// Le fond d'un plan de travail, et sa taille prédéfinie : un plan d'après un groupe, ou un changement de fond dans les Propriétés.
// Les repères du plan et un cadre qui ne change pas ne se jouent pas (PhotoCraft #10603)
Mapped boardStep(const Descriptor& d, bool edits)
{
    const Descriptor* board = d.obj("artboard");
    const Descriptor* color = board ? board->obj("Clr ") : nullptr;
    const auto preset = board ? board->text("artboardPresetName") : std::nullopt;
    if (!color || !preset || !is(refOf(d, "null"), "Lyr ") || !board->list("guideIDs")) return {};
    if (!only(*board, {"artboardRect", "guideIDs", "artboardPresetName", "Clr ", "artboardBackgroundType"}) || !only(*color, {"Rd  ", "Grn ", "Bl  "})) return {};
    const Value *type = board->get("artboardBackgroundType"), *changes = d.get("changeBackground");
    if (type && (type->type != Value::Type::Integer || type->number < 1 || type->number > 4)) return {};
    if (changes && changes->type != Value::Type::Integer) return {};
    Op o{.kind = edits ? Op::Kind::BoardBackground : Op::Kind::BoardFromGroup, .v = {type ? type->number - 1 : 0}, .text = *preset};
    for (size_t k = 0; k < 3; ++k) {
        const Value* v = color->get(kRgb[k]);
        if (!v || !v->isNumber() || !(v->number >= 0 && v->number <= 255)) return {};
        o.v[1 + k] = v->number;
    }
    if (!edits) {
        if (board->get("artboardRect") || !only(d, {"null", "artboard", "changeBackground"})) return {};
        if (changes && changes->number != 1) o.v = {0, 255, 255, 255}; // le fond enregistré n'est pas celui du plan : blanc
        return playable(o);
    }
    const Descriptor* rect = board->obj("artboardRect");
    if (!rect || !only(d, {"null", "artboard", "changeSizes", "changeBackground"}) || !changes || changes->number != 1 || num(d, "changeSizes", 0) != 8) return {};
    std::string frame;
    for (const char* key : {"Top ", "Left", "Btom", "Rght"}) {
        const auto v = rect->number(key);
        if (!v || !std::isfinite(*v)) return {};
        frame += (frame.empty() ? "" : ";") + numberText(*v);
    }
    o.text = joined(o.text, frame);
    return playable(o);
}
Mapped contentFillStep(const Descriptor& d)
{
    Op o{.kind = Op::Kind::ContentFill, .v = {-1}};
    if (!d.items.empty()) {
        if (d.items.size() != 7 || !only(d, {"cafSamplingRegion", "cafSampleAllLayers", "cafColorAdaptationLevel", "cafRotationAmount", "cafScale", "cafMirror", "cafOutput"})) return {};
        const auto rank = [&](const char* key, std::span<const char* const> ids) {
            const Value* v = enumOf(d, key);
            const auto at = v ? std::ranges::find(ids, d.enumValue(key), [](const char* id) { return std::string(id); }) : ids.end();
            return at == ids.end() ? -1.0 : double(at - ids.begin());
        };
        for (const char* key : {"cafSampleAllLayers", "cafScale", "cafMirror"})
            if (const Value* v = d.get(key); !v || v->type != Value::Type::Boolean) return {};
        o.v = {rank("cafSamplingRegion", kCafSampling), double(d.flag("cafSampleAllLayers", false)), rank("cafColorAdaptationLevel", kCafColor),
               rank("cafRotationAmount", kCafRotation), double(d.flag("cafScale", false) + 2 * d.flag("cafMirror", false)), rank("cafOutput", kCafOutput)};
        if (o.v[0] < 0 || o.v[2] < 0 || o.v[3] < 0 || o.v[5] < 0) return {};
    }
    return {stepOf("edit.contentAwareFill", {value(o)}, true)};
}

// Edition › Déformation de perspective (PhotoCraft #10710, steps_perspective_warp.rs) : ses plans, en pixels du document. Les
// octets de l'étape sont gardés ; un calque nommé, ou ce que l'évènement mesuré n'a pas, laisse l'étape telle quelle.
constexpr size_t kMaxPlanes = 256;
constexpr const char* kPerspectiveWarpEvent = "perspectiveWarpTransform";

Mapped perspectiveWarpStep(const Descriptor& d)
{
    if (d.items.size() != 6 || !only(d, {"null", "Md  ", "referenceRect", "vertices", "warpedVertices", "quads"})) return {};
    if (!is(refOf(d, "null"), "Lyr ") || d.enumValue("Md  ") != "warp" || !d.obj("referenceRect")) return {};
    const auto objects = [&d](const char* key, std::string_view cls, size_t most) {
        std::vector<const Descriptor*> out;
        const Value* v = d.get(key);
        if (!v || v->type != Value::Type::List || v->list.empty() || v->list.size() > most) return out;
        for (const Value& item : v->list) {
            if (!item.desc() || item.desc()->classId != cls) return std::vector<const Descriptor*>{};
            out.push_back(item.desc());
        }
        return out;
    };
    const auto points = [&](const char* key) {
        std::vector<std::array<double, 2>> out;
        for (const Descriptor* p : objects(key, "Pnt ", 4 * kMaxPlanes)) {
            std::array<double, 2> at{};
            for (size_t k = 0; k < 2; ++k) {
                const Value* v = p->get(k ? "Vrtc" : "Hrzn");
                if (!v || !(v->type == Value::Type::Double || (v->type == Value::Type::Unit && v->text == "#Pxl")) || !std::isfinite(v->number)) return decltype(out){};
                at[k] = v->number;
            }
            out.push_back(at);
        }
        return out;
    };
    const auto src = points("vertices"), dst = points("warpedVertices");
    const auto quads = objects("quads", "perspectiveWarpQuad", kMaxPlanes);
    if (src.empty() || src.size() != dst.size() || quads.empty()) return {};
    std::vector<PerspectivePlane> all;
    for (const Descriptor* q : quads) {
        const Value* indices = q->get("indices");
        if (!indices || indices->type != Value::Type::List || indices->list.size() != 4) return {};
        PerspectivePlane p;
        for (size_t k = 0; k < 4; ++k) {
            const Value& v = indices->list[k];
            if (v.type != Value::Type::Integer || v.number < 0 || v.number >= static_cast<double>(src.size())) return {};
            p.src[k] = src[static_cast<size_t>(v.number)], p.dst[k] = dst[static_cast<size_t>(v.number)];
        }
        all.push_back(p);
    }
    const Op o = planesOp(all, 0);
    return planes(o) ? playable(o) : Mapped{};
}

// Rendu › Flamme : un script dont le texte des réglages, « ({clé:valeur, …}) », se lit sans s'exécuter (PhotoCraft #30317). Il faut
// chaque clé une fois, avec une valeur que la boîte connaît ; le chemin du script n'est jamais ouvert. nullopt : non pris en charge
namespace flame {
enum Kind { Number, Choice, Flag, Color, Fixed };
struct Field {
    std::string_view key;
    const char* field;
    Kind kind;
    double lo = 0, hi = 0;
};
constexpr Field fields[] = {
    {"mFlameType", "flameType", Choice, 0, 5}, {"lines", "flameLines", Number, 1, 100}, {"quality", "flameQuality", Choice, 0, 4}, {"randShape", "flameRandomShapes", Flag},
    {"arrange", "flameArrangement", Fixed, 1, 1}, {"fLength1", "flameLength", Number, 1, 1000}, {"width", "flameWidth", Number, 1, 1000}, {"interval", "flameInterval", Number, 1, 1000},
    {"adjustInterval", "flameAdjust", Flag}, {"angle", "flameAngle", Number, -180, 180}, {"shape", "flameShape", Choice, 0, 4}, {"turbulent", "flameTurbulent", Number, 0, 100},
    {"customFlameColor", "flameCustomColor", Flag}, {"jag", "flameJag", Number, 0, 100}, {"opacity", "flameOpacity", Number, 0, 100}, {"alignment", "flameBottom", Number, 0, 100},
    {"style", "flameStyle", Choice, 0, 2}, {"randHeight", "flameRandomLength", Flag}, {"flameColor", "flameColor", Color}};
// L'ordre des types dans Photoshop
constexpr art::FlameType types[] = {art::FlameType::OneAlongPath,           art::FlameType::MultipleAlongPath,     art::FlameType::MultipleOneDirection,
                                    art::FlameType::MultiplePathDirections, art::FlameType::MultipleVariousLength, art::FlameType::CandleLight};
constexpr size_t kMaxEvent = 16384; // au-delà, un évènement récrit n'est pas gardé
// La place d'une valeur dans le texte des réglages
struct Place {
    const Field* field;
    size_t at, length;
};
} // namespace flame

std::optional<ActionStep> flameStep(const Descriptor& d, std::vector<flame::Place>* places = nullptr)
{
    using namespace flame;

    const Value *use = enumOf(d, "Usng"), *mode = enumOf(d, "Md  "), *opacity = d.get("Opct"), *file = d.get("decoScriptFile"), *script = d.get("decoScriptParameters");
    if (d.items.size() != 5 || !use || use->text != "FlCn" || use->id != "Ptrn" || !mode || mode->text != "BlnM" || mode->id != "normal" || !opacity ||
        opacity->type != Value::Type::Unit || opacity->text != "#Prc" || opacity->number != 100 || !file || (file->type != Value::Type::Path && file->type != Value::Type::Text) ||
        !script || script->type != Value::Type::Text || script->text.size() > 4096)
        return std::nullopt;

    const std::string_view text = script->text;
    size_t at = 0;
    const auto space = [&] {
        while (at < text.size() && (text[at] == ' ' || (text[at] >= '\t' && text[at] <= '\r'))) ++at;
    };
    const auto eat = [&](char c) { return at < text.size() && text[at] == c && ++at; };
    const auto word = [&] {
        const size_t from = at;
        while (at < text.size() && (std::isalnum(static_cast<unsigned char>(text[at])) || text[at] == '_')) ++at;
        return text.substr(from, at - from);
    };
    const auto number = [&](double& v) {
        const size_t digit = at + (at < text.size() && text[at] == '-');
        if (digit >= text.size() || text[digit] < '0' || text[digit] > '9') return false;
        const auto r = std::from_chars(text.data() + at, text.data() + text.size(), v);
        at = static_cast<size_t>(r.ptr - text.data());
        return r.ec == std::errc() && std::isfinite(v);
    };

    std::string state = "{\"render\":\"Flamme\"";
    std::array<bool, std::size(fields)> seen{};
    if (!eat('(')) return std::nullopt;
    space();
    if (!eat('{')) return std::nullopt;
    for (size_t n = 0; n < std::size(fields); ++n) {
        space();
        const auto f = std::ranges::find(fields, word(), &Field::key);
        const size_t k = static_cast<size_t>(f - std::begin(fields));
        if (f == std::end(fields) || std::exchange(seen[k], true)) return std::nullopt;
        space();
        if (!eat(':')) return std::nullopt;
        space();
        const size_t from = at;
        std::string value;
        double v = 0;
        if (f->kind == Flag) {
            value = word();
            if (value != "true" && value != "false") return std::nullopt;
        } else if (f->kind == Color) {
            char hex[12] = "\"#ff";
            if (!eat('[')) return std::nullopt;
            for (int c = 0; c < 3; ++c) {
                space();
                // Un niveau de 8 bits, écrit avec 14 décimales
                if ((c && (!eat(',') || (space(), false))) || !number(v) || v < 0 || v > 1 || std::abs(v * 255 - std::round(v * 255)) > 1e-10) return std::nullopt;
                std::snprintf(hex + 4 + 2 * c, 3, "%02x", static_cast<unsigned>(std::lround(v * 255)));
                space();
            }
            if (!eat(']')) return std::nullopt;
            value = std::string(hex) + '"';
        } else {
            if (!number(v) || v < f->lo || v > f->hi || (f->kind == Choice && v != std::floor(v))) return std::nullopt;
            if (f->key == "mFlameType") v = static_cast<int>(types[static_cast<size_t>(v)]);
            value = numberText(f->kind == Fixed ? 0 : v); // « arrange » vaut toujours 1 : la première disposition
        }
        state += std::string(",\"") + f->field + "\":" + value;
        if (places) places->push_back({f, from, at - from});
        space();
        if (n + 1 < std::size(fields) && !eat(',')) return std::nullopt;
    }
    if (!eat('}')) return std::nullopt;
    space();
    if (!eat(')') || at != text.size()) return std::nullopt;
    return stepOf("filter.render.flame", {"l:" + state + "}"}, true);
}

// Une valeur de la boîte Flamme, écrite comme Photoshop ; vide : le texte ne peut pas la tenir
std::string flameText(const flame::Field& f, const json::Value& v)
{
    using namespace flame;
    if (f.kind == Flag) return !v.isBool() ? "" : v.toBool() ? "true" : "false";
    if (f.kind == Color) {
        const std::string hex = v.isString() ? v.toString() : std::string();
        if (hex.size() != 9 || !hex.starts_with("#ff")) return {};
        std::string out = "[";
        for (int c = 0; c < 3; ++c) {
            unsigned level = 0;
            const char* from = hex.data() + 3 + 2 * c;
            if (const auto r = std::from_chars(from, from + 2, level, 16); r.ec != std::errc() || r.ptr != from + 2) return {};
            char b[32]; // 14 décimales, sans les zéros de la fin
            const auto r = std::to_chars(b, b + sizeof b, level / 255.0, std::chars_format::fixed, 14);
            std::string part(b, r.ptr);
            part.erase(part.find_last_not_of('0') + 1);
            if (part.ends_with('.')) part.pop_back();
            out += (c ? ", " : "") + part;
        }
        return out + "]";
    }
    if (!v.isNumber()) return {};
    double n = v.toNumber();
    if (f.kind == Fixed) return n == 0 ? "1" : "";
    if (f.key == "mFlameType") {
        const auto t = std::ranges::find(types, n, [](art::FlameType x) { return double(static_cast<int>(x)); });
        if (t == std::end(types)) return {};
        n = double(t - std::begin(types));
    }
    return n < f.lo || n > f.hi || (f.kind == Choice && n != std::floor(n)) ? std::string() : numberText(n);
}

// Une étape Flamme venue d'un .atn dont les réglages ont changé : son évènement, où seules les valeurs changées sont récrites, le
// reste du texte gardé (PhotoCraft #30317, steps_flame.rs). Vide : un réglage que Photoshop n'a pas, l'étape s'écrit pour Imagine
std::string flameEvent(const ActionStep& s)
{
    const auto raw = base64Decode(s.photoshop);
    if (!raw || raw->size() <= 8 || s.values.size() != 1 || !s.values[0].starts_with("l:{")) return {};
    try {
        Reader r(*raw);
        Item it = readItem(r, false);
        std::vector<flame::Place> places;
        const auto old = it.descriptor ? flameStep(*it.descriptor, &places) : std::nullopt;
        const auto now = json::parse(s.values[0].substr(2));
        const auto was = old ? json::parse(old->values[0].substr(2)) : std::nullopt;
        if (!was || !now || !now->isObject()) return {};
        // Un champ de plus (objet dynamique : le tracé, le déplacement) ne passe que vide
        for (const auto& [key, v] : now->members())
            if (key != "render" && !was->find(key) && !(key == "path" && v.isArray() && v.items().empty())) return {};
        Writer before;
        writeDescriptor(before, *it.descriptor);
        if (before.out.size() > raw->size() || !std::equal(before.out.rbegin(), before.out.rend(), raw->rbegin())) return {};
        std::string text = *it.descriptor->text("decoScriptParameters");
        std::ranges::sort(places, std::ranges::greater{}, &flame::Place::at);
        for (const flame::Place& p : places) {
            const json::Value *a = was->find(p.field->field), *b = now->find(p.field->field);
            if (!a || !b) return {};
            const std::string value = flameText(*p.field, *b);
            if (value.empty()) return {};
            if (value != flameText(*p.field, *a)) text.replace(p.at, p.length, value);
        }
        for (auto& [key, v] : it.descriptor->items)
            if (key == "decoScriptParameters") v.text = text;
        if (!flameStep(*it.descriptor)) return {};
        Writer w;
        w.bytes(std::span<const uint8_t>(*raw).first(raw->size() - before.out.size()));
        writeDescriptor(w, *it.descriptor);
        return w.out.size() - (raw->size() - before.out.size()) > flame::kMaxEvent ? std::string() : base64Encode(w.out);
    } catch (const PsdError&) {
        return {};
    }
}

// Réglages d'une boîte, relus champ par champ : le nombre, son curseur le suit (« - »)
void field(std::vector<std::string>& values, double v) { values.insert(values.end(), {"s:" + numberText(v), "-"}); }

// Les nombres et les cases d'une boîte enregistrée, dans leur ordre ; vide si l'un d'eux n'est pas dit
struct Fields {
    std::vector<double> numbers;
    std::vector<bool> boxes;
};
std::optional<Fields> fieldsOf(const std::vector<std::string>& values)
{
    Fields f;
    for (const std::string& v : values) {
        if (v.starts_with("b:")) f.boxes.push_back(v == "b:1");
        if (!v.starts_with("s:")) continue;
        double n = 0;
        const auto r = std::from_chars(v.data() + 2, v.data() + v.size(), n);
        if (r.ec != std::errc() || r.ptr != v.data() + v.size() || !std::isfinite(n)) return std::nullopt;
        f.numbers.push_back(n);
    }
    return f;
}

// Tons foncés/Tons clairs (PhotoCraft #5830) : chaque clé par son code ou par son nom ; absente, elle garde le réglage par défaut
constexpr const char* kShadowTones[2][2] = {{"sdwM", "shadowMode"}, {"hglM", "highlightMode"}};
constexpr const char* kShadowTone[3][2] = {{"Amnt", "amount"}, {"Wdth", "width"}, {"Rds ", "radius"}};
constexpr const char* kShadowRest[4][2] = {{"ClrC", "colorCorrection"}, {"Cntr", "center"}, {"BlcC", "blackClip"}, {"WhtC", "whiteClip"}};
Mapped shadowsStep(const Descriptor& d)
{
    const ShadowsHighlights p;
    const float usual[2][3] = {{p.shadowAmount, p.shadowTone, p.shadowRadius}, {p.highlightAmount, p.highlightTone, p.highlightRadius}};
    const float rest[4] = {p.color, p.midtone, p.blackClip, p.whiteClip};
    const float low[4] = {-100, -100, 0, 0}, high[4] = {100, 100, 50, 50};
    const auto read = [](const Descriptor* of, const char* const (&key)[2], float absent) {
        const auto v = of ? of->number(key[0]) : std::nullopt;
        return v ? *v : of ? of->number(key[1]).value_or(std::round(absent * 1000.0) / 1000) : absent;
    };
    std::vector<std::string> values{"-"};
    for (size_t t = 0; t < 2; ++t) {
        const Descriptor* tone = d.obj(kShadowTones[t][0]);
        if (!tone) tone = d.obj(kShadowTones[t][1]);
        for (size_t i = 0; i < 3; ++i) field(values, std::clamp(read(tone, kShadowTone[i], usual[t][i]), 0.0, i == 2 ? 2500.0 : 100.0));
    }
    for (size_t i = 0; i < 4; ++i) field(values, std::clamp(read(&d, kShadowRest[i], rest[i]), double(low[i]), double(high[i])));
    return {stepOf("image.adjustments.shadowsHighlights", std::move(values), true)};
}
std::optional<Descriptor> shadowsTo(const std::vector<std::string>& values)
{
    const auto f = fieldsOf(values);
    if (!f || f->numbers.size() != 10) return std::nullopt;
    const auto& n = f->numbers;
    const auto whole = [](double v) { return Value::integer(static_cast<int32_t>(std::lround(v))); };
    Descriptor d;
    for (size_t t = 0; t < 2; ++t)
        d.with(kShadowTones[t][0], Value::obj(std::move(Descriptor("adaptCorrectTones").with("Amnt", Value::unit("#Prc", n[t * 3])).with("Wdth", Value::unit("#Prc", n[t * 3 + 1])).with("Rds ", whole(n[t * 3 + 2])))));
    return std::move(d.with("BlcC", Value::dbl(n[8])).with("WhtC", Value::dbl(n[9])).with("Cntr", whole(n[7])).with("ClrC", whole(n[6])));
}

// Peinture à l'huile (PhotoCraft #10610) : une clé absente prend la valeur de Photoshop, qui n'est pas celle de la boîte.
// Les nombres sont des doubles sans unité, l'angle un entier ; autre chose garde l'étape sans la jouer.
Mapped oilPaintStep(const Descriptor& d)
{
    struct Key {
        const char* key;
        double absent, low, high;
        Value::Type type = Value::Type::Double;
    };
    static constexpr Key keys[] = {{"stylization", 4, .1, 10}, {"cleanliness", 2.3, 0, 10}, {"brushScale", .8, .1, 10}, {"microBrush", 10, 0, 10},
                                   {"LghD", -60, -180, 180, Value::Type::Integer}, {"specularity", 1.3, 0, 10}};
    if (!only(d, {"lightingOn", "stylization", "cleanliness", "brushScale", "microBrush", "LghD", "specularity"})) return {};
    const Value* light = d.get("lightingOn");
    if (light && light->type != Value::Type::Boolean) return {};
    std::vector<std::string> values{"-"};
    for (const Key& k : keys) {
        const Value* v = d.get(k.key);
        if (v && (v->type != k.type || !std::isfinite(v->number))) return {};
        if (k.key == std::string_view("LghD")) values.push_back(d.flag("lightingOn", true) ? "b:1" : "b:0");
        field(values, std::clamp(v ? v->number : k.absent, k.low, k.high));
    }
    return {stepOf("filter.stylize.oilPaint", std::move(values), true)};
}
std::optional<Descriptor> oilPaintTo(const std::vector<std::string>& values)
{
    const auto f = fieldsOf(values);
    if (!f || f->numbers.size() != 6 || f->boxes.empty() || std::fmod(f->numbers[4], 1) != 0) return std::nullopt;
    const auto& n = f->numbers;
    Descriptor d;
    d.with("lightingOn", Value::boolean(f->boxes.back()));
    d.with("stylization", Value::dbl(n[0])).with("cleanliness", Value::dbl(n[1])).with("brushScale", Value::dbl(n[2])).with("microBrush", Value::dbl(n[3]));
    return std::move(d.with("LghD", Value::integer(static_cast<int32_t>(n[4]))).with("specularity", Value::dbl(n[5])));
}

// Correspondance de la couleur sans source (PhotoCraft #10609, #25767). Celle qui part d'une autre image ne la nomme pas : elle
// est gardée. Sans clé « selection », la case Ignorer la sélection était cochée.
constexpr std::pair<const char*, int> kMatchColor[] = {{"Lght", 100}, {"ClrR", 100}, {"Fade", 0}};
Mapped matchColorStep(const Descriptor& d)
{
    const auto on = [&](const char* key) { return !d.get(key) || (d.get(key)->type == Value::Type::Boolean && d.flag(key, false)); };
    if (!only(d, {"Lght", "ClrR", "Fade", "noReference", "selection"}) || !on("noReference") || !on("selection")) return {};
    std::vector<std::string> values{"-", d.get("selection") ? "b:0" : "b:1"};
    for (const auto& [key, absent] : kMatchColor) {
        const Value* v = d.get(key);
        const double low = key == std::string_view("Fade") ? 0 : 1, high = low == 0 ? 100 : 200;
        if (v && (v->type != Value::Type::Integer || v->number < low || v->number > high)) return {};
        field(values, v ? v->number : absent);
    }
    values.insert(values.end(), {"b:0", "-", "-", "c:0"});
    return {stepOf("image.adjustments.matchColor", std::move(values), true)};
}
std::optional<Descriptor> matchColorTo(const std::vector<std::string>& values)
{
    const auto f = fieldsOf(values);
    const auto source = std::ranges::find_if(values, [](const std::string& v) { return v.starts_with("c:"); });
    // Les cases : Aperçu si elle est dite, Ignorer la sélection, Neutraliser, puis celles de la sélection, sans effet sans source
    if (!f || f->numbers.size() != 3 || source == values.end() || *source != "c:0") return std::nullopt;
    const size_t first = static_cast<size_t>(std::ranges::find_if(values, [](const std::string& v) { return v.starts_with("s:"); }) - values.begin());
    const auto neutral = std::find_if(values.begin() + static_cast<std::ptrdiff_t>(first), values.end(), [](const std::string& v) { return v.starts_with("b:"); });
    if (first == 0 || !values[first - 1].starts_with("b:") || neutral == values.end() || *neutral != "b:0") return std::nullopt;
    Descriptor d;
    for (size_t i = 0; i < 3; ++i) {
        if (std::fmod(f->numbers[i], 1) != 0) return std::nullopt;
        d.with(kMatchColor[i].first, Value::integer(static_cast<int32_t>(f->numbers[i])));
    }
    d.with("noReference", Value::boolean(true));
    if (values[first - 1] == "b:0") d.with("selection", Value::boolean(true));
    return d;
}

// Flou de forme : le rayon, avec le cercle, ou une forme que désigne son identifiant. La lecture la cherche dans la bibliothèque,
// jamais d'après son nom (PhotoCraft, steps_shape_blur.rs)
constexpr int kShapeOrigin = 9;
Mapped shapeBlurStep(const Descriptor& d)
{
    const Value *r = d.get("Rds "), *shape = d.get("customShape"), *origin = d.get("keyOriginType");
    if (!only(d, {"Rds ", "customShape", "keyOriginType"}) || (!shape && origin) || (origin && (origin->type != Value::Type::Integer || origin->number != kShapeOrigin)) || (r && (r->type != Value::Type::Unit || r->text != "#Pxl" || !(r->number >= 5 && r->number <= 1000)))) return {};
    std::vector<std::string> values{"-"};
    field(values, r ? r->number : 10);
    if (shape) {
        const Descriptor* s = d.obj("customShape");
        const auto name = s ? s->text("Nm  ") : std::nullopt, id = s ? s->text("Idnt") : std::nullopt;
        if (!name || !id || id->empty() || s->classId != "customShape" || !only(*s, {"Nm  ", "Idnt"})) return {};
        values.push_back("l:" + json::Value::array({json::Value(*name), json::Value(""), json::Value(*id)}).dump());
    } else values.push_back("l:[0]");
    return {stepOf("filter.blur.shapeBlur", std::move(values), true)};
}
std::optional<Descriptor> shapeBlurTo(const std::vector<std::string>& values)
{
    const auto f = fieldsOf(values);
    const auto held = std::ranges::find_if(values, [](const std::string& v) { return v.starts_with("l:["); });
    if (!f || f->numbers.size() != 1 || held == values.end()) return std::nullopt;
    Descriptor d;
    d.with("Rds ", Value::unit("#Pxl", f->numbers[0]));
    if (*held == "l:[0]") return d;
    const auto shape = json::parse(held->substr(2)); // nom, tracé d'Imagine, identifiant
    if (!shape || shape->items().size() != 3 || shape->items()[2].toString().empty()) return std::nullopt;
    d.with("customShape", Value::obj(std::move(Descriptor("customShape").with("Nm  ", Value::str(shape->items()[0].toString())).with("Idnt", Value::str(shape->items()[2].toString())))));
    return std::move(d.with("keyOriginType", Value::integer(kShapeOrigin)));
}

// Remplacement de couleur : la boîte Lab des échantillons, sans passer par le RVB. Une couleur choisie seule n'en a pas : elle
// reste à Imagine
constexpr const char* kReplaced[] = {"Fzns", "Mnm ", "Mxm ", "H   ", "Strt", "Lght", "colorModel"};
const std::vector<std::string> kReplacedLead{"-", "b:0"}; // Aperçu, Couleurs localisées
constexpr const char* kLab[] = {"Lmnc", "A   ", "B   "};
std::optional<std::array<double, 3>> labOf(const Descriptor* d)
{
    if (!d || d->classId != "LbCl" || d->items.size() != 3) return std::nullopt;
    std::array<double, 3> lab;
    for (size_t i = 0; i < 3; ++i) {
        const Value* v = d->get(kLab[i]);
        if (!v || v->type != Value::Type::Double || !std::isfinite(v->number)) return std::nullopt;
        lab[i] = v->number;
    }
    return lab;
}
Mapped replaceColorStep(const Descriptor& d)
{
    const auto lo = labOf(d.obj("Mnm ")), hi = labOf(d.obj("Mxm "));
    if (d.items.size() != std::size(kReplaced) || !lo || !hi) return {};
    for (size_t i = 0; i < 3; ++i)
        if ((*lo)[i] > (*hi)[i]) return {};
    const auto whole = [&](const char* key, double low, double high) -> std::optional<double> {
        const Value* v = d.get(key);
        return v && v->type == Value::Type::Integer ? std::optional(std::clamp(v->number, low, high)) : std::nullopt;
    };
    const auto fuzz = whole("Fzns", 0, 200), hue = whole("H   ", -180, 180), sat = whole("Strt", -100, 100), light = whole("Lght", -100, 100), model = whole("colorModel", -1, 1);
    if (!fuzz || !hue || !sat || !light || model != 0) return {};
    std::string box = "l:[";
    for (const auto& corner : {*lo, *hi})
        for (const double v : corner) box += (box.size() > 3 ? "," : "") + numberText(v);
    std::vector<std::string> values(kReplacedLead);
    field(values, *fuzz);
    values.insert(values.end(), {"-", "-"});
    for (const double v : {*hue, *sat, *light}) field(values, v);
    values.push_back(box + "]");
    return {stepOf("image.adjustments.replaceColor", std::move(values), true)};
}
std::optional<Descriptor> replaceColorTo(const std::vector<std::string>& values)
{
    const auto f = fieldsOf(values);
    if (!f || f->numbers.size() != 4 || std::ranges::any_of(f->numbers, [](double v) { return std::fmod(v, 1) != 0; })) return std::nullopt;
    if (values.size() < 2 || values[1] == "b:1") return std::nullopt; // Couleurs localisées
    const auto text = std::ranges::find_if(values, [](const std::string& v) { return v.starts_with("l:["); });
    if (text == values.end() || !text->ends_with("]")) return std::nullopt;
    std::vector<double> box;
    for (size_t at = 3; at < text->size(); at = std::min(text->find(',', at), text->size() - 1) + 1) {
        double v = 0;
        const char* end = text->data() + std::min(text->find(',', at), text->size() - 1);
        const auto [stop, error] = std::from_chars(text->data() + at, end, v);
        if (error != std::errc() || stop != end) return std::nullopt;
        box.push_back(v);
    }
    if (box.size() != 6) return std::nullopt; // une couleur choisie seule
    const auto lab = [&](size_t at) {
        Descriptor d("LbCl");
        for (size_t i = 0; i < 3; ++i) d.with(kLab[i], Value::dbl(box[at + i]));
        return Value::obj(std::move(d));
    };
    const auto whole = [&](size_t i) { return Value::integer(static_cast<int32_t>(f->numbers[i])); };
    Descriptor d;
    d.with("Fzns", whole(0)).with("Mnm ", lab(0)).with("Mxm ", lab(3)).with("H   ", whole(1));
    return std::move(d.with("Strt", whole(2)).with("Lght", whole(3)).with("colorModel", Value::integer(0)));
}

// Zone de mise au point sans réglage : plage et bruit automatiques, vers la sélection (PhotoCraft #10610)
const std::vector<std::string> kFocusArea{"-", "-", "-", "b:1", "-", "b:1", "b:0", "c:0"};

constexpr double kMaxTrap = 32767;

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
        if (!d.items.empty() && (p.command == std::string_view("layer.mergeVisible") || p.command == std::string_view("image.crop") || p.command == std::string_view("select.grow") ||
                                 p.command == std::string_view("layer.mergeLayers") || p.command == std::string_view("file.save") || p.command == std::string_view("edit.copy") ||
                                 (p.command == std::string_view("layer.new.artboardFromGroup") && d.get("artboard"))))
            break; // leurs réglages se lisent plus bas
        if (!d.items.empty() && !(p.target && only(d, {"null"}) && (!d.get("null") || is(refOf(d, "null"), "Lyr ")))) return {};
        return {stepOf(p.command)};
    }
    if (code == "Stop") {
        const std::string message = d.text("Msge").value_or("");
        return {stepOf(kActionStopCommand, {d.flag("Cntn", false) ? "1" : "0", message})};
    }
    if (code == "autoCutout" && only(d, {"sampleAllLayers"})) return d.flag("sampleAllLayers", false) ? Mapped{stepOf("select.subject")} : playable({.kind = Op::Kind::Subject}); // la commande prend tous les calques
    if (code == "adaptCorrect") return shadowsStep(d);
    if (code == "oilPaint") return oilPaintStep(d);
    if (code == "matchColor") return matchColorStep(d);
    if (code == "shapeBlur") return shapeBlurStep(d);
    if (code == "RplC") return replaceColorStep(d);
    if (code == "focusMask") return d.items.empty() ? Mapped{stepOf("select.focusArea", kFocusArea, true)} : Mapped{};
    // Ciel, sur le calque actif seul quand l'étape ne dit rien (PhotoCraft #10610)
    if (code == "selectSky" && only(d, {"sampleAllLayers"}) && (!d.get("sampleAllLayers") || d.get("sampleAllLayers")->type == Value::Type::Boolean))
        return d.flag("sampleAllLayers", false) ? Mapped{stepOf("select.sky")} : playable({.kind = Op::Kind::Subject, .v = {1}});
    // Les documents faits à l'enregistrement ne disent rien de ceux d'aujourd'hui (PhotoCraft #10609)
    if (code == "SplC") return only(d, {"documentIDs"}) ? playable({.kind = Op::Kind::SplitChannels}) : Mapped{};
    if (code == "MSpt") return d.items.empty() ? playable({.kind = Op::Kind::MergeSpot}) : Mapped{};
    // Recouvrement : au moins un pixel, 32 767 au plus ; une fraction est gardée, et arrondie quand l'étape se joue (PhotoCraft #10609)
    if (code == "Trap" && only(d, {"Wdth"})) {
        const Value* w = d.get("Wdth");
        if (w && (w->type != Value::Type::Unit || w->text != "#Pxl" || !std::isfinite(w->number) || !(w->number >= 1))) return {};
        return {stepOf("image.trap", {"s:" + numberText(w ? std::min(w->number, kMaxTrap) : 1)}, true)};
    }
    if (code == "RmvL") return d.items.empty() ? Mapped{stepOf("layer.layerMask.delete")} : Mapped{};
    if (code == "Dfrg") { // Supprimer la frange, dans les limites de la boîte
        const Value* w = d.get("Wdth");
        if (!only(d, {"Wdth"}) || !w || w->type != Value::Type::Unit || w->text != "#Pxl" || !(w->number >= 1 && w->number <= 200)) return {};
        return {stepOf("layer.matting.defringe", {"s:" + numberText(w->number)}, true)};
    }
    if (code == "scaleEffectsEvent") { // des pour cent entiers, comme la boîte les enregistre
        const Value* v = d.get("Scl ");
        if (!only(d, {"Scl "}) || !v || v->type != Value::Type::Unit || v->text != "#Prc" || !(v->number >= 1 && v->number <= 1000) || v->number != std::floor(v->number)) return {};
        return {stepOf("layer.layerStyle.scaleEffects", {"s:" + numberText(v->number), "r:" + numberText(v->number)}, true)};
    }
    if (code == "trim") {
        const auto basis = std::ranges::find(kTrimBasis, d.enumValue("trimBasedOn"), [](const char* c) { return std::string_view(c); });
        if (!only(d, {"trimBasedOn", "Top ", "Btom", "Left", "Rght"}) || (d.get("trimBasedOn") && basis == std::end(kTrimBasis))) return {};
        std::vector<std::string> values;
        const auto chosen = d.get("trimBasedOn") ? basis - std::begin(kTrimBasis) : 0; // sans rien dire : les pixels transparents
        for (int k = 0; k < 3; ++k) values.push_back(k == chosen ? "b:1" : "b:0");
        for (const char* side : kTrimSides) {
            if (const Value* v = d.get(side); v && v->type != Value::Type::Boolean) return {};
            values.push_back(d.flag(side, true) ? "b:1" : "b:0");
        }
        return {stepOf("image.trim", std::move(values), true)};
    }
    if (code == "applyImageStackPluginRenderer") { // la classe dit le mode ; le nom, traduit, ne compte pas
        const Value* plugin = d.get("imageStackPlugin");
        const auto mode = std::ranges::find_if(kStackModes, [&](const StackEvent& m) { return plugin && plugin->type == Value::Type::Class && plugin->id == m.id; });
        if (mode == std::end(kStackModes) || !d.text("Nm  ") || !only(d, {"imageStackPlugin", "Nm  "})) return {};
        return {stepOf(std::string(kStackCommand) + mode->mode)};
    }
    if (code == "linkSelectedLayers" || code == "unlinkSelectedLayers") {
        if (!only(d, {"null"}) || (d.get("null") && !is(refOf(d, "null"), "Lyr "))) return {};
        return playable({.kind = Op::Kind::LinkState, .v = {double(code == "linkSelectedLayers")}});
    }
    if (code == "showAlteredVideo" || code == "hideAlteredVideo") return d.items.empty() ? playable({.kind = Op::Kind::AlteredVideo, .v = {double(code == "showAlteredVideo")}}) : Mapped{};
    // Un fichier d'action se partage : seul un fichier local, par son chemin entier, se lit ; un partage de réseau ou un chemin
    // coupé par un zéro reste gardé (PhotoCraft 118b18fbc6)
    if (code == "addVideoLayer" || code == "replaceFootage") {
        const std::string path = localPath(d.get("null"));
        if (!only(d, {"null"}) || path.empty()) return {};
        return playable({.kind = Op::Kind::VideoFile, .v = {double(code == "replaceFootage")}, .text = path});
    }
    if (code == "applyLocking") { // un bouton de verrou du panneau Calques
        const Descriptor* locks = d.obj("layerLocking");
        const auto o = locks && only(d, {"null", "layerLocking"}) && (!d.get("null") || is(refOf(d, "null"), "Lyr ")) ? lockOp(locks, nullptr) : std::nullopt;
        return o && o->v[0] != 0 ? playable(*o) : Mapped{};
    }
    if (code == "applyComp") {
        const auto comp = refOf(d, "null");
        if (!only(d, {"null"}) || !comp || comp->classId != "compsClass") return {};
        if (comp->kind == "name" && !comp->value.empty()) return playable({.kind = Op::Kind::ApplyComp, .text = comp->value});
        // Son rang, son identifiant ou « la suivante » (PhotoCraft #10603) ; un rang négatif est un grand nombre, sans composition
        if (comp->kind == "indx") return playable({.kind = Op::Kind::ApplyComp, .v = {1, double(std::min(comp->number, 1000000u))}});
        if (comp->kind == "Idnt" && comp->number < 1000000000u) return playable({.kind = Op::Kind::ApplyComp, .v = {2, double(comp->number)}});
        const std::string which = comp->value.substr(0, comp->value.find_last_not_of(' ') + 1);
        if (comp->kind == "Enmr" && comp->type == "Ordn" && std::ranges::find(kCompOrders, which) != std::end(kCompOrders)) return playable({.kind = Op::Kind::ApplyComp, .v = {3}, .text = which});
        return {};
    }
    if (code == "assignProfile") {
        const char* profile = lookup(kProfiles, d.text("T   ").value_or(d.text("profile").value_or("")));
        if (!profile || !only(d, {"null", "T   ", "profile"}) || (d.get("null") && !is(refOf(d, "null"), "Dcmn"))) return {};
        return playable({.kind = Op::Kind::AssignProfile, .text = profile});
    }
    if (code == "collapseAllGroupsEvent") return only(d, {"null"}) ? playable({.kind = Op::Kind::CollapseGroups}) : Mapped{};
    if (code == "displace") return displaceStep(d);
    if (code == "Plc ") return placeStep(d);
    if (const auto smart = std::ranges::find(kSmartFiles, code, [](const auto& e) { return std::string_view(e.first); }); smart != std::end(kSmartFiles)) {
        const int action = static_cast<int>(smart - std::begin(kSmartFiles));
        const bool links = action == Op::ConvertToLinked;
        // Le numéro d'un calque ne vaut que dans le document de l'enregistrement
        const Value* id = action <= Op::RelinkToFile ? d.get("LyrI") : nullptr;
        const std::string path = localPath(d.get(links ? "Usng" : "null"));
        if (path.empty() || !(links ? only(d, {"null", "Usng"}) && (!d.get("null") || is(refOf(d, "null"), "Lyr ")) : only(d, {"null", "LyrI"}))) return {};
        if (d.get("LyrI") && !(id && id->type == Value::Type::Integer && id->number > 0)) return {};
        return playable({.kind = Op::Kind::SmartFile, .v = {double(action)}, .text = path});
    }
    if (code == "artboardFromLayerGroupEvent" || code == "editArtboardEvent") return boardStep(d, code == "editArtboardEvent");
    if (code == "ASty") { // un clic dans le panneau Styles : le style, par son nom, sur les calques choisis
        const auto style = refOf(d, "null");
        if (!style || style->kind != "name" || style->classId != "Styl" || !only(d, {"null", "T   "}) || (d.get("T   ") && !is(refOf(d, "T   "), "Lyr "))) return {};
        return playable({.kind = Op::Kind::StylePreset, .text = style->value});
    }
    if (code == "refineSelectionEdge" || code == "smartBrushWorkspace") {
        const bool brush = code == "smartBrushWorkspace";
        const auto& keys = kRefineKeys[brush];
        SelectAndMask s;
        const auto number = [&](size_t k, float& v, float lo, float hi) {
            if (const double n = num(d, keys[k], v); std::isfinite(n)) v = std::clamp(static_cast<float>(n), lo, hi);
        };
        number(0, s.params.radius, 0, 250);
        number(1, s.params.smooth, 0, 100);
        number(2, s.params.feather, 0, 1000);
        number(3, s.params.contrast, 0, 100);
        number(4, s.params.shiftEdge, -100, 100);
        number(5, s.amount, 0, 100);
        s.params.smartRadius = d.flag(keys[6], false);
        s.decontaminate = d.flag(keys[7], false);
        s.allLayers = brush && d.flag("sampleAllLayers", false);
        if (const std::string to = d.enumValue("refineEdgeOutput"); !to.empty()) {
            const auto at = std::ranges::find(kRefineOutputs, to, [](const auto& p) { return std::string_view(p.first); });
            if (at == std::end(kRefineOutputs)) return {};
            s.output = at->second;
        }
        return playable(selectAndMaskOp(s));
    }
    if (code == kContentFillEvent) return contentFillStep(d);
    if (code == kPerspectiveWarpEvent) return perspectiveWarpStep(d);
    if (code == "Ply ") {
        const std::string target = actionTarget(refsOf(d, "null"));
        return only(d, {"null"}) && !target.empty() ? playable({.kind = Op::Kind::Play, .text = target}) : Mapped{};
    }
    if (code == "conditional") return conditionalStep(d);
    if (code == "Expr") return webStep(d);
    if (code == "spellCheck") return spellingStep(d);
    if (code == "animationFramesFromLayers") return {{}, true}; // une animation d'images, qu'Imagine n'a pas : le document n'y perd rien
    if (const int combine = combineOf(code); combine != Op::Replace) {
        if (code == "AddT" || code == "SbtF" || code == "IntW") return shapeStep(d, combine);
        const char* other = code == "Add " ? "T   " : code == "Sbtr" ? "From" : "With";
        if (is(refOf(d, "null"), "Path") && isSelection(refOf(d, other))) return pathSelection(d, combine);
        auto o = channelSource(refsOf(d, "null"));
        if (!o || !isSelection(refOf(d, other)) || !only(d, {"null", other})) return {};
        o->v[0] = combine;
        return playable(*o);
    }
    if (code == "Trnf") return transformStep(d);
    if (code == "copy" && isSelection(refOf(d, "null")) && only(d, {"null", "T   "}) && d.obj("T   ")) { // les pixels, copiés sur place avec un décalage
        int unit = 0;
        const Descriptor* by = d.obj("T   ");
        const auto v = only(*by, {"Hrzn", "Vrtc"}) ? lengths(*by, {"Hrzn", "Vrtc"}, unit) : std::nullopt;
        return v ? playable({.kind = Op::Kind::CopySelected, .v = {(*v)[0], (*v)[1], double(unit)}}) : Mapped{};
    }
    if (code == "applyImageEvent" || code == "AppI") {
        const Descriptor* with = d.obj("With");
        const Refs r = with ? refsOf(*with, "T   ") : Refs{};
        const bool merged = r.size() == 2 && is(r[0], "Chnl", "RGB ") && is(r[1], "Lyr ", "Mrgd");
        return merged && only(d, {"With"}) && only(*with, {"T   "}) ? playable({.kind = Op::Kind::ApplyMerged}) : Mapped{};
    }
    if (code == "Grdn") { // tracé avec l'outil Dégradé, du premier plan à l'arrière-plan
        static constexpr std::pair<const char*, GradientType> types[] = {{"Lnr ", GradientType::Linear}, {"Rdl ", GradientType::Radial}, {"Angl", GradientType::Angle}, {"Rflc", GradientType::Reflected}, {"Dmnd", GradientType::Diamond}};
        const Descriptor *from = d.obj("From"), *to = d.obj("T   ");
        int unit = 0, other = 0;
        const auto a = from ? lengths(*from, {"Hrzn", "Vrtc"}, unit) : std::nullopt, b = to ? lengths(*to, {"Hrzn", "Vrtc"}, other) : std::nullopt;
        const auto type = std::ranges::find(types, d.enumValue("Type"), [](const auto& t) { return std::string_view(t.first); });
        if (const Descriptor* g = d.obj("Grad")) { // ses propres couleurs, un mode et une opacité (PhotoCraft, steps_gradient.rs)
            const int mode = modeOf(d, static_cast<int>(BlendMode::Normal));
            const double opacity = percentOf(d, "Opct", 100);
            const std::string method = d.enumValue("gradientsInterpolationMethod");
            if (!only(d, {"From", "T   ", "Type", "Dthr", "UsMs", "Rvrs", "Grad", "Opct", "Md  ", "gradientsInterpolationMethod"}) || !a || !b || unit != other || type == std::end(types) || !plainGradient(d)) return {};
            if (mode < 0 || mode == static_cast<int>(BlendMode::PassThrough) || !(opacity >= 1) || method.empty()) return {};
            const std::string look = numberText(opacity) + ";" + std::to_string(mode) + ";" + std::to_string(int(d.flag("UsMs", false))) + ";" + method;
            Descriptor own;
            own.with("Grad", Value::obj(*g));
            return playable({.kind = Op::Kind::Gradient, .v = {(*a)[0], (*a)[1], (*b)[0], (*b)[1], double(unit + 10 * static_cast<int>(type->second)), double(d.flag("Dthr", false) + 2 * d.flag("Rvrs", false))},
                             .text = joined(look, packed(own))});
        }
        const auto* stops = d.list("With");
        if (!only(d, {"From", "T   ", "Type", "Dthr", "UsMs", "Rvrs", "With"}) || !a || !b || unit != other || type == std::end(types) || !stops || stops->size() != 2) return {};
        for (size_t k = 0; k < 2; ++k) {
            const Descriptor* s = (*stops)[k].desc();
            if (!s || !only(*s, {"Type", "Lctn", "Mdpn"}) || s->enumValue("Type") != (k ? "BckC" : "FrgC") || num(*s, "Lctn", -1) != (k ? 4096 : 0) || num(*s, "Mdpn", 50) != 50) return {};
        }
        return playable({.kind = Op::Kind::Gradient, .v = {(*a)[0], (*a)[1], (*b)[0], (*b)[1], double(unit + 10 * static_cast<int>(type->second)), double(d.flag("Dthr", false) + 2 * d.flag("Rvrs", false))}});
    }
    if (code == "Lnk ") { // le calque actif avec un autre
        const auto* list = d.list("T   ");
        if (!only(d, {"null", "T   "}) || !is(refOf(d, "null"), "Lyr ") || !list) return {};
        std::string name;
        for (const Value& v : *list) {
            const Refs r = refsIn(&v);
            if (r.size() == 1 && is(r[0], "Lyr ")) continue;
            if (r.size() != 1 || r[0].kind != "name" || r[0].classId != "Lyr " || !name.empty()) return {};
            name = r[0].value;
        }
        return name.empty() ? Mapped{} : playable({.kind = Op::Kind::LinkLayers, .text = name});
    }
    if (it.event == kModeEvent && d.items.empty()) { // Changement de mode conditionnel, sans réglage : sa boîte s'ouvre
        ActionStep s = stepOf("file.automate.conditionalModeChange", {}, true);
        s.dialog = true;
        return {std::move(s)};
    }
    if (code == "save") return saveStep(d);
    if (code == "Opn ") return openStep(d);
    if (code == "perspectiveCrop") return perspectiveCropStep(d);
    if (code == "Btch") return batchStep(d);
    if (code == "Crop") {
        const Descriptor* to = d.obj("To  ");
        int unit = 0;
        const auto v = to ? lengths(*to, {"Top ", "Left", "Btom", "Rght"}, unit) : std::nullopt;
        if (!v || unit != Op::Pixels || to->classId != "Rctn" || !((*v)[2] > (*v)[0]) || !((*v)[3] > (*v)[1]) || !finite(d)) return {};
        if (!only(d, {"To  ", "Angl", "Dlt ", "cropAspectRatioModeKey", "constrainProportions"})) return {}; // une taille ou un remplissage de plus
        // L'évènement donne la rotation de l'image, le cadre tourne dans l'autre sens (mesuré par PhotoCraft)
        const double angle = num(d, "Angl", 0);
        return playable({.kind = Op::Kind::Crop, .v = {(*v)[0], (*v)[1], (*v)[2], (*v)[3], angle == 0 ? 0 : -angle, double(d.flag("Dlt ", true))}});
    }
    if (code == "Strk") {
        const Value* width = d.get("Wdth");
        const std::string where = d.enumValue("Lctn");
        const int location = where == "Insd" ? 0 : where == "Cntr" ? 1 : where == "Otsd" || where == "OtsF" ? 2 : -1;
        const int mode = modeOf(d, static_cast<int>(BlendMode::Normal));
        const double opacity = percentOf(d, "Opct", 100);
        const Descriptor* c = d.obj("Clr ");
        const auto rgb = c ? colorFromDesc(*c, nullptr) : std::nullopt;
        if (!only(d, {"Wdth", "Lctn", "Opct", "Md  ", "Clr ", "PrsT"}) || !width || !width->isNumber() || (width->type == Value::Type::Unit && width->text != "#Pxl")) return {};
        if (!(width->number >= 1 && width->number <= 250) || location < 0 || mode < 0 || opacity < 1 || (d.get("Clr ") && !rgb)) return {};
        return playable({.kind = Op::Kind::Stroke, .v = {std::round(width->number), double(location), opacity, double(mode), double(d.flag("PrsT", false))}, .text = rgb ? rgbText(*rgb) : std::string()});
    }
    if (code == "Fade") {
        const int mode = modeOf(d, static_cast<int>(BlendMode::Normal));
        const Value* v = d.get("Opct");
        if (!only(d, {"Opct", "Md  "}) || mode < 0 || mode == static_cast<int>(BlendMode::PassThrough) || (v && (!v->isNumber() || !std::isfinite(v->number)))) return {};
        // Moins de 100 au-delà d'un bout : l'opacité repart de l'autre (150 joue 50, −5 joue 95) ; plus loin, bornée (PhotoCraft #13816)
        double opacity = v ? std::round(v->number) : 100;
        if (opacity > 100 && opacity < 200) opacity -= 100;
        else if (opacity < 0 && opacity > -100) opacity += 100;
        return playable({.kind = Op::Kind::Fade, .v = {std::clamp(opacity, 0.0, 100.0) + 0.0, double(mode)}});
    }
    if (code == "Grow") {
        const double tolerance = num(d, "Tlrn", -1);
        return only(d, {"null", "Tlrn", "AntA"}) && (!d.get("null") || isSelection(refOf(d, "null"))) && tolerance >= 0 && tolerance <= 255 ? playable({.kind = Op::Kind::Grow, .v = {tolerance}}) : Mapped{};
    }
    if (code == "MrgV") {
        if (!only(d, {"Dplc"}) || !d.get("Dplc")) return {};
        return d.flag("Dplc", false) ? playable({.kind = Op::Kind::StampVisible}) : Mapped{stepOf("layer.mergeVisible")};
    }
    if (code == "Mrg2") {
        if (!only(d, {"Dplc"})) return {};
        return d.flag("Dplc", false) ? playable({.kind = Op::Kind::StampDown}) : Mapped{stepOf("layer.mergeLayers")};
    }
    if (code == "Cls ") {
        const std::string saving = d.enumValue("Svng");
        if (!only(d, {"Svng", "DocI", "forceNotify"})) return {};
        if (saving.empty()) return d.get("Svng") ? Mapped{} : Mapped{stepOf("file.close")};
        return saving == "N   " || saving == "Ys  " ? playable({.kind = Op::Kind::Close, .v = {double(saving == "Ys  ")}}) : Mapped{};
    }
    if (code == "Cler") return isPropOf(refsOf(d, "null"), "HsSt", "Dcmn") && only(d, {"null"}) ? playable({.kind = Op::Kind::ClearHistory}) : Mapped{};
    if (code == "definePattern" && d.items.empty()) return {stepOf("edit.definePattern", {}, true)};
    if (code == "convertToProfile") {
        static constexpr std::pair<const char*, RenderingIntent> intents[] = {{"Clrm", RenderingIntent::RelativeColorimetric}, {"Grp ", RenderingIntent::Saturation},
            {"Img ", RenderingIntent::Perceptual}, {"AClr", RenderingIntent::AbsoluteColorimetric}, {"AbsC", RenderingIntent::AbsoluteColorimetric}};
        const char* profile = lookup(kProfiles, d.text("T   ").value_or(""));
        const std::string how = d.enumValue("Inte");
        const auto intent = std::ranges::find(intents, how, [](const auto& p) { return std::string_view(p.first); });
        if (!profile || (!how.empty() && intent == std::end(intents)) || (d.get("null") && !is(refOf(d, "null"), "Dcmn"))) return {};
        if (!only(d, {"null", "T   ", "Inte", "MpBl", "Dthr", "Fltt", "rasterizePlaced", "sdwM"}) || num(d, "sdwM", -1) != -1) return {};
        return playable({.kind = Op::Kind::ConvertProfile,
                         .v = {double(static_cast<int>(how.empty() ? RenderingIntent::RelativeColorimetric : intent->second)), double(d.flag("MpBl", true)), double(d.flag("Dthr", false)), double(d.flag("Fltt", false)), double(d.flag("rasterizePlaced", false))},
                         .text = profile});
    }
    if (code == "newGuideLayout") {
        const Descriptor* l = d.obj("guideLayout");
        const std::string where = d.enumValue("guideTarget");
        if (!l || !only(d, {"replace", "presetKind", "guideLayout", "guideTarget"}) || (!where.empty() && where != "guideTargetCanvas") || !finite(*l)) return {};
        if (!only(*l, {"colCount", "colGutter", "rowCount", "rowGutter", "GdCA", "GdCR", "GdCG", "GdCB"})) return {};
        const double columns = num(*l, "colCount", 0), rows = num(*l, "rowCount", 0);
        if (!(columns >= 0 && columns <= 100) || !(rows >= 0 && rows <= 100) || columns + rows == 0) return {};
        Op o{.kind = Op::Kind::GuideLayout, .v = {columns, 0, rows, 0, double(d.flag("replace", false)), -1}};
        for (const auto& [key, at] : {std::pair{"colGutter", 1}, std::pair{"rowGutter", 3}}) {
            if (!l->get(key)) continue;
            const auto gutter = lengthOf(l->get(key));
            if (!gutter || gutter->value < 0 || (o.v[5] >= 0 && o.v[5] != gutter->unit)) return {};
            o.v[static_cast<size_t>(at)] = gutter->value;
            o.v[5] = gutter->unit;
        }
        o.v[5] = std::max(o.v[5], 0.0);
        return playable(o);
    }
    if (code == "Lvls" && (d.flag("Auto", false) || d.flag("AuCo", false))) return {stepOf(d.flag("Auto", false) ? "image.autoTone" : "image.autoContrast")};
    if (code == "Lvls")
        if (const auto automatic = autoLevelsEntry(d, false)) return automatic->command ? Mapped{stepOf(automatic->command)} : Mapped{};
    // « GrMp » : la courbe de transfert de dégradé appliquée tout de suite (PhotoCraft #10603)
    if (const std::string cls = code == "GrMp" ? "GdMp" : code; const char* command = adjustmentCommand(cls)) {
        // Sans réglage : Photoshop ouvre la boîte
        if (d.items.empty()) {
            ActionStep s = stepOf(std::string("image.adjustments.") + command, {}, true);
            s.dialog = true;
            return {std::move(s)};
        }
        const auto a = adjustmentFrom(cls, d);
        return a ? Mapped{stepOf(std::string("image.adjustments.") + command, {smartAdjustmentValue(*a)}, true)} : Mapped{};
    }
    for (const Modify& m : kModify) {
        if (code != m.code) continue;
        const auto v = d.number(m.key);
        if (!v || !std::isfinite(*v) || !only(d, {m.key, "selectionModifyEffectAtCanvasBounds"})) return {};
        std::vector<std::string> values{"s:" + numberText(*v)};
        // Le choix des limites de la zone de travail, quand le fichier le dit (PhotoCraft #26973, #26985, puis Contour progressif et Lisser)
        if (d.get("selectionModifyEffectAtCanvasBounds")) values.push_back(d.flag("selectionModifyEffectAtCanvasBounds", false) ? "b:1" : "b:0");
        return {stepOf(m.command, std::move(values), true)};
    }
    if (code == "past") {
        if (!only(d, {"inPlace", "AntA", "As  "})) return {};
        if (const Value* anti = d.get("AntA"); anti && (anti->type != Value::Type::Enum || anti->id != "Anno")) return {};
        if (const Value* as = d.get("As  "); as && (as->type != Value::Type::Class || as->id != "Pxel")) {
            const char* form = as->type == Value::Type::Class ? lookup(kPasteForms, as->id) : nullptr;
            if (!form || d.flag("inPlace", false)) return {};
            return playable({.kind = Op::Kind::PasteAs, .v = {double(form[0] - '0')}});
        }
        return {stepOf(d.flag("inPlace", false) ? "edit.pasteSpecial.pasteInPlace" : "edit.paste")};
    }
    if (code == "Dlt ") {
        if (d.items.empty()) return {stepOf("edit.clear")};
        const auto r = refOf(d, "null");
        // Un groupe : deleteContained dit s'il part avec son contenu ; sans la clé, tout part (fichiers d'avant)
        if (is(r, "Lyr ") && only(d, {"null", "deleteContained"})) {
            const Value* contained = d.get("deleteContained");
            if (!contained) return {stepOf("layer.delete")};
            if (contained->type != Value::Type::Boolean) return {};
            return {stepOf("layer.delete", {d.flag("deleteContained", true) ? kGroupAndContents : kGroupOnly})};
        }
        if (is(r, "Path") && only(d, {"null"})) return playable({.kind = Op::Kind::DeletePath});
        if (is(r, "HstS") && only(d, {"null"})) return playable({.kind = Op::Kind::DeleteState});
        if (r && r->kind == "name" && r->classId == "SnpS" && only(d, {"null"})) return playable({.kind = Op::Kind::DeleteSnapshot, .text = r->value});
        if (r && r->kind == "name" && only(d, {"null"}) && (r->classId == "Chnl" || r->classId == "Lyr "))
            return playable({.kind = r->classId == "Chnl" ? Op::Kind::DeleteChannel : Op::Kind::DeleteLayer, .text = r->value});
        if (is(r, "Chnl") && only(d, {"null"})) return playable({.kind = Op::Kind::DeleteChannel}); // la couche, ou le masque, ciblé
        if ((is(r, "Chnl", "Msk ") || is(r, "Chnl")) && only(d, {"null", "Aply"})) return {stepOf(d.flag("Aply", false) ? "layer.layerMask.apply" : "layer.layerMask.delete")};
        return {{}, r && r->classId == "animationClass"};
    }
    if (code == "Dplc") {
        const auto r = refOf(d, "null");
        const std::string name = d.text("Nm  ").value_or("");
        if (isSelection(r)) return only(d, {"null", "Nm  "}) ? playable({.kind = Op::Kind::SaveSelection, .text = name}) : Mapped{};
        if (is(r, "Chnl")) return only(d, {"null", "Nm  "}) ? playable({.kind = Op::Kind::DuplicateChannel, .text = name}) : Mapped{};
        if (is(r, "Path")) return only(d, {"null", "Nm  "}) ? playable({.kind = Op::Kind::DuplicatePath, .text = name}) : Mapped{};
        if (is(r, "Dcmn") || is(r, "Dcmn", "Frst")) {
            if (!only(d, {"null", "Nm  ", "Mrgd", "DocI"})) return {};
            return {stepOf("image.duplicate", {name.empty() ? "-" : "l:" + name, d.flag("Mrgd", false) ? "b:1" : "b:0"}, true)};
        }
        if (isProp(r, "Lyr ", "Bckg") && only(d, {"null", "Nm  ", "Vrsn", "Idnt"})) // l'arrière-plan, quel que soit le calque actif
            return playable(std::vector<Op>{{.kind = Op::Kind::SelectLayer, .v = {Op::Background}}, {.kind = Op::Kind::DuplicateLayer, .text = name}});
        if (!is(r, "Lyr ") || !only(d, {"null", "Nm  ", "Vrsn", "Idnt"})) return {};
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
    if (code == "Dslc" && is(refOf(d, "null"), "Path") && only(d, {"null"})) return playable({.kind = Op::Kind::SelectPath, .v = {1}});
    if (code == "slct") {
        const auto r = refOf(d, "null");
        if (!r) return {};
        if (only(d, {"null"}) && r->kind == "name" && r->classId == "Path") return playable({.kind = Op::Kind::SelectPath, .text = r->value});
        if (only(d, {"null"}) && isProp(r, "Path", "WrPt")) return playable({.kind = Op::Kind::SelectPath});
        if (only(d, {"null"}) && r->kind == "name" && r->classId == "SnpS") return playable({.kind = Op::Kind::SelectSnapshot, .text = r->value});
        if (is(r, "Chnl", "Msk ") && only(d, {"null", "MkVs"})) return playable({.kind = Op::Kind::TargetMask, .v = {1}});
        if (r->kind == "Enmr" && r->classId == "HstS" && (r->value == "Prvs" || r->value == "Nxt ")) return {stepOf(r->value == "Prvs" ? "edit.undo" : "edit.redo")};
        if (r->classId == "Chnl" && only(d, {"null", "MkVs"})) {
            static constexpr std::tuple<const char*, int, ColorMode> colors[] = {
                {"RGB ", -1, ColorMode::Rgb}, {"Rd  ", 0, ColorMode::Rgb}, {"Grn ", 1, ColorMode::Rgb}, {"Bl  ", 2, ColorMode::Rgb}, {"CMYK", -1, ColorMode::Cmyk},
                {"Cyn ", 0, ColorMode::Cmyk}, {"Mgnt", 1, ColorMode::Cmyk}, {"Yllw", 2, ColorMode::Cmyk}, {"Blck", 3, ColorMode::Cmyk}, {"Lab ", -1, ColorMode::Lab},
                {"Lght", 0, ColorMode::Lab}, {"A   ", 1, ColorMode::Lab}, {"B   ", 2, ColorMode::Lab},
            };
            if (r->kind == "name") return playable({.kind = Op::Kind::SelectChannel, .text = r->value});
            for (const auto& [id, index, mode] : colors)
                if (r->kind == "Enmr" && r->value == id) return playable({.kind = Op::Kind::SelectChannel, .v = {double(index), double(static_cast<int>(mode))}});
        }
        if (r->kind == "Enmr" && r->classId == "Mn  " && r->type == "MnIt" && only(d, {"null"})) {
            static constexpr std::pair<const char*, const char*> views[] = {{"FtOn", "view.fitOnScreen"}, {"ActP", "view.actualPixels"}, {"ZmIn", "view.zoomIn"}, {"ZmOt", "view.zoomOut"},
                // Fenêtre : les panneaux, montrés ou masqués
                {"Tglc", "window.panel.color"}, {"Tgly", "window.panel.layers"}, {"TglI", "window.panel.info"}, {"TglA", "window.panel.actions"}, {"TglN", "window.panel.navigator"}};
            const char* command = lookup(views, r->value);
            return command ? playable({.kind = Op::Kind::ScreenView, .text = command}) : Mapped{};
        }
        const std::string more = d.enumValue("selectionModifier");
        if (only(d, {"null", "MkVs", "GrwS", "selectionModifier"}) && !d.flag("MkVs", false) && r->classId == "Lyr " && (more.empty() || more == "addToSelection" || more == "addToSelectionContinuous" || more == "removeFromSelection")) {
            const double grow = more == "removeFromSelection" ? 3 : more == "addToSelectionContinuous" ? 2 : !more.empty() || d.flag("GrwS", false) ? 1 : 0;
            if (r->kind == "name") return playable({.kind = Op::Kind::SelectLayer, .v = {Op::Named, grow}, .text = r->value});
            const int pick = r->kind != "Enmr" ? 0 : r->value == "Frnt" ? Op::Front : r->value == "Back" ? Op::Back : r->value == "Frwr" ? Op::Above : r->value == "Bckw" ? Op::Below : 0;
            if (pick) return playable({.kind = Op::Kind::SelectLayer, .v = {double(pick), grow}});
        }
        // Le choix d'un outil ne change pas le document
        return {{}, (r->kind == "Clss" && r->classId.ends_with("Tool")) || (r->kind == "Clss" && r->classId.ends_with("Tl")) || is(r, "Chnl")};
    }
    if (code == "move") {
        const auto to = refOf(d, "T   ");
        const auto from = refOf(d, "null");
        if (const Descriptor* by = d.obj("T   "); by && (is(from, "Lyr ") || isSelection(from)) && only(d, {"null", "T   "})) { // déplacement
            int unit = 0;
            const auto v = lengths(*by, {"Hrzn", "Vrtc"}, unit);
            if (!v || unit == Op::Percent || !only(*by, {"Hrzn", "Vrtc"})) return {};
            const bool px = unit == Op::Pixels;
            return playable({.kind = Op::Kind::Transform, .v = {100, 100, 0, px ? std::round((*v)[0]) : (*v)[0], px ? std::round((*v)[1]) : (*v)[1], double((is(from, "Lyr ") ? 0 : Op::Outline) | (px ? 0 : Op::InPoints))}});
        }
        if (is(from, "Lyr ") && to && to->kind == "indx" && to->classId == "Lyr " && only(d, {"null", "T   ", "Adjs", "Vrsn"}) && !d.flag("Adjs", false))
            return playable({.kind = Op::Kind::MoveTo, .v = {double(to->number)}});
        if (!is(from, "Lyr ") || !only(d, {"null", "T   ", "Adjs", "Vrsn"}) || !to || to->kind != "Enmr" || to->classId != "Lyr ") return {};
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
    // Alignement automatique des calques : sans clé, les réglages du départ ; un calque nommé ne se rejoue pas (PhotoCraft #14201)
    if (code == "Algn" && d.enumValue("Usng") == "ADSContent") {
        if (!only(d, {"null", "Usng", "apply", "vignette", "radialDistort"}) || (d.get("null") && !is(refOf(d, "null"), "Lyr "))) return {};
        size_t at = 0;
        if (d.get("apply")) at = static_cast<size_t>(std::ranges::find(kAutoAlign, d.enumValue("apply")) - std::begin(kAutoAlign));
        if (at >= std::size(kAutoAlign)) return {};
        for (const char* key : {"vignette", "radialDistort"})
            if (const Value* v = d.get(key); v && v->type != Value::Type::Boolean) return {};
        std::vector<std::string> values(8, "b:0");
        values[at] = "b:1";
        if (d.flag("vignette", false)) values[6] = "b:1";
        if (d.flag("radialDistort", false)) values[7] = "b:1";
        return {stepOf("edit.autoAlignLayers", std::move(values))};
    }
    if (code == "Algn" || code == "Dstr") {
        const char* edge = lookup(kEdges, d.enumValue("Usng"));
        if (!edge || !is(refOf(d, "null"), "Lyr ") || !only(d, {"null", "Usng", "alignToCanvas"})) return {};
        if (d.flag("alignToCanvas", false)) // vers le canevas, même depuis un plan de travail (PhotoCraft #10358)
            return code == "Algn" ? playable({.kind = Op::Kind::AlignCanvas, .v = {double(std::ranges::find(kAlignEdges, std::string_view(edge)) - std::begin(kAlignEdges))}}) : Mapped{};
        return {stepOf(std::string(code == "Algn" ? "layer.align." : "layer.distribute.") + edge)};
    }
    if (code == "CnvM") {
        if (!only(d, {"T   ", "Dpth", "Fltt", "Mrge", "Rstr"}) || d.flag("Mrge", false) || d.flag("Rstr", false)) return {};
        const bool flatten = d.flag("Fltt", false);
        if (flatten && d.get("Dpth")) return {};
        if (d.get("Dpth")) {
            const double depth = num(d, "Dpth", 0);
            if (depth != 8 && depth != 16 && depth != 32) return {};
            return {stepOf("image.mode.bits" + std::to_string(static_cast<int>(depth)))};
        }
        const Value* to = d.get("T   ");
        if (const Descriptor* table = d.obj("T   "); table && table->classId == "IndC") // Couleurs indexées, palette Exacte : pas d'autre réglage
            return only(d, {"T   "}) && only(*table, {"Plt "}) && table->enumValue("Plt ") == "Exct" ? playable({.kind = Op::Kind::IndexedExact}) : Mapped{};
        const char* mode = to && (to->type == Value::Type::Enum || to->type == Value::Type::Class) ? lookup(kModes, to->id) : nullptr;
        // Seuls les gris, le CMJN et le Lab aplatissent d'abord (PhotoCraft #28453)
        if (flatten && (!mode || (mode != std::string_view("grayscale") && mode != std::string_view("cmyk") && mode != std::string_view("lab")))) return {};
        return mode ? Mapped{stepOf(std::string("image.mode.") + mode, flatten ? std::vector<std::string>{kModeFlatten} : std::vector<std::string>())} : Mapped{};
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
    if (code == "Fl  " && d.get("From")) { // Pot de peinture
        int unit = 0;
        const Descriptor* from = d.obj("From");
        const auto at = from && only(*from, {"Hrzn", "Vrtc"}) ? lengths(*from, {"Hrzn", "Vrtc"}, unit) : std::nullopt;
        const std::string what = d.enumValue("Usng");
        const int mode = modeOf(d, static_cast<int>(BlendMode::Normal));
        const double opacity = percentOf(d, "Opct", 100), tolerance = num(d, "Tlrn", 32);
        const Descriptor* pattern = d.obj("Ptrn");
        if (!at || !only(d, {"From", "Tlrn", "AntA", "Usng", "Opct", "Md  ", "Cntg", "Mrgd", "Ptrn"}) || (what != "FrgC" && what != "Ptrn") || mode < 0 || !(opacity >= 1) || !(tolerance >= 0 && tolerance <= 255)) return {};
        const int flags = (d.flag("AntA", false) ? Op::Smooth : 0) | (d.flag("Cntg", true) ? 0 : Op::Scattered) | (d.flag("Mrgd", false) ? Op::Merged : 0) | (what == "Ptrn" ? Op::WithPattern : 0);
        return playable({.kind = Op::Kind::Bucket, .v = {(*at)[0], (*at)[1], double(unit), tolerance, double(flags), opacity}, .text = joined(std::to_string(mode), pattern ? pattern->text("Nm  ").value_or("") : std::string())});
    }
    if (code == "Fl  " && is(refOf(d, "null"), "Path")) { // Fond du tracé
        const std::string what = d.enumValue("Usng");
        const char content = what == "FrgC" ? 'f' : what == "BckC" ? 'b' : what == "Wht " ? 'w' : what == "Blck" ? 'k' : what == "Gry " ? 'g' : what == "Clr " ? 'c' : what == "Ptrn" ? 'p' : 0;
        const int mode = modeOf(d, static_cast<int>(BlendMode::Normal));
        const double opacity = percentOf(d, "Opct", 100), feather = num(d, "Fthr", 0);
        const Descriptor *c = d.obj("Clr "), *pattern = d.obj("Ptrn");
        const auto rgb = c ? colorFromDesc(*c, nullptr) : std::nullopt;
        if (!content || mode < 0 || !(opacity >= 1) || !(feather >= 0 && feather <= 1000) || (content == 'c' && !rgb) || !only(d, {"null", "Usng", "Opct", "Md  ", "PrsT", "Fthr", "AntA", "Clr ", "Ptrn"})) return {};
        return playable({.kind = Op::Kind::FillPath, .v = {double(content), opacity, double(mode), double(d.flag("PrsT", false)), feather, double(d.flag("AntA", true))},
                         .text = content == 'c' ? rgbText(*rgb) : pattern ? pattern->text("Nm  ").value_or("") : std::string()});
    }
    if (code == "Fl  ") {
        const std::string what = d.enumValue("Usng");
        const char content = what == "FrgC" ? 'f' : what == "BckC" ? 'b' : what == "Wht " ? 'w' : what == "Blck" ? 'k' : what == "Gry " ? 'g' : what == "Clr " ? 'c' : what == "Ptrn" ? 'p' : what == "contentAware" ? 'a' : 0;
        const int mode = modeOf(d, static_cast<int>(BlendMode::Normal));
        const double opacity = num(d, "Opct", 100);
        if (!content || mode < 0 || !(opacity >= 1 && opacity <= 100)) return {};
        if (content == 'a') {
            if (!only(d, {"Usng", "Opct", "Md  ", "PrsT", kFillSources[0], kFillSources[1], kFillSources[2], kFillSources[3]})) return {};
            int bits = 0;
            for (int k = 0; k < 4; ++k) bits |= d.flag(kFillSources[k], k == 0) << k;
            return {stepOf("edit.fill", {value(Op{.kind = Op::Kind::Fill, .v = {'a', opacity, double(mode), double(d.flag("PrsT", false)), double(bits)}})}, true)};
        }
        if (!only(d, {"Usng", "Opct", "Md  ", "PrsT", content == 'c' ? "Clr " : content == 'p' ? "Ptrn" : "Usng"})) return {};
        std::string text;
        if (content == 'c') {
            const Descriptor* c = d.obj("Clr ");
            const auto rgb = c ? colorFromDesc(*c, nullptr) : std::nullopt;
            if (!rgb) return {};
            text = rgbText(*rgb);
        }
        if (content == 'p' && d.get("Ptrn")) { // un motif de la bibliothèque, par son nom ; sans nom, le motif courant : le dernier défini
            const Descriptor* pattern = d.obj("Ptrn");
            text = pattern ? pattern->text("Nm  ").value_or("") : std::string();
            if (text.empty()) return {};
        }
        return {stepOf("edit.fill", {value(Op{.kind = Op::Kind::Fill, .v = {double(content), opacity, double(mode), double(d.flag("PrsT", false))}, .text = std::move(text)})}, true)};
    }
    if ((code == "Rset" || code == "Exch") && only(d, {"null"})) {
        const auto r = refOf(d, "null");
        if (r && r->kind == "prop" && r->classId == "Clr " && r->value == "Clrs")
            return playable({.kind = code == "Rset" ? Op::Kind::DefaultColors : Op::Kind::SwapColors});
    }
    if (code == "Shw " && d.get("TglO")) { // Alt + clic sur l'œil
        const auto* list = d.list("null");
        const Refs r = list && list->size() == 1 ? refsIn(&list->front()) : refsOf(d, "null");
        return only(d, {"null", "TglO"}) && d.flag("TglO", false) && r.size() == 1 && is(r[0], "Lyr ") ? playable({.kind = Op::Kind::ShowOnly}) : Mapped{};
    }
    if ((code == "Hd  " || code == "Shw ") && only(d, {"null"})) {
        const auto* list = d.list("null");
        {
            std::vector<Op> channels, layers;
            const std::vector<Value> each = list ? *list : d.get("null") ? std::vector<Value>{*d.get("null")} : std::vector<Value>{};
            for (const Value& v : each)
                if (const Refs r = refsIn(&v); r.size() == 1 && r[0].kind == "name" && r[0].classId == "Chnl")
                    channels.push_back({.kind = Op::Kind::ShowChannel, .v = {code == "Shw " ? 1.0 : 0.0}, .text = r[0].value});
                else if (r.size() == 1 && r[0].kind == "name" && r[0].classId == "Lyr ") layers.push_back({.kind = Op::Kind::ShowLayer, .v = {code == "Shw " ? 1.0 : 0.0}, .text = r[0].value});
            if (!channels.empty()) return channels.size() == each.size() ? playable(channels) : Mapped{};
            if (!layers.empty()) return layers.size() == each.size() ? playable(layers) : Mapped{};
        }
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
    if (code == "ImgS" && d.items.empty()) {
        ActionStep s = stepOf("image.imageSize", {}, true);
        s.dialog = true;
        return {std::move(s)};
    }
    if (code == "ImgS") {
        const auto s = imageSizeFrom(d);
        return s ? Mapped{stepOf("image.imageSize", {value(*s)}, true)} : Mapped{};
    }
    if (code == "CnvS") {
        const auto s = canvasSizeFrom(d);
        return s ? Mapped{stepOf("image.canvasSize", {value(*s)}, true)} : Mapped{};
    }
    if (code == "decoRenderFlame") return {flameStep(d)};
    // Un code de quatre lettres et un nom des mêmes lettres sont deux choses pour Photoshop : l'étape doit se réécrire telle quelle
    if (code == "denoise") {
        Writer w;
        if (it.descriptor) writeDescriptor(w, d);
        if (w.out.empty() || it.raw.size() < w.out.size() || !std::equal(w.out.begin(), w.out.end(), it.raw.end() - static_cast<std::ptrdiff_t>(w.out.size()))) return {};
    }
    if (auto f = filterCommand(code, d)) {
        const bool ask = f->dialog && f->values.empty(); // choisi dans le menu sans réglage : sa boîte s'ouvre
        ActionStep s = stepOf(std::move(f->command), std::move(f->values), f->dialog);
        s.dialog = ask;
        return {std::move(s)};
    }
    if (auto f = galleryCommand(it.code ? it.event : code, d)) {
        ActionStep s = stepOf(std::move(f->command), std::move(f->values), true);
        s.dialog = d.items.empty();
        return {std::move(s)};
    }
    return {};
}

// ---------- étape → évènement ----------

struct Event {
    std::string code, name, label;
    std::optional<Descriptor> descriptor;
};

// L'évènement ne dit que ce que styleChange relit ; l'appelant compare, et garde l'étape d'Imagine s'il manque quelque chose
std::optional<Event> styleEvent(const Op& o)
{
    using P = CharPatch;
    const auto t = textOptions(o);
    if (!t || t->list || t->antialias || t->chars.empty() == !t->paras.fields) return std::nullopt;
    const bool paragraph = t->paras.fields != 0;
    Descriptor to(paragraph ? "paragraphStyle" : "TxtS");
    const auto pt = [](double v) { return Value::unit("#Pnt", v); };
    if (paragraph) {
        const ParaStyle& p = t->paras.value;
        if (t->paras.fields & ParaPatch::Alignment) {
            const auto at = std::ranges::find_if(kAlign, [&](const AlignId& a) { return a.justify == p.justify && (a.justify != ParaStyle::Justify::None || a.align == p.align); });
            to.with("Algn", Value::enumeration("Alg ", at->id));
        }
        for (const auto& k : kParaPoints)
            if (t->paras.fields & k.field) to.with(k.key, pt(p.*k.at));
        if (t->paras.fields & ParaPatch::AutoLeading) to.with("autoLeadingPercentage", Value::dbl(double{p.autoLeading} / 100));
        if (t->paras.fields & ParaPatch::Hyphenate) to.with("hyphenate", Value::boolean(p.hyphenate));
    } else {
        const CharStyle& c = t->chars.value;
        const uint32_t f = t->chars.fields;
        const uint8_t styles = t->chars.styles;
        if (f & P::Family) to.with("FntN", Value::str(c.family));
        if (f & P::FontStyle) to.with("FntS", Value::str(c.style));
        if (f & P::Size) to.with("Sz  ", pt(c.size));
        if (f & P::HScale) to.with("HrzS", Value::dbl(c.hscale));
        if (f & P::VScale) to.with("VrtS", Value::dbl(c.vscale));
        if (f & P::Leading) {
            to.with("autoLeading", Value::boolean(c.leading <= 0));
            if (c.leading > 0) to.with("Ldng", pt(c.leading));
        }
        if (f & P::Tracking) to.with("Trck", Value::integer(c.tracking));
        if (f & P::Tsume) to.with("mojiZume", Value::unit("#Prc", double{c.tsume} * 100));
        if (f & P::Kern) to.with("AtKr", Value::enumeration("AtKr", c.kerning == CharStyle::Kerning::Optical ? "opticalKern" : "metricsKern"));
        if (f & P::Shift) to.with("Bsln", pt(c.baselineShift));
        if (f & P::Color) to.with("Clr ", Value::obj(colorToDesc(c.color)));
        if (styles & CharStyle::FauxBold) to.with("syntheticBold", Value::boolean(c.has(CharStyle::FauxBold)));
        if (styles & CharStyle::FauxItalic) to.with("syntheticItalic", Value::boolean(c.has(CharStyle::FauxItalic)));
        const auto choice = [&](const char* key, const auto& ids) {
            uint8_t all = 0;
            for (const auto& [id, bit] : ids) all |= bit;
            if ((styles & all) != all) return;
            for (const auto& [id, bit] : ids)
                if ((c.styles & all) == bit) to.with(key, Value::enumeration(key, id));
        };
        choice("fontCaps", kFontCaps);
        choice("baseline", kBaseline);
        if (styles & CharStyle::Underline) to.with("Undl", Value::enumeration("Undl", c.has(CharStyle::Underline) ? "underlineOnLeftInVertical" : "underlineOff"));
        if (styles & CharStyle::Strikethrough) to.with("strikethrough", Value::enumeration("strikethrough", c.has(CharStyle::Strikethrough) ? "xHeightStrikethroughOn" : "strikethroughOff"));
        if (t->chars.openType & CharStyle::Liga) to.with("ligature", Value::boolean(c.hasFeature(CharStyle::Liga)));
        if (t->chars.openType & CharStyle::Calt) to.with("contextualLigatures", Value::boolean(c.hasFeature(CharStyle::Calt)));
    }
    return Event{"setd", "set", "Set", std::move(Descriptor().with("null", reference({{"prop", "Prpr", "", paragraph ? "paragraphStyle" : "TxtS"}, {"Enmr", "TxLr", "Ordn", "Trgt"}})).with("T   ", Value::obj(std::move(to))))};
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

Rgb rgbFrom(const std::string& text)
{
    Rgb rgb{};
    const auto c = split(text, ';');
    for (size_t k = 0; k < rgb.size() && k < c.size(); ++k) std::from_chars(c[k].data(), c[k].data() + c[k].size(), rgb[k]);
    return rgb;
}
std::vector<double> numbersFrom(const std::string& text)
{
    std::vector<double> out;
    for (const std::string& part : split(text, ';')) {
        double v = 0;
        if (std::from_chars(part.data(), part.data() + part.size(), v).ec != std::errc()) return {};
        out.push_back(v);
    }
    return out;
}

Value length(double v, double unit) { return Value::unit(static_cast<int>(unit) == Op::Percent ? "#Prc" : static_cast<int>(unit) == Op::Points ? "#Rlt" : "#Pxl", v); }
Value point(const char* cls, double x, double y, double unit) { return Value::obj(std::move(Descriptor(cls).with("Hrzn", length(x, unit)).with("Vrtc", length(y, unit)))); }
Value objectClass(const char* id)
{
    Value v;
    v.type = Value::Type::Class;
    v.id = id;
    return v;
}
constexpr const char* fillContent(double c)
{
    switch (static_cast<char>(c)) {
    case 'f': return "FrgC";
    case 'b': return "BckC";
    case 'w': return "Wht ";
    case 'k': return "Blck";
    case 'g': return "Gry ";
    case 'c': return "Clr ";
    case 'p': return "Ptrn";
    default: return nullptr;
    }
}

// Une sélection combinée : l'évènement, et la clé qui nomme la sélection quand il part d'une autre source
struct Combined {
    const char *shape, *shapeName, *source, *sourceName, *key;
};
Combined combinedEvent(int combine)
{
    switch (combine) {
    case Op::Add: return {"AddT", "addTo", "Add ", "add", "T   "};
    case Op::Subtract: return {"SbtF", "subtractFrom", "Sbtr", "subtract", "From"};
    case Op::Intersect: return {"IntW", "intersectWith", "Intr", "intersect", "With"};
    default: return {"setd", "set", "setd", "set", "null"};
    }
}

// Les propriétés d'un calque, dans un seul évènement
bool layerProperty(const Op& o)
{
    using K = Op::Kind;
    return o.kind == K::SetLayer || o.kind == K::LayerFill || o.kind == K::Style || o.kind == K::LayerColor || o.kind == K::Lock;
}
Descriptor styleDescriptor(const Op& o)
{
    Descriptor fx = unpacked(o.text).value_or(Descriptor("Lefx"));
    if (o.v[0] != 0) fx.with("gagl", Value::unit("#Ang", o.v[1]));
    if (o.v[2] != 0) fx.with("globalAltitude", Value::unit("#Ang", o.v[3]));
    return fx;
}
Event layerEvent(const std::vector<Op>& all)
{
    using K = Op::Kind;
    Descriptor to("Lyr ");
    for (const Op& o : all) {
        if (o.kind == K::SetLayer) {
            if (!o.text.empty()) to.with("Nm  ", Value::str(o.text));
            if (o.v[0] >= 0) to.with("Opct", Value::unit("#Prc", o.v[0]));
            if (o.v[1] >= 0) to.with("Md  ", blendValue(static_cast<BlendMode>(static_cast<int>(o.v[1]))));
        } else if (o.kind == K::LayerFill) to.with("fillOpacity", Value::unit("#Prc", o.v[0]));
        else if (o.kind == K::Style) to.with("Lefx", Value::obj(styleDescriptor(o)));
        else if (o.kind == K::LayerColor) to.with("Clr ", Value::enumeration("Clr ", kLabels[std::clamp(static_cast<int>(o.v[0]), 0, static_cast<int>(std::size(kLabels)) - 1)]));
        else {
            Descriptor locks("layerLocking");
            for (const auto& [key, bit] : {std::pair{"protectAll", LockAll}, std::pair{"protectTransparency", LockTransparency}, std::pair{"protectComposite", LockPixels}, std::pair{"protectPosition", LockPosition}})
                if (static_cast<int>(o.v[0]) & bit) locks.with(key, Value::boolean(static_cast<int>(o.v[1]) & bit));
            to.with("layerLocking", Value::obj(std::move(locks)));
        }
    }
    if (all.size() == 1 && all[0].kind == K::Style)
        return {"setd", "set", "Set Layer Styles of current layer", std::move(Descriptor().with("null", reference({{"prop", "Prpr", "", "Lefx"}, {"Enmr", "Lyr ", "Ordn", "Trgt"}})).with("T   ", to.items[0].second))};
    return {"setd", "set", "Set current layer", std::move(Descriptor().with("null", targetRef("Lyr ")).with("T   ", Value::obj(std::move(to))))};
}

std::optional<Descriptor> displaceTo(const std::vector<std::string>& values)
{
    if (values.empty() || !values.back().starts_with(kMapKey)) return std::nullopt;
    const auto map = json::parse(values.back().substr(kMapKey.size()));
    const json::Value* path = map ? map->find("path") : nullptr;
    const auto f = fieldsOf({values.begin(), values.end() - 1});
    if (!path || !path->isString() || !f || f->numbers.size() != 2) return std::nullopt;
    const int across = static_cast<int>(f->numbers[0]), down = static_cast<int>(f->numbers[1]);
    int form = 0;
    while (form < 4 && displaceValues(across, down, form & 1, form & 2, path->toString()) != values) ++form;
    if (form == 4) return std::nullopt;
    return std::move(Descriptor().with("HrzS", Value::integer(across)).with("VrtS", Value::integer(down)).with("DspM", Value::enumeration("DspM", form & 1 ? "Tile" : "StrF"))
                         .with("UndA", Value::enumeration("UndA", form & 2 ? "WrpA" : "RptE")).with("DspF", pathValue(path->toString())));
}

std::optional<Descriptor> boardTo(const Op& o)
{
    const bool edits = o.kind == Op::Kind::BoardBackground;
    if (edits && o.v[4] != 0) return std::nullopt; // Photoshop ne change que le plan actif
    const auto [preset, frame] = edits ? parted(o.text) : std::pair{o.text, std::string()};
    const auto edges = numbersFrom(frame);
    if (edits && edges.size() != 4) return std::nullopt;
    Descriptor board("artboard");
    if (edits) {
        Descriptor rect("classFloatRect");
        for (size_t k = 0; k < 4; ++k) rect.with(std::array{"Top ", "Left", "Btom", "Rght"}[k], Value::dbl(edges[k]));
        board.with("artboardRect", Value::obj(std::move(rect)));
    }
    Descriptor color("RGBC");
    for (size_t k = 0; k < 3; ++k) color.with(kRgb[k], Value::dbl(o.v[1 + k]));
    board.with("guideIDs", Value::listOf({})).with("artboardPresetName", Value::str(preset)).with("Clr ", Value::obj(std::move(color)))
        .with("artboardBackgroundType", Value::integer(static_cast<int>(o.v[0]) + 1));
    Descriptor d;
    d.with("null", targetRef("Lyr ")).with("artboard", Value::obj(std::move(board)));
    if (edits) d.with("changeSizes", Value::integer(8));
    d.with("changeBackground", Value::integer(1));
    return d;
}

Value actionReference(const std::string& target)
{
    const auto [name, set] = parted(target);
    const auto part = [](const char* cls, const std::string& s) {
        const auto rank = rankOf(s);
        return rank ? Ref{"indx", cls, "", "", static_cast<uint32_t>(*rank)} : Ref{"name", cls, "", s};
    };
    Refs to{part("Actn", name)};
    if (!set.empty()) to.push_back(part("ASet", set));
    return reference(to);
}

std::optional<Descriptor> webTo(const Op& o)
{
    const auto w = webExport(o);
    if (!w || w->path.empty()) return std::nullopt;
    const web::Settings& s = w->settings;
    const auto format = std::ranges::find(kWebFormats, s.format, [](const auto& f) { return f.second; });
    if (format == std::end(kWebFormats)) return std::nullopt; // WebP
    Descriptor u("SaveForWeb");
    u.with("Op  ", Value::enumeration("SWOp", "OpSa")).with("Fmt ", Value::enumeration("IRFm", format->first));
    if (w->folder) u.with("DIDr", Value::boolean(true));
    for (const auto& [key, field] : kWebFlags) u.with(key, Value::boolean(s.*field));
    u.with("Qlty", Value::integer(s.quality)).with("NCol", Value::integer(s.colors)).with("Mtt ", Value::boolean(s.matte.has_value()));
    for (size_t k = 0; s.matte && k < 3; ++k) u.with(kWebMatte[k], Value::integer((*s.matte)[k]));
    return std::move(Descriptor().with("Usng", Value::obj(std::move(u))).with("In  ", pathValue(w->path)));
}

// L'évènement d'un geste enregistré dans Imagine ; rien : Photoshop n'en a pas. L'appelant vérifie qu'il se relit tel quel.
std::optional<Event> opEvent(const std::vector<Op>& all)
{
    using K = Op::Kind;
    if (all.empty()) return std::nullopt;
    if (std::ranges::all_of(all, layerProperty)) return layerEvent(all);
    if (all.size() > 1) return std::nullopt;
    const Op& o = all[0];
    const auto on = [](const char* cls) { return std::move(Descriptor().with("null", targetRef(cls))); };
    const auto selection = [] { return propRef("Chnl", "fsel"); };
    const auto text = [&o] { return Value::str(o.text); };
    const auto prc = [](double v) { return Value::unit("#Prc", v); };
    const auto mode = [](double m) { return blendValue(static_cast<BlendMode>(static_cast<int>(m))); };
    switch (o.kind) {
    case K::SelectLayer: {
        const int pick = static_cast<int>(o.v[0]);
        Descriptor d;
        if (pick == Op::Named) d.with("null", nameRef("Lyr ", o.text));
        else if (pick == Op::Background) return std::nullopt;
        else d.with("null", enumRef("Lyr ", "Ordn", pick == Op::Front ? "Frnt" : pick == Op::Back ? "Back" : pick == Op::Above ? "Frwr" : "Bckw"));
        if (o.v[1] != 0) d.with("selectionModifier", Value::enumeration("selectionModifierType", o.v[1] == 1 ? "addToSelection" : o.v[1] == 2 ? "addToSelectionContinuous" : "removeFromSelection"));
        d.with("MkVs", Value::boolean(false));
        return Event{"slct", "select", "Select Layer", std::move(d)};
    }
    case K::AlignCanvas:
        return Event{"Algn", "align", "Align",
                     std::move(on("Lyr ").with("Usng", Value::enumeration("ADSt", lookupBack(kEdges, kAlignEdges[std::clamp(static_cast<int>(o.v[0]), 0, 5)]))).with("alignToCanvas", Value::boolean(true)))};
    case K::ShowLayer:
        return Event{o.v[0] != 0 ? "Shw " : "Hd  ", o.v[0] != 0 ? "show" : "hide", o.v[0] != 0 ? "Show" : "Hide",
                     std::move(Descriptor().with("null", Value::listOf({o.text.empty() ? targetRef("Lyr ") : nameRef("Lyr ", o.text)})))};
    case K::StylePreset:
        if (o.v[0] != 0) return std::nullopt; // ajouté aux effets : la clé de Photoshop n'est pas connue
        return Event{"ASty", "applyStyle", "Apply Style", std::move(Descriptor().with("null", nameRef("Styl", o.text)).with("T   ", targetRef("Lyr ")))};
    case K::SelectAndMask: {
        const auto s = selectAndMask(o);
        // Aucun des deux évènements de Photoshop ne garde la cible explicite ni les gestes de l'espace de travail.
        if (!s || s->targetMask || !s->strokes.empty() || !s->edits.empty()) return std::nullopt;
        // L'ancien évènement n'a pas Échantillonner tous les calques
        const auto& keys = kRefineKeys[s->allLayers];
        const auto px = [](double v) { return Value::unit("#Pxl", v); };
        Descriptor d;
        d.with(keys[0], px(s->params.radius)).with(keys[6], Value::boolean(s->params.smartRadius));
        d.with(keys[1], Value::integer(static_cast<int32_t>(std::lround(s->params.smooth)))).with(keys[2], px(s->params.feather));
        d.with(keys[3], prc(s->params.contrast)).with(keys[4], prc(s->params.shiftEdge));
        d.with(keys[7], Value::boolean(s->decontaminate)).with(keys[5], prc(s->amount));
        if (s->output >= 0) d.with("refineEdgeOutput", Value::enumeration("refineEdgeOutput", kRefineOutputs[s->output].first));
        if (s->allLayers) d.with("sampleAllLayers", Value::boolean(true));
        return Event{"", s->allLayers ? "smartBrushWorkspace" : "refineSelectionEdge", "Select and Mask", std::move(d)};
    }
    case K::DeleteLayer: return Event{"Dlt ", "delete", "Delete", std::move(Descriptor().with("null", nameRef("Lyr ", o.text)))};
    case K::MoveTo: return Event{"move", "move", "Move", std::move(on("Lyr ").with("T   ", reference({{"indx", "Lyr ", "", "", static_cast<uint32_t>(std::max(o.v[0], 0.0))}})).with("Adjs", Value::boolean(false)).with("Vrsn", Value::integer(5)))};
    case K::SetAdjustment: {
        const auto a = storedSmartAdjustment({o.text});
        const auto at = a ? std::ranges::find(kAdjustments, a->kind, [](const auto& p) { return p.first; }) : std::end(kAdjustments);
        auto d = at == std::end(kAdjustments) ? std::nullopt : adjustmentTo(*a);
        if (!d) return std::nullopt;
        d->classId = at->second;
        return Event{"setd", "set", "Set", std::move(on("AdjL").with("T   ", Value::obj(std::move(*d))))};
    }
    case K::EditFill: {
        if (o.v[0] == 0) {
            auto to = unpacked(o.text);
            return to ? std::optional(Event{"setd", "set", "Set", std::move(on("contentLayer").with("T   ", Value::obj(std::move(*to))))}) : std::nullopt;
        }
        if (o.v[4] != Op::kKept || o.v[5] != Op::kKept) return std::nullopt; // une phase reste à Imagine (PhotoCraft)
        Descriptor to("patternLayer");
        if (!o.text.empty()) to.with("Ptrn", Value::obj(std::move(Descriptor("Ptrn").with("Nm  ", text()))));
        if (o.v[1] != Op::kKept) to.with("Scl ", prc(o.v[1]));
        if (o.v[2] != Op::kKept) to.with("Angl", Value::unit("#Ang", o.v[2]));
        if (o.v[3] != Op::kKept) to.with("Algn", Value::boolean(o.v[3] != 0));
        return Event{"setd", "set", "Set", std::move(on("contentLayer").with("T   ", Value::obj(std::move(to))))};
    }
    case K::Color:
        return Event{"setd", "set", "Set", std::move(Descriptor().with("null", propRef("Clr ", o.v[0] != 0 ? "BckC" : "FrgC")).with("T   ", Value::obj(colorToDesc({static_cast<float>(o.v[1]), static_cast<float>(o.v[2]), static_cast<float>(o.v[3])}))))};
    case K::DefaultColors: return Event{"Rset", "reset", "Reset", std::move(Descriptor().with("null", propRef("Clr ", "Clrs")))};
    case K::SwapColors: return Event{"Exch", "exchange", "Exchange", std::move(Descriptor().with("null", propRef("Clr ", "Clrs")))};
    case K::Select:
    case K::Polygon:
    case K::Wand: {
        const int flags = static_cast<int>(o.v[5]), combine = o.kind == K::Select ? static_cast<int>(o.v[0]) / 10 : o.kind == K::Polygon ? static_cast<int>(o.v[0]) : flags & 3;
        const Combined e = combinedEvent(combine);
        Descriptor d;
        d.with("null", selection());
        double feather = 0;
        bool antialias = true;
        if (o.kind == K::Select) {
            const int shape = static_cast<int>(o.v[0]) % 10;
            d.with("T   ", Value::obj(std::move(Descriptor(shape ? "Elps" : "Rctn").with("Top ", length(o.v[1], o.v[5])).with("Left", length(o.v[2], o.v[5])).with("Btom", length(o.v[3], o.v[5])).with("Rght", length(o.v[4], o.v[5])))));
            if (shape) d.with("AntA", Value::boolean(shape == 1));
            if (const auto f = numbersFrom(o.text); !o.text.empty() && !f.empty()) feather = f[0];
        } else if (o.kind == K::Polygon) {
            const auto xy = numbersFrom(o.text);
            if (xy.size() < 6) return std::nullopt;
            std::vector<Value> points;
            for (size_t k = 0; k + 1 < xy.size(); k += 2) points.push_back(point("Pnt ", xy[k], xy[k + 1], o.v[1]));
            d.with("T   ", Value::obj(std::move(Descriptor("Plgn").with("Pts ", Value::listOf(std::move(points))))));
            antialias = o.v[2] != 0;
            feather = o.v[3];
        } else {
            d.with("T   ", point("Pnt ", o.v[0], o.v[1], o.v[2])).with("Tlrn", Value::integer(static_cast<int>(o.v[3])));
            if (flags & Op::AllLayers) d.with("Mrgd", Value::boolean(true));
            antialias = o.v[4] != 0;
            if (flags) d.with("Cntg", Value::boolean(!(flags & Op::AnyPlace)));
        }
        if (o.kind != K::Select) d.with("AntA", Value::boolean(antialias));
        if (feather > 0) d.with("Fthr", Value::unit("#Pxl", feather));
        return Event{e.shape, e.shapeName, combine ? "Selection" : "Set Selection", std::move(d)};
    }
    case K::Snapshot: {
        Descriptor d;
        d.with("null", classRef("SnpS")).with("From", enumRef("HstS", "Ordn", "CrnH"));
        if (!o.text.empty()) d.with("Nm  ", text());
        d.with("Usng", Value::enumeration("HstS", o.v[0] == 1 ? "MrgL" : o.v[0] == 2 ? "CrnL" : "FllD"));
        return Event{"Mk  ", "make", "Make", std::move(d)};
    }
    case K::SelectSnapshot: return Event{"slct", "select", "Select", std::move(Descriptor().with("null", nameRef("SnpS", o.text)))};
    case K::DeleteSnapshot: return Event{"Dlt ", "delete", "Delete", std::move(Descriptor().with("null", nameRef("SnpS", o.text)))};
    case K::DeleteState: return Event{"Dlt ", "delete", "Delete", on("HstS")};
    case K::ClearHistory: return Event{"Cler", "clearEvent", "Clear History", std::move(Descriptor().with("null", reference({{"prop", "Prpr", "", "HsSt"}, {"Enmr", "Dcmn", "Ordn", "Trgt"}})))};
    case K::LoadChannel: {
        if (static_cast<int>(o.v[1]) == Op::VectorMask) return std::nullopt; // pas d'évènement connu
        const int combine = static_cast<int>(o.v[0]);
        const Combined e = combinedEvent(combine);
        const char* what = nullptr;
        switch (static_cast<int>(o.v[1])) {
        case Op::Transparency: what = "Trsp"; break;
        case Op::LayerMask: what = "Msk "; break;
        case Op::Target: what = "Trgt"; break;
        case Op::Composite: what = "RGB "; break;
        default: break;
        }
        Refs from{what ? Ref{"Enmr", "Chnl", std::string_view(what) == "Trgt" ? "Ordn" : "Chnl", what} : Ref{"name", "Chnl", "", o.text}};
        if (what && !o.text.empty()) from.push_back({"name", "Lyr ", "", o.text});
        Descriptor d;
        if (combine == Op::Replace) d.with("null", selection()).with("T   ", reference(from));
        else d.with("null", reference(from)).with(e.key, selection());
        return Event{e.source, e.sourceName, "Set Selection", std::move(d)};
    }
    case K::SaveSelection: {
        Descriptor d;
        d.with("null", selection());
        if (!o.text.empty()) d.with("Nm  ", text());
        return Event{"Dplc", "duplicate", "Duplicate", std::move(d)};
    }
    case K::DuplicateChannel: {
        Descriptor d = on("Chnl");
        if (!o.text.empty()) d.with("Nm  ", text());
        return Event{"Dplc", "duplicate", "Duplicate", std::move(d)};
    }
    case K::DeleteChannel: return Event{"Dlt ", "delete", "Delete", o.text.empty() ? on("Chnl") : std::move(Descriptor().with("null", nameRef("Chnl", o.text)))};
    case K::SplitChannels: return Event{"SplC", "splitChannels", "Split Channels", Descriptor()};
    case K::MergeSpot: return o.text.empty() ? std::optional(Event{"MSpt", "mergeSpotChannel", "Merge Spot Channel", Descriptor()}) : std::nullopt;
    case K::LinkState: return o.v[0] != 0 ? Event{"", "linkSelectedLayers", "Link Layers", on("Lyr ")} : Event{"", "unlinkSelectedLayers", "Unlink Layers", on("Lyr ")};
    case K::AlteredVideo: return o.v[0] != 0 ? Event{"", "showAlteredVideo", "Show Altered Video", Descriptor()} : Event{"", "hideAlteredVideo", "Hide Altered Video", Descriptor()};
    case K::VideoFile:
        return o.v[0] != 0 ? Event{"", "replaceFootage", "Replace Footage", std::move(Descriptor().with("null", pathValue(o.text)))}
                           : Event{"", "addVideoLayer", "New Video Layer from File", std::move(Descriptor().with("null", pathValue(o.text)))};
    case K::ApplyComp: {
        if (o.v[0] == 0 && o.text.empty()) return std::nullopt;
        const Ref by = o.v[0] == 3   ? Ref{"Enmr", "compsClass", "Ordn", o.text + std::string(4 - std::min<size_t>(4, o.text.size()), ' ')}
                       : o.v[0] == 0 ? Ref{"name", "compsClass", "", o.text}
                                     : Ref{o.v[0] == 1 ? "indx" : "Idnt", "compsClass", "", "", static_cast<uint32_t>(o.v[1])};
        return Event{"", "applyComp", "Apply Layer Comp", std::move(Descriptor().with("null", reference({by})))};
    }
    case K::AssignProfile: {
        const char* name = lookupBack(kProfiles, o.text);
        return name ? std::optional(Event{"", "assignProfile", "Assign Profile", std::move(on("Dcmn").with("profile", Value::str(name)))}) : std::nullopt;
    }
    case K::PlaceFile: {
        const char* unit = static_cast<int>(o.v[0]) & 2 ? "#Rlt" : "#Pxl";
        Descriptor d;
        d.with("null", pathValue(o.text)).with("FTcs", Value::enumeration("QCSt", "Qcsa"));
        if (o.v[3] != 0 || o.v[4] != 0) d.with("Ofst", Value::obj(std::move(Descriptor("Ofst").with("Hrzn", Value::unit(unit, o.v[3])).with("Vrtc", Value::unit(unit, o.v[4])))));
        if (o.v[1] > 0) d.with("Wdth", Value::unit("#Prc", o.v[1])).with("Hght", Value::unit("#Prc", o.v[2]));
        if (o.v[5] != 0) d.with("Angl", Value::unit("#Ang", o.v[5]));
        return Event{"Plc ", "placeEvent", "Place", std::move(d.with("Lnkd", Value::boolean(static_cast<int>(o.v[0]) & 1)).with("Antl", Value::boolean(true)))};
    }
    case K::SmartFile: {
        const auto at = static_cast<size_t>(o.v[0]);
        if (at >= std::size(kSmartFiles)) return std::nullopt;
        Descriptor d;
        if (at == Op::ConvertToLinked) d.with("null", targetRef("Lyr ")).with("Usng", pathValue(o.text));
        else d.with("null", pathValue(o.text));
        return Event{"", kSmartFiles[at].first, kSmartFiles[at].second, std::move(d)};
    }
    case K::BoardFromGroup:
    case K::BoardBackground: {
        auto d = boardTo(o);
        return d ? std::optional(o.kind == K::BoardFromGroup ? Event{"", "artboardFromLayerGroupEvent", "Artboard from Group", std::move(*d)} : Event{"", "editArtboardEvent", "Edit Artboard", std::move(*d)}) : std::nullopt;
    }
    case K::CollapseGroups: return Event{"", "collapseAllGroupsEvent", "Collapse All Groups", Descriptor()};
    case K::RenameChannel: return Event{"setd", "set", "Set", std::move(on("Chnl").with("T   ", Value::obj(std::move(Descriptor("Chnl").with("Nm  ", text())))))};
    case K::SelectChannel: {
        if (!o.text.empty()) return Event{"slct", "select", "Select", std::move(Descriptor().with("null", nameRef("Chnl", o.text)))};
        static constexpr const char* rgb[] = {"RGB ", "Rd  ", "Grn ", "Bl  "};
        static constexpr const char* cmyk[] = {"CMYK", "Cyn ", "Mgnt", "Yllw", "Blck"};
        static constexpr const char* lab[] = {"Lab ", "Lght", "A   ", "B   "};
        const int k = static_cast<int>(o.v[0]) + 1;
        const auto m = static_cast<ColorMode>(static_cast<int>(o.v[1]));
        const char* id = k < 0 ? nullptr : m == ColorMode::Rgb && k < 4 ? rgb[k] : m == ColorMode::Cmyk && k < 5 ? cmyk[k] : m == ColorMode::Lab && k < 4 ? lab[k] : nullptr;
        return id ? std::optional(Event{"slct", "select", "Select", std::move(Descriptor().with("null", enumRef("Chnl", "Chnl", id)))}) : std::nullopt;
    }
    case K::TargetMask: return o.v[0] == 1 ? std::optional(Event{"slct", "select", "Select", std::move(Descriptor().with("null", enumRef("Chnl", "Chnl", "Msk ")).with("MkVs", Value::boolean(false)))}) : std::nullopt;
    case K::ShowChannel: return Event{o.v[0] != 0 ? "Shw " : "Hd  ", o.v[0] != 0 ? "show" : "hide", o.v[0] != 0 ? "Show" : "Hide", std::move(Descriptor().with("null", Value::listOf({nameRef("Chnl", o.text)})))};
    case K::NewChannel: {
        Descriptor c("Chnl");
        if (!o.text.empty()) c.with("Nm  ", text());
        c.with("ClrI", Value::enumeration("MskI", o.v[0] != 0 ? "SlcA" : "MskA")).with("Clr ", Value::obj(colorToDesc({static_cast<float>(o.v[1]), static_cast<float>(o.v[2]), static_cast<float>(o.v[3])}))).with("Opct", Value::integer(static_cast<int>(o.v[4])));
        return Event{"Mk  ", "make", "Make", std::move(Descriptor().with("Nw  ", Value::obj(std::move(c))))};
    }
    case K::NewFill: {
        const auto [name, content] = parted(o.text);
        auto type = unpacked(content);
        if (!type) return std::nullopt;
        Descriptor layer("contentLayer");
        if (!name.empty()) layer.with("Nm  ", Value::str(name));
        if (o.v[1] != 100) layer.with("Opct", prc(o.v[1]));
        if (static_cast<BlendMode>(static_cast<int>(o.v[0])) != BlendMode::Normal) layer.with("Md  ", mode(o.v[0]));
        if (const int k = static_cast<int>(o.v[4]); k > 0 && k < static_cast<int>(std::size(kLabels))) layer.with("Clr ", Value::enumeration("Clr ", kLabels[k]));
        if (o.v[2] != 0) layer.with("Grup", Value::boolean(true));
        layer.with("Type", Value::obj(std::move(*type)));
        return Event{"Mk  ", "make", "Make", std::move(Descriptor().with("null", classRef("contentLayer")).with("Usng", Value::obj(std::move(layer))))};
    }
    case K::Guide: return Event{"Mk  ", "make", "Make", std::move(Descriptor().with("Nw  ", Value::obj(std::move(Descriptor("Gd  ").with("Pstn", length(o.v[1], o.v[2])).with("Ornt", Value::enumeration("Ornt", o.v[0] != 0 ? "Vrtc" : "Hrzn"))))))};
    case K::Group: return Event{"Mk  ", "make", "Make", std::move(Descriptor().with("null", classRef("layerSection")).with("From", targetRef("Lyr ")).with("Usng", Value::obj(std::move(Descriptor("layerSection").with("Nm  ", text())))))};
    case K::Crop: {
        Descriptor to("Rctn");
        to.with("Top ", length(o.v[0], 0)).with("Left", length(o.v[1], 0)).with("Btom", length(o.v[2], 0)).with("Rght", length(o.v[3], 0));
        return Event{"Crop", "crop", "Crop", std::move(Descriptor().with("To  ", Value::obj(std::move(to))).with("Angl", Value::unit("#Ang", o.v[4] == 0 ? 0 : -o.v[4])).with("Dlt ", Value::boolean(o.v[5] != 0)))};
    }
    case K::Transform: {
        const int flags = static_cast<int>(o.v[5]);
        const double unit = flags & Op::InPoints ? Op::Points : Op::Pixels;
        Descriptor d;
        d.with("null", flags & Op::Outline ? selection() : targetRef("Lyr "));
        if (o.v[0] == 100 && o.v[1] == 100 && o.v[2] == 0 && o.text.empty() && !(flags & ~(Op::InPoints | Op::Outline)))
            return Event{"move", "move", "Move", std::move(d.with("T   ", point("Ofst", o.v[3], o.v[4], unit)))};
        static constexpr const char* corners[] = {"Qcsa", "Qcs0", "Qcs1", "Qcs2", "Qcs3", "Qcs4", "Qcs5", "Qcs6", "Qcs7"};
        if ((flags & 15) >= static_cast<int>(std::size(corners))) return std::nullopt;
        d.with("FTcs", Value::enumeration("QCSt", corners[flags & 15])).with("Ofst", point("Ofst", o.v[3], o.v[4], unit)).with("Wdth", prc(o.v[0])).with("Hght", prc(o.v[1])).with("Angl", Value::unit("#Ang", o.v[2]));
        if (const auto tilt = numbersFrom(o.text); tilt.size() == 2) d.with("Usng", point("Pnt ", tilt[0], tilt[1], Op::Percent));
        if (const int method = flags / Op::MethodShift; method > 0) {
            const auto at = std::ranges::find(kMethods, static_cast<Resample>(method - 1), [](const auto& m) { return m.second; });
            if (at == std::end(kMethods)) return std::nullopt;
            d.with("Intr", Value::enumeration("Intp", at->first));
        }
        if (flags & Op::Copy) d.with("Cpy ", Value::boolean(true));
        return Event{"Trnf", "transform", "Free Transform", std::move(d)};
    }
    case K::Stroke: {
        Descriptor d;
        d.with("Wdth", Value::unit("#Pxl", o.v[0])).with("Lctn", Value::enumeration("StrL", o.v[1] == 0 ? "Insd" : o.v[1] == 1 ? "Cntr" : "Otsd")).with("Opct", prc(o.v[2])).with("Md  ", mode(o.v[3]));
        if (!o.text.empty()) d.with("Clr ", Value::obj(colorToDesc(rgbFrom(o.text))));
        if (o.v[4] != 0) d.with("PrsT", Value::boolean(true));
        return Event{"Strk", "stroke", "Stroke", std::move(d)};
    }
    case K::Fade: return Event{"Fade", "fade", "Fade", std::move(Descriptor().with("Opct", prc(o.v[0])).with("Md  ", mode(o.v[1])))};
    case K::StampVisible: return Event{"MrgV", "mergeVisible", "Merge Visible", std::move(Descriptor().with("Dplc", Value::boolean(true)))};
    case K::StampDown: return Event{"Mrg2", "mergeLayersNew", "Merge Layers", std::move(Descriptor().with("Dplc", Value::boolean(true)))};
    case K::ShowOnly: return Event{"Shw ", "show", "Show", std::move(Descriptor().with("null", Value::listOf({targetRef("Lyr ")})).with("TglO", Value::boolean(true)))};
    case K::NewText: {
        auto t = unpacked(o.text);
        return t ? std::optional(Event{"Mk  ", "make", "Make", std::move(Descriptor().with("null", classRef("TxLr")).with("Usng", Value::obj(std::move(*t))))}) : std::nullopt;
    }
    case K::TextOptions: return styleEvent(o);
    case K::Save: {
        const auto [where, suffix] = parted(o.text);
        const auto format = std::ranges::find_if(kSaveFormats, [&](const SaveFormat& f) { return f.suffixes[0] == suffix; });
        if (format == std::end(kSaveFormats)) return std::nullopt;
        if (o.v[0] != 0 && o.v[1] != 0 && o.v[3] != 0) return std::nullopt; // l'accord ne s'écrit pas : la copie serait refusée
        if (o.v[4] != 0) return std::nullopt; // Calques ou Couches alpha décochés : l'étape ne dirait pas ce que la copie laisse
        Descriptor as(format->cls), d;
        if (suffix == "gif") return std::nullopt; // rien ne dit si l'image a au plus 256 couleurs : la palette serait devinée
        if (suffix == "pdf") as.with("pdfPresetFilename", Value::str("High Quality Print")).with("pdfCompressionType", Value::integer(7));
        if (o.v[2] >= 0) as.with("EQlt", o.v[2] == std::round(o.v[2]) ? Value::integer(static_cast<int>(o.v[2])) : Value::dbl(o.v[2])).with("MttC", Value::enumeration("MttC", "None"));
        d.with("As  ", Value::obj(std::move(as))).with("In  ", pathValue(where));
        if (o.v[1] != 0) d.with("DIDr", Value::boolean(true));
        if (o.v[0] != 0) d.with("Cpy ", Value::boolean(true));
        return Event{"save", "save", "Save", std::move(d.with("LwCs", Value::boolean(true)))};
    }
    case K::Open: {
        // Un format imposé (Ouvrir sous) qui n'est pas celui du nom ne se dit pas : l'étape reste celle d'Imagine
        const auto [path, format] = parted(o.text);
        if (path.empty() || !format.empty()) return std::nullopt;
        return Event{"Opn ", "open", "Open", std::move(Descriptor().with("null", pathValue(path)))};
    }
    case K::Play: {
        if (parted(o.text).first.empty()) return std::nullopt;
        return Event{"Ply ", "play", "Play", std::move(Descriptor().with("null", actionReference(o.text)))};
    }
    case K::Conditional: {
        const auto c = conditional(o);
        if (!c) return std::nullopt;
        Descriptor d;
        d.with("null", Value::enumeration("Cndt", c->condition == "hasLayers" ? kHasLayers : c->condition.c_str()));
        if (!c->then.empty()) d.with("then", actionReference(c->then));
        if (!c->otherwise.empty()) d.with("else", actionReference(c->otherwise));
        return Event{"", "conditional", "If", std::move(d)};
    }
    case K::PasteAs: {
        const char* form = lookupBack(kPasteForms, std::to_string(static_cast<int>(std::clamp(o.v[0], 0., 9.))));
        if (!form) return std::nullopt;
        Value cls;
        cls.type = Value::Type::Class;
        cls.id = form;
        return Event{"past", "paste", "Paste", std::move(Descriptor().with("As  ", std::move(cls)))};
    }
    case K::WebFile:
        if (auto d = webTo(o)) return Event{"Expr", "export", "Export", std::move(*d)};
        return std::nullopt;
    case K::PerspectiveCrop: {
        const auto n = numbersFrom(o.text);
        if (n.size() != 10) return std::nullopt; // sans son centre optique
        const double unit = o.v[3] != 0 ? Op::Points : Op::Pixels;
        Descriptor quad("quadrilateral"), d;
        quad.with("Cntr", point("Pnt ", n[8], n[9], unit));
        for (size_t k = 0; k < 4; ++k) quad.with("quadCorner" + std::to_string(k), point("Ofst", n[2 * k], n[2 * k + 1], unit));
        d.with("T   ", Value::obj(std::move(quad)));
        if (o.v[0] > 0) d.with("Wdth", Value::unit("#Pxl", o.v[0]));
        if (o.v[1] > 0) d.with("Hght", Value::unit("#Pxl", o.v[1]));
        if (o.v[2] > 0) d.with("Rslt", Value::unit("#Rsl", o.v[2]));
        return Event{"", "perspectiveCrop", "Perspective Crop", std::move(d)};
    }
    case K::Batch: {
        const auto b = batch(o);
        if (!b || b->input.empty() || b->action.empty() || b->to == BatchStep::To::None || (b->to == BatchStep::To::Folder ? b->output.empty() : b->overrideSave) || b->naming.empty() || b->naming.size() > 6)
            return std::nullopt;
        Refs with{{"name", "Actn", "", b->action}};
        if (!b->set.empty()) with.push_back({"name", "ASet", "", b->set});
        std::vector<Value> parts;
        for (const BatchNamePart& p : b->naming) {
            if (p.kind == BatchName::None || p.text.size() > 255) return std::nullopt;
            parts.push_back(Value::obj(std::move(p.kind == BatchName::Text ? Descriptor("fileNamingComponent").with("Txt ", Value::str(p.text))
                                                                           : Descriptor("fileNamingComponent").with("component", Value::enumeration("fileNamingComponent", kBatchNames[static_cast<size_t>(p.kind)])))));
        }
        Descriptor rules("fileNamingRules"), d("Btch");
        rules.with("fileNamingComponents", Value::listOf(std::move(parts))).with("Strt", Value::integer(b->startSerial));
        rules.with("Mcnt", Value::boolean(b->compat.mac)).with("Win ", Value::boolean(b->compat.windows)).with("unix", Value::boolean(b->compat.unixLike));
        d.with("null", pathValue(b->input)).with("Fldr", Value::boolean(b->subfolders)).with("Usng", reference(with));
        if (b->to == BatchStep::To::SaveAndClose) d.with("SvAn", Value::boolean(true));
        else d.with("T   ", pathValue(b->output));
        d.with("Ovrd", Value::boolean(b->overrideSave)).with("suppressWarnings", Value::boolean(b->quietProfiles)).with("suppressOpenOptions", Value::boolean(b->quietOpen));
        d.with("OvrO", Value::boolean(b->overrideOpen)).with("fileNamingRules", Value::obj(std::move(rules)));
        return Event{"Btch", "batch", "Batch", std::move(d)};
    }
    case K::CopySelected: return Event{"copy", "copyEvent", "Copy", std::move(Descriptor().with("null", selection()).with("T   ", point("Ofst", o.v[0], o.v[1], o.v[2])))};
    case K::Gradient: {
        static constexpr const char* types[] = {"Lnr ", "Rdl ", "Angl", "Rflc", "Dmnd"};
        const int unit = static_cast<int>(o.v[4]) % 10, type = static_cast<int>(o.v[4]) / 10, look = static_cast<int>(o.v[5]);
        const auto [settings, content] = parted(o.text);
        const auto own = unpacked(content);
        const auto s = split(settings, ';');
        if (type < 0 || type >= static_cast<int>(std::size(types)) || !own || !own->obj("Grad") || s.size() != 4) return std::nullopt;
        const auto n = numbersFrom(s[0] + ";" + s[1] + ";" + s[2]);
        if (n.size() != 3) return std::nullopt;
        Descriptor d;
        d.with("From", point("Pnt ", o.v[0], o.v[1], unit)).with("T   ", point("Pnt ", o.v[2], o.v[3], unit));
        if (n[0] != 100) d.with("Opct", prc(n[0]));
        if (static_cast<BlendMode>(static_cast<int>(n[1])) != BlendMode::Normal) d.with("Md  ", mode(n[1]));
        d.with("Type", Value::enumeration("GrdT", types[type])).with("Dthr", Value::boolean(look & 1)).with("UsMs", Value::boolean(n[2] != 0)).with("Rvrs", Value::boolean(look & 2));
        d.with("gradientsInterpolationMethod", Value::enumeration("gradientInterpolationMethodType", s[3])).with("Grad", *own->get("Grad"));
        return Event{"Grdn", "gradientClassEvent", "Gradient", std::move(d)};
    }
    case K::Bucket: {
        const int flags = static_cast<int>(o.v[4]);
        const auto [m, pattern] = parted(o.text);
        const auto n = numbersFrom(m);
        if (n.empty()) return std::nullopt;
        Descriptor d;
        d.with("From", point("Pnt ", o.v[0], o.v[1], o.v[2])).with("Tlrn", Value::integer(static_cast<int>(o.v[3]))).with("AntA", Value::boolean(flags & Op::Smooth));
        d.with("Usng", Value::enumeration("FlCn", flags & Op::WithPattern ? "Ptrn" : "FrgC"));
        if (!pattern.empty()) d.with("Ptrn", Value::obj(std::move(Descriptor("Ptrn").with("Nm  ", Value::str(pattern)))));
        if (o.v[5] != 100) d.with("Opct", prc(o.v[5]));
        if (static_cast<BlendMode>(static_cast<int>(n[0])) != BlendMode::Normal) d.with("Md  ", mode(n[0]));
        if (flags & Op::Scattered) d.with("Cntg", Value::boolean(false));
        if (flags & Op::Merged) d.with("Mrgd", Value::boolean(true));
        return Event{"Fl  ", "fill", "Paint Bucket", std::move(d)};
    }
    case K::SelectPath:
        if (o.text.empty() && o.v[0] == 1) return Event{"Dslc", "deselect", "Deselect", on("Path")};
        if (o.text.empty() && o.v[0] != 0) return std::nullopt;
        return Event{"slct", "select", "Select", std::move(Descriptor().with("null", o.text.empty() ? propRef("Path", "WrPt") : nameRef("Path", o.text)))};
    case K::NewPath: {
        Descriptor d;
        d.with("null", classRef("Path"));
        if (!o.text.empty()) d.with("Nm  ", text());
        return Event{"Mk  ", "make", "Make", std::move(d)};
    }
    case K::SavePath: return Event{"Mk  ", "make", "Make", std::move(Descriptor().with("null", classRef("Path")).with("From", propRef("Path", "WrPt")).with("Nm  ", text()))};
    case K::RenamePath: return Event{"setd", "set", "Set", std::move(on("Path").with("T   ", text()))};
    case K::DuplicatePath: return Event{"Dplc", "duplicate", "Duplicate", std::move(on("Path").with("Nm  ", text()))};
    case K::DeletePath: return Event{"Dlt ", "delete", "Delete", on("Path")};
    case K::PathSelection: {
        const int combine = static_cast<int>(o.v[0]);
        const Combined e = combinedEvent(combine);
        Descriptor d;
        if (combine == Op::Replace) d.with("null", selection()).with("T   ", targetRef("Path"));
        else d.with("null", targetRef("Path")).with(e.key, selection());
        d.with("Vrsn", Value::integer(1)).with("vectorMaskParams", Value::boolean(true)).with("AntA", Value::boolean(o.v[2] != 0));
        if (o.v[1] > 0) d.with("Fthr", Value::unit("#Pxl", o.v[1]));
        return Event{e.source, e.sourceName, "Set Selection", std::move(d)};
    }
    case K::WorkPath: return Event{"Mk  ", "make", "Make", std::move(Descriptor().with("null", classRef("Path")).with("From", selection()).with("Tlrn", Value::unit("#Pxl", o.v[0])))};
    case K::FillPath: {
        const char* what = fillContent(o.v[0]);
        if (!what) return std::nullopt;
        Descriptor d = on("Path");
        d.with("Usng", Value::enumeration("FlCn", what));
        if (what == std::string_view("Clr ")) d.with("Clr ", Value::obj(colorToDesc(rgbFrom(o.text))));
        else if (!o.text.empty()) d.with("Ptrn", Value::obj(std::move(Descriptor("Ptrn").with("Nm  ", text()))));
        d.with("Opct", prc(o.v[1])).with("Md  ", mode(o.v[2]));
        if (o.v[3] != 0) d.with("PrsT", Value::boolean(true));
        if (o.v[4] > 0) d.with("Fthr", Value::unit("#Pxl", o.v[4]));
        return Event{"Fl  ", "fill", "Fill Path", std::move(d.with("AntA", Value::boolean(o.v[5] != 0)))};
    }
    case K::SetPath: {
        const auto list = o.v[0] == 0 ? unpacked(o.text) : std::nullopt;
        if (!list || !list->get("T   ")) return std::nullopt;
        return Event{"setd", "set", "Set Work Path", std::move(Descriptor().with("null", propRef("Path", "WrPt")).with("T   ", *list->get("T   ")))};
    }
    default: return std::nullopt;
    }
}

// Les réglages de Taille de l'image, Taille de la zone de travail, Nouveau calque et Remplir
std::optional<Event> settingsEvent(const ActionStep& s)
{
    const auto length = [](double v, bool percent, bool points) { return Value::unit(percent ? "#Prc" : points ? "#Rlt" : "#Pxl", v); };
    if (s.command == "image.imageSize") {
        const auto size = imageSize(s.values);
        if (!size) return std::nullopt;
        Descriptor d;
        if (size->width > 0) d.with("Wdth", length(size->width, size->percent, size->points));
        if (size->height > 0) d.with("Hght", length(size->height, size->percent, size->points));
        if (size->scaleStyles) d.with("scaleStyles", Value::boolean(true));
        if ((size->width > 0) != (size->height > 0)) d.with("CnsP", Value::boolean(true));
        if (size->resolution > 0) d.with("Rslt", Value::unit("#Rsl", size->resolution));
        if (size->method) {
            const auto at = std::ranges::find(kMethods, *size->method, [](const auto& m) { return m.second; });
            if (at == std::end(kMethods)) return std::nullopt;
            d.with("Intr", Value::enumeration("Intp", at->first));
        }
        if (size->noise > 0) d.with("Nose", Value::unit("#Prc", size->noise));
        return Event{"ImgS", "imageSize", "Image Size", std::move(d)};
    }
    // Alignement automatique : les six projections, puis les deux cases de la correction de l'objectif (PhotoCraft #14201)
    if (s.command == "edit.autoAlignLayers") {
        const auto projections = std::span(s.values).first(std::min<size_t>(s.values.size(), 6));
        if (s.values.size() != 8 || std::ranges::count(projections, "b:1") != 1) return std::nullopt;
        const auto at = std::ranges::find(projections, "b:1") - projections.begin();
        return Event{"Algn", "align", "Align",
                     std::move(Descriptor().with("null", targetRef("Lyr ")).with("Usng", Value::enumeration("ADSt", "ADSContent")).with("apply", Value::enumeration("projection", kAutoAlign[at]))
                                   .with("vignette", Value::boolean(s.values[6] == "b:1")).with("radialDistort", Value::boolean(s.values[7] == "b:1")))};
    }
    if (s.command == "image.canvasSize") {
        const auto size = canvasSize(s.values);
        if (!size) return std::nullopt;
        Descriptor d;
        if (size->relative) d.with("Rltv", Value::boolean(true));
        if (size->hasWidth) d.with("Wdth", length(size->width, size->percent, size->points));
        if (size->hasHeight) d.with("Hght", length(size->height, size->percent, size->points));
        d.with("Hrzn", Value::enumeration("HrzL", size->anchorX < 0 ? "Left" : size->anchorX > 0 ? "Rght" : "Cntr"));
        d.with("Vrtc", Value::enumeration("VrtL", size->anchorY < 0 ? "Top " : size->anchorY > 0 ? "Bttm" : "Cntr"));
        const char c = size->color;
        d.with("canvasExtensionColorType", Value::enumeration("canvasExtensionColorType", c == 'f' ? "FrgC" : c == 'w' ? "Wht " : c == 'k' ? "Blck" : c == 'g' ? "Gry " : c == 'c' ? "Clr " : "BckC"));
        if (c == 'c') d.with("canvasExtensionColor", Value::obj(colorToDesc(size->custom)));
        return Event{"CnvS", "canvasSize", "Canvas Size", std::move(d)};
    }
    const auto o = op(s.values);
    // Groupe et copie d'un calque, au nom donné ou à celui de Photoshop
    if ((s.command == "layer.new.group" || s.command == "layer.new.layer") && !s.values.empty() && s.values[0] == kGroupBelow) return std::nullopt; // Photoshop le poserait au-dessus
    if ((s.command == "layer.new.layerViaCopy" || s.command == "layer.new.layerViaCut") && !s.values.empty() && s.values[0] == kSelectedPixels) {
        Descriptor d, layer("Lyr ");
        if (const auto look = s.values.size() > 1 ? op({s.values[1]}) : std::nullopt; look && look->kind == Op::Kind::NewLayer) {
            if (!look->text.empty()) layer.with("Nm  ", Value::str(look->text));
            if (look->v[1] >= 0) layer.with("Opct", Value::unit("#Prc", look->v[1]));
            if (look->v[0] >= 0) layer.with("Md  ", blendValue(static_cast<BlendMode>(static_cast<int>(look->v[0]))));
            if (const int k = static_cast<int>(look->v[4]); k >= 0 && k < static_cast<int>(std::size(kLabels))) layer.with("Clr ", Value::enumeration("Clr ", kLabels[k]));
        }
        d.with("Nw  ", Value::obj(std::move(layer))).with("Usng", Value::enumeration("ArSl", "Slct"));
        if (s.command == "layer.new.layerViaCopy") d.with("Cpy ", Value::boolean(true));
        return Event{"Mk  ", "make", "Make", std::move(d)};
    }
    if (s.command == "layer.new.group" || s.command == "layer.duplicate") {
        const bool group = s.command == "layer.new.group", named = !s.values.empty() && s.values[0].starts_with("l:");
        Descriptor d;
        d.with("null", group ? classRef("layerSection") : targetRef("Lyr "));
        if (named && group) d.with("Usng", Value::obj(std::move(Descriptor("layerSection").with("Nm  ", Value::str(s.values[0].substr(2))))));
        else if (named) d.with("Nm  ", Value::str(s.values[0].substr(2)));
        return group ? Event{"Mk  ", "make", "Make", std::move(d)} : Event{"Dplc", "duplicate", "Duplicate", std::move(d)};
    }
    if (s.command == "layer.groupLayers") return Event{"Mk  ", "make", "Make", std::move(Descriptor().with("null", classRef("layerSection")).with("From", targetRef("Lyr ")))};
    if (s.command == "layer.new.layer" && (s.values.empty() || (o && o->kind == Op::Kind::NewLayer))) {
        Descriptor make;
        make.with("null", classRef("Lyr "));
        if (o) {
            Descriptor layer("Lyr ");
            if (!o->text.empty()) layer.with("Nm  ", Value::str(o->text));
            if (o->v[1] != 100) layer.with("Opct", Value::unit("#Prc", o->v[1]));
            if (const auto mode = static_cast<BlendMode>(static_cast<int>(o->v[0])); mode != BlendMode::Normal) layer.with("Md  ", blendValue(mode));
            if (o->v[3] != 0) layer.with("FlNt", Value::boolean(true));
            if (const int k = static_cast<int>(o->v[4]); k > 0 && k < static_cast<int>(std::size(kLabels))) layer.with("Clr ", Value::enumeration("Clr ", kLabels[k]));
            if (o->v[2] != 0) layer.with("Grup", Value::boolean(true));
            if (!layer.items.empty()) make.with("Usng", Value::obj(std::move(layer)));
        }
        return Event{"Mk  ", "make", "Make", std::move(make)};
    }
    if (o && o->kind == Op::Kind::Fill && (s.command == "edit.fill" || s.command == kActionPhotoshopStep)) {
        static constexpr std::pair<char, const char*> contents[] = {{'f', "FrgC"}, {'b', "BckC"}, {'w', "Wht "}, {'k', "Blck"}, {'g', "Gry "}, {'c', "Clr "}, {'p', "Ptrn"}, {'a', "contentAware"}};
        const auto what = std::ranges::find(contents, static_cast<char>(o->v[0]), [](const auto& c) { return c.first; });
        if (what == std::end(contents)) return std::nullopt;
        Descriptor d;
        d.with("Usng", Value::enumeration("FlCn", what->second));
        if (what->first == 'c') {
            const auto c = split(o->text, ';');
            Rgb rgb{};
            for (size_t k = 0; k < rgb.size() && k < c.size(); ++k) std::from_chars(c[k].data(), c[k].data() + c[k].size(), rgb[k]);
            d.with("Clr ", Value::obj(colorToDesc(rgb)));
        }
        if (what->first == 'p' && !o->text.empty()) d.with("Ptrn", Value::obj(std::move(Descriptor("Ptrn").with("Nm  ", Value::str(o->text)))));
        d.with("Opct", Value::unit("#Prc", o->v[1])).with("Md  ", blendValue(static_cast<BlendMode>(static_cast<int>(o->v[2]))));
        if (o->v[3] != 0) d.with("PrsT", Value::boolean(true));
        for (int k = 0; what->first == 'a' && k < 4; ++k) d.with(kFillSources[k], Value::boolean(static_cast<int>(o->v[4]) >> k & 1));
        return Event{"Fl  ", "fill", "Fill", std::move(d)};
    }
    if (o && o->kind == Op::Kind::ContentFill) {
        Descriptor d;
        if (o->v[0] < 0) return Event{"", kContentFillEvent, "Content-Aware Fill", std::move(d)};
        if (!contentFill(*o) || !o->text.empty()) return std::nullopt; // Photoshop ne garde ni traits ni retouches
        const int more = static_cast<int>(o->v[4]);
        const auto choice = [](const char* key, const char* id) { return Value::enumeration(key, id); };
        d.with("cafSamplingRegion", choice("cafSamplingRegion", kCafSampling[static_cast<size_t>(o->v[0])])).with("cafSampleAllLayers", Value::boolean(o->v[1] != 0));
        d.with("cafColorAdaptationLevel", choice("cafColorAdaptationLevel", kCafColor[static_cast<size_t>(o->v[2])])).with("cafRotationAmount", choice("cafRotationAmount", kCafRotation[static_cast<size_t>(o->v[3])]));
        d.with("cafScale", Value::boolean(more & 1)).with("cafMirror", Value::boolean(more & 2)).with("cafOutput", choice("cafOutput", kCafOutput[static_cast<size_t>(o->v[5])]));
        return Event{"", kContentFillEvent, "Content-Aware Fill", std::move(d)};
    }
    if (s.command == kActionPhotoshopStep || (o && o->kind == Op::Kind::Batch)) return opEvent(ops(s.values));
    return std::nullopt;
}

Descriptor onLayer() { return std::move(Descriptor().with("null", targetRef("Lyr "))); }

std::optional<Event> eventOf(const ActionStep& s)
{
    if (auto e = settingsEvent(s)) {
        // Écrit seulement s'il se relit comme l'étape : un mode de fusion que Photoshop n'a pas, par exemple, se perdrait
        Item it;
        it.code = !e->code.empty();
        it.event = it.code ? e->code : e->name;
        it.descriptor = e->descriptor;
        const Mapped back = map(it);
        const bool same = back.step && back.step->values == s.values && (back.step->command == s.command || s.command == kActionPhotoshopStep);
        return same ? std::move(e) : std::nullopt;
    }
    for (const Plain& p : kPlain)
        if (s.command == p.command) return Event{p.code, p.name, p.label, p.target ? std::optional(onLayer()) : p.described ? std::optional(Descriptor()) : std::nullopt};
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
        // Relevé dans la boîte d'Imagine : seulement si l'évènement le dit tout entier
        if (!s.values[0].starts_with("x:") && cls != "Invr")
            if (const auto same = adjustmentFrom(cls, *d); !same || encodeAdjustment(plain(*same)) != encodeAdjustment(plain(*a))) return std::nullopt;
        std::string name = cls;
        for (const auto& [code, n] : kNames)
            if (cls == code) name = n;
        if (s.command.starts_with("layer.newAdjustmentLayer.")) {
            d->classId = cls;
            Descriptor make;
            Descriptor layer("AdjL");
            if (s.values.size() > 1 && s.values[1].starts_with("l:")) layer.with("Nm  ", Value::str(s.values[1].substr(2)));
            make.with("null", classRef("AdjL")).with("Usng", Value::obj(std::move(layer.with("Type", Value::obj(std::move(*d))))));
            return Event{"Mk  ", "make", "Make", std::move(make)};
        }
        d->classId = "null";
        d->name.clear();
        // « photoFilter », « blackAndWhite », « vibrance » et « colorLookup » n'ont pas de code
        const bool named = cls == "PhtF" || cls == "BanW" || cls == "vibrance" || cls == "colorLookup";
        return Event{named ? "" : cls, name, name, std::move(*d)};
    }
    for (const Modify& m : kModify) {
        if (s.command != m.command || s.values.empty() || !s.values[0].starts_with("s:")) continue;
        const bool keyed = m.code != std::string_view("Brdr"), atBounds = std::ranges::find(s.values, "b:1") != s.values.end();
        if (atBounds && !keyed) return std::nullopt; // « aux limites de la zone de travail » : clé que Cadre n'a pas (PhotoCraft)
        double v = 0;
        if (std::from_chars(s.values[0].data() + 2, s.values[0].data() + s.values[0].size(), v).ec != std::errc()) return std::nullopt;
        std::string name;
        for (const auto& [code, n] : kNames)
            if (m.code == std::string_view(code)) name = n;
        Descriptor d;
        d.with(m.key, Value::unit("#Pxl", v));
        if (keyed && (atBounds || std::ranges::find(s.values, "b:0") != s.values.end())) d.with("selectionModifyEffectAtCanvasBounds", Value::boolean(atBounds));
        return Event{m.code, name, m.label, std::move(d)};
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
    if (s.command == "select.subject") return Event{"", "autoCutout", "Select Subject", std::move(Descriptor().with("sampleAllLayers", Value::boolean(true)))};
    if (s.command == "select.sky") return Event{"", "selectSky", "Sky", std::move(Descriptor().with("sampleAllLayers", Value::boolean(true)))};
    if (s.command == "select.focusArea" && s.values.size() == kFocusArea.size() &&
        std::ranges::equal(std::span(s.values).subspan(5), std::span(kFocusArea).subspan(5)) && s.values[3] == kFocusArea[3])
        return Event{"", "focusMask", "Focus Area", Descriptor()};
    if (s.command == "layer.matting.defringe")
        if (const auto f = fieldsOf(s.values); f && f->numbers.size() == 1)
            return Event{"Dfrg", "defringe", "Defringe", std::move(Descriptor().with("Wdth", Value::unit("#Pxl", f->numbers[0])))};
    if (s.command == "layer.layerStyle.scaleEffects" && s.values.size() == 2 && s.values[0].starts_with("s:"))
        if (const auto f = fieldsOf({s.values[0]}); f && f->numbers.size() == 1)
            return Event{"", "scaleEffectsEvent", "Scale Effects", std::move(Descriptor().with("Scl ", Value::unit("#Prc", f->numbers[0])))};
    if (s.command == "image.trim")
        if (const auto f = fieldsOf(s.values); f && f->numbers.empty() && f->boxes.size() == 7) {
            const auto chosen = std::ranges::find(f->boxes.begin(), f->boxes.begin() + 3, true) - f->boxes.begin();
            if (chosen < 3) {
                Descriptor d;
                d.with("trimBasedOn", Value::enumeration("trimBasedOn", kTrimBasis[chosen]));
                for (size_t k : {0u, 2u, 1u, 3u}) d.with(kTrimSides[k], Value::boolean(f->boxes[3 + k]));
                return Event{"", "trim", "Trim", std::move(d)};
            }
        }
    if (s.command.starts_with(kStackCommand) && s.values.empty())
        for (const StackEvent& m : kStackModes)
            if (std::string_view(s.command).substr(kStackCommand.size()) == m.mode)
                return Event{"", "applyImageStackPluginRenderer", "Stack Mode", std::move(Descriptor().with("imageStackPlugin", objectClass(m.id)).with("Nm  ", Value::str(m.label)))};
    if (s.command == "edit.checkSpelling" && s.values.size() == 1 && s.values[0].starts_with("x:"))
        return Event{"", "spellCheck", "Check Spelling",
                     std::move(Descriptor().with("null", reference({{"prop", "Prpr", "", "spellCheck"}, {"Enmr", "TxLr", "Ordn", "Al  "}}))
                                   .with("Usng", Value::obj(std::move(Descriptor("spellCheck").with("checkAll", Value::boolean(s.values[0] == kSpelling[1]))))))};
    if (s.command == "filter.distort.displace")
        if (auto d = displaceTo(s.values)) return Event{"", "displace", "Displace", std::move(*d)};
    if (s.command == "image.trap")
        if (const auto f = fieldsOf(s.values); f && f->numbers.size() == 1)
            return Event{"Trap", "trap", "Trap", std::move(Descriptor().with("Wdth", Value::unit("#Pxl", f->numbers[0])))};
    const auto settings = [&](const char* name, const char* label, std::optional<Descriptor> to) {
        return to ? std::optional(Event{"", name, label, std::move(to)}) : std::nullopt;
    };
    if (s.command == "image.adjustments.shadowsHighlights") return settings("adaptCorrect", "Shadows/Highlights", shadowsTo(s.values));
    if (s.command == "filter.blur.shapeBlur") return settings("shapeBlur", "Shape Blur", shapeBlurTo(s.values));
    if (s.command == "image.adjustments.replaceColor") {
        auto d = replaceColorTo(s.values);
        return d ? std::optional(Event{"RplC", "replaceColor", "Replace Color", std::move(d)}) : std::nullopt;
    }
    if (s.command == "filter.stylize.oilPaint") return settings("oilPaint", "Oil Paint", oilPaintTo(s.values));
    if (s.command == "image.adjustments.matchColor") return settings("matchColor", "Match Color", matchColorTo(s.values));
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
    if (s.command == "layer.delete" && !s.values.empty() && s.values[0] == kGroupOnly) return std::nullopt; // le groupe sans son contenu
    if (s.command == "layer.delete") {
        Descriptor d = onLayer();
        if (!s.values.empty() && s.values[0] == kGroupAndContents) d.with("deleteContained", Value::boolean(true));
        return Event{"Dlt ", "delete", "Delete", std::move(d)};
    }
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
            // Photoshop n'écrit pas le choix fait pour les calques ; sans lui, l'étape rejouerait autre chose (PhotoCraft)
            if (!s.values.empty()) return std::nullopt;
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
        Descriptor d;
        d.with("T   ", std::move(cls));
        if (!s.values.empty() && s.values[0] == kModeFlatten) d.with("Fltt", Value::boolean(true));
        return Event{"CnvM", "convertMode", "Convert Mode", std::move(d)};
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
            (*raw)[2] = s.dialog && (*raw)[2] != 2;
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
constexpr const char* kLayerKey = "x:layer=";

} // namespace

std::string rewrittenEvent(const ActionStep& s) { return s.command == "filter.render.flame" ? flameEvent(s) : std::string(); }

bool matches(std::span<const uint8_t> data)
{
    return data.size() >= 13 && data[0] == 0 && data[1] == 0 && data[2] == 0 && (data[3] == 12 || data[3] == 16);
}

// Les noms d'étapes sur 8 bits, relus dans la page de code du fichier entier (PhotoCraft #6743)
struct StepName {
    size_t set, action, step;
    std::string bytes, event, unicode; // nom montré, nom de l'évènement s'il est en texte, nom de classe
    bool own;                          // une étape d'Imagine : son nom ne change pas
    size_t kept;                       // sa place dans report.kept, npos : aucune
};
static void nameSteps(std::vector<ActionSet>& sets, const std::vector<StepName>& steps, Report& report)
{
    const auto ascii = [](const std::string& s) { return std::ranges::all_of(s, [](char c) { return static_cast<uint8_t>(c) < 0x80; }); };
    std::vector<std::pair<std::string, std::string>> known;
    std::vector<std::string> names;
    std::string hint;
    const auto add = [&](const std::string& text) {
        if (hint.size() <= 64 * 1024) hint += text + '\n';
    };
    for (const ActionSet& s : sets) {
        add(s.name);
        for (const Action& a : s.actions) add(a.name);
    }
    for (const StepName& s : steps) {
        if (!s.unicode.empty()) {
            add(s.unicode);
            if (!ascii(s.bytes) && s.bytes != s.unicode) known.emplace_back(s.bytes, s.unicode);
        } else if (!validUtf8(s.bytes)) names.push_back(s.bytes);
        if (!validUtf8(s.event)) names.push_back(s.event);
    }
    const auto page = guessPage(known, names, hint);
    if (!page) return;
    for (const StepName& s : steps) {
        const std::string& bytes = s.bytes.empty() ? s.event : s.bytes;
        if (s.own || !s.unicode.empty() || ascii(bytes) || (validUtf8(bytes) && !readsAsCommon(bytes, *page))) continue;
        const auto text = decodePage(bytes, *page);
        if (!text) continue;
        std::string& label = sets[s.set].actions[s.action].steps[s.step].label;
        label = clip(*text);
        if (s.kept != std::string::npos) report.kept[s.kept].step = label;
    }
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
        std::vector<StepName> names;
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
                    // (2 : la boîte s'ouvre faute de réglages, sans que le fichier la marque)
                    if (!own) it.raw[1] = 0, it.raw[2] = s.dialog && !it.dialog ? 2 : 0, s.photoshop = base64Encode(it.raw);
                    const bool kept = !m.step && !m.harmless;
                    names.push_back({out.size(), i, k, it.bytes, it.code ? std::string() : it.event, it.descriptor ? it.descriptor->name : std::string(), own,
                                     kept ? report.kept.size() : std::string::npos});
                    if (kept) report.kept.push_back({a.name, it.label});
                    a.steps.push_back(std::move(s));
                }
                set.actions.push_back(std::move(a));
            }
            out.push_back(std::move(set));
        } while (!legacy && !r.atEnd());
        nameSteps(out, names, report);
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
    for (const double v : {s.width, s.height, s.percent ? 1.0 : s.points ? 2.0 : 0.0, s.resolution}) out += numberText(v) + ";";
    out += std::to_string(s.method ? static_cast<int>(*s.method) : -1);
    if (s.noise > 0) return out + (s.scaleStyles ? ";1;" : ";0;") + std::to_string(s.noise);
    return s.scaleStyles ? out + ";1" : out;
}

std::string value(const CanvasSize& s)
{
    std::string out = kCanvasKey;
    for (const double v : {s.width, s.height, double(s.hasWidth), double(s.hasHeight), s.percent ? 1.0 : s.points ? 2.0 : 0.0, double(s.relative), double(s.anchorX), double(s.anchorY)})
        out += numberText(v) + ";";
    out += std::to_string(int(s.color));
    return s.color == 'c' ? out + ";" + rgbText(s.custom) : out;
}

std::optional<ImageSize> imageSize(const std::vector<std::string>& values)
{
    auto v = numbers(values, kImageKey, 5);
    bool scaled = !v && (v = numbers(values, kImageKey, 6)); // le sixième nombre : « Mettre à l'échelle les styles »
    const bool noise = !v && (v = numbers(values, kImageKey, 7)); // le septième : « Réduire le bruit »
    scaled = scaled || noise;
    if (noise && !((*v)[6] >= 0 && (*v)[6] <= 100)) return std::nullopt;
    if (!v || (*v)[0] < 0 || (*v)[1] < 0 || (*v)[3] < 0 || (*v)[4] < -1 || (*v)[4] > static_cast<int>(Resample::Automatic)) return std::nullopt;
    ImageSize s{(*v)[0], (*v)[1], (*v)[2] == 1, (*v)[2] == 2, (*v)[3], {}, scaled && (*v)[5] != 0, noise ? static_cast<int>((*v)[6]) : 0};
    if ((*v)[4] >= 0) s.method = static_cast<Resample>(static_cast<int>((*v)[4]));
    return s;
}

std::optional<CanvasSize> canvasSize(const std::vector<std::string>& values)
{
    auto v = numbers(values, kCanvasKey, 9);
    if (!v) v = numbers(values, kCanvasKey, 12); // avec la couleur choisie
    if (!v || (v->size() == 12) != ((*v)[8] == 'c') || std::abs((*v)[6]) > 1 || std::abs((*v)[7]) > 1 || (*v)[8] < 0 || (*v)[8] > 127) return std::nullopt;
    CanvasSize s{(*v)[0], (*v)[1], (*v)[2] != 0, (*v)[3] != 0, (*v)[4] == 1, (*v)[5] != 0, (*v)[4] == 2, static_cast<int>((*v)[6]), static_cast<int>((*v)[7]), static_cast<char>((*v)[8]), {}};
    if (v->size() == 12)
        for (size_t k = 0; k < 3; ++k) s.custom[k] = static_cast<float>(std::clamp((*v)[9 + k], 0.0, 1.0));
    return s;
}

int fillSources(bool color, const TurnedSources& t)
{
    return (color ? Op::FillColor : 0) | (t.rotation ? Op::FillRotation : 0) | (t.scale ? Op::FillScale : 0) | (t.mirror ? Op::FillMirror : 0);
}

TurnedSources turnedSources(int bits) { return {(bits & Op::FillRotation) != 0, (bits & Op::FillScale) != 0, (bits & Op::FillMirror) != 0}; }

std::string colorText(const std::array<float, 3>& rgb) { return rgbText(rgb); }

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
    using K = Op::Kind;
    const double mode = o.kind == K::SetLayer || o.kind == K::Fade ? o.v[1] : o.kind == K::Fill ? o.v[2] : o.kind == K::NewLayer || o.kind == K::NewFill ? o.v[0] : o.kind == K::Stroke ? o.v[3] : o.kind == K::Calculation ? o.v[0] : o.kind == K::FillPath ? o.v[2] : 0;
    if (mode < -1 || mode > static_cast<int>(BlendMode::Clear) || !std::ranges::all_of(o.v, [](double x) { return std::abs(x) < 1e9; })) return std::nullopt;
    return o;
}

std::vector<Op> ops(const std::vector<std::string>& values)
{
    std::vector<Op> out;
    for (const std::string& v : values) {
        if (!v.starts_with(kOpKey)) continue;
        const auto o = op({v});
        if (!o) return {};
        out.push_back(*o);
    }
    return out;
}

std::optional<size_t> rankOf(const std::string& part)
{
    size_t n = 0;
    if (!part.starts_with(kRankMark)) return std::nullopt;
    const char* const end = part.data() + part.size();
    const auto [at, failed] = std::from_chars(part.data() + 1, end, n);
    return failed == std::errc() && at == end && n > 0 ? std::optional(n) : std::nullopt;
}

std::string joined(const std::string& a, const std::string& b) { return a + '\x1f' + b; }
std::pair<std::string, std::string> parted(const std::string& text)
{
    const size_t at = text.rfind('\x1f');
    return at == std::string::npos ? std::pair{text, std::string()} : std::pair{text.substr(0, at), text.substr(at + 1)};
}

Op batchOp(const BatchStep& b)
{
    Op o{.kind = Op::Kind::Batch};
    o.v[0] = b.subfolders + 2 * b.overrideOpen + 4 * b.overrideSave + 8 * b.quietOpen + 16 * b.quietProfiles;
    o.v[1] = static_cast<int>(b.to);
    o.v[2] = b.startSerial;
    o.v[3] = b.compat.windows + 2 * b.compat.mac + 4 * b.compat.unixLike;
    std::string naming;
    for (const BatchNamePart& p : b.naming) naming += std::to_string(static_cast<int>(p.kind)) + ":" + p.text + '\x1e';
    o.text = b.input + '\x1f' + b.output + '\x1f' + naming + '\x1f' + b.action + '\x1f' + b.set;
    return o;
}

std::optional<BatchStep> batch(const Op& o)
{
    if (o.kind != Op::Kind::Batch) return std::nullopt;
    const auto cut = [](const std::string& text, char by) {
        std::vector<std::string> out;
        for (size_t at = 0, end = 0; end != std::string::npos; at = end + 1) out.push_back(text.substr(at, (end = text.find(by, at)) == std::string::npos ? end : end - at));
        return out;
    };
    const auto f = cut(o.text, '\x1f');
    const int flags = static_cast<int>(o.v[0]), to = static_cast<int>(o.v[1]), compat = static_cast<int>(o.v[3]);
    if (f.size() != 5 || to < 0 || to > 2 || o.v[2] < 1) return std::nullopt;
    BatchStep b{.input = f[0], .output = f[1], .action = f[3], .set = f[4]};
    b.subfolders = flags & 1, b.overrideOpen = flags & 2, b.overrideSave = flags & 4, b.quietOpen = flags & 8, b.quietProfiles = flags & 16;
    b.to = static_cast<BatchStep::To>(to);
    b.startSerial = static_cast<int>(o.v[2]);
    b.compat = {(compat & 1) != 0, (compat & 2) != 0, (compat & 4) != 0};
    b.naming.clear();
    for (const std::string& part : cut(f[2], '\x1e')) {
        const size_t colon = part.find(':');
        if (colon == std::string::npos) continue; // après le dernier
        const int kind = std::atoi(part.c_str());
        if (kind < 0 || kind > static_cast<int>(BatchName::Text)) return std::nullopt;
        b.naming.push_back({static_cast<BatchName>(kind), part.substr(colon + 1)});
    }
    return b;
}

// Des nombres séparés par « ; »
static std::string numbersText(const std::vector<double>& v)
{
    std::string out;
    for (const double x : v) out += numberText(x) + ';';
    return out;
}

static std::optional<std::vector<double>> numbersOf(const std::string& text)
{
    std::vector<double> n;
    if (text.empty()) return n;
    for (const std::string& part : split(text, ';')) {
        double x = 0;
        if (part.empty()) continue; // après le dernier séparateur
        const auto r = std::from_chars(part.data(), part.data() + part.size(), x);
        if (r.ec != std::errc{} || r.ptr != part.data() + part.size() || !std::isfinite(x)) return std::nullopt;
        n.push_back(x);
    }
    return n;
}

Op selectAndMaskOp(const SelectAndMask& s)
{
    const RefineParams& p = s.params;
    std::vector<double> n{p.radius, p.smooth, p.feather, p.contrast, p.shiftEdge, s.amount, double(p.smartRadius), double(s.decontaminate), double(s.allLayers), double(s.output)};
    // Après les dix réglages habituels, chaque geste porte son outil (−1 pour le pinceau de contour) et ses points.
    const auto points = [&](const std::vector<PointF>& line) {
        n.push_back(double(line.size()));
        for (const PointF& pt : line) n.insert(n.end(), {pt.x, pt.y});
    };
    for (const EdgeStroke& stroke : s.strokes) {
        n.insert(n.end(), {-1, stroke.size, double(stroke.add)});
        points(stroke.points);
    }
    for (const SelectionEdit& e : s.edits) {
        n.insert(n.end(), {double(e.tool), e.size, double(e.add), e.hardness, double(e.sampleAllLayers), double(e.objectRect),
                           double(e.rect.x), double(e.rect.y), double(e.rect.w), double(e.rect.h), double(e.subjectMode)});
        points(e.points);
    }
    return {.kind = Op::Kind::SelectAndMask, .v = {double(s.targetMask)}, .text = numbersText(n)};
}

std::optional<SelectAndMask> selectAndMask(const Op& o)
{
    const auto n = numbersOf(o.text);
    if (o.kind != Op::Kind::SelectAndMask || !n || n->size() < 10) return std::nullopt;
    const auto at = [&](size_t k, double lo, double hi) { return static_cast<float>(std::clamp((*n)[k], lo, hi)); };
    SelectAndMask s;
    s.params = {.radius = at(0, 0, 250), .smartRadius = (*n)[6] != 0, .smooth = at(1, 0, 100), .feather = at(2, 0, 1000), .contrast = at(3, 0, 100), .shiftEdge = at(4, -100, 100)};
    s.amount = at(5, 0, 100);
    s.decontaminate = (*n)[7] != 0;
    s.allLayers = (*n)[8] != 0;
    s.output = static_cast<int>(at(9, -1, 5));
    s.targetMask = o.v[0] != 0;
    for (size_t i = 10; i < n->size();) {
        const double tool = (*n)[i];
        const bool stroke = tool == -1;
        const size_t count = i + (stroke ? 3 : 11);
        if (count >= n->size() || tool < -1 || tool > double(SelectionEdit::Tool::Invert) || tool != std::floor(tool)) return std::nullopt;
        const double len = (*n)[count];
        if (len < 0 || len != std::floor(len) || len > double((n->size() - count - 1) / 2)) return std::nullopt;
        std::vector<PointF> points(static_cast<size_t>(len));
        size_t k = count + 1;
        for (PointF& pt : points) {
            if (std::abs((*n)[k]) > (1 << 20) || std::abs((*n)[k + 1]) > (1 << 20)) return std::nullopt;
            pt = {float((*n)[k]), float((*n)[k + 1])};
            k += 2;
        }
        const float size = at(i + 1, 1, 5000);
        const bool add = (*n)[i + 2] != 0;
        if (stroke) {
            s.strokes.push_back({std::move(points), size, add});
        } else {
            const double mode = (*n)[i + 10];
            if (mode < 0 || mode > double(SelectionEdit::SubjectMode::Subtract) || mode != std::floor(mode)) return std::nullopt;
            const auto coord = [&](size_t j) { return static_cast<int>(at(i + j, -(1 << 20), 1 << 20)); };
            s.edits.push_back({.tool = static_cast<SelectionEdit::Tool>(tool), .points = std::move(points), .size = size, .hardness = at(i + 3, 0, 100),
                               .add = add, .sampleAllLayers = (*n)[i + 4] != 0, .objectRect = (*n)[i + 5] != 0, .rect = {coord(6), coord(7), coord(8), coord(9)},
                               .subjectMode = static_cast<SelectionEdit::SubjectMode>(mode)});
        }
        i = k;
    }
    return s;
}

Op contentFillOp(const CafRequest& rq, bool sampleAll, int output)
{
    Op o{.kind = Op::Kind::ContentFill, .v = {double(rq.sampling), double(sampleAll), double(rq.color), double(rq.rotation), double(rq.scale + 2 * rq.mirror), double(output)}};
    const auto numbers = [&](std::initializer_list<double> v, const std::vector<std::array<double, 2>>& points) {
        for (const double x : v) o.text += numberText(x) + ';';
        o.text += std::to_string(points.size()) + ';';
        for (const auto& p : points) o.text += numberText(p[0]) + ';' + numberText(p[1]) + ';';
    };
    for (const CafFillEdit& e : rq.edits) numbers({0, double(e.op), double(e.by), double(e.feather), double(e.antialias)}, e.points);
    for (const SamplingStroke& s : rq.strokes) numbers({1, double(s.add), s.size}, s.points);
    return o;
}

std::optional<CafRequest> contentFill(const Op& o)
{
    const auto within = [&](size_t k, int last) { return o.v[k] >= 0 && o.v[k] <= last && o.v[k] == std::floor(o.v[k]); };
    if (o.kind != Op::Kind::ContentFill || !within(0, 2) || !within(2, 3) || !within(3, 4) || !within(4, 3) || !within(5, 2)) return std::nullopt;
    CafRequest rq;
    rq.sampling = static_cast<CafSampling>(static_cast<int>(o.v[0]));
    rq.color = static_cast<ColorAdaptation>(static_cast<int>(o.v[2]));
    rq.rotation = static_cast<RotationAdaptation>(static_cast<int>(o.v[3]));
    rq.scale = static_cast<int>(o.v[4]) & 1;
    rq.mirror = static_cast<int>(o.v[4]) & 2;
    const auto read = numbersOf(o.text);
    if (!read) return std::nullopt;
    const std::vector<double>& n = *read;
    for (size_t at = 0; at < n.size();) {
        const bool stroke = n[at] != 0;
        const size_t head = at + (stroke ? 3 : 5);
        if (head >= n.size() || !(n[head] >= 0) || n[head] > static_cast<double>((n.size() - head - 1) / 2)) return std::nullopt;
        std::vector<std::array<double, 2>> points(static_cast<size_t>(n[head]));
        for (size_t k = 0; k < points.size(); ++k) points[k] = {n[head + 1 + 2 * k], n[head + 2 + 2 * k]};
        if (stroke) rq.strokes.push_back({.add = n[at + 1] != 0, .size = std::clamp(n[at + 2], 1.0, 5000.0), .points = std::move(points)});
        else
            rq.edits.push_back({.op = static_cast<CafFillEdit::Op>(std::clamp(static_cast<int>(n[at + 1]), 0, static_cast<int>(CafFillEdit::Op::Contract))), .points = std::move(points),
                                .by = std::clamp(static_cast<int>(n[at + 2]), 0, 100), .feather = static_cast<float>(std::clamp(n[at + 3], 0.0, 1000.0)), .antialias = n[at + 4] != 0});
        at = head + 1 + 2 * static_cast<size_t>(n[head]);
    }
    return rq;
}

constexpr double kWarpReach = 1 << 20; // les coordonnées que PhotoCraft accepte (WARP_REACH)
static bool warpPoint(const std::array<double, 2>& p) { return std::abs(p[0]) <= kWarpReach && std::abs(p[1]) <= kWarpReach; }
static bool whole(double v, int last) { return v >= 0 && v <= last && v == std::floor(v); }

Op warpOp(const img::Warp& w, int flags)
{
    std::vector<double> n(w.bounds.begin(), w.bounds.end());
    n.push_back(static_cast<double>(w.values.size()));
    n.insert(n.end(), w.values.begin(), w.values.end());
    for (const auto* knots : {w.mesh ? &w.mesh->us : nullptr, w.mesh ? &w.mesh->vs : nullptr}) {
        n.push_back(knots ? static_cast<double>(knots->size()) : 0);
        if (knots) n.insert(n.end(), knots->begin(), knots->end());
    }
    if (w.mesh)
        for (const P2& p : w.mesh->points) n.push_back(p[0]), n.push_back(p[1]);
    for (const P2& p : w.corners) n.push_back(p[0]), n.push_back(p[1]); // à la suite des points : leur nombre dit le reste
    return {.kind = Op::Kind::Warp, .v = {double(w.style), double(w.vertical), w.bend, w.hDistort, w.vDistort, double(flags)}, .text = numbersText(n)};
}

std::optional<img::Warp> warp(const Op& o)
{
    const auto n = numbersOf(o.text);
    if (o.kind != Op::Kind::Warp || !n || n->size() < 7 || !whole(o.v[0], static_cast<int>(WarpStyle::Cylinder))) return std::nullopt;
    for (size_t k = 2; k < 5; ++k)
        if (std::abs(o.v[k]) > 100) return std::nullopt;
    img::Warp w{.style = static_cast<WarpStyle>(static_cast<int>(o.v[0])), .bend = o.v[2], .hDistort = o.v[3], .vDistort = o.v[4], .vertical = o.v[1] != 0, .bounds = {(*n)[0], (*n)[1], (*n)[2], (*n)[3]}, .mesh = {}, .values = {}};
    if (!warpPoint({w.bounds[0], w.bounds[1]}) || !warpPoint({w.bounds[2], w.bounds[3]}) || w.bounds[0] >= w.bounds[2] || w.bounds[1] >= w.bounds[3]) return std::nullopt;
    size_t at = 4;
    const auto list = [&](std::vector<double>& out, int last) {
        if (at >= n->size() || !whole((*n)[at], last) || (*n)[at] > static_cast<double>(n->size() - at - 1)) return false;
        const auto first = n->begin() + static_cast<std::ptrdiff_t>(at) + 1;
        out.assign(first, first + static_cast<std::ptrdiff_t>((*n)[at]));
        at += out.size() + 1;
        return true;
    };
    BezierMesh mesh;
    if (!list(w.values, 7) || !list(mesh.us, 65) || !list(mesh.vs, 65)) return std::nullopt;
    const size_t points = mesh.us.empty() || mesh.vs.empty() ? 0 : mesh.nx() * mesh.ny();
    std::vector<P2> corners;
    for (; at + 1 < n->size(); at += 2) (mesh.points.size() < points ? mesh.points : corners).push_back({(*n)[at], (*n)[at + 1]});
    if (at != n->size() || (w.style == WarpStyle::Cylinder && !w.values.empty() && !cylinderMesh(w.values))) return std::nullopt;
    if (!mesh.us.empty() || !mesh.vs.empty() || !mesh.points.empty()) {
        if (!mesh.valid() || !std::ranges::all_of(mesh.points, warpPoint)) return std::nullopt;
        w.mesh = std::move(mesh);
    }
    if (w.style == WarpStyle::Custom && !w.mesh) return std::nullopt;
    if (corners.size() > 63 * 63) return std::nullopt;
    w.keepCorners(corners);
    if (w.corners != corners) return std::nullopt;
    return w;
}

Op pathTransformOp(const PathTransform& t)
{
    Op o = t.warp ? warpOp(*t.warp, 0) : Op{.v = {-1}, .text = t.matrix ? numbersText({t.matrix->m.begin(), t.matrix->m.end()}) : std::string()};
    std::vector<double> knots;
    for (const auto& [s, k] : t.knots) knots.push_back(s), knots.push_back(k);
    o.kind = Op::Kind::PathTransform;
    o.v[5] = t.target;
    o.text = joined(joined(t.name, numbersText(knots)), o.text);
    return o;
}

std::optional<PathTransform> pathTransform(const Op& o)
{
    if (o.kind != Op::Kind::PathTransform || !whole(o.v[5], Op::SymmetryAxes)) return std::nullopt;
    const auto [head, map] = parted(o.text);
    const auto [name, chosen] = parted(head);
    const auto knots = numbersOf(chosen), n = numbersOf(map);
    if (!knots || !n || knots->size() % 2 != 0) return std::nullopt;
    PathTransform t{.target = static_cast<int>(o.v[5]), .name = name, .knots = {}, .matrix = {}, .warp = {}};
    for (size_t i = 0; i < knots->size(); i += 2) {
        if (!whole((*knots)[i], 1 << 24) || !whole((*knots)[i + 1], 1 << 24)) return std::nullopt;
        t.knots.emplace_back(static_cast<int>((*knots)[i]), static_cast<int>((*knots)[i + 1]));
    }
    if (o.v[0] >= 0) {
        Op w = o;
        w.kind = Op::Kind::Warp;
        w.text = map;
        t.warp = warp(w);
        return t.warp ? std::optional(t) : std::nullopt;
    }
    if (n->size() != 9) return std::nullopt;
    t.matrix.emplace();
    std::ranges::copy(*n, t.matrix->m.begin());
    return t;
}

Op editPathOp(int target, const std::string& name, const std::string& label, const Path& path)
{
    return {.kind = Op::Kind::EditPath, .v = {double(target)}, .text = joined(joined(name, label), base64Encode(encodePath(path)))};
}

std::optional<PathEdit> pathEdit(const Op& o)
{
    if (o.kind != Op::Kind::EditPath || !whole(o.v[0], Op::LayerPath)) return std::nullopt;
    const auto [head, data] = parted(o.text);
    const auto bytes = base64Decode(data);
    auto path = bytes ? decodePath(*bytes) : std::nullopt;
    if (!path) return std::nullopt;
    const auto [name, label] = parted(head);
    return PathEdit{static_cast<int>(o.v[0]), name, label, std::move(*path)};
}

Op gradientPresetOp(const img::GradientPreset& g, const std::optional<std::array<double, 2>>& at)
{
    std::vector<double> n{g.smoothness, double(g.colors.size())};
    for (const auto& c : g.colors) n.insert(n.end(), {c.location, double(c.source), c.rgb[0], c.rgb[1], c.rgb[2]});
    n.push_back(double(g.opacity.size()));
    for (const auto& [where, alpha] : g.opacity) n.insert(n.end(), {where, alpha});
    for (const auto* middle : {&g.colorMidpoints, &g.opacityMidpoints}) {
        n.push_back(double(middle->size()));
        n.insert(n.end(), middle->begin(), middle->end());
    }
    return {.kind = Op::Kind::GradientPreset, .v = {double(at.has_value()), at ? (*at)[0] : 0, at ? (*at)[1] : 0}, .text = joined(g.name, numbersText(n))};
}

std::optional<img::GradientPreset> gradientPreset(const Op& o)
{
    if (o.kind != Op::Kind::GradientPreset) return std::nullopt;
    const auto [name, numbers] = parted(o.text);
    const auto n = numbersOf(numbers);
    if (!n) return std::nullopt;
    size_t at = 0;
    bool ok = true;
    const auto next = [&] { return at < n->size() ? static_cast<float>((*n)[at++]) : (ok = false, 0.f); };
    const auto count = [&](size_t each) { // jamais plus que ce que le texte contient
        const float c = next();
        ok = ok && whole(c, 100000) && static_cast<size_t>(c) * each <= n->size() - at;
        return ok ? static_cast<size_t>(c) : 0;
    };
    const auto part = [&] {
        const float v = next();
        ok = ok && v >= 0 && v <= 1;
        return v;
    };
    img::GradientPreset g;
    g.name = name;
    g.smoothness = part();
    g.colors.resize(count(5));
    for (auto& c : g.colors) {
        c.location = part();
        const float source = next();
        ok = ok && whole(source, int(img::GradientPreset::Source::Rgb));
        if (ok) c.source = static_cast<img::GradientPreset::Source>(static_cast<int>(source));
        for (float& v : c.rgb) v = next();
    }
    g.opacity.resize(count(2));
    for (auto& [where, alpha] : g.opacity) where = part(), alpha = part();
    for (auto* middle : {&g.colorMidpoints, &g.opacityMidpoints}) {
        middle->resize(count(1));
        for (float& v : *middle) v = part();
    }
    return ok && !g.colors.empty() && at == n->size() ? std::optional(g) : std::nullopt;
}

std::string pointsText(const std::vector<std::array<double, 2>>& points)
{
    std::vector<double> n;
    for (const auto& p : points) n.push_back(p[0]), n.push_back(p[1]);
    return numbersText(n);
}

std::vector<std::array<double, 2>> points(const std::string& text)
{
    const auto n = numbersOf(text);
    std::vector<std::array<double, 2>> out;
    if (!n || n->size() % 2 != 0) return out;
    for (size_t i = 0; i < n->size(); i += 2) out.push_back({(*n)[i], (*n)[i + 1]});
    return std::ranges::all_of(out, warpPoint) ? out : std::vector<std::array<double, 2>>{};
}

Op blendOptionsOp(const AdvancedBlending& a)
{
    std::vector<double> n;
    for (const auto& source : a.blendIf)
        for (const BlendRange& r : source) n.insert(n.end(), {double(r.black[0]), double(r.black[1]), double(r.white[0]), double(r.white[1])});
    const std::vector<double> curves = blendCurveNumbers(a.curves);
    n.insert(n.end(), curves.begin(), curves.end());
    const int flags = (a.blendInterior ? Op::Interior : 0) + (a.blendClipped ? Op::Clipped : 0) + (a.transparencyShapes ? Op::Shapes : 0) + (a.maskHidesEffects ? Op::MaskHides : 0) + (a.vmaskHidesEffects ? Op::VectorMaskHides : 0);
    return {.kind = Op::Kind::BlendOptions, .v = {double(a.excluded), double(a.knockout), double(flags)}, .text = numbersText(n)};
}

std::optional<AdvancedBlending> blendOptions(const Op& o)
{
    const auto n = numbersOf(o.text);
    AdvancedBlending a;
    const size_t sliders = 8 * a.blendIf.size(); // une action plus ancienne s'arrête là
    if (o.kind != Op::Kind::BlendOptions || !n || n->size() < sliders || !whole(o.v[0], 15) || !whole(o.v[1], 2) || !whole(o.v[2], 31)) return std::nullopt;
    if (!std::all_of(n->begin(), n->begin() + static_cast<std::ptrdiff_t>(sliders), [](double v) { return v >= 0 && v <= 255; })) return std::nullopt;
    const std::optional<BlendCurves> curves = blendCurvesFrom(n->data() + sliders, n->size() - sliders);
    if (!curves) return std::nullopt;
    a.curves = *curves;
    a.excluded = static_cast<uint8_t>(o.v[0]);
    a.knockout = static_cast<uint8_t>(o.v[1]);
    const int flags = static_cast<int>(o.v[2]);
    a.blendInterior = flags & Op::Interior, a.blendClipped = flags & Op::Clipped, a.transparencyShapes = flags & Op::Shapes;
    a.maskHidesEffects = flags & Op::MaskHides, a.vmaskHidesEffects = flags & Op::VectorMaskHides;
    const double* v = n->data();
    for (auto& source : a.blendIf)
        for (BlendRange& r : source)
            for (auto* pair : {&r.black, &r.white})
                for (auto& bound : *pair) bound = static_cast<std::remove_reference_t<decltype(bound)>>(*v++);
    return a;
}

Op scriptFillOp(const ScriptedPattern& fill, const std::string& pattern, double opacity, double mode, bool preserve)
{
    std::string values;
    for (const auto& [key, value] : fill.values) values += key + "=" + numberText(value) + ";";
    return {.kind = Op::Kind::ScriptFill, .v = {double(fill.script), opacity, mode, double(preserve), double(fill.seed)}, .text = joined(pattern, values)};
}

std::optional<ScriptedPattern> scriptFill(const Op& o)
{
    if (o.kind != Op::Kind::ScriptFill || !whole(o.v[0], kPatternScripts - 1) || !(o.v[1] >= 0 && o.v[1] <= 100) || !whole(o.v[2], static_cast<int>(BlendMode::Clear)) || o.v[4] < 0) return std::nullopt;
    ScriptedPattern fill;
    fill.script = static_cast<PatternScript>(static_cast<int>(o.v[0]));
    fill.seed = static_cast<uint64_t>(o.v[4]);
    for (const std::string& part : split(parted(o.text).second, ';')) {
        if (part.empty()) continue;
        const size_t equal = part.find('=');
        const auto v = equal == std::string::npos ? std::nullopt : numbersOf(part.substr(equal + 1));
        if (!v || v->size() != 1) return std::nullopt;
        fill.values.insert_or_assign(part.substr(0, equal), v->front());
    }
    return fill;
}

Op puppetOp(const img::PuppetWarp& w, int flags)
{
    std::vector<double> n;
    for (const PuppetPin& p : w.pins) n.insert(n.end(), {p.src[0], p.src[1], p.dst[0], p.dst[1], double(p.rotate.has_value()), p.rotate.value_or(0), double(p.depth)});
    return {.kind = Op::Kind::PuppetWarp, .v = {double(w.mode), double(w.density), w.expansion, 0, 0, double(flags)}, .text = numbersText(n)};
}

std::optional<img::PuppetWarp> puppet(const Op& o)
{
    const auto n = numbersOf(o.text);
    if (o.kind != Op::Kind::PuppetWarp || !n || n->empty() || n->size() % 7 != 0 || n->size() > 7 * 1000 || !whole(o.v[0], 2) || !whole(o.v[1], 2) || std::abs(o.v[2]) > 200) return std::nullopt;
    img::PuppetWarp w{.pins = {}, .mode = static_cast<PuppetMode>(static_cast<int>(o.v[0])), .density = static_cast<PuppetDensity>(static_cast<int>(o.v[1])), .expansion = o.v[2]};
    for (size_t i = 0; i < n->size(); i += 7) {
        const double* v = n->data() + i;
        PuppetPin p{.src = {v[0], v[1]}, .dst = {v[2], v[3]}, .rotate = v[4] != 0 ? std::optional(v[5]) : std::nullopt, .depth = static_cast<int>(std::clamp(v[6], -1e6, 1e6))};
        if (!warpPoint(p.src) || !warpPoint(p.dst)) return std::nullopt;
        w.pins.push_back(p);
    }
    return w;
}

Op planesOp(const std::vector<PerspectivePlane>& planes, int flags)
{
    std::vector<double> n;
    for (const PerspectivePlane& p : planes)
        for (const Quad* q : {&p.src, &p.dst})
            for (const auto& c : *q) n.push_back(c[0]), n.push_back(c[1]);
    return {.kind = Op::Kind::PerspectiveWarp, .v = {0, 0, 0, 0, 0, double(flags)}, .text = numbersText(n)};
}

std::optional<std::vector<PerspectivePlane>> planes(const Op& o)
{
    const auto n = numbersOf(o.text);
    if (o.kind != Op::Kind::PerspectiveWarp || !n || n->empty() || n->size() % 16 != 0 || n->size() > 16 * kMaxPlanes) return std::nullopt;
    std::vector<PerspectivePlane> out(n->size() / 16);
    for (size_t i = 0; i < n->size(); ++i) {
        Quad& q = i % 16 < 8 ? out[i / 16].src : out[i / 16].dst;
        q[i % 8 / 2][i % 2] = (*n)[i];
    }
    for (const PerspectivePlane& p : out)
        for (const Quad* q : {&p.src, &p.dst})
            if (!std::ranges::all_of(*q, warpPoint) || !convexQuad(*q)) return std::nullopt;
    return PerspectiveMap::make(out) ? std::optional(std::move(out)) : std::nullopt;
}

constexpr std::string_view kOwnStyle = "i:";
std::optional<LayerStyle> style(const Op& o)
{
    if (o.text.starts_with(kOwnStyle)) { // enregistré dans Imagine, avec ses motifs
        const auto raw = base64Decode(o.text.substr(kOwnStyle.size()));
        return raw ? decodeStyle(raw->data(), raw->size()) : std::nullopt;
    }
    const auto d = unpacked(o.text);
    return d && readableEffects(*d) ? std::optional(effectsFromDesc(*d, Context{})) : std::nullopt;
}

std::optional<FillContent> fill(const Op& o)
{
    const std::string content = parted(o.text).second;
    if (content.starts_with(kOwnStyle)) { // enregistré dans Imagine
        const auto raw = base64Decode(std::string_view(content).substr(kOwnStyle.size()));
        return raw ? decodeFill(raw->data(), raw->size()) : std::nullopt;
    }
    const auto d = unpacked(content);
    if (d && o.v[5] == 2) return namedPattern(*d);
    if (!d || (o.v[5] != 0 && !plainGradient(*d))) return std::nullopt;
    return fillFromDesc(o.v[5] != 0 ? "GdFl" : "SoCo", *d, Context{});
}

std::optional<Op> editFillOp(const FillContent& before, std::array<int, 2> from, const FillContent& after, std::array<int, 2> to)
{
    if (after.kind == FillContent::Kind::Solid) {
        const auto *was = before.inks.find(before.color), *now = after.inks.find(after.color);
        if (before.kind == after.kind && before.color == after.color && (was ? now && *was == *now : !now)) return std::nullopt;
        Context none;
        Descriptor d = fillToDesc(after, none).second;
        d.classId = "solidColorLayer";
        return Op{.kind = Op::Kind::EditFill, .text = packed(d)};
    }
    if (after.kind != FillContent::Kind::Pattern) return std::nullopt;
    Op o{.kind = Op::Kind::EditFill, .v = {1, Op::kKept, Op::kKept, Op::kKept, Op::kKept, Op::kKept}};
    if (after.patternName != before.patternName) o.text = after.patternName;
    if (after.scale != before.scale) o.v[1] = std::round(double(after.scale) * 1e6) / 1e4;
    if (after.patternAngle != before.patternAngle) o.v[2] = after.patternAngle;
    if (after.align != before.align) o.v[3] = after.align;
    const std::array<double, 2> was{before.patternX + from[0], before.patternY + from[1]}, now{after.patternX + to[0], after.patternY + to[1]};
    if (now != was) o.v[4] = now[0], o.v[5] = now[1];
    const bool changed = !o.text.empty() || std::any_of(o.v.begin() + 1, o.v.end(), [](double v) { return v != Op::kKept; });
    return changed ? std::optional(o) : std::nullopt;
}

Op newColorFillOp(const std::string& name, const std::optional<std::array<float, 3>>& rgb, const LayerOptions& options)
{
    std::string content;
    if (rgb) {
        Context none;
        FillContent fill;
        fill.color = *rgb;
        Descriptor d = fillToDesc(fill, none).second;
        d.classId = "solidColorLayer";
        content = packed(d);
    }
    return {.kind = Op::Kind::NewFill, .v = {double(options.mode), double(options.opacity), double(options.clip), 0, double(options.color), 0}, .text = joined(name, content)};
}

Op newFillOp(const std::string& name, const FillContent& given, const LayerOptions& options, bool library)
{
    using K = FillContent::Kind;
    FillContent content = given;
    std::ranges::stable_sort(content.stops, {}, &decltype(content.stops)::value_type::first); // comme gradientDesc les écrit
    std::ranges::stable_sort(content.opacity, {}, &decltype(content.opacity)::value_type::first);
    Op o{.kind = Op::Kind::NewFill, .v = {double(options.mode), double(options.opacity), double(options.clip), 0, double(options.color), double(content.kind == K::Gradient ? 1 : content.kind == K::Pattern ? 2 : 0)}};
    if (content.kind == K::Pattern) {
        if (library && !content.patternName.empty() && content.patternX == 0 && content.patternY == 0) {
            Descriptor d("patternLayer");
            d.with("Ptrn", Value::obj(std::move(Descriptor("Ptrn").with("Nm  ", Value::str(content.patternName)))));
            d.with("Scl ", Value::unit("#Prc", std::round(double(content.scale) * 1e6) / 1e4)).with("Angl", Value::unit("#Ang", content.patternAngle)).with("Algn", Value::boolean(content.align));
            o.text = joined(name, packed(d));
            return o;
        }
    } else {
        // Le descripteur de Photoshop s'il redonne le même contenu ; des encres exactes n'y tiennent pas
        Context none;
        Descriptor d = fillToDesc(content, none).second;
        d.classId = content.kind == K::Gradient ? "gradientLayer" : "solidColorLayer";
        o.text = joined(name, packed(d));
        const auto near = [](double a, double b) { return std::abs(a - b) < 1e-3; };
        const auto colors = [&](const std::array<float, 3>& a, const std::array<float, 3>& b) { return near(a[0], b[0]) && near(a[1], b[1]) && near(a[2], b[2]); };
        const auto middles = [&](const std::vector<float>& a, const std::vector<float>& b) {
            for (size_t i = 0; i < std::max(a.size(), b.size()); ++i)
                if (!near(i < a.size() ? a[i] : .5f, i < b.size() ? b[i] : .5f)) return false;
            return true;
        };
        const auto back = content.inks.all().empty() ? fill(o) : std::nullopt;
        if (back && back->kind == content.kind &&
            (content.kind == K::Solid
                 ? colors(back->color, content.color)
                 : back->style == content.style && back->reverse == content.reverse && back->dither == content.dither && back->align == content.align && back->method == content.method &&
                       near(back->angle, content.angle) && near(back->scale, content.scale) && near(back->smoothness, content.smoothness) && near(back->offsetX, content.offsetX) &&
                       near(back->offsetY, content.offsetY) && near(validGradientRatio(back->aspectRatio), validGradientRatio(content.aspectRatio)) &&
                       std::ranges::equal(back->stops, content.stops, [&](const auto& a, const auto& b) { return near(a.first, b.first) && colors(a.second, b.second); }) &&
                       (content.opacity.empty() ? std::ranges::all_of(back->opacity, [&](const auto& a) { return near(a.second, 1); })
                                                : std::ranges::equal(back->opacity, content.opacity, [&](const auto& a, const auto& b) { return near(a.first, b.first) && near(a.second, b.second); })) &&
                       middles(back->midpoints, content.midpoints) && middles(back->opacityMidpoints, content.opacityMidpoints)))
            return o;
    }
    o.text = joined(name, std::string(kOwnStyle) + base64Encode(encodeFill(content)));
    return o;
}

std::optional<FillContent> editedColor(const Op& o, std::shared_ptr<const CmykSpace> cmyk)
{
    const auto d = o.v[0] == 0 ? unpacked(o.text) : std::nullopt;
    Context c;
    c.cmyk = std::move(cmyk);
    return d ? fillFromDesc("SoCo", *d, c) : std::nullopt;
}

std::optional<CalculationInput> calculationSource(const std::string& text)
{
    using K = CalculationInput::Kind;
    if (text == "t") return CalculationInput{K::Target, 0, {}};
    if (text.size() == 2 && text[0] == 'm' && text[1] >= '0' && text[1] <= '2') return CalculationInput{K::Merged, text[1] - '0', {}};
    if (text.size() > 1 && text[0] == 'c') return CalculationInput{K::Channel, 0, text.substr(1)};
    return std::nullopt;
}

std::optional<NewText> newText(const Op& o)
{
    const auto d = unpacked(o.text);
    return d ? textOf(*d) : std::nullopt;
}

Op styleOp(const LayerStyle& s, const std::optional<GlobalLight>& light)
{
    // Un motif ne tient pas dans une étape de Photoshop, qui le cherche dans ses bibliothèques
    const auto patterned = [](const Effect& e) { return e.kind == FxKind::PatternOverlay || e.fill == FxFill::Pattern || e.texture; };
    if (std::ranges::none_of(s.items, patterned)) {
        Context c;
        Descriptor fx = effectsToDesc(s, c);
        fx.classId = "Lefx";
        if (light) fx.with("gagl", Value::unit("#Ang", light->angle)).with("globalAltitude", Value::unit("#Ang", light->altitude));
        if (const auto o = styleOp(fx))
            if (const auto back = style(*o); back && back->items.size() == s.items.size() && back->enabled == s.enabled) return *o;
    }
    Op o{.kind = Op::Kind::Style, .text = std::string(kOwnStyle) + base64Encode(encodeStyle(s))};
    if (light) o.v = {1, light->angle, 1, light->altitude};
    return o;
}

std::optional<Op> newTextOp(const TextContent& t, int width, int height, double resolution)
{
    const double k = resolution > 0 ? resolution / 72 : 1;
    if (t.text.empty() || width < 1 || height < 1 || t.m[1] != 0 || t.m[2] != 0 || !(t.m[0] > 0) || !(t.m[3] > 0)) return std::nullopt;
    const auto prc = [](double v) { return Value::unit("#Prc", v); };
    const auto flag = [](bool on) { return Value::boolean(on); };
    static constexpr const char* anti[] = {"Anno", "antiAliasSharp", "AnCr", "AnSt", "AnSm"};
    if (static_cast<size_t>(t.antialias) >= std::size(anti)) return std::nullopt;
    Descriptor style("TxtS");
    style.with("fontPostScriptName", Value::str(t.family)).with("FntN", Value::str(t.family)).with("FntS", Value::str(t.style)).with("Sz  ", Value::unit("#Pnt", t.size));
    style.with("HrzS", Value::dbl(t.hscale)).with("VrtS", Value::dbl(t.vscale)).with("syntheticBold", flag(t.has(CharStyle::FauxBold))).with("syntheticItalic", flag(t.has(CharStyle::FauxItalic)));
    style.with("autoLeading", flag(t.leading <= 0));
    if (t.leading > 0) style.with("Ldng", Value::unit("#Pnt", t.leading));
    style.with("Trck", Value::integer(t.tracking)).with("Bsln", Value::unit("#Pnt", t.baselineShift));
    style.with("Undl", t.has(CharStyle::Underline) ? flag(true) : Value::enumeration("Undl", "underlineOff"));
    style.with("strikethrough", t.has(CharStyle::Strikethrough) ? flag(true) : Value::enumeration("strikethrough", "strikethroughOff"));
    style.with("ligature", flag(t.hasFeature(CharStyle::Liga))).with("contextualLigatures", flag(t.hasFeature(CharStyle::Calt))).with("Clr ", Value::obj(colorToDesc(t.color)));
    if (t.tsume != 0) style.with("mojiZume", Value::unit("#Prc", double{t.tsume} * 100));
    // Photoshop compte les caractères en unités UTF-16
    const auto end = Value::integer(static_cast<int>(toUtf16(t.text).size()) + 1);
    Descriptor run("Txtt"), para("paragraphStyleRange"), look("paragraphStyle");
    run.with("From", Value::integer(0)).with("T   ", end).with("TxtS", Value::obj(std::move(style)));
    look.with("Algn", Value::enumeration("Alg ", t.align == TextContent::Align::Center ? "Cntr" : t.align == TextContent::Align::Right ? "Rght" : "Left"));
    if (t.autoLeading != ParaStyle::kAutoLeading) look.with("autoLeadingPercentage", Value::dbl(double{t.autoLeading} / 100));
    para.with("From", Value::integer(0)).with("T   ", end).with("paragraphStyle", Value::obj(std::move(look)));
    Descriptor d("TxLr");
    d.with("Txt ", Value::str(t.text)).with("TxtC", point("Pnt ", t.m[4] * 100 / width, t.m[5] * 100 / height, Op::Percent)).with("Ornt", Value::enumeration("Ornt", "Hrzn"));
    d.with("AntA", Value::enumeration("Annt", anti[static_cast<size_t>(t.antialias)]));
    d.with("textShape", Value::listOf({Value::obj(std::move(Descriptor("textShape").with("TEXT", Value::enumeration("TEXT", "Pnt "))))}));
    d.with("Txtt", Value::listOf({Value::obj(std::move(run))})).with("paragraphStyleRange", Value::listOf({Value::obj(std::move(para))}));
    if (t.m[0] != k || t.m[3] != k) d.with("Trnf", Value::obj(std::move(Descriptor("Trnf").with("xx", Value::dbl(t.m[0] / k)).with("xy", Value::dbl(0)).with("yx", Value::dbl(0)).with("yy", Value::dbl(t.m[3] / k)).with("tx", Value::dbl(0)).with("ty", Value::dbl(0)))));
    const auto back = textOf(d);
    if (!back) return std::nullopt;
    TextContent same = back->text;
    same.m = t.m;
    return same == t ? std::optional(Op{.kind = Op::Kind::NewText, .text = packed(d)}) : std::nullopt;
}

Op textOptionsOp(const TextOptions& t)
{
    TextStyles all;
    TextStyle& s = all.basic;
    s.chars = t.chars;
    s.chars.fields &= ~(CharPatch::Sheet | CharPatch::Alternate); // ni style nommé, ni glyphe
    s.paras.fields = t.paras.fields & ParaPatch::kSettings;
    // Les réglages choisis seuls : deux étapes pareilles s'écrivent pareil
    s.chars.value = {};
    s.chars.apply(s.chars.value);
    CharPatch chosen = s.chars;
    chosen.value = t.chars.value;
    s.chars.value = {};
    chosen.apply(s.chars.value);
    s.chars.value.openType = (CharStyle{}.openType & ~t.chars.openType) | (t.chars.value.openType & t.chars.openType); // même hors du japonais
    ParaPatch paras = s.paras;
    paras.value = t.paras.value;
    paras.apply(s.paras.value);
    return {.kind = Op::Kind::TextOptions, .v = {t.list ? double(*t.list) : -1, t.antialias ? double(*t.antialias) : -1}, .text = base64Encode(encodeTextStyles(all))};
}

std::optional<TextOptions> textOptions(const Op& o)
{
    if (o.kind != Op::Kind::TextOptions || o.v[0] < -1 || o.v[0] > double(TextContent::List::Bullet) || o.v[1] < -1 || o.v[1] > double(TextContent::AntiAlias::Windows)) return std::nullopt;
    const auto bytes = base64Decode(o.text);
    const auto styles = bytes ? decodeTextStyles(bytes->data(), bytes->size()) : std::nullopt;
    if (!styles) return std::nullopt;
    TextOptions t{styles->basic.chars, styles->basic.paras, {}, {}};
    if (o.v[0] >= 0) t.list = static_cast<TextContent::List>(static_cast<int>(o.v[0]));
    if (o.v[1] >= 0) t.antialias = static_cast<TextContent::AntiAlias>(static_cast<int>(o.v[1]));
    // Un corps écrit à la main
    if ((t.chars.fields & CharPatch::Size) && !(t.chars.value.size > 0 && t.chars.value.size < 1e5f)) return std::nullopt;
    return t.empty() ? std::nullopt : std::optional(t);
}

std::string gradientText(const GradientLook& look)
{
    Context c;
    FillContent f = look.fill;
    f.kind = FillContent::Kind::Gradient;
    const Descriptor all = fillToDesc(f, c).second;
    Descriptor own;
    if (const Value* g = all.get("Grad")) own.with("Grad", *g);
    return joined(std::to_string(look.opacity) + ";" + std::to_string(look.mode) + ";" + std::to_string(int(look.transparency)) + ";" + methodCode(look.fill.method), packed(own));
}

std::optional<GradientLook> gradientLook(const Op& o)
{
    const auto [settings, content] = parted(o.text);
    const auto s = split(settings, ';');
    auto own = unpacked(content);
    if (s.size() != 4 || !own || !plainGradient(*own)) return std::nullopt;
    const auto n = numbersFrom(s[0] + ";" + s[1] + ";" + s[2]);
    if (n.size() != 3 || !(n[0] >= 1 && n[0] <= 100) || n[1] < 0 || n[1] > static_cast<int>(BlendMode::Clear)) return std::nullopt;
    own->with("gradientsInterpolationMethod", Value::enumeration("gradientInterpolationMethodType", s[3]));
    const auto f = fillFromDesc("GdFl", *own, Context{});
    return f ? std::optional(GradientLook{*f, static_cast<int>(std::lround(n[0])), static_cast<int>(n[1]), n[2] != 0}) : std::nullopt;
}

Op pathOp(const Path& p)
{
    // L'étape de Photoshop suit la règle pair-impair : un tracé que les deux règles remplissent pareil peut la prendre
    bool own = p.rule == FillRule::NonZero;
    if (own) {
        std::array<double, 4> all{1e9, 1e9, -1e9, -1e9};
        for (const Subpath& s : p.subpaths) {
            const auto b = subpathBounds(s);
            all = {std::min(all[0], b[0]), std::min(all[1], b[1]), std::max(all[2], b[2]), std::max(all[3], b[3])};
        }
        const double w = all[2] - all[0], h = all[3] - all[1];
        if (w >= 0 && h >= 0 && w * h < 4e7 && std::max(std::abs(all[0]), std::abs(all[1])) < 1e6) {
            const Rect r{static_cast<int>(std::floor(all[0])), static_cast<int>(std::floor(all[1])), static_cast<int>(w) + 2, static_cast<int>(h) + 2};
            Path even = p;
            even.rule = FillRule::EvenOdd;
            own = pathCoverage(p, r) != pathCoverage(even, r);
        }
    }
    return {.kind = Op::Kind::SetPath, .v = {double(own)}, .text = packed(listFromPath(p))};
}

std::optional<Path> path(const Op& o)
{
    const auto d = unpacked(o.text);
    auto p = d ? pathFromList(*d) : std::nullopt;
    if (p && o.v[0] != 0) p->rule = FillRule::NonZero;
    return p;
}

std::string shownName(const std::string& name)
{
    if (!name.starts_with("$$$/")) return name;
    const size_t at = name.find('=');
    return at == std::string::npos || at + 1 == name.size() ? name : name.substr(at + 1);
}

std::string value(const LayerOptions& o)
{
    return kLayerKey + std::to_string(o.mode) + ";" + std::to_string(o.opacity) + ";" + std::to_string(int(o.clip)) + ";" + std::to_string(o.color);
}
std::optional<LayerOptions> layerOptions(const std::vector<std::string>& values)
{
    for (const std::string& v : values)
        if (const auto n = numbers({v}, kLayerKey, 4)) {
            if ((*n)[0] < 0 || (*n)[0] > static_cast<int>(BlendMode::Clear) || (*n)[1] < 0 || (*n)[1] > 100 || (*n)[3] < 0 || (*n)[3] > 11) return std::nullopt;
            return LayerOptions{static_cast<int>((*n)[0]), static_cast<int>((*n)[1]), (*n)[2] != 0, static_cast<int>((*n)[3])};
        }
    return std::nullopt;
}

Place moveTarget(const Document& doc, int i, int index)
{
    // De bas en haut : chaque calque, et la fin de chaque groupe sous son contenu (mesuré par PhotoCraft, docs/atn.md)
    struct Entry {
        int layer;
        bool end;
    };
    if (i < 0 || i >= doc.layerCount() || doc.layer(i).background || doc.layer(i).group) return {};
    std::vector<Entry> rows;
    for (int k = 0; k < doc.layerCount(); ++k) {
        for (int g = doc.layerCount() - 1; g > k; --g)
            if (doc.layer(g).group && doc.subtreeStart(g) == k) rows.push_back({g, true});
        if (doc.layer(k).group && doc.subtreeStart(k) == k) rows.push_back({k, true}); // groupe vide
        rows.push_back({k, false});
    }
    const int first = doc.hasBackground() ? 0 : 1;
    if (index < 0 || (index == 0 && first == 0)) return {};
    const int to = std::max(index - first, 0);
    if (to > static_cast<int>(rows.size())) return {};
    if (to == static_cast<int>(rows.size())) return {doc.layerCount() - 1, 0};
    // Juste au-dessous de l'élément de ce rang : sous un groupe, c'est en haut de son contenu
    const Entry e = rows[static_cast<size_t>(to)];
    if (!e.end && e.layer == i) return {i, doc.depth(i)};
    int at = e.end ? doc.subtreeStart(e.layer) : e.layer;
    if (at > i) --at;
    return {at, doc.depth(e.layer) + (!e.end && doc.layer(e.layer).group ? 1 : 0)};
}

int moveRank(const Document& doc, int i, Place to)
{
    for (int index = 0; index <= 2 * doc.layerCount() + 1; ++index)
        if (const Place p = moveTarget(doc, i, index); p.at == to.at && p.depth == to.depth) return index;
    return -1;
}

Sized resolve(const ImageSize& s, int width, int height, double resolution)
{
    Sized out{width, height, s.resolution > 0 ? s.resolution : resolution};
    if (!s.method) return out;
    double kx = 1, ky = 1;
    if (s.width <= 0 && s.height <= 0) kx = ky = s.resolution > 0 && resolution > 0 ? s.resolution / resolution : 1; // même taille d'impression
    else {
        const double unit = s.points ? out.resolution / 72 : 1; // une taille d'impression, à la résolution demandée
        const double wx = s.percent ? s.width / 100 : s.width * unit / width, wy = s.percent ? s.height / 100 : s.height * unit / height;
        kx = s.width > 0 ? wx : wy;
        ky = s.height > 0 ? wy : wx;
    }
    const auto side = [](double v) { return static_cast<int>(std::clamp(std::round(v), 1.0, double(kMaxSide))); };
    out.width = side(width * kx);
    out.height = side(height * ky);
    return out;
}

Rect resolve(const CanvasSize& s, int width, int height, double resolution)
{
    const auto side = [&](double v, bool has, int now) {
        if (!has) return now;
        const double px = s.percent ? now * v / 100 : s.points ? v * resolution / 72 : v;
        return static_cast<int>(std::clamp(std::round(s.relative ? now + px : px), 1.0, double(kMaxSide)));
    };
    const int w = side(s.width, s.hasWidth, width), h = side(s.height, s.hasHeight, height);
    const auto start = [](int anchor, int now, int next) { return anchor < 0 ? 0 : anchor > 0 ? now - next : (now - next) / 2; }; // un demi-pixel tombe vers zéro (PhotoCraft #14536)
    return {start(s.anchorX, width, w), start(s.anchorY, height, h), w, h};
}

std::optional<ActionPlace> called(const std::vector<ActionSet>& sets, const std::string& target, const std::string& from)
{
    const auto [name, where] = parted(target);
    const auto rank = rankOf(name), setRank = rankOf(where);
    std::optional<ActionPlace> found, own;
    int matches = 0;
    for (size_t s = 0; s < sets.size(); ++s) {
        if (setRank ? s + 1 != *setRank : !where.empty() && sets[s].name != where) continue;
        const auto& actions = sets[s].actions;
        if (rank) return *rank <= actions.size() ? std::optional(ActionPlace{s, *rank - 1}) : std::nullopt; // l'ensemble est toujours dit
        const auto a = std::ranges::find(actions, name, &Action::name); // la première de l'ensemble
        if (a == actions.end()) continue;
        const ActionPlace at{s, static_cast<size_t>(a - actions.begin())};
        if (!found) found = at;
        if (where.empty() && sets[s].name == from) own = at;
        ++matches;
    }
    return own ? own : matches == 1 ? found : std::nullopt;
}

Op conditionalOp(const Conditional& c) { return {.kind = Op::Kind::Conditional, .text = c.condition + '\x1e' + c.then + '\x1e' + c.otherwise}; }

std::optional<Conditional> conditional(const Op& o)
{
    if (o.kind != Op::Kind::Conditional) return std::nullopt;
    const auto f = split(o.text, '\x1e');
    if (f.size() != 3) return std::nullopt;
    return Conditional{std::string(f[0]), std::string(f[1]), std::string(f[2])};
}

bool holds(std::string_view c, const Document* doc, bool unsaved)
{
    if (!doc || c == "always") return c == "always";
    const int w = doc->width(), h = doc->height();
    if (c == "isOpen") return true;
    if (c == "landscape") return w > h;
    if (c == "square") return w == h;
    if (c == "portrait") return h > w;
    static constexpr std::pair<std::string_view, ColorMode> modes[] = {{"modeIsRGB", ColorMode::Rgb}, {"modeIsCMYK", ColorMode::Cmyk}, {"modeIsGrayscale", ColorMode::Grayscale},
                                                                       {"modeIsLab", ColorMode::Lab}, {"modeIsBitmap", ColorMode::Bitmap}, {"modeIsIndexed", ColorMode::Indexed},
                                                                       {"modeIsDuotone", ColorMode::Duotone}, {"modeIsMultichannel", ColorMode::Multichannel}};
    for (const auto& [name, mode] : modes)
        if (c == name) return doc->color.format.mode == mode;
    if (c == "depth8") return doc->color.format.sample == SampleType::U8;
    if (c == "depth16") return doc->color.format.sample == SampleType::U16;
    if (c == "depth32") return doc->color.format.sample == SampleType::F32;
    if (c == "unsaved") return unsaved;
    if (c == "hasSelection") return doc->hasSelection();
    if (c == "hasLayers") return std::ranges::any_of(doc->layers(), [](const Layer& l) { return !l.background; }); // autre chose que le seul Arrière-plan
    if (c == "hasAlphaChannels") return std::ranges::any_of(doc->channels, [](const AlphaChannel& a) { return !a.quickMask; });
    const Layer* l = doc->activeLayer();
    if (!l) return false;
    if (c == "isBackground") return l->background;
    if (c == "isPixelLayer") return l->hasPixels() && !l->text && !l->smart && !l->video && !l->background;
    if (c == "isAdjustmentLayer") return l->isAdjustment();
    if (c == "isShapeLayer") return l->shape;
    if (c == "isTypeLayer") return l->text != nullptr;
    if (c == "isSmartObject") return l->smart != nullptr;
    if (c == "isLayerGroup") return l->group && !l->frame;
    if (c == "isLocked") return l->locks != 0 || l->background;
    if (c == "isVisible") return l->visible;
    if (c == "hasPixelMask") return l->mask.has_value();
    if (c == "hasVectorMask") return l->vmask && !l->shape && !l->frame; // non la forme elle-même
    if (c == "hasEffects") return l->style && !l->style->items.empty();
    return false;
}

Op webOp(const WebExport& w)
{
    const web::Settings& s = w.settings;
    const auto rgb = [](const Rgb8& c) { return c[0] * 65536.0 + c[1] * 256.0 + c[2]; };
    std::vector<double> n{double(s.format), double(s.table), double(s.colors), double(s.dither), double(s.ditherAmount), double(s.transparency), double(s.transparencyDither),
                          double(s.transparencyAmount), s.matte ? rgb(*s.matte) : -1.0, double(s.interlaced), double(s.webSnap), double(s.lossy), double(s.quality), double(s.lossless),
                          double(s.progressive), double(s.optimized), double(s.embedIcc), double(s.metadata), double(s.convertToSrgb), double(w.width), double(w.height), double(w.resample),
                          double(w.slices), double(w.html)};
    for (const auto& [from, to] : w.shifted) n.push_back(rgb(from)), n.push_back(rgb(to));
    std::string text;
    for (const double x : n) text += (text.empty() ? "" : ";") + numberText(x);
    return {.kind = Op::Kind::WebFile, .v = {double(w.folder)}, .text = joined(w.path, text)};
}

std::optional<WebExport> webExport(const Op& o)
{
    if (o.kind != Op::Kind::WebFile) return std::nullopt;
    const auto [path, settings] = parted(o.text);
    const std::vector<double> n = numbersFrom(settings);
    constexpr size_t kFields = 24;
    if (n.size() < kFields || n.size() % 2 || n.size() > kFields + 512 || !std::ranges::all_of(n, [](double x) { return x >= -1 && x <= 0xffffff; })) return std::nullopt;
    const auto rgb = [](double x) { const auto c = static_cast<uint32_t>(std::max(x, 0.0)); return Rgb8{static_cast<uint8_t>(c >> 16), static_cast<uint8_t>(c >> 8), static_cast<uint8_t>(c)}; };
    const auto at = [&n](size_t i, int from, int to) { return static_cast<int>(std::clamp(n[i], double(from), double(to))); };
    WebExport w{.path = path, .folder = o.v[0] != 0};
    web::Settings& s = w.settings;
    s.format = static_cast<web::Format>(at(0, 0, static_cast<int>(web::Format::Wbmp)));
    s.table = static_cast<web::Table>(at(1, 0, static_cast<int>(web::Table::Grayscale)));
    s.colors = at(2, 2, 256);
    s.dither = static_cast<DitherKind>(at(3, 0, 3));
    s.ditherAmount = at(4, 0, 100);
    s.transparency = at(5, 0, 1);
    s.transparencyDither = static_cast<DitherKind>(at(6, 0, 3));
    s.transparencyAmount = at(7, 0, 100);
    if (n[8] >= 0) s.matte = rgb(n[8]);
    s.interlaced = at(9, 0, 1);
    s.webSnap = at(10, 0, 100);
    s.lossy = at(11, 0, 100);
    s.quality = at(12, 0, 100);
    s.lossless = at(13, 0, 1);
    s.progressive = at(14, 0, 1);
    s.optimized = at(15, 0, 1);
    s.embedIcc = at(16, 0, 1);
    s.metadata = static_cast<web::Metadata>(at(17, 0, static_cast<int>(web::Metadata::All)));
    s.convertToSrgb = at(18, 0, 1);
    w.width = at(19, 0, kMaxDocumentSide), w.height = at(20, 0, kMaxDocumentSide), w.resample = at(21, 0, 4), w.slices = at(22, -1, 2);
    w.html = at(23, 0, 1);
    for (size_t k = kFields; k < n.size(); k += 2) w.shifted.emplace_back(rgb(n[k]), rgb(n[k + 1]));
    return w;
}

namespace {
// Une action qu'appelle une étape Exécuter, Traitement par lots ou une condition (PhotoCraft actions.rename, called_actions)
struct Call {
    Op op;
    std::string target; // « action, ensemble », comme le texte d'un Op::Play
    bool otherwise = false; // la branche « sinon » d'une condition
};
std::vector<Call> callsOf(const ActionStep& s)
{
    auto o = s.command == kActionPhotoshopStep || s.command == "file.automate.batch" ? op(s.values) : std::nullopt;
    if (!o) return {};
    if (o->kind == Op::Kind::Play) return {{*o, o->text}};
    if (const auto b = batch(*o)) return {{*o, joined(b->action, b->set)}};
    std::vector<Call> out;
    if (const auto c = conditional(*o)) {
        if (!c->then.empty()) out.push_back({*o, c->then});
        if (!c->otherwise.empty()) out.push_back({*o, c->otherwise, true});
    }
    return out;
}

void retarget(ActionStep& s, const Call& call, const std::string& name, const std::string& set)
{
    Op o = call.op;
    if (auto b = batch(o)) {
        b->action = name, b->set = set;
        o = batchOp(*b);
    } else if (auto c = conditional(o)) {
        (call.otherwise ? c->otherwise : c->then) = joined(name, set);
        o = conditionalOp(*c);
    } else o.text = joined(name, set);
    s.values = {value(o)};
    s.photoshop.clear(); // l'évènement d'origine garde l'ancien nom
}

// Les étapes qui jouent une action de reached, avant que rename ne change son nom ; follow les réécrit après
template <class Reached, class Rename, class Follow> void renamed(std::vector<ActionSet>& sets, const Reached& reached, const Rename& rename, const Follow& follow)
{
    std::vector<std::pair<ActionStep*, size_t>> calls; // et le rang de l'appel dans l'étape
    for (ActionSet& s : sets)
        for (Action& a : s.actions)
            for (ActionStep& step : a.steps)
                for (size_t k = 0; const Call& call : callsOf(step)) {
                    if (const auto to = called(sets, call.target, s.name); to && reached(*to)) calls.emplace_back(&step, k);
                    ++k;
                }
    rename();
    for (const auto& [step, k] : calls) {
        const Call call = callsOf(*step)[k];
        const auto [name, set] = parted(call.target);
        follow(*step, call, name, set);
    }
}
} // namespace

void renameAction(std::vector<ActionSet>& sets, ActionPlace at, const std::string& name)
{
    std::string& now = sets[at.set].actions[at.action].name;
    if (now == name) return;
    renamed(sets, [&](ActionPlace to) { return to == at; }, [&] { now = name; },
            [&](ActionStep& step, const Call& call, const std::string& action, const std::string& set) {
                if (!rankOf(action)) retarget(step, call, name, set);
            });
}

void renameSet(std::vector<ActionSet>& sets, size_t set, const std::string& name)
{
    std::string& now = sets[set].name;
    if (now == name) return;
    renamed(sets, [&](ActionPlace to) { return to.set == set; }, [&] { now = name; },
            [&](ActionStep& step, const Call& call, const std::string& action, const std::string& where) {
                if (!where.empty() && !rankOf(where)) retarget(step, call, action, name);
            });
}

CarriedAction carried(const std::vector<ActionSet>& sets, ActionPlace at)
{
    std::vector<ActionPlace> reached;
    const auto packed = [&](ActionPlace from) {
        Action a = sets[from.set].actions[from.action];
        for (ActionStep& step : a.steps)
            for (size_t k = 0; k < callsOf(step).size(); ++k) {
                const Call call = callsOf(step)[k]; // relu : le premier appel peut venir de changer
                if (const auto to = called(sets, call.target, sets[from.set].name)) {
                    if (std::ranges::find(reached, *to) == reached.end()) reached.push_back(*to);
                    // Un rang du panneau ne dit rien ailleurs : le nom le remplace
                    const auto [name, where] = parted(call.target);
                    if (const std::string& set = sets[to->set].name; rankOf(name) || rankOf(where) || (!set.empty() && where != set))
                        retarget(step, call, rankOf(name) ? sets[to->set].actions[to->action].name : name, set);
                }
            }
        return a;
    };
    CarriedAction out{packed(at), {}};
    std::vector<size_t> from; // l'ensemble de chacun de library
    for (size_t k = 0; k < reached.size(); ++k) {
        const ActionPlace place = reached[k]; // packed en ajoute
        auto s = std::ranges::find(from, place.set);
        if (s == from.end()) {
            from.push_back(place.set);
            out.library.push_back({sets[place.set].name, {}});
            s = from.end() - 1;
        }
        const auto rank = s - from.begin();
        out.library[static_cast<size_t>(rank)].actions.push_back(packed(place));
    }
    return out;
}

} // namespace img::atn

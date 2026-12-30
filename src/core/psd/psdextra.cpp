#include "psdmap.h"

#include "../exif.h"
#include "../imagefile.h"
#include "../layercomps.h"
#include "../pathsymmetry.h"
#include "../slices.h"
#include "../translate.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>

// Ressources et blocs qui décrivent le document entier (PhotoCraft : annotations_map, comps_map, duotone_map, guides_map,
// slices_map et la partie ressources de psd_export).
namespace img::psd {

namespace {

constexpr Rgba8 kGuideColor{0x4a, 0xff, 0xff, 255}; // couleur d'un repère sans couleur propre, dans la ressource 1092

// Faites d'après le document, ou sans objet une fois le fichier ouvert : pas gardées.
constexpr uint16_t kRebuilt[] = {1005, 1006, 1007, 1022, 1024, 1025, 1026, 1032, 1033, 1036, 1037, 1039, 1045, 1046, 1047, 1049, 1053, 1057, 1060, 1067, 1069, 1077};
constexpr uint16_t kScale = 1074, kCount = 1080, kComps = 1065, kSlices = 1050, kGuides = 1092, kGuideIds = 1097, kClipping = 2999;

uint8_t byteOf(float v) { return static_cast<uint8_t>(std::lround(std::clamp(v, 0.f, 1.f) * 255)); }

Rect rectFrom(int64_t x0, int64_t y0, int64_t x1, int64_t y1)
{
    constexpr int64_t kFar = 1 << 28; // au-delà, les calculs sur des int débordent
    x0 = std::clamp(x0, -kFar, kFar), y0 = std::clamp(y0, -kFar, kFar);
    x1 = std::clamp(x1, x0, kFar), y1 = std::clamp(y1, y0, kFar);
    return {static_cast<int>(x0), static_cast<int>(y0), static_cast<int>(x1 - x0), static_cast<int>(y1 - y0)};
}

// ---------------------------------------------------------------- repères

std::vector<Guide> parseGuides(View data)
{
    std::vector<Guide> out;
    if (data.size() < 16) return out;
    Reader r(data.subspan(12));
    for (uint32_t n = r.u32(); n > 0 && r.remaining() >= 5; --n) {
        Guide g;
        g.position = r.i32() / 32.0;
        g.vertical = r.u8() != 1;
        out.push_back(g);
    }
    return out;
}

// Repères avec leur couleur (ressource 1092, version 2)
std::optional<std::vector<Guide>> parseColoredGuides(View data)
{
    if (data.size() < 16) return std::nullopt;
    Reader r(data);
    if (r.u32() != 2) return std::nullopt;
    r.skip(8);
    const uint32_t n = r.u32();
    if (n > r.remaining() / 9) return std::nullopt;
    std::vector<Guide> out;
    for (uint32_t i = 0; i < n; ++i) {
        Guide g;
        g.position = r.i32() / 32.0;
        g.vertical = r.u8() != 1;
        r.skip(1);
        const View c = r.bytes(3);
        g.color = Rgba8{c[0], c[1], c[2], 255};
        out.push_back(g);
    }
    return out;
}

// Les mêmes repères, dans un ordre quelconque
bool sameGuides(const std::vector<Guide>& stored, const std::vector<Guide>& now)
{
    using Key = std::array<int64_t, 5>;
    const auto keys = [](const std::vector<Guide>& list) {
        std::vector<Key> k;
        for (const Guide& g : list) {
            const Rgba8 c = g.color.value_or(kGuideColor);
            k.push_back({std::llround(g.position * 32), g.vertical, c.r, c.g, c.b});
        }
        std::sort(k.begin(), k.end());
        return k;
    };
    return keys(stored) == keys(now);
}

// ---------------------------------------------------------------- annotations

constexpr size_t kMaxNotes = 4096, kMaxNoteBytes = 16 << 20;

std::string latin1(View v)
{
    std::vector<uint16_t> u(v.begin(), v.end());
    return fromUtf16(u);
}

Bytes toLatin1(const std::string& s)
{
    Bytes out;
    for (const uint16_t u : toUtf16(s)) {
        if (out.size() == 255) break;
        if (u >= 0xdc00 && u < 0xe000) continue; // seconde moitié d'un caractère
        out.push_back(u < 256 ? static_cast<uint8_t>(u) : '?');
    }
    return out;
}

View pairedPascal(Reader& r)
{
    const size_t n = r.u8();
    const View v = r.bytes(n);
    if ((n + 1) % 2) r.skip(1);
    return v;
}

void putPairedPascal(Writer& w, const Bytes& s)
{
    w.u8(static_cast<uint8_t>(s.size()));
    w.bytes(s);
    if ((s.size() + 1) % 2) w.u8(0);
}

// Les notes de texte ; les autres sortes (sons) vont telles quelles dans others.
std::optional<std::vector<Note>> parseNotes(View data, const CmykSpace* cmyk, std::vector<Bytes>* others = nullptr)
{
    if (data.size() > kMaxNoteBytes) return std::nullopt;
    std::vector<Note> out;
    try {
        Reader r(data);
        r.skip(4);
        const uint32_t n = r.u32();
        if (n > kMaxNotes) return std::nullopt;
        for (uint32_t i = 0; i < n; ++i) {
            const View head = r.rest();
            const uint32_t size = r.u32();
            if (size < 8) return std::nullopt;
            r.skip(size - 4);
            const View raw = head.first(size);
            Reader q(raw);
            q.skip(4);
            if (q.tag() != "txtA") {
                if (others) others->emplace_back(raw.begin(), raw.end());
                continue;
            }
            q.skip(4); // ouverte, drapeaux, blocs facultatifs
            Note note;
            const int top = q.i32(), left = q.i32();
            note.position = {static_cast<float>(left), static_cast<float>(top)};
            q.skip(8 + 16); // fin de l'icône, fenêtre
            const int space = q.u16();
            std::array<uint16_t, 4> c;
            for (uint16_t& v : c) v = q.u16();
            const Rgb rgb = legacyColor(space, c, cmyk).value_or(Rgb{c[0] / 65535.f, c[1] / 65535.f, c[2] / 65535.f});
            note.color = {byteOf(rgb[0]), byteOf(rgb[1]), byteOf(rgb[2]), 255};
            note.author = latin1(pairedPascal(q));
            pairedPascal(q); // nom
            pairedPascal(q); // date
            q.skip(8);
            const View text = q.bytes(q.u32());
            std::string s;
            if (text.size() >= 2 && text[0] == 0xfe && text[1] == 0xff) {
                std::vector<uint16_t> u;
                for (size_t k = 2; k + 1 < text.size(); k += 2) u.push_back(static_cast<uint16_t>(text[k] << 8 | text[k + 1]));
                s = fromUtf16(u);
            } else {
                s = latin1(text);
            }
            for (size_t k = 0; k < s.size(); ++k) {
                if (s[k] != '\r') note.text += s[k];
                else if (k + 1 >= s.size() || s[k + 1] != '\n') note.text += '\n';
            }
            out.push_back(std::move(note));
        }
    } catch (const PsdError&) {
        return std::nullopt;
    }
    return out;
}

Bytes writeNotes(const std::vector<Note>& notes, const std::vector<Bytes>& others)
{
    Writer w;
    w.u16(2);
    w.u16(1);
    w.u32(static_cast<uint32_t>(notes.size() + others.size()));
    for (const Note& n : notes) {
        const size_t from = w.out.size();
        w.u32(0);
        w.tag("txtA");
        w.u8(0);
        w.u8(0x1c);
        w.u16(1);
        const int x = static_cast<int>(std::lround(n.position.x)), y = static_cast<int>(std::lround(n.position.y));
        for (const int v : {y, x, y + 20, x + 16, y + 20, x + 20, y + 160, x + 260}) w.i32(v);
        w.u16(0);
        for (const uint8_t c : {n.color.r, n.color.g, n.color.b}) w.u16(static_cast<uint16_t>(c * 257));
        w.u16(0);
        putPairedPascal(w, toLatin1(n.author));
        putPairedPascal(w, {});
        putPairedPascal(w, {});
        Writer text;
        text.u16(0xfeff);
        for (const uint16_t u : toUtf16(n.text)) text.u16(u == '\n' ? '\r' : u);
        w.u32(static_cast<uint32_t>(text.out.size() + 12));
        w.tag("txtC");
        w.u32(static_cast<uint32_t>(text.out.size()));
        w.bytes(text.out);
        const size_t size = w.out.size() - from;
        for (size_t i = 0; i < 4; ++i) w.out[from + i] = static_cast<uint8_t>(size >> (24 - 8 * i));
    }
    for (const Bytes& b : others) w.bytes(b);
    return std::move(w.out);
}

bool sameNotes(const std::vector<Note>& a, const std::vector<Note>& b)
{
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const Note& p, const Note& q) {
        return p.author == q.author && p.color == q.color && p.text == q.text && std::lround(p.position.x) == std::lround(q.position.x) &&
               std::lround(p.position.y) == std::lround(q.position.y);
    });
}

// ---------------------------------------------------------------- comptage et échelle

std::optional<std::vector<CountGroup>> parseCounts(View data)
{
    const auto d = versionedPrefix(data);
    if (!d || d->classId != "Cnt ") return std::nullopt;
    const std::vector<Value>* list = d->list("countGroupList");
    if (!list) return std::nullopt;
    std::vector<CountGroup> out;
    for (const Value& v : *list) {
        const Descriptor* g = v.desc();
        const std::vector<Value>* points = g ? g->list("countObjectList") : nullptr;
        if (!points) return std::nullopt;
        CountGroup c;
        const auto channel = [&](const char* key) { return static_cast<uint8_t>(std::clamp(g->number(key, 0), 0.0, 255.0)); };
        c.color = {channel("Rd  "), channel("Grn "), channel("Bl  "), 255};
        c.name = g->text("Nm  ").value_or("");
        c.markerSize = static_cast<int>(std::clamp(g->number("Rds ", 2), 1.0, 10.0));
        c.labelSize = static_cast<int>(std::clamp(g->number("fontSize", 8), 8.0, 72.0));
        c.visible = g->flag("Vsbl", true);
        for (const Value& p : *points)
            if (const Descriptor* o = p.desc()) {
                const double x = o->number("X   ", 0), y = o->number("Y   ", 0);
                if (std::isfinite(x) && std::isfinite(y)) c.points.push_back({static_cast<float>(x), static_cast<float>(y)});
            }
        out.push_back(std::move(c));
    }
    return out;
}

Bytes writeCounts(const std::vector<CountGroup>& groups)
{
    std::vector<Value> list;
    for (const CountGroup& g : groups) {
        std::vector<Value> points;
        for (const PointF& p : g.points)
            if (std::isfinite(p.x) && std::isfinite(p.y))
                points.push_back(Value::obj(Descriptor("countObject").with("X   ", Value::dbl(p.x)).with("Y   ", Value::dbl(p.y))));
        Descriptor d("countGroup");
        d.with("Rd  ", Value::integer(g.color.r)).with("Grn ", Value::integer(g.color.g)).with("Bl  ", Value::integer(g.color.b));
        d.with("Nm  ", Value::str(g.name)).with("Rds ", Value::integer(std::clamp(g.markerSize, 1, 10)));
        d.with("fontSize", Value::integer(std::clamp(g.labelSize, 8, 72))).with("Vsbl", Value::boolean(g.visible));
        d.with("countObjectList", Value::listOf(std::move(points)));
        list.push_back(Value::obj(std::move(d)));
    }
    return versionedBytes(Descriptor("Cnt ").with("Vrsn", Value::integer(1)).with("countGroupList", Value::listOf(std::move(list))));
}

std::optional<MeasurementScale> parseScale(View data)
{
    const auto d = versionedPrefix(data);
    if (!d) return std::nullopt;
    const auto find = [&](std::initializer_list<const char*> keys) -> const Value* {
        for (const char* k : keys) {
            if (const Value* v = d->get(k)) return v;
            for (const auto& [key, v] : d->items)
                if (const Descriptor* inner = v.desc())
                    if (const Value* w = inner->get(k)) return w;
        }
        return nullptr;
    };
    const Value *pixels = find({"pixelLength", "PxlL"}), *logical = find({"logicalLength", "LglL"}), *units = find({"logicalUnits", "LglU"});
    if (!pixels || !logical || !pixels->isNumber() || !logical->isNumber()) return std::nullopt;
    MeasurementScale s;
    const auto number = [](const Value& v) { return v.type == Value::Type::Large ? static_cast<double>(v.large) : v.number; };
    s.pixelLength = number(*pixels);
    s.logicalLength = number(*logical);
    if (!std::isfinite(s.pixelLength) || !std::isfinite(s.logicalLength) || s.pixelLength <= 0) return std::nullopt;
    if (units && units->type == Value::Type::Text) s.units = units->text;
    return s;
}

Bytes writeScale(const MeasurementScale& s)
{
    Bytes b = versionedBytes(Descriptor().with("pixelLength", Value::dbl(s.pixelLength)).with("logicalLength", Value::dbl(s.logicalLength)).with("logicalUnits", Value::str(s.units)));
    if (b.size() % 2) b.push_back(0);
    return b;
}

// ---------------------------------------------------------------- compositions de calques

struct CompSetting {
    std::vector<uint32_t> comps;
    std::optional<bool> visible;
    std::optional<std::pair<int64_t, int64_t>> offset;
};

struct MetaItem {
    std::string sig = "8BIM", key;
    uint32_t flags = 0;
    Bytes data;
};

std::vector<MetaItem> parseMeta(View data)
{
    std::vector<MetaItem> out;
    try {
        Reader r(data);
        for (uint32_t n = static_cast<uint32_t>(r.count(r.u32(), 16)); n > 0; --n) {
            MetaItem m;
            m.sig = r.tag();
            m.key = r.tag();
            m.flags = r.u32();
            const View v = r.bytes(r.u32());
            m.data.assign(v.begin(), v.end());
            out.push_back(std::move(m));
        }
    } catch (const PsdError&) {
        out.clear();
    }
    return out;
}

Bytes writeMeta(const std::vector<MetaItem>& items)
{
    Writer w;
    w.u32(static_cast<uint32_t>(items.size()));
    for (const MetaItem& m : items) {
        w.tag(m.sig);
        w.tag(m.key);
        w.u32(m.flags);
        w.u32(static_cast<uint32_t>(m.data.size()));
        w.bytes(m.data);
    }
    return std::move(w.out);
}

std::vector<CompSetting> compSettings(const Layer& l)
{
    std::vector<CompSetting> out;
    const Block* b = l.psd ? findBlock(l.psd->blocks, "shmd") : nullptr;
    if (!b) return out;
    for (const MetaItem& m : parseMeta(*b->data)) {
        if (m.key != "cmls") continue;
        const auto d = versionedPrefix(m.data);
        const std::vector<Value>* list = d ? d->list("layerSettings") : nullptr;
        if (!list) return out;
        for (const Value& v : *list) {
            const Descriptor* s = v.desc();
            if (!s) continue;
            CompSetting c;
            if (const std::vector<Value>* ids = s->list("compList"))
                for (const Value& id : *ids)
                    if (id.type == Value::Type::Integer) c.comps.push_back(static_cast<uint32_t>(static_cast<int64_t>(id.number)));
            if (const Value* e = s->get("enab"); e && e->type == Value::Type::Boolean) c.visible = e->number != 0;
            if (const Descriptor* o = s->obj("Ofst"))
                if (const auto x = o->number("Hrzn"), y = o->number("Vrtc"); x && y && std::abs(*x) < 1e9 && std::abs(*y) < 1e9)
                    c.offset = std::pair(std::llround(*x), std::llround(*y));
            out.push_back(std::move(c));
        }
        break;
    }
    return out;
}

LayerComps parseComps(View resource, const Document& doc)
{
    LayerComps out;
    const auto d = versionedPrefix(resource);
    if (!d) return out;
    std::unordered_map<uint32_t, size_t> at;
    if (const std::vector<Value>* list = d->list("list"))
        for (const Value& v : *list) {
            const Descriptor* c = v.desc();
            const auto id = c ? c->number("compID") : std::nullopt;
            if (!id) continue;
            LayerComp comp;
            comp.id = static_cast<uint32_t>(static_cast<int64_t>(*id));
            comp.name = c->text("Nm  ").value_or("");
            comp.comment = c->text("comment").value_or("");
            const auto info = static_cast<int64_t>(c->number("capturedInfo", 0));
            comp.visibility = info & 1;
            comp.position = info & 2;
            comp.appearance = info & 4;
            if (comp.id == 0) continue; // réservé au dernier état du document
            at.emplace(comp.id, out.list.size());
            out.list.push_back(std::move(comp));
        }
    if (const auto id = d->number("lastAppliedComp"); id && at.contains(static_cast<uint32_t>(static_cast<int64_t>(*id))))
        out.lastApplied = static_cast<uint32_t>(static_cast<int64_t>(*id));
    LayerComp last;
    last.appearance = false;
    for (const Layer& l : doc.layers()) {
        const auto here = compPosition(l);
        bool inherited = true;
        for (const CompSetting& s : compSettings(l)) {
            const bool resolved = s.visible.value_or(inherited);
            if (std::any_of(s.comps.begin(), s.comps.end(), [](uint32_t id) { return id != 0; })) inherited = resolved;
            std::optional<std::pair<int, int>> position;
            if (here && s.offset) {
                const int64_t x = here->first + s.offset->first, y = here->second + s.offset->second;
                if (std::abs(x) < INT32_MAX && std::abs(y) < INT32_MAX) position = std::pair(static_cast<int>(x), static_cast<int>(y));
            }
            for (const uint32_t id : s.comps) {
                const auto k = at.find(id);
                if (id && k == at.end()) continue;
                LayerComp& c = id ? out.list[k->second] : last;
                const std::optional<bool> visible = id && c.visibility ? std::optional(resolved) : s.visible;
                if (visible || s.offset) c.states.push_back({l.uid, visible, position, std::nullopt});
            }
        }
    }
    if (!last.states.empty()) out.lastState = std::move(last);
    return out;
}

Bytes writeComps(const Document& doc)
{
    const LayerComps& comps = doc.comps;
    std::vector<Value> list;
    for (const LayerComp& c : comps.list) {
        Descriptor d("Comp");
        d.with("Nm  ", Value::str(c.name));
        if (!c.comment.empty()) d.with("comment", Value::str(c.comment));
        d.with("compID", Value::integer(static_cast<int32_t>(c.id)));
        d.with("capturedInfo", Value::integer((c.visibility ? 1 : 0) | (c.position ? 2 : 0) | (c.appearance ? 4 : 0)));
        list.push_back(Value::obj(std::move(d)));
    }
    Descriptor d("CompList");
    d.with("list", Value::listOf(std::move(list)));
    if (const uint32_t marked = markedForFile(doc)) d.with("lastAppliedComp", Value::integer(static_cast<int32_t>(marked)));
    return versionedBytes(d);
}

// ---------------------------------------------------------------- tranches

constexpr uint16_t kOldSamplers = 1038, kSamplers = 1073;
// Indices du panneau Informations. Les codes inconnus restent dans la ressource d'origine.
constexpr int kSamplerCodes[]{-1, -2, 8, 0, -3, 1, 2, 7, -4, -5};
struct ColorSample {
    std::array<int, 3> display{};
    float x = 0, y = 0;
    int16_t space = -1, depth = 1;
};
using Samples = std::vector<ColorSample>;

// Le point tel que la ressource le garde : son mode seul, l'échelle n'y a pas de place connue
std::array<int, 3> samplerInPsd(const std::array<int, 3>& point) { return {point[0], point[1], point[2] % Document::kSamplerRange}; }

std::optional<Samples> parseSamplers(View data)
{
    try {
        Reader r(data);
        const auto version = r.u32(), n = r.u32();
        if (version < 1 || version > 3 || n > 10) return {};
        Samples result;
        for (uint32_t i = 0; i < n; ++i) {
            const auto format = version == 3 ? r.u32() : version;
            if (format != 1 && format != 2) return {};
            ColorSample sample;
            sample.y = format == 1 ? r.i32() / 16.f : r.f32();
            sample.x = format == 1 ? r.i32() / 16.f : r.f32();
            if (!(std::abs(sample.x) <= (1 << 28) && std::abs(sample.y) <= (1 << 28))) return {};
            sample.space = r.i16();
            if (version >= 2) sample.depth = r.i16();
            const auto* at = std::find(std::begin(kSamplerCodes), std::end(kSamplerCodes), sample.space);
            sample.display = {int(std::floor(sample.x)), int(std::floor(sample.y)), at == std::end(kSamplerCodes) ? 0 : int(at - kSamplerCodes)};
            result.push_back(sample);
        }
        return result;
    } catch (const PsdError&) {
        return {};
    }
}

Bytes writeSamplers(const Document& doc, const Samples& old)
{
    Writer w;
    w.u32(3);
    w.u32(uint32_t(doc.samplers.size()));
    for (size_t i = 0; i < doc.samplers.size(); ++i) {
        const auto point = samplerInPsd(doc.samplers[i]);
        const auto match = std::find_if(old.begin(), old.end(), [&](const auto& s) { return s.display == point; });
        const ColorSample* prior = match != old.end() ? &*match : i < old.size() ? &old[i] : nullptr;
        w.u32(2);
        w.f32(prior && prior->display[1] == point[1] ? prior->y : float(point[1]));
        w.f32(prior && prior->display[0] == point[0] ? prior->x : float(point[0]));
        w.i16(prior && prior->display[2] == point[2] ? prior->space : (point[2] >= 0 && point[2] < int(std::size(kSamplerCodes)) ? kSamplerCodes[point[2]] : -1));
        w.i16(prior ? prior->depth : 1);
    }
    return std::move(w.out);
}

struct SliceList {
    std::unordered_map<uint32_t, uint32_t> groups;
    std::optional<std::array<int32_t, 4>> bounds;
    std::string base; // nom du groupe
    std::vector<Slice> list;
};

uint32_t sliceNumber(const Descriptor& d, const char* key) { return static_cast<uint32_t>(std::clamp(d.number(key, 0), 0.0, 4294967295.0)); }

Slice sliceFromDesc(const Descriptor& d, const std::unordered_map<uint32_t, uint64_t>& uids)
{
    Slice s;
    s.id = sliceNumber(d, "sliceID");
    const std::string origin = d.enumValue("origin"), type = d.enumValue("Type");
    s.origin = origin == "autoGenerated" ? Slice::Origin::Auto : Slice::Origin::User;
    if (origin == "layerGenerated" || origin == "layer")
        if (const auto it = uids.find(sliceNumber(d, "layerID")); it != uids.end()) s.origin = Slice::Origin::Layer, s.layerUid = it->second;
    s.name = d.text("Nm  ").value_or("");
    s.kind = type == "noImage" ? Slice::Kind::NoImage : type == "Tbl " || type == "table" ? Slice::Kind::Table : Slice::Kind::Image;
    if (const Descriptor* b = d.obj("bounds")) {
        const auto side = [&](const char* k) { return static_cast<int64_t>(std::clamp(b->number(k, 0), -2e9, 2e9)); };
        s.rect = rectFrom(side("Left"), side("Top "), side("Rght"), side("Btom"));
    }
    s.url = d.text("url").value_or("");
    s.target = d.text("null").value_or("");
    s.message = d.text("Msge").value_or("");
    s.alt = d.text("altTag").value_or("");
    s.cellHtml = d.flag("cellTextIsHTML", false);
    s.cellText = d.text("cellText").value_or("");
    if (const Descriptor* c = d.obj("bgColor"); c && d.enumValue("bgColorType") == "Clr ") {
        const auto channel = [&](const char* k, double none) { return static_cast<uint8_t>(std::clamp(c->number(k, none), 0.0, 255.0)); };
        if (channel("alpha", 255)) {
            s.backgroundKind = 2;
            s.background = {channel("Rd  ", 0), channel("Grn ", 0), channel("Bl  ", 0), channel("alpha", 255)};
        }
    }
    return s;
}

std::optional<SliceList> parseSlices(View data, const std::unordered_map<uint32_t, uint64_t>& uids)
{
    SliceList out;
    try {
        Reader r(data);
        const uint32_t version = r.u32();
        if (version == 7 || version == 8) {
            const Descriptor d = readVersioned(r);
            out.base = d.text("baseName").value_or("");
            if (const std::vector<Value>* list = d.list("slices"))
                for (const Value& v : *list)
                    if (const Descriptor* s = v.desc()) {
                        out.list.push_back(sliceFromDesc(*s, uids));
                        out.groups[out.list.back().id] = sliceNumber(*s, "groupID");
                    }
        } else if (version == 6) {
            out.bounds.emplace();
            for (auto& side : *out.bounds) side = r.i32();
            out.base = readUnicode(r);
            const size_t n = r.count(r.u32(), 16);
            for (size_t i = 0; i < n; ++i) {
                Slice s;
                s.id = r.u32();
                out.groups[s.id] = r.u32();
                const uint32_t origin = r.u32();
                s.origin = origin == 0 ? Slice::Origin::Auto : Slice::Origin::User;
                if (origin == 1)
                    if (const auto it = uids.find(r.u32()); it != uids.end()) s.origin = Slice::Origin::Layer, s.layerUid = it->second;
                s.name = readUnicode(r);
                const uint32_t kind = r.u32();
                s.kind = kind == 0 ? Slice::Kind::NoImage : kind == 2 ? Slice::Kind::Table : Slice::Kind::Image;
                const int x0 = r.i32(), y0 = r.i32(), x1 = r.i32(), y1 = r.i32();
                s.rect = rectFrom(x0, y0, x1, y1);
                s.url = readUnicode(r);
                s.target = readUnicode(r);
                s.message = readUnicode(r);
                s.alt = readUnicode(r);
                s.cellHtml = r.u8() != 0;
                s.cellText = readUnicode(r);
                s.hAlign = static_cast<uint8_t>(std::min<uint32_t>(r.u32(), 3));
                s.vAlign = static_cast<uint8_t>(std::min<uint32_t>(r.u32(), 4));
                const View c = r.bytes(4);
                if (c[0]) s.backgroundKind = 2, s.background = {c[1], c[2], c[3], c[0]};
                out.list.push_back(std::move(s));
            }
        } else {
            return std::nullopt;
        }
    } catch (const PsdError&) {
        return std::nullopt;
    }
    std::erase_if(out.list, [](const Slice& s) { return s.origin == Slice::Origin::Auto || s.rect.empty(); });
    return out;
}

Bytes writeSlices(const Export& out, const SliceList& prior)
{
    const Document& doc = out.doc;
    std::vector<Slice> all = doc.slices;
    std::vector<Rect> taken;
    std::unordered_set<uint32_t> used;
    uint32_t next = 1;
    for (const Slice& s : doc.slices) {
        taken.push_back(s.rect);
        used.insert(s.id);
    }
    // Le fichier range aussi les tranches automatiques.
    for (const Rect& r : autoSlices(doc.bounds(), taken)) {
        while (used.contains(next)) ++next;
        Slice s;
        s.id = next++;
        s.origin = Slice::Origin::Auto;
        s.rect = r;
        all.push_back(s);
    }
    Writer w;
    w.u32(6);
    std::array<int32_t, 4> bounds{0, 0, doc.height(), doc.width()};
    if (prior.bounds) bounds = *prior.bounds;
    for (const auto& s : all) {
        bounds[0] = std::min(bounds[0], s.rect.y);
        bounds[1] = std::min(bounds[1], s.rect.x);
        bounds[2] = std::max(bounds[2], s.rect.bottom());
        bounds[3] = std::max(bounds[3], s.rect.right());
    }
    for (int v : bounds) w.i32(v);
    writeUnicode(w, prior.base);
    w.u32(static_cast<uint32_t>(all.size()));
    for (const Slice& s : all) {
        w.u32(s.id);
        w.u32(prior.groups.contains(s.id) ? prior.groups.at(s.id) : 0);
        const auto layer = out.ids.find(s.layerUid);
        if (s.origin == Slice::Origin::Layer && layer != out.ids.end()) {
            w.u32(1);
            w.u32(layer->second);
        } else {
            w.u32(s.origin == Slice::Origin::Auto ? 0 : 2);
        }
        writeUnicode(w, s.name);
        w.u32(s.kind == Slice::Kind::NoImage ? 0 : s.kind == Slice::Kind::Table ? 2 : 1);
        for (const int v : {s.rect.x, s.rect.y, s.rect.right(), s.rect.bottom()}) w.i32(v);
        writeUnicode(w, s.url);
        writeUnicode(w, s.target);
        writeUnicode(w, s.message);
        writeUnicode(w, s.alt);
        w.u8(s.cellHtml);
        writeUnicode(w, s.cellText);
        w.u32(s.hAlign);
        w.u32(s.vAlign);
        const bool color = s.backgroundKind == 2;
        for (const uint8_t c : {s.background.a, s.background.r, s.background.g, s.background.b}) w.u8(color ? c : 0);
    }
    return std::move(w.out);
}

// ---------------------------------------------------------------- bichromie

constexpr std::array<int, 13> kInkSteps{0, 5, 10, 20, 30, 40, 50, 60, 70, 80, 90, 95, 100};
constexpr size_t kDuotoneSize = 524;

std::optional<std::vector<DuotoneInk>> parseInks(View block, const Bytes* alternate, const CmykSpace* cmyk, bool* unknown)
{
    if (block.size() < 412) return std::nullopt;
    Reader r(block);
    r.skip(2);
    const size_t count = r.u16();
    if (count < 1 || count > 4) return std::nullopt;
    const auto color = [&](View at) {
        Reader q(at);
        const int space = q.u16();
        std::array<uint16_t, 4> c;
        for (uint16_t& v : c) v = q.u16();
        return legacyColor(space, c, cmyk);
    };
    std::vector<DuotoneInk> inks(count);
    for (size_t i = 0; i < count; ++i) {
        DuotoneInk& ink = inks[i];
        auto rgb = color(block.subspan(4 + i * 10, 10));
        // Encre d'un nuancier : sa couleur équivalente est dans une autre ressource.
        if (!rgb && alternate && alternate->size() >= 4 + (i + 1) * 10) rgb = color(View(*alternate).subspan(4 + i * 10, 10));
        if (!rgb && unknown) *unknown = true;
        ink.color = rgb.value_or(Rgb{0, 0, 0});
        for (float& v : ink.color) v = std::clamp(v, 0.f, 1.f);
        const View name = block.subspan(44 + i * 64, 64);
        ink.name = fromMacRoman(name.subspan(1, std::min<size_t>(name[0], 63)));
        Reader q(block.subspan(300 + i * 28, 28));
        std::vector<std::array<float, 2>> curve;
        for (const int step : kInkSteps)
            if (const int v = q.i16(); v >= 0) curve.push_back({static_cast<float>(step) / 100, std::min(static_cast<float>(v) / 1000, 1.f)});
        if (curve.size() >= 2) ink.curve = std::move(curve);
    }
    return inks;
}

std::array<int, 13> inkCurve(const DuotoneInk* ink)
{
    std::array<int, 13> out;
    out.fill(-1);
    const auto same = [](float a, float b) { return std::abs(a - b) < 1e-4f; };
    const auto mille = [](float v) { return static_cast<int>(std::lround(std::clamp(v, 0.f, 1.f) * 1000)); };
    if (!ink || ink->curve.size() < 2 || std::all_of(ink->curve.begin(), ink->curve.end(), [&](const auto& p) { return same(p[0], p[1]); })) {
        out[0] = 0;
        out[12] = 1000;
        return out;
    }
    const auto slot = [&](float x) {
        for (size_t k = 0; k < 13; ++k)
            if (same(static_cast<float>(kInkSteps[k]) / 100, x)) return static_cast<int>(k);
        return -1;
    };
    const bool onSteps = std::all_of(ink->curve.begin(), ink->curve.end(), [&](const auto& p) { return slot(p[0]) >= 0; });
    if (onSteps)
        for (const auto& p : ink->curve) out[static_cast<size_t>(slot(p[0]))] = mille(p[1]);
    for (size_t k = 0; k < 13; ++k)
        if (!onSteps || ((k == 0 || k == 12) && out[k] < 0)) out[k] = mille(ink->density(static_cast<float>(kInkSteps[k]) / 100));
    return out;
}

constexpr uint16_t kPixelAspect = 1064;

std::optional<double> parsePixelAspect(View b)
{
    if (b.size() < 12) return {};
    Reader r(b);
    const auto version = r.u32();
    const double ratio = r.f64();
    if ((version != 1 && version != 2) || !Document::PixelAspect::valid(ratio)) return {};
    return ratio;
}

const Resource* stored(const Document& doc, uint16_t id)
{
    if (doc.psd)
        for (const Resource& r : doc.psd->resources)
            if (r.id == id) return &r;
    return nullptr;
}

std::unordered_map<uint32_t, uint64_t> layersById(const Document& doc)
{
    std::unordered_map<uint32_t, uint64_t> out;
    for (const Layer& l : doc.layers())
        if (l.psd && l.psd->id) out.emplace(l.psd->id, l.uid);
    return out;
}

std::string clippingName(const Bytes& b)
{
    if (b.empty() || b.size() < 1u + b[0]) return {};
    return fromMacRoman(View(b).subspan(1, b[0]));
}

// Les noms Unicode du bloc « pths » pour les tracés lus, dans leur ordre ; vide : inconnu
std::vector<std::string> pathFullNames(const File& file, size_t count, const std::vector<size_t>& ordinals)
{
    std::vector<std::string> names(count);
    const Block* block = file.block("pths");
    const auto paths = block ? versionedPrefix(*block->data) : std::nullopt;
    const auto* entries = paths ? paths->list("pathList") : nullptr;
    for (size_t i = 0; entries && i < std::min(count, ordinals.size()); ++i)
        if (ordinals[i] < entries->size())
            if (const auto* entry = (*entries)[ordinals[i]].desc()) names[i] = entry->text("pathUnicodeName").value_or(std::string());
    return names;
}

// Le tracé dont le nom complet répond au nom court d'un autre programme (PhotoCraft #29188) : « ? » y tient lieu de tout
// caractère hors de l'ASCII, et à défaut un octet hors de l'ASCII aussi, son sens dépendant de la page de codes de ce
// programme. Un seul nom doit convenir
std::optional<size_t> clippingByFullName(const Bytes& b, const std::vector<std::string>& names)
{
    if (b.empty() || b.size() < 1u + b[0]) return std::nullopt;
    const View raw = View(b).subspan(1, b[0]);
    for (const bool anyByte : {false, true}) {
        std::optional<size_t> found;
        int count = 0;
        for (size_t i = 0; i < names.size(); ++i) {
            size_t n = 0; // caractères lus
            bool fits = !names[i].empty();
            for (size_t k = 0; k < names[i].size() && n < 255 && fits; ++n) {
                const auto c = static_cast<uint8_t>(names[i][k]);
                do ++k;
                while (k < names[i].size() && (static_cast<uint8_t>(names[i][k]) & 0xC0) == 0x80);
                fits = n < raw.size() && (c < 0x80 ? raw[n] == c : raw[n] == '?' || (anyByte && raw[n] >= 0x80));
            }
            if (fits && n == raw.size()) found = i, ++count;
        }
        if (count == 1) return found;
    }
    return std::nullopt;
}

// La flèche suit le nom en Pascal, sans octet de remplissage : 16.16 non signé ; absente, 0 (celle de l'imprimante)
double clippingFlatness(const Bytes& b)
{
    if (b.empty()) return 0;
    const size_t at = 1u + b[0];
    if (b.size() < at + 4) return 0;
    const uint32_t v = (uint32_t(b[at]) << 24) | (uint32_t(b[at + 1]) << 16) | (uint32_t(b[at + 2]) << 8) | b[at + 3];
    return v / 65536.0;
}

// La ressource 2999 que PhotoCraft écrit : le nom en Pascal, puis la flèche en 16.16 (tronquée)
Bytes clippingResource(const std::string& name, double flatness)
{
    Bytes legacy = toMacRoman(name);
    if (legacy.size() > 255) legacy.resize(255);
    Bytes out;
    out.push_back(static_cast<uint8_t>(legacy.size()));
    out.insert(out.end(), legacy.begin(), legacy.end());
    const auto v = static_cast<uint32_t>(std::max(0.0, flatness) * 65536);
    for (const int shift : {24, 16, 8, 0}) out.push_back(static_cast<uint8_t>(v >> shift));
    return out;
}

// Les ressources 2000 à 2997 portent un nom Mac Roman. Le bloc global « pths » garde les noms
// Unicode dans le même ordre, sans le tracé de travail (#25448).
// Il garde aussi la symétrie de peinture : son mode et son nombre de segments ; une symétrie droite se reconnaît au dessin
// du tracé (PhotoCraft path_symmetry_map).
PathSymmetry readPathSymmetry(const Descriptor& d, const Path& path, bool active)
{
    PathSymmetry s;
    s.active = active;
    const std::string mode = d.enumValue("pathSymmetryMode");
    if (mode == "pathSymmetryModeRadial") s.preset = SymmetryMode::Radial;
    else if (mode == "pathSymmetryModeMandala") s.preset = SymmetryMode::Mandala;
    else s.preset = straightPreset(path);
    if (s.preset == SymmetryMode::Radial || s.preset == SymmetryMode::Mandala)
        if (const auto n = d.number("pathSymmetryCount")) s.count = static_cast<int>(std::clamp(*n, -1e6, 1e6));
    return s;
}

void writePathSymmetry(Descriptor& entry, const NamedPath& path)
{
    if (!path.symmetry) {
        entry.erase("pathSymmetryClass");
        return;
    }
    const auto* kept = entry.obj("pathSymmetryClass");
    Descriptor d = kept ? *kept : Descriptor("pathSymmetryClass");
    const auto preset = path.symmetry->preset;
    const bool radial = preset == SymmetryMode::Radial, mandala = preset == SymmetryMode::Mandala;
    d.set("pathSymmetryMode", Value::enumeration("pathSymmetryModeEnum", radial    ? "pathSymmetryModeRadial"
                                                                         : mandala ? "pathSymmetryModeMandala"
                                                                                   : "pathSymmetryModeBasicPath"));
    if (radial || mandala) d.set("pathSymmetryCount", Value::integer(path.symmetry->count.value_or(static_cast<int>(path.path.subpaths.size()))));
    else d.erase("pathSymmetryCount");
    entry.set("pathSymmetryClass", Value::obj(std::move(d)));
}

void readPathNames(const File& file, Document& doc, const std::vector<size_t>& ordinals)
{
    const Block* block = file.block("pths");
    if (!block) return;
    const auto paths = versionedPrefix(*block->data);
    const auto* entries = paths ? paths->list("pathList") : nullptr;
    if (!entries) return;
    const auto selected = paths->number("pathSymmetrySelectedPath"); // absent : symétrie désactivée
    for (size_t i = 0; i < ordinals.size(); ++i) {
        if (ordinals[i] >= entries->size()) break;
        const auto* entry = (*entries)[ordinals[i]].desc();
        if (!entry) continue;
        if (const auto name = entry->text("pathUnicodeName"); name && !name->empty()) doc.paths[i].name = *name;
        if (const auto* symmetry = entry->obj("pathSymmetryClass"))
            doc.paths[i].symmetry = readPathSymmetry(*symmetry, doc.paths[i].path, selected && *selected == static_cast<double>(ordinals[i]));
    }
}

void writePathNames(Export& out, const std::vector<const NamedPath*>& saved)
{
    if (saved.empty()) return;
    auto& blocks = out.globals;
    const auto old = std::find_if(blocks.begin(), blocks.end(), [](const Block& b) { return b.key == "pths"; });
    Descriptor paths("pathsDataClass");
    if (old != blocks.end()) {
        auto base = versionedPrefix(*old->data);
        if (!base) return; // ne jamais écraser un bloc illisible
        paths = std::move(*base);
    } else if ((!out.options.maximizeCompatibility || out.file.layers.empty()) &&
               std::ranges::none_of(saved, [](const NamedPath* p) { return p->symmetry.has_value(); })) return;

    // Conserver les autres données de chaque entrée de même nom, dans l'ordre en cas de doublons.
    const auto* previous = paths.list("pathList");
    std::vector<bool> used(previous ? previous->size() : 0);
    std::vector<Value> entries;
    for (const auto* path : saved) {
        Descriptor entry("pathInfoClass");
        for (size_t i = 0; i < used.size(); ++i) {
            if (used[i]) continue;
            const auto* candidate = (*previous)[i].desc();
            if (!candidate || candidate->text("pathUnicodeName") != path->name) continue;
            entry = *candidate;
            used[i] = true;
            break;
        }
        entry.set("pathUnicodeName", Value::str(path->name));
        writePathSymmetry(entry, *path);
        entries.push_back(Value::obj(std::move(entry)));
    }
    paths.set("pathList", Value::listOf(std::move(entries)));
    const auto active = std::ranges::find_if(saved, [](const NamedPath* p) { return p->symmetry && p->symmetry->active; });
    if (active != saved.end()) paths.set("pathSymmetrySelectedPath", Value::integer(static_cast<int>(active - saved.begin())));
    else paths.erase("pathSymmetrySelectedPath");
    auto data = share(versionedBytes(paths));
    if (old != blocks.end()) old->data = std::move(data);
    else blocks.push_back({"8BIM", "pths", std::move(data)});
}

} // namespace

std::vector<std::string> channelNames(const File& f)
{
    std::vector<std::string> out;
    try {
        if (const Resource* r = f.resource(1045)) {
            Reader q(*r->data);
            while (q.remaining() >= 4) out.push_back(readUnicode(q));
            if (!out.empty()) return out;
        }
        if (const Resource* r = f.resource(1006)) {
            Reader q(*r->data);
            while (!q.atEnd()) out.push_back(fromMacRoman(q.bytes(q.u8())));
        }
    } catch (const PsdError&) {
        // Les noms déjà lus suffisent.
    }
    return out;
}

std::shared_ptr<const Duotone> readDuotone(const File& f, const CmykSpace* cmyk, bool& unknown)
{
    const Resource* alternate = f.resource(1066);
    auto inks = parseInks(f.colorModeData, alternate ? alternate->data.get() : nullptr, cmyk, &unknown);
    if (!inks) {
        unknown = true;
        return nullptr;
    }
    auto d = std::make_shared<Duotone>();
    d->inks = std::move(*inks);
    d->psdRaw = f.colorModeData;
    return d;
}

Bytes writeDuotone(const Document& doc)
{
    const Duotone& d = *doc.color.duotone;
    const Resource* alternate = stored(doc, 1066);
    if (!d.psdRaw.empty())
        if (const auto inks = parseInks(d.psdRaw, alternate ? alternate->data.get() : nullptr, doc.color.cmyk.get(), nullptr); inks && *inks == d.inks)
            return d.psdRaw;
    const size_t count = std::clamp<size_t>(d.inks.size(), 1, 4);
    const auto ink = [&](size_t i) { return i < d.inks.size() ? &d.inks[i] : nullptr; };
    Writer w;
    const auto noColor = [&] {
        w.u16(0xffff);
        w.u64(0);
    };
    w.u16(1);
    w.u16(static_cast<uint16_t>(count));
    for (size_t i = 0; i < 4; ++i) {
        const DuotoneInk* k = ink(i);
        if (!k) {
            noColor();
            continue;
        }
        w.u16(0);
        for (const float c : k->color) w.u16(static_cast<uint16_t>(std::lround(std::clamp(c, 0.f, 1.f) * 65535)));
        w.u16(0);
    }
    for (size_t i = 0; i < 4; ++i) {
        Bytes name = ink(i) ? toMacRoman(ink(i)->name) : Bytes();
        name.resize(std::min<size_t>(name.size(), 63));
        w.u8(static_cast<uint8_t>(name.size()));
        name.resize(63);
        w.bytes(name);
    }
    for (size_t i = 0; i < 4; ++i) {
        for (const int v : inkCurve(ink(i))) w.i16(v);
        w.i16(0);
    }
    w.u16(20); // engraissement du point
    for (int i = 0; i < 11; ++i) noColor(); // surimpressions
    w.out.resize(kDuotoneSize);
    return std::move(w.out);
}

std::optional<Artboard> readArtboard(View data, const Context& c)
{
    const auto d = versionedPrefix(data);
    const Descriptor* r = d ? d->obj("artboardRect") : nullptr;
    if (!r) return std::nullopt;
    const auto side = [&](const char* k) { return std::llround(std::clamp(r->number(k, 0), -2e9, 2e9)); };
    Artboard a;
    a.rect = rectFrom(side("Left"), side("Top "), side("Rght"), side("Btom"));
    if (a.rect.empty()) return std::nullopt;
    switch (static_cast<int>(d->number("artboardBackgroundType", 1))) {
    case 2: a.background = Artboard::Background::Black; break;
    case 3: a.background = Artboard::Background::Transparent; break;
    case 4: a.background = Artboard::Background::Custom; break;
    default: break;
    }
    if (a.background == Artboard::Background::Custom)
        if (const Descriptor* color = d->obj("Clr "))
            if (const auto rgb = colorFromDesc(*color, c.cmyk.get())) {
                a.color = {byteOf((*rgb)[0]), byteOf((*rgb)[1]), byteOf((*rgb)[2]), 255};
                if (std::any_of(rgb->begin(), rgb->end(), [](float v) { return v < 0 || v > 1; }))
                    a.color.light = {srgbToLinear((*rgb)[0]), srgbToLinear((*rgb)[1]), srgbToLinear((*rgb)[2])};
            }
    a.preset = d->text("artboardPresetName").value_or("");
    return a;
}

std::string artboardPreset(const LayerData& data)
{
    for (const Block& b : data.blocks)
        if (b.data && (b.key == "artb" || b.key == "artd" || b.key == "abdd"))
            if (const auto d = versionedPrefix(*b.data)) return d->text("artboardPresetName").value_or("");
    return {};
}

Bytes writeArtboard(const Artboard& a, const std::vector<Guide>& guides)
{
    Descriptor rect("classFloatRect");
    rect.with("Top ", Value::dbl(a.rect.y)).with("Left", Value::dbl(a.rect.x)).with("Btom", Value::dbl(a.rect.bottom())).with("Rght", Value::dbl(a.rect.right()));
    // Rang des repères du plan : les verticaux d'abord, comme dans la ressource des repères
    std::vector<Value> inside;
    int rank = 0;
    for (const bool vertical : {true, false})
        for (const Guide& g : guides) {
            if (g.vertical != vertical) continue;
            const int lo = vertical ? a.rect.x : a.rect.y, hi = vertical ? a.rect.right() : a.rect.bottom();
            if (g.position > lo && g.position < hi) inside.push_back(Value::integer(rank));
            ++rank;
        }
    Rgb color{1, 1, 1};
    if (a.background == Artboard::Background::Black) color = {0, 0, 0};
    if (a.background == Artboard::Background::Custom) color = codedRgb(a.color);
    constexpr int kTypes[] = {1, 2, 3, 4};
    Descriptor d("artboard");
    d.with("artboardRect", Value::obj(std::move(rect))).with("guideIndeces", Value::listOf(std::move(inside)));
    d.with("artboardPresetName", Value::str(a.preset)).with("Clr ", Value::obj(colorToDesc(color)));
    d.with("artboardBackgroundType", Value::integer(kTypes[static_cast<size_t>(a.background)]));
    Bytes b = versionedBytes(d);
    if (b.size() % 2) b.push_back(0);
    return b;
}

void readDocumentExtras(Import& in)
{
    Document& doc = in.doc;
    auto kept = std::make_shared<DocumentData>();
    bool badResolution = false, resolution = false;
    std::vector<size_t> pathOrdinals;
    size_t ordinal = 0;
    for (const Resource& r : in.file.resources) {
        const Bytes& b = *r.data;
        bool keep = std::find(std::begin(kRebuilt), std::end(kRebuilt), r.id) == std::end(kRebuilt);
        const auto number = [&]() -> std::optional<int32_t> {
            if (b.size() < 4) return std::nullopt;
            Reader q(b);
            return q.i32();
        };
        if (r.id == 1005 && number()) {
            const double dpi = static_cast<double>(static_cast<uint32_t>(*number())) / 65536;
            if (dpi >= 1) doc.resolution = dpi, resolution = true;
            else badResolution = true;
            if (b.size() >= 12 && dpi >= 1) {
                Reader q(b);
                q.skip(8);
                if (const auto note = unequalResolution(dpi, static_cast<double>(q.u32()) / 65536)) in.warn(*note);
            }
        } else if (r.id == 1037 && number()) {
            doc.light.angle = static_cast<float>(std::clamp(*number(), -360, 360));
        } else if (r.id == 1049 && number()) {
            doc.light.altitude = static_cast<float>(std::clamp(*number(), 0, 90));
        } else if (r.id == 1032) {
            doc.guides = parseGuides(b);
        } else if (r.id == 1060) {
            kept->xmp.assign(b.begin(), b.end());
        } else if (r.id == 1025 || (r.id >= 2000 && r.id <= 2997)) {
            NamedPath p;
            p.work = r.id == 1025;
            p.name = p.work ? translate("core", "Tracé de travail") : fromMacRoman(r.name);
            p.path = parsePath(b, doc.width(), doc.height());
            keep = p.path.empty() && !p.work;
            if (!p.work) {
                if (!p.path.empty()) pathOrdinals.push_back(ordinal);
                ++ordinal; // même une ressource illisible occupe sa place dans « pths »
            }
            if (!p.path.empty()) doc.paths.push_back(std::move(p));
        } else if (r.id == kPixelAspect) {
            if (const auto ratio = parsePixelAspect(b)) doc.pixelAspect.ratio = *ratio;
        } else if (r.id == kScale) {
            if (auto s = parseScale(b)) doc.scale = std::move(*s);
        } else if (r.id == kCount) {
            if (auto c = parseCounts(b)) doc.countGroups = std::move(*c), keep = false;
        }
        if (keep) kept->resources.push_back(r);
    }
    // Le tracé de travail vient en dernier dans le panneau.
    std::stable_partition(doc.paths.begin(), doc.paths.end(), [](const NamedPath& p) { return !p.work; });
    // Tracé de détourage (ressource 2999, gardée telle quelle) : le tracé enregistré qu'il nomme, et sa flèche (la
    // dernière ressource l'emporte, comme dans PhotoCraft)
    const std::vector<std::string> fullNames = pathFullNames(in.file, doc.paths.size(), pathOrdinals);
    for (const Resource& r : in.file.resources)
        if (r.id == kClipping) {
            const std::string name = clippingName(*r.data);
            for (NamedPath& p : doc.paths) p.clipping = false;
            auto it = std::find_if(doc.paths.begin(), doc.paths.end(), [&](const NamedPath& p) { return !p.work && p.name == name; });
            if (it == doc.paths.end())
                if (const auto k = clippingByFullName(*r.data, fullNames)) it = doc.paths.begin() + static_cast<std::ptrdiff_t>(*k);
            if (it != doc.paths.end()) {
                it->clipping = true;
                it->flatness = clippingFlatness(*r.data);
            }
        }
    // Résoudre d'abord le détourage, dont le nom est lui aussi en Mac Roman.
    readPathNames(in.file, doc, pathOrdinals);
    if (badResolution && !resolution) in.warn(translate("core", "La résolution du fichier est inutilisable : 72 pixels par pouce."));
    if (const Resource* r = in.file.resource(kGuides))
        if (const auto colored = parseColoredGuides(*r->data))
            for (const Guide& c : *colored)
                for (Guide& g : doc.guides)
                    if (g.vertical == c.vertical && g.position == c.position && c.color != kGuideColor) g.color = c.color;
    in.ctx.dpi = doc.resolution;
    if (const Bytes& m = in.file.globalMask; m.size() >= 12) {
        Reader q(m);
        const int space = q.u16();
        std::array<uint16_t, 4> c;
        for (uint16_t& v : c) v = q.u16();
        if (const auto rgb = legacyColor(space, c, in.ctx.cmyk.get()); rgb && m[12 < m.size() ? 12 : 0] != 255) {
            doc.maskOverlayColor = {byteOf((*rgb)[0]), byteOf((*rgb)[1]), byteOf((*rgb)[2])};
            doc.maskOverlayOpacity = static_cast<uint8_t>(std::min<int>(q.u16(), 100));
        }
    }
    for (const Block& b : in.file.blocks) {
        if (b.key == "Patt" || b.key == "Pat2" || b.key == "Pat3") {
            for (NamedPattern& p : parsePatterns(*b.data, in.ctx)) in.ctx.patterns.push_back(std::move(p));
        } else if (b.key == "Anno") {
            if (auto notes = parseNotes(*b.data, in.ctx.cmyk.get())) doc.notes = std::move(*notes);
            else in.warn(translate("core", "Les annotations sont illisibles ; elles sont gardées telles quelles."));
        }
        kept->blocks.push_back(b);
    }
    doc.psd = std::move(kept);
}

void readLayerExtras(Import& in)
{
    Document& doc = in.doc;
    if (const Resource* r = in.file.resource(kComps)) doc.comps = parseComps(*r->data, doc);
    for (uint16_t id : {kSamplers, kOldSamplers})
        if (const Resource* r = in.file.resource(id))
            if (const auto samples = parseSamplers(*r->data)) {
                for (const auto& sample : *samples) doc.samplers.push_back(sample.display);
                break;
            }
    if (const Resource* r = in.file.resource(kSlices))
        if (auto s = parseSlices(*r->data, layersById(doc))) doc.slices = std::move(s->list);
}

bool compsChanged(const Document& doc)
{
    const Resource* r = stored(doc, kComps);
    return !((r ? parseComps(*r->data, doc) : LayerComps{}) == doc.comps);
}

Bytes layerCompsBlock(const Export& out, const Layer& l, uint32_t id, const Block* shmd)
{
    std::vector<MetaItem> items;
    if (shmd) items = parseMeta(*shmd->data);
    std::erase_if(items, [](const MetaItem& m) { return m.key == "cmls"; });
    const LayerComps& comps = out.doc.comps;
    if (!comps.list.empty()) {
        const auto here = compPosition(l);
        // Le groupe et le contour qu'un cadre n'a que dans le fichier : aucune composition ne les retient, ils suivent le cadre
        // au lieu d'être masqués (PhotoCraft #18786)
        const bool known = out.doc.indexOfUid(l.uid) >= 0;
        std::vector<Value> settings;
        const auto add = [&](uint32_t comp, const CompLayerState* s, bool hides = false) {
            Descriptor d;
            if (s && s->visible) d.with("enab", Value::boolean(*s->visible));
            else if (!s && hides) d.with("enab", Value::boolean(false)); // ajouté après la capture : masqué (PhotoCraft #18786)
            if (s && s->position && here)
                d.with("Ofst", Value::obj(Descriptor().with("Hrzn", Value::integer(s->position->first - here->first)).with("Vrtc", Value::integer(s->position->second - here->second))));
            d.with("compList", Value::listOf({Value::integer(static_cast<int32_t>(comp))}));
            settings.push_back(Value::obj(std::move(d)));
        };
        for (const LayerComp& c : comps.list) add(c.id, c.state(l.uid), c.visibility && known);
        add(0, comps.lastState ? comps.lastState->state(l.uid) : nullptr);
        Descriptor d;
        d.with("origFXRefPoint", Value::obj(Descriptor().with("Hrzn", Value::dbl(0)).with("Vrtc", Value::dbl(0))));
        d.with("LyrI", Value::integer(static_cast<int32_t>(id))).with("layerSettings", Value::listOf(std::move(settings)));
        MetaItem m;
        m.key = "cmls";
        m.data = versionedBytes(d);
        if (m.data.size() % 2) m.data.push_back(0);
        items.insert(items.begin(), std::move(m));
    }
    return items.empty() ? Bytes() : writeMeta(items);
}

// ---------------------------------------------------------------- montage (PhotoCraft io/src/timeline_map.rs)
//
// La ressource 1075 est aussi dans les fichiers sans montage, hasMotion à faux : elle n'en crée un qu'avec hasMotion, ou
// si un calque porte des données de montage (tmln dans son shmd). Tant qu'elle dit encore le montage du document, elle est
// réécrite telle quelle.

namespace {

constexpr uint16_t kTimeline = 1075;

const Resource* timelineResource(const Document& doc)
{
    if (doc.psd)
        for (auto it = doc.psd->resources.rbegin(); it != doc.psd->resources.rend(); ++it)
            if (it->id == kTimeline) return &*it;
    return nullptr;
}

bool isLayerTimeline(const MetaItem& m) { return m.sig == "8BIM" && m.key == "tmln"; }

std::vector<Bytes> layerTimelines(const Layer& l)
{
    std::vector<Bytes> out;
    if (l.psd)
        for (const Block& b : l.psd->blocks)
            if (b.key == "shmd")
                for (MetaItem& m : parseMeta(*b.data))
                    if (isLayerTimeline(m)) out.push_back(std::move(m.data));
    return out;
}

bool anyLayerTimeline(const Document& doc)
{
    return std::any_of(doc.layers().begin(), doc.layers().end(), [](const Layer& l) { return !layerTimelines(l).empty(); });
}

std::optional<int64_t> whole(const Value* v)
{
    if (v && v->type == Value::Type::Integer) return static_cast<int64_t>(v->number);
    if (v && v->type == Value::Type::Large) return v->large;
    return std::nullopt;
}

std::optional<double> seconds(const Descriptor& d, std::string_view key)
{
    const Descriptor* t = d.obj(key);
    const auto n = t ? whole(t->get("numerator")) : std::nullopt, den = t ? whole(t->get("denominator")) : std::nullopt;
    if (!n || !den || *den <= 0 || *n < 0) return std::nullopt;
    return static_cast<double>(*n) / static_cast<double>(*den);
}

// Les réglages lus ; sinon la raison. notes : ce qui a dû être corrigé
std::optional<Timeline> timelineSettings(const Descriptor& d, std::string& why, std::vector<std::string>* notes = nullptr)
{
    const auto rate = d.number("frameRate");
    if (!rate || !validFps(*rate)) {
        why = translate("core", "sa cadence manque ou n'est pas utilisable");
        return std::nullopt;
    }
    const auto fps = static_cast<float>(*rate);
    const auto length = seconds(d, "duration");
    const double duration = length ? std::round(*length * static_cast<double>(fps)) : 0;
    if (!(duration > 0)) {
        why = translate("core", "sa durée n'est pas utilisable");
        return std::nullopt;
    }
    if (duration > kMaxTimelineFrames) { // ramenée à la limite, elle serait réécrite plus courte
        why = arg(translate("core", "il dépasse %1 images"), std::to_string(kMaxTimelineFrames));
        return std::nullopt;
    }
    Timeline t = Timeline::make(static_cast<int>(duration), fps);
    const auto at = [&](std::string_view key, int fallback) {
        if (const auto s = seconds(d, key)) return static_cast<int>(std::clamp(std::round(*s * static_cast<double>(fps)), 0.0, double(kMaxTimelineFrames)));
        if (notes) notes->push_back(arg(translate("core", "Montage : la valeur « %1 » manque ou n'est pas un temps."), std::string(key)));
        return fallback;
    };
    t.current = at("time", 0);
    t.workStart = at("workInTime", 0);
    t.workEnd = at("workOutTime", t.duration);
    const Timeline read = t;
    t.clamp();
    if (notes && !(read == t)) notes->push_back(translate("core", "Montage : la tête de lecture ou la zone de travail sortait de la durée ; elle y est ramenée."));
    return t;
}

std::optional<Timeline> fileTimeline(const Document& doc)
{
    const Resource* r = timelineResource(doc);
    const auto d = r ? versionedPrefix(*r->data) : std::nullopt;
    if (!d || !(d->flag("hasMotion", false) || anyLayerTimeline(doc))) return std::nullopt;
    std::string why;
    return timelineSettings(*d, why);
}

// L'image index en secondes : en ticks de 1/600 s si la cadence en a un nombre entier, sinon en millièmes de cadence, sinon
// la première fraction arrondie qui se relit à la même image
Value timeValue(int index, float fps)
{
    const double rate = fps;
    const auto readsBack = [&](std::pair<int64_t, int64_t> r) {
        return r.second > 0 && r.first >= 0 && std::round(static_cast<double>(r.first) / static_cast<double>(r.second) * rate) == index;
    };
    std::vector<std::pair<int64_t, int64_t>> tries;
    if (const double ticks = 600.0 / rate; ticks >= 1 && std::abs(ticks - std::round(ticks)) < 1e-6) tries.push_back({index * std::llround(ticks), 600});
    tries.push_back({static_cast<int64_t>(index) * 1000, std::llround(rate * 1000)});
    for (const int64_t k : {1, 10, 100, 1000}) tries.push_back({std::llround(index * static_cast<double>(600 * k) / rate), 600 * k});
    const auto it = std::find_if(tries.begin(), tries.end(), readsBack);
    const auto [n, den] = it == tries.end() ? tries.back() : *it;
    const auto put = [](int64_t v) {
        if (v >= INT32_MIN && v <= INT32_MAX) return Value::integer(static_cast<int32_t>(v));
        Value large;
        large.type = Value::Type::Large;
        large.large = v;
        return large;
    };
    return Value::obj(Descriptor().with("numerator", put(n)).with("denominator", put(den)));
}

// La ressource à écrire à la place de celle du fichier ; rien : celle-ci reste
std::optional<Bytes> timelineBytes(const Document& doc)
{
    const Resource* r = timelineResource(doc);
    auto kept = r ? versionedPrefix(*r->data) : std::nullopt;
    const auto bytes = [](const Descriptor& d) {
        Bytes b = versionedBytes(d);
        if (b.size() % 2) b.push_back(0);
        return b;
    };
    if (!doc.timeline) {
        if (!timelineDeleted(doc) || !kept || !kept->flag("hasMotion", false)) return std::nullopt;
        kept->set("hasMotion", Value::boolean(false));
        return bytes(*kept);
    }
    const Timeline& t = *doc.timeline;
    if (fileTimeline(doc) == t) return std::nullopt;
    Descriptor d;
    if (kept) d = std::move(*kept);
    else {
        d.with("Vrsn", Value::integer(1));
        for (const char* key : {"frameStep", "frameRate", "time", "duration", "workInTime", "workOutTime"}) d.with(key, Value::integer(0));
        d.with("LCnt", Value::integer(1)).with("globalTrackList", Value::listOf({})).with("hasMotion", Value::boolean(true));
    }
    d.set("frameStep", timeValue(1, t.fps));
    d.set("frameRate", Value::dbl(t.fps));
    d.set("time", timeValue(t.current, t.fps));
    d.set("duration", timeValue(t.duration, t.fps));
    d.set("workInTime", timeValue(t.workStart, t.fps));
    d.set("workOutTime", timeValue(t.workEnd, t.fps));
    d.set("hasMotion", Value::boolean(true));
    return bytes(d);
}

} // namespace

void readTimeline(Import& in)
{
    Document& doc = in.doc;
    const bool layered = anyLayerTimeline(doc);
    if (const Resource* r = timelineResource(doc)) {
        const auto d = versionedPrefix(*r->data);
        if (!d) in.warn(translate("core", "Les réglages du montage sont illisibles ; ils sont gardés tels quels."));
        else if (d->flag("hasMotion", false) || layered) {
            std::string why;
            std::vector<std::string> notes;
            doc.timeline = timelineSettings(*d, why, &notes);
            if (!doc.timeline) in.warn(arg(translate("core", "Le montage n'a pas été repris : %1."), why));
            for (const std::string& n : notes) in.warn(n);
        }
    } else if (layered) in.warn(translate("core", "Des calques ont des données de montage, mais le fichier n'a pas de montage."));
    int ranges = 0;
    for (const Layer& l : doc.layers()) {
        if (!l.psd) continue;
        if (findBlock(l.psd->blocks, "PxSc")) in.warn(layerNote(l.name, translate("core", "son métrage vidéo n'est pas repris, le calque montre l'image enregistrée dans le fichier")));
        bool unreadable = false, range = false;
        std::vector<std::string> keyed;
        for (const Block& b : l.psd->blocks)
            if (b.key == "shmd" && b.data->size() > 4 && parseMeta(*b.data).empty()) {
                constexpr std::string_view tag = "tmln";
                unreadable = unreadable || std::search(b.data->begin(), b.data->end(), tag.begin(), tag.end()) != b.data->end();
            }
        for (const Bytes& data : layerTimelines(l)) {
            const auto d = versionedPrefix(data);
            if (!d) {
                unreadable = true;
                continue;
            }
            range = range || d->get("timeScope");
            const Value* tracks = d->get("trackList");
            if (!tracks) continue;
            if (tracks->type != Value::Type::List) {
                unreadable = true;
                continue;
            }
            for (const Value& v : tracks->list) {
                const Descriptor* t = v.desc();
                if (!t) continue;
                const Value* keys = t->get("keyList");
                if (keys && keys->type != Value::Type::List) unreadable = true;
                if (!keys || keys->type != Value::Type::List || keys->list.empty()) continue;
                const Value* id = t->get("trackID");
                std::string name = translate("core", "piste sans nom");
                if (id && id->type == Value::Type::Enum) name = id->id;
                else if (id && id->type == Value::Type::Text) name = id->text;
                else if (const auto n = whole(id)) name = arg(translate("core", "piste %1"), std::to_string(*n));
                if (std::find(keyed.begin(), keyed.end(), name) == keyed.end()) keyed.push_back(name);
            }
        }
        if (unreadable) in.warn(layerNote(l.name, translate("core", "ses données de montage sont illisibles et ne sont pas reprises")));
        ranges += range;
        if (!keyed.empty()) {
            std::string list;
            for (const std::string& k : keyed) list += (list.empty() ? "" : ", ") + k;
            in.warn(layerNote(l.name, arg(translate("core", "ses pistes de montage à images clés ne sont pas reprises : %1"), list)));
        }
    }
    if (ranges)
        in.warn(arg(translate("core", "Montage : la durée propre de %1 calques n'est pas reprise ; chaque calque occupe tout le montage."), std::to_string(ranges)));
}

bool timelineDeleted(const Document& doc) { return !doc.timeline && fileTimeline(doc); }

std::optional<Bytes> withoutTimeline(View shmd)
{
    std::vector<MetaItem> items = parseMeta(shmd);
    if (!std::erase_if(items, isLayerTimeline)) return std::nullopt;
    return items.empty() ? Bytes() : writeMeta(items);
}

void writeDocumentExtras(Export& out, const MergedInfo& merged)
{
    const Document& doc = out.doc;
    std::vector<Resource>& res = out.file.resources;
    const auto add = [&](uint16_t id, Bytes b, Bytes name = {}) { res.push_back({id, std::move(name), share(std::move(b))}); };
    const auto word = [](int32_t v) {
        Writer w;
        w.i32(v);
        return std::move(w.out);
    };
    {
        Writer w;
        const double dpi = std::clamp(doc.resolution, 1.0, 30000.0);
        for (int i = 0; i < 2; ++i) {
            w.u32(static_cast<uint32_t>(std::llround(dpi * 65536)));
            w.u16(1); // par pouce
            w.u16(1); // dimensions en pouces
        }
        add(1005, std::move(w.out));
    }
    add(1037, word(static_cast<int32_t>(std::lround(doc.light.angle))));
    add(1049, word(static_cast<int32_t>(std::lround(doc.light.altitude))));
    if (doc.color.profile && out.options.embedProfile) add(1039, doc.color.profile->bytes());
    if (!doc.guides.empty()) {
        Writer w;
        w.u32(1);
        w.u32(576);
        w.u32(576);
        w.u32(static_cast<uint32_t>(doc.guides.size()));
        for (const bool vertical : {true, false})
            for (const Guide& g : doc.guides)
                if (g.vertical == vertical) {
                    w.i32(static_cast<int32_t>(std::lround(g.position * 32)));
                    w.u8(vertical ? 0 : 1);
                }
        add(1032, std::move(w.out));
    }
    if (!merged.extra.empty()) {
        std::vector<std::string> names;
        if (merged.alpha) names.push_back("Transparency");
        for (const AlphaChannel* c : merged.extra) names.push_back(c->name);
        Writer pascal, unicode, display, ids;
        for (const std::string& n : names) {
            const Bytes b = toMacRoman(n);
            pascal.u8(static_cast<uint8_t>(b.size()));
            pascal.bytes(b);
            writeUnicode(unicode, n, true);
        }
        display.u32(1);
        if (merged.alpha) display.bytes(Bytes{0, 0, 0xff, 0xff, 0, 0, 0, 0, 0, 0, 0, 100, 1});
        for (const AlphaChannel* c : merged.extra) {
            display.u16(0);
            for (const float v : c->color) display.u16(static_cast<uint16_t>(std::lround(std::clamp(v, 0.f, 1.f) * 65535)));
            display.u16(0);
            display.u16(static_cast<uint16_t>(std::lround(std::clamp(c->opacity, 0.f, 1.f) * 100)));
            display.u8(c->spot ? 2 : c->selectedAreas ? 0 : 1);
        }
        if (merged.alpha) ids.u32(0);
        for (size_t i = 0; i < merged.extra.size(); ++i) ids.u32(static_cast<uint32_t>(i + 3));
        add(1006, std::move(pascal.out));
        add(1045, std::move(unicode.out));
        add(1077, std::move(display.out));
        add(1053, std::move(ids.out));
    }
    if (merged.quickMask >= 0) {
        Writer w;
        w.u16(static_cast<uint16_t>(merged.quickMask));
        w.u8(0);
        add(1022, std::move(w.out));
    }
    uint16_t pathId = 2000;
    std::vector<const NamedPath*> savedPaths;
    // Tracé de détourage (règle de PhotoCraft) : la ressource lue est récrite telle quelle tant qu'elle nomme encore le
    // tracé de détourage (seule sa flèche change si elle a changé) ; sinon une nouvelle est écrite
    const NamedPath* clip = nullptr;
    for (const NamedPath& p : doc.paths) {
        Bytes b = writePath(p.path, doc.width(), doc.height());
        if (p.work) add(1025, std::move(b));
        else if (pathId <= 2997) {
            if (p.clipping && !clip) clip = &p;
            savedPaths.push_back(&p);
            add(pathId++, std::move(b), toMacRoman(p.name));
        }
    }
    writePathNames(out, savedPaths);
    const auto namesClip = [&](const Resource& r) { return clip && clippingName(*r.data) == fromMacRoman(toMacRoman(clip->name)); };
    std::optional<double> flatnessEdit; // la flèche changée depuis la dernière ressource lue qui nomme le tracé
    bool clipKept = false;
    if (doc.psd)
        for (auto it = doc.psd->resources.rbegin(); it != doc.psd->resources.rend(); ++it)
            if (it->id == kClipping && namesClip(*it)) {
                clipKept = true;
                if (clippingFlatness(*it->data) != clip->flatness) flatnessEdit = clip->flatness;
                break;
            }
    if (clip && !clipKept) add(kClipping, clippingResource(clip->name, clip->flatness));
    if (std::any_of(doc.layers().begin(), doc.layers().end(), [](const Layer& l) { return l.link != 0; }) && !merged.links.empty()) add(1026, merged.links);
    const std::string xmp = !out.options.xmp.empty() ? out.options.xmp : doc.psd ? doc.psd->xmp : std::string();
    if (!xmp.empty()) add(1060, Bytes(xmp.begin(), xmp.end()));
    if (doc.exif && !stored(doc, 1058)) // le bloc de la photo ; celui d'un PSD est déjà dans ses ressources
        if (Bytes exif = exportExif(*doc.exif, doc.resolution, doc.width(), doc.height()); !exif.empty()) add(1058, std::move(exif));
    if (const PsdWriteOptions::Thumbnail t = out.options.later.finish ? out.options.later.finish() : out.options.thumbnail; !t.jpeg.empty()) {
        Writer w;
        const auto row = static_cast<uint32_t>((t.width * 24 + 31) / 32 * 4);
        w.u32(1); // JPEG
        w.u32(static_cast<uint32_t>(t.width));
        w.u32(static_cast<uint32_t>(t.height));
        w.u32(row);
        w.u32(row * static_cast<uint32_t>(t.height));
        w.u32(static_cast<uint32_t>(t.jpeg.size()));
        w.u16(24);
        w.u16(1);
        w.bytes(t.jpeg);
        add(1036, std::move(w.out));
    }

    // Les ressources gardées, si elles décrivent encore le document
    const Resource* colored = stored(doc, kGuides);
    const auto v2 = colored ? parseColoredGuides(*colored->data) : std::nullopt;
    const bool guidesKept = v2 && sameGuides(*v2, doc.guides);
    Samples oldSamples;
    for (uint16_t id : {kSamplers, kOldSamplers})
        if (const auto* r = stored(doc, id))
            if (const auto samples = parseSamplers(*r->data)) {
                oldSamples = *samples;
                break;
            }
    const bool samplesKept = std::equal(oldSamples.begin(), oldSamples.end(), doc.samplers.begin(), doc.samplers.end(),
                                        [](const auto& sample, const auto& value) { return sample.display == samplerInPsd(value); });
    const Resource* slices = stored(doc, kSlices);
    const auto oldSlices = slices ? parseSlices(*slices->data, layersById(doc)) : std::nullopt;
    const bool slicesKept = slices ? (oldSlices ? oldSlices->list == doc.slices : doc.slices.empty()) : doc.slices.empty();
    // Garder les données d’origine (dont les anciens formats vidéo) tant que le rapport n’a pas changé.
    const Resource* aspect = stored(doc, kPixelAspect);
    const auto oldAspect = aspect ? parsePixelAspect(*aspect->data) : std::nullopt;
    const bool aspectKept = oldAspect.value_or(1.) == doc.pixelAspect.ratio;
    if (!aspectKept && Document::PixelAspect::valid(doc.pixelAspect.ratio)) {
        Writer w;
        w.u32(2);
        w.f64(doc.pixelAspect.ratio);
        add(kPixelAspect, std::move(w.out));
    }
    const Resource* scale = stored(doc, kScale);
    const auto oldScale = scale ? parseScale(*scale->data) : std::nullopt;
    const bool scaleKept = oldScale.value_or(MeasurementScale{}) == doc.scale;
    const std::optional<Bytes> timeline = timelineBytes(doc);
    if (timeline) add(kTimeline, *timeline);
    if (doc.psd)
        for (const Resource& r : doc.psd->resources) {
            if (r.id == kTimeline && timeline) continue;
            if ((r.id == kGuides || r.id == kGuideIds) && !guidesKept) continue;
            if ((r.id == kSamplers || r.id == kOldSamplers) && !samplesKept) continue;
            if (r.id == kSlices && !slicesKept) continue;
            if (r.id == kScale && !scaleKept) continue;
            if (r.id == kPixelAspect && !aspectKept) continue;
            if (r.id == kComps && out.freshComps) continue;
            if (r.id == kClipping && !namesClip(r)) continue;
            if (r.id == kClipping && flatnessEdit) {
                // Seul le champ de la flèche change : le nom et les octets qui suivent restent
                Resource edited = r;
                Bytes b = *r.data;
                const size_t at = 1u + b[0];
                const Bytes field = clippingResource({}, *flatnessEdit);
                b.resize(std::max(b.size(), at + 4));
                std::copy(field.begin() + 1, field.begin() + 5, b.begin() + static_cast<std::ptrdiff_t>(at));
                edited.data = std::make_shared<Bytes>(std::move(b));
                res.push_back(std::move(edited));
                continue;
            }
            res.push_back(r);
        }
    // PhotoCraft n'écrit que la forme sans couleurs : Photoshop relit les nôtres dans celle-ci.
    if (!guidesKept && std::any_of(doc.guides.begin(), doc.guides.end(), [](const Guide& g) { return g.color.has_value(); })) {
        Writer w;
        w.u32(2);
        w.u32(576);
        w.u32(576);
        w.u32(static_cast<uint32_t>(doc.guides.size()));
        for (const bool vertical : {true, false})
            for (const Guide& g : doc.guides)
                if (g.vertical == vertical) {
                    const Rgba8 c = g.color.value_or(kGuideColor);
                    w.i32(static_cast<int32_t>(std::lround(g.position * 32)));
                    w.u8(vertical ? 0 : 1);
                    w.u8(0);
                    for (const uint8_t v : {c.r, c.g, c.b}) w.u8(v);
                }
        add(kGuides, std::move(w.out));
    }
    if (!scaleKept && !doc.scale.isDefault()) add(kScale, writeScale(doc.scale));
    if (!doc.countGroups.empty()) add(kCount, writeCounts(doc.countGroups));
    if (out.freshComps && !doc.comps.list.empty()) add(kComps, writeComps(doc));
    if (!samplesKept && !doc.samplers.empty()) add(kSamplers, writeSamplers(doc, oldSamples));
    if (!slicesKept && !doc.slices.empty()) add(kSlices, writeSlices(out, oldSlices.value_or(SliceList{})));
    {
        Writer w;
        w.u32(1);
        w.u8(merged.real);
        if (out.options.merged) *out.options.merged = merged.real;
        writeUnicode(w, "Adobe Photoshop"); // la version que les lecteurs attendent
        writeUnicode(w, "Adobe Photoshop 2026");
        w.u32(1);
        add(1057, std::move(w.out));
    }

    // Annotations
    const auto anno = std::find_if(out.globals.begin(), out.globals.end(), [](const Block& b) { return b.key == "Anno"; });
    std::vector<Bytes> others;
    const auto old = anno != out.globals.end() ? parseNotes(*anno->data, doc.color.cmyk.get(), &others) : std::nullopt;
    const bool notesKept = old ? sameNotes(*old, doc.notes) : doc.notes.empty();
    if (!notesKept) {
        if (anno != out.globals.end()) out.globals.erase(anno);
        if (!doc.notes.empty() || !others.empty()) out.globals.push_back({"8BIM", "Anno", share(writeNotes(doc.notes, others))});
    }

    // L'incrustation des masques ; sans section au départ, celle de Photoshop (rouge, 50 %) n'est pas écrite
    const bool usual = doc.maskOverlayColor == std::array<uint8_t, 3>{255, 0, 0} && doc.maskOverlayOpacity == 50;
    if (usual && out.file.globalMask.empty() && doc.psd) return;
    Writer w;
    w.u16(0);
    for (const uint8_t c : doc.maskOverlayColor) w.u16(static_cast<uint16_t>(c * 257));
    w.u16(0);
    w.u16(std::min<uint16_t>(doc.maskOverlayOpacity, 100));
    w.u8(128);
    w.u8(0);
    out.file.globalMask = std::move(w.out);
}

} // namespace img::psd

namespace {
// Le contenu d'un bloc de ressources, le premier de ce numéro
std::optional<std::span<const uint8_t>> resourceOf(std::span<const uint8_t> resources, uint32_t wanted)
{
    size_t at = 0;
    const auto number = [&](int n) {
        uint32_t v = 0;
        while (n--) v = v << 8 | resources[at++];
        return v;
    };
    while (at + 12 <= resources.size() && std::equal(resources.begin() + static_cast<std::ptrdiff_t>(at), resources.begin() + static_cast<std::ptrdiff_t>(at) + 4, "8BIM")) {
        at += 4;
        const uint32_t id = number(2);
        at += (resources[at] | 1u) + 1u; // le nom et sa longueur, en nombre pair
        if (at + 4 > resources.size()) break;
        const uint32_t size = number(4);
        if (size > resources.size() - at) break;
        if (id == wanted) return resources.subspan(at, size);
        at += size + size % 2;
    }
    return std::nullopt;
}
} // namespace

std::vector<img::Guide> img::resourceGuides(std::span<const uint8_t> resources)
{
    const auto guides = resourceOf(resources, 1032);
    return guides ? psd::parseGuides(*guides) : std::vector<Guide>{};
}

img::MeasurementScale img::resourceScale(std::span<const uint8_t> resources)
{
    const auto scale = resourceOf(resources, psd::kScale);
    return scale ? psd::parseScale(*scale).value_or(MeasurementScale{}) : MeasurementScale{};
}

std::vector<uint8_t> img::scaleResource(const MeasurementScale& scale)
{
    const psd::Bytes data = psd::writeScale(scale); // en nombre pair
    psd::Writer w;
    w.tag("8BIM");
    w.u16(psd::kScale);
    w.u16(0); // sans nom
    w.u32(static_cast<uint32_t>(data.size()));
    w.bytes(data);
    return std::move(w.out);
}

img::Density img::resourceDensity(std::span<const uint8_t> resources)
{
    const auto info = resourceOf(resources, 1005);
    if (!info || info->size() < 16) return {};
    const auto fixed = [&](size_t at) { // 16.16, en points par pouce quelle que soit l'unité affichée
        const auto& b = *info;
        return (static_cast<uint32_t>(b[at]) << 24 | static_cast<uint32_t>(b[at + 1]) << 16 | static_cast<uint32_t>(b[at + 2]) << 8 | b[at + 3]) / 65536.0;
    };
    return checkedDensity(fixed(0), fixed(8));
}

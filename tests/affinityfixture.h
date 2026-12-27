// Documents Affinity fabriqués pour les essais (craft-libs crates/affinity/src/synth.rs, MIT ou Apache 2.0) : ils écrivent la
// disposition que le lecteur accepte. Aucun n'a été ouvert dans Affinity.
#pragma once

#include <zlib.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace afx {

using Bytes = std::vector<uint8_t>;

template <class T> void put(Bytes& out, T v)
{
    uint8_t raw[sizeof(T)];
    std::memcpy(raw, &v, sizeof v); // petit-boutiste, comme le fichier
    out.insert(out.end(), raw, raw + sizeof v);
}
inline void put(Bytes& out, const std::string& s) { out.insert(out.end(), s.begin(), s.end()); }
inline void putTag(Bytes& out, const char* t)
{
    for (int i = 3; i >= 0; --i) out.push_back(static_cast<uint8_t>(t[i]));
}

// Une valeur : le code de son genre et ses octets, écrits l'un après l'étiquette du champ, l'autre ensuite
struct Value {
    uint8_t code = 0;
    Bytes data;
};
using Fields = std::vector<std::pair<const char*, Value>>;

inline Value u8(uint8_t v) { return {0x01, {v}}; }
inline Value u32(uint32_t v) { Value f{0x03, {}}; put(f.data, v); return f; }
inline Value i32(int32_t v) { Value f{0x07, {}}; put(f.data, v); return f; }
inline Value f64(double v) { Value f{0x0a, {}}; put(f.data, v); return f; }
inline Value flag(bool v) { return {0x29, {uint8_t(v)}}; }
inline Value choice(uint16_t id, uint16_t version = 0) { Value f{0x2a, {}}; put(f.data, id); put(f.data, version); return f; }
inline Value text(const std::string& s) { Value f{0x2b, {}}; put(f.data, uint32_t(s.size())); put(f.data, s); return f; }
inline Value numbers(const std::vector<double>& v) // 2 à 6
{
    Value f{uint8_t(0x22 + v.size()), {}};
    for (const double d : v) put(f.data, d);
    return f;
}
inline Value floats(const std::vector<float>& v) // une fiche de nombres en 32 bits, comme une couleur
{
    Value f{uint8_t(0x34 + 4 * v.size()), {}};
    for (const float d : v) put(f.data, d);
    return f;
}
inline Value doubles(const std::vector<double>& v)
{
    Value f{0x8a, {}};
    put(f.data, uint32_t(v.size()));
    for (const double d : v) put(f.data, d);
    return f;
}
inline Value ints(const std::vector<int32_t>& v)
{
    Value f{0x87, {}};
    put(f.data, uint32_t(v.size()));
    for (const int32_t d : v) put(f.data, d);
    return f;
}
inline Value choices(const std::vector<uint16_t>& v)
{
    Value f{0xaa, {}};
    put(f.data, uint32_t(v.size()));
    put(f.data, uint16_t(0)); // leur version, commune
    for (const uint16_t d : v) put(f.data, d);
    return f;
}
inline Value octets(const Bytes& v) { Value f{0x81, {}}; put(f.data, uint32_t(v.size())); f.data.insert(f.data.end(), v.begin(), v.end()); return f; }
inline Value blob(const Bytes& v) { Value f{0x2d, {}}; put(f.data, uint32_t(v.size())); f.data.insert(f.data.end(), v.begin(), v.end()); return f; }
inline Value records(uint16_t size, const std::vector<Bytes>& v)
{
    Value f{0xac, {}};
    put(f.data, uint32_t(v.size()));
    put(f.data, size);
    for (const Bytes& r : v) f.data.insert(f.data.end(), r.begin(), r.end());
    return f;
}
inline Value entry(const std::string& name) { Value f{0x33, {}}; putTag(f.data, "Data"); put(f.data, uint32_t(name.size())); put(f.data, name); return f; }
inline void putFields(Bytes& out, const Fields& fields)
{
    for (const auto& [tag, v] : fields) {
        out.push_back(v.code);
        putTag(out, tag);
        out.insert(out.end(), v.data.begin(), v.data.end());
    }
    out.push_back(0);
}
// Un objet partagé : define le décrit sous un numéro, link y renvoie
inline Value define(uint32_t id, const char* type, const Fields& fields)
{
    Value f{0x31, {1}};
    put(f.data, id);
    f.data.push_back(1);
    putTag(f.data, type);
    putFields(f.data, fields);
    return f;
}
inline Value link(uint32_t id) { Value f{0x31, {2}}; put(f.data, id); return f; }
inline Value null() { return {0x31, {0}}; }
inline uint32_t& nextId() { static uint32_t id = 100'000; return id; }
inline Value node(const char* type, const Fields& fields) { return define(++nextId(), type, fields); }
// Un objet donné sur place
inline Value object(const char* type, const Fields& fields)
{
    Value f{0x32, {1}};
    putTag(f.data, type);
    put(f.data, uint16_t(0));
    putFields(f.data, fields);
    return f;
}
inline Value positional(const std::vector<Value>& items)
{
    Value f{0x30, {}};
    for (const Value& v : items) {
        f.data.push_back(v.code);
        f.data.insert(f.data.end(), v.data.begin(), v.data.end());
    }
    f.data.push_back(0);
    return f;
}
inline Value nodes(const std::vector<Value>& items) // des objets partagés ou des renvois
{
    Value f{0xb1, {}};
    put(f.data, uint32_t(items.size()));
    for (const Value& v : items) f.data.insert(f.data.end(), v.data.begin(), v.data.end());
    return f;
}
inline Value objects(const char* type, const std::vector<Fields>& items)
{
    Value f{0xb2, {}};
    put(f.data, uint32_t(items.size()));
    putTag(f.data, type);
    put(f.data, uint16_t(0));
    for (const Fields& i : items) {
        f.data.push_back(1);
        putFields(f.data, i);
    }
    return f;
}

inline Bytes stream(const Fields& root)
{
    Bytes out{0x00, 0xFF, 'K', 'S'};
    put(out, uint16_t(2));
    putTag(out, "Pers");
    put(out, uint16_t(0));
    put(out, uint32_t(30));
    putFields(out, root);
    return out;
}

enum class Method : uint8_t { Stored, Zlib, Zstd };
struct Entry {
    std::string name;
    Bytes data;
    Method method = Method::Zlib;
    Bytes packed; // pour Zstd, la trame faite ailleurs ; vide : des blocs bruts
    uint8_t predictor = 0; // avec Zlib : 0x40 écarts d'octets, 0x80 écarts de mots de 16 bits, 0xA0 octets hauts puis bas, en écarts
};

inline Bytes predicted(Bytes b, uint8_t kind)
{
    if (kind == 0xA0) {
        const Bytes from = b;
        for (size_t i = 0; i < from.size() / 2; ++i) b[i] = from[2 * i + 1], b[from.size() / 2 + i] = from[2 * i];
    }
    if (kind == 0x80) {
        uint16_t prev = 0;
        for (size_t i = 0; i + 1 < b.size(); i += 2) {
            const auto v = static_cast<uint16_t>(b[i] | b[i + 1] << 8), d = static_cast<uint16_t>(v - prev);
            b[i] = uint8_t(d), b[i + 1] = uint8_t(d >> 8);
            prev = v;
        }
    } else if (kind) {
        uint8_t prev = 0;
        for (uint8_t& v : b) {
            const uint8_t old = v;
            v = uint8_t(v - prev);
            prev = old;
        }
    }
    return b;
}

// Une trame Zstandard sans compression : des blocs bruts de 128 Kio au plus
inline Bytes zstdRaw(const Bytes& data)
{
    Bytes out{0x28, 0xB5, 0x2F, 0xFD, 0xA0};
    put(out, uint32_t(data.size()));
    size_t at = 0;
    do {
        const size_t n = std::min<size_t>(data.size() - at, 128 << 10);
        const uint32_t head = uint32_t(n << 3) | (at + n == data.size() ? 1 : 0);
        for (int i = 0; i < 3; ++i) out.push_back(uint8_t(head >> (8 * i)));
        out.insert(out.end(), data.begin() + std::ptrdiff_t(at), data.begin() + std::ptrdiff_t(at + n));
        at += n;
    } while (at < data.size());
    return out;
}

// Un conteneur en version 12, une seule table, puis l'aperçu
inline Bytes container(const std::vector<Entry>& entries, const Bytes& thumbnail = {})
{
    Bytes out(72);
    std::memcpy(out.data(), "\x00\xFFKA\x0c\x00\x04\x00nsrP#Inf", 16);
    std::memcpy(out.data() + 64, "Prot", 4);
    Bytes table;
    uint32_t id = 0;
    for (const Entry& e : entries) {
        Bytes packed = e.method == Method::Stored ? e.data : e.packed;
        if (e.method == Method::Zlib) {
            const Bytes from = predicted(e.data, e.predictor);
            uLongf n = compressBound(uLong(from.size()));
            packed.resize(n);
            compress2(packed.data(), &n, from.data(), uLong(from.size()), 1);
            packed.resize(n);
        } else if (e.method == Method::Zstd && packed.empty()) {
            packed = zstdRaw(e.data);
        }
        put(table, ++id);
        table.push_back(0);
        put(table, uint64_t(out.size()));
        put(table, uint64_t(e.data.size()));
        put(table, uint64_t(packed.size()));
        put(table, uint32_t(crc32(0, e.data.data(), uInt(e.data.size()))));
        table.push_back(uint8_t(uint8_t(e.method) | e.predictor));
        put(table, uint64_t(0));
        put(table, uint16_t(e.name.size()));
        put(table, e.name);
        put(out, std::string("#Fil"));
        out.insert(out.end(), packed.begin(), packed.end());
    }
    const uint64_t fat = out.size();
    std::memcpy(out.data() + 16, &fat, 8);
    put(out, std::string("#FT4"));
    put(out, uint64_t(0));
    put(out, uint64_t(1'700'000'000));
    out.insert(out.end(), 24, uint8_t(0));
    put(out, uint32_t(entries.size()));
    out.insert(out.end(), 11, uint8_t(0));
    out.insert(out.end(), table.begin(), table.end());
    if (!thumbnail.empty()) {
        const uint64_t at = out.size();
        std::memcpy(out.data() + 24, &at, 8);
        put(out, std::string("\xff\xff\xff\xffThmb"));
        put(out, uint32_t(1));
        put(out, uint32_t(thumbnail.size() + 13));
        put(out, uint32_t(29));
        put(out, uint32_t(0));
        put(out, uint32_t(thumbnail.size()));
        out.push_back(1);
        out.insert(out.end(), thumbnail.begin(), thumbnail.end());
    }
    return out;
}

// ---------------------------------------------------------------- ce que les essais décrivent le plus souvent

inline Value rgb(float r, float g, float b, float a = 1) { return object("RGBA", {{"_col", floats({r, g, b, a})}}); }
inline Value solid(Value color) { return object("FilS", {{"Colr", std::move(color)}}); }
inline std::pair<const char*, Value> fill(Value paint) { return {"BFFl", objects("FDsc", {{{"FDeF", std::move(paint)}}})}; }
inline Fields shape(const char* kind, const Fields& parameters, const std::vector<double>& box, Fields more = {})
{
    Fields out{{"Shpe", object(kind, parameters)}, {"ShpB", numbers(box)}};
    out.insert(out.end(), more.begin(), more.end());
    return out;
}
struct Page {
    double w = 40, h = 16, dpi = 144;
    bool transparent = true;
    Fields more; // à la racine
};
inline Bytes document(const std::vector<Value>& layers, const Page& page = {})
{
    Fields root{{"UVCn", object("UVCn", {{"UPPI", f64(page.dpi)}})},
                {"DocR", object("DocN", {{"Chld", nodes({node("Sprd", {{"SprB", numbers({0, 0, page.w, page.h})}, {"SprT", flag(page.transparent)}, {"Chld", nodes(layers)}})})}})}};
    root.insert(root.end(), page.more.begin(), page.more.end());
    return stream(root);
}
inline Bytes file(const std::vector<Value>& layers, const Page& page = {}, std::vector<Entry> entries = {}, const Bytes& thumbnail = {}, Method method = Method::Zlib)
{
    entries.insert(entries.begin(), Entry{"doc.dat", document(layers, page), method, {}, 0});
    return container(entries, thumbnail);
}

// Deux plans de travail de 16 × 16 en x = 0 et 24, un rectangle rouge qui déborde de chacun ; marker : 0 « ABEn », 1 un
// objet « aprp » dans « phrp », 2 les deux
inline std::vector<Value> boards(int marker, bool curved = false)
{
    std::vector<Value> out;
    for (int i = 0; i < 2; ++i) {
        Fields extra{{"Desc", text(i ? "Verso" : "Recto")},
                     {"Xfrm", numbers({1, 0, i * 24.0, 0, 1, 0})},
                     {"Chld", nodes({node("ShpN", shape("ShNR", {}, {-4, -4, 20, 20}, {{"Desc", text("Rouge")}, fill(solid(rgb(1, 0, 0)))}))})}};
        if (marker != 1) extra.push_back({"ABEn", flag(true)});
        if (marker != 0) extra.push_back({"phrp", object("aprp", {})});
        out.push_back(node("ShpN", shape(curved ? "ShpE" : "ShNR", {}, {0, 0, 16, 16}, extra)));
    }
    return out;
}

inline Bytes anchor(double x, double y, uint8_t role = 0)
{
    Bytes b;
    put(b, x);
    put(b, y);
    b.push_back(0);
    b.push_back(role);
    return b;
}
// Une courbe d'un contour ; corners : (rang de fiche, rayon, sorte)
struct Corner {
    int32_t at;
    double radius;
    uint8_t kind;
};
inline Fields curve(const std::vector<Bytes>& anchors, bool closed, const std::vector<Corner>& corners = {}, const Fields& more = {})
{
    Fields data{{"Data", object("PCvD", {})}};
    data[0].second = positional({u8(0), u32(1), flag(closed), records(18, anchors)});
    if (!corners.empty()) {
        std::vector<int32_t> at;
        std::vector<double> radii;
        Bytes kinds;
        for (const Corner& c : corners) at.push_back(c.at), radii.push_back(c.radius), kinds.push_back(c.kind);
        data.push_back({"CnrD", positional({u8(0), ints(at), doubles(radii), octets(kinds)})});
    }
    Fields out{{"Crvs", object("PCvD", data)}};
    out.insert(out.end(), more.begin(), more.end());
    return out;
}

// Un texte artistique ou en cadre ; chaque plage : la fin et le corps
struct Run {
    int32_t end;
    double size;
    std::string family = "Noto Sans";
    double across = 1;
    int32_t under = 0, strike = 0;
    std::vector<Fields> features = {};
};
struct Para {
    int32_t end;
    std::vector<int32_t> ints;
    std::vector<double> numbers;
};
inline Fields story(const std::string& chars, const std::vector<Run>& runs, int32_t align, bool frame, const Fields& more = {}, const std::vector<Para>& paras = {}, const Fields& holder = {})
{
    Fields place{{"FrmB", numbers({10, 20, 110, 70})}, {"ArtV", f64(18)}};
    place.insert(place.end(), holder.begin(), holder.end());
    std::vector<Fields> formats;
    for (const Para& p : paras) formats.push_back({{"Indx", i32(p.end)}, {"Item", object("PAtt", {{"Ints", ints(p.ints)}, {"Doub", doubles(p.numbers)}})}});
    if (paras.empty()) formats.push_back({{"Item", object("PAtt", {{"Ints", ints({align, 1})}})}});
    std::vector<Fields> attributes;
    for (const Run& r : runs) {
        std::vector<double> d(14);
        d[0] = r.size, d[4] = 0.025, d[10] = r.across;
        attributes.push_back({{"Indx", i32(r.end)},
                              {"Item", object("GAtt", {{"DFnt", object("Font", {{"Famy", text(r.family)}, {"Post", text("NotoSans-Regular")}, {"Wegt", i32(700)}, {"Ital", flag(true)}})},
                                                       {"Doub", doubles(d)},
                                                       {"Ints", ints({r.under, r.strike, 0, 0, 0})},
                                                       {"Objs", nodes({node("FilS", {{"Colr", rgb(0.2f, 0.4f, 0.6f)}}), node("FilN", {}), node("Nada", {}), node("Nada", {}), node("Nada", {}), node("Nada", {}), node("Nada", {}),
                                                                       node("OtAt", {{"Setn", objects("OtSt", r.features)}})})}})}});
    }
    Fields out{{"StSt", object("Stry", {{"Blok", nodes({node("StBl", {{"Glyp", object("GStr", {{"Utf8", text(chars)}})},
                                                                        {"GAtt", object("GlAS", {{"Runs", objects("GlAR", attributes)}})},
                                                                        {"PAtt", object("PaAS", {{"Runs", objects("PaAR", formats)}})}})})}})},
               {"TxtH", object(frame ? "FrFr" : "ArFr", place)}};
    out.insert(out.end(), more.begin(), more.end());
    return out;
}

// Un bitmap en tuiles de 256 octets de côté : states et tiles pour chaque couche (0 vide, 2 plein, 4 enregistrée)
struct Plane {
    Bytes states;
    std::vector<std::string> tiles;
};
inline Value bitmap(int32_t w, int32_t h, uint16_t format, const std::vector<Plane>& planes)
{
    static const char* const kStates[] = {"Sta1", "Sta2", "Sta3", "Sta4", "Sta5"};
    static const char* const kTiles[] = {"Idx1", "Idx2", "Idx3", "Idx4", "Idx5"};
    Fields f{{"BmpW", i32(w)}, {"BmpH", i32(h)}, {"Frmt", choice(format)}};
    for (size_t i = 0; i < planes.size(); ++i) {
        f.push_back({kStates[i], octets(planes[i].states)});
        std::vector<Fields> tiles;
        for (const std::string& t : planes[i].tiles) tiles.push_back({{"Data", entry(t)}});
        f.push_back({kTiles[i], objects("Blck", tiles)});
    }
    return node("DyBm", f);
}

} // namespace afx

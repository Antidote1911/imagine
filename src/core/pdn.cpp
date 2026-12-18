#include "pdn.h"

#include "nativepixels.h"
#include "translate.h"

#include <zlib.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <new>
#include <optional>
#include <stdexcept>
#include <unordered_map>

namespace img {

namespace {

// Limites de craft-pdn
constexpr size_t kMaxPixelBytes = size_t(1) << 30; // canevas, et tous les blocs de pixels ensemble
constexpr size_t kMaxLayers = 1024;
constexpr size_t kMaxNameBytes = 64 * 1024;
constexpr size_t kMaxTotalNameBytes = 4 * 1024 * 1024;
// Flux NRBF : enregistrements et membres, octets de chaînes, imbrication et chaînes de renvois
constexpr size_t kMaxItems = 1000000;
constexpr size_t kMaxStrings = size_t(64) << 20;
constexpr size_t kMaxDepth = 64;

struct PdnError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

[[noreturn]] void fail(const std::string& why) { throw PdnError(why); }
std::string tr(const char* text) { return translate("core", text); }

struct Reader {
    const std::vector<uint8_t>& bytes;
    size_t pos = 0;
    const uint8_t* take(size_t n)
    {
        if (pos > bytes.size() || n > bytes.size() - pos) fail(tr("document tronqué"));
        const uint8_t* p = bytes.data() + pos;
        pos += n;
        return p;
    }
    uint8_t byte() { return *take(1); }
    int32_t leI32()
    {
        const uint8_t* p = take(4);
        return static_cast<int32_t>(uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24);
    }
    size_t beU32()
    {
        const uint8_t* p = take(4);
        return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
    }
    size_t count()
    {
        const int32_t n = leI32();
        if (n < 0) fail(tr("nombre négatif"));
        if (static_cast<size_t>(n) > kMaxItems) fail(tr("tableau ou classe sérialisés trop grands"));
        return static_cast<size_t>(n);
    }
};

// ---------------------------------------------------------------- MS-NRBF, sous-ensemble de données
// Le flux devient un graphe de valeurs ; les renvois restent des identifiants

struct Class {
    std::string name;
    std::vector<std::string> names;
    std::vector<std::optional<uint8_t>> primitives;
};

struct Value {
    // Null : une référence nulle, et les primitifs que le lecteur saute (doubles, flottants)
    enum Kind { Null, Bool, Int, String, Ref, Array, Object } kind = Null;
    bool b = false;
    int64_t i = 0; // tous les entiers ; un entier non signé de 64 bits et une date gardent leurs bits
    std::string s;
    int32_t ref = 0;
    std::vector<Value> items; // tableau, ou membres d'un objet
    std::shared_ptr<const Class> cls;

    static Value null() { return {}; }
    static Value boolean(bool v)
    {
        Value x;
        x.kind = Bool;
        x.b = v;
        return x;
    }
    static Value integer(int64_t v)
    {
        Value x;
        x.kind = Int;
        x.i = v;
        return x;
    }
    static Value string(std::string v)
    {
        Value x;
        x.kind = String;
        x.s = std::move(v);
        return x;
    }
    static Value reference(int32_t id)
    {
        Value x;
        x.kind = Ref;
        x.ref = id;
        return x;
    }
};

struct Graph {
    Value root;
    std::unordered_map<int32_t, Value> objects;
    std::vector<int32_t> order;

    const Value& resolve(const Value& v) const
    {
        const Value* p = &v;
        for (size_t k = 0; k < kMaxDepth; ++k) {
            if (p->kind != Value::Ref) return *p;
            const auto it = objects.find(p->ref);
            if (it == objects.end()) fail(tr("renvoi vers un objet absent"));
            p = &it->second;
        }
        fail(tr("renvoi cyclique ou trop profond"));
    }
    const Value& object(const Value& v) const
    {
        const Value& o = resolve(v);
        if (o.kind != Value::Object) fail(tr("objet sérialisé attendu"));
        return o;
    }
    const std::string& className(const Value& v) const { return object(v).cls->name; }
    const Value* optionalField(const Value& v, const std::string& name) const
    {
        const Value& o = object(v);
        const auto& names = o.cls->names;
        const auto it = std::find(names.begin(), names.end(), name);
        if (it == names.end()) return nullptr;
        const size_t i = static_cast<size_t>(it - names.begin());
        return i < o.items.size() ? &o.items[i] : nullptr;
    }
    const Value& field(const Value& v, const std::string& name) const
    {
        const Value* f = optionalField(v, name);
        if (!f) fail(arg(tr("champ %1 absent"), name));
        return *f;
    }
    int64_t integer(const Value& v) const
    {
        const Value& r = resolve(v);
        if (r.kind != Value::Int) fail(tr("entier attendu"));
        return r.i;
    }
    bool boolean(const Value& v) const
    {
        const Value& r = resolve(v);
        if (r.kind != Value::Bool) fail(tr("booléen attendu"));
        return r.b;
    }
    const std::string& string(const Value& v) const
    {
        const Value& r = resolve(v);
        if (r.kind != Value::String) fail(tr("chaîne attendue"));
        return r.s;
    }
    const std::vector<Value>& array(const Value& v) const
    {
        const Value& r = resolve(v);
        if (r.kind != Value::Array) fail(tr("tableau attendu"));
        return r.items;
    }
};

struct Parser {
    Reader& reader;
    Graph graph;
    std::unordered_map<int32_t, std::shared_ptr<const Class>> classes;
    size_t items = 0, strings = 0;

    void budget(size_t n)
    {
        items += n;
        if (items > kMaxItems) fail(tr("trop d'objets ou de membres sérialisés"));
    }

    std::string string()
    {
        size_t len = 0;
        for (int shift = 0; shift < 35; shift += 7) {
            const uint8_t b = reader.byte();
            if (shift == 28 && b > 7) fail(tr("longueur de chaîne invalide"));
            len |= static_cast<size_t>(b & 127) << shift;
            if (!(b & 128)) {
                strings += len;
                if (strings > kMaxStrings) fail(tr("chaînes sérialisées trop grandes"));
                const uint8_t* p = reader.take(len);
                std::string s(reinterpret_cast<const char*>(p), len);
                if (!validUtf8(s)) fail(tr("chaîne UTF-8 invalide"));
                return s;
            }
        }
        fail(tr("longueur de chaîne invalide"));
    }

    static bool validUtf8(const std::string& s)
    {
        size_t i = 0;
        while (i < s.size()) {
            const uint8_t c = static_cast<uint8_t>(s[i]);
            if (c < 0x80) {
                ++i;
                continue;
            }
            size_t n = 0;
            uint32_t cp = 0;
            if (c >= 0xc2 && c <= 0xdf) n = 1, cp = c & 0x1f;
            else if (c >= 0xe0 && c <= 0xef) n = 2, cp = c & 0x0f;
            else if (c >= 0xf0 && c <= 0xf4) n = 3, cp = c & 0x07;
            else return false;
            if (s.size() - i <= n) return false;
            for (size_t k = 1; k <= n; ++k) {
                const uint8_t d = static_cast<uint8_t>(s[i + k]);
                if ((d & 0xc0) != 0x80) return false;
                cp = cp << 6 | (d & 0x3f);
            }
            if ((n == 2 && (cp < 0x800 || (cp >= 0xd800 && cp <= 0xdfff))) || (n == 3 && (cp < 0x10000 || cp > 0x10ffff))) return false;
            i += n + 1;
        }
        return true;
    }

    Value primitive(uint8_t tag)
    {
        const auto le = [&](size_t n) {
            const uint8_t* p = reader.take(n);
            uint64_t v = 0;
            for (size_t k = 0; k < n; ++k) v |= uint64_t(p[k]) << (8 * k);
            return v;
        };
        switch (tag) {
        case 1: {
            const uint8_t b = reader.byte();
            if (b > 1) fail(tr("booléen invalide"));
            return Value::boolean(b == 1);
        }
        case 2: return Value::integer(reader.byte());
        case 3: {
            const uint8_t first = reader.byte();
            size_t len = 0;
            if (first <= 0x7f) len = 1;
            else if (first >= 0xc2 && first <= 0xdf) len = 2;
            else if (first >= 0xe0 && first <= 0xef) len = 3;
            else fail(tr("caractère invalide"));
            std::string s(1, static_cast<char>(first));
            const uint8_t* rest = reader.take(len - 1);
            s.append(reinterpret_cast<const char*>(rest), len - 1);
            if (!validUtf8(s)) fail(tr("caractère invalide"));
            return Value::string(std::move(s));
        }
        case 5:
        case 18: return Value::string(string());
        case 6: reader.take(8); return Value::null();
        case 7: return Value::integer(static_cast<int16_t>(le(2)));
        case 8: return Value::integer(static_cast<int32_t>(le(4)));
        case 9:
        case 12: return Value::integer(static_cast<int64_t>(le(8)));
        case 10: return Value::integer(static_cast<int8_t>(reader.byte()));
        case 11: reader.take(4); return Value::null();
        case 13:
        case 16: return Value::integer(static_cast<int64_t>(le(8)));
        case 14: return Value::integer(static_cast<int64_t>(le(2)));
        case 15: return Value::integer(static_cast<int64_t>(le(4)));
        case 17: return Value::null();
        default: fail(arg(tr("type primitif %1 non pris en charge"), std::to_string(tag)));
        }
    }

    std::optional<uint8_t> typeInfo(uint8_t tag)
    {
        switch (tag) {
        case 0: return reader.byte();
        case 1:
        case 2:
        case 5:
        case 6: return std::nullopt;
        case 3: string(); return std::nullopt;
        case 4:
            string();
            reader.leI32();
            return std::nullopt;
        case 7: reader.byte(); return std::nullopt;
        default: fail(arg(tr("type binaire %1 non pris en charge"), std::to_string(tag)));
        }
    }

    void reserve(int32_t id)
    {
        if (id == 0 || !graph.objects.emplace(id, Value::null()).second) fail(tr("identifiant d'objet nul ou en double"));
        graph.order.push_back(id);
    }

    Value value(size_t depth)
    {
        for (;;) {
            const uint8_t tag = reader.byte();
            if (tag == 12) record(tag, depth);
            else return record(tag, depth);
        }
    }

    Value object(int32_t id, const std::shared_ptr<const Class>& cls, size_t depth)
    {
        reserve(id);
        budget(cls->names.size());
        Value o;
        o.kind = Value::Object;
        o.cls = cls;
        o.items.reserve(cls->names.size());
        for (const auto& p : cls->primitives) o.items.push_back(p ? primitive(*p) : value(depth + 1));
        graph.objects[id] = std::move(o);
        return Value::reference(id);
    }

    Value array(int32_t id, size_t len, std::optional<uint8_t> prim, size_t depth)
    {
        reserve(id);
        budget(len);
        if (prim == uint8_t(2)) { // le contenu d'un tableau d'octets n'est pas gardé
            reader.take(len);
            return Value::reference(id);
        }
        Value a;
        a.kind = Value::Array;
        while (a.items.size() < len) {
            if (prim) {
                a.items.push_back(primitive(*prim));
                continue;
            }
            const uint8_t tag = reader.byte();
            if (tag == 13 || tag == 14) {
                const size_t n = tag == 13 ? reader.byte() : reader.count();
                if (n == 0 || n > len - a.items.size()) fail(tr("suite de valeurs nulles invalide dans un tableau"));
                a.items.resize(a.items.size() + n);
            } else if (tag == 12) {
                record(tag, depth + 1);
            } else {
                a.items.push_back(record(tag, depth + 1));
            }
        }
        graph.objects[id] = std::move(a);
        return Value::reference(id);
    }

    Value record(uint8_t tag, size_t depth)
    {
        budget(1);
        if (depth > kMaxDepth) fail(tr("objets sérialisés trop imbriqués"));
        switch (tag) {
        case 1: {
            const int32_t id = reader.leI32(), metadata = reader.leI32();
            const auto it = classes.find(metadata);
            if (it == classes.end()) fail(tr("métadonnées de classe absentes"));
            const std::shared_ptr<const Class> cls = it->second;
            return object(id, cls, depth);
        }
        case 2:
        case 3:
        case 4:
        case 5: {
            const int32_t id = reader.leI32();
            auto cls = std::make_shared<Class>();
            cls->name = string();
            const size_t count = reader.count();
            budget(count);
            for (size_t k = 0; k < count; ++k) cls->names.push_back(string());
            if (tag >= 4) {
                const uint8_t* types = reader.take(count);
                const std::vector<uint8_t> t(types, types + count);
                for (const uint8_t ty : t) cls->primitives.push_back(typeInfo(ty));
            } else {
                cls->primitives.assign(count, std::nullopt);
            }
            if (tag == 3 || tag == 5) reader.leI32(); // bibliothèque
            if (!classes.emplace(id, cls).second) fail(tr("métadonnées de classe en double"));
            return object(id, cls, depth);
        }
        case 6: {
            const int32_t id = reader.leI32();
            reserve(id);
            graph.objects[id] = Value::string(string());
            return Value::reference(id);
        }
        case 7: {
            const int32_t id = reader.leI32();
            const uint8_t kind = reader.byte();
            const size_t rank = reader.count();
            if (kind > 5 || rank == 0 || rank > 32) fail(tr("dimensions de tableau invalides"));
            size_t len = 1;
            for (size_t k = 0; k < rank; ++k) {
                const size_t n = reader.count();
                if (n != 0 && len > SIZE_MAX / n) fail(tr("taille de tableau trop grande"));
                len *= n;
            }
            if (kind >= 3)
                for (size_t k = 0; k < rank; ++k)
                    if (reader.leI32() != 0) fail(tr("les bornes inférieures non nulles des tableaux ne sont pas prises en charge"));
            const uint8_t t = reader.byte();
            return array(id, len, typeInfo(t), depth);
        }
        case 8: return primitive(reader.byte());
        case 9: return Value::reference(reader.leI32());
        case 10: return Value::null();
        case 12:
            reader.leI32();
            string();
            return Value::null();
        case 15:
        case 16:
        case 17: {
            const int32_t id = reader.leI32();
            const size_t len = reader.count();
            const std::optional<uint8_t> prim = tag == 15 ? std::optional<uint8_t>(reader.byte()) : std::nullopt;
            return array(id, len, prim, depth);
        }
        default: fail(arg(tr("enregistrement NRBF %1 non pris en charge"), std::to_string(tag)));
        }
    }
};

// Du premier enregistrement (en-tête) à celui de fin
Graph parseNrbf(Reader& reader)
{
    if (reader.byte() != 0) fail(tr("en-tête du flux NRBF absent"));
    const int32_t root = reader.leI32();
    reader.leI32();
    if (root == 0 || reader.leI32() != 1 || reader.leI32() != 0) fail(tr("version du flux NRBF non prise en charge"));
    Parser p{reader, {}, {}, 0, 0};
    p.graph.root = Value::reference(root);
    for (;;) {
        const uint8_t tag = reader.byte();
        if (tag == 11) break;
        p.record(tag, 0);
    }
    p.graph.resolve(p.graph.root);
    return std::move(p.graph);
}

// ---------------------------------------------------------------- document

// Les modes de Paint.NET (LayerBlendMode), dans leur ordre ; name : celui des anciens fichiers
// (PaintDotNet.UserBlendOps+<name>BlendOp)
struct PdnMode {
    const char* name;
    BlendMode mode;
    const char* label;   // nom français dans Paint.NET
    int approx;          // 0 exact, 1 formule de Paint.NET approchée, 2 sans équivalent (Normal)
};
constexpr PdnMode kModes[] = {
    {"Normal", BlendMode::Normal, "Normal", 0},
    {"Multiply", BlendMode::Multiply, "Produit", 0},
    {"Additive", BlendMode::Add, "Additif", 0},
    {"ColorBurn", BlendMode::ColorBurn, "Densité couleur +", 1},
    {"ColorDodge", BlendMode::ColorDodge, "Densité couleur −", 1},
    {"Reflect", BlendMode::Normal, "Réflexion", 2},
    {"Glow", BlendMode::Normal, "Lueur", 2},
    {"Overlay", BlendMode::Overlay, "Incrustation", 0},
    {"Difference", BlendMode::Difference, "Différence", 0},
    {"Negation", BlendMode::Normal, "Négation", 2},
    {"Lighten", BlendMode::Lighten, "Éclaircir", 0},
    {"Darken", BlendMode::Darken, "Assombrir", 0},
    {"Screen", BlendMode::Screen, "Écran", 0},
    {"Xor", BlendMode::Normal, "Ou exclusif", 2},
};

size_t count(const Graph& g, const Value& object, const std::string& field)
{
    const int64_t v = g.integer(g.field(object, field));
    if (v < 0) fail(arg(tr("%1 invalide"), field));
    return static_cast<size_t>(v);
}

const PdnMode& blend(const Graph& g, const Value& layer, const Value& props)
{
    if (const Value* mode = g.optionalField(props, "blendMode")) {
        const Value& r = g.resolve(*mode);
        const int64_t n = r.kind == Value::Int ? r.i : g.integer(g.field(*mode, "value__"));
        if (n < 0 || static_cast<size_t>(n) >= std::size(kModes)) fail(arg(tr("mode de fusion %1 non pris en charge"), std::to_string(n)));
        return kModes[n];
    }
    const std::string& op = g.className(g.field(g.field(layer, "properties"), "blendOp"));
    const std::string prefix = "PaintDotNet.UserBlendOps+", suffix = "BlendOp";
    if (op.size() > prefix.size() + suffix.size() && op.compare(0, prefix.size(), prefix) == 0 && op.compare(op.size() - suffix.size(), suffix.size(), suffix) == 0) {
        const std::string name = op.substr(prefix.size(), op.size() - prefix.size() - suffix.size());
        for (const PdnMode& m : kModes)
            if (name == m.name) return m;
    }
    fail(arg(tr("opération de fusion %1 non prise en charge"), op));
}

// Un bloc de pixels : ses morceaux numérotés dans leur ordre du fichier, chacun son flux gzip (somme vérifiée) ou brut
std::vector<uint8_t> pixels(Reader& reader, size_t length)
{
    const uint8_t version = reader.byte();
    if (version > 1) fail(arg(tr("compression de pixels %1 non prise en charge"), std::to_string(version)));
    const size_t chunk = reader.beU32();
    if (chunk == 0) fail(tr("taille de morceau de pixels nulle"));
    const size_t chunks = (length + chunk - 1) / chunk;
    if (chunks > 1000000) fail(tr("trop de morceaux de pixels"));
    // Les morceaux bruts contiennent tous les octets : un fichier plus court est tronqué, refusé avant l'allocation
    if (version == 1 && reader.bytes.size() - reader.pos < length) fail(tr("pixels non compressés tronqués"));
    std::vector<bool> seen(chunks, false);
    std::vector<uint8_t> data(length, 0);
    for (size_t k = 0; k < chunks; ++k) {
        const size_t index = reader.beU32();
        if (index >= chunks) fail(tr("numéro de morceau de pixels hors limites"));
        if (seen[index]) fail(tr("morceau de pixels en double"));
        seen[index] = true;
        const size_t size = reader.beU32();
        const uint8_t* raw = reader.take(size);
        const size_t start = index * chunk;
        if (start > length) fail(tr("morceau de pixels hors du bloc"));
        const size_t n = std::min(chunk, length - start);
        uint8_t* dst = data.data() + start;
        if (version == 0) {
            z_stream z{};
            if (inflateInit2(&z, 15 + 16) != Z_OK) fail(tr("zlib indisponible"));
            z.next_in = const_cast<Bytef*>(raw);
            z.avail_in = static_cast<uInt>(size);
            z.next_out = dst;
            z.avail_out = static_cast<uInt>(n);
            int r = inflate(&z, Z_FINISH);
            uint8_t extra = 0;
            if (r != Z_STREAM_END && r != Z_DATA_ERROR && z.avail_out == 0) {
                // Le morceau est plein : un octet de plus ne doit pas venir, et la somme de contrôle doit suivre
                z.next_out = &extra;
                z.avail_out = 1;
                r = inflate(&z, Z_FINISH);
                if (z.avail_out == 0) r = Z_BUF_ERROR;
            }
            const bool full = z.total_out == n, rest = z.avail_in != 0;
            inflateEnd(&z);
            if (r != Z_STREAM_END || !full) fail(tr("morceau de pixels gzip invalide"));
            if (rest) fail(tr("le morceau de pixels a des données en trop"));
        } else {
            if (size != n) fail(tr("taille de morceau de pixels non compressé incorrecte"));
            std::memcpy(dst, raw, n);
        }
    }
    return data;
}

} // namespace

bool isPdn(const std::vector<uint8_t>& bytes) { return bytes.size() >= 4 && std::memcmp(bytes.data(), "PDN3", 4) == 0; }

bool readPdn(const std::vector<uint8_t>& bytes, Document& doc, std::string& error, std::vector<std::string>* warnings)
{
    try {
        Reader reader{bytes, 0};
        if (std::memcmp(reader.take(4), "PDN3", 4) != 0) fail(tr("signature non prise en charge (PDN3 attendue)"));
        const uint8_t* hs = reader.take(3);
        reader.take(size_t(hs[0]) | size_t(hs[1]) << 8 | size_t(hs[2]) << 16); // en-tête XML
        const uint8_t* v = reader.take(2);
        if (v[0] != 0 || v[1] != 1) fail(tr("version de sérialisation PDN3 non prise en charge"));
        const Graph graph = parseNrbf(reader);
        const Value& root = graph.root;
        if (graph.className(root) != "PaintDotNet.Document") fail(tr("l'objet racine n'est pas un document Paint.NET"));
        const size_t width = count(graph, root, "width"), height = count(graph, root, "height");
        if (width == 0 || height == 0 || width > INT32_MAX || height > INT32_MAX || width * 4 > kMaxPixelBytes / height)
            fail(tr("le canevas est vide ou dépasse la limite de 1 Gio"));
        const size_t rowBytes = width * 4;
        const Value& list = graph.field(root, "layers");
        const std::vector<Value>& items = graph.array(graph.field(list, "ArrayList+_items"));
        const size_t len = count(graph, list, "ArrayList+_size");
        if (len == 0 || len > kMaxLayers) fail(tr("le document doit avoir de 1 à 1024 calques de pixels"));
        if (len > items.size()) fail(tr("la liste des calques annonce plus de calques que son tableau"));
        // Bloc de mémoire vers le pas des surfaces qui s'en servent
        std::unordered_map<int32_t, size_t> layouts;
        struct Source {
            int32_t block;
            std::string name;
            bool visible;
            uint8_t opacity;
            const PdnMode* mode;
        };
        std::vector<Source> sources;
        size_t nameBytes = 0;
        for (size_t i = 0; i < len; ++i) {
            const Value& layer = items[i];
            if (graph.className(layer) != "PaintDotNet.BitmapLayer") fail(tr("seuls les calques de pixels PDN3 sont pris en charge"));
            if (count(graph, layer, "Layer+width") != width || count(graph, layer, "Layer+height") != height)
                fail(tr("la taille d'un calque ne correspond pas au canevas"));
            const Value& surface = graph.field(layer, "surface");
            if (graph.className(surface) != "PaintDotNet.Surface" || count(graph, surface, "width") != width || count(graph, surface, "height") != height)
                fail(tr("surface de pixels invalide"));
            const size_t stride = count(graph, surface, "stride");
            if (stride < rowBytes) fail(tr("le pas de la surface est trop court pour des pixels BVRA 32 bits"));
            const Value& scan0 = graph.field(surface, "scan0");
            if (scan0.kind != Value::Ref) fail(tr("renvoi vers la mémoire des pixels absent"));
            if (const auto [it, added] = layouts.emplace(scan0.ref, stride); !added && it->second != stride)
                fail(tr("une mémoire de pixels partagée a des pas différents"));
            const Value& props = graph.field(layer, "Layer+properties");
            const size_t opacity = count(graph, props, "opacity");
            if (opacity > 255) fail(tr("l'opacité dépasse 255"));
            const std::string& name = graph.string(graph.field(props, "name"));
            if (name.size() > kMaxNameBytes) fail(tr("nom de calque trop long"));
            nameBytes += name.size();
            if (nameBytes > kMaxTotalNameBytes) fail(tr("les noms des calques dépassent la limite"));
            const bool visible = graph.boolean(graph.field(props, "visible"));
            sources.push_back({scan0.ref, name, visible, static_cast<uint8_t>(opacity), &blend(graph, layer, props)});
        }
        // Toutes les allocations vérifiées avant le décodage du premier bloc
        struct Block {
            size_t length, stride;
        };
        std::vector<Block> blocks;
        std::unordered_map<int32_t, size_t> indexOf;
        size_t total = 0;
        for (const int32_t id : graph.order) {
            const Value& block = graph.objects.at(id);
            if (block.kind != Value::Object || block.cls->name != "PaintDotNet.MemoryBlock") continue;
            const size_t length = count(graph, block, "length64");
            const auto it = layouts.find(id);
            if (it == layouts.end()) fail(tr("bloc de mémoire de pixels sans surface"));
            if (it->second > SIZE_MAX / height || length != it->second * height) fail(tr("la longueur de la mémoire des pixels ne correspond pas à la surface"));
            if (graph.boolean(graph.field(block, "hasParent")) || !graph.boolean(graph.field(block, "deferred")))
                fail(tr("mémoire de pixels non différée ou avec parent non prise en charge"));
            total += length;
            if (total > kMaxPixelBytes) fail(tr("les pixels décodés dépassent la limite de 1 Gio"));
            indexOf[id] = blocks.size();
            blocks.push_back({length, it->second});
        }
        std::vector<size_t> surfaceOf;
        for (const Source& s : sources) {
            const auto it = indexOf.find(s.block);
            if (it == indexOf.end()) fail(tr("bloc de mémoire de pixels absent"));
            surfaceOf.push_back(it->second);
        }
        // Les tuiles du document en plus des pixels décodés (règle de PhotoCraft)
        const size_t tiles = ((width + kTile - 1) / kTile) * ((height + kTile - 1) / kTile) * static_cast<size_t>(kTile) * kTile * 4;
        if (tiles > kMaxPixelBytes || total + tiles * blocks.size() > kMaxPixelBytes) fail(tr("les pixels décodés dépassent la limite de 1 Gio"));

        Document out(static_cast<int>(width), static_cast<int>(height));
        std::vector<TileBuffer> surfaces;
        std::vector<float> row(width * 4);
        for (const Block& b : blocks) {
            const std::vector<uint8_t> data = pixels(reader, b.length);
            TileBuffer t;
            for (size_t y = 0; y < height; ++y) {
                const uint8_t* s = data.data() + y * b.stride;
                for (size_t x = 0; x < width; ++x) { // B, V, R, A droits
                    row[x * 4] = s[x * 4 + 2] / 255.f;
                    row[x * 4 + 1] = s[x * 4 + 1] / 255.f;
                    row[x * 4 + 2] = s[x * 4] / 255.f;
                    row[x * 4 + 3] = s[x * 4 + 3] / 255.f;
                }
                writeRgba(t, nullptr, {0, static_cast<int>(y), static_cast<int>(width), 1}, row.data());
            }
            t.pruneEmpty();
            surfaces.push_back(std::move(t));
        }
        if (reader.pos != bytes.size()) fail(tr("données en trop à la fin du fichier"));

        std::vector<std::string> notes;
        std::vector<Layer> layers;
        for (size_t i = 0; i < sources.size(); ++i) {
            const Source& s = sources[i];
            Layer l;
            l.name = s.name;
            l.visible = s.visible;
            l.opacity = s.opacity;
            l.blend = s.mode->mode;
            l.pixels = surfaces[surfaceOf[i]];
            const auto note = [&](const std::string& m) {
                if (std::find(notes.begin(), notes.end(), m) == notes.end()) notes.push_back(m);
            };
            if (s.mode->approx == 1) note(arg(tr("le mode « %1 » de Paint.NET a sa propre formule ; il s'ouvre dans le mode de Photoshop le plus proche"), tr(s.mode->label)));
            else if (s.mode->approx == 2) note(arg(tr("le mode « %1 » de Paint.NET n'a pas d'équivalent ; ses calques s'ouvrent en mode Normal"), tr(s.mode->label)));
            layers.push_back(std::move(l));
        }
        if (const Value* meta = graph.optionalField(root, "userMetadataItems"))
            if (graph.resolve(*meta).kind != Value::Null && !graph.array(*meta).empty()) notes.push_back(tr("les métadonnées du document Paint.NET n'ont pas été importées"));
        const int active = static_cast<int>(layers.size()) - 1;
        out.restore(std::move(layers), active);
        doc = std::move(out);
        if (warnings) *warnings = std::move(notes);
        return true;
    } catch (const PdnError& e) {
        error = arg(tr("document Paint.NET invalide : %1"), e.what());
    } catch (const std::bad_alloc&) {
        error = tr("document Paint.NET invalide : mémoire insuffisante");
    } catch (const std::length_error&) {
        error = tr("document Paint.NET invalide : mémoire insuffisante");
    }
    return false;
}

} // namespace img

#include "descriptor.h"

#include <algorithm>

namespace img::psd {
namespace {

constexpr int kMaxDepth = 64;

// Le parcours est commun au PSD et aux descripteurs de calques des TIFF Intel.
// Ce lecteur ne revient jamais en arrière. Chaque champ numérique est inversé une seule fois.
class IntelReader : public Reader {
    std::span<uint8_t> data_;
    IntelDirection direction_;
    template<class T> T field(size_t n, T (Reader::*read)())
    {
        if (n > remaining()) throw PsdError(translate("core", "fin de fichier inattendue"));
        auto bytes = data_.subspan(pos(), n);
        // Reader interprète le champ en ordre PSD, avant ou après l'inversion.
        if (direction_ == IntelDirection::Read) std::reverse(bytes.begin(), bytes.end());
        T value = (this->*read)();
        if (direction_ == IntelDirection::Write) std::reverse(bytes.begin(), bytes.end());
        return value;
    }
public:
    IntelReader(std::span<uint8_t> data, IntelDirection direction) : Reader(data), data_(data), direction_(direction) {}
    uint16_t u16() { return field(2, &Reader::u16); }
    uint32_t u32() { return field(4, &Reader::u32); }
    int32_t i32() { return field(4, &Reader::i32); }
    uint64_t u64() { return field(8, &Reader::u64); }
    double f64() { return field(8, &Reader::f64); }
    std::string tag() { return field(4, &Reader::tag); }
};

template<class R> std::string readId(R& r)
{
    const uint32_t n = r.u32();
    if (!n) return r.tag();
    const View v = r.bytes(n);
    return std::string(v.begin(), v.end());
}

void writeId(Writer& w, const std::string& id)
{
    // Photoshop n'abrège pas ces identifiants de quatre lettres.
    const bool code = id.size() == 4 && id != "warp" && id != "list" && id != "time" && id != "flow" &&
                      id != "size" && id != "blue";
    w.u32(code ? 0 : static_cast<uint32_t>(id.size()));
    w.tag(id);
}

template<class R> std::string readText(R& r, bool& nul)
{
    std::vector<uint16_t> units(r.count(r.u32(), 2));
    for (uint16_t& u : units) u = r.u16();
    nul = !units.empty() && units.back() == 0;
    return fromUtf16(units);
}

template<class R> Descriptor readAt(R& r, int depth, std::string_view dataKey = {}, View* data = nullptr);

template<class R> Value readValue(R& r, int depth, View* data = nullptr)
{
    if (depth > kMaxDepth) throw PsdError(translate("core", "descripteur trop profond"));
    const std::string t = r.tag();
    Value v;
    const auto raw = [&] {
        const View b = r.bytes(r.u32());
        v.raw.assign(b.begin(), b.end());
    };
    if (t == "Objc" || t == "GlbO") {
        v.type = t == "Objc" ? Value::Type::Object : Value::Type::GlobalObject;
        v.object.push_back(readAt(r, depth + 1));
    } else if (t == "VlLs") {
        v.type = Value::Type::List;
        const size_t n = r.count(r.u32(), 5);
        for (size_t i = 0; i < n; ++i) v.list.push_back(readValue(r, depth + 1));
    } else if (t == "doub") {
        v.type = Value::Type::Double;
        v.number = r.f64();
    } else if (t == "UntF") {
        v.type = Value::Type::Unit;
        v.text = r.tag();
        v.number = r.f64();
    } else if (t == "UnFl") {
        v.type = Value::Type::Units;
        v.text = r.tag();
        v.numbers.resize(r.count(r.u32(), 8));
        for (double& d : v.numbers) d = r.f64();
    } else if (t == "TEXT") {
        v.type = Value::Type::Text;
        v.text = readText(r, v.nul);
    } else if (t == "enum") {
        v.type = Value::Type::Enum;
        v.text = readId(r);
        v.id = readId(r);
    } else if (t == "long") {
        v.type = Value::Type::Integer;
        v.number = r.i32();
    } else if (t == "comp") {
        v.type = Value::Type::Large;
        v.large = static_cast<int64_t>(r.u64());
        v.number = static_cast<double>(v.large);
    } else if (t == "bool") {
        v.type = Value::Type::Boolean;
        v.number = r.u8() != 0;
    } else if (t == "type" || t == "GlbC") {
        v.type = t == "type" ? Value::Type::Class : Value::Type::GlobalClass;
        v.text = readText(r, v.nul);
        v.id = readId(r);
    } else if (t == "alis") {
        v.type = Value::Type::Alias;
        raw();
    } else if (t == "Pth ") {
        v.type = Value::Type::Path;
        raw();
    } else if (t == "tdta") {
        v.type = Value::Type::Raw;
        if (data) *data = r.bytes(r.u32());
        else raw();
    } else if (t == "ObAr") {
        v.type = Value::Type::ObjectArray;
        v.large = r.u32();
        v.object.push_back(readAt(r, depth + 1));
    } else if (t == "obj ") {
        // Une référence n'a pas de sens ici : parcourue pour sa longueur, gardée telle quelle.
        v.type = Value::Type::Reference;
        const View from = r.rest();
        const size_t start = r.pos();
        const size_t n = r.count(r.u32(), 8);
        for (size_t i = 0; i < n; ++i) {
            const std::string kind = r.tag();
            bool nul = false;
            readText(r, nul);
            readId(r);
            if (kind == "prop") readId(r);
            else if (kind == "Enmr") {
                readId(r);
                readId(r);
            } else if (kind == "rele" || kind == "Idnt" || kind == "indx") r.u32();
            else if (kind == "name") readText(r, nul);
            else if (kind != "Clss") throw PsdError(translate("core", "référence inconnue"));
        }
        const View b = from.first(r.pos() - start);
        v.raw.assign(b.begin(), b.end());
    } else throw PsdError(translate("core", "valeur de descripteur inconnue"));
    return v;
}

template<class R> Descriptor readAt(R& r, int depth, std::string_view dataKey, View* data)
{
    if (depth > kMaxDepth) throw PsdError(translate("core", "descripteur trop profond"));
    Descriptor d;
    d.name = readText(r, d.nul);
    d.classId = readId(r);
    const size_t n = r.count(r.u32(), 10);
    for (size_t i = 0; i < n; ++i) {
        std::string key = readId(r);
        if (data && key == dataKey) {
            const auto v = readValue(r, depth, data);
            if (v.type != Value::Type::Raw) throw PsdError(translate("core", "valeur de descripteur inconnue"));
        } else d.items.emplace_back(std::move(key), readValue(r, depth));
    }
    return d;
}

void writeValue(Writer& w, const Value& v)
{
    static constexpr const char* kTags[] = {"obj ", "Objc", "GlbO", "VlLs", "doub", "UntF", "UnFl", "TEXT", "enum",
                                            "long", "comp", "bool", "type", "GlbC", "alis", "Pth ", "tdta", "ObAr"};
    w.tag(kTags[static_cast<size_t>(v.type)]);
    switch (v.type) {
    case Value::Type::Reference: w.bytes(v.raw); break;
    case Value::Type::ObjectArray: w.u32(static_cast<uint32_t>(v.large)); [[fallthrough]];
    case Value::Type::Object:
    case Value::Type::GlobalObject: writeDescriptor(w, v.object.empty() ? Descriptor() : v.object.front()); break;
    case Value::Type::List:
        w.u32(static_cast<uint32_t>(v.list.size()));
        for (const Value& x : v.list) writeValue(w, x);
        break;
    case Value::Type::Double: w.f64(v.number); break;
    case Value::Type::Unit:
        w.tag(v.text);
        w.f64(v.number);
        break;
    case Value::Type::Units:
        w.tag(v.text);
        w.u32(static_cast<uint32_t>(v.numbers.size()));
        for (const double d : v.numbers) w.f64(d);
        break;
    case Value::Type::Text: writeUnicode(w, v.text, v.nul); break;
    case Value::Type::Enum:
        writeId(w, v.text);
        writeId(w, v.id);
        break;
    case Value::Type::Integer: w.i32(static_cast<int32_t>(v.number)); break;
    case Value::Type::Large: w.u64(static_cast<uint64_t>(v.large)); break;
    case Value::Type::Boolean: w.u8(v.number != 0); break;
    case Value::Type::Class:
    case Value::Type::GlobalClass:
        writeUnicode(w, v.text, v.nul);
        writeId(w, v.id);
        break;
    case Value::Type::Alias:
    case Value::Type::Path:
    case Value::Type::Raw:
        w.u32(static_cast<uint32_t>(v.raw.size()));
        w.bytes(v.raw);
        break;
    }
}

Value make(Value::Type t)
{
    Value v;
    v.type = t;
    return v;
}

} // namespace

const Descriptor* Value::desc() const
{
    return object.empty() ? nullptr : &object.front();
}

Value Value::dbl(double n)
{
    Value v = make(Type::Double);
    v.number = n;
    return v;
}

Value Value::unit(const char* u, double n)
{
    Value v = make(Type::Unit);
    v.text = u;
    v.number = n;
    return v;
}

Value Value::units(const char* u, std::vector<double> n)
{
    Value v = make(Type::Units);
    v.text = u;
    v.numbers = std::move(n);
    return v;
}

Value Value::integer(int32_t n)
{
    Value v = make(Type::Integer);
    v.number = n;
    return v;
}

Value Value::boolean(bool b)
{
    Value v = make(Type::Boolean);
    v.number = b;
    return v;
}

Value Value::str(std::string_view s)
{
    Value v = make(Type::Text);
    v.text = s;
    return v;
}

Value Value::enumeration(const char* type, std::string_view value)
{
    Value v = make(Type::Enum);
    v.text = type;
    v.id = value;
    return v;
}

Value Value::obj(Descriptor d)
{
    Value v = make(Type::Object);
    v.object.push_back(std::move(d));
    return v;
}

Value Value::array(Descriptor d, uint32_t count)
{
    Value v = make(Type::ObjectArray);
    v.large = count;
    v.object.push_back(std::move(d));
    return v;
}

Value Value::listOf(std::vector<Value> l)
{
    Value v = make(Type::List);
    v.list = std::move(l);
    return v;
}

Value Value::rawData(Bytes b)
{
    Value v = make(Type::Raw);
    v.raw = std::move(b);
    return v;
}

Descriptor& Descriptor::with(std::string key, Value v)
{
    items.emplace_back(std::move(key), std::move(v));
    return *this;
}

void Descriptor::set(std::string_view key, Value v)
{
    for (auto& [k, old] : items)
        if (k == key) {
            old = std::move(v);
            return;
        }
    items.emplace_back(std::string(key), std::move(v));
}

void Descriptor::erase(std::string_view key)
{
    std::erase_if(items, [&](const auto& i) { return i.first == key; });
}

const Value* Descriptor::get(std::string_view key) const
{
    for (const auto& [k, v] : items)
        if (k == key) return &v;
    return nullptr;
}

const Descriptor* Descriptor::obj(std::string_view key) const
{
    const Value* v = get(key);
    return v ? v->desc() : nullptr;
}

const std::vector<Value>* Descriptor::list(std::string_view key) const
{
    const Value* v = get(key);
    return v && v->type == Value::Type::List ? &v->list : nullptr;
}

std::optional<double> Descriptor::number(std::string_view key) const
{
    const Value* v = get(key);
    if (!v || !v->isNumber() || !(v->number > -1e300 && v->number < 1e300)) return std::nullopt;
    return v->number;
}

double Descriptor::number(std::string_view key, double fallback) const
{
    return number(key).value_or(fallback);
}

bool Descriptor::flag(std::string_view key, bool fallback) const
{
    const Value* v = get(key);
    return v && v->type == Value::Type::Boolean ? v->number != 0 : fallback;
}

std::string Descriptor::enumValue(std::string_view key) const
{
    const Value* v = get(key);
    return v && v->type == Value::Type::Enum ? v->id : std::string();
}

std::optional<std::string> Descriptor::text(std::string_view key) const
{
    const Value* v = get(key);
    if (!v || v->type != Value::Type::Text) return std::nullopt;
    return v->text;
}

size_t convertIntelDescriptor(std::span<uint8_t> data, IntelDirection direction)
{
    IntelReader reader(data, direction);
    readAt(reader, 0);
    return reader.pos();
}

Descriptor readDescriptor(Reader& r)
{
    return readAt(r, 0);
}

static void writeItems(Writer& w, const Descriptor& d, uint32_t extra)
{
    // Un nom vide s'écrit comme Photoshop : un seul zéro.
    writeUnicode(w, d.name, d.nul);
    writeId(w, d.classId);
    w.u32(static_cast<uint32_t>(d.items.size()) + extra);
    for (const auto& [k, v] : d.items) {
        writeId(w, k);
        writeValue(w, v);
    }
}

void writeDescriptor(Writer& w, const Descriptor& d)
{
    writeItems(w, d, 0);
}

Descriptor readVersionedWithData(Reader& r, std::string_view key, View& data)
{
    if (r.u32() != 16) throw PsdError(translate("core", "version de descripteur inconnue"));
    data = {};
    return readAt(r, 0, key, &data);
}

void writeVersionedWithData(Writer& w, const Descriptor& d, const std::string& key, View data)
{
    w.u32(16);
    writeItems(w, d, 1);
    writeId(w, key);
    w.tag("tdta");
    w.length(data.size(), false);
    w.bytes(data);
}

Descriptor readVersioned(Reader& r)
{
    if (r.u32() != 16) throw PsdError(translate("core", "version de descripteur inconnue"));
    return readDescriptor(r);
}

void writeVersioned(Writer& w, const Descriptor& d)
{
    w.u32(16);
    writeDescriptor(w, d);
}

} // namespace img::psd

#include "enginedata.h"

#include <charconv>
#include <cmath>
#include <cstdio>

namespace img::psd {

using Type = EngineValue::Type;

EngineValue EngineValue::of(int64_t v)
{
    EngineValue e;
    e.type = Type::Int;
    e.integer = v;
    return e;
}
EngineValue EngineValue::of(double v)
{
    EngineValue e;
    e.type = Type::Real;
    e.real = v;
    return e;
}
EngineValue EngineValue::of(bool v)
{
    EngineValue e;
    e.type = Type::Bool;
    e.integer = v;
    return e;
}
EngineValue EngineValue::string(std::string v)
{
    EngineValue e;
    e.type = Type::String;
    e.text = std::move(v);
    return e;
}
EngineValue EngineValue::name(std::string v)
{
    EngineValue e = string(std::move(v));
    e.type = Type::Name;
    return e;
}
EngineValue EngineValue::list(std::vector<EngineValue> v)
{
    EngineValue e;
    e.type = Type::Array;
    e.array = std::move(v);
    return e;
}
EngineValue EngineValue::dict(std::vector<std::pair<std::string, EngineValue>> v)
{
    EngineValue e;
    e.items = std::move(v);
    return e;
}

const EngineValue* EngineValue::get(std::string_view key) const
{
    if (isDict())
        for (const auto& [k, v] : items)
            if (k == key) return &v;
    return nullptr;
}

EngineValue* EngineValue::get(std::string_view key) { return const_cast<EngineValue*>(std::as_const(*this).get(key)); }

const EngineValue* EngineValue::path(std::initializer_list<std::string_view> keys) const
{
    const EngineValue* v = this;
    for (const std::string_view k : keys)
        if (!(v = v->get(k))) return nullptr;
    return v;
}

void EngineValue::set(std::string_view key, EngineValue v)
{
    if (EngineValue* old = get(key)) *old = std::move(v);
    else if (isDict()) items.emplace_back(key, std::move(v));
}

void EngineValue::erase(std::string_view key)
{
    std::erase_if(items, [&](const auto& i) { return i.first == key; });
}

std::optional<double> EngineValue::number() const
{
    if (type == Type::Int) return static_cast<double>(integer);
    if (type == Type::Real && std::isfinite(real)) return real;
    return std::nullopt;
}
std::optional<int64_t> EngineValue::whole() const
{
    if (type == Type::Int) return integer;
    if (type == Type::Real && std::abs(real) < 9e15) return static_cast<int64_t>(real);
    return std::nullopt;
}
std::optional<bool> EngineValue::flag() const
{
    return type == Type::Bool || type == Type::Int ? std::optional(integer != 0) : std::nullopt;
}
const std::string* EngineValue::str() const { return type == Type::String || type == Type::RawString || type == Type::Name ? &text : nullptr; }
const std::vector<EngineValue>* EngineValue::list() const { return type == Type::Array ? &array : nullptr; }

namespace {

constexpr int kMaxDepth = 64;
constexpr size_t kMaxNodes = 2'000'000; // une valeur prend bien plus de place en mémoire que dans le fichier

struct Parser {
    View data;
    size_t at = 0, nodes = 0;

    bool end() const { return at >= data.size(); }
    uint8_t peek(size_t ahead = 0) const { return at + ahead < data.size() ? data[at + ahead] : 0; }
    static bool space(uint8_t c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
    static bool delimiter(uint8_t c) { return space(c) || c == '[' || c == ']' || c == '<' || c == '>' || c == '(' || c == '/'; }
    void skip()
    {
        while (!end() && (space(data[at]) || data[at] == 0)) ++at;
    }
    std::string word()
    {
        const size_t from = at;
        while (!end() && !delimiter(data[at])) ++at;
        return std::string(data.begin() + static_cast<std::ptrdiff_t>(from), data.begin() + static_cast<std::ptrdiff_t>(at));
    }

    EngineValue value(int depth)
    {
        if (depth > kMaxDepth || ++nodes > kMaxNodes) throw PsdError(translate("core", "EngineData : trop de valeurs"));
        skip();
        if (end()) throw PsdError(translate("core", "fin de fichier inattendue"));
        if (peek() == '<' && peek(1) == '<') {
            at += 2;
            return dict(depth, false);
        }
        if (peek() == '[') {
            ++at;
            EngineValue v = EngineValue::list({});
            for (;;) {
                skip();
                if (end()) throw PsdError(translate("core", "fin de fichier inattendue"));
                if (peek() == ']') {
                    ++at;
                    return v;
                }
                v.array.push_back(value(depth + 1));
            }
        }
        if (peek() == '(') {
            ++at;
            return string();
        }
        if (peek() == '/') {
            ++at;
            return EngineValue::name(word());
        }
        return token();
    }

    EngineValue dict(int depth, bool bare)
    {
        EngineValue v;
        for (;;) {
            skip();
            if (end()) {
                if (bare) return v;
                throw PsdError(translate("core", "fin de fichier inattendue"));
            }
            if (peek() == '>' && peek(1) == '>' && !bare) {
                at += 2;
                return v;
            }
            if (peek() != '/') throw PsdError(translate("core", "EngineData : clé attendue"));
            ++at;
            std::string key = word();
            v.items.emplace_back(std::move(key), value(depth + 1));
        }
    }

    EngineValue string()
    {
        Bytes raw;
        for (;;) {
            if (end()) throw PsdError(translate("core", "fin de fichier inattendue"));
            const uint8_t c = data[at++];
            if (c == ')') break;
            if (c == '\\') {
                if (!end()) raw.push_back(data[at++]);
            } else {
                raw.push_back(c);
            }
        }
        EngineValue v;
        if (raw.size() >= 2 && raw[0] == 0xFE && raw[1] == 0xFF) {
            std::vector<uint16_t> units;
            for (size_t i = 2; i + 1 < raw.size(); i += 2) units.push_back(static_cast<uint16_t>(raw[i] << 8 | raw[i + 1]));
            v.type = Type::String;
            v.text = fromUtf16(units);
            return v;
        }
        v.type = Type::RawString;
        for (const uint8_t c : raw) { // Latin-1
            if (c < 0x80) {
                v.text.push_back(static_cast<char>(c));
            } else {
                v.text.push_back(static_cast<char>(0xC0 | c >> 6));
                v.text.push_back(static_cast<char>(0x80 | (c & 0x3F)));
            }
        }
        return v;
    }

    EngineValue token()
    {
        const std::string t = word();
        if (t == "true" || t == "false") return EngineValue::of(t == "true");
        const char* last = t.data() + t.size();
        if (t.find_first_of(".eE") == std::string::npos) {
            int64_t i = 0;
            if (const auto r = std::from_chars(t.data(), last, i); r.ec == std::errc() && r.ptr == last && !t.empty()) return EngineValue::of(i);
        }
        double d = 0;
        const auto r = std::from_chars(t.data(), last, d);
        if (r.ptr != last || t.empty() || r.ec == std::errc::invalid_argument) throw PsdError(translate("core", "EngineData : valeur illisible"));
        return EngineValue::of(r.ec == std::errc() ? d : NAN); // hors limites : pas un nombre, la valeur par défaut servira
    }
};

bool container(const EngineValue& v)
{
    if (v.isDict()) return true;
    if (v.type != Type::Array) return false;
    for (const EngineValue& x : v.array)
        if (x.isDict() || x.type == Type::Array) return true;
    return false;
}

void put(Bytes& out, std::string_view s) { out.insert(out.end(), s.begin(), s.end()); }

std::string realText(double v)
{
    if (!std::isfinite(v)) return "0.0";
    char b[400];
    if (v == std::floor(v) && std::abs(v) < 1e15) {
        std::snprintf(b, sizeof b, "%.1f", v);
        for (char& c : b)
            if (c == ',') c = '.';
        return b;
    }
    const auto r = std::to_chars(b, b + sizeof b, v, std::chars_format::fixed, 5);
    std::string s(b, r.ptr);
    while (s.back() == '0') s.pop_back();
    if (s == "0." || s == "-0.") return "0.0";
    if (s.back() == '.') s.push_back('0');
    // Photoshop n'écrit pas le zéro de tête
    if (s.starts_with("0.")) s.erase(0, 1);
    else if (s.starts_with("-0.")) s.erase(1, 1);
    return s;
}

void putItems(Bytes& out, const std::vector<std::pair<std::string, EngineValue>>& items, size_t depth);

void putValue(Bytes& out, const EngineValue& v, size_t depth)
{
    const auto escaped = [&](uint8_t c) {
        if (c == '(' || c == ')' || c == '\\') out.push_back('\\');
        out.push_back(c);
    };
    switch (v.type) {
    case Type::Dict:
        put(out, "<<\n");
        putItems(out, v.items, depth + 1);
        out.insert(out.end(), depth, '\t');
        put(out, ">>");
        break;
    case Type::Array:
        if (container(v)) {
            put(out, "[\n");
            for (const EngineValue& x : v.array) {
                out.insert(out.end(), depth, '\t');
                putValue(out, x, depth);
                out.push_back('\n');
            }
            out.insert(out.end(), depth, '\t');
            out.push_back(']');
        } else {
            out.push_back('[');
            for (const EngineValue& x : v.array) {
                out.push_back(' ');
                putValue(out, x, depth);
            }
            put(out, " ]");
        }
        break;
    case Type::RawString:
        out.push_back('(');
        for (const uint16_t u : toUtf16(v.text)) escaped(static_cast<uint8_t>(u));
        out.push_back(')');
        break;
    case Type::String:
        out.push_back('(');
        out.push_back(0xFE);
        out.push_back(0xFF);
        for (const uint16_t u : toUtf16(v.text)) {
            escaped(static_cast<uint8_t>(u >> 8));
            escaped(static_cast<uint8_t>(u));
        }
        out.push_back(')');
        break;
    case Type::Int: put(out, std::to_string(v.integer)); break;
    case Type::Real: put(out, realText(v.real)); break;
    case Type::Bool: put(out, v.integer ? "true" : "false"); break;
    case Type::Name:
        out.push_back('/');
        put(out, v.text);
        break;
    }
}

void putItems(Bytes& out, const std::vector<std::pair<std::string, EngineValue>>& items, size_t depth)
{
    for (const auto& [k, v] : items) {
        out.insert(out.end(), depth, '\t');
        out.push_back('/');
        put(out, k);
        if (container(v)) {
            out.push_back('\n');
            out.insert(out.end(), depth, '\t');
        } else {
            out.push_back(' ');
        }
        putValue(out, v, depth);
        out.push_back('\n');
    }
}

} // namespace

EngineValue parseEngine(View data, bool bare)
{
    Parser p{data};
    return bare ? p.dict(0, true) : p.value(0);
}

Bytes writeEngine(const EngineValue& v, bool bare)
{
    Bytes out{'\n', '\n'};
    if (bare) {
        putItems(out, v.items, 0);
    } else {
        putValue(out, v, 0);
        out.push_back('\n');
    }
    return out;
}

} // namespace img::psd

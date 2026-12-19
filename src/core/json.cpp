#include "json.h"

#include "number.h"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace img::json {

Value Value::array(Array a)
{
    Value v;
    v.type_ = Type::Array;
    v.array_ = std::move(a);
    return v;
}

Value Value::object(Object o)
{
    Value v;
    v.type_ = Type::Object;
    v.object_ = std::move(o);
    return v;
}

const Value* Value::find(std::string_view key) const
{
    if (type_ != Type::Object) return nullptr;
    for (const auto& [k, v] : object_)
        if (k == key) return &v;
    return nullptr;
}

void Value::set(const std::string& key, Value v)
{
    if (type_ != Type::Object) *this = object();
    for (auto& [k, old] : object_)
        if (k == key) {
            old = std::move(v);
            return;
        }
    object_.emplace_back(key, std::move(v));
}

namespace {

void dumpString(std::string& out, const std::string& s)
{
    out += '"';
    for (unsigned char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof buf, "\\u%04x", c);
                out += buf;
            } else {
                out += static_cast<char>(c);
            }
        }
    }
    out += '"';
}

void dumpValue(std::string& out, const Value& v)
{
    switch (v.type()) {
    case Value::Type::Null: out += "null"; break;
    case Value::Type::Bool: out += v.toBool() ? "true" : "false"; break;
    case Value::Type::Number: {
        const double n = v.toNumber();
        if (!std::isfinite(n)) {
            out += "null";
        } else if (n == std::floor(n) && std::abs(n) < 1e15) {
            out += std::to_string(static_cast<long long>(n));
        } else {
            // Comme %.17g, mais toujours avec un point : snprintf suit la langue du programme (virgule en français)
            char buf[32];
            const auto end = std::to_chars(buf, buf + sizeof buf, n, std::chars_format::general, 17).ptr;
            out.append(buf, end);
        }
        break;
    }
    case Value::Type::String: dumpString(out, v.toString()); break;
    case Value::Type::Array: {
        out += '[';
        bool first = true;
        for (const Value& item : v.items()) {
            if (!first) out += ',';
            first = false;
            dumpValue(out, item);
        }
        out += ']';
        break;
    }
    case Value::Type::Object: {
        out += '{';
        bool first = true;
        for (const auto& [k, item] : v.members()) {
            if (!first) out += ',';
            first = false;
            dumpString(out, k);
            out += ':';
            dumpValue(out, item);
        }
        out += '}';
        break;
    }
    }
}

struct Parser {
    std::string_view s;
    size_t i = 0;
    std::string error;

    bool fail(const char* what)
    {
        if (error.empty()) error = std::string(what) + " (position " + std::to_string(i) + ")";
        return false;
    }
    void skip()
    {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i;
    }
    bool literal(std::string_view word)
    {
        if (s.substr(i, word.size()) != word) return false;
        i += word.size();
        return true;
    }
    static void utf8(std::string& out, uint32_t cp)
    {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }
    bool hex4(uint32_t& v)
    {
        if (i + 4 > s.size()) return fail("échappement \\u incomplet");
        v = 0;
        for (int k = 0; k < 4; ++k) {
            const char c = s[i++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= static_cast<uint32_t>(c - 'A' + 10);
            else return fail("échappement \\u invalide");
        }
        return true;
    }
    bool string(std::string& out)
    {
        ++i; // "
        while (true) {
            if (i >= s.size()) return fail("chaîne non terminée");
            const unsigned char c = static_cast<unsigned char>(s[i++]);
            if (c == '"') return true;
            if (c < 0x20) return fail("caractère de contrôle dans une chaîne");
            if (c != '\\') {
                out += static_cast<char>(c);
                continue;
            }
            if (i >= s.size()) return fail("chaîne non terminée");
            switch (s[i++]) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                uint32_t cp;
                if (!hex4(cp)) return false;
                if (cp >= 0xD800 && cp < 0xDC00) { // paire de substitution
                    uint32_t low;
                    if (!literal("\\u") || !hex4(low) || low < 0xDC00 || low >= 0xE000) return fail("paire de substitution invalide");
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                } else if (cp >= 0xDC00 && cp < 0xE000) {
                    return fail("paire de substitution invalide");
                }
                utf8(out, cp);
                break;
            }
            default: return fail("échappement inconnu");
            }
        }
    }
    bool number(Value& out)
    {
        const size_t start = i;
        if (i < s.size() && s[i] == '-') ++i;
        if (i >= s.size() || !(s[i] >= '0' && s[i] <= '9')) return fail("nombre invalide");
        if (s[i] == '0') ++i;
        else
            while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
        if (i < s.size() && s[i] == '.') {
            ++i;
            if (i >= s.size() || !(s[i] >= '0' && s[i] <= '9')) return fail("nombre invalide");
            while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
        }
        if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
            ++i;
            if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
            if (i >= s.size() || !(s[i] >= '0' && s[i] <= '9')) return fail("nombre invalide");
            while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
        }
        double n = 0;
        if (!parseDecimal(s.substr(start, i - start), n)) return fail("nombre invalide"); // sans la langue du programme
        out = Value(n);
        return true;
    }
    bool value(Value& out, int depth)
    {
        if (depth > 64) return fail("JSON trop imbriqué");
        skip();
        if (i >= s.size()) return fail("valeur attendue");
        const char c = s[i];
        if (c == '{') {
            ++i;
            out = Value::object();
            skip();
            if (i < s.size() && s[i] == '}') {
                ++i;
                return true;
            }
            while (true) {
                skip();
                if (i >= s.size() || s[i] != '"') return fail("clé attendue");
                std::string key;
                if (!string(key)) return false;
                if (out.find(key)) return fail(("clé en double « " + key + " »").c_str());
                skip();
                if (i >= s.size() || s[i] != ':') return fail("« : » attendu");
                ++i;
                Value item;
                if (!value(item, depth + 1)) return false;
                out.members().emplace_back(std::move(key), std::move(item));
                skip();
                if (i < s.size() && s[i] == ',') {
                    ++i;
                    continue;
                }
                if (i < s.size() && s[i] == '}') {
                    ++i;
                    return true;
                }
                return fail("« , » ou « } » attendu");
            }
        }
        if (c == '[') {
            ++i;
            out = Value::array();
            skip();
            if (i < s.size() && s[i] == ']') {
                ++i;
                return true;
            }
            while (true) {
                Value item;
                if (!value(item, depth + 1)) return false;
                out.items().push_back(std::move(item));
                skip();
                if (i < s.size() && s[i] == ',') {
                    ++i;
                    continue;
                }
                if (i < s.size() && s[i] == ']') {
                    ++i;
                    return true;
                }
                return fail("« , » ou « ] » attendu");
            }
        }
        if (c == '"') {
            std::string str;
            if (!string(str)) return false;
            out = Value(std::move(str));
            return true;
        }
        if (literal("true")) {
            out = Value(true);
            return true;
        }
        if (literal("false")) {
            out = Value(false);
            return true;
        }
        if (literal("null")) {
            out = Value();
            return true;
        }
        return number(out);
    }
};

} // namespace

std::string Value::dump() const
{
    std::string out;
    dumpValue(out, *this);
    return out;
}

std::optional<Value> parse(std::string_view text, std::string* error)
{
    Parser p{text, 0, {}};
    Value v;
    if (!p.value(v, 0)) {
        if (error) *error = p.error;
        return std::nullopt;
    }
    p.skip();
    if (p.i != text.size()) {
        p.fail("texte en trop après la valeur");
        if (error) *error = p.error;
        return std::nullopt;
    }
    return v;
}

} // namespace img::json

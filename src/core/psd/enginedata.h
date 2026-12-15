#pragma once

#include "psdio.h"

#include <initializer_list>
#include <optional>
#include <utility>

// « EngineData » : la forme, proche de PostScript, où Photoshop range la mise en forme des textes (TySh, Txt2).
namespace img::psd {

struct EngineValue {
    enum class Type : uint8_t { Dict, Array, String, RawString, Int, Real, Bool, Name };
    Type type = Type::Dict;
    std::vector<std::pair<std::string, EngineValue>> items; // Dict
    std::vector<EngineValue> array;
    std::string text; // UTF-8
    int64_t integer = 0; // Int, Bool
    double real = 0;

    static EngineValue of(int64_t v);
    static EngineValue of(int v) { return of(static_cast<int64_t>(v)); }
    static EngineValue of(double v);
    static EngineValue of(bool v);
    static EngineValue string(std::string v);
    static EngineValue name(std::string v);
    static EngineValue list(std::vector<EngineValue> v);
    static EngineValue dict(std::vector<std::pair<std::string, EngineValue>> v = {});

    bool isDict() const { return type == Type::Dict; }
    const EngineValue* get(std::string_view key) const;
    EngineValue* get(std::string_view key);
    const EngineValue* path(std::initializer_list<std::string_view> keys) const;
    void set(std::string_view key, EngineValue v); // remplace, ou ajoute à la fin
    void erase(std::string_view key);
    std::optional<double> number() const; // nombre fini
    std::optional<int64_t> whole() const;
    std::optional<bool> flag() const;
    const std::string* str() const;
    const std::vector<EngineValue>* list() const;
    bool operator==(const EngineValue&) const = default;
};

// Lèvent PsdError. bare : un dictionnaire sans ses « << >> » (bloc Txt2).
EngineValue parseEngine(View data, bool bare = false);
Bytes writeEngine(const EngineValue& v, bool bare = false);

} // namespace img::psd

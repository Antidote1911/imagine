// JSON minimal pour le cœur (sans Qt) : manifestes et paramètres des modules externes WebAssembly.
// Les objets gardent l'ordre de leurs clés (l'ordre des paramètres d'un manifeste est celui de la boîte).
#pragma once

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace img::json {

class Value {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };
    using Array = std::vector<Value>;
    using Object = std::vector<std::pair<std::string, Value>>;

    Value() = default;
    Value(std::nullptr_t) {}
    Value(bool b) : type_(Type::Bool), bool_(b) {}
    Value(double n) : type_(Type::Number), number_(n) {}
    Value(int n) : type_(Type::Number), number_(n) {}
    Value(std::string s) : type_(Type::String), string_(std::move(s)) {}
    Value(const char* s) : type_(Type::String), string_(s) {}
    static Value array(Array a = {});
    static Value object(Object o = {});

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isBool() const { return type_ == Type::Bool; }
    bool isNumber() const { return type_ == Type::Number; }
    bool isString() const { return type_ == Type::String; }
    bool isArray() const { return type_ == Type::Array; }
    bool isObject() const { return type_ == Type::Object; }

    bool toBool() const { return bool_; }
    double toNumber() const { return number_; }
    const std::string& toString() const { return string_; }
    const Array& items() const { return array_; }
    Array& items() { return array_; }
    const Object& members() const { return object_; }
    Object& members() { return object_; }

    // Membre d'un objet (nullptr s'il manque, ou si ce n'est pas un objet)
    const Value* find(std::string_view key) const;
    // Pose (remplace) un membre d'un objet
    void set(const std::string& key, Value v);

    std::string dump() const; // texte compact, UTF-8

private:
    Type type_ = Type::Null;
    bool bool_ = false;
    double number_ = 0;
    std::string string_;
    Array array_;
    Object object_;
};

// Lit un texte JSON entier ; vide en cas d'erreur (message dans error). Une clé en double dans un objet est
// une erreur (un manifeste ne peut pas déclarer deux fois un paramètre). Profondeur limitée à 64.
std::optional<Value> parse(std::string_view text, std::string* error = nullptr);

} // namespace img::json

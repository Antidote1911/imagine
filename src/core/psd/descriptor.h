#pragma once

#include "psdio.h"

#include <initializer_list>
#include <optional>
#include <utility>

// Descripteurs de Photoshop : arbres clé → valeur typée, forme de presque tous les réglages récents.
namespace img::psd {

struct Descriptor;

struct Value {
    enum class Type : uint8_t { Reference, Object, GlobalObject, List, Double, Unit, Units, Text, Enum, Integer, Large, Boolean, Class, GlobalClass, Alias, Path, Raw, ObjectArray };
    Type type = Type::Integer;
    double number = 0; // Double, Unit, Integer, Boolean
    int64_t large = 0; // Large ; ObjectArray : son nombre d'éléments
    std::string text; // Text (UTF-8), unité, type d'énumération, nom de classe
    std::string id; // valeur d'énumération, identifiant de classe
    bool nul = true; // Text : terminé par un zéro dans le fichier
    Bytes raw; // Alias, Path, Raw, et Reference telle quelle
    std::vector<double> numbers;
    std::vector<Value> list;
    std::vector<Descriptor> object; // un seul élément pour Object, GlobalObject et ObjectArray

    bool isNumber() const { return type == Type::Double || type == Type::Unit || type == Type::Integer || type == Type::Large; }
    const Descriptor* desc() const;

    static Value dbl(double v);
    static Value unit(const char* unit, double v); // "#Prc", "#Pxl", "#Ang", "#Pnt"…
    static Value units(const char* unit, std::vector<double> v);
    static Value integer(int32_t v);
    static Value boolean(bool v);
    static Value str(std::string_view v);
    static Value enumeration(const char* type, std::string_view value);
    static Value obj(Descriptor d);
    static Value array(Descriptor d, uint32_t count); // ObjectArray : count points dans ses listes
    static Value listOf(std::vector<Value> v);
    static Value rawData(Bytes b);
};

struct Descriptor {
    std::string name;
    bool nul = true;
    std::string classId = "null";
    std::vector<std::pair<std::string, Value>> items;

    explicit Descriptor(std::string cls = "null") : classId(std::move(cls)) {}
    Descriptor& with(std::string key, Value v);
    void set(std::string_view key, Value v); // remplace, ou ajoute à la fin
    void erase(std::string_view key);

    const Value* get(std::string_view key) const;
    const Descriptor* obj(std::string_view key) const;
    const std::vector<Value>* list(std::string_view key) const;
    std::optional<double> number(std::string_view key) const;
    double number(std::string_view key, double fallback) const;
    bool flag(std::string_view key, bool fallback) const;
    std::string enumValue(std::string_view key) const; // vide si absent
    std::optional<std::string> text(std::string_view key) const;
};

Descriptor readDescriptor(Reader& r);
// TIFF Intel : convertir en place les nombres et codes d'un descripteur PSD, sans réécrire les chaînes et données brutes.
// Rend le nombre d'octets consommés. En cas d'erreur, abandonner la copie en cours.
enum class IntelDirection { Read, Write };
size_t convertIntelDescriptor(std::span<uint8_t> data, IntelDirection direction = IntelDirection::Read);
void writeDescriptor(Writer& w, const Descriptor& d);
// Précédé de sa version, toujours 16.
Descriptor readVersioned(Reader& r);
void writeVersioned(Writer& w, const Descriptor& d);
// Un gros champ tdta de premier niveau peut rester dans le tampon d'origine. Le descripteur
// rendu ne contient pas ce champ. À l'écriture, on l'ajoute directement dans le flux.
Descriptor readVersionedWithData(Reader& r, std::string_view key, View& data);
void writeVersionedWithData(Writer& w, const Descriptor& d, const std::string& key, View data);

} // namespace img::psd

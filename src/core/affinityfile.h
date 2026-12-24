// Le conteneur des documents Affinity (craft-libs crates/affinity : container.rs, stream.rs, access.rs) : l'en-tête, la chaîne
// des tables d'allocation (une par enregistrement), l'extraction bornée et vérifiée (CRC-32) des entrées, puis le flux d'objets
// étiquetés de « doc.dat ». Usage interne de affinity.cpp et affinitymodel.cpp.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace img::affinity {

// Pourquoi un fichier ne se lit pas ; ces messages sont montrés à l'utilisateur
struct Error : std::runtime_error {
    enum class Kind { Malformed, Unsupported, Limit };
    Kind kind;
    Error(Kind k, const std::string& why);
};
[[noreturn]] void malformed(const char* why);
[[noreturn]] void unsupported(const char* why);
[[noreturn]] void limited(const char* why);

std::string tr(const char* text);
std::string cleanUtf8(const uint8_t* p, size_t n); // les octets invalides deviennent U+FFFD

struct Bytes {
    const uint8_t* data = nullptr;
    size_t size = 0;
};

struct Cursor {
    Bytes b;
    size_t pos = 0;
    size_t left() const { return pos < b.size ? b.size - pos : 0; }
    const uint8_t* take(size_t n)
    {
        if (n > left()) malformed("données tronquées");
        const uint8_t* p = b.data + pos;
        pos += n;
        return p;
    }
    uint64_t number(size_t n)
    {
        const uint8_t* p = take(n);
        uint64_t v = 0;
        for (size_t i = 0; i < n; ++i) v |= uint64_t(p[i]) << (8 * i);
        return v;
    }
    uint8_t u8() { return *take(1); }
    uint16_t u16() { return static_cast<uint16_t>(number(2)); }
    uint32_t u32() { return static_cast<uint32_t>(number(4)); }
    uint64_t u64() { return number(8); }
    float f32();
    double f64();
};

struct Header {
    uint64_t fatOffset = 0, thumbnailOffset = 0;
};
bool isContainer(Bytes b);
Header readHeader(Bytes b); // vérifie la signature, la version et le genre

struct Limits {
    size_t entry = size_t(256) << 20;      // la plus grande entrée
    size_t total = size_t(1) << 30;        // octets extraits de tout le fichier
    size_t records = size_t(1) << 22;      // fiches lues dans toutes les tables
    size_t nameBytes = size_t(16) << 20;   // noms d'entrées gardés
    size_t pixels = size_t(512) << 20;     // pixels des calques de pixels, ensemble
};

class Archive {
public:
    Archive(Bytes b, const Limits& limits);
    bool has(const std::string& name) const { return entries_.contains(name); }
    // Une entrée décompressée, remise dans l'ordre et vérifiée ; une entrée déjà refusée l'est de nouveau sans refaire le travail
    std::vector<uint8_t> read(const std::string& name);
    size_t extracted() const { return extracted_; }
    size_t left() const { return limits_.total - extracted_; }
    // Des octets extraits ailleurs (documents incorporés) comptés ici ; faux au-delà de la limite
    bool charge(size_t n);
    const Limits& limits() const { return limits_; }

private:
    struct Entry {
        uint64_t offset = 0, size = 0, compressed = 0;
        uint32_t crc = 0;
        uint8_t method = 0;
    };
    std::vector<uint8_t> extract(const Entry& e, size_t size) const;
    Bytes b_;
    Limits limits_;
    std::unordered_map<std::string, Entry> entries_;
    std::unordered_map<std::string, Error> failed_;
    size_t extracted_ = 0;
};

// ---------------------------------------------------------------- flux d'objets

using Tag = uint32_t;
constexpr Tag tag(const char (&s)[5])
{
    return Tag(uint8_t(s[0])) << 24 | Tag(uint8_t(s[1])) << 16 | Tag(uint8_t(s[2])) << 8 | Tag(uint8_t(s[3]));
}

using ObjId = uint32_t;

struct Value {
    struct Enum {
        uint16_t id, version;
    };
    struct Entry { // le nom d'une autre entrée de l'archive
        std::string name;
    };
    struct Ref { // un objet, ou rien
        std::optional<ObjId> id;
    };
    using Ints = std::vector<int32_t>;
    using Floats = std::vector<double>;
    using Raw = std::vector<uint8_t>;
    using Array = std::vector<Value>;
    std::variant<int64_t, uint64_t, double, bool, Enum, std::string, Ints, Floats, Raw, Entry, Ref, Array> v;
    template <class T> const T* as() const { return std::get_if<T>(&v); }
};

struct Object {
    Tag type = 0;
    std::vector<std::pair<Tag, Value>> fields; // dans l'ordre du flux ; étiquette 0 : champ donné par sa position
    std::vector<std::array<uint32_t, 3>> index; // beaucoup de champs : étiquette, premier et dernier rang, triés
    void buildIndex();
    const Value* get(Tag t, bool last = false) const;
};

struct Stream {
    std::vector<Object> objects;
    ObjId root = 0;

    const Value* field(ObjId id, Tag t) const { return objects[id].get(t); }
    // Le dernier champ de cette étiquette : une forme changée en une autre garde un premier bloc périmé
    const Value* lastField(ObjId id, Tag t) const { return objects[id].get(t, true); }
    Tag type(ObjId id) const { return objects[id].type; }
    bool is(ObjId id, Tag t) const { return type(id) == t; }
    // Chaque lecture rend rien quand le champ manque ou a un autre type
    size_t arraySize(ObjId id, Tag t) const;
    std::optional<ObjId> object(ObjId id, Tag t) const;
    std::vector<ObjId> list(ObjId id, Tag t) const; // sans les cases vides
    std::optional<double> number(ObjId id, Tag t) const;
    std::optional<int64_t> integer(ObjId id, Tag t) const;
    std::optional<bool> boolean(ObjId id, Tag t) const;
    const std::string* text(ObjId id, Tag t) const;
    std::optional<Value::Enum> choice(ObjId id, Tag t) const;
    template <size_t N> std::optional<std::array<double, N>> numbers(ObjId id, Tag t) const
    {
        std::array<double, N> out;
        return copyNumbers(id, t, out.data(), N) ? std::optional(out) : std::nullopt;
    }
    const std::vector<uint8_t>* raw(ObjId id, Tag t) const;
    const std::string* entry(ObjId id, Tag t) const;

private:
    bool copyNumbers(ObjId id, Tag t, double* out, size_t n) const;
};

Stream parseStream(Bytes b); // les octets après l'objet racine sont ignorés

} // namespace img::affinity

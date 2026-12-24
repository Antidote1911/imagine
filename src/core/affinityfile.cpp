#include "affinityfile.h"

#include "parallel.h"
#include "translate.h"
#include "zstd.h"

#include <zlib.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <unordered_set>

namespace img::affinity {

namespace {

constexpr size_t kMaxTables = 4096;
constexpr size_t kMaxDepth = 384;          // imbrication des objets
constexpr size_t kMaxObjects = 8'000'000;
// Une valeur prend environ 40 octets en mémoire, si peu qu'elle en prenne dans le fichier : la taille du flux ne suffit
// pas à borner la lecture
constexpr size_t kMaxValues = size_t(1) << 24;
constexpr size_t kIndexedFields = 16;

std::string prefixed(Error::Kind kind, const std::string& why)
{
    const char* const text = kind == Error::Kind::Malformed     ? "fichier Affinity abîmé : %1"
                             : kind == Error::Kind::Unsupported ? "fichier Affinity non pris en charge : %1"
                                                                : "le fichier Affinity dépasse une limite de sécurité : %1";
    return arg(tr(text), why);
}

} // namespace

std::string tr(const char* text) { return translate("core", text); }

Error::Error(Kind k, const std::string& why) : std::runtime_error(prefixed(k, why)), kind(k) {}
void malformed(const char* why) { throw Error(Error::Kind::Malformed, tr(why)); }
void unsupported(const char* why) { throw Error(Error::Kind::Unsupported, tr(why)); }
void limited(const char* why) { throw Error(Error::Kind::Limit, tr(why)); }

std::string cleanUtf8(const uint8_t* p, size_t n)
{
    std::string out;
    out.reserve(n);
    for (size_t i = 0; i < n;) {
        const uint8_t c = p[i];
        size_t len = c < 0x80 ? 1 : c >= 0xC2 && c < 0xE0 ? 2 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 0;
        if (len > n - i) len = 0;
        for (size_t k = 1; k < len; ++k)
            if ((p[i + k] & 0xC0) != 0x80) len = 0;
        // Formes trop longues, demi-codes et au-delà de U+10FFFF
        if ((len == 3 && ((c == 0xE0 && p[i + 1] < 0xA0) || (c == 0xED && p[i + 1] >= 0xA0))) ||
            (len == 4 && ((c == 0xF0 && p[i + 1] < 0x90) || (c == 0xF4 && p[i + 1] >= 0x90))))
            len = 0;
        if (len) out.append(reinterpret_cast<const char*>(p + i), len);
        else out += "\xEF\xBF\xBD";
        i += std::max<size_t>(len, 1);
    }
    return out;
}

float Cursor::f32() { return std::bit_cast<float>(u32()); }
double Cursor::f64() { return std::bit_cast<double>(u64()); }

// ---------------------------------------------------------------- conteneur

bool isContainer(Bytes b) { return b.size >= 4 && std::memcmp(b.data, "\x00\xFFKA", 4) == 0; }

Header readHeader(Bytes b)
{
    if (!isContainer(b)) malformed("la signature manque");
    Cursor c{b, 4};
    const int version = c.u16(), flags = c.u16();
    if (version < 8 || version > 12) unsupported("version inconnue du conteneur");
    if (flags & 3) unsupported("variante du conteneur");
    if (std::memcmp(c.take(4), "nsrP", 4) != 0) unsupported("c'est une bibliothèque (ressources, pinceaux ou styles), pas un document");
    if (std::memcmp(c.take(4), "#Inf", 4) != 0) malformed("l'en-tête d'informations manque");
    Header h;
    h.fatOffset = c.u64();
    h.thumbnailOffset = c.u64();
    c.take(32); // dont la date d'enregistrement
    if (std::memcmp(c.take(4), "Prot", 4) != 0) malformed("l'en-tête de protocole manque");
    return h;
}

Archive::Archive(Bytes b, const Limits& limits) : b_(b), limits_(limits)
{
    const Header header = readHeader(b);
    size_t records = limits.records, nameBytes = limits.nameBytes;
    const auto spend = [](size_t& left, size_t n, const char* why) {
        if (n > left) limited(why);
        left -= n;
    };
    struct Latest {
        uint64_t date;
        std::optional<Entry> entry;
    };
    std::unordered_map<uint32_t, Latest> latest; // la fiche la plus récente de chaque numéro
    std::unordered_map<uint32_t, std::string> names;
    std::unordered_set<uint64_t> seen;
    for (uint64_t next = header.fatOffset; next != 0;) {
        cancellationPoint();
        if (!seen.insert(next).second) malformed("les tables d'allocation tournent en rond");
        if (seen.size() > kMaxTables) limited("trop d'enregistrements successifs");
        if (next >= b.size) malformed("données tronquées");
        Cursor c{b, static_cast<size_t>(next)};
        const uint8_t* t = c.take(4);
        const int level = !std::memcmp(t, "#FAT", 4) ? 1 : !std::memcmp(t, "#FT2", 4) ? 2 : !std::memcmp(t, "#FT3", 4) ? 3 : !std::memcmp(t, "#FT4", 4) ? 4 : 0;
        if (!level) malformed("une table d'allocation manque");
        next = c.u64();
        const uint64_t date = c.u64();
        c.take(24);
        const uint32_t files = c.u32();
        c.take(8);
        const uint16_t dirs = c.u16();
        c.take(1);
        for (uint32_t i = 0; i < files; ++i) {
            spend(records, 1, "trop d'entrées dans l'archive");
            const uint32_t id = c.u32();
            const uint8_t flag = c.u8();
            if (flag > 2) malformed("fiche d'allocation inconnue");
            std::optional<Entry> record;
            if (flag < 2) {
                Entry e;
                e.offset = c.u64();
                e.size = c.u64();
                e.compressed = c.u64();
                e.crc = c.u32();
                e.method = c.u8();
                // Les anciennes tables numérotent les méthodes ; les suivantes en gardent l'octet
                static constexpr std::array<uint8_t, 5> kOld{0, 0x01, 0x41, 0x81, 0xC1};
                if (level <= 2) e.method = e.method < kOld.size() ? kOld[e.method] : uint8_t(0);
                c.take((level >= 2 ? 4u : 0u) + (level >= 4 ? 4u : 0u));
                record = e;
            }
            if (flag == 0) {
                const size_t n = c.u16();
                const uint8_t* p = c.take(n);
                if (!names.contains(id)) { // seul le premier nom d'un numéro compte
                    std::string name = cleanUtf8(p, n);
                    spend(nameBytes, name.size(), "noms d'entrées trop longs");
                    names.emplace(id, std::move(name));
                }
            }
            // À date égale, la première table de la chaîne (la plus récente) l'emporte
            if (const auto it = latest.find(id); it == latest.end()) latest.emplace(id, Latest{date, record});
            else if (date > it->second.date) it->second = {date, record};
        }
        for (uint32_t i = 0; i < dirs; ++i) {
            spend(records, 1, "trop d'entrées dans l'archive");
            const size_t n = c.u16();
            c.take(10);
            c.take(n);
        }
    }
    for (const auto& [id, l] : latest)
        if (const auto name = names.find(id); l.entry && name != names.end()) entries_.insert_or_assign(name->second, *l.entry);
}

bool Archive::charge(size_t n)
{
    if (n > left()) return false;
    extracted_ += n;
    return true;
}

std::vector<uint8_t> Archive::read(const std::string& name)
{
    cancellationPoint();
    if (const auto it = failed_.find(name); it != failed_.end()) throw it->second;
    const auto it = entries_.find(name);
    if (it == entries_.end()) malformed("une entrée de l'archive manque");
    if (it->second.size > limits_.entry) limited("entrée de l'archive trop grande");
    const auto size = static_cast<size_t>(it->second.size);
    if (!charge(size)) limited("document trop grand"); // compté avant le travail, et gardé en cas d'échec
    try {
        return extract(it->second, size);
    } catch (const Error& e) {
        failed_.emplace(name, e);
        throw;
    }
}

static void byteDelta(std::vector<uint8_t>& b)
{
    uint8_t prev = 0;
    for (uint8_t& v : b) prev = v = static_cast<uint8_t>(v + prev);
}

// Défait le prédicteur que disent les bits hauts de la méthode
static void unpredict(std::vector<uint8_t>& b, uint8_t method)
{
    switch (method & 0xC0) {
    case 0: return;
    case 0x40: return byteDelta(b);
    case 0x80: break;
    default: unsupported("prédicteur d'une entrée de l'archive");
    }
    if (!(method & 0x20)) {
        uint16_t prev = 0;
        for (size_t i = 0; i + 1 < b.size(); i += 2) {
            prev = static_cast<uint16_t>(prev + (b[i] | b[i + 1] << 8));
            b[i] = static_cast<uint8_t>(prev);
            b[i + 1] = static_cast<uint8_t>(prev >> 8);
        }
        return;
    }
    byteDelta(b);
    if (b.size() != 0x10000) return;
    // Une tuile en 16 bits : tous les octets hauts, puis tous les octets bas
    const std::vector<uint8_t> planes = b;
    for (size_t i = 0; i < 0x8000; ++i) {
        b[2 * i] = planes[0x8000 + i];
        b[2 * i + 1] = planes[i];
    }
}

std::vector<uint8_t> Archive::extract(const Entry& e, size_t size) const
{
    if (e.offset > b_.size) malformed("données tronquées");
    Cursor c{b_, static_cast<size_t>(e.offset)};
    if (std::memcmp(c.take(4), "#Fil", 4) != 0) malformed("une entrée de l'archive n'a pas de données");
    const int method = e.method & 3;
    const uint64_t stored = method == 1 || method == 2 ? e.compressed : e.size;
    if (stored > c.left()) malformed("données tronquées");
    const auto n = static_cast<size_t>(stored);
    const uint8_t* p = c.take(n);
    std::vector<uint8_t> out;
    if (method == 1) {
        // Lu par morceaux : une petite entrée qui annonce 256 Mio ne les réserve pas d'avance
        z_stream z{};
        if (inflateInit(&z) != Z_OK) limited("mémoire insuffisante");
        z.next_in = const_cast<Bytef*>(p);
        z.avail_in = static_cast<uInt>(std::min<size_t>(n, UINT32_MAX));
        int r = Z_OK;
        while (r == Z_OK && out.size() < size) {
            const size_t at = out.size(), step = std::min(size - at, std::max<size_t>(at, 1 << 16));
            out.resize(at + step);
            z.next_out = out.data() + at;
            z.avail_out = static_cast<uInt>(step);
            r = inflate(&z, Z_NO_FLUSH);
            out.resize(at + step - z.avail_out);
            if (r == Z_OK && z.avail_out == step) r = Z_BUF_ERROR;
        }
        // Rien ne doit suivre ce qui est annoncé
        uint8_t extra;
        z.next_out = &extra;
        z.avail_out = 1;
        while (r == Z_OK && z.avail_out) {
            const uInt before = z.avail_in;
            r = inflate(&z, Z_NO_FLUSH);
            if (r == Z_OK && z.avail_in == before) break;
        }
        const bool more = z.avail_out == 0;
        inflateEnd(&z);
        if (r == Z_DATA_ERROR || r == Z_NEED_DICT || r == Z_BUF_ERROR || r == Z_STREAM_ERROR) malformed("entrée compressée abîmée");
        if (r == Z_MEM_ERROR) limited("mémoire insuffisante");
        if (r != Z_STREAM_END || more || out.size() != size) malformed("taille d'une entrée de l'archive");
    } else if (method == 2) {
        if (!zstdDecompress(p, n, size, out)) malformed("entrée compressée abîmée");
    } else {
        out.assign(p, p + n);
    }
    unpredict(out, e.method);
    if (crc32_z(0, out.data(), out.size()) != e.crc) malformed("somme de contrôle d'une entrée de l'archive");
    return out;
}

// ---------------------------------------------------------------- flux d'objets

void Object::buildIndex()
{
    index.clear();
    if (fields.size() <= kIndexedFields) return;
    index.reserve(fields.size());
    for (uint32_t i = 0; i < fields.size(); ++i) index.push_back({fields[i].first, i, i});
    std::stable_sort(index.begin(), index.end(), [](const auto& a, const auto& b) { return a[0] < b[0]; });
    size_t n = 0;
    for (const auto& e : index) {
        if (n && index[n - 1][0] == e[0]) index[n - 1][2] = e[2];
        else index[n++] = e;
    }
    index.resize(n);
    index.shrink_to_fit();
}

const Value* Object::get(Tag t, bool last) const
{
    if (!index.empty()) {
        const auto it = std::lower_bound(index.begin(), index.end(), t, [](const auto& e, Tag k) { return e[0] < k; });
        return it != index.end() && (*it)[0] == t ? &fields[(*it)[last ? 2 : 1]].second : nullptr;
    }
    const Value* found = nullptr;
    for (const auto& [k, v] : fields)
        if (k == t) {
            found = &v;
            if (!last) break;
        }
    return found;
}

size_t Stream::arraySize(ObjId id, Tag t) const
{
    const Value* v = field(id, t);
    const auto* a = v ? v->as<Value::Array>() : nullptr;
    return a ? a->size() : 0;
}

std::optional<ObjId> Stream::object(ObjId id, Tag t) const
{
    const Value* v = field(id, t);
    const auto* r = v ? v->as<Value::Ref>() : nullptr;
    return r ? r->id : std::nullopt;
}

std::vector<ObjId> Stream::list(ObjId id, Tag t) const
{
    std::vector<ObjId> out;
    const Value* v = field(id, t);
    if (const auto* a = v ? v->as<Value::Array>() : nullptr)
        for (const Value& e : *a)
            if (const auto* r = e.as<Value::Ref>(); r && r->id) out.push_back(*r->id);
    return out;
}

std::optional<double> Stream::number(ObjId id, Tag t) const
{
    const Value* v = field(id, t);
    const double* d = v ? v->as<double>() : nullptr;
    return d && std::isfinite(*d) ? std::optional(*d) : std::nullopt;
}

std::optional<int64_t> Stream::integer(ObjId id, Tag t) const
{
    const Value* v = field(id, t);
    if (!v) return std::nullopt;
    if (const auto* i = v->as<int64_t>()) return *i;
    const auto* u = v->as<uint64_t>();
    return u && *u <= INT64_MAX ? std::optional(static_cast<int64_t>(*u)) : std::nullopt;
}

std::optional<bool> Stream::boolean(ObjId id, Tag t) const
{
    const Value* v = field(id, t);
    const bool* b = v ? v->as<bool>() : nullptr;
    return b ? std::optional(*b) : std::nullopt;
}

const std::string* Stream::text(ObjId id, Tag t) const
{
    const Value* v = field(id, t);
    return v ? v->as<std::string>() : nullptr;
}

std::optional<Value::Enum> Stream::choice(ObjId id, Tag t) const
{
    const Value* v = field(id, t);
    const auto* e = v ? v->as<Value::Enum>() : nullptr;
    return e ? std::optional(*e) : std::nullopt;
}

bool Stream::copyNumbers(ObjId id, Tag t, double* out, size_t n) const
{
    const Value* v = field(id, t);
    const auto* f = v ? v->as<Value::Floats>() : nullptr;
    if (!f || f->size() != n || !std::all_of(f->begin(), f->end(), [](double d) { return std::isfinite(d); })) return false;
    std::copy(f->begin(), f->end(), out);
    return true;
}

const std::vector<uint8_t>* Stream::raw(ObjId id, Tag t) const
{
    const Value* v = field(id, t);
    return v ? v->as<Value::Raw>() : nullptr;
}

const std::string* Stream::entry(ObjId id, Tag t) const
{
    const Value* v = field(id, t);
    const auto* e = v ? v->as<Value::Entry>() : nullptr;
    return e ? &e->name : nullptr;
}

namespace {

class Parser {
public:
    explicit Parser(Bytes b) : c_{b} {}

    Stream run()
    {
        if (std::memcmp(c_.take(4), "\x00\xFFKS", 4) != 0) malformed("signature du flux du document");
        const int version = c_.u16();
        if (version > 2) unsupported("version du flux du document");
        const Tag type = c_.u32();
        c_.u16();
        if (version == 2) c_.u32();
        s_.root = push({type, {}, {}});
        auto f = fields(true, type);
        s_.objects[s_.root].fields = std::move(f);
        s_.objects[s_.root].buildIndex();
        return std::move(s_);
    }

private:
    using Fields = std::vector<std::pair<Tag, Value>>;
    Cursor c_;
    Stream s_;
    std::unordered_map<uint32_t, ObjId> shared_; // définis à leur première apparition
    size_t depth_ = 0, values_ = 0;

    ObjId push(Object o)
    {
        if (s_.objects.size() >= kMaxObjects) limited("trop d'objets");
        o.buildIndex();
        s_.objects.push_back(std::move(o));
        return static_cast<ObjId>(s_.objects.size() - 1);
    }

    void spend(size_t n)
    {
        if (n > kMaxValues - values_) limited("trop de valeurs dans le flux du document");
        values_ += n;
    }

    Value::Array room(size_t n)
    {
        spend(n);
        Value::Array a;
        a.reserve(n);
        return a;
    }

    // Le nombre d'éléments d'un tableau ; chacun prend au moins min octets
    size_t count(size_t min)
    {
        const size_t n = c_.u32();
        if (n > c_.left() / min) malformed("tableau plus long que ses données");
        return n;
    }

    std::string string()
    {
        const size_t n = c_.u32();
        return cleanUtf8(c_.take(n), n);
    }

    Value rawBytes(size_t n)
    {
        const uint8_t* p = c_.take(n);
        return {Value::Raw(p, p + n)};
    }

    Fields fields(bool tagged, Tag type)
    {
        if (++depth_ > kMaxDepth) limited("objets trop imbriqués");
        Fields out;
        for (;;) {
            const uint8_t t = c_.u8(), code = t & 0x7F;
            if (code == 0) break;
            spend(1);
            if ((values_ & 0xFFFF) == 0) cancellationPoint();
            const Tag tag = tagged ? c_.u32() : 0;
            out.emplace_back(tag, t & 0x80 ? array(code, type) : scalar(code, tagged, type));
        }
        --depth_;
        return out;
    }

    Value scalar(uint8_t code, bool tagged, Tag type)
    {
        const auto sign = [](uint64_t v, int bits) { return static_cast<int64_t>(v << (64 - bits)) >> (64 - bits); };
        switch (code) {
        case 0x01: return {uint64_t{c_.u8()}};
        case 0x02: return {uint64_t{c_.u16()}};
        case 0x03:
        case 0x2f:
        case 0x34: return {uint64_t{c_.u32()}};
        case 0x04: return {c_.u64()};
        case 0x05: return {sign(c_.u8(), 8)};
        case 0x06: return {sign(c_.u16(), 16)};
        case 0x07: return {sign(c_.u32(), 32)};
        case 0x08: return {static_cast<int64_t>(c_.u64())};
        case 0x09: return {static_cast<double>(c_.f32())};
        case 0x0a: return {c_.f64()};
        case 0x29: return {c_.u8() != 0};
        case 0x2a: {
            Value::Enum e;
            e.id = c_.u16();
            e.version = c_.u16();
            return {e};
        }
        case 0x2b:
        case 0x2e: return {string()};
        case 0x2c: return rawBytes(c_.u16());
        case 0x2d: return rawBytes(c_.u32());
        case 0x33:
            c_.u32();
            return {Value::Entry{string()}};
        case 0x75: {
            c_.u16();
            const size_t n = c_.u8();
            if (n > 8) malformed("indicateurs de plus de 64 bits");
            return rawBytes(n);
        }
        case 0x30: return {Value::Ref{push({type, fields(false, type), {}})}};
        case 0x31:
        case 0x32:
            if (!tagged) malformed("objet sans étiquette de champ");
            return code == 0x31 ? shared() : single(std::nullopt);
        default: break;
        }
        if (code >= 0x15 && code <= 0x19) {
            Value::Ints v(code - 0x13u);
            for (int32_t& i : v) i = static_cast<int32_t>(c_.u32());
            return {std::move(v)};
        }
        if (code >= 0x1f && code <= 0x28) {
            const bool wide = code >= 0x24;
            Value::Floats v(code - (wide ? 0x22u : 0x1du));
            for (double& d : v) d = wide ? c_.f64() : static_cast<double>(c_.f32());
            return {std::move(v)};
        }
        if (code >= 0x35 && code <= 0x74) return rawBytes(code - 0x34u);
        unsupported("type de champ inconnu dans le flux du document");
    }

    Value array(uint8_t code, Tag type)
    {
        Value::Array v;
        switch (code) {
        case 0x29: {
            const size_t n = c_.u32();
            const uint8_t* bits = c_.take(n / 8 + (n % 8 ? 1 : 0));
            v = room(n);
            for (size_t i = 0; i < n; ++i) v.push_back({(bits[i / 8] >> (i % 8) & 1) != 0});
            return {std::move(v)};
        }
        case 0x2a: {
            const size_t n = count(2);
            const uint16_t version = c_.u16();
            v = room(n);
            for (size_t i = 0; i < n; ++i) v.push_back({Value::Enum{c_.u16(), version}});
            return {std::move(v)};
        }
        case 0x2b:
        case 0x2e: {
            c_.u32();
            const size_t n = count(4);
            v = room(n);
            for (size_t i = 0; i < n; ++i) v.push_back({string()});
            return {std::move(v)};
        }
        case 0x2c: {
            const size_t n = c_.u32(), size = c_.u16();
            if (n > 0 && size == 0) malformed("tableau de fiches sans octets");
            if (size && n > c_.left() / size) malformed("tableau plus long que ses données");
            v = room(n);
            for (size_t i = 0; i < n; ++i) v.push_back(rawBytes(size));
            return {std::move(v)};
        }
        case 0x32: {
            const size_t n = count(1);
            const Tag of = c_.u32();
            c_.u16();
            v = room(n);
            for (size_t i = 0; i < n; ++i) v.push_back(single(of));
            return {std::move(v)};
        }
        case 0x2d:
        case 0x33:
        case 0x75: malformed("tableau d'un type qui n'en fait pas");
        default: break;
        }
        const size_t min = code == 0x02 || code == 0x06                                               ? 2
                           : code == 0x03 || code == 0x07 || code == 0x09 || code == 0x2f || code == 0x34 ? 4
                           : code == 0x04 || code == 0x08 || code == 0x0a                             ? 8
                           : code >= 0x15 && code <= 0x19                                             ? 4 * (code - 0x13u)
                           : code >= 0x1f && code <= 0x23                                             ? 4 * (code - 0x1du)
                           : code >= 0x24 && code <= 0x28                                             ? 8 * (code - 0x22u)
                           : code >= 0x35 && code <= 0x74                                             ? code - 0x34u
                                                                                                      : 1;
        const size_t n = count(min);
        v = room(n);
        for (size_t i = 0; i < n; ++i) v.push_back(scalar(code, true, type));
        return {std::move(v)};
    }

    // Un objet en place ; of : son type, donné une fois pour tout un tableau
    Value single(std::optional<Tag> of)
    {
        const uint8_t mark = c_.u8();
        if (mark == 0) return {Value::Ref{}};
        if (mark != 1) malformed("marque d'un objet");
        if (!of) {
            of = c_.u32();
            c_.u16();
        }
        return {Value::Ref{push({*of, fields(true, *of), {}})}};
    }

    Value shared()
    {
        const uint8_t mark = c_.u8();
        if (mark == 0) return {Value::Ref{}};
        const uint32_t key = c_.u32();
        const auto known = shared_.find(key);
        if (mark == 2) {
            if (known == shared_.end()) malformed("renvoi à un objet qui n'existe pas");
            return {Value::Ref{known->second}};
        }
        if (mark != 1) malformed("marque d'un objet");
        if (known != shared_.end()) malformed("objet défini deux fois");
        const ObjId id = push({}); // inscrit avant ses champs : ils peuvent renvoyer à lui
        shared_.emplace(key, id);
        Tag type = 0;
        Fields all;
        const auto add = [&all](Fields f) { std::move(f.begin(), f.end(), std::back_inserter(all)); };
        for (size_t chain = 0;;) {
            const uint8_t step = c_.u8();
            if (step == 2) break;
            if (step > 2) malformed("chaîne des types d'un objet");
            const Tag t = c_.u32();
            if (chain++ == 0) type = t;
            if (step == 1) break;
            c_.u16();
            add(fields(true, t));
            if (chain > 64) limited("chaîne des types d'un objet trop longue");
        }
        add(fields(true, type));
        Object& o = s_.objects[id];
        o.type = type;
        o.fields = std::move(all);
        o.buildIndex();
        return {Value::Ref{id}};
    }
};

} // namespace

Stream parseStream(Bytes b) { return Parser(b).run(); }

} // namespace img::affinity

#include "plugin.h"
#include "translate.h"

#include <wasm_export.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <thread>

namespace img::plugin {

namespace {

const char* kStartExport = "__imagine_start"; // fonction de démarrage du module, appelée par l'hôte sous budget

Error makeError(Error::Kind kind, std::string message)
{
    return Error{kind, std::move(message)};
}

bool fail(Error* error, Error::Kind kind, std::string message)
{
    if (error) *error = makeError(kind, std::move(message));
    return false;
}

// ---------------------------------------------------------------- UTF-8

std::vector<char32_t> decodeUtf8(std::string_view s, bool* ok)
{
    std::vector<char32_t> out;
    *ok = true;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        if (n == 0 || i + static_cast<size_t>(n) > s.size()) {
            *ok = false;
            return out;
        }
        char32_t cp = n == 1 ? c : n == 2 ? (c & 0x1F) : n == 3 ? (c & 0x0F) : (c & 0x07);
        for (int k = 1; k < n; ++k) {
            const unsigned char d = static_cast<unsigned char>(s[i + static_cast<size_t>(k)]);
            if ((d >> 6) != 2) {
                *ok = false;
                return out;
            }
            cp = (cp << 6) | (d & 0x3F);
        }
        out.push_back(cp);
        i += static_cast<size_t>(n);
    }
    return out;
}

std::string encodeUtf8(const std::vector<char32_t>& cps, size_t from, size_t to)
{
    std::string out;
    for (size_t i = from; i < to; ++i) {
        const char32_t cp = cps[i];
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
    return out;
}

struct Range {
    char32_t lo, hi;
};
// Caractères de format Unicode (invisibles : marques bidi, espaces sans chasse, trait d'union conditionnel…)
constexpr Range kFormat[] = {{0xAD, 0xAD},       {0x600, 0x605},     {0x61C, 0x61C},     {0x6DD, 0x6DD},   {0x70F, 0x70F},
                             {0x890, 0x891},     {0x8E2, 0x8E2},     {0x180E, 0x180E},   {0x200B, 0x200F}, {0x202A, 0x202E},
                             {0x2060, 0x2064},   {0x2066, 0x206F},   {0xFEFF, 0xFEFF},   {0xFFF9, 0xFFFB}, {0x110BD, 0x110BD},
                             {0x110CD, 0x110CD}, {0x13430, 0x1343F}, {0x1BCA0, 0x1BCA3}, {0x1D173, 0x1D17A}, {0xE0001, 0xE0001},
                             {0xE0020, 0xE007F}};
// Blancs invisibles (remplissages hangul, braille vide, sélecteurs de variante…)
constexpr Range kBlank[] = {{0x34F, 0x34F},   {0x115F, 0x1160}, {0x17B4, 0x17B5}, {0x180B, 0x180D},   {0x180F, 0x180F},
                            {0x2065, 0x2065}, {0x2800, 0x2800}, {0x3164, 0x3164}, {0xFE00, 0xFE0F},   {0xFFA0, 0xFFA0},
                            {0xFFF0, 0xFFF8}, {0xE0000, 0xE0000}, {0xE0002, 0xE001F}, {0xE0080, 0xE0FFF}};

template <size_t N> bool inRanges(char32_t c, const Range (&r)[N])
{
    return std::any_of(std::begin(r), std::end(r), [c](const Range& x) { return c >= x.lo && c <= x.hi; });
}

bool isControl(char32_t c)
{
    return c < 0x20 || (c >= 0x7F && c < 0xA0);
}

bool isSpace(char32_t c)
{
    return c == ' ' || (c >= 0x09 && c <= 0x0D) || c == 0x85 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) || c == 0x2028 ||
           c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}

bool hiddenFormat(char32_t c)
{
    return c != 0x200C && c != 0x200D && inRanges(c, kFormat);
}

bool visible(char32_t c)
{
    return !isSpace(c) && !isControl(c) && !inRanges(c, kFormat) && !inRanges(c, kBlank);
}

bool validKey(std::string_view k)
{
    if (k.empty() || k.size() > 64 || k[0] == '_') return false;
    for (char c : k)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_')) return false;
    return k != "id" && k != "layer" && k != "target" && k != "channel";
}

// ---------------------------------------------------------------- binaire WebAssembly

bool readLeb(const std::vector<uint8_t>& b, size_t& pos, uint32_t& value)
{
    value = 0;
    for (int i = 0; i < 5; ++i) {
        if (pos >= b.size()) return false;
        const uint8_t byte = b[pos++];
        value |= static_cast<uint32_t>(byte & 0x7F) << (7 * i);
        if (!(byte & 0x80)) return true;
    }
    return false;
}

void writeLeb(std::vector<uint8_t>& out, uint32_t v)
{
    do {
        uint8_t byte = v & 0x7F;
        v >>= 7;
        if (v) byte |= 0x80;
        out.push_back(byte);
    } while (v);
}

// Ce qu'un fichier qui n'est pas du WebAssembly semble être, d'après sa signature
std::string formatHint(const std::vector<uint8_t>& b)
{
    const auto starts = [&](std::initializer_list<uint8_t> sig) { return b.size() >= sig.size() && std::equal(sig.begin(), sig.end(), b.begin()); };
    if (starts({'M', 'Z'})) return img::translate("core", "un exécutable ou une bibliothèque Windows (un .dll, ou un module externe de Photoshop comme .8bf/.8bt)");
    if (starts({0x7F, 'E', 'L', 'F'})) return img::translate("core", "une bibliothèque Linux (ELF)");
    if (starts({0xCE, 0xFA, 0xED, 0xFE}) || starts({0xCF, 0xFA, 0xED, 0xFE}) || starts({0xCA, 0xFE, 0xBA, 0xBE}) || starts({0xBE, 0xBA, 0xFE, 0xCA}))
        return img::translate("core", "un binaire macOS (Mach-O)");
    if (starts({0x50, 0x4B, 0x03, 0x04}) || starts({0x50, 0x4B, 0x05, 0x06})) return img::translate("core", "une archive zip");
    return {};
}

// Prépare le module pour WAMR : sa fonction de démarrage (qui tournerait sans budget pendant l'instanciation)
// devient une exportation que l'hôte appelle sous budget ; une mémoire initiale plus grande que le plafond est
// refusée.
bool prepareModule(std::vector<uint8_t>& bytes, const Limits& limits, bool* hasStart, Error* error)
{
    *hasStart = false;
    if (bytes.size() < 8 || !(bytes[4] == 1 && bytes[5] == 0 && bytes[6] == 0 && bytes[7] == 0)) return true; // WAMR jugera
    struct Section {
        uint8_t id;
        size_t begin, payload, end;
    };
    std::vector<Section> sections;
    size_t pos = 8;
    while (pos < bytes.size()) {
        const size_t begin = pos;
        const uint8_t id = bytes[pos++];
        uint32_t size;
        if (!readLeb(bytes, pos, size) || pos + size > bytes.size()) return true; // mal formé : WAMR le dira
        sections.push_back({id, begin, pos, pos + size});
        pos += size;
    }
    std::optional<uint32_t> start;
    for (const Section& s : sections) {
        if (s.id == 5) { // mémoires : la page initiale ne doit pas dépasser le plafond
            size_t p = s.payload;
            uint32_t count, flags, minPages;
            if (readLeb(bytes, p, count) && count > 0 && readLeb(bytes, p, flags) && readLeb(bytes, p, minPages) &&
                static_cast<uint64_t>(minPages) * 65536 > limits.maxMemoryBytes)
                return fail(error, Error::Kind::Limit,
                            img::arg(img::arg(img::translate("core", "budget de mémoire (mémoire initiale de %1 Mio, limite %2 Mio)"), std::to_string(minPages / 16)),
                                     std::to_string(limits.maxMemoryBytes >> 20)));
        }
        if (s.id == 8) {
            size_t p = s.payload;
            uint32_t index;
            if (!readLeb(bytes, p, index)) return true;
            start = index;
        }
    }
    if (!start) return true;
    *hasStart = true;
    std::vector<uint8_t> out(bytes.begin(), bytes.begin() + 8);
    bool exported = false;
    const auto exportEntry = [&](std::vector<uint8_t>& payload) {
        const std::string name = kStartExport;
        writeLeb(payload, static_cast<uint32_t>(name.size()));
        payload.insert(payload.end(), name.begin(), name.end());
        payload.push_back(0x00); // fonction
        writeLeb(payload, *start);
    };
    for (const Section& s : sections) {
        if (s.id == 8) continue;
        if (s.id == 7) {
            size_t p = s.payload;
            uint32_t count;
            if (!readLeb(bytes, p, count)) return true;
            std::vector<uint8_t> payload;
            writeLeb(payload, count + 1);
            payload.insert(payload.end(), bytes.begin() + static_cast<std::ptrdiff_t>(p), bytes.begin() + static_cast<std::ptrdiff_t>(s.end));
            exportEntry(payload);
            out.push_back(7);
            writeLeb(out, static_cast<uint32_t>(payload.size()));
            out.insert(out.end(), payload.begin(), payload.end());
            exported = true;
            continue;
        }
        // Sans section des exportations, elle se place avant la section 8 (démarrage) : ordre des sections
        if (!exported && s.id != 0 && s.id > 7) {
            std::vector<uint8_t> payload;
            writeLeb(payload, 1);
            exportEntry(payload);
            out.push_back(7);
            writeLeb(out, static_cast<uint32_t>(payload.size()));
            out.insert(out.end(), payload.begin(), payload.end());
            exported = true;
        }
        out.insert(out.end(), bytes.begin() + static_cast<std::ptrdiff_t>(s.begin), bytes.begin() + static_cast<std::ptrdiff_t>(s.end));
    }
    if (!exported) {
        std::vector<uint8_t> payload;
        writeLeb(payload, 1);
        exportEntry(payload);
        out.push_back(7);
        writeLeb(out, static_cast<uint32_t>(payload.size()));
        out.insert(out.end(), payload.begin(), payload.end());
    }
    bytes = std::move(out);
    return true;
}

// ---------------------------------------------------------------- WAMR

void initRuntime()
{
    static std::once_flag once;
    std::call_once(once, [] {
        RuntimeInitArgs args;
        std::memset(&args, 0, sizeof args);
        args.mem_alloc_type = Alloc_With_System_Allocator;
        wasm_runtime_full_init(&args);
        wasm_runtime_set_log_level(WASM_LOG_LEVEL_FATAL);
    });
}

// Un fil qui appelle WAMR doit avoir son environnement (sauf celui qui l'a initialisé)
struct ThreadEnv {
    bool mine = false;
    ThreadEnv()
    {
        if (!wasm_runtime_thread_env_inited()) mine = wasm_runtime_init_thread_env();
    }
    ~ThreadEnv()
    {
        if (mine) wasm_runtime_destroy_thread_env();
    }
};

struct Deadline {
    std::chrono::steady_clock::time_point at;
    std::atomic<bool> stop{false};
    std::mutex lock;
    std::optional<Error> first; // la cause de l'arrêt, gardée pour toutes les bandes

    explicit Deadline(int ms) : at(std::chrono::steady_clock::now() + std::chrono::milliseconds(ms)) {}
    void abort(const Error& e)
    {
        std::lock_guard g(lock);
        if (!first) first = e;
        stop = true;
    }
    bool check(Error* error)
    {
        if (!stop && std::chrono::steady_clock::now() >= at) abort(makeError(Error::Kind::Limit, img::translate("core", "budget de temps")));
        if (!stop) return true;
        std::lock_guard g(lock);
        if (error && first) *error = *first;
        return false;
    }
};

} // namespace

std::string Error::text() const
{
    switch (kind) {
    case Kind::Module: return img::arg(img::translate("core", "Module externe invalide : %1"), message);
    case Kind::Abi: return img::arg(img::translate("core", "Interface du module externe : %1"), message);
    case Kind::Manifest: return img::arg(img::translate("core", "Manifeste du module externe : %1"), message);
    case Kind::Trap: return img::arg(img::translate("core", "Le module externe s'est arrêté sur une erreur : %1"), message);
    case Kind::Limit: return img::arg(img::translate("core", "Le module externe a dépassé son %1"), message);
    case Kind::Params: return img::arg(img::translate("core", "Paramètres du module externe : %1"), message);
    case Kind::Failed: return img::arg(img::translate("core", "Échec du module externe : %1"), message);
    case Kind::NotFound: return img::arg(img::translate("core", "Aucun module externe « %1 » n'est installé"), message);
    case Kind::Io: return message;
    }
    return message;
}

// ---------------------------------------------------------------- manifeste

bool validId(std::string_view id)
{
    if (id.empty() || id.size() > 64) return false;
    return std::all_of(id.begin(), id.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-'; });
}

std::string trimName(std::string_view name)
{
    bool ok;
    const std::vector<char32_t> cps = decodeUtf8(name, &ok);
    if (!ok) return std::string(name);
    const auto pad = [](char32_t c) { return isSpace(c) || c == 0x200C || c == 0x200D || inRanges(c, kBlank); };
    size_t from = 0, to = cps.size();
    while (from < to && pad(cps[from])) ++from;
    while (to > from && pad(cps[to - 1])) --to;
    // Un sélecteur de variante (ou autre marque) qui suit le dernier caractère gardé lui appartient
    const auto attaches = [](char32_t c) {
        return c == 0x34F || c == 0x17B4 || c == 0x17B5 || (c >= 0x180B && c <= 0x180D) || c == 0x180F || (c >= 0xFE00 && c <= 0xFE0F) ||
               (c >= 0xE0100 && c <= 0xE01EF);
    };
    if (to > from && to < cps.size() && attaches(cps[to])) ++to;
    return encodeUtf8(cps, from, to);
}

bool printableName(std::string_view name)
{
    bool ok;
    const std::vector<char32_t> cps = decodeUtf8(name, &ok);
    if (!ok || cps.empty() || cps.size() > 64) return false;
    if (!std::any_of(cps.begin(), cps.end(), visible)) return false;
    return std::none_of(cps.begin(), cps.end(), [](char32_t c) { return isControl(c) || c == 0x2028 || c == 0x2029 || hiddenFormat(c); });
}

std::optional<Manifest> Manifest::parse(std::string_view text, Error* error)
{
    const auto bad = [error](std::string msg) -> std::optional<Manifest> {
        fail(error, Error::Kind::Manifest, std::move(msg));
        return std::nullopt;
    };
    if (text.size() > kMaxManifestBytes)
        return bad(img::arg(img::arg(img::translate("core", "le manifeste fait %1 octets (limite %2)"), std::to_string(text.size())), std::to_string(kMaxManifestBytes)));
    bool utf8;
    decodeUtf8(text, &utf8);
    if (!utf8) return bad(img::translate("core", "le manifeste n'est pas en UTF-8"));
    std::string why;
    const std::optional<json::Value> doc = json::parse(text, &why);
    if (!doc) return bad(why);
    if (!doc->isObject()) return bad(img::translate("core", "le manifeste doit être un objet JSON"));
    Manifest m;
    const auto str = [&](const char* key, std::string& out, bool required) {
        const json::Value* v = doc->find(key);
        if (!v || v->isNull()) return !required;
        if (!v->isString()) return false;
        out = v->toString();
        return true;
    };
    if (!str("id", m.id, true)) return bad(img::translate("core", "« id » manquant ou qui n'est pas une chaîne"));
    if (!str("name", m.name, true)) return bad(img::translate("core", "« name » manquant ou qui n'est pas une chaîne"));
    if (!str("version", m.version, false) || !str("description", m.description, false) || !str("author", m.author, false))
        return bad(img::translate("core", "« version », « description » et « author » sont des chaînes"));
    std::string kind;
    if (!str("kind", kind, true)) return bad(img::translate("core", "« kind » manquant"));
    if (kind != "filter") return bad(img::arg(img::translate("core", "type « %1 » inconnu (seul « filter » existe)"), kind));
    if (const json::Value* v = doc->find("overlap"); v && !v->isNull()) {
        if (!v->isNumber() || v->toNumber() < 0 || v->toNumber() != std::floor(v->toNumber())) return bad(img::translate("core", "« overlap » doit être un entier positif"));
        if (v->toNumber() > kMaxOverlap) return bad(img::arg(img::arg(img::translate("core", "« overlap » %1 dépasse %2"), std::to_string(static_cast<long long>(v->toNumber()))), std::to_string(kMaxOverlap)));
        m.overlap = static_cast<int>(v->toNumber());
    }
    if (const auto* v = doc->find("imagineLayerCopy")) {
        if (!v->isBool()) return bad(img::translate("core", "« imagineLayerCopy » doit être un booléen"));
        m.layerCopy = v->toBool();
    }
    if (const json::Value* v = doc->find("area"); v && !v->isNull()) {
        if (!v->isString() || (v->toString() != "content" && v->toString() != "canvas")) return bad(img::translate("core", "« area » doit être « content » ou « canvas »"));
        m.canvasArea = v->toString() == "canvas";
    }
    if (const json::Value* params = doc->find("params"); params && !params->isNull()) {
        if (!params->isObject()) return bad(img::translate("core", "« params » doit être un objet"));
        if (params->members().size() > static_cast<size_t>(kMaxParams))
            return bad(img::arg(img::translate("core", "trop de paramètres (limite %1)"), std::to_string(kMaxParams)));
        for (const auto& [key, spec] : params->members()) {
            if (!validKey(key)) return bad(img::arg(img::translate("core", "nom de paramètre invalide « %1 »"), key));
            const std::string badRange = img::arg(img::translate("core", "paramètre « %1 » : plage invalide"), key);
            if (!spec.isObject()) return bad(img::arg(img::translate("core", "paramètre « %1 » : un objet est attendu"), key));
            const json::Value* type = spec.find("type");
            if (!type || !type->isString()) return bad(img::arg(img::translate("core", "paramètre « %1 » : « type » manquant"), key));
            ParamSpec p;
            p.name = key;
            if (const auto* group = spec.find("imagineSection")) {
                if (group->isString()) p.section = trimName(group->toString());
                if (!printableName(p.section))
                    return bad(img::arg(img::translate("core", "Section du paramètre « %1 » incorrecte."), key));
            }
            const auto number = [&](const char* k, double& out, std::optional<double> fallback) {
                const json::Value* v = spec.find(k);
                if (!v || v->isNull()) {
                    if (!fallback) return false;
                    out = *fallback;
                    return true;
                }
                if (!v->isNumber()) return false;
                out = v->toNumber();
                return true;
            };
            const json::Value* unit = spec.find("unit");
            const bool px = unit && unit->isString() && unit->toString() == "px"; // toute autre valeur : sans unité
            const std::string& t = type->toString();
            if (t == "number") {
                p.type = ParamSpec::Type::Number;
                if (!number("min", p.min, std::nullopt) || !number("max", p.max, std::nullopt) || !number("default", p.def, std::nullopt))
                    return bad(img::arg(img::translate("core", "paramètre « %1 » : « min », « max » et « default » sont obligatoires"), key));
                if (!std::isfinite(p.min) || !std::isfinite(p.max) || !std::isfinite(p.def) || p.min > p.max) return bad(badRange);
                p.pixels = px;
            } else if (t == "int") {
                p.type = ParamSpec::Type::Int;
                if (!number("min", p.min, -1'000'000.0) || !number("max", p.max, 1'000'000.0) || !number("default", p.def, 0.0))
                    return bad(badRange);
                p.min = std::round(p.min);
                p.max = std::round(p.max);
                p.def = std::round(p.def);
                if (!std::isfinite(p.min) || !std::isfinite(p.max) || p.min > p.max) return bad(badRange);
                p.pixels = px;
            } else if (t == "bool") {
                p.type = ParamSpec::Type::Bool;
                if (const json::Value* d = spec.find("default"); d && !d->isNull()) {
                    if (!d->isBool()) return bad(img::arg(img::translate("core", "paramètre « %1 » : « default » doit valoir true ou false"), key));
                    p.boolDefault = d->toBool();
                }
            } else if (t == "choice") {
                p.type = ParamSpec::Type::Choice;
                const json::Value* options = spec.find("options");
                const std::string badChoices = img::arg(img::translate("core", "paramètre « %1 » : les choix sont 1 à 64 chaînes non vides, sans | ni \""), key);
                if (!options || !options->isArray() || options->items().empty() || options->items().size() > 64) return bad(badChoices);
                for (const json::Value& o : options->items()) {
                    if (!o.isString() || o.toString().empty() || o.toString().find_first_of("|\"") != std::string::npos) return bad(badChoices);
                    p.options.push_back(o.toString());
                }
                if (const json::Value* d = spec.find("default"); d && !d->isNull()) {
                    if (!d->isString() || std::find(p.options.begin(), p.options.end(), d->toString()) == p.options.end())
                        return bad(img::arg(img::translate("core", "paramètre « %1 » : le défaut n'est pas l'un des choix"), key));
                    p.choiceDefault = d->toString();
                }
            } else {
                return bad(img::arg(img::arg(img::translate("core", "paramètre « %1 » : type « %2 » inconnu"), key), t));
            }
            m.params.push_back(std::move(p));
        }
    }
    if (const auto* presets = doc->find("imaginePresets")) {
        if (!presets->isObject() || presets->members().size() > 64)
            return bad(img::translate("core", "« imaginePresets » doit contenir au plus 64 préréglages nommés."));
        for (const auto& [title, settings] : presets->members()) {
            const auto name = trimName(title);
            const auto invalid = img::arg(img::translate("core", "Préréglage du module incorrect « %1 »."), name);
            if (!printableName(name) || !settings.isObject() || settings.members().empty() ||
                std::ranges::any_of(m.presets, [&](const Preset& p) { return p.name == name; })) return bad(invalid);
            // Vérifier aussi les noms. Une faute de frappe ne doit pas rappeler le défaut en silence.
            const auto resolved = m.resolve(settings, nullptr);
            if (!resolved) return bad(invalid);
            for (const auto& [key, value] : settings.members()) {
                const auto* actual = resolved->find(key);
                if (!actual || value.isNull() || (value.isNumber() && value.toNumber() != actual->toNumber())) return bad(invalid);
            }
            m.presets.push_back({name, *resolved});
        }
    }
    m.name = trimName(m.name);
    if (!validId(m.id)) return bad(img::arg(img::translate("core", "identifiant « %1 » invalide : 1 à 64 caractères parmi A-Z a-z 0-9 . _ -"), m.id));
    if (!printableName(m.name)) return bad(img::translate("core", "« name » doit compter 1 à 64 caractères imprimables"));
    if (m.version.size() > 32 || m.description.size() > 1024 || m.author.size() > 128)
        return bad(img::translate("core", "« version », « description » ou « author » est trop long"));
    return m;
}

double Manifest::previewScale(const json::Value& given, double wanted) const
{
    for (const ParamSpec& p : params) {
        const json::Value* v = given.find(p.name);
        if (!p.pixels || p.min <= 0) continue;
        const double value = v && v->isNumber() ? v->toNumber() : p.def;
        if (value > 0) wanted = std::max(wanted, p.min / value);
    }
    return std::min(1.0, wanted);
}

json::Value Manifest::scaled(const json::Value& given, double scale) const
{
    json::Value out = given;
    for (const ParamSpec& p : params) {
        if (!p.pixels) continue;
        const json::Value* v = given.find(p.name);
        out.set(p.name, (v && v->isNumber() ? v->toNumber() : p.def) * scale); // arrondi et borné par resolve
    }
    return out;
}

std::optional<json::Value> Manifest::resolve(const json::Value& given, Error* error) const
{
    if (!given.isNull() && !given.isObject()) {
        fail(error, Error::Kind::Params, img::translate("core", "les paramètres doivent être un objet JSON"));
        return std::nullopt;
    }
    json::Value out = json::Value::object();
    for (const ParamSpec& p : params) {
        const json::Value* v = given.find(p.name);
        if (v && v->isNull()) v = nullptr;
        const auto wrong = [&](const std::string& what) {
            fail(error, Error::Kind::Params, img::arg(img::arg(img::translate("core", "« %1 » doit être %2"), p.name), what));
            return std::nullopt;
        };
        switch (p.type) {
        case ParamSpec::Type::Number:
            if (v && !(v->isNumber() && std::isfinite(v->toNumber()))) return wrong(img::translate("core", "un nombre"));
            out.set(p.name, std::clamp(v ? v->toNumber() : p.def, p.min, p.max));
            break;
        case ParamSpec::Type::Int:
            if (v && !(v->isNumber() && std::isfinite(v->toNumber()))) return wrong(img::translate("core", "un nombre"));
            out.set(p.name, std::clamp(std::round(v ? v->toNumber() : p.def), p.min, p.max));
            break;
        case ParamSpec::Type::Bool:
            if (v && !v->isBool()) return wrong(img::translate("core", "true ou false"));
            out.set(p.name, v ? v->toBool() : p.boolDefault);
            break;
        case ParamSpec::Type::Choice: {
            if (!v) {
                out.set(p.name, p.choiceDefault.empty() ? p.options.front() : p.choiceDefault);
                break;
            }
            if (!v->isString()) return wrong(img::translate("core", "une chaîne"));
            if (std::find(p.options.begin(), p.options.end(), v->toString()) == p.options.end()) {
                std::string list;
                for (const std::string& o : p.options) list += (list.empty() ? "" : ", ") + o;
                fail(error, Error::Kind::Params, img::arg(img::arg(img::translate("core", "« %1 » doit être l'un de : %2"), p.name), list));
                return std::nullopt;
            }
            out.set(p.name, v->toString());
            break;
        }
        }
    }
    return out;
}

// ---------------------------------------------------------------- module chargé

struct Plugin::Module {
    std::vector<uint8_t> bytes; // WAMR garde des pointeurs dans le binaire : il vit autant que le module
    wasm_module_t module = nullptr;
    bool hasStart = false;
    ~Module()
    {
        if (module) wasm_runtime_unload(module);
    }
};

namespace {

// Une instance neuve : son environnement d'exécution, sa mémoire
struct Instance {
    wasm_module_inst_t inst = nullptr;
    wasm_exec_env_t env = nullptr;
    ~Instance()
    {
        if (env) wasm_runtime_destroy_exec_env(env);
        if (inst) wasm_runtime_deinstantiate(inst);
    }
};

std::mutex& instantiateLock()
{
    static std::mutex m;
    return m;
}

bool callWasm(Instance& in, wasm_function_inst_t f, std::vector<wasm_val_t> args, wasm_val_t* result, uint64_t fuel, Error* error)
{
    wasm_runtime_set_instruction_count_limit(in.env, static_cast<int>(std::min<uint64_t>(fuel, INT_MAX)));
    const bool ok = wasm_runtime_call_wasm_a(in.env, f, result ? 1 : 0, result, static_cast<uint32_t>(args.size()), args.empty() ? nullptr : args.data());
    if (ok) return true;
    const char* e = wasm_runtime_get_exception(in.inst);
    const std::string what = e ? e : "";
    wasm_runtime_clear_exception(in.inst);
    if (what.find("instruction limit exceeded") != std::string::npos) return fail(error, Error::Kind::Limit, img::translate("core", "budget d'instructions"));
    return fail(error, Error::Kind::Trap, what.rfind("Exception: ", 0) == 0 ? what.substr(11) : what);
}

// La fonction exportée name, avec ses types (0 : i32, 1 : i64)
wasm_function_inst_t exported(Instance& in, const char* name, std::initializer_list<wasm_valkind_t> params,
                              std::initializer_list<wasm_valkind_t> results, Error* error)
{
    wasm_function_inst_t f = wasm_runtime_lookup_function(in.inst, name);
    const auto badSig = [&] {
        fail(error, Error::Kind::Abi, img::arg(img::translate("core", "l'exportation « %1 » manque ou n'a pas la bonne signature"), name));
        return nullptr;
    };
    if (!f) return badSig();
    if (wasm_func_get_param_count(f, in.inst) != params.size() || wasm_func_get_result_count(f, in.inst) != results.size()) return badSig();
    std::vector<wasm_valkind_t> p(params.size()), r(results.size());
    if (!p.empty()) wasm_func_get_param_types(f, in.inst, p.data());
    if (!r.empty()) wasm_func_get_result_types(f, in.inst, r.data());
    if (!std::equal(p.begin(), p.end(), params.begin()) || !std::equal(r.begin(), r.end(), results.begin())) return badSig();
    return f;
}

wasm_val_t i32(int32_t v)
{
    wasm_val_t x;
    std::memset(&x, 0, sizeof x);
    x.kind = WASM_I32;
    x.of.i32 = v;
    return x;
}

uint8_t* memoryAt(Instance& in, uint64_t offset, uint64_t size)
{
    if (offset > UINT32_MAX || size > UINT32_MAX) return nullptr;
    if (!wasm_runtime_validate_app_addr(in.inst, offset, size)) {
        wasm_runtime_clear_exception(in.inst);
        return nullptr;
    }
    return static_cast<uint8_t*>(wasm_runtime_addr_app_to_native(in.inst, offset));
}

} // namespace

Plugin::~Plugin() = default;

namespace {

bool instantiate(const Plugin::Module& mod, const Limits& limits, Instance& in, Error* error)
{
    char err[256] = {};
    InstantiationArgs args{};
    args.default_stack_size = limits.stackBytes;
    args.host_managed_heap_size = 0;
    args.max_memory_pages = static_cast<uint32_t>(std::max<size_t>(1, limits.maxMemoryBytes / 65536));
    {
        std::lock_guard g(instantiateLock());
        in.inst = wasm_runtime_instantiate_ex(mod.module, &args, err, sizeof err);
    }
    if (!in.inst) return fail(error, Error::Kind::Module, err);
    in.env = wasm_runtime_create_exec_env(in.inst, limits.stackBytes);
    if (!in.env) return fail(error, Error::Kind::Failed, img::translate("core", "environnement d'exécution impossible à créer"));
    if (!wasm_runtime_lookup_memory(in.inst, "memory"))
        return fail(error, Error::Kind::Abi, img::translate("core", "le module doit exporter sa mémoire linéaire sous le nom « memory »"));
    if (mod.hasStart) {
        // La fonction de démarrage : une tranche de budget au plus, comme PhotoCraft
        wasm_function_inst_t start = wasm_runtime_lookup_function(in.inst, kStartExport);
        if (!start || !callWasm(in, start, {}, nullptr, std::min<uint64_t>(limits.fuelBase, 20'000'000), error)) {
            if (!start) fail(error, Error::Kind::Module, img::translate("core", "fonction de démarrage introuvable"));
            return false;
        }
    }
    return true;
}

} // namespace

std::shared_ptr<Plugin> Plugin::load(const std::vector<uint8_t>& source, const Limits& limits, Error* error)
{
    if (source.size() > limits.maxModuleBytes) {
        fail(error, Error::Kind::Module,
             img::arg(img::arg(img::translate("core", "le module fait %1 octets (limite %2)"), std::to_string(source.size())), std::to_string(limits.maxModuleBytes)));
        return nullptr;
    }
    if (source.size() < 4 || std::memcmp(source.data(), "\0asm", 4) != 0) {
        std::string msg = img::translate("core", "ce n'est pas un binaire WebAssembly (en-tête \\0asm absent)");
        if (const std::string hint = formatHint(source); !hint.empty())
            msg = img::arg(img::arg(img::translate("core", "%1 ; ce fichier semble être %2 - les modules externes sont des modules WebAssembly (.wasm)"), msg), hint);
        fail(error, Error::Kind::Module, msg);
        return nullptr;
    }
    initRuntime();
    ThreadEnv threadEnv;
    std::shared_ptr<Plugin> p(new Plugin);
    p->limits_ = limits;
    p->size_ = source.size();
    p->module_ = std::make_unique<Module>();
    Module& mod = *p->module_;
    mod.bytes = source;
    if (!prepareModule(mod.bytes, limits, &mod.hasStart, error)) return nullptr;
    char err[256] = {};
    mod.module = wasm_runtime_load(mod.bytes.data(), static_cast<uint32_t>(mod.bytes.size()), err, sizeof err);
    if (!mod.module) {
        fail(error, Error::Kind::Module, err);
        return nullptr;
    }
    if (wasm_runtime_get_import_count(mod.module) > 0) {
        wasm_import_t imp;
        std::memset(&imp, 0, sizeof imp);
        wasm_runtime_get_import_type(mod.module, 0, &imp);
        fail(error, Error::Kind::Abi,
             img::arg(img::arg(img::translate("core", "le module importe « %1.%2 », mais un module externe ne reçoit aucun import (ni WASI, ni fichiers, ni réseau)"),
                               imp.module_name ? imp.module_name : "?"),
                      imp.name ? imp.name : "?"));
        return nullptr;
    }
    Instance in;
    if (!instantiate(mod, limits, in, error)) return nullptr;
    wasm_function_inst_t version = exported(in, "pc_abi_version", {}, {WASM_I32}, error);
    if (!version) return nullptr;
    wasm_val_t r;
    if (!callWasm(in, version, {}, &r, limits.fuelBase, error)) return nullptr;
    if (r.of.i32 != kAbiVersion) {
        fail(error, Error::Kind::Abi,
             img::arg(img::arg(img::translate("core", "pc_abi_version a rendu %1 ; Imagine connaît la version %2"), std::to_string(r.of.i32)), std::to_string(kAbiVersion)));
        return nullptr;
    }
    wasm_function_inst_t manifest = exported(in, "pc_manifest", {}, {WASM_I64}, error);
    if (!manifest || !callWasm(in, manifest, {}, &r, limits.fuelBase, error)) return nullptr;
    const uint64_t packed = static_cast<uint64_t>(r.of.i64);
    const uint64_t ptr = packed & 0xFFFFFFFFu, len = packed >> 32;
    if (len > kMaxManifestBytes) {
        fail(error, Error::Kind::Manifest,
             img::arg(img::arg(img::translate("core", "le manifeste fait %1 octets (limite %2)"), std::to_string(len)), std::to_string(kMaxManifestBytes)));
        return nullptr;
    }
    const uint8_t* text = memoryAt(in, ptr, len);
    if (!text && len > 0) {
        fail(error, Error::Kind::Abi, img::translate("core", "pc_manifest pointe hors de la mémoire"));
        return nullptr;
    }
    auto m = Manifest::parse(std::string_view(reinterpret_cast<const char*>(text ? text : reinterpret_cast<const uint8_t*>("")), len), error);
    if (!m) return nullptr;
    p->manifest_ = std::move(*m);
    // Les autres exportations doivent exister, avec les bons types
    if (!exported(in, "pc_alloc", {WASM_I32}, {WASM_I32}, error)) return nullptr;
    if (!exported(in, "pc_filter", {WASM_I32, WASM_I32, WASM_I32, WASM_I32, WASM_I32, WASM_I32, WASM_I32, WASM_I32}, {WASM_I32}, error)) return nullptr;
    // Maximum déclaré par le module, déjà ramené à la limite par WAMR : il décide du nombre de bandes en parallèle
    p->memoryBytes_ = std::min<size_t>(limits.maxMemoryBytes, static_cast<size_t>(wasm_memory_get_max_page_count(wasm_runtime_get_default_memory(in.inst))) * 65536);
    return p;
}

// ---------------------------------------------------------------- application

namespace {

// Le mode d'un document, numéroté et nommé comme dans un PSD (argument format de pc_filter, « mode » de _image)
std::pair<int, const char*> modeOf(ColorMode m)
{
    switch (m) {
    case ColorMode::Bitmap: return {0, "bitmap"};
    case ColorMode::Grayscale: return {1, "grayscale"};
    case ColorMode::Indexed: return {2, "indexed"};
    case ColorMode::Cmyk: return {4, "cmyk"};
    case ColorMode::Multichannel: return {7, "multichannel"};
    case ColorMode::Duotone: return {8, "duotone"};
    case ColorMode::Lab: return {9, "lab"};
    default: return {3, "rgb"};
    }
}

struct BandJob {
    int x, y, w, h; // bande, dans px (sans les marges)
};

} // namespace

bool Plugin::apply(FloatImage& px, int w, int h, int x0, int y0, int canvasW, int canvasH, const json::Value& params, Error* error,
                   const Rect* clip, const std::atomic<bool>* cancel, int planes, PixelFormat format) const
{
    if (ff_) {
        const auto ctl = ffControls(params, error);
        if (!ctl) return false;
        if (w <= 0 || h <= 0) return true;
        const Rect area = clip ? clip->intersected({0, 0, w, h}) : Rect{0, 0, w, h};
        if (area.empty()) return true;
        // Le document est en 8 bits : la conversion est exacte
        std::vector<uint8_t> in(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
        for (size_t i = 0; i < in.size(); ++i) in[i] = static_cast<uint8_t>(std::lround(std::clamp(px[i], 0.0f, 1.0f) * 255.0f));
        std::vector<uint8_t> out(static_cast<size_t>(area.w) * static_cast<size_t>(area.h) * 4);
        if (!ff_->run(in.data(), w, h, planes, *ctl, area.x, area.y, area.w, area.h, 1, out.data(), cancel))
            return fail(error, Error::Kind::Failed, "annulé"); // jamais montré
        for (int y = 0; y < area.h; ++y)
            for (int x = 0; x < area.w; ++x)
                for (int c = 0; c < 4; ++c)
                    px[(static_cast<size_t>(area.y + y) * static_cast<size_t>(w) + static_cast<size_t>(area.x + x)) * 4 + static_cast<size_t>(c)] =
                        out[(static_cast<size_t>(y) * static_cast<size_t>(area.w) + static_cast<size_t>(x)) * 4 + static_cast<size_t>(c)] / 255.0f;
        return true;
    }
    const std::optional<json::Value> resolved = manifest_.resolve(params, error);
    if (!resolved) return false;
    if (w <= 0 || h <= 0) return true;
    const int ov = manifest_.overlap;
    const bool alpha = !format.coverage, real = format.sample == SampleType::F32 && alpha;
    const size_t n = alpha ? static_cast<size_t>(format.channels()) : 1;
    const int depth = format.sample == SampleType::U16 ? 16 : format.sample == SampleType::F32 ? 32 : 8;
    const std::pair<int, const char*> mode = modeOf(format.mode);
    // Zone écrite : le contenu du calque (pixels non transparents) agrandi de la marge, ou toute l'image
    int ax0 = 0, ay0 = 0, ax1 = w, ay1 = h;
    if (!manifest_.canvasArea && alpha) {
        ax0 = w, ay0 = h, ax1 = 0, ay1 = 0;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (px[(static_cast<size_t>(y) * w + x) * n + n - 1] > 0) {
                    ax0 = std::min(ax0, x);
                    ay0 = std::min(ay0, y);
                    ax1 = std::max(ax1, x + 1);
                    ay1 = std::max(ay1, y + 1);
                }
        if (ax0 >= ax1) return true; // calque vide : rien à faire
        ax0 = std::max(0, ax0 - ov), ay0 = std::max(0, ay0 - ov), ax1 = std::min(w, ax1 + ov), ay1 = std::min(h, ay1 + ov);
    }
    if (clip) {
        ax0 = std::max(ax0, clip->x), ay0 = std::max(ay0, clip->y), ax1 = std::min(ax1, clip->right()), ay1 = std::min(ay1, clip->bottom());
        if (ax0 >= ax1 || ay0 >= ay1) return true;
    }
    const int side = std::max(16, limits_.bandSize);
    std::vector<BandJob> bands;
    for (int y = ay0; y < ay1; y += side)
        for (int x = ax0; x < ax1; x += side) bands.push_back({x, y, std::min(side, ax1 - x), std::min(side, ay1 - y)});
    {
        // La bande et ses marges doivent tenir dans la moitié de la mémoire d'une instance
        const size_t in = static_cast<size_t>(side + 2 * ov) * (side + 2 * ov) * n * 4;
        if (in > limits_.maxMemoryBytes / 2) return fail(error, Error::Kind::Limit, img::translate("core", "budget de mémoire (une bande ne tient pas dans la mémoire du module)"));
    }

    FloatImage out = px;
    Deadline deadline(limits_.wallTimeMs);
    const auto runBand = [&](const BandJob& b) -> bool {
        Error e;
        if (cancel && *cancel) deadline.abort(makeError(Error::Kind::Failed, "annulé")); // jamais montré
        if (!deadline.check(&e)) return false;
        const int ix = b.x - ov, iy = b.y - ov, iw = b.w + 2 * ov, ih = b.h + 2 * ov;
        const size_t samples = static_cast<size_t>(iw) * ih * n;
        FloatImage data(samples);
        for (int y = 0; y < ih; ++y) {
            const int sy = std::clamp(iy + y, 0, h - 1); // bords répétés
            for (int x = 0; x < iw; ++x) {
                const int sx = std::clamp(ix + x, 0, w - 1);
                std::memcpy(&data[(static_cast<size_t>(y) * iw + x) * n], &px[(static_cast<size_t>(sy) * w + sx) * n], n * sizeof(float));
            }
        }
        json::Value bandParams = *resolved;
        bandParams.set("_image", json::Value::object({{"x", x0 + ix},
                                                      {"y", y0 + iy},
                                                      {"width", iw},
                                                      {"height", ih},
                                                      {"overlap", ov},
                                                      {"canvasWidth", canvasW},
                                                      {"canvasHeight", canvasH},
                                                      {"mode", mode.second},
                                                      {"depth", depth},
                                                      {"alpha", alpha},
                                                      {"channels", static_cast<int>(n)}}));
        const std::string pjson = bandParams.dump();
        const size_t bytes = samples * 4;
        if (bytes > INT32_MAX || bytes + pjson.size() > limits_.maxMemoryBytes) {
            deadline.abort(makeError(Error::Kind::Limit, img::translate("core", "budget de mémoire (bande trop grande)")));
            return false;
        }
        Instance inst;
        const auto failed = [&] {
            deadline.abort(e);
            return false;
        };
        if (!instantiate(*module_, limits_, inst, &e)) return failed();
        wasm_function_inst_t alloc = exported(inst, "pc_alloc", {WASM_I32}, {WASM_I32}, &e);
        wasm_function_inst_t filter =
            exported(inst, "pc_filter", {WASM_I32, WASM_I32, WASM_I32, WASM_I32, WASM_I32, WASM_I32, WASM_I32, WASM_I32}, {WASM_I32}, &e);
        if (!alloc || !filter) return failed();
        wasm_val_t r;
        if (!callWasm(inst, alloc, {i32(static_cast<int32_t>(bytes))}, &r, limits_.fuelBase, &e)) return failed();
        const uint32_t ptr = static_cast<uint32_t>(r.of.i32);
        if (!callWasm(inst, alloc, {i32(static_cast<int32_t>(std::max<size_t>(1, pjson.size())))}, &r, limits_.fuelBase, &e)) return failed();
        const uint32_t pptr = static_cast<uint32_t>(r.of.i32);
        if (ptr == 0 || pptr == 0) {
            e = makeError(Error::Kind::Failed, img::translate("core", "pc_alloc a rendu 0 (mémoire insuffisante)"));
            return failed();
        }
        uint8_t* dst = memoryAt(inst, ptr, bytes);
        uint8_t* pdst = memoryAt(inst, pptr, pjson.size());
        if (!dst || (!pdst && !pjson.empty())) {
            e = makeError(Error::Kind::Abi, img::translate("core", "pc_alloc a rendu un bloc hors de la mémoire"));
            return failed();
        }
        std::memcpy(dst, data.data(), bytes); // flottants petit-boutistes, comme la mémoire WebAssembly
        if (!pjson.empty()) std::memcpy(pdst, pjson.data(), pjson.size());
        const uint64_t fuel = limits_.fuelBase + static_cast<uint64_t>(samples) * limits_.fuelPerSample;
        const std::vector<wasm_val_t> args = {i32(static_cast<int32_t>(ptr)), i32(static_cast<int32_t>(bytes)), i32(iw), i32(ih), i32(static_cast<int32_t>(n)),
                                              i32(depth | (alpha ? 1 << 8 : 0) | (mode.first << 16)), i32(static_cast<int32_t>(pptr)), i32(static_cast<int32_t>(pjson.size()))};
        if (!callWasm(inst, filter, args, &r, fuel, &e)) return failed();
        if (r.of.i32 != 0) {
            e = makeError(Error::Kind::Failed, img::arg(img::translate("core", "pc_filter a rendu le code d'erreur %1"), std::to_string(r.of.i32)));
            return failed();
        }
        const uint8_t* src = memoryAt(inst, ptr, bytes); // la mémoire a pu grandir et changer de place
        if (!src) {
            e = makeError(Error::Kind::Abi, img::translate("core", "les pixels ne sont plus dans la mémoire du module"));
            return failed();
        }
        std::memcpy(data.data(), src, bytes);
        // Sans les marges ; valeurs non finies : l'ancienne ; entre 0 et 1, sauf les couleurs en 32 bits
        for (int y = 0; y < b.h; ++y)
            for (int x = 0; x < b.w; ++x)
                for (size_t c = 0; c < n; ++c) {
                    const size_t di = (static_cast<size_t>(b.y + y) * w + b.x + x) * n + c;
                    float v = data[(static_cast<size_t>(y + ov) * iw + x + ov) * n + c];
                    if (!std::isfinite(v)) v = px[di];
                    out[di] = real && c + 1 < n ? v : std::clamp(v, 0.0f, 1.0f);
                }
        return true;
    };

    // Quelques bandes à la fois : une par cœur, et pas plus d'instances que le budget de mémoire n'en tient
    const size_t fit = std::max<size_t>(1, limits_.maxTotalMemoryBytes / std::max<size_t>(1, memoryBytes_));
    const size_t threads = std::clamp<size_t>(std::min<size_t>(std::max(1u, std::thread::hardware_concurrency()), fit), 1, bands.size());
    std::atomic<size_t> next{0};
    const auto work = [&] {
        ThreadEnv env;
        for (size_t i = next++; i < bands.size(); i = next++)
            if (!runBand(bands[i])) break;
    };
    initRuntime();
    std::vector<std::thread> pool;
    for (size_t t = 1; t < threads; ++t) pool.emplace_back(work);
    work();
    for (std::thread& t : pool) t.join();
    Error e;
    if (!deadline.check(&e)) {
        if (error) *error = e;
        return false;
    }
    px = std::move(out);
    return true;
}

// ---------------------------------------------------------------- Filter Factory

namespace {

std::string lowerExtension(const std::string& path)
{
    std::string ext = std::filesystem::path(std::u8string(path.begin(), path.end())).extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

std::string fileStem(const std::string& path)
{
    const std::u8string u = std::filesystem::path(std::u8string(path.begin(), path.end())).stem().u8string();
    return std::string(u.begin(), u.end());
}

} // namespace

std::shared_ptr<Plugin> Plugin::loadFilterFactory(const std::vector<uint8_t>& bytes, const std::string& fileName, Error* error)
{
    const std::string ext = lowerExtension(fileName);
    std::string why;
    const std::optional<ff::Parm> parm = ext == ".8bf" ? ff::readPlugin(bytes, &why) : ff::readSettings(bytes, ext == ".pff", &why);
    if (!parm) {
        fail(error, Error::Kind::Module, why);
        return nullptr;
    }
    auto program = ff::Program::compile(parm->formula, &why);
    if (!program) {
        fail(error, Error::Kind::Module, why);
        return nullptr;
    }
    std::shared_ptr<Plugin> p(new Plugin);
    p->ff_ = std::move(program);
    p->ffValues_ = parm->val;
    p->size_ = bytes.size();
    Manifest& m = p->manifest_;
    // Identifiant : « ff. » et le nom du fichier (caractères permis seulement)
    std::string stem = fileStem(fileName);
    m.id = "ff.";
    for (char c : stem) m.id += std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-' ? c : '_';
    if (m.id.size() > 64) m.id.resize(64);
    const std::string title = trimName(parm->title);
    m.name = !parm->settings && printableName(title) ? title : printableName(trimName(stem)) ? trimName(stem) : m.id;
    m.author = parm->author;
    m.description = parm->copyright;
    if (!parm->author.empty() && parm->copyright.find(parm->author) == std::string::npos)
        m.description += (m.description.empty() ? "" : "\n") + parm->author;
    m.canvasArea = true; // X × Y : la sélection, ou toute la zone de travail
    const std::string category = trimName(parm->category);
    p->category_ = printableName(category) ? category : std::string("Filter Factory");
    // Les curseurs de la boîte, dans l'ordre : une table (map) montre ses deux curseurs sous son nom
    std::array<bool, 4> maps = parm->mapUsed;
    std::array<bool, 8> ctls = parm->ctlUsed;
    std::array<std::string, 4> mapLabels = parm->mapLabel;
    std::array<std::string, 8> ctlLabels = parm->ctlLabel;
    if (parm->settings) { // fichier de réglages : les curseurs que les formules lisent, libellés par défaut
        maps = p->ff_->mapUsed();
        ctls = p->ff_->ctlUsed();
        for (int i = 0; i < 4; ++i) mapLabels[i] = img::arg(img::translate("core", "Table %1"), std::to_string(i));
        for (int i = 0; i < 8; ++i) ctlLabels[i] = img::arg(img::translate("core", "Contrôle %1"), std::to_string(i));
    }
    if (parm->popDialog || parm->settings)
        for (int i = 0; i < 8; ++i) {
            const bool inMap = maps[static_cast<size_t>(i / 2)];
            if (!inMap && !ctls[static_cast<size_t>(i)]) continue;
            ParamSpec s;
            s.name = "ctl" + std::to_string(i);
            s.type = ParamSpec::Type::Int;
            s.min = 0, s.max = 255, s.def = parm->val[static_cast<size_t>(i)];
            s.label = inMap ? (i % 2 == 0 ? mapLabels[static_cast<size_t>(i / 2)] : std::string()) : ctlLabels[static_cast<size_t>(i)];
            m.params.push_back(std::move(s));
        }
    return p;
}

std::optional<std::array<int, 8>> Plugin::ffControls(const json::Value& params, Error* error) const
{
    const std::optional<json::Value> resolved = manifest_.resolve(params, error);
    if (!resolved) return std::nullopt;
    std::array<int, 8> ctl = ffValues_;
    for (const ParamSpec& p : manifest_.params)
        if (const json::Value* v = resolved->find(p.name)) ctl[static_cast<size_t>(std::stoi(p.name.substr(3)))] = static_cast<int>(v->toNumber());
    return ctl;
}

bool Plugin::applySampled(const uint8_t* in, int w, int h, int planes, const json::Value& params, int ox, int oy, int ow, int oh, int step,
                          uint8_t* out, Error* error, const std::atomic<bool>* cancel) const
{
    if (!ff_) return fail(error, Error::Kind::Failed, "pas un filtre Filter Factory");
    const auto ctl = ffControls(params, error);
    if (!ctl) return false;
    if (!ff_->run(in, w, h, planes, *ctl, ox, oy, ow, oh, step, out, cancel)) return fail(error, Error::Kind::Failed, "annulé");
    return true;
}

// ---------------------------------------------------------------- registre

namespace registry {

namespace {
std::mutex& lock()
{
    static std::mutex m;
    return m;
}
std::map<std::string, std::shared_ptr<Plugin>>& plugins()
{
    static std::map<std::string, std::shared_ptr<Plugin>> m;
    return m;
}
std::atomic<uint64_t> rev{0};
} // namespace

std::shared_ptr<Plugin> install(std::shared_ptr<Plugin> plugin)
{
    if (!plugin) return plugin;
    std::lock_guard g(lock());
    plugins()[plugin->id()] = plugin;
    ++rev;
    return plugin;
}

std::shared_ptr<Plugin> get(const std::string& id)
{
    std::lock_guard g(lock());
    const auto it = plugins().find(id);
    return it == plugins().end() ? nullptr : it->second;
}

std::vector<std::shared_ptr<Plugin>> list()
{
    std::lock_guard g(lock());
    std::vector<std::shared_ptr<Plugin>> v;
    for (const auto& [id, p] : plugins()) v.push_back(p);
    return v;
}

bool remove(const std::string& id)
{
    std::lock_guard g(lock());
    const bool gone = plugins().erase(id) > 0;
    if (gone) ++rev;
    return gone;
}

void clear()
{
    std::lock_guard g(lock());
    if (!plugins().empty()) ++rev;
    plugins().clear();
}

uint64_t revision()
{
    return rev.load();
}

std::filesystem::path toPath(const std::string& utf8)
{
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

std::string fromPath(const std::filesystem::path& p)
{
    const std::u8string u = p.u8string();
    return std::string(u.begin(), u.end());
}

std::shared_ptr<Plugin> loadFile(const std::string& path, const Limits& limits, Error* error)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path p = toPath(path);
    if (!fs::is_regular_file(p, ec)) {
        fail(error, Error::Kind::Io, img::arg(img::translate("core", "%1 n'est pas un fichier"), path));
        return nullptr;
    }
    const auto size = fs::file_size(p, ec);
    if (ec) {
        fail(error, Error::Kind::Io, path + " : " + ec.message());
        return nullptr;
    }
    if (size > limits.maxModuleBytes) {
        fail(error, Error::Kind::Module,
             img::arg(img::arg(img::arg(img::translate("core", "%1 fait %2 octets (limite %3)"), path), std::to_string(size)), std::to_string(limits.maxModuleBytes)));
        return nullptr;
    }
    std::ifstream f(p, std::ios::binary);
    if (!f) {
        fail(error, Error::Kind::Io, img::arg(img::translate("core", "%1 ne peut pas être lu"), path));
        return nullptr;
    }
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    f.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (f.gcount() != static_cast<std::streamsize>(bytes.size())) {
        fail(error, Error::Kind::Io, img::arg(img::translate("core", "%1 ne peut pas être lu"), path));
        return nullptr;
    }
    auto plugin = filterFactoryFile(path) ? Plugin::loadFilterFactory(bytes, path, error) : Plugin::load(bytes, limits, error);
    if (plugin) plugin->setSource(path);
    return plugin;
}

bool filterFactoryFile(const std::string& path)
{
    const std::string ext = lowerExtension(path);
    return ext == ".8bf" || ext == ".afs" || ext == ".pff" || ext == ".txt";
}

FolderReport loadFolder(const std::string& dir)
{
    namespace fs = std::filesystem;
    FolderReport report;
    std::error_code ec;
    std::vector<fs::path> files;
    for (fs::directory_iterator it(toPath(dir), ec), end; !ec && it != end; it.increment(ec)) {
        std::string ext = it->path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (ext == ".wasm" || ext == ".8bf" || ext == ".afs" || ext == ".pff") {
            files.push_back(it->path());
        } else if (ext == ".txt") { // seulement un fichier de réglages de Filter Factory
            char head[10] = {};
            std::ifstream(it->path(), std::ios::binary).read(head, sizeof head);
            if (ff::looksLikeSettings(std::vector<uint8_t>(head, head + sizeof head))) files.push_back(it->path());
        }
    }
    std::sort(files.begin(), files.end());
    if (files.size() > 1000) files.resize(1000);
    for (const fs::path& f : files) {
        Error e;
        if (auto p = loadFile(fromPath(f), Limits{}, &e)) report.loaded.push_back(install(p)->id());
        else report.failed.emplace_back(fromPath(f), e.text());
    }
    return report;
}

} // namespace registry

} // namespace img::plugin

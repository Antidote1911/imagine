// Fichiers de nuancier : portage de craft-libs, crates/color-ui/src/palette.rs (lecture, écriture, nuancier par
// défaut), palette/reader.rs (lecteur d'octets, noms, limites), palette/aco.rs (.aco et .act), palette/ase.rs (.ase)
// et palette/text.rs (.gpl et .css).
#include "swatchfile.h"

#include "color.h"
#include "translate.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>

namespace img {

namespace {

// ---------------------------------------------------------------- limites

constexpr size_t kMaxNameUnits = 1024; // nom le plus long d'un fichier binaire, en unités UTF-16
constexpr size_t kMaxNameChars = 255;  // nom de nuance ou de groupe le plus long gardé d'un fichier, en caractères
constexpr std::string_view kGplHeader = "GIMP Palette";
constexpr std::string_view kGplGroup = "# Group:";
constexpr uint8_t kAseSignature[4] = {'A', 'S', 'E', 'F'};
constexpr uint16_t kAseGroupStart = 0xC001, kAseGroupEnd = 0xC002, kAseColor = 0x0001;
constexpr size_t kAseMaxSwatches = 100000, kAseMaxGroups = 10000;
constexpr size_t kAcoMaxSwatches = 65535;
constexpr size_t kActColors = 256, kActPaletteLen = kActColors * 3, kActTrailerLen = 4;

float unit(float v) { return std::isfinite(v) ? std::clamp(v, 0.f, 1.f) : 0.f; }
float finite(float v) { return std::isfinite(v) ? v : 0.f; }
float remEuclid(float a, float b)
{
    const float r = std::fmod(a, b);
    return r < 0 ? r + std::abs(b) : r;
}

// ---------------------------------------------------------------- texte : UTF-8, UTF-16, espaces

// Décodage UTF-8 qui remplace chaque suite invalide par U+FFFD (String::from_utf8_lossy)
std::u32string decodeUtf8(std::string_view s)
{
    std::u32string out;
    size_t i = 0;
    while (i < s.size()) {
        const auto b0 = static_cast<uint8_t>(s[i]);
        if (b0 < 0x80) {
            out.push_back(b0);
            ++i;
            continue;
        }
        int len = 0;
        char32_t cp = 0, min = 0;
        if (b0 >= 0xC2 && b0 <= 0xDF) len = 2, cp = b0 & 0x1F, min = 0x80;
        else if (b0 >= 0xE0 && b0 <= 0xEF) len = 3, cp = b0 & 0x0F, min = 0x800;
        else if (b0 >= 0xF0 && b0 <= 0xF4) len = 4, cp = b0 & 0x07, min = 0x10000;
        int got = 1;
        if (len)
            while (got < len && i + got < s.size() && (static_cast<uint8_t>(s[i + got]) & 0xC0) == 0x80) {
                cp = (cp << 6) | (static_cast<uint8_t>(s[i + got]) & 0x3F);
                ++got;
            }
        if (len && got == len && cp >= min && cp <= 0x10FFFF && (cp < 0xD800 || cp > 0xDFFF)) out.push_back(cp);
        else out.push_back(0xFFFD);
        i += std::max(got, 1);
    }
    return out;
}

std::string encodeUtf8(std::u32string_view s)
{
    std::string out;
    for (char32_t c : s) {
        if (c < 0x80) out += static_cast<char>(c);
        else if (c < 0x800) {
            out += static_cast<char>(0xC0 | (c >> 6));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            out += static_cast<char>(0xE0 | (c >> 12));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (c >> 18));
            out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    return out;
}

// Unités UTF-16 vers UTF-8, une demi-paire isolée devenant U+FFFD (String::from_utf16_lossy)
std::string fromUtf16(const std::vector<uint16_t>& units)
{
    std::u32string out;
    for (size_t i = 0; i < units.size(); ++i) {
        const uint16_t u = units[i];
        if (u >= 0xD800 && u <= 0xDBFF && i + 1 < units.size() && units[i + 1] >= 0xDC00 && units[i + 1] <= 0xDFFF) {
            out.push_back(0x10000 + ((char32_t(u) - 0xD800) << 10) + (units[i + 1] - 0xDC00));
            ++i;
        } else if (u >= 0xD800 && u <= 0xDFFF) out.push_back(0xFFFD);
        else out.push_back(u);
    }
    return encodeUtf8(out);
}

size_t utf16Len(char32_t c) { return c >= 0x10000 ? 2 : 1; }

size_t utf16Count(std::string_view name)
{
    size_t n = 0;
    for (char32_t c : decodeUtf8(name)) n += utf16Len(c);
    return n;
}

// Les caractères entiers de name qui tiennent dans max unités UTF-16
std::vector<uint16_t> utf16Units(std::string_view name, size_t max)
{
    std::vector<uint16_t> units;
    for (char32_t c : decodeUtf8(name)) {
        if (units.size() + utf16Len(c) > max) break;
        if (c >= 0x10000) {
            units.push_back(static_cast<uint16_t>(0xD800 + ((c - 0x10000) >> 10)));
            units.push_back(static_cast<uint16_t>(0xDC00 + ((c - 0x10000) & 0x3FF)));
        } else units.push_back(static_cast<uint16_t>(c));
    }
    return units;
}

// Espace au sens d'Unicode (White_Space), comme char::is_whitespace
bool isWhite(char32_t c)
{
    return (c >= 0x09 && c <= 0x0D) || c == 0x20 || c == 0x85 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) || c == 0x2028 ||
           c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}

std::u32string trim(std::u32string_view s)
{
    size_t a = 0, b = s.size();
    while (a < b && isWhite(s[a])) ++a;
    while (b > a && isWhite(s[b - 1])) --b;
    return std::u32string(s.substr(a, b - a));
}

std::vector<std::u32string> splitWhitespace(std::u32string_view s)
{
    std::vector<std::u32string> words;
    std::u32string word;
    for (char32_t c : s) {
        if (isWhite(c)) {
            if (!word.empty()) words.push_back(std::move(word));
            word.clear();
        } else word.push_back(c);
    }
    if (!word.empty()) words.push_back(std::move(word));
    return words;
}

// Une ligne de texte : retours et tabulations remplacés par une espace, espaces du bord ôtées
std::u32string oneLine32(std::string_view s)
{
    std::u32string t = decodeUtf8(s);
    for (char32_t& c : t)
        if (c == U'\n' || c == U'\r' || c == U'\t') c = U' ';
    return trim(t);
}
std::string oneLine(std::string_view s) { return encodeUtf8(oneLine32(s)); }

// Une ligne, coupée à la longueur qu'un nom peut avoir
std::string clipName(std::string_view name)
{
    std::u32string t = oneLine32(name);
    if (t.size() > kMaxNameChars) t.resize(kMaxNameChars);
    return encodeUtf8(t);
}

std::string swatchNumber(size_t index) { return arg(translate("core", "Nuancier %1"), std::to_string(index + 1)); }

std::string entryName(size_t index, std::string_view name)
{
    std::string n = clipName(name);
    return n.empty() ? swatchNumber(index) : n;
}

// Nom du groupe des couleurs hors groupe : le nom du fichier sans extension
std::string stemOf(std::string_view fileName)
{
    const std::string stem = clipName(std::filesystem::path(std::string(fileName)).stem().string());
    return stem.empty() ? translate("core", "Nuances importées") : stem;
}

size_t namesCut(const std::vector<SwatchGroup>& groups, bool includeGroups)
{
    size_t n = 0;
    for (const auto& g : groups) {
        for (const auto& e : g.entries)
            if (e.colorOf() && utf16Count(e.name) > kMaxNameUnits) ++n;
        if (includeGroups && utf16Count(g.name) > kMaxNameUnits) ++n;
    }
    return n;
}

void pushNote(SwatchReport& report, size_t count, SwatchNote::Kind kind)
{
    if (count > 0) report.notes.push_back({kind, count});
}

std::string cutShort(size_t pos) { return arg(translate("core", "le fichier s'arrête avant l'octet %1"), std::to_string(pos)); }

// ---------------------------------------------------------------- lecteur d'octets

// Curseur gros-boutiste qui vérifie les bornes ; une lecture hors du fichier pose error et rend 0
struct Reader {
    const uint8_t* data;
    size_t size, pos = 0;
    std::optional<std::string> error;

    Reader(const uint8_t* d, size_t n) : data(d), size(n) {}
    size_t remaining() const { return size - pos; }
    bool fail(std::string message)
    {
        if (!error) error = std::move(message);
        return false;
    }
    // n octets (nullptr si le fichier s'arrête avant)
    const uint8_t* bytes(size_t n)
    {
        if (error) return nullptr;
        if (n > remaining()) {
            fail(cutShort(pos));
            return nullptr;
        }
        const uint8_t* p = data + pos;
        pos += n;
        return p;
    }
    uint16_t u16()
    {
        const uint8_t* p = bytes(2);
        return p ? static_cast<uint16_t>(p[0] << 8 | p[1]) : 0;
    }
    uint32_t u32()
    {
        const uint8_t* p = bytes(4);
        return p ? uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3] : 0;
    }
    float f32()
    {
        const uint32_t bits = u32();
        float f;
        std::memcpy(&f, &bits, 4);
        return finite(f);
    }
    // Échoue quand count éléments d'au moins minSize octets ne tiennent pas dans ce qui reste
    bool checkCount(uint64_t count, uint64_t minSize)
    {
        if (error) return false;
        const uint64_t need = minSize && count > UINT64_MAX / minSize ? UINT64_MAX : count * minSize;
        if (need > remaining()) return fail(cutShort(pos));
        return true;
    }
    // Nom de n unités UTF-16, nul final compris ; les unités au-delà de la limite sont abandonnées
    std::string units(size_t n)
    {
        if (!checkCount(n, 2)) return {};
        std::vector<uint16_t> u;
        u.reserve(std::min(n, kMaxNameUnits));
        for (size_t i = 0; i < n; ++i) {
            const uint16_t x = u16();
            if (u.size() < kMaxNameUnits) u.push_back(x);
        }
        while (!u.empty() && u.back() == 0) u.pop_back();
        return fromUtf16(u);
    }
};

void putU16(std::vector<uint8_t>& out, uint16_t v)
{
    out.push_back(static_cast<uint8_t>(v >> 8));
    out.push_back(static_cast<uint8_t>(v));
}
void putU32(std::vector<uint8_t>& out, uint32_t v)
{
    putU16(out, static_cast<uint16_t>(v >> 16));
    putU16(out, static_cast<uint16_t>(v));
}

// ---------------------------------------------------------------- TSL

// Srgba::from_hsb de craft-theme, chaque couche ramenée à 0…1
std::array<float, 3> hsbToRgb(std::array<float, 3> hsb)
{
    const float h = finite(hsb[0]), s = unit(hsb[1]), v = unit(hsb[2]);
    const float sextant = remEuclid(h / 60.f, 6.f);
    const float chroma = v * s;
    const float x = chroma * (1.f - std::abs(remEuclid(sextant, 2.f) - 1.f));
    float r, g, b;
    switch (static_cast<unsigned>(sextant)) {
    case 0: r = chroma, g = x, b = 0; break;
    case 1: r = x, g = chroma, b = 0; break;
    case 2: r = 0, g = chroma, b = x; break;
    case 3: r = 0, g = x, b = chroma; break;
    case 4: r = x, g = 0, b = chroma; break;
    default: r = chroma, g = 0, b = x; break;
    }
    const float m = v - chroma;
    return {unit(r + m), unit(g + m), unit(b + m)};
}

std::array<uint8_t, 3> rgb8(const std::array<float, 3>& c)
{
    return {static_cast<uint8_t>(std::round(unit(c[0]) * 255.f)), static_cast<uint8_t>(std::round(unit(c[1]) * 255.f)),
            static_cast<uint8_t>(std::round(unit(c[2]) * 255.f))};
}

// ---------------------------------------------------------------- .acb

// Les titres et affixes peuvent être des ressources Adobe « $$$/…=texte ».
// Les espaces de liaison du préfixe et du suffixe font partie du nom.
std::string bookText(Reader& reader)
{
    std::string text = reader.units(reader.u32());
    if (text.starts_with("$$$/")) {
        const auto sep = text.find('=');
        if (sep != std::string::npos) text.erase(0, sep + 1);
    }
    for (size_t i = 0; (i = text.find('^', i)) != std::string::npos && i + 1 < text.size(); ++i) {
        if (text[i + 1] == 'R') text.replace(i, 2, "®");
        else if (text[i + 1] == 'C') text.replace(i, 2, "©");
    }
    return text;
}

// Adobe Photoshop File Formats, « Color Books ». Les emplacements vides
// complètent une page du livre imprimé et ne représentent pas des encres.
std::optional<std::string> readAcb(const std::vector<uint8_t>& bytes, SwatchGroup& group)
{
    Reader r(bytes.data(), bytes.size());
    const uint8_t* sig = r.bytes(4);
    if (!sig) return r.error;
    if (std::memcmp(sig, "8BCB", 4) != 0) return translate("core", "la signature 8BCB manque");
    const auto version = r.u16();
    r.u16(); // identifiant du livre
    if (r.error) return r.error;
    if (version != 1) return arg(translate("core", "version %1 non prise en charge"), std::to_string(version));
    const auto title = clipName(bookText(r));
    if (!title.empty()) group.name = title;
    const auto prefix = bookText(r);
    const auto suffix = bookText(r);
    r.units(r.u32()); // description
    const auto count = r.u16(), perPage = r.u16(), key = r.u16(), space = r.u16();
    if (r.error) return r.error;
    if (count > 8000 || perPage > 9 || key > perPage)
        return translate("core", "pagination du livre de couleurs invalide");
    if (space != 0 && space != 2 && space != 7)
        return arg(translate("core", "modèle de couleur %1 non pris en charge"), std::to_string(space));
    const size_t channels = space == 2 ? 4 : 3;
    if (!r.checkCount(count, 4 + 6 + channels)) return r.error;
    group.entries.reserve(count);
    for (unsigned i = 0; i < count; ++i) {
        std::string name = bookText(r);
        const auto* code = r.bytes(6);
        const auto* c = r.bytes(channels);
        if (!c) return r.error;
        if (oneLine(name).empty()) {
            name.assign(reinterpret_cast<const char*>(code), 6);
            const auto end = name.find(char(0));
            if (end != std::string::npos) name.resize(end);
            if (oneLine(name).empty()) continue;
        }
        SwatchColor color;
        if (space == 0) {
            color = SwatchColor::rgb(c[0] / 255.f, c[1] / 255.f, c[2] / 255.f);
        } else if (space == 2) {
            color = SwatchColor::cmyk((255 - c[0]) / 255.f, (255 - c[1]) / 255.f, (255 - c[2]) / 255.f, (255 - c[3]) / 255.f);
        } else {
            color = SwatchColor::lab(c[0] * (100.f / 255.f), c[1] - 128.f, c[2] - 128.f);
        }
        group.entries.push_back(SwatchEntry::make(clipName(prefix + name + suffix), color));
    }
    // Les livres antérieurs au marqueur « spfl » décrivent par défaut des tons directs.
    bool process = false;
    if (r.remaining()) {
        const auto* flags = r.bytes(8);
        if (!flags) return r.error;
        process = std::memcmp(flags, "spflproc", 8) == 0;
        if (!process && std::memcmp(flags, "spflspot", 8) != 0)
            return translate("core", "type de livre de couleurs inconnu");
    }
    if (group.entries.empty()) return translate("core", "le livre ne contient aucune couleur");
    if (!process)
        for (auto& e : group.entries) e.kind = SwatchKind::Spot;
    return std::nullopt;
}

// ---------------------------------------------------------------- .aco

// Couleur telle qu'enregistrée, sur 16 bits (CMJN en quantités d'encre)
struct AcoColor {
    uint16_t space = 0;
    std::array<uint16_t, 4> v{}; // Lab : a et b sont des entiers signés
};

constexpr uint16_t kAcoRgb = 0, kAcoHsb = 1, kAcoCmyk = 2, kAcoLab = 7, kAcoGray = 8;

// Les encres CMJN sont enregistrées inversées (65535 : pas d'encre)
AcoColor acoFromRecord(uint16_t space, std::array<uint16_t, 4> v)
{
    if (space == kAcoCmyk)
        for (auto& x : v) x = static_cast<uint16_t>(65535 - x);
    else if (space == kAcoRgb || space == kAcoHsb) v[3] = 0;
    else if (space == kAcoLab) v[3] = 0;
    else if (space == kAcoGray) v = {v[0], 0, 0, 0};
    return {space, v};
}

std::pair<uint16_t, std::array<uint16_t, 4>> acoToRecord(AcoColor c)
{
    if (c.space == kAcoCmyk)
        for (auto& x : c.v) x = static_cast<uint16_t>(65535 - x);
    return {c.space, c.v};
}

bool knownAcoSpace(uint16_t s) { return s == kAcoRgb || s == kAcoHsb || s == kAcoCmyk || s == kAcoLab || s == kAcoGray; }

uint16_t q16(float v) { return static_cast<uint16_t>(std::round(unit(v) * 65535.f)); }

SwatchColor fromAco(const AcoColor& c)
{
    const auto f = [](uint16_t v) { return float(v) / 65535.f; };
    switch (c.space) {
    case kAcoRgb: return SwatchColor::rgb(f(c.v[0]), f(c.v[1]), f(c.v[2]));
    case kAcoHsb: return SwatchColor::hsb(f(c.v[0]) * 360.f, f(c.v[1]), f(c.v[2]));
    case kAcoCmyk: return SwatchColor::cmyk(f(c.v[0]), f(c.v[1]), f(c.v[2]), f(c.v[3]));
    case kAcoLab:
        return SwatchColor::lab(float(std::min<uint16_t>(c.v[0], 10000)) / 100.f, float(static_cast<int16_t>(c.v[1])) / 100.f,
                                float(static_cast<int16_t>(c.v[2])) / 100.f);
    case kAcoGray: return SwatchColor::gray(1.f - float(std::min<uint16_t>(c.v[0], 10000)) / 10000.f);
    default: return SwatchColor::book(c.space, c.v);
    }
}

AcoColor toAco(const SwatchColor& c)
{
    const auto& v = c.v;
    switch (c.model) {
    case SwatchColor::Model::Rgb: return {kAcoRgb, {q16(v[0]), q16(v[1]), q16(v[2]), 0}};
    case SwatchColor::Model::Hsb: {
        const float h = remEuclid(finite(v[0]), 360.f);
        return {kAcoHsb, {static_cast<uint16_t>(std::min(std::round(h / 360.f * 65535.f), 65535.f)), q16(v[1]), q16(v[2]), 0}};
    }
    case SwatchColor::Model::Cmyk: return {kAcoCmyk, {q16(v[0]), q16(v[1]), q16(v[2]), q16(v[3])}};
    case SwatchColor::Model::Lab: {
        const auto ab = [](float x) { return static_cast<uint16_t>(static_cast<int16_t>(std::clamp(std::round(finite(x) * 100.f), -12800.f, 12700.f))); };
        return {kAcoLab, {static_cast<uint16_t>(std::clamp(std::round(finite(v[0]) * 100.f), 0.f, 10000.f)), ab(v[1]), ab(v[2]), 0}};
    }
    case SwatchColor::Model::Gray: return {kAcoGray, {static_cast<uint16_t>(std::round((1.f - unit(v[0])) * 10000.f)), 0, 0, 0}};
    case SwatchColor::Model::Book: break;
    }
    return {c.bookSpace, c.bookValues};
}

bool acoSection(Reader& r, bool named, std::vector<std::pair<std::string, AcoColor>>& out)
{
    const size_t count = r.u16();
    if (!r.checkCount(count, named ? 14 : 10)) return false;
    out.clear();
    out.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        const uint16_t space = r.u16();
        const std::array<uint16_t, 4> v = {r.u16(), r.u16(), r.u16(), r.u16()};
        std::string name;
        if (named) name = r.units(r.u32());
        if (r.error) return false;
        out.push_back({std::move(name), acoFromRecord(space, v)});
    }
    return true;
}

struct AcoParse {
    std::vector<std::pair<std::string, AcoColor>> swatches;
    size_t length = 0; // octets que couvrent les sections
    std::optional<std::string> error;
};

// Nuances d'un .aco (avec les noms de la version 2 quand le fichier les a) et longueur de ses sections
AcoParse parseAco(const std::vector<uint8_t>& data)
{
    AcoParse p;
    Reader r(data.data(), data.size());
    const uint16_t version = r.u16();
    if (!r.error) {
        if (version == 1) {
            if (acoSection(r, false, p.swatches)) {
                // Les fichiers de Photoshop 6 et suivants enchaînent une section version 2 ; d'autres octets en fin
                // sont du remplissage.
                if (r.remaining() >= 4 && data[r.pos] == 0 && data[r.pos + 1] == 2) {
                    r.u16();
                    acoSection(r, true, p.swatches);
                }
            }
        } else if (version == 2) acoSection(r, true, p.swatches);
        else r.fail(arg(translate("core", "version %1 non prise en charge"), std::to_string(version)));
    }
    p.error = r.error;
    p.length = r.pos;
    return p;
}

std::vector<uint8_t> writeAco(const std::vector<std::pair<std::string, AcoColor>>& entries)
{
    const auto count = static_cast<uint16_t>(entries.size());
    std::vector<uint8_t> out;
    out.reserve(8 + entries.size() * 40);
    for (uint16_t version : {uint16_t(1), uint16_t(2)}) {
        putU16(out, version);
        putU16(out, count);
        for (const auto& [name, color] : entries) {
            const auto [space, v] = acoToRecord(color);
            putU16(out, space);
            for (uint16_t x : v) putU16(out, x);
            if (version == 2) {
                const auto units = utf16Units(name, kMaxNameUnits);
                putU32(out, static_cast<uint32_t>(units.size() + 1)); // la longueur compte le nul final
                for (uint16_t u : units) putU16(out, u);
                putU16(out, 0);
            }
        }
    }
    return out;
}

// ---------------------------------------------------------------- .act

// Couleurs qu'utilise un .act et, quand sa fin en nomme une, l'indice de la couleur transparente (0xFFFF, ou un indice
// au moins égal au nombre de couleurs : aucune) ; faux si la longueur n'est pas celle d'un .act
bool actUsed(const std::vector<uint8_t>& data, std::vector<std::array<uint8_t, 3>>& colors, std::optional<size_t>& transparent)
{
    if (data.size() != kActPaletteLen && data.size() != kActPaletteLen + kActTrailerLen) return false;
    colors.clear();
    for (size_t i = 0; i < kActColors; ++i) colors.push_back({data[i * 3], data[i * 3 + 1], data[i * 3 + 2]});
    transparent.reset();
    if (data.size() > kActPaletteLen) {
        const auto word = [&](size_t at) { return size_t(data[at]) << 8 | data[at + 1]; };
        colors.resize(std::min(word(kActPaletteLen), kActColors));
        const size_t index = word(kActPaletteLen + 2);
        if (index < colors.size()) transparent = index;
    }
    return true;
}

// ---------------------------------------------------------------- .ase

enum class AseModel : uint8_t { Rgb, Cmyk, Lab, Gray, Other }; // Other : un modèle qu'on ne lit pas

struct AseSwatch {
    std::string name;
    AseModel model = AseModel::Other;
    std::array<float, 4> v{};
    SwatchKind kind = SwatchKind::Process;
};

struct AseItem {
    bool group = false;
    AseSwatch swatch;                // hors groupe
    std::string name;                // groupe
    std::vector<AseSwatch> swatches; // groupe
};

std::optional<SwatchColor> fromAse(const AseSwatch& s)
{
    const auto& v = s.v;
    switch (s.model) {
    case AseModel::Rgb: return SwatchColor::rgb(v[0], v[1], v[2]);
    case AseModel::Cmyk: return SwatchColor::cmyk(v[0], v[1], v[2], v[3]);
    // L est enregistré en fraction (L*/100) ; quelques logiciels écrivent L* lui-même, reconnaissable au-dessus de 1
    case AseModel::Lab: return SwatchColor::lab(v[0] > 1.f ? v[0] : v[0] * 100.f, v[1], v[2]);
    case AseModel::Gray: return SwatchColor::gray(1.f - v[0]);
    case AseModel::Other: break;
    }
    return std::nullopt;
}

std::optional<AseSwatch> toAse(const SwatchColor& c)
{
    const auto& v = c.v;
    switch (c.model) {
    case SwatchColor::Model::Rgb: return AseSwatch{{}, AseModel::Rgb, {v[0], v[1], v[2], 0}};
    case SwatchColor::Model::Hsb: {
        const auto rgb = hsbToRgb({v[0], v[1], v[2]});
        return AseSwatch{{}, AseModel::Rgb, {rgb[0], rgb[1], rgb[2], 0}};
    }
    case SwatchColor::Model::Cmyk: return AseSwatch{{}, AseModel::Cmyk, v};
    case SwatchColor::Model::Lab: return AseSwatch{{}, AseModel::Lab, {v[0] / 100.f, v[1], v[2], 0}};
    case SwatchColor::Model::Gray: return AseSwatch{{}, AseModel::Gray, {1.f - v[0], 0, 0, 0}};
    case SwatchColor::Model::Book: break;
    }
    return std::nullopt;
}

std::string aseName(Reader& r)
{
    if (r.remaining() == 0) return {};
    return r.units(r.u16());
}

AseSwatch aseColor(Reader& body)
{
    AseSwatch s;
    s.name = aseName(body);
    const uint8_t* m = body.bytes(4);
    if (!m) return s;
    const std::string_view model(reinterpret_cast<const char*>(m), 4);
    if (model == "RGB ") s.model = AseModel::Rgb, s.v = {body.f32(), body.f32(), body.f32(), 0};
    else if (model == "CMYK") s.model = AseModel::Cmyk, s.v = {body.f32(), body.f32(), body.f32(), body.f32()};
    else if (model == "LAB ") s.model = AseModel::Lab, s.v = {body.f32(), body.f32(), body.f32(), 0};
    else if (model == "Gray") s.model = AseModel::Gray, s.v = {body.f32(), 0, 0, 0};
    else body.bytes(body.remaining() >= 2 ? body.remaining() - 2 : 0); // tout sauf le genre final appartient au modèle
    // Certains logiciels omettent le genre : quadrichromie par défaut
    if (body.remaining() >= 2) {
        const uint16_t k = body.u16();
        s.kind = k == 0 ? SwatchKind::Global : k == 1 ? SwatchKind::Spot : SwatchKind::Process;
    }
    return s;
}

std::optional<std::string> parseAse(const std::vector<uint8_t>& data, std::vector<AseItem>& items)
{
    Reader r(data.data(), data.size());
    const uint8_t* sig = r.bytes(4);
    if (!sig) return r.error;
    if (!std::equal(sig, sig + 4, kAseSignature)) return translate("core", "la signature ASEF manque");
    const uint16_t major = r.u16();
    r.u16(); // version mineure
    if (r.error) return r.error;
    if (major != 1) return arg(translate("core", "version %1 non prise en charge"), std::to_string(major));
    const uint64_t count = r.u32();
    // Chaque bloc a au moins un type et une longueur
    if (!r.checkCount(count, 6)) return r.error;
    std::optional<AseItem> open;
    size_t total = 0, groups = 0;
    for (uint64_t i = 0; i < count; ++i) {
        const uint16_t kind = r.u16();
        const uint32_t len = r.u32();
        const uint8_t* p = r.bytes(len);
        if (!p) return r.error;
        Reader body(p, len);
        if (kind == kAseGroupStart) {
            if (++groups > kAseMaxGroups) return translate("core", "trop de groupes");
            if (open) items.push_back(std::move(*open));
            open = AseItem{true, {}, aseName(body), {}};
        } else if (kind == kAseGroupEnd) {
            if (open) items.push_back(std::move(*open));
            open.reset();
        } else if (kind == kAseColor) {
            if (++total > kAseMaxSwatches) return translate("core", "trop de nuances");
            AseSwatch s = aseColor(body);
            if (open) open->swatches.push_back(std::move(s));
            else items.push_back(AseItem{false, std::move(s), {}, {}});
        }
        if (body.error) return body.error;
    }
    if (open) items.push_back(std::move(*open));
    return std::nullopt;
}

void putAseName(std::vector<uint8_t>& out, std::string_view name)
{
    const auto units = utf16Units(name, kMaxNameUnits);
    putU16(out, static_cast<uint16_t>(units.size() + 1));
    for (uint16_t u : units) putU16(out, u);
    putU16(out, 0);
}

void putAseBlock(std::vector<uint8_t>& out, uint16_t kind, const std::vector<uint8_t>& body)
{
    putU16(out, kind);
    putU32(out, static_cast<uint32_t>(body.size()));
    out.insert(out.end(), body.begin(), body.end());
}

void putAseColor(std::vector<uint8_t>& out, std::string_view name, const AseSwatch& color, SwatchKind kind)
{
    std::vector<uint8_t> b;
    b.reserve(64);
    putAseName(b, name);
    const auto floats = [&](int n) {
        for (int i = 0; i < n; ++i) {
            uint32_t bits;
            std::memcpy(&bits, &color.v[i], 4);
            putU32(b, bits);
        }
    };
    const auto tag = [&](const char* t) { b.insert(b.end(), t, t + 4); };
    switch (color.model) {
    case AseModel::Rgb: tag("RGB "), floats(3); break;
    case AseModel::Cmyk: tag("CMYK"), floats(4); break;
    case AseModel::Lab: tag("LAB "), floats(3); break;
    case AseModel::Gray: tag("Gray"), floats(1); break;
    case AseModel::Other: break;
    }
    const uint16_t code = kind == SwatchKind::Spot ? 1 : kind == SwatchKind::Process ? 2 : 0; // Repérage : globale
    putU16(b, code);
    putAseBlock(out, kAseColor, b);
}

// ---------------------------------------------------------------- .gpl et .css

bool isGpl(const std::vector<uint8_t>& bytes)
{
    std::string_view head(reinterpret_cast<const char*>(bytes.data()), std::min<size_t>(bytes.size(), 1024));
    while (head.starts_with("\xEF\xBB\xBF")) head.remove_prefix(3);
    const std::u32string h = decodeUtf8(head);
    size_t i = 0;
    while (i < h.size() && isWhite(h[i])) ++i;
    return encodeUtf8(std::u32string_view(h).substr(i)).starts_with(kGplHeader);
}

// u8::from_str : un « + » facultatif puis des chiffres, 255 au plus
std::optional<uint8_t> parseU8(std::u32string_view w)
{
    if (!w.empty() && w[0] == U'+') w.remove_prefix(1);
    if (w.empty()) return std::nullopt;
    unsigned v = 0;
    for (char32_t c : w) {
        if (c < U'0' || c > U'9') return std::nullopt;
        v = v * 10 + unsigned(c - U'0');
        if (v > 255) return std::nullopt;
    }
    return static_cast<uint8_t>(v);
}

std::vector<SwatchGroup> readGpl(const std::vector<uint8_t>& bytes, std::string_view fileName)
{
    std::u32string text = decodeUtf8(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
    size_t start = 0;
    while (start < text.size() && text[start] == 0xFEFF) ++start;
    std::vector<SwatchGroup> groups;
    size_t seen = 0;
    bool grouped = false, first = true;
    size_t at = start;
    while (at < text.size()) {
        size_t end = text.find(U'\n', at);
        if (end == std::u32string::npos) end = text.size();
        std::u32string_view raw = std::u32string_view(text).substr(at, end - at);
        at = end + 1;
        if (!raw.empty() && raw.back() == U'\r') raw.remove_suffix(1);
        if (first) { // la ligne d'en-tête
            first = false;
            continue;
        }
        const std::u32string line = trim(raw);
        const std::string utf8 = encodeUtf8(line);
        if (utf8.starts_with(kGplGroup)) {
            const std::string name = clipName(utf8.substr(kGplGroup.size()));
            groups.push_back({name.empty() ? translate("core", "Groupe de couleurs") : name, {}});
            grouped = true;
            continue;
        }
        const auto words = splitWhitespace(line);
        std::vector<uint8_t> rgb;
        for (size_t i = 0; i < words.size() && i < 3; ++i) {
            const auto v = parseU8(words[i]);
            if (!v) break;
            rgb.push_back(*v);
        }
        if (rgb.size() != 3) continue;
        std::u32string name;
        for (size_t i = 3; i < words.size(); ++i) name += (i > 3 ? U" " : U"") + words[i];
        SwatchEntry entry = SwatchEntry::make(entryName(seen, encodeUtf8(name)), SwatchColor::rgb(rgb[0] / 255.f, rgb[1] / 255.f, rgb[2] / 255.f));
        ++seen;
        if (!grouped && groups.empty()) groups.push_back({stemOf(fileName), {}});
        if (!groups.empty()) groups.back().entries.push_back(std::move(entry));
    }
    return groups;
}

// Nom, couleur 8 bits et ton direct
struct RgbSwatch {
    std::string name;
    std::array<uint8_t, 3> rgb{};
    bool spot = false;
};

// Couleurs d'un format qui ne tient que du RVB 8 bits : les autres modèles convertis, les couleurs de nuanciers
// laissées de côté ; avec les nombres de BookColors et de ConvertedToRgb
std::vector<std::vector<RgbSwatch>> rgbColors(const std::vector<SwatchGroup>& groups, size_t& books, size_t& converted)
{
    books = converted = 0;
    std::vector<std::vector<RgbSwatch>> out;
    for (const auto& g : groups) {
        auto& list = out.emplace_back();
        for (const auto& e : g.entries) {
            const SwatchColor* c = e.colorOf();
            if (!c) continue;
            switch (c->model) {
            case SwatchColor::Model::Book: ++books; continue;
            case SwatchColor::Model::Cmyk:
            case SwatchColor::Model::Lab:
            case SwatchColor::Model::Gray: ++converted; break;
            default: break;
            }
            list.push_back({e.name, rgb8(c->toSrgb(nullptr)), e.kind == SwatchKind::Spot});
        }
    }
    return out;
}

std::string writeGpl(const std::vector<SwatchGroup>& groups, const std::vector<std::vector<RgbSwatch>>& colors)
{
    const std::string title = groups.empty() ? std::string() : oneLine(groups.front().name);
    std::string out = std::string(kGplHeader) + "\nName: " + title + "\nColumns: 0\n#\n";
    for (size_t i = 0; i < groups.size() && i < colors.size(); ++i) {
        out += std::string(kGplGroup) + " " + oneLine(groups[i].name) + "\n";
        for (const auto& s : colors[i]) {
            char buf[16];
            std::snprintf(buf, sizeof buf, "%3u %3u %3u\t", unsigned(s.rgb[0]), unsigned(s.rgb[1]), unsigned(s.rgb[2]));
            out += buf + oneLine(s.name) + "\n";
        }
    }
    return out;
}

// Minuscule d'un caractère. Écart : char::to_lowercase de Rust couvre tout Unicode ; ici l'ASCII, le Latin-1 et le
// Latin étendu A seulement
char32_t lower(char32_t c)
{
    if (c >= U'A' && c <= U'Z') return c + 32;
    if ((c >= 0xC0 && c <= 0xDE && c != 0xD7)) return c + 32;
    if (c >= 0x100 && c <= 0x17F && c != 0x130 && c != 0x138 && c != 0x149 && c != 0x17F) {
        const bool oddLower = (c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E);
        if (oddLower ? (c % 2 == 1) : (c % 2 == 0)) return c + 1;
    }
    return c;
}

// name en propriété personnalisée CSS (« -- » et un identifiant échappé) : minuscules, espaces en traits d'union,
// les autres caractères qu'un identifiant ne tient pas échappés par une barre oblique inverse
std::string cssProperty(std::string_view name)
{
    std::u32string out = U"--";
    for (const auto& word : splitWhitespace(decodeUtf8(name))) {
        if (out.size() > 2) out += U'-';
        for (char32_t c0 : word) {
            const char32_t c = lower(c0);
            const bool ascii = c < 0x80;
            if (!ascii || (c >= U'0' && c <= U'9') || (c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z') || c == U'-' || c == U'_') out += c;
            else if (c > 0x20 && c < 0x7F) {
                out += U'\\';
                out += c;
            } else {
                char buf[16];
                std::snprintf(buf, sizeof buf, "\\%x ", unsigned(c));
                for (const char* p = buf; *p; ++p) out += char32_t(*p);
            }
        }
    }
    if (out.size() == 2) out += U"swatch";
    return encodeUtf8(out);
}

// Texte d'un commentaire : « */ » ne peut pas le fermer avant l'heure
std::string cssComment(std::string_view s)
{
    std::string t = oneLine(s);
    for (size_t i = 0; (i = t.find("*/", i)) != std::string::npos; i += 3) t.replace(i, 2, "* /");
    return t;
}

std::string writeCss(const std::vector<SwatchGroup>& groups, const std::vector<std::vector<RgbSwatch>>& colors)
{
    std::string out = ":root {\n";
    std::set<std::string> taken;
    std::map<std::string, size_t> next; // prochain numéro à essayer par base, pour ne pas refaire les recherches
    for (size_t i = 0; i < groups.size() && i < colors.size(); ++i) {
        out += "  /* " + cssComment(groups[i].name) + " */\n";
        for (const auto& s : colors[i]) {
            // Des noms qui ne diffèrent que par la casse ou la ponctuation donnent la même propriété : numéroter
            const std::string base = cssProperty(s.name);
            std::string property = base;
            if (!taken.insert(base).second) {
                size_t& n = next.try_emplace(base, 1).first->second;
                for (;;) {
                    ++n;
                    std::string candidate = base + "-" + std::to_string(n);
                    if (taken.insert(candidate).second) {
                        property = std::move(candidate);
                        break;
                    }
                }
            }
            char hex[8];
            std::snprintf(hex, sizeof hex, "%02x%02x%02x", unsigned(s.rgb[0]), unsigned(s.rgb[1]), unsigned(s.rgb[2]));
            out += "  " + property + ": #" + hex + ";" + (s.spot ? " /* spot */" : "") + "\n";
        }
    }
    out += "}\n";
    return out;
}

SwatchError malformed(SwatchFormat f, std::string message) { return {SwatchError::Kind::Malformed, f, std::move(message)}; }

} // namespace

// ---------------------------------------------------------------- formats

const char* swatchExtension(SwatchFormat f)
{
    switch (f) {
    case SwatchFormat::Acb: return "acb";
    case SwatchFormat::Aco: return "aco";
    case SwatchFormat::Act: return "act";
    case SwatchFormat::Ase: return "ase";
    case SwatchFormat::Gpl: return "gpl";
    case SwatchFormat::Css: return "css";
    }
    return "";
}

std::optional<SwatchFormat> swatchFormatFromName(std::string_view fileName)
{
    std::string ext = std::filesystem::path(std::string(fileName)).extension().string();
    if (ext.size() < 2) return std::nullopt;
    ext.erase(0, 1);
    for (char& c : ext)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    if (ext == swatchExtension(SwatchFormat::Acb)) return SwatchFormat::Acb;
    for (SwatchFormat f : kSwatchFormats)
        if (ext == swatchExtension(f)) return f;
    return std::nullopt;
}

bool swatchCanRead(SwatchFormat f) { return f != SwatchFormat::Css; }

std::optional<SwatchFormat> sniffSwatchFormat(const std::vector<uint8_t>& bytes, std::string_view fileName)
{
    const auto byName = swatchFormatFromName(fileName);
    const bool actLength = bytes.size() == kActPaletteLen || bytes.size() == kActPaletteLen + kActTrailerLen;
    if (actLength && byName == SwatchFormat::Act) return SwatchFormat::Act;
    if (bytes.size() >= 4 && std::equal(kAseSignature, kAseSignature + 4, bytes.begin())) return SwatchFormat::Ase;
    if (bytes.size() >= 4 && std::memcmp(bytes.data(), "8BCB", 4) == 0) return SwatchFormat::Acb;
    if (isGpl(bytes)) return SwatchFormat::Gpl;
    // Un .act dont la première couleur est « 0, 1, x » commence comme un .aco : aux longueurs d'un .act, l'en-tête ne
    // compte que si ses sections remplissent exactement le fichier
    if (bytes.size() >= 2 && bytes[0] == 0 && (bytes[1] == 1 || bytes[1] == 2)) {
        const AcoParse p = parseAco(bytes);
        if (!p.error && (!actLength || p.length == bytes.size())) return SwatchFormat::Aco;
    }
    if (byName) return byName;
    if (actLength) return SwatchFormat::Act;
    return std::nullopt;
}

// ---------------------------------------------------------------- couleurs

std::array<float, 3> SwatchColor::toSrgb(const CmykSpace* cmyk) const
{
    switch (model) {
    case Model::Rgb: return {unit(v[0]), unit(v[1]), unit(v[2])};
    case Model::Hsb: return hsbToRgb({v[0], v[1], v[2]});
    case Model::Cmyk: {
        const auto c = cmykToRgb({unit(v[0]), unit(v[1]), unit(v[2]), unit(v[3])}, cmyk);
        return {unit(c[0]), unit(c[1]), unit(c[2])};
    }
    case Model::Lab: {
        // Bornes du codage Lab ICC v4 (valeurs d'appareil du profil Lab D50) que PhotoCraft applique avant son profil
        const float l = std::clamp(finite(v[0]), 0.f, 100.f), a = std::clamp(finite(v[1]), -128.f, 127.f), b = std::clamp(finite(v[2]), -128.f, 127.f);
        const auto c = labToSrgb(std::array<float, 3>{l, a, b});
        return {unit(c[0]), unit(c[1]), unit(c[2])};
    }
    case Model::Gray: {
        const float level = 1.f - unit(v[0]);
        return {level, level, level};
    }
    case Model::Book: break;
    }
    return {0, 0, 0};
}

size_t countSwatches(const std::vector<SwatchGroup>& groups)
{
    size_t n = 0;
    for (const auto& g : groups)
        for (const auto& e : g.entries)
            if (e.colorOf()) ++n;
    return n;
}

std::string swatchErrorText(const SwatchError& e)
{
    switch (e.kind) {
    case SwatchError::Kind::UnknownFormat: return translate("core", "ce n'est pas un fichier de nuancier");
    case SwatchError::Kind::CannotWrite:
        return arg(translate("core", "les fichiers .%1 se lisent mais ne s’écrivent pas"), swatchExtension(e.format));
    case SwatchError::Kind::CannotRead:
        return arg(translate("core", "les fichiers .%1 s'écrivent mais ne se lisent pas"), swatchExtension(e.format));
    case SwatchError::Kind::Malformed: return arg(arg(translate("core", "fichier .%1 illisible : %2"), swatchExtension(e.format)), e.message);
    case SwatchError::Kind::Empty: return translate("core", "il n'y a aucune nuance à écrire");
    }
    return {};
}

// ---------------------------------------------------------------- lecture

SwatchReadResult readSwatches(const std::vector<uint8_t>& bytes, std::string_view fileName)
{
    SwatchReadResult out;
    const auto fail = [&](SwatchError e) {
        SwatchReadResult r;
        r.error = std::move(e);
        return r;
    };
    const auto sniffed = sniffSwatchFormat(bytes, fileName);
    if (!sniffed) return fail({SwatchError::Kind::UnknownFormat, SwatchFormat::Aco, {}});
    const SwatchFormat format = *sniffed;
    const std::string stem = stemOf(fileName);
    auto& groups = out.groups;
    auto& report = out.report;
    switch (format) {
    case SwatchFormat::Css: return fail({SwatchError::Kind::CannotRead, format, {}});
    case SwatchFormat::Acb: {
        SwatchGroup g{stem, {}};
        if (auto error = readAcb(bytes, g)) return fail(malformed(format, *error));
        groups.push_back(std::move(g));
        break;
    }
    case SwatchFormat::Aco: {
        AcoParse p = parseAco(bytes);
        if (p.error) return fail(malformed(format, *p.error));
        size_t books = 0;
        SwatchGroup g{stem, {}};
        for (size_t i = 0; i < p.swatches.size(); ++i) {
            const auto& [name, color] = p.swatches[i];
            if (!knownAcoSpace(color.space)) ++books;
            g.entries.push_back(SwatchEntry::make(entryName(i, name), fromAco(color)));
        }
        pushNote(report, books, SwatchNote::Kind::BookColors);
        groups.push_back(std::move(g));
        break;
    }
    case SwatchFormat::Act: {
        std::vector<std::array<uint8_t, 3>> used;
        std::optional<size_t> transparent;
        if (!actUsed(bytes, used, transparent))
            return fail(malformed(format, translate("core", "un fichier .act fait 768 octets, ou 772 avec le nombre de couleurs")));
        if (transparent) report.notes.push_back({SwatchNote::Kind::TransparentKept, *transparent + 1});
        SwatchGroup g{stem, {}};
        for (size_t i = 0; i < used.size(); ++i)
            g.entries.push_back(SwatchEntry::make(swatchNumber(i), SwatchColor::rgb(used[i][0] / 255.f, used[i][1] / 255.f, used[i][2] / 255.f)));
        groups.push_back(std::move(g));
        break;
    }
    case SwatchFormat::Ase: {
        std::vector<AseItem> items;
        if (auto e = parseAse(bytes, items)) return fail(malformed(format, *e));
        size_t n = 0, skipped = 0;
        const auto convert = [&](const AseSwatch& s) -> std::optional<SwatchEntry> {
            ++n;
            const auto color = fromAse(s);
            if (!color) {
                ++skipped;
                return std::nullopt;
            }
            SwatchEntry e = SwatchEntry::make(entryName(n - 1, s.name), *color);
            e.kind = s.kind;
            return e;
        };
        std::vector<SwatchEntry> loose;
        for (const auto& item : items) {
            if (!item.group) {
                if (auto e = convert(item.swatch)) loose.push_back(std::move(*e));
                continue;
            }
            SwatchGroup g;
            for (const auto& s : item.swatches)
                if (auto e = convert(s)) g.entries.push_back(std::move(*e));
            const std::string name = clipName(item.name);
            g.name = name.empty() ? stem : name;
            groups.push_back(std::move(g));
        }
        if (!loose.empty() || groups.empty()) groups.insert(groups.begin(), SwatchGroup{stem, std::move(loose)});
        pushNote(report, skipped, SwatchNote::Kind::Skipped);
        break;
    }
    case SwatchFormat::Gpl: groups = readGpl(bytes, fileName); break;
    }
    if (countSwatches(groups) == 0) return fail(malformed(format, translate("core", "le fichier ne contient aucune nuance")));
    return out;
}

// ---------------------------------------------------------------- écriture

SwatchWriteResult writeSwatches(const std::vector<SwatchGroup>& groups, SwatchFormat format)
{
    const auto fail = [](SwatchError e) {
        SwatchWriteResult r;
        r.error = std::move(e);
        return r;
    };
    const size_t total = countSwatches(groups);
    if (total == 0) return fail({SwatchError::Kind::Empty, SwatchFormat::Aco, {}});
    SwatchWriteResult out;
    auto& report = out.report;
    size_t kinds = 0, skipped = 0;
    for (const auto& g : groups)
        for (const auto& e : g.entries) {
            if (e.colorOf() && e.kind != SwatchKind::Process) ++kinds;
            if (!e.colorOf()) ++skipped;
        }
    const bool flattened = groups.size() > 1;
    switch (format) {
    case SwatchFormat::Acb: return fail({SwatchError::Kind::CannotWrite, format, {}});
    case SwatchFormat::Aco: {
        if (total > kAcoMaxSwatches) return fail(malformed(format, translate("core", "un fichier .aco contient 65535 nuances au plus")));
        std::vector<std::pair<std::string, AcoColor>> entries;
        for (const auto& g : groups)
            for (const auto& e : g.entries)
                if (const SwatchColor* c = e.colorOf()) entries.push_back({e.name, toAco(*c)});
        if (flattened) report.notes.push_back({SwatchNote::Kind::GroupsFlattened, 0});
        pushNote(report, kinds, SwatchNote::Kind::KindsDropped);
        pushNote(report, namesCut(groups, false), SwatchNote::Kind::NamesCut);
        out.bytes = writeAco(entries);
        break;
    }
    case SwatchFormat::Act: {
        size_t books, converted;
        const auto colors = rgbColors(groups, books, converted);
        std::vector<std::array<uint8_t, 3>> triplets;
        for (const auto& list : colors)
            for (const auto& s : list) triplets.push_back(s.rgb);
        if (triplets.empty()) return fail({SwatchError::Kind::Empty, SwatchFormat::Aco, {}});
        const size_t leftOut = triplets.size() > kActColors ? triplets.size() - kActColors : 0;
        if (triplets.size() > kActColors) triplets.resize(kActColors);
        if (flattened) report.notes.push_back({SwatchNote::Kind::GroupsFlattened, 0});
        pushNote(report, books, SwatchNote::Kind::BookColors);
        pushNote(report, converted, SwatchNote::Kind::ConvertedToRgb);
        pushNote(report, kinds, SwatchNote::Kind::KindsDropped);
        pushNote(report, leftOut, SwatchNote::Kind::Truncated);
        auto& b = out.bytes;
        for (const auto& t : triplets) b.insert(b.end(), t.begin(), t.end());
        b.resize(kActPaletteLen, 0);
        putU16(b, static_cast<uint16_t>(triplets.size()));
        putU16(b, 0xFFFF);
        break;
    }
    case SwatchFormat::Ase: {
        if (total > kAseMaxSwatches || groups.size() > kAseMaxGroups)
            return fail(malformed(format, translate("core", "trop de nuances ou de groupes pour un fichier .ase")));
        std::vector<uint8_t> body;
        uint32_t blocks = 0;
        size_t books = 0;
        for (const auto& g : groups) {
            std::vector<uint8_t> name;
            putAseName(name, g.name);
            putAseBlock(body, kAseGroupStart, name);
            blocks += 2;
            for (const auto& e : g.entries) {
                const SwatchColor* c = e.colorOf();
                if (!c) continue;
                if (const auto color = toAse(*c)) {
                    putAseColor(body, e.name, *color, e.kind);
                    ++blocks;
                } else ++books;
            }
            putAseBlock(body, kAseGroupEnd, {});
        }
        pushNote(report, books, SwatchNote::Kind::BookColors);
        pushNote(report, namesCut(groups, true), SwatchNote::Kind::NamesCut);
        auto& b = out.bytes;
        b.reserve(12 + body.size());
        b.insert(b.end(), kAseSignature, kAseSignature + 4);
        putU16(b, 1);
        putU16(b, 0);
        putU32(b, blocks);
        b.insert(b.end(), body.begin(), body.end());
        break;
    }
    case SwatchFormat::Gpl:
    case SwatchFormat::Css: {
        size_t books, converted;
        const auto colors = rgbColors(groups, books, converted);
        pushNote(report, books, SwatchNote::Kind::BookColors);
        pushNote(report, converted, SwatchNote::Kind::ConvertedToRgb);
        std::string text;
        if (format == SwatchFormat::Gpl) {
            pushNote(report, kinds, SwatchNote::Kind::KindsDropped);
            text = writeGpl(groups, colors);
        } else text = writeCss(groups, colors);
        out.bytes.assign(text.begin(), text.end());
        break;
    }
    }
    pushNote(report, skipped, SwatchNote::Kind::PaintsSkipped);
    return out;
}

// ---------------------------------------------------------------- nuancier par défaut

std::vector<SwatchGroup> defaultSwatches()
{
    const auto rgb = [](std::string name, std::array<int, 3> c) {
        return SwatchEntry::make(std::move(name), SwatchColor::rgb(c[0] / 255.f, c[1] / 255.f, c[2] / 255.f));
    };
    const std::pair<const char*, int> grays[] = {
        {"Noir", 0},        {"Gris 90 %", 26},  {"Gris 80 %", 51},  {"Gris 70 %", 77},  {"Gris 60 %", 102},
        {"Gris 50 %", 128}, {"Gris 40 %", 153}, {"Gris 30 %", 179}, {"Gris 20 %", 204}, {"Blanc", 255},
    };
    const char* hues[10] = {"Rouge", "Orange", "Jaune", "Jaune-vert", "Vert", "Vert cyan", "Cyan", "Bleu", "Violet", "Magenta"};
    using Row = std::array<std::array<int, 3>, 10>;
    const Row pastel = {{{236, 128, 128}, {244, 176, 132}, {250, 224, 128}, {214, 240, 128}, {150, 232, 150},
                         {128, 232, 200}, {128, 220, 240}, {128, 176, 244}, {168, 144, 244}, {232, 144, 232}}};
    const Row pure = {{{230, 40, 40}, {245, 120, 30}, {250, 210, 30}, {160, 220, 40}, {40, 200, 80},
                       {30, 200, 170}, {30, 170, 230}, {40, 100, 230}, {120, 70, 220}, {210, 50, 180}}};
    const Row dark = {{{120, 20, 20}, {130, 60, 10}, {130, 110, 10}, {80, 120, 20}, {20, 100, 40},
                       {10, 100, 90}, {10, 80, 120}, {20, 50, 120}, {60, 30, 110}, {110, 20, 90}}};
    // « Rouge pastel », « Rouge », « Rouge foncé » (PhotoCraft : « Pastel Red », « Red », « Dark Red »)
    const auto row = [&](const char* pattern, const Row& colors) {
        std::vector<SwatchEntry> out;
        for (size_t i = 0; i < 10; ++i) out.push_back(rgb(pattern ? arg(translate("core", pattern), translate("core", hues[i])) : translate("core", hues[i]), colors[i]));
        return out;
    };
    // Ordre de Photoshop : rouge, jaune, vert, cyan, bleu, magenta
    const std::pair<const char*, std::array<int, 3>> exact[] = {
        {"Rouge RVB", {255, 0, 0}}, {"Jaune RVB", {255, 255, 0}}, {"Vert RVB", {0, 255, 0}},
        {"Cyan RVB", {0, 255, 255}}, {"Bleu RVB", {0, 0, 255}},  {"Magenta RVB", {255, 0, 255}},
    };
    std::vector<SwatchGroup> out;
    SwatchGroup g{translate("core", "Gris"), {}};
    for (const auto& [n, v] : grays) g.entries.push_back(rgb(translate("core", n), {v, v, v}));
    out.push_back(std::move(g));
    g = {translate("core", "RVB"), {}};
    for (const auto& [n, c] : exact) g.entries.push_back(rgb(translate("core", n), c));
    out.push_back(std::move(g));
    out.push_back({translate("core", "Pastel"), row("%1 pastel", pastel)});
    out.push_back({translate("core", "Pur"), row(nullptr, pure)});
    out.push_back({translate("core", "Foncé"), row("%1 foncé", dark)});
    return out;
}

} // namespace img

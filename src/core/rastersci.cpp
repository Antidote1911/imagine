// FITS et DICOM, les formats scientifiques et médicaux (craft image-codecs : codecs/fits.rs et codecs/dicom.rs)
#include "rastercodecs.h"
#include "number.h"
#include "jpegpixels.h"
#include "jp2file.h"
#include "translate.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <map>
#include <optional>
#include <span>
#include <unordered_map>

namespace img {

namespace {

bool fail(std::string& error, const std::string& why)
{
    error = why;
    return false;
}

// ---------------------------------------------------------------- FITS (norme 4.0)

constexpr size_t kBlock = 2880, kCard = 80, kMaxHdus = 1000;

struct FitsValue {
    bool str = false; // chaîne entre apostrophes (sinon nombre, logique… tel qu'écrit)
    std::string text;
};

struct FitsCard {
    std::string key;
    std::optional<FitsValue> value; // aucune pour les cartes de commentaire
    std::string text;               // texte d'une carte de commentaire
    bool hierarch = false;
};

std::string trimEnd(std::string s)
{
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}
std::string trim(const std::string& s)
{
    const size_t a = s.find_first_not_of(" \t\n\r");
    if (a == std::string::npos) return {};
    return s.substr(a, s.find_last_not_of(" \t\n\r") - a + 1);
}

FitsValue parseValue(const std::string& field)
{
    const size_t first = field.find_first_not_of(' ');
    const std::string t = first == std::string::npos ? std::string() : field.substr(first);
    if (!t.empty() && t[0] == '\'') {
        std::string s;
        for (size_t i = 1; i < t.size(); ++i) {
            if (t[i] == '\'') {
                if (i + 1 < t.size() && t[i + 1] == '\'') {
                    s += '\'';
                    ++i;
                } else {
                    break;
                }
            } else {
                s += t[i];
            }
        }
        return {true, trimEnd(s)};
    }
    return {false, trim(t.substr(0, t.find('/')))};
}

FitsCard parseCard(const uint8_t* raw)
{
    // Les en-têtes sont en ASCII 32 à 126 ; le reste est remplacé, jamais pris tel quel
    std::string s(kCard, ' ');
    for (size_t i = 0; i < kCard; ++i) s[i] = raw[i] >= 32 && raw[i] <= 126 ? static_cast<char>(raw[i]) : '?';
    const std::string key = trimEnd(s.substr(0, 8));
    if (key == "HIERARCH") {
        const std::string rest = s.substr(9);
        if (const size_t eq = rest.find('='); eq != std::string::npos) return {trim(rest.substr(0, eq)), parseValue(rest.substr(eq + 1)), {}, true};
    }
    if (s.compare(8, 2, "= ") == 0) return {key, parseValue(s.substr(10)), {}, false};
    return {key, std::nullopt, trimEnd(s.substr(8)), false};
}

bool parseInt(const std::string& r, int64_t& v)
{
    size_t i = r[0] == '+' || r[0] == '-' ? 1 : 0;
    if (r.size() <= i || r.size() > 20) return false;
    for (size_t k = i; k < r.size(); ++k)
        if (r[k] < '0' || r[k] > '9') return false;
    errno = 0;
    v = std::strtoll(r.c_str(), nullptr, 10);
    return errno == 0;
}

bool parseFloat(std::string r, double& v)
{
    if (r.empty()) return false;
    for (char& c : r) {
        if (c == 'D' || c == 'd') c = 'E';
        if (!(std::isdigit(static_cast<unsigned char>(c)) || c == '+' || c == '-' || c == '.' || c == 'E' || c == 'e')) return false;
    }
    return parseDecimal(r, v) && std::isfinite(v);
}

struct FitsHeader {
    std::vector<FitsCard> cards;
    std::unordered_map<std::string, size_t> index; // première carte de chaque mot clé (hors HIERARCH)
    size_t dataStart = 0;

    const FitsValue* get(const std::string& key) const
    {
        const auto it = index.find(key);
        return it == index.end() || !cards[it->second].value ? nullptr : &*cards[it->second].value;
    }
    std::optional<double> real(const std::string& key) const
    {
        const FitsValue* v = get(key);
        double d;
        if (!v || v->str || !parseFloat(v->text, d)) return std::nullopt;
        return d;
    }
    std::optional<int64_t> integer(const std::string& key) const
    {
        const FitsValue* v = get(key);
        if (!v || v->str) return std::nullopt;
        int64_t i;
        if (parseInt(v->text, i)) return i;
        if (const std::optional<double> d = real(key); d && std::floor(*d) == *d && std::abs(*d) < 9.0e15) return static_cast<int64_t>(*d);
        return std::nullopt;
    }
    bool logical(const std::string& key) const
    {
        const FitsValue* v = get(key);
        return v && !v->str && v->text == "T";
    }
    std::optional<std::string> string(const std::string& key) const
    {
        const FitsValue* v = get(key);
        if (!v || !v->str) return std::nullopt;
        return trim(v->text);
    }
};

bool fitsHeader(const std::vector<uint8_t>& b, size_t start, FitsHeader& h, std::string& error)
{
    h = {};
    size_t pos = start;
    for (;;) {
        if (pos > b.size() || b.size() - pos < kCard) return fail(error, "FITS : l'en-tête finit avant END.");
        const uint8_t* raw = &b[pos];
        pos += kCard;
        if (raw[0] == 'E' && raw[1] == 'N' && raw[2] == 'D' && std::all_of(raw + 3, raw + kCard, [](uint8_t c) { return c == ' '; })) break;
        FitsCard card = parseCard(raw);
        // Chaînes longues (norme 4.0, 4.2.1.2) : une chaîne finie par « & » continue sur la carte CONTINUE suivante
        if (!h.cards.empty() && h.cards.back().value && h.cards.back().value->str && !h.cards.back().value->text.empty() && h.cards.back().value->text.back() == '&' &&
            card.key == "CONTINUE" && card.text.compare(0, 2, "  ") == 0) {
            const FitsValue more = parseValue(card.text);
            if (more.str) {
                std::string& s = h.cards.back().value->text;
                s.pop_back();
                s += more.text;
                continue;
            }
        }
        h.cards.push_back(std::move(card));
    }
    h.dataStart = (pos + kBlock - 1) / kBlock * kBlock;
    for (size_t i = 0; i < h.cards.size(); ++i)
        if (!h.cards[i].hierarch) h.index.emplace(h.cards[i].key, i);
    return true;
}

bool fitsAxes(const FitsHeader& h, std::vector<uint64_t>& out, std::string& error)
{
    out.clear();
    const std::optional<int64_t> n = h.integer("NAXIS");
    if (!n) return fail(error, "FITS : NAXIS manque.");
    if (*n < 0 || *n > 999) return fail(error, "FITS : NAXIS " + std::to_string(*n) + " invalide.");
    for (int64_t i = 1; i <= *n; ++i) {
        const std::optional<int64_t> v = h.integer("NAXIS" + std::to_string(i));
        if (!v || *v < 0) return fail(error, "FITS : NAXIS" + std::to_string(i) + " manque ou est négatif.");
        out.push_back(static_cast<uint64_t>(*v));
    }
    return true;
}

bool mulOk(uint64_t a, uint64_t b, uint64_t& out)
{
    if (a != 0 && b > UINT64_MAX / a) return false;
    out = a * b;
    return true;
}

// Octets de l'unité de données (avant le bourrage au bloc)
bool fitsDataLen(const FitsHeader& h, int64_t bitpix, uint64_t& out, std::string& error)
{
    std::vector<uint64_t> ax;
    if (!fitsAxes(h, ax, error)) return false;
    out = 0;
    if (ax.empty()) return true;
    const int64_t pcount = h.integer("PCOUNT").value_or(0), gcount = h.integer("GCOUNT").value_or(1);
    if (pcount < 0) return fail(error, "FITS : PCOUNT négatif.");
    if (gcount < 0) return fail(error, "FITS : GCOUNT négatif.");
    uint64_t elems = 1;
    for (uint64_t n : ax)
        if (!mulOk(elems, n, elems)) return fail(error, "FITS : taille des données trop grande.");
    if (elems > UINT64_MAX - static_cast<uint64_t>(pcount) || !mulOk(elems + static_cast<uint64_t>(pcount), static_cast<uint64_t>(gcount), out) ||
        !mulOk(out, static_cast<uint64_t>(std::llabs(bitpix) / 8), out))
        return fail(error, "FITS : taille des données trop grande.");
    return true;
}

bool holdsPixels(const std::vector<uint64_t>& ax) { return ax.size() >= 2 && std::all_of(ax.begin(), ax.end(), [](uint64_t n) { return n > 0; }); }

// Après une modification, seule l'image à écrire peut donner les dimensions, le codage et les sommes de contrôle.
bool fitsStructural(std::string_view key)
{
    constexpr std::string_view keys[] = {"SIMPLE", "BITPIX", "EXTEND", "BZERO", "BSCALE", "BLANK", "END", "XTENSION",
                                         "PCOUNT", "GCOUNT", "ROWORDER", "CHECKSUM", "DATASUM", "DATAMIN", "DATAMAX", "ZIMAGE"};
    return std::ranges::find(keys, key) != std::end(keys) ||
           (key.starts_with("NAXIS") && key.find_first_not_of("0123456789", 5) == std::string_view::npos);
}

void appendFitsMetadata(const FitsHeader& h, TextMetadata& text)
{
    for (const FitsCard& card : h.cards) {
        if (!card.hierarch && fitsStructural(card.key)) continue;
        if (card.value) text.emplace_back(card.key, card.value->text);
        else if (!card.key.empty() || !trim(card.text).empty()) text.emplace_back(card.key.empty() ? "COMMENT" : card.key, trim(card.text));
    }
}

// La HDU de l'image : la primaire si elle a des pixels, sinon la première extension IMAGE qui en a
bool fitsFindImage(const std::vector<uint8_t>& b, FitsHeader& out, TextMetadata& text, std::string& error)
{
    FitsHeader primary;
    if (!fitsHeader(b, 0, primary, error)) return false;
    if (!primary.get("SIMPLE")) return fail(error, "FITS : SIMPLE manque.");
    std::vector<uint64_t> ax;
    if (!fitsAxes(primary, ax, error)) return false;
    if (holdsPixels(ax)) {
        out = std::move(primary);
        return true;
    }
    bool compressed = false;
    size_t start = primary.dataStart;
    uint64_t len = 0;
    if (!fitsDataLen(primary, primary.integer("BITPIX").value_or(8), len, error)) return false;
    for (size_t k = 0; k < kMaxHdus; ++k) {
        const uint64_t padded = (len + kBlock - 1) / kBlock * kBlock;
        if (len > UINT64_MAX - kBlock || padded > b.size() || start > b.size() - padded) break;
        const size_t next = start + static_cast<size_t>(padded);
        if (next >= b.size()) break;
        FitsHeader h;
        if (!fitsHeader(b, next, h, error)) return false;
        const std::string kind = h.string("XTENSION").value_or("");
        if (!fitsAxes(h, ax, error)) return false;
        if (kind == "IMAGE" && holdsPixels(ax)) {
            appendFitsMetadata(primary, text);
            out = std::move(h);
            return true;
        }
        if (kind == "BINTABLE" && h.logical("ZIMAGE")) compressed = true;
        if (!fitsDataLen(h, h.integer("BITPIX").value_or(8), len, error)) return false;
        start = h.dataStart;
    }
    if (compressed) return fail(error, "FITS : les fichiers compressés par tuiles (fpack) ne sont pas pris en charge ; décompressez-les d'abord avec funpack.");
    return fail(error, "FITS : le fichier ne contient pas d'image.");
}

void fitsCard(std::vector<uint8_t>& out, const std::string& text)
{
    std::string c = text.substr(0, kCard);
    c.resize(kCard, ' ');
    out.insert(out.end(), c.begin(), c.end());
}
// Un nombre ou une valeur logique, aligné à droite sur 20 colonnes
void fitsValue(std::vector<uint8_t>& out, const std::string& key, const std::string& v)
{
    std::string k = key;
    k.resize(8, ' ');
    fitsCard(out, k + "= " + std::string(v.size() < 20 ? 20 - v.size() : 0, ' ') + v);
}

void fitsComment(std::vector<uint8_t>& out, std::string key, const std::string& text)
{
    key.resize(8, ' ');
    if (text.empty()) fitsCard(out, key);
    for (size_t i = 0; i < text.size(); i += kCard - 8) fitsCard(out, key + text.substr(i, kCard - 8));
}

void fitsText(std::vector<uint8_t>& out, const std::string& key, const std::string& value)
{
    if (fitsStructural(key) || key == "CONTINUE") return;
    std::string upper = key;
    for (char& c : upper)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    const std::string ascii = headerAscii(value);
    if (upper == "COMMENT" || upper == "HISTORY") {
        fitsComment(out, upper, ascii);
        return;
    }
    double number;
    const bool literal = ascii == "T" || ascii == "F" || parseFloat(ascii, number);
    const bool standard = !key.empty() && key.size() <= 8 && key.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == std::string::npos;
    if (standard && literal && ascii.size() <= kCard - 10) {
        fitsValue(out, key, ascii);
        return;
    }
    std::string escaped;
    for (char c : trimEnd(ascii)) {
        escaped += c;
        if (c == '\'') escaped += c;
    }
    if (!standard) {
        // HIERARCH pour les noms longs ou en minuscules. Une carte trop longue reste lisible en commentaire.
        const std::string name = headerAscii(key);
        const std::string head = "HIERARCH " + name + " = ";
        const std::string body = literal ? ascii : "'" + escaped + std::string(escaped.size() < 8 ? 8 - escaped.size() : 0, ' ') + "'";
        if (name.find('=') == std::string::npos && !trim(name).empty() && head.size() + body.size() <= kCard) fitsCard(out, head + body);
        else fitsComment(out, "COMMENT", name + " = " + ascii);
        return;
    }
    // Chaînes longues (FITS 4.0). Garder la paire d'apostrophes sur la même carte et réserver une place au « & ».
    std::string head = key + std::string(8 - key.size(), ' ') + "= ";
    std::string_view rest = escaped;
    while (rest.size() > kCard - 12) {
        size_t cut = kCard - 13, start = cut;
        while (start && rest[start - 1] == '\'') --start;
        cut -= (cut - start) % 2;
        fitsCard(out, head + "'" + std::string(rest.substr(0, cut)) + "&'");
        rest.remove_prefix(cut);
        head = "CONTINUE  ";
    }
    fitsCard(out, head + "'" + std::string(rest) + std::string(rest.size() < 8 ? 8 - rest.size() : 0, ' ') + "'");
}

// ---------------------------------------------------------------- DICOM

constexpr size_t kPreamble = 132; // 128 octets puis « DICM »
constexpr uint32_t kUndefined = 0xffffffff;

struct DicomSyntax {
    bool big = false, explicitVr = true;
};

struct DicomCursor {
    const std::vector<uint8_t>& b;
    size_t pos;
    bool big;
    bool u16(uint16_t& v)
    {
        if (pos > b.size() || b.size() - pos < 2) return false;
        v = big ? static_cast<uint16_t>(b[pos] << 8 | b[pos + 1]) : static_cast<uint16_t>(b[pos] | b[pos + 1] << 8);
        pos += 2;
        return true;
    }
    bool u32(uint32_t& v)
    {
        if (pos > b.size() || b.size() - pos < 4) return false;
        const uint8_t* p = &b[pos];
        v = big ? static_cast<uint32_t>(p[0]) << 24 | static_cast<uint32_t>(p[1]) << 16 | static_cast<uint32_t>(p[2]) << 8 | p[3]
                : static_cast<uint32_t>(p[3]) << 24 | static_cast<uint32_t>(p[2]) << 16 | static_cast<uint32_t>(p[1]) << 8 | p[0];
        pos += 4;
        return true;
    }
    bool skip(size_t n)
    {
        if (pos > b.size() || b.size() - pos < n) return false;
        pos += n;
        return true;
    }
};

bool longVr(const char* vr)
{
    for (const char* v : {"OB", "OW", "OF", "SQ", "UT", "UN", "OD", "OL", "OV", "UC", "UR"})
        if (vr[0] == v[0] && vr[1] == v[1]) return true;
    return false;
}

struct DicomHead {
    uint16_t group = 0, element = 0;
    uint32_t length = 0;
};
// L'étiquette et la longueur d'un élément ; les éléments du groupe FFFE n'ont pas de VR, même en VR explicite
bool dicomHead(DicomCursor& c, const DicomSyntax& syn, DicomHead& h, std::string& error)
{
    if (!c.u16(h.group) || !c.u16(h.element)) return fail(error, "DICOM : étiquette d'élément tronquée.");
    if (h.group == 0xfffe || !syn.explicitVr) {
        if (!c.u32(h.length)) return fail(error, "DICOM : longueur tronquée.");
        return true;
    }
    if (c.pos > c.b.size() || c.b.size() - c.pos < 2) return fail(error, "DICOM : VR tronquée.");
    const char vr[2] = {static_cast<char>(c.b[c.pos]), static_cast<char>(c.b[c.pos + 1])};
    c.pos += 2;
    if (longVr(vr)) {
        if (!c.skip(2) || !c.u32(h.length)) return fail(error, "DICOM : longueur tronquée.");
    } else {
        uint16_t n = 0;
        if (!c.u16(n)) return fail(error, "DICOM : longueur tronquée.");
        h.length = n;
    }
    return true;
}

// Saute une séquence de longueur indéfinie, jusqu'après son délimiteur FFFE,E0DD
bool dicomSkipUndefined(DicomCursor& c, const DicomSyntax& syn, std::string& error)
{
    uint32_t depth = 1;
    while (depth > 0) {
        DicomHead h;
        if (!dicomHead(c, syn, h, error)) return false;
        if (h.group == 0xfffe && (h.element == 0xe00d || h.element == 0xe0dd)) {
            --depth;
            continue;
        }
        if (h.length == kUndefined) ++depth;
        else if (!c.skip(h.length)) return fail(error, "DICOM : une valeur dépasse la fin du fichier.");
    }
    return true;
}

// Les décalages de la table de base partent de la balise du premier fragment,
// en-têtes compris. RLE impose un fragment par image, JPEG en accepte plusieurs.
struct DicomFragments {
    std::vector<std::span<const uint8_t>> parts;
    std::vector<size_t> first;

    bool read(DicomCursor& cursor)
    {
        uint16_t group, element;
        uint32_t length;
        const auto item = [&] {
            return cursor.u16(group) && group == 0xfffe && cursor.u16(element) && cursor.u32(length);
        };
        if (!parts.empty() || !item() || element != 0xe000 || length % 4) return false;
        auto offsets = cursor;
        if (!cursor.skip(length)) return false;
        const size_t count = length / 4, start = cursor.pos;
        uint32_t next = 0;
        if (count && (!offsets.u32(next) || next != 0)) return false;
        while (true) {
            const size_t offset = cursor.pos - start;
            if (!item()) return false;
            if (element == 0xe0dd) return !length && !parts.empty() && first.size() == count;
            if (element != 0xe000 || !length || length % 2) return false;
            if (first.size() < count) {
                if (offset > next) return false;
                if (offset == next) {
                    first.push_back(parts.size());
                    if (first.size() < count && (!offsets.u32(next) || next <= offset)) return false;
                }
            }
            const size_t at = cursor.pos;
            if (!cursor.skip(length)) return false;
            parts.emplace_back(cursor.b.data() + at, length);
        }
    }

    bool indexJpeg(size_t frames, uint8_t startMarker)
    {
        if (frames > parts.size()) return false;
        if (first.empty()) {
            // Table vide. Chaque fin de flux JPEG peut être suivie d'un octet
            // de remplissage pour obtenir la longueur paire exigée par DICOM.
            first.push_back(0);
            for (size_t i = 1; i < parts.size(); ++i) {
                const auto part = parts[i - 1];
                const size_t end = part.size() - (part.back() == 0);
                if (end >= 2 && part[end - 2] == 0xff && part[end - 1] == 0xd9 &&
                    parts[i][0] == 0xff && parts[i][1] == startMarker) first.push_back(i);
            }
        }
        if (first.size() != frames) return false;
        first.push_back(parts.size());
        return true;
    }

    std::span<const uint8_t> image(size_t i, std::vector<uint8_t>& joined) const
    {
        const size_t begin = first[i], end = first[i + 1];
        if (end == begin + 1) return parts[begin];
        joined.clear();
        for (size_t j = begin; j < end; ++j) joined.insert(joined.end(), parts[j].begin(), parts[j].end());
        return joined;
    }
};

// DICOM PS3.5, annexe G. Un plan par octet de composante, poids fort en premier.
// Reconstituer directement les pixels entrelacés petit-boutistes avant normalisation.
bool dicomRleFrame(std::span<const uint8_t> in, size_t width, size_t rows, size_t bytes, size_t samples,
                   std::vector<uint8_t>& out)
{
    const auto word = [&](size_t i) {
        const auto* p = in.data() + 4 * i;
        return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
    };
    const size_t stride = bytes * samples;
    if (in.size() < 64 || word(0) != stride || word(1) != 64) return false;
    for (size_t s = 0; s < stride; ++s) {
        size_t pos = word(s + 1);
        const size_t end = s + 1 == stride ? in.size() : word(s + 2);
        if (end > in.size() || end <= pos || end % 2) return false;
        size_t dst = (s / bytes) * bytes + (bytes - 1 - s % bytes);
        for (size_t y = 0; y < rows; ++y) {
            size_t remaining = width;
            while (remaining) {
                if (pos == end) return false;
                const unsigned code = in[pos++];
                if (code == 128) continue;
                const bool literal = code < 128;
                const size_t count = literal ? code + 1 : 257 - code;
                if (count > remaining || (literal ? count : 1) > end - pos) return false;
                for (size_t j = 0; j < count; ++j, dst += stride) out[dst] = in[pos + (literal ? j : 0)];
                pos += literal ? count : 1;
                remaining -= count;
            }
        }
        if (pos != end && (pos + 1 != end || in[pos] != 0)) return false;
    }
    return true;
}

std::string dicomText(const std::vector<uint8_t>& b, size_t start, size_t len)
{
    std::string s(b.begin() + static_cast<std::ptrdiff_t>(start), b.begin() + static_cast<std::ptrdiff_t>(start + len));
    while (!s.empty() && (s.back() == '\0' || s.back() == ' ')) s.pop_back();
    return s;
}

} // namespace

// ---------------------------------------------------------------- FITS

bool decodeFits(const std::vector<uint8_t>& b, RasterImage& out, std::string& error)
{
    FitsHeader h;
    TextMetadata text;
    if (!fitsFindImage(b, h, text, error)) return false;
    const std::optional<int64_t> bitpixValue = h.integer("BITPIX");
    if (!bitpixValue) return fail(error, "FITS : BITPIX manque.");
    const int64_t bitpix = *bitpixValue;
    if (bitpix != 8 && bitpix != 16 && bitpix != 32 && bitpix != 64 && bitpix != -32 && bitpix != -64) return fail(error, "FITS : BITPIX " + std::to_string(bitpix) + " invalide.");
    std::vector<uint64_t> ax;
    if (!fitsAxes(h, ax, error)) return false;
    if (ax.size() < 2) return fail(error, "FITS : l'image a moins de deux axes.");
    if (ax[0] > 0xffffffffull || ax[1] > 0xffffffffull) return fail(error, "Image trop grande.");
    uint64_t planes = 1;
    for (size_t i = 2; i < ax.size(); ++i)
        if (!mulOk(planes, ax[i], planes)) return fail(error, "FITS : trop de plans.");
    const bool rgb = ax.size() > 2 && ax[2] == 3 && planes == 3;
    const size_t nplanes = rgb ? 3 : 1;
    const RasterImage::Layout layout = rgb ? RasterImage::Layout::Rgb : RasterImage::Layout::Gray;

    const double bscale = h.real("BSCALE").value_or(1.0), bzero = h.real("BZERO").value_or(0.0);
    const std::optional<int64_t> blank = bitpix > 0 ? h.integer("BLANK") : std::nullopt;
    const bool integral = bscale == 1.0 && std::floor(bzero) == bzero;
    RasterImage::Sample candidate = RasterImage::Sample::F32;
    if (bitpix == 8 && integral && bzero == 0.0) candidate = RasterImage::Sample::U8;
    else if ((bitpix == 8 || bitpix == 16) && integral) candidate = RasterImage::Sample::U16;
    const int64_t w = static_cast<int64_t>(ax[0]), hh = static_cast<int64_t>(ax[1]);
    if (!rasterSizeOk(w, hh, static_cast<int64_t>(nplanes) * RasterImage::sampleBytes(candidate), error)) return false;

    const size_t bps = static_cast<size_t>(std::llabs(bitpix) / 8);
    const size_t planeLen = static_cast<size_t>(w) * static_cast<size_t>(hh), n = planeLen * nplanes;
    if (h.dataStart > b.size() || (b.size() - h.dataStart) / bps < n) return fail(error, "FITS : données tronquées.");
    const uint8_t* data = b.data() + h.dataStart;

    // Valeur physique de l'échantillon i (ordre des plans) ; aucune pour un pixel vide ou NaN
    const auto physical = [&](size_t i) -> std::optional<double> {
        const uint8_t* s = data + i * bps;
        uint64_t u = 0;
        for (size_t k = 0; k < bps; ++k) u = u << 8 | s[k];
        int64_t raw = 0;
        switch (bitpix) {
        case 8: raw = static_cast<int64_t>(u); break;
        case 16: raw = static_cast<int16_t>(u); break;
        case 32: raw = static_cast<int32_t>(u); break;
        case 64: raw = static_cast<int64_t>(u); break;
        case -32: {
            const auto bits = static_cast<uint32_t>(u);
            float f;
            std::memcpy(&f, &bits, 4);
            const double v = static_cast<double>(f) * bscale + bzero;
            return std::isfinite(v) ? std::optional<double>(v) : std::nullopt;
        }
        default: {
            double f;
            std::memcpy(&f, &u, 8);
            const double v = f * bscale + bzero;
            return std::isfinite(v) ? std::optional<double>(v) : std::nullopt;
        }
        }
        if (blank && *blank == raw) return std::nullopt;
        return static_cast<double>(raw) * bscale + bzero;
    };
    // Plans de bas en haut (par défaut) vers pixels entrelacés de haut en bas
    const bool topDown = [&] {
        std::string r = h.string("ROWORDER").value_or("");
        std::transform(r.begin(), r.end(), r.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        return r == "TOP-DOWN";
    }();
    const size_t wu = static_cast<size_t>(w), hu = static_cast<size_t>(hh);
    const auto dest = [&](size_t i) {
        const size_t p = i / planeLen, rem = i % planeLen, x = rem % wu;
        size_t y = rem / wu;
        if (!topDown) y = hu - 1 - y;
        return (y * wu + x) * nplanes + p;
    };
    bool done = false;
    if (candidate == RasterImage::Sample::U8) {
        if (!out.allocate(static_cast<int>(w), static_cast<int>(hh), layout, RasterImage::Sample::U8)) return fail(error, "Image trop grande.");
        for (size_t i = 0; i < n; ++i) out.data[dest(i)] = static_cast<uint8_t>(physical(i).value_or(0.0));
        done = true;
    } else if (candidate == RasterImage::Sample::U16) {
        if (!out.allocate(static_cast<int>(w), static_cast<int>(hh), layout, RasterImage::Sample::U16)) return fail(error, "Image trop grande.");
        done = true;
        for (size_t i = 0; i < n && done; ++i) {
            const double v = physical(i).value_or(0.0);
            if (v < 0.0 || v > 65535.0) done = false; // valeurs signées négatives : en flottants
            else out.setU16(dest(i), static_cast<uint16_t>(v));
        }
    }
    if (!done) {
        // Jusqu'à 2 : déjà normalisées (Siril, PixInsight) ; jusqu'à 65535 : en ADU (DeepSkyStacker…) ; au-delà, le maximum
        double max = 0.0;
        for (size_t i = 0; i < n; ++i)
            if (const std::optional<double> v = physical(i)) max = std::max(max, *v);
        const double white = max <= 2.0 ? 1.0 : max <= 65535.0 ? 65535.0 : max;
        if (!rasterSizeOk(w, hh, static_cast<int64_t>(nplanes) * 4, error)) return false;
        if (!out.allocate(static_cast<int>(w), static_cast<int>(hh), layout, RasterImage::Sample::F32)) return fail(error, "Image trop grande.");
        for (size_t i = 0; i < n; ++i) out.setF32(dest(i), static_cast<float>(physical(i).value_or(0.0) / white));
    }
    appendFitsMetadata(h, text);
    out.textMetadata = std::move(text);
    if (planes > nplanes) out.warnings.push_back("Le fichier FITS a " + std::to_string(planes) + " plans : seul le premier est ouvert.");
    return true;
}

std::vector<uint8_t> encodeFits(const RasterImage& img, std::string& error)
{
    using L = RasterImage::Layout;
    if (img.layout != L::Gray && img.layout != L::Rgb) return fail(error, "FITS : gris ou RVB seulement."), std::vector<uint8_t>();
    const size_t nc = img.layout == L::Rgb ? 3 : 1;
    const int bitpix = img.sample == RasterImage::Sample::U8 ? 8 : img.sample == RasterImage::Sample::U16 ? 16 : -32;
    std::vector<uint8_t> out;
    fitsValue(out, "SIMPLE", "T");
    fitsValue(out, "BITPIX", std::to_string(bitpix));
    fitsValue(out, "NAXIS", nc == 3 ? "3" : "2");
    fitsValue(out, "NAXIS1", std::to_string(img.width));
    fitsValue(out, "NAXIS2", std::to_string(img.height));
    if (nc == 3) fitsValue(out, "NAXIS3", "3");
    if (bitpix == 16) {
        fitsValue(out, "BZERO", "32768");
        fitsValue(out, "BSCALE", "1");
    }
    fitsCard(out, "ROWORDER= 'BOTTOM-UP'");
    for (const auto& [key, value] : img.textMetadata) fitsText(out, key, value);
    fitsCard(out, "END");
    out.resize((out.size() + kBlock - 1) / kBlock * kBlock, ' ');
    // Plans séparés, ligne du bas d'abord
    const size_t wu = static_cast<size_t>(img.width), hu = static_cast<size_t>(img.height);
    for (size_t p = 0; p < nc; ++p)
        for (size_t y = 0; y < hu; ++y)
            for (size_t x = 0; x < wu; ++x) {
                const size_t i = ((hu - 1 - y) * wu + x) * nc + p;
                if (bitpix == 8) {
                    out.push_back(img.data[i]);
                } else if (bitpix == 16) {
                    const auto v = static_cast<uint16_t>(img.u16(i) ^ 0x8000); // v - 32768 en complément à deux
                    out.push_back(static_cast<uint8_t>(v >> 8));
                    out.push_back(static_cast<uint8_t>(v));
                } else {
                    // De 0 à 1 : au-delà de 2, les lecteurs prendraient des ADU et diviseraient par 65535. NaN : 0.
                    float v = img.f32(i);
                    v = std::isnan(v) ? 0.f : std::clamp(v, 0.f, 1.f);
                    uint32_t bits;
                    std::memcpy(&bits, &v, 4);
                    for (int k = 24; k >= 0; k -= 8) out.push_back(static_cast<uint8_t>(bits >> k));
                }
            }
    out.resize((out.size() + kBlock - 1) / kBlock * kBlock, 0);
    return out;
}

// ---------------------------------------------------------------- DICOM

bool decodeDicom(const std::vector<uint8_t>& b, RasterImage& out, std::string& error,
                 const std::function<bool(size_t, size_t)>& frame)
{
    if (b.size() < kPreamble || std::memcmp(b.data() + 128, "DICM", 4) != 0) return fail(error, "DICOM : ce n'est pas un fichier DICOM (pas de signature DICM).");
    // Le groupe méta est toujours en VR explicite petit-boutiste ; la syntaxe de transfert dit la suite
    const DicomSyntax meta{false, true};
    std::optional<std::string> ts;
    size_t dataStart = b.size();
    DicomCursor c{b, kPreamble, false};
    while (c.pos + 8 <= b.size()) {
        const size_t save = c.pos;
        DicomHead h;
        if (!dicomHead(c, meta, h, error)) return false;
        if (h.group != 0x0002) {
            dataStart = save;
            break;
        }
        if (h.length == kUndefined) return fail(error, "DICOM : élément méta de longueur indéfinie non pris en charge.");
        if (b.size() - c.pos < h.length) return fail(error, "DICOM : un élément méta dépasse la fin du fichier.");
        if (h.element == 0x0010) ts = dicomText(b, c.pos, h.length);
        c.pos += h.length;
    }
    DicomSyntax syn{false, false}; // sans méta : VR implicite petit-boutiste, l'ancien défaut
    const bool rle = ts && *ts == "1.2.840.10008.1.2.5";
    const bool jpeg = ts && *ts == "1.2.840.10008.1.2.4.50";
    const bool j2k = ts && (*ts == "1.2.840.10008.1.2.4.90" || *ts == "1.2.840.10008.1.2.4.91");
    const bool compressed = rle || jpeg || j2k;
    if (ts) {
        if (*ts == "1.2.840.10008.1.2") syn = {false, false};
        else if (*ts == "1.2.840.10008.1.2.1" || compressed) syn = {false, true};
        else if (*ts == "1.2.840.10008.1.2.2") syn = {true, true};
        else return fail(error, "DICOM : syntaxe de transfert " + *ts + " non prise en charge.");
    }
    struct Elem {
        size_t start, len;
    };
    std::map<std::pair<uint16_t, uint16_t>, Elem> tags;
    DicomFragments fragments;
    DicomCursor d{b, dataStart, syn.big};
    while (d.pos < b.size()) {
        DicomHead h;
        if (!dicomHead(d, syn, h, error)) return false;
        if (h.length == kUndefined) {
            if (h.group == 0x7fe0 && h.element == 0x0010) {
                if (!compressed || !fragments.read(d))
                    return fail(error, translate("core", "DICOM : fragments de pixels illisibles."));
                continue;
            }
            if (!dicomSkipUndefined(d, syn, error)) return false;
            continue;
        }
        if (b.size() - d.pos < h.length) return fail(error, "DICOM : une valeur dépasse la fin du fichier.");
        tags.emplace(std::make_pair(h.group, h.element), Elem{d.pos, h.length}); // le premier l'emporte
        d.pos += h.length;
    }
    const auto u16 = [&](uint16_t g, uint16_t e) -> std::optional<uint16_t> {
        const auto it = tags.find({g, e});
        if (it == tags.end() || it->second.len < 2) return std::nullopt;
        const uint8_t* p = &b[it->second.start];
        return syn.big ? static_cast<uint16_t>(p[0] << 8 | p[1]) : static_cast<uint16_t>(p[0] | p[1] << 8);
    };
    const std::optional<uint16_t> rowsValue = u16(0x0028, 0x0010), colsValue = u16(0x0028, 0x0011), bitsValue = u16(0x0028, 0x0100);
    if (!rowsValue) return fail(error, "DICOM : Rows (0028,0010) manque.");
    if (!colsValue) return fail(error, "DICOM : Columns (0028,0011) manque.");
    if (!bitsValue) return fail(error, "DICOM : BitsAllocated (0028,0100) manque.");
    const size_t rows = *rowsValue, cols = *colsValue, samples = u16(0x0028, 0x0002).value_or(1);
    const unsigned bits = *bitsValue, stored = u16(0x0028, 0x0101).value_or(static_cast<uint16_t>(bits));
    const unsigned high = u16(0x0028, 0x0102).value_or(static_cast<uint16_t>(stored > 0 ? stored - 1 : 0));
    if (high >= bits) return fail(error, "DICOM : HighBit est hors des bits alloués.");
    const bool isSigned = u16(0x0028, 0x0103).value_or(0) == 1;
    const unsigned planar = u16(0x0028, 0x0006).value_or(0);
    const auto pi = tags.find({0x0028, 0x0004});
    if (pi == tags.end()) return fail(error, "DICOM : PhotometricInterpretation (0028,0004) manque.");
    const std::string photometric = dicomText(b, pi->second.start, pi->second.len);
    const auto pixel = tags.find({0x7fe0, 0x0010});
    if (compressed ? fragments.parts.empty() || pixel != tags.end() : pixel == tags.end())
        return fail(error, translate("core", "DICOM : données de pixels absentes ou incompatibles avec la compression."));
    if ((bits != 8 && bits != 16) || stored < 1 || stored > 16)
        return fail(error, "DICOM : échantillons de " + std::to_string(bits) + " bits alloués et " + std::to_string(stored) + " bits gardés non pris en charge.");
    const bool mono = photometric == "MONOCHROME1" || photometric == "MONOCHROME2", rgb = photometric == "RGB";
    const bool ybr = photometric == "YBR_FULL" || (jpeg && photometric == "YBR_FULL_422");
    const bool transformed = j2k && (photometric == "YBR_RCT" || photometric == "YBR_ICT");
    if (!(mono || rgb || ybr || transformed)) return fail(error, "DICOM : interprétation photométrique " + photometric + " non prise en charge.");
    if (samples != (mono ? 1u : 3u)) return fail(error, "DICOM : " + std::to_string(samples) + " échantillons par pixel avec " + photometric + " non pris en charge.");
    if (ybr && bits != 8) return fail(error, "DICOM : " + photometric + " sur " + std::to_string(bits) + " bits non pris en charge (8 bits seulement).");
    const RasterImage::Layout layout = mono ? RasterImage::Layout::Gray : RasterImage::Layout::Rgb;
    const RasterImage::Sample sample = bits == 8 ? RasterImage::Sample::U8 : RasterImage::Sample::U16;
    if (!rasterSizeOk(static_cast<int64_t>(cols), static_cast<int64_t>(rows), RasterImage::channels(layout) * RasterImage::sampleBytes(sample), error)) return false;
    const size_t pixels = cols * rows, n = pixels * samples, bytesPer = bits == 16 ? 2 : 1;
    size_t frames = 1;
    if (const auto it = tags.find({0x0028, 0x0008}); it != tags.end()) {
        const auto text = dicomText(b, it->second.start, it->second.len);
        const auto first = text.find_first_not_of(' ');
        if (first == std::string::npos) return fail(error, translate("core", "DICOM : nombre d’images invalide."));
        const char* end = text.data() + text.size();
        const auto result = std::from_chars(text.data() + first + (text[first] == '+'), end, frames);
        if (result.ec != std::errc{} || result.ptr != end || !frames) return fail(error, translate("core", "DICOM : nombre d’images invalide."));
    }
    // Les images se suivent sans remplissage intermédiaire. Ne pas lire les balises
    // suivantes comme des pixels si la longueur de Pixel Data est insuffisante.
    const size_t frameBytes = n * bytesPer;
    if (jpeg || j2k) {
        if (jpeg && (bits != 8 || stored != 8 || high != 7 || isSigned || !fragments.indexJpeg(frames, 0xd8)))
            return fail(error, translate("core", "DICOM : paramètres ou fragments JPEG de base invalides."));
        if (j2k && (ybr || (!mono && isSigned) || high + 1 != stored || !fragments.indexJpeg(frames, 0x4f)))
            return fail(error, translate("core", "DICOM : paramètres ou fragments JPEG 2000 invalides."));
        std::vector<uint8_t> joined;
        for (size_t i = 0; i < frames; ++i) {
            const auto stream = fragments.image(i, joined);
            if (j2k) {
                const DicomJ2k format{uint32_t(cols), uint32_t(rows), uint32_t(samples), bits, stored,
                                      isSigned, photometric == "MONOCHROME1"};
                if (!decodeDicomJ2k(stream, format, out, error)) return false;
            } else {
                if (!decodeDicomJpeg(stream, int(cols), int(rows), int(samples), ybr, out))
                    return fail(error, translate("core", "DICOM : image JPEG de base illisible."));
                if (photometric == "MONOCHROME1")
                    for (uint8_t& v : out.data) v = 255 - v;
            }
            if (!frame) break;
            if (!frame(i, frames)) return false;
        }
        return true;
    }
    if (rle) {
        if (fragments.parts.size() != frames || (!fragments.first.empty() && fragments.first.size() != frames))
            return fail(error, translate("core", "DICOM : le nombre de fragments RLE ne correspond pas au nombre d’images."));
        // Deux octets au minimum par suite de 128 valeurs, par ligne et par segment.
        const size_t minimum = 64 + ((cols + 127) / 128) * 2 * rows * samples * bytesPer;
        for (const auto& fragment : fragments.parts)
            if (fragment.size() < minimum) return fail(error, translate("core", "DICOM : pixels tronqués."));
    } else if (frames > pixel->second.len / frameBytes) return fail(error, translate("core", "DICOM : pixels tronqués."));
    if (!out.allocate(static_cast<int>(cols), static_cast<int>(rows), layout, sample)) return fail(error, "Image trop grande.");
    const uint8_t* data = rle ? out.data.data() : b.data() + pixel->second.start;
    const auto sampleAt = [&](size_t p, size_t ch) -> uint32_t {
        const size_t idx = !rle && planar == 1 ? ch * pixels + p : p * samples + ch;
        if (bits == 16) {
            const uint8_t* q = data + idx * 2;
            return syn.big ? static_cast<uint32_t>(q[0] << 8 | q[1]) : static_cast<uint32_t>(q[0] | q[1] << 8);
        }
        return data[idx];
    };
    // Les bits gardés (le plus haut à HighBit), ramenés à 0..1 ; un signé est décalé d'une demi-étendue
    const double storedMax = static_cast<double>((1u << stored) - 1);
    const unsigned shift = high + 1 > stored ? high + 1 - stored : 0, mask = (1u << stored) - 1, half = 1u << (stored - 1);
    const auto norm = [&](uint32_t raw) {
        uint32_t v = (raw >> shift) & mask;
        if (isSigned) v ^= half;
        return std::clamp(static_cast<double>(v) / storedMax, 0.0, 1.0);
    };
    size_t at = 0;
    const auto push = [&](double x) {
        if (bits == 8) out.data[at++] = static_cast<uint8_t>(std::lround(x * 255.0));
        else out.setU16(at++, static_cast<uint16_t>(std::lround(x * 65535.0)));
    };
    for (size_t i = 0; i < frames; ++i) {
        if (rle && !dicomRleFrame(fragments.parts[i], cols, rows, bytesPer, samples, out.data))
            return fail(error, translate("core", "DICOM : segment RLE illisible."));
        at = 0;
        for (size_t p = 0; p < pixels; ++p) {
            if (mono) {
                const double x = norm(sampleAt(p, 0));
                push(photometric == "MONOCHROME1" ? 1.0 - x : x);
            } else if (rgb) {
                for (size_t ch = 0; ch < 3; ++ch) push(norm(sampleAt(p, ch)));
            } else {
                // YBR_FULL (8 bits) : BT.601 en pleine étendue vers RVB
                const double y = sampleAt(p, 0), cb = sampleAt(p, 1) - 128.0, cr = sampleAt(p, 2) - 128.0;
                for (double v : {y + 1.402 * cr, y - 0.344136 * cb - 0.714136 * cr, y + 1.772 * cb}) push(std::clamp(v, 0.0, 255.0) / 255.0);
            }
        }
        if (!frame) break;
        if (!frame(i, frames)) return false;
        if (!rle) data += frameBytes;
    }
    return true;
}

} // namespace img

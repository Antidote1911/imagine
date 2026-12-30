#include "variables.h"

#include "document.h"
#include "geometry.h"
#include "perspective.h"
#include "smartobject.h"
#include "textlayer.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <set>

namespace img {

const DataValue* DataSet::get(const std::string& variable) const
{
    for (const DataValue& v : values)
        if (v.variable == variable) return &v;
    return nullptr;
}

const VariableDef* Variables::def(const std::string& name) const
{
    for (const VariableDef& d : defs)
        if (d.name == name) return &d;
    return nullptr;
}

namespace {

void appendUtf8(std::string& out, char32_t c)
{
    if (c < 0x80) {
        out += static_cast<char>(c);
    } else if (c < 0x800) {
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

bool validUtf8(const uint8_t* p, size_t n)
{
    size_t i = 0;
    while (i < n) {
        const uint8_t c = p[i];
        size_t len = 0;
        char32_t cp = 0;
        if (c < 0x80) len = 1, cp = c;
        else if ((c & 0xE0) == 0xC0) len = 2, cp = c & 0x1F;
        else if ((c & 0xF0) == 0xE0) len = 3, cp = c & 0x0F;
        else if ((c & 0xF8) == 0xF0) len = 4, cp = c & 0x07;
        else return false;
        if (i + len > n) return false;
        for (size_t k = 1; k < len; ++k) {
            if ((p[i + k] & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (p[i + k] & 0x3F);
        }
        // Formes trop longues, surrogats et valeurs au-delà de U+10FFFF : invalides
        if ((len == 2 && cp < 0x80) || (len == 3 && cp < 0x800) || (len == 4 && (cp < 0x10000 || cp > 0x10FFFF)) || (cp >= 0xD800 && cp <= 0xDFFF))
            return false;
        i += len;
    }
    return true;
}

constexpr char16_t kMacRoman[128] = {
    0x00C4, 0x00C5, 0x00C7, 0x00C9, 0x00D1, 0x00D6, 0x00DC, 0x00E1, 0x00E0, 0x00E2, 0x00E4, 0x00E3, 0x00E5, 0x00E7, 0x00E9, 0x00E8,
    0x00EA, 0x00EB, 0x00ED, 0x00EC, 0x00EE, 0x00EF, 0x00F1, 0x00F3, 0x00F2, 0x00F4, 0x00F6, 0x00F5, 0x00FA, 0x00F9, 0x00FB, 0x00FC,
    0x2020, 0x00B0, 0x00A2, 0x00A3, 0x00A7, 0x2022, 0x00B6, 0x00DF, 0x00AE, 0x00A9, 0x2122, 0x00B4, 0x00A8, 0x2260, 0x00C6, 0x00D8,
    0x221E, 0x00B1, 0x2264, 0x2265, 0x00A5, 0x00B5, 0x2202, 0x2211, 0x220F, 0x03C0, 0x222B, 0x00AA, 0x00BA, 0x03A9, 0x00E6, 0x00F8,
    0x00BF, 0x00A1, 0x00AC, 0x221A, 0x0192, 0x2248, 0x2206, 0x00AB, 0x00BB, 0x2026, 0x00A0, 0x00C0, 0x00C3, 0x00D5, 0x0152, 0x0153,
    0x2013, 0x2014, 0x201C, 0x201D, 0x2018, 0x2019, 0x00F7, 0x25CA, 0x00FF, 0x0178, 0x2044, 0x20AC, 0x2039, 0x203A, 0xFB01, 0xFB02,
    0x2021, 0x00B7, 0x201A, 0x201E, 0x2030, 0x00C2, 0x00CA, 0x00C1, 0x00CB, 0x00C8, 0x00CD, 0x00CE, 0x00CF, 0x00CC, 0x00D3, 0x00D4,
    0xF8FF, 0x00D2, 0x00DA, 0x00DB, 0x00D9, 0x0131, 0x02C6, 0x02DC, 0x00AF, 0x02D8, 0x02D9, 0x02DA, 0x00B8, 0x02DD, 0x02DB, 0x02C7,
};

bool utf16(const std::vector<uint8_t>& bytes, std::string& text, std::string& error)
{
    size_t i = bytes.size() >= 2 && bytes[0] == 0xFF && bytes[1] == 0xFE ? 2 : 0;
    if ((bytes.size() - i) % 2) {
        error = "le fichier n'est pas de l'UTF-16 valide : il a un nombre impair d'octets";
        return false;
    }
    text.clear();
    for (; i < bytes.size(); i += 2) {
        char32_t u = static_cast<char32_t>(bytes[i] | (bytes[i + 1] << 8));
        if (u >= 0xD800 && u <= 0xDBFF) {
            if (i + 3 >= bytes.size()) {
                error = "le fichier n'est pas de l'UTF-16 valide";
                return false;
            }
            const char32_t lo = static_cast<char32_t>(bytes[i + 2] | (bytes[i + 3] << 8));
            if (lo < 0xDC00 || lo > 0xDFFF) {
                error = "le fichier n'est pas de l'UTF-16 valide";
                return false;
            }
            u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
            i += 2;
        } else if (u >= 0xDC00 && u <= 0xDFFF) {
            error = "le fichier n'est pas de l'UTF-16 valide";
            return false;
        }
        appendUtf8(text, u);
    }
    return true;
}

std::string latin1(const std::vector<uint8_t>& bytes)
{
    std::string s;
    for (uint8_t b : bytes) appendUtf8(s, b);
    return s;
}

// Les enregistrements logiques du CSV, sans toucher aux fins de ligne dans les champs entre guillemets
std::vector<std::string_view> csvRecords(std::string_view text)
{
    std::vector<std::string_view> out;
    size_t start = 0;
    bool quoted = false;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '"') quoted = !quoted;
        else if (text[i] == '\n' && !quoted) {
            std::string_view r = text.substr(start, i - start);
            if (!r.empty() && r.back() == '\r') r.remove_suffix(1);
            out.push_back(r);
            start = i + 1;
            quoted = false;
        }
    }
    if (start < text.size()) {
        std::string_view r = text.substr(start);
        out.push_back(r);
    }
    return out;
}

bool blank(std::string_view s)
{
    return std::all_of(s.begin(), s.end(), [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f'; });
}

// Une première cellule qui n'est pas une variable nomme la colonne des noms d'ensembles : « DataSet » (casse et espaces
// indifférents) ou rien
bool labelsNameColumn(const std::string& cell)
{
    std::string squeezed;
    for (char c : cell)
        if (!std::isspace(static_cast<unsigned char>(c))) squeezed += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return squeezed.empty() || squeezed == "dataset";
}

std::string replaceArg(std::string pattern, const std::string& value)
{
    const size_t at = pattern.find("%1");
    if (at != std::string::npos) pattern.replace(at, 2, value);
    return pattern;
}

// Caractères refusés par Windows, un pour un (Photoshop)
std::string fileChars(std::string_view s, bool keepSeparators)
{
    std::string out;
    for (char c : s) {
        switch (c) {
        case '/':
        case '\\': out += keepSeparators ? c : '_'; break;
        case '|': out += '_'; break;
        case ':':
        case '*':
        case '?': out += '-'; break;
        case '"': out += '\''; break;
        case '<': out += '('; break;
        case '>': out += ')'; break;
        default: out += static_cast<unsigned char>(c) < 0x20 || c == 0x7F ? '_' : c;
        }
    }
    return out;
}

} // namespace

std::string portableDeviceName(const std::string& name)
{
    std::string stem = name.substr(0, name.find('.'));
    while (!stem.empty() && stem.back() == ' ') stem.pop_back();
    for (char& c : stem) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    const auto port = [](std::string_view n) {
        return (n.size() == 1 && n[0] >= '1' && n[0] <= '9') || n == "\xC2\xB9" || n == "\xC2\xB2" || n == "\xC2\xB3";
    };
    const bool device = stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL" || stem == "CONIN$" || stem == "CONOUT$" ||
                        ((stem.rfind("COM", 0) == 0 || stem.rfind("LPT", 0) == 0) && port(std::string_view(stem).substr(3)));
    if (!device) return name;
    const size_t dot = name.find('.');
    return dot == std::string::npos ? name + "_" : name.substr(0, dot) + "_" + name.substr(dot);
}

namespace {

std::string lower(std::string s)
{
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// Ce en quoi deux fichiers prévus doivent différer : le chemin sans la casse, sans les points et espaces de fin de
// chaque dossier (Windows)
std::string collisionKey(const std::string& name)
{
    std::string out, seg;
    const auto flush = [&] {
        while (!seg.empty() && (seg.back() == '.' || seg.back() == ' ')) seg.pop_back();
        out += seg;
        seg.clear();
    };
    for (char c : name) {
        if (c == '/' || c == '\\') {
            flush();
            out += '/';
        } else {
            seg += c;
        }
    }
    flush();
    return lower(out);
}

// Place l'image src dans le cadre target selon la méthode et l'alignement : échelle (sx, sy) et origine (dx, dy)
void placement(const VariableDef& def, Rect target, int iw, int ih, double& sx, double& sy, int& dx, int& dy, double& sw, double& sh)
{
    const double w = std::max(1, iw), h = std::max(1, ih), tw = target.w, th = target.h;
    sx = sy = 1;
    switch (def.method) {
    case PixelMethod::Fit: sx = sy = std::min(tw / w, th / h); break;
    case PixelMethod::Fill: sx = sy = std::max(tw / w, th / h); break;
    case PixelMethod::Conform: sx = tw / w, sy = th / h; break;
    case PixelMethod::AsIs: sx = sy = 1; break;
    }
    sw = w * sx, sh = h * sy;
    const double fx = (def.align % 3) * 0.5, fy = (def.align / 3) * 0.5;
    dx = static_cast<int>(std::lround(target.x + (tw - sw) * fx));
    dy = static_cast<int>(std::lround(target.y + (th - sh) * fy));
}

} // namespace

bool decodeDataSets(const std::vector<uint8_t>& bytes, DataEncoding encoding, std::string& text, std::string& error)
{
    const auto utf8 = [&](bool strict) {
        size_t skip = bytes.size() >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF ? 3 : 0;
        if (!validUtf8(bytes.data() + skip, bytes.size() - skip)) {
            if (strict) error = "le fichier n'est pas de l'UTF-8 valide";
            return false;
        }
        text.assign(reinterpret_cast<const char*>(bytes.data()) + skip, bytes.size() - skip);
        return true;
    };
    switch (encoding) {
    case DataEncoding::Automatic:
        // L'indicateur d'ordre UTF-16 petit-boutiste n'est jamais de l'UTF-8 valide
        if (bytes.size() >= 2 && bytes[0] == 0xFF && bytes[1] == 0xFE) return utf16(bytes, text, error);
        if (!utf8(false)) text = latin1(bytes);
        return true;
    case DataEncoding::Latin1: text = latin1(bytes); return true;
    case DataEncoding::MacRoman:
        text.clear();
        for (uint8_t b : bytes) appendUtf8(text, b < 0x80 ? char32_t(b) : char32_t(kMacRoman[b - 0x80]));
        return true;
    case DataEncoding::Utf8: return utf8(true);
    case DataEncoding::Utf16: return utf16(bytes, text, error);
    case DataEncoding::Cjk: error = "le codage Natif (CJK) n'est pas encore lu"; return false;
    }
    return false;
}

std::vector<std::string> splitCsv(std::string_view line, char delim)
{
    std::vector<std::string> out;
    std::string cur;
    bool inQ = false, quoted = false;
    size_t held = 0;
    const auto field = [&] {
        std::string t = std::move(cur);
        cur.clear();
        if (!quoted) {
            const size_t a = t.find_first_not_of(' ');
            if (a == std::string::npos) return std::string();
            const size_t b = t.find_last_not_of(' ');
            return t.substr(a, b - a + 1);
        }
        return t;
    };
    for (size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (inQ) {
            if (c == '"') {
                if (i + 1 < line.size() && line[i + 1] == '"') {
                    cur += '"';
                    ++i;
                } else {
                    inQ = false;
                }
            } else {
                cur += c;
            }
        } else if (c == '"') {
            // Les espaces avant le guillemet ouvrant ne font pas partie de la valeur
            if (!quoted && std::all_of(cur.begin(), cur.end(), [](char ch) { return ch == ' '; })) cur.clear();
            cur.append(held, ' ');
            held = 0;
            inQ = quoted = true;
        } else if (c == delim) {
            out.push_back(field());
            quoted = false;
            held = 0;
        } else if (quoted && c == ' ') {
            ++held; // gardées si du texte suit, sinon retirées au séparateur ou en fin de ligne
        } else if (c == ' ' && cur.empty()) {
            // espaces devant un champ
        } else {
            cur.append(held, ' ');
            held = 0;
            cur += c;
        }
    }
    out.push_back(field());
    return out;
}

bool readDataSets(const Variables& vars, std::string_view text, const DataImportOptions& opts, std::vector<DataSet>& out, DataImportProblem& problem,
                  const std::string& numberedName)
{
    using Kind = DataImportProblem::Kind;
    out.clear();
    // Le « CSV UTF-8 » d'Excel commence par un indicateur d'ordre qui n'appartient pas à la première cellule
    if (text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
    const std::vector<std::string_view> records = csvRecords(text);
    size_t at = 0;
    while (at < records.size() && blank(records[at])) ++at;
    if (at == records.size()) {
        problem = {Kind::EmptyFile, {}, 0};
        return false;
    }
    const std::string_view headerLine = records[at++];
    // Une tabulation entre guillemets appartient à un nom : elle ne sépare rien
    const auto tabbed = [](std::string_view line) {
        bool quoted = false;
        for (const char c : line) {
            if (c == '"') quoted = !quoted;
            else if (c == '\t' && !quoted) return true;
        }
        return false;
    };
    const char delim = opts.delimiter ? opts.delimiter : tabbed(headerLine) ? '\t' : ',';
    const std::vector<std::string> header = splitCsv(headerLine, delim);
    const bool firstIsVariable = !header.empty() && vars.def(header.front());
    const bool nameOnly = !firstIsVariable && !header.empty() && labelsNameColumn(header.front());
    const size_t start = nameOnly ? 1 : 0;
    const std::vector<std::string> named(header.begin() + static_cast<std::ptrdiff_t>(std::min(start, header.size())), header.end());
    if (named.size() > vars.defs.size()) {
        problem = {Kind::TooManyNames, {}, 0};
        return false;
    }
    if (named.size() < vars.defs.size()) {
        problem = {Kind::TooFewNames, {}, 0};
        return false;
    }
    for (const std::string& n : named)
        if (!vars.def(n)) {
            problem = {Kind::UnknownName, n, 0};
            return false;
        }
    std::set<std::string> seen;
    for (const std::string& n : named)
        if (!seen.insert(n).second) {
            problem = {Kind::DuplicateName, n, 0};
            return false;
        }
    const size_t kept = opts.replace ? 0 : vars.dataSets.size();
    std::set<std::string> taken;
    if (!opts.replace)
        for (const DataSet& d : vars.dataSets) taken.insert(d.name);
    size_t row = 0;
    for (; at < records.size(); ++at) {
        const std::string_view record = records[at];
        // Une ligne d'espaces est vide, mais une qui a un séparateur est une ligne de valeurs vides
        if (blank(record) && record.find(delim) == std::string_view::npos) continue;
        const std::vector<std::string> cells = splitCsv(record, delim);
        const size_t place = ++row;
        if (cells.size() > header.size()) {
            problem = {Kind::ExtraValues, {}, place};
            return false;
        }
        if (cells.size() < header.size() || std::any_of(cells.begin() + static_cast<std::ptrdiff_t>(start), cells.end(), [](const std::string& c) { return c.empty(); })) {
            problem = {Kind::MissingValue, {}, place};
            return false;
        }
        DataSet set;
        // Un nom déjà pris, dans le document ou plus haut dans le fichier, laisse place au premier numéro libre (PhotoCraft 3ce929d8ea)
        if (opts.firstColumnNames && !cells.empty() && !blank(cells.front()) && !taken.contains(cells.front())) set.name = cells.front();
        else {
            size_t n = kept + place;
            do set.name = replaceArg(numberedName, std::to_string(n++));
            while (taken.contains(set.name) && numberedName.find("%1") != std::string::npos);
        }
        taken.insert(set.name);
        for (size_t k = 0; k < named.size(); ++k) {
            const VariableDef* def = vars.def(named[k]);
            const std::string& cell = cells[start + k];
            DataValue v;
            v.variable = named[k];
            v.kind = def->kind;
            if (def->kind == VarKind::Visibility) {
                std::string t = lower(cell);
                const size_t a = t.find_first_not_of(" \t"), b = t.find_last_not_of(" \t");
                v.visible = a != std::string::npos && t.substr(a, b - a + 1) == "true";
            } else {
                v.text = cell;
            }
            set.values.push_back(std::move(v));
        }
        out.push_back(std::move(set));
    }
    return true;
}

bool dataSetFileNames(const Variables& vars, const std::string& documentName, const DataExportNaming& naming, std::vector<std::string>& names,
                      std::pair<std::string, std::string>& collision)
{
    names.clear();
    // Un nom de document n'est pas un chemin : un séparateur, « . » ou « .. » n'y sortent pas du dossier
    std::string stem = documentName.substr(0, documentName.rfind('.') == std::string::npos ? documentName.size() : documentName.rfind('.'));
    std::string docStem;
    for (char c : stem) docStem += static_cast<unsigned char>(c) < 0x20 || std::string_view("/\\<>:\"|?*").find(c) != std::string_view::npos ? '_' : c;
    if (docStem.empty() || docStem == "." || docStem == "..") docStem = "_";
    const std::string typed = fileChars(naming.pattern, true);
    const std::string extension = naming.upperExtension ? "PSD" : "psd";
    const size_t width = std::to_string(vars.dataSets.size()).size();
    std::map<std::string, std::string> claimed;
    for (size_t n = 0; n < vars.dataSets.size(); ++n) {
        const DataSet& set = vars.dataSets[n];
        std::string safe = fileChars(set.name, false);
        if (std::all_of(safe.begin(), safe.end(), [](char c) { return c == '.' || c == ' '; })) safe = "_";
        char index[32];
        std::snprintf(index, sizeof index, "%03zu", n + 1);
        const std::string number = std::to_string(n + 1);
        const std::string padded = std::string(width > number.size() ? width - number.size() : 0, '0') + number;
        const std::pair<std::string_view, std::string> tokens[] = {
            {"{name}", safe}, {"{index}", index}, {"{number}", number}, {"{paddedNumber}", padded}, {"{document}", docStem}};
        // Un seul passage : un jeton dans une valeur insérée n'est pas développé de nouveau
        std::string out;
        for (size_t i = 0; i < typed.size();) {
            bool hit = false;
            for (const auto& [token, value] : tokens)
                if (typed.compare(i, token.size(), token) == 0) {
                    out += value;
                    i += token.size();
                    hit = true;
                    break;
                }
            if (!hit) out += typed[i++];
        }
        if (naming.unix) std::replace(out.begin(), out.end(), ' ', '-');
        out += "." + extension;
        // Chaque dossier que le modèle crée est vérifié aussi
        std::string name, part;
        for (char c : out) {
            if (c == '/' || c == '\\') {
                name += portableDeviceName(part) + c;
                part.clear();
            } else {
                part += c;
            }
        }
        name += portableDeviceName(part);
        const auto [it, fresh] = claimed.emplace(collisionKey(name), set.name);
        if (!fresh) {
            collision = {it->second, set.name};
            return false;
        }
        names.push_back(name);
    }
    return true;
}

ApplyResult applyDataSet(Document& doc, const Variables& vars, const DataSet& set, const ImageLoader& load, std::vector<int>& textChanged,
                         std::string& path)
{
    textChanged.clear();
    const auto layerOf = [&](uint64_t uid) -> int {
        for (int i = 0; i < doc.layerCount(); ++i)
            if (doc.layer(i).uid == uid) return i;
        return -1;
    };
    // Une variable répétée dans un fichier : sa première valeur, celle que montre la boîte, est la seule appliquée
    // Un texte remplacé sur un calque verrouillé (Tout verrouiller) : rien de l'ensemble ne s'applique
    for (const DataValue& v : set.values) {
        const VariableDef* def = vars.def(v.variable);
        if (!def || set.get(v.variable) != &v || def->kind != VarKind::Text || v.kind != VarKind::Text) continue;
        const int i = layerOf(def->layer);
        if (i >= 0 && doc.layer(i).text && (doc.layer(i).locks & LockAll)) return ApplyResult::LockedText;
    }
    // Les images d'abord : un fichier qui manque ou ne se lit pas n'applique rien
    std::map<std::string, std::shared_ptr<const Document>> images;
    for (const DataValue& v : set.values) {
        const VariableDef* def = vars.def(v.variable);
        if (!def || set.get(v.variable) != &v || def->kind != VarKind::Pixels || v.kind != VarKind::Pixels) continue;
        const int i = layerOf(def->layer);
        if (i < 0) continue;
        if (doc.layer(i).fill || doc.layer(i).shape) {
            path = doc.layer(i).name;
            return ApplyResult::NoPixels;
        }
        if (images.count(v.text)) continue;
        LoadedImage got = load ? load(v.text) : LoadedImage{nullptr, true, {}};
        if (!got.doc) {
            path = v.text;
            return got.missing ? ApplyResult::MissingFile : ApplyResult::BadFile;
        }
        images[v.text] = got.doc;
    }
    for (const DataValue& v : set.values) {
        const VariableDef* def = vars.def(v.variable);
        if (!def || set.get(v.variable) != &v || def->kind != v.kind) continue; // une valeur d'un autre type que la variable : ignorée
        const int i = layerOf(def->layer);
        if (i < 0) continue;
        Layer& l = doc.layer(i);
        switch (def->kind) {
        case VarKind::Visibility: l.visible = v.visible; break;
        case VarKind::Text:
            if (l.text) {
                // Le nouveau texte prend le style du premier caractère qu'il remplace et les réglages de son paragraphe, sur toute sa
                // longueur (Photoshop ; PhotoCraft #2742)
                TextContent t = *l.text;
                const TextContent::List list = t.listAt(0);
                t.text = v.text;
                t.runs.clear();
                t.paras.clear();
                t.lists.clear();
                if (list != TextContent::List::None)
                    for (size_t i = 0, count = t.paragraphAt(t.text.size()) + 1; i < count; ++i) t.setList(i, list);
                l.text = std::make_shared<const TextContent>(std::move(t));
                textChanged.push_back(i);
            }
            break;
        case VarKind::Pixels: {
            const bool raster = l.hasPixels() && !l.text && !l.smart && !l.shape && !l.frame;
            if (!raster && !l.smart) break;
            const std::shared_ptr<const Document>& src = images[v.text];
            Rect target = contentBounds(l);
            if (target.empty()) target = doc.bounds();
            if (target.empty()) break;
            double sx, sy, sw, sh;
            int dx, dy;
            placement(*def, target, src->width(), src->height(), sx, sy, dx, dy, sw, sh);
            const std::string name = v.text.substr(v.text.find_last_of("/\\") == std::string::npos ? 0 : v.text.find_last_of("/\\") + 1);
            // L'image redimensionnée, posée à sa place ; écrêtée au cadre du calque avec Écrêter
            const auto scaledPlane = [&] {
                Document scaled(src->width(), src->height());
                scaled.layer(scaled.addLayer("")).pixels = flattenedFor(*src, nullptr);
                const int w = std::max(1, static_cast<int>(std::lround(sw))), h = std::max(1, static_cast<int>(std::lround(sh)));
                if (w != src->width() || h != src->height()) resizeDocument(scaled, w, h, Resample::Bicubic);
                Plane p;
                p.pixels = scaled.layer(0).pixels;
                p.x = dx + scaled.layer(0).x;
                p.y = dy + scaled.layer(0).y;
                if (def->clip) p.pixels.clip(target.translated(-p.x, -p.y));
                return p;
            };
            if (raster) {
                const Plane p = scaledPlane();
                l.pixels = p.pixels;
                l.x = p.x;
                l.y = p.y;
            } else {
                // Objet dynamique : l'image devient son contenu, placée où iraient les pixels d'un calque ; écrêtée par
                // le cadre, ses pixels coupés
                auto sm = std::make_shared<SmartObject>(*l.smart);
                sm->contentsId = newContentsId();
                sm->linkedPath.clear();
                sm->raw.reset();
                const Rect image{dx, dy, static_cast<int>(std::ceil(sw)), static_cast<int>(std::ceil(sh))};
                if (!def->clip || target.intersected(image) == image) {
                    sm->contents = src;
                    sm->fileName = name;
                    Homography h;
                    h.m = {sx, 0, static_cast<double>(dx), 0, sy, static_cast<double>(dy), 0, 0, 1};
                    sm->steps = {h};
                } else {
                    const Plane p = scaledPlane();
                    Rect visible = p.pixels.bounds().translated(p.x, p.y).intersected(target);
                    if (visible.empty()) visible = target;
                    Document contents(visible.w, visible.h);
                    contents.color = src->color;
                    Layer& px = contents.layer(contents.addLayer(name.substr(0, name.rfind('.'))));
                    px.pixels = p.pixels;
                    px.x = p.x - visible.x;
                    px.y = p.y - visible.y;
                    sm->contents = std::make_shared<const Document>(std::move(contents));
                    sm->fileName = name.substr(0, name.rfind('.')) + ".imagine";
                    Homography h;
                    h.m = {1, 0, static_cast<double>(visible.x), 0, 1, static_cast<double>(visible.y), 0, 0, 1};
                    sm->steps = {h};
                }
                sm->originX = l.x, sm->originY = l.y;
                l.smart = sm;
                renderSmartObject(l);
            }
            break;
        }
        }
    }
    return ApplyResult::Applied;
}

void dropValues(Variables& vars, const std::vector<std::string>& names)
{
    for (DataSet& set : vars.dataSets)
        std::erase_if(set.values, [&](const DataValue& v) { return std::ranges::find(names, v.variable) != names.end() && !vars.def(v.variable); });
}

std::vector<uint64_t> boundLayers(const Document& doc)
{
    std::vector<uint64_t> bound;
    for (const VariableDef& d : doc.variables.defs)
        if (std::ranges::any_of(doc.layers(), [&](const Layer& l) { return l.uid == d.layer; })) bound.push_back(d.layer);
    return bound;
}

void dropUnbound(Document& doc, const std::vector<uint64_t>& bound)
{
    std::vector<std::string> gone;
    for (const VariableDef& d : doc.variables.defs)
        if (std::ranges::find(bound, d.layer) != bound.end() && std::ranges::none_of(doc.layers(), [&](const Layer& l) { return l.uid == d.layer; }))
            gone.push_back(d.name);
    if (gone.empty()) return;
    std::erase_if(doc.variables.defs, [&](const VariableDef& d) { return std::ranges::find(gone, d.name) != gone.end(); });
    dropValues(doc.variables, gone);
}

} // namespace img

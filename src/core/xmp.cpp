#include "xmp.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <vector>

namespace img {

namespace {

constexpr std::string_view kRdf = "http://www.w3.org/1999/02/22-rdf-syntax-ns#";
constexpr const char* kEmptyPacket = "<?xpacket begin=\"\xEF\xBB\xBF\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>\n<x:xmpmeta xmlns:x=\"adobe:ns:meta/\">\n"
                                     " <rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">\n </rdf:RDF>\n</x:xmpmeta>\n<?xpacket end=\"w\"?>";
constexpr auto npos = std::string_view::npos;

bool space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
bool blank(std::string_view s) { return std::ranges::all_of(s, space); }
std::string_view trimmed(std::string_view s)
{
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return s;
}

std::string escaped(std::string_view s)
{
    std::string out;
    for (char c : s) switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        default: out += c;
        }
    return out;
}

void appendUtf8(std::string& out, uint32_t c)
{
    if (c < 0x80) out += static_cast<char>(c);
    else if (c < 0x800) out += {static_cast<char>(0xC0 | c >> 6), static_cast<char>(0x80 | (c & 63))};
    else if (c < 0x10000) out += {static_cast<char>(0xE0 | c >> 12), static_cast<char>(0x80 | (c >> 6 & 63)), static_cast<char>(0x80 | (c & 63))};
    else out += {static_cast<char>(0xF0 | c >> 18), static_cast<char>(0x80 | (c >> 12 & 63)), static_cast<char>(0x80 | (c >> 6 & 63)), static_cast<char>(0x80 | (c & 63))};
}

// Le caractère que nomme « #65 » ou « #x41 »
std::optional<uint32_t> reference(std::string_view name)
{
    if (!name.starts_with('#')) return std::nullopt;
    name.remove_prefix(1);
    const bool hex = name.starts_with('x') || name.starts_with('X');
    if (hex) name.remove_prefix(1);
    if (name.empty() || name.size() > 10) return std::nullopt;
    uint64_t v = 0;
    for (char c : name) {
        const int d = c >= '0' && c <= '9' ? c - '0' : hex && c >= 'a' && c <= 'f' ? c - 'a' + 10 : hex && c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) return std::nullopt;
        v = v * (hex ? 16 : 10) + static_cast<uint64_t>(d);
    }
    if (v > 0x10FFFF || (v >= 0xD800 && v < 0xE000)) return std::nullopt;
    return static_cast<uint32_t>(v);
}

std::string unescaped(std::string_view s)
{
    std::string out;
    for (size_t at = 0; at < s.size();) {
        const size_t end = s[at] == '&' ? s.substr(at, 13).find(';') : npos;
        std::optional<uint32_t> c;
        if (end != npos) {
            const std::string_view name = s.substr(at + 1, end - 1);
            c = name == "lt" ? '<' : name == "gt" ? '>' : name == "quot" ? '"' : name == "apos" ? '\'' : name == "amp" ? '&' : reference(name);
        }
        if (c) appendUtf8(out, *c), at += end + 1;
        else out += s[at++];
    }
    return out;
}

// La fin d'un commentaire, d'une section CDATA, d'une instruction ou d'une déclaration qui commence en at ; at si rien
size_t skipped(std::string_view x, size_t at)
{
    const std::string_view rest = x.substr(at);
    for (const auto& [open, close] : {std::pair<std::string_view, std::string_view>{"<!--", "-->"}, {"<![CDATA[", "]]>"}, {"<?", "?>"}, {"<!", ">"}})
        if (rest.starts_with(open)) {
            const size_t end = rest.find(close, open.size());
            return end == npos ? x.size() : at + end + close.size();
        }
    return at;
}

struct Span {
    size_t from = 0, to = 0;     // ce que la réécriture ôte
    size_t inner = 0, end = 0;   // la valeur
    std::string_view value(std::string_view x) const { return x.substr(inner, end - inner); }
};

// L'élément <tag …>…</tag>, le premier. Une section CDATA peut citer la même balise : ce n'est pas elle
std::optional<Span> findElement(std::string_view x, std::string_view tag)
{
    const std::string open = "<" + std::string(tag), close = "</" + std::string(tag) + ">";
    if (x.find(open) == npos) return std::nullopt;
    std::vector<std::pair<size_t, size_t>> cdata;
    if (x.find("<![CDATA[") != npos)
        for (size_t at = 0; (at = x.find('<', at)) != npos;) {
            const size_t end = skipped(x, at);
            if (x.substr(at).starts_with("<![CDATA[")) cdata.emplace_back(at, end);
            at = std::max(end, at + 1);
        }
    const auto find = [&](std::string_view token, size_t from) {
        for (size_t at; (at = x.find(token, from)) != npos;) {
            const auto in = std::ranges::upper_bound(cdata, at, {}, [](const auto& c) { return c.second; });
            if (in == cdata.end() || at < in->first) return at;
            from = in->second;
        }
        return npos;
    };
    for (size_t at = 0; (at = find(open, at)) != npos; at += open.size()) {
        const size_t next = at + open.size();
        if (next >= x.size() || !(x[next] == '>' || x[next] == '/' || space(x[next]))) continue;
        const size_t gt = x.find('>', at);
        if (gt == npos) return std::nullopt;
        if (x[gt - 1] == '/') return Span{at, gt + 1, gt + 1, gt + 1};
        const size_t end = find(close, gt);
        if (end == npos) return std::nullopt;
        return Span{at, end + close.size(), gt + 1, end};
    }
    return std::nullopt;
}

// Attribut prop = "…", entre l'une ou l'autre des apostrophes. Seuls comptent les noms écrits dans une balise ; le blanc qui
// précède le nom part avec lui. instructions : ignorer aussi ce qui est dans <?…?>
std::optional<Span> findAttribute(std::string_view x, std::string_view prop, bool instructions = false)
{
    if (x.find(prop) == npos) return std::nullopt;
    const auto value = [&](size_t at) -> std::optional<Span> {
        if (!x.substr(at).starts_with(prop)) return std::nullopt;
        const auto skip = [&](size_t& p) { while (p < x.size() && space(x[p])) ++p; };
        size_t p = at + prop.size();
        skip(p);
        if (p >= x.size() || x[p] != '=') return std::nullopt;
        skip(++p);
        if (p >= x.size() || (x[p] != '"' && x[p] != '\'')) return std::nullopt;
        const size_t end = x.find(x[p], p + 1);
        return end == npos ? std::nullopt : std::optional(Span{at - 1, end + 1, p + 1, end});
    };
    bool tag = false;
    char quote = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        const char c = x[i];
        if (quote) {
            if (c == quote) quote = 0;
        } else if (!tag) {
            if (c != '<') continue;
            const std::string_view rest = x.substr(i);
            if (rest.starts_with("<!--") || rest.starts_with("<![CDATA[") || (instructions && rest.starts_with("<?"))) i = skipped(x, i) - 1;
            else tag = true;
        } else if (c == '>') tag = false;
        else if (c == '"' || c == '\'') quote = c;
        else if (space(c))
            if (const auto found = value(i + 1)) return found;
    }
    return std::nullopt;
}

// Les rdf:li d'une liste, sinon le texte de l'élément
std::vector<std::string> values(std::string_view inner)
{
    std::vector<std::string> out;
    std::string_view rest = inner;
    while (const auto li = findElement(rest, "rdf:li")) {
        out.push_back(unescaped(trimmed(li->value(rest))));
        rest.remove_prefix(li->to);
    }
    if (out.empty() && inner.find('<') == npos && !blank(inner)) out.push_back(unescaped(trimmed(inner)));
    return out;
}

struct Declaration {
    std::string prefix; // vide : l'espace de noms par défaut
    bool rdf = false;
    size_t next = 0;
};

std::optional<Declaration> declaration(std::string_view x, size_t at)
{
    size_t p = at + 5; // xmlns
    Declaration d;
    if (p < x.size() && x[p] == ':') {
        const size_t from = ++p;
        while (p < x.size() && (static_cast<unsigned char>(x[p]) >= 0x80 || std::isalnum(static_cast<unsigned char>(x[p])) || x[p] == '.' || x[p] == '-' || x[p] == '_')) ++p;
        if (p == from) return std::nullopt;
        d.prefix = x.substr(from, p - from);
    }
    const auto skip = [&] { while (p < x.size() && space(x[p])) ++p; };
    skip();
    if (p >= x.size() || x[p] != '=') return std::nullopt;
    ++p;
    skip();
    if (p >= x.size() || (x[p] != '"' && x[p] != '\'')) return std::nullopt;
    const size_t end = x.find(x[p], p + 1);
    if (end == npos) return std::nullopt;
    const std::string_view uri = x.substr(p + 1, end - p - 1);
    d.rdf = uri == kRdf || (uri.find("&#") != npos && unescaped(uri) == kRdf);
    d.next = end + 1;
    return d;
}

struct RdfEnd {
    size_t at = 0;
    bool bound = false; // « rdf » nomme bien l'espace RDF à cet endroit
};

// La dernière balise fermante de l'élément RDF, quel que soit son préfixe
std::optional<RdfEnd> rdfEnd(std::string_view x)
{
    std::vector<std::vector<std::string>> scopes; // les préfixes que déclare chaque élément ouvert
    std::map<std::string, std::vector<bool>, std::less<>> bindings;
    const auto isRdf = [&](std::string_view name) {
        const size_t colon = name.find(':');
        if (name.substr(colon == npos ? 0 : colon + 1) != "RDF") return false;
        const auto it = bindings.find(colon == npos ? std::string_view() : name.substr(0, colon));
        return it != bindings.end() && !it->second.empty() && it->second.back();
    };
    std::optional<RdfEnd> found;
    for (size_t i = 0; (i = x.find('<', i)) != npos;) {
        if (const size_t end = skipped(x, i); end != i) {
            i = end;
            continue;
        }
        const bool closing = x.substr(i).starts_with("</");
        const size_t from = i + (closing ? 2 : 1);
        size_t p = from;
        while (p < x.size() && !space(x[p]) && x[p] != '>' && (closing || x[p] != '/')) ++p;
        const std::string_view name = x.substr(from, p - from);
        if (closing) {
            size_t q = p;
            while (q < x.size() && space(x[q])) ++q;
            if (q >= x.size() || x[q] != '>') {
                i = std::max(p, i + 2);
                continue;
            }
            if (isRdf(name)) found = RdfEnd{i, isRdf("rdf:RDF")};
            if (!scopes.empty()) {
                for (const std::string& prefix : scopes.back()) bindings[prefix].pop_back();
                scopes.pop_back();
            }
            i = q + 1;
            continue;
        }
        if (name.empty()) {
            ++i;
            continue;
        }
        std::vector<Declaration> declared;
        char quote = 0;
        bool closed = false, alone = false;
        while (p < x.size()) {
            const char c = x[p];
            if (quote) {
                if (c == quote) quote = 0;
            } else if (c == '"' || c == '\'') quote = c;
            else if (c == '>') {
                alone = x[p - 1] == '/';
                closed = true;
                ++p;
                break;
            } else if (space(x[p - 1]) && x.substr(p).starts_with("xmlns"))
                if (auto d = declaration(x, p)) {
                    p = d->next;
                    declared.push_back(std::move(*d));
                    continue;
                }
            ++p;
        }
        if (!closed) break;
        if (!alone) {
            scopes.emplace_back();
            for (const Declaration& d : declared) {
                bindings[d.prefix].push_back(d.rdf);
                scopes.back().push_back(d.prefix);
            }
        }
        i = p;
    }
    return found;
}

std::string joined(const std::vector<std::string>& list)
{
    std::string out;
    for (const std::string& s : list) out += (out.empty() ? "" : "; ") + s;
    return out;
}

std::vector<std::string> split(const std::string& text)
{
    std::vector<std::string> out;
    for (size_t from = 0; from <= text.size();) {
        const size_t end = std::min(text.find_first_of(";,", from), text.size());
        if (const auto s = trimmed(std::string_view(text).substr(from, end - from)); !s.empty()) out.emplace_back(s);
        from = end + 1;
    }
    return out;
}

struct Field {
    std::string Document::FileInfo::* value;
    const char* property;
    const char* kind; // Alt, Seq, Bag, ou simple
};
constexpr Field kFields[] = {
    {&Document::FileInfo::title, "dc:title", "Alt"},          {&Document::FileInfo::author, "dc:creator", "Seq"},
    {&Document::FileInfo::description, "dc:description", "Alt"}, {&Document::FileInfo::keywords, "dc:subject", "Bag"},
    {&Document::FileInfo::copyright, "dc:rights", "Alt"},     {&Document::FileInfo::authorTitle, "photoshop:AuthorsPosition", ""},
};
constexpr const char* kMarked = "xmpRights:Marked";
constexpr const char* kStatement = "xmpRights:WebStatement";

std::optional<double> number(const std::string& xmp, std::string_view property)
{
    const auto text = xmpValue(xmp, property);
    if (!text) return std::nullopt;
    char* end = nullptr;
    const double a = std::strtod(text->c_str(), &end);
    if (end == text->c_str()) return std::nullopt;
    if (*end != '/') return *end ? std::nullopt : std::optional(a);
    const double b = std::strtod(end + 1, &end);
    return *end || b == 0 ? std::nullopt : std::optional(a / b);
}

void replaceValue(std::string& xmp, std::string_view property, const std::string& value)
{
    const auto element = findElement(xmp, property);
    if (element && element->end > element->inner && element->value(xmp).find('<') == npos) xmp.replace(element->inner, element->end - element->inner, value);
    if (const auto a = findAttribute(xmp, property, true)) xmp.replace(a->inner, a->end - a->inner, value);
}

} // namespace

std::optional<std::string> xmpValue(const std::string& xmp, std::string_view property)
{
    std::string v;
    if (const auto e = findElement(xmp, property)) {
        const auto list = values(e->value(xmp));
        if (!list.empty()) v = list.front();
    } else if (const auto a = findAttribute(xmp, property, true)) v = unescaped(a->value(xmp));
    v = trimmed(v);
    return v.empty() ? std::nullopt : std::optional(v);
}

Density xmpDensity(const std::string& xmp)
{
    const double unit = number(xmp, "tiff:ResolutionUnit").value_or(2), scale = unit == 3 ? 2.54 : unit == 2 ? 1 : 0;
    return checkedDensity(number(xmp, "tiff:XResolution").value_or(0) * scale, number(xmp, "tiff:YResolution").value_or(0) * scale);
}

Document::FileInfo readFileInfo(const std::string& xmp)
{
    Document::FileInfo f;
    const auto simple = [&](const char* property) -> std::string {
        if (const auto e = findElement(xmp, property)) return std::string(trimmed(e->value(xmp)));
        if (const auto a = findAttribute(xmp, property)) return std::string(a->value(xmp));
        return {};
    };
    for (const Field& field : kFields) {
        std::vector<std::string> list;
        if (const auto e = findElement(xmp, field.property)) list = values(e->value(xmp));
        else if (const auto a = findAttribute(xmp, field.property)) list = {unescaped(a->value(xmp))};
        const bool many = field.kind[0] == 'S' || field.kind[0] == 'B';
        if (!list.empty()) f.*field.value = many ? joined(list) : list.front();
    }
    const std::string marked = simple(kMarked);
    f.copyrightStatus = marked == "True" ? 1 : marked == "False" ? 2 : 0;
    f.copyrightUrl = unescaped(simple(kStatement));
    return f;
}

std::string writeFileInfo(const std::string& xmp, const Document::FileInfo& info)
{
    const Document::FileInfo now = readFileInfo(xmp);
    std::string x = rdfEnd(xmp) ? xmp : kEmptyPacket;
    const auto remove = [&](const char* property) {
        while (const auto e = findElement(x, property)) x.erase(e->from, e->to - e->from);
        while (const auto a = findAttribute(x, property)) x.erase(a->from, a->to - a->from);
    };
    std::string body;
    const auto put = [&](const std::string& property, const std::string& value) { body += "   <" + property + ">" + value + "</" + property + ">\n"; };
    for (const Field& field : kFields) {
        const std::string& v = info.*field.value;
        const std::string kind = field.kind;
        if (v == now.*field.value) continue;
        remove(field.property);
        const auto list = kind == "Bag" || kind == "Seq" ? split(v) : v.empty() ? std::vector<std::string>() : std::vector<std::string>{v};
        if (list.empty()) continue;
        if (kind.empty()) {
            put(field.property, escaped(v));
            continue;
        }
        std::string items;
        for (const std::string& s : list) items += (kind == "Alt" ? "<rdf:li xml:lang=\"x-default\">" : "<rdf:li>") + escaped(s) + "</rdf:li>";
        put(field.property, "<rdf:" + kind + ">" + items + "</rdf:" + kind + ">");
    }
    if (info.copyrightStatus != now.copyrightStatus) {
        remove(kMarked);
        if (info.copyrightStatus) put(kMarked, info.copyrightStatus == 1 ? "True" : "False");
    }
    if (info.copyrightUrl != now.copyrightUrl) {
        remove(kStatement);
        if (!info.copyrightUrl.empty()) put(kStatement, escaped(info.copyrightUrl));
    }
    if (body.empty()) return x;
    const auto end = rdfEnd(x);
    x.insert(end ? end->at : x.size(), "  <rdf:Description rdf:about=\"\"" + (end && end->bound ? std::string() : " xmlns:rdf=\"" + std::string(kRdf) + "\"") +
                                           " xmlns:dc=\"http://purl.org/dc/elements/1.1/\" xmlns:photoshop=\"http://ns.adobe.com/photoshop/1.0/\""
                                           " xmlns:xmpRights=\"http://ns.adobe.com/xap/1.0/rights/\">\n" + body + "  </rdf:Description>\n ");
    return x;
}

std::string fileInfoPreview(const std::string& xmp, const Document::FileInfo& info)
{
    if (!blank(xmp) && !rdfEnd(xmp) && readFileInfo(xmp) == info) return xmp;
    return writeFileInfo(xmp, info);
}

std::string documentXmp(const Document& doc)
{
    if (doc.xmp.empty() && doc.info.empty()) return {};
    std::string x = readFileInfo(doc.xmp) == doc.info ? doc.xmp : writeFileInfo(doc.xmp, doc.info);
    // Les pixels sont écrits comme on les voit : aucun lecteur ne doit les tourner encore, ni lire une ancienne résolution
    if (const auto o = xmpValue(x, "tiff:Orientation"); o && *o != "1") replaceValue(x, "tiff:Orientation", "1");
    const auto h = number(x, "tiff:XResolution"), v = number(x, "tiff:YResolution");
    if ((h || v) && std::isfinite(doc.resolution) && doc.resolution > 0) {
        const double scale = number(x, "tiff:ResolutionUnit").value_or(2) == 3 ? 2.54 : 1;
        const auto same = [&](const std::optional<double>& r) { return r && std::abs(*r * scale - doc.resolution) < 1e-3; };
        if (!same(h) || !same(v)) {
            const bool whole = doc.resolution == std::round(doc.resolution);
            const std::string text = std::to_string(std::llround(doc.resolution * (whole ? 1 : 10000))) + (whole ? "/1" : "/10000");
            replaceValue(x, "tiff:XResolution", text);
            replaceValue(x, "tiff:YResolution", text);
            replaceValue(x, "tiff:ResolutionUnit", "2");
        }
    }
    return x;
}

std::string xmpWithDescription(std::string xmp, const std::string& description)
{
    if (blank(xmp)) xmp = kEmptyPacket;
    if (const auto end = rdfEnd(xmp)) xmp.insert(end->at, description);
    return xmp;
}

std::string xmpEscaped(std::string_view text) { return escaped(text); }

std::string startingXmp(const Document& doc, const std::string& creator, const std::string& now)
{
    std::string p = "<xmp:CreatorTool>" + escaped(creator) + "</xmp:CreatorTool>";
    for (const char* date : {"xmp:CreateDate", "xmp:ModifyDate", "xmp:MetadataDate"}) p += std::string("<") + date + ">" + now + "</" + date + ">";
    p += "<dc:format>image/vnd.adobe.photoshop</dc:format>";
    // Les valeurs des autres modes ne sont pas connues, et un document sans profil le reste
    if (doc.color.format.mode == ColorMode::Rgb) p += "<photoshop:ColorMode>3</photoshop:ColorMode>";
    if (doc.color.profile) p += "<photoshop:ICCProfile>" + escaped(doc.color.profile->description()) + "</photoshop:ICCProfile>";
    return "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"" + std::string(kRdf) +
           "\"><rdf:Description rdf:about=\"\" xmlns:xmp=\"http://ns.adobe.com/xap/1.0/\" xmlns:dc=\"http://purl.org/dc/elements/1.1/\""
           " xmlns:photoshop=\"http://ns.adobe.com/photoshop/1.0/\">" + p + "</rdf:Description></rdf:RDF></x:xmpmeta>";
}

std::string flatXmp(std::string xmp)
{
    for (const std::string name : {":DocumentAncestors", ":TextLayers"})
        for (size_t at = 0; (at = xmp.find(name, at)) != std::string::npos;) {
            size_t open = at;
            while (open > 0 && (std::isalnum(static_cast<unsigned char>(xmp[open - 1])) || xmp[open - 1] == '_' || xmp[open - 1] == '-' || xmp[open - 1] == '.')) --open;
            const size_t after = at + name.size();
            if (open == at || open == 0 || xmp[open - 1] != '<' || after >= xmp.size() || !(xmp[after] == '>' || xmp[after] == '/' || space(xmp[after]))) {
                at = after;
                continue;
            }
            const size_t gt = xmp.find('>', after);
            if (gt == std::string::npos) break;
            size_t end = gt + 1;
            if (xmp[gt - 1] != '/') {
                const std::string close = "</" + xmp.substr(open, after - open) + ">";
                end = xmp.find(close, after);
                if (end == std::string::npos) break;
                end += close.size();
            }
            xmp.erase(open - 1, end - open + 1);
            at = open - 1;
        }
    return xmp;
}

// ---------------------------------------------------------------- Données brutes

namespace {

// Les caractères XML : tous les codes sauf les commandes et U+FFFE, U+FFFF
bool xmlText(std::string_view s)
{
    for (size_t i = 0; i < s.size(); ++i) {
        const auto c = static_cast<unsigned char>(s[i]);
        if (c < 0x20 && c != '\t' && c != '\n' && c != '\r') return false;
        if (c == 0xEF && s.substr(i, 2) == "\xEF\xBF" && i + 2 < s.size() && static_cast<unsigned char>(s[i + 2]) >= 0xBE) return false;
    }
    return true;
}

bool xmlName(std::string_view s)
{
    if (s.empty()) return false;
    static constexpr std::pair<uint32_t, uint32_t> kStart[] = {
        {':', ':'}, {'_', '_'}, {'A', 'Z'}, {'a', 'z'}, {0xC0, 0xD6}, {0xD8, 0xF6}, {0xF8, 0x2FF}, {0x370, 0x37D}, {0x37F, 0x1FFF}, {0x200C, 0x200D},
        {0x2070, 0x218F}, {0x2C00, 0x2FEF}, {0x3001, 0xD7FF}, {0xF900, 0xFDCF}, {0xFDF0, 0xFFFD}, {0x10000, 0xEFFFF}};
    static constexpr std::pair<uint32_t, uint32_t> kMore[] = {{'-', '.'}, {'0', '9'}, {0xB7, 0xB7}, {0x300, 0x36F}, {0x203F, 0x2040}};
    const auto in = [](const auto& table, uint32_t c) { return std::ranges::any_of(table, [c](const auto& r) { return c >= r.first && c <= r.second; }); };
    for (size_t i = 0; i < s.size();) {
        const auto b = static_cast<unsigned char>(s[i]);
        const size_t n = b < 0x80 ? 1 : b >= 0xF0 ? 4 : b >= 0xE0 ? 3 : b >= 0xC0 ? 2 : 0;
        if (!n || i + n > s.size()) return false;
        uint32_t c = n == 1 ? b : b & (0xFFu >> (n + 1));
        for (size_t k = 1; k < n; ++k) c = c << 6 | (static_cast<unsigned char>(s[i + k]) & 63);
        if (!in(kStart, c) && (i == 0 || !in(kMore, c))) return false;
        i += n;
    }
    return true;
}

// Chaque « & » commence une des cinq entités ou un renvoi à un caractère XML
bool references(std::string_view s)
{
    for (size_t at = 0; (at = s.find('&', at)) != npos; ++at) {
        const size_t end = s.find(';', at);
        if (end == npos) return false;
        const std::string_view name = s.substr(at + 1, end - at - 1);
        if (name == "amp" || name == "lt" || name == "gt" || name == "apos" || name == "quot") continue;
        const auto c = name.starts_with("#X") ? std::nullopt : reference(name);
        if (!c || !(*c == 9 || *c == 10 || *c == 13 || (*c >= 0x20 && *c != 0xFFFE && *c != 0xFFFF))) return false;
    }
    return true;
}

// <nom a="…" b='…'> : attributs séparés par un blanc, chacun une seule fois, sans « < » dans une valeur
bool startTag(std::string_view tag)
{
    tag = tag.substr(1, tag.size() - 2);
    if (tag.ends_with('/')) tag.remove_suffix(1);
    const auto name = [&tag] {
        const size_t n = std::min(tag.find_first_of(" \t\r\n=\"'<>/"), tag.size());
        const std::string_view s = tag.substr(0, n);
        tag.remove_prefix(n);
        return s;
    };
    const auto skip = [&tag] {
        const size_t before = tag.size();
        while (!tag.empty() && space(tag.front())) tag.remove_prefix(1);
        return tag.size() != before;
    };
    if (!xmlName(name())) return false;
    std::vector<std::string_view> names;
    for (;;) {
        const bool spaced = skip();
        if (tag.empty()) return true;
        const std::string_view n = spaced ? name() : std::string_view();
        if (!xmlName(n) || std::ranges::find(names, n) != names.end()) return false;
        names.push_back(n);
        skip();
        if (!tag.starts_with('=')) return false;
        tag.remove_prefix(1);
        skip();
        if (tag.empty() || (tag[0] != '"' && tag[0] != '\'')) return false;
        const size_t end = tag.find(tag[0], 1);
        if (end == npos || tag.substr(1, end - 1).find('<') != npos || !references(tag.substr(1, end - 1))) return false;
        tag.remove_prefix(end + 1);
    }
}

std::optional<std::string> indented(std::string_view rest)
{
    constexpr size_t kMaxDepth = 64;
    if (!xmlText(rest)) return std::nullopt;
    if (rest.starts_with("\xEF\xBB\xBF")) rest.remove_prefix(3);
    struct Open {
        std::string_view name;
        bool text = false, markup = false;     // les deux : contenu mêlé, qu'un saut de ligne changerait
        bool spaced = false, element = false;  // un blanc ôté ; un élément enfant
    };
    std::vector<Open> open;
    std::string out;
    bool rooted = false;
    bool line = false; // la ligne en cours finit par une balise ouvrante, ou par son texte
    const auto container = [](std::string_view n) { return n == "x:xmpmeta" || n == "rdf:RDF" || n == "rdf:Description" || n == "rdf:Bag" || n == "rdf:Seq" || n == "rdf:Alt"; };
    const auto holds = [&open](bool text) {
        if (open.empty()) return true;
        (text ? open.back().text : open.back().markup) = true;
        return !(open.back().text && open.back().markup);
    };
    const auto newline = [&] {
        if (!out.empty()) out += '\n';
        out.append(open.size() * 3, ' ');
    };
    const auto take = [&rest](size_t n) {
        const std::string_view s = rest.substr(0, n);
        rest.remove_prefix(n);
        return s;
    };
    while (!rest.empty()) {
        const size_t length = rest.find('<');
        if (length == npos) {
            if (!blank(rest)) return std::nullopt;
            break;
        }
        if (length) {
            const std::string_view text = take(length);
            if (!references(text) || text.find("]]>") != npos) return std::nullopt;
            if (!open.empty() && container(open.back().name) && blank(text) && line && rest.starts_with("</") && text.find('\n') != npos) {
                line = false;
                continue;
            }
            if (!blank(text) || (line && (rest.starts_with("</") || rest.starts_with("<![CDATA[")))) {
                if (open.empty() || !holds(true)) return std::nullopt;
                if (!line) newline();
                out += text;
            } else if (!open.empty()) open.back().spaced = true;
            continue;
        }
        if (rest.starts_with("<![CDATA[")) {
            const size_t end = rest.find("]]>");
            if (end == npos || open.empty() || !holds(true)) return std::nullopt;
            if (!line) newline();
            out += take(end + 3);
        } else if (rest.starts_with("<!--") || rest.starts_with("<?")) {
            const bool comment = rest[1] == '!';
            const size_t end = rest.find(comment ? "-->" : "?>", comment ? 4 : 2);
            if (end == npos) return std::nullopt;
            const std::string_view item = take(end + (comment ? 3 : 2));
            if (comment && (item.substr(4, item.size() - 7).find("--") != npos || (item.size() > 7 && item[item.size() - 4] == '-'))) return std::nullopt;
            if (item.starts_with("<?xpacket") && (item[9] == '?' || space(item[9]))) continue;
            if (!holds(false)) return std::nullopt;
            newline();
            out += item;
            line = false;
        } else if (rest.starts_with("<!")) {
            return std::nullopt;
        } else if (rest.starts_with("</")) {
            const size_t end = rest.find('>');
            if (end == npos) return std::nullopt;
            const std::string_view item = take(end + 1);
            std::string_view name = item.substr(2, item.size() - 3);
            while (!name.empty() && space(name.back())) name.remove_suffix(1);
            if (open.empty() || open.back().name != name) return std::nullopt;
            const Open closed = open.back();
            open.pop_back();
            if (closed.spaced && !closed.element && !container(name)) return std::nullopt;
            if (!line) newline();
            out += item;
            line = false;
        } else {
            char quote = 0;
            size_t end = 1;
            for (; end < rest.size(); ++end) {
                const char c = rest[end];
                if (quote) quote = c == quote ? 0 : quote;
                else if (c == '"' || c == '\'') quote = c;
                else if (c == '>') break;
            }
            if (end >= rest.size()) return std::nullopt;
            const std::string_view item = take(end + 1);
            if (!startTag(item) || (open.empty() && rooted) || !holds(false)) return std::nullopt;
            rooted = true;
            if (!open.empty()) open.back().element = true;
            newline();
            out += item;
            line = !item.ends_with("/>");
            if (line) {
                open.push_back({item.substr(1, item.find_first_of(" \t\r\n>/", 1) - 1)});
                if (open.size() > kMaxDepth) return std::nullopt;
            }
        }
    }
    return rooted && open.empty() ? std::optional(out) : std::nullopt;
}

} // namespace

std::string xmpText(const std::string& packet) { return indented(packet).value_or(packet); }

} // namespace img

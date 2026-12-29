#include "xmp.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <tuple>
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

bool xmpReplaced(const Document& doc) { return !blank(doc.xmp) && readFileInfo(doc.xmp) != doc.info && !rdfEnd(doc.xmp); }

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

std::string xmpWithHistory(const std::string& xmp, std::string_view history)
{
    std::string clean = xmpWithout(xmp, [](std::string_view name) { return name == "photoshop:History"; });
    if (clean.empty() && !blank(xmp)) return xmp;
    return xmpWithDescription(std::move(clean), "<rdf:Description rdf:about=\"\" xmlns:rdf=\"" + std::string(kRdf) +
                                                    "\" xmlns:photoshop=\"http://ns.adobe.com/photoshop/1.0/\"><photoshop:History>" + escaped(history) +
                                                    "</photoshop:History></rdf:Description>");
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

std::string xmpWithout(std::string_view x, const std::function<bool(std::string_view)>& drop)
{
    std::string out;
    size_t kept = 0; // jusqu'où x est déjà copié ou ôté
    const auto cut = [&](size_t from, size_t to) {
        out += x.substr(kept, from - kept);
        kept = to;
    };
    for (size_t i = 0; (i = x.find('<', i)) != npos;) {
        if (const size_t end = skipped(x, i); end != i) {
            i = end;
            continue;
        }
        if (x.substr(i).starts_with("</")) {
            i += 2;
            continue;
        }
        const auto word = [&](size_t at) {
            size_t end = at;
            while (end < x.size() && !space(x[end]) && x[end] != '>' && x[end] != '/' && x[end] != '=') ++end;
            return x.substr(at, end - at);
        };
        const std::string_view tag = word(i + 1);
        if (drop(tag)) {
            const auto whole = findElement(x.substr(i), tag);
            if (!whole || whole->from) return {};
            cut(i, i + whole->to);
            i = kept;
            continue;
        }
        size_t p = i + 1 + tag.size();
        while (p < x.size() && x[p] != '>') {
            if (space(x[p]) || x[p] == '/') {
                ++p;
                continue;
            }
            const std::string_view name = word(p);
            const size_t open = x.find_first_of("\"'", p + name.size()), end = open == npos ? npos : x.find(x[open], open + 1);
            if (name.empty() || end == npos) return {};
            if (drop(name)) cut(p, end + 1);
            p = end + 1;
        }
        i = p;
    }
    return out += x.substr(kept);
}

void keepMetadata(Document& doc, KeptMetadata kept, bool noPlace)
{
    using K = KeptMetadata;
    const bool few = kept == K::Copyright || kept == K::CopyrightAndContact, contact = kept == K::CopyrightAndContact;
    const auto one = [](std::string_view name, std::initializer_list<std::string_view> names) { return std::ranges::find(names, name) != names.end(); };
    const auto drop = [&](std::string_view n) {
        if (few) {
            if (n == "x:xmpmeta" || n == "x:xmptk" || n.starts_with("rdf:") || n.starts_with("xml") || n == "dc:rights" || n.starts_with("xmpRights:")) return false;
            return !contact || !(n == "dc:creator" || n == "photoshop:AuthorsPosition" || n.starts_with("Iptc4xmpCore:Ci") || n == "Iptc4xmpCore:CreatorContactInfo");
        }
        if (noPlace && (n.starts_with("exif:GPS") || one(n, {"photoshop:City", "photoshop:State", "photoshop:Country", "Iptc4xmpCore:Location", "Iptc4xmpCore:CountryCode",
                                                             "Iptc4xmpExt:LocationShown", "Iptc4xmpExt:LocationCreated"})))
            return true;
        if (kept != K::All && n.starts_with("crs:")) return true;
        return kept == K::AllButCameraAndDevelop && ((n.starts_with("exif:") && !n.starts_with("exif:GPS") && !n.starts_with("exif:DateTime")) || n.starts_with("exifEX:") ||
                                                     n.starts_with("aux:") || n == "tiff:Make" || n == "tiff:Model");
    };
    if (!doc.xmp.empty() && (kept != K::All || noPlace)) doc.xmp = xmpWithout(doc.xmp, drop);
    if (few) {
        Document::FileInfo info;
        info.copyright = doc.info.copyright, info.copyrightStatus = doc.info.copyrightStatus, info.copyrightUrl = doc.info.copyrightUrl;
        if (contact) info.author = doc.info.author, info.authorTitle = doc.info.authorTitle;
        doc.info = std::move(info);
    }
    if (!doc.exif) return;
    ExifFields f = exifFields(*doc.exif);
    if (few) {
        std::erase_if(f.main, [&](const ExifField& e) { return e.tag != 33432 && !(contact && e.tag == 315); }); // Copyright, Artist
        std::erase_if(f.photo, [](const ExifField& e) { return e.tag != 36864; });                                // la version : le bloc existe par elle
    } else if (kept == K::AllButCameraAndDevelop) {
        std::erase_if(f.main, [](const ExifField& e) { return e.tag == 271 || e.tag == 272; });
        // Les dates, leur fuseau et leurs fractions, le commentaire, l'auteur
        std::erase_if(f.photo, [](const ExifField& e) {
            return !(e.tag == 36864 || e.tag == 36867 || e.tag == 36868 || (e.tag >= 36880 && e.tag <= 36882) || e.tag == 37510 || (e.tag >= 37520 && e.tag <= 37522) || e.tag == 40961 || e.tag == 42032);
        });
    }
    if (few || noPlace) f.gps.clear();
    const bool empty = few && f.main.empty();
    if (f.photo.empty()) f.photo.push_back({36864, 7, 4, {'0', '2', '3', '2'}});
    auto block = empty ? std::vector<uint8_t>() : exifBlock(f);
    doc.exif = block.empty() ? nullptr : std::make_shared<const std::vector<uint8_t>>(std::move(block));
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

// ---------------------------------------------------------------- Pages audio et vidéo

namespace {

constexpr std::string_view kDm = "http://ns.adobe.com/xmp/1.0/DynamicMedia/", kXmpNs = "http://ns.adobe.com/xap/1.0/", kDim = "http://ns.adobe.com/xap/1.0/sType/Dimensions#";

struct XmlAttribute {
    std::string space, name, value;
    size_t from = 0, to = 0;
};
struct XmlNode {
    std::string space, name;
    size_t from = 0, to = 0;
    std::vector<XmlAttribute> attributes;
    std::vector<int> children;
    std::string text; // le sien, sans celui de ses enfants
};
using XmlTree = std::vector<XmlNode>; // la racine d'abord

// Le paquet lu avec ses espaces de noms : une propriété se reconnaît sous n'importe quel préfixe, et une propriété d'une autre
// structure ne passe pas pour elle. Rien pour un paquet mal formé
std::optional<XmlTree> xmlTree(std::string_view x)
{
    constexpr size_t kMaxNodes = 250000, kMaxDepth = 256;
    if (!xmlText(x)) return std::nullopt;
    struct Open {
        int node;
        std::string_view name;
        std::vector<std::pair<std::string, std::string>> spaces;
    };
    std::vector<Open> open;
    XmlTree tree;
    const auto resolve = [&](std::string_view name, bool attribute, std::string& space, std::string& local) {
        const size_t colon = name.find(':');
        const std::string_view prefix = colon == npos ? std::string_view() : name.substr(0, colon);
        local = name.substr(colon == npos ? 0 : colon + 1);
        if (local.empty() || local.find(':') != std::string::npos || colon == 0) return false;
        if (prefix == "xml") {
            space = "http://www.w3.org/XML/1998/namespace";
            return true;
        }
        if (prefix.empty() && attribute) return true;
        for (auto o = open.rbegin(); o != open.rend(); ++o)
            for (const auto& [p, uri] : o->spaces)
                if (p == prefix) {
                    space = uri;
                    return true;
                }
        return prefix.empty();
    };
    size_t at = x.starts_with("\xEF\xBB\xBF") ? 3 : 0;
    while (at < x.size()) {
        const size_t tag = std::min(x.find('<', at), x.size());
        if (const std::string_view text = x.substr(at, tag - at); !text.empty()) {
            if (open.empty() ? !blank(text) : !references(text)) return std::nullopt;
            if (!open.empty()) tree[size_t(open.back().node)].text += unescaped(text);
        }
        if (tag == x.size()) break;
        const std::string_view rest = x.substr(tag);
        if (rest.starts_with("<!--") || rest.starts_with("<![CDATA[") || rest.starts_with("<?")) {
            const std::string_view close = rest[1] == '?' ? "?>" : rest[2] == '-' ? "-->" : "]]>";
            const size_t head = rest[1] == '?' ? 2 : rest[2] == '-' ? 4 : 9, end = rest.find(close, head);
            if (end == npos || (head == 9 && open.empty())) return std::nullopt;
            if (head == 9) tree[size_t(open.back().node)].text += rest.substr(9, end - 9);
            at = tag + end + close.size();
            continue;
        }
        if (rest.starts_with("<!")) return std::nullopt;
        size_t end = 1;
        for (char quote = 0; end < rest.size(); ++end) {
            const char c = rest[end];
            if (quote) quote = c == quote ? 0 : quote;
            else if (c == '"' || c == '\'') quote = c;
            else if (c == '>') break;
        }
        if (end >= rest.size()) return std::nullopt;
        const std::string_view item = rest.substr(0, end + 1);
        at = tag + end + 1;
        if (item.starts_with("</")) {
            if (open.empty() || trimmed(item.substr(2, item.size() - 3)) != open.back().name) return std::nullopt;
            tree[size_t(open.back().node)].to = at;
            open.pop_back();
            continue;
        }
        if (!startTag(item) || (open.empty() && !tree.empty()) || open.size() >= kMaxDepth || tree.size() >= kMaxNodes) return std::nullopt;
        Open one{int(tree.size()), item.substr(1, item.find_first_of(" \t\r\n>/", 1) - 1), {}};
        struct Raw {
            std::string_view name;
            std::string value;
            size_t from, to;
        };
        std::vector<Raw> raw;
        for (size_t p = 1 + one.name.size(); p < item.size();) {
            if (space(item[p]) || item[p] == '/' || item[p] == '>') {
                ++p;
                continue;
            }
            const size_t name = item.find_first_of(" \t\r\n=", p), quote = item.find_first_of("\"'", name), close = item.find(item[quote], quote + 1);
            std::string value(item.substr(quote + 1, close - quote - 1));
            for (char& c : value)
                if (space(c)) c = ' ';
            raw.push_back({item.substr(p, name - p), unescaped(value), tag + p, tag + close + 1});
            p = close + 1;
        }
        for (const Raw& r : raw)
            if (r.name == "xmlns" || r.name.starts_with("xmlns:")) one.spaces.emplace_back(r.name == "xmlns" ? "" : r.name.substr(6), r.value);
        const int parent = open.empty() ? -1 : open.back().node;
        open.push_back(one);
        XmlNode node;
        node.from = tag;
        node.to = at;
        if (!resolve(one.name, false, node.space, node.name)) return std::nullopt;
        for (Raw& r : raw) {
            if (r.name == "xmlns" || r.name.starts_with("xmlns:")) continue;
            XmlAttribute a{{}, {}, std::move(r.value), r.from, r.to};
            if (!resolve(r.name, true, a.space, a.name)) return std::nullopt;
            node.attributes.push_back(std::move(a));
        }
        if (parent >= 0) tree[size_t(parent)].children.push_back(one.node);
        tree.push_back(std::move(node));
        if (item.ends_with("/>")) open.pop_back();
    }
    return open.empty() && !tree.empty() ? std::optional(std::move(tree)) : std::nullopt;
}

struct MediaPacket {
    XmlTree tree;
    int rdf = -1;
    std::vector<int> descriptions;
    struct Property {
        const XmlAttribute* attribute = nullptr;
        int node = -1;
        size_t from = 0, to = 0;
    };

    const XmlNode& at(int i) const { return tree[size_t(i)]; }
    bool is(int i, std::string_view space, std::string_view name) const { return at(i).space == space && at(i).name == name; }
    std::vector<Property> properties(int resource, std::string_view space, std::string_view name) const
    {
        std::vector<Property> out;
        for (const XmlAttribute& a : at(resource).attributes)
            if (a.space == space && a.name == name) out.push_back({&a, -1, a.from, a.to});
        for (const int c : at(resource).children)
            if (is(c, space, name)) out.push_back({nullptr, c, at(c).from, at(c).to});
        return out;
    }
    const std::string& value(const Property& p) const { return p.attribute ? p.attribute->value : at(p.node).text; }
    int resource(int node) const
    {
        for (const int c : at(node).children)
            if (is(c, kRdf, "Description")) return c;
        return node;
    }
    std::string text(std::string_view space, std::string_view name) const
    {
        for (const int d : descriptions)
            if (const auto list = properties(d, space, name); !list.empty()) return value(list.front());
        return {};
    }
    std::string member(std::string_view property, std::string_view space, std::string_view name) const
    {
        for (const int d : descriptions)
            for (const Property& p : properties(d, kDm, property))
                if (p.node >= 0)
                    if (const auto list = properties(resource(p.node), space, name); !list.empty()) return value(list.front());
        return {};
    }
};

std::optional<MediaPacket> mediaPacket(std::string_view xmp)
{
    auto tree = xmlTree(xmp);
    if (!tree) return std::nullopt;
    MediaPacket p;
    p.tree = std::move(*tree);
    if (p.is(0, kRdf, "RDF")) p.rdf = 0;
    else if (p.is(0, "adobe:ns:meta/", "xmpmeta") || p.is(0, "adobe:ns:meta/", "xapmeta"))
        for (const int c : p.at(0).children)
            if (p.rdf < 0 && p.is(c, kRdf, "RDF")) p.rdf = c;
    if (p.rdf >= 0)
        for (const int c : p.at(p.rdf).children)
            if (p.is(c, kRdf, "Description")) p.descriptions.push_back(c);
    return p;
}

struct Replacement {
    size_t from, to;
    std::string text;
};

std::string mediaElement(std::string_view name, const std::string& value)
{
    std::string v = escaped(value);
    for (size_t at = 0; (at = v.find('\r', at)) != npos; at += 5) v.replace(at, 1, "&#13;");
    return "<xmpDM:" + std::string(name) + " xmlns:xmpDM=\"" + std::string(kDm) + "\">" + v + "</xmpDM:" + std::string(name) + ">";
}

std::string mediaAttribute(const std::string& value)
{
    std::string out;
    for (const char c : escaped(value)) out += c == '\r' ? "&#13;" : c == '\n' ? "&#10;" : c == '\t' ? "&#9;" : std::string(1, c);
    return out;
}

// child à la fin de l'élément, même écrit « <a/> »
Replacement inserted(std::string_view xmp, const XmlNode& node, const std::string& child)
{
    const std::string_view xml = xmp.substr(node.from, node.to - node.from);
    if (xml.ends_with("/>")) return {node.to - 2, node.to, ">" + child + "</" + std::string(xml.substr(1, xml.find_first_of(" \t\r\n/>", 1) - 1)) + ">"};
    const size_t end = node.from + xml.rfind("</");
    return {end, end, child};
}

// Le timecode de remplacement : seule sa valeur change, le format et les données d'un autre logiciel restent. Faux si sa forme
// n'est pas une structure XMP connue
bool placeTimecode(std::string_view xmp, const MediaPacket& p, const std::string& value, std::vector<Replacement>& changes)
{
    bool found = false;
    for (const int d : p.descriptions)
        for (const auto& property : p.properties(d, kDm, "altTimecode")) {
            if (property.node < 0) {
                changes.push_back({property.from, property.to, {}});
                continue;
            }
            const XmlNode& node = p.at(property.node);
            const int container = p.resource(property.node);
            const bool own = container == property.node;
            const auto isValue = [](const auto& a) { return a.space == kDm && a.name == "timeValue"; };
            if (value.empty() && own && blank(node.text) && std::ranges::all_of(node.attributes, isValue) && std::ranges::all_of(node.children, [&](int c) { return isValue(p.at(c)); })) {
                changes.push_back({node.from, node.to, {}}); // vidé, il ne pourrait plus recevoir de valeur
                continue;
            }
            for (const auto& field : p.properties(container, kDm, "timeValue")) {
                std::string text;
                if (!found && !value.empty()) {
                    found = true;
                    if (field.attribute) text = std::string(xmp.substr(field.from, xmp.find('=', field.from) - field.from)) + "=\"" + mediaAttribute(value) + "\"";
                    else text = mediaElement("timeValue", value);
                }
                changes.push_back({field.from, field.to, std::move(text)});
            }
            if (found || value.empty()) continue;
            const auto type = std::ranges::find_if(node.attributes, [](const XmlAttribute& a) { return a.space == kRdf && a.name == "parseType"; });
            if (!own || (type != node.attributes.end() && type->value == "Resource")) changes.push_back(inserted(xmp, p.at(container), mediaElement("timeValue", value)));
            else {
                // Une structure abrégée garde ses champs en attributs de la propriété
                const auto format = std::ranges::find_if(node.attributes, [](const XmlAttribute& a) { return a.space == kDm && a.name == "timeFormat"; });
                if (format == node.attributes.end()) return false;
                const std::string prefix(xmp.substr(format->from, xmp.find(':', format->from) - format->from));
                changes.push_back({format->from, format->from, prefix + ":timeValue=\"" + mediaAttribute(value) + "\" "});
            }
            found = true;
        }
    if (!found && !value.empty()) changes.push_back({npos, npos, "<xmpDM:altTimecode xmlns:xmpDM=\"" + std::string(kDm) + "\" rdf:parseType=\"Resource\">" + mediaElement("timeValue", value) + "</xmpDM:altTimecode>"});
    return true;
}

} // namespace

bool validXmpText(std::string_view text) { return xmlText(text); }

std::optional<std::string> mediaDate(std::string_view typed)
{
    std::string s(trimmed(typed));
    if (s.empty()) return s;
    if (s.size() > 40) return std::nullopt;
    for (char& c : s) c = c == '/' ? '-' : c == ' ' ? 'T' : c;
    const auto number = [&](size_t at, size_t n) {
        int v = 0;
        for (size_t i = at; i < at + n; ++i) {
            if (i >= s.size() || s[i] < '0' || s[i] > '9') return -1;
            v = v * 10 + s[i] - '0';
        }
        return v;
    };
    const auto is = [&](size_t at, char c) { return at < s.size() && s[at] == c; };
    const int year = number(0, 4), month = s.size() > 4 ? number(5, 2) : 1, day = s.size() > 7 ? number(8, 2) : 1;
    constexpr int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (year < 0 || month < 1 || month > 12 || day < 1 || (s.size() > 4 && !is(4, '-')) || (s.size() > 7 && !is(7, '-'))) return std::nullopt;
    if (day > kDays[month - 1] + (month == 2 && year % 4 == 0 && (year % 100 != 0 || year % 400 == 0))) return std::nullopt;
    if (s.size() == 4 || s.size() == 7 || s.size() == 10) return s;
    const int hour = number(11, 2), minute = number(14, 2);
    if (!is(10, 'T') || !is(13, ':') || hour < 0 || hour > 23 || minute < 0 || minute > 59) return std::nullopt;
    size_t at = 16;
    if (is(at, ':')) {
        if (const int second = number(17, 2); second < 0 || second > 60) return std::nullopt;
        at = 19;
        if (is(at, '.')) {
            const size_t from = ++at;
            while (number(at, 1) >= 0) ++at;
            if (at == from) return std::nullopt;
        }
    }
    if (at == s.size() || (is(at, 'Z') && at + 1 == s.size())) return s;
    if ((!is(at, '+') && !is(at, '-')) || at + 6 != s.size() || !is(at + 3, ':')) return std::nullopt;
    const int zone = number(at + 1, 2), part = number(at + 4, 2);
    return zone >= 0 && zone <= 23 && part >= 0 && part <= 59 ? std::optional(s) : std::nullopt;
}

MediaInfo readMediaInfo(const std::string& xmp)
{
    const auto p = mediaPacket(xmp);
    const auto text = [&](std::string_view space, std::string_view name) { return p ? p->text(space, name) : std::string(); };
    const auto member = [&](std::string_view property, std::string_view space, std::string_view name) { return p ? p->member(property, space, name) : std::string(); };
    MediaInfo out;
    for (const MediaField& f : kMediaFields) out[f.key] = f.kind == MediaField::Timecode ? member(f.property, kDm, "timeValue") : text(kDm, f.property);
    if (out["shotTake"].empty()) out["shotTake"] = text(kDm, "takeNumber");
    for (const auto& [key, space, name] : {std::tuple{"trackNumber", kDm, "trackNumber"}, {"creationDate", kXmpNs, "CreateDate"}, {"creatorTool", kXmpNs, "CreatorTool"},
                                           {"sampleRate", kDm, "audioSampleRate"}, {"sampleType", kDm, "audioSampleType"}, {"channels", kDm, "audioChannelType"},
                                           {"audioFormat", kDm, "audioCompressor"}, {"stretchMode", kDm, "stretchMode"}, {"frameRate", kDm, "videoFrameRate"},
                                           {"compressor", kDm, "videoCompressor"}, {"fieldOrder", kDm, "videoFieldOrder"}, {"alphaMode", kDm, "videoAlphaMode"},
                                           {"pixelAspectRatio", kDm, "videoPixelAspectRatio"}})
        out[key] = text(space, name);
    for (const auto& [key, property, space, name] : {std::tuple{"durationValue", "duration", kDm, "value"}, {"durationScale", "duration", kDm, "scale"},
                                                     {"frameWidth", "videoFrameSize", kDim, "w"}, {"frameHeight", "videoFrameSize", kDim, "h"}, {"startTimecode", "startTimecode", kDm, "timeValue"}})
        out[key] = member(property, space, name);
    const std::string loop = text(kDm, "loop");
    out["loop"] = loop == "True" || loop == "true" || loop == "1" ? "1" : loop == "False" || loop == "false" || loop == "0" ? "0" : "";
    return out;
}

std::optional<std::string> writeMediaInfo(const std::string& xmp, const MediaInfo& edits, std::string& refused)
{
    constexpr size_t kMost = 64 * 1024;
    constexpr std::string_view kNotes[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const MediaInfo now = readMediaInfo(xmp);
    std::vector<std::pair<const MediaField*, std::string>> asked;
    for (const MediaField& f : kMediaFields) {
        const auto edit = edits.find(f.key);
        if (edit == edits.end() || edit->second == now.at(f.key)) continue; // une valeur que rien ne change n'est pas jugée
        std::string v = edit->second;
        refused = f.key;
        if (v.size() > kMost || !xmlText(v)) return std::nullopt;
        if (f.kind == MediaField::Date) {
            const auto date = mediaDate(v);
            if (!date) return std::nullopt;
            v = *date;
        }
        if (f.kind == MediaField::Number && !v.empty()) {
            char* end = nullptr;
            const double n = std::strtod(v.c_str(), &end);
            if (*end || !std::isfinite(n) || v.find_first_not_of("0123456789+-.eE") != npos) return std::nullopt;
        }
        if (f.kind == MediaField::Note && !v.empty() && std::ranges::find(kNotes, v) == std::end(kNotes)) return std::nullopt;
        asked.emplace_back(&f, std::move(v));
    }
    refused.clear();
    if (asked.empty()) return xmp;
    const std::string packet = blank(xmp) ? std::string(kEmptyPacket) : xmp;
    const auto p = mediaPacket(packet);
    if (!p || p->rdf < 0) {
        refused = "xmp";
        return std::nullopt;
    }
    std::vector<Replacement> changes;
    std::string added;
    for (const auto& [f, v] : asked) {
        if (f->kind == MediaField::Timecode) {
            if (now.at(f->key) == v) continue;
            if (!placeTimecode(packet, *p, v, changes)) {
                refused = f->key;
                return std::nullopt;
            }
            if (!changes.empty() && changes.back().from == npos) {
                added += changes.back().text;
                changes.pop_back();
            }
            continue;
        }
        const std::string current = p->text(kDm, f->property);
        const std::string fallback = std::string_view(f->property) == "shotName" && current.empty() ? p->text(kDm, "takeNumber") : std::string();
        if ((fallback.empty() ? current : fallback) == v) continue;
        for (const int d : p->descriptions) {
            for (const auto& one : p->properties(d, kDm, f->property)) changes.push_back({one.from, one.to, {}});
            // Un numéro de prise seul s'affiche à la place du nom : vider la ligne l'ôte aussi
            if (!fallback.empty() && v.empty())
                for (const auto& one : p->properties(d, kDm, "takeNumber")) changes.push_back({one.from, one.to, {}});
        }
        if (!v.empty()) added += mediaElement(f->property, v);
    }
    if (!added.empty()) {
        std::string about;
        for (const int d : p->descriptions)
            if (const auto a = std::ranges::find_if(p->at(d).attributes, [](const XmlAttribute& one) { return one.space == kRdf && one.name == "about"; }); a != p->at(d).attributes.end()) {
                about = a->value;
                break;
            }
        changes.push_back(inserted(packet, p->at(p->rdf), "<rdf:Description xmlns:rdf=\"" + std::string(kRdf) + "\" rdf:about=\"" + escaped(about) + "\">" + added + "</rdf:Description>"));
    }
    if (changes.empty()) return xmp;
    std::string out = packet;
    std::ranges::stable_sort(changes, std::ranges::greater{}, &Replacement::from);
    for (const Replacement& r : changes) out.replace(r.from, r.to - r.from, r.text);
    return out;
}

} // namespace img

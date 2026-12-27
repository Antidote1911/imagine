// Les polices de PostScript : dictionnaires, mise à l'échelle, texte montré, jeux CFF (StartData), CMap et polices composites.
// Porté de craft-libs, crates/ps/src/read : font.rs et composite.rs. Une police que le programme ne contient pas n'est pas
// remplacée : son texte avance d'une chasse estimée et ne se dessine pas.
#include "postscriptfont.h"

#include "postscriptgfx.h"
#include "translate.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace img::ps {

namespace {
constexpr uint64_t kGlyphSteps = 10;  // montrer un glyphe coûte environ dix opérateurs simples
constexpr size_t kGlyphJobBytes = 96; // sa place dans la liste des glyphes à montrer
constexpr size_t kMaxGlyphs = 100'000;
constexpr size_t kMaxCMaps = 10'000;
constexpr size_t kMaxRanges = 500'000;
constexpr const char* kMissing = "ImagineMissingFont"; // police absente du fichier ; sa valeur : le nom demandé
constexpr const char* kCidData = "ImagineCidData";     // les glyphes d'une police CID aux programmes Type 1
constexpr const char* kCff = "ImagineCff";             // [jeu police]
constexpr const char* kCMap = "ImagineCMap";

M fontMatrix(Interp& ip, const Dict* font)
{
    const Obj m = ip.get(font, "FontMatrix");
    if (m.isArr() && m.len == 6 && numbers(m).size() == 6) return matrixOf(m);
    return M{{0.001, 0, 0, 0.001, 0, 0}};
}

Dict* category(Interp& ip, std::string_view name)
{
    const Obj v = ip.get(ip.resources, name);
    if (v.isDict()) return v.d;
    Dict* d = ip.dict(20);
    ip.put(ip.resources, name, Obj::dict(d));
    return d;
}

int64_t fontType(Interp& ip, const Dict* font) { return toInt(numberOf(ip, font, "FontType").value_or(-1)); }

// ---------- CMap ----------

std::optional<size_t> cmapOf(Interp& ip, const Dict* d)
{
    const Obj i = ip.get(d, kCMap);
    return i.t == Obj::T::Int && i.i >= 0 && i.id() < ip.fonts->cmaps.size() ? std::optional(i.id()) : std::nullopt;
}

size_t addCMap(Interp& ip, Dict* d, CMap m)
{
    auto& maps = ip.fonts->cmaps;
    if (maps.size() >= kMaxCMaps) raise("limitcheck");
    ip.alloc(sizeof(CMap));
    maps.push_back(std::move(m));
    ip.put(d, kCMap, Obj::integer(static_cast<int64_t>(maps.size() - 1)));
    return maps.size() - 1;
}

CMap identityMap(bool vertical)
{
    CMap m;
    m.codespace.emplace_back(std::string(2, '\0'), "\xff\xff");
    m.identity = true;
    m.vertical = vertical;
    return m;
}

Dict* identity(Interp& ip, const std::string& name)
{
    Dict* d = ip.dict(4);
    const bool vertical = name.ends_with("-V");
    ip.put(d, "CMapName", ip.lit(name));
    addCMap(ip, d, identityMap(vertical));
    ip.put(d, "WMode", Obj::integer(vertical));
    return d;
}

size_t findCMap(Interp& ip, const Obj& o)
{
    Dict* d = nullptr;
    if (o.isDict()) d = o.d;
    else {
        Dict* maps = category(ip, "CMap");
        const Key k = ip.key(o);
        if (const Obj* v = maps->find(k); v && v->isDict()) d = v->d;
        else { // un CMap inconnu lit des codes de deux octets comme des CID, comme Identity
            d = identity(ip, textOf(o));
            maps->put(k, o, Obj::dict(d));
        }
    }
    if (const auto i = cmapOf(ip, d)) return *i;
    return addCMap(ip, d, identityMap(false));
}

CMap& building(Interp& ip) // celui que le dictionnaire courant construit
{
    Dict* d = ip.currentDict();
    const auto i = cmapOf(ip, d);
    return ip.fonts->cmaps[i ? *i : addCMap(ip, d, {})];
}

uint64_t codeValue(std::string_view code)
{
    uint64_t v = 0;
    for (const char c : code) v = v << 8 | static_cast<uint8_t>(c);
    return v;
}

bool inRange(std::string_view code, const std::string& lo, const std::string& hi)
{
    if (code.size() != lo.size() || code.size() != hi.size()) return false;
    for (size_t i = 0; i < code.size(); ++i) {
        const auto c = static_cast<uint8_t>(code[i]);
        if (c < static_cast<uint8_t>(lo[i]) || c > static_cast<uint8_t>(hi[i])) return false;
    }
    return true;
}

// Suit un CMap et ses parents, huit au plus, jusqu'à ce que f rende vrai
template <class F>
void eachCMap(const FontCaches& fonts, std::optional<size_t> i, F f)
{
    for (int n = 0; i && *i < fonts.cmaps.size() && n < 9; ++n) {
        const CMap& m = fonts.cmaps[*i];
        if (f(m)) return;
        i = m.parent;
    }
}

uint32_t cidOf(const FontCaches& fonts, std::optional<size_t> i, std::string_view code)
{
    uint64_t cid = 0;
    eachCMap(fonts, i, [&](const CMap& m) {
        if (m.identity) {
            cid = codeValue(code);
            return true;
        }
        for (const CMap::Range& r : m.ranges)
            if (inRange(code, r.lo, r.hi)) {
                cid = r.cid + codeValue(code) - codeValue(r.lo);
                return true;
            }
        return false;
    });
    return cid <= UINT32_MAX ? static_cast<uint32_t>(cid) : 0;
}

size_t codeLength(const FontCaches& fonts, std::optional<size_t> i, std::string_view s)
{
    size_t found = 0;
    eachCMap(fonts, i, [&](const CMap& m) {
        for (size_t n = 1; n <= std::min<size_t>(4, s.size()) && !found; ++n)
            if (std::ranges::any_of(m.codespace, [&](const auto& r) { return inRange(s.substr(0, n), r.first, r.second); })) found = n;
        return found != 0;
    });
    return std::clamp<size_t>(found ? found : 2, 1, s.size());
}

void endcmap(Interp& ip)
{
    CMap& m = building(ip);
    m.vertical = numberOf(ip, ip.currentDict(), "WMode") == 1.0;
}

void usecmap(Interp& ip)
{
    const size_t parent = findCMap(ip, ip.pop());
    building(ip).parent = parent;
}

// « n begin… » pose une marque, « end… » prend les entrées qui la suivent
void beginBlock(Interp& ip)
{
    ip.popInt();
    ip.push(Obj::of(Obj::T::Mark, 0));
}

std::vector<Obj> block(Interp& ip)
{
    size_t i = ip.o.size();
    while (i > 0 && ip.o[i - 1].t != Obj::T::Mark) --i;
    if (!i) raise("unmatchedmark");
    std::vector<Obj> items(ip.o.begin() + static_cast<std::ptrdiff_t>(i), ip.o.end());
    ip.o.resize(i - 1);
    ip.charge(items.size() / 4 + 1);
    return items;
}

void endBlock(Interp& ip) { block(ip); } // unicode et caractères sans glyphe : lus et laissés

std::string bytesOf(const Obj& o)
{
    if (!o.isStr()) raise("typecheck");
    if (o.len > 64) raise("rangecheck"); // quatre octets au plus dans un CMap valide
    return std::string(o.bytes());
}

void endcodespacerange(Interp& ip)
{
    const auto items = block(ip);
    CMap& m = building(ip);
    for (size_t i = 0; i + 1 < items.size() && m.codespace.size() < kMaxRanges; i += 2) {
        ip.alloc(2 * sizeof(std::string));
        m.codespace.emplace_back(bytesOf(items[i]), bytesOf(items[i + 1]));
    }
}

void addRanges(Interp& ip, size_t step)
{
    const auto items = block(ip);
    CMap& m = building(ip);
    for (size_t i = 0; i + step <= items.size() && m.ranges.size() < kMaxRanges; i += step) {
        const Obj& cid = items[i + step - 1];
        if (!cid.isNum()) continue;
        ip.alloc(sizeof(CMap::Range));
        m.ranges.push_back({bytesOf(items[i]), bytesOf(items[i + step - 2]), static_cast<uint32_t>(std::clamp(cid.num(), 0.0, 4294967295.0))});
    }
}

void endcidrange(Interp& ip) { addRanges(ip, 3); }
void endcidchar(Interp& ip) { addRanges(ip, 2); }

// ---------- StartData ----------

Obj numberArray(Interp& ip, const std::vector<double>& v)
{
    std::vector<Obj> a;
    for (const double x : v) a.push_back(Obj::real(x));
    return ip.arr(std::move(a));
}

// /nom longueur StartData : le jeu CFF des octets qui suivent dans le fichier courant ; ses polices deviennent des
// ressources Font (à noms) ou CIDFont (à CID)
void startData(Interp& ip)
{
    const size_t len = ip.popSize();
    const Obj form = ip.pop(); // (Binary) ou (Hex)
    if (len > size_t{256} << 20) raise("limitcheck");
    size_t file = ip.mainSource;
    for (const Frame& f : ip.e)
        if (f.k == Frame::K::File) file = f.i;
    ip.alloc(len);
    if (form.isStr() && form.bytes() == "Hex") {
        size_t owned = 0;
        file = ip.addSource(ip.srcs.filter(file, "ASCIIHexDecode", {}, 0, owned));
    }
    std::string data;
    for (int c = 0; data.size() < len && (c = ip.srcs.read(file)) >= 0;) data.push_back(static_cast<char>(c));
    ip.srcs.settle(file);
    if (Dict* cid = ip.d.back(); numberOf(ip, cid, "CIDFontType") == 0.0 && ip.find(cid, "CIDMapOffset")) {
        // Une police CID dont les glyphes sont des programmes Type 1 : le dictionnaire courant est la police
        ip.chargeBytes(data.size());
        const Obj name = ip.get(cid, "CIDFontName");
        ip.put(cid, "FontType", Obj::integer(9));
        ip.put(cid, kCidData, ip.str(data));
        addFid(ip, cid);
        category(ip, "CIDFont")->put(ip.key(name), name, Obj::dict(cid));
        for (int i = 0; i < 2 && ip.d.size() > 3; ++i) ip.d.pop_back(); // la police et CIDInit
        return;
    }
    // StartData ferme le dictionnaire FontSetInit que son programme a ouvert
    if (const Obj init = ip.get(category(ip, "ProcSet"), "FontSetInit"); init.isDict() && ip.d.back() == init.d && ip.d.size() > 3) ip.d.pop_back();
    ip.chargeBytes(data.size());
    ip.alloc(data.size() * 2); // les tables des glyphes sont aussi grandes que les données
    const auto set = CffSet::parse(std::move(data));
    if (!set) return ip.warn(translate("core", "Une police CFF du fichier est illisible."));
    ip.fonts->cff.push_back(set);
    for (size_t k = 0; k < set->fonts.size(); ++k) {
        const CffSet::Font& f = set->fonts[k];
        ip.charge(f.names.size() / 4 + 1);
        ip.alloc(f.names.size() * sizeof(Dict::Entry));
        Dict* d = ip.dict(16);
        const Obj name = ip.lit(f.name), self = Obj::dict(d);
        ip.put(d, kCff, ip.arr({Obj::integer(static_cast<int64_t>(ip.fonts->cff.size() - 1)), Obj::integer(static_cast<int64_t>(k))}));
        ip.put(d, "FontMatrix", numberArray(ip, f.matrix));
        ip.put(d, "FontBBox", numberArray(ip, f.box));
        ip.put(d, "PaintType", Obj::integer(0));
        if (f.cid) {
            ip.put(d, "CIDFontName", name);
            ip.put(d, "CIDFontType", Obj::integer(0));
            ip.put(d, "FontType", Obj::integer(9));
            Dict* info = ip.dict(3);
            ip.put(info, "Registry", ip.str(f.registry));
            ip.put(info, "Ordering", ip.str(f.ordering));
            ip.put(info, "Supplement", Obj::integer(f.supplement));
            ip.put(d, "CIDSystemInfo", Obj::dict(info));
            addFid(ip, d);
            category(ip, "CIDFont")->put(ip.key(name), name, self);
            continue;
        }
        ip.put(d, "FontName", name);
        ip.put(d, "FontType", Obj::integer(2));
        std::vector<Obj> encoding(256, ip.lit(".notdef"));
        for (const auto& [code, gid] : f.encoding)
            if (gid < f.names.size()) encoding[code] = ip.lit(f.names[gid]);
        ip.put(d, "Encoding", ip.arr(std::move(encoding)));
        Dict* glyphs = ip.dict(f.names.size());
        for (size_t g = 0; g < f.names.size(); ++g) ip.put(glyphs, f.names[g], Obj::integer(static_cast<int64_t>(g)));
        ip.put(d, "CharStrings", Obj::dict(glyphs));
        ip.put(d, "Private", Obj::dict(ip.dict(1)));
        addFid(ip, d);
        ip.fontdir->put(ip.key(name), name, self);
        category(ip, "Font")->put(ip.key(name), name, self);
    }
}

// Le jeu CFF d'une police, et son rang dedans
std::pair<const CffSet*, size_t> cffOf(Interp& ip, const Dict* font)
{
    const Obj a = ip.get(font, kCff);
    if (!a.isArr() || a.at(0).t != Obj::T::Int || a.at(1).t != Obj::T::Int || a.at(0).id() >= ip.fonts->cff.size()) return {nullptr, 0};
    return {ip.fonts->cff[a.at(0).id()].get(), a.at(1).id()};
}

// ---------- Polices composites ----------

Dict* compose(Interp& ip, const Obj& name, const Obj& cmap, const std::vector<Obj>& descendants)
{
    const size_t i = findCMap(ip, cmap);
    std::vector<Obj> desc;
    for (const Obj& f : descendants) {
        const Obj* v = f.isDict() ? &f : category(ip, "CIDFont")->find(ip.key(f));
        desc.push_back(v && v->isDict() ? *v : Obj::dict(findFont(ip, f)));
    }
    Dict* d = ip.dict(10);
    ip.put(d, "FontName", name);
    ip.put(d, "FontType", Obj::integer(0));
    ip.put(d, "FMapType", Obj::integer(9));
    ip.put(d, "FontMatrix", ip.matrix(M()));
    ip.put(d, "Encoding", ip.arr({Obj::integer(0)}));
    ip.put(d, "FDepVector", ip.arr(std::move(desc)));
    Dict* cm = ip.dict(2);
    ip.put(cm, kCMap, Obj::integer(static_cast<int64_t>(i)));
    ip.put(d, "CMap", Obj::dict(cm));
    ip.put(d, "WMode", Obj::integer(ip.fonts->cmaps[i].vertical));
    addFid(ip, d);
    ip.fontdir->put(ip.key(name), name, Obj::dict(d));
    return d;
}

void composefont(Interp& ip)
{
    const Obj fonts = ip.popArr(), cmap = ip.pop(), name = ip.pop();
    std::vector<Obj> list;
    for (size_t i = 0; i < std::min<size_t>(fonts.len, 256); ++i) list.push_back(fonts.at(i));
    ip.push(Obj::dict(compose(ip, name, cmap, list)));
}

// « findfont » d'un nom CIDFont-CMap : les deux composés
Dict* composeByName(Interp& ip, const std::string& name)
{
    const Dict* fonts = category(ip, "CIDFont");
    ip.charge(fonts->size() / 4 + 1);
    for (const Dict::Entry& entry : fonts->entries) {
        if (!entry.live) continue;
        const std::string base = textOf(entry.key);
        if (name.size() > base.size() + 1 && name.starts_with(base) && name[base.size()] == '-')
            return compose(ip, ip.lit(name), ip.lit(name.substr(base.size() + 1)), {Obj(entry.value)});
    }
    return nullptr;
}

bool isVertical(Interp& ip, const Dict* font)
{
    if (const auto w = numberOf(ip, font, "WMode")) return *w == 1.0;
    const Obj d = ip.get(font, "CMap");
    const auto i = d.isDict() ? cmapOf(ip, d.d) : std::nullopt;
    return i && ip.fonts->cmaps[*i].vertical;
}

// L'avance verticale d'un CID et le passage de l'origine horizontale à la verticale : Metrics2, ou un cadratin vers le bas
// et (la moitié de la chasse, 0,88 cadratin)
std::pair<Pt, Pt> verticalMetrics(Interp& ip, const Dict* font, uint32_t cid, double width, double em)
{
    if (const Obj m = ip.get(font, "Metrics2"); m.isDict())
        if (const Obj* a = m.d->find(ip.key(Obj::integer(cid)))) {
            const auto v = numbers(*a);
            if (v.size() == 4) return {{v[0], v[1]}, {v[2], v[3]}};
        }
    return {{0, -em}, {width / 2, 0.88 * em}};
}

// ---------- Glyphes ----------

std::string glyphName(Interp& ip, const Dict* font, uint8_t code)
{
    const Obj n = ip.get(font, "Encoding").at(code);
    return n.isName() ? *n.n : ".notdef";
}

Pt estimatedWidth(Interp& ip, const Dict* font, uint8_t code, const std::string& name)
{
    if (const Obj m = ip.get(font, "Metrics"); m.isDict())
        if (const Obj* v = m.d->find(ip.key(ip.lit(name)))) {
            if (v->isNum()) return {v->num(), 0};
            const auto n = numbers(*v); // la chasse : les deux derniers nombres
            return n.size() >= 2 ? Pt{n[n.size() - 2], n.back()} : Pt{};
        }
    const double em = 1 / std::max(std::abs(fontMatrix(ip, font).v[0]), 1e-6);
    return {(code == ' ' ? 0.25 : 0.5) * em, 0};
}

uint64_t fontKey(Interp& ip, const Dict* font)
{
    const Obj fid = ip.get(font, "FID");
    return fid.t == Obj::T::FontId ? static_cast<uint64_t>(fid.i) : ip.key(Obj::dict(const_cast<Dict*>(font))).v; // une adresse : jamais un petit numéro
}

// Garde un glyphe, et compte le travail qu'il a demandé
GlyphPtr keep(Interp& ip, std::pair<uint64_t, std::string> key, GlyphPtr g, size_t cost)
{
    ip.alloc(key.second.size() + sizeof(Glyph) + 64 + (g ? g->path.size() * kSegBytes : 0));
    if (ip.fonts->glyphs.size() < kMaxGlyphs) ip.fonts->glyphs.emplace(std::move(key), g);
    ip.charge(cost / 4 + 1);
    return g;
}

// Les données TrueType d'une police : ses chaînes sfnts bout à bout (le dernier octet d'une chaîne impaire est du remplissage)
std::shared_ptr<const std::string> sfntsOf(Interp& ip, const Dict* font)
{
    const Obj a = ip.get(font, "sfnts");
    if (!a.isArr()) return nullptr;
    auto& cached = ip.fonts->sfnts[{a.a, a.off, a.len}];
    if (cached) return cached;
    std::string out;
    for (size_t i = 0; i < a.len; ++i) {
        const Obj s = a.at(i);
        if (!s.isStr()) return nullptr;
        ip.alloc(s.len);
        out += s.bytes().substr(0, s.len & ~1u);
    }
    ip.chargeBytes(out.size());
    return cached = std::make_shared<std::string>(std::move(out));
}

bool dingbats(std::string_view name)
{
    return name == "ZapfDingbats" || name == "ITCZapfDingbats" || name == "ZapfDingbatsITC" || name == "D050000L";
}

// Le glyphe du même caractère dans la police de remplacement, en millièmes de cadratin comme missingFont
GlyphPtr replacementOutline(Interp& ip, const Obj& font, const std::string& name)
{
    if (!ip.replacement) return nullptr;
    const std::string family = textOf(font);
    const char32_t c = glyphUnicode(name, dingbats(family));
    if (!c) return nullptr;
    const auto found = ip.replacement(family, c);
    if (!found) return nullptr;
    Glyph g;
    g.width = {found->width * 1000, 0};
    for (const PdfPathElement& e : found->path) {
        Seg s;
        using K = PdfPathElement::Kind;
        s.k = e.kind == K::Move ? Seg::K::Move : e.kind == K::Line ? Seg::K::Line : e.kind == K::Cubic ? Seg::K::Curve : Seg::K::Close;
        for (size_t i = 0; i < 6; ++i) s.p[i] = e.p[i] * 1000;
        g.path.push_back(s);
    }
    return std::make_shared<const Glyph>(std::move(g));
}

GlyphPtr outline(Interp& ip, const Dict* font, const std::string& name)
{
    std::pair key{fontKey(ip, font), name};
    if (const auto it = ip.fonts->glyphs.find(key); it != ip.fonts->glyphs.end()) return it->second;
    size_t cost = 0;
    if (const Obj* missing = ip.find(font, kMissing)) {
        auto g = replacementOutline(ip, *missing, name);
        cost = 1000 + (g ? g->path.size() : 0); // une recherche dans les polices du système
        return keep(ip, std::move(key), std::move(g), cost);
    }
    const Obj cs = ip.get(font, "CharStrings");
    const Obj* entry = cs.isDict() ? cs.d->find(ip.key(ip.lit(name))) : nullptr;
    const uint32_t gid = entry && entry->isNum() ? static_cast<uint32_t>(std::clamp(entry->num(), 0.0, 4e9)) : 0;
    if (const auto [set, k] = cffOf(ip, font); set) {
        auto g = set->glyph(k, gid, cost);
        return keep(ip, std::move(key), std::move(g), cost);
    }
    if (fontType(ip, font) == 42) {
        const auto data = sfntsOf(ip, font);
        auto g = data ? trueTypeGlyph(*data, gid, cost) : nullptr;
        return keep(ip, std::move(key), std::move(g), cost);
    }
    if (!cs.isDict()) return nullptr;
    const Obj priv = ip.get(font, "Private");
    const Obj subrs = priv.isDict() ? ip.get(priv.d, "Subrs") : Obj();
    Type1Source source;
    if (priv.isDict()) source.lenIV = toInt(numberOf(ip, priv.d, "lenIV").value_or(4));
    const auto bytes = [](const Obj& o) { return o.isStr() ? std::optional(o.bytes()) : std::nullopt; };
    source.charstring = [&](std::string_view n) {
        const Obj* v = cs.d->find(ip.key(ip.lit(n)));
        return v ? bytes(*v) : std::nullopt;
    };
    source.subr = [&](size_t n) { return bytes(subrs.at(n)); };
    auto g = type1Glyph(source, name, cost);
    return keep(ip, std::move(key), std::move(g), cost);
}

// Un glyphe d'une police CID aux programmes Type 1 : la table des CID donne sa police (FDArray) et sa place dans les données
GlyphPtr cidType1(Interp& ip, const Dict* font, std::string_view data, uint32_t cid, size_t& cost)
{
    const auto count = [&](const Dict* d, const char* k, double most) { return static_cast<size_t>(std::clamp(numberOf(ip, d, k).value_or(0), 0.0, most)); };
    const auto at = [&](size_t offset, size_t bytes) -> size_t { return offset + bytes <= data.size() ? codeValue(data.substr(offset, bytes)) : 0; };
    const auto between = [&](size_t from, size_t to) { return from < to && to <= data.size() ? std::optional(data.substr(from, to - from)) : std::nullopt; };
    const size_t fdBytes = count(font, "FDBytes", 4), gdBytes = count(font, "GDBytes", 4), entry = count(font, "CIDMapOffset", 1e9) + cid * (fdBytes + gdBytes);
    if (cid >= count(font, "CIDCount", 65536)) return nullptr;
    const Obj fd = ip.get(font, "FDArray").at(at(entry, fdBytes));
    if (!fd.isDict()) return nullptr;
    const Obj priv = ip.get(fd.d, "Private");
    Type1Source source;
    size_t map = 0, subrs = 0, sdBytes = 0;
    if (priv.isDict()) {
        source.lenIV = toInt(numberOf(ip, priv.d, "lenIV").value_or(4));
        map = count(priv.d, "SubrMapOffset", 1e9);
        subrs = count(priv.d, "SubrCount", 1e6);
        sdBytes = count(priv.d, "SDBytes", 4);
    }
    source.charstring = [&](std::string_view) { return between(at(entry + fdBytes, gdBytes), at(entry + 2 * fdBytes + gdBytes, gdBytes)); };
    source.subr = [&](size_t n) { return n < subrs ? between(at(map + n * sdBytes, sdBytes), at(map + (n + 1) * sdBytes, sdBytes)) : std::nullopt; };
    const GlyphPtr g = type1Glyph(source, "", cost);
    const M m = ip.find(fd.d, "FontMatrix") ? fontMatrix(ip, fd.d) : M();
    if (!g || m.v == M().v) return g;
    Glyph moved;
    for (const Seg& s : g->path) moved.path.push_back(s.map(m));
    moved.width = m.delta(g->width.x, g->width.y);
    return std::make_shared<const Glyph>(std::move(moved));
}

// Le glyphe d'un CID : CFF (CIDFontType 0) ou TrueType (CIDFontType 2, par CIDMap)
GlyphPtr cidOutline(Interp& ip, const Dict* font, uint32_t cid)
{
    if (ip.find(font, kMissing)) return nullptr;
    std::pair key{fontKey(ip, font), std::string("\0cid", 4) + std::to_string(cid)};
    if (const auto it = ip.fonts->glyphs.find(key); it != ip.fonts->glyphs.end()) return it->second;
    size_t cost = 0;
    GlyphPtr g;
    if (const auto [set, k] = cffOf(ip, font); set) {
        uint32_t gid = 0;
        if (k < set->fonts.size())
            if (const auto it = set->fonts[k].byCid.find(cid); it != set->fonts[k].byCid.end()) gid = it->second;
        g = set->glyph(k, gid, cost);
    } else if (const Obj data = ip.get(font, kCidData); data.isStr()) g = cidType1(ip, font, data.bytes(), cid, cost);
    else if (numberOf(ip, font, "CIDFontType") == 2.0) {
        const Obj map = ip.get(font, "CIDMap");
        double gid = cid;
        if (map.t == Obj::T::Int) gid += static_cast<double>(map.i);
        else if (map.isDict()) {
            const Obj* v = map.d->find(ip.key(Obj::integer(cid)));
            gid = v && v->isNum() ? v->num() : 0;
        } else if (map.isStr() || map.isArr()) { // GDBytes octets par CID, d'une chaîne à la suivante
            const auto size = static_cast<size_t>(std::clamp(numberOf(ip, font, "GDBytes").value_or(2), 1.0, 4.0));
            size_t at = size_t{cid} * size;
            gid = 0;
            const size_t count = map.isStr() ? 1 : map.len;
            ip.charge(count / 4 + 1);
            for (size_t i = 0; i < count; ++i) {
                const Obj s = map.isStr() ? map : map.at(i);
                if (!s.isStr()) continue;
                if (at >= s.len) {
                    at -= s.len;
                    continue;
                }
                gid = static_cast<double>(codeValue(s.bytes().substr(at, size)));
                break;
            }
        }
        if (const auto data = sfntsOf(ip, font); data && gid >= 0 && gid <= 65535) g = trueTypeGlyph(*data, static_cast<uint32_t>(gid), cost);
    }
    return keep(ip, std::move(key), std::move(g), cost);
}

// ---------- Texte montré ----------

struct Job {
    uint32_t code = 0;
    Dict* leaf = nullptr;
    M fm;                        // du glyphe à l'espace du texte
    std::optional<uint32_t> cid; // sinon le code
};

// Les glyphes d'une chaîne dans une police composite
std::vector<Job> decode(Interp& ip, Dict* font, std::string_view s)
{
    const M fm = fontMatrix(ip, font);
    std::vector<Dict*> desc;
    if (const Obj a = ip.get(font, "FDepVector"); a.isArr())
        for (size_t i = 0; i < std::min<size_t>(a.len, 256); ++i)
            if (a.at(i).isDict()) desc.push_back(a.at(i).d);
    if (desc.empty()) raise("invalidfont");
    std::vector<Job> out;
    if (numberOf(ip, font, "FMapType") == 2.0) { // un numéro de police, puis un code dans celle-ci
        for (size_t i = 0; i + 1 < s.size(); i += 2) {
            const auto f = static_cast<uint8_t>(s[i]), c = static_cast<uint8_t>(s[i + 1]);
            Dict* leaf = f < desc.size() ? desc[f] : desc[0];
            out.push_back({c, leaf, fontMatrix(ip, leaf).then(fm), std::nullopt});
        }
        return out;
    }
    const Obj d = ip.get(font, "CMap");
    const auto cmap = d.isDict() ? cmapOf(ip, d.d) : std::nullopt;
    const M m = fontMatrix(ip, desc[0]).then(fm);
    uint64_t cost = 0; // chaque code se cherche dans les étendues du CMap et de ses parents
    eachCMap(*ip.fonts, cmap, [&](const CMap& map) {
        cost += map.ranges.size() + map.codespace.size();
        return false;
    });
    for (size_t i = 0; i < s.size();) {
        ip.charge(cost / 16 + 1);
        const size_t n = codeLength(*ip.fonts, cmap, s.substr(i));
        const std::string_view code = s.substr(i, n);
        out.push_back({static_cast<uint32_t>(codeValue(code)), desc[0], m, cidOf(*ip.fonts, cmap, code)});
        i += n;
    }
    return out;
}

// Le point courant dans l'espace utilisateur
Pt userPoint(Interp& ip)
{
    if (!ip.gs.cur) raise("nocurrentpoint");
    const auto inv = ip.gs.ctm.inv();
    if (!inv) raise("undefinedresult");
    return inv->apply(*ip.gs.cur);
}

void advance(Interp& ip, double dx, double dy)
{
    if (!ip.gs.cur) return;
    const Pt d = ip.gs.ctm.delta(dx, dy);
    ip.gs.cur->x += d.x;
    ip.gs.cur->y += d.y;
}

// Un glyphe Type 3 au point courant, par sa procédure ; son avance dans l'espace du glyphe
Pt type3Glyph(Interp& ip, Dict* font, uint8_t code, const std::string& name)
{
    const Pt at = userPoint(ip);
    const M fm = fontMatrix(ip, font);
    Pt width;
    ip.runBody([&] {
        ip.gs.ctm = fm.then(M{{1, 0, 0, 1, at.x, at.y}}).then(ip.gs.ctm);
        newPath(ip);
        ip.gs.charWidth.reset();
        const bool byName = ip.find(font, "BuildGlyph");
        const Obj proc = ip.get(font, byName ? "BuildGlyph" : "BuildChar");
        if (proc.t == Obj::T::Null) return;
        ip.push(Obj::dict(font));
        ip.push(byName ? ip.lit(name) : Obj::integer(code));
        ip.call(proc);
        width = ip.gs.charWidth.value_or(Pt{});
    });
    return width;
}

// Montre (ou mesure) un glyphe ; son avance dans l'espace du glyphe
Pt showGlyph(Interp& ip, const Job& job, const std::string& name, bool draw, bool vertical)
{
    Dict* leaf = job.leaf;
    const auto code = job.code <= 255 ? static_cast<uint8_t>(job.code) : uint8_t{0};
    if (!job.cid && fontType(ip, leaf) == 3) {
        ip.charge(kGlyphSteps);
        if (draw && ip.gs.cur) return type3Glyph(ip, leaf, code, name);
        Pt width; // mesuré sans rien peindre
        ip.runBody([&] {
            ip.gs.nullDev = true;
            if (!ip.gs.cur) ip.gs.cur = Pt{};
            width = type3Glyph(ip, leaf, code, name);
        });
        return width;
    }
    const GlyphPtr g = job.cid ? cidOutline(ip, leaf, *job.cid) : outline(ip, leaf, name);
    ip.charge(g && g->path.empty() ? 1 : kGlyphSteps); // une espace avance sans rien coûter
    std::optional<std::pair<Pt, Pt>> down;
    if (vertical) {
        const double em = 1 / std::max(std::abs(fontMatrix(ip, leaf).v[3]), 1e-9);
        down = verticalMetrics(ip, leaf, job.cid.value_or(0), g ? g->width.x : em, em);
    }
    if (g && draw && !g->path.empty() && ip.gs.cur) {
        ip.chargePath(g->path.size());
        const Pt at = userPoint(ip), v = down ? down->second : Pt{};
        const M m = M{{1, 0, 0, 1, -v.x, -v.y}}.then(job.fm).then(M{{1, 0, 0, 1, at.x, at.y}}).then(ip.gs.ctm);
        SegPath path;
        path.reserve(g->path.size());
        for (const Seg& s : g->path) path.push_back(s.map(m));
        if (ip.charpath) {
            if (ip.gs.path.size() + path.size() > kMaxPath) fatal(translate("core", "Un tracé du programme PostScript a trop de points."));
            ip.gs.path.insert(ip.gs.path.end(), path.begin(), path.end());
        } else fillPath(ip, path, false);
    }
    if (const Obj* missing = draw && !ip.gs.nullDev ? ip.find(leaf, kMissing) : nullptr) {
        const std::string font = lossy(textOf(*missing));
        if (g) ip.warn(arg(translate("core", "La police « %1 » n'est pas dans le fichier : une autre la remplace."), font));
        else if (name != ".notdef") ip.warn(arg(translate("core", "La police « %1 » n'est pas dans le fichier : une partie de son texte n'est pas dessinée."), font));
    }
    if (down) return down->first;
    return g && !ip.find(leaf, "Metrics") ? g->width : estimatedWidth(ip, leaf, code, name);
}

// Ce qu'un glyphe ajoute à son avance (ou, avec replace, son avance entière)
using PerGlyph = std::function<Pt(uint32_t code, size_t index)>;

Pt showString(Interp& ip, std::string_view s, bool draw, const PerGlyph& extra = {}, bool replace = false)
{
    Dict* font = ip.gs.font;
    if (!font) raise("invalidfont");
    const bool vertical = isVertical(ip, font);
    ip.alloc(s.size() * kGlyphJobBytes);
    std::vector<Job> jobs;
    if (fontType(ip, font) == 0) jobs = decode(ip, font, s);
    else {
        const M fm = fontMatrix(ip, font);
        for (const char c : s) jobs.push_back({static_cast<uint8_t>(c), font, fm, std::nullopt});
    }
    Pt total;
    for (size_t i = 0; i < jobs.size(); ++i) {
        const Job& job = jobs[i];
        const Pt w = showGlyph(ip, job, job.cid ? std::string() : glyphName(ip, job.leaf, static_cast<uint8_t>(job.code)), draw, vertical);
        Pt step = replace ? Pt{} : job.fm.delta(w.x, w.y);
        if (extra) {
            const Pt e = extra(job.code, i);
            step.x += e.x;
            step.y += e.y;
        }
        total.x += step.x;
        total.y += step.y;
        if (draw) advance(ip, step.x, step.y);
    }
    return total;
}

std::string shown(Interp& ip) // une copie : une procédure de glyphe peut changer la chaîne
{
    const Obj s = ip.popStr();
    ip.alloc(s.len);
    return std::string(s.bytes());
}

void show(Interp& ip)
{
    const std::string s = shown(ip);
    if (!ip.gs.cur) raise("nocurrentpoint");
    showString(ip, s, true);
}

void ashow(Interp& ip)
{
    const std::string s = shown(ip);
    const double ay = ip.popNum(), ax = ip.popNum();
    showString(ip, s, true, [&](uint32_t, size_t) { return Pt{ax, ay}; });
}

void widthshow(Interp& ip)
{
    const std::string s = shown(ip);
    const int64_t ch = ip.popInt();
    const double cy = ip.popNum(), cx = ip.popNum();
    showString(ip, s, true, [&](uint32_t c, size_t) { return c == ch ? Pt{cx, cy} : Pt{}; });
}

void awidthshow(Interp& ip)
{
    const std::string s = shown(ip);
    const double ay = ip.popNum(), ax = ip.popNum();
    const int64_t ch = ip.popInt();
    const double cy = ip.popNum(), cx = ip.popNum();
    showString(ip, s, true, [&](uint32_t c, size_t) { return c == ch ? Pt{cx + ax, cy + ay} : Pt{ax, ay}; });
}

// Une chaîne de nombres codée : 149, la représentation, le nombre d'éléments sur deux octets, puis les nombres
std::vector<double> encodedNumbers(std::string_view s)
{
    if (s.size() < 4 || static_cast<uint8_t>(s[0]) != 149) raise("typecheck");
    const int rep = static_cast<uint8_t>(s[1]);
    const bool little = rep >= 128;
    const int kind = rep & 127;
    const size_t size = kind < 32 || kind == 48 || kind == 49 ? 4 : kind < 48 ? 2 : 0;
    if (!size) raise("typecheck");
    const auto read = [&](size_t at, size_t n) {
        uint32_t v = 0;
        for (size_t k = 0; k < n; ++k) v = v << 8 | static_cast<uint8_t>(s[at + (little ? n - 1 - k : k)]);
        return v;
    };
    std::vector<double> out;
    const size_t count = read(2, 2);
    for (size_t i = 0; i < count && 4 + (i + 1) * size <= s.size(); ++i) {
        const uint32_t v = read(4 + i * size, size);
        if (kind >= 48) out.push_back(static_cast<double>(std::bit_cast<float>(v)));
        else out.push_back(std::ldexp(size == 4 ? static_cast<double>(static_cast<int32_t>(v)) : static_cast<double>(static_cast<int16_t>(v)), -(kind & (size == 4 ? 31 : 15))));
    }
    return out;
}

// xshow, yshow, xyshow : des avances données remplacent les chasses
void explicitShow(Interp& ip, bool xs, bool ys)
{
    const Obj list = ip.pop();
    if (!list.isArr() && !list.isStr()) raise("typecheck");
    ip.alloc(size_t{list.len} * sizeof(double));
    const std::vector<double> steps = list.isArr() ? numbers(list) : encodedNumbers(list.bytes());
    const std::string s = shown(ip);
    if (!ip.gs.cur) raise("nocurrentpoint");
    const auto at = [&](size_t i) { return i < steps.size() ? steps[i] : 0.0; };
    showString(ip, s, true, [&](uint32_t, size_t i) { return xs && ys ? Pt{at(2 * i), at(2 * i + 1)} : xs ? Pt{at(i), 0} : Pt{0, at(i)}; }, true);
}

void kshow(Interp& ip)
{
    const std::string s = shown(ip);
    const Obj proc = ip.pop();
    for (size_t i = 0; i < s.size(); ++i) {
        showString(ip, std::string_view(s).substr(i, 1), true);
        if (i + 1 == s.size()) break;
        ip.pushInt(static_cast<uint8_t>(s[i]));
        ip.pushInt(static_cast<uint8_t>(s[i + 1]));
        ip.call(proc);
    }
}

void cshow(Interp& ip)
{
    const std::string s = shown(ip);
    const Obj proc = ip.pop();
    for (size_t i = 0; i < s.size(); ++i) {
        const Pt w = showString(ip, std::string_view(s).substr(i, 1), false);
        ip.pushInt(static_cast<uint8_t>(s[i]));
        ip.pushNum(w.x);
        ip.pushNum(w.y);
        ip.call(proc);
    }
}

void glyphshow(Interp& ip)
{
    const Obj which = ip.pop();
    Dict* font = ip.gs.font;
    if (!font) raise("invalidfont");
    if (!ip.gs.cur) raise("nocurrentpoint");
    Job job{0, font, fontMatrix(ip, font), std::nullopt};
    if (which.isNum()) job.cid = static_cast<uint32_t>(std::clamp(which.num(), 0.0, 4294967295.0));
    else if (!which.isName()) raise("typecheck");
    const Pt w = showGlyph(ip, job, which.isName() ? *which.n : std::string(), true, false);
    const Pt step = job.fm.delta(w.x, w.y);
    advance(ip, step.x, step.y);
}

void stringwidth(Interp& ip)
{
    const std::string s = shown(ip);
    const Pt w = showString(ip, s, false);
    ip.pushNum(w.x);
    ip.pushNum(w.y);
}

void charpath(Interp& ip)
{
    ip.popBool();
    const std::string s = shown(ip);
    const bool saved = std::exchange(ip.charpath, true);
    try {
        showString(ip, s, true);
    } catch (...) {
        ip.charpath = saved;
        throw;
    }
    ip.charpath = saved;
    if (ip.gs.cur) { // le tracé finit au point avancé
        ip.gs.path.push_back(Seg::move(*ip.gs.cur));
        ip.gs.start = ip.gs.cur;
    }
}

void setcharwidth(Interp& ip)
{
    const double wy = ip.popNum(), wx = ip.popNum();
    ip.gs.charWidth = Pt{wx, wy};
}

// ---------- Dictionnaires de police ----------

// Une copie dont la FontMatrix est multipliée par m
Dict* transformed(Interp& ip, const Dict* font, const M& m)
{
    ip.alloc(font->size() * sizeof(Dict::Entry));
    ip.charge(font->size() / 4 + 1);
    Dict* copy = ip.dict(font->size() + 2);
    for (const Dict::Entry& e : font->entries)
        if (e.live) copy->put(e.k, e.key, e.value);
    ip.put(copy, "FontMatrix", ip.matrix(fontMatrix(ip, font).then(m)));
    ip.put(copy, "FID", Obj::of(Obj::T::FontId, static_cast<int64_t>(ip.nextFid++)));
    return copy;
}

M scaled(double s) { return M{{s, 0, 0, s, 0, 0}}; }

Dict* missingFont(Interp& ip, const std::string& name)
{
    Dict* d = ip.dict(12);
    ip.put(d, "FontName", ip.lit(name));
    ip.put(d, "FontType", Obj::integer(1));
    ip.put(d, "FontMatrix", ip.matrix(scaled(0.001)));
    ip.put(d, "FontBBox", ip.arr({Obj::integer(0), Obj::integer(-200), Obj::integer(1000), Obj::integer(900)}));
    ip.put(d, "PaintType", Obj::integer(0));
    if (name == "Symbol" || dingbats(name)) {
        std::vector<Obj> v;
        for (const std::string_view n : name == "Symbol" ? symbolEncoding() : dingbatsEncoding()) v.push_back(ip.lit(n));
        ip.put(d, "Encoding", ip.arr(std::move(v)));
    } else ip.put(d, "Encoding", ip.get(ip.systemdict, "StandardEncoding"));
    ip.put(d, "CharStrings", Obj::dict(ip.dict(1)));
    ip.put(d, "Private", Obj::dict(ip.dict(1)));
    ip.put(d, kMissing, ip.lit(name));
    addFid(ip, d);
    return d;
}

void definefont(Interp& ip)
{
    Dict* d = ip.popDict();
    const Obj k = ip.pop();
    addFid(ip, d);
    if (!ip.fontdir->put(ip.key(k), k, Obj::dict(d))) ip.alloc(sizeof(Dict::Entry));
    ip.push(Obj::dict(d));
}

void scalefont(Interp& ip)
{
    const double s = ip.popNum();
    ip.push(Obj::dict(transformed(ip, ip.popDict(), scaled(s))));
}

void makefont(Interp& ip)
{
    const M m = ip.popMatrix();
    ip.push(Obj::dict(transformed(ip, ip.popDict(), m)));
}

void selectfont(Interp& ip)
{
    const Obj size = ip.pop();
    if (!size.isArr() && !size.isNum()) raise("typecheck");
    const M m = size.isArr() ? matrixOf(size) : scaled(size.num());
    const Obj k = ip.pop();
    ip.gs.font = transformed(ip, k.isDict() ? k.d : findFont(ip, k), m);
}
} // namespace

void addFid(Interp& ip, Dict* font)
{
    if (!ip.find(font, "FID")) ip.put(font, "FID", Obj::of(Obj::T::FontId, static_cast<int64_t>(ip.nextFid++)));
}

Dict* findFont(Interp& ip, const Obj& o)
{
    const Key k = ip.key(o);
    if (const Obj* v = ip.fontdir->find(k); v && v->isDict()) return v->d;
    if (const Obj fonts = ip.get(ip.resources, "Font"); fonts.isDict())
        if (const Obj* v = fonts.d->find(k); v && v->isDict()) return v->d;
    // Un programme Type 1 peut laisser son dictionnaire ouvert après eexec sans definefont
    for (size_t i = ip.d.size(); i-- > 0;) {
        const Obj name = ip.get(ip.d[i], "FontName");
        if (name.t == Obj::T::Null || !(ip.key(name) == k) || !ip.find(ip.d[i], "CharStrings")) continue;
        addFid(ip, ip.d[i]);
        return ip.d[i];
    }
    const std::string name = textOf(o);
    if (Dict* d = composeByName(ip, name)) return d;
    Dict* d = missingFont(ip, name);
    ip.fontdir->put(k, o, Obj::dict(d));
    return d;
}

void installFonts(Interp& ip)
{
    for (const auto& [name, table] : {std::pair{"StandardEncoding", &standardEncoding()}, {"ISOLatin1Encoding", &isoLatin1Encoding()}}) {
        std::vector<Obj> v;
        for (const std::string_view n : *table) v.push_back(ip.lit(n));
        ip.put(ip.systemdict, name, ip.arr(std::move(v)));
    }
    // Les ProcSet que demandent les EPS, et les CMap d'identité
    Dict* procsets = category(ip, "ProcSet");
    const auto add = [&](Dict* d, const char* name) {
        if (const Obj* v = ip.find(ip.systemdict, name)) ip.put(d, name, Obj(*v));
    };
    Dict* init = ip.dict(2);
    add(init, "StartData");
    ip.put(procsets, "FontSetInit", Obj::dict(init));
    Dict* cid = ip.dict(24);
    for (const char* n : {"begincmap", "endcmap", "usecmap", "begincodespacerange", "endcodespacerange", "begincidrange", "endcidrange", "begincidchar", "endcidchar",
                          "beginbfchar", "endbfchar", "beginbfrange", "endbfrange", "beginnotdefrange", "endnotdefrange", "beginnotdefchar", "endnotdefchar", "usefont"})
        add(cid, n);
    ip.put(procsets, "CIDInit", Obj::dict(cid));
    for (const char* n : {"Identity-H", "Identity-V"}) ip.put(category(ip, "CMap"), n, Obj::dict(identity(ip, n)));
}

void fontOps(std::vector<Op>& t)
{
    const std::initializer_list<Op> ops = {
        {"findfont", [](Interp& ip) { ip.push(Obj::dict(findFont(ip, ip.pop()))); }},
        {"definefont", definefont},
        {"undefinefont", [](Interp& ip) { ip.fontdir->remove(ip.key(ip.pop())); }},
        {"scalefont", scalefont},
        {"makefont", makefont},
        {"setfont", [](Interp& ip) { ip.gs.font = ip.popDict(); }},
        {"currentfont", [](Interp& ip) { ip.push(Obj::dict(ip.gs.font ? ip.gs.font : findFont(ip, ip.lit("Courier")))); }},
        {"rootfont", [](Interp& ip) { ip.push(Obj::dict(ip.gs.font ? ip.gs.font : findFont(ip, ip.lit("Courier")))); }},
        {"selectfont", selectfont},
        {"show", show},
        {"ashow", ashow},
        {"widthshow", widthshow},
        {"awidthshow", awidthshow},
        {"xshow", [](Interp& ip) { explicitShow(ip, true, false); }},
        {"yshow", [](Interp& ip) { explicitShow(ip, false, true); }},
        {"xyshow", [](Interp& ip) { explicitShow(ip, true, true); }},
        {"kshow", kshow},
        {"cshow", cshow},
        {"glyphshow", glyphshow},
        {"stringwidth", stringwidth},
        {"charpath", charpath},
        {"setcharwidth", setcharwidth},
        {"setcachedevice", [](Interp& ip) { for (int i = 0; i < 4; ++i) ip.popNum(); setcharwidth(ip); }},
        {"setcachedevice2", [](Interp& ip) { for (int i = 0; i < 8; ++i) ip.popNum(); setcharwidth(ip); }}, // les chasses horizontales
        {"StartData", startData},
        {"composefont", composefont},
        {"begincmap", [](Interp&) {}},
        {"endcmap", endcmap},
        {"usecmap", usecmap},
        {"usefont", [](Interp& ip) { ip.pop(); }}, // une seule police sous chaque CMap
        {"begincodespacerange", beginBlock},
        {"endcodespacerange", endcodespacerange},
        {"begincidrange", beginBlock},
        {"endcidrange", endcidrange},
        {"begincidchar", beginBlock},
        {"endcidchar", endcidchar},
        {"beginbfchar", beginBlock},
        {"endbfchar", endBlock},
        {"beginbfrange", beginBlock},
        {"endbfrange", endBlock},
        {"beginnotdefrange", beginBlock},
        {"endnotdefrange", endBlock},
        {"beginnotdefchar", beginBlock},
        {"endnotdefchar", endBlock},
    };
    t.insert(t.end(), ops);
}

} // namespace img::ps

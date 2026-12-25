// Les programmes de glyphes : chaînes chiffrées Type 1 (Adobe Type 1 Font Format), jeux de polices CFF et chaînes Type 2
// (notes techniques 5176 et 5177 d'Adobe), contours TrueType des polices Type 42 (note 5012). Porté de craft-libs,
// crates/ps/src/read : type1.rs, cff.rs, type42.rs (dont le lecteur TrueType est écrit ici).
#include "postscriptfont.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <locale>
#include <sstream>

namespace img::ps {

namespace {
constexpr size_t kMaxType1Ops = 100'000;
constexpr int kMaxType1Depth = 12;
constexpr size_t kMaxCffEntries = 1'000'000; // entrées d'index, sur tout le jeu de polices
constexpr size_t kMaxCffOps = 200'000;
constexpr int kMaxCffDepth = 10;
constexpr size_t kMaxTrueTypePoints = 200'000;

std::string decrypted(std::string_view data, int64_t lenIV)
{
    if (lenIV < 0) return std::string(data);
    uint16_t r = 4330;
    std::string out;
    out.reserve(data.size());
    for (const char ch : data) {
        const auto c = static_cast<uint8_t>(ch);
        out.push_back(static_cast<char>(c ^ (r >> 8)));
        r = static_cast<uint16_t>((c + r) * 52845u + 22719u);
    }
    return out.substr(std::min<size_t>(static_cast<size_t>(lenIV), out.size()));
}

double byteAt(std::string_view s, size_t i) { return static_cast<uint8_t>(s[i]); }

// Le tracé en cours de construction d'un glyphe
struct Pen {
    SegPath path;
    Pt at;
    bool open = false;

    void start()
    {
        if (!open) path.push_back(Seg::move(at));
        open = true;
    }
    void move(Pt p)
    {
        if (open) path.push_back(Seg::close());
        path.push_back(Seg::move(at = p));
        open = true;
    }
    void line(Pt p)
    {
        start();
        path.push_back(Seg::line(at = p));
    }
    void curve(Pt a, Pt b, Pt c)
    {
        start();
        path.push_back(Seg::curve(a, b, at = c));
    }
    void close()
    {
        if (open) path.push_back(Seg::close());
        open = false;
    }
    // Courbe donnée par ses écarts successifs
    void relative(double a, double b, double c, double d, double e, double f)
    {
        const Pt p1{at.x + a, at.y + b}, p2{p1.x + c, p1.y + d};
        curve(p1, p2, {p2.x + e, p2.y + f});
    }
};

// ---------- Type 1 ----------

struct Type1Run {
    Pen pen;
    Pt width, sb;
    std::vector<double> stack, ps;
    std::optional<std::vector<Pt>> flex;
    bool done = false;

    void move(double dx, double dy)
    {
        const Pt p{pen.at.x + dx, pen.at.y + dy};
        if (flex) flex->push_back(pen.at = p);
        else pen.move(p);
    }
};

bool runType1(const Type1Source& font, std::string_view code, Type1Run& run, int depth, size_t& ops)
{
    if (depth > kMaxType1Depth) return false;
    for (size_t i = 0; i < code.size() && !run.done;) {
        if (++ops > kMaxType1Ops || run.stack.size() > 64) return false;
        const int v = static_cast<uint8_t>(code[i++]);
        if (v >= 32) {
            if (v <= 246) run.stack.push_back(v - 139);
            else if (v <= 254) {
                if (i >= code.size()) return false;
                const double w = byteAt(code, i++);
                run.stack.push_back(v <= 250 ? (v - 247) * 256.0 + w + 108 : -(v - 251) * 256.0 - w - 108);
            } else {
                if (code.size() - i < 4) return false;
                uint32_t n = 0;
                for (int k = 0; k < 4; ++k) n = n << 8 | static_cast<uint8_t>(code[i++]);
                run.stack.push_back(static_cast<int32_t>(n));
            }
            continue;
        }
        const std::vector<double> s = std::exchange(run.stack, {});
        const auto a = [&](size_t k) { return k < s.size() ? s[k] : 0.0; };
        const size_t n = s.size();
        switch (v) {
        case 4: run.move(0, a(0)); break;
        case 5: run.pen.line({run.pen.at.x + a(0), run.pen.at.y + a(1)}); break;
        case 6: run.pen.line({run.pen.at.x + a(0), run.pen.at.y}); break;
        case 7: run.pen.line({run.pen.at.x, run.pen.at.y + a(0)}); break;
        case 8: run.pen.relative(a(0), a(1), a(2), a(3), a(4), a(5)); break;
        case 9: run.pen.close(); break;
        case 10: { // callsubr : les opérandes du dessous restent pour lui
            if (!n || !(s.back() >= 0 && s.back() < 1e6)) return false;
            run.stack.assign(s.begin(), s.end() - 1);
            const auto sub = font.subr(static_cast<size_t>(s.back()));
            if (!sub) return false;
            const std::string plain = decrypted(*sub, font.lenIV);
            ops += plain.size() / 16;
            if (!runType1(font, plain, run, depth + 1, ops)) return false;
            break;
        }
        case 11: run.stack = s; return true;
        case 12: {
            if (i >= code.size()) return false;
            switch (static_cast<uint8_t>(code[i++])) {
            case 6: { // seac : un caractère accentué fait de deux glyphes de StandardEncoding
                const auto part = [&](double c, Type1Run& r) {
                    if (!(c >= 0 && c < 256)) return false;
                    const auto cs = font.charstring(standardEncoding()[static_cast<size_t>(c)]);
                    return cs && runType1(font, decrypted(*cs, font.lenIV), r, depth + 1, ops);
                };
                Type1Run base, accent;
                if (!part(a(3), base) || !part(a(4), accent)) return false;
                const M shift{{1, 0, 0, 1, a(1) - a(0) + run.sb.x, a(2)}};
                run.pen.path.insert(run.pen.path.end(), base.pen.path.begin(), base.pen.path.end());
                for (const Seg& seg : accent.pen.path) run.pen.path.push_back(seg.map(shift));
                run.done = true;
                break;
            }
            case 7:
                run.sb = run.pen.at = {a(0), a(1)};
                run.width = {a(2), a(3)};
                break;
            case 12: { // div
                const double d = n ? s[n - 1] : 0, q = d != 0 && n > 1 ? s[n - 2] / d : 0;
                run.stack.assign(s.begin(), s.end() - static_cast<std::ptrdiff_t>(std::min<size_t>(n, 2)));
                run.stack.push_back(q);
                break;
            }
            case 16: { // callothersubr : flex (0 à 2) et le remplacement des indications (3) se font ici
                const size_t left = n > 2 ? n - 2 : 0;
                const auto other = n ? toInt(s[n - 1]) : 0;
                const auto argc = static_cast<size_t>(std::clamp<int64_t>(n > 1 ? toInt(s[n - 2]) : 0, 0, static_cast<int64_t>(left)));
                run.stack.assign(s.begin(), s.begin() + static_cast<std::ptrdiff_t>(left - argc));
                if (other == 1) run.flex.emplace();
                else if (other == 0) {
                    if (const auto pts = std::exchange(run.flex, std::nullopt); pts && pts->size() >= 7) {
                        const auto& p = *pts;
                        run.pen.curve(p[1], p[2], p[3]);
                        run.pen.curve(p[4], p[5], p[6]);
                    }
                    run.ps = {run.pen.at.y, run.pen.at.x}; // pour « pop pop setcurrentpoint »
                } else if (other != 2) run.ps.assign(s.rend() - static_cast<std::ptrdiff_t>(left), s.rend() - static_cast<std::ptrdiff_t>(left - argc));
                break;
            }
            case 17: // pop
                run.stack = s;
                run.stack.push_back(run.ps.empty() ? 0 : run.ps.back());
                if (!run.ps.empty()) run.ps.pop_back();
                break;
            case 33: run.pen.at = {a(0), a(1)}; break;
            default: break;
            }
            break;
        }
        case 13:
            run.sb = run.pen.at = {a(0), 0};
            run.width = {a(1), 0};
            break;
        case 14:
            run.pen.close();
            run.done = true;
            break;
        case 21: run.move(a(0), a(1)); break;
        case 22: run.move(a(0), 0); break;
        case 30: run.pen.relative(0, a(0), a(1), a(2), a(3), 0); break;
        case 31: run.pen.relative(a(0), 0, a(1), a(2), 0, a(3)); break;
        default: break; // les indications
        }
    }
    return true;
}
} // namespace

GlyphPtr type1Glyph(const Type1Source& font, std::string_view name, size_t& cost)
{
    auto cs = font.charstring(name);
    if (!cs) cs = font.charstring(".notdef");
    if (!cs) return nullptr;
    Type1Run run;
    const std::string plain = decrypted(*cs, font.lenIV);
    cost = plain.size() / 16;
    if (!runType1(font, plain, run, 0, cost)) return nullptr;
    run.pen.close();
    cost += run.pen.path.size();
    return std::make_shared<Glyph>(Glyph{std::move(run.pen.path), run.width});
}

// ---------- CFF ----------

namespace {
using Ranges = std::vector<CffSet::Range>;

std::optional<size_t> bigEndian(std::string_view d, size_t at, size_t size)
{
    if (at > d.size() || d.size() - at < size) return std::nullopt;
    size_t v = 0;
    for (size_t k = 0; k < size; ++k) v = v << 8 | static_cast<uint8_t>(d[at + k]);
    return v;
}

// Un INDEX : ses entrées, et la position qui le suit. left : les entrées encore permises
bool cffIndex(std::string_view d, size_t at, Ranges& out, size_t& end, size_t& left)
{
    const auto count = bigEndian(d, at, 2);
    if (!count) return false;
    end = at + 2;
    if (*count == 0) return true;
    const auto size = bigEndian(d, at + 2, 1);
    if (!size || *size < 1 || *size > 4 || *count > left) return false;
    left -= *count;
    const size_t offsets = at + 3, data = offsets + (*count + 1) * *size - 1;
    auto prev = bigEndian(d, offsets, *size);
    for (size_t i = 1; i <= *count; ++i) {
        const auto next = bigEndian(d, offsets + i * *size, *size);
        if (!prev || !next || *next < *prev || data > d.size() || *next > d.size() - data) return false;
        out.emplace_back(data + *prev, data + *next);
        prev = next;
    }
    end = data + *prev;
    return true;
}

double parseReal(const std::string& s)
{
    std::istringstream in(s);
    in.imbue(std::locale::classic());
    double v = 0;
    in >> v;
    return in.fail() || !std::isfinite(v) ? 0 : v;
}

using CffDict = std::vector<std::pair<int, std::vector<double>>>;

CffDict cffDict(std::string_view d)
{
    CffDict out;
    std::vector<double> ops;
    const auto next = [&](size_t& i) { return i < d.size() ? static_cast<uint8_t>(d[i++]) : (++i, uint8_t{0}); };
    for (size_t i = 0; i < d.size() && ops.size() <= 64;) {
        const int b = next(i);
        if (b <= 21) out.emplace_back(b == 12 ? 1200 + next(i) : b, std::exchange(ops, {}));
        else if (b == 28) {
            const int hi = next(i);
            ops.push_back(static_cast<int16_t>(hi << 8 | next(i)));
        } else if (b == 29) {
            uint32_t v = 0;
            for (int k = 0; k < 4; ++k) v = v << 8 | next(i);
            ops.push_back(static_cast<int32_t>(v));
        } else if (b == 30) { // un réel, par demi-octets
            std::string s;
            for (bool more = true; more && i < d.size();) {
                const int n = next(i);
                for (const int nib : {n >> 4, n & 15}) {
                    if (nib == 15) { more = false; break; }
                    if (s.size() < 64) s += nib < 10 ? std::string(1, static_cast<char>('0' + nib)) : nib == 10 ? "." : nib == 11 ? "E" : nib == 12 ? "E-" : nib == 14 ? "-" : "";
                }
            }
            ops.push_back(parseReal(s));
        } else if (b >= 32 && b <= 246) ops.push_back(b - 139);
        else if (b >= 247 && b <= 250) ops.push_back((b - 247) * 256.0 + next(i) + 108);
        else if (b >= 251 && b <= 254) ops.push_back(-(b - 251) * 256.0 - next(i) - 108);
    }
    return out;
}

const std::vector<double>* dictFind(const CffDict& d, int op)
{
    const auto it = std::ranges::find_if(d, [&](const auto& e) { return e.first == op; });
    return it == d.end() ? nullptr : &it->second;
}

double dictNum(const CffDict& d, int op, double or_)
{
    const auto* v = dictFind(d, op);
    return v && !v->empty() ? v->front() : or_;
}

size_t offsetOf(double v) { return static_cast<size_t>(std::clamp(v, 0.0, 4e9)); }

CffSet::Private cffPrivate(std::string_view d, const CffDict& top, size_t& left)
{
    CffSet::Private p;
    const auto* v = dictFind(top, 18);
    if (!v || v->size() < 2) return p;
    const size_t size = offsetOf((*v)[0]), off = offsetOf((*v)[1]);
    if (off > d.size() || size > d.size() - off) return p;
    // Des milliers de polices peuvent montrer le même dictionnaire : sa lecture compte dans les entrées permises
    if (size / 16 > left) return p;
    left -= size / 16;
    const CffDict dict = cffDict(d.substr(off, size));
    p.defaultWidth = dictNum(dict, 20, 0);
    p.nominalWidth = dictNum(dict, 21, 0);
    size_t end = 0;
    if (dictFind(dict, 19) && !cffIndex(d, off + offsetOf(dictNum(dict, 19, 0)), p.subrs, end, left)) p.subrs.clear();
    return p;
}

// Le nom (ou le CID) de chaque glyphe
std::vector<uint32_t> cffCharset(std::string_view d, size_t at, size_t glyphs)
{
    std::vector<uint32_t> out;
    if (at <= 2) { // les jeux prédéfinis : le numéro du glyphe
        for (size_t g = 0; g < glyphs; ++g) out.push_back(static_cast<uint32_t>(g));
        return out;
    }
    out.push_back(0);
    const auto format = bigEndian(d, at, 1);
    if (!format || *format > 2) return out;
    const size_t wide = *format; // octets du nombre qui suit chaque début
    for (size_t i = at + 1; out.size() < glyphs; i += 2 + wide) {
        const auto first = bigEndian(d, i, 2), n = bigEndian(d, i + 2, wide);
        if (!first || !n) break;
        for (size_t k = 0; k <= *n && out.size() < glyphs; ++k) out.push_back(static_cast<uint32_t>(*first + k));
    }
    return out;
}

std::vector<uint8_t> cffFdSelect(std::string_view d, size_t at, size_t glyphs)
{
    std::vector<uint8_t> out(glyphs, 0);
    const auto format = bigEndian(d, at, 1);
    if (format == size_t{0}) {
        for (size_t g = 0; g < glyphs; ++g) out[g] = static_cast<uint8_t>(bigEndian(d, at + 1 + g, 1).value_or(0));
    } else if (format == size_t{3}) {
        const size_t n = bigEndian(d, at + 1, 2).value_or(0);
        for (size_t r = 0; r < n; ++r) {
            const size_t base = at + 3 + r * 3;
            const auto first = bigEndian(d, base, 2), fd = bigEndian(d, base + 2, 1), next = bigEndian(d, base + 3, 2);
            if (!first || !fd || !next) break;
            // Des étendues qui se recouvrent sont refusées : 65 535 fois 65 535 glyphes ne finiraient pas
            if (*next <= *first) break;
            for (size_t g = *first; g < std::min(*next, glyphs); ++g) out[g] = static_cast<uint8_t>(*fd);
        }
    }
    return out;
}

std::string cffName(uint32_t sid, const Ranges& strings, std::string_view d)
{
    if (sid < kCffStandardStrings) return cffStandardString(sid);
    const size_t i = sid - kCffStandardStrings;
    if (i >= strings.size() || strings[i].second - strings[i].first > 1000) return ".notdef";
    return std::string(d.substr(strings[i].first, strings[i].second - strings[i].first));
}
} // namespace

std::shared_ptr<const CffSet> CffSet::parse(std::string data)
{
    auto set = std::make_shared<CffSet>();
    set->data_ = std::move(data);
    const std::string_view d = set->data_;
    const auto header = bigEndian(d, 2, 1);
    size_t end = 0, left = kMaxCffEntries;
    Ranges names, tops, strings;
    if (!header || !cffIndex(d, *header, names, end, left) || !cffIndex(d, end, tops, end, left) || !cffIndex(d, end, strings, end, left) ||
        !cffIndex(d, end, set->gsubrs_, end, left))
        return nullptr;
    for (size_t k = 0; k < tops.size(); ++k) {
        const CffDict top = cffDict(set->bytes(tops[k]));
        Font f;
        if (k < names.size()) f.name = std::string(set->bytes(names[k]).substr(0, 1000));
        if (!dictFind(top, 17) || !cffIndex(d, offsetOf(dictNum(top, 17, 0)), f.charstrings, end, left)) return nullptr;
        const size_t glyphs = f.charstrings.size();
        const auto list = [&](int op, size_t n, std::vector<double> or_) {
            const auto* v = dictFind(top, op);
            return v && v->size() == n ? *v : or_;
        };
        f.matrix = list(1207, 6, {0.001, 0, 0, 0.001, 0, 0});
        f.box = list(5, 4, {0, 0, 1000, 1000});
        const auto charset = cffCharset(d, offsetOf(dictNum(top, 15, 0)), glyphs);
        if (const auto* ros = dictFind(top, 1230)) {
            const auto s = [&](size_t i) { return cffName(i < ros->size() ? static_cast<uint32_t>(offsetOf((*ros)[i])) : 0, strings, d); };
            f.cid = true;
            f.registry = s(0);
            f.ordering = s(1);
            f.supplement = ros->size() > 2 ? toInt((*ros)[2]) : 0;
            Ranges dicts;
            if (dictFind(top, 1236) && cffIndex(d, offsetOf(dictNum(top, 1236, 0)), dicts, end, left))
                for (const Range r : dicts) f.privates.push_back(cffPrivate(d, cffDict(set->bytes(r)), left));
            if (dictFind(top, 1237)) f.fdSelect = cffFdSelect(d, offsetOf(dictNum(top, 1237, 0)), glyphs);
            for (size_t g = 0; g < charset.size(); ++g) f.byCid[charset[g]] = static_cast<uint32_t>(g);
        } else {
            f.privates.push_back(cffPrivate(d, top, left));
            for (const uint32_t sid : charset) f.names.push_back(cffName(sid, strings, d));
            // L'encodage : Standard, ou une liste de codes
            const size_t at = offsetOf(dictNum(top, 16, 0));
            if (at == 0) {
                for (size_t code = 0; code < 256; ++code)
                    if (const auto it = std::ranges::find(f.names, standardEncoding()[code]); it != f.names.end())
                        f.encoding.emplace_back(static_cast<uint8_t>(code), static_cast<uint32_t>(it - f.names.begin()));
            } else if (at > 1) {
                const size_t format = bigEndian(d, at, 1).value_or(0) & 0x7f, n = bigEndian(d, at + 1, 1).value_or(0);
                uint32_t g = 1;
                for (size_t r = 0; r < n; ++r) {
                    const auto first = bigEndian(d, at + 2 + r * (format ? 2 : 1), 1), more = format ? bigEndian(d, at + 3 + r * 2, 1) : size_t{0};
                    if (!first || !more) break;
                    for (size_t c = 0; c <= *more; ++c) f.encoding.emplace_back(static_cast<uint8_t>(*first + c), g++);
                }
            }
        }
        set->fonts.push_back(std::move(f));
    }
    return set;
}

struct CffSet::Run {
    Pen pen;
    std::vector<double> stack;
    size_t hints = 0, ops = 0;
    std::optional<double> width;
    bool widthSeen = false, done = false;

    // Le premier opérateur qui vide la pile peut porter la chasse avant ses opérandes : la parité le dit
    void takeWidth(bool odd)
    {
        if (widthSeen) return;
        widthSeen = true;
        if (stack.empty() || (stack.size() % 2 == 1) == odd) return;
        width = stack.front();
        stack.erase(stack.begin());
    }
    void line(double dx, double dy) { pen.line({pen.at.x + dx, pen.at.y + dy}); }
};

bool CffSet::exec(std::string_view code, const Font& font, const Private& priv, Run& run, int depth) const
{
    if (depth > kMaxCffDepth) return false;
    for (size_t i = 0; i < code.size() && !run.done;) {
        if (++run.ops > kMaxCffOps || run.stack.size() > 96) return false;
        const int b = static_cast<uint8_t>(code[i++]);
        if (b >= 32 || b == 28) {
            if (b >= 32 && b <= 246) {
                run.stack.push_back(b - 139);
                continue;
            }
            const size_t size = b == 28 ? 2 : b == 255 ? 4 : 1;
            const auto v = bigEndian(code, i, size);
            if (!v) return false;
            i += size;
            run.stack.push_back(b == 28 ? static_cast<int16_t>(*v) : b == 255 ? static_cast<int32_t>(static_cast<uint32_t>(*v)) / 65536.0
                                : b <= 250 ? (b - 247) * 256.0 + static_cast<double>(*v) + 108 : -(b - 251) * 256.0 - static_cast<double>(*v) - 108);
            continue;
        }
        if (b == 10 || b == 29) { // callsubr, callgsubr
            if (run.stack.empty()) return false;
            const auto& list = b == 10 ? priv.subrs : gsubrs_;
            const int64_t n = toInt(run.stack.back()) + (list.size() < 1240 ? 107 : list.size() < 33900 ? 1131 : 32768);
            run.stack.pop_back();
            if (n < 0 || static_cast<size_t>(n) >= list.size() || !exec(bytes(list[static_cast<size_t>(n)]), font, priv, run, depth + 1)) return false;
            continue;
        }
        if (b == 11) return true;
        if (b == 1 || b == 3 || b == 18 || b == 23 || b == 19 || b == 20 || b == 21 || b == 14) run.takeWidth(false);
        if (b == 22 || b == 4) run.takeWidth(true);
        const std::vector<double> s = std::exchange(run.stack, {});
        const size_t n = s.size();
        const auto a = [&](size_t k) { return k < n ? s[k] : 0.0; };
        const auto curves = [&](size_t from, size_t count) {
            for (size_t k = from; count-- > 0; k += 6) run.pen.relative(a(k), a(k + 1), a(k + 2), a(k + 3), a(k + 4), a(k + 5));
        };
        const auto lines = [&](size_t from, size_t count) {
            for (size_t k = from; count-- > 0; k += 2) run.line(a(k), a(k + 1));
        };
        switch (b) {
        case 1: case 3: case 18: case 23: run.hints += n / 2; break;
        case 19: case 20: // hintmask, cntrmask : des vstem sous-entendus, puis les octets du masque
            run.hints += n / 2;
            i += (run.hints + 7) / 8;
            break;
        case 21: run.pen.move({run.pen.at.x + a(0), run.pen.at.y + a(1)}); break;
        case 22: run.pen.move({run.pen.at.x + a(0), run.pen.at.y}); break;
        case 4: run.pen.move({run.pen.at.x, run.pen.at.y + a(0)}); break;
        case 5: lines(0, n / 2); break;
        case 6: case 7:
            for (size_t k = 0; k < n; ++k) (b == 6) == (k % 2 == 0) ? run.line(s[k], 0) : run.line(0, s[k]);
            break;
        case 8: curves(0, n / 6); break;
        case 24: { // rcurveline
            const size_t c = n >= 2 ? (n - 2) / 6 : 0;
            curves(0, c);
            if (c * 6 + 1 < n) lines(c * 6, 1);
            break;
        }
        case 25: { // rlinecurve
            const size_t l = n >= 6 ? (n - 6) / 2 : 0;
            lines(0, l);
            if (l * 2 + 6 <= n) curves(l * 2, 1);
            break;
        }
        case 26: case 27: { // vvcurveto, hhcurveto
            const bool extra = n % 4 == 1;
            for (size_t k = extra; k + 4 <= n; k += 4) {
                const double first = extra && k == 1 ? s[0] : 0;
                if (b == 26) run.pen.relative(first, s[k], s[k + 1], s[k + 2], 0, s[k + 3]);
                else run.pen.relative(s[k], first, s[k + 1], s[k + 2], s[k + 3], 0);
            }
            break;
        }
        case 30: case 31: { // vhcurveto, hvcurveto : en alternance ; la dernière peut finir de biais
            bool horizontal = b == 31;
            for (size_t k = 0; k + 4 <= n; k += 4, horizontal = !horizontal) {
                const double extra = n - k == 5 ? s[k + 4] : 0;
                if (horizontal) run.pen.relative(s[k], 0, s[k + 1], s[k + 2], extra, s[k + 3]);
                else run.pen.relative(0, s[k], s[k + 1], s[k + 2], s[k + 3], extra);
            }
            break;
        }
        case 14:
            run.pen.close();
            if (n >= 4) { // un caractère accentué, comme seac : deux glyphes de StandardEncoding
                const auto part = [&](double c, Run& r) {
                    if (!(c >= 0 && c < 256)) return false;
                    const auto it = std::ranges::find(font.names, standardEncoding()[static_cast<size_t>(c)]);
                    if (it == font.names.end()) return false;
                    r.ops = run.ops;
                    const bool ok = exec(bytes(font.charstrings[static_cast<size_t>(it - font.names.begin())]), font, priv, r, depth + 1);
                    run.ops = r.ops;
                    r.pen.close();
                    return ok;
                };
                Run base, accent;
                if (!part(s[2], base) || !part(s[3], accent)) return false;
                run.pen.path.insert(run.pen.path.end(), base.pen.path.begin(), base.pen.path.end());
                for (const Seg& seg : accent.pen.path) run.pen.path.push_back(seg.map(M{{1, 0, 0, 1, s[0], s[1]}}));
            }
            run.done = true;
            break;
        case 12: {
            const auto e = bigEndian(code, i++, 1);
            if (!e) return false;
            if (*e == 35) curves(0, 2);
            else if (*e == 34) { // hflex : revient à la hauteur de départ
                run.pen.relative(a(0), 0, a(1), a(2), a(3), 0);
                run.pen.relative(a(4), 0, a(5), -a(2), a(6), 0);
            } else if (*e == 36) { // hflex1
                run.pen.relative(a(0), a(1), a(2), a(3), a(4), 0);
                run.pen.relative(a(5), 0, a(6), a(7), a(8), -(a(1) + a(3) + a(7)));
            } else if (*e == 37) { // flex1 : la dernière coordonnée suit la plus longue direction
                const double dx = a(0) + a(2) + a(4) + a(6) + a(8), dy = a(1) + a(3) + a(5) + a(7) + a(9);
                const bool wide = std::abs(dx) > std::abs(dy);
                curves(0, 1);
                run.pen.relative(a(6), a(7), a(8), a(9), wide ? a(10) : -dx, wide ? -dy : a(10));
            }
            break;
        }
        default: break;
        }
    }
    return true;
}

GlyphPtr CffSet::glyph(size_t k, uint32_t gid, size_t& cost) const
{
    if (k >= fonts.size() || gid >= fonts[k].charstrings.size()) return nullptr;
    const Font& f = fonts[k];
    const size_t fd = gid < f.fdSelect.size() ? f.fdSelect[gid] : 0;
    static const Private none;
    const Private& priv = fd < f.privates.size() ? f.privates[fd] : f.privates.empty() ? none : f.privates.front();
    Run run;
    const bool ok = exec(bytes(f.charstrings[gid]), f, priv, run, 0);
    cost = run.ops + run.pen.path.size();
    if (!ok) return nullptr;
    run.pen.close();
    return std::make_shared<Glyph>(Glyph{std::move(run.pen.path), {run.width ? priv.nominalWidth + *run.width : priv.defaultWidth, 0}});
}

// ---------- TrueType ----------

namespace {
class TrueType {
    std::string_view head_, loca_, glyf_, hhea_, hmtx_;
    size_t work_ = 0;

    static int signed16(std::string_view d, size_t at) { return static_cast<int16_t>(bigEndian(d, at, 2).value_or(0)); }

    std::string_view data(uint32_t gid) const
    {
        const bool wide = signed16(head_, 50) != 0;
        const size_t size = wide ? 4 : 2, unit = wide ? 1 : 2;
        const auto a = bigEndian(loca_, size_t{gid} * size, size), b = bigEndian(loca_, (size_t{gid} + 1) * size, size);
        if (!a || !b || *b <= *a || *b * unit > glyf_.size()) return {};
        return glyf_.substr(*a * unit, (*b - *a) * unit);
    }

    void contour(const std::vector<std::pair<Pt, bool>>& p, const M& m, SegPath& out) const
    {
        const size_t n = p.size();
        if (!n) return;
        const auto mid = [](Pt a, Pt b) { return Pt{(a.x + b.x) / 2, (a.y + b.y) / 2}; };
        // Le départ : un point sur la courbe, ou le milieu de deux points de contrôle
        size_t first = 0;
        while (first < n && !p[first].second) ++first;
        const bool none = first == n;
        const Pt start = none ? mid(p[n - 1].first, p[0].first) : p[first].first;
        SegPath path{Seg::move(start)};
        Pt at = start;
        const auto quad = [&](Pt c, Pt to) {
            path.push_back(Seg::curve({at.x + (c.x - at.x) * 2 / 3, at.y + (c.y - at.y) * 2 / 3}, {to.x + (c.x - to.x) * 2 / 3, to.y + (c.y - to.y) * 2 / 3}, to));
            at = to;
        };
        std::optional<Pt> control;
        const size_t from = none ? 0 : first + 1, count = none ? n : n - 1;
        for (size_t k = 0; k < count; ++k) {
            const auto& [q, on] = p[(from + k) % n];
            if (on) {
                if (control) quad(*control, q);
                else path.push_back(Seg::line(at = q));
                control.reset();
            } else {
                if (control) quad(*control, mid(*control, q));
                control = q;
            }
        }
        if (control) quad(*control, start);
        path.push_back(Seg::close());
        for (const Seg& s : path) out.push_back(s.map(m));
    }

public:
    double upem = 1000;

    bool open(std::string_view d)
    {
        const size_t n = bigEndian(d, 4, 2).value_or(0);
        for (size_t i = 0; i < n; ++i) {
            const size_t at = 12 + i * 16;
            const auto off = bigEndian(d, at + 8, 4), len = bigEndian(d, at + 12, 4);
            if (!off || !len) break;
            if (*off > d.size()) continue;
            const std::string_view tag = d.substr(at, 4), table = d.substr(*off, *len);
            for (const auto& [name, to] : {std::pair{"head", &head_}, {"loca", &loca_}, {"glyf", &glyf_}, {"hhea", &hhea_}, {"hmtx", &hmtx_}})
                if (tag == name) *to = table;
        }
        upem = std::max(1.0, static_cast<double>(bigEndian(head_, 18, 2).value_or(0)));
        return head_.size() >= 52;
    }

    double advance(uint32_t gid) const
    {
        const size_t n = bigEndian(hhea_, 34, 2).value_or(0);
        return n ? static_cast<double>(bigEndian(hmtx_, std::min<size_t>(gid, n - 1) * 4, 2).value_or(0)) : 0;
    }

    void draw(uint32_t gid, const M& m, SegPath& out, int depth)
    {
        const std::string_view g = data(gid);
        if (depth > 6 || ++work_ > kMaxTrueTypePoints || g.size() < 10) return;
        const int contours = signed16(g, 0);
        size_t i = 10;
        if (contours < 0) { // un glyphe composé
            for (int flags = 0x20; flags & 0x20;) {
                const auto f = bigEndian(g, i, 2), id = bigEndian(g, i + 2, 2);
                if (!f || !id) return;
                flags = static_cast<int>(*f);
                i += 4;
                M part;
                const bool wide = flags & 1;
                if (flags & 2) {
                    part.v[4] = wide ? signed16(g, i) : static_cast<int8_t>(bigEndian(g, i, 1).value_or(0));
                    part.v[5] = wide ? signed16(g, i + 2) : static_cast<int8_t>(bigEndian(g, i + 1, 1).value_or(0));
                }
                i += wide ? 4 : 2;
                const auto scale = [&] {
                    i += 2;
                    return signed16(g, i - 2) / 16384.0;
                };
                if (flags & 8) part.v[0] = part.v[3] = scale();
                else if (flags & 0x40) part.v[0] = scale(), part.v[3] = scale();
                else if (flags & 0x80)
                    for (size_t k = 0; k < 4; ++k) part.v[k] = scale();
                draw(static_cast<uint32_t>(*id), part.then(m), out, depth + 1);
                if (work_ > kMaxTrueTypePoints) return;
            }
            return;
        }
        std::vector<size_t> ends;
        for (int c = 0; c < contours; ++c, i += 2) {
            const auto e = bigEndian(g, i, 2);
            if (!e || (!ends.empty() && *e < ends.back())) return;
            ends.push_back(*e);
        }
        if (ends.empty()) return;
        const size_t points = ends.back() + 1;
        work_ += points;
        i += 2 + bigEndian(g, i, 2).value_or(0); // les instructions
        std::vector<uint8_t> flags;
        while (flags.size() < points) {
            const auto f = bigEndian(g, i++, 1);
            if (!f) return;
            const size_t times = *f & 8 ? bigEndian(g, i++, 1).value_or(0) : 0;
            flags.insert(flags.end(), std::min(times + 1, points - flags.size()), static_cast<uint8_t>(*f));
        }
        std::vector<std::pair<Pt, bool>> p(points);
        for (const bool x : {true, false}) {
            const int isShort = x ? 2 : 4, same = x ? 16 : 32;
            int v = 0;
            for (size_t k = 0; k < points; ++k) {
                if (flags[k] & isShort) {
                    const int step = static_cast<int>(bigEndian(g, i++, 1).value_or(0));
                    v += flags[k] & same ? step : -step;
                } else if (!(flags[k] & same)) {
                    v += signed16(g, i);
                    i += 2;
                }
                (x ? p[k].first.x : p[k].first.y) = v;
                p[k].second = flags[k] & 1;
            }
        }
        size_t from = 0;
        for (const size_t end : ends) {
            contour({p.begin() + static_cast<std::ptrdiff_t>(from), p.begin() + static_cast<std::ptrdiff_t>(end + 1)}, m, out);
            from = end + 1;
        }
    }
    size_t work() const { return work_; }
};
} // namespace

GlyphPtr trueTypeGlyph(std::string_view sfnt, uint32_t gid, size_t& cost)
{
    TrueType t;
    cost = 16;
    if (!t.open(sfnt)) return nullptr;
    Glyph g;
    const double k = 1 / t.upem;
    t.draw(gid, M{{k, 0, 0, k, 0, 0}}, g.path, 0);
    g.width = {t.advance(gid) * k, 0};
    cost += t.work() * 4;
    return std::make_shared<Glyph>(std::move(g));
}

} // namespace img::ps

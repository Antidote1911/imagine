// La machine PostScript : objets, lecture des mots, piles, boucle d'exécution et erreurs (porté de craft-libs,
// crates/ps/src/read : obj.rs, scan.rs, interp.rs).
//
// L'exécution ne s'empile jamais sur la pile du C++ : procédures, boucles et stopped sont des cadres sur une pile à part.
// Les opérateurs qui ont besoin du résultat d'une procédure passent par call(), de profondeur bornée.
#include "postscriptvm.h"

#include "number.h"
#include "postscriptfont.h"
#include "postscriptpdf.h"
#include "translate.h"

#include <algorithm>
#include <chrono>
#include <charconv>
#include <cmath>
#include <cstring>

namespace img::ps {

namespace {
constexpr size_t kMaxFrames = 100000;
constexpr size_t kMaxDicts = 1000;
constexpr size_t kMaxGStates = 10000;
constexpr size_t kMaxNameDepth = 48;
constexpr size_t kMaxCallDepth = 48;
constexpr size_t kMaxNesting = 1000;
constexpr size_t kMaxToken = 64u << 20;
constexpr size_t kSmallDict = 8;
constexpr uint64_t kErrorSteps = 16; // une erreur rattrapée coûte bien plus qu'un pas

bool isDelim(int c) { return c == '(' || c == ')' || c == '<' || c == '>' || c == '[' || c == ']' || c == '{' || c == '}' || c == '/' || c == '%'; }

double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct Depth {
    size_t& n;
    explicit Depth(size_t& d) : n(d) { ++n; }
    ~Depth() { --n; }
};
} // namespace

void raise(const char* name) { throw Error{Error::Kind::Ps, name, {}}; }
void fatal(std::string message) { throw Error{Error::Kind::Fatal, "", std::move(message)}; }

int64_t toInt(double v)
{
    if (std::isnan(v)) return 0;
    if (v >= 9.2233720368547748e18) return INT64_MAX;
    if (v <= -9.2233720368547748e18) return INT64_MIN;
    return static_cast<int64_t>(v);
}

int64_t addSat(int64_t a, int64_t b)
{
    if (b > 0 && a > INT64_MAX - b) return INT64_MAX;
    if (b < 0 && a < INT64_MIN - b) return INT64_MIN;
    return a + b;
}

std::string lossy(std::string_view bytes)
{
    std::string out;
    for (const char c : bytes.substr(0, 200)) out.push_back(c >= ' ' && c < 127 ? c : '?');
    return out;
}

int hexVal(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// ---------- Objets ----------

std::string_view Obj::bytes() const { return t == T::Str ? std::string_view(s->v).substr(off, len) : std::string_view(); }

bool Obj::setByte(size_t at, uint8_t v) const
{
    if (t != T::Str || at >= len) return false;
    s->v[off + at] = static_cast<char>(v);
    return true;
}

bool Obj::putBytes(size_t at, std::string_view src) const
{
    if (t != T::Str || at > len || src.size() > len - at) return false;
    if (!src.empty()) std::memmove(s->v.data() + off + at, src.data(), src.size());
    return true;
}

Obj Obj::at(size_t k) const { return t == T::Array && k < len ? a->v[off + k] : Obj(); }

bool Obj::set(size_t k, const Obj& v) const
{
    if (t != T::Array || k >= len) return false;
    a->v[off + k] = v;
    return true;
}

std::optional<Obj> Obj::interval(size_t start, size_t count) const
{
    if (start > len || count > len - start) return std::nullopt;
    Obj o = *this;
    o.off = off + static_cast<uint32_t>(start);
    o.len = static_cast<uint32_t>(count);
    return o;
}

std::string_view typeName(const Obj& o)
{
    static constexpr std::string_view kNames[] = {"nulltype", "booleantype", "integertype", "realtype", "nametype", "stringtype", "arraytype",
                                                  "dicttype", "marktype", "operatortype", "filetype", "savetype", "fonttype", "gstatetype"};
    return kNames[static_cast<size_t>(o.t)];
}

bool sameValue(const Obj& a, const Obj& b)
{
    if (a.isNum() && b.isNum()) return a.num() == b.num();
    if ((a.isStr() || a.isName()) && (b.isStr() || b.isName())) return a.text() == b.text();
    if (a.t != b.t) return false;
    switch (a.t) {
    case Obj::T::Null:
    case Obj::T::Mark: return true;
    case Obj::T::Array: return a.a == b.a && a.off == b.off && a.len == b.len;
    case Obj::T::Dict: return a.d == b.d;
    default: return a.i == b.i;
    }
}

int Dict::slot(const Key& k) const
{
    if (index.empty()) {
        for (size_t i = 0; i < entries.size(); ++i)
            if (entries[i].live && entries[i].k == k) return static_cast<int>(i);
        return -1;
    }
    const auto it = index.find(k);
    return it == index.end() ? -1 : static_cast<int>(it->second);
}

const Obj* Dict::find(const Key& k) const
{
    const int i = slot(k);
    return i < 0 ? nullptr : &entries[static_cast<size_t>(i)].value;
}

std::optional<Dict::Entry> Dict::put(const Key& k, const Obj& key, const Obj& value)
{
    if (const int i = slot(k); i >= 0) {
        Entry& e = entries[static_cast<size_t>(i)];
        const Entry old = e;
        e.key = key;
        e.value = value;
        return old;
    }
    entries.push_back({k, key, value, true});
    ++count;
    if (!index.empty()) index[k] = static_cast<uint32_t>(entries.size() - 1);
    else if (entries.size() > kSmallDict)
        for (size_t i = 0; i < entries.size(); ++i)
            if (entries[i].live) index[entries[i].k] = static_cast<uint32_t>(i);
    return std::nullopt;
}

std::optional<Dict::Entry> Dict::remove(const Key& k)
{
    const int i = slot(k);
    if (i < 0) return std::nullopt;
    const Entry old = entries[static_cast<size_t>(i)];
    entries[static_cast<size_t>(i)].live = false;
    index.erase(k);
    --count;
    if (entries.size() > 2 * count + kSmallDict) {
        std::erase_if(entries, [](const Entry& e) { return !e.live; });
        index.clear();
        if (entries.size() > kSmallDict)
            for (size_t n = 0; n < entries.size(); ++n) index[entries[n].k] = static_cast<uint32_t>(n);
    } else if (index.empty() && entries.size() > kSmallDict) {
        entries.clear(); // la dernière entrée vient de partir
    }
    return old;
}

Name Interp::intern(std::string_view s)
{
    if (const auto it = nameIndex_.find(s); it != nameIndex_.end()) return it->second;
    alloc(s.size() + 96);
    const Name n = &names_.emplace_back(s);
    nameIndex_.emplace(*n, n);
    return n;
}

Obj Interp::str(std::string s)
{
    if (s.size() > UINT32_MAX) raise("limitcheck");
    alloc(sizeof(Str) + 16);
    Obj o;
    o.t = Obj::T::Str;
    o.len = static_cast<uint32_t>(s.size());
    o.s = &strs_.emplace_back(std::move(s));
    return o;
}

Obj Interp::arr(std::vector<Obj> v, bool proc)
{
    if (v.size() > UINT32_MAX) raise("limitcheck");
    alloc(sizeof(Arr) + 16);
    Obj o;
    o.t = Obj::T::Array;
    o.x = proc;
    o.len = static_cast<uint32_t>(v.size());
    o.a = &arrs_.emplace_back(std::move(v));
    return o;
}

Obj Interp::matrix(const M& m)
{
    alloc(6 * sizeof(Obj));
    std::vector<Obj> v;
    for (const double x : m.v) v.push_back(Obj::real(x));
    return arr(std::move(v));
}

Dict* Interp::dict(size_t cap)
{
    alloc(sizeof(Dict));
    Dict* d = &dicts_.emplace_back();
    d->cap = cap;
    return d;
}

Key Interp::key(const Obj& o)
{
    const auto of = [&](uint64_t v) { return Key{static_cast<uint8_t>(o.t), v}; };
    using T = Obj::T;
    switch (o.t) {
    case T::Name: return of(reinterpret_cast<uintptr_t>(o.n));
    case T::Str: return {static_cast<uint8_t>(T::Name), reinterpret_cast<uintptr_t>(intern(o.bytes()))};
    case T::Real:
        if (o.r == std::trunc(o.r) && std::abs(o.r) < 9.0e15) return {static_cast<uint8_t>(T::Int), static_cast<uint64_t>(static_cast<int64_t>(o.r))};
        uint64_t bits;
        std::memcpy(&bits, &o.r, 8);
        return of(bits);
    case T::Array: return of(reinterpret_cast<uintptr_t>(o.a) ^ static_cast<uint64_t>(o.off) << 48);
    case T::Dict: return of(reinterpret_cast<uintptr_t>(o.d));
    default: return of(static_cast<uint64_t>(o.i));
    }
}

const Obj* Interp::find(const Dict* dict, std::string_view name)
{
    const auto it = nameIndex_.find(name); // un nom jamais vu n'est dans aucun dictionnaire
    return it == nameIndex_.end() ? nullptr : dict->find({static_cast<uint8_t>(Obj::T::Name), reinterpret_cast<uintptr_t>(it->second)});
}

Obj Interp::get(const Dict* dict, std::string_view name)
{
    const Obj* v = find(dict, name);
    return v ? *v : Obj();
}

void Interp::put(Dict* dict, std::string_view name, const Obj& v)
{
    const Obj k = lit(name);
    if (!dict->put(key(k), k, v)) alloc(sizeof(Dict::Entry) * 2);
}

void Interp::dictPut(Dict* dict, const Obj& k, const Obj& v)
{
    const Key kk = key(k);
    auto old = dict->put(kk, k, v);
    if (!old) alloc(sizeof(Dict::Entry));
    if (saves.empty()) return;
    alloc(sizeof(Change));
    journal.push_back({dict, kk, std::move(old)});
}

void Interp::dictRemove(Dict* dict, const Key& k)
{
    auto old = dict->remove(k);
    if (saves.empty() || !old) return;
    alloc(sizeof(Change));
    journal.push_back({dict, k, std::move(old)});
}

void Interp::warn(const std::string& w)
{
    if (warnings.size() < 200 && std::ranges::find(warnings, w) == warnings.end()) warnings.push_back(w);
}

// ---------- Lecture des mots ----------

std::optional<Obj> parseNumber(std::string_view t)
{
    if (t.empty() || !((t[0] >= '0' && t[0] <= '9') || t[0] == '+' || t[0] == '-' || t[0] == '.')) return std::nullopt;
    if (const size_t hash = t.find('#'); hash != std::string_view::npos) {
        std::string_view b = t.substr(0, hash), digits = t.substr(hash + 1);
        if (b.starts_with('+')) b.remove_prefix(1);
        if (digits.starts_with('+')) digits.remove_prefix(1);
        unsigned base = 0;
        uint64_t v = 0;
        if (const auto r = std::from_chars(b.data(), b.data() + b.size(), base); r.ec != std::errc() || r.ptr != b.data() + b.size()) return std::nullopt;
        if (base < 2 || base > 36 || digits.empty()) return std::nullopt;
        if (const auto r = std::from_chars(digits.data(), digits.data() + digits.size(), v, static_cast<int>(base)); r.ec != std::errc() || r.ptr != digits.data() + digits.size())
            return std::nullopt;
        return Obj::integer(static_cast<int32_t>(static_cast<uint32_t>(v))); // un motif de 32 bits sans signe
    }
    const std::string_view digits = t[0] == '+' || t[0] == '-' ? t.substr(1) : t;
    bool digit = false, exponent = false, onlyDigits = !digits.empty();
    for (size_t i = 0; i < digits.size(); ++i) {
        const char c = digits[i];
        if (c < '0' || c > '9') onlyDigits = false;
        if (c >= '0' && c <= '9') digit = true;
        else if (c == '.' && !exponent) {
            // rien
        } else if ((c == 'e' || c == 'E') && digit && !exponent) exponent = true;
        else if ((c == '+' || c == '-') && exponent && (digits[i - 1] == 'e' || digits[i - 1] == 'E')) {
            // rien
        } else return std::nullopt;
    }
    if (!digit) return std::nullopt;
    if (const char end = digits.back(); end == 'e' || end == 'E' || end == '+' || end == '-') return std::nullopt;
    double v = 0;
    if (!parseDecimal(t, v) || !std::isfinite(v)) return std::nullopt;
    if (onlyDigits && v >= INT32_MIN && v <= INT32_MAX) return Obj::integer(static_cast<int64_t>(v));
    return Obj::real(v);
}

namespace {
[[noreturn]] void syntax() { raise("syntaxerror"); }

void appendToken(std::string& out, std::string_view bytes)
{
    if (bytes.size() > kMaxToken - std::min(kMaxToken, out.size())) syntax();
    out += bytes;
}

// Une suite de caractères ordinaires. Le blanc qui la finit est consommé (CR LF compte pour un), un délimiteur reste
std::string regular(Sources& s, size_t src, int first)
{
    std::string t;
    if (first >= 0) t.push_back(static_cast<char>(first));
    for (int c = s.read(src); c >= 0; c = s.read(src)) {
        if (isWs(c)) {
            if (c == '\r' && s.peek(src) == '\n') s.read(src);
            break;
        }
        if (isDelim(c)) {
            s.unread(src);
            break;
        }
        t.push_back(static_cast<char>(c));
        if (t.size() > kMaxToken) syntax();
    }
    return t;
}

int must(int c)
{
    if (c < 0) syntax();
    return c;
}

std::string readString(Sources& s, size_t src)
{
    std::string out;
    size_t depth = 0;
    for (;;) {
        const int c = must(s.read(src));
        if (c == '(') {
            ++depth;
            out.push_back('(');
        } else if (c == ')') {
            if (depth == 0) return out;
            --depth;
            out.push_back(')');
        } else if (c == '\\') {
            const int e = must(s.read(src));
            switch (e) {
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case '\r':
                if (s.peek(src) == '\n') s.read(src);
                break;
            case '\n': break;
            default:
                if (e < '0' || e > '7') {
                    out.push_back(static_cast<char>(e));
                    break;
                }
                int v = e - '0';
                for (int k = 0; k < 2; ++k) {
                    const int n = s.peek(src);
                    if (n < '0' || n > '7') break;
                    s.read(src);
                    v = v * 8 + n - '0';
                }
                out.push_back(static_cast<char>(v & 0xFF));
            }
        } else if (c == '\r') { // une fin de ligne est un saut de ligne, quelle que soit sa forme
            if (s.peek(src) == '\n') s.read(src);
            out.push_back('\n');
        } else {
            out.push_back(static_cast<char>(c));
        }
        if (out.size() > kMaxToken) syntax();
    }
}

std::string readHex(Sources& s, size_t src)
{
    std::string out;
    int hi = -1;
    for (;;) {
        const int c = must(s.read(src));
        if (c == '>') break;
        if (isWs(c)) continue;
        const int v = hexVal(c);
        if (v < 0) syntax();
        if (hi < 0) {
            hi = v;
            continue;
        }
        const char b = static_cast<char>(hi << 4 | v);
        appendToken(out, {&b, 1});
        hi = -1;
    }
    if (hi >= 0) out.push_back(static_cast<char>(hi << 4));
    return out;
}

std::string readBase85(Sources& s, size_t src)
{
    std::string out;
    std::array<uint64_t, 5> group{};
    size_t n = 0;
    const auto word = [&](uint64_t v, size_t count) {
        char b[4];
        for (int i = 0; i < 4; ++i) b[i] = static_cast<char>(v >> (24 - 8 * i));
        appendToken(out, {b, count});
    };
    const auto value = [&] {
        uint64_t v = 0;
        for (const uint64_t g : group) v = v * 85 + g;
        return v;
    };
    for (;;) {
        const int c = must(s.read(src));
        if (isWs(c)) continue;
        if (c == '~') {
            if (s.read(src) != '>') syntax();
            break;
        }
        if (c == 'z' && n == 0) {
            word(0, 4);
            continue;
        }
        if (c < '!' || c > 'u') syntax();
        group[n++] = static_cast<uint64_t>(c - '!');
        if (n < 5) continue;
        if (value() > UINT32_MAX) syntax();
        word(value(), 4);
        n = 0;
    }
    if (n > 1) {
        for (size_t i = n; i < 5; ++i) group[i] = 84;
        word(std::min<uint64_t>(value(), UINT32_MAX), n - 1);
    }
    return out;
}
} // namespace

// Un mot ; brace : 1 pour « { », -1 pour « } » ; immediate : //nom, à remplacer par sa valeur
std::optional<Obj> Interp::scanToken(size_t src, int& brace, bool& immediate)
{
    brace = 0;
    immediate = false;
    int c = 0;
    for (;;) {
        c = srcs.read(src);
        if (c < 0) return std::nullopt;
        if (isWs(c)) continue;
        if (c != '%') break;
        do c = srcs.read(src);
        while (c >= 0 && c != '\n' && c != '\r');
    }
    switch (c) {
    case '(': return str(readString(srcs, src));
    case '<': {
        const int n = must(srcs.read(src));
        if (n == '<') return exec("<<");
        if (n == '~') return str(readBase85(srcs, src));
        srcs.unread(src);
        return str(readHex(srcs, src));
    }
    case '>':
        if (srcs.read(src) != '>') syntax();
        return exec(">>");
    case '[': return exec("[");
    case ']': return exec("]");
    case '{': brace = 1; return Obj();
    case '}': brace = -1; return Obj();
    case ')': syntax();
    case '/':
        immediate = srcs.peek(src) == '/';
        if (immediate) srcs.read(src);
        return lit(regular(srcs, src, -1));
    default: break;
    }
    const std::string t = regular(srcs, src, c);
    if (const auto n = parseNumber(t)) return n;
    return exec(t);
}

std::optional<Obj> Interp::scan(size_t src)
{
    srcs.resume(src);
    const uint64_t before = srcs.read_;
    std::vector<std::vector<Obj>> open;
    for (;;) {
        int brace = 0;
        bool immediate = false;
        auto token = scanToken(src, brace, immediate);
        if (!token) {
            if (!open.empty()) syntax();
            return std::nullopt;
        }
        if (brace > 0) {
            if (open.size() >= kMaxNesting) syntax();
            open.emplace_back();
            continue;
        }
        if (brace < 0) {
            if (open.empty()) syntax();
            token = arr(std::move(open.back()), true);
            open.pop_back();
        } else if (immediate) {
            const Obj* v = lookup(key(*token));
            if (!v) syntax();
            token = *v;
        }
        if (open.empty()) {
            alloc(static_cast<size_t>(srcs.read_ - before)); // ce qui a été lu est devenu des objets
            return token;
        }
        alloc(sizeof(Obj));
        open.back().push_back(*token);
    }
}

// ---------- Machine ----------

Interp::Interp(std::string program, Pt origin, const PsLimits& l, PsProgress progress) : limits(l), progress_(std::move(progress))
{
    memory = kSourceBytes;
    srcs.maxRead = l.steps > UINT64_MAX / kBytesPerStep ? UINT64_MAX : l.steps * kBytesPerStep;
    srcs.tick = [this] { poll(); };
    mainSource = srcs.add(Source::ofBytes(std::move(program)));
    out = std::make_unique<Out>(origin);
    fonts = std::make_unique<FontCaches>();
    systemdict = dict(1000);
    globaldict = dict(100);
    userdict = dict(200);
    errordict = dict(40);
    dollarError = dict(10);
    statusdict = dict(40);
    fontdir = dict(100);
    resources = dict(20);
    d = {systemdict, globaldict, userdict};
    install(*this);
    memory = kSourceBytes; // les dictionnaires du système ne comptent pas
}

Interp::~Interp() = default;

void Interp::poll()
{
    if (!progress_) return;
    const double t = now();
    if (t - lastPoll_ < 0.02) return;
    lastPoll_ = t;
    const Source& s = srcs.list[mainSource];
    const float done = s.data && !s.data->empty() ? static_cast<float>(s.pos) / static_cast<float>(s.data->size()) : 0;
    if (progress_(std::clamp(done, 0.0f, 1.0f))) return;
    cancelled = true;
    fatal(translate("core", "Opération annulée."));
}

double Interp::popNum()
{
    const Obj v = pop();
    if (!v.isNum()) raise("typecheck");
    return v.num();
}

int64_t Interp::popInt()
{
    const Obj v = pop();
    if (v.t == Obj::T::Int) return v.i;
    if (v.t != Obj::T::Real || !std::isfinite(v.r)) raise("typecheck");
    return toInt(v.r);
}

size_t Interp::popSize()
{
    const int64_t v = popInt();
    if (v < 0) raise("rangecheck");
    return static_cast<size_t>(v);
}

bool Interp::popBool()
{
    const Obj v = pop();
    if (v.t != Obj::T::Bool) raise("typecheck");
    return v.i != 0;
}

Dict* Interp::popDict()
{
    const Obj v = pop();
    if (!v.isDict()) raise("typecheck");
    return v.d;
}

Obj Interp::popArr()
{
    const Obj v = pop();
    if (!v.isArr()) raise("typecheck");
    return v;
}

Obj Interp::popStr()
{
    const Obj v = pop();
    if (!v.isStr()) raise("typecheck");
    return v;
}

std::string Interp::popName()
{
    const Obj v = pop();
    if (!v.isName() && !v.isStr()) raise("typecheck");
    return std::string(v.text());
}

M matrixOf(const Obj& a)
{
    if (!a.isArr()) raise("typecheck");
    if (a.len != 6) raise("rangecheck");
    M m;
    for (size_t i = 0; i < 6; ++i) {
        const Obj v = a.at(i);
        if (!v.isNum()) raise("typecheck");
        m.v[i] = v.num();
    }
    return m;
}

M Interp::popMatrix() { return matrixOf(popArr()); }

void Interp::charge(uint64_t units)
{
    steps = units > UINT64_MAX - steps ? UINT64_MAX : steps + units;
    if (steps > limits.steps) fatal(translate("core", "Le programme PostScript est trop long à exécuter."));
    sincePoll_ += units;
    if (sincePoll_ < 4096) return;
    sincePoll_ = 0;
    poll();
}

void Interp::alloc(size_t n)
{
    memory = n > SIZE_MAX - memory ? SIZE_MAX : memory + n;
    if (memory > limits.memory) fatal(translate("core", "Le programme PostScript demande trop de mémoire."));
}

void Interp::chargePath(size_t n)
{
    charge(n / 4 + 1);
    alloc(n * kSegBytes);
}

void Interp::chargeGState()
{
    const size_t n = gs.path.size() + gs.dash.size() + gs.clipSaves.size() + gs.color.size();
    charge(n / 4 + 1);
    alloc(n * kSegBytes + kGStateBytes);
}

size_t Interp::addSource(Source s)
{
    alloc(kSourceBytes);
    return srcs.add(std::move(s));
}

bool Interp::fileIsLive(size_t id) const
{
    return std::ranges::any_of(o, [&](const Obj& v) { return v.t == Obj::T::File && v.id() == id; }) ||
           std::ranges::any_of(e, [&](const Frame& f) { return f.k == Frame::K::File && f.i == id; });
}

// Un flux SubFileDecode abandonné par pop se consomme jusqu'à sa marque
void Interp::discardSubFile(size_t id)
{
    if (!srcs.isSubFile(id)) return;
    while (srcs.read(id) >= 0)
        if (const uint64_t fresh = srcs.read_ - readCharged_; fresh >= 4096) {
            readCharged_ = srcs.read_;
            charge(fresh / kBytesPerStep);
        }
}

const Obj* Interp::lookup(const Key& k) const
{
    for (size_t i = d.size(); i-- > 0;)
        if (const Obj* v = d[i]->find(k)) return v;
    return nullptr;
}

void Interp::begin(Dict* dict)
{
    if (d.size() >= kMaxDicts) raise("dictstackoverflow");
    d.push_back(dict);
}

Dict* Interp::currentDict()
{
    if (d.empty()) raise("dictstackunderflow");
    return d.back();
}

void Interp::pushFrame(Frame f)
{
    if (e.size() >= kMaxFrames) raise("execstackoverflow");
    e.push_back(std::move(f));
}

// Exécute un objet comme exec : une procédure tourne, un nom se cherche, une chaîne ou un fichier se lit comme un
// programme, le reste va sur la pile
void Interp::execValue(const Obj& given)
{
    const Obj v = given;
    if (v.isProc()) {
        if (v.len == 0) return;
        Frame f;
        f.k = Frame::K::Proc;
        f.arr = v;
        pushFrame(std::move(f));
    } else if (v.t == Obj::T::Op) callOp(static_cast<OpId>(v.i));
    else if (v.isName() && v.x) {
        if (nameDepth_ >= kMaxNameDepth) fatal(translate("core", "Des noms du programme PostScript se renvoient l'un à l'autre."));
        const Depth guard(nameDepth_);
        recent_[recentCount_++ % recent_.size()] = v.n;
        const Obj* found = lookup(key(v));
        if (!found) {
            put(dollarError, "command", Obj());
            put(dollarError, "offending", Obj::name(v.n, false));
            raise("undefined");
        }
        if (found->t == Obj::T::File) push(*found); // un fichier trouvé sous un nom reste une donnée, sauf par exec
        else execValue(*found);
    } else if ((v.isStr() && v.x) || v.t == Obj::T::File) {
        Frame f;
        f.k = Frame::K::File;
        f.i = v.isStr() ? addSource(Source::ofString(v)) : v.id();
        pushFrame(std::move(f));
    } else push(v);
}

void Interp::callOp(OpId op)
{
    const Op& entry = operators()[op];
    try {
        entry.fn(*this);
    } catch (const Error& err) {
        if (err.kind == Error::Kind::Ps) put(dollarError, "command", lit(entry.name));
        throw;
    }
}

void Interp::execDirect(const Obj& v)
{
    if (v.t == Obj::T::Op || (v.isName() && v.x)) execValue(v);
    else push(v);
}

void Interp::step()
{
    // Les octets lus depuis le dernier pas, et ce qui a été écrit, sont aussi du travail
    const uint64_t fresh = srcs.read_ - readCharged_;
    readCharged_ = srcs.read_;
    charge(1 + fresh / kBytesPerStep);
    if (const uint64_t written = out->segments(); written > writtenCharged_) {
        const uint64_t n = written - writtenCharged_;
        writtenCharged_ = written;
        charge(n / 4);
        alloc(static_cast<size_t>(n) * kOutSegBytes);
    }
    if (srcs.exhausted) fatal(translate("core", "Le programme PostScript lit trop de données."));
    if (e.empty()) return;
    Frame& f = e.back();
    const auto done = [&] { e.pop_back(); };
    switch (f.k) {
    case Frame::K::Proc: {
        if (f.i >= f.arr.len) return done();
        const Obj v = f.arr.at(f.i++);
        if (f.i >= f.arr.len) done(); // avant le dernier élément : une récursion terminale ne grandit pas
        return execDirect(v);
    }
    case Frame::K::File: {
        std::optional<Obj> v;
        try {
            v = scan(f.i);
        } catch (const Error& err) {
            if (err.kind == Error::Kind::Ps) {
                done();
                put(dollarError, "command", Obj());
                put(dollarError, "offending", Obj());
            }
            throw;
        }
        if (!v) return done();
        return execDirect(*v);
    }
    case Frame::K::For: {
        if ((f.inc > 0 ? f.cur > f.limit : f.cur < f.limit) || !std::isfinite(f.cur)) return done();
        const Obj v = f.integer ? Obj::integer(toInt(f.cur)) : Obj::real(f.cur);
        f.cur += f.inc;
        push(v);
        return execValue(f.proc);
    }
    case Frame::K::Repeat:
        if (f.n <= 0) return done();
        --f.n;
        return execValue(f.proc);
    case Frame::K::Loop: return execValue(f.proc);
    case Frame::K::ForallArr: {
        if (f.i >= f.arr.len) return done();
        push(f.arr.at(f.i++));
        return execValue(f.proc);
    }
    case Frame::K::ForallStr: {
        if (f.i >= f.arr.len) return done();
        push(Obj::integer(static_cast<uint8_t>(f.arr.bytes()[f.i++])));
        return execValue(f.proc);
    }
    case Frame::K::ForallDict: {
        if (f.i >= f.items->size()) return done();
        const auto [k, v] = (*f.items)[f.i++];
        push(k);
        push(v);
        return execValue(f.proc);
    }
    case Frame::K::Stopped: done(); return push(Obj::boolean(false));
    case Frame::K::Barrier: return;
    }
}

void Interp::runTo(size_t floor)
{
    while (e.size() > floor) {
        if (e.back().k == Frame::K::Barrier && e.size() == floor + 1) break;
        try {
            step();
        } catch (const Error& err) {
            if (err.kind == Error::Kind::Fatal || err.kind == Error::Kind::Quit) throw;
            if (err.kind == Error::Kind::Ps) {
                put(dollarError, "errorname", lit(err.name));
                put(dollarError, "newerror", Obj::boolean(true));
            }
            charge(kErrorSteps);
            // Jusqu'au stopped le plus proche ; sans lui, l'erreur remonte
            size_t i = e.size();
            while (i > floor && e[i - 1].k != Frame::K::Stopped && e[i - 1].k != Frame::K::Barrier) --i;
            if (i > floor && e[i - 1].k == Frame::K::Stopped) {
                e.resize(i - 1);
                push(Obj::boolean(true));
                continue;
            }
            e.resize(std::min(e.size(), floor));
            throw;
        }
    }
}

void Interp::call(const Obj& proc)
{
    if (depth_ >= kMaxCallDepth) raise("limitcheck");
    const Depth guard(depth_);
    const size_t floor = e.size();
    try {
        pushFrame({});
        execValue(proc);
        runTo(floor + 1);
    } catch (...) {
        e.resize(std::min(e.size(), floor));
        throw;
    }
    e.resize(std::min(e.size(), floor));
}

std::string Interp::run()
{
    Frame f;
    f.k = Frame::K::File;
    f.i = mainSource;
    e.push_back(f);
    try {
        runTo(0);
        // Ce que le dernier opérateur a lu
        if (srcs.exhausted) return translate("core", "Le programme PostScript lit trop de données.");
        return {};
    } catch (const Error& err) {
        if (err.kind == Error::Kind::Quit || err.kind == Error::Kind::Stop) return {};
        if (err.kind == Error::Kind::Fatal) return err.message;
        const auto text = [&](const char* k) {
            const Obj v = get(dollarError, k);
            return v.isName() ? lossy(*v.n) : std::string();
        };
        // « Erreur PostScript undefined dans moveto (nom) » ; les derniers noms aident à trouver l'endroit
        const std::string where = text("command").empty() ? text("offending") : text("command");
        std::string m = where.empty() ? arg(translate("core", "Erreur PostScript %1"), err.name) : arg(arg(translate("core", "Erreur PostScript %1 dans « %2 »"), err.name), where);
        if (std::strcmp(err.name, "undefined") == 0 && !text("offending").empty() && text("offending") != where) m += " (" + text("offending") + ")";
        std::string names;
        for (size_t i = recentCount_ > 8 ? recentCount_ - 8 : 0; i < recentCount_; ++i) names += (names.empty() ? "" : " ") + lossy(*recent_[i % recent_.size()]);
        return names.empty() ? m : m + " : … " + names;
    }
}

void Interp::gsave()
{
    if (gstack.size() >= kMaxGStates) raise("limitcheck");
    chargeGState();
    gstack.push_back(gs);
}

void Interp::grestore()
{
    const size_t floor = saves.empty() ? 0 : saves.back(); // pas en dessous du dernier save
    if (gstack.size() <= floor) return;
    gs = std::move(gstack.back());
    gstack.pop_back();
}

void Interp::runBody(const std::function<void()>& body)
{
    gsave();
    try {
        body();
    } catch (...) {
        grestore();
        throw;
    }
    grestore();
}

} // namespace img::ps

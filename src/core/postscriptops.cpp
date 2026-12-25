// Les opérateurs du langage PostScript : pile, calculs, comparaisons, exécution, types, dictionnaires, chaînes et tableaux,
// fichiers, ressources, formulaires et réglages du périphérique (porté de craft-libs, crates/ps/src/read/ops : basic.rs,
// misc.rs, mod.rs).
#include "postscriptfont.h"
#include "postscriptgfx.h"
#include "postscriptvm.h"

#include "number.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <numbers>
#include <unordered_set>

namespace img::ps {

namespace {
constexpr size_t kObjBytes = 32; // un objet copié, pour le compte de la mémoire
constexpr double kRad = std::numbers::pi / 180;
using T = Obj::T;

size_t mul(size_t n, size_t bytes) { return n > SIZE_MAX / bytes ? SIZE_MAX : n * bytes; }

// Une chaîne prise comme clé est copiée dans un nom
void keyCost(Interp& ip, const Obj& k)
{
    if (k.isStr()) ip.chargeBytes(k.len);
}

int64_t intOf(const Obj& o)
{
    if (o.t != T::Int) raise("typecheck");
    return o.i;
}

Obj intervalOf(const Obj& o, size_t start, size_t count)
{
    const auto w = o.interval(start, count);
    if (!w) raise("rangecheck");
    return *w;
}

Obj literal(Obj o)
{
    o.x = false;
    return o;
}

std::vector<Obj> items(const Obj& a) { return {a.a->v.begin() + a.off, a.a->v.begin() + a.off + a.len}; }

// ---------- Pile ----------

void popOp(Interp& ip)
{
    const Obj v = ip.pop();
    if (v.t == T::File && ip.srcs.isSubFile(v.id()) && !ip.fileIsLive(v.id())) ip.discardSubFile(v.id());
}

void exch(Interp& ip)
{
    ip.need(2);
    std::swap(ip.top(0), ip.top(1));
}

void dup(Interp& ip) { ip.push(Obj(ip.top())); }

void copy(Interp& ip)
{
    const Obj v = ip.pop();
    if (v.t == T::Int) {
        if (v.i < 0) raise("rangecheck");
        const auto n = static_cast<size_t>(v.i);
        ip.need(n);
        if (!ip.room(n)) raise("stackoverflow");
        ip.charge(n / 8);
        ip.alloc(mul(n, kObjBytes));
        const size_t start = ip.o.size() - n;
        for (size_t i = 0; i < n; ++i) ip.push(Obj(ip.o[start + i]));
    } else if (v.isArr()) {
        const Obj src = ip.popArr();
        if (src.len > v.len) raise("rangecheck");
        ip.charge(src.len);
        ip.alloc(mul(src.len, kObjBytes));
        const auto all = items(src);
        for (size_t i = 0; i < all.size(); ++i) v.set(i, all[i]);
        ip.push(intervalOf(v, 0, src.len));
    } else if (v.isStr()) {
        const Obj src = ip.popStr();
        ip.chargeBytes(src.len);
        if (!v.putBytes(0, src.bytes())) raise("rangecheck");
        ip.push(intervalOf(v, 0, src.len));
    } else if (v.isDict()) {
        const Dict* src = ip.popDict();
        ip.charge(src->size());
        ip.alloc(mul(src->size(), 2 * kObjBytes));
        const auto entries = src->entries;
        for (const auto& en : entries)
            if (en.live) ip.dictPut(v.d, en.key, en.value);
        ip.push(v);
    } else raise("typecheck");
}

void index(Interp& ip)
{
    const size_t n = ip.popSize();
    if (n >= ip.o.size()) raise("rangecheck");
    ip.push(Obj(ip.top(n)));
}

void roll(Interp& ip)
{
    const int64_t j = ip.popInt();
    const size_t n = ip.popSize();
    ip.need(n);
    if (n == 0) return;
    ip.charge(n / 16);
    const auto len = static_cast<int64_t>(n);
    const int64_t k = ((j % len) + len) % len;
    std::rotate(ip.o.end() - len, ip.o.end() - k, ip.o.end());
}

size_t markPos(Interp& ip)
{
    size_t i = ip.o.size();
    while (i > 0 && ip.o[i - 1].t != T::Mark) --i;
    ip.charge(ip.o.size() - i);
    if (i == 0) raise("unmatchedmark");
    return i - 1;
}

std::vector<Obj> takeToMark(Interp& ip)
{
    const size_t i = markPos(ip);
    std::vector<Obj> v(ip.o.begin() + static_cast<std::ptrdiff_t>(i) + 1, ip.o.end());
    ip.o.resize(i);
    return v;
}

void arrayClose(Interp& ip)
{
    auto v = takeToMark(ip);
    ip.alloc(mul(v.size(), kObjBytes));
    ip.push(ip.arr(std::move(v)));
}

void dictClose(Interp& ip)
{
    const auto v = takeToMark(ip);
    if (v.size() % 2) raise("rangecheck");
    ip.charge(v.size() / 2);
    Dict* d = ip.dict(v.size() / 2);
    for (size_t i = 0; i < v.size(); i += 2) {
        keyCost(ip, v[i]);
        if (!d->put(ip.key(v[i]), v[i], v[i + 1])) ip.alloc(sizeof(Dict::Entry));
    }
    ip.push(Obj::dict(d));
}

// ---------- Calculs ----------

template <class Fi, class Fr> void arith(Interp& ip, Fi fi, Fr fr)
{
    const Obj b = ip.pop(), a = ip.pop();
    if (!a.isNum() || !b.isNum()) raise("typecheck");
    if (a.t == T::Int && b.t == T::Int) {
        int64_t v = 0;
        if (!fi(a.i, b.i, &v) && v >= INT32_MIN && v <= INT32_MAX) return ip.pushInt(v);
        return ip.pushNum(fr(a.num(), b.num()));
    }
    const double v = fr(a.num(), b.num());
    if (!std::isfinite(v)) raise("undefinedresult");
    ip.pushNum(v);
}

// Un calcul sur des entiers de 64 bits ; vrai s'il déborde (le résultat est alors un réel)
bool addTo(int64_t a, int64_t b, int64_t* v)
{
    if (b > 0 ? a > INT64_MAX - b : a < INT64_MIN - b) return true;
    *v = a + b;
    return false;
}
bool subTo(int64_t a, int64_t b, int64_t* v)
{
    if (b < 0 ? a > INT64_MAX + b : a < INT64_MIN + b) return true;
    *v = a - b;
    return false;
}
bool mulTo(int64_t a, int64_t b, int64_t* v)
{
    constexpr int64_t kHalf = int64_t{1} << 31;
    if (a < -kHalf || a > kHalf || b < -kHalf || b > kHalf) return true;
    *v = a * b;
    return false;
}

void divide(Interp& ip)
{
    const double b = ip.popNum(), a = ip.popNum();
    if (b == 0) raise("undefinedresult");
    ip.pushNum(a / b);
}

template <bool Rest> void idiv(Interp& ip)
{
    const int64_t b = ip.popInt(), a = ip.popInt();
    if (b == 0) raise("undefinedresult");
    if (b == -1) return ip.pushInt(Rest || a == INT64_MIN ? 0 : -a);
    ip.pushInt(Rest ? a % b : a / b);
}

template <double (*F)(double)> void rounded(Interp& ip)
{
    const Obj v = ip.pop();
    if (v.t == T::Int) return ip.push(v);
    if (v.t != T::Real) raise("typecheck");
    ip.pushNum(F(v.r));
}
double ceilOf(double v) { return std::ceil(v); }
double floorOf(double v) { return std::floor(v); }
double roundOf(double v) { return std::floor(v + 0.5); } // les moitiés vont vers le haut
double truncOf(double v) { return std::trunc(v); }

template <bool Abs> void negate(Interp& ip)
{
    const Obj v = ip.pop();
    if (!v.isNum()) raise("typecheck");
    if (v.t == T::Real) return ip.pushNum(Abs ? std::abs(v.r) : -v.r);
    if (v.i == INT64_MIN) return ip.pushNum(-v.num());
    ip.pushInt(Abs ? std::abs(v.i) : -v.i);
}

void finite(Interp& ip, double v)
{
    if (!std::isfinite(v)) raise("undefinedresult");
    ip.pushNum(v);
}

void atanOp(Interp& ip)
{
    const double den = ip.popNum(), num = ip.popNum();
    if (num == 0 && den == 0) raise("undefinedresult");
    const double a = std::atan2(num, den) / kRad;
    ip.pushNum(a < 0 ? a + 360 : a);
}

double positive(Interp& ip)
{
    const double a = ip.popNum();
    if (!(a > 0)) raise("rangecheck");
    return a;
}

void rand(Interp& ip)
{
    ++ip.steps; // une suite fixe : le même fichier donne toujours la même image
    ip.pushInt(static_cast<int64_t>((ip.steps * 1103515245u + 12345u) >> 1 & 0x7FFFFFFF));
}

// ---------- Comparaisons ----------

void compareCost(Interp& ip, const Obj& a, const Obj& b)
{
    if (a.isStr() || b.isStr()) ip.chargeBytes(a.text().size() + b.text().size());
}

template <bool Same> void equal(Interp& ip)
{
    const Obj b = ip.pop(), a = ip.pop();
    if (a.isStr() || b.isStr()) ip.chargeBytes((a.isStr() ? a.len : 0) + (b.isStr() ? b.len : 0));
    ip.pushBool(sameValue(a, b) == Same);
}

template <class F> void compare(Interp& ip, F f)
{
    const Obj b = ip.pop(), a = ip.pop();
    int c = 0;
    if (a.isStr() && b.isStr()) {
        compareCost(ip, a, b);
        c = a.bytes().compare(b.bytes());
    } else {
        if (!a.isNum() || !b.isNum()) raise("typecheck");
        if (std::isnan(a.num()) || std::isnan(b.num())) raise("undefinedresult");
        c = a.num() < b.num() ? -1 : a.num() > b.num() ? 1 : 0;
    }
    ip.pushBool(f(c));
}

template <class F> void logic(Interp& ip, F f)
{
    const Obj b = ip.pop(), a = ip.pop();
    if (a.t != b.t || (a.t != T::Bool && a.t != T::Int)) raise("typecheck");
    ip.push(Obj::of(a.t, f(a.i, b.i)));
}

void notOp(Interp& ip)
{
    const Obj v = ip.pop();
    if (v.t == T::Bool) ip.pushBool(!v.i);
    else if (v.t == T::Int) ip.pushInt(~v.i);
    else raise("typecheck");
}

void bitshift(Interp& ip)
{
    const int64_t s = ip.popInt();
    const auto v = static_cast<uint32_t>(static_cast<uint64_t>(ip.popInt()));
    const uint32_t r = s >= 32 || s <= -32 ? 0 : s >= 0 ? v << s : v >> -s;
    ip.pushInt(static_cast<int32_t>(r));
}

// ---------- Exécution ----------

void ifOp(Interp& ip)
{
    const Obj p = ip.pop();
    if (ip.popBool()) ip.execValue(p);
}

void ifelse(Interp& ip)
{
    const Obj no = ip.pop(), yes = ip.pop();
    ip.execValue(ip.popBool() ? yes : no);
}

void forOp(Interp& ip)
{
    Frame f;
    f.k = Frame::K::For;
    f.proc = ip.pop();
    const Obj limit = ip.pop(), inc = ip.pop(), init = ip.pop();
    if (!limit.isNum() || !inc.isNum() || !init.isNum()) raise("typecheck");
    f.integer = init.t == T::Int && inc.t == T::Int;
    f.cur = init.num();
    f.inc = inc.num();
    f.limit = limit.num();
    if (f.inc != 0) ip.pushFrame(std::move(f)); // un pas nul tournerait sans fin
}

void repeat(Interp& ip)
{
    Frame f;
    f.k = Frame::K::Repeat;
    f.proc = ip.pop();
    f.n = ip.popInt();
    if (f.n < 0) raise("rangecheck");
    ip.pushFrame(std::move(f));
}

void loop(Interp& ip)
{
    Frame f;
    f.k = Frame::K::Loop;
    f.proc = ip.pop();
    ip.pushFrame(std::move(f));
}

void exitOp(Interp& ip)
{
    ip.charge(ip.e.size() / 16);
    size_t i = ip.e.size();
    while (i > 0 && !ip.e[i - 1].isLoop() && ip.e[i - 1].k != Frame::K::Stopped && ip.e[i - 1].k != Frame::K::Barrier) --i;
    if (i == 0 || !ip.e[i - 1].isLoop()) raise("invalidexit");
    ip.e.resize(i - 1);
}

void stopped(Interp& ip)
{
    const Obj p = ip.pop();
    Frame f;
    f.k = Frame::K::Stopped;
    ip.pushFrame(std::move(f));
    ip.execValue(p);
}

void forall(Interp& ip)
{
    Frame f;
    f.proc = ip.pop();
    f.arr = ip.pop();
    if (f.arr.isArr()) f.k = Frame::K::ForallArr;
    else if (f.arr.isStr()) f.k = Frame::K::ForallStr;
    else if (f.arr.isDict()) {
        const Dict* d = f.arr.d;
        ip.charge(d->size());
        ip.alloc(mul(d->size(), 2 * kObjBytes));
        f.k = Frame::K::ForallDict;
        f.items = std::make_shared<std::vector<std::pair<Obj, Obj>>>(); // copiées : la procédure peut changer le dictionnaire
        for (const auto& en : d->entries)
            if (en.live) f.items->emplace_back(en.key, en.value);
    } else raise("typecheck");
    ip.pushFrame(std::move(f));
}

void execstack(Interp& ip)
{
    const Obj a = ip.popArr();
    const Obj sub = literal(intervalOf(a, 0, std::min<size_t>(ip.e.size(), a.len)));
    ip.charge(sub.len);
    for (size_t i = 0; i < sub.len; ++i) sub.set(i, Obj());
    ip.push(sub);
}

// ---------- Types et conversions ----------

template <bool Exec> void convert(Interp& ip)
{
    Obj v = ip.pop();
    if (v.isName() || v.isArr() || v.isStr()) v.x = Exec;
    ip.push(v);
}

double numberIn(Interp& ip, const char* missing)
{
    const Obj v = ip.pop();
    if (v.isNum()) return v.num();
    if (!v.isStr()) raise("typecheck");
    if (v.len > 4096) raise("limitcheck");
    std::string_view t = v.bytes();
    while (!t.empty() && isWs(static_cast<uint8_t>(t.front()))) t.remove_prefix(1);
    while (!t.empty() && isWs(static_cast<uint8_t>(t.back()))) t.remove_suffix(1);
    const auto n = parseNumber(t);
    if (!n) raise(missing);
    return n->num();
}

void cvi(Interp& ip)
{
    if (ip.top().t == T::Int) return;
    const double v = numberIn(ip, "syntaxerror");
    if (!(std::abs(v) < 2.2e9)) raise("rangecheck");
    ip.pushInt(static_cast<int64_t>(v));
}

void cvn(Interp& ip)
{
    const Obj v = ip.pop();
    if (v.isName()) return ip.push(v);
    if (!v.isStr()) raise("typecheck");
    ip.chargeBytes(v.len);
    ip.push(Obj::name(ip.intern(v.bytes()), v.x));
}

void store(Interp& ip, const Obj& dst, const std::string& t)
{
    if (!dst.putBytes(0, t)) raise("rangecheck");
    ip.push(literal(intervalOf(dst, 0, t.size())));
}

void cvs(Interp& ip)
{
    const Obj dst = ip.popStr();
    const Obj v = ip.pop();
    ip.chargeBytes(dst.len);
    store(ip, dst, textOf(v));
}

void cvrs(Interp& ip)
{
    const Obj dst = ip.popStr();
    const int64_t radix = ip.popInt();
    const Obj n = ip.pop();
    if (!n.isNum()) raise("typecheck");
    if (radix < 2 || radix > 36) raise("rangecheck");
    if (radix == 10) return store(ip, dst, textOf(n));
    auto v = static_cast<uint32_t>(static_cast<uint64_t>(toInt(n.num())));
    std::string t;
    do {
        const auto digit = static_cast<char>(v % radix);
        t.insert(t.begin(), static_cast<char>(digit < 10 ? '0' + digit : 'A' + digit - 10));
        v /= static_cast<uint32_t>(radix);
    } while (v);
    store(ip, dst, t);
}

// Les noms exécutables d'opérateurs deviennent ces opérateurs, dans les procédures imbriquées aussi (chacune une fois)
void bind(Interp& ip)
{
    const Obj root = ip.top();
    if (!root.isArr()) return;
    std::vector<Obj> todo{root};
    std::unordered_set<const Arr*> seen;
    while (!todo.empty()) {
        const Obj a = todo.back();
        todo.pop_back();
        if (seen.size() > 100000 || !seen.insert(a.a).second) continue;
        ip.charge(a.len);
        for (size_t i = 0; i < a.len; ++i) {
            const Obj v = a.at(i);
            if (v.isName() && v.x) {
                if (const Obj* f = ip.lookup(ip.key(v)); f && f->t == T::Op) a.set(i, *f);
            } else if (v.isProc()) todo.push_back(v);
        }
    }
}

// ---------- Dictionnaires ----------

void dictOp(Interp& ip)
{
    const size_t n = ip.popSize();
    ip.push(Obj::dict(ip.dict(std::min<size_t>(n, 100000))));
}

void maxlength(Interp& ip)
{
    const Dict* d = ip.popDict();
    ip.pushInt(static_cast<int64_t>(std::max(d->cap, d->size())));
}

void end(Interp& ip)
{
    if (ip.d.size() <= 3) raise("dictstackunderflow"); // systemdict, globaldict et userdict restent
    ip.d.pop_back();
}

void def(Interp& ip)
{
    const Obj v = ip.pop(), k = ip.pop();
    keyCost(ip, k);
    ip.dictPut(ip.currentDict(), k, v);
}

[[noreturn]] void missing(Interp& ip, const Obj& k)
{
    ip.put(ip.dollarError, "offending", k);
    raise("undefined");
}

void load(Interp& ip)
{
    const Obj k = ip.pop();
    keyCost(ip, k);
    const Obj* v = ip.lookup(ip.key(k));
    if (!v) missing(ip, k);
    ip.push(Obj(*v));
}

Dict* whereIs(Interp& ip, const Key& k)
{
    ip.charge(ip.d.size() / 16);
    for (size_t i = ip.d.size(); i-- > 0;)
        if (ip.d[i]->find(k)) return ip.d[i];
    return nullptr;
}

void storeOp(Interp& ip)
{
    const Obj v = ip.pop(), k = ip.pop();
    keyCost(ip, k);
    Dict* d = whereIs(ip, ip.key(k));
    ip.dictPut(d ? d : ip.currentDict(), k, v);
}

size_t indexIn(const Obj& k, size_t len)
{
    const int64_t i = intOf(k);
    if (i < 0 || static_cast<uint64_t>(i) >= len) raise("rangecheck");
    return static_cast<size_t>(i);
}

void getOp(Interp& ip)
{
    const Obj k = ip.pop(), c = ip.pop();
    if (c.isDict()) {
        keyCost(ip, k);
        const Obj* v = c.d->find(ip.key(k));
        if (!v) missing(ip, k);
        ip.push(Obj(*v));
    } else if (c.isArr()) ip.push(c.at(indexIn(k, c.len)));
    else if (c.isStr()) ip.pushInt(static_cast<uint8_t>(c.bytes()[indexIn(k, c.len)]));
    else raise("typecheck");
}

void putOp(Interp& ip)
{
    const Obj v = ip.pop(), k = ip.pop(), c = ip.pop();
    if (c.isDict()) {
        keyCost(ip, k);
        ip.dictPut(c.d, k, v);
    } else if (c.isArr()) c.set(indexIn(k, c.len), v);
    else if (c.isStr()) c.setByte(indexIn(k, c.len), static_cast<uint8_t>(intOf(v)));
    else raise("typecheck");
}

void known(Interp& ip)
{
    const Obj k = ip.pop();
    keyCost(ip, k);
    const Dict* d = ip.popDict();
    ip.pushBool(d->find(ip.key(k)) != nullptr);
}

void undef(Interp& ip)
{
    const Obj k = ip.pop();
    keyCost(ip, k);
    Dict* d = ip.popDict();
    ip.dictRemove(d, ip.key(k));
}

void where(Interp& ip)
{
    const Obj k = ip.pop();
    keyCost(ip, k);
    Dict* d = whereIs(ip, ip.key(k));
    if (d) ip.push(Obj::dict(d));
    ip.pushBool(d != nullptr);
}

void dictstack(Interp& ip)
{
    const Obj a = ip.popArr();
    const size_t n = std::min<size_t>(ip.d.size(), a.len);
    for (size_t i = 0; i < n; ++i) a.set(i, Obj::dict(ip.d[i]));
    ip.push(literal(intervalOf(a, 0, n)));
}

// ---------- Chaînes et tableaux ----------

void array(Interp& ip)
{
    const size_t n = ip.popSize();
    ip.charge(n);
    ip.alloc(mul(n, kObjBytes));
    ip.push(ip.arr(std::vector<Obj>(n)));
}

void string(Interp& ip)
{
    const size_t n = ip.popSize();
    ip.chargeBytes(n);
    ip.alloc(n);
    ip.push(ip.str(std::string(n, '\0')));
}

void length(Interp& ip)
{
    const Obj v = ip.pop();
    if (v.isArr() || v.isStr()) ip.pushInt(v.len);
    else if (v.isDict()) ip.pushInt(static_cast<int64_t>(v.d->size()));
    else if (v.isName()) ip.pushInt(static_cast<int64_t>(v.n->size()));
    else raise("typecheck");
}

void getinterval(Interp& ip)
{
    const size_t count = ip.popSize(), start = ip.popSize();
    const Obj v = ip.pop();
    if (!v.isArr() && !v.isStr()) raise("typecheck");
    ip.push(intervalOf(v, start, count));
}

void putinterval(Interp& ip)
{
    const Obj src = ip.pop();
    const size_t start = ip.popSize();
    const Obj dst = ip.pop();
    if (dst.isArr() && src.isArr()) {
        if (start > dst.len || src.len > dst.len - start) raise("rangecheck");
        ip.charge(src.len);
        ip.alloc(mul(src.len, kObjBytes));
        const auto all = items(src);
        for (size_t i = 0; i < all.size(); ++i) dst.set(start + i, all[i]);
    } else if (dst.isStr() && src.isStr()) {
        ip.chargeBytes(src.len);
        if (!dst.putBytes(start, src.bytes())) raise("rangecheck");
    } else raise("typecheck");
}

void aload(Interp& ip)
{
    const Obj a = ip.popArr();
    ip.charge(a.len);
    ip.alloc(mul(a.len, kObjBytes));
    for (size_t i = 0; i < a.len; ++i) ip.push(a.at(i));
    ip.push(a);
}

void astore(Interp& ip)
{
    const Obj a = ip.popArr();
    ip.need(a.len);
    ip.charge(a.len);
    const size_t start = ip.o.size() - a.len;
    for (size_t i = 0; i < a.len; ++i) a.set(i, ip.o[start + i]);
    ip.o.resize(start);
    ip.push(a);
}

void packedarray(Interp& ip)
{
    const size_t n = ip.popSize();
    ip.need(n);
    ip.charge(n);
    ip.alloc(mul(n, kObjBytes));
    std::vector<Obj> v(ip.o.end() - static_cast<std::ptrdiff_t>(n), ip.o.end());
    ip.o.resize(ip.o.size() - n);
    ip.push(ip.arr(std::move(v)));
}

// La place de seek dans hay ; le travail se compte au fur et à mesure (une recherche simple peut coûter leur produit)
std::optional<size_t> findIn(Interp& ip, std::string_view hay, std::string_view seek)
{
    if (seek.empty()) return 0;
    size_t compared = 0;
    for (size_t i = 0; i + seek.size() <= hay.size(); ++i) {
        size_t same = 0;
        while (same < seek.size() && hay[i + same] == seek[same]) ++same;
        compared += same + 1;
        if (same == seek.size()) {
            ip.chargeBytes(compared);
            return i;
        }
        if (compared >= 1 << 16) ip.chargeBytes(compared), compared = 0;
    }
    ip.chargeBytes(compared);
    return std::nullopt;
}

template <bool Anchored> void search(Interp& ip)
{
    const Obj seek = ip.popStr(), s = literal(ip.popStr());
    ip.chargeBytes(static_cast<size_t>(s.len) + seek.len);
    const std::string_view hay = s.bytes();
    const auto at = Anchored ? (hay.starts_with(seek.bytes()) ? std::optional<size_t>(0) : std::nullopt) : findIn(ip, hay, seek.bytes());
    if (!at) {
        ip.push(s);
        return ip.pushBool(false);
    }
    ip.push(intervalOf(s, *at + seek.len, s.len - *at - seek.len));
    ip.push(intervalOf(s, *at, seek.len));
    if (!Anchored) ip.push(intervalOf(s, 0, *at));
    ip.pushBool(true);
}

void token(Interp& ip)
{
    const Obj v = ip.pop();
    if (!v.isStr() && v.t != T::File) raise("typecheck");
    const size_t id = v.isStr() ? ip.addSource(Source::ofString(v)) : v.id();
    const auto found = ip.scan(id);
    if (!found) return ip.pushBool(false);
    if (v.isStr()) {
        const size_t used = std::min<size_t>(ip.srcs.position(id).value_or(v.len), v.len);
        ip.push(literal(intervalOf(v, used, v.len - used)));
    }
    ip.push(*found);
    ip.pushBool(true);
}

// ---------- Fichiers ----------

void currentfile(Interp& ip)
{
    size_t id = ip.mainSource;
    for (size_t i = ip.e.size(); i-- > 0;)
        if (ip.e[i].k == Frame::K::File) {
            id = ip.e[i].i;
            break;
        }
    ip.push(Obj::of(T::File, static_cast<int64_t>(id)));
}

size_t popFile(Interp& ip)
{
    const Obj v = ip.pop();
    if (v.t != T::File) raise("typecheck");
    return v.id();
}

void read(Interp& ip)
{
    const int c = ip.srcs.read(popFile(ip));
    if (c >= 0) ip.pushInt(c);
    ip.pushBool(c >= 0);
}

void pushRead(Interp& ip, const Obj& s, size_t n, bool whole)
{
    ip.push(literal(intervalOf(s, 0, n)));
    ip.pushBool(whole);
}

void readstring(Interp& ip)
{
    const Obj s = ip.popStr();
    const size_t f = popFile(ip);
    size_t n = 0;
    for (int c = 0; n < s.len && (c = ip.srcs.read(f)) >= 0; ++n) s.setByte(n, static_cast<uint8_t>(c));
    pushRead(ip, s, n, n == s.len);
}

void readhexstring(Interp& ip)
{
    const Obj s = ip.popStr();
    const size_t f = popFile(ip);
    size_t n = 0;
    int hi = -1;
    while (n < s.len) {
        const int c = ip.srcs.read(f);
        if (c < 0) break;
        const int v = hexVal(c);
        if (v < 0) continue;
        if (hi < 0) hi = v;
        else s.setByte(n++, static_cast<uint8_t>(hi << 4 | v)), hi = -1;
    }
    pushRead(ip, s, n, n == s.len);
}

void readline(Interp& ip)
{
    const Obj s = ip.popStr();
    const size_t f = popFile(ip);
    size_t n = 0;
    bool eol = false;
    for (int c = ip.srcs.read(f); c >= 0; c = ip.srcs.read(f)) {
        if (c == '\n' || c == '\r') {
            if (c == '\r' && ip.srcs.peek(f) == '\n') ip.srcs.read(f);
            eol = true;
            break;
        }
        if (n >= s.len) raise("rangecheck");
        s.setByte(n++, static_cast<uint8_t>(c));
    }
    pushRead(ip, s, n, eol || n > 0);
}

// La fin d'une section eexec : la police du programme devient trouvable, même s'il ne l'a pas définie jusqu'au bout
void closefile(Interp& ip)
{
    const size_t f = popFile(ip);
    const bool eexec = f < ip.srcs.list.size() && ip.srcs.list[f].kind == Source::Kind::Eexec;
    ip.srcs.close(f);
    if (!eexec) return;
    ip.charge(ip.d.size());
    Dict* font = nullptr;
    for (size_t i = ip.d.size(); i-- > 0 && !font;)
        if (ip.find(ip.d[i], "FontName")) font = ip.d[i];
    if (!font) return;
    if (!ip.find(font, "CharStrings")) {
        // Certains programmes laissent « /CharStrings dict » sur la pile
        ip.charge(ip.o.size());
        for (size_t i = ip.o.size(); i-- > 1;)
            if (ip.o[i].isDict() && ip.o[i - 1].isName() && *ip.o[i - 1].n == "CharStrings") {
                ip.put(font, "CharStrings", ip.o[i]);
                break;
            }
    }
    addFid(ip, font);
    const Obj name = ip.get(font, "FontName");
    ip.fontdir->put(ip.key(name), name, Obj::dict(font));
}

void fileposition(Interp& ip)
{
    const auto p = ip.srcs.position(popFile(ip));
    if (!p) raise("ioerror");
    ip.pushInt(static_cast<int64_t>(*p));
}

void setfileposition(Interp& ip)
{
    const size_t p = ip.popSize(), f = popFile(ip);
    if (!ip.srcs.setPosition(f, p)) raise("ioerror");
}

void flushfile(Interp& ip)
{
    const size_t f = popFile(ip);
    if (f == ip.mainSource) return;
    while (ip.srcs.read(f) >= 0) {}
}

void status(Interp& ip)
{
    const Obj v = ip.pop();
    ip.pushBool(v.t == T::File && ip.srcs.available(v.id()) >= 0);
}

// Un programme n'atteint pas le disque : seuls les fichiers standard existent, et ce qu'on y écrit se perd
void file(Interp& ip)
{
    ip.pop();
    const std::string name = ip.popName();
    if (name == "%stdin") return ip.push(Obj::of(T::File, static_cast<int64_t>(ip.mainSource)));
    if (name != "%stdout" && name != "%stderr" && name != "%lineedit" && name != "%statementedit") raise("invalidfileaccess");
    ip.push(Obj::of(T::File, static_cast<int64_t>(ip.addSource(Source::ofBytes({})))));
}

size_t bytesSource(Interp& ip, const Obj& s)
{
    ip.alloc(s.len);
    return ip.addSource(Source::ofBytes(std::string(s.bytes())));
}

void eexec(Interp& ip)
{
    const Obj v = ip.pop();
    if (v.t != T::File && !v.isStr()) raise("typecheck");
    const size_t id = ip.addSource(Source::ofEexec(v.isStr() ? bytesSource(ip, v) : v.id()));
    // Des programmes Type 1 oublient « currentdict end » avant eexec, et leur partie chiffrée attend la police sur la pile
    if (ip.o.empty()) {
        Dict* font = ip.currentDict();
        const Obj type = ip.get(font, "FontType");
        if (ip.find(font, "FontName") && ip.find(font, "FontMatrix") && type.isNum() && type.num() == 1) ip.push(Obj::dict(font));
    }
    ip.begin(ip.systemdict); // que le programme retire avec end
    Frame f;
    f.k = Frame::K::File;
    f.i = id;
    ip.pushFrame(std::move(f));
}

// source [paramètres] /Nom filter ; SubFileDecode a ses propres opérandes, un compte et une chaîne
void filter(Interp& ip)
{
    const std::string name = ip.popName();
    FilterParams p;
    if (name == "SubFileDecode") {
        if (ip.top().isDict()) {
            const Dict* d = ip.popDict();
            const Obj count = ip.get(d, "EODCount"), eod = ip.get(d, "EODString");
            if (count.isNum() && count.num() > 0) p.eodCount = static_cast<size_t>(toInt(count.num()));
            if (eod.isStr()) p.eodString = eod.bytes();
        } else {
            p.eodString = ip.popStr().bytes();
            p.eodCount = ip.popSize();
            if (!ip.o.empty() && ip.top().isDict()) ip.pop();
        }
    } else if (!ip.o.empty() && ip.top().isDict()) {
        const Dict* d = ip.popDict();
        const auto num = [&](const char* k, double or_) {
            const Obj v = ip.get(d, k);
            return v.isNum() ? v.num() : or_;
        };
        p.earlyChange = num("EarlyChange", 1) != 0;
        p.predictor = toInt(num("Predictor", 1));
        p.colors = toInt(num("Colors", 1));
        p.bpc = toInt(num("BitsPerComponent", 8));
        p.columns = toInt(num("Columns", 1));
        const auto flag = [&](const char* k, bool or_) {
            const Obj v = ip.get(d, k);
            return v.t == T::Bool ? v.i != 0 : or_;
        };
        const auto side = [&](const char* k, double or_) { return static_cast<size_t>(std::clamp(num(k, or_), 0.0, 1048576.0)); };
        p.fax.k = toInt(num("K", 0));
        p.fax.columns = std::max<size_t>(side("Columns", 1728), 1);
        p.fax.rows = side("Rows", 0);
        p.fax.blackIs1 = flag("BlackIs1", false);
        p.fax.byteAlign = flag("EncodedByteAlign", false);
        p.fax.endOfBlock = flag("EndOfBlock", true);
    }
    const Obj src = ip.pop();
    size_t up = 0;
    if (src.t == T::File) up = src.id();
    else if (src.isStr()) up = bytesSource(ip, src);
    else if (src.isProc()) { // appelée jusqu'à ce qu'elle rende une chaîne vide
        std::string data;
        for (int i = 0; i < 1000000; ++i) {
            ip.call(src);
            const Obj s = ip.popStr();
            if (s.len == 0) break;
            ip.alloc(s.len);
            data += s.bytes();
        }
        up = ip.addSource(Source::ofBytes(std::move(data)));
    } else raise("typecheck");
    if (name.ends_with("Encode") && name != "NullEncode") // les filtres qui encodent écrivent, et il n'y a nulle part où écrire
        return ip.push(Obj::of(T::File, static_cast<int64_t>(ip.addSource(Source::ofBytes({})))));
    ip.alloc(sizeof(FilterParams) + 512);
    size_t owned = 0;
    try {
        Source s = ip.srcs.filter(up, name, p, ip.limits.memory - std::min(ip.limits.memory, ip.memory), owned);
        ip.alloc(owned);
        ip.push(Obj::of(T::File, static_cast<int64_t>(ip.addSource(std::move(s)))));
    } catch (const Error& err) {
        if (err.kind == Error::Kind::Ps) ip.warn(err.message);
        throw;
    }
}

// ---------- Réglages lus ou posés par les programmes ----------

template <int N> void drop(Interp& ip)
{
    ip.need(N);
    ip.o.resize(ip.o.size() - N);
}

template <int N> void dropNumbers(Interp& ip)
{
    for (int i = 0; i < N; ++i) ip.popNum();
}

void nothing(Interp&) {}

// Les caches de l'imprimante n'existent pas ici, mais le prologue d'Illustrator compte ce que ces opérateurs empilent, et
// monte la limite par pas de 10000 jusqu'à la taille annoncée
constexpr int64_t kCacheSize = 1 << 20, kCacheLimit = 12500;
void cachestatus(Interp& ip)
{
    for (const int64_t v : {int64_t{0}, kCacheSize, int64_t{0}, int64_t{1000}, int64_t{0}, int64_t{1000}, kCacheLimit}) ip.pushInt(v);
}
void currentcacheparams(Interp& ip)
{
    ip.push(Obj::of(T::Mark, 0));
    for (const int64_t v : {kCacheSize, kCacheLimit, kCacheLimit}) ip.pushInt(v);
}
void ucachestatus(Interp& ip)
{
    ip.push(Obj::of(T::Mark, 0));
    for (const int64_t v : {int64_t{0}, kCacheSize, int64_t{0}, int64_t{1000}, kCacheLimit}) ip.pushInt(v);
}
void clearToMark(Interp& ip) { ip.o.resize(markPos(ip)); }

void currentsystemparams(Interp& ip)
{
    Dict* d = ip.dict(27);
    for (const char* k : {"MaxPatternCache", "MaxFontCache", "MaxFormCache", "MaxScreenStorage", "MaxDisplayList", "MaxOutlineCache", "MaxUPathCache",
                          "MaxStoredScreenCache", "MaxSourceList", "MaxDisplayAndSourceList", "MaxImageBuffer", "MaxRasterMemory", "MaxStackSize"})
        ip.put(d, k, Obj::integer(8 << 20));
    for (const char* k : {"CurFontCache", "CurFormCache", "CurPatternCache", "CurOutlineCache", "CurUPathCache", "CurScreenStorage", "CurDisplayList", "CurSourceList",
                          "CurStoredScreenCache", "CurInputDevice", "CurOutputDevice", "BuildTime"})
        ip.put(d, k, Obj::integer(0));
    ip.put(d, "ByteOrder", Obj::boolean(false));
    ip.put(d, "RealFormat", ip.str("IEEE"));
    ip.push(Obj::dict(d));
}

void currentuserparams(Interp& ip)
{
    static constexpr std::pair<const char*, int64_t> kParams[] = {
        {"MaxPatternItem", 20000}, {"MaxFormItem", 100000}, {"MaxFontItem", 12500}, {"MaxUPathItem", 0}, {"MaxLocalVM", 1 << 30}, {"MaxGlobalVM", 1 << 30},
        {"VMReclaim", 0}, {"VMThreshold", 1 << 20}, {"MaxDictStack", 1000}, {"MaxExecStack", 100000}, {"MaxOpStack", 100000}, {"MinFontCompress", 100},
        {"MaxSuperScreen", 1016}, {"JobTimeout", 0}, {"WaitTimeout", 0}, {"HalftoneMode", 0}};
    Dict* d = ip.dict(20);
    for (const auto& [k, v] : kParams) ip.put(d, k, Obj::integer(v));
    ip.put(d, "AccurateScreens", Obj::boolean(false));
    ip.put(d, "IdiomRecognition", Obj::boolean(false));
    ip.push(Obj::dict(d));
}

void currentpagedevice(Interp& ip)
{
    Dict* d = ip.dict(8);
    ip.put(d, "PageSize", ip.arr({Obj::integer(612), Obj::integer(792)}));
    ip.put(d, "HWResolution", ip.arr({Obj::integer(72), Obj::integer(72)}));
    ip.put(d, "Policies", Obj::dict(ip.dict(2)));
    ip.put(d, "ProcessColorModel", ip.lit("DeviceCMYK"));
    ip.put(d, "Separations", Obj::boolean(false));
    ip.push(Obj::dict(d));
}

template <int N> void currentscreen(Interp& ip)
{
    for (int i = 0; i < N; ++i) {
        ip.pushNum(60);
        ip.pushNum(45);
        ip.push(ip.arr({ip.exec("pop"), Obj::real(0)}, true));
    }
}

template <int N> void emptyProcs(Interp& ip)
{
    for (int i = 0; i < N; ++i) ip.push(ip.arr({}, true));
}

void internaldict(Interp& ip)
{
    ip.popInt();
    Obj v = ip.get(ip.systemdict, "ImagineInternal");
    if (!v.isDict()) ip.put(ip.systemdict, "ImagineInternal", v = Obj::dict(ip.dict(10)));
    ip.push(v);
}

void vmstatus(Interp& ip)
{
    ip.pushInt(static_cast<int64_t>(ip.saves.size()));
    ip.pushInt(static_cast<int64_t>(ip.memory));
    ip.pushInt(1 << 30);
}

void execform(Interp& ip)
{
    Dict* d = ip.popDict();
    const Obj matrix = ip.get(d, "Matrix"), box = ip.get(d, "BBox"), paint = ip.get(d, "PaintProc");
    const M m = matrix.isArr() ? matrixOf(matrix) : M();
    if (paint.t == T::Null) raise("undefined");
    ip.runBody([&] {
        ip.gs.ctm = m.then(ip.gs.ctm);
        if (box.isArr()) {
            const auto b = numbers4(box);
            clipTo(ip, rectPath(ip.gs.ctm, b[0], b[1], b[2] - b[0], b[3] - b[1]), false);
        }
        ip.push(Obj::dict(d));
        ip.call(paint);
    });
}

// ---------- Ressources ----------

Dict* category(Interp& ip, const std::string& name)
{
    const Obj v = ip.get(ip.resources, name);
    if (v.isDict()) return v.d;
    Dict* d = ip.dict(20);
    ip.put(ip.resources, name, Obj::dict(d));
    return d;
}

void findresource(Interp& ip)
{
    const std::string cat = ip.popName();
    const Obj k = ip.pop();
    if (cat == "Font") return ip.push(Obj::dict(findFont(ip, k)));
    if (cat == "Category") return ip.push(Obj::dict(category(ip, textOf(k))));
    if (const Obj* v = category(ip, cat)->find(ip.key(k))) return ip.push(Obj(*v));
    if (cat == "Encoding")
        if (const Obj* v = ip.systemdict->find(ip.key(k))) return ip.push(Obj(*v));
    if (cat == "ColorSpace" || cat == "ColorRendering" || cat == "Halftone") return ip.push(Obj::dict(ip.dict(1)));
    raise("undefinedresource");
}

void defineresource(Interp& ip)
{
    const std::string cat = ip.popName();
    const Obj v = ip.pop(), k = ip.pop();
    if (v.isDict() && (cat == "Font" || cat == "CIDFont")) {
        addFid(ip, v.d);
        if (cat == "Font" && !ip.fontdir->put(ip.key(k), k, v)) ip.alloc(sizeof(Dict::Entry));
    }
    if (!category(ip, cat)->put(ip.key(k), k, v)) ip.alloc(sizeof(Dict::Entry));
    ip.push(v);
}

void undefineresource(Interp& ip)
{
    const std::string cat = ip.popName();
    const Obj k = ip.pop();
    category(ip, cat)->remove(ip.key(k));
}

void resourcestatus(Interp& ip)
{
    const std::string cat = ip.popName();
    const Key k = ip.key(ip.pop());
    const bool known = category(ip, cat)->find(k) || (cat == "Font" && ip.fontdir->find(k));
    if (known) ip.pushInt(1), ip.pushInt(0);
    ip.pushBool(known);
}

void resourceforall(Interp& ip)
{
    const std::string cat = ip.popName();
    const Obj scratch = ip.popStr(), proc = ip.pop();
    ip.pop();
    const auto entries = category(ip, cat)->entries;
    ip.charge(entries.size());
    ip.alloc(mul(entries.size(), 2 * kObjBytes));
    for (const auto& en : entries) {
        const std::string t = textOf(en.key);
        if (!en.live || !scratch.putBytes(0, t)) continue;
        ip.push(literal(intervalOf(scratch, 0, t.size())));
        ip.call(proc);
    }
}

// ---------- Tracés et objets de l'utilisateur ----------

OpId opNamed(std::string_view name)
{
    static const auto table = [] {
        std::unordered_map<std::string_view, OpId> m;
        for (size_t i = 0; i < operators().size(); ++i) m.emplace(operators()[i].name, static_cast<OpId>(i));
        return m;
    }();
    const auto it = table.find(name);
    if (it == table.end()) raise("typecheck");
    return it->second;
}

// Un tableau de nombres et de noms d'opérateurs qui construit le tracé
void userPath(Interp& ip, const Obj& a)
{
    if (!a.isArr()) raise("typecheck");
    ip.charge(a.len);
    ip.gs.path.clear();
    ip.gs.cur.reset();
    ip.gs.start.reset();
    for (size_t i = 0; i < a.len; ++i) {
        const Obj v = a.at(i);
        if (v.isName() || v.t == T::Op) {
            const OpId op = v.isName() ? opNamed(*v.n) : static_cast<OpId>(v.i);
            const std::string_view n = operators()[op].name;
            if (n == "setbbox") drop<4>(ip);
            else if (n != "ucache") ip.callOp(op);
        } else ip.push(v);
    }
}

void uappend(Interp& ip)
{
    const Obj a = ip.pop();
    SegPath before = std::move(ip.gs.path);
    userPath(ip, a);
    before.insert(before.end(), ip.gs.path.begin(), ip.gs.path.end());
    ip.gs.path = std::move(before);
}

template <int Kind> void userPaint(Interp& ip)
{
    std::optional<M> m;
    if (ip.o.size() >= 2 && ip.top().isArr() && ip.top().len == 6 && ip.top(1).isArr()) {
        bool numbers = true;
        for (size_t i = 0; i < 6; ++i) numbers = numbers && ip.top().at(i).isNum();
        if (numbers) m = ip.popMatrix();
    }
    const Obj a = ip.pop();
    ip.runBody([&] {
        userPath(ip, a);
        if (m) ip.gs.ctm = m->then(ip.gs.ctm);
        if (Kind == 2) strokeCurrent(ip);
        else fillCurrent(ip, Kind == 1);
    });
}

void defineuserobject(Interp& ip)
{
    const Obj v = ip.pop();
    const size_t i = ip.popSize();
    Obj a = ip.get(ip.userdict, "UserObjects");
    if (!a.isArr() || a.len <= i) {
        if (i >= 100000) raise("limitcheck");
        ip.charge(i + 1);
        ip.alloc(mul(i + 1, kObjBytes));
        auto all = a.isArr() ? items(a) : std::vector<Obj>();
        all.resize(i + 1);
        ip.put(ip.userdict, "UserObjects", a = ip.arr(std::move(all)));
    }
    a.set(i, v);
}

void execuserobject(Interp& ip)
{
    const size_t i = ip.popSize();
    const Obj a = ip.get(ip.userdict, "UserObjects");
    if (!a.isArr() || i >= a.len) raise("undefined");
    ip.execValue(a.at(i));
}
} // namespace

std::string textOf(const Obj& o)
{
    switch (o.t) {
    case T::Int: return std::to_string(o.i);
    case T::Real: {
        char b[400];
        const bool whole = o.r == std::trunc(o.r) && std::abs(o.r) < 1e15;
        const auto r = whole ? std::to_chars(b, b + sizeof b, o.r, std::chars_format::fixed, 1) : std::to_chars(b, b + sizeof b, o.r);
        return {b, r.ptr};
    }
    case T::Bool: return o.i ? "true" : "false";
    case T::Name:
    case T::Str: return std::string(o.text());
    case T::Op: return operators()[static_cast<size_t>(o.i)].name;
    default: return "--nostringval--";
    }
}

void basicOps(std::vector<Op>& t)
{
    const auto mark = +[](Interp& ip) { ip.push(Obj::of(T::Mark, 0)); };
    const std::initializer_list<Op> ops = {
        {"pop", popOp}, {"exch", exch}, {"dup", dup}, {"copy", copy}, {"index", index}, {"roll", roll},
        {"clear", [](Interp& ip) { ip.o.clear(); }},
        {"count", [](Interp& ip) { ip.pushInt(static_cast<int64_t>(ip.o.size())); }},
        {"mark", mark}, {"[", mark}, {"<<", mark}, {"]", arrayClose}, {">>", dictClose},
        {"cleartomark", clearToMark},
        {"counttomark", [](Interp& ip) { ip.pushInt(static_cast<int64_t>(ip.o.size() - markPos(ip) - 1)); }},
        // calculs
        {"add", [](Interp& ip) { arith(ip, addTo, [](double a, double b) { return a + b; }); }},
        {"sub", [](Interp& ip) { arith(ip, subTo, [](double a, double b) { return a - b; }); }},
        {"mul", [](Interp& ip) { arith(ip, mulTo, [](double a, double b) { return a * b; }); }},
        {"div", divide}, {"idiv", idiv<false>}, {"mod", idiv<true>}, {"neg", negate<false>}, {"abs", negate<true>},
        {"ceiling", rounded<ceilOf>}, {"floor", rounded<floorOf>}, {"round", rounded<roundOf>}, {"truncate", rounded<truncOf>},
        {"sqrt", [](Interp& ip) { const double a = ip.popNum(); if (a < 0) raise("rangecheck"); ip.pushNum(std::sqrt(a)); }},
        {"sin", [](Interp& ip) { finite(ip, std::sin(ip.popNum() * kRad)); }},
        {"cos", [](Interp& ip) { finite(ip, std::cos(ip.popNum() * kRad)); }},
        {"atan", atanOp},
        {"exp", [](Interp& ip) { const double x = ip.popNum(), b = ip.popNum(); finite(ip, std::pow(b, x)); }},
        {"ln", [](Interp& ip) { ip.pushNum(std::log(positive(ip))); }},
        {"log", [](Interp& ip) { ip.pushNum(std::log10(positive(ip))); }},
        {"rand", rand}, {"srand", [](Interp& ip) { ip.popInt(); }}, {"rrand", [](Interp& ip) { ip.pushInt(0); }},
        // comparaisons
        {"eq", equal<true>}, {"ne", equal<false>},
        {"gt", [](Interp& ip) { compare(ip, [](int c) { return c > 0; }); }},
        {"ge", [](Interp& ip) { compare(ip, [](int c) { return c >= 0; }); }},
        {"lt", [](Interp& ip) { compare(ip, [](int c) { return c < 0; }); }},
        {"le", [](Interp& ip) { compare(ip, [](int c) { return c <= 0; }); }},
        {"and", [](Interp& ip) { logic(ip, [](int64_t a, int64_t b) { return a & b; }); }},
        {"or", [](Interp& ip) { logic(ip, [](int64_t a, int64_t b) { return a | b; }); }},
        {"xor", [](Interp& ip) { logic(ip, [](int64_t a, int64_t b) { return a ^ b; }); }},
        {"not", notOp}, {"bitshift", bitshift},
        {"true", [](Interp& ip) { ip.pushBool(true); }},
        {"false", [](Interp& ip) { ip.pushBool(false); }},
        {"null", [](Interp& ip) { ip.push(Obj()); }},
        // exécution
        {"exec", [](Interp& ip) { ip.execValue(ip.pop()); }},
        {"if", ifOp}, {"ifelse", ifelse}, {"for", forOp}, {"repeat", repeat}, {"loop", loop}, {"exit", exitOp},
        {"stop", [](Interp&) { throw Error{Error::Kind::Stop, "", {}}; }},
        {"stopped", stopped},
        {"quit", [](Interp&) { throw Error{Error::Kind::Quit, "", {}}; }},
        {"forall", forall},
        {"countexecstack", [](Interp& ip) { ip.pushInt(static_cast<int64_t>(ip.e.size())); }},
        {"execstack", execstack},
        // types
        {"type", [](Interp& ip) { const Obj v = ip.pop(); ip.push(ip.exec(typeName(v))); }},
        {"cvlit", convert<false>}, {"cvx", convert<true>},
        {"xcheck", [](Interp& ip) { const Obj v = ip.pop(); ip.pushBool(v.isExec()); }},
        // les droits d'accès ne sont pas appliqués
        {"readonly", [](Interp& ip) { ip.need(1); }}, {"executeonly", [](Interp& ip) { ip.need(1); }}, {"noaccess", [](Interp& ip) { ip.need(1); }},
        {"rcheck", [](Interp& ip) { ip.pop(); ip.pushBool(true); }}, {"wcheck", [](Interp& ip) { ip.pop(); ip.pushBool(true); }},
        {"cvi", cvi}, {"cvr", [](Interp& ip) { ip.pushNum(numberIn(ip, "syntaxerror")); }}, {"cvn", cvn}, {"cvs", cvs}, {"cvrs", cvrs}, {"bind", bind},
        // dictionnaires
        {"dict", dictOp}, {"maxlength", maxlength}, {"begin", [](Interp& ip) { ip.begin(ip.popDict()); }}, {"end", end}, {"def", def},
        {"ND", def}, {"NP", putOp}, // raccourcis habituels des polices Type 1
        {"load", load}, {"store", storeOp}, {"get", getOp}, {"put", putOp}, {"known", known}, {"undef", undef}, {"where", where},
        {"currentdict", [](Interp& ip) { ip.push(Obj::dict(ip.currentDict())); }},
        {"countdictstack", [](Interp& ip) { ip.pushInt(static_cast<int64_t>(ip.d.size())); }},
        {"dictstack", dictstack}, {"cleardictstack", [](Interp& ip) { ip.d.resize(3); }},
        // chaînes et tableaux
        {"array", array}, {"string", string}, {"length", length}, {"getinterval", getinterval}, {"putinterval", putinterval}, {"aload", aload},
        {"astore", astore}, {"packedarray", packedarray}, {"search", search<false>}, {"anchorsearch", search<true>}, {"token", token},
    };
    t.insert(t.end(), ops);
}

void miscOps(std::vector<Op>& t)
{
    const auto no = +[](Interp& ip) { ip.pushBool(false); };
    const auto zero = +[](Interp& ip) { ip.pushInt(0); };
    const auto popBool = +[](Interp& ip) { ip.popBool(); };
    const auto popDict = +[](Interp& ip) { ip.popDict(); };
    const auto emptyDict = +[](Interp& ip) { ip.push(Obj::dict(ip.dict(4))); };
    const std::initializer_list<Op> ops = {
        {"currentfile", currentfile}, {"read", read}, {"readstring", readstring}, {"readhexstring", readhexstring}, {"readline", readline},
        {"bytesavailable", [](Interp& ip) { ip.pushInt(ip.srcs.available(popFile(ip))); }},
        {"closefile", closefile}, {"resetfile", [](Interp& ip) { ip.srcs.reset(popFile(ip)); }}, {"fileposition", fileposition},
        {"setfileposition", setfileposition}, {"flushfile", flushfile}, {"status", status}, {"file", file}, {"write", drop<2>},
        {"writestring", drop<2>}, {"writehexstring", drop<2>}, {"eexec", eexec}, {"filter", filter}, {"flush", nothing},
        {"print", drop<1>}, {"=", drop<1>}, {"==", drop<1>}, {"stack", nothing}, {"pstack", nothing},
        // ressources et formulaires
        {"findresource", findresource}, {"defineresource", defineresource}, {"undefineresource", undefineresource}, {"resourcestatus", resourcestatus},
        {"resourceforall", resourceforall}, {"execform", execform},
        // tracés et objets de l'utilisateur
        {"ucache", nothing}, {"setbbox", dropNumbers<4>}, {"uappend", uappend}, {"ufill", userPaint<0>}, {"ueofill", userPaint<1>}, {"ustroke", userPaint<2>},
        {"defineuserobject", defineuserobject}, {"execuserobject", execuserobject}, {"undefineuserobject", [](Interp& ip) { ip.popSize(); }},
        // périphérique
        {"showpage", nothing}, {"copypage", nothing}, {"erasepage", nothing}, {"nulldevice", [](Interp& ip) { ip.gs.nullDev = true; }},
        {"realtime", zero}, {"usertime", zero}, {"vmstatus", vmstatus}, {"vmreclaim", drop<1>}, {"setvmthreshold", drop<1>},
        {"setglobal", popBool}, {"currentglobal", no}, {"setpacking", popBool}, {"currentpacking", no},
        {"gcheck", [](Interp& ip) { ip.pop(); ip.pushBool(false); }}, {"setshared", popBool}, {"currentshared", no},
        {"setpagedevice", popDict}, {"currentpagedevice", currentpagedevice}, {"setuserparams", popDict}, {"currentuserparams", currentuserparams},
        {"setsystemparams", popDict}, {"currentsystemparams", currentsystemparams}, {"setdevparams", drop<2>}, {"currentdevparams", emptyDict},
        {"setscreen", drop<3>}, {"currentscreen", currentscreen<1>}, {"setcolorscreen", drop<12>}, {"currentcolorscreen", currentscreen<4>},
        {"sethalftone", popDict}, {"currenthalftone", emptyDict}, {"settransfer", drop<1>}, {"currenttransfer", emptyProcs<1>}, {"setcolortransfer", drop<4>},
        {"currentcolortransfer", emptyProcs<4>}, {"setblackgeneration", drop<1>}, {"currentblackgeneration", emptyProcs<1>},
        {"setundercolorremoval", drop<1>}, {"currentundercolorremoval", emptyProcs<1>}, {"setcolorrendering", popDict}, {"currentcolorrendering", emptyDict},
        {"findcolorrendering", [](Interp& ip) { ip.need(1); ip.pushBool(true); }}, {"setsmoothness", dropNumbers<1>}, {"currentsmoothness", zero},
        {"internaldict", internaldict}, {"setucacheparams", clearToMark}, {"ucachestatus", ucachestatus}, {"setobjectformat", drop<1>}, {"currentobjectformat", zero},
        {"sethalftonephase", dropNumbers<2>}, {"echo", drop<1>}, {"prompt", nothing}, {"executive", nothing}, {"start", nothing},
        {"setcachelimit", drop<1>}, {"cachestatus", cachestatus}, {"setcacheparams", clearToMark}, {"currentcacheparams", currentcacheparams},
    };
    t.insert(t.end(), ops);
}

const std::vector<Op>& operators()
{
    static const std::vector<Op> table = [] {
        std::vector<Op> t;
        basicOps(t);
        miscOps(t);
        gfxOps(t);
        imageOps(t);
        shadingOps(t);
        fontOps(t);
        return t;
    }();
    return table;
}

void install(Interp& ip)
{
    const auto& ops = operators();
    for (size_t i = 0; i < ops.size(); ++i) ip.put(ip.systemdict, ops[i].name, Obj::of(T::Op, static_cast<int64_t>(i)));
    for (const auto& [name, d] : std::initializer_list<std::pair<const char*, Dict*>>{
             {"systemdict", ip.systemdict}, {"userdict", ip.userdict}, {"globaldict", ip.globaldict}, {"errordict", ip.errordict}, {"$error", ip.dollarError},
             {"statusdict", ip.statusdict}, {"FontDirectory", ip.fontdir}, {"GlobalFontDirectory", ip.fontdir}, {"SharedFontDirectory", ip.fontdir}})
        ip.put(ip.systemdict, name, Obj::dict(d));
    // Des valeurs simples : un programme qui les prend par get dans systemdict trouve un nombre
    ip.put(ip.systemdict, "languagelevel", Obj::integer(3));
    ip.put(ip.systemdict, "version", ip.str("3010"));
    ip.put(ip.systemdict, "product", ip.str("Imagine"));
    ip.put(ip.systemdict, "revision", Obj::integer(1));
    ip.put(ip.systemdict, "serialnumber", Obj::integer(0));
    ip.put(ip.statusdict, "product", ip.str("Imagine"));
    ip.put(ip.statusdict, "processcolors", ip.arr({Obj::integer(4)}, true));
    ip.put(ip.userdict, "#copies", Obj::integer(1));
    ip.put(ip.dollarError, "newerror", Obj::boolean(false));
    // Les erreurs passent par stopped ; ces procédures sont là pour les programmes qui les regardent
    const Obj stop = ip.arr({ip.exec("stop")}, true);
    for (const char* e : {"dictfull", "dictstackoverflow", "dictstackunderflow", "execstackoverflow", "handleerror", "interrupt", "invalidaccess", "invalidexit",
                          "invalidfileaccess", "invalidfont", "invalidrestore", "ioerror", "limitcheck", "nocurrentpoint", "rangecheck", "stackoverflow", "stackunderflow",
                          "syntaxerror", "timeout", "typecheck", "undefined", "undefinedfilename", "undefinedresult", "unmatchedmark", "unregistered", "VMerror",
                          "configurationerror", "undefinedresource"})
        ip.put(ip.errordict, e, stop);
    ip.put(ip.resources, "Category", Obj::dict(ip.dict(4)));
    installFonts(ip);
}

} // namespace img::ps

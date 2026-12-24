// Les opérateurs graphiques de PostScript : état graphique, matrices, tracés, peinture, masques et couleurs (porté de
// craft-libs, crates/ps/src/read : gstate.rs, ops/gfx.rs)
#include "postscriptgfx.h"

#include "stroke.h"
#include "translate.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace img::ps {

namespace {
constexpr double kPi = std::numbers::pi;
constexpr double kMaxDashes = 100000; // au-delà, le trait est plein : un motif minuscule ferait des milliards de morceaux
constexpr size_t kMaxClipDepth = 2000;
constexpr size_t kTintSamples = 4096; // échantillons d'un ton direct, répartis entre ses encres

double wrapped(double v, double m)
{
    const double r = std::fmod(v, m);
    return r < 0 ? r + m : r;
}
} // namespace

// ---------- Matrices et tracés ----------

M M::then(const M& o) const
{
    const auto& [a, b, c, d, e, f] = v;
    const auto& [p, q, r, s, t, u] = o.v;
    return {{a * p + b * r, a * q + b * s, c * p + d * r, c * q + d * s, e * p + f * r + t, e * q + f * s + u}};
}

std::optional<M> M::inv() const
{
    const auto& [a, b, c, d, e, f] = v;
    const double det = a * d - b * c;
    if (det == 0 || !std::isfinite(det)) return std::nullopt;
    const M m{{d / det, -b / det, -c / det, a / det, (c * f - d * e) / det, (b * e - a * f) / det}};
    return m.finite() ? std::optional(m) : std::nullopt;
}

bool M::finite() const
{
    return std::ranges::all_of(v, [](double x) { return std::isfinite(x); });
}

Seg Seg::map(const M& m) const
{
    Seg s = *this;
    for (size_t i = 0; i < 6; i += 2) {
        const Pt q = m.apply(p[i], p[i + 1]);
        s.p[i] = q.x;
        s.p[i + 1] = q.y;
    }
    return s;
}

std::pair<double, bool> arcSweep(double a0, double a1, bool negative)
{
    double sweep = a1 - a0;
    if (!negative && a1 < a0) sweep = wrapped(std::fmod(a1, 360) - std::fmod(a0, 360), 360);
    else if (negative && a1 > a0) sweep = -wrapped(std::fmod(a0, 360) - std::fmod(a1, 360), 360);
    constexpr double kMax = kMaxArcTurns * 360;
    if (!std::isfinite(sweep)) return {0, true};
    if (std::abs(sweep) <= kMax) return {sweep, false};
    const double sign = sweep < 0 ? -1 : 1;
    return {sign * (kMax - 720 + wrapped(sign * (std::fmod(a1, 720) - std::fmod(a0, 720)), 720)), true};
}

bool arcCurves(double cx, double cy, double r, double a0, double a1, size_t maxSegments, Pt& start, std::vector<std::array<double, 6>>& curves)
{
    a0 *= kPi / 180;
    a1 *= kPi / 180;
    start = {cx + r * std::cos(a0), cy + r * std::sin(a0)};
    const double sweep = a1 - a0;
    if (!std::isfinite(sweep) || sweep == 0) return true;
    // Un quart de cercle s'écarte d'environ 0,00027253 r ; l'écart suit la puissance six de l'angle
    const double parts = std::ceil(std::pow(std::max(std::abs(r) * 0.00027253 / 0.1, 1.0), 1.0 / 6));
    const double needed = std::max(std::ceil(std::abs(sweep) / (kPi / 2) * parts), 1.0);
    if (!(needed <= static_cast<double>(maxSegments))) return false;
    const auto n = static_cast<size_t>(needed);
    const double step = sweep / static_cast<double>(n), k = 4.0 / 3 * std::tan(step / 4);
    curves.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        const double a = a0 + step * static_cast<double>(i), b = a + step;
        const double ca = std::cos(a), sa = std::sin(a), cb = std::cos(b), sb = std::sin(b);
        curves.push_back({cx + r * (ca - k * sa), cy + r * (sa + k * ca), cx + r * (cb + k * sb), cy + r * (sb - k * cb), cx + r * cb, cy + r * sb});
    }
    return true;
}

std::optional<std::array<double, 4>> pathBox(const SegPath& path)
{
    std::optional<std::array<double, 4>> b;
    for (const Seg& s : path) {
        const size_t n = s.k == Seg::K::Close ? 0 : s.k == Seg::K::Curve ? 6 : 2;
        for (size_t i = 0; i < n; i += 2) {
            const double x = s.p[i], y = s.p[i + 1];
            if (!b) b = {x, y, x, y};
            b = {std::min((*b)[0], x), std::min((*b)[1], y), std::max((*b)[2], x), std::max((*b)[3], y)};
        }
    }
    return b;
}

bool dashesOk(const SegPath& path, const std::vector<double>& dash)
{
    double period = 0, len = 0;
    for (const double d : dash) {
        if (!std::isfinite(d) || d < 0) return false;
        period += d;
    }
    if (!std::isfinite(period) || period <= 0) return false;
    Pt cur;
    for (const Seg& s : path) {
        if (s.k == Seg::K::Close) continue;
        if (s.k != Seg::K::Move)
            for (size_t i = 0; i < (s.k == Seg::K::Curve ? 6u : 2u); i += 2) {
                len += std::hypot(s.p[i] - cur.x, s.p[i + 1] - cur.y);
                cur = {s.p[i], s.p[i + 1]};
            }
        cur = s.end();
    }
    return std::isfinite(len) && len / period * static_cast<double>(dash.size()) <= kMaxDashes;
}

SegPath flattened(const SegPath& path, double tol)
{
    SegPath out;
    out.reserve(path.size());
    Pt cur;
    for (const Seg& s : path) {
        if (s.k != Seg::K::Curve) {
            out.push_back(s);
            if (s.k != Seg::K::Close) cur = s.end();
            continue;
        }
        const auto& p = s.p;
        const double d = std::hypot(p[0] - cur.x, p[1] - cur.y) + std::hypot(p[2] - p[0], p[3] - p[1]) + std::hypot(p[4] - p[2], p[5] - p[3]);
        const double want = std::ceil(std::sqrt(d / std::max(tol, 0.05)));
        const int n = want >= 1 ? static_cast<int>(std::min(want, 256.0)) : 1;
        for (int i = 1; i <= n; ++i) {
            const double t = static_cast<double>(i) / n, m = 1 - t, a = m * m * m, b = 3 * m * m * t, c = 3 * m * t * t, e = t * t * t;
            out.push_back(Seg::line({a * cur.x + b * p[0] + c * p[2] + e * p[4], a * cur.y + b * p[1] + c * p[3] + e * p[5]}));
        }
        cur = s.end();
    }
    return out;
}

SegPath strokedOutline(const SegPath& path, double width, int64_t cap, int64_t join, double miter, const std::vector<double>& dash, double phase, double tol)
{
    ShapeStroke s;
    s.width = static_cast<float>(width);
    s.cap = cap == 1 ? LineCap::Round : cap == 2 ? LineCap::Square : LineCap::Butt;
    s.join = join == 1 ? LineJoin::Round : join == 2 ? LineJoin::Bevel : LineJoin::Miter;
    s.miterLimit = static_cast<float>(miter);
    std::vector<double> pattern;
    if (std::isfinite(phase) && dashesOk(path, dash)) pattern = dash;
    if (pattern.size() % 2) pattern.insert(pattern.end(), dash.begin(), dash.end());
    SegPath out;
    std::vector<PathPoint> line;
    const auto flush = [&](bool closed) {
        if (line.size() > 1 || (closed && !line.empty()))
            for (const auto& poly : strokePieces(line, closed, s, pattern, phase)) {
                if (out.size() + poly.size() >= kMaxPath) raise("limitcheck");
                for (size_t i = 0; i < poly.size(); ++i) out.push_back(i ? Seg::line({poly[i].x, poly[i].y}) : Seg::move({poly[i].x, poly[i].y}));
                out.push_back(Seg::close());
            }
        line.clear();
    };
    for (const Seg& g : flattened(path, tol)) {
        if (g.k == Seg::K::Close) {
            flush(true);
            continue;
        }
        if (g.k == Seg::K::Move) flush(false);
        line.push_back({g.p[0], g.p[1]});
    }
    flush(false);
    return out;
}

std::vector<ClipPtr> clipChain(ClipPtr c)
{
    std::vector<ClipPtr> v;
    for (; c; c = c->parent) v.push_back(c);
    std::ranges::reverse(v);
    return v;
}

// ---------- Espaces de couleur ----------

size_t Space::comps() const { return k == K::Rgb || k == K::Lab ? 3 : k == K::Cmyk ? 4 : k == K::Tint ? std::max<size_t>(names.size(), 1) : 1; }

std::vector<double> Space::initial() const
{
    if (k == K::Cmyk) return {0, 0, 0, 1};
    return std::vector<double>(comps(), k == K::Tint ? 1.0 : 0.0);
}

SpacePtr Space::simple(K k)
{
    auto s = std::make_shared<Space>();
    s->k = k;
    return s;
}
SpacePtr Space::gray() { static const SpacePtr s = simple(K::Gray); return s; }
SpacePtr Space::rgb() { static const SpacePtr s = simple(K::Rgb); return s; }
SpacePtr Space::cmyk() { static const SpacePtr s = simple(K::Cmyk); return s; }

std::vector<double> numbers(const Obj& a)
{
    std::vector<double> v;
    for (size_t i = 0; a.isArr() && i < a.len; ++i)
        if (const Obj o = a.at(i); o.isNum()) v.push_back(o.num());
    return v;
}

std::array<double, 4> numbers4(const Obj& a)
{
    const auto v = numbers(a);
    if (v.size() != 4) raise("rangecheck");
    return {v[0], v[1], v[2], v[3]};
}

std::optional<double> numberOf(Interp& ip, const Dict* d, std::string_view key) { return ip.get(d, key).number(); }

uint8_t to8(double v) { return static_cast<uint8_t>(v >= 1 ? 255 : v > 0 ? std::lround(v * 255) : 0); }

SpacePtr parseSpace(Interp& ip, const Obj& o, int depth)
{
    if (depth > 8) raise("limitcheck");
    const Obj head = o.isArr() ? o.at(0) : o;
    if (!head.isName()) raise("typecheck");
    const std::string& family = *head.n;
    const auto param = [&](size_t i) {
        if (!o.isArr() || i + 1 >= o.len) raise("rangecheck");
        return o.at(i + 1);
    };
    if (family == "DeviceGray" || family == "CalGray" || family == "G" || family == "CIEBasedA") return Space::gray();
    if (family == "DeviceRGB" || family == "CalRGB" || family == "RGB" || family == "CIEBasedABC" || family == "CIEBasedDEF") return Space::rgb();
    if (family == "DeviceCMYK" || family == "CMYK" || family == "CIEBasedDEFG") return Space::cmyk();
    if (family == "Lab") return Space::simple(Space::K::Lab);
    if (family == "Pattern") return Space::simple(Space::K::Pattern);
    if (family == "ICCBased") {
        const Obj d = o.isArr() ? o.at(1) : Obj();
        const double n = d.isDict() ? numberOf(ip, d.d, "N").value_or(3) : 3;
        return n == 1 ? Space::gray() : n == 4 ? Space::cmyk() : Space::rgb();
    }
    auto s = std::make_shared<Space>();
    if (family == "Separation" || family == "DeviceN") {
        s->k = Space::K::Tint;
        const Obj names = param(0);
        if (names.isArr())
            for (size_t i = 0; i < names.len; ++i) s->names.push_back(textOf(names.at(i)));
        else s->names.push_back(textOf(names));
        ip.charge(s->names.size());
        ip.alloc(s->names.size() * sizeof(std::string));
        s->base = parseSpace(ip, param(1), depth + 1);
        s->tint = param(2);
        s->written = std::make_shared<WrittenSpace>();
        s->id = ip.nextSpaceId++;
        return s;
    }
    if (family == "Indexed" || family == "I") {
        s->k = Space::K::Indexed;
        s->base = parseSpace(ip, param(0), depth + 1);
        const Obj hival = o.at(2), table = o.at(3);
        s->hival = hival.isNum() ? static_cast<size_t>(std::clamp(hival.num(), 0.0, 4095.0)) : 0;
        const size_t n = s->base->comps();
        if (table.isStr()) {
            ip.alloc(table.len);
            s->lookup = table.bytes();
        } else if (table.isProc()) {
            std::vector<double> comps(n);
            for (size_t i = 0; i <= s->hival; ++i) {
                ip.pushInt(static_cast<int64_t>(i));
                ip.call(table);
                for (size_t c = n; c-- > 0;) comps[c] = ip.popNum();
                for (const double c : comps) s->lookup.push_back(static_cast<char>(to8(c)));
            }
        } else raise("typecheck");
        return s;
    }
    raise("undefined");
}

namespace {
// La conversion d'un ton direct : une procédure, ou une fonction exponentielle
std::vector<double> evalTint(Interp& ip, const Obj& tint, const std::vector<double>& comps, size_t outs)
{
    std::vector<double> v(outs);
    if (tint.isDict()) {
        const auto c0 = numbers(ip.get(tint.d, "C0")), c1 = numbers(ip.get(tint.d, "C1"));
        const double n = numberOf(ip, tint.d, "N").value_or(1), x = std::pow(std::clamp(comps.empty() ? 0.0 : comps[0], 0.0, 1.0), n);
        for (size_t i = 0; i < outs; ++i) {
            const double a = i < c0.size() ? c0[i] : 0, b = i < c1.size() ? c1[i] : 1;
            v[i] = a + x * (b - a);
        }
        return v;
    }
    for (const double c : comps) ip.pushNum(c);
    ip.call(tint);
    for (size_t i = outs; i-- > 0;) v[i] = ip.popNum();
    return v;
}

DevColor labColor(double l, double a, double b)
{
    const double fy = (l + 16) / 116, fx = fy + a / 500, fz = fy - b / 200;
    const auto g = [](double t) { return t > 6.0 / 29 ? t * t * t : 3 * (6.0 / 29) * (6.0 / 29) * (t - 4.0 / 29); };
    const double x = 0.9505 * g(fx), y = g(fy), z = 1.089 * g(fz);
    const auto enc = [](double c) {
        c = std::clamp(c, 0.0, 1.0);
        return c <= 0.0031308 ? 12.92 * c : 1.055 * std::pow(c, 1 / 2.4) - 0.055;
    };
    return {3, {enc(3.2406 * x - 1.5372 * y - 0.4986 * z), enc(-0.9689 * x + 1.8758 * y + 0.0415 * z), enc(0.0557 * x - 0.2040 * y + 1.0570 * z)}};
}

std::array<double, 3> rgbOf(const DevColor& c)
{
    if (c.n == 1) return {c.v[0], c.v[0], c.v[0]};
    if (c.n == 3) return {c.v[0], c.v[1], c.v[2]};
    const auto f = [&](size_t i) { return 1 - std::min(c.v[i] + c.v[3], 1.0); };
    return {f(0), f(1), f(2)};
}
} // namespace

DevColor toDevice(Interp& ip, const Space& space, const std::vector<double>& comps, int depth)
{
    if (depth > 8) raise("limitcheck");
    const auto raw = [&](size_t i) { return i < comps.size() && !std::isnan(comps[i]) ? comps[i] : 0; };
    const auto c = [&](size_t i) { return std::clamp(raw(i), 0.0, 1.0); };
    switch (space.k) {
    case Space::K::Gray: return {1, {c(0)}};
    case Space::K::Rgb: return {3, {c(0), c(1), c(2)}};
    case Space::K::Cmyk: return {4, {c(0), c(1), c(2), c(3)}};
    case Space::K::Lab: return labColor(raw(0), raw(1), raw(2));
    case Space::K::Tint:
        if (space.names.size() == 1 && space.names[0] == "All") return {4, {c(0), c(0), c(0), c(0)}}; // l'encre de repérage
        return toDevice(ip, *space.base, evalTint(ip, space.tint, comps, space.base->comps()), depth + 1);
    case Space::K::Indexed: {
        const size_t i = std::min(static_cast<size_t>(std::clamp(std::round(raw(0)), 0.0, 4095.0)), space.hival), n = space.base->comps();
        std::vector<double> v(n);
        for (size_t k = 0; k < n; ++k) v[k] = i * n + k < space.lookup.size() ? static_cast<uint8_t>(space.lookup[i * n + k]) / 255.0 : 0;
        return toDevice(ip, *space.base, v, depth + 1);
    }
    case Space::K::Pattern: break;
    }
    return {1, {0.5}}; // un motif qui ne se peint pas : un gris moyen
}

int packColors(const std::vector<DevColor>& colors, std::string& out)
{
    const auto all = [&](int n) { return std::ranges::all_of(colors, [n](const DevColor& c) { return c.n == n; }); };
    const int n = all(4) ? 4 : all(1) ? 1 : 3;
    for (const DevColor& c : colors) {
        if (n != 3)
            for (size_t i = 0; i < static_cast<size_t>(n); ++i) out.push_back(static_cast<char>(to8(c.v[i])));
        else
            for (const double v : rgbOf(c)) out.push_back(static_cast<char>(to8(v)));
    }
    return n;
}

namespace {
// L'espace du PDF où un ton direct est écrit, sa conversion échantillonnée à la première peinture ; rien quand il se peint
// dans son espace de rechange (trop d'encres ou d'espaces, ou une conversion qui échoue quelque part)
std::optional<size_t> writtenSpace(Interp& ip, const SpacePtr& space)
{
    if (space->written->done) return space->written->object;
    const size_t inputs = space->names.size();
    std::optional<size_t> object;
    if (inputs > kMaxColorants) ip.warn(arg(translate("core", "Un ton direct de plus de %1 encres est peint dans son espace de rechange."), std::to_string(kMaxColorants)));
    else if (inputs > 0) {
        const auto grid = [&](size_t size) {
            size_t n = 1;
            for (size_t i = 0; i < inputs && n <= kTintSamples; ++i) n *= size;
            return n;
        };
        size_t size = 2;
        while (size < 256 && grid(size + 1) <= kTintSamples) ++size;
        const size_t total = grid(size), depth = ip.o.size();
        ip.alloc(total * (4 + sizeof(DevColor)) + depth * sizeof(Obj));
        ip.charge(depth / 8);
        const auto saved = ip.o; // la conversion tourne là où le programme ne peint pas : la pile est rendue telle quelle
        std::vector<DevColor> colors;
        try {
            for (size_t i = 0; i < total; ++i) {
                std::vector<double> comps(inputs);
                size_t rest = i;
                for (double& c : comps) c = static_cast<double>(rest % size) / static_cast<double>(size - 1), rest /= size;
                colors.push_back(toDevice(ip, *space, comps));
                if (ip.o.size() != depth) raise("rangecheck");
            }
        } catch (const Error& err) {
            if (err.kind != Error::Kind::Ps) throw;
            colors.clear();
        }
        ip.o = saved;
        if (!colors.empty()) {
            SpotSpace s;
            s.names = space->names;
            s.comps = packColors(colors, s.samples);
            s.size = size;
            object = ip.out->spotSpace(std::move(s));
            if (!object) ip.warn(arg(translate("core", "Plus de %1 tons directs : les autres sont peints dans leur espace de rechange."), std::to_string(kMaxSpotSpaces)));
        }
    }
    if (!space->written->done) *space->written = {true, object};
    return space->written->object;
}

DevColor currentColor(Interp& ip)
{
    const SpacePtr s = ip.gs.space;
    const auto comps = ip.gs.color;
    return toDevice(ip, *s, comps);
}
} // namespace

Paint currentPaint(Interp& ip)
{
    Paint p;
    p.overprint = ip.gs.overprint;
    const SpacePtr s = ip.gs.space;
    if (s->k == Space::K::Tint) {
        if (const auto n = writtenSpace(ip, s)) {
            p.ink.spot = n;
            for (size_t i = 0; i < s->names.size(); ++i) p.ink.tints.push_back(i < ip.gs.color.size() ? std::clamp(ip.gs.color[i], 0.0, 1.0) : 1.0);
            return p;
        }
    }
    p.ink.color = currentColor(ip);
    return p;
}

// ---------- Tracés courants ----------

namespace {
void addSeg(Interp& ip, const Seg& s)
{
    if (ip.gs.path.size() >= kMaxPath) fatal(translate("core", "Un tracé du programme PostScript a trop de points."));
    ip.gs.path.push_back(s);
}

void moveTo(Interp& ip, Pt p)
{
    if (!ip.gs.path.empty() && ip.gs.path.back().k == Seg::K::Move) ip.gs.path.pop_back(); // de deux moveto, le dernier compte
    addSeg(ip, Seg::move(p));
    ip.gs.cur = ip.gs.start = p;
}

void reopen(Interp& ip)
{
    if (!ip.gs.cur) raise("nocurrentpoint");
    if (!ip.gs.path.empty() && ip.gs.path.back().k == Seg::K::Close && ip.gs.start) addSeg(ip, Seg::move(*ip.gs.start));
}

void lineTo(Interp& ip, Pt p)
{
    reopen(ip);
    addSeg(ip, Seg::line(p));
    ip.gs.cur = p;
}

void curveTo(Interp& ip, Pt a, Pt b, Pt c)
{
    reopen(ip);
    addSeg(ip, Seg::curve(a, b, c));
    ip.gs.cur = c;
}

Pt userPoint(Interp& ip)
{
    const double y = ip.popNum(), x = ip.popNum();
    return ip.gs.ctm.apply(x, y);
}

Pt relPoint(Interp& ip)
{
    const double y = ip.popNum(), x = ip.popNum();
    if (!ip.gs.cur) raise("nocurrentpoint");
    const Pt d = ip.gs.ctm.delta(x, y);
    return {ip.gs.cur->x + d.x, ip.gs.cur->y + d.y};
}

M inverse(Interp& ip)
{
    const auto m = ip.gs.ctm.inv();
    if (!m) raise("undefinedresult");
    return *m;
}

void curveto(Interp& ip)
{
    const Pt c = userPoint(ip), b = userPoint(ip), a = userPoint(ip);
    curveTo(ip, a, b, c);
}

void rcurveto(Interp& ip)
{
    std::array<double, 6> v;
    for (size_t i = 6; i-- > 0;) v[i] = ip.popNum();
    if (!ip.gs.cur) raise("nocurrentpoint");
    const auto at = [&](size_t i) {
        const Pt d = ip.gs.ctm.delta(v[i], v[i + 1]);
        return Pt{ip.gs.cur->x + d.x, ip.gs.cur->y + d.y};
    };
    curveTo(ip, at(0), at(2), at(4));
}

void closepath(Interp& ip)
{
    if (!ip.gs.cur) return;
    addSeg(ip, Seg::close());
    ip.gs.cur = ip.gs.start;
}

template <bool Negative> void arc(Interp& ip)
{
    const double a1 = ip.popNum(), a0 = ip.popNum(), r = ip.popNum(), cy = ip.popNum(), cx = ip.popNum();
    const auto [sweep, shortened] = arcSweep(a0, a1, Negative);
    if (shortened) ip.warn(translate("core", "Un arc fait trop de tours."));
    const double from = std::fmod(a0, 360);
    const size_t room = kMaxPath - std::min(kMaxPath, ip.gs.path.size());
    Pt start;
    std::vector<std::array<double, 6>> curves;
    const bool whole = arcCurves(cx, cy, r, from, from + sweep, room > 0 ? room - 1 : 0, start, curves);
    ip.charge(curves.size());
    ip.alloc((curves.size() + 2) * (kSegBytes + sizeof(curves[0])));
    const M m = ip.gs.ctm;
    if (ip.gs.cur) lineTo(ip, m.apply(start));
    else moveTo(ip, m.apply(start));
    if (!whole) fatal(translate("core", "Un tracé du programme PostScript a trop de points."));
    for (const auto& c : curves) curveTo(ip, m.apply(c[0], c[1]), m.apply(c[2], c[3]), m.apply(c[4], c[5]));
}

// Une droite vers (x1, y1), puis l'arc de rayon r tangent aux deux droites
template <bool Push> void arct(Interp& ip)
{
    const double r = ip.popNum(), y2 = ip.popNum(), x2 = ip.popNum(), y1 = ip.popNum(), x1 = ip.popNum();
    const M inv = inverse(ip), m = ip.gs.ctm;
    if (!ip.gs.cur) raise("nocurrentpoint");
    const Pt p0 = inv.apply(*ip.gs.cur);
    const double ux = p0.x - x1, uy = p0.y - y1, vx = x2 - x1, vy = y2 - y1, lu = std::hypot(ux, uy), lv = std::hypot(vx, vy);
    std::array<double, 4> t{x1, y1, x1, y1};
    double theta = 0, d = 0;
    if (lu != 0 && lv != 0 && r != 0) {
        theta = std::acos(std::clamp((ux * vx + uy * vy) / (lu * lv), -1.0, 1.0));
        d = r / std::tan(theta / 2);
    }
    if (d == 0 || !std::isfinite(d) || theta >= kPi - 1e-9) lineTo(ip, m.apply(x1, y1));
    else {
        t = {x1 + ux / lu * d, y1 + uy / lu * d, x1 + vx / lv * d, y1 + vy / lv * d};
        lineTo(ip, m.apply(t[0], t[1]));
        const double k = 4.0 / 3 * std::tan((kPi - theta) / 4) * r / d;
        curveTo(ip, m.apply(t[0] + (x1 - t[0]) * k, t[1] + (y1 - t[1]) * k), m.apply(t[2] + (x1 - t[2]) * k, t[3] + (y1 - t[3]) * k), m.apply(t[2], t[3]));
    }
    if (Push)
        for (const double v : t) ip.pushNum(v);
}

void currentpoint(Interp& ip)
{
    if (!ip.gs.cur) raise("nocurrentpoint");
    const Pt p = inverse(ip).apply(*ip.gs.cur);
    ip.pushNum(p.x);
    ip.pushNum(p.y);
}

void flattenpath(Interp& ip)
{
    ip.chargePath(ip.gs.path.size() * 16);
    SegPath p = flattened(ip.gs.path, ip.gs.flat);
    if (p.size() > kMaxPath) raise("limitcheck");
    ip.gs.path = std::move(p);
}

void reversepath(Interp& ip)
{
    ip.chargePath(ip.gs.path.size());
    SegPath out;
    out.reserve(ip.gs.path.size());
    const SegPath& in = ip.gs.path;
    for (size_t i = 0; i < in.size();) {
        size_t end = i + 1;
        while (end < in.size() && in[end].k != Seg::K::Move) ++end;
        const bool closed = in[end - 1].k == Seg::K::Close;
        size_t last = end;
        while (last > i && in[last - 1].k == Seg::K::Close) --last;
        if (last > i) out.push_back(Seg::move(in[last - 1].end()));
        for (size_t k = last; k-- > i + 1;) {
            const Pt to = in[k - 1].end();
            if (in[k].k == Seg::K::Curve) out.push_back(Seg::curve({in[k].p[2], in[k].p[3]}, {in[k].p[0], in[k].p[1]}, to));
            else if (in[k].k == Seg::K::Line) out.push_back(Seg::line(to));
        }
        if (closed && last > i) out.push_back(Seg::close());
        i = end;
    }
    ip.gs.path = std::move(out);
}

void strokepath(Interp& ip)
{
    ip.chargePath(ip.gs.path.size() * 4);
    const GState& g = ip.gs;
    const auto inv = g.ctm.inv();
    const double det = std::abs(g.ctm.v[0] * g.ctm.v[3] - g.ctm.v[1] * g.ctm.v[2]), scale = std::max(std::sqrt(det), 1e-9);
    SegPath user;
    bool ok = inv.has_value();
    if (ok) {
        // L'espace de l'utilisateur, agrandi pour que ses unités vaillent celles de la page : la finesse des arrondis en dépend
        const M up = inv->then({{scale, 0, 0, scale, 0, 0}});
        for (const Seg& s : g.path) {
            user.push_back(s.map(up));
            ok = ok && std::ranges::all_of(user.back().p, [](double v) { return std::isfinite(v); });
        }
    }
    if (!ok) return newPath(ip);
    std::vector<double> dash = g.dash;
    for (double& d : dash) d *= scale;
    const M down = M{{1 / scale, 0, 0, 1 / scale, 0, 0}}.then(g.ctm);
    SegPath out = strokedOutline(user, std::max(g.lineWidth, 1e-3) * scale, g.cap, g.join, std::max(g.miter, 1.0), dash, g.dashPhase * scale, 0.05);
    ip.chargePath(out.size());
    for (Seg& s : out) s = s.map(down);
    ip.gs.path = std::move(out);
    if (!ip.gs.path.empty()) ip.gs.start = ip.gs.cur = ip.gs.path[ip.gs.path.size() - 2].end();
}

void pathbbox(Interp& ip)
{
    ip.charge(ip.gs.path.size() / 4 + 1);
    const auto b = pathBox(ip.gs.path);
    if (!b) raise("nocurrentpoint");
    const M inv = inverse(ip);
    SegPath corners;
    for (const size_t i : {0, 2})
        for (const size_t j : {1, 3}) corners.push_back(Seg::line(inv.apply((*b)[i], (*b)[j])));
    const auto box = pathBox(corners);
    for (const double v : *box) ip.pushNum(v);
}

void pathforall(Interp& ip)
{
    ip.chargePath(ip.gs.path.size());
    std::array<Obj, 4> procs;
    for (size_t i = 4; i-- > 0;) procs[i] = ip.pop();
    const M inv = inverse(ip);
    const SegPath path = ip.gs.path;
    for (const Seg& s : path) {
        const size_t n = s.k == Seg::K::Close ? 0 : s.k == Seg::K::Curve ? 6 : 2;
        for (size_t i = 0; i < n; i += 2) {
            const Pt p = inv.apply(s.p[i], s.p[i + 1]);
            ip.pushNum(p.x);
            ip.pushNum(p.y);
        }
        ip.call(procs[static_cast<size_t>(s.k)]);
    }
}

// Les rectangles de rectfill, rectstroke et rectclip : quatre nombres, ou un tableau
SegPath rects(Interp& ip)
{
    const Obj o = ip.pop();
    std::vector<double> v;
    if (o.isArr()) {
        ip.chargePath(o.len);
        v = numbers(o);
    } else {
        if (!o.isNum()) raise("typecheck");
        v = {0, 0, 0, o.num()};
        for (size_t i = 3; i-- > 0;) v[i] = ip.popNum();
    }
    SegPath path;
    for (size_t i = 0; i + 4 <= v.size(); i += 4) {
        const SegPath r = rectPath(ip.gs.ctm, v[i], v[i + 1], v[i + 2], v[i + 3]);
        path.insert(path.end(), r.begin(), r.end());
    }
    return path;
}

void rectstroke(Interp& ip)
{
    // Une matrice en plus change la plume
    const Obj m = ip.top();
    const bool pen = m.isArr() && m.len == 6 && ip.o.size() >= 2 && (ip.top(1).isNum() || ip.top(1).isArr());
    if (pen) ip.pop();
    const SegPath path = rects(ip);
    const M saved = ip.gs.ctm;
    if (pen) ip.gs.ctm = matrixOf(m).then(saved);
    strokePath(ip, path);
    ip.gs.ctm = saved;
}

template <bool Eo> void clip(Interp& ip)
{
    ip.chargePath(ip.gs.path.size());
    clipTo(ip, ip.gs.path, Eo);
}

void clippath(Interp& ip)
{
    constexpr double kPage = 1e5; // sans masque : un grand carré
    ip.chargePath(ip.gs.clip ? ip.gs.clip->path.size() : 5);
    ip.gs.path = ip.gs.clip ? ip.gs.clip->path : rectPath(M(), -kPage, -kPage, 2 * kPage, 2 * kPage);
    ip.gs.cur.reset();
    ip.gs.start.reset();
    for (const Seg& s : ip.gs.path) {
        if (s.k == Seg::K::Move) ip.gs.start = s.end();
        if (s.k != Seg::K::Close) ip.gs.cur = s.end();
    }
}

// ---------- État graphique ----------

void save(Interp& ip)
{
    ip.gsave();
    ip.saves.push_back(ip.gstack.size());
    ip.journalMarks.push_back(ip.journal.size());
    ip.push(Obj::of(Obj::T::Save, static_cast<int64_t>(ip.saves.size())));
}

void restore(Interp& ip)
{
    const Obj v = ip.pop();
    if (v.t != Obj::T::Save) raise("typecheck");
    const size_t n = v.id();
    if (n == 0 || n > ip.saves.size()) raise("invalidrestore");
    const size_t depth = ip.saves[n - 1], mark = ip.journalMarks[n - 1];
    ip.saves.resize(n - 1);
    ip.journalMarks.resize(n - 1);
    while (ip.journal.size() > mark) {
        const auto& c = ip.journal.back();
        if (c.old) c.dict->put(c.k, c.old->key, c.old->value);
        else c.dict->remove(c.k);
        ip.journal.pop_back();
    }
    while (ip.gstack.size() >= std::max<size_t>(depth, 1)) {
        ip.gs = std::move(ip.gstack.back());
        ip.gstack.pop_back();
    }
}

size_t popGState(Interp& ip)
{
    const Obj v = ip.pop();
    if (v.t != Obj::T::GState || v.id() >= ip.gstates.size()) raise("typecheck");
    ip.chargeGState();
    return v.id();
}

void setdash(Interp& ip)
{
    const double phase = ip.popNum();
    const Obj a = ip.popArr();
    std::vector<double> v;
    for (size_t i = 0; i < std::min<size_t>(a.len, 64); ++i) {
        if (!a.at(i).isNum()) raise("typecheck");
        v.push_back(a.at(i).num());
    }
    ip.gs.dash = std::move(v);
    ip.gs.dashPhase = phase;
}

void currentdash(Interp& ip)
{
    std::vector<Obj> v;
    for (const double d : ip.gs.dash) v.push_back(Obj::real(d));
    ip.push(ip.arr(std::move(v)));
    ip.pushNum(ip.gs.dashPhase);
}

// ---------- Matrices ----------

void pushFilled(Interp& ip, Obj a, const M& m)
{
    if (!a.isArr()) raise("typecheck");
    if (a.len != 6) raise("rangecheck");
    for (size_t i = 0; i < 6; ++i) a.set(i, Obj::real(m.v[i]));
    a.x = false;
    ip.push(a);
}

void setCtm(Interp& ip, const M& m)
{
    if (!m.finite()) raise("undefinedresult");
    ip.gs.ctm = m;
}

// Change la matrice courante, ou remplit celle donnée en opérande
template <int N, class F> void modify(Interp& ip, F make)
{
    const Obj a = ip.top().isArr() ? ip.pop() : Obj();
    const double y = N == 2 ? ip.popNum() : 0, x = ip.popNum();
    const M m = make(x, y);
    if (a.isArr()) pushFilled(ip, a, m);
    else setCtm(ip, m.then(ip.gs.ctm));
}

template <bool Inverse, bool Delta> void transform(Interp& ip)
{
    M m = ip.top().isArr() ? ip.popMatrix() : ip.gs.ctm;
    const double y = ip.popNum(), x = ip.popNum();
    if (Inverse) {
        const auto inv = m.inv();
        if (!inv) raise("undefinedresult");
        m = *inv;
    }
    const Pt p = Delta ? m.delta(x, y) : m.apply(x, y);
    ip.pushNum(p.x);
    ip.pushNum(p.y);
}

void concatmatrix(Interp& ip)
{
    const Obj dst = ip.popArr();
    const M b = ip.popMatrix(), a = ip.popMatrix();
    pushFilled(ip, dst, a.then(b));
}

void invertmatrix(Interp& ip)
{
    const Obj dst = ip.popArr();
    const auto inv = ip.popMatrix().inv();
    if (!inv) raise("undefinedresult");
    pushFilled(ip, dst, *inv);
}

// ---------- Couleurs ----------

void setSpace(Interp& ip, SpacePtr s, std::vector<double> color)
{
    if (ip.gs.colorLocked) return;
    ip.gs.space = std::move(s);
    ip.gs.color = std::move(color);
    ip.gs.pattern = nullptr;
}

template <int N> void setDevice(Interp& ip)
{
    std::vector<double> v(N);
    for (size_t i = N; i-- > 0;) v[i] = ip.popNum();
    setSpace(ip, N == 1 ? Space::gray() : N == 3 ? Space::rgb() : Space::cmyk(), std::move(v));
}

void sethsbcolor(Interp& ip)
{
    const double v = std::clamp(ip.popNum(), 0.0, 1.0), s = std::clamp(ip.popNum(), 0.0, 1.0), h = wrapped(ip.popNum(), 1) * 6;
    const double i = std::floor(h), f = h - i, p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    std::vector<double> c;
    if (!(i >= 1)) c = {v, t, p};
    else if (i < 2) c = {q, v, p};
    else if (i < 3) c = {p, v, t};
    else if (i < 4) c = {p, q, v};
    else if (i < 5) c = {t, p, v};
    else c = {v, p, q};
    setSpace(ip, Space::rgb(), std::move(c));
}

void currentgray(Interp& ip)
{
    const DevColor c = currentColor(ip);
    const auto& v = c.v;
    ip.pushNum(c.n == 1 ? v[0] : c.n == 3 ? 0.3 * v[0] + 0.59 * v[1] + 0.11 * v[2] : 1 - std::min(0.3 * v[0] + 0.59 * v[1] + 0.11 * v[2] + v[3], 1.0));
}

void currenthsbcolor(Interp& ip)
{
    const auto [r, g, b] = rgbOf(currentColor(ip));
    const double max = std::max({r, g, b}), d = max - std::min({r, g, b});
    const double h = d == 0 ? 0 : max == r ? wrapped((g - b) / d, 6) / 6 : max == g ? ((b - r) / d + 2) / 6 : ((r - g) / d + 4) / 6;
    for (const double v : {h, max == 0 ? 0 : d / max, max}) ip.pushNum(v);
}

void currentcmykcolor(Interp& ip)
{
    const DevColor c = currentColor(ip);
    std::array<double, 4> v = c.v;
    if (c.n == 1) v = {0, 0, 0, 1 - c.v[0]};
    else if (c.n == 3) {
        const double k = 1 - std::max({c.v[0], c.v[1], c.v[2]});
        v = {1 - c.v[0] - k, 1 - c.v[1] - k, 1 - c.v[2] - k, k};
    }
    for (const double x : v) ip.pushNum(x);
}

void setcolorspace(Interp& ip)
{
    const Obj o = ip.pop();
    const SpacePtr s = parseSpace(ip, o);
    const SpacePtr base = s->k == Space::K::Pattern && o.isArr() && o.len > 1 ? parseSpace(ip, o.at(1), 1) : nullptr;
    setSpace(ip, s, s->initial());
    if (!ip.gs.colorLocked) ip.gs.patternBase = base;
}

void currentcolorspace(Interp& ip)
{
    static constexpr const char* kNames[] = {"DeviceGray", "DeviceRGB", "DeviceCMYK", "Separation", "Indexed", "Lab", "Pattern"};
    ip.push(ip.arr({ip.lit(kNames[static_cast<size_t>(ip.gs.space->k)])}));
}

bool uncolored(Interp& ip, const Dict* d) { return numberOf(ip, d, "PaintType") == 2.0; }

void setcolor(Interp& ip)
{
    if (ip.gs.space->k == Space::K::Pattern) {
        const Obj d = ip.pop();
        if (!d.isDict() || ip.gs.colorLocked) return;
        // Un motif sans couleur vient après la sienne : c1 … cn motif setcolor
        std::vector<double> under;
        while (uncolored(ip, d.d) && !ip.o.empty() && ip.top().isNum() && under.size() < 4) under.insert(under.begin(), ip.popNum());
        ip.gs.color = std::move(under);
        ip.gs.pattern = d.d;
        return;
    }
    std::vector<double> v(ip.gs.space->comps());
    for (size_t i = v.size(); i-- > 0;) v[i] = ip.popNum();
    if (!ip.gs.colorLocked) ip.gs.color = std::move(v);
}

void setpattern(Interp& ip)
{
    Dict* d = ip.popDict();
    if (ip.gs.colorLocked) return;
    const auto under = ip.gs.color; // la couleur d'un motif qui n'en a pas
    const bool keep = uncolored(ip, d);
    setSpace(ip, Space::simple(Space::K::Pattern), keep ? under : std::vector<double>{0});
    ip.gs.pattern = d;
}

void makepattern(Interp& ip)
{
    const M m = ip.popMatrix();
    const Dict* d = ip.popDict();
    ip.charge(d->size());
    ip.alloc(d->entries.size() * sizeof(Dict::Entry));
    Dict* copy = ip.dict(d->size() + 2);
    for (const auto& en : d->entries)
        if (en.live) copy->put(en.k, en.key, en.value);
    ip.put(copy, kPatternMatrix, ip.matrix(m.then(ip.gs.ctm)));
    ip.push(Obj::dict(copy));
}
} // namespace

void newPath(Interp& ip)
{
    ip.gs.path.clear();
    ip.gs.cur.reset();
    ip.gs.start.reset();
}

SegPath rectPath(const M& m, double x, double y, double w, double h)
{
    return {Seg::move(m.apply(x, y)), Seg::line(m.apply(x + w, y)), Seg::line(m.apply(x + w, y + h)), Seg::line(m.apply(x, y + h)), Seg::close()};
}

void clipTo(Interp& ip, SegPath path, bool eo)
{
    auto c = std::make_shared<Clip>();
    c->depth = ip.gs.clip ? ip.gs.clip->depth + 1 : 1;
    if (c->depth > kMaxClipDepth) raise("limitcheck");
    c->path = std::move(path);
    c->eo = eo;
    c->parent = ip.gs.clip;
    ip.gs.clip = std::move(c);
}

void fillPath(Interp& ip, const SegPath& path, bool eo)
{
    ip.charge(path.size() / 4 + 1 + (ip.gs.clip ? ip.gs.clip->depth / 8 : 0));
    if (ip.gs.nullDev) return;
    if (ip.gs.space->k == Space::K::Pattern && fillPattern(ip, path, eo)) return;
    ip.out->fill(ip.gs.clip, path, eo, currentPaint(ip));
}

void strokePath(Interp& ip, const SegPath& path)
{
    ip.chargePath(path.size() + (ip.gs.clip ? ip.gs.clip->depth / 2 : 0));
    if (ip.gs.nullDev) return;
    ip.out->stroke(ip.gs, path, currentPaint(ip));
}

void fillCurrent(Interp& ip, bool eo)
{
    const SegPath path = std::move(ip.gs.path);
    newPath(ip);
    fillPath(ip, path, eo);
}

void strokeCurrent(Interp& ip)
{
    const SegPath path = std::move(ip.gs.path);
    newPath(ip);
    strokePath(ip, path);
}

void gfxOps(std::vector<Op>& t)
{
    const auto identity = +[](Interp& ip) { pushFilled(ip, ip.pop(), M()); };
    const std::initializer_list<Op> ops = {
        // état graphique
        {"gsave", [](Interp& ip) { ip.gsave(); }}, {"grestore", [](Interp& ip) { ip.grestore(); }},
        {"grestoreall", [](Interp& ip) { while (ip.gstack.size() > (ip.saves.empty() ? 0 : ip.saves.back())) ip.grestore(); }},
        {"initgraphics", [](Interp& ip) { Dict* font = ip.gs.font; ip.gs = GState(); ip.gs.font = font; }},
        {"save", save}, {"restore", restore},
        {"gstate", [](Interp& ip) { ip.chargeGState(); if (ip.gstates.size() > 100000) raise("limitcheck"); ip.gstates.push_back(ip.gs);
                                    ip.push(Obj::of(Obj::T::GState, static_cast<int64_t>(ip.gstates.size()) - 1)); }},
        {"currentgstate", [](Interp& ip) { const Obj v = ip.top(); ip.gstates[popGState(ip)] = ip.gs; ip.push(v); }},
        {"setgstate", [](Interp& ip) { ip.gs = ip.gstates[popGState(ip)]; }},
        {"setlinewidth", [](Interp& ip) { ip.gs.lineWidth = std::abs(ip.popNum()); }}, {"currentlinewidth", [](Interp& ip) { ip.pushNum(ip.gs.lineWidth); }},
        {"setlinecap", [](Interp& ip) { ip.gs.cap = std::clamp<int64_t>(ip.popInt(), 0, 2); }}, {"currentlinecap", [](Interp& ip) { ip.pushInt(ip.gs.cap); }},
        {"setlinejoin", [](Interp& ip) { ip.gs.join = std::clamp<int64_t>(ip.popInt(), 0, 2); }}, {"currentlinejoin", [](Interp& ip) { ip.pushInt(ip.gs.join); }},
        {"setmiterlimit", [](Interp& ip) { ip.gs.miter = std::max(ip.popNum(), 1.0); }}, {"currentmiterlimit", [](Interp& ip) { ip.pushNum(ip.gs.miter); }},
        {"setdash", setdash}, {"currentdash", currentdash},
        {"setflat", [](Interp& ip) { ip.gs.flat = std::clamp(ip.popNum(), 0.2, 100.0); }}, {"currentflat", [](Interp& ip) { ip.pushNum(ip.gs.flat); }},
        {"setstrokeadjust", [](Interp& ip) { ip.gs.strokeAdjust = ip.popBool(); }}, {"currentstrokeadjust", [](Interp& ip) { ip.pushBool(ip.gs.strokeAdjust); }},
        {"setoverprint", [](Interp& ip) { ip.gs.overprint = ip.popBool(); }}, {"currentoverprint", [](Interp& ip) { ip.pushBool(ip.gs.overprint); }},
        // matrices
        {"matrix", [](Interp& ip) { ip.push(ip.matrix(M())); }}, {"initmatrix", [](Interp& ip) { ip.gs.ctm = M(); }}, {"identmatrix", identity},
        {"defaultmatrix", identity}, {"currentmatrix", [](Interp& ip) { pushFilled(ip, ip.pop(), ip.gs.ctm); }}, {"setmatrix", [](Interp& ip) { setCtm(ip, ip.popMatrix()); }},
        {"translate", [](Interp& ip) { modify<2>(ip, [](double x, double y) { return M{{1, 0, 0, 1, x, y}}; }); }},
        {"scale", [](Interp& ip) { modify<2>(ip, [](double x, double y) { return M{{x, 0, 0, y, 0, 0}}; }); }},
        {"rotate", [](Interp& ip) { modify<1>(ip, [](double a, double) { const double s = std::sin(a * kPi / 180), c = std::cos(a * kPi / 180); return M{{c, s, -s, c, 0, 0}}; }); }},
        {"concat", [](Interp& ip) { setCtm(ip, ip.popMatrix().then(ip.gs.ctm)); }}, {"concatmatrix", concatmatrix}, {"invertmatrix", invertmatrix},
        {"transform", transform<false, false>}, {"itransform", transform<true, false>}, {"dtransform", transform<false, true>}, {"idtransform", transform<true, true>},
        // tracés
        {"newpath", newPath}, {"moveto", [](Interp& ip) { moveTo(ip, userPoint(ip)); }}, {"rmoveto", [](Interp& ip) { moveTo(ip, relPoint(ip)); }},
        {"lineto", [](Interp& ip) { lineTo(ip, userPoint(ip)); }}, {"rlineto", [](Interp& ip) { lineTo(ip, relPoint(ip)); }}, {"curveto", curveto},
        {"rcurveto", rcurveto}, {"closepath", closepath}, {"arc", arc<false>}, {"arcn", arc<true>}, {"arct", arct<false>}, {"arcto", arct<true>},
        {"currentpoint", currentpoint}, {"flattenpath", flattenpath}, {"reversepath", reversepath}, {"strokepath", strokepath}, {"pathbbox", pathbbox},
        {"pathforall", pathforall}, {"clippath", clippath}, {"initclip", [](Interp& ip) { ip.gs.clip = nullptr; }},
        {"clipsave", [](Interp& ip) { if (ip.gs.clipSaves.size() >= 1000) raise("limitcheck"); ip.gs.clipSaves.push_back(ip.gs.clip); }},
        {"cliprestore", [](Interp& ip) { if (ip.gs.clipSaves.empty()) return; ip.gs.clip = ip.gs.clipSaves.back(); ip.gs.clipSaves.pop_back(); }},
        {"clip", clip<false>}, {"eoclip", clip<true>}, {"rectclip", [](Interp& ip) { clipTo(ip, rects(ip), false); newPath(ip); }},
        // peinture
        {"fill", [](Interp& ip) { fillCurrent(ip, false); }}, {"eofill", [](Interp& ip) { fillCurrent(ip, true); }}, {"stroke", strokeCurrent},
        {"rectfill", [](Interp& ip) { fillPath(ip, rects(ip), false); }}, {"rectstroke", rectstroke},
        // couleurs
        {"setgray", setDevice<1>}, {"currentgray", currentgray}, {"setrgbcolor", setDevice<3>},
        {"currentrgbcolor", [](Interp& ip) { for (const double v : rgbOf(currentColor(ip))) ip.pushNum(v); }},
        {"sethsbcolor", sethsbcolor}, {"currenthsbcolor", currenthsbcolor}, {"setcmykcolor", setDevice<4>}, {"currentcmykcolor", currentcmykcolor},
        {"setcolorspace", setcolorspace}, {"currentcolorspace", currentcolorspace}, {"setcolor", setcolor},
        {"currentcolor", [](Interp& ip) { for (const double v : std::vector<double>(ip.gs.color)) ip.pushNum(v); }},
        {"setpattern", setpattern}, {"makepattern", makepattern},
    };
    t.insert(t.end(), ops);
}

} // namespace img::ps

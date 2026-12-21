#include "stroke.h"
#include "filllayer.h"
#include "pathoutline.h"

#include "parallel.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

namespace img {

namespace {

using Poly = std::vector<PathPoint>;

PathPoint add(PathPoint a, PathPoint b) { return {a.x + b.x, a.y + b.y}; }
PathPoint sub(PathPoint a, PathPoint b) { return {a.x - b.x, a.y - b.y}; }
PathPoint mul(PathPoint a, double k) { return {a.x * k, a.y * k}; }
double len(PathPoint a) { return std::hypot(a.x, a.y); }

// Aire signée : positive pour un sens, négative pour l'autre ; tous les morceaux sont mis dans le même sens pour
// que la règle non nulle en fasse l'union
double area(const Poly& p)
{
    double a = 0;
    for (size_t i = 0; i < p.size(); ++i) {
        const PathPoint u = p[i], v = p[(i + 1) % p.size()];
        a += u.x * v.y - v.x * u.y;
    }
    return a / 2;
}

void push(std::vector<Poly>& out, Poly p)
{
    if (p.size() < 3) return;
    if (area(p) < 0) std::reverse(p.begin(), p.end());
    out.push_back(std::move(p));
}

// Arc de centre c, de l'angle a0 à a1 (radians, sens direct si a1 > a0), rayon h, ajouté à p
void arc(Poly& p, PathPoint c, double h, double a0, double a1)
{
    const int steps = std::clamp(static_cast<int>(std::ceil(std::abs(a1 - a0) * std::sqrt(std::max(h, 0.5)) * 2)), 2, 256);
    for (int i = 0; i <= steps; ++i) {
        const double a = a0 + (a1 - a0) * i / steps;
        p.push_back({c.x + h * std::cos(a), c.y + h * std::sin(a)});
    }
}

// Les morceaux d'un trait d'épaisseur 2h le long d'une ligne brisée (segments, angles, extrémités)
void strokePolyline(std::vector<Poly>& out, Poly pts, bool closed, double h, const ShapeStroke& s)
{
    // Points confondus retirés
    Poly q;
    for (const PathPoint& p : pts)
        if (q.empty() || len(sub(p, q.back())) > 1e-9) q.push_back(p);
    if (closed && q.size() > 1 && len(sub(q.front(), q.back())) <= 1e-9) q.pop_back();
    const size_t n = q.size();
    if (n == 0) return;
    if (n == 1) {
        // Un point : un disque ou un carré avec ces extrémités, rien sinon
        if (s.cap == LineCap::Round) {
            Poly c;
            arc(c, q[0], h, 0, 2 * std::numbers::pi);
            push(out, c);
        } else if (s.cap == LineCap::Square) {
            push(out, {{q[0].x - h, q[0].y - h}, {q[0].x + h, q[0].y - h}, {q[0].x + h, q[0].y + h}, {q[0].x - h, q[0].y + h}});
        }
        return;
    }
    const size_t segments = closed ? n : n - 1;
    std::vector<PathPoint> dir(segments), nrm(segments);
    for (size_t i = 0; i < segments; ++i) {
        const PathPoint d = sub(q[(i + 1) % n], q[i]);
        const double l = len(d);
        dir[i] = mul(d, 1 / l);
        nrm[i] = {-dir[i].y, dir[i].x};
    }
    for (size_t i = 0; i < segments; ++i) {
        PathPoint a = q[i], b = q[(i + 1) % n];
        // Extrémités carrées : le segment s'allonge d'une demi-épaisseur
        if (!closed && s.cap == LineCap::Square) {
            if (i == 0) a = sub(a, mul(dir[i], h));
            if (i + 1 == segments) b = add(b, mul(dir[i], h));
        }
        const PathPoint o = mul(nrm[i], h);
        push(out, {add(a, o), add(b, o), sub(b, o), sub(a, o)});
    }
    // Angles
    const size_t firstJoin = closed ? 0 : 1, lastJoin = closed ? n : n - 1;
    for (size_t v = firstJoin; v < lastJoin; ++v) {
        const size_t in = (v + segments - 1) % segments, outSeg = v % segments;
        const PathPoint d0 = dir[in], d1 = dir[outSeg];
        const double cross = d0.x * d1.y - d0.y * d1.x, dot = d0.x * d1.x + d0.y * d1.y;
        if (std::abs(cross) < 1e-12 && dot > 0) continue; // dans le prolongement
        const double side = cross > 0 ? -1 : 1;              // côté extérieur du virage
        const PathPoint c = q[v];
        const PathPoint p0 = add(c, mul(nrm[in], side * h)), p1 = add(c, mul(nrm[outSeg], side * h));
        switch (s.join) {
        case LineJoin::Round: {
            double a0 = std::atan2(p0.y - c.y, p0.x - c.x), a1 = std::atan2(p1.y - c.y, p1.x - c.x);
            // Le petit arc, par l'extérieur
            while (a1 - a0 > std::numbers::pi) a1 -= 2 * std::numbers::pi;
            while (a0 - a1 > std::numbers::pi) a1 += 2 * std::numbers::pi;
            Poly p{c};
            arc(p, c, h, a0, a1);
            push(out, p);
            break;
        }
        case LineJoin::Miter: {
            const PathPoint u = add(nrm[in], nrm[outSeg]);
            const double ul = len(u);
            const double cosHalf = ul / 2; // cosinus du demi-angle entre les normales
            if (cosHalf > 1e-9 && 1 / cosHalf <= s.miterLimit) {
                const PathPoint m = add(c, mul(u, side * h / (cosHalf * ul)));
                push(out, {c, p0, m, p1});
                break;
            }
            [[fallthrough]];
        }
        case LineJoin::Bevel: push(out, {c, p0, p1}); break;
        }
    }
    // Extrémités rondes
    if (!closed && s.cap == LineCap::Round) {
        const auto cap = [&](PathPoint c, PathPoint d) {
            const double a = std::atan2(d.y, d.x);
            Poly p;
            arc(p, c, h, a - std::numbers::pi / 2, a + std::numbers::pi / 2);
            push(out, p);
        };
        cap(q.front(), mul(dir.front(), -1));
        cap(q.back(), dir.back());
    }
}

// Une ligne brisée coupée en tirets (longueurs en px, alternativement trait et espace)
std::vector<Poly> dashed(const Poly& pts, bool closed, const std::vector<double>& pattern, double offset)
{
    std::vector<Poly> out;
    Poly line = pts;
    if (closed && !pts.empty()) line.push_back(pts.front());
    double total = 0;
    for (double v : pattern) total += v;
    if (total <= 0 || line.size() < 2) return {pts};
    // Position de départ dans le motif
    double pos = std::fmod(offset, total);
    if (pos < 0) pos += total;
    size_t k = 0;
    while (pos >= pattern[k]) {
        pos -= pattern[k];
        k = (k + 1) % pattern.size();
    }
    double left = pattern[k] - pos;
    bool on = (k % 2) == 0;
    Poly cur;
    if (on) cur.push_back(line.front());
    for (size_t i = 0; i + 1 < line.size(); ++i) {
        PathPoint a = line[i];
        const PathPoint b = line[i + 1];
        double seg = len(sub(b, a));
        while (seg > left) {
            const PathPoint p = add(a, mul(sub(b, a), left / seg));
            if (on) {
                cur.push_back(p);
                out.push_back(std::move(cur));
                cur.clear();
            } else {
                cur = {p};
            }
            on = !on;
            seg -= left;
            a = p;
            k = (k + 1) % pattern.size();
            left = pattern[k];
        }
        left -= seg;
        if (on) cur.push_back(b);
    }
    if (on && cur.size() >= 2) out.push_back(std::move(cur));
    return out;
}

// Couverture de l'union des polygones (tous dans le même sens, règle non nulle), comme pathCoverage
std::vector<float> polygonsCoverage(const std::vector<Poly>& polys, Rect r)
{
    constexpr int kSubRows = 16;
    std::vector<float> out(static_cast<size_t>(std::max(r.w, 0)) * static_cast<size_t>(std::max(r.h, 0)), 0.0f);
    if (r.empty()) return out;
    struct Edge {
        double x0, y0, x1, y1;
        int dir;
    };
    std::vector<Edge> edges;
    for (const Poly& p : polys)
        for (size_t i = 0; i < p.size(); ++i) {
            const PathPoint a = p[i], b = p[(i + 1) % p.size()];
            if (a.y == b.y || !std::isfinite(a.x + a.y + b.x + b.y)) continue;
            if (std::max(a.y, b.y) <= r.y || std::min(a.y, b.y) >= r.bottom()) continue;
            edges.push_back(a.y < b.y ? Edge{a.x, a.y, b.x, b.y, 1} : Edge{b.x, b.y, a.x, a.y, -1});
        }
    if (edges.empty()) return out;
    std::sort(edges.begin(), edges.end(), [](const Edge& a, const Edge& b) { return a.y0 < b.y0; });
    parallelFor(static_cast<size_t>(r.h), [&](size_t row) {
        const int py = r.y + static_cast<int>(row);
        float* line = out.data() + row * static_cast<size_t>(r.w);
        std::vector<std::pair<double, int>> xs;
        const double inv = 1.0 / kSubRows;
        for (int sr = 0; sr < kSubRows; ++sr) {
            const double sy = py + (sr + 0.5) * inv;
            xs.clear();
            for (const Edge& e : edges) {
                if (e.y0 > sy) break;
                if (sy >= e.y1) continue;
                xs.emplace_back(e.x0 + (sy - e.y0) * (e.x1 - e.x0) / (e.y1 - e.y0), e.dir);
            }
            if (xs.empty()) continue;
            std::sort(xs.begin(), xs.end());
            int wind = 0;
            for (size_t i = 0; i + 1 < xs.size(); ++i) {
                wind += xs[i].second;
                if (wind == 0) continue;
                double a = std::clamp(xs[i].first - r.x, 0.0, static_cast<double>(r.w));
                double b = std::clamp(xs[i + 1].first - r.x, 0.0, static_cast<double>(r.w));
                if (b <= a) continue;
                const int ia = static_cast<int>(std::floor(a)), ib = static_cast<int>(std::floor(b));
                if (ia == ib) {
                    if (ia < r.w) line[ia] += static_cast<float>((b - a) * inv);
                    continue;
                }
                line[ia] += static_cast<float>((ia + 1 - a) * inv);
                for (int x = ia + 1; x < ib; ++x) line[x] += static_cast<float>(inv);
                if (ib < r.w) line[ib] += static_cast<float>((b - ib) * inv);
            }
        }
        for (int x = 0; x < r.w; ++x) line[x] = std::min(line[x], 1.0f);
    });
    return out;
}

} // namespace

std::vector<float> strokeDashes(int preset)
{
    switch (preset) {
    case 1: return {4, 2}; // tirets
    case 2: return {0, 2}; // points (avec des extrémités rondes)
    default: return {};
    }
}

float strokeReach(const ShapeStroke& s)
{
    const float w = std::max(s.width, 0.0f);
    const float side = s.align == StrokeAlign::Center ? w / 2 : w;
    // Une pointe d'onglet peut aller plus loin ; bornée par la limite
    return side * std::max(1.0f, s.join == LineJoin::Miter ? std::min(s.miterLimit, 8.0f) : 1.5f) + 2;
}

std::vector<float> strokeCoverage(const Path& path, const ShapeStroke& s, Rect r)
{
    std::vector<float> none(static_cast<size_t>(std::max(r.w, 0)) * static_cast<size_t>(std::max(r.h, 0)), 0.0f);
    if (r.empty() || !(s.width > 0) || path.empty()) return none;
    // Intérieur et Extérieur : un trait deux fois plus large, gardé d'un seul côté du tracé ; un tracé ouvert n'a pas
    // de côtés, son trait reste centré (PhotoCraft, CompiledShape)
    const bool sided = s.align != StrokeAlign::Center && std::all_of(path.subpaths.begin(), path.subpaths.end(), [](const Subpath& sp) { return sp.closed; });
    const double h = sided ? s.width : s.width / 2.0;
    std::vector<double> pattern;
    for (float d : s.dashes) pattern.push_back(std::max(0.0, static_cast<double>(d)) * s.width);
    const bool dashedLine = !pattern.empty() && std::any_of(pattern.begin(), pattern.end(), [](double v) { return v > 0; });
    if (pattern.size() % 2 == 1) pattern.insert(pattern.end(), pattern.begin(), pattern.end());
    std::vector<Poly> polys;
    const auto outline = pathOutline(path, true);
    for (const Subpath& sp : outline ? outline->subpaths : path.subpaths) {
        const Poly pts = flatten(sp, 0.05);
        if (pts.empty()) continue;
        if (!dashedLine) {
            strokePolyline(polys, pts, sp.closed, h, s);
            continue;
        }
        for (const Poly& d : dashed(pts, sp.closed, pattern, s.dashOffset * s.width)) strokePolyline(polys, d, false, h, s);
    }
    std::vector<float> cov = polygonsCoverage(polys, r);
    if (!sided) return cov;
    const std::vector<float> fill = pathCoverage(path, r);
    for (size_t i = 0; i < cov.size(); ++i) cov[i] *= s.align == StrokeAlign::Inside ? fill[i] : 1 - fill[i];
    return cov;
}

namespace {
void u32(std::vector<uint8_t>& o, uint32_t v)
{
    for (int k = 0; k < 4; ++k) o.push_back(static_cast<uint8_t>(v >> (8 * k)));
}
void f32(std::vector<uint8_t>& o, float v)
{
    uint32_t b;
    std::memcpy(&b, &v, 4);
    u32(o, b);
}
} // namespace

std::vector<uint8_t> encodeStroke(const ShapeStroke& s)
{
    std::vector<uint8_t> o;
    u32(o, 1); // version
    f32(o, s.width);
    for (float v : s.color) f32(o, v);
    f32(o, s.opacity);
    o.push_back(static_cast<uint8_t>(s.align));
    o.push_back(static_cast<uint8_t>(s.cap));
    o.push_back(static_cast<uint8_t>(s.join));
    f32(o, s.miterLimit);
    u32(o, static_cast<uint32_t>(s.dashes.size()));
    for (float d : s.dashes) f32(o, d);
    f32(o, s.dashOffset);
    if (s.paint) {
        const auto data = encodeFill(*s.paint);
        u32(o, static_cast<uint32_t>(data.size()));
        o.insert(o.end(), data.begin(), data.end());
    }
    return o;
}

std::optional<ShapeStroke> decodeStroke(const uint8_t* p, size_t size)
{
    const uint8_t* end = p + size;
    bool ok = true;
    const auto u8 = [&]() -> uint8_t {
        if (p >= end) {
            ok = false;
            return 0;
        }
        return *p++;
    };
    const auto u = [&]() -> uint32_t {
        if (end - p < 4) {
            ok = false;
            return 0;
        }
        uint32_t v = 0;
        for (int k = 0; k < 4; ++k) v |= static_cast<uint32_t>(p[k]) << (8 * k);
        p += 4;
        return v;
    };
    const auto f = [&]() {
        const uint32_t b = u();
        float v;
        std::memcpy(&v, &b, 4);
        if (!std::isfinite(v)) ok = false;
        return v;
    };
    if (u() != 1) return std::nullopt;
    ShapeStroke s;
    s.width = std::clamp(f(), 0.0f, 1000.0f);
    for (float& v : s.color) v = std::clamp(f(), 0.0f, 1.0f);
    s.opacity = std::clamp(f(), 0.0f, 1.0f);
    const uint8_t align = u8(), cap = u8(), join = u8();
    if (align > 2 || cap > 2 || join > 2) return std::nullopt;
    s.align = static_cast<StrokeAlign>(align);
    s.cap = static_cast<LineCap>(cap);
    s.join = static_cast<LineJoin>(join);
    s.miterLimit = std::clamp(f(), 1.0f, 1000.0f);
    const uint32_t n = u();
    if (n > 64) return std::nullopt;
    for (uint32_t i = 0; i < n && ok; ++i) s.dashes.push_back(std::clamp(f(), 0.0f, 1000.0f));
    s.dashOffset = f();
    if (ok && p != end) {
        const auto length = u();
        if (!ok || size_t(end - p) != length) return {};
        auto fill = decodeFill(p, length);
        if (!fill) return {};
        s.paint = std::make_shared<const FillContent>(std::move(*fill));
    }
    if (!ok) return std::nullopt;
    return s;
}

} // namespace img

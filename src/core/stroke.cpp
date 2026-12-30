#include "stroke.h"
#include "effects.h"
#include "filllayer.h"
#include "layer.h"
#include "pathoutline.h"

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

// Une ligne brisée. bends : les points d'une courbe découpée, qui n'ont pas d'angle à eux ; vide, tous en ont un
struct Line {
    Poly pts;
    std::vector<bool> bends;
    bool closed = false;
    bool bend(size_t i) const { return i < bends.size() && bends[i]; }
    void add(PathPoint p, bool bend)
    {
        pts.push_back(p);
        bends.push_back(bend);
    }
};

// Les morceaux d'un trait d'épaisseur 2h le long d'une ligne brisée (segments, angles, extrémités)
void strokePolyline(std::vector<Poly>& out, const Line& line, double h, const ShapeStroke& s)
{
    // Points confondus retirés
    Poly q;
    std::vector<bool> bends;
    for (size_t i = 0; i < line.pts.size(); ++i)
        if (q.empty() || len(sub(line.pts[i], q.back())) > 1e-9) {
            q.push_back(line.pts[i]);
            bends.push_back(line.bend(i));
        }
    const bool closed = line.closed;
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
        // Le long d'une courbe, le bord suit la courbe : jamais coupé en biseau, quelle que soit la limite de l'onglet (PhotoCraft)
        // Au point de rebroussement d'une courbe, l'onglet serait une longue pointe : il s'y arrondit
        const bool bend = bends[v];
        const bool turnsBack = len(add(nrm[in], nrm[outSeg])) < 1;
        switch (!bend ? s.join : turnsBack ? LineJoin::Round : s.join == LineJoin::Round ? s.join : LineJoin::Miter) {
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
            if (cosHalf > 1e-9 && (bend || 1 / cosHalf <= s.miterLimit)) {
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

// Des tirets trop petits pour se voir, que seul un fichier abîmé demande : le trait reste continu au lieu de se couper en
// milliards de morceaux (PhotoCraft s'arrête aussi à 100 000 pas de tirets par forme)
bool tooManyDashes(const Poly& pts, bool closed, const std::vector<double>& pattern)
{
    constexpr double kMaxDashes = 100000;
    double length = 0, period = 0;
    for (size_t i = 0; i + (closed ? 0 : 1) < pts.size(); ++i) length += len(sub(pts[(i + 1) % pts.size()], pts[i]));
    for (const double v : pattern) period += v;
    return !(length * static_cast<double>(pattern.size()) <= kMaxDashes * period);
}

// Une ligne brisée coupée en tirets (longueurs en px, alternativement trait et espace). Fermée, un tiret qui passe par son point
// de départ reste d'une pièce, avec son angle, au lieu d'y avoir deux extrémités (PhotoCraft, dash_polyline)
std::vector<Line> dashed(const Line& source, const std::vector<double>& pattern, double offset)
{
    constexpr double kTiny = 1e-12;
    std::vector<Line> out;
    Line line = source;
    line.bends.resize(line.pts.size());
    if (source.closed && !source.pts.empty()) line.add(source.pts.front(), source.bend(0));
    double total = 0;
    for (double v : pattern) total += v;
    if (total <= 0 || line.pts.size() < 2) return {{source.pts, source.bends, false}};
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
    const bool startsOn = on;
    Line cur;
    if (on) cur.add(line.pts.front(), line.bend(0));
    for (size_t i = 0; i + 1 < line.pts.size(); ++i) {
        PathPoint a = line.pts[i];
        const PathPoint b = line.pts[i + 1];
        double seg = len(sub(b, a));
        while (seg - left > kTiny) {
            const PathPoint p = add(a, mul(sub(b, a), left / seg));
            if (on) {
                cur.add(p, false);
                out.push_back(std::move(cur));
                cur = {};
            } else {
                cur = {{p}, {false}};
            }
            on = !on;
            seg -= left;
            a = p;
            k = (k + 1) % pattern.size();
            left = pattern[k];
        }
        left = std::max(0.0, left - seg);
        if (on) cur.add(b, line.bend(i + 1));
    }
    if (!on || cur.pts.size() < 2) return out;
    if (!source.closed || !startsOn) out.push_back(std::move(cur));
    else if (out.empty()) out.push_back(source); // un seul tiret, sur tout le tour
    else {
        for (size_t i = 1; i < out.front().pts.size(); ++i) cur.add(out.front().pts[i], out.front().bend(i));
        out.front() = std::move(cur);
    }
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

std::vector<Poly> strokePieces(const Poly& line, bool closed, const ShapeStroke& s, const std::vector<double>& pattern, double offset)
{
    std::vector<Poly> polys;
    const Line whole{line, {}, closed};
    if (pattern.empty()) strokePolyline(polys, whole, s.width / 2.0, s);
    else
        for (const Line& d : dashed(whole, pattern, offset)) strokePolyline(polys, d, s.width / 2.0, s);
    return polys;
}

// Les points d'un sous-tracé découpé en segments : ceux d'une courbe, et les points d'ancrage où elle ne tourne pas, n'ont pas
// d'angle
static Line strokeLine(const Subpath& sp, Poly pts)
{
    Line line{std::move(pts), {}, sp.closed};
    line.bends.assign(line.pts.size(), true);
    const size_t n = sp.knots.size();
    size_t next = 0;
    for (size_t i = 0; i < line.pts.size() && next <= n; ++i) {
        const Knot& k = sp.knots[next % n];
        if (!(line.pts[i] == k.anchor)) continue;
        const PathPoint in = sub(k.anchor, k.in), out = sub(k.out, k.anchor);
        const double turn = in.x * out.y - in.y * out.x, along = in.x * out.x + in.y * out.y;
        line.bends[i] = along > 0 && std::abs(turn) <= 1e-6 * along;
        ++next;
    }
    return line;
}

static std::vector<Poly> strokeOutline(const Path& path, const ShapeStroke& s, bool sided, bool eightBit)
{
    const double h = sided ? s.width : s.width / 2.0;
    std::vector<double> pattern;
    for (float d : s.dashes) pattern.push_back(std::max(0.0, static_cast<double>(d)) * s.width);
    const bool dashedLine = !pattern.empty() && std::any_of(pattern.begin(), pattern.end(), [](double v) { return v > 0; });
    if (pattern.size() % 2 == 1) {
        const auto repeat = pattern;
        pattern.insert(pattern.end(), repeat.begin(), repeat.end());
    }
    std::vector<Poly> polys;
    const auto outline = pathOutline(path, true);
    for (const Subpath& sp : outline ? outline->subpaths : path.subpaths) {
        const Line line = strokeLine(sp, eightBit ? flattenMask8(sp) : flatten(sp, 0.05));
        if (line.pts.empty()) continue;
        if (!dashedLine || tooManyDashes(line.pts, sp.closed, pattern)) {
            strokePolyline(polys, line, h, s);
            continue;
        }
        for (const Line& d : dashed(line, pattern, s.dashOffset * s.width)) strokePolyline(polys, d, h, s);
    }
    return polys;
}

// Aligner les bords (PhotoCraft, align_edges). Le tracé entier subit la même transformation,
// y compris les trous. L’épaisseur du contour reste fixe. Ni les points enregistrés ni les
// paramètres de la forme dynamique ne sont modifiés.
std::optional<VectorMask> alignedShapeMask(const Layer& layer)
{
    // Une forme qui a perdu tous ses points ne dessine rien, quelle que soit sa densité ; un masque vectoriel vide, lui,
    // montre tout (PhotoCraft #33463)
    if (layer.shape && layer.vmask && layer.vmask->enabled && !layer.vmask->inverted && layer.vmask->path.empty()) {
        VectorMask none = *layer.vmask;
        none.inverted = true;
        none.density = 1;
        none.feather = 0;
        return none;
    }
    if (!layer.shape || !layer.alignEdges || !layer.vmask || !layer.vmask->enabled || layer.vmask->inverted) return std::nullopt;
    const auto& mask = *layer.vmask;
    const auto& path = mask.path;
    if (path.empty()) return std::nullopt;
    const auto* stroke = layer.stroke && layer.stroke->width > 0 && layer.stroke->opacity > 0 ? &*layer.stroke : nullptr;
    // Pixelliser le calque dépose le fond dans les pixels avant d’appliquer le masque.
    if (!layer.fill && !stroke && layer.pixels.bounds().empty()) return std::nullopt;
    std::array<double, 4> box{1e300, 1e300, -1e300, -1e300};
    const auto include = [&](const Poly& points) {
        for (const auto& pt : points) {
            if (!std::isfinite(pt.x) || !std::isfinite(pt.y)) return false;
            box[0] = std::min(box[0], pt.x);
            box[1] = std::min(box[1], pt.y);
            box[2] = std::max(box[2], pt.x);
            box[3] = std::max(box[3], pt.y);
        }
        return true;
    };
    for (const auto& subpath : path.subpaths)
        if (!include(flatten(subpath, 0.05))) return std::nullopt;
    if (box[0] > box[2]) return std::nullopt;
    const auto geometry = box;
    if (stroke) {
        const bool closed = std::all_of(path.subpaths.begin(), path.subpaths.end(), [](const Subpath& sp) { return sp.closed; });
        if (!closed || stroke->align != StrokeAlign::Inside)
            for (const auto& poly : strokeOutline(path, *stroke, closed && stroke->align == StrokeAlign::Outside, false))
                if (!include(poly)) return std::nullopt;
    }
    const auto fit = [&](int axis) {
        const double size = box[axis + 2] - box[axis];
        const double span = geometry[axis + 2] - geometry[axis];
        const double rounded = std::floor(size + 0.5);
        // Une forme plus fine qu’un demi-pixel ne doit pas disparaître.
        const double target = rounded < 1 ? span : span + (rounded - size);
        const double scale = span > 1e-9 && target > 0 ? target / span : 1.0;
        const double delta = std::floor(box[axis] + 0.5) - box[axis] + geometry[axis] * (1 - scale);
        return std::pair{scale, delta};
    };
    const auto [sx, dx] = fit(0);
    const auto [sy, dy] = fit(1);
    if (!std::isfinite(sx) || !std::isfinite(sy) || !std::isfinite(dx) || !std::isfinite(dy)) return std::nullopt;
    if (sx == 1 && sy == 1 && dx == 0 && dy == 0) return std::nullopt;
    VectorMask result;
    result.path = path;
    result.density = mask.density;
    result.feather = mask.feather;
    result.linked = mask.linked;
    for (auto& sp : result.path.subpaths)
        for (auto& knot : sp.knots)
            for (auto* pt : {&knot.anchor, &knot.in, &knot.out}) *pt = {pt->x * sx + dx, pt->y * sy + dy};
    return result;
}

EffectShape effectShape(const Layer& l, Rect canvas)
{
    if (!l.advanced.transparencyShapes) return EffectShape::Layer;
    if (!l.shape || !l.fill || !l.vmask || !l.vmask->enabled || l.vmask->path.empty()) return EffectShape::Content;
    if (l.unfilled() || l.vmask->density < 1 || l.vmask->feather > 0 || (l.stroke && l.stroke->width > 0 && l.stroke->align != StrokeAlign::Inside)) return EffectShape::Line;
    if (l.vmask->inverted) return EffectShape::Content;
    if (l.fill->kind != FillContent::Kind::Solid) return EffectShape::Path;
    // Un fond uni couvre tout son tracé : ses pixels disent la même chose, sauf hors du document
    const auto box = l.vmask->path.curveBounds();
    const bool within = !box || ((*box)[0] >= canvas.x && (*box)[1] >= canvas.y && (*box)[2] <= canvas.right() && (*box)[3] <= canvas.bottom());
    return within ? EffectShape::Content : EffectShape::Path;
}

std::vector<float> pathEffectShape(const Layer& l, Rect r, Rect canvas, const std::vector<float>& alpha)
{
    const auto aligned = alignedShapeMask(l);
    std::vector<float> out = vectorMaskCoverageExact(aligned ? *aligned : *l.vmask, r, canvas);
    const size_t w = static_cast<size_t>(r.w), wide = w + 2;
    for (size_t y = 0; y < static_cast<size_t>(r.h); ++y)
        for (size_t x = 0; x < w; ++x) {
            float& v = out[y * w + x];
            if (v >= 1 - 1e-3f) {
                v = 1;
                continue;
            }
            float most = 0; // l'opacité du fond, sans la couverture du bord
            for (size_t k = 0; k < 9; ++k) most = std::max(most, alpha[(y + k / 3) * wide + x + k % 3]);
            v = std::clamp(alpha[(y + 1) * wide + x + 1] + (1 - std::min(most, 1.f)) * v, 0.f, 1.f);
        }
    return out;
}

// Intérieur et Extérieur : un trait deux fois plus large, gardé d'un seul côté du tracé ; un tracé ouvert n'a pas
// de côtés, son trait reste centré (PhotoCraft, CompiledShape)
static bool strokeSided(const Path& path, const ShapeStroke& s)
{
    return s.align != StrokeAlign::Center && std::all_of(path.subpaths.begin(), path.subpaths.end(), [](const Subpath& sp) { return sp.closed; });
}

std::optional<std::array<double, 4>> strokeBounds(const Path& path, const ShapeStroke& s, bool eightBit, bool far)
{
    if (!(s.width > 0)) return std::nullopt;
    std::optional<std::array<double, 4>> box;
    if (far) {
        box = path.controlBounds();
        if (!box) return std::nullopt;
        const double h = strokeSided(path, s) ? s.width : s.width / 2.0;
        const double m = h * std::max(2.0, s.join == LineJoin::Miter ? static_cast<double>(s.miterLimit) : 0.0);
        *box = {(*box)[0] - m, (*box)[1] - m, (*box)[2] + m, (*box)[3] + m};
        return box;
    }
    for (const Poly& poly : strokeOutline(path, s, strokeSided(path, s), eightBit))
        for (const PathPoint& p : poly) {
            if (!std::isfinite(p.x) || !std::isfinite(p.y)) return std::nullopt;
            if (!box) box = std::array<double, 4>{p.x, p.y, p.x, p.y};
            else *box = {std::min((*box)[0], p.x), std::min((*box)[1], p.y), std::max((*box)[2], p.x), std::max((*box)[3], p.y)};
        }
    return box;
}

static std::vector<float> renderStroke(const Path& path, const ShapeStroke& s, Rect r, bool eightBit)
{
    if (r.empty()) return {};
    if (!(s.width > 0) || path.empty()) return std::vector<float>(static_cast<size_t>(r.w) * r.h, 0.0f);
    const bool sided = strokeSided(path, s);
    const auto polys = strokeOutline(path, s, sided, eightBit);
    std::vector<float> cov = strokePolygons(polys, r, eightBit);
    if (!sided) return cov;
    const std::vector<float> fill = eightBit ? maskPathCoverage8(path, r) : pathCoverage(path, r);
    for (size_t i = 0; i < cov.size(); ++i) cov[i] *= s.align == StrokeAlign::Inside ? fill[i] : 1 - fill[i];
    return cov;
}

std::vector<float> strokeCoverage(const Path& path, const ShapeStroke& s, Rect r)
{
    return renderStroke(path, s, r, false);
}

std::vector<float> strokeCoverage8(const Path& path, const ShapeStroke& s, Rect r)
{
    return renderStroke(path, s, r, true);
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
    // Les encres exactes de la couleur s'écrivent comme une peinture unie, que les anciens lecteurs acceptent
    const auto* inks = s.paint ? nullptr : s.inks.find(s.color);
    if (s.paint || inks) {
        FillContent solid;
        solid.color = s.color;
        if (inks) solid.inks.add(s.color, *inks);
        const auto data = encodeFill(s.paint ? *s.paint : solid);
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
    for (float& v : s.color) v = f(); // codée en sRVB, sans borne dans un document 32 bits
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
        if (fill->kind == FillContent::Kind::Solid) s.color = fill->color, s.inks = std::move(fill->inks);
        else s.paint = std::make_shared<const FillContent>(std::move(*fill));
    }
    if (!ok) return std::nullopt;
    return s;
}

} // namespace img

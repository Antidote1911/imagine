#include "puppet.h"

#include "document.h"
#include "geometry.h"
#include "layermask.h"
#include "parallel.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <limits>
#include <map>
#include <numeric>
#include <queue>
#include <memory>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace img {

namespace {

using V2 = std::array<double, 2>;

constexpr double kAlphaMin = 0.05 * 255; // un pixel plus opaque que cela fait partie de la marionnette
constexpr double kFieldBlocks = 1024;    // le plus grand côté du champ, en blocs
constexpr size_t kMaxOutlinePoints = 20000;
constexpr size_t kNone = std::numeric_limits<size_t>::max();

double dist2(V2 a, V2 b) { return (a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]); }
V2 lerp(V2 a, V2 b, double t) { return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t}; }
double orient(V2 a, V2 b, V2 c) { return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]); }
// Positif quand d est dans le cercle circonscrit à a, b, c (orientés positivement)
double inCircle(V2 a, V2 b, V2 c, V2 d)
{
    const double ax = a[0] - d[0], ay = a[1] - d[1], bx = b[0] - d[0], by = b[1] - d[1], cx = c[0] - d[0], cy = c[1] - d[1];
    return (ax * ax + ay * ay) * (bx * cy - cx * by) - (bx * bx + by * by) * (ax * cy - cx * ay) + (cx * cx + cy * cy) * (ax * by - bx * ay);
}

double cells(PuppetDensity d) { return d == PuppetDensity::Fewer ? 12.0 : d == PuppetDensity::More ? 32.0 : 20.0; }

// Distance euclidienne au carré (en blocs) de chaque bloc au plus proche dont mask vaut site (Felzenszwalb et
// Huttenlocher) ; environ 1e20 s'il n'y en a pas
void edt1d(const double* f, double* out, size_t n, std::vector<size_t>& v, std::vector<double>& z)
{
    if (n == 0) return;
    size_t k = 0;
    v[0] = 0;
    z[0] = -std::numeric_limits<double>::infinity();
    z[1] = std::numeric_limits<double>::infinity();
    const auto meet = [&](size_t q, size_t p) {
        const double qf = static_cast<double>(q), pf = static_cast<double>(p);
        return ((f[q] + qf * qf) - (f[p] + pf * pf)) / (2.0 * (qf - pf));
    };
    for (size_t q = 1; q < n; ++q) {
        double s = meet(q, v[k]);
        while (k > 0 && s <= z[k]) {
            --k;
            s = meet(q, v[k]);
        }
        ++k;
        v[k] = q;
        z[k] = s;
        z[k + 1] = std::numeric_limits<double>::infinity();
    }
    k = 0;
    for (size_t q = 0; q < n; ++q) {
        const double qf = static_cast<double>(q);
        while (z[k + 1] < qf) ++k;
        const size_t p = v[k];
        out[q] = (qf - static_cast<double>(p)) * (qf - static_cast<double>(p)) + f[p];
    }
}

std::vector<double> edt(const std::vector<bool>& mask, bool site, size_t w, size_t h)
{
    constexpr double kFar = 1e20;
    std::vector<double> d(mask.size());
    for (size_t i = 0; i < mask.size(); ++i) d[i] = mask[i] == site ? 0.0 : kFar;
    const size_t m = std::max(w, h);
    std::vector<double> f(m), out(m), z(m + 1);
    std::vector<size_t> v(m);
    for (size_t x = 0; x < w; ++x) {
        for (size_t y = 0; y < h; ++y) f[y] = d[y * w + x];
        edt1d(f.data(), out.data(), h, v, z);
        for (size_t y = 0; y < h; ++y) d[y * w + x] = out[y];
    }
    for (size_t y = 0; y < h; ++y) {
        std::copy_n(d.begin() + static_cast<std::ptrdiff_t>(y * w), w, f.begin());
        edt1d(f.data(), d.data() + y * w, w, v, z);
    }
    return d;
}

// La zone de la marionnette en champ de distance signée sur une grille de blocs : négatif dans la zone opaque
// agrandie (ou réduite) de l'extension, positif dehors, en pixels
struct Field {
    double x0 = 0, y0 = 0, g = 1;
    size_t bw = 0, bh = 0;
    std::vector<float> sd;
    double expansion = 0;

    Field(const Layer& src, Rect bounds, double exp) : expansion(exp)
    {
        const double longSide = std::max(bounds.w, bounds.h);
        const double grow = std::ceil(std::max(exp, 0.0));
        const int gi = std::max(1, static_cast<int>(std::ceil((longSide + 2 * grow + 8) / kFieldBlocks)));
        const int pad = static_cast<int>(grow) + 2 * gi;
        const Rect area{bounds.x - pad, bounds.y - pad, bounds.w + 2 * pad, bounds.h + 2 * pad};
        bw = static_cast<size_t>(std::max(1, (area.w + gi - 1) / gi));
        bh = static_cast<size_t>(std::max(1, (area.h + gi - 1) / gi));
        std::vector<char> cov(bw * bh, 0);
        // Une rangée de blocs par tâche
        parallelFor(bh, [&](size_t by) {
            const Rect r = Rect{area.x, area.y + static_cast<int>(by) * gi, static_cast<int>(bw) * gi, gi}.intersected(bounds);
            if (r.empty()) return;
            std::vector<uint8_t> row(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * 4);
            src.pixels.readRect(r.translated(-src.x, -src.y), row.data(), static_cast<std::ptrdiff_t>(r.w) * 4);
            for (int yy = 0; yy < r.h; ++yy)
                for (int xx = 0; xx < r.w; ++xx)
                    if (row[(static_cast<size_t>(yy) * static_cast<size_t>(r.w) + static_cast<size_t>(xx)) * 4 + 3] > kAlphaMin) {
                        const size_t bx = static_cast<size_t>((r.x + xx - area.x) / gi);
                        if (bx < bw) cov[by * bw + bx] = 1;
                    }
        });
        std::vector<bool> c(cov.size());
        for (size_t i = 0; i < cov.size(); ++i) c[i] = cov[i] != 0;
        const std::vector<double> outside = edt(c, true, bw, bh), inside = edt(c, false, bw, bh);
        g = gi;
        sd.resize(c.size());
        for (size_t i = 0; i < c.size(); ++i)
            sd[i] = c[i] ? static_cast<float>(-(std::sqrt(inside[i]) - 0.5) * g) : static_cast<float>((std::sqrt(outside[i]) - 0.5) * g);
        x0 = area.x;
        y0 = area.y;
    }

    double at(size_t bx, size_t by) const { return by * bw + bx < sd.size() ? static_cast<double>(sd[by * bw + bx]) - expansion : 1e300; }

    double value(V2 p) const
    {
        const double fx = std::clamp((p[0] - x0) / g - 0.5, 0.0, static_cast<double>(bw - 1));
        const double fy = std::clamp((p[1] - y0) / g - 0.5, 0.0, static_cast<double>(bh - 1));
        const size_t ix = static_cast<size_t>(std::floor(fx)), iy = static_cast<size_t>(std::floor(fy));
        const size_t ix1 = std::min(ix + 1, bw - 1), iy1 = std::min(iy + 1, bh - 1);
        const double tx = fx - static_cast<double>(ix), ty = fy - static_cast<double>(iy);
        const double top = at(ix, iy) * (1 - tx) + at(ix1, iy) * tx;
        const double bottom = at(ix, iy1) * (1 - tx) + at(ix1, iy1) * tx;
        return top * (1 - ty) + bottom * ty;
    }

    // Le contour (où le champ passe par zéro) en boucles fermées, par carrés marchants sur les centres des blocs
    std::vector<std::vector<V2>> outline() const
    {
        std::vector<std::vector<V2>> loops;
        if (bw < 2 || bh < 2) return loops;
        const auto inside = [&](size_t x, size_t y) { return at(x, y) < 0; };
        const auto id = [&](size_t x, size_t y, bool down) { return 2 * (y * bw + x) + (down ? 1 : 0); };
        const auto point = [&](size_t i) {
            const size_t b = i / 2, x = b % bw, y = b / bw;
            const size_t x2 = i % 2 == 0 ? x + 1 : x, y2 = i % 2 == 0 ? y : y + 1;
            const double fa = at(x, y), fb = at(x2, y2);
            const double t = std::abs(fa - fb) > 1e-12 ? std::clamp(fa / (fa - fb), 0.0, 1.0) : 0.5;
            const double dx = static_cast<double>(x2 - x), dy = static_cast<double>(y2 - y);
            return V2{x0 + (static_cast<double>(x) + 0.5 + dx * t) * g, y0 + (static_cast<double>(y) + 0.5 + dy * t) * g};
        };
        std::unordered_map<size_t, std::array<size_t, 2>> links;
        const auto link = [&](size_t a, size_t b) {
            for (const auto& [p, q] : {std::pair{a, b}, std::pair{b, a}}) {
                auto it = links.try_emplace(p, std::array<size_t, 2>{kNone, kNone}).first;
                if (it->second[0] == kNone) it->second[0] = q;
                else it->second[1] = q;
            }
        };
        for (size_t y = 0; y + 1 < bh; ++y)
            for (size_t x = 0; x + 1 < bw; ++x) {
                const bool c[4] = {inside(x, y), inside(x + 1, y), inside(x + 1, y + 1), inside(x, y + 1)};
                if (c[0] == c[1] && c[1] == c[2] && c[2] == c[3]) continue;
                const size_t edges[4] = {id(x, y, false), id(x + 1, y, true), id(x, y + 1, false), id(x, y, true)}; // haut, droite, bas, gauche
                const bool cross[4] = {c[0] != c[1], c[1] != c[2], c[3] != c[2], c[0] != c[3]};
                std::vector<int> ks;
                for (int k = 0; k < 4; ++k)
                    if (cross[k]) ks.push_back(k);
                if (ks.size() == 2) {
                    link(edges[ks[0]], edges[ks[1]]);
                } else if (ks.size() == 4) {
                    // Col : le centre décide quelles paires se rejoignent
                    const bool centre = at(x, y) + at(x + 1, y) + at(x + 1, y + 1) + at(x, y + 1) < 0;
                    if (c[0] == centre) {
                        link(edges[0], edges[1]);
                        link(edges[2], edges[3]);
                    } else {
                        link(edges[3], edges[0]);
                        link(edges[1], edges[2]);
                    }
                }
            }
        std::vector<size_t> keys;
        keys.reserve(links.size());
        for (const auto& [k, v] : links) keys.push_back(k);
        std::sort(keys.begin(), keys.end());
        std::unordered_set<size_t> seen;
        for (size_t start : keys) {
            if (seen.count(start)) continue;
            std::vector<V2> lp;
            size_t prev = kNone, cur = start;
            for (;;) {
                seen.insert(cur);
                lp.push_back(point(cur));
                const auto it = links.find(cur);
                if (it == links.end()) break;
                const size_t next = it->second[0] != prev ? it->second[0] : it->second[1];
                if (next == kNone || seen.count(next)) break;
                prev = cur;
                cur = next;
            }
            if (lp.size() >= 3) loops.push_back(std::move(lp));
        }
        return loops;
    }
};

double segDist(V2 p, V2 a, V2 b)
{
    const double dx = b[0] - a[0], dy = b[1] - a[1], l2 = dx * dx + dy * dy;
    const double t = l2 > 0 ? std::clamp(((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / l2, 0.0, 1.0) : 0.0;
    return std::sqrt(dist2(p, {a[0] + dx * t, a[1] + dy * t}));
}

// Simplifie une boucle fermée (Douglas-Peucker, à tol pixels près), coins gardés
std::vector<V2> simplify(const std::vector<V2>& lp, double tol)
{
    const size_t n = lp.size();
    if (n < 4) return lp;
    size_t far = n / 2;
    double best = -1;
    for (size_t i = 1; i < n; ++i)
        if (const double d = dist2(lp[0], lp[i]); d > best) best = d, far = i;
    std::vector<bool> keep(n, false);
    keep[0] = keep[far] = true;
    std::vector<std::pair<size_t, size_t>> stack{{0, far}, {far, n}};
    while (!stack.empty()) {
        const auto [a, b] = stack.back();
        stack.pop_back();
        const V2 pa = lp[a], pb = lp[b % n];
        double bd = 0;
        size_t bi = 0;
        for (size_t i = a + 1; i < b; ++i)
            if (const double d = segDist(lp[i], pa, pb); d > bd) bd = d, bi = i;
        if (bd > tol) {
            keep[bi] = true;
            stack.emplace_back(a, bi);
            stack.emplace_back(bi, b);
        }
    }
    std::vector<V2> out;
    for (size_t i = 0; i < n; ++i)
        if (keep[i]) out.push_back(lp[i]);
    if (out.size() >= 3) return out;
    out.clear();
    for (size_t i = 0; i < n; i += std::max<size_t>(n / 4, 1)) out.push_back(lp[i]); // un éclat plus fin que la tolérance
    return out;
}

// Découpe les côtés d'une boucle fermée plus longs que step en parts égales
std::vector<V2> densify(const std::vector<V2>& lp, double step)
{
    std::vector<V2> out;
    out.reserve(lp.size());
    for (size_t k = 0; k < lp.size(); ++k) {
        const V2 a = lp[k], b = lp[(k + 1) % lp.size()];
        const size_t parts = static_cast<size_t>(std::clamp(std::ceil(std::sqrt(dist2(a, b)) / step), 1.0, 1e4));
        for (size_t i = 0; i < parts; ++i) out.push_back(lerp(a, b, static_cast<double>(i) / static_cast<double>(parts)));
    }
    return out;
}

// Triangulation de Delaunay incrémentale (Bowyer-Watson), partie d'un triangle qui entoure tout (sommets 0 à 2)
struct Delaunay {
    struct Tri {
        std::array<size_t, 3> v, n; // sommets (orientés positivement), voisin en face de chaque sommet
        bool alive = true;
    };
    std::vector<V2> pts;
    std::vector<Tri> tris;
    std::vector<uint32_t> stamp;
    uint32_t pass = 0;
    size_t last = 0;

    Delaunay(V2 lo, V2 hi)
    {
        const double cx = 0.5 * (lo[0] + hi[0]), cy = 0.5 * (lo[1] + hi[1]);
        const double d = std::max({hi[0] - lo[0], hi[1] - lo[1], 1.0}) * 4;
        pts = {V2{cx - 2 * d, cy - d}, V2{cx + 2 * d, cy - d}, V2{cx, cy + 2 * d}};
        if (orient(pts[0], pts[1], pts[2]) < 0) std::swap(pts[1], pts[2]);
        tris.push_back({{0, 1, 2}, {kNone, kNone, kNone}, true});
        stamp.push_back(0);
    }

    size_t locate(V2 p) const
    {
        size_t t = last < tris.size() && tris[last].alive ? last : kNone;
        if (t == kNone)
            for (size_t i = 0; i < tris.size() && t == kNone; ++i)
                if (tris[i].alive) t = i;
        if (t == kNone) return kNone;
        for (size_t step = 0; step < tris.size() + 3; ++step) {
            const Tri& tri = tris[t];
            int k = -1;
            for (int j = 0; j < 3 && k < 0; ++j)
                if (orient(pts[tri.v[static_cast<size_t>((j + 1) % 3)]], pts[tri.v[static_cast<size_t>((j + 2) % 3)]], p) < 0) k = j;
            if (k < 0) return t;
            if (tri.n[static_cast<size_t>(k)] == kNone) return kNone;
            t = tri.n[static_cast<size_t>(k)];
        }
        for (size_t i = 0; i < tris.size(); ++i) {
            const Tri& tri = tris[i];
            if (!tri.alive) continue;
            bool in = true;
            for (int j = 0; j < 3 && in; ++j)
                in = orient(pts[tri.v[static_cast<size_t>((j + 1) % 3)]], pts[tri.v[static_cast<size_t>((j + 2) % 3)]], p) >= 0;
            if (in) return i;
        }
        return kNone;
    }

    // Ajoute p ; rend son indice (celui d'un sommet existant qu'il touche), ou kNone
    size_t insert(V2 p)
    {
        const size_t t0 = locate(p);
        if (t0 == kNone) return kNone;
        for (size_t v : tris[t0].v)
            if (dist2(pts[v], p) < 1e-12) return v;
        ++pass;
        std::vector<size_t> bad{t0};
        stamp[t0] = pass;
        for (size_t i = 0; i < bad.size(); ++i) {
            const size_t t = bad[i];
            for (size_t k = 0; k < 3; ++k) {
                const size_t nb = tris[t].n[k];
                if (nb == kNone || stamp[nb] == pass) continue;
                const auto& v = tris[nb].v;
                if (inCircle(pts[v[0]], pts[v[1]], pts[v[2]], p) > 0) {
                    stamp[nb] = pass;
                    bad.push_back(nb);
                }
            }
        }
        struct Rim {
            size_t a, b, o;
        };
        std::vector<Rim> rim;
        for (size_t t : bad) {
            const Tri tri = tris[t];
            for (size_t k = 0; k < 3; ++k) {
                const size_t nb = tri.n[k];
                if (nb == kNone || stamp[nb] != pass) rim.push_back({tri.v[(k + 1) % 3], tri.v[(k + 2) % 3], nb});
            }
            tris[t].alive = false;
        }
        const size_t pi = pts.size();
        pts.push_back(p);
        const size_t base = tris.size();
        for (size_t i = 0; i < rim.size(); ++i) {
            const Rim& r = rim[i];
            tris.push_back({{r.a, r.b, pi}, {kNone, kNone, r.o}, true});
            stamp.push_back(0);
            if (r.o != kNone) {
                Tri& ot = tris[r.o];
                for (size_t k = 0; k < 3; ++k) {
                    const size_t x = ot.v[(k + 1) % 3], y = ot.v[(k + 2) % 3];
                    if ((x == r.b && y == r.a) || (x == r.a && y == r.b)) ot.n[k] = base + i;
                }
            }
        }
        for (size_t i = 0; i < rim.size(); ++i) {
            size_t acrossB = kNone, acrossA = kNone;
            for (size_t j = 0; j < rim.size(); ++j) {
                if (acrossB == kNone && rim[j].a == rim[i].b) acrossB = base + j;
                if (acrossA == kNone && rim[j].b == rim[i].a) acrossA = base + j;
            }
            tris[base + i].n[0] = acrossB;
            tris[base + i].n[1] = acrossA;
        }
        last = base;
        return pi;
    }

    std::set<std::pair<size_t, size_t>> edges() const
    {
        std::set<std::pair<size_t, size_t>> e;
        for (const Tri& t : tris) {
            if (!t.alive) continue;
            for (size_t k = 0; k < 3; ++k) {
                const size_t a = t.v[k], b = t.v[(k + 1) % 3];
                e.emplace(std::min(a, b), std::max(a, b));
            }
        }
        return e;
    }
};

// Points ajoutés au plus dans les parties minces, de chaque sorte (intérieur, côtés du contour)
constexpr size_t kMaxAdaptivePoints = 2048;

// Ramène les découpes demandées au budget, les restes répartis sur tout le contour
void limitSubdivisions(std::vector<size_t>& parts)
{
    size_t total = 0;
    for (size_t n : parts) total += n - 1;
    if (total <= kMaxAdaptivePoints) return;
    size_t used = 0;
    struct Rest {
        size_t remainder;
        uint64_t spread;
        size_t i;
    };
    std::vector<Rest> rests;
    rests.reserve(parts.size());
    for (size_t i = 0; i < parts.size(); ++i) {
        const size_t scaled = (parts[i] - 1) * kMaxAdaptivePoints;
        parts[i] = 1 + scaled / total;
        used += parts[i] - 1;
        uint64_t spread = 0;
        for (int b = 0; b < 64; ++b) spread |= ((static_cast<uint64_t>(i) >> b) & 1) << (63 - b);
        rests.push_back({scaled % total, spread, i});
    }
    std::sort(rests.begin(), rests.end(), [](const Rest& a, const Rest& b) { return a.remainder != b.remainder ? a.remainder > b.remainder : a.spread < b.spread; });
    for (size_t k = 0; k < rests.size() && k < kMaxAdaptivePoints - used; ++k) ++parts[rests[k].i];
}

// Resserre le maillage où la forme est mince (pas près de tout bord : le tour d'une grande forme garde son pas).
// L'épaisseur locale est la plus courte corde dans quatre directions, adoucie de proche en proche dans chaque morceau.
void refineNarrow(Delaunay& dl, std::vector<std::pair<size_t, size_t>>& segs, const Field& field, double spacing, PuppetDensity density)
{
    const double minimum = std::min(std::max(2 * field.g, spacing / 32), spacing);
    if (minimum >= spacing) return;
    const int bw = static_cast<int>(field.bw), bh = static_cast<int>(field.bh);
    const auto in = [&](int x, int y) { return x >= 0 && y >= 0 && x < bw && y < bh; };
    const auto cell = [&](int x, int y) { return static_cast<size_t>(y) * field.bw + static_cast<size_t>(x); };
    const auto covered = [&](int x, int y) { return field.at(static_cast<size_t>(x), static_cast<size_t>(y)) < 0; };
    std::vector<double> sizes(field.sd.size(), std::numeric_limits<double>::infinity());
    constexpr int kChords[4][2] = {{1, 0}, {0, 1}, {1, 1}, {-1, 1}};
    for (const auto& [dx, dy] : kChords) {
        const double pitch = field.g * (dx != 0 && dy != 0 ? std::sqrt(2.0) : 1.0);
        std::vector<size_t> run;
        const auto finish = [&] {
            const double width = static_cast<double>(run.size()) * pitch;
            for (size_t i : run) sizes[i] = std::min(sizes[i], width);
            run.clear();
        };
        for (int sy = 0; sy < bh; ++sy)
            for (int sx = 0; sx < bw; ++sx) {
                if (in(sx - dx, sy - dy)) continue;
                for (int x = sx, y = sy; in(x, y); x += dx, y += dy) {
                    if (covered(x, y)) run.push_back(cell(x, y));
                    else finish();
                }
                finish();
            }
    }
    const double across = density == PuppetDensity::Fewer ? 2.0 : density == PuppetDensity::More ? 4.0 : 3.0;
    for (int y = 0; y < bh; ++y)
        for (int x = 0; x < bw; ++x) {
            double& s = sizes[cell(x, y)];
            s = covered(x, y) ? std::clamp(s / across, minimum, spacing) : 0.0;
        }
    constexpr int kAround[8][2] = {{-1, -1}, {0, -1}, {1, -1}, {-1, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}};
    // Case voisine et coût du pas ; jamais par-dessus un coin du dehors, entre deux morceaux séparés
    const auto neighbour = [&](size_t i, int dx, int dy, size_t& j, double& cost) {
        const int x = static_cast<int>(i % field.bw), y = static_cast<int>(i / field.bw);
        if (!in(x + dx, y + dy)) return false;
        if (dx != 0 && dy != 0 && (!covered(x + dx, y) || !covered(x, y + dy))) return false;
        j = cell(x + dx, y + dy);
        cost = 0.5 * field.g * (dx != 0 && dy != 0 ? std::sqrt(2.0) : 1.0);
        return true;
    };
    size_t j = 0;
    double cost = 0;
    std::priority_queue<std::pair<double, size_t>> queue;
    for (size_t i = 0; i < sizes.size(); ++i)
        for (const auto& [dx, dy] : kAround)
            if (neighbour(i, dx, dy, j, cost) && sizes[j] > 0 && sizes[j] < sizes[i] - cost) {
                queue.emplace(sizes[i], i);
                break;
            }
    while (!queue.empty()) {
        const auto [size, i] = queue.top();
        queue.pop();
        if (sizes[i] != size) continue;
        for (const auto& [dx, dy] : kAround)
            if (neighbour(i, dx, dy, j, cost) && sizes[j] > 0 && size - cost > sizes[j]) {
                sizes[j] = size - cost;
                queue.emplace(sizes[j], j);
            }
    }
    const auto column = [&](double x) { return static_cast<size_t>(std::max((x - field.x0) / field.g, 0.0)); };
    const auto line = [&](double y) { return static_cast<size_t>(std::max((y - field.y0) / field.g, 0.0)); };
    // Sur le contour : la case couverte la plus proche, sans prendre la taille d'une grande forme voisine
    const auto boundarySize = [&](V2 p) {
        const size_t x = column(p[0]), y = line(p[1]);
        double size = spacing, closest = std::numeric_limits<double>::infinity();
        for (size_t by = y > 0 ? y - 1 : 0; by <= std::min(y + 1, field.bh - 1); ++by)
            for (size_t bx = x > 0 ? x - 1 : 0; bx <= std::min(x + 1, field.bw - 1); ++bx) {
                const double s = sizes[by * field.bw + bx];
                const double d = dist2(p, {field.x0 + (static_cast<double>(bx) + 0.5) * field.g, field.y0 + (static_cast<double>(by) + 0.5) * field.g});
                if (s > 0 && d < closest) size = s, closest = d;
            }
        return size;
    };
    std::vector<size_t> parts;
    parts.reserve(segs.size());
    for (const auto& [a, b] : segs) {
        const V2 pa = dl.pts[a], pb = dl.pts[b];
        parts.push_back(static_cast<size_t>(std::clamp(std::ceil(std::sqrt(dist2(pa, pb)) / (1.25 * boundarySize(lerp(pa, pb, 0.5)))), 1.0, 32.0)));
    }
    limitSubdivisions(parts);
    std::vector<std::pair<size_t, size_t>> refined;
    refined.reserve(segs.size() + kMaxAdaptivePoints);
    for (size_t s = 0; s < segs.size(); ++s) {
        const auto [a, b] = segs[s];
        size_t prev = a;
        for (size_t k = 1; k < parts[s]; ++k) {
            const size_t next = dl.insert(lerp(dl.pts[a], dl.pts[b], static_cast<double>(k) / static_cast<double>(parts[s])));
            if (next == kNone || next == prev || next == b) continue;
            refined.emplace_back(prev, next);
            prev = next;
        }
        refined.emplace_back(prev, b);
    }
    segs = std::move(refined);
    // Ordre de Morton renversé : les points d'abord dispersés, puis voisins, pour que le budget serve partout
    const auto spatialOrder = [](size_t x, size_t y) {
        uint64_t out = 0;
        for (int bit = 0; bit < 16; ++bit) {
            out |= ((static_cast<uint64_t>(x) >> bit) & 1) << (63 - 2 * bit);
            out |= ((static_cast<uint64_t>(y) >> bit) & 1) << (62 - 2 * bit);
        }
        return out;
    };
    struct Candidate {
        uint64_t group, spread;
        V2 p;
        double size;
    };
    std::vector<Candidate> candidates;
    const double rise = minimum * std::sqrt(3.0) / 2;
    const size_t rows = static_cast<size_t>(std::ceil(bh * field.g / rise)), cols = static_cast<size_t>(std::ceil(bw * field.g / minimum));
    for (size_t y = 0; y < rows; ++y)
        for (size_t x = 0; x < cols; ++x) {
            const V2 p{field.x0 + (static_cast<double>(x) + 0.5 * static_cast<double>(y % 2)) * minimum, field.y0 + static_cast<double>(y) * rise};
            const size_t bx = column(p[0]), by = line(p[1]);
            if (bx >= field.bw || by >= field.bh) continue;
            const double size = sizes[by * field.bw + bx];
            if (size <= 0 || size >= 0.95 * spacing || field.value(p) >= -0.5 * size) continue;
            const size_t gx = static_cast<size_t>(2 * (p[0] - field.x0) / spacing), gy = static_cast<size_t>(2 * (p[1] - field.y0) / spacing);
            candidates.push_back({spatialOrder(gx, gy), spatialOrder(x, y), p, size});
        }
    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const Candidate& a, const Candidate& b) { return a.group != b.group ? a.group < b.group : a.spread < b.spread; });
    // Un point par groupe à tour de rôle, à distance des points déjà posés
    std::deque<std::pair<size_t, size_t>> groups;
    for (size_t i = 0; i < candidates.size();) {
        size_t e = i + 1;
        while (e < candidates.size() && candidates[e].group == candidates[i].group) ++e;
        groups.emplace_back(i, e);
        i = e;
    }
    const double binSize = std::max(spacing / 4, minimum);
    const auto bucketX = [&](double x) { return static_cast<int>(std::floor((x - field.x0) / binSize)); };
    const auto bucketY = [&](double y) { return static_cast<int>(std::floor((y - field.y0) / binSize)); };
    std::map<std::pair<int, int>, std::vector<V2>> bins;
    for (size_t i = 3; i < dl.pts.size(); ++i) bins[{bucketX(dl.pts[i][0]), bucketY(dl.pts[i][1])}].push_back(dl.pts[i]);
    size_t added = 0;
    while (!groups.empty() && added < kMaxAdaptivePoints) {
        auto [i, e] = groups.front();
        groups.pop_front();
        for (; i < e; ++i) {
            const Candidate& c = candidates[i];
            const double separation = 0.85 * c.size;
            const int reach = static_cast<int>(std::ceil(separation / binSize)), bx = bucketX(c.p[0]), by = bucketY(c.p[1]);
            bool close = false;
            for (int y = by - reach; y <= by + reach && !close; ++y)
                for (int x = bx - reach; x <= bx + reach && !close; ++x)
                    if (const auto it = bins.find({x, y}); it != bins.end())
                        close = std::any_of(it->second.begin(), it->second.end(), [&](V2 q) { return dist2(c.p, q) < separation * separation; });
            if (close || dl.insert(c.p) == kNone) continue;
            bins[{bx, by}].push_back(c.p);
            ++added;
            groups.emplace_back(i + 1, e);
            break;
        }
    }
}

// Test pair-impair d'un point contre les côtés fermés du contour, rangés par rangées
struct Inside {
    const std::vector<V2>& pts;
    const std::vector<std::pair<size_t, size_t>>& segs;
    double y0 = 0, row = 1;
    std::vector<std::vector<size_t>> rows;

    Inside(const std::vector<V2>& p, const std::vector<std::pair<size_t, size_t>>& s, double r) : pts(p), segs(s), row(r)
    {
        double lo = 1e300, hi = -1e300;
        for (const auto& [a, b] : segs) lo = std::min({lo, pts[a][1], pts[b][1]}), hi = std::max({hi, pts[a][1], pts[b][1]});
        y0 = lo;
        if (hi < lo) return;
        rows.resize(static_cast<size_t>(std::clamp(std::floor((hi - lo) / row), 0.0, 1e5)) + 1);
        for (size_t i = 0; i < segs.size(); ++i) {
            const double a = pts[segs[i].first][1], b = pts[segs[i].second][1];
            const size_t r0 = static_cast<size_t>(std::floor((std::min(a, b) - y0) / row)), r1 = static_cast<size_t>(std::floor((std::max(a, b) - y0) / row));
            for (size_t r = r0; r <= r1 && r < rows.size(); ++r) rows[r].push_back(i);
        }
    }

    bool contains(V2 p) const
    {
        if (p[1] < y0) return false;
        const size_t r = static_cast<size_t>(std::floor((p[1] - y0) / row));
        if (r >= rows.size()) return false;
        bool odd = false;
        for (size_t i : rows[r]) {
            const V2 a = pts[segs[i].first], b = pts[segs[i].second];
            if ((a[1] > p[1]) != (b[1] > p[1]) && p[0] < a[0] + (p[1] - a[1]) / (b[1] - a[1]) * (b[0] - a[0])) odd = !odd;
        }
        return odd;
    }
};

// Sommets utilisés, dans l'ordre de Cuthill-McKee inversé (largeur d'abord depuis le sommet le plus haut de chaque
// morceau, petits degrés d'abord) : la bande de la matrice reste étroite
std::vector<size_t> bandOrder(const std::vector<V2>& pos, const std::vector<std::array<size_t, 3>>& tris)
{
    std::vector<std::vector<size_t>> adj(pos.size());
    for (const auto& t : tris)
        for (size_t k = 0; k < 3; ++k) {
            adj[t[k]].push_back(t[(k + 1) % 3]);
            adj[t[(k + 1) % 3]].push_back(t[k]);
        }
    for (auto& a : adj) {
        std::sort(a.begin(), a.end());
        a.erase(std::unique(a.begin(), a.end()), a.end());
    }
    std::vector<size_t> starts;
    for (size_t i = 0; i < pos.size(); ++i)
        if (!adj[i].empty()) starts.push_back(i);
    std::sort(starts.begin(), starts.end(), [&](size_t a, size_t b) { return pos[a][1] != pos[b][1] ? pos[a][1] < pos[b][1] : pos[a][0] < pos[b][0]; });
    std::vector<bool> seen(pos.size(), false);
    std::vector<size_t> order;
    order.reserve(starts.size());
    for (size_t s : starts) {
        if (seen[s]) continue;
        seen[s] = true;
        order.push_back(s);
        for (size_t i = order.size() - 1; i < order.size(); ++i) {
            const size_t v = order[i];
            std::vector<size_t> next;
            for (size_t w : adj[v])
                if (!seen[w]) next.push_back(w);
            std::stable_sort(next.begin(), next.end(), [&](size_t a, size_t b) { return adj[a].size() < adj[b].size(); });
            for (size_t w : next) {
                seen[w] = true;
                order.push_back(w);
            }
        }
    }
    std::reverse(order.begin(), order.end());
    return order;
}

// Matrice creuse (lignes compressées) et gradient conjugué préconditionné (Jacobi)
struct Csr {
    std::vector<size_t> rows, cols;
    std::vector<double> vals, diag;

    static Csr fromTriplets(size_t n, std::vector<std::tuple<size_t, size_t, double>> t)
    {
        std::sort(t.begin(), t.end(), [](const auto& a, const auto& b) { return std::get<0>(a) != std::get<0>(b) ? std::get<0>(a) < std::get<0>(b) : std::get<1>(a) < std::get<1>(b); });
        Csr m;
        m.rows.assign(n + 1, 0);
        std::pair<size_t, size_t> last{kNone, kNone};
        for (const auto& [i, j, v] : t) {
            if (std::pair{i, j} == last) {
                m.vals.back() += v;
                continue;
            }
            last = {i, j};
            m.cols.push_back(j);
            m.vals.push_back(v);
            m.rows[i + 1] = m.cols.size();
        }
        for (size_t i = 0; i < n; ++i) m.rows[i + 1] = std::max(m.rows[i + 1], m.rows[i]);
        m.diag.assign(n, 1.0);
        for (size_t i = 0; i < n; ++i)
            for (size_t k = m.rows[i]; k < m.rows[i + 1]; ++k)
                if (m.cols[k] == i && m.vals[k] > 0) m.diag[i] = m.vals[k];
        return m;
    }

    void mul(const std::vector<double>& x, std::vector<double>& out) const
    {
        for (size_t i = 0; i + 1 < rows.size(); ++i) {
            double s = 0;
            for (size_t k = rows[i]; k < rows[i + 1]; ++k) s += vals[k] * x[cols[k]];
            out[i] = s;
        }
    }

    void solve(const std::vector<double>& b, std::vector<double>& x) const
    {
        const size_t n = b.size();
        std::vector<double> r(n), z(n), p(n), ap(n);
        mul(x, r);
        for (size_t i = 0; i < n; ++i) r[i] = b[i] - r[i];
        double bn = 0;
        for (double v : b) bn += v * v;
        bn = std::max(std::sqrt(bn), 1e-30);
        for (size_t i = 0; i < n; ++i) z[i] = r[i] / diag[i];
        p = z;
        double rz = 0;
        for (size_t i = 0; i < n; ++i) rz += r[i] * z[i];
        for (size_t it = 0; it < std::clamp<size_t>(4 * n, 50, 2000); ++it) {
            double rn = 0;
            for (double v : r) rn += v * v;
            if (std::sqrt(rn) <= 1e-12 * bn) break;
            mul(p, ap);
            double pap = 0;
            for (size_t i = 0; i < n; ++i) pap += p[i] * ap[i];
            if (std::abs(pap) < 1e-300) break;
            const double alpha = rz / pap;
            for (size_t i = 0; i < n; ++i) x[i] += alpha * p[i], r[i] -= alpha * ap[i];
            for (size_t i = 0; i < n; ++i) z[i] = r[i] / diag[i];
            double rz2 = 0;
            for (size_t i = 0; i < n; ++i) rz2 += r[i] * z[i];
            const double beta = rz2 / rz;
            rz = rz2;
            for (size_t i = 0; i < n; ++i) p[i] = z[i] + beta * p[i];
        }
    }
};

// Facteur de Cholesky en bande A = L Lᵀ (rang i : L[i][i - p … i]) ; rien si la bande est trop grande
struct BandChol {
    size_t n = 0, p = 0;
    std::vector<double> l;

    static std::optional<BandChol> make(const Csr& a)
    {
        const size_t n = a.diag.size();
        size_t p = 0;
        for (size_t i = 0; i < n; ++i)
            for (size_t k = a.rows[i]; k < a.rows[i + 1]; ++k) p = std::max(p, i > a.cols[k] ? i - a.cols[k] : a.cols[k] - i);
        if (n * (p + 1) > 40'000'000) return std::nullopt;
        const size_t w = p + 1;
        BandChol c;
        c.n = n;
        c.p = p;
        c.l.assign(n * w, 0.0);
        for (size_t i = 0; i < n; ++i)
            for (size_t k = a.rows[i]; k < a.rows[i + 1]; ++k)
                if (const size_t j = a.cols[k]; j <= i) c.l[i * w + (j + p - i)] = a.vals[k];
        for (size_t i = 0; i < n; ++i) {
            const size_t lo = i > p ? i - p : 0;
            for (size_t j = lo; j <= i; ++j) {
                const size_t jlo = std::max(j > p ? j - p : 0, lo);
                double s = c.l[i * w + (j + p - i)];
                for (size_t k = jlo; k < j; ++k) s -= c.l[i * w + (k + p - i)] * c.l[j * w + (k + p - j)];
                if (i == j) {
                    if (s <= 0 || !std::isfinite(s)) return std::nullopt;
                    c.l[i * w + p] = std::sqrt(s);
                } else {
                    c.l[i * w + (j + p - i)] = s / c.l[j * w + p];
                }
            }
        }
        return c;
    }

    void solve(const std::vector<double>& b, std::vector<double>& x) const
    {
        const size_t w = p + 1;
        std::vector<double> y = b;
        for (size_t i = 0; i < n; ++i) {
            double s = y[i];
            for (size_t k = i > p ? i - p : 0; k < i; ++k) s -= l[i * w + (k + p - i)] * y[k];
            y[i] = s / l[i * w + p];
        }
        for (size_t i = n; i-- > 0;) {
            double s = y[i];
            for (size_t k = i + 1; k < std::min(i + p + 1, n); ++k) s -= l[k * w + (i + p - k)] * x[k];
            x[i] = s / l[i * w + p];
        }
    }
};

double cotAt(V2 a, V2 b, V2 c)
{
    const V2 u{b[0] - a[0], b[1] - a[1]}, v{c[0] - a[0], c[1] - a[1]};
    const double cross = std::abs(u[0] * v[1] - u[1] * v[0]);
    return cross < 1e-12 ? 0.0 : (u[0] * v[0] + u[1] * v[1]) / cross;
}

struct Bound {
    std::array<size_t, 3> verts{};
    std::array<double, 3> bary{};
};

Bound locateIn(const PuppetMesh& mesh, V2 p)
{
    for (const auto& t : mesh.tris) {
        const V2 a = mesh.verts[static_cast<size_t>(t[0])], b = mesh.verts[static_cast<size_t>(t[1])], c = mesh.verts[static_cast<size_t>(t[2])];
        const double det = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1]);
        if (std::abs(det) < 1e-12) continue;
        const double l1 = ((p[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (p[1] - a[1])) / det;
        const double l2 = ((b[0] - a[0]) * (p[1] - a[1]) - (p[0] - a[0]) * (b[1] - a[1])) / det;
        const double l0 = 1 - l1 - l2;
        if (l0 >= -1e-9 && l1 >= -1e-9 && l2 >= -1e-9)
            return {{static_cast<size_t>(t[0]), static_cast<size_t>(t[1]), static_cast<size_t>(t[2])}, {l0, l1, l2}};
    }
    // Hors du maillage : le sommet le plus proche
    size_t best = 0;
    for (size_t i = 1; i < mesh.verts.size(); ++i)
        if (dist2(mesh.verts[i], p) < dist2(mesh.verts[best], p)) best = i;
    return {{best, best, best}, {1, 0, 0}};
}

} // namespace

bool PuppetWarp::isIdentity() const
{
    return std::all_of(pins.begin(), pins.end(), [](const PuppetPin& p) {
        return p.src == p.dst && (!p.rotate || std::fmod(std::fmod(*p.rotate, 360.0) + 360.0, 360.0) == 0.0);
    });
}

PuppetMesh buildPuppetMesh(const Layer& source, PuppetDensity density, double expansion)
{
    const Rect bounds = contentBounds(source);
    if (bounds.empty()) return {};
    const double e = std::isfinite(expansion) ? std::clamp(expansion, -200.0, 200.0) : 0.0;
    // La densité compte les pas en travers de la zone que le maillage couvre (agrandie de l'extension)
    const double longSide = std::max(bounds.w, bounds.h) + 2 * std::max(e, 0.0);
    const double spacing = std::max(longSide / cells(density), 2.0);
    const Field field(source, bounds, e);
    const std::vector<std::vector<V2>> loops = field.outline();
    PuppetMesh empty;
    empty.spacing = spacing;
    if (loops.empty()) return empty;
    double tol = std::max(0.5 * field.g, 0.5);
    std::vector<std::vector<V2>> rings;
    for (;;) {
        rings.clear();
        size_t total = 0;
        for (const auto& l : loops) {
            rings.push_back(densify(simplify(l, tol), spacing));
            total += rings.back().size();
        }
        if (total <= kMaxOutlinePoints || tol > spacing) break;
        tol *= 2;
    }
    const V2 lo{field.x0, field.y0}, hi{field.x0 + static_cast<double>(field.bw) * field.g, field.y0 + static_cast<double>(field.bh) * field.g};
    Delaunay dl(lo, hi);
    std::vector<std::pair<size_t, size_t>> segs;
    for (const auto& ring : rings) {
        std::vector<size_t> idx;
        for (const V2& p : ring)
            if (const size_t i = dl.insert(p); i != kNone) idx.push_back(i);
        for (size_t k = 0; k < idx.size(); ++k)
            if (const size_t a = idx[k], b = idx[(k + 1) % idx.size()]; a != b) segs.emplace_back(a, b);
    }
    // L'intérieur : un réseau triangulaire, à un demi-pas au moins du contour
    const double rise = spacing * std::sqrt(3.0) / 2;
    const size_t rowsN = static_cast<size_t>(std::ceil((hi[1] - lo[1]) / rise)), colsN = static_cast<size_t>(std::ceil((hi[0] - lo[0]) / spacing));
    for (size_t j = 0; j <= rowsN; ++j)
        for (size_t i = 0; i <= colsN; ++i) {
            const V2 p{lo[0] + (static_cast<double>(i) + 0.5 * static_cast<double>(j % 2)) * spacing, lo[1] + static_cast<double>(j) * rise};
            if (field.value(p) < -0.5 * spacing) dl.insert(p);
        }
    refineNarrow(dl, segs, field, spacing, density);
    // Côtés du contour absents de la triangulation : coupés en leur milieu
    size_t budget = segs.size() * 2;
    for (int round = 0; round < 8; ++round) {
        const auto edges = dl.edges();
        std::vector<std::pair<size_t, size_t>> next;
        next.reserve(segs.size());
        bool split = false;
        for (const auto& [a, b] : segs) {
            if (budget == 0 || edges.count({std::min(a, b), std::max(a, b)})) {
                next.emplace_back(a, b);
                continue;
            }
            const size_t c = dl.insert(lerp(dl.pts[a], dl.pts[b], 0.5));
            if (c != kNone && c != a && c != b) {
                next.emplace_back(a, c);
                next.emplace_back(c, b);
                --budget;
                split = true;
            } else {
                next.emplace_back(a, b);
            }
        }
        segs = std::move(next);
        if (!split) break;
    }
    const Inside inside(dl.pts, segs, spacing);
    std::vector<std::array<size_t, 3>> tris;
    for (const auto& t : dl.tris) {
        if (!t.alive || t.v[0] < 3 || t.v[1] < 3 || t.v[2] < 3) continue;
        const V2 a = dl.pts[t.v[0]], b = dl.pts[t.v[1]], c = dl.pts[t.v[2]];
        if (orient(a, b, c) > 1e-9 && inside.contains({(a[0] + b[0] + c[0]) / 3, (a[1] + b[1] + c[1]) / 3})) tris.push_back(t.v);
    }
    if (tris.empty()) return empty;
    const std::vector<size_t> order = bandOrder(dl.pts, tris);
    std::vector<size_t> remap(dl.pts.size(), kNone);
    for (size_t k = 0; k < order.size(); ++k) remap[order[k]] = k;
    PuppetMesh m;
    m.spacing = spacing;
    m.verts.reserve(order.size());
    for (size_t i : order) m.verts.push_back(dl.pts[i]);
    m.tris.reserve(tris.size());
    for (const auto& t : tris) m.tris.push_back({static_cast<int>(remap[t[0]]), static_cast<int>(remap[t[1]]), static_cast<int>(remap[t[2]])});
    return m;
}

struct PuppetSolver::Impl {
    std::vector<std::array<double, 3>> w; // poids cotangent de l'arête en face de chaque coin
    std::vector<Bound> bound;
    std::vector<std::vector<size_t>> pinTris; // triangles dont une épingle fixe la rotation
    std::vector<bool> anchored;               // sommets des morceaux sans épingle (tenus en place)
    Csr matrix;
    std::optional<BandChol> chol;
    double pinWeight = 1;
};

PuppetSolver::~PuppetSolver() = default;
PuppetSolver::PuppetSolver(PuppetSolver&&) noexcept = default;
PuppetSolver& PuppetSolver::operator=(PuppetSolver&&) noexcept = default;

PuppetSolver::PuppetSolver(PuppetMesh mesh, const std::vector<std::array<double, 2>>& pinSrc, const std::vector<bool>& fixedRotation)
    : mesh_(std::move(mesh)), d_(std::make_unique<Impl>())
{
    const size_t nv = mesh_.verts.size();
    const auto vert = [&](int i) { return mesh_.verts[static_cast<size_t>(i)]; };
    d_->w.reserve(mesh_.tris.size());
    for (const auto& t : mesh_.tris) {
        const V2 a = vert(t[0]), b = vert(t[1]), c = vert(t[2]);
        d_->w.push_back({0.5 * cotAt(a, b, c), 0.5 * cotAt(b, c, a), 0.5 * cotAt(c, a, b)});
    }
    if (nv > 0)
        for (const auto& p : pinSrc) d_->bound.push_back(locateIn(mesh_, p));
    // Morceaux du maillage (union-recherche sur les arêtes)
    std::vector<size_t> parent(nv);
    std::iota(parent.begin(), parent.end(), 0);
    const auto find = [&](size_t i) {
        while (parent[i] != i) {
            parent[i] = parent[parent[i]];
            i = parent[i];
        }
        return i;
    };
    for (const auto& t : mesh_.tris)
        for (size_t k = 1; k < 3; ++k) {
            const size_t a = find(static_cast<size_t>(t[0])), b = find(static_cast<size_t>(t[k]));
            if (a != b) parent[a] = b;
        }
    std::vector<bool> pinnedRoot(nv, false);
    for (const Bound& b : d_->bound)
        for (size_t v : b.verts) pinnedRoot[find(v)] = true;
    d_->anchored.resize(nv);
    for (size_t v = 0; v < nv; ++v) d_->anchored[v] = !pinnedRoot[find(v)];
    // Épingles à rotation fixe : les triangles autour du sommet le plus proche de l'épingle
    d_->pinTris.resize(d_->bound.size());
    for (size_t k = 0; k < d_->bound.size(); ++k) {
        if (k >= fixedRotation.size() || !fixedRotation[k]) continue;
        const Bound& b = d_->bound[k];
        size_t v = b.verts[0];
        for (size_t c : b.verts)
            if (dist2(mesh_.verts[c], pinSrc[k]) < dist2(mesh_.verts[v], pinSrc[k])) v = c;
        for (size_t i = 0; i < mesh_.tris.size(); ++i) {
            const auto& t = mesh_.tris[i];
            if (static_cast<size_t>(t[0]) == v || static_cast<size_t>(t[1]) == v || static_cast<size_t>(t[2]) == v) d_->pinTris[k].push_back(i);
        }
    }
    std::vector<std::tuple<size_t, size_t, double>> trip;
    trip.reserve(mesh_.tris.size() * 12 + nv);
    double diagSum = 0;
    for (size_t ti = 0; ti < mesh_.tris.size(); ++ti) {
        const auto& t = mesh_.tris[ti];
        for (size_t k = 0; k < 3; ++k) {
            const size_t i = static_cast<size_t>(t[(k + 1) % 3]), j = static_cast<size_t>(t[(k + 2) % 3]);
            const double wk = d_->w[ti][k];
            trip.emplace_back(i, i, wk);
            trip.emplace_back(j, j, wk);
            trip.emplace_back(i, j, -wk);
            trip.emplace_back(j, i, -wk);
            diagSum += 2 * wk;
        }
    }
    d_->pinWeight = 1e4 * std::max(diagSum / static_cast<double>(std::max<size_t>(nv, 1)), 1.0);
    for (const Bound& b : d_->bound)
        for (size_t a = 0; a < 3; ++a)
            for (size_t c = 0; c < 3; ++c) trip.emplace_back(b.verts[a], b.verts[c], d_->pinWeight * b.bary[a] * b.bary[c]);
    for (size_t v = 0; v < nv; ++v)
        if (d_->anchored[v]) trip.emplace_back(v, v, d_->pinWeight);
    d_->matrix = Csr::fromTriplets(nv, std::move(trip));
    d_->chol = BandChol::make(d_->matrix);
}

std::vector<std::array<double, 2>> PuppetSolver::solve(const std::vector<std::array<double, 2>>& pinDst, const std::vector<std::optional<double>>& rotations,
                                                       PuppetMode mode, int iterations) const
{
    const size_t nv = mesh_.verts.size();
    std::vector<V2> v = mesh_.verts;
    if (nv == 0) return v;
    const Impl& d = *d_;
    const auto& x = mesh_.verts;
    const size_t pins = std::min(d.bound.size(), pinDst.size());
    // Étape locale : la meilleure application linéaire de chaque triangle (rotation, mise à l'échelle selon le mode)
    const auto local = [&](const std::vector<V2>& cur, PuppetMode m) {
        std::vector<std::array<double, 4>> rots(mesh_.tris.size());
        for (size_t ti = 0; ti < mesh_.tris.size(); ++ti) {
            const auto& t = mesh_.tris[ti];
            double s[4] = {0, 0, 0, 0}, norm = 0;
            for (size_t k = 0; k < 3; ++k) {
                const size_t i = static_cast<size_t>(t[(k + 1) % 3]), j = static_cast<size_t>(t[(k + 2) % 3]);
                const double wk = d.w[ti][k];
                const V2 dd{cur[i][0] - cur[j][0], cur[i][1] - cur[j][1]}, e{x[i][0] - x[j][0], x[i][1] - x[j][1]};
                s[0] += wk * dd[0] * e[0];
                s[1] += wk * dd[0] * e[1];
                s[2] += wk * dd[1] * e[0];
                s[3] += wk * dd[1] * e[1];
                norm += wk * (e[0] * e[0] + e[1] * e[1]);
            }
            const double c = s[0] + s[3], sn = s[2] - s[1];
            const double th = std::atan2(sn, c);
            double scale = m == PuppetMode::Rigid ? 1.0 : m == PuppetMode::Normal ? std::sqrt(std::hypot(c, sn) / std::max(norm, 1e-12)) : std::hypot(c, sn) / std::max(norm, 1e-12);
            if (!std::isfinite(scale) || scale <= 0) scale = 1;
            rots[ti] = {scale * std::cos(th), -scale * std::sin(th), scale * std::sin(th), scale * std::cos(th)};
        }
        for (size_t k = 0; k < d.pinTris.size() && k < rotations.size(); ++k)
            if (rotations[k]) {
                const double r = *rotations[k] * 3.14159265358979323846 / 180;
                for (size_t t : d.pinTris[k]) rots[t] = {std::cos(r), -std::sin(r), std::sin(r), std::cos(r)};
            }
        return rots;
    };
    // Étape globale : un système par axe
    const auto global = [&](const std::vector<std::array<double, 4>>& rots, std::vector<V2>& cur) {
        std::vector<double> bx(nv, 0), by(nv, 0);
        for (size_t ti = 0; ti < mesh_.tris.size(); ++ti) {
            const auto& t = mesh_.tris[ti];
            const auto& r = rots[ti];
            for (size_t k = 0; k < 3; ++k) {
                const size_t i = static_cast<size_t>(t[(k + 1) % 3]), j = static_cast<size_t>(t[(k + 2) % 3]);
                const V2 e{x[i][0] - x[j][0], x[i][1] - x[j][1]};
                const V2 re{r[0] * e[0] + r[1] * e[1], r[2] * e[0] + r[3] * e[1]};
                bx[i] += d.w[ti][k] * re[0];
                by[i] += d.w[ti][k] * re[1];
                bx[j] -= d.w[ti][k] * re[0];
                by[j] -= d.w[ti][k] * re[1];
            }
        }
        for (size_t p = 0; p < pins; ++p)
            for (size_t k = 0; k < 3; ++k) {
                bx[d.bound[p].verts[k]] += d.pinWeight * d.bound[p].bary[k] * pinDst[p][0];
                by[d.bound[p].verts[k]] += d.pinWeight * d.bound[p].bary[k] * pinDst[p][1];
            }
        for (size_t i = 0; i < nv; ++i)
            if (d.anchored[i]) {
                bx[i] += d.pinWeight * x[i][0];
                by[i] += d.pinWeight * x[i][1];
            }
        std::vector<double> sx(nv), sy(nv);
        for (size_t i = 0; i < nv; ++i) sx[i] = cur[i][0], sy[i] = cur[i][1];
        if (d.chol) {
            d.chol->solve(bx, sx);
            d.chol->solve(by, sy);
        } else {
            d.matrix.solve(bx, sx);
            d.matrix.solve(by, sy);
        }
        for (size_t i = 0; i < nv; ++i) cur[i] = {sx[i], sy[i]};
    };
    // Départ : R = I, ou, avec des épingles tournées, chaque triangle tourné de l'angle moyen des épingles tournées
    // pondéré par l'inverse de la distance (ARAP seul propage une rotation lentement)
    std::vector<std::pair<V2, double>> rotated;
    for (size_t p = 0; p < d.bound.size() && p < rotations.size(); ++p)
        if (rotations[p]) {
            V2 c{0, 0};
            for (size_t k = 0; k < 3; ++k) c = {c[0] + d.bound[p].bary[k] * x[d.bound[p].verts[k]][0], c[1] + d.bound[p].bary[k] * x[d.bound[p].verts[k]][1]};
            rotated.emplace_back(c, *rotations[p] * 3.14159265358979323846 / 180);
        }
    std::vector<std::array<double, 4>> r0(mesh_.tris.size(), {1, 0, 0, 1});
    if (!rotated.empty())
        for (size_t ti = 0; ti < mesh_.tris.size(); ++ti) {
            const auto& t = mesh_.tris[ti];
            V2 c{0, 0};
            for (int i : t) c = {c[0] + x[static_cast<size_t>(i)][0] / 3, c[1] + x[static_cast<size_t>(i)][1] / 3};
            double sw = 0, sa = 0;
            for (const auto& [p, a] : rotated) {
                const double wgt = 1.0 / (dist2(p, c) + 1);
                sw += wgt;
                sa += wgt * a;
            }
            const double a = sa / sw;
            r0[ti] = {std::cos(a), -std::sin(a), std::sin(a), std::cos(a)};
        }
    global(r0, v);
    for (int it = 0; it < iterations; ++it) global(local(v, mode), v);
    return v;
}

std::vector<int> PuppetSolver::drawOrder(const std::vector<int>& depths, const std::vector<std::array<double, 2>>& pinSrc) const
{
    std::vector<int> order(mesh_.tris.size());
    std::iota(order.begin(), order.end(), 0);
    if (pinSrc.empty() || std::all_of(depths.begin(), depths.end(), [](int v) { return v == 0; })) return order;
    std::vector<int> depth(mesh_.tris.size(), 0);
    for (size_t ti = 0; ti < mesh_.tris.size(); ++ti) {
        V2 c{0, 0};
        for (int i : mesh_.tris[ti]) c = {c[0] + mesh_.verts[static_cast<size_t>(i)][0] / 3, c[1] + mesh_.verts[static_cast<size_t>(i)][1] / 3};
        size_t k = 0;
        for (size_t p = 1; p < pinSrc.size(); ++p)
            if (dist2(pinSrc[p], c) < dist2(pinSrc[k], c)) k = p;
        depth[ti] = k < depths.size() ? depths[k] : 0;
    }
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return depth[static_cast<size_t>(a)] < depth[static_cast<size_t>(b)]; });
    return order;
}

std::vector<std::array<double, 4>> puppetVertices(const PuppetMesh& mesh, const std::vector<std::array<double, 2>>& deformed)
{
    std::vector<std::array<double, 4>> v(mesh.verts.size());
    for (size_t i = 0; i < v.size() && i < deformed.size(); ++i) v[i] = {mesh.verts[i][0], mesh.verts[i][1], deformed[i][0], deformed[i][1]};
    return v;
}

std::vector<std::array<int, 3>> puppetTriangles(const PuppetMesh& mesh, const std::vector<int>& order)
{
    std::vector<std::array<int, 3>> t;
    t.reserve(order.size());
    for (int i : order)
        if (i >= 0 && static_cast<size_t>(i) < mesh.tris.size()) t.push_back(mesh.tris[static_cast<size_t>(i)]);
    return t;
}

PuppetSolution solvePuppet(const Layer& source, const PuppetWarp& w)
{
    PuppetMesh mesh = buildPuppetMesh(source, w.density, w.expansion);
    if (mesh.tris.empty()) return {};
    std::vector<std::array<double, 2>> src, dst;
    std::vector<bool> fixed;
    std::vector<std::optional<double>> rot;
    std::vector<int> depths;
    for (const PuppetPin& p : w.pins) {
        src.push_back(p.src);
        dst.push_back(p.dst);
        fixed.push_back(p.rotate.has_value());
        rot.push_back(p.rotate);
        depths.push_back(p.depth);
    }
    const PuppetSolver solver(std::move(mesh), src, fixed);
    return {solver.mesh(), solver.solve(dst, rot, w.mode, kPuppetIterations), solver.drawOrder(depths, src)};
}

Layer puppetWarpedLayer(const Layer& source, const PuppetWarp& w, Resample method)
{
    const PuppetSolution s = solvePuppet(source, w);
    if (s.mesh.tris.empty()) return source; // une extension qui ne laisse aucun pixel : rien à déformer
    return meshWarpedLayer(source, puppetVertices(s.mesh, s.deformed), puppetTriangles(s.mesh, s.order), method);
}

void puppetWarpLayerMask(LayerMask& mask, const PuppetMesh& mesh, const std::vector<std::array<double, 2>>& deformed, const std::vector<int>& order,
                         Resample method)
{
    if (mesh.tris.empty() || deformed.size() != mesh.verts.size()) return;
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    for (const V2& p : mesh.verts) x0 = std::min(x0, p[0]), y0 = std::min(y0, p[1]), x1 = std::max(x1, p[0]), y1 = std::max(y1, p[1]);
    if (!(std::isfinite(x0) && std::isfinite(y0) && std::isfinite(x1) && std::isfinite(y1))) return;
    const Rect srcBox{static_cast<int>(std::floor(x0)) - 1, static_cast<int>(std::floor(y0)) - 1, static_cast<int>(std::ceil(x1) - std::floor(x0)) + 3,
                      static_cast<int>(std::ceil(y1) - std::floor(y0)) + 3};
    // Écart du masque à sa valeur hors masque (alpha), et couverture du maillage (un calque plein sur sa zone)
    const Layer diff = maskAsLayer(mask);
    Layer full;
    full.pixels.fillRect(srcBox, {255, 255, 255, 255});
    const auto tris = puppetTriangles(mesh, order);
    const auto still = puppetVertices(mesh, mesh.verts);
    const auto moved = puppetVertices(mesh, deformed);
    const Layer under = meshWarpedLayer(full, still, tris, Resample::Nearest); // la place que le maillage quitte
    const Layer cover = meshWarpedLayer(full, moved, tris, method);           // la place où il arrive
    Layer diffIn = diff;                                                        // l'écart sous le maillage, déplacé
    const Layer warped = meshWarpedLayer(diffIn, moved, tris, method);
    const Rect all = diff.bounds().united(under.bounds()).united(cover.bounds());
    if (all.empty()) return;
    const size_t n = static_cast<size_t>(all.w) * static_cast<size_t>(all.h);
    const auto read = [&](const Layer& l) { // l'alpha, exact en 16 et 32 bits
        std::vector<float> px(n * 4), a(n);
        readRgba(l.pixels, l.pixels.color().get(), all.translated(-l.x, -l.y), px.data());
        for (size_t i = 0; i < n; ++i) a[i] = px[i * 4 + 3];
        return a;
    };
    std::vector<float> d = read(diff);
    const std::vector<float> u = read(under), c = read(cover), wv = read(warped);
    for (size_t i = 0; i < n; ++i) {
        const float rest = d[i] * (1 - u[i]); // la place quittée prend la valeur hors masque
        const float a = std::clamp(wv[i] + rest * (1 - c[i]), 0.f, 1.f);
        d[i] = mask.outside() == 255 ? 1 - a : a;
    }
    const DocumentColor* color = mask.pixels.color().get();
    const SampleType depth = color ? color->format.sample : SampleType::U8;
    mask.pixels.clear();
    mask.x = mask.y = 0;
    writeCoverage(mask.pixels, depth, all, d.data());
}

std::function<std::pair<double, double>(double, double)> puppetPointMap(const PuppetMesh& mesh, const std::vector<std::array<double, 2>>& deformed)
{
    const auto still = [](double x, double y) { return std::pair{x, y}; };
    if (mesh.tris.empty() || deformed.size() != mesh.verts.size()) return still;
    using Linear = std::array<double, 4>; // x' = a x + b y, y' = c x + d y
    struct Data {
        std::vector<V2> from, to;
        std::vector<std::array<size_t, 3>> tris;
        std::vector<Linear> around;                 // déformation moyenne autour de chaque sommet
        std::vector<std::array<size_t, 2>> border;  // côtés d'un seul triangle
        double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300, cell = 1;
        int cols = 1, rows = 1;
        std::vector<std::vector<uint32_t>> cells;   // triangles qui touchent chaque case
    };
    const auto d = std::make_shared<Data>();
    d->from.assign(mesh.verts.begin(), mesh.verts.end());
    d->to.assign(deformed.begin(), deformed.end());
    for (size_t i = 0; i < d->from.size(); ++i) {
        const V2 p = d->from[i], q = d->to[i];
        if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(q[0]) || !std::isfinite(q[1])) return still;
        d->x0 = std::min(d->x0, p[0]), d->y0 = std::min(d->y0, p[1]), d->x1 = std::max(d->x1, p[0]), d->y1 = std::max(d->y1, p[1]);
    }
    d->around.assign(d->from.size(), {0, 0, 0, 0});
    std::vector<double> weight(d->from.size(), 0);
    std::map<std::pair<size_t, size_t>, int> sides;
    for (const auto& t : mesh.tris) {
        const std::array<size_t, 3> k{static_cast<size_t>(t[0]), static_cast<size_t>(t[1]), static_cast<size_t>(t[2])};
        const V2 a = d->from[k[0]], b = d->from[k[1]], c = d->from[k[2]], a2 = d->to[k[0]], b2 = d->to[k[1]], c2 = d->to[k[2]];
        const double ux = b[0] - a[0], uy = b[1] - a[1], vx = c[0] - a[0], vy = c[1] - a[1], det = ux * vy - uy * vx;
        if (std::abs(det) < 1e-9) continue;
        d->tris.push_back(k);
        const auto row = [&](size_t axis) {
            const double u = b2[axis] - a2[axis], v = c2[axis] - a2[axis];
            return V2{(u * vy - v * uy) / det, (v * ux - u * vx) / det};
        };
        const V2 rx = row(0), ry = row(1);
        const double w = std::abs(det);
        for (size_t i = 0; i < 3; ++i) {
            Linear& l = d->around[k[i]];
            l = {l[0] + w * rx[0], l[1] + w * rx[1], l[2] + w * ry[0], l[3] + w * ry[1]};
            weight[k[i]] += w;
            ++sides[std::minmax(k[i], k[(i + 1) % 3])];
        }
    }
    if (d->tris.empty()) return still;
    for (size_t i = 0; i < weight.size(); ++i)
        if (weight[i] > 0)
            for (double& v : d->around[i]) v /= weight[i];
    for (const auto& [side, count] : sides)
        if (count == 1) d->border.push_back({side.first, side.second});
    const double w = d->x1 - d->x0, h = d->y1 - d->y0;
    d->cell = std::max(std::sqrt(std::max(w * h, 1e-9) / static_cast<double>(d->tris.size())), std::max(w, h) / 1024);
    d->cols = static_cast<int>(w / d->cell) + 1;
    d->rows = static_cast<int>(h / d->cell) + 1;
    d->cells.resize(static_cast<size_t>(d->cols) * static_cast<size_t>(d->rows));
    const auto column = [](const Data& m, double x) { return std::clamp(static_cast<int>((x - m.x0) / m.cell), 0, m.cols - 1); };
    const auto line = [](const Data& m, double y) { return std::clamp(static_cast<int>((y - m.y0) / m.cell), 0, m.rows - 1); };
    for (size_t t = 0; t < d->tris.size(); ++t) {
        const V2 a = d->from[d->tris[t][0]], b = d->from[d->tris[t][1]], c = d->from[d->tris[t][2]];
        for (int y = line(*d, std::min({a[1], b[1], c[1]})); y <= line(*d, std::max({a[1], b[1], c[1]})); ++y)
            for (int x = column(*d, std::min({a[0], b[0], c[0]})); x <= column(*d, std::max({a[0], b[0], c[0]})); ++x)
                d->cells[static_cast<size_t>(y) * static_cast<size_t>(d->cols) + static_cast<size_t>(x)].push_back(static_cast<uint32_t>(t));
    }
    return [d = std::shared_ptr<const Data>(d), column, line](double x, double y) -> std::pair<double, double> {
        if (!std::isfinite(x) || !std::isfinite(y)) return {x, y};
        if (x >= d->x0 && x <= d->x1 && y >= d->y0 && y <= d->y1)
            for (const uint32_t t : d->cells[static_cast<size_t>(line(*d, y)) * static_cast<size_t>(d->cols) + static_cast<size_t>(column(*d, x))]) {
                const auto& k = d->tris[t];
                const V2 a = d->from[k[0]], b = d->from[k[1]], c = d->from[k[2]];
                const double det = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
                const double v = ((x - a[0]) * (c[1] - a[1]) - (y - a[1]) * (c[0] - a[0])) / det;
                const double w = ((b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0])) / det, u = 1 - v - w;
                if (std::min({u, v, w}) < -1e-9) continue;
                const V2 a2 = d->to[k[0]], b2 = d->to[k[1]], c2 = d->to[k[2]];
                return {u * a2[0] + v * b2[0] + w * c2[0], u * a2[1] + v * b2[1] + w * c2[1]};
            }
        double best = 1e300, at = 0;
        const std::array<size_t, 2>* side = nullptr;
        for (const auto& s : d->border) {
            const V2 a = d->from[s[0]], b = d->from[s[1]];
            const double ux = b[0] - a[0], uy = b[1] - a[1], len = ux * ux + uy * uy;
            const double t = len > 0 ? std::clamp(((x - a[0]) * ux + (y - a[1]) * uy) / len, 0.0, 1.0) : 0;
            if (const double dist = std::hypot(x - a[0] - t * ux, y - a[1] - t * uy); dist < best) best = dist, at = t, side = &s;
        }
        if (!side) return {x, y};
        const auto mix = [&](double a, double b) { return a + (b - a) * at; };
        const V2 a = d->from[(*side)[0]], b = d->from[(*side)[1]], a2 = d->to[(*side)[0]], b2 = d->to[(*side)[1]];
        const Linear &p = d->around[(*side)[0]], &q = d->around[(*side)[1]];
        const double dx = x - mix(a[0], b[0]), dy = y - mix(a[1], b[1]);
        return {mix(a2[0], b2[0]) + mix(p[0], q[0]) * dx + mix(p[1], q[1]) * dy, mix(a2[1], b2[1]) + mix(p[2], q[2]) * dx + mix(p[3], q[3]) * dy};
    };
}

} // namespace img

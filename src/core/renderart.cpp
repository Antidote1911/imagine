// Portage de PhotoCraft (crates/algo/src/render2.rs) : mêmes nombres, même suite aléatoire.
#include "renderart.h"

#include "layer.h"
#include "mask.h"
#include "parallel.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <mutex>
#include <numbers>
#include <queue>
#include <tuple>

namespace img::art {

namespace {

constexpr float kPi = std::numbers::pi_v<float>;
constexpr float kTau = 2 * kPi;

// ---------------------------------------------------------------- primitives

Prim capsule(Pt a, Pt b, float ra, float rb, Rgba c0, Rgba c1)
{
    Prim p;
    p.capsule = true;
    p.a = a, p.b = b, p.ra = ra, p.rb = rb, p.c0 = c0, p.c1 = c1;
    return p;
}

Prim ellipse(Pt c, float rx, float ry, float angle, Rgba c0, Rgba c1)
{
    Prim p;
    p.capsule = false;
    p.a = c, p.ra = rx, p.rb = ry, p.angle = angle, p.c0 = c0, p.c1 = c1;
    return p;
}

Prim disc(Pt c, float r, Rgba col) { return ellipse(c, r, r, 0, col, col); }
Prim withSoft(Prim p, float s)
{
    p.soft = s;
    return p;
}
Prim additive(Prim p)
{
    p.blend = PrimBlend::Add;
    return p;
}
Prim lighten(Prim p)
{
    p.blend = PrimBlend::Lighten;
    return p;
}

// La gauche, le haut, la droite et le bas de la primitive, sans le flou de son bord
std::array<float, 4> extent(const Prim& p)
{
    if (p.capsule) {
        const float r = std::max(p.ra, p.rb);
        return {std::min(p.a.first, p.b.first) - r, std::min(p.a.second, p.b.second) - r, std::max(p.a.first, p.b.first) + r, std::max(p.a.second, p.b.second) + r};
    }
    const float sn = std::sin(p.angle), cs = std::cos(p.angle);
    const float ex = std::sqrt(std::pow(p.ra * cs, 2.0f) + std::pow(p.rb * sn, 2.0f));
    const float ey = std::sqrt(std::pow(p.ra * sn, 2.0f) + std::pow(p.rb * cs, 2.0f));
    return {p.a.first - ex, p.a.second - ey, p.a.first + ex, p.a.second + ey};
}

// Rectangle des pixels que la primitive peut toucher (x0, y0, x1, y1 ; vide si non fini)
std::array<int, 4> primBounds(const Prim& p)
{
    const float s = std::max(p.soft, 1.0f) + 1;
    auto [x0, y0, x1, y1] = extent(p);
    x0 -= s, y0 -= s, x1 += s, y1 += s;
    if (!std::isfinite(x0) || !std::isfinite(y0) || !std::isfinite(x1) || !std::isfinite(y1)) return {0, 0, 0, 0};
    const auto cl = [](float v) { return static_cast<int>(std::clamp(v, -1.0e8f, 1.0e8f)); };
    return {cl(std::floor(x0)), cl(std::floor(y0)), cl(std::ceil(x1)), cl(std::ceil(y1))};
}

// Couverture (0..1) et position dans le dégradé (0..1) au centre d'un pixel
std::pair<float, float> evalPrim(const Prim& p, float x, float y)
{
    const float soft = std::max(p.soft, 1.0f);
    if (p.capsule) {
        const float dx = p.b.first - p.a.first, dy = p.b.second - p.a.second;
        const float l2 = dx * dx + dy * dy;
        const float t = l2 > 1e-9f ? std::clamp(((x - p.a.first) * dx + (y - p.a.second) * dy) / l2, 0.0f, 1.0f) : 0.0f;
        const float px = p.a.first + dx * t - x, py = p.a.second + dy * t - y;
        const float d = std::sqrt(px * px + py * py);
        const float r = p.ra + (p.rb - p.ra) * t;
        const float thin = std::clamp(2 * r, 0.0f, 1.0f); // un trait plus fin qu'un pixel pâlit au lieu de disparaître
        return {std::clamp((std::max(r, 0.5f) - d) / soft + 0.5f, 0.0f, 1.0f) * thin, t};
    }
    const float s = std::sin(p.angle), co = std::cos(p.angle);
    const float dx = x - p.a.first, dy = y - p.a.second;
    const float u = dx * co + dy * s, v = -dx * s + dy * co;
    const float rx = std::max(p.ra, 0.05f), ry = std::max(p.rb, 0.05f);
    const float e = std::sqrt(std::pow(u / rx, 2.0f) + std::pow(v / ry, 2.0f));
    const float edge = (1 - e) * std::min(rx, ry);
    const float thin = std::clamp(2 * std::min(rx, ry), 0.0f, 1.0f);
    return {std::clamp(edge / soft + 0.5f, 0.0f, 1.0f) * thin, std::min(e, 1.0f)};
}

Rgba lerp4(const Rgba& a, const Rgba& b, float t)
{
    return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t, a[3] + (b[3] - a[3]) * t};
}

// Les primitives idx, dans l'ordre, dans un tampon prémultiplié qui couvre (tx, ty, tw, th)
void rasterTile(const std::vector<Prim>& prims, const std::vector<uint32_t>& idx, const std::vector<std::array<int, 4>>& bounds, int tx, int ty, int tw,
                int th, std::vector<Rgba>& buf)
{
    buf.assign(static_cast<size_t>(tw) * static_cast<size_t>(th), Rgba{});
    for (uint32_t k : idx) {
        const Prim& p = prims[k];
        const auto& b = bounds[k];
        const int x0 = std::max(b[0], tx), y0 = std::max(b[1], ty), x1 = std::min(b[2], tx + tw), y1 = std::min(b[3], ty + th);
        for (int y = y0; y < y1; ++y) {
            Rgba* row = buf.data() + static_cast<size_t>(y - ty) * static_cast<size_t>(tw);
            for (int x = x0; x < x1; ++x) {
                const auto [cov, ct] = evalPrim(p, static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f);
                if (cov <= 0) continue;
                const Rgba c = p.c0 == p.c1 ? p.c0 : lerp4(p.c0, p.c1, ct);
                const float a = std::clamp(c[3] * cov, 0.0f, 1.0f);
                if (a <= 0) continue;
                Rgba& d = row[x - tx];
                switch (p.blend) {
                case PrimBlend::Add:
                    d[0] += c[0] * a, d[1] += c[1] * a, d[2] += c[2] * a;
                    d[3] += a * (1 - d[3]);
                    break;
                case PrimBlend::Lighten:
                    d[0] = std::max(d[0], c[0] * a), d[1] = std::max(d[1], c[1] * a), d[2] = std::max(d[2], c[2] * a);
                    d[3] = std::max(d[3], a);
                    break;
                case PrimBlend::Normal: {
                    const float q = 1 - a;
                    d[0] = c[0] * a + d[0] * q, d[1] = c[1] * a + d[1] * q, d[2] = c[2] * a + d[2] * q;
                    d[3] = a + d[3] * q;
                    break;
                }
                }
            }
        }
    }
}

// Pose la peinture (prémultipliée, flottante) sur un pixel prémultiplié 8 bits, dosée par k (sélection)
inline void over(const Rgba& s, float k, uint8_t* px)
{
    const float sa = std::clamp(s[3], 0.0f, 1.0f) * k;
    if (sa <= 0) return;
    const float inv = 1 / std::max(s[3], 1e-6f);
    const float sc[3] = {std::clamp(s[0] * inv, 0.0f, 1.0f), std::clamp(s[1] * inv, 0.0f, 1.0f), std::clamp(s[2] * inv, 0.0f, 1.0f)};
    const float q = 1 - sa;
    for (int c = 0; c < 3; ++c) px[c] = static_cast<uint8_t>(std::lround(std::clamp((sc[c] * sa + px[c] / 255.0f * q) * 255, 0.0f, 255.0f)));
    px[3] = static_cast<uint8_t>(std::lround(std::clamp((sa + px[3] / 255.0f * q) * 255, 0.0f, 255.0f)));
}

// ---------------------------------------------------------------- hasard

uint64_t splitmix64(uint64_t& state)
{
    state += 0x9E3779B97F4A7C15ull;
    uint64_t z = state;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

struct Rng {
    uint64_t s;
    static Rng make(uint32_t seed, uint64_t salt) { return {(static_cast<uint64_t>(seed) << 32) ^ (salt * 0x9E3779B97F4A7C15ull) ^ 0x2545F4914F6CDD1Dull}; }
    uint64_t next() { return splitmix64(s); }
    float f() { return static_cast<float>(next() >> 40) / static_cast<float>(1u << 24); }
    float range(float a, float b) { return a + (b - a) * f(); }
    float sym() { return f() * 2 - 1; }
};

float noise1(float x, uint64_t seed)
{
    const auto h = [seed](int64_t i) {
        Rng r{static_cast<uint64_t>(i) * 0xD6E8FEB86659FD93ull ^ seed};
        return r.sym();
    };
    const float i = std::floor(x);
    const float f = x - i;
    const auto ii = static_cast<int64_t>(i);
    const float t = f * f * (3 - 2 * f);
    return h(ii) + (h(ii + 1) - h(ii)) * t;
}

float fbm1(float x, uint64_t seed) { return (noise1(x, seed) + 0.5f * noise1(x * 2.13f + 7.1f, seed ^ 0xA5A5)) / 1.5f; }

// ---------------------------------------------------------------- lignes brisées

struct Spine {
    std::vector<Pt> pts;
    std::vector<float> cum;
    explicit Spine(std::vector<Pt> p)
        : pts(std::move(p))
    {
        cum.push_back(0);
        for (size_t i = 1; i < pts.size(); ++i)
            cum.push_back(cum.back() + std::sqrt(std::pow(pts[i].first - pts[i - 1].first, 2.0f) + std::pow(pts[i].second - pts[i - 1].second, 2.0f)));
    }
    float len() const { return cum.empty() ? 0 : cum.back(); }
    // Point et tangente unitaire à l'abscisse s
    std::pair<Pt, Pt> at(float s) const
    {
        const size_t n = pts.size();
        if (n == 0) return {{0, 0}, {1, 0}};
        if (n == 1) return {pts[0], {0, -1}};
        s = std::clamp(s, 0.0f, len());
        // Recherche dichotomique comme binary_search_by de Rust : indice exact, sinon celui d'avant
        size_t k;
        const auto it = std::lower_bound(cum.begin(), cum.end(), s);
        if (it != cum.end() && *it == s) k = std::min(static_cast<size_t>(it - cum.begin()), n - 2);
        else k = std::min(static_cast<size_t>(std::max<std::ptrdiff_t>(it - cum.begin() - 1, 0)), n - 2);
        const Pt a = pts[k], b = pts[k + 1];
        const float seg = std::max(cum[k + 1] - cum[k], 1e-6f);
        const float t = std::clamp((s - cum[k]) / seg, 0.0f, 1.0f);
        const float dx = b.first - a.first, dy = b.second - a.second;
        const float l = std::max(std::sqrt(dx * dx + dy * dy), 1e-6f);
        return {{a.first + dx * t, a.second + dy * t}, {dx / l, dy / l}};
    }
    // Les sommets à garder pour rester à tol près du tracé, les plus éloignés d'abord, most au plus (Douglas et Peucker)
    std::vector<size_t> significant(float tol, size_t most) const
    {
        std::vector<size_t> kept;
        if (pts.size() < 3) return kept;
        const auto dist = [](Pt p, Pt a, Pt b) {
            const float dx = b.first - a.first, dy = b.second - a.second, l2 = dx * dx + dy * dy;
            const float t = l2 > 1e-12f ? std::clamp(((p.first - a.first) * dx + (p.second - a.second) * dy) / l2, 0.0f, 1.0f) : 0.0f;
            return std::sqrt(std::pow(a.first + dx * t - p.first, 2.0f) + std::pow(a.second + dy * t - p.second, 2.0f));
        };
        using Far = std::tuple<float, size_t, size_t, size_t>; // distance, bornes, sommet
        const auto farthest = [&](size_t lo, size_t hi) {
            float best = 0;
            size_t at = lo;
            for (size_t k = lo + 1; k < hi; ++k)
                if (const float d = dist(pts[k], pts[lo], pts[hi]); std::isfinite(d) && d > best) best = d, at = k;
            return Far{best, lo, hi, at};
        };
        std::priority_queue<Far> heap;
        heap.push(farthest(0, pts.size() - 1));
        while (!heap.empty() && kept.size() < most) {
            const auto [d, lo, hi, k] = heap.top();
            heap.pop();
            if (d <= tol) break;
            kept.push_back(k);
            heap.push(farthest(lo, k));
            heap.push(farthest(k, hi));
        }
        std::ranges::sort(kept);
        return kept;
    }
};

// ---------------------------------------------------------------- flamme

Rgba flameColour(float t, const FlameSpec& spec)
{
    const float a = std::pow(1 - t, 0.7f) * 0.9f + 0.1f * (1 - t);
    const float k = std::clamp(t, 0.0f, 1.0f);
    if (spec.customColor) {
        const Rgba& c = spec.color;
        const float core[3] = {c[0] * 0.4f + 0.6f, c[1] * 0.4f + 0.6f, c[2] * 0.4f + 0.6f};
        const float rim[3] = {c[0] * 0.6f, c[1] * 0.6f, c[2] * 0.6f};
        Rgba out;
        if (k < 0.35f) {
            const float u = k / 0.35f;
            for (int i = 0; i < 3; ++i) out[static_cast<size_t>(i)] = core[i] + (c[static_cast<size_t>(i)] - core[i]) * u;
        } else {
            const float u = (k - 0.35f) / 0.65f;
            for (int i = 0; i < 3; ++i) out[static_cast<size_t>(i)] = c[static_cast<size_t>(i)] + (rim[i] - c[static_cast<size_t>(i)]) * u;
        }
        out[3] = a * c[3];
        return out;
    }
    static constexpr std::pair<float, std::array<float, 3>> stops[5] = {
        {0.0f, {1.0f, 0.98f, 0.85f}}, {0.2f, {1.0f, 0.86f, 0.35f}}, {0.45f, {1.0f, 0.55f, 0.08f}}, {0.75f, {0.9f, 0.25f, 0.02f}}, {1.0f, {0.6f, 0.08f, 0.0f}}};
    std::array<float, 3> rgb = stops[4].second;
    for (int i = 0; i < 4; ++i)
        if (k <= stops[i + 1].first) {
            const float u = (k - stops[i].first) / (stops[i + 1].first - stops[i].first);
            for (size_t c = 0; c < 3; ++c) rgb[c] = stops[i].second[c] + (stops[i + 1].second[c] - stops[i].second[c]) * u;
            break;
        }
    return {rgb[0], rgb[1], rgb[2], a};
}

void drawFlame(std::vector<Prim>& out, const Spine& spine, float width, const FlameSpec& spec, Rng& rng)
{
    const float len = spine.len();
    if (len < 1) return;
    const auto lines = static_cast<size_t>(std::round(std::clamp(spec.flameLines, 1.0f, 100.0f) * 0.6f + 3));
    static constexpr size_t qualitySegs[5] = {6, 10, 16, 24, 36};
    const size_t segs = std::min<size_t>(std::max(qualitySegs[std::min(spec.quality, 4u)], static_cast<size_t>(len / 12)), 160);
    float turb = std::clamp(spec.turbulent, 0.0f, 100.0f) / 100, jag = std::clamp(spec.jag, 0.0f, 100.0f) / 100;
    if (spec.style == FlameStyle::Violent) {
        turb = std::min(turb * 1.8f + 0.2f, 2.0f);
        jag = std::min(jag * 1.8f + 0.15f, 2.0f);
    } else if (spec.style == FlameStyle::Flat) {
        turb *= 0.35f;
        jag *= 0.35f;
    }
    FlameShape shape = spec.shape;
    if (spec.randomizeShapes) shape = static_cast<FlameShape>(rng.next() % 5);
    const float opacity = std::clamp(spec.opacity, 0.0f, 100.0f) / 100;
    const float half = std::max(width, 1.0f) / 2;
    const uint64_t seed = rng.next();
    // Toute la flamme ondule ; chaque ligne y ajoute son propre vacillement
    const auto sway = [&](float u) { return turb * half * 1.6f * fbm1(u * 1.7f, seed ^ 0x5A5A) * std::pow(u, 1.4f); };
    // Une lueur douce additive le long de l'axe
    for (int k = 0; k < 6; ++k) {
        const float u = static_cast<float>(k) / 6 * 0.75f + 0.05f;
        const auto [p, d] = spine.at(u * len);
        const float o = sway(u);
        const Rgba c = flameColour(u, spec);
        const float r = half * (1.25f - u) + 2;
        out.push_back(additive(withSoft(ellipse({p.first - d.second * o, p.second + d.first * o}, r, r * 1.2f, std::atan2(d.second, d.first),
                                                {c[0], c[1], c[2], 0.16f * opacity}, {c[0], c[1] * 0.6f, c[2] * 0.3f, 0}),
                                        std::max(r, 2.0f))));
    }
    const float lineR = std::clamp(half / static_cast<float>(lines) * 2.2f, 0.8f, 10.0f);
    for (size_t li = 0; li < lines; ++li) {
        const float lane = lines == 1 ? 0 : static_cast<float>(li) / static_cast<float>(lines - 1) * 2 - 1;
        const uint64_t lseed = seed ^ (static_cast<uint64_t>(li) * 0x517CC1B727220Aull);
        const float start = (std::clamp(spec.bottomAlignment, 0.0f, 100.0f) / 100) * rng.f() * 0.4f;
        // Les lignes extérieures sont plus courtes : la flamme prend sa forme de langue
        const float reach = (1 - 0.55f * std::pow(std::abs(lane), 1.5f)) * rng.range(0.7f, 1.0f);
        const float end = std::clamp(start + reach * (1 - start), start + 0.05f, 1.0f);
        const float lr = lineR * rng.range(0.6f, 1.3f);
        bool hasPrev = false;
        Pt q{};
        float rq = 0, uq = 0;
        for (size_t k = 0; k <= segs; ++k) {
            const float u = start + (end - start) * static_cast<float>(k) / static_cast<float>(segs);
            const float s = u * len;
            const auto [pp, d] = spine.at(s);
            const float nx = -d.second, ny = d.first;
            float spread = 1;
            switch (shape) {
            case FlameShape::Parallel: spread = 1 - 0.6f * u; break;
            case FlameShape::ToCenter: spread = 1 - u; break;
            case FlameShape::Spread: spread = 1 + u; break;
            case FlameShape::Oval: spread = std::sin(kPi * (0.15f + 0.85f * u)) * 1.3f; break;
            case FlameShape::Pointed: spread = (1 - u) * (1 - u); break;
            }
            const float flick = turb * half * 0.5f * fbm1(s / (len * 0.2f + 6) + static_cast<float>(li) * 0.37f, lseed) * u +
                                jag * half * 0.25f * noise1(s / 5, lseed ^ 0x77) * u;
            const float off = lane * half * spread + sway(u) + flick;
            const Pt p{pp.first + nx * off, pp.second + ny * off};
            const float r = lr * (1 - u * 0.75f);
            // Les lignes pâlissent vers leur pointe
            const float fadeT = std::clamp((u - start) / std::max(end - start, 1e-3f), 0.0f, 1.0f);
            if (hasPrev) {
                // Apparition sur le premier dixième (base douce) et disparition vers la pointe de la ligne
                const auto f = [&](Rgba c, float uu, float t) {
                    // Même peu opaques, les lignes donnent du corps à la flamme (PhotoCraft #30299)
                    const float coverage = std::clamp(opacity * c[3] * (1 - t * t * t), 0.0f, 1.0f);
                    c[3] = (1 - std::pow(1 - coverage, 12.0f)) * std::sqrt(std::clamp((uu - start) / 0.08f, 0.0f, 1.0f)) * std::sqrt(std::max(1 - uu, 0.0f));
                    return c;
                };
                out.push_back(lighten(withSoft(capsule(q, p, rq, r, f(flameColour(uq, spec), uq, fadeT), f(flameColour(u, spec), u, fadeT)), 1 + lr * 0.6f)));
            }
            hasPrev = true;
            q = p, rq = r, uq = u;
        }
    }
}

// Le tronçon du tracé long de l depuis l'abscisse s, avec les sommets qu'il croise. Un tracé ouvert s'arrête à son bout ; une boucle
// continue après son départ, 64 tours et 4096 sommets au plus
Spine pathSection(const Spine& spine, float s, float l, bool closed)
{
    constexpr size_t kMost = 4096;
    const float total = spine.len(), end = s + l;
    std::vector<Pt> pts{spine.at(s).first};
    for (int lap = 0;;) {
        const float base = static_cast<float>(lap) * total, from = lap == 0 ? s : 0, to = std::min(end - base, total);
        const auto first = std::ranges::upper_bound(spine.cum, from) - spine.cum.begin(), last = std::ranges::lower_bound(spine.cum, to) - spine.cum.begin();
        const size_t inner = last > first ? static_cast<size_t>(last - first) : 0, room = lap == 0 ? std::numeric_limits<size_t>::max() : kMost - std::min(kMost, pts.size());
        const size_t taken = inner < room ? inner : room; // au-delà, il finit au dernier sommet gardé
        pts.insert(pts.end(), spine.pts.begin() + first, spine.pts.begin() + first + static_cast<std::ptrdiff_t>(taken));
        if (inner >= room) break;
        pts.push_back(spine.at(to).first);
        ++lap;
        if (!closed || end - base <= total || lap >= 64 || pts.size() >= kMost) break;
    }
    return Spine(std::move(pts));
}

// Flamme de bougie : une goutte lisse qui s'effile le long du tracé, sans tenir compte de la longueur (PhotoCraft #30297)
void drawCandle(std::vector<Prim>& out, const Spine& path, float width, const FlameSpec& spec, Rng& rng)
{
    // Un point seul, comme sans tracé, ne donne que la base
    const Spine spine = path.len() >= 1 ? path : Spine({path.pts[0], {path.pts[0].first, path.pts[0].second - width * 3}});
    const float len = spine.len(), opacity = std::clamp(spec.opacity, 0.0f, 100.0f) / 100;
    float turb = std::clamp(spec.turbulent, 0.0f, 100.0f) / 100;
    if (spec.style == FlameStyle::Violent) turb = std::min(turb * 1.8f + 0.2f, 2.0f);
    else if (spec.style == FlameStyle::Flat) turb *= 0.35f;
    const float sway = width * 0.1f * turb, phase = rng.f() * 2 * kPi;
    // Des pas égaux, et 128 sommets du tracé au plus
    std::vector<float> corners, us;
    for (const size_t k : spine.significant(0.5f, 128))
        if (spine.cum[k] > 0.5f && spine.cum[k] < len - 0.5f) corners.push_back(spine.cum[k] / len);
    const int steps = std::clamp(static_cast<int>(std::ceil(std::min(len, 1e6f) / 6)), 8, 160);
    for (int i = 0; i <= steps; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(steps);
        if (i == 0 || i == steps || std::ranges::all_of(corners, [&](float c) { return std::abs((c - u) * len) >= 0.5f; })) us.push_back(u);
    }
    us.insert(us.end(), corners.begin(), corners.end());
    std::ranges::sort(us);
    struct Slice { Pt p; float r; Rgba c; };
    const auto sample = [&](float u) {
        const auto [p, d] = spine.at(u * len);
        const float off = sway * u * std::sin(phase + u * 4 * kPi);
        Rgba c = flameColour(u, spec);
        c[3] *= opacity;
        return Slice{{p.first - d.second * off, p.second + d.first * off}, width * 0.5f * (1 - u), c};
    };
    Slice a = sample(us[0]);
    for (size_t i = 1; i < us.size(); ++i) {
        const Slice b = sample(us[i]);
        out.push_back(lighten(withSoft(capsule(a.p, b.p, a.r, b.r, a.c, b.c), width * 0.15f)));
        a = b;
    }
}

// ---------------------------------------------------------------- arbre

enum class Leaf : uint8_t { None, Round, Oval, Needle, Heart, Blossom, Long, Frond };
enum class Habit : uint8_t { Branching, Conifer, Palm, Bamboo };

struct TreeKind {
    Habit habit;
    uint32_t levels, children;
    float spread, ratio, trunk, droop, wiggle, thick;
    Leaf leaf;
    std::array<float, 3> leafCol, bark;
    bool hasAccent;
    std::array<float, 3> accent;
};

constexpr std::array<float, 3> kBrown{0.36f, 0.25f, 0.16f}, kGreyBark{0.45f, 0.42f, 0.38f}, kGreen{0.24f, 0.52f, 0.16f}, kDarkGreen{0.12f, 0.36f, 0.14f};
constexpr std::array<float, 3> kNo{0, 0, 0};

// Les 34 arbres de base de PhotoCraft (ordre de la liste de Photoshop)
const TreeKind kTrees[kTreeTypes] = {
    {Habit::Branching, 5, 3, 38, 0.72f, 0.35f, 0.05f, 0.35f, 0.035f, Leaf::Round, kGreen, kBrown, false, kNo},
    {Habit::Branching, 5, 3, 34, 0.74f, 0.32f, 0.0f, 0.25f, 0.03f, Leaf::Heart, {0.3f, 0.55f, 0.15f}, kBrown, false, kNo},
    {Habit::Conifer, 3, 2, 70, 0.5f, 0.15f, 0.25f, 0.1f, 0.025f, Leaf::Needle, kDarkGreen, kBrown, false, kNo},
    {Habit::Palm, 1, 9, 0, 0, 0.85f, 0, 0.15f, 0.022f, Leaf::Frond, {0.25f, 0.5f, 0.18f}, {0.55f, 0.45f, 0.32f}, false, kNo},
    {Habit::Branching, 5, 2, 28, 0.75f, 0.4f, 0.1f, 0.3f, 0.02f, Leaf::Oval, {0.45f, 0.65f, 0.2f}, {0.88f, 0.86f, 0.82f}, false, kNo},
    {Habit::Branching, 5, 3, 40, 0.78f, 0.3f, 0.9f, 0.2f, 0.035f, Leaf::Long, {0.45f, 0.62f, 0.22f}, kGreyBark, false, kNo},
    {Habit::Branching, 5, 3, 42, 0.7f, 0.3f, 0.0f, 0.45f, 0.03f, Leaf::Blossom, {0.98f, 0.75f, 0.82f}, {0.3f, 0.2f, 0.17f}, false, kNo},
    {Habit::Bamboo, 1, 5, 6, 0, 1, 0, 0.05f, 0.012f, Leaf::Long, {0.35f, 0.6f, 0.2f}, {0.55f, 0.65f, 0.3f}, false, kNo},
    {Habit::Branching, 5, 3, 10, 0.8f, 0.1f, -0.1f, 0.1f, 0.02f, Leaf::Needle, kDarkGreen, kBrown, false, kNo},
    {Habit::Branching, 3, 4, 50, 0.55f, 0.65f, 0.0f, 0.3f, 0.09f, Leaf::Round, {0.35f, 0.55f, 0.2f}, {0.55f, 0.47f, 0.4f}, false, kNo},
    {Habit::Branching, 4, 3, 30, 0.72f, 0.35f, 0.0f, 0.2f, 0.025f, Leaf::Heart, {0.75f, 0.75f, 0.2f}, kGreyBark, false, kNo},
    {Habit::Conifer, 3, 2, 80, 0.45f, 0.1f, 0.45f, 0.08f, 0.025f, Leaf::Needle, {0.1f, 0.3f, 0.2f}, kBrown, false, kNo},
    {Habit::Branching, 6, 2, 34, 0.74f, 0.3f, 0.05f, 0.35f, 0.03f, Leaf::None, kGreen, {0.3f, 0.25f, 0.22f}, false, kNo},
    {Habit::Branching, 5, 3, 46, 0.68f, 0.3f, 0.1f, 0.4f, 0.03f, Leaf::Round, kGreen, kBrown, true, {0.85f, 0.1f, 0.1f}},
    {Habit::Branching, 4, 3, 55, 0.75f, 0.45f, -0.25f, 0.25f, 0.03f, Leaf::Round, {0.35f, 0.5f, 0.18f}, kBrown, false, kNo},
    {Habit::Branching, 5, 3, 12, 0.8f, 0.15f, -0.15f, 0.1f, 0.025f, Leaf::Oval, {0.3f, 0.55f, 0.15f}, kGreyBark, false, kNo},
    {Habit::Branching, 5, 2, 24, 0.8f, 0.3f, 0.15f, 0.25f, 0.032f, Leaf::Oval, kGreen, kBrown, false, kNo},
    {Habit::Branching, 4, 3, 40, 0.7f, 0.3f, 0.0f, 0.3f, 0.03f, Leaf::Blossom, {0.98f, 0.9f, 0.92f}, {0.35f, 0.28f, 0.25f}, true, {0.85f, 0.5f, 0.65f}},
    {Habit::Palm, 1, 7, 0, 0, 0.6f, 0, 0.05f, 0.04f, Leaf::Frond, {0.45f, 0.7f, 0.2f}, {0.5f, 0.6f, 0.3f}, false, kNo},
    {Habit::Branching, 4, 3, 60, 0.6f, 0.45f, 0.2f, 0.7f, 0.05f, Leaf::Round, kDarkGreen, {0.4f, 0.3f, 0.22f}, false, kNo},
    {Habit::Branching, 5, 3, 44, 0.72f, 0.3f, 0.0f, 0.35f, 0.03f, Leaf::Blossom, {0.6f, 0.45f, 0.85f}, kBrown, false, kNo},
    {Habit::Branching, 5, 3, 34, 0.74f, 0.32f, 0.0f, 0.25f, 0.03f, Leaf::Heart, {0.85f, 0.3f, 0.1f}, kBrown, false, kNo},
    {Habit::Branching, 5, 3, 36, 0.72f, 0.33f, 0.05f, 0.3f, 0.03f, Leaf::Round, {0.9f, 0.7f, 0.15f}, kBrown, false, kNo},
    {Habit::Branching, 4, 3, 48, 0.68f, 0.35f, 0.1f, 0.6f, 0.04f, Leaf::Long, {0.5f, 0.58f, 0.42f}, kGreyBark, true, {0.25f, 0.28f, 0.12f}},
    {Habit::Conifer, 3, 2, 75, 0.5f, 0.12f, 0.15f, 0.05f, 0.025f, Leaf::Needle, {0.12f, 0.38f, 0.22f}, kBrown, false, kNo},
    {Habit::Conifer, 3, 3, 88, 0.6f, 0.2f, 0.0f, 0.15f, 0.03f, Leaf::Needle, {0.2f, 0.4f, 0.25f}, kBrown, false, kNo},
    {Habit::Branching, 4, 3, 45, 0.68f, 0.3f, 0.05f, 0.35f, 0.03f, Leaf::Oval, kDarkGreen, kBrown, true, {0.98f, 0.88f, 0.15f}},
    {Habit::Branching, 5, 3, 45, 0.72f, 0.3f, 0.7f, 0.3f, 0.03f, Leaf::Blossom, {0.7f, 0.55f, 0.9f}, {0.35f, 0.3f, 0.27f}, false, kNo},
    {Habit::Branching, 3, 2, 30, 0.7f, 0.45f, 0.0f, 0.2f, 0.015f, Leaf::Oval, {0.4f, 0.7f, 0.2f}, {0.45f, 0.35f, 0.22f}, false, kNo},
    {Habit::Branching, 5, 2, 45, 0.68f, 0.4f, 0.1f, 0.8f, 0.035f, Leaf::None, kGreen, {0.32f, 0.29f, 0.26f}, false, kNo},
    {Habit::Palm, 1, 11, 0, 0, 0.88f, 0, 0.35f, 0.018f, Leaf::Frond, {0.3f, 0.55f, 0.15f}, {0.6f, 0.5f, 0.36f}, true, {0.4f, 0.3f, 0.15f}},
    {Habit::Branching, 4, 4, 55, 0.7f, 0.05f, 0.0f, 0.35f, 0.02f, Leaf::Round, kGreen, kBrown, false, kNo},
    {Habit::Branching, 5, 2, 48, 0.7f, 0.3f, 0.1f, 0.6f, 0.03f, Leaf::Blossom, {0.95f, 0.6f, 0.7f}, {0.25f, 0.18f, 0.15f}, false, kNo},
    {Habit::Branching, 4, 3, 70, 0.65f, 0.35f, 0.2f, 0.5f, 0.035f, Leaf::Needle, {0.15f, 0.4f, 0.2f}, {0.35f, 0.27f, 0.2f}, false, kNo},
};

Rgba shade(const std::array<float, 3>& c, float k)
{
    return {std::clamp(c[0] * k, 0.0f, 1.0f), std::clamp(c[1] * k, 0.0f, 1.0f), std::clamp(c[2] * k, 0.0f, 1.0f), 1};
}
Rgba shade(const Rgba& c, float k) { return shade(std::array<float, 3>{c[0], c[1], c[2]}, k); }

struct TreeCtx {
    const TreeKind& kind;
    const TreeSpec& spec;
    Rng rng;
    std::vector<Prim> branches;
    std::vector<std::pair<float, Prim>> leaves;
    std::array<float, 3> bark, leaf;
    Pt light, centre;
    float leafPx;

    // Clarté d'une feuille en p (le côté éclairé de la couronne plus clair)
    float lightAt(Pt p)
    {
        if (spec.flatShading) return 1;
        const float dx = p.first - centre.first, dy = p.second - centre.second;
        const float l = std::max(std::sqrt(dx * dx + dy * dy), 1.0f);
        return 0.78f + 0.32f * ((dx * light.first + dy * light.second) / l) + 0.12f * rng.sym();
    }

    void addLeaf(Pt p, float dir)
    {
        const float s = leafPx * rng.range(0.7f, 1.2f);
        const float ang = dir + rng.sym() * 1.2f;
        const float k = lightAt(p);
        const auto& col = leaf;
        Prim prim;
        switch (kind.leaf) {
        case Leaf::None: return;
        case Leaf::Round: prim = ellipse(p, s, s * 0.85f, ang, shade(col, k * 1.1f), shade(col, k * 0.8f)); break;
        case Leaf::Oval: prim = ellipse(p, s * 1.2f, s * 0.55f, ang, shade(col, k * 1.1f), shade(col, k * 0.8f)); break;
        case Leaf::Long: prim = ellipse(p, s * 1.6f, s * 0.28f, ang, shade(col, k * 1.1f), shade(col, k * 0.8f)); break;
        case Leaf::Heart: prim = ellipse(p, s * 0.9f, s * 1.1f, ang, shade(col, k * 1.1f), shade(col, k * 0.75f)); break;
        case Leaf::Needle: {
            // Une touffe d'aiguilles en éventail depuis le rameau
            constexpr int n = 7;
            for (int j = 0; j < n; ++j) {
                const float a = ang + (static_cast<float>(j) / (n - 1) - 0.5f) * 2.4f + rng.sym() * 0.15f;
                const float l = s * rng.range(1.1f, 1.7f);
                const Pt q{p.first + std::cos(a) * l, p.second + std::sin(a) * l};
                const float kk = k + 0.1f * rng.sym();
                leaves.emplace_back(kk, capsule(p, q, std::max(s * 0.1f, 0.45f), std::max(s * 0.05f, 0.3f), shade(col, kk * 0.85f), shade(col, kk * 1.1f)));
            }
            return;
        }
        case Leaf::Blossom: prim = ellipse(p, s * 0.75f, s * 0.75f, 0, shade(col, k * 1.08f), shade(col, k * 0.85f)); break;
        case Leaf::Frond: prim = ellipse(p, s * 1.6f, s * 0.3f, ang, shade(col, k), shade(col, k * 0.8f)); break;
        }
        const float order = k + rng.f() * 0.05f;
        leaves.emplace_back(order, prim);
        if (kind.hasAccent && rng.f() < 0.12f) {
            const Pt q{p.first + rng.sym() * s, p.second + rng.sym() * s};
            const float r = std::max(s * 0.45f, 1.0f);
            leaves.emplace_back(k + 1, ellipse(q, r, r, 0, shade(kind.accent, k * 1.15f), shade(kind.accent, k * 0.75f)));
        }
    }

    // Une branche courbe depuis p dans la direction ang (radians, 0 : à droite, y vers le bas) ; rend son bout et sa
    // direction finale
    std::pair<Pt, float> limb(Pt p, float ang, float len, float r0, float r1, float depth01)
    {
        const size_t segs = std::clamp<size_t>(static_cast<size_t>(len / 6), 2, 10);
        Pt q = p;
        float a = ang;
        const float droop = kind.droop * depth01;
        const Rgba col0 = shade(bark, 0.9f + 0.2f * depth01);
        for (size_t k = 0; k < segs; ++k) {
            const float t0 = static_cast<float>(k) / static_cast<float>(segs), t1 = static_cast<float>(k + 1) / static_cast<float>(segs);
            a += kind.wiggle * rng.sym() * 0.25f;
            // La pesanteur tire la direction vers le bas (π/2)
            const float down = kPi / 2;
            const float diff = std::atan2(std::sin(down - a), std::cos(down - a));
            a += diff * droop * 0.12f;
            const float step = len / static_cast<float>(segs);
            const Pt nq{q.first + std::cos(a) * step, q.second + std::sin(a) * step};
            const float ra = r0 + (r1 - r0) * t0, rb = r0 + (r1 - r0) * t1;
            branches.push_back(capsule(q, nq, ra, rb, col0, col0));
            if (depth01 > 0.99f && kind.leaf != Leaf::None && k > 0 && rng.f() < std::clamp(spec.leavesAmount, 0.0f, 100.0f) / 100 * 0.9f) addLeaf(nq, a);
            q = nq;
        }
        return {q, a};
    }

    void branch(Pt p, float ang, float len, float r, uint32_t level)
    {
        const uint32_t levels = kind.levels;
        const float depth01 = static_cast<float>(level) / static_cast<float>(std::max(levels, 1u));
        const float rEnd = r * 0.62f;
        const auto [end, a] = limb(p, ang, len, r, rEnd, depth01);
        if (level >= levels) {
            const float amount = std::clamp(spec.leavesAmount, 0.0f, 100.0f) / 100;
            if (kind.leaf != Leaf::None) {
                const auto n = static_cast<size_t>(std::round(amount * 9));
                for (size_t i = 0; i < n; ++i) {
                    const float d = len * 0.5f * rng.f();
                    const float th = rng.f() * kTau;
                    addLeaf({end.first + std::cos(th) * d, end.second + std::sin(th) * d}, a);
                }
            }
            return;
        }
        const float spread = kind.spread * kPi / 180;
        const uint32_t n = kind.children;
        for (uint32_t c = 0; c < n; ++c) {
            const float side = n == 1 ? 0 : static_cast<float>(c) / static_cast<float>(n - 1) * 2 - 1;
            const float ca = a + side * spread + rng.sym() * spread * 0.35f;
            const float cl = len * kind.ratio * rng.range(0.8f, 1.1f);
            const float cr = rEnd * rng.range(0.75f, 0.95f);
            branch(end, ca, cl, cr, level + 1);
        }
    }
};

// ---------------------------------------------------------------- cadre photo

enum Style : uint8_t { VineWithFlowers, VineWithLeaves, Ivy, Roses, Daisies, Berries, Bamboo, Waves, Zigzag, Dots, Rope, Scallops, DoubleLine, Snowflakes, Stars, Hearts };

// Le rectangle du cadre parcouru par abscisse (sens horaire depuis le coin haut gauche)
struct Border {
    float x0, y0, w, h;
    float len() const { return 2 * (w + h); }
    // Point, tangente unitaire et normale vers l'intérieur à l'abscisse s
    std::array<Pt, 3> at(float s) const
    {
        const float L = len();
        s = std::fmod(s, L);
        if (s < 0) s += L;
        if (s < w) return {Pt{x0 + s, y0}, Pt{1, 0}, Pt{0, 1}};
        if (s < w + h) return {Pt{x0 + w, y0 + s - w}, Pt{0, 1}, Pt{-1, 0}};
        if (s < 2 * w + h) return {Pt{x0 + w - (s - w - h), y0 + h}, Pt{-1, 0}, Pt{0, -1}};
        return {Pt{x0, y0 + h - (s - 2 * w - h)}, Pt{0, -1}, Pt{1, 0}};
    }
};

void flower(std::vector<Prim>& out, Pt c, float r, int petals, Rgba petal, Rgba centre, float rot)
{
    for (int k = 0; k < petals; ++k) {
        const float a = rot + static_cast<float>(k) / static_cast<float>(petals) * kTau;
        const Pt p{c.first + std::cos(a) * r * 0.55f, c.second + std::sin(a) * r * 0.55f};
        out.push_back(ellipse(p, r * 0.5f, r * 0.26f, a, petal, shade(petal, 0.8f)));
    }
    out.push_back(ellipse(c, r * 0.28f, r * 0.28f, 0, centre, shade(centre, 0.75f)));
}

void leafPrim(std::vector<Prim>& out, Pt p, float ang, float len, Rgba col)
{
    const Pt c{p.first + std::cos(ang) * len * 0.5f, p.second + std::sin(ang) * len * 0.5f};
    out.push_back(ellipse(c, len * 0.5f, len * 0.22f, ang, shade(col, 1.12f), shade(col, 0.8f)));
}

void star(std::vector<Prim>& out, Pt c, float r, int points, Rgba col, float rot)
{
    for (int k = 0; k < points; ++k) {
        const float a = rot + static_cast<float>(k) / static_cast<float>(points) * kTau;
        out.push_back(capsule(c, {c.first + std::cos(a) * r, c.second + std::sin(a) * r}, r * 0.28f, 0.4f, col, col));
    }
}

constexpr Rgba kFrameWhite{1, 1, 1, 1}, kFrameYellow{0.98f, 0.82f, 0.2f, 1};

float waveOff(float s, float amp, float wl) { return amp * std::sin(s / wl * kTau); }

float fract(float x) { return x - std::trunc(x); }

struct FrameLayout {
    Border b;
    float unit, thick, spacing, total;
    size_t count;
    float step;
    size_t lines;
    Rgba vine, fl, lf;
    Style style;

    FrameLayout(const FrameSpec& spec, Rect canvas)
    {
        const float shortSide = std::max(static_cast<float>(std::min(canvas.w, canvas.h)), 8.0f);
        const float margin = shortSide * std::clamp(spec.margin, 0.0f, 30.0f) / 100;
        unit = shortSide * (0.008f + std::clamp(spec.size, 1.0f, 100.0f) / 100 * 0.05f);
        thick = std::max(unit * 0.04f + shortSide * 0.00012f * std::clamp(spec.thickness, 1.0f, 100.0f), 0.6f);
        spacing = unit * (4 - 3.2f * std::clamp(spec.arrangement, 1.0f, 100.0f) / 100);
        const float inset = margin + unit;
        b = {static_cast<float>(canvas.x) + inset, static_cast<float>(canvas.y) + inset, std::max(static_cast<float>(canvas.w) - 2 * inset, 1.0f),
             std::max(static_cast<float>(canvas.h) - 2 * inset, 1.0f)};
        total = b.len();
        count = static_cast<size_t>(std::max(std::round(total / spacing), 4.0f));
        step = total / static_cast<float>(count);
        lines = std::clamp<uint32_t>(spec.lines, 1, 5);
        vine = spec.vineColor, fl = spec.flowerColor, lf = spec.leafColor;
        style = static_cast<Style>(std::clamp<uint32_t>(spec.frame, 1, kFrameStyles) - 1);
    }

    void vinePath(std::vector<Prim>& out, float amp, float wl, Rgba col, float r) const
    {
        const auto n = static_cast<size_t>(std::max(std::ceil(total / 3), 8.0f));
        bool hasPrev = false;
        Pt prev{};
        for (size_t k = 0; k <= n; ++k) {
            const float s = static_cast<float>(k) / static_cast<float>(n) * total;
            const auto [p, t, nn] = b.at(s);
            const float o = waveOff(s, amp, wl);
            const Pt q{p.first + nn.first * o, p.second + nn.second * o};
            if (hasPrev) out.push_back(capsule(prev, q, r, r, col, col));
            prev = q, hasPrev = true;
        }
    }

    void vineStyles(std::vector<Prim>& out, Rng& rng) const
    {
        const float amp = unit * 0.5f, wl = step * 2;
        vinePath(out, amp, wl, vine, thick);
        for (size_t k = 0; k < count; ++k) {
            const float s = static_cast<float>(k) * step + step * 0.5f;
            const auto [p, t, nn] = b.at(s);
            const float o = waveOff(s, amp, wl);
            const Pt q{p.first + nn.first * o, p.second + nn.second * o};
            const float side = k % 2 == 0 ? 1.0f : -1.0f;
            const float ta = std::atan2(t.second, t.first);
            const float la = ta + side * 0.9f + rng.sym() * 0.3f;
            const float ll = unit * rng.range(0.9f, 1.2f);
            switch (style) {
            case VineWithFlowers:
                leafPrim(out, q, la, ll, lf);
                if (k % 2 == 0) {
                    const Pt c{q.first + nn.first * unit * 0.7f * side, q.second + nn.second * unit * 0.7f * side};
                    flower(out, c, unit * 0.65f, 5, fl, kFrameYellow, rng.f() * 6.3f);
                }
                break;
            case VineWithLeaves:
                leafPrim(out, q, la, ll, lf);
                leafPrim(out, q, ta - side * 0.9f, ll * 0.8f, lf);
                break;
            case Ivy:
                for (int j = 0; j < 3; ++j) leafPrim(out, q, la + (static_cast<float>(j) - 1) * 0.7f, ll * 0.75f, shade(lf, 0.75f + 0.15f * static_cast<float>(j)));
                break;
            case Roses:
                leafPrim(out, q, la, ll, lf);
                if (k % 3 == 0) {
                    const float r = unit * 0.7f;
                    const float fs[4] = {1.0f, 0.75f, 0.5f, 0.28f};
                    for (int j = 0; j < 4; ++j) {
                        const Rgba c = shade(fl, 0.75f + 0.1f * static_cast<float>(j));
                        out.push_back(ellipse(q, r * fs[j], r * fs[j] * 0.9f, rng.f() * 3, c, shade(fl, 0.55f)));
                    }
                }
                break;
            case Daisies:
                leafPrim(out, q, la, ll * 0.8f, lf);
                if (k % 2 == 1) flower(out, q, unit * 0.6f, 12, kFrameWhite, kFrameYellow, rng.f());
                break;
            default: // baies
                leafPrim(out, q, la, ll, lf);
                for (int j = 0; j < 3; ++j) {
                    const Pt c{q.first + rng.sym() * unit * 0.4f, q.second + rng.sym() * unit * 0.4f};
                    out.push_back(ellipse(c, unit * 0.2f, unit * 0.2f, 0, shade(fl, 1.2f), shade(fl, 0.6f)));
                }
                break;
            }
        }
    }

    // Bambou : des cannes à nœuds le long de chaque bord, avec quelques feuilles
    void bamboo(std::vector<Prim>& out, Rng& rng) const
    {
        for (int edge = 0; edge < 4; ++edge) {
            float s0, l;
            switch (edge) {
            case 0: s0 = 0, l = b.w; break;
            case 1: s0 = b.w, l = b.h; break;
            case 2: s0 = b.w + b.h, l = b.w; break;
            default: s0 = 2 * b.w + b.h, l = b.h; break;
            }
            const Pt a = b.at(s0 + 0.01f)[0], z = b.at(s0 + l - 0.01f)[0];
            const auto joints = static_cast<size_t>(std::max(std::round(l / (spacing * 2)), 1.0f));
            for (size_t j = 0; j < joints; ++j) {
                const float f0 = static_cast<float>(j) / static_cast<float>(joints), f1 = static_cast<float>(j + 1) / static_cast<float>(joints);
                const Pt p0{a.first + (z.first - a.first) * f0, a.second + (z.second - a.second) * f0};
                const Pt p1{a.first + (z.first - a.first) * f1, a.second + (z.second - a.second) * f1};
                out.push_back(capsule(p0, p1, unit * 0.35f, unit * 0.35f, vine, shade(vine, 0.8f)));
                out.push_back(disc(p1, unit * 0.4f, shade(vine, 0.7f)));
            }
            for (size_t j = 0; j < std::max<size_t>(joints / 2, 1); ++j) {
                const float f = rng.f();
                const Pt p{a.first + (z.first - a.first) * f, a.second + (z.second - a.second) * f};
                leafPrim(out, p, rng.f() * 6.3f, unit * 1.4f, lf);
            }
        }
    }

    void innerRule(std::vector<Prim>& out, float off) const
    {
        const float in = unit * 0.6f + off;
        const Border inner{b.x0 + in, b.y0 + in, b.w - 2 * in, b.h - 2 * in};
        const float starts[4] = {0, inner.w, inner.w + inner.h, 2 * inner.w + inner.h};
        const float ends[4] = {inner.w, inner.w + inner.h, 2 * inner.w + inner.h, inner.len() - 0.001f};
        for (int e = 0; e < 4; ++e) out.push_back(capsule(inner.at(starts[e])[0], inner.at(ends[e])[0], thick * 0.6f, thick * 0.6f, vine, vine));
    }

    // Filets continus : vagues, zigzag, double filet, corde
    void ruleStyles(std::vector<Prim>& out) const
    {
        for (size_t li = 0; li < lines; ++li) {
            const float off = (static_cast<float>(li) - static_cast<float>(lines - 1) / 2) * thick * 4;
            const auto n = static_cast<size_t>(std::max(std::ceil(total / 2), 8.0f));
            bool hasPrev = false;
            Pt prev{};
            for (size_t k = 0; k <= n; ++k) {
                const float s = static_cast<float>(k) / static_cast<float>(n) * total;
                const auto [p, t, nn] = b.at(s);
                float o = off;
                if (style == Waves) o += waveOff(s + static_cast<float>(li) * step * 0.25f, unit * 0.4f, step);
                else if (style == Zigzag) o += unit * 0.4f * (4 * std::abs(fract(s / step) - 0.5f) - 1);
                const Pt q{p.first + nn.first * o, p.second + nn.second * o};
                if (style == Rope) {
                    if (k % 2 == 0)
                        out.push_back(ellipse(q, unit * 0.45f, unit * 0.2f, std::atan2(t.second, t.first) + 0.7f, shade(vine, 1.1f), shade(vine, 0.65f)));
                } else if (hasPrev) {
                    out.push_back(capsule(prev, q, thick, thick, vine, vine));
                }
                prev = q, hasPrev = true;
            }
            if (style == DoubleLine) innerRule(out, off);
        }
        if (style == DoubleLine) {
            const float corners[4] = {0, b.w, b.w + b.h, 2 * b.w + b.h};
            for (float c : corners) out.push_back(ellipse(b.at(c)[0], unit * 0.45f, unit * 0.45f, kPi / 4, fl, fl));
        }
    }

    void scallop(std::vector<Prim>& out, float s, Pt p, Pt t, Pt nn) const
    {
        const Pt c0 = b.at(s - step * 0.5f)[0];
        const Pt mid{(c0.first + p.first) / 2, (c0.second + p.second) / 2};
        constexpr int n = 8;
        const float r = step * 0.5f;
        const auto pt = [&](float a) {
            return Pt{mid.first - t.first * r * std::cos(a) - nn.first * r * std::sin(a), mid.second - t.second * r * std::cos(a) - nn.second * r * std::sin(a)};
        };
        for (int j = 0; j < n; ++j) {
            const float a0 = kPi * static_cast<float>(j) / n, a1 = kPi * static_cast<float>(j + 1) / n;
            out.push_back(capsule(pt(a0), pt(a1), thick, thick, vine, vine));
        }
    }

    void snowflake(std::vector<Prim>& out, Pt p, float ta) const
    {
        const float r = unit * 0.6f;
        const Rgba c{0.85f, 0.92f, 1.0f, 1.0f};
        for (int j = 0; j < 6; ++j) {
            const float a = ta + static_cast<float>(j) * kPi / 3;
            const Pt e{p.first + std::cos(a) * r, p.second + std::sin(a) * r};
            out.push_back(capsule(p, e, std::max(thick * 0.6f, 0.6f), std::max(thick * 0.4f, 0.5f), c, c));
            const Pt m{p.first + std::cos(a) * r * 0.6f, p.second + std::sin(a) * r * 0.6f};
            for (float sd : {-0.7f, 0.7f}) {
                const Pt b2{m.first + std::cos(a + sd) * r * 0.3f, m.second + std::sin(a + sd) * r * 0.3f};
                out.push_back(capsule(m, b2, std::max(thick * 0.4f, 0.5f), 0.4f, c, c));
            }
        }
    }

    // Cœur : deux lobes et une pointe vers l'intérieur
    void heart(std::vector<Prim>& out, Pt p, Pt t, Pt nn) const
    {
        const float r = unit * 0.3f;
        const Pt l{p.first - t.first * r * 0.8f - nn.first * r * 0.3f, p.second - t.second * r * 0.8f - nn.second * r * 0.3f};
        const Pt rr{p.first + t.first * r * 0.8f - nn.first * r * 0.3f, p.second + t.second * r * 0.8f - nn.second * r * 0.3f};
        const Pt tip{p.first + nn.first * r * 1.6f, p.second + nn.second * r * 1.6f};
        out.push_back(capsule(l, tip, r, 0.6f, fl, fl));
        out.push_back(capsule(rr, tip, r, 0.6f, fl, fl));
    }

    // Motifs espacés : points, festons, flocons, étoiles, cœurs
    void motifStyles(std::vector<Prim>& out) const
    {
        for (size_t k = 0; k < count; ++k) {
            const float s = static_cast<float>(k) * step;
            const auto [p, t, nn] = b.at(s);
            const float ta = std::atan2(t.second, t.first);
            switch (style) {
            case Dots: {
                const float r = unit * (k % 2 == 0 ? 0.4f : 0.22f);
                out.push_back(ellipse(p, r, r, 0, shade(fl, 1.15f), shade(fl, 0.75f)));
                break;
            }
            case Scallops: scallop(out, s, p, t, nn); break;
            case Snowflakes: snowflake(out, p, ta); break;
            case Stars: star(out, p, unit * 0.55f, 5, k % 2 == 0 ? kFrameYellow : fl, ta - kPi / 2); break;
            default: heart(out, p, t, nn); break;
            }
        }
    }

    // Estomper : les ornements qui avancent vers l'intérieur pâlissent
    void applyFade(std::vector<Prim>& out, float fade, Rect canvas) const
    {
        const float cx = static_cast<float>(canvas.x) + static_cast<float>(canvas.w) / 2, cy = static_cast<float>(canvas.y) + static_cast<float>(canvas.h) / 2;
        for (Prim& p : out) {
            const Pt c = p.a;
            const float edge = std::clamp(std::max(std::abs(c.first - cx) / (b.w / 2), std::abs(c.second - cy) / (b.h / 2)), 0.0f, 1.0f);
            const float k = std::clamp(1 - fade * (1 - edge) * 8, 0.0f, 1.0f);
            p.c0[3] *= k;
            p.c1[3] *= k;
        }
    }
};

} // namespace

// ---------------------------------------------------------------- interface

std::vector<Prim> flame(const FlameSpec& spec, const Polylines& paths)
{
    std::vector<Prim> out;
    Rng rng = Rng::make(spec.seed, 0xF1A3);
    const float length = std::clamp(spec.length, 1.0f, 1000.0f), width = std::clamp(spec.width, 1.0f, 1000.0f), interval = std::clamp(spec.interval, 1.0f, 1000.0f);
    const auto pickLen = [&](float var) {
        if (spec.randomizeLength || var > 0) return length * rng.range(1 - std::max(var, 0.4f), 1 + std::max(var, 0.4f) * 0.5f);
        return length;
    };
    for (const auto& path : paths) {
        if (path.empty()) continue;
        const Spine spine(path);
        const float total = spine.len();
        if (spec.type == FlameType::OneAlongPath && path.size() >= 2 && total >= 1) {
            drawFlame(out, spine, width, spec, rng);
        } else if (spec.type == FlameType::CandleLight) {
            drawCandle(out, spine, width, spec, rng);
        } else if (spec.type == FlameType::OneAlongPath) {
            // Un point seul : une goutte courte qui monte tout droit depuis le début
            const Pt base = path[0];
            const float h = std::min(length, 400.0f);
            const Spine candle({base, {base.first, base.second - h}});
            FlameSpec c = spec;
            c.shape = FlameShape::Oval;
            c.turbulent = spec.turbulent * 0.3f;
            c.jag = spec.jag * 0.2f;
            drawFlame(out, candle, std::max(width * 0.6f, 4.0f), c, rng);
            const Rgba core = flameColour(0.05f, spec);
            out.push_back(additive(withSoft(ellipse({base.first, base.second - h * 0.28f}, std::max(width * 0.12f, 1.5f), h * 0.22f, 0,
                                                    {core[0], core[1], core[2], 0.9f * std::clamp(spec.opacity, 0.0f, 100.0f) / 100}, {core[0], core[1], core[2], 0}),
                                            2)));
        } else {
            const bool closed = path.size() > 2 && std::abs(path.front().first - path.back().first) < 1 && std::abs(path.front().second - path.back().second) < 1;
            size_t count;
            if (spec.adjustIntervalForLoops && closed) {
                const float c = std::round(total / interval);
                count = std::isfinite(c) && c > 1 ? std::min<size_t>(static_cast<size_t>(c), 2048) : 1;
            } else {
                const float c = std::floor(total / interval);
                count = std::isfinite(c) && c >= 0 ? std::min<size_t>(static_cast<size_t>(c) + 1, 2048) : 1;
            }
            const float step = spec.adjustIntervalForLoops && closed ? total / static_cast<float>(count) : interval;
            // Une boucle répète exactement son premier point : la flamme qui suit le tracé y continue
            const bool wraps = path.size() > 2 && path.front() == path.back(), follows = spec.type == FlameType::MultipleAlongPath && total >= 1;
            for (size_t k = 0; k < count; ++k) {
                if (out.size() >= 65536) break;
                const float s = static_cast<float>(k) * step;
                if (wraps && follows && k > 0 && total - s < 0.5f * std::min(step, 1.0f)) continue; // le départ, une seconde fois
                const auto [p, d] = spine.at(s);
                const float l = pickLen(spec.type == FlameType::MultipleVariousLength ? 0.7f : 0.0f);
                if (follows) { // elle suit les virages au lieu de filer tout droit (PhotoCraft #30290)
                    drawFlame(out, pathSection(spine, s, l, wraps), width, spec, rng);
                    continue;
                }
                Pt dir;
                if (spec.type == FlameType::MultipleOneDirection) {
                    const float a = spec.angle * kPi / 180;
                    dir = {std::sin(a), -std::cos(a)};
                } else {
                    dir = {d.second, -d.first}; // à gauche de la direction du tracé (vers le haut pour un tracé de gauche à droite)
                }
                const Spine fl({p, {p.first + dir.first * l, p.second + dir.second * l}});
                drawFlame(out, fl, width, spec, rng);
            }
        }
    }
    return out;
}

std::vector<Pt> defaultFlamePath(Rect canvas)
{
    std::vector<Pt> out;
    const float w = static_cast<float>(canvas.w), h = static_cast<float>(canvas.h);
    for (int k = 0; k <= 32; ++k) {
        const float t = static_cast<float>(k) / 32;
        out.emplace_back(static_cast<float>(canvas.x) + w * (0.15f + 0.7f * t), static_cast<float>(canvas.y) + h * (0.8f - 0.08f * std::sin(kPi * t)));
    }
    return out;
}

// Met le plus grand côté de l'arbre à side pixels et le pose sur foot : la couronne de certains types est plus large que haute,
// et leurs branches descendent parfois sous le pied (PhotoCraft #32287)
static void stand(std::vector<Prim>& tree, Pt foot, float side)
{
    float x0 = std::numeric_limits<float>::max(), y0 = x0, x1 = -x0, y1 = -x0;
    for (const Prim& p : tree) {
        const auto [left, top, right, bottom] = extent(p);
        x0 = std::min(x0, left), y0 = std::min(y0, top), x1 = std::max(x1, right), y1 = std::max(y1, bottom);
    }
    const float k = side / std::max(x1 - x0, y1 - y0);
    if (tree.empty() || !std::isfinite(k)) return;
    const float cx = (x0 + x1) / 2, cy = y1;
    const auto at = [&](Pt p) { return Pt{foot.first + (p.first - cx) * k, foot.second + (p.second - cy) * k}; };
    for (Prim& p : tree) p.a = at(p.a), p.b = at(p.b), p.ra *= k, p.rb *= k;
}

std::vector<Prim> tree(const TreeSpec& spec, Rect area)
{
    const uint32_t type = std::clamp<uint32_t>(spec.type, 1, kTreeTypes);
    const TreeKind& kind = kTrees[type - 1];
    const float h = static_cast<float>(std::min(area.w, area.h)) * std::clamp(spec.size, 0.05f, 2.0f);
    const Pt base{static_cast<float>(area.x) + static_cast<float>(area.w) * spec.x, static_cast<float>(area.y) + static_cast<float>(area.h) * spec.y};
    static constexpr float lightAngles[5] = {180, 225, 270, 315, 0};
    const float la = lightAngles[std::clamp<uint32_t>(spec.lightDirection, 1, 5) - 1] * kPi / 180;
    const std::array<float, 3> leaf = spec.defaultLeaves ? kind.leafCol : std::array<float, 3>{spec.leavesColor[0], spec.leavesColor[1], spec.leavesColor[2]};
    const std::array<float, 3> bark = spec.customBranchColor ? std::array<float, 3>{spec.branchesColor[0], spec.branchesColor[1], spec.branchesColor[2]} : kind.bark;
    const float thick = std::clamp(spec.branchesThickness, 50.0f, 200.0f) / 100;
    const float bh = std::clamp(spec.branchesHeight, 50.0f, 300.0f) / 100;
    TreeCtx t{kind, spec, Rng::make(spec.seed, 0x7EE + type), {}, {}, bark, leaf, {std::cos(la), std::sin(la)}, {base.first, base.second - h * 0.65f},
              std::max(h * 0.012f * std::clamp(spec.leavesSize, 0.0f, 200.0f) / 100, 0.6f)};
    const float up = -kPi / 2;
    const float r0 = std::max(h * kind.thick * thick, 0.8f);
    switch (kind.habit) {
    case Habit::Branching: {
        const float trunk = std::min(h * kind.trunk * bh, h * 0.92f);
        const auto [top, a] = t.limb(base, up, std::max(trunk, 1.0f), r0, r0 * 0.75f, 0);
        // Longueur de la couronne pour que l'arbre atteigne environ h
        float geo = 0;
        for (uint32_t k = 0; k < kind.levels; ++k) geo += std::pow(kind.ratio, static_cast<float>(k));
        const float first = (std::max(h - trunk, h * 0.08f) / std::max(geo, 0.5f)) * 1.05f;
        const uint32_t n = std::max(kind.children, 2u);
        for (uint32_t c = 0; c < n; ++c) {
            const float side = static_cast<float>(c) / static_cast<float>(n - 1) * 2 - 1;
            const float sp = kind.spread * kPi / 180 * 0.8f;
            const float ca = a + side * sp + t.rng.sym() * 0.15f;
            const float fl = first * t.rng.range(0.85f, 1.05f);
            t.branch(top, ca, fl, r0 * 0.7f, 1);
        }
        break;
    }
    case Habit::Conifer: {
        const Pt top = t.limb(base, up, h, r0, r0 * 0.1f, 0).first;
        const float start = std::min(h * kind.trunk * bh, h * 0.8f);
        const auto whorls = static_cast<size_t>(14 * std::clamp(std::sqrt(h / 300), 0.6f, 2.5f));
        const float spread = kind.spread * kPi / 180;
        for (size_t k = 0; k < whorls; ++k) {
            const float f = static_cast<float>(k) / static_cast<float>(whorls);
            const float y = base.second - start - (h - start) * f;
            const float x = base.first + (top.first - base.first) * ((base.second - y) / h);
            const float span = (h - start) * 0.42f * std::pow(1 - f, 0.9f) + h * 0.03f;
            for (float side : {-1.0f, 1.0f}) {
                const float ang = up + side * spread + t.rng.sym() * 0.1f;
                t.branch({x, y}, ang, span, std::max(r0 * 0.35f * (1 - f), 0.6f), kind.levels);
                if (kind.levels >= 2) {
                    const float s2 = std::sin(ang + side * 0.5f), c2 = std::cos(ang + side * 0.5f);
                    const Pt mid{x + c2 * span * 0.5f, y + s2 * span * 0.5f};
                    t.branch(mid, ang + side * 0.6f, span * 0.4f, std::max(r0 * 0.15f, 0.5f), kind.levels);
                }
            }
        }
        break;
    }
    case Habit::Palm: {
        const float trunk = std::max(h * kind.trunk * std::min(bh, 1.15f), 1.0f);
        const float lean = t.rng.sym() * kind.wiggle;
        constexpr int segs = 12;
        Pt p = base;
        for (int k = 0; k < segs; ++k) {
            const float f = static_cast<float>(k) / segs;
            const float a = up + lean * f;
            const Pt q{p.first + std::cos(a) * trunk / segs, p.second + std::sin(a) * trunk / segs};
            const float r = r0 * (1 - 0.35f * f);
            const Rgba ring = shade(bark, k % 2 == 0 ? 1.0f : 0.85f);
            t.branches.push_back(capsule(p, q, r, r * 0.97f, ring, ring));
            p = q;
        }
        const uint32_t fronds = kind.children;
        const float flen = h * 0.38f * std::sqrt(std::clamp(spec.leavesSize, 10.0f, 200.0f) / 100);
        for (uint32_t k = 0; k < fronds; ++k) {
            const float a = up + (static_cast<float>(k) / static_cast<float>(fronds) - 0.5f) * kPi * 1.7f + t.rng.sym() * 0.2f;
            Pt q = p;
            float ang = a;
            constexpr int fsegs = 10;
            const auto leaflets = static_cast<size_t>(std::round(std::clamp(spec.leavesAmount, 0.0f, 100.0f) / 100 * 3));
            for (int s = 0; s < fsegs; ++s) {
                // Les palmes se courbent et retombent vers le sol
                const float d = kPi / 2 - ang;
                ang += 0.06f * std::atan2(std::sin(d), std::cos(d));
                const Pt nq{q.first + std::cos(ang) * flen / fsegs, q.second + std::sin(ang) * flen / fsegs};
                const float k2 = t.lightAt(nq);
                t.leaves.emplace_back(k2 - 0.1f, capsule(q, nq, std::max(r0 * 0.15f, 0.6f), std::max(r0 * 0.1f, 0.4f), shade(t.leaf, k2 * 0.8f), shade(t.leaf, k2 * 0.8f)));
                for (size_t j = 0; j < leaflets; ++j) {
                    const float along = static_cast<float>(j) / static_cast<float>(leaflets);
                    const Pt at{q.first + (nq.first - q.first) * along, q.second + (nq.second - q.second) * along};
                    for (float side : {-1.0f, 1.0f}) {
                        const float lla = ang + side * 1.1f;
                        const float ll = flen * 0.22f * (1 - static_cast<float>(s) / fsegs * 0.7f);
                        const Pt tip{at.first + std::cos(lla) * ll, at.second + std::sin(lla) * ll + ll * 0.25f};
                        t.leaves.emplace_back(k2, capsule(at, tip, std::max(ll * 0.08f, 0.5f), 0.3f, shade(t.leaf, k2), shade(t.leaf, k2 * 0.9f)));
                    }
                }
                q = nq;
            }
        }
        if (kind.hasAccent)
            for (int i = 0; i < 4; ++i) {
                const Pt c{p.first + t.rng.sym() * r0 * 2, p.second + t.rng.f() * r0 * 2};
                t.leaves.emplace_back(2.0f, disc(c, r0 * 1.1f, shade(kind.accent, 1)));
            }
        break;
    }
    case Habit::Bamboo: {
        const uint32_t stalks = kind.children;
        for (uint32_t k = 0; k < stalks; ++k) {
            const float x = base.first + (static_cast<float>(k) - static_cast<float>(stalks - 1) / 2) * r0 * 5 + t.rng.sym() * r0;
            const float hh = h * t.rng.range(0.7f, 1.0f);
            const float a = up + t.rng.sym() * kind.spread * kPi / 180 * 0.5f;
            constexpr int joints = 8;
            Pt p{x, base.second};
            for (int j = 0; j < joints; ++j) {
                const Pt q{p.first + std::cos(a) * hh / joints, p.second + std::sin(a) * hh / joints};
                t.branches.push_back(capsule(p, q, r0, r0, shade(bark, 1), shade(bark, 0.85f)));
                t.branches.push_back(capsule({q.first - r0 * 1.1f, q.second}, {q.first + r0 * 1.1f, q.second}, r0 * 0.25f, r0 * 0.25f, shade(bark, 0.7f), shade(bark, 0.7f)));
                if (j >= joints / 3) {
                    const auto leaves = static_cast<size_t>(std::round(std::clamp(spec.leavesAmount, 0.0f, 100.0f) / 100 * 4));
                    for (size_t i = 0; i < leaves; ++i) {
                        const float side = t.rng.f() < 0.5f ? -1.0f : 1.0f;
                        const float lla = a + side * t.rng.range(0.6f, 1.4f);
                        const float ll = t.leafPx * 2.2f;
                        t.addLeaf({q.first + std::cos(lla) * ll, q.second + std::sin(lla) * ll}, lla);
                    }
                }
                p = q;
            }
        }
        break;
    }
    }
    // Les feuilles du fond d'abord : les sombres dessous, les éclairées dessus
    std::stable_sort(t.leaves.begin(), t.leaves.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<Prim> out = std::move(t.branches);
    for (auto& l : t.leaves) out.push_back(l.second);
    stand(out, base, h / 0.9f);
    return out;
}

std::vector<Prim> pictureFrame(const FrameSpec& spec, Rect canvas)
{
    std::vector<Prim> out;
    const FrameLayout layout(spec, canvas);
    Rng rng = Rng::make(spec.seed, 0xF8A3E + std::clamp<uint32_t>(spec.frame, 0, 0xFFFF));
    switch (layout.style) {
    case VineWithFlowers:
    case VineWithLeaves:
    case Ivy:
    case Roses:
    case Daisies:
    case Berries: layout.vineStyles(out, rng); break;
    case Bamboo: layout.bamboo(out, rng); break;
    case Waves:
    case Zigzag:
    case DoubleLine:
    case Rope: layout.ruleStyles(out); break;
    default: layout.motifStyles(out); break;
    }
    const float fade = std::clamp(spec.fade, 0.0f, 100.0f) / 100;
    if (fade > 0) layout.applyFade(out, fade, canvas);
    return out;
}

namespace {
// Répartit les primitives en carreaux et rend chacun à visit(carreau, peinture prémultipliée), sur plusieurs cœurs ; le
// rectangle touché (vide : rien n'est dessiné)
template <class Visit>
Rect paintTiles(const std::vector<Prim>& prims, Rect clip, const Visit& visit)
{
    constexpr int kCTile = 128;
    std::vector<std::array<int, 4>> bounds(prims.size());
    int ux0 = 0, uy0 = 0, ux1 = 0, uy1 = 0;
    bool any = false;
    for (size_t k = 0; k < prims.size(); ++k) {
        auto b = primBounds(prims[k]);
        b = {std::max(b[0], clip.x), std::max(b[1], clip.y), std::min(b[2], clip.right()), std::min(b[3], clip.bottom())};
        if (b[2] <= b[0] || b[3] <= b[1]) b = {0, 0, 0, 0};
        bounds[k] = b;
        if (b[2] <= b[0]) continue;
        if (!any) ux0 = b[0], uy0 = b[1], ux1 = b[2], uy1 = b[3], any = true;
        else ux0 = std::min(ux0, b[0]), uy0 = std::min(uy0, b[1]), ux1 = std::max(ux1, b[2]), uy1 = std::max(uy1, b[3]);
    }
    if (!any) return {};
    const auto fdiv = [](int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); };
    const int tx0 = fdiv(ux0, kCTile), ty0 = fdiv(uy0, kCTile), tx1 = fdiv(ux1 - 1, kCTile), ty1 = fdiv(uy1 - 1, kCTile);
    const auto nx = static_cast<size_t>(tx1 - tx0 + 1), ny = static_cast<size_t>(ty1 - ty0 + 1);
    std::vector<std::vector<uint32_t>> bins(nx * ny);
    for (size_t k = 0; k < bounds.size(); ++k) {
        const auto& b = bounds[k];
        if (b[2] <= b[0]) continue;
        for (int ty = fdiv(b[1], kCTile); ty <= fdiv(b[3] - 1, kCTile); ++ty)
            for (int tx = fdiv(b[0], kCTile); tx <= fdiv(b[2] - 1, kCTile); ++tx)
                bins[static_cast<size_t>(ty - ty0) * nx + static_cast<size_t>(tx - tx0)].push_back(static_cast<uint32_t>(k));
    }
    struct Job {
        Rect r;
        size_t bin;
    };
    std::vector<Job> jobs;
    for (size_t i = 0; i < bins.size(); ++i) {
        if (bins[i].empty()) continue;
        const int tx = tx0 + static_cast<int>(i % nx), ty = ty0 + static_cast<int>(i / nx);
        const Rect r = Rect{tx * kCTile, ty * kCTile, kCTile, kCTile}.intersected(clip);
        if (!r.empty()) jobs.push_back({r, i});
    }
    parallelFor(jobs.size(), [&](size_t j) {
        const Rect t = jobs[j].r;
        std::vector<Rgba> paint;
        rasterTile(prims, bins[jobs[j].bin], bounds, t.x, t.y, t.w, t.h, paint);
        visit(t, paint);
    });
    return Rect{ux0, uy0, ux1 - ux0, uy1 - uy0};
}
} // namespace

Rect composite(Layer& layer, const std::vector<Prim>& prims, Rect clip, const Mask* selection)
{
    std::mutex guard;
    std::vector<std::pair<Rect, std::vector<uint8_t>>> results;
    const Rect used = paintTiles(prims, clip, [&](const Rect& t, const std::vector<Rgba>& paint) {
        std::vector<uint8_t> data(static_cast<size_t>(t.w) * static_cast<size_t>(t.h) * 4);
        layer.pixels.readRect(t.translated(-layer.x, -layer.y), data.data(), static_cast<std::ptrdiff_t>(t.w) * 4);
        std::vector<uint8_t> sel(static_cast<size_t>(t.w), 255);
        for (int y = 0; y < t.h; ++y) {
            if (selection) selection->readRow(t.y + y, t.x, t.w, sel.data());
            for (int x = 0; x < t.w; ++x) {
                const size_t i = static_cast<size_t>(y) * static_cast<size_t>(t.w) + static_cast<size_t>(x);
                over(paint[i], sel[static_cast<size_t>(x)] / 255.0f, data.data() + i * 4);
            }
        }
        const std::lock_guard lock(guard);
        results.emplace_back(t, std::move(data));
    });
    if (used.empty()) return {};
    for (const auto& [r, data] : results) layer.pixels.writeRect(r.translated(-layer.x, -layer.y), data.data(), static_cast<std::ptrdiff_t>(r.w) * 4);
    layer.pixels.pruneEmpty();
    return used;
}

void compositeStraight(FloatImage& px, int w, int h, int x0, int y0, const std::vector<Prim>& prims, Rect clip)
{
    // Les carreaux ne se recouvrent pas : chacun écrit ses pixels
    paintTiles(prims, clip.intersected({x0, y0, w, h}), [&](const Rect& t, const std::vector<Rgba>& paint) {
        for (int y = 0; y < t.h; ++y)
            for (int x = 0; x < t.w; ++x) {
                const Rgba& s = paint[static_cast<size_t>(y) * static_cast<size_t>(t.w) + static_cast<size_t>(x)];
                const float sa = std::clamp(s[3], 0.0f, 1.0f);
                if (sa <= 0) continue;
                float* p = &px[(static_cast<size_t>(t.y + y - y0) * static_cast<size_t>(w) + static_cast<size_t>(t.x + x - x0)) * 4];
                const float inv = 1 / std::max(s[3], 1e-6f), rest = p[3] * (1 - sa), a = sa + rest;
                for (int c = 0; c < 3; ++c) p[c] = (std::clamp(s[static_cast<size_t>(c)] * inv, 0.0f, 1.0f) * sa + p[c] * rest) / a;
                p[3] = a;
            }
    });
}

} // namespace img::art

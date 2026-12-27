#include "quantize.h"

#include "color.h"
#include "parallel.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <numbers>

namespace img {

namespace {
using Vec3 = std::array<float, 3>;
struct Weighted {
    Vec3 p;
    uint32_t n;
};

float unit(float v) { return v > 0.f ? (v < 1.f ? v : 1.f) : 0.f; }
uint8_t to8(float v) { return static_cast<uint8_t>(std::round(unit(v) * 255.f)); }

// Entrée la plus proche, exactement ; à distance égale, la première de la palette. Arbre k-d au-delà de 64 entrées.
class Nearest {
public:
    explicit Nearest(const std::vector<Vec3>& points)
    {
        for (size_t i = 0; i < points.size(); ++i) e_.push_back({points[i], static_cast<int>(i), 0});
        if ((tree_ = e_.size() > 64)) split(0, e_.size());
    }
    int find(const Vec3& q) const
    {
        Best b{FLT_MAX, 0};
        if (tree_) search(0, e_.size(), q, b);
        else
            for (const Entry& e : e_) consider(e, q, b);
        return b.index;
    }

private:
    struct Entry {
        Vec3 p;
        int index, axis;
    };
    struct Best {
        float d;
        int index;
    };
    std::vector<Entry> e_;
    bool tree_ = false;

    static void consider(const Entry& e, const Vec3& q, Best& b)
    {
        const float x = e.p[0] - q[0], y = e.p[1] - q[1], z = e.p[2] - q[2];
        const float d = x * x + y * y + z * z;
        if (d < b.d || (d == b.d && e.index < b.index)) b = {d, e.index};
    }
    void split(size_t a, size_t b)
    {
        if (b - a <= 8) return;
        Vec3 lo{FLT_MAX, FLT_MAX, FLT_MAX}, hi{-FLT_MAX, -FLT_MAX, -FLT_MAX};
        for (size_t i = a; i < b; ++i)
            for (size_t k = 0; k < 3; ++k) lo[k] = std::min(lo[k], e_[i].p[k]), hi[k] = std::max(hi[k], e_[i].p[k]);
        size_t axis = 0;
        for (size_t k = 1; k < 3; ++k)
            if (hi[k] - lo[k] > hi[axis] - lo[axis]) axis = k;
        const size_t mid = a + (b - a) / 2;
        const auto at = [this](size_t i) { return e_.begin() + static_cast<std::ptrdiff_t>(i); };
        std::nth_element(at(a), at(mid), at(b), [axis](const Entry& x, const Entry& y) { return x.p[axis] < y.p[axis]; });
        e_[mid].axis = static_cast<int>(axis);
        split(a, mid);
        split(mid + 1, b);
    }
    void search(size_t a, size_t b, const Vec3& q, Best& best) const
    {
        if (b - a <= 8) {
            for (size_t i = a; i < b; ++i) consider(e_[i], q, best);
            return;
        }
        const size_t mid = a + (b - a) / 2;
        const Entry& e = e_[mid];
        consider(e, q, best);
        const float d = q[static_cast<size_t>(e.axis)] - e.p[static_cast<size_t>(e.axis)];
        d <= 0 ? search(a, mid, q, best) : search(mid + 1, b, q, best);
        if (d * d <= best.d) d <= 0 ? search(mid + 1, b, q, best) : search(a, mid, q, best); // égalité comprise : un index plus petit
    }
};

std::vector<Rgb8> forcedColors(ForcedColors f)
{
    switch (f) {
    case ForcedColors::BlackWhite: return {{0, 0, 0}, {255, 255, 255}};
    case ForcedColors::Primaries:
        return {{0, 0, 0}, {255, 255, 255}, {255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {0, 255, 255}, {255, 0, 255}, {255, 255, 0}};
    case ForcedColors::Web: return webPalette();
    default: return {};
    }
}

// Couleurs 8 bits des pixels opaques et leur nombre, triées
std::vector<std::pair<Rgb8, uint32_t>> histogram(const std::vector<RgbaF>& px)
{
    std::vector<uint32_t> keys;
    keys.reserve(px.size());
    for (const RgbaF& p : px)
        if (p[3] >= 0.5f) keys.push_back(uint32_t{to8(p[0])} << 16 | uint32_t{to8(p[1])} << 8 | to8(p[2]));
    std::sort(keys.begin(), keys.end());
    std::vector<std::pair<Rgb8, uint32_t>> out;
    uint32_t last = ~0u;
    for (const uint32_t k : keys) {
        if (k != last) out.push_back({{static_cast<uint8_t>(k >> 16), static_cast<uint8_t>(k >> 8), static_cast<uint8_t>(k)}, 0});
        ++out.back().second;
        last = k;
    }
    return out;
}

struct Box {
    std::vector<Weighted> pts;
    size_t axis = 0;
    float score = -1; // étendue × √poids ; −1 : une seule couleur
    explicit Box(std::vector<Weighted> p) : pts(std::move(p))
    {
        if (pts.size() <= 1) return;
        float widest = -1;
        for (size_t a = 0; a < 3; ++a) {
            float lo = FLT_MAX, hi = -FLT_MAX;
            for (const Weighted& q : pts) lo = std::min(lo, q.p[a]), hi = std::max(hi, q.p[a]);
            if (hi - lo > widest) widest = hi - lo, axis = a;
        }
        float w = 0;
        for (const Weighted& q : pts) w += static_cast<float>(q.n);
        score = widest * std::sqrt(w);
    }
};

// Coupe médiane (Heckbert, 1982) ; rend la moyenne de chaque boîte
std::vector<Vec3> medianCut(const std::vector<Weighted>& pts, size_t n)
{
    if (pts.empty() || n == 0) return {};
    std::vector<Box> boxes;
    boxes.emplace_back(pts);
    while (boxes.size() < n) {
        cancellationPoint();
        size_t bi = 0;
        for (size_t i = 1; i < boxes.size(); ++i)
            if (boxes[i].score > boxes[bi].score) bi = i;
        if (boxes[bi].score <= 0) break;
        Box b = std::move(boxes[bi]);
        if (bi + 1 < boxes.size()) boxes[bi] = std::move(boxes.back()); // l'ordre des boîtes compte (celui de PhotoCraft)
        boxes.pop_back();
        std::stable_sort(b.pts.begin(), b.pts.end(), [a = b.axis](const Weighted& x, const Weighted& y) { return x.p[a] < y.p[a]; });
        uint64_t total = 0, acc = 0;
        for (const Weighted& p : b.pts) total += p.n;
        size_t cut = 1;
        for (size_t i = 0; i < b.pts.size(); ++i) {
            acc += b.pts[i].n;
            if (acc * 2 >= total) {
                cut = std::clamp<size_t>(i + 1, 1, b.pts.size() - 1);
                break;
            }
        }
        const auto mid = b.pts.begin() + static_cast<std::ptrdiff_t>(cut);
        std::vector<Weighted> lo(b.pts.begin(), mid), hi(mid, b.pts.end());
        boxes.emplace_back(std::move(lo));
        boxes.emplace_back(std::move(hi));
    }
    std::vector<Vec3> out;
    for (const Box& b : boxes) {
        double w = 0, s[3] = {};
        for (const Weighted& p : b.pts) w += p.n;
        Vec3 m;
        for (size_t a = 0; a < 3; ++a) {
            for (const Weighted& p : b.pts) s[a] += static_cast<double>(p.p[a]) * p.n;
            m[a] = static_cast<float>(s[a] / w);
        }
        out.push_back(m);
    }
    return out;
}

// Centres affinés par l'algorithme de Lloyd
void kmeans(const std::vector<Weighted>& pts, std::vector<Vec3>& centers, int iterations)
{
    if (centers.empty()) return;
    std::vector<int> near(pts.size());
    for (int it = 0; it < iterations; ++it) {
        const Nearest lookup(centers);
        constexpr size_t kChunk = 4096;
        parallelFor((pts.size() + kChunk - 1) / kChunk, [&](size_t c) {
            for (size_t i = c * kChunk; i < std::min(pts.size(), (c + 1) * kChunk); ++i) near[i] = lookup.find(pts[i].p);
        });
        std::vector<std::array<double, 4>> sum(centers.size(), {0, 0, 0, 0}); // dans l'ordre des couleurs : arrondis constants
        for (size_t i = 0; i < pts.size(); ++i) {
            auto& s = sum[static_cast<size_t>(near[i])];
            for (size_t a = 0; a < 3; ++a) s[a] += static_cast<double>(pts[i].p[a]) * pts[i].n;
            s[3] += pts[i].n;
        }
        for (size_t i = 0; i < centers.size(); ++i)
            if (sum[i][3] > 0)
                for (size_t a = 0; a < 3; ++a) centers[i][a] = static_cast<float>(sum[i][a] / sum[i][3]);
    }
}

constexpr float kDiffusionGrain = 0.5f; // écart du bruit de BitmapScreen::grain, d'un extrême à l'autre

float hash01(uint32_t x, uint32_t y, uint32_t seed)
{
    uint32_t h = x * 0x8da6b343u ^ y * 0xd8163841u ^ seed * 0xcb1ab31fu;
    h ^= h >> 13;
    h *= 0x5bd1e995u;
    h ^= h >> 15;
    return static_cast<float>(h & 0xffff) / 65535.f;
}

float spot(HalftoneShape shape, float u, float v)
{
    float s = 0;
    switch (shape) {
    case HalftoneShape::Round: s = 1.f - (u * u + v * v) / 2.f; break;
    case HalftoneShape::Ellipse: s = 1.f - (u * u + 0.6f * v * v) / 1.6f; break;
    case HalftoneShape::Line: s = 1.f - std::abs(v); break;
    case HalftoneShape::Square: s = 1.f - std::max(std::abs(u), std::abs(v)); break;
    case HalftoneShape::Diamond: s = 1.f - (std::abs(u) + std::abs(v)) / 2.f; break;
    case HalftoneShape::Cross: s = 1.f - std::min(std::abs(u), std::abs(v)); break;
    }
    return unit(s);
}
} // namespace

std::vector<Rgb8> webPalette()
{
    std::vector<Rgb8> v;
    for (int i = 0; i < 216; ++i) v.push_back({static_cast<uint8_t>(i / 36 * 51), static_cast<uint8_t>(i / 6 % 6 * 51), static_cast<uint8_t>(i % 6 * 51)});
    return v;
}

// Du blanc au noir dans le cube Web, puis les rampes rouge, verte, bleue et grise, et le noir à la fin
std::vector<Rgb8> macPalette()
{
    const std::vector<Rgb8> web = webPalette();
    std::vector<Rgb8> v(web.rbegin(), web.rend() - 1);
    std::vector<uint8_t> steps;
    for (int k = 15; k >= 1; --k)
        if (k * 17 % 51) steps.push_back(static_cast<uint8_t>(k * 17));
    for (int ramp = 0; ramp < 4; ++ramp)
        for (const uint8_t s : steps) v.push_back({ramp == 0 || ramp == 3 ? s : uint8_t{0}, ramp == 1 || ramp == 3 ? s : uint8_t{0}, ramp >= 2 ? s : uint8_t{0}});
    v.push_back({0, 0, 0});
    return v;
}

// La table mesurée (PhotoCraft #29056) : huit couleurs de base et deux pastels, un cube de 7 rouges, 9 verts et 4 bleus qui
// commence en son milieu et reprend après quelques couleurs claires, puis les autres couleurs fixes jusqu'au blanc. Le gris
// moyen y est deux fois, et les coins du cube seulement parmi les couleurs fixes
std::vector<Rgb8> windowsPalette()
{
    std::vector<Rgb8> v{{0, 0, 0},     {128, 0, 0},   {0, 128, 0},     {128, 128, 0},   {0, 0, 128},
                        {128, 0, 128}, {0, 128, 128}, {128, 128, 128}, {192, 220, 192}, {166, 202, 240}};
    static constexpr uint8_t reds[] = {0, 42, 85, 127, 170, 212, 255}, greens[] = {0, 31, 63, 95, 127, 159, 191, 223, 255}, blues[] = {0, 85, 170, 255};
    const auto cube = [&v](size_t from, size_t to) {
        for (size_t i = from; i < to; ++i) {
            const Rgb8 c{reds[i / 36], greens[i / 4 % 9], blues[i % 4]};
            if (std::any_of(c.begin(), c.end(), [](uint8_t x) { return x != 0 && x != 255; })) v.push_back(c);
        }
    };
    cube(46, 252);
    v.insert(v.end(), {{204, 204, 255}, {255, 204, 255}, {51, 255, 255}, {102, 255, 255}, {153, 255, 255}, {204, 255, 255}});
    cube(16, 46);
    v.insert(v.end(), {{255, 251, 240}, {160, 160, 164}, {128, 128, 128}, {255, 0, 0}, {0, 255, 0}, {255, 255, 0}, {0, 0, 255}, {255, 0, 255},
                       {0, 255, 255}, {255, 255, 255}});
    return v;
}

std::vector<Rgb8> uniformPalette(size_t n)
{
    if (n < 8) return {{0, 0, 0}, {255, 255, 255}}; // trop peu pour un cube
    const int k = static_cast<int>(std::floor(std::cbrt(static_cast<float>(n))));
    const auto level = [k](int i) { return static_cast<uint8_t>((i * 510 + k - 2) / (2 * (k - 1))); }; // à mi-chemin, la valeur basse
    std::vector<Rgb8> v;
    for (int r = 0; r < k; ++r)
        for (int g = 0; g < k; ++g)
            for (int b = 0; b < k; ++b) v.push_back({level(r), level(g), level(b)});
    return v;
}

std::vector<Rgb8> buildPalette(const std::vector<RgbaF>& px, PaletteKind kind, int wanted, ForcedColors forced, std::string* error)
{
    const auto colors = static_cast<size_t>(std::clamp(wanted, 2, 256));
    std::vector<Rgb8> pal = forcedColors(forced), computed;
    const size_t imposed = pal.size(), room = colors - std::min(colors, imposed);
    const bool local = kind == PaletteKind::Adaptive || kind == PaletteKind::Perceptual || kind == PaletteKind::Selective;
    const auto has = [&pal](const Rgb8& c) { return std::find(pal.begin(), pal.end(), c) != pal.end(); };
    std::vector<std::pair<Rgb8, uint32_t>> hist;
    if (kind == PaletteKind::Exact || (room > 0 && local)) hist = histogram(px);
    if (kind == PaletteKind::Exact) {
        size_t required = hist.size();
        for (const Rgb8& c : pal)
            if (hist.size() <= 256 && std::none_of(hist.begin(), hist.end(), [&c](const auto& h) { return h.first == c; })) ++required;
        if (required > 256) {
            if (error) *error = std::to_string(required);
            return {};
        }
    }
    switch (kind) {
    case PaletteKind::SystemMac: computed = macPalette(); break;
    case PaletteKind::SystemWindows: computed = windowsPalette(); break;
    case PaletteKind::Web: computed = webPalette(); break;
    case PaletteKind::Uniform:
        // Des pixels transparents : comme avant, les couleurs imposées d'abord, puis le début du cube
        if (std::any_of(px.begin(), px.end(), [](const RgbaF& p) { return p[3] < 0.5f; })) computed = uniformPalette(std::max<size_t>(room, 8));
        else {
            computed = uniformPalette(colors);
            // Le cube a déjà son noir et son blanc : une couleur imposée qui n'y est pas n'est pas ajoutée (#27172)
            if (colors >= 8) std::erase_if(pal, [&](const Rgb8& c) { return std::find(computed.begin(), computed.end(), c) == computed.end(); });
        }
        break;
    default:
        if (kind == PaletteKind::Exact || hist.size() <= room) {
            for (const auto& h : hist) computed.push_back(h.first);
            break;
        }
        const bool lab = kind != PaletteKind::Adaptive;
        std::vector<Weighted> pts(hist.size());
        for (size_t i = 0; i < hist.size(); ++i) {
            const auto& [c, n] = hist[i];
            const Vec3 v{static_cast<float>(c[0]), static_cast<float>(c[1]), static_cast<float>(c[2])};
            pts[i] = {lab ? srgbToLab({v[0] / 255.f, v[1] / 255.f, v[2] / 255.f}) : v, n};
        }
        std::vector<Vec3> centers = medianCut(pts, room);
        kmeans(pts, centers, lab ? 4 : 2);
        for (const Vec3& c : centers) {
            Rgb8 e;
            const Vec3 rgb = lab ? labToSrgb(c) : c;
            for (size_t a = 0; a < 3; ++a) e[a] = lab ? to8(rgb[a]) : static_cast<uint8_t>(std::clamp(std::round(rgb[a]), 0.f, 255.f));
            if (kind == PaletteKind::Selective) { // une couleur à 10 niveaux ou moins d'une couleur Web la devient
                Rgb8 snap;
                bool close = true;
                for (size_t a = 0; a < 3; ++a) {
                    snap[a] = static_cast<uint8_t>(std::round(static_cast<float>(e[a]) / 51.f) * 51.f);
                    close = close && std::abs(e[a] - snap[a]) <= 10;
                }
                if (close) e = snap;
            }
            computed.push_back(e);
        }
    }
    for (const Rgb8& c : computed) {
        if (pal.size() >= 256) break;
        // Seule la palette de Windows répète une couleur : le gris moyen
        if (!has(c) || (kind == PaletteKind::SystemWindows && c == Rgb8{128, 128, 128})) pal.push_back(c);
    }
    if (local || kind == PaletteKind::Uniform) pal.resize(std::min(pal.size(), std::max(colors, imposed)));
    if (pal.empty()) pal.push_back({0, 0, 0});
    return pal;
}

float bayer8(int x, int y)
{
    static constexpr uint8_t m[64] = {0,  32, 8,  40, 2,  34, 10, 42, 48, 16, 56, 24, 50, 18, 58, 26, 12, 44, 4,  36, 14, 46,
                                      6,  38, 60, 28, 52, 20, 62, 30, 54, 22, 3,  35, 11, 43, 1,  33, 9,  41, 51, 19, 59, 27,
                                      49, 17, 57, 25, 15, 47, 7,  39, 13, 45, 5,  37, 63, 31, 55, 23, 61, 29, 53, 21};
    return (static_cast<float>(m[(y & 7) * 8 + (x & 7)]) + 0.5f) / 64.f - 0.5f;
}

float ditherNoise(int x, int y)
{
    uint32_t h = static_cast<uint32_t>(x) * 0x9E3779B1u ^ static_cast<uint32_t>(y) * 0x85EBCA77u;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    return static_cast<float>(h & 0xFFFF) / 65536.f;
}

std::vector<uint8_t> quantize(std::vector<RgbaF>& px, int width, const std::vector<Rgb8>& pal, DitherKind dither, float amount, int transparent)
{
    const auto w = static_cast<size_t>(width), h = w ? px.size() / w : 0;
    std::vector<Vec3> entries;
    for (const Rgb8& c : pal) entries.push_back({static_cast<float>(c[0]), static_cast<float>(c[1]), static_cast<float>(c[2])});
    const Nearest lookup(entries);
    std::vector<uint8_t> index(px.size(), 0);
    amount = unit(amount);
    const float spread = std::min(1.f / std::max(std::cbrt(static_cast<float>(pal.size())), 1.f), 0.5f) * amount; // écart type entre deux entrées
    // Pixel sans couleur à chercher : transparent, ou laissé tel quel
    const auto skip = [&](size_t i) {
        if (px[i][3] >= 0.5f) return false;
        if (transparent < 0) return px[i][3] <= 0.f;
        index[i] = static_cast<uint8_t>(transparent);
        px[i] = {0, 0, 0, 0};
        return true;
    };
    const auto pick = [&](size_t i, Vec3& c) { // c : la couleur cherchée, bornée ; rend l'entrée
        for (float& v : c) v = unit(v);
        const int k = lookup.find({c[0] * 255.f, c[1] * 255.f, c[2] * 255.f});
        index[i] = static_cast<uint8_t>(k);
        const Rgb8& e = pal[static_cast<size_t>(k)];
        const Vec3 f{static_cast<float>(e[0]) / 255.f, static_cast<float>(e[1]) / 255.f, static_cast<float>(e[2]) / 255.f};
        px[i] = {f[0], f[1], f[2], transparent >= 0 ? 1.f : px[i][3]};
        return f;
    };
    if (dither != DitherKind::Diffusion) {
        parallelFor(h, [&](size_t y) {
            for (size_t x = 0; x < w; ++x) {
                const size_t i = y * w + x;
                if (skip(i)) continue;
                float t = 0;
                if (dither == DitherKind::Pattern) t = bayer8(static_cast<int>(x), static_cast<int>(y)) * spread;
                if (dither == DitherKind::Noise) t = (hash01(static_cast<uint32_t>(x), static_cast<uint32_t>(y), 7) - 0.5f) * spread;
                Vec3 c{px[i][0] + t, px[i][1] + t, px[i][2] + t};
                pick(i, c);
            }
        });
        return index;
    }
    // Floyd et Steinberg (1976) : l'erreur passe à droite et sur la ligne d'après (décalée d'une case)
    std::vector<Vec3> cur(w + 2, Vec3{}), next(w + 2, Vec3{});
    for (size_t y = 0; y < h; ++y) {
        if (y % 64 == 0) cancellationPoint();
        std::swap(cur, next);
        std::fill(next.begin(), next.end(), Vec3{});
        for (size_t x = 0; x < w; ++x) {
            const size_t i = y * w + x;
            if (skip(i)) continue;
            Vec3 c{px[i][0] + cur[x + 1][0], px[i][1] + cur[x + 1][1], px[i][2] + cur[x + 1][2]};
            const Vec3 e = pick(i, c);
            for (size_t q = 0; q < 3; ++q) {
                const float d = (c[q] - e[q]) * amount;
                cur[x + 2][q] += d * 7.f / 16.f;
                next[x][q] += d * 3.f / 16.f;
                next[x + 1][q] += d * 5.f / 16.f;
                next[x + 2][q] += d / 16.f;
            }
        }
    }
    return index;
}

void toBitmap(std::vector<float>& gray, int width, const BitmapScreen& s)
{
    if (width <= 0) return;
    const auto w = static_cast<size_t>(width), h = gray.size() / w;
    if (s.method == BitmapMethod::Diffusion) {
        if (s.grain)
            parallelFor(h, [&](size_t y) {
                for (size_t x = 0; x < w; ++x)
                    if (float& v = gray[y * w + x]; v > 1e-4f && v < 1.f - 1e-4f) // la marge garde un blanc arrondi juste sous 1
                        v += (hash01(static_cast<uint32_t>(x), static_cast<uint32_t>(y), s.seed) - 0.5f) * kDiffusionGrain;
            });
        std::vector<float> err(w);
        for (size_t y = 0; y < h; ++y) {
            float* row = &gray[y * w];
            if (y > 0)
                for (size_t x = 0; x < w; ++x) { // l'ordre des additions est celui de PhotoCraft
                    if (x > 0) row[x] += err[x - 1] / 16.f;
                    row[x] += err[x] * 5.f / 16.f;
                    if (x + 1 < w) row[x] += err[x + 1] * 3.f / 16.f;
                }
            for (size_t x = 0; x < w; ++x) {
                const float v = row[x] >= 0.5f ? 1.f : 0.f;
                err[x] = row[x] - v;
                row[x] = v;
                if (x + 1 < w) row[x + 1] += err[x] * 7.f / 16.f;
            }
        }
        return;
    }
    // Trame : la fonction de point classée sur une cellule, pour une surface noire proportionnelle au ton
    std::vector<float> table;
    float sn = 0, cs = 1;
    const float cell = std::max(s.cell, 2.f);
    if (s.method == BitmapMethod::Halftone) {
        const float a = s.angle * (std::numbers::pi_v<float> / 180.f);
        sn = std::sin(a);
        cs = std::cos(a);
        for (int k = 0; k < 32 * 32; ++k)
            table.push_back(spot(s.shape, (static_cast<float>(k % 32) + 0.5f) / 16.f - 1.f, (static_cast<float>(k / 32) + 0.5f) / 16.f - 1.f));
        std::sort(table.begin(), table.end());
    }
    const bool custom = s.method == BitmapMethod::CustomPattern && s.pw > 0 && s.ph > 0 &&
                        s.thresholds.size() == static_cast<size_t>(s.pw) * static_cast<size_t>(s.ph);
    const auto wrap = [](float v) {
        const float r = std::fmod(v, 1.f);
        return r < 0.f ? r + 1.f : r;
    };
    parallelFor(h, [&](size_t y) {
        float* row = &gray[y * w];
        for (size_t x = 0; x < w; ++x) {
            float& v = row[x];
            if (s.method == BitmapMethod::Pattern) v = v > bayer8(static_cast<int>(x), static_cast<int>(y)) + 0.5f ? 1.f : 0.f;
            else if (s.method == BitmapMethod::Halftone) {
                const float px = static_cast<float>(x) + 0.5f, py = static_cast<float>(y) + 0.5f;
                const float u = wrap((px * cs + py * sn) / cell) * 2.f - 1.f, t = wrap((-px * sn + py * cs) / cell) * 2.f - 1.f;
                const auto rank = std::lower_bound(table.begin(), table.end(), spot(s.shape, u, t)) - table.begin();
                v = static_cast<float>(rank) / 1024.f >= v && v < 1.f ? 0.f : 1.f; // le blanc pur ne prend pas d'encre
            } else {
                const float t = custom ? s.thresholds[y % static_cast<size_t>(s.ph) * static_cast<size_t>(s.pw) + x % static_cast<size_t>(s.pw)] : 0.5f;
                v = v >= t ? 1.f : 0.f;
            }
        }
    });
}

std::vector<float> patternThresholds(const std::vector<float>& l)
{
    const size_t n = l.size();
    std::vector<uint32_t> order(n);
    for (size_t i = 0; i < n; ++i) order[i] = static_cast<uint32_t>(i);
    std::stable_sort(order.begin(), order.end(), [&l](uint32_t a, uint32_t b) { return l[a] < l[b]; });
    std::vector<float> out(n, 0.5f);
    for (size_t a = 0, b; a < n; a = b) {
        for (b = a; b < n && l[order[b]] == l[order[a]]; ++b) {}
        const float rank = static_cast<float>(a + b - 1) / 2.f; // les égaux partagent leur rang moyen
        for (size_t i = a; i < b; ++i) out[order[i]] = 1.f - (rank + 0.5f) / static_cast<float>(n);
    }
    return out;
}

} // namespace img

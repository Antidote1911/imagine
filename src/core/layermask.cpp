#include "layermask.h"

#include "dynamicmask.h"
#include "effects.h"
#include "nativepixels.h"
#include "parallel.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

namespace img {

namespace {

// Pose les valeurs v (une par pixel) d'un rectangle du document dans le masque.
void writeValues(LayerMask& m, Rect r, const uint8_t* v, std::ptrdiff_t stride)
{
    std::vector<uint8_t> row(static_cast<size_t>(r.w) * 4);
    for (int y = 0; y < r.h; ++y) {
        const uint8_t* in = v + y * stride;
        for (int x = 0; x < r.w; ++x) {
            uint8_t* p = row.data() + static_cast<size_t>(x) * 4;
            p[0] = p[1] = p[2] = in[x];
            p[3] = 255;
        }
        m.pixels.writeRect({r.x - m.x, r.y + y - m.y, r.w, 1}, row.data(), static_cast<std::ptrdiff_t>(r.w) * 4);
    }
    m.pixels.pruneEmpty();
    m.pixels.packGray();
}

} // namespace

LayerMask maskFromSelection(const Mask& selection, bool reveal)
{
    LayerMask m(reveal ? 0 : 255);
    const Rect b = selection.bounds();
    if (b.empty()) return m;
    std::vector<uint8_t> v(static_cast<size_t>(b.w) * b.h);
    for (int y = 0; y < b.h; ++y) {
        uint8_t* row = v.data() + static_cast<size_t>(y) * b.w;
        selection.readRow(b.y + y, b.x, b.w, row);
        if (!reveal)
            for (int x = 0; x < b.w; ++x) row[x] = static_cast<uint8_t>(255 - row[x]);
    }
    writeValues(m, b, v.data(), b.w);
    return m;
}

LayerMask maskFromTransparency(Layer& layer)
{
    LayerMask m(0);
    m.x = layer.x;
    m.y = layer.y;
    if (const std::shared_ptr<const DocumentColor> c = layer.pixels.color()) {
        // Alpha exact, à la profondeur du document
        const auto n = static_cast<size_t>(c->format.channels());
        std::vector<uint64_t> keys;
        for (const auto& [key, t] : layer.pixels.tiles()) keys.push_back(key);
        std::vector<float> px(static_cast<size_t>(kTile) * kTile * n), v(static_cast<size_t>(kTile) * kTile);
        for (const uint64_t key : keys) {
            const Rect r{tileKeyX(key) * kTile, tileKeyY(key) * kTile, kTile, kTile};
            readNative(layer.pixels, *c, r, px.data());
            for (size_t i = 0; i < v.size(); ++i) {
                float& a = px[i * n + n - 1];
                v[i] = a;
                if (a > 0.f) a = 1.f;
            }
            writeCoverage(m.pixels, c->format.sample, r, v.data());
            writeNative(layer.pixels, *c, r, px.data());
        }
        return m;
    }
    for (const auto& [key, t] : layer.pixels.tiles()) {
        const int tx = tileKeyX(key), ty = tileKeyY(key);
        auto gray = std::make_shared<Tile>();
        Tile& px = layer.pixels.writable(tx, ty);
        for (size_t i = 0; i < px.px.size(); i += 4) {
            const unsigned a = px.px[i + 3];
            gray->px[i] = gray->px[i + 1] = gray->px[i + 2] = static_cast<uint8_t>(a);
            gray->px[i + 3] = 255;
            if (a == 0 || a == 255) continue;
            // Les couleurs perdent leur prémultiplication : le pixel devient opaque
            for (int k = 0; k < 3; ++k) px.px[i + k] = static_cast<uint8_t>(std::min(255u, (px.px[i + k] * 255u + a / 2) / a));
            px.px[i + 3] = 255;
        }
        m.pixels.setTile(tx, ty, std::move(gray));
    }
    m.pixels.pruneEmpty();
    m.pixels.packGray();
    return m;
}

void readMaskRow(const LayerMask& mask, int x, int y, int n, uint8_t* out)
{
    readCoverage(mask.pixels, x - mask.x, y - mask.y, n, out);
}

void readMaskRow(const LayerMask& mask, int x, int y, int n, float* out) { readCoverage(mask.pixels, x - mask.x, y - mask.y, n, out); }

namespace {

// Passe de boîte « étendue » (Gwosdek et al. 2011) : rayon entier r et poids end des deux échantillons d'au-delà,
// pour que trois passes aient la variance σ² (PhotoCraft, BoxPass)
struct BoxPass {
    int r = 0;
    float end = 0;
};

bool boxPassFor(float sigma, BoxPass& p)
{
    if (!std::isfinite(sigma) || sigma <= 0) return false;
    const double v = std::pow(static_cast<double>(std::min(sigma, 1000.f)), 2) / 3.0;
    int r = static_cast<int>(std::max(0.0, std::floor((std::sqrt(12 * v + 1) - 1) / 2)));
    const auto var = [](int k) { return static_cast<double>(k) * (k + 1) / 3.0; };
    while (r > 0 && var(r) > v) --r;
    while (var(r + 1) <= v) ++r;
    const double rf = r, n = 2.0 * r + 1;
    const double end = (n * (rf * (rf + 1) / 3 - v)) / (2 * v - 2 * (rf + 1) * (rf + 1));
    p.r = r;
    p.end = static_cast<float>(std::clamp(end, 0.0, 1.0));
    return true;
}

// Une passe sur une ligne ; scratch garde l'entrée pendant que la somme glissante écrit la sortie
void boxLine(float* line, int len, std::vector<float>& scratch, BoxPass p)
{
    if (len <= 0) return;
    scratch.assign(line, line + len);
    const auto get = [&](int i) { return scratch[static_cast<size_t>(std::clamp(i, 0, len - 1))]; };
    float acc = 0;
    for (int i = -p.r; i <= p.r; ++i) acc += get(i);
    const float n = static_cast<float>(2 * p.r + 1) + 2 * p.end;
    float below = get(-p.r - 1);
    for (int i = 0; i < len; ++i) {
        const float above = get(i + p.r + 1), leaving = get(i - p.r);
        line[i] = (acc + p.end * (below + above)) / n;
        acc += above - leaving;
        below = leaving;
    }
}

// Les trois passes sur une ligne prolongée de halo échantillons de chaque côté par ses valeurs de bord
void paddedLine(float* line, int len, int halo, std::vector<float>& padded, std::vector<float>& scratch, BoxPass p)
{
    if (len <= 0) return;
    padded.assign(static_cast<size_t>(len + 2 * halo), 0.f);
    std::fill(padded.begin(), padded.begin() + halo, line[0]);
    std::copy(line, line + len, padded.begin() + halo);
    std::fill(padded.begin() + halo + len, padded.end(), line[len - 1]);
    for (int k = 0; k < 3; ++k) boxLine(padded.data(), static_cast<int>(padded.size()), scratch, p);
    std::copy(padded.begin() + halo, padded.begin() + halo + len, line);
}

// Masque effectif mis en cache (le flou d'un grand contour progressif coûte cher, et la fusion lit le masque tuile
// par tuile) : valeurs sur area, def ailleurs
struct Effective {
    uint64_t rev = 0;
    int x = 0, y = 0;
    bool inverted = false;
    float density = 1, feather = 0;
    uint8_t outside = 255;
    Rect canvas;
    Rect area;
    uint8_t def = 255;
    std::vector<uint8_t> v;
    float exactDef = 1;       // les mêmes, sans l'arrondi à 8 bits (documents 16 et 32 bits)
    std::vector<float> exact;
};

std::shared_ptr<const Effective> effectiveMask(const LayerMask& m, Rect canvas)
{
    static std::mutex lock;
    static std::vector<std::shared_ptr<const Effective>> cache; // les plus récents en tête
    {
        const std::lock_guard<std::mutex> g(lock);
        for (size_t i = 0; i < cache.size(); ++i) {
            const Effective& e = *cache[i];
            if (e.rev == m.pixels.revision() && e.x == m.x && e.y == m.y && e.inverted == m.inverted && e.density == m.density && e.feather == m.feather &&
                e.outside == m.outside() && e.canvas == canvas) {
                auto hit = cache[i];
                cache.erase(cache.begin() + static_cast<std::ptrdiff_t>(i));
                cache.insert(cache.begin(), hit);
                return hit;
            }
        }
    }
    auto e = std::make_shared<Effective>();
    e->rev = m.pixels.revision(), e->x = m.x, e->y = m.y, e->inverted = m.inverted, e->density = m.density, e->feather = m.feather, e->outside = m.outside(), e->canvas = canvas;
    const float d = std::clamp(m.density, 0.f, 1.f);
    const auto dens = [d, inverted = m.inverted](float v) { return 1.f - d * (1.f - (inverted ? 1.f - v : v)); };
    e->exactDef = dens(m.outside() / 255.f);
    e->def = static_cast<uint8_t>(std::lround(e->exactDef * 255.f));
    // Zone où le masque peut différer de sa valeur de dehors : ses tuiles, élargies par le flou, dans la zone de travail
    const float sigma = featherSigma(m.feather);
    BoxPass p;
    const int halo = boxPassFor(sigma, p) ? 3 * (p.r + 1) : 0;
    Rect area = m.bounds();
    if (!area.empty()) area = {area.x - halo, area.y - halo, area.w + 2 * halo, area.h + 2 * halo};
    if (!canvas.empty()) area = area.intersected(canvas);
    // Comme PhotoCraft : au-delà de 512 Mio de travail, la valeur de dehors seule
    const uint64_t working = static_cast<uint64_t>(std::max(area.w, 0)) * static_cast<uint64_t>(std::max(area.h, 0)) * sizeof(float) * 2;
    if (!area.empty() && working <= (512ull << 20)) {
        const int w = area.w, h = area.h;
        std::vector<float> plane(static_cast<size_t>(w) * h);
        for (int y = 0; y < h; ++y) {
            float* row = plane.data() + static_cast<size_t>(y) * w;
            readMaskRow(m, area.x, area.y + y, w, row);
            for (int x = 0; x < w; ++x) row[x] = dens(row[x]);
        }
        featherPlane(plane, w, h, sigma);
        e->area = area;
        e->v.resize(plane.size());
        for (size_t i = 0; i < plane.size(); ++i) e->v[i] = static_cast<uint8_t>(std::lround(std::clamp(plane[i], 0.f, 1.f) * 255.f));
        e->exact = std::move(plane);
    }
    const std::lock_guard<std::mutex> g(lock);
    cache.insert(cache.begin(), e);
    // Huit masques au moins ; davantage (plusieurs par calque) tant qu'ils tiennent en 512 Mio
    size_t bytes = 0;
    for (size_t i = 0; i < cache.size(); ++i) {
        bytes += cache[i]->v.size() + cache[i]->exact.size() * sizeof(float);
        if (i >= 8 && (bytes > (size_t{512} << 20) || i >= 64)) {
            cache.resize(i);
            break;
        }
    }
    return e;
}

} // namespace

float featherSigma(float px)
{
    if (!std::isfinite(px) || px <= 0) return 0;
    const float f = std::min(px, 1000.f);
    return std::min(std::sqrt(f * f + std::min(f, 1.f) / 6.f), 1000.f);
}

// Lignes en colonnes : par carrés, qui tiennent dans le cache, et par bandes réparties sur les cœurs
static void transposePlane(const float* from, int w, int h, float* to)
{
    constexpr int kSide = 64;
    parallelFor(static_cast<size_t>((w + kSide - 1) / kSide), [&](size_t band) {
        const int x0 = static_cast<int>(band) * kSide, x1 = std::min(x0 + kSide, w);
        for (int y0 = 0; y0 < h; y0 += kSide)
            for (int x = x0; x < x1; ++x)
                for (int y = y0; y < std::min(y0 + kSide, h); ++y) to[static_cast<size_t>(x) * h + y] = from[static_cast<size_t>(y) * w + x];
    });
}

void featherPlane(std::vector<float>& v, int w, int h, float sigma)
{
    BoxPass p;
    if (w <= 0 || h <= 0 || v.size() != static_cast<size_t>(w) * h || !boxPassFor(sigma, p)) return;
    const int halo = 3 * (p.r + 1);
    // Une tuile et son entour : lancer des fils coûterait plus que le calcul, surtout quand d'autres tuiles se composent
    std::optional<SerialScope> alone;
    if (v.size() < size_t(1) << 19) alone.emplace();
    // Lignes, puis colonnes (par une transposée), réparties sur les cœurs. Une ligne de zéros le reste
    const auto line = [&](float* at, int len) {
        thread_local std::vector<float> padded, scratch;
        if (std::any_of(at, at + len, [](float x) { return x != 0; })) paddedLine(at, len, halo, padded, scratch, p);
    };
    parallelFor(static_cast<size_t>(h), [&](size_t y) { line(v.data() + y * static_cast<size_t>(w), w); });
    std::vector<float> t(v.size());
    transposePlane(v.data(), w, h, t.data());
    parallelFor(static_cast<size_t>(w), [&](size_t x) { line(t.data() + x * static_cast<size_t>(h), h); });
    transposePlane(t.data(), h, w, v.data());
}

void readOwnMaskRow(const LayerMask& mask, Rect canvas, int x, int y, int n, uint8_t* out)
{
    if (!maskAdjusted(mask)) {
        readMaskRow(mask, x, y, n, out);
        return;
    }
    if (featherSigma(mask.feather) <= 0) {
        // Densité seule : valeur par valeur
        readMaskRow(mask, x, y, n, out);
        if (mask.inverted)
            for (int i = 0; i < n; ++i) out[i] = static_cast<uint8_t>(255 - out[i]);
        const float d = std::clamp(mask.density, 0.f, 1.f);
        if (d >= 1.f) return;
        for (int i = 0; i < n; ++i) out[i] = static_cast<uint8_t>(std::lround(255.f - d * (255.f - out[i])));
        return;
    }
    const std::shared_ptr<const Effective> e = effectiveMask(mask, canvas);
    const Rect& a = e->area;
    for (int i = 0; i < n; ++i) {
        const int px = x + i;
        out[i] = (y >= a.y && y < a.bottom() && px >= a.x && px < a.right()) ? e->v[static_cast<size_t>(y - a.y) * a.w + (px - a.x)] : e->def;
    }
}

void readOwnMaskRow(const LayerMask& mask, Rect canvas, int x, int y, int n, float* out)
{
    if (featherSigma(mask.feather) <= 0) {
        readMaskRow(mask, x, y, n, out);
        if (mask.inverted)
            for (int i = 0; i < n; ++i) out[i] = 1.f - out[i];
        if (const float d = std::clamp(mask.density, 0.f, 1.f); d < 1.f)
            for (int i = 0; i < n; ++i) out[i] = 1.f - d * (1.f - out[i]);
        return;
    }
    const std::shared_ptr<const Effective> e = effectiveMask(mask, canvas);
    const Rect& a = e->area;
    for (int i = 0; i < n; ++i) {
        const int px = x + i;
        out[i] = (y >= a.y && y < a.bottom() && px >= a.x && px < a.right()) ? e->exact[static_cast<size_t>(y - a.y) * a.w + (px - a.x)] : e->exactDef;
    }
}

void composeMaskRow(MaskOp op, float* a, const float* b, int n)
{
    switch (op) {
    case MaskOp::Add:
        for (int i = 0; i < n; ++i) a[i] = a[i] + b[i] * (1.f - a[i]);
        break;
    case MaskOp::Subtract:
        for (int i = 0; i < n; ++i) a[i] = a[i] * (1.f - b[i]);
        break;
    case MaskOp::Intersect:
        for (int i = 0; i < n; ++i) a[i] = a[i] * b[i];
        break;
    case MaskOp::Exclude:
        for (int i = 0; i < n; ++i) a[i] = a[i] * (1.f - b[i]) + b[i] * (1.f - a[i]);
        break;
    }
}

namespace {
// Les masques actifs combinés dans l'ordre ; read(masque, valeurs) donne les n valeurs de l'un d'eux
template <class Read> void composeRow(const LayerMask& mask, int n, float* out, Read read)
{
    static thread_local std::vector<float> next;
    bool first = true;
    mask.each([&](const LayerMask& m) {
        if (!m.enabled) return;
        if (first) {
            // Partir de rien ou de tout revient à prendre le premier masque tel quel, retourné s'il soustrait
            read(m, out);
            if (m.op == MaskOp::Subtract)
                for (int i = 0; i < n; ++i) out[i] = 1.f - out[i];
            first = false;
            return;
        }
        if (next.size() < static_cast<size_t>(n)) next.resize(static_cast<size_t>(n));
        read(m, next.data());
        composeMaskRow(m.op, out, next.data(), n);
    });
    if (first) std::fill_n(out, n, 1.f);
}

// Ce que montrent les masques d'après leurs seuls pixels
void readShapeRow(const LayerMask& mask, int x, int y, int n, float* out)
{
    composeRow(mask, n, out, [&](const LayerMask& m, float* o) {
        readMaskRow(m, x, y, n, o);
        if (m.inverted)
            for (int i = 0; i < n; ++i) o[i] = 1.f - o[i];
    });
}

SampleType depthOf(const LayerMask& mask)
{
    const std::shared_ptr<const DocumentColor>& c = mask.pixels.color();
    return c ? c->format.sample : SampleType::U8;
}
} // namespace

void readEffectiveMaskRow(const LayerMask& mask, Rect canvas, int x, int y, int n, float* out)
{
    if (!mask.composed()) return readOwnMaskRow(mask, canvas, x, y, n, out);
    composeRow(mask, n, out, [&](const LayerMask& m, float* o) { readOwnMaskRow(m, canvas, x, y, n, o); });
}

void readEffectiveMaskRow(const LayerMask& mask, Rect canvas, int x, int y, int n, uint8_t* out)
{
    if (!mask.composed()) return readOwnMaskRow(mask, canvas, x, y, n, out);
    // Un seul arrondi, à la fin
    static thread_local std::vector<float> row;
    if (row.size() < static_cast<size_t>(n)) row.resize(static_cast<size_t>(n));
    readEffectiveMaskRow(mask, canvas, x, y, n, row.data());
    for (int i = 0; i < n; ++i) out[i] = static_cast<uint8_t>(std::clamp(row[static_cast<size_t>(i)], 0.f, 1.f) * 255.f + 0.5f);
}

float effectiveMaskValue(const LayerMask& mask, Rect canvas, int x, int y)
{
    float v = 1;
    if (mask.shown()) readEffectiveMaskRow(mask, canvas, x, y, 1, &v);
    return v;
}

float effectiveMaskOutside(const LayerMask& mask)
{
    float v = 1;
    composeRow(mask, 1, &v, [](const LayerMask& m, float* o) {
        const float out = m.outside() / 255.f;
        *o = 1.f - std::clamp(m.density, 0.f, 1.f) * (1.f - (m.inverted ? 1.f - out : out));
    });
    return v;
}

bool maskRevealsAll(const LayerMask& mask)
{
    return mask.shown() && !mask.any([](const LayerMask& m) { return m.enabled && !m.pixels.tiles().empty(); }) && effectiveMaskOutside(mask) >= 1.f;
}

std::optional<Rect> maskShapeBounds(const LayerMask& mask)
{
    float outside = 1;
    composeRow(mask, 1, &outside, [](const LayerMask& m, float* o) { *o = (m.inverted ? 255 - m.outside() : m.outside()) / 255.f; });
    if (outside > 0) return std::nullopt;
    // Les carrés du document que touche une tuile : ailleurs, tout est caché
    std::vector<std::pair<int, int>> cells;
    mask.each([&](const LayerMask& m) {
        if (!m.enabled) return;
        for (const auto& [key, t] : m.pixels.tiles()) {
            const Rect at = Rect{tileKeyX(key) * kTile, tileKeyY(key) * kTile, kTile, kTile}.translated(m.x, m.y);
            for (int cy = floorDiv(at.y, kTile); cy <= floorDiv(at.bottom() - 1, kTile); ++cy)
                for (int cx = floorDiv(at.x, kTile); cx <= floorDiv(at.right() - 1, kTile); ++cx) cells.emplace_back(cy, cx);
        }
    });
    std::sort(cells.begin(), cells.end());
    cells.erase(std::unique(cells.begin(), cells.end()), cells.end());
    Rect all;
    std::vector<float> row(kTile);
    for (const auto& [cy, cx] : cells) {
        int x0 = kTile, x1 = -1, y0 = kTile, y1 = -1;
        for (int y = 0; y < kTile; ++y) {
            readShapeRow(mask, cx * kTile, cy * kTile + y, kTile, row.data());
            for (int x = 0; x < kTile; ++x)
                if (row[static_cast<size_t>(x)] > 0.f) x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
        }
        if (x1 >= 0) all = all.united({cx * kTile + x0, cy * kTile + y0, x1 - x0 + 1, y1 - y0 + 1});
    }
    if (all.empty()) return std::nullopt;
    return all;
}

LayerMask mergedMask(const LayerMask& mask, Rect canvas)
{
    if (!mask.composed() && !mask.inverted) {
        LayerMask m = mask;
        paintedMask(m);
        return m;
    }
    const SampleType depth = depthOf(mask);
    // Copie des réglages, sans les pixels ni les autres masques
    const auto blank = [&](uint8_t outside) {
        LayerMask m(outside);
        m.pixels.setColor(mask.pixels.color());
        m.id = mask.id;
        m.name = mask.name;
        m.enabled = mask.shown();
        m.linked = mask.linked;
        return m;
    };
    if (!mask.composed()) {
        LayerMask m = blank(static_cast<uint8_t>(255 - mask.outside()));
        m.x = mask.x, m.y = mask.y;
        m.density = mask.density, m.feather = mask.feather;
        std::vector<float> v(static_cast<size_t>(kTile) * kTile);
        for (const auto& [key, t] : mask.pixels.tiles()) {
            const Rect r{tileKeyX(key) * kTile, tileKeyY(key) * kTile, kTile, kTile};
            for (int y = 0; y < kTile; ++y) readCoverage(mask.pixels, r.x, r.y + y, kTile, v.data() + static_cast<size_t>(y) * kTile);
            for (float& p : v) p = 1.f - p;
            writeCoverage(m.pixels, depth, r, v.data());
        }
        m.pixels.pruneEmpty();
        m.pixels.packGray();
        return m;
    }
    if (!mask.shown()) { // rien n'agit : le premier masque, désactivé
        LayerMask m = mask;
        m.more.clear();
        m.op = MaskOp::Intersect;
        return mergedMask(m, canvas);
    }
    const float beyond = effectiveMaskOutside(mask);
    LayerMask m = blank(beyond >= 0.5f ? 255 : 0);
    // Une densité réduite laisse au loin une valeur qu'un masque ne peut pas avoir hors de ses tuiles : elle s'écrit dans le
    // document
    Rect area = beyond > 0.f && beyond < 1.f ? canvas : Rect{};
    mask.each([&](const LayerMask& one) {
        if (!one.enabled) return;
        Rect r = one.bounds();
        if (r.empty()) return;
        BoxPass p;
        if (boxPassFor(featherSigma(one.feather), p)) {
            const int halo = 3 * (p.r + 1);
            r = {r.x - halo, r.y - halo, r.w + 2 * halo, r.h + 2 * halo};
            if (!canvas.empty()) r = r.intersected(canvas);
        }
        area = area.united(r);
    });
    std::vector<float> v;
    for (int ty = floorDiv(area.y, kTile); ty * kTile < area.bottom(); ++ty)
        for (int tx = floorDiv(area.x, kTile); tx * kTile < area.right(); ++tx) {
            const Rect r = Rect{tx * kTile, ty * kTile, kTile, kTile}.intersected(area);
            v.resize(static_cast<size_t>(r.w) * static_cast<size_t>(r.h));
            for (int y = 0; y < r.h; ++y) readEffectiveMaskRow(mask, canvas, r.x, r.y + y, r.w, v.data() + static_cast<size_t>(y) * static_cast<size_t>(r.w));
            if (std::all_of(v.begin(), v.end(), [&](float p) { return p == m.outside() / 255.f; })) continue;
            writeCoverage(m.pixels, depth, r, v.data());
        }
    m.pixels.pruneEmpty();
    m.pixels.packGray();
    return m;
}

namespace {
// Alpha des pixels exacts du calque × cover(zone du document), par tuile
void scaleAlpha(Layer& layer, const std::function<std::vector<float>(Rect)>& cover)
{
    const std::shared_ptr<const DocumentColor> c = layer.pixels.color();
    const int n = c->format.channels();
    std::vector<std::pair<uint64_t, std::vector<float>>> covers;
    for (const auto& [key, t] : layer.pixels.tiles())
        covers.emplace_back(key, cover({layer.x + tileKeyX(key) * kTile, layer.y + tileKeyY(key) * kTile, kTile, kTile}));
    for (const auto& [key, v] : covers) {
        const Rect tile{tileKeyX(key) * kTile, tileKeyY(key) * kTile, kTile, kTile};
        mapNativeRows(layer.pixels, *c, tile, [&](float* px, int count, int, int y) {
            const float* m = v.data() + static_cast<size_t>(y - tile.y) * kTile;
            for (int x = 0; x < count; ++x, px += n) {
                px[n - 1] *= m[x];
                if (px[n - 1] <= 0.f) std::fill_n(px, n, 0.f);
            }
            return true;
        });
    }
    layer.pixels.pruneEmpty();
}
} // namespace

void applyLayerMask(Layer& layer, Rect canvas)
{
    if (!layer.mask) return;
    const LayerMask m = std::move(*layer.mask);
    layer.mask.reset();
    if (!m.shown()) return;
    if (layer.pixels.color()) {
        scaleAlpha(layer, [&](Rect r) {
            std::vector<float> v(static_cast<size_t>(r.w) * static_cast<size_t>(r.h));
            for (int y = 0; y < r.h; ++y) readEffectiveMaskRow(m, canvas, r.x, r.y + y, r.w, v.data() + static_cast<size_t>(y) * static_cast<size_t>(r.w));
            return v;
        });
        return;
    }
    std::vector<uint8_t> v(kTile);
    std::vector<uint64_t> emptied;
    for (const auto& [key, t] : layer.pixels.tiles()) {
        const int tx = tileKeyX(key), ty = tileKeyY(key);
        Tile& px = layer.pixels.writable(tx, ty);
        for (int y = 0; y < kTile; ++y) {
            readEffectiveMaskRow(m, canvas, layer.x + tx * kTile, layer.y + ty * kTile + y, kTile, v.data());
            uint8_t* p = px.at(0, y);
            for (int x = 0; x < kTile; ++x, p += 4)
                if (v[static_cast<size_t>(x)] != 255)
                    for (int k = 0; k < 4; ++k) p[k] = mul255(p[k], v[static_cast<size_t>(x)]);
        }
    }
    layer.pixels.pruneEmpty();
}

bool canApplyVectorMask(const Layer& l)
{
    if (!l.hasPixels() || l.shape || l.frame || l.video || l.background || !l.vmask || !l.vmask->enabled || (l.locks & LockAll)) return false;
    const auto live = [&](auto&& what) { return l.style && l.style->enabled && std::ranges::any_of(l.style->items, [&](const Effect& e) { return e.enabled && what(e); }); };
    const bool effects = live([](const Effect&) { return true; });
    if (!l.advanced.transparencyShapes && (l.advanced.knockout || effects)) return false;
    if (l.advanced.vmaskHidesEffects && effects) return false;
    return !live([](const Effect& e) { return e.kind == FxKind::GradientOverlay && e.gradient.align; });
}

void applyVectorMask(Layer& layer)
{
    if (!layer.vmask) return;
    auto aligned = alignedShapeMask(layer);
    const VectorMask m = aligned ? std::move(*aligned) : std::move(*layer.vmask);
    layer.alignEdges = false;
    layer.vmask.reset();
    layer.shape = false;
    if (!m.enabled) return;
    if (layer.pixels.color()) {
        scaleAlpha(layer, [&](Rect r) { return vectorMaskCoverageExact(m, r); });
        return;
    }
    for (const auto& [key, t] : layer.pixels.tiles()) {
        const int tx = tileKeyX(key), ty = tileKeyY(key);
        const std::vector<uint8_t> v = vectorMaskCoverage(m, {layer.x + tx * kTile, layer.y + ty * kTile, kTile, kTile});
        Tile& px = layer.pixels.writable(tx, ty);
        for (int y = 0; y < kTile; ++y) {
            uint8_t* p = px.at(0, y);
            for (int x = 0; x < kTile; ++x, p += 4) {
                const uint8_t f = v[static_cast<size_t>(y) * kTile + static_cast<size_t>(x)];
                if (f != 255)
                    for (int k = 0; k < 4; ++k) p[k] = mul255(p[k], f);
            }
        }
    }
    layer.pixels.pruneEmpty();
}

Mask selectionFromMask(const LayerMask& mask, int width, int height)
{
    if (width <= 0 || height <= 0) return {};
    std::vector<uint8_t> v(static_cast<size_t>(width) * height);
    for (int y = 0; y < height; ++y) readMaskRow(mask, 0, y, width, v.data() + static_cast<size_t>(y) * width);
    if (mask.inverted)
        for (uint8_t& p : v) p = static_cast<uint8_t>(255 - p);
    return Mask::fromBytes(width, height, v.data(), width);
}

Mask selectionFromLayer(const Layer& layer, int width, int height)
{
    if (width <= 0 || height <= 0) return {};
    std::vector<uint8_t> v(static_cast<size_t>(width) * height), row(static_cast<size_t>(width) * 4);
    for (int y = 0; y < height; ++y) {
        layer.pixels.readRect({-layer.x, y - layer.y, width, 1}, row.data(), static_cast<std::ptrdiff_t>(width) * 4);
        for (int x = 0; x < width; ++x) v[static_cast<size_t>(y) * width + x] = row[static_cast<size_t>(x) * 4 + 3];
    }
    return Mask::fromBytes(width, height, v.data(), width);
}

Layer maskAsLayer(const LayerMask& mask)
{
    Layer d;
    d.x = mask.x;
    d.y = mask.y;
    const uint8_t out = mask.outside();
    if (const std::shared_ptr<const DocumentColor> c = mask.pixels.color(); c && c->format.coverage) {
        d.pixels.setColor(c);
        for (const auto& [key, t] : mask.pixels.tiles()) {
            const std::shared_ptr<const NativePixels> in = nativeOf(t.get(), *c);
            auto diff = std::make_shared<NativePixels>(c->format);
            for (int i = 0; i < kTile * kTile; ++i) {
                const float v = std::clamp(readSample(in->px.data(), c->format.sample, i * 2), 0.f, 1.f);
                writeSample(diff->px.data(), c->format.sample, i * 2 + 1, out == 255 ? 1.f - v : v);
            }
            d.pixels.setTile(tileKeyX(key), tileKeyY(key), tileFromNative(std::move(diff), *c));
        }
        d.pixels.pruneEmpty();
        return d;
    }
    std::vector<uint8_t> row(kTile);
    for (const auto& [key, t] : mask.pixels.tiles()) {
        auto diff = std::make_shared<Tile>();
        for (int y = 0; y < kTile; ++y) {
            readCoverage(mask.pixels, tileKeyX(key) * kTile, tileKeyY(key) * kTile + y, kTile, row.data());
            uint8_t* d8 = diff->at(0, y);
            for (int x = 0; x < kTile; ++x) d8[x * 4 + 3] = static_cast<uint8_t>(out == 255 ? 255 - row[static_cast<size_t>(x)] : row[static_cast<size_t>(x)]);
        }
        d.pixels.setTile(tileKeyX(key), tileKeyY(key), std::move(diff));
    }
    d.pixels.pruneEmpty();
    return d;
}

void setMaskFromLayer(LayerMask& mask, const Layer& diff)
{
    const uint8_t out = mask.outside();
    mask.pixels.clear();
    mask.x = diff.x;
    mask.y = diff.y;
    if (const std::shared_ptr<const DocumentColor> c = mask.pixels.color(); c && c->format.coverage) {
        for (const auto& [key, t] : diff.pixels.tiles()) {
            const std::shared_ptr<const NativePixels> in = nativeOf(t.get(), *c);
            auto gray = std::make_shared<NativePixels>(c->format);
            for (int i = 0; i < kTile * kTile; ++i) {
                const float a = std::clamp(readSample(in->px.data(), c->format.sample, i * 2 + 1), 0.f, 1.f);
                writeSample(gray->px.data(), c->format.sample, i * 2, out == 255 ? 1.f - a : a);
                writeSample(gray->px.data(), c->format.sample, i * 2 + 1, 1.f);
            }
            mask.pixels.setTile(tileKeyX(key), tileKeyY(key), tileFromNative(std::move(gray), *c));
        }
        mask.pixels.pruneEmpty();
        mask.pixels.packGray();
        return;
    }
    for (const auto& [key, t] : diff.pixels.tiles()) {
        auto gray = std::make_shared<Tile>();
        for (size_t i = 0; i < t->px.size(); i += 4) {
            const uint8_t a = t->px[i + 3];
            gray->px[i] = gray->px[i + 1] = gray->px[i + 2] = static_cast<uint8_t>(out == 255 ? 255 - a : a);
            gray->px[i + 3] = 255;
        }
        mask.pixels.setTile(tileKeyX(key), tileKeyY(key), std::move(gray));
    }
    mask.pixels.pruneEmpty();
    mask.pixels.packGray();
}

Rgba8 maskGray(Rgba8 c)
{
    // Niveau de gris de PhotoCraft pour une couleur peinte sur un masque : 0,30 R + 0,59 V + 0,11 B, au plus proche
    // (au pair quand deux niveaux sont à égale distance)
    const unsigned v = 30u * c.r + 59u * c.g + 11u * c.b, r = v % 100u;
    const unsigned g = v / 100u + (r > 50u || (r == 50u && v / 100u % 2u == 1u) ? 1u : 0u);
    return {static_cast<uint8_t>(g), static_cast<uint8_t>(g), static_cast<uint8_t>(g), 255};
}

} // namespace img

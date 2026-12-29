// Tampons de retouche sur les valeurs exactes du document (règles de PhotoCraft, crates/engine-paint/src/cmd/
// retouch_cmds/dab.rs, crates/paint/src/bg_erase.rs et replace.rs) : Goutte d'eau, Netteté et Doigt travaillent couche par
// couche ; Densité, Éponge et Remplacement de couleur passent par le RVB, sauf là où une réponse propre au mode est mesurée.
#include "retouch.h"

#include "blendnative.h"
#include "paintnative.h"
#include "parallel.h"
#include "retouchkernels.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <optional>

namespace img {

using namespace retouch;

namespace {

using Rgb = std::array<float, 3>;

// Force d'un tampon telle qu'un passage totalise environ e, quel que soit l'espacement
float perDab(float e, float spacing) { return 1 - std::pow(1 - std::clamp(e, 0.f, 1.f), std::clamp(spacing, 0.01f, 1.f)); }

// Remplacement de couleur en Lab (PhotoCraft #11922, #33307) : une couleur (L de 0 à 100 ; a et b de −128 à 127) recolorée par une
// autre. La force d'une couleur est le plus grand de |a| et |b|. Teinte : la direction a, b de la couleur, à la force du pixel ;
// Saturation : l'inverse ; Couleur : ses a et b ; Luminosité : son L. Une couleur neutre (a et b sous un demi-pas) n'a pas de
// direction : un pixel neutre le reste en Saturation ; en Teinte, elle rend le pixel neutre à 8 bits et met a et b à sa force à 16
Rgb blendLab(BlendMode mode, bool eightBits, const Rgb& px, const Rgb& fg)
{
    const auto strength = [](const Rgb& c) { return std::max(std::abs(c[1]), std::abs(c[2])); };
    const auto atStrength = [&](const Rgb& c, float to) -> std::optional<Rgb> {
        const float from = strength(c);
        if (from < (eightBits ? 0.5f : 0.5f * 255 / 65535)) return std::nullopt;
        return Rgb{px[0], c[1] * to / from, c[2] * to / from};
    };
    switch (mode) {
    case BlendMode::Hue: {
        const float to = strength(px), none = eightBits ? 0 : to;
        return atStrength(fg, to).value_or(Rgb{px[0], none, none});
    }
    case BlendMode::Saturation: return atStrength(px, strength(fg)).value_or(px);
    case BlendMode::Luminosity: return {fg[0], px[1], px[2]};
    default: return {px[0], fg[1], fg[2]};
    }
}

// Densité, tons moyens à 50 % en RVB 32 bits : mesurée sur les valeurs linéaires, chaque couche pour elle
float linearMidtones(float v, float e, bool burn)
{
    if (!(v > 0 && v < 1)) return v;
    const float d = 1.34f * std::clamp(e, 0.f, 1.f) * v * v * std::pow(1 - v, 1.5f);
    return burn ? v - d : v + d;
}

// Densité − en RVB 32 bits : chaque gamme a sa courbe, à toute exposition, que « Protéger les tons » ne change pas ; le noir, le
// blanc et ce qui sort de 0 à 1 restent (PhotoCraft #33513)
float linearDodge(float v, float e, ToneRange range)
{
    if (!(v > 0 && v < 1)) return v;
    e = std::clamp(e, 0.f, 1.f);
    switch (range) {
    case ToneRange::Shadows: return v + 0.95f * e * std::pow(v, 1.15f) * std::pow(1 - v, 3.5f);
    case ToneRange::Highlights: return std::min(1.f, v * (1 + 0.5f * e * (1 - std::exp(-13 * std::pow(v, 3.3f)))));
    default: return linearMidtones(v, e, false);
    }
}

// Densité en 32 bits : une couleur plus claire que le blanc le reste
void dodgeBurnFloat(float c[3], float e, ToneRange range, bool burn, bool protect)
{
    if (protect && std::max({c[0], c[1], c[2]}) > 1) {
        if (const float l = luma(c); l > 1e-6f) {
            const float k = toneCurve(l, e, range, burn) / l;
            for (int i = 0; i < 3; ++i) c[i] *= k;
            return;
        }
        protect = false;
    }
    dodgeBurn(c, e, range, burn, protect, true);
}

// Éponge hors du RVB 8 et 16 bits ; hdr : la lumière au-delà du blanc n'est pas ramenée
void spongePlain(float c[3], float amount, bool saturate, bool vibrance, bool hdr)
{
    float a = std::clamp(amount, 0.f, 1.f);
    if (a <= 0) return;
    const float lo = std::min({c[0], c[1], c[2]}), hi = std::max({c[0], c[1], c[2]});
    if (vibrance) {
        const float s = hi <= 1e-6f ? 0.f : std::clamp((hi - lo) / hi, 0.f, 1.f);
        a *= saturate ? 1 - s : 0.25f + 0.75f * s;
    }
    const float l = luma(c), k = saturate ? 1 + a : 1 - a;
    for (int i = 0; i < 3; ++i) c[i] = l + (c[i] - l) * k;
    if (!hdr || hi <= 1) return compressGamut(c, l);
    const float low = std::min({c[0], c[1], c[2]});
    if (low < 0 && l - low > 1e-9f)
        for (int i = 0; i < 3; ++i) c[i] = l + (c[i] - l) * l / (l - low);
}

float chromaGain(float coverage) { return 1 - 0.2f * std::clamp(coverage, 0.f, 1.f); }

// Désaturer en RVB 32 bits : la saturation des valeurs linéaires baisse dans Oklab
void spongeOklab(float c[3], float coverage)
{
    const float l0 = std::cbrt(0.41222147f * c[0] + 0.53633255f * c[1] + 0.051445995f * c[2]);
    const float m0 = std::cbrt(0.2119035f * c[0] + 0.6806995f * c[1] + 0.10739696f * c[2]);
    const float s0 = std::cbrt(0.08830246f * c[0] + 0.28171885f * c[1] + 0.6299787f * c[2]);
    const float L = 0.21045426f * l0 + 0.7936178f * m0 - 0.004072047f * s0;
    float a = 1.9779985f * l0 - 2.4285922f * m0 + 0.4505937f * s0, b = 0.025904037f * l0 + 0.78277177f * m0 - 0.80867577f * s0;
    if (!(std::hypot(a, b) > 1e-6f)) return;
    a *= chromaGain(coverage), b *= chromaGain(coverage);
    const auto cube = [](float v) { return v * v * v; };
    const float l = cube(L + 0.39633778f * a + 0.21580376f * b), m = cube(L - 0.105561346f * a - 0.06385417f * b), s = cube(L - 0.08948418f * a - 1.2914855f * b);
    c[0] = 4.0767417f * l - 3.3077116f * m + 0.23096993f * s;
    c[1] = -1.268438f * l + 2.6097574f * m - 0.3413194f * s;
    c[2] = -0.0041960863f * l - 0.7034186f * m + 1.7076147f * s;
}

// Les couleurs d'un pixel d'après une couleur RVB du document, son alpha gardé
void putRgb(const DocumentColor& c, float* px, const float rgb[3])
{
    const auto a = static_cast<size_t>(c.format.colors());
    const PaintColor v = PaintColor::of(c, {rgb[0], rgb[1], rgb[2], px[a]});
    std::copy_n(v.native.begin(), a, px);
}

// Vers src à k, en prémultiplié (mix_premultiplied)
void mixTo(float* dst, const float* src, size_t a, float k)
{
    const float da = dst[a], sa = src[a], oa = da * (1 - k) + sa * k;
    for (size_t i = 0; i < a; ++i) dst[i] = oa > 0 ? (dst[i] * da * (1 - k) + src[i] * sa * k) / oa : dst[i] * (1 - k) + src[i] * k;
    dst[a] = oa;
}

// Ajoute à sums, pour count pixels, leurs couleurs fois leur alpha et leur alpha, au poids w
template <size_t N> void addWeightedPixels(float* sums, const float* px, size_t count, float w)
{
    for (size_t i = 0; i < count; ++i, sums += N, px += N) {
        const float k = w * px[N - 1];
        for (size_t q = 0; q + 1 < N; ++q) sums[q] += k * px[q];
        sums[N - 1] += k;
    }
}
void addWeighted(float* sums, const float* px, size_t count, size_t n, float w)
{
    if (n == 2) return addWeightedPixels<2>(sums, px, count, w);
    if (n == 4) return addWeightedPixels<4>(sums, px, count, w);
    addWeightedPixels<5>(sums, px, count, w);
}

// Goutte d'eau : px va vers la moyenne de ses voisins à k ; b : la somme de leurs couleurs fois leur alpha, et de leurs alphas
void soften(const DocumentColor& c, BlendMode mode, float k, float* px, float* b)
{
    if (k <= 0) return;
    const PixelFormat f = c.format;
    const auto a = static_cast<size_t>(f.colors());
    for (size_t q = 0; q < a; ++q) b[q] = b[a] > 1e-6f ? b[q] / b[a] : px[q];
    if (mode == BlendMode::Normal) return mixTo(px, b, a, k);
    // Mode : la couleur floutée se combine au pixel comme une couleur de peinture ; l'alpha se floute comme en Normal
    const PxF d = pixelToRgba(f, px, c.cmyk.get()), s = pixelToRgba(f, b, c.cmyk.get());
    const float da = px[a], sa = b[a], oa = da * (1 - k) + sa * k;
    const Rgb cb{d[0], d[1], d[2]}, cs{s[0], s[1], s[2]};
    const Rgb blended = da > 0 ? blendExact(mode, cb, cs, BlendSpace::of(f)) : cs;
    float t[3];
    bool same = true;
    for (size_t q = 0; q < 3; ++q) {
        const float v = blended[q] * da + cs[q] * (1 - da);
        same = same && std::abs(v - cb[q]) <= (f.mode == ColorMode::Rgb ? 0.f : 1e-6f);
        t[q] = oa > 0 ? (cb[q] * da * (1 - k) + v * sa * k) / oa : cb[q] * (1 - k) + cs[q] * k;
    }
    if (!same) putRgb(c, px, t);
    px[a] = oa;
}

// La même en mode Normal, de count pixels d'une ligne quand eux et leurs voisins sont opaques : les alphas valent 1, et le
// restent. above, own, below : les lignes, à partir du premier pixel ; out reçoit le résultat
template <size_t N> void softenOpaque(const float* above, const float* own, const float* below, const float* cov, float strength, size_t count, float* out)
{
    constexpr auto n = static_cast<std::ptrdiff_t>(N);
    for (size_t i = 0; i < count; ++i, above += n, own += n, below += n, out += n) {
        const float k = cov[i] * strength, rest = 1 - k;
        float b[N];
        for (std::ptrdiff_t q = 0; q < n; ++q) // les neuf voisins dans l'ordre de addWeighted
            b[q] = 0.0f + 0.0625f * above[q - n] + 0.125f * above[q] + 0.0625f * above[q + n] + 0.125f * own[q - n] + 0.25f * own[q] + 0.125f * own[q + n] +
                   0.0625f * below[q - n] + 0.125f * below[q] + 0.0625f * below[q + n];
        for (size_t q = 0; q < N; ++q) out[q] = own[q] * rest + b[q] * k;
        out[N - 1] = 1;
    }
}

// La valeur telle que le document la garde
float stored(SampleType s, float v)
{
    uint8_t bytes[4] = {};
    writeSample(bytes, s, 0, v);
    return readSample(bytes, s, 0);
}

} // namespace

namespace {
// fn(tx, ty, partie de local dans la tuile) sur chaque tuile, réparties quand la zone est grande
template <class F> void eachTile(Rect local, F fn)
{
    const int tx0 = floorDiv(local.x, kTile), ty0 = floorDiv(local.y, kTile), across = floorDiv(local.right() - 1, kTile) - tx0 + 1;
    const auto tiles = static_cast<size_t>(across) * static_cast<size_t>(floorDiv(local.bottom() - 1, kTile) - ty0 + 1);
    const auto one = [&](size_t i) {
        const int tx = tx0 + static_cast<int>(i) % across, ty = ty0 + static_cast<int>(i) / across;
        fn(tx, ty, local.intersected({tx * kTile, ty * kTile, kTile, kTile}));
    };
    if (static_cast<int64_t>(local.w) * local.h >= 40000) parallelFor(tiles, one);
    else
        for (size_t i = 0; i < tiles; ++i) one(i);
}
} // namespace

void RetouchStroke::readWork(Rect r, float* out)
{
    const Plane& from = seen_ ? *seen_ : layer_;
    const auto n = static_cast<size_t>(exact_->format.channels());
    const Rect local = r.translated(-from.x, -from.y);
    std::mutex creation;
    eachTile(local, [&](int tx, int ty, Rect part) {
        const Rect tile{tx * kTile, ty * kTile, kTile, kTile};
        std::vector<float>* found;
        {
            const std::scoped_lock held(creation);
            found = &work_[tileKey(tx, ty)];
        }
        std::vector<float>& t = *found;
        if (t.empty()) {
            t.resize(static_cast<size_t>(kTile) * kTile * n);
            readNative(from.pixels, *exact_, tile, t.data());
        }
        for (int y = part.y; y < part.bottom(); ++y)
            std::copy_n(&t[(static_cast<size_t>(y - tile.y) * kTile + static_cast<size_t>(part.x - tile.x)) * n], static_cast<size_t>(part.w) * n,
                        out + (static_cast<size_t>(y - local.y) * static_cast<size_t>(local.w) + static_cast<size_t>(part.x - local.x)) * n);
    });
}

void RetouchStroke::writeWork(Rect r, const float* in)
{
    const Plane& from = seen_ ? *seen_ : layer_;
    const auto n = static_cast<size_t>(exact_->format.channels());
    const Rect local = r.translated(-from.x, -from.y);
    eachTile(local, [&](int tx, int ty, Rect part) {
        std::vector<float>& t = work_.at(tileKey(tx, ty)); // déjà lue par readWork
        for (int y = part.y; y < part.bottom(); ++y)
            std::copy_n(in + (static_cast<size_t>(y - local.y) * static_cast<size_t>(local.w) + static_cast<size_t>(part.x - local.x)) * n,
                        static_cast<size_t>(part.w) * n, &t[(static_cast<size_t>(y - ty * kTile) * kTile + static_cast<size_t>(part.x - tx * kTile)) * n]);
    });
}

void RetouchStroke::readBase(Rect r, float* out) const
{
    const Plane& from = seen_ ? *seen_ : layer_;
    readNativeBands(base_, *exact_, r.translated(-from.x, -from.y), out);
}

Rect RetouchStroke::blurExact(Rect box, const std::vector<float>& cov, const std::function<bool(Rect)>& cover)
{
    const DocumentColor& c = *exact_;
    const auto n = static_cast<size_t>(c.format.channels()), a = n - 1;
    const Rect local = box.translated(-layer_.x, -layer_.y); // tout ce qui suit est dans le repère du calque
    const Rect area = Rect{box.x - 1, box.y - 1, box.w + 2, box.h + 2}.intersected(clip_).translated(-layer_.x, -layer_.y);
    const int tx0 = floorDiv(area.x, kTile), ty0 = floorDiv(area.y, kTile), across = floorDiv(area.right() - 1, kTile) - tx0 + 1;
    const auto tiles = static_cast<size_t>(across) * static_cast<size_t>(floorDiv(area.bottom() - 1, kTile) - ty0 + 1);
    constexpr auto kSide = static_cast<size_t>(kTile);
    // La copie de travail de chaque tuile, et ses bords d'avant ce tampon : ce que les tuiles voisines en lisent
    struct Piece {
        std::vector<float>* work;
        std::vector<float> top, bottom, left, right;
        bool covered = false;
    };
    std::vector<Piece> pieces(tiles);
    const auto rectOf = [&](size_t i) { return Rect{(tx0 + static_cast<int>(i) % across) * kTile, (ty0 + static_cast<int>(i) / across) * kTile, kTile, kTile}; };
    for (size_t i = 0; i < tiles; ++i) pieces[i].work = &work_[tileKey(rectOf(i).x / kTile, rectOf(i).y / kTile)];
    const auto prepare = [&](size_t i) {
        Piece& p = pieces[i];
        const Rect tile = rectOf(i);
        std::vector<float>& w = *p.work;
        if (w.empty()) {
            w.resize(kSide * kSide * n);
            readNative(layer_.pixels, c, tile, w.data());
        }
        p.top.assign(w.begin(), w.begin() + static_cast<std::ptrdiff_t>(kSide * n));
        p.bottom.assign(w.end() - static_cast<std::ptrdiff_t>(kSide * n), w.end());
        p.left.resize(kSide * n);
        p.right.resize(kSide * n);
        for (size_t y = 0; y < kSide; ++y) {
            std::copy_n(&w[y * kSide * n], n, &p.left[y * n]);
            std::copy_n(&w[(y * kSide + kSide - 1) * n], n, &p.right[y * n]);
        }
        if (const Rect part = local.intersected(tile); !part.empty()) p.covered = cover(part.translated(layer_.x, layer_.y));
    };
    std::mutex creation;
    const auto lay = [&](size_t i) {
        if (!pieces[i].covered) return;
        const Rect tile = rectOf(i), part = local.intersected(tile);
        const auto w = static_cast<size_t>(part.w);
        std::vector<float>& work = *pieces[i].work;
        // Une ligne d'avant le tampon, un pixel de plus de chaque côté ; hors de l'image, le bord se répète. Rend vrai si tout y est opaque
        const auto fetch = [&](int y, std::vector<float>& row) {
            row.resize((w + 2) * n);
            y = std::clamp(y, area.y, area.bottom() - 1);
            const size_t line = y < tile.y ? i - static_cast<size_t>(across) : y >= tile.bottom() ? i + static_cast<size_t>(across) : i;
            const auto ly = static_cast<size_t>(y - rectOf(line).y);
            const float* const inside = line == i ? &work[ly * kSide * n] : line < i ? pieces[line].bottom.data() : pieces[line].top.data();
            std::copy_n(inside + static_cast<size_t>(part.x - tile.x) * n, w * n, &row[n]);
            const auto side = [&](int x, float* o) {
                x = std::clamp(x, area.x, area.right() - 1);
                if (x < tile.x) std::copy_n(&pieces[line - 1].right[ly * n], n, o);
                else if (x >= tile.right()) std::copy_n(&pieces[line + 1].left[ly * n], n, o);
                else std::copy_n(inside + static_cast<size_t>(x - tile.x) * n, n, o);
            };
            side(part.x - 1, row.data());
            side(part.right(), &row[(w + 1) * n]);
            bool opaque = true;
            for (size_t x = 0; x < w + 2; ++x) opaque &= row[x * n + a] == 1.f;
            return opaque;
        };
        thread_local std::array<std::vector<float>, 3> rows;
        thread_local std::vector<float> sums, out;
        std::array<bool, 3> opaque;
        const auto at = [&](int y) { return static_cast<size_t>(y - part.y + 1) % 3; }; // la ligne y - 1 cède sa place à y + 2
        opaque[at(part.y - 1)] = fetch(part.y - 1, rows[at(part.y - 1)]);
        opaque[at(part.y)] = fetch(part.y, rows[at(part.y)]);
        out.resize(w * n);
        std::optional<NativeTileWriter> writer;
        bool there;
        {
            const std::scoped_lock held(creation);
            there = layer_.pixels.tile(tile.x / kTile, tile.y / kTile) != nullptr;
        }
        for (int y = part.y; y < part.bottom(); ++y) {
            opaque[at(y + 1)] = fetch(y + 1, rows[at(y + 1)]);
            const float* const lines[3] = {&rows[at(y - 1)][n], &rows[at(y)][n], &rows[at(y + 1)][n]};
            const float* const covered = &cov[static_cast<size_t>(y - local.y) * static_cast<size_t>(local.w) + static_cast<size_t>(part.x - local.x)];
            float* const kept = &work[(static_cast<size_t>(y - tile.y) * kSide + static_cast<size_t>(part.x - tile.x)) * n];
            for (size_t x = 0, end; x < w; x = end) { // d'une suite de pixels couverts à la prochaine
                end = x + 1;
                if (!(covered[x] > 0)) continue;
                while (end < w && covered[end] > 0) ++end;
                const size_t count = end - x;
                float* const to = &out[x * n];
                if (opaque == std::array{true, true, true} && s_.mode == BlendMode::Normal && s_.strength > 0) {
                    const auto fast = n == 2 ? softenOpaque<2> : n == 4 ? softenOpaque<4> : softenOpaque<5>;
                    fast(lines[0] + x * n, lines[1] + x * n, lines[2] + x * n, covered + x, s_.strength, count, to);
                } else {
                    static constexpr float kW[3] = {0.25f, 0.5f, 0.25f};
                    sums.assign(count * n, 0.f);
                    for (size_t dy = 0; dy < 3; ++dy)
                        for (size_t dx = 0; dx < 3; ++dx) addWeighted(sums.data(), lines[dy] + (x + dx) * n - n, count, n, kW[dx] * kW[dy]);
                    std::copy_n(lines[1] + x * n, count * n, to);
                    for (size_t q = 0; q < count; ++q) {
                        soften(c, s_.mode, covered[x + q] * s_.strength, to + q * n, &sums[q * n]);
                        if (keepAlpha_) to[q * n + a] = lines[1][(x + q) * n + a];
                    }
                }
                std::copy_n(to, count * n, kept + x * n);
                size_t first = 0;
                if (!writer && !there) // rien à poser sur du vide
                    while (first < count && to[first * n + a] <= 0) ++first;
                if (first == count) continue;
                if (!writer) writer.emplace(layer_.pixels, c, tile.x / kTile, tile.y / kTile, &creation);
                writer->setRow(part.x + static_cast<int>(x + first) - tile.x, y - tile.y, static_cast<int>(count - first), to + first * n);
            }
        }
    };
    const auto anywhere = [&] { return std::ranges::any_of(pieces, [](const Piece& p) { return p.covered; }); };
    parallelPhases(static_cast<int64_t>(box.w) * box.h >= 40000, tiles, prepare, anywhere, tiles, lay);
    return anywhere() ? box : Rect{};
}

Rect RetouchStroke::dabExact(Rect box, const std::vector<float>& cov, const std::vector<float>& mods, const DabAt& at)
{
    const DocumentColor& c = *exact_;
    const PixelFormat f = c.format;
    const auto n = static_cast<size_t>(f.channels()), a = n - 1;
    const bool real = f.sample == SampleType::F32, rgbMode = f.mode == ColorMode::Rgb;
    const int bw = box.w, bh = box.h;
    const size_t count = cov.size();

    int halo = 0;
    if (s_.kind == RetouchKind::Blur || s_.kind == RetouchKind::Sharpen) halo = 1;
    if (s_.kind == RetouchKind::Sharpen && s_.protectDetail) halo = static_cast<int>(std::ceil(kProtectSigma * 3)) + 1;
    const Rect area = Rect{box.x - halo, box.y - halo, box.w + 2 * halo, box.h + 2 * halo}.intersected(clip_);
    const int aw = area.w, ah = area.h;
    std::vector<float>& work = working_;
    work.resize(static_cast<size_t>(aw) * static_cast<size_t>(ah) * n);
    readWork(area, work.data());
    const auto workAt = [&](int x, int y) -> const float* { // coordonnées de la zone, bord répété
        return &work[(static_cast<size_t>(std::clamp(y, 0, ah - 1)) * static_cast<size_t>(aw) + static_cast<size_t>(std::clamp(x, 0, aw - 1))) * n];
    };
    const int hx = box.x - area.x, hy = box.y - area.y;
    std::vector<float>& out = result_;
    out.resize(count * n);
    std::vector<float> orig;
    parallelRows(bh, count, [&](int y) { std::copy_n(workAt(hx, hy + y), static_cast<size_t>(bw) * n, &out[static_cast<size_t>(y) * static_cast<size_t>(bw) * n]); });
    // Hors RVB 8 bits, Netteté et Doigt travaillent toujours en mode Normal.
    // La sélection dose Densité à la fin ; un pointeur immobile s'arrête d'après la couleur du début
    const bool held = at.timed && s_.kind == RetouchKind::Dodge && s_.range == ToneRange::Highlights;
    const bool tone = (s_.kind == RetouchKind::Dodge || s_.kind == RetouchKind::Burn) && (!selection_.empty() || held);
    if (tone || s_.kind == RetouchKind::BackgroundErase || s_.kind == RetouchKind::ColorReplace) {
        orig.resize(count * n);
        readBase(box, orig.data());
    }
    const auto each = [&](auto fn) { // ligne par ligne, sur plusieurs cœurs : fn ne change que ce qui est à son pixel
        parallelRows(bh, count, [&](int y) {
            for (int x = 0; x < bw; ++x)
                if (const size_t i = static_cast<size_t>(y) * static_cast<size_t>(bw) + static_cast<size_t>(x); cov[i] > 0) fn(i, x, y, &out[i * n]);
        });
    };
    const auto rgba = [&](const float* px) { return pixelToRgba(f, px, c.cmyk.get()); };
    const int scx = static_cast<int>(std::floor(at.x)), scy = static_cast<int>(std::floor(at.y));
    const float tolerance = std::clamp(s_.tolerance, 0.f, 1.f) * (s_.pressureTolerance ? std::clamp(at.pressure, 0.f, 1.f) : 1.f);
    const auto baseAt = [&](int x, int y) {
        std::array<float, 5> p{};
        readBase({x, y, 1, 1}, p.data());
        return p;
    };
    // Le calque prend les pixels couverts ; rowOf(x, y, w) : les valeurs de w pixels d'une ligne du tampon, depuis (x, y)
    const Rect local = box.translated(-layer_.x, -layer_.y);
    const auto lay = [&](auto rowOf) {
        std::mutex creation;
        eachTile(local, [&](int tx, int ty, Rect part) {
            std::optional<NativeTileWriter> writer;
            bool there;
            {
                const std::scoped_lock held(creation);
                there = layer_.pixels.tile(tx, ty) != nullptr;
            }
            for (int y = part.y; y < part.bottom(); ++y) {
                const float* px = rowOf(part.x - local.x, y - local.y, part.w);
                const float* covered = &cov[static_cast<size_t>(y - local.y) * static_cast<size_t>(bw) + static_cast<size_t>(part.x - local.x)];
                for (int x = part.x; x < part.right(); ++x, px += n) {
                    if (*covered++ <= 0) continue;
                    if (!writer) {
                        if (px[a] <= 0 && !there) continue; // rien à poser sur du vide
                        writer.emplace(layer_.pixels, c, tx, ty, &creation);
                    }
                    writer->set(x - tx * kTile, y - ty * kTile, px);
                }
            }
        });
    };
    const auto swatch = [&](Rgba8 v) { return PaintColor::fromSrgb(c, {v.r / 255.f, v.g / 255.f, v.b / 255.f, 1.f}); };

    switch (s_.kind) {
    case RetouchKind::Dodge:
    case RetouchKind::Burn: {
        const bool burn = s_.kind == RetouchKind::Burn;
        // Réponses mesurées à 50 % sur les tons moyens : un gris 8 bits, et Densité + en RVB 32 bits ; Densité − y a ses courbes
        const bool byLuma = !rgbMode || (s_.someChannels && !burn);
        const bool bounded = !burn && s_.range == ToneRange::Highlights && s_.protectTones && !byLuma && !real;
        const bool measured = s_.range == ToneRange::Midtones && s_.protectTones && std::abs(s_.exposure - 0.5f) < 1e-4f;
        const GreyTone grey = a == 1 || rgbMode ? greyTone(s_, a == 1, f.sample) : GreyTone::None;
        const bool lighter = !burn && real && rgbMode && grey == GreyTone::None;
        const bool linear = burn && measured && real && rgbMode;
        const auto curve = [&](float* t, float e) {
            if (real) dodgeBurnFloat(t, e, s_.range, burn, s_.protectTones);
            else dodgeBurn(t, e, s_.range, burn, s_.protectTones, byLuma);
        };
        const auto toned = [&](float* t) {
            if (grey != GreyTone::None)
                for (int q = 0; q < 3; ++q) t[q] = singleChannelTone(t[q], s_.exposure, s_.range, burn);
            else if (lighter)
                for (int q = 0; q < 3; ++q) t[q] = linearDodge(t[q], s_.exposure, s_.range);
            else if (linear)
                for (int q = 0; q < 3; ++q) t[q] = linearMidtones(t[q], s_.exposure, burn);
            else curve(t, s_.exposure);
        };
        const auto limit = [&](float* t) {
            if (lighter) {
                for (int q = 0; q < 3; ++q) t[q] = linearDodge(t[q], 1, s_.range);
                return;
            }
            if (grey != GreyTone::Any) return curve(t, 1);
            for (int q = 0; q < 3; ++q) t[q] = singleChannelTone(t[q], 1, s_.range, burn);
        };
        // La courbe mesurée en 32 bits laisse une couche à 0, à 1 ou plus claire que le blanc, que la limite change : les tampons
        // suivants prennent la part de la courbe ordinaire, et le trait arrive à sa limite
        const auto later = [&](float* t) {
            if (linear) curve(t, s_.exposure);
            return linear;
        };
        const ToneDab how{.repeat = at.repeat, .pastLimit = at.timed && !burn, .real = real, .least = s_.protectTones && !burn && !lighter && grey == GreyTone::None ? s_.exposure : 0};
        const StrokeCells cells(tones_, box.translated(-layer_.x, -layer_.y));
        each([&](size_t i, int x, int y, float* px) {
            const PxF v = rgba(px);
            float o[3] = {v[0], v[1], v[2]};
            if (s_.ink)
                for (float& q : o) q = 1 - q;
            TonePixel& p = cells.at(box.x + x - layer_.x, box.y + y - layer_.y);
            const auto held = [&](float* now) {
                if (!bounded) return;
                const PxF was = rgba(&orig[i * n]);
                boundHeldDodge(now, was.data());
            };
            if (!buildUpTone(p, o, cov[i], how, toned, limit, later, held)) return; // un pixel que rien ne change garde sa valeur exacte
            float t[3] = {p.now[0], p.now[1], p.now[2]};
            if (s_.ink)
                for (float& q : t) q = 1 - q;
            putRgb(c, px, t);
            if (const uint8_t sel = selection_.empty() ? 255 : selection_.at(box.x + x, box.y + y); sel < 255)
                for (size_t q = 0; q < a; ++q) px[q] = orig[i * n + q] + (px[q] - orig[i * n + q]) * (static_cast<float>(sel) / 255.f);
        });
        break;
    }
    case RetouchKind::Sponge: {
        const bool half = s_.vibrance && std::abs(b_.flow - 0.5f) < 1e-4f; // réglages des réponses mesurées
        const auto strength = [&](float k) { return at.first ? k : perDab(k, b_.spacing); };
        const auto onRgb = [&](auto fn) {
            each([&](size_t i, int, int, float* px) {
                const PxF v = rgba(px);
                float t[3] = {v[0], v[1], v[2]};
                fn(t, cov[i]);
                putRgb(c, px, t);
            });
        };
        if (half && a == 1 && f.sample == SampleType::U8) {
            each([&](size_t i, int, int, float* px) { px[0] = spongeSingleChannel(px[0], strength(cov[i]), s_.saturate); });
        } else if (half && !s_.saturate && rgbMode && real) {
            onRgb([&](float* t, float k) { spongeOklab(t, strength(k)); });
        } else if (half && !s_.saturate && f.mode == ColorMode::Lab) {
            each([&](size_t i, int, int, float* px) {
                const float g = chromaGain(strength(cov[i]));
                for (int k = 1; k < 3; ++k) px[k] = ((px[k] * 255 - 128) * g + 128) / 255;
            });
        } else if (rgbMode && !real) {
            onRgb([&](float* t, float k) { spongeRgb(t, k, b_.spacing, s_.saturate, s_.vibrance); });
        } else if (a > 1) { // un gris n'a pas de saturation
            onRgb([&](float* t, float k) { spongePlain(t, perDab(k * 0.5f, b_.spacing), s_.saturate, s_.vibrance, real); });
        }
        break;
    }
    case RetouchKind::Blur: {
        // Les sommes d'une ligne entière d'abord : les bords répétés n'y coûtent un détour qu'aux deux bouts
        const auto sumsOfRow = [&](int y, int from, int to, float* sums) {
            static constexpr float kW[3] = {0.25f, 0.5f, 0.25f};
            std::fill(sums + static_cast<size_t>(from) * n, sums + static_cast<size_t>(to) * n, 0.f);
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    const float w = kW[dx + 1] * kW[dy + 1];
                    const int lo = std::clamp(-hx - dx, from, to), hi = std::clamp(aw - hx - dx, lo, to);
                    for (int x = from; x < lo; ++x) addWeighted(sums + static_cast<size_t>(x) * n, workAt(hx + x + dx, hy + y + dy), 1, n, w);
                    if (lo < hi) addWeighted(sums + static_cast<size_t>(lo) * n, workAt(hx + lo + dx, hy + y + dy), static_cast<size_t>(hi - lo), n, w);
                    for (int x = hi; x < to; ++x) addWeighted(sums + static_cast<size_t>(x) * n, workAt(hx + x + dx, hy + y + dy), 1, n, w);
                }
        };
        parallelRows(bh, count, [&](int y) {
            thread_local std::vector<float> sums;
            const size_t first = static_cast<size_t>(y) * static_cast<size_t>(bw);
            int from = 0, to = bw;
            while (from < to && !(cov[first + static_cast<size_t>(from)] > 0)) ++from;
            while (to > from && !(cov[first + static_cast<size_t>(to - 1)] > 0)) --to;
            if (from == to) return;
            sums.resize(static_cast<size_t>(bw) * n);
            sumsOfRow(y, from, to, sums.data());
            for (int x = from; x < to; ++x)
                if (const size_t i = first + static_cast<size_t>(x); cov[i] > 0) soften(c, s_.mode, cov[i] * s_.strength, &out[i * n], &sums[static_cast<size_t>(x) * n]);
        });
        break;
    }
    case RetouchKind::Sharpen: {
        // L'alpha ne se renforce qu'en 8 bits
        const auto keep = [&](float* px, const float* was) {
            if (f.sample != SampleType::U8 || s_.protectDetail) px[a] = was[a];
            if (!real)
                for (size_t q = 0; q < n; ++q) px[q] = std::clamp(px[q], 0.f, 1.f);
        };
        if (!s_.protectDetail) {
            each([&](size_t i, int x, int y, float* px) {
                const float k = cov[i] * s_.strength;
                if (k <= 0) return;
                float sum[5] = {};
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        if (!dx && !dy) continue;
                        const float* p = workAt(hx + x + dx, hy + y + dy);
                        for (size_t q = 0; q < a; ++q) sum[q] += p[a] * p[q];
                        sum[a] += p[a];
                    }
                const float* own = workAt(hx + x, hy + y);
                if (sum[a] > 1e-6f)
                    for (size_t q = 0; q < a; ++q) px[q] += 0.5f * (own[q] - sum[q] / sum[a]) * k;
                px[a] += 0.5f * (own[a] - sum[a] / 8) * k;
                keep(px, own);
            });
        } else {
            const int kr = static_cast<int>(std::ceil(kProtectSigma * 3));
            std::vector<float> kernel(static_cast<size_t>(2 * kr + 1));
            float ks = 0;
            for (int i = -kr; i <= kr; ++i) ks += kernel[static_cast<size_t>(i + kr)] = std::exp(-static_cast<float>(i * i) / (2 * kProtectSigma * kProtectSigma));
            for (float& v : kernel) v /= ks;
            std::vector<float> h(work.size(), 0.f);
            parallelRows(ah, static_cast<size_t>(aw) * static_cast<size_t>(ah), [&](int y) {
                for (int x = 0; x < aw; ++x) {
                    float* o = &h[(static_cast<size_t>(y) * static_cast<size_t>(aw) + static_cast<size_t>(x)) * n];
                    for (int i = -kr; i <= kr; ++i) {
                        const float* p = workAt(x + i, y);
                        const float w = kernel[static_cast<size_t>(i + kr)];
                        for (size_t q = 0; q < a; ++q) o[q] += w * p[a] * p[q];
                        o[a] += w * p[a];
                    }
                }
            });
            each([&](size_t i, int x, int y, float* px) {
                const float k = cov[i] * s_.strength * detailShare_;
                if (k <= 0) return;
                float bl[5] = {};
                for (int j = -kr; j <= kr; ++j) {
                    const float* p = &h[(static_cast<size_t>(std::clamp(hy + y + j, 0, ah - 1)) * static_cast<size_t>(aw) + static_cast<size_t>(hx + x)) * n];
                    for (size_t q = 0; q < n; ++q) bl[q] += kernel[static_cast<size_t>(j + kr)] * p[q];
                }
                if (bl[a] > 1e-6f)
                    for (size_t q = 0; q < a; ++q) {
                        const float d = px[q] - bl[q] / bl[a];
                        px[q] += d * kProtectLimit / (kProtectLimit + std::abs(d)) * k;
                    }
                keep(px, workAt(hx + x, hy + y));
            });
        }
        break;
    }
    case RetouchKind::BackgroundErase: {
        std::array<float, 5> sampled{};
        bool found = false;
        const auto hotspot = [&] {
            if (!clip_.contains(scx, scy)) return false;
            sampled = baseAt(scx, scy);
            return sampled[a] > 0;
        };
        if (s_.sampling == ReplaceSampling::BackgroundSwatch) {
            const PaintColor back = swatch(s_.swatch);
            sampled = back.native;
            // Des encres choisies se comparent telles que le document les garde (PhotoCraft #12352)
            for (size_t i = 0; back.picked && i < a; ++i) sampled[i] = stored(f.sample, sampled[i]);
            sampled[a] = 1;
            found = true;
        } else if (s_.sampling == ReplaceSampling::Once) {
            if (!onceTaken_) {
                if (hotspot()) onceExact_ = sampled;
                onceTaken_ = true;
            }
            found = onceExact_.has_value();
            if (found) sampled = *onceExact_;
        } else {
            found = hotspot();
        }
        if (!found) break;
        // Écart : plus forte hausse et plus forte baisse des couches du document ; en Lab, le plus grand écart d'une seule couche
        // (PhotoCraft #33262)
        const auto spread = [a, lab = f.mode == ColorMode::Lab](const float* p, const float* q) {
            float up = 0, down = 0;
            for (size_t i = 0; i < a; ++i) up = std::max(up, p[i] - q[i]), down = std::max(down, q[i] - p[i]);
            return lab ? std::max(up, down) : up + down;
        };
        const float sampleAlpha = s_.protectForeground || real ? 1.f : sampled[a];
        const auto distance = [&](const float* p) { return std::max(spread(p, sampled.data()), p[a] - 2 * sampleAlpha); };
        float tol = tolerance;
        if (s_.protectForeground) {
            std::array<float, 5> fg = swatch(s_.finger).native;
            for (size_t i = 0; i < a; ++i) fg[i] = stored(f.sample, fg[i]);
            const float limit = spread(sampled.data(), fg.data());
            if (!(limit > 0)) break;
            tol = std::min(tol, limit);
        }
        std::vector<float> reach(count, 0.f), weight(count, 0.f);
        each([&](size_t i, int, int, const float* px) {
            const float* o = &orig[i * n];
            if (o[a] <= 0) return;
            reach[i] = gradedWeight(distance(o), tol);
            if (px[a] > 0) weight[i] = gradedWeight(distance(px), tol);
        });
        if (s_.limits != ReplaceLimits::Discontiguous) {
            const int sx = std::clamp(scx - box.x, 0, bw - 1), sy = std::clamp(scy - box.y, 0, bh - 1);
            limitWeights(weight, reach, bw, bh, sx, sy, s_.limits == ReplaceLimits::Contiguous);
            if (s_.limits == ReplaceLimits::FindEdges) {
                // Rechercher les contours : ce qui est derrière une marche de couleur est mieux gardé (PhotoCraft #18062)
                std::vector<float> colors(count * a), alpha(count);
                for (size_t i = 0; i < count; ++i) {
                    std::copy_n(&orig[i * n], a, &colors[i * a]);
                    alpha[i] = orig[i * n + a];
                }
                std::vector<float> current(count * n);
                each([&](size_t i, int, int, const float* px) { std::copy_n(px, n, &current[i * n]); });
                const std::vector<uint8_t> near = nearSideOfEdges(reach, colors, alpha, static_cast<int>(a), bw, bh, sx, sy);
                weakenBeyondEdges(weight, near, bw, bh, tol, [&](size_t i) { return distance(&current[i * n]); });
            }
        }
        each([&](size_t i, int, int, float* px) {
            const float k = cov[i] * weight[i];
            if (k <= 0) return;
            const float keep = 1 - std::min(k, 1.f);
            px[a] *= keep;
            if (px[a] <= 0 || keep <= 0) {
                std::fill_n(px, n, 0.f);
                return;
            }
            for (size_t q = 0; q < a; ++q) // décontamination : la part enlevée était la couleur échantillonnée
                px[q] = std::clamp((px[q] - sampled[q] * (1 - keep)) / keep, 0.f, real ? std::max(px[q], 1.f) : 1.f);
        });
        break;
    }
    case RetouchKind::ColorReplace: {
        PxF sample;
        if (s_.sampling == ReplaceSampling::BackgroundSwatch) sample = swatch(s_.swatch).rgba;
        else if (s_.sampling == ReplaceSampling::Once && once_) sample = *once_;
        else sample = rgba(baseAt(std::clamp(scx, clip_.x, clip_.right() - 1), std::clamp(scy, clip_.y, clip_.bottom() - 1)).data());
        if (s_.sampling == ReplaceSampling::Once) once_ = sample;
        if (outsideSelection(scx, scy)) break;
        const bool byEdges = s_.antialias && s_.limits == ReplaceLimits::FindEdges; // PhotoCraft #33286
        std::vector<float> weight(count, 0.f), colors(byEdges ? count * 4 : 0);
        const auto weigh = [&](size_t i) {
            if (underTip_.empty() ? cov[i] <= 0 : !underTip_[i]) return;
            const float* o = &orig[i * n];
            if (o[a] <= 0) return;
            const PxF p = rgba(o);
            if (std::isnan(p[0]) || std::isnan(p[1]) || std::isnan(p[2])) return; // sans couleur : il ne ressemble à rien
            // Plus forte hausse et plus forte baisse : les écarts opposés s'ajoutent (PhotoCraft #33074)
            const auto [low, high] = std::minmax({0.f, p[0] - sample[0], p[1] - sample[1], p[2] - sample[2]});
            const float d = high - low;
            if (d <= tolerance) weight[i] = byEdges ? replaceStrength(d, tolerance) : s_.antialias && tolerance > 0 ? std::clamp(1 - std::pow(d / tolerance, 1.15f), 0.f, 1.f) : 1.f;
        };
        parallelRows(bh, count, [&](int y) {
            for (size_t i = static_cast<size_t>(y) * static_cast<size_t>(bw), end = i + static_cast<size_t>(bw); i < end; ++i) weigh(i);
        });
        if (byEdges) {
            for (size_t i = 0; i < count; ++i) std::ranges::copy(rgba(&orig[i * n]), &colors[i * 4]);
            limitByEdges(weight, colors, bw, bh, std::clamp(scx - box.x, 0, bw - 1), std::clamp(scy - box.y, 0, bh - 1), tolerance);
        } else if (s_.limits == ReplaceLimits::Contiguous) limitByWeakest(weight, bw, bh, std::clamp(scx - box.x, 0, bw - 1), std::clamp(scy - box.y, 0, bh - 1));
        else if (s_.limits != ReplaceLimits::Discontiguous) keepConnected(weight, bw, bh, std::clamp(scx - box.x, 0, bw - 1), std::clamp(scy - box.y, 0, bh - 1));
        const PaintColor fg = swatch(s_.finger);
        // En Lab 8 et 16 bits, tous les modes travaillent sur L, a et b (blendLab). En CMJN 8 et 16 bits, ils se
        // mélangent sur les encres : le noir reste, sauf en Luminosité où il vient de la couleur (PhotoCraft #16876)
        const bool lab = f.mode == ColorMode::Lab && !real, inks = f.mode == ColorMode::Cmyk && !real;
        const auto units = [](const auto& v) { return Rgb{v[0] * 100, v[1] * 255 - 128, v[2] * 255 - 128}; };
        const Rgb fgLab = units(fg.native);
        const auto recolor = [&](float* px, float k) {
            if (lab) {
                const Rgb b = blendLab(s_.mode, f.sample == SampleType::U8, units(px), fgLab);
                px[0] += (b[0] / 100 - px[0]) * k;
                for (size_t q = 1; q < 3; ++q) px[q] += ((b[q] + 128) / 255 - px[q]) * k;
                return;
            }
            if (inks) {
                std::array<float, 4> under, over;
                for (size_t q = 0; q < 4; ++q) under[q] = 1 - px[q], over[q] = 1 - fg.native[q];
                const std::array<float, 4> b = blendInks(s_.mode, under, over);
                for (size_t q = 0; q < 4; ++q) px[q] += (1 - b[q] - px[q]) * k;
                return;
            }
            const PxF v = rgba(px);
            const Rgb b = blendExact(s_.mode, {v[0], v[1], v[2]}, {fg.rgba[0], fg.rgba[1], fg.rgba[2]}, {});
            float t[3];
            for (size_t q = 0; q < 3; ++q) t[q] = v[q] + (b[q] - v[q]) * k;
            putRgb(c, px, t);
        };
        each([&](size_t i, int, int, float* px) {
            float k = cov[i] * weight[i];
            if (k <= 0) return;
            if (!s_.antialias) {
                // Bord net : un pixel que la forme changerait prend toute la force du tampon
                float t[5];
                std::copy_n(px, n, t);
                recolor(t, k);
                bool same = true;
                for (size_t q = 0; q < n; ++q) same = same && stored(f.sample, t[q]) == stored(f.sample, px[q]);
                if (same) return;
                k = mods[i] * weight[i];
            }
            recolor(px, k);
        });
        break;
    }
    case RetouchKind::Smudge: smudgeExact(box, cov, at, out); break;
    }

    // Écriture : la copie de travail garde tout, le calque prend les pixels couverts
    std::vector<float> was;
    if (keepAlpha_ && !seen_)
        each([&](size_t, int x, int y, float* px) { px[a] = workAt(hx + x, hy + y)[a]; });
    writeWork(box, out.data());
    if (seen_) {
        was.resize(count * n);
        readNativeBands(own_, c, local, was.data());
        each([&](size_t i, int x, int y, float* px) {
            float* o = &was[i * n];
            if (keepAlpha_) px[a] = o[a];
            mixPixel(c, o, px, selection_.empty() ? 1.f : static_cast<float>(selection_.at(box.x + x, box.y + y)) / 255.f);
        });
    }
    const std::vector<float>& result = seen_ ? was : out;
    lay([&](int x, int y, int) { return &result[(static_cast<size_t>(y) * static_cast<size_t>(bw) + static_cast<size_t>(x)) * n]; });
    return box;
}

void RetouchStroke::smudgeExact(Rect box, const std::vector<float>& cov, const DabAt& at, std::vector<float>& out)
{
    const DocumentColor& c = *exact_;
    const auto n = static_cast<size_t>(c.format.channels()), a = n - 1;
    const int R = carryRadius_, side = 2 * R + 1;
    const int ccx = static_cast<int>(std::floor(at.x)), ccy = static_cast<int>(std::floor(at.y));
    // Les pixels du carré porté qui sont dans l'image
    const Rect square = Rect{ccx - R, ccy - R, side, side}.intersected(clip_);
    if (square.empty()) return;
    std::vector<float> seen(static_cast<size_t>(square.w) * static_cast<size_t>(square.h) * n);
    readWork(square, seen.data());
    const auto seenAt = [&](int x, int y) { return &seen[(static_cast<size_t>(y - square.y) * static_cast<size_t>(square.w) + static_cast<size_t>(x - square.x)) * n]; };
    if (carry_.empty()) {
        carry_.resize(static_cast<size_t>(side) * static_cast<size_t>(side) * n);
        const PaintColor finger = PaintColor::fromTool(c, s_.finger);
        parallelRows(side, static_cast<size_t>(side) * static_cast<size_t>(side), [&](int qy) {
            for (int qx = 0; qx < side; ++qx) {
                const float* p = s_.fingerPainting ? finger.native.data()
                                                   : seenAt(std::clamp(ccx + qx - R, square.x, square.right() - 1), std::clamp(ccy + qy - R, square.y, square.bottom() - 1));
                float* q = &carry_[(static_cast<size_t>(qy) * static_cast<size_t>(side) + static_cast<size_t>(qx)) * n];
                for (size_t k = 0; k < a; ++k) q[k] = p[k] * p[a];
                q[a] = p[a];
            }
        });
    }
    parallelRows(box.h, cov.size(), [&](int y) {
        for (int x = 0; x < box.w; ++x) {
            const size_t i = static_cast<size_t>(y) * static_cast<size_t>(box.w) + static_cast<size_t>(x);
            const int qx = box.x + x - ccx + R, qy = box.y + y - ccy + R;
            if (cov[i] <= 0 || qx < 0 || qy < 0 || qx >= side || qy >= side) continue;
            const float* q = &carry_[(static_cast<size_t>(qy) * static_cast<size_t>(side) + static_cast<size_t>(qx)) * n];
            float src[5] = {};
            for (size_t k = 0; k < a; ++k) src[k] = q[a] > 1e-6f ? q[k] / q[a] : q[k];
            src[a] = q[a];
            float* px = &out[i * n];
            mixTo(px, src, a, cov[i] * s_.strength);
        }
    });
    // Reprise : la couleur portée garde « intensité » d'elle-même
    const float keep = s_.strength;
    parallelRows(square.h, static_cast<size_t>(square.w) * static_cast<size_t>(square.h), [&](int row) {
        const int y = square.y + row;
        for (int x = square.x; x < square.right(); ++x) {
            const float* p = box.contains(x, y) ? &out[(static_cast<size_t>(y - box.y) * static_cast<size_t>(box.w) + static_cast<size_t>(x - box.x)) * n] : seenAt(x, y);
            float* q = &carry_[(static_cast<size_t>(y - ccy + R) * static_cast<size_t>(side) + static_cast<size_t>(x - ccx + R)) * n];
            for (size_t k = 0; k < a; ++k) q[k] = q[k] * keep + p[k] * p[a] * (1 - keep);
            q[a] = q[a] * keep + p[a] * (1 - keep);
        }
    });
}

} // namespace img

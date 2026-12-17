// Portage de PhotoCraft (crates/algo/src/seam.rs).
#include "seamcarve.h"

#include "layer.h"
#include "mask.h"
#include "nativepixels.h"
#include "parallel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>

namespace img {

namespace {

constexpr float kProtectEnergy = 1.0e4f; // bien au-dessus de toute énergie de gradient

float protection(float p) { return std::isnan(p) ? 0.0f : std::clamp(p, 0.0f, 1.0f) * kProtectEnergy; }

// Image qui rétrécit d'une couture à la fois : les rangées gardent leur pas (w), les cw premiers pixels servent
struct Carver {
    int w = 0, h = 0, ch = 0, cw = 0;
    std::vector<float> img, prot, e, cost;
    std::vector<int> idx; // colonne source de chaque pixel restant

    Carver(int w_, int h_, int ch_, const std::vector<float>& src, const std::vector<float>& protect) : w(w_), h(h_), ch(ch_), cw(w_), img(src)
    {
        const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
        prot.assign(n, 0);
        if (protect.size() >= n)
            for (size_t i = 0; i < n; ++i) prot[i] = protection(protect[i]);
        e.resize(n);
        cost.resize(n);
        idx.resize(n);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) idx[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] = x;
        parallelFor(h, [&](int y) {
            for (int x = 0; x < cw; ++x) energyAt(x, y);
        });
    }

    float px(int x, int y, int c) const { return img[(static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * static_cast<size_t>(ch) + static_cast<size_t>(c)]; }

    void energyAt(int x, int y)
    {
        const int xl = std::max(x - 1, 0), xr = std::min(x + 1, cw - 1), yu = std::max(y - 1, 0), yd = std::min(y + 1, h - 1);
        float s = 0;
        for (int c = 0; c < ch; ++c) {
            const float v = px(x, y, c);
            s += std::abs(px(xr, y, c) - v) + std::abs(v - px(xl, y, c));
            s += std::abs(px(x, yd, c) - v) + std::abs(v - px(x, yu, c));
        }
        float en = s * 0.5f;
        if (std::isnan(en)) en = std::numeric_limits<float>::infinity();
        const size_t i = static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x);
        e[i] = en + prot[i];
    }

    // Couture de plus faible énergie : un x par rangée. Égalités : tout droit, puis à gauche, puis à droite.
    std::vector<int> seam()
    {
        const auto row = [&](int y) { return cost.data() + static_cast<size_t>(y) * static_cast<size_t>(w); };
        const auto erow = [&](int y) { return e.data() + static_cast<size_t>(y) * static_cast<size_t>(w); };
        std::copy_n(erow(0), cw, row(0));
        for (int y = 1; y < h; ++y) {
            const float* up = row(y - 1);
            float* out = row(y);
            const float* en = erow(y);
            for (int x = 0; x < cw; ++x) {
                float b = up[x];
                if (x > 0 && up[x - 1] < b) b = up[x - 1];
                if (x + 1 < cw && up[x + 1] < b) b = up[x + 1];
                out[x] = en[x] + b;
            }
        }
        std::vector<int> s(static_cast<size_t>(h));
        const float* last = row(h - 1);
        int bx = 0;
        for (int x = 1; x < cw; ++x)
            if (last[x] < last[bx]) bx = x;
        s[static_cast<size_t>(h - 1)] = bx;
        for (int y = h - 1; y > 0; --y) {
            const float* up = row(y - 1);
            const int x = s[static_cast<size_t>(y)];
            int d = x;
            if (x == 0) {
                if (cw > 1 && up[1] < up[0]) d = 1;
            } else if (x + 1 == cw) {
                if (up[x - 1] < up[x]) d = x - 1;
            } else {
                float b = up[x];
                if (up[x - 1] < b) b = up[x - 1], d = x - 1;
                if (up[x + 1] < b) d = x + 1;
            }
            s[static_cast<size_t>(y - 1)] = d;
        }
        return s;
    }

    // Retire la couture ; rend, par rangée, la colonne source retirée
    std::vector<int> removeSeam()
    {
        const std::vector<int> s = seam();
        std::vector<int> removed(static_cast<size_t>(h));
        parallelFor(h, [&](int y) {
            const size_t base = static_cast<size_t>(y) * static_cast<size_t>(w);
            const int x = s[static_cast<size_t>(y)];
            removed[static_cast<size_t>(y)] = idx[base + static_cast<size_t>(x)];
            const auto shift = [&](auto* p, size_t stride) { std::move(p + (base + static_cast<size_t>(x) + 1) * stride, p + (base + static_cast<size_t>(cw)) * stride, p + (base + static_cast<size_t>(x)) * stride); };
            shift(img.data(), static_cast<size_t>(ch));
            shift(prot.data(), 1);
            shift(e.data(), 1);
            shift(idx.data(), 1);
        });
        --cw;
        // L'énergie change près de la couture, dans sa rangée et les rangées voisines
        if (cw > 0)
            parallelFor(h, [&](int y) {
                int lo = s[static_cast<size_t>(y)], hi = lo;
                for (int dy = -1; dy <= 1; ++dy) {
                    const int yy = std::clamp(y + dy, 0, h - 1);
                    lo = std::min(lo, s[static_cast<size_t>(yy)]), hi = std::max(hi, s[static_cast<size_t>(yy)]);
                }
                for (int x = std::max(lo - 1, 0); x <= std::min(hi, cw - 1); ++x) energyAt(x, y);
            });
        return removed;
    }

    std::vector<float> pixels() const
    {
        std::vector<float> out(static_cast<size_t>(cw) * static_cast<size_t>(h) * static_cast<size_t>(ch));
        for (int y = 0; y < h; ++y)
            std::copy_n(img.data() + static_cast<size_t>(y) * static_cast<size_t>(w) * static_cast<size_t>(ch), static_cast<size_t>(cw) * static_cast<size_t>(ch),
                        out.data() + static_cast<size_t>(y) * static_cast<size_t>(cw) * static_cast<size_t>(ch));
        return out;
    }
};

std::vector<float> transpose(int w, int h, int ch, const std::vector<float>& img)
{
    std::vector<float> out(img.size());
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            for (int c = 0; c < ch; ++c)
                out[(static_cast<size_t>(x) * static_cast<size_t>(h) + static_cast<size_t>(y)) * static_cast<size_t>(ch) + static_cast<size_t>(c)] =
                    img[(static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * static_cast<size_t>(ch) + static_cast<size_t>(c)];
    return out;
}

} // namespace

std::vector<float> seamEnergy(int w, int h, int ch, const std::vector<float>& img)
{
    if (w <= 0 || h <= 0) return {};
    Carver c(w, h, ch, img, {});
    return c.e;
}

// GCC 16 en LTO (-O3 -march=native, options de makepkg) clone carveWidth en figeant à tort la largeur voulue à 1
// (IPA-CP) : l'image tombait à 1 pixel de large. Ces deux fonctions restent hors de l'optimisation entre fonctions.
#if defined(__GNUC__) && !defined(__clang__)
#define IMG_NOIPA __attribute__((noipa))
#else
#define IMG_NOIPA
#endif

IMG_NOIPA std::vector<float> carveWidth(int w, int h, int ch, const std::vector<float>& img, const std::vector<float>& protect, int newW)
{
    newW = std::max(newW, 1);
    if (w <= 0 || h <= 0 || ch <= 0 || img.size() < static_cast<size_t>(w) * static_cast<size_t>(h) * static_cast<size_t>(ch) || newW == w) return img;
    if (newW < w) {
        Carver c(w, h, ch, img, protect);
        while (c.cw > newW) c.removeSeam();
        return c.pixels();
    }
    // Agrandir par tours d'au plus la moitié de la largeur, en doublant chaque fois les k coutures les plus faibles
    std::vector<float> cur = img, prot = protect;
    int cw = w;
    while (cw < newW) {
        const int k = std::min(newW - cw, std::max(cw / 2, 1));
        Carver c(cw, h, ch, cur, prot);
        std::vector<std::vector<int>> dup(static_cast<size_t>(h));
        for (int i = 0; i < k && c.cw > 0; ++i) {
            const auto r = c.removeSeam();
            for (int y = 0; y < h; ++y) dup[static_cast<size_t>(y)].push_back(r[static_cast<size_t>(y)]);
        }
        const int added = static_cast<int>(dup[0].size());
        if (added == 0) break;
        const int nw = cw + added;
        std::vector<float> out;
        out.reserve(static_cast<size_t>(nw) * static_cast<size_t>(h) * static_cast<size_t>(ch));
        std::vector<float> nprot;
        const bool hasProt = prot.size() >= static_cast<size_t>(cw) * static_cast<size_t>(h);
        for (int y = 0; y < h; ++y) {
            auto& d = dup[static_cast<size_t>(y)];
            std::sort(d.begin(), d.end());
            const float* row = cur.data() + static_cast<size_t>(y) * static_cast<size_t>(cw) * static_cast<size_t>(ch);
            size_t di = 0;
            for (int x = 0; x < cw; ++x) {
                out.insert(out.end(), row + static_cast<size_t>(x) * static_cast<size_t>(ch), row + static_cast<size_t>(x + 1) * static_cast<size_t>(ch));
                if (hasProt) nprot.push_back(prot[static_cast<size_t>(y) * static_cast<size_t>(cw) + static_cast<size_t>(x)]);
                while (di < d.size() && d[di] == x) {
                    const int xr = std::min(x + 1, cw - 1);
                    for (int c2 = 0; c2 < ch; ++c2)
                        out.push_back((row[static_cast<size_t>(x) * static_cast<size_t>(ch) + static_cast<size_t>(c2)] + row[static_cast<size_t>(xr) * static_cast<size_t>(ch) + static_cast<size_t>(c2)]) * 0.5f);
                    if (hasProt) nprot.push_back(prot[static_cast<size_t>(y) * static_cast<size_t>(cw) + static_cast<size_t>(x)]);
                    ++di;
                }
            }
        }
        cur = std::move(out);
        prot = std::move(nprot);
        cw = nw;
    }
    return cur;
}

IMG_NOIPA std::vector<float> carve(int w, int h, int ch, const std::vector<float>& img, const std::vector<float>& protect, int newW, int newH)
{
    newW = std::max(newW, 1), newH = std::max(newH, 1);
    const std::vector<float> wide = carveWidth(w, h, ch, img, protect, newW);
    if (newH == h) return wide;
    std::vector<float> protT;
    if (protect.size() >= static_cast<size_t>(w) * static_cast<size_t>(h)) protT = transpose(newW, h, 1, resizeBilinear(w, h, 1, protect, newW, h));
    const std::vector<float> tall = carveWidth(h, newW, ch, transpose(newW, h, ch, wide), protT, newH);
    return transpose(newH, newW, ch, tall);
}

std::vector<float> resizeBilinear(int w, int h, int ch, const std::vector<float>& img, int nw, int nh)
{
    std::vector<float> out(static_cast<size_t>(std::max(nw, 0)) * static_cast<size_t>(std::max(nh, 0)) * static_cast<size_t>(ch), 0);
    if (out.empty() || w <= 0 || h <= 0 || img.size() < static_cast<size_t>(w) * static_cast<size_t>(h) * static_cast<size_t>(ch)) return out;
    parallelFor(nh, [&](int y) {
        const float fy = std::clamp((y + 0.5f) * h / nh - 0.5f, 0.0f, static_cast<float>(h - 1));
        const int y0 = static_cast<int>(std::floor(fy)), y1 = std::min(y0 + 1, h - 1);
        const float ty = fy - y0;
        for (int x = 0; x < nw; ++x) {
            const float fx = std::clamp((x + 0.5f) * w / nw - 0.5f, 0.0f, static_cast<float>(w - 1));
            const int x0 = static_cast<int>(std::floor(fx)), x1 = std::min(x0 + 1, w - 1);
            const float tx = fx - x0;
            for (int c = 0; c < ch; ++c) {
                const auto p = [&](int xx, int yy) { return img[(static_cast<size_t>(yy) * static_cast<size_t>(w) + static_cast<size_t>(xx)) * static_cast<size_t>(ch) + static_cast<size_t>(c)]; };
                const float top = p(x0, y0) + (p(x1, y0) - p(x0, y0)) * tx, bot = p(x0, y1) + (p(x1, y1) - p(x0, y1)) * tx;
                out[(static_cast<size_t>(y) * static_cast<size_t>(nw) + static_cast<size_t>(x)) * static_cast<size_t>(ch) + static_cast<size_t>(c)] = top + (bot - top) * ty;
            }
        }
    });
    return out;
}

std::vector<float> skinMask(int w, int h, int ch, const std::vector<float>& img)
{
    std::vector<float> m(static_cast<size_t>(w) * static_cast<size_t>(h), 0);
    if (ch < 3) return m;
    for (size_t i = 0; i < m.size(); ++i) {
        const float* p = img.data() + i * static_cast<size_t>(ch);
        const float r = p[0] * 255, g = p[1] * 255, b = p[2] * 255;
        const float mx = std::max({r, g, b}), mn = std::min({r, g, b});
        if (r > 95 && g > 40 && b > 20 && mx - mn > 15 && std::abs(r - g) > 15 && r > g && r > b) m[i] = 1;
    }
    return m;
}

namespace {
// Coutures et mise à l'échelle simple, mêlées selon la Quantité ; img : prémultiplié. rgb : couleurs droites des pixels
// (3 valeurs), pour les tons chair
std::vector<float> scaled(Rect region, int ch, const std::vector<float>& img, const std::function<void(size_t, float*)>& rgb, int newW, int newH,
                          const ContentAwareOptions& o)
{
    const int w = region.w, h = region.h;
    const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
    std::vector<float> protect;
    if (o.protect && !o.protect->empty()) {
        protect.assign(n, 0);
        std::vector<uint8_t> row(static_cast<size_t>(w));
        for (int y = 0; y < h; ++y) {
            o.protect->readRow(region.y + y, region.x, w, row.data());
            for (int x = 0; x < w; ++x) protect[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] = row[static_cast<size_t>(x)] / 255.0f;
        }
    }
    if (o.skinTones) { // tons chair sur les couleurs droites
        std::vector<float> straight(n * 3);
        for (size_t i = 0; i < n; ++i) rgb(i, &straight[i * 3]);
        const std::vector<float> skin = skinMask(w, h, 3, straight);
        if (protect.empty()) protect = skin;
        else
            for (size_t i = 0; i < n; ++i) protect[i] = std::max(protect[i], skin[i]);
    }
    const float amount = std::isfinite(o.amount) ? std::clamp(o.amount, 0.0f, 1.0f) : 1.0f;
    std::vector<float> carved, plain;
    if (amount > 0) carved = carve(w, h, ch, img, protect, newW, newH);
    if (amount < 1) plain = resizeBilinear(w, h, ch, img, newW, newH);
    if (carved.empty()) return plain;
    for (size_t i = 0; i < plain.size(); ++i) carved[i] = plain[i] + (carved[i] - plain[i]) * amount;
    return carved;
}
} // namespace

std::vector<float> contentAwareScaledExact(const Layer& layer, const DocumentColor& c, Rect region, int newW, int newH, const ContentAwareOptions& o)
{
    if (region.empty() || newW <= 0 || newH <= 0) return {};
    const auto ch = static_cast<size_t>(c.format.channels()), a = ch - 1;
    std::vector<float> img(static_cast<size_t>(region.w) * static_cast<size_t>(region.h) * ch);
    readNative(layer.pixels, c, region.translated(-layer.x, -layer.y), img.data());
    const std::vector<float> straight = o.skinTones ? img : std::vector<float>{};
    for (size_t i = 0; i < img.size(); i += ch)
        for (size_t k = 0; k < a; ++k) img[i + k] *= img[i + a];
    std::vector<float> out = scaled(region, static_cast<int>(ch), img, [&](size_t i, float* rgb) {
        std::array<float, 4> v = pixelToRgba(c.format, &straight[i * ch], c.cmyk.get());
        for (size_t k = 0; k < 3; ++k) rgb[k] = linearLight(c.format) ? linearToSrgb(std::max(v[k], 0.f)) : v[k];
    }, newW, newH, o);
    const bool real = c.format.sample == SampleType::F32;
    for (size_t i = 0; i < out.size(); i += ch) {
        const float alpha = out[i + a] = std::clamp(out[i + a], 0.f, 1.f);
        for (size_t k = 0; k < a; ++k) {
            const float v = alpha > 0 ? out[i + k] / alpha : 0.f;
            out[i + k] = real ? v : std::clamp(v, 0.f, 1.f);
        }
    }
    return out;
}

std::vector<uint8_t> contentAwareScaled(const Layer& layer, Rect region, int newW, int newH, const ContentAwareOptions& o)
{
    const int w = region.w, h = region.h;
    if (w <= 0 || h <= 0 || newW <= 0 || newH <= 0) return {};
    const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
    std::vector<uint8_t> raw(n * 4);
    layer.pixels.readRect(region.translated(-layer.x, -layer.y), raw.data(), static_cast<std::ptrdiff_t>(w) * 4);
    std::vector<float> img(n * 4);
    for (size_t i = 0; i < n * 4; ++i) img[i] = raw[i] / 255.0f;
    const std::vector<float> result = scaled(region, 4, img, [&](size_t i, float* rgb) {
        const float a = img[i * 4 + 3];
        for (size_t c = 0; c < 3; ++c) rgb[c] = a > 0 ? std::min(1.0f, img[i * 4 + c] / a) : 0.0f;
    }, newW, newH, o);
    const size_t m = static_cast<size_t>(newW) * static_cast<size_t>(newH) * 4;
    std::vector<uint8_t> out(m);
    for (size_t i = 0; i < m; ++i) {
        out[i] = static_cast<uint8_t>(std::lround(std::clamp(result[i], 0.0f, 1.0f) * 255));
    }
    // Rester prémultiplié : aucune couleur au-dessus de son alpha
    for (size_t i = 0; i < m; i += 4)
        for (size_t c = 0; c < 3; ++c) out[i + c] = std::min(out[i + c], out[i + 3]);
    return out;
}

} // namespace img

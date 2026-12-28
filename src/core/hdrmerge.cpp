#include "hdrmerge.h"

#include "color.h"
#include "panorama.h"
#include "parallel.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>
#include <numeric>

namespace img::hdr {

namespace {

float luma(const Px& c) { return 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2]; }

// Poids en chapeau sur une valeur 0..255
double hat(double z) { return std::max(z <= 127.5 ? z : 255.0 - z, 0.0); }

double gAt(const std::vector<double>& g, float v)
{
    const double x = static_cast<double>(std::clamp(v, 0.0f, 1.0f)) * 255.0;
    const size_t i = std::min(static_cast<size_t>(std::floor(x)), size_t{254});
    const double t = x - static_cast<double>(i);
    return g[i] * (1 - t) + g[i + 1] * t;
}

// Moindres carrés par équations normales (lignes creuses pondérées)
struct Normal {
    size_t n;
    std::vector<double> ata, atb;
    explicit Normal(size_t size) : n(size), ata(size * size), atb(size) {}
    void add(std::initializer_list<std::pair<size_t, double>> row, double rhs, double w)
    {
        const double w2 = w * w;
        for (const auto& [i, a] : row) {
            atb[i] += w2 * a * rhs;
            for (const auto& [j, b] : row) ata[i * n + j] += w2 * a * b;
        }
    }
};

std::tuple<int, int, std::vector<float>> shrink(int w, int h, const std::vector<float>& g)
{
    const int nw = std::max(w / 2, 1), nh = std::max(h / 2, 1);
    std::vector<float> out(static_cast<size_t>(nw) * nh);
    const auto p = [&](int x, int y) { return g[static_cast<size_t>(std::min(y, h - 1)) * w + std::min(x, w - 1)]; };
    for (int y = 0; y < nh; ++y)
        for (int x = 0; x < nw; ++x)
            out[static_cast<size_t>(y) * nw + x] = 0.25f * (p(2 * x, 2 * y) + p(2 * x + 1, 2 * y) + p(2 * x, 2 * y + 1) + p(2 * x + 1, 2 * y + 1));
    return {nw, nh, std::move(out)};
}

// Bitmap à seuil médian et bitmap d'exclusion (valeurs loin de la médiane)
std::pair<std::vector<bool>, std::vector<bool>> bitmaps(const std::vector<float>& g)
{
    std::vector<float> s = g;
    std::nth_element(s.begin(), s.begin() + static_cast<std::ptrdiff_t>(s.size() / 2), s.end());
    const float med = s[s.size() / 2];
    std::vector<bool> t(g.size()), e(g.size());
    for (size_t i = 0; i < g.size(); ++i) {
        t[i] = g[i] > med;
        e[i] = std::abs(g[i] - med) > 4.0f / 255;
    }
    return {std::move(t), std::move(e)};
}

} // namespace

std::vector<double> estimateExposures(const std::vector<const std::vector<Px>*>& images)
{
    const size_t n = images.size();
    std::vector<double> mean(n);
    for (size_t j = 0; j < n; ++j) {
        double s = 0;
        for (const Px& q : *images[j]) s += luma(q);
        mean[j] = s / static_cast<double>(std::max<size_t>(images[j]->size(), 1));
    }
    std::vector<size_t> order(n);
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return mean[a] < mean[b]; });
    std::vector<double> ex(n, 1.0);
    for (size_t k = 1; k < n; ++k) {
        const size_t a = order[k - 1], b = order[k];
        std::vector<double> ratios;
        const auto& ia = *images[a];
        const auto& ib = *images[b];
        for (size_t i = 0; i < std::min(ia.size(), ib.size()); i += 7) {
            const float la = luma(ia[i]), lb = luma(ib[i]);
            if (la >= 0.08f && la < 0.92f && lb >= 0.08f && lb < 0.92f)
                ratios.push_back(static_cast<double>(srgbToLinear(lb)) / std::max(srgbToLinear(la), 1e-6f));
        }
        std::sort(ratios.begin(), ratios.end());
        const double r = ratios.empty() ? 2.0 : std::max(ratios[ratios.size() / 2], 1.0);
        ex[b] = ex[a] * r;
    }
    return ex;
}

namespace {

struct MtbScore {
    uint64_t errors = 0, pixels = 0;
    double rate() const { return pixels ? static_cast<double>(errors) / static_cast<double>(pixels) : 0; }
};

// Recherche dans la pyramide. Seul le résultat à pleine résolution est soumis au contrôle par régions.
std::pair<int, int> mtbSearch(int w, int h, const std::vector<float>& reference, const std::vector<float>& img, int levels, bool validate)
{
    if (levels <= 0 || w < 16 || h < 16) return {0, 0};
    int curX, curY;
    {
        auto [sw, sh, sr] = shrink(w, h, reference);
        auto si = std::get<2>(shrink(w, h, img));
        const auto [x, y] = mtbSearch(sw, sh, sr, si, levels - 1, false);
        curX = x * 2;
        curY = y * 2;
    }
    const auto [tr, er] = bitmaps(reference);
    const auto [ti, ei] = bitmaps(img);
    // Le dénominateur est la surface de recouvrement. Un simple décompte favoriserait les grands décalages.
    const auto score = [&](int ox, int oy, int left, int top, int right, int bottom) {
        const int x0 = std::max(left, ox), x1 = std::min({right, w, w + ox});
        const int y0 = std::max(top, oy), y1 = std::min({bottom, h, h + oy});
        MtbScore result;
        if (x1 <= x0 || y1 <= y0) return result;
        result.pixels = static_cast<uint64_t>(x1 - x0) * (y1 - y0);
        for (int y = y0; y < y1; ++y) {
            size_t a = static_cast<size_t>(y) * w + x0, b = static_cast<size_t>(y - oy) * w + (x0 - ox);
            for (int x = x0; x < x1; ++x, ++a, ++b)
                if (tr[a] != ti[b] && er[a] && ei[b]) ++result.errors;
        }
        return result;
    };
    double best = 2;
    int bx = curX, by = curY;
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx) {
            const int ox = curX + dx, oy = curY + dy;
            const double rate = score(ox, oy, 0, 0, w, h).rate();
            if (rate < best || (rate == best && std::abs(dx) + std::abs(dy) < std::abs(bx - curX) + std::abs(by - curY))) {
                best = rate;
                bx = ox;
                by = oy;
            }
        }
    if (!validate || (bx == 0 && by == 0)) return {bx, by};

    // PhotoCraft #15236. Le déplacement doit expliquer la majorité des régions en désaccord,
    // sans décaler le décor fixe pour suivre un sujet mobile.
    const int tw = (w + 7) / 8, th = (h + 7) / 8;
    int disagree = 0, explained = 0;
    uint64_t added = 0, removed = 0;
    // Rangées et colonnes de régions améliorées, et celles où une région se met à différer (un bit chacune)
    unsigned goodRows = 0, goodCols = 0, badRows = 0, badCols = 0;
    for (int y = 0; y < h; y += th)
        for (int x = 0; x < w; x += tw) {
            const auto before = score(0, 0, x, y, x + tw, y + th);
            const auto after = score(bx, by, x, y, x + tw, y + th);
            if (!after.pixels) continue;
            const unsigned row = 1u << (y / th), col = 1u << (x / tw);
            if (before.errors * 50 < before.pixels) {
                if (after.errors > before.errors) added += after.errors - before.errors;
                if (after.errors * 50 >= after.pixels) badRows |= row, badCols |= col;
            } else {
                ++disagree;
                if (before.errors > after.errors) removed += before.errors - after.errors;
                if (after.rate() <= 0.5 * before.rate()) ++explained, goodRows |= row, goodCols |= col;
            }
        }
    // Le décor confirme le décalage sur plus de la moitié des rangées ou des colonnes, sans nouveau désaccord :
    // un sujet mobile peut alors coûter jusqu'à la moitié du gain au lieu du quart (PhotoCraft #22744).
    const bool widespread = std::popcount(goodRows & ~badRows) > 4 || std::popcount(goodCols & ~badCols) > 4;
    if (explained < 2 || 2 * explained <= disagree || (4 * added > removed && !(widespread && 2 * added <= removed))) return {0, 0};
    return {bx, by};
}

} // namespace

std::pair<int, int> mtbOffset(int w, int h, const std::vector<float>& reference, const std::vector<float>& img, int levels)
{
    return mtbSearch(w, h, reference, img, levels, true);
}

std::vector<size_t> samplePixels(int w, int h, const std::vector<Px>& middle, size_t count)
{
    std::vector<std::vector<size_t>> byBin(32);
    const size_t step = std::max<size_t>(static_cast<size_t>(std::max(std::sqrt(static_cast<double>(static_cast<size_t>(w) * h / std::max<size_t>(count * 40, 1))), 1.0)), 1);
    for (int y = 2; y + 2 < h; y += static_cast<int>(step))
        for (int x = 2; x + 2 < w; x += static_cast<int>(step)) {
            const size_t i = static_cast<size_t>(y) * w + x;
            const float l = luma(middle[i]);
            bool flat = true;
            for (size_t j : {i - 2, i + 2, i - 2 * static_cast<size_t>(w), i + 2 * static_cast<size_t>(w)})
                if (std::abs(luma(middle[j]) - l) >= 0.04f) flat = false;
            if (flat) byBin[std::min(static_cast<size_t>(l * 31.99f), size_t{31})].push_back(i);
        }
    // Tour à tour dans chaque classe, pour que toutes les intensités soient représentées
    std::vector<size_t> out;
    for (size_t k = 0; out.size() < count; ++k) {
        bool any = false;
        for (const auto& b : byBin) {
            if (k >= b.size()) continue;
            any = true;
            out.push_back(b[k * 7 % b.size()]);
            if (out.size() >= count) break;
        }
        if (!any) break;
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

std::vector<double> responseCurve(const std::vector<std::vector<uint8_t>>& z, const std::vector<double>& logDt, double lambda)
{
    const size_t p = z.size(), n = z.empty() ? 0 : z[0].size();
    Normal ne(256 + n);
    for (size_t j = 0; j < p; ++j)
        for (size_t i = 0; i < n; ++i) {
            const size_t zz = z[j][i];
            ne.add({{zz, 1.0}, {256 + i, -1.0}}, logDt[j], hat(static_cast<double>(zz)) + 1);
        }
    ne.add({{128, 1.0}}, 0, 100);
    for (size_t k = 1; k < 255; ++k) ne.add({{k - 1, 1.0}, {k, -2.0}, {k + 1, 1.0}}, 0, std::sqrt(lambda) * (hat(static_cast<double>(k)) + 1));
    const std::vector<double> x = pano::solveDense(ne.n, std::move(ne.ata), std::move(ne.atb));
    std::vector<double> g(256);
    if (x.size() < 256) {
        // Repli sur la courbe sRVB
        const double mid = std::log(static_cast<double>(srgbToLinear(128.0f / 255)));
        for (int k = 0; k < 256; ++k) g[k] = std::log(static_cast<double>(std::max(srgbToLinear(k / 255.0f), 1e-5f))) - mid;
        return g;
    }
    std::copy(x.begin(), x.begin() + 256, g.begin());
    // Monotone : le bruit des extrêmes peut replier la courbe
    for (int k = 127; k >= 0; --k) g[k] = std::min(g[k], g[k + 1] - 1e-4);
    for (int k = 129; k < 256; ++k) g[k] = std::max(g[k], g[k - 1] + 1e-4);
    return g;
}

Merged merge(int w, int h, const std::vector<const std::vector<Px>*>& imgs, const MergeOptions& opts)
{
    const size_t p = imgs.size(), count = static_cast<size_t>(w) * h;
    Merged result;
    if (p == 0 || opts.exposures.size() != p) return result;
    std::vector<double> logDt(p);
    for (size_t j = 0; j < p; ++j) logDt[j] = std::log(std::max(opts.exposures[j], 1e-12));
    const auto well = [&](const std::vector<Px>& im) {
        size_t c = 0;
        for (size_t i = 0; i < im.size(); i += 3)
            if (const float l = luma(im[i]); l >= 0.1f && l < 0.9f) ++c;
        return c;
    };
    size_t base = 0;
    if (opts.ghostBase && *opts.ghostBase < p) base = *opts.ghostBase;
    else {
        size_t bestWell = 0;
        for (size_t j = 0; j < p; ++j)
            if (const size_t c = well(*imgs[j]); j == 0 || c >= bestWell) bestWell = c, base = j; // le dernier à égalité
    }
    std::vector<size_t> order(p);
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return opts.exposures[a] < opts.exposures[b]; });
    const size_t mid = order[p / 2];
    // Courbes de réponse, une par couche, sur les échantillons de l'exposition médiane
    {
        const std::vector<size_t> samples = samplePixels(w, h, *imgs[mid], 160);
        for (int c = 0; c < 3; ++c) {
            std::vector<std::vector<uint8_t>> z(p);
            for (size_t j = 0; j < p; ++j)
                for (size_t i : samples) z[j].push_back(static_cast<uint8_t>(std::lround(std::clamp((*imgs[j])[i][c], 0.0f, 1.0f) * 255)));
            result.response[c] = responseCurve(z, logDt, 40.0);
        }
    }
    const auto& resp = result.response;
    auto& px = result.px;
    px.assign(count, Px{});
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        for (int x = 0; x < w; ++x) {
            const size_t i = y * w + x;
            for (int c = 0; c < 3; ++c) {
                double num = 0, den = 0;
                for (size_t j = 0; j < p; ++j) {
                    const float v = (*imgs[j])[i][c];
                    const double wt = hat(std::clamp(v, 0.0f, 1.0f) * 255.0);
                    num += wt * (gAt(resp[c], v) - logDt[j]);
                    den += wt;
                }
                double le;
                if (den > 1e-6) le = num / den;
                else {
                    // Saturé partout : l'exposition la plus sombre si c'est clair, la plus claire si c'est sombre
                    float sum = 0;
                    for (size_t j = 0; j < p; ++j) sum += (*imgs[j])[i][c];
                    const bool bright = sum / static_cast<float>(p) > 0.5f;
                    size_t pick = 0;
                    for (size_t j = 1; j < p; ++j)
                        if (bright ? logDt[j] < logDt[pick] : logDt[j] > logDt[pick]) pick = j;
                    le = gAt(resp[c], (*imgs[pick])[i][c]) - logDt[pick];
                }
                px[i][c] = static_cast<float>(std::exp(le));
            }
            float alpha = 0;
            for (size_t j = 0; j < p; ++j) alpha = std::max(alpha, (*imgs[j])[i][3]);
            px[i][3] = alpha;
        }
    });
    if (opts.removeGhosts && p > 1) {
        // Variance pondérée du log de la radiance (luminance) d'une exposition à l'autre, et désaccord avec la base
        // (intervalles bornés d'un côté là où la valeur est écrêtée) de plus d'un facteur deux dans une couche
        std::vector<float> ghost(count);
        parallelFor(static_cast<size_t>(h), [&](size_t y) {
            for (int x = 0; x < w; ++x) {
                const size_t i = y * w + x;
                double s = 0, s2 = 0, sw = 0;
                for (size_t j = 0; j < p; ++j) {
                    const Px& q = (*imgs[j])[i];
                    const double wt = hat(luma(q) * 255.0);
                    if (wt < 20) continue;
                    double lr = 0;
                    for (int c = 0; c < 3; ++c) lr += 0.33 * (gAt(resp[c], q[c]) - logDt[j]);
                    s += wt * lr;
                    s2 += wt * lr * lr;
                    sw += wt;
                }
                float score = 0;
                if (sw > 0) {
                    const double m = s / sw;
                    score = static_cast<float>(std::sqrt(std::max(s2 / sw - m * m, 0.0)));
                }
                const auto bounds = [&](size_t j, int c) -> std::pair<double, double> {
                    const float v = std::clamp((*imgs[j])[i][c], 0.0f, 1.0f);
                    const double l = gAt(resp[c], v) - logDt[j];
                    if (v >= 0.98f) return {l, INFINITY};
                    if (v <= 0.02f) return {-INFINITY, l};
                    return {l, l};
                };
                bool clash = false;
                for (int c = 0; c < 3 && !clash; ++c) {
                    const auto [blo, bhi] = bounds(base, c);
                    for (size_t j = 0; j < p && !clash; ++j) {
                        if (j == base) continue;
                        const auto [lo, hi] = bounds(j, c);
                        clash = lo - bhi > std::numbers::ln2 || blo - hi > std::numbers::ln2;
                    }
                }
                ghost[i] = score > 0.35f || clash ? 1.0f : 0.0f;
            }
        });
        // Masque élargi et adouci
        gaussBlur(ghost, w, h, 1, std::max(static_cast<float>(std::max(w, h)) / 200, 2.0f));
        size_t ghosts = 0;
        for (float& g : ghost) {
            g = std::min(g * 3, 1.0f);
            if (g > 0.5f) ++ghosts;
        }
        result.ghostFraction = static_cast<double>(ghosts) / static_cast<double>(std::max<size_t>(count, 1));
        const double ld = logDt[base];
        for (size_t i = 0; i < count; ++i) {
            if (ghost[i] <= 0) continue;
            const Px& q = (*imgs[base])[i];
            for (int c = 0; c < 3; ++c) {
                const float e = static_cast<float>(std::exp(gAt(resp[c], q[c]) - ld));
                px[i][c] = px[i][c] * (1 - ghost[i]) + e * ghost[i];
            }
        }
    }
    // Un seul gain pour les trois couches : les valeurs bien exposées de la base gardent en moyenne leur valeur linéaire
    std::vector<double> r;
    for (size_t i = 0; i < count; i += 37)
        for (int c = 0; c < 3; ++c) {
            const float v = (*imgs[base])[i][c];
            if (v >= 0.15f && v < 0.85f && px[i][c] > 0) r.push_back(srgbToLinear(v) / (static_cast<double>(px[i][c]) * opts.exposures[base]));
        }
    std::sort(r.begin(), r.end());
    const double k = (r.empty() ? 1.0 : r[r.size() / 2]) * opts.exposures[base];
    // Une série courte peut prendre sa photo la plus sombre pour base : le blanc tomberait à 0,25 pour −2 IL. Monter k
    // éclaircirait aussi le gris moyen ; le contraste est donc ajouté aux deux bouts, dans l'échelle de la photo du
    // milieu, et s'efface quand la base s'en approche. Les séries de plus de 4 IL restent linéaires.
    const double gap = (logDt[order[(p - 1) / 2]] + logDt[mid]) / 2 - logDt[base];
    const double contrast = opts.exposures[order[p - 1]] <= 16 * opts.exposures[order[0]] ? std::clamp(gap / (2 * std::numbers::ln2), 0.0, 1.0) : 0.0;
    const double toMiddle = k * std::exp(gap), grey = srgbToLinear(128.0f / 255);
    const auto ease = [](double from, double to, double v) {
        const double t = std::clamp((v - from) / (to - from), 0.0, 1.0);
        return t * t * (3 - 2 * t);
    };
    for (Px& q : px) {
        double gain = k;
        if (contrast > 0) {
            // Un seul gain, d'après la couche la plus forte : les rapports entre couches sont gardés
            const double peak = std::max({q[0], q[1], q[2]}) * toMiddle;
            gain *= 1 + contrast * (4.36 * ease(0.5, 1, peak) - 0.72 * (1 - ease(0, grey, peak)));
        }
        for (int c = 0; c < 3; ++c) q[c] = static_cast<float>(q[c] * gain);
    }
    std::vector<float> l;
    for (size_t i = 0; i < count; i += 13)
        if (px[i][3] > 0) l.push_back(std::max(luma(px[i]), 1e-9f));
    std::sort(l.begin(), l.end());
    if (!l.empty())
        result.stops = std::log2(static_cast<double>(l[static_cast<size_t>(static_cast<double>(l.size()) * 0.999) % l.size()]) / l[l.size() / 100]);
    result.ghostBase = base;
    return result;
}

void toneMap(std::vector<Px>& px, int w, int h, const HdrToning& method)
{
    size_t n = 0;
    double sumLog = 0;
    for (const Px& q : px)
        if (q[3] > 0) sumLog += std::log(static_cast<double>(std::max(luma(q), 1e-6f))), ++n;
    const float logMean = static_cast<float>(std::exp(sumLog / static_cast<double>(std::max<size_t>(n, 1))));
    using M = HdrToning::Method;
    switch (method.method) {
    case M::LocalAdaptation: {
        // La scène ramenée au gris moyen, compressée en luminance logarithmique, puis encodée
        const float k = 0.18f / std::max(logMean, 1e-6f);
        for (Px& q : px)
            for (int c = 0; c < 3; ++c) q[c] *= k;
        hdrLocalAdaptation(px, w, h, method, true);
        for (Px& q : px)
            for (int c = 0; c < 3; ++c) q[c] = linearToSrgb(std::clamp(q[c], 0.0f, 1.0f));
        break;
    }
    case M::ExposureGamma: {
        const float k = std::pow(2.0f, method.exposure), g = std::clamp(method.gamma, 0.01f, 10.0f);
        for (Px& q : px)
            for (int c = 0; c < 3; ++c) q[c] = std::pow(linearToSrgb(std::clamp(q[c] * k, 0.0f, 1.0f)), 1 / g);
        break;
    }
    case M::HighlightCompression: {
        // Opérateur global de Reinhard
        const float k = 0.18f / std::max(logMean, 1e-6f);
        for (Px& q : px) {
            const float l = luma(q) * k, ld = l / (1 + l);
            const float r = l > 1e-9f ? ld / l * k : 0;
            for (int c = 0; c < 3; ++c) q[c] = linearToSrgb(std::clamp(q[c] * r, 0.0f, 1.0f));
        }
        break;
    }
    case M::EqualizeHistogram: {
        constexpr size_t kBins = 1024;
        std::vector<float> lv(px.size());
        float lo = std::numeric_limits<float>::max(), hi = std::numeric_limits<float>::lowest();
        for (size_t i = 0; i < px.size(); ++i) {
            lv[i] = std::log(std::max(luma(px[i]), 1e-7f));
            if (px[i][3] > 0) lo = std::min(lo, lv[i]), hi = std::max(hi, lv[i]);
        }
        const float span = std::max(hi - lo, 1e-6f);
        std::vector<double> hist(kBins);
        for (size_t i = 0; i < px.size(); ++i)
            if (px[i][3] > 0) hist[static_cast<size_t>((lv[i] - lo) / span * (kBins - 1))] += 1;
        double total = 0;
        for (double v : hist) total += v;
        total = std::max(total, 1.0);
        std::vector<float> cdf(kBins);
        double acc = 0;
        for (size_t b = 0; b < kBins; ++b) acc += hist[b], cdf[b] = static_cast<float>(acc / total);
        for (size_t i = 0; i < px.size(); ++i) {
            // La valeur d'affichage vient de la répartition ; les rapports de couleur restent en lumière linéaire
            const float target = cdf[static_cast<size_t>(std::clamp((lv[i] - lo) / span, 0.0f, 1.0f) * (kBins - 1))];
            const float tl = srgbToLinear(target), l = std::max(luma(px[i]), 1e-7f);
            for (int c = 0; c < 3; ++c) px[i][c] = linearToSrgb(std::clamp(px[i][c] / l * tl, 0.0f, 1.0f));
        }
        break;
    }
    }
}

std::vector<Px> shift(const std::vector<Px>& px, int w, int h, int dx, int dy)
{
    // Comme PhotoCraft : les bords libérés reprennent le pixel le plus proche
    std::vector<Px> out(px.size());
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            out[static_cast<size_t>(y) * w + x] = px[static_cast<size_t>(std::clamp(y - dy, 0, h - 1)) * w + std::clamp(x - dx, 0, w - 1)];
    return out;
}

} // namespace img::hdr

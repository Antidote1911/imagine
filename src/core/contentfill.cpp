#include "contentfill.h"

#include "heal.h"
#include "maxflow.h"
#include "parallel.h"
#include "quickselect.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <tuple>

namespace img {

ColorFit colorLevel(ColorAdaptation level)
{
    // Mesures de PhotoCraft : sans adaptation les copies sont exactes ; Par défaut les décale d'environ 10/255, Elevée 20,
    // Très élevée 35, en changeant un peu plus leur contraste à chaque niveau
    switch (level) {
    case ColorAdaptation::None: return {};
    case ColorAdaptation::High: return {0.8f, 1.25f, 0.08f};
    case ColorAdaptation::VeryHigh: return {0.67f, 1.5f, 0.14f};
    case ColorAdaptation::Default: break;
    }
    return ColorFit::standard();
}

std::vector<float> rotationLevel(RotationAdaptation level)
{
    switch (level) {
    case RotationAdaptation::Low: return {-10, 10};
    case RotationAdaptation::Medium: return {-20, 20};
    case RotationAdaptation::High: return {-35, 35};
    case RotationAdaptation::Full: return {90, 180, 270};
    case RotationAdaptation::None: break;
    }
    return {};
}

namespace {

bool cancelled(const std::atomic<bool>* c) { return c && c->load(std::memory_order_relaxed); }

// Une copie transformée de la fenêtre : ses pixels et ceux qu'on peut recopier
struct Variant {
    int w = 0, h = 0;
    std::vector<float> img;
    std::vector<uint8_t> ok;
};

// Le plus de pixels que peut couvrir la mosaïque de la fenêtre et de ses copies (un seul rectangle : des images minces
// tournées le laissent presque vide)
constexpr size_t kMaxMosaic = size_t{1} << 25;

std::pair<int, int> variantSize(int w, int h, float deg, float scale)
{
    const double a = -deg * std::numbers::pi / 180, s = std::sin(a), c = std::cos(a);
    const double fw = w * static_cast<double>(scale), fh = h * static_cast<double>(scale);
    return {std::max(1, static_cast<int>(std::lround(fw * std::abs(c) + fh * std::abs(s)))),
            std::max(1, static_cast<int>(std::lround(fw * std::abs(s) + fh * std::abs(c))))};
}

// Taille de la mosaïque (fenêtre à gauche, copies en colonne à sa droite, séparées de gap), ou {0, 0} au-delà du budget
std::pair<int, int> mosaicSize(int w, int h, int gap, const std::vector<std::pair<int, int>>& extra)
{
    int colW = 0;
    long long colH = 0;
    for (const auto& [vw, vh] : extra) {
        colW = std::max(colW, vw);
        colH += vh + gap;
    }
    const long long mw = static_cast<long long>(w) + gap + colW, mh = std::max<long long>(h, colH);
    if (mw * mh > static_cast<long long>(kMaxMosaic)) return {0, 0};
    return {static_cast<int>(mw), static_cast<int>(mh)};
}

// Lecture bilinéaire ; faux si l'un des quatre pixels lus ne peut pas être recopié
bool sampleAt(int w, int h, int ch, const std::vector<float>& img, const std::vector<uint8_t>& ok, float x, float y, float* out)
{
    if (x < 0 || y < 0 || x > static_cast<float>(w - 1) || y > static_cast<float>(h - 1)) return false;
    const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
    const int x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
    const float tx = x - static_cast<float>(x0), ty = y - static_cast<float>(y0);
    for (const auto& [xx, yy] : {std::pair{x0, y0}, {x1, y0}, {x0, y1}, {x1, y1}})
        if (!ok[static_cast<size_t>(yy) * w + xx]) return false;
    const auto p = [&](int xx, int yy, int c) { return img[(static_cast<size_t>(yy) * w + xx) * ch + c]; };
    for (int c = 0; c < ch; ++c) {
        const float top = p(x0, y0, c) + (p(x1, y0, c) - p(x0, y0, c)) * tx;
        const float bot = p(x0, y1, c) + (p(x1, y1, c) - p(x0, y1, c)) * tx;
        out[c] = top + (bot - top) * ty;
    }
    return true;
}

// Copie tournée de deg degrés et mise à l'échelle autour du centre, retournée si mirror
Variant variantOf(int w, int h, int ch, const std::vector<float>& img, const std::vector<uint8_t>& ok, float deg, float scale, bool mirror)
{
    Variant v;
    std::tie(v.w, v.h) = variantSize(w, h, deg, scale);
    const double a = -deg * std::numbers::pi / 180;
    const float s = static_cast<float>(std::sin(a)), c = static_cast<float>(std::cos(a));
    const float icx = (static_cast<float>(w) - 1) / 2, icy = (static_cast<float>(h) - 1) / 2;
    const float ocx = (static_cast<float>(v.w) - 1) / 2, ocy = (static_cast<float>(v.h) - 1) / 2;
    v.img.assign(static_cast<size_t>(v.w) * v.h * ch, 0.0f);
    v.ok.assign(static_cast<size_t>(v.w) * v.h, 0);
    parallelFor(static_cast<size_t>(v.h), [&](size_t yy) {
        std::vector<float> px(static_cast<size_t>(ch));
        const int y = static_cast<int>(yy);
        for (int x = 0; x < v.w; ++x) {
            const float dx = (static_cast<float>(x) - ocx) / scale, dy = (static_cast<float>(y) - ocy) / scale;
            float sx = icx + dx * c - dy * s;
            const float sy = icy + dx * s + dy * c;
            if (mirror) sx = static_cast<float>(w - 1) - sx;
            if (sampleAt(w, h, ch, img, ok, sx, sy, px.data())) {
                const size_t o = static_cast<size_t>(y) * v.w + x;
                v.ok[o] = 1;
                std::copy(px.begin(), px.end(), v.img.begin() + static_cast<std::ptrdiff_t>(o * ch));
            }
        }
    });
    return v;
}

struct Spec {
    float deg, scale;
    bool mirror;
};

std::vector<Spec> specsOf(const ContentFillOptions& o)
{
    std::vector<Spec> specs;
    if (o.mirror) specs.push_back({0, 1, true});
    for (float d : o.rotations) specs.push_back({d, 1, false});
    if (o.scale) {
        specs.push_back({0, 0.8f, false});
        specs.push_back({0, 1.25f, false});
    }
    return specs;
}

// Sans rien à recopier : la membrane, ou la moyenne des échantillons permis quand l'entourage a de la transparence
std::vector<float> fallback(int w, int h, int ch, const std::vector<float>& img, const std::vector<uint8_t>& hole, const std::vector<uint8_t>& source,
                            int alpha)
{
    if (alpha < 0 || alpha >= ch) return membraneFill(w, h, ch, img, hole);
    bool transparent = false;
    std::vector<double> sum(static_cast<size_t>(ch), 0.0);
    size_t count = 0;
    for (size_t i = 0; i < hole.size(); ++i) {
        if (hole[i]) continue;
        const float a = img[i * ch + alpha];
        const bool visible = a > 0 && std::isfinite(a);
        transparent |= !visible;
        if (source[i] && visible) {
            for (int c = 0; c < ch; ++c) sum[static_cast<size_t>(c)] += img[i * ch + c];
            ++count;
        }
    }
    if (!transparent || count == 0) return membraneFill(w, h, ch, img, hole);
    std::vector<float> out = img;
    for (size_t i = 0; i < hole.size(); ++i)
        if (hole[i])
            for (int c = 0; c < ch; ++c) out[i * ch + c] = static_cast<float>(sum[static_cast<size_t>(c)] / static_cast<double>(count));
    return out;
}

} // namespace

std::vector<float> contentFill(int w, int h, int ch, const std::vector<float>& img, const std::vector<uint8_t>& hole, const std::vector<uint8_t>& source,
                               const ContentFillOptions& o, const std::atomic<bool>* cancel, const FillProgress& progress)
{
    if (cancelled(cancel)) return {};
    if (std::none_of(hole.begin(), hole.end(), [](uint8_t v) { return v != 0; })) return img;
    std::vector<uint8_t> ok(hole.size());
    bool rectangular = true; // toute la fenêtre hors du trou sert de source
    for (size_t i = 0; i < hole.size(); ++i) {
        ok[i] = !hole[i] && source[i];
        rectangular = rectangular && (hole[i] || source[i]);
    }
    const std::vector<Spec> specs = specsOf(o);
    // Le jeu d'options mesuré par PhotoCraft (#14191 : adaptation Par défaut, rien d'autre, zone rectangulaire) prend des
    // pièces de 11 × 11, qui gardent la phase des bandes ; sans source à ce rayon, celui par défaut
    const ColorFit d = ColorFit::standard();
    const bool measured = o.fit.gainLo == d.gainLo && o.fit.gainHi == d.gainHi && o.fit.bias == d.bias && specs.empty() && rectangular;
    std::vector<int> radii = measured ? std::vector<int>{5, 3} : std::vector<int>{3};
    // Un nouvel essai avec des pièces plus petites ne doit pas faire reculer la barre.
    int last = 0;
    FillProgress report;
    if (progress) report = [&](int percent) {
        if (percent > last) progress(last = percent);
    };
    for (int radius : radii) {
        CompleteOptions c;
        c.seed = o.seed;
        c.radius = radius;
        c.fit = o.fit;
        c.unadapted = o.alphaChannel;
        c.cancel = cancel;
        // Les copies, si la mosaïque tient dans le budget (calculé sur leurs tailles avant de les faire)
        const int gap = 2 * radius + 2;
        std::vector<std::pair<int, int>> dims;
        for (const Spec& s : specs) dims.push_back(variantSize(w, h, s.deg, s.scale));
        const auto [mw, mh] = specs.empty() ? std::pair{0, 0} : mosaicSize(w, h, gap, dims);
        if (mw == 0) {
            c.source = &ok;
            std::vector<float> out = completeContent(w, h, ch, img, hole, c, report);
            if (cancelled(cancel)) return {};
            if (!out.empty()) return out;
            continue;
        }
        std::vector<float> mimg(static_cast<size_t>(mw) * mh * ch, 0.0f);
        std::vector<uint8_t> mhole(static_cast<size_t>(mw) * mh, 0), mok(mhole.size(), 0), mvoid(mhole.size(), 1);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const size_t s = static_cast<size_t>(y) * w + x, t = static_cast<size_t>(y) * mw + x;
                std::copy_n(&img[s * ch], ch, &mimg[t * ch]);
                mhole[t] = hole[s];
                mok[t] = ok[s];
                mvoid[t] = 0;
            }
        int oy = 0;
        for (const Spec& s : specs) {
            if (cancelled(cancel)) return {};
            const Variant v = variantOf(w, h, ch, img, ok, s.deg, s.scale, s.mirror);
            for (int y = 0; y < v.h; ++y)
                for (int x = 0; x < v.w; ++x) {
                    const size_t from = static_cast<size_t>(y) * v.w + x, t = static_cast<size_t>(oy + y) * mw + w + gap + x;
                    std::copy_n(&v.img[from * ch], ch, &mimg[t * ch]);
                    if (v.ok[from]) {
                        mok[t] = 1;
                        mvoid[t] = 0;
                    }
                }
            oy += v.h + gap;
        }
        c.source = &mok;
        c.voids = &mvoid;
        const std::vector<float> f = completeContent(mw, mh, ch, mimg, mhole, c, report);
        if (cancelled(cancel)) return {};
        if (f.empty()) continue;
        std::vector<float> out = img;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (hole[static_cast<size_t>(y) * w + x]) std::copy_n(&f[(static_cast<size_t>(y) * mw + x) * ch], ch, &out[(static_cast<size_t>(y) * w + x) * ch]);
        return out;
    }
    return fallback(w, h, ch, img, hole, source, o.alphaChannel);
}

namespace {

// Moyenne sur une boîte de rayon r (bords prolongés), par tables intégrales
std::vector<float> boxMean(int w, int h, const std::vector<float>& v, int r)
{
    const size_t w1 = static_cast<size_t>(w) + 1;
    std::vector<double> s(w1 * (static_cast<size_t>(h) + 1), 0.0);
    for (int y = 0; y < h; ++y) {
        double row = 0;
        for (int x = 0; x < w; ++x) {
            row += v[static_cast<size_t>(y) * w + x];
            s[(static_cast<size_t>(y) + 1) * w1 + x + 1] = s[static_cast<size_t>(y) * w1 + x + 1] + row;
        }
    }
    std::vector<float> out(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; ++y) {
        const int y0 = std::max(0, y - r), y1 = std::min(h, y + r + 1);
        for (int x = 0; x < w; ++x) {
            const int x0 = std::max(0, x - r), x1 = std::min(w, x + r + 1);
            const double sum = s[static_cast<size_t>(y1) * w1 + x1] + s[static_cast<size_t>(y0) * w1 + x0] - s[static_cast<size_t>(y0) * w1 + x1] -
                               s[static_cast<size_t>(y1) * w1 + x0];
            out[static_cast<size_t>(y) * w + x] = static_cast<float>(sum / ((x1 - x0) * (y1 - y0)));
        }
    }
    return out;
}

// Jusqu'où la zone Automatique s'étend toujours autour d'une sélection mince (fils, câbles, et les petites parties
// choisies avec eux, au plus un quart aussi épaisses que longues) : aussi loin qu'elle est épaisse ; 1,5 case sinon
float thinBand(int w, int h, const std::vector<bool>& hole)
{
    std::vector<bool> outside(hole.size());
    for (size_t i = 0; i < hole.size(); ++i) outside[i] = !hole[i];
    const std::vector<float> inside = distanceTransform(outside, w, h);
    float thickness = 0;
    int x0 = w, y0 = h, x1 = 0, y1 = 0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * w + x;
            if (!hole[i]) continue;
            thickness = std::max(thickness, inside[i]);
            x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x + 1), y1 = std::max(y1, y + 1);
        }
    thickness *= 2;
    const float extent = static_cast<float>(std::max(std::max(0, x1 - x0), std::max(0, y1 - y0)));
    return 4 * thickness <= extent ? std::max(thickness, 1.5f) : 1.5f;
}

constexpr int kAutoSide = 384; // au-delà, la zone Automatique se calcule à une échelle réduite

} // namespace

std::vector<uint8_t> autoSampling(int w, int h, int ch, const std::vector<float>& img, const std::vector<uint8_t>& hole, const std::atomic<bool>* cancel)
{
    std::vector<uint8_t> everything(hole.size());
    for (size_t i = 0; i < hole.size(); ++i) everything[i] = !hole[i];
    if (w <= 0 || h <= 0 || ch <= 0 || std::none_of(hole.begin(), hole.end(), [](uint8_t v) { return v != 0; })) return everything;
    const int k = std::max(1, (std::max(w, h) + kAutoSide - 1) / kAutoSide);
    const int sw = (w + k - 1) / k, sh = (h + k - 1) / k;
    const int nc = std::min(ch, 3);
    const size_t n = static_cast<size_t>(sw) * sh;
    // Par case : la moyenne de ses k × k pixels, et si elle touche le trou
    std::vector<std::vector<float>> planes(static_cast<size_t>(nc), std::vector<float>(n, 0.0f));
    std::vector<float> count(n, 0.0f);
    std::vector<bool> shole(n, false);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t cell = static_cast<size_t>(y / k) * sw + x / k, p = static_cast<size_t>(y) * w + x;
            if (hole[p]) shole[cell] = true;
            for (int c = 0; c < nc; ++c) planes[static_cast<size_t>(c)][cell] += img[p * ch + c];
            count[cell] += 1;
        }
    for (auto& pl : planes)
        for (size_t i = 0; i < n; ++i) pl[i] /= std::max(count[i], 1.0f);
    if (cancelled(cancel)) return {};
    // Traits : moyennes locales et contraste local (de la moyenne des plans de couleur), sur 7 × 7
    const int r = 3;
    std::vector<std::vector<float>> means;
    for (const auto& pl : planes) means.push_back(boxMean(sw, sh, pl, r));
    std::vector<float> luma(n), luma2(n);
    for (size_t i = 0; i < n; ++i) {
        float s = 0;
        for (const auto& pl : planes) s += pl[i];
        luma[i] = s / static_cast<float>(nc);
        luma2[i] = luma[i] * luma[i];
    }
    const std::vector<float> lm = boxMean(sw, sh, luma, r), lm2 = boxMean(sw, sh, luma2, r);
    std::vector<float> contrast(n);
    for (size_t i = 0; i < n; ++i) contrast[i] = std::sqrt(std::max(lm2[i] - lm[i] * lm[i], 0.0f));
    const int nf = nc + 1;
    const auto feat = [&](size_t i, float* out) {
        for (int c = 0; c < nc; ++c) out[c] = means[static_cast<size_t>(c)][i];
        out[nc] = 2 * contrast[i];
    };
    // L'anneau : hors du trou, à quelques pixels de lui
    const std::vector<float> dist = distanceTransform(shole, sw, sh);
    const float ringW = 6.0f / static_cast<float>(k) + 1;
    std::vector<size_t> ring;
    for (size_t i = 0; i < n; ++i)
        if (!shole[i] && dist[i] <= ringW) ring.push_back(i);
    if (ring.empty()) return everything;
    if (cancelled(cancel)) return {};
    // Quelques familles des traits de l'anneau (k-moyennes, départ fixe)
    const size_t kc = std::min<size_t>(6, ring.size());
    std::vector<std::vector<float>> centres(kc, std::vector<float>(static_cast<size_t>(nf)));
    for (size_t j = 0; j < kc; ++j) feat(ring[j * ring.size() / kc], centres[j].data());
    const auto d2 = [nf](const float* a, const float* b) {
        float s = 0;
        for (int c = 0; c < nf; ++c) s += (a[c] - b[c]) * (a[c] - b[c]);
        return s;
    };
    std::vector<float> f(static_cast<size_t>(nf));
    for (int it = 0; it < 8; ++it) {
        std::vector<std::vector<float>> acc(kc, std::vector<float>(static_cast<size_t>(nf), 0.0f));
        std::vector<size_t> num(kc, 0);
        for (size_t i : ring) {
            feat(i, f.data());
            size_t best = 0;
            for (size_t j = 1; j < kc; ++j)
                if (d2(f.data(), centres[j].data()) < d2(f.data(), centres[best].data())) best = j;
            for (int c = 0; c < nf; ++c) acc[best][static_cast<size_t>(c)] += f[static_cast<size_t>(c)];
            ++num[best];
        }
        for (size_t j = 0; j < kc; ++j)
            if (num[j] > 0)
                for (int c = 0; c < nf; ++c) centres[j][static_cast<size_t>(c)] = acc[j][static_cast<size_t>(c)] / static_cast<float>(num[j]);
    }
    const auto nearest = [&](size_t i) {
        feat(i, f.data());
        float best = std::numeric_limits<float>::infinity();
        for (const auto& c : centres) best = std::min(best, d2(f.data(), c.data()));
        return std::sqrt(best);
    };
    // L'écart de l'anneau autour de ses familles donne l'échelle de « ressemblant »
    std::vector<float> spread;
    for (size_t i : ring) spread.push_back(nearest(i));
    const size_t q = std::min(spread.size() * 9 / 10, spread.size() - 1);
    std::nth_element(spread.begin(), spread.begin() + static_cast<std::ptrdiff_t>(q), spread.end());
    const float tau = std::max(spread[q] * 1.6f, 0.03f);
    // Toujours le bord du trou, et autour d'une sélection mince l'entourage de chaque partie
    const float keep = thinBand(sw, sh, shole);
    std::vector<int32_t> idx(n, -1);
    int32_t nodes = 0;
    for (size_t i = 0; i < n; ++i)
        if (!(shole[i] || dist[i] <= keep)) idx[i] = nodes++;
    std::vector<uint8_t> area(n, 1);
    if (nodes > 0) {
        MaxFlowGraph g(static_cast<size_t>(nodes), static_cast<size_t>(nodes) * 4);
        for (size_t i = 0; i < n; ++i)
            if (idx[i] >= 0) {
                const float dd = nearest(i) / tau;
                g.addTerminal(static_cast<size_t>(idx[i]), 1.0f, dd * dd); // vers la source : le coût d'écarter ; vers le puits : celui de garder
            }
        // Lissage sensible aux contrastes (poids d'un écart de couleur au carré) ; ajusté par PhotoCraft sur les zones
        // Automatiques de Photoshop
        const auto rgb = [&](size_t i, int j) { return means[static_cast<size_t>(std::min(j, nc - 1))][i]; };
        const auto weight = [](float dd) { return 8 * std::exp(-dd / (2 * 0.05f * 0.05f)) + 0.05f; };
        constexpr struct {
            int dx, dy;
            float len;
        } kNb[] = {{1, 0, 1}, {0, 1, 1}, {1, 1, std::numbers::sqrt2_v<float>}, {-1, 1, std::numbers::sqrt2_v<float>}};
        for (int y = 0; y < sh; ++y)
            for (int x = 0; x < sw; ++x) {
                const size_t a = static_cast<size_t>(y) * sw + x;
                for (const auto& nb : kNb) {
                    const int nx = x + nb.dx, ny = y + nb.dy;
                    if (nx < 0 || nx >= sw || ny >= sh) continue;
                    const size_t b = static_cast<size_t>(ny) * sw + nx;
                    if (idx[a] < 0 && idx[b] < 0) continue;
                    float dd = 0;
                    for (int j = 0; j < 3; ++j) dd += (rgb(a, j) - rgb(b, j)) * (rgb(a, j) - rgb(b, j));
                    const float wt = weight(dd) / nb.len;
                    if (idx[a] >= 0 && idx[b] >= 0) g.addEdge(static_cast<size_t>(idx[a]), static_cast<size_t>(idx[b]), wt, wt);
                    else g.addTerminal(static_cast<size_t>(idx[a] >= 0 ? idx[a] : idx[b]), wt, 0); // voisin gardé d'office
                }
            }
        if (cancelled(cancel)) return {};
        g.maxflow();
        for (size_t i = 0; i < n; ++i)
            if (idx[i] >= 0) area[i] = g.inSource(static_cast<size_t>(idx[i]));
    }
    std::vector<uint8_t> out(hole.size());
    size_t kept = 0, holes = 0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t p = static_cast<size_t>(y) * w + x;
            out[p] = !hole[p] && area[static_cast<size_t>(y / k) * sw + x / k];
            kept += out[p];
            holes += hole[p] != 0;
        }
    // Trop peu à recopier (moins de deux fois le trou) : tout
    if (kept < 2 * std::max<size_t>(holes, 64)) return everything;
    return out;
}

Rect SamplingStroke::bounds() const
{
    const double r = std::max(size / 2, 0.5);
    Rect b;
    for (const auto& p : points) {
        const int x0 = static_cast<int>(std::floor(p[0] - r)), y0 = static_cast<int>(std::floor(p[1] - r));
        const int x1 = static_cast<int>(std::ceil(p[0] + r)) + 1, y1 = static_cast<int>(std::ceil(p[1] + r)) + 1;
        b = b.united({x0, y0, x1 - x0, y1 - y0});
    }
    return b;
}

namespace {

double segDist2(double px, double py, std::array<double, 2> a, std::array<double, 2> b)
{
    const double dx = b[0] - a[0], dy = b[1] - a[1], l2 = dx * dx + dy * dy;
    const double t = l2 > 0 ? std::clamp(((px - a[0]) * dx + (py - a[1]) * dy) / l2, 0.0, 1.0) : 0.0;
    const double qx = a[0] + t * dx - px, qy = a[1] + t * dy - py;
    return qx * qx + qy * qy;
}

} // namespace

void paintStrokes(std::vector<uint8_t>& mask, Rect area, const std::vector<SamplingStroke>& strokes)
{
    if (mask.size() != static_cast<size_t>(std::max(area.w, 0)) * static_cast<size_t>(std::max(area.h, 0))) return;
    for (const SamplingStroke& s : strokes) {
        if (s.points.empty()) continue;
        const double r = std::max(s.size / 2, 0.5), r2 = r * r;
        const size_t segs = s.points.size() == 1 ? 1 : s.points.size() - 1;
        for (size_t i = 0; i < segs; ++i) {
            const auto a = s.points[i], b = s.points.size() == 1 ? a : s.points[i + 1];
            const int bx0 = static_cast<int>(std::floor(std::min(a[0], b[0]) - r)), by0 = static_cast<int>(std::floor(std::min(a[1], b[1]) - r));
            const int bx1 = static_cast<int>(std::ceil(std::max(a[0], b[0]) + r)) + 1, by1 = static_cast<int>(std::ceil(std::max(a[1], b[1]) + r)) + 1;
            const Rect box = Rect{bx0, by0, bx1 - bx0, by1 - by0}.intersected(area);
            for (int y = box.y; y < box.bottom(); ++y)
                for (int x = box.x; x < box.right(); ++x)
                    if (segDist2(x + 0.5, y + 0.5, a, b) <= r2) mask[static_cast<size_t>(y - area.y) * area.w + (x - area.x)] = s.add;
        }
    }
}

std::vector<uint8_t> polygonMask(Rect area, const std::vector<std::array<double, 2>>& pts)
{
    const int w = std::max(area.w, 0), h = std::max(area.h, 0);
    std::vector<uint8_t> out(static_cast<size_t>(w) * h, 0);
    if (pts.size() < 3) return out;
    std::vector<std::pair<double, int>> xs;
    for (int row = 0; row < h; ++row) {
        const double cy = area.y + row + 0.5;
        xs.clear();
        for (size_t i = 0; i < pts.size(); ++i) {
            const auto a = pts[i], b = pts[(i + 1) % pts.size()];
            if ((a[1] <= cy) != (b[1] <= cy)) xs.emplace_back(a[0] + (cy - a[1]) / (b[1] - a[1]) * (b[0] - a[0]), a[1] < b[1] ? 1 : -1);
        }
        std::sort(xs.begin(), xs.end());
        int turns = 0;
        for (size_t i = 0; i + 1 < xs.size(); ++i) {
            if (!(turns += xs[i].second)) continue; // un contour qui se recouvre ne laisse pas de trou (PhotoCraft #33243)
            // Centres x + 0,5 dans [xs[i], xs[i + 1][
            const auto col = [&](double v) { return static_cast<int>(std::clamp<long long>(static_cast<long long>(std::ceil(v - 0.5)) - area.x, 0, w)); };
            const int x0 = col(xs[i].first), x1 = std::max(x0, col(xs[i + 1].first));
            std::fill(out.begin() + static_cast<std::ptrdiff_t>(static_cast<size_t>(row) * w + x0), out.begin() + static_cast<std::ptrdiff_t>(static_cast<size_t>(row) * w + x1), 1);
        }
    }
    return out;
}

std::vector<uint8_t> growMask(const std::vector<uint8_t>& mask, int w, int h, int by)
{
    if (by == 0 || w <= 0 || h <= 0) return mask;
    const float r = static_cast<float>(std::min(std::abs(by), 65535));
    std::vector<bool> seeds(mask.size());
    for (size_t i = 0; i < mask.size(); ++i) seeds[i] = by > 0 ? mask[i] != 0 : mask[i] == 0;
    const std::vector<float> d = distanceTransform(seeds, w, h);
    std::vector<uint8_t> out(mask.size());
    for (size_t i = 0; i < mask.size(); ++i) out[i] = by > 0 ? d[i] <= r : d[i] > r;
    return out;
}

double defaultSamplingBrush(Rect hole)
{
    const double w = std::max(hole.w, 50), h = std::max(hole.h, 50);
    return std::round(0.4 * std::sqrt(w * h));
}

} // namespace img

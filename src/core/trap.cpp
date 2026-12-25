#include "trap.h"

#include "channels.h"
#include "document.h"
#include "nativepixels.h"
#include "parallel.h"

#include <algorithm>
#include <array>
#include <utility>
#include <vector>

namespace img {

namespace {

// Maximum glissant sur une ligne (fenêtre [x − r, x + r] coupée aux bords, plancher 0) : blocs de 2r + 1 avec
// maxima préfixe et suffixe, une comparaison par valeur et par sens quelle que soit la largeur
template <typename Get>
void maxLine(float* out, int len, int r, std::vector<float>& prefix, std::vector<float>& suffix, Get get)
{
    if (len <= 0) return;
    r = std::min(r, len - 1);
    const int block = 2 * r + 1;
    prefix.resize(static_cast<size_t>(len));
    suffix.resize(static_cast<size_t>(len));
    float acc = 0;
    for (int i = 0; i < len; ++i) {
        if (i % block == 0) acc = 0;
        acc = std::max(acc, get(i));
        prefix[static_cast<size_t>(i)] = acc;
    }
    acc = 0;
    for (int i = len - 1; i >= 0; --i) {
        if (i == len - 1 || (i + 1) % block == 0) acc = 0;
        acc = std::max(acc, get(i));
        suffix[static_cast<size_t>(i)] = acc;
    }
    // Une fenêtre (2r + 1 au plus) couvre un bloc entier ou la fin d'un bloc et le début du suivant ; coupée au bord,
    // elle commence au début d'un bloc ou finit au bout de la ligne
    for (int x = 0; x < len; ++x) {
        const int lo = std::max(0, x - r), hi = std::min(len - 1, x + r);
        out[x] = lo % block == 0 ? prefix[static_cast<size_t>(hi)]
                 : lo / block == hi / block ? suffix[static_cast<size_t>(lo)]
                                            : std::max(suffix[static_cast<size_t>(lo)], prefix[static_cast<size_t>(hi)]);
    }
}

// Dilatation carrée de la couche c : lignes puis colonnes
std::vector<float> dilate(const float* src, int w, int h, int ch, int c, int r)
{
    std::vector<float> tmp(static_cast<size_t>(w) * static_cast<size_t>(h)), out(tmp.size());
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        thread_local std::vector<float> p, s;
        maxLine(tmp.data() + y * static_cast<size_t>(w), w, r, p, s,
                [&](int x) { return src[(y * static_cast<size_t>(w) + static_cast<size_t>(x)) * static_cast<size_t>(ch) + static_cast<size_t>(c)]; });
    });
    parallelFor(static_cast<size_t>(w), [&](size_t x) {
        thread_local std::vector<float> p, s, col;
        col.resize(static_cast<size_t>(h));
        maxLine(col.data(), h, r, p, s, [&](int y) { return tmp[static_cast<size_t>(y) * static_cast<size_t>(w) + x]; });
        for (int y = 0; y < h; ++y) out[static_cast<size_t>(y) * static_cast<size_t>(w) + x] = col[static_cast<size_t>(y)];
    });
    return out;
}

// Les encres de la plus claire à la plus foncée, dans l'ordre C, M, J, N : le jaune, puis le cyan et le magenta, puis le noir
constexpr int kDarkness[4] = {1, 1, 0, 2};

// Jusqu'où l'encre c s'étend dans un pixel qui porte déjà ces encres : la plus claire passe sous la plus foncée, qui ne bouge
// pas ; le cyan et le magenta se partagent la largeur, le pixel impair au magenta (PhotoCraft #26673)
int reach(int c, const std::array<bool, 4>& present, int width)
{
    int darkest = -1;
    for (size_t k = 0; k < 4; ++k)
        if (present[k]) darkest = std::max(darkest, kDarkness[k]);
    if (kDarkness[c] < darkest) return width;
    if (kDarkness[c] == darkest && c == 0 && present[1]) return width / 2;
    if (kDarkness[c] == darkest && c == 1 && present[0]) return (width + 1) / 2;
    return 0;
}

} // namespace

void trapInks(float* px, int w, int h, int ch, int width)
{
    if (width <= 0 || w <= 0 || h <= 0 || ch < 4) return;
    struct Spread {
        int ink, radius;
        std::vector<float> values;
    };
    std::vector<Spread> spreads; // le noir, la plus foncée, ne s'étend jamais
    for (const auto [c, r] : {std::pair{0, width}, {1, width}, {2, width}, {0, width / 2}, {1, (width + 1) / 2}})
        if (r > 0 && std::none_of(spreads.begin(), spreads.end(), [&](const Spread& s) { return s.ink == c && s.radius == r; }))
            spreads.push_back({c, r, dilate(px, w, h, ch, c, r)});
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        for (int x = 0; x < w; ++x) {
            const size_t i = y * static_cast<size_t>(w) + static_cast<size_t>(x);
            float* p = px + i * static_cast<size_t>(ch);
            // Imprimé là où une encre au moins est posée : le papier reste blanc
            const std::array<bool, 4> present{p[0] > 1e-4f, p[1] > 1e-4f, p[2] > 1e-4f, p[3] > 1e-4f};
            if (present == std::array<bool, 4>{}) continue;
            for (const Spread& s : spreads)
                if (reach(s.ink, present, width) == s.radius) p[s.ink] = std::max(p[s.ink], s.values[i]);
        }
    });
}

Rect trap(Plane& layer, Rect canvas, int width)
{
    const std::shared_ptr<const DocumentColor>& color = layer.pixels.color();
    if (!color || color->format.mode != ColorMode::Cmyk || canvas.empty() || width <= 0) return {};
    const int ch = color->format.channels();
    const Rect local{canvas.x - layer.x, canvas.y - layer.y, canvas.w, canvas.h};
    std::vector<float> px(static_cast<size_t>(canvas.w) * static_cast<size_t>(canvas.h) * static_cast<size_t>(ch));
    readNative(layer.pixels, *color, local, px.data());
    const std::vector<float> before = px;
    trapInks(px.data(), canvas.w, canvas.h, ch, width);
    if (px == before) return {};
    writeNative(layer.pixels, *color, local, px.data());
    return canvas;
}

namespace {

std::vector<AlphaChannel*> spots(Document& doc)
{
    std::vector<AlphaChannel*> out;
    for (AlphaChannel& c : doc.channels)
        if (c.spot) out.push_back(&c);
    return out;
}

} // namespace

bool hasProcessInks(const Document& doc)
{
    if (doc.color.format.mode != ColorMode::Multichannel) return false;
    size_t k = 0;
    for (const AlphaChannel& c : doc.channels) {
        if (!c.spot) continue;
        if (k == kProcessInks.size() || c.color != kProcessInks[k]) return false;
        ++k;
    }
    return k == kProcessInks.size();
}

Rect trapChannels(Document& doc, int width)
{
    const Rect canvas = doc.bounds();
    if (canvas.empty() || width <= 0 || !hasProcessInks(doc)) return {};
    const auto inks = spots(doc);
    const size_t n = static_cast<size_t>(canvas.w) * static_cast<size_t>(canvas.h);
    std::vector<float> px(n * 4), plane(n);
    for (size_t c = 0; c < 4; ++c) {
        for (int y = 0; y < canvas.h; ++y) readCoverage(inks[c]->plane.pixels, canvas.x, canvas.y + y, canvas.w, plane.data() + static_cast<size_t>(y) * static_cast<size_t>(canvas.w));
        for (size_t i = 0; i < n; ++i) px[i * 4 + c] = plane[i];
    }
    const std::vector<float> before = px;
    trapInks(px.data(), canvas.w, canvas.h, 4, width);
    if (px == before) return {};
    for (size_t c = 0; c < 4; ++c) {
        for (size_t i = 0; i < n; ++i) plane[i] = px[i * 4 + c];
        writeCoverage(inks[c]->plane.pixels, doc.color.format.sample, canvas, plane.data());
    }
    return canvas;
}

} // namespace img

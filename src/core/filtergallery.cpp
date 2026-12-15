// Galerie de filtres : réglages et calculs de PhotoCraft (crates/algo/src/artistic.rs, artistic_fx.rs, cutout/).
#include "filtergallery.h"

#include "parallel.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <mutex>
#include <numeric>
#include <queue>
#include <unordered_map>

namespace img::gallery {

namespace {
constexpr ParamKind R = ParamKind::Range, C = ParamKind::Choice, B = ParamKind::Bool;
}

const std::vector<Filter>& filters()
{
    static const std::vector<Filter> all{
        {"coloredPencil", "Colored Pencil", 0, {{"pencilWidth", R, 1, 24, 4, {}}, {"strokePressure", R, 0, 15, 8, {}}, {"paperBrightness", R, 0, 50, 25, {}}}, true, false},
        {"cutout", "Cutout", 0, {{"numberOfLevels", R, 2, 8, 4, {}}, {"edgeSimplicity", R, 0, 10, 4, {}}, {"edgeFidelity", R, 1, 3, 2, {}}}, false, false},
        {"dryBrush", "Dry Brush", 0, {{"brushSize", R, 0, 10, 2, {}}, {"brushDetail", R, 0, 10, 8, {}}, {"texture", R, 1, 3, 1, {}}}, false, false},
        {"filmGrain", "Film Grain", 0, {{"grain", R, 0, 20, 4, {}}, {"highlightArea", R, 0, 20, 0, {}}, {"intensity", R, 0, 10, 10, {}}}, false, false},
        {"fresco", "Fresco", 0, {{"brushSize", R, 0, 10, 2, {}}, {"brushDetail", R, 0, 10, 8, {}}, {"texture", R, 1, 3, 1, {}}}, false, false},
        {"neonGlow", "Neon Glow", 0, {{"glowSize", R, -24, 24, 5, {}}, {"glowBrightness", R, 0, 50, 15, {}}}, true, true},
        {"paintDaubs", "Paint Daubs", 0, {{"brushSize", R, 1, 50, 8, {}}, {"sharpness", R, 0, 40, 7, {}}, {"brushType", C, 0, 0, 0, {"simple", "lightRough", "darkRough", "wideSharp", "wideBlurry", "sparkle"}}}, false, false},
        {"paletteKnife", "Palette Knife", 0, {{"strokeSize", R, 1, 50, 25, {}}, {"strokeDetail", R, 1, 3, 3, {}}, {"softness", R, 0, 10, 0, {}}}, false, false},
        {"plasticWrap", "Plastic Wrap", 0, {{"highlightStrength", R, 0, 20, 15, {}}, {"detail", R, 1, 15, 9, {}}, {"smoothness", R, 1, 15, 7, {}}}, false, false},
        {"posterEdges", "Poster Edges", 0, {{"edgeThickness", R, 0, 10, 2, {}}, {"edgeIntensity", R, 0, 10, 1, {}}, {"posterization", R, 0, 6, 2, {}}}, false, false},
        {"roughPastels", "Rough Pastels", 0, {{"strokeLength", R, 0, 40, 6, {}}, {"strokeDetail", R, 1, 20, 4, {}}, {"texture", C, 0, 0, 0, {"canvas", "brick", "burlap", "sandstone"}}, {"scaling", R, 50, 200, 100, {}}, {"relief", R, 0, 50, 20, {}}, {"light", C, 0, 0, 0, {"bottom", "bottomLeft", "left", "topLeft", "top", "topRight", "right", "bottomRight"}}, {"invert", B, 0, 1, 0, {}}}, false, false},
        {"smudgeStick", "Smudge Stick", 0, {{"strokeLength", R, 0, 10, 2, {}}, {"highlightArea", R, 0, 20, 0, {}}, {"intensity", R, 0, 10, 10, {}}}, false, false},
        {"sponge", "Sponge", 0, {{"brushSize", R, 0, 10, 2, {}}, {"definition", R, 0, 25, 12, {}}, {"smoothness", R, 1, 15, 5, {}}}, false, false},
        {"underpainting", "Underpainting", 0, {{"brushSize", R, 0, 40, 6, {}}, {"textureCoverage", R, 0, 40, 16, {}}, {"texture", C, 0, 0, 0, {"canvas", "brick", "burlap", "sandstone"}}, {"scaling", R, 50, 200, 100, {}}, {"relief", R, 0, 50, 4, {}}, {"light", C, 0, 0, 0, {"top", "topRight", "right", "bottomRight", "bottom", "bottomLeft", "left", "topLeft"}}, {"invert", B, 0, 1, 0, {}}}, false, false},
        {"watercolor", "Watercolor", 0, {{"brushDetail", R, 1, 14, 9, {}}, {"shadowIntensity", R, 0, 10, 1, {}}, {"texture", R, 1, 3, 1, {}}}, false, false},
        {"accentedEdges", "Accented Edges", 1, {{"edgeWidth", R, 1, 14, 2, {}}, {"edgeBrightness", R, 0, 50, 38, {}}, {"smoothness", R, 1, 15, 5, {}}}, false, false},
        {"angledStrokes", "Angled Strokes", 1, {{"directionBalance", R, 0, 100, 50, {}}, {"strokeLength", R, 3, 50, 15, {}}, {"sharpness", R, 0, 10, 3, {}}}, false, false},
        {"crosshatch", "Crosshatch", 1, {{"strokeLength", R, 3, 50, 9, {}}, {"sharpness", R, 0, 20, 6, {}}, {"strength", R, 1, 3, 1, {}}}, false, false},
        {"darkStrokes", "Dark Strokes", 1, {{"balance", R, 0, 10, 5, {}}, {"blackIntensity", R, 0, 10, 6, {}}, {"whiteIntensity", R, 0, 10, 2, {}}}, false, false},
        {"inkOutlines", "Ink Outlines", 1, {{"strokeLength", R, 1, 50, 4, {}}, {"darkIntensity", R, 0, 50, 20, {}}, {"lightIntensity", R, 0, 50, 10, {}}}, false, false},
        {"spatter", "Spatter", 1, {{"sprayRadius", R, 0, 25, 10, {}}, {"smoothness", R, 1, 15, 5, {}}}, false, false},
        {"sprayedStrokes", "Sprayed Strokes", 1, {{"strokeLength", R, 0, 20, 12, {}}, {"sprayRadius", R, 0, 25, 7, {}}, {"strokeDirection", C, 0, 0, 0, {"rightDiagonal", "horizontal", "leftDiagonal", "vertical"}}}, false, false},
        {"sumiE", "Sumi-e", 1, {{"strokeWidth", R, 3, 15, 10, {}}, {"strokePressure", R, 0, 15, 2, {}}, {"contrast", R, 0, 40, 16, {}}}, false, false},
        {"diffuseGlow", "Diffuse Glow", 2, {{"graininess", R, 0, 10, 6, {}}, {"glowAmount", R, 0, 20, 10, {}}, {"clearAmount", R, 0, 20, 15, {}}}, true, false},
        {"glass", "Glass", 2, {{"distortion", R, 0, 20, 5, {}}, {"smoothness", R, 1, 15, 3, {}}, {"texture", C, 0, 0, 0, {"frosted", "blocks", "canvas", "tinyLens"}}, {"scaling", R, 50, 200, 100, {}}, {"invert", B, 0, 1, 0, {}}}, false, false},
        {"oceanRipple", "Ocean Ripple", 2, {{"rippleSize", R, 1, 15, 9, {}}, {"rippleMagnitude", R, 0, 20, 9, {}}}, false, false},
        {"basRelief", "Bas Relief", 3, {{"detail", R, 1, 15, 13, {}}, {"smoothness", R, 1, 15, 3, {}}, {"light", C, 0, 0, 0, {"bottom", "bottomLeft", "left", "topLeft", "top", "topRight", "right", "bottomRight"}}}, true, false},
        {"chalkCharcoal", "Chalk & Charcoal", 3, {{"charcoalArea", R, 0, 20, 6, {}}, {"chalkArea", R, 0, 20, 6, {}}, {"strokePressure", R, 0, 5, 1, {}}}, true, false},
        {"charcoal", "Charcoal", 3, {{"charcoalThickness", R, 1, 7, 1, {}}, {"detail", R, 0, 5, 5, {}}, {"lightDarkBalance", R, 0, 100, 50, {}}}, true, false},
        {"chrome", "Chrome", 3, {{"detail", R, 0, 10, 4, {}}, {"smoothness", R, 0, 10, 7, {}}}, false, false},
        {"conteCrayon", "Conté Crayon", 3, {{"foregroundLevel", R, 1, 15, 11, {}}, {"backgroundLevel", R, 1, 15, 7, {}}, {"texture", C, 0, 0, 0, {"canvas", "brick", "burlap", "sandstone"}}, {"scaling", R, 50, 200, 100, {}}, {"relief", R, 0, 50, 4, {}}, {"light", C, 0, 0, 0, {"top", "topRight", "right", "bottomRight", "bottom", "bottomLeft", "left", "topLeft"}}, {"invert", B, 0, 1, 0, {}}}, true, false},
        {"graphicPen", "Graphic Pen", 3, {{"strokeLength", R, 1, 15, 15, {}}, {"lightDarkBalance", R, 0, 100, 50, {}}, {"strokeDirection", C, 0, 0, 0, {"rightDiagonal", "horizontal", "leftDiagonal", "vertical"}}}, true, false},
        {"halftonePattern", "Halftone Pattern", 3, {{"size", R, 1, 12, 1, {}}, {"contrast", R, 0, 50, 5, {}}, {"patternType", C, 0, 0, 0, {"dot", "circle", "line"}}}, true, false},
        {"notePaper", "Note Paper", 3, {{"imageBalance", R, 0, 50, 25, {}}, {"graininess", R, 0, 20, 10, {}}, {"relief", R, 0, 25, 11, {}}}, true, false},
        {"photocopy", "Photocopy", 3, {{"detail", R, 1, 24, 7, {}}, {"darkness", R, 1, 50, 8, {}}}, true, false},
        {"plaster", "Plaster", 3, {{"imageBalance", R, 0, 50, 20, {}}, {"smoothness", R, 1, 15, 2, {}}, {"light", C, 0, 0, 0, {"top", "topRight", "right", "bottomRight", "bottom", "bottomLeft", "left", "topLeft"}}}, true, false},
        {"reticulation", "Reticulation", 3, {{"density", R, 0, 50, 12, {}}, {"foregroundLevel", R, 0, 50, 40, {}}, {"backgroundLevel", R, 0, 50, 5, {}}}, true, false},
        {"stamp", "Stamp", 3, {{"lightDarkBalance", R, 0, 50, 25, {}}, {"smoothness", R, 1, 50, 5, {}}}, true, false},
        {"tornEdges", "Torn Edges", 3, {{"imageBalance", R, 0, 50, 25, {}}, {"smoothness", R, 1, 15, 11, {}}, {"contrast", R, 1, 25, 17, {}}}, true, false},
        {"waterPaper", "Water Paper", 3, {{"fiberLength", R, 3, 50, 15, {}}, {"brightness", R, 0, 100, 60, {}}, {"contrast", R, 0, 100, 80, {}}}, false, false},
        {"glowingEdges", "Glowing Edges", 4, {{"edgeWidth", R, 1, 14, 2, {}}, {"edgeBrightness", R, 0, 20, 6, {}}, {"smoothness", R, 1, 15, 5, {}}}, false, false},
        {"craquelure", "Craquelure", 5, {{"crackSpacing", R, 2, 100, 15, {}}, {"crackDepth", R, 0, 10, 6, {}}, {"crackBrightness", R, 0, 10, 9, {}}}, false, false},
        {"grain", "Grain", 5, {{"intensity", R, 0, 100, 40, {}}, {"contrast", R, 0, 100, 50, {}}, {"grainType", C, 0, 0, 0, {"regular", "soft", "sprinkles", "clumped", "contrasty", "enlarged", "stippled", "horizontal", "vertical", "speckle"}}}, true, false},
        {"mosaicTiles", "Mosaic Tiles", 5, {{"tileSize", R, 2, 100, 12, {}}, {"groutWidth", R, 1, 15, 3, {}}, {"lightenGrout", R, 0, 10, 9, {}}}, false, false},
        {"patchwork", "Patchwork", 5, {{"squareSize", R, 0, 10, 4, {}}, {"relief", R, 0, 25, 8, {}}}, false, false},
        {"stainedGlass", "Stained Glass", 5, {{"cellSize", R, 2, 50, 10, {}}, {"borderThickness", R, 1, 20, 4, {}}, {"lightIntensity", R, 0, 10, 3, {}}}, true, false},
        {"texturizer", "Texturizer", 5, {{"texture", C, 0, 0, 0, {"canvas", "brick", "burlap", "sandstone"}}, {"scaling", R, 50, 200, 100, {}}, {"relief", R, 0, 50, 4, {}}, {"light", C, 0, 0, 0, {"top", "topRight", "right", "bottomRight", "bottom", "bottomLeft", "left", "topLeft"}}, {"invert", B, 0, 1, 0, {}}}, false, false},
    };
    return all;
}

int find(const std::string& key)
{
    const auto& f = filters();
    for (size_t i = 0; i < f.size(); ++i)
        if (f[i].key == key) return static_cast<int>(i);
    return -1;
}

// ---------------------------------------------------------------- calques d'effet

namespace {
const Param* paramOf(int filter, const std::string& key)
{
    if (filter < 0 || filter >= static_cast<int>(filters().size())) return nullptr;
    for (const Param& p : filters()[static_cast<size_t>(filter)].params)
        if (p.key == key) return &p;
    return nullptr;
}
} // namespace

float Effect::get(const std::string& key) const
{
    const Param* p = paramOf(filter, key);
    if (!p) return 0;
    const auto it = values.find(key);
    float v = it == values.end() ? p->def : it->second;
    switch (p->kind) {
    case ParamKind::Range: return std::isfinite(v) ? std::clamp(v, p->min, p->max) : p->def;
    case ParamKind::Choice: return std::isfinite(v) ? std::clamp(std::round(v), 0.0f, static_cast<float>(p->choices.size()) - 1) : 0;
    case ParamKind::Bool: return std::isfinite(v) && v != 0 ? 1.0f : 0.0f;
    }
    return v;
}

void Effect::set(const std::string& key, float v)
{
    if (paramOf(filter, key)) {
        values[key] = v;
        values[key] = get(key);
    }
}

std::string Effect::choice(const std::string& key) const
{
    const Param* p = paramOf(filter, key);
    if (!p || p->kind != ParamKind::Choice || p->choices.empty()) return {};
    return p->choices[static_cast<size_t>(get(key))];
}

Effect makeEffect(int filter)
{
    Effect e;
    e.filter = std::clamp(filter, 0, static_cast<int>(filters().size()) - 1);
    for (const Param& p : filters()[static_cast<size_t>(e.filter)].params) e.values[p.key] = p.kind == ParamKind::Range ? p.def : 0.0f;
    return e;
}

// ---------------------------------------------------------------- outils (artistic_fx.rs)

namespace {

enum F {
    ColoredPencil, Cutout, DryBrush, FilmGrain, Fresco, NeonGlow, PaintDaubs, PaletteKnife, PlasticWrap, PosterEdges, RoughPastels,
    SmudgeStick, Sponge, Underpainting, Watercolor, AccentedEdges, AngledStrokes, Crosshatch, DarkStrokes, InkOutlines, Spatter,
    SprayedStrokes, SumiE, DiffuseGlow, Glass, OceanRipple, BasRelief, ChalkCharcoal, Charcoal, Chrome, ConteCrayon, GraphicPen,
    HalftonePattern, NotePaper, Photocopy, Plaster, Reticulation, Stamp, TornEdges, WaterPaper, GlowingEdges, Craquelure, Grain,
    MosaicTiles, Patchwork, StainedGlass, Texturizer
};

using Px = std::array<float, 3>;
constexpr float kPi = 3.14159265358979f;

// La fenêtre de travail : couleur sRGB de chaque pixel, coin (x0, y0) dans le document
struct Win {
    int x0 = 0, y0 = 0, w = 0, h = 0;
    std::vector<Px> c;
    std::pair<int, int> xy(size_t i) const { return {x0 + static_cast<int>(i % static_cast<size_t>(w)), y0 + static_cast<int>(i / static_cast<size_t>(w))}; }
    std::vector<float> lum() const;
    Px sample(float x, float y) const;
    Px at(int x, int y) const
    {
        const int xx = std::clamp(x - x0, 0, w - 1), yy = std::clamp(y - y0, 0, h - 1);
        return c[static_cast<size_t>(yy) * static_cast<size_t>(w) + static_cast<size_t>(xx)];
    }
};

inline float smoothstep(float e0, float e1, float x)
{
    if (std::abs(e1 - e0) < 1e-9f) return x >= e1 ? 1.0f : 0.0f;
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}
inline float lum(const Px& p) { return 0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2]; }
inline Px mix(const Px& a, const Px& b, float t) { return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t}; }
template <class Fn> inline Px map(const Px& p, Fn f) { return {f(p[0]), f(p[1]), f(p[2])}; }
inline Px grey(float v) { return {v, v, v}; }
inline float clamp01(float v) { return std::clamp(v, 0.0f, 1.0f); }
inline float posterize(float v, float levels)
{
    const float l = std::max(levels - 1, 1.0f);
    return std::round(clamp01(v) * l) / l;
}
inline Px saturate(const Px& p, float k)
{
    const float l = lum(p);
    return map(p, [&](float v) { return l + (v - l) * k; });
}
inline float remEuclid(float a, float b)
{
    const float r = std::fmod(a, b);
    return r < 0 ? r + b : r;
}
// Conversion à la façon de Rust (troncature, saturée, NaN → 0)
inline int toInt(float v) { return std::isnan(v) ? 0 : static_cast<int>(std::clamp(v, -2.0e9f, 2.0e9f)); }
inline size_t toSize(float v) { return std::isnan(v) || v <= 0 ? 0 : static_cast<size_t>(std::min(v, 1.0e9f)); }

std::vector<float> Win::lum() const
{
    std::vector<float> out(c.size());
    for (size_t i = 0; i < c.size(); ++i) out[i] = gallery::lum(c[i]);
    return out;
}

Px Win::sample(float x, float y) const
{
    const float fx = std::clamp(x - 0.5f - static_cast<float>(x0), 0.0f, static_cast<float>(w - 1));
    const float fy = std::clamp(y - 0.5f - static_cast<float>(y0), 0.0f, static_cast<float>(h - 1));
    const int ax0 = static_cast<int>(std::floor(fx)), ay0 = static_cast<int>(std::floor(fy));
    const int ax1 = std::min(ax0 + 1, w - 1), ay1 = std::min(ay0 + 1, h - 1);
    const float tx = fx - static_cast<float>(ax0), ty = fy - static_cast<float>(ay0);
    const auto g = [&](int xx, int yy) { return c[static_cast<size_t>(yy) * static_cast<size_t>(w) + static_cast<size_t>(xx)]; };
    return mix(mix(g(ax0, ay0), g(ax1, ay0), tx), mix(g(ax0, ay1), g(ax1, ay1), tx), ty);
}

// Pour chaque pixel i de la fenêtre, fn(i, x, y), ligne par ligne en parallèle
template <class Fn> void each(const Win& win, Fn fn)
{
    parallelFor(static_cast<size_t>(win.h), [&](size_t row) {
        const size_t w = static_cast<size_t>(win.w);
        for (size_t k = 0; k < w; ++k) fn(row * w + k, win.x0 + static_cast<int>(k), win.y0 + static_cast<int>(row));
    });
}

inline float hash01(int x, int y, uint32_t c, uint32_t seed)
{
    uint32_t h = static_cast<uint32_t>(x) * 0x8da6b343u ^ static_cast<uint32_t>(y) * 0xd8163841u ^ c * 0xcb1ab31fu ^ seed * 0x9e3779b9u;
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return static_cast<float>(h >> 8) / static_cast<float>(1u << 24);
}

std::pair<float, float> cellPoint(int cx, int cy, float cell, uint32_t seed)
{
    return {(static_cast<float>(cx) + 0.1f + 0.8f * hash01(cx, cy, 11, seed)) * cell, (static_cast<float>(cy) + 0.1f + 0.8f * hash01(cx, cy, 12, seed)) * cell};
}

// Rayons des trois flous par moyenne qui font un flou gaussien de sigma (Kovesi) ; au moins un passage
std::array<size_t, 3> gaussBoxRadii(float sigma)
{
    const float n = 3;
    const float ideal = std::sqrt(12 * sigma * sigma / n + 1);
    int wl = static_cast<int>(std::floor(ideal));
    if (wl % 2 == 0) --wl;
    wl = std::max(wl, 1);
    const int wu = wl + 2;
    const float mf = std::round((12 * sigma * sigma - n * static_cast<float>(wl * wl) - 4 * n * static_cast<float>(wl) - 3 * n) / (-4.0f * static_cast<float>(wl) - 4));
    const size_t m = static_cast<size_t>(std::clamp(mf, 0.0f, n));
    std::array<size_t, 3> r{};
    for (size_t i = 0; i < 3; ++i) r[i] = i < m ? static_cast<size_t>(wl - 1) / 2 : static_cast<size_t>(wu - 1) / 2;
    if (r[0] == 0 && r[1] == 0 && r[2] == 0) r[0] = 1;
    return r;
}

int gs(float sigma)
{
    if (sigma < 0.3f) return 0;
    const auto r = gaussBoxRadii(sigma);
    return static_cast<int>(r[0] + r[1] + r[2]) + 1;
}

// Moyenne glissante de rayon r d'une ligne de n couches (len échantillons espacés de step), bords prolongés
void boxLine(float* data, size_t len, size_t step, size_t n, size_t r, std::vector<double>& scratch)
{
    scratch.resize(len * n);
    for (size_t i = 0; i < len; ++i)
        for (size_t c = 0; c < n; ++c) scratch[i * n + c] = data[i * step + c];
    const double norm = 1.0 / static_cast<double>(2 * r + 1);
    const auto L = static_cast<long>(len), Rr = static_cast<long>(r);
    for (size_t c = 0; c < n; ++c) {
        const auto at = [&](long k) { return scratch[static_cast<size_t>(std::clamp(k, 0L, L - 1)) * n + c]; };
        double acc = 0;
        for (long k = -Rr; k <= Rr; ++k) acc += at(k);
        for (long k = 0; k < L; ++k) {
            data[static_cast<size_t>(k) * step + c] = static_cast<float>(acc * norm);
            acc += at(k + Rr + 1) - at(k - Rr);
        }
    }
}

void boxRows(float* buf, size_t w, size_t h, size_t n, size_t r)
{
    if (r == 0 || w == 0) return;
    parallelFor(h, [&](size_t y) {
        std::vector<double> s;
        boxLine(buf + y * w * n, w, n, n, r, s);
    });
}

void boxCols(float* buf, size_t w, size_t h, size_t n, size_t r)
{
    if (r == 0 || h == 0) return;
    parallelFor(w, [&](size_t x) {
        std::vector<double> s;
        boxLine(buf + x * n, h, w * n, n, r, s);
    });
}

void boxBlurN(std::vector<float>& buf, size_t w, size_t h, size_t n, size_t r)
{
    boxRows(buf.data(), w, h, n, r);
    boxCols(buf.data(), w, h, n, r);
}

void gaussBlurN(float* buf, size_t w, size_t h, size_t n, float sigma)
{
    if (sigma < 0.3f) return;
    const auto radii = gaussBoxRadii(sigma);
    for (size_t r : radii) boxRows(buf, w, h, n, r);
    for (size_t r : radii) boxCols(buf, w, h, n, r);
}

void blur1(std::vector<float>& p, int w, int h, float sigma) { gaussBlurN(p.data(), static_cast<size_t>(w), static_cast<size_t>(h), 1, sigma); }
void blur3(std::vector<Px>& c, int w, int h, float sigma) { gaussBlurN(c.data()->data(), static_cast<size_t>(w), static_cast<size_t>(h), 3, sigma); }

// Gradient de Sobel (bords prolongés)
void sobel(const std::vector<float>& p, int w, int h, std::vector<float>& gx, std::vector<float>& gy)
{
    gx.assign(p.size(), 0);
    gy.assign(p.size(), 0);
    const auto at = [&](int x, int y) { return p[static_cast<size_t>(std::clamp(y, 0, h - 1)) * static_cast<size_t>(w) + static_cast<size_t>(std::clamp(x, 0, w - 1))]; };
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        for (int x = 0; x < w; ++x) {
            const size_t i = yy * static_cast<size_t>(w) + static_cast<size_t>(x);
            gx[i] = ((at(x + 1, y - 1) + 2 * at(x + 1, y) + at(x + 1, y + 1)) - (at(x - 1, y - 1) + 2 * at(x - 1, y) + at(x - 1, y + 1))) / 8;
            gy[i] = ((at(x - 1, y + 1) + 2 * at(x, y + 1) + at(x + 1, y + 1)) - (at(x - 1, y - 1) + 2 * at(x, y - 1) + at(x + 1, y - 1))) / 8;
        }
    });
}

std::vector<float> gradMag(const std::vector<float>& p, int w, int h)
{
    std::vector<float> gx, gy;
    sobel(p, w, h, gx, gy);
    for (size_t i = 0; i < gx.size(); ++i) gx[i] = std::sqrt(gx[i] * gx[i] + gy[i] * gy[i]);
    return gx;
}

// Moyenne glissante de rayon r pas le long de la direction d ((1,0), (0,1), (1,1) ou (1,-1)), n couches
void lineBlur(float* buf, size_t n, int w, int h, std::pair<int, int> d, size_t r)
{
    if (r == 0 || w == 0 || h == 0) return;
    const auto inside = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h; };
    const double norm = 1.0 / static_cast<double>(2 * r + 1);
    std::vector<size_t> idx;
    std::vector<double> vals;
    const auto R = static_cast<long>(r);
    for (int sy = 0; sy < h; ++sy)
        for (int sx = 0; sx < w; ++sx) {
            if (inside(sx - d.first, sy - d.second)) continue; // pas le début d'une ligne
            idx.clear();
            for (int x = sx, y = sy; inside(x, y); x += d.first, y += d.second) idx.push_back((static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * n);
            const auto m = static_cast<long>(idx.size());
            for (size_t c = 0; c < n; ++c) {
                vals.clear();
                for (size_t o : idx) vals.push_back(buf[o + c]);
                const auto at = [&](long k) { return vals[static_cast<size_t>(std::clamp(k, 0L, m - 1))]; };
                double acc = 0;
                for (long k = -R; k <= R; ++k) acc += at(k);
                for (long k = 0; k < m; ++k) {
                    buf[idx[static_cast<size_t>(k)] + c] = static_cast<float>(acc * norm);
                    acc += at(k + R + 1) - at(k - R);
                }
            }
        }
}

void lineBlur3(std::vector<Px>& c, int w, int h, std::pair<int, int> d, size_t r) { lineBlur(c.data()->data(), 3, w, h, d, r); }

std::pair<int, int> direction(const std::string& name)
{
    if (name == "horizontal") return {1, 0};
    if (name == "vertical") return {0, 1};
    if (name == "leftDiagonal") return {1, 1};
    return {1, -1}; // rightDiagonal : du bas à gauche vers le haut à droite
}

// Lissage de Kuwahara (le plus uni des quatre quadrants) : la base picturale de plusieurs filtres Artistiques
void kuwahara(Win& win, size_t r)
{
    const size_t h2 = std::max<size_t>((r + 1) / 2, 1);
    const size_t w = static_cast<size_t>(win.w), h = static_cast<size_t>(win.h);
    std::vector<float> m;
    m.reserve(w * h * 5);
    for (const Px& p : win.c) {
        const float l = lum(p);
        m.insert(m.end(), {p[0], p[1], p[2], l, l * l});
    }
    boxBlurN(m, w, h, 5, h2);
    const long o = static_cast<long>(h2);
    const auto get = [&](long x, long y) {
        return &m[(static_cast<size_t>(std::clamp(y, 0L, static_cast<long>(h) - 1)) * w + static_cast<size_t>(std::clamp(x, 0L, static_cast<long>(w) - 1))) * 5];
    };
    parallelFor(h, [&](size_t yy) {
        const long y = static_cast<long>(yy);
        for (long x = 0; x < static_cast<long>(w); ++x) {
            float best = 3.4e38f;
            Px col{};
            for (const auto& [dx, dy] : {std::pair{-o, -o}, std::pair{o, -o}, std::pair{-o, o}, std::pair{o, o}}) {
                const float* q = get(x + dx, y + dy);
                const float var = q[4] - q[3] * q[3];
                if (var < best) {
                    best = var;
                    col = {q[0], q[1], q[2]};
                }
            }
            win.c[yy * w + static_cast<size_t>(x)] = col;
        }
    });
}

int kuwaharaReach(size_t r) { return 2 * static_cast<int>(std::max<size_t>((r + 1) / 2, 1)) + 1; }

void unsharp(Win& win, float sigma, float amount)
{
    if (amount <= 0) return;
    std::vector<Px> b = win.c;
    blur3(b, win.w, win.h, sigma);
    for (size_t i = 0; i < b.size(); ++i)
        for (size_t c = 0; c < 3; ++c) win.c[i][c] += (win.c[i][c] - b[i][c]) * amount;
}

// Bruit de valeurs lissé (0 à 1) sur un réseau unité
float vnoise(float x, float y, uint32_t seed)
{
    const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
    const float tx = x - static_cast<float>(ix), ty = y - static_cast<float>(iy);
    const float sx = tx * tx * (3 - 2 * tx), sy = ty * ty * (3 - 2 * ty);
    const auto h = [&](int a, int b) { return hash01(a, b, 0, seed); };
    const float top = h(ix, iy) + (h(ix + 1, iy) - h(ix, iy)) * sx;
    const float bot = h(ix, iy + 1) + (h(ix + 1, iy + 1) - h(ix, iy + 1)) * sx;
    return top + (bot - top) * sy;
}

float fbm(float x, float y, uint32_t seed)
{
    return vnoise(x, y, seed) * 0.57f + vnoise(x * 2.03f, y * 2.03f, seed ^ 0x51u) * 0.29f + vnoise(x * 4.1f, y * 4.1f, seed ^ 0xa3u) * 0.14f;
}

// Texture de traits : bruit étiré de len pixels le long de d et wid en travers
float strokes(int x, int y, std::pair<int, int> d, float len, float wid, uint32_t seed)
{
    const float dx = static_cast<float>(d.first), dy = static_cast<float>(d.second);
    const float l = std::max(std::sqrt(dx * dx + dy * dy), 1e-6f);
    const float ux = dx / l, uy = dy / l, fx = static_cast<float>(x), fy = static_cast<float>(y);
    const float u = fx * ux + fy * uy, v = -fx * uy + fy * ux;
    return vnoise(u / std::max(len, 0.5f), v / std::max(wid, 0.3f), seed);
}

// Repeint en traits distincts de len × wid pixels le long de d : chaque trait prend la couleur de src en son milieu.
// Rend aussi la place du pixel le long de son trait (0 au début, 1 à la fin).
std::pair<Px, float> paintStroke(const Win& src, int x, int y, std::pair<int, int> d, float len, float wid, uint32_t seed)
{
    const float dx = static_cast<float>(d.first), dy = static_cast<float>(d.second);
    const float l = std::max(std::sqrt(dx * dx + dy * dy), 1e-6f);
    const float ux = dx / l, uy = dy / l;
    len = std::max(len, 1.0f);
    wid = std::max(wid, 0.5f);
    const float fx = static_cast<float>(x) + 0.5f, fy = static_cast<float>(y) + 0.5f;
    const float u = fx * ux + fy * uy, v = -fx * uy + fy * ux;
    const int lane = static_cast<int>(std::floor(v / wid));
    const float off = hash01(lane, 0, 0, seed) * len;
    const float t = remEuclid((u + off) / len, 1.0f);
    const float du = (0.5f - t) * len;
    return {src.sample(fx + du * ux, fy + du * uy), t};
}

// Vers la lumière, en coordonnées de l'image (y vers le bas)
std::pair<float, float> lightDir(const std::string& name)
{
    const float s = 0.70710678f;
    if (name == "bottom") return {0, 1};
    if (name == "bottomLeft") return {-s, s};
    if (name == "left") return {-1, 0};
    if (name == "topLeft") return {-s, -s};
    if (name == "topRight") return {s, -s};
    if (name == "right") return {1, 0};
    if (name == "bottomRight") return {s, s};
    return {0, -1};
}

// Éclairement de Lambert (1 = à plat) d'un relief de gradient (gx, gy)
inline float shade(float gx, float gy, std::pair<float, float> light, float k)
{
    const float nx = -k * gx, ny = -k * gy, nz = 1;
    const float nl = std::sqrt(nx * nx + ny * ny + nz * nz);
    const float lx = light.first, ly = light.second, lz = 1;
    const float ll = std::sqrt(lx * lx + ly * ly + lz * lz);
    const float d = (nx * lx + ny * ly + nz * lz) / (nl * ll);
    return d / (lz / ll);
}

// Vannerie de fils de p pixels, irrégularité noise
float weave(float x, float y, float p, float noise)
{
    const int cx = static_cast<int>(std::floor(x / p)), cy = static_cast<int>(std::floor(y / p));
    const bool overH = (((cx + cy) % 2) + 2) % 2 == 0;
    const float u = remEuclid(x, p) / p, v = remEuclid(y, p) / p;
    const float ridge = overH ? std::sin(v * kPi) : std::sin(u * kPi);
    const float n = vnoise(x / (p * 0.7f), y / (p * 2.0f), 97);
    return ridge * (1 - noise) + n * noise;
}

// Textures (hauteurs 0 à 1) en coordonnées du document ; s : échelle (1 = 100 %)
float texture(const std::string& kind, float x, float y, float s)
{
    x /= s;
    y /= s;
    if (kind == "brick") {
        const float bw = 24, bh = 12;
        const float row = std::floor(y / bh);
        const float xo = x + (static_cast<int>(row) % 2 == 0 ? 0 : bw / 2);
        const float u = remEuclid(xo, bw), v = remEuclid(y, bh);
        const float d = std::min(std::min(u, bw - u), std::min(v, bh - v));
        return smoothstep(0.6f, 2.2f, d) * (0.85f + 0.15f * vnoise(x / 3, y / 3, 91));
    }
    if (kind == "burlap") return weave(x, y, 7.0f, 0.35f);
    if (kind == "canvas") return weave(x, y, 3.5f, 0.18f);
    if (kind == "sandstone") return fbm(x / 7, y / 7, 93) * 0.7f + hash01(toInt(x), toInt(y), 0, 94) * 0.3f;
    if (kind == "blocks") {
        const float b = 18;
        const float u = remEuclid(x, b) / b, v = remEuclid(y, b) / b;
        return std::min(std::min(std::min(u, 1 - u), std::min(v, 1 - v)) * 4, 1.0f);
    }
    if (kind == "frosted") return fbm(x / 2.5f, y / 2.5f, 95);
    if (kind == "tinyLens") {
        const float p = 12;
        const float u = (remEuclid(x, p) / p - 0.5f) * 2, v = (remEuclid(y, p) / p - 0.5f) * 2;
        return std::sqrt(std::max(1 - (u * u + v * v), 0.0f));
    }
    return 0.5f;
}

// Placage de texture : relief d'une texture, dosé par pixel par weight de sa couleur (0 à 1)
template <class W> void texturizeBy(Win& win, const std::string& kind, float scaling, float relief, const std::string& light, bool invert, W weight)
{
    if (relief <= 0) return;
    const float s = std::clamp(scaling / 100, 0.5f, 2.0f);
    const auto l = lightDir(light);
    const float k = relief / 50 * 3;
    const float sign = invert ? -1.0f : 1.0f;
    each(win, [&](size_t i, int x, int y) {
        const float fx = static_cast<float>(x), fy = static_cast<float>(y);
        const float gx = (texture(kind, fx + 1, fy, s) - texture(kind, fx - 1, fy, s)) * 0.5f * sign;
        const float gy = (texture(kind, fx, fy + 1, s) - texture(kind, fx, fy - 1, s)) * 0.5f * sign;
        const float f = 1 + (std::clamp(shade(gx, gy, l, k), 0.0f, 2.0f) - 1) * weight(win.c[i]);
        win.c[i] = map(win.c[i], [f](float v) { return v * f; });
    });
}

void texturize(Win& win, const std::string& kind, float scaling, float relief, const std::string& light, bool invert)
{
    texturizeBy(win, kind, scaling, relief, light, invert, [](const Px&) { return 1.0f; });
}

// Points des cellules les plus proches (distances au premier et au deuxième, et le premier)
std::tuple<float, float, std::pair<float, float>> voronoi(float x, float y, float cell, uint32_t seed)
{
    const int cx = static_cast<int>(std::floor(x / cell)), cy = static_cast<int>(std::floor(y / cell));
    float d1 = 3.4e38f, d2 = 3.4e38f;
    std::pair<float, float> p1{x, y};
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i) {
            const auto p = cellPoint(cx + i, cy + j, cell, seed);
            const float d = std::sqrt((p.first - x) * (p.first - x) + (p.second - y) * (p.second - y));
            if (d < d1) {
                d2 = d1;
                d1 = d;
                p1 = p;
            } else if (d < d2) {
                d2 = d;
            }
        }
    return {d1, d2, p1};
}

// Éclaircit les hautes lumières (« Zone de lumière » et « Intensité » de Grain photo et d'Étalement)
Px highlights(const Px& p, float l, float area, float intensity)
{
    if (area <= 0) return p;
    const float m = smoothstep(1 - area / 20 * 0.75f, 1.02f, l) * (1 - intensity / 10 * 0.6f);
    return map(p, [m](float v) { return v + (1 - v) * m; });
}

float halftoneCell(const Effect& e) { return 1.5f + 2 * std::clamp(e.get("size"), 1.0f, 12.0f); }

const std::vector<float>& halftoneDotRanks()
{
    static const std::vector<float> ranks = [] {
        constexpr int N = 128;
        std::vector<float> v(N * N);
        for (int i = 0; i < N * N; ++i) {
            const float u = (static_cast<float>(i % N) + 0.5f) / N, w = (static_cast<float>(i / N) + 0.5f) / N;
            v[static_cast<size_t>(i)] = (std::cos(2 * kPi * u) + std::cos(2 * kPi * w)) / 2;
        }
        std::sort(v.begin(), v.end());
        return v;
    }();
    return ranks;
}

std::vector<float> halftoneOffsets(float gain)
{
    const float half = 0.5f / std::max(gain, 1e-3f);
    const auto cover = [&](float tau) {
        const float a = tau - half, z = tau + half;
        const float solid = std::clamp(a, 0.0f, 1.0f);
        const float r0 = std::clamp(a, 0.0f, 1.0f), r1 = std::clamp(z, 0.0f, 1.0f);
        const float ramp = r1 > r0 ? (0.5f + tau * gain) * (r1 - r0) - 0.5f * gain * (r1 * r1 - r0 * r0) : 0.0f;
        return solid + ramp;
    };
    std::vector<float> out(256);
    for (int i = 0; i < 256; ++i) {
        const float target = static_cast<float>(i) / 255;
        float lo = -half - 1, hi = 1 + half + 1;
        for (int k = 0; k < 40; ++k) {
            const float mid = (lo + hi) / 2;
            if (cover(mid) < target) lo = mid;
            else hi = mid;
        }
        out[static_cast<size_t>(i)] = i == 0 ? -half - 1 : i == 255 ? 1 + half + 1 : (lo + hi) / 2;
    }
    return out;
}

size_t daubsRadius(const Effect& e)
{
    const std::string t = e.choice("brushType");
    const bool wide = t == "wideSharp" || t == "wideBlurry";
    return toSize(std::max(e.get("brushSize") / 2 * (wide ? 1.5f : 1.0f), 1.0f));
}
float plasticSigma(const Effect& e) { return 0.5f + e.get("smoothness") * 0.5f + (15 - e.get("detail")) * 0.2f; }
size_t watercolorRadius(const Effect& e) { return 1 + toSize((15 - e.get("brushDetail")) / 2.5f); }
float fiberLength(const Effect& e) { return std::clamp(e.get("fiberLength"), 3.0f, 50.0f); }
float basreliefSigma(const Effect& e) { return 0.3f + e.get("smoothness") * 0.5f + (15 - e.get("detail")) * 0.12f; }
float patchSize(const Effect& e) { return 3 + e.get("squareSize") * 1.5f; }
float glassCell(const Effect& e) { return e.get("cellSize") * 1.6f + 1; }

std::array<float, 3> normalize3(std::array<float, 3> v)
{
    const float l = std::max(std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]), 1e-9f);
    return {v[0] / l, v[1] / l, v[2] / l};
}

} // namespace

// ---------------------------------------------------------------- Découpage (cutout/)

namespace {

uint32_t findRoot(std::vector<uint32_t>& parent, uint32_t i)
{
    while (parent[i] != i) {
        parent[i] = parent[parent[i]];
        i = parent[i];
    }
    return i;
}

float bySimplicity(const std::array<float, 11>& table, float simplicity)
{
    const float s = std::isfinite(simplicity) ? std::clamp(simplicity, 0.0f, 10.0f) : 0.0f;
    const size_t i = std::min<size_t>(static_cast<size_t>(std::floor(s)), 9);
    const float t = s - static_cast<float>(i);
    return table[i] + (table[i + 1] - table[i]) * t;
}

// Bandes de tons (moyenne des trois couches, Nombre de niveaux pas égaux), zones 4-connexes d'une bande ; les
// zones plus petites que l'aire de Simplicité des contours se fondent, la plus petite d'abord, dans la voisine
// avec qui elles partagent le plus de bord ; chaque zone prend la couleur moyenne de ses pixels. Les contours
// sont adoucis (filtre de majorité dont le rayon suit la tolérance de PhotoCraft) au lieu d'être tracés en
// polygones.
void cutout(Win& win, int levelsIn, float simplicity, float fidelity)
{
    const size_t w = static_cast<size_t>(win.w), h = static_cast<size_t>(win.h);
    if (w == 0 || h == 0) return;
    const int levels = std::clamp(levelsIn, 2, 8);
    std::vector<uint8_t> labels(w * h);
    for (size_t i = 0; i < labels.size(); ++i) {
        const Px& p = win.c[i];
        float v = (p[0] + p[1] + p[2]) / 3;
        v = std::isfinite(v) ? std::clamp(v, 0.0f, 1.0f) : 0.0f;
        labels[i] = static_cast<uint8_t>(std::min(static_cast<int>(v * static_cast<float>(levels)), levels - 1));
    }
    // Zones 4-connexes, numérotées dans l'ordre du balayage
    std::vector<uint32_t> comp(w * h), parent;
    for (size_t y = 0; y < h; ++y)
        for (size_t x = 0; x < w; ++x) {
            const size_t i = y * w + x;
            const bool up = y > 0 && labels[i - w] == labels[i], left = x > 0 && labels[i - 1] == labels[i];
            if (up && left) {
                const uint32_t ra = findRoot(parent, comp[i - w]), rb = findRoot(parent, comp[i - 1]);
                const uint32_t lo = std::min(ra, rb), hi = std::max(ra, rb);
                parent[hi] = lo;
                comp[i] = lo;
            } else if (up) {
                comp[i] = comp[i - w];
            } else if (left) {
                comp[i] = comp[i - 1];
            } else {
                parent.push_back(static_cast<uint32_t>(parent.size()));
                comp[i] = static_cast<uint32_t>(parent.size() - 1);
            }
        }
    std::vector<uint32_t> index(parent.size(), UINT32_MAX);
    uint32_t n = 0;
    for (uint32_t& c : comp) {
        const uint32_t root = findRoot(parent, c);
        if (index[root] == UINT32_MAX) index[root] = n++;
        c = index[root];
    }
    // Fusion des petites zones
    std::vector<uint32_t> area(n, 0);
    std::vector<std::array<double, 3>> sum(n, {0, 0, 0});
    for (size_t i = 0; i < comp.size(); ++i) {
        ++area[comp[i]];
        for (size_t c = 0; c < 3; ++c) sum[comp[i]][c] += win.c[i][c];
    }
    std::unordered_map<uint64_t, uint32_t> shared;
    for (size_t y = 0; y < h; ++y)
        for (size_t x = 0; x < w; ++x) {
            const uint32_t a = comp[y * w + x];
            for (const auto& [nx, ny] : {std::pair{x + 1, y}, std::pair{x, y + 1}})
                if (nx < w && ny < h) {
                    const uint32_t b = comp[ny * w + nx];
                    if (a != b) ++shared[(static_cast<uint64_t>(std::min(a, b)) << 32) | std::max(a, b)];
                }
        }
    std::vector<std::vector<std::pair<uint32_t, uint32_t>>> adj(n);
    std::vector<std::pair<uint64_t, uint32_t>> pairs(shared.begin(), shared.end());
    std::sort(pairs.begin(), pairs.end());
    for (const auto& [key, len] : pairs) {
        const auto a = static_cast<uint32_t>(key >> 32), b = static_cast<uint32_t>(key);
        adj[a].push_back({b, len});
        adj[b].push_back({a, len});
    }
    static constexpr std::array<float, 11> kArea{25, 25, 25, 50, 100, 400, 1500, 5000, 10000, 16000, 30000};
    const auto minArea = static_cast<uint32_t>(std::round(bySimplicity(kArea, simplicity)));
    std::vector<uint32_t> owner(n);
    std::iota(owner.begin(), owner.end(), 0u);
    using Item = std::pair<uint32_t, uint32_t>;
    std::priority_queue<Item, std::vector<Item>, std::greater<>> heap;
    for (uint32_t i = 0; i < n; ++i)
        if (area[i] < minArea) heap.push({area[i], i});
    while (!heap.empty()) {
        const auto [a, id] = heap.top();
        heap.pop();
        if (findRoot(owner, id) != id || area[id] != a || a >= minArea) continue;
        std::vector<std::pair<uint32_t, uint32_t>> nb;
        for (const auto& [k, len] : adj[id]) {
            const uint32_t r = findRoot(owner, k);
            if (r != id) nb.push_back({r, len});
        }
        adj[id].clear();
        std::sort(nb.begin(), nb.end());
        std::vector<std::pair<uint32_t, uint32_t>> merged;
        for (const auto& e : nb) {
            if (!merged.empty() && merged.back().first == e.first) merged.back().second += e.second;
            else merged.push_back(e);
        }
        if (merged.empty()) continue;
        // La voisine au plus long bord commun ; à égalité, la plus petite
        auto best = merged.front();
        for (const auto& e : merged)
            if (e.second > best.second || (e.second == best.second && e.first < best.first)) best = e;
        const uint32_t t = best.first;
        owner[id] = t;
        area[t] += area[id];
        for (size_t c = 0; c < 3; ++c) sum[t][c] += sum[id][c];
        for (const auto& e : merged)
            if (e.first != t) adj[t].push_back(e);
        if (area[t] < minArea) heap.push({area[t], t});
    }
    std::vector<uint32_t> reg(comp.size());
    std::vector<Px> colours;
    std::vector<uint32_t> regionOf(n, UINT32_MAX);
    for (size_t i = 0; i < comp.size(); ++i) {
        const uint32_t root = findRoot(owner, comp[i]);
        if (regionOf[root] == UINT32_MAX) {
            regionOf[root] = static_cast<uint32_t>(colours.size());
            const double a = std::max<uint32_t>(area[root], 1);
            colours.push_back({static_cast<float>(sum[root][0] / a), static_cast<float>(sum[root][1] / a), static_cast<float>(sum[root][2] / a)});
        }
        reg[i] = regionOf[root];
    }
    // Contours adoucis : majorité sur un carré dont le rayon suit la tolérance de PhotoCraft (plus grossière avec la
    // Simplicité, plus fine avec la Fidélité)
    static constexpr std::array<float, 11> kTol{0.5f, 0.5f, 0.6f, 0.8f, 1.0f, 1.5f, 2.5f, 4.0f, 7.0f, 12.0f, 20.0f};
    const float tol = bySimplicity(kTol, simplicity) * std::pow(2.0f, 2.0f - std::clamp(fidelity, 1.0f, 3.0f));
    const int r = std::clamp(static_cast<int>(std::round(tol * 0.5f)), 0, 3);
    if (r > 0) {
        std::vector<uint32_t> out(reg.size());
        parallelFor(h, [&](size_t yy) {
            std::vector<std::pair<uint32_t, int>> count;
            for (size_t xx = 0; xx < w; ++xx) {
                count.clear();
                for (int dy = -r; dy <= r; ++dy)
                    for (int dx = -r; dx <= r; ++dx) {
                        const size_t sx = static_cast<size_t>(std::clamp(static_cast<int>(xx) + dx, 0, static_cast<int>(w) - 1));
                        const size_t sy = static_cast<size_t>(std::clamp(static_cast<int>(yy) + dy, 0, static_cast<int>(h) - 1));
                        const uint32_t l = reg[sy * w + sx];
                        auto it = std::find_if(count.begin(), count.end(), [l](const auto& c) { return c.first == l; });
                        if (it == count.end()) count.push_back({l, 1});
                        else ++it->second;
                    }
                const uint32_t self = reg[yy * w + xx];
                auto best = std::find_if(count.begin(), count.end(), [self](const auto& c) { return c.first == self; });
                for (auto it = count.begin(); it != count.end(); ++it)
                    if (it->second > best->second) best = it;
                out[yy * w + xx] = best->first;
            }
        });
        reg.swap(out);
    }
    for (size_t i = 0; i < reg.size(); ++i) win.c[i] = colours[reg[i]];
    // Bords lissés : un pixel voisin d'une autre zone prend la moyenne de ses 3 × 3 voisins
    const std::vector<Px> flat = win.c;
    parallelFor(h, [&](size_t y) {
        for (size_t x = 0; x < w; ++x) {
            const size_t i = y * w + x;
            const bool edge = (x > 0 && reg[i - 1] != reg[i]) || (x + 1 < w && reg[i + 1] != reg[i]) || (y > 0 && reg[i - w] != reg[i])
                              || (y + 1 < h && reg[i + w] != reg[i]);
            if (!edge) continue;
            Px acc{0, 0, 0};
            int k = 0;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    const long sx = static_cast<long>(x) + dx, sy = static_cast<long>(y) + dy;
                    if (sx < 0 || sy < 0 || sx >= static_cast<long>(w) || sy >= static_cast<long>(h)) continue;
                    const Px& q = flat[static_cast<size_t>(sy) * w + static_cast<size_t>(sx)];
                    for (size_t c = 0; c < 3; ++c) acc[c] += q[c];
                    ++k;
                }
            win.c[i] = map(acc, [k](float v) { return v / static_cast<float>(k); });
        }
    });
}

} // namespace

// ---------------------------------------------------------------- portée

int reach(const std::vector<Effect>& effects)
{
    long total = 0;
    for (const Effect& e : effects) {
        if (!e.visible) continue;
        const auto g = [&](const char* k) { return e.get(k); };
        int r = 0;
        switch (e.filter) {
        case ColoredPencil: r = 2; break;
        case Cutout: return 1 << 20; // toute l'image : les zones sont tracées sur l'ensemble
        case DryBrush:
        case Fresco: r = kuwaharaReach(1 + toSize(g("brushSize"))) + gs(1.0f) + 2; break;
        case FilmGrain:
        case DiffuseGlow:
        case ChalkCharcoal:
        case Reticulation:
        case Grain:
        case MosaicTiles:
        case Texturizer:
        case ConteCrayon:
        case Craquelure: r = 0; break;
        case RoughPastels: r = gs(0.6f + 1.2f) + toInt((2 + g("strokeLength")) / 2) + 3; break;
        case NeonGlow: r = gs(std::abs(g("glowSize")) * 0.6f + 0.5f); break;
        case PaintDaubs: r = kuwaharaReach(daubsRadius(e)) + gs(1.5f) + 1; break;
        case PaletteKnife: r = kuwaharaReach(toSize(std::max(g("strokeSize") / 3, 1.0f))) + gs(g("softness") * 0.5f); break;
        case PlasticWrap: r = gs(plasticSigma(e)) + 2; break;
        case PosterEdges: r = gs(0.6f + g("edgeThickness") * 0.6f) + 2; break;
        case SmudgeStick: r = toInt(g("strokeLength") * 1.5f) + 2; break;
        case Sponge: r = kuwaharaReach(1 + toSize(g("brushSize"))); break;
        case Underpainting: r = gs(0.5f + g("brushSize") * 0.4f); break;
        case Watercolor: r = kuwaharaReach(watercolorRadius(e)) + 2; break;
        case AccentedEdges: r = gs(0.4f + g("smoothness") * 0.3f) + gs(g("edgeWidth") * 0.5f) + 2; break;
        case AngledStrokes: r = gs(0.8f) + toInt(std::max(g("strokeLength"), 3.0f) / 2) + gs(1.0f) + 3; break;
        case Crosshatch: r = toInt(g("strokeLength") / 3) + gs(1.0f) + 2; break;
        case DarkStrokes: r = 9; break;
        case InkOutlines: r = toInt(g("strokeLength") / 2) + 3; break;
        case Spatter: r = toInt(std::ceil(g("sprayRadius") * 1.5f)) + 2; break;
        case SprayedStrokes: r = toInt(std::ceil(g("sprayRadius"))) + toInt(g("strokeLength") / 2) + 3; break;
        case SumiE: r = gs(g("strokeWidth") * 0.2f) + toInt(g("strokeWidth") / 2) + 2; break;
        case Glass: r = toInt(std::ceil(g("distortion") * 2)) + 2; break;
        case OceanRipple: r = toInt(std::ceil(g("rippleMagnitude") * 0.9f)) + 2; break;
        case BasRelief: r = gs(basreliefSigma(e)) + 2; break;
        case Charcoal: r = gs(1.0f) + 2; break;
        case Chrome: r = gs(1 + g("smoothness") * 0.4f) + 2; break;
        case GraphicPen: r = toInt(g("strokeLength") / 2) + 2; break;
        case HalftonePattern: r = gs(halftoneCell(e) * 0.15f); break;
        case NotePaper: r = gs(1.0f) + gs(1.2f) + 2; break;
        case Photocopy: r = gs(1 + g("detail") * 0.5f); break;
        case Plaster: r = gs(0.5f + g("smoothness") * 0.8f) + gs(1.5f) + 2; break;
        case Stamp: r = gs(0.3f + g("smoothness") * 0.3f); break;
        case TornEdges: r = gs(1.0f); break;
        case WaterPaper: r = 2 * toInt(fiberLength(e) / 6) + 2; break;
        case GlowingEdges: r = gs(0.3f + g("smoothness") * 0.25f) + gs(g("edgeWidth") * 0.4f) + 2; break;
        case Patchwork: r = toInt(std::ceil(patchSize(e))) + 2; break;
        case StainedGlass: r = toInt(std::ceil(glassCell(e) * 2.5f)) + 2; break;
        default: break;
        }
        total += r;
    }
    return static_cast<int>(std::min<long>(total, 1 << 20));
}

// ---------------------------------------------------------------- calcul

namespace {

void applyEffect(const Effect& e, Win& win, const Rect& bounds)
{
    const auto g = [&](const char* k) { return e.get(k); };
    const int w = win.w, h = win.h;
    const Px fg = e.foreground, bg = e.background;
    const size_t count = win.c.size();
    switch (e.filter) {
    // ---- Artistiques
    case ColoredPencil: {
        const float pw = g("pencilWidth"), pressure = g("strokePressure") / 15;
        const Px paper = map(bg, [&](float v) { return v * (0.7f + 0.3f * g("paperBrightness") / 50); });
        const std::vector<float> l = win.lum();
        const std::vector<float> e2 = gradMag(l, w, h);
        each(win, [&](size_t i, int x, int y) {
            const float d = 1 - l[i];
            const float h1 = strokes(x, y, {1, 1}, 5 + pw * 3, 0.5f + pw * 0.45f, 11);
            const float h2 = strokes(x, y, {1, -1}, 5 + pw * 3, 0.5f + pw * 0.45f, 12);
            const float hatch = std::max(h1, h2 * smoothstep(0.3f, 0.8f, d));
            const float cov = clamp01(d * (0.55f + pressure) + e2[i] * 3 - (1 - hatch) * 0.8f + 0.25f);
            win.c[i] = mix(paper, map(win.c[i], [](float v) { return v * 0.88f; }), cov);
        });
        break;
    }
    case Cutout: cutout(win, static_cast<int>(std::round(g("numberOfLevels"))), g("edgeSimplicity"), g("edgeFidelity")); break;
    case DryBrush:
    case Fresco: {
        const bool fresco = e.filter == Fresco;
        kuwahara(win, 1 + toSize(g("brushSize")));
        unsharp(win, 1.0f, fresco ? 0.9f : 0.5f);
        const float levels = 3 + g("brushDetail"), amp = 0.02f + (g("texture") - 1) * 0.05f;
        const std::vector<float> l = fresco ? gradMag(win.lum(), w, h) : std::vector<float>();
        each(win, [&](size_t i, int x, int y) {
            const float n = (hash01(x, y, 0, 21) - 0.5f) * amp;
            Px p = map(win.c[i], [&](float v) { return posterize(v, levels) * 0.6f + v * 0.4f + n; });
            if (fresco) p = map(p, [&](float v) { return std::pow(clamp01((v - 0.5f) * 1.3f + 0.45f), 1.15f) * (1 - clamp01(l[i] * 2.5f) * 0.6f); });
            win.c[i] = p;
        });
        break;
    }
    case FilmGrain: {
        const float grain = g("grain") / 20, area = g("highlightArea"), inten = g("intensity");
        each(win, [&](size_t i, int x, int y) {
            const float l = lum(win.c[i]);
            const float n = (hash01(x, y, 0, 31) - 0.5f) * grain * 0.5f * (0.3f + 2.8f * l * (1 - l));
            win.c[i] = highlights(map(win.c[i], [n](float v) { return v + n; }), l, area, inten);
        });
        break;
    }
    case NeonGlow: {
        const float size = g("glowSize"), br = g("glowBrightness") / 50;
        const Px glow = e.color;
        const std::vector<float> l = win.lum();
        std::vector<float> m = l;
        if (size < 0)
            for (float& v : m) v = 1 - v;
        blur1(m, w, h, std::abs(size) * 0.6f + 0.5f);
        each(win, [&](size_t i, int, int) {
            const Px base = mix(fg, bg, l[i]);
            const float k = clamp01(m[i] * 1.2f) * br * 2;
            for (size_t c = 0; c < 3; ++c) win.c[i][c] = 1 - (1 - base[c]) * (1 - clamp01(glow[c] * k));
        });
        break;
    }
    case PaintDaubs: {
        const std::string ty = e.choice("brushType");
        kuwahara(win, daubsRadius(e));
        const float sharp = g("sharpness") / 40;
        if (ty == "wideBlurry") blur3(win.c, w, h, 1.5f);
        else if (ty == "wideSharp") unsharp(win, 1.5f, sharp * 4);
        else unsharp(win, 1.2f, sharp * 2.5f);
        if (ty == "lightRough" || ty == "darkRough" || ty == "sparkle") {
            const std::vector<float> edges = ty == "sparkle" ? gradMag(win.lum(), w, h) : std::vector<float>();
            each(win, [&](size_t i, int x, int y) {
                const float n = fbm(static_cast<float>(x) / 2, static_cast<float>(y) / 2, 41) - 0.5f;
                if (ty == "lightRough") win.c[i] = map(win.c[i], [n](float v) { return v + std::max(n, 0.0f) * 0.35f; });
                else if (ty == "darkRough") win.c[i] = map(win.c[i], [n](float v) { return v * (1 - std::max(n, 0.0f) * 0.7f); });
                else {
                    const float k = clamp01(edges[i] * 4) * smoothstep(0.75f, 0.95f, hash01(x, y, 0, 42)) * 0.8f;
                    win.c[i] = map(win.c[i], [k](float v) { return v + k; });
                }
            });
        }
        break;
    }
    case PaletteKnife: {
        kuwahara(win, toSize(std::max(g("strokeSize") / 3, 1.0f)));
        const float levels = 2 + g("strokeDetail") * 3;
        for (Px& p : win.c) p = map(p, [levels](float v) { return posterize(v, levels) * 0.5f + v * 0.5f; });
        blur3(win.c, w, h, g("softness") * 0.5f);
        break;
    }
    case PlasticWrap: {
        const float hs = g("highlightStrength") / 20;
        std::vector<float> l = win.lum();
        blur1(l, w, h, plasticSigma(e));
        std::vector<float> gx, gy;
        sobel(l, w, h, gx, gy);
        const auto lv = normalize3({-0.45f, -0.65f, 1.0f});
        const auto hv = normalize3({lv[0], lv[1], lv[2] + 1});
        each(win, [&](size_t i, int, int) {
            const float k = 14;
            const auto n = normalize3({-k * gx[i], -k * gy[i], 1.0f});
            const float ndh = std::max(n[0] * hv[0] + n[1] * hv[1] + n[2] * hv[2], 0.0f);
            const float tilt = 1 - n[2];
            const float spec = std::pow(ndh, 30.0f) * smoothstep(0.01f, 0.12f, tilt) + smoothstep(0.25f, 0.6f, tilt) * 0.25f;
            win.c[i] = map(win.c[i], [&](float v) { return v * 0.88f + spec * hs * 1.3f; });
        });
        break;
    }
    case PosterEdges: {
        std::vector<float> l = win.lum();
        blur1(l, w, h, 0.6f + g("edgeThickness") * 0.6f);
        const std::vector<float> edge = gradMag(l, w, h);
        const float inten = g("edgeIntensity") / 10, levels = g("posterization") + 2;
        each(win, [&](size_t i, int, int) {
            const float ink = smoothstep(0.015f, 0.06f, edge[i] * (1 + inten * 3)) * (0.55f + inten * 0.45f);
            win.c[i] = map(win.c[i], [&](float v) { return posterize(v, levels) * (1 - ink); });
        });
        break;
    }
    case RoughPastels: {
        const float len = g("strokeLength"), det = (g("strokeDetail") - 1) / 19;
        if (len >= 1) {
            Win src{win.x0, win.y0, w, h, win.c};
            blur3(src.c, w, h, 0.6f + (1 - det) * 1.2f);
            each(win, [&](size_t i, int x, int y) {
                const auto [c, t] = paintStroke(src, x, y, {1, -1}, 2 + len, 1.5f, 51);
                const float n = (strokes(x, y, {1, -1}, 2 + len * 0.5f, 0.8f, 52) - 0.5f) * 0.12f + (0.5f - std::abs(t - 0.5f)) * 0.06f;
                win.c[i] = map(mix(c, win.c[i], det * 0.6f), [n](float v) { return v + n; });
            });
        }
        texturizeBy(win, e.choice("texture"), g("scaling"), g("relief"), e.choice("light"), e.flag("invert"),
                    [](const Px& p) { return 0.15f + 0.85f * (1 - clamp01(lum(p))); });
        break;
    }
    case SmudgeStick: {
        lineBlur3(win.c, w, h, {1, 1}, toSize(g("strokeLength") * 1.5f));
        const float area = g("highlightArea"), inten = g("intensity");
        for (Px& p : win.c) {
            const float l = lum(p);
            p = highlights(map(p, [l](float v) { return v * (0.7f + 0.3f * l); }), l, area, inten);
        }
        break;
    }
    case Sponge: {
        kuwahara(win, 1 + toSize(g("brushSize")));
        const float def = g("definition") / 25, sc = 1.5f + g("smoothness") * 0.5f;
        each(win, [&](size_t i, int x, int y) {
            const float s = fbm(static_cast<float>(x) / sc, static_cast<float>(y) / sc, 61);
            const float hole = smoothstep(0.58f, 0.75f, s);
            win.c[i] = map(win.c[i], [&](float v) { return clamp01((v - 0.5f) * (1 + def * 0.6f) + 0.5f) * (1 - hole * def * 0.4f); });
        });
        break;
    }
    case Underpainting: {
        const std::vector<Px> orig = win.c;
        blur3(win.c, w, h, 0.5f + g("brushSize") * 0.4f);
        for (size_t i = 0; i < count; ++i) win.c[i] = saturate(mix(orig[i], win.c[i], 0.8f), 1.15f);
        const float cov = g("textureCoverage") / 40;
        texturize(win, e.choice("texture"), g("scaling"), g("relief") * (0.5f + cov * 1.5f), e.choice("light"), e.flag("invert"));
        break;
    }
    case Watercolor: {
        kuwahara(win, watercolorRadius(e));
        const float sh = g("shadowIntensity") / 10, amp = (g("texture") - 1) * 0.04f;
        const std::vector<float> edge = gradMag(win.lum(), w, h);
        each(win, [&](size_t i, int x, int y) {
            const float n = (fbm(static_cast<float>(x) / 3, static_cast<float>(y) / 3, 71) - 0.5f) * amp;
            const float k = 1 - clamp01(edge[i] * (3 + sh * 8)) * 0.6f;
            win.c[i] = map(saturate(win.c[i], 1.2f), [&](float v) { return std::pow(clamp01(v * k + n), 1.1f + sh * 0.6f); });
        });
        break;
    }
    // ---- Contours
    case AccentedEdges: {
        std::vector<float> l = win.lum();
        blur1(l, w, h, 0.4f + g("smoothness") * 0.3f);
        std::vector<float> edge = gradMag(l, w, h);
        blur1(edge, w, h, g("edgeWidth") * 0.5f);
        const float eb = g("edgeBrightness") / 50;
        each(win, [&](size_t i, int, int) {
            const float k = clamp01(edge[i] * 6);
            win.c[i] = eb >= 0.5f ? map(win.c[i], [&](float v) { return v + (1 - v) * k * (eb - 0.5f) * 2; })
                                  : map(win.c[i], [&](float v) { return v * (1 - k * (0.5f - eb) * 2); });
        });
        break;
    }
    case AngledStrokes: {
        const float len = std::max(g("strokeLength"), 3.0f), bal = g("directionBalance") / 100;
        Win src{win.x0, win.y0, w, h, win.c};
        blur3(src.c, w, h, 0.8f);
        const std::vector<float> l = src.lum();
        each(win, [&](size_t i, int x, int y) {
            const float k = smoothstep(1 - bal - 0.05f, 1 - bal + 0.05f, l[i]);
            const Px down = paintStroke(src, x, y, {1, 1}, len, 2, 83).first;
            const Px up = paintStroke(src, x, y, {1, -1}, len, 2, 84).first;
            const float n = (strokes(x, y, {1, 1}, len * 0.5f, 0.7f, 85) - 0.5f) * (1 - k) + (strokes(x, y, {1, -1}, len * 0.5f, 0.7f, 86) - 0.5f) * k;
            win.c[i] = map(mix(down, up, k), [n](float v) { return v + n * 0.1f; });
        });
        unsharp(win, 1.0f, 0.2f + g("sharpness") / 10 * 2.3f);
        break;
    }
    case Crosshatch: {
        const size_t r = toSize(g("strokeLength") / 3);
        const float st = g("strength");
        each(win, [&](size_t i, int x, int y) {
            const float n = (hash01(x, y, 0, 81) - 0.5f) * 0.12f * st;
            win.c[i] = map(win.c[i], [n](float v) { return v + n; });
        });
        std::vector<Px> a = win.c;
        lineBlur3(a, w, h, {1, 1}, r);
        lineBlur3(win.c, w, h, {1, -1}, r);
        for (size_t i = 0; i < count; ++i) win.c[i] = mix(a[i], win.c[i], 0.5f);
        unsharp(win, 1.0f, g("sharpness") / 20 * 3);
        break;
    }
    case DarkStrokes: {
        const float bal = g("balance") / 10, bi = g("blackIntensity") / 10, wi = g("whiteIntensity") / 10;
        const std::vector<float> l = win.lum();
        std::vector<Px> a = win.c;
        lineBlur3(a, w, h, {1, 1}, 3);
        lineBlur3(win.c, w, h, {1, -1}, 8);
        const float t = 0.25f + bal * 0.5f;
        for (size_t i = 0; i < count; ++i) {
            const Px d = map(a[i], [bi](float v) { return v * (1 - bi * 0.85f); });
            const Px li = map(win.c[i], [wi](float v) { return v + (1 - v) * wi * 0.5f; });
            win.c[i] = mix(d, li, smoothstep(t - 0.1f, t + 0.1f, l[i]));
        }
        break;
    }
    case InkOutlines: {
        const float di = g("darkIntensity") / 50, li = g("lightIntensity") / 50;
        const std::vector<float> l = win.lum();
        const std::vector<float> edge = gradMag(l, w, h);
        lineBlur3(win.c, w, h, {1, 1}, toSize(g("strokeLength") / 2));
        for (size_t i = 0; i < count; ++i) {
            const float ink = clamp01(edge[i] * 5) * di * 1.5f;
            const float lt = smoothstep(0.5f, 1.0f, l[i]) * li, dk = smoothstep(0.5f, 0.0f, l[i]) * di * 0.8f;
            win.c[i] = map(win.c[i], [&](float v) { return (v + (1 - v) * lt) * (1 - dk) * (1 - clamp01(ink)); });
        }
        break;
    }
    case Spatter: {
        const float rad = g("sprayRadius"), feature = 1 + g("smoothness") * 0.35f;
        const float rr = std::min(rad * 1.2f / feature, rad);
        const Win src{win.x0, win.y0, w, h, win.c};
        each(win, [&](size_t i, int x, int y) {
            const float fx = static_cast<float>(x) / feature, fy = static_cast<float>(y) / feature;
            const float dx = (fbm(fx, fy, 91) - 0.5f) * 3 * rr, dy = (fbm(fx, fy, 92) - 0.5f) * 3 * rr;
            win.c[i] = src.sample(static_cast<float>(x) + 0.5f + dx, static_cast<float>(y) + 0.5f + dy);
        });
        break;
    }
    case SprayedStrokes: {
        const float rad = g("sprayRadius"), sc = 1.2f;
        const Win src{win.x0, win.y0, w, h, win.c};
        each(win, [&](size_t i, int x, int y) {
            const float fx = static_cast<float>(x) / sc, fy = static_cast<float>(y) / sc;
            const float dx = (vnoise(fx, fy, 91) - 0.5f) * 2 * rad, dy = (vnoise(fx, fy, 92) - 0.5f) * 2 * rad;
            win.c[i] = src.sample(static_cast<float>(x) + 0.5f + dx, static_cast<float>(y) + 0.5f + dy);
        });
        lineBlur3(win.c, w, h, direction(e.choice("strokeDirection")), toSize(g("strokeLength") / 2));
        break;
    }
    case SumiE: {
        const float sw = g("strokeWidth"), pr = g("strokePressure") / 15, con = g("contrast") / 40;
        blur3(win.c, w, h, sw * 0.2f);
        lineBlur3(win.c, w, h, {1, 1}, toSize(sw / 2));
        for (Px& p : win.c) {
            const float l = lum(p);
            const float ink = std::pow(smoothstep(0.65f, 0.15f, l), 1 - pr * 0.5f);
            p = map(p, [&](float v) { return clamp01((v - 0.5f) * (1 + con) + 0.5f) * (1 - ink * 0.9f * (0.5f + con)); });
        }
        break;
    }
    // ---- Distorsion
    case DiffuseGlow: {
        const float gr = g("graininess") / 10, ga = g("glowAmount") / 20, ca = g("clearAmount") / 20;
        const float thr = 0.2f + ca * 0.7f;
        each(win, [&](size_t i, int x, int y) {
            const float l = lum(win.c[i]);
            float m = smoothstep(thr - 0.3f, thr + 0.1f, l) * ga * 1.4f;
            if (hash01(x, y, 0, 101) < gr * 0.3f * (m + 0.15f)) m += 0.5f;
            win.c[i] = mix(win.c[i], bg, clamp01(m));
        });
        break;
    }
    case Glass: {
        const float dist = g("distortion"), step = 0.5f + g("smoothness") * 0.5f;
        const std::string kind = e.choice("texture");
        const float s = std::clamp(g("scaling") / 100, 0.5f, 2.0f), sign = e.flag("invert") ? -1.0f : 1.0f, mx = dist * 2;
        const Win src{win.x0, win.y0, w, h, win.c};
        each(win, [&](size_t i, int x, int y) {
            const float fx = static_cast<float>(x), fy = static_cast<float>(y);
            const float gx = texture(kind, fx + step, fy, s) - texture(kind, fx - step, fy, s);
            const float gy = texture(kind, fx, fy + step, s) - texture(kind, fx, fy - step, s);
            const float dx = std::clamp(gx * sign * dist * 3, -mx, mx), dy = std::clamp(gy * sign * dist * 3, -mx, mx);
            win.c[i] = src.sample(fx + 0.5f + dx, fy + 0.5f + dy);
        });
        break;
    }
    case OceanRipple: {
        const float s = 2 + g("rippleSize") * 1.2f, mag = g("rippleMagnitude") * 0.9f;
        const Win src{win.x0, win.y0, w, h, win.c};
        each(win, [&](size_t i, int x, int y) {
            const float fx = static_cast<float>(x) / s, fy = static_cast<float>(y) / s;
            const float dx = (vnoise(fx, fy, 111) - 0.5f) * 2 * mag, dy = (vnoise(fx, fy, 112) - 0.5f) * 2 * mag;
            win.c[i] = src.sample(static_cast<float>(x) + 0.5f + dx, static_cast<float>(y) + 0.5f + dy);
        });
        break;
    }
    // ---- Esquisse (premier plan : encre ; arrière-plan : papier)
    case BasRelief: {
        std::vector<float> l = win.lum();
        const std::vector<float> orig = l;
        blur1(l, w, h, basreliefSigma(e));
        std::vector<float> gx, gy;
        sobel(l, w, h, gx, gy);
        const auto lt = lightDir(e.choice("light"));
        const float k = 3 + g("detail") * 0.4f;
        for (size_t i = 0; i < count; ++i) win.c[i] = mix(fg, bg, clamp01(orig[i] * 0.5f + 0.25f + k * -(gx[i] * lt.first + gy[i] * lt.second)));
        break;
    }
    case ChalkCharcoal: {
        const float ca = g("charcoalArea") / 20, ch = g("chalkArea") / 20, pr = g("strokePressure") / 5;
        const Px mid = mix(fg, bg, 0.5f);
        each(win, [&](size_t i, int x, int y) {
            const float l = lum(win.c[i]);
            const float cn = strokes(x, y, {1, 1}, 9, 0.9f, 121) - 0.5f, kn = strokes(x, y, {1, -1}, 9, 0.9f, 122) - 0.5f;
            const float cc = smoothstep(0.25f, 0.6f, (1 - l) * (0.4f + ca * 1.2f) + cn * (0.6f + pr * 0.4f) - 0.15f);
            const float kc = smoothstep(0.25f, 0.6f, l * (0.4f + ch * 1.2f) + kn * (0.6f + pr * 0.4f) - 0.15f);
            win.c[i] = mix(mix(mid, fg, cc), bg, kc * (1 - cc));
        });
        break;
    }
    case Charcoal: {
        const float th = g("charcoalThickness"), det = g("detail") / 5, bal = g("lightDarkBalance") / 100;
        std::vector<float> l = win.lum();
        blur1(l, w, h, 1.0f);
        const std::vector<float> edge = gradMag(l, w, h);
        each(win, [&](size_t i, int x, int y) {
            const float sn = strokes(x, y, {1, 1}, 8 + th * 3, 0.6f + th * 0.5f, 131) - 0.5f;
            const float cov = smoothstep(1 - bal - 0.2f, 1 - bal + 0.2f, 1 - l[i] + sn * 0.6f) + clamp01(edge[i] * det * 6);
            win.c[i] = mix(bg, fg, clamp01(cov));
        });
        break;
    }
    case Chrome: {
        const float det = g("detail") / 10, sm = g("smoothness") / 10;
        std::vector<float> l = win.lum();
        blur1(l, w, h, 1 + sm * 4);
        const std::vector<float> edge = gradMag(l, w, h);
        for (size_t i = 0; i < count; ++i) {
            const float v = 0.5f + 0.5f * std::sin((l[i] * (2.5f + det * 3) + edge[i] * 6) * 2 * kPi);
            win.c[i] = grey(smoothstep(0.05f, 0.95f, v));
        }
        break;
    }
    case ConteCrayon: {
        const float fl = g("foregroundLevel") / 15, bl = g("backgroundLevel") / 15;
        const Px mid = mix(fg, bg, 0.5f);
        each(win, [&](size_t i, int x, int y) {
            const float l = lum(win.c[i]);
            const float sn = strokes(x, y, {1, -1}, 7, 1, 141) - 0.5f;
            const float cf = clamp01((0.6f - l) * 2 * fl * 1.4f + sn * 0.5f), cb = clamp01((l - 0.4f) * 2 * bl * 1.4f - sn * 0.5f);
            win.c[i] = mix(mix(mid, fg, cf), bg, cb * (1 - cf));
        });
        texturize(win, e.choice("texture"), g("scaling"), g("relief"), e.choice("light"), e.flag("invert"));
        break;
    }
    case GraphicPen: {
        const size_t r = toSize(g("strokeLength") / 2);
        const float bal = g("lightDarkBalance") / 100;
        const std::vector<float> l = win.lum();
        std::vector<float> n(count);
        each(win, [&](size_t i, int x, int y) { n[i] = hash01(x, y, 0, 151); });
        lineBlur(n.data(), 1, w, h, direction(e.choice("strokeDirection")), r);
        const float sd = 0.2887f / std::sqrt(static_cast<float>(2 * r + 1));
        for (size_t i = 0; i < count; ++i) {
            const float t = l[i] + (n[i] - 0.5f) / sd * 0.16f;
            win.c[i] = mix(bg, fg, smoothstep(bal + 0.04f, bal - 0.04f, t));
        }
        break;
    }
    case HalftonePattern: {
        const float cell = halftoneCell(e), gain = 0.5f + g("contrast") * 0.6f;
        const std::vector<float> offsets = halftoneOffsets(gain);
        std::vector<float> l = win.lum();
        blur1(l, w, h, cell * 0.15f);
        const float cx = static_cast<float>(bounds.x + bounds.right()) / 2, cy = static_cast<float>(bounds.y + bounds.bottom()) / 2;
        const std::string ty = e.choice("patternType");
        const std::vector<float>& dots = halftoneDotRanks();
        each(win, [&](size_t i, int x, int y) {
            const float fx = static_cast<float>(x) + 0.5f, fy = static_cast<float>(y) + 0.5f;
            const auto band = [&](float t) { return std::abs(remEuclid(t / cell, 1.0f) - 0.5f) * 2; };
            float spot;
            if (ty == "circle") spot = band(std::sqrt((fx - cx) * (fx - cx) + (fy - cy) * (fy - cy)));
            else if (ty == "line") spot = band(fy);
            else {
                const float s2 = 0.70710678f;
                const float rx = (fx + fy) * s2, ry = (fy - fx) * s2;
                const float u = remEuclid(rx / cell, 1.0f), v = remEuclid(ry / cell, 1.0f);
                const float f = (std::cos(2 * kPi * u) + std::cos(2 * kPi * v)) / 2;
                const auto k = std::lower_bound(dots.begin(), dots.end(), f) - dots.begin();
                spot = static_cast<float>(k) / static_cast<float>(std::max<size_t>(dots.size(), 1));
            }
            const float tone = clamp01(1 - l[i]) * static_cast<float>(offsets.size() - 1);
            const size_t k = static_cast<size_t>(std::floor(tone));
            const float f = tone - std::floor(tone);
            const auto at = [&](size_t j) { return offsets[std::min(j, offsets.size() - 1)]; };
            const float level = at(k) + (at(k + 1) - at(k)) * f;
            win.c[i] = mix(bg, fg, clamp01(0.5f + (level - spot) * gain));
        });
        break;
    }
    case NotePaper: {
        const float bal = g("imageBalance") / 50, gr = g("graininess") / 20, rel = g("relief") / 25;
        std::vector<float> l = win.lum();
        blur1(l, w, h, 1.0f);
        std::vector<float> m(count);
        for (size_t i = 0; i < count; ++i) m[i] = smoothstep(bal - 0.05f, bal + 0.05f, l[i]);
        blur1(m, w, h, 1.2f);
        std::vector<float> gx, gy;
        sobel(m, w, h, gx, gy);
        each(win, [&](size_t i, int x, int y) {
            const float n = (hash01(x, y, 0, 161) - 0.5f) * gr * 0.3f;
            const float f = std::clamp(shade(gx[i], gy[i], lightDir("topLeft"), rel * 6), 0.0f, 2.0f);
            win.c[i] = map(mix(fg, bg, m[i]), [&](float v) { return (v + n) * f; });
        });
        break;
    }
    case Photocopy: {
        const float det = g("detail"), dk = g("darkness") / 50;
        const std::vector<float> l = win.lum();
        std::vector<float> b = l;
        blur1(b, w, h, 1 + det * 0.5f);
        for (size_t i = 0; i < count; ++i) {
            const float hp = l[i] - b[i];
            const float ink = smoothstep(0.0f, 0.06f, -hp * (1 + dk * 8)) + smoothstep(0.35f, 0.05f, l[i]) * dk * 1.5f;
            win.c[i] = mix(bg, fg, clamp01(ink));
        }
        break;
    }
    case Plaster: {
        const float bal = g("imageBalance") / 50;
        std::vector<float> l = win.lum();
        blur1(l, w, h, 0.5f + g("smoothness") * 0.8f);
        std::vector<float> m(count);
        for (size_t i = 0; i < count; ++i) m[i] = smoothstep(bal + 0.1f, bal - 0.1f, l[i]);
        blur1(m, w, h, 1.5f);
        std::vector<float> gx, gy;
        sobel(m, w, h, gx, gy);
        const auto lt = lightDir(e.choice("light"));
        for (size_t i = 0; i < count; ++i) {
            const float f = std::clamp(shade(gx[i], gy[i], lt, 6), 0.0f, 2.0f);
            win.c[i] = map(mix(bg, fg, m[i] * 0.6f), [f](float v) { return v * f; });
        }
        break;
    }
    case Reticulation: {
        const float den = g("density") / 50, fl = g("foregroundLevel") / 50, bl = g("backgroundLevel") / 50;
        const Px inkC = mix(bg, fg, 0.3f + fl * 0.7f), paper = mix(bg, fg, bl * 0.6f);
        each(win, [&](size_t i, int x, int y) {
            const float n = 0.5f * hash01(x, y, 0, 171) + 0.5f * vnoise(static_cast<float>(x) / 1.8f, static_cast<float>(y) / 1.8f, 172);
            const float t = (1 - lum(win.c[i])) + (n - 0.5f) * (0.4f + den * 1.2f);
            win.c[i] = mix(paper, inkC, smoothstep(0.45f, 0.55f, t));
        });
        break;
    }
    case Stamp: {
        const float bal = g("lightDarkBalance") / 50;
        std::vector<float> l = win.lum();
        blur1(l, w, h, 0.3f + g("smoothness") * 0.3f);
        for (size_t i = 0; i < count; ++i) win.c[i] = l[i] < bal ? fg : bg;
        break;
    }
    case TornEdges: {
        const float bal = g("imageBalance") / 50, sm = g("smoothness"), con = g("contrast");
        std::vector<float> l = win.lum();
        blur1(l, w, h, 1.0f);
        const float rough = (16 - sm) / 15 * 0.35f, aa = 0.25f / con;
        each(win, [&](size_t i, int x, int y) {
            const float t = l[i] + (fbm(static_cast<float>(x) / 2, static_cast<float>(y) / 2, 181) - 0.5f) * rough;
            win.c[i] = mix(bg, fg, smoothstep(bal + aa, bal - aa, t));
        });
        break;
    }
    case WaterPaper: {
        const float fl = fiberLength(e), br = g("brightness") / 100, co = g("contrast") / 100;
        const size_t r = toSize(fl / 6);
        lineBlur3(win.c, w, h, {1, 0}, r);
        lineBlur3(win.c, w, h, {0, 1}, r);
        each(win, [&](size_t i, int x, int y) {
            const float fib = std::max(strokes(x, y, {1, 0}, fl, 1, 191), strokes(x, y, {0, 1}, fl, 1, 192));
            win.c[i] = map(win.c[i], [&](float v) { return (v * (0.85f + 0.25f * fib) - 0.5f) * (co * 1.6f + 0.2f) + 0.5f + (br - 0.5f) * 0.8f; });
        });
        break;
    }
    // ---- Esthétiques et Textures
    case GlowingEdges: {
        blur3(win.c, w, h, 0.3f + g("smoothness") * 0.25f);
        std::vector<Px> e3(count, Px{0, 0, 0});
        for (size_t c = 0; c < 3; ++c) {
            std::vector<float> plane(count);
            for (size_t i = 0; i < count; ++i) plane[i] = win.c[i][c];
            const std::vector<float> m = gradMag(plane, w, h);
            for (size_t i = 0; i < count; ++i) e3[i][c] = m[i];
        }
        blur3(e3, w, h, g("edgeWidth") * 0.4f);
        const float k = 2 + g("edgeBrightness") * 1.2f;
        for (size_t i = 0; i < count; ++i) win.c[i] = map(e3[i], [k](float v) { return clamp01(v * k); });
        break;
    }
    case Craquelure: {
        const float sp = g("crackSpacing"), dep = g("crackDepth") / 10, bri = g("crackBrightness") / 10;
        const float cell = sp * 1.3f + 1, width = 0.8f + dep * 0.8f;
        const auto crack = [&](float x, float y) {
            const auto [d1, d2, p] = voronoi(x, y, cell, 201);
            (void)p;
            return 1 - smoothstep(0.0f, width, d2 - d1);
        };
        each(win, [&](size_t i, int x, int y) {
            const float fx = static_cast<float>(x) + 0.5f, fy = static_cast<float>(y) + 0.5f;
            const float c0 = crack(fx, fy);
            const float gx = crack(fx + 1, fy) - c0, gy = crack(fx, fy + 1) - c0;
            const float f = std::clamp(shade(-gx, -gy, lightDir("topLeft"), dep * 2), 0.0f, 2.0f);
            win.c[i] = map(win.c[i], [&](float v) { return v * (0.55f + bri * 0.5f) * (1 - c0 * dep * 0.6f) * f; });
        });
        break;
    }
    case Grain: {
        const float it = g("intensity") / 100, co = g("contrast") / 100;
        const std::string ty = e.choice("grainType");
        each(win, [&](size_t i, int x, int y) {
            const auto hc = [&](uint32_t c) { return hash01(x, y, c, 211) - 0.5f; };
            const Px p = win.c[i];
            const float fx = static_cast<float>(x), fy = static_cast<float>(y);
            Px q;
            if (ty == "soft") q = {p[0] + hc(0) * it * 0.4f, p[1] + hc(1) * it * 0.4f, p[2] + hc(2) * it * 0.4f};
            else if (ty == "sprinkles") q = hash01(x, y, 3, 211) < it * 0.15f ? bg : p;
            else if (ty == "clumped") q = map(p, [&](float v) { return v + (vnoise(fx / 2, fy / 2, 212) - 0.5f) * it * 1.2f; });
            else if (ty == "contrasty") q = map(p, [&](float v) { return (v - 0.5f) * (1 + it * 2) + 0.5f + hc(4) * it * 0.5f; });
            else if (ty == "enlarged")
                q = {p[0] + (vnoise(fx / 3, fy / 3, 213) - 0.5f) * it, p[1] + (vnoise(fx / 3, fy / 3, 214) - 0.5f) * it,
                     p[2] + (vnoise(fx / 3, fy / 3, 215) - 0.5f) * it};
            else if (ty == "stippled") q = mix(p, lum(p) > hash01(x, y, 5, 211) ? bg : fg, 0.3f + it * 0.7f);
            else if (ty == "horizontal") q = map(p, [&](float v) { return v + (vnoise(fx / 25, fy, 216) - 0.5f) * it; });
            else if (ty == "vertical") q = map(p, [&](float v) { return v + (vnoise(fx, fy / 25, 217) - 0.5f) * it; });
            else if (ty == "speckle") q = hash01(x, y, 6, 211) < it * 0.1f ? mix(p, fg, 0.85f) : p;
            else q = {p[0] + hc(0) * it * 0.8f, p[1] + hc(1) * it * 0.8f, p[2] + hc(2) * it * 0.8f};
            win.c[i] = map(q, [co](float v) { return (v - 0.5f) * (0.5f + co) + 0.5f; });
        });
        break;
    }
    case MosaicTiles: {
        const float ts = g("tileSize"), gw = g("groutWidth"), lg = g("lightenGrout") / 10;
        const auto edge = [&](float x, float y) {
            const float jx = x + (vnoise(x / ts * 0.7f, y / ts * 0.7f, 221) - 0.5f) * ts * 0.3f;
            const float jy = y + (vnoise(x / ts * 0.7f, y / ts * 0.7f, 222) - 0.5f) * ts * 0.3f;
            const float u = remEuclid(jx, ts), v = remEuclid(jy, ts);
            return std::min(std::min(u, ts - u), std::min(v, ts - v));
        };
        each(win, [&](size_t i, int x, int y) {
            const float fx = static_cast<float>(x) + 0.5f, fy = static_cast<float>(y) + 0.5f;
            const float grout = smoothstep(gw * 0.5f + 0.7f, gw * 0.5f - 0.3f, edge(fx, fy));
            const auto hgt = [&](float xx, float yy) { return smoothstep(gw * 0.5f, gw * 0.5f + 2.5f, edge(xx, yy)); };
            const float s = (hgt(fx - 1, fy - 1) - hgt(fx + 1, fy + 1)) * 0.35f;
            const Px gc = grey(clamp01(lum(win.c[i]) * 0.5f + lg * 0.45f));
            win.c[i] = mix(map(win.c[i], [s](float v) { return v * (1 + s); }), gc, grout);
        });
        break;
    }
    case Patchwork: {
        const float size = patchSize(e), rel = g("relief") / 25;
        const Win src{win.x0, win.y0, w, h, win.c};
        const auto hv = [&](float x, float y) {
            const int bx = static_cast<int>(std::floor(x / size)), by = static_cast<int>(std::floor(y / size));
            const float u = remEuclid(x, size), v = remEuclid(y, size);
            return hash01(bx, by, 0, 231) * smoothstep(0.0f, 1.5f, std::min(std::min(u, size - u), std::min(v, size - v)));
        };
        each(win, [&](size_t i, int x, int y) {
            const float fx = static_cast<float>(x) + 0.5f, fy = static_cast<float>(y) + 0.5f;
            const float bx = std::floor(fx / size), by = std::floor(fy / size);
            const Px c = src.at(toInt((bx + 0.5f) * size), toInt((by + 0.5f) * size));
            const float s = (hv(fx - 1, fy - 1) - hv(fx + 1, fy + 1)) * rel * 1.5f;
            win.c[i] = map(c, [s](float v) { return v * (1 + s); });
        });
        break;
    }
    case StainedGlass: {
        const float cell = glassCell(e), bt = g("borderThickness"), li = g("lightIntensity") / 10;
        const float cx = static_cast<float>(bounds.x + bounds.right()) / 2, cy = static_cast<float>(bounds.y + bounds.bottom()) / 2;
        const float half = std::max(static_cast<float>(std::max(bounds.w, bounds.h)) / 2, 1.0f);
        const Win src{win.x0, win.y0, w, h, win.c};
        each(win, [&](size_t i, int x, int y) {
            const float fx = static_cast<float>(x) + 0.5f, fy = static_cast<float>(y) + 0.5f;
            const auto [d1, d2, p] = voronoi(fx, fy, cell, 241);
            const float border = smoothstep(bt * 0.5f + 0.6f, bt * 0.5f - 0.4f, (d2 - d1) * 0.5f);
            const float dn = std::min(std::sqrt((fx - cx) * (fx - cx) + (fy - cy) * (fy - cy)) / half, 1.0f);
            const Px col = map(src.at(toInt(p.first), toInt(p.second)), [&](float v) { return v * (1 + li * 0.6f * (1 - dn)); });
            win.c[i] = mix(col, fg, border);
        });
        break;
    }
    case Texturizer: texturize(win, e.choice("texture"), g("scaling"), g("relief"), e.choice("light"), e.flag("invert")); break;
    default: break;
    }
}

} // namespace

void apply(const std::vector<Effect>& effects, FloatImage& px, int w, int h, int x0, int y0, const Rect& bounds)
{
    if (w <= 0 || h <= 0) return;
    if (std::none_of(effects.begin(), effects.end(), [](const Effect& e) { return e.visible; })) return;
    Win win{x0, y0, w, h, std::vector<Px>(static_cast<size_t>(w) * static_cast<size_t>(h))};
    for (size_t i = 0; i < win.c.size(); ++i) win.c[i] = {px[4 * i], px[4 * i + 1], px[4 * i + 2]};
    for (const Effect& e : effects)
        if (e.visible) applyEffect(e, win, bounds);
    for (size_t i = 0; i < win.c.size(); ++i)
        for (size_t c = 0; c < 3; ++c) {
            const float v = win.c[i][c];
            px[4 * i + c] = std::isfinite(v) ? clamp01(v) : 0.0f;
        }
}

// ---------------------------------------------------------------- texte

namespace {

std::string number(float v)
{
    char buf[32];
    const auto r = std::to_chars(buf, buf + sizeof buf, v);
    return std::string(buf, r.ptr);
}

bool parseNumber(std::string_view s, float& v)
{
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    return r.ec == std::errc() && r.ptr == s.data() + s.size();
}

std::vector<std::string_view> split(std::string_view s, char sep)
{
    std::vector<std::string_view> out;
    size_t start = 0;
    for (size_t i = 0; i <= s.size(); ++i)
        if (i == s.size() || s[i] == sep) {
            out.push_back(s.substr(start, i - start));
            start = i + 1;
        }
    return out;
}

std::string colour(const std::array<float, 3>& c) { return number(c[0]) + ',' + number(c[1]) + ',' + number(c[2]); }

bool parseColour(std::string_view s, std::array<float, 3>& c)
{
    const auto parts = split(s, ',');
    if (parts.size() != 3) return false;
    for (size_t i = 0; i < 3; ++i)
        if (!parseNumber(parts[i], c[i]) || !std::isfinite(c[i])) return false;
    return true;
}

} // namespace

// « coloredPencil;pencilWidth=4;…;fg=0,0,0;bg=1,1,1;color=…;visible=1|cutout;… »
std::string encode(const std::vector<Effect>& effects)
{
    std::string out;
    for (const Effect& e : effects) {
        if (!out.empty()) out += '|';
        out += filters()[static_cast<size_t>(e.filter)].key;
        for (const Param& p : filters()[static_cast<size_t>(e.filter)].params) out += ';' + p.key + '=' + number(e.get(p.key));
        out += ";fg=" + colour(e.foreground) + ";bg=" + colour(e.background) + ";color=" + colour(e.color) + ";visible=" + (e.visible ? "1" : "0");
    }
    return out;
}

bool decode(const std::string& text, std::vector<Effect>& effects)
{
    std::vector<Effect> out;
    if (!text.empty())
        for (std::string_view item : split(text, '|')) {
            const auto fields = split(item, ';');
            const int f = find(std::string(fields[0]));
            if (f < 0) return false;
            Effect e = makeEffect(f);
            for (size_t i = 1; i < fields.size(); ++i) {
                const size_t eq = fields[i].find('=');
                if (eq == std::string_view::npos) return false;
                const std::string key(fields[i].substr(0, eq));
                const std::string_view value = fields[i].substr(eq + 1);
                if (key == "fg" || key == "bg" || key == "color") {
                    if (!parseColour(value, key == "fg" ? e.foreground : key == "bg" ? e.background : e.color)) return false;
                } else if (key == "visible") {
                    e.visible = value != "0";
                } else {
                    float v = 0;
                    if (!parseNumber(value, v) || !paramOf(f, key)) return false;
                    e.set(key, v);
                }
            }
            out.push_back(std::move(e));
        }
    effects = std::move(out);
    return true;
}

} // namespace img::gallery
